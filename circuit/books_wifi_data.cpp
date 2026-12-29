// =============================================================================
//  circuit/books_wifi_data.cpp  -  messages and data for Arduino sketches
// =============================================================================
//  PubSubClient.h and AsyncMqttClient.h (MQTT), and the two libraries for JSON, ArduinoJson.h
//  (as its version 7 does it) and Arduino_JSON.h. A place in a document, doc["a"]["b"], is an
//  object that looks up what is there when somebody wants to know it, or puts something there.
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int kHere = Book::Sketch;

const std::vector<Book> kBooks = {
    {"_json", kHere, R"py(
import json, math, _wires
from _sketch import Stream
OK, EMPTY, SHORT, WRONG, ROOM, DEEP = range(6)
class Raw:  # serialized("..."): it is written as it is
    def __init__(self, s): self.s = s
class Bad(Exception): pass
def number(x):  # as ArduinoJson 7 writes one: nine digits after the point, fewer if there are more before it, and none that says nothing
    if x != x or x in (math.inf, -math.inf): return "null"
    a, e = abs(x), 0
    if a >= 1e7 or 0 < a < 1e-5:
        e = int(math.floor(math.log10(a)))
        a /= 10.0 ** e
    s = "%.*f" % (max(0, 10 - len(str(int(a)))), a)
    if "." in s: s = s.rstrip("0").rstrip(".")
    return ("-" if x < 0 else "") + s + ("e%d" % e if e else "")
def narrow(x):  # a float has no more than seven digits: 24.1 and not 24.1000003
    x = float(x)
    return round(x, max(0, 7 - len(str(int(abs(x)))))) if 1e-5 <= abs(x) < 1e7 else x
SIGNS = {'"': '\\"', "\\": "\\\\", "\b": "\\b", "\f": "\\f", "\n": "\\n", "\r": "\\r", "\t": "\\t"}
def quoted(s):
    if any([c in s for c in SIGNS]): s = "".join([SIGNS.get(c, c) for c in s])
    return '"' + s + '"'
def write(v, tab=None):  # tab: how far to the right, for the pretty one
    if v is None: return "null"
    if v is True: return "true"
    if v is False: return "false"
    if isinstance(v, str): return quoted(v)
    if isinstance(v, int): return str(v)
    if isinstance(v, float): return number(v)
    if isinstance(v, Raw): return v.s
    one = isinstance(v, dict)
    if not v: return "{}" if one else "[]"
    if tab is None: return "{" + ",".join([quoted(k) + ":" + write(x) for k, x in v.items()]) + "}" if one else "[" + ",".join([write(x) for x in v]) + "]"
    in_ = "\r\n" + "  " * (tab + 1)
    all = [quoted(k) + ": " + write(x, tab + 1) for k, x in v.items()] if one else [write(x, tab + 1) for x in v]
    return ("{" if one else "[") + in_ + ("," + in_).join(all) + "\r\n" + "  " * tab + ("}" if one else "]")
class Reader:  # it is more patient than others are, and says what is wrong
    def __init__(self, s): self.s, self.i = s, 0
    def skip(self):
        s, i = self.s, self.i
        while i < len(s) and s[i] in " \t\r\n": i += 1
        self.i = i
        if i >= len(s): raise Bad(SHORT)
        return s[i]
    def value(self, deep):
        c = self.skip()
        if c == "{" or c == "[":
            if not deep: raise Bad(DEEP)
            self.i += 1
            all, end = ({}, "}") if c == "{" else ([], "]")
            if self.skip() == end:
                self.i += 1
                return all
            while True:
                if c == "{":
                    k = self.text(self.skip())
                    if self.skip() != ":": raise Bad(WRONG)
                    self.i += 1
                    all[k] = self.value(deep - 1)
                else: all.append(self.value(deep - 1))
                n = self.skip()
                self.i += 1
                if n == end: return all
                if n != ",": raise Bad(WRONG)
        if c == '"' or c == "'": return self.text(c)
        j, s = self.i, self.s
        while j < len(s) and (s[j].isalnum() or s[j] in "+-."): j += 1
        w, self.i = s[self.i:j], j
        if w in ("true", "false", "null"): return {"true": True, "false": False}.get(w)
        if not w: raise Bad(WRONG)
        try: return int(w)
        except ValueError: pass
        try: return float(w)
        except ValueError: raise Bad(SHORT if j == len(s) and any([x.startswith(w) for x in ("true", "false", "null")]) else WRONG)
    def text(self, c):
        s, j = self.s, self.i
        if c != '"' and c != "'":  # (a name without quotes)
            while j < len(s) and (s[j].isalnum() or s[j] == "_"): j += 1
            if j == self.i: raise Bad(WRONG)
            w, self.i = s[self.i:j], j
            return w
        out, j = [], j + 1
        while True:
            if j >= len(s): raise Bad(SHORT)
            x = s[j]
            j += 1
            if x == c: break
            if x == "\\":
                if j >= len(s): raise Bad(SHORT)
                x = s[j]
                j += 1
                if x == "u":
                    try: x = chr(int(s[j:j + 4], 16))
                    except ValueError: raise Bad(SHORT if j + 4 > len(s) else WRONG)
                    j += 4
                elif x in "bfnrt": x = "\b\f\n\r\t"["bfnrt".index(x)]
                elif x not in "\"\\/'": raise Bad(WRONG)
            out.append(x)
        self.i = j
        return "".join(out)
def drawn(f):  # the text of one value that comes from somewhere: it is read no further than to its end
    all, deep, inside, off = bytearray(), 0, 0, False
    while True:
        b = f.next()
        if b < 0: break
        if not all and b in b" \t\r\n": continue
        all.append(b)
        if off: off = False
        elif inside:
            if b == 92: off = True
            elif b == inside: inside = 0
        elif b == 34 or b == 39: inside = b
        elif b in b"{[": deep += 1
        elif b in b"}]": deep -= 1
        if deep <= 0 and not inside and all[0] in b"{[\"'" and len(all) > 1: break
        if all[0] not in b"{[\"'" and b in b" ,\r\n": break
    return _wires.text(all)
def read(s, deep=10):  # (what it says, what is wrong)
    if s is None or not s.strip(): return None, EMPTY
    try: return json.loads(s) if s.count("[") + s.count("{") <= deep else Reader(s).value(deep), OK
    except ValueError: pass
    except Bad as e: return None, e.args[0]
    try: return Reader(s).value(deep), OK
    except Bad as e: return None, e.args[0]
def twin(v):  # (what is put in is a copy)
    return {k: twin(x) for k, x in v.items()} if isinstance(v, dict) else [twin(x) for x in v] if isinstance(v, list) else v
def bare(v):  # what a sketch gives, as it is kept
    if isinstance(v, Place): return twin(v._get())
    return v
class Place:  # doc["a"]["b"]: a place in a document. What is there is looked up when somebody wants to know it
    def __init__(self, of=None, key=None): self._of, self._key = of, key
    def _get(self):
        p, k = self._of._get() if self._of is not None else None, self._key
        if isinstance(k, str): return p.get(k) if isinstance(p, dict) else None
        return p[k] if isinstance(p, list) and k < len(p) else None
    def _there(self):
        p, k = self._of._get() if self._of is not None else None, self._key
        return isinstance(p, dict) and k in p if isinstance(k, str) else isinstance(p, list) and k < len(p)
    def _put(self, v):
        if self._of is None: return False
        k = self._key
        p = self._of._need(dict if isinstance(k, str) else list)
        if p is None: return False
        if isinstance(k, int):
            while len(p) <= k: p.append(None)
        p[k] = v
        return True
    def _need(self, kind):  # an empty place becomes what is needed there
        v = self._get()
        if v is None:
            v = kind()
            if not self._put(v): return None
        return v if isinstance(v, kind) else None
    def __getitem__(self, k): return Place(self, k if isinstance(k, (str, int)) else k.to_chars() if isinstance(k, (Name, Place)) else str(k))
    def becomes(self, v, small=0):
        self._put(narrow(v) if small else bare(v))
        return self
    def set(self, v, small=0): return self._put(narrow(v) if small else bare(v))
    def add(self, v, small=0):
        p = self._need(list)
        if p is None: return False
        p.append(narrow(v) if small else bare(v))
        return True
    def _more(self, v):
        p = self._need(list)
        if p is None: return Held(None)
        p.append(v)
        return Held(v)
    def add_JsonObject(self): return self._more({})
    def add_JsonArray(self): return self._more([])
    def add_JsonVariant(self):
        p = self._need(list)
        return Place(self, len(p) if p is not None else 0)
    def createNestedObject(self, k=None): return self._more({}) if k is None else self[k].to_JsonObject()
    def createNestedArray(self, k=None): return self._more([]) if k is None else self[k].to_JsonArray()
    def to_JsonObject(self):
        v = {}
        return Held(v if self._put(v) else None)
    def to_JsonArray(self):
        v = []
        return Held(v if self._put(v) else None)
    def to_JsonVariant(self):
        self._put(None)
        return self
    # ---- What it is
    def isNull(self): return self._get() is None
    def isUnbound(self): return not self._there()
    def is_char(self): return isinstance(self._get(), str)
    is_String = is_char
    def is_bool(self): return isinstance(self._get(), bool)
    def is_float(self): return isinstance(self._get(), (int, float)) and not self.is_bool()
    is_double = is_float
    def _whole(self, lo, hi):
        v = self._get()
        return isinstance(v, int) and not isinstance(v, bool) and lo <= v <= hi
    def is_int(self): return self._whole(-32768, 32767) if _wires.board() in ("UNO", "NANO") else self._whole(-0x80000000, 0x7fffffff)
    def is_long(self): return self._whole(-0x80000000, 0x7fffffff)
    is_int32_t = is_long
    def is_long_long(self): return self._whole(-0x7fffffffffffffff, 0x7fffffffffffffff)
    is_int64_t = is_long_long
    def is_unsigned_long(self): return self._whole(0, 0xffffffff)
    is_unsigned_int = is_uint32_t = is_unsigned_long
    def is_uint8_t(self): return self._whole(0, 255)
    is_byte = is_unsigned_char = is_uint8_t
    def is_uint16_t(self): return self._whole(0, 65535)
    def is_int16_t(self): return self._whole(-32768, 32767)
    is_short = is_int16_t
    def is_int8_t(self): return self._whole(-128, 127)
    def is_JsonObject(self): return isinstance(self._get(), dict)
    is_JsonObjectConst = is_JsonObject
    def is_JsonArray(self): return isinstance(self._get(), list)
    is_JsonArrayConst = is_JsonArray
    def is_JsonVariant(self): return self._there()
    is_JsonVariantConst = is_JsonVariant
    def containsKey(self, k):
        v = self._get()
        return isinstance(v, dict) and (k if isinstance(k, str) else k.to_chars()) in v
    def size(self):
        v = self._get()
        return len(v) if isinstance(v, (dict, list)) else 0
    def nesting(self):
        def deep(v): return 1 + max([0] + [deep(x) for x in (v.values() if isinstance(v, dict) else v)]) if isinstance(v, (dict, list)) else 0
        return deep(self._get())
    # ---- What it is as something else
    def _number(self):
        v = self._get()
        if isinstance(v, str):
            try: return float(v) if "." in v or "e" in v or "E" in v else int(v)
            except ValueError: return 0
        return v if isinstance(v, (int, float)) else 0
    def to_int(self):
        v = self._number()
        return 0 if v != v or abs(v) > 0x7fffffffffffffff else int(v)
    def _as(self, lo, hi):  # (a number that has no room there becomes 0)
        v = self.to_int()
        return v if lo <= v <= hi else 0
    def as_int(self): return self._as(-32768, 32767) if _wires.board() in ("UNO", "NANO") else self._as(-0x80000000, 0x7fffffff)
    def as_long(self): return self._as(-0x80000000, 0x7fffffff)
    as_int32_t = as_long
    as_long_long = as_int64_t = as_uint64_t = as_unsigned_long_long = to_int
    def as_unsigned_long(self): return self._as(0, 0xffffffff)
    as_unsigned_int = as_unsigned = as_uint32_t = as_time_t = as_size_t = as_unsigned_long
    def as_uint8_t(self): return self._as(0, 255)
    as_byte = as_unsigned_char = as_uint8_t
    def as_uint16_t(self): return self._as(0, 65535)
    def as_int16_t(self): return self._as(-32768, 32767)
    as_short = as_int16_t
    def as_int8_t(self): return self._as(-128, 127)
    def to_float(self): return float(self._number())
    as_float = as_double = to_float
    def __bool__(self):
        v = self._get()
        return v is not None and v is not False and not (isinstance(v, (int, float)) and v == 0)
    as_bool = __bool__
    def to_text(self):
        v = self._get()
        return v if isinstance(v, str) else write(v)
    as_String = to_text
    def to_chars(self):
        v = self._get()
        return v if isinstance(v, str) else None
    as_char = to_chars
    def as_JsonObject(self):
        v = self._get()
        return Held(v if isinstance(v, dict) else None)
    as_JsonObjectConst = as_JsonObject
    def as_JsonArray(self):
        v = self._get()
        return Held(v if isinstance(v, list) else None)
    as_JsonArrayConst = as_JsonArray
    def as_JsonVariant(self): return self
    as_JsonVariantConst = as_JsonVariant
    def __or__(self, other):  # doc["x"] | 5: what is there, if it is of this kind
        v = self._get()
        if isinstance(other, bool): return v if isinstance(v, bool) else other
        if isinstance(other, str) or other is None: return v if isinstance(v, str) else other
        if isinstance(v, bool) or not isinstance(v, (int, float)): return other
        return float(v) if isinstance(other, float) else v if isinstance(v, int) else other
    def __eq__(self, other): return self._get() == (other._get() if isinstance(other, Place) else other)
    def __ne__(self, other): return not self == other
    def __lt__(self, other): return self._number() < other
    def __gt__(self, other): return self._number() > other
    def __le__(self, other): return self._number() <= other
    def __ge__(self, other): return self._number() >= other
    # ---- All that is in it
    def pairs_(self):
        v = self._get()
        return [Pair(k, Place(self, k)) for k in v] if isinstance(v, dict) else []
    def each_(self):
        v = self._get()
        return [Place(self, i) for i in range(len(v))] if isinstance(v, list) else []
    def remove(self, k):
        v = self._get()
        if isinstance(k, (Place, Name)): k = k.to_chars()
        if isinstance(v, dict): v.pop(k, None)
        elif isinstance(v, list) and isinstance(k, int) and k < len(v): v.pop(k)
    def clear(self):
        v = self._get()
        if isinstance(v, (dict, list)): v.clear()
        else: self._put(None)
    def memoryUsage(self): return 0
class Held(Place):  # a JsonObject or JsonArray: it stays with what it was given
    def __init__(self, v=None): self._v = v._get() if isinstance(v, Place) else v
    def _get(self): return self._v
    def _there(self): return self._v is not None
    def _put(self, v): return False
    def becomes(self, v, small=0):
        self._v = v._get() if isinstance(v, Place) else v
        return self
    def set(self, v, small=0):
        v = twin(v._get())
        if type(v) is not type(self._v): return False
        self.clear()
        if isinstance(v, dict): self._v.update(v)
        else: self._v.extend(v)
        return True
class JsonObject(Held):
    def __init__(self, v=None):
        v = v._get() if isinstance(v, Place) else v
        self._v = v if isinstance(v, dict) else None
class JsonArray(Held):
    def __init__(self, v=None):
        v = v._get() if isinstance(v, Place) else v
        self._v = v if isinstance(v, list) else None
)py" R"py(JsonObjectConst, JsonArrayConst = JsonObject, JsonArray
class JsonDocument(Place):
    def __init__(self, room=0): self._v = twin(room._get()) if isinstance(room, Place) else None
    def _get(self): return self._v
    def _there(self): return True
    def _put(self, v):
        self._v = v
        return True
    def clear(self): self._v = None
    def garbageCollect(self): return True
    def shrinkToFit(self): pass
    def overflowed(self): return False
    def capacity(self): return 4096
class Name:  # JsonString
    def __init__(self, s=None): self._s = s
    def c_str(self): return self._s
    to_chars = to_text = c_str
    def isNull(self): return self._s is None
    def size(self): return len(self._s or "")
    def __eq__(self, o): return self._s == (o._s if isinstance(o, Name) else o)
    def __ne__(self, o): return not self == o
class Pair:
    def __init__(self, k, v): self._k, self._v = k, v
    def key(self): return Name(self._k)
    def value(self): return self._v
WORDS = ("Ok", "EmptyInput", "IncompleteInput", "InvalidInput", "NoMemory", "TooDeep")
class DeserializationError:
    def __init__(self, k=0): self._k = k
    def __bool__(self): return self._k != 0
    def __eq__(self, o): return self._k == (o._k if isinstance(o, DeserializationError) else o)
    def __ne__(self, o): return not self == o
    def c_str(self): return WORDS[self._k]
    f_str = to_text = to_chars = c_str
    def code(self): return self._k
class Filter:
    def __init__(self, v): self._f = v._get()
class NestingLimit:
    def __init__(self, n): self._n = n
def kept(v, f):
    if f is True: return v
    if isinstance(v, dict) and isinstance(f, dict): return {k: kept(x, f[k] if k in f else f.get("*")) for k, x in v.items() if (f[k] if k in f else f.get("*"))}
    if isinstance(v, list) and isinstance(f, list) and f: return [kept(x, f[0]) for x in v]
    return None
def deserializeJson(doc, what, n=None, *more):
    how = [x for x in (n,) + more if isinstance(x, (Filter, NestingLimit))]
    if isinstance(what, Place): what = what.to_chars()
    elif isinstance(what, Stream): what = drawn(what)
    elif what is not None and not isinstance(what, str): what = _wires.text(bytes([b & 255 for b in (what[:n] if isinstance(n, int) else what)])).split("\0")[0]
    elif isinstance(n, int) and what is not None: what = what[:n]
    deep = ([x._n for x in how if isinstance(x, NestingLimit)] or [10])[0]
    v, e = read(what, deep)
    for x in how:
        if isinstance(x, Filter): v = kept(v, x._f)
    if isinstance(doc, JsonDocument): doc._v = v
    else: doc._put(v)
    return DeserializationError(e)
def give(s, to, n):  # into an array, a String, or to whoever prints
    b = s.encode()
    if hasattr(to, "write"): return to.write(b, len(b))
    if len(to) == 1 and isinstance(to[0], str):
        to[0] = s
        return len(b)
    b = b[:max(0, (len(to) if n < 0 else min(n, len(to))) - 1)]
    to[0:len(b) + 1] = list(b) + [0]
    return len(b)
def serializeJson(v, to, n=-1): return give(write(v._get()), to, n)
def serializeJsonPretty(v, to, n=-1): return give(write(v._get(), 0), to, n)
def measureJson(v): return len(write(v._get()).encode())
def measureJsonPretty(v): return len(write(v._get(), 0).encode())
def serialized(s, n=-1): return Fixed(Raw(s if n < 0 else s[:n]))
class Fixed(Place):
    def __init__(self, v): self._v = v
    def _get(self): return self._v
JsonVariant = JsonVariantConst = Place
JsonString = Name
JsonPair = JsonPairConst = Pair
)py", nullptr},
    {"_mqtt", kHere, R"py(
import _net, struct, time, _core
from _wifi import Client, IPAddress
from _http import raw
from _sketch import Print
def said(b): return len(b).to_bytes(2, "big") + b
def long(n):
    out = bytearray()
    while True:
        out.append(n & 127 | (128 if n > 127 else 0))
        n >>= 7
        if not n: return bytes(out)
class PubSubClient(Print):
    def __init__(self, a=None, b=None, c=None, d=None):  # (client), (address, port, client), (address, port, what is called, client)
        self._c, self._to, self._fn, self._state, self._room, self._keep, self._wait, self._id, self._out = None, None, None, -1, 256, 15, 15, 0, None
        if b is None: self._c = a
        else:
            self.setServer(a, b)
            self._c = c if d is None else d
            if d is not None: self._fn = c
        self._sent = self._got = 0
        self._asked = False
    def setServer(self, host, port):
        self._to = (host if isinstance(host, (str, IPAddress)) else IPAddress(host)), port
        return self
    def setCallback(self, fn):
        self._fn = fn
        return self
    def setClient(self, c):
        self._c = c
        return self
    def setStream(self, s): return self
    def setKeepAlive(self, s):
        self._keep = s
        return self
    def setSocketTimeout(self, s):
        self._wait = s
        return self
    def setBufferSize(self, n):
        if n: self._room = n
        return n > 0
    def getBufferSize(self): return self._room
    def state(self): return self._state
    def _put(self, kind, b):
        self._sent = time.ticks_ms()
        return self._c.send(bytes([kind]) + long(len(b)) + b) > 0
    def _take(self, seconds):  # one message: (kind, its bytes); None: none has come
        k = self._c._k
        h = _net.get(k, 1, seconds, 1) if k is not None else b""
        if type(h) is not bytes or not h: return None
        n = by = 0
        while True:
            x = _net.get(k, 1, self._wait, 1)
            if type(x) is not bytes or not x: return None
            n |= (x[0] & 127) << by
            by += 7
            if x[0] < 128: break
        b = _net.get(k, n, self._wait, 1) if n else b""
        if type(b) is not bytes or len(b) < n: return None
        self._got = time.ticks_ms()
        return h[0], b if n + 1 + by // 7 <= self._room else None  # (for one that is longer than the buffer it has no room)
    def connect(self, id, *more):  # user, password / will: topic, qos, retain, message / both, and whether it begins anew
        if self.connected(): return True
        user = word = topic = message = None
        qos, stays, anew = 0, False, True
        if len(more) == 2: user, word = more
        elif len(more) == 4: topic, qos, stays, message = more
        elif len(more) >= 6:
            user, word, topic, qos, stays, message = more[:6]
            if len(more) > 6: anew = more[6]
        if self._c is None or self._to is None or not self._c.connect(self._to[0], self._to[1]):
            self._state = -2
            return False
        how = (2 if anew else 0) | (4 | qos << 3 | (32 if stays else 0) if topic is not None else 0) | (128 if user is not None else 0) | (64 if user is not None and word is not None else 0)
        b = b"\x00\x04MQTT\x04" + bytes([how]) + self._keep.to_bytes(2, "big") + said(id.encode())
        if topic is not None: b += said(topic.encode()) + said(message.encode())
        if user is not None:
            b += said(user.encode())
            if word is not None: b += said(word.encode())
        self._put(0x10, b)
        r = self._take(self._wait)
        if r is None or r[0] != 0x20 or len(r[1]) != 2 or r[1][1]:
            self._state = -4 if r is None else r[1][1] if r[0] == 0x20 and len(r[1]) == 2 else -2
            self._c.stop()
            return False
        self._state, self._asked = 0, False
        return True
    def connected(self):
        if self._c is None: return False
        if self._c.connected(): return self._state == 0
        if self._state == 0:
            self._state = -3
            self._c.stop()
        return False
    def disconnect(self):
        self._c.send(b"\xe0\x00")
        self._state = -1
        self._c.stop()
    def loop(self, nap=0.0005):
        if not self.connected(): return False
        now, keep = time.ticks_ms(), self._keep * 1000
        if now - self._sent > keep or now - self._got > keep:
            if self._asked:
                self._state = -4
                self._c.stop()
                return False
            self._put(0xc0, b"")
            self._got, self._asked = now, True
        _net.wait([(self._c._k, 1)], nap)
        r = self._take(0)
        if r is None or r[1] is None: return self.connected()
        self._came(*r)
        return self.connected()
    def _came(self, kind, b):
        if kind >> 4 == 3:
            n = b[0] << 8 | b[1]
            topic, i = b[2:2 + n], 2 + n
            if kind & 6:
                self._put(0x40, b[i:i + 2])
                i += 2
            if self._fn is not None: self._fn(_core.chars(topic), bytearray(b[i:] + b"\0"), len(b) - i)
        elif kind == 0xc0: self._put(0xd0, b"")
        elif kind == 0xd0: self._asked = False
    def publish(self, topic, b="", n=None, stays=None):
        if isinstance(n, bool): n, stays = None, n
        b = raw(b, -1 if n is None else n)
        t = topic.encode()
        if not self.connected() or 7 + len(t) + len(b) > self._room: return False  # (the whole message has to fit into the buffer: setBufferSize())
        return self._put(0x31 if stays else 0x30, said(t) + b)
    publish_P = publish
    def beginPublish(self, topic, n, stays):
        if not self.connected(): return False
        self._out = [0x31 if stays else 0x30, said(topic.encode())]
        return True
    def send(self, b):  # (print() between beginPublish() and endPublish())
        if self._out is None: return 0
        self._out[1] += b
        return len(b)
    def endPublish(self):
        o, self._out = self._out, None
        return 1 if o is not None and self._put(o[0], o[1]) else 0
    def _next(self):
        self._id = self._id % 65535 + 1
        return self._id.to_bytes(2, "big")
    def subscribe(self, topic, qos=0): return 0 <= qos <= 1 and self.connected() and self._put(0x82, self._next() + said(topic.encode()) + bytes([qos]))
    def unsubscribe(self, topic): return self.connected() and self._put(0xa2, self._next() + said(topic.encode()))
)py", nullptr},
    {"ArduinoJson.h", kHere, "from _json import *\n", R"h(
#include <Stream.h>
#define ARDUINOJSON_VERSION "7.4.2"
#define ARDUINOJSON_VERSION_MAJOR 7
#define JSON_ARRAY_SIZE(n) ((n) * 8)
#define JSON_OBJECT_SIZE(n) ((n) * 16)
#define JSON_STRING_SIZE(n) ((n) + 1)
class JsonVariant;
class JsonObject;
class JsonArray;
class JsonPair;
class JsonString {
public:
  JsonString();
  JsonString(const char* text);
  const char* c_str();
  bool isNull();
  size_t size();
  operator const char*();
  bool operator==(const char* text);
  bool operator!=(const char* text);
};
class JsonVariantConst {
public:
  JsonVariantConst();
  JsonVariant operator[](const char* key);
  JsonVariant operator[](int i);
  JsonVariant operator[](const JsonVariantConst& key);
  JsonVariant operator[](const JsonString& key);
  bool isNull();
  bool isUnbound();
  bool containsKey(const char* key);
  bool containsKey(const JsonVariantConst& key);
  size_t size();
  size_t nesting();
  size_t memoryUsage();
  operator bool();
  operator int();
  operator double();
  operator String();
  operator const char*();
  const char* as_char();
  String as_String();
  bool as_bool();
  int as_int();
  long as_long();
  float as_float();
  double as_double();
  unsigned int as_unsigned_int();
  unsigned int as_unsigned();
  unsigned long as_unsigned_long();
  long long as_long_long();
  unsigned long long as_unsigned_long_long();
  uint8_t as_byte();
  uint8_t as_unsigned_char();
  short as_short();
  size_t as_size_t();
  time_t as_time_t();
  uint8_t as_uint8_t();
  int8_t as_int8_t();
  uint16_t as_uint16_t();
  int16_t as_int16_t();
  uint32_t as_uint32_t();
  int32_t as_int32_t();
  uint64_t as_uint64_t();
  int64_t as_int64_t();
  bool is_char();
  bool is_String();
  bool is_bool();
  bool is_int();
  bool is_long();
  bool is_float();
  bool is_double();
  bool is_unsigned_int();
  bool is_unsigned_long();
  bool is_long_long();
  bool is_byte();
  bool is_unsigned_char();
  bool is_short();
  bool is_uint8_t();
  bool is_int8_t();
  bool is_uint16_t();
  bool is_int16_t();
  bool is_uint32_t();
  bool is_int32_t();
  bool is_int64_t();
  bool is_JsonObject();
  bool is_JsonArray();
  bool is_JsonVariant();
  bool is_JsonObjectConst();
  bool is_JsonArrayConst();
  bool is_JsonVariantConst();
  JsonObject as_JsonObject();
  JsonArray as_JsonArray();
  JsonVariant as_JsonVariant();
  JsonObject as_JsonObjectConst();
  JsonArray as_JsonArrayConst();
  JsonVariant as_JsonVariantConst();
  const char* operator|(const char* otherwise);
  bool operator|(bool otherwise);
  int operator|(int otherwise);
  long operator|(long otherwise);
  unsigned long operator|(unsigned long otherwise);
  long long operator|(long long otherwise);
  double operator|(double otherwise);
  float operator|(float otherwise);
  bool operator==(const char* other);
  bool operator==(int other);
  bool operator==(long other);
  bool operator==(double other);
  bool operator==(bool other);
  bool operator!=(const char* other);
  bool operator!=(int other);
  bool operator!=(long other);
  bool operator!=(double other);
  bool operator!=(bool other);
  bool operator<(double other);
  bool operator>(double other);
  bool operator<=(double other);
  bool operator>=(double other);
  JsonVariant* each_();
};
class JsonVariant : public JsonVariantConst {
public:
  JsonVariant();
  JsonVariant& operator=(void* nothing);
  bool set(void* nothing);
  bool add(void* nothing);
  JsonVariant& operator=(const char* v);
  JsonVariant& operator=(bool v);
  JsonVariant& operator=(int v);
  JsonVariant& operator=(unsigned int v);
  JsonVariant& operator=(long v);
  JsonVariant& operator=(unsigned long v);
  JsonVariant& operator=(long long v);
  JsonVariant& operator=(unsigned long long v);
  JsonVariant& operator=(double v);
  JsonVariant& operator=(float v, int narrow = 1);
  JsonVariant& operator=(const JsonVariantConst& v);
  bool set(const char* v);
  bool set(bool v);
  bool set(int v);
  bool set(unsigned int v);
  bool set(long v);
  bool set(unsigned long v);
  bool set(long long v);
  bool set(unsigned long long v);
  bool set(double v);
  bool set(float v, int narrow = 1);
  bool set(const JsonVariantConst& v);
  bool add(const char* v);
  bool add(bool v);
  bool add(int v);
  bool add(unsigned int v);
  bool add(long v);
  bool add(unsigned long v);
  bool add(long long v);
  bool add(unsigned long long v);
  bool add(double v);
  bool add(float v, int narrow = 1);
  bool add(const JsonVariantConst& v);
  JsonObject add_JsonObject();
  JsonArray add_JsonArray();
  JsonVariant add_JsonVariant();
  JsonObject to_JsonObject();
  JsonArray to_JsonArray();
  JsonVariant to_JsonVariant();
  JsonObject createNestedObject();
  JsonObject createNestedObject(const char* key);
  JsonArray createNestedArray();
  JsonArray createNestedArray(const char* key);
  void remove(const char* key);
  void remove(int i);
  void clear();
};
class JsonObject : public JsonVariant {
public:
  JsonObject();
  JsonObject(const JsonVariantConst& v);
  JsonPair* pairs_();
};
class JsonArray : public JsonVariant {
public:
  JsonArray();
  JsonArray(const JsonVariantConst& v);
};
typedef JsonObject JsonObjectConst;
typedef JsonArray JsonArrayConst;
class JsonPair {
public:
  JsonString key();
  JsonVariant value();
};
typedef JsonPair JsonPairConst;
class JsonDocument : public JsonVariant {
public:
  JsonDocument();
  JsonDocument(const JsonVariantConst& v);
  JsonDocument(int room);
  bool garbageCollect();
  void shrinkToFit();
  bool overflowed();
  size_t capacity();
};
template <int N> using StaticJsonDocument = JsonDocument;
typedef JsonDocument DynamicJsonDocument;
class DeserializationError {
public:
  enum Code { Ok, EmptyInput, IncompleteInput, InvalidInput, NoMemory, TooDeep };
  DeserializationError();
  DeserializationError(int code);
  operator bool();
  bool operator==(int code);
  bool operator!=(int code);
  const char* c_str();
  const char* f_str();
  int code();
};
namespace DeserializationOption {
class Filter { public: Filter(const JsonVariantConst& filter); };
class NestingLimit { public: NestingLimit(int most); };
}
DeserializationError deserializeJson(JsonDocument& doc, const char* text);
DeserializationError deserializeJson(JsonDocument& doc, const char* text, Filter filter);
DeserializationError deserializeJson(JsonDocument& doc, const char* text, NestingLimit most);
DeserializationError deserializeJson(JsonDocument& doc, const char* text, Filter filter, NestingLimit most);
DeserializationError deserializeJson(JsonDocument& doc, const char* text, size_t n);
DeserializationError deserializeJson(JsonDocument& doc, const char* text, size_t n, Filter filter);
DeserializationError deserializeJson(JsonDocument& doc, const char* text, size_t n, NestingLimit most);
DeserializationError deserializeJson(JsonDocument& doc, const char* text, size_t n, Filter filter, NestingLimit most);
DeserializationError deserializeJson(JsonDocument& doc, const uint8_t* text);
DeserializationError deserializeJson(JsonDocument& doc, const uint8_t* text, Filter filter);
DeserializationError deserializeJson(JsonDocument& doc, const uint8_t* text, NestingLimit most);
DeserializationError deserializeJson(JsonDocument& doc, const uint8_t* text, Filter filter, NestingLimit most);
DeserializationError deserializeJson(JsonDocument& doc, const uint8_t* text, size_t n);
DeserializationError deserializeJson(JsonDocument& doc, const uint8_t* text, size_t n, Filter filter);
DeserializationError deserializeJson(JsonDocument& doc, const uint8_t* text, size_t n, NestingLimit most);
DeserializationError deserializeJson(JsonDocument& doc, const uint8_t* text, size_t n, Filter filter, NestingLimit most);
DeserializationError deserializeJson(JsonDocument& doc, Stream& from);
DeserializationError deserializeJson(JsonDocument& doc, Stream& from, Filter filter);
DeserializationError deserializeJson(JsonDocument& doc, Stream& from, NestingLimit most);
DeserializationError deserializeJson(JsonDocument& doc, Stream& from, Filter filter, NestingLimit most);
DeserializationError deserializeJson(JsonDocument& doc, const JsonVariantConst& text);
DeserializationError deserializeJson(JsonDocument& doc, const JsonVariantConst& text, Filter filter);
DeserializationError deserializeJson(JsonDocument& doc, const JsonVariantConst& text, NestingLimit most);
DeserializationError deserializeJson(JsonDocument& doc, const JsonVariantConst& text, Filter filter, NestingLimit most);
DeserializationError deserializeJson(JsonVariant& doc, const char* text);
DeserializationError deserializeJson(JsonVariant& doc, const char* text, Filter filter);
DeserializationError deserializeJson(JsonVariant& doc, const char* text, NestingLimit most);
DeserializationError deserializeJson(JsonVariant& doc, const char* text, Filter filter, NestingLimit most);
DeserializationError deserializeJson(JsonVariant& doc, const char* text, size_t n);
DeserializationError deserializeJson(JsonVariant& doc, const char* text, size_t n, Filter filter);
DeserializationError deserializeJson(JsonVariant& doc, const char* text, size_t n, NestingLimit most);
DeserializationError deserializeJson(JsonVariant& doc, const char* text, size_t n, Filter filter, NestingLimit most);
DeserializationError deserializeJson(JsonVariant& doc, const uint8_t* text);
DeserializationError deserializeJson(JsonVariant& doc, const uint8_t* text, Filter filter);
DeserializationError deserializeJson(JsonVariant& doc, const uint8_t* text, NestingLimit most);
DeserializationError deserializeJson(JsonVariant& doc, const uint8_t* text, Filter filter, NestingLimit most);
DeserializationError deserializeJson(JsonVariant& doc, const uint8_t* text, size_t n);
DeserializationError deserializeJson(JsonVariant& doc, const uint8_t* text, size_t n, Filter filter);
DeserializationError deserializeJson(JsonVariant& doc, const uint8_t* text, size_t n, NestingLimit most);
DeserializationError deserializeJson(JsonVariant& doc, const uint8_t* text, size_t n, Filter filter, NestingLimit most);
DeserializationError deserializeJson(JsonVariant& doc, Stream& from);
DeserializationError deserializeJson(JsonVariant& doc, Stream& from, Filter filter);
DeserializationError deserializeJson(JsonVariant& doc, Stream& from, NestingLimit most);
DeserializationError deserializeJson(JsonVariant& doc, Stream& from, Filter filter, NestingLimit most);
DeserializationError deserializeJson(JsonVariant& doc, const JsonVariantConst& text);
DeserializationError deserializeJson(JsonVariant& doc, const JsonVariantConst& text, Filter filter);
DeserializationError deserializeJson(JsonVariant& doc, const JsonVariantConst& text, NestingLimit most);
DeserializationError deserializeJson(JsonVariant& doc, const JsonVariantConst& text, Filter filter, NestingLimit most);
size_t serializeJson(const JsonVariantConst& v, Print& to);
size_t serializeJson(const JsonVariantConst& v, String& to);
size_t serializeJson(const JsonVariantConst& v, char* to);
size_t serializeJson(const JsonVariantConst& v, char* to, size_t n);
size_t serializeJson(const JsonVariantConst& v, uint8_t* to, size_t n);
size_t serializeJsonPretty(const JsonVariantConst& v, Print& to);
size_t serializeJsonPretty(const JsonVariantConst& v, String& to);
size_t serializeJsonPretty(const JsonVariantConst& v, char* to);
size_t serializeJsonPretty(const JsonVariantConst& v, char* to, size_t n);
size_t serializeJsonPretty(const JsonVariantConst& v, uint8_t* to, size_t n);
size_t measureJson(const JsonVariantConst& v);
size_t measureJsonPretty(const JsonVariantConst& v);
JsonVariant serialized(const char* text);
JsonVariant serialized(const char* text, size_t n);
)h"},
    {"Arduino_JSON.h", kHere, R"py(
from _json import Place, Held, read, write, twin, narrow, OK
class JSONVar(Place):
    def __init__(self, v=None):
        self._of, self._key, self._none = None, None, True
        if v is not None: self.becomes(v)
        else: self._v = None
    def _get(self): return self._v if self._of is None else Place._get(self)
    def _put(self, v):
        if self._of is None:
            self._v = v
            return True
        return Place._put(self, v)
    def __getitem__(self, k):
        r = JSONVar()
        r._of, r._key = self, k if isinstance(k, (str, int)) else k._get()
        return r
    def becomes(self, v, small=0):
        self._put(narrow(v) if small else twin(v._get()) if isinstance(v, Place) else v)
        return self
    def length(self):
        v = self._get()
        return len(v) if isinstance(v, (str, list)) else -1
    def keys(self):
        v = self._get()
        return JSONVar.of(list(v) if isinstance(v, dict) else None)
    def of(v):
        r = JSONVar()
        r._v = v
        return r
    def hasOwnProperty(self, k):
        v = self._get()
        return isinstance(v, dict) and k in v
    def hasPropertyEqual(self, k, x): return self.hasOwnProperty(k) and self._get()[k] == (x._get() if isinstance(x, Place) else x)
    def __bool__(self): return bool(self._get())
    def __eq__(self, o): return self._get() == (o._get() if isinstance(o, Place) else o)
class JSONClass:
    def parse(self, s):
        v, e = read(s, 20)
        r = JSONVar.of(v)
        r._wrong = e != OK
        return r
    def stringify(self, v): return write(v._get())
    def typeof(self, v):
        if getattr(v, "_wrong", False) or v._of is not None and not v._there(): return "undefined"
        v = v._get()
        return "null" if v is None else "boolean" if isinstance(v, bool) else "string" if isinstance(v, str) else "number" if isinstance(v, (int, float)) else "array" if isinstance(v, list) else "object"
JSON = JSONClass()
undefined = JSONVar()
)py", R"h(
#include <Print.h>
class JSONVar {
public:
  JSONVar();
  JSONVar(const JSONVar& v);
  JSONVar(const char* v);
  JSONVar(bool v);
  JSONVar(int v);
  JSONVar(unsigned int v);
  JSONVar(long v);
  JSONVar(unsigned long v);
  JSONVar(double v);
  JSONVar& operator=(const char* v);
  JSONVar& operator=(bool v);
  JSONVar& operator=(int v);
  JSONVar& operator=(unsigned int v);
  JSONVar& operator=(long v);
  JSONVar& operator=(unsigned long v);
  JSONVar& operator=(double v);
  JSONVar& operator=(float v, int narrow = 1);
  JSONVar& operator=(const JSONVar& v);
  JSONVar& operator=(void* nothing);
  JSONVar operator[](const char* key);
  JSONVar operator[](int i);
  JSONVar operator[](const JSONVar& key);
  operator bool();
  operator int();
  operator double();
  operator const char*();
  operator String();
  bool operator==(const JSONVar& other);
  bool operator==(const char* other);
  int length();
  JSONVar keys();
  bool hasOwnProperty(const char* key);
  bool hasPropertyEqual(const char* key, const char* value);
};
class JSONClass {
public:
  JSONVar parse(const char* text);
  String stringify(const JSONVar& v);
  String typeof(const JSONVar& v);
};
extern JSONClass JSON;
extern JSONVar undefined;
)h"},
    {"PubSubClient.h", kHere, "from _mqtt import *\n", R"h(
#include <WiFi.h>
#define MQTT_CONNECTION_TIMEOUT -4
#define MQTT_CONNECTION_LOST -3
#define MQTT_CONNECT_FAILED -2
#define MQTT_DISCONNECTED -1
#define MQTT_CONNECTED 0
#define MQTT_CONNECT_BAD_PROTOCOL 1
#define MQTT_CONNECT_BAD_CLIENT_ID 2
#define MQTT_CONNECT_UNAVAILABLE 3
#define MQTT_CONNECT_BAD_CREDENTIALS 4
#define MQTT_CONNECT_UNAUTHORIZED 5
#define MQTTQOS0 0
#define MQTTQOS1 1
#ifndef MQTT_MAX_PACKET_SIZE
#define MQTT_MAX_PACKET_SIZE 256
#endif
#define MQTT_CALLBACK_SIGNATURE std::function<void(char*, uint8_t*, unsigned int)> callback
class PubSubClient : public Print {
public:
  PubSubClient();
  PubSubClient(Client& client);
  PubSubClient(const char* host, uint16_t port, Client& client);
  PubSubClient(const char* host, uint16_t port, std::function<void(char*, uint8_t*, unsigned int)> fn, Client& client);
  PubSubClient& setServer(const char* host, uint16_t port);
  PubSubClient(IPAddress host, uint16_t port, Client& client);
  PubSubClient(IPAddress host, uint16_t port, std::function<void(char*, uint8_t*, unsigned int)> fn, Client& client);
  PubSubClient& setServer(IPAddress host, uint16_t port);
  PubSubClient(const uint8_t* host, uint16_t port, Client& client);
  PubSubClient(const uint8_t* host, uint16_t port, std::function<void(char*, uint8_t*, unsigned int)> fn, Client& client);
  PubSubClient& setServer(const uint8_t* host, uint16_t port);
  PubSubClient& setCallback(std::function<void(char*, uint8_t*, unsigned int)> fn);
  PubSubClient& setClient(Client& client);
  PubSubClient& setKeepAlive(uint16_t seconds);
  PubSubClient& setSocketTimeout(uint16_t seconds);
  bool setBufferSize(uint16_t n);
  uint16_t getBufferSize();
  bool connect(const char* id);
  bool connect(const char* id, const char* user, const char* password);
  bool connect(const char* id, const char* willTopic, uint8_t willQos, bool willRetain, const char* willMessage);
  bool connect(const char* id, const char* user, const char* password, const char* willTopic, uint8_t willQos, bool willRetain, const char* willMessage);
  bool connect(const char* id, const char* user, const char* password, const char* willTopic, uint8_t willQos, bool willRetain, const char* willMessage, bool cleanSession);
  void disconnect();
  bool publish(const char* topic, const char* payload);
  bool publish(const char* topic, const char* payload, bool retained);
  bool publish(const char* topic, const uint8_t* payload, unsigned int n);
  bool publish(const char* topic, const char* payload, unsigned int n);
  bool publish(const char* topic, const uint8_t* payload, unsigned int n, bool retained);
  bool publish(const char* topic, const char* payload, unsigned int n, bool retained);
  bool beginPublish(const char* topic, unsigned int n, bool retained);
  int endPublish();
  bool subscribe(const char* topic);
  bool subscribe(const char* topic, uint8_t qos);
  bool unsubscribe(const char* topic);
  bool loop();
  bool connected();
  int state();
};
)h"},
    {"AsyncMqttClient.h", kHere, R"py(
import _thread, _core
from _mqtt import PubSubClient, said
from _wifi import Client as WiFiClient, WiFi
from _http import raw
class AsyncMqttClientMessageProperties:
    def __init__(self, qos, dup, retain): self.qos, self.dup, self.retain = qos, dup, retain
class _Talk(PubSubClient):  # everything that the broker says is told on
    def __init__(self, owner):
        PubSubClient.__init__(self, WiFiClient())
        self._owner, self._room = owner, 1 << 20
    def _came(self, kind, b):
        tell, what, n = self._owner._tell, kind >> 4, b[0] << 8 | b[1] if len(b) > 1 else 0
        if what == 3:
            topic, qos, i = b[2:2 + n], kind >> 1 & 3, 2 + n
            if qos:
                self._put(0x40 if qos == 1 else 0x50, b[i:i + 2])
                i += 2
            tell("message", _core.chars(topic), _core.chars(b[i:]), AsyncMqttClientMessageProperties(qos, kind & 8 > 0, kind & 1 > 0), len(b) - i, 0, len(b) - i)
        elif what == 5: self._put(0x62, b[:2])
        elif what == 6: self._put(0x70, b[:2])
        elif what == 4 or what == 7: tell("publish", n)
        elif what == 9: tell("subscribe", n, b[2])
        elif what == 11: tell("unsubscribe", n)
        else: PubSubClient._came(self, kind, b)
class AsyncMqttClient:
    def __init__(self):
        self._t, self._on, self._busy, self._live = _Talk(self), {}, False, False
        self._who, self._user, self._word, self._will, self._fresh = None, None, None, (None, 0, False, ""), True
    def setKeepAlive(self, s):
        self._t.setKeepAlive(s)
        return self
    def setClientId(self, id):
        self._who = id
        return self
    def getClientId(self):
        if self._who is None: self._who = "esp32-" + WiFi.macAddress().replace(":", "").lower()
        return self._who
    def setCleanSession(self, on):
        self._fresh = on
        return self
    def setMaxTopicLength(self, n): return self
    def setCredentials(self, user, word=None):
        self._user, self._word = user, word
        return self
    def setWill(self, topic, qos, stays, payload=None, n=0):
        self._will = (topic, qos, stays, "" if payload is None else payload[:n] if n else payload)
        return self
    def setServer(self, host, port):
        self._t.setServer(host, port)
        return self
    def _note(self, what, fn):
        self._on.setdefault(what, []).append(fn)
        return self
    def onConnect(self, fn): return self._note("connect", fn)
    def onDisconnect(self, fn): return self._note("disconnect", fn)
    def onSubscribe(self, fn): return self._note("subscribe", fn)
    def onUnsubscribe(self, fn): return self._note("unsubscribe", fn)
    def onMessage(self, fn): return self._note("message", fn)
    def onPublish(self, fn): return self._note("publish", fn)
    def _tell(self, what, *args):
        for fn in self._on.get(what, ()): fn(*args)
    def connected(self): return self._live
    def connect(self):
        if self._busy: return
        self._busy = True
        _thread.start_new_thread(self._run, ())
    def _run(self):
        t = self._t
        if t.connect(self.getClientId(), self._user, self._word, *self._will, self._fresh):
            self._live = True
            self._tell("connect", False)
            while t.loop(0.1): pass
        self._live = self._busy = False
        self._tell("disconnect", t.state() if 0 < t.state() < 6 else 0)
    def disconnect(self, force=False):
        if self._live: self._t.disconnect()
    def _ask(self, kind, b):
        if not self._live: return 0
        n = self._t._next()
        self._t._put(kind, n + b)
        return n[0] << 8 | n[1]
    def subscribe(self, topic, qos): return self._ask(0x82, said(topic.encode()) + bytes([qos]))
    def unsubscribe(self, topic): return self._ask(0xa2, said(topic.encode()))
    def publish(self, topic, qos, stays, payload=None, n=0, dup=False, id=0):
        if not self._live: return 0
        head, mine = said(topic.encode()), b"\0\1"  # (without a grade it has no number: 1)
        if qos:
            mine = id.to_bytes(2, "big") if id else self._t._next()
            head += mine
        self._t._put(0x30 | (8 if dup else 0) | qos << 1 | (1 if stays else 0), head + raw(payload, n if n else -1))
        return mine[0] << 8 | mine[1]
)py", R"h(
#include <WiFi.h>
#include <functional>
enum class AsyncMqttClientDisconnectReason : int8_t { TCP_DISCONNECTED = 0, MQTT_UNACCEPTABLE_PROTOCOL_VERSION = 1, MQTT_IDENTIFIER_REJECTED = 2, MQTT_SERVER_UNAVAILABLE = 3,
  MQTT_MALFORMED_CREDENTIALS = 4, MQTT_NOT_AUTHORIZED = 5, ESP8266_NOT_ENOUGH_SPACE = 6, TLS_BAD_FINGERPRINT = 7 };
class AsyncMqttClientMessageProperties { public: uint8_t qos; bool dup; bool retain; };
class AsyncMqttClient {
public:
  AsyncMqttClient();
  AsyncMqttClient& setKeepAlive(uint16_t seconds);
  AsyncMqttClient& setClientId(const char* id);
  AsyncMqttClient& setCleanSession(bool on);
  AsyncMqttClient& setMaxTopicLength(uint16_t n);
  AsyncMqttClient& setCredentials(const char* user);
  AsyncMqttClient& setCredentials(const char* user, const char* password);
  AsyncMqttClient& setWill(const char* topic, uint8_t qos, bool retain);
  AsyncMqttClient& setWill(const char* topic, uint8_t qos, bool retain, const char* payload);
  AsyncMqttClient& setWill(const char* topic, uint8_t qos, bool retain, const char* payload, size_t length);
  AsyncMqttClient& setServer(IPAddress host, uint16_t port);
  AsyncMqttClient& setServer(const char* host, uint16_t port);
  AsyncMqttClient& onConnect(std::function<void(bool)> fn);
  AsyncMqttClient& onDisconnect(std::function<void(AsyncMqttClientDisconnectReason)> fn);
  AsyncMqttClient& onSubscribe(std::function<void(uint16_t, uint8_t)> fn);
  AsyncMqttClient& onUnsubscribe(std::function<void(uint16_t)> fn);
  AsyncMqttClient& onMessage(std::function<void(char*, char*, AsyncMqttClientMessageProperties, size_t, size_t, size_t)> fn);
  AsyncMqttClient& onPublish(std::function<void(uint16_t)> fn);
  bool connected();
  void connect();
  void disconnect();
  void disconnect(bool force);
  uint16_t subscribe(const char* topic, uint8_t qos);
  uint16_t unsubscribe(const char* topic);
  uint16_t publish(const char* topic, uint8_t qos, bool retain);
  uint16_t publish(const char* topic, uint8_t qos, bool retain, const char* payload);
  uint16_t publish(const char* topic, uint8_t qos, bool retain, const char* payload, size_t length);
  uint16_t publish(const char* topic, uint8_t qos, bool retain, const char* payload, size_t length, bool dup);
  uint16_t publish(const char* topic, uint8_t qos, bool retain, const char* payload, size_t length, bool dup, uint16_t id);
  const char* getClientId();
};
)h"},
};

}  // namespace

const std::vector<Book>& dataBooks() { return kBooks; }

}  // namespace ckt
