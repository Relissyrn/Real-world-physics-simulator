// =============================================================================
//  circuit/books_wifi_web.cpp  -  the web for Arduino sketches
// =============================================================================
//  Asking (HTTPClient.h) and answering (WebServer.h, ESPAsyncWebServer.h, and
//  esp_http_server.h, with which an ESP32-CAM shows its pictures), messages both ways
//  (WebSockets), and WiFiManager.h, whose page asks for the network's password. What they
//  say is real HTTP, so that any program at the other end understands it.
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int kHere = Book::Sketch;

const std::vector<Book> kBooks = {
    {"_http", kHere, R"py(
import _net, _thread, _wires, re, time
from binascii import a2b_base64, b2a_base64
from _wifi import Client, Server, IPAddress, WiFi, find, fill, text, ESP
from _sketch import Stream, Print
WAYS = {"DELETE": 0, "GET": 1, "HEAD": 2, "POST": 3, "PUT": 4, "OPTIONS": 6, "PATCH": 28}
WORDS = {100: "Continue", 101: "Switching Protocols", 200: "OK", 201: "Created", 202: "Accepted", 204: "No Content", 206: "Partial Content", 301: "Moved Permanently", 302: "Found", 303: "See Other",
         304: "Not Modified", 307: "Temporary Redirect", 308: "Permanent Redirect", 400: "Bad Request", 401: "Unauthorized", 403: "Forbidden", 404: "Not Found", 405: "Method Not Allowed", 406: "Not Acceptable",
         408: "Request Time-out", 409: "Conflict", 410: "Gone", 411: "Length Required", 413: "Request Entity Too Large", 415: "Unsupported Media Type", 418: "I'm a teapot", 429: "Too Many Requests",
         500: "Internal Server Error", 501: "Not Implemented", 502: "Bad Gateway", 503: "Service Unavailable", 504: "Gateway Time-out"}
KINDS = {"html": "text/html", "htm": "text/html", "css": "text/css", "txt": "text/plain", "js": "text/javascript", "json": "application/json", "png": "image/png", "gif": "image/gif", "jpg": "image/jpeg",
         "jpeg": "image/jpeg", "ico": "image/x-icon", "svg": "image/svg+xml", "ttf": "font/ttf", "woff": "font/woff", "woff2": "font/woff2", "xml": "text/xml", "pdf": "application/pdf", "zip": "application/zip",
         "gz": "application/x-gzip", "csv": "text/csv"}
def kind(path): return KINDS.get(path[path.rfind(".") + 1:].lower(), "application/octet-stream")
def raw(x, n=-1):  # what a sketch gives as bytes: a text, bytes, or an array of numbers
    if x is None: return b""
    if isinstance(x, str): b = x.encode()
    else:
        try: b = bytes(x)
        except ValueError: b = bytes([v & 255 for v in x])
    return b if n < 0 else b[:n]
def unquote(s, plus=True):
    if plus: s = s.replace("+", " ")
    if "%" not in s: return s
    p = s.encode().split(b"%")
    out = bytearray(p[0])
    for x in p[1:]:
        try: out.extend(bytes([int(x[:2].decode(), 16)]) + x[2:])
        except ValueError: out.extend(b"%" + x)
    return text(out)
def quote(s): return "".join([c if c.isalnum() and ord(c) < 128 or c in "-_.~" else "".join(["%%%02X" % b for b in c.encode()]) for c in s])
def fields(q):  # "a=1&b=2"
    all = [x.partition("=") for x in q.split("&") if x]
    return [(unquote(a), unquote(b)) for a, _, b in all]
def line(k, seconds):  # a line without its end; None: there is none
    b = _net.get(k, 8192, seconds, 2)
    return text(b).rstrip("\r\n") if type(b) is bytes and b else None
def heads(k, seconds):  # the lines until an empty one: [(name, what it says)]
    all = []
    while True:
        l = line(k, seconds)
        if not l: return all
        n, _, v = l.partition(":")
        all.append((n.strip(), v.strip()))
def head(all, name, otherwise=""):
    name = name.lower()
    for n, v in all:
        if n.lower() == name: return v
    return otherwise
def allowed(all, user, word):  # is it one who knows the password?
    h = head(all, "Authorization")
    try: return h[:6].lower() == "basic " and a2b_base64(h[6:]) == (user + ":" + word).encode()
    except ValueError: return False
def secret(user, word): return b2a_base64((user + ":" + word).encode()).decode().strip()
class Form:  # what a page sends with its files (multipart/form-data), piece by piece as it comes
    def __init__(self, k, n, how):
        self.k, self.left, self.got = k, n, b"\r\n"
        self.mark = b"\r\n--" + how[how.find("boundary=") + 9:].split(";")[0].strip().strip('"').encode()
    def more(self):
        b = _net.get(self.k, min(1436, self.left), 5, 0) if self.left > 0 else b""
        if type(b) is not bytes or not b: return False
        self.left -= len(b)
        self.got += b
        return True
    def until(self, what):
        while what not in self.got:
            if not self.more(): return None
        b, _, self.got = self.got.partition(what)
        return b
    def next(self):  # the name of the next part, that of its file (or None), and what it is; None: there is none left
        if self.until(self.mark) is None: return None
        rest = self.until(b"\r\n")
        top = self.until(b"\r\n\r\n") if rest == b"" else None  # ("--": that was the last one)
        if top is None: return None
        name, file, what = "", None, "text/plain"
        for l in text(top).split("\r\n"):
            a, _, b = l.partition(":")
            if a.lower() == "content-type": what = b.strip()
            elif a.lower() == "content-disposition":
                for x in b.split(";")[1:]:
                    n, _, v = x.strip().partition("=")
                    if n == "name": name = v.strip('"')
                    elif n == "filename": file = v.strip('"')
        return name, file, what
    def piece(self, most=1436):  # more of this part; b"": that was all
        m = len(self.mark)
        while self.mark not in self.got and len(self.got) < most + m:
            if not self.more(): break
        i = self.got.find(self.mark)
        n = min(most, i if i >= 0 else len(self.got) - m)
        if n <= 0: return b""
        b, self.got = self.got[:n], self.got[n:]
        return b
    def whole(self):
        all = bytearray()
        while True:
            b = self.piece()
            if not b: return bytes(all)
            all.extend(b)
def pour(f, k):  # a file into the network
    n, b = 0, bytearray(1436)
    while True:
        m = f.read(b, 1436)
        if m <= 0: return n
        w = _net.put(k, bytes(b[:m]), 10, True)
        if w is None or w < 0: return n
        n += w
def filled(s, fn):  # %NAME% becomes what fn has for it
    out, i = [], 0
    while True:
        j = s.find("%", i)
        e = s.find("%", j + 1) if j >= 0 else -1
        if e < 0: break
        out.append(s[i:j])
        out.append("%" if e == j + 1 else fn(s[j + 1:min(e, j + 33)]))
        i = e + 1
    out.append(s[i:])
    return "".join(out)
class Uri:
    def __init__(self, s): self.s = s
    def match(self, p): return [] if p == self.s else None
class UriBraces(Uri):  # "/users/{}"
    def match(self, p):
        want, all = self.s.split("{}"), []
        if not p.startswith(want[0]): return None
        p = p[len(want[0]):]
        for k in range(1, len(want)):
            w = want[k]
            i = p.find(w) if w else len(p)
            if i < 0: return None
            all.append(p[:i])
            p = p[i + len(w):]
        return all if p == "" and (not all or "/" not in all[-1]) else None
class UriRegex(Uri):
    def match(self, p):
        m = re.search(self.s, p)
        return [g or "" for g in m.groups()] if m else None
class UriGlob(Uri):
    def match(self, p): return [] if re.match(re.escape(self.s).replace("\\*", ".*").replace("\\?", ".") + "$", p) else None
# ---- WebSockets: messages both ways over a connection that began as a request
from _frames import key, frame, taken
def greeted(heads):  # the answer to one who wants to go on with a WebSocket
    return ("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n" % key(head(heads, "Sec-WebSocket-Key"))).encode()
)py", nullptr},
    {"_async", kHere, R"py(
import _net, _thread
from _http import *
def Lock(): return _thread.allocate_lock()
WS_CONNECT, WS_GONE, WS_PING, WS_PONG, WS_ERROR, WS_DATA = range(6)
class AsyncWebParameter:
    def __init__(self, name, v, posted=False, file=False, n=0): self._n, self._v, self._p, self._f, self._s = name, v, posted, file, n
    def name(self): return self._n
    def value(self): return self._v
    def size(self): return self._s if self._f else len(self._v)
    def isPost(self): return self._p
    def isFile(self): return self._f
class AsyncWebHeader:
    def __init__(self, n, v): self._n, self._v = n, v
    def name(self): return self._n
    def value(self): return self._v
    def toString(self): return self._n + ": " + self._v + "\r\n"
class DefaultHeaders:
    def __init__(self): self._all = []
    def addHeader(self, n, v): self._all.append((n, v))
    def Instance(self=None): return HEADERS
HEADERS = DefaultHeaders()
class AsyncWebServerResponse(Print):
    def __init__(self, code=200, what="", b=b"", n=None, fn=None, fill=None, file=None):
        self._code, self._what, self._b, self._n, self._fn, self._fill, self._file, self._more = code, what, bytearray(b), n, fn, fill, file, list(HEADERS._all)
    def setCode(self, k): self._code = k
    def setContentType(self, s): self._what = s
    def setContentLength(self, n): self._n = n
    def addHeader(self, n, v, again=True):
        self._more.append((n, str(v)))
        return True
    def send(self, b):  # (print() into it)
        self._b.extend(b)
        return len(b)
    def _put(self, q):
        k, b, f = q._k, self._b, self._file
        if f is not None and self._fn is not None:
            b = bytearray(f.size())
            f.read(b, len(b))
        if self._fn is not None: b = filled(text(b), self._fn).encode()
        chunks = self._fn is not None or self._fill is not None and self._n is None
        n = f.size() if f is not None else len(b) if self._n is None else self._n
        h = ["HTTP/1.1 %d %s" % (self._code, WORDS.get(self._code, ""))]
        if not chunks: h.append("Content-Length: %d" % n)
        if self._what: h.append("Content-Type: " + self._what)
        h.extend(["%s: %s" % x for x in self._more])
        h.append("Connection: close\r\nTransfer-Encoding: chunked" if chunks else "Connection: close")
        h = ("\r\n".join(h) + "\r\nAccept-Ranges: none\r\n\r\n").encode()
        if self._fill is None and (f is None or chunks):
            _net.put(k, h + (b"%x\r\n%s\r\n" % (len(b), b) if chunks and b else bytes(b)) + (b"0\r\n\r\n" if chunks else b""), 20, True)
            return
        _net.put(k, h, 20, True)
        if self._fill is None:
            pour(f, k)
            return f.close()
        at, to = 0, bytearray(1400)
        while chunks or at < n:  # what the sketch fills in, piece by piece
            with q._server._lock: m = self._fill(to, 1400 if chunks else min(1400, n - at), at)
            if m == 0xffffffff:  # (RESPONSE_TRY_AGAIN)
                time.sleep(0.01)
                if _net.over(k): return
                continue
            b = bytes(to[:m])
            w = _net.put(k, b"%x\r\n%s\r\n" % (m, b) if chunks else b, 20, True)
            if m == 0 or w is None or w < 0: return
            at += m
class AsyncClient:
    def __init__(self, k): self._k = k
    def remoteIP(self): return IPAddress(_net.far(self._k)[0])
    def remotePort(self): return _net.far(self._k)[1]
    def localIP(self): return IPAddress(_net.here(self._k)[0])
    def localPort(self): return _net.here(self._k)[1]
    def connected(self): return not _net.over(self._k)
    def close(self, now=False): _net.close(self._k)
    def setRxTimeout(self, s): pass
    def setNoDelay(self, on): pass
class AsyncWebServerRequest:
    def __init__(self, server, k, first, all):
        self._server, self._k, self._all, self._way, self._answer, self._gone = server, k, all, first[0], None, None
        path, _, q = first[1].partition("?")
        self._path, self._n, self._what, self._paths, self._old = unquote(path, False), int(head(all, "Content-Length", "0")), head(all, "Content-Type"), [], first[-1] == "HTTP/1.0"
        self._ps = [AsyncWebParameter(n, v) for n, v in fields(q)]
        self._tempObject = self._tempFile = None
    def _read(self, ups, body):  # what comes after the lines at the top
        n, k, what = self._n, self._k, self._what.lower()
        if n <= 0: return
        if what.startswith("multipart/"):
            form = Form(k, n, self._what)
            while True:
                p = form.next()
                if p is None: return
                if p[1] is None:
                    self._ps.append(AsyncWebParameter(p[0], text(form.whole()), True))
                    continue
                at, b = 0, form.piece()
                while True:
                    c = form.piece() if b else b""
                    if ups is not None:
                        with self._server._lock: ups(self, p[1], at, bytearray(b), len(b), not c)
                    at += len(b)
                    b = c
                    if not b: break
                self._ps.append(AsyncWebParameter(p[0], p[1], True, True, at))
        if what.startswith("application/x-www-form-urlencoded"):
            b = _net.get(k, n, 5, 1)
            if type(b) is bytes: self._ps.extend([AsyncWebParameter(a, v, True) for a, v in fields(text(b))])
            return
        at, all = 0, bytearray()
        while at < n:
            b = _net.get(k, min(1436, n - at), 5, 0)
            if type(b) is not bytes or not b: return
            if body is not None:
                with self._server._lock: body(self, bytearray(b), len(b), at, n)
            elif n < 4096: all.extend(b)
            at += len(b)
        if all: self._ps.append(AsyncWebParameter("body", text(all), True))
    def client(self): return AsyncClient(self._k)
    def version(self): return 0 if self._old else 1
    def method(self): return BITS.get(self._way, 1)
    def methodToString(self): return self._way
    def url(self): return self._path
    def host(self): return head(self._all, "Host")
    def contentType(self): return self._what
    def contentLength(self): return self._n
    def multipart(self): return self._what.lower().startswith("multipart/")
    def isHTTP(self): return True
    # ---- Its parameters and headers
    def params(self): return len(self._ps)
    def _find(self, n, posted=False, file=False): return ([p for p in self._ps if p._n == n and p._p == posted and p._f == file] or [None])[0]
    def hasParam(self, n, posted=False, file=False): return self._find(n, posted, file) is not None
    def getParam(self, n, posted=False, file=False): return (self._ps[n] if n < len(self._ps) else None) if isinstance(n, int) else self._find(n, posted, file)
    def args(self): return len(self._ps)
    def hasArg(self, n): return any([p._n == n for p in self._ps])
    def arg(self, n): return (self._ps[n]._v if n < len(self._ps) else "") if isinstance(n, int) else ([p._v for p in self._ps if p._n == n] or [""])[0]
    def argName(self, i): return self._ps[i]._n if i < len(self._ps) else ""
    def pathArg(self, i): return self._paths[i] if i < len(self._paths) else ""
    def headers(self): return len(self._all)
    def hasHeader(self, n): return head(self._all, n, None) is not None
    def header(self, n): return (self._all[n][1] if n < len(self._all) else "") if isinstance(n, int) else head(self._all, n)
    def headerName(self, i): return self._all[i][0] if i < len(self._all) else ""
    def getHeader(self, n):
        if isinstance(n, int): return AsyncWebHeader(self._all[n][0], self._all[n][1]) if n < len(self._all) else None
        v = head(self._all, n, None)
        return None if v is None else AsyncWebHeader(n, v)
    def authenticate(self, user, word, realm="", hash=False): return allowed(self._all, user, word)
    def requestAuthentication(self, realm="", digest=False):
        r = AsyncWebServerResponse(401)
        r.addHeader("WWW-Authenticate", 'Basic realm="' + (realm or "Login Required") + '"')
        self._answer = r
    def onDisconnect(self, fn): self._gone = fn
    # ---- The answer
    def beginResponse(self, a, b="", c=None, d=None, e=None):
        if isinstance(a, int):  # code, kind, contents [, how many], a function for %NAMES%
            n = d if isinstance(d, int) else -1
            return AsyncWebServerResponse(a, b, raw(c, n), None, e if isinstance(d, int) else d)
        if isinstance(a, str): return AsyncWebServerResponse(200, a, b"", b, None, c)  # kind, how many, a function that fills them in
        f = a.open(b)  # files, path, kind, as a download?, a function for %NAMES%
        if not f or f.isDirectory(): return AsyncWebServerResponse(404)
        r = AsyncWebServerResponse(200, c or kind(b), b"", None, e, None, f)
        if d: r.addHeader("Content-Disposition", 'attachment; filename="' + f.name() + '"')
        return r
    beginResponse_P = beginResponse
    def beginChunkedResponse(self, what, fill, fn=None): return AsyncWebServerResponse(200, what, b"", None, None, fill)
    def beginResponseStream(self, what, room=1460): return AsyncWebServerResponse(200, what)
    def send(self, a=200, *more): self._answer = a if isinstance(a, AsyncWebServerResponse) else self.beginResponse(a, *more)
    send_P = send
    def sendChunked(self, what, fill, fn=None): self._answer = self.beginChunkedResponse(what, fill)
    def redirect(self, to, code=302):
        self._answer = AsyncWebServerResponse(code)
        self._answer.addHeader("Location", to)
BITS = {"GET": 1, "POST": 2, "DELETE": 4, "PUT": 8, "PATCH": 16, "HEAD": 32, "OPTIONS": 64}
class AsyncWebHandler:
    _when = None
    def setFilter(self, fn):
        self._when = fn
        return self
    def setAuthentication(self, user, word):
        self._user = user, word
        return self
    _user = None
    def _mine(self, q): return self._fits(q) and (self._when is None or self._when(q))
class AsyncCallbackWebHandler(AsyncWebHandler):
    def __init__(self, uri="", way=127, fn=None, ups=None, body=None): self._uri, self._ways, self._fn, self._ups, self._body = uri, way, fn, ups, body
    def _fits(self, q):
        u, p = self._uri, q._path
        if not q.method() & self._ways: return False
        if u[:2] == "/*": return p.endswith(u[2:])
        if u[-1:] == "*": return p.startswith(u[:-1])
        return u == "" or p == u or p.startswith(u + "/")
class AsyncStaticWebHandler(AsyncWebHandler):
    def __init__(self, uri, fs, path, cache): self._uri, self._fs, self._path, self._cache, self._first, self._fn = uri.rstrip("/"), fs, path.rstrip("/"), cache, "index.htm", None
    def setDefaultFile(self, n):
        self._first = n
        return self
    def setCacheControl(self, s):
        self._cache = s
        return self
    def setTemplateProcessor(self, fn):
        self._fn = fn
        return self
    def setLastModified(self, *all): return self
    def _fits(self, q):
        p = q._path
        if q._way != "GET" or not (p == self._uri or p.startswith(self._uri + "/")): return False
        p = self._path + p[len(self._uri):]
        q._file = p + self._first if p.endswith("/") else p
        return self._fs.exists(q._file) and not self._fs.open(q._file).isDirectory()
    def _serve(self, q):
        q._answer = q.beginResponse(self._fs, q._file, "", False, self._fn)
        if self._cache: q._answer.addHeader("Cache-Control", self._cache)
class AsyncWebServer:  # each connection has a thread of its own here, but the sketch's functions are called one after the other, as by the real one
    def __init__(self, port): self._port, self._all, self._last, self._s, self._lock = port, [], AsyncCallbackWebHandler(), None, Lock()
    def begin(self):
        if self._s is None:
            self._s = Server(self._port, 16)
            self._s.begin()
            _thread.start_new_thread(self._work, (self._s,))
    def end(self):
        if self._s is not None: self._s.stop()
        self._s = None
    def reset(self): self._all, self._last = [], AsyncCallbackWebHandler()
    def _work(self, s):
        while self._s is s:
            k = _net.accept(s._k, 1)
            if k is not None: _thread.start_new_thread(self._talk, (k,))
    def on(self, uri, a, b=None, ups=None, body=None):
        h = AsyncCallbackWebHandler(uri, 127, a) if b is None and not isinstance(a, int) else AsyncCallbackWebHandler(uri, a, b, ups, body)
        self._all.append(h)
        return h
    def onNotFound(self, fn): self._last._fn = fn
    def onFileUpload(self, fn): self._last._ups = fn
    def onRequestBody(self, fn): self._last._body = fn
    def serveStatic(self, uri, fs, path, cache=""):
        h = AsyncStaticWebHandler(uri, fs, path, cache)
        self._all.append(h)
        return h
    def addHandler(self, h):
        self._all.append(h)
        return h
    def removeHandler(self, h):
        self._all = [x for x in self._all if x is not h]
        return True
    def _talk(self, k):
        first = (line(k, 5) or "").split(" ")
        if len(first) > 1:
            q = AsyncWebServerRequest(self, k, first, heads(k, 5))
            with self._lock: h = ([x for x in self._all if x._mine(q)] or [self._last])[0]
            if h._user is not None and not q.authenticate(h._user[0], h._user[1]): q.requestAuthentication()
            elif hasattr(h, "_live"):
                h._live(q)
                return _net.close(k)
            elif isinstance(h, AsyncCallbackWebHandler):
                q._read(h._ups, h._body)
                q._paths = [q._path[len(h._uri):].strip("/")] if h._uri and q._path != h._uri else []
                if h._fn is not None:
                    with self._lock: h._fn(q)
                elif h is self._last: q._answer = AsyncWebServerResponse(404)
            else:
                with self._lock: h._serve(q)
            for i in range(10000):  # (it may answer later, out of loop())
                if q._answer is not None or _net.over(k): break
                time.sleep(0.002)
            if q._answer is not None: q._answer._put(q)
            if q._gone is not None:
                with self._lock: q._gone()
        _net.close(k)
class AwsFrameInfo:
    def __init__(self, kind, n, i, of, last, num): self.message_opcode, self.opcode, self.num, self.final, self.masked, self.len, self.index, self.mask = kind, of, num, last, 1, n, i, bytearray(4)
class AsyncWebSocketClient:
    def __init__(self, ws, k, id): self._ws, self._k, self._id, self._on = ws, k, id, True
    def id(self): return self._id
    def status(self): return 1 if self._on else 0
    def server(self): return self._ws
    def client(self): return AsyncClient(self._k)
    def remoteIP(self): return IPAddress(_net.far(self._k)[0])
    def remotePort(self): return _net.far(self._k)[1]
    def canSend(self): return self._on and _net.room(self._k) > 0
    def queueIsFull(self): return not self.canSend()
)py" R"py(    def queueLen(self): return 0
    def _say(self, kind, b):
        if not self._on: return False
        w = _net.put(self._k, frame(kind, b), 5, True)
        return w is not None and w > 0
    def text(self, b, n=-1): return self._say(1, raw(b, n))
    def binary(self, b, n=-1): return self._say(2, raw(b, n))
    def printf(self, s): return len(s) if self._say(1, s.encode()) else 0
    def ping(self, b=None, n=0): return self._say(9, raw(b, n))
    def keepAlivePeriod(self, s=0): return 0
    def close(self, code=1000, why=""):
        if self._on: self._say(8, bytes([code >> 8, code & 255]) + why.encode())
        self._on = False
class AsyncWebSocket(AsyncWebHandler):
    def __init__(self, url, fn=None): self._url, self._fn, self._all, self._ids, self._open = url, fn, [], 0, True
    def _fits(self, q): return self._open and q._path == self._url and q._way == "GET"
    def onEvent(self, fn): self._fn = fn
    def handleHandshake(self, fn): self._shake = fn
    _shake = None
    def _tell(self, q, c, what, arg, b):
        if self._fn is not None:
            with q._server._lock: self._fn(self, c, what, arg, bytearray(b + b"\0") if b else None, len(b))
    def _live(self, q):
        k = q._k
        if not q.header("Sec-WebSocket-Key") or self._shake is not None and not self._shake(q): return _net.put(k, b"HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\nConnection: close\r\n\r\n", 5, True)
        _net.put(k, greeted(q._all), 5, True)
        self._ids += 1
        c, num, of = AsyncWebSocketClient(self, k, self._ids), 0, 1
        self._all.append(c)
        self._tell(q, c, WS_CONNECT, q, b"")
        while True:
            f = taken(k, None)
            if not f: break
            last, kind, b = f
            if kind == 8:
                if c._on: c._say(8, b[:2])
                break
            if kind == 9:
                c._say(10, b)
                self._tell(q, c, WS_PING, None, b)
            elif kind == 10: self._tell(q, c, WS_PONG, None, b)
            else:
                if kind: num, of = 0, kind
                for i in range(0, max(1, len(b)), 1428):  # (a long one comes in pieces)
                    self._tell(q, c, WS_DATA, AwsFrameInfo(of, len(b), i, kind, last, num), b[i:i + 1428])
                num += 1
        c._on = False
        self._all = [x for x in self._all if x is not c]
        self._tell(q, c, WS_GONE, None, b"")
    def url(self): return self._url
    def enable(self, on): self._open = on
    def enabled(self): return self._open
    def count(self): return len([c for c in self._all if c._on])
    def client(self, id): return ([c for c in self._all if c._id == id and c._on] or [None])[0]
    def hasClient(self, id): return self.client(id) is not None
    def cleanupClients(self, most=8):
        time.sleep(0.0001)
        if self.count() > most: self._all[0].close()
    def closeAll(self, code=1000, why=""):
        for c in list(self._all): c.close(code, why)
    def close(self, id, code=1000, why=""):
        c = self.client(id)
        if c is not None: c.close(code, why)
    def availableForWriteAll(self): return all([c.canSend() for c in self._all])
    def availableForWrite(self, id): return self.hasClient(id)
    def _say(self, kind, b):
        for c in list(self._all): c._say(kind, b)
        return 1 if self._all else 0
    def textAll(self, b, n=-1): return self._say(1, raw(b, n))
    def binaryAll(self, b, n=-1): return self._say(2, raw(b, n))
    def pingAll(self, b=None, n=0): return self._say(9, raw(b, n))
    def printfAll(self, s): return self._say(1, s.encode())
    def text(self, id, b, n=-1): return self.hasClient(id) and self.client(id).text(b, n)
    def binary(self, id, b, n=-1): return self.hasClient(id) and self.client(id).binary(b, n)
    def printf(self, id, s): return self.client(id).printf(s) if self.hasClient(id) else 0
class AsyncEventSourceClient:
    def __init__(self, k, last): self._k, self._last = k, last
    def client(self): return AsyncClient(self._k)
    def connected(self): return not _net.over(self._k)
    def lastId(self): return self._last
    def close(self): _net.shut(self._k)
    def packetsWaiting(self): return 0
    def send(self, s, what="", id=0, again=0):
        h = ("retry: %d\r\n" % again if again else "") + ("id: %d\r\n" % id if id else "") + ("event: " + what + "\r\n" if what else "")
        w = _net.put(self._k, (h + "".join(["data: " + l + "\r\n" for l in s.replace("\r\n", "\n").split("\n")]) + "\r\n").encode(), 5, True)
        return w is not None and w > 0
class AsyncEventSource(AsyncWebHandler):
    def __init__(self, url): self._url, self._fn, self._bye, self._all = url, None, None, []
    def _fits(self, q): return q._path == self._url and q._way == "GET"
    def onConnect(self, fn): self._fn = fn
    def onDisconnect(self, fn): self._bye = fn
    def url(self): return self._url
    def _live(self, q):
        _net.put(q._k, b"HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nCache-Control: no-cache\r\nConnection: keep-alive\r\nAccept-Ranges: none\r\n\r\n", 5, True)
        c = AsyncEventSourceClient(q._k, int("0" + head(q._all, "Last-Event-ID")))
        self._all.append(c)
        if self._fn is not None:
            with q._server._lock: self._fn(c)
        while _net.get(q._k, 1000, None, 0): pass
        self._all = [x for x in self._all if x is not c]
        if self._bye is not None:
            with q._server._lock: self._bye(c)
    def count(self): return len(self._all)
    def avgPacketsWaiting(self): return 0
    def close(self):
        for c in list(self._all): c.close()
    def send(self, s, what="", id=0, again=0):
        for c in list(self._all): c.send(s, what, id, again)
        return 1 if self._all else 0
AsyncResponseStream = AsyncWebServerResponse
def ON_STA_FILTER(q): return _net.here(q._k)[0] == _net.about()[0]
def ON_AP_FILTER(q): return _net.here(q._k)[0] == _net.about(True)[0]
)py", nullptr},
    {"_sockets", kHere, R"py(
import _net, _thread
from _http import *
ERROR, GONE, HERE, TEXT, BIN, PART_TEXT, PART_BIN, PART, PART_END, PING, PONG = range(11)
KINDS_ = {1: TEXT, 2: BIN, 9: PING, 10: PONG}
class _Ends:
    def _in(self, k, tell):  # what has come; False: it is over
        while True:
            f = taken(k, 0)
            if f is None: return True
            if f is False: return False
            last, kind, b = f
            if kind == 8:
                _net.put(k, frame(8, b[:2], self._masks), 1, True)
                return False
            if kind == 9: _net.put(k, frame(10, b, self._masks), 1, True)
            w = PART_END if kind == 0 and last else PART if kind == 0 else (PART_TEXT if kind == 1 else PART_BIN) if not last else KINDS_.get(kind, BIN)
            tell(w, b)
class WebSocketsServer(_Ends):
    _masks = False
    def __init__(self, port, origin="", protocol="arduino"): self._s, self._fn, self._all, self._user = Server(port, 5), None, [None] * 5, None
    def begin(self): self._s.begin()
    def close(self):
        self.disconnect()
        self._s.stop()
    def onEvent(self, fn): self._fn = fn
    def setAuthorization(self, user, word): self._user = user, word
    def enableHeartbeat(self, a, b, c): pass
    def disableHeartbeat(self): pass
    def _tell(self, i, what, b):
        if self._fn is not None: self._fn(i, what, bytearray(b + b"\0") if b or what in (TEXT, BIN) else None, len(b))
    def _drop(self, i):
        k, self._all[i] = self._all[i], None
        _net.close(k)
        self._tell(i, GONE, b"")
    def loop(self):
        if not self._s: return
        live = [i for i in range(5) if self._all[i] is not None]
        ready = _net.wait([(self._s._k, 1)] + [(self._all[i], 1) for i in live], 0.0005)
        if ready and ready[0]: self._new(_net.accept(self._s._k, 0))
        for i, r in zip(live, ready[1:] if ready else []):
            if r and self._all[i] is not None and not self._in(self._all[i], lambda what, b, i=i: self._tell(i, what, b)): self._drop(i)
    def _new(self, k):
        if k is None: return
        free = [i for i in range(5) if self._all[i] is None]
        first = (line(k, 2) or "").split(" ")
        h = heads(k, 2)
        good = free and len(first) > 1 and head(h, "Sec-WebSocket-Key")
        if not good or self._user and not allowed(h, self._user[0], self._user[1]):
            _net.put(k, b"HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Basic realm=\"WebSocket Server\"\r\n\r\n" if good else b"HTTP/1.1 400 Bad Request\r\nConnection: close\r\nContent-Length: 0\r\n\r\n", 2, True)
            return _net.close(k)
        _net.put(k, greeted(h), 2, True)
        self._all[free[0]] = k
        self._tell(free[0], HERE, first[1].encode())
    def _say(self, i, kind, b):
        if not 0 <= i < 5 or self._all[i] is None: return False
        w = _net.put(self._all[i], frame(kind, b), 5, True)
        return w is not None and w > 0
    def _every(self, kind, b): return all([self._say(i, kind, b) for i in range(5) if self._all[i] is not None])
    def sendTXT(self, i, b, n=0, top=False): return self._say(i, 1, raw(b, n or -1))
    def broadcastTXT(self, b, n=0, top=False): return self._every(1, raw(b, n or -1))
    def sendBIN(self, i, b, n, top=False): return self._say(i, 2, raw(b, n))
    def broadcastBIN(self, b, n, top=False): return self._every(2, raw(b, n))
    def sendPing(self, i, b=None, n=0): return self._say(i, 9, raw(b, n))
    def broadcastPing(self, b=None, n=0): return self._every(9, raw(b, n))
    def disconnect(self, i=None):
        for x in range(5) if i is None else [i]:
            if self._all[x] is not None:
                self._say(x, 8, b"\x03\xe8")
                self._drop(x)
    def connectedClients(self, ping=False): return len([k for k in self._all if k is not None])
    def clientIsConnected(self, i): return self._all[i] is not None
    def remoteIP(self, i): return IPAddress(_net.far(self._all[i])[0]) if self._all[i] is not None else IPAddress()
class WebSocketsClient(_Ends):
    _masks = True
    def __init__(self): self._fn, self._k, self._to, self._again, self._last, self._user, self._more = None, None, None, 500, -100000, "", ""
    def begin(self, host, port, url="/", protocol="arduino"): self._to, self._url, self._protocol = (host.toString() if isinstance(host, IPAddress) else host, port), url, protocol
    beginSSL = beginSslWithCA = begin
    def onEvent(self, fn): self._fn = fn
    def setReconnectInterval(self, ms): self._again = ms
    def setAuthorization(self, user, word=None): self._user = user if word is None else secret(user, word)
    def setExtraHeaders(self, s=""): self._more = s or ""
    def enableHeartbeat(self, a, b, c): pass
    def disableHeartbeat(self): pass
    def isConnected(self): return self._k is not None
    def _tell(self, what, b):
        if self._fn is not None: self._fn(what, bytearray(b + b"\0") if b or what in (TEXT, BIN) else None, len(b))
    def disconnect(self):
        if self._k is None: return
        _net.put(self._k, frame(8, b"\x03\xe8", True), 1, True)
        self._drop()
    def _drop(self):
        k, self._k = self._k, None
        _net.close(k)
        self._tell(GONE, b"")
    def loop(self):
        if self._to is None: return
        if self._k is not None:
            _net.wait([(self._k, 1)], 0.0005)
            if not self._in(self._k, self._tell): self._drop()
        elif time.ticks_ms() - self._last >= self._again:
            if not self._open(): self._tell(GONE, b"")
            self._last = time.ticks_ms()
    def _open(self):
        c = Client()
        if not c.connect(self._to[0], self._to[1], 5000): return False
        k, own = c._k, b2a_base64(bytes([time.ticks_us() >> s & 255 for s in range(16)])).decode().strip()
        h = "GET %s HTTP/1.1\r\nHost: %s:%d\r\nConnection: Upgrade\r\nUpgrade: websocket\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: %s\r\n" % (self._url, self._to[0], self._to[1], own)
        if self._protocol: h += "Sec-WebSocket-Protocol: " + self._protocol + "\r\n"
        if self._user: h += "Authorization: Basic " + self._user + "\r\n"
        c.send((h + "User-Agent: arduino-WebSocket-Client\r\n" + (self._more + "\r\n" if self._more else "") + "\r\n").encode())
        first = (line(k, 5) or "").split(" ")
        if head(heads(k, 5), "Sec-WebSocket-Accept") != key(own) or first[1:2] != ["101"]: return False
        self._k, self._keep = k, c
        self._tell(HERE, self._url.encode())
        return True
    def _say(self, kind, b):
        if self._k is None: return False
        w = _net.put(self._k, frame(kind, b, True), 5, True)
        return w is not None and w > 0
    def sendTXT(self, b, n=0, top=False): return self._say(1, raw(b, n or -1))
    def sendBIN(self, b, n, top=False): return self._say(2, raw(b, n))
    def sendPing(self, b=None, n=0): return self._say(9, raw(b, n))
)py", nullptr},
    {"HTTP_Method.h", kHere, "pass\n", R"h(
#ifdef ASYNC_HTTP_METHODS
#error ESPAsyncWebServer.h has an HTTP_GET of its own: include the other one (WebServer.h, WiFiManager.h or esp_http_server.h) before it
#endif
enum http_method { HTTP_DELETE, HTTP_GET, HTTP_HEAD, HTTP_POST, HTTP_PUT, HTTP_CONNECT, HTTP_OPTIONS, HTTP_TRACE, HTTP_PATCH = 28 };
typedef http_method HTTPMethod;
#define HTTP_ANY 255
)h"},
    {"Uri.h", kHere, "from _http import Uri\n", "\nclass Uri {\npublic:\n  Uri(const char* uri);\n};\n"},
    {"uri/UriBraces.h", kHere, "from _http import UriBraces\n", R"h(
#include <Uri.h>
class UriBraces : public Uri { public: UriBraces(const char* uri); };
)h"},
    {"uri/UriRegex.h", kHere, "from _http import UriRegex\n", R"h(
#include <Uri.h>
class UriRegex : public Uri { public: UriRegex(const char* uri); };
)h"},
    {"uri/UriGlob.h", kHere, "from _http import UriGlob\n", R"h(
#include <Uri.h>
class UriGlob : public Uri { public: UriGlob(const char* uri); };
)h"},
    {"WebServer.h", kHere, R"py(
import _net, _thread
from _http import *
UNKNOWN, NOT_SET = 0xffffffff, 0xfffffffe
class Folder(Uri):  # files that are handed out as they are
    def __init__(self, s, fs, path, cache):
        self.s, self.fs, self.path, self.cache = s, fs, path, cache
        f = fs.open(path)
        self.one = bool(f) and not f.isDirectory()
        f.close()
    def match(self, p): return ([] if p == self.s else None) if self.one else [] if p.startswith(self.s) else None
    def file(self, p):
        if self.one: return self.fs.open(self.path)
        return self.fs.open(self.path + (p + "index.htm" if p.endswith("/") else p)[len(self.s):]) or self.fs.open(self.path + (p + "index.html" if p.endswith("/") else p)[len(self.s):])
class HTTPUpload:
    def __init__(self): self.status, self.filename, self.name, self.type, self.totalSize, self.currentSize, self.buf = 0, "", "", "", 0, 0, bytearray(1436)
class WebServer:
    def __init__(self, a=80, port=None):
        self._s, self._c, self._since, self._ways, self._none, self._ups = Server(a if port is None else port), None, 0, [], None, None
        self._cors, self._idle, self._wants, self._all, self._args, self._paths, self._path, self._way = False, True, [], [], [], [], "", 1
        self._more, self._long, self._chunks, self._up, self._n = [], None, False, HTTPUpload(), 0
    def begin(self, port=0): self._s.begin(port)
    def stop(self): self._s.stop()
    close = stop
    def on(self, uri, a, b=None, c=None):
        way, fn, ups = (255, a, None) if b is None else (a, b, c)
        self._ways.append((Uri(uri) if isinstance(uri, str) else uri, way, fn, ups))
    def onNotFound(self, fn): self._none = fn
    def onFileUpload(self, fn): self._ups = fn
    def serveStatic(self, uri, fs, path, cache=""): self._ways.append((Folder(uri, fs, path, cache), 1, None, None))
    def handleClient(self):
        if self._c is None:
            if not self._s.hasClient():
                if self._idle: time.sleep(0.001)
                return
            self._c, self._since = self._s.accept(), time.ticks_ms()
        c = self._c
        if _net.waits(c._k):
            self._serve(c._k)
            self._c = None  # (it hangs up, unless the sketch keeps the client)
        elif _net.over(c._k) or time.ticks_ms() - self._since > 5000: self._c = None
        else: time.sleep(0.0002)
    def _serve(self, k):
        first = (line(k, 5) or "").split(" ")
        if len(first) < 2: return
        path, _, q = first[1].partition("?")
        self._path, self._way, self._all, self._args = unquote(path, False), WAYS.get(first[0], 1), heads(k, 5), fields(q)
        self._more, self._long, self._chunks, self._paths, self._old = [], None, False, [], first[-1] == "HTTP/1.0"
        n = self._n = int(head(self._all, "Content-Length", "0"))
        to = None
        for w in self._ways:
            if w[1] in (255, self._way):
                p = w[0].match(self._path)
                if p is not None:
                    to, self._paths = w, p
                    break
        if n > 0:
            what = head(self._all, "Content-Type")
            if what.lower().startswith("multipart/"): self._form(Form(k, n, what), to[3] if to and to[3] else self._ups)
            else:
                b = _net.get(k, n, 5, 1)
                if type(b) is not bytes: return
                if what.lower().startswith("application/x-www-form-urlencoded"): self._args.extend(fields(text(b)))
                else: self._args.append(("plain", text(b)))
        if to is None:
            if self._none is None: self.send(404, "text/html", "Not found: " + self._path)
            else: self._none()
        elif to[2] is not None: to[2]()
        else:
            f = to[0].file(self._path)
            if f and not f.isDirectory():
                if to[0].cache: self.sendHeader("Cache-Control", to[0].cache)
                self.streamFile(f, kind(f.path()))
                f.close()
            elif self._none is None: self.send(404, "text/html", "Not found: " + self._path)
            else: self._none()
        if self._chunks: self.sendContent("")
    def _form(self, form, fn):
        u = self._up
        while True:
            p = form.next()
            if p is None: return
            if p[1] is None:
                self._args.append((p[0], text(form.whole())))
                continue
            self._args.append((p[0], p[1]))
            u.status, u.name, u.filename, u.type, u.totalSize, u.currentSize = 0, p[0], p[1], p[2], 0, 0
            if fn is not None: fn()
            while True:
                b = form.piece()
                if not b: break
                fill(u.buf, b)
                u.status, u.currentSize = 1, len(b)
                if fn is not None: fn()
                u.totalSize += len(b)
            u.status = 2
            if fn is not None: fn()
    def upload(self): return self._up
    # ---- What was asked
    def uri(self): return self._path
    def method(self): return self._way
    def client(self): return self._c or Client()
    def args(self): return len(self._args)
    def arg(self, w):
        if isinstance(w, int): return self._args[w][1] if 0 <= w < len(self._args) else ""
        return ([v for n, v in self._args if n == w] or [""])[0]
    def argName(self, i): return self._args[i][0] if 0 <= i < len(self._args) else ""
    def hasArg(self, w): return any([n == w for n, v in self._args])
    def pathArg(self, i): return self._paths[i] if i < len(self._paths) else ""
    def collectHeaders(self, names, n): self._wants = list(names)[:n]
    def _known(self): return ["Authorization", "If-None-Match"] + self._wants  # (it forgets the others)
    def headers(self): return len(self._known())
    def header(self, w):
        if isinstance(w, int): w = self.headerName(w)
        return head(self._all, w) if w.lower() in [n.lower() for n in self._known()] else ""
    def headerName(self, i): return (self._known() + [""])[min(i, self.headers())]
    def hasHeader(self, w): return self.header(w) != ""
    def hostHeader(self): return head(self._all, "Host")
    def clientContentLength(self): return self._n
    def authenticate(self, user, word): return allowed(self._all, user, word)
    def requestAuthentication(self, how=0, realm="", fail=""):
        self.sendHeader("WWW-Authenticate", 'Basic realm="' + (realm or "Login Required") + '"')
        self.send(401, "text/html", fail)
    # ---- The answer
    def enableCORS(self, on=True): self._cors = on
    enableCrossOrigin = enableCORS
    def enableDelay(self, on): self._idle = on
    def enableETag(self, on): pass
    def setContentLength(self, n): self._long = None if n == NOT_SET else n
    def sendHeader(self, name, v, first=False): self._more.insert(0, name + ": " + v) if first else self._more.append(name + ": " + v)
    def _out(self, b):
        if self._c is not None: self._c.send(b)
    def send(self, code, what="", b="", n=-1):
        b = raw(b, n)
        h = ["HTTP/1.1 %d %s" % (code, WORDS.get(code, "")), "Content-Type: " + (what or "text/html")] + self._more
        if self._long != UNKNOWN: h.append("Content-Length: %d" % (len(b) if self._long is None else self._long))
        elif not self._old:
            self._chunks = True
            h.extend(["Accept-Ranges: none", "Transfer-Encoding: chunked"])
        if self._cors: h.extend(["Access-Control-Allow-Origin: *", "Access-Control-Allow-Methods: *", "Access-Control-Allow-Headers: *"])
        self._more = []
        self._out(("\r\n".join(h) + "\r\nConnection: close\r\n\r\n").encode() + (b"%x\r\n%s\r\n" % (len(b), b) if self._chunks and b else b))
    send_P = send
    def sendContent(self, b, n=-1):
        b = raw(b, n)
        self._out(b"%x\r\n%s\r\n" % (len(b), b) if self._chunks else b)
        if not b: self._chunks = False
    sendContent_P = sendContent
    def streamFile(self, f, what, code=200):
        self._long = f.size()
        if f.name().endswith(".gz") and what not in ("application/x-gzip", "application/octet-stream"): self.sendHeader("Content-Encoding", "gzip")
        self.send(code, what, "")
        return pour(f, self._c._k) if self._c is not None and self._c._k is not None else 0
    def urlDecode(self, s): return unquote(s)
    def urlEncode(self, s): return quote(s)
)py", R"h(
#include <WiFi.h>
#include <FS.h>
#include <HTTP_Method.h>
#include <Uri.h>
enum HTTPUploadStatus { UPLOAD_FILE_START, UPLOAD_FILE_WRITE, UPLOAD_FILE_END, UPLOAD_FILE_ABORTED };
enum HTTPAuthMethod { BASIC_AUTH, DIGEST_AUTH, OTHER_AUTH };
#define HTTP_UPLOAD_BUFLEN 1436
#define CONTENT_LENGTH_UNKNOWN ((size_t) -1)
#define CONTENT_LENGTH_NOT_SET ((size_t) -2)
struct HTTPUpload { HTTPUploadStatus status; String filename; String name; String type; size_t totalSize; size_t currentSize; uint8_t buf[HTTP_UPLOAD_BUFLEN]; };
class WebServer {
public:
  typedef std::function<void()> THandlerFunction;
  WebServer(int port = 80);
  WebServer(IPAddress address, int port);
  void begin(uint16_t port = 0);
  void handleClient();
  void close();
  void stop();
  void on(const char* uri, std::function<void()> fn);
  void on(const char* uri, int method, std::function<void()> fn);
  void on(const char* uri, int method, std::function<void()> fn, std::function<void()> upload);
  void on(const Uri& uri, std::function<void()> fn);
  void on(const Uri& uri, int method, std::function<void()> fn);
  void on(const Uri& uri, int method, std::function<void()> fn, std::function<void()> upload);
  void onNotFound(std::function<void()> fn);
  void onFileUpload(std::function<void()> fn);
  void serveStatic(const char* uri, fs::FS& fs, const char* path, const char* cache = "");
  bool authenticate(const char* user, const char* password);
  void requestAuthentication(int method = BASIC_AUTH, const char* realm = "", const char* fail = "");
  String uri();
  HTTPMethod method();
  WiFiClient client();
  HTTPUpload& upload();
  String pathArg(unsigned int i);
  String arg(const char* name);
  String arg(int i);
  String argName(int i);
  int args();
  bool hasArg(const char* name);
  void collectHeaders(const char* names[], size_t n);
  String header(const char* name);
  String header(int i);
  String headerName(int i);
  int headers();
  bool hasHeader(const char* name);
  int clientContentLength();
  String hostHeader();
  void send(int code, const char* type = "", const char* content = "");
  void send(int code, const char* type, const char* content, size_t n);
  void send(int code, const char* type, const uint8_t* content, size_t n);
  void send_P(int code, const char* type, const char* content);
  void send_P(int code, const char* type, const char* content, size_t n);
  void send_P(int code, const char* type, const uint8_t* content, size_t n);
  void setContentLength(size_t n);
  void sendHeader(const char* name, const char* value, bool first = false);
  void sendContent(const char* content);
  void sendContent(const char* content, size_t n);
  void sendContent(const uint8_t* content, size_t n);
  void sendContent_P(const char* content);
  void sendContent_P(const char* content, size_t n);
  void enableDelay(bool on);
  void enableCORS(bool on = true);
  void enableCrossOrigin(bool on = true);
  void enableETag(bool on);
  size_t streamFile(File& file, const char* type, int code = 200);
  String urlDecode(const char* text);
  String urlEncode(const char* text);
};
)h"},
    {"HTTPClient.h", kHere, R"py(
import _net, _thread
from _http import *
ERRORS = {-1: "connection refused", -2: "send header failed", -3: "send payload failed", -4: "not connected", -5: "connection lost", -6: "no stream", -7: "no HTTP server", -8: "too less ram", -9: "Transfer-Encoding not supported",
          -10: "Stream write error", -11: "read Timeout"}
class HTTPClient:
    def __init__(self):
        self._c, self._host, self._port, self._uri, self._to, self._user, self._agent = None, "", 80, "/", None, "", "ESP32HTTPClient" if ESP else "Pico-HTTPClient"
        self._more, self._wants, self._all, self._reuse, self._call, self._wait, self._follow, self._most, self._ten = [], [], [], True, 5000, 5000, 0, 10, False
        self._long, self._code, self._left, self._place = -1, 0, None, ""
    def begin(self, a, b=None, c=None, d="/", e=False):
        if isinstance(a, Client): self._c, a, b, c = a, b, c, d
        elif self._c is None: self._c = Client()
        self._more, self._user, self._code, self._long, self._left = [], "", 0, -1, None
        if isinstance(b, int):
            self._host, self._port, self._uri = a.toString() if isinstance(a, IPAddress) else a, b, c or "/"
            return True
        return self.setURL(a)
    def setURL(self, url):
        if url[:1] == "/":
            self._uri = url
            return True
        way, _, rest = url.partition("://")
        if way not in ("http", "https") or not rest: return False
        host, slash, uri = rest.partition("/")
        user, _, host = host.rpartition("@")
        if user: self._user = "Basic " + b2a_base64(user.encode()).decode().strip()
        host, _, port = host.partition(":")
        if (host, port) != (self._host, port) and self._c is not None and self._c._k is not None: self._c.stop()
        self._host, self._port, self._uri = host, int(port) if port.isdigit() else 443 if way == "https" else 80, "/" + uri
        return True
    def end(self):
        if self._c is not None and (not self._reuse or not self._stays): self._c.stop()
        elif self._c is not None and self._left: self._rest(1)
        self._more, self._code = [], 0
    _stays = False
    def connected(self): return self._c is not None and self._c.connected() == 1
    def setReuse(self, on): self._reuse = on
    def setUserAgent(self, s): self._agent = s
    def setAuthorization(self, user, word=None): self._user = "Basic " + (user if word is None else secret(user, word)) if user else ""
    def setAuthorizationType(self, s): self._user = s + self._user[self._user.find(" "):] if self._user else ""
    def setConnectTimeout(self, ms): self._call = ms
    def setTimeout(self, ms): self._wait = ms
    def setFollowRedirects(self, how): self._follow = how
    def setRedirectLimit(self, n): self._most = n
    def useHTTP10(self, on=True): self._ten, self._reuse = on, not on
    def setInsecure(self): pass
    def addHeader(self, name, v, first=False, again=True):
        if name.lower() in ("connection", "user-agent", "host", "authorization") and not (name.lower() == "authorization" and not self._user): return
        if again: self._more = [x for x in self._more if x[0].lower() != name.lower()]
        self._more.insert(0, (name, v)) if first else self._more.append((name, v))
    def collectHeaders(self, names, n): self._wants = list(names)[:n]
    def headers(self): return len(self._wants)
    def headerName(self, i): return self._wants[i] if i < len(self._wants) else ""
    def header(self, w):
        if isinstance(w, int): w = self.headerName(w)
        return head(self._all, w) if w.lower() in [n.lower() for n in self._wants] else ""
    def hasHeader(self, w): return self.header(w) != ""
    # ---- Asking
    def sendRequest(self, way, b=None, n=-1):
        if isinstance(b, Stream):
            to = bytearray(b.available() if n <= 0 else n)
            b = bytes(to[:b.readBytes(to, len(to))])
        b, hops = raw(b, n), 0
        while True:
            code = self._ask(way, b)
            to = head(self._all, "Location") if code > 0 else ""
            self._place = to
            if code not in (301, 302, 303, 307, 308) or not to or not self._follow or hops >= self._most: return code
            if self._follow == 1 and way not in ("GET", "HEAD") and code != 303: return code
            if code == 303 or code in (301, 302) and way == "POST": way, b = "GET", b""
            hops += 1
            self._rest(1)
            if not self.setURL(to): return code
    def _ask(self, way, b):
        c, self._all, self._long, self._left, self._code = self._c, [], -1, None, 0
        if c is None or not self._host: return -1
        if c._k is None or not c.connected():
            if not c.connect(self._host, self._port, self._call): return -1
        h = ["%s %s HTTP/1.%d" % (way, self._uri, 0 if self._ten else 1), "Host: " + self._host + ("" if self._port in (80, 443) else ":%d" % self._port), "User-Agent: " + self._agent,
             "Connection: " + ("keep-alive" if self._reuse else "close")]
        if not self._ten: h.append("Accept-Encoding: identity;q=1,chunked;q=0.1,*;q=0")
        if self._user: h.append("Authorization: " + self._user)
        h.extend([n + ": " + v for n, v in self._more])
        if b: h.append("Content-Length: %d" % len(b))
        if not c.send(("\r\n".join(h) + "\r\n\r\n").encode() + b): return -2
        first = _net.get(c._k, 8192, self._wait / 1000, 2)
        if first is None:
            c.stop()
            return -11
        if type(first) is not bytes or not first:
            c.stop()
            return -5
        first = text(first).split(" ")
        if first[0][:5] != "HTTP/" or len(first) < 2:
            c.stop()
            return -7
        self._all = heads(c._k, self._wait / 1000)
        n = head(self._all, "Content-Length", None)
        self._chunks = head(self._all, "Transfer-Encoding").lower() == "chunked"
        self._long = int(n) if n is not None else -1
        self._code = int(first[1])
        self._stays = head(self._all, "Connection", "keep-alive" if first[0] == "HTTP/1.1" else "close").lower() != "close" and (n is not None or self._chunks)
        self._left = 0 if way == "HEAD" or self._code in (204, 304) or n == "0" else self._long
        return self._code
    def GET(self): return self.sendRequest("GET")
    def POST(self, b="", n=-1): return self.sendRequest("POST", b, n)
    def PUT(self, b="", n=-1): return self.sendRequest("PUT", b, n)
    def PATCH(self, b="", n=-1): return self.sendRequest("PATCH", b, n)
    def DELETE(self, b=None, n=-1): return self.sendRequest("DELETE", b, n)
    # ---- The answer
    def getSize(self): return self._long
    def getLocation(self): return self._place
    def getStream(self): return self._c or Client()
    def getStreamPtr(self): return self._c if self.connected() else None
    def _rest(self, wait):  # what is left of it
        c, n, self._left = self._c, self._left, 0
        if c is None or not n or c._k is None and not c._got: return b""
        if self._chunks and n < 0:
            all = bytearray()
            while True:
                l = line(c._k, wait)
                m = int(l.split(";")[0], 16) if l else 0
                b = _net.get(c._k, m + 2, wait, 1) if m else b""
                if type(b) is not bytes or not b:
                    if l: line(c._k, wait)
                    break
                all.extend(b[:-2])
        else:
            all = bytearray(c._got[c._i:])
            c._got, c._i = b"", 0
            if n < 0 or len(all) < n:
                b = _net.get(c._k, n - len(all) if n > 0 else -1, wait, 1)
                if type(b) is bytes: all.extend(b)
        if not self._stays or not self._reuse: c.stop()
        return bytes(all)
    def getString(self): return text(self._rest(self._wait / 1000))
    def writeToStream(self, to):
        if to is None: return -6
        if self._c is None: return -4
        b = self._rest(self._wait / 1000)
        n = to.write(b, len(b)) if hasattr(to, "write") else 0
        return n if n == len(b) else -10
    def errorToString(self, e): return ERRORS.get(e, "")
)py", R"h(
#include <WiFi.h>
#include <WiFiClientSecure.h>
#define HTTPC_ERROR_CONNECTION_REFUSED (-1)
#define HTTPC_ERROR_SEND_HEADER_FAILED (-2)
#define HTTPC_ERROR_SEND_PAYLOAD_FAILED (-3)
#define HTTPC_ERROR_NOT_CONNECTED (-4)
#define HTTPC_ERROR_CONNECTION_LOST (-5)
#define HTTPC_ERROR_NO_STREAM (-6)
#define HTTPC_ERROR_NO_HTTP_SERVER (-7)
#define HTTPC_ERROR_TOO_LESS_RAM (-8)
#define HTTPC_ERROR_ENCODING (-9)
#define HTTPC_ERROR_STREAM_WRITE (-10)
#define HTTPC_ERROR_READ_TIMEOUT (-11)
enum t_http_codes { HTTP_CODE_CONTINUE = 100, HTTP_CODE_SWITCHING_PROTOCOLS, HTTP_CODE_OK = 200, HTTP_CODE_CREATED, HTTP_CODE_ACCEPTED, HTTP_CODE_NO_CONTENT = 204, HTTP_CODE_PARTIAL_CONTENT = 206,
  HTTP_CODE_MOVED_PERMANENTLY = 301, HTTP_CODE_FOUND, HTTP_CODE_SEE_OTHER, HTTP_CODE_NOT_MODIFIED, HTTP_CODE_TEMPORARY_REDIRECT = 307, HTTP_CODE_PERMANENT_REDIRECT, HTTP_CODE_BAD_REQUEST = 400, HTTP_CODE_UNAUTHORIZED,
  HTTP_CODE_FORBIDDEN = 403, HTTP_CODE_NOT_FOUND, HTTP_CODE_METHOD_NOT_ALLOWED, HTTP_CODE_REQUEST_TIMEOUT = 408, HTTP_CODE_TOO_MANY_REQUESTS = 429, HTTP_CODE_INTERNAL_SERVER_ERROR = 500, HTTP_CODE_NOT_IMPLEMENTED,
  HTTP_CODE_BAD_GATEWAY, HTTP_CODE_SERVICE_UNAVAILABLE, HTTP_CODE_GATEWAY_TIMEOUT };
enum followRedirects_t { HTTPC_DISABLE_FOLLOW_REDIRECTS, HTTPC_STRICT_FOLLOW_REDIRECTS, HTTPC_FORCE_FOLLOW_REDIRECTS };
class HTTPClient {
public:
  HTTPClient();
  bool begin(const char* url);
  bool begin(const char* url, const char* certificate);
  bool begin(const char* host, uint16_t port, const char* uri = "/");
  bool begin(WiFiClient& client, const char* url);
  bool begin(WiFiClient& client, const char* host, uint16_t port, const char* uri = "/", bool https = false);
  void end();
  bool connected();
  void setReuse(bool on);
  void setUserAgent(const char* name);
  void setAuthorization(const char* user, const char* password);
  void setAuthorization(const char* auth);
  void setAuthorizationType(const char* kind);
  void setConnectTimeout(int32_t ms);
  void setTimeout(uint16_t ms);
  void setFollowRedirects(followRedirects_t how);
  void setRedirectLimit(uint16_t most);
  bool setURL(const char* url);
  void useHTTP10(bool on = true);
  void setInsecure();
  int GET();
  int POST(const char* payload);
  int POST(const uint8_t* payload, size_t n);
  int PUT(const char* payload);
  int PUT(const uint8_t* payload, size_t n);
  int PATCH(const char* payload);
  int PATCH(const uint8_t* payload, size_t n);
  int DELETE();
  int DELETE(const char* payload);
  int sendRequest(const char* type);
  int sendRequest(const char* type, const char* payload);
  int sendRequest(const char* type, const uint8_t* payload, size_t n);
  int sendRequest(const char* type, Stream* stream, size_t n = 0);
  void addHeader(const char* name, const char* value, bool first = false, bool replace = true);
  void collectHeaders(const char* names[], size_t n);
  String header(const char* name);
  String header(int i);
  String headerName(int i);
  int headers();
  bool hasHeader(const char* name);
  int getSize();
  String getLocation();
  WiFiClient& getStream();
  WiFiClient* getStreamPtr();
  int writeToStream(Print* stream);
  String getString();
  String errorToString(int error);
};
)h"},
    {"AsyncTCP.h", kHere, "from _async import AsyncClient\n", R"h(
#include <WiFi.h>
class AsyncClient {
public:
  IPAddress remoteIP();
  uint16_t remotePort();
  IPAddress localIP();
  uint16_t localPort();
  bool connected();
  void close(bool now = false);
  void setRxTimeout(uint32_t seconds);
  void setNoDelay(bool on);
};
)h"},
    {"RPAsyncTCP.h", kHere, "pass\n", "\n#include <AsyncTCP.h>\n"},
    {"ESPAsyncWebServer.h", kHere, "from _async import *\n", R"h(
#include <AsyncTCP.h>
#include <FS.h>
#ifndef HTTP_ANY
#define ASYNC_HTTP_METHODS
enum WebRequestMethod { HTTP_GET = 1, HTTP_POST = 2, HTTP_DELETE = 4, HTTP_PUT = 8, HTTP_PATCH = 16, HTTP_HEAD = 32, HTTP_OPTIONS = 64, HTTP_ANY = 127 };
#endif
typedef uint8_t WebRequestMethodComposite;
#define RESPONSE_TRY_AGAIN 0xFFFFFFFF
#define TEMPLATE_PLACEHOLDER '%'
typedef std::function<size_t(uint8_t* buffer, size_t most, size_t index)> AwsResponseFiller;
typedef std::function<String(const String& name)> AwsTemplateProcessor;
class AsyncWebParameter {
public:
  const String& name();
  const String& value();
  size_t size();
  bool isPost();
  bool isFile();
};
class AsyncWebHeader {
public:
  AsyncWebHeader(const char* name, const char* value);
  const String& name();
  const String& value();
  String toString();
};
class DefaultHeaders {
public:
  void addHeader(const char* name, const char* value);
  static DefaultHeaders& Instance();
};
class AsyncWebServerResponse {
public:
  void setCode(int code);
  void setContentLength(size_t n);
  void setContentType(const char* type);
  bool addHeader(const char* name, const char* value, bool replace = true);
  bool addHeader(const char* name, long value, bool replace = true);
};
class AsyncResponseStream : public Print {
public:
  void setCode(int code);
  void setContentType(const char* type);
  bool addHeader(const char* name, const char* value, bool replace = true);
  bool addHeader(const char* name, long value, bool replace = true);
};
class AsyncWebServerRequest {
public:
  void* _tempObject;
  File _tempFile;
  AsyncClient* client();
  uint8_t version();
  int method();
  const char* methodToString();
  const String& url();
  const String& host();
  const String& contentType();
  size_t contentLength();
  bool multipart();
  bool isHTTP();
  size_t params();
  bool hasParam(const char* name, bool post = false, bool file = false);
  AsyncWebParameter* getParam(const char* name, bool post = false, bool file = false);
  AsyncWebParameter* getParam(size_t i);
  size_t args();
  const String& arg(const char* name);
  const String& arg(size_t i);
  const String& argName(size_t i);
  bool hasArg(const char* name);
  const String& pathArg(size_t i);
  size_t headers();
  bool hasHeader(const char* name);
  const String& header(const char* name);
  const String& header(size_t i);
  const String& headerName(size_t i);
  AsyncWebHeader* getHeader(const char* name);
  AsyncWebHeader* getHeader(size_t i);
  bool authenticate(const char* user, const char* password, const char* realm = "", bool hash = false);
  void requestAuthentication(const char* realm = "", bool digest = false);
  void onDisconnect(std::function<void()> fn);
  void redirect(const char* url, int code = 302);
  void send(AsyncWebServerResponse* response);
  void send(AsyncResponseStream* response);
  void send(int code, const char* type = "", const char* content = "", AwsTemplateProcessor fn = NULL);
  void send(int code, const char* type, const uint8_t* content, size_t n, AwsTemplateProcessor fn = NULL);
  void send(fs::FS& fs, const char* path, const char* type = "", bool download = false, AwsTemplateProcessor fn = NULL);
  void send(const char* type, size_t n, AwsResponseFiller fn);
  void send_P(int code, const char* type, const char* content, AwsTemplateProcessor fn = NULL);
  void send_P(int code, const char* type, const uint8_t* content, size_t n, AwsTemplateProcessor fn = NULL);
  void sendChunked(const char* type, AwsResponseFiller fn);
  AsyncWebServerResponse* beginResponse(int code, const char* type = "", const char* content = "", AwsTemplateProcessor fn = NULL);
  AsyncWebServerResponse* beginResponse(int code, const char* type, const uint8_t* content, size_t n, AwsTemplateProcessor fn = NULL);
  AsyncWebServerResponse* beginResponse(fs::FS& fs, const char* path, const char* type = "", bool download = false, AwsTemplateProcessor fn = NULL);
  AsyncWebServerResponse* beginResponse(const char* type, size_t n, AwsResponseFiller fn);
  AsyncWebServerResponse* beginResponse_P(int code, const char* type, const char* content, AwsTemplateProcessor fn = NULL);
  AsyncWebServerResponse* beginResponse_P(int code, const char* type, const uint8_t* content, size_t n, AwsTemplateProcessor fn = NULL);
  AsyncWebServerResponse* beginChunkedResponse(const char* type, AwsResponseFiller fn);
  AsyncResponseStream* beginResponseStream(const char* type, size_t room = 1460);
};
typedef std::function<bool(AsyncWebServerRequest* request)> ArRequestFilterFunction;
typedef std::function<void(AsyncWebServerRequest* request)> ArRequestHandlerFunction;
typedef std::function<void(AsyncWebServerRequest* request, const String& filename, size_t index, uint8_t* data, size_t len, bool final)> ArUploadHandlerFunction;
typedef std::function<void(AsyncWebServerRequest* request, uint8_t* data, size_t len, size_t index, size_t total)> ArBodyHandlerFunction;
bool ON_STA_FILTER(AsyncWebServerRequest* request);
bool ON_AP_FILTER(AsyncWebServerRequest* request);
class AsyncWebHandler {
public:
  AsyncWebHandler& setFilter(ArRequestFilterFunction fn);
  AsyncWebHandler& setAuthentication(const char* user, const char* password);
};
class AsyncCallbackWebHandler : public AsyncWebHandler { };
class AsyncStaticWebHandler : public AsyncWebHandler {
public:
  AsyncStaticWebHandler& setDefaultFile(const char* name);
  AsyncStaticWebHandler& setCacheControl(const char* text);
  AsyncStaticWebHandler& setTemplateProcessor(AwsTemplateProcessor fn);
  AsyncStaticWebHandler& setLastModified(const char* time);
};
enum AwsFrameType { WS_CONTINUATION, WS_TEXT, WS_BINARY, WS_DISCONNECT = 8, WS_PING, WS_PONG };
enum AwsClientStatus { WS_DISCONNECTED, WS_CONNECTED, WS_DISCONNECTING };
enum AwsEventType { WS_EVT_CONNECT, WS_EVT_DISCONNECT, WS_EVT_PING, WS_EVT_PONG, WS_EVT_ERROR, WS_EVT_DATA };
class AwsFrameInfo { public: uint8_t message_opcode; uint32_t num; uint8_t final; uint8_t masked; uint8_t opcode; uint64_t len; uint8_t mask[4]; uint64_t index; };
class AsyncWebSocket;
class AsyncWebSocketClient {
public:
  uint32_t id();
  AwsClientStatus status();
  AsyncClient* client();
  AsyncWebSocket* server();
  IPAddress remoteIP();
  uint16_t remotePort();
  bool canSend();
  bool queueIsFull();
  size_t queueLen();
  void close(uint16_t code = 1000, const char* message = "");
  bool ping(const uint8_t* data = NULL, size_t n = 0);
  bool text(const char* text);
  bool text(const char* text, size_t n);
  bool text(const uint8_t* text, size_t n);
  bool binary(const char* data, size_t n);
  bool binary(const uint8_t* data, size_t n);
  size_t printf(...);
};
typedef std::function<void(AsyncWebSocket* server, AsyncWebSocketClient* client, AwsEventType type, void* arg, uint8_t* data, size_t len)> AwsEventHandler;
class AsyncWebSocket : public AsyncWebHandler {
public:
  AsyncWebSocket(const char* url, AwsEventHandler fn = NULL);
  void onEvent(AwsEventHandler fn);
  void handleHandshake(std::function<bool(AsyncWebServerRequest* request)> fn);
  const char* url();
  void enable(bool on);
  bool enabled();
  size_t count();
  AsyncWebSocketClient* client(uint32_t id);
  bool hasClient(uint32_t id);
  void cleanupClients(uint16_t most = 8);
  void close(uint32_t id, uint16_t code = 1000, const char* message = "");
  void closeAll(uint16_t code = 1000, const char* message = "");
  bool availableForWriteAll();
  bool availableForWrite(uint32_t id);
  int textAll(const char* text);
  int textAll(const char* text, size_t n);
  int textAll(const uint8_t* text, size_t n);
  int binaryAll(const char* data, size_t n);
  int binaryAll(const uint8_t* data, size_t n);
  int pingAll(const uint8_t* data = NULL, size_t n = 0);
  size_t printfAll(...);
  bool text(uint32_t id, const char* text);
  bool text(uint32_t id, const char* text, size_t n);
  bool text(uint32_t id, const uint8_t* text, size_t n);
  bool binary(uint32_t id, const char* data, size_t n);
  bool binary(uint32_t id, const uint8_t* data, size_t n);
};
class AsyncEventSourceClient {
public:
  AsyncClient* client();
  bool connected();
  uint32_t lastId();
  void close();
  size_t packetsWaiting();
  bool send(const char* message, const char* event = "", uint32_t id = 0, uint32_t reconnect = 0);
};
class AsyncEventSource : public AsyncWebHandler {
public:
  AsyncEventSource(const char* url);
  void onConnect(std::function<void(AsyncEventSourceClient* client)> fn);
  void onDisconnect(std::function<void(AsyncEventSourceClient* client)> fn);
  const char* url();
  size_t count();
  size_t avgPacketsWaiting();
  void close();
  int send(const char* message, const char* event = "", uint32_t id = 0, uint32_t reconnect = 0);
};
class AsyncWebServer {
public:
  AsyncWebServer(uint16_t port);
  void begin();
  void end();
  void reset();
  AsyncCallbackWebHandler& on(const char* uri, ArRequestHandlerFunction fn);
  AsyncCallbackWebHandler& on(const char* uri, int method, ArRequestHandlerFunction fn, ArUploadHandlerFunction upload = NULL, ArBodyHandlerFunction body = NULL);
  AsyncStaticWebHandler& serveStatic(const char* uri, fs::FS& fs, const char* path, const char* cache = "");
  void onNotFound(ArRequestHandlerFunction fn);
  void onFileUpload(ArUploadHandlerFunction fn);
  void onRequestBody(ArBodyHandlerFunction fn);
  AsyncWebHandler& addHandler(AsyncWebHandler* handler);
  bool removeHandler(AsyncWebHandler* handler);
};
)h"},
    {"ESPAsyncWebSrv.h", kHere, "pass\n", "\n#include <ESPAsyncWebServer.h>\n"},
    {"esp_http_server.h", kHere, R"py(
import _net, _thread
from _http import *
_all, _next = {}, [1]
class httpd_config_t:
    def __init__(self):
        self.task_priority, self.stack_size, self.core_id, self.server_port, self.ctrl_port, self.max_open_sockets, self.max_uri_handlers, self.max_resp_headers = 5, 4096, 0x7fffffff, 80, 32768, 7, 8, 8
        self.backlog_conn, self.lru_purge_enable, self.recv_wait_timeout, self.send_wait_timeout, self.enable_so_linger, self.linger_timeout, self.keep_alive_enable, self.uri_match_fn = 5, False, 5, 5, False, 0, False, None
def HTTPD_DEFAULT_CONFIG(): return httpd_config_t()
def httpd_uri_match_wildcard(a, b, n): return 1
class _Req:
    def __init__(self, server, k, way, uri, heads, n):
        self._k, self._heads, self._left, self._code, self._kind, self._more, self._begun, self._path = k, heads, n, "200 OK", "text/html", [], False, uri.partition("?")[0]
        self.handle, self.method, self.uri, self.content_len, self.user_ctx, self.sess_ctx, self.aux = server.id, way, uri, n, None, None, None
class _Server:  # one task, which answers one after the other: whoever is given a film without an end keeps it busy
    def __init__(self, c, id): self.id, self.most, self.wild, self.ways, self.on, self.s, self.errors = id, c.max_uri_handlers, c.uri_match_fn is not None, [], True, Server(c.server_port, c.max_open_sockets), {}
    def work(self):
        s, all = self.s, []
        while self.on:
            ready = _net.wait([(s._k, 1)] + [(k, 1) for k in all], 1)
            if ready[0]:
                k = _net.accept(s._k, 0)
                if k is not None: all.append(k)
                continue
            for k, r in zip(list(all), ready[1:]):
                if r and not self.serve(k):
                    _net.close(k)
                    all.remove(k)
        for k in all: _net.close(k)
    def fits(self, u, p): return p == u or self.wild and u[-1:] == "*" and p.startswith(u[:-1])
    def serve(self, k):
        first = (line(k, 5) or "").split(" ")
        if len(first) < 2: return False
        h = heads(k, 5)
        n, way, path = int(head(h, "Content-Length", "0")), WAYS.get(first[0], 1), first[1].partition("?")[0]
        q = _Req(self, k, way, first[1], h, n)
        known = [w for w in self.ways if self.fits(w[0], path)]
        for w in known:
            if w[1] == way:
                q.user_ctx = w[3]
                if w[2](q) != 0: return False
                while q._left > 0:
                    if not take(q, 1436): return False
                return head(h, "Connection").lower() != "close"
        httpd_resp_send_err(q, 7 if known else 6)
        return False
def httpd_start(h, c):
    s = _Server(c, _next[0])
    s.s.begin()
    if not s.s: return -1  # (the port is taken)
    h[0] = _next[0]
    _all[_next[0]] = s
    _next[0] += 1
    _thread.start_new_thread(s.work, ())
    return 0
def httpd_stop(h):
    s = _all.pop(h, None)
    if s is None: return 0x102
    s.on = False
    s.s.stop()
    return 0
def httpd_register_uri_handler(h, u):
    s = _all.get(h)
    if s is None: return 0x102
    if any([w[0] == u.uri and w[1] == u.method for w in s.ways]): return 0xb002
    if len(s.ways) >= s.most: return 0xb001  # (config.max_uri_handlers is what it has room for)
    s.ways.append((u.uri, u.method, u.handler, u.user_ctx))
    return 0
def httpd_unregister_uri_handler(h, uri, way):
    s = _all[h]
    s.ways = [w for w in s.ways if (w[0], w[1]) != (uri, way)]
    return 0
def httpd_unregister_uri(h, uri):
    s = _all[h]
    s.ways = [w for w in s.ways if w[0] != uri]
    return 0
def put(q, b):
    w = _net.put(q._k, b, 5, True)
    return 0 if w is not None and w >= 0 else 0xb006
def top(q, more): return ("HTTP/1.1 " + q._code + "\r\nContent-Type: " + q._kind + "\r\n" + more + "".join([n + ": " + v + "\r\n" for n, v in q._more]) + "\r\n").encode()
def size(b, n): return raw(b) if n < 0 else raw(b, n)
def httpd_resp_send(q, b, n):
    b = size(b, n)
    return put(q, top(q, "Content-Length: %d\r\n" % len(b)) + b)
def httpd_resp_send_chunk(q, b, n):
    b = size(b, n)
    h, q._begun = b"" if q._begun else top(q, "Transfer-Encoding: chunked\r\n"), True
    return put(q, h + b"%x\r\n%s\r\n" % (len(b), b))
def httpd_resp_sendstr(q, s): return httpd_resp_send(q, s, -1)
def httpd_resp_sendstr_chunk(q, s): return httpd_resp_send_chunk(q, s, -1)
def httpd_resp_set_type(q, s):
    q._kind = s
    return 0
def httpd_resp_set_status(q, s):
    q._code = s
    return 0
def httpd_resp_set_hdr(q, n, v):
    q._more.append((n, v))
    return 0
ERRS = [("500 Internal Server Error", "Server has encountered an unexpected error"), ("501 Method Not Implemented", "Server does not support this method"), ("505 Version Not Supported", "HTTP version not supported by server"),
        ("400 Bad Request", "Bad request syntax"), ("401 Unauthorized", "No permission -- see authorization schemes"), ("403 Forbidden", "Request forbidden -- authorization will not help"), ("404 Not Found", "Nothing matches the given URI"),
        ("405 Method Not Allowed", "Specified method is invalid for this resource"), ("408 Request Timeout", "Server closed this connection"), ("411 Length Required", "Client must specify Content-Length"),
        ("413 Content Too Large", "Content is too large"), ("414 URI Too Long", "URI is too long"), ("431 Request Header Fields Too Large", "Header fields are too long")]
def httpd_resp_send_err(q, e, s=""):
    q._code, says = ERRS[e]
    q._kind = "text/html"
    return httpd_resp_send(q, s or says, -1)
def httpd_resp_send_404(q): return httpd_resp_send_err(q, 6)
def httpd_resp_send_408(q): return httpd_resp_send_err(q, 8)
def httpd_resp_send_500(q): return httpd_resp_send_err(q, 0)
def take(q, n):
    b = _net.get(q._k, min(n, q._left), 5, 0) if q._left > 0 else b""
    if type(b) is not bytes: b = b""
    q._left -= len(b)
    return b
def httpd_req_recv(q, to, n):
    if q._left <= 0: return 0
    return fill(to, take(q, n)) or -3
def httpd_req_to_sockfd(q): return 54 + q._k % 10
def told(to, n, s):  # a text into the sketch's array: 0, or that it was too short
    b = s.encode()
    fill(to, b[:n - 1] + b"\0")
    return 0 if len(b) < n else 0xb004
def query(q): return q.uri.partition("?")[2]
def httpd_req_get_url_query_len(q): return len(query(q))
def httpd_req_get_url_query_str(q, to, n): return told(to, n, query(q)) if query(q) else 0x105
def httpd_query_key_value(s, k, to, n):
    for x in s.split("&"):
        a, _, b = x.partition("=")
        if a == k: return told(to, n, b)
    return 0x105
def httpd_req_get_hdr_value_len(q, n): return len(head(q._heads, n))
def httpd_req_get_hdr_value_str(q, n, to, room):
    v = head(q._heads, n, None)
    return 0x105 if v is None else told(to, room, v)
)py", R"h(
#include <esp_err.h>
#include <HTTP_Method.h>
#define HTTPD_RESP_USE_STRLEN -1
#define HTTPD_200 "200 OK"
#define HTTPD_204 "204 No Content"
#define HTTPD_207 "207 Multi-Status"
#define HTTPD_400 "400 Bad Request"
#define HTTPD_404 "404 Not Found"
#define HTTPD_408 "408 Request Timeout"
#define HTTPD_500 "500 Internal Server Error"
#define HTTPD_TYPE_JSON "application/json"
#define HTTPD_TYPE_TEXT "text/html"
#define HTTPD_TYPE_OCTET "application/octet-stream"
#define HTTPD_SOCK_ERR_FAIL -1
#define HTTPD_SOCK_ERR_INVALID -2
#define HTTPD_SOCK_ERR_TIMEOUT -3
#define ESP_ERR_HTTPD_HANDLERS_FULL 0xb001
#define ESP_ERR_HTTPD_HANDLER_EXISTS 0xb002
#define ESP_ERR_HTTPD_RESULT_TRUNC 0xb004
#define ESP_ERR_HTTPD_RESP_SEND 0xb006
enum httpd_err_code_t { HTTPD_500_INTERNAL_SERVER_ERROR, HTTPD_501_METHOD_NOT_IMPLEMENTED, HTTPD_505_VERSION_NOT_SUPPORTED, HTTPD_400_BAD_REQUEST, HTTPD_401_UNAUTHORIZED, HTTPD_403_FORBIDDEN, HTTPD_404_NOT_FOUND,
  HTTPD_405_METHOD_NOT_ALLOWED, HTTPD_408_REQ_TIMEOUT, HTTPD_411_LENGTH_REQUIRED, HTTPD_413_CONTENT_TOO_LARGE, HTTPD_414_URI_TOO_LONG, HTTPD_431_REQ_HDR_FIELDS_TOO_LARGE };
typedef int httpd_handle_t;
typedef http_method httpd_method_t;
struct httpd_req_t { httpd_handle_t handle; int method; const char* uri; size_t content_len; void* user_ctx; void* sess_ctx; void* aux; };
struct httpd_config_t { unsigned int task_priority; size_t stack_size; int core_id; uint16_t server_port; uint16_t ctrl_port; uint16_t max_open_sockets; uint16_t max_uri_handlers; uint16_t max_resp_headers;
  uint16_t backlog_conn; bool lru_purge_enable; uint16_t recv_wait_timeout; uint16_t send_wait_timeout; bool enable_so_linger; int linger_timeout; bool keep_alive_enable; bool (*uri_match_fn)(const char* a, const char* b, size_t n); };
struct httpd_uri_t { const char* uri; httpd_method_t method; esp_err_t (*handler)(httpd_req_t* r); void* user_ctx; };
httpd_config_t HTTPD_DEFAULT_CONFIG();
bool httpd_uri_match_wildcard(const char* a, const char* b, size_t n);
esp_err_t httpd_start(httpd_handle_t* handle, const httpd_config_t* config);
esp_err_t httpd_stop(httpd_handle_t handle);
esp_err_t httpd_register_uri_handler(httpd_handle_t handle, const httpd_uri_t* uri);
esp_err_t httpd_unregister_uri_handler(httpd_handle_t handle, const char* uri, httpd_method_t method);
esp_err_t httpd_unregister_uri(httpd_handle_t handle, const char* uri);
esp_err_t httpd_resp_send(httpd_req_t* r, const char* bytes, int n);
esp_err_t httpd_resp_send(httpd_req_t* r, const uint8_t* bytes, int n);
esp_err_t httpd_resp_send_chunk(httpd_req_t* r, const char* bytes, int n);
esp_err_t httpd_resp_send_chunk(httpd_req_t* r, const uint8_t* bytes, int n);
esp_err_t httpd_resp_sendstr(httpd_req_t* r, const char* text);
esp_err_t httpd_resp_sendstr_chunk(httpd_req_t* r, const char* text);
esp_err_t httpd_resp_set_type(httpd_req_t* r, const char* type);
esp_err_t httpd_resp_set_status(httpd_req_t* r, const char* status);
esp_err_t httpd_resp_set_hdr(httpd_req_t* r, const char* name, const char* value);
esp_err_t httpd_resp_send_err(httpd_req_t* r, httpd_err_code_t error, const char* message);
esp_err_t httpd_resp_send_404(httpd_req_t* r);
esp_err_t httpd_resp_send_408(httpd_req_t* r);
esp_err_t httpd_resp_send_500(httpd_req_t* r);
int httpd_req_recv(httpd_req_t* r, char* buffer, size_t n);
int httpd_req_recv(httpd_req_t* r, uint8_t* buffer, size_t n);
int httpd_req_to_sockfd(httpd_req_t* r);
size_t httpd_req_get_url_query_len(httpd_req_t* r);
esp_err_t httpd_req_get_url_query_str(httpd_req_t* r, char* buffer, size_t n);
esp_err_t httpd_query_key_value(const char* query, const char* key, char* value, size_t n);
size_t httpd_req_get_hdr_value_len(httpd_req_t* r, const char* name);
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t* r, const char* name, char* value, size_t n);
)h"},
    {"WebSocketsServer.h", kHere, "from _sockets import WebSocketsServer\n", R"h(
#include <WiFi.h>
#ifndef WEBSOCKETS_VERSION
#define WEBSOCKETS_VERSION "2.6.1"
enum WStype_t { WStype_ERROR, WStype_DISCONNECTED, WStype_CONNECTED, WStype_TEXT, WStype_BIN, WStype_FRAGMENT_TEXT_START, WStype_FRAGMENT_BIN_START, WStype_FRAGMENT, WStype_FRAGMENT_FIN, WStype_PING, WStype_PONG };
#endif
class WebSocketsServer {
public:
  WebSocketsServer(uint16_t port, const char* origin = "", const char* protocol = "arduino");
  void begin();
  void close();
  void loop();
  void onEvent(std::function<void(uint8_t num, WStype_t type, uint8_t* payload, size_t length)> fn);
  bool sendTXT(uint8_t num, const char* payload, size_t length = 0, bool headerToPayload = false);
  bool sendTXT(uint8_t num, const uint8_t* payload, size_t length = 0, bool headerToPayload = false);
  bool broadcastTXT(const char* payload, size_t length = 0, bool headerToPayload = false);
  bool broadcastTXT(const uint8_t* payload, size_t length = 0, bool headerToPayload = false);
  bool sendBIN(uint8_t num, const uint8_t* payload, size_t length, bool headerToPayload = false);
  bool broadcastBIN(const uint8_t* payload, size_t length, bool headerToPayload = false);
  bool sendPing(uint8_t num, const uint8_t* payload = NULL, size_t length = 0);
  bool broadcastPing(const uint8_t* payload = NULL, size_t length = 0);
  void disconnect();
  void disconnect(uint8_t num);
  void setAuthorization(const char* user, const char* password);
  void enableHeartbeat(uint32_t interval, uint32_t timeout, uint8_t count);
  void disableHeartbeat();
  int connectedClients(bool ping = false);
  bool clientIsConnected(uint8_t num);
  IPAddress remoteIP(uint8_t num);
};
)h"},
    {"WebSocketsClient.h", kHere, "from _sockets import WebSocketsClient\n", R"h(
#include <WiFi.h>
#ifndef WEBSOCKETS_VERSION
#define WEBSOCKETS_VERSION "2.6.1"
enum WStype_t { WStype_ERROR, WStype_DISCONNECTED, WStype_CONNECTED, WStype_TEXT, WStype_BIN, WStype_FRAGMENT_TEXT_START, WStype_FRAGMENT_BIN_START, WStype_FRAGMENT, WStype_FRAGMENT_FIN, WStype_PING, WStype_PONG };
#endif
class WebSocketsClient {
public:
  WebSocketsClient();
  void begin(const char* host, uint16_t port, const char* url = "/", const char* protocol = "arduino");
  void begin(IPAddress host, uint16_t port, const char* url = "/", const char* protocol = "arduino");
  void beginSSL(const char* host, uint16_t port, const char* url = "/", const char* fingerprint = "", const char* protocol = "arduino");
  void loop();
  void onEvent(std::function<void(WStype_t type, uint8_t* payload, size_t length)> fn);
  bool sendTXT(const char* payload, size_t length = 0, bool headerToPayload = false);
  bool sendTXT(const uint8_t* payload, size_t length = 0, bool headerToPayload = false);
  bool sendBIN(const uint8_t* payload, size_t length, bool headerToPayload = false);
  bool sendPing(const uint8_t* payload = NULL, size_t length = 0);
  void disconnect();
  void setAuthorization(const char* user, const char* password);
  void setAuthorization(const char* auth);
  void setExtraHeaders(const char* lines = "");
  void setReconnectInterval(unsigned long ms);
  void enableHeartbeat(uint32_t interval, uint32_t timeout, uint8_t count);
  void disableHeartbeat();
  bool isConnected();
};
)h"},
    {"WiFiManager.h", kHere, R"py(
import _net, _thread, _nvs
from _http import *
from _core import module
PAGE = """<!DOCTYPE html><html lang="en"><head><meta name="viewport" content="width=device-width,initial-scale=1"><title>%s</title><style>body{font-family:verdana;text-align:center}div{display:inline-block;min-width:260px;max-width:500px;text-align:left}input,button{width:100%%;margin:5px 0;padding:5px;box-sizing:border-box}button{border:0;background:#1fa3ec;color:#fff;line-height:2.4rem}</style></head><body><div>%s</div></body></html>"""
class WiFiManagerParameter:
    def __init__(self, id="", label="", v="", n=40, more="", place=1): self._id, self._label, self._v, self._n, self._more = id, label, v, n, more
    def getID(self): return self._id
    def getValue(self): return self._v
    def getLabel(self): return self._label
    def getValueLength(self): return self._n
    def setValue(self, v, n=40): self._v = v[:n]
class WiFiManager:  # it is in the network that it knows, or opens one of its own with a page on which somebody chooses one
    def __init__(self, *to):
        self._most, self._call, self._entry, self._saved, self._all, self._says, self._stays, self._server, self._title, self._name = 0, 10, None, None, [], True, True, None, "WiFiManager", ""
        self._params, self._now, self._host = None, None, ""
    def setConfigPortalTimeout(self, s): self._most = s
    setTimeout = setConfigPortalTimeout
    def setConnectTimeout(self, s): self._call = s
    setSaveConnectTimeout = setConnectTimeout
    def setAPCallback(self, fn): self._entry = fn
    def setSaveConfigCallback(self, fn): self._saved = fn
    def setSaveParamsCallback(self, fn): self._params = fn
    def addParameter(self, p):
        self._all.append(p)
        return True
    def getParameters(self): return self._all
    def getParametersCount(self): return len(self._all)
    def setDebugOutput(self, on, *more): self._says = on
    def setConfigPortalBlocking(self, on): self._stays = on
    def setTitle(self, s): self._title = s
    def setHostname(self, s): self._host = s
    def setConnectRetries(self, n): pass
    def setMinimumSignalQuality(self, n=8): pass
    def setRemoveDuplicateAPs(self, on): pass
    def setBreakAfterConfig(self, on): pass
    def setCustomHeadElement(self, s): pass
    def setClass(self, s): pass
    def setDarkMode(self, on): pass
    def setShowInfoUpdate(self, on): pass
    def setShowPassword(self, on): pass
    def setCleanConnect(self, on): pass
    def setWiFiAutoReconnect(self, on): WiFi.setAutoReconnect(on)
    def setEnableConfigPortal(self, on): self._no = not on
    _no = False
    def setAPStaticIPConfig(self, a, b, c): WiFi.softAPConfig(a, b, c)
    def setSTAStaticIPConfig(self, a, b, c, d=None): WiFi.config(a, b, c)
    def getConfigPortalSSID(self): return self._name
    def getConfigPortalActive(self): return self._server is not None
    def getWebPortalActive(self): return self._server is not None
    def getWiFiSSID(self, kept=True): return _nvs.load().get("wifi", ["", ""])[0]
    def getWiFiPass(self, kept=True): return _nvs.load().get("wifi", ["", ""])[1]
    def getWiFiIsSaved(self): return self.getWiFiSSID() != ""
    def getDefaultAPName(self): return ("ESP32_" if ESP else "PICO_") + "".join(["%02X" % b for b in _net.mac()[3:]])
    def getLastConxResult(self): return WiFi.status()
    def _tell(self, s):
        if self._says: print("*wm:" + s)
    def resetSettings(self):
        d = _nvs.load()
        d.pop("wifi", None)
        _nvs.save(d)
        self._tell("SETTINGS ERASED")
    erase = resetSettings
    def _join(self, name, word):
        if self._host: WiFi.setHostname(self._host)
        WiFi.mode(WiFi.getMode() | 1)
        _net.join(name, word, True)
        WiFi._name, WiFi._word = name, word
        return _net.link(self._call) == 4
    def autoConnect(self, name="", word=""):
        self._tell("AutoConnect")
        n, w = _nvs.load().get("wifi", ["", ""])
        if n:
            self._tell("Connecting to SAVED AP: " + n)
            if self._join(n, w):
                self._tell("AutoConnect: SUCCESS")
                self._tell("STA IP Address: " + WiFi.localIP().toString())
                return True
        else: self._tell("No Credentials are Saved, skipping connect")
        self._tell("AutoConnect: FAILED")
        return False if self._no else self.startConfigPortal(name, word)
    def startConfigPortal(self, name="", word=""):
        self._name = name or self.getDefaultAPName()
        self._tell("StartAP with SSID: " + self._name)
        WiFi.softAP(self._name, word if len(word) >= 8 else "")
        self._tell("AP IP address: " + WiFi.softAPIP().toString())
        _net.leads("*", WiFi.softAPIP().toString())
        if self._entry is not None: self._entry(self)
        self._tell("Starting Web Portal")
        self._open()
        self._since = time.ticks_ms()
        while self._stays:
            r = self.process()
            if r or self._server is None: return r
        return False
    def startWebPortal(self): self._open()
    def stopWebPortal(self): self._shut()
    def stopConfigPortal(self):
        self._shut()
        return True
    def _open(self):
        s = self._server = module("WebServer.h").WebServer(80)
        s.on("/", self._root)
        s.on("/wifi", self._wifi)
        s.on("/0wifi", self._wifi)
        s.on("/wifisave", self._save)
        s.on("/info", lambda: self._page("<h1>Info</h1><p>" + WiFi.macAddress() + "</p>"))
        s.on("/exit", self._exit)
        s.onNotFound(self._other)
        s.begin()
    def _shut(self):
        if self._server is None: return
        self._server.stop()
        self._server = None
        _net.leads("*", "")
        WiFi.softAPdisconnect(True)
    def _page(self, s): self._server.send(200, "text/html", PAGE % (self._title, s))
    def _root(self): self._page('<h1>' + self._title + '</h1><h3>' + self._name + '</h3><form action="/wifi" method="get"><button>Configure WiFi</button></form><form action="/info" method="get"><button>Info</button></form><form action="/exit" method="get"><button>Exit</button></form>')
    def _other(self):
        if self._server.hostHeader() == WiFi.softAPIP().toString(): return self._server.send(404, "text/plain", "File not found\n\nURI: " + self._server.uri())
        self._server.sendHeader("Location", "http://" + WiFi.softAPIP().toString(), True)  # (whatever somebody opens leads to this page)
        self._server.send(302, "text/plain", "")
    def _wifi(self):
        s = ""
        if self._server.uri() == "/wifi":
            for n, mac, ch, dbm, free in _net.scan(): s += '<p><a href="#p" onclick="document.getElementById(\'s\').value=this.innerText">%s</a> %d dBm</p>' % (n, dbm)
        s += '<form method="POST" action="wifisave"><label for="s">SSID</label><input id="s" name="s" maxlength="32"><label for="p">Password</label><input id="p" name="p" maxlength="64" type="password">'
        for p in self._all: s += '<label for="%s">%s</label><input id="%s" name="%s" maxlength="%d" value="%s" %s>' % (p._id, p._label, p._id, p._id, p._n, p._v, p._more) if p._id else p._label
        self._page(s + '<button type="submit">Save</button></form>')
    def _save(self):
        a = self._server
        for p in self._all:
            if a.hasArg(p._id): p._v = a.arg(p._id)[:p._n]
        self._now = a.arg("s"), a.arg("p")
        self._page("Saving Credentials<br/>Trying to connect ESP to network.<br />If it fails reconnect to AP to try again")
    def _exit(self):
        self._page("Exiting")
        self._now = None, None
    def process(self):
        if self._server is None: return False
        self._server.handleClient()
        if self._most and time.ticks_ms() - self._since > self._most * 1000 and self._now is None:
            self._tell("config portal has timed out")
            self._shut()
            return False
        if self._now is None: return False
        (name, word), self._now = self._now, None
        if name is None:
            self._shut()
            return False
        if self._params is not None and self._all: self._params()
        self._tell("Connecting to NEW AP: " + name)
        if not self._join(name, word):
            self._tell("Connect to new AP [FAILED]")
            return False
        self._tell("Connect to new AP [SUCCESS]")
        d = _nvs.load()
        d["wifi"] = [name, word]
        _nvs.save(d)
        if self._saved is not None: self._saved()
        self._shut()
        return True
)py", R"h(
#include <WiFi.h>
#include <DNSServer.h>
#include <WebServer.h>
class WiFiManagerParameter {
public:
  WiFiManagerParameter(const char* html);
  WiFiManagerParameter(const char* id, const char* label, const char* value, int length, const char* custom = "", int labelPlacement = 1);
  const char* getID();
  const char* getValue();
  const char* getLabel();
  int getValueLength();
  void setValue(const char* value, int length = 40);
};
class WiFiManager {
public:
  WiFiManager();
  bool autoConnect();
  bool autoConnect(const char* name, const char* password = "");
  bool startConfigPortal();
  bool startConfigPortal(const char* name, const char* password = "");
  bool stopConfigPortal();
  void startWebPortal();
  void stopWebPortal();
  bool process();
  void resetSettings();
  void erase();
  void setConfigPortalTimeout(unsigned long seconds);
  void setTimeout(unsigned long seconds);
  void setConnectTimeout(unsigned long seconds);
  void setSaveConnectTimeout(unsigned long seconds);
  void setConnectRetries(uint8_t n);
  void setAPCallback(std::function<void(WiFiManager*)> fn);
  void setSaveConfigCallback(std::function<void()> fn);
  void setSaveParamsCallback(std::function<void()> fn);
  bool addParameter(WiFiManagerParameter* parameter);
  int getParametersCount();
  void setDebugOutput(bool on);
  void setConfigPortalBlocking(bool on);
  void setTitle(const char* title);
  bool setHostname(const char* name);
  void setMinimumSignalQuality(int quality = 8);
  void setRemoveDuplicateAPs(bool on);
  void setBreakAfterConfig(bool on);
  void setCustomHeadElement(const char* html);
  void setClass(const char* name);
  void setDarkMode(bool on);
  void setShowInfoUpdate(bool on);
  void setShowPassword(bool on);
  void setCleanConnect(bool on);
  void setWiFiAutoReconnect(bool on);
  void setEnableConfigPortal(bool on);
  void setAPStaticIPConfig(IPAddress ip, IPAddress gateway, IPAddress subnet);
  void setSTAStaticIPConfig(IPAddress ip, IPAddress gateway, IPAddress subnet);
  String getConfigPortalSSID();
  bool getConfigPortalActive();
  bool getWebPortalActive();
  String getWiFiSSID(bool persistent = true);
  String getWiFiPass(bool persistent = true);
  bool getWiFiIsSaved();
  String getDefaultAPName();
  uint8_t getLastConxResult();
};
)h"},
};

}  // namespace

const std::vector<Book>& pageBooks() { return kBooks; }

}  // namespace ckt
