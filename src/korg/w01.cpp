// Copyright 2026 Ian Karlsson
// The 01/W's own records made its dumps', its floppies and its unpacked dump (docs/formats.md, "The 01/W's records",
// "Korg 01/W floppies" and "Korg exclusive messages")
#include "korg.hpp"

#include <algorithm>
#include <cstring>

namespace syfs::korg {

namespace w01 {

Bytes global(const uint8_t *bank)
{
	Bytes out(bank + 0x10, bank + 0x15);
	out.insert(out.end(), bank + 0x1A, bank + 0x28);
	out.insert(out.end(), bank + 0x29, bank + 0x2B);
	return out;
}

// A key there: its sound's number and whose it is, the key, the pan, the tune as cents within a semitone and the key it
// is played as, the level, a byte, the decay, three bytes and its sound's wave.  As dumped one byte numbers the sounds:
// the machine's first 119 from 1, a card's from 120 and, round past 255, the machine's later ones from 240
Bytes kits(const uint8_t *bank)
{
	constexpr uint32_t KEYS = 120, KEY = 22;
	constexpr uint8_t CARD = 0x10, FIRST_CARD = 120;
	Bytes out;
	for (uint32_t k = 0; k < KEYS; k++) {
		const uint8_t *e = bank + KITS_AT + k * KEY;
		const uint8_t sound = uint8_t(e[0] + (e[1] >= CARD || e[0] >= FIRST_CARD ? FIRST_CARD : 0));
		const uint8_t key = e[2] & 127;
		out.insert(out.end(), { sound, key, e[3], uint8_t(int8_t(e[4]) / 10 + (key - e[5]) * 10), e[6], e[8], 0 });
	}
	return out;
}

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

// The control data ends with the address of every song's seventeen tracks and of the hundred patterns, in their order,
// and the end: each the number of a block of sixteen bytes, the first one's where the steps start
bool steps(const uint8_t *control, uint32_t &bytes)
{
	constexpr uint32_t ADDRESSES = 2920, COUNT = 10 * 17 + 100;
	for (uint32_t k = 0; k < COUNT; k++)
		if (le16(control + ADDRESSES + 2 * k) > le16(control + ADDRESSES + 2 * k + 2))
			return false;
	bytes = uint32_t(le16(control + ADDRESSES + 2 * COUNT) - le16(control + ADDRESSES)) * 16;
	return true;
}

}

// ---- floppies

namespace {

constexpr uint32_t SECTOR = 512, SECTORS = 1440, SIDES = 2, PER_TRACK = 9;
constexpr uint32_t DIRECTORY = 14, EXTENTS = 10, FILES = 0x60, FILE = 32, NAME = 16;
constexpr uint32_t STEPS_AT = 0xD90, MIDI_SIZE = 0x10000;
// the directory's sectors, in the order they are on the disk
enum Type : uint32_t { NAMES, SOUNDS, SEQUENCE, MIDI };
constexpr const char *const TYPES[] = { "PCN", "PCG", "SEQ", "MBD" };
// a program's time velocity sense, its pitch envelope's: negated on a disk
constexpr uint32_t NEGATED = 27;

}

// The sector of the files of a type, read
struct Floppy::Directory {
	Directory(const Image &im, Type type) : type(type), sector(im.read((DIRECTORY + type) * SECTOR, SECTOR)) {}
	// the byte a file starts at, or 0 where it is not there
	uint64_t find(std::string_view name) const
	{
		const uint32_t files = sector.empty() ? 0 : std::min<uint32_t>(sector[0], (SECTOR - FILES) / FILE);
		for (uint32_t k = 0; k < files; k++) {
			const uint8_t *f = &sector[FILES + k * FILE], *e = &sector[EXTENTS - 1 + 3 * k];
			if (f[0] && trimmed({ reinterpret_cast<const char *>(f + 2), NAME }) == name && !memcmp(f + 2 + NAME, TYPES[type], 3)
				&& e[0] < SIDES && e[2] && e[2] <= PER_TRACK)
				return uint64_t((e[1] * SIDES + e[0]) * PER_TRACK + e[2] - 1) * SECTOR;
		}
		return 0;
	}
	Type type;
	Bytes sector;
};

syfs_key Floppy::probe(const Image &im)
{
	static constexpr uint8_t BOOT[] = { 0, 0, 0, 'B', '+', '+', 0, 'K', 'O', 'R', 'G', 0 };
	uint8_t h[sizeof BOOT];
	return im.size() == SECTORS * SECTOR && im.read(0, h, sizeof h) && !memcmp(h, BOOT, sizeof h) ? SYFS_FORMAT_KORG_01W : SYFS_NONE;
}

std::unique_ptr<Medium> Floppy::open(const syfs_io &io, syfs_key format)
{
	return std::make_unique<Floppy>(io, format);
}

// The two files, each where the disk has any of its parts.  What is in a sector that cannot be read is left out
void Floppy::list()
{
	const Machine &m = machine_of(format);
	const Directory sounds(image, SOUNDS), sequences(image, SEQUENCE), midi(image, MIDI);
	label_known = true;
	for (uint32_t file = 0; file < 2; file++) {
		const std::string name = std::string("FILE-") + char('A' + file);
		const uint64_t a = sounds.find(name), b = sounds.find(name + "B"), s = sequences.find(name), d = midi.find(name);
		if (!(a && b) && !s && !d)
			continue;
		under(syfs::NONE, file);
		const size_t volume = place(m, SYFS_TYPE_VOLUME, file, std::string("File ") + char('A' + file), 0, 0x30, {});
		under(volume, file);
		Bytes whole;
		if (a && b) {
			Bytes banks[2];
			std::vector<bool> there[2];
			for (int k = 0; k < 2; k++)
				for (uint32_t at = 0; at < w01::BANK; at += SECTOR) {
					Bytes part = image.read((k ? b : a) + at, SECTOR);
					there[k].push_back(!part.empty());
					part.resize(SECTOR);
					banks[k].insert(banks[k].end(), part.begin(), part.end());
				}
			for (Bytes &k : banks)
				for (uint32_t p = 0; p < w01::COUNT; p++) {
					uint8_t &v = k[w01::PROGRAMS_AT + p * m.program + NEGATED];
					v = uint8_t(-v);
				}
			whole = w01_banks(banks[0], banks[1], [&](uint32_t bank, uint32_t at, uint32_t count) {
				for (uint32_t k = at / SECTOR; k <= (at + count - 1) / SECTOR; k++)
					if (!there[bank][k])
						return false;
				return true;
			});
		}
		const Bytes control = s ? image.read(s, m.control) : Bytes {};
		if (!control.empty()) {
			const Bytes sequence = w01_songs(control.data(), [&](uint8_t *to, size_t n) { return image.read(s + STEPS_AT, to, n); });
			// what is sent is all the file has, or nothing
			if (sequence.empty() || (a && b && whole.empty()))
				whole.clear();
			else
				whole.insert(whole.end(), sequence.begin(), sequence.end());
		} else if (s)
			whole.clear();
		records_[volume].message = whole;
		if (d) {
			const Bytes count = image.read(d, 2);
			Bytes data = count.empty() ? Bytes {} : image.read(d + 2, std::min<uint32_t>(le16(count.data()), MIDI_SIZE - 2));
			if (!data.empty()) {
				const bool exclusive = data.front() == 0xF0 && data.back() == 0xF7;
				const size_t i = place(m, SYFS_TYPE_FILE, 0, "MIDI Data", data.size(), 0x30, exclusive ? data : Bytes {});
				midi_.emplace_back(i, std::move(data));
			}
		}
	}
}

uint64_t Floppy::raw_size(size_t i) const
{
	for (const auto &[e, data] : midi_)
		if (e == i)
			return data.size();
	return 0;
}

bool Floppy::raw(size_t i, uint64_t offset, void *buf, size_t n) const
{
	for (const auto &[e, data] : midi_)
		if (e == i && offset <= data.size() && n <= data.size() - offset)
			return memcpy(buf, data.data() + offset, n), true;
	return false;
}

// ---- the dump unpacked

namespace {

// the global data, the kits, two hundred combinations and two hundred programs
constexpr uint32_t ALL_KITS = 21, ALL_COMBINATIONS = ALL_KITS + 4 * 420, ALL_PROGRAMS = ALL_COMBINATIONS + 200 * 128;
constexpr uint32_t ALL = ALL_PROGRAMS + 200 * 172;

}

syfs_key AllData::probe(const Image &im)
{
	if (im.size() != ALL)
		return SYFS_NONE;
	const Bytes d = im.read(0, ALL);
	if (d.empty())
		return SYFS_NONE;
	for (uint32_t k = 0; k < 200; k++)
		if (!w01::named(&d[ALL_COMBINATIONS + k * 128]) || !w01::named(&d[ALL_PROGRAMS + k * 172]) || d[ALL_PROGRAMS + k * 172 + 10] > 2)
			return SYFS_NONE;
	return SYFS_FORMAT_KORG_01W;
}

std::unique_ptr<Medium> AllData::open(const syfs_io &io, syfs_key format)
{
	return std::make_unique<AllData>(io, format);
}

void AllData::list()
{
	const Bytes d = image.read(0, ALL);
	if (!d.empty())
		all_data(machine_of(format), d, 2 * w01::COUNT, 0, 0x30, 0);
}

}
