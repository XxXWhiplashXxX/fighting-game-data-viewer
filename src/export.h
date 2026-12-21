#pragma once
#include "core.h"
struct ExportOpts {
	bool face_right = true;     // MUGEN characters face right: mirror sprites and boxes
	bool scale_320 = false;     // boxes in 320x240 units (x*320/384, y*240/224) instead of the game's pixels
	int action_base = 0;        // action number = base + 100*group + index
};
bool write_png8(const std::string &path, const Image8 &im, const uint8_t rgba[1024]);
bool write_png_rgba(const std::string &path, int w, int h, const uint8_t *rgba);
bool write_act(const std::string &path, const uint8_t rgba[1024]);
Image8 mirror(const Image8 &im);
std::string air_text(Game &g, Character &c, const ExportOpts &o, const Anim *only = nullptr,
                     const std::map<std::pair<int, int>, std::string> *move_names = nullptr);
std::string frame_clsn_text(Character &c, const Frame &f, const ExportOpts &o);
bool write_file(const std::string &path, const std::string &text);
bool make_dirs(const std::string &path);
std::string safe_name(const std::string &s);
