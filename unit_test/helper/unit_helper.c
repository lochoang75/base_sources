#include "unit_helper.h"
#include <dirent.h>
#include <errno.h>
#include <malloc.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

void *__real_malloc(size_t size);
void __real_free(void *ptr);

static int fill_byte = UT_MALLOC_DIRTY;
static int fail_countdown = 0;
static long balance = 0;

void ut_malloc_reset(void)
{
    fill_byte = UT_MALLOC_DIRTY;
    fail_countdown = 0;
    __atomic_store_n(&balance, 0, __ATOMIC_SEQ_CST);
}

void ut_malloc_fill(int byte)
{
    fill_byte = byte;
}

void ut_malloc_fail_at(int nth)
{
    fail_countdown = nth;
}

long ut_malloc_balance(void)
{
    return __atomic_load_n(&balance, __ATOMIC_SEQ_CST);
}

void *__wrap_malloc(size_t size)
{
    if (fail_countdown > 0 && --fail_countdown == 0)
    {
        errno = ENOMEM;
        return NULL;
    }
    void *ptr = __real_malloc(size);
    if (ptr != NULL)
    {
        memset(ptr, fill_byte, size);
        __atomic_add_fetch(&balance, 1, __ATOMIC_SEQ_CST);
    }
    return ptr;
}

void __wrap_free(void *ptr)
{
    if (ptr != NULL)
    {
        /* volatile: the compiler must not drop writes to memory being freed */
        volatile unsigned char *bytes = ptr;
        size_t size = malloc_usable_size(ptr);
        for (size_t i = 0; i < size; i++)
        {
            bytes[i] = 0xDD;
        }
        __atomic_sub_fetch(&balance, 1, __ATOMIC_SEQ_CST);
    }
    __real_free(ptr);
}

int ut_run_in_child(bool (*fn)(void))
{
    fflush(NULL);
    pid_t pid = fork();
    if (pid == 0)
    {
        const int signals[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT, SIGALRM};
        for (size_t i = 0; i < sizeof(signals) / sizeof(signals[0]); i++)
        {
            signal(signals[i], SIG_DFL);
        }
        alarm(3);
        /* exit(), not _exit(): coverage data is written at exit */
        exit(fn() ? 0 : 1);
    }
    int status = -1;
    if (pid < 0 || waitpid(pid, &status, 0) != pid)
    {
        return -1;
    }
    if (WIFSIGNALED(status))
    {
        print_message("child killed by signal %d (%s)\n", WTERMSIG(status), strsignal(WTERMSIG(status)));
    }
    return status;
}

int ut_count_open_fds(void)
{
    int count = 0;
    DIR *dir = opendir("/proc/self/fd");
    while (dir != NULL && readdir(dir) != NULL)
    {
        count++;
    }
    if (dir != NULL)
    {
        closedir(dir);
    }
    return count;
}
