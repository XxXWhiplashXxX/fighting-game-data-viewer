#pragma once
#include "core.h"
#include "movedata.h"
#include <string>
#include <vector>
#include <utility>
// Character name with game-specific spellings merged (e.g. "Dr. Doom" -> doctordoom).
std::string canon_name(const std::string &name);
// Builds one character's data JSON from every game it appears in. old = existing JSON to keep names/notes from.
nlohmann::ordered_json build_char_json(std::vector<std::pair<Game *, Character *>> &where, const nlohmann::ordered_json *old);
// Chun-Li style pick sheet.
std::string build_char_html(const nlohmann::ordered_json &j);
