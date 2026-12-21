#include "music.h"
#include "core.h"
#include "sound_cps2.h"
#include <map>
#include <cstring>
#include <algorithm>

namespace music {
namespace {
// MvC2's streamed songs: files 0x7c-0x89 of the ROM's file table (am_load.c stream_tbl, sound.c stream_no_tbl)
const struct { uint32_t size, adr; } mvc2_streams[] = {
	{ 0x149ec0, 0x012c2220 }, { 0x1ee900, 0x0140c0e0 }, { 0x133fc0, 0x015fa9e0 }, { 0x17d8c0, 0x0172e9a0 }, { 0x129cc0, 0x018ac260 },
	{ 0xde440, 0x019d5f20 }, { 0x16dec0, 0x01ab4360 }, { 0x101a00, 0x01c22220 }, { 0x8b640, 0x01d23c20 }, { 0x90740, 0x01daf260 },
	{ 0x8b800, 0x01e3f9a0 }, { 0x18740, 0x01ecb1a0 }, { 0xbca00, 0x01ee38e0 }, { 0x247980, 0x01fa02e0 } };

// AICA ADPCM (low nibble first), one channel; state kept across calls
struct Adpcm { int s = 0, step = 0x7f; };
void adpcm(Adpcm &st, const uint8_t *p, size_t n, std::vector<int16_t> &out) {
	static const int qm[8] = { 230, 230, 230, 230, 307, 409, 512, 614 };
	for (size_t i = 0; i < n; i++) for (int h = 0; h < 2; h++) {
		int c = h ? p[i] >> 4 : p[i] & 15, mag = c & 7, d = (st.step * (2 * mag + 1)) >> 3;
		st.s = std::clamp(st.s + ((c & 8) ? -d : d), -32768, 32767);
		st.step = std::clamp((st.step * qm[mag]) >> 8, 0x7f, 0x6000);
		out.push_back((int16_t)st.s);
	}
}
uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

// SPSD: format at 8 (0 16-bit, 1 8-bit, 2/3 ADPCM), channels at 9 (0 mono, 1 stereo), data size at 0x0c, rate at 0x2a,
// tail bytes not played at 0x2e; stereo data alternates 0x2000-byte blocks of each channel (the mod's s3l.c)
bool spsd(const uint8_t *f, size_t fsize, std::vector<int16_t> &out) {
	if (fsize < 0x40 || memcmp(f, "SPSD", 4)) return false;
	int fmt = f[8], chs = f[9] ? 2 : 1; uint32_t size = std::min<uint32_t>(le32(f + 0x0c), (uint32_t)fsize - 0x40);
	int rate = f[0x2a] | f[0x2b] << 8; uint32_t tail = f[0x2e] | f[0x2f] << 8;
	const uint8_t *d = f + 0x40;
	std::vector<int16_t> ch[2]; Adpcm st[2];
	uint32_t per = size / chs, used = per > tail ? per - tail : per;
	for (int c = 0; c < chs; c++) {
		for (uint32_t off = 0; off < used; off += 0x2000) {
			uint32_t n = std::min<uint32_t>(0x2000, used - off);
			const uint8_t *p = chs == 2 ? d + (off / 0x2000) * 0x4000 + (uint32_t)c * std::min<uint32_t>(0x2000, per - off) : d + off;
			if (p + n > f + fsize) break;
			if (fmt >= 2) adpcm(st[c], p, n, ch[c]);
			else if (fmt == 1) for (uint32_t i = 0; i < n; i++) ch[c].push_back((int16_t)((int8_t)p[i] * 256));
			else for (uint32_t i = 0; i + 1 < n; i += 2) ch[c].push_back((int16_t)(p[i] | p[i + 1] << 8));
		}
	}
	if (chs == 1) ch[1] = ch[0];
	size_t n = std::min(ch[0].size(), ch[1].size()); if (!n || rate <= 0) return false;
	double ratio = rate / 44100.0; size_t on = (size_t)(n / ratio);
	out.resize(on * 2);
	for (size_t i = 0; i < on; i++) {
		double p = i * ratio; size_t k = (size_t)p; double fr = p - k; if (k + 1 >= n) { k = n - 2; fr = 1; }
		for (int c = 0; c < 2; c++) out[i * 2 + c] = (int16_t)(ch[c][k] * (1 - fr) + ch[c][k + 1] * fr);
	}
	return true;
}
std::map<std::string, std::vector<int>> cps_songs;
}

std::vector<Track> list(Game &g) {
	std::vector<Track> t;
	if (!strcmp(g.key(), "mvc2")) {
		for (int i = 0; i < (int)(sizeof mvc2_streams / sizeof mvc2_streams[0]); i++) { char b[48]; snprintf(b, sizeof b, "Song %d (file %02X)", i + 1, 0x7c + i); t.push_back({ b, i }); }
		return t;
	}
	const char *set = g.sound_set(); std::string err;
	if (!*set || !cpssnd::open(g.rom_folder, set, err)) return t;
	auto it = cps_songs.find(set);
	if (it == cps_songs.end()) {
		// a song still plays after 8 seconds; sound effects and voices are done by then
		std::vector<int> songs; std::vector<int16_t> o;
		for (int c = 0; c < std::min(0x100, cpssnd::count(set)); c++)
			if (cpssnd::render(set, c, o, 8.0) && o.size() / 2 >= (size_t)(44100 * 7.9)) songs.push_back(c);
		it = cps_songs.emplace(set, songs).first;
	}
	for (int c : it->second) { char b[32]; snprintf(b, sizeof b, "Song %03X", c); t.push_back({ b, c }); }
	return t;
}

bool render(Game &g, int id, std::vector<int16_t> &out) {
	out.clear();
	if (!strcmp(g.key(), "mvc2")) {
		auto *img = g.image(); if (!img || id < 0 || id >= (int)(sizeof mvc2_streams / sizeof mvc2_streams[0])) return false;
		auto &s = mvc2_streams[id]; if (s.adr + s.size > img->size()) return false;
		return spsd(img->data() + s.adr, s.size, out);
	}
	const char *set = g.sound_set(); std::string err;
	if (!*set || !cpssnd::open(g.rom_folder, set, err)) return false;
	if (!cpssnd::render(set, id, out, 120.0)) return false;
	// songs loop for ever: fade the last 5 seconds when it was cut
	size_t n = out.size() / 2, f = 44100 * 5;
	if (n >= (size_t)(44100 * 119) && n > f) for (size_t i = n - f; i < n; i++) { double k = (double)(n - i) / f; out[i * 2] = (int16_t)(out[i * 2] * k); out[i * 2 + 1] = (int16_t)(out[i * 2 + 1] * k); }
	return true;
}
}
