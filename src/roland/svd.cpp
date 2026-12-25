// Copyright 2026 Ian Karlsson
// An XV's, a Fantom's or a Fantom-X's .SVD file: its user memory as it saves it to a card or a disk (docs/formats.md,
// "XV-5080, XV-3080 and Fantom files", "Fantom-X files")
#include "roland.hpp"

#include "../maps.hpp"

namespace syfs::roland {

namespace {

constexpr uint64_t MAX_SIZE = 16 * 1024 * 1024;
constexpr uint32_t HEAD = 16, ENTRY = 16;
struct Chunk {
	const char *tag, *model;
	syfs_key kind;
	uint32_t size;       // a record's bytes that are read, from its start
	uint32_t more_at, more;  // and those further on that follow them in the packed record
	const char *bank;
	bool nameless;  // a record the file gives no name: listed under the bank's
};
struct Whose {
	syfs_key format;
	const char *map;
	// its records' names read by the map, from the bits of their first blocks, and a block a Data Set (the machine takes
	// no parameter split between two); else 12 characters first, and Data Sets within rows of 128
	bool by_map;
	Chunk chunks[9];
};
constexpr char XV[] = "XV88", FANTOM[] = "NEXY", FANTOMX[] = "FANS", MC909[] = "GPRO";
constexpr uint32_t XV3080_PATCH = 574;
// a Fantom's patch is in an XV-5080's 938 bytes, its tones' 574 and then the split keys' place, with its controller's
// 18 after
constexpr Whose files[] = {
	{ SYFS_FORMAT_XV5080, "xv5080", false, { { "PRFa", XV, SYFS_TYPE_PERFORMANCE, 926, 0, 0, "User Performance" },
		{ "PATa", XV, SYFS_TYPE_PATCH, 574, 0, 0, "User Patch" }, { "RHYa", XV, SYFS_TYPE_RHYTHM_SET, 10808, 0, 0, "User Rhythm" } } },
	{ SYFS_FORMAT_XV3080, "xv3080", false, { { "PRFa", XV, SYFS_TYPE_PERFORMANCE, 926, 0, 0, "User Performance" },
		{ "PATa", XV, SYFS_TYPE_PATCH, 574, 0, 0, "User Patch" }, { "RHYa", XV, SYFS_TYPE_RHYTHM_SET, 10808, 0, 0, "User Rhythm" } } },
	{ SYFS_FORMAT_FANTOM, "fantom", false, { { "PRFa", FANTOM, SYFS_TYPE_PERFORMANCE, 1126, 0, 0, "User Performance" },
		{ "MLTa", FANTOM, SYFS_TYPE_MULTI, 954, 0, 0, "User Multitimbre" },
		{ "PATa", XV, SYFS_TYPE_PATCH, 574, 938, 18, "User Patch" }, { "RHYa", XV, SYFS_TYPE_RHYTHM_SET, 10824, 0, 0, "User Rhythm" } } },
	// the Fantom-X6/X7/X8's and the XR's, alike: every record its map's blocks packed, by the keyboards' map, whose
	// blocks hold all the file does
	{ SYFS_FORMAT_FANTOMX, "fantomx", true, { { "PRFa", FANTOMX, SYFS_TYPE_PERFORMANCE, 1220, 0, 0, "User Performance" },
		{ "PATa", FANTOMX, SYFS_TYPE_PATCH, 646, 0, 0, "User Patch" },
		{ "RHYa", FANTOMX, SYFS_TYPE_RHYTHM_SET, 10912, 0, 0, "User Rhythm" },
		{ "ARPa", FANTOMX, SYFS_TYPE_ARPEGGIO, 543, 0, 0, "User Arpeggio" },
		{ "CHDa", FANTOMX, SYFS_TYPE_CHORD_FORM, 30, 0, 0, "User Chord" },
		{ "PGPa", FANTOMX, SYFS_TYPE_RHYTHM_GROUP, 77, 0, 0, "User Rhythm Group" },
		{ "PTNa", FANTOMX, SYFS_TYPE_RHYTHM_PATTERN, 543, 0, 0, "User Rhythm Pattern" },
		{ "MLSa", FANTOMX, SYFS_TYPE_MULTISAMPLE, 779, 0, 0, "User Multisample" },
		{ "SYSa", FANTOMX, SYFS_TYPE_SYSTEM, 96, 0, 0, "System" } } },
	// the MC-909's: no map is kept, so its records are listed, a patch's and a rhythm set's by their names, and not
	// read as Data Sets
	{ SYFS_FORMAT_MC909, nullptr, false, { { "PATa", MC909, SYFS_TYPE_PATCH, 598, 0, 0, "User Patch" },
		{ "RHYa", MC909, SYFS_TYPE_RHYTHM_SET, 2112, 0, 0, "User Rhythm" },
		{ "SYSa", MC909, SYFS_TYPE_SYSTEM, 246, 0, 0, "System", true },
		{ "ARPa", MC909, SYFS_TYPE_ARPEGGIO, 529, 0, 0, "User Arpeggio", true },
		{ "CHDa", MC909, SYFS_TYPE_CHORD_FORM, 16, 0, 0, "User Chord", true } } },
};
const Whose *whose(syfs_key format)
{
	for (const Whose &w : files)
		if (w.format == format)
			return &w;
	return nullptr;
}

// a record's name as the map has it: its area's first block's, unpacked; the bank's name where that block has none.
// false where the record does not unpack or its name is not printable
bool name_by_map(const svd::Read &read, const Whose &w, const Chunk &c, uint32_t number, uint64_t at, std::string &out)
{
	const map::Map *m = map::find(w.map);
	const map::Area *a = m ? m->area(c.bank, number) : nullptr;
	std::vector<uint8_t> rec(c.size);
	std::vector<std::vector<uint8_t>> units;
	if (!a || !read(at, rec.data(), rec.size()) || !map::unpack(*m, *a, rec.data(), rec.size(), units))
		return false;
	const map::Block &b = m->blocks[m->entries[a->first].block];
	if (!b.name_size) {
		out = c.bank;
		return true;
	}
	out.clear();
	for (uint32_t ch = 0; ch < b.name_size; ch++) {
		unsigned v = 0;
		for (uint32_t u = 0; u < b.name_units; u++)
			v = v << b.params[0].bits | units[0][b.name_at + ch * b.name_units + u];
		if (v < 32 || v >= 127)
			return false;
		out += char(v);
	}
	return true;
}

// an XV's record's name: twelve characters of seven bits from its first byte's top
bool xv_named(const svd::Read &read, uint64_t at, std::string &out)
{
	uint8_t name[11];
	if (!read(at, name, sizeof name) || !named(name, true))
		return false;
	out = xv_name(name);
	return true;
}

uint32_t be(const uint8_t *p, int n)
{
	uint32_t v = 0;
	for (int k = 0; k < n; k++)
		v = v << 8 | p[k];
	return v;
}

}

namespace svd {

// the length of its head less two, "SVD1", ten bytes, then an entry for each chunk: a tag, the model, the chunk's
// place and size.  A Fantom's first chunk is of its own model.  The two XVs' files are alike but for a patch's
// record: an XV-5080's keeps 938 bytes of it, an XV-3080's the 574 that are read
syfs_key is(const Read &read, uint64_t size)
{
	uint8_t h[HEAD + ENTRY];
	if (size < sizeof h || size > MAX_SIZE || !read(0, h, sizeof h) || memcmp(h + 2, "SVD1", 4))
		return SYFS_NONE;
	if (!memcmp(h + HEAD + 4, FANTOM, 4))
		return SYFS_FORMAT_FANTOM;
	if (!memcmp(h + HEAD + 4, FANTOMX, 4))
		return SYFS_FORMAT_FANTOMX;
	if (!memcmp(h + HEAD + 4, MC909, 4))
		return SYFS_FORMAT_MC909;
	if (memcmp(h + HEAD + 4, XV, 4))
		return SYFS_NONE;
	const uint32_t count = (be(h, 2) + 2 - HEAD) / ENTRY;
	for (uint32_t n = 0; n < count && n < 64; n++) {
		uint8_t e[ENTRY], head[HEAD];
		if (HEAD + uint64_t(n + 1) * ENTRY > size || !read(HEAD + uint64_t(n) * ENTRY, e, sizeof e) || memcmp(e, "PATa", 4))
			continue;
		const uint64_t at = be(e + 8, 4);
		if (at + sizeof head <= size && read(at, head, sizeof head) && be(head + 4, 4) == XV3080_PATCH)
			return SYFS_FORMAT_XV3080;
	}
	return SYFS_FORMAT_XV5080;
}

// a chunk: a count, a record's size and the head's own length (longs), then the records
void list(const Read &read, uint64_t size, const std::function<void(const Record &)> &found)
{
	uint8_t h[HEAD];
	const Whose *w = whose(is(read, size));
	if (!w || !read(0, h, sizeof h))
		return;
	const uint32_t count = (be(h, 2) + 2 - HEAD) / ENTRY;
	for (uint32_t n = 0; n < count && n < 64; n++) {
		uint8_t e[ENTRY], head[HEAD];
		if (HEAD + uint64_t(n + 1) * ENTRY > size || !read(HEAD + uint64_t(n) * ENTRY, e, sizeof e))
			continue;
		const uint64_t at = be(e + 8, 4);
		for (const Chunk &c : w->chunks) {
			if (!c.tag || memcmp(e, c.tag, 4) || memcmp(e + 4, c.model, 4) || at + sizeof head > size || !read(at, head, sizeof head))
				continue;
			const uint32_t records = be(head, 4), stride = be(head + 4, 4), first = be(head + 8, 4);
			if (stride < c.size || stride < c.more_at + c.more)
				continue;
			for (uint32_t k = 0; k < records; k++) {
				const uint64_t r = at + first + uint64_t(k) * stride;
				if (r + stride > size)
					break;
				std::string name;
				if (c.nameless)
					found({ c.kind, k, std::string(c.bank) + " " + std::to_string(k + 1), c.size + c.more, r });
				else if (w->by_map ? name_by_map(read, *w, c, k, r, name) : xv_named(read, r, name))
					found({ c.kind, k, name, c.size + c.more, r });
			}
		}
	}
}

bool data_sets(const Read &read, syfs_key format, syfs_key kind, uint32_t number, uint64_t at, std::vector<uint8_t> &out)
{
	const Whose *w = whose(format);
	if (!w || !w->map)
		return false;
	for (const Chunk &c : w->chunks)
		if (c.tag && c.kind == kind) {
			std::vector<uint8_t> rec(c.size + c.more);
			return read(at, rec.data(), c.size) && (!c.more || read(at + c.more_at, &rec[c.size], c.more))
				&& syx::packed(w->map, c.bank, number, 0x10, rec, out, w->by_map);
		}
	return false;
}

}

syfs_key Svd::probe(const Image &im)
{
	return svd::is([&](uint64_t at, void *buf, size_t n) { return im.read(at, buf, n); }, im.size());
}

void Svd::list()
{
	svd::list([&](uint64_t at, void *buf, size_t n) { return image.read(at, buf, n); }, image.size(),
		[&](const svd::Record &r) { add(r.kind, format, r.number, syfs::NONE, r.name, r.bytes, r.at); });
}

bool Svd::data_sets(size_t i, std::vector<uint8_t> &out) const
{
	return svd::data_sets([&](uint64_t at, void *buf, size_t n) { return image.read(at, buf, n); }, format, entries[i].kind,
		entries[i].number, where[i], out);
}

std::unique_ptr<Medium> Svd::open(const Image &im, syfs_key format)
{
	return std::make_unique<Svd>(im, format);
}

}
