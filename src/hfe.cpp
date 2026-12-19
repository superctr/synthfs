// Copyright 2026 Ian Karlsson
// A floppy's sectors out of an HFE file's tracks of MFM cells (docs/formats.md, "HFE")
#include "store.hpp"

#include <algorithm>
#include <cstring>
#include <map>

namespace syfs {

namespace {

constexpr uint64_t BLOCK = 512;
constexpr size_t HEADER = 26, SIDE = 256;
constexpr uint8_t ISO_MFM = 0;
// three A1 bytes with the clock left out of each: what comes before a sector's header and its data
constexpr uint64_t SYNC = 0x448944894489;
constexpr uint8_t ID_MARK = 0xFE, DATA_MARK = 0xFB, DELETED_MARK = 0xF8;
constexpr uint8_t SIZES = 6;  // codes 0 to 6, 128 bytes to 8192

uint16_t le16(const uint8_t *p) { return uint16_t(p[0] | p[1] << 8); }

// the CCITT checksum, as it stands after the three A1 bytes
constexpr uint16_t AFTER_SYNC = 0xCDB4;

struct Tables {
	uint16_t crc[256];      // the checksum of a byte
	uint8_t turned[256];    // a byte's bits the other way round
	bool in_sync[256];      // whether eight cells of the sync in a row can be these
};

constexpr Tables tables = [] {
	Tables t {};
	for (unsigned v = 0; v < 256; v++) {
		uint16_t c = uint16_t(v << 8);
		for (int k = 0; k < 8; k++) {
			c = uint16_t(c << 1 ^ (c & 0x8000 ? 0x1021 : 0));
			t.turned[v] = uint8_t(t.turned[v] | (v >> k & 1) << (7 - k));
		}
		t.crc[v] = c;
	}
	for (int k = 0; k <= 40; k++)
		t.in_sync[SYNC >> k & 0xFF] = true;
	return t;
}();

uint16_t crc(uint16_t c, uint8_t v)
{
	return uint16_t(c << 8 ^ tables.crc[c >> 8 ^ v]);
}

// one side of a track, its cells round as the disk turns
class Track {
public:
	// the first cells again after the last: as far as the header, the gap and the data of one found at the end
	explicit Track(const std::vector<uint8_t> &cells) : cells_(cells), bits_(cells.size() * 8)
	{
		for (size_t k = 0; k < ROUND; k++)
			cells_.push_back(cells_[k]);
	}
	size_t bits() const { return bits_; }
	// the cells of a byte of the file, the first on top: the file has it as the low bit
	uint8_t eight(size_t k) const { return tables.turned[cells_[k]]; }
	// the byte whose sixteen cells start at a cell: every second is data
	uint8_t byte(size_t at) const
	{
		const size_t k = at / 8;
		unsigned v = (unsigned(eight(k)) << 16 | unsigned(eight(k + 1)) << 8 | eight(k + 2)) >> (8 - at % 8) & 0x5555;
		v = (v | v >> 1) & 0x3333;
		v = (v | v >> 2) & 0x0F0F;
		return uint8_t(v | v >> 4);
	}
	// count bytes and the checksum after them; whether it holds
	bool bytes(size_t at, uint8_t mark, uint8_t *out, size_t count) const
	{
		uint16_t c = crc(AFTER_SYNC, mark);
		for (size_t k = 0; k < count + 2; k++) {
			const uint8_t v = byte(at + 16 * k);
			c = crc(c, v);
			if (k < count)
				out[k] = v;
		}
		return !c;
	}

	static constexpr size_t FARTHEST = 16 * 128;  // the cells from a header to its data at most

private:
	static constexpr size_t ROUND = 2 * (8192 + 16) + FARTHEST / 8 + 16;
	std::vector<uint8_t> cells_;
	size_t bits_;
};

struct Sector {
	uint8_t code;       // its size, 128 bytes doubled that often
	bool good;
	std::vector<uint8_t> data;
};
using Sectors = std::map<uint8_t, Sector>;  // by the number in the header

// one side of a cylinder
struct Side {
	std::vector<uint8_t> cells;
	Sectors sectors;
	bool lost = false;  // there is a sector on it whose header cannot be read
};

// Every sector whose header holds.  One with no data after it, or data whose checksum does not hold, is there and not
// good; where a number comes twice the good one is kept, and the first of two.  Data is read until it comes to four
// times what the cells can hold.  A header whose checksum does not hold, or data after another sector's with no header of
// its own, tells of one that is lost
void decode(Side &side)
{
	if (side.cells.empty())
		return;
	const Track t(side.cells);
	Sectors &out = side.sectors;
	uint64_t last = 0;
	Sector *open = nullptr;
	size_t opened = 0, left = 2 * side.cells.size();
	bool headed = true;
	for (size_t at = 0; at < t.bits() + 48 + t.FARTHEST; at++) {
		if (at % 8 == 0) {
			// a sync that ends in this byte has the whole of the one before in it
			const bool none = !tables.in_sync[last & 0xFF];
			last = last << 8 | t.eight(at / 8);
			if (none) {
				at += 7;
				continue;
			}
		}
		if ((last >> (7 - at % 8) & 0xFFFFFFFFFFFF) != SYNC || at < 47)
			continue;
		const size_t mark_at = at + 1;
		const uint8_t mark = t.byte(mark_at);
		if (mark == ID_MARK && at < t.bits() + 48) {
			uint8_t h[4];
			open = nullptr;
			headed = t.bytes(mark_at + 16, mark, h, sizeof h);
			side.lost = side.lost || !headed;
			if (headed && h[3] <= SIZES) {
				auto [s, added] = out.try_emplace(h[2], Sector { h[3], false, {} });
				if (added || (!s->second.good && s->second.code == h[3]))
					open = &s->second, opened = at;
			}
		} else if (mark == DATA_MARK || mark == DELETED_MARK) {
			side.lost = side.lost || (!headed && at < t.bits());
			headed = false;
			const size_t size = open ? size_t(128) << open->code : 0;
			if (open && at - opened <= t.FARTHEST && size <= left) {
				left -= size;
				open->data.resize(size);
				open->good = t.bytes(mark_at + 16, mark, open->data.data(), open->data.size());
			}
			open = nullptr;
		}
	}
}

// a track's numbers and sizes: the first number, the last, the size code; the same on most of a disk
struct Shape {
	uint8_t first, last, code;
	auto operator<=>(const Shape &) const = default;
	// a sector of these on a track
	const Sector *of(const Sectors &t, uint8_t number) const
	{
		const auto s = t.find(number);
		return number >= first && number <= last && s != t.end() && s->second.code == code ? &s->second : nullptr;
	}
};

Shape shape_of(const Sectors &t)
{
	return { t.begin()->first, t.rbegin()->first, t.begin()->second.code };
}

// Whether a track that is not of the disk's shape is of the disk all the same: it has a sector that fits, the others not
// readable, or headers of which none is.  Where nothing on it is lost and its numbers run on from the disk's first,
// another format left it
bool damaged(const Side &side, const Shape &disk)
{
	const Sectors &t = side.sectors;
	if (t.empty())
		return side.lost;
	const bool fits = std::any_of(t.begin(), t.end(), [&](const auto &s) { return disk.of(t, s.first); });
	return fits && (side.lost || t.begin()->first > disk.first || size_t(t.rbegin()->first - t.begin()->first) + 1 != t.size());
}

}

std::shared_ptr<const Store> Hfe::over(const std::shared_ptr<const Store> &under, std::string &why)
{
	uint8_t h[HEADER];
	if (!under->read(0, h, sizeof h) || (memcmp(h, "HXCPICFE", 8) && memcmp(h, "HXCHFEV3", 8)))
		return nullptr;
	const unsigned cylinders = h[9], sides = h[10];
	const uint64_t list = le16(h + 18) * BLOCK;
	if (h[2] != 'C' || h[3] != 'P' || h[8]) {
		why = "an HFE file of a version other than 1";
		return nullptr;
	}
	if (h[11] != ISO_MFM) {
		why = "an HFE file whose tracks are not IBM MFM";
		return nullptr;
	}
	if (!cylinders || !sides || sides > 2) {
		why = "an HFE file with no tracks";
		return nullptr;
	}
	// a track as the list has it, by its place and its length: cylinders may share one
	struct Cylinder {
		Side side[2];
		bool cut = false;  // the file ends before it does
	};
	std::map<std::pair<uint64_t, size_t>, Cylinder> read;
	static const Cylinder gone { {}, true };
	std::vector<const Cylinder *> tracks(cylinders, &gone);
	struct Found {
		unsigned tracks = 0;
		size_t longest = 0;  // the most cells of one, in bytes
	};
	std::map<Shape, Found> shapes;
	for (const Cylinder *&track : tracks) {
		uint8_t e[4];
		if (!under->read(list + 4 * uint64_t(&track - tracks.data()), e, sizeof e))
			break;
		// the two sides by turns, 256 bytes of each, the last of each shorter
		const uint64_t at = le16(e) * BLOCK;
		const size_t length = le16(e + 2) / 2;
		const auto [found, added] = read.try_emplace({ at, length });
		Cylinder &c = found->second;
		track = &c;
		for (size_t done = 0; added && done < length; done += SIDE) {
			const size_t n = std::min(SIDE, length - done);
			uint8_t part[SIDE];
			for (unsigned s = 0; s < sides; s++)
				if (under->read(at + 2 * done + s * SIDE, part, n))
					c.side[s].cells.insert(c.side[s].cells.end(), part, part + n);
				else
					c.cut = c.cut || done + n < length;
		}
		for (Side &side : c.side) {
			if (added)
				decode(side);
			if (side.sectors.empty())
				continue;
			Found &f = shapes[shape_of(side.sectors)];
			f.tracks++;
			f.longest = std::max(f.longest, side.cells.size());
		}
	}
	if (shapes.empty()) {
		why = "an HFE file with no sectors";
		return nullptr;
	}
	const auto &[shape, most] = *std::max_element(shapes.begin(), shapes.end(),
		[](const auto &a, const auto &b) { return a.second.tracks < b.second.tracks; });
	const uint32_t per_track = uint32_t(shape.last - shape.first + 1);
	// a byte is sixteen cells
	if ((size_t(per_track) << shape.code) * 128 > most.longest / 2) {
		why = "an HFE file whose tracks cannot hold the sectors they number";
		return nullptr;
	}
	// The disk ends with the last cylinder that is like the most, or would be were it whole: what is left of another
	// format past it is not its
	auto whole = [&](const Side &side) { return !side.sectors.empty() && shape_of(side.sectors) == shape; };
	const unsigned faces = std::any_of(tracks.begin(), tracks.end(), [&](const Cylinder *c) { return whole(c->side[1]); }) ? 2 : 1;
	uint32_t used = 0;
	for (uint32_t k = 0; k < cylinders; k++)
		for (unsigned s = 0; s < faces; s++)
			if (const Side &side = tracks[k]->side[s]; whole(side) || damaged(side, shape) || tracks[k]->cut)
				used = k + 1;
	std::shared_ptr<Hfe> disk(new Hfe);
	disk->sector_ = uint32_t(128) << shape.code;
	const uint32_t total = used * faces * per_track;
	disk->data_.assign(size_t(total) * disk->sector_, 0);
	disk->good_.assign(total, false);
	for (uint32_t k = 0; k < total; k++) {
		const uint32_t track = k / per_track;
		const Sector *s = shape.of(tracks[track / faces]->side[track % faces].sectors, uint8_t(shape.first + k % per_track));
		if (!s || !s->good)
			continue;
		disk->good_[k] = true;
		std::copy(s->data.begin(), s->data.end(), disk->data_.begin() + ptrdiff_t(size_t(k) * disk->sector_));
	}
	return disk;
}

bool Hfe::read(uint64_t offset, void *buf, size_t n) const
{
	if (offset > data_.size() || n > data_.size() - offset)
		return false;
	if (n)
		for (uint64_t k = offset / sector_; k <= (offset + n - 1) / sector_; k++)
			if (!good_[size_t(k)])
				return false;
	std::copy_n(data_.begin() + ptrdiff_t(offset), n, static_cast<uint8_t *>(buf));
	return true;
}

}
