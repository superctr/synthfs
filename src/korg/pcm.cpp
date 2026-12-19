// Copyright 2026 Ian Karlsson
// The M1's and the 01/W's PCM cards: multisounds, drum sounds and their waves (docs/formats.md, "Korg PCM cards")
#include "korg.hpp"

#include <cmath>

namespace syfs::korg {

namespace {

constexpr uint64_t M1_MAX = 1024 * 1024, W01_MAX = 16 * 1024 * 1024;
constexpr uint8_t M1_KEY[] = { 'K', 'O', 'R', 'G', 0x0F, 0x00 }, W01_KEY[] = { 'K', 'O', 'R', 'G', 0x1F, 0x00 };
constexpr uint32_t MULTISOUND = 14, DRUM = 12, ZONE = 10, WAVE = 14, RATE = 31250;
// a multisound of single-cycle waves; the words from one such multisound's set of them to the next's
constexpr uint8_t SINGLE_CYCLE = 2;
constexpr uint32_t SINGLE_SET = 1020;
constexpr uint8_t LOOPED = 4;
constexpr uint32_t BANK_WORDS = 1 << 20;

}

// the characters as the displays have them: ASCII but for a yen sign and two arrows
std::string name_of(const uint8_t *p)
{
	std::string s;
	for (int k = 0; k < 10; k++)
		s += p[k] == 0x5C ? "\u00A5" : p[k] == 0x7E ? "\u2192" : p[k] == 0x7F ? "\u2190" : p[k] < 32 || p[k] > 127 ? " " : std::string(1, char(p[k]));
	return trimmed(s);
}

syfs_key PcmCard::probe(const Image &im)
{
	uint8_t h[12];
	if (!im.read(0, h, sizeof h))
		return SYFS_NONE;
	const uint8_t mask = h[0] ^ 'K';
	bool m1 = im.size() <= M1_MAX, w01 = im.size() <= W01_MAX;
	for (size_t k = 0; k < sizeof M1_KEY; k++) {
		m1 = m1 && (h[k] ^ mask) == M1_KEY[k];
		w01 = w01 && h[2 * k + 1] == W01_KEY[k];
	}
	return m1 ? SYFS_FORMAT_KORG_M1 : w01 ? SYFS_FORMAT_KORG_01W : SYFS_NONE;
}

std::unique_ptr<Medium> PcmCard::open(const syfs_io &io, syfs_key format)
{
	return std::make_unique<PcmCard>(io, format);
}

// an M1's tables are the card's bytes; a 01/W's only those of the words' upper halves, so an offset there is a word's
bool PcmCard::head(uint64_t at, uint8_t *out, size_t n) const
{
	if (format == SYFS_FORMAT_KORG_M1) {
		if (!image.read(at, out, n))
			return false;
		for (size_t k = 0; k < n; k++)
			out[k] ^= mask_;
		return true;
	}
	const auto words = image.read(2 * at, 2 * n);
	for (size_t k = 0; k < n && !words.empty(); k++)
		out[k] = words[2 * k + 1];
	return !words.empty();
}

void PcmCard::identify()
{
	uint8_t first;
	if (format == SYFS_FORMAT_KORG_M1 && image.read(0, &first, 1))
		mask_ = first ^ 'K';
	uint8_t h[16];
	if (head(0, h, sizeof h))
		label = name_of(h + 6);
	label_known = true;
}

bool PcmCard::voice(uint32_t number, uint32_t moved, Voice &out) const
{
	uint8_t r[WAVE];
	if (number >= waves_ || !head(waves_at_ + uint64_t(number) * WAVE, r, sizeof r))
		return false;
	const uint32_t bank = format == SYFS_FORMAT_KORG_01W ? r[13] * BANK_WORDS : 0;
	out.start = bank + le24(r + 2) + moved;
	out.loop = bank + le24(r + 6) + moved;
	out.end = bank + le24(r + 10) + moved;
	out.flags = r[9];
	if (!(out.flags & LOOPED))
		out.loop = out.end;
	return out.start < out.end && out.loop <= out.end && uint64_t(out.end) * 2 <= image.size();
}

// The header's entries from +0x10, eight bytes each: a table's word address, its count and a number.  The
// multisounds' number is the first of those made of single-cycle waves
void PcmCard::list()
{
	struct Table { uint64_t at; uint32_t count, number; } t[4] = {};
	constexpr uint32_t sizes[4] = { MULTISOUND, DRUM, ZONE, WAVE };
	const uint64_t unit = format == SYFS_FORMAT_KORG_M1 ? 2 : 1, bytes = image.size() / 2 * unit;
	for (int k = 0; k < 4; k++) {
		uint8_t e[8];
		if (!head(0x10 + 8 * k, e, sizeof e))
			return;
		t[k] = { le32(e) * unit, le16(e + 4), le16(e + 6) };
		// a table that runs past the card: the records of it that are there
		const uint64_t there = t[k].at < bytes ? (bytes - t[k].at) / sizes[k] : 0;
		t[k].count = uint32_t(std::min<uint64_t>(t[k].count, there));
	}
	waves_at_ = t[3].at, waves_ = t[3].count;
	auto size = [](const Voice &v) { return uint64_t(v.end - std::min(v.start, v.loop)) * 2; };
	for (uint32_t n = 0; n < t[0].count; n++) {
		uint8_t m[MULTISOUND];
		if (!head(t[0].at + n * MULTISOUND, m, sizeof m))
			return;
		const std::string name = name_of(m + 4);
		const size_t parent = add(SYFS_TYPE_MULTISOUND, format, n, syfs::NONE, name, 0, 0);
		voices_.emplace_back();
		const uint32_t moved = format == SYFS_FORMAT_KORG_M1 && m[2] == SINGLE_CYCLE && n >= t[0].number ? SINGLE_SET * (n - t[0].number) : 0;
		uint32_t below = 0;
		for (uint32_t k = 0; k < m[3]; k++) {
			const uint32_t z = le16(m) + k;
			uint8_t zone[ZONE];
			if (z >= t[2].count || !head(t[2].at + z * ZONE, zone, sizeof zone))
				break;
			// a key plays the first zone whose top is at or above it: one whose top is not above those before sounds
			// nothing
			if (zone[2] > 127 || zone[2] < below)
				continue;
			Voice v;
			const bool there = voice(le16(zone), moved, v);
			if (!there)
				v = {};
			v.top = zone[2], v.cents = int8_t(zone[4]), v.key = zone[5] & 127;
			const size_t i = add(SYFS_TYPE_SAMPLE, format, k, parent, name, size(v), 0);
			tag(i, std::to_string(below) + "-" + std::to_string(v.top));
			voices_.push_back(v);
			below = v.top + 1;
		}
	}
	for (uint32_t n = 0; n < t[1].count; n++) {
		uint8_t d[DRUM];
		if (!head(t[1].at + n * DRUM, d, sizeof d))
			return;
		Voice v;
		if (!voice(le16(d), 0, v))
			v = {};
		add(SYFS_TYPE_DRUM_SOUND, format, n, syfs::NONE, name_of(d + 2), size(v), 0);
		voices_.push_back(v);
	}
}

std::vector<size_t> PcmCard::refs(size_t i) const
{
	std::vector<size_t> out;
	for (size_t k = i + 1; entries[i].kind == SYFS_TYPE_MULTISOUND && k < entries.size() && entries[k].parent == i; k++)
		out.push_back(k);
	return out;
}

size_t PcmCard::sample_at(size_t i, int key) const
{
	if (entries[i].kind != SYFS_TYPE_MULTISOUND)
		return i;
	for (size_t k : refs(i))
		if (key <= voices_[k].top)
			return k;
	return syfs::NONE;
}

// A wave plays from its start to the word before its end, then from its loop to there again.  A loop that starts
// before the start is given after the words from the start, as it plays.  The zone's tune is in the rate.  A
// multisound answers with the zone it plays at middle C, or its last
bool PcmCard::sample(size_t i, syfs::Sample &out) const
{
	if (entries[i].kind == SYFS_TYPE_MULTISOUND) {
		const auto zones = refs(i);
		const size_t at = sample_at(i, 60);
		return !zones.empty() && sample(at != syfs::NONE ? at : zones.back(), out);
	}
	const Voice &v = voices_[i];
	if (v.start >= v.end)
		return false;
	out.rate = uint32_t(std::lround(RATE * std::exp2(v.cents / 1200.0)));
	out.key = v.key;
	const bool early = v.loop < v.start;
	out.frames = v.end - v.start + (early ? v.end - v.loop : 0);
	out.end = out.frames;
	out.mode = v.flags;
	if (v.loop < v.end) {
		out.loop = SYFS_LOOP_FORWARD;
		out.loop_start = early ? v.end - v.start : v.loop - v.start;
		out.loop_end = out.frames;
	}
	return true;
}

size_t PcmCard::wave(size_t i, const syfs::Sample &s, uint64_t first, int16_t *out, size_t frames) const
{
	if (entries[i].kind == SYFS_TYPE_MULTISOUND) {
		const auto zones = refs(i);
		const size_t at = sample_at(i, 60);
		return zones.empty() ? 0 : wave(at != syfs::NONE ? at : zones.back(), s, first, out, frames);
	}
	const Voice &v = voices_[i];
	const uint64_t once = v.end - v.start;
	const uint16_t mask = uint16_t(mask_ << 8 | mask_);
	size_t done = 0;
	while (done < frames && first + done < s.frames) {
		const uint64_t at = first + done;
		const uint64_t from = at < once ? v.start + at : v.loop + (at - once);
		const size_t n = size_t(std::min<uint64_t>(frames - done, v.end - from));
		const size_t got = read_words(image, from * 2, out + done, n);
		for (size_t k = 0; k < got; k++)
			out[done + k] = int16_t(uint16_t(out[done + k]) ^ mask);
		done += got;
		if (got < n)
			break;
	}
	return done;
}

}
