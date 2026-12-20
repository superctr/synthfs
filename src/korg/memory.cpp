// Copyright 2026 Ian Karlsson
// The M1's and the 01/W's memory cards and battery memories (docs/formats.md, "Korg memory cards" and "Battery
// memories")
#include "korg.hpp"

#include <cstring>

namespace syfs::korg {

namespace w01 {
namespace {
constexpr uint8_t SONGS = 0x10, INTERNAL = 0xFF;
constexpr uint32_t FIRST_STEP = 0x1120;  // the block the machine counts the steps' first as
}
}

// a battery memory's
namespace m1 {
namespace {
constexpr uint32_t MEMORY_KITS = 0x1C0A, MEMORY_CONTROL = 0x4630, MEMORY_STEPS = 0x50D0;
struct Layout { uint32_t count, combinations, programs; };
constexpr Layout LAYOUTS[] = { { 100, 0x97B0, 0xC820 }, { 50, 0xCBD0, 0xE408 } };
}
}

namespace {

constexpr uint64_t HALF = 0x8000, MEMORY = 0x10000;
constexpr uint32_t BANK = 100, GLOBAL = 21, KITS = 4;
using namespace m1;

// a 01/W's bank of 32 KB: the byte of its header that says what it has
bool w01_bank(const uint8_t *h, uint8_t &kind)
{
	kind = h[5];
	return !memcmp(h, w01::KEY, 5) && !memcmp(h + 6, w01::SYSTEM, 10);
}

bool card_bank(const uint8_t *h)
{
	uint8_t kind;
	return w01_bank(h, kind) && !(kind & ~(w01::SONGS | 1));
}

// whether an M1's memory has its records in a layout: every program and combination named, its first parameter in range
bool m1_layout(const uint8_t *mem, const m1::Layout &l)
{
	const Machine &m = machine_of(SYFS_FORMAT_KORG_M1);
	for (uint32_t k = 0; k < l.count; k++) {
		const uint8_t *c = mem + l.combinations + k * m.combination, *p = mem + l.programs + k * m.program;
		if (!w01::named(c) || c[10] > 4 || !w01::named(p) || p[10] > 2)
			return false;
	}
	return true;
}

const m1::Layout *m1_layout_of(const Bytes &mem)
{
	for (const m1::Layout &l : m1::LAYOUTS)
		if (mem.size() == MEMORY && m1_layout(mem.data(), l))
			return &l;
	return nullptr;
}

// the two banks of a 01/W's memory lie a byte each in turn
Bytes lane(const Bytes &mem, size_t which)
{
	Bytes out(mem.size() / 2);
	for (size_t k = 0; k < out.size(); k++)
		out[k] = mem[2 * k + which];
	return out;
}

bool w01_memory(const Bytes &mem)
{
	uint8_t a, b;
	return mem.size() == MEMORY && w01_bank(lane(mem, 0).data(), a) && w01_bank(lane(mem, 1).data(), b)
		&& a == w01::INTERNAL && b == w01::INTERNAL;
}

// The 01/W's sequencer memory, out of every second byte where the image has twice its size: songs named, their tempos
// and beats in range, and the steps from the second block on within it.  Empty where it is none
Bytes w01_sequencer(const Image &im)
{
	if (im.size() != HALF && im.size() != 2 * HALF)
		return {};
	Bytes mem = im.read(0, size_t(im.size()));
	if (mem.size() == 2 * HALF)
		mem = lane(mem, 0);
	if (mem.empty())
		return {};
	const Machine &m = machine_of(SYFS_FORMAT_KORG_01W);
	const uint8_t *c = &mem[w01::CONTROL_AT];
	uint32_t size;
	if (!w01::steps(c, size) || le16(c + 2920) != w01::FIRST_STEP || size > w01::CONTROL_AT - w01::STEPS_AT)
		return {};
	for (uint32_t k = 0; k < 10; k++) {
		const uint8_t *s = c + k * m.song, beat = s[32] & 0x7F;
		if (!w01::named(s + m.song_name) || s[33] < 40 || s[33] > 240 || beat < 0x10 || beat > 0x3F)
			return {};
	}
	return mem;
}

// An M1's card's global data and drum kits as they are dumped.  A kit's key there is its sound's number (its top bit
// set for the PCM card's, all set for none), the key, the pan, the tune as cents within a semitone and the key it is
// played as, the level, and the decay after a byte
Bytes m1_global(const Bytes &card)
{
	constexpr uint32_t INTERNAL_SOUNDS = 44;
	Bytes out(GLOBAL + KITS * KEYS * 7);
	std::copy_n(&card[m1::GLOBAL_AT], 5, &out[0]);
	std::copy_n(&card[m1::SCALE_AT], 15, &out[5]);
	for (uint32_t k = 0; k < KITS * KEYS; k++) {
		const uint8_t *e = &card[m1::KITS_AT + k * m1::KEY];
		uint8_t *to = &out[GLOBAL + 7 * k];
		const uint16_t sound = le16(e);
		to[0] = uint8_t(sound == 0xFFFF ? 0 : sound & 0x8000 ? (sound & 0x7FFF) + INTERNAL_SOUNDS + 1 : sound + 1);
		to[1] = e[2], to[2] = e[3];
		to[3] = uint8_t(int8_t(e[4]) / 10 - (e[5] - e[2]) * 10);
		to[4] = e[6], to[5] = e[8];
	}
	return out;
}

}

// ---- memory cards

// the sequence data's bytes are where the patterns end, the control data's last two
bool m1::steps(const Bytes &card, uint32_t &at, uint32_t &size)
{
	const Machine &m = machine_of(SYFS_FORMAT_KORG_M1);
	if (card.size() != m1::CARD)
		return false;
	at = card[4] == SONGS_ONLY ? m1::STEPS_ONLY_AT : m1::STEPS_AT, size = le16(&card[m1::CONTROL_AT + m.control - 2]);
	return at + size <= m1::STEPS_END && size % m.step == 0;
}

syfs_key MemoryCard::probe(const Image &im)
{
	uint8_t h[16];
	if ((im.size() != HALF && im.size() != 2 * HALF) || !im.read(0, h, sizeof h))
		return SYFS_NONE;
	if (im.size() == HALF && !memcmp(h, "KORG", 4) && h[4] >= SOUNDS && h[4] <= SONGS_ONLY && h[5] <= 1)
		return SYFS_FORMAT_KORG_M1;
	return card_bank(h) ? SYFS_FORMAT_KORG_01W : SYFS_NONE;
}

std::unique_ptr<Medium> MemoryCard::open(const Image &im, syfs_key format)
{
	return std::make_unique<MemoryCard>(im, format);
}

void MemoryCard::identify()
{
	uint8_t h[16];
	if (format == SYFS_FORMAT_KORG_M1 && image.read(0, h, sizeof h))
		label = name_of(h + 6);
	label_known = true;
}

void MemoryCard::list()
{
	const Machine &m = machine_of(format);
	const Bytes card = image.read(0, size_t(image.size()));
	if (card.empty())
		return;
	// a bank's records but those of free slots
	auto slots = [&](syfs_key kind, const Place &p, uint64_t at, uint32_t count) {
		slots_.push_back({ entries.size(), kind, at, count, kind == SYFS_TYPE_PROGRAM ? m.program : m.combination, p.bank });
		const Slots &s = slots_.back();
		records(m, kind, p, &card[at], count, 0x30, [&](uint32_t k) { return !vacant(s, k); });
	};
	if (format == SYFS_FORMAT_KORG_M1) {
		const uint8_t kind = card[4];
		if (kind != SONGS_ONLY) {
			const Place place { "C", 1 };
			const uint32_t count = kind == SOUNDS ? BANK : BANK / 2;
			slots(SYFS_TYPE_COMBINATION, place, m1::COMBINATIONS_AT, count);
			slots(SYFS_TYPE_PROGRAM, place, m1::COMBINATIONS_AT + count * m.combination, count);
			global_m1(m1_global(card).data(), place, 0x30, 0);
		}
		if (kind != SOUNDS) {
			uint32_t at, size;
			const bool whole = m1::steps(card, at, size);
			songs_ = songs(m, &card[m1::CONTROL_AT], whole ? &card[at] : nullptr, size, 0x30, 0);
		}
		return;
	}
	card_songs_ = true;
	static constexpr Place places[2] = { { "C", 0 }, { "D", 1 } };
	Bytes drums;
	uint32_t halves = 0, first = 0;
	for (size_t half = 0; half < card.size() / HALF; half++) {
		const uint8_t *b = &card[half * HALF];
		if (!card_bank(b))
			continue;
		if (b[5] & w01::SONGS) {
			w01_songs(b + w01::CONTROL_AT, [&](uint8_t *to, size_t n) {
				return n <= w01::CONTROL_AT - w01::STEPS_AT && std::copy_n(b + w01::STEPS_AT, n, to);
			});
			continue;
		}
		slots(SYFS_TYPE_COMBINATION, places[half], half * HALF + w01::COMBINATIONS_AT, BANK);
		slots(SYFS_TYPE_PROGRAM, places[half], half * HALF + w01::PROGRAMS_AT, BANK);
		const Bytes k = w01::kits(b);
		drums.insert(drums.end(), k.begin(), k.end());
		first = halves++ ? first : uint32_t(half);
	}
	// the four of two banks read as a dump; two do not fill one
	if (halves == 2)
		drums_w01(drums.data(), 0x30, 0, 'C');
	else if (halves)
		kits(m, places[first], drums.data(), m.kits, m.kit);
}

// ---- battery memories

syfs_key Memory::probe(const Image &im)
{
	if (!w01_sequencer(im).empty())
		return SYFS_FORMAT_KORG_01W;
	if (im.size() != MEMORY)
		return SYFS_NONE;
	const Bytes mem = im.read(0, MEMORY);
	return w01_memory(mem) ? SYFS_FORMAT_KORG_01W : m1_layout_of(mem) ? SYFS_FORMAT_KORG_M1 : SYFS_NONE;
}

bool Memory::fits(const Image &im, syfs_key format)
{
	return probe(im) == format;
}

std::unique_ptr<Medium> Memory::open(const Image &im, syfs_key format)
{
	return std::make_unique<Memory>(im, format);
}

void Memory::list()
{
	const Machine &m = machine_of(format);
	if (const Bytes sequencer = w01_sequencer(image); !sequencer.empty() && format == SYFS_FORMAT_KORG_01W) {
		w01_songs(&sequencer[w01::CONTROL_AT], [&](uint8_t *to, size_t n) { return std::copy_n(&sequencer[w01::STEPS_AT], n, to); });
		return;
	}
	const Bytes mem = image.read(0, MEMORY);
	if (mem.empty())
		return;
	if (format == SYFS_FORMAT_KORG_01W) {
		w01_banks(lane(mem, 0), lane(mem, 1));
		return;
	}
	const m1::Layout *l = m1_layout_of(mem);
	if (!l)
		return;
	const Place place { "I", 0 };
	records(m, SYFS_TYPE_COMBINATION, place, &mem[l->combinations], l->count);
	records(m, SYFS_TYPE_PROGRAM, place, &mem[l->programs], l->count);
	kits(m, place, &mem[m1::MEMORY_KITS], m.kits, KEYS * m1::KEY);
	const uint32_t size = le16(&mem[m1::MEMORY_CONTROL + m.control - 2]);
	const bool whole = m1::MEMORY_STEPS + size <= l->combinations && size % m.step == 0;
	songs(m, &mem[m1::MEMORY_CONTROL], whole ? &mem[m1::MEMORY_STEPS] : nullptr, size, 0x30, 0);
}

}
