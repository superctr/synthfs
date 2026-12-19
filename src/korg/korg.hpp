// Copyright 2026 Ian Karlsson
//! \file korg.hpp
//! Korg: the M1's and the 01/W's PCM cards.
#pragma once

#include "../internal.hpp"

namespace syfs::korg {

//! An M1's or a 01/W's PCM card: multisounds with a sample for each zone of keys, and drum sounds.
class PcmCard final : public Medium {
public:
	using Medium::Medium;
	static syfs_key probe(const Image &im);
	static std::unique_ptr<Medium> open(const syfs_io &io, syfs_key format);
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

//! Ten characters of the machines' set, UTF-8.
std::string name_of(const uint8_t *p);

}
