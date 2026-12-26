#include "unit_helper.h"
#include "linked_list.h"

struct item {
    int value;
    struct list_node node;
};

/* Compare the list with the expected values in both directions. Traversal is
 * bounded, so a broken link fails the test instead of looping forever. */
static void assert_list(struct list_node *head, const int *expected, int count)
{
    struct list_node *pos = head->next;
    for (int i = 0; i < count; i++, pos = pos->next)
    {
        assert_ptr_not_equal(pos, head);
        assert_int_equal(container_of(pos, struct item, node)->value, expected[i]);
        assert_ptr_equal(pos->next->prev, pos);
        assert_ptr_equal(pos->prev->next, pos);
    }
    assert_ptr_equal(pos, head);
}

static void test_init_is_empty(void **state)
{
    (void)state;
    struct list_node head;
    assert_ptr_equal(list_init(&head), &head);
    assert_int_equal(list_get_size(&head), 0);
    assert_list(&head, NULL, 0);

    struct list_node fixed = INIT_HEAD(&fixed);
    assert_int_equal(list_get_size(&fixed), 0);
}

static void test_is_list_head(void **state)
{
    (void)state;
    struct list_node a, b;
    assert_true(list_is_list_head(&a, &a));
    assert_false(list_is_list_head(&a, &b));
}

static void test_add_tail_keeps_order(void **state)
{
    (void)state;
    struct list_node head;
    struct item a = {.value = 1}, b = {.value = 2}, c = {.value = 3};
    list_init(&head);
    assert_int_equal(list_add_tail(&head, &a.node), kSUCCESS);
    assert_int_equal(list_add_tail(&head, &b.node), kSUCCESS);
    assert_int_equal(list_add_tail(&head, &c.node), kSUCCESS);
    assert_int_equal(list_get_size(&head), 3);
    assert_list(&head, (int[]){1, 2, 3}, 3);
}

static void test_add_head_reverses_order(void **state)
{
    (void)state;
    struct list_node head;
    struct item a = {.value = 1}, b = {.value = 2}, c = {.value = 3};
    list_init(&head);
    assert_int_equal(list_add_head(&head, &a.node), kSUCCESS);
    assert_int_equal(list_add_head(&head, &b.node), kSUCCESS);
    assert_int_equal(list_add_head(&head, &c.node), kSUCCESS);
    assert_list(&head, (int[]){3, 2, 1}, 3);
}

static void test_reverse_iteration(void **state)
{
    (void)state;
    struct list_node head, *pos = NULL;
    struct item a = {.value = 1}, b = {.value = 2};
    int expected = 2;
    list_init(&head);
    list_add_tail(&head, &a.node);
    list_add_tail(&head, &b.node);
    list_forech_reverse(&head, pos)
    {
        assert_int_equal(container_of(pos, struct item, node)->value, expected);
        expected--;
    }
    assert_int_equal(expected, 0);
}

static void test_null_arguments(void **state)
{
    (void)state;
    struct list_node head, *null_list = NULL;
    list_init(&head);
    assert_int_equal(list_add_tail(NULL, &head), kINVALID_MEM);
    assert_int_equal(list_add_tail(&head, NULL), kINVALID_MEM);
    assert_int_equal(list_add_head(NULL, &head), kINVALID_MEM);
    assert_int_equal(list_add_head(&head, NULL), kINVALID_MEM);
    assert_int_equal(list_splice(NULL, &null_list), kINVALID_MEM);
    assert_int_equal(list_splice(&head, NULL), kINVALID_MEM);
}

static void test_remove_unlinks_node(void **state)
{
    (void)state;
    struct list_node head;
    struct item a = {.value = 1}, b = {.value = 2}, c = {.value = 3};
    list_init(&head);
    list_add_tail(&head, &a.node);
    list_add_tail(&head, &b.node);
    list_add_tail(&head, &c.node);
    list_remove(&b.node);
    assert_list(&head, (int[]){1, 3}, 2);
    list_remove(&a.node);
    list_remove(&c.node);
    assert_list(&head, NULL, 0);
}

static void test_remove_returns_success(void **state)
{
    (void)state;
    struct list_node head;
    struct item a = {.value = 1};
    list_init(&head);
    list_add_tail(&head, &a.node);
    assert_int_equal(list_remove(&a.node), kSUCCESS);
}

static void test_splice_joins_lists(void **state)
{
    (void)state;
    struct list_node head, other, *other_ptr = &other;
    struct item a = {.value = 1}, b = {.value = 2}, c = {.value = 3}, d = {.value = 4};
    list_init(&head);
    list_init(&other);
    list_add_tail(&head, &a.node);
    list_add_tail(&head, &b.node);
    list_add_tail(&other, &c.node);
    list_add_tail(&other, &d.node);
    assert_int_equal(list_splice(&head, &other_ptr), kSUCCESS);
    assert_null(other_ptr);
    assert_list(&head, (int[]){1, 2, 3, 4}, 4);
}

static void test_splice_empty_list_changes_nothing(void **state)
{
    (void)state;
    struct list_node head, other, *other_ptr = &other;
    struct item a = {.value = 1};
    list_init(&head);
    list_init(&other);
    list_add_tail(&head, &a.node);
    assert_int_equal(list_splice(&head, &other_ptr), kSUCCESS);
    assert_list(&head, (int[]){1}, 1);
}

int main(void)
{
    const struct CMUnitTest tests[] = {
        cmocka_unit_test(test_init_is_empty),
        cmocka_unit_test(test_is_list_head),
        cmocka_unit_test(test_add_tail_keeps_order),
        cmocka_unit_test(test_add_head_reverses_order),
        cmocka_unit_test(test_reverse_iteration),
        cmocka_unit_test(test_null_arguments),
        cmocka_unit_test(test_remove_unlinks_node),
        cmocka_unit_test(test_remove_returns_success),
        cmocka_unit_test(test_splice_joins_lists),
        cmocka_unit_test(test_splice_empty_list_changes_nothing),
    };
    return cmocka_run_group_tests(tests, NULL, NULL);
}
