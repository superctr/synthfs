# The parameter address maps

A machine's sounds are reached over MIDI by address: its Data Sets (`DT1`) and Data Requests (`RQ1`) name a place in
a map its MIDI implementation prints, and each parameter has an offset there.  `maps/<model>.json` is that map for
one model, transcribed from its manual and, where they know more, from the maker's own editors (a model's section
says which); `tools/maps.py` makes `src/maps.cpp` of all of them (`just maps`), the tables
`src/maps.hpp` declares, which is checked in.  The tables keep each parameter's place and range and the place of a
block's name, not the parameters' names or texts.

A map is the form a sound has whatever holds it: a record on a disk, in a board or in a memory is a packing of the
same parameters.

## A file

| key | what |
|---|---|
| `model` | the model's name |
| `model_id` | the bytes that name it in an exclusive message |
| `blocks` | the blocks by a short name, and `top` |

Other keys (a count of parts, lists of names) are for whoever shows the map and are not in the tables.

A map with a `format` key is of another form than the one below, which that key names: `fx`, the Roland and BOSS
effects units' (SE-70, SRV-330, SDE-330, SDX-330, SX-700), whose programs are laid out in blocks of their own;
`korg`, the Korg M1R's, M1R EX's, 01R/W's, 03R/W's and Wavestations' records and parameter changes (below, "The M1R
and M1R EX", "The 03R/W", "The Wavestation A/D and SR").  It is kept here with the others for whoever shows it, and `tools/maps.py` makes no tables of it.

`blocks.top.entries` is where the blocks are: each entry an `addr` (the address's bytes, three or four), a `name` as
the manual prints it and the `block` found there.  A block that repeats (a patch for each of 128) has an entry each.
A block with `entries` of its own in place of `params` is a group: its blocks at their addresses within it (a patch's
common and tones).  An entry of the top is an area, one thing the machine keeps at a place; the areas whose names
are the same up to a bracket ("User Patch (001)") are a bank, numbered in the map's order.  The top's entries need not
be in the order of their addresses; the tables are.

A block has a `name`, a `size` and its `params`.  Sizes and offsets count the units a value is sent in, which a
parameter's `bits` gives: 7 where a byte of the message is a unit, 4 where every value goes a nibble a byte.

| a parameter's key | what |
|---|---|
| `offset`, `size` | its first unit in the block, and how many |
| `bits` | bits a unit |
| `name` | the manual's name; one name once in a block.  The parameters "... Name 1", "... Name 2" on, in a row, are the block's name, a character each |
| `min`, `max` | the range of the value; without them, whatever its units hold (a place the manual reserves) |
| `display` | the values' text as the manual prints it |
| `signed` | the value is two's complement in its bits |
| `order` | `le`: the value's bytes low first; without it the high unit is first |
| `field` | `[bit, width]`: the parameter is those bits of the value at its offset, which others share |
| `frac` | the low bits that are a fraction |
| `receive_only` | taken by the machine, never sent by it |
| `absent` | the model has no such parameter, though its place in the block and in a record is kept |
| `ignored`, `labels`, `default`, `since`, `whole`, `segments`, `values`, `note`, `read_only`, `held` | for whoever shows the map, and not in the tables: a parameter the machine takes no notice of, its values' names, its value after a reset, the version it came with, a stored value past `max` that the machine reads as `max` (`held`) and the like |

## Packed records

`maps/records/<model>.json` gives the bytes each block has in a model's packed records (`blocks`).  There a
block's parameters follow one another in the order of their offsets, each in its `bits` times its units, and the
block's bytes are filled out with bits that are no parameter.  A record is its area's blocks one after another
that have bytes there; a block with none is not in the record (an XV-5080's patch's split keys).

| key | what |
|---|---|
| `map` | the map's file's name |
| `packing` | `bits`, the one way there is |
| `first` | `low` (the default): the bits fill each byte from its lowest up, and a parameter of several units has its last unit first.  `high`: from the highest down, the first unit first |
| `blocks` | each packed block's bytes |
| `lead` | the bits of a block before its first parameter, where it has any |
| `order` | for a group, its blocks in the record's order where that is not the order of their addresses; a block's places stay together, in the order of their addresses |
| `align` | for a block, the offsets of the parameters that start on a byte |
| `unkept` | for a block, the offsets of the parameters the record does not keep: they take no bits and read zero |

Where `packing` is `fields`, a block's parameters do not follow one another: `blocks` gives for each block its
`bytes` and its `fields`, one for each parameter, `[offset, byte, shift, width]` or `[offset, byte, shift, width,
bias]`: the parameter at that offset is `width` bits of that byte of the block from bit `shift` up, and its value
those bits plus the bias within the width (64: a signed value's middle).  A parameter of several units is its
value's bits from the top.  The blocks follow one another as with `bits`.  A field of no width is a parameter the
record does not keep, which reads zero; a byte past the block's own is in a later block of the record (a JD-990
performance keeps each part's voice reserve, a parameter of its common block, among the part's bytes).

A parameter of one unit whose `bits` do not hold its `max` is a value about 64 kept about the middle of its bits:
what is stored is the value less 64 and plus half the bits' range (61 to 67 in three bits as 1 to 7).  `map::unpack`
and `map::pack` go between a record and its blocks' units.

## The tables

`src/maps.cpp` keeps a map's areas as runs: the areas alike one after another, a constant step apart, are one row
with their count, and the blocks of an area are a list written once.  `src/map.cpp` writes them out, an area and
an entry for each place, the first time a map is asked for.  An entry of the top whose group holds groups alone is
an area for each of those, named as the group names them (an XV's part's "Temporary Patch" and "Temporary Rhythm").

## The JV-880

`jv880`: model ID `46`, the JV-80's, JV-90's and JV-1000's too; four-byte addresses, a unit a byte of the message.
Groups `1-1` the system, `1-2` a performance (common and eight parts), `1-3` a patch (common and four tones) and
`1-4` the rhythm set (keys 36 to 96).  Its records are packed in fields: a patch's 362 bytes and the rhythm set's
2684 on an SR-JV80 board, those and a performance's 204 on a DATA card and in the battery memory (`formats.md`).

## The JD-990

`jd990`: model ID `57`, four-byte addresses, a unit a byte of the message; a value past 127 is two units, seven bits
each, the high one first (a tone's wave number, a delay's taps).  Groups `1-1` the system (38 units), `1-2` a
performance (its common, 48, and eight parts of 12), `1-3` a patch (its common, 118, and four tones of 92) and `1-4`
the rhythm setup (its common, 58, and keys 36 to 96, 106 each: the key's own 14 and then a tone's 92).  The address's
first byte is the area: `00` the system, `01` the temporary performance, `02` the performance mode's seven temporary
patches (the second byte the part), `03` the patch mode's temporary patch, `04` the temporary rhythm setup, `05` to
`07` the internal performances (16), patches (64) and rhythm setup, `08` to `0B` the card's system, performances,
patches and rhythm setup.  A patch's tones follow its common block with no gap, so tone B starts at `01 52` of the
last two bytes; the rhythm setup's keys likewise.  The banks are named as the JV-880's ("User Patch" the internal
memory's).

Its records are packed in fields (`maps/records/jd990.json`): a patch's 379 bytes are its common (87) and four
tones (73 each), a performance's 107 its common (35) and eight parts (9 each), the rhythm setup's 5293 its common
(47) and 61 keys (86 each).  Where each parameter stands was found on the machine: every bit of each record turned
over on a DATA card and the card's areas asked for.  A patch is such a record on a DATA card and on an SR-JV80
board; the battery memory keeps its patches another way (`formats.md`, "Battery memories").

## The JD-800

`jd800`: model ID `3D`, three-byte addresses, a unit a byte of the message.  Areas: `00 00 00` the temporary
patch, and from `00 10 00` the five multi-mode parts' patches, which have no effect block; `01 00 00` the temporary
special setup; `02 00 00` the system; `03 00 00` the parts; `04 00 00` the special setup in memory; `05 00 00` the
64 patches in memory, 384 units each; `07 00 00` the display.  A patch is its common (50 units), its effects (46)
and four tones (72 each); the special setup its common and equalizer (10) and keys 36 to 96, each a key's own 16
and a tone's 72.

The JD-990 was made to take a JD-800's sounds, and the two maps name alike what the machines share.  Side by side,
a JD-800 patch against a JD-990's:

| | JD-800 | JD-990 |
|---|---|---|
| the patch | 384 units: common 50, effects 46, four tones of 72 | 486 units: common and effects 118, four tones of 92 |
| key ranges | a tone's low and high together | the four lows, then the four highs |
| velocity ranges, structures, tone control sources, patch pan, analog feel, octave switch | none | in the common |
| the keyboard's own (key mode, split point, the two channels and program changes, hold mode) | in the common | none |
| portamento | its switch, mode and time | and its type; on a JD-990 it needs no solo |
| LFO waveform | TRI, SAW, SQU, S/H, RND | TRI, SIN, SAW, SQR, TRP, S&H, RND, CHS |
| a tone's LFO depths | LFO 1's and LFO 2's to the pitch; for the TVF and for the TVA one LFO chosen and its depth | each LFO's to pitch, TVF and TVA |
| lever, aftertouch | a tone's lever sens, aftertouch modulation sens, aftertouch bend switch, TVF and TVA aftertouch sens; the patch's aftertouch bend | two controllers of the patch's choosing, four destinations and depths each in every tone |
| pitch envelope | level 0, three times, levels 1 and 2 | and a sustain level and a depth; the JD-800's level 2 is its level 3 |
| FXM, sync, tone delay, tone pan | none | in the tone |
| delay taps | a unit, 0 to 125 | two units, 0 to 255, the first 126 values the JD-800's |
| wave | internal or card, a number | and the expansion board |
| the rhythm set | the special setup: a common block of the equalizer and bend, no name, no effects of its own | the rhythm setup: named, with level, pan, effect controls, chorus, delay and reverb |
| a key's pan | L30 to 30R | L50 to 50R, RND, ALT |

A JD-990 takes a JD-800's Data Sets and converts them itself, at the JD-800's temporary places alone: the
temporary patch in patch and rhythm mode, the multi-mode parts' patches (into its parts 1 to 5) in performance mode,
the temporary special setup in any; to the JD-800's memory, system, parts and display it answers an address error,
and it answers no request of the JD-800's model.  So a patch of a JD-800's bank reaches a JD-990 as its own Data
Sets at the temporary patch's place, in messages of 256 data bytes at most, which is the host's to do: the library
gives a file's patches as the JD-800's Data Sets where the file has them.  What the JD-990 makes of them is its own
conversion: what the two share is copied; key ranges are put in its order and a low limit above its high one
brought down to it; portamento stays on only where solo is on; the LFO waveforms are renumbered; the JD-800's
lever, aftertouch and LFO choices become controller destinations and depths (controller 1 the modulation,
controller 2 the aftertouch) and LFO depths; what a JD-800 has not is set to a fixed value (pan at the centre, the
structures the first type, no FXM, the pitch envelope's depth +12).  A special setup becomes a rhythm setup named
"JD-800 Drum Set", its chorus, delay and reverb those of the rhythm setup it replaces.

## The JV-1080

`jv1080`: model ID `6A`, four-byte addresses, a unit a byte of the message; a parameter's `bits` are its value's.
Groups `1-1` the system, `1-2` a performance, `1-3` a patch (the common and four tones) and `1-4` a rhythm set (the
common and keys 35 to 98).  Its records are packed: a patch's 401 bytes and a rhythm set's 2699 on an SR-JV80
board, and those and a performance's 245 on a DATA card and in the battery memory (`formats.md`).

## The JV-2080

`jv2080`: model ID `6A`, the JV-1080's, and the JV-1080's map with more at the end of each block: the system's
common is 98 units (the clock's tempo, the preview's PHRASE mode, and the XP-80's keyboard, pedals, bank select
groups and arpeggio, which the JV-2080 keeps and ignores), a performance's common 68 (the keyboard mode, its clock
source, the EFX-B and EFX-C sources), a part 26 (the XP-80's octave shift, local and transmit settings, then which
EFX the part goes to), a patch's common 74 (its clock source and category).  The tone and the rhythm set are the
JV-1080's; the outputs are MIX, DIR1 and DIR2.  The manual's map gives no card areas, but the machine answers
requests at the JV-1080's with a card in, so they are kept.  Parameters the JV-1080 has keep its map's names.  Its
records are the JV-1080's bytes (`maps/records/jv2080.json`); its battery memory keeps them (`formats.md`).

## The XV-5080 and XV-3080

`xv5080`, `xv3080`: model ID `00 10` both, four-byte addresses, a unit a byte of the message; a parameter's `bits`
are its value's, or a nibble's where it is sent in nibbles.  Groups `1-1` the system, `1-2` a performance (its
common, MFX, chorus, reverb, sixteen channels' MIDI and its parts), `1-3-1` a patch (common, MFX, chorus, reverb,
tone mix table, four tones, and the XV-5080's 88 split keys) and `1-3-2` a rhythm set (common, MFX, chorus, reverb
and keys 21 to 108).  The XV-3080's map is the XV-5080's without the system's equalizer, parts 17 to 32 and the
split keys.  Their records are packed from the high bit (`formats.md`, "Roland wave expansion boards and cards" and
"Battery memories"): a patch's 574 bytes, a rhythm set's 10808 and a performance's 926.

## The Fantom

`fantom`: model ID `00 10`, the XVs'; four-byte addresses.  Groups `fa-setup`, `fa-system`, `fa-performance` (its
common, three MFX, chorus, reverb, sixteen channels' MIDI, sixteen parts, sixteen zones and a controller),
`fa-multitimbre` (the same without zones and controller), `fa-patch` (an XV's patch and a controller) and
`fa-rhythm` (an XV's rhythm set and a controller).  Its records are packed as the XVs' (`formats.md`, "Battery
memories"), with the three MFX together after the common, a part's parameters from the decay time offset on
starting on a byte (the 22 bytes of an XV's part, then 14), and a zone's six control switches on its last byte.

It is read from the owner's manual and its MIDI implementation, its texts from the manual's parameter lists and,
where the manual is silent, from the unit's own panel and firmware.  A Wave Group Type is INT, SR-JV80 or SRX; a
fourth value fits the field and plays nothing (NONE).  A board's group ID is its own number, not its socket's.  The
Output Assigns give the steps the panel takes as `values`: a part's MFX, A, B, 1 to 4 and PATCH (a patch's and a
rhythm set's TONE; a tone's has neither), the effects' A and B; the other values (C, D, 5 to 8) stay in the range and
can be sent.  A controller source's value 32 is a hole and the specials follow CC95.  Each pair of lower and upper ends
(the keys, the velocities, the D Beam) stops at the other.  Pitch Bend Range Down is shown negative, Voice Reserve 64
reads FUL and a Patch Transmit Channel's 16 and 17 read Rx Ch and OFF.

## The Fantom-XR

`fantomxr`: model ID `00 6B`, which the Fantom-X6, X7, X8 (`fantomx`) and the Fantom-S (`fantoms`) share; four-byte
addresses, a value of more than one unit in nibbles.

**From the XR's manual's MIDI implementation**: the setup at `01`, the system at `02` (`xr-system`: its common,
mastering and external input), the performance at `10` (`xr-performance`: its common, three MFX, chorus, reverb,
sixteen channels' MIDI, sixteen parts and a controller), each part's patch and rhythm set from `11 00`, a part every
`00 20` and the rhythm set `00 10` into it (`xr-patch`, `xr-rhythm`), the performance mode's arpeggio, chord and
rhythm group at `1E 01` to `1E 03` and the patch mode's at `1E 11` to `1E 13` (`xr-arpeggio`, `xr-chord`,
`xr-rhythm-group`), and the patch mode's patch and rhythm set at `1F`.  A patch and a rhythm set have the Fantom's
blocks at its places but for its controller, the chorus with twenty parameters, a tone with the step LFO's type and
sixteen steps after its LFOs, a rhythm key with two more at its end.  The manual names a temporary rhythm pattern at
`1E 00 00 00` but prints no block for it (see the user memory below).
The places it reserves keep their bits and no range, each named by its offset ("(reserved 0x0e)"), the keyboards'
parameters among them (the setup's pad patch, the patch mode's effect sources, transpose and octave shift, the pad
patch's channel, which `fantomx` has).  It has no zones and one patch-mode part.  It has no packed records.
A rhythm group's key Mode is 0 to 3 where the manual prints 2 and 3: an XR keeps 0 and 1 from a Data Set, shows them
on its panel as PTN START and plays them so (its factory groups have 0 at the keys past the twelfth).  What the
keyboards' map names in the group (a name of sixteen characters, a recommended rhythm set, a note for each key) an XR
keeps but neither shows past the name's twelfth character nor plays, so those places stay reserved.

**From Roland's Fantom-X Editor**, which the manuals leave out, read from the editor's script and answered by an XR:
- the information block at `0F 00` (`xr-system-information`): a Data Request to one of its places asks for a list (of
  the boards, the names of a bank, the samples), its four size bytes the question, and is answered by a Data Set for
  each entry; `PC Mode Request` (`7F 00`) 1 enters PC mode and 0 leaves it, and the unit sends `PC Mode Result` as it
  does; `Write Command` (`10 01`, from Roland's Fantom-X Librarian, which sends it after its data and before leaving
  PC mode) 1, while PC mode is on, has the unit write its whole user memory to its internal disk, which a Data Set
  into the user memory does not: an XR that is switched off without it loses those writes;
- the sample editing block at `0F 01` (`xr-sample-edit`: select, modify, preview, the wave reader and unload, each its
  own row) and the selected sample's parameters at `0F 02` (`xr-sample`: its name, points, beat points and the rest);
- the multisample banks, user at `60` and card at `68`, 128 multisamples each `00 02 00 00` apart (`xr-multisample`:
  its name and a wave for each of 128 keys).  The editor gives these blocks their sizes and their parameters in order
  but not their offsets, which are taken in that order (they fill the sizes); it reads their names through the
  information block, and the unit has not been seen to answer at those addresses;
- the patch category's names, spelled as the manual's Patch Search list (the editor's are in capitals), and the pitch
  bend range down's display, which the manual gives as ranges.

**The user memory**, as Roland's Fantom-X Librarian reads it from an XR, each record laid out as the temporary one of
its kind and as many as the XR's manual's specifications give: 64 performances at `20 nn`, 256 patches at `30 nn` and
`31 nn`, 32 rhythm sets from `40 00` every `00 10`, 64 chord forms from `50 00 00 00` every `00 00 02 00`, 128
arpeggio styles at `51 nn`, 32 rhythm groups at `58 00 nn`.  The rhythm patterns, which the manuals do not print and
the editor leaves out, come from the librarian alone, checked against the unit's answers: the temporary one at
`1E 00 00 00` and 256 user ones, 128 at `59 nn 00 00` and 128 at `5A nn 00 00` (`xr-rhythm-pattern`).  A pattern is
a common block of 18 units (the end step, 1 to 32, in nibbles, and a name of 16 characters) and sixteen rows of 66 at
`00 10 00` on, each a note (0 to 127, 128 for an unused row, in nibbles) and 32 steps of two nibbles (0 off, 1 to 127
the velocity).  The unit answered for the temporary and the first and last user pattern, and not for a 17th row.  The
user arpeggio's name is 16 characters where the manual prints 12 and reserves the rest, and is read so (the
temporary arpeggio shares the block).  The unit takes Data Sets into the user memory only in PC
mode; it answers Data Requests there in either.  The map cannot say so, and keeps them as any other areas.

Where the editor and the XR's manual differ, the manual's reading is kept: Sound Mode 0 to 4 (the editor's 0 to 5
has the keyboards' PIANO), the MFX's, chorus's and reverb's Output Assign 0 to 3 (the editor's 0 to 1), the setup's
52 units (the editor's 20 and then 22 at `14`), the performance controller's 88 (the editor's 31, of three
switches).

## The Fantom-X6, X7 and X8

`fantomx`: model ID `00 6B`, the XR's, the same addresses and units; its blocks named `fx-` as the XR's are `xr-`.

**From the keyboards' owner's manual's MIDI implementation** (its whole map, model `00 6B`), the XR's map and in its
reserved places and beyond them:
- the setup's pad patch (`07` to `09`, the patch the setup's `04` to `06`, the Kbd patch), the patch mode's chorus and
  reverb source, transpose and octave shift (`10` to `13`), the D Beam and knob selects (`14`, `15`), the bender and
  modulation's, beam's and knob's part selects (`2C` to `2E`); Sound Mode 0 to 5 with PIANO;
- the system: its common's Kbd and pad patch channels (`0A`, `0B`), and the system controller at `02 00 40 00`
  (`fx-system-controller`, 76 units: program change and bank select transmit, the keyboard's and pads' velocity and
  sensitivity, the pedals, the D Beam, the knobs and switches, the pads' notes and velocities);
- the performance's sixteen zones at `00 50` (`fx-performance-zone`: the external bank, program, level and pan, the
  keyboard range, the controllers each zone takes), a part's keyboard range and fade widths reserved in their place;
  the performance controller whole (`fx-performance-controller`, 88 units: the D Beam, knobs, switches, the arpeggio's
  zone, the pads' channel and their notes and velocities);
- the arpeggio's and the rhythm group's names of sixteen characters, the chord pattern's too; the rhythm group's
  recommended rhythm set and its sixteen pads (mode, note or pattern each);
- the patch mode's second part, the pads', its patch at `1F 20` and rhythm set at `1F 30`.

Where the manual prints a slip, the map reads: a performance MFX's type 0 to 78, the manual's range, without the
display of 0 to 127 under it; the performance controller's Beam Trigger Pad 1 to 16 for its 0 to 15, as the
system controller's.  What the editor and the XR's manual disagree on, the keyboards' manual settles: Sound Mode has
PIANO, the setup is 52 units and the controller 88; a zone's `19` and `1A`, which the editor names Control Switch 1
and 2, stay reserved.

**From Roland's Fantom-X Editor**, as in `fantomxr`: the information block (`fx-system-information`, PC mode at
`7F 00`), the sample editing and sample blocks (`fx-sample-edit`, `fx-sample`), the user and card multisample banks
(`fx-multisample`), the patch category's names and the pitch bend range down's display.  The editor's script is one
for the keyboards and the XR, model `00 6B` alike, and these blocks were read from it; the unit's answers to them were
seen from an XR alone.  Program 2.10 alone answers the information block's `0F xx` and `7F xx` entries (the sample memory,
PC mode), the sample blocks and the card multisamples; program 1.07 answers the Fantom-S's subset (`fantoms`).  The map
cannot carry a version, so the whole is kept here.

**The user memory** as the XR's, the counts the keyboards' manual's specifications give (the same): 64 performances,
256 patches, 32 rhythm sets, 64 chord forms, 128 arpeggio styles, 32 rhythm groups, and the XR's rhythm patterns (`fx-rhythm-pattern`, the temporary one and 256 user
ones, as read from an XR).  Each record is laid out as the
temporary one, so a performance has its zones; the librarian's reading of it was seen from an XR alone, which keeps
none.  PC mode gates the Data Sets into it as on the XR.

**Its packed records** (`maps/records/fantomx.json`) are the records of a Fantom-X's or an XR's `.svd`
(`formats.md`, "Fantom-X files"), from each byte's top bit, a block from a byte: the system's common, mastering and
external input (the controller not read); a performance's common, its three MFX together, chorus, reverb, MIDI, parts
(two bits first, the reserved `02` and `03` not kept, the decay time offset on from a byte), zones (the control switches
from a byte) and controller; a patch's and a rhythm set's blocks as the XVs' in order; the arpeggio styles, chord forms,
rhythm groups, rhythm patterns and multisamples.  Each was checked against the unit's answers to Data Requests, the
XR's and the X6's.  A Fantom-S's file is read by them too: its parameters lie at the same bits, the S's own in
the places this map reserves, and its controller ends at the recommended tempo, so the two units after it, the X's
rolled chord and its type, are none of the S's.

## The Fantom-S and S88

`fantoms`: model ID `00 6B`, the Fantom-X's and XR's, the same addresses and units; its blocks named `fs-`.  The
temporary areas are from the MIDI implementation of its Parameter List (Roland printed it apart from the owner's
manual).  The rest is the unit's own answers to Data Requests, in the same shape as the Fantom-X's (the blocks of
`fantomx`, named `fs-` where the S's layout differs: the setup, the system and performance controllers):
- the temporary rhythm pattern at `1E 00 00 00` and the user area, 64 performances, 256 patches, 32 rhythm sets, 64
  chord forms, 128 arpeggio styles with names of 16 characters, 32 rhythm groups, 256 rhythm patterns (`fs-rhythm-pattern`)
  and 128 multisamples at `60` (`fs-multisample`: a name of 12 units and a wave for each of 128 keys), each the size
  asked and nothing past the last record.  The user area is written only from the unit's Librarian mode, which no
  message shows; the map keeps it as any other areas;
- the information block at `0F 00` (`fs-system-information`), its subset alone: the boards at `00 00`, the waves at
  `01 00` to `01 02`, and the counts and names of the performances, patches, rhythm sets, multisamples and samples at
  `02 00`/`02` to `07 00`/`02`, each the Fantom-X's query.
It has no sample editing or sample blocks, no PC mode, sample memory or card multisamples: the unit does not answer
them.  The map has no packed records: a Fantom-S's `.svd` is the Fantom-X's file, read by `fantomx`'s
(`formats.md`, "Fantom-X files"), whose reserved places in the performance controller (`0D`, `21`, `22`) keep the
bits of the S's arpeggio and pattern switch, pad set and base note.

Its map is the Fantom-X's but for: a setup of 47 units, with an arpeggio and pattern switch at `16` and nothing past
the knob part select at `2E`; a performance controller of 86, with an arpeggio and pattern switch at `0D` and the pad
set and base note at `21` and `22`, the system controller's pad set and base note at `1A` and `1B` likewise; the
shorter lists of the pedal's, D Beam's and knobs' assigns; the performance MFX's types 0 to 127 as the rest.  Sound
Mode is 0 to 5, PIANO the S88's alone (marked so, and in the map as a note).  The D Beam Select is printed 0 to 5 with
four names, and is kept as printed.  Its Parameter List names the temporary rhythm pattern at `1E 00 00 00` and prints no block for it, nor lists user
rhythm patterns: the unit's answers give them, in the X's layout.

## The S-700 series

`s760`, `s770`, `s750`, `sp700`: model ID `34`, four-byte addresses, every value in nibbles, the high one first.  A
block is the start of the disk's record of the same name (`formats.md`, "The lists") a nibble a unit: the volume's
name (16 bytes, 32 units), a performance's and a patch's first 256 bytes, a partial's 128, a sample's 48.  A parameter
at offset *n* is in the record's byte *n* / 2.  The S-750 takes the S-770's map; the S-760 adds the extended
performance and partial, the SP-700 the extended performance.

## The S-550 and S-330

`s550`, `s330`: model ID `1E` both, four-byte addresses, every value in nibbles, the high one first.  Blocks
`s550-patch` (512 units), `s550-function` (1024), `s550-midi` (512) and `s550-tone` (256); areas: the patches from
`00 00 00 00`, a patch every `00 00 04 00` (32 on the S-550, 16 on the S-330), the function parameters at
`00 01 00 00`, the MIDI parameters at `00 02 00 00`, the tones from `00 03 00 00`, a tone every `00 00 02 00` (64 and
32).  The wave data from `01 00 00 00` (banks A to D, `01 20`, `01 40`, `01 60`, each of 18 segments of
`00 01 40 00` units, a sample's 12 bits in two) and the switches at `00 04 00 00` are not in the map.

The S-330's map is the S-550's but for: no External Controller and no second block's disk label in the function
parameters, an Output Mode at `05 5E` in their place; the Multi Patch Numbers 0 to 15; tone numbers 0 to 31 where
the S-550's run to 63; the Orig Key Number to 108.  Where its manual prints the tone's `00 42` as a second TVA LFO
Depth, the map takes the S-550's OSC LFO Depth.  The S-550's manual prints tone numbers 0 to 31 too, but its 64
tones are numbered 0 to 63 in its patches and tones, as the running unit answers.

## The V-Synth and V-Synth XT

`vsynthxt`, the V-Synth's (version 2) and the V-Synth XT's, one map: model ID `00 53` (the XT's MIDI implementation
prints the V-Synth's ID), four-byte
addresses, a unit a byte of the message; a value of more than one unit is in nibbles, the high one first (the master
tune, a patch's tempo, the MFX, COSM and scale tune parameters, a step's velocity, an oscillator's start offset).
Areas: the setup at `01 00 00 00`, the system at `02 00 00 00` (its common, controller and, on the XT, controller 2
at `00 00 00`, `00 40 00` and `00 50 00` within it), the 16 temporary patches at `10 nn 00 00` and the 512 user
patches from `20 00 00 00`, a patch every `00 01 00 00`.  A patch's blocks lie at their places within it: common
`00 00 00`, MFX `00 02 00`, chorus `00 04 00`, reverb `00 06 00`, controller `00 08 00` (the XT's controller 2 at
`00 09 00` and step modulator at `00 0A 00`), then 16 zones each of an oscillator from `00 10 00`, an envelope (13
envelopes in 169 units) from `00 20 00` every `00 02 00`, an LFO (5) from `00 40 00`, COSM 1 from `00 50 00`, COSM 2
from `00 60 00`, and 16 arpeggio notes from `00 70 00`.

**From the V-Synth XT's MIDI implementation** (2005).  The V-Synth's version 2 has none of its own (its owner's manual
of 2002 prints version 1's, which lacks the step modulator, the further analog waveforms and the second controllers);
the version 2 V-Synth and the XT run one program, so the XT's map serves both.

Where the manual leaves a name to the reader the map names it: each track of the step modulator has its own "Loop
Switch", which the manual prints unnumbered ("Track 1 Loop Switch" to "Track 4 Loop Switch" here), and the XT's
"Analog Wavefrom" is "Analog Waveform".  An MFX's and a COSM's parameters have the ranges and texts of their type,
which the implementation does not print; the map carries the one range it prints for them (12768 to 52768, shown
-20000 to +20000).

## The M1R and M1R EX

`m1r`, `m1rex`: format `korg`, model ID `19`, the program (143 bytes), combination (124) and global data (861: the
global settings, then four drum kits of 30 keys of 7) records of the M1's owner's manual's MIDI data format, each
parameter with the page and position of its parameter change (`41`) in each oscillator mode or combination type.  The
values' names (`names`) are the lists `name_values` lays out: runs `[from, count, first]` of a list from the value
`from` on.

The M1R EX's map is the M1R's but for its multisounds and drum sounds: 190 multisounds (the M1's 100, then the EX's
90) and 85 drum sounds (the M1's 44, then 41), as its panel lists them and its program ROM names them; a card's
multisounds are numbered after them, from 190, and its drum sounds from 86.  An oscillator's multisound is stored in
eight bits, its eighth not in its byte: `high` is `[offset, bit]`, the byte and bit that hold it (byte 11, bit 4 for
OSC1 and bit 6 for OSC2, the bits beside the program's Assign and Hold).  `stored` gives the stored number of each run
of values, `[from, count, stored first]`: 0-99 as themselves, the EX's 100-189 as 128-217, a card's 0-27 as 100-127,
which is where the M1R keeps a card's multisounds too.  The unit reads a stored 228-255 as 100-127 again.  The
parameter change carries the number as the panel shows it, 0-189 and a card's from 190, not as it is stored.  A
DRUMS program's kit (0-3) is the same byte, its eighth bit clear.  The combination's and the global data's records
are the M1R's; the effect types are the M1R's 34.

**Checked on the unit running in emulation:** a factory program's EX multisounds read from its dump as its panel
names them; an EX multisound, a base one and a card's set by the parameter change and read back from the dump with
their eighth bits, the LCD showing each (140, 007, C02); a kit key set to drum sound 85 and read back.

## The 03R/W

`03rw`: format `korg`, model ID `30`, the 03R/W's program (172 bytes), combination (128), global data (21), drum kits
(840: two kits of 60 keys of 7) and MULTI mode's setup (29: its effects) records, each with its dump and request
(`40`/`10`, `49`/`19`, `51`/`0E`, `52`/`0D`, `55`/`06`; the last three with a zero byte before the data).  Its banks
are A (internal, the one: `internal_banks`), G (ROM), C and D (a card), numbered as a write request and bank select
LSB give them; `rom_banks`
describes G: 129 General MIDI programs numbered from 1, chosen in PROG mode by bank select MSB 0, LSB 1 and a program
change (G129, the GM drum program, by MSB 3E, LSB 0 alone: `last`), read like any program but never written.
`modes` names the mode data's numbers (0 COMBI, 1 EDIT COMBI, 2 PROG, 3 EDIT PROG, 4 MULTI, 5 GLOBAL).

MULTI mode's sixteen tracks are a record with no dump or request (`Multi Tracks`, 208 bytes: no message carries them
whole): a combination timbre's eleven bytes each (program, transpose, detune, pan, the program change filter, and the
channel byte's fourth bit, set for OFF), then the tracks' bend ranges and their levels, sixteen bytes each, as the unit
holds them in its memory.  Their parameter changes are table 9 of the owner's manual, taken in MULTI mode alone: the
record's `mode` names the mode data's number the unit must be in.  A track's program takes its number one more, 0
turning the track off; the track's switch has no number of its own and goes as its program's (`change_on`: off as 0,
on as the program).  A track's level byte (11 n + 1, 127), its key and velocity windows and its channel (the track's
own) have no change and are left out.

A parameter's `change` is its number in the parameter change (`41`, the number in two bytes, low seven bits first,
then the value in two), as tables 6 and 7 of the owner's manual number them; a program's second oscillator's are the
first's 65 on, and where the program's oscillator mode decides whether a parameter takes it, `change` is by mode
(`single`, `double`, `drums`).  A combination timbre's program takes its number one more (`change_bias`): 0 turns the
timbre off.  A switch-and-polarity value (an envelope time's keyboard or velocity control) goes as -1, 0 or +1.  The
names of multisounds (255), drum sounds (114), effect types (48), the DRUMS program's kits and bank G's programs are
the unit's own lists.

**From the owner's manual's MIDI implementation (pp. 122-131), checked on the unit running in emulation**: every
parameter with a parameter change was sent in each oscillator mode, and in the combination, and read back from the
edit buffer's dump.  Where the manual and the unit differ the map follows the unit:
- The program dump is 172 bytes, the 01/W's own layout with its waveshaping bytes (82-86 and 133-137) kept at zero;
  the manual's table 1 prints 164 bytes with those left out and every later offset moved down (its 83-86 are the unit's
  87-90, its effects at 135 the unit's 143).  The dumps of all programs and of all data are sized by 172 too.
- The parameter change's number is two bytes, not the one the manual prints (the program's run to 179).
- A switch-and-polarity value is -1, 0, +1, as stored; the timbre's program change one more than the value.
- A drum key's level and decay run -99 to +99 (the manual: -50 to +50) and its sound 1-114 the unit's own (the
  manual: 01-6F, a card's from 70); its exclusive group takes a tenth value, SELF.
- An effect's parameters 1 to 7 by the change (151-179, 112-140) are the type's own in its keys' order, balances
  apart (167, 168 and 128, 129), so the map leaves them to the dump; the type's other values take their changes.
- The device inquiry gets no answer.
- The parameter change is taken in MULTI mode too, every number of table 9 (the manual's receive table lists it for
  COMBI and PROG alone, and says MIDI cannot set a track's program change filter or MULTI's effects): each value read
  back from the unit's memory.

## The Wavestation A/D and SR

`wsad`, `wssr`: format `korg`, model ID `28`, the records of the A/D's Performance Notes and the SR's Reference Guide
(Appendix 4 of each, "MIDI System Exclusive Format"), one map a unit: the SR's banks are twelve (RAM1, RAM2, ROM11,
CARD, RAM3, ROM4 to ROM10) where the A/D's are five (RAM1, RAM2, ROM, CARD, RAM3), its values' names are its LCD's
short ones, and it has records of its own (global 61, multisets 62, performance map 60).  The records' layouts are
the same on both.  A block's offsets count the dump's bytes after its nibbles are joined (each byte sent low nibble
first); a value of two or four bytes is high byte first.

| record | dump, request | bytes | what |
|---|---|---|---|
| Performance | `49`, `19` (bank, number) | 181 | name 16, effects 21, eight parts of 18 |
| Patch | `40`, `10` (bank, number) | 426 | name 16, the mix envelope and structure (to 90), four waves of 84 |
| Wave Sequences | `54`, `0C` (bank) | 8784 | 32 sequences of 16, a pool of 501 steps of 16, 32 names of 8 |
| Multisets | `55` with `5E` (and the SR's `62`), `06` | 1377 | 16 multisets of 86 (the SR's `62`: 32, their names and outputs, 3778) |
| Global | `51` with `5C` (and the SR's `61`), `0E` | 34, 20, 9 | the global page, its expansion, the SR's |
| User Scales | `5A`, `08` | 145 | 12 scales of 12 |
| Performance Map | `5D` with `5F` (and the SR's `60`), `07` | 257 | 128 programs of 2 |
| All Patches, All Performances | `4C`, `1C`; `4D`, `1D` (bank) | 14910, 9050 | a bank's 35 or 50 |
| All Data | `50`, `0F` | 67301 | global, multisets, scales, map, RAM1 and RAM2's performances, patches, sequences |

A parameter's `change` is its number for the parameter change (`41` below 380, `42` to 406, the SR's `43` from 407),
whose value goes as text: the unit reads the number in it (a value's name is not read), the value less `change_offset`
where there is one (a 1-based display: a part, a scale key, a channel, a sequence's loop and start steps; the effect
programs' list numbers), times `change_scale` (a wave's keyboard tracking, kept as half the number shown).  `select`
lists the changes that pick what a change reaches, sent first: the part (56, 1-8), the wave (79, 0-3 for A-D), the
multiset (28) and its channel (30), the scale (256), the program of the performance map (24), the wave sequence (the
wave A of the patch edited set to it, 147 and 148) and its step (178).  A select's value may be `{"entry": k}`, the
number of the group entry it is in plus k; `{"bank": 0}`, the record's bank; `{"step": 0}`, the step's place in its
sequence (the unit takes a step only when the number changes, so another goes first).  `spread` puts a value's bits in
more than one place, high part first, `[offset, shift, width]` each (an effect's mod amount: its sign bit with the
programs).  `special` names some values of a range (`--`, `OFF`, `INF`); `derived` marks what the unit works out from
other parameters (the mix envelope's counts and slopes, a sequence's links and times, a step's mod index); `keyboard`
the keyboard's parameters the rack units keep but do not use; `link` what changes the MIDI link itself (the global
channel, MIDI PARAM ENABLE); `loads` what changes the record's shape (the structure, a bank, a wave's number).

A record's `edit` says where a change goes: `buffer`, the edit buffer, which `commit` (`1A`, `11`, with the record's
bank and number) writes to its place, a request sending the stored record (the SR asks first: +1/YES on its panel);
`memory`, the record itself; `panel`, an edit buffer the unit writes from its WRITE page only, with no command over MIDI.
`with` lists the dumps that come after the record's, `of` the record a dump is another form of: `5D` and `55` read
RAM3 (and on the SR ROM4 to ROM10) as ROM (ROM11), `5F` and `5E` keep RAM3, the SR's `60` and `62` all of them.

**From the manuals, checked against the running units.**  The ranges and value names are each unit's own, from the
list its OS keeps for the parameter change; where the manuals and the units differ the units win:
- A wave sequence is 16 bytes, the step 16 (the manuals' C structures, summed, give 8816 bytes; the dump is 8784).
- The expanded global record is 20 bytes on both (the A/D's notes list 19); the SR's ninth global byte, the guide's
  spare, is KSD on its pages, and does not take a change.  The SR's `62` is 3778 bytes, two more than its structure.
- The A/D's part mode byte uses bit 6 for RAM3 (the SR bits 6-7 for its bank groups); the patch's Bank_Exp bits 0-3
  (and on the SR 4-7) the same for the waves' wave sequences.
- A wave's number is 0-31 for the bank's wave sequences and from 32 for the waves; past 396 the rest goes to the wave's
  expansion byte (to 517 on the A/D, whose last two waves are its audio inputs).  A step's wave number keeps a ROM
  flag in bit 15, and an expansion wave's coarse tune plus 72.
- The effects block, which the manuals leave as 21 bytes: placement and the two programs in bytes 0-1, mix 3 and 4
  (kept as 11 less the value), the mod sources and amounts in bytes 2-4, each effect's eight parameter bytes from 5 and
  13, which the map leaves as bytes.
- The text of a parameter change is read as a number, not as the name the manuals' examples suggest.
- The A/D's OS keeps no names for some lists the SR's names, the same parameter over the same range: a wave's LFO
  shapes and sync, a part's play mode, key mode and unison priority, a sequence's loop direction.  The A/D's map takes
  the SR's names there (its manual's EDIT LFO page lists the shapes in the same order).

Every parameter with a change was sent to the running unit and read back from its dump: on the A/D the performance's
145, the patch's 342, the global 23 and expanded 24, the performance map's 256, the wave sequence's 55 (the first
sequence and its eight steps); on the SR the performance's 145, the patch's 342, the global 19, expanded 6 and SR 7
(KSD not taken), the performance map's 256, the wave sequence's 55.  The multisets' and scales' changes are in the map
from the manuals and the units' lists but not read back: they wait for the panel's write.  Each record kind was dumped
from each unit and its every bit is a parameter of the map.

