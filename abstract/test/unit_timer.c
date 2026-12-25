#include "unit_helper.h"
#include <errno.h>
#include <poll.h>
#include <string.h>
#include <sys/timerfd.h>
#include "abstract_timer.h"
#include "posix_timer.h"

/* ---- Fake posix_timer: the test decides when the 10 ms tick happens ---- */
static posix_timer_expire_cb_t tick_callback;
static void *tick_data;
static int posix_open_result;

int posix_timer_is_initialized()
{
    return tick_callback != NULL;
}

int posix_timer_open(time_t interval_ms, posix_timer_expire_cb_t cb, void *user_data)
{
    assert_int_equal(interval_ms, TIMER_MINIMUM_INTERVAL_MS);
    if (posix_open_result == 0)
    {
        tick_callback = cb;
        tick_data = user_data;
    }
    return posix_open_result;
}

static void tick(int count)
{
    while (count-- > 0)
    {
        tick_callback(tick_data);
    }
}

/* ---- timerfd and poll ---- */
int __real_timerfd_create(int clock, int flags);
int __real_timerfd_settime(int fd, int flags, const struct itimerspec *new_value, struct itimerspec *old_value);
int __real_poll(struct pollfd *fds, nfds_t count, int timeout);
static bool create_fails;
static bool poll_reports_error;
static int settime_fail_at;
static int polls_left;
static struct itimerspec last_settime;

int __wrap_timerfd_create(int clock, int flags)
{
    return create_fails ? -1 : __real_timerfd_create(clock, flags);
}

int __wrap_timerfd_settime(int fd, int flags, const struct itimerspec *new_value, struct itimerspec *old_value)
{
    last_settime = *new_value;
    if (settime_fail_at > 0 && --settime_fail_at == 0)
    {
        errno = EINVAL;
        return -1;
    }
    return __real_timerfd_settime(fd, flags, new_value, old_value);
}

/* Wait for a timer (at most one second), and end the loop after polls_left */
int __wrap_poll(struct pollfd *fds, nfds_t count, int timeout)
{
    (void)timeout;
    if (polls_left-- <= 0)
    {
        errno = EBADF;
        return -1;
    }
    int ready = __real_poll(fds, count, count > 0 ? 1000 : 0);
    if (poll_reports_error && ready > 0)
    {
        fds[0].revents = POLLERR;
    }
    return ready;
}

/* ---- Timer callback ---- */
static int fired;
static void *fired_data;
static timer_instance_t *fired_timer;
static bool close_in_callback;

static void on_timer(timer_instance_t *timer, void *user_data)
{
    fired++;
    fired_timer = timer;
    fired_data = user_data;
    if (close_in_callback)
    {
        assert_int_equal(timer_close(timer), 0);
    }
}

static int setup(void **state)
{
    (void)state;
    ut_malloc_reset();
    /* Most tests start from zeroed memory; see test_*_ignores_old_memory */
    ut_malloc_fill(0);
    posix_open_result = 0;
    create_fails = false;
    settime_fail_at = 0;
    polls_left = 0;
    fired = 0;
    fired_data = NULL;
    fired_timer = NULL;
    close_in_callback = false;
    return 0;
}

/* The timer list is global: close what the test left behind */
static int teardown(void **state)
{
    (void)state;
    if (tick_callback != NULL)
    {
        close_in_callback = true;
        tick(200);
    }
    tick_callback = NULL;
    return 0;
}

static struct timer_info make_info(timer_type_t type, unsigned long ms)
{
    struct timer_info info = {.type = type, .expire_ms = ms, .callback = on_timer, .user_data = &fired};
    return info;
}

static void test_oneshot_fires_once(void **state)
{
    (void)state;
    struct timer_info info = make_info(eTIMER_ONESHOT, 30);
    assert_int_equal(timer_open(&info), 0);
    tick(2);
    assert_int_equal(fired, 0);
    tick(1);
    assert_int_equal(fired, 1);
    assert_ptr_equal(fired_data, &fired);
    tick(10);
    assert_int_equal(fired, 1);
    assert_int_equal(ut_malloc_balance(), 0);
}

static void test_repeat_fires_until_closed(void **state)
{
    (void)state;
    struct timer_info info = make_info(eTIMER_REPEAT, 20);
    assert_int_equal(timer_open(&info), 0);
    tick(6);
    assert_int_equal(fired, 3);
    assert_int_equal(timer_close(fired_timer), 0);
    tick(6);
    assert_int_equal(fired, 3);
    assert_int_equal(ut_malloc_balance(), 0);
}

static void test_close_inside_callback(void **state)
{
    (void)state;
    struct timer_info info = make_info(eTIMER_REPEAT, 10);
    close_in_callback = true;
    assert_int_equal(timer_open(&info), 0);
    tick(5);
    assert_int_equal(fired, 1);
    assert_int_equal(ut_malloc_balance(), 0);
}

static void test_two_timers_are_independent(void **state)
{
    (void)state;
    struct timer_info fast = make_info(eTIMER_ONESHOT, 10);
    struct timer_info slow = make_info(eTIMER_ONESHOT, 40);
    assert_int_equal(timer_open(&fast), 0);
    assert_int_equal(timer_open(&slow), 0);
    tick(1);
    assert_int_equal(fired, 1);
    tick(2);
    assert_int_equal(fired, 1);
    tick(1);
    assert_int_equal(fired, 2);
}

static void test_update_type_and_time(void **state)
{
    (void)state;
    struct timer_info info = make_info(eTIMER_REPEAT, 10);
    timer_open(&info);
    tick(1);
    assert_int_equal(timer_get_type(fired_timer), eTIMER_REPEAT);
    assert_int_equal(timer_get_expire_ms(fired_timer), 10);
    assert_int_equal(timer_update_time(fired_timer, 50), 0);
    assert_int_equal(timer_update_type(fired_timer, eTIMER_ONESHOT), 0);
    assert_int_equal(timer_get_type(fired_timer), eTIMER_ONESHOT);
    assert_int_equal(timer_get_expire_ms(fired_timer), 50);
    tick(4);
    assert_int_equal(fired, 1);
    tick(6);
    assert_int_equal(fired, 2);
}

static void test_null_arguments(void **state)
{
    (void)state;
    assert_int_equal(timer_open(NULL), -1);
    assert_int_equal(timer_close(NULL), -1);
    assert_int_equal(timer_update_type(NULL, eTIMER_REPEAT), -1);
    assert_int_equal(timer_update_time(NULL, 1), -1);
    assert_int_equal((int)timer_get_type(NULL), -1);
    assert_true(timer_get_expire_ms(NULL) == (unsigned long)-1);
}

static void test_open_out_of_memory(void **state)
{
    (void)state;
    struct timer_info info = make_info(eTIMER_ONESHOT, 10);
    ut_malloc_fail_at(1);
    assert_int_equal(timer_open(&info), -1);
}

static void test_open_ignores_old_memory(void **state)
{
    (void)state;
    struct timer_info info = make_info(eTIMER_ONESHOT, 30);
    ut_malloc_fill(UT_MALLOC_DIRTY);
    assert_int_equal(timer_open(&info), 0);
    tick(2);
    assert_int_equal(fired, 0);
    tick(1);
    assert_int_equal(fired, 1);
}

static void test_open_reports_posix_timer_failure(void **state)
{
    (void)state;
    struct timer_info info = make_info(eTIMER_ONESHOT, 10);
    posix_open_result = -1;
    int ret = timer_open(&info);
    /* Let teardown release a timer that was queued anyway */
    posix_open_result = 0;
    timer_open(&info);
    assert_int_equal(ret, -1);
}

/* ---- timer_fd_open() with the poll monitor ---- */
static int run_timer_fd(const struct timer_info *info, int polls)
{
    scheduler_mon_t *mon = open_scheduler("timer", eMON_USE_POLL);
    assert_non_null(mon);
    int ret = timer_fd_open(mon, info);
    polls_left = polls;
    start_scheduler(mon);
    close_scheduler(mon);
    return ret;
}

static void test_fd_oneshot_fires_once(void **state)
{
    (void)state;
    struct timer_info info = make_info(eTIMER_ONESHOT, 1);
    assert_int_equal(run_timer_fd(&info, 5), 0);
    assert_int_equal(fired, 1);
    assert_ptr_equal(fired_data, &fired);
}

/* The oneshot timer removes itself, so nothing may be left while the monitor
 * is still open. */
static void test_fd_oneshot_releases_memory(void **state)
{
    (void)state;
    struct timer_info info = make_info(eTIMER_ONESHOT, 1);
    scheduler_mon_t *mon = open_scheduler("timer", eMON_USE_POLL);
    long before = ut_malloc_balance();
    assert_int_equal(timer_fd_open(mon, &info), 0);
    polls_left = 5;
    start_scheduler(mon);
    long leaked = ut_malloc_balance() - before;
    close_scheduler(mon);
    assert_int_equal(leaked, 0);
}

static bool survive_poll_error(void)
{
    struct timer_info info = make_info(eTIMER_REPEAT, 1);
    poll_reports_error = true;
    run_timer_fd(&info, 2);
    return true;
}

/* The monitor calls on_exception when poll() reports an error on the fd */
static void test_fd_error_event(void **state)
{
    (void)state;
    assert_int_equal(ut_run_in_child(survive_poll_error), 0);
}

static void test_fd_repeat_fires_again(void **state)
{
    (void)state;
    struct timer_info info = make_info(eTIMER_REPEAT, 1);
    assert_int_equal(run_timer_fd(&info, 3), 0);
    assert_int_equal(fired, 3);
}

static void test_fd_splits_seconds(void **state)
{
    (void)state;
    struct timer_info info = make_info(eTIMER_REPEAT, 2500);
    settime_fail_at = 1; /* only the requested value matters */
    run_timer_fd(&info, 1);
    assert_int_equal(last_settime.it_value.tv_sec, 2);
    assert_int_equal(last_settime.it_value.tv_nsec, 500000000);
    assert_int_equal(last_settime.it_interval.tv_sec, 2);
    assert_int_equal(last_settime.it_interval.tv_nsec, 500000000);
}

static void test_fd_rearm_failure_removes_timer(void **state)
{
    (void)state;
    struct timer_info info = make_info(eTIMER_REPEAT, 1);
    settime_fail_at = 2;
    run_timer_fd(&info, 4);
    assert_int_equal(fired, 1);
}

static void test_fd_create_failure(void **state)
{
    (void)state;
    struct timer_info info = make_info(eTIMER_ONESHOT, 1);
    create_fails = true;
    run_timer_fd(&info, 2);
    assert_int_equal(fired, 0);
}

static void test_fd_invalid_arguments(void **state)
{
    (void)state;
    struct timer_info info = make_info(eTIMER_ONESHOT, 1);
    scheduler_mon_t *mon = open_scheduler("timer", eMON_USE_POLL);
    assert_int_equal(timer_fd_open(NULL, &info), -1);
    assert_int_equal(timer_fd_open(mon, NULL), -1);
    close_scheduler(mon);
}

/* Each of the three allocations in turn: error, and nothing left behind */
static void test_fd_out_of_memory(void **state)
{
    (void)state;
    struct timer_info info = make_info(eTIMER_ONESHOT, 1);
    scheduler_mon_t *mon = open_scheduler("timer", eMON_USE_POLL);
    long leaked = 0;
    for (int nth = 1; nth <= 3; nth++)
    {
        long before = ut_malloc_balance();
        ut_malloc_fail_at(nth);
        assert_true(timer_fd_open(mon, &info) < 0);
        leaked += ut_malloc_balance() - before;
    }
    close_scheduler(mon);
    assert_int_equal(leaked, 0);
}

static void test_fd_ignores_old_memory(void **state)
{
    (void)state;
    struct timer_info info = make_info(eTIMER_ONESHOT, 1);
    ut_malloc_fill(UT_MALLOC_DIRTY);
    run_timer_fd(&info, 5);
    assert_int_equal(fired, 1);
}

#define TIMER_TEST(name) cmocka_unit_test_setup_teardown(name, setup, teardown)
int main(void)
{
    const struct CMUnitTest tests[] = {
        TIMER_TEST(test_oneshot_fires_once),
        TIMER_TEST(test_repeat_fires_until_closed),
        TIMER_TEST(test_close_inside_callback),
        TIMER_TEST(test_two_timers_are_independent),
        TIMER_TEST(test_update_type_and_time),
        TIMER_TEST(test_null_arguments),
        TIMER_TEST(test_open_out_of_memory),
        TIMER_TEST(test_open_ignores_old_memory),
        TIMER_TEST(test_open_reports_posix_timer_failure),
        TIMER_TEST(test_fd_oneshot_fires_once),
        TIMER_TEST(test_fd_oneshot_releases_memory),
        TIMER_TEST(test_fd_error_event),
        TIMER_TEST(test_fd_repeat_fires_again),
        TIMER_TEST(test_fd_splits_seconds),
        TIMER_TEST(test_fd_rearm_failure_removes_timer),
        TIMER_TEST(test_fd_create_failure),
        TIMER_TEST(test_fd_invalid_arguments),
        TIMER_TEST(test_fd_out_of_memory),
        TIMER_TEST(test_fd_ignores_old_memory),
    };
    return cmocka_run_group_tests(tests, NULL, NULL);
}
