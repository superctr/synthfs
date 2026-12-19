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

//! Programs, combinations, drum kits and songs, whatever holds them.
class Sounds : public Medium {
public:
	using Medium::Medium;
	//! A combination's and a song's programs, a drum program's kit.
	std::vector<size_t> refs(size_t i) const override;
	//! A program or combination as a dump to the machine's edit buffer; what is dumped whole, whole.
	bool data_sets(size_t i, std::vector<uint8_t> &out) const override;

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
	//! An M1's global data and drum kits, 861 bytes as dumped.
	void global_m1(const uint8_t *data, const Place &p, uint8_t device, uint8_t flag);
	//! A 01/W's four drum kits, 1680 bytes as dumped.
	void drums_w01(const uint8_t *data, uint8_t device, uint8_t flag, char first = 'A');
	//! A message of a function, its own bytes before its data.
	static Bytes message(const Machine &m, uint8_t device, uint8_t function, const Bytes &before, const Bytes &data);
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
class MemoryCard final : public Sounds {
public:
	using Sounds::Sounds;
	static syfs_key probe(const Image &im);
	static std::unique_ptr<Medium> open(const Image &im, syfs_key format);
	//! The name in an M1's card's header.
	void identify() override;
	void list() override;
};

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

}
