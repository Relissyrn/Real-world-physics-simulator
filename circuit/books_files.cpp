// =============================================================================
//  circuit/books_files.cpp  -  files and settings that stay, for sketches
// =============================================================================
//  LittleFS, SPIFFS and the memory card of an ESP32-CAM (SD_MMC.h), with the class File that
//  they share, and Preferences, which keeps settings by their names. The files are those that
//  the lab shows beside the program: those of that card stand in the folder sd. A microSD
//  module with its card is a part of its own: books_cards.cpp.
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int           kHere = Book::Sketch, kMicro = Book::Micro;
const std::vector<Book> kBooks = {
    {"_files", kHere, R"py(
import os, time, _wires
from _sketch import Stream
CAM, PICO = _wires.extra() > 0, _wires.board() == "PICO"
FOLDER = 0x4000
def what(path):  # (is it a folder?, how long it is), None: there is no such thing
    try: s = os.stat(path or "/")
    except OSError: return None
    return bool(s[0] & FOLDER), s[6]
class File(Stream):
    patience = 0  # (nothing more comes at the end of a file)
    def __init__(self, of=None, path="", f=None, long=0, names=None):
        self.of, self.where, self.f, self.long, self.names, self.at, self.due, self.failed = of, path, f, long, names, 0, 0, 0
    def __bool__(self): return self.f is not None or self.names is not None
    def cost(self, n):
        if not self.of.rate: return  # (a card at the pins takes its time by itself)
        self.due += 0.000004 + n / self.of.rate
        if self.due > 0.001:
            time.sleep(self.due)
            self.due = 0
    def write(self, x, n=-1):
        if isinstance(x, str): b = x.encode()
        elif isinstance(x, int): b = bytes((x & 255,))
        else:
            if n < 0: n = len(x)
            try: b = bytes(x[:n])
            except ValueError: b = bytes([v & 255 for v in x[:n]])
        return self.send(b if n < 0 else b[:n])
    def send(self, b):
        if self.f is None: return 0
        try: self.f.write(b)
        except (OSError, ValueError):
            self.failed = 1
            return 0
        self.at += len(b)
        self.long = max(self.long, self.at)
        self.cost(len(b))
        return len(b)
    def getWriteError(self): return self.failed
    def clearWriteError(self): self.failed = 0
    def available(self): return 0 if self.f is None else max(0, self.long - self.at)
    def read(self, to=None, n=0):
        if self.f is None: return -1 if to is None else 0
        b = b""
        try: b = self.f.read(1 if to is None else n)
        except (OSError, ValueError): pass
        self.at += len(b)
        self.cost(len(b))
        if to is None: return b[0] if b else -1
        to[0:len(b)] = b if isinstance(to, bytearray) else list(b)
        return len(b)
    def readBytes(self, to, n): return self.read(to, n)
    def peek(self):
        if self.f is None: return -1
        try:
            b = self.f.read(1)
            self.f.seek(self.at)
        except OSError: return -1
        return b[0] if b else -1
    def seek(self, to, how=0):
        if self.f is None: return False
        if to > 0x7FFFFFFF: to -= 1 << 32  # (-4 comes as a number without a sign)
        to = self.long - to if how == 2 and PICO else to + (0, self.at, self.long)[how]  # (the Pico's core counts back from the end)
        if not 0 <= to <= self.long: return False
        try: self.f.seek(to)
        except OSError: return False
        self.at = to
        return True
    def position(self): return self.at
    def size(self): return self.long
    def flush(self):
        try: self.f and self.f.flush()
        except OSError: self.failed = 1
    def setBufferSize(self, n): return True
    def close(self):  # (no sketch hears of a card that somebody has pulled out meanwhile)
        try: self.f and self.f.close()
        except OSError: pass
        self.f = self.names = None
    def path(self): return self.where
    def fullName(self): return self.where
    def name(self): return self.where[self.where.rfind("/") + 1:] or "/"
    def getLastWrite(self): return 0
    def isDirectory(self): return self.names is not None
    def isFile(self): return self.f is not None
    def openNextFile(self, mode="r"): return self.of.open((self.where if self.where != "/" else "") + "/" + self.names.pop(0), mode) if self.names else File()
    def getNextFileName(self): return (self.where if self.where != "/" else "") + "/" + self.names.pop(0) if self.names else ""
    def rewindDirectory(self):
        if self.names is not None: self.names = self.of.inside(self.where)
MODES = {"r": "rb", "w": "wb", "a": "ab", "r+": "r+b", "w+": "w+b", "a+": "a+b"}
class FS:
    def __init__(self, under, room, rate): self.under, self.room, self.rate, self.on = under, room, rate, False
    def begin(self, *how):
        if self.under and what(self.under) is None: os.mkdir(self.under)
        if not self.on: time.sleep(0.03)
        self.on = True
        return True
    def end(self): self.on = False
    def real(self, path):
        if path[:1] != "/":
            if not PICO:
                print("[E][vfs_api.cpp:24] open(): " + path + " does not start with /")
                return None
            path = "/" + path
        return self.under + path.rstrip("/") if self.on else None
    def inside(self, path):  # (what the program is made of does not lie in the board's files)
        top = not self.under and path == "/"
        return sorted([n for n in os.listdir(self.real(path) or "/") if not top or n != "sd" and n[n.rfind("."):] not in (".h", ".hpp", ".cpp", ".c", ".ino")])
    def open(self, path, mode="r", create=False):
        p = self.real(path)
        if p is None: return File()
        is_ = what(p)
        if is_ and is_[0]: return File(self, path, None, 0, self.inside(path))
        if mode[0] == "w" or mode[0] == "a" and is_ is None:
            up = p[:p.rfind("/")]
            if what(up) is None:
                if not create and not PICO: return File()
                try: make(up)
                except OSError: return File()
        elif is_ is None: return File()
        try: f = File(self, path, open(p, MODES.get(mode, "rb")), 0 if mode[0] == "w" or is_ is None else is_[1])
        except OSError: return File()
        if mode[0] == "a": f.at = f.long
        time.sleep(0.0008)
        return f
    def exists(self, path):
        p = self.real(path)
        return p is not None and what(p) is not None
    def remove(self, path):
        p = self.real(path)
        try: os.remove(p)
        except (OSError, TypeError): return False
        time.sleep(0.002)
        return True
    def rename(self, a, b):
        p, q = self.real(a), self.real(b)
        try: os.rename(p, q)
        except (OSError, TypeError): return False
        return True
    def mkdir(self, path):
        p = self.real(path)
        if p is None: return False
        try:
            if what(p) is None: make(p) if PICO else os.mkdir(p)
        except OSError: return False
        return True
    def rmdir(self, path):
        try: os.rmdir(self.real(path))
        except (OSError, TypeError): return False
        return True
    def used(self, p):
        n = 0
        for name in os.listdir(p or "/"):
            is_ = what(p + "/" + name)
            if is_ and (self.under or p or name != "sd"): n += self.used(p + "/" + name) if is_[0] else -(-is_[1] // 4096) * 4096
        return n
    def usedBytes(self): return self.used(self.under)
    def totalBytes(self): return self.room
    def format(self):
        self.empty(self.under)
        time.sleep(0.5)
        return True
    def empty(self, p):
        for name in os.listdir(p or "/"):
            if not self.under and not p and name == "sd": continue
            q = p + "/" + name
            try:
                if what(q)[0]:
                    self.empty(q)
                    os.rmdir(q)
                else: os.remove(q)
            except OSError: pass
    def info(self, i):
        i.totalBytes, i.usedBytes, i.blockSize, i.pageSize, i.maxOpenFiles, i.maxPathLength = self.room, self.usedBytes(), 4096, 256, 16, 255
        return True
    def openDir(self, path): return Dir(self, path)
    def cardType(self): return 3
    def cardSize(self): return self.room
    def setPins(self, *pins): return True
def make(p):
    for k in range(1, len(p) + 1):
        if (k == len(p) or p[k] == "/") and what(p[:k]) is None: os.mkdir(p[:k])
class Dir:
    def __init__(self, of=None, path="/"): self.of, self.where, self.all, self.now = of, path.rstrip("/"), of.inside(path) if of and of.exists(path) else [], None
    def next(self):
        self.now = self.all.pop(0) if self.all else None
        return self.now is not None
    def rewind(self): self.all = self.of.inside(self.where or "/")
    def fileName(self): return self.now or ""
    def is_(self): return what(self.of.real(self.where + "/" + self.now))
    def fileSize(self): return self.is_()[1]
    def isDirectory(self): return self.is_()[0]
    def isFile(self): return not self.is_()[0]
    def openFile(self, mode): return self.of.open(self.where + "/" + self.now, mode)
class FSInfo: totalBytes = usedBytes = blockSize = pageSize = maxOpenFiles = maxPathLength = 0
flash = FS("", 917504 if CAM else 1048576 if PICO else 1441792, 220000)
card = FS("/sd", 32000000, 1300000)
)py", nullptr},
    {"FS.h", kHere, R"py(
from _files import File, FS, Dir, FSInfo
)py", R"h(
#include <Stream.h>
#define FILE_READ "r"
#define FILE_WRITE "w"
#define FILE_APPEND "a"
enum SeekMode { SeekSet, SeekCur, SeekEnd };
namespace fs {
class File : public Stream {
public:
  File();
  operator bool();
  int read();
  size_t read(uint8_t* buffer, size_t n);
  bool seek(uint32_t to, SeekMode mode = SeekSet);
  size_t position();
  size_t size();
  bool setBufferSize(size_t n);
  void close();
  const char* path();
  const char* name();
  const char* fullName();
  long getLastWrite();
  int getWriteError();
  void clearWriteError();
  bool isDirectory();
  bool isFile();
  File openNextFile(const char* mode = "r");
  String getNextFileName();
  void rewindDirectory();
};
struct FSInfo { size_t totalBytes; size_t usedBytes; size_t blockSize; size_t pageSize; size_t maxOpenFiles; size_t maxPathLength; };
class Dir {
public:
  Dir();
  bool next();
  void rewind();
  String fileName();
  size_t fileSize();
  bool isFile();
  bool isDirectory();
  File openFile(const char* mode);
};
class FS {
public:
#if defined(ESP32)
  bool begin(bool formatOnFail = false, const char* basePath = "", uint8_t maxOpenFiles = 10, const char* label = "");
#else
  bool begin();
#endif
  void end();
  bool format();
  File open(const char* path, const char* mode = "r", bool create = false);
  File open(const String& path, const char* mode = "r", bool create = false);
  bool exists(const char* path);
  bool exists(const String& path);
  bool remove(const char* path);
  bool remove(const String& path);
  bool rename(const char* from, const char* to);
  bool rename(const String& from, const String& to);
  bool mkdir(const char* path);
  bool mkdir(const String& path);
  bool rmdir(const char* path);
  bool rmdir(const String& path);
  bool info(FSInfo& info);
  Dir openDir(const char* path);
  Dir openDir(const String& path);
};
}
)h"},
    {"LittleFS.h", kHere, R"py(
from _files import flash as LittleFS, FS as LittleFSFS
)py", R"h(
#include <FS.h>
class LittleFSFS : public FS {
public:
  size_t totalBytes();
  size_t usedBytes();
};
extern LittleFSFS LittleFS;
)h"},
    {"SPIFFS.h", kHere, R"py(
from _files import flash as SPIFFS, FS as SPIFFSFS
)py", R"h(
#include <FS.h>
class SPIFFSFS : public FS {
public:
  size_t totalBytes();
  size_t usedBytes();
};
extern SPIFFSFS SPIFFS;
)h"},
    {"SD_MMC.h", kHere, R"py(
from _files import card as SD_MMC, FS as SDMMCFS
)py", R"h(
#include <FS.h>
#include <sd_defines.h>
#define SDMMC_FREQ_DEFAULT 20000
class SDMMCFS : public FS {
public:
  bool begin(const char* mountpoint = "/sdcard", bool mode1bit = false, bool format = false, int frequency = 20000, uint8_t maxOpenFiles = 5);
  bool setPins(int clk, int cmd, int d0);
  bool setPins(int clk, int cmd, int d0, int d1, int d2, int d3);
  sdcard_type_t cardType();
  uint64_t cardSize();
  uint64_t totalBytes();
  uint64_t usedBytes();
};
extern SDMMCFS SD_MMC;
)h"},

    // ---- What MicroPython has for the card and for the ESP32 itself
    {"_machine", kMicro, R"py(
import _wires, _core, _esp
_small = _wires.board() == "ESP32"
class RTC:  # nobody has set it at the start: an ESP32's begins in 2000, a Pico's in 2021
    def __init__(self, id=0, *args, **named): pass
    def datetime(self, t=None):
        import time
        if t is None:
            d = time.gmtime()
            return d[0], d[1], d[2], d[6], d[3], d[4], d[5], int(_core.clock() % 1 * 1000000) if _wires.board() == "ESP32" else 0
        if len(t) != 8: raise ValueError("requested length 8 but object has length %d" % len(t))
        _core.clock(time.mktime((t[0], t[1], t[2], t[4], t[5], t[6], 0, 0)) - time.mktime((1970, 1, 1, 0, 0, 0, 0, 0)))
    def init(self, t): self.datetime(t)
    if _small:
        def memory(self, data=None):  # (it stays in a deep sleep)
            if data is None: return _esp.kept("memory") or b""
            data = data.encode() if isinstance(data, str) else bytes(data)
            if len(data) > 2048: raise ValueError("buffer too long")
            _esp.kept("memory", data)
# ---- Sleep, and why the program runs
_plan = {}
PWRON_RESET, WDT_RESET = 1, 3
if _small:
    HARD_RESET, DEEPSLEEP_RESET, SOFT_RESET = 2, 4, 5
    PIN_WAKE = EXT0_WAKE = 2
    EXT1_WAKE, TIMER_WAKE, TOUCHPAD_WAKE, ULP_WAKE = 3, 4, 5, 6
    SLEEP, DEEPSLEEP = 2, 4
    def wake_reason(): return _esp.origin()[1]
def reset_cause():
    cause = _esp.origin()[0]
    if not _small: return 1 if cause in (0, 1) else 3
    return {0: 5, 1: 1, 6: 3, 8: 4, 9: 1}.get(cause, 2)
def _how(ms):
    pin, level = _plan.get("pin") or (-1, 1)
    pins, any = _plan.get("pins") or (0, 0)
    return -1 if ms is None else ms / 1000, pin, level, pins, any
def lightsleep(time_ms=None): _esp.rest(*_how(time_ms))
def deepsleep(time_ms=None):
    if _small: _esp.sleep(*_how(time_ms))
    else:  # (a Pico sleeps lightly, and starts anew then)
        _esp.rest(*_how(time_ms))
        _esp.anew()
def sleep(time_ms=None): lightsleep(time_ms)
def freq(hz=None, *more):
    if hz is None: return _esp.speed() * 1000000
    if _small and hz not in (20000000, 40000000, 80000000, 160000000, 240000000): raise ValueError("frequency must be 20MHz, 40MHz, 80Mhz, 160MHz or 240MHz")
    if not _small and not 18000000 <= hz <= 420000000: raise ValueError("cannot change frequency")
    _esp.speed(hz / 1000000)
if _wires.extra():  # (an ESP32-CAM)
    class SDCard:
        _own = True
        def __init__(self, slot=1, width=1, cd=None, wp=None, sck=None, miso=None, mosi=None, cs=None, freq=20000000): pass
        def info(self): return 32000000, 512
        def deinit(self): pass
        def readblocks(self, n, to): raise NotImplementedError("the card's single blocks are not simulated: os.mount(card, '/sd') gives its files")
        writeblocks = readblocks
        def ioctl(self, what, more): return 62500 if what == 4 else 512 if what == 5 else 0
elif _small:
    class SDCard:
        def __init__(self, slot=1, width=1, cd=None, wp=None, sck=None, miso=None, mosi=None, cs=None, cmd=None, data=None, ldo=None, freq=20000000):
            if slot not in (2, 3): raise ValueError("slots 0 and 1 are for cards at the SD/MMC pins: a microSD module at SPI pins is at slot=2 (SCK 18, MISO 19, MOSI 23, CS 5) or slot=3")
            import _card
            self._pins = [_wires.number(p) if p is not None else n for p, n in zip((sck, mosi, miso, cs), (18, 23, 19, 5) if slot == 2 else (14, 13, 12, 15))]
            self._raw, self._awake = _card.card(*self._pins, freq, 1, 2e-7), False
        def _wake(self):
            if not self._awake:
                self._raw.start()
                self._awake = self._raw.kind() > 0
            return self._awake
        def _must(self):
            if not self._wake(): raise OSError(-263, "ESP_ERR_TIMEOUT")
        def info(self):
            self._must()
            return self._raw.blocks() * 512, 512
        def deinit(self): self._awake = False
        def readblocks(self, n, to):
            b = self._raw.read(n, len(to) // 512) if self._wake() else None
            if b is None: return False
            to[:] = b
            return True
        def writeblocks(self, n, b): return self._wake() and self._raw.write(n, b)
        def ioctl(self, what, more):
            if what == 1: return 0 if self._wake() else -1
            if what in (2, 3): return 0
            return None if not self._wake() else self._raw.blocks() if what == 4 else 512 if what == 5 else None
)py", nullptr},
    {"vfs", kMicro, "from _os import mount, umount, VfsFat\n", nullptr},
    {"esp", kMicro, R"py(
import _wires
if _wires.board() != "ESP32": raise ImportError("no module named 'esp'")
LOG_NONE, LOG_ERROR, LOG_WARNING, LOG_INFO, LOG_DEBUG, LOG_VERBOSE = range(6)
def osdebug(uart, level=0): pass
def flash_size(): return 4194304
def flash_user_start(): return 0x200000
)py", nullptr},
    {"esp32", kMicro, R"py(
import _wires, _nvs, _machine
if _wires.board() != "ESP32": raise ImportError("no module named 'esp32'")
WAKEUP_ALL_LOW, WAKEUP_ANY_HIGH = False, True
_AWAKE = (0, 2, 4, 12, 13, 14, 15, 25, 26, 27, 32, 33, 34, 35, 36, 37, 38, 39)  # (what a deep sleep leaves on)
def _number(pin):
    n = _wires.number(pin)
    if n not in _AWAKE: raise ValueError("invalid pin")
    return n
def wake_on_ext0(pin=None, level=False): _machine._plan["pin"] = None if pin is None else (_number(pin), int(bool(level)))
def wake_on_ext1(pins=None, level=False): _machine._plan["pins"] = None if not pins else (sum([1 << _number(p) for p in pins]), int(bool(level)))
def wake_on_touch(wake): raise NotImplementedError("the pads that feel a finger are not simulated: wake_on_ext0(pin, level) wakes it with a button")
def raw_temperature(): return 127
def mcu_temperature(): return 53
def gpio_deep_sleep_hold(on): pass
class NVS:
    def __init__(self, space): self.space, self.all = space + "/", _nvs.load()
    def put(self, key, value):
        if len(key) > 15: raise OSError(-4361, "ESP_ERR_NVS_KEY_TOO_LONG")
        self.all[self.space + key] = value
    def take(self, key, type):
        k = self.all.get(self.space + key)
        if k is None or k[0] != type: raise OSError(-4354, "ESP_ERR_NVS_NOT_FOUND")
        return k[1]
    def set_i32(self, key, x): self.put(key, ["I32", x])
    def get_i32(self, key): return self.take(key, "I32")
    def set_blob(self, key, b): self.put(key, ["BLOB", list(b.encode() if isinstance(b, str) else b)])
    def get_blob(self, key, to):
        b = bytes(self.take(key, "BLOB"))
        if len(b) > len(to): raise OSError(-4364, "ESP_ERR_NVS_INVALID_LENGTH")
        to[0:len(b)] = b
        return len(b)
    def erase_key(self, key):
        self.take(key, self.all.get(self.space + key, [""])[0])
        del self.all[self.space + key]
    def commit(self): _nvs.save(self.all)
)py", nullptr},

    // ---- Settings by their names, in the ESP32's own flash memory
    {"_nvs", kHere | kMicro, R"py(
import _wires, json
FROM, MOST = 4096, 20000
def load():
    n = int.from_bytes(_wires.store(FROM, 4), "little")
    return json.loads(_wires.store(FROM + 4, n).decode()) if n <= MOST else {}  # (it is full of 0xff at first)
def save(d):
    b = json.dumps(d).encode()
    if len(b) > MOST: return False
    _wires.store(FROM, len(b).to_bytes(4, "little") + b)
    return True
)py", nullptr},
    {"Preferences.h", kHere, R"py(
import time, _nvs
TYPES = ("I8", "U8", "I16", "U16", "I32", "U32", "I64", "U64", "STR", "BLOB")
class Preferences:
    def __init__(self): self.space, self.only = None, False
    def begin(self, name, readOnly=False, label=""):
        if self.space is not None or not 0 < len(name) < 16: return False
        self.all = _nvs.load()
        if readOnly and not any([k[:len(name) + 1] == name + "/" for k in self.all]): return False  # (nothing has been kept there yet)
        self.space, self.only = name + "/", readOnly
        return True
    def end(self): self.space = None
    def put(self, key, type, value, long):
        if self.space is None or self.only or not 0 < len(key) < 16: return 0
        all = _nvs.load()
        if all.get(self.space + key) != [type, value]:
            all[self.space + key] = [type, value]
            if not _nvs.save(all): return 0
            time.sleep(0.002)
        return long
    def take(self, key, type, otherwise):
        if self.space is None: return otherwise
        k = _nvs.load().get(self.space + key)
        return k[1] if k and k[0] == type else otherwise
    def clear(self):
        if self.space is None or self.only: return False
        return _nvs.save({k: v for k, v in _nvs.load().items() if k[:len(self.space)] != self.space})
    def remove(self, key):
        all = _nvs.load()
        if self.space is None or self.only or self.space + key not in all: return False
        del all[self.space + key]
        return _nvs.save(all)
    def isKey(self, key): return self.space is not None and self.space + key in _nvs.load()
    def getType(self, key):
        k = _nvs.load().get((self.space or "") + key)
        return TYPES.index(k[0]) if k else 10
    def freeEntries(self): return max(0, 630 - 2 * len(_nvs.load()))
    def putString(self, key, s): return self.put(key, "STR", s, len(s.encode()))
    def getString(self, key, a="", b=None):
        if b is None: return self.take(key, "STR", a)
        s = self.take(key, "STR", None)
        if s is None: return 0
        n = s.encode() + b"\0"
        if len(n) > b: return 0
        a[0:len(n)] = list(n)
        return len(n)
    def putBytes(self, key, x, n): return self.put(key, "BLOB", [v & 255 for v in x[:n]], n)
    def getBytesLength(self, key): return len(self.take(key, "BLOB", ()))
    def getBytes(self, key, to, n):
        b = self.take(key, "BLOB", ())
        if not b or len(b) > n: return 0
        to[0:len(b)] = list(b)
        return len(b)
    def putFloat(self, key, x): return self.put(key, "BLOB", ["F", x], 4)
    def getFloat(self, key, otherwise=float("nan")): return self.broken(key, "F", otherwise)
    def putDouble(self, key, x): return self.put(key, "BLOB", ["D", x], 8)
    def getDouble(self, key, otherwise=float("nan")): return self.broken(key, "D", otherwise)
    def broken(self, key, kind, otherwise):
        b = self.take(key, "BLOB", None)
        return b[1] if b and b[0] == kind else otherwise
def _pair(name, type, long):
    setattr(Preferences, "put" + name, lambda self, key, x: self.put(key, type, int(x), long))
    setattr(Preferences, "get" + name, lambda self, key, otherwise=0: self.take(key, type, otherwise))
for _n, _t, _l in (("Char", "I8", 1), ("UChar", "U8", 1), ("Bool", "U8", 1), ("Short", "I16", 2), ("UShort", "U16", 2), ("Int", "I32", 4), ("UInt", "U32", 4), ("Long", "I32", 4), ("ULong", "U32", 4),
                   ("Long64", "I64", 8), ("ULong64", "U64", 8)):
    _pair(_n, _t, _l)
)py", R"h(
enum PreferenceType { PT_I8, PT_U8, PT_I16, PT_U16, PT_I32, PT_U32, PT_I64, PT_U64, PT_STR, PT_BLOB, PT_INVALID };
class Preferences {
public:
  Preferences();
  bool begin(const char* name, bool readOnly = false, const char* partition = "");
  void end();
  bool clear();
  bool remove(const char* key);
  size_t putChar(const char* key, int8_t value);
  size_t putUChar(const char* key, uint8_t value);
  size_t putShort(const char* key, int16_t value);
  size_t putUShort(const char* key, uint16_t value);
  size_t putInt(const char* key, int32_t value);
  size_t putUInt(const char* key, uint32_t value);
  size_t putLong(const char* key, int32_t value);
  size_t putULong(const char* key, uint32_t value);
  size_t putLong64(const char* key, int64_t value);
  size_t putULong64(const char* key, uint64_t value);
  size_t putFloat(const char* key, float value);
  size_t putDouble(const char* key, double value);
  size_t putBool(const char* key, bool value);
  size_t putString(const char* key, const char* value);
  size_t putString(const char* key, const String& value);
  size_t putBytes(const char* key, const void* value, size_t n);
  bool isKey(const char* key);
  PreferenceType getType(const char* key);
  int8_t getChar(const char* key, int8_t otherwise = 0);
  uint8_t getUChar(const char* key, uint8_t otherwise = 0);
  int16_t getShort(const char* key, int16_t otherwise = 0);
  uint16_t getUShort(const char* key, uint16_t otherwise = 0);
  int32_t getInt(const char* key, int32_t otherwise = 0);
  uint32_t getUInt(const char* key, uint32_t otherwise = 0);
  int32_t getLong(const char* key, int32_t otherwise = 0);
  uint32_t getULong(const char* key, uint32_t otherwise = 0);
  int64_t getLong64(const char* key, int64_t otherwise = 0);
  uint64_t getULong64(const char* key, uint64_t otherwise = 0);
  float getFloat(const char* key, float otherwise = NAN);
  double getDouble(const char* key, double otherwise = NAN);
  bool getBool(const char* key, bool otherwise = false);
  size_t getString(const char* key, char* value, size_t most);
  String getString(const char* key, const String& otherwise = "");
  size_t getBytesLength(const char* key);
  size_t getBytes(const char* key, void* buffer, size_t most);
  size_t freeEntries();
};
)h"}};

}  // namespace

const std::vector<Book>& fileBooks() { return kBooks; }

}  // namespace ckt
