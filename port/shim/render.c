/* ===================================================================
 * render.c - DRAWING THE GAME
 *
 * IN PLAIN ENGLISH
 * The 1995 game console had a dedicated graphics chip that turned sprite
 * data into pixels. Modern machines have no such chip, so this file does that
 * job in ordinary software:
 *
 *   1. It decodes the game's sprite images. Those images are compressed in a
 *      peculiar 1990s format (runs of pixels, packed into individual bits),
 *      so they must be unpacked and looked up in a 32-colour palette.
 *   2. It works out where a 3D position lands on the flat screen - rotate by
 *      the camera, then divide by distance so far things look smaller.
 *   3. It copies the resulting pixels into the frame buffer (the block of
 *      memory that becomes the visible picture).
 *
 * It also collects everything to be drawn into a "plot list" first, and draws
 * that list afterwards. The original game works the same way: build the list,
 * then let the graphics chip draw it. Drawing immediately instead is a mistake
 * that looks fine until the frame is cleared, and then everything vanishes.
 * =================================================================== */

/* render.c - C implementations of the plotting assembly, one routine at a time.
 *
 * The plot code cannot be ported piecemeal from C: routines like
 * rotate_node_x_y_z_camera return three values in r0-r2 and are called only
 * from other assembly, so a C function cannot be dropped in underneath them.
 * Each routine therefore moves together with its callers.
 *
 * This module starts with the simplest self-contained plotter, the space
 * starfield.  It uses the game's own star table, camera matrix and perspective
 * table, so the positions are the real ones; the dots are written straight
 * into the screen bitmap rather than through the 3DO cel engine, which is a
 * documented divergence until the cel path is ported too.
 */
#include <Portfolio.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* Count of ship cels queued this frame (diagnostic). */
long sf_ship_cels;
long sf_quads_drawn;   /* diagnostic: quads filled this frame */
long sf_rej_behind, sf_rej_clip, sf_rej_back;   /* rejection counts */
long sf_rej_flag;   /* faces skipped by the flag >= 248 test */
long sf_iter;       /* loop iterations in the current call */
long sf_last_flush; /* polygons painted by the most recent flush */
long sf_bx0, sf_bx1, sf_by0, sf_by1;   /* projected bounding box */
long sf_dbg_centre[3];
long sf_dbg_persp, sf_dbg_depth;
long sf_filled;     /* faces that reached the filler this call */
long sf_ships_drawn;   /* diagnostic: ships plotted this frame */
extern char *graphic_start_adr;   /* defined below, used above */
long *graphic_rotated_coords_1;
long *graphic_screen_coords_1;
long sf_dbg_min = 0x7FFFFFFF;
long sf_dbg_max = -0x7FFFFFFF;
long sf_dbg_n;
#include "SFlib/SF_Mission.h"
#include "SFlib/Graphic_Struct.h"
#include "SFlib/Ship_Struct.h"

/* Forward declarations for the polygon routines, which are defined below. */
void sf_setup_ship_rotations(ship_stack *ship, long move[9]);
void rotate_graphic(long *move, long *centre);




/* Clip a convex 2D polygon against one edge of the viewport.  axis 0 = x,
 * axis 1 = y; ge selects "keep the side greater than the limit" or not. */
static long sf_clip_one(long *xs, long *ys, long n,
                        long *ox, long *oy,
                        int axis, long limit, int ge)
{
    long m = 0, i;

    for (i = 0; i < n; i++) {
        long j = (i + 1) % n;
        long a = axis ? ys[i] : xs[i];
        long b = axis ? ys[j] : xs[j];
        int ain = ge ? (a >= limit) : (a <= limit);
        int bin = ge ? (b >= limit) : (b <= limit);

        if (ain && m < 9) {
            ox[m] = xs[i];
            oy[m] = ys[i];
            m++;
        }
        if (ain != bin && m < 9) {
            double t = (double)(limit - a) / (double)(b - a);
            ox[m] = xs[i] + (long)((double)(xs[j] - xs[i]) * t);
            oy[m] = ys[i] + (long)((double)(ys[j] - ys[i]) * t);
            m++;
        }
    }
    return m;
}

void plot_graphic_links(unsigned char *links);


/* provided by shim_manual.c */
extern unsigned short *sf_screen_pixels(long *w, long *h);
extern void sf_dump_now(const char *path);
extern Bitmap *sf_current_bitmap(void);

extern long  camera_rotations[9];
extern long *perspective_table;
extern long *star_data;
extern long  camera_x_velocity;
extern long  camera_y_velocity;
extern long  camera_z_velocity;
extern long  camera_z_position;
extern long  camera_x_rotation;
extern long  camera_y_rotation;
extern long  camera_z_rotation;

/* These are assembly data exports.  setup_rotations()/setup_tables() would
 * fill them; until those are ported they are zeroed placeholders, which makes
 * the star plotter a no-op rather than a crash. */
long  camera_rotations[9];
long *perspective_table;
long *star_data;

extern long  cosine_table[2048];
extern long  pex_table[16384];
extern long  star_coords[];

/* cosine_table also holds the sine table, starting 768 longs in
 * (see sine_table = &cosine_table[256*3] in Global_2.h). */
static long sf_cos(long a)
{
    return cosine_table[a & 1023];
}

static long sf_sin(long a)
{
    return cosine_table[768 + (a & 1023)];
}

static void sf_rot_x(long *x, long *y, long a)
{
    long c = sf_cos(a), s = sf_sin(a);
    long ux = *x, uy = *y;
    *x = (long)(((long long)ux * c - (long long)uy * s) >> 12);
    *y = (long)(((long long)ux * s + (long long)uy * c) >> 12);
}

static void sf_rot_y(long *y, long *z, long a)
{
    long c = sf_cos(a), s = sf_sin(a);
    long uy = *y, uz = *z;
    *y = (long)(((long long)uy * c - (long long)uz * s) >> 12);
    *z = (long)(((long long)uy * s + (long long)uz * c) >> 12);
}

/* rotate_coords_z rotates r0 and r2 (x and z), keeping y - not x and y. */
static void sf_rot_z(long *x, long *z, long a)
{
    long c = sf_cos(a), s = sf_sin(a);
    long ux = *x, uz = *z;
    *x = (long)(((long long)ux * c - (long long)uz * s) >> 12);
    *z = (long)(((long long)ux * s + (long long)uz * c) >> 12);
}

void setup_camera_rotations(void)
{
    long v[3];
    int row;

    for (row = 0; row < 3; row++) {
        v[0] = (row == 0) ? 4096 : 0;
        v[1] = (row == 1) ? 4096 : 0;
        v[2] = (row == 2) ? 4096 : 0;

        sf_rot_x(&v[0], &v[1], camera_x_rotation);
        sf_rot_y(&v[1], &v[2], camera_y_rotation);
        sf_rot_z(&v[0], &v[2], camera_z_rotation);

        camera_rotations[row * 3 + 0] = v[0];
        camera_rotations[row * 3 + 1] = v[1];
        camera_rotations[row * 3 + 2] = v[2];
    }
}

/* Build the fixed-point cosine table.  Layout: [0..1023] is cos for angles
 * 0..1023 (1024 = full circle), [1024..2047] repeats it, because sine_table is
 * &cosine_table[768] and sin(a) = cos(a - 256).
 *
 * Computed here with a Taylor series so no libm dependency is needed on the
 * cross target. */
static void sf_build_cosine(void)
{
    int i;

    if (cosine_table[0] == 4096 && cosine_table[256] == 0)
        return;   /* already built */

    for (i = 0; i < 1024; i++) {
        double a = (double)i * 2.0 * 3.14159265358979323846 / 1024.0;
        double x, term, sum;
        int k;

        /* range-reduce to [-pi, pi] for the series */
        while (a > 3.14159265358979323846)
            a -= 2.0 * 3.14159265358979323846;

        x = a * a;
        term = 1.0;
        sum = 1.0;
        for (k = 1; k < 20; k++) {
            term *= -x / (double)((2 * k - 1) * (2 * k));
            sum += term;
        }
        cosine_table[i] = (long)(sum * 4096.0 + (sum < 0 ? -0.5 : 0.5));
        cosine_table[i + 1024] = cosine_table[i];
    }
}

/* machine_code_constants() publishes the C tables to the assembly globals.
 * Only the ones the ported renderer needs are wired so far. */
void machine_code_constants(void *memptrRaw)
{
    void **memptr = (void **)memptrRaw;

    if (!memptr)
        return;
    perspective_table = (long *)memptr[1];   /* &pex_table   */
    star_data = (long *)memptr[12];          /* &star_coords */
    /* The polygon path writes its rotated nodes here and reads the projected
     * screen coordinates back; without these the rotation and the link plotter
     * both bail out.  See setup_tables' memptr assignments. */
    graphic_rotated_coords_1 = (long *)memptr[10];   /* &graphic_rotated_coords */
    graphic_screen_coords_1 = (long *)memptr[11];    /* &graphic_screen_coords  */
    sf_build_cosine();
}

void setup_rotations(void)
{
    setup_camera_rotations();
    if (!perspective_table)
        perspective_table = pex_table;
    if (getenv("SF_TRACE")) {
        static int once;
        if (!once) {
            once = 1;
            printf("SETUP: cos[0]=%ld rot=%ld,%ld,%ld %ld,%ld,%ld %ld,%ld,%ld camrot=%ld,%ld,%ld\n",
                   (long)cosine_table[0],
                   (long)camera_rotations[0], (long)camera_rotations[1], (long)camera_rotations[2],
                   (long)camera_rotations[3], (long)camera_rotations[4], (long)camera_rotations[5],
                   (long)camera_rotations[6], (long)camera_rotations[7], (long)camera_rotations[8],
                   (long)camera_x_rotation, (long)camera_y_rotation, (long)camera_z_rotation);
            fflush(NULL);
        }
    }
}

#define SF_STAR_COUNT 128

/* Fixed-point 3x3 rotation, matching rotate_node_x_y_z_camera's arithmetic:
 * products and the accumulator wrap at 32 bits, result shifted right by 12. */
static void sf_rot_camera(long x, long y, long z, long out[3])
{
    unsigned long m0 = (unsigned long)camera_rotations[0];
    unsigned long m1 = (unsigned long)camera_rotations[1];
    unsigned long m2 = (unsigned long)camera_rotations[2];
    unsigned long m3 = (unsigned long)camera_rotations[3];
    unsigned long m4 = (unsigned long)camera_rotations[4];
    unsigned long m5 = (unsigned long)camera_rotations[5];
    unsigned long m6 = (unsigned long)camera_rotations[6];
    unsigned long m7 = (unsigned long)camera_rotations[7];
    unsigned long m8 = (unsigned long)camera_rotations[8];
    unsigned long ux = (unsigned long)x;
    unsigned long uy = (unsigned long)y;
    unsigned long uz = (unsigned long)z;

    /* Products and accumulation wrap at 32 bits like the ARM's mul/mla, but
     * the final scale is an *arithmetic* shift - shifting the wrapped unsigned
     * value would turn every negative coordinate into a huge positive one. */
    int32_t s0, s1, s2;

    s0 = (int32_t)(uint32_t)(m0 * ux + m1 * uy + m2 * uz);
    s1 = (int32_t)(uint32_t)(m3 * ux + m4 * uy + m5 * uz);
    s2 = (int32_t)(uint32_t)(m6 * ux + m7 * uy + m8 * uz);

    out[0] = (long)(s0 >> 12);
    out[1] = (long)(s1 >> 12);
    out[2] = (long)(s2 >> 12);
}

/* The game calls arm_random() to place stars, planets, ground objects and
 * scores.  Left as a stub returning 0, every object gets identical "random"
 * values, which is why all 128 stars collapsed onto one pixel. */
long arm_random(void)
{
    static unsigned long seed = 0x2545F491UL;

    seed = seed * 1103515245UL + 12345UL;
    return (long)((seed >> 16) & 0x7FFF);
}

/* Incremented once per frame that actually plotted something; the frame
 * capture waits for this so it never photographs mission-setup frames. */
int sf_render_frames;

/* ------------------------------------------------------------------ */
/* game cel file conversion                                            */
/*                                                                    */
/* Cels/Game.<planet> is 3DO big-endian data.  The port must convert  */
/* it or the sprite offset table reads as garbage: entry 17 came back  */
/* as 135200768 = 0x080F0000, which byte-swapped is 3848 - a perfectly */
/* valid offset.  Layout: a table of byte offsets (entry 0 points just */
/* past the table), then per sprite a PIXC word and a flags word.      */
/* ------------------------------------------------------------------ */

static unsigned long sf_bswap32(unsigned long v)
{
    return ((v & 0xFFUL) << 24) | ((v & 0xFF00UL) << 8) |
           ((v >> 8) & 0xFF00UL) | ((v >> 24) & 0xFFUL);
}

static unsigned short sf_bswap16(unsigned short v)
{
    return (unsigned short)((v << 8) | (v >> 8));
}

static long sf_cel_count;
static long *sf_cel_table;

void sf_fix_gamecels(char *base)
{
    long *tab = (long *)base;
    long first, count, i;

    if (!base)
        return;

    if (getenv("SF_TRACE")) {
        const unsigned char *b = (const unsigned char *)base;
        printf("GAMECEL raw: %02x %02x %02x %02x %02x %02x %02x %02x\n",
               b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]);
        fflush(NULL);
    }

    first = (long)sf_bswap32((unsigned long)tab[0]);
    if (first <= 0 || first > (1 << 20))
        return;

    count = first / 4;
    if (count <= 0 || count > 512) {
        printf("CELCONV: implausible table size %ld\n", count);
        fflush(NULL);
        return;
    }

    sf_cel_count = count;
    sf_cel_table = tab;

    for (i = 0; i < count; i++)
        tab[i] = (long)sf_bswap32((unsigned long)tab[i]);

    /* Convert each sprite header: PIXC then flags. */
    for (i = 0; i < count; i++) {
        long off = tab[i];
        long *hdr;
        if (off <= 0 || off > (8 << 20))
            continue;
        hdr = (long *)(base + off);
        hdr[0] = (long)sf_bswap32((unsigned long)hdr[0]);
        hdr[1] = (long)sf_bswap32((unsigned long)hdr[1]);
    }

    printf("CELCONV: converted %ld sprite entries (table %ld bytes)\n",
           count, first);
    fflush(NULL);
}
/* ------------------------------------------------------------------ */
/* cel engine                                                          */
/*                                                                    */
/* CCB layout and flag values come from the SDK's graphics_ccb.h.      */
/* This implements the common case: an unrotated, unscaled cel at an   */
/* absolute position, either 16-bit direct or 8-bit with a PLUT.       */
/* Rotation/scaling (ccb_HDX/HDY/VDX/VDY) is not applied yet.          */
/* ------------------------------------------------------------------ */

#define SF_CCB_LAST   0x40000000u
#define SF_CCB_SPABS  0x10000000u
#define SF_CCB_PPABS  0x08000000u
#define SF_CCB_LDSIZE 0x04000000u
#define SF_CCB_LDPLUT 0x00800000u

extern void *LookupItem(long item);

/* 3DO packed cel decoder, per the SDK's cel source data spec:
 *
 *   Each row begins on a word boundary.  Word 0 holds, in bits 25-16, the
 *   offset (in words, minus 2) to the next row; bits 15-0 are the first two
 *   bytes of the packet stream.  Packets are bit-packed MSB-first:
 *     01 PACK_LITERAL   6-bit count(+1), then count pixels
 *     11 PACK_REPEAT    6-bit count(+1), then one pixel
 *     10 PACK_TRANSPARENT 6-bit count(+1), no pixel data
 *     00 PACK_EOL       end of row
 */
typedef struct {
    const unsigned char *base;
    long bitpos;          /* bits from base */
} sf_bitstream;

static unsigned long sf_bits(sf_bitstream *bs, int n)
{
    unsigned long v = 0;
    int i;
    for (i = 0; i < n; i++) {
        long byte = (bs->bitpos + i) >> 3;
        int bit = 7 - (int)((bs->bitpos + i) & 7);
        v = (v << 1) | ((bs->base[byte] >> bit) & 1);
    }
    bs->bitpos += n;
    return v;
}

static void sf_blit_ccb_coded(unsigned short *dst, long bw, long bh,
                              long x, long y, long w, long h,
                              const unsigned char *src,
                              const unsigned short *plut,
                              long src_len)
{
    static const int bpp_table[8] = { 0, 1, 2, 4, 6, 8, 16, 0 };
    unsigned long pre0;
    int bits, offset_bytes;
    const unsigned char *rows;
    long row, row_at;

    if (!src || !plut || src_len < 8)
        return;

    /* PRE0 leads the source data when CCBPRE is clear (it is clear here). */
    pre0 = ((unsigned long)src[0] << 24) | ((unsigned long)src[1] << 16) |
           ((unsigned long)src[2] << 8) | (unsigned long)src[3];
    bits = bpp_table[pre0 & 7];
    if (bits == 0)
        return;
    if (pre0 & 0x10)                 /* UNCODED: not a paletted cel */
        return;

    offset_bytes = (bits >= 8) ? 2 : 1;
    rows = src + 4;
    row_at = 0;

    for (row = 0; row < h && row_at >= 0 && row_at + offset_bytes + 8 <= src_len;
         row++) {
        unsigned long offset;
        long bitpos, linerem, guard;

        if (bits >= 8) {
            offset = (((unsigned long)rows[row_at] << 8) |
                      rows[row_at + 1]) & 0x3FF;
        } else {
            offset = rows[row_at];
        }

        bitpos = (row_at + offset_bytes) * 8;
        linerem = w;
        guard = 0;

        while (linerem > 0 && guard++ < 8192 && (bitpos >> 3) + 8 < src_len) {
            unsigned long type, count, idx;
            long k;

            type = 0;
            for (k = 0; k < 2; k++) {
                long b = bitpos + k;
                type = (type << 1) | ((rows[b >> 3] >> (7 - (b & 7))) & 1);
            }
            bitpos += 2;
            if (type == 0)           /* EOL */
                break;

            count = 0;
            for (k = 0; k < 6; k++) {
                long b = bitpos + k;
                count = (count << 1) | ((rows[b >> 3] >> (7 - (b & 7))) & 1);
            }
            bitpos += 6;
            count += 1;

            if (type == 2) {         /* transparent run */
                linerem -= (long)count;
                if (linerem < 0)
                    linerem = 0;
                continue;
            }

            if (type == 1) {         /* literal run */
                for (k = 0; k < (long)count && linerem > 0; k++) {
                    long b, dx, dy;
                    idx = 0;
                    for (b = 0; b < bits; b++) {
                        long bb = bitpos + b;
                        idx = (idx << 1) |
                              ((rows[bb >> 3] >> (7 - (bb & 7))) & 1);
                    }
                    bitpos += bits;
                    dx = x + (w - linerem);
                    dy = y + row;
                    linerem--;
                    if (dy >= 0 && dy < bh && dx >= 0 && dx < bw)
                        dst[dy * bw + dx] = plut[idx & 31];
                }
            } else {                 /* repeat run */
                long b;
                unsigned short px;
                idx = 0;
                for (b = 0; b < bits; b++) {
                    long bb = bitpos + b;
                    idx = (idx << 1) |
                          ((rows[bb >> 3] >> (7 - (bb & 7))) & 1);
                }
                bitpos += bits;
                px = plut[idx & 31];
                for (k = 0; k < (long)count && linerem > 0; k++) {
                    long dx = x + (w - linerem);
                    long dy = y + row;
                    linerem--;
                    if (dy >= 0 && dy < bh && dx >= 0 && dx < bw)
                        dst[dy * bw + dx] = px;
                }
            }
        }

        row_at += (long)(offset + 2) * 4;
    }
}


static void sf_blit_ccb_packed(unsigned short *dst, long bw, long bh,
                               long x, long y, long w, long h,
                               const unsigned char *src);

static void sf_blit_ccb(Bitmap *bm, CCB *ccb)
{
    unsigned short *dst;
    long bw, bh, x, y, w, h, row, col;
    unsigned char *flags;

    if (!bm || !bm->bm_Buffer || !ccb)
        return;

    dst = (unsigned short *)bm->bm_Buffer;
    bw = bm->bm_Width;
    bh = bm->bm_Height;

    x = (long)ccb->ccb_XPos >> 16;   /* CCB positions are 16.16 fixed point */
    y = (long)ccb->ccb_YPos >> 16;
    w = ccb->ccb_Width;
    h = ccb->ccb_Height;
    flags = (unsigned char *)ccb->ccb_Flags;

    if (w <= 0 || h <= 0 || w > 1024 || h > 1024)
        return;

    /* CCB bit 9 = PACKED: the source rows are RLE compressed.
     * Gated: the decoder is new and currently destabilises the frame path,
     * so the default stays on the previous behaviour until it is proven. */
    if (ccb->ccb_Flags & 0x00000200u) {          /* PACKED */  /* PACKED */
        sf_blit_ccb_coded(dst, bw, bh, x, y, w, h,
                          (const unsigned char *)ccb->ccb_SourcePtr,
                          (const unsigned short *)ccb->ccb_PLUTPtr,
                          (long)ccb->ccb_PRE1);
        return;
    }

    /* Text cels created by the shim have no pixel source yet; the 3DO would
     * draw them through its own cel engine.  Skip anything that cannot be a
     * real software cel rather than dereferencing a wild pointer. */
    if (!ccb->ccb_SourcePtr)
        return;

    if (ccb->ccb_Flags & SF_CCB_LDPLUT) {
        unsigned char *src = (unsigned char *)ccb->ccb_SourcePtr;
        unsigned short *plut = (unsigned short *)ccb->ccb_PLUTPtr;

        if (!src || !plut)
            return;
        for (row = 0; row < h; row++) {
            long dy = y + row;
            if (dy < 0 || dy >= bh)
                continue;
            for (col = 0; col < w; col++) {
                long dx = x + col;
                unsigned char idx;
                if (dx < 0 || dx >= bw)
                    continue;
                idx = src[row * w + col];
                if (idx == 0)
                    continue;            /* index 0 is transparent */
                dst[dy * bw + dx] = plut[idx];
            }
        }
    } else {
        unsigned short *src = (unsigned short *)ccb->ccb_SourcePtr;
        const unsigned char *srcb = (const unsigned char *)ccb->ccb_SourcePtr;

        if (!src)
            return;
        for (row = 0; row < h; row++) {
            long dy = y + row;
            if (dy < 0 || dy >= bh)
                continue;
            for (col = 0; col < w; col++) {
                long dx = x + col;
                unsigned short p;
                if (dx < 0 || dx >= bw)
                    continue;
                p = (unsigned short)((srcb[(row * w + col) * 2] << 8) | srcb[(row * w + col) * 2 + 1]);
                if (p == 0)
                    continue;
                dst[dy * bw + dx] = p;
            }
        }
    }
    (void)flags;
}

/* 3DO packed (RLE) cel rows.  Format per the 3DO file spec, as implemented by
 * ScummVM's Cel3DODecoder: each row starts with a big-endian word giving the
 * row length, then lead bytes whose top two bits select the operation:
 *   0 = end of row, 1 = copy N+1 RGB555 pixels, 2 = N+1 black pixels,
 *   3 = repeat the next RGB555 pixel N+1 times. */
static void sf_blit_ccb_packed(unsigned short *dst, long bw, long bh,
                               long x, long y, long w, long h,
                               const unsigned char *src)
{
    const unsigned char *p = src;
    long row;

    if (!p)
        return;

    for (row = 0; row < h; row++) {
        long linecomprem, linerem;
        int stop = 0;

        linecomprem = ((long)((p[0] << 8) | p[1]) + 2) * 4 - 2;
        p += 2;
        if (linecomprem < 0 || linecomprem > 8192)
            return;
        linerem = w;

        while (linerem > 0 && linecomprem > 0 && !stop) {
            unsigned char lead = *p++;
            long count = (lead & 0x3F) + 1;
            linecomprem--;

            switch (lead >> 6) {
            case 0:
                stop = 1;
                break;
            case 1:
                while (count-- > 0 && linerem > 0 && linecomprem > 0) {
                    unsigned short px = (unsigned short)((p[0] << 8) | p[1]);
                    long dy = y + row, dx = x + (w - linerem);
                    p += 2;
                    linecomprem -= 2;
                    linerem--;
                    if (dy >= 0 && dy < bh && dx >= 0 && dx < bw)
                        dst[dy * bw + dx] = px;
                }
                break;
            case 2:
                while (count-- > 0 && linerem > 0) {
                    long dy = y + row, dx = x + (w - linerem);
                    linerem--;
                    if (dy >= 0 && dy < bh && dx >= 0 && dx < bw)
                        dst[dy * bw + dx] = 0;
                }
                break;
            case 3: {
                unsigned short px = (unsigned short)((p[0] << 8) | p[1]);
                p += 2;
                linecomprem -= 2;
                while (count-- > 0 && linerem > 0) {
                    long dy = y + row, dx = x + (w - linerem);
                    linerem--;
                    if (dy >= 0 && dy < bh && dx >= 0 && dx < bw)
                        dst[dy * bw + dx] = px;
                }
                break;
            }
            }
        }

        if (linecomprem > 0)
            p += linecomprem;
    }
}

Err DrawCels(Item bitmapItem, CCB *celList)
{
    Bitmap *bm = (Bitmap *)LookupItem((long)bitmapItem);
    CCB *ccb = celList;
    if (getenv("SF_TRACE")) {
        printf("DRAWCELS item=%ld bm=%p ccb=%p\n", (long)bitmapItem,
               (void *)bm, (void *)ccb);
        fflush(NULL);
    }
    long guard = 0;

    {
        static int shown;
        long count = 0;
        CCB *walk = celList;
        while (walk && count < 200) { count++; walk = walk->ccb_NextPtr; }
        if (getenv("SF_TRACE") && shown < 3) {
            shown++;
            printf("DRAWCELS chain=%ld first flags=%08lx w=%ld h=%ld src=%p\n",
                   count, (unsigned long)celList->ccb_Flags,
                   (long)celList->ccb_Width, (long)celList->ccb_Height,
                   (void *)celList->ccb_SourcePtr);
            fflush(NULL);
        }
    }

    while (ccb) {
        sf_blit_ccb(bm, ccb);
        if (ccb->ccb_Flags & SF_CCB_LAST)
            break;
        ccb = ccb->ccb_NextPtr;
        if (++guard > 4096) {
            printf("HANG: DrawCels chain exceeded 4096\n");
            fflush(NULL);
            break;
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* cel creation                                                        */
/*                                                                    */
/* arm_addgamecel() builds a CCB for one of the game's built-in sprite */
/* types.  The layout it reads is cel_celdata (SF_Celutils.h): the      */
/* field offsets here match the assembly's (plotlist at 36, shade at    */
/* 40, cel_game at 64).                                               */
/* ------------------------------------------------------------------ */

typedef struct {
    long temp_cels;
    long x_pos0, y_pos0, x_pos1, y_pos1, x_pos2, y_pos2, x_pos3, y_pos3;
    CCB **plotlist;
    long shade;
    char *cel_palette;
    char *cel_creation;
    char *cels4x4;
    char *cel_list16;
    char *cel_list32;
    char *cel_game;
    char *cel_map512;
    char *cel_map128;
    char *cache_lookup;
    char *cache_free;
    long cache_freecount;
    char *screen_address0;
    char *screen_address1;
    char *cel_map32;
    char *cel_codedpalette;
    char *pad;
} sf_celdata;

#define SF_CEL_MAXHOLD 256

void arm_addgamecel(sf_celdata *cq, long sprite, long xscale, long yscale)
{
    if (getenv("SF_TRACE")) {
        printf("ADDGAMECEL cq=%p sprite=%ld\n", (void *)cq, (long)sprite);
        fflush(NULL);
    }
    char *base, *data;
    long offset, pixc, flags;
    CCB *ccb;

    if (!cq || !cq->cel_game || !cq->plotlist)
        return;
    if (sprite < 0 || (sf_cel_count > 0 && sprite >= sf_cel_count))
        return;
    if (cq->temp_cels >= SF_CEL_MAXHOLD) {
        printf("WARN: cel list full\n");
        return;
    }

    base = cq->cel_game;
    if (getenv("SF_TRACE")) {
        printf("ADDGAMECEL base=%p sprite=%ld\n", (void *)base, (long)sprite);
        fflush(NULL);
    }
    offset = ((long *)base)[sprite];
    if (offset <= 0 || offset > (8 << 20)) {
        /* Not a plausible byte offset into the sprite blob.  The real cel
         * path sets this table up elsewhere; refuse rather than fault. */
        if (getenv("SF_TRACE")) {
            printf("ADDGAMECEL bad offset=%ld sprite=%ld\n", (long)offset,
                   (long)sprite);
            fflush(NULL);
        }
        return;
    }
    data = base + offset;

    pixc = ((long *)data)[0];
    flags = (long)((unsigned int)((unsigned long *)data)[1]);
    data += 8;                       /* past the PIXC and flags words */

    ccb = cq->plotlist[cq->temp_cels];
    cq->temp_cels++;

    ccb->ccb_PIXC = (u32)pixc;
    ccb->ccb_Flags = (u32)flags;

    if (flags & (1 << 23)) {         /* cel carries its own PLUT */
        ccb->ccb_SourcePtr = (CelData *)(data + 64);
        ccb->ccb_PLUTPtr = data;
    } else {
        ccb->ccb_SourcePtr = (CelData *)data;
    }



    if (getenv("SF_TRACE")) {
        long *src = (long *)ccb->ccb_SourcePtr;
        static int dumped;
        printf("CEL %ld pixc=%08lx flags=%08lx src=%p\n",
               (long)sprite, (unsigned long)pixc, (unsigned long)flags,
               (void *)src);
        if (!dumped && sprite == 14 && src) {
            unsigned char *b = (unsigned char *)src;
            int k;
            dumped = 1;
            printf("CELDUMP:");
            for (k = 0; k < 96; k++)
                printf(" %02x", b[k]);
            printf("\n");
        }
        fflush(NULL);
    }

    /* The packed decoder needs the sprite's byte length to bound row offsets;
     * the sprite table gives it exactly (next entry - this entry).  Packed cels
     * do not use PRE1, so stash it there. */
    if (sf_cel_table && sf_cel_count > 0 && sprite + 1 < sf_cel_count)
        ccb->ccb_PRE1 = (u32)(sf_cel_table[sprite + 1] - offset);
    else
        ccb->ccb_PRE1 = (u32)(4096 - offset);

    ccb->ccb_XPos = (cq->x_pos0 + 160) << 16;
    ccb->ccb_YPos = (cq->y_pos0 + 120) << 16;

    ccb->ccb_HDX = xscale << 10;
    ccb->ccb_HDY = 0;
    ccb->ccb_VDX = 0;
    ccb->ccb_VDY = yscale << 6;
    ccb->ccb_HDDX = 0;
    ccb->ccb_HDDY = 0;
}

/* cel_celdata control block shared with the game (SF_Celutils.c) */
extern char cel_quad[];

extern long planet_1_x_pos, planet_1_y_pos, planet_1_z_pos;
extern long planet_2_x_pos, planet_2_y_pos, planet_2_z_pos;

static void sf_plot_planet(long px_, long py_, long pz_, long ref)
{
    long r[3], persp, sx, sy;
    sf_celdata *cq = (sf_celdata *)cel_quad;

    sf_rot_camera(px_, py_, pz_, r);

    if (getenv("SF_TRACE")) {
        static int n;
        if (n++ < 6) {
            printf("PLANET in=%ld,%ld,%ld r=%ld,%ld,%ld\n", (long)px_, (long)py_,
                   (long)pz_, (long)r[0], (long)r[1], (long)r[2]);
            fflush(NULL);
        }
    }

    if (r[1] < 8192)
        return;

    persp = perspective_table[(r[1] & ~63L) >> 4];
    sx = (long)(((long long)r[0] * persp) >> 16);
    sy = (long)(((long long)r[2] * persp) >> 16);

    if (sx > 320 || sx < -320 || sy > 240 || sy < -240)
        return;

    cq->x_pos0 = sx;
    cq->y_pos0 = sy;
    cq->shade = 12;
    arm_addgamecel(cq, ref, 1024, 1024);

    /* The game's temporary CCBs leave Width/Height unset because the 3DO cel
     * engine derives size from the cel data; a software blitter needs them.
     * PLANET_SIZE (48) is the game's own on-screen planet size. */
    if (cq->temp_cels > 0 && cq->plotlist) {
        CCB *c = cq->plotlist[cq->temp_cels - 1];
        if (c) {
            c->ccb_Width = 48;
            c->ccb_Height = 48;
        }
    }

    if (getenv("SF_TRACE")) {
        static int n;
        if (n++ < 4) {
            printf("PLANET ref=%ld r=%ld,%ld,%ld scr=%ld,%ld cels=%ld\n",
                   ref, (long)r[0], (long)r[1], (long)r[2],
                   (long)sx, (long)sy, (long)cq->temp_cels);
            fflush(NULL);
        }
    }
}

/* ------------------------------------------------------------------ */
/* entity plotting                                                      */
/*                                                                      */
/* machine_code_land_plot() walks the z-sorted plot list built by        */
/* draw_land() and projects every entity.  The 3DO hardware rasterised   */
/* it; here each entity becomes a cel on the same list.                  */
/* ------------------------------------------------------------------ */

typedef struct {
    long distance;
    void *graphic_address;
    long ref;
    void *next_address;
} sf_zsort_item;

extern sf_zsort_item *sf_zsort_bucket(long idx);

extern long camera_x_position, camera_y_position, camera_z_position;


/* graphics_details starts with clip_size, score, graphic_adr (offset 8). */
static long sf_ship_sprite(long ship_type)
{
    long *details;

    (void)ships_adr;
    (void)details;
    /* The ship type is itself the game sprite number used by arm_addgamecel. */
    if (ship_type < 0 || ship_type > 255)
        return -1;
    return ship_type;
}

/* ------------------------------------------------------------------ */
/* Landscape drawing                                                    */
/*                                                                     */
/* The land nodes live in rotated_coords[3200][3] - three longs per     */
/* node - so do_perspective's four-long stride is wrong for them and    */
/* they get a projector of their own here.                              */
/*                                                                     */
/* plot_land_section_3 works entirely in screen space once that is      */
/* done: a section is a 17x17 block of nodes (16x16 cells) with a row   */
/* stride of 17 nodes.                                                  */
/* ------------------------------------------------------------------ */

extern long rotated_coords[3200][3];
/* The height each landscape node was built from.  Colouring a cell
 * from a separately computed map index disagreed with the geometry -
 * high ground came out painted as water - so the height is recorded
 * here, next to the node it produced. */
static unsigned char sf_land_hgt[3200];

/* defined further down */
static void sf_fill_poly(Bitmap *bm, long *xs, long *ys, long count,
                         unsigned short colour);

static long sf_land_sx[3200];
static long sf_land_sy[3200];
static long sf_land_depth[3200];
static long sf_land_cells;
static long sf_land_cells_seen;

static void sf_project_land(void)
{
    long i;

    for (i = 0; i < 3200; i++) {
        long x = rotated_coords[i][0];
        long y = rotated_coords[i][1];
        long z = rotated_coords[i][2];
        long d = (y < 0) ? -y : y;
        long p;

        if (d > 16383L * 16)
            d = 16383L * 16;
        p = perspective_table[(d & ~63L) >> 4];

        sf_land_sx[i] = (long)(((long long)x * p) >> 16);
        sf_land_sy[i] = (long)(((long long)z * p) >> 16);
        sf_land_depth[i] = y;
    }
}

/* Draw one section: 16x16 cells starting at node base. */
static void sf_land_section(long base, long halfw, long halfh, Bitmap *bm,
                            long base_row, long base_col, long stride)
{
    long row, col;

    for (row = 0; row < 16; row++) {
        for (col = 0; col < 16; col++) {
            /* The row stride is the grid's width, not the section's: the
             * high-resolution grid is 33 nodes across, so stepping by 17 read
             * nodes from the wrong row and produced the horizontal striping. */
            long n0 = base + row * stride + col;
            long n1 = n0 + 1;
            long n2 = n0 + stride;
            long n3 = n2 + 1;
            long xs[4], ys[4];
            long s0, s1, s2, s3;

            if (n3 >= 3200)
                continue;

            sf_land_cells_seen++;

            /* cull: every corner must be in front of the camera.
             * SF_NOCULL skips it, so a frame with no terrain can be told apart
             * from a frame where terrain is drawn in the wrong place. */
            if (!getenv("SF_NOCULL")) {
                if (sf_land_depth[n0] < 8192 || sf_land_depth[n1] < 8192 ||
                    sf_land_depth[n2] < 8192 || sf_land_depth[n3] < 8192)
                    continue;
            }

            xs[0] = sf_land_sx[n0] + halfw; ys[0] = sf_land_sy[n0] + halfh;
            xs[1] = sf_land_sx[n1] + halfw; ys[1] = sf_land_sy[n1] + halfh;
            xs[2] = sf_land_sx[n3] + halfw; ys[2] = sf_land_sy[n3] + halfh;
            xs[3] = sf_land_sx[n2] + halfw; ys[3] = sf_land_sy[n2] + halfh;

            /* Colour by height, the way the 3DO version does: sea below the
             * shoreline, greens on the lowlands, browns and greys above.  The
             * height is the same byte Rotate_Land.c samples, so this reads the
             * map rather than inventing a shade. */
            /* Colour from the height this node was built from, not from a
             * separately computed map index - the two disagreed and painted
             * high ground as water. */
            s2 = (n0 < 3200) ? (long)sf_land_hgt[n0] : 17;
            if (s2 < 17) {
                /* sea */
                s1 = 1;  s3 = 10;  s0 = 24;
            } else if (s2 < 34) {
                s1 = 3;  s3 = 26;  s0 = 6;
            } else if (s2 < 52) {
                s1 = 8;  s3 = 30;  s0 = 8;
            } else if (s2 < 66) {
                s1 = 18; s3 = 20;  s0 = 8;
            } else {
                s1 = 24; s3 = 24;  s0 = 24;
            }

            if (getenv("SF_TRACE")) {
                static int showncell;
                if (showncell < 3) {
                    showncell++;
                    printf("LANDCELL quad=(%ld,%ld)-(%ld,%ld) colour=%04x\n",
                           xs[0], ys[0], xs[2], ys[2], (unsigned)(s2 | s3 | s1));
                    fflush(NULL);
                }
            }
            sf_fill_poly(bm, xs, ys, 4,
                         (unsigned short)((s1 << 11) | ((s3 << 1) << 5) | s0));
            sf_quads_drawn++;
            sf_land_cells++;
        }
    }
}

void machine_code_land_plot(void)
{
    extern char cel_quad[];
    sf_celdata *cq = (sf_celdata *)cel_quad;
    long bucket;

    /* The game only prepares and plots landscape outside a space mission:
     * Draw_Frame.c calls rotate_land() under `if (planet_info.space_mission
     * != 1)`, and this function returns before any land plotter otherwise.
     * The demo is a space mission, so the land path is unreachable from the
     * usual test setup.  SF_LAND forces it, which is the only way to exercise
     * the terrain code outside a ground mission. */
    if (getenv("SF_PITCH")) {
        /* Rotate_Land.c builds the landscape grid steps from the camera's own
         * rotations, so pitching the camera down is what brings the ground
         * into view when the mission camera is looking level.  Units are 1024
         * to a circle, so 256 is a quarter turn. */
        extern long camera_x_rotation, camera_y_rotation;
        camera_x_rotation = atol(getenv("SF_PITCH"));
        if (getenv("SF_YAW"))
            camera_y_rotation = atol(getenv("SF_YAW"));
    }

    if (getenv("SF_ALT")) {
        /* Ground missions put the camera a few kilometres up; the space demo
         * leaves it far higher, which is why every terrain node ends up behind
         * the viewer.  SF_ALT forces a ground-like altitude so the land path
         * can be exercised. */
        extern long camera_z_position;
        camera_z_position = atol(getenv("SF_ALT"));
    }

    if (getenv("SF_AUDIOTEST")) {
        extern int sf_audio_selftest(void);
        static int done_audio;
        if (!done_audio) {
            done_audio = 1;
            printf("AUDIOTEST %s\n",
                   sf_audio_selftest() ? "PASS" : "FAIL");
            fflush(NULL);
        }
    }

    if (getenv("SF_GROUND") || getenv("SF_LAND")) {
        /* The mission loader sets this from the disc's mission data, and the
         * whole land path hangs off it.  Forcing it to zero makes the game
         * take the ground-mission branch in Draw_Frame.c on the next frame,
         * which is the only way to see terrain from the space demo. */
        extern planet_data planet_info;
        planet_info.space_mission = 0;
    }

    if (getenv("SF_LAND")) {
        extern void rotate_land(void);
        extern long rotated_coords[3200][3];
        static int shown;
        long k, mnx = 0, mxx = 0, mny = 0, mxy = 0;

        rotate_land();
        sf_project_land();

        {
            Bitmap *lbm = sf_current_bitmap();
            if (lbm && lbm->bm_Buffer) {
                long halfw = (long)lbm->bm_Width / 2;
                long halfh = (long)lbm->bm_Height / 2;
                long sec;

                /* The 33x33 grid holds four 17x17 sections across and down,
                 * each starting 17 nodes after the last. */
                /* A 33x33 grid holds four 17x17 sections, at rows 0 and 16
                 * and columns 0 and 16. */
                {
                    static const long bases[4] = { 0, 16, 16 * 33, 16 * 33 + 16 };
                    for (sec = 0; sec < 4; sec++)
                        sf_land_section(bases[sec], halfw, halfh, lbm,
                                    (sec / 2) * 16, (sec % 2) * 16, 33);

                    /* The mid-resolution grid is a single 17x17 block at
                     * index 1089 and covers everything beyond the near grid,
                     * stretching the ground out past the near field. */
                    {
                        long before = sf_land_cells;
                        sf_land_section(1089, halfw, halfh, lbm, 0, 0, 17);
                        if (getenv("SF_TRACE")) {
                            static int shownmid;
                            if (shownmid < 3) {
                                shownmid++;
                                printf("MIDGRID cells=%ld depth0=%ld\n",
                                       sf_land_cells - before,
                                       (long)sf_land_depth[1089]);
                                fflush(NULL);
                            }
                        }
                    }
                }
            }
        }

        if (getenv("SF_TRACE") && shown < 3) {
            shown++;
            for (k = 0; k < 33 * 33; k++) {
                if (rotated_coords[k][0] < mnx) mnx = rotated_coords[k][0];
                if (rotated_coords[k][0] > mxx) mxx = rotated_coords[k][0];
                if (rotated_coords[k][1] < mny) mny = rotated_coords[k][1];
                if (rotated_coords[k][1] > mxy) mxy = rotated_coords[k][1];
            }
            printf("LANDNODES x[%ld..%ld] y[%ld..%ld] node0=%ld,%ld,%ld\n",
                   mnx, mxx, mny, mxy,
                   (long)rotated_coords[0][0], (long)rotated_coords[0][1],
                   (long)rotated_coords[0][2]);
            fflush(NULL);
        }
    }

    sf_ship_cels = 0;
    sf_ships_drawn = 0;
    sf_quads_drawn = 0;
    {
        static int done;
        done = 0;
    }
    /* Terrain, when this is a ground mission.  The nodes have already been
     * built by rotate_land() from Draw_Frame.c, so all that is left is to
     * project them and walk the sections. */
    {
        extern planet_data planet_info;
        if (planet_info.space_mission == 0) {
            Bitmap *lbm = sf_current_bitmap();
            if (lbm && lbm->bm_Buffer) {
                long halfw = (long)lbm->bm_Width / 2;
                long halfh = (long)lbm->bm_Height / 2;
                long sec;
                /* The 3DO paints sky and horizon before the landscape
                 * (arm_plotsky), which is still a stub here - so the buffer
                 * kept whatever the previous frame or the game's own drawing
                 * left in it and the terrain showed through noise.  A simple
                 * vertical sky gradient stands in, which makes the landscape
                 * legible and costs one pass over the frame. */
                {
                    long yy, xx;
                    unsigned short *px = (unsigned short *)lbm->bm_Buffer;
                    for (yy = 0; yy < (long)lbm->bm_Height; yy++) {
                        /* horizon-ish blend: deep blue at the top, pale below */
                        long t = (yy * 16) / (long)lbm->bm_Height;
                        long r = 2 + t / 2;
                        long g = 6 + t;
                        long b = 20 - t / 2;
                        unsigned short sky = (unsigned short)((r << 11) | ((g << 1) << 5) | b);
                        for (xx = 0; xx < (long)lbm->bm_Width; xx++)
                            px[yy * lbm->bm_Width + xx] = sky;
                    }
                }

                sf_project_land();
                {
                    static const long bases[4] = { 0, 16, 16 * 33, 16 * 33 + 16 };
                    sf_land_cells = 0;
                    sf_land_cells_seen = 0;
                    for (sec = 0; sec < 4; sec++)
                        sf_land_section(bases[sec], halfw, halfh, lbm,
                                    (sec / 2) * 16, (sec % 2) * 16, 33);

                    /* Then the coarser grid at 1089, which covers the ground
                     * from the near grid's edge out to the horizon. */
                    {
                        long before = sf_land_cells;
                        sf_land_section(1089, halfw, halfh, lbm, 0, 0, 17);
                        /* Then the coarse level at 1378, for ground
                         * beyond the mid grid. */
                        {
                            long before3 = sf_land_cells;
                            sf_land_section(1378, halfw, halfh, lbm, 0, 0, 9);
                        sf_land_section(1459, halfw, halfh, lbm, 0, 0, 5);
                        sf_land_section(1484, halfw, halfh, lbm, 0, 0, 3);
                            if (getenv("SF_TRACE")) {
                                static int shc3;
                                if (shc3 < 3) {
                                    shc3++;
                                    printf("COARSE cells=%ld d0=%ld\n",
                                           sf_land_cells - before3,
                                           (long)sf_land_depth[1378]);
                                    fflush(NULL);
                                }
                            }
                        }
                        if (getenv("SF_TRACE")) {
                            static int shownmid2;
                            if (shownmid2 < 3) {
                                shownmid2++;
                                printf("MIDGRID cells=%ld depth0=%ld\n",
                                       sf_land_cells - before,
                                       (long)sf_land_depth[1089]);
                                fflush(NULL);
                            }
                        }
                    }

                    if (getenv("SF_TRACE")) {
                        static int shownland;
                        if (shownland < 3) {
                            shownland++;
                            printf("LANDCELLS seen=%ld drawn=%ld\n",
                                   sf_land_cells_seen, sf_land_cells);
                            fflush(NULL);
                        }
                    }
                }
            }
        }
    }

    if (!cq || !cq->plotlist)
        return;

    if (getenv("SF_TRACE")) {
        static int shown;
        if (!shown) {
            shown = 1;
            printf("LANDPLOT: ships_adr=%p persp=%p cels=%ld\n",
                   (void *)ships_adr, (void *)perspective_table,
                   (long)cq->temp_cels);
            fflush(NULL);
        }
    }
    for (bucket = 127; bucket >= 0; bucket--) {
        sf_zsort_item *item = sf_zsort_bucket(bucket);
        long guard = 0;

        while (item && guard++ < 512) {

            if (item->ref == 0 && item->graphic_address) {
                ship_stack *ship = (ship_stack *)item->graphic_address;
                long type = ship->type;
                long sprite = sf_ship_sprite(type);
                long wx = ship->x_pos, wy = ship->y_pos, wz = ship->z_pos;
                long sx_rot = ship->x_rot, sy_rot = ship->y_rot, sz_rot = ship->z_rot;
                long rel[3], persp, sx, sy, r4, clip;

                if (getenv("SF_TRACE")) {
                    static int shown;
                    if (!shown) {
                        shown = 1;
                        printf("SHIPDBG type=%ld sprite=%ld pos=%ld,%ld,%ld cam=%ld,%ld,%ld\n",
                               (long)type, (long)sprite,
                               (long)wx, (long)wy, (long)wz,
                               (long)camera_x_position, (long)camera_y_position,
                               (long)camera_z_position);
                        fflush(NULL);
                    }
                }
                /* The real path (see PORT_STATUS round 80/81):
                 *   centre = the ship's camera-space position
                 *   graphic = ships_data[type].graphic_adr
                 *   movements = setup_ship_rotations
                 *   rotate_graphic(movements, centre)
                 *   plot_graphic_links(graphic + *(long*)graphic) */
                {
                    char *g;
                    long move[9];
                    long centre[3];
                    long off;

                    if (ships_adr && type >= 0 && type <= 255)
                        g = (char *)((long *)ships_adr)[type * 16 + 2];
                    else
                        g = NULL;

                    if (g) {
                        if (getenv("SF_TRACE")) {
                            static int sz;
                            if (sz < 3) {
                                sz++;
                                printf("SIZE type=%ld x=%ld y=%ld z=%ld clip=%ld\n",
                                       (long)type,
                                       (long)((long *)ships_adr)[type * 16 + 6],
                                       (long)((long *)ships_adr)[type * 16 + 7],
                                       (long)((long *)ships_adr)[type * 16 + 8],
                                       (long)((long *)ships_adr)[type * 16 + 0]);
                                fflush(NULL);
                            }
                        }
                        if (getenv("SF_ONESHIP")) {
                            /* Put this ship straight ahead, unrotated, so its
                             * silhouette can be judged on its own. */
                            static int done;
                            if (done)
                                continue;
                            done = 1;
                            wx = camera_x_position;
                            wy = camera_y_position - (3000L << 12);
                            wz = camera_z_position;
                            ship->x_rot = 0;
                            ship->y_rot = 0;
                            ship->z_rot = 0;
                        }
                        if (getenv("SF_TRACE")) {
                            static int sh;
                            if (sh < 2) {
                                int k;
                                sh++;
                                printf("SHIPG type=%ld g=%p off=%ld\n",
                                       (long)type, (void *)g,
                                       (long)*(long *)g);
                                printf("SHIPHDR:");
                                for (k = 0; k < 48; k++)
                                    printf(" %02x", (unsigned char)g[k]);
                                printf("\n");
                                printf("SHIPHDR words:");
                                for (k = 0; k < 40; k += 4)
                                    printf(" [%d]=%08lx", k,
                                           (unsigned long)*(long *)(g + k));
                                printf("\n");
                                fflush(NULL);
                            }
                        }
                        /* The ship's position relative to the camera, in the
                         * fixed-point scale plot_ship uses: x and y are
                         * (pos - cam) >> 12, z is (cam - pos) >> 12. */
                        rel[0] = (long)((int32_t)((uint32_t)(wx - camera_x_position)) >> 12);
                        rel[1] = (long)((int32_t)((uint32_t)(wy - camera_y_position)) >> 12);
                        rel[2] = (long)((int32_t)((uint32_t)(camera_z_position - wz)) >> 12);
                        sf_rot_camera(rel[0], rel[1], rel[2], rel);

                        /* The ship world's y axis runs opposite to the
                         * camera's; without this every face is behind the
                         * camera and gets culled. */
                        rel[1] = -rel[1];
                        centre[0] = rel[0];
                        centre[1] = rel[1];
                        centre[2] = rel[2];

                        graphic_start_adr = g;
                        sf_setup_ship_rotations(ship, move);
                        rotate_graphic(move, centre);

                        /* A graphic holds up to three link groups; the offsets
                         * are at graphic[0], [4] and [8], and zero means that
                         * group has no polygons.  Group 0 is the fuselage -
                         * the wings are in the other groups, which is why ships
                         * drew as a narrow body with nothing else.  In
                         * Plot_Graphic.s this is plot_poly_group_0/1/2. */
                        {
                            int gidx;
                            for (gidx = 0; gidx < 3; gidx++) {
                                long goff = ((long *)g)[gidx];
                                if (goff != 0)
                                    plot_graphic_links((unsigned char *)(g + goff));
                            }
                        }
                        off = *(long *)g;
                        if (off != 0) {
                            if (getenv("SF_TRACE")) {
                                static int shownx;
                                if (shownx < 3) {
                                    shownx++;
                                    /* Printed out here, after the call returns,
                                     * so these are whole-call totals rather
                                     * than whatever the loop had done so far. */
                                    printf("LINKBOX x=%ld..%ld y=%ld..%ld centre=%ld,%ld,%ld depth=%ld persp=%ld  ",
                                    sf_bx0, sf_bx1, sf_by0, sf_by1,
                                    sf_dbg_centre[0], sf_dbg_centre[1], sf_dbg_centre[2],
                                    sf_dbg_depth, sf_dbg_persp);
                                    printf("LINKTOTAL faces=%ld filled=%ld "
                                           "behind=%ld clip=%ld back=%ld flag=%ld\n",
                                           sf_iter, sf_filled, sf_rej_behind,
                                           sf_rej_clip, sf_rej_back, sf_rej_flag);
                                    fflush(NULL);
                                }
                            }
                            sf_ships_drawn++;
                        }
                    }
                }
            }
            item = (sf_zsort_item *)item->next_address;
        }
    }

    if (getenv("SF_TRACE")) {
        static int shown;
        if (shown < 3) {
            shown++;
            printf("LANDPLOT: ships=%ld quads=%ld depth min=%ld max=%ld n=%ld\n",
                   sf_ships_drawn, sf_quads_drawn,
                   (long)sf_dbg_min, (long)sf_dbg_max, (long)sf_dbg_n);
            sf_dbg_min = 0x7FFFFFFF;
            sf_dbg_max = -0x7FFFFFFF;
            sf_dbg_n = 0;
            fflush(NULL);
        }
    }
}

void plot_planets(void)
{
    if (getenv("SF_PLANETTEST")) {
        /* Put a planet dead ahead so it survives the cull, whatever the
         * camera is doing - verifies the cel path with real content. */
        sf_plot_planet(0, 16384, 0, 14);
        return;
    }
    sf_plot_planet(planet_1_x_pos, planet_1_y_pos, planet_1_z_pos, 14);
    sf_plot_planet(planet_2_x_pos, planet_2_y_pos, planet_2_z_pos, 15);
}

/* Stars must be emitted as cels: draw_frame only builds a plot list, and the
 * frame is cleared after it, so immediate pixel writes are erased.  The list is
 * drawn later by DrawCels during screen_update. */
extern char cel_quad[];

static void sf_add_dot_cel(long x, long y)
{
    static unsigned char dot[2] = { 0xFF, 0xFF };   /* one RGB555 white pixel */
    static CCB ccb_template;
    sf_celdata *cq = (sf_celdata *)cel_quad;
    CCB *ccb;

    if (!cq->plotlist || cq->temp_cels >= SF_CEL_MAXHOLD)
        return;

    ccb = cq->plotlist[cq->temp_cels];
    if (!ccb)
        return;

    memset(&ccb_template, 0, sizeof ccb_template);
    ccb_template.ccb_Flags = 0x10000000u | 0x04000000u;  /* SPABS | LDSIZE */
    ccb_template.ccb_SourcePtr = (CelData *)dot;
    ccb_template.ccb_Width = 1;
    ccb_template.ccb_Height = 1;
    {
        CCB *next = ccb->ccb_NextPtr;   /* preset by cel_initialise: keep the chain */
        *ccb = ccb_template;
        ccb->ccb_NextPtr = next;
    }
    ccb->ccb_XPos = x << 16;
    ccb->ccb_YPos = y << 16;

    cq->temp_cels++;
}

/* Debug: draw a grid of game sprites through the real cel decoder, to check
 * that it handles more than the one planet sprite.  SF_SHEET=1. */
void sf_draw_sprite_sheet(void)
{
    extern char cel_quad[];
    sf_celdata *cq = (sf_celdata *)cel_quad;
    char *base = cq->cel_game;
    long *tab = (long *)base;
    int i;

    if (!base || !cq->plotlist || sf_cel_count <= 0)
        return;

    for (i = 0; i < 48 && i < sf_cel_count; i++) {
        long off = tab[i];
        long next = (i + 1 < sf_cel_count) ? tab[i + 1] : off + 1024;
        unsigned long flags;
        CCB *ccb, *saved_next;

        if (off <= 0 || off >= (1 << 20))
            continue;
        if (cq->temp_cels >= SF_CEL_MAXHOLD)
            break;
        ccb = cq->plotlist[cq->temp_cels];
        if (!ccb)
            break;

        /* sf_fix_gamecels already converted these words: do not swap again. */
        flags = (unsigned long)(*(long *)(base + off + 4));

        saved_next = ccb->ccb_NextPtr;
        memset(ccb, 0, sizeof *ccb);
        ccb->ccb_NextPtr = saved_next;
        ccb->ccb_Flags = (u32)flags;
        ccb->ccb_SourcePtr = (CelData *)(base + off + 8 + 64);
        ccb->ccb_PLUTPtr = base + off + 8;
        ccb->ccb_Width = 48;
        ccb->ccb_Height = 48;
        ccb->ccb_PRE1 = (u32)(next - off);
        ccb->ccb_XPos = (long)((i % 6) * 52) << 16;
        ccb->ccb_YPos = (long)((i / 6) * 52) << 16;
        cq->temp_cels++;
    }
    printf("SHEET: queued %ld cels\n", (long)cq->temp_cels);
    fflush(NULL);
}


/* Debug: draw one game sprite at the centre of the screen, to identify it.
 * Set SF_SPRITE=<n>. */
void sf_draw_one_sprite(long n)
{
    extern char cel_quad[];
    sf_celdata *cq = (sf_celdata *)cel_quad;
    char *base = cq->cel_game;
    long *tab = (long *)base;
    long off, next;
    CCB *ccb, *saved;

    if (!base || !cq->plotlist || n < 0 || n >= sf_cel_count)
        return;

    off = tab[n];
    next = (n + 1 < sf_cel_count) ? tab[n + 1] : off + 1024;
    ccb = cq->plotlist[cq->temp_cels];
    if (!ccb)
        return;

    saved = ccb->ccb_NextPtr;
    memset(ccb, 0, sizeof *ccb);
    ccb->ccb_NextPtr = saved;
    ccb->ccb_Flags = (u32)(*(long *)(base + off + 4));
    ccb->ccb_SourcePtr = (CelData *)(base + off + 8 + 64);
    ccb->ccb_PLUTPtr = base + off + 8;
    ccb->ccb_Width = 48;
    ccb->ccb_Height = 48;
    ccb->ccb_PRE1 = (u32)(next - off);
    ccb->ccb_XPos = (long)(160 - 24) << 16;
    ccb->ccb_YPos = (long)(120 - 24) << 16;
    cq->temp_cels++;
}

static long atoi_sf(const char *s)
{
    long v = 0;
    while (s && *s >= '0' && *s <= '9') {
        v = v * 10 + (*s - '0');
        s++;
    }
    return v;
}

/* Debug: draw one game sprite at the centre of the screen, to identify it.
 * Set SF_SPRITE=<n>. */


/* ------------------------------------------------------------------ */
/* rotate_graphic - rotate a graphic's nodes into view                  */
/*                                                                      */
/* This is the foundation of the polygon path (ships, explosions).      */
/* The node table at graphic+40 holds three bytes per node: one for the */
/* x plane, one for y, one for z.  Each byte says how to move the node  */
/* relative to the centre:                                              */
/*                                                                      */
/*   bit 7  set = subtract, clear = add                                 */
/*   bit 6  set = arithmetic shift right, clear = shift left            */
/*   bits 4-0  shift amount (0 = no movement)                          */
/*                                                                      */
/* The nine movement words are three (x,y,z) triples, one triple per    */
/* plane.  Reading the assembly again: the same shift and sign apply to */
/* all three components of the triple being used.                       */
/* ------------------------------------------------------------------ */

/* These are assembly data exports used by the polygon path.  Defined here so
 * the port has one owner for them. */
char *graphic_start_adr;
long silly_x, silly_y;
static Bitmap *sf_plot_target;   /* test hook; NULL = live screen */


/* do_perspective: project a list of rotated 3D nodes to 2D screen coords.
 * Each node occupies 4 longs (x, y, z, spare) in both source and destination,
 * matching the 16-byte stride the rotation loop writes. */
void do_perspective(long *src, long *pex, long *dst, long count)
{
    long i;

    if (!src || !pex || !dst)
        return;

    if (getenv("SF_TRACE")) {
        static int shown;
        if (shown < 4) {
            shown++;
            printf("PERSP count=%ld node0=%ld,%ld,%ld pex[0]=%ld pex[512]=%ld\n",
                   (long)count,
                   (long)src[0], (long)src[1], (long)src[2],
                   (long)pex[0], (long)pex[512]);
            fflush(NULL);
        }
    }

    for (i = 0; i < count; i++) {
        long y = src[i * 4 + 1];
        long persp;

        if (y < 0)
            y = -y;
        /* pex_table has 16384 entries indexed by (y>>4), so cap y one entry
         * short of the end rather than exactly on it. */
        if (y > (16383L * 16))
            y = 16383L * 16;
        persp = pex[(y & ~63L) >> 4];

        dst[i * 4 + 0] = (long)(((long long)src[i * 4 + 0] * persp) >> 16);
        dst[i * 4 + 1] = (long)(((long long)src[i * 4 + 2] * persp) >> 16);
        dst[i * 4 + 2] = src[i * 4 + 1];
        dst[i * 4 + 3] = 0;
    }
}


extern void do_perspective(long *src, long *pex, long *dst, long count);

/* rotate_node_by_ship: rotate a vector first by the ship's own attitude,
 * then by the camera.  Order matters and follows the assembly exactly:
 *   z (ship), y (ship), x (camera_x - ship_x, wrapped), y (camera), z (camera)
 * The x step wraps by adding 1024 when the subtraction goes negative, which is
 * the assembly's explicit underflow check. */
/* ------------------------------------------------------------------ */
/* fast_rotation - build the landscape node grids                       */
/*                                                                     */
/* Called once per frame from Rotate_Land.c with the rotated grid steps.*/
/* Two stages, in this order: the height lookup table must exist before */
/* the node walk can use it.                                            */
/*                                                                     */
/* Argument layout (Plot_Land.s:32):                                    */
/*   0  land x start  1  land y start                                   */
/*   2  offset x      3  offset y     4  offset z                       */
/*   5  hoz x         6  hoz y        7  hoz z                          */
/*   8  vert x        9  vert y      10  vert z                         */
/*  11  outer x start 12 outer y start 13..15 outer offset              */
/*  then the same five-word group for outer levels 2 to 5               */
/* ------------------------------------------------------------------ */

extern long quick_height_table[256][4];
/* The terrain heights live in height_map, which the mission loader fills and
 * Explosion.c even writes craters into.  The assembly referenced the same data
 * under the name landscape_heights; reading height_map directly means terrain
 * follows the real map instead of a zero-filled placeholder. */
extern char height_map[256][256];
extern long rotated_coords[3200][3];

/* rotate_land_node_from_c - rotate one landscape vector.
 *
 * Maths_Stuff.s:421.  The data block is six words: x, y, z position, then the
 * x, y and z rotations (1024 to a circle, stored << 10).  The rotated position
 * is written back over the first three words.
 *
 * This was a stub returning zero, which is why the landscape grid steps
 * hoz_x..vert_z were always zero: Rotate_Land.c builds them by calling this,
 * so the grid never rotated and never followed the camera, and terrain
 * projected to the same place whatever the camera did.
 */
void rotate_land_node_from_c(long *d)
{
    long x, y, z, ax, ay, az;

    if (!d)
        return;

    x = d[0];
    y = d[1];
    z = d[2];
    ax = d[3] >> 10;
    ay = d[4] >> 10;
    az = d[5] >> 10;

    sf_rot_x(&x, &y, ax);
    sf_rot_y(&y, &z, ay);
    sf_rot_z(&x, &z, az);

    d[0] = x;
    d[1] = y;
    d[2] = z;
}

extern long rotated_coords[3200][3];

long fast_rotation(long *vars, long res)
{
    long bx = quick_height_table[0][0];
    long by = quick_height_table[0][1];
    long bz = quick_height_table[0][2];
    long *out = &rotated_coords[0][0];
    long nidx = 0;
    long i;

    if (!vars)
        return 0;

    if (getenv("SF_TRACE")) {
        static int shownh;
        if (shownh < 2) {
            int yy, xx, mn = 255, mx = 0;
            shownh++;
            for (yy = 0; yy < 256; yy++)
                for (xx = 0; xx < 256; xx++) {
                    int h = (unsigned char)height_map[yy][xx];
                    if (h < mn) mn = h;
                    if (h > mx) mx = h;
                }
            printf("HEIGHTMAP min=%d max=%d res=%ld\n", mn, mx, (long)res);
            fflush(NULL);
        }
    }

    /* ---- stage 1: the height lookup table ------------------------- */
    /* Entry 0 is the unit height, filled in by Rotate_Land.c.  Land
     * heights 17..255 each add one base step; height 17 is the zero
     * reference.  Entry count is 256. */
    quick_height_table[17][0] = 0;
    quick_height_table[17][1] = 0;
    quick_height_table[17][2] = 0;

    for (i = 18; i < 256; i++) {
        quick_height_table[i][0] = quick_height_table[i - 1][0] + bx;
        quick_height_table[i][1] = quick_height_table[i - 1][1] + by;
        quick_height_table[i][2] = quick_height_table[i - 1][2] + bz;
    }

    /* Sea, heights 0..16: the assembly starts four height units below
     * land level and advances at half the step rate, so the shoreline is
     * a gentle slope rather than a cliff.  Approximated here as a linear
     * ramp from -4 steps at height 0 to 0 at height 17.  The exact pair
     * emission in calc_table_loop_sea is worth checking against once
     * there is terrain on screen to compare with. */
    for (i = 0; i <= 16; i++) {
        long up = 4 - ((i * 4) / 16);        /* 4 down to 0 */
        quick_height_table[i][0] = -(bx * up);
        quick_height_table[i][1] = -(by * up);
        quick_height_table[i][2] = -(bz * up);
    }

    /* ---- stage 2: the node grids ---------------------------------- */
    /* The high-resolution 33x33 grid occupies nodes 0..1088.  When a
     * coarser resolution is requested it is skipped by advancing the
     * output pointer, never by rebuilding, so every level keeps a fixed
     * base index for the plotters. */
    if (res == 0) {
        long lx = vars[0] & 255;
        long ly = vars[1] & 255;
        long ox = vars[2], oy = vars[3], oz = vars[4];
        long hx = vars[5], hy = vars[6], hz = vars[7];
        long vx = vars[8], vy = vars[9], vz = vars[10];
        long row, col;

        for (row = 0; row < 33; row++) {
            for (col = 0; col < 33; col++) {
                long h = (unsigned char)height_map[ly][lx];
                long *d = quick_height_table[h];

                *out++ = ox - (d[0] >> 6);
                *out++ = oy - (d[1] >> 6);
                *out++ = oz - (d[2] >> 6);
                if (nidx < 3200) sf_land_hgt[nidx++] = (unsigned char)h;

                ox += hx;
                oy += hy;
                oz += hz;
                lx = (lx + 1) & 255;
            }
            /* back to the start of the row, then down one line */
            ox -= hx << 5;
            oy -= hy << 5;
            oz -= hz << 5;
            ox += vx;
            oy += vy;
            oz += vz;
            lx = (lx - 33) & 255;
            ly = (ly + 1) & 255;
        }
    } else {
        out += 33 * 33 * 3;
    }

    /* ---- the mid-resolution grid, nodes 1089..1377 --------------------
     * The plotters address it at a fixed index (1089 = 33*33), so it has to be
     * built even when the high-resolution grid was skipped.  Its start position
     * and offset come from the second five-word group of the argument block,
     * and it walks a 17x17 grid with the same height lookup. */
    {
        long mx = vars[11] & 255;
        long my = vars[12] & 255;
        long ox = vars[13], oy = vars[14], oz = vars[15];
        long hx = vars[5], hy = vars[6], hz = vars[7];
        long vxp = vars[8], vyp = vars[9], vzp = vars[10];
        long row, col;

        for (row = 0; row < 17; row++) {
            for (col = 0; col < 17; col++) {
                long h = (unsigned char)height_map[my][mx];
                long *d = quick_height_table[h];

                *out++ = ox - (d[0] >> 6);
                *out++ = oy - (d[1] >> 6);
                *out++ = oz - (d[2] >> 6);
                if (nidx < 3200) sf_land_hgt[nidx++] = (unsigned char)h;

                /* Plot_Land.s:335-341 - the outer grids step at four times the
                 * high-resolution rate and sample the height map every fourth
                 * unit, which matches their four-times larger cells. */
                ox += hx << 2;
                oy += hy << 2;
                oz += hz << 2;
                mx = (mx + 4) & 255;
            }
            ox -= (hx << 2) << 4;
            oy -= (hy << 2) << 4;
            oz -= (hz << 2) << 4;
            ox += vxp << 2;
            oy += vyp << 2;
            oz += vzp << 2;
            mx = (mx - 68) & 255;
            my = (my + 4) & 255;
        }
    }

    /* ---- the first coarse level, nodes 1378 onward --------------------
     * The plotters address this level past the mid grid and it reaches further
     * still, but fast_rotation never filled it: the slots stayed zero, every
     * depth test failed, and distant ground could not be drawn however the
     * section walk was arranged.  Roughly half the resolution again, with the
     * step rate doubled from the mid grid and the height sampled every eighth
     * unit. */
    {
        long cx = vars[16] & 255;
        long cy = vars[17] & 255;
        long ox = vars[18], oy = vars[19], oz = vars[20];
        long hx = vars[5], hy = vars[6], hz = vars[7];
        long vxp = vars[8], vyp = vars[9], vzp = vars[10];
        long row, col;

        for (row = 0; row < 9; row++) {
            for (col = 0; col < 9; col++) {
                long h = (unsigned char)height_map[cy][cx];
                long *d = quick_height_table[h];

                *out++ = ox - (d[0] >> 6);
                *out++ = oy - (d[1] >> 6);
                *out++ = oz - (d[2] >> 6);
                if (nidx < 3200) sf_land_hgt[nidx++] = (unsigned char)h;

                ox += hx << 3;
                oy += hy << 3;
                oz += hz << 3;
                cx = (cx + 8) & 255;
            }
            ox -= (hx << 3) << 3;
            oy -= (hy << 3) << 3;
            oz -= (hz << 3) << 3;
            ox += vxp << 3;
            oy += vyp << 3;
            oz += vzp << 3;
            cx = (cx - 72) & 255;
            cy = (cy + 8) & 255;
        }
    }

    /* ---- the remaining coarse levels -----------------------------------
     * The assembly walks seven levels in all, each roughly half the resolution
     * of the last and reaching further out.  These two continue the ladder from
     * the 9x9 level at 1378: a 5x5 at 1459, then a 3x3 at 1484.  Each one takes
     * its own five-word parameter group, so the pattern is the same walk with a
     * larger step and a coarser height sample. */
    {
        static const long sizes[2] = { 5, 3 };
        static const long starts[2] = { 1459, 1484 };
        static const long shifts[2] = { 4, 5 };
        long lv;

        for (lv = 0; lv < 2; lv++) {
            long base = 21 + lv * 5;        /* level 2 of the coarse ladder */
            long n = sizes[lv];
            long sh = shifts[lv];
            long cx = vars[base] & 255;
            long cy = vars[base + 1] & 255;
            long ox = vars[base + 2], oy = vars[base + 3], oz = vars[base + 4];
            long hx = vars[5], hy = vars[6], hz = vars[7];
            long vxp = vars[8], vyp = vars[9], vzp = vars[10];
            long row, col;

            (void)starts[lv];

            for (row = 0; row < n; row++) {
                for (col = 0; col < n; col++) {
                    long h = (unsigned char)height_map[cy][cx];
                    long *d = quick_height_table[h];

                    *out++ = ox - (d[0] >> 6);
                    *out++ = oy - (d[1] >> 6);
                    *out++ = oz - (d[2] >> 6);

                    ox += hx << sh;
                    oy += hy << sh;
                    oz += hz << sh;
                    cx = (cx + (1 << sh)) & 255;
                }
                ox -= (hx << sh) * (n - 1);
                oy -= (hy << sh) * (n - 1);
                oz -= (hz << sh) * (n - 1);
                ox += vxp << sh;
                oy += vyp << sh;
                oz += vzp << sh;
                cx = (cx - ((n) << sh)) & 255;
                cy = (cy + (1 << sh)) & 255;
            }
        }
    }

    return 0;
}

void sf_rotate_node_by_ship(long v[3], ship_stack *ship)
{
    long a;

    if (!ship || !v)
        return;

    sf_rot_z(&v[0], &v[2], ship->z_rot >> 10);
    sf_rot_y(&v[1], &v[2], ship->y_rot >> 10);

    a = camera_x_rotation - (ship->x_rot >> 10);
    if (a < 0)
        a += 1024;
    sf_rot_x(&v[0], &v[1], a);

    sf_rot_y(&v[1], &v[2], camera_y_rotation);
    sf_rot_z(&v[0], &v[2], camera_z_rotation);
}

/* setup_ship_rotations: build the nine movement words that rotate_graphic
 * consumes, by rotating three basis vectors through the ship's orientation.
 * The scale is 512 here (1024/2), not the 4096 the planet path uses. */
extern long silly_x, silly_y;

void sf_setup_ship_rotations(ship_stack *ship, long move[9])
{
    long v[3];
    long scale;

    if (!ship || !move)
        return;

    /* The basis vectors set the model's scale.  The planet path uses 4096;
     * SF_SHIPSCALE allows the two to be compared without a rebuild. */
    {
        const char *sc = getenv("SF_SHIPSCALE");
        scale = sc ? atol(sc) : 512;
        if (scale <= 0) scale = 512;
    }
    v[0] = scale; v[1] = 0; v[2] = 0;
    sf_rotate_node_by_ship(v, ship);
    move[0] = v[0]; move[1] = v[1]; move[2] = v[2];

    v[0] = 0; v[1] = scale; v[2] = 0;
    sf_rotate_node_by_ship(v, ship);
    move[3] = v[0]; move[4] = v[1]; move[5] = v[2];

    v[0] = silly_y; v[1] = silly_x; v[2] = scale;
    sf_rotate_node_by_ship(v, ship);
    move[6] = v[0]; move[7] = v[1]; move[8] = v[2];
}

/* Self-test for sf_rotate_node_by_ship.  SF_SHIPTEST=1.
 *
 * Case 1: every rotation zero -> the vector must come back unchanged.
 * Case 2: ship y rotation = 256 units (90 degrees) -> (x,-z,y), because
 *         cos(256)=0 and sin(256)=4096. */
void sf_rotate_node_test(void)
{
    ship_stack ship;
    long v[3];

    memset(&ship, 0, sizeof ship);
    camera_x_rotation = 0;
    camera_y_rotation = 0;
    camera_z_rotation = 0;

    v[0] = 1000; v[1] = 2000; v[2] = 3000;
    sf_rotate_node_by_ship(v, &ship);
    printf("SHIPTEST identity = %ld,%ld,%ld (expect 1000,2000,3000) %s\n",
           v[0], v[1], v[2],
           (v[0] == 1000 && v[1] == 2000 && v[2] == 3000) ? "PASS" : "FAIL");

    memset(&ship, 0, sizeof ship);
    ship.y_rot = 256L << 10;          /* 90 degrees */
    v[0] = 1000; v[1] = 2000; v[2] = 3000;
    sf_rotate_node_by_ship(v, &ship);
    printf("SHIPTEST rotY90  = %ld,%ld,%ld (expect 1000,-3000,2000) %s\n",
           v[0], v[1], v[2],
           (v[0] == 1000 && v[1] == -3000 && v[2] == 2000) ? "PASS" : "FAIL");

    /* setup_ship_rotations with no rotation must yield the three basis
     * vectors scaled to 512. */
    {
        ship_stack flat;
        long mv[9];
        memset(&flat, 0, sizeof flat);
        sf_setup_ship_rotations(&flat, mv);
        printf("SHIPTEST basis   = %ld,%ld,%ld %ld,%ld,%ld %ld,%ld,%ld"
               " (expect 512,0,0 0,512,0 0,0,512) %s\n",
               mv[0], mv[1], mv[2], mv[3], mv[4], mv[5], mv[6], mv[7], mv[8],
               (mv[0] == 512 && mv[1] == 0 && mv[2] == 0 &&
                mv[3] == 0 && mv[4] == 512 && mv[5] == 0 &&
                mv[6] == 0 && mv[7] == 0 && mv[8] == 512) ? "PASS" : "FAIL");
    }
    fflush(NULL);
}

#define SF_POLY_CLIP_DIST 1280

/* Fill a convex quad given four screen-space corners.  This stands in for the
 * polygon part of the cel engine, which the 3DO did in hardware. */
/* Polygons are queued during draw_frame and painted afterwards, because the
 * frame is cleared between the two. */
#define SF_MAX_QUADS 8192
static long sf_quad_buf[SF_MAX_QUADS][8];
static unsigned short sf_quad_colour[SF_MAX_QUADS];
static long sf_quad_count;
static long sf_quad_verts[SF_MAX_QUADS];
static int  sf_in_flush;

static void sf_fill_poly(Bitmap *bm, long *xs, long *ys, long count,
                        unsigned short colour)
{
    if (!sf_in_flush) {
        long k;
        if (sf_quad_count < SF_MAX_QUADS) {
            for (k = 0; k < count; k++) {
                sf_quad_buf[sf_quad_count][k * 2 + 0] = xs[k];
                sf_quad_buf[sf_quad_count][k * 2 + 1] = ys[k];
            }
            sf_quad_colour[sf_quad_count] = colour;
            sf_quad_verts[sf_quad_count] = count;
            sf_quad_count++;
        }
        return;
    }


    long top = ys[0], bot = ys[0];
    long i, y;
    unsigned short *buf;

    if (!bm || !bm->bm_Buffer)
        return;
    buf = (unsigned short *)bm->bm_Buffer;

    for (i = 1; i < count; i++) {
        if (ys[i] < top) top = ys[i];
        if (ys[i] > bot) bot = ys[i];
    }
    if (top < 0) top = 0;
    if (bot > bm->bm_Height - 1) bot = bm->bm_Height - 1;

    for (y = top; y <= bot; y++) {
        long left = -1, right = -1;
        for (i = 0; i < count; i++) {
            long j = (i + 1) % count;
            long y1 = ys[i], y2 = ys[j];
            long x1 = xs[i], x2 = xs[j];
            long x;

            if ((y1 <= y && y2 > y) || (y2 <= y && y1 > y)) {
                x = x1 + (long)(((long long)(y - y1) * (x2 - x1)) / (y2 - y1));
                if (left < 0 || x < left) left = x;
                if (right < 0 || x > right) right = x;
            }
        }
        if (left < 0)
            continue;
        if (left < 0) left = 0;
        if (right > bm->bm_Width - 1) right = bm->bm_Width - 1;
        for (i = left; i <= right; i++)
            buf[y * bm->bm_Width + i] = colour;
    }
}

/* plot_graphic_links: draw the visible quad faces of a graphic.
 *
 * Link record layout (20 bytes each): four 32-bit node indices, then a flag
 * byte at offset 16.  A face is skipped when any of its nodes is closer than
 * POLY_CLIP_DIST, and when it faces away from the camera.
 *
 * Simplification: the assembly has an elaborate clipping path for faces that
 * cross the near plane; this version culls them instead.  That loses geometry
 * very close to the camera but cannot corrupt anything. */
/* Paint the queued quads.  Called from the present path, after the frame has
 * been cleared - the moment the 3DO's cel engine would have drawn them. */
void sf_flush_quads(void)
{
    long n, total = sf_quad_count;
    if (getenv("SF_TRACE")) {
        static int shq;
        if (shq < 4) { shq++; printf("FLUSH quads=%ld\n", total); fflush(NULL); }
    }

    if (getenv("SF_TRACE")) {
        static int shownc;
        if (shownc < 4 && total > 0) {
            long k, terr = 0;
            shownc++;
            for (k = 0; k < total; k++)
                if (sf_quad_colour[k] == 0x8410 || sf_quad_colour[k] == 0x528A)
                    terr++;
            printf("FLUSHQ total=%ld terrain_coloured=%ld\n", total, terr);
            fflush(NULL);
        }
    }

    sf_in_flush = 1;
    for (n = 0; n < total; n++) {
        Bitmap *bm = sf_current_bitmap();
        long xs[5], ys[5];
        long k, cnt = sf_quad_verts[n];

        if (!bm)
            break;
        for (k = 0; k < cnt && k < 5; k++) {
            xs[k] = sf_quad_buf[n][k * 2 + 0];
            ys[k] = sf_quad_buf[n][k * 2 + 1];
        }
        sf_fill_poly(bm, xs, ys, cnt, sf_quad_colour[n]);
    }
    /* Did any of it actually survive in the buffer?  Counting the pixels of
     * the colour we painted answers that without guessing. */
    if (getenv("SF_TRACE") && total > 0) {
        Bitmap *b1 = sf_current_bitmap();
        if (b1 && b1->bm_Buffer) {
            unsigned short *px = (unsigned short *)b1->bm_Buffer;
            long cnt = (long)b1->bm_Width * b1->bm_Height;
            long k, hits = 0;
            for (k = 0; k < cnt; k++)
                if (px[k] == 0x7BEF)
                    hits++;
            printf("AFTERFLUSH quads=%ld grey_pixels=%ld\n", total, hits);
            fflush(NULL);
        }
    }
    sf_in_flush = 0;
    sf_last_flush = total;
    sf_quad_count = 0;
}

void plot_graphic_links(unsigned char *links)
{
    long count, n;
    /* The face loop needs its own counter: the clipping code below
     * reuses n for the vertex count, and sharing one variable silently
     * ended the loop after the first face. */
    long fi;
    unsigned char *p;
    long *rot = graphic_rotated_coords_1;
    long *scr = graphic_screen_coords_1;
    /* Normally the live screen bitmap; a test can point it elsewhere. */
    Bitmap *bm = sf_plot_target ? sf_plot_target : sf_current_bitmap();

    if (!links || !rot || !scr || !bm)
        return;

    count = *(long *)links;
    sf_iter = 0;
    sf_filled = 0;
    sf_bx0 = 99999; sf_bx1 = -99999; sf_by0 = 99999; sf_by1 = -99999;
    {
        /* Which nodes do the faces actually reference? */
        static int shownidx;
        if (getenv("SF_TRACE") && shownidx < 1) {
            long r2;
            unsigned char *q2 = links + 4;
            int used[64];
            long j;
            shownidx++;
            for (j = 0; j < 64; j++) used[j] = 0;
            for (j = 0; j < count; j++, q2 += 20) {
                long a0 = *(long *)(q2 + 0), a1 = *(long *)(q2 + 4);
                long a2 = *(long *)(q2 + 8), a3 = *(long *)(q2 + 12);
                if (a0 >= 0 && a0 < 64) used[a0] = 1;
                if (a1 >= 0 && a1 < 64) used[a1] = 1;
                if (a2 >= 0 && a2 < 64) used[a2] = 1;
                if (a3 >= 0 && a3 < 64) used[a3] = 1;
            }
            printf("IDXUSED");
            for (j = 0; j < 40; j++) if (used[j]) printf(" %ld", j);
            printf("\n");
            (void)r2;
            fflush(NULL);
        }
    }
    sf_rej_behind = sf_rej_clip = sf_rej_back = sf_rej_flag = 0;
    p = links + 4;

    if (getenv("SF_ONESHIP")) {
        static int shown;
        if (shown < 3) {
            shown++;
            printf("LINKS count=%ld first4=%ld,%ld,%ld,%ld flag=%d"
                   " rot0=%ld,%ld,%ld\n",
                   (long)count,
                   (long)*(long *)(p + 0), (long)*(long *)(p + 4),
                   (long)*(long *)(p + 8), (long)*(long *)(p + 12),
                   (int)p[16],
                   (long)rot[0], (long)rot[1], (long)rot[2]);
            fflush(NULL);
        }
    }

    for (fi = 0; fi < count; fi++, p += 20) {
        long i0 = *(long *)(p + 0);
        long i1 = *(long *)(p + 4);
        long i2 = *(long *)(p + 8);
        long i3 = *(long *)(p + 12);
        unsigned char flag = p[16];
        sf_iter++;
        long xs[4], ys[4];
        long ax, ay, bx, by;

        if (flag >= 248) {             /* special-cased in the original */
            sf_rej_flag++;
            continue;
        }

        if (getenv("SF_TRACE")) {
            static int shown;
            if (shown < 4) {
                shown++;
                printf("LINKFACE n=%ld idx=%ld,%ld,%ld,%ld depths=%ld,%ld,%ld,%ld\n",
                       (long)n, (long)i0, (long)i1, (long)i2, (long)i3,
                       (long)rot[i0 * 4 + 1], (long)rot[i1 * 4 + 1],
                       (long)rot[i2 * 4 + 1], (long)rot[i3 * 4 + 1]);
                printf("LINKFACE scr = %ld,%ld %ld,%ld %ld,%ld %ld,%ld\n",
                       (long)scr[i0 * 2], (long)scr[i0 * 2 + 1],
                       (long)scr[i1 * 2], (long)scr[i1 * 2 + 1],
                       (long)scr[i2 * 2], (long)scr[i2 * 2 + 1],
                       (long)scr[i3 * 2], (long)scr[i3 * 2 + 1]);
                fflush(NULL);
            }
        }

        /* Project first, then clip in 2D.  Clipping in 3D at the near plane
         * and projecting the result sends the new vertex to infinity, because
         * the perspective factor at the plane is enormous. */
        {
            long inx[4], iny[4], inz[4];
            long xs2[10], ys2[10], tx[10], ty[10];
            long n, i, halfw, halfh;
            int all_behind = 1;

            if (getenv("SF_AXISX")) {
                /* Treat the model's x as depth, y as vertical, z as horizontal. */
                inx[0] = rot[i0 * 4 + 2]; iny[0] = rot[i0 * 4 + 0]; inz[0] = rot[i0 * 4 + 1];
                inx[1] = rot[i1 * 4 + 2]; iny[1] = rot[i1 * 4 + 0]; inz[1] = rot[i1 * 4 + 1];
                inx[2] = rot[i2 * 4 + 2]; iny[2] = rot[i2 * 4 + 0]; inz[2] = rot[i2 * 4 + 1];
                inx[3] = rot[i3 * 4 + 2]; iny[3] = rot[i3 * 4 + 0]; inz[3] = rot[i3 * 4 + 1];
            } else if (getenv("SF_AXISZ")) {
                /* Treat the model's z as depth and y as vertical. */
                inx[0] = rot[i0 * 4 + 0]; iny[0] = rot[i0 * 4 + 2]; inz[0] = rot[i0 * 4 + 1];
                inx[1] = rot[i1 * 4 + 0]; iny[1] = rot[i1 * 4 + 2]; inz[1] = rot[i1 * 4 + 1];
                inx[2] = rot[i2 * 4 + 0]; iny[2] = rot[i2 * 4 + 2]; inz[2] = rot[i2 * 4 + 1];
                inx[3] = rot[i3 * 4 + 0]; iny[3] = rot[i3 * 4 + 2]; inz[3] = rot[i3 * 4 + 1];
            } else {
                inx[0] = rot[i0 * 4 + 0]; iny[0] = rot[i0 * 4 + 1]; inz[0] = rot[i0 * 4 + 2];
                inx[1] = rot[i1 * 4 + 0]; iny[1] = rot[i1 * 4 + 1]; inz[1] = rot[i1 * 4 + 2];
                inx[2] = rot[i2 * 4 + 0]; iny[2] = rot[i2 * 4 + 1]; inz[2] = rot[i2 * 4 + 2];
                inx[3] = rot[i3 * 4 + 0]; iny[3] = rot[i3 * 4 + 1]; inz[3] = rot[i3 * 4 + 2];
            }

            for (i = 0; i < 4; i++)
                if (iny[i] >= SF_POLY_CLIP_DIST)
                    all_behind = 0;
            if (all_behind) {
                sf_rej_behind++;
                continue;
            }

            for (i = 0; i < 4; i++) {
                long y = iny[i], persp;
                if (y < SF_POLY_CLIP_DIST)
                    y = SF_POLY_CLIP_DIST;      /* clamp, never divide by ~0 */
                persp = perspective_table[(y & ~63L) >> 4];
                if (i == 0) { sf_dbg_persp = persp; sf_dbg_depth = y; }
                xs2[i] = (long)(((long long)inx[i] * persp) >> 16);
                ys2[i] = (long)(((long long)inz[i] * persp) >> 16);
            }
            n = 4;

            halfw = (long)bm->bm_Width / 2;
            halfh = (long)bm->bm_Height / 2;

            if (getenv("SF_TRACE")) {
                static int shown3;
                if (shown3 < 2) {
                    shown3++;
                    printf("PRECLIP %ld,%ld %ld,%ld %ld,%ld %ld,%ld half=%ld,%ld\n",
                           (long)xs2[0], (long)ys2[0],
                           (long)xs2[1], (long)ys2[1],
                           (long)xs2[2], (long)ys2[2],
                           (long)xs2[3], (long)ys2[3],
                           (long)halfw, (long)halfh);
                    {
                        int q;
                        for (q = 0; q < 4; q++) {
                            long yy = iny[q], pp;
                            if (yy < SF_POLY_CLIP_DIST) yy = SF_POLY_CLIP_DIST;
                            pp = perspective_table[(yy & ~63L) >> 4];
                            printf("  v%d 3d=%ld,%ld,%ld depth=%ld persp=%ld -> %ld,%ld\n",
                                   q, (long)inx[q], (long)iny[q], (long)inz[q],
                                   yy, pp,
                                   (long)(((long long)inx[q] * pp) >> 16),
                                   (long)(((long long)inz[q] * pp) >> 16));
                        }
                    }
                    fflush(NULL);
                }
            }
            n = sf_clip_one(xs2, ys2, n, tx, ty, 0, -halfw, 1);
            if (n < 3) { sf_rej_clip++; continue; }
            n = sf_clip_one(tx, ty, n, xs2, ys2, 0, halfw, 0);
            if (n < 3) { sf_rej_clip++; continue; }
            n = sf_clip_one(xs2, ys2, n, tx, ty, 1, -halfh, 1);
            if (n < 3) { sf_rej_clip++; continue; }
            n = sf_clip_one(tx, ty, n, xs2, ys2, 1, halfh, 0);
            if (n < 3) { sf_rej_clip++; continue; }

            /* Back-face rejection on the clipped outline. */
            ax = xs2[1] - xs2[0];
            ay = ys2[1] - ys2[0];
            bx = xs2[2] - xs2[1];
            by = ys2[2] - ys2[1];
            if (!getenv("SF_NOBACK") && ax * by - ay * bx >= 0) {
                sf_rej_back++;
                continue;
            }

            for (i = 0; i < n; i++) {
                xs2[i] += halfw;
                ys2[i] += halfh;
            }

            {
                long q;
                for (q = 0; q < n; q++) {
                    if (xs2[q] < sf_bx0) sf_bx0 = xs2[q];
                    if (xs2[q] > sf_bx1) sf_bx1 = xs2[q];
                    if (ys2[q] < sf_by0) sf_by0 = ys2[q];
                    if (ys2[q] > sf_by1) sf_by1 = ys2[q];
                }
            }
            /* Per-face shading.
             *
             * The 3DO shades each face by its angle to the light, which is what
             * makes a hull read as a solid object instead of one flat
             * silhouette.  Approximated here from the face normal in the
             * rotated model space: the L1 norm avoids a square root, and the
             * result is mapped onto a short grey ramp. */
            {
                long ux = inx[1] - inx[0], uy = iny[1] - iny[0], uz = inz[1] - inz[0];
                long vx = inx[2] - inx[0], vy = iny[2] - iny[0], vz = inz[2] - inz[0];
                long nx = uy * vz - uz * vy;
                long ny = uz * vx - ux * vz;
                long nz = ux * vy - uy * vx;
                long norm = (nx < 0 ? -nx : nx) + (ny < 0 ? -ny : ny) + (nz < 0 ? -nz : nz);
                long shade, level;
                unsigned short colour;

                /* Light from above, slightly to the left and in front. */
                shade = (nx * -3 + ny * -2 + nz * 5) / 10;
                if (norm > 0) {
                    long d = (shade * 100) / norm;      /* -100..100 */
                    if (d < 0) d = -d;                  /* two-sided surfaces */
                    level = 8 + (d * 22) / 100;         /* 8..30 of 31 */
                } else {
                    level = 20;
                }
                if (level < 6) level = 6;
                if (level > 31) level = 31;
                /* RGB565: red and blue are 5 bits, green is 6. Building the value
                 * from one 5-bit level leaves green at half brightness, which
                 * turns grey into mauve. */
                colour = (unsigned short)((level << 11) | ((level << 1) << 5) | level);
                sf_fill_poly(bm, xs2, ys2, n, colour);
            }
            sf_quads_drawn++;
            sf_filled++;
        }

    if (getenv("SF_TRACE")) {
        static int shown2;
        if (shown2 < 3) {
            shown2++;
            printf("LINKSTATS total=%ld fi=%ld iter=%ld filled=%ld behind=%ld clip=%ld back=%ld flag=%ld\n",
                   (long)count, fi, sf_iter, sf_filled, sf_rej_behind, sf_rej_clip,
                   sf_rej_back, sf_rej_flag);
            fflush(NULL);
        }
    }
    }
}

/* Self-test: fabricate one visible quad and check that pixels appear.
 * SF_LINKTEST=1 */
void sf_plot_links_test(void)
{
    static long rot[16 * 4];
    static long scr[16 * 2];
    static unsigned char links[24];
    static Bitmap bm;
    static unsigned short pixels[64 * 64];
    long i, drawn = 0;

    for (i = 0; i < 16 * 4; i++) rot[i] = 0;
    for (i = 0; i < 16 * 2; i++) scr[i] = 0;
    for (i = 0; i < 64 * 64; i++) pixels[i] = 0;

    /* Four nodes, all comfortably in front of the camera. */
    for (i = 0; i < 4; i++)
        rot[i * 4 + 1] = 5000;

    /* A 20x20 square wound so the cross product is negative. */
    scr[0] = -10; scr[1] = -10;
    scr[2] = -10; scr[3] =  10;
    scr[4] =  10; scr[5] =  10;
    scr[6] =  10; scr[7] = -10;

    memset(links, 0, sizeof links);
    *(long *)links = 1;           /* one link */
    *(long *)(links + 4) = 0;     /* node 0 */
    *(long *)(links + 8) = 1;
    *(long *)(links + 12) = 2;
    *(long *)(links + 16) = 3;

    memset(&bm, 0, sizeof bm);
    bm.bm_Width = 64;
    bm.bm_Height = 64;
    bm.bm_Buffer = (ubyte *)pixels;

    {
        long *saved_rot = graphic_rotated_coords_1;
        long *saved_scr = graphic_screen_coords_1;
        graphic_rotated_coords_1 = rot;
        graphic_screen_coords_1 = scr;
        sf_plot_target = &bm;
        plot_graphic_links(links);
        sf_plot_target = NULL;
        graphic_rotated_coords_1 = saved_rot;
        graphic_screen_coords_1 = saved_scr;
    }

    for (i = 0; i < 64 * 64; i++)
        if (pixels[i] != 0)
            drawn++;

    /* The square spans -10..10 inclusive horizontally, so 21 columns, and the
     * scanline rule excludes the bottom edge, so 20 rows: 420 pixels.  Both
     * numbers follow from the fill convention, not from a guess. */
    printf("LINKTEST drawn pixels = %ld (expect 420 = 21x20) %s\n",
           drawn, (drawn == 420) ? "PASS" : "FAIL");
    fflush(NULL);
}

void rotate_graphic(long *move, long *centre)
{
    unsigned char *g = (unsigned char *)graphic_start_adr;
    unsigned char *node;
    long *out = graphic_rotated_coords_1;
    long node_counter, radar, radar_nodes, total, i, nibble_off;
    long x, y, z;

    if (!g || !move || !centre || !out)
        return;

    /* This data had every 32-bit word byte-swapped on load, so a byte at
     * offset i in the original now lives at i^3.  Reading the counts without
     * that correction is what made the node count come out as zero. */
    node_counter = g[33 ^ 3];
    radar = g[34 ^ 3];
    /* The assembly rewrites the loop counter: when a radar count is present
     * the loop runs `radar` times, otherwise `node_counter` times. */
    if (radar == 0)
        radar = node_counter;
    radar_nodes = node_counter - radar;
    total = radar_nodes + radar;   /* == the original node count */

    node = g + 40;
    (void)node;
    x = centre[0];
    y = centre[1];
    z = centre[2];

    nibble_off = 40;                 /* movement bytes begin at graphic+40 */
    sf_dbg_centre[0] = centre[0];
    sf_dbg_centre[1] = centre[1];
    sf_dbg_centre[2] = centre[2];

    for (i = 0; i <= radar; i++) {
        int plane;
        for (plane = 0; plane < 3; plane++) {
            unsigned char b = g[(nibble_off++) ^ 3];
            long shift, mx, my, mz;
            int sub, right;

            if (b == 0)
                continue;

            shift = b & 0x1F;
            sub = (b & 0x80) != 0;
            right = (b & 0x40) != 0;
            mx = move[plane * 3 + 0];
            my = move[plane * 3 + 1];
            mz = move[plane * 3 + 2];

            if (right) {
                mx >>= shift;
                my >>= shift;
                mz >>= shift;
            } else {
                mx <<= shift;
                my <<= shift;
                mz <<= shift;
            }

            if (sub) {
                x -= mx;
                y -= my;
                z -= mz;
            } else {
                x += mx;
                y += my;
                z += mz;
            }
        }
        out[i * 4 + 0] = x;
        out[i * 4 + 1] = y;
        out[i * 4 + 2] = z;
    }

    if (getenv("SF_TRACE")) {
        static int shown4;
        if (shown4 < 2) {
            long k;
            shown4++;
            printf("NODES centre=%ld,%ld,%ld loop=%ld\n",
                   (long)centre[0], (long)centre[1], (long)centre[2],
                   (long)(radar + 1));
            for (k = 0; k < 8 && k <= radar; k++)
                printf("NODES[%ld] = %ld,%ld,%ld\n", k,
                       (long)out[k * 4 + 0], (long)out[k * 4 + 1],
                       (long)out[k * 4 + 2]);
            {
                /* Full extent over every node, relative to the centre. */
                long mnx = 0, mxx = 0, mny = 0, mxy = 0, mnz = 0, mxz = 0;
                for (k = 0; k <= radar; k++) {
                    long dx = out[k * 4 + 0] - centre[0];
                    long dy = out[k * 4 + 1] - centre[1];
                    long dz = out[k * 4 + 2] - centre[2];
                    if (dx < mnx) mnx = dx;
                    if (dx > mxx) mxx = dx;
                    if (dy < mny) mny = dy;
                    if (dy > mxy) mxy = dy;
                    if (dz < mnz) mnz = dz;
                    if (dz > mxz) mxz = dz;
                }
                printf("EXTENT nodes=%ld  x[%ld..%ld] y[%ld..%ld] z[%ld..%ld]\n",
                       (long)(radar + 1), mnx, mxx, mny, mxy, mnz, mxz);
                /* Where the width actually lives: list each node's offset. */
                for (k = 0; k <= radar; k++)
                    printf("  n%ld x=%ld y=%ld z=%ld\n", k,
                           (long)(out[k * 4 + 0] - centre[0]),
                           (long)(out[k * 4 + 1] - centre[1]),
                           (long)(out[k * 4 + 2] - centre[2]));
            }
            fflush(NULL);
        }
    }

    if (radar_nodes <= 0 && perspective_table && graphic_screen_coords_1)
        do_perspective(out, perspective_table, graphic_screen_coords_1, total);
}

/* Self-test: fabricate a graphic with known movement so the arithmetic can be
 * checked exactly.  Run with SF_ROTTEST=1. */
void sf_rotate_graphic_test(void)
{
    static unsigned char fake[64];
    static long outbuf[16 * 4];
    static long move[9] = { 1, 2, 3,   /* x plane */
                            4, 5, 6,   /* y plane */
                            7, 8, 9 }; /* z plane */
    static long centre[3] = { 100, 200, 300 };
    char *saved_g;
    long *saved_out;
    int i;

    for (i = 0; i < 64; i++)
        fake[i] = 0;
    for (i = 0; i < 16 * 4; i++)
        outbuf[i] = 0x5A5A5A5A;
    /* node counter 3, radar 1: the assembly rewrites the loop counter to the
     * radar value, so exactly TWO nodes must be written.  With the old
     * (wrong) bound of node_counter, four would be written. */
    fake[33] = 3;
    fake[34] = 1;
    fake[40] = 0x00;       /* x: add, shift left 0  -> +1,+2,+3 */
    fake[41] = 0x00;       /* y: add, shift left 0  -> +4,+5,+6 */
    fake[42] = 0x80;       /* z: subtract, shift 0  -> -7,-8,-9 */
    fake[43] = 0xC1;       /* next node: subtract, asr 1 */
    fake[44] = 0x00;
    fake[45] = 0x00;

    saved_g = graphic_start_adr;
    saved_out = graphic_rotated_coords_1;
    graphic_start_adr = (char *)fake;
    graphic_rotated_coords_1 = outbuf;

    rotate_graphic(move, centre);

    /* Hand-worked expectation for node 0: a zero byte means "no movement",
     * so only the z byte (0x80 = subtract, shift 0) applies, using the z
     * plane triple (7,8,9):
     *   100-7=93   200-8=192   300-9=291
     * That is the check that matters: it exercises the plane selection, the
     * sign bit and the shift. */
    printf("ROTTEST node0 = %ld,%ld,%ld (expect 93,192,291) %s\n",
           outbuf[0], outbuf[1], outbuf[2],
           (outbuf[0] == 93 && outbuf[1] == 192 && outbuf[2] == 291)
               ? "PASS" : "FAIL");
    /* Node 1 starts from node 0's position and its first byte is the
     * X-PLANE byte, so it uses the x triple (1,2,3) arithmetic-shifted right
     * by 1 = (0,1,1), subtracted:
     *   93-0=93   192-1=191   291-1=290
     * Two independent planes and both signs are covered by this pair. */
    printf("ROTTEST node1 = %ld,%ld,%ld (expect 93,191,290) %s\n",
           outbuf[4], outbuf[5], outbuf[6],
           (outbuf[4] == 93 && outbuf[5] == 191 && outbuf[6] == 290)
               ? "PASS" : "FAIL");
    /* Node 2 must contain the marker still, i.e. it was never written. */
    printf("ROTTEST node2 untouched = %s\n",
           (outbuf[8] == 0x5A5A5A5A) ? "PASS" : "FAIL");
    fflush(NULL);

    graphic_start_adr = saved_g;
    graphic_rotated_coords_1 = saved_out;
}

void plot_space_stars(void)
{
    if (getenv("SF_LINKTEST")) {
        static int done;
        if (!done) {
            done = 1;
            sf_plot_links_test();
            sf_render_frames = 10;
        }
        return;
    }
    if (getenv("SF_SHIPTEST")) {
        static int done;
        if (!done) {
            done = 1;
            sf_rotate_node_test();
            sf_render_frames = 10;
        }
        return;
    }
    if (getenv("SF_ROTTEST")) {
        static int done;
        if (!done) {
            done = 1;
            sf_rotate_graphic_test();
            sf_render_frames = 10;
        }
        return;
    }
    if (getenv("SF_SPRITE")) {
        static int done;
        if (!done) {
            done = 1;
            sf_draw_one_sprite((long)atoi_sf(getenv("SF_SPRITE")));
            sf_render_frames = 10;
        }
        return;
    }
    if (getenv("SF_SHEET")) {
        static int done;
        if (!done) { done = 1; sf_draw_sprite_sheet(); sf_render_frames = 10; }
        return;
    }
    long w = 0, h = 0;
    unsigned short *px = sf_screen_pixels(&w, &h);
    long *star = star_data;
    int i;
    int plotted = 0;

    if (!px || !star || !perspective_table)
        return;

    if (getenv("SF_TRACE")) {
        printf("STARS: px=%p star=%p star0=%ld,%ld,%ld persp=%p\n",
               (void *)px, (void *)star, (long)star[0], (long)star[1],
               (long)star[2], (void *)perspective_table);
        fflush(NULL);
    }

    for (i = 0; i < SF_STAR_COUNT; i++, star += 4) {        long x = star[0];
        long y = star[1];
        long z = star[2];
        long ref = star[3];
        long r[3];
        long persp, sx, sy;

        x += camera_x_velocity >> 14;
        y += camera_y_velocity >> 14;
        z -= camera_z_velocity >> 14;

        /* wrap to 16 bits, then bias to signed range (as the assembly does) */
        x = (long)((unsigned long)x & 0xFFFF);
        y = (long)((unsigned long)y & 0xFFFF);
        z = (long)((unsigned long)z & 0xFFFF);
        star[0] = x;
        star[1] = y;
        star[2] = z;

        r[0] = x - (1 << 15);
        r[1] = y - (1 << 15);
        r[2] = z - (1 << 15);

        sf_rot_camera(r[0], r[1], r[2], r);

        if (r[1] < 1024)                 /* behind the camera */
            continue;

        persp = perspective_table[(r[1] & ~63L) >> 4];
        sx = (long)(((long long)r[0] * persp) >> 16);
        sy = (long)(((long long)r[2] * persp) >> 16);

        if (sx > 180 || sx < -180 || sy > 140 || sy < -140)
            continue;

        /* 0,0 is screen centre */
        sx += w / 2;
        sy += h / 2;
        if (sx < 1 || sy < 1 || sx >= w - 1 || sy >= h - 1)
            continue;

        if (getenv("SF_TRACE") && plotted == 0) {
            printf("STARS: in=%ld,%ld,%ld rot=%ld,%ld,%ld r=%ld,%ld,%ld persp=%ld\n",
                   (long)x, (long)y, (long)z,
                   (long)camera_rotations[0], (long)camera_rotations[1],
                   (long)camera_rotations[2],
                   (long)r[0], (long)r[1], (long)r[2], (long)persp);
            fflush(NULL);
        }

        {
            (void)ref;
            sf_add_dot_cel(sx, sy);
            plotted++;
        }
    }
    if (getenv("SF_TRACE")) {
        static int once;
        printf("STARS: plotted=%d\n", plotted);
        fflush(NULL);
        if (!once && plotted > 0) {
            once = 1;
            sf_dump_now("staronly.bmp");
        }
    }
    if (plotted > 0)
        sf_render_frames++;

    /* Self-test: blit a synthetic 16x16 cel so the blitter is exercised
     * independently of the not-yet-ported cel creation path. */

}
