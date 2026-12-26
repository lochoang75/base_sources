#include "unit_helper.h"
#include <errno.h>
#include <signal.h>
#include <string.h>
#include "posix_timer.h"

/* The kernel timer is replaced; a tick is simulated with raise(SIGRTMIN) */
static bool create_fails, settime_fails;
static int create_calls, delete_calls;
static struct itimerspec armed;
static bool default_action_at_delete;

int __wrap_timer_create(clockid_t clock, struct sigevent *event, timer_t *id)
{
    assert_int_equal(clock, CLOCK_MONOTONIC);
    assert_int_equal(event->sigev_notify, SIGEV_SIGNAL);
    assert_int_equal(event->sigev_signo, SIGRTMIN);
    create_calls++;
    *id = (timer_t)1;
    return create_fails ? -1 : 0;
}

int __wrap_timer_settime(timer_t id, int flags, const struct itimerspec *new_value, struct itimerspec *old_value)
{
    (void)id;
    (void)flags;
    (void)old_value;
    armed = *new_value;
    return settime_fails ? -1 : 0;
}

int __wrap_timer_delete(timer_t id)
{
    (void)id;
    struct sigaction current;
    sigaction(SIGRTMIN, NULL, &current);
    default_action_at_delete = current.sa_handler == SIG_DFL;
    delete_calls++;
    return 0;
}

static int ticks;
static void on_tick(void *user_data)
{
    assert_ptr_equal(user_data, &ticks);
    ticks++;
}

static int setup(void **state)
{
    (void)state;
    create_fails = settime_fails = default_action_at_delete = false;
    memset(&armed, 0, sizeof(armed));
    ticks = 0;
    create_calls = delete_calls = 0;
    return 0;
}

static int teardown(void **state)
{
    (void)state;
    posix_timer_close();
    return 0;
}

static void test_open_and_tick(void **state)
{
    (void)state;
    assert_false(posix_timer_is_initialized());
    assert_int_equal(posix_timer_open(10, on_tick, &ticks), 0);
    assert_true(posix_timer_is_initialized());
    assert_int_equal(armed.it_value.tv_sec, 0);
    assert_int_equal(armed.it_value.tv_nsec, 10000000);
    assert_int_equal(armed.it_interval.tv_nsec, 10000000);
    raise(SIGRTMIN);
    raise(SIGRTMIN);
    assert_int_equal(ticks, 2);
}

static void test_interval_seconds_are_set(void **state)
{
    (void)state;
    assert_int_equal(posix_timer_open(2500, on_tick, &ticks), 0);
    assert_int_equal(armed.it_value.tv_sec, 2);
    assert_int_equal(armed.it_value.tv_nsec, 500000000);
    assert_int_equal(armed.it_interval.tv_sec, 2);
}

static void test_second_open_is_rejected(void **state)
{
    (void)state;
    assert_int_equal(posix_timer_open(10, on_tick, &ticks), 0);
    assert_int_equal(posix_timer_open(10, on_tick, &ticks), -1);
    assert_int_equal(create_calls, 1);
}

static void test_close_and_reopen(void **state)
{
    (void)state;
    posix_timer_close();
    assert_int_equal(delete_calls, 0);
    assert_int_equal(posix_timer_open(10, on_tick, &ticks), 0);
    posix_timer_close();
    assert_int_equal(delete_calls, 1);
    assert_false(posix_timer_is_initialized());
    assert_int_equal(posix_timer_open(10, on_tick, &ticks), 0);
}

static void test_create_failure(void **state)
{
    (void)state;
    create_fails = true;
    assert_int_equal(posix_timer_open(10, on_tick, &ticks), -1);
    assert_false(posix_timer_is_initialized());
}

static void test_settime_failure_deletes_timer(void **state)
{
    (void)state;
    settime_fails = true;
    assert_int_equal(posix_timer_open(10, on_tick, &ticks), -1);
    assert_false(posix_timer_is_initialized());
    assert_int_equal(delete_calls, 1);
}

/* The default action of SIGRTMIN ends the process, so the timer must be gone
 * before the handler is removed. */
static void test_close_deletes_timer_before_handler(void **state)
{
    (void)state;
    assert_int_equal(posix_timer_open(10, on_tick, &ticks), 0);
    posix_timer_close();
    assert_false(default_action_at_delete);
}

#define PT_TEST(name) cmocka_unit_test_setup_teardown(name, setup, teardown)
int main(void)
{
    const struct CMUnitTest tests[] = {
        PT_TEST(test_open_and_tick),
        PT_TEST(test_interval_seconds_are_set),
        PT_TEST(test_second_open_is_rejected),
        PT_TEST(test_close_and_reopen),
        PT_TEST(test_create_failure),
        PT_TEST(test_settime_failure_deletes_timer),
        PT_TEST(test_close_deletes_timer_before_handler),
    };
    return cmocka_run_group_tests(tests, NULL, NULL);
}
