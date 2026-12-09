#!/bin/sh
# Star Fighter 3000 - native port launcher for TreeFrogUI.
#
# This runs the game's own code on the handheld rather than emulating a 3DO.
# It needs the game's data files, which this package cannot ship for copyright
# reasons: put the SF_Resources tree from your own disc in ./resources/
# alongside this script.
#
# The emulator port in the sibling folder is the one to use if you want the
# whole game; this one is a work in progress (see README.txt).

PORT_DIR=$(cd "$(dirname "$0")" && pwd)
BIN="$PORT_DIR/starfighter"
DATA="$PORT_DIR/resources"

echo "Star Fighter 3000 - NATIVE port"
echo "port: $PORT_DIR"

if [ ! -f "$BIN" ]; then
    echo "ERROR: $BIN is missing."
    echo "Re-copy the port folder to the SD card."
    sleep 4
    exit 1
fi
chmod +x "$BIN" 2>/dev/null

if [ ! -d "$DATA/SF_Resources" ]; then
    echo "ERROR: game data not found."
    echo
    echo "Copy the SF_Resources folder from your own Star Fighter 3000 disc"
    echo "into:  $DATA/SF_Resources"
    echo
    echo "The emulator port in ../starfighter reads a disc image directly and"
    echo "does not need this step."
    sleep 6
    exit 1
fi

# The shim resolves 3DO '$boot/...' paths against this, and falls back to ./sf.
SF_DATA_ROOT="$DATA/"
export SF_DATA_ROOT

# Drop any capture settings that may have leaked in from a desktop session; on
# the handheld we want the real display and no debug dumping.
unset SF_DUMP
unset SF_FB_FILE
unset SF_TRACE

# The attract demo loads level 4 with a random mission, and most of those are
# space missions where the game never draws landscape. Mission 2 of level 4 is
# a ground mission, so the game's own camera and landscape path run properly.
SF_STARTDEMO=1
SF_DEMOMISSION=4,2
# Tilt the view down so more ground is visible. A viewing choice, not a repair:
# level flight is correct and sees the ground low in the frame.
SF_PITCH=128
export SF_STARTDEMO SF_DEMOMISSION SF_PITCH

cd "$PORT_DIR" || exit 1
exec "$BIN"
