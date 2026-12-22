#include "mvc2_code.h"
#include "mvc2_links.h"
#include "old_links.h"
#include "old_seen.h"
#include <cstdlib>
#include <cstring>

namespace mvc2code {
static std::vector<int> parse_rows(const char *s) {
	std::vector<int> v;
	while (*s) { char *e; long r = strtol(s, &e, 10); if (e == s) break; v.push_back((int)r); s = *e == ',' ? e + 1 : e; }
	return v;
}
const char *row_name(int ch, int row) {
	for (auto &r : mvc2lk::row_names) if (r.ch == ch && r.row == row) return r.name;
	return nullptr;
}
std::vector<std::pair<int, int>> anims_for_row(int ch, int row) {
	std::vector<std::pair<int, int>> out;
	for (auto &l : mvc2lk::links) if (l.ch == ch) for (int r : parse_rows(l.rows)) if (r == row) { out.push_back({ l.group, l.anim }); break; }
	return out;
}
std::vector<int> rows_for_anim(int ch, int group, int anim) {
	for (auto &l : mvc2lk::links) if (l.ch == ch && l.group == group && l.anim == anim) return parse_rows(l.rows);
	return {};
}
std::string funcs_for_anim(int ch, int group, int anim) {
	for (auto &l : mvc2lk::links) if (l.ch == ch && l.group == group && l.anim == anim) return l.funcs;
	return "";
}
bool chain(int ch, int row, int out[4]) {
	for (auto &c : mvc2lk::chains) if (c.ch == ch && c.row == row) { out[0] = c.lp; out[1] = c.hp; out[2] = c.lk; out[3] = c.hk; return true; }
	return false;
}
std::string chain_text(int ch, int row) {
	int t[4]; if (!chain(ch, row, t)) return "";
	// the press (LP, HP, LK, HK) gives that kind's normal of this strength (0 light, 1 the second light = medium, 2 heavy)
	static const char *btn[4] = { "LP", "HP", "LK", "HK" }, *str[3] = { "light", "medium", "heavy" }, *kind[4] = { "punch", "punch", "kick", "kick" };
	std::string s;
	for (int i = 0; i < 4; i++) {
		if (t[i] < 0 || t[i] > 2) continue;
		if (!s.empty()) s += ", ";
		s += std::string(btn[i]) + ": " + str[t[i]] + " " + kind[i];
	}
	return s.empty() ? "nothing" : s;
}
std::string cancel_frames(const Anim &a, bool special) {
	// normals: every frame without 0x20 (no cancel); specials: into a super while the attack phase (0x80) lasts
	std::string out; int t = 0, start = -1;
	auto ok = [&](const Frame &f) { if (f.atk_flag < 0) return false; return special ? (f.atk_flag & 0xe0) == 0x80 : !(f.atk_flag & 0x20); };
	auto close = [&](int end) { if (start < 0) return; if (!out.empty()) out += ", "; out += std::to_string(start + 1) + (end > start + 1 ? "-" + std::to_string(end) : ""); start = -1; };
	for (auto &f : a.frames) {
		if (!f.dur) continue;
		if (ok(f)) { if (start < 0) start = t; }
		else close(t);
		t += f.dur;
	}
	close(t);
	return out;
}
std::vector<int> old_rows_for_anim(const char *game, int ch, int group, int anim, std::string *name) {
	for (auto &l : oldlk::links) if (l.game && !strcmp(l.game, game) && l.ch == ch && l.group == group && l.anim == anim) { if (name) *name = l.name; return parse_rows(l.rows); }
	// rows seen set while the animation played (MAME play logs)
	for (auto &l : oldseen::rows) if (l.game && !strcmp(l.game, game) && l.ch == ch && l.group == group && l.anim == anim) return parse_rows(l.rows);
	return {};
}
std::vector<std::pair<int, int>> old_anims_for_row(const char *game, int ch, int row) {
	std::vector<std::pair<int, int>> out;
	for (auto &l : oldlk::links) if (l.game && !strcmp(l.game, game) && l.ch == ch) for (int r : parse_rows(l.rows)) if (r == row) { out.push_back({ l.group, l.anim }); break; }
	for (auto &l : oldseen::rows) if (l.game && !strcmp(l.game, game) && l.ch == ch) for (int r : parse_rows(l.rows)) if (r == row) {
		bool have = false; for (auto &o : out) if (o.first == l.group && o.second == l.anim) have = true;
		if (!have) out.push_back({ l.group, l.anim }); break; }
	return out;
}
}
