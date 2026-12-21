#!/bin/sh
# build.sh linux|win
set -e
T=${1:-linux}
mkdir -p build/$T/obj
SRC="src/main.cpp src/rom.cpp src/mvc2.cpp src/cps2.cpp src/export.cpp src/movedata.cpp src/ripper.cpp src/universal.cpp src/mvc2_code.cpp src/sound_mvc2.cpp src/sound_cps2.cpp src/music.cpp third/imgui.cpp third/imgui_draw.cpp third/imgui_tables.cpp third/imgui_widgets.cpp third/imgui_impl_sdl3.cpp third/imgui_impl_sdlrenderer3.cpp"
CSRC="third/miniz.c third/miniz_tdef.c third/miniz_tinfl.c third/miniz_zip.c"
if [ $T = win ]; then
  CXX=x86_64-w64-mingw32-g++; CC=x86_64-w64-mingw32-gcc; SDL=/home/user/deps/sdl-win; OUT=build/win/FightingGameDataViewer.exe
  LIBS="$SDL/lib/libSDL3.a -static -static-libgcc -static-libstdc++ -lsetupapi -lwinmm -limm32 -lversion -loleaut32 -lole32 -luuid -lgdi32 -luser32 -lshell32 -ladvapi32 -lcfgmgr32 -mwindows"
else
  CXX=g++; CC=gcc; SDL=/home/user/deps/sdl-linux; OUT=build/linux/fv
  LIBS="$SDL/lib/libSDL3.a -lpthread -ldl -lm"
fi
FL="-O2 -I$SDL/include -Ithird -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES=0"
OBJS=""
NEWH=$(ls -t src/*.h | head -1)
for f in $SRC; do o=build/$T/obj/$(basename $f .cpp).o; OBJS="$OBJS $o"
  if [ ! -f $o ] || [ $f -nt $o ] || [ $NEWH -nt $o ]; then $CXX -std=c++20 $FL -c $f -o $o & fi; done
for f in $CSRC; do o=build/$T/obj/$(basename $f .c).o; OBJS="$OBJS $o"
  [ -f $o ] || $CC -O2 -Ithird -c $f -o $o & done
# the sound engine (src/snd, from the mvc2-mediums-mod port: C, GNU extensions)
for f in src/snd/aica.c src/snd/arm7.c src/snd/snd_drv.c src/snd/snd_nl.c src/snd/naomi_m1.c src/snd/snd_host.c; do o=build/$T/obj/snd_$(basename $f .c).o; OBJS="$OBJS $o"
  if [ ! -f $o ] || [ $f -nt $o ]; then $CC -std=gnu11 -O2 -Isrc/snd -c $f -o $o & fi; done
for f in src/qs/z80.c src/qs/qsound_ctr.c; do o=build/$T/obj/qs_$(basename $f .c).o; OBJS="$OBJS $o"
  if [ ! -f $o ] || [ $f -nt $o ]; then $CC -O2 -c $f -o $o & fi; done
wait
$CXX -o $OUT $OBJS $LIBS
echo built $OUT
