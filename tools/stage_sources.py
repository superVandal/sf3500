#!/usr/bin/env python3
# ---------------------------------------------------------------------------
# WHAT THIS SCRIPT DOES (in plain English)
# The released game sources arrive as a base release plus two update patches,
# and they need small changes to compile with a modern compiler. This script
# assembles all of that into one clean, buildable folder (build3do/src).
#
# IMPORTANT: the output folder is regenerated from scratch every time. Anything
# edited there by hand is lost; lasting changes belong in the patch lists below.
# ---------------------------------------------------------------------------
"""Stage the Star Fighter sources for building.

build3do/src is a *generated* tree: base sources + the two update overlays +
the port's source patches.  Anything edited there by hand is lost on the next
staging run, so every source change the port needs lives here as an explicit,
checked replacement.

Raises if a replacement stops matching - silent drift is worse than a build
error.
"""
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
STAMP_NAME = '.staged-ok'
BASE = ROOT / "sf" / "SF3000"
UPD1 = ROOT / "sf" / "StarUpdates" / "NEWLIBS"
UPD2 = ROOT / "sf" / "StarUpdates2" / "NEWLIBS"
WORK = ROOT / "build3do" / "src"

# Repairs needed to compile with a modern compiler at all.
COMPILE_FIXES = [
    ("SFlib/SF_Message.c", "languages [3] []", "*languages [3]",
     "invalid C array-of-incomplete-type; the ARM compiler accepted it"),
    ("SFlib/PlayCPakStream.c", "Boolean", "boolean",
     "Mac-era typedef absent from the 3DO SDK"),
    ("SFlib/SF_Access.c",
     "vsprintf(full_filename,fmt,variable_args)",
     "vsprintf(full_filename,fmt,variable_args);",
     "missing semicolon masked by the SDK's varargs macro"),
    ("SFlib/SF_Music.c",
     "vsprintf(MUSIC_VOICEOVERTOPLAY, fmt, variable_args)",
     "vsprintf(MUSIC_VOICEOVERTOPLAY, fmt, variable_args);",
     "missing semicolon masked by the SDK's varargs macro"),
]

# Behavioural adaptations for the portable build.
PORT_PATCHES = [
    ("Star3000.c",
     "\tif (load_mission (4, 1 + (arm_random() &1)) == 0)\t// Load Demo mission",
     "\t/* PORT: the attract demo always loads level 4 with a random mission, and\n"
     "\t * that mission decides whether the game runs in space or on the ground.\n"
     "\t * SF_DEMOMISSION=\"level,mission\" selects a specific one, which is the only\n"
     "\t * way to reach a ground mission from the demo and therefore the only way\n"
     "\t * to judge the landscape as gameplay. */\n"
     "\tlong sf_demo_level = 4, sf_demo_mission = 1 + (arm_random() &1) ;\n"
     "\t{ const char *sf_dm = getenv ( \"SF_DEMOMISSION\" ) ;\n"
     "\t  if ( sf_dm ) { long a = 0, b = 0 ;\n"
     "\t                if ( sscanf ( sf_dm, \"%ld,%ld\", &a, &b ) == 2 && a > 0 && b > 0 )\n"
     "\t                    { sf_demo_level = a ; sf_demo_mission = b ; } } }\n"
     "\tif (load_mission (sf_demo_level, sf_demo_mission) == 0)",
     "let SF_DEMOMISSION pick which mission the demo loads"),



    ("SFlib/Draw_Frame.c",
     "\t// Prepare the rotations and nodes for the landscape\n\trotate_land () ;\t",
     "\t/* PORT: the landscape grid is built from the camera's own rotations, so\n"
     "\t * a space-mission camera looking level puts the ground far below the\n"
     "\t * viewport and nothing renders. SF_PITCH overrides the pitch here, after\n"
     "\t * the camera code has set it and before rotate_land() consumes it, so a\n"
     "\t * ground-like view can be forced for testing. */\n"
     "\tif ( getenv ( \"SF_PITCH\" ) ) camera_x_rotation = atol ( getenv ( \"SF_PITCH\" ) ) ;\n"
     "\t// Prepare the rotations and nodes for the landscape\n\trotate_land () ;\t",
     "let SF_PITCH force the camera pitch before the landscape grid is built"),
    ("SFlib/Draw_Frame.c",
     "\t// Prepare the rotations and nodes for the landscape\n\trotate_land () ;\t",
     "\t/* PORT: the camera follows the viewed ship, so the only way to get a\n"
     "\t * ground-level view out of the attract demo (a space mission) is to put\n"
     "\t * the ship near the ground. SF_SHIPALT overrides its altitude; this runs\n"
     "\t * before the pitch override below, so both apply to the same frame. */\n"
     "\tif ( getenv ( \"SF_SHIPALT\" ) && view_ship ) view_ship->z_pos = atol ( getenv ( \"SF_SHIPALT\" ) ) ;\n"
     "\t/* PORT: the attract demo points a camera at a demonstration ship rather\n"
     "\t * than the player. SF_VIEWPLAYER puts the camera back on the player so\n"
     "\t * the pitch can be judged against a ship whose rotation is real. */\n"
     "\tif ( getenv ( \"SF_VIEWPLAYER\" ) && players_ship )\n"
     "\t    camera [ camera_number ] . view_ship = players_ship ;\n"
     "\tif ( getenv ( \"SF_TRACE\" ) && view_ship ) { static int shr ;\n"
     "\t    if ( ( shr ++ % 120 ) == 0 && shr < 2000 ) {\n"
     "\t        printf ( \"SHIPROT same_ship=%d view=%p player=%p x=%ld y=%ld z=%ld\\n\", \n"
     "\t                 (int) ( view_ship == players_ship ), (void *) view_ship, (void *) players_ship,\n"     "\t                 (long) view_ship->x_rot, (long) view_ship->y_rot, (long) view_ship->z_rot ) ;\n"
     "\t        fflush ( NULL ) ; } }\n"
     "\t// Prepare the rotations and nodes for the landscape\n\trotate_land () ;\t",
     "let SF_SHIPALT put the viewed ship near the ground for camera testing"),

    ("Star3000.c",
     "\t\t\tmenuswitch_update (keypad);",
     "\t\t\t/* PORT: headless testing aid - SF_STARTDEMO forces the attract\n"
     "\t\t\t * sequence to expire immediately so the demo can be reached\n"
     "\t\t\t * without waiting four timer cycles (~3 minutes). */\n"
     "\t\t\tif (getenv(\"SF_STARTDEMO\")) {\n"
     "\t\t\t\tparameters.display_timer = 1;\n"
     "\t\t\t\tif (parameters.demo_counter < 3)\n"
     "\t\t\t\t\tparameters.demo_counter = 3;\n"
     "\t\t\t\tparameters.demo_or_credits = 1;   /* demo, not the briefing */\n"
     "\t\t\t}\n"
     "\t\t\tmenuswitch_update (keypad);",
     "SF_STARTDEMO skips the attract sequence"),
    ("SFlib/SF_Access.c",
     'if (load_fileat(cel_quad.cel_game, "%sGame.%s", CEL_ROOT, cel_gamefile) ==NULL)',
     'extern void sf_fix_gamecels(char *base);\n\n'
     '\t\tif (load_fileat(cel_quad.cel_game, "%sGame.%s", CEL_ROOT, cel_gamefile) ==NULL)',
     "declare the cel-file converter"),
    ("SFlib/SF_Access.c",
     "\t\tif (load_fileat(cel_quad.cel_game, \"%sGame.%s\", CEL_ROOT, cel_gamefile) ==NULL)\n"
     "\t\t\treturn (0);",
     "\t\tif (load_fileat(cel_quad.cel_game, \"%sGame.%s\", CEL_ROOT, cel_gamefile) ==NULL)\n"
     "\t\t\treturn (0);\n\n"
     "\t\t/* PORT: game cel files are big-endian 3DO data; convert the sprite\n"
     "\t\t * offset table and headers so the C cel path can read them. */\n"
     "\t\tsf_fix_gamecels(cel_quad.cel_game);",
     "convert the game cel file after loading"),
    ("SFlib/Weapons.c",
     "ship_stack *aim_at = (ship_stack*) (ata->target) ;",
     "ship_stack *aim_at = (ship_stack*) (ata->target) ;\n\n"
     "\t/* PORT: a weapon can be spawned without a resolved target (the\n"
     "\t * targeting helper is stubbed / the target died).  The original\n"
     "\t * assumed it was always valid; treat it as an expired weapon. */\n"
     "\tif (aim_at == NULL && ata->type != AIR_TO_GROUND)\n"
     "\t\treturn;",
     "guard a weapon with no resolved target"),
    ("SFlib/SF_Access.c",
     "\t\tif (load_fileat(&planet_info, \"%s%s.info\",INF_ROOT,mission.planettype) == NULL)\n\t\t\treturn (0);",
     "\t\tif (load_fileat(&planet_info, \"%s%s.info\",INF_ROOT,mission.planettype) == NULL)\n\t\t\treturn (0);\n\t\tsf_swap_planet(&planet_info);   /* PORT: big-endian data */",
     "byte-order conversion after loading planet info"),
    ("SFlib/SF_Access.c",
     "\t\tif (load_fileat(graphics_data, \"%s%s\",GRF_ROOT,mission.planettype) == NULL)\n\t\t\treturn (0);",
     "\t\tif (load_fileat(graphics_data, \"%s%s\",GRF_ROOT,mission.planettype) == NULL)\n\t\t\treturn (0);\n\t\tsf_swap_buffer(graphics_data, sizeof(graphics_data));   /* PORT: big-endian words */",
     "byte-order conversion of the graphics blob"),
    ("SFlib/SF_Access.c",
     "#include \"blockfile.h\"",
     "#include \"blockfile.h\"\n\nextern void sf_swap_mission(void *);   /* port: big-endian data */\nextern void sf_swap_planet(void *);\nextern void sf_swap_buffer(void *, unsigned);",
     "declare the byte-order converters"),
    ("SFlib/SF_Access.c",
     "\tif (load_fileat(&mission, \"%s%c/Miss_%d\",MIS_ROOT,decode_level(load_level),load_mission) == NULL)\n\t\treturn (0);",
     "\tif (load_fileat(&mission, \"%s%c/Miss_%d\",MIS_ROOT,decode_level(load_level),load_mission) == NULL)\n\t\treturn (0);\n\n\t/* PORT: the 3DO stores mission data big-endian; convert in place. */\n\tsf_swap_mission(&mission);",
     "byte-order conversion after loading a mission"),
    ("SFlib/SF_War.c",
     "\tplayer_special_data.ship_address = players_ship;",
     "\tif ( getenv ( \"SF_TRACE\" ) && players_ship ) {\n"
     "\t    printf ( \"SHIP_CREATED x_rot=%ld y_rot=%ld z_rot=%ld\\n\",\n"
     "\t             (long) players_ship->x_rot, (long) players_ship->y_rot,\n"
     "\t             (long) players_ship->z_rot ) ;\n"
     "\t    fflush ( NULL ) ; }\n"
     "\tplayer_special_data.ship_address = players_ship;",
     "trace the player ship's rotation immediately after creation"),
    ("SFlib/SF_Access.c",
     "\tsf_swap_mission(&mission);",
     "\tsf_swap_mission(&mission);\n"
     "\tif ( getenv ( \"SF_TRACE\" ) ) {\n"
     "\t    printf ( \"MISSION %c/Miss_%ld x_startrotation=%ld x_startpos=%ld z_startpos=%ld space=%d\\n\",\n"
     "\t             decode_level(load_level), load_mission,\n"
     "\t             (long) mission.x_startrotation, (long) mission.x_startpos,\n"
     "\t             (long) mission.z_startpos ) ;\n"
     "\t    fflush ( NULL ) ; }",
     "trace the mission start rotation and position after the byte swap"),
    ("SFlib/SF_Video.c",
     "long\tstatus;\nchar\tfilename [128];",
     "long\tstatus;\nchar\tfilename [128];\n"
     "#ifdef SF_NO_VIDEO\n"
     "\t/* PORT: the Cinepak/DataStream player is not implemented in the\n"
     "\t * portable build.  The caller ignores the return value, so\n"
     "\t * reporting \"finished\" is exactly what a skipped movie does. */\n"
     "\t(void) video_file;\n\t(void) filename;\n\t(void) status;\n"
     "\treturn (0);\n"
     "#endif",
     "skip movie playback when SF_NO_VIDEO is defined"),
]


def _decode(path):
    raw = path.read_bytes()
    for enc in ("utf-8", "latin-1"):
        try:
            return raw.decode(enc), enc
        except UnicodeDecodeError:
            continue
    return raw.decode("latin-1", errors="replace"), "latin-1"


def apply_rules(rules, label):
    applied = 0
    for rel, old, new, why in rules:
        p = WORK / rel
        if not p.exists():
            raise SystemExit(f"{label}: missing {rel}")
        txt, enc = _decode(p)
        if old not in txt:
            if new in txt:
                applied += 1        # already applied
                continue
            raise SystemExit(f"{label}: pattern not found in {rel} ({why})")
        p.write_bytes(txt.replace(old, new, 1).encode(enc))
        applied += 1
    print(f"{label}: {applied} rules applied")


def stage():
    # Any failure between here and the end leaves a partially patched tree.  The
    # stamp marks a complete one, and the builds refuse to use a tree without it:
    # a half-patched tree silently missing, say, the mission byte-swap will
    # otherwise build and run and produce nonsense that looks like a game bug.
    (WORK / STAMP_NAME).unlink(missing_ok=True)
    if WORK.exists():
        shutil.rmtree(WORK)
    shutil.copytree(BASE / "SFlib", WORK / "SFlib")
    shutil.copy2(BASE / "Star3000.c", WORK / "Star3000.c")
    shutil.copy2(ROOT / "port" / "compat3do.c", WORK / "compat3do.c")

    overlays = 0
    for upd in (UPD1, UPD2):
        if not upd.is_dir():
            continue
        for f in upd.rglob("*"):
            if not f.is_file():
                continue
            dst = WORK / f.relative_to(upd)
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(f, dst)
            overlays += 1
    print(f"staged {overlays} overlay files")

    # git checks these out with CRLF; normalise so patches and diffs are
    # deterministic and line-based rules match.
    norm = 0
    for p in WORK.rglob("*"):
        if p.suffix.lower() in (".c", ".h", ".s"):
            b = p.read_bytes()
            if b"\r\n" in b:
                p.write_bytes(b.replace(b"\r\n", b"\n"))
                norm += 1
    if norm:
        print(f"normalised line endings in {norm} files")

    apply_rules(COMPILE_FIXES, "compile fixes")
    apply_rules(PORT_PATCHES, "port patches")
    (WORK / STAMP_NAME).write_text("complete\n", encoding="utf-8")
    return WORK


def check_staged():
    """Refuse to build a tree that staging did not finish."""
    if not (WORK / STAMP_NAME).exists():
        raise SystemExit(
            "build3do/src is not a complete staging tree (no stamp).  Re-run "
            "tools/stage_sources.py - a previous staging run failed part-way "
            "and left patches unapplied.")


if __name__ == "__main__":
    stage()
    print(f"staged into {WORK}")
