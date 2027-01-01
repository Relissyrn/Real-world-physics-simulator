// =============================================================================
//  circuit/books_wires.cpp  -  libraries of sketches for what is not on an I²C bus
// =============================================================================
//  SPI, strings of lights, the DHT sensors, Dallas' thermometers, colour displays,
//  rows of LEDs, four digits, GPS receivers. How such a library is made is said in
//  books_sketch.cpp; what the computers share is in books_signals.cpp.
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int kHere = Book::Sketch;

const std::vector<Book> kBooks = {
    // ---- SPI
    {"_spi", kHere, R"py(
import _wires
from _sketch import BOARD, UNO
PINS = ((18, 23, 19, 5), (14, 13, 12, 15)) if BOARD == "ESP32" else ((18, 19, 16, 17), (14, 15, 12, 13)) if BOARD == "PICO" else ((13, 11, 12, 10), (13, 11, 12, 10))
# An Uno divides its 16 MHz by 2, 4 ... 128
def fits(hz):
    if UNO:
        for n in (2, 4, 8, 16, 32, 64):
            if 16000000 // n <= hz:
                return 16000000 // n
        return 125000
    return max(1000, min(hz, 80000000 if BOARD == "ESP32" else 62500000))
class SPISettings:
    def __init__(self, clock=1000000 if BOARD == "ESP32" else 4000000, order=1, mode=0):
        self.clock, self.order, self.mode = clock, order, mode
class SPIClass:
    def __init__(self, bus=0):
        self.raw = None
        self.clk, self.out, self.back, self.ss = PINS[1 if bus == (2 if BOARD == "ESP32" else 1) else 0]
        self.now = SPISettings()
    def begin(self, sck=-1, miso=-1, mosi=-1, ss=-1):
        if not isinstance(sck, bool) and sck >= 0:
            self.clk, self.back, self.out = sck, miso, mosi
        if self.raw is None:
            self.raw = _wires.spi(self.clk, self.out, self.back, -1, fits(self.now.clock), 0, 0, 5e-7 if UNO else 0)
            if UNO:
                _wires.output(10, 1)
            self.set(self.now)
        return True
    def end(self):
        if self.raw:
            for p in (self.clk, self.out):
                _wires.input(p, 0)
        self.raw = None
    def wires(self):
        if self.raw is None:
            raise RuntimeError("SPI.begin() is missing: before it nobody drives the SPI pins")
        return self.raw
    def set(self, s):
        self.now = s
        if self.raw:
            self.raw._set(fits(s.clock), s.mode >> 2 if UNO else s.mode, s.order == 0)
    def beginTransaction(self, s):
        self.wires()
        self.set(s)
    def endTransaction(self):
        pass
    def transfer(self, x, n=None):
        if n is None:
            return self.wires()._swap(bytes((x & 255,)))[0]
        b = self.wires()._swap(bytes([v & 255 for v in x[:n]]))
        for k in range(n):
            x[k] = b[k]
    def transfer16(self, x):
        b = bytes((x >> 8 & 255, x & 255))
        if self.now.order == 0:
            b = self.wires()._swap(bytes((b[1], b[0])))
            return b[1] << 8 | b[0]
        b = self.wires()._swap(b)
        return b[0] << 8 | b[1]
    def write(self, x):
        self.wires()._send(bytes((x & 255,)))
    def writeBytes(self, x, n):
        self.wires()._send(bytes([v & 255 for v in x[:n]]))
    def setBitOrder(self, order):
        self.set(SPISettings(self.now.clock, order, self.now.mode))
    def setDataMode(self, mode):
        self.set(SPISettings(self.now.clock, self.now.order, mode))
    def setFrequency(self, hz):
        self.set(SPISettings(hz, self.now.order, self.now.mode))
    def setClockDivider(self, d):
        if UNO:
            self.setFrequency(16000000 // (4, 16, 64, 128, 2, 8, 32, 64)[d & 7])
    def usingInterrupt(self, n):
        pass
    def setSCK(self, pin):
        self.clk = pin
        return True
    def setTX(self, pin):
        self.out = pin
        return True
    def setRX(self, pin):
        self.back = pin
        return True
    def setCS(self, pin):
        self.ss = pin
        return True
SPI = SPIClass(0)
SPI1 = SPIClass(1)
)py", nullptr},
    {"SPI.h", kHere, "from _spi import SPISettings, SPIClass, SPI, SPI1\n", R"h(
#define SPI_HAS_TRANSACTION 1
#if defined(__AVR__)
#define SPI_MODE0 0x00
#define SPI_MODE1 0x04
#define SPI_MODE2 0x08
#define SPI_MODE3 0x0C
#define SPI_CLOCK_DIV4 0x00
#define SPI_CLOCK_DIV16 0x01
#define SPI_CLOCK_DIV64 0x02
#define SPI_CLOCK_DIV128 0x03
#define SPI_CLOCK_DIV2 0x04
#define SPI_CLOCK_DIV8 0x05
#define SPI_CLOCK_DIV32 0x06
#else
#define SPI_MODE0 0
#define SPI_MODE1 1
#define SPI_MODE2 2
#define SPI_MODE3 3
#endif
#if defined(ESP32)
#define HSPI 2
#define VSPI 3
#endif
class SPISettings {
public:
  SPISettings();
  SPISettings(uint32_t clock, uint8_t order, uint8_t mode);
};
class SPIClass {
public:
  SPIClass(uint8_t bus = 0);
  void begin();
#if defined(ESP32)
  bool begin(int8_t sck, int8_t miso, int8_t mosi, int8_t ss = -1);
  void write(uint8_t data);
  void writeBytes(const uint8_t* data, uint32_t n);
  void setFrequency(uint32_t hertz);
#elif !defined(__AVR__)
  void begin(bool hardwareCS);
  bool setSCK(uint8_t pin);
  bool setTX(uint8_t pin);
  bool setRX(uint8_t pin);
  bool setCS(uint8_t pin);
#endif
  void end();
  void beginTransaction(SPISettings settings);
  void endTransaction();
  uint8_t transfer(uint8_t data);
  void transfer(void* buffer, size_t n);
  uint16_t transfer16(uint16_t data);
  void setBitOrder(uint8_t order);
  void setDataMode(uint8_t mode);
  void setClockDivider(uint8_t divider);
  void usingInterrupt(uint8_t number);
};
extern SPIClass SPI;
#if !defined(__AVR__) && !defined(ESP32)
extern SPIClass SPI1;
#endif
)h"},

    // ---- Strings of lights
    {"Adafruit_NeoPixel.h", kHere, R"py(
import _wires, math, time
class Adafruit_NeoPixel:
    def __init__(self, n=0, pin=6, type=82):
        self.ready = False
        self.bright = 0
        self.ended = -1000
        self.pin = pin
        self.deep = 3
        self.pixels = bytearray()
        self.n = 0
        self.updateType(type)
        self.updateLength(n)
    def begin(self):
        if self.pin < 0:
            return False
        _wires.output(self.pin, 0)
        self.ready = True
        return True
    def updateLength(self, n):
        self.n = n
        self.pixels = bytearray(n * self.deep)
    def updateType(self, t):
        self.wo, self.ro, self.go, self.bo = t >> 6 & 3, t >> 4 & 3, t >> 2 & 3, t & 3
        self.slow = t >= 256
        deep = 3 if self.wo == self.ro else 4
        if deep != self.deep:
            self.deep = deep
            self.updateLength(self.n)
    def setPin(self, pin):
        if self.ready and self.pin >= 0:
            _wires.input(self.pin, 0)
        self.pin = pin
        if self.ready and pin >= 0:
            _wires.output(pin, 0)
    def getPin(self):
        return self.pin
    def canShow(self):
        return time.ticks_us() - self.ended >= 300
    def show(self):
        if self.pin < 0:
            return
        if not self.ready:
            raise RuntimeError("begin() is missing: before it the pin of the lights is not an output")
        wait = 300 - (time.ticks_us() - self.ended)
        if wait > 0:
            time.sleep(wait / 1000000)
        if self.slow:
            _wires.lights(self.pin, self.pixels, 500, 2000, 1200, 1300)
        else:
            _wires.lights(self.pin, self.pixels, 312, 938, 812, 438)
        self.ended = time.ticks_us()
    def setPixelColor(self, n, r, g=None, b=0, w=0):
        if not 0 <= n < self.n:
            return
        if g is None:
            r, g, b, w = r >> 16 & 255, r >> 8 & 255, r & 255, r >> 24 & 255
        k = self.bright
        if k:
            r, g, b, w = r * k >> 8, g * k >> 8, b * k >> 8, w * k >> 8
        p = n * self.deep
        self.pixels[p + self.ro] = r
        self.pixels[p + self.go] = g
        self.pixels[p + self.bo] = b
        if self.deep == 4:
            self.pixels[p + self.wo] = w
    def getPixelColor(self, n):
        if not 0 <= n < self.n:
            return 0
        p = n * self.deep
        c = [self.pixels[p + k] for k in (self.ro, self.go, self.bo)] + [self.pixels[p + self.wo] if self.deep == 4 else 0]
        if self.bright:
            c = [(v << 8) // self.bright for v in c]
        return c[3] << 24 | c[0] << 16 | c[1] << 8 | c[2]
    def fill(self, c=0, first=0, count=0):
        end = self.n if count == 0 else min(self.n, first + count)
        for k in range(first, end):
            self.setPixelColor(k, c)
    def setBrightness(self, b):
        new = b + 1 & 255
        if new == self.bright:
            return
        old = self.bright - 1 & 255
        k = 0 if old == 0 else 65535 // old if b == 255 else ((new << 8) - 1) // old
        for i in range(len(self.pixels)):
            self.pixels[i] = self.pixels[i] * k >> 8 & 255
        self.bright = new
    def getBrightness(self):
        return self.bright - 1 & 255
    def clear(self):
        for i in range(len(self.pixels)):
            self.pixels[i] = 0
    def getPixels(self):
        return self.pixels
    def numPixels(self):
        return self.n
    @staticmethod
    def Color(r, g, b, w=0):
        return w << 24 | r << 16 | g << 8 | b
    @staticmethod
    def ColorHSV(hue, sat=255, val=255):
        h = (hue * 1530 + 32768) // 65536
        if h < 510:
            b = 0
            r, g = (255, h) if h < 255 else (510 - h, 255)
        elif h < 1020:
            r = 0
            g, b = (255, h - 510) if h < 765 else (1020 - h, 255)
        elif h < 1530:
            g = 0
            r, b = (h - 1020, 255) if h < 1275 else (255, 1530 - h)
        else:
            r, g, b = 255, 0, 0
        v, s, t = 1 + val, 1 + sat, 255 - sat
        return ((r * s >> 8) + t) * v >> 8 << 16 | ((g * s >> 8) + t) * v >> 8 << 8 | ((b * s >> 8) + t) * v >> 8
    @staticmethod
    def gamma8(x):
        return int((x / 255) ** 2.6 * 255 + 0.5)
    @staticmethod
    def gamma32(c):
        r = 0
        for s in (24, 16, 8, 0):
            r = r << 8 | Adafruit_NeoPixel.gamma8(c >> s & 255)
        return r
    @staticmethod
    def sine8(x):
        return int((math.sin(x / 128 * math.pi) + 1) * 127.5 + 0.5)
    def rainbow(self, first=0, reps=1, sat=255, bright=255, soft=True):
        for i in range(self.n):
            c = self.ColorHSV(first + i * reps * 65536 // self.n & 65535, sat, bright)
            self.setPixelColor(i, self.gamma32(c) if soft else c)
)py", R"h(
#define NEO_RGB 6
#define NEO_RBG 9
#define NEO_GRB 82
#define NEO_GBR 161
#define NEO_BRG 88
#define NEO_BGR 164
#define NEO_RGBW 198
#define NEO_GRBW 210
#define NEO_KHZ800 0x0000
#define NEO_KHZ400 0x0100
typedef uint16_t neoPixelType;
class Adafruit_NeoPixel {
public:
  Adafruit_NeoPixel(uint16_t n, int16_t pin = 6, neoPixelType type = NEO_GRB + NEO_KHZ800);
  Adafruit_NeoPixel();
  bool begin();
  void show();
  void setPin(int16_t pin);
  int16_t getPin();
  void setPixelColor(uint16_t n, uint8_t r, uint8_t g, uint8_t b);
  void setPixelColor(uint16_t n, uint8_t r, uint8_t g, uint8_t b, uint8_t w);
  void setPixelColor(uint16_t n, uint32_t c);
  void fill(uint32_t c = 0, uint16_t first = 0, uint16_t count = 0);
  void setBrightness(uint8_t b);
  uint8_t getBrightness();
  void clear();
  void updateLength(uint16_t n);
  void updateType(neoPixelType t);
  bool canShow();
  uint8_t* getPixels();
  uint16_t numPixels();
  uint32_t getPixelColor(uint16_t n);
  static uint8_t sine8(uint8_t x);
  static uint8_t gamma8(uint8_t x);
  static uint32_t Color(uint8_t r, uint8_t g, uint8_t b);
  static uint32_t Color(uint8_t r, uint8_t g, uint8_t b, uint8_t w);
  static uint32_t ColorHSV(uint16_t hue, uint8_t sat = 255, uint8_t val = 255);
  static uint32_t gamma32(uint32_t x);
  void rainbow(uint16_t first_hue = 0, int8_t reps = 1, uint8_t saturation = 255, uint8_t brightness = 255, bool gammify = true);
};
)h"},

    // ---- Humidity
    {"_humid", kHere, R"py(
import _wires, _damp, math, time
class DHT:
    def __init__(self, pin, type, count=6):
        self.pin, self.type = pin, type
        self.last = None
        self.fine = False
        self.b = bytearray(5)
    def begin(self, usec=55):
        _wires.input(self.pin, 1)
        self.last = None
    def read(self, force=False):
        now = time.ticks_ms()
        if self.last is not None and not force and now - self.last < 2000:
            return self.fine
        self.last = now
        time.sleep(0.001)
        b = _damp.ask(self.pin, 0.02 if self.type < 20 else 0.0011)
        self.fine = False
        if not isinstance(b, int):
            self.b = b
            self.fine = _damp.right(b)
        return self.fine
    def readTemperature(self, f=False, force=False):
        if not self.read(force):
            return math.nan
        b = self.b
        if self.type == 11:
            t = (-1 - b[2] if b[3] & 128 else b[2]) + (b[3] & 15) * 0.1
        elif self.type == 12:
            t = b[2] + (b[3] & 15) * 0.1
        else:
            t = _damp.celsius(b, False)
        return self.convertCtoF(t) if f else t
    def readHumidity(self, force=False):
        return _damp.percent(self.b, self.type < 20) if self.read(force) else math.nan
    def convertCtoF(self, c):
        return c * 1.8 + 32
    def convertFtoC(self, f):
        return (f - 32) * 0.55555
    def computeHeatIndex(self, t=True, h=None, f=True):
        if h is None:
            f = bool(t)
            t, h = self.readTemperature(f), self.readHumidity()
        if not f:
            t = self.convertCtoF(t)
        k = 0.5 * (t + 61.0 + (t - 68.0) * 1.2 + h * 0.094)
        if k > 79:
            k = -42.379 + 2.04901523 * t + 10.14333127 * h - 0.22475541 * t * h - 0.00683783 * t ** 2 - 0.05481717 * h ** 2 + 0.00122874 * t ** 2 * h + 0.00085282 * t * h ** 2 - 0.00000199 * t ** 2 * h ** 2
            if h < 13 and 80 <= t <= 112:
                k -= (13.0 - h) * 0.25 * math.sqrt((17.0 - abs(t - 95.0)) * 0.05882)
            elif h > 85 and 80 <= t <= 87:
                k += (h - 85.0) * 0.1 * ((87.0 - t) * 0.2)
        return k if f else self.convertFtoC(k)
)py", nullptr},
    {"DHT.h", kHere, "from _humid import DHT\n", R"h(
#define DHT11 11
#define DHT12 12
#define DHT21 21
#define DHT22 22
#define AM2301 21
class DHT {
public:
  DHT(uint8_t pin, uint8_t type, uint8_t count = 6);
  void begin(uint8_t usec = 55);
  float readTemperature(bool S = false, bool force = false);
  float convertCtoF(float c);
  float convertFtoC(float f);
  float computeHeatIndex(bool isFahrenheit = true);
  float computeHeatIndex(float temperature, float percentHumidity, bool isFahrenheit = true);
  float readHumidity(bool force = false);
  bool read(bool force = false);
};
)h"},
    {"DHT_U.h", kHere, R"py(
import time
from _humid import DHT
class Part:
    def __init__(self, all, damp, id):
        self.all, self.damp, self.id = all, damp, id
    def getEvent(self, e):
        d = self.all.dht
        e.version, e.sensor_id, e.type, e.timestamp = 24, self.id, 12 if self.damp else 13, time.ticks_ms()
        if self.damp:
            e.relative_humidity = d.readHumidity()
        else:
            e.temperature = d.readTemperature()
        return True
    def getSensor(self, s):
        new = self.all.type == 22
        s.name, s.version, s.sensor_id, s.type = "DHT" + str(self.all.type), 1, self.id, 12 if self.damp else 13
        s.min_delay = 2000000 if new else 1000000
        if self.damp:
            s.max_value, s.min_value, s.resolution = (100, 0, 0.1) if new else (80, 20, 1)
        else:
            s.max_value, s.min_value, s.resolution = (125, -40, 0.1) if new else (50, 0, 1)
class DHT_Unified:
    def __init__(self, pin, type, count=6, a=-1, b=-1):
        self.dht, self.type = DHT(pin, type), type
        self.t, self.h = Part(self, False, a), Part(self, True, b)
    def begin(self):
        self.dht.begin()
    def temperature(self):
        return self.t
    def humidity(self):
        return self.h
)py", R"h(
#include <DHT.h>
#include <Adafruit_Sensor.h>
struct sensor_t {
  String name;
  int32_t version;
  int32_t sensor_id;
  int32_t type;
  float max_value;
  float min_value;
  float resolution;
  int32_t min_delay;
};
class DHT_Part {
public:
  bool getEvent(sensors_event_t* event);
  void getSensor(sensor_t* sensor);
};
class DHT_Unified {
public:
  DHT_Unified(uint8_t pin, uint8_t type, uint8_t count = 6, int32_t tempSensorId = -1, int32_t humiditySensorId = -1);
  void begin();
  DHT_Part temperature();
  DHT_Part humidity();
};
)h"},

    // ---- Dallas' 1-Wire
    {"OneWire.h", kHere, R"py(
import _wires, _dallas, time
class OneWire:
    def __init__(self, pin=-1):
        if pin >= 0:
            self.begin(pin)
    def begin(self, pin):
        self.pin = pin
        _wires.input(pin, 0)
        self.reset_search()
    def reset(self):
        for k in range(125):
            if _wires.level(self.pin):
                return 1 if _wires.reset(self.pin, 0) else 0
            time.sleep(0.000002)
        _wires.nobody(self.pin)
        return 0  # (somebody holds it down, or the pull-up resistor is missing)
    def write(self, v, power=0):
        _wires.tell(self.pin, bytes((v & 255,)), 0)
    def write_bytes(self, b, n, power=False):
        _wires.tell(self.pin, bytes([v & 255 for v in b[:n]]), 0)
    def read(self):
        return _wires.hear(self.pin, 8, 0)[0]
    def read_bytes(self, b, n):
        r = _wires.hear(self.pin, 8 * n, 0)
        for k in range(n):
            b[k] = r[k]
    def write_bit(self, v):
        _wires.tell(self.pin, bytes((v & 1,)), 0, 1)
    def read_bit(self):
        return _wires.hear(self.pin, 1, 0)
    def select(self, rom):
        _wires.tell(self.pin, b"\x55" + bytes(rom[:8]), 0)
    def skip(self):
        self.write(0xcc)
    def depower(self):
        pass
    def reset_search(self):
        self.finds = _dallas.Search(self.pin, 0)
    def target_search(self, family):
        self.finds = _dallas.Search(self.pin, 0, 0xf0, family)
    def search(self, addr, all=True):
        rom = self.finds.next()
        if rom is None:
            self.reset_search()
            return False
        for k in range(8):
            addr[k] = rom[k]
        return True
    @staticmethod
    def crc8(b, n):
        return _dallas.crc8(b[:n])
)py", R"h(
class OneWire {
public:
  OneWire();
  OneWire(uint8_t pin);
  void begin(uint8_t pin);
  uint8_t reset();
  void select(const uint8_t rom[8]);
  void skip();
  void write(uint8_t v, uint8_t power = 0);
  void write_bytes(const uint8_t* buf, uint16_t count, bool power = false);
  uint8_t read();
  void read_bytes(uint8_t* buf, uint16_t count);
  void write_bit(uint8_t v);
  uint8_t read_bit();
  void depower();
  void reset_search();
  void target_search(uint8_t family_code);
  bool search(uint8_t* newAddr, bool search_mode = true);
  static uint8_t crc8(const uint8_t* addr, uint8_t len);
};
)h"},
    {"DallasTemperature.h", kHere, R"py(
import _dallas, time
class DallasTemperature:
    def __init__(self, wire=None):
        self.wire = wire
        self.waits = True
        self.n = self.some = 0
        self.bits = 9
    def setOneWire(self, wire):
        self.wire = wire
    def search(self):
        if self.wire is None:
            raise RuntimeError("DallasTemperature does not know its wire yet: DallasTemperature sensors(&oneWire), or sensors.setOneWire(&oneWire)")
        return _dallas.Search(self.wire.pin, 0)
    def begin(self):
        self.n = self.some = 0
        self.bits = 9
        finds = self.search()
        while True:
            rom = finds.next()
            if rom is None:
                break
            self.n += 1
            if self.validFamily(rom):
                self.some += 1
                self.bits = max(self.bits, self.getResolution(rom))
    def getDeviceCount(self):
        return self.n
    def getDS18Count(self):
        return self.some
    def validAddress(self, a):
        return _dallas.crc8(a[:7]) == a[7]
    def validFamily(self, a):
        return a[0] in (0x10, 0x22, 0x28, 0x3b, 0x42)
    def getAddress(self, a, index):
        finds = self.search()
        for k in range(index + 1):
            rom = finds.next()
            if rom is None:
                return False
        for k in range(8):
            a[k] = rom[k]
        return True
    def pad(self, a):
        w = self.wire
        if w.reset() == 0:
            return None
        w.select(a)
        w.write(0xbe)
        b = [0] * 9
        w.read_bytes(b, 9)
        return b if w.reset() and any(b) and _dallas.crc8(b[:8]) == b[8] else None
    def isConnected(self, a, b=None):
        return self.pad(a) is not None
    def getResolution(self, a=None):
        if a is None:
            return self.bits
        if a[0] == 0x10:
            return 12
        b = self.pad(a)
        return (b[4] >> 5 & 3) + 9 if b else 0
    def setResolution(self, a, bits=None, alone=False):
        if bits is None:
            self.bits = min(12, max(9, a))
            finds = self.search()
            while True:
                rom = finds.next()
                if rom is None:
                    return
                self.setResolution(rom, self.bits, True)
        bits = min(12, max(9, bits))
        b = self.pad(a)
        if b is None:
            return False
        w = self.wire
        w.reset()
        w.select(a)
        w.write_bytes((0x4e, b[2], b[3], (bits - 9) << 5 | 31), 4)
        w.reset()
        if not alone:
            self.bits = max(self.bits, bits)
        return True
    def setWaitForConversion(self, on):
        self.waits = on
    def getWaitForConversion(self):
        return self.waits
    def setCheckForConversion(self, on):
        pass
    def millisToWaitForConversion(self, bits=None):
        return {9: 94, 10: 188, 11: 375}.get(self.bits if bits is None else bits, 750)
    def isConversionComplete(self):
        return self.wire.read_bit() == 1
    def wait(self, bits):
        end = time.ticks_ms() + self.millisToWaitForConversion(bits)
        while not self.isConversionComplete() and time.ticks_ms() < end:
            time.sleep(0.005)
    def requestTemperatures(self):
        self.wire.reset()
        self.wire.skip()
        self.wire.write(0x44)
        if self.waits:
            self.wait(self.bits)
    def requestTemperaturesByAddress(self, a):
        bits = self.getResolution(a)
        if bits == 0:
            return False
        self.wire.reset()
        self.wire.select(a)
        self.wire.write(0x44)
        if self.waits:
            self.wait(bits)
        return True
    def requestTemperaturesByIndex(self, k):
        a = [0] * 8
        return self.getAddress(a, k) and self.requestTemperaturesByAddress(a)
    def getTemp(self, a):
        b = self.pad(a)
        return -7040 if b is None else _dallas.raw(b) * (64 if a[0] == 0x10 else 8)
    def getTempC(self, a):
        return self.rawToCelsius(self.getTemp(a))
    def getTempF(self, a):
        return self.rawToFahrenheit(self.getTemp(a))
    def getTempCByIndex(self, k):
        a = [0] * 8
        return self.getTempC(a) if self.getAddress(a, k) else -127.0
    def getTempFByIndex(self, k):
        a = [0] * 8
        return self.getTempF(a) if self.getAddress(a, k) else -196.6
    def isParasitePowerMode(self):
        return False
    @staticmethod
    def toFahrenheit(c):
        return c * 1.8 + 32
    @staticmethod
    def toCelsius(f):
        return (f - 32) * 0.555555556
    @staticmethod
    def rawToCelsius(raw):
        return -127.0 if raw <= -7040 else raw * 0.0078125
    @staticmethod
    def rawToFahrenheit(raw):
        return -196.6 if raw <= -7040 else raw * 0.0140625 + 32
)py", R"h(
#include <OneWire.h>
#define DEVICE_DISCONNECTED_C -127
#define DEVICE_DISCONNECTED_F -196.6
#define DEVICE_DISCONNECTED_RAW -7040
typedef uint8_t DeviceAddress[8];
class DallasTemperature {
public:
  DallasTemperature();
  DallasTemperature(OneWire* wire);
  void setOneWire(OneWire* wire);
  void begin();
  uint8_t getDeviceCount();
  uint8_t getDS18Count();
  bool validAddress(const uint8_t* address);
  bool validFamily(const uint8_t* address);
  bool getAddress(uint8_t* address, uint8_t index);
  bool isConnected(const uint8_t* address);
  uint8_t getResolution();
  uint8_t getResolution(const uint8_t* address);
  void setResolution(uint8_t bits);
  bool setResolution(const uint8_t* address, uint8_t bits, bool skipGlobal = false);
  void setWaitForConversion(bool on);
  bool getWaitForConversion();
  void setCheckForConversion(bool on);
  void requestTemperatures();
  bool requestTemperaturesByAddress(const uint8_t* address);
  bool requestTemperaturesByIndex(uint8_t index);
  int32_t getTemp(const uint8_t* address);
  float getTempC(const uint8_t* address);
  float getTempF(const uint8_t* address);
  float getTempCByIndex(uint8_t index);
  float getTempFByIndex(uint8_t index);
  bool isParasitePowerMode();
  bool isConversionComplete();
  uint16_t millisToWaitForConversion(uint8_t bits);
  uint16_t millisToWaitForConversion();
  static float toFahrenheit(float celsius);
  static float toCelsius(float fahrenheit);
  static float rawToCelsius(int32_t raw);
  static float rawToFahrenheit(int32_t raw);
};
)h"},

    // ---- Colour displays
    {"_tft", kHere, R"py(
import _wires, _draw, struct
from _gfx import Adafruit_GFX
from _panel import Panel
from _spi import SPI, fits
from _sketch import BOARD, UNO
# What is drawn on the picture goes to the glass at once.
class Follows:
    def __init__(self, panel):
        self.p, self.c = panel, panel.c
    def turn(self, k):
        pass
    def size(self):
        return self.c.size()
    def pixel(self, *a):
        self.c.pixel(*a)
        self.p.flush()
    def line(self, *a):
        self.c.line(*a)
        self.p.flush()
    def vline(self, *a):
        self.c.vline(*a)
        self.p.flush()
    def hline(self, *a):
        self.c.hline(*a)
        self.p.flush()
    def rect(self, *a):
        self.c.rect(*a)
        self.p.flush()
    def fill(self, *a):
        self.c.fill(*a)
        self.p.flush()
    def ellipse(self, *a):
        self.c.ellipse(*a)
        self.p.flush()
    def poly(self, *a):
        self.c.poly(*a)
        self.p.flush()
    def round(self, *a):
        self.c.round(*a)
        self.p.flush()
    def bitmap(self, *a):
        self.c.bitmap(*a)
        self.p.flush()
    def letters(self, *a):
        r = self.c.letters(*a)
        self.p.flush()
        return r
class Adafruit_ST7735(Adafruit_GFX):
    def __init__(self, a, b, c, d=None, e=None):
        Adafruit_GFX.__init__(self, 128, 160)
        self.bus, self.p, self.hz = SPI, None, 32000000
        if not isinstance(a, int):
            self.bus, self.cs, self.dc, self.rst = a, b, c, d
        elif d is None:
            self.cs, self.dc, self.rst = a, b, c
        else:
            self.bus, self.cs, self.dc, self.rst = None, a, b, e
            self.soft = (d, c)
    def initR(self, tab=0):
        w, h, left, top = (128, 160, 2, 1) if tab == 0 else (128, 128, 2, 3) if tab == 1 or tab == 5 else (80, 160, 24, 0) if tab == 4 else (80, 160, 26, 1) if tab == 6 else (128, 160, 0, 0)
        self.start(w, h, left, top, 0 if tab == 2 or tab == 4 else 8)
    def initB(self):
        self.start(128, 160, 2, 1, 8)
    def start(self, w, h, left, top, blue):
        self.WIDTH, self.HEIGHT, self.blue = w, h, blue
        if self.bus:
            self.bus.begin()
            raw = self.bus.wires()
            raw._set(fits(self.hz), 0, False)
        else:
            raw = _wires.spi(self.soft[0], self.soft[1], -1, -1, 400000 if UNO else 4000000, 0)
        self.p = p = Panel(raw, self.cs if self.cs >= 0 else None, self.dc, w, h, left, top)
        if self.rst is not None and self.rst >= 0:
            p.reset(self.rst)
        p.begin(0xc0 | blue)
        self.c = Follows(p)
        self.setRotation(0)
        p.c.watch()
    def panel(self):
        if self.p is None:
            raise RuntimeError("tft.initR(INITR_BLACKTAB) is missing: it wakes the display up")
        return self.p
    def setRotation(self, k):
        self.turned = k & 3
        self.panel().turn(self.turned, (0xc0, 0xa0, 0, 0x60)[self.turned] | self.blue)
    def setSPISpeed(self, hz):
        self.hz = hz
        if self.p and self.bus:
            self.bus.wires()._set(fits(hz))
    def invertDisplay(self, on):
        self.panel().say(0x21 if on else 0x20)
    def enableDisplay(self, on):
        self.panel().say(0x29 if on else 0x28)
    def enableSleep(self, on):
        self.panel().say(0x10 if on else 0x11)
    def sendCommand(self, c, data=None, n=0):
        self.panel().say(c, bytes(data[:n]) if n else None)
    def color565(self, r, g, b):
        return (r & 0xf8) << 8 | (g & 0xfc) << 3 | b >> 3
    def writePixel(self, x, y, c):
        self.c.pixel(x, y, c)
    writeFillRect, writeFastHLine, writeFastVLine = Adafruit_GFX.fillRect, Adafruit_GFX.drawFastHLine, Adafruit_GFX.drawFastVLine
    def drawRGBBitmap(self, x, y, b, w, h):
        if w > 0 and h > 0:
            self.panel().c.blit(_draw.canvas(bytearray(packed(b, w * h)), w, h, 8), x, y)
            self.p.flush()
    # Dots one after the other into a part of the picture. The display only listens between startWrite() and endWrite().
    def startWrite(self):
        self.panel().pick(0)
        self.p.held = True
    def endWrite(self):
        self.panel().held = False
        self.p.pick(1)
    def hears(self):
        return self.panel().held or self.p.cs is None
    def setAddrWindow(self, x, y, w, h):
        if self.hears() and w > 0 and h > 0:
            self.p.part(x, y, w, h)
    def writePixels(self, b, n, block=True, high=False):
        if self.hears() and n > 0:
            self.p.pour(packed(b, n, high))
    def writeColor(self, c, n):
        if self.hears() and n > 0:
            self.p.pour(bytes((c >> 8 & 255, c & 255)) * n)
    def pushColor(self, c):
        self.startWrite()
        self.writeColor(c, 1)
        self.endWrite()
def packed(b, n, swapped=False):
    return struct.pack(("<%dH" if swapped else ">%dH") % n, *[c & 65535 for c in b[:n]])
)py", nullptr},
    {"Adafruit_ST7735.h", kHere, "from _tft import Adafruit_ST7735\n", R"h(
#include <Adafruit_GFX.h>
#include <SPI.h>
#define INITR_GREENTAB 0x00
#define INITR_REDTAB 0x01
#define INITR_BLACKTAB 0x02
#define INITR_18GREENTAB INITR_GREENTAB
#define INITR_18REDTAB INITR_REDTAB
#define INITR_18BLACKTAB INITR_BLACKTAB
#define INITR_144GREENTAB 0x01
#define INITR_MINI160x80 0x04
#define INITR_HALLOWING 0x05
#define INITR_MINI160x80_PLUGIN 0x06
#define ST77XX_BLACK 0x0000
#define ST77XX_WHITE 0xFFFF
#define ST77XX_RED 0xF800
#define ST77XX_GREEN 0x07E0
#define ST77XX_BLUE 0x001F
#define ST77XX_CYAN 0x07FF
#define ST77XX_MAGENTA 0xF81F
#define ST77XX_YELLOW 0xFFE0
#define ST77XX_ORANGE 0xFC00
#define ST7735_BLACK 0x0000
#define ST7735_WHITE 0xFFFF
#define ST7735_RED 0xF800
#define ST7735_GREEN 0x07E0
#define ST7735_BLUE 0x001F
#define ST7735_CYAN 0x07FF
#define ST7735_MAGENTA 0xF81F
#define ST7735_YELLOW 0xFFE0
#define ST7735_ORANGE 0xFC00
class Adafruit_ST7735 : public Adafruit_GFX {
public:
  Adafruit_ST7735(int8_t cs, int8_t dc, int8_t rst);
  Adafruit_ST7735(int8_t cs, int8_t dc, int8_t mosi, int8_t sclk, int8_t rst);
  Adafruit_ST7735(SPIClass* spi, int8_t cs, int8_t dc, int8_t rst);
  void initR(uint8_t options = INITR_GREENTAB);
  void initB();
  void setSPISpeed(uint32_t hertz);
  void invertDisplay(bool on);
  void enableDisplay(bool on);
  void enableSleep(bool on);
  void sendCommand(uint8_t command);
  void sendCommand(uint8_t command, const uint8_t* data, uint8_t n);
  uint16_t color565(uint8_t r, uint8_t g, uint8_t b);
  void writePixel(int16_t x, int16_t y, uint16_t color);
  void writeFillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color);
  void writeFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color);
  void writeFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color);
  void setAddrWindow(uint16_t x, uint16_t y, uint16_t w, uint16_t h);
  void writePixels(const uint16_t* colors, uint32_t n, bool block = true, bool bigEndian = false);
  void writeColor(uint16_t color, uint32_t n);
  void pushColor(uint16_t color);
};
)h"},
    {"Adafruit_ST77xx.h", kHere, "from _tft import Adafruit_ST7735\n", "#include <Adafruit_ST7735.h>\n"},

    // ---- Rows of LEDs
    {"LedControl.h", kHere, R"py(
import _wires
from _sketch import BOARD, UNO
DIGITS = b"\x7e\x30\x6d\x79\x33\x5b\x5f\x70\x7f\x7b\x77\x1f\x0d\x3d\x4f\x47"
LETTERS = {44: 0x80, 45: 1, 46: 0x80, 65: 0x77, 66: 0x1f, 67: 0x0d, 68: 0x3d, 69: 0x4f, 70: 0x47, 72: 0x37, 76: 0x0e, 80: 0x67, 95: 8}
class LedControl:
    def __init__(self, data, clk, cs, n=1):
        self.n = n if 0 < n <= 8 else 8
        # (It moves every bit with three digitalWrite().)
        self.raw = _wires.spi(clk, data, -1, cs, 95000 if UNO else 1500000, 0, 0.00001 if UNO else 0.000001)
        self.rows = [[0] * 8 for k in range(self.n)]
        for k in range(self.n):
            self.say(k, 15, 0)
            self.setScanLimit(k, 7)
            self.say(k, 9, 0)
            self.clearDisplay(k)
            self.shutdown(k, True)
    def say(self, k, c, v):
        b = bytearray(2 * self.n)
        p = 2 * (self.n - 1 - k)
        b[p], b[p + 1] = c, v & 255
        self.raw._send(b)
    def getDeviceCount(self):
        return self.n
    def shutdown(self, k, off):
        if 0 <= k < self.n:
            self.say(k, 12, 0 if off else 1)
    def setScanLimit(self, k, n):
        if 0 <= k < self.n and 0 <= n < 8:
            self.say(k, 11, n)
    def setIntensity(self, k, n):
        if 0 <= k < self.n and 0 <= n < 16:
            self.say(k, 10, n)
    def clearDisplay(self, k):
        if 0 <= k < self.n:
            for r in range(8):
                self.setRow(k, r, 0)
    def setLed(self, k, row, column, on):
        if 0 <= k < self.n and 0 <= row < 8 and 0 <= column < 8:
            v = self.rows[k][row]
            self.setRow(k, row, v | 128 >> column if on else v & ~(128 >> column))
    def setRow(self, k, row, v):
        if 0 <= k < self.n and 0 <= row < 8:
            self.rows[k][row] = v & 255
            self.say(k, row + 1, v)
    def setColumn(self, k, column, v):
        if 0 <= k < self.n and 0 <= column < 8:
            for r in range(8):
                self.setLed(k, r, column, v >> (7 - r) & 1)
    def setDigit(self, k, digit, v, dot):
        if 0 <= digit < 8 and 0 <= v < 16:
            self.setRow(k, digit, DIGITS[v] | (128 if dot else 0))
    def setChar(self, k, digit, c, dot):
        if isinstance(c, str):
            c = ord(c)
        c &= 255
        v = DIGITS[c] if c < 16 else DIGITS[c - 48] if 48 <= c < 58 else LETTERS.get(c - 32 if 97 <= c <= 122 else c, 0)
        if 0 <= digit < 8:
            self.setRow(k, digit, v | (128 if dot else 0))
)py", R"h(
class LedControl {
public:
  LedControl(int dataPin, int clkPin, int csPin, int numDevices = 1);
  int getDeviceCount();
  void shutdown(int addr, bool status);
  void setScanLimit(int addr, int limit);
  void setIntensity(int addr, int intensity);
  void clearDisplay(int addr);
  void setLed(int addr, int row, int col, boolean state);
  void setRow(int addr, int row, byte value);
  void setColumn(int addr, int col, byte value);
  void setDigit(int addr, int digit, byte value, boolean dp);
  void setChar(int addr, int digit, char value, boolean dp);
};
)h"},
    {"_squares", kHere, R"py(
import _draw, _wires
from _sketch import UNO
from _spi import SPI
# A row of LED squares, each with a MAX7219. The one that DIN leads to is the right one, so what is sent first gets to the left.
class Row:
    def __init__(self, a, b, c, d):  # (CS, how many) or (SPI, CS, how many) or (data, clock, CS, how many)
        if not isinstance(a, int):
            self.bus, self.cs, self.n = a, b, c or 1
        elif c is None:
            self.bus, self.cs, self.n = SPI, a, b
        else:
            self.bus, self.cs, self.n = None, c, d
            self.soft = (b, a)
        self.raw = None
        self.wide = 8 * self.n
        self.b = bytearray(self.wide)
        self.c = _draw.canvas(self.b, self.wide, 8, 3)
        self.reverse = False
    def begin(self):
        if self.bus:
            self.bus.begin()
            self.raw = self.bus.wires()
            self.raw._set(8000000, 0, False)
        else:
            self.raw = _wires.spi(self.soft[0], self.soft[1], -1, -1, 95000 if UNO else 1500000, 0)
        _wires.output(self.cs, 1)
        for c, v in ((15, 0), (11, 7), (9, 0), (10, 7), (12, 1)):
            self.all(c, v)
        self.c.fill(0)
        self.show()
        return True
    def send(self, b):
        if self.raw is None:
            raise RuntimeError("begin() is missing: it wakes the display up")
        _wires.output(self.cs, 0)
        self.raw._send(b)
        _wires.output(self.cs, 1)
    def all(self, c, v):
        self.send(bytes((c, v & 255)) * self.n)
    def some(self, first, last, c, v):  # the others are told to do nothing
        b = b""
        for k in range(self.n - 1, -1, -1):
            b += bytes((c, v & 255)) if first <= k <= last else b"\0\0"
        self.send(b)
    def show(self, rows=(0, 1, 2, 3, 4, 5, 6, 7)):
        for y in rows:
            row = bytearray()
            for v in self.b[y * self.n:(y + 1) * self.n]:
                row.append(y + 1)
                row.append(v ^ 255 if self.reverse else v)
            self.send(row)
# A letter in columns, the lowest bit at the top. It is as wide as it is.
def letter(k):
    one = bytearray(6)
    _draw.canvas(one, 6, 8, 0).letters(chr(k), 0, 0, 1)
    if k == 32:
        return bytearray(2)
    while len(one) > 1 and one[-1] == 0:
        one.pop()
    while len(one) > 1 and one[0] == 0:
        one.pop(0)
    return one
)py", nullptr},
    {"MD_MAX72xx.h", kHere, R"py(
from _squares import Row, letter
# Column 0 is the one on the right, row 0 the one at the top; square 0 is the one that DIN leads to.
class MD_MAX72XX:
    def __init__(self, kind, a, b=1, c=None, d=1):
        self.r = Row(a, b, c, d)
        self.now, self.round = True, False
        self.come = self.go = None
    def begin(self):
        return self.r.begin()
    def setModuleType(self, kind):
        pass
    def getDeviceCount(self):
        return self.r.n
    def getColumnCount(self):
        return self.r.wide
    def setShiftDataInCallback(self, f):
        self.come = f
    def setShiftDataOutCallback(self, f):
        self.go = f
    # Which squares are meant: all of them, one, or some
    def which(self, a):
        return (0, self.r.n - 1) if not a else (a[0], a[-1])
    def fresh(self, rows=(0, 1, 2, 3, 4, 5, 6, 7)):
        if self.now:
            self.r.show(rows)
    def control(self, *a):
        first, last = self.which(a[:-2])
        what, v = a[-2], a[-1]
        if what == 10:
            self.now = v != 0
            self.fresh()
        elif what == 11:
            self.round = v != 0
        elif 0 <= what <= 4 and 0 <= first <= last < self.r.n:
            self.r.some(first, last, (12, 11, 10, 15, 9)[what], (0 if v else 1, min(v, 7), min(v, 15), 1 if v else 0, 255 if v else 0)[what])
        else:
            return False
        return True
    def wraparound(self, on):
        self.round = on != 0
    def update(self, on=None):
        if on is None:
            self.r.show()
        else:
            self.control(10, on)
    def clear(self, *a):
        first, last = self.which(a)
        if not 0 <= first <= last < self.r.n:
            return False
        for k in range(first, last + 1):
            for y in range(8):
                self.r.b[(y + 1) * self.r.n - 1 - k] = 0
        self.fresh()
        return True
    def place(self, r, c):
        x = self.r.wide - 1 - c
        return r * self.r.n + x // 8, 0x80 >> x % 8
    def setPoint(self, r, c, on):
        if not (0 <= r < 8 and 0 <= c < self.r.wide):
            return False
        k, m = self.place(r, c)
        self.r.b[k] = self.r.b[k] | m if on else self.r.b[k] & (255 - m)
        self.fresh((r,))
        return True
    def getPoint(self, r, c):
        if not (0 <= r < 8 and 0 <= c < self.r.wide):
            return False
        k, m = self.place(r, c)
        return self.r.b[k] & m != 0
    def setRow(self, *a):
        first, last = self.which(a[:-2])
        r, v = a[-2], a[-1]
        if not (0 <= r < 8 and 0 <= first <= last < self.r.n):
            return False
        for k in range(first, last + 1):
            self.r.b[(r + 1) * self.r.n - 1 - k] = v & 255
        self.fresh((r,))
        return True
    def getRow(self, k, r):
        return self.r.b[(r + 1) * self.r.n - 1 - k] if 0 <= r < 8 and 0 <= k < self.r.n else 0
    def put(self, c, v):
        if not 0 <= c < self.r.wide:
            return False
        for y in range(8):
            k, m = self.place(y, c)
            self.r.b[k] = self.r.b[k] | m if v >> y & 1 else self.r.b[k] & (255 - m)
        return True
    def setColumn(self, *a):
        done = self.put(a[-2] if len(a) == 2 else 8 * a[0] + a[1], a[-1])
        if done:
            self.fresh()
        return done
    def getColumn(self, *a):
        c = a[0] if len(a) == 1 else 8 * a[0] + a[1]
        if not 0 <= c < self.r.wide:
            return 0
        v = 0
        for y in range(8):
            k, m = self.place(y, c)
            if self.r.b[k] & m:
                v |= 1 << y
        return v
    def setBuffer(self, c, n, all):
        if not 0 <= c < self.r.wide:
            return False
        for i in range(n):
            self.put(c - i, all[i])
        self.fresh()
        return True
    def getBuffer(self, c, n, all):
        if not 0 <= c < self.r.wide:
            return False
        for i in range(n):
            all[i] = self.getColumn(c - i) if c >= i else 0
        return True
    def transform(self, *a):
        first, last = self.which(a[:-1])
        how = a[-1]
        if not 0 <= first <= last < self.r.n:
            return False
        lo, hi = 8 * first, 8 * last + 7
        if how < 2:  # one column to the left or to the right
            old = [self.getColumn(c) for c in range(lo, hi + 1)]
            out = old[-1] if how == 0 else old[0]
            if self.go:
                self.go(last if how == 0 else first, how, out)
            new = self.come(first if how == 0 else last, how) if self.come else out if self.round else 0
            old = [new] + old[:-1] if how == 0 else old[1:] + [new]
            for i, v in enumerate(old):
                self.put(lo + i, v)
        else:
            for k in range(first, last + 1):
                rows = [self.getRow(k, y) for y in range(8)]
                if how == 2:
                    rows = rows[1:] + [rows[0] if self.round else 0]
                elif how == 3:
                    rows = [rows[7] if self.round else 0] + rows[:7]
                elif how == 4:
                    rows = [sum([(v >> i & 1) << 7 - i for i in range(8)]) for v in rows]
                elif how == 5:
                    rows.reverse()
                elif how == 6:  # clockwise: what was at the left is at the top then
                    rows = [sum([(rows[i] >> 7 - y & 1) << i for i in range(8)]) for y in range(8)]
                else:
                    rows = [v ^ 255 for v in rows]
                for y in range(8):
                    self.r.b[(y + 1) * self.r.n - 1 - k] = rows[y]
        self.fresh()
        return True
    def setFont(self, f):
        return f is None
    def getMaxFontWidth(self):
        return 5
    def getFontHeight(self):
        return 8
    def getChar(self, c, n, all):
        one = letter(c)
        for i in range(min(n, len(one))):
            all[i] = one[i]
        return min(n, len(one))
    def setChar(self, c, what):
        one = letter(what)
        for i, v in enumerate(one):
            self.put(c - i, v)
        self.fresh()
        return len(one)
)py", R"h(
#include <SPI.h>
#define ROW_SIZE 8
#define COL_SIZE 8
#define MAX_INTENSITY 0xf
#define MAX_SCANLIMIT 7
class MD_MAX72XX {
public:
  enum moduleType_t { GENERIC_HW, FC16_HW, PAROLA_HW, ICSTATION_HW };
  enum controlRequest_t { SHUTDOWN = 0, SCANLIMIT = 1, INTENSITY = 2, TEST = 3, DECODE = 4, UPDATE = 10, WRAPAROUND = 11 };
  enum controlValue_t { OFF = 0, ON = 1 };
  enum transformType_t { TSL, TSR, TSU, TSD, TFLR, TFUD, TRC, TINV };
  MD_MAX72XX(moduleType_t mod, uint8_t csPin, uint8_t numDevices = 1);
  MD_MAX72XX(moduleType_t mod, uint8_t dataPin, uint8_t clkPin, uint8_t csPin, uint8_t numDevices = 1);
  MD_MAX72XX(moduleType_t mod, SPIClass& spi, uint8_t csPin, uint8_t numDevices = 1);
  bool begin();
  void setModuleType(moduleType_t mod);
  uint8_t getDeviceCount();
  uint16_t getColumnCount();
  void setShiftDataInCallback(uint8_t (*cb)(uint8_t dev, transformType_t t));
  void setShiftDataOutCallback(void (*cb)(uint8_t dev, transformType_t t, uint8_t colData));
  bool control(controlRequest_t mode, int value);
  bool control(uint8_t dev, controlRequest_t mode, int value);
  bool control(uint8_t startDev, uint8_t endDev, controlRequest_t mode, int value);
  void wraparound(controlValue_t mode);
  void update();
  void update(controlValue_t mode);
  bool clear();
  bool clear(uint8_t buf);
  bool clear(uint8_t startDev, uint8_t endDev);
  bool getPoint(uint8_t r, uint16_t c);
  bool setPoint(uint8_t r, uint16_t c, bool state);
  uint8_t getRow(uint8_t buf, uint8_t r);
  bool setRow(uint8_t r, uint8_t value);
  bool setRow(uint8_t buf, uint8_t r, uint8_t value);
  bool setRow(uint8_t startDev, uint8_t endDev, uint8_t r, uint8_t value);
  uint8_t getColumn(uint16_t c);
  uint8_t getColumn(uint8_t buf, uint8_t c);
  bool setColumn(uint16_t c, uint8_t value);
  bool setColumn(uint8_t buf, uint8_t c, uint8_t value);
  bool getBuffer(uint16_t col, uint8_t size, uint8_t* pd);
  bool setBuffer(uint16_t col, uint8_t size, const uint8_t* pd);
  bool transform(transformType_t ttype);
  bool transform(uint8_t buf, transformType_t ttype);
  bool transform(uint8_t startDev, uint8_t endDev, transformType_t ttype);
  uint8_t getMaxFontWidth();
  uint8_t getFontHeight();
  uint8_t getChar(uint16_t c, uint8_t size, uint8_t* buf);
  uint8_t setChar(uint16_t col, uint16_t c);
};
)h"},
    {"MD_Parola.h", kHere, R"py(
import time
from _sketch import Print
from _squares import Row, letter
# Text on a row of LED squares, with an empty column between two letters.
KINDS = (0, 1, 2, 3, 4, 5)  # none, there at once, up, down, to the left, to the right
class MD_Parola(Print):
    def __init__(self, kind, a, b=1, c=None, d=1):
        self.r = Row(a, b, c, d)
        self.wide, self.c = self.r.wide, self.r.c
        self.where, self.speed, self.pause, self.come, self.go = 1, 10, 0, 1, 0
        self.words = b""
        self.space = 1
        self.step = self.due = 0
        self.stage = 3  # 0 comes, 1 stands, 2 goes, 3 is over
    def begin(self, zones=1):
        return self.r.begin()
    # The text in columns, the lowest bit at the top
    def columns(self, words):
        r = bytearray()
        for k in words:
            r += letter(k) + bytes(self.space)
        return r[:len(r) - self.space] if r else r
    def draw(self, dx, dy):
        self.c.fill(0)
        for i, v in enumerate(self.now):
            x = self.at + dx + i
            if v and 0 <= x < self.wide:
                for y in range(8):
                    if v >> y & 1:
                        self.c.pixel(x, y + dy, 1)
        self.r.show()
    def prepare(self, words):
        self.now = self.columns(words)
        free = self.wide - len(self.now)
        self.at = 0 if self.where == 0 else (free + 1) // 2 if self.where == 1 else free
    def send(self, b):
        self.prepare(b.replace(b"\r\n", b""))
        self.stage = 3
        self.draw(0, 0)
        return len(b)
    def displayClear(self):
        self.c.fill(0)
        self.r.show()
    def displayText(self, words, where, speed, pause, come, go=0):
        self.where, self.speed, self.pause, self.come, self.go = where, speed, pause, come, go
        self.setTextBuffer(words)
        self.displayReset()
    def displayScroll(self, words, where, how, speed):
        self.displayText(words, where, speed, 0, how, how)
    # (The text stays with the sketch, which may write another one there: it is read anew each time.)
    def displayReset(self):
        words = bytearray()
        for k in self.words:
            if not k:
                break
            words.append(k & 255)
        self.prepare(words)
        self.step = self.stage = 0
        self.due = time.ticks_ms()
    # How far an effect has to go, and where the text then is
    def way(self, how, coming):
        w, n = self.wide, len(self.now)
        if how == 4:
            return w - self.at if coming else self.at + n
        if how == 5:
            return self.at + n if coming else w - self.at
        return 8 if how in (2, 3) else 0
    def put(self, how, left, coming):
        if how == 4:
            self.draw(left if coming else -left, 0)
        elif how == 5:
            self.draw(-left if coming else left, 0)
        elif how in (2, 3):
            down = left if (how == 2) == coming else -left
            self.draw(0, down)
        else:
            self.draw(0, 0)
    def displayAnimate(self):
        if self.stage == 3:
            return True
        if time.ticks_ms() < self.due:
            return False
        self.due += self.speed
        if self.stage == 0:
            end = self.way(self.come, True)
            if self.come:
                self.put(self.come, end - self.step, True)
            self.step += 1
            if self.step > end:
                self.stage, self.step = 1, 0
                self.due += self.pause
        elif self.stage == 1:
            self.stage = 2 if self.go else 3
        else:
            self.step += 1
            self.put(self.go, self.step, False)
            if self.step >= self.way(self.go, False):
                self.stage = 3
        return self.stage == 3
    def getZoneStatus(self, z):
        return self.stage == 3
    def setTextBuffer(self, words):
        self.words = words
    def setTextEffect(self, come, go):
        self.come, self.go = come, go
    def setTextAlignment(self, where):
        self.where = where
    def getTextAlignment(self):
        return self.where
    def setSpeed(self, ms):
        self.speed = ms
    def getSpeed(self):
        return self.speed
    def setPause(self, ms):
        self.pause = ms
    def getPause(self):
        return self.pause
    def setIntensity(self, k):
        self.r.all(10, min(15, k))
    def setInvert(self, on):
        self.r.reverse = on
    def getInvert(self):
        return self.r.reverse
    def setCharSpacing(self, n):
        self.space = n
    def displayShutdown(self, off):
        self.r.all(12, 0 if off else 1)
    def getTextColumns(self, words):
        return len(self.columns(words.encode() if isinstance(words, str) else bytes(words)))
)py", R"h(
#include <Print.h>
#include <MD_MAX72xx.h>
enum textPosition_t { PA_LEFT, PA_CENTER, PA_RIGHT };
enum textEffect_t { PA_NO_EFFECT, PA_PRINT, PA_SCROLL_UP, PA_SCROLL_DOWN, PA_SCROLL_LEFT, PA_SCROLL_RIGHT };
class MD_Parola : public Print {
public:
  MD_Parola(int kind, uint8_t csPin, uint8_t numDevices = 1);
  MD_Parola(int kind, uint8_t dataPin, uint8_t clkPin, uint8_t csPin, uint8_t numDevices);
  MD_Parola(int kind, SPIClass& spi, uint8_t csPin, uint8_t numDevices = 1);
  bool begin();
  bool displayAnimate();
  void displayClear();
  void displayReset();
  void displayShutdown(bool off);
  void displayScroll(char* text, textPosition_t align, textEffect_t effect, uint16_t speed);
  void displayText(char* text, textPosition_t align, uint16_t speed, uint16_t pause, textEffect_t effectIn, textEffect_t effectOut = PA_NO_EFFECT);
  bool getZoneStatus(uint8_t zone);
  void setTextBuffer(char* text);
  void setTextEffect(textEffect_t effectIn, textEffect_t effectOut);
  void setTextAlignment(textPosition_t align);
  textPosition_t getTextAlignment();
  void setSpeed(uint16_t ms);
  uint16_t getSpeed();
  void setPause(uint16_t ms);
  uint16_t getPause();
  void setIntensity(uint8_t level);
  void setInvert(bool on);
  bool getInvert();
  void setCharSpacing(uint8_t n);
  uint16_t getTextColumns(const char* text);
};
)h"},
    {"TM1637Display.h", kHere, R"py(
from _segments import Digits, DIGITS
class TM1637Display:
    def __init__(self, clk, dio, bitDelay=100):
        self.d = Digits(clk, dio, bitDelay)
        self.d.light = 0x80  # (dark, until setBrightness() is called)
    def setBrightness(self, b, on=True):
        self.d.light = 0x80 | b & 7 | (8 if on else 0)
    def setSegments(self, all, n=4, at=0):
        self.d.show(at, bytes([v & 255 for v in all[:n]]))
    def clear(self):
        self.setSegments((0, 0, 0, 0))
    def encodeDigit(self, v):
        return DIGITS[v & 15]
    def number(self, base, num, minus, dots, zeros, n, at):
        s = [0] * n
        if num == 0 and not zeros:
            s[n - 1] = DIGITS[0]
        else:
            for i in range(n - 1, -1, -1):
                d = num % base
                s[i] = 0 if num == 0 and not zeros else DIGITS[d]
                if num == 0 and minus:
                    s[i] = 0x40
                    minus = False
                num //= base
        for i in range(min(4, n)):
            s[i] |= dots << i & 0x80
        self.setSegments(s, n, at)
    def showNumberDec(self, num, zeros=False, n=4, at=0):
        self.number(10, abs(num), num < 0, 0, zeros, n, at)
    def showNumberDecEx(self, num, dots=0, zeros=False, n=4, at=0):
        self.number(10, abs(num), num < 0, dots, zeros, n, at)
    def showNumberHexEx(self, num, dots=0, zeros=False, n=4, at=0):
        self.number(16, num, False, dots, zeros, n, at)
)py", R"h(
#define SEG_A 0b00000001
#define SEG_B 0b00000010
#define SEG_C 0b00000100
#define SEG_D 0b00001000
#define SEG_E 0b00010000
#define SEG_F 0b00100000
#define SEG_G 0b01000000
#define SEG_DP 0b10000000
class TM1637Display {
public:
  TM1637Display(uint8_t pinClk, uint8_t pinDIO, unsigned int bitDelay = 100);
  void setBrightness(uint8_t brightness, bool on = true);
  void setSegments(const uint8_t segments[], uint8_t length = 4, uint8_t pos = 0);
  void clear();
  void showNumberDec(int num, bool leading_zero = false, uint8_t length = 4, uint8_t pos = 0);
  void showNumberDecEx(int num, uint8_t dots = 0, bool leading_zero = false, uint8_t length = 4, uint8_t pos = 0);
  void showNumberHexEx(uint16_t num, uint8_t dots = 0, bool leading_zero = false, uint8_t length = 4, uint8_t pos = 0);
  uint8_t encodeDigit(uint8_t digit);
};
)h"},

    // ---- GPS
    {"_gps", kHere, R"py(
import math, time
class Item:
    x = 0
    got = 0
    fine = fresh = False
    def put(self, x):
        self.x, self.got, self.fine, self.fresh = x, time.ticks_ms(), True, True
    def isValid(self):
        return self.fine
    def isUpdated(self):
        return self.fresh
    def age(self):
        return time.ticks_ms() - self.got if self.fine else 0xffffffff
    def value(self):
        self.fresh = False
        return self.x
class Location(Item):
    x = (0.0, 0.0)
    def lat(self):
        return self.value()[0]
    def lng(self):
        return self.value()[1]
class Date(Item):
    def year(self):
        return self.value() % 100 + 2000
    def month(self):
        return self.value() // 100 % 100
    def day(self):
        return self.value() // 10000
class Time(Item):
    def hour(self):
        return self.value() // 1000000
    def minute(self):
        return self.value() // 10000 % 100
    def second(self):
        return self.value() // 100 % 100
    def centisecond(self):
        return self.value() % 100
class Speed(Item):
    def knots(self):
        return self.value() / 100
    def mph(self):
        return self.value() * 0.0115077945
    def mps(self):
        return self.value() * 0.00514444444
    def kmph(self):
        return self.value() * 0.01852
class Course(Item):
    def deg(self):
        return self.value() / 100
class Altitude(Item):
    def meters(self):
        return self.value() / 100
    def miles(self):
        return self.value() * 0.00000621371192
    def kilometers(self):
        return self.value() * 0.00001
    def feet(self):
        return self.value() * 0.032808399
class HDOP(Item):
    def hdop(self):
        return self.value() / 100
class TinyGPSCustom(Item):
    x = ""
    def __init__(self, gps=None, name="", term=0):
        if gps:
            self.begin(gps, name, term)
    def begin(self, gps, name, term):
        self.name, self.term = name, term
        gps.more.append(self)
def hundredths(s):
    k = -1 if s[:1] == "-" else 1
    whole, dot, rest = s.lstrip("-").partition(".")
    return k * (int(whole or 0) * 100 + int((rest + "00")[:2]))
def degrees(s, way):
    whole, dot, rest = s.partition(".")
    v = int(whole or 0) // 100 + (int(whole or 0) % 100 + float("0." + (rest or "0"))) / 60
    return -v if way in ("S", "W") else v
class TinyGPSPlus:
    def __init__(self):
        self.location, self.date, self.time, self.speed, self.course, self.altitude, self.satellites, self.hdop = Location(), Date(), Time(), Speed(), Course(), Altitude(), Item(), HDOP()
        self.more = []
        self.line = None
        self.chars = self.fixes = self.bad = self.good = 0
    def encode(self, c):
        self.chars += 1
        if c == 36:
            self.line = ""
        elif self.line is not None:
            if c == 13 or c == 10:
                s, self.line = self.line, None
                return self.sentence(s)
            if len(self.line) < 120:
                self.line += chr(c & 127)
        return False
    def sentence(self, s):
        s, star, told = s.partition("*")
        k = 0
        for b in s.encode():
            k ^= b
        if not star or told.upper() != "%02X" % k:
            if star:
                self.bad += 1
            return False
        self.good += 1
        f = s.split(",")
        name = f[0]
        known = False
        if name in ("GPRMC", "GNRMC") and len(f) > 9:
            known = True
            fix = f[2] == "A"
            self.fixes += fix
            if f[9]:
                self.date.put(int(f[9]))
            if f[1]:
                self.time.put(hundredths(f[1]))
            if fix:
                self.location.put((degrees(f[3], f[4]), degrees(f[5], f[6])))
                self.speed.put(hundredths(f[7]))
                self.course.put(hundredths(f[8]))
        elif name in ("GPGGA", "GNGGA") and len(f) > 9:
            known = True
            fix = f[6] > "0"
            self.fixes += fix
            if f[1]:
                self.time.put(hundredths(f[1]))
            if fix:
                self.location.put((degrees(f[2], f[3]), degrees(f[4], f[5])))
                self.altitude.put(hundredths(f[9]))
            self.satellites.put(int(f[7] or 0))
            self.hdop.put(hundredths(f[8]))
        for m in self.more:
            if m.name == name and m.term < len(f):
                m.put(f[m.term])
                known = True
        return known
    def charsProcessed(self):
        return self.chars
    def sentencesWithFix(self):
        return self.fixes
    def failedChecksum(self):
        return self.bad
    def passedChecksum(self):
        return self.good
    @staticmethod
    def distanceBetween(a, b, c, d):
        k = math.radians(b - d)
        a, c = math.radians(a), math.radians(c)
        p = math.cos(a) * math.sin(c) - math.sin(a) * math.cos(c) * math.cos(k)
        q = math.cos(c) * math.sin(k)
        return math.atan2(math.sqrt(p * p + q * q), math.sin(a) * math.sin(c) + math.cos(a) * math.cos(c) * math.cos(k)) * 6371009
    @staticmethod
    def courseTo(a, b, c, d):
        k = math.radians(d - b)
        a, c = math.radians(a), math.radians(c)
        return math.degrees(math.atan2(math.sin(k) * math.cos(c), math.cos(a) * math.sin(c) - math.sin(a) * math.cos(c) * math.cos(k))) % 360
    @staticmethod
    def cardinal(course):
        return ("N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE", "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW")[int((course + 11.25) / 22.5) % 16]
)py", nullptr},
    {"TinyGPS++.h", kHere, R"py(
from _gps import TinyGPSPlus, TinyGPSCustom, Item as TinyGPSItem, Item as TinyGPSInteger, Location as TinyGPSLocation, Date as TinyGPSDate, Time as TinyGPSTime
from _gps import Speed as TinyGPSSpeed, Course as TinyGPSCourse, Altitude as TinyGPSAltitude, HDOP as TinyGPSHDOP
)py", R"h(
#define _GPS_MPH_PER_KNOT 1.15077945
#define _GPS_KMPH_PER_KNOT 1.852
class TinyGPSItem {
public:
  bool isValid();
  bool isUpdated();
  uint32_t age();
};
class TinyGPSLocation : public TinyGPSItem {
public:
  double lat();
  double lng();
};
class TinyGPSDate : public TinyGPSItem {
public:
  uint32_t value();
  uint16_t year();
  uint8_t month();
  uint8_t day();
};
class TinyGPSTime : public TinyGPSItem {
public:
  uint32_t value();
  uint8_t hour();
  uint8_t minute();
  uint8_t second();
  uint8_t centisecond();
};
class TinyGPSInteger : public TinyGPSItem {
public:
  uint32_t value();
};
class TinyGPSSpeed : public TinyGPSItem {
public:
  int32_t value();
  double knots();
  double mph();
  double mps();
  double kmph();
};
class TinyGPSCourse : public TinyGPSItem {
public:
  int32_t value();
  double deg();
};
class TinyGPSAltitude : public TinyGPSItem {
public:
  int32_t value();
  double meters();
  double miles();
  double kilometers();
  double feet();
};
class TinyGPSHDOP : public TinyGPSItem {
public:
  int32_t value();
  double hdop();
};
class TinyGPSPlus {
public:
  TinyGPSPlus();
  TinyGPSLocation location;
  TinyGPSDate date;
  TinyGPSTime time;
  TinyGPSSpeed speed;
  TinyGPSCourse course;
  TinyGPSAltitude altitude;
  TinyGPSInteger satellites;
  TinyGPSHDOP hdop;
  bool encode(char c);
  uint32_t charsProcessed();
  uint32_t sentencesWithFix();
  uint32_t failedChecksum();
  uint32_t passedChecksum();
  static double distanceBetween(double lat1, double long1, double lat2, double long2);
  static double courseTo(double lat1, double long1, double lat2, double long2);
  static const char* cardinal(double course);
};
class TinyGPSCustom : public TinyGPSItem {
public:
  TinyGPSCustom(TinyGPSPlus& gps, const char* sentenceName, int termNumber);
  const char* value();
};
)h"},
    {"TinyGPSPlus.h", kHere, "from _gps import TinyGPSPlus, TinyGPSCustom\n", "#include <TinyGPS++.h>\n"},
};

}  // namespace

const std::vector<Book>& wireBooks() { return kBooks; }

}  // namespace ckt
