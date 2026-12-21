// Marvel vs. Capcom 2 (NAOMI arcade, mvsc2.zip). Layouts from the decompilation:
// player file = stream_tbl[pl_file_tbl[load_type]] (cells, sprites, colours),
// CHAR_LZ at ic11+0x250000 (Meltw packed: animations, frame boxes, hit boxes).
#include "core.h"
#include "mvc2_names.h"
#include "mvc2_tables.h"
#include <cstring>
#include <algorithm>

static inline uint16_t le16(const uint8_t *p) { return p[0] | p[1] << 8; }
static inline int16_t les16(const uint8_t *p) { return (int16_t)le16(p); }
static inline uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

// Meltw: the game's word LZ (src/pl_char.c)
static std::vector<uint8_t> meltw(const uint8_t *src, size_t avail) {
	std::vector<uint16_t> d;
	size_t s = 0; uint16_t flag = 0, fbit = 0;
	auto w = [&]() -> uint16_t { if (s + 2 > avail) return 0; uint16_t v = le16(src + s); s += 2; return v; };
	while (s < avail && d.size() < (16u << 20)) {
		if (!fbit) { flag = w(); fbit = 0x8000; }
		if (flag & fbit) {
			uint32_t a = w(), l;
			if (a >> 11) { l = a >> 11; a &= 0x7ff; } else l = w();
			if (!a) { if (!l) break; d.insert(d.end(), l, 0); }
			else { if (a > d.size()) break; for (uint32_t k = 0; k < l; k++) d.push_back(d[d.size() - a]); }
		} else d.push_back(w());
		fbit >>= 1;
	}
	std::vector<uint8_t> out(d.size() * 2);
	for (size_t i = 0; i < d.size(); i++) { out[2 * i] = d[i] & 255; out[2 * i + 1] = d[i] >> 8; }
	return out;
}

// lz_unpack (src/pl_char.c): byte LZ for sprite cells
static void lz_unpack(const uint8_t *src, size_t avail, uint8_t *dst, size_t size) {
	size_t s = 0, n = 0; uint8_t flag = 0, bit = 0;
	while (n < size && s < avail) {
		if (!bit) { flag = src[s++]; bit = 0x80; if (s >= avail) break; }
		if (flag & bit) {
			uint8_t c = src[s++]; int cnt = (c & 15) + 2, back = (c >> 4) + 1;
			for (int k = 0; k < cnt && n < size; k++) dst[n] = (n >= (size_t)back) ? dst[n - back] : 0, n++;
		} else dst[n++] = src[s++];
		bit >>= 1;
	}
}

static inline int twiddle(int x, int y) {
	int r = 0;
	for (int k = 0; k < 7; k++) r |= ((y >> k) & 1) << (2 * k) | ((x >> k) & 1) << (2 * k + 1);
	return r;
}

struct Mvc2Char {
	std::vector<uint8_t> file;   // player file
	std::vector<uint8_t> anm;    // unpacked CHAR_LZ
	size_t cells = 0, sprs = 0, cols = 0, ca = 0, fb = 0, hb = 0;
	int nspr = 0;
	std::map<int, std::vector<uint8_t>> cell_cache;
};

class Mvc2 : public Game {
	std::vector<uint8_t> img;    // the ROM board's address space
	std::map<int, Mvc2Char> data;
public:
	const char *key() const override { return "mvc2"; }
	const char *title() const override { return "Marvel vs. Capcom 2 (NAOMI)"; }
	const char *json_name() const override { return "MvC2"; }
	bool has_push_box() const override { return true; }
	const std::vector<uint8_t> *image() const override { return &img; }
	std::string sprite_label(uint32_t spr) const override { return "sprite " + std::to_string(spr); }

	bool open(const std::string &folder, std::string &err) override {
		RomSet r;
		if (!r.open(folder, "mvsc2")) { err = "mvsc2.zip not found"; return false; }
		static const struct { const char *n; uint32_t o; } files[] = {
			{"epr-23085a.ic11", 0}, {"mpr-23048.ic17s", 0x800000}, {"mpr-23049.ic18", 0x1000000}, {"mpr-23050.ic19s", 0x1800000},
			{"mpr-23051.ic20", 0x2000000}, {"mpr-23052.ic21s", 0x2800000}, {"mpr-23053.ic22", 0x3000000}, {"mpr-23054.ic23s", 0x3800000},
			{"mpr-23055.ic24", 0x4000000}, {"mpr-23056.ic25s", 0x4800000}, {"mpr-23057.ic26", 0x5000000}, {"mpr-23058.ic27s", 0x5800000},
			{"mpr-23059.ic28", 0x6000000}, {"mpr-23060.ic29", 0x6800000}, {"mpr-23061.ic30s", 0x7000000}, {"mpr-23083.ic31", 0x7800000} };
		img.assign(0x8800000, 0);
		std::vector<uint8_t> b;
		for (auto &f : files) {
			if (!r.read(f.n, b)) { err = std::string("mvsc2.zip has no ") + f.n + " (needs the arcade set with epr-23085a)"; img.clear(); return false; }
			memcpy(&img[f.o], b.data(), std::min(b.size(), img.size() - f.o));
		}
		memmove(&img[0x400000], &img[0x1200000], 0x400000);
		// from 0x8000000 ic31 and ic32s are one 32-bit wide ROM (ic31's words at 0, 4, 8..., ic32s's at 2, 6...): the sound packs that sit there
		{
			std::vector<uint8_t> a31, a32;
			if (r.read("mpr-23083.ic31", a31) && r.read("mpr-23084.ic32s", a32))
				for (size_t i = 0; i + 1 < std::min(a31.size(), a32.size()) && 0x8000000 + i * 2 + 3 < img.size(); i += 2) {
					memcpy(&img[0x8000000 + i * 2], &a31[i], 2); memcpy(&img[0x8000000 + i * 2 + 2], &a32[i], 2);
				}
		}
		rom_desc = r.zip_path.empty() ? r.dir_path : r.zip_path;
		chars.clear();
		for (int i = 0; i < 59; i++) { Character c; c.id = i; c.name = mvc2_names[i].name; chars.push_back(c); }
		return true;
	}

	Mvc2Char *get(int id) {
		auto it = data.find(id);
		if (it != data.end()) return &it->second;
		Mvc2Char &d = data[id];
		uint32_t a = mvc2_plfile[id][0], n = mvc2_plfile[id][1];
		if (a + n > img.size()) return nullptr;
		d.file.assign(img.begin() + a, img.begin() + a + n);
		auto part = [&](std::vector<uint8_t> &v, int k) -> size_t { return (size_t)le32(&v[4 * k]); };
		d.cells = part(d.file, 0); d.sprs = part(d.file, 1); d.cols = part(d.file, 2);
		uint32_t top = 0x250000; int32_t off = (int32_t)le32(&img[top + 4 * id]);
		d.anm = meltw(&img[top + off], 0x400000 - std::min<size_t>(0x400000, top + off));
		if (d.anm.size() < 64) return nullptr;
		d.ca = part(d.anm, 0); d.fb = part(d.anm, 1); d.hb = part(d.anm, 2);
		d.nspr = (int)(le32(&d.file[d.sprs]) / 4);
		return &d;
	}

	bool load(Character &c) override {
		if (c.loaded) return c.error.empty();
		c.loaded = true;
		Mvc2Char *d = get(c.id);
		if (!d) { c.error = "could not unpack this character"; return false; }
		const NmChar &nm = mvc2_names[c.id];
		std::vector<uint8_t> &A = d->anm;
		size_t ca = d->ca;
		uint32_t ofs = c.id == 0x34 ? 0x200 : 0x100;
		auto ok = [&](size_t p, size_t n) { return p + n <= A.size(); };
		for (int g = 0; g < nm.ngroups; g++) {
			Group G; G.name = nm.groups[g].name;
			if (!ok(ca + ofs + 4 * g, 4)) break;
			size_t gt = ca + le32(&A[ca + ofs + 4 * g]);
			for (int n = 0; n < nm.groups[g].n; n++) {
				Anim an; an.group = g; an.index = n;
				const char *s = nm.groups[g].anims[n];
				if (!s || !*s) continue;   // empty slot in the game's table
				an.effect = s[0] == '!';
				an.name = an.effect ? s + 1 : s;
				std::string gn = G.name;
				an.stance = (gn.find("crouch") != std::string::npos) ? 1 : (gn.find("jump") != std::string::npos || gn.find("air") != std::string::npos) ? 2 : 0;
				if (!ok(gt + 4 * n, 4)) continue;
				size_t start = ca + le32(&A[gt + 4 * n]);
				an.addr = (uint32_t)(start - ca);
				int fs = an.effect ? 8 : 20;
				size_t p = start;
				for (int k = 0; k < 400 && ok(p, fs); k++, p += fs) {
					const uint8_t *f = &A[p];
					Frame fr; fr.addr = (uint32_t)(p - ca);
					fr.dur = f[2]; fr.spr = le16(f + 4); fr.se = f[12]; fr.atk_flag = f[10];
					fr.has_spr = (int)fr.spr < d->nspr;
					fr.raw = hex_bytes(f, fs);
					if (!an.effect) {
						fr.boxrow = le16(f + 18);
						add_boxes(*d, fr);
					}
					an.frames.push_back(fr);
					if (f[3] & 0x80) {
						if (ok(p + fs, 4)) {
							int64_t lo = (int64_t)ca + le32(&A[p + fs]);
							int64_t idx = (lo - (int64_t)start);
							if (idx >= 0 && idx % fs == 0 && idx / fs <= k) an.loop = (int)(idx / fs);
						}
						break;
					}
				}
				G.anims.push_back(an);
			}
			c.groups.push_back(G);
		}
		for (int i = 0; i < d->nspr; i++) { c.sprites.push_back(i); c.sprite_no[i] = i; }
		c.npal = 6;
		for (int i = 0; i < 6; i++) c.pal_names.push_back("Colour " + std::to_string(i + 1));
		return true;
	}

	void add_boxes(Mvc2Char &d, Frame &fr) {
		auto &A = d.anm;
		size_t r = d.fb + 16 * (size_t)fr.boxrow;
		if (r + 16 > A.size()) return;
		int16_t v[8]; for (int i = 0; i < 8; i++) v[i] = les16(&A[r + 2 * i]);
		auto box = [&](int kind, int id) {
			id &= 0x1fff; if (!id) return;
			size_t b = d.hb + 8 * (size_t)id; if (b + 8 > A.size()) return;
			Box x{ kind, les16(&A[b]), les16(&A[b + 2]), les16(&A[b + 4]), les16(&A[b + 6]), id };
			if (!x.w && !x.h) return;
			fr.boxes.push_back(x);
		};
		for (int i = 2; i < 5; i++) box(BOX_HURT, v[i]);
		if (v[5] > 0) box(BOX_HURT, v[5]);
		box(BOX_ATTACK, v[0]);
		if (v[1] > 0) box(BOX_ATTACK, v[1]);
		if (v[1] < 0) box(BOX_THROW, v[1]);
		box(BOX_CATCH, v[6]);
	}

public:
	bool hit_rows(Character &c, std::vector<std::vector<uint8_t>> &out) override {
		Mvc2Char *d = get(c.id); if (!d) return false;
		auto &A = d->anm;
		size_t p3 = le32(&A[12]), p4 = le32(&A[16]);
		size_t end = (p4 > p3 && p4 <= A.size()) ? p4 : A.size();
		out.clear();
		for (size_t p = p3; p + 28 <= end && out.size() < 512; p += 28) out.emplace_back(A.begin() + p, A.begin() + p + 28);
		return true;
	}
	// push box for a stance (hit_box_tbl[252 + stance], y mirrored as in hit_box_disp)
	bool push_box(int id, int stance, Box &out) {
		Mvc2Char *d = get(id); if (!d) return false;
		size_t b = d->hb + 8 * (size_t)(252 + stance); if (b + 8 > d->anm.size()) return false;
		auto &A = d->anm;
		out = Box{ BOX_PUSH, les16(&A[b]), les16(&A[b + 2]), -les16(&A[b + 4]), les16(&A[b + 6]), 252 + stance };
		return out.w || out.h;
	}

	const std::vector<uint8_t> &cell(Mvc2Char &d, int no, int &dw, int &dh, int &tw, int &th) {
		auto &F = d.file;
		size_t base = d.cells;
		size_t o = base + le32(&F[base + 4 * (size_t)no]);
		static std::vector<uint8_t> empty;
		if (o + 4 > F.size()) { dw = dh = tw = th = 0; return empty; }
		const uint8_t *c = &F[o];
		dw = c[0] * 8; dh = c[1] * 8; tw = c[2] * 8; th = c[3] * 8;
		auto it = d.cell_cache.find(no);
		if (it != d.cell_cache.end()) return it->second;
		std::vector<uint8_t> raw(tw * th / 2 + 1), px(tw * th);
		lz_unpack(c + 4, F.size() - o - 4, raw.data(), tw * th / 2);
		int s = std::min(tw, th);
		if (s > 0)
			for (int y = 0; y < th; y++)
				for (int x = 0; x < tw; x++) {
					int blk = (tw <= th) ? y / s : x / s;
					int i = blk * s * s + twiddle(x % s, y % s);
					uint8_t v = raw[i >> 1]; v = (i & 1) ? v >> 4 : v & 15;
					px[y * tw + x] = v;
				}
		return d.cell_cache[no] = px;
	}

	bool render(Character &c, uint32_t spr, Image8 &out) override {
		Mvc2Char *d = get(c.id); if (!d || (int)spr >= d->nspr) return false;
		auto &F = d->file;
		size_t p = d->sprs + le32(&F[d->sprs + 4 * (size_t)spr]);
		if (p + 2 > F.size()) return false;
		int cnt = le16(&F[p]); p += 2;
		struct Pc { int x, y, attr, cell; };
		std::vector<Pc> pcs; int ox = 0, oy = 0;
		int x0 = 1 << 30, y0 = 1 << 30, x1 = -(1 << 30), y1 = -(1 << 30);
		for (int k = 0; k < cnt && p + 8 <= F.size(); k++, p += 8) {
			ox -= les16(&F[p]); oy -= les16(&F[p + 2]);
			Pc pc{ ox, oy, le16(&F[p + 4]), le16(&F[p + 6]) };
			int dw, dh, tw, th; cell(*d, pc.cell, dw, dh, tw, th);
			if (!dw || !dh) continue;
			pcs.push_back(pc);
			x0 = std::min(x0, ox); y0 = std::min(y0, oy); x1 = std::max(x1, ox + dw); y1 = std::max(y1, oy + dh);
		}
		if (pcs.empty()) { out = Image8(); out.w = out.h = 1; out.px.assign(1, 0); return true; }
		out.w = x1 - x0; out.h = y1 - y0; out.ox = -x0; out.oy = -y0; out.px.assign(out.w * out.h, 0);
		for (auto &pc : pcs) {
			int dw, dh, tw, th; auto &px = cell(*d, pc.cell, dw, dh, tw, th);
			int line = (pc.attr & 0x3ff) >> 4;
			int slot = line < 8 ? line : 8 + (line & 7);
			for (int y = 0; y < dh; y++) {
				int yy = (pc.attr & 0x4000) ? dh - 1 - y : y;
				int sy = th - 1 - yy; if (sy < 0 || sy >= th) continue;
				for (int x = 0; x < dw; x++) {
					int sx = (pc.attr & 0x8000) ? dw - 1 - x : x; if (sx >= tw) continue;
					uint8_t v = px[sy * tw + sx]; if (!v) continue;
					out.px[(pc.y - y0 + y) * out.w + (pc.x - x0 + x)] = (uint8_t)(slot * 16 + v);
				}
			}
		}
		return true;
	}

	void palette(Character &c, int idx, uint8_t rgba[1024]) override {
		memset(rgba, 0, 1024);
		Mvc2Char *d = get(c.id);
		for (int s = 8; s < 16; s++) for (int v = 1; v < 16; v++) {   // lines the character file has no colours for: grey ramp
			uint8_t g = (uint8_t)(40 + v * 13); uint8_t *o = rgba + 4 * (s * 16 + v); o[0] = g; o[1] = g; o[2] = (uint8_t)std::min(255, g + 30); o[3] = 255;
		}
		if (!d) return;
		auto &F = d->file;
		for (int line = 0; line < 8; line++)
			for (int v = 1; v < 16; v++) {
				size_t a = d->cols + 2 * ((size_t)idx * 0x80 + line * 16 + v);
				if (a + 2 > F.size()) continue;
				uint16_t cc = le16(&F[a]);
				uint8_t *o = rgba + 4 * (line * 16 + v);
				o[0] = ((cc >> 8) & 15) * 17; o[1] = ((cc >> 4) & 15) * 17; o[2] = (cc & 15) * 17; o[3] = 255;
			}
	}
};

std::unique_ptr<Game> make_mvc2() { return std::make_unique<Mvc2>(); }
bool mvc2_push_box(Game *g, int id, int stance, Box &out) { return static_cast<Mvc2 *>(g)->push_box(id, stance, out); }
