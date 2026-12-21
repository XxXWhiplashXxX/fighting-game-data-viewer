#include "sound_cps2.h"
#include "core.h"
#include <map>
#include <memory>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <cstdlib>
extern "C" {
#include "qs/z80.h"
#include "qs/qsound_ctr.h"
}

namespace cpssnd {
namespace {
struct Set {
	std::vector<uint8_t> z80rom;   // MAME's audiocpu region: 0x50000, banks from 0x10000
	std::vector<uint8_t> samples;  // QSound sample ROM, words swapped as MAME loads them
	std::vector<int> codes; bool listed = false; int count = 0;
};
std::map<std::string, Set> sets;

struct Machine {
	Set *s; z80 cpu; void *qs;
	uint8_t shared[0x1000], ram[0x1000]; int bank = 0; long nw = 0;
	static uint8_t rd(void *u, uint16_t a) {
		Machine *m = (Machine *)u;
		if (a < 0x8000) return m->s->z80rom[a];
		if (a < 0xc000) { size_t o = 0x10000 + (size_t)m->bank * 0x4000 + (a - 0x8000); return o < m->s->z80rom.size() ? m->s->z80rom[o] : 0xff; }
		if (a < 0xd000) return m->shared[a - 0xc000];
		if (a == 0xd007) return qsc_read(m->qs);
		if (a >= 0xf000) return m->ram[a - 0xf000];
		return 0xff;
	}
	static void wr(void *u, uint16_t a, uint8_t v) {
		Machine *m = (Machine *)u;
		if (a >= 0xc000 && a < 0xd000) m->shared[a - 0xc000] = v;
		else if (a >= 0xd000 && a <= 0xd002) { qsc_write(m->qs, a - 0xd000, v); if (a == 0xd002) m->nw++; }
		else if (a == 0xd003) m->bank = v & 0x0f;
		else if (a >= 0xf000) m->ram[a - 0xf000] = v;
	}
	static uint8_t pin(z80 *, uint8_t) { return 0xff; }
	static void pout(z80 *, uint8_t, uint8_t) {}
	Machine(Set *set) : s(set) {
		qs = qsc_create(); qsc_set_rom(qs, s->samples.data(), (uint32_t)s->samples.size()); qsc_reset(qs);
		memset(shared, 0xff, sizeof shared); memset(ram, 0, sizeof ram);
		shared[0xffd] = 0x88;   // the 68000 says it is up; the driver only takes commands after that
		shared[0xffe] = 0x00;
		z80_init(&cpu); cpu.read_byte = rd; cpu.write_byte = wr; cpu.port_in = pin; cpu.port_out = pout; cpu.userdata = this;
	}
	~Machine() { qsc_destroy(qs); }
	// run n QSound samples (24038 Hz); the Z80 runs at 8 MHz with a 250 Hz interrupt
	double zcyc = 0; unsigned long next_irq = 32000;
	void run(int n, std::vector<int16_t> *out) {
		const double per = 8000000.0 / 24038.0;
		int16_t st[2];
		for (int i = 0; i < n; i++) {
			zcyc += per;
			while (cpu.cyc < (unsigned long)zcyc) {
				if (cpu.cyc >= next_irq) { z80_gen_int(&cpu, 0xff); next_irq += 32000; }
				z80_step(&cpu);
			}
			qsc_render(qs, 1, st);
			if (out) { out->push_back(st[0]); out->push_back(st[1]); }
		}
	}
	// power on: the driver writes 0x77 at 0xfff and waits until the 68000 answers 0xff
	void boot() { run(2400, nullptr); shared[0xfff] = 0xff; run(24038 / 2, nullptr); }
	bool idle() const { return shared[0x00f] == 0xff; }
	void command(int code, uint32_t d2 = 0, uint32_t d3 = 0) {
		// the 68000 copies its 12-byte queue entry (d1, d2, d3) to these shared bytes, then clears the flag at 0x00f
		static const int at[12] = { 3, 4, 0, 1, 2, 6, 7, 8, 0xb, 0xc, 9, 0xa };
		uint8_t b[12] = { 0, 0, (uint8_t)(code >> 8), (uint8_t)code,
			(uint8_t)(d2 >> 24), (uint8_t)(d2 >> 16), (uint8_t)(d2 >> 8), (uint8_t)d2,
			(uint8_t)(d3 >> 24), (uint8_t)(d3 >> 16), (uint8_t)(d3 >> 8), (uint8_t)d3 };
		for (int i = 0; i < 12; i++) shared[at[i]] = b[i];
		shared[0x00f] = 0;
	}
};

bool load(RomSet &r, const std::string &name, std::vector<uint8_t> &b) {
	if (r.read(name, b)) return true;
	return false;
}
std::string with_prefix(RomSet &r, const std::string &num) {
	for (auto &n : r.names) { auto d = n.find('.'); if (d != std::string::npos && n.substr(d + 1) == num) return n; }
	return "";
}
}

bool open(const std::string &folder, const std::string &set, std::string &err) {
	if (ready(set)) return true;
	RomSet r;
	if (!r.open(folder, set)) { err = set + ".zip not found"; return false; }
	Set s; s.z80rom.assign(0x50000, 0xff);
	std::vector<uint8_t> b;
	std::string n1 = with_prefix(r, "01"); if (n1.empty()) n1 = with_prefix(r, "01a");
	std::string n2 = with_prefix(r, "02"); if (n2.empty()) n2 = with_prefix(r, "02a");
	if (n1.empty() || !load(r, n1, b) || b.size() < 0x20000) { err = set + ".zip has no sound program (.01)"; return false; }
	memcpy(&s.z80rom[0], b.data(), 0x8000); memcpy(&s.z80rom[0x10000], b.data() + 0x8000, 0x18000);
	if (!n2.empty() && load(r, n2, b)) memcpy(&s.z80rom[0x28000], b.data(), std::min<size_t>(b.size(), 0x28000));
	for (auto num : { "11m", "12m" }) {
		std::string n = with_prefix(r, num);
		if (n.empty() || !load(r, n, b)) { err = set + ".zip has no QSound samples (." + num + ")"; return false; }
		if (!getenv("QS_NOSWAP")) for (size_t i = 0; i + 1 < b.size(); i += 2) std::swap(b[i], b[i + 1]);
		s.samples.insert(s.samples.end(), b.begin(), b.end());
	}
	sets[set] = std::move(s);
	{	// the driver's own count of sound numbers (it takes the number modulo this)
		Set &ss = sets[set]; Machine m(&ss); m.boot();
		ss.count = m.ram[0x10] | m.ram[0x11] << 8;
		if (!ss.count) ss.count = ss.z80rom[0x11000] << 8 | ss.z80rom[0x11001];   // MSH, COTA: the older driver keeps it at 0x9000 in bank 0
		if (getenv("QS_DEBUG")) fprintf(stderr, "%s: %d sound numbers\n", set.c_str(), ss.count);
		if (ss.count <= 0 || ss.count > 0x8000) ss.count = 0x400;
	}
	return true;
}
bool ready(const std::string &set) { return sets.count(set) != 0; }

bool render(const std::string &set, int code, std::vector<int16_t> &out, double max_sec) {
	out.clear();
	auto it = sets.find(set); if (it == sets.end()) return false;
	auto m = std::make_unique<Machine>(&it->second);
	m->boot();
	if (getenv("QS_DEBUG")) fprintf(stderr, "boot pc=%04x cyc=%lu flag=%02x cfff=%02x iff1=%d\n", m->cpu.pc, m->cpu.cyc, m->shared[0xf], m->shared[0xfff], m->cpu.iff1);
	m->command(code);
	std::vector<int16_t> raw;
	int quiet = 0, total = (int)(max_sec * 24038), started = -1;
	for (int t = 0; t < total; t += 240) {
		size_t at = raw.size(); m->run(240, &raw);
		int peak = 0; for (size_t i = at; i < raw.size(); i++) peak = std::max(peak, std::abs((int)raw[i]));
		if (peak > 64) { quiet = 0; if (started < 0) started = (int)at; } else quiet += 240;
		if (started >= 0 && quiet > 24038 / 3) break;
		if (started < 0 && t > 24038) break;   // nothing within a second
	}
	if (getenv("QS_DEBUG")) fprintf(stderr, "after pc=%04x flag=%02x n=%zu writes=%ld\n", m->cpu.pc, m->shared[0xf], raw.size(), m->nw);
	if (started < 0) return false;
	size_t end = raw.size(); while (end > (size_t)started + 2 && std::abs(raw[end - 2]) <= 64 && std::abs(raw[end - 1]) <= 64) end -= 2;
	// 24038 Hz -> 44100 Hz, linear
	size_t n = (end - started) / 2; double ratio = 24038.0 / 44100.0;
	size_t on = (size_t)(n / ratio);
	out.resize(on * 2);
	for (size_t i = 0; i < on; i++) {
		double p = i * ratio; size_t k = (size_t)p; double f = p - k; if (k + 1 >= n) { k = n - 2; f = 1; }
		for (int c = 0; c < 2; c++) out[i * 2 + c] = (int16_t)(raw[started + k * 2 + c] * (1 - f) + raw[started + (k + 1) * 2 + c] * f);
	}
	return true;
}

const std::vector<int> &list(const std::string &set) {
	static std::vector<int> none;
	auto it = sets.find(set); if (it == sets.end()) return none;
	Set &s = it->second;
	if (!s.listed) {
		std::vector<int16_t> o;
		for (int c = 0; c < s.count; c++) if (render(set, c, o, 0.6)) s.codes.push_back(c);
		s.listed = true;
	}
	return s.codes;
}
}
namespace cpssnd { int count(const std::string &set) { auto it = sets.find(set); return it == sets.end() ? 0 : it->second.count; } }
