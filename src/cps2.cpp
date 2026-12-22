// The five CPS2 Marvel games. Data reads need no decryption: the program ROMs, put together
// and byte-swapped, are the 68000's data view. Graphics: LOAD64_WORD 13,15,17,19 / 14,16,18,20
// then MAME's cps2 unshuffle on each 2 MB bank; 16x16 tiles, 4 planes, pen 15 clear.
#include "core.h"
#include "old_seen.h"
#include <cstring>
#include <algorithm>
#include <set>
#include <map>

struct CpsCfg {
	const char *key, *title, *json, *set, *gfx;
	const char *prog[8];        // expected names of program ROMs 03..10 (others with the same number are accepted)
	int fmt;                    // 16: MvC1/XvSF/MSHvSF, 32: MSH, 8: COTA
	bool bank_byte; uint32_t bank;
	uint32_t pal, pal_stride; int pal_lines, pbase;
	uint32_t dir, fb_list, hb_list;  // fb_list 0: boxes are in the frame (MSH/COTA)
	uint32_t fx_pal; int fx_line;    // fixed effect palette line (MvC1)
	int nchars;
	const char *const *names;
	bool mvc1_groups;
	uint32_t hit_list;          // attack row pointers, u32 per character id, 32-byte rows
};

static const char *const n_mvc1[] = { "Special partners", "War Machine", "Captain America", "Hulk", "Wolverine", "Gambit", "Venom", "Spider-Man",
	"Roll", "Ryu", "Captain Commando", "Chun-Li", "Jin", "Zangief", "Strider Hiryu", "Morrigan", "Mega Man", "Onslaught",
	"Red Venom", "Orange Hulk", "Gold War Machine", "Shadow Lady", "Lilith" };
static const char *const n_xvsf[] = { "Wolverine", "Cyclops", "Storm", "Rogue", "Gambit", "Sabretooth", "Juggernaut", "Magneto", "Apocalypse",
	"Ryu", "Ken", "Chun-Li", "Dhalsim", "Zangief", "M. Bison", "Akuma", "Charlie", "Cammy", "Chun-Li (alt outfit)" };
static const char *const n_mshvsf[] = { "(id 0, Apocalypse head?)", "Cyclops", "Captain America", "Hulk", "Wolverine", "Shuma-Gorath", "Omega Red",
	"Spider-Man", "Blackheart", "Ryu", "Ken", "Chun-Li", "Dhalsim", "Zangief", "M. Bison", "Akuma", "Sakura", "Norimaro", "Dan",
	"Cyber-Akuma", "Mech-Zangief", "Dark Sakura", "Shadow", "U.S. Agent", "Mephisto", "Armored Spider-Man" };
static const char *const n_msh[] = { "Spider-Man", "Captain America", "Hulk", "Iron Man", "Wolverine", "Psylocke", "Blackheart", "Shuma-Gorath",
	"Juggernaut", "Magneto", "Dr. Doom", "Thanos", "Anita" };
static const char *const n_cota[] = { "Wolverine", "Psylocke", "Colossus", "Cyclops", "Storm", "Iceman", "Spiral", "Silver Samurai", "Omega Red",
	"Sentinel", "Juggernaut", "Magneto", "Akuma" };

// MvC1 special partners by animation group (id 0). Names with "?" are guesses from the sprites.
static const char *const partner_names[] = { "Ton-Pooh?", "Juggernaut", "Magneto", "Psylocke?", "Cyclops", "Colossus", "Unknown Soldier",
	"Lou?", "Arthur", "Saki?", "Michelle Heart", "Thor", "Storm", "Rogue", "Iceman", "Pure & Fur?", "U.S. Agent", "Devilot?",
	"partner 18 (orange dome)", "Jubilee", "Shadow?", "Sentinel", "partner 22 (black copy of 0)" };
// their tile banks (picked by how well tiles join, checked by eye; the seam test got 6 and 14 wrong)
static const int partner_banks[] = { 2, 1, 2, 2, 3, 2, 1, 2, 2, 1, 2, 1, 0, 0, 0, 1, 0, 1, 0, 0, 1, 2, 0 };

static const CpsCfg cfgs[] = {
	{ "mvc1", "Marvel vs. Capcom (CPS2)", "MvC1", "mvsc", "mvc", { "mvce.03a", "mvce.04a", "mvc.05a", "mvc.06a", "mvc.07", "mvc.08", "mvc.09", "mvc.10" },
	  16, true, 0xe67c8, 0x1c7268, 0x60, 3, 0, 0xe676c, 0xe6852, 0xe67f6, 0x1d90e4, 14, 23, n_mvc1, true, 0xe68ae },
	{ "xvsf", "X-Men vs. Street Fighter (CPS2)", "XvSF", "xmvsf", "xvs", { "xvse.03f", "xvse.04f", "xvs.05a", "xvs.06a", "xvs.07", "xvs.08", "xvs.09", "" },
	  16, true, 0x8a964, 0x1145a8, 0x60, 3, 12, 0x8a918, 0x8a9d6, 0x8a98a, 0, 0, 19, n_xvsf, true, 0x8aa22 },
	{ "mshvsf", "Marvel Super Heroes vs. Street Fighter (CPS2)", "MSHvSF", "mshvsf", "mvs", { "mvse.03f", "mvse.04f", "mvs.05a", "mvs.06a", "mvs.07b", "mvs.08a", "mvs.09b", "mvs.10b" },
	  16, true, 0x1374de, 0x1f172e, 0x60, 3, 12, 0x137476, 0x13757a, 0x137512, 0, 0, 26, n_mshvsf, true, 0x1375e2 },
	{ "msh", "Marvel Super Heroes (CPS2)", "MSH", "msh", "msh", { "mshe.03e", "mshe.04e", "msh.05", "msh.06b", "msh.07a", "msh.08a", "msh.09a", "msh.10b" },
	  32, false, 0x9e732, 0x160d2e, 0x80, 3, 12, 0x9e6fe, 0, 0x9e74c, 0, 0, 13, n_msh, false, 0x9e780 },
	{ "cota", "X-Men: Children of the Atom (CPS2)", "COTA", "xmcota", "xmn", { "xmne.03f", "xmne.04f", "xmne.05b", "xmn.06a", "xmn.07a", "xmn.08a", "xmn.09a", "xmne.10b" },
	  8, false, 0xc151e, 0x3362, 0x80, 4, 12, 0xc14ea, 0, 0xc1538, 0, 0, 13, n_cota, false, 0xc156c },
};
int cps2_count() { return 5; }

static const char *const mvc1_group_names[] = { "stand", "jump", "dash", "crouch", "turn", "guard", "air_guard", "group 7", "stand_p", "stand_k",
	"crouch_p", "crouch_k", "jump_p", "jump_k", "damage", "dizzy", "catch", "caught", "get_up", "appear", "win",
	"extra?", "special?", "super?", "effect?" };

static bool num_match(const std::string &n, int num) {
	auto d = n.find_last_of('.'); if (d == std::string::npos || d + 3 > n.size()) return false;
	if (!isdigit((unsigned char)n[d + 1]) || !isdigit((unsigned char)n[d + 2])) return false;
	if ((n[d + 1] - '0') * 10 + (n[d + 2] - '0') != num) return false;
	for (size_t i = d + 3; i < n.size(); i++) if (!isalpha((unsigned char)n[i])) return false;
	return true;
}

static void unshuffle(uint64_t *buf, int len) {
	if (len == 2) return;
	len /= 2;
	unshuffle(buf, len); unshuffle(buf + len, len);
	for (int i = 0; i < len / 2; i++) std::swap(buf[len / 2 + i], buf[len + i]);
}

class Cps2 : public Game {
	const CpsCfg &C;
	std::vector<uint8_t> prog, gfx;
public:
	Cps2(int w) : C(cfgs[w]) {}
	const char *key() const override { return C.key; }
	const char *title() const override { return C.title; }
	const char *json_name() const override { return C.json; }
	std::string sprite_label(uint32_t spr) const override { char b[32]; snprintf(b, sizeof b, "sprite record 0x%06x", spr); return b; }

	const std::vector<uint8_t> *image() const override { return &prog; }   // the 68000's data view
	uint16_t u16(uint32_t a) const { return a + 2 <= prog.size() ? (uint16_t)(prog[a] << 8 | prog[a + 1]) : 0; }
	int16_t s16(uint32_t a) const { return (int16_t)u16(a); }
	int8_t s8(uint32_t a) const { return a < prog.size() ? (int8_t)prog[a] : 0; }
	uint32_t u32(uint32_t a) const { return ((uint32_t)u16(a) << 16 | u16(a + 2)) & 0xffffff; }

	const char *sound_set() const override { return C.set; }
	bool open(const std::string &folder, std::string &err) override {
		RomSet r;
		if (!r.open(folder, C.set)) { err = std::string(C.set) + ".zip not found"; return false; }
		prog.assign(0x400000, 0);
		std::vector<uint8_t> b;
		for (int k = 0; k < 8; k++) {
			std::string want = C.prog[k];
			if (want.empty()) continue;
			std::string got;
			for (auto &n : r.names) if (n == want) got = n;
			if (got.empty()) for (auto &n : r.names) if (num_match(n, 3 + k)) { got = n; break; }
			if (got.empty() || !r.read(got, b)) { err = std::string(C.set) + ".zip has no program ROM " + want; return false; }
			for (size_t i = 0; i + 1 < b.size() && k * 0x80000 + i + 1 < prog.size(); i += 2) {
				prog[k * 0x80000 + i] = b[i + 1]; prog[k * 0x80000 + i + 1] = b[i];
			}
		}
		// graphics
		static const int order[8] = { 13, 15, 17, 19, 14, 16, 18, 20 };
		std::vector<uint8_t> parts[8];
		size_t each = 0;
		for (int k = 0; k < 8; k++) {
			std::string got;
			for (auto &n : r.names) if (n == std::string(C.gfx) + "." + std::to_string(order[k]) + "m") got = n;
			if (got.empty()) for (auto &n : r.names) if (num_match(n, order[k])) { got = n; break; }
			if (got.empty() || !r.read(got, parts[k])) { err = std::string(C.set) + ".zip has no graphics ROM " + C.gfx + "." + std::to_string(order[k]) + "m"; return false; }
			each = parts[k].size();
		}
		gfx.assign(each * 8, 0);
		for (int g = 0; g < 2; g++) {
			uint8_t *o = &gfx[g * each * 4];
			for (size_t w = 0; w < each / 2; w++)
				for (int f = 0; f < 4; f++) { o[w * 8 + f * 2] = parts[g * 4 + f][w * 2]; o[w * 8 + f * 2 + 1] = parts[g * 4 + f][w * 2 + 1]; }
		}
		uint64_t *q = (uint64_t *)gfx.data();
		size_t bank = 0x200000 / 8;
		for (size_t i = 0; i + bank <= gfx.size() / 8; i += bank) unshuffle(q + i, (int)bank);
		rom_desc = r.zip_path.empty() ? r.dir_path : r.zip_path; rom_folder = folder;
		chars.clear();
		for (int i = 0; i < C.nchars; i++) { Character c; c.id = i; c.name = C.names[i]; chars.push_back(c); }
		// sanity check: the animation directory should point inside the ROM
		uint32_t dp = u32(C.dir);
		if (dp < 0x400 || dp >= 0x400000) { err = std::string(C.set) + ".zip is a version this viewer doesn't know (needs " + C.prog[0] + ")"; return false; }
		return true;
	}

	int off(uint32_t a) const { return C.fmt == 8 ? (int)s16(a) : (int)u16(a); }

	int count_entries(uint32_t base, int cap) {
		int i = 0, mn = 1 << 30;
		while (i * 2 < mn && i < cap) { int o = off(base + 2 * i); if (o > 0) mn = std::min(mn, o); i++; }
		return i;
	}

	uint32_t sprite_of(uint32_t p, uint32_t &rec) const {
		if (C.fmt == 8) { rec = u32(p); return u32(rec); }
		rec = p; return u32(p + 4);
	}

	bool sprite_ok(uint32_t sp) const {
		if (!sp) return true;
		if (sp < 0x400 || sp + 10 > prog.size()) return false;
		if (C.fmt == 8) { int pp = u32(sp + 6); return u16(sp) < 256 && pp >= 0x400 && pp < (int)prog.size(); }
		int typ = u16(sp);
		if (typ == 4) return true;
		uint32_t pp = u32(sp + 6);
		return (typ == 0 || typ == 2) && pp >= 0x400 && pp < prog.size();
	}

	void box_at(uint32_t hb, int kind, int id, Frame &fr) {
		id &= 0x1fff; if (!id || !hb) return;
		uint32_t b = hb + 8 * id; if (b + 8 > prog.size()) return;
		Box x{ kind, s16(b), s16(b + 2), s16(b + 4), s16(b + 6), id };
		if (!x.w && !x.h) return;
		fr.boxes.push_back(x);
	}

	bool load(Character &c) override {
		if (c.loaded) return c.error.empty();
		c.loaded = true;
		uint32_t dp = u32(C.dir + 4 * c.id);
		if (dp < 0x400 || dp >= prog.size()) { c.error = "no animation table"; return false; }
		uint32_t fb = C.fb_list ? u32(C.fb_list + 4 * c.id) : 0;
		uint32_t hb = C.hb_list ? u32(C.hb_list + 4 * c.id) : 0;
		int ng = count_entries(dp, 64);
		std::vector<uint32_t> gts;
		for (int g = 0; g < ng; g++) gts.push_back(dp + off(dp + 2 * g));
		std::set<uint32_t> starts(gts.begin(), gts.end());
		std::set<uint32_t> sprs;
		for (int g = 0; g < ng; g++) {
			Group G;
			if (C.mvc1_groups && g < (int)(sizeof mvc1_group_names / sizeof *mvc1_group_names)) G.name = mvc1_group_names[g];
			else G.name = "group " + std::to_string(g);
			uint32_t gt = gts[g];
			auto nx = starts.upper_bound(gt);
			int lim = nx != starts.end() ? (int)((*nx - gt) / 2) : 400;
			int na = std::min(lim, count_entries(gt, 400));
			for (int n = 0; n < na; n++) {
				Anim an; an.group = g; an.index = n;
				uint32_t p = gt + off(gt + 2 * n);
				an.addr = p;
				bool good = false;
				for (int k = 0; k < 300; k++, p += C.fmt) {
					if (p + C.fmt > prog.size()) break;
					Frame fr; fr.addr = p;
					uint32_t rec; uint32_t sp = sprite_of(p, rec);
					if (!sprite_ok(sp) || rec + 32 > prog.size()) break;
					fr.spr = sp; fr.has_spr = sp != 0;
					bool end;
					if (C.fmt == 8) { fr.dur = prog[p + 7]; end = prog[p + 6] & 0x80; }
					else { fr.dur = prog[p + 3]; end = prog[p + 2] & 0x80; }
					fr.raw = hex_bytes(&prog[p], C.fmt);
					if (C.fmt == 8) fr.raw += "  | record " + hex_bytes(&prog[rec], 32);
					if (C.fmt == 16) {
						fr.boxrow = prog[p + 15];
						uint32_t r = fb + 16 * fr.boxrow;
						if (fb && r + 16 <= prog.size()) {
							int16_t v[7]; for (int i = 0; i < 7; i++) v[i] = s16(r + 2 * i);
							for (int i = 2; i < 5; i++) box_at(hb, BOX_HURT, v[i], fr);
							if (v[5] > 0) box_at(hb, BOX_HURT, v[5], fr);
							box_at(hb, BOX_ATTACK, v[0], fr);
							if (v[1] > 0) box_at(hb, BOX_ATTACK, v[1], fr);
							if (v[1] < 0) box_at(hb, BOX_THROW, v[1], fr);
							box_at(hb, BOX_CATCH, v[6], fr);
						}
					} else {
						int a1 = s16(rec + 16), a2 = s16(rec + 18);
						for (int j = 0; j < 3; j++) box_at(hb, BOX_HURT, s16(rec + 20 + 2 * j), fr);
						box_at(hb, BOX_ATTACK, a1, fr);
						if (a2 > 0) box_at(hb, BOX_ATTACK, a2, fr);
						if (a2 < 0) box_at(hb, BOX_THROW, a2, fr);
					}
					an.frames.push_back(fr);
					if (end) { good = true; break; }
				}
				if (!good || an.frames.empty()) continue;
				for (auto &f : an.frames) if (f.has_spr) sprs.insert(f.spr);
				G.anims.push_back(an);
			}
			c.groups.push_back(G);
		}
		int i = 0;
		for (auto s : sprs) { c.sprites.push_back(s); c.sprite_no[s] = i++; }
		// sounds seen on frames in play
		for (auto &e : oldseen::snds) if (e.game && !strcmp(e.game, C.key) && e.ch == c.id && e.group < (int)c.groups.size())
			for (auto &a : c.groups[e.group].anims) if (a.index == e.anim && e.frame < (int)a.frames.size()) a.frames[e.frame].cps_se = e.code;
		if (is_partners(c)) {
			partner_grp_bank.clear();
			for (int g = 0; g < (int)c.groups.size(); g++) {
				auto &G = c.groups[g];
				G.name = g < (int)(sizeof partner_names / sizeof *partner_names) ? partner_names[g] : "partner " + std::to_string(g);
				int b = g < (int)(sizeof partner_banks / sizeof *partner_banks) ? partner_banks[g] << 13 : partner_bank(G);
				partner_grp_bank.push_back(b);
				for (auto &a : G.anims) for (auto &f : a.frames) if (f.has_spr) spr_bank[f.spr] = b;
			}
			c.npal = 2 * (int)c.groups.size();
			for (auto &G : c.groups) { c.pal_names.push_back(G.name + " P1"); c.pal_names.push_back(G.name + " P2"); }
			return true;
		}
		// costumes: the palette table's entries are packed, so the gap to the next one says how many
		uint32_t pa = u32(C.pal + 4 * c.id), pn = u32(C.pal + 4 * (c.id + 1));
		int np = (pn > pa) ? (int)((pn - pa + C.pal_stride - 32 * C.pal_lines) / C.pal_stride) : 2;
		if (np < 1 || np > 8) np = 2;
		c.npal = np;
		for (int k = 0; k < np; k++) c.pal_names.push_back(k == 0 ? "P1" : k == 1 ? "P2" : "Colour " + std::to_string(k + 1));
		return true;
	}

	bool hit_rows(Character &c, std::vector<std::vector<uint8_t>> &out) override {
		out.clear();
		uint32_t p = u32(C.hit_list + 4 * c.id);
		if (p < 0x400 || p >= prog.size()) return false;
		uint32_t end = p + 32 * 200;   // rows run up to the next character's table
		for (int i = 0; i < C.nchars; i++) { uint32_t q = u32(C.hit_list + 4 * i); if (q > p && q < end) end = q; }
		for (uint32_t a = p; a + 32 <= end && a + 32 <= prog.size(); a += 32) out.emplace_back(prog.begin() + a, prog.begin() + a + 32);
		return true;
	}

	struct Piece { int x, y, code, attr; };
	std::vector<Piece> pieces(uint32_t sp) const {
		std::vector<Piece> out;
		if (!sp) return out;
		int cnt, typ;
		if (C.fmt == 8) { cnt = u16(sp); typ = u16(sp + 2); } else { typ = u16(sp); cnt = u16(sp + 2); }
		if (typ == 4) return out;
		int attr = 0; uint32_t pp, a;
		if (typ == 0) { attr = u16(sp + 4); pp = u32(sp + 6); a = sp + 10; }
		else { cnt = u16(sp + 4) + 1; pp = u32(sp + 6); a = sp + 10; }
		if (cnt > 256) return out;
		int mode = u16(pp); pp += 2;
		int x = 0, y = 0;
		for (int k = 0; k < cnt; k++) {
			if (mode == 0 || k == 0) { x += s16(pp); y += s16(pp + 2); pp += 4; }
			else { x += s8(pp); y += s8(pp + 1); pp += 2; }
			Piece pc;
			if (typ == 0) { pc.code = u16(a); pc.attr = attr; a += 2; }
			else { pc.code = u16(a); pc.attr = u16(a + 2); a += 4; }
			pc.x = x; pc.y = y;
			out.push_back(pc);
		}
		return out;
	}

	int bank(int id) const {
		if (C.bank_byte) { static const int b[4] = { 0, 0x2000, 0x4000, 0x6000 }; return b[(prog[C.bank + id * 2 + 1] / 2) & 3]; }
		return u16(C.bank + id * 2);
	}

	// MvC1's id 0 holds the special partners: one animation group each, their own colours
	// (palette table entry 89 + group; the game puts them in lines 6-8) and their own tile bank (picked by look, see partner_bank)
	bool is_partners(const Character &c) const { return !strcmp(C.key, "mvc1") && c.id == 0; }
	std::map<uint32_t, int> spr_bank;
	std::vector<int> partner_grp_bank;

	bool render(Character &c, uint32_t sp, Image8 &out) override {
		int yb = bank(c.id), pb = C.pbase;
		if (is_partners(c)) { auto it = spr_bank.find(sp); if (it != spr_bank.end()) yb = it->second; }
		return render_yb(sp, yb, pb, out);
	}

	// how well neighbouring tiles of a sprite's blocks join up with tile bank yb (wrong banks give unrelated tiles)
	int tpx(size_t code, int x, int y) const {
		if (code >= gfx.size() / 128) return -1;
		const uint8_t *bb = &gfx[code * 128 + 8 * y + (x >> 3) * 4]; int m = 0x80 >> (x & 7);
		return ((bb[3] & m) ? 8 : 0) | ((bb[2] & m) ? 4 : 0) | ((bb[1] & m) ? 2 : 0) | ((bb[0] & m) ? 1 : 0);
	}
	void seam_score(uint32_t sp, int yb, long &same, long &tot) {
		for (auto &p : pieces(sp)) {
			int nx = ((p.attr >> 8) & 15) + 1, ny = ((p.attr >> 12) & 15) + 1;
			int base = p.code + ((yb & 0x6000) << 3);
			auto code = [&](int i, int j) { return (size_t)((base & ~0xf) + ((base + i) & 0xf) + 16 * j); };
			for (int j = 0; j < ny; j++) for (int i = 0; i < nx; i++) {
				for (int k = 0; k < 16; k++) {
					if (i + 1 < nx) { int a = tpx(code(i, j), 15, k), b = tpx(code(i + 1, j), 0, k); if (a < 0 || b < 0) { tot++; continue; } if (a != 15 || b != 15) { tot++; if (a == b || (a != 15 && b != 15 && abs(a - b) <= 2)) same++; } }
					if (j + 1 < ny) { int a = tpx(code(i, j), k, 15), b = tpx(code(i, j + 1), k, 0); if (a < 0 || b < 0) { tot++; continue; } if (a != 15 || b != 15) { tot++; if (a == b || (a != 15 && b != 15 && abs(a - b) <= 2)) same++; } }
				}
			}
		}
	}

	int partner_bank(const Group &G) {
		std::vector<uint32_t> ss;
		for (auto &a : G.anims) for (auto &f : a.frames) if (f.has_spr && std::find(ss.begin(), ss.end(), f.spr) == ss.end()) ss.push_back(f.spr);
		if (ss.size() > 12) ss.resize(12);
		double best = -1; int bb = 0; double sc[4];
		for (int b = 0; b < 4; b++) { long same = 0, tot = 0; for (auto sp : ss) seam_score(sp, b << 13, same, tot); sc[b] = tot ? (double)same / tot : 0; if (sc[b] > best) { best = sc[b]; bb = b; } }
		return bb << 13;
	}

	int pal_for_group(Character &c, int grp) override { return is_partners(c) ? grp * 2 : -1; }

	bool render_yb(uint32_t sp, int yb, int pbase, Image8 &out) {
		auto ps = pieces(sp);
		if (ps.empty()) { out = Image8(); out.w = out.h = 1; out.px.assign(1, 0); return true; }
		int x0 = 1 << 30, y0 = 1 << 30, x1 = -(1 << 30), y1 = -(1 << 30);
		for (auto &p : ps) {
			int nx = ((p.attr >> 8) & 15) + 1, ny = ((p.attr >> 12) & 15) + 1;
			x0 = std::min(x0, p.x); y0 = std::min(y0, p.y); x1 = std::max(x1, p.x + nx * 16); y1 = std::max(y1, p.y + ny * 16);
		}
		out.w = x1 - x0; out.h = y1 - y0; out.ox = -x0; out.oy = -y0; out.px.assign(out.w * out.h, 0);
		size_t ntiles = gfx.size() / 128;
		for (auto &p : ps) {
			int nx = ((p.attr >> 8) & 15) + 1, ny = ((p.attr >> 12) & 15) + 1;
			bool fx = p.attr & 0x20, fy = p.attr & 0x40;
			int line = p.attr & 0x1f;
			int rel = (line - pbase) & 31;
			int slot = rel < C.pal_lines ? rel : 8 + (line & 7);
			int base = p.code + ((yb & 0x6000) << 3);
			for (int j = 0; j < ny; j++)
				for (int i = 0; i < nx; i++) {
					size_t code = (fx || fy) ? (size_t)(base + i + 16 * j) : (size_t)((base & ~0xf) + ((base + i) & 0xf) + 16 * j); // as MAME's cps2 renderer
					if (code >= ntiles) continue;
					const uint8_t *t = &gfx[code * 128];
					int ii = fx ? nx - 1 - i : i, jj = fy ? ny - 1 - j : j;
					for (int yy = 0; yy < 16; yy++) {
						const uint8_t *row = t + 8 * (fy ? 15 - yy : yy);
						for (int xx = 0; xx < 16; xx++) {
							int sx = fx ? 15 - xx : xx;
							const uint8_t *bb = row + (sx >> 3) * 4; int m = 0x80 >> (sx & 7);
							int v = ((bb[3] & m) ? 8 : 0) | ((bb[2] & m) ? 4 : 0) | ((bb[1] & m) ? 2 : 0) | ((bb[0] & m) ? 1 : 0);
							if (v == 15) continue;
							int X = p.x - x0 + ii * 16 + xx, Y = p.y - y0 + jj * 16 + yy;
							out.px[Y * out.w + X] = (uint8_t)(slot * 16 + ((v + 1) & 15));
						}
					}
				}
		}
		return true;
	}

	void palette(Character &c, int idx, uint8_t rgba[1024]) override {
		memset(rgba, 0, 1024);
		auto put = [&](int slot, int v, uint16_t cc) {
			uint8_t *o = rgba + 4 * (slot * 16 + ((v + 1) & 15));
			o[0] = ((cc >> 8) & 15) * 17; o[1] = ((cc >> 4) & 15) * 17; o[2] = (cc & 15) * 17; o[3] = 255;
		};
		for (int s = 0; s < 16; s++) for (int v = 0; v < 15; v++) {   // lines with no known colours: grey ramp
			uint8_t g = (uint8_t)(40 + v * 13); uint8_t *o = rgba + 4 * (s * 16 + v + 1); o[0] = g; o[1] = g; o[2] = (uint8_t)std::min(255, g + 30); o[3] = 255;
		}
		uint32_t pa = u32(C.pal + 4 * c.id) + C.pal_stride * idx;
		if (is_partners(c)) pa = u32(C.pal + 4 * (89 + idx / 2)) + 0x60 * (idx & 1);
		for (int l = 0; l < C.pal_lines; l++) for (int v = 0; v < 15; v++) put(l, v, u16(pa + 32 * l + 2 * v));
		if (C.fx_pal) { int s = 8 + (C.fx_line & 7); for (int v = 0; v < 15; v++) put(s, v, u16(C.fx_pal + 2 * v)); }
	}
};

std::unique_ptr<Game> make_cps2(int w) { return std::make_unique<Cps2>(w); }
