// =============================================================================
//  circuit/books_cards.cpp  -  files on a memory card: the libraries
// =============================================================================
//  _cards has the folders that lie on another card than the board's own memory, and
//  the files in them, as MicroPython knows them: open() and os ask it about them.
//  sdcard is the driver that one loads onto a board with MicroPython. SD.h is the
//  library of the sketches: on an Uno the small one, with names of eight letters and
//  three, on the ESP32 and the Pico one with the class File that LittleFS has too.
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int kHere = Book::Sketch, kMicro = Book::Micro;

const std::vector<Book> kBooks = {
    {"_cards", kHere | kMicro, R"py(
import _card, _core
ERRNO = (0, 5, 19, 2, 17, 2, 2, 13, 28, 22, 13, 5)  # what a drive answers, as the number of an OSError
END = [128]  # "a": where a file begins that is added to (4: it always writes at the end)
_at = {}     # "sd": what is mounted there
def _ok(x):
    if type(x) is int and x: raise OSError(ERRNO[x])
    return x
class _Closed:
    def __getattr__(self, name): raise OSError(22)
_closed = _Closed()
class File:
    def __init__(self, far, text): self._f, self._t = far, text
    def _bad(self):
        n = self._f.error()
        self._f.forget()
        raise OSError(ERRNO[n])
    def read(self, n=-1):
        b = self._f.read(-1 if n is None else n, self._t)
        if b is None: self._bad()
        return b
    def readline(self, n=-1):
        b = self._f.line(n, self._t)
        if b is None: self._bad()
        return b
    def readlines(self): return list(self)
    def readinto(self, to, n=-1):
        n = self._f.into(to, n)
        if n is None: self._bad()
        return n
    def write(self, x, *part):
        if isinstance(x, str): x = x.encode()
        if part: x = memoryview(x)[part[0]:part[0] + part[1]] if len(part) > 1 else memoryview(x)[:part[0]]
        n = self._f.write(x, _core.clock())
        if self._f.error(): self._bad()
        return n
    def seek(self, to, how=0):
        f = self._f
        if how: to += f.at() if how == 1 else f.size()
        if to < 0: raise OSError(22)
        if not f.seek(min(to, f.size())): self._bad()
        while f.writes() and f.at() < to: self.write(bytes(min(512, to - f.at())))
        return f.at()
    def tell(self): return self._f.at()
    def flush(self): _ok(self._f.sync(_core.clock()))
    def close(self):
        f, self._f = self._f, _closed
        if f is not _closed: _ok(f.sync(_core.clock()))
    def __enter__(self): return self
    def __exit__(self, *why): self.close()
    def __iter__(self): return self
    def __next__(self):
        s = self.readline()
        if not s: raise StopIteration
        return s
class VfsFat:
    def __init__(self, dev, drive=None):
        self._dev, self._in, self._ro, self._d, self._said = dev, "", False, drive, 0
        if drive or getattr(dev, "_own", False): return  # (the card of an ESP32-CAM: a folder beside the program)
        raw = getattr(dev, "_raw", None)
        if raw is None: dev.readblocks
        elif not dev._wake(): raise OSError(16)
        self._d = _card.drive(raw or dev, False, 2e-5, 5e-8)
        self._said = self._d.mount()
        if self._said == 2 and raw is None and hasattr(dev, "spi"): _card.uses(dev.spi, dev.cs, 3)
        if self._said not in (0, 2): raise OSError(ERRNO[self._said])
    @staticmethod
    def mkfs(dev):
        raw = getattr(dev, "_raw", None)
        if raw is not None and not dev._wake(): raise OSError(16)
        _ok(_card.drive(raw or dev).format(False))
    def mount(self, readonly=False, mkfs=False):
        if self._d is None: return
        if self._said == 2 and mkfs: self._said = self._d.format(False)
        _ok(self._said)
        self._ro = readonly
    def umount(self): pass
    def _path(self, p):
        if p[:1] != "/": p = self._in + "/" + p
        if "/." not in p: return p
        all = []
        for s in p.split("/"):
            if s == "..": all = all[:-1]
            elif s not in ("", "."): all.append(s)
        return "/" + "/".join(all)
    def _may(self):
        if self._ro: raise OSError(30)
    def open(self, path, mode="r", *more):
        how, text = 0, True
        for k in mode:
            if k == "r": how |= 1
            elif k == "w": how |= 82
            elif k == "x": how |= 50
            elif k == "a": how |= 18 | END[0]
            elif k == "+": how |= 3
            elif k == "b": text = False
        if how & 2: self._may()
        f = self._d.open(self._path(path), how, _core.clock())
        if f == 6 and how & 2: raise OSError(13)
        return File(_ok(f), text)
    def ilistdir(self, path=""): return iter([(e[0], 0x4000 if e[1] else 0x8000, 0, e[2]) for e in _ok(self._d.list(self._path(path)))])
    def stat(self, path):
        e = _ok(self._d.find(self._path(path)))
        t = int(e[3]) - (946684800 if _core.board() == "ESP32" else 0)
        return (0x4000 if e[1] else 0x8000, 0, 0, 0, 0, 0, e[2], t, t, t)
    def statvfs(self, path="/"):
        bits, all, each, start = self._d.about()
        free = self._d.unused()
        if free < 0: raise OSError(ERRNO[-free])
        return each * 512, each * 512, all, free, free, 0, 0, 0, 0, 255
    def mkdir(self, path):
        self._may()
        _ok(self._d.make(self._path(path), _core.clock()))
    def rmdir(self, path):
        self._may()
        n = self._d.remove(self._path(path), True)
        if n == 5: raise OSError(20)
        _ok(n)
    def remove(self, path):
        self._may()
        n = self._d.remove(self._path(path), False)
        if n == 6: raise OSError(21)
        _ok(n)
    def rename(self, a, b):
        self._may()
        a, b = self._path(a), self._path(b)
        n = self._d.rename(a, b)
        if n == 4:  # (one of that name has to go first)
            self.remove(b)
            n = self._d.rename(a, b)
        _ok(n)
    def chdir(self, path):
        p = self._path(path)
        if not _ok(self._d.find(p))[1]: raise OSError(2)
        self._in = p.rstrip("/")
    def getcwd(self): return self._in or "/"
# ---- What is mounted
def _find(path):  # the one in which it lies, and where there
    best = None
    for at in _at:
        if (path == at or path[:len(at) + 1] == at + "/") and (best is None or len(at) > len(best)): best = at
    return (None, path) if best is None else (_at[best], path[len(best):] or "/")
def has(path): return _find(_card.plain(path))[0] is not None
def mount(what=None, path=None, readonly=False, mkfs=False):
    import os
    if what is None: return [(v, "/" + k) for k, v in _at.items()]
    if not hasattr(what, "mount"): what = VfsFat(what)
    at = path.strip("/")
    if not at or at in _at: raise OSError(1)
    what.mount(readonly, mkfs)
    if isinstance(what, VfsFat) and what._d is None:
        if at not in os.listdir("/"): os.mkdir(path)
    _at[at] = what
    _card.mounts([k for k, v in _at.items() if not isinstance(v, VfsFat) or v._d is not None])
def umount(path):
    for k, v in list(_at.items()):
        if v is path or isinstance(path, str) and k == path.strip("/"):
            v.umount()
            del _at[k]
            _card.mounts([k for k, v in _at.items() if not isinstance(v, VfsFat) or v._d is not None])
            return
    raise OSError(22)
# ---- What open() and os ask about files there
def open_(path, mode):
    fs, p = _find(path)
    return fs.open(p, mode)
def listdir(path): return [e[0] for e in ilistdir(path)]
def ilistdir(path):
    fs, p = _find(path)
    return fs.ilistdir(p)
def stat(path):
    fs, p = _find(path)
    return (0x4000, 0, 0, 0, 0, 0, 0, 0, 0, 0) if p == "/" else fs.stat(p)
def statvfs(path):
    fs, p = _find(_card.plain(path))
    return fs.statvfs(p)
def mkdir(path):
    fs, p = _find(path)
    fs.mkdir(p)
def rmdir(path):
    fs, p = _find(path)
    fs.rmdir(p)
def remove(path):
    fs, p = _find(path)
    fs.remove(p)
def rename(a, b):
    (f, p), (g, q) = _find(a), _find(b)
    if f is not g: raise OSError(1)
    f.rename(p, q)
def chdir(path):
    if not stat(path)[0] & 0x4000: raise OSError(2)
    _card.where(path)
)py", nullptr},

    // ---- The driver for a card at SPI pins that MicroPython's own library has. It lies on the board as a file, in Python.
    {"sdcard", kMicro, R"py(
import time, _card
_ONES = b"\xff"
class SDCard:
    def __init__(self, spi, cs, baudrate=1320000):
        self.spi, self.cs, self.cdv, self.sectors = spi, cs, 512, 0
        self.cmdbuf, self.dummybuf, self.tokenbuf = bytearray(6), bytearray(b"\xff" * 512), bytearray(1)
        self.dummybuf_memoryview = memoryview(self.dummybuf)
        _card.uses(spi, cs, 2)  # (the lab looks whether the wires lead there, as long as nobody has answered)
        self.init_card(baudrate)
        _card.uses(spi, cs, 1)
    def init_spi(self, baudrate): self.spi.init(baudrate=baudrate, phase=0, polarity=0)
    def init_card(self, baudrate):
        self.cs.init(self.cs.OUT, value=1)
        self.init_spi(100000)
        for k in range(16): self.spi.write(_ONES)  # (it needs its clocks before anybody selects it)
        for k in range(5):
            if self.cmd(0, 0, 0x95) == 1: break
        else: raise OSError("no SD card")
        r = self.cmd(8, 0x01AA, 0x87, 4)
        if r == 1: self.init_card_v2()
        elif r == 5: self.init_card_v1()
        else: raise OSError("couldn't determine SD card version")
        if self.cmd(9, 0, 0, 0, False) != 0: raise OSError("no response from SD card")
        csd = bytearray(16)
        self.readinto(csd)
        if csd[0] & 0xC0 == 0x40: self.sectors = (((csd[7] & 63) << 16 | csd[8] << 8 | csd[9]) + 1) * 1024
        elif csd[0] & 0xC0 == 0:
            size, mult = (csd[6] & 3) << 10 | csd[7] << 2 | csd[8] >> 6, (csd[9] & 3) << 1 | csd[10] >> 7
            self.sectors = ((size + 1) << (mult + 2 + (csd[5] & 15))) // 512
        else: raise OSError("SD card CSD format not supported")
        if self.cmd(16, 512, 0) != 0: raise OSError("can't set 512 block size")
        self.init_spi(baudrate)
    def init_card_v1(self):
        for k in range(100):
            time.sleep_ms(50)
            self.cmd(55, 0, 0)
            if self.cmd(41, 0, 0) == 0:
                self.cdv = 512
                return
        raise OSError("timeout waiting for v1 card")
    def init_card_v2(self):
        for k in range(100):
            time.sleep_ms(50)
            self.cmd(58, 0, 0, 4)
            self.cmd(55, 0, 0)
            if self.cmd(41, 0x40000000, 0) == 0:
                self.cmd(58, 0, 0, -4)  # (whether it counts in blocks or in bytes)
                self.cdv = 1 if self.tokenbuf[0] & 0x40 else 512
                return
        raise OSError("timeout waiting for v2 card")
    def cmd(self, cmd, arg, crc, final=0, release=True, skip1=False):
        spi, cs, b = self.spi, self.cs, self.cmdbuf
        cs(0)
        b[0], b[1], b[2], b[3], b[4], b[5] = 0x40 | cmd, arg >> 24 & 255, arg >> 16 & 255, arg >> 8 & 255, arg & 255, crc
        spi.write(b)
        if skip1: spi.readinto(self.tokenbuf, 0xFF)
        for k in range(100):
            spi.readinto(self.tokenbuf, 0xFF)
            r = self.tokenbuf[0]
            if not r & 0x80:
                if final < 0:
                    spi.readinto(self.tokenbuf, 0xFF)
                    final = -1 - final
                for j in range(final): spi.write(_ONES)
                if release:
                    cs(1)
                    spi.write(_ONES)
                return r
        cs(1)
        spi.write(_ONES)
        return -1
    def readinto(self, buf):
        spi, cs = self.spi, self.cs
        cs(0)
        for k in range(100):
            spi.readinto(self.tokenbuf, 0xFF)
            if self.tokenbuf[0] == 0xFE: break
            time.sleep_ms(1)
        else:
            cs(1)
            raise OSError("timeout waiting for response")
        ones = self.dummybuf_memoryview
        spi.write_readinto(ones if len(buf) == 512 else ones[:len(buf)], buf)
        spi.write(_ONES)
        spi.write(_ONES)
        cs(1)
        spi.write(_ONES)
    def write(self, token, buf):
        spi, cs = self.spi, self.cs
        cs(0)
        spi.read(1, token)
        spi.write(buf)
        spi.write(_ONES)
        spi.write(_ONES)
        if spi.read(1, 0xFF)[0] & 0x1F != 0x05:
            cs(1)
            spi.write(_ONES)
            return
        while spi.read(1, 0xFF)[0] == 0: pass
        cs(1)
        spi.write(_ONES)
    def write_token(self, token):
        spi, cs = self.spi, self.cs
        cs(0)
        spi.read(1, token)
        spi.write(_ONES)
        while spi.read(1, 0xFF)[0] == 0: pass
        cs(1)
        spi.write(_ONES)
    def readblocks(self, block_num, buf):
        self.spi.write(_ONES)  # (others may hang on the same wires)
        n = len(buf) // 512
        assert n and not len(buf) % 512, "Buffer length is invalid"
        if n == 1:
            if self.cmd(17, block_num * self.cdv, 0, 0, False) != 0:
                self.cs(1)
                raise OSError(5)
            return self.readinto(buf)
        if self.cmd(18, block_num * self.cdv, 0, 0, False) != 0:
            self.cs(1)
            raise OSError(5)
        mv = memoryview(buf)
        for k in range(n): self.readinto(mv[k * 512:(k + 1) * 512])
        if self.cmd(12, 0, 0xFF, 0, True, True): raise OSError(5)
    def writeblocks(self, block_num, buf):
        self.spi.write(_ONES)
        n = len(buf) // 512
        assert n and not len(buf) % 512, "Buffer length is invalid"
        if n == 1:
            if self.cmd(24, block_num * self.cdv, 0) != 0: raise OSError(5)
            return self.write(0xFE, buf)
        if self.cmd(25, block_num * self.cdv, 0) != 0: raise OSError(5)
        mv = memoryview(buf)
        for k in range(n): self.write(0xFC, mv[k * 512:(k + 1) * 512])
        self.write_token(0xFD)
    def ioctl(self, op, arg):
        if op == 4: return self.sectors
        if op == 5: return 512
)py", nullptr},

    // ---- SD.h. The Uno's: one block of the card is in its memory, and all files share it.
    {"_sd", kHere, R"py(
import _card, _cards, _core, _wires
from _sketch import Stream, Print, UNO
from _spi import SPI, fits
import _files
HOW = (0, 1.9e-6, 2.2e-5, 8.5e-7) if UNO else None  # whose manners; s between two bytes, for a call, for a byte of a file
_clock = [None]  # what dateTimeCallback() was given
def now():
    if _clock[0] is None: return 0
    d, t = [0], [0]
    _clock[0](d, t)
    return _card.seconds(d[0], t[0])
def good(x): return None if isinstance(x, int) else x
class SmallFile(Stream):
    def __init__(self, f=None, name=""): self.f, self.called, self.failed = f, name, 0
    def __bool__(self): return self.f is not None
    def send(self, b):
        self.failed = 1
        if self.f is None: return 0
        n = self.f.write(b, now())
        if self.f.error():
            self.f.forget()
            return 0
        self.failed = 0
        return n
    def getWriteError(self): return self.failed
    def clearWriteError(self): self.failed = 0
    def availableForWrite(self): return 0 if self.f is None else 512 - self.f.at() % 512
    def available(self): return 0 if self.f is None else min(32767, max(0, self.f.size() - self.f.at()))
    def read(self, to=None, n=0):
        if self.f is None: return -1 if to is None else 0
        b = self.f.read(1 if to is None else n)
        if b is None: self.f.forget()
        if to is None: return b[0] if b else -1
        if b is None: return -1
        to[0:len(b)] = b if isinstance(to, bytearray) else list(b)
        return len(b)
    def peek(self):
        b = self.f.read(1) if self.f else None
        if not b: return -1
        self.f.seek(self.f.at() - 1)
        return b[0]
    def seek(self, to): return self.f is not None and to <= self.f.size() and self.f.seek(to)
    def position(self): return self.f.at() if self.f else 0xffffffff
    def size(self): return self.f.size() if self.f else 0
    def flush(self):
        if self.f: self.f.sync(now())
    def close(self):
        f, self.f = self.f, None
        if f: f.sync(now())
    def name(self): return self.called
    def isDirectory(self): return self.f is not None and self.f.told()[1]
    def openNextFile(self, mode=1):
        e = good(self.f.next()) if self.f else None
        return SmallFile(good(self.f.open(e[5], mode | 256, now())), e[5]) if e else SmallFile()
    def rewindDirectory(self):
        if self.f: self.f.again()
def cut(path): return "/" + "/".join([p[:12] for p in path.split("/") if p])
class SmallCard:
    def __init__(self): self.drive = None
    def begin(self, a=10, b=None):
        SPI.begin()
        self.drive = None
        card = _card.card(13, 11, 12, a if b is None else b, fits(4000000 if b is None else a), HOW[0], HOW[1])
        card.start()
        if card.kind() == 0: return False
        drive = _card.drive(card, True, HOW[2], HOW[3])
        if drive.mount(True): return False
        self.drive = drive
        return True
    def end(self): self.drive = None
    def open(self, path, mode=1):
        if self.drive is None: return SmallFile()
        return SmallFile(good(self.drive.open(cut(path), mode | 768, now(), path)), path[path.rfind("/") + 1:][:12] or "/")
    def exists(self, path): return self.drive is not None and not isinstance(self.drive.find(cut(path)), int)
    def mkdir(self, path): return self.drive is not None and self.drive.make(cut(path), now(), path) in (0, 4)
    def remove(self, path): return self.drive is not None and self.drive.remove(cut(path), False) == 0
    def rmdir(self, path): return self.drive is not None and self.drive.remove(cut(path), True) == 0
# ---- What lies under it, for those who want to look at the card itself
class Sd2Card:
    def __init__(self): self.raw, self.bad = None, 0
    def init(self, rate=0, cs=10):
        SPI.begin()
        self.bad = 0
        self.raw = _card.card(13, 11, 12, cs, 8000000 >> min(6, rate), HOW[0], HOW[1])
        self.raw.start()
        return int(self.raw.kind() > 0)
    def type(self): return self.raw.kind() if self.raw else 0
    def errorCode(self): return self.bad or (self.raw.error()[0] if self.raw else 0)
    def errorData(self): return self.raw.error()[1] if self.raw else 0
    def cardSize(self): return self.raw.blocks() if self.raw else 0
    def setSckRate(self, rate):
        if rate > 6 or not self.raw: return 0
        self.raw.hertz(8000000 >> rate)
        return 1
    def setSpiClock(self, hz):
        if self.raw: self.raw.hertz(fits(hz))
        return 1
    def readBlock(self, n, to):
        b = self.raw.read(n) if self.raw else None
        if b is None: return 0
        to[0:512] = b if isinstance(to, bytearray) else list(b)
        return 1
    def writeBlock(self, n, b, blocking=1):
        if n == 0: self.bad = 0x12  # (the library guards what stands there)
        return int(n != 0 and self.raw is not None and self.raw.write(n, bytes([v & 255 for v in b[:512]])))
    def erase(self, a, b): return int(self.raw is not None and self.raw.erase(a, b))
class SdVolume:
    def __init__(self): self.drive = None
    def init(self, card, part=1):
        self.drive = None
        if not card.raw or card.raw.kind() == 0: return 0
        drive = _card.drive(card.raw, True, HOW[2], HOW[3])
        if drive.mount(): return 0
        self.drive = drive
        return 1
    def about(self, k): return self.drive.about()[k] if self.drive else 0
    def fatType(self): return self.about(0)
    def clusterCount(self): return self.about(1)
    def blocksPerCluster(self): return self.about(2)
class SdFile(Print):
    def __init__(self): self.f, self.drive, self.path, self.writeError = None, None, "", False
    def _open(self, drive, base, name, mode, path):
        if self.f is not None or base is None: return 0
        self.f, self.drive, self.path, self.writeError = good(base.open(name, mode | 256, now())), drive, path, False
        return int(self.f is not None)
    def openRoot(self, volume): return self._open(volume.drive, volume.drive, "/", 513, "")
    def open(self, folder, name, mode=3): return self._open(folder.drive, folder.f, name, mode, folder.path + "/" + name)
    def makeDir(self, folder, name): return int(self.f is None and folder.f is not None and folder.f.make(name, now()) == 0 and self.open(folder, name, 1) == 1)
    def isOpen(self): return int(self.f is not None)
    def isDir(self): return int(self.f is not None and self.f.told()[1])
    def isFile(self): return int(self.f is not None and not self.f.told()[1])
    def isRoot(self): return int(self.f is not None and self.path == "")
    def send(self, b):
        n = 0 if self.f is None else self.f.write(b, now())
        if n != len(b): self.writeError = True
        return n
    def read(self, to=None, n=0):
        b = self.f.read(1 if to is None else n) if self.f else None
        if to is None: return b[0] if b else -1
        if b is None: return -1
        to[0:len(b)] = b if isinstance(to, bytearray) else list(b)
        return len(b)
    def fileSize(self): return self.f.size() if self.f else 0
    def curPosition(self): return self.f.at() if self.f else 0
    def seekSet(self, to): return int(self.f is not None and to <= self.f.size() and self.f.seek(to))
    def seekCur(self, by): return self.seekSet(self.curPosition() + by)
    def seekEnd(self): return self.seekSet(self.fileSize())
    def rewind(self):
        if self.f: self.f.again() if self.f.told()[1] else self.f.seek(0)
    def sync(self, blocking=1): return int(self.f is not None and self.f.sync(now()) == 0)
    def close(self):
        good_ = self.sync()
        self.f = None
        return good_
    def truncate(self, n):
        if self.f is None or n > self.f.size(): return 0
        at = self.f.at()
        good_ = self.f.seek(n) and self.f.cut() == 0
        self.f.seek(min(at, n))
        return int(good_ and self.sync())
    def remove(self, folder=None, name=None):  # of this file, or SdFile::remove(folder, name)
        if isinstance(folder, str): folder, name = self, folder
        if folder is not None: return int(folder.f is not None and folder.f.remove(name, False) == 0)
        if self.f is None: return 0
        self.f = None
        return int(self.drive.remove(self.path, False) == 0)
    def rmDir(self):
        if self.f is None or self.drive.remove(self.path, True): return 0
        self.f = None
        return 1
    def ls(self, flags=0, indent=0):
        if not self.isDir(): return
        self.f.again()
        out = _card.serial()
        while True:
            e = good(self.f.next())
            if not e: break
            s = " " * indent + e[5] + ("/" if e[1] else "")
            if flags & 3: s += " " * (indent + 14 - len(s))
            if flags & 1: s += "%04d-%02d-%02d %02d:%02d:%02d" % _card.date(e[3])
            if flags & 2 and not e[1]: s += " " + str(e[2])
            if out: out.println(s)
            if flags & 4 and e[1]:
                inner = SdFile()
                if inner.open(self, e[5], 1): inner.ls(flags, indent + 2)
    @staticmethod
    def dateTimeCallback(f): _clock[0] = f
    @staticmethod
    def dateTimeCallbackCancel(): _clock[0] = None
# ---- The larger boards': the files of the card are files as all the others
class CardFS(_files.FS):
    def __init__(self):
        _files.FS.__init__(self, "/sd", 0, 0)
        self.card = self.vfs = None
    def begin(self, *how):  # select, Hz or the SPI bus, the other one of them, where it is mounted, how many files, is it to be formatted if there is none
        if self.on: return True
        cs, hz, bus = 17 if _files.PICO else 5, 4000000, SPI
        for k, x in enumerate(how[:3]):
            if k == 0: cs = x
            elif isinstance(x, int): hz = x
            else: bus = x
        if len(how) > 3: self.under = "/" + how[3].strip("/")
        if not _files.PICO: bus.begin()
        self.card = _card.card(bus.clk, bus.out, bus.back, cs, max(400000, hz), 2 if _files.PICO else 1, 1e-7)
        self.card.start()
        if self.card.kind() == 0: return False
        _cards.END[0] = 4
        drive = _card.drive(self.card, False, 2e-6, 1e-8, not _files.PICO)
        n = drive.mount()
        if n == 2 and len(how) > 5 and how[5]: n = drive.format(False)
        if n: return False
        self.vfs = _cards.VfsFat(self.card, drive)
        _cards.mount(self.vfs, self.under)
        self.on = True
        return True
    def end(self, *more):
        if self.on: _cards.umount(self.under)
        self.on, self.card = False, None
    def inside(self, path):
        import os
        try: return os.listdir(self.real(path))
        except OSError: return []
    def open(self, path, mode="r", create=False):
        if isinstance(mode, int): mode = "r" if not mode & 2 else "a" if mode & 5 == 4 else "a+" if mode & 4 else "w+"
        return _files.FS.open(self, path, mode, create)
    def rename(self, a, b): return not self.exists(b) and _files.FS.rename(self, a, b)
    def about(self, k): return self.vfs._d.about()[k] if self.on else 0
    def totalBytes(self): return self.about(1) * self.about(2) * 512
    def usedBytes(self): return (self.about(1) - max(0, self.vfs._d.unused())) * self.about(2) * 512 if self.on else 0
    def cardType(self): return (0, 2, 2, 3)[self.card.kind()] if self.card else 0
    def type(self): return self.card.kind() if self.card else 0
    def fatType(self): return self.about(0)
    def cardSize(self): return self.numSectors() * 512
    def numSectors(self): return self.card.blocks() if self.card else 0
    def sectorSize(self): return 512 if self.card else 0
    def readRAW(self, to, n):
        b = self.card.read(n) if self.card else None
        if b is None: return False
        to[0:512] = b if isinstance(to, bytearray) else list(b)
        return True
    def writeRAW(self, b, n): return self.card is not None and self.card.write(n, bytes([v & 255 for v in b[:512]]))
    def blockSize(self): return 512
    def totalBlocks(self): return self.about(1) * self.about(2)
    def size(self): return self.totalBytes()
    def size64(self): return self.totalBytes()
    def clusterSize(self): return self.about(2) * 512
    def blocksPerCluster(self): return self.about(2)
    def totalClusters(self): return self.about(1)
if UNO: File, SDClass = SmallFile, SmallCard
else: File, SDClass = _files.File, _files.FS if _files.CAM else CardFS
SDFS = SDClass
SD = _files.card if _files.CAM else SDClass()
)py", nullptr},
    {"sd_defines.h", kHere, "", "enum sdcard_type_t { CARD_NONE, CARD_MMC, CARD_SD, CARD_SDHC, CARD_UNKNOWN };\n"},
    {"SD.h", kHere, R"py(
from _sd import SD, SDFS, SDClass, File, Sd2Card, SdVolume, SdFile
)py", R"h(
#include <SPI.h>
#if defined(__AVR__)
#include <Stream.h>
#define O_READ 0x01
#define O_RDONLY 0x01
#define O_WRITE 0x02
#define O_WRONLY 0x02
#define O_RDWR 0x03
#define O_ACCMODE 0x03
#define O_APPEND 0x04
#define O_SYNC 0x08
#define O_CREAT 0x10
#define O_EXCL 0x20
#define O_TRUNC 0x40
#define FILE_READ O_READ
#define FILE_WRITE (O_READ | O_WRITE | O_CREAT | O_APPEND)
#define LS_DATE 1
#define LS_SIZE 2
#define LS_R 4
#define SPI_FULL_SPEED 0
#define SPI_HALF_SPEED 1
#define SPI_QUARTER_SPEED 2
#define SD_CHIP_SELECT_PIN 10
#define SD_CARD_TYPE_SD1 1
#define SD_CARD_TYPE_SD2 2
#define SD_CARD_TYPE_SDHC 3
#define FAT_DATE(year, month, day) (((year) - 1980) << 9 | (month) << 5 | (day))
#define FAT_TIME(hour, minute, second) ((hour) << 11 | (minute) << 5 | (second) >> 1)
#define SDFile File
#define SDFileSystem SD
#define SDFileSystemClass SDClass
namespace SDLib {
class File : public Stream {
public:
  File();
  operator bool();
  int read();
  int read(void* buffer, uint16_t n);
  int availableForWrite();
  bool seek(uint32_t to);
  uint32_t position();
  uint32_t size();
  void close();
  char* name();
  bool isDirectory();
  File openNextFile(uint8_t mode = 1);
  void rewindDirectory();
  int getWriteError();
  void clearWriteError();
};
class SDClass {
public:
  bool begin(uint8_t select = 10);
  bool begin(uint32_t clock, uint8_t select);
  void end();
  File open(const char* path, uint8_t mode = 1);
  File open(const String& path, uint8_t mode = 1);
  bool exists(const char* path);
  bool exists(const String& path);
  bool mkdir(const char* path);
  bool mkdir(const String& path);
  bool remove(const char* path);
  bool remove(const String& path);
  bool rmdir(const char* path);
  bool rmdir(const String& path);
};
}
class Sd2Card {
public:
  Sd2Card();
  uint8_t init(uint8_t rate = 0, uint8_t select = 10);
  uint8_t type();
  uint8_t errorCode();
  uint8_t errorData();
  uint32_t cardSize();
  uint8_t setSckRate(uint8_t rate);
  uint8_t setSpiClock(uint32_t clock);
  uint8_t readBlock(uint32_t block, uint8_t* to);
  uint8_t writeBlock(uint32_t block, const uint8_t* from, uint8_t blocking = 1);
  uint8_t erase(uint32_t first, uint32_t last);
};
class SdVolume {
public:
  SdVolume();
  uint8_t init(Sd2Card& card, uint8_t part = 1);
  uint8_t fatType();
  uint32_t clusterCount();
  uint8_t blocksPerCluster();
};
class SdFile : public Print {
public:
  SdFile();
  bool writeError;
  uint8_t openRoot(SdVolume& volume);
  uint8_t open(SdFile& folder, const char* name, uint8_t mode = 3);
  uint8_t makeDir(SdFile& folder, const char* name);
  uint8_t isOpen();
  uint8_t isDir();
  uint8_t isFile();
  uint8_t isRoot();
  int16_t read();
  int16_t read(void* buffer, uint16_t n);
  uint32_t fileSize();
  uint32_t curPosition();
  uint8_t seekSet(uint32_t to);
  uint8_t seekCur(uint32_t by);
  uint8_t seekEnd();
  void rewind();
  uint8_t sync(uint8_t blocking = 1);
  uint8_t close();
  uint8_t truncate(uint32_t size);
  uint8_t remove();
  static uint8_t remove(SdFile& folder, const char* name);
  uint8_t rmDir();
  void ls(uint8_t flags = 0, uint8_t indent = 0);
  static void dateTimeCallback(void (*clock)(uint16_t* date, uint16_t* time));
  static void dateTimeCallbackCancel();
};
extern SDClass SD;
#elif defined(ESP32)
#include <FS.h>
#include <sd_defines.h>
#if defined(BOARD_HAS_PSRAM)
#include <SD_MMC.h>
#endif
class SDFS : public FS {
public:
  bool begin(uint8_t select = 5);
  bool begin(uint8_t select, SPIClass& spi, uint32_t frequency = 4000000, const char* mountpoint = "/sd", uint8_t maxOpenFiles = 5, bool formatIfEmpty = false);
  void end();
  sdcard_type_t cardType();
  uint64_t cardSize();
  size_t numSectors();
  size_t sectorSize();
  uint64_t totalBytes();
  uint64_t usedBytes();
  bool readRAW(uint8_t* buffer, uint32_t sector);
  bool writeRAW(uint8_t* buffer, uint32_t sector);
};
extern SDFS SD;
#else
#include <FS.h>
#undef FILE_READ
#undef FILE_WRITE
#define O_READ 0x01
#define O_RDONLY 0x01
#define O_WRITE 0x02
#define O_WRONLY 0x02
#define O_RDWR 0x03
#define O_APPEND 0x04
#define O_CREAT 0x10
#define O_EXCL 0x20
#define O_TRUNC 0x40
#define FILE_READ 0x01
#define FILE_WRITE 0x17
#define SPI_FULL_SPEED 50000000
#define SPI_HALF_SPEED 16000000
class SDClass {
public:
  bool begin(uint8_t select);
  bool begin(uint8_t select, SPIClass& spi);
  bool begin(uint8_t select, uint32_t frequency);
  bool begin(uint8_t select, uint32_t frequency, SPIClass& spi);
  void end(bool endSPI = true);
  File open(const char* path, uint8_t mode = 1);
  File open(const String& path, uint8_t mode = 1);
  File open(const char* path, const char* mode);
  File open(const String& path, const char* mode);
  bool exists(const char* path);
  bool exists(const String& path);
  bool rename(const char* from, const char* to);
  bool rename(const String& from, const String& to);
  bool mkdir(const char* path);
  bool mkdir(const String& path);
  bool remove(const char* path);
  bool remove(const String& path);
  bool rmdir(const char* path);
  bool rmdir(const String& path);
  uint8_t type();
  uint8_t fatType();
  size_t blocksPerCluster();
  size_t totalClusters();
  size_t blockSize();
  size_t totalBlocks();
  size_t clusterSize();
  uint64_t size64();
  size_t size();
};
extern SDClass SD;
#endif
)h"},
};

}  // namespace

const std::vector<Book>& cardBooks() { return kBooks; }

}  // namespace ckt
