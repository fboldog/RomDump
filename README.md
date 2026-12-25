# RomDump

Saves the boot ROM of an Amiga SCSI or IDE controller to a file, from the running
machine. Needs Kickstart 2.0 or newer.

| Program | |
|---|---|
| `RomDumpUI` | A window: pick the device, enter the chip type, press Dump |
| `RomDump` | Shell command: full report of devices and boards, dumps any address range |
| `More` | Small text pager for reading the report |

## RomDumpUI

![RomDumpUI after saving the two-chip ROM of a GVP controller](images/romdumpui.png)

To start it from Workbench, keep `RomDumpUI.info` next to the program. It holds a
classic four-colour icon and a GlowIcon, which Workbench 3.5 and newer show.

It lists the expansion boards that aren't memory, drivers in a ROM at a fixed
address, and the SCSI and IDE drivers inside Kickstart.

1. Select the device.
2. Type the marking on the chip, such as `M27C256B-12XF1`, and tick **Dual ROM** if
   the card has two. If the chip isn't recognised, set the total size by hand.
3. Choose the folder (`RAM:` by default) and press **Dump**. The file is named
   `devicename-sizeinkb.rom`.

One 8-bit chip normally sits on half of the data bus, so a single ROM is read from
even addresses only. Two chips fill the whole bus and are saved as one file, with
the even chip's bytes first. **Read** and **Start** override both guesses.

If the chip's registers seem to follow the ROM, the size is reduced to stop before
them, and the window says so. It never reads them; `RomDump` can, with `FORCE`.

To program two chips, split the file on another computer:

```sh
python3 -c '
d = open("dual.rom","rb").read()
open("even.bin","wb").write(d[0::2])
open("odd.bin","wb").write(d[1::2])'
```

## RomDump

```
RomDump                                      ; report on the cards' drivers, ends with suggested commands
RomDump NAME=scsi.device                     ; report on this device only
RomDump ADDR=hex LEN=hex TO=RAM:driver.rom   ; dump that range
```

Use the suggested commands. The device base in the report is the driver's data in
RAM: a dump from there is not the ROM, and `RomDump` says so.

**Where does the ROM end?** A board can't be asked, and reading its chips' registers
can freeze the Amiga. `RomDump` looks for a driver's pointer to those registers and
stops there. If it finds none, it suggests a small first dump. After a dump it says
whether the data ended or there may be more; if so, double `LEN` step by step. These
are good guesses, not certainties. A range that seems to include registers needs
`FORCE`.

It saves every byte in the range, so a ROM on even addresses
comes out with other bytes in between. `FORCE` also allows a range outside RAM and the
boards; an unmapped read can hang the machine.

## Limits

- Dumping also reads any chip registers in the range, and that can freeze the Amiga:
  a 64 KB dump of an ALF 232C did. Both programs stop before registers that a driver
  points to, but not every driver shows them. Let the disks go idle first.
- A card may show only part of its chip: the M-Tec MasterCard shows 16 KB of a
  64 KB 27C512.
- ROMs wired four bits wide, or switched off after booting, can't be dumped.

## Tested

In Amiberry, with Kickstart 3.1 and 3.2, `RomDumpUI` dumps matched the original
ROM files byte for byte: M-Tec MasterCard (one chip), GVP Series I (two chips) and
Kommos (two chips, no autoconfig).
Also tested on real hardware too: M-Tec Mastercard.

## Building

You need the Bebbo `m68k-amigaos-gcc` in `/opt/amiga/bin`, the Amiga NDK 3.2 and
Python 3. Set `NDK` if the headers aren't in `~/amiga/AmigaOS/AmigaOS3.2/NDK3.2`.

```sh
./build.sh                              # programs and icon, in build/
tests/run.sh host                       # chip marking tests
tests/run.sh                            # and dumps in Amiberry, see tests/roms/README.md
CMDS=/path/to/workbench/c ./mkadf.sh    # optional bootable floppy, needs xdftool
```

Don't share the built `.adf`: it contains copyrighted AmigaDOS commands.

Originally part of [mtec-mastercard](https://github.com/fboldog/mtec-mastercard).
