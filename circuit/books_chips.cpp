// =============================================================================
//  circuit/books_chips.cpp  -  how to talk to each chip, once for all computers
// =============================================================================
//  The registers of the chips in modules.cpp, seen from the program's side. The
//  libraries that people know (books_pi.cpp, books_micro.cpp, books_sketch.cpp) are
//  thin layers above these. Their names begin with an underscore: programs do not
//  use them.
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int kAll = Book::Pi | Book::Micro | Book::Sketch;

const std::vector<Book> kBooks = {
    // ---- What they have in common
    {"_bus", kAll, R"py(
def wires(bus):
    return getattr(bus, "_w", bus)
def signed(x, bits=16):
    return x - (1 << bits) if x >> (bits - 1) else x
class Device:
    def __init__(self, bus, address):
        self.w = wires(bus)
        self.a = address
    def put(self, *data):
        return self.w._put(self.a, bytes(data))
    def ask(self, register, n):
        return self.w._ask(self.a, bytes((register,)), n)
    def byte(self, register):
        return self.w._ask(self.a, bytes((register,)), 1)[0]
    def word(self, register):
        b = self.w._ask(self.a, bytes((register,)), 2)
        return b[0] << 8 | b[1]
    def short(self, register):
        b = self.w._ask(self.a, bytes((register,)), 2)
        return signed(b[0] << 8 | b[1])
    def put16(self, register, x):
        return self.w._put(self.a, bytes((register, x >> 8 & 255, x & 255)))
    def here(self):
        try:
            return self.w._put(self.a, b"") == 0
        except OSError:
            return False
)py", nullptr},

    // ---- BME280: temperature, humidity, pressure
    {"_bme280", kAll, R"py(
import struct, time
from _bus import Device, signed
class Chip(Device):
    t_fine = 0
    t, p, h = (0,) * 3, (0,) * 9, (0,) * 6
    def id(self):
        return self.byte(0xd0)
    def reset(self):
        self.put(0xe0, 0xb6)
        time.sleep(0.004)
    def load(self):
        a = struct.unpack("<HhhHhhhhhhhhBB", self.ask(0x88, 26))
        b = self.ask(0xe1, 7)
        self.t = a[0:3]
        self.p = a[3:12]
        self.h = (a[13], signed(b[1] << 8 | b[0]), b[2], signed(b[3] << 4 | b[4] & 15, 12), signed(b[5] << 4 | b[4] >> 4, 12), signed(b[6], 8))
    def setup(self, t=1, p=1, h=1, mode=0, filter=0, standby=0):
        self.put(0xf4, 0)
        self.put(0xf2, h)
        self.put(0xf5, standby << 5 | filter << 2)
        self.put(0xf4, t << 5 | p << 2 | mode)
    def busy(self):
        return self.byte(0xf3) & 8 != 0
    def raw(self):
        b = self.ask(0xf7, 8)
        return b[3] << 12 | b[4] << 4 | b[5] >> 4, b[0] << 12 | b[1] << 4 | b[2] >> 4, b[6] << 8 | b[7]
    # After the data sheet, in whole numbers. They give 1/100 degrees, Pa * 256, % * 1024.
    def celsius(self, x):
        t1, t2, t3 = self.t
        a = ((x >> 3) - (t1 << 1)) * t2 >> 11
        b = (x >> 4) - t1
        self.t_fine = a + ((b * b >> 12) * t3 >> 14)
        return self.t_fine * 5 + 128 >> 8
    def pascal(self, x):
        p1, p2, p3, p4, p5, p6, p7, p8, p9 = self.p
        a = self.t_fine - 128000
        b = a * a * p6 + (a * p5 << 17) + (p4 << 35)
        a = (a * a * p3 >> 8) + (a * p2 << 12)
        a = ((1 << 47) + a) * p1 >> 33
        if a == 0:
            return 0
        p = ((1048576 - x << 31) - b) * 3125 // a
        return (p + (p9 * (p >> 13) * (p >> 13) >> 25) + (p8 * p >> 19) >> 8) + (p7 << 4)
    def percent(self, x):
        h1, h2, h3, h4, h5, h6 = self.h
        v = self.t_fine - 76800
        a = (x << 14) - (h4 << 20) - h5 * v + 16384 >> 15
        b = ((v * h6 >> 10) * ((v * h3 >> 11) + 32768) >> 10) + 2097152
        v = a * (b * h2 + 8192 >> 14)
        v = v - (((v >> 15) * (v >> 15) >> 7) * h1 >> 4)
        return min(max(v, 0), 419430400) >> 12
    def read(self):
        t, p, h = self.raw()
        t = self.celsius(t)
        return t, self.pascal(p), self.percent(h)
    def force(self, t=1, p=1, h=1):
        self.put(0xf2, h)
        self.put(0xf4, t << 5 | p << 2 | 1)
        for i in range(200):
            time.sleep(0.002)
            if not self.busy():
                return True
        return False
)py", nullptr},

    // ---- MPU-6050: acceleration and turning
    {"_mpu6050", kAll, R"py(
import struct, time
from _bus import Device
class Chip(Device):
    def id(self):
        return self.byte(0x75)
    def reset(self):
        self.put(0x6b, 0x80)
        time.sleep(0.1)
    def field(self, register, shift, mask, x=None):
        b = self.byte(register)
        if x is None:
            return b >> shift & mask
        self.put(register, b & ~(mask << shift) & 255 | (x & mask) << shift)
    def all(self):
        return struct.unpack(">hhhhhhh", self.ask(0x3b, 14))
    def three(self, register):
        return struct.unpack(">hhh", self.ask(register, 6))
    def degrees(self):
        return self.short(0x41) / 340 + 36.53
)py", nullptr},

    // ---- DS3231: a clock
    {"_ds3231", kAll, R"py(
from _bus import Device, signed
def out(b):
    return (b >> 4) * 10 + (b & 15)
def bcd(n):
    return n // 10 << 4 | n % 10
class Chip(Device):
    def now(self):
        b = self.ask(0, 7)
        h = out(b[2] & 0x3f)
        if b[2] & 0x40:
            h = out(b[2] & 0x1f) % 12 + (12 if b[2] & 0x20 else 0)
        return 2000 + out(b[6]) + (100 if b[5] & 0x80 else 0), out(b[5] & 0x1f), out(b[4] & 0x3f), h, out(b[1] & 0x7f), out(b[0] & 0x7f), b[3] & 7
    def set(self, y, mo, d, h, mi, s, wd):
        self.put(0, bcd(s), bcd(mi), bcd(h), wd, bcd(d), bcd(mo) | (0x80 if y >= 2100 else 0), bcd(y % 100))
        self.put(0x0f, self.byte(0x0f) & 0x7f)
    def lost(self):
        return self.byte(0x0f) & 0x80 != 0
    def bit(self, register, mask, on=None):
        b = self.byte(register)
        if on is None:
            return b & mask != 0
        self.put(register, b | mask if on else b & ~mask & 255)
    def degrees(self):
        b = self.ask(0x11, 2)
        return signed(b[0], 8) + (b[1] >> 6) * 0.25
)py", nullptr},

    // ---- BH1750: brightness
    {"_bh1750", kAll, R"py(
import time
from _bus import Device
class Chip(Device):
    def raw(self):
        b = self.w._get(self.a, 2)
        return b[0] << 8 | b[1]
)py", nullptr},

    // ---- ADS1115: four voltages
    {"_ads1115", kAll, R"py(
import time
from _bus import Device
VOLTS = (6.144, 4.096, 2.048, 1.024, 0.512, 0.256)
RATES = (8, 16, 32, 64, 128, 250, 475, 860)
class Chip(Device):
    last = 0
    def start(self, mux, gain, rate, single=True, extra=3):
        self.last = 0x8000 | mux << 12 | gain << 9 | (0x100 if single else 0) | rate << 5 | extra
        self.put16(1, self.last)
    def ready(self):
        return self.word(1) & 0x8000 != 0
    def once(self, mux, gain, rate, extra=3):
        self.start(mux, gain, rate, True, extra)
        while not self.ready():
            time.sleep(0.0005)
        return self.short(0)
)py", nullptr},

    // ---- INA219: voltage and current
    {"_ina219", kAll, R"py(
from _bus import Device
class Chip(Device):
    def config(self, range=1, gain=3, bus=3, shunt=3, mode=7):
        self.put16(0, range << 13 | gain << 11 | bus << 7 | shunt << 3 | mode)
    def shunt(self):
        return self.short(1)
    def bus(self):
        return self.word(2)
)py", nullptr},

    // ---- PCA9685: sixteen pulses
    {"_pca9685", kAll, R"py(
import time
from _bus import Device
class Chip(Device):
    def scale(self, n):
        was = self.byte(0)
        self.put(0, was & 0x7f | 0x10)
        self.put(0xfe, n)
        self.put(0, was & 0x6f)
        time.sleep(0.005)
        self.put(0, was & 0x6f | 0xa0)
    def set(self, k, on, off):
        return self.put(6 + 4 * k & 255, on & 255, on >> 8 & 255, off & 255, off >> 8 & 255)
    def get(self, k):
        b = self.ask(6 + 4 * k & 255, 4)
        return b[0] | b[1] << 8, b[2] | b[3] << 8
)py", nullptr},

    // ---- A text display (HD44780) behind a PCF8574: P0 RS, P1 RW, P2 E, P3 light, P4 to P7 data
    {"_lcd", kAll, R"py(
import time
from _bus import wires
class Chip:
    light = 8
    def __init__(self, bus, address, cols, rows, slow=0.00005):
        self.w = wires(bus)
        self.a = address
        self.cols = cols
        self.rows = rows
        self.slow = slow
        self.shown = 4
        self.way = 2
    def begin(self):
        time.sleep(0.05)
        self.w._put(self.a, bytes((self.light,)))
        for pause in (0.0045, 0.0045, 0.00015):
            self.nibbles((0x30,))
            time.sleep(pause)
        self.nibbles((0x20,))
        self.command(0x28 if self.rows > 1 else 0x20)
        self.command(8 | self.shown)
        self.clear()
        self.command(4 | self.way)
    def nibbles(self, all):
        row = []
        for n in all:
            n |= self.light
            row.append(bytes((n,)))
            row.append(bytes((n | 4,)))
            row.append(bytes((n,)))
        return self.w._many(self.a, row, self.slow)
    def command(self, x):
        return self.nibbles((x & 0xf0, x << 4 & 0xf0))
    def write(self, x):
        return self.nibbles((x & 0xf0 | 1, x << 4 & 0xf0 | 1))
    def clear(self):
        self.command(1)
        time.sleep(0.002)
    def home(self):
        self.command(2)
        time.sleep(0.002)
    def move(self, col, row):
        self.command(0x80 | (row & 1) * 0x40 + (row >> 1) * self.cols + col)
    def show(self, bit, on):
        self.shown = self.shown | bit if on else self.shown & ~bit
        self.command(8 | self.shown)
    def enter(self, bit, on):
        self.way = self.way | bit if on else self.way & ~bit
        self.command(4 | self.way)
    def lamp(self, on):
        self.light = 8 if on else 0
        self.w._put(self.a, bytes((self.light,)))
    def letter(self, n, rows):
        self.command(0x40 | (n & 7) << 3)
        for r in rows:
            self.write(r)
# What the display has instead of these letters
CODES = {"°": 0xdf, "µ": 0xe4, "Ω": 0xf4, "→": 0x7e, "←": 0x7f, "α": 0xe0, "ä": 0xe1, "β": 0xe2, "ε": 0xe3, "σ": 0xe5, "ρ": 0xe6, "√": 0xe8, "¢": 0xec, "ñ": 0xee, "ö": 0xef, "θ": 0xf2, "∞": 0xf3, "ü": 0xf5, "Σ": 0xf6, "π": 0xf7, "÷": 0xfd, "█": 0xff, "¥": 0x5c}
def code(c):
    n = ord(c)
    return n if n < 128 or n > 255 and c not in CODES else CODES.get(c, 0x20 if n > 255 else n)
)py", nullptr},

    // ---- SSD1306: a picture of 128 x 64 dots
    {"_ssd1306", kAll, R"py(
from _bus import wires
def start(width, height, outside=False):
    return (0xae, 0x20, 0, 0x40, 0xa1, 0xa8, height - 1, 0xc8, 0xd3, 0, 0xda, 2 if width > 2 * height else 0x12,
            0xd5, 0x80, 0xd9, 0x22 if outside else 0xf1, 0xdb, 0x30, 0x81, 0xff, 0xa4, 0xa6, 0x8d, 0x10 if outside else 0x14, 0xaf)
class Chip:
    def __init__(self, bus, address, width, height):
        self.w = wires(bus)
        self.a = address
        self.width = width
        self.height = height
    def commands(self, *all):
        r = 0
        for c in all:
            r = self.w._put(self.a, bytes((0x80, c)))
        return r
    def begin(self, outside=False):
        return self.commands(*start(self.width, self.height, outside))
    def show(self, buffer):
        a = (128 - self.width) // 2
        self.commands(0x21, a, a + self.width - 1, 0x22, 0, self.height // 8 - 1)
        self.w._put(self.a, b"@" + buffer)
)py", nullptr},
};

}  // namespace

const std::vector<Book>& chipBooks() { return kBooks; }

}  // namespace ckt
