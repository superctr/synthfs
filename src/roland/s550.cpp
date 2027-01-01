// Copyright 2026 Ian Karlsson
// The Roland S-550 / W-30 SCSI format: a directory of areas, each a floppy's patches, tones and waves; and the floppy
// itself, the S-550's, S-330's and W-30's (docs/formats.md, "S-550")
#include "roland.hpp"
#include <algorithm>
#include <iterator>

namespace syfs::roland {

namespace {

constexpr uint64_t BLOCK = 512;
constexpr uint32_t DIRECTORY = 1, DIRECTORY_END = 0x100, ENTRY = 64, COUNT_AT = 0x139;
constexpr uint32_t PARAMETER_BLOCKS = 18;
constexpr uint32_t PATCHES = 16, PATCH = 256, TONES = 32, TONES_AT = 0x1200, TONE = 128;
constexpr uint32_t SEGMENT_WORDS = 12288, BANK_SEGMENTS = 18, KEYS = 109, LAST_TONE = 31;

constexpr uint64_t FLOPPY_AREA = 126 * BLOCK, FLOPPY_MAX = 2 * 1024 * 1024;
constexpr uint32_t FUNCTION_BLOCK = 8, DISK_NAME = 0x33;

}

syfs_key S550Disk::probe(const Image &im)
{
	uint8_t s0[16];
	return im.read(0, s0, sizeof s0) && !memcmp(s0, "* ROLAND S-550 *", 16) ? SYFS_FORMAT_S550 : SYFS_NONE;
}

// four zero bytes and the system's ID
syfs_key S550Floppy::probe(const Image &im)
{
	uint8_t s0[14];
	if (im.size() > FLOPPY_MAX || !im.read(0, s0, sizeof s0) || memcmp(s0, "\0\0\0\0", 4))
		return SYFS_NONE;
	auto id = [&](const char *s) { return !memcmp(s0 + 4, s, strlen(s)); };
	if (id("S550 MT25B") || id("S500 MT25B"))
		return SYFS_FORMAT_S550;
	if (id("S330 MT25C") || id("S300 MT25C"))
		return SYFS_FORMAT_S330;
	if (id("W-30"))
		return SYFS_FORMAT_W30;
	if (id("S-50 MT25A") || id("S-51 MT25A"))
		return SYFS_FORMAT_S50;
	return SYFS_NONE;
}

namespace {

std::string text(const uint8_t *p, size_t n)
{
	std::string s;
	for (size_t i = 0; i < n; i++)
		s += p[i] >= 32 && p[i] < 127 ? char(p[i]) : ' ';
	return s;
}

bool blank(const uint8_t *p, size_t n)
{
	for (size_t i = 0; i < n; i++)
		if (p[i] != ' ' && p[i] != 0)
			return false;
	return true;
}

}

void S550Disk::list()
{
	auto s0 = image.read(0, BLOCK);
	if (s0.empty())
		return;
	label = trimmed(text(&s0[0x20], 32));
	uint64_t room = image.size() > DIRECTORY * BLOCK ? image.size() - DIRECTORY * BLOCK : 0;
	auto dir = image.read(DIRECTORY * BLOCK, size_t(std::min<uint64_t>((DIRECTORY_END - DIRECTORY) * BLOCK, room)));
	uint64_t blocks = image.size() / BLOCK;
	// the areas' count at +0x139 (big-endian, 0 none); the directory ends there or at an entry starting 0xFF
	uint32_t count = uint32_t(s0[COUNT_AT]) << 8 | s0[COUNT_AT + 1];
	if (!count)
		count = UINT32_MAX;
	for (uint32_t n = 0; n < dir.size() / ENTRY && n < count; n++) {
		const uint8_t *e = &dir[n * ENTRY];
		if (e[0] == 0xFF)
			break;
		uint32_t start = be32(e + 0x30), length = be32(e + 0x34);
		if (length < PARAMETER_BLOCKS || start + uint64_t(length) > blocks)
			continue;
		size_t ai = add(SYFS_TYPE_AREA, SYFS_FORMAT_S550, n, syfs::NONE, text(e, 32), length * BLOCK, start * BLOCK);
		tag(ai, std::to_string(e[0x39]));
		list_area(ai, start * BLOCK);
	}
}

// a floppy: the system line at +0x20, the area from block 126, its name at +0x33 of its function block; an S-50's
// is told apart only
void S550Floppy::list()
{
	auto s0 = image.read(0, BLOCK);
	if (s0.empty())
		return;
	label = trimmed(text(&s0[0x20], 31));
	label.erase(0, label.find_first_not_of(' '));
	if (format == SYFS_FORMAT_S50 || image.size() <= FLOPPY_AREA + PARAMETER_BLOCKS * BLOCK)
		return;
	uint8_t name[12];
	if (!image.read(FLOPPY_AREA + FUNCTION_BLOCK * BLOCK + DISK_NAME, name, sizeof name))
		return;
	// the label's four lines of 12 after the name: their characters in turn, the first of each line, then the second
	uint8_t turns[4 * 12];
	if (image.read(FLOPPY_AREA + FUNCTION_BLOCK * BLOCK + DISK_NAME + sizeof name, turns, sizeof turns)
		&& std::all_of(std::begin(turns), std::end(turns), [](uint8_t c) { return c >= 32 && c < 127; })) {
		std::string title;
		for (size_t line = 0; line < 4; line++) {
			std::string t;
			for (size_t c = 0; c < 12; c++)
				t += char(turns[c * 4 + line]);
			t = trimmed(t);
			if (!t.empty())
				title += (title.empty() ? "" : "\n") + t;
		}
		if (!title.empty())
			set(SYFS_PROP_TITLE, title);
	}
	size_t ai = add(SYFS_TYPE_AREA, format, 0, syfs::NONE, text(name, sizeof name), image.size() - FLOPPY_AREA, FLOPPY_AREA);
	list_area(ai, FLOPPY_AREA);
	// a system or utility disk without sounds lists none
	if (entries.size() == ai + 1) {
		entries.pop_back();
		where.pop_back();
	}
}

void S550::list_area(size_t ai, uint64_t start)
{
	auto par = image.read(start, PARAMETER_BLOCKS * BLOCK);
	if (par.empty())
		return;
	syfs_key f = entries[ai].format;
	for (uint32_t k = 0; k < PATCHES; k++)
		if (!blank(&par[k * PATCH], 12))
			add(SYFS_TYPE_PATCH, f, k, ai, text(&par[k * PATCH], 12), 0, start + k * PATCH);
	for (uint32_t k = 0; k < TONES; k++) {
		const uint8_t *t = &par[TONES_AT + k * TONE];
		if (!blank(t, 8))
			add(SYFS_TYPE_TONE, f, k, ai, text(t, 8), uint64_t(t[0x0F]) * SEGMENT_WORDS * 2, start + TONES_AT + k * TONE);
	}
}

// a patch's key maps: the first at +0x1A, the second at +0x87 where the key mode (+0x0F) is 1 to 3; a tone number a key
std::vector<size_t> S550::refs(size_t i) const
{
	const syfs::Entry &e = entries[i];
	if (e.kind != SYFS_TYPE_PATCH)
		return {};
	auto rec = image.read(where[i], PATCH);
	if (rec.empty())
		return {};
	std::vector<size_t> out;
	for (int map = 0; map < (rec[0x0F] >= 1 && rec[0x0F] <= 3 ? 2 : 1); map++)
		for (uint32_t k = 0; k < KEYS; k++) {
			uint8_t tone = rec[(map ? 0x87 : 0x1A) + k];
			if (tone > LAST_TONE)
				continue;
			size_t j = child(e.parent, SYFS_TYPE_TONE, tone);
			if (j != syfs::NONE && std::find(out.begin(), out.end(), j) == out.end())
				out.push_back(j);
		}
	return out;
}

// A patch's key: the tone its first key map gives, the map's first byte key 21
size_t S550::sample_at(size_t i, int key) const
{
	if (entries[i].kind != SYFS_TYPE_PATCH)
		return Medium::sample_at(i, key);
	uint8_t tone;
	if (key < 21 || uint32_t(key - 21) >= KEYS || !image.read(where[i] + 0x1A + uint32_t(key - 21), &tone, 1) || tone > LAST_TONE)
		return syfs::NONE;
	return child(entries[i].parent, SYFS_TYPE_TONE, tone);
}

// a tone: 30 kHz where +0x0B is 0, else 15 kHz; the original key at +0x0C; its segments at +0x0F; its start, end and
// loop point at +0x10, +0x13 and +0x16, 24-bit big-endian words from its first segment; the loop mode at +0x19
bool S550::sample(size_t i, syfs::Sample &out) const
{
	if (entries[i].kind != SYFS_TYPE_TONE)
		return false;
	uint8_t t[0x1A];
	if (!image.read(where[i], t, sizeof t))
		return false;
	out.rate = t[0x0B] ? 15000 : 30000;
	out.bits = 12;
	out.key = t[0x0C] <= 127 ? t[0x0C] : -1;
	out.frames = uint64_t(t[0x0F]) * SEGMENT_WORDS;
	out.start = be24(t + 0x10);
	out.end = be24(t + 0x13) + 1;
	out.loop_start = be24(t + 0x16);
	out.loop_end = out.end;
	out.mode = t[0x19];
	switch (out.mode) {
	case 0: out.loop = SYFS_LOOP_FORWARD; break;
	case 1: out.loop = SYFS_LOOP_ALTERNATE; break;
	case 3: out.reverse = 1; break;
	default: break;
	}
	return true;
}

// a tone's wave from word bank × 18 × 12 288 + first segment × 12 288 of its area's waves (+0x2400): 16-bit words
// on a disk, the 12-bit value in the top bits; on a floppy three bytes to two values, b0 b1 b2 giving b0 b1-high and
// b2 b1-low
size_t S550::wave(size_t i, const syfs::Sample &, uint64_t first, int16_t *out, size_t frames) const
{
	uint8_t t[0x10];
	if (!image.read(where[i], t, sizeof t))
		return 0;
	uint64_t area = where[entries[i].parent], word = (uint64_t(t[0x0D]) * BANK_SEGMENTS + t[0x0E]) * SEGMENT_WORDS + first;
	uint64_t waves = area + PARAMETER_BLOCKS * BLOCK;
	if (!packed())
		return read_words(image, waves + 2 * word, out, frames);
	size_t done = 0;
	uint8_t buf[3 * 1024];
	while (done < frames) {
		uint64_t w = word + done, pair = w / 2;
		size_t pairs = size_t(std::min<uint64_t>((w % 2 + frames - done + 1) / 2, sizeof buf / 3));
		if (waves + 3 * (pair + pairs) > image.size())
			pairs = waves + 3 * pair >= image.size() ? 0 : size_t((image.size() - waves) / 3 - pair);
		if (!pairs || !image.read(waves + 3 * pair, buf, 3 * pairs))
			break;
		for (size_t p = 0; p < pairs; p++) {
			const uint8_t *b = &buf[3 * p];
			int16_t v[2] = { int16_t(b[0] << 8 | (b[1] & 0xF0)), int16_t(b[2] << 8 | (b[1] & 0x0F) << 4) };
			for (unsigned h = (p == 0 ? w % 2 : 0); h < 2 && done < frames; h++)
				out[done++] = v[h];
		}
	}
	return done;
}

std::unique_ptr<Medium> S550Disk::open(const Image &im, syfs_key format)
{
	return std::make_unique<S550Disk>(im, format);
}

std::unique_ptr<Medium> S550Floppy::open(const Image &im, syfs_key format)
{
	return std::make_unique<S550Floppy>(im, format);
}

}
