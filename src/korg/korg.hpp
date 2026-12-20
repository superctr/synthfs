// Copyright 2026 Ian Karlsson
//! \file korg.hpp
//! Korg: the M1's and the 01/W's PCM cards, exclusive messages, memory cards and battery memories, the 01/W's floppies.
#pragma once

#include "../internal.hpp"

namespace syfs::korg {

using Bytes = std::vector<uint8_t>;

//! An M1's or a 01/W's PCM card: multisounds with a sample for each zone of keys, and drum sounds.
class PcmCard final : public Medium {
public:
	using Medium::Medium;
	static syfs_key probe(const Image &im);
	static std::unique_ptr<Medium> open(const Image &im, syfs_key format);
	//! The name in the card's header.
	void identify() override;
	void list() override;
	std::vector<size_t> refs(size_t i) const override;
	bool sample(size_t i, syfs::Sample &out) const override;
	size_t wave(size_t i, const syfs::Sample &s, uint64_t first, int16_t *out, size_t frames) const override;
	size_t sample_at(size_t i, int key) const override;

private:
	//! What a sample or drum sound plays: words of the card, and its zone's key and tune.
	struct Voice {
		uint32_t start = 0, loop = 0, end = 0;
		uint8_t flags = 0;
		int key = -1, cents = 0;
		uint8_t top = 127;
	};
	//! Reads n bytes of the card's tables from byte at; false where any is missing.
	bool head(uint64_t at, uint8_t *out, size_t n) const;
	//! The wave record of a number, moved on by words; false where it is none or lies outside the card.
	bool voice(uint32_t number, uint32_t moved, Voice &out) const;
	uint8_t mask_ = 0;          //!< Every byte's, XORed (an M1's).
	uint64_t waves_at_ = 0;
	uint32_t waves_ = 0;
	std::vector<Voice> voices_;  //!< Beside entries; a multisound's is empty.
};

//! How a machine keeps its records, the same in its messages, cards and memory.
struct Machine {
	syfs_key format;
	uint8_t id;                  //!< In an exclusive message.
	uint32_t program, combination, song;  //!< A record's bytes.
	uint32_t timbres;            //!< A combination's first timbre; eight of eleven bytes.
	uint32_t song_name, song_status, song_track, song_step, song_tracks;
	uint32_t banks, kits, kit;   //!< Banks of 100 a machine has within it, drum kits a bank, a kit's bytes in a message.
	uint32_t control, step;      //!< The songs' and patterns' control data; the bytes a unit of sequence data counts.
};
const Machine &machine_of(syfs_key format);

//! A 01/W's records as it keeps them itself: a bank of 32 KB, alike in its memory, its cards and on its disks.
namespace w01 {
inline constexpr char KEY[] = "KORG!";                    //!< At the start of a bank, but of a disk's second.
inline constexpr char SYSTEM[] = "X-011 1990";             //!< After the key and a byte.
inline constexpr uint32_t BANK = 0x8000, COUNT = 100;       //!< A bank's bytes; its programs and its combinations.
inline constexpr uint32_t KITS_AT = 0x34, KIT = 60 * 22, COMBINATIONS_AT = 0xA84, PROGRAMS_AT = 0x3C84;
inline constexpr uint32_t STEPS_AT = 0x10, CONTROL_AT = 0x7270;  //!< A sequencer memory's.
//! What tells whether count bytes of a bank (0 or 1) from at were read.
using There = std::function<bool(uint32_t bank, uint32_t at, uint32_t count)>;
//! The global data of the first bank, as dumped.
Bytes global(const uint8_t *bank);
//! A bank's two drum kits, as dumped.
Bytes kits(const uint8_t *bank);
//! Whether a name is one the machine's panel can write, seen at all.
bool named(const uint8_t *p);
//! Whether a name is of the machine's characters, if only blanks: where nothing was saved a byte has its top bit set.
bool written(const uint8_t *p);
//! The bytes of steps the songs' control data says there are; false where its addresses are not in order.
bool steps(const uint8_t *control, uint32_t &bytes);
}

//! An M1's memory card's records.
namespace m1 {
inline constexpr uint32_t CARD = 0x8000, KEYS = 30;        //!< A card's bytes; a drum kit's keys.
inline constexpr uint32_t GLOBAL_AT = 0x10, SCALE_AT = 0x1A, KITS_AT = 0x29, KEY = 10, COMBINATIONS_AT = 0x4D9;
inline constexpr uint32_t CONTROL_AT = 0x7A0E, STEPS_AT = 0x3900, STEPS_ONLY_AT = 0x10, STEPS_END = 0x7A0E;
//! What a card was formatted as, its header's fifth byte.
enum : uint8_t { SOUNDS = 0x10, SOUNDS_AND_SONGS = 0x11, SONGS_ONLY = 0x12 };
//! Where a card's songs' steps start and their bytes, by its control data; false where they do not lie whole on it.
bool steps(const Bytes &card, uint32_t &at, uint32_t &size);
}

//! Programs, combinations, drum kits and songs, whatever holds them.
class Sounds : public Medium {
public:
	using Medium::Medium;
	//! A combination's and a song's programs, a drum program's kit.
	std::vector<size_t> refs(size_t i) const override;
	//! A program or combination as a dump to the machine's edit buffer; what is dumped whole, whole.
	bool data_sets(size_t i, std::vector<uint8_t> &out) const override;
	//! Entry i's record as its machine dumps it, with the machine; null where it is no program or combination.
	const Bytes *record_of(size_t i, const Machine *&m) const;
	//! The dumps of a machine's programs and combinations to its edit buffer in bytes: their count, the first's kind and record.
	static size_t dumps(const Machine &m, const Bytes &bytes, syfs_key &kind, Bytes &out);

protected:
	//! The banks of a machine's: within it, and where a program's number at or above 100 is.
	struct Place {
		const char *tag;
		uint32_t bank;           //!< 0 or 1: the hundred of a program's number.
	};
	enum { NO_BANK = 2 };

	size_t bank(const Machine &m, std::string_view name, std::string_view tag);
	//! count records of a kind one after another, under a bank of their own; those not there are left out.
	void records(const Machine &m, syfs_key kind, const Place &p, const uint8_t *data, uint32_t count, uint8_t device = 0x30,
		const std::function<bool(uint32_t)> &there = {});
	//! Drum kits of size bytes each; the bank.  A 01/W's are named by the letters of their banks from first.
	size_t kits(const Machine &m, const Place &p, const uint8_t *data, uint32_t count, uint32_t size, char first = 'A');
	//! A 01/W's two banks, A and B, with their drum kits and global data.
	/*!
	 * A record whose name is not written is left out.
	 * \return The messages that fill a machine with them, or none where any of it was not read or left out.
	 */
	Bytes w01_banks(const Bytes &a, const Bytes &b, const w01::There &there = {});
	//! A 01/W's songs from the control data as the machine keeps it, and the steps, which read gives n of.
	/*!
	 * \return The dump of them, which the bank reads as, or none where the steps cannot be read.
	 */
	Bytes w01_songs(const uint8_t *control, const std::function<bool(uint8_t *to, size_t n)> &read);
	//! All of a machine's dump, steps bytes of it the sequence's; control data and steps may be left out.
	void all_data(const Machine &m, const Bytes &d, uint32_t count, size_t steps, uint8_t device, uint8_t flag);
	//! The ten songs from their control data, as a bank that reads as the whole sequence dump where data is given.
	size_t songs(const Machine &m, const uint8_t *control, const uint8_t *data, size_t size, uint8_t device, uint8_t flag);
	//! The dump of the songs' control data and size bytes of steps.
	static Bytes sequence_dump(const Machine &m, const uint8_t *control, const uint8_t *data, size_t size, uint8_t device, uint8_t flag);
	//! An M1's global data and drum kits, 861 bytes as dumped.
	void global_m1(const uint8_t *data, const Place &p, uint8_t device, uint8_t flag);
	//! A 01/W's four drum kits, 1680 bytes as dumped.
	void drums_w01(const uint8_t *data, uint8_t device, uint8_t flag, char first = 'A');
	//! A message of a function, its own bytes before its data.
	static Bytes message(const Machine &m, uint8_t device, uint8_t function, const Bytes &before, const Bytes &data);
	//! A program or combination of a bank (parent), its number there; bank the hundred its number is in, where it has one.
	size_t record(const Machine &m, syfs_key kind, size_t parent, uint32_t bank, uint32_t number, const uint8_t *data,
		uint8_t device = 0x30);
	//! The bytes of record i that name a program by its number: a combination's timbres' that play, a song's tracks'.
	std::vector<uint32_t> program_bytes(size_t i) const;
	//! The kit drum program i plays where it is in a bank (0 or 1); syfs::NONE where it is no drum program or that has none.
	size_t kit_of(size_t i, uint32_t bank) const;
	//! Program i is now the number of a bank, NO_BANK: none.
	void program_at(size_t i, uint32_t bank, uint32_t number);
	//! An entry that is no record, under the current one; message is what it reads as.
	size_t place(const Machine &m, syfs_key kind, uint32_t number, std::string_view name, uint64_t bytes, uint8_t device, const Bytes &message);

	//! Beside entries: the record, the device its message had, or the message whole.
	struct Record {
		const Machine *machine = nullptr;
		Bytes data;
		uint8_t device = 0x30;
		Bytes message;
		uint32_t scope = 0;      //!< The file of a disk it is in: programs are related within it.
	};
	std::vector<Record> records_;
	bool card_songs_ = false;    //!< The songs' program numbers do not say whose.
	//! The next banks are under an entry, numbered anew, and related among themselves as its number's.
	void under(size_t parent, uint32_t scope) { under_ = parent, scope_ = scope, banks_ = 0; }

private:
	size_t under_ = syfs::NONE;
	uint32_t scope_ = 0;
	uint32_t banks_ = 0;
	//! By machine, scope, bank and number: the last listed.
	std::vector<std::pair<uint32_t, size_t>> programs_, kits_;
	static uint32_t key(const Machine &m, uint32_t scope, uint32_t bank, uint32_t number)
	{
		return uint32_t(m.id) << 24 | scope << 16 | bank << 8 | number;
	}
	static size_t find(const std::vector<std::pair<uint32_t, size_t>> &v, uint32_t key);
};

//! A file of an M1's or a 01/W's exclusive messages, as they are or in a Standard MIDI File.
class Syx final : public Sounds {
public:
	using Sounds::Sounds;
	static syfs_key probe(const Image &im);
	static std::unique_ptr<Medium> open(const Image &im, syfs_key format);
	void list() override;
};

//! An M1's memory card of 32 KB, a 01/W's of 32 or 64.
/*!
 * Its programs and combinations are written in their slots, a bank's slots each one entry or free.  Each change is
 * written whole or put back; where it cannot be put back the entries are read again from the card as it is.  The
 * records that name a program by its number (a combination's timbres, an M1's song's tracks) follow it to another
 * slot.
 */
class MemoryCard final : public Sounds {
public:
	using Sounds::Sounds;
	static syfs_key probe(const Image &im);
	static std::unique_ptr<Medium> open(const Image &im, syfs_key format);
	//! The name in an M1's card's header.
	void identify() override;
	void list() override;
	bool writes() const override { return true; }
	//! A program or combination of the card's own.
	bool names(size_t i) const override { return home(i) != nullptr; }
	bool numbers(size_t i) const override { return home(i) != nullptr; }
	bool slots() const override { return true; }
	//! A program or combination of its dump, a file's or a node's own (SYFS_AS_SYX), in a bank's first free slot.
	size_t create(size_t parent, syfs_key type, syfs_key as, std::string_view name, uint64_t bytes, const Source &from,
		std::string &why) override;
	//! The slot left free, as the card's format leaves it.
	bool remove(size_t i, std::string &why) override;
	bool rename(size_t i, std::string_view name, std::string &why) override;
	//! Into another bank's first free slot.
	bool move(size_t i, size_t parent, std::string &why) override;
	//! Into another slot of its bank, exchanged with what is in it.
	bool renumber(size_t i, int64_t number, std::string &why) override;
	//! A program or combination of the card's machine's, from any of its media.
	size_t adopt(const Medium &from, size_t i, size_t parent, std::string &why, bool &taken) override;

private:
	//! A bank of records: the slots from at, count of size bytes; place the hundred of a program's number.
	struct Slots {
		size_t bank;
		syfs_key kind;
		uint64_t at;
		uint32_t count, size, place;
		uint64_t of(uint32_t n) const { return at + uint64_t(n) * size; }
	};
	//! Bytes to write at a place of the card.
	struct Change {
		uint64_t at;
		Bytes bytes;
	};
	std::vector<Slots> slots_;
	size_t songs_ = syfs::NONE;  //!< The bank of an M1's card's songs.
	//! The bank entry b's slots, or null.
	const Slots *slots_of(size_t b) const;
	//! The slots entry i is in, a program or combination of the card's own; null for any other.
	const Slots *home(size_t i) const;
	//! What the format leaves in slot n.
	Bytes blank(const Slots &s, uint32_t n) const;
	//! Whether slot n holds nothing.
	bool vacant(const Slots &s, uint32_t n) const;
	//! The first free slot, or count.
	uint32_t first_free(const Slots &s) const;
	//! The entry in slot n, or syfs::NONE.
	size_t in(const Slots &s, uint32_t n) const;
	//! Where entry i's record lies on the card; false where it is none that is written there.
	bool at_of(size_t i, uint64_t &at) const;
	//! The records that name program a or b by its number, the two exchanged in them: what each becomes.
	std::vector<std::pair<size_t, Bytes>> exchanged(uint32_t a, uint32_t b) const;
	//! The records exchanged's changes added; false with why where one would read as a free slot.
	bool follow(const std::vector<std::pair<size_t, Bytes>> &records, std::vector<Change> &changes, std::string &why) const;
	//! The records exchanged taken as the entries' own, and the songs' dump made again where a song is one.
	void took(const std::vector<std::pair<size_t, Bytes>> &records);
	//! The songs' bank's dump made again from the card.
	void resequence();
	//! The changes written in order; where one fails, all put back, and what is not read again into the entries.
	bool commit(const std::vector<Change> &changes, std::string &why);
	//! The entries made to agree with the card as it is.
	void settle();
	//! Entry i gone from its slot.
	void drop(size_t i);
	//! A record of a kind put in a bank (syfs::NONE: the first of the kind with a free slot); the new entry.
	size_t insert(size_t parent, syfs_key kind, Bytes rec, std::string &why);
};

//! Writes a memory card as an M1 (32 KB) or a 01/W (32 or 64 KB) formats one from a memory it has never stored to.
/*!
 * options: ended by SYFS_NONE, or null: a layout, SYFS_LAYOUT_SOUNDS, or on an M1's SYFS_LAYOUT_SOUNDS_AND_SONGS or
 * SYFS_LAYOUT_SONGS.
 */
bool format_card(const syfs_io &io, syfs_key format, const syfs_key *options, std::string &why);

//! A floppy of the 01/W's own format: two files, each with the machine's banks, its songs, and MIDI data.
class Floppy final : public Sounds {
public:
	using Sounds::Sounds;
	static syfs_key probe(const Image &im);
	static std::unique_ptr<Medium> open(const Image &im, syfs_key format);
	void list() override;
	uint64_t raw_size(size_t i) const override;
	bool raw(size_t i, uint64_t offset, void *buf, size_t n) const override;

private:
	struct Directory;
	//! The MIDI data of the files that have some, by entry.
	std::vector<std::pair<size_t, Bytes>> midi_;
};

//! A 01/W's sounds as its dump of all data has them, unpacked and without the songs: a .01w file.
class AllData final : public Sounds {
public:
	using Sounds::Sounds;
	static syfs_key probe(const Image &im);
	static std::unique_ptr<Medium> open(const Image &im, syfs_key format);
	void list() override;
};

//! The battery memory of an M1 or a 01/W, 64 KB; or the 01/W's sequencer's, 32 KB or 64 with every second byte its.
class Memory final : public Sounds {
public:
	using Sounds::Sounds;
	//! Told by what is in it, where the machine has written it.
	static syfs_key probe(const Image &im);
	//! Whether an image can be a memory of the format.
	static bool fits(const Image &im, syfs_key format);
	static std::unique_ptr<Medium> open(const Image &im, syfs_key format);
	void list() override;
};

//! Ten characters of the machines' set, UTF-8.
std::string name_of(const uint8_t *p);
//! A name of UTF-8 as ten characters of the machines' set, blanks after it; false with why where it has others or more.
bool name_to(std::string_view name, uint8_t *out, std::string &why);

}
