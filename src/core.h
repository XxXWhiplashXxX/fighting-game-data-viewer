// Frame viewer: shared types. Every game reader fills these from the user's own ROMs.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <memory>
#include <map>

enum BoxKind { BOX_HURT, BOX_ATTACK, BOX_THROW, BOX_CATCH, BOX_PUSH, BOX_KINDS };
extern const char *const box_kind_names[BOX_KINDS];

// A box in the game's own units: centre (x, y) and half sizes (w, h), in the sprite's
// unflipped space (the way the sprite is stored: facing left), y down, anchor at the feet.
struct Box { int kind; int x, w, y, h; int id; };

struct Frame {
	uint32_t spr = 0;       // sprite key (MvC2: sprite number, CPS2: sprite record address)
	bool has_spr = true;
	int dur = 0;            // game frames (1/60 s)
	int boxrow = -1;        // row in the frame box table, -1 when the game has none
	int atk_flag = -1;      // MvC2 frame byte 10 (cg_atck_flag): 0x80 attack out, 0x20 no chain/special/super cancel; -1 unknown
	int se = 0;             // sound the frame asks for: MvC2 1-63 voice, 0x80+ common sound effect; 0 none
	int cps_se = 0;         // CPS2: sound number seen asked for on this frame in play (player 1's), 0 none
	std::vector<Box> boxes;
	std::string raw;        // the frame's bytes in hex
	uint32_t addr = 0;      // where the frame is
};

struct Anim {
	std::string name;       // from the decomp (MvC2) or "" when unknown
	int group = 0, index = 0;
	std::vector<Frame> frames;
	int loop = -1;          // frame the animation loops back to after its end, -1 none / unknown
	bool effect = false;    // MvC2 effect animation (8-byte frames, no boxes)
	int stance = 0;         // guess for the push box
	uint32_t addr = 0;
};

struct Group { std::string name; std::vector<Anim> anims; };

// 8-bit indexed image. Index 0 is transparent. (ox, oy) is where the anchor (feet) is.
struct Image8 { int w = 0, h = 0, ox = 0, oy = 0; std::vector<uint8_t> px; };

struct Character {
	int id = 0;
	std::string name;
	bool loaded = false;
	std::string error;
	std::vector<Group> groups;
	std::vector<uint32_t> sprites;        // every sprite key, in export order
	std::map<uint32_t, int> sprite_no;    // key -> MUGEN image number
	int npal = 1;
	std::vector<std::string> pal_names;
};

class Game {
public:
	virtual ~Game() {}
	virtual const char *key() const = 0;      // mvc2, mvc1, xvsf, mshvsf, msh, cota
	virtual const char *title() const = 0;
	virtual const char *json_name() const = 0; // the name used in <char>_data.json files
	virtual bool open(const std::string &rom_folder, std::string &err) = 0;
	virtual bool load(Character &c) = 0;
	virtual bool render(Character &c, uint32_t spr, Image8 &out) = 0;
	// 256 RGBA colours (0xAABBGGRR as bytes r,g,b,a) for costume idx; index 0 transparent
	virtual void palette(Character &c, int idx, uint8_t rgba[256 * 4]) = 0;
	virtual std::string sprite_label(uint32_t spr) const = 0;
	virtual bool has_push_box() const { return false; }
	virtual int pal_for_group(Character &, int) { return -1; }   // a group with its own colours (MvC1's special partners)
	virtual const std::vector<uint8_t> *image() const { return nullptr; }   // the ROM's address space, when the reader keeps one
	// the character's attack (hit data) rows, raw: MvC2 28 bytes each (little-endian file), CPS2 32 bytes
	virtual bool hit_rows(Character &, std::vector<std::vector<uint8_t>> &) { return false; }
	virtual const char *sound_set() const { return ""; }   // CPS2: the zip the sound ROMs are in
	std::vector<Character> chars;
	std::string rom_desc, rom_folder;
};

std::unique_ptr<Game> make_mvc2();
std::unique_ptr<Game> make_cps2(int which); // 0 mvc1, 1 xvsf, 2 mshvsf, 3 msh, 4 cota
int cps2_count();

// rom.cpp: read files from <folder>/<set>.zip or <folder>/<set>/ (unzipped)
struct RomSet {
	std::string zip_path, dir_path;
	std::vector<std::string> names;  // lower case
	bool open(const std::string &folder, const std::string &set);
	bool read(const std::string &name, std::vector<uint8_t> &out); // exact name (case ignored)
	std::string find(bool (*pred)(const std::string &, int), int arg); // first name matching
	~RomSet();
private:
	void *zip = nullptr;
	void *membuf = nullptr;
};

std::string hex_bytes(const uint8_t *p, int n);
std::string lower(std::string s);
