#!/usr/bin/env python3
"""Draws the Workbench icon of RomDumpUI: mkicon.py OUT.info

One file holds both styles. The classic four-colour image is what Workbench 2.0
to 3.1 shows. The GlowIcon behind it (FORM ICON, normal and selected image) is
used by icon.library 44 and newer, and older versions ignore it."""
import struct, sys


class Canvas:
    def __init__(self, w, h, fill=0):
        self.w, self.h = w, h
        self.px = [[fill] * w for _ in range(h)]

    def set(self, x, y, c):
        if 0 <= x < self.w and 0 <= y < self.h:
            self.px[y][x] = c

    def get(self, x, y):
        return self.px[y][x] if 0 <= x < self.w and 0 <= y < self.h else 0

    def rect(self, x0, y0, x1, y1, c, dither=None):
        """Corners are inclusive. With dither, every second pixel gets that colour."""
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                self.set(x, y, dither if dither is not None and (x + y) & 1 else c)

    def rows(self, x0, y0, art, key):
        """Pixels from strings; characters that aren't in key are left alone."""
        for y, row in enumerate(art):
            for x, ch in enumerate(row):
                if ch in key:
                    self.set(x0 + x, y0 + y, key[ch])


# ---- classic, 54 x 22, Workbench pens 0 grey 1 black 2 white 3 blue ----

CHIP = ['  ###########  ',
        '  ####...####  ',
        'oo###########oo',
        '  ####ooo####  ',
        'oo##oobbboo##oo',
        '  #oobbobboo#  ',
        'oo##oobbboo##oo',
        '  ####ooo####  ',
        'oo###########oo',
        '  ##o#o#oo###  ',
        'oo###########oo',
        '  ##oo#o#o###  ',
        'oo###########oo',
        '  ###########  ']
ARROW = ['    ##   ',
         '    #b## ',
         '#####bbb##',
         '#bbbbbbbbb#',
         '#####bbb##',
         '    #b## ',
         '    ##   ']
FLOPPY = ['#################  ',
          '#bb#ooooooo##obb## ',
          '#bb#ooooooo##obbb##',
          '#bb#ooooooo##obbbb#',
          '#bb###########bbbb#',
          '#bbbbbbbbbbbbbbbbb#',
          '#b###############b#',
          '#b#ooooooooooooo#b#',
          '#b#o#########ooo#b#',
          '#b#ooooooooooooo#b#',
          '#b#o######oooooo#b#',
          '#b#ooooooooooooo#b#',
          '###################']


def classic():
    c = Canvas(54, 22)
    for x in range(1, 53, 2):               # the striped, raised tile of the OS icons
        c.rect(x, 1, x, 20, 2)
    c.rect(0, 0, 53, 0, 2)
    c.rect(0, 0, 0, 20, 2)
    c.rect(1, 21, 53, 21, 1)
    c.rect(53, 1, 53, 21, 1)
    c.rect(52, 1, 52, 20, 1)
    c.set(0, 21, 2)
    pens = {'#': 1, 'o': 2, 'b': 3, '.': 0}
    c.rect(3, 2, 19, 18, 0)                 # plain grey, so that the pins can be seen
    c.rows(4, 4, CHIP, pens)
    c.rows(31, 5, FLOPPY, pens)
    c.rect(20, 6, 30, 14, 0)
    c.rows(20, 7, ARROW, pens)
    return c


def planar(c, depth):
    """struct Image and its bitplanes."""
    out = struct.pack('>hhhhhIBBI', 0, 0, c.w, c.h, depth, 1, (1 << depth) - 1, 0, 0)
    words = (c.w + 15) // 16
    for plane in range(depth):
        for row in c.px:
            bits = 0
            for v in row:
                bits = bits << 1 | v >> plane & 1
            out += (bits << (words * 16 - c.w)).to_bytes(words * 2, 'big')
    return out


# ---- GlowIcon, 46 x 46, colours as 0xRRGGBB, None is transparent ----

BLACK, DARK, MID, LIGHT, PALE, WHITE = 0x191919, 0x4c4c4c, 0x7f7f7f, 0xb2b2b2, 0xe5e5e5, 0xffffff
BLUE = (0x2f5f8f, 0x3f6f9f, 0x4f7faf, 0x6f9fcf)
GREEN = (0x2f8f5f, 0x4faf7f, 0x6fcf9f)
RED = 0xaf4f4f
AMBER, YELLOW = 0xff7f00, 0xffbf00
LIT = (0xefe714, 0xfffffe)                  # not darkened in the selected image

WINDOW = ['  mmmmm  ',
          ' mcccccl ',
          'mccdddccl',
          'mcdyyydbl',
          'mcdyaydbl',
          'mcdyyydbl',
          'mccdddbbl',
          ' mcbbbbl ',
          '  lllll  ']
GLOW_ARROW = ['      g     ',
              '      gg    ',
              '      gmg   ',
              'ggggggglmg  ',
              'llllllllmmg ',
              'mmmmmmmmmmmg',
              'mmmmmmmmmmg ',
              'ggggggggmg  ',
              '      gmg   ',
              '      gg    ',
              '      g     ']


def picture(selected):
    c = Canvas(46, 46, None)
    # floppy disk
    c.rect(15, 14, 39, 39, BLUE[1])
    c.rect(15, 14, 39, 14, BLUE[3])
    c.rect(39, 15, 39, 39, BLUE[0])
    c.rect(15, 39, 39, 39, BLUE[0])
    c.rect(38, 15, 38, 38, BLUE[2])
    for x, y in ((39, 14), (38, 14), (39, 15)):
        c.set(x, y, None)
    c.set(38, 15, BLUE[3])
    c.rect(24, 14, 34, 21, LIGHT, PALE)     # shutter
    c.rect(24, 14, 34, 14, WHITE)
    c.rect(24, 21, 34, 21, MID)
    c.rect(34, 15, 34, 21, MID)
    c.rect(29, 16, 32, 20, BLUE[0])
    c.rect(24, 24, 36, 38, WHITE)           # label
    c.rect(24, 26, 36, 38, WHITE, PALE)
    c.rect(24, 24, 36, 25, RED)
    c.rect(37, 24, 37, 38, BLUE[0])
    c.rect(20, 14, 23, 38, BLUE[0])         # the chip's shadow, sets off its pins
    # EPROM
    for y in range(7, 35, 4):
        c.rect(4, y, 6, y, PALE)
        c.rect(4, y + 1, 6, y + 1, MID)
        c.rect(20, y, 22, y, PALE)
        c.rect(20, y + 1, 22, y + 1, MID)
    c.rect(7, 4, 19, 36, DARK)
    c.rect(7, 4, 19, 4, MID)
    c.rect(7, 4, 7, 36, MID)
    c.rect(19, 5, 19, 36, BLACK)
    c.rect(8, 36, 19, 36, BLACK)
    c.rect(11, 4, 15, 5, BLACK)             # notch
    c.rect(12, 6, 14, 6, BLACK)
    die = LIT if selected else (YELLOW, AMBER)
    c.rows(9, 9, WINDOW, dict(m=MID, l=LIGHT, c=BLUE[3], b=BLUE[2], d=BLUE[0], y=die[0], a=die[1]))
    c.rows(10, 21, ['l ll l l', '        ', 'll l ll ', '        ', ' l lll l'], dict(l=LIGHT))
    c.rect(9, 29, 17, 33, WHITE, PALE)      # paper sticker
    c.rect(10, 31, 15, 31, MID)
    c.rows(25, 27, GLOW_ARROW, dict(g=GREEN[0], m=GREEN[1], l=GREEN[2]))
    # shadow, down and to the right
    solid = [[v is not None for v in row] for row in c.px]
    for off, col in ((2, MID), (1, DARK)):
        for y in range(off, 46):
            for x in range(off, 46):
                if solid[y - off][x - off] and not solid[y][x]:
                    c.set(x, y, col)
    return c


def glow(c):
    """The selected look: darker, with a white, yellow and orange halo."""
    out = Canvas(c.w, c.h, None)
    for y in range(c.h):
        for x in range(c.w):
            v = c.px[y][x]
            if v is not None and v not in LIT:
                v = sum(max((v >> s & 255) - 0x28, 0) << s for s in (16, 8, 0))
            out.px[y][x] = v
    for ring, col in enumerate((0xffffff, 0xefe714, 0xdfba45, 0xdfba45)):
        old = [row[:] for row in out.px]
        near = ((1, 0), (-1, 0), (0, 1), (0, -1)) + (((1, 1), (-1, 1), (1, -1), (-1, -1)) if ring == 0 else ())
        for y in range(c.h):
            for x in range(c.w):
                if old[y][x] is None and (ring < 3 or (x + y) & 1) and any(
                        0 <= x + i < c.w and 0 <= y + j < c.h and old[y + j][x + i] is not None for i, j in near):
                    out.px[y][x] = col
    return out


def rle(values, bits):
    """icon.library's packing: 8-bit counts and bits-wide values in one bit stream."""
    acc = n = i = 0
    while i < len(values):
        run = 1
        while i + run < len(values) and run < 128 and values[i + run] == values[i]:
            run += 1
        if run > 2:
            count, part = 257 - run, values[i:i + 1]
        else:
            end = i + 1
            while end < len(values) and end - i < 128 and values[end:end + 3] != values[end:end + 1] * 3:
                end += 1
            run = end - i
            count, part = run - 1, values[i:end]
        acc, n = acc << 8 | count, n + 8
        for v in part:
            acc, n = acc << bits | v, n + bits
        i += run
    pad = -n % 8
    return (acc << pad).to_bytes((n + pad) // 8, 'big')


def chunk(name, data):
    return name + struct.pack('>I', len(data)) + data + b'\0' * (len(data) & 1)


def imag(c):
    """An IMAG chunk and the size of its palette. Colour 0 is the transparent one."""
    pal = [None] + sorted({v for row in c.px for v in row if v is not None})
    index = {v: i for i, v in enumerate(pal)}
    depth = max(1, (len(pal) - 1).bit_length())
    pixels = rle([index[v] for row in c.px for v in row], depth)
    rgb = []
    for v in pal:
        v = 0x959595 if v is None else v
        rgb += [v >> 16, v >> 8 & 255, v & 255]
    colours = rle(rgb, 8)
    fmt = 1
    if len(colours) >= len(rgb):
        colours, fmt = bytes(rgb), 0
    head = struct.pack('>BBBBBBHH', 0, len(pal) - 1, 3, 1, fmt, depth, len(pixels) - 1, len(colours) - 1)
    return chunk(b'IMAG', head + pixels + colours), len(colours)


def icon():
    c = classic()
    gadget = struct.pack('>IhhhhHHHIIIIIHI', 0, 0, 0, c.w, c.h + 1, 4, 1, 1,    # GADGIMAGE, complemented
                         1, 0, 0, 0, 0, 0, 1)                                   # an image; revision 1 = 2.0
    disk_object = struct.pack('>HH', 0xe310, 1) + gadget + struct.pack(
        '>BBIIIIIII', 3, 0, 0, 0, 0x80000000, 0x80000000, 0, 0, 8192)           # WBTOOL, no position, stack
    normal, size1 = imag(picture(False))
    selected, size2 = imag(glow(picture(True)))
    face = struct.pack('>BBBBH', 45, 45, 0, 0, max(size1, size2) - 1)
    form = b'ICON' + chunk(b'FACE', face) + normal + selected
    return disk_object + planar(c, 2) + b'FORM' + struct.pack('>I', len(form)) + form


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    with open(sys.argv[1], 'wb') as f:
        f.write(icon())
