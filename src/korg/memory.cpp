// Copyright 2026 Ian Karlsson
// The M1's and the 01/W's memory cards and battery memories (docs/formats.md, "Korg memory cards" and "Battery
// memories")
#include "korg.hpp"

#include <cstring>

namespace syfs::korg {

namespace {

constexpr uint64_t HALF = 0x8000, MEMORY = 0x10000;
constexpr uint32_t BANK = 100, GLOBAL = 21, KITS = 4, KEYS = 30;

// an M1's card's kinds, the low bits of its header's fifth byte
enum : uint8_t { SOUNDS = 0x10, SOUNDS_AND_SONGS = 0x11, SONGS_ONLY = 0x12 };
namespace m1 {
constexpr uint32_t GLOBAL_AT = 0x10, SCALE_AT = 0x1A, KITS_AT = 0x29, KEY = 10, COMBINATIONS_AT = 0x4D9;
constexpr uint32_t CONTROL_AT = 0x7A0E, STEPS_AT = 0x3900, STEPS_ONLY_AT = 0x10, STEPS_END = 0x7A0E;
// a battery memory's
constexpr uint32_t MEMORY_KITS = 0x1C0A, MEMORY_CONTROL = 0x4630, MEMORY_STEPS = 0x50D0;
struct Layout { uint32_t count, combinations, programs; };
constexpr Layout LAYOUTS[] = { { 100, 0x97B0, 0xC820 }, { 50, 0xCBD0, 0xE408 } };
}
namespace w01 {
constexpr char KEY[] = "KORG!", SYSTEM[] = "X-011 1990";
constexpr uint8_t SONGS = 0x10, INTERNAL = 0xFF;
constexpr uint32_t KITS_AT = 0x34, KIT = 60 * 22, COMBINATIONS_AT = 0xA84, PROGRAMS_AT = 0x3C84, CONTROL_AT = 0x7270;
}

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

// ten characters of the machines' set, one at least to be seen
bool named(const uint8_t *p)
{
	bool seen = false;
	for (int c = 0; c < 10; c++) {
		if (p[c] > 127 || (p[c] && p[c] < 32))
			return false;
		seen = seen || p[c] > 32;
	}
	return seen;
}

// whether an M1's memory has its records in a layout: every program and combination named, its first parameter in range
bool m1_layout(const uint8_t *mem, const m1::Layout &l)
{
	const Machine &m = machine_of(SYFS_FORMAT_KORG_M1);
	for (uint32_t k = 0; k < l.count; k++) {
		const uint8_t *c = mem + l.combinations + k * m.combination, *p = mem + l.programs + k * m.program;
		if (!named(c) || c[10] > 4 || !named(p) || p[10] > 2)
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

syfs_key MemoryCard::probe(const Image &im)
{
	uint8_t h[16];
	if ((im.size() != HALF && im.size() != 2 * HALF) || !im.read(0, h, sizeof h))
		return SYFS_NONE;
	if (im.size() == HALF && !memcmp(h, "KORG", 4) && h[4] >= SOUNDS && h[4] <= SONGS_ONLY && h[5] <= 1)
		return SYFS_FORMAT_KORG_M1;
	return card_bank(h) ? SYFS_FORMAT_KORG_01W : SYFS_NONE;
}

std::unique_ptr<Medium> MemoryCard::open(const syfs_io &io, syfs_key format)
{
	return std::make_unique<MemoryCard>(io, format);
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
	if (format == SYFS_FORMAT_KORG_M1) {
		const uint8_t kind = card[4];
		if (kind != SONGS_ONLY) {
			const Place place { "C", 1 };
			const uint32_t count = kind == SOUNDS ? BANK : BANK / 2;
			records(m, SYFS_TYPE_COMBINATION, place, &card[m1::COMBINATIONS_AT], count);
			records(m, SYFS_TYPE_PROGRAM, place, &card[m1::COMBINATIONS_AT + count * m.combination], count);
			global_m1(m1_global(card).data(), place, 0x30, 0);
		}
		if (kind != SOUNDS) {
			// the sequence data's bytes are where the patterns end, the control data's last two
			const uint32_t at = kind == SONGS_ONLY ? m1::STEPS_ONLY_AT : m1::STEPS_AT, size = le16(&card[m1::CONTROL_AT + m.control - 2]);
			const bool whole = at + size <= m1::STEPS_END && size % m.step == 0;
			songs(m, &card[m1::CONTROL_AT], whole ? &card[at] : nullptr, size, 0x30, 0);
		}
		return;
	}
	card_songs_ = true;
	static constexpr Place places[2] = { { "C", 0 }, { "D", 1 } };
	for (size_t half = 0; half < card.size() / HALF; half++) {
		const uint8_t *b = &card[half * HALF];
		if (!card_bank(b))
			continue;
		if (b[5] & w01::SONGS) {
			songs(m, b + w01::CONTROL_AT, nullptr, 0, 0x30, 0);
			continue;
		}
		records(m, SYFS_TYPE_COMBINATION, places[half], b + w01::COMBINATIONS_AT, BANK);
		records(m, SYFS_TYPE_PROGRAM, places[half], b + w01::PROGRAMS_AT, BANK);
		kits(m, places[half], b + w01::KITS_AT, m.kits, w01::KIT);
	}
}

// ---- battery memories

syfs_key Memory::probe(const Image &im)
{
	if (im.size() != MEMORY)
		return SYFS_NONE;
	const Bytes mem = im.read(0, MEMORY);
	return w01_memory(mem) ? SYFS_FORMAT_KORG_01W : m1_layout_of(mem) ? SYFS_FORMAT_KORG_M1 : SYFS_NONE;
}

bool Memory::fits(const syfs_io &io, syfs_key format)
{
	return io.size == MEMORY && probe(Image(io)) == format;
}

std::unique_ptr<Medium> Memory::open(const syfs_io &io, syfs_key format)
{
	return std::make_unique<Memory>(io, format);
}

void Memory::list()
{
	const Machine &m = machine_of(format);
	const Bytes mem = image.read(0, MEMORY);
	if (mem.empty())
		return;
	if (format == SYFS_FORMAT_KORG_01W) {
		static constexpr Place places[2] = { { "A", 0 }, { "B", 1 } };
		const Bytes banks[2] = { lane(mem, 0), lane(mem, 1) };
		for (syfs_key kind : { SYFS_TYPE_COMBINATION, SYFS_TYPE_PROGRAM })
			for (int b = 0; b < 2; b++)
				records(m, kind, places[b], &banks[b][kind == SYFS_TYPE_PROGRAM ? w01::PROGRAMS_AT : w01::COMBINATIONS_AT], BANK);
		for (int b = 0; b < 2; b++)
			kits(m, places[b], &banks[b][w01::KITS_AT], m.kits, w01::KIT);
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
