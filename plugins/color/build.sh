#!/bin/sh
# Build Color Images with Retro68 (the same pinned image as Mill): build/Color Images.bin, a
# MacBinary Plug-In file for the "Mill Plug-Ins" folder.
set -e
cd "$(dirname "$0")"
mkdir -p build
tr '\n' '\r' < ../../LICENSE > build/License.txt     # a Mac TEXT resource has CR line ends
tr '\n' '\r' < about.txt > build/About.txt
cp "Color Images.r" build/
exec docker run --rm --network none --platform linux/amd64 -v "$PWD/../..":/mill -w /mill/plugins/color \
	ghcr.io/autc04/retro68@sha256:dd923969100f408943f73c9618b3c7628686aae819583eecb0ddd1837da6943c sh -c '
	set -e
	CC="m68k-apple-macos-gcc -m68000 -Os -Wall -I/mill/sdk/Interfaces -ffunction-sections"
	$CC -c /mill/sdk/Glue/MillGlue.c -o build/glue.o
	O=build/glue.o
	# the stage runs only on a Mac with Color QuickDraw, which has a 68020 or later
	for f in Plugin stage icons; do F=; [ $f = Plugin ] || F=-m68020; $CC $F -c $f.c -o build/$f.o; O="$O build/$f.o"; done
	m68k-apple-macos-gcc -m68000 $O -o "build/Color Images.flt" -Wl,--mac-flat -Wl,-eMILLMAIN -Wl,--gc-sections -nostartfiles
	m68k-apple-macos-size -t $O
	cd build && Rez -I/Retro68-build/toolchain/m68k-apple-macos/RIncludes -I/mill/sdk/Interfaces "Color Images.r" -o "Color Images.bin" -t MPlg -c MiLL --cc "Color Images.bin"
	ls -l "Color Images.flt" *.bin'
