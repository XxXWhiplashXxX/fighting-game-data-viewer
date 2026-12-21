# Fighting Game Data Viewer

Shows every character's animations frame by frame, with sprites and boxes, read straight
from your own ROM zips. No game graphics come with the program.

Games so far (MAME zip names). More games and series are planned.
  mvsc2.zip   Marvel vs. Capcom 2 (NAOMI arcade)
  mvsc.zip    Marvel vs. Capcom
  xmvsf.zip   X-Men vs. Street Fighter
  mshvsf.zip  Marvel Super Heroes vs. Street Fighter
  msh.zip     Marvel Super Heroes
  xmcota.zip  X-Men: Children of the Atom
The zips can be in different folders: add each one with Folders > Add ROM folder. In each folder
the viewer also looks in a "roms" subfolder and in a subfolder named after the set
(for example roms\mvsc2\mvsc2.zip), and it also takes unzipped sets in folders with the same names.

Start
  1. Run FightingGameDataViewer.exe.
  2. Folders > Add ROM folder... for each folder that has zips (Folders > ROM folders list to see or remove them).
  3. Pick a game, a character, then an animation on the left.

Window
  Left:   games, characters (EX characters and bosses included), animations by group.
          Gold names = moves from your data table. * = the animation has an attack or throw box.
  Middle: the frame. Boxes: blue hurt, red attack, orange throw, green throwable, white push (MvC2).
          Play/Pause, step frames, +1 tick (one game frame), slow-mo, zoom, face right (on by default).
          Game speed: each game's own Normal/Turbo settings with its frameskip (1 game frame dropped
          every few, from Dammit's table at combovid.com/?p=5002). Playback runs at that speed and the
          Frame tab adds the on-screen startup/active/recovery at that speed.
          Keys: Space play, Left/Right frame, . one game frame. Mouse wheel zooms.
  Right:  Frame      - boxes with their numbers, frame bytes, startup/active/recovery from the boxes.
          Move data  - your <character>_data.json for this character (data folder, see below).
                       "Edit moves" fixes what the parser got wrong: rename a move or its section, link or
                       unlink the animation on screen, merge a move into another (its hits join that move),
                       split a hit back out (unmerge), and name an animation. Edits save straight into the
                       data file (the first version is kept in backup\) and "Create data files" keeps them.
                       Under it, link attack rows and sounds (with the frame each starts on) to the animation
                       on screen; they're saved per animation, shown on the Frame tab, and the sounds play
                       while the animation plays.
          Movement   - walk, jumps (up/forward/back), jump speed limits and super jumps, mined from each
                       game's own movement tables (all six games); MvC2 adds super jump air movement,
                       the fall after the top, lowest air-dash height, defense and weight. Arcade px and
                       MUGEN. Below it, the sections of your data file (dashes, move speeds...). The Frame and Move data tabs also show the
                       movement rows that go with the animation you're looking at (a dash shows
                       the dash speeds, a jump the jump arcs, a special its own movement).
          Frame (MvC2) also shows the code routine that starts the animation, its attack rows and
                       their names, what it chains into, and its cancel window (from each frame's flags).
          Universal  - the game's numbers that are the same for every character (hit and block stun,
                       push, knockback, gravity, meter, defense table, frameskip, and MvC2's magic series for every character). "Save universal
                       files" writes <game>_universal.json to the data folder and a page to the HTML
                       folder; Export with "Data files" ticked does the same for the games it covers.
          .air       - the .air text for this animation or the whole character; select and Ctrl+C,
                       or "Copy all".
          Palette    - switch costume colours; export .act (MUGEN palette).
          Sounds     - MvC2: every voice of the character and every common sound effect, each with a
                       play button and the animation frames that ask for it. The Frame tab says when a
                       frame plays a sound, with a Play button. The sounds are made by MvC2's own sound
                       driver from your ROM, run on the AICA emulation from the mvc2-mediums-mod port.
          Export     - pick who (this character or every character, this game or all games) and what:
                       sprites as PNG (8-bit, current palette, colour 0 see-through), the .air, the
                       palettes (.act), data files (JSON + pick page) and sounds (WAV, MvC2: voice_NN.wav
                       per character with sounds.txt saying which frames play each, and the common
                       effects once in mvc2/_common/sounds). sprites.txt lists each image's axis.

Data folder
  The "data" folder next to the program is read for move tables like chunli_data.json.
  Change it with Folders > Data folder. A move is linked to an animation by its
  "mvc2_anim" / "mvc1_anim" [group, number] (also xvsf_anim, mshvsf_anim, msh_anim, cota_anim;
  XvSF and MSHvSF use mvc1_anim when they have none of their own).
  Movement and other character-wide tables go in "sections" (title, note, columns, rows);
  tools/html_sections_to_json.py copies them from a character's data page.

Numbers
  Animations are "group,number" as the game stores them. The .air action number is
  base + 100 x group + number. Sprites export as group 0; MvC2's image number is the game's own
  sprite number, the older games number their sprites in ROM order.
  Box units are the game's own pixels (tick "Boxes in 320x240" to convert). Facing right is
  the MUGEN direction.

Settings are kept in %APPDATA%\FightingGameDataViewer\FightingGameDataViewer\.


## Roadmap

Planned, not started yet:

- Stages: CPS2 background layers as PNG, and MvC2's 3D stages
- Select screen, menus and fonts
- Which frame and character plays each sound in the older games
- Reading the older games' code to link more moves to their attack rows
- "Probable" merges of the same move across games by close hit values
- More games: KOF, all CPS2, CPS3 and NAOMI fighters, Samurai Shodown, The Last Blade, Art of Fighting,
  Fatal Fury, Power Instinct matrimelee sequel (forgot the name), Rage of the Dragons, NeoGeo Battle Coliseum, SVC Chaos, SFA3 MAX, Breakers revenge,
  Daraku Tenshi (maybe), Aggressors of Dark Kombat, World Heroes, Kizuna Encounter, Karnov's Revenge;
  the 2D Arc System Works games (Guilty Gear, BlazBlue and the rest),
  Jackie Chan: fists of fire, Killer Instinct 1 and 2, the Mortal Kombat series, Primal Rage 1 and 2; maybe DBZ Extreme Butoden and the One Piece game

## No game files here

This repository has no ROMs, sprites or other game data. The program reads everything from
the user's own ROM zips when it runs. Please don't add game files to it.

## Sounds in the CPS2 games

The Sounds tab plays MvC1, XvSF, MSHvSF, MSH and COTA sounds through each game's own Z80 sound driver
(from your .01/.02 ROMs) on a QSound emulation (samples from your .11m/.12m ROMs). The game asks for sounds by
number; the list shows every number the driver has. Which character uses which number isn't known yet.
Export with "Sounds" ticked writes every number that makes a sound into <game>/_common/sounds.

Third-party code in src/qs: the QSound (DL-1425) emulator by superctr (Ian Karlsson) with thanks to Valley Bell
(libvgm qsound_ctr.c; the same core is MAME's qsoundhle.cpp, BSD-3-Clause), and the Z80 emulator by
Nicolas Allemand (superzazu/z80, MIT, see src/qs/z80-LICENSE.txt).

## Music

Sounds tab > Music plays each game's songs; Export with "Music (WAV)" writes them to <game>/music. MvC2's songs are
the ADPCM streams in its ROM (files 7C-89), each played once through. The CPS2 games' songs are found by playing the
low sound numbers through the sound driver (the ones still playing after 8 seconds); they loop, so they're cut at
2 minutes with a fade.

## License

GNU Affero General Public License 3.0 (LICENSE), since version 0.6: the sound engine in `src/snd`
(AICA and ARM7 emulation, Sega's sound driver run in C, the NAOMI library's sound calls, the M1
cartridge's unpacking) comes from the mvc2-mediums-mod PC port, which is AGPL-3.0. Dear ImGui, miniz,
nlohmann/json and SDL3 keep their own licenses (third/licenses).

## Building

Windows, with MSYS2 (UCRT64: `pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake
mingw-w64-ucrt-x86_64-ninja`), or the GitHub Actions workflow in `.github/workflows/build.yml`,
which builds the exe on every push; run it by hand with "Make a draft release" ticked to get a release zip.
Visual Studio's compiler can't build `src/snd` (GNU C).

    cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build

CMake downloads SDL3 itself. `build.sh` is the cross-compile script used during development
(MinGW and Linux, with a prebuilt static SDL3).

## Source layout

- `src/core.h`: shared types (characters, animations, frames, boxes, indexed images)
- `src/mvc2.cpp`: Marvel vs. Capcom 2 (NAOMI) reader
- `src/cps2.cpp`: the five CPS2 games (one table of addresses per game)
- `src/export.cpp`: PNG, .air and .act writers
- `src/movedata.cpp`: the move tables (`data/*_data.json`)
- `src/ripper.cpp`: "Create data files" (attack rows from the ROMs to JSON and an HTML pick page)
- `src/mvc2_code.cpp`, `src/mvc2_links.h`: what MvC2's code says about each move: which attack rows go with which animation, row names, chain tables (magic series) and cancel windows. `mvc2_links.h` is made by `tools/links.py` from the mvc2-mediums-mod decompilation (`python3 tools/links.py <mod folder> src/mvc2_links.h`)
- `src/universal.cpp`, `src/mvc2_move_tbl.h`: the Universal tab (game-wide numbers per game) and MvC2 movement mined from its movement tables (generated from the decompilation's chrmove.c / chrdef.c)
- `src/sound_mvc2.cpp`: MvC2's sounds (packs and requests as the game makes them)
- `src/snd/`: the sound engine from the mvc2-mediums-mod port (AGPL-3.0); `snd_host.c` is the viewer's side
- `src/mvc2_sndtbl.h`: where each character's sound pack is, from the decompilation's file table
- `src/main.cpp`: the window
- `src/mvc2_names.h`: MvC2 animation names, generated from the decompilation's labels
