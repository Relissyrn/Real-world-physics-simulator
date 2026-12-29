// =============================================================================
//  circuit/books_wifi.cpp  -  the wireless network for Arduino sketches
// =============================================================================
//  WiFi.h with its clients, servers and datagrams, names (ESPmDNS.h, DNSServer.h), ESP-NOW,
//  the time of the network (time.h, NTPClient.h). All stand on the module _net
//  (air_python.cpp): whoever is at the other end is another board, or the router. What
//  speaks HTTP is in books_wifi_web.cpp, MQTT and JSON are in books_wifi_data.cpp.
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int kHere = Book::Sketch;

const char* const kNames = R"h(
#include <IPAddress.h>
class MDNSResponder {
public:
  bool begin(const char* name);
  void end();
  void update();
  void setInstanceName(const char* name);
  bool addService(const char* service, const char* protocol, uint16_t port);
  bool addServiceTxt(const char* service, const char* protocol, const char* key, const char* value);
  IPAddress queryHost(const char* name, uint32_t ms = 2000);
  int queryService(const char* service, const char* protocol);
};
extern MDNSResponder MDNS;
)h";

const std::vector<Book> kBooks = {
    // ---- What all of them share
    {"_wifi", kHere, R"py(
import _core, _net, _thread, _wires, time
from _sketch import Stream, BOARD
ESP = BOARD == "ESP32"
class IPAddress:
    def __init__(self, a=0, b=None, c=0, d=0):
        if b is not None: self.n = [a, b, c, d]
        elif isinstance(a, int): self.n = [a & 255, a >> 8 & 255, a >> 16 & 255, a >> 24 & 255]
        elif isinstance(a, str):
            self.n = [0, 0, 0, 0]
            self.fromString(a)
        else: self.n = [a[0] & 255, a[1] & 255, a[2] & 255, a[3] & 255]
    def fromString(self, s):
        p = s.split(".")
        if len(p) != 4 or not all([x.isdigit() and int(x) < 256 for x in p]): return False
        self.n = [int(x) for x in p]
        return True
    def toString(self): return "%d.%d.%d.%d" % tuple(self.n)
    def __getitem__(self, i): return self.n[i & 3]
    def __setitem__(self, i, v): self.n[i & 3] = v & 255
    def __eq__(self, o): return self.n == o.n
    def __ne__(self, o): return self.n != o.n
    def to_int(self): return self.n[0] | self.n[1] << 8 | self.n[2] << 16 | self.n[3] << 24
def find(host):  # the address of a name, or ""
    return host.toString() if isinstance(host, IPAddress) else _net.find(host, 5) or ""
def fill(to, b):  # bytes into the array of a sketch
    to[0:len(b)] = b if isinstance(to, bytearray) else list(b)
    return len(b)
def text(b): return _wires.text(b)
def dots(mac): return ":".join(["%02X" % x for x in mac])
class Client(Stream):
    def __init__(self, k=None):  # (whoever has the same line keeps the connection: when nobody has it any more, it is over)
        self._k, self._got, self._i, self._wait, self._line = k, b"", 0, 3, None if k is None else _net.holds(k)
    def _more(self):  # it fetches as much at once as the real one does
        if self._i >= len(self._got):
            b = _net.get(self._k, 1436, 0, 0) if self._k is not None else b""
            self._got, self._i = b if type(b) is bytes else b"", 0
        return self._i < len(self._got)
    def connect(self, host, port, ms=0):
        self.stop()
        to = find(host)
        k = _net.open(True) if to else -1
        if k < 0: return 0
        if _net.call(k, to, port) and _net.way(k, ms / 1000 if ms > 0 else self._wait) == 1:
            self._k, self._line = k, _net.holds(k)
            return 1
        _net.close(k)
        return 0
    def connected(self):
        if self._k is None: return 0
        if self._i < len(self._got) or _net.waits(self._k): return 1
        if not _net.over(self._k): return 1
        self.stop()
        return 0
    def __bool__(self): return self.connected() == 1
    def available(self):
        n = len(self._got) - self._i
        return n if n or self._k is None else _net.waits(self._k)
    def read(self, to=None, n=0):
        if to is None:
            if not self._more(): return -1
            self._i += 1
            return self._got[self._i - 1]
        if not self._more(): return -1 if self._k is None or _net.over(self._k) else 0
        b = self._got[self._i:self._i + n]
        self._i += len(b)
        return fill(to, b)
    def peek(self): return self._got[self._i] if self._more() else -1
    def rest(self, seconds):  # all that comes until the other side has said everything
        all = bytearray(self._got[self._i:])
        self._got, self._i = b"", 0
        b = _net.get(self._k, -1, seconds, 1) if self._k is not None else b""
        if type(b) is bytes: all.extend(b)
        return bytes(all)
    def send(self, b):
        n = _net.put(self._k, b, 10, True) if self._k is not None else 0
        if n is None or n < 0:
            self.stop()
            return 0
        return n
    def stop(self):
        if self._k is not None: _net.close(self._k)
        self._k, self._got, self._i, self._line = None, b"", 0, None
    def clear(self):
        while self._more(): self._i = len(self._got)
    def fd(self): return -1 if self._k is None else 54 + self._k % 10
    def setNoDelay(self, on): return 1
    def getNoDelay(self): return True
    def setConnectionTimeout(self, ms): self._wait = ms / 1000
    def _door(self, far): return ("0.0.0.0", 0) if self._k is None else _net.far(self._k) if far else _net.here(self._k)
    def remoteIP(self): return IPAddress(self._door(True)[0])
    def remotePort(self): return self._door(True)[1]
    def localIP(self): return IPAddress(self._door(False)[0])
    def localPort(self): return self._door(False)[1]
    def __eq__(self, o): return self._k == o._k
    def __ne__(self, o): return self._k != o._k
    def setInsecure(self): pass  # (nobody in the lab can listen in: what is encrypted for others is as good as plain)
    def setCACert(self, s): pass
    def setCertificate(self, s): pass
    def setPrivateKey(self, s): pass
    def setFingerprint(self, s): return True
    def setHandshakeTimeout(self, s): pass
    def setBufferSizes(self, a, b): pass
    def lastError(self, to, n): return 0
class Server:
    def __init__(self, port=80, most=4): self._port, self._most, self._k = port, most, None
    def begin(self, port=0, reuse=0):
        self._port = port or self._port
        if self._k is not None: return
        k = _net.open(True)
        if k >= 0 and _net.bind(k, "", self._port): _net.listen(k, self._most)
        elif k >= 0:
            _net.close(k)
            k = -1
        self._k = k if k >= 0 else None
    def accept(self): return Client(_net.accept(self._k, 0) if self._k is not None else None)
    available = accept
    def hasClient(self): return self._k is not None and _net.waits(self._k) > 0
    def setNoDelay(self, on): pass
    def setTimeout(self, s): return 1
    def __bool__(self): return self._k is not None
    def stop(self):
        if self._k is not None: _net.close(self._k)
        self._k = None
    close = end = stop
class UDP(Stream):
    def __init__(self): self._k, self._to, self._out, self._got, self._i, self._from = None, None, None, b"", 0, ("0.0.0.0", 0)
    def begin(self, a, port=None):
        self.stop()
        k = _net.open(False)
        if k < 0: return 0
        if not _net.bind(k, "", a if port is None else port):
            _net.close(k)
            return 0
        self._k = k
        return 1
    def beginMulticast(self, a, port): return self.begin(port)
    def beginPacket(self, host, port):
        if self._k is None: self._k = _net.open(False)
        self._to, self._out = (find(host), port), bytearray()
        return 1 if self._to[0] else 0
    def beginMulticastPacket(self): return self.beginPacket(IPAddress(255, 255, 255, 255), self._from[1])
    def send(self, b):
        if self._out is None: return 0
        self._out.extend(b)
        return len(b)
    def endPacket(self):
        b, self._out = self._out, None
        return 1 if b is not None and self._to[0] and _net.send(self._k, b, self._to[0], self._to[1]) >= 0 else 0
    def parsePacket(self):
        p = _net.take(self._k, 0) if self._k is not None else None
        self._got, self._i = b"" if p is None else p[0], 0
        if p is not None: self._from = p[1], p[2]
        return len(self._got)
    def available(self): return len(self._got) - self._i
    def read(self, to=None, n=0):
        b = self._got[self._i:self._i + (1 if to is None else n)]
        self._i += len(b)
        return fill(to, b) if to is not None else b[0] if b else -1
    def peek(self): return self._got[self._i] if self._i < len(self._got) else -1
    def flush(self): self._i = len(self._got)
    clear = flush
    def stop(self):
        if self._k is not None: _net.close(self._k)
        self._k = None
    def remoteIP(self): return IPAddress(self._from[0])
    def remotePort(self): return self._from[1]
class Multi:
    def __init__(self): self.all = []
    def addAP(self, name, word=""):
        self.all.append((name, word))
        return True
    def run(self, ms=5000, strict=False):
        if WiFi.status() == 3: return 3
        known, best = dict(self.all), None
        WiFi.mode(WiFi.getMode() | 1)
        for n, mac, ch, dbm, free in _net.scan():
            if n in known and (best is None or dbm > best[1]): best = n, dbm
        if best is None: return 1
        WiFi.begin(best[0], known[best[0]])
        return WiFi.waitForConnectResult(ms)
)py" R"py(
class Some:
    def __init__(self, **all):
        for n, v in all.items(): setattr(self, n, v)
REASONS = {0: 8, 2: 201, 3: 202, 5: 200}  # by link(): left by itself, no such network, wrong password, lost
def about(link):  # what an event tells
    net = _net.net() or ("", bytes(6), 0)
    name = net[0] or WiFi._name
    a = [Some(addr=IPAddress(x).to_int()) for x in _net.about()]
    here = Some(ssid=bytearray(name.encode() + bytes(33 - min(32, len(name)))), ssid_len=len(name), bssid=net[1], channel=net[2], authmode=3, aid=1, reason=REASONS.get(link, 0), rssi=0)
    return Some(wifi_sta_connected=here, wifi_sta_disconnected=here, got_ip=Some(ip_info=Some(ip=a[0], netmask=a[1], gw=a[2]), ip_changed=True), wifi_scan_done=Some(status=0, number=len(WiFi._found), scan_id=0),
                wifi_ap_staconnected=None, wifi_ap_stadisconnected=None, wifi_ap_staipassigned=None)
NAMES = {100: "WIFI_OFF", 101: "WIFI_READY", 102: "SCAN_DONE", 110: "STA_START", 111: "STA_STOP", 112: "STA_CONNECTED", 113: "STA_DISCONNECTED", 115: "STA_GOT_IP", 117: "STA_LOST_IP", 130: "AP_START",
         131: "AP_STOP", 132: "AP_STACONNECTED", 133: "AP_STADISCONNECTED", 134: "AP_STAIPASSIGNED"}
class WiFiClass:
    def __init__(self):
        self._mode, self._name, self._word, self._again, self._found, self._calls, self._fixed = 0, "", "", True, [], [], False
        self._ap, self._at, self._scans, self._watching, self._power = None, "192.168.4.1", 0, False, 78
    # ---- Events
    def onEvent(self, fn, which=0, how=0):  # how: what fn takes: 0 the number, 1 what it tells as well
        self._calls.append((fn, which, how))
        if not self._watching:
            self._watching = True
            _thread.start_new_thread(self._watch, ())
        return len(self._calls)
    def removeEvent(self, k, which=0):
        for i in range(len(self._calls)):
            if self._calls[i] and (k == i + 1 or self._calls[i][0] is k): self._calls[i] = None
    def _tell(self, n, info=None):
        for c in list(self._calls):
            if c and c[1] in (0, n):
                if c[2] == 0: c[0](n)
                else: c[0](n, info or about(_net.link()))
    def _watch(self):
        link, mode, guests = 0, 0, {}
        while True:
            now, m = _net.link() if self._mode & 1 else 0, self._mode
            if m != mode:
                was, mode = mode, m
                if m & 1 and not was & 1: self._tell(110)
                if m & 2 and not was & 2: self._tell(130)
                if was & 2 and not m & 2: self._tell(131)
            if now != link:
                was, link = link, now
                if now == 4:
                    self._tell(112)
                    self._tell(115)
                elif now in (2, 3, 5) or now == 0 and was == 4: self._tell(113)
                if was == 4 and mode & 1 == 0: self._tell(111)
            if mode & 2:
                here = {g[0]: g[1] for g in _net.guests()}
                for mac in here:
                    if mac not in guests:
                        i = about(0)
                        i.wifi_ap_staconnected, i.wifi_ap_staipassigned = Some(mac=mac, aid=len(here)), Some(ip=Some(addr=IPAddress(here[mac]).to_int()))
                        self._tell(132, i)
                        self._tell(134, i)
                for mac in guests:
                    if mac not in here:
                        i = about(0)
                        i.wifi_ap_stadisconnected = Some(mac=mac, aid=1)
                        self._tell(133, i)
                guests = here
            time.sleep(0.01)
    @staticmethod
    def eventName(n): return NAMES.get(n, "UNKNOWN")
    # ---- In somebody's network
    def mode(self, m):
        if m and not _net.radio(): _net.radio(True)
        if self._mode & 1 and not m & 1: _net.leave()
        if self._mode & 2 and not m & 2: self.softAPdisconnect()
        if m & 2 and self._ap is None: self.softAP("ESP_" + dots(_net.mac(True)[3:]).replace(":", "") if ESP else "PicoW", "")
        self._mode = m
        if not m: _net.radio(False)
        return True
    def getMode(self): return self._mode
    def enableSTA(self, on): return self.mode(self._mode | 1 if on else self._mode & 2)
    def enableAP(self, on): return self.mode(self._mode | 2 if on else self._mode & 1)
    def begin(self, name="", word="", channel=0, bssid=None, connect=True):
        if name: self._name, self._word = name, word
        self.mode(self._mode | 1)
        if self._name and connect: _net.join(self._name, self._word, self._again)
        if not ESP: _net.link(15)  # (that of the Pico waits here)
        return self.status()
    def beginNoBlock(self, name, word=""):
        self._name, self._word = name, word
        self.mode(self._mode | 1)
        _net.join(name, word, True)
        return self.status()
    def reconnect(self):
        if self._name: _net.join(self._name, self._word, self._again)
        return self._name != ""
    def disconnect(self, off=False, forget=False, ms=100):
        _net.leave()
        if forget: self._name = self._word = ""
        if off: self.mode(self._mode & 2)
        return True
    def status(self):
        return (6, 6, 1, 4, 3, 5)[_net.link()] if self._mode & 1 else 254 if ESP else 0
    def isConnected(self): return self.status() == 3
    connected = isConnected
    def waitForConnectResult(self, ms=60000):
        if not self._mode & 1: return 6
        _net.link(ms / 1000)
        return self.status()
    def setAutoReconnect(self, on):
        self._again = bool(on)
        return True
    def getAutoReconnect(self): return self._again
    def config(self, a, b=None, c=None, d=None, e=None):
        _net.fixed("" if a.to_int() == 0 else a.toString())
        return True
    def _about(self, k): return IPAddress(_net.about()[k])
    def localIP(self): return self._about(0)
    def subnetMask(self): return self._about(1)
    def gatewayIP(self): return self._about(2)
    def dnsIP(self, k=0): return self._about(3) if k == 0 else IPAddress()
    def macAddress(self, to=None):
        if to is None: return dots(_net.mac())
        fill(to, _net.mac())
        return to
    def setHostname(self, n):
        _net.name(n)
        return True
    hostname = setHostname
    def getHostname(self): return _net.name()
    def SSID(self, k=-1): return self._one(k)[0] if k >= 0 else (_net.net() or ("",))[0]
    def psk(self): return self._word if _net.link() == 4 else ""
    def RSSI(self, k=-1): return self._one(k)[3] if k >= 0 else _net.strength() or 0
    def BSSID(self, k=-1): return self._one(k)[1] if k >= 0 else (_net.net() or ("", bytes(6)))[1]
    def BSSIDstr(self, k=-1): return dots(self.BSSID(k))
    def channel(self, k=-1): return self._one(k)[2] if k >= 0 else _net.tune()
    def encryptionType(self, k): return 0 if self._one(k)[4] else 3 if ESP else 4
    def setSleep(self, on):
        _net.dozes(bool(on))
        return True
    def getSleep(self): return _net.dozes()
    def lowPowerMode(self): _net.dozes(True)
    aggressiveLowPowerMode = lowPowerMode
    def noLowPowerMode(self): _net.dozes(False)
    def setTxPower(self, p):
        self._power = p
        return True
    def getTxPower(self): return self._power
    def hostByName(self, name, to, ms=0):
        a = find(name)
        if a: to.fromString(a)
        return 1 if a else 0
    def ping(self, host, ttl=128):
        a = find(host)
        s = _net.ping(a, 3) if a else None
        return -1 if s is None else round(s * 1000)
    # ---- What there is around
    def _one(self, k): return self._found[k] if k < len(self._found) else ("", bytes(6), 0, 0, True)
    def _scan(self):
        self._found = _net.scan()
        self._scans = len(self._found)
        self._tell(102)
    def scanNetworks(self, beside=False, hidden=False, passive=False, ms=300, channel=0):
        self.mode(self._mode | 1)
        self._scans = -1
        if beside:
            _thread.start_new_thread(self._scan, ())
            return -1
        self._scan()
        return self._scans
    def scanComplete(self): return self._scans
    def scanDelete(self): self._found, self._scans = [], -2
    # ---- A network of its own
    def softAP(self, name, word="", channel=1, hidden=0, most=4, ftm=False):
        if not name or 0 < len(word) < 8: return False  # (a password has at least 8 characters)
        if not _net.radio(): _net.radio(True)
        self._ap, self._mode = (name, word, hidden, most), self._mode | 2
        _net.tune(channel)
        _net.opens(name, word, self._at, most, hidden != 0)
        return True
    def softAPConfig(self, a, way=None, mask=None, lease=None, dns=None):
        self._at = a.toString()
        if self._ap: _net.opens(self._ap[0], self._ap[1], self._at, self._ap[3], self._ap[2] != 0)
        return True
    def softAPIP(self): return IPAddress(_net.about(True)[0])
    def softAPgetStationNum(self): return len(_net.guests())
    def softAPmacAddress(self, to=None):
        if to is None: return dots(_net.mac(True))
        fill(to, _net.mac(True))
        return to
    def softAPSSID(self): return self._ap[0] if self._ap else ""
    def softAPdisconnect(self, off=False):
        self._ap, self._mode = None, self._mode & 1
        _net.opens("")
        return True
    def softAPsetHostname(self, n): return self.setHostname(n)
    def softAPgetHostname(self): return _net.name()
    def persistent(self, on): pass
    def setAutoConnect(self, on): return True
    def setMinSecurity(self, k): pass
    def setScanMethod(self, k): pass
    def setSortMethod(self, k): pass
    def useStaticBuffers(self, on): pass
    def setDNS(self, a, b=None): return True
    def setPins(self, *all): return True
    def firmwareVersion(self): return "1.0.0"
    def getTime(self): return int(_core.clock())
    def printDiag(self, to):
        to.println("Mode: " + ("NULL", "STA", "AP", "AP+STA")[self._mode & 3])
        to.println("Channel: %d" % self.channel())
        to.println("SSID (%d): %s" % (len(self._name), self._name))
        to.println("Passphrase (%d): %s" % (len(self._word), self._word))
        to.println("BSSID set: 0")
WiFi = WiFiClass()
)py", nullptr},
    {"IPAddress.h", kHere, R"py(
from _wifi import IPAddress
INADDR_ANY, INADDR_NONE = IPAddress(), IPAddress()
INADDR_BROADCAST = IPAddress(255, 255, 255, 255)
)py", R"h(
class IPAddress {
public:
  IPAddress();
  IPAddress(uint8_t a, uint8_t b, uint8_t c, uint8_t d);
  IPAddress(uint32_t address);
  IPAddress(const uint8_t* address);
  IPAddress(const char* address);
  bool fromString(const char* text);
  String toString();
  uint8_t& operator[](int i);
  operator uint32_t();
  bool operator==(const IPAddress& other);
  bool operator!=(const IPAddress& other);
};
extern IPAddress INADDR_ANY;
extern IPAddress INADDR_NONE;
extern IPAddress INADDR_BROADCAST;
)h"},
    {"Client.h", kHere, "from _wifi import Client\n", R"h(
#include <Stream.h>
#include <IPAddress.h>
class Client : public Stream {
public:
  Client();
  int connect(IPAddress ip, uint16_t port);
  int connect(const char* host, uint16_t port);
  int connect(IPAddress ip, uint16_t port, int32_t timeout);
  int connect(const char* host, uint16_t port, int32_t timeout);
  uint8_t connected();
  operator bool();
  int available();
  int read();
  int read(uint8_t* buffer, size_t n);
  int read(char* buffer, size_t n);
  int peek();
  void stop();
};
)h"},
    {"Server.h", kHere, "from _wifi import Server\n", R"h(
class Server {
public:
  void begin(uint16_t port = 0);
};
)h"},
    {"Udp.h", kHere, "from _wifi import UDP\n", R"h(
#include <Stream.h>
#include <IPAddress.h>
class UDP : public Stream {
public:
  UDP();
  uint8_t begin(uint16_t port);
  uint8_t begin(IPAddress ip, uint16_t port);
  uint8_t beginMulticast(IPAddress ip, uint16_t port);
  int beginPacket(IPAddress ip, uint16_t port);
  int beginPacket(const char* host, uint16_t port);
  int beginMulticastPacket();
  int endPacket();
  int parsePacket();
  int available();
  int read();
  int read(uint8_t* buffer, size_t n);
  int read(char* buffer, size_t n);
  int peek();
  void flush();
  void clear();
  void stop();
  IPAddress remoteIP();
  uint16_t remotePort();
};
)h"},
    {"WiFiUdp.h", kHere, "from _wifi import UDP as WiFiUDP\n", R"h(
#include <Udp.h>
class WiFiUDP : public UDP { public: WiFiUDP(); };
typedef WiFiUDP NetworkUDP;
)h"},
    {"WiFiClient.h", kHere, "from _wifi import Client as WiFiClient\n", R"h(
#include <Client.h>
class WiFiClient : public Client {
public:
  WiFiClient();
  void clear();
  int fd();
  int setNoDelay(bool on);
  bool getNoDelay();
  void setConnectionTimeout(uint32_t ms);
  IPAddress remoteIP();
  uint16_t remotePort();
  IPAddress localIP();
  uint16_t localPort();
  bool operator==(const WiFiClient& other);
  bool operator!=(const WiFiClient& other);
};
typedef WiFiClient NetworkClient;
)h"},
    {"NetworkClient.h", kHere, "pass\n", "\n#include <WiFiClient.h>\n"},
    {"WiFiClientSecure.h", kHere, "from _wifi import Client as WiFiClientSecure\n", R"h(
#include <WiFiClient.h>
class WiFiClientSecure : public WiFiClient {
public:
  WiFiClientSecure();
  void setInsecure();
  void setCACert(const char* certificate);
  void setCertificate(const char* certificate);
  void setPrivateKey(const char* key);
  bool setFingerprint(const char* print);
  void setHandshakeTimeout(unsigned long seconds);
  void setBufferSizes(int receive, int send);
  int lastError(char* buffer, size_t n);
};
typedef WiFiClientSecure NetworkClientSecure;
)h"},
    {"NetworkClientSecure.h", kHere, "pass\n", "\n#include <WiFiClientSecure.h>\n"},
    {"WiFiServer.h", kHere, "from _wifi import Server as WiFiServer\n", R"h(
#include <Server.h>
#include <WiFiClient.h>
class WiFiServer : public Server {
public:
  WiFiServer(uint16_t port = 80, uint8_t most = 4);
  void begin(uint16_t port = 0, int reuse = 0);
  WiFiClient available();
  WiFiClient accept();
  bool hasClient();
  void setNoDelay(bool on);
  int setTimeout(uint32_t seconds);
  operator bool();
  void stop();
  void close();
  void end();
};
typedef WiFiServer NetworkServer;
)h"},
    {"WiFiType.h", kHere, "pass\n", R"h(
enum wl_status_t { WL_IDLE_STATUS = 0, WL_NO_SSID_AVAIL = 1, WL_SCAN_COMPLETED = 2, WL_CONNECTED = 3, WL_CONNECT_FAILED = 4, WL_CONNECTION_LOST = 5, WL_DISCONNECTED = 6, WL_STOPPED = 254, WL_NO_SHIELD = 255 };
#define WL_NO_MODULE WL_NO_SHIELD
enum wifi_mode_t { WIFI_MODE_NULL, WIFI_MODE_STA, WIFI_MODE_AP, WIFI_MODE_APSTA, WIFI_OFF = 0, WIFI_STA, WIFI_AP, WIFI_AP_STA };
typedef wifi_mode_t WiFiMode_t;
#define WIFI_SCAN_RUNNING (-1)
#define WIFI_SCAN_FAILED (-2)
#if defined(ESP32)
enum wifi_auth_mode_t { WIFI_AUTH_OPEN, WIFI_AUTH_WEP, WIFI_AUTH_WPA_PSK, WIFI_AUTH_WPA2_PSK, WIFI_AUTH_WPA_WPA2_PSK, WIFI_AUTH_ENTERPRISE, WIFI_AUTH_WPA2_ENTERPRISE = 5, WIFI_AUTH_WPA3_PSK, WIFI_AUTH_WPA2_WPA3_PSK,
                        WIFI_AUTH_WAPI_PSK, WIFI_AUTH_OWE, WIFI_AUTH_MAX };
enum wifi_ps_type_t { WIFI_PS_NONE, WIFI_PS_MIN_MODEM, WIFI_PS_MAX_MODEM };
enum wifi_power_t { WIFI_POWER_19_5dBm = 78, WIFI_POWER_19dBm = 76, WIFI_POWER_18_5dBm = 74, WIFI_POWER_17dBm = 68, WIFI_POWER_15dBm = 60, WIFI_POWER_13dBm = 52, WIFI_POWER_11dBm = 44, WIFI_POWER_8_5dBm = 34,
                    WIFI_POWER_7dBm = 28, WIFI_POWER_5dBm = 20, WIFI_POWER_2dBm = 8, WIFI_POWER_MINUS_1dBm = -4 };
#else
enum { ENC_TYPE_WEP = 5, ENC_TYPE_TKIP = 2, ENC_TYPE_CCMP = 4, ENC_TYPE_NONE = 7, ENC_TYPE_AUTO = 8 };
#endif
)h"},
    {"WiFi.h", kHere, "from _wifi import WiFi, WiFiClass, Some as arduino_event_info_t\n", R"h(
#include <WiFiType.h>
#include <IPAddress.h>
#include <WiFiClient.h>
#include <WiFiServer.h>
#include <WiFiUdp.h>
#if defined(ESP32)
enum arduino_event_id_t { ARDUINO_EVENT_NONE, ARDUINO_EVENT_WIFI_OFF = 100, ARDUINO_EVENT_WIFI_READY, ARDUINO_EVENT_WIFI_SCAN_DONE, ARDUINO_EVENT_WIFI_FTM_REPORT,
  ARDUINO_EVENT_WIFI_STA_START = 110, ARDUINO_EVENT_WIFI_STA_STOP, ARDUINO_EVENT_WIFI_STA_CONNECTED, ARDUINO_EVENT_WIFI_STA_DISCONNECTED, ARDUINO_EVENT_WIFI_STA_AUTHMODE_CHANGE,
  ARDUINO_EVENT_WIFI_STA_GOT_IP, ARDUINO_EVENT_WIFI_STA_GOT_IP6, ARDUINO_EVENT_WIFI_STA_LOST_IP,
  ARDUINO_EVENT_WIFI_AP_START = 130, ARDUINO_EVENT_WIFI_AP_STOP, ARDUINO_EVENT_WIFI_AP_STACONNECTED, ARDUINO_EVENT_WIFI_AP_STADISCONNECTED, ARDUINO_EVENT_WIFI_AP_STAIPASSIGNED,
  ARDUINO_EVENT_WIFI_AP_PROBEREQRECVED, ARDUINO_EVENT_WIFI_AP_GOT_IP6,
  ARDUINO_EVENT_WPS_ER_SUCCESS = 140, ARDUINO_EVENT_WPS_ER_FAILED, ARDUINO_EVENT_WPS_ER_TIMEOUT, ARDUINO_EVENT_WPS_ER_PIN, ARDUINO_EVENT_WPS_ER_PBC_OVERLAP, ARDUINO_EVENT_MAX = 207,
  ARDUINO_EVENT_ETH_START = 1, ARDUINO_EVENT_ETH_STOP, ARDUINO_EVENT_ETH_CONNECTED, ARDUINO_EVENT_ETH_DISCONNECTED, ARDUINO_EVENT_ETH_GOT_IP };
typedef arduino_event_id_t WiFiEvent_t;
typedef arduino_event_id_t system_event_id_t;
typedef int wifi_event_id_t;
typedef int WiFiEventId_t;
#define SYSTEM_EVENT_WIFI_READY ARDUINO_EVENT_WIFI_READY
#define SYSTEM_EVENT_SCAN_DONE ARDUINO_EVENT_WIFI_SCAN_DONE
#define SYSTEM_EVENT_STA_START ARDUINO_EVENT_WIFI_STA_START
#define SYSTEM_EVENT_STA_STOP ARDUINO_EVENT_WIFI_STA_STOP
#define SYSTEM_EVENT_STA_CONNECTED ARDUINO_EVENT_WIFI_STA_CONNECTED
#define SYSTEM_EVENT_STA_DISCONNECTED ARDUINO_EVENT_WIFI_STA_DISCONNECTED
#define SYSTEM_EVENT_STA_GOT_IP ARDUINO_EVENT_WIFI_STA_GOT_IP
#define SYSTEM_EVENT_STA_LOST_IP ARDUINO_EVENT_WIFI_STA_LOST_IP
#define SYSTEM_EVENT_AP_START ARDUINO_EVENT_WIFI_AP_START
#define SYSTEM_EVENT_AP_STOP ARDUINO_EVENT_WIFI_AP_STOP
#define SYSTEM_EVENT_AP_STACONNECTED ARDUINO_EVENT_WIFI_AP_STACONNECTED
#define SYSTEM_EVENT_AP_STADISCONNECTED ARDUINO_EVENT_WIFI_AP_STADISCONNECTED
#define SYSTEM_EVENT_AP_STAIPASSIGNED ARDUINO_EVENT_WIFI_AP_STAIPASSIGNED
struct esp_ip4_addr_t { uint32_t addr; };
struct esp_netif_ip_info_t { esp_ip4_addr_t ip; esp_ip4_addr_t netmask; esp_ip4_addr_t gw; };
struct ip_event_got_ip_t { esp_netif_ip_info_t ip_info; bool ip_changed; };
struct wifi_event_sta_connected_t { uint8_t ssid[33]; uint8_t ssid_len; uint8_t bssid[6]; uint8_t channel; int authmode; int aid; };
struct wifi_event_sta_disconnected_t { uint8_t ssid[33]; uint8_t ssid_len; uint8_t bssid[6]; uint8_t reason; int rssi; };
struct wifi_event_ap_staconnected_t { uint8_t mac[6]; uint8_t aid; };
struct wifi_event_ap_stadisconnected_t { uint8_t mac[6]; uint8_t aid; };
struct ip_event_ap_staipassigned_t { esp_ip4_addr_t ip; };
struct wifi_event_sta_scan_done_t { uint32_t status; uint8_t number; uint8_t scan_id; };
class arduino_event_info_t {
public:
  wifi_event_sta_connected_t wifi_sta_connected;
  wifi_event_sta_disconnected_t wifi_sta_disconnected;
  wifi_event_ap_staconnected_t wifi_ap_staconnected;
  wifi_event_ap_stadisconnected_t wifi_ap_stadisconnected;
  ip_event_ap_staipassigned_t wifi_ap_staipassigned;
  wifi_event_sta_scan_done_t wifi_scan_done;
  ip_event_got_ip_t got_ip;
};
typedef arduino_event_info_t WiFiEventInfo_t;
typedef std::function<void(arduino_event_id_t event, arduino_event_info_t info)> WiFiEventFuncCb;
enum wifi_err_reason_t { WIFI_REASON_AUTH_EXPIRE = 2, WIFI_REASON_ASSOC_LEAVE = 8, WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT = 15, WIFI_REASON_BEACON_TIMEOUT = 200, WIFI_REASON_NO_AP_FOUND, WIFI_REASON_AUTH_FAIL };
#endif
class WiFiClass {
public:
  bool mode(int mode);
  wifi_mode_t getMode();
  bool enableSTA(bool on);
  bool enableAP(bool on);
  wl_status_t begin();
  wl_status_t begin(const char* ssid, const char* password = "", int32_t channel = 0, const uint8_t* bssid = NULL, bool connect = true);
  wl_status_t status();
  uint8_t waitForConnectResult(unsigned long ms = 60000);
  bool reconnect();
  bool disconnect(bool off = false, bool forget = false, unsigned long ms = 100);
  bool isConnected();
  bool config(IPAddress ip, IPAddress gateway = IPAddress(), IPAddress subnet = IPAddress(), IPAddress dns1 = IPAddress(), IPAddress dns2 = IPAddress());
  IPAddress localIP();
  IPAddress subnetMask();
  IPAddress gatewayIP();
  IPAddress dnsIP(uint8_t k = 0);
  String macAddress();
  uint8_t* macAddress(uint8_t* mac);
  bool setHostname(const char* name);
  bool hostname(const char* name);
  const char* getHostname();
  String SSID();
  String SSID(int k);
  String psk();
  int32_t RSSI();
  int32_t RSSI(int k);
  uint8_t* BSSID();
  uint8_t* BSSID(int k);
  String BSSIDstr();
  String BSSIDstr(int k);
  int32_t channel();
  int32_t channel(int k);
  int encryptionType(int k);
  int16_t scanNetworks(bool async = false, bool hidden = false, bool passive = false, uint32_t ms = 300, uint8_t channel = 0);
  int16_t scanComplete();
  void scanDelete();
  int hostByName(const char* name, IPAddress& result, int ms = 0);
  void persistent(bool on);
  bool softAP(const char* ssid, const char* password = "", int channel = 1, int hidden = 0, int most = 4, bool ftm = false);
  bool softAPConfig(IPAddress ip, IPAddress gateway, IPAddress subnet, IPAddress lease = IPAddress(), IPAddress dns = IPAddress());
  IPAddress softAPIP();
  uint8_t softAPgetStationNum();
  String softAPmacAddress();
  uint8_t* softAPmacAddress(uint8_t* mac);
  String softAPSSID();
  bool softAPdisconnect(bool off = false);
#if defined(ESP32)
  bool setAutoReconnect(bool on);
  bool getAutoReconnect();
  bool setAutoConnect(bool on);
  bool setSleep(int on);
  bool getSleep();
  bool setTxPower(int power);
  int getTxPower();
  void setMinSecurity(int kind);
  void setScanMethod(int how);
  void setSortMethod(int how);
  void useStaticBuffers(bool on);
  bool softAPsetHostname(const char* name);
  const char* softAPgetHostname();
  void printDiag(Print& to);
  int onEvent(void (*fn)(arduino_event_id_t), arduino_event_id_t event = ARDUINO_EVENT_NONE);
  int onEvent(WiFiEventFuncCb fn, arduino_event_id_t event = ARDUINO_EVENT_NONE, int how = 1);
  void removeEvent(int id, arduino_event_id_t event = ARDUINO_EVENT_NONE);
  void removeEvent(void (*fn)(arduino_event_id_t), arduino_event_id_t event = ARDUINO_EVENT_NONE);
  void removeEvent(WiFiEventFuncCb fn, arduino_event_id_t event = ARDUINO_EVENT_NONE);
  static const char* eventName(int event);
#else
  int beginNoBlock(const char* ssid, const char* password = "");
  bool connected();
  int ping(const char* host, uint8_t ttl = 128);
  int ping(IPAddress host, uint8_t ttl = 128);
  void lowPowerMode();
  void aggressiveLowPowerMode();
  void noLowPowerMode();
  void setDNS(IPAddress first, IPAddress second = IPAddress());
  const char* firmwareVersion();
  unsigned long getTime();
#endif
};
extern WiFiClass WiFi;
#if !defined(ESP32)
#include <time.h>
#endif
)h"},
    {"WiFiMulti.h", kHere, "from _wifi import Multi as WiFiMulti\n", R"h(
#include <WiFi.h>
class WiFiMulti {
public:
  WiFiMulti();
  bool addAP(const char* ssid, const char* password = "");
  uint8_t run(uint32_t ms = 5000, bool strict = false);
};
)h"},

    // ---- Names
    {"_mdns", kHere, R"py(
import _net
from _wifi import IPAddress, _thread, time
class MDNSResponder:
    def begin(self, name, *more):
        _net.local(name)
        return True
    def end(self): _net.local("")
    def update(self): time.sleep(3e-5)  # (looking whether somebody asks takes a real one about so long)
    def setInstanceName(self, n): pass
    def addService(self, a, b, port=0): return True
    def addServiceTxt(self, a, b, k, v=""): return True
    def queryHost(self, name, ms=2000): return IPAddress(_net.find(name + ".local", ms / 1000) or "0.0.0.0")
    def queryService(self, a, b): return 0
MDNS = MDNSResponder()
)py", nullptr},
    {"ESPmDNS.h", kHere, "from _mdns import MDNS, MDNSResponder\n", kNames},
    {"LEAmDNS.h", kHere, "from _mdns import MDNS, MDNSResponder\n", kNames},
    {"DNSServer.h", kHere, R"py(
import _net, time
class DNSServer:
    def start(self, port, name, ip):
        _net.leads("*" if name == "*" else name, ip.toString())
        return True
    def processNextRequest(self): time.sleep(3e-5)
    def stop(self): _net.leads("")
    def setErrorReplyCode(self, k): pass
    def setTTL(self, s): pass
)py", R"h(
#include <WiFi.h>
enum DNSReplyCode { NoError, FormError, ServerFailure, NonExistentDomain, NotImplemented, Refused };
class DNSServer {
public:
  DNSServer();
  bool start(uint16_t port, const char* name, IPAddress ip);
  void processNextRequest();
  void stop();
  void setErrorReplyCode(DNSReplyCode code);
  void setTTL(uint32_t seconds);
};
)h"},
    {"ArduinoOTA.h", kHere, R"py(
import _net, time
class ArduinoOTAClass:
    def _same(self, *all): return self
    setPort = setPassword = setPasswordHash = setPartitionLabel = setRebootOnSuccess = setMdnsEnabled = onStart = onEnd = onProgress = onError = _same
    def setHostname(self, n):
        self.name = n
        return self
    name = "esp32"
    def getHostname(self): return self.name
    def begin(self): _net.local(self.name)
    def handle(self): time.sleep(3e-5)  # (nobody in the lab sends a new program over the air)
    def end(self): pass
    def getCommand(self): return 0
ArduinoOTA = ArduinoOTAClass()
)py", R"h(
#include <WiFi.h>
enum ota_error_t { OTA_AUTH_ERROR, OTA_BEGIN_ERROR, OTA_CONNECT_ERROR, OTA_RECEIVE_ERROR, OTA_END_ERROR };
#define U_FLASH 0
#define U_SPIFFS 100
class ArduinoOTAClass {
public:
  ArduinoOTAClass& setPort(uint16_t port);
  ArduinoOTAClass& setHostname(const char* name);
  ArduinoOTAClass& setPassword(const char* password);
  ArduinoOTAClass& setPasswordHash(const char* hash);
  ArduinoOTAClass& setRebootOnSuccess(bool on);
  ArduinoOTAClass& setMdnsEnabled(bool on);
  ArduinoOTAClass& onStart(std::function<void()> fn);
  ArduinoOTAClass& onEnd(std::function<void()> fn);
  ArduinoOTAClass& onProgress(std::function<void(unsigned int, unsigned int)> fn);
  ArduinoOTAClass& onError(std::function<void(ota_error_t)> fn);
  String getHostname();
  void begin();
  void handle();
  void end();
  int getCommand();
};
extern ArduinoOTAClass ArduinoOTA;
)h"},

    // ---- From one ESP32 to the other
    {"esp_mac.h", kHere, R"py(
import _net
def esp_read_mac(to, kind):
    from _wifi import fill
    fill(to, _net.mac(kind == 1))
    return 0
def esp_efuse_mac_get_default(to): return esp_read_mac(to, 0)
)py", R"h(
#include <esp_err.h>
enum esp_mac_type_t { ESP_MAC_WIFI_STA, ESP_MAC_WIFI_SOFTAP, ESP_MAC_BT, ESP_MAC_ETH };
esp_err_t esp_read_mac(uint8_t* mac, int kind);
esp_err_t esp_efuse_mac_get_default(uint8_t* mac);
)h"},
    {"esp_wifi.h", kHere, R"py(
import _net
from _wifi import WiFi, fill
def esp_wifi_get_mac(which, to):
    fill(to, _net.mac(which == 1))
    return 0
def esp_wifi_set_mac(which, mac):
    if mac[0] & 1: return 0x102  # (such an address means several)
    if which == 0: _net.mac(False, bytes(mac[0:6]))
    return 0
def esp_wifi_set_channel(k, second=0):
    if not 1 <= k <= 14: return 0x102
    if _net.net(): return 0x3003 + 3  # (in a network it stays on that one's)
    _net.tune(k)
    return 0
def esp_wifi_get_channel(k, second=None):
    k[0] = _net.tune()
    if second is not None: second[0] = 0
    return 0
def esp_wifi_set_ps(k):
    _net.dozes(k != 0)
    return 0
def esp_wifi_get_ps(k):
    k[0] = 1 if _net.dozes() else 0
    return 0
def esp_wifi_set_promiscuous(on): return 0
def esp_wifi_set_max_tx_power(p): return 0
def esp_wifi_set_protocol(which, k): return 0
def esp_wifi_set_storage(k): return 0
def esp_wifi_config_espnow_rate(which, k): return 0
def esp_wifi_set_mode(m):
    WiFi.mode(m)
    return 0
def esp_wifi_start():
    WiFi.mode(WiFi.getMode() or 1)
    return 0
def esp_wifi_stop():
    WiFi.mode(0)
    return 0
def esp_wifi_connect():
    WiFi.reconnect()
    return 0
def esp_wifi_disconnect():
    WiFi.disconnect()
    return 0
def esp_wifi_ap_get_sta_list(l):
    all = _net.guests()
    l.num = len(all)
    for k in range(min(10, len(all))):
        fill(l.sta[k].mac, all[k][0])
        l.sta[k].rssi = all[k][2]
    return 0
def esp_wifi_sta_get_ap_info(a):
    n = _net.net()
    if not n: return 0x300F
    fill(a.ssid, (n[0].encode() + bytes(33))[:33])
    fill(a.bssid, n[1])
    a.primary, a.rssi, a.authmode = n[2], _net.strength() or 0, 3
    return 0
)py", R"h(
#include <WiFi.h>
#include <esp_err.h>
#include <esp_mac.h>
enum wifi_interface_t { WIFI_IF_STA, WIFI_IF_AP, ESP_IF_WIFI_STA = 0, ESP_IF_WIFI_AP };
enum wifi_second_chan_t { WIFI_SECOND_CHAN_NONE, WIFI_SECOND_CHAN_ABOVE, WIFI_SECOND_CHAN_BELOW };
enum wifi_storage_t { WIFI_STORAGE_FLASH, WIFI_STORAGE_RAM };
enum wifi_phy_rate_t { WIFI_PHY_RATE_1M_L, WIFI_PHY_RATE_2M_L, WIFI_PHY_RATE_LORA_250K = 0x29, WIFI_PHY_RATE_LORA_500K };
#define WIFI_PROTOCOL_11B 1
#define WIFI_PROTOCOL_11G 2
#define WIFI_PROTOCOL_11N 4
#define WIFI_PROTOCOL_LR 8
struct wifi_sta_info_t { uint8_t mac[6]; int8_t rssi; };
struct wifi_sta_list_t { wifi_sta_info_t sta[10]; int num; };
struct wifi_ap_record_t { uint8_t bssid[6]; uint8_t ssid[33]; uint8_t primary; int8_t rssi; int authmode; };
esp_err_t esp_wifi_get_mac(int which, uint8_t* mac);
esp_err_t esp_wifi_set_mac(int which, const uint8_t* mac);
esp_err_t esp_wifi_set_channel(uint8_t channel, int second);
esp_err_t esp_wifi_get_channel(uint8_t* channel, int* second);
esp_err_t esp_wifi_set_ps(int kind);
esp_err_t esp_wifi_get_ps(int* kind);
esp_err_t esp_wifi_set_promiscuous(bool on);
esp_err_t esp_wifi_set_max_tx_power(int8_t power);
esp_err_t esp_wifi_set_protocol(int which, uint8_t kinds);
esp_err_t esp_wifi_set_storage(int where);
esp_err_t esp_wifi_config_espnow_rate(int which, int rate);
esp_err_t esp_wifi_set_mode(int mode);
esp_err_t esp_wifi_start();
esp_err_t esp_wifi_stop();
esp_err_t esp_wifi_connect();
esp_err_t esp_wifi_disconnect();
esp_err_t esp_wifi_ap_get_sta_list(wifi_sta_list_t* list);
esp_err_t esp_wifi_sta_get_ap_info(wifi_ap_record_t* info);
)h"},
    {"esp_now.h", kHere, R"py(
import _net, _thread
from _wifi import Some, fill
_on, _peers, _got, _went, _begun = False, {}, [None, 0], [None, 0], False
ALL = b"\xff\xff\xff\xff\xff\xff"
def _hear():
    while True:
        r = _net.heard(None)
        if r is None or not _on or _got[0] is None: continue
        mac, b, dbm, when, all = r
        data = bytearray(b)
        if _got[1]: _got[0](mac, data, len(b))  # (as it was before version 3 of the board package)
        else: _got[0](Some(src_addr=mac, des_addr=ALL if all else _net.mac(), rx_ctrl=Some(rssi=dbm, channel=_net.tune(), timestamp=int(when * 1e6), sig_len=len(b))), data, len(b))
def _tell():
    while True:
        r = _net.went(None)
        if r is None or not _on or _went[0] is None: continue
        mac, well = r
        _went[0](mac if _went[1] else Some(des_addr=mac, src_addr=_net.mac(), ifidx=0, data_len=0, tx_status=0 if well else 1), 0 if well else 1)
def esp_now_init():
    global _on, _begun
    if not _net.radio(): return 0x3001  # (WiFi.mode(WIFI_STA) is missing)
    _on = True
    _net.hearken(True)
    if not _begun:
        _begun = True
        _thread.start_new_thread(_hear, ())
        _thread.start_new_thread(_tell, ())
    return 0
def esp_now_deinit():
    global _on
    if not _on: return 0x3065
    _on = False
    _peers.clear()
    _net.hearken(False)
    return 0
def esp_now_get_version(k):
    k[0] = 1
    return 0
def esp_now_register_recv_cb(fn, old=0):
    if not _on: return 0x3065
    _got[:] = [fn, old]
    return 0
def esp_now_unregister_recv_cb(): return esp_now_register_recv_cb(None)
def esp_now_register_send_cb(fn, old=0):
    if not _on: return 0x3065
    _went[:] = [fn, old]
    return 0
def esp_now_unregister_send_cb(): return esp_now_register_send_cb(None)
def _mac(a): return bytes([x & 255 for x in a[0:6]])
def esp_now_add_peer(p):
    if not _on: return 0x3065
    mac = _mac(p.peer_addr)
    if mac in _peers: return 0x306B
    if len(_peers) >= 20: return 0x3068
    _peers[mac] = (p.channel, p.encrypt, _mac(p.lmk))
    return 0
def esp_now_mod_peer(p):
    if _mac(p.peer_addr) not in _peers: return 0x3069
    _peers[_mac(p.peer_addr)] = (p.channel, p.encrypt, _mac(p.lmk))
    return 0
def esp_now_del_peer(mac):
    if not _on: return 0x3065
    return 0x3069 if _peers.pop(_mac(mac), None) is None else 0
def esp_now_is_peer_exist(mac): return _on and _mac(mac) in _peers
def esp_now_get_peer(mac, p):
    if _mac(mac) not in _peers: return 0x3069
    p.channel, p.encrypt = _peers[_mac(mac)][:2]
    fill(p.peer_addr, _mac(mac))
    return 0
def esp_now_get_peer_num(n):
    n.total_num, n.encrypt_num = len(_peers), len([p for p in _peers.values() if p[1]])
    return 0
def esp_now_set_pmk(k): return 0 if _on else 0x3065
def esp_now_send(mac, data, n):
    if not _on: return 0x3065
    if data is None or not 0 < n <= 250: return 0x3066
    b = bytes([x & 255 for x in data[0:n]])
    for to in [_mac(mac)] if mac is not None else list(_peers):
        if to not in _peers: return 0x3069
        if _peers[to][0] not in (0, _net.tune()): return 0x306D  # (the peer's channel is not the one on which this board is)
        _net.shout(to, b)
    return 0
)py", R"h(
#include <esp_err.h>
#include <esp_wifi.h>
#define ESP_ERR_ESPNOW_BASE 0x3064
#define ESP_ERR_ESPNOW_NOT_INIT 0x3065
#define ESP_ERR_ESPNOW_ARG 0x3066
#define ESP_ERR_ESPNOW_NO_MEM 0x3067
#define ESP_ERR_ESPNOW_FULL 0x3068
#define ESP_ERR_ESPNOW_NOT_FOUND 0x3069
#define ESP_ERR_ESPNOW_INTERNAL 0x306A
#define ESP_ERR_ESPNOW_EXIST 0x306B
#define ESP_ERR_ESPNOW_IF 0x306C
#define ESP_ERR_ESPNOW_CHAN 0x306D
#define ESP_NOW_ETH_ALEN 6
#define ESP_NOW_KEY_LEN 16
#define ESP_NOW_MAX_TOTAL_PEER_NUM 20
#define ESP_NOW_MAX_ENCRYPT_PEER_NUM 6
#define ESP_NOW_MAX_DATA_LEN 250
enum esp_now_send_status_t { ESP_NOW_SEND_SUCCESS, ESP_NOW_SEND_FAIL };
struct esp_now_peer_info_t { uint8_t peer_addr[6]; uint8_t lmk[16]; uint8_t channel; wifi_interface_t ifidx; bool encrypt; void* priv; };
struct esp_now_peer_num_t { int total_num; int encrypt_num; };
struct wifi_pkt_rx_ctrl_t { int rssi; unsigned int channel; unsigned int timestamp; unsigned int sig_len; };
struct esp_now_recv_info_t { uint8_t* src_addr; uint8_t* des_addr; wifi_pkt_rx_ctrl_t* rx_ctrl; };
typedef esp_now_recv_info_t esp_now_recv_info;
struct wifi_tx_info_t { uint8_t* des_addr; uint8_t* src_addr; int ifidx; int data_len; int tx_status; };
typedef wifi_tx_info_t esp_now_send_info_t;
typedef void (*esp_now_recv_cb_t)(const esp_now_recv_info_t* info, const uint8_t* data, int n);
typedef void (*esp_now_send_cb_t)(const wifi_tx_info_t* info, esp_now_send_status_t status);
esp_err_t esp_now_init();
esp_err_t esp_now_deinit();
esp_err_t esp_now_get_version(uint32_t* version);
esp_err_t esp_now_register_recv_cb(esp_now_recv_cb_t fn);
esp_err_t esp_now_register_recv_cb(void (*fn)(const uint8_t* mac, const uint8_t* data, int n), int old = 1);
esp_err_t esp_now_unregister_recv_cb();
esp_err_t esp_now_register_send_cb(esp_now_send_cb_t fn);
esp_err_t esp_now_register_send_cb(void (*fn)(const uint8_t* mac, esp_now_send_status_t status), int old = 1);
esp_err_t esp_now_unregister_send_cb();
esp_err_t esp_now_add_peer(const esp_now_peer_info_t* peer);
esp_err_t esp_now_mod_peer(const esp_now_peer_info_t* peer);
esp_err_t esp_now_del_peer(const uint8_t* mac);
esp_err_t esp_now_get_peer(const uint8_t* mac, esp_now_peer_info_t* peer);
esp_err_t esp_now_get_peer_num(esp_now_peer_num_t* n);
bool esp_now_is_peer_exist(const uint8_t* mac);
esp_err_t esp_now_set_pmk(const uint8_t* key);
esp_err_t esp_now_send(const uint8_t* mac, const uint8_t* data, size_t n);
)h"},

    // ---- What time is it?
    {"time.h", kHere, R"py(
import time as _t, _core, _net, _thread, struct
_zone = [0, "GMT", None]  # seconds east of Greenwich and the name; in summer: (seconds, name, when it begins, when it ends)
_told, _asks = [None], [0]
class _Tm:
    def __init__(self): self.tm_sec = self.tm_min = self.tm_hour = self.tm_mday = self.tm_mon = self.tm_year = self.tm_wday = self.tm_yday = self.tm_isdst = 0
def _put(t, to, dst=0):
    d = _t.gmtime(t)
    to.tm_year, to.tm_mon, to.tm_mday, to.tm_hour, to.tm_min, to.tm_sec = d[0] - 1900, d[1] - 1, d[2], d[3], d[4], d[5]
    to.tm_wday, to.tm_yday, to.tm_isdst = (d[6] + 1) % 7, d[7] - 1, dst
    return to
def _rule(s):  # "M3.5.0/2": the last Sunday of March at 2
    day, _, hour = s.partition("/")
    h = hour.split(":") if hour else ["2"]
    m, w, d = [int(x) for x in day[1:].split(".")]
    return m, w, d, int(h[0]) * 3600 + (int(h[1]) * 60 if len(h) > 1 else 0)
def _when(year, r):  # its second in this year, by the clock on the wall
    m, w, d, s = r
    first = _t.mktime((year, m, 1, 0, 0, 0, 0, 0))
    k = (d - (_t.gmtime(first)[6] + 1) % 7) % 7 + 7 * (w - 1)
    long = (_t.mktime((year + m // 12, m % 12 + 1, 1, 0, 0, 0, 0, 0)) - first) // 86400
    while k >= long: k -= 7
    return first + 86400 * k + s
def _off(t):  # how many seconds to add at that time, and is it summer?
    if _zone[2] is None: return _zone[0], 0
    more, name, a, b = _zone[2]
    year = _t.gmtime(t + _zone[0])[0]
    a, b = _when(year, a) - _zone[0], _when(year, b) - more
    summer = a <= t < b if a < b else not b <= t < a
    return (more, 1) if summer else (_zone[0], 0)
def time(to=None):
    t = int(_core.clock()) & 0xffffffff
    if to: to[0] = t
    return t
def _value(t): return t[0] if t is not None else time()
def gmtime_r(t, to): return _put(_value(t), to)
def localtime_r(t, to):
    v = _value(t)
    s, dst = _off(v)
    return _put(v + s, to, dst)
def gmtime(t): return gmtime_r(t, _Tm())
def localtime(t): return localtime_r(t, _Tm())
def mktime(d):
    v = int(_t.mktime((d.tm_year + 1900, d.tm_mon + 1, d.tm_mday, d.tm_hour, d.tm_min, d.tm_sec, 0, 0)))
    s, dst = _off(v - _zone[0])
    _put(v, d, dst)
    return (v - s) & 0xffffffff
def difftime(a, b): return float(a - b)
def _name(d): return _zone[2][1] if d.tm_isdst and _zone[2] else _zone[1]
def written_time(d, how):
    s = _zone[2][0] if d.tm_isdst and _zone[2] else _zone[0]
    how = how.replace("%Z", _name(d)).replace("%z", "%s%02d%02d" % ("-" if s < 0 else "+", abs(s) // 3600, abs(s) // 60 % 60))
    return _t.strftime(how, (d.tm_year + 1900, d.tm_mon + 1, d.tm_mday, d.tm_hour, d.tm_min, d.tm_sec, (d.tm_wday + 6) % 7, d.tm_yday + 1, 0))
def strftime(to, n, how, d):
    b = written_time(d, how).encode()
    if len(b) >= n: return 0
    to[0:len(b) + 1] = list(b) + [0]
    return len(b)
def asctime(d): return written_time(d, "%a %b %e %H:%M:%S %Y\n")
def ctime(t): return asctime(localtime(t))
def tzset(): pass
def setenv(name, v, again=1):
    if name == "TZ": _tz(v)
    return 0
def _tz(s):  # "CET-1CEST,M3.5.0,M10.5.0/3": what stands there is what is missing to Greenwich
    def name(i):
        j = s.find(">", i) + 1 if s[i:i + 1] == "<" else i
        while s[i:i + 1] != "<" and j < len(s) and s[j].isalpha(): j += 1
        return s[i:j].strip("<>"), j
    def hours(i):
        j = i
        while j < len(s) and (s[j].isdigit() or s[j] in "+-:"): j += 1
        p = s[i:j].lstrip("+-").split(":")
        v = int(p[0]) * 3600 + (int(p[1]) * 60 if len(p) > 1 else 0) if p[0] else None
        return -v if v is not None and s[i] == "-" else v, j
    n, i = name(0)
    v, i = hours(i)
    _zone[:] = [-(v or 0), n or "GMT", None]
    if i < len(s) and s[i] != ",":
        n, i = name(i)
        v, i = hours(i)
        r = s[i + 1:].split(",") if s[i:i + 1] == "," else ["M3.2.0", "M11.1.0"]
        if len(r) == 2 and r[0][:1] == "M": _zone[2] = (_zone[0] + 3600 if v is None else -v, n, _rule(r[0]), _rule(r[1]))
def _ask(round, hosts):  # it goes on asking until somebody has told it the time, and then once an hour
    while round == _asks[0]:
        good = False
        if _net.there() and _net.about()[0] != "0.0.0.0":
            for h in hosts:
                a, k = _net.find(h, 3) if h else "", -1
                if a: k = _net.open(False)
                if k < 0: continue
                _net.send(k, b"\x1b" + bytes(47), a, 123)
                r = _net.take(k, 3)
                _net.close(k)
                if r is not None and len(r[0]) >= 48:
                    s, f = struct.unpack("!II", r[0][40:48])
                    _core.clock(s - 2208988800 + f / 4294967296)
                    good = True
                    if _told[0] is not None: _told[0](None)
                    break
        _t.sleep(3600 if good else 1)
def _from(hosts):
    _asks[0] += 1
    _thread.start_new_thread(_ask, (_asks[0], hosts))
def configTime(off, summer, a, b="", c=""):
    s = off + summer
    _zone[:] = [s, "GMT" if s == 0 else "UTC%s%d" % ("+" if s > 0 else "-", abs(s) // 3600), None]
    _from([a, b, c])
def configTzTime(tz, a, b="", c=""):
    _tz(tz)
    _from([a, b, c])
def getLocalTime(d, ms=5000):
    end = _t.ticks_ms() + ms
    while True:
        localtime_r(None, d)
        if d.tm_year > 116: return True
        if _t.ticks_ms() >= end: return False
        _t.sleep(0.01)
def settimeofday(v, zone=None):
    _core.clock(v.tv_sec + v.tv_usec / 1e6)
    return 0
def gettimeofday(v, zone=None):
    t = _core.clock()
    v.tv_sec = int(t)
    v.tv_usec = int((t - int(t)) * 1e6)
    return 0
def sntp_set_time_sync_notification_cb(fn): _told[0] = fn
def sntp_set_sync_interval(ms): pass
def sntp_get_sync_status(): return 1 if _core.clock() > 1e9 else 0
class NTPClass:
    def begin(self, a, b="", ms=0): _from([a.toString() if hasattr(a, "toString") else a, b])
    def waitSet(self, ms=10000):
        end = _t.ticks_ms() + ms
        while _core.clock() < 1e9 and _t.ticks_ms() < end: _t.sleep(0.01)
        return _core.clock() >= 1e9
NTP = NTPClass()
)py", R"h(
struct tm { int tm_sec; int tm_min; int tm_hour; int tm_mday; int tm_mon; int tm_year; int tm_wday; int tm_yday; int tm_isdst; };
struct timeval { time_t tv_sec; long tv_usec; };
time_t time(time_t* to);
time_t mktime(struct tm* t);
struct tm* gmtime(const time_t* t);
struct tm* localtime(const time_t* t);
struct tm* gmtime_r(const time_t* t, struct tm* to);
struct tm* localtime_r(const time_t* t, struct tm* to);
double difftime(time_t a, time_t b);
size_t strftime(char* to, size_t n, const char* how, const struct tm* t);
char* asctime(const struct tm* t);
char* ctime(const time_t* t);
String written_time(const struct tm* t, const char* how = "%c");
void tzset();
int setenv(const char* name, const char* value, int again);
int gettimeofday(struct timeval* t, void* zone);
int settimeofday(const struct timeval* t, const void* zone);
#if defined(ESP32)
bool getLocalTime(struct tm* t, uint32_t ms = 5000);
enum sntp_sync_status_t { SNTP_SYNC_STATUS_RESET, SNTP_SYNC_STATUS_COMPLETED, SNTP_SYNC_STATUS_IN_PROGRESS };
void sntp_set_time_sync_notification_cb(void (*fn)(struct timeval* t));
void sntp_set_sync_interval(uint32_t ms);
int sntp_get_sync_status();
#else
class NTPClass {
public:
  void begin(const char* a, const char* b = "", int ms = 3600);
  bool waitSet(uint32_t ms = 10000);
};
extern NTPClass NTP;
#endif
void configTime(long zone, int summer, const char* a, const char* b = "", const char* c = "");
void configTzTime(const char* zone, const char* a, const char* b = "", const char* c = "");
)h"},
    {"NTPClient.h", kHere, R"py(
import struct, time
class NTPClient:
    def __init__(self, udp, server="pool.ntp.org", off=0, every=60000):
        if isinstance(server, int): server, off = "pool.ntp.org", server
        self.udp, self.server, self.off, self.every, self.port, self.set, self.epoch, self.at = udp, server, off, every, 0, False, 0, 0
    def begin(self, port=1337):
        self.udp.begin(port)
        self.port = port
    def end(self):
        self.udp.stop()
        self.port = 0
    def setPoolServerName(self, s): self.server = s
    def setTimeOffset(self, s): self.off = s
    def setUpdateInterval(self, ms): self.every = ms
    def forceUpdate(self):
        while self.udp.parsePacket(): self.udp.flush()
        if self.udp.beginPacket(self.server, 123):
            self.udp.send(b"\xe3\x00\x06\xec" + bytes(8) + b"1N14" + bytes(32))
            self.udp.endPacket()
        for k in range(100):
            time.sleep(0.01)
            if self.udp.parsePacket() >= 48:
                self.epoch, self.at, self.set = struct.unpack("!I", self.udp._got[40:44])[0] - 2208988800, time.ticks_ms() - 10 * (k + 1), True
                return True
        return False
    def update(self):
        if self.set and time.ticks_ms() - self.at < self.every: return False
        if not self.port: self.begin()
        return self.forceUpdate()
    def isTimeSet(self): return self.set
    def getEpochTime(self): return self.off + self.epoch + (time.ticks_ms() - self.at) // 1000
    def getDay(self): return (self.getEpochTime() // 86400 + 4) % 7
    def getHours(self): return self.getEpochTime() // 3600 % 24
    def getMinutes(self): return self.getEpochTime() // 60 % 60
    def getSeconds(self): return self.getEpochTime() % 60
    def getFormattedTime(self): return "%02d:%02d:%02d" % (self.getHours(), self.getMinutes(), self.getSeconds())
)py", R"h(
#include <Udp.h>
class NTPClient {
public:
  NTPClient(UDP& udp);
  NTPClient(UDP& udp, long offset);
  NTPClient(UDP& udp, const char* server);
  NTPClient(UDP& udp, const char* server, long offset);
  NTPClient(UDP& udp, const char* server, long offset, unsigned long every);
  void begin();
  void begin(unsigned int port);
  void end();
  bool update();
  bool forceUpdate();
  bool isTimeSet();
  int getDay();
  int getHours();
  int getMinutes();
  int getSeconds();
  unsigned long getEpochTime();
  String getFormattedTime();
  void setTimeOffset(int seconds);
  void setUpdateInterval(unsigned long ms);
  void setPoolServerName(const char* name);
};
)h"},
};

}  // namespace

const std::vector<Book>& wifiBooks() { return kBooks; }

}  // namespace ckt
