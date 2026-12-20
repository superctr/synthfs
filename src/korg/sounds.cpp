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

// The system real-time messages (a clock, active sensing) may come anywhere, inside another message too, and are not of it
template <class F>
void each_message(const uint8_t *bytes, size_t size, F &&found)
{
	constexpr uint8_t REAL_TIME = 0xF8;
	for (size_t at = 0; at < size;) {
		if (bytes[at] != EXCLUSIVE) {
			at++;
			continue;
		}
		size_t end = at + 1;
		bool timed = false;
		for (; end < size && (bytes[end] < 0x80 || bytes[end] >= REAL_TIME); end++)
			timed = timed || bytes[end] >= REAL_TIME;
		Message m;
		if (end < size && timed) {
			Bytes clean;
			std::copy_if(bytes + at, bytes + end + 1, std::back_inserter(clean), [](uint8_t v) { return v < REAL_TIME; });
			if (message_of(clean.data(), clean.size(), m))
				found(m);
		} else if (end < size && message_of(bytes + at, end + 1 - at, m))
			found(m);
		at = end;
	}
}

bool any_message(const uint8_t *bytes, size_t size)
{
	bool any = false;
	each_message(bytes, size, [&](const Message &) { any = true; });
	return any;
}

// The exclusive messages of a Standard MIDI File's tracks, each whole as it is sent.  A chunk's length may be anything,
// so none is added to a place before it is known to be within the file.  With first, no more than up to the first event
// that is a machine's message whole
Bytes messages_of_midi(const Bytes &f, bool first = false)
{
	Bytes out;
	if (f.size() < 14 || be32(&f[4]) > f.size() - 8)
		return out;
	for (size_t at = 8 + size_t(be32(&f[4])); f.size() - at >= 8;) {
		const size_t end = at + 8 + std::min<size_t>(be32(&f[at + 4]), f.size() - at - 8);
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
				if (first && s == EXCLUSIVE && any_message(&out[out.size() - n - 1], n + 1))
					return out;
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

// the characters as the displays have them: ASCII but for a yen sign and two arrows, whose UTF-8 is written out since
// a compiler may take them into another set
std::string name_of(const uint8_t *p)
{
	std::string s;
	for (int k = 0; k < 10; k++)
		s += p[k] == 0x5C ? "\xC2\xA5" : p[k] == 0x7E ? "\xE2\x86\x92" : p[k] == 0x7F ? "\xE2\x86\x90" : p[k] < 32 || p[k] > 127 ? " " : std::string(1, char(p[k]));
	return trimmed(s);
}

bool name_to(std::string_view name, uint8_t *out, std::string &why)
{
	static constexpr std::pair<std::string_view, uint8_t> signs[] = { { "\xC2\xA5", 0x5C }, { "\xE2\x86\x92", 0x7E }, { "\xE2\x86\x90", 0x7F } };
	uint8_t to[10];
	size_t n = 0;
	for (size_t at = 0; at < name.size(); n++) {
		if (n == 10)
			return why = "a name of more than ten characters", false;
		const auto sign = std::find_if(std::begin(signs), std::end(signs), [&](const auto &s) { return name.substr(at).starts_with(s.first); });
		if (sign != std::end(signs)) {
			to[n] = sign->second, at += sign->first.size();
			continue;
		}
		const uint8_t c = uint8_t(name[at++]);
		if (c < 0x20 || c > 0x7D || c == 0x5C)
			return why = "a character the machine's names do not have", false;
		to[n] = c;
	}
	std::fill(to + n, to + 10, uint8_t(' '));
	std::copy_n(to, 10, out);
	return true;
}

size_t Sounds::bank(const Machine &m, std::string_view name, std::string_view t)
{
	const size_t b = place(m, SYFS_TYPE_BANK, banks_++, name, 0, 0x30, {});
	tag(b, t);
	return b;
}

size_t Sounds::place(const Machine &m, syfs_key kind, uint32_t number, std::string_view name, uint64_t bytes, uint8_t device, const Bytes &message)
{
	records_.push_back({ &m, {}, device, message, scope_ });
	return add(kind, m.format, number, under_, name, bytes, 0);
}

void Sounds::records(const Machine &m, syfs_key kind, const Place &p, const uint8_t *data, uint32_t count, uint8_t device,
	const std::function<bool(uint32_t)> &there)
{
	const uint32_t size = kind == SYFS_TYPE_PROGRAM ? m.program : m.combination;
	const size_t parent = bank(m, title_of(kind), p.tag);
	for (uint32_t k = 0; k < count; k++, data += size)
		if (!there || there(k))
			record(m, kind, parent, p.bank, k, data, device);
}

size_t Sounds::record(const Machine &m, syfs_key kind, size_t parent, uint32_t bank, uint32_t number, const uint8_t *data,
	uint8_t device)
{
	const uint32_t size = kind == SYFS_TYPE_PROGRAM ? m.program : m.combination;
	const size_t i = add(kind, m.format, number, parent, name_of(data), size, 0);
	records_.push_back({ &m, Bytes(data, data + size), device, {}, scope_ });
	if (kind == SYFS_TYPE_PROGRAM)
		program_at(i, bank, number);
	return i;
}

void Sounds::program_at(size_t i, uint32_t bank, uint32_t number)
{
	std::erase_if(programs_, [i](const auto &p) { return p.second == i; });
	if (bank != NO_BANK)
		programs_.emplace_back(key(*records_[i].machine, records_[i].scope, bank, number), i);
}

const Bytes *Sounds::record_of(size_t i, const Machine *&m) const
{
	if (i >= records_.size() || (entries[i].kind != SYFS_TYPE_PROGRAM && entries[i].kind != SYFS_TYPE_COMBINATION)
		|| records_[i].data.empty())
		return nullptr;
	m = records_[i].machine;
	return &records_[i].data;
}

size_t Sounds::dumps(const Machine &m, const Bytes &bytes, syfs_key &kind, Bytes &out)
{
	size_t count = 0;
	each_message(bytes.data(), bytes.size(), [&](const Message &msg) {
		if (msg.machine != &m || (msg.function != PROGRAM && msg.function != COMBINATION) || msg.size % 8 == 1)
			return;
		Bytes d = unpack(msg.data, msg.size);
		if (d.size() != (msg.function == PROGRAM ? m.program : m.combination))
			return;
		if (!count++)
			kind = msg.function == PROGRAM ? SYFS_TYPE_PROGRAM : SYFS_TYPE_COMBINATION, out = std::move(d);
	});
	return count;
}

size_t Sounds::kits(const Machine &m, const Place &p, const uint8_t *data, uint32_t count, uint32_t size, char first)
{
	const size_t parent = bank(m, "Drum Kits", p.tag);
	for (uint32_t k = 0; k < count; k++, data += size) {
		// as the machines' displays number them: an M1's 1 to 4, a 01/W's A1 to D2 by its bank
		const std::string letter = m.banks == 1 ? "" : *p.tag ? p.tag : std::string(1, char(first + k / m.kits));
		const size_t i = add(SYFS_TYPE_DRUM_KIT, m.format, k, parent, "Drum Kit " + letter + std::to_string(k % m.kits + 1), size, 0);
		records_.push_back({ &m, Bytes(data, data + size), 0x30, {}, scope_ });
		kits_.emplace_back(key(m, scope_, p.bank + k / m.kits, k % m.kits), i);
	}
	return parent;
}

size_t Sounds::songs(const Machine &m, const uint8_t *control, const uint8_t *data, size_t size, uint8_t device, uint8_t flag)
{
	const size_t parent = bank(m, "Songs", "");
	for (uint32_t k = 0; k < SONGS; k++) {
		const uint8_t *song = control + k * m.song;
		add(SYFS_TYPE_SONG, m.format, k, parent, name_of(song + m.song_name), m.song, 0);
		records_.push_back({ &m, Bytes(song, song + m.song), device, {}, scope_ });
	}
	if (data)
		records_[parent].message = sequence_dump(m, control, data, size, device, flag);
	return parent;
}

Bytes Sounds::sequence_dump(const Machine &m, const uint8_t *control, const uint8_t *data, size_t size, uint8_t device, uint8_t flag)
{
	Bytes all(control, control + m.control);
	all.insert(all.end(), data, data + size);
	const size_t units = size / m.step;
	return message(m, device, SEQUENCE, { flag, uint8_t(units & 127), uint8_t(units >> 7 & 127) }, all);
}

void Sounds::global_m1(const uint8_t *data, const Place &p, uint8_t device, uint8_t flag)
{
	const uint32_t size = GLOBAL + M1.kits * M1.kit;
	place(M1, SYFS_TYPE_SYSTEM, 0, "Global", size, device, message(M1, device, GLOBALS, { flag }, Bytes(data, data + size)));
	kits(M1, p, data + GLOBAL, M1.kits, M1.kit);
}

Bytes Sounds::w01_banks(const Bytes &a, const Bytes &b, const w01::There &there)
{
	static constexpr Place places[2] = { { "A", 0 }, { "B", 1 } };
	const Bytes *const banks[2] = { &a, &b };
	auto read = [&](uint32_t which, uint32_t at, uint32_t count) { return !there || there(which, at, count); };
	Bytes sounds;
	bool whole = true;
	struct { syfs_key kind; uint32_t at, size; uint8_t function; } const kinds[2] = {
		{ SYFS_TYPE_COMBINATION, w01::COMBINATIONS_AT, W01.combination, COMBINATIONS },
		{ SYFS_TYPE_PROGRAM, w01::PROGRAMS_AT, W01.program, PROGRAMS },
	};
	for (const auto &k : kinds) {
		Bytes all;
		for (uint32_t which = 0; which < 2; which++) {
			const uint8_t *from = banks[which]->data() + k.at;
			records(W01, k.kind, places[which], from, BANK, 0x30, [&](uint32_t n) {
				const bool ok = read(which, k.at + n * k.size, k.size) && w01::written(from + n * k.size);
				whole = whole && ok;
				return ok;
			});
			all.insert(all.end(), from, from + BANK * k.size);
		}
		const Bytes m = message(W01, 0x30, k.function, { 0 }, all);
		sounds.insert(sounds.end(), m.begin(), m.end());
	}
	Bytes before;
	if (read(0, w01::KITS_AT, 2 * w01::KIT) && read(1, w01::KITS_AT, 2 * w01::KIT)) {
		Bytes all = w01::kits(a.data());
		const Bytes second = w01::kits(b.data());
		all.insert(all.end(), second.begin(), second.end());
		const size_t i = kits(W01, { "", 0 }, all.data(), 2 * W01.kits, W01.kit);
		before = records_[i].message = message(W01, 0x30, DRUMS, { 0 }, all);
	} else
		whole = false;
	if (read(0, 0, w01::KITS_AT)) {
		const Bytes m = message(W01, 0x30, GLOBALS, { 0 }, w01::global(a.data()));
		place(W01, SYFS_TYPE_SYSTEM, 0, "Global", GLOBAL, 0x30, m);
		before.insert(before.begin(), m.begin(), m.end());
	} else
		whole = false;
	before.insert(before.end(), sounds.begin(), sounds.end());
	return whole ? before : Bytes {};
}

Bytes Sounds::w01_songs(const uint8_t *control, const std::function<bool(uint8_t *to, size_t n)> &read)
{
	constexpr uint32_t UNITS = 0x3FFF;  // what the dump counts to
	uint32_t size = 0;
	const bool ordered = w01::steps(control, size) && size / W01.step <= UNITS;
	Bytes data(ordered ? size + 1 : 1);
	const bool whole = ordered && read(data.data(), size);
	return records_[songs(W01, control, whole ? data.data() : nullptr, size, 0x30, 0)].message;
}

void Sounds::all_data(const Machine &m, const Bytes &d, uint32_t count, size_t steps, uint8_t device, uint8_t flag)
{
	const bool m1 = &m == &M1;
	const uint32_t kit_bytes = m.banks * m.kits * m.kit, each = count / m.banks;
	const Place places[2] = { m1 ? flag & 1 ? Place { "C", 1 } : Place { "I", 0 } : Place { "A", 0 }, { "B", 1 } };
	const uint8_t *p = d.data();
	if (m1)
		global_m1(p, places[0], device, flag);
	else {
		place(m, SYFS_TYPE_SYSTEM, 0, "Global", GLOBAL, device, message(m, device, GLOBALS, { flag }, Bytes(p, p + GLOBAL)));
		drums_w01(p + GLOBAL, device, flag);
	}
	p += GLOBAL + kit_bytes;
	for (syfs_key kind : { SYFS_TYPE_COMBINATION, SYFS_TYPE_PROGRAM })
		for (uint32_t b = 0; b < m.banks; b++) {
			records(m, kind, places[b], p, each, device);
			p += size_t(each) * (kind == SYFS_TYPE_PROGRAM ? m.program : m.combination);
		}
	if (d.size() == size_t(p - d.data()) + m.control + steps)
		songs(m, p, p + m.control, steps, device, uint8_t(flag & 1));
}

void Sounds::drums_w01(const uint8_t *data, uint8_t device, uint8_t flag, char first)
{
	const size_t b = kits(W01, { "", 0 }, data, W01.banks * W01.kits, W01.kit, first);
	records_[b].message = message(W01, device, DRUMS, { flag }, Bytes(data, data + W01.banks * W01.kits * W01.kit));
}

Bytes Sounds::message(const Machine &m, uint8_t device, uint8_t function, const Bytes &before, const Bytes &data)
{
	Bytes out { EXCLUSIVE, KORG, device, m.id, function };
	out.insert(out.end(), before.begin(), before.end());
	const Bytes packed = pack(data);
	out.insert(out.end(), packed.begin(), packed.end());
	out.push_back(END);
	return out;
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
std::vector<uint32_t> Sounds::program_bytes(size_t i) const
{
	std::vector<uint32_t> out;
	const Record &r = records_[i];
	if (r.data.empty())
		return out;
	const Machine &m = *r.machine;
	if (entries[i].kind == SYFS_TYPE_COMBINATION) {
		const uint8_t type = m.format == SYFS_FORMAT_KORG_M1 ? r.data[10] : 4;
		for (uint32_t t = 0; t < (type == 0 ? 1u : type < 4 ? 2u : 8u); t++) {
			const uint32_t at = m.timbres + 11 * t;
			if (type < 4 || !(r.data[at + 10] & (m.format == SYFS_FORMAT_KORG_M1 ? 0x10 : 0x30)))
				out.push_back(at);
		}
	} else if (entries[i].kind == SYFS_TYPE_SONG && !card_songs_) {
		for (uint32_t t = 0; t < m.song_tracks; t++)
			if (r.data[m.song_status + t] & 1)
				out.push_back(m.song_track + m.song_step * t);
	}
	return out;
}

size_t Sounds::kit_of(size_t i, uint32_t bank) const
{
	const Record &r = records_[i];
	if (entries[i].kind != SYFS_TYPE_PROGRAM || r.data.empty() || r.data[10] != DRUM_PROGRAM)
		return syfs::NONE;
	return find(kits_, key(*r.machine, r.scope, bank, r.data[12]));
}

std::vector<size_t> Sounds::refs(size_t i) const
{
	std::vector<size_t> out;
	const Record &r = records_[i];
	auto use = [&](size_t e) {
		if (e != syfs::NONE && std::find(out.begin(), out.end(), e) == out.end())
			out.push_back(e);
	};
	for (uint32_t at : program_bytes(i)) {
		const uint8_t n = r.data[at];
		use(find(programs_, key(*r.machine, r.scope, n / BANK, n % BANK)));
	}
	// a drum program's kit is its bank's of that number
	if (entries[i].kind == SYFS_TYPE_PROGRAM)
		for (const auto &[k, e] : programs_)
			if (e == i)
				use(kit_of(i, k >> 8 & 255));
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
		const Bytes sent = messages_of_midi(im.read(0, size_t(im.size())), true);
		return any_message(sent.data(), sent.size()) ? SYFS_FORMAT_SYX : SYFS_NONE;
	}
	return h[0] == EXCLUSIVE && h[1] == KORG && (h[2] & 0xF0) == 0x30 && (h[3] == M1.id || h[3] == W01.id)
		&& h[4] >= PROGRAM && h[4] <= LAST ? SYFS_FORMAT_SYX : SYFS_NONE;
}

std::unique_ptr<Medium> Syx::open(const Image &im, syfs_key format)
{
	return std::make_unique<Syx>(im, format);
}

// Each dump that has the bytes its function has; any other message is passed over.  The programs and combinations of
// single dumps, which name no place, are a bank of their own
void Syx::list()
{
	Bytes bytes = image.read(0, size_t(image.size()));
	if (bytes.size() >= 4 && is_midi(bytes.data()))
		bytes = messages_of_midi(bytes);
	std::map<std::pair<const Machine *, syfs_key>, std::pair<Bytes, uint8_t>> singles;
	each_message(bytes.data(), bytes.size(), [&](const Message &msg) {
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
		const uint32_t kit_bytes = m.banks * m.kits * m.kit;
		if (msg.function == PROGRAMS || msg.function == COMBINATIONS) {
			const uint32_t size = msg.function == PROGRAMS ? m.program : m.combination;
			for (uint32_t count : { BANK * m.banks, m1 ? HALF : 0 })
				if (count && d.size() == size_t(count) * size)
					take(msg.function == PROGRAMS ? SYFS_TYPE_PROGRAM : SYFS_TYPE_COMBINATION, d.data(), count);
		} else if (msg.function == SEQUENCE && d.size() == m.control + steps) {
			songs(m, d.data(), d.data() + m.control, steps, msg.device, flag);
		} else if (msg.function == GLOBALS && d.size() == GLOBAL + (m1 ? kit_bytes : 0)) {
			if (m1)
				global_m1(d.data(), places[0], msg.device, flag);
			else
				place(m, SYFS_TYPE_SYSTEM, 0, "Global", GLOBAL, msg.device, message(m, msg.device, GLOBALS, { flag }, d));
		} else if (msg.function == DRUMS && !m1 && d.size() == kit_bytes) {
			drums_w01(d.data(), msg.device, flag);
		} else if (msg.function == ALL) {
			for (uint32_t count : { BANK * m.banks, m1 ? HALF : 0 })
				if (count && d.size() == GLOBAL + kit_bytes + size_t(count) * (m.combination + m.program) + m.control + steps)
					all_data(m, d, count, steps, msg.device, flag);
		}
	});
	for (const auto &[what, s] : singles) {
		const auto &[m, kind] = what;
		records(*m, kind, { "", NO_BANK }, s.first.data(), uint32_t(s.first.size() / (kind == SYFS_TYPE_PROGRAM ? m->program : m->combination)), s.second);
	}
}

}
