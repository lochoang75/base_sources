#include "unit_helper.h"
#include <string.h>
#include "abstract_event.h"

static struct mon_event_handler handler;

static int setup(void **state)
{
    (void)state;
    ut_malloc_reset();
    return 0;
}

static void test_make_request_info(void **state)
{
    (void)state;
    struct mon_request_info *info = make_request_info("name", &handler);
    assert_non_null(info);
    assert_string_equal(info->file_name, "name");
    assert_int_equal(info->file_name_len, 5);
    assert_int_equal(info->fd, -1);
    assert_int_equal(info->open_mode, eMON_OPEN_MODE_READ | eMON_OPEN_MODE_WRITE);
    assert_ptr_equal(info->handler, &handler);
    assert_null(info->user_data);
    assert_int_equal(get_request_info_size(info), sizeof(*info) + 5);
    free(info);
}

static void test_make_request_info_empty_name(void **state)
{
    (void)state;
    struct mon_request_info *info = make_request_info("", &handler);
    assert_non_null(info);
    assert_string_equal(info->file_name, "");
    assert_int_equal(info->file_name_len, 1);
    free(info);
}

static void test_make_request_info_errors(void **state)
{
    (void)state;
    assert_null(make_request_info(NULL, &handler));
    assert_null(make_request_info("name", NULL));
    ut_malloc_fail_at(1);
    assert_null(make_request_info("name", &handler));
}

static void test_setters(void **state)
{
    (void)state;
    int data = 0;
    struct mon_request_info info = {0};
    assert_int_equal(set_request_open_mode(&info, eMON_OPEN_MODE_WRITE), 0);
    assert_int_equal(set_request_user_data(&info, &data), 0);
    assert_int_equal(set_request_fd(&info, 7), 0);
    assert_int_equal(info.open_mode, eMON_OPEN_MODE_WRITE);
    assert_ptr_equal(info.user_data, &data);
    assert_int_equal(info.fd, 7);

    assert_int_equal(set_request_open_mode(NULL, eMON_OPEN_MODE_READ), -1);
    assert_int_equal(set_request_user_data(NULL, &data), -1);
    assert_int_equal(set_request_fd(NULL, 7), -1);
}

static void test_copy_request_info(void **state)
{
    (void)state;
    int data = 0;
    struct mon_request_info *src = make_request_info("source", &handler);
    set_request_user_data(src, &data);
    set_request_fd(src, 9);
    struct mon_request_info *dst = malloc(get_request_info_size(src));
    copy_request_info(dst, src);
    free(src);
    assert_string_equal(dst->file_name, "source");
    assert_ptr_equal(dst->file_name, dst->ext_data);
    assert_int_equal(dst->fd, 9);
    assert_ptr_equal(dst->user_data, &data);
    assert_ptr_equal(dst->handler, &handler);
    free(dst);
}

static void test_clone_is_independent(void **state)
{
    (void)state;
    int data = 0;
    struct mon_request_info *info = make_request_info("origin", &handler);
    set_request_user_data(info, &data);
    set_request_open_mode(info, eMON_OPEN_MODE_READ);
    struct mon_request_info *clone = clone_request_info(info);
    free(info);
    assert_non_null(clone);
    assert_string_equal(clone->file_name, "origin");
    assert_int_equal(clone->open_mode, eMON_OPEN_MODE_READ);
    assert_ptr_equal(clone->user_data, &data);
    assert_ptr_equal(clone->handler, &handler);
    free(clone);
}

static void test_clone_null(void **state)
{
    (void)state;
    assert_null(clone_request_info(NULL));
}

static void test_clone_copies_fd(void **state)
{
    (void)state;
    struct mon_request_info *info = make_request_info("origin", &handler);
    set_request_fd(info, 9);
    struct mon_request_info *clone = clone_request_info(info);
    int fd = clone->fd;
    free(clone);
    free(info);
    assert_int_equal(fd, 9);
}

static bool clone_without_memory(void)
{
    struct mon_request_info *info = make_request_info("origin", &handler);
    ut_malloc_fail_at(1);
    return clone_request_info(info) == NULL;
}

static void test_clone_out_of_memory(void **state)
{
    (void)state;
    assert_int_equal(ut_run_in_child(clone_without_memory), 0);
}

int main(void)
{
    const struct CMUnitTest tests[] = {
        cmocka_unit_test_setup(test_make_request_info, setup),
        cmocka_unit_test_setup(test_make_request_info_empty_name, setup),
        cmocka_unit_test_setup(test_make_request_info_errors, setup),
        cmocka_unit_test_setup(test_setters, setup),
        cmocka_unit_test_setup(test_copy_request_info, setup),
        cmocka_unit_test_setup(test_clone_is_independent, setup),
        cmocka_unit_test_setup(test_clone_null, setup),
        cmocka_unit_test_setup(test_clone_copies_fd, setup),
        cmocka_unit_test_setup(test_clone_out_of_memory, setup),
    };
    return cmocka_run_group_tests(tests, NULL, NULL);
}
