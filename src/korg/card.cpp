// Copyright 2026 Ian Karlsson
// The M1's and the 01/W's memory cards formatted and written (docs/formats.md, "Korg memory cards")
#include "korg.hpp"

#include <cstring>

namespace syfs::korg {

namespace {

constexpr uint32_t BANK = w01::COUNT, MAX_DUMP = 0x10000;
using m1::KEYS;

// The waves of a 01/W's blank kit's keys as its format leaves them: a byte, and where each wave starts, loops and ends
struct Wave {
	uint8_t flags;
	uint32_t start, loop, end;
};
constexpr Wave BLANK_WAVES[60] = {
	{ 0x11, 0x028AE8, 0x02987D, 0x029885 }, { 0x11, 0x029887, 0x02AA39, 0x02AA41 }, { 0x11, 0x02D7F7, 0x02FD18, 0x02FD20 },
	{ 0x11, 0x02AA43, 0x02B305, 0x02B30D }, { 0x11, 0x02B30F, 0x02C499, 0x02C4A1 }, { 0x11, 0x02C4A3, 0x02D7ED, 0x02D7F5 },
	{ 0x11, 0x02FD22, 0x03181D, 0x031825 }, { 0x11, 0x031827, 0x033F71, 0x033F79 }, { 0x11, 0x033F7B, 0x03530D, 0x035315 },
	{ 0x11, 0x035317, 0x03761B, 0x037623 }, { 0x11, 0x08F50D, 0x090289, 0x090291 }, { 0x11, 0x090293, 0x09056D, 0x0907A7 },
	{ 0x11, 0x037625, 0x039184, 0x03918C }, { 0x11, 0x03918E, 0x03B128, 0x03B130 }, { 0x11, 0x03B132, 0x03C66F, 0x03C677 },
	{ 0x11, 0x03C679, 0x03E585, 0x03E58D }, { 0x11, 0x03E58F, 0x040DF7, 0x040DFF }, { 0x11, 0x040E01, 0x043379, 0x043381 },
	{ 0x13, 0x0B7FA3, 0x0BAB44, 0x0BAB4C }, { 0x13, 0x0A258B, 0x0A4C81, 0x0A6DBD }, { 0x13, 0x0A6DBF, 0x0A8058, 0x0A8060 },
	{ 0x11, 0x043383, 0x046753, 0x04675B }, { 0x11, 0x04675D, 0x049E08, 0x049E10 }, { 0x11, 0x049E12, 0x04BE39, 0x04BE41 },
	{ 0x11, 0x0907A9, 0x091717, 0x09171F }, { 0x11, 0x091721, 0x0933FF, 0x093407 }, { 0x11, 0x0A1B15, 0x0A429B, 0x0A42A3 },
	{ 0x11, 0x04BE43, 0x04CF4C, 0x04CF54 }, { 0x11, 0x093409, 0x093679, 0x093681 }, { 0x11, 0x04CF56, 0x052B9C, 0x057B5F },
	{ 0x11, 0x057B61, 0x058159, 0x058161 }, { 0x11, 0x058163, 0x0591E7, 0x0591EF }, { 0x11, 0x0591F1, 0x05D93B, 0x05D943 },
	{ 0x11, 0x05D945, 0x05E4B8, 0x05E4C0 }, { 0x11, 0x09382A, 0x094284, 0x09428C }, { 0x11, 0x09428E, 0x09623C, 0x096244 },
	{ 0x11, 0x05E4C2, 0x067773, 0x06777B }, { 0x11, 0x06777D, 0x06F77B, 0x06F783 }, { 0x11, 0x06F785, 0x07425F, 0x074267 },
	{ 0x10, 0x0FAC0E, 0x0FFA4D, 0x0FFA55 }, { 0x11, 0x096246, 0x0975D2, 0x0975DA }, { 0x11, 0x099562, 0x09B673, 0x09B67B },
	{ 0x11, 0x074269, 0x075FEC, 0x075FF4 }, { 0x11, 0x075FF6, 0x077838, 0x077840 }, { 0x11, 0x077842, 0x078C32, 0x078C3A },
	{ 0x11, 0x078C3C, 0x07A01C, 0x07A024 }, { 0x11, 0x07A026, 0x07A6A5, 0x07A6AD }, { 0x11, 0x093683, 0x093820, 0x093828 },
	{ 0x91, 0x07A6AF, 0x07C99B, 0x07C9DC }, { 0x11, 0x07C9DE, 0x07E158, 0x07E163 }, { 0x11, 0x07E165, 0x07EC62, 0x07EC6A },
	{ 0x11, 0x07EC6C, 0x07F8C8, 0x07F8D0 }, { 0x11, 0x07F8D2, 0x08086E, 0x080876 }, { 0x11, 0x080878, 0x081F99, 0x081FA1 },
	{ 0x11, 0x081FA3, 0x082820, 0x082828 }, { 0x11, 0x0A722D, 0x0A8546, 0x0A854E }, { 0x11, 0x0A42A5, 0x0A486D, 0x0A4875 },
	{ 0x11, 0x0A4877, 0x0A7223, 0x0A722B }, { 0x11, 0x08282A, 0x0849C6, 0x0849CE }, { 0x11, 0x0A0300, 0x0A1624, 0x0A162C },
};

// A 01/W's program as its memory starts: "Init Prog", both oscillators the multisound of its number, and in each
// oscillator's parameters (51 bytes from 12) these values
constexpr std::pair<uint8_t, uint8_t> INIT_OSCILLATOR[] = { { 38, 99 }, { 53, 99 }, { 60, 99 }, { 62, 99 }, { 64, 99 },
	{ 70, 0xFF }, { 71, 99 }, { 73, 99 }, { 78, 5 } };

void put24(uint8_t *p, uint32_t v)
{
	p[0] = uint8_t(v), p[1] = uint8_t(v >> 8), p[2] = uint8_t(v >> 16);
}

Bytes w01_program(uint32_t number)
{
	Bytes p(machine_of(SYFS_FORMAT_KORG_01W).program);
	memcpy(&p[0], "Init Prog ", 10);
	p[12] = p[15] = uint8_t(number);
	for (uint32_t osc : { 12u, 63u })
		for (const auto &[at, value] : INIT_OSCILLATOR)
			p[osc + at] = value;
	return p;
}

// "Init Combi": a multi of eight timbres, each on its own channel playing the program of its number
Bytes w01_combination()
{
	const Machine &m = machine_of(SYFS_FORMAT_KORG_01W);
	Bytes c(m.combination);
	memcpy(&c[0], "Init Combi", 10);
	c[10] = 4;
	for (uint8_t t = 0; t < 8; t++) {
		const uint8_t timbre[11] = { t, 0x7F, 0, 0, 5, 0x7F, 0, 0x7F, 1, 0x0F, t };
		memcpy(&c[m.timbres + 11 * t], timbre, sizeof timbre);
	}
	return c;
}

// A 01/W's bank of the card as a save of a memory never stored to leaves it; the first has the global data
Bytes w01_card_bank(uint8_t half)
{
	Bytes b(w01::BANK);
	memcpy(&b[0], w01::KEY, 5), b[5] = half, memcpy(&b[6], w01::SYSTEM, 10);
	if (!half) {
		constexpr std::pair<uint8_t, uint8_t> global[] = { { 0x12, 1 }, { 0x18, 1 }, { 0x19, 0x4D }, { 0x29, 4 }, { 0x2A, 4 } };
		for (const auto &[at, value] : global)
			b[at] = value;
	}
	for (uint32_t kit = 0; kit < 2; kit++)
		for (uint32_t k = 0; k < 60; k++) {
			uint8_t *e = &b[w01::KITS_AT + kit * w01::KIT + 22 * k];
			e[2] = e[5] = uint8_t(36 + k), e[3] = 5;
			const Wave &w = BLANK_WAVES[k];
			e[12] = w.flags, put24(e + 13, w.start), put24(e + 16, w.loop), put24(e + 19, w.end);
		}
	const Machine &m = machine_of(SYFS_FORMAT_KORG_01W);
	const Bytes c = w01_combination();
	for (uint32_t k = 0; k < BANK; k++) {
		std::copy(c.begin(), c.end(), &b[w01::COMBINATIONS_AT + k * m.combination]);
		const Bytes p = w01_program(k);
		std::copy(p.begin(), p.end(), &b[w01::PROGRAMS_AT + k * m.program]);
	}
	return b;
}

// An M1's card as its format leaves it: with sounds the global data and kits of a memory never stored to, each kit's
// keys the machine's first thirty drum sounds a whole tone apart from C2; with songs ten empty songs and a hundred
// empty patterns; the rest zero
Bytes m1_card(uint8_t kind)
{
	Bytes b(m1::CARD);
	memcpy(&b[0], "KORG", 4), b[4] = kind, b[5] = 1;
	if (kind != m1::SONGS_ONLY) {
		b[m1::GLOBAL_AT + 2] = 1, b[0x18] = 1, b[0x19] = 7;
		for (uint32_t k = 0; k < 4 * KEYS; k++) {
			uint8_t *e = &b[m1::KITS_AT + k * m1::KEY];
			e[0] = uint8_t(k % KEYS), e[2] = e[5] = uint8_t(36 + 2 * (k % KEYS)), e[3] = 5;
		}
	}
	if (kind == m1::SOUNDS)
		return b;
	const Machine &m = machine_of(SYFS_FORMAT_KORG_M1);
	for (uint32_t k = 0; k < 10; k++) {
		uint8_t *s = &b[m1::CONTROL_AT + k * m.song];
		for (uint8_t t = 0; t < 8; t++)
			s[t] = t, s[8 + t] = 3;
		s[16] = 4, s[17] = 120, s[19] = 20, s[30] = 4;
		memset(s + m.song_name, ' ', 10);
		for (uint32_t t = 0; t < 8; t++)
			s[56 + 5 * t + 1] = 99, s[56 + 5 * t + 4] = 5;
	}
	for (uint32_t k = 0; k < BANK; k++)
		b[m1::CONTROL_AT + 10 * m.song + 2 * k] = 4, b[m1::CONTROL_AT + 10 * m.song + 2 * k + 1] = 1;
	return b;
}

}

bool format_card(const syfs_io &io, syfs_key format, const syfs_key *options, std::string &why)
{
	const bool m1 = format == SYFS_FORMAT_KORG_M1;
	syfs_key layout = SYFS_NONE;
	for (const syfs_key *o = options; o && *o; o++) {
		const bool known = *o == SYFS_LAYOUT_SOUNDS || (m1 && (*o == SYFS_LAYOUT_SOUNDS_AND_SONGS || *o == SYFS_LAYOUT_SONGS));
		if (!known) {
			const char *name = syfs_name(*o);
			return why = std::string(m1 ? "an M1's card takes no option " : "a 01/W's card takes no option ") + (name ? name : "of that key"), false;
		}
		if (layout != SYFS_NONE && layout != *o)
			return why = "two layouts asked for", false;
		layout = *o;
	}
	Bytes card;
	if (m1 && io.size == m1::CARD)
		card = m1_card(layout == SYFS_LAYOUT_SONGS ? m1::SONGS_ONLY : layout == SYFS_LAYOUT_SOUNDS_AND_SONGS ? m1::SOUNDS_AND_SONGS : m1::SOUNDS);
	else if (format == SYFS_FORMAT_KORG_01W && (io.size == w01::BANK || io.size == 2 * w01::BANK))
		for (uint8_t half = 0; half < io.size / w01::BANK; half++) {
			const Bytes b = w01_card_bank(half);
			card.insert(card.end(), b.begin(), b.end());
		}
	else
		return why = format == SYFS_FORMAT_KORG_M1 ? "an M1's card is 32 KB" : "a 01/W's card is 32 or 64 KB", false;
	if (io.write(io.user, 0, card.data(), card.size()) != card.size())
		return why = "the image could not be written", false;
	return true;
}

// ---- writing a card's programs and combinations

const MemoryCard::Slots *MemoryCard::slots_of(size_t b) const
{
	for (const Slots &s : slots_)
		if (s.bank == b)
			return &s;
	return nullptr;
}

const MemoryCard::Slots *MemoryCard::home(size_t i) const
{
	if (i >= entries.size() || gone(i))
		return nullptr;
	const syfs_key kind = entries[i].kind;
	if (kind != SYFS_TYPE_PROGRAM && kind != SYFS_TYPE_COMBINATION)
		return nullptr;
	const Slots *s = slots_of(entries[i].parent);
	return s && s->kind == kind ? s : nullptr;
}

Bytes MemoryCard::blank(const Slots &s, uint32_t n) const
{
	if (format == SYFS_FORMAT_KORG_M1)
		return Bytes(s.size);
	return s.kind == SYFS_TYPE_PROGRAM ? w01_program(n) : w01_combination();
}

bool MemoryCard::vacant(const Slots &s, uint32_t n) const
{
	return image.read(s.of(n), s.size) == blank(s, n);
}

uint32_t MemoryCard::first_free(const Slots &s) const
{
	uint32_t n = 0;
	while (n < s.count && (in(s, n) != syfs::NONE || !vacant(s, n)))
		n++;
	return n;
}

size_t MemoryCard::in(const Slots &s, uint32_t n) const
{
	for (size_t i = 0; i < entries.size(); i++)
		if (!gone(i) && entries[i].parent == s.bank && entries[i].kind == s.kind && entries[i].number == n)
			return i;
	return syfs::NONE;
}

bool MemoryCard::at_of(size_t i, uint64_t &at) const
{
	if (const Slots *s = home(i))
		return at = s->of(entries[i].number), true;
	if (songs_ == syfs::NONE || gone(i) || entries[i].kind != SYFS_TYPE_SONG || entries[i].parent != songs_)
		return false;
	return at = m1::CONTROL_AT + uint64_t(entries[i].number) * machine_of(format).song, true;
}

// a program's number as the records name it: the hundred of its bank, and its slot
std::vector<std::pair<size_t, Bytes>> MemoryCard::exchanged(uint32_t a, uint32_t b) const
{
	std::vector<std::pair<size_t, Bytes>> out;
	for (size_t i = 0; i < entries.size(); i++) {
		if (gone(i))
			continue;
		Bytes d = records_[i].data;
		bool changed = false;
		for (uint32_t at : program_bytes(i))
			if (d[at] == a || d[at] == b)
				d[at] = uint8_t(d[at] == a ? b : a), changed = true;
		if (changed)
			out.emplace_back(i, std::move(d));
	}
	return out;
}

bool MemoryCard::follow(const std::vector<std::pair<size_t, Bytes>> &records, std::vector<Change> &changes, std::string &why) const
{
	for (const auto &[i, d] : records) {
		uint64_t at;
		if (!at_of(i, at))
			return why = "a record that names it is not on the card", false;
		const Slots *s = home(i);
		if (s && d == blank(*s, entries[i].number))
			return why = "a combination that plays it would read as a free slot", false;
		changes.push_back({ at, d });
	}
	return true;
}

void MemoryCard::took(const std::vector<std::pair<size_t, Bytes>> &records)
{
	bool songs = false;
	for (const auto &[i, d] : records) {
		records_[i].data = d;
		songs = songs || entries[i].kind == SYFS_TYPE_SONG;
	}
	if (songs)
		resequence();
}

void MemoryCard::resequence()
{
	if (songs_ == syfs::NONE)
		return;
	const Bytes card = image.read(0, size_t(image.size()));
	uint32_t at, size;
	if (card.empty())
		return;
	records_[songs_].message = m1::steps(card, at, size)
		? sequence_dump(machine_of(format), &card[m1::CONTROL_AT], &card[at], size, 0x30, 0) : Bytes {};
}

bool MemoryCard::commit(const std::vector<Change> &changes, std::string &why)
{
	std::vector<Bytes> was;
	for (const Change &c : changes) {
		was.push_back(image.read(c.at, c.bytes.size()));
		if (was.back().size() != c.bytes.size())
			return why = "the image could not be read", false;
	}
	size_t k = 0;
	while (k < changes.size() && image.write(changes[k].at, changes[k].bytes.data(), changes[k].bytes.size()))
		k++;
	if (k == changes.size())
		return true;
	// the one that failed may be written in part: it and those before it put back as they were
	bool back = true;
	for (size_t j = k + 1; j-- > 0;) {
		image.write(changes[j].at, was[j].data(), was[j].size());
		back = image.read(changes[j].at, was[j].size()) == was[j] && back;
	}
	if (back)
		return why = "the image could not be written", false;
	settle();
	return why = "the image could not be written, nor put back as it was: what the card now holds is listed", false;
}

// a slot whose bytes are not its entry's: the entry gone, and a new one where the slot holds a record
void MemoryCard::settle()
{
	const Machine &m = machine_of(format);
	for (const Slots &s : slots_)
		for (uint32_t n = 0; n < s.count; n++) {
			const Bytes now = image.read(s.of(n), s.size);
			const size_t i = in(s, n);
			if (now.empty() || (i != syfs::NONE && now == records_[i].data))
				continue;
			if (i != syfs::NONE)
				drop(i);
			if (now != blank(s, n))
				record(m, s.kind, s.bank, s.place, n, now.data());
		}
	for (size_t i = 0; i < entries.size(); i++) {
		uint64_t at;
		if (entries[i].kind != SYFS_TYPE_SONG || !at_of(i, at))
			continue;
		const Bytes now = image.read(at, m.song);
		if (!now.empty()) {
			records_[i].data = now;
			snprintf(entries[i].name, sizeof entries[i].name, "%s", name_of(&now[m.song_name]).c_str());
		}
	}
	resequence();
}

void MemoryCard::drop(size_t i)
{
	dead.resize(entries.size(), false);
	dead[i] = true;
	program_at(i, NO_BANK, 0);
}

size_t MemoryCard::insert(size_t parent, syfs_key kind, Bytes rec, std::string &why)
{
	const Slots *to = nullptr;
	for (const Slots &s : slots_)
		if (parent == syfs::NONE ? s.kind == kind && first_free(s) < s.count : s.bank == parent)
			to = to ? to : &s;
	if (!to)
		return why = parent == syfs::NONE ? "no bank of the card's has a free slot for it" : "not a bank of the card's to put it in", syfs::NONE;
	if (to->kind != kind)
		return why = kind == SYFS_TYPE_PROGRAM ? "a bank of combinations holds no program" : "a bank of programs holds no combination", syfs::NONE;
	const uint32_t n = first_free(*to);
	if (n == to->count)
		return why = "the bank has no free slot", syfs::NONE;
	// a record that is what the format leaves would be no record
	if (rec == blank(*to, n))
		return why = "a record the card would hold as a free slot", syfs::NONE;
	if (!commit({ { to->of(n), rec } }, why))
		return syfs::NONE;
	return record(machine_of(format), kind, to->bank, to->place, n, rec.data());
}

// A file's own bytes are one dump; a program's or combination's name is given to the record.  A file of several is
// refused, since one node is made: the file opened as an image has each to transfer
size_t MemoryCard::create(size_t parent, syfs_key type, syfs_key as, std::string_view name, uint64_t bytes, const Source &from,
	std::string &why)
{
	const bool file = type == SYFS_TYPE_FILE && (as == SYFS_AS_RAW || as == SYFS_NONE);
	if (!file && !((type == SYFS_TYPE_PROGRAM || type == SYFS_TYPE_COMBINATION) && as == SYFS_AS_SYX))
		return why = "a card takes programs and combinations as their exclusive messages", syfs::NONE;
	if (!from || !bytes || bytes > MAX_DUMP)
		return why = bytes ? "more than a dump of a program or combination" : "no dump to make it of", syfs::NONE;
	Bytes dump(static_cast<size_t>(bytes));
	if (!from(0, dump.data(), dump.size()))
		return why = "the dump could not be read", syfs::NONE;
	Bytes record;
	syfs_key kind = SYFS_NONE;
	const size_t count = dumps(machine_of(format), dump, kind, record);
	if (count > 1)
		return why = "a file of several dumps: each is copied in from the file opened as an image", syfs::NONE;
	if (!count || (!file && kind != type))
		return why = type == SYFS_TYPE_PROGRAM ? "no dump of a program of the card's machine"
			: type == SYFS_TYPE_COMBINATION ? "no dump of a combination of the card's machine"
			: "no dump of a program or combination of the card's machine", syfs::NONE;
	if (!file && !name.empty() && !name_to(name, record.data(), why))
		return syfs::NONE;
	return insert(parent, kind, std::move(record), why);
}

bool MemoryCard::remove(size_t i, std::string &why)
{
	const Slots *s = home(i);
	if (!s)
		return why = "only a program or combination is removed from a card", false;
	if (!commit({ { s->of(entries[i].number), blank(*s, entries[i].number) } }, why))
		return false;
	drop(i);
	return true;
}

bool MemoryCard::rename(size_t i, std::string_view name, std::string &why)
{
	const Slots *s = home(i);
	if (!s)
		return why = "only a program's or combination's name is kept on a card", false;
	Bytes r = records_[i].data;
	if (!name_to(name, r.data(), why))
		return false;
	if (r == blank(*s, entries[i].number))
		return why = "a record the card would hold as a free slot", false;
	if (!commit({ { s->of(entries[i].number), r } }, why))
		return false;
	records_[i].data = r;
	snprintf(entries[i].name, sizeof entries[i].name, "%s", name_of(r.data()).c_str());
	return true;
}

// what names a program moved names it where it now is; a drum program keeps its kit
bool MemoryCard::move(size_t i, size_t parent, std::string &why)
{
	const Slots *from = home(i), *to = parent == syfs::NONE ? nullptr : slots_of(parent);
	if (!from)
		return why = "only a program or combination is moved on a card", false;
	if (!to || to->kind != from->kind)
		return why = "not a bank of its kind to put it in", false;
	if (to == from)
		return true;
	const uint32_t n = first_free(*to), was = entries[i].number;
	if (n == to->count)
		return why = "the bank has no free slot", false;
	if (records_[i].data == blank(*to, n))
		return why = "a record the card would hold as a free slot there", false;
	const size_t kit = kit_of(i, from->place), other = kit_of(i, to->place);
	if (kit != other && (kit == syfs::NONE || other == syfs::NONE || records_[kit].data != records_[other].data))
		return why = "a drum program plays its bank's kit, and the other bank's of its number is another", false;
	std::vector<Change> changes { { to->of(n), records_[i].data }, { from->of(was), blank(*from, was) } };
	std::vector<std::pair<size_t, Bytes>> named;
	if (entries[i].kind == SYFS_TYPE_PROGRAM)
		named = exchanged(from->place * BANK + was, to->place * BANK + n);
	if (!follow(named, changes, why) || !commit(changes, why))
		return false;
	entries[i].parent = to->bank, entries[i].number = n;
	if (entries[i].kind == SYFS_TYPE_PROGRAM)
		program_at(i, to->place, n);
	took(named);
	return true;
}

bool MemoryCard::renumber(size_t i, int64_t number, std::string &why)
{
	const Slots *s = home(i);
	if (!s)
		return why = "only a program or combination is given another slot on a card", false;
	if (number < 0 || number >= s->count)
		return why = "no such slot in its bank", false;
	const uint32_t n = uint32_t(number), was = entries[i].number;
	if (n == was)
		return true;
	// what is in the slot, a record or a free one's bytes, goes to the one left
	const size_t other = in(*s, n);
	const Bytes there = other != syfs::NONE ? records_[other].data : blank(*s, was);
	if (records_[i].data == blank(*s, n) || (other != syfs::NONE && there == blank(*s, was)))
		return why = "a record the card would hold as a free slot there", false;
	std::vector<Change> changes { { s->of(n), records_[i].data }, { s->of(was), there } };
	std::vector<std::pair<size_t, Bytes>> named;
	if (s->kind == SYFS_TYPE_PROGRAM)
		named = exchanged(s->place * BANK + was, s->place * BANK + n);
	if (!follow(named, changes, why) || !commit(changes, why))
		return false;
	entries[i].number = n;
	if (entries[i].kind == SYFS_TYPE_PROGRAM)
		program_at(i, s->place, n);
	if (other != syfs::NONE) {
		entries[other].number = was;
		if (entries[other].kind == SYFS_TYPE_PROGRAM)
			program_at(other, s->place, was);
	}
	took(named);
	return true;
}

size_t MemoryCard::adopt(const Medium &from, size_t i, size_t parent, std::string &why, bool &taken)
{
	const auto *sounds = dynamic_cast<const Sounds *>(&from);
	taken = sounds != nullptr;
	if (!taken)
		return syfs::NONE;
	const Machine *m = nullptr;
	const Bytes *r = sounds->record_of(i, m);
	if (!r)
		return why = "only programs and combinations are copied onto a card", syfs::NONE;
	if (m->format != format)
		return why = "a record of another machine's", syfs::NONE;
	return insert(parent, from.entries[i].kind, *r, why);
}

}
