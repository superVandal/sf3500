# Star Fighter 3000 → SF3500

Porting the 1995 3DO game *Star Fighter 3000* to the **SF3500** handheld
(MIPS32r2 CPU, Linux, 854×480 screen).

The game's original C source was released in 2024 by Nathan Atkinson with
permission from Andrew Hutchings, who wrote the 3DO version. That source is
*not* included in this repository (see "What is not here" below).

---

## What actually runs today

There are two routes in this repository, at very different stages.

**1. The emulator port - works, and is what to install.**

`dist/starfighter/` is a complete TreeFrogUI port: a cross-built 3DO emulator
core (`opera_libretro.so`) plus a launcher. Copy the folder to
`roms/ports/starfighter/` on the card, put your own Star Fighter 3000 disc image
beside it, and it appears under Games -> Ports.

Confirmed on the handheld: the game boots, plays its intro, reaches the menu,
and responds to the controls. It runs at about **12.7 fps**, because the
emulator interprets the 3DO's ARM CPU in software on a single ~1.2 GHz MIPS
core. That is the hardware ceiling, not a setting - the device has no CPU
frequency scaling to adjust and one core to use.

**2. The native port - a work in progress.**

`port/shim/` maps the 3DO's operating system calls onto POSIX, so the game's own
code runs natively at full speed instead of emulating an ARM. Current state:

| area | state |
|---|---|
| game simulation | works, ~5,400 fps unpaced |
| sprite (cel) renderer | works - planets, starfield, 48 game sprites |
| ships | works - fuselage and wings, per-face shading |
| terrain | **renders** near-field ground, hills, water; distance levels do not draw |
| sky | a gradient stand-in; the real `arm_plotsky` is still a stub |
| audio | **works** - game samples load and mix; music not wired yet |

`doc/screenshot-native-terrain.png` is the native renderer's landscape: sky,
ground, water, a planet and ships, all drawn from the game's own height map.

Getting there needed four separate fixes, each of which had been masking the
next: `rotate_land_node_from_c` was a stub returning zero, so the grid never
followed the camera; the section bases were one node apart instead of one
section; the frame dump fired before any terrain existed; and the screen being
dumped was the wrong buffer - `sf_dump_bmp` writes one BMP per screen and the
landscape goes to screen 1.

The terrain gap is why the emulator port above is the one to use: it runs the
game's own land renderer and shows missions over ground correctly.

## Installing the native port

`dist/starfighter-native/` is the native port packaged for the card:

```
bin/starfighter      the MIPS binary
run.sh               launcher
config.json          TreeFrogUI metadata
resources/           put your own game data here
```

Copy the folder to `<SD>/roms/ports/starfighter-native/`, then copy the
`SF_Resources` folder from your own disc into
`<SD>/roms/ports/starfighter-native/resources/SF_Resources/`.  This package
ships **no game data** - only code - because the data is copyrighted.

If extracting from the disc is unwelcome, use the emulator port instead: it
reads a disc image directly and plays the whole game.

Rebuild it with:

```powershell
python tools/build_mips.py
python tools/package_native.py
```

## Native audio

The native port mixes its own sound.  `port/shim/audio.c` is a 16-voice mixer
with a sink chosen at start-up, and `port/shim/audio_folio.c` implements the
three 3DO Audio folio calls the game's sound code uses (`LoadSample`,
`AttachSample`, `StartInstrument`) on top of it.  Samples are the game's own
AIFF files, loaded from the disc tree.

```powershell
$env:SF_AUDIO_WAV="$PWD\native.wav"
$env:SF_STARTDEMO="1"
.\build_host\starfighter.exe
```

That renders what the game would have played into a WAV file instead of a
speaker, which is how audio is tested here: the file can be measured for
silence, clipping or content.  The demo produces about four seconds of sound -
laser, missile, thud and engine samples all load and mix.

The capture is written with its header updated on every mix, so it stays valid
even when the port is killed rather than closed.

## Checking it still builds

```powershell
python tools/verify_all.py
```

Clears the object trees, builds both targets from clean, checks the MIPS ELF
against the device sysroot and confirms the packaged core matches the build. It
prints `ALL CHECKS PASSED` or names what failed. Worth running before reporting
a bug, so a stale build cannot waste your time.

## Reference frames

`doc/` holds frames captured from the real game through the emulator harness
(`tools/harness/host_main.c`), which runs a disc for N frames and dumps the
last one - seconds, no hardware needed:

| file | what it shows |
|---|---|
| `screenshot-title.png` | the "starfighter" logo screen |
| `screenshot-menu.png` | main menu, with a ship behind it |
| `screenshot-gameplay.png` | ship in flight, HUD, planet |
| `screenshot-terrain.png` | ship over grass, roads, buildings |
| `screenshot-native-ship.png` | the native renderer's ship |
| `screenshot-native-scene.png` | the native renderer's in-game scene |

These are the comparison targets for renderer work. Judging a renderer by
whether numbers look plausible is how several rounds were wasted; a picture
either matches or it does not.

---

## What is this, in plain language?

The game was written for a 1995 console called the 3DO. That machine has a very
different brain from a modern handheld: a big-endian ARM chip running a
proprietary operating system called *Portfolio*, with graphics drawn by a
custom chip.

The SF3500 is a small Linux handheld with a different CPU, different byte order
and no 3DO operating system at all. Its programs talk to the screen, files and
timers through Linux, not through Portfolio.

So the job splits into two ideas:

* **Path A — pretend to be a 3DO.** A program called an *emulator* fakes the
  whole 1995 console in software, and the original game runs inside it,
  unmodified. Slower, but it needs no changes to the game.
* **Path B — translate the game.** Take the game's own C source and replace the
  3DO-specific parts with equivalent Linux code. Much faster, but every 3DO
  feature the game uses has to be reimplemented and verified.

This repository contains work for both. **Path B is the main effort** and is
what most of the code here is about.

---

## The three projects in this folder

| | What | State |
|---|---|---|
| **A. Emulator** | The `opera` libretro core cross-built for the device | Builds; **untested on hardware** |
| **B. Native port** | Recompile the game's own C against a POSIX shim | Runs the full simulation; renderer partly working |

For the detailed engineering log — every bug, every dead end, what was tried and
why — see **[PORT_STATUS.md](PORT_STATUS.md)**.

---

## What actually works today

Being honest, because this matters more than a feature list:

**Working**
- The **entire game simulation** runs: player input, weapon selection, entity
  updates, ship AI, missiles, collisions, camera, mission setup. Thousands of
  frames per second on a desktop, with no crashes or hangs.
- The **platform shim** (the code that stands in for the 3DO's operating
  system) covers memory, files, item handles, linked lists and the display.
- **Data conversion** from the 3DO's big-endian files to the handheld's
  little-endian format, for several different file types.
- The **cel renderer**: the game's sprites decode and draw correctly. A test
  that renders 48 sprites at once shows planets, a textured sphere, icons and
  terrain — real artwork, not placeholders.
- **Cross-compilation** to the handheld's MIPS processor, and a device package
  for the emulator route.

**Not working yet**
- **Ships and terrain do not draw.** The sprite pipeline underneath them works,
  but the routines that place them in the world are still being written.
- **Audio** is stubbed out (silent).
- **Nothing has been run on real hardware yet.**

So: the engine runs, the graphics pipeline works, and the picture is still
mostly empty. That is the honest status.

### What it looks like

A planet rendered from the game's real sprite data, over a starfield. This is
produced entirely by the port's own code - no placeholder graphics:

![A planet drawn by the port](doc/screenshot-planet.png)

And a test that runs 48 of the game's sprites through the same pipeline, to
prove the decoder handles all of them and not just one:

![48 game sprites decoded](doc/screenshot-sprite-sheet.png)

---

## How to build it

Requires only **Python 3** and the vendored Zig toolchain — no system compiler,
no WSL, no Linux host needed.

```bash
python tools/stage_sources.py     # assemble the game sources + port patches
python tools/build_host.py        # build a desktop version for testing
python tools/build_mips.py        # cross-build for the SF3500 (MIPS)
python tools/build_opera_mips.py  # build the emulator core for the SF3500
python tools/package_port.py      # produce the device install package
```

### Seeing it run

The desktop build is headless (no window) and can save a frame as an image:

```bash
SF_STARTDEMO=1 SF_DUMP=frame ./build_host/starfighter.exe
```

Useful environment switches:

| Variable | Effect |
|---|---|
| `SF_DATA_ROOT` | Where the game data lives |
| `SF_STARTDEMO=1` | Skip the attract sequence, jump straight to the demo |
| `SF_DUMP=name` | Write the displayed frame to `name0.bmp` / `name1.bmp` |
| `SF_TURBO=1` | Disable frame-rate limiting (benchmarking) |
| `SF_FPS=1` | Print frame counts |
| `SF_TRACE=1` | Verbose tracing of what the port is doing |

---

## What is not here (and why)

This repository holds **the port's own code and documentation only**. It does
not include:

| Missing | Why | How to get it |
|---|---|---|
| `sf/` — game data and source | Copyrighted game assets, ~440 MB | The 2024 source release |
| `devkit/` — 3DO SDK | Copyrighted, ~450 MB | The 3DO SDK/Portfolio docs |
| `opera/` — emulator source | Third-party (GPL) | The libretro Opera core |
| `tools/zig-*` | 6 GB compiler | [ziglang.org](https://ziglang.org) |
| build outputs, captures | Reproducible | Rebuild with the commands above |

Publishing the game's data or the SDK would be a copyright problem, and the
toolchain alone is larger than GitHub comfortably stores. The `.gitignore` file
lists exactly what is excluded.

---

## Where things live

```
port/shim/          The translator: 3DO operating-system calls -> Linux
  shim_manual.c       Hand-written implementations (files, memory, display)
  shim.c              GENERATED from the SDK headers - do not edit by hand
  autostubs.c         GENERATED placeholders for things not yet implemented
  asm_armlink.c       The game's linked-list library, rewritten in C
  be_swap.c           Byte-order conversion (1995 big-endian -> modern)
  render.c            The renderer: sprites, stars, planets, plot list
  linktest.c          Unit tests for the linked-list code

tools/              Build scripts, one per target, plus source staging
dist/               Installable packages for the handheld
PORT_STATUS.md      The engineering log, round by round
```

### For non-coders: a few words used in this code

- **Shim** — a thin layer that pretends to be something it isn't. Here: Linux
  pretending to be the 3DO's operating system.
- **Big-endian / little-endian** — two ways of storing a number in memory. The
  3DO uses one, the handheld the other, so every number read from a game file
  has to be flipped. Getting this wrong produces garbage graphics rather than
  an obvious error.
- **Cel** — the 3DO's word for a sprite: a small image with a position.
- **Plot list** — the list of sprites to draw *this* frame, built first and
  drawn afterwards. It is sorted back-to-front so nearer things cover further
  ones.
- **Stub** — a do-nothing placeholder for a function that hasn't been
  implemented yet. Many stubs remain.

---

## Licence and provenance

The port code in this repository was written for this project. The original
game remains the property of its authors and is not distributed here.
