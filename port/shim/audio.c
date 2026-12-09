/* Audio for the native port.
 *
 * The 3DO mixes its own sound: the Audio folio hands the hardware raw sampled
 * instruments, and the hardware sums the playing voices.  There is no hardware
 * here, so this file does that job in software - a small mixer with a sink at
 * the end.
 *
 * Two sinks, chosen at start-up:
 *
 *   SF_AUDIO_WAV=<file>   render to a WAV file instead of a device.  This is
 *                         how audio is tested without a speaker: the file can
 *                         be inspected, checked for silence, or played back.
 *   otherwise             no output (the desktop build is headless and the
 *                         device build has no audio device configured yet).
 *
 * Keeping the sink behind one function means the mixer can be tested first and
 * the device opened later without touching the mixing code.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SF_MAX_VOICES 16
#define SF_AUDIO_RATE 22050
#define SF_MASTER_GAIN 170   /* 256 = unity */

typedef struct {
    const short *data;      /* mono 16-bit samples */
    long frames;            /* total samples   */
    long pos;               /* playback head   */
    long step;              /* 16.16 pitch step */
    int volume;             /* 0..256          */
    int active;
} sf_voice;

static sf_voice sf_voices[SF_MAX_VOICES];

static FILE *sf_wav;
static long sf_wav_frames;
static int sf_audio_started;

static void sf_wav_header(FILE *f, long frames)
{
    unsigned long data_bytes = (unsigned long)frames * 2;
    unsigned long riff = data_bytes + 36;
    unsigned char h[44];
    unsigned long v;

    memcpy(h, "RIFF", 4);
    v = riff;      memcpy(h + 4, &v, 4);
    memcpy(h + 8, "WAVEfmt ", 8);
    v = 16;        memcpy(h + 16, &v, 4);
    v = 1;         memcpy(h + 20, &v, 2);        /* PCM */
    v = 1;         memcpy(h + 22, &v, 2);        /* mono */
    v = SF_AUDIO_RATE; memcpy(h + 24, &v, 4);
    v = SF_AUDIO_RATE * 2; memcpy(h + 28, &v, 4);
    v = 2;         memcpy(h + 32, &v, 2);
    v = 16;        memcpy(h + 34, &v, 2);
    memcpy(h + 36, "data", 4);
    v = data_bytes; memcpy(h + 40, &v, 4);

    fwrite(h, 1, 44, f);
}

int sf_audio_open(void)
{
    const char *path = getenv("SF_AUDIO_WAV");

    if (sf_audio_started)
        return 1;

    if (path && *path) {
        sf_wav = fopen(path, "wb");
        if (!sf_wav)
            return 0;
        sf_wav_header(sf_wav, 0);   /* patched on close */
        /* The port is usually stopped rather than exited cleanly, so the
         * header has to be fixed up on exit or the file reports zero
         * frames despite containing real audio. */
        sf_wav_frames = 0;
    }

    sf_audio_started = 1;
    return 1;
}

/* Mix every active voice into one buffer of 16-bit mono samples. */
void sf_audio_mix(short *out, long frames)
{
    long i;

    memset(out, 0, (size_t)frames * sizeof(short));

    for (i = 0; i < SF_MAX_VOICES; i++) {
        sf_voice *v = &sf_voices[i];
        long n;

        if (!v->active || !v->data)
            continue;

        for (n = 0; n < frames; n++) {
            long idx = v->pos >> 16;
            long s;

            if (idx >= v->frames) {
                v->active = 0;
                break;
            }
            s = (long)out[n] + ((long)v->data[idx] * v->volume) / 256;
            if (s > 32767) s = 32767;
            if (s < -32768) s = -32768;
            out[n] = (short)s;
            v->pos += v->step;
        }
    }

    /* Master gain.  Several voices at full tilt sum past full scale, and the
     * first capture peaked at 32768 - clipping, which sounds like distortion
     * rather than loudness.  Scaling the mix down gives headroom; the exact
     * figure is a taste call, not a computed one. */
    for (i = 0; i < frames; i++)
        out[i] = (short)(((long)out[i] * SF_MASTER_GAIN) / 256);

    if (sf_wav) {
        fwrite(out, sizeof(short), (size_t)frames, sf_wav);
        sf_wav_frames += frames;

        /* Rewrite the header every mix rather than only on close.  The port is
         * normally stopped with a kill, so a close-time fix-up never happens
         * and the file would claim zero frames while holding real audio. */
        {
            long here = ftell(sf_wav);
            fseek(sf_wav, 0, 0);
            sf_wav_header(sf_wav, sf_wav_frames);
            fseek(sf_wav, here, 0);
        }
    }
}

int sf_audio_play(const short *data, long frames, int volume)
{
    int i;

    if (!data || frames <= 0)
        return 0;
    if (!sf_audio_open())
        return 0;

    for (i = 0; i < SF_MAX_VOICES; i++) {
        if (!sf_voices[i].active) {
            sf_voices[i].data = data;
            sf_voices[i].frames = frames;
            sf_voices[i].pos = 0;
            sf_voices[i].step = 1 << 16;
            sf_voices[i].volume = volume ? volume : 256;
            sf_voices[i].active = 1;
            return 1;
        }
    }
    return 0;   /* all voices busy */
}

void sf_audio_stop_all(void)
{
    int i;
    for (i = 0; i < SF_MAX_VOICES; i++)
        sf_voices[i].active = 0;
}

void sf_audio_close(void)
{
    if (sf_wav) {
        /* the header needed the final length, so rewrite it */
        fseek(sf_wav, 0, 0);   /* SEEK_SET; the 3DO headers shadow it */
        sf_wav_header(sf_wav, sf_wav_frames);
        fclose(sf_wav);
        sf_wav = NULL;
    }
    sf_audio_started = 0;
}

/* Self-test: render a short tone and report the peak.  Proves the mixer and
 * the sink work without needing the game or a speaker. */
int sf_audio_selftest(void)
{
    static short tone[SF_AUDIO_RATE / 2];
    short buf[256];
    long i, peak = 0;

    for (i = 0; i < (long)(SF_AUDIO_RATE / 2); i++)
        tone[i] = (short)((i % 40 < 20) ? 8000 : -8000);

    if (!sf_audio_play(tone, SF_AUDIO_RATE / 2, 200))
        return 0;

    for (i = 0; i < SF_AUDIO_RATE / 2; i += 256) {
        long n = SF_AUDIO_RATE / 2 - i;
        long k;
        if (n > 256) n = 256;
        sf_audio_mix(buf, n);
        for (k = 0; k < n; k++) {
            long a = buf[k] < 0 ? -buf[k] : buf[k];
            if (a > peak) peak = a;
        }
    }

    printf("AUDIOTEST peak=%ld voices_done\n", peak);
    fflush(NULL);
    return peak > 1000;
}
