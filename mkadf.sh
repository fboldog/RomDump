#!/bin/sh
# Builds the bootable build/RomDump.adf. $1 overrides the output file.
# The AmigaDOS commands are copyrighted, so they come from your own disk: set
# CMDS to a folder with Copy, Type, Dir, List, Info and Echo in it.
I=${CMDS:?set CMDS to a folder with the AmigaDOS commands}
A=${1:-build/RomDump.adf}
B=$(dirname "$0")
rm -f "$A"
xdftool "$A" format ROMDUMP ffs + boot install + makedir C + makedir S \
    + write "$B/build/RomDump" + write "$B/build/RomDumpUI" \
    + write "$B/build/RomDumpUI.info" \
    + write "$B/disk/startup-sequence" S/Startup-Sequence + write "$B/build/More" C/More \
    + write "$I/Copy" C/Copy + write "$I/Type" C/Type + write "$I/Dir" C/Dir \
    + write "$I/List" C/List + write "$I/Info" C/Info + write "$I/Echo" C/Echo
