#!/bin/sh
# Star Fighter 3000 (3DO) - TreeFrogUI port launcher.
#
# Finds a disc image next to this script and starts it with picoarch and the
# port-local Opera core.  The handheld's launcher path varies between firmware
# builds, so several known locations are tried in turn rather than assuming one.

PORT_DIR=$(cd "$(dirname "$0")" && pwd)

# --- find the disc image -------------------------------------------------
CONTENT=""
for ext in iso cue chd; do
    for f in "$PORT_DIR"/*."$ext"; do
        if [ -f "$f" ]; then
            CONTENT="$f"
            break
        fi
    done
    [ -n "$CONTENT" ] && break
done

if [ -z "$CONTENT" ]; then
    echo "Star Fighter 3000: no .iso/.cue/.chd disc image found in $PORT_DIR"
    echo "Copy your Star Fighter 3000 image next to this script."
    sleep 4
    exit 1
fi

# --- find a launcher -----------------------------------------------------
PICOARCH=""
for candidate in \
    /mnt/sdcard/cubegm/picoarch \
    /mnt/sdcard/cubegm/picoarch.sh \
    /mnt/sdcard/.system/picoarch \
    /mnt/sdcard/Emu/3DO/picoarch \
    /mnt/sdcard/roms/ports/picoarch \
    /usr/bin/picoarch \
    /usr/local/bin/picoarch
do
    if [ -x "$candidate" ]; then
        PICOARCH="$candidate"
        break
    fi
done

if [ -z "$PICOARCH" ]; then
    PICOARCH=$(command -v picoarch 2>/dev/null)
fi

if [ -z "$PICOARCH" ]; then
    echo "Star Fighter 3000: could not find picoarch."
    echo "Please note where it lives on your device and report it."
    sleep 4
    exit 1
fi

echo "Star Fighter 3000: using $PICOARCH"
echo "Star Fighter 3000: disc image $CONTENT"
sleep 1

cd /mnt/sdcard 2>/dev/null || cd "$PORT_DIR"
exec "$PICOARCH" "$PORT_DIR/opera_libretro.so" "$CONTENT"
