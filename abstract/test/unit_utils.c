#include "unit_helper.h"
#include <errno.h>
#include <string.h>
#include "abstract_utils.h"
#include "abstract_string_helper.h"

/* nanosleep() is replaced, so nothing really sleeps */
static struct timespec requested[4];
static int sleep_calls;
static int first_errno;

int __wrap_nanosleep(const struct timespec *req, struct timespec *rem)
{
    assert_in_range(sleep_calls, 0, 3);
    requested[sleep_calls++] = *req;
    if (sleep_calls == 1 && first_errno != 0)
    {
        rem->tv_sec = 0;
        rem->tv_nsec = 42;
        errno = first_errno;
        return -1;
    }
    return 0;
}

static int setup(void **state)
{
    (void)state;
    memset(requested, 0, sizeof(requested));
    sleep_calls = 0;
    first_errno = 0;
    return 0;
}

static void assert_slept(time_t sec, long nsec)
{
    assert_int_equal(sleep_calls, 1);
    assert_int_equal(requested[0].tv_sec, sec);
    assert_int_equal(requested[0].tv_nsec, nsec);
}

static void test_sleep_us(void **state)
{
    (void)state;
    safe_sleep_us(1999999);
    assert_slept(1, 999999000);
}

static void test_sleep_zero(void **state)
{
    (void)state;
    safe_sleep_us(0);
    assert_slept(0, 0);
}

static void test_sleep_ms(void **state)
{
    (void)state;
    safe_sleep_ms(1500);
    assert_slept(1, 500000000);
}

static void test_sleep_secs(void **state)
{
    (void)state;
    safe_sleep_secs(3);
    assert_slept(3, 0);
}

static void test_sleep_resumes_after_signal(void **state)
{
    (void)state;
    first_errno = EINTR;
    safe_sleep_secs(3);
    assert_int_equal(sleep_calls, 2);
    assert_int_equal(requested[1].tv_sec, 0);
    assert_int_equal(requested[1].tv_nsec, 42);
}

static void test_sleep_stops_on_other_error(void **state)
{
    (void)state;
    first_errno = EINVAL;
    safe_sleep_secs(3);
    assert_int_equal(sleep_calls, 1);
}

static void test_fd_mon_to_string(void **state)
{
    (void)state;
    assert_string_equal(fd_mon_to_string(eMON_USE_POLL), "FD_MON_USE_POLL");
    assert_string_equal(fd_mon_to_string(eMON_USE_SELECT), "FD_MON_USE_SELECT");
    assert_string_equal(fd_mon_to_string(eMON_USE_EPOLL), "FD_MON_USE_EPOLL");
    assert_string_equal(fd_mon_to_string((mon_type_t)99), "UNKNOWN_FD_MON");
}

int main(void)
{
    const struct CMUnitTest tests[] = {
        cmocka_unit_test_setup(test_sleep_us, setup),
        cmocka_unit_test_setup(test_sleep_zero, setup),
        cmocka_unit_test_setup(test_sleep_ms, setup),
        cmocka_unit_test_setup(test_sleep_secs, setup),
        cmocka_unit_test_setup(test_sleep_resumes_after_signal, setup),
        cmocka_unit_test_setup(test_sleep_stops_on_other_error, setup),
        cmocka_unit_test(test_fd_mon_to_string),
    };
    return cmocka_run_group_tests(tests, NULL, NULL);
}
