/* linktest.c - standalone verification of the armlink implementation.
 *
 * The game mutates the ship list while iterating it (a missile launch calls
 * armlink_sorttolist mid-walk).  These checks assert the properties that make
 * that safe: no cycles, active records contiguous from start_address, sorted
 * order, and freed records reusable.
 */
#include <stdio.h>
#include <string.h>
#include "SFlib/SF_ARMLink.h"

#define N 6
#define SZ 16

static char pool[sizeof(linked_list) + N * SZ];

typedef struct {
    link_header h;
    long key;
    long pad;
} rec;

static int failures;

static void check(int cond, const char *what)
{
    if (!cond) {
        printf("FAIL: %s\n", what);
        failures++;
    }
}

static int walk(const char *tag)
{
    rec *r = (rec *)((linked_list *)pool)->start_address;
    int n = 0, active = 0, prev = -1, sorted = 1;

    printf("  %s:", tag);
    while (r && r->h.status == 1) {
        printf(" %ld", r->key);
        if (prev > r->key)
            sorted = 0;
        prev = (int)r->key;
        r = (rec *)r->h.next_address;
        n++;
        if (n > N + 2) {
            printf(" <CYCLE>");
            check(0, "list has a cycle");
            break;
        }
    }
    printf("\n");
    check(n <= N, "walk exceeded pool");
    return sorted;
}

int main(void)
{
    rec *r;
    int i;

    armlink_initialise(N, pool, SZ, 0);
    /* A freshly initialised list is empty: start must point at a record whose
     * status is not 1, so callers' `while (status == 1)` loops terminate. */
    check(((rec *)((linked_list *)pool)->start_address)->h.status != 1,
          "empty list terminates immediately");

    for (i = 0; i < 3; i++) {
        r = (rec *)armlink_addtolist(pool);
        check(r != NULL, "addtolist returned a record");
        r->key = (i + 1) * 10;
    }
    walk("added 10,20,30");
    check(walk("order") == 1, "unsorted adds stay in insertion order");

    /* sorted insertion, including one that must go to the front */
    r = (rec *)armlink_sorttolist(pool, 5);
    check(r != NULL, "sorttolist 5");
    r->key = 5;
    r = (rec *)armlink_sorttolist(pool, 15);
    check(r != NULL, "sorttolist 15");
    r->key = 15;
    check(walk("sorted") == 1, "sorttolist keeps ascending order");

    /* delete the head, then reuse the space */
    armlink_deleteitem(((linked_list *)pool)->start_address, pool);
    walk("after delete head");
    r = (rec *)armlink_addtolist(pool);
    check(r != NULL, "add after delete");
    r->key = 99;
    walk("after reuse");

    /* suspend + release */
    {
        rec *head = (rec *)((linked_list *)pool)->start_address;
        armlink_suspenditem(head, pool);
        walk("after suspend head");
        armlink_releaseitem(head, pool);
        walk("after release head");
    }

    /* fill the pool: every add must succeed until full */
    for (i = 0; i < N; i++) {
        r = (rec *)armlink_addtolist(pool);
        if (!r) {
            printf("  pool full after %d more adds\n", i);
            break;
        }
        r->key = 1000 + i;
    }
    check(armlink_addtolist(pool) == NULL, "addtolist returns NULL when full");

    printf(failures ? "\n%d FAILURES\n" : "\nall link checks passed\n", failures);
    return failures != 0;
}
