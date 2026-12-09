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
# Which mission the attract demo loads. The demo picks level 4 with a random
# mission, and most of those are space missions - where the game itself never
# draws landscape. Mission 2 of level 4 is a ground mission, so the game's own
# camera and landscape path run properly, with no forcing.
SF_DEMOMISSION=4,2
# Tilt the view down so the ground fills the lower frame. The game sets the
# camera pitch from the viewed ship, and that does not come through this
# port yet, so the landscape sits squashed into one corner without it.
# This is compensation for a defect, not a preference.
SF_PITCH=128
export SF_STARTDEMO SF_DEMOMISSION SF_PITCH

cd "$PORT_DIR" || exit 1
exec "$BIN"
