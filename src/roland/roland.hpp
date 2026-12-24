// Copyright 2026 Ian Karlsson
//! \file roland.hpp
//! Roland: the S-700 series' and the S-550 family's disks and floppies, the wave expansion boards and cards.
#pragma once

#include "../internal.hpp"

#include <functional>
#include <map>

namespace syfs::map {
struct Map;
struct Entry;
}

namespace syfs::roland {

//! Roland's exclusive messages.
namespace syx {
//! Units from an address on, added to out as Data Sets (DT1), none running over a row of 128 addresses; or, whole, one.
void put(std::vector<uint8_t> &out, const map::Map &m, uint8_t device, uint32_t addr, const uint8_t *units, size_t n,
	bool whole = false);
//! Bytes as nibbles, the high one first.
std::vector<uint8_t> nibbles(const uint8_t *bytes, size_t n);
//! A packed record as Data Sets by a map, at the place its number has among a bank's areas; false where it is none.
//! With whole, a Data Set a block, as a machine that keeps no parameter split between two answers its requests.
bool packed(std::string_view map, std::string_view bank, uint32_t number, uint8_t device, const std::vector<uint8_t> &rec,
	std::vector<uint8_t> &out, bool whole = false);
//! An area's units, its blocks' one after another, as Data Sets at the place its number has among a bank's areas.
bool units(std::string_view map, std::string_view bank, uint32_t number, uint8_t device, const std::vector<uint8_t> &all,
	std::vector<uint8_t> &out);
}

//! What the S-700 series' disk and floppy readers share.
namespace s700 {
constexpr uint32_t SECTOR = 512, SEGMENT_BYTES = 18 * SECTOR, SEGMENT_WORDS = SEGMENT_BYTES / 2;
//! A 48-byte sample record's rate, key, points and loop; frames as stored.
void sample_of(const uint8_t *rec, uint64_t frames, syfs::Sample &out);
//! The category code a name starts with, else "".
std::string_view category(const uint8_t *name);
std::string name_of(const uint8_t *p);
//! Sector 0's line at +0x20: the system a disk was made with, a floppy's kind.
std::string system_line(const uint8_t *s0);
//! What a record in memory's form names: a performance's patches, a patch's partials, a partial's samples.
/*!
 * \return The type named, SYFS_NONE where the record names nothing.
 */
syfs_key named(syfs_key kind, const uint8_t *rec, std::vector<int32_t> &out);
//! A record as Data Sets by its format's map, at the place its number has in memory; false where there is no map.
/*!
 * rec is the record's first bytes, as many as the map's block; ext the extended record's 128 where there is one.
 */
bool data_sets(syfs_key format, syfs_key kind, uint32_t number, const std::vector<uint8_t> &rec, const uint8_t *ext,
	std::vector<uint8_t> &out);
//! An empty volume written as the machine's own format leaves it.
/*!
 * An S-760's or S-770's hard disk, an S-760's or S-770's floppy; false with why where the image's size cannot be had.
 */
bool format_s760_disk(const syfs_io &io, const char *label, std::string &why);
bool format_s770_disk(const syfs_io &io, const char *label, std::string &why);
bool format_s760_floppy(const syfs_io &io, std::string &why);
bool format_s770_floppy(const syfs_io &io, std::string &why);
}

//! An S-760's or S-770's disk: five lists of directory entries and records.
class S700Disk final : public Medium {
public:
	using Medium::Medium;
	static syfs_key probe(const Image &im);
	static std::unique_ptr<Medium> open(const Image &im, syfs_key format);
	void list() override;
	std::vector<size_t> refs(size_t i) const override;
	bool sample(size_t i, syfs::Sample &out) const override;
	size_t wave(size_t i, const syfs::Sample &s, uint64_t first, int16_t *out, size_t frames) const override;
	size_t sample_at(size_t i, int key) const override;
	//! The disk's name, apart from its label.
	void identify() override;
	//! Written by taking another S-700 disk's entries in, each with what it uses (docs/formats.md).
	bool writes() const override { return true; }
	bool names(size_t) const override { return false; }
	size_t adopt(const Medium &from, size_t i, size_t parent, std::string &why, bool &taken) override;
	bool data_sets(size_t i, std::vector<uint8_t> &out) const override;

private:
	//! An entry's index by its list and number.
	std::vector<size_t> numbered_[5];
	//! The segment table, read when a wave is first.
	mutable std::vector<uint8_t> segments_;
};

//! An S-760's, S-770's or DJ-70's floppy: one volume.
class S700Floppy final : public Medium {
public:
	using Medium::Medium;
	static syfs_key probe(const Image &im);
	static std::unique_ptr<Medium> open(const Image &im, syfs_key format);
	void list() override;
	std::vector<size_t> refs(size_t i) const override;
	bool sample(size_t i, syfs::Sample &out) const override;
	size_t wave(size_t i, const syfs::Sample &s, uint64_t first, int16_t *out, size_t frames) const override;
	size_t sample_at(size_t i, int key) const override;
	bool data_sets(size_t i, std::vector<uint8_t> &out) const override;

private:
	size_t volume_ = syfs::NONE;
	std::vector<size_t> numbered_[4];
};

//! The S-550 family's areas of patches and tones, on a disk or a floppy.
class S550 : public Medium {
public:
	using Medium::Medium;
	std::vector<size_t> refs(size_t i) const override;
	bool sample(size_t i, syfs::Sample &out) const override;
	size_t wave(size_t i, const syfs::Sample &s, uint64_t first, int16_t *out, size_t frames) const override;
	size_t sample_at(size_t i, int key) const override;

protected:
	//! An area's patches and tones, from its parameters at start.
	void list_area(size_t ai, uint64_t start);
	//! The waves three bytes to two values (a floppy's), else a 16-bit word a value.
	virtual bool packed() const { return false; }
};

//! The S-550's and W-30's SCSI format: a directory of areas.
class S550Disk final : public S550 {
public:
	using S550::S550;
	static syfs_key probe(const Image &im);
	static std::unique_ptr<Medium> open(const Image &im, syfs_key format);
	void list() override;
};

//! An S-550's, S-330's or W-30's floppy: one area (an S-50's told apart only).
class S550Floppy final : public S550 {
public:
	using S550::S550;
	static syfs_key probe(const Image &im);
	static std::unique_ptr<Medium> open(const Image &im, syfs_key format);
	void list() override;

protected:
	bool packed() const override { return true; }
};

//! A JV's DATA card, a RAM card of 32 or 64 KB: a JV-80's or JV-880's, a JV-1080's.
/*!
 * Its performances, patches and rhythm sets by name, and a JV-1080's card's own name (docs/formats.md, "Roland DATA
 * cards").
 */
class DataCard final : public Medium {
public:
	using Medium::Medium;
	static syfs_key probe(const Image &im);
	static std::unique_ptr<Medium> open(const Image &im, syfs_key format);
	//! The card's name, a JV-1080's.
	void identify() override;
	void list() override;
	//! A JV-1080's card's performance, patch or rhythm set.
	bool data_sets(size_t i, std::vector<uint8_t> &out) const override;
};

//! A machine's battery memory: its user performances, patches and rhythm sets.
class Memory final : public Medium {
public:
	using Medium::Medium;
	//! Whether an image can be a memory of the format.
	static bool fits(const syfs_io &io, syfs_key format);
	static std::unique_ptr<Medium> open(const Image &im, syfs_key format);
	void list() override;
	bool data_sets(size_t i, std::vector<uint8_t> &out) const override;

private:
	//! A JD-990's factory patches found in the program ROM after its memory, where the image has one.
	void factory();
	//! A JD-990's patch of a number as its parameters, a unit each; false without the factory patches or its node.
	bool patch(uint32_t k, std::vector<uint8_t> &units) const;
	//! A JD-990's factory patches as its ROM has them, 64 of 486 bytes; empty where the image has no ROM.
	std::vector<uint8_t> factory_;
};

class Socket;

//! An SR-JV80 board or SO-PCM1 card, or an SRX board, as dumped.
class WaveRom final : public Medium {
public:
	WaveRom(const Image &im, syfs_key format);
	~WaveRom() override;
	static syfs_key probe(const Image &im);
	static std::unique_ptr<Medium> open(const Image &im, syfs_key format);
	//! A card or a board, by its size and name.
	static syfs_key medium_of(const Image &im);
	//! The board's name, and what it was sold as where it is one of Roland's.
	void identify() override;
	void list() override;
	std::vector<size_t> refs(size_t i) const override;
	bool sample(size_t i, syfs::Sample &out) const override;
	size_t wave(size_t i, const syfs::Sample &s, uint64_t first, int16_t *out, size_t frames) const override;
	size_t sample_at(size_t i, int key) const override;
	//! An SRX bank's bank select (MSB * 128 + LSB), an SRX patch's category.
	bool number(size_t i, syfs_key key, int64_t &value) const override;
	//! A patch or rhythm set of the JV-1080's shape; an SRX board's of an XV-3080's or XV-5080's bank.
	bool data_sets(size_t i, std::vector<uint8_t> &out) const override;

private:
	void list_srjv80();
	void list_srx();
	size_t bank(std::string_view shape, std::string_view name);
	//! A wave's split as a sample entry, under the wave, its keys from the split before's top up to top.
	/*!
	 * A split of no record sounds nothing and has no entry.
	 */
	void split(size_t wave, uint32_t number, uint8_t below, uint8_t top, uint64_t record);
	//! The sample entry of the split that sounds nearest key.
	size_t nearest(size_t wave, int key) const;
	//! What a wave reads as: its sample at key 60, else its split's that sounds nearest.
	size_t at_middle_c(size_t i) const;
	uint32_t banks_ = 0;
	//! Each entry's property of the board's own, where it has one.
	std::map<size_t, std::pair<syfs_key, int64_t>> own_;
	std::unique_ptr<Socket> socket_;
	//! Each wave's splits: their top keys and sample entries (syfs::NONE where silent).
	std::map<size_t, std::vector<std::pair<uint8_t, size_t>>> splits_;
	//! The last sample decoded, whole.
	mutable size_t decoded_ = syfs::NONE;
	mutable std::vector<int16_t> frames_;
};

//! An XV's, a Fantom's, a Fantom-X's or a Fantom-S's file of its user memory (.SVD): its performances, patches, rhythm sets and the like.
class Svd final : public Medium {
public:
	using Medium::Medium;
	static syfs_key probe(const Image &im);
	static std::unique_ptr<Medium> open(const Image &im, syfs_key format);
	void list() override;
	bool data_sets(size_t i, std::vector<uint8_t> &out) const override;
};

//! An .SVD file wherever its bytes are: an image of its own, or a file of a volume.
namespace svd {
using Read = std::function<bool(uint64_t at, void *buf, size_t n)>;
struct Record {
	syfs_key kind;
	uint32_t number;
	std::string name;
	uint64_t bytes, at;  //!< Its bytes that are read, and where they start in the file.
};
//! Whose a file of a size is, SYFS_FORMAT_XV5080, _XV3080, _FANTOM or _FANTOMX; SYFS_NONE where it is none.
syfs_key is(const Read &read, uint64_t size);
//! Its records that have names, read as the format's (an XV's performances, patches and rhythm sets; a Fantom-X's
//! system too, and more): the one it is, or SYFS_FORMAT_FANTOMS for a Fantom-X's that a Fantom-S wrote.
void list(const Read &read, uint64_t size, syfs_key format, const std::function<void(const Record &)> &found);
//! A record's parameters as Data Sets, at the user place of its number.
bool data_sets(const Read &read, syfs_key format, syfs_key kind, uint32_t number, uint64_t at, std::vector<uint8_t> &out);
}

//! Whether a packed record's first eleven bytes are a name of twelve printable characters.
bool named(const uint8_t *rec, bool from_top);
//! An XV's packed record's name.
std::string xv_name(const uint8_t *rec);

//! A file of Data Sets: what they hold whole of a model's map, each area an entry.
class Syx final : public Medium {
public:
	using Medium::Medium;
	static syfs_key probe(const Image &im);
	static std::unique_ptr<Medium> open(const Image &im, syfs_key format);
	void list() override;
	std::vector<size_t> refs(size_t i) const override;
	bool data_sets(size_t i, std::vector<uint8_t> &out) const override;

private:
	//! An entry's blocks as the messages gave them, each at its address; a bank's has none.
	struct Record {
		uint8_t device = 0;
		std::vector<std::pair<uint32_t, std::vector<uint8_t>>> pieces;
	};
	const map::Map *map_ = nullptr;
	std::vector<Record> records_;
};

}
