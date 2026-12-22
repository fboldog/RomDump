"""Drives RomDumpUI in Amiberry: mouse, keyboard and screenshots through its
IPC socket. Needs Pillow. Only one Amiberry can use the socket at a time."""
import os, socket, subprocess, time
from PIL import Image, ImageChops

SOCK = os.path.join(os.environ.get('XDG_RUNTIME_DIR', '/run/user/%d' % os.getuid()), 'amiberry.sock')

# Gadget positions in a screenshot. Change these with the window's layout.
GADGETS = dict(row1=(150, 106), row2=(150, 122), row3=(150, 138), chip=(500, 140), dual=(427, 172),
               size=(450, 204), preset=(540, 204), lane=(500, 236), start=(460, 268),
               folder=(560, 300), asl=(635, 300), dump=(150, 396), quit=(605, 396))
KEYS = {' ': 64, '\n': 68, '\b': 65}
for _row, _base in (('1234567890-', 1), ('qwertyuiop', 16), ('asdfghjkl;', 32), ('zxcvbnm,./', 49)):
    for _i, _c in enumerate(_row):
        KEYS[_c] = _base + _i
SHIFT, AMIGA = 96, 103


class Amiberry:
    def __init__(self, config, workdir):
        self.tmp = os.path.join(workdir, 'screen.png')
        self.p = subprocess.Popen(['amiberry', '--config', config, '-G'],
                                  stdout=open(os.path.join(workdir, 'amiberry.log'), 'w'),
                                  stderr=subprocess.STDOUT)

    def close(self):
        self.p.terminate()              # writes the floppy back
        try:
            self.p.wait(10)
        except subprocess.TimeoutExpired:
            self.p.kill()
            self.p.wait()

    def cmd(self, *words):
        with socket.socket(socket.AF_UNIX) as c:
            c.settimeout(5)
            c.connect(SOCK)
            c.sendall(('\t'.join(str(w) for w in words) + '\n').encode())
            return c.recv(4096).decode('latin1')

    def shot(self, path=None):
        path = path or self.tmp
        self.cmd('SCREENSHOT', path)
        time.sleep(.15)
        with Image.open(path) as im:
            return im.convert('RGB')

    def window_open(self):
        r, g, b = self.shot().getpixel((300, 72))       # the blue title bar
        return b > r + 40

    def wait_window(self, timeout=60):
        end = time.time() + timeout
        while time.time() < end:
            if self.p.poll() is not None:
                raise SystemExit('Amiberry has exited, see amiberry.log')
            try:
                if self.window_open():
                    return
            except (OSError, IndexError):
                pass                                    # not up yet
            time.sleep(1)
        raise SystemExit('the RomDumpUI window did not open')

    def pointer(self):
        r, g, b = self.shot().split()       # the pointer is the only red thing
        red = ImageChops.multiply(r.point(lambda v: 255 * (v > 200)), ImageChops.multiply(
            g.point(lambda v: 255 * (v < 120)), b.point(lambda v: 255 * (v < 120))))
        box = red.getbbox()
        if not box:
            return None
        top = red.crop((0, box[1], red.width, box[1] + 1)).getbbox()
        return top[0], box[1]

    def click(self, where):
        x, y = GADGETS.get(where, where)
        for _ in range(12):
            p = self.pointer()
            if not p:
                raise SystemExit('no pointer on the screen')
            dx, dy = x - p[0], y - p[1]
            if abs(dx) < 5 and abs(dy) < 5:
                break
            self.cmd('SEND_MOUSE', int(dx / 1.1), int(dy / 1.5), 0)
            time.sleep(.15)
        else:
            raise SystemExit('the pointer did not reach %s' % (where,))
        self.cmd('SEND_MOUSE', 0, 0, 1)
        time.sleep(.12)
        self.cmd('SEND_MOUSE', 0, 0, 0)
        time.sleep(.3)

    def key(self, code, with_=None):
        if with_: self.cmd('SEND_KEY', with_, 1); time.sleep(.05)
        self.cmd('SEND_KEY', code, 1); time.sleep(.05)
        self.cmd('SEND_KEY', code, 0); time.sleep(.05)
        if with_: self.cmd('SEND_KEY', with_, 0); time.sleep(.05)

    def enter(self, gadget, text):
        """Replaces the contents of a text gadget."""
        self.click(gadget)
        self.key(KEYS['x'], AMIGA)
        for c in text + '\n':
            if c == ':':
                self.key(KEYS[';'], SHIFT)
            else:
                self.key(KEYS[c])
