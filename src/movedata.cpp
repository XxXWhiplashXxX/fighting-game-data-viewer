#include "movedata.h"
#include <filesystem>
#include <fstream>
namespace fs = std::filesystem;

std::string norm_name(const std::string &s) {
	std::string o;
	for (char c : s) if (isalnum((unsigned char)c)) o += (char)tolower((unsigned char)c);
	return o;
}

void MoveDB::scan(const std::string &f) {
	files.clear(); error.clear(); folder = f;
	std::error_code ec;
	fs::path root((const char8_t *)f.c_str());
	if (f.empty() || !fs::is_directory(root, ec)) { error = "folder not found"; return; }
	for (auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
		if (ec) break;
		if (it.depth() > 3) { it.disable_recursion_pending(); continue; }
		if (it->is_directory(ec) && it->path().filename() == "backup") { it.disable_recursion_pending(); continue; }
		if (!it->is_regular_file(ec) || it->path().extension() != ".json") continue;
		try {
			std::ifstream in(it->path());
			auto j = nlohmann::ordered_json::parse(in, nullptr, true, true);
			if (!j.is_object() || !j.contains("moves") || !j["moves"].is_array()) continue;
			File fl; fl.path = (const char *)it->path().u8string().c_str(); fl.j = std::move(j);
			fl.character = fl.j.value("character", std::string());
			if (fl.character.empty()) { fl.character = (const char *)it->path().stem().u8string().c_str(); auto k = fl.character.find("_data"); if (k != std::string::npos) fl.character.resize(k); }
			files.push_back(std::move(fl));
		} catch (std::exception &e) {
			error += std::string((const char *)it->path().filename().u8string().c_str()) + ": " + e.what() + "\n";
		}
	}
}

const MoveDB::File *MoveDB::find(const std::string &name) const {
	std::string n = norm_name(name);
	// "Chun-Li (alt outfit)" -> "chunli"
	std::string base = name; auto k = base.find(" ("); if (k != std::string::npos) base.resize(k);
	std::string nb = norm_name(base);
	for (auto &f : files) if (norm_name(f.character) == n && !f.j.contains("game_only")) return &f;
	for (auto &f : files) if (norm_name(f.character) == nb && !f.j.contains("game_only")) return &f;
	for (auto &f : files) if (norm_name(f.character) == n) return &f;
	for (auto &f : files) if (norm_name(f.character) == nb) return &f;
	for (auto &f : files) { std::string s = norm_name(fs::path((const char8_t *)f.path.c_str()).stem().string()); if (s == n + "data" || s == nb + "data") return &f; }
	return nullptr;
}

static void add_pairs(const nlohmann::ordered_json &v, std::vector<std::pair<int, int>> &out) {
	if (!v.is_array() || v.empty()) return;
	if (v[0].is_number() && v.size() >= 2 && v[1].is_number()) { out.push_back({ v[0].get<int>(), v[1].get<int>() }); return; }
	for (auto &e : v) add_pairs(e, out);
}

std::vector<std::pair<int, int>> move_anims(const nlohmann::ordered_json &m, const std::string &key, const std::string &jg) {
	std::vector<std::pair<int, int>> out;
	// XvSF and MSHvSF number their animations like MvC1: use mvc1_anim when the table has nothing of their own
	if ((key == "xvsf" || key == "mshvsf") && !m.contains(key + "_anim") && !m.contains(key + "_anims")) {
		auto r = move_anims(m, "mvc1", "MvC1"); out.insert(out.end(), r.begin(), r.end());
	}
	for (auto k : { key + "_anim", key + "_anims", norm_name(jg) + "_anim" })
		if (m.contains(k)) add_pairs(m[k], out);
	if (m.contains("anims") && m["anims"].is_object()) {
		for (auto &[k, v] : m["anims"].items()) if (norm_name(k) == norm_name(jg) || k == key) add_pairs(v, out);
	}
	std::vector<std::pair<int, int>> u;
	for (auto &p : out) { bool dup = false; for (auto &q : u) dup |= q == p; if (!dup) u.push_back(p); }
	return u;
}
