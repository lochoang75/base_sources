#include "unit_helper.h"
#include <string.h>
#include "socket_data.h"

static int setup(void **state)
{
    (void)state;
    ut_malloc_reset();
    return 0;
}

static void assert_content(socket_data_t *data, const char *expected, size_t size)
{
    char buffer[32];
    size_t count = 0;
    assert_int_equal(socket_data_get_data(data, buffer, sizeof(buffer), &count), kSUCCESS);
    assert_int_equal(count, size);
    assert_memory_equal(buffer, expected, size);
}

static void test_alloc_with_data(void **state)
{
    (void)state;
    socket_data_t *data = socket_data_alloc_with_data("hello", 5);
    assert_non_null(data);
    assert_content(data, "hello", 5);
    socket_data_destroy(data);
    assert_int_equal(ut_malloc_balance(), 0);
}

static void test_get_data_errors(void **state)
{
    (void)state;
    char buffer[8];
    size_t count = 0;
    socket_data_t *data = socket_data_alloc_with_data("hello", 5);
    assert_int_equal(socket_data_get_data(NULL, buffer, sizeof(buffer), &count), kINVALID_INPUT);
    assert_int_equal(socket_data_get_data(data, NULL, sizeof(buffer), &count), kINVALID_INPUT);
    assert_int_equal(socket_data_get_data(data, buffer, 4, &count), kINVALID_INPUT);
    assert_int_equal(socket_data_get_data(data, buffer, 5, &count), kSUCCESS);
    socket_data_destroy(data);
}

static void test_ref_data(void **state)
{
    (void)state;
    char *buffer = NULL;
    size_t count = 0;
    socket_data_t *data = socket_data_alloc_with_data("hello", 5);
    assert_int_equal(socket_data_ref_data(data, &buffer, &count), kSUCCESS);
    assert_int_equal(count, 5);
    buffer[0] = 'j';
    assert_content(data, "jello", 5);
    assert_int_equal(socket_data_ref_data(NULL, &buffer, &count), kINVALID_MEM);
    socket_data_destroy(data);
}

static void test_set_data(void **state)
{
    (void)state;
    socket_data_t *data = socket_data_alloc_with_data("hello", 5);
    assert_int_equal(socket_data_set_data(data, "world", 5), kSUCCESS);
    assert_content(data, "world", 5);
    assert_int_equal(socket_data_set_data(NULL, "x", 1), kINVALID_INPUT);
    assert_int_equal(socket_data_set_data(data, NULL, 1), kINVALID_INPUT);
    assert_int_equal(socket_data_set_data(data, "too long", 8), kINVALID_INPUT);
    assert_content(data, "world", 5);
    socket_data_destroy(data);
}

static void test_set_data_after_alloc_empty(void **state)
{
    (void)state;
    socket_data_t *data = socket_data_alloc_empty(5);
    assert_non_null(data);
    int ret = socket_data_set_data(data, "hello", 5);
    assert_int_equal(ret, kSUCCESS);
    assert_content(data, "hello", 5);
    socket_data_destroy(data);
}

static void test_addresses_and_clone(void **state)
{
    (void)state;
    assert_int_equal(socket_data_set_src_addr(NULL, 1), kINVALID_MEM);
    assert_int_equal(socket_data_set_dest_addr(NULL, 1), kINVALID_MEM);

    socket_data_t *data = socket_data_alloc_with_data("hello", 5);
    assert_int_equal(socket_data_set_src_addr(data, 11), kSUCCESS);
    assert_int_equal(socket_data_set_dest_addr(data, 22), kSUCCESS);
    socket_data_t *clone = socket_data_clone_inst(data);
    assert_non_null(clone);
    assert_ptr_not_equal(clone, data);
    /* There are no address getters; compare the two address fields directly */
    assert_memory_equal(clone, data, 2 * sizeof(int32_t));
    socket_data_destroy(data);
    assert_content(clone, "hello", 5);
    socket_data_destroy(clone);
}

static void test_alloc_out_of_memory_returns_null(void **state)
{
    (void)state;
    ut_malloc_fail_at(1);
    assert_null(socket_data_alloc_empty(5));
}

static void test_clone_null_returns_null(void **state)
{
    (void)state;
    assert_null(socket_data_clone_inst(NULL));
}

static bool alloc_with_data_out_of_memory(void)
{
    ut_malloc_fail_at(1);
    return socket_data_alloc_with_data("hello", 5) == NULL;
}

static bool clone_out_of_memory(void)
{
    socket_data_t *data = socket_data_alloc_with_data("hello", 5);
    ut_malloc_fail_at(1);
    return socket_data_clone_inst(data) == NULL;
}

static void test_copies_out_of_memory_return_null(void **state)
{
    (void)state;
    assert_int_equal(ut_run_in_child(alloc_with_data_out_of_memory), 0);
    assert_int_equal(ut_run_in_child(clone_out_of_memory), 0);
}

int main(void)
{
    const struct CMUnitTest tests[] = {
        cmocka_unit_test_setup(test_alloc_with_data, setup),
        cmocka_unit_test_setup(test_get_data_errors, setup),
        cmocka_unit_test_setup(test_ref_data, setup),
        cmocka_unit_test_setup(test_set_data, setup),
        cmocka_unit_test_setup(test_set_data_after_alloc_empty, setup),
        cmocka_unit_test_setup(test_addresses_and_clone, setup),
        cmocka_unit_test_setup(test_alloc_out_of_memory_returns_null, setup),
        cmocka_unit_test_setup(test_clone_null_returns_null, setup),
        cmocka_unit_test_setup(test_copies_out_of_memory_return_null, setup),
    };
    return cmocka_run_group_tests(tests, NULL, NULL);
}
