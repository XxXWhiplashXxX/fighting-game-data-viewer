#include "export.h"
#include "../third/miniz.h"
#include <filesystem>
#include <fstream>
#include <cstring>
#include <cmath>
namespace fs = std::filesystem;
static fs::path u8path(const std::string &s) { return fs::path((const char8_t *)s.c_str()); }

bool write_file(const std::string &path, const std::string &text) {
	std::ofstream f(u8path(path), std::ios::binary); if (!f) return false;
	f.write(text.data(), text.size()); return (bool)f;
}
bool make_dirs(const std::string &path) { std::error_code ec; fs::create_directories(u8path(path), ec); return fs::is_directory(u8path(path), ec); }
std::string safe_name(const std::string &s) {
	std::string o;
	for (char c : s) { if (isalnum((unsigned char)c) || c == '-' || c == '_') o += c; else if (c == ' ' || c == '.') o += '_'; }
	while (!o.empty() && o.back() == '_') o.pop_back();
	return o.empty() ? "char" : o;
}

static void be32(std::string &s, uint32_t v) { s += (char)(v >> 24); s += (char)(v >> 16); s += (char)(v >> 8); s += (char)v; }
static void chunk(std::string &out, const char *type, const std::string &data) {
	be32(out, (uint32_t)data.size());
	std::string td = std::string(type, 4) + data;
	out += td;
	be32(out, (uint32_t)mz_crc32(MZ_CRC32_INIT, (const unsigned char *)td.data(), td.size()));
}
static bool png(const std::string &path, int w, int h, int ctype, const std::vector<uint8_t> &rows, const std::string &plte, const std::string &trns) {
	std::string out = "\x89PNG\r\n\x1a\n";
	std::string ih; be32(ih, w); be32(ih, h); ih += (char)8; ih += (char)ctype; ih += '\0'; ih += '\0'; ih += '\0';
	chunk(out, "IHDR", ih);
	if (!plte.empty()) chunk(out, "PLTE", plte);
	if (!trns.empty()) chunk(out, "tRNS", trns);
	mz_ulong cl = mz_compressBound((mz_ulong)rows.size());
	std::string z(cl, '\0');
	if (mz_compress2((unsigned char *)&z[0], &cl, rows.data(), (mz_ulong)rows.size(), 6) != MZ_OK) return false;
	z.resize(cl);
	chunk(out, "IDAT", z);
	chunk(out, "IEND", "");
	return write_file(path, out);
}

bool write_png8(const std::string &path, const Image8 &im, const uint8_t rgba[1024]) {
	std::vector<uint8_t> rows;
	for (int y = 0; y < im.h; y++) { rows.push_back(0); rows.insert(rows.end(), im.px.begin() + y * im.w, im.px.begin() + (y + 1) * im.w); }
	std::string plte, trns;
	for (int i = 0; i < 256; i++) { plte += (char)rgba[4 * i]; plte += (char)rgba[4 * i + 1]; plte += (char)rgba[4 * i + 2]; }
	trns += '\0';   // index 0 transparent (MUGEN's colour 0)
	return png(path, im.w, im.h, 3, rows, plte, trns);
}

bool write_png_rgba(const std::string &path, int w, int h, const uint8_t *rgba) {
	std::vector<uint8_t> rows;
	for (int y = 0; y < h; y++) { rows.push_back(0); rows.insert(rows.end(), rgba + y * w * 4, rgba + (y + 1) * w * 4); }
	return png(path, w, h, 6, rows, "", "");
}

// MUGEN .act: 256 RGB colours stored last to first
bool write_act(const std::string &path, const uint8_t rgba[1024]) {
	std::string s(768, '\0');
	for (int i = 0; i < 256; i++) for (int k = 0; k < 3; k++) s[3 * (255 - i) + k] = (char)rgba[4 * i + k];
	return write_file(path, s);
}

Image8 mirror(const Image8 &im) {
	Image8 o = im;
	for (int y = 0; y < im.h; y++) for (int x = 0; x < im.w; x++) o.px[y * im.w + x] = im.px[y * im.w + im.w - 1 - x];
	o.ox = im.w - im.ox;
	return o;
}

static void conv(const Box &b, const ExportOpts &o, int r[4]) {
	double x1 = b.x - b.w, x2 = b.x + b.w, y1 = b.y - b.h, y2 = b.y + b.h;
	if (o.face_right) { double t = -x2; x2 = -x1; x1 = t; }
	double sx = o.scale_320 ? 320.0 / 384 : 1, sy = o.scale_320 ? 240.0 / 224 : 1;
	r[0] = (int)lround(x1 * sx); r[1] = (int)lround(y1 * sy); r[2] = (int)lround(x2 * sx); r[3] = (int)lround(y2 * sy);
}

std::string frame_clsn_text(Character &c, const Frame &f, const ExportOpts &o) {
	std::string s; char buf[256];
	for (auto &b : f.boxes) if (b.kind == BOX_THROW || b.kind == BOX_CATCH) {
		int r[4]; conv(b, o, r);
		snprintf(buf, sizeof buf, "; %s box %d, %d, %d, %d\n", b.kind == BOX_THROW ? "throw" : "throwable", r[0], r[1], r[2], r[3]); s += buf;
	}
	for (int t = 0; t < 2; t++) {
		int kind = t ? BOX_ATTACK : BOX_HURT; const char *tag = t ? "Clsn1" : "Clsn2";
		std::vector<const Box *> v; for (auto &b : f.boxes) if (b.kind == kind) v.push_back(&b);
		if (v.empty()) continue;
		snprintf(buf, sizeof buf, "%s: %d\n", tag, (int)v.size()); s += buf;
		for (size_t j = 0; j < v.size(); j++) { int r[4]; conv(*v[j], o, r); snprintf(buf, sizeof buf, "  %s[%d] = %d, %d, %d, %d\n", tag, (int)j, r[0], r[1], r[2], r[3]); s += buf; }
	}
	int img = 0; if (f.has_spr) { auto it = c.sprite_no.find(f.spr); if (it != c.sprite_no.end()) img = it->second; }
	snprintf(buf, sizeof buf, f.has_spr ? "0,%d, 0,0, %d\n" : "-1,%d, 0,0, %d\n", f.has_spr ? img : 0, f.dur ? f.dur : -1); s += buf;
	return s;
}

std::string air_text(Game &g, Character &c, const ExportOpts &o, const Anim *only, const std::map<std::pair<int, int>, std::string> *mn) {
	std::string s;
	char buf[512];
	if (!only) {
		s += "; " + c.name + ", " + g.title() + ". Read from your own ROM by the frame viewer.\n";
		s += "; Action number = " + std::to_string(o.action_base) + " + 100 x group + index (the game's own animation slot).\n";
		s += "; Sprites are group 0; the image number is the one the viewer's PNG export uses.\n";
		s += std::string("; Boxes: Clsn1 = attack, Clsn2 = hurt; throw, throwable and push boxes are comments. Units: ") +
			(o.scale_320 ? "320x240 (x*320/384, y*240/224)" : "the game's own pixels (same as the exported sprites)") + ".\n";
		s += std::string("; ") + (o.face_right ? "Facing right (x positive = forward), y negative = up." : "As stored in the game (facing left), y negative = up.") + "\n";
		s += "; Durations are game frames (60 per second). A duration of -1 holds the frame.\n";
	}
	for (auto &G : c.groups)
		for (auto &a : G.anims) {
			if (only && &a != only) continue;
			int num = o.action_base + 100 * a.group + a.index;
			std::string nm = a.name;
			if (mn) { auto it = mn->find({ a.group, a.index }); if (it != mn->end()) nm = it->second + (nm.empty() ? "" : " / " + nm); }
			snprintf(buf, sizeof buf, "\n; %s%s(group %d \"%s\", animation %d)\n[Begin Action %d]\n", nm.c_str(), nm.empty() ? "" : " ", a.group, G.name.c_str(), a.index, num);
			s += buf;
			int nfr = (int)a.frames.size();
			bool any = false;
			for (int i = 0; i < nfr; i++) {
				auto &f = a.frames[i];
				bool last = i == nfr - 1;
				bool mvc2skip = !strcmp(g.key(), "mvc2") && f.dur == 0 && !last;
				if (mvc2skip) continue;   // the game skips frames with no time
				if (i == a.loop && a.loop > 0) s += "Loopstart\n";
				std::vector<const Box *> c1, c2;
				for (auto &b : f.boxes) {
					int r[4]; conv(b, o, r);
					if (b.kind == BOX_THROW || b.kind == BOX_CATCH) {
						snprintf(buf, sizeof buf, "; %s box %d, %d, %d, %d\n", b.kind == BOX_THROW ? "throw" : "throwable", r[0], r[1], r[2], r[3]); s += buf;
					}
					if (b.kind == BOX_HURT) c2.push_back(&b);
					if (b.kind == BOX_ATTACK) c1.push_back(&b);
				}
				for (int t = 0; t < 2; t++) {
					auto &v = t ? c1 : c2;
					if (v.empty()) continue;
					const char *tag = t ? "Clsn1" : "Clsn2";
					snprintf(buf, sizeof buf, "%s: %d\n", tag, (int)v.size()); s += buf;
					for (size_t j = 0; j < v.size(); j++) {
						int r[4]; conv(*v[j], o, r);
						snprintf(buf, sizeof buf, "  %s[%d] = %d, %d, %d, %d\n", tag, (int)j, r[0], r[1], r[2], r[3]); s += buf;
					}
				}
				int img = 0;
				if (f.has_spr) { auto it = c.sprite_no.find(f.spr); if (it != c.sprite_no.end()) img = it->second; }
				int dur = f.dur;
				if (dur == 0) dur = -1;
				if (last && a.loop < 0 && !strcmp(g.key(), "mvc2") ) {} // MvC2 always has a loop target; others: keep the game's time
				if (f.has_spr) snprintf(buf, sizeof buf, "0,%d, 0,0, %d\n", img, dur);
				else snprintf(buf, sizeof buf, "-1,0, 0,0, %d\n", dur);
				s += buf; any = true;
			}
			if (!any) s += "-1,0, 0,0, -1\n";
		}
	return s;
}
