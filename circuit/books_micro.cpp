// =============================================================================
//  circuit/books_micro.cpp  -  libraries for MicroPython
// =============================================================================
//  Modules that people copy onto their Pico or ESP32 next to main.py. Here they are
//  there already, with the names and parameters of the ones that are used most, but
//  written anew (see books_pi.cpp).
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int kMicro = Book::Micro, kBoth = Book::Micro | Book::Pi;

const std::vector<Book> kBooks = {
    // Python's own, which is no library: numbers of one kind, close together.
    {"array", kBoth, R"py(
import struct
_SIZE = {"b": 1, "B": 1, "h": 2, "H": 2, "i": 4, "I": 4, "l": 4, "L": 4, "q": 8, "Q": 8, "f": 4, "d": 8}
class array:
    def __init__(self, typecode, initializer=()):
        if typecode not in _SIZE:
            raise ValueError("bad typecode (must be b, B, u, h, H, i, I, l, L, q, Q, f or d)")
        self.typecode, self.itemsize = typecode, _SIZE[typecode]
        n = 8 * self.itemsize
        self._low, self._high = (1, 0) if typecode in "fd" else (-(1 << n - 1), (1 << n - 1) - 1) if typecode in "bhilq" else (0, (1 << min(n, 63)) - 1)
        self._v = []
        if isinstance(initializer, (bytes, bytearray)):
            self.frombytes(initializer)
        else:
            self.extend(initializer)
    def _fit(self, x):
        if isinstance(x, int) and self._low <= x <= self._high:
            return x
        if self._low == 1:
            return struct.unpack("<f", struct.pack("<f", x))[0] if self.typecode == "f" else float(x)
        if not isinstance(x, int):
            raise TypeError("'" + type(x).__name__ + "' object cannot be interpreted as an integer")
        raise OverflowError("this number is too " + ("small" if x < self._low else "large") + " for an array of type '" + self.typecode + "'")
    def __len__(self): return len(self._v)
    def __iter__(self): return iter(self._v)
    def __contains__(self, x): return x in self._v
    def __getitem__(self, k):
        return array(self.typecode, self._v[k]) if isinstance(k, slice) else self._v[k]
    def __setitem__(self, k, x):
        if isinstance(k, slice):
            if not isinstance(x, array):
                raise TypeError("can only assign array (not '" + type(x).__name__ + "') to array slice")
            self._v[k] = x._v
        else:
            self._v[k] = self._fit(x)
    def __eq__(self, other): return isinstance(other, array) and self._v == other._v
    def __add__(self, other): return array(self.typecode, self._v + other._v)
    def __iadd__(self, other):
        self.extend(other)
        return self
    def __mul__(self, n): return array(self.typecode, self._v * n)
    def __bytes__(self): return self.tobytes()
    def __repr__(self): return "array('" + self.typecode + "'" + (", " + repr(self._v) if self._v else "") + ")"
    def append(self, x): self._v.append(self._fit(x))
    def extend(self, more):
        for x in more:
            self._v.append(self._fit(x))
    def insert(self, k, x): self._v.insert(k, self._fit(x))
    def pop(self, k=-1): return self._v.pop(k)
    def remove(self, x): self._v.remove(x)
    def index(self, x): return self._v.index(x)
    def count(self, x): return self._v.count(x)
    def reverse(self): self._v.reverse()
    def tolist(self): return list(self._v)
    def fromlist(self, v): self.extend(v)
    def tobytes(self): return struct.pack("<" + str(len(self._v)) + self.typecode, *self._v)
    def frombytes(self, b):
        if len(b) % self.itemsize:
            raise ValueError("bytes length not a multiple of item size")
        self._v.extend(struct.unpack("<" + str(len(b) // self.itemsize) + self.typecode, b))
)py", nullptr},
    {"uarray", kMicro, R"py(
from array import array
)py", nullptr},
    {"ssd1306", kMicro, R"py(
import framebuf, time
from _ssd1306 import start
class SSD1306(framebuf.FrameBuffer):
    def __init__(self, width, height, external_vcc):
        self.width = width
        self.height = height
        self.external_vcc = external_vcc
        self.pages = height // 8
        self.buffer = bytearray(self.pages * width)
        super().__init__(self.buffer, width, height, framebuf.MONO_VLSB)
        self.init_display()
    def init_display(self):
        for c in start(self.width, self.height, self.external_vcc):
            self.write_cmd(c)
        self.fill(0)
        self.show()
    def poweroff(self): self.write_cmd(0xae)
    def poweron(self): self.write_cmd(0xaf)
    def contrast(self, contrast):
        self.write_cmd(0x81)
        self.write_cmd(contrast)
    def invert(self, invert): self.write_cmd(0xa6 | invert & 1)
    def rotate(self, rotate):
        self.write_cmd(0xc0 | (rotate & 1) << 3)
        self.write_cmd(0xa0 | rotate & 1)
    def show(self):
        a = (128 - self.width) // 2
        for c in (0x21, a, a + self.width - 1, 0x22, 0, self.pages - 1):
            self.write_cmd(c)
        self.write_data(self.buffer)
class SSD1306_I2C(SSD1306):
    def __init__(self, width, height, i2c, addr=0x3c, external_vcc=False):
        self.i2c = i2c
        self.addr = addr
        super().__init__(width, height, external_vcc)
    def write_cmd(self, cmd): self.i2c.writeto(self.addr, bytes((0x80, cmd & 255)))
    def write_data(self, buf): self.i2c.writeto(self.addr, b"@" + buf)
)py", nullptr},

    // ---- BME280: with whole numbers, and with decimals
    {"bme280", kMicro, R"py(
import time
from _bme280 import Chip
BME280_I2CADDR = 0x76
BME280_OSAMPLE_1, BME280_OSAMPLE_2, BME280_OSAMPLE_4, BME280_OSAMPLE_8, BME280_OSAMPLE_16 = 1, 2, 3, 4, 5
MODE_SLEEP, MODE_FORCED, MODE_NORMAL = 0, 1, 3
class BME280:
    _whole = True
    def __init__(self, mode=4, address=0x76, i2c=None, **kwargs):
        if i2c is None:
            raise ValueError("An I2C object is required.")
        if type(mode) is tuple and len(mode) == 3:
            self._over = mode
        elif type(mode) is int:
            self._over = (mode, mode, mode)
        else:
            raise ValueError("Wrong type for the mode parameter, must be int or a 3 element tuple")
        for m in self._over:
            if m not in (1, 2, 3, 4, 5):
                raise ValueError("Unexpected mode value {0}. Set mode to one of BME280_OSAMPLE_1, BME280_OSAMPLE_2, BME280_OSAMPLE_4, BME280_OSAMPLE_8 or BME280_OSAMPLE_16".format(mode))
        self.address = address
        self.i2c = i2c
        self._c = Chip(i2c, address)
        self._c.load()
        self._sea = 101325
    def read_raw_data(self, result):
        h, t, p = self._over
        if not self._c.force(t, p, h):
            raise RuntimeError("Sensor BME280 not ready")
        result[0], result[1], result[2] = self._c.raw()
    def read_compensated_data(self, result=None):
        h, t, p = self._over
        if not self._c.force(t, p, h):
            raise RuntimeError("Sensor BME280 not ready")
        t, p, h = self._c.read()
        self.t_fine = self._c.t_fine
        r = [t, p, h] if self._whole else [self.t_fine / 5120, p / 256, h / 1024]
        if result:
            for k in range(3):
                result[k] = r[k]
            return result
        return r
    @property
    def sealevel(self): return self._sea
    @sealevel.setter
    def sealevel(self, value):
        if 30000 < value < 120000:
            self._sea = value
    @property
    def altitude(self):
        p = self.read_compensated_data()[1] / (256 if self._whole else 1)
        return 44330 * (1 - (p / self._sea) ** 0.1903)
    @property
    def dew_point(self):
        from math import log
        t, p, h = self.read_compensated_data()
        if self._whole:
            t, h = t / 100, h / 1024
        a = log(h / 100) + 17.62 * t / (243.12 + t)
        d = 243.12 * a / (17.62 - a)
        return int(d * 100) if self._whole else d
    @property
    def values(self):
        t, p, h = self.read_compensated_data()
        if self._whole:
            return "{}C".format(t / 100), "{:.02f}hPa".format(p / 25600), "{:.02f}%".format(h / 1024)
        return "{:.2f}C".format(t), "{:.2f}hPa".format(p / 100), "{:.2f}%".format(h)
)py", nullptr},
    {"bme280_int", kMicro, "from bme280 import *\n", nullptr},
    {"bme280_float", kMicro, R"py(
import bme280
from bme280 import *
class BME280(bme280.BME280):
    _whole = False
)py", nullptr},

    // ---- MPU-6050
    {"imu", kMicro, R"py(
from _mpu6050 import Chip
from math import sqrt, degrees, acos, atan2
class MPUException(OSError):
    pass
class Vector3d:
    def __init__(self, take): self._take = take
    @property
    def xyz(self): return self._take()
    @property
    def x(self): return self._take()[0]
    @property
    def y(self): return self._take()[1]
    @property
    def z(self): return self._take()[2]
    @property
    def magnitude(self):
        x, y, z = self._take()
        return sqrt(x * x + y * y + z * z)
    @property
    def inclination(self):
        x, y, z = self._take()
        return degrees(acos(z / sqrt(x * x + y * y + z * z)))
    @property
    def elevation(self): return 90 - self.inclination
    @property
    def azimuth(self):
        x, y, z = self._take()
        return degrees(atan2(y, x))
class MPU6050:
    def __init__(self, side_str, device_addr=None, transposition=(0, 1, 2), scaling=(1, 1, 1)):
        there = [a for a in side_str.scan() if a in (104, 105)]
        if not there:
            raise MPUException("No MPU's detected")
        if device_addr is None:
            if len(there) > 1:
                raise ValueError("Two MPU's detected: must specify a device address")
            address = there[0]
        elif device_addr in (0, 1):
            address = 104 + device_addr
        else:
            raise ValueError("Device address must be 0 or 1")
        self._c = Chip(side_str, address)
        self._map, self._scale = transposition, scaling
        self.wake()
        self.accel_range = 0
        self.gyro_range = 0
        self.accel = Vector3d(lambda: self._three(0x3b, 16384 >> self._ar))
        self.gyro = Vector3d(lambda: self._three(0x43, (131, 65.5, 32.8, 16.4)[self._gr]))
    def _three(self, register, k):
        v = self._c.three(register)
        return tuple([v[self._map[i]] / k * self._scale[i] for i in range(3)])
    def wake(self):
        self._c.put(0x6b, 1)
        return "awake"
    def sleep(self):
        self._c.put(0x6b, 0x40)
        return "asleep"
    @property
    def sensors(self): return self.accel, self.gyro
    @property
    def chip_id(self): return self._c.id()
    @property
    def temperature(self): return self._c.degrees()
    @property
    def sample_rate(self): return self._c.byte(0x19)
    @sample_rate.setter
    def sample_rate(self, rate):
        if not 0 <= rate <= 255:
            raise ValueError("Rate must be in range 0-255")
        self._c.put(0x19, rate)
    @property
    def filter_range(self): return self._c.byte(0x1a) & 7
    @filter_range.setter
    def filter_range(self, filt):
        if filt not in range(7):
            raise ValueError("Filter coefficient must be between 0 and 6")
        self._c.put(0x1a, filt)
    @property
    def accel_range(self): return self._ar
    @accel_range.setter
    def accel_range(self, r):
        if r not in range(4):
            raise ValueError("accel_range can only be 0, 1, 2 or 3")
        self._ar = r
        self._c.put(0x1c, r << 3)
    @property
    def gyro_range(self): return self._gr
    @gyro_range.setter
    def gyro_range(self, r):
        if r not in range(4):
            raise ValueError("gyro_range can only be 0, 1, 2 or 3")
        self._gr = r
        self._c.put(0x1b, r << 3)
)py", nullptr},
    {"mpu6050", kMicro, R"py(
from _mpu6050 import Chip
class MPU6050:
    def __init__(self, i2c, address=0x68):
        self._c = Chip(i2c, address)
        self.wake()
    def wake(self): self._c.put(0x6b, 1)
    def sleep(self): self._c.put(0x6b, 0x40)
    def who_am_i(self): return self._c.id()
    def read_temperature(self): return self._c.degrees()
    def read_gyro_range(self): return self._c.field(0x1b, 3, 3)
    def write_gyro_range(self, range): self._c.field(0x1b, 3, 3, range)
    def read_accel_range(self): return self._c.field(0x1c, 3, 3)
    def write_accel_range(self, range): self._c.field(0x1c, 3, 3, range)
    def read_lpf_range(self): return self._c.field(0x1a, 0, 7)
    def write_lpf_range(self, range): self._c.field(0x1a, 0, 7, range)
    def read_accel_data(self):
        k = 16384 >> self.read_accel_range()
        x, y, z = self._c.three(0x3b)
        return x / k, y / k, z / k
    def read_gyro_data(self):
        k = (131, 65.5, 32.8, 16.4)[self.read_gyro_range()]
        x, y, z = self._c.three(0x43)
        return x / k, y / k, z / k
class accel:
    def __init__(self, i2c, addr=0x68):
        self._c = Chip(i2c, addr)
        self._c.put(0x6b, 0)
    def get_raw_values(self): return self._c.ask(0x3b, 14)
    def get_ints(self): return list(self.get_raw_values())
    def get_values(self):
        v = self._c.all()
        return {"AcX": v[0], "AcY": v[1], "AcZ": v[2], "Tmp": v[3] / 340 + 36.53, "GyX": v[4], "GyY": v[5], "GyZ": v[6]}
)py", nullptr},

    // ---- DS3231
    {"ds3231", kMicro, R"py(
import time
from _ds3231 import Chip
class DS3231:
    def __init__(self, i2c, addr=0x68):
        self._c = Chip(i2c, addr)
        if not self._c.here():
            raise RuntimeError("DS3231 not found on I2C bus at %d" % addr)
    def get_time(self, set_rtc=False):
        y, mo, d, h, mi, s, wd = self._c.now()
        return y, mo, d, h, mi, s, (wd - 1) % 7, 0
    def set_time(self, tt=None):
        t = time.localtime() if tt is None else tt
        self._c.set(t[0], t[1], t[2], t[3], t[4], t[5], t[6] + 1)
    save_time = set_time
    def datetime(self, datetime=None):
        if datetime is None:
            y, mo, d, h, mi, s, wd = self._c.now()
            return y, mo, d, wd, h, mi, s, 0
        y, mo, d, wd, h, mi, s = datetime[0:7]
        self._c.set(y, mo, d, h, mi, s, wd)
    def lost_power(self): return self._c.lost()
    def temperature(self): return self._c.degrees()
    get_temperature = temperature
)py", nullptr},
    {"ds3231_port", kMicro, "from ds3231 import DS3231\n", nullptr},
    {"ds3231_gen", kMicro, "from ds3231 import DS3231\n", nullptr},

    // ---- BH1750
    {"bh1750", kMicro, R"py(
import time
from _bh1750 import Chip
class BH1750:
    PWR_OFF, PWR_ON, RESET = 0, 1, 7
    CONT_LOWRES, CONT_HIRES_1, CONT_HIRES_2 = 0x13, 0x10, 0x11
    ONCE_HIRES_1, ONCE_HIRES_2, ONCE_LOWRES = 0x20, 0x21, 0x23
    RESOLUTION_LOW, RESOLUTION_HIGH, RESOLUTION_HIGH_2 = 0x13, 0x10, 0x11
    def __init__(self, bus, addr=0x23):
        if isinstance(bus, int):
            bus, addr = addr, bus
        self.bus, self.addr, self.mode = bus, addr, 0
        self._c = Chip(bus, addr)
        self.off()
        self.reset()
    def off(self): self.set_mode(0)
    def on(self): self.set_mode(1)
    def reset(self):
        self.on()
        self.set_mode(7)
    def set_mode(self, mode):
        self.mode = mode
        self._c.put(mode)
    def luminance(self, mode):
        if mode & 0x10 and mode != self.mode or mode & 0x20:
            self.set_mode(mode)
        time.sleep_ms(24 if mode in (0x13, 0x23) else 180)
        return self._c.raw() / (2.4 if mode in (0x11, 0x21) else 1.2)
    @property
    def measurement(self): return self.luminance(0x20)
)py", nullptr},

    // ---- ADS1115
    {"ads1x15", kMicro, R"py(
from _ads1115 import Chip, VOLTS
_MUX = {(0, None): 4, (1, None): 5, (2, None): 6, (3, None): 7, (0, 1): 0, (0, 3): 1, (1, 3): 2, (2, 3): 3}
class ADS1115:
    def __init__(self, i2c, address=0x48, gain=1):
        self.i2c, self.address, self.gain = i2c, address, gain
        self._c = Chip(i2c, address)
    def raw_to_v(self, raw): return raw * VOLTS[self.gain] / 32768
    def set_conv(self, rate=4, channel1=0, channel2=None): self._how = (_MUX[(channel1, channel2)], self.gain, rate)
    def read(self, rate=4, channel1=0, channel2=None): return self._c.once(_MUX[(channel1, channel2)], self.gain, rate)
    def read_rev(self):
        r = self._c.short(0)
        self._c.start(*self._how)
        return r
    def conversion_start(self, rate=4, channel1=0, channel2=None): self._c.start(_MUX[(channel1, channel2)], self.gain, rate, False, 0)
    def alert_start(self, rate=4, channel1=0, channel2=None, threshold_high=0x4000, threshold_low=0, latched=False):
        self._c.put16(2, threshold_low)
        self._c.put16(3, threshold_high)
        self._c.start(_MUX[(channel1, channel2)], self.gain, rate, False, 4 if latched else 0)
    def alert_read(self): return self._c.short(0)
)py", nullptr},

    // ---- INA219
    {"ina219", kMicro, R"py(
from _ina219b import INA, DeviceRangeError
class INA219(INA):
    def __init__(self, shunt_ohms, i2c, max_expected_amps=None, address=0x40, log_level=40):
        self.begin(shunt_ohms, i2c, max_expected_amps, address)
)py", nullptr},

    // ---- MCP4725
    {"mcp4725", kMicro, R"py(
from _bus import Device
class MCP4725:
    def __init__(self, i2c, address=0x62):
        self.i2c, self.address = i2c, address
        self._d = Device(i2c, address)
    def write(self, value):
        value = min(max(int(value), 0), 4095)
        return self._d.put(value >> 8, value & 255) == 2
    def read(self):
        b = self._d.w._get(self.address, 5)
        return b[0] & 0x80 == 0, ("Off", "1k", "100k", "500k")[b[0] >> 1 & 3], b[1] << 4 | b[2] >> 4, ("Off", "1k", "100k", "500k")[b[3] >> 5 & 3], (b[3] & 15) << 8 | b[4]
    def config(self, power_down="Off", value=0, eeprom=False):
        k = ("Off", "1k", "100k", "500k").index(power_down)
        self._d.put((0x60 if eeprom else 0x40) | k << 1, value >> 4, value << 4 & 255)
)py", nullptr},

    // ---- PCA9685
    {"pca9685", kMicro, R"py(
import time
from _pca9685 import Chip
class PCA9685:
    def __init__(self, i2c, address=0x40):
        self.i2c, self.address = i2c, address
        self._c = Chip(i2c, address)
        self.reset()
    def reset(self): self._c.put(0, 0)
    def freq(self, freq=None):
        if freq is None:
            return int(25000000.0 / 4096 / (self._c.byte(0xfe) - 0.5))
        self._c.scale(int(25000000.0 / 4096.0 / freq + 0.5))
    def pwm(self, index, on=None, off=None):
        if on is None or off is None:
            return self._c.get(index)
        self._c.set(index, on, off)
    def duty(self, index, value=None, invert=False):
        if value is None:
            on, off = self.pwm(index)
            value = 0 if (on, off) == (0, 4096) else 4095 if (on, off) == (4096, 0) else off
            return 4095 - value if invert else value
        if not 0 <= value <= 4095:
            raise ValueError("Out of range")
        if invert:
            value = 4095 - value
        if value == 0:
            self.pwm(index, 0, 4096)
        elif value == 4095:
            self.pwm(index, 4096, 0)
        else:
            self.pwm(index, 0, value)
)py", nullptr},
    {"servo", kMicro, R"py(
import math
import pca9685
class Servos:
    def __init__(self, i2c, address=0x40, freq=50, min_us=600, max_us=2400, degrees=180):
        self.period = 1000000 / freq
        self.min_duty = self._duty(min_us)
        self.max_duty = self._duty(max_us)
        self.degrees = degrees
        self.freq = freq
        self.pca9685 = pca9685.PCA9685(i2c, address)
        self.pca9685.freq(freq)
    def _duty(self, us): return int(4095 * us / self.period)
    def position(self, index, degrees=None, radians=None, us=None, duty=None):
        span = self.max_duty - self.min_duty
        if degrees is not None:
            duty = self.min_duty + span * degrees / self.degrees
        elif radians is not None:
            duty = self.min_duty + span * radians / math.radians(self.degrees)
        elif us is not None:
            duty = self._duty(us)
        elif duty is None:
            return self.pca9685.duty(index)
        self.pca9685.duty(index, min(self.max_duty, max(self.min_duty, int(duty))))
    def release(self, index): self.pca9685.duty(index, 0)
)py", nullptr},

    // ---- PCF8574
    {"pcf8574", kMicro, R"py(
from _bus import Device
class PCF8574:
    def __init__(self, i2c, address=0x20):
        self._d = Device(i2c, address)
        self._out = 0
    def check(self):
        if not self._d.here():
            raise OSError(f"PCF8574 not found at I2C address {self._d.a:#x}")
        return True
    @property
    def port(self):
        self._out = self._d.w._get(self._d.a, 1)[0]
        return self._out
    @port.setter
    def port(self, value):
        self._out = value & 255
        self._d.put(self._out)
    def _bit(self, pin):
        if not 0 <= pin <= 7:
            raise ValueError(f"Invalid pin {pin}. Use 0-7.")
        return 1 << pin
    def pin(self, pin, value=None):
        b = self._bit(pin)
        if value is None:
            return 1 if self.port & b else 0
        self.port = self._out | b if value else self._out & ~b
    def toggle(self, pin): self.port = self._out ^ self._bit(pin)
)py", nullptr},

    // ---- Text displays
    {"lcd_api", kMicro, R"py(
class LcdApi:
    def __init__(self, num_lines, num_columns):
        self.num_lines = min(num_lines, 4)
        self.num_columns = min(num_columns, 40)
        self.cursor_x = self.cursor_y = 0
        self.implied_newline = False
        self.backlight = True
        self.display_off()
        self.backlight_on()
        self.clear()
        self.hal_write_command(6)
        self.hide_cursor()
        self.display_on()
    def clear(self):
        self.hal_write_command(1)
        self.hal_write_command(2)
        self.cursor_x = self.cursor_y = 0
    def show_cursor(self): self.hal_write_command(0x0e)
    def hide_cursor(self): self.hal_write_command(0x0c)
    def blink_cursor_on(self): self.hal_write_command(0x0f)
    def blink_cursor_off(self): self.hal_write_command(0x0e)
    def display_on(self): self.hal_write_command(0x0c)
    def display_off(self): self.hal_write_command(8)
    def backlight_on(self):
        self.backlight = True
        self.hal_backlight_on()
    def backlight_off(self):
        self.backlight = False
        self.hal_backlight_off()
    def move_to(self, cursor_x, cursor_y):
        self.cursor_x, self.cursor_y = cursor_x, cursor_y
        a = (cursor_x & 0x3f) + (0x40 if cursor_y & 1 else 0) + (self.num_columns if cursor_y & 2 else 0)
        self.hal_write_command(0x80 | a)
    def putchar(self, char):
        if char == "\n":
            if self.implied_newline:
                self.implied_newline = False
            else:
                self.cursor_x = self.num_columns
        else:
            self.hal_write_data(ord(char))
            self.cursor_x += 1
        if self.cursor_x >= self.num_columns:
            self.cursor_x = 0
            self.cursor_y += 1
            self.implied_newline = char != "\n"
        if self.cursor_y >= self.num_lines:
            self.cursor_y = 0
        self.move_to(self.cursor_x, self.cursor_y)
    def putstr(self, string):
        for c in string:
            self.putchar(c)
    def custom_char(self, location, charmap):
        self.hal_write_command(0x40 | (location & 7) << 3)
        self.hal_sleep_us(40)
        for k in range(8):
            self.hal_write_data(charmap[k])
            self.hal_sleep_us(40)
        self.move_to(self.cursor_x, self.cursor_y)
    def hal_backlight_on(self): pass
    def hal_backlight_off(self): pass
    def hal_write_command(self, cmd): raise NotImplementedError
    def hal_write_data(self, data): raise NotImplementedError
    def hal_sleep_us(self, usecs):
        import time
        time.sleep_us(usecs)
)py", nullptr},
    {"pico_i2c_lcd", kMicro, R"py(
from lcd_api import LcdApi
from _lcd import Chip
import time
class I2cLcd(LcdApi):
    def __init__(self, i2c, i2c_addr, num_lines, num_columns):
        self.i2c, self.i2c_addr = i2c, i2c_addr
        self._c = Chip(i2c, i2c_addr, num_columns, num_lines)
        self._c.begin()
        super().__init__(num_lines, num_columns)
    def hal_backlight_on(self): self._c.lamp(True)
    def hal_backlight_off(self): self._c.lamp(False)
    def hal_write_command(self, cmd):
        self._c.command(cmd)
        if cmd <= 3:
            time.sleep_ms(5)
    def hal_write_data(self, data): self._c.write(data & 255)
)py", nullptr},
    {"i2c_lcd", kMicro, "from pico_i2c_lcd import I2cLcd\n", nullptr},
    {"esp8266_i2c_lcd", kMicro, "from pico_i2c_lcd import I2cLcd\n", nullptr},
};

}  // namespace

const std::vector<Book>& microBooks() { return kBooks; }

}  // namespace ckt
