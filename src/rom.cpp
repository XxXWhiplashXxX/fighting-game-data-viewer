#include "core.h"
#include "../third/miniz.h"
#include "../third/miniz_zip.h"
#include <filesystem>
#include <fstream>
#include <cstring>
namespace fs = std::filesystem;

const char *const box_kind_names[BOX_KINDS] = { "Hurt", "Attack", "Throw", "Throwable", "Push" };

std::string lower(std::string s) { for (auto &c : s) c = (char)tolower((unsigned char)c); return s; }

std::string hex_bytes(const uint8_t *p, int n) {
	static const char *h = "0123456789abcdef";
	std::string s;
	for (int i = 0; i < n; i++) { if (i) s += ' '; s += h[p[i] >> 4]; s += h[p[i] & 15]; }
	return s;
}

static fs::path u8path(const std::string &s) { return fs::path((const char8_t *)s.c_str()); }

RomSet::~RomSet() {
	if (zip) { mz_zip_reader_end((mz_zip_archive *)zip); delete (mz_zip_archive *)zip; }
	delete (std::vector<char> *)membuf;
}

bool RomSet::open(const std::string &folder, const std::string &set) {
	std::error_code ec;
	fs::path z = u8path(folder) / (set + ".zip");
	// also look one level down (roms/<set>.zip, <set>/<set>.zip)
	std::vector<fs::path> cands = { z, u8path(folder) / "roms" / (set + ".zip"), u8path(folder) / set / (set + ".zip"),
		u8path(folder) / "roms" / set / (set + ".zip") };
	for (auto &p : cands) {
		if (fs::is_regular_file(p, ec)) {
			auto *a = new mz_zip_archive();
			std::string ps = (const char *)p.u8string().c_str();
// read the zip into memory (miniz's fopen can't take non-ASCII paths on Windows)
			std::ifstream f(p, std::ios::binary);
			auto *buf = new std::vector<char>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
			if (!mz_zip_reader_init_mem(a, buf->data(), buf->size(), 0)) { delete a; delete buf; continue; }
			membuf = buf;
			zip = a; zip_path = ps;
			for (mz_uint i = 0; i < mz_zip_reader_get_num_files(a); i++) {
				char nm[512]; mz_zip_reader_get_filename(a, i, nm, sizeof nm);
				std::string s = nm; auto k = s.find_last_of('/'); if (k != std::string::npos) s = s.substr(k + 1);
				names.push_back(lower(s));
			}
			return true;
		}
	}
	for (fs::path d : { u8path(folder) / set, u8path(folder) / "roms" / set }) {
		if (fs::is_directory(d, ec)) {
			dir_path = (const char *)d.u8string().c_str();
			for (auto &e : fs::directory_iterator(d, ec)) if (e.is_regular_file()) names.push_back(lower((const char *)e.path().filename().u8string().c_str()));
			return true;
		}
	}
	return false;
}

bool RomSet::read(const std::string &name, std::vector<uint8_t> &out) {
	std::string n = lower(name);
	if (zip) {
		auto *a = (mz_zip_archive *)zip;
		for (mz_uint i = 0; i < mz_zip_reader_get_num_files(a); i++) {
			char nm[512]; mz_zip_reader_get_filename(a, i, nm, sizeof nm);
			std::string s = nm; auto k = s.find_last_of('/'); if (k != std::string::npos) s = s.substr(k + 1);
			if (lower(s) != n) continue;
			mz_zip_archive_file_stat st; mz_zip_reader_file_stat(a, i, &st);
			out.resize((size_t)st.m_uncomp_size);
			return mz_zip_reader_extract_to_mem(a, i, out.data(), out.size(), 0);
		}
		return false;
	}
	if (!dir_path.empty()) {
		std::error_code ec;
		for (auto &e : fs::directory_iterator(u8path(dir_path), ec)) {
			if (lower((const char *)e.path().filename().u8string().c_str()) != n) continue;
			std::ifstream f(e.path(), std::ios::binary);
			out.assign((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
			return true;
		}
	}
	return false;
}

std::string RomSet::find(bool (*pred)(const std::string &, int), int arg) {
	for (auto &n : names) if (pred(n, arg)) return n;
	return "";
}
