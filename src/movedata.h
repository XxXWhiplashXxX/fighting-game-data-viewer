#pragma once
#include "../third/json.hpp"
#include <string>
#include <vector>
#include <map>
struct MoveDB {
	using json = nlohmann::ordered_json;
	struct File { std::string path, character; json j; };
	std::vector<File> files;
	std::string folder, error;
	void scan(const std::string &folder);
	const File *find(const std::string &char_name) const;
};
std::string norm_name(const std::string &s);
// [group, index] pairs a move lists for a game key (mvc2, mvc1, xvsf, mshvsf, msh, cota)
std::vector<std::pair<int, int>> move_anims(const nlohmann::ordered_json &move, const std::string &game_key, const std::string &json_game);
