#!/bin/sh
# Star Fighter 3000 (3DO) - TreeFrogUI port launcher.
#
# Finds a disc image next to this script and starts it with picoarch and the
# port-local Opera core.
#
# It also reports the device's CPU speed on screen before starting: emulation
# speed depends almost entirely on that, so it is worth knowing whether the
# handheld is running at its full clock.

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
    sleep 5
    exit 1
fi

# --- ask for full CPU speed ---------------------------------------------
# Best effort: if these files cannot be written we simply carry on.
for g in /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor; do
    [ -w "$g" ] || continue
    echo performance > "$g" 2>/dev/null
    break
done

# --- report what the hardware actually is -------------------------------
# Written to a file as well as the screen: TreeFrogUI may not show a port's
# console output, and the file can be read from a PC over USB Mode.
REPORT="$PORT_DIR/device-report.txt"
{
echo "=============================================="
echo " Star Fighter 3000 - device report"
echo " date: $(date 2>/dev/null)"
echo "----------------------------------------------"
if [ -r /proc/cpuinfo ]; then
    grep -m1 -i 'model name\|cpu model\|Processor' /proc/cpuinfo 2>/dev/null
    grep -m1 -i 'BogoMIPS\|cpu MHz' /proc/cpuinfo 2>/dev/null
fi
for f in /sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq \
         /sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_cur_freq \
         /sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq \
         /sys/devices/system/cpu/cpu0/cpufreq/scaling_max_freq; do
    [ -r "$f" ] && echo "  $(basename $f) = $(cat $f 2>/dev/null)"
done
for f in /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor; do
    [ -r "$f" ] && { echo "  governor = $(cat $f 2>/dev/null)"; break; }
done
echo "  cores    = $(grep -c ^processor /proc/cpuinfo 2>/dev/null)"
if [ -r /proc/meminfo ]; then
    grep -m1 MemTotal /proc/meminfo 2>/dev/null
    grep -m1 MemAvailable /proc/meminfo 2>/dev/null
fi
echo "  disc     = $CONTENT"
echo "=============================================="
} | tee "$REPORT" 2>/dev/null

sleep 6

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
    sleep 5
    exit 1
fi

cd /mnt/sdcard 2>/dev/null || cd "$PORT_DIR"
exec "$PICOARCH" "$PORT_DIR/opera_libretro.so" "$CONTENT"
