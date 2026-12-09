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
BIN="$PORT_DIR/bin/starfighter"
DATA="$PORT_DIR/resources"

echo "Star Fighter 3000 - native"
echo "port: $PORT_DIR"

if [ ! -x "$BIN" ]; then
    echo "ERROR: $BIN is missing or not executable."
    echo "Re-copy the port folder to the SD card."
    exit 1
fi

if [ ! -d "$DATA/SF_Resources" ]; then
    echo "ERROR: game data not found."
    echo
    echo "Copy the SF_Resources folder from your own Star Fighter 3000 disc"
    echo "into:  $DATA/SF_Resources"
    echo
    echo "The emulator port in ../starfighter can read a disc image directly"
    echo "and does not need this step."
    exit 1
fi

# The shim resolves 3DO '$boot/...' paths against this, and falls back to ./sf.
SF_DATA_ROOT="$DATA/"
export SF_DATA_ROOT

# Drop any capture settings the user may have left in the environment; on the
# handheld we want the real display and no debug dumping.
unset SF_DUMP
unset SF_FB_FILE

# The attract demo is a space mission, so force the landscape path to have
# anything to look at.  SF_STARTDEMO makes the title sequence expire at once.
SF_STARTDEMO=1
SF_GROUND=1
# Put the viewed ship at a ground-like altitude: the attract demo is a space
# mission, and the camera follows the ship, so without this the landscape is
# far below the viewport and nothing can be seen.
SF_SHIPALT=16777216
export SF_STARTDEMO SF_GROUND SF_SHIPALT

cd "$PORT_DIR" || exit 1
exec "$BIN"
