// MvC2's sounds: the ROM's own sound driver and packs, run on the mod's AICA and ARM7 emulation (src/snd).
// A character's voice is requested as the game does (sound.c voice_req): number << 16, the character's bank << 8,
// SEQ_SE; a common sound effect with bank BANK_COMMON (pl_se_req).
#include "sound_mvc2.h"
#include "mvc2_sndtbl.h"
#include "export.h"
#include "snd/mvc2_snd.h"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <filesystem>

namespace mvc2snd {

static const int SEQ_SE = 0xa9, BANK_COMMON = 0x3c;
static const std::vector<uint8_t> *rom;
static uint32_t le32(const uint8_t *p);
static int loaded_lt = -2;
static bool ok;

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static const uint8_t *pack(int lt, uint32_t *size = nullptr) {
	const unsigned *f = lt < 0 ? mvc2_snd_common : mvc2_sndfile[lt];
	if (!rom || f[0] + f[1] > rom->size()) return nullptr;
	const uint8_t *p = rom->data() + f[0];
	if (memcmp(p, "DTPK", 4)) return nullptr;
	if (size) *size = f[1];
	return p;
}

bool open(const std::vector<uint8_t> &img) {
	if (ok && rom == &img) return true;
	rom = &img; ok = false; loaded_lt = -2;
	if (img.size() < mvc2_snd_driver[0] + mvc2_snd_driver[1] || !pack(-1)) return false;
	mvc2_snd_rom(img.data(), (uint32_t)img.size());
	if (nlsndInit(img.data() + mvc2_snd_driver[0], 0x200) != 0) return false;
	if (nlsndPackLoad(pack(-1), 1) != 0) return false;
	const int16_t *o; for (int i = 0; i < 4; i++) mvc2_snd_frame(&o);
	ok = true;
	return true;
}
bool ready() { return ok; }

// the pack's table of sounds (the driver's sound_start): a count, then for each (request type, bank) the offset of
// a list of the sounds by number. The driver gets a request's bytes reversed, so an entry's top half is type << 8 | bank
// and the sound's number picks from its list. Type 0xa9 is SEQ_SE for player 1 (0xaa the same sounds for player 2).
static const uint8_t *sound_list(int lt, int &bank) {
	uint32_t size = 0; const uint8_t *p = pack(lt, &size); if (!p) return nullptr;
	uint32_t t = le32(p + 44); if (!t || t + 8 > size) return nullptr;
	const uint8_t *tab = p + t; int n = tab[0];
	for (int k = 0; k <= n && t + 8 + k * 4 <= size; k++) {
		uint32_t e = le32(tab + 4 + k * 4);
		int type = e >> 24, b = e >> 16 & 0xff;
		if (type != SEQ_SE) continue;
		if (lt < 0 && b != BANK_COMMON) continue;
		if ((e & 0xffff) + 4 > size - t) continue;
		bank = b;
		return tab + (e & 0xffff);
	}
	return nullptr;
}
std::vector<int> list(int lt) {
	std::vector<int> v; int bank;
	const uint8_t *l = sound_list(lt, bank); if (!l) return v;
	for (int no = 0; no <= l[0]; no++) if (le32(l + 4 + no * 4)) v.push_back(no);
	return v;
}

bool render(int lt, int no, std::vector<int16_t> &out) {
	out.clear();
	if (!ok) return false;
	if (lt >= 0 && lt != loaded_lt) {
		const uint8_t *p = pack(lt); if (!p) return false;
		nlsndPackFree(2);
		if (nlsndPackLoad(p, 2) != 0) { loaded_lt = -2; return false; }
		loaded_lt = lt;
	}
	int bank; const uint8_t *l = sound_list(lt, bank);
	if (!l || no > l[0] || !le32(l + 4 + no * 4)) return false;
	const int16_t *o;
	nlsndSeqRequest((uint32_t)no * 0x10000 + (uint32_t)bank * 0x100 + SEQ_SE);
	int quiet = 0; bool heard = false;
	for (int f = 0; f < 60 * 12; f++) {
		int n = mvc2_snd_frame(&o);
		int peak = 0; for (int i = 0; i < n * 2; i++) peak = std::max(peak, std::abs((int)o[i]));
		if (peak > 16) { heard = true; quiet = 0; } else quiet++;
		if (heard || f < 30) out.insert(out.end(), o, o + n * 2);
		if (heard && quiet > 20) break;
		if (!heard && f >= 30) break;
	}
	// let anything still ringing (a loop cut off at the time limit) finish before the next sound
	for (int f = 0; f < 600; f++) { int n = mvc2_snd_frame(&o); int peak = 0; for (int i = 0; i < n * 2; i++) peak = std::max(peak, std::abs((int)o[i])); if (peak <= 16) break; }
	if (!heard) { out.clear(); return false; }
	size_t a = 0, b = out.size();
	while (a + 1 < b && std::abs(out[a]) <= 16 && std::abs(out[a + 1]) <= 16) a += 2;
	while (b > a + 1 && std::abs(out[b - 1]) <= 16 && std::abs(out[b - 2]) <= 16) b -= 2;
	out = std::vector<int16_t>(out.begin() + a, out.begin() + b);
	return true;
}

bool write_wav(const std::string &path, const std::vector<int16_t> &s) {
	std::ofstream f(std::filesystem::u8path(path), std::ios::binary);
	if (!f) return false;
	uint32_t bytes = (uint32_t)s.size() * 2;
	auto w32 = [&](uint32_t v) { f.put(v & 255); f.put(v >> 8 & 255); f.put(v >> 16 & 255); f.put(v >> 24 & 255); };
	auto w16 = [&](uint32_t v) { f.put(v & 255); f.put(v >> 8 & 255); };
	f.write("RIFF", 4); w32(36 + bytes); f.write("WAVEfmt ", 8); w32(16); w16(1); w16(2); w32(44100); w32(44100 * 4); w16(4); w16(16);
	f.write("data", 4); w32(bytes); f.write((const char *)s.data(), bytes);
	return (bool)f;
}

}
