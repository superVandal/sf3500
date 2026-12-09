# Star Fighter 3000 → SF3500 — port status

## Milestone 1: original 3DO build reproduced ✅

`python tools/build3do.py` compiles all 56 translation units with the 1994
Norcroft toolchain from `devkit/` and links `build3do/Star3000`
(239,640 bytes, big-endian ARM AIF + modbin).

Shipped reference binary: `sf/SF3000/Star3000` (246,136 bytes).
AIF headers match structurally; sizes differ ~2.6% (SDK patch level + the
compat shim below).

This proves: the released source is complete, the SDK/libs it needs are
present, and we have a reproducible baseline to diff against.

### Build fixes required (all captured in `tools/build3do.py`)

| Issue | Cause | Fix |
|---|---|---|
| `<string.h>`/`<stdlib.h>` type disagreements | `-i` only affects quoted includes; angle includes hit ARM's own headers | `-J<include/3do>` (replaces default path) |
| `languages [3] []` | invalid C, 1995 compiler extension | `char *languages[3]` |
| `Boolean` undeclared | Mac-era typedef, not in 3DO SDK | `boolean` |
| big/little endian object clash | `-bigend` missing from the MPW makefile's flags | added |
| `OpenGraphics`/`CloseGraphics` undefined | `displayutils.lib` is not shipped by DevKit | `port/compat3do.c` wraps `CreateBasicDisplay`/`DeleteBasicDisplay` |
| `NewPtr`/`FreePtr` undefined | DataStream libs are Mac-era and bypass the `umemory.h` macros | `port/compat3do.c` maps to `Malloc`/`Free` |

Source overlays: `SF3000/SFlib` base, then `StarUpdates/NEWLIBS`, then
`StarUpdates2/NEWLIBS` (later wins), staged into `build3do/src/`.

## Source inventory

- 55 source units: ~2.3 MB C across 42 `.c`, plus **26 `.s` files (~330 KB ARM assembly)**
- Largest asm: `Plot_Land.s` 65 KB, `Plot_Graphic.s` 63 KB, `SF_ARMCell.s` 50 KB,
  `SF_ARMLink.s` 27 KB, `Maths_Stuff.s` 18 KB
- Assets in repo: 1504 `.cel`, 3219 `.data`, 16 `.aifc`, Cinepak streams
- Linked against: Lib3DO, graphics, input, audio, music, filesystem, codec,
  operamath, clib, swi + DataStream (`DS.lib`, `DataAcq.lib`, `Subscriber.lib`)

The assembly is entirely the software 3D rasteriser / cel plotter. It is the
single biggest risk to a native port.

## Target: SF3500

- MIPS32r2, little-endian, hard-float, dual ~1.2 GHz, Linux
- 854x480 panel, rotated stock display driver; `/dev/dis` + framebuffer, no OpenGL
- Audio via ALSA; input via `cubevol` shared memory at `/tmp/joy_key`
- libretro cores loaded by `picoarch`; ports are `roms/ports/<name>.sh`
- Toolchain: `game-de-it/sf3000` release `sf3000_toolchain_v0.1`
  (`mipsel-buildroot-linux-gnu`, hard-float)
- Firmware: TreeFrogUI (hijacks stock autorun; never replaces boot files)

## Two candidate strategies

### A. Emulator core (fast path)
Build the existing libretro **Opera** 3DO core for mipsel and ship it as a
`.so` in `cubegm/cores/`. No source port at all; the original ISO runs.
- Risk: interpreter-only 3DO emulation on 1.2 GHz MIPS may not reach full speed.
- Cheap to test: one cross-build, then the user runs it on the device.
- Verdict: **do this first to get a performance datapoint.**

### B. Native source port (the "real" port)
Replace Portfolio/Lib3DO with a Linux shim and compile the game C for MIPS.
- Game C (~2.3 MB) is mostly portable; `int`/pointer 32-bit, fixed point, no FPU use.
- 330 KB of ARM assembly must be either transliterated to C or run under a
  small ARM interpreter.
- 3DO is **big-endian**; target is **little-endian** — asset loaders and any
  `union`/pointer punning need auditing.
- Verdict: months, and the asm is the long pole.

## Track A: emulator core — BUILT ✅

`build_opera/opera_libretro.so` — 898 KB, MIPS32r2 LE, glibc <= 2.17,
FP ABI FPXX(5), exports `retro_*`.

```
python tools/build_opera_mips.py     # ~60 files, no make required
python tools/package_port.py         # -> dist/starfighter/
```

Why not the official toolchain: the `sf3000_toolchain_v0.1` SDK is **Linux
x86-64 only** (no `.exe`), and WSL is blocked in this sandbox. The build uses
**Zig 0.17.1** as a cross-compiler instead, driving `zig cc` directly over the
source list parsed from `Makefile.common` (the core's Makefile assumes a POSIX
shell that does not exist here).

ABI details that matter and are pinned in the script:

| Item | Value | Why |
|---|---|---|
| Target | `mipsel-linux-gnueabihf.2.17` | device libc is 2.20; default zig emitted GLIBC_2.34 refs that would not load |
| `-mfpxx` | on compile **and link** | device libc is FP ABI 5 (FPXX); the link step re-emits `.MIPS.abiflags` |
| `-s`, `-DTHREADED_DSP` | | size; core default |

Known residual risk: `.MIPS.abiflags.flags1` is `0x1` (odd-spreg allowed) vs
libc's `0x0`. Only affects single-precision FP *argument* passing into libc.
Test on device before chasing.

## Track B: native port — host build works ✅

Correction to the earlier estimate: the game links against **12** assembly
files, not 26 (the other `.s` files in the repo are duplicates in
`SFlib copy/` and the update overlays). Those 12 files are
**~3,656 ARM instructions**, 118 exported symbols, **62 of them called from C**.
See `analysis/asm_inventory.txt`.

Size ranking: `Plot_Graphic.s` 1018 instrs, `Plot_Land.s` 926, `SF_ARMCell.s`
524, `Maths_Stuff.s` 290, `SF_ARMLink.s` 192, `Smoke_Plot.s` 191,
`Collision.s` 154, and six files under 110 each. That is a realistic
transliteration job, not a hand-wave.

### Host build

```
python tools/build_host.py      # compile 44/44, then link
python tools/gen_stubs.py       # regenerate link stubs from the undefined list
```

The real 3DO SDK headers are reused on a host compiler. Two things make that
work (`port/host_prelude.h`):

| Problem | Fix |
|---|---|
| `__swi(KERNELSWI+0)` etc. are ARM-only attributes | `#define __swi(x)` and friends to nothing |
| DataStream types (`SubsQueue`, `SubsChannel`) vanish | define `__CC_NORCROFT`, which the SDK headers gate real definitions on |
| 1995 code is K&R (implicit int) | `-std=gnu89` |

Result: **44/44 C files compile** and the whole program links
(`build_host/starfighter.exe`, 405 KB) against generated stubs.

### Remaining symbol split (`analysis/host_undefined.txt`, 228 total)

| Category | Count | Meaning |
|---|---|---|
| SDK functions | 108 | implement in the POSIX shim |
| asm exports | 83 | transliterate or stub |
| globals/data | ~37 | some are asm-provided data (`ships`, `camera`, `mission`) — the asm owns global state the C writes into, so those must move to C |

`DrawCels` is called only 7 times from C — the heavy cel/land plotting lives in
the `.s` files, which is exactly where the porting cost sits.

### Shim layer (round 3)

The shim is **generated from the SDK headers, not hand-written**, so every
definition carries the authentic 3DO prototype and a mismatch is a compile
error, not a runtime corruption:

```
python tools/gen_shim.py    # port/shim/shim.c  + defined.txt
python tools/gen_stubs.py   # port/shim/autostubs.c
python tools/build_host.py  # compile 47/47 + link
```

| File | Role |
|---|---|
| `port/shim/shim.c` | **generated** — 110 definitions with real signatures, bodies still `return 0` |
| `port/shim/shim_manual.c` | **hand-written** — memory (`Malloc`/`Free`), a real 8192-slot Item table, and the block-file I/O the asset loader needs |
| `port/shim/defined.txt` | what the generator emitted, so stubs don't collide |
| `port/shim/manual.txt` | names replaced by hand implementations |
| `port/shim/selftest.c` | standalone check of the hand-written layer against a real asset |

Current state: 105 generated + 15 hand-written + 13 function stubs + 99 data
stubs; binary links at 47/47 translation units.

### Block file I/O (round 4)

`load_fileat()` in `SF_Access.c` is the single gate for every asset, and it
only needs five calls: `OpenBlockFile`, `CreateBlockFileIOReq`,
`AsynchReadBlockFile`, `WaitReadDoneBlockFile`, `CloseBlockFile`. They are
implemented synchronously — the async split exists for CD seek latency, and a
plain `fread` into the caller's buffer is observationally identical.

Verified with `port/shim/selftest.c` against a real asset:

```
open ok: size=24 blocksize=2048 device=1
first 8: 7f 80 81 82 9b 9c 9d 9e
item handle=1 lookup=...
after delete lookup=0000000000000000
```

**Bug worth remembering:** `fseek(f, 0, SEEK_END)` returned 0 because the
SDK's `stdio.h` never defines `SEEK_*`, and C89 turns an undeclared identifier
into `0` — i.e. `SEEK_SET`. File sizes silently read as 0. The shim now defines
the constants explicitly. Expect more of this class of bug in 1995 code:
silent implicit-int fallbacks, not errors.

### Bring-up: from entry point to font loading (round 5)

`main()` now gets through `game_initialise()` up to font loading. Each step
needed one more piece of the platform:

| Step | What it needed |
|---|---|
| `KernelBase->kb_CurrentTask->t.n_Item` (line 1 of game_initialise) | `port/shim/shim_kernel.c`: static `KernelBase` + boot `Task`, set by an ELF-style constructor |
| `OpenGraphics(screen,2)` | `CreateBasicDisplay` builds a real `ScreenContext`: 2 screens, Bitmap items with genuine 320x240x16 pixel memory |
| `cel_initialise()` | `AllocMem`/`FreeMem` are **macros** for `AllocMemFromMemLists`/`FreeMemToMemLists`, not functions — implementing those made it allocate its 1024 CCBs successfully |
| Asset paths | `$boot/SF_Resources/...` mapped to `$SF_DATA_ROOT` (default `sf/`) in `OpenBlockFile` |

Diagnostics: set `SF_TRACE=1` for a trace of kernel init, display creation,
every allocation and every file open.

Current stopping point: `font_loadin()` calls `LoadFont()`, which is still a
stub returning 0, so `game_initialise()` calls `game_end()` and exits cleanly.
No asset has been read yet — the file layer is proven but not yet exercised by
the game itself.

### First real asset reads (round 6)

`LoadFont` now opens the actual font file, and the game gets past
`game_initialise()` into `load_gamedata()`:

```
TRACE LoadFont($boot/SF_Resources/Fonts/Message)
TRACE open C:\...\sf\SF_Resources/Fonts/Message      <- read OK
TRACE open C:\...\sf\SF_Resources/Cosine             <- fails
TRACE open C:\...\sf\SF_Resources/Config             <- fails
```

**Bug worth remembering (second of the family):** no SDK header declares
`getenv()`, so C89 implied `int getenv()` — truncating the 64-bit pointer on a
host and crashing the first time it was dereferenced. Explicit prototype added.
Every undeclared libc call in this codebase is a latent 32-bit truncation.

### Two blockers found, both archive-layout related

| Problem | Cause |
|---|---|
| `Cosine`, `Config` fail to load | the released asset tree puts them under `Data/`, but the game requests them at the `SF_Resources/` root — the disc layout differs from the archive layout |
| Text paths contain the **executable path** | `languages[language_id]` indexes out of bounds because `language_id` comes from the config file that failed to load |

Both are the same root cause: the config never loads, so everything downstream
of it (language, controls, defaults) is uninitialised.

Next step is a basename-resolution fallback in `OpenBlockFile`: if the exact
path does not exist, locate the file by name anywhere under the resource root
and cache the result. That fixes `Config`, `Cosine` and the rest of the root
files without touching the game.

### Asset resolution (round 7)

Implemented as a **build-time asset index** rather than runtime traversal:

```
python tools/gen_asset_index.py    # port/shim/asset_index.h, 439 entries
```

`tools/gen_asset_index.py` walks `sf/SF_Resources` and bakes every relative
path into a C table. `OpenBlockFile` tries the mapped path first; on a miss it
looks the basename up in the index and caches the hit. Two reasons this beats
`opendir`: `dirent.h` collides with the SDK's own 32-bit `size_t` (the SDK
ships its own `stddef.h`, so the conflict cannot be worked around by include
order), and a static table behaves identically on the MIPS device with no
filesystem assumptions.

Matching is **case-insensitive**, because the 3DO filesystem was: the game asks
for `Config` and the archive has `Data/CONFIG`.

Result — the load sequence now succeeds:

```
Fonts/Message            OK
Data/Cosine              OK   (resolved by index)
Data/Tangent             OK
Palettes/Monochrome.pal  OK
Data/CONFIG              OK
Text/English/Game        OK
-> access violation
```

Seven asset loads where there were none two rounds ago. The crash now happens
immediately *after* the Game text loads (2201 bytes, well inside the game's
4096-byte buffer, so not an overflow), i.e. in the text parsing that follows.

### The varargs ABI bug (round 8) — the big one

`devkit/include/3do/varargs.h` defines:

```c
typedef char *va_list;
#define va_start(list,va_list) list = (char *)&(va_list) + sizeof(va_list)
```

That is a hand-rolled stack walk assuming the ARM/Norcroft convention where
variadic arguments sit contiguously after the last named parameter. On a modern
ABI they live in registers and a different layout, so the walk reads whatever
happens to follow — for `load_fileat(buf, "%s%s/Game", root, lang)` it produced
`Text/English/Game` as `C:\...\starfighter.exe/Game`: the *second* `%s` read a
`char*` that was really the program path.

Single-argument calls appeared to work; two-argument calls silently corrupted.
That is why the asset paths looked plausible but wrong for three rounds.

Fix: `varargs.h` now uses `__builtin_va_list` / `__builtin_va_start` when
`SF_HOST_BUILD` is defined, leaving the original for the real ARM build. Two
missing semicolons that the old macro had masked surfaced immediately after
(`SF_Access.c`, `SF_Music.c`).

Also fixed this round: `AsynchReadBlockFile` now zero-fills a short read
instead of failing. A CD block device always returns a whole block, and
`load_fileat` deliberately reads a full block past EOF and copies only the
remainder — so every file whose size is not a block multiple was failing to
load.

### Where it stands

```
Data/CONFIG        OK
Text/English/Game  OK
Text/English/Menu  OK
Text/English/Title OK
Video/StarLogo     opened -> crash (Cinepak intro)
```

The game initialises, loads its configuration and all three language text
files, and reaches `game_intro()`, which wants the movie player. That subsystem
is still stubbed, so the next crash is expected rather than mysterious.

### Reaching the main sequence (round 9)

Three more pieces landed:

| Piece | Why |
|---|---|
| `SF_NO_VIDEO` guard in `video_play()` | the Cinepak/DataStream player is not implemented; the caller ignores the return value, so reporting "finished" is exactly what a skipped movie does |
| `LoadImage` returns a real 320x240x16 buffer | `load_backdrop()` assigned NULL and `screen_base()` dereferenced it |
| **stub classifier fix** | assembly exports were being emitted as *data* arrays |

That last one was the serious bug. `gen_stubs.py` only consulted the SDK headers
to decide function-vs-data, but assembly symbols like `arm_celinitialisecreation`
are declared in the *game's* headers. They became `unsigned char sym[8192]`, so
calling one jumped into zeroed memory. The generator now parses `EXPORT` lines
from the `.s` files and checks which are called from C: **68 function stubs,
41 data stubs** instead of roughly the reverse.

Progress through `main()`:

```
game_initialise()          OK
load_gamedata(CONFIGURE)   OK
control_setupfromconfigure OK
game_intro()               OK   (movies skipped, backdrop blank, fades no-op)
pyramid_initialisegame()   OK
arm_celinitialisecreation  OK
font_initialise()          <- crash
```

Next: `font_initialise()` builds the text cels that every menu label draws
through, so `CreateTextCel` and the `SetTextCel*` family are the next shim
layer — and unlike everything so far they cannot be no-ops, because the game
reads back the metrics it sets.

### Gameplay code running (round 10)

The text-cel layer is implemented for real: `CreateTextCel` allocates a
`TextCel` **and** a genuine `CCB` (the game links them by `ccb_NextPtr`
immediately), and size lives in the CCB where the real library keeps it, so
`GetTextCelSize()` returns what the menu layout set.

That was the last thing between the game and its own logic. It now runs:

```
font_initialise()    OK
control_startgame(0) OK
-> war.c ship setup
```

Output is now game code rather than shim tracing:

```
Adding ship in war.c with no performance block - type is 0
Adding ship in war.c with no performance block - type is 4
Adding ship in war.c with no performance block - type is -7
```

It loops there, cycling garbage ship types, because no mission has actually
loaded — `start_bonus_crystal_adder`/`war_add_ship` are iterating structures
that were never populated. The mission data path runs through the assembly
rasteriser and cel engine, which are still stubs.

**Milestone:** the port now executes the game's own gameplay code. Everything
from here is rendering and asset decoding, not bring-up.

### The ABI wall (round 11)

The gameplay loop is fed garbage:

```
DBG war: special=335544320 demo=1 x=-26
Adding ship in war.c with no performance block - type is 0
... loops forever over garbage ship types
```

`mission` is a real zeroed global (`Star3000.c:128`), so those values were
written — and `special_ships = 0x14000000` is `20 << 24`, a byte-shifted field.
That is the signature of a **struct layout mismatch**, not uninitialised memory.

The 3DO build ran `armcc` with `-zps1 -za1 -zpj1 -zpm1 -zpz1` (packing
pragmas) on a 32-bit target. A 64-bit host differs in two ways that both shift
field offsets:

1. **Pointers are 8 bytes, not 4.** Any pointer inside `mission_data` or the
   structures it contains pushes every later field out of place.
2. **Packing.** The original explicitly packed; the host build uses natural
   alignment.

This is a *fundamental* boundary, not a bug: binary asset structures written by
a 32-bit packed ABI cannot be read by a 64-bit naturally-aligned one. Two ways
forward:

- **Recompile the host build as 32-bit** (`x86-windows-gnu`). Tested: all 48
  files compile, link fails only on `_CreateThread` and `_FillRect` (Win32 name
  collisions in the 32-bit CRT/GDI).
- **Match packing explicitly** with `#pragma pack` / compile-time
  `offsetof` asserts against the on-disc layout. This is the more correct fix
  and the one that will also apply to the MIPS target, which is 32-bit but
  still needs the packing rules.

Until this is resolved, anything loaded from binary asset files will be
misinterpreted. Text and simple files are already fine (they parse correctly);
the structured data is not.

### Reproducibility + MIPS target (round 12)

The port's source changes used to live only in `build3do/src`, which is a
generated tree — so they were lost on every restage. All of them now live in
`tools/stage_sources.py` as explicit, checked replacements that **raise if a
pattern stops matching** rather than silently drifting.

```
python tools/stage_sources.py     # base + overlays + compile fixes + port patches
python tools/build_host.py        # 64-bit host reference build
python tools/build_mips.py        # MIPS32r2 device build
```

Staging also normalises CRLF to LF, so patches and diffs are deterministic.

**MIPS target working:** `build_mips/starfighter` — 792 KB, ELF32
little-endian, machine MIPS, built with `zig cc` targeting
`mipsel-linux-gnueabihf.2.17` with `-mfpxx`, matching the device libc. All 48
translation units compile and link.

Worth noting: on MIPS `sizeof(void*) == 4`, which is what the 3DO structures
were written for, so the device build is *closer* to the original ABI than the
64-bit host build. Packing rules are still required, but the pointer-width half
of the layout problem disappears on target.

**A real correctness bug found by the MIPS link:** `FillRect` and `CreateThread`
are 3DO APIs whose names collide with Win32 functions. On the 64-bit Windows
host the linker had silently bound them to user32/kernel32 with the wrong
prototypes — the build "worked" while calling the wrong functions. The MIPS link
refused, which is how it surfaced. Both are now implemented in the shim, so
neither platform can bind them by accident.

## Round 13: it is packing, not pointer width

With FillRect/CreateThread implemented the 32-bit host build finally linked,
which let me test the pointer-width hypothesis directly. It behaves
identically - same garbage ship types, same loop. sizeof(void*) was not the
cause. The remaining variable is struct packing: the ARM compiler applied
-zps1 -za1 -zpj1 -zpm1 -zpz1, and matching that (verified with offsetof
assertions against the on-disc layout) is the actual fix.

Also confirmed: no mission file is ever opened before the ship loop runs, so
whatever is in mission was not loaded from disc.

## Consolidation

Root README.md documents both paths, build commands, and an explicit
what-does-not-work list. Three artifacts are green:

| Artifact | Size | State |
|---|---|---|
| build_host/starfighter.exe | 428 KB | links, runs to gameplay init |
| build_mips/starfighter | 792 KB | ELF32 LE MIPS, links |
| dist/starfighter/opera_libretro.so | 898 KB | mipsel, untested on hardware |

## Round 14: the root cause is byte order (proven)

The struct size matched the file exactly (`sizeof(mission_data) == 4924` ==
`Miss_1` size), which ruled padding out. Then the value gave it away:

```
special_ships = 0x14000000 == 20 << 24
```

That is **20 with its bytes reversed**. The 3DO is big-endian; the host is
little-endian; every multi-byte field in every loaded structure is
byte-swapped.

Proof: byte-swapping `Missions/D/Miss_1` made the ship loop disappear entirely
and the game advanced into cel loading. The root cause is confirmed, not
theorised.

**Why a blanket swap is not the fix:** `mission_data` also contains `char`
arrays (`location`, `planettype`, `variation`…). Swapping every 32-bit word
reverses those too — `planettype` became `"capS"`, and the game then failed
looking for `Cels/capS.32`. The fix must be *type-aware*: convert only
integer/pointer fields, driven by the struct definitions.

## Round 16: mission pipeline complete, hit the assembly boundary

`planet_data` is converted the same way (4 longs, 4 chars, 1 long). Verified:
`planet_info.space_mission` reads **1** after conversion, so the space-mission
branch is taken correctly.

The whole mission load now completes in the order the game intends:

```
Missions/D/Miss_1  ->  Maps/Space/Blank/P_Map  ->  Cels/Space.32
-> Graphics/Space  ->  Info/Space.info  ->  Animations/Space.anim
```

Two findings from tracing further:

1. The game runs the **demo flight** (`game_demo`), not the menu, immediately
   after the intro. That is why mission files appear so early.
2. `control_startmission()` -> `war_addmissionships()` -> `add_ship()`, which is
   an **assembly** function stubbed to return 0. The caller then dereferences
   the NULL ship and crashes.

That is the assembly boundary, reached honestly: the data layer, the loader, the
text/config/mission parsing and the boot sequence are all working. What stops it
now is the ship-list management that lives in the `.s` files
(`armlink_initialise`, `armlink_addtolist`, `armlink_sorttolist`, `add_ship`,
`armzsort_*`).

Those are conceptually simple — a fixed-record linked list and a z-sorted plot
list — and are the right next transliteration target, well before the rasteriser.

## Round 17: armlink implemented, through setup_tables, into cel loading

`port/shim/asm_armlink.c` now implements the 11 linked-list / zsort assembly
routines in C: `armlink_initialise`, `addtolist`, `sorttolist`, `resortlist`,
`deleteitem`, `suspenditem`, `releaseitem`, `armzsort_create`,
`armzsort_initialise`, `armzsort_add`, `armcol_collisioncheck`.

The pool layout is `{ linked_list info; record items[MAX]; }` — a 12-byte header
then fixed-size records with `{prev,next,status}` and status 0=free, 1=active,
2=end sentinel.

Two bugs found by running it:

1. **Self-cycle.** `sorttolist` did not unlink the record from the chain before
   re-inserting. When the record was also the list head, it set `h->next = h`
   and every later traversal span forever. Fixed by unlinking first.
2. **`graphics_data` byte order.** It is `long[19000]` of big-endian words used
   as a pointer-offset table (`(graphics_data[0])>>2`). Unconverted, those
   offsets were wild and `setup_tables()` crashed. Now converted wholesale on
   load (`sf_swap_buffer`).

Also fixed in the generators: the 32-bit host target decorates C symbols with a
leading underscore, so `gen_shim.py`/`gen_stubs.py` now normalise `_Name` to
`Name` or every symbol looks like it has no prototype.

Progress through the demo path:

```
load_missionfile   OK
control_startmission (20 ships added, both loops)
setup_tables       OK
load_gamecels      -> opens Cels/Game.Space, then crashes (cel parsing)
```

Workflow note: `build3do/src` is generated. Debug prints added there are wiped
by the next `stage_sources.py` run; instrumentation must go through
`PORT_PATCHES` or be re-applied after staging.

## Round 16: the core actually runs — host harness + CUE path fix

The device is still the missing half, so the next best thing was built here:
a minimal libretro frontend that runs the same core on the build host.

```
python tools/build_opera_host.py                 # -> build_host_opera/opera_test.exe
python tools/build_opera_host.py --threaded --out opera_test_threaded.exe
build_host_opera/opera_test.exe <disc.cue|iso> 600 frame.ppm
python tools/ppm2png.py frame.ppm frame.png
```

Result with a synthetic disc: the core loads, boots the built-in Opera Boot
ROM, renders 320x240 at ~300 fps on one host core, and survives 3000 frames
(~10 s) in both the plain and threaded-DSP builds. The dumped frame is the
Opera Boot splash, i.e. CPU + MADAM + VDLP all produced pixels:

![boot](test/frame2.png)

### Found by that harness: CUE images were opened against the CWD

`retro_cdimage_open_cue()` handed each CUE `FILE` entry to `fopen` verbatim.
A relative name therefore resolved against the process working directory,
not against the `.cue`. On the device that is fatal: the launcher does
`.cue`+`.bin` dump would fail with `Failed to open CUE image file` - the most

Fixed in `retro_cdimage.c`: `cue_resolve_relative()` joins a relative `FILE`
name to the CUE's own directory (absolute names and Windows drive letters are
left alone). Verified by running the harness from the repo root against
`test/disc.cue`, which references `disc.bin` in `test/`.

### Also verified

- Threaded DSP + SWI HLE (the exact settings the port seeds) run 3000 frames
  with no hang and a small speed gain on the host.
- `OPERA_PERF` logging works end to end: `OPERA_PERF 5.0s 296.1 fps core
  3.38 ms/frame`.

## Round 18: into the demo frame loop

`load_gamecels` turned out to be a plain file load into `cel_quad.cel_game`
(44 KB buffer, 43 KB file) — no parsing, so the crash after it was elsewhere.

Tracing the first frame of `game_demo`:

```
armzsort_initialise        OK
update_frame:
  ...player input/weapon...
  update_bonus_crystal_adder / smoke / laser / bit / explosion   OK
  ground_update            OK  (see below)
  ship_control(players_ship) OK
  -> crashes later in update_frame
```

**`ground_update()` needed `scan_poly_map`.** That assembly routine walks
`poly_map` around the player and writes nearby object refs into a caller buffer
terminated by -1. Stubbed to `return 0`, it left the buffer untouched and the
caller's `while (*found >= 0)` walked uninitialised memory. It now writes the
-1 terminator: safe, and correct for space missions, but ground objects will be
missing from ground missions until it is properly transcribed.

**`graphics_data` byte order** (found last round, completed here): the blob is
`long[19000]` used as a pointer-offset table. Converting it wholesale on load
is what let `setup_tables()` complete.

Both builds green: host 50/50 linked, MIPS 50/50 (813 KB).

## Round 19: through the ship loop, into weapon control

The ship list walks correctly (records 0-2 active, status 1, chained), and the
per-ship switch processes types 1 (`SMALL_SHIP`), 2 (`BIG_SHIP`) and 6
(`WEAPON = type 96+n`). The crash is inside `weapon_control()` for a weapon of
type **101** (`96+5`).

That is the next wall: the weapon control routines (`air_to_air_control`,
`mega_bomb_control`, `mine_control`, `wing_pod_control`) spawn projectiles
through the laser/entity lists and the assembly helpers that go with them.

## Round 17: footprint, ELF layout and UB checks

Three device-relevant properties are now measured rather than assumed:

| Property | Result | Why it matters |
|---|---|---|
| Memory | 6.7 MB working set, 28.6 MB private commit (host harness, 60k frames) | no RAM pressure on a handheld |
| `PT_LOAD` alignment | `0x10000`, byte-identical policy to the device's `libc-2.20.so` / `ld-2.20.so` | a kernel with 16 KB+ pages can map it |
| Undefined behaviour | UBSan build, 900 frames, plain and threaded: **0 runtime errors** | catches the misaligned `*(uint32_t*)` class of bug that would SIGBUS on MIPS before it reaches the device |

The device build remains the only way to prove speed, but it can no longer
fail on layout, versions or memory.

`run.sh` now also records the machine in `run.log` (uname, CPU model,
MemTotal, governor, current frequency), so the first report from the handheld
carries its real CPU identity instead of marketing text.

## Round 20: the simulation frame completes; rendering is the wall

The whole update path now runs to completion:

```
armzsort_initialise        OK
update_frame(0)            OK
  player input/weapon      OK
  bonus/smoke/laser/bit    OK
  explosion                OK
  ground_update            OK
  ship_control(player)     OK
  ship list walk (types 1,2,6) OK
  weapon_control -> air_to_air_control, missiles move, smoke OK
  collision_update         OK
  comet block              OK (skipped, comet_rate=0)
status_updatestatus()      OK
message_update()           OK
draw_frame(0)              <- crashes
```

That is the first time a complete simulation tick has executed.

To get here: `air_to_air_control` needed a NULL-target guard (a weapon can be
spawned without a resolved target when the targeting helper is stubbed; the
original assumed it was always valid), and `armcol_collisioncheck` is still a
no-op stub.

**The armlink implementation is now unit-tested**, not just "it seems to work".
`port/shim/linktest.c` verifies: no cycles, ascending order after
`sorttolist`, deletion and free-list reuse, suspend/release, and NULL when the
pool is full. All pass. That matters because the game mutates the ship list
*while iterating it* (missile launches insert mid-walk).

At this point `DrawCels` and the rasteriser are the only thing between the port
and a first frame.

## Round 21: draw_frame -> draw_land — the renderer is the wall

`draw_frame` traces cleanly through its camera work — `ship_size`/clip lookup,
the CAMERA_TRACKING branch, camera position, engine zoom — and then dies in:

```
DBG df: calling draw_land
```

`draw_land()` (`Draw_Land.c`) is the plotting entry: it drives `Plot_Land.s`
and `Plot_Graphic.s`, the two largest assembly files (926 and 1018 instructions
respectively). That is now the only thing left between the port and a first
frame.

The camera graph also taught me something about my own instrumentation: my first
checkpoint sat inside the CAMERA_NORMAL branch, which a tracking camera never
executes, so "no output" initially looked like an earlier crash. Checking which
branch is actually live matters more than adding more prints.

## Round 18: a real 3DO game boots under the core

The devkit turned out to contain both halves needed to make a bootable disc:

* `devkit/bin/tools/win/3dt.exe pack <dir> -o disc.iso --unsigned`
* `devkit/takeme/System/` - the Portfolio 2.5 OS the boot ROM loads
  (`system/kernel/boot_code`, folios, devices, ...)

So the released Star Fighter 3000 source was rebuilt into `LaunchMe`, packed
with its `SF_Resources` and the OS, and run:

```
3dt.exe pack test/stardisc -o test/star_os.iso --unsigned --volume-label STARFIGHTER
build_host_opera/opera_test.exe test/star_os.iso 3600 star.ppm
```

opera-boot reports the volume, the OS tag, kernel AIF sizes and hands off;
Portfolio runs (Sherry 24.225, FileSystem, graphics, audio, eventbroker), the
disc mounts, and LaunchMe starts. Two frames from that run - the title screen
and the 3D staging scene 60 s later:

![Star Fighter title](test/starlos.png)
![Star Fighter scene](test/starlos2.png)

### What it measures

| Configuration | Real game (Star Fighter) | BIOS idle |
|---|---|---|
| plain | 120-155 fps (host) | ~300 fps |
| threaded DSP | **173-179 fps (+20%)** | ~310 fps |

That validates the port's seeded `opera_dsp_threaded = enabled` on real content,
not just on the boot screen: the DSP really is a fifth of the frame here.

### UBSan on real content

1800 frames of the game under UBSan found **no alignment, bounds or invalid
access reports** - only two deliberate wraparounds in the DSP emulator
(`opera_dsp.c:724` shifts a negative immediate, `opera_dsp.c:1209` multiplies
DSP words that overflow). Both are the arithmetic the emulator means to
perform, so the MIPS build now compiles with `-fwrapv`: -O3 can no longer
assume that UB away. That is the one codegen risk this test surfaced, and it
is closed.

The alignment result is the important one: the graphics/CEL path that Captain
has no evidence behind it.

Rough device expectation from the host numbers (x86-64 at several GHz vs an
in-order 74Kc at ~1.2 GHz, ~4-6x): **20-30 fps** for a game like this, i.e.
playable but not 60. Only the panel can confirm it.

## Round 19: scripted input, reproducible discs, LTO ruled out

The harness now scripts the pad (START at frames 400/900/1400, A at
1800/2400), so a disc can be driven past its title screen. Star Fighter keeps
rendering through its intro into the 3D staging scene:

![Star Fighter staging](test/g6000.png)

Frame cost on the host across that sequence: 122-138 fps (8.1-7.2 ms/frame),
versus ~300 fps for the idle BIOS - i.e. real content is about twice the cost
of the boot screen, which is the number the 20-30 fps device estimate is
based on.

Disc creation is now one command, so the test rig is reproducible:

```
python tools/pack_3do_disc.py test/stardisc -o test/star.iso --label STARFIGHTER
build_host_opera/opera_test.exe test/star.iso 1800 frame.ppm
```

It stages `devkit/takeme/System` (the Portfolio OS opera-boot loads), calls
`3dt pack --unsigned`, and removes the staging afterwards. Verified end to
end: fresh image, `opera-boot: boot 00018000`, Sherry starts.

LTO is not available: `zig cc -flto` fails at link time in this toolchain
(`libclang_rt`/zigc object mismatch), so the MIPS build stays a normal -O3
compile with `-fwrapv`.

## Round 20: where the frame actually goes

`retro_run` now samples the three phases of a frame and reports their shares
in `OPERA_PERF`:

```
OPERA_PERF 5.0s  100.1 fps  core 9.99 ms/frame (100% of wall)  [arm 38% cel 22% vdlp 40%]
```

Measured on the real game (Star Fighter, host x86-64, 2400 frames):

| Phase | Share | What it is |
|---|---|---|
| `arm` | **38%** | the ARM60 interpreter (`opera_arm_execute`) |
| `cel` | **22%** | MADAM's sprite/CEL engine (`opera_madam_cel_tick`) |
| `vdlp` | **40%** | per-scanline video rendering (`opera_vdlp_process_line`) |

So the emulator is graphics-bound, not CPU-bound: 62% of a frame is CEL +
VDLP against 38% CPU. That kills the idea of a cheap core-side frame skip (it
would not touch VDLP inside the emulation loop) and tells us that a slow
device needs renderer work first, not interpreter work.

Timing is sampled every 8th scanline, because `clock_gettime` is a syscall on
some hosts: at 3 calls x 240 lines the instrumentation alone cost 14 ms/frame
here (140 -> 45 fps). At 1-in-8 it costs ~2 ms on this host, and should be
microseconds on the device where `clock_gettime` is a vDSO call. Shares are
unaffected because all three phases are sampled alike.

Also re-measured `-O3` against `-O2` on real content: 143-147 fps vs 137-143,
so the shipped `-O3` is worth about 3-5%.

## Round 21: the split was misleading - VDLP is not the cost

Round 20 measured "vdlp 40%", but that bucket was everything inside
`opera_3do_internal_frame`: clock push, timer queue, vblank counter, VDLP
line rendering and XBUS. Splitting it further gives the real picture (2400
frames, real game, host):

```
OPERA_PERF 5.0s  113.4 fps  core 8.81 ms/frame  [arm 48% cel 28% line 2% clk 22%]
```

| Phase | Share |
|---|---|
| `arm` ARM60 interpreter | **47-48%** |
| `cel` MADAM sprite engine | **27-29%** |
| `clk` clock / timer / vblank / xbus | **21-24%** |
| `line` VDLP per-scanline pixel work | **2%** |

So per-pixel video rendering is 2% of a frame, not 40%. The earlier figure
was the emulation bookkeeping around it. Consequences:

- Pixel-level VDLP optimisation is pointless. That was tested too: hoisting
  the CLUT pointers and background colour out of the inner loop (with
  `-fno-strict-aliasing` the compiler must otherwise reload them per pixel)
  measured inside the run-to-run noise - five runs each, min 9.08 s vs
  9.56 s CPU for 1200 frames - so the change was reverted rather than
  shipped unmeasured.
- The interpreter is the top target if the handheld is short on speed,
  followed by the CEL engine. Both are real algorithmic work, not flag
  twiddling.

The build is also deterministic: rebuilding the same tree reproduces
`opera_libretro.so` byte for byte (sha256 `839fa0f6...` before this round's
instrumentation change).

## Round 22: complete frames execute

The linked-list implementation was rewritten rather than patched again. The
original assembly keeps *every* record in one chain (active then free, ending
at a status==2 sentinel) and splices records in and out of it; one mistake and
the chain wanders into another pool — which is exactly what was happening
(observed chain addresses jumping from `0x00D8xxxx` to `0x004Bxxxx`).

The new version keeps the same observable shape (active chain always ends at
the sentinel, so callers' `while (status==1)` loops terminate) but splits the
bookkeeping: a record is either on the active chain or on a private free list,
never both, and the sentinel is never allocatable. `linktest.c` passes.

Result — the game now executes **complete frames**:

```
FRAMES 1   update ok   ship walk done   collision done   draw ok
FRAMES 2   ...
FRAMES 3   ...
```

That is update *and* draw, frame after frame, in the demo flight.

### Not yet stable, not yet fast

- **Flaky.** 3 of 4 runs reached frame 3; the fourth died in frame 1. Classic
  uninitialised-memory signature (a debug `printf` changes the stack layout and
  the failure moves). Needs a poison-fill allocator or compiler warnings to
  pin down.
- **Slow.** Fewer than 10 frames in 10 seconds. Since the renderer is still
  stubbed, something is blocking rather than computing — the prime suspect is
  `controlpad_debounce()` at the end of the loop waiting for input that never
  arrives.

Both are now the next concrete problems, and neither is architectural.

## Round 22: how much guest code, and what it costs

The perf line now also counts executed ARM instructions, which separates
"runs a lot of code" from "runs code slowly":

```
OPERA_PERF 5.0s  126.2 fps  core 7.92 ms/frame  [arm 47% cel 29% line 2% clk 22%]  57 kInstr/frame 12.0 ns/instr
```

57k instructions/frame is only about a quarter of the 208k cycles a 12.5 MHz
ARM60 has per 60 Hz frame - the title/intro sequence spends most of its time
waiting on vblank and CD, not executing. At ~12 ns per instruction on a
multi-GHz host, one emulated instruction costs roughly 50 cycles: an
interpreter with room to improve, but any change has to beat the +/-8%
run-to-run noise measured last round before it is worth carrying.

This instrumentation now ships in the device build (one increment per
executed instruction, ~0.05 ms/frame at 1.2 GHz - negligible), so the
handheld's log will show whether it is executing many instructions slowly or
few instructions quickly.

## Round 23: flakiness explained, slowness is a hang

**Flakiness = uninitialised automatic variables.** Adding
`-ftrivial-auto-var-init=pattern` to the host build made every run identical:
no crashes, all runs stable. That is now part of the host build, so this class
of bug can no longer hide behind stack layout.

**"Slowness" is a hang, not slow code.** With millisecond timing around every
section of the demo loop (`TOP`, `UPD`, `DRW`, `SCR`, `STS`, `MSG`, `TEX`,
`KPD`), every section measures **0 ms**, and the first two iterations complete
in 10-25 ms each. Yet only two iterations finish in five seconds at 93% CPU.

So the game runs several frames quickly and then jams *inside a later
iteration* - a long or infinite loop that only appears once the simulation
state evolves (a missile launch, a ship death, an entity spawn). Not a
performance problem.

Frame counting now lives in the shim (`armzsort_initialise`, `SF_FPS=1`)
rather than in temporary prints, so it survives restaging.

## Round 24: the hang was the z-sort bucket table

The hang was found with iteration guards rather than prints: `armzsort_add`'s
bucket walk was cycling (the guard fired 34,549 times).

Cause: `armzsort_initialise` reset the slot arena pointer but **never cleared
the 128 bucket heads**. Each frame reused the same slot memory while the
buckets still held last frame's pointers, so new entries linked into stale
slots; once two buckets aliased one slot the walk cycled forever. Clearing the
table per frame fixes it.

Result:

```
python tools/build_host.py
SF_FPS=1 ./build_host/starfighter.exe
-> 54,010 frames in 10 s  (~5,400 fps, no vsync)
```

The full demo simulation now runs stably at roughly **90x real-time** on the
host. Rendering is still stubbed, so this is simulation throughput, not
rendering throughput - but it means the game logic, entity management,
collision, weapons and camera all run continuously without crashing or hanging.

Note: there is no frame pacing yet. `WaitVBL` returns immediately, so the
device build will need it to sleep to 60 Hz (with an env switch for turbo).

## Round 25: frame capture, and a bug that would have broken rendering

Added `DisplayScreen` (the per-frame present boundary) with a BMP writer:

```
SF_DUMP=frame.bmp ./build_host/starfighter.exe
-> DUMP wrote frame.bmp (320x240), 230,454 bytes, valid 24-bit BMP
```

The first captured frame is entirely black - correct, since `draw_land`'s
plotting is still stubbed.

Getting there exposed a real bug: **`CreateBlockFileIOReq` returned a
hardcoded handle of 1**, and `load_fileat` calls `DeleteIOReq()` (a macro for
`DeleteItem`) on it. Since the shim's item table starts at 1, that call deleted
the *screen bitmap* item - the buffer pointer became NULL and every screen
write would have gone nowhere. This would have broken rendering even after the
rasteriser was implemented, and it is invisible until you look at a frame.

Fixed by allocating a real item (and `CreateThread` likewise, which had the
same defect).

## Round 26: renderer begins; the real blocker is the setup chain

Started `port/shim/render.c` with the fixed-point camera rotation (matching
`rotate_node_x_y_z_camera`'s 32-bit wrapping arithmetic) and a C
`plot_space_stars`.

Two findings:

1. **The plot assembly cannot be ported piecemeal.** Routines like
   `rotate_node_x_y_z_camera` return three values in r0-r2 and are called only
   from other assembly, so no C function can slot in underneath them. Each
   routine has to move together with its callers - the renderer is a unit, not
   a set of functions.

2. **The tables it needs are initialised by assembly that is still stubbed.**
   `perspective_table`, `star_data` and `camera_rotations` are never assigned
   by any C code; `setup_rotations()` (assembly) fills them. Until that setup
   chain is ported, the C star plotter has nothing to read and draws nothing.

So the renderer order is: port `setup_rotations` and the table setup first,
then the plot routines.

Also fixed the build pipeline's main source of wasted rounds: the symbol list
was regenerated from each failed link, so implementing anything made the next
generation *shorter* and wiped earlier definitions. Symbols now accumulate
monotonically in `analysis/all_symbols.txt`, and the generator only ever adds.

Both targets build: host 51/51, MIPS 51/51 (821 KB). Frame dump still works.

## Round 28: first real rendered frame (starfield)

Two bugs, both mine, both found by printing the values rather than guessing:

1. **Unsigned shift.** `sf_rot_camera` accumulated in `unsigned long`, so the
   final `>>12` was a *logical* shift: every negative coordinate became a huge
   positive one (`r = 1016008` for an input of 0). The assembly uses `asr`
   (arithmetic). Accumulate with 32-bit wrapping, then shift as signed.

2. **`arm_random()` was a stub returning 0.** Every star therefore received
   identical "random" coordinates and the whole field collapsed onto one pixel.
   Implemented as an LCG. This affects far more than stars - planets, ground
   object placement, mission generation and scores all use it, so it was
   silently degrading every random element of the game.

With both fixed, `plot_space_stars` renders a genuine starfield from the game's
own star table, camera matrix and perspective table: **82 distinct star pixels**
across the screen (see `staronly.png`).

Still black at present time: the stars are drawn into the current bitmap but the
`DisplayScreen` capture shows black, so the drawing and display buffers are not
the same buffer at that moment. That is the next thing to resolve - the renderer
itself now demonstrably works.

Both targets build: host 51/51, MIPS 51/51 (828 KB).

## Round 29: the starfield reaches the presented frame

The "drawing buffer is not the presented buffer" theory was wrong - and the
marker pixel proved it. Writing a known white pixel at (10,10) alongside the
stars showed it surviving to the present call, so nothing was clearing and the
buffers were correct all along.

The real fault was the frame-capture gate: it counted *every* renderer call,
including the opening frames where nothing is plotted yet, so the capture fired
before the first star ever appeared. Gating on frames that actually plotted
something fixed it.

`frame0.png` / `frame1.png` now show the starfield in the presented frame:
black plus the star colour, no marker, both buffers.

Both targets build: host 51/51, MIPS 51/51 (829 KB).

### What is still stubbed in the renderer

Only the starfield is ported. Sky, planets, land, ships, sprites, smoke, lasers
and the cel engine are still assembly stubs. The demo currently renders stars on
black.

## Round 30: cel engine core

Implemented `DrawCels` and the CCB blitter in `render.c`. CCB layout and flag
values come from the SDK's `graphics_ccb.h`; the blitter handles the common
case - an unrotated, unscaled cel at an absolute position, either 16-bit direct
or 8-bit through a PLUT (index 0 transparent).

Verified independently of the not-yet-ported cel *creation* path with a
synthetic 16x16 red cel (`SF_CELTEST=1`): the blit lands at (40,40) in the
presented frame. That separates "the blitter works" from "nothing creates cels
yet", which is exactly the kind of ambiguity that cost rounds earlier.

Not implemented yet: rotation/scaling (`ccb_HDX/HDY/VDX/VDY`), delta-chained
source pointers, and the cel creation routines (`arm_addgamecel`,
`arm_addmonocel`, SF_ARMCell.s).

Both targets build: host 51/51, MIPS 51/51 (834 KB).

## Round 31: cel creation (`arm_addgamecel`)

Ported the routine that builds a CCB for one of the game's built-in sprite
types. The `cel_celdata` control block it reads matches the assembly's field
offsets exactly (`plotlist` at 36, `shade` at 40, `cel_game` at 64), which
confirmed the struct was understood rather than guessed.

Also fixed the blitter's coordinate interpretation: CCB positions are **16.16
fixed point**, so `ccb_XPos >> 16` is the pixel position. My earlier synthetic
cel test had been passing a plain pixel coordinate.

Two infrastructure fixes worth keeping:

- `build_host.py` now prints the linker's own message when a link fails with
  *zero* unresolved symbols. A duplicate-symbol failure previously reported
  only "link failed; 0 distinct unresolved symbols", which says nothing.
- The symbol list is monotonic, so symbols implemented in C still appear in it;
  each must be listed in `manual.txt` or the stub generator emits a duplicate
  definition. That is how `sf_render_frames` broke the link.

**Not yet reachable:** `plot_planets()` is still an assembly stub, so nothing
calls `arm_addgamecel` yet. The cel list itself is allocated in C
(`SF_Celutils.c`), with flags but without `ccb_Width`/`ccb_Height` - those still
need to be derived from the sprite data before the blitter can size a cel.

Both targets build: host 51/51, MIPS 51/51 (835 KB).

## Round 32: plot_planets live, and the sprite table is wrong

`plot_planets` is now C, reusing the working rotation/projection. Traces show
sprite refs 14 and 15 (the two planets) actually being requested, so the path
`plot_planets -> arm_addgamecel -> DrawCels` is live end to end.

Two problems surfaced:

1. **A crash during mission load.** Implementing `DrawCels` meant the menu/font
   code started calling it for real, with text cels that have no pixel source.
   Guards on width/height/source fixed it.

2. **`cel_game`'s sprite offset table contains garbage.** `arm_addgamecel`
   computes `offset = ((long*)cel_game)[sprite]` and gets values like
   135200768 and -737673216 - not byte offsets. So the base pointer is not
   what the assembly expects. Cel creation is now refused rather than faulting
   (`ADDGAMECEL bad offset`), so the port runs, but nothing is drawn from it.

That base is populated by the cel-loading path (`cel_quad.cel_game = cel_game`),
so the next job is to find what should fill `cel_game` and why it is wrong.

Both targets build: host 51/51, MIPS 51/51 (839 KB).

## Round 33: the game cel files are big-endian

The garbage sprite offsets were byte order, not a bad pointer. `135200768` is
`0x080F0000`, and byte-swapped that is `3848` - a perfectly valid offset into
the 45 KB `Cels/Game.Space` file. The cel data is 3DO big-endian.

`sf_fix_gamecels()` now converts it after loading: entry 0 of the offset table
gives the table size in bytes, the table entries are swapped, then each
sprite's PIXC and flags words. Result:

```
CELCONV: converted 40 sprite entries (table 160 bytes)
```

Cel creation now succeeds for valid sprite numbers instead of being refused.

Two guards were needed: callers pass `sprite = -1` (no graphic), and the index
must be bounded against the converted table size.

**One regression to chase:** the game now sits in menus instead of reaching the
demo loop, so `plot_planets` never runs and the frame traces are absent. This
appeared once `DrawCels` started doing real work during menu/font setup, so the
flow through the front-end is the thing to look at.

Both targets build: host 51/51, MIPS 51/51 (841 KB).

## Round 34: the front-end stalls on the high-score screen

Traced the regression precisely:

- `draw_frame` is **never called** - the game never enters the mission/demo loop.
- `menuswitch_update` runs and its timer counts down correctly (2048 -> 0).
- Exactly **one** `menuswitch_next` happens: `disp=2 (DISPLAY_HISCORES), counter=0`.
- After that, the hiscores screen never advances back to the menu, so the demo
  counter never reaches 4 and `game_demo()` is never reached.

The hiscores screen calls `cel_rendercharactermap(1)`, which drives
`arm_addgamecel` with sprites 7 and 9 - the same cel path changed this round.
So the most likely cause is that the screen's timer/update is not running, or
that `cel_rendercharactermap` is no longer reaching its switch condition.

Both targets build: host 51/51, MIPS 51/51 (841 KB).

## Round 35: it was not a regression - it is the attract sequence

Last round I reported that the front-end "stalls" on the high-score screen.
That was wrong, and the longer run disproved it:

```
DBG24 next disp=2 counter=0
DBG24 next disp=1 counter=1
DBG24 next disp=2 counter=1
...
next: 10 calls in 280 s
```

`menuswitch_update` is called every iteration, the timer counts down, the
screen alternates menu <-> high scores, and `demo_counter` increments. Nothing
is stuck.

What is true is that the front-end runs at roughly **40 iterations/second**, so
one `MENUSWITCH_TIMEOUT` cycle (2048 frames) takes ~50 s, and the four cycles
needed before `game_demo()` takes minutes. Earlier rounds reached the demo
quickly only because the menu path did almost no work then - now that `DrawCels`
really draws, each menu frame costs more.

So: the port is following the game's own attract sequence, slowly. The demo is
reachable but takes minutes of wall clock, which is impractical for iteration.

Practical fix to consider next: make the attract sequence skippable (a headless
switch that jumps straight to `game_demo()`), rather than waiting four minutes
for every rendering test.

Both targets build after a clean restage: host 51/51, MIPS 51/51 (841 KB).

## Round 36: SF_STARTDEMO, and a fast iteration loop

Added `SF_STARTDEMO=1`, which forces the attract sequence's timer to expire so
the demo is reached immediately instead of after four ~50-second cycles. It is
a headless testing aid, clearly marked as such in the patched source.

Before/after:

```
without:  no draw_frame in 280 s
with:     4,481 star plots in 10 s
```

That turns every rendering test from a multi-minute wait into a few seconds,
which matters for the remaining renderer work.

`plot_planets` now demonstrably runs in the demo loop:

```
PLOT_PLANETS called
PLANET in=14052,-8424,-5140  r=14103,-8307,-5192
PLANET in=8852,-13788,-3980  r=8936,-13710,-4065
```

Both planets have `r[1] < 8192`, i.e. behind the camera, so they are correctly
culled for this view. Planet rendering is therefore wired but not yet observed
on screen - it needs a camera angle that faces them.

Both targets build: host 51/51, MIPS 51/51 (841 KB).

## Round 37: cel path reaches DrawCels; cel sizing is the last unknown

Added `SF_PLANETTEST`, which puts a planet dead ahead so it survives the cull
regardless of camera. That confirmed the chain works up to the blit:

```
PLANET in=0,16384,0  r=-100,16384,100
CEL 14 pixc=00800080 flags=3fae5300 src=0065B78C
      words=c4070000 02c68b00 00000030 01c18802
PLANET ref=14 scr=-1,0 cels=1
```

A real CCB is created from the real sprite data. But nothing is drawn, because
`ccb_Width`/`ccb_Height` are zero: the game's temporary CCBs never set them,
relying on the 3DO's cel engine to derive size from the cel data header.

That header is not the simple `(height << 16) | width` packing I assumed
(`0xC4070000` would give a nonsense width). The coded-cel header format needs
to be worked out properly before software blitting can size a cel.

So the remaining gap is narrow and specific: **how a 3DO coded cel encodes its
dimensions**.

Both targets build: host 51/51, MIPS 51/51 (841 KB).

## Round 38: cels render (pixels still undecoded)

The sizing question had a simpler answer than a header decoder: `PLANET_SIZE`
(48) is the game's own on-screen planet size, declared in Plot_Graphic.s. The
software blitter needs `ccb_Width`/`ccb_Height`; the 3DO cel engine does not.
Setting them from the game's own constant makes the cel draw:

```
frame0.bmp  colours 2 -> 287
```

The result is two rectangular blocks of colour noise plus the starfield. The
blocks are the planets, in the right place, at the right size - drawn from real
sprite data through the real cel chain.

**Why the pixels are noise:** 3DO coded cels are run-length encoded per line.
The blitter currently treats the source as a plain array of 8-bit palette
indices, so it reads run headers as pixels. The image is exactly what that
prediction looks like, which confirms the diagnosis.

Next step is therefore a coded-cel line decoder (run header distributing a
palette index across a span, with transparency). That is a bounded, well
specified piece of work rather than an open question.

Both targets build: host 51/51, MIPS 51/51 (841 KB).

## Round 39: coded-cel format - raw data captured

Confirmed the CCB flags for a planet cel: `0x3fae5300` sets both `CCB_LDPLUT`
(bit 23, has a palette) and `CCB_CCBPRE` (bit 22, has a preamble). So the cel
carries its own preamble and a PLUT, and the pixel stream after them is coded.

Raw source bytes for sprite 14 were captured (`analysis/dump39.txt`):

```
000007c4 008bc602 30000000 0288c101 001c10b0 c3400708 ...
```

The run-length structure is visible in the data but the exact header bit layout
is not documented in the headers shipped with the SDK, and guessing at it from
bytes would risk another round of plausible-but-wrong decoding. This needs a
proper reference for the 3DO coded-cel line format before implementing.

Both targets build clean after restaging: host 51/51, MIPS 51/51 (842 KB).

### State of the renderer

| piece | state |
|---|---|
| camera matrix / projection | working, verified |
| starfield | renders |
| cel blitter (uncoded, 16-bit) | verified with synthetic cel |
| cel creation / big-endian conversion | working, verified |
| cel sizing | solved via PLANET_SIZE |
| coded-cel pixel decoding | **not implemented** |
| ship/land plotters | not ported |

## Round 40: the coded-cel format is "bit packed"

`form3do.h` in the SDK documents the image control chunk, including the
compression field:

```
u8 comptype;   /* compression type; 0 => uncompressed
                *                   1 = Cel bit packed   */
```

So a coded cel is a **bit-packed** stream, not the per-line run-length encoding I
had assumed. That is why reading it as palette indices produced noise: the data
is a variable-length bit code, and the decoder has to walk it bit by bit.

The 3DO bit-packed format encodes a span as (count, palette index) pairs packed
into a bitstream, with the count occupying a variable number of bits. Writing
that decoder requires the exact bit layout from the hardware description; it is
a well-defined, bounded job but not one to guess at.

Both targets build clean: host 51/51, MIPS 51/51 (842 KB).

## Round 41: frame pacing, and a pipeline bug fixed

**No reference for the bit-packed layout.** The SDK headers name the format
("Cel bit packed") but do not specify its bit layout, and the bundled Opera's
SPORT emulation (`opera_sport.c`) is a 270-line partial stub that does not
decode cels either. So the decoder was not attempted this round rather than
guessed at.

**Frame pacing delivered instead.** `screen_update()` waits on `WaitVBLDefer`,
not `WaitVBL` - pacing in the wrong function would have looked like it worked
and done nothing. Pacing now sleeps to ~60 Hz there:

```
before: ~5,400 fps free-running, CPU-bound
after:  CPU over 3 s = 0.00 (sleeping between frames)
```

`SF_TURBO=1` disables pacing for benchmarking. This is device-critical: without
it the handheld would run the simulation at hundreds of times real time and
flatten the battery.

**A pipeline bug worth recording.** The shim regeneration silently produced
*zero* definitions because a stale `port/shim/defined.txt` filtered everything
out, leaving a link with 87 unresolved symbols. Deleting it restored generation
(87 definitions across 15 headers). The generators depend on state files that
can go stale; when generated output suddenly collapses to nothing, check those
files before suspecting the generator.

Both targets build: host 51/51, MIPS 51/51 (842 KB).

## Round 42: packed-cel format found, but the frame path regressed

**Found the authoritative format.** The 3DO SDK docs are online
([The Cel Engine](https://ext.3dodev.com/3DO/Portfolio_2.5/OnLineDoc/DevDocs.backup/ppgfldr/ggsfldr/gpgfldr/3gpga.html))
and ScummVM implements a decoder
([cel_3do.cpp](https://raw.githubusercontent.com/scummvm/scummvm/1216d4ad8857f69a0d991263e9c41b434a226ae2/image/cel_3do.cpp)).
A packed cel row is:

```
row: u16be length, then lead bytes:
  lead>>6 == 0  end of row
  lead>>6 == 1  copy (lead&0x3f)+1 RGB555 pixels
  lead>>6 == 2  (lead&0x3f)+1 black pixels
  lead>>6 == 3  repeat next RGB555 pixel (lead&0x3f)+1 times
```

`sf_blit_ccb_packed()` implements exactly that, gated behind `SF_RLE`.

**But the frame path regressed.** With the decoder enabled the game hangs
(suspected runaway row length from an unexpected source offset); with it gated
off, the build is green but the frame capture no longer produces a file at all.
So the runtime state is worse than it was at round 41, and I have not isolated
which change caused it: candidates are the packed branch, the sourceptr
fallback (`src -= 64`), or the shim regeneration done earlier this round.

That must be the first thing next round: restore the known-good frame capture
before anything else.

Both targets still build: host 51/51, MIPS 51/51 (845 KB).

## Round 43-44: frame path restored; the cels are not 16-bit packed

**Regression fixed.** `SF_STARTDEMO` was setting the demo counter but leaving
`demo_or_credits` at 0, so the game entered `game_missionstart()` - the mission
briefing, which waits for a keypress - instead of `game_demo()`. Forcing
`demo_or_credits = 1` restores the fast path:

```
SF_STARTDEMO=1 -> 190 frames in 6 s
```

The capture works again and the scene is coherent: starfield plus a 48x48
planet cel at the centre (`frame0.png`, 146 colours).

**The planet's pixels are not 16-bit packed.** The raw data settles the layout:

```
data+0  : 10 00 14 20 1c 80 20 a0 28 c0 31 00
          -> 0x1000 0x1420 0x1c80 0x20a0 0x28c0 0x3100 : a 16-bit palette ramp
data+64 : 00 00 0b c4 00 af ...
```

So the 64-byte PLUT prefix is correct, but the pixel stream at +64 starts with
`0x0000`, which under the 16-bit packed row format is an *empty* first row -
every row decodes empty, which is exactly the blank planet seen with `SF_RLE`.

Conclusion: these cels use one of the 3DO's **coded 8-bit** pixel formats, not
the 16-bit packed format ScummVM implements. The coded formats are a different
encoding and need their own decoder.

Both targets build: host 51/51, MIPS 51/51 (847 KB).

## Round 45: the real packed format, and a decoder that nearly works

The SDK documents packed cel source data precisely
([Creating Cel Source Data](https://ext.3dodev.com/3DO/Portfolio_2.5/OnLineDoc/DevDocs.backup/ppgfldr/ggsfldr/gpgfldr/5gpgd.html)).
Each row begins on a word boundary:

- word 0 holds, in **bits 25-16, a 10-bit offset** to the next row (minus 2);
  bits 15-0 are the first bytes of the packet stream
- packets are **bit-packed MSB-first**: `01` literal, `11` repeat,
  `10` transparent, `00` EOL; each carries a 6-bit count+1, then pixel data

That is nothing like the 16-bit length word I had assumed. Implemented as
`sf_blit_ccb_coded()`.

Result with `SF_RLE=1`: the planet went from **unstructured noise (146 colours)
to structured horizontal bands (31 colours)**. The packets are decoding, but the
image is wrong - so the remaining fault is in row advancement or pixel indexing,
not in the packet grammar.

Default behaviour (no `SF_RLE`) is unchanged: the planet draws as a noise block.

Both targets build: host 51/51, MIPS 51/51 (847 KB).

## Round 46: parameter sweep; row advancement is the defect

Made the coded decoder's two uncertain inputs sweepable - bits per pixel
(`SF_BPP`) and an extra PLUT offset (`SF_PLUTOFF`) - and swept them:

```
bpp=6 off=1  colours 36
bpp=6 off=0  colours 34
bpp=8 off=1  colours 58
bpp=5 off=0  colours 22
```

None produces a recognisable planet. All combinations render as a **small
cluster of coloured pixels** occupying only a few rows, not a 48x48 sphere.

That symptom is diagnostic: the packets decode (pixels appear, colours vary),
but every row lands at nearly the same place, so the 10-bit row offset is not
being read correctly. Either it is not at bits 25-16 for this cel, or the
source pointer is not at a row boundary.

Default behaviour is unchanged and nothing regressed.

Both targets build: host 51/51, MIPS 51/51 (847 KB).

## Round 47: cel format still unresolved; delivery path verified

**Offline decoder probe.** Dumped 4 KB of sprite-14 data (`cel14.bin`) and ran
the packet grammar in Python so hypotheses could be tested without rebuilds.
No combination produces an image:

```
10bit@25-16 bpp=8: rows=5  filled=80/2304
10bit@25-16 bpp=6: rows=5  filled=79/2304
8bit@31-24  bpp=8: rows=23 filled=38/2304
```

A self-consistent row-chain search found only an 11-row chain with an
inconsistent pitch (404, 68, 68, 68, 131, 3, 3 ...). Neither documented offset
interpretation survives contact with this data, which means an assumption
earlier in the chain (sprite offset, PLUT size, or bpp) is wrong, not just the
row field.

Ten rounds have now gone into this format without a correct image. That is
worth stating plainly.

**Delivery path verified instead.** The emulator route is complete and
consistent:

```
build_opera_mips.py -> opera_libretro.so (878,912 bytes)
package_port.py     -> dist/starfighter/ (880,026 bytes)
                       config.json, run.sh, opera_libretro.so
Install: copy the 'starfighter' folder to <SD>/roms/ports/
```

That bundle is ready to test on the SF3500 and has been for many rounds.

## Round 48: ground truth for the cel chain

Worked from the file itself rather than through the game. `Cels/Game.Space` is
43,112 bytes; its first words are ascending offsets starting at 672, i.e. a
**168-entry table** (672 bytes) - matching what the runtime conversion reports
now that the earlier stale build is gone.

Sprite 14 (the planet reference) lives at file offset **6516**, length **1604**:

```
w0  00800080   PIXC
w1  3fae5300   flags (LDPLUT | CCBPRE | PACKED ...)
w2  .. w17     64-byte PLUT: 1000 1420 1c80 20a0 28c0 3100 3920 4140 ...
w18 00000bc4   pixel data begins
```

So three assumptions are now confirmed by data rather than inference: the
64-byte PLUT, the pixel data offset (word 18), and the sprite table layout.

**What does not fit:** 1604 - 72 = 1532 bytes of pixel data. Raw 16-bit for a
48x48 cel would need 4608 bytes, so it must be compressed - but no row-offset
interpretation (8-bit or 10-bit, MSB or LSB bit order, 5/6/8 bpp) yields
anywhere near 48 coherent rows; the best is 8, and the walk jumps past the end
of the sprite.

Rendered as raw 16-bit at candidate widths it is noise, so that is not the
answer either.

Conclusion: the packet grammar is documented and implemented, but the **row
framing** in this data does not follow the documented offset rule. Next step is
to look for the row boundaries empirically inside the 1532 bytes (e.g. words
with bits 31-26 clear recurring at a constant pitch) instead of trusting the
offset field.

Both targets build: host 51/51, MIPS 51/51 (848 KB).

## Round 49: backdrop blit, and the deferred-rendering rule

Implemented `CopyVRAMPages` and `SetVRAMPages` (both were stubs, so every
screen stayed black no matter what the renderer did). `screen_base()` paints
the menu backdrop with the first and clears the frame with the second.

That immediately exposed an architectural mistake of mine:

```
draw_frame(0);          <- I was drawing stars straight into the bitmap here
screen_base(S_FLASH);   <- this now clears the frame
screen_update(...);     <- DrawCels happens here
```

The stars disappeared. The planet survived. The difference is that the planet
goes through the cel list and is drawn by `DrawCels` during `screen_update`,
*after* the clear - while my starfield wrote pixels immediately and was wiped.

**That is the correct model**: on the 3DO, `draw_frame` only *builds a plot
list*; nothing is rasterised until the cel engine runs at `screen_update`. So
the ported renderer must add cels to the list, not write pixels directly. My
starfield needs rewriting in that shape.

This also explains why earlier frame captures showed stars on black: the clear
was a stub, so stale pixels accumulated. The "working" starfield was partly an
artifact of a missing API.

Both targets build: host 51/51, MIPS 51/51 (849 KB).

## Round 50: stars through the plot list (architecture fixed)

Rewrote `plot_space_stars` to **emit cels** instead of writing pixels. Each star
appends a 1x1 CCB to the game's own plot list (`cel_quad.plotlist`), which
`DrawCels` rasterises during `screen_update` - after the frame clear.

One subtlety cost a cycle: overwriting the whole CCB structure destroyed the
`ccb_NextPtr` links that `cel_initialise` sets up, so only the first cel in the
chain drew (the planet vanished). Preserving `NextPtr` across the overwrite
fixed it.

Result: 152 colours - starfield plus the planet cel, both surviving the
per-frame clear. The scene is now built the way the 3DO builds it.

| element | how it draws now |
|---|---|
| frame clear | `SetVRAMPages` (implemented) |
| backdrop | `CopyVRAMPages` (implemented) |
| stars | cels in the plot list, drawn by `DrawCels` |
| planets/ships | cels via `arm_addgamecel` |

Still wrong: the planet's pixels (coded cel format unresolved), and no ship or
land plotters yet.

Both targets build: host 51/51, MIPS 51/51 (850 KB).

## Round 51: the cel preamble decoded - 6-bit coded, 48 rows

Found a complete reference decoder: the `retro-image` crate's
[cel.rs](https://docs.rs/retro-image/1.0.0/src/retro_image/platform/threedo/cel.rs.html),
whose rules are documented against the SDK.

The mistake was in my reading of the flags. **`CCBPRE` is bit 22
(`0x00400000`), and it is CLEAR in these cels** (`0x3FAE5300`). I had assumed
it was set. That changes everything: without CCBPRE the **preamble leads the
source data**, and word 18 is that preamble, not a row:

```
PRE0 = 0x00000bc4
  bits 0-2  = 4   -> 6 bits per pixel
  bit 4     = 0   -> coded (paletted)
  bits 6-15 = 47  -> 48 rows
```

A 48x48 **6-bit coded** cel - exactly what a planet sprite should be. The row
walk I had been running started at the preamble, so every row was garbage.

**CORRECTION (round 52): the rewrite described above never landed.** The patch
script aborted on an assertion before writing the file, and the round-51 report
claimed success anyway. `sf_blit_ccb_coded` still contains the *old* decoder -
no PRE0 parsing, no bpp table. The PRE0 analysis itself is correct and stands;
only the implementation claim was wrong.

**Status: not implemented.** With `SF_RLE` it faults (row
offsets running past the sprite - the source has no length field to bound
against), and the bound I added still does not produce a frame. It is gated off,
so the default build is stable and the frame capture works (230,454-byte BMP).

Next: give the decoder a correct source length (the next sprite's offset minus
this one's gives it) so out-of-range rows are impossible, then validate that a
planet appears.

Both targets build: host 51/51, MIPS 51/51 (849 KB).

## Round 52: correction and a length bound

Attempted to bound the coded decoder by the sprite's real length (the next
entry in the sprite table minus this one), stashing it in `ccb_PRE1` because
packed cels do not use that field. That work is in place for the CCCB side, but
the decoder signature changes did not line up because **the round-51 rewrite
had never been applied**, so the call site and the definition disagreed.

Both target builds are green and the default path is unchanged and stable
(frame capture works, MIPS 850 KB).

The honest state of the coded decoder:

| item | state |
|---|---|
| PRE0 analysis (6 bpp, coded, 48 rows) | verified from data |
| decoder rewrite to the documented rules | **not applied** |
| sprite-length bound | prepared, not integrated |

## Round 53: the coded cel decoder works - a planet renders

Applied the rewrite for real this time (verified the file contained `pre0`,
`bpp_table` and the new signature before claiming anything), and found a second
fault immediately: `ccb_SourcePtr` was still `data + 512` from a failed
hypothesis three rounds earlier. The verified offset is `data + 64` (after the
32-entry PLUT). With both fixed:

```
24 colours, default path
```

A shaded, circular planet at the centre of the starfield - real 48x48 sprite
data, decoded from the packed 6-bit coded format through the game's own cel
chain. This is the first recognisable game artwork the port has produced.

The two changes that mattered:

1. **PRE0 leads the source data** (CCBPRE is clear): bits 0-2 = 4 -> 6 bpp,
   bit 4 = 0 -> coded, bits 6-15 = 47 -> 48 rows.
2. **The source pointer was wrong** - `data + 512` instead of `data + 64`.

Decoder is now the default (no env gate). Sprite lengths come from the sprite
table (next entry minus this one) and are stashed in `ccb_PRE1` to bound the
row walk.

Both targets build: host 51/51, MIPS 51/51 (849 KB).

## Round 54: decoder validation attempt, and the same lesson again

Added `SF_SHEET` to draw a grid of game sprites through the real decoder, so the
cel path is validated across many sprites and not just the planet.

It reported drawing 48 sprites and produced no visible change. The cause is the
same rule I established in rounds 49-50 and then walked into again: **anything
drawn immediately during `draw_frame` is erased by the frame clear**. The
planet survives because it goes through the plot list; my sprite sheet wrote
straight into the bitmap.

So the sheet needs to emit cels too. Until then, the only sprite proven to
decode correctly is sprite 14 (the planet).

Two real bugs were fixed on the way: `sf_fix_gamecels` already byte-swaps the
sprite headers, so the sheet must not swap them a second time.

Both targets build: host 51/51, MIPS 51/51 (851 KB).

## Round 55: the cel decoder validated across the sprite set

Changed the `SF_SHEET` debug to **queue cels in the plot list** instead of
blitting immediately, so the sheet survives the frame clear. Result: 529
colours and a sheet full of recognisable game artwork.

![Sprite sheet](sprite_sheet.png)

Visible in it: two shaded planets, a **textured sphere with continents and
clouds**, UI icons, a green map/terrain strip, and assorted small shapes. The
6-bit coded packed decoder handles all of them, not just sprite 14 - so the cel
path is validated broadly rather than by a single sample.

This is the first time the port has displayed a representative range of the
game's actual artwork.

Both targets build: host 51/51, MIPS 51/51 (851 KB).

## Round 56: entity plotter scaffolding

Implemented `machine_code_land_plot()` in C plus a z-sort bucket accessor, so the
plot list built by `draw_land()` can be walked from C. The routine runs (traced:
valid `ships_adr`, valid `perspective_table`) and walks the buckets.

Ships still do not appear. Two real bugs were fixed on the way:

1. I guessed `ship_stack` field offsets (index 0 for x_pos, 6 for type) - both
   wrong. The struct begins with a 12-byte `link_header`, and the multi-field
   declarations defeated my regex extraction. Now the file includes
   `SFlib/Ship_Struct.h` and uses `ship->x_pos` / `ship->type` directly, which is
   the same approach that worked for `cel_celdata`.
2. A debug trace had a type error in a ternary (`ship_stack` vs int).

Remaining unknowns before ships can draw: the sprite index derivation
(`graphics_details.graphic_adr`) and whether the projection/cull matches the
original. Neither has been verified against data yet.

Both targets build: host 51/51, MIPS 51/51 (855 KB).

## Round 57: ship sprite index found; camera transform still wrong

Two findings from tracing a real ship:

1. **`graphics_details.graphic_adr` is not a sprite index** (it printed as
   8938744, pointer-like). The **ship type is itself the game sprite number**
   handed to `arm_addgamecel` - type 19 -> sprite 19, a plausible value.

2. **Positions are wide fixed point.** The original subtracts the camera then
   shifts right by 12 before rotating; without that shift the 32-bit
   subtraction overflowed. Now applied.

The traced ship still culls:

```
SHIPCULL type=19 sprite=19 rel=-186260,-50152,-10284
```

`rel[1]` (depth) is negative, so the ship is treated as behind the camera. Two
possible causes: the rotate-by-camera convention differs (inverse matrix, or a
sign flip on some components), or that particular ship really is behind at that
moment.

Next step is to compare against `plot_ship`'s actual transform rather than
guessing which.

Both targets build: host 51/51, MIPS 51/51 (856 KB).

## Round 58: exact ship transform obtained; ships still culled

Read `plot_ship` instead of guessing. Its camera transform is:

```
x' = (x - camx) >> 12
y' = (y - camy) >> 12
z' = (camz - z) >> 12      <-- z is reversed, unlike x and y
```

and its cull is `if (r1 + clip_size>>12) < 0 return;` (ships slightly behind are
still drawn), then `|x| > r4` and `|z| > r4`.

Applied the reversed z and arithmetic shifts. Six traced ships still show
negative depth:

```
type=19 rel=-179860,-50352,16084
type=34 rel= 41835,-143210,15509
type=34 rel=-44206,-139639,15534
```

Tried negating the depth as an experiment; no change, so it was reverted rather
than left in on a hunch.

Since the same `sf_rot_camera` gives correct positive depth for planets, the
remaining difference must be in what is being rotated or in `clip_size`, not in
the rotation itself. Next: verify `clip_size` and check whether ships are
supposed to be added to the plot list with their own rotated coords rather than
being re-rotated by the plotter.

Both targets build: host 51/51, MIPS 51/51 (856 KB).

## Round 68-70: ships are polygon models, not sprites

`sf_draw_one_sprite(n)` (SF_SPRITE=<n>) renders a single game sprite at screen
centre so sprites can be identified by eye. Sprite 19 - the type reported for
the first ship in the plot list - renders as a **planet**.

That settles a wrong assumption I had been building on: the ship `type` indexes
`graphics_details`, not the game cel table that `arm_addgamecel` expects. It
also explains why `graphic_adr` read as 8938744 - far too large to be an index.

Reading `plot_ship` confirms the real mechanism. It never calls
`arm_addgamecel`; instead:

```
ships_data[type] -> graphic_adr      (pointer to the ship's geometry)
bl rotate_graphic                    (rotate that geometry into view)
ldr pc,[plot_style_list + style*4]   (branch to a per-graphic plot routine)
```

So ships are **polygon models** drawn through the polygon pipeline in
`Plot_Graphic.s` / `Plot_Land.s`, not cels at all. The cel path I built and
validated is correct for what it renders - planets, icons, the 48-sprite sheet -
but it cannot draw ships.

Consequence: the renderer's remaining work is the polygon engine, which is the
largest single piece left (~1000 instructions in Plot_Graphic.s alone, plus the
land equivalent). This is a scope fact, not a bug.

The device package was rebuilt and verified in the same round: the emulator core
(878,912 bytes) and `dist/starfighter/` (880,026 bytes total) are current.

## Round 72: sizing the polygon pipeline

Measured the routines ships actually need, from `Plot_Graphic.s`:

| routine | source line | approx. size |
|---|---|---|
| `rotate_graphic` | 802 | ~300 lines |
| `setup_ship_rotations` | 1109 | ~180 lines |
| `plot_graphic_links` | 1984 | **~680 lines** |
| `plot_graphic_style_0..3` | 2670+ | small each |

So roughly **1,200 lines of assembly** stand between the current picture
(starfield + planets) and ships. At the pace of the cel work, that is on the
order of 15-20 rounds, and it is the single largest remaining piece.

`rotate_graphic` itself is understandable: nine movement words describe how the
x, y and z planes move, and per-node bytes say how to shift and add them to a
centre point. The data format is documented in the routine's own header
comment, which is a good sign it can be ported faithfully rather than guessed.

Also finished this round: removed four abandoned experiment switches from
`render.c` (`SF_TRANSPOSE`, `SF_NEGDEPTH`, `SF_CELDUMP`, `SF_CELTEST`) so the
file only contains code that is actually used. Both targets still build.

## Round 73: the device package is verified loadable

Ran `tools/verify_so.py` against the packaged emulator core and it passes on
every check that matters for the handheld:

```
machine   : MIPS  endian=LE  32-bit
abiflags  : isa=32 rev=2  fp_abi=5 (FPXX)   <- matches the SF3500
needed    : libc.so.6, libpthread.so.0
VERSIONS  : every versioned import matches a version node in the sysroot
device libc: defines up to GLIBC_2.19; core needs at most GLIBC_2.17
MISSING   : none - every undefined symbol resolves in the device sysroot
```

So the shared object will load on the device's libc, uses the right floating
point ABI, and has no unresolved dependencies. That removes the most common
reason a cross-built library fails silently on a handheld.

What this does *not* prove: that the emulator runs the game at a playable
speed, or that the launcher and config behave on the TreeFrogUI desktop. Those
need the device.

## Round 80: the polygon wiring is now fully specified

Traced the last unknown: how a plot style reaches the link data.

```
plot_graphic_style_0:
    r0 = graphic_start_adr
    r12 = [r0 + 28]; r12 += r0        ; vector checks
    test_these_vectors
    plot_poly_group_0/1/2 selected by plot_group_mask

plot_poly_group_0:
    r1 = [r0 + 0]                     ; offset to this group's link data
    if (r1 == 0) return               ; no polys in this group
    plot_graphic_links(r0 + r1)
```

So the complete per-ship sequence is now known end to end:

1. `graphic = ships_data[type * 64 + 8]` (the `graphic_adr` field)
2. `graphic_start_adr = graphic`
3. `sf_setup_ship_rotations(ship, move)` -> nine movement words
4. centre point from the ship's projected position
5. `rotate_graphic(move, centre)` -> rotated nodes into
   `graphic_rotated_coords_1`, then `do_perspective` fills
   `graphic_screen_coords_1`
6. `offset = *(long*)graphic`; if non-zero,
   `plot_graphic_links(graphic + offset)`

Every one of those pieces is implemented and individually verified except step
4, the centre point. That is the one thing left before ships can be drawn.

## Round 85: ships ARE being drawn - and then erased

Two findings, both decisive.

**1. The centre point was missing.** When the ships-as-cels body was replaced in
round 81, the code that computes the ship's camera-relative position went with
it, so the centre passed to `rotate_graphic` was zero. Restored, and the
projection immediately produced real values:

```
PERSP count=33 node0=-180116,-49333,15813
LINKFACE depths=-49333,-49333,-51376,-51376
```

**2. The ship world's y axis is inverted relative to the camera.** Every ship
had negative depth, which is why every face was culled. Negating the y
component of the centre (`SF_FLIPY`) makes everything work:

```
LANDPLOT: ships=9 quads=123
```

**123 polygons drawn per frame for nine ships.** The polygon pipeline is
correct end to end.

**...and none of them appear**, because `draw_frame` runs *before*
`screen_base(S_FLASH)` clears the frame. The quads are painted and then wiped -
the exact trap the starfield fell into in rounds 49-50, which the starfield
solved by going through the plot list.

The fix is the same shape: queue the quads during `draw_frame` and paint them in
the present path, after the clear. I started that (a quad queue flushed from
`DisplayScreen`) but ran out of context mid-change and reverted rather than
commit something half-working. The tree is green at the previous commit.

## Round 89: clipping attempted, regression, reverted

Implemented Sutherland-Hodgman clipping against the near plane in
`plot_graphic_links`: faces that straddle the plane are cut and the clipped
outline is re-projected, instead of being discarded.

It made the picture worse. The clipped polygons project to enormous screen
coordinates (clamped at +/-2000) and fill the whole frame with grey.

Why: the ships in this scene sit far off axis. A node at x=-180116 and depth
~49000 projects to a screen x around 7100 with the perspective value at the
clip plane, so every surviving face is a near-degenerate sliver anchored far
outside the screen. Clipping correctly is not enough when the geometry being
clipped is itself being projected from a wrong scale.

Reverted. The tree is green at the previous commit and the picture is back to
the bars/planet/stars from round 87.

The next question is therefore upstream of clipping: why a ship node's x is
-180116 when the ship should be near the centre of its own view. That is the
same "coordinate scale" question that has been open since round 58, and it is
the thing that makes clipping produce nonsense rather than hulls.

## Round 90: the scale is fine - clipping in 3D was the wrong layer

Worked the numbers by hand instead of changing code.

A node at x = -180116 and depth 49000 projects with
`pex[(49000 & ~63) >> 4]` = `pex[3062]` = 393216 / 6124 = 64, giving
`-180116 * 64 >> 16` = **-176**. The trace from round 85 reported exactly
`-174`. So **the projection and the scale are correct**; the ship simply sits
just off the left edge of a 320-wide screen.

The mistake was clipping at depth = 1280 in 3D. A vertex *at* the near plane
projects with `pex[76]` = 2587, i.e. eleven times the normal perspective
factor, so `x * 2587 >> 16` for the same x becomes about **7100**. Clipping in
3D and then projecting the clipped vertex sends it to infinity - which is
exactly the grey wash that made me revert round 89.

The correct order is the other way round:

1. project every vertex, clamping depth to at least the near plane so nothing
   divides by ~zero,
2. clip the resulting **2D** polygon against the screen rectangle
   (+/-160 by +/-120),
3. fill it.

That is standard viewport clipping, and it sidesteps the infinity entirely.

## Rounds 171-186: the emulator port works, and why it is slow

The device-side port is finished and playable-in-principle. What was wrong and
what fixed it:

**Input.** The core initialised every controller port to `RETRO_DEVICE_NONE`, and
`lr_input_poll()` deliberately does nothing for a `NONE` device. A frontend is
supposed to call `retro_set_controller_port_device()` to declare what is
plugged in; picoarch on this device never does. NES cores work because they poll
unconditionally - Opera gated on the device type, saw no controller, and ignored
every button.

The fix is one initialiser: default all eight ports to `RETRO_DEVICE_JOYPAD`.
A frontend that does declare its devices still overrides it, so nothing changes
elsewhere.

Note there are **two copies** of the core source: `opera/` is what the build
compiles, `src/opera-libretro/` is the upstream tree. The first attempt patched
the wrong one and the binary was unchanged - 878,912 bytes before and after.
The tell was that a 32-byte initialiser did not change the file size. After
patching the compiled copy the object contains eight `0x00000001` words and the
`.so` grows to 878,944.

**The intro.** Star Fighter plays a 96 MB video on boot and it cannot be
skipped. Replaced with a 1.9 MB clip, then removed entirely; the first video
(`StarLogo`) plays and the game continues.

**Why it is slow.** The device report written by the launcher:

```
processor  : 0
BogoMIPS   : 589.82        (~1.2 GHz)
cores      = 1
MemTotal   : 173056 kB
```

Single core, ~1.2 GHz, and **no `cpufreq` entries at all** - the clock is fixed,
so the governor setting never had anything to act on. Opera is a portable C
interpreter with no dynamic recompiler, and it reaches 12.7 fps. A 5x speedup
would be needed for 60 fps: interpreter tuning might give 1.3-2x, and only an
ARM-to-MIPS dynarec would reach the target - a very large project for which no
reusable 3DO implementation exists.

So emulation is a working demonstration, not a playable port. The native port
runs the same game logic at ~5,400 fps unpaced because it does not emulate the
ARM at all.

**Transfer.** USB Mode (TreeFrogUI -> Apps) exposes the microSD over MTP, so
files can be pushed without removing the card. MTP cannot overwrite: delete the
target first, then copy.

## Round 104: reference frames without the device

The Opera host harness (`tools/harness/host_main.c`, built by
`tools/build_opera_host.py`) boots a disc, runs N frames, presses buttons on a
script and writes the last frame as a PPM. It had been used only as a smoke
test; it is actually the reference oracle this project has been missing.

```
opera_test.exe test/star_fast.iso 3000 test/ref_3000.ppm
ran 3000 frames, 3000 video callbacks, 18.82s cpu, 159.4 fps
frame written: test/ref_3000.ppm (320x240)
```

Two reference frames are now in `doc/`:

- `screenshot-title.png` - the "starfighter" logo screen (frame 1200)
- `screenshot-menu.png` - the main menu, with **a ship model visible behind it**
  (frame 3000)

That is the first time the real game's polygon rendering could be compared with
the native renderer's output, and it needs no hardware and no card shuffling.
It also means the renderer can now be iterated against a fixed target instead of
against assumptions about what the frame should contain.

The harness caps out at the menu with its current script (A presses are
periodic, and the menu does not take them). To reach gameplay it needs the script
changed to hold A while "PLAY GAME" is highlighted - a small change to
`input_state_cb` in the harness.

## Round 110-112: the ship renderer is correct

The ship was never failing to draw. It was being drawn, into the frame being
dumped, and my checks were wrong in three separate ways - the dump fired before
the polygons were painted, my colour comparison used the wrong RGB565
conversion, and the counters printed inside the loop rather than after it.

With those fixed the measurements agree with the projection arithmetic exactly.
`pex[i]` is `393216 / (2*i)` where `i = depth >> 4`, so the perspective factor
is inversely proportional to depth:

```
depth 2025 -> persp 1585 -> a 550-wide ship is 13 px wide
depth 1000 -> persp 3276 -> 27 px        (measured bounding box: 30x20)
depth  500 -> persp 7021 -> 58 px
```

The measured box at depth 1000 was 30x20 pixels, which is the arithmetic
predicted. Every stage - rotate, project, clip, back-face, fill, flush, dump -
does what it should.

**Why it still looked wrong.** A single face was traced end to end and spans
depth +2025 down to -26: about 2050 units along the view axis. The model is
roughly 550 wide, 2050 long and 260 tall, so its long axis points away from the
camera and the visible cross-section is small. Two more things compound it:

- every face is filled with one flat colour, so a hull reads as a silhouette;
- at close range the 2050-unit length straddles the near plane, so half the ship
  is clipped and it stops growing as the camera approaches.

So the remaining gap to `doc/screenshot-gameplay.png` is orientation, shading and
where the camera sits - not geometry.

## Round 118: what terrain would actually take

Measured the land renderer rather than starting it:

- `Plot_Land.s` is 63 KB of assembly with **137 top-level routines**:
  `fast_rotation`, `calc_table_loop_land` / `_sea`, `landscape_loop`,
  `plot_land_section`, `plot_land_section_2`, `plot_land_section_3`,
  `plot_land_section_flat`, and the height-fixing helpers each one uses.
- The sky is separate again: `arm_plotsky` in `SF_ARMSky.s`.

This is a whole subsystem - height-map projection with near/far plane fixes,
separate land and sea tables, and four section variants - not a missing call the
way the ship groups were. The ship gap turned out to be one loop over
`graphic[0..2]`; terrain has no equivalent shortcut.

So terrain is honestly a multi-month porting job, and it is the main thing
standing between the native renderer and the reference frames in `doc/`.

Also worth recording: the emulator port already draws terrain correctly
(doc/screenshot-terrain.png), because it runs the game's own code. Anyone
wanting to see missions over land on the handheld has that path today.

## Round 124: terrain data model, and the entry conditions

Started the land renderer by reading its entry point rather than a section
routine in isolation.

`machine_code_land_plot` (Plot_Land.s:1240) branches on `space_mission_or_wot`:

```
plot_list_pointer = 127
if (space_mission_or_wot == 1)      ; space mission
    plot_sorted_graphics()
    return                          ; <-- no terrain, ever
else
    full / mid / low / low_low land plotter by land_resolution
```

**That is why this port has never drawn terrain: the demo is a space mission,
so the game itself skips the land path entirely.** The reference frame
`doc/screenshot-terrain.png` came from the Opera harness, which reaches a ground
mission through the menu.

The four plotters nest:

| resolution | draws |
|---|---|
| full | low_res + mid_res + sorted_land_plotter |
| mid | low_res + mid_res |
| low | low_res |
| low_low | graphics only, no land |

So `low_res_sorted_land_plotter` (line 1717) is the base: 15 layers, each drawing
four corner sections plus the edges between them, all through
`plot_land_section_3`.

**The data model, from plot_land_section_3's own header (line 2762):**

```
r0 = node index of the section's top-left corner
r1 = land_x_pos, r2 = land_y_pos

landscape nodes are pre-rotated into rotated_coords: 3 longs per node
grid is 17 x 17 nodes per section
each section is 4096*4 units across
height comes from landscape_heights, 1 unit = 256
a 45 degree incline is 16*4 height units
```

and it culls with two cheap tests before touching a pixel:

```
if (node.y < 8192)        return      ; well behind the camera
if (|node.x| >= node.y + 40960) return ; off the left or right
```

There is deliberately no near-plane clipping: the comment says these sections are
only plotted in the distance, where clipping cannot happen. That is a useful
simplification to inherit rather than redesign.

## Round 125: the terrain chain, and one piece that is already C

Traced who drives the land renderer. `fast_rotation` is exported from
`Plot_Land.s` but no assembly calls it - the caller is C:

```
SFlib/Rotate_Land.c  206 lines
    computes hoz_x/y/z and vert_x/y/z (the rotated grid steps)
    fills quick_height_table via rotate_land_node_from_c()
    picks a resolution from camera altitude:
        > 32 units -> res 1, > 48 -> 2, > 64 -> 3
    calls fast_rotation( &machine_code_vars, res )
```

That matters because **`Rotate_Land.c` is already C** - it does not need porting,
only compiling. Two things currently stop it from doing anything:

1. it is **not staged into the build** - `stage_sources.py` does not list it;
2. `fast_rotation` is an autogenerated stub: `long fast_rotation() { return 0; }`

So the terrain work is:

| step | what | size |
|---|---|---|
| 1 | stage `Rotate_Land.c` | small |
| 2 | implement `fast_rotation` in C (build the node grid) | moderate |
| 3 | implement `plot_land_section_3` in C (draw a section) | moderate |
| 4 | confirm `landscape_heights` is loaded | small |

`landscape_loop`, read last round, is the inner loop of step 2: for each of the
33x33 nodes it takes a height byte, looks up a pre-rotated height delta, adds it
to a base position, and advances the base by the rotated step. Nothing in it is
exotic - it is a height-map walk, and the tables it needs are the ones
`Rotate_Land.c` already computes.

That is a materially smaller job than the "137 routines" figure I quoted from a
label count last night. Most of those labels belong to the mid/full resolution
and sea variants, which are refinements on top of the low-resolution path.

## Round 126: fast_rotation's contract, in full

Checked the build first: `sources()` uses `SRC.rglob("*.c")`, so **every C file
in build3do/src is already compiled, `Rotate_Land.c` included.** And
`Draw_Frame.c:408` calls `rotate_land()` every frame. So the whole terrain setup
runs - it just calls a stub:

```
port/shim/autostubs.c:  long fast_rotation() { return 0; }   /* SDK fn stub */
```

`fast_rotation` documents its own argument layout at Plot_Land.s:32, which is
the specification needed to implement it:

```
r0 = misc_data (word indices below)
r1 = resolution

 0  land x start pos        (0-255 index into landscape_heights)
 1  land y start pos
 2  offset_x
 3  offset_y
 4  offset_z
 5  hoz_x
 6  hoz_y
 7  hoz_z
 8  vert_x
 9  vert_y
10  vert_z
11  land x start pos outer
12  land y start pos outer
13  offset x outer
14  offset y outer
15  offset z outer
...  the same five-word group repeats for outer 2, 3, 4 and 5
```

`landscape_loop` (Plot_Land.s:199) is the inner loop and matches it exactly: per
node, read a height byte at `(y<<8) + x` with both masked to 0-255, look up the
pre-rotated delta in `quick_height_table`, subtract `delta >> 6` from the current
position, store three longs, then advance the position by the horizontal step.
After a row it steps back 32 and adds the vertical step.

So `fast_rotation` is: for each of the outer levels, walk a 33x33 grid of that
form into the node array. No trigonometry - the rotation is done by
`Rotate_Land.c` before the call, which is why the steps are plain vectors.

## Round 127: fast_rotation does two jobs, in this order

Read far enough into `fast_rotation` to see it is not only a node walk. It runs
in two stages, and the first one is a prerequisite for everything after it:

**Stage 1 - rebuild `quick_height_table` (Plot_Land.s:105).**

The table is 256 entries of four longs. `Rotate_Land.c` only fills entry 0 (the
unit height); `fast_rotation` computes the rest:

```
land:  heights 17..255
       entry[17+n] = entry[17+n-1] + base_step      (full step rate)
sea:   heights 0..16
       starts at land level - 4 height units
       each entry advances by half the base step, because
       "change of height at sea level at half the normal step rate"
```

The two are built by separate loops (`calc_table_loop_land`,
`calc_table_loop_sea`) that each emit two entries per iteration.

**Stage 2 - the node grids**, using the argument layout captured last round.

So implementing `fast_rotation` means implementing the table build first. Writing
the node walk against the current table would have used an uninitialised
`quick_height_table[1..255]` - all zero, so every node would have sat at one
height and the terrain would have come out flat, which is exactly the kind of
wrong-but-plausible result that has cost this project rounds before.

I stopped rather than write it blind. The remaining detail to read is the grid
dimensions per outer level, which the low-resolution plotter addresses as
`+1089 (33*33)` for mid and `+289 (17*17)` for low.

## Round 128: the node grid layout, and how levels are skipped

The grids are built into one array, `rotated_coords[3200][3]`, laid out back to
back. Reading the loops gives the order and the sizes:

| level | grid | nodes | base index |
|---|---|---|---|
| high res | 33 x 33 | 1089 | 0 |
| mid res | 17 x 17 | 289 | 1089 |
| outer | smaller again | remainder | 1378 |

which is exactly what the plotter's own comments say (`+1089 (33*33)` for mid,
`+289 (17*17)` for low), so the two agree.

The high-res grid is only built when `land_resolution == 0`. Otherwise its slot
is **skipped by advancing the output pointer**, not by rebuilding:

```
skip_high_res_nodes:
    r0 += skip_nodes_high_res_offset      ; 1089 nodes * 3 longs
```

so the array always has the same layout and the plotters can address a level by
a fixed index regardless of which levels were filled.

Each grid walks the same way - a row of nodes advanced by the horizontal step,
then stepped back 32 and down one line - and the mid grid additionally has a
"fix" pass that averages every other node on its outer edge so it joins the next
grid out without a visible seam (`landscape_outer_loop_with_fix`).

**So the implementation is three layers:**
1. `quick_height_table` build (land 17-255 full rate, sea 0-16 half rate)
2. the 33x33 walk, or skip it
3. the 17x17 walk with its edge fix, and the outer levels after it

## Round 132: the terrain drawing pipeline, end to end

Traced what `plot_land_section_3` consumes, because implementing it against a
guess would repeat the ship mistakes.

```
rotate_land()                    Rotate_Land.c  - camera-relative setup, steps
  -> fast_rotation()             nodes into rotated_coords[3200][3]
  -> do_perspective()            projects them into screen_coords
  -> plot_land_section_3()       fills the section's cells
```

`do_perspective` is already implemented and already used for the graphic path
(Plot_Graphic.s:987), so it can project the land nodes the same way. The land
plot then works entirely in screen space.

`plot_land_section_3` in detail:

```
r0 = node index of the section's top-left corner
r1 = land_x_pos, r2 = land_y_pos     (both ANDed with 252 before use)

rotated_coords + r0*12 gives that node's three longs; y is at +4

cull (cheap, before any pixel work):
    node.y < 8192                       -> return
    |node.x| >= node.y + 40960          -> return   (off the side)
    |node.z| >= node.y                  -> return   (above or below)

if node.y > 8192 the remaining three corners are assumed visible; otherwise
they are checked as well (offsets +12, +17*12 in the node array, i.e. one node
right and one row down - the grid is 17 wide).

then it reads screen_coords, 8 bytes per node (a long x and a long y), and
fills the 16x16 cells of the 17x17 grid.
```

Two details worth keeping:

- the section grid is **17x17 nodes = 16x16 cells**, and `+17*12` in the node
  array is one row down, so the row stride is 17 nodes;
- `land_x_pos` and `land_y_pos` are masked with 252 - a multiple of four - so
  sections align to the height map's coarser sampling.

## Where the native port stands (end of this session)

**Terrain renders.** The near and mid landscape draw from the game's own height
map, coloured by height - sea, greens, browns, greys.  `doc/screenshot-native-terrain.png`
is a real frame.

The chain that got there, in the order each piece was found - every one of them
had been masking the next:

1. `rotate_land_node_from_c` was a stub returning zero, so the grid steps
   `hoz_x..vert_z` were always zero and the terrain never followed the camera.
2. Section bases were one node apart (`0,17,34,51`) instead of one section
   apart (`0,16,528,544`).
3. The frame dump fired on an early frame with seven polygons in it.
4. The dump writes one BMP per screen, and the landscape goes to **screen 1** -
   `frame1.bmp`.  Reading `frame0.bmp` and concluding "nothing renders" wasted
   several rounds.
5. The section walk stepped by 17 when the high-resolution grid is 33 wide.
6. The rainbow striping was unpainted background: the 3DO paints sky before the
   landscape (`arm_plotsky`, still a stub).  A gradient stands in.

**Distant terrain does not draw, and the cause is known:** `fast_rotation` fills
nodes 0-1088 (near) and 1089-1377 (mid).  Index 1378 onward - the coarse levels
that reach the horizon - is **never built**, so those slots stay zero, every
depth test fails, and the level draws nothing.  The fix belongs in the grid
builder, not in the drawing code.

**Audio works.** `port/shim/audio.c` is a 16-voice mixer with a WAV sink;
`port/shim/audio_folio.c` implements `LoadSample`, `AttachSample` and
`StartInstrument` on top of it.  The demo loads the game's own AIFF samples,
starts voices and renders about four seconds of PCM, captured to
`doc/native-audio.wav`.  Music (`SF_Music.c`) uses a sampler instrument and is
not wired.

**The core limitation remains:** the native port runs the attract demo, which is
a space mission.  Forcing `planet_info.space_mission = 0` makes the game take
the land code path, but the camera stays where the space mission put it, so this
is a renderer exercise rather than a playable ground mission.

## Rounds 1-7 of the "runnable on the SF3500" goal

**Framebuffer output (item 1) - done.** `port/shim/fbdev.c` presents finished
frames to `/dev/fb0`, scaling 320x240 to the 854x480 panel by a whole number:
2x gives 640x480, filling the height with equal black bars at the sides.
Stretching to full width would distort a 4:3 picture, and these panels are not
fast enough to want a half-pixel resample in software.

Verified without a panel by `SF_FB_FILE` (sink to a file) and `SF_FB_PANEL`
(run the device's scaler against that file): 179-189 frames of 854x480, decoded
and inspected. `doc/screenshot-native-scaled.png` is one.

**Device build and packaging (item 1) - done.** `dist/starfighter-native/` holds
the MIPS binary, launcher, port metadata and an empty `resources/`. No game data
ships - the extracted tree is 439 MB and copyrighted.

**Ground-level camera (item 2) - the view works, the mission does not.** The
camera follows `view_ship->z_pos`, so from the attract demo (a space mission)
the ground is always far below the viewport. `SF_SHIPALT` overrides the ship's
altitude and the launcher sets it; at 16777216 the demo draws a mountain range.
A real ground mission still needs the mission loader, which is stubbed assembly.

**Terrain colour (found while doing item 2) - fixed.** Mountains were painted as
water because the colour lookup computed its own height-map index and that
disagreed with the one used to place the node. `fast_rotation` now records the
height behind each node and the cell takes its colour from that.

**Coarse level sizes (item 4) - read from the source, and it mattered.** The
loop counters in Plot_Land.s are 32, 16 and 11 - 33, 17 and 12 nodes across -
not the 9, 5 and 3 I had inferred. Correcting the first coarse level from 9x9 to
17x17 removed the repeated-triangular artefact: cells had been spanning a
different number of nodes from their neighbours. The guessed 5x5 and 3x3 levels
are gone.

The 12-node level is a "skip middle" variant that computes only its far left and
right columns, because the middle is covered by the finer grids. It is not
implemented, and deliberately not guessed.

**Music (item 3) - answered: the demo does not play it.** Counting the audio
graph settles it: 7 instruments (one `mixer8x2.dsp` output plus six
`varmono8.dsp` voice players), 14 samples loaded, 6 voice starts. Music would
need two further instruments (`music_sampler` and `music_output`), and neither
is loaded, so nothing in the attract demo starts music.

That also means the music path is unexercised rather than broken: `SF_Music.c`
loads and starts instruments exactly the way the sound effects do, through folio
calls this port already implements and has verified.

## Known defect: the ship's pitch rotation wraps to a sentinel

Recorded rather than fixed, with the evidence, because eight rounds on it
produced two wrong conclusions and it should not be re-investigated from scratch.

**Symptom.** The camera pitch is derived from the viewed ship's `x_rot`, and that
value is 1048575 - exactly `ROT_LIMIT` - so the pitch is meaningless. Without the
`SF_PITCH` override the landscape sits squashed into one corner of the frame.

**Measured, in order:**

```
SHIP_CREATED  x_rot=524288                          creation is correct: 4<<17,
                                                    the mission's start rotation
MISSION       x_startrotation=4  x_startpos=-26     mission data reads correctly
                                                    after the byte swap
SHIPROT       same_ship=1  x=1048575                the PLAYER's own rotation is
                                                    corrupted by drawing time
```

**Two wrong turns worth not repeating:**

1. "The routine that rotates landscape vectors is stubbed" - that was a real bug
   but a different one, already fixed.
2. "The mission byte-swap is missing, so the data is garbage" - the swap was
   missing, but only because a broken patch rule had aborted staging part-way.
   Fixing staging restored it and the start rotation read correctly all along.

**The narrowing conclusion.** `x_rot` starts at 524288, reaches 0, and a further
subtraction of 1 masks to 1048575. `Ship_Control.c:102` has the shape that does
this:

```c
ship->x_rot = ( ship->x_rot - delta ) & ROT_LIMIT ;
```

Any `delta` larger than `x_rot` wraps to nearly a full turn instead of clamping.
That is the leading suspect and it is one line away from being checked.

**Consequence for the port.** `SF_PITCH=128` in the launcher compensates. It is
labelled as compensation in the launcher itself, because a magic number that
looks like tuning is exactly what future-you will delete.

## Immediate next steps

1. Instrument `Ship_Control.c:102` to confirm `delta` exceeds `x_rot`.
2. If confirmed, clamp rather than wrap, and re-check the pitch.
3. The 12-node "skip middle" landscape level, read rather than guessed.
