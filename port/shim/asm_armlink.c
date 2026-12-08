/* ===================================================================
 * asm_armlink.c - MANAGING THE GAME'S LISTS OF THINGS
 *
 * IN PLAIN ENGLISH
 * The game keeps lists of everything active: ships, missiles, smoke puffs,
 * stars, bits of debris. On the 1995 console those lists were managed by
 * hand-written assembly language, which cannot run on the handheld. This file
 * reimplements the same behaviour in C.
 *
 * The one rule that matters: a list must ALWAYS end in a special "end" record.
 * The game walks a list in a loop that asks "is this record active?" and stops
 * when the answer is no. If a list ever ends with nothing at all instead of
 * that end record, the game reads off the end of memory and crashes. Most of
 * the care in this file is about preserving that guarantee.
 * =================================================================== */

/* asm_armlink.c - C implementations of the armlink / armzsort assembly.
 *
 * The original assembly keeps *every* record in one doubly-linked chain:
 * active records first, then the free ones, terminated by a status==2
 * sentinel.  Callers rely on that shape ("walk while status==1"), so the
 * chain must always end at the sentinel - never at NULL.
 *
 * The asm implementation of delete/insert has to splice records in and out
 * of that single chain, and a single mistake makes the chain wander into
 * another pool.  This version keeps the same observable structure but splits
 * the bookkeeping: records are either on the active chain (which always ends
 * at the sentinel) or on a private free list.  Each record is on exactly one
 * list, and the sentinel is never allocatable.
 */
#include <Portfolio.h>
#include <string.h>
#include "SFlib/SF_ARMLink.h"

#define HDR  12   /* sizeof(linked_list) */
#define LHDR 12   /* sizeof(link_header) */

#define SF_MAX_LISTS 16

typedef struct {
    linked_list *list;
    long         item_size;
    long         count;
    link_header *sentinel;
    link_header *free_head;
} sf_list;

static sf_list sf_lists[SF_MAX_LISTS];
static int     sf_list_count;

static void *armzsort_listaddress;
static void *armzsort_nextaddress;
static long  armzsort_maxreset;
static long  armzsort_count;

static sf_list *sf_find(void *list)
{
    int i;
    for (i = 0; i < sf_list_count; i++)
        if (sf_lists[i].list == (linked_list *)list)
            return &sf_lists[i];
    return NULL;
}

static void sf_link_before(link_header *h, link_header *at, linked_list *l)
{
    link_header *p = (link_header *)at->prev_address;

    h->prev_address = p;
    h->next_address = at;
    at->prev_address = h;
    if (p)
        p->next_address = h;
    else
        l->start_address = h;
}

static void sf_unlink(link_header *h, linked_list *l)
{
    link_header *p = (link_header *)h->prev_address;
    link_header *n = (link_header *)h->next_address;

    if (p)
        p->next_address = n;
    else
        l->start_address = n;
    if (n)
        n->prev_address = p;
}

void armlink_initialise(long max_items, void *list, long item_size, long sort_off)
{
    linked_list *l = (linked_list *)list;
    sf_list *L;
    link_header *h;
    long i;

    if (max_items <= 0 || !list)
        return;

    L = sf_find(list);
    if (!L) {
        if (sf_list_count >= SF_MAX_LISTS)
            return;
        L = &sf_lists[sf_list_count++];
        L->list = l;
    }
    L->item_size = item_size;
    L->count = max_items;

    l->sortword = sort_off + HDR;

    /* Sentinel occupies the last record; it is never handed out. */
    L->sentinel = (link_header *)((char *)list + HDR + (max_items - 1) * item_size);
    L->sentinel->status = 2;
    L->sentinel->next_address = NULL;
    L->sentinel->prev_address = NULL;

    /* Free list: records 0..max-2, chained forwards. */
    L->free_head = NULL;
    for (i = max_items - 2; i >= 0; i--) {
        h = (link_header *)((char *)list + HDR + i * item_size);
        h->status = 0;
        h->prev_address = NULL;
        h->next_address = L->free_head;
        if (L->free_head)
            L->free_head->prev_address = h;
        L->free_head = h;
    }

    l->start_address = L->sentinel;      /* empty active chain */
    l->next_freeaddress = L->free_head;
}

void *armlink_addtolist(void *list)
{
    linked_list *l = (linked_list *)list;
    sf_list *L = sf_find(list);
    link_header *h;

    if (!L || !L->free_head)
        return NULL;

    h = L->free_head;
    L->free_head = (link_header *)h->next_address;
    if (L->free_head)
        L->free_head->prev_address = NULL;

    h->status = 1;
    sf_link_before(h, L->sentinel, l);
    l->next_freeaddress = L->free_head;
    return h;
}

void *armlink_sorttolist(void *list, long sort_value)
{
    linked_list *l = (linked_list *)list;
    sf_list *L = sf_find(list);
    link_header *h, *cur;

    if (!L || !L->free_head)
        return NULL;

    h = L->free_head;
    L->free_head = (link_header *)h->next_address;
    if (L->free_head)
        L->free_head->prev_address = NULL;

    h->status = 1;
    *(long *)((char *)h + l->sortword) = sort_value;

    cur = (link_header *)l->start_address;
    while (cur && cur->status == 1 &&
           *(long *)((char *)cur + l->sortword) <= sort_value)
        cur = (link_header *)cur->next_address;

    if (!cur)
        cur = L->sentinel;
    sf_link_before(h, cur, l);
    l->next_freeaddress = L->free_head;
    return h;
}

void armlink_resortlist(void *list)
{
    linked_list *l = (linked_list *)list;
    sf_list *L = sf_find(list);
    link_header *cur, *next;
    long guard = 0;

    if (!L)
        return;

    /* Detach every active record and re-insert in order. */
    cur = (link_header *)l->start_address;
    l->start_address = L->sentinel;
    L->sentinel->prev_address = NULL;
    L->sentinel->next_address = NULL;

    while (cur && cur->status == 1) {
        if (++guard > 100000) {
            printf("HANG: resortlist walk exceeded 100000\n");
            fflush(NULL);
            break;
        }
        next = (link_header *)cur->next_address;
        {
            link_header *at = (link_header *)l->start_address;
            long v = *(long *)((char *)cur + l->sortword);
            while (at && at->status == 1 &&
                   *(long *)((char *)at + l->sortword) <= v)
                at = (link_header *)at->next_address;
            if (!at)
                at = L->sentinel;
            sf_link_before(cur, at, l);
        }
        cur = next;
    }
}

void armlink_deleteitem(void *item, void *list)
{
    linked_list *l = (linked_list *)list;
    sf_list *L = sf_find(list);
    link_header *h = (link_header *)item;

    if (!L || !h)
        return;

    sf_unlink(h, l);
    h->status = 0;
    h->prev_address = NULL;
    h->next_address = L->free_head;
    if (L->free_head)
        L->free_head->prev_address = h;
    L->free_head = h;
    l->next_freeaddress = L->free_head;
}

void armlink_suspenditem(void *item, void *list)
{
    if (!item || !list)
        return;
    sf_unlink((link_header *)item, (linked_list *)list);
}

void armlink_releaseitem(void *item, void *list)
{
    linked_list *l = (linked_list *)list;
    sf_list *L = sf_find(list);
    link_header *h = (link_header *)item;

    if (!L || !h)
        return;
    h->status = 1;
    sf_link_before(h, (link_header *)l->start_address, l);
}

/* ------------------------------------------------------------------ */
/* z-sorted plot list                                                  */
/* ------------------------------------------------------------------ */

void armzsort_create(void *list, long max_items)
{
    armzsort_listaddress = list;
    armzsort_maxreset = max_items;
    memset(list, 0, 128 * sizeof(void *));
}

void armzsort_initialise(void)
{
    static unsigned long frames;

    armzsort_nextaddress = (char *)armzsort_listaddress + 128 * sizeof(void *);
    armzsort_count = armzsort_maxreset;

    /* The bucket heads are per-frame data.  Leaving last frame's pointers in
     * place while the slot arena is reused makes new entries link into stale
     * slots - and once two buckets alias the same slot the bucket walk cycles. */
    if (armzsort_listaddress)
        memset(armzsort_listaddress, 0, 128 * sizeof(void *));

    /* Called once per rendered frame - a convenient frame counter. */
    frames++;
    if (getenv("SF_FPS")) {
        printf("FRAME %lu\n", frames);
        fflush(NULL);
    }
}

void armzsort_add(long distance, void *graphic, long ref)
{
    zsort_item *slot;
    zsort_item **bucket;
    unsigned idx;

    if (armzsort_count <= 0)
        return;
    armzsort_count--;

    idx = (unsigned)(distance >> 24) & 127;
    bucket = &((zsort_item **)armzsort_listaddress)[idx];

    slot = (zsort_item *)armzsort_nextaddress;
    slot->distance = distance;
    slot->graphic_address = graphic;
    slot->ref = ref;
    slot->next_address = NULL;

    {
        zsort_item *prev = NULL, *cur = *bucket;
        long guard = 0;
        while (cur && cur->distance < distance) {
            if (++guard > 4096) {
                printf("HANG: zsort bucket walk exceeded 4096 (%p)\n", (void *)cur);
                fflush(NULL);
                break;
            }
            prev = cur;
            cur = (zsort_item *)cur->next_address;
        }
        slot->next_address = cur;
        if (prev)
            prev->next_address = slot;
        else
            *bucket = slot;
    }

    armzsort_nextaddress = (char *)slot + sizeof(zsort_item);
}

/* Accessor for the plotted C code: head of one z-sort bucket. */
zsort_item *sf_zsort_bucket(long idx)
{
    if (!armzsort_listaddress || idx < 0 || idx > 127)
        return NULL;
    return ((zsort_item **)armzsort_listaddress)[idx];
}

void *armcol_collisioncheck(void *buf, void *lasers, void *ships)
{
    (void)buf;
    (void)lasers;
    (void)ships;
    return NULL;
}

/* ------------------------------------------------------------------ */
/* ground-object scan                                                  */
/*                                                                    */
/* The assembly walks poly_map around the player and writes nearby     */
/* object refs into the caller's buffer, terminated by -1.  Until it   */
/* is transcribed, reporting "nothing nearby" is the safe behaviour.   */
/* ------------------------------------------------------------------ */

long scan_poly_map(long x_grid, long y_grid, void *found)
{
    (void)x_grid;
    (void)y_grid;
    if (found)
        ((long *)found)[0] = -1;
    return 0;
}

long scan_poly_map_2(long x_grid, long y_grid, void *found)
{
    return scan_poly_map(x_grid, y_grid, found);
}
