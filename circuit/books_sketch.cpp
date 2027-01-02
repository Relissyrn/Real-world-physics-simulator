// =============================================================================
//  circuit/books_sketch.cpp  -  the libraries of Arduino sketches
// =============================================================================
//  Each has a header, which is what the program's #include brings: C++ that only
//  says which classes, functions and constants there are (sketch.cpp reads it). What
//  they do stands in the text, in Python, mostly on the same cores as those of the
//  other computers (books_chips.cpp). A method that takes (...) prints: it is given
//  what is to be printed as a text. A pointer to a number is a list with one element.
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int kHere = Book::Sketch;

const std::vector<Book> kBooks = {
    // ---- What can be printed to and read from
    {"_sketch", kHere, R"py(
import time, _wires
BOARD = _wires.board()
UNO = BOARD == "UNO" or BOARD == "NANO"
class Print:
    def write(self, x, n=-1):
        if isinstance(x, str):
            b = x.encode()
        elif isinstance(x, int):
            b = bytes((x & 255,))
        else:
            if n >= 0:
                x = x[:n]
            try:
                b = bytes(x)
            except ValueError:  # (char can be below 0)
                b = bytes([v & 255 for v in x])
        return self.send(b if n < 0 else b[:n])
    def print(self, s):
        return self.send(s.encode())
    def println(self, s):
        return self.send(s.encode() + b"\r\n")
    def printf(self, s):
        return self.send(s.encode())
    def flush(self):
        pass
class Stream(Print):
    patience = 1000
    def setTimeout(self, ms):
        self.patience = ms
    def getTimeout(self):
        return self.patience
    def next(self, take=True):
        end = time.ticks_ms() + self.patience
        while not self.available():
            if time.ticks_ms() >= end:
                return -1
            time.sleep(0.0001)
        return self.read() if take else self.peek()
    def readBytesUntil(self, stop, buffer, n):
        k = 0
        while k < n:
            b = self.next()
            if b < 0 or b == stop:
                break
            buffer[k] = b
            k += 1
        return k
    def readBytes(self, buffer, n):
        return self.readBytesUntil(-1, buffer, n)
    def readStringUntil(self, stop):
        all = bytearray()
        while True:
            b = self.next()
            if b < 0 or b == stop:
                return _wires.text(all)
            all.append(b)
    def readString(self):
        return self.readStringUntil(-1)
    def number(self, dots):
        while True:
            b = self.next(False)
            if b < 0:
                return "0"
            if b == 45 or 48 <= b <= 57 or dots and b == 46:
                break
            self.read()
        s = ""
        while b == 45 and s == "" or 48 <= b <= 57 or dots and b == 46 and "." not in s:
            s += chr(self.read())
            b = self.next(False)
        return s if s not in ("", "-", ".", "-.") else "0"
    def parseInt(self):
        return int(self.number(False))
    def parseFloat(self):
        return float(self.number(True))
    def find(self, what):
        what = what.encode()
        seen = b""
        while True:
            b = self.next()
            if b < 0:
                return False
            seen = (seen + bytes((b,)))[-len(what):]
            if seen == what:
                return True
)py", nullptr},
    {"Print.h", kHere, R"py(
from _sketch import Print
)py", R"h(
class Print {
public:
  size_t write(uint8_t c);
  size_t write(const char* text);
  size_t write(const char* text, size_t n);
  size_t write(const uint8_t* bytes, size_t n);
  size_t print(...);
  size_t println(...);
#if !defined(__AVR__)
  size_t printf(...);
#endif
  void flush();
};
)h"},
    {"Stream.h", kHere, R"py(
from _sketch import Stream
)py", R"h(
#include <Print.h>
class Stream : public Print {
public:
  int available();
  int read();
  int peek();
  void setTimeout(unsigned long ms);
  unsigned long getTimeout();
  size_t readBytes(char* buffer, size_t n);
  size_t readBytes(uint8_t* buffer, size_t n);
  size_t readBytesUntil(char stop, char* buffer, size_t n);
  size_t readBytesUntil(char stop, uint8_t* buffer, size_t n);
  String readString();
  String readStringUntil(char stop);
  long parseInt();
  float parseFloat();
  bool find(const char* text);
};
)h"},

    // ---- I2C
    {"_wire", kHere, R"py(
import _wires
from _sketch import Stream, BOARD, UNO
ROOM = 32 if UNO else 128 if BOARD == "ESP32" else 256
ESP = BOARD == "ESP32"
PINS = ((21, 22), (-1, -1)) if BOARD == "ESP32" else ((4, 5), (26, 27)) if BOARD == "PICO" else ((18, 19), (18, 19))
class TwoWire(Stream):
    def __init__(self, bus=0):
        self.raw = None
        self.port = None      # where others call this board, if they do (targets.cpp)
        self.bus = bus & 1
        self.sda, self.scl = PINS[bus & 1]
        self.hz = 100000
        self.wait = 0 if UNO else 0.05
        self.to = 0
        self.out = bytearray()
        self.got = b""
        self.at = 0
        self.late = False
        self.sending = False  # between beginTransmission() and endTransmission()
        self.taken = self.asked = None
    def begin(self, a=-1, b=-1, c=0, d=None):
        me = -1
        if d is not None:       # an ESP32's begin(address, SDA, SCL, hertz)
            me, a, b, c = a & 127, b, c, d
        elif a >= 0 and b < 0:  # begin(address)
            me, a = a & 127, -1
        if a >= 0 and b >= 0:
            self.sda, self.scl = a, b
        if c > 0:
            self.setClock(c)
        if self.sda < 0:
            raise RuntimeError("Wire1 has no pins of its own here: Wire1.begin(SDA, SCL)")
        if not UNO and (me >= 0 or self.port is not None):
            # Here a board either calls others or is called: whatever it has begun as, it stays.
            if me >= 0 and self.raw is None and self.port is None:
                self.port = _wires.target(self.bus, self.sda, self.scl, me, ROOM, self._came, self._wanted if ESP else self.asked)
            return me >= 0 and self.port is not None
        if me >= 0:
            self.port = _wires.target(self.bus, self.sda, self.scl, me, ROOM, self._came, self.asked)
        if self.raw is None:
            self.raw = _wires.i2c(_wires.SKETCH, self.sda, self.scl, self.speed(), self.wait, True)
        return True
    def end(self):
        if self.port is not None:
            self.port._close()
        if self.raw or self.port is not None:
            _wires.input(self.sda, 0)
            _wires.input(self.scl, 0)
        self.raw = self.port = None
    def onReceive(self, fn):
        self.taken = fn
    def onRequest(self, fn):
        self.asked = fn
        if self.port is not None and not ESP:
            self.port._asks(fn)  # (whoever reads makes it run, with nothing in between)
    def slaveWrite(self, x, n=-1):  # an ESP32: this lies ready for whoever reads next
        if self.port is None:
            return 0
        if isinstance(x, str):
            x = x.encode()
        if n >= 0:
            x = x[:n]
        try:
            return self.port._load(bytes(x))
        except ValueError:
            return self.port._load(bytes([v & 255 for v in x]))
    def _came(self, data):  # a message for this board is complete
        if self.taken is None:
            if data:
                self.port._note(16)
            return
        if UNO and self.at < len(self.got):
            self.port._note(1)
            return  # (an Uno: what has not been read to its end stands in the way of the next)
        self.got, self.at = data, 0
        self.taken(len(data))
        if BOARD == "PICO":
            self.got = b""  # (what the function has not read is gone)
    def _wanted(self):  # an ESP32: somebody has just read from this board, and what is written now lies ready for the next time
        if self.asked is None:
            return
        self.out = bytearray()
        self.asked()
        if self.out:
            self.port._load(bytes(self.out))
            self.out = bytearray()
    def write(self, x, n=-1):
        if self.port is None or self.sending or ESP:
            return Stream.write(self, x, n)
        return self.port._send(x, n, self.wait)  # an answer for whoever reads from this board
    def setPins(self, sda, scl):
        self.sda, self.scl = sda, scl
        return True
    def setSDA(self, pin):
        self.sda = pin
        return True
    def setSCL(self, pin):
        self.scl = pin
        return True
    def wires(self):
        if self.raw is None:
            raise RuntimeError("Wire.begin() is missing: before it nobody drives the I2C pins")
        return self.raw
    def speed(self):
        # (An Uno divides its 16 MHz by 16 + 2 n, and n has only 8 bits.)
        return 16000000 / (16 + 2 * ((16000000 // self.hz - 16) // 2 & 255)) if UNO else self.hz
    def setClock(self, hz):
        self.hz = max(1, hz)
        if self.raw:
            self.raw._hertz(self.speed())
        return True
    def getClock(self):
        return self.hz
    def setWireTimeout(self, us=25000, again=False):
        self.wait = us / 1000000
        if self.raw:
            self.raw._patience(self.wait)
    def getWireTimeoutFlag(self):
        return self.late
    def clearWireTimeoutFlag(self):
        self.late = False
    def setTimeOut(self, ms):
        self.setWireTimeout(ms * 1000)
    def beginTransmission(self, address):
        self.to = address & 127
        self.out = bytearray()
        self.sending = True
    def send(self, b):
        if self.port is not None and not self.sending and not ESP:
            return self.port._send(b, -1, self.wait)
        n = min(len(b), ROOM - len(self.out))
        self.out += b[:n]
        return n
    def endTransmission(self, stop=True):
        self.sending = False
        if self.raw is None and self.port is not None:
            return 4  # (it is there to be called, and calls nobody)
        r = self.wires()._put(self.to, bytes(self.out), stop)
        self.out = bytearray()
        if r == 5:
            self.late = True
        return r
    def requestFrom(self, address, n, stop=True):
        if self.raw is None and self.port is not None:
            return 0
        self.got = self.wires()._get(address & 127, min(n, ROOM), stop)
        self.at = 0
        return len(self.got)
    def available(self):
        return len(self.got) - self.at
    def read(self):
        if self.at >= len(self.got):
            return -1
        self.at += 1
        return self.got[self.at - 1]
    def peek(self):
        return self.got[self.at] if self.at < len(self.got) else -1
    def next(self, take=True):
        return self.read() if take else self.peek()
Wire = TwoWire(0)
Wire1 = TwoWire(1)
)py", nullptr},
    {"Wire.h", kHere, R"py(
from _wire import TwoWire, Wire, Wire1
)py", R"h(
#include <Stream.h>
class TwoWire : public Stream {
public:
  TwoWire(uint8_t bus = 0);
  bool begin();
  bool begin(int address);
  void end();
  void setClock(uint32_t hertz);
  void onReceive(void (*fn)(int));
  void onRequest(void (*fn)());
#if defined(ESP32)
  bool begin(uint8_t address, int sda, int scl, uint32_t hertz);
  size_t slaveWrite(const uint8_t* data, size_t n);
#endif
#if defined(__AVR__)
  void setWireTimeout(uint32_t us = 25000, bool reset = false);
  bool getWireTimeoutFlag();
  void clearWireTimeoutFlag();
#else
  bool begin(int sda, int scl, uint32_t hertz = 0);
  bool setPins(int sda, int scl);
  bool setSDA(int pin);
  bool setSCL(int pin);
  uint32_t getClock();
  void setTimeOut(uint16_t ms);
#endif
  void beginTransmission(uint8_t address);
  uint8_t endTransmission(bool stop = true);
  uint8_t requestFrom(uint8_t address, size_t n, bool stop = true);
};
extern TwoWire Wire;
#if !defined(__AVR__)
extern TwoWire Wire1;
#endif
)h"},

    // ---- Pictures
    {"_gfx", kHere, R"py(
import _draw
from _sketch import Print
# The letters behind the 127 ones of ASCII, as the PCs of 1981 had them
MORE = "ÇüéâäàåçêëèïîìÄÅÉæÆôöòûùÿÖÜ¢£¥₧ƒáíóúñÑªº¿⌐¬½¼¡«»░▒▓│┤╡╢╖╕╣║╗╝╜╛┐└┴┬├─┼╞╟╚╔╩╦╠═╬╧╨╤╥╙╘╒╓╫╪┘┌█▄▌▐▀αßΓπΣσµτΦΘΩδ∞φε∩≡±≥≤⌠⌡÷≈°∙·√ⁿ²■ "
class Missing:
    def __getattr__(self, name):
        raise RuntimeError("begin() is missing, or has failed: there is no memory for the picture yet")
class Adafruit_GFX(Print):
    def __init__(self, w, h):
        self.WIDTH, self.HEIGHT = w, h
        self.c = Missing()
        self.x = self.y = 0
        self.ink = self.under = 65535
        self.sx = self.sy = 1
        self.wrap = True
        self.turned = 0
        self.right = False
    def picture(self, buffer, format, stride, inverts=False):
        self.c = _draw.canvas(buffer, self.WIDTH, self.HEIGHT, format, stride, inverts)
        self.c.turn(self.turned)
    def width(self):
        return self.HEIGHT if self.turned & 1 else self.WIDTH
    def height(self):
        return self.WIDTH if self.turned & 1 else self.HEIGHT
    def setRotation(self, k):
        self.turned = k & 3
        if not isinstance(self.c, Missing):
            self.c.turn(self.turned)
    def getRotation(self):
        return self.turned
    def drawPixel(self, x, y, c):
        self.c.pixel(x, y, c)
    def drawLine(self, a, b, x, y, c):
        self.c.line(a, b, x, y, c)
    def drawFastVLine(self, x, y, h, c):
        self.c.vline(x, y, h, c)
    def drawFastHLine(self, x, y, w, c):
        self.c.hline(x, y, w, c)
    def drawRect(self, x, y, w, h, c):
        self.c.rect(x, y, w, h, c)
    def fillRect(self, x, y, w, h, c):
        self.c.rect(x, y, w, h, c, True)
    def fillScreen(self, c):
        self.c.fill(c)
    def drawCircle(self, x, y, r, c):
        self.c.ellipse(x, y, r, r, c)
    def fillCircle(self, x, y, r, c):
        self.c.ellipse(x, y, r, r, c, True)
    def drawEllipse(self, x, y, a, b, c):
        self.c.ellipse(x, y, a, b, c)
    def fillEllipse(self, x, y, a, b, c):
        self.c.ellipse(x, y, a, b, c, True)
    def drawTriangle(self, a, b, d, e, f, g, c):
        self.c.poly(0, 0, (a, b, d, e, f, g), c)
    def fillTriangle(self, a, b, d, e, f, g, c):
        self.c.poly(0, 0, (a, b, d, e, f, g), c, True, 2)
    def drawRoundRect(self, x, y, w, h, r, c):
        self.c.round(x, y, w, h, r, c)
    def fillRoundRect(self, x, y, w, h, r, c):
        self.c.round(x, y, w, h, r, c, True)
    def drawBitmap(self, x, y, b, w, h, c, under=-1):
        self.c.bitmap(x, y, bytes(b), w, h, c, under)
    def drawXBitmap(self, x, y, b, w, h, c):
        self.c.bitmap(x, y, bytes(b), w, h, c, -1, True)
    def drawRGBBitmap(self, x, y, b, w, h):
        for j in range(h):
            for i in range(w):
                self.c.pixel(x + i, y + j, b[j * w + i])
    def letters(self, b):
        s = ""
        for k in b:
            if k > 127:
                if k > 175 and not self.right:
                    k += 1  # (the library's first version forgot one of them)
                s += MORE[k - 128] if k < 256 else " "
            else:
                s += chr(k)
        return s
    def drawChar(self, x, y, k, c, under, sx, sy=0):
        self.c.letters(self.letters((k,)), x, y, c, -1 if c == under else under, sx, sy or sx)
    def send(self, b):
        self.x, self.y = self.c.letters(self.letters(b), self.x, self.y, self.ink, -1 if self.ink == self.under else self.under, self.sx, self.sy, 0, self.wrap)
        return len(b)
    def getTextBounds(self, s, x, y, x1, y1, w, h):
        at = x
        lines = 1
        wide = 0
        room = self.width()
        for k in s.encode():
            if k == 13:
                continue
            if k == 10 or self.wrap and at + 6 * self.sx > room:
                at = 0
                lines += 1
                if k == 10:
                    continue
            at += 6 * self.sx
            wide = max(wide, at - (x if lines == 1 else 0))
        x1[0], y1[0] = x if lines == 1 else 0, y
        w[0], h[0] = wide, 8 * self.sy * lines if wide else 0
    def setCursor(self, x, y):
        self.x, self.y = x, y
    def getCursorX(self):
        return self.x
    def getCursorY(self):
        return self.y
    def setTextColor(self, c, under=None):
        self.ink = c
        self.under = c if under is None else under
    def setTextSize(self, x, y=0):
        self.sx = max(1, x)
        self.sy = max(1, y or x)
    def setTextWrap(self, on):
        self.wrap = on
    def cp437(self, on=True):
        self.right = on
    def startWrite(self):
        pass
    def endWrite(self):
        pass
)py", nullptr},
    {"Adafruit_GFX.h", kHere, R"py(
import _draw
from _gfx import Adafruit_GFX
class GFXcanvas1(Adafruit_GFX):
    def __init__(self, w, h):
        Adafruit_GFX.__init__(self, w, h)
        self.memory = bytearray((w + 7) // 8 * h)
        self.picture(self.memory, 3, (w + 7) // 8 * 8)
    def getBuffer(self):
        return self.memory
    def getPixel(self, x, y):
        return self.c.pixel(x, y) != 0
class GFXcanvas16(Adafruit_GFX):
    def __init__(self, w, h):
        Adafruit_GFX.__init__(self, w, h)
        self.memory = [0] * (w * h)
    def getBuffer(self):
        return self.memory
)py", R"h(
#include <Print.h>
class Adafruit_GFX : public Print {
public:
  Adafruit_GFX(int16_t w, int16_t h);
  void drawPixel(int16_t x, int16_t y, uint16_t color);
  void drawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t color);
  void drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color);
  void drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color);
  void drawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color);
  void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color);
  void fillScreen(uint16_t color);
  void drawCircle(int16_t x, int16_t y, int16_t r, uint16_t color);
  void fillCircle(int16_t x, int16_t y, int16_t r, uint16_t color);
  void drawEllipse(int16_t x, int16_t y, int16_t rw, int16_t rh, uint16_t color);
  void fillEllipse(int16_t x, int16_t y, int16_t rw, int16_t rh, uint16_t color);
  void drawTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint16_t color);
  void fillTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint16_t color);
  void drawRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t color);
  void fillRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t color);
  void drawBitmap(int16_t x, int16_t y, const uint8_t bitmap[], int16_t w, int16_t h, uint16_t color);
  void drawBitmap(int16_t x, int16_t y, const uint8_t bitmap[], int16_t w, int16_t h, uint16_t color, uint16_t bg);
  void drawXBitmap(int16_t x, int16_t y, const uint8_t bitmap[], int16_t w, int16_t h, uint16_t color);
  void drawRGBBitmap(int16_t x, int16_t y, const uint16_t bitmap[], int16_t w, int16_t h);
  void drawChar(int16_t x, int16_t y, uint8_t c, uint16_t color, uint16_t bg, uint8_t size);
  void drawChar(int16_t x, int16_t y, uint8_t c, uint16_t color, uint16_t bg, uint8_t sx, uint8_t sy);
  void getTextBounds(const char* text, int16_t x, int16_t y, int16_t* x1, int16_t* y1, uint16_t* w, uint16_t* h);
  void setCursor(int16_t x, int16_t y);
  int16_t getCursorX();
  int16_t getCursorY();
  void setTextColor(uint16_t color);
  void setTextColor(uint16_t color, uint16_t bg);
  void setTextSize(uint8_t size);
  void setTextSize(uint8_t sx, uint8_t sy);
  void setTextWrap(bool on);
  void cp437(bool on = true);
  void setRotation(uint8_t r);
  uint8_t getRotation();
  int16_t width();
  int16_t height();
  void startWrite();
  void endWrite();
};
class GFXcanvas1 : public Adafruit_GFX {
public:
  GFXcanvas1(uint16_t w, uint16_t h);
  uint8_t* getBuffer();
  bool getPixel(int16_t x, int16_t y);
};
)h"},
    {"Adafruit_SSD1306.h", kHere, R"py(
from _gfx import Adafruit_GFX
from _ssd1306 import start
from _sketch import UNO
class Adafruit_SSD1306(Adafruit_GFX):
    def __init__(self, w, h, wire, reset=-1, during=400000, after=100000):
        Adafruit_GFX.__init__(self, w, h)
        self.wire = wire
        self.during, self.after = during, after
        self.address = 0
        self.memory = None
    def quick(self, on):
        self.wire.setClock(self.during if on else self.after)
    def commands(self, *all):
        self.wire.wires()._put(self.address, b"\x00" + bytes(all), True)
    def begin(self, vcs=2, address=0, reset=True, begins=True):
        if self.memory is None:
            self.memory = bytearray(self.WIDTH * ((self.HEIGHT + 7) // 8))
            self.picture(self.memory, 0, self.WIDTH, True)
        self.address = address or (0x3c if self.HEIGHT == 32 else 0x3d)
        if begins:
            self.wire.begin()
        self.quick(True)
        s = start(self.WIDTH, self.HEIGHT, vcs == 1)
        for k in range(0, len(s), 8):
            self.commands(*s[k:k + 8])
        self.quick(False)
        return True
    def clearDisplay(self):
        self.c.fill(0)
    def display(self):
        self.c.size()
        self.quick(True)
        self.commands(0x22, 0, 0xff, 0x21, 0)
        self.commands(self.WIDTH - 1)
        w = self.wire.wires()
        n = 31 if UNO else 127
        for k in range(0, len(self.memory), n):
            w._put(self.address, b"@" + self.memory[k:k + n], True)
        self.quick(False)
    def one(self, *all):
        self.quick(True)
        self.commands(*all)
        self.quick(False)
    def ssd1306_command(self, c):
        self.one(c)
    def invertDisplay(self, on):
        self.one(0xa7 if on else 0xa6)
    def dim(self, on):
        self.one(0x81, 0 if on else 0xcf)
    def startscrollright(self, a, b):
        self.one(0x26, 0, a, 0, b, 0, 0xff, 0x2f)
    def startscrollleft(self, a, b):
        self.one(0x27, 0, a, 0, b, 0, 0xff, 0x2f)
    def startscrolldiagright(self, a, b):
        self.one(0xa3, 0, self.HEIGHT, 0x29, 0, a, 0, b, 1, 0x2f)
    def startscrolldiagleft(self, a, b):
        self.one(0xa3, 0, self.HEIGHT, 0x2a, 0, a, 0, b, 1, 0x2f)
    def stopscroll(self):
        self.one(0x2e)
    def getPixel(self, x, y):
        return self.c.pixel(x, y) != 0
    def getBuffer(self):
        return self.memory
)py", R"h(
#include <Adafruit_GFX.h>
#include <Wire.h>
#define SSD1306_BLACK 0
#define SSD1306_WHITE 1
#define SSD1306_INVERSE 2
#define BLACK 0
#define WHITE 1
#define INVERSE 2
#define SSD1306_EXTERNALVCC 1
#define SSD1306_SWITCHCAPVCC 2
#define SSD1306_DISPLAYON 0xAF
#define SSD1306_DISPLAYOFF 0xAE
#define SSD1306_SETCONTRAST 0x81
#define SSD1306_LCDWIDTH 128
#define SSD1306_LCDHEIGHT 64
class Adafruit_SSD1306 : public Adafruit_GFX {
public:
  Adafruit_SSD1306(uint8_t w, uint8_t h, TwoWire* wire = &Wire, int8_t reset = -1, uint32_t clkDuring = 400000, uint32_t clkAfter = 100000);
  bool begin(uint8_t vcs = 2, uint8_t address = 0, bool reset = true, bool periphBegin = true);
  void display();
  void clearDisplay();
  void invertDisplay(bool on);
  void dim(bool on);
  void startscrollright(uint8_t start, uint8_t stop);
  void startscrollleft(uint8_t start, uint8_t stop);
  void startscrolldiagright(uint8_t start, uint8_t stop);
  void startscrolldiagleft(uint8_t start, uint8_t stop);
  void stopscroll();
  void ssd1306_command(uint8_t c);
  bool getPixel(int16_t x, int16_t y);
  uint8_t* getBuffer();
};
)h"},
    {"LiquidCrystal_I2C.h", kHere, R"py(
from _sketch import Print
from _lcd import Chip
from _wire import Wire
class LiquidCrystal_I2C(Print):
    def __init__(self, address, cols, rows):
        self.address, self.cols, self.rows = address, cols, rows
        self.chip = None
        self.light = 0
    def begin(self, cols=0, rows=0, size=0):
        self.cols, self.rows = cols or self.cols, rows or self.rows
        Wire.begin()
        self.chip = Chip(Wire.wires(), self.address, self.cols, self.rows, 0.00005)
        self.chip.light = self.light
        self.chip.begin()
    def init(self):
        self.begin()
    def lcd(self):
        if self.chip is None:
            raise RuntimeError("lcd.init() is missing: the display has not been set up yet")
        return self.chip
    def send(self, b):
        c = self.lcd()
        for k in b:
            c.write(k)
        return len(b)
    def printstr(self, s):
        self.print(s)
    def clear(self):
        self.lcd().clear()
    def home(self):
        self.lcd().home()
    def setCursor(self, col, row):
        self.lcd().move(col, min(row, self.rows - 1))
    def display(self):
        self.lcd().show(4, True)
    def noDisplay(self):
        self.lcd().show(4, False)
    def cursor(self):
        self.lcd().show(2, True)
    def noCursor(self):
        self.lcd().show(2, False)
    def blink(self):
        self.lcd().show(1, True)
    def noBlink(self):
        self.lcd().show(1, False)
    def scrollDisplayLeft(self):
        self.lcd().command(0x18)
    def scrollDisplayRight(self):
        self.lcd().command(0x1c)
    def leftToRight(self):
        self.lcd().enter(2, True)
    def rightToLeft(self):
        self.lcd().enter(2, False)
    def autoscroll(self):
        self.lcd().enter(1, True)
    def noAutoscroll(self):
        self.lcd().enter(1, False)
    def backlight(self):
        self.light = 8
        self.lcd().lamp(True)
    def noBacklight(self):
        self.light = 0
        self.lcd().lamp(False)
    def setBacklight(self, on):
        self.backlight() if on else self.noBacklight()
    def createChar(self, n, rows):
        self.lcd().letter(n, [r & 255 for r in rows[:8]])
    def command(self, c):
        self.lcd().command(c)
)py", R"h(
#include <Wire.h>
class LiquidCrystal_I2C : public Print {
public:
  LiquidCrystal_I2C(uint8_t address, uint8_t cols, uint8_t rows);
  void begin(uint8_t cols, uint8_t rows, uint8_t charsize = 0);
  void begin();
  void init();
  void clear();
  void home();
  void setCursor(uint8_t col, uint8_t row);
  void display();
  void noDisplay();
  void cursor();
  void noCursor();
  void blink();
  void noBlink();
  void scrollDisplayLeft();
  void scrollDisplayRight();
  void leftToRight();
  void rightToLeft();
  void autoscroll();
  void noAutoscroll();
  void backlight();
  void noBacklight();
  void setBacklight(uint8_t on);
  void createChar(uint8_t n, uint8_t* rows);
  void createChar(uint8_t n, char* rows);
  void createChar(uint8_t n, int* rows);
  void printstr(const char* text);
  void command(uint8_t c);
};
)h"},

    // ---- Sensors
    {"Adafruit_Sensor.h", kHere, R"py(
)py", R"h(
#include <Print.h>
#define SENSORS_GRAVITY_EARTH (9.80665F)
#define SENSORS_GRAVITY_MOON (1.6F)
#define SENSORS_GRAVITY_SUN (275.0F)
#define SENSORS_GRAVITY_STANDARD (9.80665F)
#define SENSORS_PRESSURE_SEALEVELHPA (1013.25F)
#define SENSORS_DPS_TO_RADS (0.017453293F)
#define SENSORS_RADS_TO_DPS (57.29577793F)
struct sensors_vec_t {
  float x, y, z;
  int8_t status;
  float roll, pitch, heading;
};
struct sensors_event_t {
  int32_t version;
  int32_t sensor_id;
  int32_t type;
  int32_t reserved0;
  int32_t timestamp;
  sensors_vec_t acceleration;
  sensors_vec_t magnetic;
  sensors_vec_t orientation;
  sensors_vec_t gyro;
  float temperature;
  float distance;
  float light;
  float pressure;
  float relative_humidity;
  float current;
  float voltage;
};
)h"},
    {"Adafruit_BME280.h", kHere, R"py(
import math, time
from _bme280 import Chip
from _wire import Wire
class Adafruit_BME280:
    plan = (3, 5, 5, 5, 0, 0)
    fix = 0.0
    chip = None
    def begin(self, address=0x77, wire=None):
        wire = wire or Wire
        wire.begin()
        self.chip = c = Chip(wire.wires(), address)
        self.kind = c.id()
        if self.kind != 0x60:
            return False
        c.put(0xe0, 0xb6)
        time.sleep(0.01)
        while c.byte(0xf3) & 1:
            time.sleep(0.01)
        c.load()
        self.setSampling()
        time.sleep(0.1)
        return True
    def setSampling(self, *plan):
        self.plan = plan + Adafruit_BME280.plan[len(plan):]
        mode, t, p, h, f, s = self.plan
        self.sensor().setup(t, p, h, mode, f, s)
    def sensor(self):
        if self.chip is None:
            raise RuntimeError("bme.begin(...) is missing: the sensor has not been set up yet")
        return self.chip
    def takeForcedMeasurement(self):
        mode, t, p, h, f, s = self.plan
        return mode == 1 and self.sensor().force(t, p, h)
    def readTemperature(self):
        c = self.sensor()
        return c.celsius(c.raw()[0]) / 100 + self.fix if self.plan[1] else math.nan
    def readPressure(self):
        c = self.sensor()
        if not self.plan[2]:
            return math.nan
        t, p, h = c.raw()
        c.celsius(t)
        return c.pascal(p) / 256
    def readHumidity(self):
        c = self.sensor()
        if not self.plan[3]:
            return math.nan
        t, p, h = c.raw()
        c.celsius(t)
        return c.percent(h) / 1024
    def readAltitude(self, sea):
        return 44330.0 * (1.0 - (self.readPressure() / 100 / sea) ** 0.1903)
    def seaLevelForAltitude(self, height, air):
        return air / (1.0 - height / 44330.0) ** 5.255
    def sensorID(self):
        return self.kind if self.chip else 0
    def getTemperatureCompensation(self):
        return self.fix
    def setTemperatureCompensation(self, x):
        self.fix = x
)py", R"h(
#include <Wire.h>
#include <Adafruit_Sensor.h>
#define BME280_ADDRESS (0x77)
#define BME280_ADDRESS_ALTERNATE (0x76)
class Adafruit_BME280 {
public:
  enum sensor_sampling { SAMPLING_NONE = 0, SAMPLING_X1 = 1, SAMPLING_X2 = 2, SAMPLING_X4 = 3, SAMPLING_X8 = 4, SAMPLING_X16 = 5 };
  enum sensor_mode { MODE_SLEEP = 0, MODE_FORCED = 1, MODE_NORMAL = 3 };
  enum sensor_filter { FILTER_OFF = 0, FILTER_X2 = 1, FILTER_X4 = 2, FILTER_X8 = 3, FILTER_X16 = 4 };
  enum standby_duration { STANDBY_MS_0_5 = 0, STANDBY_MS_10 = 6, STANDBY_MS_20 = 7, STANDBY_MS_62_5 = 1, STANDBY_MS_125 = 2, STANDBY_MS_250 = 3, STANDBY_MS_500 = 4, STANDBY_MS_1000 = 5 };
  Adafruit_BME280();
  bool begin(uint8_t address = 0x77, TwoWire* wire = &Wire);
  void setSampling(sensor_mode mode = MODE_NORMAL, sensor_sampling temp = SAMPLING_X16, sensor_sampling press = SAMPLING_X16, sensor_sampling hum = SAMPLING_X16, sensor_filter filter = FILTER_OFF, standby_duration duration = STANDBY_MS_0_5);
  bool takeForcedMeasurement();
  float readTemperature();
  float readPressure();
  float readHumidity();
  float readAltitude(float seaLevel);
  float seaLevelForAltitude(float altitude, float pressure);
  uint32_t sensorID();
  float getTemperatureCompensation();
  void setTemperatureCompensation(float degrees);
};
)h"},
    {"_motion", kHere, R"py(
import time
from _mpu6050 import Chip
from _wire import Wire
class Sensor:
    chip = None
    def sensor(self):
        if self.chip is None:
            raise RuntimeError("begin() is missing: the sensor has not been set up yet")
        return self.chip
)py", nullptr},
    {"Adafruit_MPU6050.h", kHere, R"py(
import time
from _motion import Sensor, Chip, Wire
class Adafruit_MPU6050(Sensor):
    def begin(self, address=0x68, wire=None, id=0):
        wire = wire or Wire
        wire.begin()
        self.chip = c = Chip(wire.wires(), address)
        if c.id() != 0x68:
            return False
        c.reset()
        c.put(0x68, 7)
        time.sleep(0.1)
        c.put(0x19, 0)
        self.setFilterBandwidth(0)
        self.setGyroRange(1)
        self.setAccelerometerRange(0)
        c.put(0x6b, 1)
        time.sleep(0.1)
        return True
    def getEvent(self, a, g, t):
        x, y, z, w, u, v, r = self.sensor().all()
        now = time.ticks_ms()
        k = 9.80665 / (16384 >> self.getAccelerometerRange())
        a.version, a.type, a.timestamp = 24, 1, now
        a.acceleration.x, a.acceleration.y, a.acceleration.z = x * k, y * k, z * k
        k = 0.017453293 / (131, 65.5, 32.8, 16.4)[self.getGyroRange()]
        g.version, g.type, g.timestamp = 24, 4, now
        g.gyro.x, g.gyro.y, g.gyro.z = u * k, v * k, r * k
        t.version, t.type, t.timestamp = 24, 13, now
        t.temperature = w / 340 + 36.53
        return True
    def getAccelerometerRange(self):
        return self.sensor().field(0x1c, 3, 3)
    def setAccelerometerRange(self, k):
        self.sensor().field(0x1c, 3, 3, k)
    def getGyroRange(self):
        return self.sensor().field(0x1b, 3, 3)
    def setGyroRange(self, k):
        self.sensor().field(0x1b, 3, 3, k)
    def getFilterBandwidth(self):
        return self.sensor().field(0x1a, 0, 7)
    def setFilterBandwidth(self, k):
        self.sensor().field(0x1a, 0, 7, k)
    def getSampleRateDivisor(self):
        return self.sensor().byte(0x19)
    def setSampleRateDivisor(self, k):
        self.sensor().put(0x19, k)
    def enableSleep(self, on):
        self.sensor().field(0x6b, 6, 1, on)
        return True
    def reset(self):
        self.sensor().reset()
)py", R"h(
#include <Wire.h>
#include <Adafruit_Sensor.h>
#define MPU6050_I2CADDR_DEFAULT 0x68
enum mpu6050_accel_range_t { MPU6050_RANGE_2_G, MPU6050_RANGE_4_G, MPU6050_RANGE_8_G, MPU6050_RANGE_16_G };
enum mpu6050_gyro_range_t { MPU6050_RANGE_250_DEG, MPU6050_RANGE_500_DEG, MPU6050_RANGE_1000_DEG, MPU6050_RANGE_2000_DEG };
enum mpu6050_bandwidth_t { MPU6050_BAND_260_HZ, MPU6050_BAND_184_HZ, MPU6050_BAND_94_HZ, MPU6050_BAND_44_HZ, MPU6050_BAND_21_HZ, MPU6050_BAND_10_HZ, MPU6050_BAND_5_HZ };
class Adafruit_MPU6050 {
public:
  Adafruit_MPU6050();
  bool begin(uint8_t address = 0x68, TwoWire* wire = &Wire, int32_t id = 0);
  bool getEvent(sensors_event_t* accel, sensors_event_t* gyro, sensors_event_t* temp);
  mpu6050_accel_range_t getAccelerometerRange();
  void setAccelerometerRange(mpu6050_accel_range_t range);
  mpu6050_gyro_range_t getGyroRange();
  void setGyroRange(mpu6050_gyro_range_t range);
  mpu6050_bandwidth_t getFilterBandwidth();
  void setFilterBandwidth(mpu6050_bandwidth_t width);
  uint8_t getSampleRateDivisor();
  void setSampleRateDivisor(uint8_t n);
  bool enableSleep(bool on);
  void reset();
};
)h"},
    {"_tilt", kHere, R"py(
import math, time
from _motion import Sensor, Chip, Wire
# Tilt from what pulls and what turns, as MPU6050_light and MPU6050_tockn work it out
class Tilt(Sensor):
    def __init__(self, wire, accel=0.02, gyro=0.98):
        self.wire = wire
        self.address = 0x68
        self.own, self.trust = gyro, accel
        self.go = [0.0, 0.0, 0.0]
        self.ao = [0.0, 0.0, 0.0]
        self.a = [0.0, 0.0, 0.0]
        self.g = [0.0, 0.0, 0.0]
        self.angle = [0.0, 0.0, 0.0]
        self.degrees = 0.0
        self.last = 0
        self.upsideDownMounting = False
        self.kg, self.ka = 65.5, 16384
    def connect(self, gyro, accel):
        self.chip = c = Chip(self.wire.wires(), self.address)
        r = c.put(0x6b, 1)
        c.put(0x19, 0)
        c.put(0x1a, 0)
        self.ranges(gyro, accel)
        return r
    def ranges(self, gyro=None, accel=None):
        if gyro is not None:
            self.sensor().put(0x1b, gyro << 3)
            self.kg = (131, 65.5, 32.8, 16.4)[gyro]
        if accel is not None:
            self.sensor().put(0x1c, accel << 3)
            self.ka = 16384 >> accel
    def fetch(self):
        v = self.sensor().all()
        s = -1 if self.upsideDownMounting else 1
        self.a = [v[0] / self.ka - self.ao[0], v[1] / self.ka - self.ao[1], s * v[2] / self.ka - self.ao[2]]
        self.g = [v[4] / self.kg - self.go[0], v[5] / self.kg - self.go[1], v[6] / self.kg - self.go[2]]
        self.degrees = v[3] / 340 + 36.53
    def lean(self):
        x, y, z = self.a
        s = 1 if z >= 0 else -1
        return math.degrees(math.atan2(y, s * math.sqrt(z * z + x * x))), -math.degrees(math.atan2(x, math.sqrt(z * z + y * y)))
    def begin_angles(self):
        self.fetch()
        x, y = self.lean()
        self.angle = [x, y, 0.0]
        self.last = time.ticks_us()
    def update(self):
        self.fetch()
        now = time.ticks_us()
        dt = (now - self.last) / 1e6
        self.last = now
        x, y = self.lean()
        a = self.angle
        a[0] = self.own * (a[0] + self.g[0] * dt) + self.trust * x
        a[1] = self.own * (a[1] + self.g[1] * dt) + self.trust * y
        a[2] += self.g[2] * dt
    def calibrate(self, gyro, accel, n):
        if gyro:
            self.go = [0.0, 0.0, 0.0]
        if accel:
            self.ao = [0.0, 0.0, 0.0]
        s = [0.0] * 6
        for k in range(n):
            self.fetch()
            for j in range(3):
                s[j] += self.a[j]
                s[j + 3] += self.g[j]
            time.sleep(0.001)
        if accel:
            self.ao = [s[0] / n, s[1] / n, s[2] / n - 1.0]
        if gyro:
            self.go = [s[3] / n, s[4] / n, s[5] / n]
)py", nullptr},
    {"MPU6050_light.h", kHere, R"py(
from _tilt import Tilt
class MPU6050(Tilt):
    def begin(self, gyro=1, accel=0):
        r = self.connect(gyro, accel)
        if r == 0:
            self.begin_angles()
        return r
    def setGyroConfig(self, k):
        self.ranges(k, None)
        return 0
    def setAccConfig(self, k):
        self.ranges(None, k)
        return 0
    def calcOffsets(self, gyro=True, accel=True):
        self.calibrate(gyro, accel, 500)
    def calcGyroOffsets(self):
        self.calcOffsets(True, False)
    def calcAccOffsets(self):
        self.calcOffsets(False, True)
    def setAddress(self, a):
        self.address = a
    def getAddress(self):
        return self.address
    def setGyroOffsets(self, x, y, z):
        self.go = [x, y, z]
    def setAccOffsets(self, x, y, z):
        self.ao = [x, y, z]
    def setFilterGyroCoef(self, k):
        self.own, self.trust = k, 1.0 - k
    def setFilterAccCoef(self, k):
        self.setFilterGyroCoef(1.0 - k)
    def fetchData(self):
        self.fetch()
    def getTemp(self):
        return self.degrees
    def getAccX(self):
        return self.a[0]
    def getAccY(self):
        return self.a[1]
    def getAccZ(self):
        return self.a[2]
    def getGyroX(self):
        return self.g[0]
    def getGyroY(self):
        return self.g[1]
    def getGyroZ(self):
        return self.g[2]
    def getAccAngleX(self):
        return self.lean()[0]
    def getAccAngleY(self):
        return self.lean()[1]
    def getAngleX(self):
        return self.angle[0]
    def getAngleY(self):
        return self.angle[1]
    def getAngleZ(self):
        return self.angle[2]
    def getGyroXoffset(self):
        return self.go[0]
    def getGyroYoffset(self):
        return self.go[1]
    def getGyroZoffset(self):
        return self.go[2]
    def getAccXoffset(self):
        return self.ao[0]
    def getAccYoffset(self):
        return self.ao[1]
    def getAccZoffset(self):
        return self.ao[2]
)py", R"h(
#include <Wire.h>
class MPU6050 {
public:
  bool upsideDownMounting;
  MPU6050(TwoWire& wire);
  uint8_t begin(int gyroConfig = 1, int accConfig = 0);
  uint8_t setGyroConfig(int config);
  uint8_t setAccConfig(int config);
  void calcOffsets(bool gyro = true, bool acc = true);
  void calcGyroOffsets();
  void calcAccOffsets();
  void setAddress(uint8_t address);
  uint8_t getAddress();
  void setGyroOffsets(float x, float y, float z);
  void setAccOffsets(float x, float y, float z);
  void setFilterGyroCoef(float k);
  void setFilterAccCoef(float k);
  void fetchData();
  void update();
  float getTemp();
  float getAccX();
  float getAccY();
  float getAccZ();
  float getGyroX();
  float getGyroY();
  float getGyroZ();
  float getAccAngleX();
  float getAccAngleY();
  float getAngleX();
  float getAngleY();
  float getAngleZ();
  float getGyroXoffset();
  float getGyroYoffset();
  float getGyroZoffset();
  float getAccXoffset();
  float getAccYoffset();
  float getAccZoffset();
};
)h"},
    {"MPU6050_tockn.h", kHere, R"py(
from _tilt import Tilt
class MPU6050(Tilt):
    def begin(self):
        self.connect(1, 0)
        self.begin_angles()
    def calcGyroOffsets(self, tells=False, before=1000, after=3000):
        self.calibrate(True, False, 1000)
    def setGyroOffsets(self, x, y, z):
        self.go = [x, y, z]
    def getTemp(self):
        return self.degrees
    def getAccX(self):
        return self.a[0]
    def getAccY(self):
        return self.a[1]
    def getAccZ(self):
        return self.a[2]
    def getGyroX(self):
        return self.g[0]
    def getGyroY(self):
        return self.g[1]
    def getGyroZ(self):
        return self.g[2]
    def getAccAngleX(self):
        return self.lean()[0]
    def getAccAngleY(self):
        return self.lean()[1]
    def getAngleX(self):
        return self.angle[0]
    def getAngleY(self):
        return self.angle[1]
    def getAngleZ(self):
        return self.angle[2]
)py", R"h(
#include <Wire.h>
class MPU6050 {
public:
  MPU6050(TwoWire& wire);
  MPU6050(TwoWire& wire, float accCoef, float gyroCoef);
  void begin();
  void calcGyroOffsets(bool console = false, uint16_t before = 1000, uint16_t after = 3000);
  void setGyroOffsets(float x, float y, float z);
  void update();
  float getTemp();
  float getAccX();
  float getAccY();
  float getAccZ();
  float getGyroX();
  float getGyroY();
  float getGyroZ();
  float getAccAngleX();
  float getAccAngleY();
  float getAngleX();
  float getAngleY();
  float getAngleZ();
};
)h"},
    {"I2Cdev.h", kHere, R"py(
)py", R"h(
#include <Wire.h>
)h"},
    {"MPU6050.h", kHere, R"py(
from _motion import Sensor, Chip, Wire
class MPU6050(Sensor):
    def __init__(self, address=0x68):
        self.address = address
    def sensor(self):
        if self.chip is None:
            self.chip = Chip(Wire.wires(), self.address)
        return self.chip
    def initialize(self):
        c = self.sensor()
        c.field(0x6b, 0, 7, 1)
        c.field(0x1b, 3, 3, 0)
        c.field(0x1c, 3, 3, 0)
        c.field(0x6b, 6, 1, 0)
    def testConnection(self):
        return self.getDeviceID() == 0x34
    def getDeviceID(self):
        return self.sensor().byte(0x75) >> 1 & 63
    def getMotion6(self, ax, ay, az, gx, gy, gz):
        ax[0], ay[0], az[0], t, gx[0], gy[0], gz[0] = self.sensor().all()
    def getAcceleration(self, x, y, z):
        x[0], y[0], z[0] = self.sensor().three(0x3b)
    def getRotation(self, x, y, z):
        x[0], y[0], z[0] = self.sensor().three(0x43)
    def getAccelerationX(self):
        return self.sensor().short(0x3b)
    def getAccelerationY(self):
        return self.sensor().short(0x3d)
    def getAccelerationZ(self):
        return self.sensor().short(0x3f)
    def getRotationX(self):
        return self.sensor().short(0x43)
    def getRotationY(self):
        return self.sensor().short(0x45)
    def getRotationZ(self):
        return self.sensor().short(0x47)
    def getTemperature(self):
        return self.sensor().short(0x41)
    def setFullScaleGyroRange(self, k):
        self.sensor().field(0x1b, 3, 3, k)
    def getFullScaleGyroRange(self):
        return self.sensor().field(0x1b, 3, 3)
    def setFullScaleAccelRange(self, k):
        self.sensor().field(0x1c, 3, 3, k)
    def getFullScaleAccelRange(self):
        return self.sensor().field(0x1c, 3, 3)
    def setDLPFMode(self, k):
        self.sensor().field(0x1a, 0, 7, k)
    def setRate(self, k):
        self.sensor().put(0x19, k)
    def setSleepEnabled(self, on):
        self.sensor().field(0x6b, 6, 1, on)
    def setIntDataReadyEnabled(self, on):
        self.sensor().field(0x38, 0, 1, on)
    def getIntDataReadyStatus(self):
        return self.sensor().field(0x3a, 0, 1)
    def reset(self):
        self.sensor().reset()
)py", R"h(
#include <Wire.h>
#define MPU6050_ADDRESS_AD0_LOW 0x68
#define MPU6050_ADDRESS_AD0_HIGH 0x69
#define MPU6050_DEFAULT_ADDRESS 0x68
#define MPU6050_GYRO_FS_250 0
#define MPU6050_GYRO_FS_500 1
#define MPU6050_GYRO_FS_1000 2
#define MPU6050_GYRO_FS_2000 3
#define MPU6050_ACCEL_FS_2 0
#define MPU6050_ACCEL_FS_4 1
#define MPU6050_ACCEL_FS_8 2
#define MPU6050_ACCEL_FS_16 3
class MPU6050 {
public:
  MPU6050(uint8_t address = 0x68);
  void initialize();
  bool testConnection();
  uint8_t getDeviceID();
  void getMotion6(int16_t* ax, int16_t* ay, int16_t* az, int16_t* gx, int16_t* gy, int16_t* gz);
  void getAcceleration(int16_t* x, int16_t* y, int16_t* z);
  void getRotation(int16_t* x, int16_t* y, int16_t* z);
  int16_t getAccelerationX();
  int16_t getAccelerationY();
  int16_t getAccelerationZ();
  int16_t getRotationX();
  int16_t getRotationY();
  int16_t getRotationZ();
  int16_t getTemperature();
  void setFullScaleGyroRange(uint8_t range);
  uint8_t getFullScaleGyroRange();
  void setFullScaleAccelRange(uint8_t range);
  uint8_t getFullScaleAccelRange();
  void setDLPFMode(uint8_t mode);
  void setRate(uint8_t rate);
  void setSleepEnabled(bool on);
  void setIntDataReadyEnabled(bool on);
  bool getIntDataReadyStatus();
  void reset();
};
)h"},
    {"BH1750.h", kHere, R"py(
import time
from _bh1750 import Chip
from _wire import Wire
class BH1750:
    def __init__(self, address=0x23):
        self.address = address
        self.wire = Wire
        self.mode = 0
        self.mt = 69
        self.last = 0
    def tell(self, x):
        w = self.wire.wires()
        return w._put(self.address, bytes((x,)), True)
    def begin(self, mode=0x10, address=0x23, wire=None):
        if address != 0x23:
            self.address = address
        self.wire = wire or self.wire
        return self.configure(mode) and self.setMTreg(69)
    def configure(self, mode):
        if mode not in (0x10, 0x11, 0x13, 0x20, 0x21, 0x23):
            return False
        ok = self.tell(mode) == 0
        time.sleep(0.01)
        if ok:
            self.mode = mode
            self.last = time.ticks_ms()
        return ok
    def setMTreg(self, k):
        if k < 31 or k > 254:
            return False
        ok = self.tell(0x40 | k >> 5) == 0 and self.tell(0x60 | k & 31) == 0 and self.tell(self.mode) == 0
        time.sleep(0.01)
        if ok:
            self.mt = k
        return ok
    def measurementReady(self, most=False):
        ms = ((24 if most else 16) if self.mode & 3 == 3 else 180 if most else 120) * self.mt // 69
        return time.ticks_ms() - self.last >= ms
    def readLightLevel(self):
        if self.mode == 0:
            return -2.0
        w = self.wire.wires()
        b = w._get(self.address, 2, True)
        self.last = time.ticks_ms()
        if len(b) < 2:
            return -1.0
        x = (b[0] << 8 | b[1]) / 1.2 * (69 / self.mt)
        return x / 2 if self.mode & 3 == 1 else x
)py", R"h(
#include <Wire.h>
class BH1750 {
public:
  enum Mode { UNCONFIGURED = 0, CONTINUOUS_HIGH_RES_MODE = 0x10, CONTINUOUS_HIGH_RES_MODE_2 = 0x11, CONTINUOUS_LOW_RES_MODE = 0x13, ONE_TIME_HIGH_RES_MODE = 0x20, ONE_TIME_HIGH_RES_MODE_2 = 0x21, ONE_TIME_LOW_RES_MODE = 0x23 };
  BH1750(uint8_t address = 0x23);
  bool begin(Mode mode = CONTINUOUS_HIGH_RES_MODE, uint8_t address = 0x23, TwoWire* wire = nullptr);
  bool configure(Mode mode);
  bool setMTreg(uint8_t k);
  bool measurementReady(bool maxWait = false);
  float readLightLevel();
};
)h"},
    {"Adafruit_ADS1X15.h", kHere, R"py(
import time
from _ads1115 import Chip, VOLTS
from _wire import Wire
class Adafruit_ADS1115:
    chip = None
    rate = 4
    gain = 2
    def begin(self, address=0x48, wire=None):
        wire = wire or Wire
        wire.begin()
        self.chip = Chip(wire.wires(), address)
        return self.chip.here()
    def adc(self):
        if self.chip is None:
            raise RuntimeError("ads.begin() is missing: the converter has not been set up yet")
        return self.chip
    def measure(self, mux):
        c = self.adc()
        c.start(mux, self.gain, self.rate, True, 0)
        while not c.ready():
            time.sleep(0.0001)
        return c.short(0)
    def readADC_SingleEnded(self, k):
        return self.measure(4 + k) if k < 4 else 0
    def readADC_Differential_0_1(self):
        return self.measure(0)
    def readADC_Differential_0_3(self):
        return self.measure(1)
    def readADC_Differential_1_3(self):
        return self.measure(2)
    def readADC_Differential_2_3(self):
        return self.measure(3)
    def startADCReading(self, mux, on):
        self.adc().start(mux >> 12 & 7, self.gain, self.rate, not on, 0)
    def conversionComplete(self):
        return self.adc().ready()
    def getLastConversionResults(self):
        return self.adc().short(0)
    def getFsRange(self):
        return VOLTS[self.gain] if self.gain < len(VOLTS) else 0
    def computeVolts(self, n):
        return n * self.getFsRange() / 32768
    def setGain(self, g):
        self.gain = g >> 9
    def getGain(self):
        return self.gain << 9
    def setDataRate(self, r):
        self.rate = r >> 5
    def getDataRate(self):
        return self.rate << 5
)py", R"h(
#include <Wire.h>
#define ADS1X15_ADDRESS (0x48)
#define RATE_ADS1115_8SPS (0x0000)
#define RATE_ADS1115_16SPS (0x0020)
#define RATE_ADS1115_32SPS (0x0040)
#define RATE_ADS1115_64SPS (0x0060)
#define RATE_ADS1115_128SPS (0x0080)
#define RATE_ADS1115_250SPS (0x00A0)
#define RATE_ADS1115_475SPS (0x00C0)
#define RATE_ADS1115_860SPS (0x00E0)
#define ADS1X15_REG_CONFIG_MUX_DIFF_0_1 (0x0000)
#define ADS1X15_REG_CONFIG_MUX_DIFF_0_3 (0x1000)
#define ADS1X15_REG_CONFIG_MUX_DIFF_1_3 (0x2000)
#define ADS1X15_REG_CONFIG_MUX_DIFF_2_3 (0x3000)
#define ADS1X15_REG_CONFIG_MUX_SINGLE_0 (0x4000)
#define ADS1X15_REG_CONFIG_MUX_SINGLE_1 (0x5000)
#define ADS1X15_REG_CONFIG_MUX_SINGLE_2 (0x6000)
#define ADS1X15_REG_CONFIG_MUX_SINGLE_3 (0x7000)
enum adsGain_t { GAIN_TWOTHIRDS = 0x0000, GAIN_ONE = 0x0200, GAIN_TWO = 0x0400, GAIN_FOUR = 0x0600, GAIN_EIGHT = 0x0800, GAIN_SIXTEEN = 0x0A00 };
class Adafruit_ADS1115 {
public:
  Adafruit_ADS1115();
  bool begin(uint8_t address = 0x48, TwoWire* wire = &Wire);
  int16_t readADC_SingleEnded(uint8_t channel);
  int16_t readADC_Differential_0_1();
  int16_t readADC_Differential_0_3();
  int16_t readADC_Differential_1_3();
  int16_t readADC_Differential_2_3();
  void startADCReading(uint16_t mux, bool continuous);
  bool conversionComplete();
  int16_t getLastConversionResults();
  float getFsRange();
  float computeVolts(int16_t counts);
  void setGain(adsGain_t gain);
  adsGain_t getGain();
  void setDataRate(uint16_t rate);
  uint16_t getDataRate();
};
)h"},
    {"Adafruit_INA219.h", kHere, R"py(
from _ina219 import Chip
from _wire import Wire
class Adafruit_INA219:
    def __init__(self, address=0x40):
        self.address = address
        self.chip = None
        self.ok = False
        self.calibration = self.per = self.watts = 0
    def begin(self, wire=None):
        wire = wire or Wire
        wire.begin()
        self.chip = Chip(wire.wires(), self.address)
        if not self.chip.here():
            return False
        self.setCalibration_32V_2A()
        return True
    def meter(self):
        if self.chip is None:
            raise RuntimeError("ina219.begin() is missing: the meter has not been set up yet")
        return self.chip
    def plan(self, calibration, amps, watts, range, gain):
        self.calibration, self.per, self.watts = calibration, amps, watts
        self.meter().put16(5, calibration)
        self.meter().config(range, gain, 3, 3, 7)
    def setCalibration_32V_2A(self):
        self.plan(4096, 10, 2, 1, 3)
    def setCalibration_32V_1A(self):
        self.plan(10240, 25, 0.8, 1, 3)
    def setCalibration_16V_400mA(self):
        self.plan(8192, 20, 1, 0, 0)
    def getBusVoltage_V(self):
        return (self.meter().word(2) >> 3) * 0.004
    def getShuntVoltage_mV(self):
        return self.meter().short(1) * 0.01
    def getCurrent_mA(self):
        self.meter().put16(5, self.calibration)
        return self.meter().short(4) / self.per if self.per else 0
    def getPower_mW(self):
        self.meter().put16(5, self.calibration)
        return self.meter().word(3) * self.watts
    def powerSave(self, on):
        c = self.meter()
        c.put16(0, c.word(0) & 0xfff8 | (0 if on else 7))
    def success(self):
        return self.meter().here()
)py", R"h(
#include <Wire.h>
#define INA219_ADDRESS (0x40)
class Adafruit_INA219 {
public:
  Adafruit_INA219(uint8_t address = 0x40);
  bool begin(TwoWire* wire = &Wire);
  void setCalibration_32V_2A();
  void setCalibration_32V_1A();
  void setCalibration_16V_400mA();
  float getBusVoltage_V();
  float getShuntVoltage_mV();
  float getCurrent_mA();
  float getPower_mW();
  void powerSave(bool on);
  bool success();
};
)h"},
    {"RTClib.h", kHere, R"py(
import time
from _ds3231 import Chip
from _wire import Wire
MONTHS = "JanFebMarAprMayJunJulAugSepOctNovDec"
DAYS = "SunMonTueWedThuFriSat"
LONG = (31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31)
def days(y, m, d):  # since 1 January 2000
    y -= 2000
    n = d - 1 + sum(LONG[:m - 1]) + (1 if m > 2 and y % 4 == 0 else 0)
    return n + 365 * y + (y + 3) // 4
def two(b, k):
    return (b[k] & 15 if b[k] != 32 else 0) * 10 + (b[k + 1] & 15)
class TimeSpan:
    def __init__(self, a=0, h=None, m=0, s=0):
        self.n = a if h is None else a * 86400 + h * 3600 + m * 60 + s
    def part(self, by, of):
        n = abs(self.n) // by
        n = n % of if of else n
        return n if self.n >= 0 else -n
    def days(self):
        return self.part(86400, 0)
    def hours(self):
        return self.part(3600, 24)
    def minutes(self):
        return self.part(60, 60)
    def seconds(self):
        return self.part(1, 60)
    def totalseconds(self):
        return self.n
    def __add__(self, o):
        return TimeSpan(self.n + o.n)
    def __sub__(self, o):
        return TimeSpan(self.n - o.n)
class DateTime:
    def __init__(self, a=946684800, b=None, d=1, h=0, mi=0, s=0):
        if isinstance(a, str):
            a = a.encode()
            if b is None:  # 2026-01-31T12:00:00
                a += b"2000-01-01T00:00:00"[len(a):]
                self.all = (2000 + two(a, 2), two(a, 5), two(a, 8), two(a, 11), two(a, 14), two(a, 17))
            else:  # Jan 31 2026, 12:00:00
                b = b.encode()
                if len(a) < 11 or len(b) < 8:
                    raise ValueError("DateTime(date, time) needs texts such as __DATE__ and __TIME__: Jan 31 2026, 12:00:00")
                self.all = (2000 + two(a, 9), MONTHS.find(a[:3].decode()) // 3 + 1, two(a, 4), two(b, 0), two(b, 3), two(b, 6))
        elif b is None:
            n = max(0, a - 946684800)
            d, n = divmod(n, 86400)
            y = 2000
            while d >= (366 if y % 4 == 0 else 365):
                d -= 366 if y % 4 == 0 else 365
                y += 1
            m = 0
            while d >= LONG[m] + (1 if m == 1 and y % 4 == 0 else 0):
                d -= LONG[m] + (1 if m == 1 and y % 4 == 0 else 0)
                m += 1
            self.all = (y, m + 1, d + 1, n // 3600, n // 60 % 60, n % 60)
        else:
            self.all = (a if a >= 2000 else 2000 + a, b, d, h, mi, s)
    def isValid(self):
        y, m, d, h, mi, s = self.all
        return y < 2100 and 1 <= m <= 12 and 1 <= d <= LONG[m - 1] + (1 if m == 2 and y % 4 == 0 else 0) and h < 24 and mi < 60 and s < 60
    def year(self):
        return self.all[0]
    def month(self):
        return self.all[1]
    def day(self):
        return self.all[2]
    def hour(self):
        return self.all[3]
    def minute(self):
        return self.all[4]
    def second(self):
        return self.all[5]
    def twelveHour(self):
        return self.all[3] % 12 or 12
    def isPM(self):
        return self.all[3] >= 12
    def dayOfTheWeek(self):
        return (days(*self.all[:3]) + 6) % 7
    def secondstime(self):
        y, m, d, h, mi, s = self.all
        return days(y, m, d) * 86400 + h * 3600 + mi * 60 + s
    def unixtime(self):
        return self.secondstime() + 946684800
    def timestamp(self, how=0):
        a, b = "%04d-%02d-%02d" % self.all[:3], "%02d:%02d:%02d" % self.all[3:]
        return b if how == 1 else a if how == 2 else a + "T" + b
    def toString(self, room):
        y, m, d, h, mi, s = self.all
        f = ""
        for k in room:
            if k == 0:
                break
            f += chr(k & 127)
        half = "AP" in f or "ap" in f
        w = self.dayOfTheWeek()
        for k, x in (("hh", "%02d" % (self.twelveHour() if half else h)), ("mm", "%02d" % mi), ("ss", "%02d" % s), ("DDD", DAYS[3 * w:3 * w + 3]), ("DD", "%02d" % d), ("MMM", "\x01\x02\x03"),
                     ("MM", "%02d" % m), ("YYYY", str(y)), ("YY", "%02d" % (y % 100)), ("AP", "PM" if h >= 12 else "AM"), ("ap", "pm" if h >= 12 else "am")):
            f = f.replace(k, x)
        f = f.replace("\x01\x02\x03", MONTHS[3 * m - 3:3 * m])
        for k in range(len(f)):
            room[k] = ord(f[k])
        return f
    def __add__(self, o):
        return DateTime(self.unixtime() + o.n)
    def __sub__(self, o):
        return DateTime(self.unixtime() - o.n) if isinstance(o, TimeSpan) else TimeSpan(self.unixtime() - o.unixtime())
    def __lt__(self, o):
        return self.all < o.all
    def __gt__(self, o):
        return self.all > o.all
    def __le__(self, o):
        return self.all <= o.all
    def __ge__(self, o):
        return self.all >= o.all
    def __eq__(self, o):
        return self.all == o.all
    def __ne__(self, o):
        return self.all != o.all
class RTC_DS3231:
    chip = None
    def begin(self, wire=None):
        wire = wire or Wire
        wire.begin()
        self.chip = Chip(wire.wires(), 0x68)
        return self.chip.here()
    def clock(self):
        if self.chip is None:
            raise RuntimeError("rtc.begin() is missing: the clock has not been set up yet")
        return self.chip
    def adjust(self, t):
        self.clock().set(*t.all, t.dayOfTheWeek() or 7)
    def now(self):
        return DateTime(*self.clock().now()[:6])
    def lostPower(self):
        return self.clock().lost()
    def isrunning(self):
        return self.clock().byte(0) & 0x80 == 0
    def getTemperature(self):
        return self.clock().degrees()
    def readSqwPinMode(self):
        return self.clock().byte(14) & 0x1c
    def writeSqwPinMode(self, mode):
        c = self.clock()
        c.put(14, c.byte(14) & ~0x1c & 255 | mode & 255)
    def enable32K(self):
        self.clock().bit(15, 8, True)
    def disable32K(self):
        self.clock().bit(15, 8, False)
    def isEnabled32K(self):
        return self.clock().bit(15, 8)
    def alarm(self, n, t, mode):
        c = self.clock()
        if c.byte(14) & 4 == 0:
            return False
        def digits(x, on):
            return x // 10 << 4 | x % 10 | (0x80 if on else 0)
        day = t.dayOfTheWeek() or 7 if mode & (0x10 if n == 1 else 8) else t.day()
        flag = 0x40 if mode & (0x10 if n == 1 else 8) else 0
        if n == 1:
            c.put(7, digits(t.second(), mode & 1), digits(t.minute(), mode & 2), digits(t.hour(), mode & 4), digits(day, mode & 8) | flag)
        else:
            c.put(11, digits(t.minute(), mode & 1), digits(t.hour(), mode & 2), digits(day, mode & 4) | flag)
        c.bit(14, n, True)
        return True
    def setAlarm1(self, t, mode):
        return self.alarm(1, t, mode)
    def setAlarm2(self, t, mode):
        return self.alarm(2, t, mode)
    def disableAlarm(self, n):
        self.clock().bit(14, n, False)
    def clearAlarm(self, n):
        self.clock().bit(15, n, False)
    def alarmFired(self, n):
        return self.clock().bit(15, n)
class RTC_DS1307(RTC_DS3231):
    pass
class RTC_Millis:
    zero = 0
    @staticmethod
    def begin(t):
        RTC_Millis.zero = t.unixtime() - time.ticks_ms() // 1000
    @staticmethod
    def adjust(t):
        RTC_Millis.begin(t)
    @staticmethod
    def now():
        return DateTime(RTC_Millis.zero + time.ticks_ms() // 1000)
)py", R"h(
#include <Wire.h>
#define SECONDS_PER_DAY 86400L
#define SECONDS_FROM_1970_TO_2000 946684800
enum Ds3231SqwPinMode { DS3231_OFF = 0x1C, DS3231_SquareWave1Hz = 0x00, DS3231_SquareWave1kHz = 0x08, DS3231_SquareWave4kHz = 0x10, DS3231_SquareWave8kHz = 0x18 };
enum Ds3231Alarm1Mode { DS3231_A1_PerSecond = 0x0F, DS3231_A1_Second = 0x0E, DS3231_A1_Minute = 0x0C, DS3231_A1_Hour = 0x08, DS3231_A1_Date = 0x00, DS3231_A1_Day = 0x10 };
enum Ds3231Alarm2Mode { DS3231_A2_PerMinute = 0x7, DS3231_A2_Minute = 0x6, DS3231_A2_Hour = 0x4, DS3231_A2_Date = 0x0, DS3231_A2_Day = 0x8 };
class TimeSpan {
public:
  TimeSpan(int32_t seconds = 0);
  TimeSpan(int16_t days, int8_t hours, int8_t minutes, int8_t seconds);
  int16_t days();
  int8_t hours();
  int8_t minutes();
  int8_t seconds();
  int32_t totalseconds();
  TimeSpan operator+(const TimeSpan& right);
  TimeSpan operator-(const TimeSpan& right);
};
class DateTime {
public:
  enum timestampOpt { TIMESTAMP_FULL, TIMESTAMP_TIME, TIMESTAMP_DATE };
  DateTime(uint32_t t = 946684800);
  DateTime(uint16_t year, uint8_t month, uint8_t day, uint8_t hour = 0, uint8_t min = 0, uint8_t sec = 0);
  DateTime(const char* date, const char* time);
  DateTime(const char* iso8601);
  bool isValid();
  char* toString(char* buffer);
  uint16_t year();
  uint8_t month();
  uint8_t day();
  uint8_t hour();
  uint8_t twelveHour();
  uint8_t isPM();
  uint8_t minute();
  uint8_t second();
  uint8_t dayOfTheWeek();
  uint32_t secondstime();
  uint32_t unixtime();
  String timestamp(timestampOpt opt = TIMESTAMP_FULL);
  DateTime operator+(const TimeSpan& span);
  DateTime operator-(const TimeSpan& span);
  TimeSpan operator-(const DateTime& right);
  bool operator<(const DateTime& right);
  bool operator>(const DateTime& right);
  bool operator<=(const DateTime& right);
  bool operator>=(const DateTime& right);
  bool operator==(const DateTime& right);
  bool operator!=(const DateTime& right);
};
class RTC_DS3231 {
public:
  RTC_DS3231();
  bool begin(TwoWire* wire = &Wire);
  void adjust(const DateTime& dt);
  bool lostPower();
  DateTime now();
  Ds3231SqwPinMode readSqwPinMode();
  void writeSqwPinMode(Ds3231SqwPinMode mode);
  bool setAlarm1(const DateTime& dt, Ds3231Alarm1Mode mode);
  bool setAlarm2(const DateTime& dt, Ds3231Alarm2Mode mode);
  void disableAlarm(uint8_t n);
  void clearAlarm(uint8_t n);
  bool alarmFired(uint8_t n);
  void enable32K();
  void disable32K();
  bool isEnabled32K();
  float getTemperature();
};
class RTC_DS1307 {
public:
  RTC_DS1307();
  bool begin(TwoWire* wire = &Wire);
  void adjust(const DateTime& dt);
  uint8_t isrunning();
  DateTime now();
};
class RTC_Millis {
public:
  static void begin(const DateTime& dt);
  static void adjust(const DateTime& dt);
  static DateTime now();
};
)h"},

    // ---- What puts something out
    {"Adafruit_MCP4725.h", kHere, R"py(
from _bus import Device
from _wire import Wire
class Adafruit_MCP4725:
    chip = None
    def begin(self, address=0x62, wire=None):
        self.wire = wire or Wire
        self.wire.begin()
        self.chip = Device(self.wire.wires(), address)
        return self.chip.here()
    def setVoltage(self, x, keep, hertz=400000):
        if self.chip is None:
            raise RuntimeError("dac.begin(0x62) is missing: the converter has not been set up yet")
        self.wire.setClock(hertz)
        ok = self.chip.put(0x60 if keep else 0x40, x >> 4 & 255, x << 4 & 0xf0) == 0
        self.wire.setClock(100000)
        return ok
)py", R"h(
#include <Wire.h>
#define MCP4725_I2CADDR_DEFAULT (0x62)
class Adafruit_MCP4725 {
public:
  Adafruit_MCP4725();
  bool begin(uint8_t address = 0x62, TwoWire* wire = &Wire);
  bool setVoltage(uint16_t output, bool writeEEPROM, uint32_t frequency = 400000);
};
)h"},
    {"Adafruit_PWMServoDriver.h", kHere, R"py(
import time
from _pca9685 import Chip
from _wire import Wire
class Adafruit_PWMServoDriver:
    def __init__(self, address=0x40, wire=None):
        self.address = address
        self.wire = wire or Wire
        self.chip = None
        self.hertz = 25000000
    def begin(self, prescale=0):
        self.wire.begin()
        self.chip = Chip(self.wire.wires(), self.address)
        if not self.chip.here():
            return False
        self.reset()
        self.hertz = 25000000
        self.setPWMFreq(1000)
        return True
    def driver(self):
        if self.chip is None:
            raise RuntimeError("pwm.begin() is missing: the board has not been set up yet")
        return self.chip
    def reset(self):
        self.driver().put(0, 0x80)
        time.sleep(0.01)
    def sleep(self):
        c = self.driver()
        c.put(0, c.byte(0) | 0x10)
        time.sleep(0.005)
    def wakeup(self):
        c = self.driver()
        c.put(0, c.byte(0) & 0xef)
    def setPWMFreq(self, f):
        f = min(max(f, 1), 3500)
        self.driver().scale(int(min(max(self.hertz / (f * 4096) + 0.5 - 1, 3), 255)))
    def readPrescale(self):
        return self.driver().byte(0xfe)
    def setOutputMode(self, both):
        c = self.driver()
        b = c.byte(1)
        c.put(1, b | 4 if both else b & 0xfb)
    def getPWM(self, k, off=False):
        return self.driver().get(k)[1 if off else 0]
    def setPWM(self, k, on, off):
        return self.driver().set(k, on, off)
    def setPin(self, k, x, inverted=False):
        x = min(x, 4095)
        if inverted:
            x = 4095 - x
        self.setPWM(k, 4096 if x == 4095 else 0, 4096 if x == 0 else 0 if x == 4095 else x)
    def writeMicroseconds(self, k, us):
        self.setPWM(k, 0, int(us / (1000000 * (self.readPrescale() + 1) / self.hertz)))
    def setOscillatorFrequency(self, f):
        self.hertz = f
    def getOscillatorFrequency(self):
        return self.hertz
)py", R"h(
#include <Wire.h>
#define PCA9685_I2C_ADDRESS 0x40
#define FREQUENCY_OSCILLATOR 25000000
class Adafruit_PWMServoDriver {
public:
  Adafruit_PWMServoDriver();
  Adafruit_PWMServoDriver(const uint8_t address);
  Adafruit_PWMServoDriver(const uint8_t address, TwoWire& wire);
  bool begin(uint8_t prescale = 0);
  void reset();
  void sleep();
  void wakeup();
  void setPWMFreq(float freq);
  void setOutputMode(bool totempole);
  uint16_t getPWM(uint8_t num, bool off = false);
  uint8_t setPWM(uint8_t num, uint16_t on, uint16_t off);
  void setPin(uint8_t num, uint16_t val, bool invert = false);
  uint8_t readPrescale();
  void writeMicroseconds(uint8_t num, uint16_t us);
  void setOscillatorFrequency(uint32_t freq);
  uint32_t getOscillatorFrequency();
};
)h"},
    {"PCF8574.h", kHere, R"py(
from _wire import Wire
class PCF8574:  # the library of Rob Tillaart, and that of Renzo Mischianti (pinMode, digitalWrite)
    def __init__(self, address=0x20, wire=None):
        self.address = address
        self.wire = wire or Wire
        self.out = 0xff
        self.seen = 0
        self.error = 0
        self.pins = 0
    def begin(self, value=0xff):
        if self.pins:
            self.wire.begin()
            value = self.out
        if not self.isConnected():
            return False
        self.write8(value)
        return True
    def isConnected(self):
        return self.wire.wires()._put(self.address, b"", True) == 0
    def read8(self):
        b = self.wire.wires()._get(self.address, 1, True)
        self.error = 0 if b else 0x82
        if b:
            self.seen = b[0]
        return self.seen
    def read(self, k):
        if k > 7:
            self.error = 0x81
            return 0
        return self.read8() >> k & 1
    def value(self):
        return self.seen
    def write8(self, x):
        self.out = x & 255
        self.error = 0 if self.wire.wires()._put(self.address, bytes((self.out,)), True) == 0 else 0x82
    def write(self, k, x):
        if k > 7:
            self.error = 0x81
        else:
            self.write8(self.out | 1 << k if x else self.out & ~(1 << k))
    def valueOut(self):
        return self.out
    def toggle(self, k):
        if k > 7:
            self.error = 0x81
        else:
            self.toggleMask(1 << k)
    def toggleMask(self, m=0xff):
        self.write8(self.out ^ m)
    def shiftRight(self, n=1):
        self.write8(self.out >> n)
    def shiftLeft(self, n=1):
        self.write8(self.out << n)
    def rotateRight(self, n=1):
        n &= 7
        self.write8(self.out >> n | self.out << 8 - n)
    def rotateLeft(self, n=1):
        self.rotateRight(8 - (n & 7))
    def reverse(self):
        self.write8(int("{:08b}".format(self.out)[::-1], 2))
    def select(self, k):
        self.write8(1 << k if k < 8 else 0)
    def selectN(self, k):
        self.write8((2 << k) - 1 if k < 8 else 0xff)
    def selectNone(self):
        self.write8(0)
    def selectAll(self):
        self.write8(0xff)
    def readButton8(self, mask=0xff):
        was = self.out
        self.write8(mask | was)
        x = self.read8()
        self.write8(was)
        return x
    def readButton(self, k):
        return self.readButton8(1 << k) >> k & 1
    def lastError(self):
        e = self.error
        self.error = 0
        return e
    def pinMode(self, k, mode, start=1):
        self.pins |= 1 << k
        self.out = self.out & ~(1 << k) | (start if mode == 1 else 1) << k
    def digitalWrite(self, k, x):
        self.write(k, x)
        return self.error == 0
    def digitalRead(self, k):
        return self.read(k)
)py", R"h(
#include <Wire.h>
#define PCF8574_OK 0x00
#define PCF8574_PIN_ERROR 0x81
#define PCF8574_I2C_ERROR 0x82
#define P0 0
#define P1 1
#define P2 2
#define P3 3
#define P4 4
#define P5 5
#define P6 6
#define P7 7
class PCF8574 {
public:
  PCF8574(uint8_t address = 0x20, TwoWire* wire = &Wire);
  bool begin(uint8_t value = 0xFF);
  bool isConnected();
  uint8_t read8();
  uint8_t read(uint8_t pin);
  uint8_t value();
  void write8(uint8_t value);
  void write(uint8_t pin, uint8_t value);
  uint8_t valueOut();
  void toggle(uint8_t pin);
  void toggleMask(uint8_t mask = 0xFF);
  void shiftRight(uint8_t n = 1);
  void shiftLeft(uint8_t n = 1);
  void rotateRight(uint8_t n = 1);
  void rotateLeft(uint8_t n = 1);
  void reverse();
  void select(uint8_t pin);
  void selectN(uint8_t pin);
  void selectNone();
  void selectAll();
  uint8_t readButton8(uint8_t mask = 0xFF);
  uint8_t readButton(uint8_t pin);
  int lastError();
  void pinMode(uint8_t pin, uint8_t mode, uint8_t start = 1);
  bool digitalWrite(uint8_t pin, uint8_t value);
  uint8_t digitalRead(uint8_t pin);
};
)h"},

    // ---- What it remembers without electricity
    {"EEPROM.h", kHere, R"py(
import time, _wires
from _sketch import UNO
class EEPROMClass:
    room = 1024 if UNO else 0
    data = None
    def begin(self, n=0):
        if not UNO:
            self.room = n
            self.data = bytearray(_wires.store(0, n))
        return True
    def check(self, a, n=1):
        if not UNO and self.data is None:
            raise RuntimeError("EEPROM.begin(size) is missing: on this board it says how much is needed")
        if a < 0 or a + n > self.room:
            raise IndexError("the EEPROM has " + str(self.room) + " bytes, and this is number " + str(a + n - 1))
    def length(self):
        return self.room
    def bytes(self, a, n):
        self.check(a, n)
        return _wires.store(a, n) if UNO else bytes(self.data[a:a + n])
    def keep(self, a, b, always):
        self.check(a, len(b))
        if UNO:
            was = _wires.store(a, len(b))
            for k in range(len(b)):
                if always or was[k] != b[k]:
                    _wires.store(a + k, b[k:k + 1])
                    time.sleep(0.0034)
        else:
            self.data[a:a + len(b)] = b
    def read(self, a):
        return self.bytes(a, 1)[0]
    def write(self, a, x):
        self.keep(a, bytes((x,)), True)
    def update(self, a, x):
        self.keep(a, bytes((x,)), False)
    def get(self, a, n):
        return self.bytes(a, n)
    def put(self, a, x):
        self.keep(a, x, False)
    def commit(self):
        self.check(0)
        if not UNO:
            _wires.store(0, bytes(self.data))
            time.sleep(0.03)
        return True
    def end(self):
        if not UNO and self.data is not None:
            self.commit()
            self.data = None
        return True
    def __getitem__(self, a):
        return self.read(a)
    def __setitem__(self, a, x):
        self.write(a, x)
EEPROM = EEPROMClass()
)py", R"h(
class EEPROMClass {
public:
#if !defined(__AVR__)
  bool begin(size_t size);
  bool commit();
  bool end();
#endif
  uint8_t read(int address);
  void write(int address, uint8_t value);
  void update(int address, uint8_t value);
  uint16_t length();
  void get(int address, anything& value);
  void put(int address, const anything& value);
#if defined(__AVR__)
  uint8_t& operator[](int address);
#else
  uint8_t operator[](int address);
#endif
};
extern EEPROMClass EEPROM;
)h"},
    {"assert.h", kHere, "def _assertThat(ok):\n    if not ok: raise AssertionError(\"what assert() stands for is not true here\")\n", "void _assertThat(bool ok);\n#define assert(x) _assertThat(x)\n"},
    {"cassert", kHere, "", "#include <assert.h>\n"},
};

}  // namespace

const std::vector<Book>& arduinoBooks() { return kBooks; }

}  // namespace ckt
