Star Fighter 3000 - native port
================================

This runs the game's own code on the handheld, instead of emulating a 3DO as
the emulator port does.  That makes it faster and it is the more interesting
piece of work, but it is NOT yet a complete game.

What works
----------
  landscape      ground, hills and water drawn from the game's height map
  sprites        planets, starfield and the game's sprites
  ships          fuselage, wings and per-face shading
  sound          the game's samples load and mix
  display        854x480 framebuffer, scaled 2x and pillarboxed

What does not
-------------
  missions       it runs the attract demo with a ground mission selected, not
                 the full mission progression
  music          the demo never loads music, so that path is untested
  mid-distance   the coarsest landscape level is not implemented

Installing
----------
1. Copy this whole folder to:  <SD card>/roms/ports/starfighter-native/
2. Copy the SF_Resources folder from your own Star Fighter 3000 disc into:
       <SD card>/roms/ports/starfighter-native/resources/SF_Resources/
   This package ships no game data - only code.
3. Copy the launcher "Star Fighter 3000 Native.sh" to <SD card>/roms/ports/
4. Start it from TreeFrogUI under Games -> Ports.

If you would rather not extract files from the disc, use the emulator port in
the sibling "starfighter" folder instead: it reads a disc image directly and
plays the whole game.

Building
--------
    python tools/build_mips.py
    python tools/package_native.py
