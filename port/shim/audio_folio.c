/* 3DO Audio folio on top of the mixer.
 *
 * The game's sound code (SF_Sound.c) works like this:
 *
 *   mixer   = LoadInstrument("mixer", ...)      one output instrument
 *   StartInstrument(mixer, NULL)                turn the output on
 *   sample  = LoadSample("sounds/laser.aiff")   a sampled instrument
 *   ...
 *   AttachSample(instrument, sample, NULL)
 *   StartInstrument(instrument, tags)           tags carry pitch and volume
 *
 * so implementing those six calls is enough to make the game's own sound code
 * produce PCM into sf_audio_mix().  Samples are 3DO AIFF files: big-endian
 * container, 8-bit unsigned or 16-bit signed PCM in the SSND chunk.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    short *pcm;
    long frames;
    int used;
} sf_sample;

typedef struct {
    int used;
    int sample;         /* index into sf_sample_table, -1 for none */
    int playing;
    int volume;
} sf_instrument;

#define SF_MAX_SAMPLES 64
#define SF_MAX_INSTRUMENTS 32

static sf_sample sf_sample_table[SF_MAX_SAMPLES];
static sf_instrument sf_instrument_table[SF_MAX_INSTRUMENTS];

static unsigned long sf_rd32(const unsigned char *p)
{
    return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) |
           ((unsigned long)p[2] << 8) | (unsigned long)p[3];
}

static unsigned int sf_rd16(const unsigned char *p)
{
    return ((unsigned int)p[0] << 8) | (unsigned int)p[1];
}

/* Load an AIFF file into 16-bit mono samples.  Returns the sample index or -1.
 * Both 8-bit unsigned and 16-bit signed data are handled, which covers the
 * samples in the released game. */
static int sf_load_aiff(const char *path)
{
    FILE *f;
    unsigned char *buf = NULL;
    long size;
    long frames = 0;
    int bits = 16;
    short *pcm = NULL;
    long i;

    f = fopen(path, "rb");
    if (!f)
        return -1;

    fseek(f, 0, 2);
    size = ftell(f);
    fseek(f, 0, 0);
    if (size < 12) {
        fclose(f);
        return -1;
    }

    buf = (unsigned char *)malloc((size_t)size);
    if (!buf) {
        fclose(f);
        return -1;
    }
    if (fread(buf, 1, (size_t)size, f) != (size_t)size) {
        free(buf);
        fclose(f);
        return -1;
    }
    fclose(f);

    if (memcmp(buf, "FORM", 4) != 0) {
        free(buf);
        return -1;
    }

    /* walk the chunks */
    {
        long pos = 12;
        long ssnd = -1, ssnd_len = 0;

        while (pos + 8 <= size) {
            unsigned long len = sf_rd32(buf + pos + 4);

            if (memcmp(buf + pos, "COMM", 4) == 0 && len >= 18) {
                frames = (long)sf_rd32(buf + pos + 8 + 2);
                bits = (int)sf_rd16(buf + pos + 8 + 6);
            } else if (memcmp(buf + pos, "SSND", 4) == 0) {
                ssnd = pos + 8 + 8;        /* skip offset and blockSize */
                ssnd_len = (long)len - 8;
            }
            pos += 8 + len + (len & 1);
        }

        if (ssnd < 0 || ssnd_len <= 0) {
            free(buf);
            return -1;
        }
        if (frames <= 0)
            frames = ssnd_len / (bits == 8 ? 1 : 2);

        pcm = (short *)malloc((size_t)frames * sizeof(short));
        if (!pcm) {
            free(buf);
            return -1;
        }

        if (bits == 8) {
            /* unsigned 8-bit -> signed 16-bit */
            for (i = 0; i < frames && ssnd + i < size; i++)
                pcm[i] = (short)(((int)buf[ssnd + i] - 128) << 8);
        } else {
            for (i = 0; i < frames && ssnd + i * 2 + 1 < size; i++)
                pcm[i] = (short)(short)sf_rd16(buf + ssnd + i * 2);
        }
    }

    free(buf);

    for (i = 0; i < SF_MAX_SAMPLES; i++) {
        if (!sf_sample_table[i].used) {
            sf_sample_table[i].pcm = pcm;
            sf_sample_table[i].frames = frames;
            sf_sample_table[i].used = 1;
            return (int)i;
        }
    }

    free(pcm);
    return -1;
}

/* ---- folio entry points ------------------------------------------------ */

long sf_folio_load_sample(char *name)
{
    const char *root = getenv("SF_DATA_ROOT");
    char path[512];
    int idx;

    if (!name)
        return 0;

    /* 3DO disc paths look like "$boot/SF_Resources/Samples/Laser.aiff". On a
     * host there is no $boot volume, so map the prefix the same way the file
     * code does - SF_DATA_ROOT, else ./sf - and drop it. */
    if (!root || !*root)
        root = "sf/";
    if (strncmp(name, "$boot/", 6) == 0)
        snprintf(path, sizeof(path), "%s%s", root, name + 6);
    else
        snprintf(path, sizeof(path), "%s%s", root, name);

    idx = sf_load_aiff(path);
    if (idx < 0) {
        if (getenv("SF_TRACE")) {
            printf("AUDIO: could not load %s (tried %s)\n", name, path);
            fflush(NULL);
        }
        return 0;
    }

    if (getenv("SF_TRACE")) {
        printf("AUDIO: loaded %s (%ld frames)\n", path,
               sf_sample_table[idx].frames);
        fflush(NULL);
    }

    return (long)(idx + 1000);      /* Item handle */
}

long sf_folio_load_instrument(char *name, long dev, unsigned char pri)
{
    long i;
    (void)name; (void)dev; (void)pri;

    for (i = 0; i < SF_MAX_INSTRUMENTS; i++) {
        if (!sf_instrument_table[i].used) {
            sf_instrument_table[i].used = 1;
            sf_instrument_table[i].sample = -1;
            sf_instrument_table[i].playing = 0;
            sf_instrument_table[i].volume = 256;
            if (getenv("SF_TRACE")) {
                printf("AUDIO: instrument %ld = %s\n", i, name ? name : "(null)");
                fflush(NULL);
            }
            return (long)(i + 2000);
        }
    }
    return 0;
}

long sf_folio_attach(long instrument, long sample, char *fifo)
{
    long inst = instrument - 2000;
    long samp = sample - 1000;
    (void)fifo;

    if (inst < 0 || inst >= SF_MAX_INSTRUMENTS ||
        samp < 0 || samp >= SF_MAX_SAMPLES)
        return 0;

    if (!sf_instrument_table[inst].used)
        return 0;

    sf_instrument_table[inst].sample = (int)samp;
    return instrument;
}

/* StartInstrument carries AF_TAG_PITCH and AF_TAG_VELOCITY in its tag list;
 * those are the only two this mixer needs. */
long sf_folio_start(long instrument, void *tags)
{
    extern int sf_audio_play(const short *data, long frames, int volume);
    long inst = instrument - 2000;
    long pitch = 0, velocity = 0;

    if (inst < 0 || inst >= SF_MAX_INSTRUMENTS)
        return 0;
    if (!sf_instrument_table[inst].used || sf_instrument_table[inst].sample < 0)
        return 0;

    /* tags are {u32 tag; void *arg} pairs; AF_TAG_PITCH = 13,
     * AF_TAG_VELOCITY = 15 in the 3DO headers.  Rather than depend on the
     * header here, read two words per entry and stop at TAG_END (0). */
    if (tags) {
        unsigned long *t = (unsigned long *)tags;
        while (t[0] != 0) {
            if (t[0] == 13) pitch = (long)(int)t[1];
            else if (t[0] == 15) velocity = (long)(int)t[1];
            t += 2;
            if (((char *)t - (char *)tags) > 256)
                break;
        }
    }

    {
        sf_sample *s = &sf_sample_table[sf_instrument_table[inst].sample];
        /* AF_TAG_VELOCITY is full scale at 0x7FFF, but the game passes small
         * values for ordinary effects - scaling it literally left every sound
         * at volume 1, effectively silent.  Keep a floor so a quiet request is
         * still audible, and never exceed unity. */
        int vol = 200;
        if (velocity > 0) {
            vol = (int)((velocity * 256L) / 0x7FFF);
            if (vol < 64) vol = 64;
        }
        if (vol > 256) vol = 256;

        if (getenv("SF_TRACE"))
            printf("AUDIO: start inst %ld sample %d frames %ld vol %d\n",
                   inst, sf_instrument_table[inst].sample, s->frames, vol);
        fflush(NULL);

        (void)pitch;
        return sf_audio_play(s->pcm, s->frames, vol) ? instrument : 0;
    }
}

long sf_folio_stop(long instrument, void *tags)
{
    long inst = instrument - 2000;
    (void)tags;
    if (inst >= 0 && inst < SF_MAX_INSTRUMENTS)
        sf_instrument_table[inst].playing = 0;
    return 0;
}

long sf_folio_unload_sample(long sample)
{
    long samp = sample - 1000;
    if (samp >= 0 && samp < SF_MAX_SAMPLES && sf_sample_table[samp].used) {
        free(sf_sample_table[samp].pcm);
        sf_sample_table[samp].pcm = NULL;
        sf_sample_table[samp].used = 0;
    }
    return 0;
}

long sf_folio_unload_instrument(long instrument)
{
    long inst = instrument - 2000;
    if (inst >= 0 && inst < SF_MAX_INSTRUMENTS)
        sf_instrument_table[inst].used = 0;
    return 0;
}
