// =============================================================================
//  circuit/books_more.cpp  -  more of what comes with Python
// =============================================================================
//  Threads that a program derives its own from, queues, regular expressions, sums,
//  and small helpers that programs from elsewhere expect to find.
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int kPi = Book::Pi, kBoth = Book::Pi | Book::Micro;

const std::vector<Book> kBooks = {
    {"_sys", kBoth, R"py(
import _core
class _In:
    def readline(self, n=-1):
        return _core.typed()
    def read(self, n=None):
        if n is None:
            n = -1 if _core.big() else 1
        if n >= 0:
            return _core.typed(n)
        all = []  # all of it: until whoever writes it has done (at a terminal: Ctrl+D)
        while True:
            s = _core.typed()
            if s == "":
                return "".join(all)
            all.append(s)
    def readlines(self, hint=-1):
        if not _core.big():
            return [_core.typed()]
        return list(self)
    def __iter__(self):
        while True:
            s = _core.typed()
            if s == "":
                return
            yield s
    def _waits(self):
        return _core.waiting() > 0
    def fileno(self):
        return 0
    def isatty(self):
        if _core.big():
            import _linux
            return _linux.me()[4][0] == 0
        return True
    def close(self):
        pass
stdin = _In()
argv, path, modules, byteorder, maxunicode = _core.argv(), ["/home/pi"], {}, "little", 1114111
if _core.big():
    from collections import namedtuple
    version_info = namedtuple("version_info", "major minor micro releaselevel serial")(3, 13, 5, "final", 0)
    version, hexversion, executable = "3.13.5 (main, Jun 25 2025, 18:55:22) [GCC 14.2.0]", 51184112, "/usr/bin/python3"
    implementation = namedtuple("simple", "name version")("cpython", version_info)
    _at = _core.listed()
    if _at:  # started by the lab's Linux: as Python has it, with the program's own folder first
        path = [(_at[:_at.rfind("/")] or "/") if _at.startswith("/") else "", "/usr/lib/python313.zip", "/usr/lib/python3.13", "/usr/lib/python3.13/lib-dynload",
                "/usr/local/lib/python3.13/dist-packages", "/usr/lib/python3/dist-packages"]
    def getsizeof(x, default=0):
        return 56 + 8 * len(x) if isinstance(x, (list, tuple, dict, set)) else 49 + len(x) if isinstance(x, (str, bytes, bytearray)) else 28
    def getrecursionlimit():
        return 1000
    def setrecursionlimit(n):
        pass
    def getdefaultencoding():
        return "utf-8"
else:
    from collections import namedtuple
    version_info, version = (3, 4, 0), "3.4.0; MicroPython v1.26.0 on 2025-08-09"
    implementation = namedtuple("implementation", "name version _machine _mpy")("micropython", (1, 26, 0, ""), {"ESP32": "Generic ESP32 module with ESP32"}.get(_core.board(), "Raspberry Pi Pico with RP2040"), 4870)
)py", nullptr},
    {"select", kBoth, R"py(
import time, _core, _net
POLLIN, POLLPRI, POLLOUT, POLLERR, POLLHUP, POLLRDHUP, POLLNVAL = 1, 2, 4, 8, 16, 8192, 32
EPOLLIN, EPOLLOUT, EPOLLERR, EPOLLHUP, EPOLLET, EPOLLONESHOT = 1, 4, 8, 16, 1 << 31, 1 << 30
def _in(x):  # whether there is something to read
    f = getattr(x, "any", None) or getattr(x, "in_waiting", 0)
    return (f() if callable(f) else f) > 0
def _end(x):  # of a conversation in the network; -1: it is something else
    if type(x) is int:
        return x if x > 0 else -1
    k = getattr(x, "_k", None)
    if k is None and _core.big() and hasattr(x, "fileno") and not hasattr(x, "in_waiting"):
        k = x.fileno()
    return -1 if type(k) is not int else k if k > 0 else 0
class poll:
    def __init__(self):
        self._all = []
    def register(self, x, mask=5):
        self.unregister(x)
        self._all.append([x, mask])
    def modify(self, x, mask):
        self.register(x, mask)
    def unregister(self, x):
        self._all = [p for p in self._all if p[0] is not x and p[0] != x]
    def poll(self, timeout=None, most=-1):
        end = None if timeout is None or timeout < 0 else time.monotonic() + timeout / 1000
        ends = [(_end(x), mask & 1 | (mask & 4) >> 1) for x, mask in self._all]
        nets, others = any(k >= 0 for k, m in ends), any(k < 0 for k, m in ends)
        while True:
            left = None if end is None else max(end - time.monotonic(), 0)
            now = _net.wait([e if e[0] >= 0 else (0, 0) for e in ends], (0 if left == 0 else 0.001) if others else left) if nets else [0] * len(ends)
            r = []
            for i in range(len(ends)):
                x, mask = self._all[i]
                if ends[i][0] < 0:
                    is_ = (1 if mask & 1 and _in(x) else 0) | mask & 4
                else:
                    is_ = (now[i] & 1 | (now[i] & 2) << 1) & mask | (24 if now[i] & 4 else 0)
                if is_:
                    r.append((ends[i][0] if _core.big() and ends[i][0] > 0 else x, is_))
            if r or left == 0 or (nets and not others):
                return r if most < 0 else r[:most]
            if not nets:
                time.sleep(0.001 if left is None else min(left, 0.001))
    def ipoll(self, timeout=None, flags=0):
        return iter(self.poll(timeout))
class epoll(poll):
    def __init__(self, sizehint=-1, flags=0):
        super().__init__()
    def poll(self, timeout=None, maxevents=-1):
        return super().poll(None if timeout is None else timeout * 1000, maxevents)
    def close(self):
        self._all = []
def select(r, w, x, timeout=None):
    r, w = list(r), list(w)
    p, all = poll(), r + [k for k in w if k not in r]
    p._all = [[k, (1 if k in r else 0) | (4 if k in w else 0)] for k in all]
    got = {}
    for k, m in p.poll(None if timeout is None else timeout * 1000):
        got[k if type(k) is int else id(k)] = m
    def of(k, mask):
        return (got.get(_end(k), 0) or got.get(id(k), 0)) & mask
    return [k for k in r if of(k, 25)], [k for k in w if of(k, 28)], []
)py", nullptr},
    {"uselect", Book::Micro, "from select import *\n", nullptr},
    {"_os", kBoth, R"py(
import _core
from random import getrandbits as _bits
def urandom(n):
    return bytes([_bits(8) for _ in range(n)])
def sync():
    pass
def _load(fp):  # json.load() from something that is no file of the lab's own
    import json
    return json.loads(fp.read())
def _dump(fp, s):
    fp.write(s)
if _core.big():
    import os.path
    from collections import namedtuple
    name, linesep, curdir, pardir, extsep, pathsep, devnull = "posix", "\n", ".", "..", ".", ":", "/dev/null"
    F_OK, R_OK, W_OK, X_OK = 0, 4, 2, 1
    environ = dict([e.split("=", 1) for e in _core.environ()])
    def getenv(key, default=None):
        return environ.get(key, default)
    def putenv(key, value):
        environ[key] = value
    def unsetenv(key):
        environ.pop(key, None)
    stat_result = namedtuple("stat_result", "st_mode st_ino st_dev st_nlink st_uid st_gid st_size st_atime st_mtime st_ctime")
    def _stat(t):
        return stat_result(*t)
    def chown(path, uid, gid):
        import os
        os.stat(path)
        if not _core.root():
            raise PermissionError(1, "Operation not permitted: %r" % path)
    def getpid():
        return _core.pid()
    def getppid():
        import _linux
        return _linux.me()[1]
    def getuid():
        return 0 if _core.root() else 1000
    geteuid = getgid = getegid = getuid
    def getlogin():
        return "pi"
    def umask(mask):
        return 0o022
    def cpu_count():
        return 4
    def isatty(fd):
        return True
    def kill(pid, sig):
        import _signal
        _signal.raise_signal(sig)
    def fspath(p):
        return p if isinstance(p, (str, bytes)) else p.__fspath__()
    def uname():
        try:
            with open("/proc/sys/kernel/osrelease") as f: release = f.read().strip()
            with open("/etc/hostname") as f: node = f.read().strip()
        except OSError: release, node = "6.12.47+rpt-rpi-v8", "raspberrypi"
        return namedtuple("uname_result", "sysname nodename release version machine")("Linux", node, release, "#1 SMP PREEMPT Debian 1:6.12.47-1+rpt1 (2025-09-16)", "aarch64")
    def getloadavg():
        try:
            with open("/proc/loadavg") as f: p = f.read().split()
            return float(p[0]), float(p[1]), float(p[2])
        except (OSError, ValueError, IndexError): return 0.12, 0.08, 0.05
    def get_terminal_size(fd=1):
        if _core.big():
            import _linux
            if fd not in (0, 1, 2) or _linux.me()[4][fd] != 0:  # (it goes to a file or into a pipe: that has no size)
                raise OSError(25, "Inappropriate ioctl for device")
            return namedtuple("terminal_size", "columns lines")(*_linux.window())
        return namedtuple("terminal_size", "columns lines")(80, 24)
    def popen(cmd, mode="r", buffering=-1):
        import _shell
        return _shell.popen(cmd, mode)
    def walk(top, topdown=True, onerror=None, followlinks=False):
        import os
        inside = [(n, os.path.isdir(os.path.join(top, n))) for n in os.listdir(top)]
        folders = [n for n, f in inside if f]
        if topdown:
            yield top, folders, [n for n, f in inside if not f]
        for n in folders:
            for x in walk(os.path.join(top, n), topdown):
                yield x
        if not topdown:
            yield top, folders, [n for n, f in inside if not f]
else:
    from _cards import mount, umount, VfsFat
    from collections import namedtuple
    def uname():
        esp = _core.board() == "ESP32"
        return namedtuple("uname_result", "sysname nodename release version machine")(*(("esp32", "esp32") if esp else ("rp2", "rp2")), "1.26.0", "v1.26.0 on 2025-08-09 (GNU 14.2.0 MinSizeRel)", "Generic ESP32 module with ESP32" if esp else "Raspberry Pi Pico with RP2040")
    def statvfs(path):
        import _cards
        return _cards.statvfs(path) if _cards.has(path) else (4096, 4096, 352, 340, 340, 0, 0, 0, 0, 255)
    def ilistdir(path=""):
        import os, _cards, _card
        if _cards.has(path):
            return _cards.ilistdir(_card.plain(path))
        def one(n):
            s = os.stat(path.rstrip("/") + "/" + n if path else n)
            return n, s[0], 0, s[6]
        return iter([one(n) for n in os.listdir(path)])
    def dupterm(stream, index=0):
        return None
)py", nullptr},
    {"_os.path", kPi, R"py(
sep, altsep, curdir, pardir = "/", None, ".", ".."
def isabs(p):
    return p[:1] == "/"
def split(p):
    i = p.rfind("/") + 1
    head = p[:i]
    return head.rstrip("/") or head, p[i:]
def expanduser(p):
    return "/home/pi" + p[1:] if p == "~" or p[:2] == "~/" else p
def expandvars(p):
    return p.replace("$HOME", "/home/pi").replace("${HOME}", "/home/pi")
def normpath(p):
    out = []
    for x in p.split("/"):
        if x == ".." and out and out[-1] != "..":
            out.pop()
        elif x not in ("", ".") and not (x == ".." and p[:1] == "/"):
            out.append(x)
    return ("/" if p[:1] == "/" else "") + "/".join(out) or "."
def realpath(p, strict=False):
    return normpath(p if isabs(p) else "/home/pi/" + p)
def relpath(p, start="."):
    a, b = [x for x in realpath(start).split("/") if x], [x for x in realpath(p).split("/") if x]
    n = 0
    while n < len(a) and n < len(b) and a[n] == b[n]:
        n += 1
    return "/".join([".."] * (len(a) - n) + b[n:]) or "."
def islink(p):
    return False
ismount = islink
def lexists(p):
    import os
    return os.path.exists(p)
def getmtime(p):
    import os
    return os.stat(p).st_mtime
getatime = getctime = getmtime
def samefile(a, b):
    return realpath(a) == realpath(b)
def commonprefix(all):
    if not all:
        return ""
    a, b = min(all), max(all)
    n = 0
    while n < len(a) and n < len(b) and a[n] == b[n]:
        n += 1
    return a[:n]
def commonpath(all):
    rows = [[x for x in p.split("/") if x] for p in all]
    n = 0
    while all and n < min([len(r) for r in rows]) and len({r[n] for r in rows}) == 1:
        n += 1
    return ("/" if all[0][:1] == "/" else "") + "/".join(rows[0][:n])
)py", nullptr},
    {"_io", kPi, R"py(
class IOBase:
    closed = False
    def close(self): self.closed = True
    def flush(self): pass
    def readable(self): return False
    def writable(self): return False
    def seekable(self): return False
    def isatty(self): return False
    def __enter__(self): return self
    def __exit__(self, *e): self.close()
    def __iter__(self): return self
    def __next__(self):
        line = self.readline()
        if not line:
            raise StopIteration
        return line
class RawIOBase(IOBase): pass
class BufferedIOBase(IOBase): pass
class TextIOBase(IOBase): pass
)py", nullptr},
    {"_time", kPi, R"py(
timezone, altzone, daylight, tzname = 0, 0, 0, ("UTC", "UTC")
def asctime(t=None):
    from time import strftime, localtime
    t = t or localtime()
    return strftime("%a %b ", t) + "%2d " % t[2] + strftime("%H:%M:%S %Y", t)
def process_time():
    import _linux
    return _linux.spent()[0]
thread_time = process_time
def process_time_ns():
    return int(process_time() * 1e9)
def strptime(text, format="%a %b %d %H:%M:%S %Y"):
    from datetime import datetime
    return datetime.strptime(text, format).timetuple()
)py", nullptr},
    {"_math", kPi, R"py(
def comb(n, k):
    if n < 0 or k < 0:
        raise ValueError("n must be a non-negative integer" if n < 0 else "k must be a non-negative integer")
    r = 1
    for i in range(min(k, n - k)):
        r = r * (n - i) // (i + 1)
    return r if k <= n else 0
def perm(n, k=None):
    r = 1
    for i in range(n if k is None else k):
        r *= n - i
    return r
def prod(it, start=1):
    for x in it:
        start *= x
    return start
def isqrt(n):
    if n < 0:
        raise ValueError("isqrt() argument must be nonnegative")
    r = int(n ** 0.5)
    while r * r > n:
        r -= 1
    while (r + 1) * (r + 1) <= n:
        r += 1
    return r
def lcm(*all):
    from math import gcd
    r = 1
    for x in all:
        if x == 0:
            return 0
        r = abs(r * x) // gcd(r, x)
    return r
def dist(p, q):
    return sum([(a - b) ** 2 for a, b in zip(p, q)]) ** 0.5
def sumprod(p, q):
    return sum([a * b for a, b in zip(p, q)])
def modf(x):
    w = float(int(x))
    return x - w, w
def frexp(x):
    from math import log2, floor
    if x == 0:
        return 0.0, 0
    e = floor(log2(abs(x))) + 1
    m = x / 2.0 ** e
    return (m / 2, e + 1) if abs(m) >= 1 else (m * 2, e - 1) if abs(m) < 0.5 else (m, e)
def ulp(x):
    return 2.0 ** (frexp(abs(x))[1] - 53) if x else 5e-324
)py", nullptr},
    {"_random", kPi, R"py(
import _core, math
def expovariate(lambd=1.0):
    import random
    return -math.log(1.0 - random.random()) / lambd
def normalvariate(mu=0.0, sigma=1.0):
    import random
    return random.gauss(mu, sigma)
def lognormvariate(mu=0.0, sigma=1.0):
    return math.exp(normalvariate(mu, sigma))
def triangular(low=0.0, high=1.0, mode=None):
    import random
    u, c = random.random(), 0.5 if mode is None else (mode - low) / (high - low)
    if u > c:
        u, c, low, high = 1.0 - u, 1.0 - c, high, low
    return low + (high - low) * math.sqrt(u * c)
def randbytes(n):
    import random
    return bytes([random.getrandbits(8) for _ in range(n)])
def getstate():
    return _core.seed()
def setstate(s):
    _core.seed(s)
class Random:  # with numbers of its own
    def __init__(self, x=None):
        self.seed(x)
    def seed(self, x=None):
        import random
        was = _core.seed()
        if x is not None:
            random.seed(x if isinstance(x, int) else hash(x))
        else:
            random.random()
        self._s = _core.seed(was)
    def __getattr__(self, name):
        import random
        f = getattr(random, name)
        def own(*a, **k):
            was = _core.seed(self._s)
            try:
                return f(*a, **k)
            finally:
                self._s = _core.seed(was)
        return own
SystemRandom = Random
)py", nullptr},
    {"_statistics", kPi, R"py(
from collections import namedtuple
def _row(data, least=1):
    v = list(data)
    if len(v) < least:
        import statistics
        raise statistics.StatisticsError("no data points" if least == 1 else "at least two data points are needed")
    return v
def fmean(data, weights=None):
    v = _row(data)
    return sum(v) / len(v) if weights is None else sum([a * b for a, b in zip(v, weights)]) / sum(weights)
def _squares(v, n):
    m = sum(v) / len(v)
    r = sum([(x - m) ** 2 for x in v]) / n
    return int(r) if r == int(r) and all([isinstance(x, int) for x in v]) else r
def variance(data, xbar=None):
    v = _row(data, 2)
    return _squares(v, len(v) - 1)
def pvariance(data, mu=None):
    v = _row(data)
    return _squares(v, len(v))
def pstdev(data, mu=None):
    return pvariance(data) ** 0.5
def median_low(data):
    v = sorted(_row(data))
    return v[(len(v) - 1) // 2]
def median_high(data):
    v = sorted(_row(data))
    return v[len(v) // 2]
def multimode(data):
    n = {}
    for x in data:
        n[x] = n.get(x, 0) + 1
    return [x for x in n if n[x] == max(n.values())]
def mode(data):
    return multimode(_row(data))[0]
def geometric_mean(data):
    from math import exp, log
    v = _row(data)
    return exp(sum([log(x) for x in v]) / len(v))
def harmonic_mean(data, weights=None):
    v = _row(data)
    return len(v) / sum([1 / x for x in v])
def quantiles(data, n=4, method="exclusive"):
    v = sorted(_row(data, 2))
    out, ld = [], len(v)
    for i in range(1, n):
        m = ld + 1 if method == "exclusive" else ld - 1
        j = i * m // n
        if method == "exclusive":
            j = 1 if j < 1 else ld - 1 if j > ld - 1 else j
            d = i * m - j * n
            out.append((v[j - 1] * (n - d) + v[j] * d) / n)
        else:
            d = i * m - j * n
            out.append((v[j] * (n - d) + (v[j + 1] * d if d else 0)) / n)
    return out
def covariance(x, y):
    x, y = _row(x, 2), list(y)
    a, b = sum(x) / len(x), sum(y) / len(y)
    return sum([(p - a) * (q - b) for p, q in zip(x, y)]) / (len(x) - 1)
def correlation(x, y):
    x, y = list(x), list(y)
    return covariance(x, y) / (variance(x) * variance(y)) ** 0.5
def linear_regression(x, y, proportional=False):
    x, y = list(x), list(y)
    k = sum([p * q for p, q in zip(x, y)]) / sum([p * p for p in x]) if proportional else covariance(x, y) / variance(x)
    return namedtuple("LinearRegression", "slope intercept")(k, 0.0 if proportional else sum(y) / len(y) - k * sum(x) / len(x))
)py", nullptr},
    {"_struct", kPi, R"py(
import struct as _s
class Struct:
    def __init__(self, format):
        self.format, self.size = format, _s.calcsize(format)
    def pack(self, *v):
        return _s.pack(self.format, *v)
    def unpack(self, b):
        return _s.unpack(self.format, b)
    def unpack_from(self, b, offset=0):
        return _s.unpack_from(self.format, b, offset)
    def pack_into(self, b, offset, *v):
        _s.pack_into(self.format, b, offset, *v)
    def iter_unpack(self, b):
        return iter([_s.unpack_from(self.format, b, i) for i in range(0, len(b), self.size)])
)py", nullptr},
    {"re", kBoth | Book::Sketch, R"py(
import _re
I = IGNORECASE = 2
M = MULTILINE = 8
S = DOTALL = 16
U = UNICODE = 32
X = VERBOSE = 64
A = ASCII = 256
class error(Exception):
    pass
class Match:
    def __init__(self, re, string, at, pos, endpos):
        self.re, self.string, self._at, self.pos, self.endpos = re, string, at, pos, endpos
    def _n(self, g):
        if isinstance(g, str):
            if g not in self.re.groupindex:
                raise IndexError("no such group")
            g = self.re.groupindex[g]
        if not 0 <= g <= self.re.groups:
            raise IndexError("no such group")
        return g
    def _of(self, g, other=None):
        g = 2 * self._n(g)
        return other if self._at[g] < 0 else self.string[self._at[g]:self._at[g + 1]]
    def group(self, *which):
        if not which:
            return self._of(0)
        return self._of(which[0]) if len(which) == 1 else tuple([self._of(g) for g in which])
    def __getitem__(self, g):
        return self._of(g)
    def groups(self, default=None):
        return tuple([self._of(g, default) for g in range(1, self.re.groups + 1)])
    def groupdict(self, default=None):
        return {n: self._of(g, default) for n, g in self.re.groupindex.items()}
    def start(self, g=0):
        return self._at[2 * self._n(g)]
    def end(self, g=0):
        return self._at[2 * self._n(g) + 1]
    def span(self, g=0):
        return self.start(g), self.end(g)
    @property
    def lastindex(self):
        return self._at[-1] or None
    @property
    def lastgroup(self):
        for n, g in self.re.groupindex.items():
            if g == self.lastindex:
                return n
        return None
    def expand(self, template):
        return _filled(_pieces(self.re, template), self)
    def __repr__(self):
        return "<re.Match object; span=(%d, %d), match=%r>" % (self._at[0], self._at[1], self._of(0))
def _pieces(p, t):  # of what is put in: texts, and numbers of groups
    raw = isinstance(t, bytes)
    if raw:
        t = t.decode("latin-1")
    out, i, s = [], 0, ""
    while i < len(t):
        c = t[i]
        i += 1
        if c != "\\" or i >= len(t):
            s += c
            continue
        c = t[i]
        i += 1
        if c.isdigit() or c == "g":
            if c == "g":
                z = t.find(">", i)
                if t[i:i + 1] != "<" or z < 0:
                    raise error("missing group name")
                g, i = t[i + 1:z], z + 1
                if not g.isdigit() and g not in p.groupindex:
                    raise IndexError("unknown group name " + repr(g))
                g = int(g) if g.isdigit() else p.groupindex[g]
            elif c == "0":
                s += "\0"
                continue
            else:
                g = int(c)
                if i < len(t) and t[i].isdigit():
                    g, i = g * 10 + int(t[i]), i + 1
            if g > p.groups:
                raise error("invalid group reference %d at position %d" % (g, i - 1))
            out.append(s)
            out.append(g)
            s = ""
        elif c in "nrtfav\\":
            s += {"n": "\n", "r": "\r", "t": "\t", "f": "\f", "a": "\a", "v": "\v", "\\": "\\"}[c]
        elif c.isalpha():
            raise error("bad escape \\" + c)
        else:
            s += "\\" + c
    out.append(s)
    return [x.encode("latin-1") for x in out if x != ""] if raw and all([isinstance(x, str) for x in out]) else [x.encode("latin-1") if raw and isinstance(x, str) else x for x in out]
def _filled(pieces, m):
    none = b"" if isinstance(m.string, bytes) else ""
    return none.join([m._of(x, none) if isinstance(x, int) else x for x in pieces])
class Pattern:
    def __init__(self, text, flags):
        try:
            self._p, self.groups, self.groupindex, self.flags = _re.compile(text, flags)
        except ValueError as e:
            raise error(str(e))
        if isinstance(text, str):
            self.flags |= 32
        self.pattern = text
    def _find(self, s, pos, end, how):
        at = _re.find(self._p, s, pos, end, how)
        return None if at is None else Match(self, s, at, pos, len(s) if end is None else end)
    def search(self, string, pos=0, endpos=None):
        return self._find(string, pos, endpos, 0)
    def match(self, string, pos=0, endpos=None):
        return self._find(string, pos, endpos, 1)
    def fullmatch(self, string, pos=0, endpos=None):
        return self._find(string, pos, endpos, 2)
    def finditer(self, string, pos=0, endpos=None):
        how = 0
        while True:
            m = self._find(string, pos, endpos, how)
            if m is None:
                return
            yield m
            pos = m._at[1]
            how = 4 if m._at[0] == pos else 0
    def _all(self, string, pos=0, endpos=None, most=0):
        out, how = [], 0
        while not most or len(out) < most:
            m = self._find(string, pos, endpos, how)
            if m is None:
                break
            out.append(m)
            pos = m._at[1]
            how = 4 if m._at[0] == pos else 0
        return out
    def findall(self, string, pos=0, endpos=None):
        none = b"" if isinstance(string, bytes) else ""
        return [m._of(self.groups, none) if self.groups < 2 else m.groups(none) for m in self._all(string, pos, endpos)]
    def subn(self, repl, string, count=0):
        out, at, all = [], 0, self._all(string, most=count)
        ready = None if callable(repl) else _pieces(self, repl)
        for m in all:
            out.append(string[at:m._at[0]])
            out.append(repl(m) if ready is None else _filled(ready, m))
            at = m._at[1]
        out.append(string[at:])
        return (b"" if isinstance(string, bytes) else "").join(out), len(all)
    def sub(self, repl, string, count=0):
        return self.subn(repl, string, count)[0]
    def split(self, string, maxsplit=0):
        out, at = [], 0
        for m in self._all(string, most=maxsplit):
            out.append(string[at:m._at[0]])
            out.extend(m.groups())
            at = m._at[1]
        out.append(string[at:])
        return out
    def __repr__(self):
        f = "|".join(["re." + n for b, n in ((2, "IGNORECASE"), (8, "MULTILINE"), (16, "DOTALL"), (64, "VERBOSE")) if self.flags & b])
        return "re.compile(%r%s)" % (self.pattern, ", " + f if f else "")
_known = {}
def compile(pattern, flags=0):
    if isinstance(pattern, Pattern):
        return pattern
    p = _known.get((pattern, flags))
    if p is None:
        if len(_known) > 60:
            _known.clear()
        p = _known[(pattern, flags)] = Pattern(pattern, flags)
    return p
def search(pattern, string, flags=0):
    return compile(pattern, flags).search(string)
def match(pattern, string, flags=0):
    return compile(pattern, flags).match(string)
def fullmatch(pattern, string, flags=0):
    return compile(pattern, flags).fullmatch(string)
def findall(pattern, string, flags=0):
    return compile(pattern, flags).findall(string)
def finditer(pattern, string, flags=0):
    return compile(pattern, flags).finditer(string)
def sub(pattern, repl, string, count=0, flags=0):
    return compile(pattern, flags).sub(repl, string, count)
def subn(pattern, repl, string, count=0, flags=0):
    return compile(pattern, flags).subn(repl, string, count)
def split(pattern, string, maxsplit=0, flags=0):
    return compile(pattern, flags).split(string, maxsplit)
def escape(s):
    return "".join(["\\" + c if c in "()[]{}?*+-|^$\\.&~# \t\n\r\v\f" else c for c in s])
def purge():
    _known.clear()
)py", nullptr},
    {"ure", Book::Micro, "from re import *\n", nullptr},
    {"cmath", kBoth, R"py(
import math
from math import pi, e, inf, nan, tau
def phase(z):
    z = complex(z)
    return math.atan2(z.imag, z.real)
def polar(z):
    return abs(complex(z)), phase(z)
def rect(r, phi):
    return complex(r * math.cos(phi), r * math.sin(phi))
def exp(z):
    z = complex(z)
    return rect(math.exp(z.real), z.imag)
def log(z, base=None):
    z = complex(z)
    if z == 0:
        raise ValueError("math domain error")
    r = complex(math.log(abs(z)), phase(z))
    return r if base is None else r / log(base)
def log10(z):
    return log(z) / math.log(10)
def sqrt(z):
    z = complex(z)
    r = abs(z)
    if r == 0:
        return complex(0, z.imag)
    a = math.sqrt((r + abs(z.real)) / 2)
    b = abs(z.imag) / (2 * a)
    return complex(a, math.copysign(b, z.imag)) if z.real >= 0 else complex(b, math.copysign(a, z.imag))
def sinh(z):
    z = complex(z)
    return complex(math.sinh(z.real) * math.cos(z.imag), math.cosh(z.real) * math.sin(z.imag))
def cosh(z):
    z = complex(z)
    return complex(math.cosh(z.real) * math.cos(z.imag), math.sinh(z.real) * math.sin(z.imag))
def tanh(z):
    return sinh(z) / cosh(z)
def sin(z):
    z = complex(z)
    return complex(math.sin(z.real) * math.cosh(z.imag), math.cos(z.real) * math.sinh(z.imag))
def cos(z):
    z = complex(z)
    return complex(math.cos(z.real) * math.cosh(z.imag), -math.sin(z.real) * math.sinh(z.imag))
def tan(z):
    return sin(z) / cos(z)
def asinh(z):
    return log(z + sqrt(z * z + 1))
def acosh(z):
    return log(z + sqrt(z + 1) * sqrt(z - 1))
def atanh(z):
    return (log(1 + z) - log(1 - z)) / 2
def asin(z):
    return -1j * asinh(1j * z)
def acos(z):
    return pi / 2 - asin(z)
def atan(z):
    return -1j * atanh(1j * z)
def isnan(z):
    z = complex(z)
    return math.isnan(z.real) or math.isnan(z.imag)
def isinf(z):
    z = complex(z)
    return math.isinf(z.real) or math.isinf(z.imag)
def isfinite(z):
    return not isnan(z) and not isinf(z)
def isclose(a, b, rel_tol=1e-09, abs_tol=0.0):
    return a == b or abs(a - b) <= max(rel_tol * max(abs(complex(a)), abs(complex(b))), abs_tol)
)py", nullptr},
    {"hashlib", kBoth | Book::Sketch, R"py(
import _re
from binascii import hexlify
algorithms_available = algorithms_guaranteed = {"md5", "sha1", "sha224", "sha256", "sha384", "sha512"}
_SIZE = {"md5": 16, "sha1": 20, "sha224": 28, "sha256": 32, "sha384": 48, "sha512": 64}
class _Sum:
    def __init__(self, name, data):
        self.name, self.digest_size, self.block_size, self._d, self._h, self._n = name, _SIZE[name], 128 if name in ("sha384", "sha512") else 64, bytearray(), b"", 0
        self.update(data)
    def update(self, data):
        self._d.extend(data)
        n = len(self._d) // 128 * 128
        if n > 1000:
            self._h = _re.stir(self.name, bytes(self._d[:n]), self._h)
            self._d, self._n = self._d[n:], self._n + n
    def digest(self):
        return _re.digest(self.name, bytes(self._d), self._h, self._n)
    def hexdigest(self):
        return hexlify(self.digest()).decode()
    def copy(self):
        s = _Sum(self.name, self._d)
        s._h, s._n = self._h, self._n
        return s
def new(name, data=b"", **more):
    name = name.lower().replace("-", "")
    if name not in _SIZE:
        raise ValueError("unsupported hash type " + name)
    return _Sum(name, data)
def md5(data=b"", **more):
    return _Sum("md5", data)
def sha1(data=b"", **more):
    return _Sum("sha1", data)
def sha224(data=b"", **more):
    return _Sum("sha224", data)
def sha256(data=b"", **more):
    return _Sum("sha256", data)
def sha384(data=b"", **more):
    return _Sum("sha384", data)
def sha512(data=b"", **more):
    return _Sum("sha512", data)
)py", nullptr},
    {"uhashlib", Book::Micro, "from hashlib import *\n", nullptr},
    {"zlib", Book::Pi, R"py(
import _arrays
from binascii import crc32
DEFLATED, MAX_WBITS, DEF_MEM_LEVEL, DEF_BUF_SIZE = 8, 15, 8, 16384
Z_NO_COMPRESSION, Z_BEST_SPEED, Z_BEST_COMPRESSION, Z_DEFAULT_COMPRESSION = 0, 1, 9, -1
Z_DEFAULT_STRATEGY, Z_FILTERED, Z_HUFFMAN_ONLY, Z_RLE, Z_FIXED = 0, 1, 2, 3, 4
Z_NO_FLUSH, Z_PARTIAL_FLUSH, Z_SYNC_FLUSH, Z_FULL_FLUSH, Z_FINISH = 0, 1, 2, 3, 4
ZLIB_VERSION = ZLIB_RUNTIME_VERSION = "1.3.1"
class error(Exception):
    pass
def adler32(data, value=1):
    return _arrays.adler(bytes(data), value)
def _little(n):
    return bytes([n & 255, n >> 8 & 255, n >> 16 & 255, n >> 24 & 255])
def compress(data, level=-1, wbits=MAX_WBITS):
    data = bytes(data)
    if level < -1 or level > 9:
        raise error("Bad compression level")
    packed = _arrays.packed(data)
    if wbits < 0:
        return packed
    if wbits > 15:
        return b"\x1f\x8b\x08\x00\x00\x00\x00\x00\x00\xff" + packed + _little(crc32(data)) + _little(len(data))
    sum = adler32(data)
    return (b"\x78\x01" if level in (0, 1) else b"\x78\xda" if level > 6 else b"\x78\x9c") + packed + bytes([sum >> 24, sum >> 16 & 255, sum >> 8 & 255, sum & 255])
_SHORT = "Error -5 while decompressing data: incomplete or truncated stream"
_WRONG = "Error -3 while decompressing data: "
def _all(data, wbits):
    """What is in it, and what comes after it."""
    if wbits > 40:
        wbits = 31 if data[:2] == b"\x1f\x8b" else 15
    at = 0
    if wbits > 15:
        if len(data) > 1 and data[:2] != b"\x1f\x8b":
            raise error(_WRONG + "incorrect header check")
        if len(data) > 2 and data[2] != 8:
            raise error(_WRONG + "unknown compression method")
        if len(data) < 10:
            raise error(_SHORT)
        flags, at = data[3], 10
        if flags & 4:
            at += 2 + data[at] + 256 * data[at + 1]
        for bit in (8, 16):  # a name, a remark
            if flags & bit:
                at = data.index(b"\x00", at) + 1
        at += flags & 2
    elif wbits > 0:
        if len(data) < 2:
            raise error(_SHORT)
        if data[0] & 15 != 8 or data[0] >> 4 > 7 or (data[0] * 256 + data[1]) % 31:
            raise error(_WRONG + "incorrect header check")
        at = 2
    try:
        r, end = _arrays.unpacked(data, at, 80000000, True)
    except ValueError as e:
        raise error(_SHORT if "early" in str(e) else _WRONG + "invalid code lengths set") from None
    tail = 8 if wbits > 15 else 4 if wbits > 0 else 0
    if len(data) < end + tail:
        raise error(_SHORT)
    if tail and data[end:end + 4] != (_little(crc32(r)) if tail == 8 else bytes(reversed(_little(adler32(r))))):
        raise error(_WRONG + "incorrect data check")
    if tail == 8 and data[end + 4:end + 8] != _little(len(r)):
        raise error(_WRONG + "incorrect length check")
    return r, data[end + tail:]
def decompress(data, wbits=MAX_WBITS, bufsize=DEF_BUF_SIZE):
    return _all(bytes(data), wbits)[0]
class _Packs:
    def __init__(self, level, wbits):
        self._level, self._wbits, self._data = level, wbits, bytearray()
    def compress(self, data):
        self._data.extend(data)
        return b""
    def flush(self, mode=Z_FINISH):
        return compress(self._data, self._level, self._wbits) if mode == Z_FINISH else b""
    def copy(self):
        r = _Packs(self._level, self._wbits)
        r._data.extend(self._data)
        return r
def compressobj(level=-1, method=DEFLATED, wbits=MAX_WBITS, memLevel=DEF_MEM_LEVEL, strategy=Z_DEFAULT_STRATEGY, zdict=None):
    return _Packs(level, wbits)
class _Unpacks:
    def __init__(self, wbits):
        self._wbits, self._data, self._rest, self.eof, self.unused_data, self.unconsumed_tail = wbits, bytearray(), b"", False, b"", b""
    def decompress(self, data, max_length=0):
        """(All of it at once, as soon as the last byte has come.)"""
        if self.eof:
            self.unused_data += bytes(data)
        elif len(data):
            self._data.extend(data)
            try:
                self._rest, self.unused_data = _all(bytes(self._data), self._wbits)
                self.eof = True
            except error as e:
                if "-5" not in str(e):
                    raise
        r, self._rest = (self._rest[:max_length], self._rest[max_length:]) if max_length else (self._rest, b"")
        return r
    def flush(self, length=DEF_BUF_SIZE):
        r, self._rest = self._rest, b""
        return r
def decompressobj(wbits=MAX_WBITS, zdict=b""):
    return _Unpacks(wbits)
)py", nullptr},
    {"gzip", Book::Pi, R"py(
import builtins
import io
import zlib
READ, WRITE = "rb", "wb"
class BadGzipFile(OSError):
    pass
def compress(data, compresslevel=9, mtime=None):
    return zlib.compress(data, compresslevel, 31)
def decompress(data):
    data, r = bytes(data), b""
    while data:
        if data[:2] != b"\x1f\x8b":
            raise BadGzipFile("Not a gzipped file (%r)" % data[:2])
        try:
            part, data = zlib._all(data, 31)
        except zlib.error as e:
            if "-5" in str(e):
                raise EOFError("Compressed file ended before the end-of-stream marker was reached") from None
            if "check" in str(e):
                raise BadGzipFile("CRC check failed") from None
            raise
        r += part
        data = data.lstrip(b"\x00")
    return r
class GzipFile:
    def __init__(self, filename=None, mode="rb", compresslevel=9, fileobj=None, mtime=None):
        self.name, self.mode, self._level = filename or "", mode, compresslevel
        self._file, self._mine = fileobj or builtins.open(filename, mode.replace("t", "").replace("b", "") + "b"), fileobj is None
        self._data, self.closed = io.BytesIO(b"" if self.writable() else decompress(self._file.read())), False
    def readable(self):
        return "r" in self.mode
    def writable(self):
        return "r" not in self.mode
    def seekable(self):
        return True
    def read(self, size=-1):
        return self._data.read(size)
    read1 = read
    def readline(self, size=-1):
        return self._data.readline(size)
    def readlines(self, hint=-1):
        return self._data.readlines()
    def readinto(self, to):
        return self._data.readinto(to)
    def write(self, data):
        return self._data.write(data)
    def writelines(self, lines):
        for line in lines:
            self.write(line)
    def seek(self, at, whence=0):
        return self._data.seek(at, whence)
    def tell(self):
        return self._data.tell()
    def flush(self, zlib_mode=2):
        pass
    def peek(self, n):
        at = self._data.tell()
        r = self._data.read(n)
        self._data.seek(at)
        return r
    def close(self):
        if not self.closed:
            self.closed = True
            if self.writable():
                self._file.write(compress(self._data.getvalue(), self._level))
            if self._mine:
                self._file.close()
    def __iter__(self):
        return iter(self._data.readlines())
    def __enter__(self):
        return self
    def __exit__(self, *a):
        self.close()
class _Text(GzipFile):
    def __init__(self, file, mode, level, encoding, errors, newline):
        GzipFile.__init__(self, None if hasattr(file, "read") or hasattr(file, "write") else file, mode, level, file if hasattr(file, "read") or hasattr(file, "write") else None)
        self.encoding, self._bytes = encoding or "utf-8", self._data
        self._data = io.StringIO("" if self.writable() else self._bytes.getvalue().decode(self.encoding).replace("\r\n", "\n"))
    def close(self):
        if not self.closed and self.writable():
            self._bytes.write(self._data.getvalue().encode(self.encoding))
            self._data = self._bytes
        GzipFile.close(self)
def open(filename, mode="rb", compresslevel=9, encoding=None, errors=None, newline=None):
    if "t" in mode:
        if "b" in mode:
            raise ValueError("Invalid mode: %r" % (mode,))
        return _Text(filename, mode, compresslevel, encoding, errors, newline)
    if encoding is not None:
        raise ValueError("Argument 'encoding' not supported in binary mode")
    named = not (hasattr(filename, "read") or hasattr(filename, "write"))
    return GzipFile(filename if named else None, mode, compresslevel, None if named else filename)
)py", nullptr},
    {"hmac", kBoth | Book::Sketch, R"py(
import hashlib
class HMAC:
    def __init__(self, key, msg=None, digestmod="sha256"):
        self._new = (lambda d=b"": hashlib.new(digestmod, d)) if isinstance(digestmod, str) else digestmod
        size = self._new().block_size
        if len(key) > size:
            key = self._new(key).digest()
        key = key + bytes(size - len(key))
        self._outer = bytes([b ^ 0x5C for b in key])
        self._inner = self._new(bytes([b ^ 0x36 for b in key]))
        if msg:
            self.update(msg)
    def update(self, msg):
        self._inner.update(msg)
    def digest(self):
        return self._new(self._outer + self._inner.digest()).digest()
    def hexdigest(self):
        return self.digest().hex()
def new(key, msg=None, digestmod="sha256"):
    return HMAC(key, msg, digestmod)
def digest(key, msg, digest):
    return HMAC(key, msg, digest).digest()
def compare_digest(a, b):
    return a == b
)py", nullptr},
    {"base64", kBoth, R"py(
from binascii import a2b_base64, b2a_base64
def b64encode(s, altchars=None):
    r = b2a_base64(s).strip()
    return r if altchars is None else r.replace(b"+", altchars[:1]).replace(b"/", altchars[1:2])
def b64decode(s, altchars=None, validate=False):
    if isinstance(s, str):
        s = s.encode()
    if altchars is not None:
        s = s.replace(altchars[:1], b"+").replace(altchars[1:2], b"/")
    return a2b_base64(s)
def urlsafe_b64encode(s):
    return b64encode(s, b"-_")
def urlsafe_b64decode(s):
    return b64decode(s, b"-_")
standard_b64encode, standard_b64decode, encodebytes, decodebytes = b64encode, b64decode, b2a_base64, a2b_base64
def b16encode(s):
    return s.hex().upper().encode()
def b16decode(s, casefold=False):
    return bytes.fromhex(s if isinstance(s, str) else s.decode())
)py", nullptr},
    {"threading", kPi, R"py(
import _threading, _core
from _threading import Lock, Event, get_ident
from time import monotonic
get_native_id = get_ident
_all = {}
_count = 0
class Thread:
    _raw = _begun = None
    ident = None
    def __init__(self, group=None, target=None, name=None, args=(), kwargs=None, daemon=None):
        global _count
        _count += 1
        self.name = name or "Thread-%d" % _count + (" (" + _core.nameof(target) + ")" if target is not None else "")
        self._target, self._args, self._kwargs = target, args, kwargs or {}
        self.daemon = current_thread().daemon if daemon is None else daemon
        self._over = Event()
    def start(self):
        if self._begun is None and not hasattr(self, "_over"):
            raise RuntimeError("thread.__init__() not called")
        if self._begun:
            raise RuntimeError("threads can only be started once")
        self._begun = True
        self._raw = _threading.Thread(target=self._work, daemon=self.daemon)
        self._raw.start()
    def _work(self):
        self.ident = get_ident()
        _all[self.ident] = self
        try:
            self.run()
        finally:
            _all.pop(self.ident, None)
            self._over.set()
    def run(self):
        if self._target is not None:
            self._target(*self._args, **self._kwargs)
    def join(self, timeout=None):
        if not self._begun:
            raise RuntimeError("cannot join thread before it is started")
        if self.ident == get_ident():
            raise RuntimeError("cannot join current thread")
        self._over.wait(timeout)
    def is_alive(self):
        return bool(self._begun) and not self._over.is_set()
    @property
    def native_id(self):
        return self.ident
    def isDaemon(self):
        return self.daemon
    def setDaemon(self, on):
        self.daemon = on
    def getName(self):
        return self.name
    def setName(self, name):
        self.name = name
    def __repr__(self):
        return "<%s(%s, %s%s)>" % (type(self).__name__, self.name, "started" if self.is_alive() else "stopped" if self._begun else "initial", " daemon" if self.daemon else "")
class _Main(Thread):
    daemon = False
    name = "MainThread"
    _begun = True
    def __init__(self):
        self.ident, self._over = get_ident(), Event()
class _Stranger(_Main):  # one that somebody else has started
    daemon = True
    name = "Dummy"
_first = _Main()
_all[_first.ident] = _first
def main_thread():
    return _first
def current_thread():
    t = _all.get(get_ident())
    return _Stranger() if t is None else t
currentThread = current_thread
def enumerate():
    return list(_all.values())
def active_count():
    return len(_all)
activeCount = active_count
class Timer(Thread):
    def __init__(self, interval, function, args=None, kwargs=None):
        super().__init__(target=function, args=args or (), kwargs=kwargs)
        self.interval, self.function, self.finished = interval, function, Event()
    def cancel(self):
        self.finished.set()
    def run(self):
        if not self.finished.wait(self.interval):
            self._target(*self._args, **self._kwargs)
        self.finished.set()
class RLock:
    def __init__(self):
        self._lock, self._owner, self._deep = Lock(), None, 0
    def acquire(self, blocking=True, timeout=-1):
        me = get_ident()
        if self._owner == me:
            self._deep += 1
            return True
        if not self._lock.acquire(blocking, timeout):
            return False
        self._owner, self._deep = me, 1
        return True
    def release(self):
        if self._owner != get_ident():
            raise RuntimeError("cannot release un-acquired lock")
        self._deep -= 1
        if self._deep == 0:
            self._owner = None
            self._lock.release()
    def __enter__(self):
        self.acquire()
        return self
    def __exit__(self, *a):
        self.release()
    def _own(self):
        return self._owner == get_ident()
class Condition:
    def __init__(self, lock=None):
        self._lock, self._line = RLock() if lock is None else lock, []
        self.acquire, self.release = self._lock.acquire, self._lock.release
    def __enter__(self):
        self._lock.acquire()
        return self
    def __exit__(self, *a):
        self._lock.release()
    def _mine(self):
        return self._lock._own() if isinstance(self._lock, RLock) else self._lock.locked()
    def wait(self, timeout=None):
        if not self._mine():
            raise RuntimeError("cannot wait on un-acquired lock")
        mine = Event()
        self._line.append(mine)
        deep = 1
        if isinstance(self._lock, RLock):
            deep, self._lock._deep = self._lock._deep, 1
        self._lock.release()
        try:
            got = mine.wait(timeout)
            if not got and mine in self._line:
                self._line.remove(mine)
            return bool(got)
        finally:
            self._lock.acquire()
            if isinstance(self._lock, RLock):
                self._lock._deep = deep
    def wait_for(self, predicate, timeout=None):
        end = None if timeout is None else monotonic() + timeout
        ok = predicate()
        while not ok:
            left = None if end is None else end - monotonic()
            if left is not None and left <= 0:
                break
            self.wait(left)
            ok = predicate()
        return ok
    def notify(self, n=1):
        if not self._mine():
            raise RuntimeError("cannot notify on un-acquired lock")
        while n > 0 and self._line:
            self._line.pop(0).set()
            n -= 1
    def notify_all(self):
        self.notify(len(self._line))
    notifyAll = notify_all
class Semaphore:
    def __init__(self, value=1):
        if value < 0:
            raise ValueError("semaphore initial value must be >= 0")
        self._c, self._value = Condition(Lock()), value
    def acquire(self, blocking=True, timeout=None):
        with self._c:
            if self._value == 0 and (not blocking or not self._c.wait_for(lambda: self._value > 0, timeout)):
                return False
            self._value -= 1
            return True
    def release(self, n=1):
        with self._c:
            self._value += n
            self._c.notify(n)
    def __enter__(self):
        return self.acquire()
    def __exit__(self, *a):
        self.release()
class BoundedSemaphore(Semaphore):
    def __init__(self, value=1):
        super().__init__(value)
        self._most = value
    def release(self, n=1):
        if self._value + n > self._most:
            raise ValueError("Semaphore released too many times")
        super().release(n)
class BrokenBarrierError(RuntimeError):
    pass
class Barrier:
    def __init__(self, parties, action=None, timeout=None):
        self.parties, self.n_waiting, self.broken = parties, 0, False
        self._action, self._timeout, self._c, self._round = action, timeout, Condition(), 0
    def wait(self, timeout=None):
        with self._c:
            if self.broken:
                raise BrokenBarrierError()
            place, mine = self.n_waiting, self._round
            self.n_waiting += 1
            if self.n_waiting == self.parties:
                if self._action is not None:
                    self._action()
                self.n_waiting, self._round = 0, self._round + 1
                self._c.notify_all()
            elif not self._c.wait_for(lambda: self._round != mine or self.broken, self._timeout if timeout is None else timeout) or self.broken:
                self.abort()
                raise BrokenBarrierError()
            return place
    def reset(self):
        with self._c:
            self.n_waiting, self._round = 0, self._round + 1
            self._c.notify_all()
    def abort(self):
        with self._c:
            self.broken = True
            self._c.notify_all()
class local:
    def __getattr__(self, name):
        try:
            return dict(_core.attrs(self))["_of"][get_ident()][name]
        except KeyError:
            raise AttributeError("'_thread._local' object has no attribute '%s'" % name)
    def __setattr__(self, name, value):
        mine = dict(_core.attrs(self)).get("_of")
        if mine is None:
            mine = {}
            _core.put(self, "_of", mine)
        mine.setdefault(get_ident(), {})[name] = value
TIMEOUT_MAX = 4294967.0
)py", nullptr},
    {"queue", kPi, R"py(
from threading import Condition
from time import monotonic
import heapq
class Empty(Exception):
    pass
class Full(Exception):
    pass
class Queue:
    def __init__(self, maxsize=0):
        self.maxsize, self._q, self._c, self.unfinished_tasks = maxsize, [], Condition(), 0
    def _put(self, item):
        self._q.append(item)
    def _get(self):
        return self._q.pop(0)
    def qsize(self):
        return len(self._q)
    def empty(self):
        return not self._q
    def full(self):
        return 0 < self.maxsize <= len(self._q)
    def put(self, item, block=True, timeout=None):
        if timeout is not None and timeout < 0:
            raise ValueError("'timeout' must be a non-negative number")
        with self._c:
            if self.full() and (not block or not self._c.wait_for(lambda: not self.full(), timeout)):
                raise Full()
            self._put(item)
            self.unfinished_tasks += 1
            self._c.notify_all()
    def get(self, block=True, timeout=None):
        if timeout is not None and timeout < 0:
            raise ValueError("'timeout' must be a non-negative number")
        with self._c:
            if not self._q and (not block or not self._c.wait_for(lambda: self._q, timeout)):
                raise Empty()
            item = self._get()
            self._c.notify_all()
            return item
    def put_nowait(self, item):
        self.put(item, False)
    def get_nowait(self):
        return self.get(False)
    def task_done(self):
        with self._c:
            if self.unfinished_tasks <= 0:
                raise ValueError("task_done() called too many times")
            self.unfinished_tasks -= 1
            if self.unfinished_tasks == 0:
                self._c.notify_all()
    def join(self):
        with self._c:
            self._c.wait_for(lambda: self.unfinished_tasks == 0)
class LifoQueue(Queue):
    def _get(self):
        return self._q.pop()
class PriorityQueue(Queue):
    def _put(self, item):
        heapq.heappush(self._q, item)
    def _get(self):
        return heapq.heappop(self._q)
SimpleQueue = Queue
)py", nullptr},
    {"concurrent.futures", kPi, R"py(
from threading import Thread, Condition
from queue import SimpleQueue
from time import monotonic
FIRST_COMPLETED, FIRST_EXCEPTION, ALL_COMPLETED = "FIRST_COMPLETED", "FIRST_EXCEPTION", "ALL_COMPLETED"
class CancelledError(Exception):
    pass
TimeoutError = TimeoutError
class Future:
    def __init__(self):
        self._c, self._state, self._value, self._error, self._then = Condition(), "PENDING", None, None, []
    def _end(self, state, value=None, error=None):
        with self._c:
            self._state, self._value, self._error = state, value, error
            self._c.notify_all()
        for f in self._then:
            f(self)
    def cancel(self):
        if self._state == "CANCELLED":
            return True
        if self._state != "PENDING":
            return False
        self._end("CANCELLED")
        return True
    def cancelled(self):
        return self._state == "CANCELLED"
    def running(self):
        return self._state == "RUNNING"
    def done(self):
        return self._state in ("FINISHED", "CANCELLED")
    def exception(self, timeout=None):
        with self._c:
            if not self.done() and not self._c.wait_for(self.done, timeout):
                raise TimeoutError()
        if self._state == "CANCELLED":
            raise CancelledError()
        return self._error
    def result(self, timeout=None):
        e = self.exception(timeout)
        if e is not None:
            raise e
        return self._value
    def set_result(self, value):
        self._end("FINISHED", value)
    def set_exception(self, e):
        self._end("FINISHED", None, e)
    def add_done_callback(self, f):
        if self.done():
            f(self)
        else:
            self._then.append(f)
class ThreadPoolExecutor:
    def __init__(self, max_workers=None, thread_name_prefix="ThreadPoolExecutor", initializer=None, initargs=()):
        self._most, self._name, self._first, self._q, self._threads, self._idle, self._shut = max_workers or 8, thread_name_prefix, (initializer, initargs), SimpleQueue(), [], 0, False
    def _work(self):
        if self._first[0] is not None:
            self._first[0](*self._first[1])
        while True:
            self._idle += 1
            job = self._q.get()
            self._idle -= 1
            if job is None:
                return
            f, fn, a, k = job
            if f._state != "PENDING":
                continue
            f._state = "RUNNING"
            try:
                v = fn(*a, **k)
            except BaseException as e:
                f._end("FINISHED", None, e)
            else:
                f._end("FINISHED", v)
    def submit(self, fn, *a, **k):
        if self._shut:
            raise RuntimeError("cannot schedule new futures after shutdown")
        f = Future()
        self._q.put((f, fn, a, k))
        if self._idle < self._q.qsize() and len(self._threads) < self._most:
            t = Thread(target=self._work, name="%s_%d" % (self._name, len(self._threads)), daemon=True)
            self._threads.append(t)
            t.start()
        return f
    def map(self, fn, *its, timeout=None, chunksize=1):
        all = [self.submit(fn, *a) for a in zip(*its)]
        def give():
            for f in all:
                yield f.result(timeout)
        return give()
    def shutdown(self, wait=True, cancel_futures=False):
        self._shut = True
        for t in self._threads:
            self._q.put(None)
        if wait:
            for t in self._threads:
                t.join()
    def __enter__(self):
        return self
    def __exit__(self, *a):
        self.shutdown()
ProcessPoolExecutor = ThreadPoolExecutor
def wait(fs, timeout=None, return_when=ALL_COMPLETED):
    fs = list(fs)
    c = Condition()
    def told(f):
        with c:
            c.notify_all()
    for f in fs:
        f.add_done_callback(told)
    def enough():
        n = [f.done() for f in fs]
        return all(n) or any(n) and return_when == FIRST_COMPLETED or return_when == FIRST_EXCEPTION and any([f.done() and f._error is not None for f in fs])
    with c:
        c.wait_for(enough, timeout)
    return {f for f in fs if f.done()}, {f for f in fs if not f.done()}
def as_completed(fs, timeout=None):
    left = list(fs)
    end = None if timeout is None else monotonic() + timeout
    while left:
        done, _ = wait(left, None if end is None else max(0, end - monotonic()), FIRST_COMPLETED)
        if not done:
            raise TimeoutError()
        for f in [f for f in left if f in done]:
            left.remove(f)
            yield f
)py", nullptr},
    {"signal", kPi, R"py(
from _signal import *
from _thread import start_new_thread
from time import monotonic, sleep
ITIMER_REAL = _due = _turn = 0
def _ring(s, every, turn):
    while turn == _turn:
        sleep(s)
        if turn == _turn:
            raise_signal(SIGALRM)
        if not every:
            break
        s = every
def setitimer(which, seconds, interval=0.0):
    global _due, _turn
    left = max(0.0, _due - monotonic())
    _turn += 1
    _due = monotonic() + seconds if seconds else 0
    if seconds:
        start_new_thread(_ring, (seconds, interval, _turn))
    return left, 0.0
def alarm(seconds):
    return int(setitimer(0, seconds)[0] + 0.999)
)py", nullptr},
    {"textwrap", kPi, R"py(
import re
class TextWrapper:
    def __init__(self, width=70, initial_indent="", subsequent_indent="", break_long_words=True, max_lines=None, placeholder=" [...]", **more):
        self.width, self.initial_indent, self.subsequent_indent, self.break_long_words, self.max_lines, self.placeholder = width, initial_indent, subsequent_indent, break_long_words, max_lines, placeholder
    def wrap(self, text):
        words, lines, line = text.split(), [], None
        while words:
            lead = self.subsequent_indent if lines else self.initial_indent
            w = words.pop(0)
            if line is None:
                if len(lead) + len(w) > self.width and self.break_long_words:
                    n = max(1, self.width - len(lead))
                    w, rest = w[:n], w[n:]
                    if rest:
                        words.insert(0, rest)
                line = lead + w
            elif len(line) + 1 + len(w) <= self.width:
                line += " " + w
            else:
                lines.append(line)
                line = None
                words.insert(0, w)
        if line is not None:
            lines.append(line)
        if self.max_lines is not None and len(lines) > self.max_lines:
            lines = lines[:self.max_lines]
            last = lines[-1]
            while last and len(last) + len(self.placeholder) > self.width:
                last = last.rpartition(" ")[0]
            lines[-1] = last + self.placeholder
        return lines
    def fill(self, text):
        return "\n".join(self.wrap(text))
def wrap(text, width=70, **more):
    return TextWrapper(width, **more).wrap(text)
def fill(text, width=70, **more):
    return TextWrapper(width, **more).fill(text)
def shorten(text, width, **more):
    return TextWrapper(width, max_lines=1, **more).fill(" ".join(text.split()))
def indent(text, prefix, predicate=None):
    return "".join([prefix + l if (predicate(l) if predicate else l.strip()) else l for l in text.splitlines(True)])
def dedent(text):
    lines, margin = text.split("\n"), None
    for l in lines:
        if l.strip():
            lead = l[:len(l) - len(l.lstrip())]
            if margin is None:
                margin = lead
            while not lead.startswith(margin):
                margin = margin[:-1]
    return "\n".join([l[len(margin or ""):] if l.strip() else "" for l in lines])
)py", nullptr},
    {"atexit", kPi, R"py(
import _core
def register(f, *a, **k):
    _core.atend(lambda: f(*a, **k), f)
    return f
def unregister(f):
    _core.atend(None, f)
)py", nullptr},
    {"warnings", kPi, R"py(
import _core
_how, _seen = "default", set()
def warn(message, category=None, stacklevel=1, source=None):
    kind = type(message).__name__ if isinstance(message, Exception) else (category or UserWarning).__name__
    line = _core.line()
    if _how == "ignore" or _how != "always" and (line, str(message)) in _seen or kind == "DeprecationWarning" and _how == "default" and line == 0:
        return
    if _how == "error":
        raise (message if isinstance(message, Exception) else (category or UserWarning)(message))
    _seen.add((line, str(message)))
    print("main.py:%d: %s: %s" % (line, kind, message))
def warn_explicit(message, category, filename, lineno, **more):
    print("%s:%d: %s: %s" % (filename, lineno, category.__name__, message))
def simplefilter(action, category=None, lineno=0, append=False):
    global _how
    _how = action
def filterwarnings(action, message="", category=None, module="", lineno=0, append=False):
    if not message and not module:
        simplefilter(action)
def resetwarnings():
    simplefilter("default")
class catch_warnings:
    def __init__(self, record=False, **more):
        self._record = record
    def __enter__(self):
        self._was = _how
        return [] if self._record else None
    def __exit__(self, *a):
        simplefilter(self._was)
)py", nullptr},
    {"fnmatch", kPi, R"py(
import re
def translate(p):
    out, i = "", 0
    while i < len(p):
        c = p[i]
        i += 1
        if c == "*":
            out += ".*"
        elif c == "?":
            out += "."
        elif c == "[" and "]" in p[i + 1:]:
            z = p.index("]", i + 1)
            out += "[" + ("^" + p[i + 1:z] if p[i] == "!" else p[i:z]) + "]"
            i = z + 1
        else:
            out += re.escape(c)
    return "(?s:" + out + r")\Z"
def fnmatchcase(name, pat):
    return re.match(translate(pat), name) is not None
fnmatch = fnmatchcase
def filter(names, pat):
    return [n for n in names if fnmatchcase(n, pat)]
)py", nullptr},
    {"glob", kPi, R"py(
import os
from fnmatch import fnmatchcase
def _walk(at, parts, recursive):
    if not parts:
        return [at] if os.path.exists(at or ".") else []
    p, rest = parts[0], parts[1:]
    if p == "**" and recursive:
        all = _walk(at, rest, recursive)
        for n in _names(at):
            if os.path.isdir(at + n):
                all += _walk(at + n + "/", parts, recursive)
        return all
    if not any([c in p for c in "*?["]):
        return _walk(at + p + ("/" if rest else ""), rest, recursive) if os.path.exists(at + p) else []
    all = []
    for n in _names(at):
        if fnmatchcase(n, p) and (n[0] != "." or p[0] == ".") and (not rest or os.path.isdir(at + n)):
            all += _walk(at + n + ("/" if rest else ""), rest, recursive)
    return all
def _names(at):
    try:
        return sorted(os.listdir(at or "."))
    except OSError:
        return []
def glob(pathname, root_dir=None, recursive=False, **more):
    return _walk("/" if pathname[:1] == "/" else "", [p for p in pathname.split("/") if p], recursive)
def iglob(pathname, recursive=False, **more):
    return iter(glob(pathname, recursive=recursive))
)py", nullptr},
    {"shutil", kPi, R"py(
import os
from collections import namedtuple
def copyfileobj(a, b, length=0):
    b.write(a.read())
def copyfile(src, dst, **more):
    with open(src, "rb") as a, open(dst, "wb") as b:
        b.write(a.read())
    return dst
def copy(src, dst, **more):
    return copyfile(src, os.path.join(dst, os.path.basename(src)) if os.path.isdir(dst) else dst)
copy2 = copy
def move(src, dst, **more):
    if os.path.isdir(dst):
        dst = os.path.join(dst, os.path.basename(src))
    os.rename(src, dst)
    return dst
def copytree(src, dst, dirs_exist_ok=False, **more):
    os.makedirs(dst, exist_ok=dirs_exist_ok)
    for n in os.listdir(src):
        a, b = os.path.join(src, n), os.path.join(dst, n)
        copytree(a, b, dirs_exist_ok) if os.path.isdir(a) else copyfile(a, b)
    return dst
def rmtree(path, ignore_errors=False, **more):
    try:
        for n in os.listdir(path):
            p = os.path.join(path, n)
            rmtree(p) if os.path.isdir(p) else os.remove(p)
        os.rmdir(path)
    except OSError:
        if not ignore_errors:
            raise
_Usage = namedtuple("usage", "total used free")
def disk_usage(path):
    return _Usage(31260000000, 5814000000, 25446000000)
def which(name, **more):
    return "/usr/bin/" + name if name in ("vcgencmd", "hostname", "python3", "python", "echo", "uname", "ping", "ip", "ifconfig", "iwconfig", "iwgetid") else None
def get_terminal_size(fallback=(80, 24)):
    import os
    try:
        return namedtuple("terminal_size", "columns lines")(*os.get_terminal_size())
    except (AttributeError, OSError):
        return namedtuple("terminal_size", "columns lines")(*fallback)
)py", nullptr},
    // ---- What its Linux has beside files that somebody has put there
    {"_shell0", kPi, R"py(
import os, time, _core
# say() gives what a command writes; None: the simulated Raspberry Pi does not know it.
_MB = {"PI5": 4041, "PIZERO": 416}
_code, _wrong = 0, ""
def _parts(line):  # a | b | c, but not the | in a text
    all, within = [""], None
    for c in line:
        if c == "|" and not within:
            all.append("")
            continue
        within = None if c == within else c if c in "'\"" and not within else within
        all[-1] += c
    return all
def _words(cmd):
    from shlex import split
    w = split(cmd) if isinstance(cmd, str) else [str(c) for c in cmd]
    while w and (w[0] == "sudo" or w[0][:1] == "-"):
        w.pop(0)
    return w
def _cpu(what):
    if what[:1] == ["measure_temp"]:
        with open("/sys/class/thermal/thermal_zone0/temp") as f:
            return "temp=%.1f'C\n" % (int(f.read()) / 1000)
    known = {"get_throttled": "throttled=0x0", "measure_volts": "volt=0.8600V", "measure_clock": "frequency(0)=1500000000", "get_mem": "arm=948M", "version": "2025/05/08"}
    return known[what[0]] + "\n" if what and what[0] in known else "error=1 error_msg=\"Command not registered\"\n"
def _detect(bus):  # who answers on the I2C bus
    from smbus2 import SMBus
    s = "     0  1  2  3  4  5  6  7  8  9  a  b  c  d  e  f\n"
    with SMBus(bus) as b:
        for row in range(0, 128, 16):
            s += "%02x: " % row
            for a in range(row, row + 16):
                if not 8 <= a <= 0x77:
                    s += "   "
                    continue
                try:
                    b.read_byte(a)
                    s += "%02x " % a
                except OSError:
                    s += "-- "
            s += "\n"
    return s
def _where():  # (address, mask, gateway) and the network that it is in, or None
    import _net
    at = _net.about() if _net.link() == 4 else None
    return (at, _net.net(), ":".join(["%02x" % b for b in _net.mac()])) if at else (None, None, ":".join(["%02x" % b for b in _net.mac()]))
def _network(name, rest):  # hostname -I, iwgetid, ip addr, ifconfig, iwconfig, ip route
    global _code
    at, net, mac = _where()
    if name == "hostname":
        return at[0] + " \n" if at else "\n"
    if name == "iwgetid":
        _code = 0 if net else 255
        return "" if not net else net[0] + "\n" if "-r" in rest or "--raw" in rest else 'wlan0     ESSID:"%s"\n' % net[0]
    if at:
        size, wide = sum([bin(int(x)).count("1") for x in at[1].split(".")]), ".".join([str(int(x) | 255 - int(y)) for x, y in zip(at[0].split("."), at[1].split("."))])
    if name == "ifconfig":
        return "wlan0: flags=%s  mtu 1500\n%s        ether %s  txqueuelen 1000  (Ethernet)\n\n" % ("4163<UP,BROADCAST,RUNNING,MULTICAST>" if at else "4099<UP,BROADCAST,MULTICAST>",
            "        inet %s  netmask %s  broadcast %s\n" % (at[0], at[1], wide) if at else "", mac)
    if name == "iwconfig":
        import _net
        if not net:
            return "wlan0     IEEE 802.11  ESSID:off/any\n          Mode:Managed  Access Point: Not-Associated\n\n"
        dbm = _net.strength()
        return 'wlan0     IEEE 802.11  ESSID:"%s"\n          Mode:Managed  Frequency:%.3f GHz  Access Point: %s\n          Link Quality=%d/70  Signal level=%d dBm\n\n' % (
            net[0], 2.407 + 0.005 * net[2], ":".join(["%02X" % b for b in net[1]]), max(0, min(70, dbm + 110)), dbm)
    if "route" in rest or "r" in rest:
        return "default via %s dev wlan0 proto dhcp src %s metric 600 \n%s.0/%d dev wlan0 proto kernel scope link src %s metric 600 \n" % (at[2], at[0], at[0].rsplit(".", 1)[0], size, at[0]) if at else ""
    return "3: wlan0: <%s> mtu 1500 qdisc pfifo_fast state %s group default qlen 1000\n    link/ether %s brd ff:ff:ff:ff:ff:ff\n%s" % (
        "BROADCAST,MULTICAST,UP,LOWER_UP" if at else "NO-CARRIER,BROADCAST,MULTICAST,UP", "UP" if at else "DOWN", mac, "    inet %s/%d brd %s scope global dynamic noprefixroute wlan0\n" % (at[0], size, wide) if at else "")
def _ping(rest):
    import _net, socket
    global _code, _wrong
    most, limit, every, host, k = None, 1.0, 1.0, None, 0
    while k < len(rest):
        w = rest[k]
        if w[:1] != "-":
            host = w
        elif w[1:2] in "cWwist":
            x = w[2:] or (rest[k + 1] if k + 1 < len(rest) else "1")
            k += not w[2:]
            most, limit, every = int(x) if w[1] == "c" else most, float(x) if w[1] == "W" else limit, float(x) if w[1] == "i" else every
        k += 1
    if host is None:
        _code, _wrong = 2, "ping: usage error: Destination address required\n"
        return ""
    try:
        to = socket.gethostbyname(host)
    except OSError as e:
        _code, _wrong = 2, "ping: %s: %s\n" % (host, e.args[-1])
        return ""
    if _net.link() != 4:
        _code, _wrong = 2, "ping: connect: Network is unreachable\n"
        return ""
    s, times, sent, begun = "PING %s (%s) 56(84) bytes of data.\n" % (host, to), [], 0, time.time()
    while most is None or sent < most:
        if sent:
            time.sleep(max(0.0, begun + sent * every - time.time()))
        sent += 1
        t = _net.ping(to, limit)
        if t is not None:
            t *= 1000
            times.append(t)
            s += "64 bytes from %s: icmp_seq=%d ttl=64 time=%s ms\n" % (to, sent, "%.2f" % t if t < 10 else "%.1f" % t if t < 100 else "%.0f" % t)
    s += "\n--- %s ping statistics ---\n%d packets transmitted, %d received, %d%% packet loss, time %dms\n" % (host, sent, len(times), 100 * (sent - len(times)) // sent, 1000 * (time.time() - begun))
    if times:
        mean = sum(times) / len(times)
        s += "rtt min/avg/max/mdev = %.3f/%.3f/%.3f/%.3f ms\n" % (min(times), mean, max(times), max(0.0, sum([t * t for t in times]) / len(times) - mean * mean) ** 0.5)
    _code = 0 if times else 1
    return s
def _behind(s, cmd):  # what comes out of ... | grep x | awk '{print $2}'
    from shlex import split
    w, rows = split(cmd), s.splitlines()
    name, rest = w[0], [x for x in w[1:] if x[:1] != "-"]
    flags = "".join([x[1:] for x in w[1:] if x[:1] == "-"])
    if name in ("grep", "egrep") and rest:
        import re
        what = re.compile(rest[0], re.I if "i" in flags else 0)
        rows = [m.group(0) for r in rows for m in what.finditer(r)] if "o" in flags else [r for r in rows if (what.search(r) is None) == ("v" in flags)]
        rows = [str(len(rows))] if "c" in flags else rows
    elif name == "awk" and rest and "print" in rest[0] and "printf" not in rest[0]:
        import re
        of, what = re.match(r"\s*(?:/(.*)/)?\s*\{\s*print\s*(.*?)\s*;?\s*\}", rest[0]).groups()
        by = flags[1:] if flags[:1] == "F" else None
        def one(r):
            c = r.split(by)
            return " ".join([r if n == "$0" else (c[-1] if n == "$NF" else c[int(n[1:]) - 1] if int(n[1:]) <= len(c) else "") if n[:1] == "$" else n.strip('"') for n in what.replace(",", " ").split() or ["$0"]])
        rows = [one(r) for r in rows if not of or re.search(of, r)]
    elif name == "cut":
        by, n = " ", 1
        for k, x in enumerate(w):
            if x[:2] == "-d":
                by = x[2:] or w[k + 1]
            elif x[:2] == "-f":
                n = int(x[2:] or w[k + 1])
        rows = [(r.split(by) + [""] * n)[n - 1] if by in r else r for r in rows]
    elif name in ("head", "tail"):
        n = int("".join([x for x in flags + "".join(rest) if x.isdigit()]) or 10)
        rows = rows[:n] if name == "head" else rows[-n:]
    elif name == "wc":
        rows = [str(len(rows))]
    elif name == "sort":
        rows = sorted(rows)
    else:
        return None
    return "".join([r + "\n" for r in rows])
def _filled(line, *values):  # ... | awk '{printf "Mem: %s/%s MB  %.2f%%", ...}'
    form = line[line.index("printf") + 6:].lstrip()[1:]
    form = form[:form.index('"')].replace("\\n", "\n")
    return form % values[:form.replace("%%", "").count("%")]
def say(cmd):
    global _code, _wrong
    _code, _wrong = 0, ""
    line = cmd if isinstance(cmd, str) else " ".join([str(c) for c in cmd])
    if isinstance(cmd, str) and ">" in line and "'" not in line and '"' not in line:  # ... > /dev/null 2>&1
        import re
        to = re.search(r"(^|[^2&])>+\s*([\w./-]+)", line)
        s = say(re.sub(r"\s*[12&]?>+\s*(&1|&2|[\w./-]+)", "", line))
        if s and to:
            if to.group(2) != "/dev/null":
                with open(to.group(2), "a" if ">>" in line else "w") as f:
                    f.write(s)
            s = ""
        _wrong = "" if "2>" in line else _wrong
        return s
    if isinstance(cmd, str) and "|" in line and "printf" not in line:
        first, *more = _parts(line)
        s = say(first)
        for x in more:
            s = s if s is None else _behind(s, x)
        return s
    w = _words(cmd)
    if not w:
        return ""
    name, rest = w[0][w[0].rfind("/") + 1:], w[1:]
    if name == "vcgencmd":
        s = _cpu(rest)
    elif name == "hostname" and "-I" not in rest and "--all-ip-addresses" not in rest:
        s = "raspberrypi\n"
    elif name in ("hostname", "iwgetid", "ifconfig", "iwconfig", "ip"):
        s = _network(name, rest)
    elif name == "ping":
        s = _ping(rest)
    elif name in ("free", "df", "top"):
        total = _MB.get(_core.board(), 3794)
        used = total // 9
        if "printf" in line:
            return _filled(line, *((used, total, used * 100 / total) if name == "free" else (6, 29, "20%") if name == "df" else (0.12,)))
        if name == "top":
            return None
        s = ("               total        used        free      shared  buff/cache   available\nMem:     %11d %11d %11d          12 %11d %11d\nSwap:             99           0          99\n" % (total, used, total - 2 * used, used, total - used)
             if name == "free" else "Filesystem      Size  Used Avail Use% Mounted on\n/dev/mmcblk0p2   29G  5.5G   23G  20% /\n")
    elif name == "uname":
        s = "Linux raspberrypi 6.12.47+rpt-rpi-v8 #1 SMP PREEMPT Debian 1:6.12.47-1+rpt1 (2025-09-16) aarch64 GNU/Linux\n" if "-a" in rest else "6.12.47+rpt-rpi-v8\n" if "-r" in rest else "aarch64\n" if "-m" in rest else "Linux\n"
    elif name == "echo":
        s = " ".join(rest).strip("'\"") + "\n"
    elif name == "cat":
        s = ""
        for n in rest:
            with open(n) as f:
                s += f.read()
    elif name == "i2cdetect":
        s = _detect(int(rest[-1]) if rest and rest[-1].isdigit() else 1)
    elif name == "clear":
        s = "\x1b[H\x1b[2J"
    elif name == "sleep":
        time.sleep(float(rest[0]))
        s = ""
    elif name in ("shutdown", "poweroff", "halt", "reboot"):
        raise SystemExit("The system will %s now!" % ("reboot" if name == "reboot" or "-r" in rest else "power off"))
    elif name in ("ir-keytable", "ir-ctl"):
        import _ircore
        s, _wrong, _code = _ircore.command(name, rest)
    elif name == "dtoverlay" and rest and rest[0][:7] == "gpio-ir":
        import _ircore
        _ircore.core().overlay(rest)
        s = ""
    elif name in ("true", "sync", "modprobe", "dtoverlay"):
        s = ""
    else:
        known = {"whoami": "pi", "pwd": "/home/pi", "nproc": "4", "date": time.strftime("%a %d %b %H:%M:%S UTC %Y"), "python3": "Python 3.13.5", "python": "Python 3.13.5"}
        if name not in known or (name[:6] == "python" and "V" not in "".join(rest).upper()):
            return None
        s = known[name] + "\n"
    return s
def run(cmd, shell=False):  # what it writes, what it writes of a mistake, its number
    s = say(cmd)
    if s is not None:
        return s, _wrong, _code
    name = _words(cmd)[0]
    if shell:
        return "", "/bin/sh: 1: %s: not found\n" % name, 127
    raise FileNotFoundError(2, "No such file or directory: %r (this simulated computer has only a few commands, such as vcgencmd measure_temp, hostname -I and i2cdetect -y 1)" % name)
def system(cmd):
    out, wrong, code = run(cmd, True)
    print(out + wrong, end="")
    return code << 8
)py", nullptr},
    {"_sysfs", kPi, R"py(
import io, time, _wires, _dallas
# The files in which Linux shows who is on Dallas' 1-Wire bus at GPIO4 (dtoverlay=w1-gpio). To read one is to measure.
_ROOT, _PIN = "/sys/bus/w1/devices", 4
_known = {}
def _scan():
    _known.clear()
    for r in _dallas.scan(_PIN, 1):
        _known["%02x-%s" % (r[0], "".join(["%02x" % b for b in reversed(r[1:7])]))] = bytes(r)
def _find(path):  # whose folder that is, or in whose folder this file is
    if not _known:
        _scan()
    at, name = (path[len(_ROOT) + 1:] + "/").split("/")[:2]
    return at, _known.get(at), name
def _files(rom):
    return ["id", "name"] + (["temperature", "w1_slave"] if rom[0] in (0x10, 0x22, 0x28) else [])
def listed(path):
    if path == _ROOT:
        _scan()
        return sorted(_known) + ["w1_bus_master1"]
    at, rom, name = _find(path)
    if rom is None or name:
        raise FileNotFoundError(2, "No such file or directory: %r" % path)
    return _files(rom)
def there(path, what):  # 0: anything, 1: a file, 2: a folder
    if path == _ROOT:
        return what != 1
    at, rom, name = _find(path)
    return rom is not None and (name in _files(rom) and what != 2 if name else what != 1)
def _pad(rom):
    pad = None
    for k in range(3):
        if not _wires.reset(_PIN):
            return None
        _wires.tell(_PIN, b"\x55" + rom + b"\x44")
        time.sleep(0.75)
        if not _wires.reset(_PIN):
            return None
        _wires.tell(_PIN, b"\x55" + rom + b"\xbe")
        pad = _wires.hear(_PIN, 72)
        if _dallas.crc8(pad) == 0:
            break
    return pad
def opened(path, mode):
    at, rom, name = _find(path)
    if rom is None or name not in _files(rom):
        raise FileNotFoundError(2, "No such file or directory: %r" % path)
    s = ""
    if name == "id":
        return io.BytesIO(rom)
    if name == "name":
        s = at + "\n"
    else:
        pad = _pad(rom)
        if pad:
            t = _dallas.raw(pad) * 1000 // (2 if rom[0] == 0x10 else 16)
            all = " ".join(["%02x" % b for b in pad])
            s = "%d\n" % t if name == "temperature" else "%s : crc=%02x %s\n%s t=%d\n" % (all, pad[8], "NO" if _dallas.crc8(pad) else "YES", all, t)
    return io.BytesIO(s.encode()) if "b" in mode else io.StringIO(s)
)py", nullptr},
    {"importlib", kPi, "import _core\ndef import_module(name, package=None):\n    return _core.module(name)\n", nullptr},
    {"tempfile", kPi, R"py(
import os
_n = 0
def gettempdir():
    return "/tmp"
def mktemp(suffix="", prefix="tmp", dir=None):
    global _n
    _n += 1
    os.makedirs(dir or "/tmp", exist_ok=True)
    return "%s/%s%06x%s" % (dir or "/tmp", prefix or "tmp", _n * 7919 & 0xFFFFFF, suffix or "")
def mkdtemp(suffix="", prefix="tmp", dir=None):
    p = mktemp(suffix, prefix, dir)
    os.makedirs(p)
    return p
class _Named:
    def __init__(self, name, mode, delete):
        self.name, self._f, self._delete = name, open(name, mode), delete
    def __getattr__(self, name):
        return getattr(self._f, name)
    def __enter__(self):
        return self
    def __iter__(self):
        return iter(self._f)
    def close(self):
        if not self._f.closed:
            self._f.close()
            if self._delete:
                os.remove(self.name)
    def __exit__(self, *a):
        self.close()
def NamedTemporaryFile(mode="w+b", suffix="", prefix="tmp", dir=None, delete=True, **more):
    return _Named(mktemp(suffix, prefix, dir), mode, delete)
TemporaryFile = NamedTemporaryFile
class TemporaryDirectory:
    def __init__(self, suffix="", prefix="tmp", dir=None, **more):
        self.name = mkdtemp(suffix, prefix, dir)
    def __enter__(self):
        return self.name
    def cleanup(self):
        import shutil
        shutil.rmtree(self.name, True)
    def __exit__(self, *a):
        self.cleanup()
)py", nullptr},
    {"configparser", kPi, R"py(
class Error(Exception):
    pass
class NoSectionError(Error):
    pass
class NoOptionError(Error):
    pass
class _Section:
    def __init__(self, p, name):
        self._p, self.name = p, name
    def _all(self):
        d = dict(self._p._s.get(self.name, {}))
        for k, v in self._p._defaults.items():
            d.setdefault(k, v)
        return d
    def __getitem__(self, k):
        d = self._all()
        if k.lower() not in d:
            raise KeyError(k)
        return self._p._filled(d[k.lower()], d)
    def __setitem__(self, k, v):
        (self._p._defaults if self.name == "DEFAULT" else self._p._s[self.name])[k.lower()] = v
    def __contains__(self, k):
        return k.lower() in self._all()
    def __iter__(self):
        return iter(self._all())
    def __len__(self):
        return len(self._all())
    def __delitem__(self, k):
        del self._p._s[self.name][k.lower()]
    def keys(self):
        return list(self._all())
    def values(self):
        return [self[k] for k in self._all()]
    def items(self):
        return [(k, self[k]) for k in self._all()]
    def get(self, k, fallback=None):
        return self[k] if k in self else fallback
    def getint(self, k, fallback=None):
        return int(self[k]) if k in self else fallback
    def getfloat(self, k, fallback=None):
        return float(self[k]) if k in self else fallback
    def getboolean(self, k, fallback=None):
        return _yes(self[k]) if k in self else fallback
def _yes(s):
    s = s.lower()
    if s not in ("1", "yes", "true", "on", "0", "no", "false", "off"):
        raise ValueError("Not a boolean: " + s)
    return s in ("1", "yes", "true", "on")
_NONE = object()
class ConfigParser:
    _plain = False
    def __init__(self, defaults=None, **more):
        self._s, self._defaults = {}, {k.lower(): str(v) for k, v in (defaults or {}).items()}
        self._plain = self._plain or more.get("interpolation", 1) is None
    def _filled(self, v, d, deep=0):
        if self._plain or v is None or "%" not in v or deep > 9:
            return v
        out = ""
        while "%" in v:
            a, _, v = v.partition("%")
            out += a
            if v[:1] == "(" and ")s" in v:
                k, _, v = v[1:].partition(")s")
                if k.lower() not in d:
                    raise Error("Bad value substitution: " + k)
                out += self._filled(d[k.lower()], d, deep + 1)
            else:
                out, v = out + "%", v[1:] if v[:1] == "%" else v
        return out + v
    def read_string(self, text, source=None):
        at = last = None
        for n, line in enumerate(text.splitlines()):
            s = line.strip()
            if not s or s[0] in "#;":
                continue
            if s[0] == "[" and "]" in s:
                name = s[1:s.index("]")]
                at = self._defaults if name == "DEFAULT" else self._s.setdefault(name, {})
                last = None
            elif at is None:
                raise Error("File contains no section headers.\nline: %d\n%r" % (n + 1, line))
            elif line[:1] in " \t" and last is not None:
                at[last] += "\n" + s
            else:
                cut = min([i for i in (s.find("="), s.find(":")) if i >= 0] or [-1])
                if cut < 0:
                    raise Error("Source contains parsing errors: line %d: %r" % (n + 1, line))
                last = s[:cut].strip().lower()
                at[last] = s[cut + 1:].strip()
    def read_file(self, f, source=None):
        self.read_string(f.read())
    def read_dict(self, d, source=None):
        for s, all in d.items():
            to = self._defaults if s == "DEFAULT" else self._s.setdefault(s, {})
            for k, v in all.items():
                to[k.lower()] = str(v)
    def read(self, names, encoding=None):
        done = []
        for n in ([names] if isinstance(names, str) else names):
            try:
                f = open(n)
            except OSError:
                continue
            with f:
                self.read_string(f.read())
            done.append(n)
        return done
    def write(self, f, space_around_delimiters=True):
        eq = " = " if space_around_delimiters else "="
        for name, all in ([("DEFAULT", self._defaults)] if self._defaults else []) + list(self._s.items()):
            f.write("[" + name + "]\n")
            for k, v in all.items():
                f.write(k + eq + str(v).replace("\n", "\n\t") + "\n")
            f.write("\n")
    def sections(self):
        return list(self._s)
    def has_section(self, s):
        return s in self._s
    def add_section(self, s):
        if s in self._s:
            raise Error("Section %r already exists" % s)
        self._s[s] = {}
    def remove_section(self, s):
        return self._s.pop(s, None) is not None
    def options(self, s):
        return self[s].keys()
    def items(self, section=None):
        return self[section].items() if section else [(s, self[s]) for s in ["DEFAULT"] + self.sections()]
    def has_option(self, s, k):
        return s in self._s and k in self[s]
    def remove_option(self, s, k):
        return self._s[s].pop(k.lower(), None) is not None
    def set(self, s, k, v=None):
        if s not in self._s and s != "DEFAULT":
            raise NoSectionError("No section: %r" % s)
        self[s][k] = v
    def get(self, s, k, fallback=_NONE, **more):
        if s in self and k in self[s]:
            return self[s][k]
        if fallback is not _NONE:
            return fallback
        raise (NoOptionError("No option %r in section: %r" % (k, s)) if s in self else NoSectionError("No section: %r" % s))
    def _as(self, make, s, k, fallback):
        return make(self.get(s, k)) if fallback is _NONE or s in self and k in self[s] else fallback
    def getint(self, s, k, fallback=_NONE, **more):
        return self._as(int, s, k, fallback)
    def getfloat(self, s, k, fallback=_NONE, **more):
        return self._as(float, s, k, fallback)
    def getboolean(self, s, k, fallback=_NONE, **more):
        return self._as(_yes, s, k, fallback)
    def defaults(self):
        return self._defaults
    def __getitem__(self, s):
        if s not in self:
            raise KeyError(s)
        return _Section(self, s)
    def __setitem__(self, s, d):
        self._s[s] = {}
        self.read_dict({s: d})
    def __contains__(self, s):
        return s == "DEFAULT" or s in self._s
    def __iter__(self):
        return iter(["DEFAULT"] + self.sections())
class RawConfigParser(ConfigParser):
    _plain = True
SafeConfigParser = ConfigParser
)py", nullptr},
    {"pprint", kPi, R"py(
def pformat(x, indent=1, width=80, depth=None, compact=False, sort_dicts=True, _at=0):
    one = repr(x)
    if len(one) <= width - _at or not isinstance(x, (dict, list, tuple, set)) or not x:
        return one if not isinstance(x, dict) or not sort_dicts else "{" + ", ".join(["%r: %s" % (k, pformat(x[k], indent, 100000)) for k in _sorted(x)]) + "}"
    lead = ",\n" + " " * (_at + indent)
    if isinstance(x, dict):
        rows = ["%r: %s" % (k, pformat(x[k], indent, width, depth, compact, sort_dicts, _at + indent + len(repr(k)) + 2)) for k in (_sorted(x) if sort_dicts else x)]
        a, z = "{", "}"
    else:
        rows = [pformat(v, indent, width, depth, compact, sort_dicts, _at + indent) for v in (_sorted(x) if isinstance(x, set) else x)]
        a, z = "[]" if isinstance(x, list) else "()" if isinstance(x, tuple) else "{}"
    return a + " " * (indent - 1) + lead.join(rows) + z
def _sorted(x):
    try:
        return sorted(x)
    except TypeError:
        return list(x)
def pprint(x, stream=None, indent=1, width=80, depth=None, compact=False, sort_dicts=True):
    print(pformat(x, indent, width, depth, compact, sort_dicts))
def pp(x, *a, sort_dicts=False, **k):
    pprint(x, *a, sort_dicts=sort_dicts, **k)
)py", nullptr},
    {"timeit", kPi, R"py(
from time import perf_counter as default_timer
def timeit(stmt="pass", setup="pass", timer=default_timer, number=1000000, globals=None):
    if isinstance(setup, str):
        exec(setup)
    else:
        setup()
    code = (lambda: exec(stmt)) if isinstance(stmt, str) else stmt
    begin = timer()
    for _ in range(number):
        code()
    return timer() - begin
def repeat(stmt="pass", setup="pass", timer=default_timer, repeat=5, number=1000000, globals=None):
    return [timeit(stmt, setup, timer, number) for _ in range(repeat)]
)py", nullptr},
    {"getpass", kPi, R"py(
import sys, _core
def getuser():
    return "pi"
def getpass(prompt="Password: ", stream=None):  # what is typed is not shown
    (stream or sys.stdout).write(prompt)
    line = _core.typed(-1, True, False)
    (stream or sys.stdout).write("\n")
    if line == "":
        raise EOFError()
    return line.rstrip("\n")
)py", nullptr},
    {"uuid", kPi, R"py(
import os, hashlib
class UUID:
    def __init__(self, hex=None, bytes=None, int=None, version=None):
        if hex is not None:
            hex = hex.replace("urn:", "").replace("uuid:", "").strip("{}").replace("-", "")
        else:
            hex = bytes.hex() if bytes is not None else "%032x" % int
        if len(hex) != 32:
            raise ValueError("badly formed hexadecimal UUID string")
        self.hex, self.version = hex, version
    @property
    def bytes(self):
        return bytes([int(self.hex[i:i + 2], 16) for i in range(0, 32, 2)])
    def __str__(self):
        h = self.hex
        return "-".join((h[:8], h[8:12], h[12:16], h[16:20], h[20:]))
    def __repr__(self):
        return "UUID('" + str(self) + "')"
    def __eq__(self, other):
        return isinstance(other, UUID) and self.hex == other.hex
    def __hash__(self):
        return hash(self.hex)
def _made(b, version):
    b = bytearray(b[:16])
    b[6], b[8] = b[6] & 15 | version << 4, b[8] & 63 | 128
    return UUID(bytes=bytes(b), version=version)
def uuid4():
    return _made(os.urandom(16), 4)
def uuid1(node=None, clock_seq=None):
    return _made(os.urandom(16), 1)
def uuid5(namespace, name):
    return _made(hashlib.sha1(namespace.bytes + name.encode()).digest(), 5)
def uuid3(namespace, name):
    return _made(hashlib.md5(namespace.bytes + name.encode()).digest(), 3)
def getnode():
    return 0xD83ADD010203
NAMESPACE_DNS = UUID("6ba7b810-9dad-11d1-80b4-00c04fd430c8")
NAMESPACE_URL = UUID("6ba7b811-9dad-11d1-80b4-00c04fd430c8")
)py", nullptr},
    {"secrets", kPi, R"py(
import os, base64, random
def token_bytes(n=32):
    return os.urandom(n)
def token_hex(n=32):
    return os.urandom(n).hex()
def token_urlsafe(n=32):
    return base64.urlsafe_b64encode(os.urandom(n)).rstrip(b"=").decode()
def randbelow(n):
    return random.randrange(n)
def choice(s):
    return random.choice(s)
def compare_digest(a, b):
    return a == b
)py", nullptr},
    {"sched", kPi, R"py(
import time, heapq
from collections import namedtuple
Event = namedtuple("Event", "time priority sequence action argument kwargs")
class scheduler:
    def __init__(self, timefunc=time.monotonic, delayfunc=time.sleep):
        self._now, self._wait, self._q, self._n = timefunc, delayfunc, [], 0
    def enterabs(self, time, priority, action, argument=(), kwargs=None):
        self._n += 1
        e = Event(time, priority, self._n, action, argument, kwargs or {})
        heapq.heappush(self._q, ((time, priority, self._n), e))
        return e
    def enter(self, delay, priority, action, argument=(), kwargs=None):
        return self.enterabs(self._now() + delay, priority, action, argument, kwargs)
    def cancel(self, event):
        left = [q for q in self._q if q[1] is not event]
        if len(left) == len(self._q):
            raise ValueError("no such event")
        heapq.heapify(left)
        self._q = left
    def empty(self):
        return not self._q
    @property
    def queue(self):
        return [q[1] for q in sorted(self._q, key=lambda q: q[0])]
    def run(self, blocking=True):
        while self._q:
            e = self._q[0][1]
            late = e.time - self._now()
            if late > 0:
                if not blocking:
                    return late
                self._wait(late)
                continue
            heapq.heappop(self._q)
            e.action(*e.argument, **e.kwargs)
)py", nullptr},
    {"weakref", kPi, R"py(
def ref(x, callback=None):
    return lambda: x
def proxy(x, callback=None):
    return x
WeakValueDictionary = WeakKeyDictionary = dict
WeakSet = set
)py", nullptr}};

}  // namespace

const std::vector<Book>& moreBooks() { return kBooks; }

}  // namespace ckt
