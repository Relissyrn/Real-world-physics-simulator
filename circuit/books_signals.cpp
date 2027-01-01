// =============================================================================
//  circuit/books_signals.cpp  -  libraries for what is not on an I²C bus
// =============================================================================
//  Colour displays and rows of LEDs on SPI, strings of lights, thermometers and
//  humidity sensors on a single wire, four digits on two wires, GPS receivers on a
//  serial port. First what all computers share, then the libraries of MicroPython
//  and of the Raspberry Pi; those of the sketches are in books_wires.cpp. Names and
//  parameters are those of the well-known ones, the rest is written anew (see
//  books_pi.cpp).
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int kPi = Book::Pi, kMicro = Book::Micro, kAll = Book::Pi | Book::Micro | Book::Sketch, kPython = Book::Pi | Book::Micro;

const std::vector<Book> kBooks = {
    // ---- Shared: Dallas' 1-Wire
    {"_dallas", kAll, R"py(
import _wires
def crc8(data):
    c = 0
    for b in data:
        for k in range(8):
            c = c >> 1 ^ 0x8c if (c ^ b) & 1 else c >> 1
            b >>= 1
    return c
# Everybody says one bit of his number, and then its opposite. If both are 0 there are two kinds of them: first those with a 0
# go on, and in the next round those with a 1.
class Search:
    def __init__(self, pin, pull=1, kind=0xf0, family=None):
        self.pin, self.pull, self.kind = pin, pull, kind
        self.rom = bytearray(8)
        self.split, self.first, self.over = 64, family is None, False
        if family is not None:
            self.rom[0] = family
    # The next one's number, or None
    def next(self):
        if self.over or not _wires.reset(self.pin, self.pull):
            return None
        _wires.tell(self.pin, bytes((self.kind,)), self.pull)
        last = -1
        rom = self.rom
        for k in range(64):
            two = _wires.hear(self.pin, 2, self.pull)
            if two == 3:
                self.over = True
                return None
            bit = two & 1
            if two == 0:
                bit = 1 if k == self.split else 0 if k > self.split or self.first else rom[k >> 3] >> (k & 7) & 1
                if not bit:
                    last = k
            rom[k >> 3] = rom[k >> 3] & ~(1 << (k & 7)) | bit << (k & 7)
            _wires.tell(self.pin, bytes((bit,)), self.pull, 1)
        self.first = False
        self.split = last
        self.over = last < 0
        return bytearray(rom) if crc8(rom) == 0 and rom[0] else None
def scan(pin, pull=1, kind=0xf0):
    found = []
    finds = Search(pin, pull, kind)
    while len(found) < 100:
        rom = finds.next()
        if rom is None:
            return found
        found.append(rom)
    return found
def raw(pad):
    t = pad[1] << 8 | pad[0]
    return t - 65536 if t & 0x8000 else t
)py", nullptr},
    // ---- Shared: humidity sensors
    {"_damp", kAll, R"py(
import _wires
# The five bytes, or how many bits of them have come
def ask(pin, low, pull=1):
    d = _wires.dips(pin, low, 83, 0.0002, pull)
    if len(d) < 83:
        return max(0, (len(d) - 3) // 2)
    all = bytearray(5)
    for k in range(40):
        if d[2 * k + 4] > 48:
            all[k >> 3] |= 128 >> (k & 7)
    return all
def right(b): return (b[0] + b[1] + b[2] + b[3]) & 255 == b[4]
def percent(b, old): return b[0] + b[1] * 0.1 if old else (b[0] << 8 | b[1]) * 0.1
def celsius(b, old):
    if old:
        t = b[2] + (b[3] & 127) * 0.1
        return -t if b[3] & 128 else t
    t = ((b[2] & 127) << 8 | b[3]) * 0.1
    return -t if b[2] & 128 else t
)py", nullptr},
    // ---- Shared: the ST7735. The picture is kept here, and what has changed goes to the glass.
    {"_panel", kAll, R"py(
import _wires, _draw, time
class Panel:
    def __init__(self, spi, cs, dc, wide=128, high=160, left=0, top=0, format=8):
        self.spi, self.cs, self.dc, self.left, self.top, self.turned, self.held = spi, cs, dc, left, top, 0, False
        self.memory = bytearray(wide * high * (3 if format == 7 else 2))
        self.c = _draw.canvas(self.memory, wide, high, format)
        self.c.watch()
        if cs is not None:
            _wires.output(cs, 1)
        _wires.output(dc, 1)
    def tell(self, c, data=None):
        _wires.output(self.dc, 0)
        self.spi._send(bytes((c,)))
        if data:
            _wires.output(self.dc, 1)
            self.spi._send(data)
    def pick(self, level):  # low: it listens. (held: whoever wants to send more keeps it so)
        if self.cs is not None and not self.held:
            _wires.output(self.cs, level)
    def say(self, c, data=None):
        self.pick(0)
        self.tell(c, data)
        self.pick(1)
    def reset(self, pin):
        for level in (1, 0, 1):
            _wires.output(pin, level)
            time.sleep(0.01)
        time.sleep(0.12)
    # Which corner is the first one, and whether red or blue comes first
    def turn(self, k, how):
        self.flush()
        self.turned = k & 3
        self.c.turn(k)
        self.say(0x36, bytes((how,)))
    def begin(self, how, format=5):
        self.say(0x01)
        time.sleep(0.15)
        self.say(0x11)
        time.sleep(0.12)
        self.say(0x3a, bytes((format,)))
        self.say(0x36, bytes((how,)))
        self.say(0x13)
        time.sleep(0.01)
        self.say(0x29)
        time.sleep(0.05)
    def window(self, x, y, w, h):
        a, b = (self.top, self.left) if self.turned & 1 else (self.left, self.top)
        x += a
        y += b
        self.tell(0x2a, bytes((x >> 8, x & 255, x + w - 1 >> 8, x + w - 1 & 255)))
        self.tell(0x2b, bytes((y >> 8, y & 255, y + h - 1 >> 8, y + h - 1 & 255)))
    def flush(self):
        all = self.c.changes()
        if not all:
            return
        self.pick(0)
        for x, y, w, h, dots in all:
            self.window(x, y, w, h)
            self.tell(0x2c, dots)
        self.pick(1)
    # Dots that come one after the other into a part of the picture, row by row from its first corner on, and then again
    def part(self, x, y, w, h):
        self.window(x, y, w, h)
        self.tell(0x2c)
        self.goes = [x, y, w, h, 0]
    def pour(self, dots):
        x, y, w, h, n = self.goes
        _wires.output(self.dc, 1)
        self.spi._send(dots)
        k, all = 0, len(dots) // 2
        while k < all:
            i, j = n % w, n // w
            rows = 0 if i else min((all - k) // w, h - j)
            m = rows * w or min(w - i, all - k)
            self.c.blit(_draw.canvas(bytearray(dots[2 * k:2 * (k + m)]), w if rows else m, rows or 1, 8), x + i, y + j)
            k, n = k + m, (n + m) % (w * h)
        self.goes[4] = n
        self.c.watch()
)py", nullptr},
    // ---- Shared: the TM1637
    {"_segments", kAll, R"py(
import _wires, time
DIGITS = b"\x3f\x06\x5b\x4f\x66\x6d\x7d\x07\x7f\x6f\x77\x7c\x39\x5e\x79\x71"
class Digits:
    def __init__(self, clk, dio, us):
        self.clk, self.dio, self.wait = clk, dio, us / 1000000
        self.light = 0x8f
        _wires.drain(clk, 1)
        _wires.drain(dio, 1)
    def one(self, pin, level):
        _wires.drain(pin, level)
        time.sleep(self.wait)
    def say(self, *all):
        self.one(self.dio, 0)
        fine = True
        for b in all:
            for k in range(8):
                self.one(self.clk, 0)
                self.one(self.dio, b >> k & 1)
                self.one(self.clk, 1)
            self.one(self.clk, 0)
            self.one(self.dio, 1)
            self.one(self.clk, 1)
            fine = _wires.level(self.dio) == 0 and fine
        self.one(self.clk, 0)
        self.one(self.dio, 0)
        self.one(self.clk, 1)
        self.one(self.dio, 1)
        return fine
    def show(self, at, segments):
        self.say(0x40)
        self.say(0xc0 | at & 3, *segments)
        self.say(self.light)
)py", nullptr},

    // ---- MicroPython
    {"neopixel", kMicro, R"py(
from machine import bitstream
class NeoPixel:
    ORDER = (1, 0, 2, 3)
    def __init__(self, pin, n, bpp=3, timing=1):
        self.pin = pin
        self.n = n
        self.bpp = bpp
        self.buf = bytearray(n * bpp)
        self.pin.init(pin.OUT)
        self.timing = ((400, 850, 800, 450) if timing else (800, 1700, 1600, 900)) if isinstance(timing, int) else timing
    def __len__(self): return self.n
    def __setitem__(self, i, v):
        i *= self.bpp
        for k in range(self.bpp):
            self.buf[i + self.ORDER[k]] = v[k]
    def __getitem__(self, i): return tuple([self.buf[i * self.bpp + self.ORDER[k]] for k in range(self.bpp)])
    def fill(self, v):
        one = bytearray(self.bpp)
        for k in range(self.bpp):
            one[self.ORDER[k]] = v[k]
        self.buf[:] = one * self.n
    def write(self): bitstream(self.pin, 0, self.timing, self.buf)
)py", nullptr},
    {"dht", kMicro, R"py(
import _damp
class DHTBase:
    OLD = False
    def __init__(self, pin):
        self.pin = pin
        self.buf = bytearray(5)
        self.pin.init(pin.OPEN_DRAIN, pin.PULL_UP, value=1)
    def measure(self):
        b = _damp.ask(self.pin, 0.018)
        if isinstance(b, int):
            raise OSError(110)
        self.buf[:] = b
        if not _damp.right(b):
            raise Exception("checksum error")
class DHT11(DHTBase):
    def humidity(self): return self.buf[0]
    def temperature(self): return self.buf[2]
class DHT22(DHTBase):
    def humidity(self): return _damp.percent(self.buf, False)
    def temperature(self): return _damp.celsius(self.buf, False)
)py", nullptr},
    {"onewire", kMicro, R"py(
import _wires, _dallas
class OneWireError(Exception): pass
class OneWire:
    SEARCH_ROM = 0xf0
    MATCH_ROM = 0x55
    SKIP_ROM = 0xcc
    def __init__(self, pin):
        self.pin = pin
        self.pin.init(pin.OPEN_DRAIN, pin.PULL_UP, value=1)
    def reset(self, required=False):
        there = _wires.reset(self.pin)
        if required and not there:
            raise OneWireError
        return there
    def readbit(self): return _wires.hear(self.pin, 1)
    def readbyte(self): return _wires.hear(self.pin, 8)[0]
    def readinto(self, buf): buf[:] = _wires.hear(self.pin, 8 * len(buf))
    def writebit(self, value): _wires.tell(self.pin, bytes((value & 1,)), 1, 1)
    def writebyte(self, value): _wires.tell(self.pin, bytes((value & 255,)))
    def write(self, buf): _wires.tell(self.pin, buf)
    def select_rom(self, rom):
        self.reset()
        self.writebyte(0x55)
        self.write(rom)
    def scan(self): return _dallas.scan(self.pin)
    def crc8(self, data): return _dallas.crc8(data)
)py", nullptr},
    {"ds18x20", kMicro, R"py(
import _dallas
class DS18X20:
    def __init__(self, onewire):
        self.ow = onewire
        self.buf = bytearray(9)
    def scan(self): return [rom for rom in self.ow.scan() if rom[0] in (0x10, 0x22, 0x28)]
    def convert_temp(self):
        self.ow.reset(True)
        self.ow.writebyte(0xcc)
        self.ow.writebyte(0x44)
    def read_scratch(self, rom):
        self.ow.reset(True)
        self.ow.select_rom(rom)
        self.ow.writebyte(0xbe)
        self.ow.readinto(self.buf)
        if self.ow.crc8(self.buf):
            raise Exception("CRC error")
        return self.buf
    def write_scratch(self, rom, buf):
        self.ow.reset(True)
        self.ow.select_rom(rom)
        self.ow.writebyte(0x4e)
        self.ow.write(buf)
    def read_temp(self, rom): return _dallas.raw(self.read_scratch(rom)) / 16
)py", nullptr},
    {"max7219", kMicro, R"py(
import framebuf
class Matrix8x8:
    def __init__(self, spi, cs, num):
        self.spi = spi
        self.cs = cs
        self.cs.init(cs.OUT, value=1)
        self.num = num
        self.buffer = bytearray(8 * num)
        self.framebuf = f = framebuf.FrameBuffer(self.buffer, 8 * num, 8, framebuf.MONO_HLSB)
        self.fill, self.pixel, self.hline, self.vline, self.line, self.rect = f.fill, f.pixel, f.hline, f.vline, f.line, f.rect
        self.fill_rect, self.text, self.scroll, self.blit = f.fill_rect, f.text, f.scroll, f.blit
        self.init()
    def _write(self, command, data):
        self.cs(0)
        self.spi.write(bytes((command, data)) * self.num)
        self.cs(1)
    def init(self):
        for command, data in ((12, 0), (15, 0), (11, 7), (9, 0), (12, 1)):
            self._write(command, data)
    def brightness(self, value):
        if not 0 <= value <= 15:
            raise ValueError("Brightness out of range")
        self._write(10, value)
    def show(self):
        for y in range(8):
            row = bytearray()
            for b in self.buffer[y * self.num:(y + 1) * self.num]:
                row.append(y + 1)
                row.append(b)
            self.cs(0)
            self.spi.write(row)
            self.cs(1)
)py", nullptr},
    {"sysfont", kMicro, "sysfont = {\"Width\": 5, \"Height\": 8, \"Start\": 0, \"End\": 254, \"Data\": bytearray()}\n", nullptr},
    {"ST7735", kMicro, R"py(
import time, _draw
from _panel import Panel
def TFTColor(r, g, b): return (r & 0xf8) << 8 | (g & 0xfc) << 3 | b >> 3
_ROTATIONS = (0x00, 0x60, 0xc0, 0xa0)
class TFT:
    BLACK = 0
    RED = 0xf800
    MAROON = 0x8000
    GREEN = 0x07e0
    FOREST = 0x0410
    BLUE = 0x001f
    NAVY = 0x0010
    CYAN = 0x07ff
    YELLOW = 0xffe0
    PURPLE = 0xf81f
    WHITE = 0xffff
    GRAY = 0x8410
    @staticmethod
    def color(r, g, b): return TFTColor(r, g, b)
    def __init__(self, spi, aDC, aReset, aCS, ScreenSize=(128, 160)):
        self._size = ScreenSize
        self._wide = ScreenSize
        self._rgb = True
        self._turn = 0
        self._reset = aReset
        self._offset = (0, 0)
        self.spi, self.dc, self.cs = spi, aDC, aCS
        self._p = None
    def _begin(self, left=0, top=0):
        self._p = Panel(self.spi, self.cs, self.dc, self._wide[0], self._wide[1], left, top)
        self._p.reset(self._reset)
        self._p.begin(0xc0 if self._rgb else 0xc8)
        self.rotation(0)
        self._p.c.watch()
    def initr(self): self._begin()
    def initb(self): self._begin(2, 1)
    def initb2(self): self._begin(2, 1)
    def initg(self):
        self._rgb = False
        self._begin(2, 1)
    def _c(self):
        if self._p is None:
            raise RuntimeError("initr() is missing: it wakes the display up")
        return self._p.c
    def _how(self): return _ROTATIONS[self._turn] | (0 if self._rgb else 8)
    def size(self): return self._size
    def on(self, aTF=True): self._p.say(0x29 if aTF else 0x28)
    def invertcolor(self, aBool): self._p.say(0x21 if aBool else 0x20)
    def rgb(self, aTF=True):
        self._rgb = aTF
        self._p.say(0x36, bytes((self._how(),)))
    def rotation(self, aRot):
        if 0 <= aRot < 4:
            self._turn = aRot
            self._size = self._wide if aRot % 2 == 0 else (self._wide[1], self._wide[0])
            self._p.turn(aRot, self._how())
    def pixel(self, aPos, aColor):
        self._c().pixel(aPos[0], aPos[1], aColor)
        self._p.flush()
    def text(self, aPos, aString, aColor, aFont, aSize=1, nowrap=False):
        if aFont is None:
            return
        c = self._c()
        sx, sy = (aSize, aSize) if isinstance(aSize, (int, float)) else aSize
        w, h, data, first = aFont["Width"], aFont["Height"], aFont["Data"], aFont["Start"]
        x, y = aPos
        width = sx * w + 1
        for s in aString:
            if data:
                k = (ord(s) - first) * w
                for i in range(w):
                    column = data[k + i] if 0 <= k + i < len(data) else 0
                    for j in range(h):
                        if column >> j & 1:
                            c.rect(x + i * sx, y + j * sy, sx, sy, aColor, True)
            else:
                c.letters(s, x, y, aColor, -1, sx, sy)
            x += width
            if x + width > self._size[0]:
                if nowrap:
                    break
                y += h * sy + 1
                x = aPos[0]
        self._p.flush()
    def line(self, aStart, aEnd, aColor):
        self._c().line(aStart[0], aStart[1], aEnd[0], aEnd[1], aColor)
        self._p.flush()
    def vline(self, aStart, aLen, aColor): self.fillrect(aStart, (1, aLen), aColor)
    def hline(self, aStart, aLen, aColor): self.fillrect(aStart, (aLen, 1), aColor)
    def rect(self, aStart, aSize, aColor):
        self._c().rect(aStart[0], aStart[1], aSize[0], aSize[1], aColor)
        self._p.flush()
    def fillrect(self, aStart, aSize, aColor):
        self._c().rect(aStart[0], aStart[1], aSize[0], aSize[1], aColor, True)
        self._p.flush()
    def circle(self, aPos, aRadius, aColor):
        self._c().ellipse(aPos[0], aPos[1], aRadius, aRadius, aColor)
        self._p.flush()
    def fillcircle(self, aPos, aRadius, aColor):
        self._c().ellipse(aPos[0], aPos[1], aRadius, aRadius, aColor, True)
        self._p.flush()
    def fill(self, aColor=0):
        self._c().fill(aColor)
        self._p.flush()
    def image(self, x0, y0, x1, y1, data):
        c, w = self._c(), x1 - x0 + 1
        rows = min(y1 - y0 + 1, len(data) // (2 * w))
        if rows:
            c.blit(_draw.canvas(bytearray(data), w, rows, 8), x0, y0)
        for k in range(rows * w, min(w * (y1 - y0 + 1), len(data) // 2)):  # (the last row is not full)
            c.pixel(x0 + k % w, y0 + rows, data[2 * k] << 8 | data[2 * k + 1])
        self._p.flush()
)py", nullptr},
    {"tm1637", kPython, R"py(
import time
from _segments import Digits, DIGITS
_LETTERS = b"\x77\x7c\x39\x5e\x79\x71\x3d\x76\x06\x1e\x76\x38\x55\x54\x3f\x73\x67\x50\x6d\x78\x3e\x1c\x2a\x76\x6e\x5b"
class TM1637:
    def __init__(self, clk, dio, brightness=7):
        self.clk, self.dio = clk, dio
        self._d = Digits(clk, dio, 10)
        self.brightness(brightness)
    def brightness(self, val=None):
        if val is None:
            return self._d.light & 7
        if not 0 <= val <= 7:
            raise ValueError("Brightness out of range")
        self._d.light = 0x88 | val
        self._d.say(0x40)
        self._d.say(self._d.light)
    def write(self, segments, pos=0):
        if not 0 <= pos <= 5:
            raise ValueError("Position out of range")
        self._d.show(pos, segments)
    def encode_digit(self, digit): return DIGITS[digit & 15]
    def encode_char(self, char):
        o = ord(char)
        if o == 32:
            return 0
        if o == 42:
            return 0x63
        if o == 45:
            return 0x40
        if 65 <= o <= 90:
            return _LETTERS[o - 65]
        if 97 <= o <= 122:
            return _LETTERS[o - 97]
        if 48 <= o <= 57:
            return DIGITS[o - 48]
        raise ValueError("Character out of range: %d '%s'" % (o, char))
    def encode_string(self, string): return bytearray([self.encode_char(c) for c in string])
    def hex(self, val): self.write(self.encode_string("%04x" % (val & 0xffff)))
    def number(self, num): self.write(self.encode_string("%4d" % max(-999, min(num, 9999))))
    def numbers(self, num1, num2, colon=True):
        s = self.encode_string("%02d%02d" % (max(-9, min(num1, 99)), max(-9, min(num2, 99))))
        if colon:
            s[1] |= 0x80
        self.write(s)
    def temperature(self, num):
        if num < -9:
            self.show("lo")
        elif num > 99:
            self.show("hi")
        else:
            self.write(self.encode_string("%2d" % num))
        self.write(b"\x63\x39", 2)
    def show(self, string, colon=False):
        s = self.encode_string(string)
        if len(s) > 1 and colon:
            s[1] |= 128
        self.write(s[:4])
    def scroll(self, string, delay=250):
        s = bytearray(4) + (self.encode_string(string) if isinstance(string, str) else bytearray(string)) + bytearray(4)
        for i in range(len(s) - 3):
            self.write(s[i:i + 4])
            time.sleep(delay / 1000)
)py", nullptr},
    {"micropyGPS", kPython, R"py(
class MicropyGPS:
    def __init__(self, local_offset=0, location_formatting="ddm"):
        self.local_offset = local_offset
        self.coord_format = location_formatting
        self._line = ""
        self._on = False
        self.clean_sentences = self.parsed_sentences = self.crc_fails = 0
        self.gps_segments = []
        self.timestamp = [0, 0, 0.0]
        self.date = [0, 0, 0]
        self._latitude = [0, 0.0, "N"]
        self._longitude = [0, 0.0, "W"]
        self.speed = [0.0, 0.0, 0.0]
        self.course = 0.0
        self.altitude = self.geoid_height = 0.0
        self.satellites_in_view = self.satellites_in_use = 0
        self.satellites_used = []
        self.hdop = self.pdop = self.vdop = 0.0
        self.valid = False
        self.fix_stat = 0
        self.fix_type = 1
    def _shown(self, a):
        if self.coord_format == "dd":
            return [a[0] + a[1] / 60, a[2]]
        if self.coord_format == "dms":
            m = int(a[1])
            return [a[0], m, round((a[1] - m) * 60), a[2]]
        return a
    @property
    def latitude(self): return self._shown(self._latitude)
    @property
    def longitude(self): return self._shown(self._longitude)
    def update(self, new_char):
        if new_char == "$":
            self._on, self._line = True, ""
            return None
        if not self._on:
            return None
        if new_char in "\r\n":
            self._on = False
            return None
        self._line += new_char
        if len(self._line) > 90:
            self._on = False
        elif len(self._line) > 3 and self._line[-3] == "*":
            self._on = False
            crc = 0
            for c in self._line[:-3]:
                crc ^= ord(c)
            self.clean_sentences += 1
            if self._line[-2:].upper() != "%02X" % crc:
                self.crc_fails += 1
                return None
            f = self.gps_segments = self._line[:-3].split(",")
            how = getattr(self, "_" + f[0][2:].lower(), None)
            if how and how(f):
                self.parsed_sentences += 1
                return f[0]
        return None
    def _time(self, s):
        if s:
            self.timestamp = [(int(s[:2]) + self.local_offset) % 24, int(s[2:4]), float(s[4:])]
        else:
            self.timestamp = [0, 0, 0.0]
    def _place(self, a, b, c, d):
        if a and c:
            self._latitude = [int(a[:2]), float(a[2:]), b]
            self._longitude = [int(c[:3]), float(c[3:]), d]
    def _rmc(self, f):
        self._time(f[1])
        self.date = [int(f[9][:2]), int(f[9][2:4]), int(f[9][4:6])] if f[9] else [0, 0, 0]
        self.valid = f[2] == "A"
        if self.valid:
            self._place(f[3], f[4], f[5], f[6])
            v = float(f[7]) if f[7] else 0.0
            self.speed = [v, v * 1.151, v * 1.852]
            self.course = float(f[8]) if f[8] else 0.0
        return True
    def _gll(self, f):
        self._time(f[5])
        self.valid = f[6] == "A"
        if self.valid:
            self._place(f[1], f[2], f[3], f[4])
        return True
    def _vtg(self, f):
        self.course = float(f[1]) if f[1] else 0.0
        v = float(f[5]) if f[5] else 0.0
        self.speed = [v, v * 1.151, v * 1.852]
        return True
    def _gga(self, f):
        self._time(f[1])
        self.satellites_in_use = int(f[7])
        self.fix_stat = int(f[6])
        self.hdop = float(f[8]) if f[8] else 0.0
        if self.fix_stat:
            self._place(f[2], f[3], f[4], f[5])
            self.altitude = float(f[9]) if f[9] else 0.0
            self.geoid_height = float(f[11]) if f[11] else 0.0
        return True
    def _gsa(self, f):
        self.fix_type = int(f[2])
        self.satellites_used = [int(s) for s in f[3:15] if s]
        self.pdop, self.hdop, self.vdop = float(f[15]), float(f[16]), float(f[17])
        self.valid = self.fix_type > 1
        return True
    def _gsv(self, f):
        self.satellites_in_view = int(f[3])
        return True
    def _text(self, a):
        if self.coord_format == "dd":
            return "%s° %s" % (a[0], a[1])
        if self.coord_format == "dms":
            return "%s° %s' %s\" %s" % (a[0], a[1], a[2], a[3])
        return "%s° %s' %s" % (a[0], a[1], a[2])
    def latitude_string(self): return self._text(self.latitude)
    def longitude_string(self): return self._text(self.longitude)
    def speed_string(self, unit="kph"):
        if unit == "mph":
            return "%s mph" % self.speed[1]
        if unit == "knot":
            return "%s knots" % self.speed[0] if self.speed[0] != 1 else "%s knot" % self.speed[0]
        return "%s km/h" % self.speed[2]
    def date_string(self, formatting="s_mdy", century="20"):
        d, m, y = self.date
        if formatting == "long":
            names = ("January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December")
            end = "st" if d in (1, 21, 31) else "nd" if d in (2, 22) else "rd" if d in (3, 23) else "th"
            return "%s %d%s, %s%02d" % (names[max(1, m) - 1], d, end, century, y)
        return "%02d/%02d/%02d" % ((d, m, y) if formatting == "s_dmy" else (m, d, y))
    def compass_direction(self):
        names = ("N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE", "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW")
        return names[int((self.course + 11.25) % 360 // 22.5)]
)py", nullptr},

    // ---- The Raspberry Pi: SPI
    {"spidev", kPi, R"py(
import _wires
_PORTS = ((11, 10, 9, (8, 7)), (21, 20, 19, (18, 17, 16)))
class SpiDev:
    def __init__(self, bus=None, client=None):
        self._w = None
        self._hz, self._mode, self._alone, self._chip = 125000000, 0, False, -1
        if bus is not None:
            self.open(bus, client)
    def open(self, bus, device):
        if not (0 <= bus < 2 and 0 <= device < len(_PORTS[bus][3])):
            raise FileNotFoundError(2, "No such file or directory")
        clock, out, back, chips = _PORTS[bus]
        self._chip = chips[device]
        self._w = _wires.spi(clock, out, back, self._chip, 1000000, self._mode, 0.00002)
        self._set()
    def open_path(self, path):
        name = path.split("/")[-1]
        if not name.startswith("spidev") or len(name) != 9:
            raise FileNotFoundError(2, "No such file or directory")
        self.open(int(name[6]), int(name[8]))
    def close(self): self._w = None
    def fileno(self): return 3 if self._w else -1
    def _set(self):
        # (The chip divides 500 MHz by an even number.)
        if self._w:
            self._w._set(250000000 / max(1, -(-250000000 // max(1, self._hz))), self._mode, None, -1 if self._alone else self._chip)
    def _send(self, all, speed=0, some=True):
        if self._w is None:
            raise OSError(9, "Bad file descriptor")
        if not isinstance(all, (list, tuple, bytes, bytearray)):
            raise TypeError("Argument must be a sequence, not '%s'." % type(all).__name__)
        if len(all) == 0 and some:
            raise TypeError("Empty argument list.")
        if len(all) > 4096 and some:
            raise OverflowError("Argument list size exceeds 4096 bytes.")
        for v in all:
            if not isinstance(v, int):
                raise TypeError("Non-Int/Long value in arguments: %x." % id(v))
        if speed:
            own, self._hz = self._hz, speed
            self._set()
        r = self._w._swap(bytes([v & 255 for v in all]))
        if speed:
            self._hz = own
            self._set()
        return r
    def xfer(self, values, speed_hz=0, delay_usecs=0, bits_per_word=8): return list(self._send(values, speed_hz))
    xfer2 = xfer
    def xfer3(self, values, speed_hz=0, delay_usecs=0, bits_per_word=8): return list(self._send(values, speed_hz, False))
    def writebytes(self, values): self._send(values)
    def writebytes2(self, values): self._send(bytes(values), 0, False)
    def readbytes(self, n): return list(self._send(bytes(n)))
    @property
    def max_speed_hz(self): return self._hz
    @max_speed_hz.setter
    def max_speed_hz(self, hz):
        if not isinstance(hz, int):
            raise TypeError("The max_speed_hz attribute must be an integer")
        self._hz = hz
        self._set()
    @property
    def mode(self): return self._mode
    @mode.setter
    def mode(self, mode):
        if not isinstance(mode, int) or not 0 <= mode <= 3:
            raise TypeError("The mode attribute must be an integer between 0 and 3.")
        self._mode = mode
        self._set()
    @property
    def no_cs(self): return self._alone
    @no_cs.setter
    def no_cs(self, yes):
        self._alone = bool(yes)
        self._set()
    @property
    def bits_per_word(self): return 8
    @bits_per_word.setter
    def bits_per_word(self, n):
        if not 8 <= n <= 32:
            raise TypeError("invalid bits_per_word (8 to 32)")
        if n != 8:
            raise OSError(22, "Invalid argument")
    def _not(self, yes):
        if yes:
            raise OSError(22, "Invalid argument")
    lsbfirst = property(lambda self: False, _not)
    loop = property(lambda self: False, _not)
    threewire = property(lambda self: False, _not)
    cshigh = property(lambda self: False, _not)
    read0 = False
    def __enter__(self): return self
    def __exit__(self, *e): self.close()
)py", nullptr},
    {"adafruit_bus_device.spi_device", kPi, R"py(
class SPIDevice:
    def __init__(self, spi, chip_select=None, *, cs_active_value=False, baudrate=100000, polarity=0, phase=0, extra_clocks=0):
        self.spi = spi
        self.baudrate = baudrate
        self.polarity = polarity
        self.phase = phase
        self.extra_clocks = extra_clocks
        self.chip_select = chip_select
        self.cs_active_value = cs_active_value
        if chip_select:
            chip_select.switch_to_output(value=not cs_active_value)
    def __enter__(self):
        while not self.spi.try_lock():
            pass
        self.spi.configure(baudrate=self.baudrate, polarity=self.polarity, phase=self.phase)
        if self.chip_select:
            self.chip_select.value = self.cs_active_value
        return self.spi
    def __exit__(self, *e):
        if self.chip_select:
            self.chip_select.value = not self.cs_active_value
        if self.extra_clocks > 0:
            self.spi.write(b"\xff" * ((self.extra_clocks + 7) // 8))
        self.spi.unlock()
        return False
)py", nullptr},
    {"adafruit_mcp3xxx.mcp3008", kPi, R"py(
from adafruit_bus_device.spi_device import SPIDevice
P0, P1, P2, P3, P4, P5, P6, P7 = range(8)
class MCP3008:
    def __init__(self, spi_bus, cs, ref_voltage=3.3):
        self._device = SPIDevice(spi_bus, cs)
        self.reference_voltage = ref_voltage
    def read(self, pin, is_differential=False):
        got = bytearray(3)
        with self._device as spi:
            spi.write_readinto(bytes((1, (not is_differential) << 7 | pin << 4, 0)), got)
        return (got[1] & 3) << 8 | got[2]
)py", nullptr},
    {"adafruit_mcp3xxx.analog_in", kPi, R"py(
_PAIRS = {(0, 1): 0, (1, 0): 1, (2, 3): 2, (3, 2): 3, (4, 5): 4, (5, 4): 5, (6, 7): 6, (7, 6): 7}
class AnalogIn:
    def __init__(self, mcp, positive_pin, negative_pin=None):
        self._mcp = mcp
        self.is_differential = negative_pin is not None
        if self.is_differential and (positive_pin, negative_pin) not in _PAIRS:
            raise ValueError(f"Differential pin mapping not defined. Please read the datasheet for valid differential channels.")
        self._pin = _PAIRS[(positive_pin, negative_pin)] if self.is_differential else positive_pin
    @property
    def value(self): return self._mcp.read(self._pin, self.is_differential) << 6
    @property
    def voltage(self): return self._mcp.read(self._pin, self.is_differential) * self._mcp.reference_voltage / 1023
)py", nullptr},

    // ---- The Raspberry Pi: displays with colours
    {"luma.lcd.device", kPi, R"py(
import _wires
import luma.core.error
from luma.core.device import device
from _panel import Panel
class st7735(device):
    def __init__(self, serial_interface=None, width=160, height=128, rotate=0, framebuffer=None, h_offset=0, v_offset=0, bgr=False, inverse=False, gpio_LIGHT=18, active_low=True, gpio=None, **kwargs):
        if (width, height) not in ((160, 80), (160, 128), (128, 128)):
            raise luma.core.error.DeviceDisplayModeError(f"Unsupported display mode: {width} x {height}")
        self._light, self._low = gpio_LIGHT, active_low
        self._begin(width, height, rotate, "RGB")
        s = self._serial_interface = serial_interface
        p = self._p = Panel(s._w(), None, s._DC, height, width, v_offset, h_offset, 7)
        how = 0x60 | (8 if bgr else 0)
        p.begin(how, 6)
        if inverse:
            p.say(0x21)
        self.contrast(0xcf)
        self.backlight(True)
        p.turn(3, how)
        p.flush()
        p.c.watch(True)
        # Then the picture's own turning, on top of that of the glass
        self._own = None
        if rotate & 3:
            from PIL import Image
            self._own = Image.new("RGB", (width, height))
            self._own._c.turn(rotate)
    def command(self, *cmd): self._serial_interface.command(*cmd)
    def data(self, data): self._serial_interface.data(data)
    def display(self, image):
        assert image.mode == self.mode, "Image must be in mode %s" % self.mode
        assert image.size == self.size, "Image must be of the display's size"
        if self._own is None:
            self._p.c.take(image._c)
        else:
            self._own._c.take(image._c)
            self._own._c.turn(0)
            self._p.c.take(self._own._c)
            self._own._c.turn(self._turn)
        self._p.flush()
    def contrast(self, level):
        assert 0 <= level <= 255
        self._p.say(0x81, bytes((level,)))
    def backlight(self, is_on):
        if self._light is not None:
            _wires.output(self._light, is_on != self._low)
    def show(self): self._p.say(0x29)
    def hide(self): self._p.say(0x28)
)py", nullptr},
    {"adafruit_rgb_display.rgb", kPi, R"py(
def color565(r, g=0, b=0):
    if isinstance(r, (tuple, list)):
        r, g, b = r[:3]
    return (r & 0xf8) << 8 | (g & 0xfc) << 3 | b >> 3
)py", nullptr},
    {"adafruit_rgb_display", kPi, "from adafruit_rgb_display.rgb import color565\n", nullptr},
    {"adafruit_rgb_display.st7735", kPi, R"py(
from _panel import Panel
class ST7735R:
    def __init__(self, spi, dc, cs, rst=None, width=128, height=160, baudrate=16000000, polarity=0, phase=0, *, x_offset=0, y_offset=0, rotation=0, bgr=False, invert=False):
        if rotation not in (0, 90, 180, 270):
            raise ValueError("Rotation must be 0/90/180/270")
        self.width, self.height, self._rotation = width, height, rotation
        self._spi, self._how = spi, (max(1000, baudrate), polarity, phase)
        for pin in (dc, cs, rst):
            if pin:
                pin.switch_to_output(value=True)
        self._p = p = Panel(self._port(), cs._id if cs else None, dc._id, width, height, x_offset, y_offset)
        if rst:
            p.reset(rst._id)
        p.begin(0xc0 if bgr else 0xc8)
        if invert:
            p.say(0x21)
    def _port(self):
        while not self._spi.try_lock():
            pass
        self._spi.configure(baudrate=self._how[0], polarity=self._how[1], phase=self._how[2])
        self._spi.unlock()
        return self._spi._w
    def _show(self):
        self._port()
        self._p.flush()
    @property
    def rotation(self): return self._rotation
    @rotation.setter
    def rotation(self, val):
        if val not in (0, 90, 180, 270):
            raise ValueError("Rotation must be 0/90/180/270")
        self._rotation = val
    def pixel(self, x, y, color=None):
        if color is None:
            return self._p.c.pixel(x, y)
        if 0 <= x < self.width and 0 <= y < self.height:
            self._p.c.pixel(x, y, color)
            self._show()
    def image(self, img, rotation=None, x=0, y=0):
        if img.mode != "RGB":
            raise ValueError("Image must be in mode RGB or RGBA")
        k = self._rotation if rotation is None else rotation
        if k not in (0, 90, 180, 270):
            raise ValueError("Rotation must be 0/90/180/270")
        if k:
            img = img.rotate(k, expand=True)
        if x < 0 or y < 0 or x + img.width > self.width or y + img.height > self.height:
            raise ValueError("Image must not exceed dimensions of display ({0}x{1}).".format(self.width, self.height))
        self._p.c.blit(_small(img)._c, x, y)
        self._show()
    def fill_rectangle(self, x, y, width, height, color):
        self._p.c.fill_rect(x, y, width, height, color)
        self._show()
    def fill(self, color=0): self.fill_rectangle(0, 0, self.width, self.height, color)
    def hline(self, x, y, width, color): self.fill_rectangle(x, y, width, 1, color)
    def vline(self, x, y, height, color): self.fill_rectangle(x, y, 1, height, color)
class _Small:
    def __init__(self, img):
        import _draw
        self._c = _draw.canvas(bytearray(2 * img.width * img.height), img.width, img.height, 8)
        self._c.take(img._c, 4)
_small = _Small
ST7735 = ST7735R
)py", nullptr},

    // ---- The Raspberry Pi: rows of LEDs
    {"luma.led_matrix.device", kPi, R"py(
import luma.core.error
from luma.core.device import device
class max7219(device):
    def __init__(self, serial_interface=None, width=8, height=8, cascaded=None, rotate=0, block_orientation=0, blocks_arranged_in_reverse_order=False, contrast=0x70, **kwargs):
        if cascaded is not None:
            width, height = cascaded * 8, 8
        if width <= 0 or width % 8 or height <= 0 or height % 8:
            raise luma.core.error.DeviceDisplayModeError(f"Unsupported display mode: {width} x {height}")
        assert block_orientation in (0, 90, -90, 180)
        self._serial_interface = serial_interface
        self._begin(width, height, rotate, "1")
        self.cascaded = cascaded or width * height // 64
        self._blocks = [(x, y) for y in range(height - 8, -8, -8) for x in range(width - 8, -8, -8)]
        if blocks_arranged_in_reverse_order:
            self._blocks.reverse()
        # Which dot of the picture is bit 'b' of digit 'd' in a block at 0, 0
        self._dots = [[{0: (d, b), 90: (7 - b, d), 180: (7 - d, 7 - b), -90: (b, 7 - d)}[block_orientation] for b in range(8)] for d in range(8)]
        from PIL import Image
        self._seen = Image.new("1", (width, height))
        self._seen._c.turn(rotate)
        self.all(11, 7)
        self.all(9, 0)
        self.all(15, 0)
        self.contrast(contrast)
        self.clear()
        self.show()
    def all(self, register, value): self.data([register, value] * self.cascaded)
    def data(self, data): self._serial_interface.data(data)
    def display(self, image):
        assert image.mode == self.mode, "Image must be in mode %s" % self.mode
        assert image.size == self.size, "Image must be of the display's size"
        c = self._seen._c
        c.turn(self._turn)
        c.take(image._c)
        c.turn(0)
        for d in range(8):
            row = bytearray()
            for x, y in self._blocks:
                v = 0
                for b in range(8):
                    i, j = self._dots[d][b]
                    if c.pixel(x + i, y + j):
                        v |= 1 << b
                row.append(d + 1)
                row.append(v)
            self.data(row)
    def contrast(self, value):
        assert 0 <= value <= 255
        self.all(10, value >> 4)
    def show(self): self.all(12, 1)
    def hide(self): self.all(12, 0)
)py", nullptr},
    {"luma.core.virtual", kPi, R"py(
from PIL import Image
from luma.core.device import device as _Base
class viewport(_Base):
    def __init__(self, device, width, height, mode=None, dither=False):
        self._begin(width, height, 0, mode or device.mode)
        self._device = device
        self._image = Image.new(self.mode, self.size)
        self._position = (0, 0)
    def display(self, image):
        assert image.mode == self.mode, "Image must be in mode %s" % self.mode
        assert image.size == self.size, "Image must be of the display's size"
        self._image = image.copy()
        self.refresh()
    def set_position(self, xy):
        self._position = xy
        self.refresh()
    def refresh(self):
        x, y = self._position
        w, h = self._device.size
        assert 0 <= x <= self.width - w and 0 <= y <= self.height - h, "Position is outside of the virtual image"
        self._device.display(self._image.crop((x, y, x + w, y + h)))
_SEGMENTS = {" ": 0, "-": 1, "_": 8, "'": 2, "0": 0x7e, "1": 0x30, "2": 0x6d, "3": 0x79, "4": 0x33, "5": 0x5b, "6": 0x5f, "7": 0x70, "8": 0x7f, "9": 0x7b,
    "a": 0x7d, "b": 0x1f, "c": 0x0d, "d": 0x3d, "e": 0x6f, "f": 0x47, "g": 0x7b, "h": 0x17, "i": 0x10, "j": 0x18, "l": 6, "n": 0x15, "o": 0x1d, "p": 0x67, "q": 0x73, "r": 5, "s": 0x5b, "t": 0x0f, "u": 0x1c, "v": 0x1c, "y": 0x3b, "z": 0x6d,
    "A": 0x77, "B": 0x7f, "C": 0x4e, "D": 0x7e, "E": 0x4f, "F": 0x47, "G": 0x5e, "H": 0x37, "I": 0x30, "J": 0x38, "L": 0x0e, "N": 0x76, "O": 0x7e, "P": 0x67, "Q": 0x73, "R": 0x46, "S": 0x5b, "T": 0x70, "U": 0x3e, "V": 0x3e, "Y": 0x33, "Z": 0x6d,
    ",": 0x80, ".": 0x80, "=": 9, "\xb0": 0x63}
class sevensegment:
    def __init__(self, device, undefined="_", segment_mapper=None):
        self.device = device
        self.undefined = undefined
        self._n = device.width * device.height // 8
        self.text = ""
    @property
    def text(self): return self._text
    @text.setter
    def text(self, value):
        all = []
        for c in str(value):
            if c == "." and all and not all[-1] & 0x80:
                all[-1] |= 0x80
            else:
                all.append(_SEGMENTS.get(c, _SEGMENTS.get(self.undefined, 8)))
        if len(all) > self._n:
            raise OverflowError("Device's capabilities insufficient for value '{0}'".format(value))
        self._text = str(value)
        all += [0] * (self._n - len(all))
        for d in range(8):
            row = []
            for k in range(self._n // 8 - 1, -1, -1):
                row += [d + 1, all[8 * k + 7 - d]]
            self.device.data(row)
)py", nullptr},
    {"luma.core.sprite_system", kPi, R"py(
import time
class framerate_regulator:
    def __init__(self, fps=16.67):
        self.max_sleep_time = -1 if fps == 0 else 1 / fps
        self.called = 0
        self.start_time = self.last_time = None
    def __enter__(self):
        self.enter_time = time.perf_counter()
        if self.start_time is None:
            self.start_time = self.last_time = self.enter_time
        return self
    def __exit__(self, *e):
        self.called += 1
        if self.max_sleep_time >= 0:
            left = self.max_sleep_time - (time.perf_counter() - self.last_time)
            if left > 0:
                time.sleep(left)
        self.last_time = time.perf_counter()
        return False
    def effective_FPS(self): return self.called / (time.perf_counter() - self.start_time)
)py", nullptr},
    {"luma.core.legacy.font", kPi, R"py(
import _draw
# All of them have the same letters here: eight rows high, a byte for each column, the lowest bit at the top.
class _Font:
    def __init__(self): self._known = {}
    def __getitem__(self, code):
        if code not in self._known:
            b = bytearray(8)
            _draw.canvas(b, 8, 8, 0).letters(chr(code), 0, 0, 1)
            self._known[code] = list(b)
        return self._known[code]
DEFAULT_FONT = CP437_FONT = SINCLAIR_FONT = LCD_FONT = UKR_FONT = TINY_FONT = ATARI_FONT = SPECCY_FONT = _Font()
class proportional:
    def __init__(self, font): self._font = font
    def __getitem__(self, code):
        b = list(self._font[code])
        if code == 32:
            return b[:4]
        while len(b) > 1 and b[-1] == 0:
            b.pop()
        while len(b) > 1 and b[0] == 0:
            b.pop(0)
        return b + [0]
tolerant = proportional
)py", nullptr},
    {"luma.core.legacy", kPi, R"py(
from luma.core.render import canvas
from luma.core.virtual import viewport
from luma.core.sprite_system import framerate_regulator
from luma.core.legacy.font import DEFAULT_FONT
def textsize(txt, font=None):
    font = font or DEFAULT_FONT
    return (sum([len(font[ord(c)]) for c in txt]), 8)
def text(draw, xy, txt, fill=None, font=None):
    font = font or DEFAULT_FONT
    x, y = xy
    for c in txt:
        for b in font[ord(c)]:
            for j in range(8):
                if b >> j & 1:
                    draw.point((x, y + j), fill=fill)
            x += 1
def show_message(device, msg, y_offset=0, fill=None, font=None, scroll_delay=0.03):
    regulator = framerate_regulator(0 if scroll_delay == 0 else 1 / scroll_delay)
    x = device.width
    w = textsize(msg, font)[0]
    virtual = viewport(device, width=w + x + x, height=device.height)
    with canvas(virtual) as draw:
        text(draw, (x, y_offset), msg, font=font, fill=fill)
    for i in range(w + x + 1):
        with regulator:
            virtual.set_position((i, 0))
)py", nullptr},

    // ---- The Raspberry Pi: strings of lights
    {"_lights", kPi, R"py(
import _wires
PINS = (10, 12, 13, 18, 19, 21)
def fits(pin): return _wires.board() == "PI5" or pin in PINS
def send(pin, b): _wires.lights(pin, b, 417, 833, 833, 417)
)py", nullptr},
    {"rainbowio", kPi, R"py(
def colorwheel(pos):
    pos = int(pos) % 256
    if pos < 85:
        return (255 - pos * 3) << 16 | (pos * 3) << 8
    if pos < 170:
        pos -= 85
        return (255 - pos * 3) << 8 | pos * 3
    pos -= 170
    return (pos * 3) << 16 | 255 - pos * 3
)py", nullptr},
    {"adafruit_pixelbuf", kPi, "from rainbowio import colorwheel\nfrom neopixel import NeoPixel as PixelBuf\n", nullptr},
    {"neopixel", kPi, R"py(
import time, _lights
from rainbowio import colorwheel
RGB, GRB, BGR, RGBW, GRBW = "RGB", "GRB", "BGR", "RGBW", "GRBW"
class NeoPixel:
    def __init__(self, pin, n, *, bpp=3, brightness=1.0, auto_write=True, pixel_order=None):
        if isinstance(pixel_order, tuple):
            pixel_order = "".join(["RGBW"[k] for k in pixel_order])
        self.byteorder = pixel_order or (GRB if bpp == 3 else GRBW)
        self.bpp = len(self.byteorder)
        self.n = n
        self._pin = pin.id
        self._place = ["RGBW".index(c) for c in self.byteorder]
        self._all = [(0, 0, 0, 0)] * n
        self._bright = min(max(brightness, 0.0), 1.0)
        self.auto_write = auto_write
    def _colour(self, v):
        if isinstance(v, int):
            return (v >> 16 & 255, v >> 8 & 255, v & 255, 0)
        if not 3 <= len(v) <= 4 or len(v) > self.bpp:
            raise ValueError("Expected tuple of length {}, got {}".format(self.bpp, len(v)))
        return tuple([int(k) & 255 for k in v]) + ((0,) if len(v) == 3 else ())
    def _place_of(self, i):
        if not -self.n <= i < self.n:
            raise IndexError("pixelbuf index out of range")
        return i % self.n
    def __setitem__(self, i, v):
        if isinstance(i, slice):
            where = range(*i.indices(self.n))
            if len(v) != len(where):
                raise ValueError("Slice and input sequence size do not match.")
            for k, one in zip(where, v):
                self._all[k] = self._colour(one)
        else:
            self._all[self._place_of(i)] = self._colour(v)
        if self.auto_write:
            self.show()
    def __getitem__(self, i):
        if isinstance(i, slice):
            return [v[:self.bpp] for v in self._all[i]]
        return self._all[self._place_of(i)][:self.bpp]
    def __len__(self): return self.n
    def __iter__(self): return iter([v[:self.bpp] for v in self._all])
    def __repr__(self): return "[" + ", ".join([str(v) for v in self]) + "]"
    def fill(self, color):
        self._all = [self._colour(color)] * self.n
        if self.auto_write:
            self.show()
    def show(self):
        if not _lights.fits(self._pin):
            raise RuntimeError("ws2811_init failed with code -11 (Selected GPIO not possible)")
        b = bytearray()
        for v in self._all:
            for k in self._place:
                b.append(int(v[k] * self._bright))
        _lights.send(self._pin, b)
        time.sleep(0.001 * (len(b) // 100 + 1))
    write = show
    @property
    def brightness(self): return self._bright
    @brightness.setter
    def brightness(self, value):
        value = min(max(value, 0.0), 1.0)
        if value != self._bright:
            self._bright = value
            if self.auto_write:
                self.show()
    def deinit(self):
        self._all = [(0, 0, 0, 0)] * self.n
        self.show()
    def __enter__(self): return self
    def __exit__(self, *e): self.deinit()
)py", nullptr},
    {"rpi_ws281x", kPi, R"py(
import _lights, time
class ws:
    WS2811_STRIP_RGB, WS2811_STRIP_RBG, WS2811_STRIP_GRB, WS2811_STRIP_GBR, WS2811_STRIP_BRG, WS2811_STRIP_BGR = 0x100800, 0x100008, 0x081000, 0x080010, 0x001008, 0x000810
    SK6812_STRIP_RGBW, SK6812_STRIP_RBGW, SK6812_STRIP_GRBW, SK6812_STRIP_GBRW, SK6812_STRIP_BRGW, SK6812_STRIP_BGRW = 0x18100800, 0x18100008, 0x18081000, 0x18080010, 0x18001008, 0x18000810
    WS2812_STRIP = SK6812_STRIP = 0x081000
    SK6812W_STRIP = 0x18081000
def Color(red, green, blue, white=0): return white << 24 | red << 16 | green << 8 | blue
class PixelStrip:
    def __init__(self, num, pin, freq_hz=800000, dma=10, invert=False, brightness=255, channel=0, strip_type=None, gamma=None):
        t = ws.WS2811_STRIP_GRB if strip_type is None else strip_type
        self.size, self._pin, self._channel, self._bright = num, pin, channel, brightness
        self._shifts = [t >> 16 & 255, t >> 8 & 255, t & 255] + ([24] if t >> 24 else [])
        self._gamma = gamma
        self._all = [0] * num
        self._ready = 0
    def begin(self):
        if not _lights.fits(self._pin) or (self._pin in (13, 19)) != (self._channel == 1):
            raise RuntimeError("ws2811_init failed with code -11 (Selected GPIO not possible)")
        self._ready = 1
    def show(self):
        if not self._ready:
            raise RuntimeError("begin() is missing: it must be called once before show()")
        b = bytearray()
        for c in self._all:
            for s in self._shifts:
                v = (c >> s & 255) * (self._bright + 1) >> 8
                b.append(self._gamma[v] if self._gamma else v)
        _lights.send(self._pin, b)
        time.sleep(0.0003)
    def __len__(self): return self.size
    def __getitem__(self, pos): return self._all[pos]
    def __setitem__(self, pos, value):
        if isinstance(pos, slice):
            for k in range(*pos.indices(self.size)):
                self._all[k] = value
        elif 0 <= pos < self.size:
            self._all[pos] = value
    def setPixelColor(self, n, color): self[n] = color
    def setPixelColorRGB(self, n, red, green, blue, white=0): self[n] = Color(red, green, blue, white)
    def getPixelColor(self, n): return self._all[n]
    def getPixels(self): return self._all
    def numPixels(self): return self.size
    def setBrightness(self, brightness): self._bright = brightness & 255
    def getBrightness(self): return self._bright
    def setGamma(self, gamma): self._gamma = gamma
Adafruit_NeoPixel = PixelStrip
)py", nullptr},

    // ---- The Raspberry Pi: a single wire
    {"adafruit_dht", kPi, R"py(
import time, _damp
class DHTBase:
    def __init__(self, old, pin, low):
        self._old, self._pin, self._low = old, pin.id, low
        self._last = 0
        self._t = self._h = None
    def measure(self):
        if self._last and time.monotonic() - self._last <= 2:
            return
        self._last = time.monotonic()
        b = _damp.ask(self._pin, self._low)
        time.sleep(0.25)
        if isinstance(b, int):
            raise RuntimeError("DHT sensor not found, check wiring" if b < 5 else "A full buffer was not returned. Try again.")
        if not _damp.right(b):
            raise RuntimeError("Checksum did not validate. Try again.")
        h, t = _damp.percent(b, self._old), _damp.celsius(b, self._old)
        if self._old:
            h, t = b[0], b[2] + (b[3] & 127) * 0.1 if not b[3] & 128 else -b[2] - (b[3] & 127) * 0.1
        if not 0 <= h <= 100:
            raise RuntimeError("Received unplausible data. Try again.")
        self._h, self._t = round(h, 1), round(t, 1)
    @property
    def temperature(self):
        self.measure()
        return self._t
    @property
    def humidity(self):
        self.measure()
        return self._h
    def exit(self): pass
    def __enter__(self): return self
    def __exit__(self, *e): self.exit()
class DHT11(DHTBase):
    def __init__(self, pin, use_pulseio=True): super().__init__(True, pin, 0.018)
class DHT22(DHTBase):
    def __init__(self, pin, use_pulseio=True): super().__init__(False, pin, 0.001)
DHT21 = DHT22
)py", nullptr},
    {"Adafruit_DHT", kPi, R"py(
import time, _damp
DHT11, DHT22, AM2302 = 11, 22, 22
SENSORS = (11, 22)
def read(sensor, pin, platform=None):
    if sensor not in SENSORS:
        raise ValueError("Expected DHT11, DHT22, or AM2302 sensor value.")
    if pin is None or not 0 <= int(pin) <= 31:
        raise ValueError("Pin must be a valid GPIO number 0 to 31.")
    b = _damp.ask(int(pin), 0.02)
    if isinstance(b, int) or not _damp.right(b):
        return (None, None)
    if sensor == 11:
        return (float(b[0]), float(b[2]))
    return (_damp.percent(b, False), _damp.celsius(b, False))
def read_retry(sensor, pin, retries=15, delay_seconds=2, platform=None):
    for k in range(retries):
        h, t = read(sensor, pin)
        if h is not None and t is not None:
            return (h, t)
        time.sleep(delay_seconds)
    return (None, None)
)py", nullptr},
    {"w1thermsensor", kPi, R"py(
import time, _wires, _dallas
class W1ThermSensorError(Exception): pass
class NoSensorFoundError(W1ThermSensorError): pass
class SensorNotReadyError(W1ThermSensorError): pass
class ResetValueError(W1ThermSensorError): pass
class UnsupportedUnitError(W1ThermSensorError): pass
class Unit:
    DEGREES_C, DEGREES_F, KELVIN = "celsius", "fahrenheit", "kelvin"
class _Sort:
    def __init__(self, name, value): self.name, self.value = name, value
class Sensor:
    DS18S20, DS1822, DS18B20 = _Sort("DS18S20", 0x10), _Sort("DS1822", 0x22), _Sort("DS18B20", 0x28)
_PIN = 4  # (the kernel's, as raspi-config sets it up)
def _all():
    return [r for r in _dallas.scan(_PIN, 1) if r[0] in (0x10, 0x22, 0x28)]
def _id(rom): return "".join(["%02x" % b for b in reversed(rom[1:7])])
class W1ThermSensor:
    def __init__(self, sensor_type=None, sensor_id=None, offset=0.0, offset_unit=Unit.DEGREES_C, calibration_data=None):
        self.offset = offset
        self._rom = None
        for r in _all():
            if (sensor_type is None or r[0] == sensor_type.value) and (sensor_id is None or _id(r) == sensor_id):
                self._rom = r
                break
        if self._rom is None:
            what = "Could not find any sensor" if sensor_id is None else "Could not find sensor of type %s with id %s" % (sensor_type.name if sensor_type else "DS18B20", sensor_id)
            raise NoSensorFoundError(what + "\nPlease check cabling and check your /boot/config.txt for\ndtoverlay=w1-gpio")
        self.id = _id(self._rom)
        self.type = Sensor.DS18S20 if self._rom[0] == 0x10 else Sensor.DS1822 if self._rom[0] == 0x22 else Sensor.DS18B20
        self.name = self.type.name
    @classmethod
    def get_available_sensors(cls, types=None): return [cls(None, _id(r)) for r in _all() if types is None or r[0] in [t.value for t in types]]
    def __repr__(self): return "W1ThermSensor(sensor_type=%s, sensor_id='%s')" % (self.name, self.id)
    def __str__(self): return 'W1ThermSensor(name="%s", type=%s(0x%x), id="%s")' % (self.name, self.name, self.type.value, self.id)
    def exists(self): return _id(self._rom) in [_id(r) for r in _all()]
    def _tell(self, *what):
        if not _wires.reset(_PIN):
            raise NoSensorFoundError("Could not find sensor of type %s with id %s" % (self.name, self.id))
        _wires.tell(_PIN, b"\x55" + self._rom + bytes(what))
    def _pad(self):
        for k in range(10):
            self._tell(0xbe)
            b = _wires.hear(_PIN, 72)
            if _dallas.crc8(b) == 0:
                return b
            time.sleep(0.1)
        raise SensorNotReadyError("Sensor %s is not yet ready to read temperature" % self.id)
    def get_resolution(self): return (self._pad()[4] >> 5 & 3) + 9
    def set_resolution(self, resolution, persist=False):
        if not 9 <= resolution <= 12:
            raise ValueError("The given sensor resolution '%s' is out of range (9-12)" % resolution)
        b = self._pad()
        self._tell(0x4e, b[2], b[3], (resolution - 9) << 5 | 31)
    def get_temperature(self, unit=Unit.DEGREES_C):
        self._tell(0x44)
        time.sleep(0.75)
        raw = _dallas.raw(self._pad())
        if raw == 0x550:
            raise ResetValueError("Sensor %s yields the reset value of 85 degree millicelsius. Please check the power-supply for the sensor." % self.id)
        t = (raw / 2 if self._rom[0] == 0x10 else raw / 16) + self.offset
        if unit == Unit.DEGREES_C:
            return t
        if unit == Unit.DEGREES_F:
            return t * 1.8 + 32
        if unit == Unit.KELVIN:
            return t + 273.15
        raise UnsupportedUnitError("Only Degrees C, F and Kelvin are supported by the W1ThermSensor package")
    def get_temperatures(self, units):
        t = self.get_temperature()
        return [t if u == Unit.DEGREES_C else t * 1.8 + 32 if u == Unit.DEGREES_F else t + 273.15 for u in units]
)py", nullptr},

    // ---- The Raspberry Pi: what a GPS receiver writes
    {"pynmea2", kPi, R"py(
import datetime
class ParseError(ValueError):
    def __init__(self, message, data):
        ValueError.__init__(self, message, data)
class ChecksumError(ParseError): pass
class SentenceTypeError(ParseError): pass
def _time(s):
    h, m, t = int(s[0:2]), int(s[2:4]), s[4:]
    return datetime.time(h, m, int(t[0:2]), int(round(float("0" + t[2:]) * 1000000)) if t[2:] else 0)
def _date(s): return datetime.datetime.strptime(s, "%d%m%y").date()
_FIELDS = {
    "GGA": (("timestamp", _time), "lat", "lat_dir", "lon", "lon_dir", ("gps_qual", int), "num_sats", "horizontal_dil", ("altitude", float), "altitude_units", "geo_sep", "geo_sep_units", "age_gps_data", "ref_station_id"),
    "RMC": (("timestamp", _time), "status", "lat", "lat_dir", "lon", "lon_dir", ("spd_over_grnd", float), ("true_course", float), ("datestamp", _date), "mag_variation", "mag_var_dir", "mode_indicator", "nav_status"),
    "VTG": (("true_track", float), "true_track_sym", "mag_track", "mag_track_sym", ("spd_over_grnd_kts", float), "spd_over_grnd_kts_sym", ("spd_over_grnd_kmph", float), "spd_over_grnd_kmph_sym", "faa_mode"),
    "GLL": ("lat", "lat_dir", "lon", "lon_dir", ("timestamp", _time), "status", "faa_mode"),
    "GSA": tuple(["mode", "mode_fix_type"] + ["sv_id%02d" % k for k in range(1, 13)] + ["pdop", "hdop", "vdop"]),
    "GSV": tuple(["num_messages", "msg_num", "num_sv_in_view"] + [n + "_%d" % k for k in range(1, 5) for n in ("sv_prn_num", "elevation_deg", "azimuth", "snr")])}
def _degrees(s):
    if not s or s == "0":
        return 0.0
    at = s.index(".") - 2 if "." in s else len(s) - 2
    return (float(s[:at]) if s[:at] else 0.0) + float(s[at:]) / 60
class NMEASentence:
    def __init__(self, talker, sentence_type, data):
        self.talker, self.sentence_type, self.data = talker, sentence_type, list(data)
        self.identifier = lambda: talker + sentence_type + ","
    def _fields(self): return _FIELDS[self.sentence_type]
    def __getattr__(self, name):
        for k, f in enumerate(_FIELDS[self.sentence_type]):
            own, how = (f, None) if isinstance(f, str) else f
            if own == name:
                v = self.data[k] if k < len(self.data) else None
                if v is None or v == "":
                    return None if v is None or how else v
                if how is None:
                    return v
                try:
                    return how(v)
                except ValueError:
                    return v
        raise AttributeError("'%s' object has no attribute '%s'" % (self.sentence_type, name))
    @property
    def latitude(self): return _degrees(self.lat) * (1 if self.lat_dir != "S" else -1)
    @property
    def longitude(self): return _degrees(self.lon) * (1 if self.lon_dir != "W" else -1)
    @property
    def latitude_minutes(self): return self.latitude * 60 % 60
    @property
    def longitude_minutes(self): return self.longitude * 60 % 60
    @property
    def latitude_seconds(self): return self.latitude * 3600 % 60
    @property
    def longitude_seconds(self): return self.longitude * 3600 % 60
    @property
    def is_valid(self):
        t = self.sentence_type
        return self.gps_qual in range(1, 9) if t == "GGA" else self.status == "A" if t in ("RMC", "GLL") else int(self.mode_fix_type) > 1 if t == "GSA" else True
    @property
    def datetime(self):
        t = self.timestamp
        return datetime.datetime.combine(self.datestamp, t)
    def render(self, checksum=True, dollar=True, newline=False):
        s = self.talker + self.sentence_type + "," + ",".join(self.data)
        c = 0
        for b in s.encode():
            c ^= b
        return ("$" if dollar else "") + s + ("*%02X" % c if checksum else "") + ("\r\n" if newline else "")
    def __str__(self): return self.render()
    def __repr__(self):
        r = []
        n = 0
        for f in self._fields():
            name = f if isinstance(f, str) else f[0]
            if n < len(self.data):
                r.append("%s=%r" % (name, getattr(self, name)))
            n += 1
        return "<%s(%s)%s>" % (self.sentence_type, ", ".join(r), " data=%r" % self.data[n:] if len(self.data) > n else "")
def parse(line, check=False):
    s = line.strip()
    body = s[1:] if s[:1] in ("$", "!") else s
    sum = None
    if len(body) > 3 and body[-3] == "*":
        try:
            body, sum = body[:-3], int(body[-2:], 16)
        except ValueError:
            raise ParseError("could not parse data", line)
    if s[:1] not in ("$", "!") and len(body) < 6 or "," not in body:
        raise ParseError("could not parse data", line)
    if sum is None:
        if check:
            raise ChecksumError("checksums are required, but missing from the sentence", line)
    else:
        c = 0
        for b in body.encode():
            c ^= b
        if c != sum:
            raise ChecksumError("checksum does not match: %02X != %02X" % (sum, c), body.split(","))
    data = body.split(",")
    if data[0][2:] not in _FIELDS:
        raise SentenceTypeError("could not parse sentence type: %r" % data[0], line)
    return NMEASentence(data[0][:2], data[0][2:], data[1:])
class NMEAStreamReader:
    def __init__(self, stream=None, errors="raise"):
        if errors not in ("raise", "yield", "ignore"):
            raise ValueError("errors must be one of 'raise', 'yield', 'ignore'")
        self.errors, self.stream, self.buffer = errors, stream, ""
    def next(self, data=None):
        if data is None:
            data = self.stream.readline() if self.stream else ""
        if isinstance(data, bytes):
            data = data.decode("ascii", "ignore")
        self.buffer += data
        lines = self.buffer.split("\n")
        self.buffer = lines.pop()
        r = []
        for one in lines:
            if not one.strip():
                continue
            try:
                r.append(parse(one))
            except ParseError as e:
                if self.errors == "raise":
                    raise e
                if self.errors == "yield":
                    r.append(e)
        return r
)py", nullptr},
};

}  // namespace

const std::vector<Book>& signalBooks() { return kBooks; }

}  // namespace ckt
