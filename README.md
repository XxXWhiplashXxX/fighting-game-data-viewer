# Fighting Game Data Viewer

See every character's animations frame by frame, with their sprites, hitboxes, move data and sounds,
read straight from **your own ROM zips**. No game graphics or sounds come with the program.

## Supported games

| ROM zip (MAME name) | Game |
|---|---|
| `mvsc2.zip`  | Marvel vs. Capcom 2 (NAOMI arcade) |
| `mvsc.zip`   | Marvel vs. Capcom |
| `xmvsf.zip`  | X-Men vs. Street Fighter |
| `mshvsf.zip` | Marvel Super Heroes vs. Street Fighter |
| `msh.zip`    | Marvel Super Heroes |
| `xmcota.zip` | X-Men: Children of the Atom |

The zips can be in different folders. The viewer also looks in a `roms` subfolder and in a subfolder named
after the set (for example `roms\mvsc2\mvsc2.zip`), and it reads unzipped sets in folders with the same names.

## Getting started

1. Run `FightingGameDataViewer.exe`.
2. Use **Folders > Add ROM folder...** for each folder that has zips. (**Folders > ROM folders** lists them.)
3. Pick a game, a character, then an animation on the left.

**Keys:** Space plays or pauses, Left/Right steps a frame, `.` steps one game frame, the mouse wheel zooms.

## The window

**Left:** games, characters (EX characters and bosses included) and animations by group.
Gold names are moves from your data table. `*` means the animation has an attack or throw box.

**Middle:** the frame, with its boxes:

| Colour | Box |
|---|---|
| Blue | Hurt |
| Red | Attack |
| Orange | Throw |
| Green | Throwable |
| White | Push (MvC2) |

Play, step, +1 tick (one game frame), slow-mo, zoom and face right (on by default).
**Game speed** uses each game's own Normal/Turbo frameskip (from Dammit's table, combovid.com/?p=5002),
and the Frame tab then shows the on-screen startup, active and recovery at that speed.

**Right:** the tabs.

| Tab | What it shows |
|---|---|
| **Frame** | Boxes with their numbers, frame bytes, and startup/active/recovery. In MvC2 also the code routine that starts the animation, its attack rows, what it chains into and its cancel window. |
| **Move data** | Your `<character>_data.json` for this character. Shows the game you're viewing; **+** adds a column for another game (pick it in the drop-down) and **−** removes it. **Edit moves** lets you rename, link or unlink animations, merge and split moves, and link attack rows and sounds to an animation. Edits save into the data file (the first version is kept in `backup\`). |
| **Movement** | Walk, jumps and super jumps from each game's own tables, in arcade pixels and MUGEN units. MvC2 adds super jump steering, the fall after the top, lowest air dash height, defense and weight. |
| **Universal** | Numbers that are the same for every character: hit and block stun, push, knockback, gravity, meter, defense, frameskip, and MvC2's magic series. **Save universal files** writes `<game>_universal.json` and a page. |
| **.air** | The MUGEN .air text for this animation or the whole character. Select and Ctrl+C, or **Copy all**. |
| **Palette** | Switch costume colours. Export `.act` (MUGEN palette). |
| **Sounds** | Every sound in the game, with play buttons, and the music (see below). |
| **Export** | Pick who (this character or everyone, this game or all games) and what: sprites (PNG), .air, palettes (.act), data files (JSON + HTML page), sounds and music (WAV). |

## Data folder

The `data` folder next to the program holds move tables like `chunli_data.json`
(change it with **Folders > Data folder**). **Export > Create data files** builds them from the ROMs.
The matching web pages (open them in a browser) are in `Character Data HTMLS`.

- A move is linked to an animation by `"mvc2_anim": [group, number]` (also `mvc1_anim`, `xvsf_anim`,
  `mshvsf_anim`, `msh_anim`, `cota_anim`; XvSF and MSHvSF fall back to `mvc1_anim`).
- Character-wide tables (dashes, move speeds...) go in `"sections"`.
  `tools/html_sections_to_json.py` copies them from a character's data page.

## Numbers

- Animations are `group,number` as the game stores them. The .air action number is base + 100 × group + number.
- Box units are the game's own pixels (tick **Boxes in 320x240** to convert). Facing right is the MUGEN direction.
- Settings are kept in `%APPDATA%\FightingGameDataViewer\FightingGameDataViewer\`.

## Sounds and music

- **MvC2:** each character's voices and the common effects, made by MvC2's own sound driver on an AICA
  emulation. The Frame tab says when a frame plays a sound.
- **CPS2 games:** each game's own Z80 sound driver on a QSound emulation. The list shows every sound number
  the driver has; which character uses which number isn't known yet.
- **Music:** MvC2's songs come from the ADPCM streams in its ROM. The CPS2 songs loop, so they're cut at
  2 minutes with a fade.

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
your own ROM zips when it runs. Please don't add game files to it.

## License

GNU Affero General Public License 3.0 (`LICENSE`), since version 0.6, because the sound engine in `src/snd`
comes from the mvc2-mediums-mod PC port, which is AGPL-3.0.

Third-party code keeps its own license:
- Dear ImGui, miniz, nlohmann/json and SDL3 (`third/licenses`)
- `src/qs`: the QSound (DL-1425) emulator by superctr (Ian Karlsson), with thanks to Valley Bell
  (libvgm `qsound_ctr.c`, BSD-3-Clause), and the Z80 emulator by Nicolas Allemand (superzazu/z80, MIT,
  `src/qs/z80-LICENSE.txt`)

## Building

**Windows with MSYS2** (UCRT64):

    pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja
    cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build

CMake downloads SDL3 itself. Visual Studio's compiler can't build `src/snd` (it needs GNU C).

**GitHub Actions:** `.github/workflows/build.yml` builds the exe on every push. Run it by hand with
"Make a draft release" ticked to get a release zip.

`build.sh` is the cross-compile script used during development (MinGW and Linux, with a prebuilt static SDL3).

## Source layout

| File | What it does |
|---|---|
| `src/main.cpp` | The window |
| `src/core.h` | Shared types: characters, animations, frames, boxes, images |
| `src/mvc2.cpp` | Marvel vs. Capcom 2 (NAOMI) reader |
| `src/cps2.cpp` | The five CPS2 games (one table of addresses per game) |
| `src/export.cpp` | PNG, .air and .act writers |
| `src/movedata.cpp` | The move tables (`data/*_data.json`) |
| `src/ripper.cpp` | Create data files (attack rows from the ROMs to JSON and an HTML page) |
| `src/mvc2_code.cpp`, `src/mvc2_links.h` | MvC2's code facts per move: attack rows, row names, chains, cancel windows. Made by `tools/links.py` from the mvc2-mediums-mod decompilation |
| `src/universal.cpp`, `src/mvc2_move_tbl.h` | The Universal tab and MvC2 movement tables |
| `src/sound_mvc2.cpp`, `src/mvc2_sndtbl.h` | MvC2 sounds |
| `src/snd/` | Sound engine from the mvc2-mediums-mod port (AGPL-3.0); `snd_host.c` is the viewer's side |
| `src/sound_cps2.cpp`, `src/qs/` | CPS2 sounds (Z80 driver + QSound) |
| `src/music.cpp` | Music for all six games |
| `src/mvc2_names.h` | MvC2 animation names from the decompilation's labels |
