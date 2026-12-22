#!/bin/sh
# Builds everything and runs the tests. "tests/run.sh host" leaves out the
# emulator, which needs the ROMs described in tests/roms/README.md.
cd "$(dirname "$0")/.." || exit 1
./build.sh >/dev/null || exit 1
${HOSTCC:-cc} -Wall -Wextra -o build/chip_test tests/chip_test.c && build/chip_test || exit 1
[ "$1" = host ] || python3 tests/emu_test.py
