// Fighting Game Data Viewer: reads sprites, animations and boxes from the user's own ROMs.
// Nothing from the games ships with the program.
#include "core.h"
#include "export.h"
#include "movedata.h"
#include "ripper.h"
#include "universal.h"
#include "mvc2_code.h"
#include "sound_mvc2.h"
#include "sound_cps2.h"
#include "music.h"
#include "../third/imgui.h"
#include "../third/imgui_impl_sdl3.h"
#include "../third/imgui_impl_sdlrenderer3.h"
#include <SDL3/SDL.h>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <cstring>
#include <cmath>
#include <algorithm>

namespace fs = std::filesystem;
bool mvc2_push_box(Game *g, int id, int stance, Box &out);

static const char *VERSION = "0.12.1";

static fs::path u8p(const std::string &s) { return fs::path((const char8_t *)s.c_str()); }
static std::string p8(const fs::path &p) { return (const char *)p.u8string().c_str(); }

// ------------------------------------------------------------------ app state
struct App {
	SDL_Window *win = nullptr;
	SDL_Renderer *ren = nullptr;
	std::vector<std::string> rom_dirs; std::string data_dir, out_dir, pref_dir, html_dir;
	bool show_folders = false;
	std::vector<std::unique_ptr<Game>> games;
	std::vector<int> gstate;           // 0 untried, 1 open, -1 failed
	std::vector<std::string> gerr;
	int gi = -1, ci = -1, grp = -1, an = -1;
	int frame = 0, tick = 0;           // frame in the animation, game frames spent in it
	bool playing = false, loop_play = true;
	float speed = 1.0f; double acc = 0;
	int pal = 0, zoom = 3;
	int turbo = 0; long rf = 0;
	bool face_right = true, show_box[BOX_KINDS] = { true, true, true, true, true }, show_axis = true, show_sprite = true;
	int stance = -1;                   // -1 auto
	std::map<uint32_t, Image8> imgs;
	std::map<uint32_t, SDL_Texture *> tex;
	int tex_pal = -1;
	MoveDB db;
	MoveDB::File *mf = nullptr;
	std::map<std::pair<int, int>, std::string> move_names;
	ExportOpts eo;
	std::string air, status, filter;
	bool air_whole = false, air_dirty = true;
	std::mutex pick_mx; std::string picked; int pick_target = 0;
	int sel_move = -1;
	bool jump_to_anim = false;
};
static App A;
static std::string g_force_tab; static int g_frames = 0;
static ImGuiTabItemFlags tabf(const char *n) { return (g_frames < 2 && g_force_tab == n) ? ImGuiTabItemFlags_SetSelected : 0; }

static Game *G() { return A.gi >= 0 && A.gstate[A.gi] == 1 ? A.games[A.gi].get() : nullptr; }
static Character *C() { Game *g = G(); return g && A.ci >= 0 && A.ci < (int)g->chars.size() ? &g->chars[A.ci] : nullptr; }
static Anim *AN() {
	Character *c = C(); if (!c || !c->loaded || A.grp < 0 || A.grp >= (int)c->groups.size()) return nullptr;
	auto &g = c->groups[A.grp]; return A.an >= 0 && A.an < (int)g.anims.size() ? &g.anims[A.an] : nullptr;
}

static void clear_tex() {
	for (auto &t : A.tex) SDL_DestroyTexture(t.second);
	A.tex.clear();
}

// ------------------------------------------------------------------ settings
static std::string ini_path() { return A.pref_dir + "frameviewer.cfg"; }
static void load_settings() {
	std::ifstream f(u8p(ini_path()));
	std::string l;
	while (std::getline(f, l)) {
		auto k = l.find('='); if (k == std::string::npos) continue;
		std::string a = l.substr(0, k), b = l.substr(k + 1);
		if (a == "rom") { if (!b.empty()) A.rom_dirs.push_back(b); } else if (a == "data") A.data_dir = b; else if (a == "out") A.out_dir = b; else if (a == "html") A.html_dir = b;
		else if (a == "zoom") A.zoom = std::clamp(atoi(b.c_str()), 1, 8);
		else if (a == "face_right_export") A.eo.face_right = b == "1";
		else if (a == "scale320") A.eo.scale_320 = b == "1";
		else if (a == "action_base") A.eo.action_base = atoi(b.c_str());
	}
}
static void save_settings() {
	std::string s;
	for (auto &d : A.rom_dirs) s += "rom=" + d + "\n";
	s += "data=" + A.data_dir + "\nout=" + A.out_dir + "\nhtml=" + A.html_dir + "\nzoom=" + std::to_string(A.zoom) +
		"\nface_right_export=" + (A.eo.face_right ? "1" : "0") + "\nscale320=" + (A.eo.scale_320 ? "1" : "0") + "\naction_base=" + std::to_string(A.eo.action_base) + "\n";
	write_file(ini_path(), s);
}

// ------------------------------------------------------------------ selection
static void rebuild_move_names() {
	A.move_names.clear(); A.mf = nullptr;
	Game *g = G(); Character *c = C(); if (!g || !c) return;
	A.mf = const_cast<MoveDB::File *>(A.db.find(c->name));
	// MvC2: names from the code for animations the data file doesn't name (added after, so the file wins)
	std::map<std::pair<int, int>, std::string> code;
	if (strcmp(g->key(), "mvc2")) for (auto &G : c->groups) for (auto &a : G.anims) {
		std::string nm; mvc2code::old_rows_for_anim(g->key(), c->id, a.group, a.index, &nm); if (!nm.empty()) { nm = nm.substr(0, nm.find(" (")); nm = nm.substr(0, nm.find(": ")); code[{ a.group, a.index }] = nm; }
	}
	if (!strcmp(g->key(), "mvc2")) for (auto &G : c->groups) for (auto &a : G.anims)
		for (int r : mvc2code::rows_for_anim(c->id, a.group, a.index)) if (const char *n = mvc2code::row_name(c->id, r)) { std::string nm = n; nm = nm.substr(0, nm.find(" (")); nm = nm.substr(0, nm.find(": ")); code[{ a.group, a.index }] = nm; break; }
	struct Fill { std::map<std::pair<int, int>, std::string> &mn, &cd; ~Fill() { for (auto &[k, v] : cd) if (!mn.count(k)) mn[k] = v; } } fill{ A.move_names, code };
	if (!A.mf) return;
	for (auto &m : A.mf->j["moves"]) {
		std::string nm = m.value("name", std::string("?"));
		for (auto &p : move_anims(m, g->key(), g->json_name())) {
			auto &s = A.move_names[p];
			if (s.empty()) s = nm; else if (s.find(nm) == std::string::npos) s += ", " + nm;
		}
	}
	// names the person gave animations themselves win
	auto &j = A.mf->j;
	if (j.contains("anim_names") && j["anim_names"].contains(g->key()))
		for (auto &[k, v] : j["anim_names"][g->key()].items()) { int gg, nn; if (sscanf(k.c_str(), "%d,%d", &gg, &nn) == 2 && v.is_string()) A.move_names[{ gg, nn }] = v.get<std::string>(); }
}

static void select_anim(int grp, int an) {
	A.grp = grp; A.an = an; A.frame = 0; A.tick = 0; A.acc = 0; A.air_dirty = true;
	if (G() && C()) { int p = G()->pal_for_group(*C(), grp); if (p >= 0 && p / 2 != A.pal / 2 && p + (A.pal & 1) < C()->npal) A.pal = p + (A.pal & 1); }
}

static void select_char(int ci) {
	Game *g = G(); if (!g) return;
	A.ci = ci; clear_tex(); A.imgs.clear(); A.pal = 0; A.grp = A.an = -1; A.sel_move = -1;
	Character *c = C();
	if (c) {
		g->load(*c);
		// start on the first animation
		for (int i = 0; i < (int)c->groups.size() && A.grp < 0; i++) if (!c->groups[i].anims.empty()) select_anim(i, 0);
	}
	rebuild_move_names();
	A.air_dirty = true;
}

static void step_tick();
struct Turbo { const char *label; int n; };   // n frames shown, then one dropped (Dammit's frameskip table, combovid.com/?p=5002)
static std::vector<Turbo> turbos() {
	Game *g = G(); std::string k = g ? g->key() : "";
	if (k == "mvc2") return { {"Raw game frames (no skip)", 0}, {"Normal (1 in 7 skipped)", 6}, {"Turbo (1 in 5 skipped)", 4} };
	if (k == "mvc1" || k == "mshvsf") return { {"Normal", 0}, {"Turbo 1 (1 in 7 skipped)", 6}, {"Turbo 2 (1 in 5 skipped)", 4} };
	if (k == "xvsf") return { {"Normal", 0}, {"Turbo 1 (1 in 11 skipped)", 10}, {"Turbo 2 (1 in 7 skipped)", 6} };
	if (k == "msh") return { {"Normal", 0}, {"Turbo (1 in 11 skipped)", 10} };
	return { {"Normal (COTA has no frameskip)", 0} };
}
static int turbo_n() { auto t = turbos(); return t[std::clamp(A.turbo, 0, (int)t.size() - 1)].n; }
static void real_frame() {   // one frame on screen at the chosen speed
	step_tick();
	int n = turbo_n();
	if (n && ++A.rf % n == 0) step_tick();
}

static void select_game(int gi) {
	A.turbo = 0;
	A.gi = gi; A.ci = -1; clear_tex(); A.imgs.clear(); A.grp = A.an = -1;
	if (A.gstate[gi] == 0 || A.gstate[gi] == -1) {
		std::string err;
		// try each ROM folder; keep the first error that isn't just "not found"
		std::string first;
		A.gstate[gi] = -1;
		for (auto &d : A.rom_dirs) {
			err.clear();
			if (A.games[gi]->open(d, err)) { A.gstate[gi] = 1; A.gerr[gi].clear(); break; }
			if (first.empty() || first.find("not found") != std::string::npos) first = err;
		}
		if (A.gstate[gi] != 1) A.gerr[gi] = A.rom_dirs.empty() ? "No ROM folders yet: Folders > Add ROM folder" : first + " (looked in " + std::to_string(A.rom_dirs.size()) + " folder" + (A.rom_dirs.size() == 1 ? "" : "s") + ")";
	}
	if (A.gstate[gi] == 1) select_char(0);
}

// ------------------------------------------------------------------ sprites
static const Image8 *image(uint32_t spr) {
	auto it = A.imgs.find(spr);
	if (it != A.imgs.end()) return &it->second;
	Image8 im; if (!G()->render(*C(), spr, im)) return nullptr;
	return &(A.imgs[spr] = std::move(im));
}

static void cur_palette(uint8_t rgba[1024]) { G()->palette(*C(), A.pal, rgba); }

static SDL_Texture *texture(uint32_t spr) {
	if (A.tex_pal != A.pal) { clear_tex(); A.tex_pal = A.pal; }
	auto it = A.tex.find(spr);
	if (it != A.tex.end()) return it->second;
	const Image8 *im = image(spr); if (!im || im->w <= 0) return nullptr;
	uint8_t pal[1024]; cur_palette(pal);
	std::vector<uint8_t> rgba(im->w * im->h * 4);
	for (int i = 0; i < im->w * im->h; i++) { uint8_t v = im->px[i]; if (v) memcpy(&rgba[4 * i], &pal[4 * v], 4); }
	SDL_Texture *t = SDL_CreateTexture(A.ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, im->w, im->h);
	if (!t) return nullptr;
	SDL_UpdateTexture(t, nullptr, rgba.data(), im->w * 4);
	SDL_SetTextureScaleMode(t, SDL_SCALEMODE_NEAREST);
	SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
	return A.tex[spr] = t;
}

// ------------------------------------------------------------------ playback
static bool is_mvc2() { return G() && !strcmp(G()->key(), "mvc2"); }
static int eff_dur(const Frame &f) { return f.dur ? f.dur : (is_mvc2() ? 0 : 1); }

static void on_frame_enter();
static nlohmann::ordered_json *anim_link(bool create);
static void step_tick() {
	Anim *a = AN(); if (!a || a->frames.empty()) return;
	int was = A.frame;
	int n = (int)a->frames.size();
	A.tick++;
	int guard = 0;
	while (A.tick >= eff_dur(a->frames[A.frame]) && guard++ < 1000) {
		bool last = A.frame == n - 1;
		if (last && a->frames[A.frame].dur == 0) { A.tick = 0; A.playing = false; return; } // held frame
		A.tick = 0;
		if (!last) A.frame++;
		else if (a->loop >= 0) A.frame = a->loop;
		else if (A.loop_play) A.frame = 0;
		else { A.playing = false; A.tick = std::max(0, eff_dur(a->frames[A.frame]) - 1); return; }
		if (eff_dur(a->frames[A.frame]) > 0) break;
	}
	if (A.frame != was) on_frame_enter();
}
static int start_tick_of(const Anim &a, int fi) { int t = 0; for (int i = 0; i < fi && i < (int)a.frames.size(); i++) t += eff_dur(a.frames[i]); return t; }
static int total_ticks(const Anim &a) { return start_tick_of(a, (int)a.frames.size()); }

// ------------------------------------------------------------------ folder picking
static void SDLCALL pick_cb(void *ud, const char *const *list, int) {
	if (!list || !list[0]) return;
	std::lock_guard<std::mutex> l(A.pick_mx); A.picked = list[0]; A.pick_target = (int)(intptr_t)ud;
}
static void pick_folder(int target, const std::string &start) {
	SDL_ShowOpenFolderDialog(pick_cb, (void *)(intptr_t)target, A.win, start.empty() ? nullptr : start.c_str(), false);
}
static void apply_pick() {
	std::string p; int t;
	{ std::lock_guard<std::mutex> l(A.pick_mx); p = A.picked; t = A.pick_target; A.picked.clear(); }
	if (p.empty()) return;
	if (t == 1) { if (std::find(A.rom_dirs.begin(), A.rom_dirs.end(), p) == A.rom_dirs.end()) A.rom_dirs.push_back(p); for (auto &s : A.gstate) if (s != 1) s = 0; if (A.gi >= 0 && A.gstate[A.gi] != 1) select_game(A.gi); }
	if (t == 2) { A.data_dir = p; A.db.scan(A.data_dir); rebuild_move_names(); }
	if (t == 3) A.out_dir = p;
	if (t == 4) A.html_dir = p;
	save_settings();
}

// ------------------------------------------------------------------ exports
static std::string out_folder_for(Game *g, Character *c) { return A.out_dir + "/" + g->key() + "/" + safe_name(c->name); }
static std::string out_folder() { return out_folder_for(G(), C()); }
// the palette used for a character's export: the one picked when it's the one on screen, else its first
static int export_pal(Game *g, Character *c) { return g == G() && c == C() ? A.pal : 0; }
static int export_sprites_for(Game *g, Character *c, const std::string &dir) {
	std::string sd = dir + "/sprites"; make_dirs(sd);
	uint8_t pal[1024]; g->palette(*c, export_pal(g, c), pal);
	std::string list = "; group, image, axis x, axis y, file, source\n";
	int n = 0;
	for (auto s : c->sprites) {
		Image8 im; if (!g->render(*c, s, im)) continue;
		if (A.eo.face_right) im = mirror(im);
		int no = c->sprite_no[s];
		std::string fn = "0-" + std::to_string(no) + ".png";
		if (write_png8(sd + "/" + fn, im, pal)) n++;
		list += "0, " + std::to_string(no) + ", " + std::to_string(im.ox) + ", " + std::to_string(im.oy) + ", sprites/" + fn + ", " + g->sprite_label(s) + "\n";
	}
	write_file(dir + "/sprites.txt", list);
	return n;
}
static std::string export_air_for(Game *g, Character *c, const std::string &dir) {
	std::string fn = dir + "/" + safe_name(c->name) + "_" + g->key() + ".air";
	write_file(fn, air_text(*g, *c, A.eo, nullptr, g == G() && c == C() ? &A.move_names : nullptr));
	return fn;
}
static int export_acts_for(Game *g, Character *c, const std::string &dir) {
	int n = 0;
	std::string pd = dir + "/palettes"; make_dirs(pd);
	for (int i = 0; i < c->npal; i++) {
		uint8_t p[1024]; g->palette(*c, i, p);
		if (write_act(pd + "/" + safe_name(c->name) + "_" + std::to_string(i + 1) + ".act", p)) n++;
	}
	return n;
}
static int export_sprites(const std::string &dir) { return export_sprites_for(G(), C(), dir); }
static std::string export_air(const std::string &dir) { return export_air_for(G(), C(), dir); }
static int export_acts(const std::string &dir) { return export_acts_for(G(), C(), dir); }

// ------------------------------------------------------------------ UI pieces
static ImU32 box_col(int k, int a) {
	static const int c[BOX_KINDS][3] = { {40, 120, 255}, {255, 40, 40}, {255, 170, 0}, {40, 220, 90}, {230, 230, 230} };
	return IM_COL32(c[k][0], c[k][1], c[k][2], a);
}

static void draw_canvas() {
	ImVec2 p0 = ImGui::GetCursorScreenPos(), sz = ImGui::GetContentRegionAvail();
	sz.y = std::max(sz.y, 100.0f);
	ImDrawList *dl = ImGui::GetWindowDrawList();
	dl->AddRectFilled(p0, ImVec2(p0.x + sz.x, p0.y + sz.y), IM_COL32(48, 52, 64, 255));
	ImGui::InvisibleButton("canvas", sz);
	if (ImGui::IsItemHovered()) {
		float w = ImGui::GetIO().MouseWheel;
		if (w > 0 && A.zoom < 8) A.zoom++;
		if (w < 0 && A.zoom > 1) A.zoom--;
	}
	float z = (float)A.zoom;
	ImVec2 o(std::floor(p0.x + sz.x * 0.5f), std::floor(p0.y + sz.y - 40));
	dl->PushClipRect(p0, ImVec2(p0.x + sz.x, p0.y + sz.y), true);
	dl->AddLine(ImVec2(p0.x, o.y), ImVec2(p0.x + sz.x, o.y), IM_COL32(90, 95, 110, 255));
	Anim *a = AN();
	if (a && !a->frames.empty()) {
		const Frame &f = a->frames[std::clamp(A.frame, 0, (int)a->frames.size() - 1)];
		if (A.show_sprite && f.has_spr) {
			const Image8 *im = image(f.spr);
			SDL_Texture *t = texture(f.spr);
			if (im && t) {
				float x0 = A.face_right ? o.x - (im->w - im->ox) * z : o.x - im->ox * z;
				float y0 = o.y - im->oy * z;
				ImVec2 uv0 = A.face_right ? ImVec2(1, 0) : ImVec2(0, 0), uv1 = A.face_right ? ImVec2(0, 1) : ImVec2(1, 1);
				dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)t), ImVec2(x0, y0), ImVec2(x0 + im->w * z, y0 + im->h * z), uv0, uv1);
			}
		}
		auto draw_box = [&](const Box &b) {
			if (!A.show_box[b.kind]) return;
			float x1 = (float)(b.x - b.w), x2 = (float)(b.x + b.w);
			if (A.face_right) { float t = -x2; x2 = -x1; x1 = t; }
			ImVec2 q0(o.x + x1 * z, o.y + (b.y - b.h) * z), q1(o.x + x2 * z, o.y + (b.y + b.h) * z);
			dl->AddRectFilled(q0, q1, box_col(b.kind, b.kind == BOX_PUSH ? 25 : 60));
			dl->AddRect(q0, q1, box_col(b.kind, 255), 0, 0, b.kind == BOX_ATTACK ? 2.0f : 1.0f);
		};
		if (G()->has_push_box() && !a->effect) {
			Box pb; int st = A.stance >= 0 ? A.stance : a->stance;
			if (mvc2_push_box(G(), C()->id, st, pb)) draw_box(pb);
		}
		for (auto &b : f.boxes) if (b.kind == BOX_HURT || b.kind == BOX_CATCH) draw_box(b);
		for (auto &b : f.boxes) if (b.kind != BOX_HURT && b.kind != BOX_CATCH) draw_box(b);
	}
	if (A.show_axis) {
		dl->AddLine(ImVec2(o.x - 8, o.y), ImVec2(o.x + 9, o.y), IM_COL32(255, 255, 0, 255));
		dl->AddLine(ImVec2(o.x, o.y - 8), ImVec2(o.x, o.y + 9), IM_COL32(255, 255, 0, 255));
	}
	// legend
	float lx = p0.x + 8, ly = p0.y + 6;
	for (int k = 0; k < BOX_KINDS; k++) {
		if (k == BOX_PUSH && !(G() && G()->has_push_box())) continue;
		dl->AddRectFilled(ImVec2(lx, ly + 3), ImVec2(lx + 10, ly + 13), box_col(k, 200));
		dl->AddText(ImVec2(lx + 14, ly), IM_COL32(220, 220, 230, 255), box_kind_names[k]);
		lx += 22 + ImGui::CalcTextSize(box_kind_names[k]).x;
	}
	dl->PopClipRect();
}

static void left_panel() {
	ImGui::SeparatorText("Game");
	for (int i = 0; i < (int)A.games.size(); i++) {
		std::string lab = A.games[i]->title();
		if (A.gstate[i] == -1) lab += "  (not found)";
		if (ImGui::Selectable(lab.c_str(), A.gi == i)) select_game(i);
		if (A.gstate[i] == -1 && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", A.gerr[i].c_str());
	}
	Game *g = G();
	if (A.gi >= 0 && A.gstate[A.gi] == -1) ImGui::TextWrapped("%s", A.gerr[A.gi].c_str());
	if (!g) return;
	ImGui::SeparatorText("Character");
	ImGui::BeginChild("chars", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 9), ImGuiChildFlags_Borders);
	for (int i = 0; i < (int)g->chars.size(); i++) {
		char b[128]; snprintf(b, sizeof b, "%2d  %s", g->chars[i].id, g->chars[i].name.c_str());
		if (ImGui::Selectable(b, A.ci == i)) select_char(i);
	}
	ImGui::EndChild();
	Character *c = C(); if (!c) return;
	ImGui::SeparatorText("Animations");
	if (!c->error.empty()) ImGui::TextColored(ImVec4(1, .5f, .4f, 1), "%s", c->error.c_str());
	ImGui::SetNextItemWidth(-1);
	char fb[128]; snprintf(fb, sizeof fb, "%s", A.filter.c_str());
	if (ImGui::InputTextWithHint("##filter", "filter (name or move)", fb, sizeof fb)) A.filter = fb;
	std::string fl = lower(A.filter);
	ImGui::BeginChild("anims", ImVec2(0, 0), ImGuiChildFlags_Borders);
	for (int gi = 0; gi < (int)c->groups.size(); gi++) {
		auto &grp = c->groups[gi];
		if (grp.anims.empty()) continue;
		std::vector<int> show;
		for (int ai = 0; ai < (int)grp.anims.size(); ai++) {
			auto &an = grp.anims[ai];
			auto it = A.move_names.find({ an.group, an.index });
			std::string text = lower(an.name + " " + (it != A.move_names.end() ? it->second : "") + " " + grp.name);
			if (fl.empty() || text.find(fl) != std::string::npos) show.push_back(ai);
		}
		if (show.empty()) continue;
		char h[160]; snprintf(h, sizeof h, "%d  %s (%d)###g%d", gi, grp.name.c_str(), (int)grp.anims.size(), gi);
		if (!fl.empty() || (A.jump_to_anim && A.grp == gi)) ImGui::SetNextItemOpen(true);
		if (ImGui::TreeNodeEx(h, gi == A.grp ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
			for (int ai : show) {
				auto &an = grp.anims[ai];
				auto it = A.move_names.find({ an.group, an.index });
				int tt = total_ticks(an);
				bool atk = false; for (auto &f : an.frames) for (auto &b : f.boxes) atk |= b.kind == BOX_ATTACK || b.kind == BOX_THROW;
				char b[320];
				snprintf(b, sizeof b, "%d,%d  %s%s%s  [%df %dt]%s###a%d_%d", an.group, an.index, an.name.c_str(),
					it != A.move_names.end() ? (an.name.empty() ? "" : " - ") : "", it != A.move_names.end() ? it->second.c_str() : "",
					(int)an.frames.size(), tt, atk ? " *" : "", gi, ai);
				bool sel = A.grp == gi && A.an == ai;
				if (it != A.move_names.end()) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, .85f, .45f, 1));
				if (ImGui::Selectable(b, sel)) select_anim(gi, ai);
				if (it != A.move_names.end()) ImGui::PopStyleColor();
				if (sel && A.jump_to_anim) ImGui::SetScrollHereY();
			}
			ImGui::TreePop();
		}
	}
	A.jump_to_anim = false;
	ImGui::EndChild();
}

static void controls() {
	Anim *a = AN();
	if (!a) { ImGui::TextDisabled("Pick a game, a character and an animation."); return; }
	int n = (int)a->frames.size();
	if (ImGui::Button("|<")) { A.frame = 0; A.tick = 0; A.playing = false; }
	ImGui::SameLine(); if (ImGui::Button("<")) { A.frame = (A.frame + n - 1) % n; A.tick = 0; A.playing = false; }
	ImGui::SameLine(); if (ImGui::Button(A.playing ? "Pause" : "Play", ImVec2(60, 0))) A.playing = !A.playing;
	ImGui::SameLine(); if (ImGui::Button(">")) { A.frame = (A.frame + 1) % n; A.tick = 0; A.playing = false; }
	ImGui::SameLine(); if (ImGui::Button(">|")) { A.frame = n - 1; A.tick = 0; A.playing = false; }
	ImGui::SameLine(); if (ImGui::Button("+1 tick")) { A.playing = false; step_tick(); }
	ImGui::SameLine(); ImGui::Checkbox("Loop", &A.loop_play);
	ImGui::SameLine(); ImGui::SetNextItemWidth(110); ImGui::SliderFloat("Slow-mo", &A.speed, 0.05f, 1.0f, "%.2fx");
	{
		auto t = turbos(); A.turbo = std::clamp(A.turbo, 0, (int)t.size() - 1);
		ImGui::SameLine(); ImGui::SetNextItemWidth(200);
		if (ImGui::BeginCombo("Game speed", t[A.turbo].label)) {
			for (int i = 0; i < (int)t.size(); i++) if (ImGui::Selectable(t[i].label, i == A.turbo)) A.turbo = i;
			ImGui::EndCombo();
		}
	}
	ImGui::SameLine(); ImGui::SetNextItemWidth(90); ImGui::SliderInt("Zoom", &A.zoom, 1, 8);
	ImGui::SetNextItemWidth(-1);
	int f1 = A.frame + 1;
	if (ImGui::SliderInt("##frame", &f1, 1, n, "frame %d")) { A.frame = f1 - 1; A.tick = 0; A.playing = false; }
	const Frame &f = a->frames[A.frame];
	int st = start_tick_of(*a, A.frame);
	ImGui::Text("Frame %d / %d   time %d / %d (game frames)   lasts %d%s   %s", A.frame + 1, n, st + A.tick + 1, total_ticks(*a), f.dur,
		f.dur == 0 ? (is_mvc2() ? " (skipped)" : " (held)") : "", f.has_spr ? G()->sprite_label(f.spr).c_str() : "no sprite");
	if (f.has_spr) { auto it = C()->sprite_no.find(f.spr); if (it != C()->sprite_no.end()) { ImGui::SameLine(); ImGui::TextDisabled("(export image 0,%d)", it->second); } }
	ImGui::Checkbox("Sprite", &A.show_sprite);
	for (int k = 0; k < BOX_KINDS; k++) {
		if (k == BOX_PUSH && !G()->has_push_box()) continue;
		ImGui::SameLine(); ImGui::Checkbox(box_kind_names[k], &A.show_box[k]);
	}
	ImGui::SameLine(); ImGui::Checkbox("Axis", &A.show_axis);
	ImGui::Checkbox("Face right", &A.face_right);
	ImGui::SameLine(); ImGui::TextDisabled("Keys: Space play, Left/Right frame, . one game frame, mouse wheel zoom");
	if (G()->has_push_box()) {
		ImGui::SameLine(); ImGui::SetNextItemWidth(150);
		const char *sts[] = { "Push: auto", "Push: standing", "Push: crouching", "Push: air", "Push: lying" };
		int s = A.stance + 1; if (ImGui::Combo("##stance", &s, sts, 5)) A.stance = s - 1;
	}
}

static void related_movement();
// what a frame's sound byte asks for (MvC2: sound.c cg_se_req)
static std::string se_label(int se) {
	if (!se) return "";
	if (se < 0x80) return se <= 63 ? "voice " + std::to_string(se) : "";
	return se - 0x80 <= 80 ? "sound effect " + std::to_string(se - 0x80) : "";
}

// ------------------------------------------------------------------ sounds (MvC2)
static SDL_AudioStream *g_audio;
static std::map<std::pair<int, int>, std::vector<int16_t>> g_snd;   // (load type or -1 common, number)
static bool is_cps() { return G() && *G()->sound_set(); }
static bool cps_sound_ready(Game *g) {
	if (!g || !*g->sound_set()) return false;
	std::string err; return cpssnd::open(g->rom_folder, g->sound_set(), err);
}
static bool sound_game() { return G() && !strcmp(G()->key(), "mvc2"); }
static bool sound_ready() {
	if (is_cps()) return cps_sound_ready(G());
	if (!sound_game()) return false;
	if (!mvc2snd::ready() && G()->image()) mvc2snd::open(*G()->image());
	return mvc2snd::ready();
}
// the pack and number a frame's sound byte means: the character's voice, or a common effect
static bool se_target(int se, int lt, std::pair<int, int> &k) {
	if (!se) return false;
	if (se < 0x80) { if (se > 63) return false; k = { lt, se }; return true; }
	if (se - 0x80 > 80) return false;
	k = { -1, se - 0x80 }; return true;
}
static const std::vector<int16_t> *sound(std::pair<int, int> k) {
	if (k.first == -200) {   // a song of the game
		static std::map<std::pair<std::string, int>, std::vector<int16_t>> mcache;
		auto key = std::make_pair(std::string(G()->key()), k.second);
		auto it = mcache.find(key); if (it != mcache.end()) return &it->second;
		auto &v = mcache[key]; music::render(*G(), k.second, v); return &v;
	}
	if (k.first <= -100) {   // CPS2 sound command (game-wide), cached by game
		static std::map<std::pair<std::string, int>, std::vector<int16_t>> cache;
		if (!is_cps() || !cps_sound_ready(G())) return nullptr;
		auto key = std::make_pair(std::string(G()->sound_set()) + (k.first == -101 ? "L" : ""), k.second);
		auto it = cache.find(key); if (it != cache.end()) return &it->second;
		auto &v = cache[key]; cpssnd::render(G()->sound_set(), k.second, v, k.first == -101 ? 180.0 : 6.0); return &v;
	}
	auto it = g_snd.find(k); if (it != g_snd.end()) return &it->second;
	if (!sound_ready()) return nullptr;
	std::vector<int16_t> v; mvc2snd::render(k.first, k.second, v);
	return &(g_snd[k] = std::move(v));
}
static void play_sound(std::pair<int, int> k) {
	const std::vector<int16_t> *v = sound(k);
	if (!v || v->empty()) { A.status = "That sound is silent."; return; }
	if (!g_audio) {
		SDL_AudioSpec spec{ SDL_AUDIO_S16, 2, 44100 };
		g_audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
		if (g_audio) SDL_ResumeAudioStreamDevice(g_audio);
	}
	if (!g_audio) { A.status = std::string("No sound output: ") + SDL_GetError(); return; }
	SDL_ClearAudioStream(g_audio);
	SDL_PutAudioStreamData(g_audio, v->data(), (int)(v->size() * 2));
}
static std::string snd_name(std::pair<int, int> k) { char b[32]; snprintf(b, sizeof b, "%s%02d", k.first < 0 ? "common_se_" : "voice_", k.second); return b; }
// every frame of the character's animations that asks for each sound
static std::map<std::pair<int, int>, std::vector<std::string>> sound_uses(Character &c) {
	std::map<std::pair<int, int>, std::vector<std::string>> m;
	for (auto &gr : c.groups) for (auto &a : gr.anims) for (size_t i = 0; i < a.frames.size(); i++) {
		std::pair<int, int> k; if (!se_target(a.frames[i].se, c.id, k)) continue;
		m[k].push_back(std::to_string(a.group) + "," + std::to_string(a.index) + (a.name.empty() ? "" : " " + a.name) + " frame " + std::to_string(i + 1));
	}
	return m;
}
// the same, with where each one is, so the Sounds tab can jump to it
struct SoundUse { int gi, ai, fi; std::string label; };
static std::map<std::pair<int, int>, std::vector<SoundUse>> sound_use_links(Character &c) {
	std::map<std::pair<int, int>, std::vector<SoundUse>> m;
	for (int gi = 0; gi < (int)c.groups.size(); gi++) for (int ai = 0; ai < (int)c.groups[gi].anims.size(); ai++) {
		auto &a = c.groups[gi].anims[ai];
		for (size_t i = 0; i < a.frames.size(); i++) {
			std::pair<int, int> k; if (!se_target(a.frames[i].se, c.id, k)) continue;
			m[k].push_back({ gi, ai, (int)i, std::to_string(a.group) + "," + std::to_string(a.index) + (a.name.empty() ? "" : " " + a.name) + " frame " + std::to_string(i + 1) });
		}
	}
	return m;
}
// a character's sounds as WAVs in dir/sounds, the common ones once in common_dir, and sounds.txt saying where each plays
static int export_sounds_for(Game *g, Character *c, const std::string &dir, const std::string &common_dir) {
	if (*g->sound_set()) {
		// CPS2: the game's sounds aren't split by character yet, so every sound number goes once into the game's common folder
		std::error_code ec;
		if (fs::exists(fs::u8path(common_dir), ec) || !cps_sound_ready(g)) return 0;
		make_dirs(common_dir); int n = 0;
		for (int no = 0; no < cpssnd::count(g->sound_set()); no++) {
			std::vector<int16_t> v; if (!cpssnd::render(g->sound_set(), no, v)) continue;
			char b[32]; snprintf(b, sizeof b, "/sound_%03X.wav", no);
			if (mvc2snd::write_wav(common_dir + b, v)) n++;
		}
		write_file(common_dir + "/README.txt", std::string("Every sound number of ") + g->json_name() + " that makes a sound, played through the game's own sound driver (up to 6 seconds each; the low numbers are music, cut at 6 seconds here). Which character uses which number isn't known yet.\n");
		return n;
	}
	if (strcmp(g->key(), "mvc2") || !g->image() || !mvc2snd::open(*g->image())) return 0;
	int n = 0;
	std::string sd = dir + "/sounds"; make_dirs(sd);
	auto uses = sound_uses(*c);
	std::string txt = "; " + c->name + ": each sound and the animation frames that play it (group,number frame)\n";
	for (int no : mvc2snd::list(c->id)) {
		std::vector<int16_t> v; if (!mvc2snd::render(c->id, no, v)) continue;
		std::pair<int, int> k{ c->id, no };
		if (mvc2snd::write_wav(sd + "/" + snd_name(k) + ".wav", v)) n++;
		txt += snd_name(k) + ".wav";
		for (auto &u : uses[k]) txt += "\n    " + u;
		txt += "\n";
	}
	for (auto &[k, us] : uses) if (k.first < 0) {
		txt += snd_name(k) + ".wav (in " + common_dir + ")";
		for (auto &u : us) txt += "\n    " + u;
		txt += "\n";
	}
	write_file(dir + "/sounds.txt", txt);
	std::error_code ec;
	if (!fs::exists(fs::u8path(common_dir), ec)) {
		make_dirs(common_dir);
		for (int no : mvc2snd::list(-1)) { std::vector<int16_t> v; if (mvc2snd::render(-1, no, v)) mvc2snd::write_wav(common_dir + "/" + snd_name({ -1, no }) + ".wav", v); }
	}
	return n;
}

static void tab_sounds_cps() {
	if (!cps_sound_ready(G())) { ImGui::TextWrapped("This set's sound ROMs weren't found (it needs the .01/.02 sound program and the .11m/.12m QSound samples)."); return; }
	const char *set = G()->sound_set(); int n = cpssnd::count(set);
	ImGui::TextWrapped("Played through %s's own Z80 sound driver and a QSound emulation, from your ROM. The game asks for sounds by number (%d numbers; the low ones are music, then voices and effects). 'Frames that play it' lists this character's frames seen asking for the number in fights run in MAME (rare moves may be missing). Numbers that make no sound show as silent when played.", G()->json_name(), n);
	ImGui::TextDisabled("> plays up to 6 seconds; Long plays up to 3 minutes (music loops, so it runs the whole time).");
	// this character's frames that were seen asking for each number
	static const Character *for_c = nullptr; static std::map<int, std::vector<SoundUse>> uses;
	Character *c = C();
	if (c != for_c) {
		for_c = c; uses.clear();
		if (c) for (int gi = 0; gi < (int)c->groups.size(); gi++) for (int ai = 0; ai < (int)c->groups[gi].anims.size(); ai++) {
			auto &a = c->groups[gi].anims[ai];
			for (size_t i = 0; i < a.frames.size(); i++) if (a.frames[i].cps_se > 0)
				uses[a.frames[i].cps_se].push_back({ gi, ai, (int)i, std::to_string(a.group) + "," + std::to_string(a.index) + (a.name.empty() ? "" : " " + a.name) + " frame " + std::to_string(i + 1) });
		}
	}
	static bool mine_only = true;
	ImGui::Checkbox("Only this character's sounds", &mine_only);
	ImGui::SameLine(); ImGui::TextDisabled("(%d seen on %s's frames in play)", (int)uses.size(), c ? c->name.c_str() : "?");
	std::vector<int> list;
	if (mine_only) for (auto &u : uses) list.push_back(u.first); else for (int no = 0; no < n; no++) list.push_back(no);
	if (!ImGui::BeginTable("cps", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit)) return;
	ImGui::TableSetupScrollFreeze(0, 1);
	ImGui::TableSetupColumn("Play"); ImGui::TableSetupColumn("Long"); ImGui::TableSetupColumn("Sound number"); ImGui::TableSetupColumn("Frames that play it", ImGuiTableColumnFlags_WidthStretch);
	ImGui::TableHeadersRow();
	for (int no : list) {
		ImGui::TableNextRow(); ImGui::PushID(no);
		ImGui::TableNextColumn(); if (ImGui::SmallButton(">")) play_sound({ -100, no });
		ImGui::TableNextColumn(); if (ImGui::SmallButton("Long")) play_sound({ -101, no });
		ImGui::TableNextColumn(); ImGui::Text("%03X (%d)", no, no);
		ImGui::TableNextColumn();
		auto it = uses.find(no);
		if (it != uses.end()) {
			float right = ImGui::GetContentRegionAvail().x + ImGui::GetCursorScreenPos().x;
			for (size_t i = 0; i < it->second.size(); i++) {
				auto &u = it->second[i];
				if (i) { float w = ImGui::CalcTextSize(u.label.c_str()).x + 12; ImGui::SameLine(); if (ImGui::GetCursorScreenPos().x + w > right) ImGui::NewLine(); }
				ImGui::PushID((int)i);
				if (ImGui::SmallButton(u.label.c_str())) { select_anim(u.gi, u.ai); A.frame = u.fi; A.jump_to_anim = true; }
				ImGui::PopID();
			}
		}
		ImGui::PopID();
	}
	ImGui::EndTable();
}

static void music_section() {
	Game *g = G(); if (!g) return;
	if (!ImGui::CollapsingHeader("Music")) return;
	static std::map<std::string, std::vector<music::Track>> lists;
	auto it = lists.find(g->key());
	if (it == lists.end()) {
		if (*g->sound_set()) {
			ImGui::TextWrapped("The songs are found by playing the low sound numbers through the game's sound driver, which takes about a minute.");
			if (!ImGui::Button("Find the songs")) return;
		}
		it = lists.emplace(g->key(), music::list(*g)).first;
	}
	if (it->second.empty()) { ImGui::TextDisabled("No songs found."); return; }
	ImGui::TextDisabled(*g->sound_set() ? "Songs loop, so they play (and export) for 2 minutes with a fade." : "MvC2's songs are streams in the ROM; each plays once through.");
	for (auto &t : it->second) { ImGui::PushID(t.id); if (ImGui::SmallButton(">")) play_sound({ -200, t.id }); ImGui::SameLine(); ImGui::TextUnformatted(t.name.c_str()); ImGui::PopID(); }
	if (ImGui::SmallButton("Stop")) { if (g_audio) SDL_ClearAudioStream(g_audio); }
}

static void tab_sounds() {
	Character *c = C(); if (!c) return;
	music_section();
	if (is_cps()) { tab_sounds_cps(); return; }
	if (!sound_game()) { ImGui::TextWrapped("Sounds are MvC2's for now; the CPS2 games come next."); return; }
	if (!sound_ready()) { ImGui::TextWrapped("MvC2's sound driver wasn't found in the ROM (the set needs mpr-23083.ic31 and mpr-23084.ic32s)."); return; }
	static int cached_for = -1; static std::vector<int> mine, common; static std::map<std::pair<int, int>, std::vector<SoundUse>> uses;
	if (cached_for != c->id + 1000 * A.gi) { cached_for = c->id + 1000 * A.gi; mine = mvc2snd::list(c->id); common = mvc2snd::list(-1); uses = sound_use_links(*c); }
	ImGui::TextWrapped("Played through MvC2's own sound driver from your ROM. Voices are %s's pack; common sounds are shared by everyone. Frames: the animation frames that ask for the sound (more are played from move code, which isn't listed).", c->name.c_str());
	auto rows = [&](const char *id, const std::vector<int> &nos, int lt) {
		if (!ImGui::BeginTable(id, 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) return;
		ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 40); ImGui::TableSetupColumn("Sound", 0, 0.6f); ImGui::TableSetupColumn("Frames that play it", 0, 2.0f);
		ImGui::TableHeadersRow();
		for (int no : nos) {
			std::pair<int, int> k{ lt, no };
			ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::PushID(no + (lt < 0 ? 100000 : 0));
			if (ImGui::SmallButton(">")) play_sound(k);
			ImGui::PopID();
			ImGui::TableNextColumn(); ImGui::Text("%s %d", lt < 0 ? "common" : "voice", no);
			ImGui::TableNextColumn();
			auto it = uses.find(k);
			if (it != uses.end()) {
				ImGui::PushID(no + (lt < 0 ? 100000 : 0));
				float right = ImGui::GetContentRegionAvail().x + ImGui::GetCursorScreenPos().x;
				for (size_t i = 0; i < it->second.size(); i++) {
					auto &u = it->second[i];
					if (i) { float w = ImGui::CalcTextSize(u.label.c_str()).x + 12; ImGui::SameLine(); if (ImGui::GetCursorScreenPos().x + w > right) ImGui::NewLine(); }
					ImGui::PushID((int)i);
					if (ImGui::SmallButton(u.label.c_str())) { select_anim(u.gi, u.ai); A.frame = u.fi; A.jump_to_anim = true; }
					if (ImGui::IsItemHovered()) ImGui::SetTooltip("Show this frame");
					ImGui::PopID();
				}
				ImGui::PopID();
			}
		}
		ImGui::EndTable();
	};
	ImGui::SeparatorText((c->name + "'s sounds").c_str());
	rows("mine", mine, c->id);
	if (ImGui::CollapsingHeader("Common sounds")) rows("common", common, -1);
}

static void tab_frame() {
	Anim *a = AN(); if (!a) return;
	const Frame &f = a->frames[A.frame];
	auto &grp = C()->groups[A.grp];
	ImGui::Text("Group %d \"%s\", animation %d %s", a->group, grp.name.c_str(), a->index, a->name.c_str());
	auto it = A.move_names.find({ a->group, a->index });
	if (it != A.move_names.end()) ImGui::TextColored(ImVec4(1, .85f, .45f, 1), "Move: %s", it->second.c_str());
	ImGui::Text("%d frames, %d game frames, loops to frame %s", (int)a->frames.size(), total_ticks(*a), a->loop >= 0 ? std::to_string(a->loop + 1).c_str() : "-");
	// startup / active from the boxes
	int t = 0, first = -1, last = -1, wins = 0; bool prev = false;
	for (auto &x : a->frames) { bool atk = false; for (auto &b : x.boxes) atk |= b.kind == BOX_ATTACK; int d = eff_dur(x);
		if (atk && first < 0) first = t; if (atk) last = t + d; if (atk && !prev) wins++; prev = atk; t += d; }
	if (first >= 0) ImGui::Text("From the boxes: startup %d, active %d, recovery %d, hit windows %d", first + 1, last - first, t - last, wins);
	if (int n = turbo_n()) {
		// frames on screen when 1 game frame in n+1 is dropped; the exact number depends on where the cycle starts
		auto rg = [n](int v) { int lo = v - (v + n) / (n + 1), hi = v - v / (n + 1); return lo == hi ? std::to_string(lo) : std::to_string(lo) + "-" + std::to_string(hi); };
		std::string sp = turbos()[A.turbo].label; sp = sp.substr(0, sp.find(" ("));
		if (first >= 0) ImGui::TextColored(ImVec4(.6f, .9f, 1, 1), "On screen at %s: startup %s, active %s, recovery %s, total %s", sp.c_str(), rg(first + 1).c_str(), rg(last - first).c_str(), rg(t - last).c_str(), rg(t).c_str());
		else ImGui::TextColored(ImVec4(.6f, .9f, 1, 1), "On screen at %s: %s frames in total", sp.c_str(), rg(t).c_str());
	}
	if (!is_mvc2()) {
		std::string nm; auto rows = mvc2code::old_rows_for_anim(G()->key(), C()->id, a->group, a->index, &nm);
		if (nm.empty() && !rows.empty()) {
			std::string rs; for (int r : rows) { char b[8]; snprintf(b, sizeof b, "%02X", r); rs += (rs.empty() ? "" : ", ") + std::string(b); }
			ImGui::PushTextWrapPos(0); ImGui::TextColored(ImVec4(.75f, .85f, 1, 1), "Attack rows seen in play: %s", rs.c_str()); ImGui::PopTextWrapPos();
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Rows the game set while this animation played, logged from fights run in MAME.");
		}
		if (!nm.empty()) {
			std::string rs; for (int r : rows) { char b[8]; snprintf(b, sizeof b, "%02X", r); rs += (rs.empty() ? "" : ", ") + std::string(b); }
			ImGui::PushTextWrapPos(0); ImGui::TextColored(ImVec4(.75f, .85f, 1, 1), "Same timing as MvC2's copy: %s%s%s", nm.c_str(), rs.empty() ? "" : ", attack rows ", rs.c_str()); ImGui::PopTextWrapPos();
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("This animation has the same frame count and timing as the MvC2 one, so it's the same move. MvC1 numbers its rows like MvC2, so there the rows carry over too.");
		}
	}
	if (is_mvc2() && !a->effect) {
		auto rows = mvc2code::rows_for_anim(C()->id, a->group, a->index);
		std::string fn = mvc2code::funcs_for_anim(C()->id, a->group, a->index);
		if (!fn.empty() || !rows.empty()) {
			std::string rs;
			for (int r : rows) { char b[8]; snprintf(b, sizeof b, "%02X", r); const char *n = mvc2code::row_name(C()->id, r); rs += (rs.empty() ? "" : "; ") + std::string(b) + (n ? std::string(" ") + n : ""); }
			ImGui::PushTextWrapPos(0); ImGui::TextColored(ImVec4(.75f, .85f, 1, 1), "Code: %s%s%s", fn.c_str(), rs.empty() ? "" : ", attack rows ", rs.c_str()); ImGui::PopTextWrapPos();
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Read from the MvC2 decompilation: the routine that starts this animation and the attack rows it sets with it.");
			for (int r : rows) { std::string ch = mvc2code::chain_text(C()->id, r); if (!ch.empty()) { ImGui::TextWrapped("Chains (once it hits or is blocked): %s", ch.c_str()); break; } }
		}
		bool special = a->group >= 20 && a->group <= 22;
		std::string cw = mvc2code::cancel_frames(*a, special);
		if (!cw.empty()) ImGui::TextWrapped(special ? "Super cancel window: frames %s" : "Cancel window (chain, special, super): frames %s", cw.c_str());
		else if (a->group >= 7) ImGui::TextDisabled("No cancel window in this animation.");
	}
	if (auto *l = anim_link(false)) {
		std::string t;
		if (l->contains("rows")) for (auto &r : (*l)["rows"]) { char b[8]; snprintf(b, sizeof b, "%02X", r.get<int>()); t += (t.empty() ? "attack rows " : ", ") + std::string(b); }
		if (l->contains("sounds")) for (auto &sd : (*l)["sounds"]) t += (t.empty() ? "" : "; ") + std::string("sound ") + std::to_string(sd.value("no", 0)) + " on frame " + std::to_string(sd.value("frame", 1));
		if (!t.empty()) { ImGui::PushTextWrapPos(0); ImGui::TextColored(ImVec4(.6f, 1, .7f, 1), "Your links: %s", t.c_str()); ImGui::PopTextWrapPos(); }
	}
	related_movement();
	ImGui::Separator();
	ImGui::Text("Frame %d: duration %d, %s", A.frame + 1, f.dur, f.has_spr ? G()->sprite_label(f.spr).c_str() : "no sprite");
	if (!se_label(f.se).empty()) {
		ImGui::SameLine(); ImGui::TextColored(ImVec4(1, .8f, .3f, 1), "plays %s%s", f.se >= 0x80 ? "common " : "", se_label(f.se).c_str());
		std::pair<int, int> k;
		if (sound_game() && se_target(f.se, C()->id, k)) { ImGui::SameLine(); if (ImGui::SmallButton("Play")) play_sound(k); }
	}
	if (f.cps_se > 0) {
		ImGui::SameLine(); ImGui::TextColored(ImVec4(1, .8f, .3f, 1), "plays sound %03X", f.cps_se);
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Seen asked for on this frame in fights run in MAME.");
		if (cps_sound_ready(G())) { ImGui::SameLine(); if (ImGui::SmallButton("Play")) play_sound({ -100, f.cps_se }); }
	}
	if (f.atk_flag >= 0 && f.atk_flag & 0xe0) {
		ImGui::TextDisabled("Attack flag %02X: %s%s", f.atk_flag, (f.atk_flag & 0x80) ? "attack phase" : (f.atk_flag & 0x40) ? "recovery phase" : "", (f.atk_flag & 0x20) ? ", no cancels" : ", cancels allowed");
	}
	if (f.boxrow >= 0) { ImGui::Text("Box row %d", f.boxrow); ImGui::SameLine(); }
	if (ImGui::SmallButton("Copy frame collision")) {
		std::string txt = frame_clsn_text(*C(), f, A.eo);
		SDL_SetClipboardText(txt.c_str()); A.status = "Copied frame " + std::to_string(A.frame + 1) + "'s Clsn boxes (" + (A.eo.face_right ? "facing right" : "facing left") + (A.eo.scale_320 ? ", 320x240" : "") + ")";
	}
	if (ImGui::IsItemHovered()) ImGui::SetTooltip("Copies this frame's Clsn1/Clsn2 lines and its .air frame line, in the .air tab's settings.");
	if (ImGui::BeginTable("boxes", 6, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
		ImGui::TableSetupColumn("Box"); ImGui::TableSetupColumn("No."); ImGui::TableSetupColumn("x"); ImGui::TableSetupColumn("y");
		ImGui::TableSetupColumn("w/2"); ImGui::TableSetupColumn("h/2");
		ImGui::TableHeadersRow();
		auto row = [](const Box &b) {
			ImGui::TableNextRow();
			ImGui::TableNextColumn(); ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(box_col(b.kind, 255)), "%s", box_kind_names[b.kind]);
			ImGui::TableNextColumn(); ImGui::Text("%d", b.id);
			ImGui::TableNextColumn(); ImGui::Text("%d", b.x); ImGui::TableNextColumn(); ImGui::Text("%d", b.y);
			ImGui::TableNextColumn(); ImGui::Text("%d", b.w); ImGui::TableNextColumn(); ImGui::Text("%d", b.h);
		};
		for (auto &b : f.boxes) row(b);
		Box pb; if (G()->has_push_box() && !a->effect && mvc2_push_box(G(), C()->id, A.stance >= 0 ? A.stance : a->stance, pb)) row(pb);
		ImGui::EndTable();
	}
	ImGui::TextDisabled("Game units, as stored (facing left): x negative = forward, y negative = up. .air export converts.");
	ImGui::Separator();
	ImGui::TextWrapped("Frame bytes (at 0x%x): %s", f.addr, f.raw.c_str());
	ImGui::Separator();
	if (ImGui::CollapsingHeader("All frames")) {
		if (ImGui::BeginTable("frames", 6, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
			ImGui::TableSetupColumn("#"); ImGui::TableSetupColumn("time"); ImGui::TableSetupColumn("dur"); ImGui::TableSetupColumn("sprite"); ImGui::TableSetupColumn("boxes"); ImGui::TableSetupColumn("sound");
			ImGui::TableHeadersRow();
			int tt = 0;
			for (int i = 0; i < (int)a->frames.size(); i++) {
				auto &x = a->frames[i];
				ImGui::TableNextRow(); ImGui::TableNextColumn();
				char b[16]; snprintf(b, sizeof b, "%d", i + 1);
				if (ImGui::Selectable(b, i == A.frame, ImGuiSelectableFlags_SpanAllColumns)) { A.frame = i; A.tick = 0; A.playing = false; }
				ImGui::TableNextColumn(); ImGui::Text("%d", tt + 1);
				ImGui::TableNextColumn(); ImGui::Text("%d", x.dur);
				ImGui::TableNextColumn(); { auto it2 = C()->sprite_no.find(x.spr); ImGui::Text("%d", it2 != C()->sprite_no.end() ? it2->second : -1); }
				ImGui::TableNextColumn();
				int cnt[BOX_KINDS] = {}; for (auto &bx : x.boxes) cnt[bx.kind]++;
				ImGui::Text("%s%s%s", cnt[BOX_ATTACK] ? "attack " : "", cnt[BOX_THROW] ? "throw " : "", cnt[BOX_HURT] ? "hurt" : "");
				ImGui::TableNextColumn(); ImGui::TextUnformatted(se_label(x.se).c_str());
				tt += eff_dur(x);
			}
			ImGui::EndTable();
		}
	}
}

static std::string jstr(const nlohmann::ordered_json &v) {
	if (v.is_string()) return v.get<std::string>();
	if (v.is_null()) return "-";
	return v.dump();
}

// Move data: extra game columns picked with + and - (the game being viewed is always the first column)
static std::vector<std::string> g_extra_cols;
static void game_column_picker() {
	std::string cur = G()->json_name();
	static bool env_done = false;
	if (!env_done) { env_done = true; if (const char *e = getenv("FV_COLS")) { std::string t = e; size_t p0 = 0;
		while (p0 <= t.size()) { size_t q = t.find(',', p0); if (q == std::string::npos) q = t.size(); if (q > p0) g_extra_cols.push_back(t.substr(p0, q - p0)); p0 = q + 1; } } }
	ImGui::Text("Columns: %s", cur.c_str());
	int del = -1;
	for (int i = 0; i < (int)g_extra_cols.size(); i++) {
		ImGui::PushID(5000 + i); ImGui::SameLine();
		ImGui::SetNextItemWidth(90);
		if (ImGui::BeginCombo("##gc", g_extra_cols[i].c_str())) {
			for (auto &gp : A.games) { std::string n = gp->json_name(); if (n == cur) continue;
				if (ImGui::Selectable(n.c_str(), n == g_extra_cols[i])) g_extra_cols[i] = n; }
			ImGui::EndCombo();
		}
		ImGui::SameLine(); if (ImGui::SmallButton("-")) del = i;
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Remove this column");
		ImGui::PopID();
	}
	if (del >= 0) g_extra_cols.erase(g_extra_cols.begin() + del);
	ImGui::SameLine();
	if (ImGui::SmallButton("+")) {
		std::string pick;
		for (auto &gp : A.games) { std::string n = gp->json_name();
			if (n != cur && std::find(g_extra_cols.begin(), g_extra_cols.end(), n) == g_extra_cols.end()) { pick = n; break; } }
		if (!pick.empty()) g_extra_cols.push_back(pick);
	}
	if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add a column for another game (pick it in the drop-down)");
}

static void show_move(const nlohmann::ordered_json &m) {
	Game *g = G();
	ImGui::TextColored(ImVec4(1, .85f, .45f, 1), "%s", m.value("name", std::string("?")).c_str());
	if (m.contains("section")) { ImGui::SameLine(); ImGui::TextDisabled("(%s)", jstr(m["section"]).c_str()); }
	auto links = move_anims(m, g->key(), g->json_name());
	for (auto &p : links) {
		ImGui::SameLine();
		char b[64]; snprintf(b, sizeof b, "Go to %d,%d", p.first, p.second);
		if (ImGui::SmallButton(b)) {
			Character *c = C();
			for (int gi = 0; gi < (int)c->groups.size(); gi++) for (int ai = 0; ai < (int)c->groups[gi].anims.size(); ai++)
				if (c->groups[gi].anims[ai].group == p.first && c->groups[gi].anims[ai].index == p.second) { select_anim(gi, ai); A.jump_to_anim = true; }
		}
	}
	if (m.contains("note") && !m["note"].is_null()) ImGui::TextWrapped("Note: %s", jstr(m["note"]).c_str());
	for (auto &kv : m.items()) {
		const std::string &k = kv.key();
		if (k == "name" || k == "section" || k == "note" || k == "frame_data" || k == "hits" || k.find("_anim") != std::string::npos) continue;
		ImGui::Text("%s: %s", k.c_str(), jstr(kv.value()).c_str());
	}
	std::string cur = g->json_name();
	auto game_cols = [&](const nlohmann::ordered_json &) {
		std::vector<std::string> gs{cur};
		for (auto &x : g_extra_cols) if (x != cur && std::find(gs.begin(), gs.end(), x) == gs.end()) gs.push_back(x);
		return gs;
	};
	if (m.contains("frame_data") && m["frame_data"].is_object() && !m["frame_data"].empty()) {
		auto &fd = m["frame_data"];
		auto gs = game_cols(fd);
		std::vector<std::string> keys;
		for (auto &g2 : gs) if (fd[g2].is_object()) for (auto &kv : fd[g2].items()) if (std::find(keys.begin(), keys.end(), kv.key()) == keys.end()) keys.push_back(kv.key());
		ImGui::Text("Frame data");
		if (ImGui::BeginTable("fd", (int)gs.size() + 1, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_ScrollX,
				ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * (keys.size() + 2.5f)))) {
			ImGui::TableSetupScrollFreeze(1, 0);
			ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 110);
			for (auto &g2 : gs) ImGui::TableSetupColumn(g2.c_str(), ImGuiTableColumnFlags_WidthFixed, 70);
			ImGui::TableHeadersRow();
			for (auto &k : keys) {
				ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::TextUnformatted(k.c_str());
				for (auto &g2 : gs) { ImGui::TableNextColumn(); if (fd[g2].is_object() && fd[g2].contains(k)) ImGui::TextUnformatted(jstr(fd[g2][k]).c_str()); }
			}
			ImGui::EndTable();
		}
	}
	if (m.contains("hits") && m["hits"].is_array()) {
		int hi = 0;
		for (auto &h : m["hits"]) {
			ImGui::PushID(hi++);
			std::string hn = h.value("name", std::string("hit"));
			if (h.contains("row")) hn += "  (row " + jstr(h["row"]) + ")";
			ImGui::Text("Hit %d: %s", hi, hn.c_str());
			if (h.contains("games") && h["games"].is_object()) {
				auto &gm = h["games"];
				auto gs = game_cols(gm);
				std::vector<std::string> keys;
				for (auto &g2 : gs) if (gm[g2].is_object()) for (auto &kv : gm[g2].items()) if (std::find(keys.begin(), keys.end(), kv.key()) == keys.end()) keys.push_back(kv.key());
				if (ImGui::BeginTable("hit", (int)gs.size() + 1, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_ScrollX,
						ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * (keys.size() + 2.5f)))) {
					ImGui::TableSetupScrollFreeze(1, 0);
					ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 300);
					for (auto &g2 : gs) ImGui::TableSetupColumn(g2.c_str(), ImGuiTableColumnFlags_WidthFixed, 95);
					ImGui::TableHeadersRow();
					for (auto &k : keys) {
						ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::TextUnformatted(k.c_str());
						for (auto &g2 : gs) { ImGui::TableNextColumn(); if (gm[g2].is_object() && gm[g2].contains(k)) ImGui::TextUnformatted(jstr(gm[g2][k]).c_str()); }
					}
					ImGui::EndTable();
				}
			}
			ImGui::PopID();
		}
	}
}

// ------------------------------------------------------------------ editing the data file by hand
// Everything here is saved into the character's JSON. "Create data files" keeps it: names, sections and which rows
// sit in which move are matched back by (row, game), and anim_names are carried over.
static std::string edit_msg;
static void save_table() {
	if (!A.mf) return;
	std::error_code ec; fs::path src = fs::u8path(A.mf->path), bd = src.parent_path() / "backup";
	fs::create_directories(bd, ec);
	if (!fs::exists(bd / src.filename(), ec)) fs::copy_file(src, bd / src.filename(), ec);
	write_file(A.mf->path, A.mf->j.dump(1, '\t'));
	std::string keep = A.mf->path; int sel = A.sel_move;
	rebuild_move_names(); A.sel_move = sel;   // no rescan: the file in memory is already the edited one
	edit_msg = "Saved " + keep;
}
// links the person made from an animation to attack rows and sounds: j["anim_links"][game]["group,anim"] = { rows: [..], sounds: [{no, frame, bank}] }
static nlohmann::ordered_json *anim_link(bool create) {
	Game *g = G(); Anim *a = AN(); if (!g || !a || !A.mf) return nullptr;
	auto &j = A.mf->j; char k[24]; snprintf(k, sizeof k, "%d,%d", a->group, a->index);
	if (!create && !(j.contains("anim_links") && j["anim_links"].contains(g->key()) && j["anim_links"][g->key()].contains(k))) return nullptr;
	return &j["anim_links"][g->key()][k];
}
static std::pair<int, int> link_sound_key(const nlohmann::ordered_json &sd) {
	std::string b = sd.value("bank", std::string("voice")); int no = sd.value("no", 0);
	if (b == "cps") return { -100, no };
	if (b == "common") return { -1, no };
	return { C() ? C()->id : 0, no };
}
static bool g_link_sounds = true;
static void on_frame_enter() {
	if (!g_link_sounds || !A.playing) return;
	auto *l = anim_link(false); if (!l || !l->contains("sounds")) return;
	for (auto &sd : (*l)["sounds"]) if (sd.value("frame", 1) == A.frame + 1) play_sound(link_sound_key(sd));
}
static void save_table();
static void anim_link_editor() {
	Game *g = G(); Anim *a = AN(); if (!g || !a) return;
	ImGui::Text("Animation %d,%d: its attack rows and sounds (your links)", a->group, a->index);
	auto *l = anim_link(false);
	// rows
	static char rbuf[8] = "";
	ImGui::SetNextItemWidth(60); ImGui::InputText("Row (hex)##lr", rbuf, sizeof rbuf, ImGuiInputTextFlags_CharsHexadecimal); ImGui::SameLine();
	if (ImGui::Button("Link row") && rbuf[0]) {
		int r = (int)strtol(rbuf, nullptr, 16); auto &x = *anim_link(true);
		bool have = false; if (x.contains("rows")) for (auto &v : x["rows"]) have |= v == r;
		if (!have) x["rows"].push_back(r);
		save_table(); rbuf[0] = 0; l = anim_link(false);
	}
	if (l && l->contains("rows")) {
		int del = -1;
		for (int i = 0; i < (int)(*l)["rows"].size(); i++) { ImGui::PushID(2000 + i); ImGui::SameLine(); char b[16]; snprintf(b, sizeof b, "%02X x", (*l)["rows"][i].get<int>()); if (ImGui::SmallButton(b)) del = i; ImGui::PopID(); }
		if (del >= 0) { (*l)["rows"].erase((*l)["rows"].begin() + del); save_table(); return; }
	}
	// sounds
	static int sno = 1, sframe = 1, sbank = 0;
	bool cps = *g->sound_set() != 0;
	ImGui::SetNextItemWidth(90); ImGui::InputInt("Sound##ls", &sno); ImGui::SameLine();
	if (!cps) { ImGui::SetNextItemWidth(110); ImGui::Combo("##bank", &sbank, "Voice\0Common\0"); ImGui::SameLine(); }
	sframe = std::clamp(sframe, 1, (int)a->frames.size());
	ImGui::SetNextItemWidth(80); ImGui::InputInt("on frame##lf", &sframe); ImGui::SameLine();
	if (ImGui::SmallButton("Hear")) play_sound(link_sound_key({ { "no", sno }, { "bank", cps ? "cps" : sbank ? "common" : "voice" } })); ImGui::SameLine();
	if (ImGui::Button("Link sound")) {
		auto &x = *anim_link(true);
		x["sounds"].push_back({ { "no", sno }, { "frame", sframe }, { "bank", cps ? "cps" : sbank ? "common" : "voice" } });
		save_table(); l = anim_link(false);
	}
	if (l && l->contains("sounds")) {
		int del = -1;
		for (int i = 0; i < (int)(*l)["sounds"].size(); i++) {
			auto &sd = (*l)["sounds"][i]; ImGui::PushID(3000 + i);
			if (ImGui::SmallButton(">")) play_sound(link_sound_key(sd)); ImGui::SameLine();
			ImGui::Text("%s %d on frame %d", sd.value("bank", std::string("voice")) == "cps" ? "sound" : sd.value("bank", std::string("voice")).c_str(), sd.value("no", 0), sd.value("frame", 1));
			ImGui::SameLine(); if (ImGui::SmallButton("Remove")) del = i;
			ImGui::PopID();
		}
		if (del >= 0) { (*l)["sounds"].erase((*l)["sounds"].begin() + del); save_table(); return; }
	}
	ImGui::Checkbox("Play linked sounds while the animation plays", &g_link_sounds);
}

static void move_editor() {
	Game *g = G(); Character *c = C(); Anim *a = AN(); if (!g || !c || !A.mf) return;
	if (getenv("FV_EDIT")) ImGui::SetNextItemOpen(true, ImGuiCond_Once);
	if (!ImGui::CollapsingHeader("Edit moves (rename, merge, unmerge, link animations)")) return;
	auto &j = A.mf->j; auto &moves = j["moves"];
	if (!moves.is_array() || moves.empty()) return;
	auto mname = [&](int i) { return moves[i].value("name", std::string("?")); };
	if (A.sel_move < 0 || A.sel_move >= (int)moves.size()) A.sel_move = 0;
	ImGui::SetNextItemWidth(-1);
	if (ImGui::BeginCombo("##move", mname(A.sel_move).c_str(), ImGuiComboFlags_HeightLarge)) {
		for (int i = 0; i < (int)moves.size(); i++) { ImGui::PushID(i); if (ImGui::Selectable(mname(i).c_str(), i == A.sel_move)) A.sel_move = i; ImGui::PopID(); }
		ImGui::EndCombo();
	}
	auto &m = moves[A.sel_move];
	static char nbuf[256], sbuf[256], abuf[256]; static int last = -1; static std::string last_path;
	if (last != A.sel_move || last_path != A.mf->path) {
		snprintf(nbuf, sizeof nbuf, "%s", m.value("name", std::string()).c_str());
		snprintf(sbuf, sizeof sbuf, "%s", m.value("section", std::string()).c_str());
		last = A.sel_move; last_path = A.mf->path;
	}
	ImGui::SetNextItemWidth(260); ImGui::InputText("Name", nbuf, sizeof nbuf); ImGui::SameLine();
	ImGui::SetNextItemWidth(200); ImGui::InputText("Section", sbuf, sizeof sbuf); ImGui::SameLine();
	if (ImGui::Button("Rename")) {
		std::string old = m.value("name", std::string());
		m["name"] = nbuf; m["section"] = sbuf;
		for (auto &h : m["hits"]) if (h.value("name", std::string()) == old) h["name"] = nbuf;   // hits that carried the move's name follow it
		save_table();
	}
	// link the animation on screen
	std::string ak = std::string(g->key()) + "_anim";
	if (a) {
		char lab[96]; snprintf(lab, sizeof lab, "Link animation %d,%d (%s) to this move", a->group, a->index, g->json_name());
		if (ImGui::Button(lab)) { m[ak] = nlohmann::ordered_json::array({ a->group, a->index }); save_table(); }
		ImGui::SameLine();
	}
	if (m.contains(ak) && ImGui::Button("Unlink its animation in this game")) { m.erase(ak); save_table(); }
	// merge into another move
	static int target = -1;
	ImGui::SetNextItemWidth(260);
	if (ImGui::BeginCombo("##into", target >= 0 && target < (int)moves.size() ? mname(target).c_str() : "Merge into...", ImGuiComboFlags_HeightLarge)) {
		for (int i = 0; i < (int)moves.size(); i++) if (i != A.sel_move) { ImGui::PushID(i); if (ImGui::Selectable(mname(i).c_str(), i == target)) target = i; ImGui::PopID(); }
		ImGui::EndCombo();
	}
	ImGui::SameLine();
	ImGui::BeginDisabled(target < 0 || target >= (int)moves.size() || target == A.sel_move);
	if (ImGui::Button("Merge")) {
		auto &t = moves[target];
		std::string from = mname(A.sel_move);
		for (auto &h : m["hits"]) { if (!h.contains("name")) h["name"] = from; t["hits"].push_back(h); }
		for (auto &[k, v] : m.items()) if (k.size() > 5 && (k.substr(k.size() - 5) == "_anim" || k.substr(k.size() - 6) == "_anims") && !t.contains(k)) t[k] = v;
		if (m.contains("frame_data") && m["frame_data"].is_object()) for (auto &[k, v] : m["frame_data"].items()) if (!t["frame_data"].contains(k)) t["frame_data"][k] = v;
		int ti = target > A.sel_move ? target - 1 : target;
		moves.erase(moves.begin() + A.sel_move);
		A.sel_move = ti; target = -1; last = -1;
		save_table(); edit_msg = "Merged \"" + from + "\" into \"" + mname(ti) + "\". " + edit_msg;
		ImGui::EndDisabled(); return;   // m is gone
	}
	ImGui::EndDisabled();
	// unmerge: split a hit back out into its own move
	if (m["hits"].size() > 1) {
		ImGui::TextDisabled("Hits in this move (split one out to unmerge):");
		int split = -1;
		for (int i = 0; i < (int)m["hits"].size(); i++) {
			auto &h = m["hits"][i];
			std::string hn = h.value("name", mname(A.sel_move));
			char rl[32] = ""; if (h.contains("row") && h["row"].is_number()) snprintf(rl, sizeof rl, " (row %02X)", h["row"].get<int>());
			ImGui::PushID(i);
			if (ImGui::SmallButton("Split out")) split = i;
			ImGui::SameLine(); ImGui::Text("%s%s", hn.c_str(), rl);
			ImGui::PopID();
		}
		if (split >= 0) {
			nlohmann::ordered_json h = m["hits"][split];
			m["hits"].erase(m["hits"].begin() + split);
			nlohmann::ordered_json nm; nm["section"] = m.value("section", std::string("Moves")); nm["name"] = h.value("name", mname(A.sel_move) + " (split)");
			if (h.value("name", std::string()) == mname(A.sel_move)) { nm["name"] = mname(A.sel_move) + " (split)"; h["name"] = nm["name"]; }
			nm["whiff_meter"] = m.value("whiff_meter", 8); nm["frame_data"] = nlohmann::ordered_json::object(); nm["hits"] = nlohmann::ordered_json::array({ h });
			moves.insert(moves.begin() + A.sel_move + 1, nm);
			last = -1; save_table(); return;   // m moved
		}
	}
	// name the animation itself
	if (a) {
		ImGui::Separator();
		ImGui::SetNextItemWidth(260); ImGui::InputText("##an", abuf, sizeof abuf, 0); ImGui::SameLine();
		char lab[96]; snprintf(lab, sizeof lab, "Name animation %d,%d", a->group, a->index);
		if (ImGui::Button(lab)) {
			char k[24]; snprintf(k, sizeof k, "%d,%d", a->group, a->index);
			if (abuf[0]) j["anim_names"][g->key()][k] = abuf; else if (j.contains("anim_names") && j["anim_names"].contains(g->key())) j["anim_names"][g->key()].erase(k);
			save_table();
		}
		ImGui::SameLine(); ImGui::TextDisabled("(empty clears it)");
	}
	if (a) { ImGui::Separator(); anim_link_editor(); }
	if (!edit_msg.empty()) ImGui::TextColored(ImVec4(.4f, 1, .5f, 1), "%s", edit_msg.c_str());
	ImGui::TextDisabled("Your edits go into the character's data file (a copy of the first version stays in backup\\). Create data files keeps them.");
}

static void tab_moves() {
	Game *g = G(); Character *c = C(); if (!g || !c) return;
	ImGui::TextWrapped("Data folder: %s", A.data_dir.empty() ? "(none)" : A.data_dir.c_str());
	if (ImGui::Button("Choose data folder...")) pick_folder(2, A.data_dir);
	ImGui::SameLine(); if (ImGui::Button("Reload")) { A.db.scan(A.data_dir); rebuild_move_names(); }
	ImGui::SameLine(); ImGui::TextDisabled("%d tables", (int)A.db.files.size());
	if (!A.db.error.empty()) ImGui::TextColored(ImVec4(1, .5f, .4f, 1), "%s", A.db.error.c_str());
	if (!A.mf) { ImGui::TextWrapped("No move table for %s. Put <character>_data.json files (like chunli_data.json) in the data folder.", c->name.c_str()); return; }
	ImGui::TextDisabled("%s", A.mf->path.c_str());
	ImGui::Separator();
	game_column_picker();
	ImGui::Separator();
	auto &moves = A.mf->j["moves"];
	Anim *a = AN();
	// moves that use this animation first
	int shown = 0;
	if (a) {
		for (auto &m : moves) for (auto &p : move_anims(m, g->key(), g->json_name()))
			if (p.first == a->group && p.second == a->index) { ImGui::PushID(shown++); show_move(m); ImGui::PopID(); ImGui::Separator(); break; }
	}
	if (!shown) ImGui::TextDisabled("No move in the table uses this animation in %s.", g->json_name());
	related_movement();
	move_editor();
	if (ImGui::CollapsingHeader("All moves")) {
		std::string sec;
		int i = 0;
		for (auto &m : moves) {
			std::string s = m.value("section", std::string());
			if (s != sec) { ImGui::SeparatorText(s.c_str()); sec = s; }
			ImGui::PushID(1000 + i);
			bool open = A.sel_move == i;
			if (ImGui::Selectable(m.value("name", std::string("?")).c_str(), open)) A.sel_move = open ? -1 : i;
			if (A.sel_move == i) { ImGui::Indent(); show_move(m); ImGui::Unindent(); }
			ImGui::PopID(); i++;
		}
	}
}



// movement rows of the data table that belong to the animation being looked at
static void related_movement() {
	Anim *a = AN(); Character *c = C(); if (!a || !c) return;
	// what to look for in the movement rows: from the animation's group, then from the move's name
	std::vector<std::string> keys;
	auto add = [&](const std::string &k) { if (std::find(keys.begin(), keys.end(), k) == keys.end()) keys.push_back(k); };
	std::string gname = lower(c->groups[A.grp].name), aname = lower(a->name);
	if (gname == "stand" || gname == "turn") add("walk");
	if (gname == "jump" || gname == "jump_p" || gname == "jump_k" || gname == "air_guard") { add("jump"); add("air dash"); add("double"); add("wall"); }
	if (gname.find("dash") != std::string::npos || aname.find("dash") != std::string::npos) add("dash");
	if (gname == "fly" || aname.find("fly") != std::string::npos) add("fly");
	if (gname == "damage" || gname == "air_guard" || gname == "guard") { add("knock"); add("gravity"); add("push"); }
	auto it = A.move_names.find({ a->group, a->index });
	if (it != A.move_names.end()) {
		std::string mn = lower(it->second);
		if (mn.find("jump") != std::string::npos || mn.find("air ") != std::string::npos || mn.rfind("j.", 0) == 0) { add("jump"); add("air dash"); }
		if (mn.find("super jump") != std::string::npos) add("super jump");
		// the move's own name (projectile and special speeds), whole and by its first word
		static const char *generic[] = { "light", "medium", "heavy", "punch", "kick", "jumping", "standing", "crouching", "close", "far", "forward", "back", "down", "super", "throw", "launcher" };
		for (auto &part : { mn.substr(0, mn.find_first_of(" ,(")), mn.substr(0, mn.find_first_of(",(")) }) {
			bool gen = false; for (auto *g : generic) gen |= part == g;
			if (part.size() >= 4 && !gen) add(part);
		}
	}
	if (keys.empty()) return;
	std::vector<std::pair<std::string, nlohmann::ordered_json>> rows;
	auto scan = [&](const nlohmann::ordered_json &sec) {
		if (!sec.contains("rows")) return;
		for (auto &r : sec["rows"]) {
			if (!r.contains("name") || !r.contains("cells")) continue;
			std::string n = lower(r["name"].get<std::string>());
			bool dup = false; for (auto &x : rows) dup |= lower(x.first) == n;   // the mined row wins over a hand row of the same name
			if (dup) continue;
			for (auto &k : keys) if (n.find(k) != std::string::npos) { rows.push_back({ r["name"].get<std::string>(), r }); break; }
		}
	};
	scan(uni::movement(*G(), c->id));
	if (A.mf && A.mf->j.contains("sections") && A.mf->j["sections"].is_array())
		for (auto &sec : A.mf->j["sections"]) {
			std::string t = sec.value("title", std::string());
			if (t.find("Movement") == std::string::npos || t.find("mined from the game's tables") != std::string::npos) continue;
			scan(sec);
		}
	if (rows.empty()) return;
	ImGui::SeparatorText("Movement for this animation");
	if (ImGui::BeginTable("relmv", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
		ImGui::TableSetupColumn("", 0, 1.0f); ImGui::TableSetupColumn("Game (arcade px)", 0, 1.6f); ImGui::TableSetupColumn("MUGEN", 0, 1.2f);
		ImGui::TableHeadersRow();
		for (auto &[n, r] : rows) {
			ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::TextWrapped("%s", n.c_str());
			int k = 0;
			for (auto &cell : r["cells"]) { if (k++ >= 2) break; ImGui::TableNextColumn(); ImGui::TextWrapped("%s", jstr(cell).c_str()); }
		}
		ImGui::EndTable();
	}
	ImGui::TextDisabled("All movement numbers: Movement tab.");
}

static void draw_section(const nlohmann::ordered_json &sec, bool open) {
		std::string title = sec.value("title", std::string("Section"));
		if (ImGui::CollapsingHeader(title.c_str(), open ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
			std::string note = sec.value("note", std::string());
			if (!note.empty()) ImGui::TextWrapped("%s", note.c_str());
			std::vector<std::string> cols;
			if (sec.contains("columns")) for (auto &x : sec["columns"]) cols.push_back(jstr(x));
			size_t ncell = 0;
			for (auto &r : sec["rows"]) if (r.contains("cells")) ncell = std::max(ncell, r["cells"].size());
			std::string namecol;
			if (cols.size() == ncell + 1) { namecol = cols[0]; cols.erase(cols.begin()); }
			while (cols.size() < ncell) cols.push_back("");
			if (ImGui::BeginTable("sec", (int)ncell + 1, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_Resizable)) {
				ImGui::TableSetupColumn(namecol.c_str(), 0, 1.0f);
				for (auto &h : cols) ImGui::TableSetupColumn(h.c_str(), 0, 1.4f);
				ImGui::TableHeadersRow();
				for (auto &r : sec["rows"]) {
					ImGui::TableNextRow();
					if (r.contains("heading")) {
						ImGui::TableNextColumn(); ImGui::TextColored(ImVec4(1, .85f, .45f, 1), "%s", jstr(r["heading"]).c_str());
						continue;
					}
					ImGui::TableNextColumn(); ImGui::TextWrapped("%s", r.value("name", std::string()).c_str());
					for (auto &cell : r["cells"]) { ImGui::TableNextColumn(); ImGui::TextWrapped("%s", jstr(cell).c_str()); }
				}
				ImGui::EndTable();
			}
		}
}
static void tab_chardata() {
	Character *c = C(); if (!c) return;
	int si = 0;
	// mined from the game's own movement tables (MvC2), whether or not there is a data file
	{ ImGui::PushID(si++); draw_section(uni::movement(*G(), c->id), true); ImGui::PopID(); }
	if (!A.mf) { ImGui::TextWrapped("No data table for %s. Put <character>_data.json files in the data folder (Move data tab).", c->name.c_str()); return; }
	auto &j = A.mf->j;
	if (!j.contains("sections") || !j["sections"].is_array()) return;
	for (auto &sec : j["sections"]) {
		std::string title = sec.value("title", std::string("Section"));
		if (title.find("mined from the game's tables") != std::string::npos) continue;   // shown live above
		ImGui::PushID(si++);
		draw_section(sec, title.find("Movement") != std::string::npos);
		ImGui::PopID();
	}
}

// game-wide numbers for the selected game
static std::map<std::string, nlohmann::ordered_json> g_uni;
static const nlohmann::ordered_json &universal(Game *g) {
	auto it = g_uni.find(g->key()); if (it != g_uni.end()) return it->second;
	return g_uni[g->key()] = uni::game_json(*g);
}
static std::string save_universal(Game *g) {
	make_dirs(A.data_dir); make_dirs(A.html_dir);
	auto &j = universal(g);
	std::string jn = std::string(g->key()) + "_universal.json", hn = std::string(g->json_name()) + " universal data.html";
	for (auto &ch : hn) if (strchr("\\/:*?\"<>|", ch)) ch = '_';
	write_file(A.data_dir + "/" + jn, j.dump(1, '\t'));
	write_file(A.html_dir + "/" + hn, uni::game_html(j));
	return jn + " and " + hn;
}
static std::string uni_done;
static void tab_universal() {
	Game *g = G(); if (!g) return;
	ImGui::Text("%s: the same for every character", g->title());
	if (ImGui::Button("Save universal files (JSON + page)")) uni_done = "Saved " + save_universal(g) + " to the data and HTML folders.";
	if (!uni_done.empty()) { ImGui::SameLine(); ImGui::TextColored(ImVec4(.4f, 1, .5f, 1), "%s", uni_done.c_str()); }
	int si = 0;
	for (auto &sec : universal(g)["sections"]) { ImGui::PushID(si); draw_section(sec, si == 0 || sec.value("title", std::string()).find("frameskip") != std::string::npos); ImGui::PopID(); si++; }
}

static void tab_air() {
	Game *g = G(); Character *c = C(); if (!g || !c) return;
	if (ImGui::RadioButton("This animation", !A.air_whole)) { A.air_whole = false; A.air_dirty = true; }
	ImGui::SameLine(); if (ImGui::RadioButton("Whole character", A.air_whole)) { A.air_whole = true; A.air_dirty = true; }
	if (ImGui::Checkbox("Face right (MUGEN)", &A.eo.face_right)) A.air_dirty = true;
	ImGui::SameLine(); if (ImGui::Checkbox("Boxes in 320x240", &A.eo.scale_320)) A.air_dirty = true;
	ImGui::SameLine(); ImGui::SetNextItemWidth(90); if (ImGui::InputInt("Action base", &A.eo.action_base, 100, 1000)) A.air_dirty = true;
	if (A.air_dirty) {
		Anim *a = AN();
		A.air = (A.air_whole || !a) ? air_text(*g, *c, A.eo, nullptr, &A.move_names) : air_text(*g, *c, A.eo, a, &A.move_names);
		A.air_dirty = false;
	}
	if (ImGui::Button("Copy all")) SDL_SetClipboardText(A.air.c_str());
	ImGui::SameLine(); ImGui::TextDisabled("or select text and press Ctrl+C");
	ImGui::InputTextMultiline("##air", (char *)A.air.c_str(), A.air.size() + 1, ImVec2(-1, -1), ImGuiInputTextFlags_ReadOnly);
}

static void tab_palette() {
	Game *g = G(); Character *c = C(); if (!g || !c) return;
	for (int i = 0; i < c->npal; i++) {
		if (i) ImGui::SameLine();
		std::string l = i < (int)c->pal_names.size() ? c->pal_names[i] : std::to_string(i + 1);
		if (ImGui::RadioButton(l.c_str(), A.pal == i)) A.pal = i;
	}
	uint8_t p[1024]; cur_palette(p);
	ImDrawList *dl = ImGui::GetWindowDrawList();
	ImVec2 o = ImGui::GetCursorScreenPos();
	float s = 14;
	for (int i = 0; i < 256; i++) {
		ImVec2 a(o.x + (i % 16) * s, o.y + (i / 16) * s);
		if (i == 0) dl->AddLine(a, ImVec2(a.x + s - 1, a.y + s - 1), IM_COL32(200, 60, 60, 255));
		else dl->AddRectFilled(a, ImVec2(a.x + s - 1, a.y + s - 1), IM_COL32(p[4 * i], p[4 * i + 1], p[4 * i + 2], 255));
	}
	ImGui::Dummy(ImVec2(16 * s, 16 * s));
	ImGui::TextWrapped("Each row is one palette line (16 colours). Colour 0 is see-through, as in MUGEN. Rows the character file has no colours for (effects) show a grey ramp.");
	std::string dir = out_folder();
	if (ImGui::Button("Export this palette (.act)")) {
		make_dirs(dir + "/palettes");
		std::string fn = dir + "/palettes/" + safe_name(c->name) + "_" + std::to_string(A.pal + 1) + ".act";
		A.status = write_act(fn, p) ? "Saved " + fn : "Could not write " + fn;
	}
	ImGui::SameLine();
	if (ImGui::Button("Export all palettes")) { int n = export_acts(dir); A.status = "Saved " + std::to_string(n) + " .act files in " + dir + "/palettes"; }
}

// ------------------------------------------------------------------ create data files
static bool ensure_open(int gi) {
	if (A.gstate[gi] == 1) return true;
	for (auto &d : A.rom_dirs) { std::string err; if (A.games[gi]->open(d, err)) { A.gstate[gi] = 1; A.gerr[gi].clear(); return true; } }
	return false;
}
// one character (canonical name) or everyone ("" = all); returns a status line
// one_game >= 0: only that game, written as <name>_<game>_data.json (kept apart from the all-games table)
static std::string create_data_files(const std::string &only, int one_game = -1) {
	std::map<std::string, std::vector<std::pair<Game *, Character *>>> who;
	std::vector<std::string> order;
	int ngames = 0;
	for (int gi = 0; gi < (int)A.games.size(); gi++) {
		if (one_game >= 0 && gi != one_game) continue;
		if (!ensure_open(gi)) continue;
		ngames++;
		for (auto &c : A.games[gi]->chars) {
			if (c.name.rfind("(id", 0) == 0) continue;
			std::string k = canon_name(c.name);
			if (!only.empty() && k != only) continue;
			if (!who.count(k)) order.push_back(k);
			who[k].push_back({ A.games[gi].get(), &c });
		}
	}
	// JSON goes straight into the data folder (the Move data tab reads it), pages into the HTML folder.
	// A file that's about to be replaced is copied to backup/ first, once.
	std::string jd = A.data_dir, hd = A.html_dir;
	make_dirs(jd); make_dirs(hd);
	auto backup = [](const std::string &dir, const std::string &file) {
		std::error_code ec; fs::path src = fs::u8path(dir + "/" + file);
		if (!fs::exists(src, ec)) return;
		fs::path bd = fs::u8path(dir + "/backup"); fs::create_directories(bd, ec);
		fs::path dst = bd / fs::u8path(file);
		if (!fs::exists(dst, ec)) fs::copy_file(src, dst, ec);
	};
	int n = 0; std::set<std::string> used;
	for (auto &k : order) {
		auto &w = who[k];
		std::string disp = w[0].second->name; for (auto &[g, c] : w) if (!strcmp(g->key(), "mvc2")) disp = c->name;
		std::string base = safe_name(disp);
		nlohmann::ordered_json old; bool have_old = false;
		std::string gk = one_game >= 0 ? A.games[one_game]->key() : "";
		std::string jname = one_game >= 0 ? base + "_" + gk + "_data.json" : base + "_data.json";
		// only this character's own table (exact name, not "Chun-Li (alt outfit)" taking Chun-Li's), never one another character already wrote
		const MoveDB::File *mf = nullptr;
		for (auto &f : A.db.files) {
			auto u = fs::u8path(f.path).stem().u8string(); std::string stem((const char *)u.c_str());
			if (f.j.contains("game_only")) continue;
			if ((canon_name(f.character) == k || canon_name(stem) == k + "data") && !used.count(f.path)) { mf = &f; break; }
		}
		if (one_game >= 0) {
			// names come from this game's own file if made before, else from the all-games table (left untouched)
			std::ifstream f(fs::u8path(jd + "/" + jname)); bool own = false;
			if (f) { try { f >> old; have_old = own = true; } catch (...) {} }
			if (!own && mf) { old = mf->j; have_old = true; }
		}
		else if (mf) { used.insert(mf->path); old = mf->j; have_old = true; auto u = fs::u8path(mf->path).filename().u8string(); jname.assign((const char *)u.c_str()); }
		else { std::ifstream f(fs::u8path(jd + "/" + jname)); if (f) { try { f >> old; have_old = true; } catch (...) {} } }
		nlohmann::ordered_json j = build_char_json(w, have_old ? &old : nullptr);
		std::string hname = disp + " move data by game.html";
		if (one_game >= 0) { j["game_only"] = A.games[one_game]->json_name(); hname = disp + " move data (" + std::string(A.games[one_game]->json_name()) + ").html"; }
		for (auto &ch : hname) if (strchr("\\/:*?\"<>|", ch)) ch = '_';
		backup(jd, jname); backup(hd, hname);
		write_file(jd + "/" + jname, j.dump(1, '\t'));
		write_file(hd + "/" + hname, build_char_html(j));
		n++;
	}
	A.db.scan(A.data_dir); rebuild_move_names();
	return "Made data files for " + std::to_string(n) + " character" + (n == 1 ? "" : "s") + " from " + std::to_string(ngames) + " game" + (ngames == 1 ? "" : "s") + (one_game >= 0 ? std::string(" (") + A.games[one_game]->json_name() + ")" : "") + ": JSON in " + A.data_dir + ", pages in " + A.html_dir;
}

static std::string df_done_export;
static void tab_export() {
	Game *g = G(); Character *c = C(); if (!g || !c) return;
	ImGui::TextWrapped("Output folder: %s", A.out_dir.c_str());
	if (ImGui::Button("Choose output folder...")) pick_folder(3, A.out_dir);
	ImGui::Checkbox("Face right (MUGEN): mirror sprites and boxes", &A.eo.face_right);
	ImGui::Checkbox("Boxes in 320x240 units (x*320/384, y*240/224)", &A.eo.scale_320);
	ImGui::SetNextItemWidth(120); ImGui::InputInt("Action number base", &A.eo.action_base, 100, 1000);
	std::string dir = out_folder();
	ImGui::TextWrapped("Files go to %s", dir.c_str());
	ImGui::TextWrapped("Sprites: %d (group 0). PNGs are 8-bit with the current palette; colour 0 is see-through. sprites.txt lists each image's axis.", (int)c->sprites.size());
	// what and for whom: one set of choices for every kind of export
	static int scope = 0;
	static bool w_spr = true, w_air = true, w_act = true, w_data = false;
	ImGui::SeparatorText("Export");
	ImGui::RadioButton("This character, this game", &scope, 0); ImGui::SameLine();
	ImGui::RadioButton("This character, all games", &scope, 1);
	ImGui::RadioButton("Every character, this game", &scope, 2); ImGui::SameLine();
	ImGui::RadioButton("Every character, all games", &scope, 3);
	ImGui::Checkbox("Sprites (PNG)", &w_spr); ImGui::SameLine(); ImGui::Checkbox(".air", &w_air); ImGui::SameLine();
	ImGui::Checkbox("Palettes (.act)", &w_act); ImGui::SameLine(); ImGui::Checkbox("Data files (JSON + page, and the game's universal data)", &w_data);
	static bool w_snd = false; ImGui::SameLine(); ImGui::Checkbox("Sounds (WAV)", &w_snd);
	static bool w_mus = false; ImGui::SameLine(); ImGui::Checkbox("Music (WAV)", &w_mus);
	if (w_mus) ImGui::TextDisabled("Music is per game (this game, or all games with an \"all games\" scope). The CPS2 games take a minute or two each: their songs are found and played through the sound driver.");
	if (ImGui::Button("Export", ImVec2(160, 0))) {
		std::string who = canon_name(c->name);
		bool all_games = scope == 1 || scope == 3, all_chars = scope >= 2;
		int nchar = 0, nspr = 0, nact = 0; std::string data_msg;
		int nsnd = 0;
	if (w_spr || w_air || w_act || w_snd) {
			for (int gi = 0; gi < (int)A.games.size(); gi++) {
				if (!all_games && gi != A.gi) continue;
				if (!ensure_open(gi)) continue;
				Game *eg = A.games[gi].get();
				for (auto &ec : eg->chars) {
					if (ec.name.rfind("(id", 0) == 0) continue;
					if (!all_chars && canon_name(ec.name) != who) continue;
					if (!ec.loaded) eg->load(ec);
					std::string d = out_folder_for(eg, &ec); make_dirs(d);
					if (w_spr) nspr += export_sprites_for(eg, &ec, d);
					if (w_air) export_air_for(eg, &ec, d);
					if (w_act) nact += export_acts_for(eg, &ec, d);
					if (w_snd) nsnd += export_sounds_for(eg, &ec, d, A.out_dir + "/" + eg->key() + "/_common/sounds");
					nchar++;
				}
			}
		}
		int nmus = 0;
		if (w_mus) for (int gi = 0; gi < (int)A.games.size(); gi++) {
			if (!all_games && gi != A.gi) continue; if (!ensure_open(gi)) continue;
			Game *eg = A.games[gi].get(); std::string md = A.out_dir + "/" + eg->key() + "/music"; make_dirs(md);
			for (auto &t : music::list(*eg)) { std::vector<int16_t> v; if (music::render(*eg, t.id, v) && mvc2snd::write_wav(md + "/" + t.name + ".wav", v)) nmus++; }
		}
		if (w_data) {
			data_msg = create_data_files(all_chars ? "" : who, all_games ? -1 : A.gi);
			int nu = 0;
			for (int gi = 0; gi < (int)A.games.size(); gi++) { if (!all_games && gi != A.gi) continue; if (!ensure_open(gi)) continue; save_universal(A.games[gi].get()); nu++; }
			data_msg += ", plus " + std::to_string(nu) + " universal file set" + (nu == 1 ? "" : "s");
		}
		A.status = "Exported " + std::to_string(nchar) + " character set" + (nchar == 1 ? "" : "s") + " (" + std::to_string(nspr) + " sprites, " + std::to_string(nact) + " palettes" + (w_snd ? ", " + std::to_string(nsnd) + " sounds" : "") + (w_mus ? ", " + std::to_string(nmus) + " songs" : "") + ") to " + A.out_dir + (data_msg.empty() ? "" : ". " + data_msg);
		df_done_export = A.status;
		std::string url = "file:///" + (nchar ? A.out_dir : A.html_dir); SDL_OpenURL(url.c_str());
	}
	if (!df_done_export.empty()) ImGui::TextColored(ImVec4(.4f, 1, .5f, 1), "Done. %s", df_done_export.c_str());
	ImGui::TextDisabled("Sprites, .air and palettes go to the output folder (game / character); data files to the data and HTML folders.");
	ImGui::Separator();
	if (ImGui::Button("Open output folder")) { std::string url = "file:///" + dir; SDL_OpenURL(url.c_str()); }
}

static void ui() {
	ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(vp->WorkPos); ImGui::SetNextWindowSize(vp->WorkSize);
	ImGui::Begin("main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoBringToFrontOnFocus);
	if (ImGui::BeginMenuBar()) {
		if (ImGui::BeginMenu("Folders")) {
			if (ImGui::MenuItem("Add ROM folder...")) pick_folder(1, A.rom_dirs.empty() ? "" : A.rom_dirs.back());
			if (ImGui::MenuItem("ROM folders list...")) A.show_folders = true;
			if (ImGui::MenuItem("Data folder (move tables)...")) pick_folder(2, A.data_dir);
			if (ImGui::MenuItem("Output folder...")) pick_folder(3, A.out_dir);
			if (ImGui::MenuItem("HTML folder (data pages)...")) pick_folder(4, A.html_dir);
			ImGui::EndMenu();
		}
		if (A.rom_dirs.empty()) ImGui::TextDisabled("Add the folders with your ROM zips: Folders > Add ROM folder");
		else ImGui::TextDisabled("%d ROM folder%s", (int)A.rom_dirs.size(), A.rom_dirs.size() == 1 ? "" : "s");
		ImGui::EndMenuBar();
	}
	float W = ImGui::GetContentRegionAvail().x, H = ImGui::GetContentRegionAvail().y;
	float lw = 300, rw = std::max(380.0f, W * 0.32f);
	ImGui::BeginChild("left", ImVec2(lw, H), ImGuiChildFlags_ResizeX);
	left_panel();
	ImGui::EndChild();
	ImGui::SameLine();
	float mid = ImGui::GetContentRegionAvail().x - rw - 8;
	ImGui::BeginChild("mid", ImVec2(mid, H));
	if (Character *c = C()) {
		ImGui::Text("%s  -  %s", c->name.c_str(), G()->title());
		if (AN()) { auto it = A.move_names.find({ AN()->group, AN()->index }); ImGui::SameLine(); ImGui::TextDisabled("  %d,%d %s %s", AN()->group, AN()->index, AN()->name.c_str(), it != A.move_names.end() ? ("- " + it->second).c_str() : ""); }
	} else ImGui::TextDisabled("Add the folders with your ROM zips (Folders > Add ROM folder), then pick a game on the left.");
	ImGui::BeginChild("canvaswrap", ImVec2(0, -ImGui::GetFrameHeightWithSpacing() * 5.3f));
	draw_canvas();
	ImGui::EndChild();
	controls();
	if (!A.status.empty()) ImGui::TextColored(ImVec4(.6f, 1, .6f, 1), "%s", A.status.c_str());
	ImGui::EndChild();
	ImGui::SameLine();
	ImGui::BeginChild("right", ImVec2(0, H));
	if (ImGui::BeginTabBar("tabs")) {
		if (ImGui::BeginTabItem("Frame", nullptr, tabf("Frame"))) { ImGui::BeginChild("t1"); tab_frame(); ImGui::EndChild(); ImGui::EndTabItem(); }
		if (ImGui::BeginTabItem("Move data", nullptr, tabf("Move data"))) { ImGui::BeginChild("t2", ImVec2(0, 0), 0, ImGuiWindowFlags_HorizontalScrollbar); tab_moves(); ImGui::EndChild(); ImGui::EndTabItem(); }
		if (ImGui::BeginTabItem("Movement", nullptr, tabf("Movement"))) { ImGui::BeginChild("t6"); tab_chardata(); ImGui::EndChild(); ImGui::EndTabItem(); }
		if (ImGui::BeginTabItem("Universal", nullptr, tabf("Universal"))) { ImGui::BeginChild("t8"); tab_universal(); ImGui::EndChild(); ImGui::EndTabItem(); }
		if (ImGui::BeginTabItem(".air", nullptr, tabf(".air"))) { tab_air(); ImGui::EndTabItem(); }
		if (ImGui::BeginTabItem("Palette", nullptr, tabf("Palette"))) { ImGui::BeginChild("t4"); tab_palette(); ImGui::EndChild(); ImGui::EndTabItem(); }
		if (ImGui::BeginTabItem("Sounds", nullptr, tabf("Sounds"))) { ImGui::BeginChild("t7"); tab_sounds(); ImGui::EndChild(); ImGui::EndTabItem(); }
		if (ImGui::BeginTabItem("Export", nullptr, tabf("Export"))) { ImGui::BeginChild("t5"); tab_export(); ImGui::EndChild(); ImGui::EndTabItem(); }
		ImGui::EndTabBar();
	}
	ImGui::EndChild();
	ImGui::End();

	if (A.show_folders) {
		ImGui::SetNextWindowSize(ImVec2(620, 300), ImGuiCond_FirstUseEver);
		if (ImGui::Begin("ROM folders", &A.show_folders)) {
			ImGui::TextWrapped("Every game looks through these folders in order (and their roms\\ and <set name>\\ subfolders) for its zip.");
			int del = -1;
			for (int i = 0; i < (int)A.rom_dirs.size(); i++) {
				ImGui::PushID(i);
				if (ImGui::SmallButton("Remove")) del = i;
				ImGui::SameLine(); ImGui::TextUnformatted(A.rom_dirs[i].c_str());
				ImGui::PopID();
			}
			if (del >= 0) { A.rom_dirs.erase(A.rom_dirs.begin() + del); save_settings(); }
			if (ImGui::Button("Add folder...")) pick_folder(1, A.rom_dirs.empty() ? "" : A.rom_dirs.back());
			ImGui::SameLine();
			if (ImGui::Button("Look again for missing games")) { for (auto &s2 : A.gstate) if (s2 != 1) s2 = 0; }
			ImGui::Separator();
			for (int i = 0; i < (int)A.games.size(); i++)
				ImGui::Text("%-48s %s", A.games[i]->title(), A.gstate[i] == 1 ? A.games[i]->rom_desc.c_str() : A.gstate[i] == -1 ? A.gerr[i].c_str() : "(not opened yet)");
		}
		ImGui::End();
	}

	// keys
	ImGuiIO &io = ImGui::GetIO();
	if (!io.WantTextInput && AN()) {
		int n = (int)AN()->frames.size();
		if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) A.playing = !A.playing;
		if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) { A.frame = (A.frame + 1) % n; A.tick = 0; A.playing = false; }
		if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) { A.frame = (A.frame + n - 1) % n; A.tick = 0; A.playing = false; }
		if (ImGui::IsKeyPressed(ImGuiKey_Period)) { A.playing = false; step_tick(); }
	}
}

// ------------------------------------------------------------------ main
static bool save_screenshot(const std::string &fn) {
	SDL_Surface *s = SDL_RenderReadPixels(A.ren, nullptr);
	if (!s) return false;
	SDL_Surface *c = SDL_ConvertSurface(s, SDL_PIXELFORMAT_RGBA32);
	SDL_DestroySurface(s);
	if (!c) return false;
	std::vector<uint8_t> px(c->w * c->h * 4);
	for (int y = 0; y < c->h; y++) memcpy(&px[y * c->w * 4], (uint8_t *)c->pixels + y * c->pitch, c->w * 4);
	bool ok = write_png_rgba(fn, c->w, c->h, px.data());
	SDL_DestroySurface(c);
	return ok;
}

static int game_index(const std::string &k) { for (int i = 0; i < (int)A.games.size(); i++) if (k == A.games[i]->key()) return i; return -1; }

int main(int argc, char **argv) {
	A.games.push_back(make_mvc2());
	for (int i = 0; i < cps2_count(); i++) A.games.push_back(make_cps2(i));
	A.gstate.assign(A.games.size(), 0); A.gerr.assign(A.games.size(), "");

	// command line (also used for testing): --rom DIR --data DIR --out DIR --game KEY --char N --anim G,N --frame K --pal P
	// --tab NAME --screenshot FILE --export (writes everything for the character and quits)
	std::string a_game, a_shot, a_tab; int a_char = -1, a_g = -1, a_n = -1, a_frame = 0, a_pal = 0; bool a_export = false, a_left = false; int a_turbo = 0;
	std::string a_rom, a_data, a_out;
	for (int i = 1; i < argc; i++) {
		std::string k = argv[i]; auto nx = [&]() { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
		if (k == "--rom") a_rom = nx(); else if (k == "--data") a_data = nx(); else if (k == "--out") a_out = nx();
		else if (k == "--game") a_game = nx(); else if (k == "--char") a_char = atoi(nx().c_str());
		else if (k == "--anim") { std::string v = nx(); sscanf(v.c_str(), "%d,%d", &a_g, &a_n); }
		else if (k == "--frame") a_frame = atoi(nx().c_str()); else if (k == "--pal") a_pal = atoi(nx().c_str());
		else if (k == "--tab") a_tab = nx(); else if (k == "--screenshot") a_shot = nx(); else if (k == "--export") a_export = true;
		else if (k == "--left") a_left = true;
		else if (k == "--turbo") a_turbo = atoi(nx().c_str());
		else if (k == "--selftest") {
			std::string rom = i + 1 < argc ? argv[i + 1] : ".";
			for (auto &g : A.games) {
				std::string err;
				if (!g->open(rom, err)) { printf("%s: %s\n", g->key(), err.c_str()); continue; }
				for (auto &c : g->chars) {
					g->load(c);
					int na = 0, nf = 0, nb = 0, bad = 0;
					for (auto &gr : c.groups) for (auto &a : gr.anims) { na++; nf += (int)a.frames.size(); for (auto &f : a.frames) nb += (int)f.boxes.size(); }
					for (auto s : c.sprites) { Image8 im; if (!g->render(c, s, im) || im.w > 2048 || im.h > 2048) bad++; }
					printf("%s %2d %-26s groups %2d anims %4d frames %5d boxes %6d sprites %4d bad %d pal %d %s\n", g->key(), c.id, c.name.c_str(), (int)c.groups.size(), na, nf, nb, (int)c.sprites.size(), bad, c.npal, c.error.c_str());
				}
			}
			return 0;
		}
		else if (k == "--datafiles") {
			// --data DIR first; --datafiles ROMDIR HTMLDIR [NAME]  (NAME = a character, else everyone)
			A.rom_dirs.push_back(nx()); A.html_dir = nx();
			std::string who = (i + 1 < argc && argv[i + 1][0] != '-') ? canon_name(argv[++i]) : "";
			A.data_dir = a_data; A.db.scan(a_data);
			int og = -1; if (const char *e = getenv("FV_GAME")) og = game_index(e);
			printf("%s\n", create_data_files(who, og).c_str());
			return 0;
		}
		else if (k == "--listse") {
			// --listse ROMDIR CHAR: every MvC2 frame that asks for a sound
			std::string err; auto &g = A.games[0]; if (!g->open(nx(), err)) { printf("%s\n", err.c_str()); return 1; }
			auto &c = g->chars[atoi(nx().c_str())]; g->load(c);
			for (auto &gr : c.groups) for (auto &a : gr.anims) for (size_t fi = 0; fi < a.frames.size(); fi++) if (a.frames[fi].se)
				printf("%d,%d %-28s frame %2d  %02x %s\n", a.group, a.index, a.name.c_str(), (int)fi + 1, a.frames[fi].se, se_label(a.frames[fi].se).c_str());
			return 0;
		}
		else if (k == "--universal") {
			// --universal GAMEKEY ROMDIR OUT.json: the game's universal data
			std::string key = nx(), rd = nx(), out = nx();
			for (auto &g : A.games) if (key == g->key()) { std::string err; if (!g->open(rd, err)) { printf("%s\n", err.c_str()); return 1; }
				write_file(out, uni::game_json(*g).dump(1, '\t')); write_file(out + ".html", uni::game_html(uni::game_json(*g))); return 0; }
			return 1;
		}
		else if (k == "--oldlinks") {
			// --oldlinks MVC2ROMDIR OLDROMDIR OUT.h: older games' animations that match their MvC2 copy frame for frame.
			// MvC1 numbers its rows like MvC2, so its matches at the same place also take MvC2's rows; the others get the move's name only.
			std::string r2 = nx(), r1 = nx(), out = nx(), err;
			Game *g2 = A.games[0].get();
			if (!g2->open(r2, err)) { printf("%s\n", err.c_str()); return 1; }
			std::string h = "// generated by --oldlinks: older games' animations matched to their MvC2 copies (same frame durations); MvC1 at the same place also takes MvC2's rows\n#pragma once\nnamespace oldlk {\nstruct Link { const char *game; int ch, group, anim; const char *rows; const char *name; };\nstatic const Link links[] = {\n";
			auto durs = [](const Anim &a) { std::vector<int> v; for (auto &f : a.frames) v.push_back(f.dur); return v; };
			for (auto &gp : A.games) {
				Game *g1 = gp.get(); if (g1 == g2) continue;
				if (!g1->open(r1, err)) { printf("%s: %s\n", g1->key(), err.c_str()); continue; }
				bool mvc1 = !strcmp(g1->key(), "mvc1");
				int nl = 0, tried = 0;
				for (auto &c1 : g1->chars) {
					if (c1.name.rfind("(id", 0) == 0) continue;
					Character *c2 = nullptr; for (auto &x : g2->chars) if (canon_name(x.name) == canon_name(c1.name)) c2 = &x;
					if (!c2) continue;
					g1->load(c1); g2->load(*c2);
					std::set<std::pair<int, int>> used;
					for (auto &G2 : c2->groups) for (auto &a2 : G2.anims) {
						if (a2.effect || a2.frames.size() < 3) continue;
						auto rows = mvc2code::rows_for_anim(c2->id, a2.group, a2.index);
						const char *nm = rows.empty() ? nullptr : mvc2code::row_name(c2->id, rows[0]);
						std::string n = nm ? nm : mvc2code::funcs_for_anim(c2->id, a2.group, a2.index);
						if (n.empty()) continue;
						tried++;
						auto d2 = durs(a2);
						auto same = [&](const Anim &x) { auto d1 = durs(x); if (d1.size() != d2.size()) return false; for (size_t i = 0; i < d1.size(); i++) if (d1[i] != d2[i] && !(d2[i] == 0 && d1[i] <= 1)) return false; return true; };
						const Anim *hit = nullptr; bool here = false;
						int g1n = a2.group >= 7 ? a2.group + 1 : a2.group;
						if (mvc1) for (auto &G1 : c1.groups) for (auto &x : G1.anims) if (x.group == g1n && x.index == a2.index && same(x)) { hit = &x; here = true; }
						if (!hit) {
							int cnt = 0; for (auto &G1 : c1.groups) for (auto &x : G1.anims) if (!used.count({ x.group, x.index }) && same(x)) { cnt++; hit = &x; }
							if (cnt != 1) hit = nullptr;
						}
						if (!hit) continue;
						used.insert({ hit->group, hit->index });
						std::string rs; if (here) for (int r : rows) rs += (rs.empty() ? "" : ",") + std::to_string(r);
						else if (!rows.empty() && !mvc1) {
							// other numbering: the old row whose values match MvC2's row (MvC2 copied most of them): damage and 9 fields, one clear best
							std::vector<std::vector<uint8_t>> h2, h1;
							if (g2->hit_rows(*c2, h2) && g1->hit_rows(c1, h1)) for (int r : rows) {
								if (r >= (int)h2.size()) continue;
								auto &m = h2[r]; int best = -1, bs = -1, ties = 0;
								for (int k = 18; k < (int)h1.size(); k++) {
									auto &o = h1[k]; if (o.size() < 12 || m.size() < 10 || o[0] != m[0] || !m[0]) continue;
									int sc = 0; for (int i = 1; i <= 9; i++) sc += o[i + 2] == m[i];
									if (sc > bs) { bs = sc; best = k; ties = 0; } else if (sc == bs) ties++;
								}
								if (best >= 0 && bs >= 7 && !ties) rs += (rs.empty() ? "" : ",") + std::to_string(best);
							}
						}
						for (auto &ch : n) if (ch == '"' || ch == '\\') ch = '\'';
						h += "{\"" + std::string(g1->key()) + "\"," + std::to_string(c1.id) + "," + std::to_string(hit->group) + "," + std::to_string(hit->index) + ",\"" + rs + "\",\"" + n + "\"},\n";
						nl++;
					}
				}
				printf("%s: %d of %d named MvC2 animations matched\n", g1->key(), nl, tried);
			}
			h += "{nullptr,0,0,0,nullptr,nullptr}\n};\n}\n";
			write_file(out, h);
			return 0;
		}
		else if (k == "--flags") {
			// --flags ROMDIR CHAR GROUP: each frame's duration, attack flag and attack box, MvC2
			std::string err; auto &g = A.games[0]; if (!g->open(nx(), err)) { printf("%s\n", err.c_str()); return 1; }
			auto &c = g->chars[atoi(nx().c_str())]; g->load(c); int grp = atoi(nx().c_str());
			for (auto &gr : c.groups) for (auto &a : gr.anims) if (a.group == grp) {
				printf("%d,%d %s:", a.group, a.index, a.name.c_str());
				for (auto &f : a.frames) { bool atk = false; for (auto &b : f.boxes) atk |= b.kind == BOX_ATTACK; printf(" %d/%02x%s", f.dur, f.atk_flag & 0xff, atk ? "*" : ""); }
				printf("\n");
			}
			return 0;
		}
		else if (k == "--sounds") {
			// --sounds ROMDIR CHAR OUTDIR: every MvC2 sound of the character as WAV (test of the sound engine)
			std::string err; auto &g = A.games[0]; if (!g->open(nx(), err)) { printf("%s\n", err.c_str()); return 1; }
			auto &c = g->chars[atoi(nx().c_str())]; g->load(c); std::string od = nx();
			int n = export_sounds_for(g.get(), &c, od, od + "/_common");
			printf("%d sounds, %d in common\n", n, (int)mvc2snd::list(-1).size());
			return 0;
		}
		else if (k == "--qsound") {
			// --qsound ROMDIR SET FIRST LAST OUTDIR: CPS2 sound commands FIRST..LAST as WAV (test of the QSound player)
			std::string dir = nx(), set = nx(), err; int a0 = (int)strtol(nx().c_str(), nullptr, 0), a1 = (int)strtol(nx().c_str(), nullptr, 0); std::string od = nx();
			if (!cpssnd::open(dir, set, err)) { printf("%s\n", err.c_str()); return 1; }
			std::error_code ec; fs::create_directories(fs::u8path(od), ec); int n = 0;
			for (int c = a0; c <= a1; c++) { std::vector<int16_t> o; if (cpssnd::render(set, c, o)) { char nm[64]; snprintf(nm, sizeof nm, "/%03x.wav", c); mvc2snd::write_wav(od + nm, o); n++; printf("%03x %.2fs\n", c, o.size() / 2 / 44100.0); } }
			printf("%d sounds\n", n);
			return 0;
		}
		else if (k == "--music") {
			// --music ROMDIR GAME OUTDIR: every song of the game as WAV
			std::string dir = nx(), gk = nx(), od = nx(), err; int gi = game_index(gk.c_str()); if (gi < 0) return 1;
			auto &g = A.games[gi]; if (!g->open(dir, err)) { printf("%s\n", err.c_str()); return 1; }
			std::error_code ec; fs::create_directories(fs::u8path(od), ec);
			for (auto &t : music::list(*g)) { std::vector<int16_t> v; if (music::render(*g, t.id, v)) { mvc2snd::write_wav(od + "/" + t.name + ".wav", v); printf("%s %.1fs\n", t.name.c_str(), v.size() / 2 / 44100.0); } }
			return 0;
		}
		else if (k == "--rawdump") {
			// --rawdump ROMDIR GAME CHAR: every frame's bytes of every animation, with the MvC2 copy's sound byte where timing matches
			std::string dir = nx(), gk = nx(), err; int ci = atoi(nx().c_str()); int gi = game_index(gk.c_str());
			auto &g = A.games[gi]; if (!g->open(dir, err)) return 1; auto &c = g->chars[ci]; g->load(c);
			for (auto &G : c.groups) for (auto &a : G.anims) for (size_t i = 0; i < a.frames.size(); i++) printf("%d,%d,%zu dur=%d %s\n", a.group, a.index, i, a.frames[i].dur, a.frames[i].raw.c_str());
			return 0;
		}
		else if (k == "--framemap") {
			// --framemap ROMDIR GAME: every frame's address: id group index frame addr
			std::string dir = nx(), gk = nx(), err; int gi = game_index(gk.c_str());
			auto &g = A.games[gi]; if (!g->open(dir, err)) return 1;
			for (auto &c : g->chars) { g->load(c); for (auto &G : c.groups) for (auto &a : G.anims) for (size_t i = 0; i < a.frames.size(); i++) printf("%d %d %d %zu %x\n", c.id, a.group, a.index, i, a.frames[i].addr); }
			return 0;
		}
		else if (k == "--nobox") for (auto &b : A.show_box) b = false;
	}

	if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) && !SDL_Init(SDL_INIT_VIDEO)) { SDL_Log("SDL_Init: %s", SDL_GetError()); return 1; }
	char *pref = SDL_GetPrefPath("FightingGameDataViewer", "FightingGameDataViewer");
	A.pref_dir = pref ? pref : ""; SDL_free(pref);
	const char *base = SDL_GetBasePath();
	std::string exe_dir = base ? base : "";
	load_settings();
	if (A.data_dir.empty()) A.data_dir = exe_dir + "data";
	if (A.out_dir.empty()) A.out_dir = exe_dir + "export";
	if (A.html_dir.empty()) A.html_dir = exe_dir + "Character Data HTMLS";
	if (!a_rom.empty()) A.rom_dirs.insert(A.rom_dirs.begin(), a_rom);
	if (!a_data.empty()) A.data_dir = a_data;
	if (!a_out.empty()) A.out_dir = a_out;
	A.db.scan(A.data_dir);

	float scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay()); if (scale <= 0) scale = 1;
	A.win = SDL_CreateWindow((std::string("Fighting Game Data Viewer ") + VERSION).c_str(), (int)(1500 * scale), (int)(900 * scale), SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
	if (!A.win) { SDL_Log("window: %s", SDL_GetError()); return 1; }
	A.ren = SDL_CreateRenderer(A.win, nullptr);
	if (!A.ren) { SDL_Log("renderer: %s", SDL_GetError()); return 1; }
	SDL_SetRenderVSync(A.ren, 1);
	SDL_SetWindowPosition(A.win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
	SDL_ShowWindow(A.win);

	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGuiIO &io = ImGui::GetIO();
	static std::string imgui_ini = A.pref_dir + "imgui.ini";
	io.IniFilename = imgui_ini.c_str();
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
	ImGui::StyleColorsDark();
	ImGuiStyle &style = ImGui::GetStyle();
	style.FrameRounding = 3; style.GrabRounding = 3;
	style.ScaleAllSizes(scale); style.FontScaleDpi = scale;
	for (const char *f : { "C:/Windows/Fonts/segoeui.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf" }) {
		std::error_code ec;
		if (fs::exists(f, ec)) { io.Fonts->AddFontFromFileTTF(f, 16.0f); break; }
	}
	ImGui_ImplSDL3_InitForSDLRenderer(A.win, A.ren);
	ImGui_ImplSDLRenderer3_Init(A.ren);

	if (!a_game.empty()) {
		int gi = game_index(a_game);
		if (gi >= 0) {
			select_game(gi);
			if (a_char >= 0 && G()) select_char(a_char);
			if (C()) {
				A.pal = std::clamp(a_pal, 0, C()->npal - 1);
				for (int gi2 = 0; gi2 < (int)C()->groups.size(); gi2++)
					for (int ai = 0; ai < (int)C()->groups[gi2].anims.size(); ai++)
						if (C()->groups[gi2].anims[ai].group == a_g && C()->groups[gi2].anims[ai].index == a_n) select_anim(gi2, ai);
				if (AN()) A.frame = std::clamp(a_frame, 0, (int)AN()->frames.size() - 1);
				A.face_right = !a_left; A.turbo = a_turbo;
				if (a_export) {
					std::string dir = out_folder(); make_dirs(dir);
					int n = export_sprites(dir); export_air(dir); int p = export_acts(dir);
					printf("exported %d sprites, %d palettes to %s\n", n, p, dir.c_str());
				}
			}
		}
		if (gi < 0 || !G()) printf("game %s failed: %s\n", a_game.c_str(), gi >= 0 ? A.gerr[gi].c_str() : "unknown key");
	}
	if (a_export && a_shot.empty()) return 0;

	int frames = 0;
	Uint64 last = SDL_GetTicksNS();
	bool done = false;
	while (!done) {
		SDL_Event e;
		while (SDL_PollEvent(&e)) {
			ImGui_ImplSDL3_ProcessEvent(&e);
			if (e.type == SDL_EVENT_QUIT) done = true;
			if (e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && e.window.windowID == SDL_GetWindowID(A.win)) done = true;
		}
		if (SDL_GetWindowFlags(A.win) & SDL_WINDOW_MINIMIZED) { SDL_Delay(10); continue; }
		apply_pick();
		Uint64 now = SDL_GetTicksNS(); double dt = (now - last) / 1e9; last = now;
		if (A.playing) { A.acc += dt * 60.0 * A.speed; int guard = 0; while (A.acc >= 1 && guard++ < 10) { A.acc -= 1; real_frame(); } if (A.acc > 1) A.acc = 0; }
		ImGui_ImplSDLRenderer3_NewFrame();
		ImGui_ImplSDL3_NewFrame();
		ImGui::NewFrame();
		g_force_tab = a_tab; g_frames = frames;
		ui();
		ImGui::Render();
		SDL_SetRenderScale(A.ren, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
		SDL_SetRenderDrawColor(A.ren, 30, 32, 40, 255);
		SDL_RenderClear(A.ren);
		ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), A.ren);
		frames++;
		if (!a_shot.empty() && frames == 6) { save_screenshot(a_shot); done = true; }
		SDL_RenderPresent(A.ren);
	}
	save_settings();
	clear_tex();
	ImGui_ImplSDLRenderer3_Shutdown();
	ImGui_ImplSDL3_Shutdown();
	ImGui::DestroyContext();
	SDL_DestroyRenderer(A.ren);
	SDL_DestroyWindow(A.win);
	SDL_Quit();
	return 0;
}
