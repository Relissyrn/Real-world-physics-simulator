// =============================================================================
//  circuit/books_net.cpp  -  the network in Python: sockets, and MicroPython's libraries for Wi-Fi
// =============================================================================
//  socket is there for all of them, as it is on Linux on a Raspberry Pi, and as lwIP has it
//  on the small boards. MicroPython joins a network itself (network) and has small
//  libraries for the web, MQTT, the time and ESP-NOW. What a Raspberry Pi has besides is
//  in books_web.cpp. They all stand on the module _net (air_python.cpp).
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int           kPi = Book::Pi, kMicro = Book::Micro, kBoth = Book::Pi | Book::Micro;
const std::vector<Book> kBooks = {
    {"socket", kBoth, R"py(
import _net, _core, errno
_big, _esp = _core.big(), _core.board() == "ESP32"
if not _net.there():
    raise ImportError("no module named 'socket' (a Pico has no radio: a Pico W has one)")
if _big:
    from enum import IntEnum
    class AddressFamily(IntEnum):
        AF_UNSPEC, AF_UNIX, AF_INET, AF_INET6 = 0, 1, 2, 10
    class SocketKind(IntEnum):
        SOCK_STREAM, SOCK_DGRAM, SOCK_RAW = 1, 2, 3
    AF_UNSPEC, AF_UNIX, AF_INET, AF_INET6 = AddressFamily.__members__.values()
    SOCK_STREAM, SOCK_DGRAM, SOCK_RAW = SocketKind.__members__.values()
else:
    AF_UNSPEC, AF_UNIX, AF_INET, AF_INET6 = 0, 1, 2, 10
    SOCK_STREAM, SOCK_DGRAM, SOCK_RAW = 1, 2, 3
IPPROTO_IP, IPPROTO_ICMP, IPPROTO_TCP, IPPROTO_UDP = 0, 1, 6, 17
SOL_IP, SOL_TCP, SOL_UDP, TCP_NODELAY = 0, 6, 17, 1
if _big:
    SOCK_NONBLOCK, SOCK_CLOEXEC, SOMAXCONN = 2048, 524288, 4096
    SOL_SOCKET, SO_REUSEADDR, SO_ERROR, SO_BROADCAST, SO_SNDBUF, SO_RCVBUF, SO_KEEPALIVE, SO_LINGER, SO_REUSEPORT, SO_RCVTIMEO, SO_SNDTIMEO = 1, 2, 4, 6, 7, 8, 9, 13, 15, 20, 21
    IP_MULTICAST_IF, IP_MULTICAST_TTL, IP_MULTICAST_LOOP, IP_ADD_MEMBERSHIP, IP_DROP_MEMBERSHIP, IP_TTL = 32, 33, 34, 35, 36, 2
    MSG_OOB, MSG_PEEK, MSG_DONTWAIT, MSG_WAITALL, MSG_NOSIGNAL = 1, 2, 64, 256, 16384
    TCP_KEEPIDLE, TCP_KEEPINTVL, TCP_KEEPCNT = 4, 5, 6
    INADDR_ANY, INADDR_BROADCAST, INADDR_LOOPBACK = 0, 4294967295, 2130706433
    EAI_NONAME, EAI_AGAIN, AI_PASSIVE, NI_NUMERICHOST, has_ipv6 = -2, -3, 1, 1, True
else:
    SOL_SOCKET, SO_REUSEADDR, SO_BROADCAST, SO_KEEPALIVE = 4095, 4, 32, 8
    IP_ADD_MEMBERSHIP, MSG_PEEK, MSG_DONTWAIT = 3, 1, 8
SHUT_RD, SHUT_WR, SHUT_RDWR = 0, 1, 2
error, timeout = OSError, TimeoutError
class gaierror(OSError): pass
class herror(OSError): pass
_default = None
def setdefaulttimeout(t):
    global _default
    _default = t
def getdefaulttimeout():
    return _default
def _find(host):  # the address of a name
    if not host or host == "0.0.0.0":
        return "0.0.0.0"
    if host == "<broadcast>":
        return "255.255.255.255"
    a = _net.find(host, None)
    if a:
        return a
    if _big:
        raise gaierror(-3, "Temporary failure in name resolution") if _net.about()[0] == "0.0.0.0" else gaierror(-2, "Name or service not known")
    raise OSError(-202 if _esp else -2)

class socket:
    def __init__(self, family=-1, type=-1, proto=-1, fileno=None):
        kind = 1 if type == -1 else type & 15
        if (family != -1 and family != 2) or kind not in (1, 2):
            raise OSError(97, "Address family not supported by protocol (the lab's network has AF_INET with SOCK_STREAM and SOCK_DGRAM)")
        self._tcp = kind == 1
        self.family, self.type, self.proto = AF_INET, SOCK_STREAM if self._tcp else SOCK_DGRAM, max(proto, 0)
        self._k = _net.open(self._tcp) if fileno is None else fileno
        if self._k < 0:
            _net.fails("EMFILE" if _big else "ENFILE" if _esp else "ENOMEM")
        self._time, self._refs, self._shut, self._lost, self._ends, self._all, self._calls = _default, 0, False, False, False, False, False
    def __repr__(self):
        if self._k < 0:
            return "<socket.socket [closed] fd=-1, family=2, type=%d, proto=%d>" % (self.type, self.proto)
        there = _net.far(self._k)
        return "<socket.socket fd=%d, family=2, type=%d, proto=%d, laddr=%r%s>" % (self._k, self.type, self.proto, _net.here(self._k), ", raddr=%r" % (there,) if there[1] else "")
    def __enter__(self):
        return self
    def __exit__(self, a, b, c):
        self.close()
    def fileno(self):
        return self._k
    def settimeout(self, t):
        if t is not None and t < 0:
            raise ValueError("Timeout value out of range")
        self._time = t
    def gettimeout(self):
        return self._time
    def setblocking(self, on):
        self._time = None if on else 0
    def getblocking(self):
        return self._time != 0
    def setsockopt(self, level, what, value=None):
        if level == SOL_SOCKET and what == SO_BROADCAST:
            self._all = bool(value)
        elif level == 0 and what == IP_ADD_MEMBERSHIP and _net.about()[0] == "0.0.0.0":
            _net.fails("ENODEV")
    def getsockopt(self, level, what, size=0):
        if _big and level == SOL_SOCKET and what == SO_ERROR:
            w = _net.way(self._k) if self._tcp else 1
            return errno.ECONNREFUSED if w == 2 else errno.EHOSTUNREACH if w == 3 else errno.ECONNRESET if w == 4 else 0
        return 1 if self._all and what == SO_BROADCAST else 0

    # What _net says instead of bytes: None it takes too long, -1 the connection is broken, -2 there is none
    def _wrong(self, r):
        if self._k < 0:
            _net.fails("EBADF")
        if r is None:
            if self._time == 0:
                _net.fails("EAGAIN")
            if _big:
                raise TimeoutError("timed out")
            _net.fails("ETIMEDOUT")
        _net.fails("ENOTCONN" if r == -2 else "ECONNRESET")
    def _gone(self, r):  # the same for whoever wants to send
        if self._k < 0:
            _net.fails("EBADF")
        if r is None:
            self._wrong(None)
        if r == -2:
            _net.fails("EPIPE" if _big else "ENOTCONN")
        lost, self._lost = self._lost or self._shut, True
        _net.fails("EPIPE" if lost and _big else "ECONNRESET")

    # ---- Calling and being called
    def _call(self, address):  # the name of the error, or ""
        if not isinstance(address, (tuple, list)) or len(address) < 2:
            raise TypeError("AF_INET address must be tuple, not " + type(address).__name__)
        ip, port = _find(address[0]), address[1]
        if type(port) is not int:
            raise TypeError("'%s' object cannot be interpreted as an integer" % type(port).__name__)
        if not 0 <= port < 65536:
            raise OverflowError("connect(): port must be 0-65535.")
        if self._k < 0:
            return "EBADF"
        if not self._tcp:
            if _net.link() != 4 and ip[:4] != "127.":
                return "ENETUNREACH" if _big else "EHOSTUNREACH"
            _net.hears(self._k, ip, port)
            if not _net.here(self._k)[1]:
                _net.bind(self._k, "0.0.0.0", 0)
            return ""
        w = _net.way(self._k)
        if w == 1:
            return "EISCONN"
        if not (self._calls and w == 0):
            if not _net.call(self._k, ip, port):
                return "ENETUNREACH" if _big else "EHOSTUNREACH"
        elif self._time == 0:
            return "EALREADY"
        w, self._calls = _net.way(self._k, self._time), True
        if w == 0:
            return "EINPROGRESS" if self._time == 0 else "timed out"
        self._calls = False
        if w == 1:
            return ""
        return ("ECONNREFUSED" if w == 2 else "EHOSTUNREACH") if _big else "ECONNRESET" if w == 2 else "ECONNABORTED"
    def connect(self, address):
        e = self._call(address)
        if e == "timed out":
            if _big:
                raise TimeoutError(e)
            e = "ETIMEDOUT"
        if e:
            _net.fails(e)
    def connect_ex(self, address):
        e = self._call(address)
        return 0 if not e else 11 if e == "timed out" else getattr(errno, e)
    def bind(self, address):
        host, port = address[0], address[1]
        ip = "0.0.0.0" if not host else _find(host)
        if ip != "0.0.0.0" and ip[:4] != "127." and ip != _net.about()[0] and ip != _net.about(True)[0] and not (not self._tcp and int(ip.split(".")[0]) >= 224):
            _net.fails("EADDRNOTAVAIL")
        if not _net.bind(self._k, ip, port):
            _net.fails("EBADF" if self._k < 0 else "EADDRINUSE")
    def listen(self, backlog=None):
        if not _net.listen(self._k, (128 if _big else 2) if backlog is None else max(backlog, 1)):
            _net.fails("EBADF" if self._k < 0 else "EINVAL")
    def accept(self):
        k = _net.accept(self._k, self._time)
        if k is None:
            self._wrong(None)
        return socket(2, 1, 0, k), _net.far(k)
    def getsockname(self):
        ip, port = _net.here(self._k)
        there = _net.far(self._k)[0] if not self._tcp and ip == "0.0.0.0" else "0.0.0.0"
        return (ip if there == "0.0.0.0" else "127.0.0.1" if there[:4] == "127." else _net.about()[0]), port
    def getpeername(self):
        there = _net.far(self._k)
        if not there[1]:
            _net.fails("ENOTCONN")
        return there

    # ---- Talking
    def recv(self, n, flags=0):
        t = 0 if flags & MSG_DONTWAIT else self._time
        if not self._tcp:
            p = _net.take(self._k, t, flags & MSG_PEEK != 0)
            return self._wrong(p) if p is None else p[0][:n]
        r = _net.get(self._k, n, t, 3 if flags & MSG_PEEK else 1 if _big and flags & 256 else 0)
        return r if type(r) is bytes else self._wrong(r)
    def recvfrom(self, n, flags=0):
        if self._tcp:
            return self.recv(n, flags), _net.far(self._k)
        p = _net.take(self._k, 0 if flags & MSG_DONTWAIT else self._time, flags & MSG_PEEK != 0)
        if p is None:
            self._wrong(None)
        return p[0][:n], (p[1], p[2])
    def recv_into(self, buf, n=0, flags=0):
        r = self.recv(n or len(buf), flags)
        memoryview(buf)[:len(r)] = r
        return len(r)
    def recvfrom_into(self, buf, n=0, flags=0):
        r, who = self.recvfrom(n or len(buf), flags)
        memoryview(buf)[:len(r)] = r
        return len(r), who
    def send(self, data, flags=0):
        if not self._tcp:
            there = _net.far(self._k)
            return self.sendto(data, there) if there[1] else _net.fails("EDESTADDRREQ")
        r = _net.put(self._k, data, self._time, self._time != 0)
        if r is None or r < 0 or (r == 0 and len(data)):
            self._gone(r or None)
        return r
    def sendall(self, data, flags=0):
        if not self._tcp:
            self.send(data)
            return
        r = _net.put(self._k, data, self._time)
        if r is None or r < 0:
            self._gone(r)
    def sendto(self, data, *to):
        to = to[-1]
        ip = _find(to[0])
        if self._k < 0:
            _net.fails("EBADF")
        if _big and not self._all and ip[-4:] == ".255":
            _net.fails("EACCES")
        if len(data) > 65507:
            _net.fails("EMSGSIZE")
        r = _net.send(self._k, data, ip, to[1])
        if r < 0:
            _net.fails("ENETUNREACH" if _big else "EHOSTUNREACH")
        return r
    def sendfile(self, f, offset=0, count=None):
        f.seek(offset)
        data = f.read() if count is None else f.read(count)
        self.sendall(data)
        return len(data)
    def shutdown(self, how):
        if how != 0:
            if _net.way(self._k) != 1:
                _net.fails("ENOTCONN")
            _net.shut(self._k)
            self._shut = True
    def close(self):
        if self._refs:
            self._ends = True  # (as soon as the last file made of it is closed)
        elif self._k >= 0:
            k, self._k = self._k, -1
            _net.close(k)
    def detach(self):
        k, self._k = self._k, -1
        return k
    def _waits(self):  # can something be read?
        return self._k < 0 or _net.wait([(self._k, 1)], 0)[0] != 0
    def makefile(self, mode="r", buffering=None, encoding=None, errors=None, newline=None):
        return _File(self, mode, encoding or "utf-8", buffering) if _big else self

    # ---- MicroPython: a socket is a stream, too
    def read(self, n=-1):
        r = _net.get(self._k, n, self._time, 1)
        if type(r) is bytes and (self._time in (0, None) or len(r) == n or _net.over(self._k)):
            return r
        return None if r is None and self._time == 0 else self._wrong(r if type(r) is int else None)
    def readline(self, n=-1):
        r = _net.get(self._k, n, self._time, 2)
        if type(r) is bytes and (self._time in (0, None) or r[-1:] == b"\n" or len(r) == n or _net.over(self._k)):
            return r
        return None if r is None and self._time == 0 else self._wrong(r if type(r) is int else None)
    def readinto(self, buf, n=-1):
        r = self.read(len(buf) if n < 0 else min(n, len(buf)))
        if r is None:
            return None
        memoryview(buf)[:len(r)] = r
        return len(r)
    def write(self, data, *part):
        if part:
            data = data[part[0]:part[0] + part[1]] if len(part) > 1 else data[:part[0]]
        r = _net.put(self._k, data, self._time, self._time != 0)
        if r == 0 and self._time == 0 and len(data):
            return None
        if r is None or r < 0:
            self._gone(r)
        return r
SocketType = socket

class _File:  # what makefile() gives
    def __init__(self, s, mode, encoding, buffering):
        self._s, self.mode, self._text, self._coding, self._out, self._at_once = s, mode, "b" not in mode, encoding, [], buffering == 0
        self.closed = False
        s._refs += 1
    def _in(self, n, how):
        if self.closed:
            raise ValueError("I/O operation on closed file.")
        r = _net.get(self._s._k, n, self._s._time, how)
        if type(r) is not bytes:
            self._s._wrong(r)
        return r.decode(self._coding) if self._text else r
    def read(self, n=-1):
        return self._in(-1 if n is None else n, 1)
    def read1(self, n=-1):
        return self._in(65536 if n < 0 else n, 0)
    def readinto(self, buf):
        r = self._in(len(buf), 1)
        memoryview(buf)[:len(r)] = r
        return len(r)
    def readline(self, n=-1):
        return self._in(-1 if n is None else n, 2)
    def readlines(self):
        return list(self)
    def peek(self, n=1):
        return self._in(max(n, 1), 3)
    def __iter__(self):
        return self
    def __next__(self):
        r = self.readline()
        if not r:
            raise StopIteration
        return r
    def write(self, data):
        if self.closed:
            raise ValueError("I/O operation on closed file.")
        raw = data.encode(self._coding) if self._text else bytes(data)
        if self._at_once:
            self._s.sendall(raw)
        else:
            self._out.append(raw)
        return len(data)
    def writelines(self, all):
        for x in all:
            self.write(x)
    def flush(self):
        out, self._out = b"".join(self._out), []
        if out:
            self._s.sendall(out)
    def readable(self):
        return "r" in self.mode
    def writable(self):
        return "w" in self.mode
    def seekable(self):
        return False
    def fileno(self):
        return self._s._k
    def close(self):
        if not self.closed:
            try:
                self.flush()
            finally:
                self.closed = True
                self._s._refs -= 1
                if self._s._ends and self._s._refs == 0:
                    self._s.close()
    def __enter__(self):
        return self
    def __exit__(self, a, b, c):
        self.close()
)py" R"py(
def getaddrinfo(host, port, family=0, type=0, proto=0, flags=0):
    ip = _find(host)
    if isinstance(port, str):
        if not port.isdigit():
            names = {"http": 80, "https": 443, "mqtt": 1883, "ntp": 123, "ssh": 22, "domain": 53}
            if port not in names:
                raise gaierror(-8, "Servname not supported for ai_socktype")
            port = names[port]
        port = int(port)
    if not _big:
        return [(2, type or 1, proto, "", (ip, port))]
    return [(2, t, p, "", (ip, port or 0)) for t, p in ((1, 6), (2, 17), (3, 0)) if type in (0, t)]
def gethostbyname(host):
    return _find(host)
def gethostbyname_ex(host):
    return host, [], [_find(host)]
def gethostbyaddr(ip):
    ip = _find(ip)
    if ip in ("127.0.0.1", "127.0.1.1", _net.about()[0]):
        return _net.name(), [], [ip]
    raise herror(1, "Unknown host")
def gethostname():
    return _net.name()
def getfqdn(name=""):
    return name or _net.name()
def getservbyname(name, proto=None):
    return getaddrinfo("", name)[0][4][1]
def getnameinfo(address, flags):
    return address[0], str(address[1])
def create_connection(address, timeout=_default, source_address=None, all_errors=False):
    ip = _find(address[0])
    s = socket()
    s.settimeout(timeout)
    try:
        if source_address:
            s.bind(source_address)
        s.connect((ip, address[1]))
    except OSError:
        s.close()
        raise
    return s
def create_server(address, family=2, backlog=None, reuse_port=False, dualstack_ipv6=False):
    s = socket()
    s.bind(address)
    s.listen(backlog)
    return s
def fromfd(fd, family, type, proto=0):
    return socket(family, type, proto, fd)
def socketpair(family=2, type=1, proto=0):
    door = create_server(("127.0.0.1", 0))
    a = create_connection(door.getsockname())
    b = door.accept()[0]
    door.close()
    return a, b
def inet_aton(ip):
    parts = ip.split(".")
    if len(parts) != 4 or not all(p.isdigit() and int(p) < 256 for p in parts):
        raise OSError("illegal IP address string passed to inet_aton")
    return bytes([int(p) for p in parts])
def inet_ntoa(b):
    if len(b) != 4:
        raise OSError("packed IP wrong length")
    return "%d.%d.%d.%d" % tuple(b)
def inet_pton(family, ip):
    return inet_aton(ip)
def inet_ntop(family, b):
    return inet_ntoa(b)
def htons(x):
    return (x & 255) << 8 | x >> 8 & 255
def htonl(x):
    return (x & 255) << 24 | (x >> 8 & 255) << 16 | (x >> 16 & 255) << 8 | x >> 24 & 255
ntohs, ntohl = htons, htonl
def if_nameindex():
    return [(1, "lo"), (3, "wlan0")]
)py", nullptr},
    {"usocket", kMicro, "from socket import *\nfrom socket import socket\n", nullptr},
    // ---- What is said is not encrypted in the lab: both sides only do as if
    {"ssl", kBoth, R"py(
import _core
CERT_NONE, CERT_OPTIONAL, CERT_REQUIRED = 0, 1, 2
PROTOCOL_TLS, PROTOCOL_TLS_CLIENT, PROTOCOL_TLS_SERVER, PROTOCOL_TLSv1_2 = 2, 16, 17, 5
PROTOCOL_DTLS_CLIENT, PROTOCOL_DTLS_SERVER = 18, 19
class SSLError(OSError): pass
class SSLCertVerificationError(SSLError): pass
class Purpose:
    SERVER_AUTH, CLIENT_AUTH = "SERVER_AUTH", "CLIENT_AUTH"
class SSLContext:
    def __init__(self, protocol=2):
        self.protocol, self.verify_mode, self.check_hostname, self.minimum_version = protocol, 2 if protocol == 16 else 0, protocol == 16, 771
    def load_cert_chain(self, cert, key=None, password=None):
        pass
    def load_verify_locations(self, cafile=None, capath=None, cadata=None):
        pass
    def load_default_certs(self, purpose=None):
        pass
    def set_ciphers(self, names):
        pass
    def get_ciphers(self):
        return ["TLS-ECDHE-RSA-WITH-AES-128-GCM-SHA256"]
    def wrap_socket(self, sock, server_side=False, do_handshake_on_connect=True, server_hostname=None, **more):
        return sock
def create_default_context(purpose=None, cafile=None, capath=None, cadata=None):
    return SSLContext(16)
def _create_unverified_context(*args, **named):
    return SSLContext(2)
_create_default_https_context = create_default_context
def wrap_socket(sock, *args, **named):
    return sock
)py", nullptr},
    {"ussl", kMicro, "from ssl import *\n", nullptr},
    {"tls", kMicro, "from ssl import *\n", nullptr},

    // ---- MicroPython: into the network
    {"network", kMicro, R"py(
import _net, _core
if not _net.there():
    raise ImportError("no module named 'network' (a Pico has no radio: a Pico W has one)")
_esp = _core.board() == "ESP32"
STA_IF, AP_IF = 0, 1
if _esp:
    STAT_IDLE, STAT_CONNECTING, STAT_GOT_IP, STAT_NO_AP_FOUND, STAT_WRONG_PASSWORD, STAT_BEACON_TIMEOUT = 1000, 1001, 1010, 201, 202, 200
    STAT_ASSOC_FAIL, STAT_HANDSHAKE_TIMEOUT, STAT_CONNECT_FAIL = 203, 204, 203
    AUTH_OPEN, AUTH_WEP, AUTH_WPA_PSK, AUTH_WPA2_PSK, AUTH_WPA_WPA2_PSK, AUTH_WPA2_ENTERPRISE, AUTH_WPA3_PSK, AUTH_WPA2_WPA3_PSK = 0, 1, 2, 3, 4, 5, 6, 7
else:
    STAT_IDLE, STAT_CONNECTING, STAT_GOT_IP, STAT_NO_AP_FOUND, STAT_WRONG_PASSWORD, STAT_CONNECT_FAIL = 0, 1, 3, -2, -3, -1
MODE_11B, MODE_11G, MODE_11N = 1, 2, 4
_on, _own, _pm, _land, _tries = [False, False], None, [None], ["XX"], [-1]
def hostname(name=None):
    if name is None:
        return _net.name()
    if len(name) > 32:
        raise ValueError
    _net.name(name)
    _net.local(name)
def country(code=None):
    if code is None:
        return _land[0]
    if len(code) != 2:
        raise ValueError
    _land[0] = code
def phy_mode(mode=None):
    return 7 if mode is None else None
def ipconfig(what=None, **named):
    return _net.about()[3] if what == "dns" else 4 if what == "prefer" else None
_net.name("mpy-esp32" if _esp else "PicoW")
_net.local("mpy-esp32" if _esp else "PicoW")

class WLAN:
    IF_STA, IF_AP = 0, 1
    SEC_OPEN, SEC_WPA, SEC_WPA2, SEC_WPA_WPA2, SEC_WPA3, SEC_WPA2_WPA3 = 0, 2, 3, 4, 6, 7
    PM_NONE, PM_PERFORMANCE, PM_POWERSAVE = (0, 1, 2) if _esp else (16, 10555714, 10555714)
    def __init__(self, which=0):
        self._ap = 1 if which == 1 else 0
    def __repr__(self):
        return "<WLAN>" if _esp else "<CYW43 %s %s %s>" % ("AP" if self._ap else "STA", "up" if _on[self._ap] else "down", self.ifconfig()[0])
    def _open(self):
        global _own
        if _own is None:
            m = _net.mac(True)
            _own = {"ssid": ("ESP_%02X%02X%02X" if _esp else "PICO%02X%02X%02X") % tuple(m[3:]), "key": "" if _esp else "picoW123", "hidden": False, "most": 4}
        return _own
    def _show(self):
        o = self._open()
        _net.opens(o["ssid"], o["key"], "192.168.4.1", o["most"], o["hidden"])
    def active(self, on=None):
        if on is None:
            return _on[self._ap]
        on = bool(on)
        if on != _on[self._ap]:
            _on[self._ap] = on
            if on:
                _net.radio(True)
                if self._ap:
                    self._show()
            elif self._ap:
                _net.opens("")
            else:
                _net.leave()
            if True not in _on:
                _net.radio(False)
        return on
    def connect(self, ssid=None, key=None, auth=None, *, security=None, bssid=None, channel=None):
        if not _on[self._ap]:
            if _esp:
                raise OSError("Wifi Internal Error")
            return
        if _esp and _net.link() == 1 and _tries[0] == -1:
            raise OSError("Wifi Internal State Error")  # (it is already trying: disconnect() first)
        if ssid is None:
            ssid, key = _last
        _last[:] = [ssid, key]
        _net.join(ssid, key or (auth[1] if auth else "") or "", _esp)
    def disconnect(self):
        _net.leave()
    def isconnected(self):
        return bool(_net.guests()) if self._ap else _net.link() == 4
    def status(self, what=None):
        if what == "rssi":
            return _net.strength() or 0
        if what == "stations":
            return [(g[0], g[2]) for g in _net.guests()]
        if what is not None:
            raise ValueError("unknown status param")
        if self._ap:
            return None if _esp else 3 if _on[1] else 0
        return {0: STAT_IDLE, 1: STAT_CONNECTING, 2: STAT_NO_AP_FOUND, 3: STAT_WRONG_PASSWORD, 4: STAT_GOT_IP, 5: 200 if _esp else 0}[_net.link()]
    def ifconfig(self, all=None):
        if all is None:
            return _net.about(self._ap == 1)
        _net.fixed("" if all == "dhcp" else all[0])
    def ipconfig(self, what=None, **named):
        if what is None:
            if "addr4" in named:
                a = named["addr4"]
                _net.fixed((a if isinstance(a, str) else a[0]).split("/")[0])
            if named.get("dhcp4"):
                _net.fixed("")
            return
        a = _net.about(self._ap == 1)
        if what == "addr4":
            return a[0], a[1]
        if what in ("gw4", "has_dhcp4", "dhcp4"):
            return a[2] if what == "gw4" else self.isconnected()
        raise ValueError("unknown config param")
    def scan(self):
        if not _on[0] and _esp:
            raise OSError("Wifi Internal State Error")
        return [(n.encode(), mac, ch, dbm, 0 if free else 3 if _esp else 5, False if _esp else 1) for n, mac, ch, dbm, free in _net.scan()]
    def config(self, *what, **named):
        if what:
            w = what[0]
            if w == "mac":
                return _net.mac(self._ap == 1)
            if w in ("ssid", "essid"):
                n = _net.net()
                return self._open()["ssid"] if self._ap else n[0] if n else ""
            if w == "channel":
                n = _net.net()
                return n[2] if n and not self._ap else _net.tune()
            if w in ("dhcp_hostname", "hostname"):
                return _net.name()
            if w == "reconnects":
                return _tries[0]
            if w == "pm":
                return _pm[0] if _pm[0] is not None else self.PM_PERFORMANCE
            if w == "txpower":
                return 20
            if w in ("security", "authmode"):
                return 0 if self._ap and not self._open()["key"] else 3
            if w == "hidden":
                return self._open()["hidden"]
            if w in ("key", "password") and not _esp:
                return self._open()["key"]
            raise ValueError("unknown config param")
        for w, v in named.items():
            if w in ("dhcp_hostname", "hostname"):
                hostname(v)
            elif w == "reconnects":
                _tries[0] = v
            elif w == "pm":
                _pm[0] = v
                _net.dozes(v != (0 if _esp else 16) and v != 0xa11140)
            elif self._ap and w in ("ssid", "essid"):
                self._open()["ssid"] = v.decode() if isinstance(v, bytes) else v
            elif self._ap and w in ("key", "password"):
                if 0 < len(v) < 8:
                    raise OSError("Wifi Invalid Argument") if _esp else ValueError("AP password must be >=8 chars")
                self._open()["key"] = v
            elif self._ap and w in ("security", "authmode"):
                if v == 0:
                    self._open()["key"] = ""
            elif self._ap and w == "max_clients":
                self._open()["most"] = v
            elif self._ap and w == "hidden":
                self._open()["hidden"] = bool(v)
            elif w == "channel":
                _net.tune(v)
            elif w == "mac":
                _net.mac(False, v)
            elif w not in ("txpower", "protocol", "bandwidth", "antenna", "trace"):
                raise ValueError("unknown config param")
        if self._ap and _on[1] and _esp:
            self._show()
    def deinit(self):
        self.active(False)
_last = ["", ""]
)py", nullptr},
    {"rp2", kMicro, R"py(
import _core
if _core.board() == "ESP32":
    raise ImportError("no module named 'rp2'")
def country(code=None):
    import network
    return network.country(code)
def bootsel_button():
    return 0
)py", nullptr},

    // ---- MicroPython: what is asked for in the web, the time, MQTT
    {"requests", kMicro, R"py(
import socket
class Response:
    def __init__(self, s):
        self.raw, self.encoding, self._cached, self.status_code, self.reason, self.headers = s, "utf-8", None, 0, b"", {}
    def close(self):
        if self.raw:
            self.raw.close()
            self.raw = None
        self._cached = None
    @property
    def content(self):
        if self._cached is None:
            try:
                self._cached = self.raw.read()
            finally:
                self.raw.close()
                self.raw = None
        return self._cached
    @property
    def text(self):
        return str(self.content, self.encoding)
    def json(self):
        import json
        return json.loads(self.content)
def request(method, url, data=None, json=None, headers=None, stream=None, auth=None, timeout=None, parse_headers=True):
    headers = {} if headers is None else dict(headers)
    again = 0
    while True:
        proto, _, rest = url.partition("://")
        host, _, path = rest.partition("/")
        if proto not in ("http", "https"):
            raise ValueError("Unsupported protocol: " + proto)
        host, _, port = host.partition(":")
        port = int(port) if port else 443 if proto == "https" else 80
        s = socket.socket()
        try:
            if timeout is not None:
                s.settimeout(timeout)
            s.connect(socket.getaddrinfo(host, port, 0, 1)[0][-1])
            if auth is not None:
                import binascii
                headers["Authorization"] = "Basic " + str(binascii.b2a_base64(auth[0] + ":" + auth[1])[:-1], "ascii")
            if "Host" not in headers:
                headers["Host"] = host
            if json is not None:
                import json as js
                data, json = js.dumps(json), None
                headers.setdefault("Content-Type", "application/json")
            body = data.encode() if isinstance(data, str) else data
            if body is not None and "Content-Length" not in headers:
                headers["Content-Length"] = str(len(body))
            headers.setdefault("Connection", "close")
            s.write("%s /%s HTTP/1.0\r\n" % (method, path) + "".join("%s: %s\r\n" % (k, v) for k, v in headers.items()) + "\r\n")
            if body:
                s.write(body)
            l = s.readline().split(None, 2)
            if len(l) < 2:
                raise ValueError("HTTP error: BadStatusLine:\n%s" % l)
            r = Response(s)
            r.status_code, r.reason = int(l[1]), l[2].rstrip() if len(l) > 2 else b""
            to = None
            while True:
                l = s.readline()
                if not l or l == b"\r\n":
                    break
                k, _, v = str(l, "utf-8").partition(":")
                r.headers[k] = v.strip()
                if k.lower() == "location" and r.status_code in (301, 302, 303, 307, 308):
                    to = v.strip()
                elif k.lower() == "transfer-encoding" and "chunked" in v:
                    raise ValueError("Unsupported " + str(l, "utf-8"))
        except OSError:
            s.close()
            raise
        if to is None or again > 4:
            return r
        s.close()
        again += 1
        url = to if "://" in to else proto + "://" + host + (":%d" % port if port not in (80, 443) else "") + to
        headers.pop("Host", None)
        if r.status_code == 303:
            method, data = "GET", None
def head(url, **kw):
    return request("HEAD", url, **kw)
def get(url, **kw):
    return request("GET", url, **kw)
def post(url, **kw):
    return request("POST", url, **kw)
def put(url, **kw):
    return request("PUT", url, **kw)
def patch(url, **kw):
    return request("PATCH", url, **kw)
def delete(url, **kw):
    return request("DELETE", url, **kw)
)py", nullptr},
    {"urequests", kMicro, "from requests import *\nfrom requests import get, post, put, patch, delete, head, request\n", nullptr},
    {"ntptime", kMicro, R"py(
import socket, struct, utime
host, timeout = "pool.ntp.org", 1
def time():
    q = bytearray(48)
    q[0] = 0x1B
    to = socket.getaddrinfo(host, 123)[0][-1]
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.settimeout(timeout)
        s.sendto(q, to)
        a = s.recv(48)
    finally:
        s.close()
    return struct.unpack("!I", a[40:44])[0] - (3155673600 if utime.gmtime(0)[0] == 2000 else 2208988800)  # (it counts from 1900)
def settime():
    t = utime.gmtime(time())
    import machine
    machine.RTC().datetime((t[0], t[1], t[2], t[6] + 1, t[3], t[4], t[5], 0))
)py", nullptr},
    {"umqtt.simple", kMicro, R"py(
import socket, struct
from binascii import hexlify
class MQTTException(Exception): pass
def _text(s):
    s = s.encode() if isinstance(s, str) else bytes(s)
    return struct.pack("!H", len(s)) + s
class MQTTClient:
    def __init__(self, client_id, server, port=0, user=None, password=None, keepalive=0, ssl=None, ssl_params={}):
        self.client_id, self.sock, self.server, self.port, self.ssl = client_id, None, server, port or (8883 if ssl else 1883), ssl
        self.pid, self.cb, self.user, self.pswd, self.keepalive = 0, None, user, password, keepalive
        self.lw_topic, self.lw_msg, self.lw_qos, self.lw_retain = None, None, 0, False
    def set_callback(self, f):
        self.cb = f
    def set_last_will(self, topic, msg, retain=False, qos=0):
        self.lw_topic, self.lw_msg, self.lw_qos, self.lw_retain = topic, msg, qos, retain
    def _send(self, kind, body):
        n, head = len(body), bytearray([kind])
        while True:
            head.append(n & 127 | (128 if n > 127 else 0))
            n >>= 7
            if not n:
                break
        self.sock.write(bytes(head) + body)
    def _len(self):
        n = shift = 0
        while True:
            b = self.sock.read(1)[0]
            n |= (b & 127) << shift
            if not b & 128:
                return n
            shift += 7
    def connect(self, clean_session=True, timeout=None):
        self.sock = socket.socket()
        self.sock.settimeout(timeout)
        self.sock.connect(socket.getaddrinfo(self.server, self.port)[0][-1])
        flags = clean_session << 1
        if self.lw_topic:
            flags |= 4 | self.lw_qos << 3 | self.lw_retain << 5
        if self.user is not None:
            flags |= 192
        body = b"\0\x04MQTT\x04" + bytes([flags]) + struct.pack("!H", self.keepalive) + _text(self.client_id)
        if self.lw_topic:
            body += _text(self.lw_topic) + _text(self.lw_msg)
        if self.user is not None:
            body += _text(self.user) + _text(self.pswd or "")
        self._send(0x10, body)
        r = self.sock.read(4)
        if len(r) < 4:
            raise OSError(-1)
        if r[3]:
            raise MQTTException(r[3])
        return r[2] & 1
    def disconnect(self):
        self.sock.write(b"\xe0\0")
        self.sock.close()
    def ping(self):
        self.sock.write(b"\xc0\0")
    def publish(self, topic, msg, retain=False, qos=0):
        body = _text(topic)
        if qos:
            self.pid += 1
            pid = self.pid
            body += struct.pack("!H", pid)
        self._send(0x30 | qos << 1 | retain, body + (msg.encode() if isinstance(msg, str) else bytes(msg)))
        if qos == 1:
            while True:
                op = self.wait_msg()
                if op == 0x40:
                    self.sock.read(1)
                    if struct.unpack("!H", self.sock.read(2))[0] == pid:
                        return
        elif qos == 2:
            assert 0
    def subscribe(self, topic, qos=0):
        assert self.cb is not None, "Subscribe callback is not set"
        self.pid += 1
        self._send(0x82, struct.pack("!H", self.pid) + _text(topic) + bytes([qos]))
        while True:
            op = self.wait_msg()
            if op == 0x90:
                r = self.sock.read(4)
                if r[3] == 0x80:
                    raise MQTTException(r[3])
                return
    def wait_msg(self):
        r = self.sock.read(1)
        self.sock.setblocking(True)
        if r is None:
            return None
        if r == b"":
            raise OSError(-1)
        if r == b"\xd0":  # the answer to a ping
            self.sock.read(1)
            return None
        op = r[0]
        if op & 0xF0 != 0x30:
            return op
        n = self._len()
        t = struct.unpack("!H", self.sock.read(2))[0]
        topic, n = self.sock.read(t), n - t - 2
        if op & 6:
            pid, n = struct.unpack("!H", self.sock.read(2))[0], n - 2
        msg = self.sock.read(n)
        self.cb(topic, msg)
        if op & 6 == 2:
            self.sock.write(b"\x40\x02" + struct.pack("!H", pid))
        elif op & 6 == 4:
            assert 0
        return op
    def check_msg(self):
        self.sock.setblocking(False)
        return self.wait_msg()
)py", nullptr},
    {"umqtt.robust", kMicro, R"py(
import time
from umqtt import simple
class MQTTClient(simple.MQTTClient):
    DELAY, DEBUG = 2, False
    def delay(self, i):
        time.sleep(self.DELAY)
    def log(self, in_reconnect, e):
        if self.DEBUG:
            print("mqtt reconnect: %r" % e if in_reconnect else "mqtt: %r" % e)
    def reconnect(self):
        i = 0
        while True:
            try:
                return super().connect(False)
            except OSError as e:
                self.log(True, e)
                i += 1
                self.delay(i)
    def publish(self, topic, msg, retain=False, qos=0):
        while True:
            try:
                return super().publish(topic, msg, retain, qos)
            except OSError as e:
                self.log(False, e)
            self.reconnect()
    def wait_msg(self):
        while True:
            try:
                return super().wait_msg()
            except OSError as e:
                self.log(False, e)
            self.reconnect()
    def check_msg(self, attempts=2):
        while attempts:
            self.sock.setblocking(False)
            try:
                return super().wait_msg()
            except OSError as e:
                self.log(False, e)
            self.reconnect()
            attempts -= 1
)py", nullptr},

    // ---- MicroPython: from one ESP32 to the other
    {"espnow", kMicro, R"py(
import _net, _core, time
if _core.board() != "ESP32":
    raise ImportError("no module named 'espnow'")
KEY_LEN, MAX_DATA_LEN, MAX_TOTAL_PEER_NUM, MAX_ENCRYPT_PEER_NUM, ADDR_LEN, MAX_ESPNOW_PEERS = 16, 250, 20, 6, 6, 20
class ESPNow:
    def __init__(self):
        self._on, self._peers, self._time, self.peers_table, self._irq, self._sent, self._ok = False, {}, 300000, {}, None, 0, 0
        self._got = 0
    def active(self, on=None):
        if on is not None and bool(on) != self._on:
            self._on = bool(on)
            _net.hearken(self._on)
        return self._on
    def _need(self):
        if not self._on:
            raise OSError(-12389, "ESP_ERR_ESPNOW_NOT_INIT")
    def config(self, what=None, **named):
        if what == "timeout_ms":
            return self._time
        if what == "rxbuf":
            return 526
        self._time = named.get("timeout_ms", self._time)
    def _mac(self, mac):
        if not isinstance(mac, (bytes, bytearray)) or len(mac) != 6:
            raise ValueError("ESPNow: bytes or bytearray wrong length")
        return bytes(mac)
    def add_peer(self, mac, lmk=None, channel=0, ifidx=0, encrypt=False):
        self._need()
        mac = self._mac(mac)
        if mac in self._peers:
            raise OSError(-12395, "ESP_ERR_ESPNOW_EXIST")
        if len(self._peers) >= 20:
            raise OSError(-12392, "ESP_ERR_ESPNOW_FULL")
        self._peers[mac] = (mac, lmk or bytes(16), channel, ifidx, encrypt)
    def mod_peer(self, mac, *args, **named):
        self.get_peer(mac)
    def get_peer(self, mac):
        mac = self._mac(mac)
        if mac not in self._peers:
            raise OSError(-12393, "ESP_ERR_ESPNOW_NOT_FOUND")
        return self._peers[mac]
    def get_peers(self):
        return tuple(self._peers.values())
    def peer_count(self):
        return len(self._peers), 0
    def del_peer(self, mac):
        self.get_peer(mac)
        del self._peers[bytes(mac)]
    def set_pmk(self, key):
        pass
    def send(self, peer, msg=None, sync=True):
        self._need()
        if msg is None and not (isinstance(peer, (bytes, bytearray)) and len(peer) == 6 and msg is not None):
            peer, msg, sync = None, peer, True if msg is None else msg
        if isinstance(msg, str):
            msg = msg.encode()
        if not 0 < len(msg) <= 250:
            raise ValueError("ESPNow: bytes or bytearray wrong length")
        to = list(self._peers) if peer is None else [self._mac(peer)]
        if peer is not None and to[0] not in self._peers:
            raise OSError(-12393, "ESP_ERR_ESPNOW_NOT_FOUND")
        good = True
        for mac in to:
            _net.shout(mac, msg)
            self._sent += 1
            if sync:
                r = _net.went(1)
                self._ok += bool(r and r[1])
                good = good and bool(r and r[1])
        return good
    def _next(self, timeout_ms):
        self._need()
        t = self._time if timeout_ms is None else timeout_ms
        m = _net.heard(None if t < 0 else t / 1000)
        if m is None:
            return None, None
        self._got += 1
        self.peers_table[m[0]] = [m[2], int(m[3] * 1000)]
        return m[0], m[1]
    def recv(self, timeout_ms=None):
        return self._next(timeout_ms)
    def irecv(self, timeout_ms=None):
        return self._next(timeout_ms)
    def recvinto(self, data, timeout_ms=None):
        mac, msg = self._next(timeout_ms)
        if mac is None:
            return 0
        data[0], data[1] = mac, msg
        return len(msg)
    def any(self):
        return _net.heard(0, True) is not None
    def irq(self, fn):
        self._irq = fn
        if fn:
            from _threading import Thread
            def look():
                while self._irq is fn and self._on:
                    if _net.heard(None, True):
                        fn(self)
            Thread(target=look, daemon=True).start()
    def stats(self):
        return self._sent, self._ok, self._sent - self._ok, self._got, 0
    def __iter__(self):
        return self
    def __next__(self):
        return self._next(None)
)py", nullptr},
    {"aioespnow", kMicro, R"py(
import espnow, asyncio
class AIOESPNow(espnow.ESPNow):
    async def arecv(self):
        while not self.any():
            await asyncio.sleep_ms(5)
        return self.recv(0)
    airecv = arecv
    async def asend(self, mac, msg=None, sync=None):
        await asyncio.sleep_ms(0)
        return self.send(mac, msg) if msg is not None else self.send(mac)
    def __aiter__(self):
        return self
    async def __anext__(self):
        return await self.arecv()
AIOESPNow = AIOESPNow
)py", nullptr}};

}  // namespace

const std::vector<Book>& netBooks() { return kBooks; }

}  // namespace ckt
