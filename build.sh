#!/bin/sh
# Builds RomDump, RomDumpUI with its icon, and More into build/ with the Bebbo
# toolchain and the NDK 3.2 headers.
cd "$(dirname "$0")" || exit 1
N=${NDK:-$HOME/amiga/AmigaOS/AmigaOS3.2/NDK3.2}
PATH=/opt/amiga/bin:$PATH
mkdir -p build/gen
python3 src/gen/genstubs.py "$N" > build/gen/stubs.h || exit 1
python3 src/gen/genstubs.py "$N" gui > build/gen/uistubs.h || exit 1
for T in RomDump RomDumpUI More; do
    m68k-amigaos-gcc -Os -m68000 -noixemul -nostdlib -nostartfiles -fno-builtin \
        -fomit-frame-pointer -fno-toplevel-reorder -Wall -Wextra -Wno-pointer-sign -Wno-array-bounds \
        -Ibuild -Isrc/gen -I"$N/Include_H" -Isrc -o build/$T src/$T.c || exit 1
done
python3 src/gen/mkicon.py build/RomDumpUI.info || exit 1
ls -l build/RomDump build/RomDumpUI build/RomDumpUI.info build/More
