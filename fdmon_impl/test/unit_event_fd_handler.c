/* The eventfd wake-up handler on its own, registered to a fake monitor. */
#include "unit_helper.h"
#include <errno.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <unistd.h>
#include "event_fd_handler.h"

static bool eventfd_fails;
int __real_eventfd(unsigned int count, int flags);
int __wrap_eventfd(unsigned int count, int flags)
{
    if (eventfd_fails)
    {
        errno = EMFILE;
        return -1;
    }
    return __real_eventfd(count, flags);
}

/* ---- Fake monitor: keeps what was registered ---- */
static struct {
    int calls;
    int fd;
    mon_open_mode_t mode;
    struct mon_event_handler *handler;
    void *user_data;
} registered;

static int fake_register(struct scheduler_action *action, struct mon_request_info *info)
{
    (void)action;
    registered.calls++;
    registered.fd = info->fd;
    registered.mode = info->open_mode;
    registered.handler = info->handler;
    registered.user_data = info->user_data;
    return 0;
}

static struct scheduler_action fake_action = {.handler_register = fake_register};

static int callback_calls;
static void *callback_data;
static int user_value;

static void on_wakeup(void *user_data)
{
    callback_calls++;
    callback_data = user_data;
}

static event_fd_handler_t *evfd;

static int setup(void **state)
{
    (void)state;
    ut_malloc_reset();
    eventfd_fails = false;
    callback_calls = 0;
    callback_data = NULL;
    memset(&registered, 0, sizeof(registered));
    evfd = make_new_event_fd_handler(on_wakeup, &user_value);
    return evfd != NULL && register_event_fd_to_action(&fake_action, evfd) == 0 ? 0 : -1;
}

static int teardown(void **state)
{
    (void)state;
    destroy_event_fd_handler(evfd);
    return 0;
}

static bool is_readable(void)
{
    struct pollfd item = {.fd = registered.fd, .events = POLLIN};
    return poll(&item, 1, 0) == 1;
}

/* What the monitor does when the eventfd is readable */
static int deliver_read(void)
{
    struct mon_event event = {.fd = registered.fd, .user_data = registered.user_data};
    return registered.handler->on_read(NULL, &event);
}

static void test_registers_readable_open_fd(void **state)
{
    (void)state;
    assert_int_equal(registered.calls, 1);
    assert_true(registered.fd > 0);
    assert_int_equal(registered.mode, eMON_OPEN_MODE_READ);
    assert_ptr_equal(registered.user_data, evfd);
    assert_false(is_readable());
}

static bool trigger_runs_callback(void)
{
    if (event_fd_trigger_new_event(evfd, 1) != 0 || !is_readable())
    {
        return false;
    }
    return deliver_read() == 0 && callback_calls == 1 && callback_data == &user_value;
}

static void test_trigger_runs_callback(void **state)
{
    (void)state;
    assert_int_equal(ut_run_in_child(trigger_runs_callback), 0);
}

static bool many_triggers_give_one_wakeup(void)
{
    for (int i = 0; i < 3; i++)
    {
        if (event_fd_trigger_new_event(evfd, 1) != 0)
        {
            return false;
        }
    }
    return deliver_read() == 0 && callback_calls == 1 && !is_readable();
}

static void test_many_triggers_give_one_wakeup(void **state)
{
    (void)state;
    assert_int_equal(ut_run_in_child(many_triggers_give_one_wakeup), 0);
}

/* A full counter means that a wake-up is already pending: not an error */
static void test_trigger_with_full_counter(void **state)
{
    (void)state;
    assert_int_equal(event_fd_trigger_new_event(evfd, UINT64_MAX - 1), 0);
    assert_int_equal(event_fd_trigger_new_event(evfd, 1), 0);
    assert_true(is_readable());
}

static void test_trigger_after_close_fails(void **state)
{
    (void)state;
    registered.handler->close(registered.fd, registered.user_data);
    assert_int_equal(event_fd_trigger_new_event(evfd, 1), -1);
}

static void test_register_does_not_leak(void **state)
{
    (void)state;
    long before = ut_malloc_balance();
    assert_int_equal(register_event_fd_to_action(&fake_action, evfd), 0);
    assert_int_equal(ut_malloc_balance() - before, 0);
}

static void test_register_errors(void **state)
{
    (void)state;
    assert_int_equal(register_event_fd_to_action(NULL, evfd), -1);
    assert_int_equal(register_event_fd_to_action(&fake_action, NULL), -1);
    ut_malloc_fail_at(1);
    assert_int_equal(register_event_fd_to_action(&fake_action, evfd), -1);
    assert_int_equal(registered.calls, 1);
}

static void test_make_errors(void **state)
{
    (void)state;
    long memory = ut_malloc_balance();
    assert_null(make_new_event_fd_handler(NULL, NULL));
    ut_malloc_fail_at(1);
    assert_null(make_new_event_fd_handler(on_wakeup, NULL));
    ut_malloc_fail_at(0);
    eventfd_fails = true;
    assert_null(make_new_event_fd_handler(on_wakeup, NULL));
    assert_int_equal(ut_malloc_balance() - memory, 0);
}

static void test_destroy_releases_everything(void **state)
{
    (void)state;
    long memory = ut_malloc_balance();
    int fds = ut_count_open_fds();
    destroy_event_fd_handler(make_new_event_fd_handler(on_wakeup, NULL));
    destroy_event_fd_handler(NULL);
    assert_int_equal(ut_malloc_balance() - memory, 0);
    assert_int_equal(ut_count_open_fds() - fds, 0);
}

/* ---- The remaining callbacks that the monitor can call ---- */
static bool read_without_event_fails(void)
{
    return deliver_read() == -1; /* nothing was written: EAGAIN */
}

static void test_read_without_event_fails(void **state)
{
    (void)state;
    assert_int_equal(ut_run_in_child(read_without_event_fails), 0);
}

static void test_open_makes_new_fd(void **state)
{
    (void)state;
    close(registered.fd); /* open() replaces it */
    registered.fd = registered.handler->open("event_fd", registered.user_data);
    assert_true(registered.fd > 0);
    assert_int_equal(event_fd_trigger_new_event(evfd, 1), 0);
    assert_true(is_readable());
}

static void test_open_failure(void **state)
{
    (void)state;
    close(registered.fd);
    eventfd_fails = true;
    assert_int_equal(registered.handler->open("event_fd", registered.user_data), -1);
    assert_int_equal(event_fd_trigger_new_event(evfd, 1), -1);
}

static void test_write_event_is_ignored(void **state)
{
    (void)state;
    struct mon_event event = {.fd = registered.fd, .user_data = registered.user_data};
    assert_int_equal(registered.handler->on_write(NULL, &event), 0);
    assert_int_equal(callback_calls, 0);
}

static void test_exception_without_scheduler_fails(void **state)
{
    (void)state;
    struct mon_event event = {.fd = registered.fd, .user_data = registered.user_data};
    assert_int_equal(registered.handler->on_exception(NULL, &event), -1);
}

/* The monitor calls close() and then on_terminate(), which frees the handler */
static void test_terminate_releases_handler(void **state)
{
    (void)state;
    int fds = ut_count_open_fds();
    long memory = ut_malloc_balance();
    struct mon_event event = {.fd = registered.fd, .user_data = registered.user_data};
    registered.handler->close(registered.fd, registered.user_data);
    assert_int_equal(registered.handler->on_terminate(NULL, &event), 0);
    evfd = NULL; /* freed, so teardown must not use it */
    assert_int_equal(ut_malloc_balance() - memory, -1);
    assert_int_equal(ut_count_open_fds() - fds, -1);
}

#define EVFD_TEST(name) cmocka_unit_test_setup_teardown(name, setup, teardown)
int main(void)
{
    const struct CMUnitTest tests[] = {
        EVFD_TEST(test_registers_readable_open_fd),
        EVFD_TEST(test_trigger_runs_callback),
        EVFD_TEST(test_many_triggers_give_one_wakeup),
        EVFD_TEST(test_trigger_with_full_counter),
        EVFD_TEST(test_trigger_after_close_fails),
        EVFD_TEST(test_register_does_not_leak),
        EVFD_TEST(test_register_errors),
        EVFD_TEST(test_make_errors),
        EVFD_TEST(test_destroy_releases_everything),
        EVFD_TEST(test_read_without_event_fails),
        EVFD_TEST(test_open_makes_new_fd),
        EVFD_TEST(test_open_failure),
        EVFD_TEST(test_write_event_is_ignored),
        EVFD_TEST(test_exception_without_scheduler_fails),
        EVFD_TEST(test_terminate_releases_handler),
    };
    return cmocka_run_group_tests(tests, NULL, NULL);
}
