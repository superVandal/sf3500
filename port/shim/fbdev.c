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

#ifdef __linux__
static int sf_fb_fd = -1;
static int sf_fb_bpp = 16;
#endif

int sf_fb_open(void)
{
    const char *path = getenv("SF_FB_FILE");

    if (sf_fb_started)
        return 1;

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
        if (ioctl(sf_fb_fd, SF_FBIOGET_VSCREENINFO, &var) == 0)
            sf_fb_bpp = (int)var.bits_per_pixel;

        fprintf(stderr, "sf: framebuffer %ux%u %d bpp\n",
                var.xres, var.yres, sf_fb_bpp);
    }
    sf_fb_started = 1;
    return 1;
#else
    return 0;       /* no framebuffer on this platform */
#endif
}

/* Expand one row of RGB565 into the sink's format. */
static void sf_fb_row(const unsigned short *src, unsigned char *dst, long width,
                      int bpp)
{
    long x;

    for (x = 0; x < width; x++) {
        unsigned short p = src[x];

        if (bpp == 16) {
            dst[x * 2 + 0] = (unsigned char)(p & 0xFF);
            dst[x * 2 + 1] = (unsigned char)(p >> 8);
        } else {
            unsigned char r = (unsigned char)(((p >> 11) & 0x1F) * 255 / 31);
            unsigned char g = (unsigned char)(((p >> 5) & 0x3F) * 255 / 63);
            unsigned char b = (unsigned char)((p & 0x1F) * 255 / 31);

            dst[x * 4 + 0] = b;
            dst[x * 4 + 1] = g;
            dst[x * 4 + 2] = r;
            dst[x * 4 + 3] = 0;
        }
    }
}

void sf_fb_present(void *bitmap, long width, long height)
{
    unsigned char *base = (unsigned char *)bitmap;
    static unsigned char rowbuf[4096 * 4];
    long y;
    int bpp;

    if (!base || width <= 0 || height <= 0)
        return;
    if (width > 4096)
        width = 4096;
    if (!sf_fb_open())
        return;

    bpp = 16;
#ifdef __linux__
    if (!sf_fb_file)
        bpp = sf_fb_bpp;
#endif

    for (y = 0; y < height; y++) {
        const unsigned short *src =
            (const unsigned short *)(base + (size_t)y * (size_t)width * 2);

        sf_fb_row(src, rowbuf, width, bpp);

#ifdef __linux__
        if (!sf_fb_file && write(sf_fb_fd, rowbuf,
                                 (size_t)width * (size_t)(bpp / 8)) < 0)
            break;
#endif
        if (sf_fb_file)
            fwrite(rowbuf, 1, (size_t)width * (size_t)(bpp / 8), sf_fb_file);
    }

    if (sf_fb_file)
        fflush(sf_fb_file);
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
