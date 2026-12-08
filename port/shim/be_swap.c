/* ===================================================================
 * be_swap.c - CONVERTING OLD DATA TO MODERN BYTE ORDER
 *
 * IN PLAIN ENGLISH
 * Computers store numbers as several bytes in a row, and they disagree about
 * the order. The 1995 console stores them one way ("big-endian"); modern
 * machines and the handheld store them the other way ("little-endian").
 *
 * Reading a 3DO data file without converting is like reading every number
 * backwards: a ship count of 20 arrives as 335544320. The game then misreads
 * its own data and produces garbage or crashes.
 *
 * The awkward part is that these files mix numbers with text. Flipping text
 * would destroy it, so this code cannot simply flip everything. It flips the
 * numeric fields, and flips character data back afterwards - see the comment
 * on the swap functions for the trick that makes that reliable.
 * =================================================================== */

/* be_swap.c - convert big-endian 3DO data to host byte order.
 *
 * The 3DO is big-endian; the host and the SF3500 are little-endian.  Mission
 * files are raw `mission_data` structs, so every multi-byte field arrives
 * byte-reversed (a ship count of 20 reads as 0x14000000).
 *
 * A blanket 32-bit swap is wrong because the same structs embed `char` arrays
 * (planettype, title, flight points...).  The trick used here: swap every
 * word, then swap the character regions *back*.  Since all char runs in these
 * structs are 4-byte aligned and a multiple of 4 bytes, this restores them
 * exactly while leaving integers and pointers converted.
 */
#include <Portfolio.h>
#include "SFlib/SF_Mission.h"

static void sf_swap_words(void *p, unsigned n)
{
    unsigned char *b = (unsigned char *)p;
    unsigned i;
    for (i = 0; i + 3 < n; i += 4) {
        unsigned char a0 = b[i], a1 = b[i + 1];
        b[i]     = b[i + 3];
        b[i + 1] = b[i + 2];
        b[i + 2] = a1;
        b[i + 3] = a0;
    }
}

/* Public: convert a plain array of big-endian 32-bit words (no char data). */
void sf_swap_buffer(void *p, unsigned bytes)
{
    sf_swap_words(p, bytes);
}

void sf_swap_planet(void *pp)
{
    planet_data *p = (planet_data *)pp;
    if (!p)
        return;
    sf_swap_words(p, sizeof(*p));
    /* explosion_heightcheck, space_mission, free1, free2 are chars */
    sf_swap_words(&p->explosion_heightcheck, 4);
}

void sf_swap_mission(void *mp)
{
    mission_data *m = (mission_data *)mp;
    int i;

    if (!m)
        return;

    sf_swap_words(m, sizeof(*m));                  /* convert everything ... */

    /* ... then put the character data back the way it was. */
    sf_swap_words(&m->x_startpos, 4);
    sf_swap_words(&m->starting_docked, 8);
    sf_swap_words(&m->hangar_capacity, 8);
    sf_swap_words(&m->mission_number, 4);
    sf_swap_words(m->planettype, 16);
    sf_swap_words(m->skyfile, 16);
    sf_swap_words(m->title, 32);
    sf_swap_words(m->location, 20);
    sf_swap_words(m->variation, 20);

    /* groundlist is entirely chars */
    sf_swap_words(m->groundlist, sizeof(m->groundlist));

    /* flight_path: one long + 64 points of 4 chars each */
    for (i = 0; i < 8; i++)
        sf_swap_words(m->flight_paths[i].flight_data,
                      sizeof(m->flight_paths[i].flight_data));

    /* ship_sdb: 24 leading chars, then pointers and longs (converted) */
    for (i = 0; i < 32; i++)
        sf_swap_words(&m->ship_special[i].control_mode, 24);
}
