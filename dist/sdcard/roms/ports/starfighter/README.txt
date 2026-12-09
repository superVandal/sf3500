Star Fighter 3000 (3DO) for the SF3500
=======================================

This is the emulator route: the original 3DO game disc runs on a 3DO
emulator core built for this handheld.


Installing
----------

1. Copy the whole "starfighter" folder to your SD card, so you end up with:

       <SD>/roms/ports/starfighter/
       <SD>/roms/ports/starfighter/run.sh
       <SD>/roms/ports/starfighter/config.json
       <SD>/roms/ports/starfighter/opera_libretro.so

2. Copy your Star Fighter 3000 disc image into that same folder. Any of
   these is fine:

       "Star Fighter 3000.iso"
       "Star Fighter 3000.cue"  plus its .bin file
       any .chd image

3. Copy "Star Fighter 3000.sh" to:

       <SD>/roms/ports/Star Fighter 3000.sh

   TreeFrogUI looks for a launcher with that name. It simply hands over to
   the run.sh inside the folder, so it does not matter which one you start.

4. Start "Star Fighter 3000" from the Ports menu.


What you should see
-------------------

The launcher prints two lines before the game starts:

    Star Fighter 3000: using /mnt/sdcard/....
    Star Fighter 3000: disc image /mnt/sdcard/....

The first names the launcher it found, the second the disc image. If the
game does not start, those two lines say why.


If it does not work
-------------------

"could not find picoarch"
    The handheld keeps its launcher somewhere unexpected. The script tries the
    usual places; if it misses, note the real location and report it.

"no .iso/.cue/.chd disc image found"
    The image is not in the folder, or has a different extension. Rename it
    to one of the names above.

Nothing happens at all
    Start it once from a terminal if you can, and keep the text it prints.


About this build
----------------

opera_libretro.so is a MIPS32 little-endian build using the FPXX floating
point ABI, linked against glibc symbols no newer than 2.17, which is older
than the handheld's own libc. Every symbol it needs is present in the
device's system libraries.

The game data is not included. You need your own copy of the original disc.
