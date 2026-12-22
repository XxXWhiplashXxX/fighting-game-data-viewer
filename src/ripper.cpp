// "Create data files": reads each character's attack rows in every Marvel game the user has,
// works out the same fields as Chun-Li's hand-made page (engine rules from MvC2's source and the
// older games' flinch animations), and writes <char>_data.json and an HTML pick sheet.
// Names the ROM doesn't hold (everything but the normals) come out as "Row NN" to be filled in;
// names and notes already in an existing table for the character are kept.
#include "ripper.h"
#include "export.h"
#include "universal.h"
#include "mvc2_code.h"
#include <cmath>
#include <cstring>
#include <algorithm>
#include <set>
#include <climits>

using J = nlohmann::ordered_json;

struct GInfo { const char *key, *jname; int hs[3]; bool old_strength; int fam; int stand_p; };
// fam: 0 = MvC1/MvC2 row numbers, 1 = XvSF/MSHvSF/MSH, 2 = COTA's own. stand_p: group of standing punches (-1 unknown)
static const GInfo GI[] = {
	{ "cota", "COTA", { 7, 9, 13 }, true, 2, -1 },
	{ "msh", "MSH", { 8, 12, 16 }, true, 1, -1 },
	{ "xvsf", "XvSF", { 14, 18, 24 }, false, 1, 8 },
	{ "mshvsf", "MSHvSF", { 14, 18, 24 }, false, 1, 8 },
	{ "mvc1", "MvC1", { 11, 18, 24 }, false, 0, 8 },
	{ "mvc2", "MvC2", { 11, 18, 24 }, false, 0, 7 },
};
static const GInfo *ginfo(const char *key) { for (auto &g : GI) if (!strcmp(g.key, key)) return &g; return nullptr; }

struct V { int dmg, react, guard, kind, stun, stop, air, down, vec, pow, shc, jug, gt; };
static bool row_values(const GInfo &g, const std::vector<uint8_t> &r, V &v) {
	bool any = false; for (auto b : r) any |= b != 0;
	if (!any) return false;
	if (strcmp(g.key, "mvc2")) {
		if (r[0] == 0 && r[1] == 1 && r[2] == 2 && r[3] == 3) return false;   // filler row
		static const int m[13] = { 0, 3, 4, 5, 6, 7, 8, 9, 10, 11, 16, 17, 24 };
		int *o = &v.dmg; for (int i = 0; i < 13; i++) o[i] = r[m[i]];
	} else {
		static const int m[13] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 14, 15, 20 };
		int *o = &v.dmg; for (int i = 0; i < 13; i++) o[i] = r[m[i]];
	}
	return true;
}

static const double RX = 320.0 / 384, RY = 240.0 / 224;
static const int STEP[5] = { 30, 54, 78, 110, 68 };
static const int POW[16] = { 400, 500, 600, 700, 800, 900, 1000, 1150, 1300, 1500, 1700, 2000, 2500, 3000, 3500, 4000 };

static int strength(const GInfo &g, const V &v) { return g.old_strength ? ((v.kind & 0x60) >> 5) + 1 : (v.kind & 0x70) >> 4; }
static int by_power(const V &v) { return (v.pow >= 5) + (v.pow >= 12); }
static int hitstun(const GInfo &g, const V &v) {
	if (g.old_strength) return g.hs[std::min((v.kind & 0x60) >> 5, 2)];
	int l = v.kind & 0x70;
	if (l == 0x30) return g.hs[2];
	if (l == 0x20) return g.hs[1];
	if (l) return g.hs[0];
	return g.hs[by_power(v)];
}
static int blockstun(const GInfo &g, const V &v) {
	if (v.guard & 0xf0) return 18;
	int s = strength(g, v);
	return s == 1 ? 11 : s == 2 ? 14 : 18;
}
static int push_idx(const GInfo &g, const V &v) {
	if (v.kind & 8) return 4;
	int l = strength(g, v);
	if (l) return std::min(l - 1, 4);
	return by_power(v);
}
static std::string f2(double x) {
	if (std::fabs(x) < 0.005) return "0";
	char b[32]; snprintf(b, sizeof b, "%.2f", x);
	std::string s = b; while (s.back() == '0') s.pop_back(); if (s.back() == '.') s.pop_back();
	return s;
}
static std::string reaction(int r) {
	static const char *n[] = { "Pushed back", "Knocked away", "Knocked away, no air recovery", "Crumple", "Sweep (trip)", "Hold", "Hold", "Special 7", "Special 8",
		"Freeze", "Blown away", "Bounce", "Snapback", "Pushed back", "None", "Electric", "Dizzy", "Ground slam", "Ground slam, no recovery", "Sandbag", "Curse", "Knocked away, no tech" };
	r &= 0x1f;
	return r < 22 ? n[r] : "Type " + std::to_string(r);
}
static std::string guard(int g) {
	std::string t;
	switch (g & 15) { case 0: t = "Mid"; break; case 2: t = "Overhead"; break; case 4: t = "Low"; break; case 8: t = "Unblockable"; break; default: t = "code " + std::to_string(g & 15); }
	if (g & 0x20) t += " (super)"; else if (g & 0x10) t += " (special)";
	return t;
}

static J fields(const GInfo &g, const V &v, int whiff) {
	J o;
	int chip = (v.guard & 0xb0) && v.dmg ? std::max(1, v.dmg / 8) : 0;
	int pi = push_idx(g, v);
	double ang = ((40 - (v.vec & 31)) & 31) * 3.14159265358979323846 / 16; int pw = POW[std::min(v.pow, 15)];
	double ax = pw * std::cos(ang) / 150 * RX, ay = -pw * std::sin(ang) / 125 * RY;
	int base = (v.shc & 63) ? (v.shc & 63) : (v.guard & 0x20) ? 0 : (v.guard & 0x10) ? 8 : whiff;
	int att = (v.shc & 0x40) ? 0 : base;
	int hs = hitstun(g, v), bs = blockstun(g, v);
	o["Damage"] = v.dmg;
	o["MUGEN damage (of 1000)"] = (int)(long)std::nearbyint(v.dmg * 1000.0 / 144);
	o["Strength"] = strength(g, v);
	o["Hit stun, frames"] = hs;
	o["Block stun, frames"] = bs;
	o["Hit stop, frames"] = v.stop;
	o["Dizzy (stun) points"] = v.stun;
	o["Air recovery delay"] = v.air;
	o["Knockdown time"] = v.down;
	o["Reaction"] = reaction(v.react);
	o["Guard"] = guard(v.guard);
	o["Knockback angle"] = v.vec;
	o["Knockback power"] = v.pow;
	o["Ground push, arcade px"] = STEP[pi];
	o["MUGEN ground.velocity x"] = f2(-STEP[pi] * 0.15 * RX);
	o["MUGEN air.velocity x, y"] = f2(ax) + ", " + f2(ay);
	o["MUGEN air block velocity x"] = f2(-(5 + std::min(v.pow, 15)) * RX);
	o["Meter byte (raw)"] = v.shc;
	o["Juggle weight"] = v.jug;
	o["Block stun byte"] = v.gt;
	o["Chip damage on block (of 144)"] = chip;
	o["MUGEN hitdef damage = hit, guard"] = std::to_string((long)std::nearbyint(v.dmg * 1000.0 / 144)) + ", " + std::to_string((long)std::nearbyint(chip * 1000.0 / 144));
	o["MUGEN pausetime (hit stop)"] = std::to_string(v.stop) + ", " + std::to_string(v.stop);
	o["MUGEN ground.hittime"] = hs;
	o["MUGEN air.hittime"] = v.air ? v.air : 16;
	o["MUGEN guard.hittime and guard.slidetime"] = bs;
	o["MUGEN guard.velocity x"] = f2(-STEP[pi] * 0.15 * RX);
	o["Air guard time, frames (MUGEN airguard.ctrltime)"] = bs;
	o["MUGEN airguard.velocity x, y"] = f2(-(5 + std::min(v.pow, 15)) * RX) + ", 0";
	o["Meter on hit, attacker (of 144)"] = att;
	o["MUGEN getpower on hit (of 1000)"] = (int)(long)std::nearbyint(att * 1000.0 / 144);
	o["Meter on hit, victim (of 144)"] = base;
	o["MUGEN givepower (of 1000)"] = (int)(long)std::nearbyint(base * 1000.0 / 144);
	return o;
}

static J frame_data(Game &g, Character &c, int group, int index) {
	for (auto &G : c.groups) for (auto &a : G.anims) {
		if (a.group != group || a.index != index) continue;
		int t = 0, first = -1, last = -1, wins = 0; bool prev = false, mvc2 = !strcmp(g.key(), "mvc2");
		for (auto &f : a.frames) {
			int d = f.dur ? f.dur : (mvc2 ? 0 : 1);
			bool atk = false; for (auto &b : f.boxes) atk |= b.kind == BOX_ATTACK;
			if (atk && first < 0) first = t;
			if (atk) last = t + d;
			if (atk && !prev) wins++;
			prev = atk; t += d;
		}
		J o;
		if (first < 0) { o["startup"] = nullptr; o["active"] = nullptr; o["recovery"] = nullptr; o["total"] = t; o["hit_windows"] = 0; }
		else { o["startup"] = first + 1; o["active"] = last - first; o["recovery"] = t - last; o["total"] = t; o["hit_windows"] = wins; }
		if (mvc2) {
			bool special = group >= 20 && group <= 22;
			std::string cw = mvc2code::cancel_frames(a, special);
			o[special ? "super_cancel" : "cancel"] = cw.empty() ? J("none") : J(cw);
			for (int r : mvc2code::rows_for_anim(c.id, group, index)) { std::string ch = mvc2code::chain_text(c.id, r); if (!ch.empty()) { o["chains"] = ch; break; } }
		}
		return o;
	}
	return nullptr;
}

static const char *NORMAL_NAMES[18] = { "Standing LP", "Standing MP", "Standing HP", "Standing LK", "Standing MK", "Standing HK",
	"Crouching LP", "Crouching MP", "Crouching HP", "Crouching LK", "Crouching MK", "Crouching HK",
	"Jumping LP", "Jumping MP", "Jumping HP", "Jumping LK", "Jumping MK", "Jumping HK" };

std::string canon_name(const std::string &name) {
	std::string n = norm_name(name);
	if (n == "drdoom") n = "doctordoom";
	return n;
}

static char hexrow[8];
static const char *rowname(int r) { snprintf(hexrow, sizeof hexrow, "%02X", r); return hexrow; }

// a move the person already named, from the old table: its hits are matched by (row, game)
struct Known { std::string name, section, note; J anims; int whiff = -1; std::vector<std::string> hitnames; };

J build_char_json(std::vector<std::pair<Game *, Character *>> &where, const J *old) {
	std::string display;
	for (auto &[g, c] : where) if (display.empty() || !strcmp(g->key(), "mvc2")) display = c->name;
	std::vector<Known> kmoves;
	std::map<std::pair<int, std::string>, std::pair<int, std::string>> khit;   // (row, game) -> (old move, hit name)
	if (old && old->contains("moves")) {
		for (auto &m : (*old)["moves"]) {
			if (!m.contains("hits") || !m["hits"].is_array()) continue;
			Known k; k.name = m.value("name", std::string()); k.section = m.value("section", std::string());
			if (m.contains("note") && m["note"].is_string()) k.note = m["note"];
			if (m.contains("whiff_meter") && m["whiff_meter"].is_number_integer()) k.whiff = m["whiff_meter"];
			for (auto &[kk, vv] : m.items()) if (kk.size() > 5 && kk.substr(kk.size() - 5) == "_anim") k.anims[kk] = vv;
			int mi = (int)kmoves.size();
			for (auto &h : m["hits"]) {
				if (!h.contains("row") || !h["row"].is_number_integer() || !h.contains("games") || !h["games"].is_object()) continue;
				std::string hn = h.value("name", k.name);
				for (auto &[gn, gv] : h["games"].items()) if (!gv.is_null()) khit.emplace(std::make_pair(h["row"].get<int>(), gn), std::make_pair(mi, hn));
			}
			kmoves.push_back(std::move(k));
		}
	}
	// rows per game
	struct GR { Game *g; Character *c; const GInfo *gi; std::vector<std::vector<uint8_t>> rows; };
	std::vector<GR> grs;
	for (auto &gi : GI)
		for (auto &[g, c] : where) if (!strcmp(g->key(), gi.key)) {
			GR x{ g, c, &gi, {} }; g->load(*c); g->hit_rows(*c, x.rows); grs.push_back(std::move(x));
		}
	J out;
	out["character"] = display;
	out["games"] = J::array();
	for (auto &x : grs) out["games"].push_back(x.gi->jname);
	out["generated"] = "Made by Fighting Game Data Viewer from your ROMs. Rows named \"Row NN\" still need a name.";
	J moves = J::array();

	std::map<int, size_t> placed;   // old move -> index in moves
	// normals: same row numbers in every game but COTA
	for (int r = 0; r < 18; r++) {
		J m; m["section"] = "Normals"; m["name"] = NORMAL_NAMES[r];
		m["whiff_meter"] = (r % 3 == 0) ? 2 : (r % 3 == 1) ? 6 : 8;
		J fd = J::object(), hit; hit["row"] = r; hit["name"] = NORMAL_NAMES[r]; hit["games"] = J::object();
		int grp_off = (r / 6) * 2 + ((r % 6) >= 3 ? 1 : 0), idx = r % 3;
		for (auto &x : grs) {
			if (x.gi->fam == 2) continue;
			if (x.gi->stand_p >= 0) {
				m[std::string(x.gi->key) + "_anim"] = J::array({ x.gi->stand_p + grp_off, idx });
				J f = frame_data(*x.g, *x.c, x.gi->stand_p + grp_off, idx);
				if (!f.is_null()) fd[x.gi->jname] = f;
			}
			V v; if (r < (int)x.rows.size() && row_values(*x.gi, x.rows[r], v)) hit["games"][x.gi->jname] = fields(*x.gi, v, (int)m["whiff_meter"]);
		}
		if (hit["games"].empty()) continue;
		int kmi = -1;
		for (auto &x : grs) {
			auto it = khit.find({ r, x.gi->jname }); if (it == khit.end()) continue;
			kmi = it->second.first;
			const Known &k = kmoves[kmi];
			if (!k.name.empty()) { m["name"] = k.name; hit["name"] = it->second.second.empty() ? k.name : it->second.second; }
			if (!k.note.empty()) m["note"] = k.note;
			break;
		}
		// the person merged this normal into a move already made: it goes back in as a hit of that move
		if (kmi >= 0) { auto pl = placed.find(kmi); if (pl != placed.end()) { moves[pl->second]["hits"].push_back(hit); continue; } placed[kmi] = moves.size(); }
		if (!m.contains("note")) m["note"] = nullptr;
		m["frame_data"] = fd;
		m["hits"] = J::array({ hit });
		moves.push_back(m);
	}
	// every other row, merged by row number within a numbering family; rows the old table put in one move go back into that move
	std::vector<std::string> todo;
	for (int fam : { 0, 1, 2 }) {
		std::vector<GR *> fg; for (auto &x : grs) if (x.gi->fam == fam) fg.push_back(&x);
		if (fg.empty()) continue;
		size_t n = 0; for (auto *x : fg) n = std::max(n, x->rows.size());
		bool several = false; { std::set<int> fams; for (auto &x : grs) fams.insert(x.gi->fam); several = fams.size() > 1; }
		std::string famlabel; for (auto *x : fg) famlabel += (famlabel.empty() ? "" : "/") + std::string(x->gi->jname);
		for (int r = (fam == 2 ? 0 : 18); r < (int)n; r++) {
			int mi = -1; std::string hn;
			for (auto *x : fg) { auto it = khit.find({ r, x->gi->jname }); if (it != khit.end()) { mi = it->second.first; hn = it->second.second; break; } }
			const Known *k = mi >= 0 ? &kmoves[mi] : nullptr;
			bool named = k && !k->name.empty();
			// meter on whiff: what the person's table says, else 8 (MvC2 gives specials 8 when the row sets none)
			int whiff = k && k->whiff >= 0 ? k->whiff : 8;
			J hit; hit["row"] = r; hit["games"] = J::object();
			for (auto *x : fg) { V v; if (r < (int)x->rows.size() && row_values(*x->gi, x->rows[r], v)) hit["games"][x->gi->jname] = fields(*x->gi, v, whiff); }
			if (hit["games"].empty()) continue;
			if (named) {
				hit["name"] = hn.empty() ? k->name : hn;
				auto pl = placed.find(mi);
				if (pl != placed.end()) { moves[pl->second]["hits"].push_back(hit); continue; }
				J m; m["section"] = k->section.empty() ? "Moves" : k->section; m["name"] = k->name; m["whiff_meter"] = whiff;
				J fd = J::object();
				for (auto &[kk, vv] : k->anims.items()) {
					m[kk] = vv;
					// frame data from the animation the person linked to this move
					for (auto &x : grs) if (kk == std::string(x.gi->key) + "_anim" && vv.is_array() && vv.size() >= 2 && vv[0].is_number_integer()) {
						J f = frame_data(*x.g, *x.c, vv[0], vv[1]); if (!f.is_null()) fd[x.gi->jname] = f;
					}
				}
				m["note"] = k->note.empty() ? J(nullptr) : J(k->note);
				m["frame_data"] = fd;
				m["hits"] = J::array({ hit });
				placed[mi] = moves.size();
				moves.push_back(m);
				continue;
			}
			// MvC2's code names the row and starts its animation: use both
			GR *m2 = nullptr; for (auto *x : fg) if (!strcmp(x->g->key(), "mvc2")) m2 = x;
			const char *cn = m2 ? mvc2code::row_name(m2->c->id, r) : nullptr;
			std::string fallback;
			if (m2 && !cn) {
				// no name for the row, but the code starts an animation with it: name it after that routine
				auto an = mvc2code::anims_for_row(m2->c->id, r);
				if (!an.empty()) {
					std::string fn = mvc2code::funcs_for_anim(m2->c->id, an[0].first, an[0].second);
					fn = fn.substr(0, fn.find(' '));
					size_t us = fn.rfind('_'); if (us != std::string::npos && us > 0) fn = fn.substr(0, us);
					for (auto &ch : fn) if (ch == '_') ch = ' ';
					if (!fn.empty()) { fn[0] = (char)toupper((unsigned char)fn[0]); fallback = fn + " (row " + rowname(r) + ", named from its code routine)"; }
				}
			}
			if (cn || !fallback.empty()) {
				std::string nm = cn ? cn : fallback;
				hit["name"] = nm;
				J m; m["section"] = "Specials, supers and other moves (named from the MvC2 code)"; m["name"] = nm; m["whiff_meter"] = whiff;
				m["note"] = std::string("Name and animation from the MvC2 decompilation (row ") + rowname(r) + "). Rename or merge it as you like; your names are kept.";
				J fd = J::object();
				auto an = mvc2code::anims_for_row(m2->c->id, r);
				if (!an.empty()) {
					m["mvc2_anim"] = J::array({ an[0].first, an[0].second });
					J f = frame_data(*m2->g, *m2->c, an[0].first, an[0].second); if (!f.is_null()) fd[m2->gi->jname] = f;
				}
				// the older games' copies of the same animation
				for (auto *x : fg) if (x != m2) {
					auto oa = mvc2code::old_anims_for_row(x->g->key(), x->c->id, r);
					if (oa.empty()) continue;
					m[std::string(x->gi->key) + "_anim"] = J::array({ oa[0].first, oa[0].second });
					J f = frame_data(*x->g, *x->c, oa[0].first, oa[0].second); if (!f.is_null()) fd[x->gi->jname] = f;
				}
				m["frame_data"] = fd;
				m["hits"] = J::array({ hit }); m["_fam"] = fam;
				moves.push_back(m);
				continue;
			}
			// older games: an animation matched to MvC2's copy whose row values match too
			{
				J m; J fd = J::object(); std::string nm;
				for (auto *x : fg) {
					auto oa = mvc2code::old_anims_for_row(x->g->key(), x->c->id, r);
					if (oa.empty()) continue;
					std::string n; mvc2code::old_rows_for_anim(x->g->key(), x->c->id, oa[0].first, oa[0].second, &n);
					if (nm.empty()) nm = n;
					m[std::string(x->gi->key) + "_anim"] = J::array({ oa[0].first, oa[0].second });
					J f = frame_data(*x->g, *x->c, oa[0].first, oa[0].second); if (!f.is_null()) fd[x->gi->jname] = f;
				}
				if (!nm.empty()) {
					hit["name"] = nm;
					m["section"] = "Specials, supers and other moves (named from the MvC2 code)"; m["name"] = nm; m["whiff_meter"] = whiff;
					m["note"] = std::string("Row ") + rowname(r) + " (" + famlabel + " numbering): its animation has the same timing as MvC2's copy and its values match MvC2's row, so it's the same move.";
					m["frame_data"] = fd; m["hits"] = J::array({ hit }); m["_fam"] = fam;
					moves.push_back(m);
					continue;
				}
			}
			std::string def = std::string("Row ") + rowname(r) + (several ? " (" + famlabel + " numbering)" : "");
			J m; m["section"] = "Other rows (names to confirm)"; m["name"] = def; m["whiff_meter"] = whiff;
			m["note"] = "Name to confirm. Rows are numbered by the game; this one isn't one of the normals.";
			std::string tname;   // a name from MvC2's copy of the animation (same frame timing)
			{	// the older games' animations that set this row (seen in play or found in their code)
				J fd = J::object();
				for (auto *x : fg) {
					auto oa = mvc2code::old_anims_for_row(x->g->key(), x->c->id, r);
					if (oa.empty()) continue;
					m[std::string(x->gi->key) + "_anim"] = J::array({ oa[0].first, oa[0].second });
					J f = frame_data(*x->g, *x->c, oa[0].first, oa[0].second); if (!f.is_null()) fd[x->gi->jname] = f;
					for (auto &an : oa) { std::string n; mvc2code::old_rows_for_anim(x->g->key(), x->c->id, an.first, an.second, &n); if (tname.empty() && !n.empty()) tname = n; }
				}
				m["frame_data"] = fd;
			}
			if (!tname.empty()) {
				hit["name"] = tname;
				m["section"] = "Specials, supers and other moves (named from the MvC2 code)"; m["name"] = tname;
				m["note"] = std::string("Row ") + rowname(r) + " (" + famlabel + " numbering): the game sets it during an animation with the same timing as MvC2's " + tname + ", so it's probably that move. Check the values.";
				m["hits"] = J::array({ hit }); m["_fam"] = fam;
				moves.push_back(m);
				continue;
			}
			hit["name"] = def; todo.push_back(def);
			m["hits"] = J::array({ hit });
			moves.push_back(m);
		}
	}
	// the same move across numbering families (MvC2/MvC1 vs XvSF/MSHvSF/MSH vs COTA): an older-family move named through
	// MvC2's copy (same timing, matching values) joins the MvC2 move of that name, so the games sit side by side
	{
		std::map<std::string, std::vector<size_t>> by;
		for (size_t i = 0; i < moves.size(); i++) if (moves[i].contains("_fam") && moves[i]["_fam"] == 0) by[moves[i]["name"].get<std::string>()].push_back(i);
		std::vector<bool> gone(moves.size(), false); int merged = 0;
		for (size_t i = 0; i < moves.size(); i++) {
			auto &m = moves[i]; if (!m.contains("_fam") || m["_fam"] == 0) continue;
			auto it = by.find(m["name"].get<std::string>()); if (it == by.end() || it->second.size() != 1) continue;
			auto &t = moves[it->second[0]];
			auto &sh = m["hits"][0];
			if (t["hits"].size() == 1) {
				auto &th = t["hits"][0]; bool clash = false;
				for (auto &[gn, gv] : sh["games"].items()) clash |= th["games"].contains(gn);
				if (clash) continue;
				for (auto &[gn, gv] : sh["games"].items()) { th["games"][gn] = gv; th["rows_by_game"][gn] = sh["row"]; }
			} else t["hits"].push_back(sh);
			for (auto &[k, v] : m.items()) if (k.size() > 5 && k.substr(k.size() - 5) == "_anim" && !t.contains(k)) t[k] = v;
			for (auto &[k, v] : m["frame_data"].items()) if (!t["frame_data"].contains(k)) t["frame_data"][k] = v;
			t["note"] = t.value("note", std::string()) + " The older games' copy (row " + rowname(sh["row"].get<int>()) + " in their numbering) is merged in: same animation timing and matching values.";
			gone[i] = true; merged++;
		}
		J keep = J::array(); for (size_t i = 0; i < moves.size(); i++) if (!gone[i]) { moves[i].erase("_fam"); keep.push_back(moves[i]); }
		moves = keep;
		(void)merged;
	}
	// keep sections in the old table's order, unnamed rows last
	std::vector<std::string> secorder; for (auto &k : kmoves) if (std::find(secorder.begin(), secorder.end(), k.section) == secorder.end()) secorder.push_back(k.section);
	auto sidx = [&](const J &m) { std::string sname = m.value("section", std::string()); if (sname == "Normals") return -1; auto it = std::find(secorder.begin(), secorder.end(), sname); return it == secorder.end() ? 1 << 20 : (int)(it - secorder.begin()); };
	{
		std::vector<J> mv; for (auto &m : moves) mv.push_back(m);
		std::stable_sort(mv.begin(), mv.end(), [&](const J &a, const J &b) { return sidx(a) < sidx(b); });
		moves = J::array(); for (auto &m : mv) moves.push_back(std::move(m));
	}
	// rows the person linked to an animation: the move holding that row in that game gets the animation (and its frame data)
	if (old && old->contains("anim_links")) for (auto &[gk, anims] : (*old)["anim_links"].items()) {
		const GInfo *gi = nullptr; GR *gx = nullptr; for (auto &x : grs) if (gk == x.gi->key) { gi = x.gi; gx = &x; }
		if (!gi) continue;
		for (auto &[ak, l] : anims.items()) {
			int ag, an; if (sscanf(ak.c_str(), "%d,%d", &ag, &an) != 2 || !l.contains("rows")) continue;
			for (auto &rv : l["rows"]) for (auto &m : moves) {
				bool has = false; for (auto &h : m["hits"]) has |= h.value("row", -1) == rv.get<int>() && h["games"].contains(gi->jname);
				if (!has) continue;
				m[std::string(gk) + "_anim"] = J::array({ ag, an });
				J f = frame_data(*gx->g, *gx->c, ag, an); if (!f.is_null()) m["frame_data"][gi->jname] = f;
			}
		}
	}
	out["moves"] = moves;
	if (old && old->contains("anim_names")) out["anim_names"] = (*old)["anim_names"];   // names the person gave animations
	if (old && old->contains("anim_links")) out["anim_links"] = (*old)["anim_links"];   // rows and sounds the person linked to animations
	// sections: keep the person's own (movement and such), add how the numbers were worked out
	J secs = J::array();
	// movement mined from MvC2's tables first (replaces an older copy), then the person's own sections
	for (auto &[g, c] : where) secs.push_back(uni::movement(*g, c->id));
	if (old && old->contains("sections")) for (auto &s : (*old)["sections"]) {
		std::string t = s.value("title", std::string());
		if (t.rfind("How these numbers", 0) != 0 && t.find("mined from the game's tables") == std::string::npos) secs.push_back(s);
	}
	J how; how["title"] = "How these numbers were worked out";
	how["note"] = "Read from each game's attack rows. Hit stun comes from each game's flinch animations by strength; block stun, push and knockback use MvC2's rules (from its source) for every game, so treat the older games' block stun and push as close, not exact.";
	how["columns"] = J::array({ "Hit stun light / medium / heavy", "Health" });
	how["rows"] = J::array();
	for (auto &x : grs) how["rows"].push_back({ { "name", x.gi->jname }, { "cells", J::array({ std::to_string(x.gi->hs[0]) + " / " + std::to_string(x.gi->hs[1]) + " / " + std::to_string(x.gi->hs[2]), "144" }) } });
	how["rows"].push_back({ { "heading", "Still to do by hand" } });
	how["rows"].push_back({ { "name", "Move names" }, { "cells", J::array({ std::to_string(todo.size()) + " rows are named \"Row NN\"", "" }) } });
	how["rows"].push_back({ { "name", "Frame data" }, { "cells", J::array({ "Only the normals are linked to animations (and not in MSH or COTA yet). Specials pick their row in code.", "" }) } });
	how["rows"].push_back({ { "name", "Projectiles, moves set in code" }, { "cells", J::array({ "Their speeds and some of their values are in each game's code, not its tables.", "" }) } });
	secs.push_back(how);
	out["sections"] = secs;
	return out;
}

// ------------------------------------------------------------------ HTML pick sheet
static std::string esc(const std::string &s) {
	std::string o;
	for (char c : s) { if (c == '<') o += "&lt;"; else if (c == '>') o += "&gt;"; else if (c == '&') o += "&amp;"; else if (c == '"') o += "&quot;"; else o += c; }
	return o;
}
static std::string jtxt(const J &v) {
	if (v.is_null()) return "—";
	if (v.is_string()) return v.get<std::string>();
	return v.dump();
}
static bool ranked(const std::string &k) {
	static const char *no[] = { "Reaction", "Guard", "Knockback angle", "Juggle weight", "Block stun byte", "Meter byte (raw)" };
	for (auto n : no) if (k == n) return false;
	return true;
}

std::string build_char_html(const J &j) {
	std::string name = j.value("character", std::string("Character"));
	std::vector<std::string> games; for (auto &g : j["games"]) games.push_back(g);
	std::string gl; for (size_t i = 0; i < games.size(); i++) gl += (i ? (i + 1 == games.size() ? " and " : ", ") : "") + games[i];
	std::string h;
	h += "<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">\n<title>" + esc(name) + " move data by game</title>\n";
	h += R"(<style>
:root{color-scheme:light dark;--bg:light-dark(#fbfbf2,#0d1c24);--ink:light-dark(#13242e,#e8f0f2);--sea:light-dark(#bfe3ee,#16323f);--line:light-dark(#d9dccb,#24404d);--acc:#d6127e;--mute:light-dark(#5b6a70,#9fb2b9)}
*{box-sizing:border-box;min-width:0}
body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.55 system-ui,sans-serif;overflow-x:clip}
header{background:var(--sea);padding:28px 16px}header div,main{max-width:1240px;margin:0 auto}
h1{font-weight:800;font-size:clamp(30px,5vw,44px);line-height:1.05;margin:0 0 12px}header p{max-width:70ch;margin:6px 0}
nav{display:flex;gap:8px;flex-wrap:wrap;margin-top:14px}nav a{color:var(--ink);background:var(--bg);padding:8px 12px;border-radius:6px;text-decoration:none;font-size:14px}
main{padding:8px 16px 60px}h2{font-weight:800;font-size:28px;margin:40px 0 8px;border-bottom:3px solid var(--acc);padding-bottom:4px}
.row{color:var(--mute);font-weight:400;font-size:13px}
table{border-collapse:collapse;width:100%;font-size:14px}th,td{padding:4px 6px;border-bottom:1px solid var(--line);text-align:center}
tbody th{text-align:left;font-weight:400;color:var(--mute);white-space:nowrap}thead th{font-weight:800}th.na{color:var(--mute);font-weight:400}
td.hi{font-weight:800;color:var(--acc)}.scroll{overflow-x:auto}
.mv{border:1px solid var(--line);border-radius:10px;padding:14px;margin:14px 0;background:light-dark(#fff,#10232c)}.mv.done{border-color:var(--acc)}
.pick{display:grid;grid-template-columns:minmax(0,1fr) minmax(0,170px) minmax(0,1.2fr);gap:8px;align-items:center;margin-bottom:10px}.pick h3{margin:0;font-size:18px}
.parts{display:grid;grid-template-columns:repeat(auto-fill,minmax(min(100%,340px),1fr));gap:14px}.part h4{font-size:14px;margin:0 0 4px;font-weight:600}
select,input{font:inherit;font-size:16px;min-height:44px;width:100%;padding:0 8px;border-radius:6px;border:1px solid var(--line);background:var(--bg);color:var(--ink)}
button{font:inherit;font-weight:600;min-height:44px;padding:0 18px;border-radius:8px;border:0;background:var(--acc);color:#fff;cursor:pointer}button.alt{background:var(--bg);color:var(--ink);border:1px solid var(--line)}
.dock{position:sticky;top:0;z-index:3;background:var(--sea);padding:10px 16px;display:flex;gap:10px;flex-wrap:wrap;align-items:center;border-bottom:1px solid var(--line)}
#count{font-size:14px}#out{width:100%;min-height:160px;font:13px/1.4 ui-monospace,monospace;display:none;margin:10px 0}
@media(max-width:700px){.pick{grid-template-columns:minmax(0,1fr) minmax(0,150px)}.pick input{grid-column:1/-1}}
.part.hit{grid-column:1/-1}.fd table{width:auto;min-width:60%;background:color-mix(in srgb,var(--acc) 6%,transparent)}.note{font-size:13px;margin:0 0 8px;color:var(--mute)}
</style></head><body>
)";
	// sections in order
	std::vector<std::string> secs;
	for (auto &m : j["moves"]) { std::string s = m.value("section", std::string("Moves")); if (std::find(secs.begin(), secs.end(), s) == secs.end()) secs.push_back(s); }
	h += "<header><div><h1>" + esc(name) + ", move by move" + (games.size() > 1 ? ", in " + esc(gl) : ", " + esc(gl)) + "</h1>\n";
	h += "<p>Every number comes from each game's ROM, read by Fighting Game Data Viewer. Columns run oldest to newest; in each row the <b style=\"color:var(--acc)\">highest value is bold and pink</b> where the games differ.</p>";
	h += "<p>Pick a game above each move's tables, then press Copy my list.</p><nav>";
	for (size_t i = 0; i < secs.size(); i++) h += "<a href=\"#s" + std::to_string(i) + "\">" + esc(secs[i]) + "</a>";
	if (j.contains("sections")) for (size_t i = 0; i < j["sections"].size(); i++) h += "<a href=\"#x" + std::to_string(i) + "\">" + esc(j["sections"][i].value("title", std::string("More"))) + "</a>";
	h += "</nav></div></header><div class=\"dock\"><button id=\"copy\">Copy my list</button><button class=\"alt\" id=\"clear\">Clear all</button><span id=\"count\"></span><textarea id=\"out\" readonly aria-label=\"Your list as text\"></textarea></div>\n<main><div id=\"body\">";
	int k = 0;
	for (size_t si = 0; si < secs.size(); si++) {
		h += "<h2 id=\"s" + std::to_string(si) + "\">" + esc(secs[si]) + "</h2>\n";
		for (auto &m : j["moves"]) {
			if (m.value("section", std::string("Moves")) != secs[si]) continue;
			std::string mn = m.value("name", std::string("?")), id = "m" + std::to_string(k++);
			std::vector<std::string> have;
			for (auto &g : games) { bool any = false; for (auto &hh : m["hits"]) any |= hh.contains("games") && hh["games"].contains(g); if (any) have.push_back(g); }
			std::string opts = "<option value=\"\">Pick a game</option>";
			for (auto &g : have) opts += "<option>" + esc(g) + "</option>";
			opts += "<option>Mix (see note)</option><option>Leave out</option>";
			h += "<section class=\"mv\" id=\"r" + id + "\" data-n=\"" + esc(mn) + "\" data-s=\"" + esc(secs[si]) + "\"><div class=\"pick\"><h3><label for=\"" + id + "\">" + esc(mn) +
				"</label></h3><select id=\"" + id + "\" data-id=\"" + id + "\">" + opts + "</select><input id=\"" + id + "n\" data-id=\"" + id + "\" placeholder=\"Note, e.g. MvC1 damage, MvC2 hit stop\" aria-label=\"Note for " + esc(mn) + "\"></div>";
			if (m.contains("note") && m["note"].is_string()) h += "<p class=\"note\">" + esc(m["note"]) + "</p>";
			h += "<div class=\"parts\">";
			if (m.contains("frame_data") && m["frame_data"].is_object() && !m["frame_data"].empty()) {
				auto &fd = m["frame_data"];
				std::vector<std::string> fg; for (auto &g : games) if (fd.contains(g)) fg.push_back(g);
				h += "<div class=\"part fd\"><h4>Frame data <span class=\"row\">from the animations</span></h4><div class=\"scroll\"><table><thead><tr><th></th>";
				for (auto &g : fg) h += "<th>" + esc(g) + "</th>";
				h += "</tr></thead><tbody>";
				static const char *lab[8][2] = { {"startup", "Startup (first hit frame)"}, {"active", "Active frames"}, {"recovery", "Recovery frames"}, {"total", "Total frames"}, {"hit_windows", "Hit windows"},
					{"cancel", "Cancel window: chain, special, super (frames)"}, {"super_cancel", "Super cancel window (frames)"}, {"chains", "Chains into (once it hits or is blocked)"} };
				for (auto &l : lab) {
					bool any = false; for (auto &g : fg) any |= fd[g].contains(l[0]);
					if (!any) continue;
					h += std::string("<tr><th>") + l[1] + "</th>";
					for (auto &g : fg) h += "<td>" + (fd.contains(g) && fd[g].contains(l[0]) ? esc(jtxt(fd[g][l[0]])) : std::string("—")) + "</td>";
					h += "</tr>";
				}
				h += "</tbody></table></div></div>";
			}
			for (auto &hit : m["hits"]) {
				if (!hit.contains("games")) continue;
				auto &gm = hit["games"];
				std::vector<std::string> hg; for (auto &g : games) if (gm.contains(g) && !gm[g].is_null()) hg.push_back(g);
				if (hg.empty()) continue;
				std::string rl = hit.contains("row") && hit["row"].is_number() ? std::string("row ") + rowname(hit["row"].get<int>()) : "";
				h += "<div class=\"part hit\"><h4>" + esc(hit.value("name", mn)) + " <span class=\"row\">" + rl + "</span></h4><div class=\"scroll\"><table><thead><tr><th></th>";
				for (auto &g : hg) h += "<th>" + esc(g) + "</th>";
				h += "</tr></thead><tbody>";
				std::vector<std::string> keys;
				for (auto &g : hg) for (auto &[kk, vv] : gm[g].items()) if (std::find(keys.begin(), keys.end(), kk) == keys.end()) keys.push_back(kk);
				for (auto &kk : keys) {
					std::vector<const J *> cs; for (auto &g : hg) cs.push_back(gm.contains(g) && gm[g].contains(kk) ? &gm[g][kk] : nullptr);
					long hi = LONG_MIN; bool differ = false; long first = LONG_MIN;
					if (ranked(kk)) for (auto *c : cs) if (c && c->is_number_integer()) { long v = c->get<long>(); if (first == LONG_MIN) first = v; else if (v != first) differ = true; hi = std::max(hi, v); }
					h += "<tr><th>" + esc(kk) + "</th>";
					for (auto *c : cs) {
						bool b = differ && c && c->is_number_integer() && c->get<long>() == hi;
						h += std::string("<td") + (b ? " class=\"hi\"" : "") + ">" + (c ? esc(jtxt(*c)) : std::string("—")) + "</td>";
					}
					h += "</tr>";
				}
				h += "</tbody></table></div></div>";
			}
			h += "</div></section>\n";
		}
	}
	h += "</div>";
	if (j.contains("sections")) {
		int i = 0;
		for (auto &s : j["sections"]) {
			h += "<section id=\"x" + std::to_string(i++) + "\"><h2>" + esc(s.value("title", std::string())) + "</h2>";
			if (s.contains("note") && s["note"].is_string() && !s["note"].get<std::string>().empty()) h += "<p>" + esc(s["note"]) + "</p>";
			h += "<div class=\"scroll\"><table><thead><tr>";
			size_t nc = 0; for (auto &r : s["rows"]) if (r.contains("cells")) nc = std::max(nc, r["cells"].size());
			std::vector<std::string> cols; if (s.contains("columns")) for (auto &c : s["columns"]) cols.push_back(jtxt(c));
			if (cols.size() != nc + 1) cols.insert(cols.begin(), "");
			while (cols.size() < nc + 1) cols.push_back("");
			for (auto &c : cols) h += "<th>" + esc(c) + "</th>";
			h += "</tr></thead><tbody>";
			for (auto &r : s["rows"]) {
				if (r.contains("heading")) { h += "<tr><th colspan=\"" + std::to_string(nc + 1) + "\" style=\"font-weight:800;color:var(--ink)\">" + esc(jtxt(r["heading"])) + "</th></tr>"; continue; }
				h += "<tr><th>" + esc(r.value("name", std::string())) + "</th>";
				for (auto &c : r["cells"]) h += "<td style=\"text-align:left\">" + esc(jtxt(c)) + "</td>";
				h += "</tr>";
			}
			h += "</tbody></table></div></section>\n";
		}
	}
	std::string key = "pick-" + canon_name(name) + "-v1";
	h += "</main>\n<script>{\nconst key='" + key + "',who=" + J(name).dump() + R"(;let st={};
const secs=[...document.querySelectorAll('section.mv')];
const cnt=document.getElementById('count'),out=document.getElementById('out');
function save(){try{localStorage.setItem(key,JSON.stringify(st))}catch(e){}}
function draw(){let n=0;for(const s of secs){const id=s.id.slice(1),v=st[id]||{};document.getElementById(id).value=v.g||'';document.getElementById(id+'n').value=v.n||'';s.classList.toggle('done',!!v.g);if(v.g)n++}cnt.textContent=n+' of '+secs.length+' picked'}
document.getElementById('body').addEventListener('input',e=>{const id=e.target.dataset.id;if(!id)return;const v=st[id]||(st[id]={});if(e.target.tagName==='SELECT')v.g=e.target.value;else v.n=e.target.value;draw();save()});
function text(){let t=who+' picks\n',sec='';for(const s of secs){const id=s.id.slice(1),v=st[id]||{};if(s.dataset.s!==sec){sec=s.dataset.s;t+='\n'+sec+'\n'}t+='- '+s.dataset.n+': '+(v.g||'(not picked)')+(v.n?' ('+v.n+')':'')+'\n'}return t}
const cb=document.getElementById('copy');cb.addEventListener('click',async()=>{const t=text();out.value=t;out.style.display='block';try{await navigator.clipboard.writeText(t);cb.textContent='Copied'}catch(e){out.select();cb.textContent='Select the text and copy it'}});
let armed=false;const cl=document.getElementById('clear');cl.addEventListener('click',()=>{if(!armed){armed=true;cl.textContent='Click again to clear';setTimeout(()=>{armed=false;cl.textContent='Clear all'},3000);return}st={};armed=false;cl.textContent='Clear all';draw();save()});
try{st=JSON.parse(localStorage.getItem(key))||{}}catch(e){st={}}draw();
}</script>
</body></html>
)";
	return h;
}
