// Game-wide ("universal") numbers per game, and MvC2 movement mined from its tables.
#pragma once
#include <string>
#include "core.h"
#include "movedata.h"
namespace uni {
using J = nlohmann::ordered_json;
extern const char *const kMoveTitle;           // title of the mined movement section
J mvc2_movement(int pl_type);
J cps2_movement(Game &g, int id);                 // the same for the CPS2 games (walk, jumps, limits, super jumps)
J movement(Game &g, int id);                     // whichever of the two fits the game
J game_json(Game &g);                            // {"game", "key", "sections": [...]}
std::string game_html(const J &j);
}
