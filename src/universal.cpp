// Game-wide numbers per game, and each MvC2 character's movement from the game's own tables.
// MvC2 rules come from the decompilation (pl_dmg.c, pl_sub.c, chrmove.c, chrdef.c); the older games'
// numbers are what has been read from their ROMs so far.
#include "universal.h"
#include "mvc2_move_tbl.h"
#include "mvc2_code.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <algorithm>

namespace uni {
const char *const kMoveTitle = "Movement (MvC2, mined from the game's tables)";

static std::string num(double v) {
	char b[32]; snprintf(b, sizeof b, "%.3f", v);
	std::string s = b;
	while (s.size() > 1 && s.back() == '0') s.pop_back();
	if (s.back() == '.') s.pop_back();
	if (s == "-0") s = "0";
	return s;
}
static const double MX = 320.0 / 384.0, MY = 240.0 / 224.0;   // arcade px -> MUGEN 320x240
static J row(const std::string &n, const std::string &a, const std::string &b) { return { { "name", n }, { "cells", J::array({ a, b }) } }; }
static J row1(const std::string &n, const std::string &a) { return { { "name", n }, { "cells", J::array({ a }) } }; }

// Tables store x negative = forward and (MvC2) y positive = up, in 1/256 arcade px.
// jump entries: [vy, ay, vx, ax] x neutral / forward / back (the input code sets jump_dir -1, 0, 1).
struct MoveTbl { const int16_t *walk, *jump, *limit, *sjump, *slimit, *sctrl; int sfall; int airdash; };
static void movement_rows(J &r, const MoveTbl &m) {
	if (m.walk) {
		double wf = m.walk[0] / 256.0, wb = -m.walk[1] / 256.0;
		r.push_back(row("Walk forward", num(wf) + " a frame", "x " + num(wf * MX)));
		r.push_back(row("Walk back", num(wb) + " a frame", "x " + num(-wb * MX)));
	}
	auto jumps = [&](const int16_t *tb, const char *what) {
		static const char *dn[3] = { "straight up", "forward", "back" };
		for (int d = 0; d < 3; d++) {
			const int16_t *p = &tb[d * 4];
			double vy = p[0] / 256.0, g = -p[1] / 256.0, fx = -p[2] / 256.0, fa = -p[3] / 256.0;   // fx > 0 = toward the opponent
			std::string a = num(vy) + " up", mm = "y " + num(-vy * MY);
			if (p[2]) {
				a += ", " + num(std::fabs(fx)) + (fx > 0 ? " forward" : " back");
				if (fa) a += std::string(" (") + (fa * fx < 0 ? "slowing " : "speeding up ") + num(std::fabs(fa)) + " a frame)";
				mm = "x " + num(fx * MX) + ", " + mm;
				if (fa) mm += ", xaccel " + num(fa * MX);
			}
			a += ", gravity " + num(g); mm += ", yaccel " + num(g * MY);
			r.push_back(row(std::string(what) + " " + dn[d], a, mm));
		}
	};
	auto limit = [&](const int16_t *l, const char *what) {
		r.push_back(row(what, "up to " + num(-l[0] / 256.0) + " forward and " + num(l[1] / 256.0) + " back",
			"x from " + num(-l[1] / 256.0 * MX) + " to " + num(-l[0] / 256.0 * MX)));
	};
	if (m.jump) jumps(m.jump, "Jump");
	if (m.limit) limit(m.limit, "Jump sideways speed limit");
	if (m.sjump) jumps(m.sjump, "Super jump");
	if (m.sctrl) {
		// pl_sjump_ctrl: from the super jump's 8th frame, each frame forward or back is held, by the jump's direction
		static const char *dn[3] = { "straight up", "forward", "back" };
		bool same = true; for (int d = 1; d < 3; d++) same &= m.sctrl[d * 2] == m.sctrl[0] && m.sctrl[d * 2 + 1] == m.sctrl[1];
		for (int d = 0; d < (same ? 1 : 3); d++) {
			double f = -m.sctrl[d * 2] / 256.0, b = m.sctrl[d * 2 + 1] / 256.0;
			r.push_back(row(std::string("Super jump air movement") + (same ? "" : std::string(" (") + dn[d] + ")"),
				"from its 8th frame: holding forward adds " + num(f) + " forward a frame, holding back adds " + num(b) + " back a frame",
				"vel x add " + num(f * MX) + " (forward) or " + num(-b * MX) + " (back) each frame"));
		}
	}
	if (m.sfall) r.push_back(row("Super jump, after the top", "falls with gravity " + num(-m.sfall / 256.0) + ", never faster than 10 a frame",
		"yaccel " + num(-m.sfall / 256.0 * MY) + ", fall cap y " + num(10 * MY)));
	if (m.slimit) limit(m.slimit, "Super jump sideways speed limit");
	if (m.airdash >= 0) r.push_back(row("Lowest air dash or air action height", m.airdash ? num(m.airdash / 256.0) + " px off the ground" : "any height",
		m.airdash ? "pos y above " + num(-m.airdash / 256.0 * MY) : "any"));
}

J mvc2_movement(int t) {
	using namespace mvc2mv;
	J s; s["title"] = kMoveTitle;
	s["note"] = "Read straight from MvC2's movement tables (chrmove.c, chrdef.c), in arcade pixels per frame, and the same in MUGEN units "
		"(320x240; double them for 640x480; MUGEN y is negative going up, x positive is forward). Dashes are written in each character's own code, so they are not in this list.";
	s["columns"] = J::array({ "", "MvC2 (arcade px)", "MUGEN" });
	J r = J::array();
	if (t < 0 || t >= 59) { s["rows"] = r; return s; }
	MoveTbl m{ &walk_spd[t * 2], &jump_spd[t * 12], &jump_limit[t * 2], &sjump_spd[t * 12], &sjump_limit[t * 2], &sjump_ctrl[t * 6], sjump_fall[t], air_dash_y[t] };
	movement_rows(r, m);
	int def = def_rate[t];
	r.push_back(row("Health", "144 (everyone)", "life 1000"));
	r.push_back(row("Damage taken rate", std::to_string(def) + " / 32 (" + num(100.0 * def / 32) + "% damage taken)", "defence " + num(std::round(3200.0 / def))));
	r.push_back(row("Effective health", num(std::round(144.0 * 32 / def)) + " of listed damage to K.O.", num(std::round(32000.0 / def)) + " of 1000"));
	r.push_back(row("Weight class (knockback table)", std::to_string(weight[t]), "-"));
	s["rows"] = r;
	return s;
}

// The CPS2 games keep the same tables (68000 words, y positive = down), found by matching MvC2's copies:
// walk pairs, then jump entries (12 words), then jump limit pairs, then super jump entries, indexed by character id.
struct CpsMove { const char *key; uint32_t walk, jump, limit, sjump; };
static const CpsMove cps_move[] = {
	{ "mvc1", 0xe860a, 0xe877a, 0xe8df2, 0xe8f06 },
	{ "xvsf", 0x8c330, 0x8c3c8, 0x8c5a0, 0x8c5dc },
	{ "mshvsf", 0x13984a, 0x139982, 0x139e62, 0x139f32 },
	{ "msh", 0x9f880, 0x9f950, 0x9fcc8, 0x9fd94 },
	{ "cota", 0xc22ea, 0xc238a, 0xc25da, 0xc2662 },
};
std::string movement_title(const char *key) { return std::string("Movement (") + key + ", mined from the game's tables)"; }
J cps2_movement(Game &g, int id) {
	J s; s["title"] = "Movement (" + std::string(g.json_name()) + ", mined from the game's tables)";
	s["note"] = std::string("Read from ") + g.json_name() + "'s movement tables in its program ROM (the same layout MvC2 copied), in arcade pixels per frame, and the same in MUGEN units "
		"(320x240; MUGEN y is negative going up, x positive is forward). Super jump air movement, the fall after a super jump's top and air dash height are in this game's code, not read yet.";
	s["columns"] = J::array({ "", std::string(g.json_name()) + " (arcade px)", "MUGEN" });
	J r = J::array(); s["rows"] = r;
	const std::vector<uint8_t> *img = g.image(); if (!img) return s;
	const CpsMove *cm = nullptr; for (auto &c : cps_move) if (!strcmp(c.key, g.key())) cm = &c;
	if (!cm) return s;
	auto w = [&](uint32_t a) -> int16_t { return a + 2 <= img->size() ? (int16_t)((*img)[a] << 8 | (*img)[a + 1]) : 0; };
	int16_t walk[2] = { w(cm->walk + 4 * id), w(cm->walk + 4 * id + 2) }, lim[2] = { w(cm->limit + 4 * id), w(cm->limit + 4 * id + 2) }, jp[12], sj[12];
	for (int i = 0; i < 12; i++) {
		int16_t a = w(cm->jump + 24 * id + 2 * i), b = w(cm->sjump + 24 * id + 2 * i);
		bool yv = (i % 4) < 2;   // y speed and gravity: flip to y up
		jp[i] = yv ? -a : a; sj[i] = yv ? -b : b;
	}
	MoveTbl m{ walk, jp, lim, sj, nullptr, nullptr, 0, -1 };
	movement_rows(r, m);
	s["rows"] = r;
	return s;
}

static J sec(const std::string &title, const std::string &note, J cols, J rows);
// every character's walk and jump numbers, from the same rows as their Movement tab
static J walk_table(Game &g) {
	J mv = J::array();
	for (auto &c : g.chars) {
		if (c.name.rfind("(id", 0) == 0) continue;
		J m = movement(g, c.id); if (m["rows"].empty()) continue;
		auto cell = [&](const char *n) { for (auto &r : m["rows"]) if (r["name"] == n) return r["cells"][0].get<std::string>(); return std::string("-"); };
		mv.push_back({ { "name", c.name }, { "cells", J::array({ cell("Walk forward"), cell("Walk back"), cell("Jump straight up"), cell("Super jump straight up") }) } });
	}
	return sec("Walk and jump speeds (every character)", "Arcade px a frame. Each character's Movement tab has the full list (forward and back jumps, limits).",
		J::array({ "Character", "Walk forward", "Walk back", "Jump", "Super jump" }), mv);
}
static J sec(const std::string &title, const std::string &note, J cols, J rows) {
	J s; s["title"] = title; s["note"] = note; s["columns"] = cols; s["rows"] = rows; return s;
}

J game_json(Game &g) {
	std::string k = g.key();
	J j; j["game"] = g.title(); j["key"] = k; j["sections"] = J::array();
	auto &S = j["sections"];
	// frameskip (Dammit's table, combovid.com/?p=5002): n frames shown, then 1 dropped
	J fs = J::array();
	if (k == "mvc2") { fs.push_back(row1("Normal", "6 frames shown, then 1 dropped (1 in 7)")); fs.push_back(row1("Turbo", "4 shown, then 1 dropped (1 in 5)")); }
	else if (k == "mvc1" || k == "mshvsf") { fs.push_back(row1("Normal", "no frames dropped")); fs.push_back(row1("Turbo 1", "6 shown, then 1 dropped (1 in 7)")); fs.push_back(row1("Turbo 2", "4 shown, then 1 dropped (1 in 5)")); }
	else if (k == "xvsf") { fs.push_back(row1("Normal", "no frames dropped")); fs.push_back(row1("Turbo 1", "10 shown, then 1 dropped (1 in 11)")); fs.push_back(row1("Turbo 2", "6 shown, then 1 dropped (1 in 7)")); }
	else if (k == "msh") { fs.push_back(row1("Normal", "no frames dropped")); fs.push_back(row1("Turbo", "10 shown, then 1 dropped (1 in 11)")); }
	else fs.push_back(row1("Normal", "no frameskip"));
	int hs[3] = { 11, 18, 24 };
	if (k == "xvsf" || k == "mshvsf") { hs[0] = 14; }
	if (k == "msh") { hs[0] = 8; hs[1] = 12; hs[2] = 16; }
	if (k == "cota") { hs[0] = 7; hs[1] = 9; hs[2] = 13; }
	std::string hst = std::to_string(hs[0]) + " / " + std::to_string(hs[1]) + " / " + std::to_string(hs[2]) + " frames (light, medium, heavy)";

	if (k == "mvc2") {
		J e = J::array();
		e.push_back(row("Hit stun (ground)", hst + ". Strength comes from the row; a row with no strength goes by its power (5+ medium, 12+ heavy)", "ground.hittime " + std::to_string(hs[0]) + ", " + std::to_string(hs[1]) + ", " + std::to_string(hs[2])));
		e.push_back(row("Hit stun (air)", "the row's air recovery delay, 16 when it is 0", "air.hittime"));
		e.push_back(row("Block stun", "11 / 14 / 18 frames by strength; specials and supers 18; a row's guard time overrides it", "guard.hittime 11, 14, 18"));
		e.push_back(row("Gravity, knocked into the air", "0.375 a frame each frame", "yaccel 0.4"));
		e.push_back(row("Air knockback", "power table 400, 500, 600, 700, 800, 900, 1000, 1150, 1300, 1500, 1700, 2000, 2500, 3000, 3500, 4000; x = power x cos / 150, y = power x sin / 125, angle in 32 steps of 11.25 degrees; capped at 32 a frame",
			"air.velocity: x times 0.833, y times 1.071"));
		e.push_back(row("Ground push (hit and block the same)", "light 30, medium 54, heavy 78, heavy+ 110 px in total; strongest-push flag 68", "ground.velocity -3.75, -6.75, -9.75, -13.75, -8.5 (with 0.85 friction)"));
		e.push_back(row("Pushblock", "ground: the attacker is pushed 16 a frame for 6, 12 for 4, 8 for 5, 4 for 4, 2 for 4, 1 for 4 (212 px over 27 frames); air: 3 a frame", "about -26.5 with 0.85 friction; air x -2.5"));
		e.push_back(row("Air block", "block stun by the same rule; the blocker slides back 5 + power a frame and keeps a 16th of the fall speed, then gravity 0.375", "x -(5 + power) x 0.833"));
		e.push_back(row("Chip damage", "specials and supers: damage after defense / 8, at least 1; can K.O.", "hitdef damage = hit, chip"));
		e.push_back(row("Super freeze", "44 frames, then the opponents stay frozen 10 more; throws are locked 12 / 30 frames after", "superpause 44, p2 pausetime 10"));
		e.push_back(row("Juggles", "no juggle limit; the juggle byte only counts against armor", "juggle = 0"));
		e.push_back(row("Health", "144 for everyone; the damage-taken rate differs (table below)", "life 1000, defence per character"));
		e.push_back(row("Low health", "36 or less: hits do 75%; 19 or less: 62.5%", "needs a Statedef -2"));
		e.push_back(row("Assists", "a character not on point takes an extra 1/16; variable combination hits do 87.5%", ""));
		e.push_back(row("Combo scaling (normals and specials)", "100, 100, 100, 100, 94, 88, 81, 75, 50, 44, 38, 31, 25, 19, 13, 6, then 3% by hit number", ""));
		e.push_back(row("Meter", "1 level = 144, 5 levels. On whiff: light 2, medium 6, heavy 8, launcher 5, throw 8, specials their own, supers 0. On hit: the row's meter byte, else 8 for specials, else the whiff amount; the victim gets the base. Combo scale 32, 32, 30, 28, 16, 8, 4, 2, 1 / 32. Blocking gives none",
			"poweradd: x 1000 / 144"));
		S.push_back(sec("Engine numbers (MvC2)", "The same for every character. From the MvC2 decompilation (pl_dmg.c, pl_sub.c, chrdef.c).", J::array({ "", "MvC2 (arcade px)", "MUGEN" }), e));
		// every character's defense and movement basics
		J d = J::array(), mv = J::array();
		std::vector<int> ord; for (int i = 0; i < (int)g.chars.size() && i < 59; i++) ord.push_back(i);
		std::stable_sort(ord.begin(), ord.end(), [](int a, int b) { return mvc2mv::def_rate[a] < mvc2mv::def_rate[b]; });
		for (int i : ord) {
			int r = mvc2mv::def_rate[i];
			d.push_back({ { "name", g.chars[i].name }, { "cells", J::array({ std::to_string(r) + " / 32", num(std::round(100.0 * r / 32)) + "%", num(std::round(3200.0 / r)), num(std::round(144.0 * 32 / r)), num(std::round(32000.0 / r)) }) } });
		}
		S.push_back(sec("Defense and effective health (every character)", "Everyone has 144 health; each hit is multiplied by the damage-taken rate. In MUGEN keep life 1000 and set defence = 3200 / rate.",
			J::array({ "Character", "Damage taken rate", "Damage taken", "MUGEN defence", "Effective health", "Effective health (MUGEN)" }), d));
		S.push_back(walk_table(g));
		// magic series: each normal's chain table from the code
		static const char *stance[3] = { "standing", "crouching", "jumping" };
		for (int st = 0; st < 3; st++) {
			J rows = J::array(); int differ = 0;
			for (auto &c : g.chars) {
				if (c.name.rfind("(id", 0) == 0) continue;
				J cells = J::array(); bool any = false;
				for (int k = 0; k < 6; k++) {
					int t[4]; std::string cell;
					if (mvc2code::chain(c.id, st * 6 + k, t)) {
						any = true;
						static const char *pn[3] = { "LP", "MP", "HP" }, *kn[3] = { "LK", "MK", "HK" };
						for (int i = 0; i < 4; i++) if (t[i] >= 0 && t[i] <= 2) { if (!cell.empty()) cell += " "; cell += (i < 2 ? pn : kn)[t[i]]; }
						if (cell.empty()) cell = "-";
					} else cell = "?";
					cells.push_back(cell);
				}
				if (any) { rows.push_back({ { "name", c.name }, { "cells", cells } }); differ++; }
			}
			S.push_back(sec(std::string("Magic series: ") + stance[st] + " normals (every character)",
				"What each normal chains into once it hits or is blocked, from each character's chain tables in the code. MvC2 has two strengths per button: "
				"pressing a light again gives the medium (shown as MP or MK). \"-\" chains into nothing; \"?\" the code sets no table here (often a command normal takes the row).",
				J::array({ "Character", "after LP", "after MP", "after HP", "after LK", "after MK", "after HK" }), rows));
		}
	} else {
		J e = J::array();
		e.push_back(row1("Hit stun (ground)", hst + ", from this game's flinch animations"));
		if (k == "mvc1") e.push_back(row1("Health", "144 (read from the game's health byte)"));
		e.push_back(row1("Not read from this game yet", "block stun, push, knockback, gravity, meter and defense. The data pages use MvC2's rules on this game's rows for those, so treat them as close, not exact."));
		S.push_back(sec(std::string("Engine numbers (") + g.title() + ")", "", J::array({ "", "Value" }), e));
		S.push_back(walk_table(g));
	}
	S.push_back(sec("Game speed and frameskip", "From Dammit's frameskip table (combovid.com/?p=5002). Frame data in this program counts game frames; the Frame tab's speed menu shows what you see on screen.",
		J::array({ "", "Frames" }), fs));
	return j;
}

static std::string esc(const std::string &s) {
	std::string o; for (char c : s) { if (c == '<') o += "&lt;"; else if (c == '>') o += "&gt;"; else if (c == '&') o += "&amp;"; else if (c == '"') o += "&quot;"; else o += c; } return o;
}
static std::string txt(const J &v) { return v.is_string() ? v.get<std::string>() : v.dump(); }

std::string game_html(const J &j) {
	std::string title = j.value("game", std::string("Game")) + " universal data";
	std::string h = "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"><title>" + esc(title) + "</title><style>"
		":root{color-scheme:light dark;--bg:light-dark(#f6f8f9,#0b1a21);--ink:light-dark(#10232c,#e6eef1);--mute:light-dark(#4d6470,#9fb3bc);--line:light-dark(#cfdbe0,#24404c);--acc:light-dark(#b0306a,#ff7fb6)}"
		"body{margin:0;font:16px/1.5 system-ui,sans-serif;background:var(--bg);color:var(--ink)}main{max-width:1100px;margin:auto;padding:16px}h1{font-size:26px;margin:8px 0}h2{font-size:20px;margin:28px 0 6px}"
		"p{color:var(--mute);max-width:75ch}nav a{margin-right:14px;color:var(--acc)}.scroll{overflow-x:auto}table{border-collapse:collapse;width:100%}th,td{border:1px solid var(--line);padding:6px 8px;text-align:left;vertical-align:top}"
		"thead th{background:light-dark(#e8eff2,#132b35)}tbody th{font-weight:600}</style></head><body><main><h1>" + esc(title) + "</h1>"
		"<p>Read by Fighting Game Data Viewer from the game's own data. The same for every character unless a table says otherwise.</p><nav>";
	int i = 0;
	for (auto &s : j["sections"]) h += "<a href=\"#u" + std::to_string(i++) + "\">" + esc(s.value("title", std::string())) + "</a>";
	h += "</nav>";
	i = 0;
	for (auto &s : j["sections"]) {
		h += "<section id=\"u" + std::to_string(i++) + "\"><h2>" + esc(s.value("title", std::string())) + "</h2>";
		std::string note = s.value("note", std::string()); if (!note.empty()) h += "<p>" + esc(note) + "</p>";
		size_t nc = 0; for (auto &r : s["rows"]) if (r.contains("cells")) nc = std::max(nc, r["cells"].size());
		std::vector<std::string> cols; if (s.contains("columns")) for (auto &c : s["columns"]) cols.push_back(txt(c));
		if (cols.size() != nc + 1) cols.insert(cols.begin(), "");
		while (cols.size() < nc + 1) cols.push_back("");
		h += "<div class=\"scroll\"><table><thead><tr>";
		for (auto &c : cols) h += "<th>" + esc(c) + "</th>";
		h += "</tr></thead><tbody>";
		for (auto &r : s["rows"]) {
			h += "<tr><th>" + esc(r.value("name", std::string())) + "</th>";
			for (auto &c : r["cells"]) h += "<td>" + esc(txt(c)) + "</td>";
			h += "</tr>";
		}
		h += "</tbody></table></div></section>";
	}
	return h + "</main></body></html>\n";
}
}
namespace uni {
J movement(Game &g, int id) { return !strcmp(g.key(), "mvc2") ? mvc2_movement(id) : cps2_movement(g, id); }
}
