#!/usr/bin/env python3
"""Dumps three controllers' ROMs with RomDumpUI in Amiberry and compares them
with the ROM files the emulator was given.

  tests/emu_test.py [KICKSTART.rom]     or set KICKSTART; Kickstart 2.0 or newer

Needs Amiberry, xdftool (amitools), Pillow and the files in tests/roms."""
import os, subprocess, sys, time
from amiberry import Amiberry

HERE = os.path.dirname(os.path.abspath(__file__))
ROMS = os.path.join(HERE, 'roms')
WORK = os.path.join(HERE, '..', 'build', 'emu')
UI = os.path.join(HERE, '..', 'build', 'RomDumpUI')
KICK = os.environ.get('KICKSTART', os.path.expanduser(
    '~/Amiberry/ROMs/Kickstart-v3.1-rev40.68-1993-Commodore-A1200.rom'))

# list row, chip text, dual, size typed by hand, file written, ROM file, emulated card
CARDS = [
    ('row1', '27c64', True, None, 'scsidev.device-16.rom', 'gvp1.bin', 'gvp1'),
    ('row2', '', False, '16', 'mtecscsi.device-16.rom', 'mtec.bin', 'mtecmastercard'),
    ('row3', '27c128', True, None, 'jkscsi.device-32.rom', 'kommos.bin', 'kommos'),
]


def main():
    kick = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else KICK
    work = os.path.abspath(WORK)
    os.makedirs(work, exist_ok=True)
    for f in [kick, UI] + [os.path.join(ROMS, c[5]) for c in CARDS]:
        if not os.path.exists(f):
            sys.exit('missing: ' + f)
    adf, ss, uae = (os.path.join(work, n) for n in ('test.adf', 'startup', 'test.uae'))
    open(ss, 'w').write('RomDumpUI\n')
    subprocess.run(['xdftool', '-f', adf, 'format', 'UITEST', 'ffs', '+', 'boot', 'install', '+', 'makedir', 'S',
                    '+', 'write', UI, 'RomDumpUI', '+', 'write', ss, 'S/Startup-Sequence'], check=True)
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

    bad = 0
    for *_, out, rom, card in CARDS:
        got = os.path.join(work, out)
        if os.path.exists(got):
            os.remove(got)
        subprocess.run(['xdftool', adf, 'read', out, got], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        ok = os.path.exists(got) and open(got, 'rb').read() == open(os.path.join(ROMS, rom), 'rb').read()
        print('%s  %s: %s' % ('ok  ' if ok else 'FAIL', card, out))
        bad += not ok
    print('%s  Quit closes the window' % ('ok  ' if quit_ok else 'FAIL'))
    bad += not quit_ok
    if bad:
        print('Screenshots are in ' + work)
    return bad != 0


if __name__ == '__main__':
    sys.exit(main())
