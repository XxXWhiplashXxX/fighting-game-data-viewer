// The CPS2 games' sounds, played through each game's own Z80 sound driver on a QSound emulation
// (src/qs: superctr's DL-1425 core, BSD-3; superzazu's Z80, MIT).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace cpssnd {
// set = the zip name (mvsc, xmvsf, mshvsf, msh, xmcota); false if its sound ROMs aren't there
bool open(const std::string &folder, const std::string &set, std::string &err);
bool ready(const std::string &set);
// one sound command as the 68000 queues it: stereo 16-bit 44100 Hz, trimmed; false if it makes none
bool render(const std::string &set, int code, std::vector<int16_t> &out, double max_sec = 6.0);
// codes that make a sound (found by trying them all once; slow the first time, then cached)
const std::vector<int> &list(const std::string &set);
int count(const std::string &set);   // sound numbers the driver has
}
