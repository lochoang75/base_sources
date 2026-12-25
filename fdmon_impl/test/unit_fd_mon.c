/* Behaviour every monitor must provide. This file is built three times, with
 * MON_TYPE set to the poll, select and epoll monitor. */
#include "unit_helper.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/select.h>
#include <unistd.h>
#include "abstract_fd_mon.h"

/* ---- Control of the wait call ----
 * start_scheduler() has no stop function. The tests end it by making the wait
 * call fail after waits_left calls, or as soon as stop is set. */
static int waits_left;
static bool stop;
static int wait_calls;
static int eintr_at; /* the wait call that is interrupted; 0 = none */
static bool zero_timeout_seen;

/* true: the wrapper must return -1 without waiting */
static bool wait_must_fail(long timeout_us)
{
    wait_calls++;
    if (stop || waits_left-- <= 0)
    {
        errno = EBADF;
        return true;
    }
    if (timeout_us == 0)
    {
        zero_timeout_seen = true;
    }
    if (wait_calls == eintr_at)
    {
        errno = EINTR;
        return true;
    }
    return false;
}

int __real_poll(struct pollfd *fds, nfds_t count, int timeout);
int __wrap_poll(struct pollfd *fds, nfds_t count, int timeout)
{
    return wait_must_fail(timeout * 1000L) ? -1 : __real_poll(fds, count, timeout);
}

int __real_select(int n, fd_set *r, fd_set *w, fd_set *e, struct timeval *t);
int __wrap_select(int n, fd_set *r, fd_set *w, fd_set *e, struct timeval *t)
{
    return wait_must_fail(t->tv_sec * 1000000L + t->tv_usec) ? -1 : __real_select(n, r, w, e, t);
}

int __real_epoll_wait(int epfd, struct epoll_event *events, int max, int timeout);
int __wrap_epoll_wait(int epfd, struct epoll_event *events, int max, int timeout)
{
    return wait_must_fail(timeout * 1000L) ? -1 : __real_epoll_wait(epfd, events, max, timeout);
}

/* ---- One monitored file ---- */
struct file {
    int fd;            /* returned by open() */
    int opened, closed, reads, writes, exceptions, terminated;
    void *close_data;
    int unregister_fd; /* fd to unregister in on_read; -1 = none */
    bool keep_running; /* do not stop after an event */
    char name[16];
};

/* The file that the test unregisters. close() gets no other way to find it when
 * the monitor passes the wrong user_data. */
static struct file *unregistered;

static int on_open(const char *file_name, void *user_data)
{
    struct file *file = user_data;
    file->opened++;
    snprintf(file->name, sizeof(file->name), "%s", file_name);
    return file->fd;
}

static void on_close(int fd, void *user_data)
{
    unregistered->closed++;
    unregistered->close_data = user_data;
    close(fd);
}

static int on_read(scheduler_mon_t *mon, struct mon_event *event)
{
    struct file *file = event->user_data;
    file->reads++;
    stop = !file->keep_running;
    if (file->unregister_fd >= 0)
    {
        int fd = file->unregister_fd;
        file->unregister_fd = -1;
        unregister_handler(mon, fd);
    }
    return 0;
}

static int on_write(scheduler_mon_t *mon, struct mon_event *event)
{
    (void)mon;
    struct file *file = event->user_data;
    file->writes++;
    stop = !file->keep_running;
    return 0;
}

static int on_exception(scheduler_mon_t *mon, struct mon_event *event)
{
    (void)mon;
    struct file *file = event->user_data;
    file->exceptions++;
    stop = !file->keep_running;
    return 0;
}

static int on_terminate(scheduler_mon_t *mon, struct mon_event *event)
{
    (void)mon;
    ((struct file *)event->user_data)->terminated++;
    return 0;
}

static struct mon_event_handler handler = {
    .open = on_open,
    .close = on_close,
    .on_read = on_read,
    .on_write = on_write,
    .on_exception = on_exception,
    .on_terminate = on_terminate
};

static scheduler_mon_t *mon;
static int pipe_a[2], pipe_b[2];

static int setup(void **state)
{
    (void)state;
    ut_malloc_reset();
    waits_left = 3;
    stop = false;
    wait_calls = 0;
    eintr_at = 0;
    zero_timeout_seen = false;
    if (pipe(pipe_a) != 0 || pipe(pipe_b) != 0)
    {
        return -1;
    }
    mon = open_scheduler("test", MON_TYPE);
    return mon == NULL ? -1 : 0;
}

static int teardown(void **state)
{
    (void)state;
    for (int i = 0; i < 2; i++)
    {
        close(pipe_a[i]);
        close(pipe_b[i]);
    }
    /* The scheduler is not closed here: closing has its own tests, and a crash
     * in it would hide the result of this one. */
    return 0;
}

static struct file make_file(int fd)
{
    struct file file = {.fd = fd, .unregister_fd = -1};
    return file;
}

static void add_file(struct file *file, mon_open_mode_t mode, bool preset_fd)
{
    struct mon_request_info *info = make_request_info("file", &handler);
    set_request_open_mode(info, mode);
    set_request_user_data(info, file);
    if (preset_fd)
    {
        set_request_fd(info, file->fd);
    }
    assert_int_equal(register_handler(mon, info), 0);
    free(info); /* the monitor must keep its own copy */
}

static void put_byte(const int *pipe_fds)
{
    assert_int_equal(write(pipe_fds[1], "x", 1), 1);
}

static void test_read_event(void **state)
{
    (void)state;
    struct file file = make_file(pipe_a[0]);
    add_file(&file, eMON_OPEN_MODE_READ, false);
    put_byte(pipe_a);
    start_scheduler(mon);
    assert_int_equal(file.opened, 1);
    assert_string_equal(file.name, "file");
    assert_int_equal(file.reads, 1);
    assert_int_equal(file.writes, 0);
}

static void test_write_event(void **state)
{
    (void)state;
    struct file file = make_file(pipe_a[1]);
    add_file(&file, eMON_OPEN_MODE_WRITE, false);
    start_scheduler(mon);
    assert_int_equal(file.writes, 1);
    assert_int_equal(file.reads, 0);
}

static void test_preset_fd_is_not_opened(void **state)
{
    (void)state;
    struct file file = make_file(pipe_a[0]);
    add_file(&file, eMON_OPEN_MODE_READ, true);
    put_byte(pipe_a);
    start_scheduler(mon);
    assert_int_equal(file.opened, 0);
    assert_int_equal(file.reads, 1);
}

static void test_open_failure_is_retried(void **state)
{
    (void)state;
    struct file bad = make_file(-1);
    struct file good = make_file(pipe_a[0]);
    good.keep_running = true;
    add_file(&bad, eMON_OPEN_MODE_READ, false);
    add_file(&good, eMON_OPEN_MODE_READ, false);
    put_byte(pipe_a);
    waits_left = 1;
    start_scheduler(mon);
    assert_true(bad.opened >= 1);
    assert_int_equal(bad.reads, 0);
    assert_int_equal(good.reads, 1);
}

static void test_peer_close_is_reported(void **state)
{
    (void)state;
    struct file file = make_file(pipe_a[0]);
    add_file(&file, eMON_OPEN_MODE_READ, false);
    close(pipe_a[1]);
    start_scheduler(mon);
    /* select() reports end of file as readable, the others as a hang-up */
    assert_int_equal(file.reads + file.exceptions, 1);
}

static void test_fd_stays_open_between_loops(void **state)
{
    (void)state;
    struct file file = make_file(pipe_a[0]);
    add_file(&file, eMON_OPEN_MODE_READ, false);
    waits_left = 4;
    start_scheduler(mon);
    assert_int_equal(file.opened, 1);
    assert_int_not_equal(fcntl(pipe_a[0], F_GETFD), -1);
}

static void test_signal_does_not_stop_scheduler(void **state)
{
    (void)state;
    struct file file = make_file(pipe_a[0]);
    add_file(&file, eMON_OPEN_MODE_READ, false);
    put_byte(pipe_a);
    eintr_at = 1;
    start_scheduler(mon);
    assert_int_equal(file.reads, 1);
}

static void test_wait_never_busy_loops(void **state)
{
    (void)state;
    struct file file = make_file(pipe_a[0]);
    add_file(&file, eMON_OPEN_MODE_READ, false);
    start_scheduler(mon);
    assert_false(zero_timeout_seen);
}

static void test_wait_error_is_returned(void **state)
{
    (void)state;
    waits_left = 0;
    assert_int_equal(start_scheduler(mon), -1);
}

/* More handlers than the first size of the poll array (100) */
static void test_many_handlers(void **state)
{
    (void)state;
    enum { COUNT = 150 };
    static struct file files[COUNT];
    int total = 0;
    put_byte(pipe_a);
    for (int i = 0; i < COUNT; i++)
    {
        files[i] = make_file(dup(pipe_a[0]));
        files[i].keep_running = true;
        assert_true(files[i].fd > 0);
        add_file(&files[i], eMON_OPEN_MODE_READ, false);
    }
    waits_left = 1;
    start_scheduler(mon);
    for (int i = 0; i < COUNT; i++)
    {
        total += files[i].reads;
        close(files[i].fd);
    }
    assert_int_equal(total, COUNT);
}

static bool unregister_self(void)
{
    struct file file = make_file(pipe_a[0]);
    file.unregister_fd = pipe_a[0];
    file.keep_running = true;
    unregistered = &file;
    add_file(&file, eMON_OPEN_MODE_READ, false);
    if (write(pipe_a[1], "x", 1) != 1)
    {
        return false;
    }
    start_scheduler(mon);
    print_message("reads %d, terminated %d, closed %d, close user_data %s\n", file.reads, file.terminated,
                  file.closed, file.close_data == &file ? "correct" : "wrong");
    return file.reads == 1 && file.terminated == 1 && file.closed == 1 && file.close_data == &file;
}

static void test_unregister_closes_and_terminates(void **state)
{
    (void)state;
    assert_int_equal(ut_run_in_child(unregister_self), 0);
}

/* Both files are ready, and the first callback removes the other one */
static bool unregister_other(void)
{
    struct file first = make_file(pipe_a[0]);
    struct file second = make_file(pipe_b[0]);
    first.keep_running = second.keep_running = true;
    first.unregister_fd = pipe_b[0];
    unregistered = &second;
    add_file(&first, eMON_OPEN_MODE_READ, false);
    add_file(&second, eMON_OPEN_MODE_READ, false);
    if (write(pipe_a[1], "x", 1) != 1 || write(pipe_b[1], "x", 1) != 1)
    {
        return false;
    }
    waits_left = 1;
    start_scheduler(mon);
    print_message("first reads %d, second reads %d\n", first.reads, second.reads);
    return first.reads == 1 && second.reads == 0 && second.terminated == 1;
}

static void test_unregister_other_ready_handler(void **state)
{
    (void)state;
    assert_int_equal(ut_run_in_child(unregister_other), 0);
}

/* Data and a hang-up arrive together, and on_read removes the handler: no
 * other callback may run for it. */
static bool unregister_with_hangup(void)
{
    struct file file = make_file(pipe_a[0]);
    file.unregister_fd = pipe_a[0];
    file.keep_running = true;
    unregistered = &file;
    add_file(&file, eMON_OPEN_MODE_READ, false);
    if (write(pipe_a[1], "x", 1) != 1)
    {
        return false;
    }
    close(pipe_a[1]);
    waits_left = 1;
    start_scheduler(mon);
    print_message("reads %d, exceptions %d\n", file.reads, file.exceptions);
    return file.reads == 1 && file.exceptions == 0;
}

static void test_unregister_with_pending_hangup(void **state)
{
    (void)state;
    assert_int_equal(ut_run_in_child(unregister_with_hangup), 0);
}

static void test_unregister_unknown_fd(void **state)
{
    (void)state;
    struct file file = make_file(pipe_a[0]);
    add_file(&file, eMON_OPEN_MODE_READ, false);
    unregister_handler(mon, 9999);
    assert_int_equal(file.terminated, 0);
    assert_int_equal(file.closed, 0);
}

static void test_invalid_arguments(void **state)
{
    (void)state;
    struct mon_request_info *info = make_request_info("file", &handler);
    assert_int_equal(register_handler(NULL, info), -1);
    assert_int_equal(register_handler(mon, NULL), -1);
    assert_int_equal(unregister_handler(NULL, 1), -1);
    close_scheduler(NULL);
    assert_null(open_scheduler("bad", (mon_type_t)99));
    free(info);
}

static bool start_null(void)
{
    return start_scheduler(NULL) < 0;
}

static void test_start_null_scheduler(void **state)
{
    (void)state;
    assert_int_equal(ut_run_in_child(start_null), 0);
}

static bool close_with_handlers(void)
{
    struct file files[2] = {make_file(-1), make_file(-1)};
    add_file(&files[0], eMON_OPEN_MODE_READ, false);
    add_file(&files[1], eMON_OPEN_MODE_READ, false);
    close_scheduler(mon);
    return true;
}

static void test_close_with_handlers(void **state)
{
    (void)state;
    assert_int_equal(ut_run_in_child(close_with_handlers), 0);
}

static void test_close_releases_everything(void **state)
{
    (void)state;
    long memory = ut_malloc_balance();
    int fds = ut_count_open_fds();
    scheduler_mon_t *other = open_scheduler("other", MON_TYPE);
    assert_non_null(other);
    close_scheduler(other);
    assert_int_equal(ut_malloc_balance() - memory, 0);
    assert_int_equal(ut_count_open_fds() - fds, 0);
}

static void test_open_out_of_memory(void **state)
{
    (void)state;
#ifdef MON_IS_POLL
    const int allocations = 3;
#else
    const int allocations = 2;
#endif
    long leaked = 0;
    for (int nth = 1; nth <= allocations; nth++)
    {
        long before = ut_malloc_balance();
        ut_malloc_fail_at(nth);
        assert_null(open_scheduler("other", MON_TYPE));
        ut_malloc_fail_at(0);
        leaked += ut_malloc_balance() - before;
    }
    assert_int_equal(leaked, 0);
}

static void test_register_out_of_memory(void **state)
{
    (void)state;
    struct mon_request_info *info = make_request_info("file", &handler);
    ut_malloc_fail_at(1);
    assert_int_equal(register_handler(mon, info), -1);
    free(info);
}

#define MON_TEST(name) cmocka_unit_test_setup_teardown(name, setup, teardown)
int main(void)
{
    const struct CMUnitTest tests[] = {
        MON_TEST(test_read_event),
        MON_TEST(test_write_event),
        MON_TEST(test_preset_fd_is_not_opened),
        MON_TEST(test_open_failure_is_retried),
        MON_TEST(test_peer_close_is_reported),
        MON_TEST(test_fd_stays_open_between_loops),
        MON_TEST(test_signal_does_not_stop_scheduler),
        MON_TEST(test_wait_never_busy_loops),
        MON_TEST(test_wait_error_is_returned),
        MON_TEST(test_many_handlers),
        MON_TEST(test_unregister_closes_and_terminates),
        MON_TEST(test_unregister_other_ready_handler),
        MON_TEST(test_unregister_with_pending_hangup),
        MON_TEST(test_unregister_unknown_fd),
        MON_TEST(test_invalid_arguments),
        MON_TEST(test_start_null_scheduler),
        MON_TEST(test_close_with_handlers),
        MON_TEST(test_close_releases_everything),
        MON_TEST(test_open_out_of_memory),
        MON_TEST(test_register_out_of_memory),
    };
    return cmocka_run_group_tests(tests, NULL, NULL);
}
