// Copyright 2026 Ian Karlsson
// The C interface: keys and their names, the format told, the nodes and their properties over a format's reader
#include "akai/akai.hpp"
#include "emu/emu.hpp"
#include "fat.hpp"
#include "audio.hpp"
#include "cue.hpp"
#include "iso9660.hpp"
#include "korg/korg.hpp"
#include "roland/roland.hpp"

#include <cstdio>
#include <memory>
#include <new>

using namespace syfs;

namespace {

struct Reader {
	syfs_key (*probe)(const Image &im);
	std::unique_ptr<Medium> (*open)(const Image &im, syfs_key format);
	syfs_key (*medium)(const Image &im);
};

syfs_key disk(const Image &) { return SYFS_MEDIUM_DISK; }
syfs_key floppy(const Image &) { return SYFS_MEDIUM_FLOPPY; }
syfs_key card(const Image &) { return SYFS_MEDIUM_CARD; }
syfs_key file(const Image &) { return SYFS_MEDIUM_FILE; }
syfs_key memory(const Image &) { return SYFS_MEDIUM_MEMORY; }

// tried in this order (docs/formats.md, "Telling them apart")
template <class M>
constexpr Reader reader(syfs_key (*medium)(const Image &))
{
	return { M::probe, M::open, medium };
}

constexpr Reader readers[] = {
	reader<roland::S700Disk>(disk),
	reader<roland::S700Floppy>(floppy),
	reader<roland::S550Disk>(disk),
	reader<roland::S550Floppy>(floppy),
	reader<roland::WaveRom>(roland::WaveRom::medium_of),
	reader<roland::DataCard>(card),
	reader<akai::S1000Disk>(disk),
	reader<akai::S1000Floppy>(floppy),
	reader<akai::S900>(floppy),
	reader<emu::Disk>(disk),
	reader<Iso9660>(disk),
	reader<Fat>(Fat::medium_of),
	reader<roland::Syx>(file),
	reader<roland::Svd>(file),
	reader<korg::PcmCard>(card),
	reader<korg::MemoryCard>(card),
	reader<korg::Floppy>(floppy),
	reader<korg::AllData>(file),
	reader<korg::Syx>(file),
	reader<korg::Memory>(memory),
};

const Reader *reader_of(const Image &im, syfs_key &format)
{
	for (const Reader &r : readers)
		if ((format = r.probe(im)) != SYFS_NONE)
			return &r;
	return nullptr;
}

struct KeyName {
	syfs_key key;
	const char *cls, *name, *title;
};

constexpr KeyName key_names[] = {
#define X(constant, cls, name, title) { constant, cls, name, title },
	SYFS_KEYS(X)
#undef X
};

const KeyName *known(syfs_key key)
{
	for (const KeyName &k : key_names)
		if (k.key == key)
			return &k;
	return nullptr;
}

void say(char *err, size_t size, const char *what)
{
	if (err && size)
		snprintf(err, size, "%s", what);
}

// a property's value: an integer, a string, or a key (in i)
struct Value {
	syfs_key kind = SYFS_NONE;
	int64_t i = 0;
	std::string s;
};

Value integer(int64_t v) { return { SYFS_KIND_INT, v, {} }; }
Value string(std::string_view v) { return { SYFS_KIND_STRING, 0, std::string(v) }; }
Value key(syfs_key v) { return { SYFS_KIND_KEY, v, {} }; }

constexpr syfs_key root_props[] = { SYFS_PROP_FORMAT, SYFS_PROP_MEDIUM, SYFS_PROP_CONTAINER, SYFS_PROP_LABEL,
	SYFS_PROP_CAPACITY, SYFS_PROP_FREE, SYFS_PROP_CLUSTER };
constexpr syfs_key node_props[] = { SYFS_PROP_NAME, SYFS_PROP_TYPE, SYFS_PROP_NUMBER, SYFS_PROP_SIZE, SYFS_PROP_FORMAT,
	SYFS_PROP_TAG, SYFS_PROP_EXPORTS, SYFS_PROP_SHORT_NAME, SYFS_PROP_DATE };
constexpr syfs_key wave_props[] = { SYFS_PROP_RATE, SYFS_PROP_CHANNELS, SYFS_PROP_BITS, SYFS_PROP_KEY, SYFS_PROP_FRAMES,
	SYFS_PROP_START, SYFS_PROP_END, SYFS_PROP_LOOP, SYFS_PROP_LOOP_START, SYFS_PROP_LOOP_END, SYFS_PROP_REVERSE,
	SYFS_PROP_MODE };
constexpr syfs_key track_props[] = { SYFS_PROP_SECTOR, SYFS_PROP_SECTORS, SYFS_PROP_PREGAP, SYFS_PROP_EMPHASIS };

// a cue sheet is at most this long
constexpr uint64_t SHEET_MAX = 1 << 20;

}

struct syfs_image {
	FILE *file = nullptr;
	bool writable = false;
	std::unique_ptr<Medium> medium;
	bool identified = false, listed = false;
	std::string error;
	// each node's children, the root's first; the types met, in the image's order
	std::vector<std::vector<syfs_node>> kids;
	std::vector<syfs_key> types;
	// the last sample header read
	size_t sample_of = NONE;
	bool sample_ok = false;
	Sample sample {};
	// the last entry's exclusive messages made
	size_t syx_of = NONE;
	std::vector<uint8_t> syx;

	~syfs_image()
	{
		medium.reset();
		if (file)
			fclose(file);
	}

	// what tells the image apart read, once
	void identify()
	{
		if (identified)
			return;
		identified = true;
		try {
			medium->identify();
		} catch (...) {
			medium->props.clear();
		}
	}

	// the lists read, once
	void list()
	{
		if (listed)
			return;
		identify();
		listed = true;
		try {
			medium->list();
		} catch (...) {
			medium->entries.clear();
			error = "the image could not be read";
		}
		relate();
	}

	// each node's children and the types met, from the entries as they are now: after the lists are read, and
	// after every change
	void relate()
	{
		const auto &e = medium->entries;
		kids.assign(e.size() + 1, {});
		types.clear();
		for (size_t i = 0; i < e.size(); i++) {
			if (medium->gone(i))
				continue;
			kids[e[i].parent == NONE ? 0 : e[i].parent + 1].push_back(syfs_node(i + 1));
			if (std::find(types.begin(), types.end(), e[i].kind) == types.end())
				types.push_back(e[i].kind);
		}
		// a bank's slots in their order, whichever was written last
		if (medium->slots())
			for (size_t i = 0; i < e.size(); i++)
				if (e[i].kind == SYFS_TYPE_BANK)
					std::stable_sort(kids[i + 1].begin(), kids[i + 1].end(),
						[&](syfs_node a, syfs_node b) { return e[a - 1].number < e[b - 1].number; });
		sample_of = syx_of = NONE;
	}

	// whether the image's volume can be changed: the host gave a writer and the format is one written
	bool changes()
	{
		list();
		if (writable && medium->writes())
			return true;
		error = writable ? "the format is not written" : "the image was opened without a writer";
		return false;
	}

	// node n's entry once the lists are read, or null for the root and for no node
	const Entry *entry(syfs_node n)
	{
		list();
		return n && n <= medium->entries.size() && !medium->gone(n - 1) ? &medium->entries[n - 1] : nullptr;
	}

	bool has(syfs_node n)
	{
		list();
		return n <= medium->entries.size() && !(n && medium->gone(n - 1));
	}

	// entry i's sample header, or null where it has none
	const Sample *header(size_t i)
	{
		if (sample_of != i) {
			sample_of = i;
			sample = blank_sample();
			try {
				sample_ok = medium->sample(i, sample);
			} catch (...) {
				sample_ok = false;
			}
			if (sample_ok)
				clamp_points(sample);
		}
		return sample_ok ? &sample : nullptr;
	}

	// entry i's parameters as exclusive messages; empty where it has none
	const std::vector<uint8_t> &data_sets(size_t i)
	{
		if (syx_of != i) {
			syx_of = i;
			syx.clear();
			try {
				if (!medium->data_sets(i, syx))
					syx.clear();
			} catch (...) {
				syx.clear();
			}
		}
		return syx;
	}

	// the bytes entry i's contents are in a conversion; 0 where it has none
	uint64_t exported(size_t i, syfs_key as)
	{
		if (as == SYFS_AS_RAW)
			return medium->raw_size(i);
		if (as == SYFS_AS_SYX)
			return data_sets(i).size();
		const Sample *s = header(i);
		if (!s || !s->channels || !s->frames)
			return 0;
		const uint64_t data = s->frames * s->channels * 2;
		if (as == SYFS_AS_S16)
			return data;
		std::vector<uint8_t> before, after;
		return as == SYFS_AS_WAV && wav_around(*s, before, after) ? before.size() + data + after.size() : 0;
	}

	// node n's property of a key; kind SYFS_NONE where it has none
	Value value(syfs_node n, syfs_key k)
	{
		if (!n) {
			switch (k) {
			case SYFS_PROP_FORMAT: return key(medium->format);
			case SYFS_PROP_MEDIUM: return key(medium->medium);
			case SYFS_PROP_CONTAINER: return key(medium->container());
			case SYFS_PROP_LABEL:
				identify();
				if (!medium->label_known)
					list();
				return string(medium->label);
			default: {
				identify();
				for (const Medium::Prop &p : medium->props)
					if (p.key == k)
						return p.text ? string(p.string) : integer(p.number);
				// one that is known only once the image is listed
				const size_t known = medium->props.size();
				list();
				for (size_t i = known; i < medium->props.size(); i++)
					if (medium->props[i].key == k)
						return medium->props[i].text ? string(medium->props[i].string) : integer(medium->props[i].number);
				int64_t own;
				return medium->volume_number(k, own) ? integer(own) : Value {};
			}
			}
		}
		const Entry *e = entry(n);
		if (!e)
			return {};
		switch (k) {
		case SYFS_PROP_NAME: return string(e->name);
		case SYFS_PROP_TYPE: return key(e->kind);
		case SYFS_PROP_NUMBER: return integer(e->number);
		case SYFS_PROP_SIZE: return integer(int64_t(e->bytes));
		case SYFS_PROP_FORMAT: return key(e->format);
		case SYFS_PROP_TAG: return e->tag[0] ? string(e->tag) : Value {};
		case SYFS_PROP_EXPORTS: {
			// the conversions its contents are read in, a name each
			std::string names;
			for (syfs_key as : { SYFS_AS_RAW, SYFS_AS_WAV, SYFS_AS_S16, SYFS_AS_SYX })
				if (exported(n - 1, as))
					names += (names.empty() ? "" : " ") + std::string(syfs_name(as));
			return names.empty() ? Value {} : string(names);
		}
		default: break;
		}
		int64_t own;
		if (medium->number(n - 1, k, own))
			return integer(own);
		std::string text;
		if (medium->string_prop(n - 1, k, text))
			return string(text);
		const Sample *s = header(n - 1);
		if (!s)
			return {};
		switch (k) {
		case SYFS_PROP_RATE: return integer(s->rate);
		case SYFS_PROP_CHANNELS: return integer(s->channels);
		case SYFS_PROP_BITS: return integer(s->bits);
		case SYFS_PROP_KEY: return integer(s->key);
		case SYFS_PROP_FRAMES: return integer(int64_t(s->frames));
		case SYFS_PROP_START: return integer(int64_t(s->start));
		case SYFS_PROP_END: return integer(int64_t(s->end));
		case SYFS_PROP_LOOP: return key(s->loop);
		case SYFS_PROP_LOOP_START: return integer(int64_t(s->loop_start));
		case SYFS_PROP_LOOP_END: return integer(int64_t(s->loop_end));
		case SYFS_PROP_REVERSE: return integer(s->reverse);
		case SYFS_PROP_MODE: return integer(s->mode);
		default: return {};
		}
	}
};

extern "C" {

syfs_key syfs_key_of(const char *name)
{
	uint32_t h = 0x811C9DC5u;
	for (const char *p = name ? name : ""; *p; p++)
		h = (h ^ uint8_t(*p)) * 0x01000193u;
	return h & 0x7FFFFFFFu;
}

const char *syfs_name(syfs_key key)
{
	const KeyName *k = known(key);
	return k ? k->name : key == SYFS_NONE ? "none" : nullptr;
}

const char *syfs_title(syfs_key key)
{
	const KeyName *k = known(key);
	return k ? k->title : key == SYFS_NONE ? "none" : nullptr;
}

syfs_key syfs_format_at(size_t i)
{
	for (const KeyName &k : key_names)
		if (!strcmp(k.cls, "format") && !i--)
			return k.key;
	return SYFS_NONE;
}

syfs_image *syfs_open(const syfs_io *io, char *err, size_t err_size)
{
	if (!io || !io->read)
		return say(err, err_size, "no reader given"), nullptr;
	try {
		Image image(*io);
		if (!image.refused().empty())
			return say(err, err_size, image.refused().c_str()), nullptr;
		uint8_t first[512];
		// a file of exclusive messages may be: it is told first.  A floppy whose first sector is damaged has the others
		if (!image.hfe() && !image.read(0, first, sizeof first) && roland::Syx::probe(image) == SYFS_NONE && korg::Syx::probe(image) == SYFS_NONE)
			return say(err, err_size, "the image is shorter than a sector"), nullptr;
		syfs_key format = SYFS_NONE;
		const Reader *r = reader_of(image, format);
		auto im = std::make_unique<syfs_image>();
		im->writable = io->write && !image.hfe();
		im->medium = r ? r->open(image, format) : std::make_unique<Medium>(image, SYFS_NONE);
		if (r)
			im->medium->medium = r->medium(image);
		if (image.card())
			im->medium->medium = SYFS_MEDIUM_SMARTMEDIA;
		return im.release();
	} catch (const std::bad_alloc &) {
		return say(err, err_size, "out of memory"), nullptr;
	} catch (...) {
		return say(err, err_size, "the image could not be read"), nullptr;
	}
}

syfs_image *syfs_open_as(const syfs_io *io, syfs_key format, syfs_key medium, char *err, size_t err_size)
{
	if (!io || !io->read)
		return say(err, err_size, "no reader given"), nullptr;
	const bool korg = format == SYFS_FORMAT_KORG_M1 || format == SYFS_FORMAT_KORG_01W;
	if (medium != SYFS_MEDIUM_MEMORY || (!korg && format != SYFS_FORMAT_JV80 && format != SYFS_FORMAT_JD990 && format != SYFS_FORMAT_JV1080 && format != SYFS_FORMAT_JV2080 && format != SYFS_FORMAT_XV5080 && format != SYFS_FORMAT_XV3080 && format != SYFS_FORMAT_FANTOM))
		return say(err, err_size, "no image is opened as that"), nullptr;
	try {
		const Image image(*io);
		if (!(korg ? korg::Memory::fits(image, format) : roland::Memory::fits(*io, format)))
			return say(err, err_size, "the image is not that machine's memory"), nullptr;
		auto im = std::make_unique<syfs_image>();
		im->medium = (korg ? korg::Memory::open : roland::Memory::open)(image, format);
		im->medium->medium = medium;
		return im.release();
	} catch (const std::bad_alloc &) {
		return say(err, err_size, "out of memory"), nullptr;
	} catch (...) {
		return say(err, err_size, "the image could not be read"), nullptr;
	}
}

static size_t file_read(void *user, uint64_t offset, void *buf, size_t n)
{
	FILE *f = static_cast<FILE *>(user);
#ifdef _WIN32
	if (_fseeki64(f, int64_t(offset), SEEK_SET))
#else
	if (fseeko(f, off_t(offset), SEEK_SET))
#endif
		return 0;
	return fread(buf, 1, n, f);
}

syfs_image *syfs_open_path(const char *path, char *err, size_t err_size)
{
	FILE *f = path ? fopen(path, "rb") : nullptr;
	if (!f)
		return say(err, err_size, "the file cannot be opened"), nullptr;
	syfs_io io { f, file_read, nullptr, 0 };
#ifdef _WIN32
	_fseeki64(f, 0, SEEK_END);
	io.size = uint64_t(_ftelli64(f));
#else
	fseeko(f, 0, SEEK_END);
	io.size = uint64_t(ftello(f));
#endif
	// a cue sheet: the disc is in the files it names, beside it
	if (io.size && io.size <= SHEET_MAX) {
		try {
			std::string text(size_t(io.size), '\0');
			if (file_read(f, 0, text.data(), text.size()) == text.size() && Cue::is_sheet(text)) {
				fclose(f);
				std::string dir(path), why;
				const size_t cut = dir.find_last_of("/\\");
				dir = cut == dir.npos ? "." : dir.substr(0, cut ? cut : 1);
				auto volume = [](const syfs_io &track) -> std::unique_ptr<Medium> {
					Image image(track);
					syfs_key format = SYFS_NONE;
					const Reader *r = reader_of(image, format);
					if (!r)
						return nullptr;
					auto m = r->open(image, format);
					m->medium = r->medium(image);
					return m;
				};
				auto im = std::make_unique<syfs_image>();
				if (!(im->medium = Cue::open(text, dir, volume, why)))
					return say(err, err_size, why.c_str()), nullptr;
				return im.release();
			}
		} catch (...) {
			return say(err, err_size, "the image could not be read"), nullptr;
		}
	}
	syfs_image *im = syfs_open(&io, err, err_size);
	if (!im) {
		fclose(f);
		return nullptr;
	}
	im->file = f;
	return im;
}

static size_t memory_read(void *user, uint64_t offset, void *buf, size_t n)
{
	const auto *m = static_cast<const syfs_memory *>(user);
	if (offset >= m->size)
		return 0;
	n = size_t(std::min<uint64_t>(n, m->size - offset));
	memcpy(buf, static_cast<const uint8_t *>(m->data) + offset, n);
	return n;
}

static size_t memory_write(void *user, uint64_t offset, const void *buf, size_t n)
{
	auto *m = static_cast<syfs_memory *>(user);
	if (offset >= m->size)
		return 0;
	n = size_t(std::min<uint64_t>(n, m->size - offset));
	memcpy(static_cast<uint8_t *>(m->data) + offset, buf, n);
	return n;
}

syfs_io syfs_memory_io(syfs_memory *mem, int writable)
{
	syfs_io io {};
	if (!mem)
		return io;
	io.user = mem;
	io.read = memory_read;
	io.write = writable ? memory_write : nullptr;
	io.size = mem->size;
	return io;
}

void syfs_close(syfs_image *im)
{
	delete im;
}

const char *syfs_error(const syfs_image *im)
{
	return im ? im->error.c_str() : "";
}

static size_t plain_read(void *user, uint64_t offset, void *buf, size_t n)
{
	auto *s = static_cast<const Store *>(user);
	try {
		if (offset >= s->size())
			return 0;
		n = size_t(std::min<uint64_t>(n, s->size() - offset));
		return s->read(offset, buf, n) ? n : 0;
	} catch (...) {
		return 0;
	}
}

static size_t plain_write(void *user, uint64_t offset, const void *buf, size_t n)
{
	auto *s = static_cast<const Store *>(user);
	try {
		return s->write(offset, buf, n) ? n : 0;
	} catch (...) {
		return 0;
	}
}

int syfs_image_io(syfs_image *im, syfs_io *out)
{
	if (!im || !out)
		return 0;
	const Store &plain = im->medium->image.plain();
	*out = { const_cast<Store *>(&plain), plain_read, im->writable ? plain_write : nullptr, plain.size() };
	return 1;
}

int syfs_create(const syfs_io *io, syfs_key format, syfs_key medium, const syfs_key *options, const char *label,
	char *err, size_t err_size)
{
	if (!io || !io->write)
		return say(err, err_size, "no writer given"), 0;
	const bool korg = format == SYFS_FORMAT_KORG_M1 || format == SYFS_FORMAT_KORG_01W;
	if (medium == SYFS_NONE)
		medium = korg ? SYFS_MEDIUM_CARD : io->size == 720 * 1024 || io->size == 1440 * 1024 ? SYFS_MEDIUM_FLOPPY : SYFS_MEDIUM_DISK;
	if (korg && medium != SYFS_MEDIUM_CARD)
		return say(err, err_size, "a Korg format is made as a memory card only"), 0;
	if (korg) {
		if (label && *label)
			return say(err, err_size, "the format holds no name"), 0;
		std::string why;
		try {
			if (korg::format_card(*io, format, options, why))
				return 1;
		} catch (...) {
			why = "the image could not be written";
		}
		return say(err, err_size, why.c_str()), 0;
	}
	if (options && *options) {
		const char *name = syfs_name(*options);
		const std::string why = std::string("the format takes no option ") + (name ? name : "of that key");
		return say(err, err_size, why.c_str()), 0;
	}
	if (medium == SYFS_MEDIUM_SMARTMEDIA && (format == SYFS_NONE || format == SYFS_FORMAT_FAT)) {
		std::string why;
		try {
			if (format == SYFS_NONE && label && *label)
				why = "a card not formatted holds no name";
			else if (format == SYFS_NONE ? SmartMedia::blank(*io, why) : SmartMedia::format(*io, label, why))
				return 1;
		} catch (...) {
			why = "the image could not be written";
		}
		return say(err, err_size, why.c_str()), 0;
	}
	bool is_floppy = medium == SYFS_MEDIUM_FLOPPY;
	if (!is_floppy && medium != SYFS_MEDIUM_DISK)
		return say(err, err_size, "a medium that cannot be made"), 0;
	bool labelled = label && *label;
	if (labelled && format != SYFS_FORMAT_FAT && (is_floppy || (format != SYFS_FORMAT_S760 && format != SYFS_FORMAT_S770)))
		return say(err, err_size, "the format holds no name"), 0;
	try {
		std::string why;
		bool ok;
		switch (format) {
		case SYFS_FORMAT_FAT:
			ok = (is_floppy ? fat::format_floppy : fat::format_disk)(*io, label, why);
			break;
		case SYFS_FORMAT_S760:
			ok = is_floppy ? roland::s700::format_s760_floppy(*io, why) : roland::s700::format_s760_disk(*io, label, why);
			break;
		case SYFS_FORMAT_S770:
			ok = is_floppy ? roland::s700::format_s770_floppy(*io, why) : roland::s700::format_s770_disk(*io, label, why);
			break;
		default:
			return say(err, err_size, "a format that cannot be made"), 0;
		}
		if (ok)
			return 1;
		say(err, err_size, why.c_str());
	} catch (...) {
		say(err, err_size, "the image could not be written");
	}
	return 0;
}

uint64_t syfs_convert(const syfs_io *from, const syfs_io *to, syfs_key container, char *err, size_t err_size)
{
	if (!from || !from->read)
		return say(err, err_size, "no reader given"), 0;
	if (!to || !to->write)
		return say(err, err_size, "no writer given"), 0;
	try {
		const Stores stores = stores_of(*from);
		const Store &plain = *stores.plain;
		if (!stores.refused.empty())
			return say(err, err_size, stores.refused.c_str()), 0;
		std::string why;
		if (container == SYFS_CONTAINER_VHD) {
			// a card's image complemented, in blocks small enough to leave out most of what a card in use still
			// has erased
			uint64_t n = SmartMedia::is_card(plain) ? Vhd::make(Complement(stores.plain), *to, why, 0x10000)
			                                        : Vhd::make(plain, *to, why);
			if (!n)
				say(err, err_size, why.c_str());
			return n;
		}
		if (container != SYFS_CONTAINER_RAW)
			return say(err, err_size, "a container that cannot be made"), 0;
		std::vector<uint8_t> buf(1 << 20);
		for (uint64_t at = 0; at < plain.size();) {
			size_t k = size_t(std::min<uint64_t>(buf.size(), plain.size() - at));
			if (!plain.read(at, buf.data(), k))
				return say(err, err_size, stores.hfe ? "a sector is missing or damaged" : "the image could not be read"), 0;
			if (to->write(to->user, at, buf.data(), k) != k)
				return say(err, err_size, "the image could not be written"), 0;
			at += k;
		}
		if (!plain.size())
			say(err, err_size, "the image is empty");
		return plain.size();
	} catch (const std::bad_alloc &) {
		return say(err, err_size, "out of memory"), 0;
	} catch (...) {
		return say(err, err_size, "the image could not be converted"), 0;
	}
}

int syfs_node_info(syfs_image *im, syfs_node n, syfs_info *out)
{
	if (!im || !out)
		return 0;
	im->error.clear();
	if (!n) {
		im->list();
		*out = { SYFS_NO_NODE, SYFS_TYPE_IMAGE, im->medium->label.c_str(), 0, im->medium->image.size() };
		return 1;
	}
	const Entry *e = im->entry(n);
	if (!e)
		return 0;
	*out = { e->parent == NONE ? SYFS_ROOT : syfs_node(e->parent + 1), e->kind, e->name, e->number, e->bytes };
	return 1;
}

syfs_key syfs_type_at(syfs_image *im, size_t i)
{
	if (!im)
		return SYFS_NONE;
	im->list();
	return i < im->types.size() ? im->types[i] : syfs_key(SYFS_NONE);
}

size_t syfs_list(syfs_image *im, syfs_node n, syfs_key relation, syfs_node *out, size_t max)
{
	if (!im || !im->has(n))
		return 0;
	im->error.clear();
	size_t count = 0;
	auto put = [&](syfs_node v) {
		if (out && count < max)
			out[count] = v;
		count++;
	};
	const auto &entries = im->medium->entries;
	switch (relation) {
	case SYFS_REL_CHILDREN:
		for (syfs_node c : im->kids[n])
			put(c);
		break;
	case SYFS_REL_ALL:
		if (!n) {
			for (size_t i = 0; i < entries.size(); i++)
				if (!im->medium->gone(i))
					put(syfs_node(i + 1));
		} else {
			// those n holds and those they hold, in the image's order; an entry may come before the one that
			// holds it once it has been moved
			std::vector<bool> under(entries.size(), false);
			std::vector<syfs_node> walk { n };
			for (size_t k = 0; k < walk.size(); k++)
				for (syfs_node c : im->kids[walk[k]]) {
					under[c - 1] = true;
					walk.push_back(c);
				}
			for (size_t i = 0; i < entries.size(); i++)
				if (under[i])
					put(syfs_node(i + 1));
		}
		break;
	case SYFS_REL_USES:
		if (n)
			try {
				for (size_t r : im->medium->refs(n - 1))
					put(syfs_node(r + 1));
			} catch (...) {
				count = 0;
			}
		break;
	default:
		break;
	}
	return count;
}

// whether a name is the part of a path, the case of ASCII letters aside
static bool same_name(std::string_view name, std::string_view part)
{
	if (name.size() != part.size())
		return false;
	for (size_t k = 0; k < name.size(); k++) {
		const char a = name[k], b = part[k];
		if (a != b && !(((a | 0x20) == (b | 0x20)) && (a | 0x20) >= 'a' && (a | 0x20) <= 'z'))
			return false;
	}
	return true;
}

syfs_node syfs_find(syfs_image *im, syfs_node from, const char *path)
{
	if (!im || !im->has(from))
		return SYFS_NO_NODE;
	im->error.clear();
	syfs_node at = from;
	std::string_view rest = path ? path : "";
	while (!rest.empty()) {
		const size_t cut = rest.find('/');
		const std::string_view part = rest.substr(0, cut);
		rest = cut == rest.npos ? std::string_view {} : rest.substr(cut + 1);
		if (part.empty())
			continue;
		// by its name first, then by its short name
		syfs_node found = SYFS_NO_NODE;
		for (int pass = 0; pass < 2 && found == SYFS_NO_NODE; pass++)
			for (syfs_node c : im->kids[at]) {
				const Value v = pass ? im->value(c, SYFS_PROP_SHORT_NAME) : string(im->medium->entries[c - 1].name);
				if (v.kind == SYFS_KIND_STRING && same_name(v.s, part)) {
					found = c;
					break;
				}
			}
		if (found == SYFS_NO_NODE)
			return SYFS_NO_NODE;
		at = found;
	}
	return at;
}

syfs_node syfs_at_key(syfs_image *im, syfs_node n, int key)
{
	if (!im || !im->entry(n) || key < 0 || key > 127)
		return SYFS_NO_NODE;
	try {
		size_t i = im->medium->sample_at(n - 1, key);
		return i == NONE ? SYFS_NO_NODE : syfs_node(i + 1);
	} catch (...) {
		return SYFS_NO_NODE;
	}
}

int syfs_prop_at(syfs_image *im, syfs_node n, size_t i, syfs_prop *out)
{
	if (!im || !out || !im->has(n))
		return 0;
	auto take = [&](const syfs_key *keys, size_t count) {
		for (size_t k = 0; k < count; k++) {
			Value v = im->value(n, keys[k]);
			if (v.kind != SYFS_NONE && !i--) {
				const bool named = keys[k] == SYFS_PROP_NAME && n && im->medium->names(n - 1);
				const bool numbered = keys[k] == SYFS_PROP_NUMBER && n && im->medium->numbers(n - 1);
				*out = { keys[k], v.kind, n && (named || numbered) && im->writable };
				return true;
			}
		}
		return false;
	};
	if (!n) {
		if (take(root_props, std::size(root_props)))
			return 1;
		im->identify();
		if (i >= im->medium->props.size())
			return 0;
		const Medium::Prop &p = im->medium->props[i];
		*out = { p.key, syfs_key(p.text ? SYFS_KIND_STRING : SYFS_KIND_INT), 0 };
		return 1;
	}
	return take(node_props, std::size(node_props)) || take(wave_props, std::size(wave_props))
		|| take(track_props, std::size(track_props));
}

int syfs_get_int(syfs_image *im, syfs_node n, syfs_key key, int64_t *value)
{
	if (!im || !value)
		return 0;
	Value v = im->value(n, key);
	if (v.kind != SYFS_KIND_INT && v.kind != SYFS_KIND_KEY)
		return 0;
	*value = v.i;
	return 1;
}

int syfs_get_str(syfs_image *im, syfs_node n, syfs_key key, char *buf, size_t size)
{
	if (!im || !buf || !size)
		return 0;
	Value v = im->value(n, key);
	if (v.kind == SYFS_KIND_KEY) {
		const char *name = syfs_name(syfs_key(v.i));
		v.s = name ? name : "";
	} else if (v.kind != SYFS_KIND_STRING)
		return 0;
	snprintf(buf, size, "%s", v.s.c_str());
	return 1;
}

int syfs_set_int(syfs_image *im, syfs_node n, syfs_key key, int64_t value)
{
	if (!im)
		return 0;
	im->error = "the property cannot be written";
	if (key != SYFS_PROP_NUMBER || !im->entry(n) || !im->medium->numbers(n - 1) || !im->changes())
		return 0;
	try {
		std::string why;
		const bool ok = im->medium->renumber(n - 1, value, why);
		im->error = ok ? "" : why;
		im->relate();
		return ok;
	} catch (...) {
		im->error = "the image could not be written";
		return 0;
	}
}

int syfs_set_str(syfs_image *im, syfs_node n, syfs_key key, const char *value)
{
	if (!im)
		return 0;
	im->error = "the property cannot be written";
	if (key != SYFS_PROP_NAME || !value || !im->entry(n) || !im->changes())
		return 0;
	try {
		std::string why;
		const bool ok = im->medium->rename(n - 1, value, why);
		im->error = ok ? "" : why;
		im->relate();
		return ok;
	} catch (...) {
		im->error = "the image could not be written";
		return 0;
	}
}

syfs_node syfs_import(syfs_image *im, syfs_node parent, syfs_key type, syfs_key as, const char *name, const syfs_io *from)
{
	if (!im)
		return SYFS_NO_NODE;
	if (!name || !im->has(parent) || (from && !from->read)) {
		im->error = !im->has(parent) ? "no such node to put it in" : "nothing to make it of";
		return SYFS_NO_NODE;
	}
	if (!im->changes())
		return SYFS_NO_NODE;
	try {
		std::string why;
		Medium::Source source;
		if (from)
			source = [from](uint64_t offset, void *buf, size_t n) { return from->read(from->user, offset, buf, n) == n; };
		const size_t i = im->medium->create(parent ? parent - 1 : NONE, type, as, name, from ? from->size : 0, source, why);
		im->error = i == NONE ? why : "";
		im->relate();
		return i == NONE ? SYFS_NO_NODE : syfs_node(i + 1);
	} catch (...) {
		im->error = "the image could not be written";
		return SYFS_NO_NODE;
	}
}

int syfs_remove(syfs_image *im, syfs_node n)
{
	if (!im)
		return 0;
	if (!im->entry(n)) {
		im->error = "no such node";
		return 0;
	}
	if (!im->changes())
		return 0;
	try {
		std::string why;
		const bool ok = im->medium->remove(n - 1, why);
		im->error = ok ? "" : why;
		im->relate();
		return ok;
	} catch (...) {
		im->error = "the image could not be written";
		return 0;
	}
}

int syfs_move(syfs_image *im, syfs_node n, syfs_node parent)
{
	if (!im)
		return 0;
	if (!im->entry(n) || !im->has(parent)) {
		im->error = "no such node";
		return 0;
	}
	if (!im->changes())
		return 0;
	try {
		std::string why;
		const bool ok = im->medium->move(n - 1, parent ? parent - 1 : NONE, why);
		im->error = ok ? "" : why;
		im->relate();
		return ok;
	} catch (...) {
		im->error = "the image could not be written";
		return 0;
	}
}

// node n of another image made anew under parent: a file of its own bytes, a holder of files with what it holds
static syfs_node transfer(syfs_image *to, syfs_node parent, syfs_image *from, syfs_node n, int depth)
{
	syfs_info info;
	if (!syfs_node_info(from, n, &info) || depth > 64)
		return SYFS_NO_NODE;
	const size_t bytes = syfs_read(from, n, SYFS_AS_RAW, 0, nullptr, 0);
	if (bytes || info.type == SYFS_TYPE_FILE) {
		struct Node {
			syfs_image *im;
			syfs_node n;
		} source { from, n };
		const syfs_io io { &source, [](void *user, uint64_t offset, void *buf, size_t size) {
			auto *s = static_cast<Node *>(user);
			return syfs_read(s->im, s->n, SYFS_AS_RAW, offset, buf, size);
		}, nullptr, bytes, nullptr, nullptr };
		return syfs_import(to, parent, SYFS_TYPE_FILE, SYFS_AS_RAW, info.name, &io);
	}
	const size_t count = syfs_list(from, n, SYFS_REL_CHILDREN, nullptr, 0);
	if (info.type != SYFS_TYPE_DIRECTORY && !count) {
		to->error = "nothing of it can be copied as a file";
		return SYFS_NO_NODE;
	}
	const syfs_node made = syfs_import(to, parent, SYFS_TYPE_DIRECTORY, SYFS_AS_RAW, info.name, nullptr);
	if (made == SYFS_NO_NODE)
		return made;
	std::vector<syfs_node> held(count);
	syfs_list(from, n, SYFS_REL_CHILDREN, held.data(), held.size());
	for (syfs_node c : held)
		if (transfer(to, made, from, c, depth + 1) == SYFS_NO_NODE)
			return SYFS_NO_NODE;
	return made;
}

syfs_node syfs_transfer(syfs_image *to, syfs_node parent, syfs_image *from, syfs_node n)
{
	if (!to || !from)
		return SYFS_NO_NODE;
	if (to == from || !from->entry(n) || !to->has(parent)) {
		to->error = to == from ? "an image's node is moved within it, not transferred" : "no such node";
		return SYFS_NO_NODE;
	}
	if (!to->changes())
		return SYFS_NO_NODE;
	try {
		// a format that takes the other image's entries whole, with what they use, does; any other copies files
		std::string why;
		bool taken = false;
		from->list();
		const size_t i = to->medium->adopt(*from->medium, n - 1, parent ? parent - 1 : NONE, why, taken);
		if (taken) {
			to->error = i == NONE ? why : "";
			to->relate();
			return i == NONE ? SYFS_NO_NODE : syfs_node(i + 1);
		}
	} catch (...) {
		to->error = "the image could not be written";
		to->relate();
		return SYFS_NO_NODE;
	}
	return transfer(to, parent, from, n, 0);
}

size_t syfs_read(syfs_image *im, syfs_node n, syfs_key as, uint64_t at, void *buf, size_t size)
{
	if (!im || !im->entry(n))
		return 0;
	const size_t i = n - 1;
	try {
		const uint64_t total = im->exported(i, as);
		if (at >= total)
			return 0;
		const uint64_t left = total - at;
		if (!buf)
			return size_t(std::min<uint64_t>(left, SIZE_MAX));
		size = size_t(std::min<uint64_t>(size, left));
		if (as == SYFS_AS_RAW) {
			if (im->medium->raw(i, at, buf, size))
				return size;
			// a file whose chain breaks or that the image ends in: as far as it reads, a sector at a time
			size_t done = 0;
			for (size_t k; done < size; done += k)
				if (!im->medium->raw(i, at + done, static_cast<uint8_t *>(buf) + done, k = std::min<size_t>(512, size - done)))
					break;
			return done;
		}
		if (as == SYFS_AS_SYX) {
			memcpy(buf, im->data_sets(i).data() + at, size);
			return size;
		}
		const Sample header = *im->header(i);
		const size_t frame = header.channels * sizeof(int16_t);
		if (as == SYFS_AS_S16) {
			if (at % frame || size < frame)
				return 0;
			return frame * im->medium->wave(i, header, at / frame, static_cast<int16_t *>(buf), size / frame);
		}
		// a WAV file: what goes before the frames, the frames as little-endian values, what goes after
		std::vector<uint8_t> before, after;
		wav_around(header, before, after);
		const uint64_t data = header.frames * frame;
		auto *out = static_cast<uint8_t *>(buf);
		for (size_t done = 0; done < size;) {
			const uint64_t p = at + done;
			size_t k;
			if (p < before.size()) {
				k = size_t(std::min<uint64_t>(size - done, before.size() - p));
				memcpy(out + done, &before[size_t(p)], k);
			} else if (p < before.size() + data) {
				// whole frames around the bytes asked for; where the wave is cut short, zeros
				const uint64_t in = p - before.size(), first = in / frame;
				k = size_t(std::min<uint64_t>(size - done, std::min<uint64_t>(data - in, 65536)));
				const size_t frames = size_t((in + k + frame - 1) / frame - first);
				std::vector<int16_t> pcm(frames * header.channels, 0);
				im->medium->wave(i, header, first, pcm.data(), frames);
				const size_t skip = size_t(in - first * frame);
				for (size_t b = 0; b < k; b++) {
					const uint16_t v = uint16_t(pcm[(skip + b) / 2]);
					out[done + b] = uint8_t((skip + b) & 1 ? v >> 8 : v);
				}
			} else {
				const uint64_t in = p - before.size() - data;
				k = size_t(std::min<uint64_t>(size - done, after.size() - in));
				memcpy(out + done, &after[size_t(in)], k);
			}
			done += k;
		}
		return size;
	} catch (...) {
		return 0;
	}
}

}
