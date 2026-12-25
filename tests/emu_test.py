#!/usr/bin/env python3
"""Dumps three controllers' ROMs with RomDumpUI in Amiberry and compares them
with the ROM files the emulator was given. Before that, runs the Shell tool
RomDump and checks its report and dumps.

  tests/emu_test.py [KICKSTART.rom]     or set KICKSTART; Kickstart 2.0 or newer

Needs Amiberry, xdftool (amitools), Pillow and the files in tests/roms."""
import os, subprocess, sys, time
from amiberry import Amiberry

HERE = os.path.dirname(os.path.abspath(__file__))
ROMS = os.path.join(HERE, 'roms')
WORK = os.path.join(HERE, '..', 'build', 'emu')
UI = os.path.join(HERE, '..', 'build', 'RomDumpUI')
SHELL = os.path.join(HERE, '..', 'build', 'RomDump')
KICK = os.environ.get('KICKSTART', os.path.expanduser(
    '~/Amiberry/ROMs/Kickstart-v3.1-rev40.68-1993-Commodore-A1200.rom'))

# list row, chip text, dual, size typed by hand, file written, ROM file, emulated card
CARDS = [
    ('row1', '27c64', True, None, 'scsidev.device-16.rom', 'gvp1.bin', 'gvp1'),
    ('row2', '', False, '16', 'mtecscsi.device-16.rom', 'mtec.bin', 'mtecmastercard'),
    ('row3', '27c128', True, None, 'jkscsi.device-32.rom', 'kommos.bin', 'kommos'),
]

# Kommos has a fixed address, so its dump needs FORCE and must match its ROM.
SHELL_CMDS = ['RomDump >DF0:report.txt', 'RomDump NAME=nothere.device >DF0:none.txt',
              'RomDump ADDR=4000 LEN=1000 TO=DF0:ram.bin >DF0:ram.txt',
              'RomDump ADDR=F18000 LEN=8000 TO=DF0:kommos.rom FORCE >DF0:kommos.txt']


def shell_checks(read):
    rep, none, ram, kom = (read(n).decode('latin1') for n in ('report.txt', 'none.txt', 'ram.txt', 'kommos.txt'))
    cmds = rep.partition('Suggested dump commands:')[2]
    yield 'report: all three drivers', all('Device %s\n' % d in rep for d in
                                           ('scsidev.device', 'mtecscsi.device', 'jkscsi.device'))
    yield 'report: no Kickstart or floppy driver', 'Device trackdisk.device' not in rep and \
        'Device scsi.device' not in rep
    yield 'report: device base is called RAM', rep.count('(its data in RAM, not the ROM)') == 3
    yield 'report: driver found on the GVP board only', rep.count('<-- driver code here') == 1 and \
        'driver code here' in rep.partition('mfr 2017 prod 1 ')[2].partition('mfr ')[0]
    yield 'report: Kommos needs FORCE', 'ADDR=00F10000 LEN=00010000 TO=RAM:driver0.rom FORCE' in cmds
    yield 'report: M-Tec RAM copy is labelled', 'the RAM copy of mtecscsi.device, not its ROM' in cmds
    yield 'report: two board commands', 'board0.rom' in cmds and 'board1.rom' in cmds and 'board2.rom' not in cmds
    yield 'report: GVP command skips the space before the ROM', 'LEN=00010000 TO=RAM:board' not in cmds and \
        any('8000 LEN=' in l for l in cmds.splitlines() if 'board0.rom' in l or 'board1.rom' in l)
    yield 'ROM dump: says whether the ROM ended', 'Only filler from' in kom or 'The data goes on' in kom
    yield 'NAME: missing device is reported', 'nothere.device is not in exec' in none
    yield 'RAM dump: warns', 'this range is RAM' in ram and len(read('ram.bin')) == 0x1000
    yield 'RAM dump: never a plain match', 'Both reads matched.' not in ram
    yield 'ROM dump: no RAM warning', 'RAM' not in kom and 'Both reads matched.' in kom
    yield 'ROM dump: matches the ROM file', read('kommos.rom') == open(os.path.join(ROMS, 'kommos.bin'), 'rb').read()


def main():
    kick = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else KICK
    work = os.path.abspath(WORK)
    os.makedirs(work, exist_ok=True)
    for f in [kick, UI, SHELL] + [os.path.join(ROMS, c[5]) for c in CARDS]:
        if not os.path.exists(f):
            sys.exit('missing: ' + f)
    adf, ss, uae = (os.path.join(work, n) for n in ('test.adf', 'startup', 'test.uae'))
    open(ss, 'w').write('\n'.join(SHELL_CMDS + ['RomDumpUI']) + '\n')
    subprocess.run(['xdftool', '-f', adf, 'format', 'UITEST', 'ffs', '+', 'boot', 'install', '+', 'makedir', 'S',
                    '+', 'write', UI, 'RomDumpUI', '+', 'write', SHELL, 'RomDump', '+', 'write', ss, 'S/Startup-Sequence'], check=True)
    cfg = ['use_gui=no', 'kickstart_rom_file=' + kick, 'chipset=aga', 'cpu_type=68030', 'cpu_model=68030',
           'cpu_compatible=false', 'cpu_24bit_addressing=true', 'cpu_speed=max', 'chipmem_size=4',
           'fastmem_size=8', 'sound_output=none', 'floppy0=' + adf, 'floppy0type=0', 'floppy0wp=false', 'floppy_speed=0']
    for c in CARDS:                     # a controller needs a disk to be emulated
        hdf = os.path.join(work, c[6] + '.hdf')
        with open(hdf, 'wb') as f:
            f.truncate(8 << 20)
        cfg += ['%s_rom_file=%s' % (c[6], os.path.join(ROMS, c[5])),
                'hardfile2=rw,:%s,0,0,0,512,0,,scsi0_%s' % (hdf, c[6])]
    open(uae, 'w').write('\n'.join(cfg) + '\n')

    a = Amiberry(uae, work)
    try:
        a.wait_window()
        time.sleep(1)
        a.enter('folder', 'df0:')
        dual = False
        for row, chip, want_dual, size, *_ in CARDS:
            a.click(row)
            a.enter('chip', chip)
            if want_dual != dual:
                a.click('dual')
                dual = want_dual
            if size:
                a.enter('size', size)
            a.click('dump')
            time.sleep(3)
            a.shot(os.path.join(work, row + '.png'))
        a.click('quit')
        time.sleep(1)
        quit_ok = not a.window_open()
    finally:
        a.close()

    def read(name):
        got = os.path.join(work, name)
        if os.path.exists(got):
            os.remove(got)
        subprocess.run(['xdftool', adf, 'read', name, got], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        return open(got, 'rb').read() if os.path.exists(got) else b''

    bad = 0
    for what, ok in shell_checks(read):
        print('%s  %s' % ('ok  ' if ok else 'FAIL', what))
        bad += not ok
    for *_, out, rom, card in CARDS:
        ok = read(out) == open(os.path.join(ROMS, rom), 'rb').read()
        print('%s  %s: %s' % ('ok  ' if ok else 'FAIL', card, out))
        bad += not ok
    print('%s  Quit closes the window' % ('ok  ' if quit_ok else 'FAIL'))
    bad += not quit_ok
    if bad:
        print('Screenshots are in ' + work)
    return bad != 0


if __name__ == '__main__':
    sys.exit(main())
