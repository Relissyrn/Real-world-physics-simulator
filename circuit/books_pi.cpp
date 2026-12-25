// =============================================================================
//  circuit/books_pi.cpp  -  libraries for the Raspberry Pi's Python
// =============================================================================
//  The names, parameters, units and errors are those of the packages that people
//  install with pip; what is behind them is written anew for this lab, and short.
//  Below them are the chips of books_chips.cpp and the module _wires.
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int kPi = Book::Pi;

const std::vector<Book> kBooks = {
    // ---- The buses of Linux
    {"smbus2", kPi, R"py(
import _wires
class i2c_msg:
    def __init__(self, addr, buf, n):
        self.addr = addr
        self.flags = n >= 0
        self.buf = buf
        self.len = n if n >= 0 else len(buf)
    @staticmethod
    def read(address, length):
        return i2c_msg(address, b"\x00" * length, length)
    @staticmethod
    def write(address, buf):
        if isinstance(buf, str):
            buf = [ord(c) for c in buf]
        return i2c_msg(address, bytes(buf), -1)
    def __iter__(self): return iter(self.buf)
    def __len__(self): return self.len
    def __getitem__(self, k): return self.buf[k]
    def __bytes__(self): return bytes(self.buf)
    def __repr__(self): return "i2c_msg(%d,%d,%s)" % (self.addr, 1 if self.flags else 0, bytes(self.buf))
class SMBus:
    def __init__(self, bus=None, force=False):
        self.fd = None
        self.pec = 0
        self.force = force
        if bus is not None:
            self.open(bus)
    def open(self, bus):
        if isinstance(bus, int):
            path = "/dev/i2c-%d" % bus
        elif isinstance(bus, str):
            path = bus
        else:
            raise TypeError("Unexpected type(bus)={}".format(type(bus)))
        pins = {"/dev/i2c-1": (2, 3), "/dev/i2c-0": (0, 1)}
        if path not in pins:
            raise FileNotFoundError(2, "No such file or directory: '%s'" % path)
        self._w = _wires.i2c(_wires.PI, pins[path][0], pins[path][1], 100000, 0.05, False)
        self.fd = 3
    def close(self):
        self.fd = None
    def __enter__(self): return self
    def __exit__(self, *e): self.close()
    def _on(self):
        if self.fd is None:
            raise OSError(9, "Bad file descriptor")
        return self._w
    def enable_pec(self, enable=True): self.pec = int(enable)
    def write_quick(self, i2c_addr, force=None): self._on()._put(i2c_addr, b"")
    def read_byte(self, i2c_addr, force=None): return self._on()._get(i2c_addr, 1)[0]
    def write_byte(self, i2c_addr, value, force=None): self._on()._put(i2c_addr, bytes((value & 255,)))
    def read_byte_data(self, i2c_addr, register, force=None): return self._on()._ask(i2c_addr, bytes((register & 255,)), 1)[0]
    def write_byte_data(self, i2c_addr, register, value, force=None): self._on()._put(i2c_addr, bytes((register & 255, value & 255)))
    def read_word_data(self, i2c_addr, register, force=None):
        b = self._on()._ask(i2c_addr, bytes((register & 255,)), 2)
        return b[0] | b[1] << 8
    def write_word_data(self, i2c_addr, register, value, force=None): self._on()._put(i2c_addr, bytes((register & 255, value & 255, value >> 8 & 255)))
    def process_call(self, i2c_addr, register, value, force=None):
        b = self._on()._ask(i2c_addr, bytes((register & 255, value & 255, value >> 8 & 255)), 2)
        return b[0] | b[1] << 8
    def read_block_data(self, i2c_addr, register, force=None):
        b = self._on()._ask(i2c_addr, bytes((register & 255,)), 33)
        return list(b[1:1 + min(b[0], 32)])
    def write_block_data(self, i2c_addr, register, data, force=None):
        if len(data) > 32:
            raise ValueError("Data length cannot exceed 32 bytes")
        self._on()._put(i2c_addr, bytes([register & 255, len(data)] + list(data)))
    def block_process_call(self, i2c_addr, register, data, force=None):
        if len(data) > 32:
            raise ValueError("Data length cannot exceed 32 bytes")
        b = self._on()._ask(i2c_addr, bytes([register & 255, len(data)] + list(data)), 33)
        return list(b[1:1 + min(b[0], 32)])
    def read_i2c_block_data(self, i2c_addr, register, length, force=None):
        if length > 32:
            raise ValueError("Desired block length over 32 bytes")
        return list(self._on()._ask(i2c_addr, bytes((register & 255,)), length))
    def write_i2c_block_data(self, i2c_addr, register, data, force=None):
        if len(data) > 32:
            raise ValueError("Data length cannot exceed 32 bytes")
        self._on()._put(i2c_addr, bytes([register & 255] + list(data)))
    def i2c_rdwr(self, *i2c_msgs):
        w = self._on()
        for k, m in enumerate(i2c_msgs):
            stop = k == len(i2c_msgs) - 1
            if m.flags:
                m.buf = w._get(m.addr, m.len, stop)
            else:
                w._put(m.addr, m.buf, stop)
)py", nullptr},
    {"smbus", kPi, R"py(
import smbus2
class SMBus(smbus2.SMBus):
    def read_i2c_block_data(self, addr, cmd, len=32):
        return list(self._on()._ask(addr, bytes((cmd & 255,)), min(len, 32)))
    def write_i2c_block_data(self, addr, cmd, vals):
        if not isinstance(vals, list) or not 0 < len(vals) <= 32:
            raise OverflowError("Third argument must be a list of at least one, but not more than 32 integers")
        self._on()._put(addr, bytes([cmd & 255] + vals))
)py", nullptr},

    // ---- Adafruit's Blinka: the same names as on CircuitPython boards
    {"microcontroller", kPi, R"py(
class Pin:
    def __init__(self, id):
        self.id = id
    def __repr__(self): return "board.D%d" % self.id
def delay_us(us):
    import time
    time.sleep(us / 1000000)
)py", nullptr},
    {"board", kPi, R"py(
from microcontroller import Pin
D0, D1, D2, D3, D4, D5, D6, D7, D8, D9, D10, D11, D12, D13, D14, D15, D16, D17, D18, D19, D20, D21, D22, D23, D24, D25, D26, D27 = [Pin(n) for n in range(28)]
SDA, SCL = D2, D3
CE1, CE0, MISO, MOSI, SCLK, SCK = D7, D8, D9, D10, D11, D11
TXD, RXD, TX, RX = D14, D15, D14, D15
board_id = "RASPBERRY_PI"
_made = {}
def I2C():
    import busio
    if "i2c" not in _made:
        _made["i2c"] = busio.I2C(SCL, SDA)
    return _made["i2c"]
STEMMA_I2C = I2C
def SPI():
    import busio
    if "spi" not in _made:
        _made["spi"] = busio.SPI(SCLK, MOSI, MISO)
    return _made["spi"]
)py", nullptr},
    {"busio", kPi, R"py(
import _wires
class _Port:
    def deinit(self): pass
    def try_lock(self): return True
    def unlock(self): pass
    def __enter__(self): return self
    def __exit__(self, *e): self.deinit()
class I2C(_Port):
    def __init__(self, scl, sda, frequency=100000, timeout=None):
        if (scl.id, sda.id) not in ((3, 2), (1, 0)):
            raise ValueError("No Hardware I2C on (scl,sda)={}\nValid I2C ports: ((1, 3, 2), (0, 1, 0))".format((scl.id, sda.id)))
        self._w = _wires.i2c(_wires.PI, sda.id, scl.id, 100000, 0.05, False)
    def scan(self): return self._w._scan()
    def readfrom_into(self, address, buffer, *, start=0, end=None, stop=True):
        end = len(buffer) if end is None else end
        buffer[start:end] = self._w._get(address, end - start, stop)
    def writeto(self, address, buffer, *, start=0, end=None, stop=True):
        if isinstance(buffer, str):
            buffer = bytes([ord(c) for c in buffer])
        self._w._put(address, bytes(buffer[start:end]), stop)
    def writeto_then_readfrom(self, address, buffer_out, buffer_in, *, out_start=0, out_end=None, in_start=0, in_end=None, stop=False):
        in_end = len(buffer_in) if in_end is None else in_end
        buffer_in[in_start:in_end] = self._w._ask(address, bytes(buffer_out[out_start:out_end]), in_end - in_start)
class SPI(_Port):
    def __init__(self, clock, MOSI=None, MISO=None):
        a, b, c = clock.id, MOSI.id if MOSI else None, MISO.id if MISO else None
        for p in ((11, 10, 9), (21, 20, 19)):
            if a == p[0] and b in (p[1], None) and c in (p[2], None):
                break
        else:
            raise ValueError("No Hardware SPI on (SCLK, MOSI, MISO)={}\nValid SPI ports:((0, 11, 10, 9), (1, 21, 20, 19))".format((a, b, c)))
        self._w = _wires.spi(p[0], p[1], p[2], -1, 100000, 0, 0.00002)
        self._mine = False
    def try_lock(self):
        if self._mine:
            return False
        self._mine = True
        return True
    def unlock(self): self._mine = False
    def configure(self, baudrate=100000, polarity=0, phase=0, bits=8):
        if not self._mine:
            raise RuntimeError("First call try_lock()")
        self._w._set(250000000 / max(1, -(-250000000 // max(1, int(baudrate)))), polarity * 2 + phase)
    def write(self, buf, start=0, end=None): self._w._send(bytes(buf[start:end]))
    def readinto(self, buf, start=0, end=None, write_value=0):
        end = len(buf) if end is None else end
        buf[start:end] = self._w._swap(bytes((write_value,)) * (end - start))
    def write_readinto(self, buffer_out, buffer_in, out_start=0, out_end=None, in_start=0, in_end=None):
        in_end = len(buffer_in) if in_end is None else in_end
        buffer_in[in_start:in_end] = self._w._swap(bytes(buffer_out[out_start:out_end]))
class UART:
    def __init__(self, *a, **k): raise NotImplementedError("busio.UART not supported on this platform. Please use pyserial instead.")
)py", nullptr},
    {"adafruit_bus_device.i2c_device", kPi, R"py(
class I2CDevice:
    def __init__(self, i2c, device_address, probe=True):
        self.i2c = i2c
        self.device_address = device_address
        if probe:
            found(i2c, device_address)
    def readinto(self, buf, *, start=0, end=None): self.i2c.readfrom_into(self.device_address, buf, start=start, end=end)
    def write(self, buf, *, start=0, end=None): self.i2c.writeto(self.device_address, buf, start=start, end=end)
    def write_then_readinto(self, out_buffer, in_buffer, *, out_start=0, out_end=None, in_start=0, in_end=None):
        self.i2c.writeto_then_readfrom(self.device_address, out_buffer, in_buffer, out_start=out_start, out_end=out_end, in_start=in_start, in_end=in_end)
    def __enter__(self): return self
    def __exit__(self, *e): return False
def found(i2c, address):
    try:
        i2c._w._put(address, b"")
    except OSError:
        raise ValueError("No I2C device at address: 0x%x" % address)
)py", nullptr},

    // ---- BME280
    {"bme280", kPi, R"py(
import time, datetime
from _bme280 import Chip
class const:
    x1, x2, x4, x8, x16 = 1, 2, 3, 4, 5
oversampling = const
DEFAULT_PORT = 0x76
class uncompensated_readings:
    def __init__(self, t, p, h):
        self.temperature = t
        self.pressure = p
        self.humidity = h
class compensated_readings:
    def __init__(self, raw, chip):
        self.uncompensated = raw
        self.timestamp = datetime.datetime.now()
        chip.celsius(raw.temperature)
        self.temperature = chip.t_fine / 5120
        self.pressure = chip.pascal(raw.pressure) / 25600
        self.humidity = chip.percent(raw.humidity) / 1024
    def __repr__(self):
        return "compensated_reading(id=None, timestamp={0}, temp={1:0.3f} °C, pressure={2:0.2f} hPa, humidity={3:0.2f} % rH)".format(self.timestamp, self.temperature, self.pressure, self.humidity)
def load_calibration_params(bus, address=DEFAULT_PORT):
    c = Chip(bus, address)
    c.load()
    return c
def sample(bus, address=DEFAULT_PORT, compensation_params=None, sampling=1):
    c = compensation_params
    if c is None:
        c = load_calibration_params(bus, address)
    c.put(0xf2, sampling)
    c.put(0xf4, sampling << 5 | sampling << 2 | 1)
    n = 1 << sampling - 1
    time.sleep((1.25 + 2.3 * n + 2.3 * n + 0.575 + 2.3 * n + 0.575) / 1000)
    return compensated_readings(uncompensated_readings(*c.raw()), c)
)py", nullptr},
    {"adafruit_bme280.basic", kPi, R"py(
import math, time
from _bme280 import Chip
from adafruit_bus_device.i2c_device import found
OVERSCAN_X1, OVERSCAN_X16 = 1, 5
IIR_FILTER_DISABLE = 0
STANDBY_TC_125 = 2
MODE_SLEEP, MODE_FORCE, MODE_NORMAL = 0, 1, 3
class Adafruit_BME280:
    def __init__(self, chip):
        self._c = chip
        n = chip.id()
        if n != 0x60:
            raise RuntimeError(f"Failed to find BME280! Chip ID {n:#x}")
        self._t, self._p, self._h, self._mode, self._filter, self._standby = 1, 5, 1, 0, 0, 2
        chip.reset()
        chip.load()
        self.sea_level_pressure = 1013.25
        self._set()
    def _set(self): self._c.setup(self._t, self._p, self._h, self._mode, self._filter, self._standby)
    @property
    def mode(self): return self._mode
    @mode.setter
    def mode(self, value):
        if value not in (0, 1, 3):
            raise ValueError(f"Mode '{value}' not supported")
        self._mode = value
        self._set()
    overscan_temperature = property(lambda self: self._t, lambda self, v: self._over("_t", v))
    overscan_pressure = property(lambda self: self._p, lambda self, v: self._over("_p", v))
    overscan_humidity = property(lambda self: self._h, lambda self, v: self._over("_h", v))
    def _over(self, which, v):
        if v not in (0, 1, 2, 3, 4, 5):
            raise ValueError(f"Overscan value '{v}' not supported")
        setattr(self, which, v)
        self._set()
    def _read(self):
        if self._mode != 3:
            self._c.force(self._t, self._p, self._h)
        return self._c.read()
    @property
    def temperature(self):
        self._read()
        return self._c.t_fine / 5120
    @property
    def pressure(self): return self._read()[1] / 25600
    @property
    def relative_humidity(self): return self._read()[2] / 1024
    @property
    def humidity(self): return self._read()[2] / 1024
    @property
    def altitude(self): return 44330 * (1 - math.pow(self.pressure / self.sea_level_pressure, 0.1903))
class Adafruit_BME280_I2C(Adafruit_BME280):
    def __init__(self, i2c, address=0x77):
        found(i2c, address)
        super().__init__(Chip(i2c, address))
)py", nullptr},
    {"adafruit_bme280.advanced", kPi, R"py(
from adafruit_bme280.basic import *
from adafruit_bme280 import basic
IIR_FILTER_X2, IIR_FILTER_X4, IIR_FILTER_X8, IIR_FILTER_X16 = 1, 2, 3, 4
OVERSCAN_DISABLE, OVERSCAN_X2, OVERSCAN_X4, OVERSCAN_X8 = 0, 2, 3, 4
STANDBY_TC_0_5, STANDBY_TC_62_5, STANDBY_TC_250, STANDBY_TC_500, STANDBY_TC_1000, STANDBY_TC_10, STANDBY_TC_20 = 0, 1, 3, 4, 5, 6, 7
class Adafruit_BME280_I2C(basic.Adafruit_BME280_I2C):
    @property
    def standby_period(self): return self._standby
    @standby_period.setter
    def standby_period(self, value):
        if value not in range(8):
            raise ValueError(f"Standby Period '{value}' not supported")
        self._standby = value
        self._set()
    @property
    def iir_filter(self): return self._filter
    @iir_filter.setter
    def iir_filter(self, value):
        if value not in range(5):
            raise ValueError(f"IIR Filter '{value}' not supported")
        self._filter = value
        self._set()
    def _time(self, a, b, c):
        n = [0 if x == 0 else 1 << x - 1 for x in (self._t, self._p, self._h)]
        return a + b * n[0] + (b * n[1] + c if n[1] else 0) + (b * n[2] + c if n[2] else 0)
    @property
    def measurement_time_typical(self): return self._time(1.0, 2.0, 0.5)
    @property
    def measurement_time_max(self): return self._time(1.25, 2.3, 0.575)
)py", nullptr},
    {"adafruit_bme280", kPi, "from adafruit_bme280.advanced import *\n", nullptr},

    // ---- MPU-6050
    {"mpu6050", kPi, R"py(
import smbus2
from _mpu6050 import Chip
class mpu6050:
    GRAVITIY_MS2 = 9.80665
    ACCEL_RANGE_2G, ACCEL_RANGE_4G, ACCEL_RANGE_8G, ACCEL_RANGE_16G = 0, 8, 16, 24
    GYRO_RANGE_250DEG, GYRO_RANGE_500DEG, GYRO_RANGE_1000DEG, GYRO_RANGE_2000DEG = 0, 8, 16, 24
    FILTER_BW_256, FILTER_BW_188, FILTER_BW_98, FILTER_BW_42, FILTER_BW_20, FILTER_BW_10, FILTER_BW_5 = 0, 1, 2, 3, 4, 5, 6
    def __init__(self, address, bus=1):
        self.address = address
        self.bus = smbus2.SMBus(bus)
        self._c = Chip(self.bus, address)
        self._c.put(0x6b, 0)
    def read_i2c_word(self, register): return self._c.short(register)
    def get_temp(self): return self._c.degrees()
    def set_accel_range(self, accel_range): self._c.put(0x1c, accel_range)
    def set_gyro_range(self, gyro_range): self._c.put(0x1b, gyro_range)
    def set_filter_range(self, filter_range=0): self._c.put(0x1a, filter_range)
    def read_accel_range(self, raw=False):
        b = self._c.byte(0x1c)
        return b if raw else 2 << (b >> 3 & 3)
    def read_gyro_range(self, raw=False):
        b = self._c.byte(0x1b)
        return b if raw else 250 << (b >> 3 & 3)
    def get_accel_data(self, g=False):
        k = 16384 / (self.read_accel_range() / 2) / (1 if g else self.GRAVITIY_MS2)
        x, y, z = self._c.three(0x3b)
        return {"x": x / k, "y": y / k, "z": z / k}
    def get_gyro_data(self):
        k = {250: 131.0, 500: 65.5, 1000: 32.8, 2000: 16.4}[self.read_gyro_range()]
        x, y, z = self._c.three(0x43)
        return {"x": x / k, "y": y / k, "z": z / k}
    def get_all_data(self): return [self.get_accel_data(), self.get_gyro_data(), self.get_temp()]
)py", nullptr},
    {"adafruit_mpu6050", kPi, R"py(
from _mpu6050 import Chip
from adafruit_bus_device.i2c_device import found
import math, time
STANDARD_GRAVITY = 9.80665
class ClockSource:
    CLKSEL_INTERNAL_8MHz, CLKSEL_INTERNAL_X, CLKSEL_INTERNAL_Y, CLKSEL_INTERNAL_Z, CLKSEL_EXTERNAL_32, CLKSEL_EXTERNAL_19, CLKSEL_RESERVED, CLKSEL_STOP = range(8)
class Range:
    RANGE_2_G, RANGE_4_G, RANGE_8_G, RANGE_16_G = range(4)
class GyroRange:
    RANGE_250_DPS, RANGE_500_DPS, RANGE_1000_DPS, RANGE_2000_DPS = range(4)
class Bandwidth:
    BAND_260_HZ, BAND_184_HZ, BAND_94_HZ, BAND_44_HZ, BAND_21_HZ, BAND_10_HZ, BAND_5_HZ = range(7)
class Rate:
    CYCLE_1_25_HZ, CYCLE_5_HZ, CYCLE_20_HZ, CYCLE_40_HZ = range(4)
def _field(register, shift, mask, most=None, words="", kind=int):
    def get(self): return kind(self._c.field(register, shift, mask))
    def put(self, value):
        if most is not None and value not in range(most):
            raise ValueError(words)
        self._c.field(register, shift, mask, int(value))
        self._look()
    return property(get, put)
class MPU6050:
    def __init__(self, i2c_bus, address=0x68):
        found(i2c_bus, address)
        self._c = Chip(i2c_bus, address)
        if self._c.id() != 0x68:
            raise RuntimeError("Failed to find MPU6050 - check your wiring!")
        self.reset()
        self._c.put(0x19, 0)
        self._c.put(0x1a, 0)
        self._c.put(0x1b, 8)
        self._c.put(0x1c, 0)
        self._c.put(0x6b, 1)
        self._look()
        time.sleep(0.1)
    def reset(self):
        self._c.reset()
        self._c.put(0x68, 7)
        time.sleep(0.1)
    def _look(self):
        self._g = 131 / (1, 2, 4, 8)[self._c.field(0x1b, 3, 3)]
        self._a = 16384 >> self._c.field(0x1c, 3, 3)
    clock_source = _field(0x6b, 0, 7, 8, "clock_source must be ClockSource value, integer from 0 - 7.")
    sleep = _field(0x6b, 6, 1, kind=bool)
    cycle = _field(0x6b, 5, 1, kind=bool)
    cycle_rate = _field(0x6c, 6, 3, 4, "cycle_rate must be a Rate")
    gyro_range = _field(0x1b, 3, 3, 4, "gyro_range must be a GyroRange")
    accelerometer_range = _field(0x1c, 3, 3, 4, "accelerometer_range must be a Range")
    filter_bandwidth = _field(0x1a, 0, 7, 7, "filter_bandwidth must be a Bandwidth")
    sample_rate_divisor = _field(0x19, 0, 255)
    def scale_accel(self, raw_data): return tuple([v / self._a * STANDARD_GRAVITY for v in raw_data])
    def scale_gyro(self, raw_data): return tuple([math.radians(v / self._g) for v in raw_data])
    @property
    def temperature(self): return self._c.degrees()
    @property
    def acceleration(self): return self.scale_accel(self._c.three(0x3b))
    @property
    def gyro(self): return self.scale_gyro(self._c.three(0x43))
)py", nullptr},

    // ---- DS3231
    {"adafruit_ds3231", kPi, R"py(
import time
from _ds3231 import Chip
from adafruit_bus_device.i2c_device import found
def _bit(register, mask):
    return property(lambda self: self._c.bit(register, mask), lambda self, v: self._c.bit(register, mask, bool(v)))
class DS3231:
    def __init__(self, i2c):
        found(i2c, 0x68)
        self._c = Chip(i2c, 0x68)
    lost_power = _bit(0x0f, 0x80)
    disable_oscillator = _bit(0x0e, 0x80)
    alarm1_interrupt = _bit(0x0e, 1)
    alarm2_interrupt = _bit(0x0e, 2)
    alarm1_status = _bit(0x0f, 1)
    alarm2_status = _bit(0x0f, 2)
    @property
    def datetime(self):
        y, mo, d, h, mi, s, wd = self._c.now()
        return time.struct_time((y, mo, d, h, mi, s, (wd - 1) % 7, -1, -1))
    @datetime.setter
    def datetime(self, t):
        self._c.set(t[0], t[1], t[2], t[3], t[4], t[5], t[6] + 1)
        self._c.bit(0x0e, 0x80, False)
    @property
    def temperature(self): return self._c.degrees()
    def force_temperature_conversion(self):
        self._c.bit(0x0e, 0x20, True)
        while self._c.bit(0x0e, 0x20):
            time.sleep(0.01)
        return self._c.degrees()
)py", nullptr},

    // ---- BH1750
    {"adafruit_bh1750", kPi, R"py(
import time
from _bh1750 import Chip
from adafruit_bus_device.i2c_device import found
class Mode:
    SHUTDOWN, CONTINUOUS, ONE_SHOT = 0, 1, 2
class Resolution:
    LOW, MID, HIGH = 3, 0, 1
class BH1750:
    def __init__(self, i2c, address=0x23):
        found(i2c, address)
        self._c = Chip(i2c, address)
        self.initialize()
    def initialize(self):
        self._mode, self._resolution = 1, 1
        self._set()
    def _set(self):
        self._c.put(self._mode << 4 | self._resolution if self._mode else 0)
        time.sleep(0.18)
    @property
    def mode(self): return self._mode
    @mode.setter
    def mode(self, value):
        self._mode = value
        self._set()
    @property
    def resolution(self): return self._resolution
    @resolution.setter
    def resolution(self, value):
        self._resolution = value
        self._set()
    @property
    def lux(self):
        if self._mode == 2:
            self._set()
        return self._c.raw() / (2.4 if self._resolution == 1 else 1.2)
)py", nullptr},

    // ---- ADS1115
    {"adafruit_ads1x15.ads1x15", kPi, R"py(
import time
from _ads1115 import Chip, RATES
from adafruit_bus_device.i2c_device import found
class Pin:
    A0, A1, A2, A3 = 0, 1, 2, 3
class Mode:
    CONTINUOUS, SINGLE = 0, 0x100
_GAINS = [2 / 3, 1, 2, 4, 8, 16]
class ADS1x15:
    def __init__(self, i2c, gain=1, data_rate=None, mode=0x100, address=0x48):
        found(i2c, address)
        self._c = Chip(i2c, address)
        self._last = None
        self.gain = gain
        self.data_rate = 128 if data_rate is None else data_rate
        self.mode = mode
    gains = _GAINS
    rates = list(RATES)
    bits = 16
    @property
    def gain(self): return self._gain
    @gain.setter
    def gain(self, gain):
        for g in _GAINS:
            if abs(g - gain) < 0.01:
                self._gain = g
                self._last = None
                return
        raise ValueError(f"Gain must be one of: {_GAINS}")
    @property
    def data_rate(self): return self._rate
    @data_rate.setter
    def data_rate(self, rate):
        if rate not in RATES:
            raise ValueError(f"Data rate must be one of: {self.rates}")
        self._rate = rate
        self._last = None
    @property
    def mode(self): return self._mode
    @mode.setter
    def mode(self, mode):
        if mode not in (0, 0x100):
            raise ValueError("Unsupported mode.")
        self._mode = mode
        self._last = None
    def read(self, pin): return self._read(pin + 4)
    def _read(self, mux):
        g, r = _GAINS.index(self._gain), RATES.index(self._rate)
        if self._mode:
            return self._c.once(mux, g, r)
        if self._last != mux:
            self._c.start(mux, g, r, False)
            self._last = mux
            time.sleep(2 / self._rate)
        return self._c.short(0)
    def get_last_result(self, fast=False): return self._c.short(0)
class ADS1115(ADS1x15):
    pass
)py", nullptr},
    {"adafruit_ads1x15.ads1115", kPi, "from adafruit_ads1x15.ads1x15 import ADS1115, Mode, Pin\nP0, P1, P2, P3 = 0, 1, 2, 3\n", nullptr},
    {"adafruit_ads1x15.analog_in", kPi, R"py(
_PAIRS = {(0, 1): 0, (0, 3): 1, (1, 3): 2, (2, 3): 3}
class AnalogIn:
    def __init__(self, ads, positive_pin, negative_pin=None):
        self._ads = ads
        self.is_differential = negative_pin is not None
        self._mux = positive_pin + 4
        if self.is_differential:
            if (positive_pin, negative_pin) not in _PAIRS:
                raise ValueError(f"Differential channels must be one of: {list(_PAIRS.keys())}")
            self._mux = _PAIRS[(positive_pin, negative_pin)]
    @property
    def value(self): return self._ads._read(self._mux)
    @property
    def voltage(self): return self.convert_to_voltage(self.value)
    def convert_to_voltage(self, value_int): return value_int * (6.144 if self._ads.gain < 1 else 4.096 / self._ads.gain) / 32767
    def convert_to_value(self, volts): return round(volts * 32767 / (6.144 if self._ads.gain < 1 else 4.096 / self._ads.gain))
)py", nullptr},
    {"adafruit_ads1x15", kPi, "from adafruit_ads1x15.ads1x15 import ADS1115\nfrom adafruit_ads1x15.analog_in import AnalogIn\n", nullptr},

    // ---- INA219
    {"adafruit_ina219", kPi, R"py(
from _ina219 import Chip
from adafruit_bus_device.i2c_device import found
class BusVoltageRange:
    RANGE_16V, RANGE_32V = 0, 1
class Gain:
    DIV_1_40MV, DIV_2_80MV, DIV_4_160MV, DIV_8_320MV = 0, 1, 2, 3
class ADCResolution:
    ADCRES_9BIT_1S, ADCRES_10BIT_1S, ADCRES_11BIT_1S, ADCRES_12BIT_1S = 0, 1, 2, 3
    ADCRES_12BIT_2S, ADCRES_12BIT_4S, ADCRES_12BIT_8S, ADCRES_12BIT_16S, ADCRES_12BIT_32S, ADCRES_12BIT_64S, ADCRES_12BIT_128S = 9, 10, 11, 12, 13, 14, 15
class Mode:
    POWERDOWN, SVOLT_TRIGGERED, BVOLT_TRIGGERED, SANDBVOLT_TRIGGERED, ADCOFF, SVOLT_CONTINUOUS, BVOLT_CONTINUOUS, SANDBVOLT_CONTINUOUS = range(8)
def _part(shift, mask):
    def put(self, v):
        self._config = self._config & ~(mask << shift) | v << shift
        self._c.put16(0, self._config)
    return property(lambda self: self._config >> shift & mask, put)
class INA219:
    def __init__(self, i2c_bus, addr=0x40):
        found(i2c_bus, addr)
        self._c = Chip(i2c_bus, addr)
        self.set_calibration_32V_2A()
    bus_voltage_range = _part(13, 1)
    gain = _part(11, 3)
    bus_adc_resolution = _part(7, 15)
    shunt_adc_resolution = _part(3, 15)
    mode = _part(0, 7)
    def _calibrate(self, calibration, current, power, range, gain):
        self._cal, self._lsb, self._power = calibration, current, power
        self._c.put16(5, calibration)
        self._config = range << 13 | gain << 11 | 3 << 7 | 3 << 3 | 7
        self._c.put16(0, self._config)
    def set_calibration_32V_2A(self): self._calibrate(4096, 0.1, 0.002, 1, 3)
    def set_calibration_32V_1A(self): self._calibrate(10240, 0.04, 0.0008, 1, 3)
    def set_calibration_16V_400mA(self): self._calibrate(8192, 0.05, 0.001, 0, 0)
    @property
    def calibration(self): return self._cal
    @calibration.setter
    def calibration(self, value):
        self._cal = value
        self._c.put16(5, value)
    @property
    def raw_shunt_voltage(self): return self._c.shunt()
    @property
    def raw_bus_voltage(self): return self._c.bus() >> 3
    @property
    def raw_current(self): return self._c.short(4)
    @property
    def raw_power(self): return self._c.word(3)
    @property
    def shunt_voltage(self): return self._c.shunt() * 0.00001
    @property
    def bus_voltage(self): return (self._c.bus() >> 3) * 0.004
    @property
    def current(self): return self._c.short(4) * self._lsb
    @property
    def power(self): return self._c.word(3) * self._power
    @property
    def conversion_ready(self): return self._c.bus() & 2 != 0
    @property
    def overflow(self): return self._c.bus() & 1 != 0
)py", nullptr},
    {"_ina219b", Book::Pi | Book::Micro, R"py(
import time
from _ina219 import Chip
VOLTS = (0.04, 0.08, 0.16, 0.32)
class DeviceRangeError(Exception):
    def __init__(self, gain_volts, device_max=False):
        s = "Current out of range (overflow), for gain %.2fV" % gain_volts
        super().__init__(s + ", device limit reached" if device_max else s)
        self.gain_volts = gain_volts
        self.device_limit_reached = device_max
class INA:
    RANGE_16V, RANGE_32V = 0, 1
    GAIN_1_40MV, GAIN_2_80MV, GAIN_4_160MV, GAIN_8_320MV, GAIN_AUTO = 0, 1, 2, 3, -1
    ADC_9BIT, ADC_10BIT, ADC_11BIT, ADC_12BIT, ADC_2SAMP, ADC_4SAMP, ADC_8SAMP, ADC_16SAMP, ADC_32SAMP, ADC_64SAMP, ADC_128SAMP = 0, 1, 2, 3, 9, 10, 11, 12, 13, 14, 15
    def begin(self, shunt_ohms, bus, max_expected_amps, address):
        self._c = Chip(bus, address)
        self._ohms = shunt_ohms
        self._most = max_expected_amps
        self._min = 0.04096 / shunt_ohms / 0xfffe
        self._auto = False
    def configure(self, voltage_range=1, gain=-1, bus_adc=3, shunt_adc=3):
        if voltage_range not in (0, 1):
            raise ValueError("Invalid voltage range, must be one of: RANGE_16V, RANGE_32V")
        self._how = (voltage_range, bus_adc, shunt_adc)
        self._auto = gain == -1
        if gain == -1:
            gain = 0
            if self._most is not None:
                for gain in range(4):
                    if VOLTS[gain] >= self._most * self._ohms:
                        break
                else:
                    raise ValueError("Expected amps %.2fA, out of range, use a lower value shunt resistor" % self._most)
        self._set(gain)
    def _set(self, gain):
        self._gain = gain
        most = VOLTS[gain] / self._ohms
        if self._most is not None:
            most = min(most, self._most)
        self._lsb = max(most / 32770, self._min)
        self._c.config(self._how[0], gain, self._how[1], self._how[2], 7)
        self._c.put16(5, int(0.04096 / (self._lsb * self._ohms)) & 0xfffe)
        time.sleep(0.002)
    def _check(self):
        while self._c.bus() & 1 or abs(self._c.shunt()) * 0.00001 >= VOLTS[self._gain] * 0.999:
            if self._gain == 3 or not self._auto:
                raise DeviceRangeError(VOLTS[self._gain], self._gain == 3)
            self._set(self._gain + 1)
            time.sleep(0.002)
    def voltage(self): return (self._c.bus() >> 3) * 4 / 1000
    def shunt_voltage(self):
        self._check()
        return self._c.shunt() * 0.01
    def supply_voltage(self): return self.voltage() + self.shunt_voltage() / 1000
    def current(self):
        self._check()
        return self._c.short(4) * self._lsb * 1000
    def power(self):
        self._check()
        return self._c.word(3) * self._lsb * 20 * 1000
    def current_overflow(self): return self._c.bus() & 1 != 0
    def is_conversion_ready(self): return self._c.bus() & 2 != 0
    def sleep(self): self._c.config(self._how[0], self._gain, self._how[1], self._how[2], 0)
    def wake(self):
        self._c.config(self._how[0], self._gain, self._how[1], self._how[2], 7)
        time.sleep(0.00004)
    def reset(self): self._c.put16(0, 0x8000)
)py", nullptr},
    {"ina219", kPi, R"py(
from _ina219b import INA, DeviceRangeError
import smbus2
class INA219(INA):
    def __init__(self, shunt_ohms, max_expected_amps=None, busnum=None, address=0x40, log_level=40):
        self.begin(shunt_ohms, smbus2.SMBus(1 if busnum is None else busnum), max_expected_amps, address)
)py", nullptr},

    // ---- MCP4725
    {"adafruit_mcp4725", kPi, R"py(
import time
from _bus import Device
from adafruit_bus_device.i2c_device import found
class MCP4725:
    def __init__(self, i2c, *, address=0x62):
        found(i2c, address)
        self._d = Device(i2c, address)
    @property
    def raw_value(self):
        b = self._d.w._get(self._d.a, 3)
        return b[1] << 4 | b[2] >> 4
    @raw_value.setter
    def raw_value(self, v):
        assert 0 <= v <= 4095
        self._d.put(v >> 8, v & 255)
    @property
    def value(self): return self.raw_value << 4
    @value.setter
    def value(self, v):
        assert 0 <= v <= 65535
        self.raw_value = v >> 4
    @property
    def normalized_value(self): return self.raw_value / 4095
    @normalized_value.setter
    def normalized_value(self, v):
        assert 0.0 <= v <= 1.0
        self.raw_value = int(v * 4095)
    def save_to_eeprom(self):
        v = self.raw_value
        self._d.put(0x60, v >> 4, v << 4 & 255)
        while not self._d.w._get(self._d.a, 1)[0] & 0x80:
            time.sleep(0.002)
)py", nullptr},

    // ---- PCA9685
    {"adafruit_pca9685", kPi, R"py(
from _pca9685 import Chip
from adafruit_bus_device.i2c_device import found
class PWMChannel:
    def __init__(self, pca, index):
        self._pca = pca
        self._index = index
    @property
    def frequency(self): return self._pca.frequency
    @frequency.setter
    def frequency(self, value): raise NotImplementedError("frequency cannot be set on individual channels")
    @property
    def duty_cycle(self):
        on, off = self._pca._c.get(self._index)
        if on == 0x1000:
            return 0xffff
        return 0 if off & 0x1000 else off << 4
    @duty_cycle.setter
    def duty_cycle(self, value):
        if not 0 <= value <= 0xffff:
            raise ValueError(f"Out of range: value {value} not 0 <= value <= 65,535")
        if value == 0xffff:
            self._pca._c.set(self._index, 0x1000, 0)
        elif value < 0x10:
            self._pca._c.set(self._index, 0, 0x1000)
        else:
            self._pca._c.set(self._index, 0, value >> 4)
class _Channels:
    def __init__(self, pca): self._all = [PWMChannel(pca, k) for k in range(16)]
    def __len__(self): return 16
    def __getitem__(self, k): return self._all[k]
class PCA9685:
    def __init__(self, i2c_bus, *, address=0x40, reference_clock_speed=25000000):
        found(i2c_bus, address)
        self._c = Chip(i2c_bus, address)
        self.reference_clock_speed = reference_clock_speed
        self.channels = _Channels(self)
        self.reset()
    def reset(self): self._c.put(0, 0)
    @property
    def frequency(self): return self.reference_clock_speed / 4096 / (self._c.byte(0xfe) + 1)
    @frequency.setter
    def frequency(self, freq):
        n = int(self.reference_clock_speed / 4096 / freq + 0.5) - 1
        if n < 3:
            raise ValueError("PCA9685 cannot output at the given frequency")
        self._c.scale(min(n, 255))
    def deinit(self): self.reset()
    def __enter__(self): return self
    def __exit__(self, *e): self.deinit()
)py", nullptr},
    {"adafruit_motor.servo", kPi, R"py(
class _Base:
    def __init__(self, pwm_out, *, min_pulse=750, max_pulse=2250):
        self._pwm_out = pwm_out
        self.set_pulse_width_range(min_pulse, max_pulse)
    def set_pulse_width_range(self, min_pulse=750, max_pulse=2250):
        self._min = int(min_pulse * self._pwm_out.frequency / 1000000 * 0xffff)
        self._range = int(max_pulse * self._pwm_out.frequency / 1000000 * 0xffff) - self._min
    @property
    def fraction(self):
        d = self._pwm_out.duty_cycle
        return None if d == 0 else (d - self._min) / self._range
    @fraction.setter
    def fraction(self, value):
        if value is None:
            self._pwm_out.duty_cycle = 0
            return
        if not 0.0 <= value <= 1.0:
            raise ValueError("Must be 0.0 to 1.0")
        self._pwm_out.duty_cycle = self._min + int(value * self._range)
class Servo(_Base):
    def __init__(self, pwm_out, *, actuation_range=180, min_pulse=750, max_pulse=2250):
        super().__init__(pwm_out, min_pulse=min_pulse, max_pulse=max_pulse)
        self.actuation_range = actuation_range
    @property
    def angle(self): return None if self.fraction is None else self.actuation_range * self.fraction
    @angle.setter
    def angle(self, new_angle):
        if new_angle is None:
            self.fraction = None
            return
        if new_angle < 0 or new_angle > self.actuation_range:
            raise ValueError("Angle out of range")
        self.fraction = new_angle / self.actuation_range
class ContinuousServo(_Base):
    @property
    def throttle(self): return None if self.fraction is None else self.fraction * 2 - 1
    @throttle.setter
    def throttle(self, value):
        if value is None:
            self.fraction = None
            return
        if value > 1.0 or value < -1.0:
            raise ValueError("Throttle must be between -1.0 and 1.0")
        self.fraction = (value + 1) / 2
)py", nullptr},
    {"adafruit_servokit", kPi, R"py(
import board
from adafruit_pca9685 import PCA9685
import adafruit_motor.servo
class _Row:
    def __init__(self, kit, make):
        self._kit = kit
        self._make = make
    def __len__(self): return self._kit._channels
    def __getitem__(self, n):
        k = self._kit
        if not 0 <= n < k._channels:
            raise ValueError(f"servo must be 0-{k._channels - 1}!")
        if k._items[n] is None:
            k._items[n] = self._make(k._pca.channels[n])
        if not isinstance(k._items[n], self._make):
            raise ValueError(f"Channel {n} is already in use.")
        return k._items[n]
class ServoKit:
    def __init__(self, *, channels, i2c=None, address=0x40, reference_clock_speed=25000000, frequency=50):
        if channels not in (8, 16):
            raise ValueError("servo_channels must be 8 or 16!")
        self._channels = channels
        self._items = [None] * channels
        self._pca = PCA9685(board.I2C() if i2c is None else i2c, address=address, reference_clock_speed=reference_clock_speed)
        self._pca.frequency = frequency
        self.servo = _Row(self, adafruit_motor.servo.Servo)
        self.continuous_servo = _Row(self, adafruit_motor.servo.ContinuousServo)
)py", nullptr},

    // ---- PCF8574
    {"adafruit_pcf8574", kPi, R"py(
import digitalio
from _bus import Device
from adafruit_bus_device.i2c_device import found
PCF8574_I2CADDR_DEFAULT = 0x20
class PCF8574:
    def __init__(self, i2c_bus, address=0x20):
        found(i2c_bus, address)
        self._d = Device(i2c_bus, address)
        self._out = 0xff
    def get_pin(self, pin):
        assert 0 <= pin <= 7
        return DigitalInOut(pin, self)
    def write_gpio(self, val):
        self._out = val & 255
        self._d.put(self._out)
    def read_gpio(self): return self._d.w._get(self._d.a, 1)[0]
    def write_pin(self, pin, val): self.write_gpio(self._out | 1 << pin if val else self._out & ~(1 << pin))
    def read_pin(self, pin): return self.read_gpio() >> pin & 1 != 0
class DigitalInOut:
    def __init__(self, pin_number, pcf):
        self._pin = pin_number
        self._pcf = pcf
        self._dir = digitalio.Direction.INPUT
    def switch_to_output(self, value=False, **kwargs):
        self._dir = digitalio.Direction.OUTPUT
        self.value = value
    def switch_to_input(self, pull=None, **kwargs):
        self._dir = digitalio.Direction.INPUT
        self._pcf.write_pin(self._pin, True)
    @property
    def value(self): return self._pcf.read_pin(self._pin)
    @value.setter
    def value(self, val): self._pcf.write_pin(self._pin, val)
    @property
    def direction(self): return self._dir
    @direction.setter
    def direction(self, val):
        if val == digitalio.Direction.INPUT:
            self.switch_to_input()
        elif val == digitalio.Direction.OUTPUT:
            self.switch_to_output()
        else:
            raise ValueError("Expected INPUT or OUTPUT direction!")
    @property
    def pull(self): return digitalio.Pull.UP
    @pull.setter
    def pull(self, val):
        if val == digitalio.Pull.DOWN:
            raise NotImplementedError("Pull-down resistors not supported.")
)py", nullptr},

    // ---- Text displays
    {"RPLCD.i2c", kPi, R"py(
import smbus2
from _lcd import Chip, code
class CharLCD:
    def __init__(self, i2c_expander, address, expander_params=None, port=1, cols=20, rows=4, dotsize=8, charmap="A02", auto_linebreaks=True, backlight_enabled=True):
        if i2c_expander != "PCF8574":
            raise NotImplementedError('I2C expander "%s" is not supported.' % i2c_expander)
        self._c = Chip(smbus2.SMBus(port), address, cols, rows)
        self._c.light = 8 if backlight_enabled else 0
        self.auto_linebreaks = auto_linebreaks
        self._mode = "hide"
        self._at = (0, 0)
        self._full = False
        self._c.begin()
    def close(self, clear=False):
        if clear:
            self.clear()
    def clear(self):
        self._c.clear()
        self._at = (0, 0)
        self._full = False
    def home(self):
        self._c.home()
        self._at = (0, 0)
    def command(self, value): self._c.command(value)
    def write(self, value): self._c.write(value)
    def shift_display(self, amount):
        for i in range(abs(amount)):
            self._c.command(0x18 if amount < 0 else 0x1c)
    def create_char(self, location, bitmap):
        assert 0 <= location <= 7, "Only locations 0-7 are valid."
        assert len(bitmap) == 8, "Bitmap should have exactly 8 rows."
        self._c.letter(location, bitmap)
        self.cursor_pos = self._at
    @property
    def cursor_pos(self): return self._at
    @cursor_pos.setter
    def cursor_pos(self, value):
        if not isinstance(value, (tuple, list)) or len(value) != 2:
            raise ValueError("Cursor position should be determined by a 2-tuple.")
        if self.auto_linebreaks and not (0 <= value[0] < self._c.rows and 0 <= value[1] < self._c.cols):
            raise ValueError("Cursor position {pos!r} invalid on a {lcd.rows}x{lcd.cols} LCD.".format(pos=value, lcd=self._c))
        self._at = tuple(value)
        self._full = False
        self._c.move(value[1], value[0])
    def lf(self): self.cursor_pos = ((self._at[0] + 1) % self._c.rows, self._at[1])
    def cr(self): self.cursor_pos = (self._at[0], 0)
    def crlf(self): self.cursor_pos = ((self._at[0] + 1) % self._c.rows, 0)
    def write_string(self, value):
        for c in value:
            if c == "\n":
                if not self._full:
                    self.lf()
            elif c == "\r":
                if not self._full:
                    self.cr()
                    continue
                self._full = False
            else:
                self._full = False
                self._c.write(code(c))
                row, col = self._at
                if col < self._c.cols - 1:
                    self._at = (row, col + 1)
                elif self.auto_linebreaks:
                    self.cursor_pos = ((row + 1) % self._c.rows, 0)
                    self._full = True
            if c == "\n":
                self._full = False
    @property
    def backlight_enabled(self): return self._c.light != 0
    @backlight_enabled.setter
    def backlight_enabled(self, value): self._c.lamp(value)
    @property
    def display_enabled(self): return self._c.shown & 4 != 0
    @display_enabled.setter
    def display_enabled(self, value): self._c.show(4, value)
    @property
    def cursor_mode(self): return self._mode
    @cursor_mode.setter
    def cursor_mode(self, value):
        if value not in ("hide", "line", "blink"):
            raise ValueError("Cursor mode must be one of `hide`, `line` or `blink`.")
        self._mode = value
        self._c.show(3, False)
        self._c.show({"hide": 0, "line": 2, "blink": 1}[value], True)
)py", nullptr},
    {"rpi_lcd", kPi, R"py(
import smbus2
from _lcd import Chip, code
class LCD:
    def __init__(self, address=0x27, bus=1, width=20, rows=4, backlight=True):
        self.address, self.bus, self.width, self.rows, self.backlight_status = address, smbus2.SMBus(bus), width, rows, backlight
        self._c = Chip(self.bus, address, width, rows)
        self._c.light = 8 if backlight else 0
        self._c.begin()
    def write(self, byte, mode=0): self._c.write(byte) if mode else self._c.command(byte)
    def text(self, text, line, align="left"):
        self._c.move(0, line - 1 if 1 <= line <= 4 else 0)
        rest = ""
        if len(text) > self.width:
            k = text[:self.width + 1].rfind(" ")
            k = self.width if k < 0 else k
            text, rest = text[:k], text[k:].strip()
        text = text.rjust(self.width) if align == "right" else text.center(self.width) if align == "center" else text.ljust(self.width)
        for c in text:
            self._c.write(code(c))
        if rest and line < self.rows:
            self.text(rest, line + 1, align)
    def backlight(self, turn_on=True): self._c.lamp(turn_on)
    def clear(self): self._c.clear()
)py", nullptr},
};

}  // namespace

const std::vector<Book>& piBooks() { return kBooks; }

}  // namespace ckt
