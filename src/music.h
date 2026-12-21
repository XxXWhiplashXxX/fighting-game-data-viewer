// Each game's music as WAV: MvC2's streamed songs (SPSD files in the ROM, AICA ADPCM), and the CPS2 games'
// song numbers played through their sound driver (sound_cps2).
#pragma once
#include <cstdint>
#include <string>
#include <vector>
class Game;
namespace music {
struct Track { std::string name; int id; };
std::vector<Track> list(Game &g);                       // CPS2: found by playing the low sound numbers (a few seconds the first time)
bool render(Game &g, int id, std::vector<int16_t> &out); // stereo 16-bit 44100 Hz; CPS2 songs loop, so they're cut at 2 minutes with a fade
}
