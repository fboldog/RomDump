## State (2026-12-22)

- `RomDumpUI` 1.0 is complete and tested in Amiberry. `RomDump` 1.1 is the older
  Shell tool, renamed from `MTecDump`.
- Moved here from [mtec-mastercard](https://github.com/fboldog/mtec-mastercard),
  whose history has the old `MTecDump/` versions. That repo keeps its own copy of
  `More.c` in `MTecPatch/`, because its test floppies use it.

## Files

| Path | |
|---|---|
| `src/RomDumpUI.c` | The window program |
| `src/chip.h` | Chip marking to size. Plain C, so it can be tested on the host |
| `src/RomDump.c` | The Shell tool |
| `src/More.c` | Pager for the floppy |
| `src/gen/genstubs.py` | Makes the library call stubs from the NDK's FD files. The `gui` argument adds the libraries only `RomDumpUI` opens |
| `src/gen/mkicon.py` | Draws `RomDumpUI.info`: classic image and GlowIcon in one file. Python only, no other packages |
| `disk/startup-sequence` | For the bootable floppy |
| `build.sh`, `mkadf.sh` | Build the programs and the floppy, into `build/` |
| `tests/run.sh` | Builds and runs all tests; `host` leaves out the emulator |
| `tests/chip_test.c` | Chip markings and their sizes |
| `tests/emu_test.py` | Dumps three cards' ROMs in Amiberry and compares them |
| `tests/amiberry.py` | Mouse, keyboard and screenshots for that test |
| `tests/roms/` | The ROMs it needs; ignored by git |

## Rules of the code

- No C library and no startup code: `-nostdlib`, 68000, Kickstart 2.0 (V37) API.
- The `jmp _start` asm must stay above every include. AmigaOS enters at the first
  byte of the first hunk.
- To call another library function, add its name in `genstubs.py`. A library that
  isn't opened yet also needs its base variable and `OpenLibrary` call.
- Avoid 32-bit multiply and divide by variables. They need libgcc, which isn't
  linked.
- GadTools, Intuition and `asl.library` only, no MUI. `asl.library` is optional and
  opened when the `...` button is pressed.
- ROM dumps, `.adf` images and AmigaDOS commands are copyrighted. Never commit them.

## How RomDumpUI decides

**The device list** has three sources:

1. Autoconfig boards that aren't memory or shut up. The name is that of the exec
   device whose Open vector is inside the board. A driver that runs from RAM (the
   M-Tec does) is found through the `Resident` in the RAM copy of the board's
   DiagArea, whose address expansion.library leaves at `er_Reserved0c`. Then
   `da_Name`, then `board-MFR-PROD`.
2. Drivers whose code is in no RAM, board or Kickstart: a ROM at a fixed address.
   `$F00000`-`$F7FFFF` counts as one space, elsewhere the 64 KB around the driver.
3. Kickstart drivers with `scsi` or `ide` in the name. These dump the whole 512 KB.

**Bytes:** one 8-bit chip sits on one byte lane, so single means even addresses and
twice the address space. Dual, 16-bit chips and Kickstart mean every byte. The bus
width in the DiagArea is not used: the M-Tec says nibble-wide there, but its ROM is
byte-wide.

**Start:** the boot code's or driver's offset rounded down to the ROM's address
span. The user can override it.

**Size:** halved until it fits in the board, with a message.

**Safety:** nothing on a board is read before Dump is pressed, and never outside
the selected device. There is no `FORCE` here; the Shell tool has it. Every block
is read twice and compared.

## Test results

Amiberry 8.5.0. "Identical" means byte for byte the ROM file given to the emulator.

| Card | Setup | Result |
|---|---|---|
| M-Tec MasterCard | one chip, 16 KB shown, autoconfig, driver in RAM | identical; also to the chip read in a programmer |
| GVP Series I | 2 x 8 KB, boot code at +`$8000` | identical |
| Kommos | 2 x 16 KB at `$F18000`, no autoconfig | identical |

Also checked: all three cards at once, oversize chip, bad and outside start
addresses, no device selected, Replace and Cancel, the folder requester, Quit,
Kickstart 3.1 and 3.2.

## Not tested, and ideas

- `RomDumpUI` on real hardware, on Kickstart 2.0 or in large Workbench fonts.
- Dumping a Kickstart driver.
- A2091/A590, the most common controller. If chip registers cover the start of its
  board space, the default start address may be wrong for it.
- ROMs wired four bits wide (the Read gadget would need a fourth choice).
- Saving a dual ROM as separate even and odd files.
- `RomDump` without `NAME` still looks for `mtecscsi.device`.
- A licence file.

## Testing in the emulator

`tests/run.sh` emulates all three cards at once, dumps each with the mouse and
keyboard, and compares the files. It takes about a minute. The floppy, configuration,
log and a screenshot per card are left in `build/emu/`.

- It needs Amiberry, `xdftool` (amitools), Pillow and the files described in
  [tests/roms/README.md](tests/roms/README.md). They are present on the original
  machine, but not in git.
- `tests/emu_test.py KICKSTART.rom` uses another Kickstart.
- Gadgets are found by pixel position: change `GADGETS` in `tests/amiberry.py` when
  the layout changes. The pointer is found by its red colour.
- Only one Amiberry can run at a time, since they share the control socket.
- The floppy is written back when Amiberry exits, so read it only after that.
- Only the three dumps and Quit are automated. The other checks listed above were
  done by hand. For the folder requester on Kickstart 3.2 the floppy needs
  `asl.library`, `icon.library` and `workbench.library`.
