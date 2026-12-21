cmake_minimum_required(VERSION 3.16)
project(FightingGameDataViewer CXX C)
# the sound engine (src/snd, from the mvc2-mediums-mod port) is GNU C: build with GCC or Clang (on Windows, MSYS2 MinGW)
if(MSVC)
	message(FATAL_ERROR "Build with MinGW (MSYS2) or Clang: the sound engine in src/snd uses GNU C.")
endif()
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# SDL3, built static from source
include(FetchContent)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
FetchContent_Declare(SDL3 GIT_REPOSITORY https://github.com/libsdl-org/SDL.git GIT_TAG release-3.4.8 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(SDL3)

add_executable(FightingGameDataViewer WIN32
	src/main.cpp src/rom.cpp src/mvc2.cpp src/cps2.cpp src/export.cpp src/movedata.cpp src/ripper.cpp src/universal.cpp src/mvc2_code.cpp src/sound_mvc2.cpp src/sound_cps2.cpp src/music.cpp
	src/snd/aica.c src/snd/arm7.c src/snd/snd_drv.c src/snd/snd_nl.c src/snd/naomi_m1.c src/snd/snd_host.c src/qs/z80.c src/qs/qsound_ctr.c
	third/imgui.cpp third/imgui_draw.cpp third/imgui_tables.cpp third/imgui_widgets.cpp
	third/imgui_impl_sdl3.cpp third/imgui_impl_sdlrenderer3.cpp
	third/miniz.c third/miniz_tdef.c third/miniz_tinfl.c third/miniz_zip.c)
target_include_directories(FightingGameDataViewer PRIVATE third src/snd)
target_link_libraries(FightingGameDataViewer PRIVATE SDL3::SDL3-static)
if(MINGW)
	target_link_options(FightingGameDataViewer PRIVATE -static -static-libgcc -static-libstdc++)
endif()
