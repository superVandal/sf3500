/* ===================================================================
 * shim_manual.c - STANDING IN FOR THE 3DO OPERATING SYSTEM
 *
 * IN PLAIN ENGLISH
 * The game was written for a console with its own operating system (called
 * "Portfolio"). The handheld runs Linux. This file provides Linux versions of
 * the operating-system calls the game makes, under exactly the same names and
 * with the same arguments, so the game's own code compiles unchanged.
 *
 * It covers: opening and reading files, allocating memory, the "item" handles
 * the console used to name resources, drawing text, clearing and presenting
 * the screen, and a frame-rate limiter.
 *
 * Anything the game asks for that is NOT implemented here falls back to a
 * do-nothing placeholder generated in autostubs.c.
 * =================================================================== */

/* shim_manual.c - hand-written parts of the POSIX shim.
 *
 * Everything here carries the real 3DO signature (checked by the compiler
 * against the SDK headers).  Names listed in manual.txt are excluded from the
 * generated shim.c so there is exactly one definition of each.
 */
#include <Portfolio.h>
#include <blockfile.h>
#include <displayutils.h>
#include <fontlib.h>
#include <textlib.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "asset_index.h"

/* No SDK header declares getenv(), so C89 implies `int getenv()` - which
 * truncates the 64-bit pointer on a host and crashes on first dereference. */
extern char *getenv(const char *name);

static ScreenContext *sf_screen_ctx;   /* set by CreateBasicDisplay */
extern int sf_render_frames;

/* Used by the renderer: the bitmap the game is currently drawing into. */
unsigned short *sf_screen_pixels(long *w, long *h)
{
    Bitmap *bm;
    if (!sf_screen_ctx)
        return NULL;
    if (getenv("SF_TRACE")) {
        printf("PIX: cur=%ld num=%u bm0=%p bm1=%p\n",
               (long)sf_screen_ctx->sc_CurrentScreen,
               (unsigned)sf_screen_ctx->sc_NumScreens,
               (void *)sf_screen_ctx->sc_Bitmaps[0],
               (void *)sf_screen_ctx->sc_Bitmaps[1]);
        fflush(NULL);
    }
    bm = sf_screen_ctx->sc_Bitmaps[sf_screen_ctx->sc_CurrentScreen];
    if (!bm || !bm->bm_Buffer)
        return NULL;
    if (w)
        *w = bm->bm_Width;
    if (h)
        *h = bm->bm_Height;
    return (unsigned short *)bm->bm_Buffer;
}

/* ------------------------------------------------------------------ */
/* memory                                                             */
/* ------------------------------------------------------------------ */

void *Malloc(u32 size, u32 memtype)
{
    (void)memtype;
    return calloc(1, size ? size : 1);
}

void *Free(void *ptr)
{
    free(ptr);
    return NULL;
}

/* AllocMem()/FreeMem() are macros in the SDK headers that expand to the
 * MemLists entry points below (with CURRENTTASK->t_FreeMemoryLists).  The
 * list argument is ignored here - a host has one flat heap. */
void *AllocMemFromMemLists(List *l, s32 size, u32 typebits)
{
    void *p;
    (void)l;
    (void)typebits;
    p = calloc(1, size > 0 ? (size_t)size : 1);
    if (getenv("SF_TRACE_ALLOC"))
        printf("TRACE alloc %d -> %p\n", (int)size, p);
    return p;
}

void FreeMemToMemLists(List *l, void *p, s32 size)
{
    (void)l;
    (void)size;
    if (getenv("SF_TRACE")) {
        printf("TRACE free %p\n", p);
        fflush(NULL);
    }
    free(p);
}

/* ------------------------------------------------------------------ */
/* kernel items                                                       */
/*                                                                    */
/* The 3DO kernel hands out opaque 32-bit Item handles instead of      */
/* pointers.  A flat table reproduces that indirection; handle 0 is    */
/* always invalid, as on the real kernel.                              */
/* ------------------------------------------------------------------ */

#define SF_MAX_ITEMS 8192
#define SF_NAME_MAX  40

typedef struct {
    int  used;
    s32  ctype;
    s32  size;
    void *addr;
    char name[SF_NAME_MAX];
} SFItem;

static SFItem sf_items[SF_MAX_ITEMS];

static void sf_set_name(SFItem *it, TagArg *tags)
{
    if (!tags)
        return;
    for (; tags->ta_Tag != TAG_END; tags++) {
        if (tags->ta_Tag == TAG_ITEM_NAME) {
            strncpy(it->name, (const char *)tags->ta_Arg, SF_NAME_MAX - 1);
            it->name[SF_NAME_MAX - 1] = 0;
        }
    }
}

Item CreateSizedItem(s32 ctype, TagArg *tags, s32 size)
{
    int i;
    for (i = 1; i < SF_MAX_ITEMS; i++) {
        if (!sf_items[i].used) {
            SFItem *it = &sf_items[i];
            it->used  = 1;
            it->ctype = ctype;
            it->size  = size;
            it->addr  = calloc(1, size > 0 ? (size_t)size : 1);
            it->name[0] = 0;
            sf_set_name(it, tags);
            if (!it->addr) {
                it->used = 0;
                return 0;
            }
            return (Item)i;
        }
    }
    return 0;
}

Err DeleteItem(Item i)
{
    if (i <= 0 || i >= SF_MAX_ITEMS || !sf_items[i].used)
        return -1;
    if (i < 12 && getenv("SF_TRACE")) {
        printf("DELITEM handle=%d ctype=%ld size=%ld\n", (int)i,
               (long)sf_items[i].ctype, (long)sf_items[i].size);
        fflush(NULL);
    }
    free(sf_items[i].addr);
    memset(&sf_items[i], 0, sizeof(SFItem));
    return 0;
}

void *LookupItem(Item i)
{
    if (i <= 0 || i >= SF_MAX_ITEMS || !sf_items[i].used)
        return NULL;
    return sf_items[i].addr;
}

Item FindNamedItem(s32 ctype, const char *name)
{
    int i;
    if (!name)
        return 0;
    for (i = 1; i < SF_MAX_ITEMS; i++) {
        if (sf_items[i].used && sf_items[i].ctype == ctype &&
            strcmp(sf_items[i].name, name) == 0)
            return (Item)i;
    }
    return 0;
}

Item FindItem(s32 ctype, TagArg *tp)
{
    int i;
    (void)tp;
    for (i = 1; i < SF_MAX_ITEMS; i++)
        if (sf_items[i].used && sf_items[i].ctype == ctype)
            return (Item)i;
    return 0;
}

/* ------------------------------------------------------------------ */
/* block file I/O                                                     */
/*                                                                    */
/* The game's asset loader (load_fileat in SF_Access.c) drives the     */
/* asynchronous block API in the classic way: OpenBlockFile, size the  */
/* file from fStatus, AsynchReadBlockFile, WaitReadDoneBlockFile.      */
/* We satisfy it synchronously - the async split is an artefact of CD  */
/* hardware, and fread into the caller's buffer is observably           */
/* identical.                                                          */
/* ------------------------------------------------------------------ */

#ifndef SEEK_SET
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#endif

#define SF_MAX_FILES 256
static FILE *sf_files[SF_MAX_FILES];

/* 3DO disc paths look like "$boot/SF_Resources/Cels/foo". On a host there is
 * no $boot volume, so map the prefix to a directory (SF_DATA_ROOT or ./sf). */
static const char *sf_map_path(const char *name, char *out, int outsz)
{
    const char *root = getenv("SF_DATA_ROOT");
    if (!root)
        root = "sf/";
    if (strncmp(name, "$boot/", 6) == 0)
        sprintf(out, "%s%s", root, name + 6);
    else
        sprintf(out, "%s", name);
    out[outsz - 1] = 0;
    return out;
}

/* The released asset tree is not laid out the way the disc was: files the
 * game expects at SF_Resources/<name> live under SF_Resources/Data/<name>.
 * Rather than patch the game, resolve a miss by searching the tree for the
 * basename and cache the hit. */
#define SF_PCACHE 512

static struct {
    char key[64];
    char path[512];
} sf_pcache[SF_PCACHE];
static int sf_pcache_n;

static int sf_exists(const char *p)
{
    FILE *f = fopen(p, "rb");
    if (!f)
        return 0;
    fclose(f);
    return 1;
}

static const char *sf_base_name(const char *p)
{
    const char *s = strrchr(p, '/');
    const char *b = strrchr(p, '\\');
    if (b && (!s || b > s))
        s = b;
    return s ? s + 1 : p;
}

static int sf_ieq(const char *a, const char *b)
{
    for (;;) {
        unsigned char ca = (unsigned char)*a++;
        unsigned char cb = (unsigned char)*b++;
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb + 32);
        if (ca != cb)
            return 0;
        if (!ca)
            return 1;
    }
}

static int sf_search(const char *dir, const char *base, char *out, int outsz,
                     int depth)
{
    int i;
    (void)depth;
    (void)outsz;
    /* The 3DO filesystem was case-insensitive, so "Config" must match
     * "CONFIG" as it did on the original disc. */
    for (i = 0; i < SF_ASSET_COUNT; i++) {
        const char *entry = sf_asset_index[i];
        if (sf_ieq(sf_base_name(entry), base)) {
            sprintf(out, "%s/%s", dir, entry);
            return 1;
        }
    }
    return 0;
}

static void sf_cache_put(const char *base, const char *path)
{
    int i;
    for (i = 0; i < sf_pcache_n; i++)
        if (strcmp(sf_pcache[i].key, base) == 0) {
            sprintf(sf_pcache[i].path, "%s", path);
            return;
        }
    if (sf_pcache_n < SF_PCACHE) {
        sprintf(sf_pcache[sf_pcache_n].key, "%s", base);
        sprintf(sf_pcache[sf_pcache_n].path, "%s", path);
        sf_pcache_n++;
    }
}

static const char *sf_cache_get(const char *base, char *out, int outsz)
{
    int i;
    for (i = 0; i < sf_pcache_n; i++)
        if (strcmp(sf_pcache[i].key, base) == 0) {
            sprintf(out, "%s", sf_pcache[i].path);
            return out;
        }
    return NULL;
}

static const char *sf_resource_root(char *out, int outsz)
{
    const char *root = getenv("SF_DATA_ROOT");
    if (!root)
        root = "sf/";
    sprintf(out, "%sSF_Resources", root);
    return out;
}

Err OpenBlockFile(char *name, BlockFilePtr bf)
{
    FILE *f;
    long  size;
    int   h;
    char  path[512];

    if (!name || !bf)
        return -1;
    if (getenv("SF_TRACE")) {
        printf("TRACE OpenBlockFile(%s) bf=%p\n", name, (void *)bf);
        fflush(NULL);
    }
    sf_map_path(name, path, sizeof path);
    if (!sf_exists(path) && strncmp(name, "$boot/", 6) == 0) {
        char root[512];
        const char *base = sf_base_name(path);
        if (!sf_cache_get(base, path, sizeof path)) {
            sf_resource_root(root, sizeof root);
            if (sf_search(root, base, path, sizeof path, 0))
                sf_cache_put(base, path);
            else
                sf_map_path(name, path, sizeof path);   /* restore original */
        }
    }
    if (getenv("SF_TRACE")) {
        printf("TRACE open %s\n", path);
        fflush(NULL);
    }
    f = fopen(path, "rb");
    if (!f)
        return -1;

    for (h = 1; h < SF_MAX_FILES; h++)
        if (!sf_files[h])
            break;
    if (h == SF_MAX_FILES) {
        fclose(f);
        return -1;
    }

    /* The SDK's stdio.h does not define SEEK_*, and an undefined identifier
     * silently becomes 0 under C89 - i.e. SEEK_SET. Define them. */
    fseek(f, 0, SEEK_END);
    size = (long)ftell(f);
    fseek(f, 0, SEEK_SET);

    sf_files[h] = f;
    memset(&bf->fStatus, 0, sizeof(bf->fStatus));
    bf->fDevice                = (Item)h;
    bf->fStatus.fs_ByteCount   = (u32)size;
    bf->fStatus.fs.ds_DeviceBlockSize = 2048;
    return 0;
}

void CloseBlockFile(BlockFilePtr bf)
{
    if (!bf)
        return;
    if (getenv("SF_TRACE")) {
        printf("TRACE close dev=%d\n", (int)bf->fDevice);
        fflush(NULL);
    }
    if (bf->fDevice > 0 && bf->fDevice < SF_MAX_FILES &&
        sf_files[bf->fDevice]) {
        fclose(sf_files[bf->fDevice]);
        sf_files[bf->fDevice] = NULL;
    }
    bf->fDevice = 0;
}

s32 GetBlockFileSize(BlockFilePtr bf)
{
    return bf ? (s32)bf->fStatus.fs_ByteCount : 0;
}

s32 GetBlockFileBlockSize(BlockFilePtr bf)
{
    return bf ? (s32)bf->fStatus.fs.ds_DeviceBlockSize : 0;
}

Item CreateBlockFileIOReq(Item deviceItem, Item iodoneReplyPort)
{
    (void)deviceItem;
    (void)iodoneReplyPort;
    /* Must be a real item: callers do DeleteIOReq() on it, which is
     * DeleteItem().  A hardcoded handle collides with whatever else the item
     * table has handed out (it deleted the screen bitmap in practice). */
    return CreateSizedItem(0, 0, 0);
}

Err AsynchReadBlockFile(BlockFilePtr bf, Item ioreqItem, void *buffer,
                        s32 count, s32 offset)
{
    FILE *f;
    size_t got;
    (void)ioreqItem;
    if (!bf || bf->fDevice <= 0 || bf->fDevice >= SF_MAX_FILES)
        return -1;
    f = sf_files[bf->fDevice];
    if (!f)
        return -1;
    if (fseek(f, offset, SEEK_SET) != 0)
        return -1;
    if (count <= 0)
        return 0;
    if (getenv("SF_TRACE")) {
        printf("TRACE read dev=%d off=%d len=%d\n", (int)bf->fDevice,
               (int)offset, (int)count);
        fflush(NULL);
    }
    got = fread(buffer, 1, (size_t)count, f);
    /* A CD block device always returns a whole block; the tail of the last
     * block is whatever followed on disc.  Callers rely on that: load_fileat
     * reads a full blocksize past the file end and copies only the remainder.
     * Zero-fill instead of reporting a short read. */
    if (got < (size_t)count)
        memset((char *)buffer + got, 0, (size_t)count - got);
    return 0;
}

boolean ReadDoneBlockFile(Item ioreqItem)
{
    (void)ioreqItem;
    return 1;
}

Err WaitReadDoneBlockFile(Item ioreqItem)
{
    (void)ioreqItem;
    return 0;
}

/* ------------------------------------------------------------------ */
/* images                                                             */
/*                                                                    */
/* LoadImage allocates the backdrop buffer that screen_base() then     */
/* draws from.  The real one decodes a VDL chunky image; until that    */
/* decoder exists we hand back a zeroed 320x240 16-bit buffer so the   */
/* rest of the screen code has valid memory to work with.              */
/* ------------------------------------------------------------------ */

#define SF_IMAGE_BYTES (320 * 240 * 2)

void *LoadImage(char *filename, ubyte *dest, VdlChunk **rawVDLPtr,
                ScreenContext *sc)
{
    void *buf;

    (void)sc;
    if (rawVDLPtr)
        *rawVDLPtr = NULL;
    if (dest)
        return dest;

    if (filename && getenv("SF_TRACE")) {
        printf("TRACE LoadImage(%s) - blank buffer\n", filename);
        fflush(NULL);
    }
    buf = calloc(1, SF_IMAGE_BYTES);
    return buf;
}

void UnloadImage(void *imagebuf)
{
    free(imagebuf);
}

void FadeToBlack(ScreenContext *sc, s32 nFrames)
{
    (void)sc;
    (void)nFrames;
}

void FadeFromBlack(ScreenContext *sc, s32 frameCount)
{
    (void)sc;
    (void)frameCount;
}

Err ClearBitmap(Item ioreq, Item screen_or_bitmap, Bitmap *bm, s32 value)
{
    (void)ioreq;
    (void)screen_or_bitmap;
    (void)value;
    if (bm && bm->bm_Buffer)
        memset(bm->bm_Buffer, 0, (size_t)(bm->bm_Width * bm->bm_Height * 2));
    return 0;
}
/*                                                                    */
/* font_loadin() only checks the returned handle for NULL, so this     */
/* reads the real font file (proving the asset path) and hands back a  */
/* descriptor with usable metrics.  Real glyph bitmaps are not decoded */
/* yet - nothing renders headless anyway.                              */
/* ------------------------------------------------------------------ */

/* ------------------------------------------------------------------ */
/* accidentally-Win32 symbols                                         */
/*                                                                    */
/* FillRect and CreateThread are 3DO APIs whose names collide with    */
/* Win32 functions.  On the 64-bit Windows host the linker silently   */
/* bound them to user32/kernel32 with the wrong prototypes; the MIPS  */
/* link exposed it.  Defining them here makes both builds correct.    */
/* ------------------------------------------------------------------ */

Err FillRect(Item bitmapItem, GrafCon *gc, struct Rect *r)
{
    Bitmap *bm = (Bitmap *)LookupItem(bitmapItem);
    (void)gc;
    if (!bm || !bm->bm_Buffer || !r)
        return 0;
    /* Flat fill of the clipped rectangle, 16bpp. */
    {
        s32 x0 = r->rect_XLeft, y0 = r->rect_YTop;
        s32 x1 = r->rect_XRight, y1 = r->rect_YBottom;
        s32 x, y;
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 > bm->bm_Width) x1 = bm->bm_Width;
        if (y1 > bm->bm_Height) y1 = bm->bm_Height;
        for (y = y0; y < y1; y++) {
            unsigned short *row = (unsigned short *)
                (bm->bm_Buffer + (size_t)y * bm->bm_Width * 2);
            for (x = x0; x < x1; x++)
                row[x] = 0;
        }
    }
    return 0;
}

Item CreateThread(const char *name, u8 pri, void (*code)(), s32 stacksize)
{
    (void)name;
    (void)pri;
    (void)code;
    (void)stacksize;
    /* Single-threaded port: hand back a real item so it cannot collide with
     * other handles if the caller ever deletes it. */
    return CreateSizedItem(0, 0, 0);
}

/* ------------------------------------------------------------------ */
/* display presentation + frame capture                               */
/*                                                                    */
/* Nothing is presented headless, but this is the per-frame boundary   */
/* and the natural place to dump what the renderer produced.  Set     */
/* SF_DUMP=<path.bmp> to write one frame.                             */
/* ------------------------------------------------------------------ */

static void sf_dump_bmp(Bitmap *bm, const char *path)
{
    FILE *f = fopen(path, "wb");
    unsigned char hdr[54];
    long row, col;
    long rowbytes;

    if (!f || !bm || !bm->bm_Buffer) {
        printf("DUMP: bail f=%p bm=%p buf=%p\n", (void *)f, (void *)bm,
               bm ? (void *)bm->bm_Buffer : NULL);
        fflush(NULL);
        if (f)
            fclose(f);
        return;
    }

    rowbytes = ((bm->bm_Width * 3 + 3) / 4) * 4;

    memset(hdr, 0, sizeof hdr);
    hdr[0] = 'B'; hdr[1] = 'M';
    {
        unsigned long size = 54 + (unsigned long)(rowbytes * bm->bm_Height);
        hdr[2] = (unsigned char)(size); hdr[3] = (unsigned char)(size >> 8);
        hdr[4] = (unsigned char)(size >> 16); hdr[5] = (unsigned char)(size >> 24);
    }
    hdr[10] = 54;
    hdr[14] = 40;
    hdr[18] = (unsigned char)(bm->bm_Width);
    hdr[19] = (unsigned char)(bm->bm_Width >> 8);
    hdr[22] = (unsigned char)(bm->bm_Height);
    hdr[23] = (unsigned char)(bm->bm_Height >> 8);
    hdr[26] = 1;    /* planes */
    hdr[28] = 24;   /* bpp */

    fwrite(hdr, 1, sizeof hdr, f);

    for (row = bm->bm_Height - 1; row >= 0; row--) {
        const unsigned short *src = (const unsigned short *)
            (bm->bm_Buffer + (size_t)row * bm->bm_Width * 2);
        for (col = 0; col < bm->bm_Width; col++) {
            unsigned short p = src[col];
            unsigned char bgr[3];
            bgr[0] = (unsigned char)((p & 0x1F) << 3);
            bgr[1] = (unsigned char)(((p >> 5) & 0x3F) << 2);
            bgr[2] = (unsigned char)(((p >> 11) & 0x1F) << 3);
            fwrite(bgr, 1, 3, f);
        }
        for (col = bm->bm_Width * 3; col < rowbytes; col++)
            fputc(0, f);
    }
    fclose(f);
    printf("DUMP wrote %s (%ldx%ld) buf=%p\n", path, (long)bm->bm_Width,
           (long)bm->bm_Height, (void *)bm->bm_Buffer);
    fflush(NULL);
}

Bitmap *sf_current_bitmap(void)
{
    if (!sf_screen_ctx)
        return NULL;
    return sf_screen_ctx->sc_Bitmaps[sf_screen_ctx->sc_CurrentScreen];
}

/* Used by the renderer to capture exactly what it just wrote. */
void sf_dump_now(const char *path)
{
    if (sf_screen_ctx)
        sf_dump_bmp(sf_screen_ctx->sc_Bitmaps[sf_screen_ctx->sc_CurrentScreen],
                    path);
}

extern void sf_flush_quads(void);
extern long sf_last_flush;    /* polygons painted by the most recent flush */

Err DisplayScreen(Item screenItem0, Item screenItem1)
{

    /* Pump the mixer once per presented frame.  A 3DO frame is 1/60 s, which
     * is 367 samples at the mixer's 22,050 Hz.  This is what turns voices
     * started by the game's sound code into output; without it the sample
     * data loads but nothing is ever rendered. */
    if (getenv("SF_AUDIO_WAV")) {
        extern void sf_audio_mix(short *out, long frames);
        short abuf[367];
        sf_audio_mix(abuf, 367);
    }
    sf_flush_quads();   /* polygons are painted after the frame clear */

    /* Put the finished frame on the display.  This is the difference
     * between a renderer that can only dump BMP files and one that runs
     * on the handheld; SF_FB_FILE routes it to a file so the same code
     * can be checked on a desktop. */
    {
        extern void sf_fb_present(void *, long, long);
        Bitmap *fbm = sf_current_bitmap();
        if (fbm && fbm->bm_Buffer)
            sf_fb_present(fbm->bm_Buffer, (long)fbm->bm_Width,
                          (long)fbm->bm_Height);
    }
    static int dumped;
    static int calls;
    const char *want = getenv("SF_DUMP");

    (void)screenItem1;
    calls++;
    /* The first frames still have zeroed dynamic data; capture a little later. */
    /* Wait for a frame that actually contains polygons: the ship is drawn
     * part-way through a frame and flushed on the next one, so an early
     * dump captures a frame before any of it exists. */
    if (getenv("SF_TRACE")) {
        static int shd;
        if (shd < 6) { shd++; printf("DUMPGATE frames=%ld flush=%ld ctx=%p\n",
            (long)sf_render_frames, sf_last_flush, (void*)sf_screen_ctx); fflush(NULL); }
    }
    if (want && *want && !dumped &&
        sf_last_flush > 300 && sf_screen_ctx) {   /* a busy frame: early
        * ones only have a handful of polygons and capture nothing useful */
        u32 i;
        for (i = 0; i < sf_screen_ctx->sc_NumScreens; i++) {
            char path[256];
            if (getenv("SF_TRACE"))
                printf("DUMPAT %u bmp=%p buffer=%p w=%d h=%d\n",
                       (unsigned)i, (void *)sf_screen_ctx->sc_Bitmaps[i],
                       (void *)sf_screen_ctx->sc_Bitmaps[i]->bm_Buffer,
                       (int)sf_screen_ctx->sc_Bitmaps[i]->bm_Width,
                       (int)sf_screen_ctx->sc_Bitmaps[i]->bm_Height);
            sprintf(path, "%s%u.bmp", want, (unsigned)i);
            sf_dump_bmp(sf_screen_ctx->sc_Bitmaps[i], path);
        }
        dumped = 1;
        (void)screenItem0;
        return 0;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* frame pacing / FPS meter                                            */
/*                                                                    */
/* screen_update() waits for VBL once per frame, so this is the natural */
/* frame boundary.  Set SF_FPS=1 to get a running frame count - the    */
/* headless build's equivalent of an fps readout.                     */
/* ------------------------------------------------------------------ */

/* The game's frame boundary is WaitVBLDefer (screen_update), not WaitVBL. */
/* ------------------------------------------------------------------ */
/* VRAM page copies                                                     */
/*                                                                      */
/* screen_base() paints the menu backdrop with CopyVRAMPages and clears */
/* the frame with SetVRAMPages.  Both were stubs, so every screen was   */
/* black regardless of the renderer.  A 320x240x16 page is 150 KB.      */
/* ------------------------------------------------------------------ */

Err CopyVRAMPages(Item ioreq, void *dest, void *src, u32 pageCount, u32 mask)
{
    (void)ioreq;
    (void)mask;
    if (!dest || !src || pageCount <= 0)
        return 0;
    memcpy(dest, src, (size_t)pageCount * 320 * 240 * 2);
    return 0;
}

Err SetVRAMPages(Item ioreq, void *dest, s32 value, s32 pageCount, s32 mask)
{
    (void)ioreq;
    (void)mask;
    if (!dest || pageCount <= 0)
        return 0;
    memset(dest, (int)value, (size_t)pageCount * 320 * 240 * 2);
    return 0;
}

Err WaitVBLDefer(Item ioreq, u32 numfields)
{
    (void)ioreq;
    (void)numfields;
    if (!getenv("SF_TURBO")) {
#ifdef _WIN32
        extern void __stdcall Sleep(unsigned long);
        Sleep(16);
#else
        extern int usleep(unsigned long);
        usleep(16666);
#endif
    }
    return 0;
}

Err WaitVBL(Item ioreq, u32 numfields)
{
    static unsigned long frames;

    (void)ioreq;
    (void)numfields;
    frames++;

    /* Frame pacing.  The 3DO waits for the display's vertical blank; the
     * headless port has none, so without a delay the game free-runs at
     * thousands of frames per second (~5,400 measured).  On the device that
     * would burn battery and run the simulation far too fast.
     *
     * SF_TURBO disables pacing (benchmarking / renderer tests). */
    if (!getenv("SF_TURBO")) {
#ifdef _WIN32
        extern void __stdcall Sleep(unsigned long);
        Sleep(16);
#else
        extern int usleep(unsigned long);
        usleep(16666);
#endif
    }

    if ((frames % 100) == 0 && getenv("SF_FPS")) {
        printf("FRAMES %lu\n", frames);
        fflush(NULL);
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* text cels                                                          */
/*                                                                    */
/* font_initialise() creates these and immediately links them by      */
/* ccb_NextPtr, so tc_CCB must be a real CCB.  Size lives where the    */
/* real library keeps it (the CCB) because the menu layout reads it    */
/* back through GetTextCelSize().                                     */
/* ------------------------------------------------------------------ */

TextCel *CreateTextCel(const FontDescriptor *fDesc, u32 formatFlags,
                       s32 width, s32 height)
{
    TextCel *tc = (TextCel *)calloc(1, sizeof(TextCel));
    CCB     *ccb = (CCB *)calloc(1, sizeof(CCB));

    if (!tc || !ccb) {
        free(tc);
        free(ccb);
        return NULL;
    }
    tc->tc_CCB         = ccb;
    tc->tc_fontDesc    = (FontDescriptor *)fDesc;
    tc->tc_formatFlags = formatFlags;
    ccb->ccb_Width  = width > 0 ? width : 128;
    ccb->ccb_Height = height > 0 ? height : 24;
    return tc;
}

void DeleteTextCel(TextCel *tCel)
{
    if (!tCel)
        return;
    free(tCel->tc_CCB);
    free(tCel);
}

void SetTextCelColor(TextCel *tCel, s32 bgColor, s32 fgColor0)
{
    if (!tCel)
        return;
    tCel->tc_bgColor = (u32)bgColor;
    tCel->tc_fgColor[0] = (u32)fgColor0;
}

void SetTextCelColors(TextCel *tCel, s32 bgColor, s32 fgColors[4])
{
    int i;
    if (!tCel)
        return;
    tCel->tc_bgColor = (u32)bgColor;
    for (i = 0; i < 4; i++)
        tCel->tc_fgColor[i] = (u32)fgColors[i];
}

void SetTextCelCoords(TextCel *tCel, Coord ccbX, Coord ccbY)
{
    if (!tCel || !tCel->tc_CCB)
        return;
    tCel->tc_CCB->ccb_XPos = ccbX;
    tCel->tc_CCB->ccb_YPos = ccbY;
}

void SetTextCelFormatFlags(TextCel *tCel, u32 formatFlags)
{
    if (tCel)
        tCel->tc_formatFlags = formatFlags;
}

Err SetTextCelSize(TextCel *tCel, s32 width, s32 height)
{
    if (!tCel || !tCel->tc_CCB)
        return -1;
    if (width > 0)
        tCel->tc_CCB->ccb_Width = width;
    if (height > 0)
        tCel->tc_CCB->ccb_Height = height;
    return 0;
}

void GetTextCelSize(TextCel *tCel, s32 *width, s32 *height)
{
    if (width)
        *width = (tCel && tCel->tc_CCB) ? tCel->tc_CCB->ccb_Width : 0;
    if (height)
        *height = (tCel && tCel->tc_CCB) ? tCel->tc_CCB->ccb_Height : 0;
}

void GetTextCelCoords(TextCel *tCel, Coord *ccbX, Coord *ccbY)
{
    if (ccbX)
        *ccbX = (tCel && tCel->tc_CCB) ? tCel->tc_CCB->ccb_XPos : 0;
    if (ccbY)
        *ccbY = (tCel && tCel->tc_CCB) ? tCel->tc_CCB->ccb_YPos : 0;
}

Err vUpdateTextInCel(TextCel *tCel, boolean replaceExisting,
                     const char *fmtString, va_list fmtArgs)
{
    (void)tCel;
    (void)replaceExisting;
    (void)fmtString;
    (void)fmtArgs;
    return 0;   /* nothing renders headless yet */
}

Err UpdateTextInCel(TextCel *tCel, boolean replaceExisting,
                    const char *fmtString, ...)
{
    (void)tCel;
    (void)replaceExisting;
    (void)fmtString;
    return 0;
}

void DrawTextString(FontDescriptor *fDesc, GrafCon *gcon, Item bitmapItem,
                    const char *text, ...)
{
    (void)fDesc;
    (void)gcon;
    (void)bitmapItem;
    (void)text;
}

FontDescriptor *LoadFont(const char *fontFileName, u32 memTypeBits)
{
    BlockFile bf;
    FontDescriptor *fd;
    s32 head;

    (void)memTypeBits;
    if (getenv("SF_TRACE")) {
        printf("TRACE LoadFont(%s)\n", fontFileName ? fontFileName : "(null)");
        fflush(NULL);
    }
    if (!fontFileName)
        return NULL;
    if (OpenBlockFile((char *)fontFileName, &bf) < 0)
        return NULL;

    fd = (FontDescriptor *)calloc(1, sizeof(FontDescriptor));
    if (!fd) {
        CloseBlockFile(&bf);
        return NULL;
    }

    /* Try to read the on-disc descriptor; fall back to sane metrics. */
    head = (s32)((bf.fStatus.fs_ByteCount < sizeof(FontDescriptor))
                 ? bf.fStatus.fs_ByteCount : sizeof(FontDescriptor));
    if (head > 0)
        AsynchReadBlockFile(&bf, 0, fd, head, 0);

    if (fd->fd_charHeight == 0 || fd->fd_charHeight > 64)
        fd->fd_charHeight = 12;
    if (fd->fd_charWidth == 0 || fd->fd_charWidth > 64)
        fd->fd_charWidth = 12;
    if (fd->fd_bitsPerPixel == 0 || fd->fd_bitsPerPixel > 8)
        fd->fd_bitsPerPixel = 1;
    if (fd->fd_lastChar < fd->fd_firstChar)
        fd->fd_lastChar = 255;

    CloseBlockFile(&bf);
    return fd;
}

void UnloadFont(FontDescriptor *fDesc)
{
    free(fDesc);
}

s32 GetFontCharWidth(FontDescriptor *fDesc, s32 character)
{
    (void)character;
    return fDesc ? (s32)fDesc->fd_charWidth : 0;
}

s32 GetFontCharWidest(FontDescriptor *fDesc, char *string)
{
    (void)string;
    return fDesc ? (s32)fDesc->fd_charWidth : 0;
}

s32 GetFontStringWidth(FontDescriptor *fDesc, char *string)
{
    s32 n = 0;
    if (!fDesc || !string)
        return 0;
    while (string[n])
        n++;
    return n * (s32)fDesc->fd_charWidth;
}

/* ------------------------------------------------------------------ */
/* headless display                                                   */
/*                                                                    */
/* We build the ScreenContext the way CreateBasicDisplay would: real   */
/* Bitmap items with real pixel memory, so the cel/plotting code has   */
/* valid targets.  Nothing is ever presented - DisplayScreen is a      */
/* no-op - but every pointer the game dereferences is genuine.         */
/* ------------------------------------------------------------------ */

Item CreateBasicDisplay(ScreenContext *sc, u32 displayType, u32 numScreens)
{
    const s32 w = 320;
    const s32 h = 240;
    const s32 bytes = w * h * 2;      /* 16-bit pixels */
    Item first = 0;
    u32  i;

    if (!sc || numScreens == 0 || numScreens > MAXSCREENS)
        return -1;

    memset(sc, 0, sizeof *sc);
    sf_screen_ctx = sc;
    sc->sc_DisplayType     = displayType;
    sc->sc_NumScreens      = numScreens;
    sc->sc_CurrentScreen   = 0;
    sc->sc_BitmapWidth     = (u32)w;
    sc->sc_BitmapHeight    = (u32)h;
    sc->sc_NumBitmapPages  = 1;
    sc->sc_NumBitmapBytes  = (u32)bytes;

    if (getenv("SF_TRACE")) {
        printf("TRACE display: %u screens type %u\n",
               (unsigned)numScreens, (unsigned)displayType);
        fflush(NULL);
    }

    for (i = 0; i < numScreens; i++) {
        Item bmItem  = CreateSizedItem(0, 0, (s32)(sizeof(Bitmap) + bytes));
        Item scrItem = CreateSizedItem(0, 0, 64);
        Bitmap *bm;

        if (bmItem <= 0 || scrItem <= 0)
            return -1;

        bm = (Bitmap *)LookupItem(bmItem);
        bm->bm_Width      = w;
        bm->bm_Height     = h;
        bm->bm_ClipWidth  = w;
        bm->bm_ClipHeight = h;
        bm->bm_Buffer     = (ubyte *)((char *)bm + sizeof(Bitmap));

        sc->sc_ScreenItems[i] = scrItem;
        sc->sc_BitmapItems[i] = bmItem;
        sc->sc_Bitmaps[i]     = bm;
        if (getenv("SF_TRACE")) {
            printf("DISPLAY: screen %u bm=%p buf=%p w=%ld\n", (unsigned)i,
                   (void *)bm, (void *)bm->bm_Buffer, (long)bm->bm_Width);
            fflush(NULL);
        }
        if (first == 0)
            first = scrItem;
    }
    return first;
}

Err DeleteBasicDisplay(ScreenContext *sc)
{
    u32 i;
    if (!sc)
        return -1;
    for (i = 0; i < sc->sc_NumScreens && i < MAXSCREENS; i++) {
        if (sc->sc_BitmapItems[i] > 0)
            DeleteItem(sc->sc_BitmapItems[i]);
        if (sc->sc_ScreenItems[i] > 0)
            DeleteItem(sc->sc_ScreenItems[i]);
        sc->sc_BitmapItems[i] = 0;
        sc->sc_ScreenItems[i] = 0;
        sc->sc_Bitmaps[i]     = NULL;
    }
    sc->sc_NumScreens = 0;
    return 0;
}

