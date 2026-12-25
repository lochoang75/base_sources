#ifndef UNIT_HELPER_H
#define UNIT_HELPER_H
/* Shared helpers for the unit tests. Include this instead of cmocka.h. */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <setjmp.h>
#ifdef __cplusplus
extern "C"
{
#endif
#include <cmocka.h>

/* malloc() and free() are replaced in every test executable:
 *  - new memory is filled with a pattern, so uninitialized reads are repeatable
 *  - freed memory is overwritten, so use-after-free is likely to be noticed
 *  - a chosen allocation can be made to fail */
#define UT_MALLOC_DIRTY 0xA5
void ut_malloc_reset(void);
void ut_malloc_fill(int byte);
void ut_malloc_fail_at(int nth); /* 1 = the next allocation; 0 = never */
long ut_malloc_balance(void);    /* allocations minus frees since the reset */

/* Run fn in a child process that is killed after 3 seconds. Returns the raw
 * wait status: 0 means fn returned true. */
int ut_run_in_child(bool (*fn)(void));

int ut_count_open_fds(void);
#ifdef __cplusplus
}
#endif
#endif /*UNIT_HELPER_H*/
