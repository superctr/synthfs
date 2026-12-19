// Copyright 2026 Ian Karlsson
// The M1's and the 01/W's programs, combinations, drum kits and songs, and their exclusive messages
// (docs/formats.md, "Korg exclusive messages")
#include "korg.hpp"

#include <cstring>
#include <map>

namespace syfs::korg {

namespace {

constexpr uint8_t EXCLUSIVE = 0xF0, END = 0xF7, KORG = 0x42;
constexpr uint64_t MAX_SIZE = 16 * 1024 * 1024;
constexpr uint32_t SONGS = 10, GLOBAL = 21, DRUM_PROGRAM = 2, BANK = 100, HALF = 50;
enum : uint8_t { PROGRAM = 0x40, SEQUENCE = 0x48, COMBINATION = 0x49, PROGRAMS = 0x4C, COMBINATIONS = 0x4D, ALL = 0x50,
	GLOBALS = 0x51, DRUMS = 0x52, LAST = 0x53 };

constexpr Machine M1 { SYFS_FORMAT_KORG_M1, 0x19, 143, 124, 96, 36, 20, 8, 56, 5, 8, 1, 4, 210, 1522, 4 };
constexpr Machine W01 { SYFS_FORMAT_KORG_01W, 0x2B, 172, 128, 272, 40, 37, 16, 77, 11, 16, 2, 2, 420, 3462, 16 };

// seven bytes' low bits after a byte of their top bits, the first byte's the lowest
Bytes pack(const Bytes &data)
{
	Bytes out;
	for (size_t k = 0; k < data.size(); k += 7) {
		const size_t n = std::min<size_t>(7, data.size() - k), top = out.size();
		out.push_back(0);
		for (size_t b = 0; b < n; b++) {
			out[top] |= uint8_t(data[k + b] >> 7 << b);
			out.push_back(data[k + b] & 127);
		}
	}
	return out;
}

Bytes unpack(const uint8_t *p, size_t n)
{
	Bytes out;
	for (size_t k = 0; k < n; k++)
		if (k % 8)
			out.push_back(uint8_t(p[k] | (p[k - k % 8] >> (k % 8 - 1) & 1) << 7));
	return out;
}

struct Message {
	const Machine *machine;
	uint8_t device, function;
	const uint8_t *data;
	size_t size;
};

// an M1's or a 01/W's message of a function that carries data, between its first byte and its last
bool message_of(const uint8_t *p, size_t n, Message &out)
{
	if (n < 6 || p[0] != EXCLUSIVE || p[1] != KORG || (p[2] & 0xF0) != 0x30 || p[4] < PROGRAM || p[4] > LAST || p[n - 1] != END)
		return false;
	out = { p[3] == M1.id ? &M1 : p[3] == W01.id ? &W01 : nullptr, p[2], p[4], p + 5, n - 6 };
	for (size_t k = 1; k + 1 < n; k++)
		if (p[k] & 0x80)
			return false;
	return out.machine;
}

// the exclusive messages of a Standard MIDI File's tracks, each whole as it is sent
Bytes messages_of_midi(const Bytes &f)
{
	Bytes out;
	if (f.size() < 14)
		return out;
	for (size_t at = 8 + size_t(be32(&f[4])); at + 8 <= f.size();) {
		const size_t size = be32(&f[at + 4]), end = std::min(f.size(), at + 8 + size);
		const bool track = !memcmp(&f[at], "MTrk", 4);
		size_t p = at + 8;
		at = end;
		auto number = [&] {
			uint32_t v = 0;
			for (int k = 0; k < 4 && p < end; k++) {
				const uint8_t b = f[p++];
				v = v << 7 | (b & 127);
				if (!(b & 128))
					break;
			}
			return v;
		};
		uint8_t status = 0;
		while (track && p < end) {
			number();
			if (p >= end)
				break;
			uint8_t s = f[p] & 0x80 ? f[p++] : status;
			if (s == 0xFF)
				p++;
			if (s == EXCLUSIVE || s == END || s == 0xFF) {
				const size_t n = number();
				if (n > end - std::min(p, end))
					break;
				if (s == EXCLUSIVE)
					out.push_back(s);
				if (s != 0xFF)
					out.insert(out.end(), f.begin() + ptrdiff_t(p), f.begin() + ptrdiff_t(p + n));
				p += n;
				status = 0;
			} else if (s < 0x80 || s > 0xEF) {
				break;
			} else {
				status = s;
				p += (s & 0xE0) == 0xC0 ? 1 : 2;
			}
		}
	}
	return out;
}

template <class F>
void each_message(const Bytes &bytes, F &&found)
{
	for (size_t at = 0; at < bytes.size();) {
		if (bytes[at] != EXCLUSIVE) {
			at++;
			continue;
		}
		size_t end = at + 1;
		while (end < bytes.size() && bytes[end] < 0x80)
			end++;
		Message m;
		if (end < bytes.size() && message_of(&bytes[at], end + 1 - at, m))
			found(m);
		at = end;
	}
}

bool is_midi(const uint8_t *h)
{
	return !memcmp(h, "MThd", 4);
}

const char *title_of(syfs_key kind)
{
	return kind == SYFS_TYPE_PROGRAM ? "Programs" : "Combinations";
}

}

const Machine &machine_of(syfs_key format)
{
	return format == SYFS_FORMAT_KORG_M1 ? M1 : W01;
}

// the characters as the displays have them: ASCII but for a yen sign and two arrows
std::string name_of(const uint8_t *p)
{
	std::string s;
	for (int k = 0; k < 10; k++)
		s += p[k] == 0x5C ? "\u00A5" : p[k] == 0x7E ? "\u2192" : p[k] == 0x7F ? "\u2190" : p[k] < 32 || p[k] > 127 ? " " : std::string(1, char(p[k]));
	return trimmed(s);
}

size_t Sounds::bank(const Machine &m, std::string_view name, std::string_view t)
{
	const size_t b = add(SYFS_TYPE_BANK, m.format, banks_++, syfs::NONE, name, 0, 0);
	tag(b, t);
	records_.push_back({ &m, {}, 0x30, {} });
	return b;
}

void Sounds::records(const Machine &m, syfs_key kind, const Place &p, const uint8_t *data, uint32_t count, uint8_t device)
{
	const uint32_t size = kind == SYFS_TYPE_PROGRAM ? m.program : m.combination;
	const size_t parent = bank(m, title_of(kind), p.tag);
	for (uint32_t k = 0; k < count; k++, data += size) {
		const size_t i = add(kind, m.format, k, parent, name_of(data), size, 0);
		records_.push_back({ &m, Bytes(data, data + size), device, {} });
		if (kind == SYFS_TYPE_PROGRAM && p.bank != NO_BANK)
			programs_.emplace_back(key(m, p.bank, k), i);
	}
}

size_t Sounds::kits(const Machine &m, const Place &p, const uint8_t *data, uint32_t count, uint32_t size)
{
	const size_t parent = bank(m, "Drum Kits", p.tag);
	for (uint32_t k = 0; k < count; k++, data += size) {
		// as the machines' displays number them: an M1's 1 to 4, a 01/W's A1 to D2 by its bank
		const std::string letter = m.banks == 1 ? "" : *p.tag ? p.tag : std::string(1, char('A' + k / m.kits));
		const size_t i = add(SYFS_TYPE_DRUM_KIT, m.format, k, parent, "Drum Kit " + letter + std::to_string(k % m.kits + 1), size, 0);
		records_.push_back({ &m, Bytes(data, data + size), 0x30, {} });
		kits_.emplace_back(key(m, p.bank + k / m.kits, k % m.kits), i);
	}
	return parent;
}

void Sounds::songs(const Machine &m, const uint8_t *control, const uint8_t *data, size_t size, uint8_t device, uint8_t flag)
{
	const size_t parent = bank(m, "Songs", "");
	for (uint32_t k = 0; k < SONGS; k++) {
		const uint8_t *song = control + k * m.song;
		add(SYFS_TYPE_SONG, m.format, k, parent, name_of(song + m.song_name), m.song, 0);
		records_.push_back({ &m, Bytes(song, song + m.song), device, {} });
	}
	if (!data)
		return;
	Bytes all(control, control + m.control);
	all.insert(all.end(), data, data + size);
	const size_t units = size / m.step;
	message(parent, m, device, SEQUENCE, { flag, uint8_t(units & 127), uint8_t(units >> 7 & 127) }, all);
}

void Sounds::global_m1(const uint8_t *data, const Place &p, uint8_t device, uint8_t flag)
{
	const size_t i = add(SYFS_TYPE_SYSTEM, M1.format, 0, syfs::NONE, "Global", GLOBAL + M1.kits * M1.kit, 0);
	records_.push_back({ &M1, {}, device, {} });
	message(i, M1, device, GLOBALS, { flag }, Bytes(data, data + GLOBAL + M1.kits * M1.kit));
	kits(M1, p, data + GLOBAL, M1.kits, M1.kit);
}

void Sounds::message(size_t i, const Machine &m, uint8_t device, uint8_t function, const Bytes &before, const Bytes &data)
{
	Bytes &out = records_[i].message;
	out = { EXCLUSIVE, KORG, device, m.id, function };
	out.insert(out.end(), before.begin(), before.end());
	const Bytes packed = pack(data);
	out.insert(out.end(), packed.begin(), packed.end());
	out.push_back(END);
}

size_t Sounds::find(const std::vector<std::pair<uint32_t, size_t>> &v, uint32_t key)
{
	for (size_t k = v.size(); k-- > 0;)
		if (v[k].first == key)
			return v[k].second;
	return syfs::NONE;
}

// A combination's timbres that play: an M1's type says how many it has (one; two; eight, each on or off), a 01/W's
// eight are each on, off or another instrument's.  A song's tracks that play the machine's own sound
std::vector<size_t> Sounds::refs(size_t i) const
{
	std::vector<size_t> out;
	const Record &r = records_[i];
	auto use = [&](size_t e) {
		if (e != syfs::NONE && std::find(out.begin(), out.end(), e) == out.end())
			out.push_back(e);
	};
	auto program = [&](uint8_t n) { use(find(programs_, key(*r.machine, n / BANK, n % BANK))); };
	if (r.data.empty())
		return out;
	const Machine &m = *r.machine;
	if (entries[i].kind == SYFS_TYPE_COMBINATION) {
		const uint8_t type = m.format == SYFS_FORMAT_KORG_M1 ? r.data[10] : 4;
		for (uint32_t t = 0; t < (type == 0 ? 1u : type < 4 ? 2u : 8u); t++) {
			const uint8_t *timbre = &r.data[m.timbres + 11 * t];
			if (type < 4 || !(timbre[10] & (m.format == SYFS_FORMAT_KORG_M1 ? 0x10 : 0x30)))
				program(timbre[0]);
		}
	} else if (entries[i].kind == SYFS_TYPE_SONG && !card_songs_) {
		for (uint32_t t = 0; t < m.song_tracks; t++)
			if (r.data[m.song_status + t] & 1)
				program(r.data[m.song_track + m.song_step * t]);
	} else if (entries[i].kind == SYFS_TYPE_PROGRAM && r.data[10] == DRUM_PROGRAM) {
		// its bank's kit of that number
		for (const auto &[k, e] : programs_)
			if (e == i)
				use(find(kits_, key(m, k >> 8 & 255, r.data[12])));
	}
	return out;
}

bool Sounds::data_sets(size_t i, std::vector<uint8_t> &out) const
{
	const Record &r = records_[i];
	const syfs_key kind = entries[i].kind;
	if (!r.message.empty())
		out = r.message;
	else if (kind == SYFS_TYPE_PROGRAM || kind == SYFS_TYPE_COMBINATION) {
		out = { EXCLUSIVE, KORG, r.device, r.machine->id, uint8_t(kind == SYFS_TYPE_PROGRAM ? PROGRAM : COMBINATION) };
		const Bytes packed = pack(r.data);
		out.insert(out.end(), packed.begin(), packed.end());
		out.push_back(END);
	}
	return !out.empty();
}

// ---- files of messages

// a message of either machine first in the file, or in a Standard MIDI File anywhere
syfs_key Syx::probe(const Image &im)
{
	uint8_t h[5];
	if (im.size() > MAX_SIZE || !im.read(0, h, sizeof h))
		return SYFS_NONE;
	if (is_midi(h)) {
		bool any = false;
		each_message(messages_of_midi(im.read(0, size_t(im.size()))), [&](const Message &) { any = true; });
		return any ? SYFS_FORMAT_SYX : SYFS_NONE;
	}
	return h[0] == EXCLUSIVE && h[1] == KORG && (h[2] & 0xF0) == 0x30 && (h[3] == M1.id || h[3] == W01.id)
		&& h[4] >= PROGRAM && h[4] <= LAST ? SYFS_FORMAT_SYX : SYFS_NONE;
}

std::unique_ptr<Medium> Syx::open(const syfs_io &io, syfs_key format)
{
	return std::make_unique<Syx>(io, format);
}

// Each dump that has the bytes its function has; any other message is passed over.  The programs and combinations of
// single dumps, which name no place, are a bank of their own
void Syx::list()
{
	Bytes bytes = image.read(0, size_t(image.size()));
	if (bytes.size() >= 4 && is_midi(bytes.data()))
		bytes = messages_of_midi(bytes);
	std::map<std::pair<const Machine *, syfs_key>, std::pair<Bytes, uint8_t>> singles;
	each_message(bytes, [&](const Message &msg) {
		const Machine &m = *msg.machine;
		const bool m1 = &m == &M1;
		if (msg.function == PROGRAM || msg.function == COMBINATION) {
			const syfs_key kind = msg.function == PROGRAM ? SYFS_TYPE_PROGRAM : SYFS_TYPE_COMBINATION;
			const Bytes d = unpack(msg.data, msg.size);
			if (d.size() == (msg.function == PROGRAM ? m.program : m.combination) && msg.size % 8 != 1) {
				auto &s = singles[{ &m, kind }];
				s.first.insert(s.first.end(), d.begin(), d.end());
				s.second = msg.device;
			}
			return;
		}
		const bool sequence = msg.function == SEQUENCE || msg.function == ALL;
		const size_t before = sequence ? 3 : 1;
		if (msg.size < before || (msg.size - before) % 8 == 1)
			return;
		const uint8_t flag = msg.data[0];
		const Bytes d = unpack(msg.data + before, msg.size - before);
		const size_t steps = sequence ? (msg.data[1] | size_t(msg.data[2]) << 7) * m.step : 0;
		// an M1's internal memory or its card, a 01/W's two banks
		const Place places[2] = { m1 ? flag & 1 ? Place { "C", 1 } : Place { "I", 0 } : Place { "A", 0 }, { "B", 1 } };
		auto take = [&](syfs_key kind, const uint8_t *p, uint32_t count) {
			const uint32_t each = count / m.banks;
			for (uint32_t b = 0; b < m.banks; b++)
				records(m, kind, places[b], p + size_t(b) * each * (kind == SYFS_TYPE_PROGRAM ? m.program : m.combination), each, msg.device);
		};
		auto drums = [&](const uint8_t *p) {
			const size_t b = kits(m, { "", 0 }, p, m.banks * m.kits, m.kit);
			message(b, m, msg.device, DRUMS, { flag }, Bytes(p, p + m.banks * m.kits * m.kit));
		};
		auto global = [&](const uint8_t *p) {
			if (m1)
				return global_m1(p, places[0], msg.device, flag);
			const size_t i = add(SYFS_TYPE_SYSTEM, m.format, 0, syfs::NONE, "Global", GLOBAL, 0);
			records_.push_back({ &m, {}, msg.device, {} });
			message(i, m, msg.device, GLOBALS, { flag }, Bytes(p, p + GLOBAL));
		};
		const uint32_t kit_bytes = m.banks * m.kits * m.kit;
		if (msg.function == PROGRAMS || msg.function == COMBINATIONS) {
			const uint32_t size = msg.function == PROGRAMS ? m.program : m.combination;
			for (uint32_t count : { BANK * m.banks, m1 ? HALF : 0 })
				if (count && d.size() == size_t(count) * size)
					take(msg.function == PROGRAMS ? SYFS_TYPE_PROGRAM : SYFS_TYPE_COMBINATION, d.data(), count);
		} else if (msg.function == SEQUENCE && d.size() == m.control + steps) {
			songs(m, d.data(), d.data() + m.control, steps, msg.device, flag);
		} else if (msg.function == GLOBALS && d.size() == GLOBAL + (m1 ? kit_bytes : 0)) {
			global(d.data());
		} else if (msg.function == DRUMS && !m1 && d.size() == kit_bytes) {
			drums(d.data());
		} else if (msg.function == ALL) {
			for (uint32_t count : { BANK * m.banks, m1 ? HALF : 0 }) {
				if (!count || d.size() != GLOBAL + kit_bytes + size_t(count) * (m.combination + m.program) + m.control + steps)
					continue;
				const uint8_t *p = d.data();
				global(p);
				if (!m1)
					drums(p + GLOBAL);
				p += GLOBAL + kit_bytes;
				take(SYFS_TYPE_COMBINATION, p, count);
				take(SYFS_TYPE_PROGRAM, p += size_t(count) * m.combination, count);
				p += size_t(count) * m.program;
				songs(m, p, p + m.control, steps, msg.device, uint8_t(flag & 1));
			}
		}
	});
	for (const auto &[what, s] : singles) {
		const auto &[m, kind] = what;
		records(*m, kind, { "", NO_BANK }, s.first.data(), uint32_t(s.first.size() / (kind == SYFS_TYPE_PROGRAM ? m->program : m->combination)), s.second);
	}
}

}
