/* Minimal libretro frontend for running the Opera 3DO core on the build host.
 *
 * Purpose: prove that the core boots, renders frames and does not crash,
 * without a handheld. Loads a disc image, runs N frames, writes a PPM of the
 * last frame, and reports timing.
 *
 * Build (see tools/build_opera_host.py):
 *   zig cc -target x86_64-windows-gnu ... host_main.c + core sources
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
#endif

#include "libretro.h"

static uint8_t *frame_buf;
static unsigned frame_w, frame_h;
static size_t frame_pitch;
static int have_frame;
static unsigned frame_count;
static int pixel_format = RETRO_PIXEL_FORMAT_0RGB1555;

static void log_cb(enum retro_log_level level, const char *fmt, ...)
{
   va_list ap;
   (void)level;
   va_start(ap, fmt);
   vfprintf(stderr, fmt, ap);
   va_end(ap);
}

static bool env_cb(unsigned cmd, void *data)
{
   switch (cmd)
   {
      case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
         pixel_format = *(const enum retro_pixel_format *)data;
         return true;
      case RETRO_ENVIRONMENT_GET_CAN_DUPE:
         *(bool *)data = true;
         return true;
      case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
      case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
         *(const char **)data = ".";
         return true;
      case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
      {
         struct retro_log_callback *cb = (struct retro_log_callback *)data;
         cb->log = log_cb;
         return true;
      }
      case RETRO_ENVIRONMENT_GET_VARIABLE:
      {
         struct retro_variable *var = (struct retro_variable *)data;
         /* Mirror the settings the port seeds on the device, so the host
            run exercises the same configuration that ships. */
         if (var->key && (strcmp(var->key, "opera_dsp_threaded") == 0 ||
                          strcmp(var->key, "opera_swi_hle") == 0 ||
                          strcmp(var->key, "opera_kprint") == 0))
         {
            var->value = "enabled";
            return true;
         }
         /* Without this the core keeps zero active input devices and polls
            nothing, so the scripted pad below never reaches the game. */
         if (var->key && strcmp(var->key, "opera_active_devices") == 0)
         {
            var->value = "1";
            return true;
         }
         var->value = NULL;
         return false;
      }
      case RETRO_ENVIRONMENT_SET_VARIABLES:
      case RETRO_ENVIRONMENT_SET_CORE_OPTIONS:
      case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_INTL:
      case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
      case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL:
      case RETRO_ENVIRONMENT_SET_MESSAGE:
      case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME:
      case RETRO_ENVIRONMENT_SET_GEOMETRY:
         return true;
      default:
         return false;
   }
}

static void video_cb(const void *data, unsigned width, unsigned height, size_t pitch)
{
   size_t y;

   if (!data)
      return;

   if (width != frame_w || height != frame_h)
   {
      free(frame_buf);
      frame_buf = (uint8_t *)malloc((size_t)width * height * 3);
      frame_w = width;
      frame_h = height;
   }
   frame_pitch = pitch;
   have_frame = 1;
   frame_count++;

   for (y = 0; y < height; y++)
   {
      const uint8_t *src = (const uint8_t *)data + y * pitch;
      uint8_t *dst = frame_buf + y * width * 3;
      unsigned x;

      for (x = 0; x < width; x++)
      {
         uint32_t r, g, b;
         if (pixel_format == RETRO_PIXEL_FORMAT_RGB565)
         {
            uint16_t p = ((const uint16_t *)src)[x];
            r = (p >> 11) & 0x1f; g = (p >> 5) & 0x3f; b = p & 0x1f;
            dst[x * 3 + 0] = (uint8_t)((r << 3) | (r >> 2));
            dst[x * 3 + 1] = (uint8_t)((g << 2) | (g >> 4));
            dst[x * 3 + 2] = (uint8_t)((b << 3) | (b >> 2));
         }
         else if (pixel_format == RETRO_PIXEL_FORMAT_XRGB8888)
         {
            uint32_t p = ((const uint32_t *)src)[x];
            dst[x * 3 + 0] = (uint8_t)(p >> 16);
            dst[x * 3 + 1] = (uint8_t)(p >> 8);
            dst[x * 3 + 2] = (uint8_t)p;
         }
         else
         {
            uint16_t p = ((const uint16_t *)src)[x];
            r = (p >> 10) & 0x1f; g = (p >> 5) & 0x1f; b = p & 0x1f;
            dst[x * 3 + 0] = (uint8_t)((r << 3) | (r >> 2));
            dst[x * 3 + 1] = (uint8_t)((g << 3) | (g >> 2));
            dst[x * 3 + 2] = (uint8_t)((b << 3) | (b >> 2));
         }
      }
   }
}

static size_t audio_batch_cb(const int16_t *data, size_t frames)
{
   (void)data;
   return frames;
}

static void audio_sample_cb(int16_t left, int16_t right)
{
   (void)left; (void)right;
}

static void input_poll_cb(void) {}

/* Scripted pad.
 *
 * The game reaches its main menu around frame 900-1200 (after the logo videos).
 * "PLAY GAME" is the default selection, so a decisive A press starts a mission.
 * The presses below are deliberately held for ~2 seconds rather than pulsed for
 * a few frames: a 5-frame tap was being ignored by the menu.
 */
static unsigned g_frame_index;

static int16_t input_state_cb(unsigned port, unsigned device, unsigned index, unsigned id)
{
   unsigned f = g_frame_index;

   if (port != 0 || index != 0 || device != RETRO_DEVICE_JOYPAD)
      return 0;

   /* early taps to clear the title/logo screens */
   if (id == RETRO_DEVICE_ID_JOYPAD_START && f >= 300 && f < 900 && (f % 30) < 5)
      return 1;

   /* After the menu appears (~frame 2000), cycle through every face button and
    * START so we do not depend on guessing which one the menu wants. Each is
    * held for 8 frames every 120. */
   if (f >= 2600)
   {
      unsigned slot = (f / 120) % 5;
      unsigned phase = f % 120;
      if (phase < 8)
      {
         if (slot == 0 && id == RETRO_DEVICE_ID_JOYPAD_A) return 1;
         if (slot == 1 && id == RETRO_DEVICE_ID_JOYPAD_B) return 1;
         if (slot == 2 && id == RETRO_DEVICE_ID_JOYPAD_Y) return 1;
         if (slot == 3 && id == RETRO_DEVICE_ID_JOYPAD_START) return 1;
         if (slot == 4 && id == RETRO_DEVICE_ID_JOYPAD_X) return 1;
      }
   }

   /* acknowledge any briefing / "press start" screen after that */
   if (id == RETRO_DEVICE_ID_JOYPAD_START && f >= 2900 && f < 3100)
      return 1;
   if (id == RETRO_DEVICE_ID_JOYPAD_A && f >= 3300 && f < 3400)
      return 1;

   return 0;
}

static void write_ppm(const char *path)
{
   FILE *f;
   if (!have_frame || !path)
      return;
   f = fopen(path, "wb");
   if (!f)
      return;
   fprintf(f, "P6\n%u %u\n255\n", frame_w, frame_h);
   fwrite(frame_buf, 3, (size_t)frame_w * frame_h, f);
   fclose(f);
   printf("frame written: %s (%ux%u)\n", path, frame_w, frame_h);
}

int main(int argc, char **argv)
{
   struct retro_system_info si;
   struct retro_system_av_info av;
   struct retro_game_info gi;
   const char *disc = argc > 1 ? argv[1] : NULL;
   int frames = argc > 2 ? atoi(argv[2]) : 600;
   const char *ppm = argc > 3 ? argv[3] : NULL;
   clock_t t0;
   double cpu;
   int i;

   if (!disc)
   {
      fprintf(stderr, "usage: %s <disc.iso|.cue> [frames] [out.ppm]\n", argv[0]);
      return 2;
   }

#ifdef _WIN32
   /* Benchmarks were swinging +/-8% from scheduler noise; pin to one core at
      high priority so A/B comparisons can resolve smaller changes. */
   SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
   SetThreadAffinityMask(GetCurrentThread(), 1);
#endif

   retro_set_environment(env_cb);
   retro_set_video_refresh(video_cb);
   retro_set_audio_sample(audio_sample_cb);
   retro_set_audio_sample_batch(audio_batch_cb);
   retro_set_input_poll(input_poll_cb);
   retro_set_input_state(input_state_cb);

   retro_init();
   retro_get_system_info(&si);
   printf("core: %s %s (need_fullpath=%d)\n", si.library_name, si.library_version,
          si.need_fullpath);

   memset(&gi, 0, sizeof(gi));
   gi.path = disc;
   if (!retro_load_game(&gi))
   {
      printf("LOAD_FAILED\n");
      retro_deinit();
      return 1;
   }

   retro_get_system_av_info(&av);
   printf("av: %ux%u fps=%.3f sample_rate=%.1f\n",
          av.geometry.base_width, av.geometry.base_height,
          av.timing.fps, av.timing.sample_rate);

   t0 = clock();
   for (i = 0; i < frames; i++)
   {
      g_frame_index = (unsigned)i;
      retro_run();
   }
   cpu = (double)(clock() - t0) / CLOCKS_PER_SEC;

   printf("ran %d frames, %u video callbacks, %.2fs cpu, %.1f fps\n",
          frames, frame_count, cpu, frames / (cpu > 0 ? cpu : 1e-9));

   write_ppm(ppm);

   retro_unload_game();
   retro_deinit();
   free(frame_buf);
   return 0;
}
