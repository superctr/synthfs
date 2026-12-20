# Copyright 2026 Ian Karlsson
# synthfs, the command line, on images made here: a FAT floppy changed and read back, a file of exclusive messages
set -u
synthfs=$1
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
cd "$dir" || exit 1
failures=0
check() {
	if ! eval "$1"; then
		echo "failed: $1" >&2
		failures=$((failures + 1))
	fi
}

# a FAT floppy: a file put in, a directory made, the file moved into it and named anew, read back
check '"$synthfs" create -l TEST fat 720K fat.img'
printf 'hello\n' > a.txt
check '"$synthfs" add fat.img a.txt'
check '"$synthfs" mkdir fat.img SUB'
check '"$synthfs" mv fat.img a.txt SUB/B.TXT'
check '[ "$("$synthfs" ls fat.img)" = "$(printf "FAT            floppy 1 directory 1 file  fat.img  TEST\n  directory      1  SUB             ")" ]'
check '"$synthfs" ls -l fat.img | grep -q "^    file           1  B.TXT             6 bytes$"'
check '[ "$("$synthfs" export fat.img SUB/B.TXT)" = hello ]'
check '[ "$("$synthfs" export fat.img -t raw /SUB/./../SUB/file:1)" = hello ]'
check '"$synthfs" info fat.img SUB/B.TXT | grep -q "^exports      raw$"'
check '! "$synthfs" rm fat.img NONE 2> /dev/null'
check '! "$synthfs" export fat.img -o a.txt SUB/B.TXT 2> /dev/null'
# a VHD of it and back
check '"$synthfs" convert fat.img fat.vhd > /dev/null && "$synthfs" convert fat.vhd back.img > /dev/null && cmp -s fat.img back.img'
check '[ "$("$synthfs" scan fat.vhd)" = "FAT            floppy 1 directory 1 file  fat.vhd  TEST" ]'

# the shell: piped, no prompt; it stands where cd puts it, and stops at the first command that fails
out=$(printf 'cd SUB\npwd\nls -d B.TXT\n# a comment\nrm B.TXT\nls\n' | "$synthfs" shell -w fat.img)
check '[ "$out" = "$(printf "/SUB\nfile           1  B.TXT             6 bytes\ndirectory      1  SUB             ")" ]'
check '! printf "ls\nrm NONE\npwd\n" | "$synthfs" shell -w fat.img > out.txt 2> /dev/null'
check '[ $(wc -l < out.txt) = 2 ]'
check '! printf "mkdir X\n" | "$synthfs" shell fat.img 2> /dev/null'

# an S-760's sample as one Data Set: its name, the rest zero
units=""
sum=$((0x0C))
for c in $(printf 'SMP:Test        ' | od -An -tu1); do
	units+=$(printf '\\x%02x\\x%02x' $((c >> 4)) $((c & 15)))
	sum=$((sum + (c >> 4) + (c & 15)))
done
for k in $(seq 32); do
	units+='\x00\x00'
done
printf "\xf0\x41\x10\x34\x12\x00\x0c\x00\x00$units\\x$(printf %02x $(((128 - sum % 128) % 128)))\xf7" > one.syx
check '"$synthfs" ls one.syx | grep -q "^  sample         1  SMP:Test "'
check '"$synthfs" export one.syx -t syx -o again.syx / > /dev/null && cmp -s one.syx again.syx'
check '[ "$("$synthfs" export one.syx SMP:Test | wc -c)" = $(wc -c < one.syx) ]'
check '"$synthfs" export one.syx sample:1 -u -o twice.syx > /dev/null && "$synthfs" ls twice.syx | grep -q "1 sample"'

# a JD-990's DATA card: its key, a name, a patch named after its first byte; the patch as Data Sets is its 486
# parameters, eight messages: the common block in one, a tone in one or two by the rows of 128 addresses it crosses
head -c 32768 /dev/zero > jd.card
printf 'RolandJD-990E\xbaP\xaf''Test Card       ' | dd of=jd.card conv=notrunc status=none
printf 'Card Strings    ' | dd of=jd.card bs=1 seek=$((0x6D0 + 1)) conv=notrunc status=none
check '"$synthfs" scan jd.card | grep -q "^JD-990 .*card .*64 patches.*Test Card"'
check '"$synthfs" ls jd.card | grep -q "^  patch          1  Card Strings"'
check '"$synthfs" export jd.card -t syx -o jd.syx "Card Strings" > /dev/null && "$synthfs" ls jd.syx | grep -q "^  bank           1  Card Patch"'
check '[ $(wc -c < jd.syx) = $((486 + 8 * 11)) ]'

# an M1's PCM card, every byte XORed with one value: a drum sound of four words, written as a WAV file
{
	printf 'KORG\x0f\x00Drums     '
	printf '\0\0\0\0\0\0\0\0\x1c\0\0\0\x01\0\0\0\0\0\0\0\0\0\0\0\x22\0\0\0\x01\0\0\0'
	printf '\x01\0\x02\0\x03\0\x04\0''\0\0Kick      ''\0\0\x18\0\0\0\x1c\0\0\0\x1c\0\0\0'
	head -c 600 /dev/zero
} > drums.raw
python3 -c "import sys; sys.stdout.buffer.write(bytes(b ^ 0x5a for b in open('drums.raw', 'rb').read()))" > drums.m1
for f in drums.raw drums.m1; do
	check '"$synthfs" scan $f | grep -q "^Korg M1  *card   1 drum sound  $f  Drums$"'
	check '[ "$("$synthfs" export $f -t s16 Kick | od -An -tx1 | tr -d " ")" = 0100020003000400 ]'
done

# M1 memory cards made in a layout; an option no format has, named as typed; a Korg format on no card
check '"$synthfs" create -k songs korg-m1 32K songs.card && "$synthfs" scan songs.card | grep -q "^Korg M1  *card   1 bank 10 songs  songs.card$"'
check '! "$synthfs" create -k songs korg-01w 32K no.card 2> /dev/null'
check '! "$synthfs" create -k songs,sounds korg-m1 32K no.card 2> /dev/null'
check '"$synthfs" create -k songs,songs korg-m1 32K again.card && cmp -s songs.card again.card'
check '"$synthfs" create -k Sound korg-m1 32K no.card 2>&1 | grep -q "^Sound: " && [ ! -e no.card ]'
check '"$synthfs" create -m disk korg-m1 32K no.card 2>&1 | grep -q "memory card only"'

# a 01/W's memory card made, a program's dump put in, given a slot and a name, read back, and removed; a file of two
# dumps refused, one put in under a name of its own, one too long refused with nothing left
check '"$synthfs" create korg-01w 32K w.card'
cp w.card blank.card
{
	printf '\xf0\x42\x30\x2b\x40'
	printf '\0Piano  '
	head -c $((23 * 8 + 5)) /dev/zero
	printf '\xf7'
} > piano.syx
check '"$synthfs" add w.card piano.syx Programs'
check '"$synthfs" set w.card Programs/Piano number 12'
check '"$synthfs" set w.card Programs/Piano name Keys'
check '"$synthfs" ls -l w.card | grep -q "^    program       13  Keys              172 bytes$"'
check '"$synthfs" export w.card -o keys.syx Programs/Keys > /dev/null && [ $(wc -c < keys.syx) = 203 ]'
check '"$synthfs" rm w.card Programs/Keys && cmp -s w.card blank.card'
cat piano.syx piano.syx > two.syx
check '! "$synthfs" add w.card two.syx 2> /dev/null && cmp -s w.card blank.card'
check '"$synthfs" add -n Grand w.card piano.syx && "$synthfs" ls w.card Programs | grep -q "^  program  *1  Grand  "'
check '! "$synthfs" add -n "Far Too Long" w.card piano.syx 2> /dev/null && [ $("$synthfs" ls w.card Programs | grep -c program) = 1 ]'

if [ $failures != 0 ]; then
	echo "$failures failed" >&2
	exit 1
fi
echo "all passed"
