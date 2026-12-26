#include "unit_helper.h"
#include <signal.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#include "signal_handler.h"

/* The handler ends the process with raise(), which skips the normal exit.
 * Write the coverage data first. */
extern void __gcov_dump(void);
int __real_raise(int sig);
int __wrap_raise(int sig)
{
    __gcov_dump();
    return __real_raise(sig);
}

static int signal_under_test;

static bool receive_signal(void)
{
    const struct rlimit no_core = {0, 0};
    setrlimit(RLIMIT_CORE, &no_core);
    signal_handler_init();
    kill(getpid(), signal_under_test);
    return false; /* the signal must not be survived */
}

static void test_fatal_signals_still_end_the_process(void **state)
{
    (void)state;
    const int signals[] = {SIGTERM, SIGABRT, SIGFPE, SIGILL, SIGINT, SIGSEGV};
    for (size_t i = 0; i < sizeof(signals) / sizeof(signals[0]); i++)
    {
        signal_under_test = signals[i];
        int status = ut_run_in_child(receive_signal);
        assert_true(WIFSIGNALED(status));
        assert_int_equal(WTERMSIG(status), signals[i]);
    }
}

static bool all_handlers_installed(void)
{
    const int signals[] = {SIGTERM, SIGABRT, SIGFPE, SIGILL, SIGINT, SIGSEGV};
    signal_handler_init();
    for (size_t i = 0; i < sizeof(signals) / sizeof(signals[0]); i++)
    {
        struct sigaction action;
        sigaction(signals[i], NULL, &action);
        if (action.sa_handler == SIG_DFL || action.sa_handler == SIG_IGN)
        {
            return false;
        }
    }
    return true;
}

static void test_handlers_are_installed(void **state)
{
    (void)state;
    assert_int_equal(ut_run_in_child(all_handlers_installed), 0);
}

static bool survive_sigpipe(void)
{
    signal_handler_init();
    kill(getpid(), SIGPIPE);
    return true;
}

static void test_sigpipe_is_ignored(void **state)
{
    (void)state;
    assert_int_equal(ut_run_in_child(survive_sigpipe), 0);
}

int main(void)
{
    const struct CMUnitTest tests[] = {
        cmocka_unit_test(test_fatal_signals_still_end_the_process),
        cmocka_unit_test(test_handlers_are_installed),
        cmocka_unit_test(test_sigpipe_is_ignored),
    };
    return cmocka_run_group_tests(tests, NULL, NULL);
}
