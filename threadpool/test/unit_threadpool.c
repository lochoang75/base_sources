#include "unit_helper.h"
#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include "threadpool.h"

/* ---- Failure injection ---- */
static int create_fail_at;
static bool cond_init_fails;
static sem_t *post_on_shutdown;

int __real_pthread_create(pthread_t *thread, const pthread_attr_t *attr, void *(*fn)(void *), void *arg);
int __wrap_pthread_create(pthread_t *thread, const pthread_attr_t *attr, void *(*fn)(void *), void *arg)
{
    if (create_fail_at > 0 && --create_fail_at == 0)
    {
        return EAGAIN;
    }
    return __real_pthread_create(thread, attr, fn, arg);
}

int __real_pthread_cond_init(pthread_cond_t *cond, const pthread_condattr_t *attr);
int __wrap_pthread_cond_init(pthread_cond_t *cond, const pthread_condattr_t *attr)
{
    return cond_init_fails ? ENOMEM : __real_pthread_cond_init(cond, attr);
}

/* threadpool_destroy() broadcasts right after it sets the shutdown flag. The
 * blocked task is released there, so no sleep is needed. */
int __real_pthread_cond_broadcast(pthread_cond_t *cond);
int __wrap_pthread_cond_broadcast(pthread_cond_t *cond)
{
    if (post_on_shutdown != NULL)
    {
        sem_post(post_on_shutdown);
    }
    return __real_pthread_cond_broadcast(cond);
}

/* ---- Tasks ---- */
static int executed;
static sem_t started, release;
static threadpool_t *pool;
static int result_in_task;

static void count_task(void *arg)
{
    __atomic_add_fetch(&executed, *(int *)arg, __ATOMIC_SEQ_CST);
}

static void blocking_task(void *arg)
{
    (void)arg;
    sem_post(&started);
    sem_wait(&release);
}

static void add_after_shutdown_task(void *arg)
{
    blocking_task(arg);
    result_in_task = threadpool_add(pool, count_task, arg, 0);
}

static void destroy_after_shutdown_task(void *arg)
{
    blocking_task(arg);
    result_in_task = threadpool_destroy(pool, 0);
}

static int setup(void **state)
{
    (void)state;
    ut_malloc_reset();
    create_fail_at = 0;
    cond_init_fails = false;
    post_on_shutdown = NULL;
    executed = 0;
    result_in_task = 0;
    sem_init(&started, 0, 0);
    sem_init(&release, 0, 0);
    return 0;
}

static void test_create_argument_limits(void **state)
{
    (void)state;
    assert_null(threadpool_create(0, 1, 0));
    assert_null(threadpool_create(-1, 1, 0));
    assert_null(threadpool_create(MAX_THREADS + 1, 1, 0));
    assert_null(threadpool_create(1, 0, 0));
    assert_null(threadpool_create(1, MAX_QUEUE + 1, 0));

    pool = threadpool_create(MAX_THREADS, MAX_QUEUE, 0);
    assert_non_null(pool);
    assert_int_equal(threadpool_destroy(pool, 0), 0);
}

static void test_invalid_arguments(void **state)
{
    (void)state;
    int one = 1;
    assert_int_equal(threadpool_add(NULL, count_task, &one, 0), eTHREADPOOL_INVALID);
    assert_int_equal(threadpool_destroy(NULL, 0), eTHREADPOOL_INVALID);
    pool = threadpool_create(1, 1, 0);
    assert_int_equal(threadpool_add(pool, NULL, NULL, 0), eTHREADPOOL_INVALID);
    assert_int_equal(threadpool_destroy(pool, 0), 0);
}

static void test_graceful_shutdown_runs_every_task(void **state)
{
    (void)state;
    int one = 1;
    pool = threadpool_create(4, 1000, 0);
    assert_non_null(pool);
    for (int i = 0; i < 1000; i++)
    {
        assert_int_equal(threadpool_add(pool, count_task, &one, 0), 0);
    }
    assert_int_equal(threadpool_destroy(pool, eTHREADPOOL_GRACEFUL_FLAG), 0);
    assert_int_equal(executed, 1000);
    assert_int_equal(ut_malloc_balance(), 0);
}

static void test_queue_full(void **state)
{
    (void)state;
    int one = 1;
    pool = threadpool_create(1, 2, 0);
    assert_int_equal(threadpool_add(pool, blocking_task, NULL, 0), 0);
    sem_wait(&started);
    assert_int_equal(threadpool_add(pool, count_task, &one, 0), 0);
    assert_int_equal(threadpool_add(pool, count_task, &one, 0), 0);
    assert_int_equal(threadpool_add(pool, count_task, &one, 0), eTHREADPOOL_QUEUE_FULL);
    sem_post(&release);
    assert_int_equal(threadpool_destroy(pool, eTHREADPOOL_GRACEFUL_FLAG), 0);
    assert_int_equal(executed, 2);
}

static void test_forced_shutdown_drops_waiting_tasks(void **state)
{
    (void)state;
    int one = 1;
    pool = threadpool_create(1, 2, 0);
    assert_int_equal(threadpool_add(pool, blocking_task, NULL, 0), 0);
    sem_wait(&started);
    assert_int_equal(threadpool_add(pool, count_task, &one, 0), 0);
    post_on_shutdown = &release;
    assert_int_equal(threadpool_destroy(pool, 0), 0);
    assert_int_equal(executed, 0);
}

static void test_add_during_shutdown(void **state)
{
    (void)state;
    int one = 1;
    pool = threadpool_create(1, 2, 0);
    assert_int_equal(threadpool_add(pool, add_after_shutdown_task, &one, 0), 0);
    sem_wait(&started);
    post_on_shutdown = &release;
    assert_int_equal(threadpool_destroy(pool, eTHREADPOOL_GRACEFUL_FLAG), 0);
    assert_int_equal(result_in_task, eTHREADPOOL_SHUTDOWN);
    assert_int_equal(executed, 0);
}

/* Run in a child: the pool stays locked forever if this goes wrong */
static bool destroy_twice(void)
{
    pool = threadpool_create(1, 2, 0);
    threadpool_add(pool, destroy_after_shutdown_task, NULL, 0);
    sem_wait(&started);
    post_on_shutdown = &release;
    return threadpool_destroy(pool, 0) == 0 && result_in_task == eTHREADPOOL_SHUTDOWN;
}

static void test_second_destroy_does_not_deadlock(void **state)
{
    (void)state;
    assert_int_equal(ut_run_in_child(destroy_twice), 0);
}

static void test_create_failures_release_memory(void **state)
{
    (void)state;
    ut_malloc_fail_at(1);
    assert_null(threadpool_create(2, 2, 0));

    for (int nth = 1; nth <= 3; nth++)
    {
        create_fail_at = nth;
        assert_null(threadpool_create(3, 2, 0));
    }
    assert_int_equal(ut_malloc_balance(), 0);
}

static bool create_without_cond(void)
{
    cond_init_fails = true;
    return threadpool_create(2, 2, 0) == NULL && ut_malloc_balance() == 0;
}

static void test_cond_init_failure(void **state)
{
    (void)state;
    assert_int_equal(ut_run_in_child(create_without_cond), 0);
}

int main(void)
{
    const struct CMUnitTest tests[] = {
        cmocka_unit_test_setup(test_create_argument_limits, setup),
        cmocka_unit_test_setup(test_invalid_arguments, setup),
        cmocka_unit_test_setup(test_graceful_shutdown_runs_every_task, setup),
        cmocka_unit_test_setup(test_queue_full, setup),
        cmocka_unit_test_setup(test_forced_shutdown_drops_waiting_tasks, setup),
        cmocka_unit_test_setup(test_add_during_shutdown, setup),
        cmocka_unit_test_setup(test_second_destroy_does_not_deadlock, setup),
        cmocka_unit_test_setup(test_create_failures_release_memory, setup),
        cmocka_unit_test_setup(test_cond_init_failure, setup),
    };
    return cmocka_run_group_tests(tests, NULL, NULL);
}
