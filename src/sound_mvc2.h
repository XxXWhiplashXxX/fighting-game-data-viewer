// MvC2's voices and sound effects, played through the sound driver in the game's own ROM on the mod's AICA emulation
// (src/snd, from the mvc2-mediums-mod PC port, AGPL-3.0).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace mvc2snd {
// the ROM's address space from the MvC2 reader; false if its sound driver isn't there
bool open(const std::vector<uint8_t> &img);
bool ready();
// sound numbers a character's pack (load type 0-58) or, with -1, the common pack has
std::vector<int> list(int load_type);
// one sound as the game asks for it: stereo 16-bit 44100 Hz, trimmed; false if it makes none
bool render(int load_type, int no, std::vector<int16_t> &out);
bool write_wav(const std::string &path, const std::vector<int16_t> &stereo);
}
