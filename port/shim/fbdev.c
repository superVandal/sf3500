/* Framebuffer output for the SF3500.
 *
 * Until now the native port rendered into a memory bitmap and could only dump
 * BMP files, so it could not run on the handheld at all.  This writes the
 * finished frame to a real framebuffer.
 *
 * Two sinks, chosen the same way the audio sink is:
 *
 *   SF_FB_FILE=<path>   write each presented frame as raw pixels.  This is how
 *                       the conversion is tested on a desktop, which has no
 *                       framebuffer to write to.
 *   otherwise           /dev/fb0, at whatever depth the device reports.
 *                       Linux only - the desktop build has the file sink.
 *
 * PERFORMANCE.  The first version wrote one row per write() call - 480 syscalls
 * per frame - and expanded 5:6:5 to 8:8:8 with a division per pixel.  On a
 * single 1.2 GHz core that is most of a frame's budget spent on syscalls and
 * divides, which is what made the handheld look choppy.  The frame is now built
 * once in a buffer and handed over in a single write, with the bit expansion
 * done through lookup tables.
 *
 * The kernel structures are defined here rather than included from
 * <linux/fb.h>, because the cross sysroot does not ship the kernel headers and
 * the host toolchain has no sys/ioctl.h at all.  These two structs are a stable
 * part of the kernel ABI, so the risk is low - but this file is where that
 * assumption lives.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __linux__
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#endif

#define SF_FBIOGET_VSCREENINFO 0x4600
#define SF_FBIOGET_FSCREENINFO 0x4602

#define SF_FB_MAX_W 1024
#define SF_FB_MAX_H 600

struct sf_fb_bitfield {
    unsigned int offset;
    unsigned int length;
    unsigned int msb_right;
};

struct sf_fb_var {
    unsigned int xres, yres, xres_virtual, yres_virtual;
    unsigned int xoffset, yoffset;
    unsigned int bits_per_pixel;
    unsigned int grayscale;
    struct sf_fb_bitfield red, green, blue, transp;
    unsigned int nonstd, activate, height, width, accel_flags, pixclock;
    unsigned int left_margin, right_margin, upper_margin, lower_margin;
    unsigned int hsync_len, vsync_len, sync, vmode, rotate, colorspace;
    unsigned int reserved[4];
};

struct sf_fb_fix {
    char id[16];
    unsigned long smem_start;
    unsigned int smem_len;
    unsigned int type, type_aux, visual;
    unsigned short xpanstep, ypanstep, ywrapstep;
    unsigned int line_length;
    unsigned long mmio_start;
    unsigned int mmio_len, accel, capabilities;
    unsigned short reserved[2];
};

static FILE *sf_fb_file;
static int sf_fb_started;
static int sf_fb_panel_w = 320;
static int sf_fb_panel_h = 240;

/* Expansion tables: 5 and 6 bit values to 8 bit.  Built once. */
static unsigned char sf_lut5[32];
static unsigned char sf_lut6[64];
static int sf_lut_ready;

/* One whole frame, built here and written in a single call. */
static unsigned char sf_fb_frame[SF_FB_MAX_W * SF_FB_MAX_H * 4];

#ifdef __linux__
static int sf_fb_fd = -1;
static int sf_fb_bpp = 16;
#endif

static void sf_build_luts(void)
{
    int i;

    if (sf_lut_ready)
        return;
    for (i = 0; i < 32; i++)
        sf_lut5[i] = (unsigned char)((i * 255) / 31);
    for (i = 0; i < 64; i++)
        sf_lut6[i] = (unsigned char)((i * 255) / 63);
    sf_lut_ready = 1;
}

int sf_fb_open(void)
{
    const char *path = getenv("SF_FB_FILE");

    if (sf_fb_started)
        return 1;

    sf_build_luts();

    /* SF_FB_PANEL=854x480 runs the same scaling the device path uses and
     * writes the scaled result to the file, so the scaler can be checked on a
     * desktop that has neither a panel nor fbdev. */
    {
        const char *pan = getenv("SF_FB_PANEL");
        if (pan && *pan) {
            int w = 0, h = 0;
            if (sscanf(pan, "%dx%d", &w, &h) == 2 && w > 0 && h > 0 &&
                w <= SF_FB_MAX_W && h <= SF_FB_MAX_H) {
                sf_fb_panel_w = w;
                sf_fb_panel_h = h;
            }
        }
    }

    if (path && *path) {
        sf_fb_file = fopen(path, "wb");
        if (!sf_fb_file)
            return 0;
        sf_fb_started = 1;
        return 1;
    }

#ifdef __linux__
    {
        struct sf_fb_var var;
        struct sf_fb_fix fix;

        sf_fb_fd = open("/dev/fb0", 2);      /* O_RDWR */
        if (sf_fb_fd < 0)
            return 0;

        memset(&var, 0, sizeof(var));
        memset(&fix, 0, sizeof(fix));
        if (ioctl(sf_fb_fd, SF_FBIOGET_VSCREENINFO, &var) == 0) {
            sf_fb_bpp = (int)var.bits_per_pixel;
            if (var.xres > 0 && var.xres <= SF_FB_MAX_W)
                sf_fb_panel_w = (int)var.xres;
            if (var.yres > 0 && var.yres <= SF_FB_MAX_H)
                sf_fb_panel_h = (int)var.yres;
        }

        fprintf(stderr, "sf: framebuffer %dx%d %d bpp\n",
                sf_fb_panel_w, sf_fb_panel_h, sf_fb_bpp);
    }
    sf_fb_started = 1;
    return 1;
#else
    return 0;       /* no framebuffer on this platform */
#endif
}

void sf_fb_present(void *bitmap, long width, long height)
{
    unsigned char *base = (unsigned char *)bitmap;
    int scale, out_w, border_x, border_y, bytes, y, panel_w, panel_h;
    int bpp;
    size_t frame_bytes;

    if (!base || width <= 0 || height <= 0)
        return;
    if (width > SF_FB_MAX_W || height > SF_FB_MAX_H)
        return;
    if (!sf_fb_open())
        return;

    panel_w = sf_fb_panel_w;
    panel_h = sf_fb_panel_h;

    bpp = 16;
#ifdef __linux__
    if (!sf_fb_file)
        bpp = sf_fb_bpp;
#endif
    bytes = bpp / 8;

    scale = panel_h / (int)height;
    if (scale < 1)
        scale = 1;
    while (scale > 1 && (long)width * scale > panel_w)
        scale--;
    if ((long)width * scale > panel_w)
        scale = 1;

    out_w = (int)width * scale;
    border_x = (panel_w - out_w) / 2;
    border_y = (panel_h - (int)height * scale) / 2;
    if (border_x < 0) border_x = 0;
    if (border_y < 0) border_y = 0;

    frame_bytes = (size_t)panel_w * (size_t)panel_h * (size_t)bytes;
    memset(sf_fb_frame, 0, frame_bytes);

    /* Build the whole frame first, then hand it over once. */
    for (y = 0; y < (int)height; y++) {
        const unsigned short *src =
            (const unsigned short *)(base + (size_t)y * (size_t)width * 2);
        int dy;

        for (dy = 0; dy < scale; dy++) {
            int py = border_y + y * scale + dy;
            unsigned char *row;
            int x;

            if (py >= panel_h)
                break;
            row = sf_fb_frame + (size_t)py * (size_t)panel_w * (size_t)bytes;

            if (bpp == 16) {
                unsigned short *o = (unsigned short *)(row + border_x * 2);
                for (x = 0; x < (int)width; x++) {
                    unsigned short p = src[x];
                    int rep;
                    for (rep = 0; rep < scale; rep++)
                        o[x * scale + rep] = p;
                }
            } else {
                unsigned char *o = row + (size_t)border_x * 4;
                for (x = 0; x < (int)width; x++) {
                    unsigned short p = src[x];
                    unsigned char r = sf_lut5[(p >> 11) & 0x1F];
                    unsigned char g = sf_lut6[(p >> 5) & 0x3F];
                    unsigned char b = sf_lut5[p & 0x1F];
                    int rep;
                    for (rep = 0; rep < scale; rep++) {
                        unsigned char *q = o + (size_t)(x * scale + rep) * 4;
                        q[0] = b;
                        q[1] = g;
                        q[2] = r;
                        q[3] = 0;
                    }
                }
            }
        }
    }

    if (sf_fb_file) {
        fwrite(sf_fb_frame, 1, frame_bytes, sf_fb_file);
        fflush(sf_fb_file);
        return;
    }

#ifdef __linux__
    if (sf_fb_fd >= 0) {
        /* One write for the frame.  Seeking to the start relies on the driver
         * accepting sequential writes for a memory-mapped panel, which is what
         * these devices do. */
        if (lseek(sf_fb_fd, 0, 0) >= 0)
            (void)!write(sf_fb_fd, sf_fb_frame, frame_bytes);
    }
#endif
}

void sf_fb_close(void)
{
    if (sf_fb_file) {
        fclose(sf_fb_file);
        sf_fb_file = NULL;
    }
#ifdef __linux__
    if (sf_fb_fd >= 0) {
        close(sf_fb_fd);
        sf_fb_fd = -1;
    }
#endif
    sf_fb_started = 0;
}
