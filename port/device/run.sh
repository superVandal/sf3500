#!/bin/sh
# Star Fighter 3000 (3DO) - TreeFrogUI port launcher.
# Starts picoarch with the port-local Opera core and the first disc image found.
PORT_DIR=$(cd "$(dirname "$0")" && pwd)

CONTENT=""
for ext in cue iso chd; do
    for f in "$PORT_DIR"/*."$ext"; do
        if [ -f "$f" ]; then
            CONTENT="$f"
            break
        fi
    done
    if [ -n "$CONTENT" ]; then
        break
    fi
done

if [ -z "$CONTENT" ]; then
    echo "Star Fighter 3000: no .cue/.iso/.chd disc image in $PORT_DIR"
    sleep 3
    exit 1
fi

cd /mnt/sdcard || exit 1
exec /mnt/sdcard/cubegm/picoarch "$PORT_DIR/opera_libretro.so" "$CONTENT"
