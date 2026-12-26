/* The request queue of the epoll monitor: add and remove handlers from other
 * threads and from callbacks. Every test runs in a child process, because a
 * broken queue shows up as a crash or as a wake-up that never comes. */
#include "unit_helper.h"
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <sys/epoll.h>
#include <unistd.h>
#include "abstract_fd_mon.h"

/* ---- Control of epoll_wait ---- */
static atomic_bool stop;          /* the next wait fails, which ends the loop */
static atomic_bool wait_forever;  /* no timeout: only a wake-up can end the wait */
static atomic_int wait_calls;
static int hook_at;               /* the wait call around which the hooks run */
static void (*before_wait)(void);
static void (*after_wait)(void);

int __real_epoll_wait(int epfd, struct epoll_event *events, int max, int timeout);
int __wrap_epoll_wait(int epfd, struct epoll_event *events, int max, int timeout)
{
    int call = atomic_fetch_add(&wait_calls, 1) + 1;
    if (stop)
    {
        errno = EBADF;
        return -1;
    }
    if (call == hook_at && before_wait != NULL)
    {
        before_wait();
    }
    int count = __real_epoll_wait(epfd, events, max, wait_forever ? -1 : timeout);
    if (call == hook_at && after_wait != NULL)
    {
        after_wait();
    }
    return count;
}

static bool epoll_create_fails;
int __real_epoll_create1(int flags);
int __wrap_epoll_create1(int flags)
{
    if (epoll_create_fails)
    {
        errno = EMFILE;
        return -1;
    }
    return __real_epoll_create1(flags);
}

/* ---- One monitored file ---- */
struct file {
    atomic_int reads, closed, terminated;
    pthread_t terminate_thread;
    void (*read_action)(struct mon_event *event);
};

static scheduler_mon_t *mon;
static sem_t read_done, terminate_done;

static int on_open(const char *name, void *user_data)
{
    (void)name;
    (void)user_data;
    return -1;
}

static void on_close(int fd, void *user_data)
{
    (void)user_data;
    close(fd);
}

static int on_read(scheduler_mon_t *scheduler, struct mon_event *event)
{
    (void)scheduler;
    struct file *file = event->user_data;
    char byte;
    if (read(event->fd, &byte, 1) == 1 && atomic_fetch_add(&file->reads, 1) == 0)
    {
        if (file->read_action != NULL)
        {
            file->read_action(event);
        }
        sem_post(&read_done);
    }
    return 0;
}

static int on_other(scheduler_mon_t *scheduler, struct mon_event *event)
{
    (void)scheduler;
    (void)event;
    return 0;
}

static int on_terminate(scheduler_mon_t *scheduler, struct mon_event *event)
{
    (void)scheduler;
    struct file *file = event->user_data;
    file->terminate_thread = pthread_self();
    atomic_fetch_add(&file->terminated, 1);
    sem_post(&terminate_done);
    return 0;
}

static struct mon_event_handler handler = {
    .open = on_open,
    .close = on_close,
    .on_read = on_read,
    .on_write = on_other,
    .on_exception = on_other,
    .on_terminate = on_terminate
};

static int add_file(struct file *file, int fd)
{
    struct mon_request_info *info = make_request_info("file", &handler);
    set_request_open_mode(info, eMON_OPEN_MODE_READ);
    set_request_user_data(info, file);
    set_request_fd(info, fd);
    int ret = register_handler(mon, info);
    free(info);
    return ret;
}

/* Returns the read end of a new pipe that holds one byte */
static int ready_fd(void)
{
    int fds[2];
    if (pipe(fds) != 0 || write(fds[1], "x", 1) != 1)
    {
        abort();
    }
    return fds[0]; /* the write end stays open, to avoid a hang-up event */
}

static void *loop_main(void *arg)
{
    (void)arg;
    start_scheduler(mon);
    return NULL;
}

static pthread_t loop_thread;

static void start_loop(void)
{
    if (pthread_create(&loop_thread, NULL, loop_main, NULL) != 0)
    {
        abort();
    }
}

static void stop_loop(void)
{
    stop = true;
    wait_forever = false;
    static struct file wake;
    add_file(&wake, -1); /* ends a wait without timeout */
    pthread_join(loop_thread, NULL);
}

static void wait_for_calls(int count)
{
    while (wait_calls < count)
    {
        sched_yield();
    }
}

static int setup(void **state)
{
    (void)state;
    ut_malloc_reset();
    stop = false;
    wait_forever = false;
    wait_calls = 0;
    hook_at = 0;
    before_wait = after_wait = NULL;
    epoll_create_fails = false;
    sem_init(&read_done, 0, 0);
    sem_init(&terminate_done, 0, 0);
    return 0;
}

static bool open_mon(void)
{
    mon = open_scheduler("queue", eMON_USE_EPOLL);
    return mon != NULL;
}

/* The very first wait: the loop must count as running already */
static bool register_wakes_first_wait(void)
{
    static struct file file;
    wait_forever = true;
    if (!open_mon())
    {
        return false;
    }
    start_loop();
    wait_for_calls(1);
    add_file(&file, ready_fd());
    sem_wait(&read_done);
    stop_loop();
    return file.reads == 1;
}

/* The wake-up must also survive earlier passes of the loop */
static bool register_wakes_later_wait(void)
{
    static struct file file;
    if (!open_mon())
    {
        return false;
    }
    start_loop();
    wait_for_calls(3);
    wait_forever = true;
    wait_for_calls(wait_calls + 1);
    add_file(&file, ready_fd());
    sem_wait(&read_done);
    stop_loop();
    return file.reads == 1;
}

static bool unregister_from_other_thread(void)
{
    static struct file file;
    int fd = ready_fd();
    if (!open_mon())
    {
        return false;
    }
    add_file(&file, fd);
    start_loop();
    sem_wait(&read_done);
    if (unregister_handler(mon, fd) != 0)
    {
        return false;
    }
    sem_wait(&terminate_done);
    bool on_loop_thread = pthread_equal(file.terminate_thread, loop_thread);
    stop_loop();
    return on_loop_thread && file.terminated == 1;
}

/* Requests run in order: the REMOVE must find the ADD before it */
static bool register_then_unregister(void)
{
    static struct file file;
    int fd = ready_fd();
    if (!open_mon())
    {
        return false;
    }
    add_file(&file, fd);
    unregister_handler(mon, fd);
    start_loop();
    sem_wait(&terminate_done);
    stop_loop();
    return file.reads == 0 && file.terminated == 1;
}

static struct file added_in_callback;
static void add_another(struct mon_event *event)
{
    (void)event;
    add_file(&added_in_callback, ready_fd());
}

static bool register_in_callback(void)
{
    static struct file file = {.read_action = add_another};
    if (!open_mon())
    {
        return false;
    }
    add_file(&file, ready_fd());
    start_loop();
    sem_wait(&read_done);
    sem_wait(&read_done);
    stop_loop();
    return added_in_callback.reads == 1;
}

/* One batch holds the wake-up first and then an event for a handler that is
 * unregistered right after epoll_wait() returned. The handler must not be
 * freed while its event is still waiting in the batch. */
static struct file removed_file, other_file;
static int batch_pipe[2];

static void make_batch(void)
{
    add_file(&other_file, ready_fd());
    if (write(batch_pipe[1], "x", 1) != 1)
    {
        abort();
    }
}

static void remove_from_batch(void)
{
    unregister_handler(mon, batch_pipe[0]);
}

static bool unregister_after_wait_returned(void)
{
    if (pipe(batch_pipe) != 0 || !open_mon())
    {
        return false;
    }
    hook_at = 3;
    before_wait = make_batch;
    after_wait = remove_from_batch;
    add_file(&removed_file, batch_pipe[0]);
    start_loop();
    sem_wait(&terminate_done);
    stop_loop();
    return removed_file.reads == 0 && removed_file.terminated == 1;
}

/* Many threads add; each handler removes itself on its first event */
enum { THREADS = 4, FILES = 50 };
static struct file many[THREADS][FILES];

static void remove_self(struct mon_event *event)
{
    unregister_handler(mon, event->fd);
}

static void *add_many(void *arg)
{
    struct file *files = arg;
    for (int i = 0; i < FILES; i++)
    {
        files[i].read_action = remove_self;
        add_file(&files[i], ready_fd());
    }
    return NULL;
}

static bool concurrent_requests(void)
{
    pthread_t threads[THREADS];
    if (!open_mon())
    {
        return false;
    }
    start_loop();
    for (int i = 0; i < THREADS; i++)
    {
        pthread_create(&threads[i], NULL, add_many, many[i]);
    }
    for (int i = 0; i < THREADS; i++)
    {
        pthread_join(threads[i], NULL);
    }
    for (int i = 0; i < THREADS * FILES; i++)
    {
        sem_wait(&terminate_done);
    }
    stop_loop();
    for (int i = 0; i < THREADS * FILES; i++)
    {
        struct file *file = &many[i / FILES][i % FILES];
        if (file->reads != 1 || file->terminated != 1)
        {
            return false;
        }
    }
    return true;
}

static bool restart_after_wait_error(void)
{
    static struct file file;
    int fds[2];
    if (pipe(fds) != 0 || !open_mon())
    {
        return false;
    }
    add_file(&file, fds[0]);
    start_loop();
    wait_for_calls(3);
    stop_loop();
    stop = false;
    start_loop();
    if (write(fds[1], "x", 1) != 1)
    {
        return false;
    }
    sem_wait(&read_done);
    stop_loop();
    return file.reads == 1;
}

static bool close_with_pending_requests(void)
{
    static struct file files[2];
    int fds[2] = {ready_fd(), ready_fd()};
    long memory = ut_malloc_balance();
    int open_fds = ut_count_open_fds();
    if (!open_mon())
    {
        return false;
    }
    add_file(&files[0], fds[0]);
    add_file(&files[1], fds[1]);
    unregister_handler(mon, fds[0]);
    close_scheduler(mon);
    close(fds[0]); /* closed already if the REMOVE ran; harmless otherwise */
    close(fds[1]);
    long leaked = ut_malloc_balance() - memory;
    int leaked_fds = ut_count_open_fds() - (open_fds - 2);
    print_message("leaked %ld blocks, %d fds\n", leaked, leaked_fds);
    return leaked == 0 && leaked_fds == 0;
}

static bool register_out_of_memory(void)
{
    if (!open_mon())
    {
        return false;
    }
    struct mon_request_info *info = make_request_info("file", &handler);
    long memory = ut_malloc_balance();
    for (int nth = 1; nth <= 2; nth++)
    {
        ut_malloc_fail_at(nth);
        int ret = register_handler(mon, info);
        ut_malloc_fail_at(0);
        if (ret != -1 || ut_malloc_balance() != memory)
        {
            return false;
        }
    }
    free(info);
    return true;
}

/* Every allocation in open_scheduler() fails once */
static bool open_out_of_memory(void)
{
    int fds = ut_count_open_fds();
    for (int nth = 1; nth <= 20; nth++)
    {
        ut_malloc_fail_at(nth);
        if (open_mon())
        {
            /* Right only if the failure was not used yet: then this one fails */
            void *probe = malloc(1);
            print_message("opened with allocation %d failing\n", nth);
            return probe == NULL;
        }
        ut_malloc_fail_at(0);
        if (ut_malloc_balance() != 0 || ut_count_open_fds() != fds)
        {
            print_message("leak when allocation %d fails\n", nth);
            return false;
        }
    }
    return false;
}

static bool open_without_epoll(void)
{
    int fds = ut_count_open_fds();
    epoll_create_fails = true;
    return !open_mon() && ut_malloc_balance() == 0 && ut_count_open_fds() == fds;
}

#define CHILD_TEST(name) \
    static void test_##name(void **state) \
    { \
        (void)state; \
        assert_int_equal(ut_run_in_child(name), 0); \
    }
CHILD_TEST(register_wakes_first_wait)
CHILD_TEST(register_wakes_later_wait)
CHILD_TEST(unregister_from_other_thread)
CHILD_TEST(register_then_unregister)
CHILD_TEST(register_in_callback)
CHILD_TEST(unregister_after_wait_returned)
CHILD_TEST(concurrent_requests)
CHILD_TEST(restart_after_wait_error)
CHILD_TEST(close_with_pending_requests)
CHILD_TEST(register_out_of_memory)
CHILD_TEST(open_out_of_memory)
CHILD_TEST(open_without_epoll)

int main(void)
{
    const struct CMUnitTest tests[] = {
        cmocka_unit_test_setup(test_register_wakes_first_wait, setup),
        cmocka_unit_test_setup(test_register_wakes_later_wait, setup),
        cmocka_unit_test_setup(test_unregister_from_other_thread, setup),
        cmocka_unit_test_setup(test_register_then_unregister, setup),
        cmocka_unit_test_setup(test_register_in_callback, setup),
        cmocka_unit_test_setup(test_unregister_after_wait_returned, setup),
        cmocka_unit_test_setup(test_concurrent_requests, setup),
        cmocka_unit_test_setup(test_restart_after_wait_error, setup),
        cmocka_unit_test_setup(test_close_with_pending_requests, setup),
        cmocka_unit_test_setup(test_register_out_of_memory, setup),
        cmocka_unit_test_setup(test_open_out_of_memory, setup),
        cmocka_unit_test_setup(test_open_without_epoll, setup),
    };
    return cmocka_run_group_tests(tests, NULL, NULL);
}
