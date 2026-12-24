#!/bin/sh
# check-fpu.sh FILE...: fails if any linked Mill or Plug-In ELF (a .gdb file) holds a 68881 or
# 68882 instruction. Many color Macs have no FPU (the LC, LC II, LC III, IIsi, Color Classic),
# so no code in Mill may need one. Run it in the Retro68 image, which has the objdump.
status=0
for f in "$@"; do
	hits=$(m68k-apple-macos-objdump -d "$f" | grep -E '^ +[0-9a-f]+:	f[23][0-9a-f]{2} .*	f[a-z]+')
	if [ -n "$hits" ]; then
		echo "$f has FPU instructions:"
		echo "$hits" | head -20
		status=1
	fi
done
[ $status = 0 ] && echo "check-fpu: no FPU instructions in $# files"
exit $status
