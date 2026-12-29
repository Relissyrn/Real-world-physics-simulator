// =============================================================================
//  circuit/books_web.cpp  -  the web and MQTT in a Raspberry Pi's Python
// =============================================================================
//  Python's own modules (urllib, http, socketserver, selectors, ipaddress and others) and
//  what is installed most often besides: requests, paho.mqtt, ntplib. They speak real HTTP
//  and MQTT over the simulated network, so that whatever is at the other end can answer.
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int           kPi    = Book::Pi;
const std::vector<Book> kBooks = {
    {"_web", kPi, R"py(
import _net, _core, socket
WORDS = {100: "Continue", 101: "Switching Protocols", 200: "OK", 201: "Created", 202: "Accepted", 204: "No Content", 206: "Partial Content", 301: "Moved Permanently", 302: "Found", 303: "See Other",
    304: "Not Modified", 307: "Temporary Redirect", 308: "Permanent Redirect", 400: "Bad Request", 401: "Unauthorized", 403: "Forbidden", 404: "Not Found", 405: "Method Not Allowed", 406: "Not Acceptable",
    408: "Request Timeout", 409: "Conflict", 410: "Gone", 411: "Length Required", 413: "Request Entity Too Large", 414: "Request-URI Too Long", 415: "Unsupported Media Type", 416: "Requested Range Not Satisfiable",
    418: "I'm a Teapot", 422: "Unprocessable Entity", 426: "Upgrade Required", 429: "Too Many Requests", 500: "Internal Server Error", 501: "Not Implemented", 502: "Bad Gateway", 503: "Service Unavailable", 504: "Gateway Timeout",
    505: "HTTP Version Not Supported"}
class Headers:  # their names may be written in any way; strict: what is not there is a mistake
    def __init__(self, all=None, strict=False):
        self._all, self._strict = [], strict
        self._take(all)
    def _take(self, all):
        for k, v in (all.items() if hasattr(all, "items") else all or []):
            self.add(k, v)
    def add(self, k, v, **more):
        self._all.append((str(k), str(v) + "".join(['; %s="%s"' % m for m in more.items()])))
    add_header = add
    def get(self, k, otherwise=None, type=None):
        k = k.lower()
        for n, v in self._all:
            if n.lower() == k:
                return type(v) if type else v
        return otherwise
    def get_all(self, k, otherwise=None):
        return [v for n, v in self._all if n.lower() == k.lower()] or otherwise
    getlist = get_all
    def __getitem__(self, k):
        v = self.get(k)
        if v is None and self._strict:
            raise KeyError(k)
        return v
    def __setitem__(self, k, v):
        for i in range(len(self._all)):
            if self._all[i][0].lower() == k.lower():
                self._all[i] = (k, str(v))
                return
        self.add(k, v)
    set = __setitem__
    def __delitem__(self, k):
        self._all = [x for x in self._all if x[0].lower() != k.lower()]
    def pop(self, k, otherwise=None):
        v = self.get(k, otherwise)
        del self[k]
        return v
    def setdefault(self, k, v):
        if k not in self:
            self.add(k, v)
        return self.get(k)
    def update(self, all=None, **more):
        for k, v in (all.items() if hasattr(all, "items") else all or []):
            self[k] = v
        for k, v in more.items():
            self[k] = v
    def extend(self, all):
        self._take(all)
    def __contains__(self, k):
        return self.get(k) is not None
    def __iter__(self):
        return iter([k for k, v in self._all])
    def __len__(self):
        return len(self._all)
    def items(self):
        return list(self._all)
    def keys(self):
        return [k for k, v in self._all]
    def values(self):
        return [v for k, v in self._all]
    def copy(self):
        return Headers(self._all, self._strict)
    def get_content_type(self):
        return (self.get("Content-Type") or "text/plain").split(";")[0].strip().lower()
    def get_content_charset(self, otherwise=None):
        for x in (self.get("Content-Type") or "").split(";")[1:]:
            k, _, v = x.strip().partition("=")
            if k.lower() == "charset":
                return v.strip("\"'").lower()
        return otherwise
    def __repr__(self):
        return repr(dict(self._all)) if self._strict else "".join(["%s: %s\n" % x for x in self._all]) + "\n"
    __str__ = __repr__
def head(k, seconds=None, strict=False):  # the first line, and the lines after it: ("", None) if there is none
    first = _net.get(k, 65537, seconds, 2)
    if first is None:
        raise TimeoutError("timed out")
    if first == -1:
        raise ConnectionResetError(104, "Connection reset by peer")
    if not first or type(first) is int:
        return "", None
    all = Headers(None, strict)
    while True:
        line = _net.get(k, 65537, seconds, 2)
        if type(line) is not bytes:
            raise TimeoutError("timed out") if line is None else ConnectionResetError(104, "Connection reset by peer")
        line = line.decode("latin-1")
        if line in ("\r\n", "\n", ""):
            return first.decode("latin-1").rstrip("\r\n"), all
        name, _, v = line.partition(":")
        all.add(name, v.strip())
def pieces(boundary, body):  # multipart/form-data: [(name, file name or None, kind, bytes)]
    all = []
    for part in body.split(b"--" + boundary)[1:]:
        if part[:2] == b"--":
            break
        top, _, data = part.partition(b"\r\n\r\n")
        h = Headers([(l.partition(":")[0], l.partition(":")[2].strip()) for l in top.decode("utf-8", "replace").split("\r\n") if ":" in l])
        name = file = None
        for x in (h.get("Content-Disposition") or "").split(";")[1:]:
            a, _, b = x.strip().partition("=")
            if a == "name":
                name = b.strip('"')
            elif a == "filename":
                file = b.strip('"')
        all.append((name, file, h.get("Content-Type") or "text/plain", data[:-2]))
    return all
def date(t=None):
    import time
    return time.strftime("%a, %d %b %Y %H:%M:%S GMT", time.gmtime(t))
)py", nullptr},
    {"html", kPi, R"py(
_marks = {"lt": "<", "gt": ">", "amp": "&", "quot": '"', "apos": "'", "nbsp": "\u00a0", "copy": "\u00a9", "deg": "\u00b0", "euro": "\u20ac", "hellip": "\u2026", "ndash": "\u2013", "mdash": "\u2014", "micro": "\u00b5", "plusmn": "\u00b1",
    "auml": "\u00e4", "ouml": "\u00f6", "uuml": "\u00fc", "Auml": "\u00c4", "Ouml": "\u00d6", "Uuml": "\u00dc", "szlig": "\u00df", "middot": "\u00b7", "times": "\u00d7", "laquo": "\u00ab", "raquo": "\u00bb", "larr": "\u2190", "rarr": "\u2192"}
def escape(s, quote=True):
    s = s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
    return s.replace('"', "&quot;").replace("'", "&#x27;") if quote else s
def unescape(s):
    out, i = [], 0
    while True:
        j = s.find("&", i)
        e = s.find(";", j) if j >= 0 else -1
        if e < 0:
            out.append(s[i:])
            return "".join(out)
        n = s[j + 1:e]
        x = _marks.get(n)
        if n[:1] == "#":
            try:
                x = chr(int(n[2:], 16) if n[1:2] in ("x", "X") else int(n[1:]))
            except ValueError:
                x = None
        out.append(s[i:j] + (x if x is not None else "&"))
        i = e + 1 if x is not None else j + 1
)py", nullptr},
    {"mimetypes", kPi, R"py(
types_map = {".html": "text/html", ".htm": "text/html", ".css": "text/css", ".js": "text/javascript", ".mjs": "text/javascript", ".json": "application/json", ".txt": "text/plain", ".csv": "text/csv", ".xml": "text/xml",
    ".md": "text/markdown", ".png": "image/png", ".jpg": "image/jpeg", ".jpeg": "image/jpeg", ".gif": "image/gif", ".svg": "image/svg+xml", ".ico": "image/vnd.microsoft.icon", ".webp": "image/webp", ".bmp": "image/bmp",
    ".pdf": "application/pdf", ".zip": "application/zip", ".gz": "application/gzip", ".mp3": "audio/mpeg", ".wav": "audio/x-wav", ".mp4": "video/mp4", ".py": "text/x-python", ".h264": "video/h264", ".woff2": "font/woff2",
    ".bin": "application/octet-stream", ".tflite": "application/octet-stream"}
def guess_type(name, strict=True):
    i = name.rfind(".")
    return types_map.get(name[i:].lower()) if i >= 0 else None, None
def guess_extension(kind, strict=True):
    for k, v in types_map.items():
        if v == kind:
            return k
def init(files=None): pass
def add_type(kind, ending, strict=True):
    types_map[ending] = kind
)py", nullptr},
    {"urllib", kPi, R"py(
from urllib import parse, error, request
)py", nullptr},
    {"urllib.parse", kPi, R"py(
from collections import namedtuple
_always = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-~"
def quote(s, safe="/", encoding=None, errors=None):
    if isinstance(s, str):
        if not s.strip(_always + safe):
            return s
        s = s.encode(encoding or "utf-8", errors or "strict")
    ok = _always + safe
    return "".join([chr(c) if c < 128 and chr(c) in ok else "%%%02X" % c for c in s])
def quote_plus(s, safe="", encoding=None, errors=None):
    return quote(s, safe + " ", encoding, errors).replace(" ", "+")
def unquote_to_bytes(s):
    if isinstance(s, str):
        s = s.encode("utf-8")
    all = s.split(b"%")
    out = [all[0]]
    for x in all[1:]:
        a = x[:2]
        good = len(a) == 2 and not a.strip(b"0123456789abcdefABCDEF")
        out.append(bytes([int(a.decode(), 16)]) + x[2:] if good else b"%" + x)
    return b"".join(out)
def unquote(s, encoding="utf-8", errors="replace"):
    return unquote_to_bytes(s).decode(encoding or "utf-8", errors or "replace") if "%" in s else s
def unquote_plus(s, encoding="utf-8", errors="replace"):
    return unquote(s.replace("+", " "), encoding, errors)
def _text(x, how, safe):
    return how(x if isinstance(x, (str, bytes)) else str(x), safe)
def urlencode(query, doseq=False, safe="", encoding=None, errors=None, quote_via=quote_plus):
    all = []
    for k, v in (query.items() if hasattr(query, "items") else query):
        for one in (v if doseq and isinstance(v, (list, tuple)) else [v]):
            all.append(_text(k, quote_via, safe) + "=" + _text(one, quote_via, safe))
    return "&".join(all)
def parse_qsl(qs, keep_blank_values=False, strict_parsing=False, encoding="utf-8", errors="replace", max_num_fields=None, separator="&"):
    if isinstance(qs, bytes):
        qs = qs.decode()
    all = []
    for x in qs.split(separator):
        k, _, v = x.partition("=")
        if v or (keep_blank_values and x):
            all.append((unquote_plus(k), unquote_plus(v)))
    return all
def parse_qs(qs, keep_blank_values=False, strict_parsing=False, encoding="utf-8", errors="replace", max_num_fields=None, separator="&"):
    all = {}
    for k, v in parse_qsl(qs, keep_blank_values):
        all.setdefault(k, []).append(v)
    return all
class _Url:
    def __iter__(self):
        return iter([getattr(self, n) for n in self._fields])
    def __getitem__(self, i):
        return list(self)[i]
    def __len__(self):
        return len(self._fields)
    def __eq__(self, b):
        return tuple(self) == tuple(b)
    def __repr__(self):
        return type(self).__name__ + "(" + ", ".join(["%s=%r" % (n, getattr(self, n)) for n in self._fields]) + ")"
    def _replace(self, **new):
        x = type(self)(*list(self))
        for k, v in new.items():
            setattr(x, k, v)
        return x
    @property
    def hostname(self):
        h = self.netloc.rpartition("@")[2]
        return h.partition(":")[0].lower() or None
    @property
    def port(self):
        p = self.netloc.rpartition("@")[2].partition(":")[2]
        return int(p) if p else None
    @property
    def username(self):
        return self.netloc.rpartition("@")[0].partition(":")[0] or None
    @property
    def password(self):
        return self.netloc.rpartition("@")[0].partition(":")[2] or None
    def geturl(self):
        return urlunparse(self) if len(self) == 6 else urlunsplit(self)
class ParseResult(_Url):
    _fields = ("scheme", "netloc", "path", "params", "query", "fragment")
    def __init__(self, scheme, netloc, path, params, query, fragment):
        self.scheme, self.netloc, self.path, self.params, self.query, self.fragment = scheme, netloc, path, params, query, fragment
class SplitResult(_Url):
    _fields = ("scheme", "netloc", "path", "query", "fragment")
    def __init__(self, scheme, netloc, path, query, fragment):
        self.scheme, self.netloc, self.path, self.query, self.fragment = scheme, netloc, path, query, fragment
def urlsplit(url, scheme="", allow_fragments=True):
    netloc = query = fragment = ""
    i = url.find(":")
    if i > 0 and url[:i].replace("+", "").replace("-", "").replace(".", "").isalnum() and url[0].isalpha():
        scheme, url = url[:i].lower(), url[i + 1:]
    if url[:2] == "//":
        ends = [e for e in [url.find(c, 2) for c in "/?#"] if e >= 0] + [len(url)]
        netloc, url = url[2:min(ends)], url[min(ends):]
    if allow_fragments:
        url, _, fragment = url.partition("#")
    url, _, query = url.partition("?")
    return SplitResult(scheme, netloc, url, query, fragment)
def urlparse(url, scheme="", allow_fragments=True):
    s = urlsplit(url, scheme, allow_fragments)
    path, params = s.path, ""
    if ";" in path[path.rfind("/") + 1:]:
        i = path.index(";", path.rfind("/") + 1)
        path, params = path[:i], path[i + 1:]
    return ParseResult(s.scheme, s.netloc, path, params, s.query, s.fragment)
def urlunsplit(x):
    scheme, netloc, url, query, fragment = x
    if netloc or url[:2] == "//" or (url and scheme in ("file", "http", "https", "ftp", "ws", "wss", "rtsp", "sftp")):
        url = "//" + netloc + ("/" if url and url[0] != "/" else "") + url
    return (scheme + ":" if scheme else "") + url + ("?" + query if query else "") + ("#" + fragment if fragment else "")
def urlunparse(x):
    scheme, netloc, url, params, query, fragment = x
    return urlunsplit((scheme, netloc, url + ";" + params if params else url, query, fragment))
def urljoin(base, url, allow_fragments=True):
    if not base or not url:
        return url or base
    b, u = urlsplit(base), urlsplit(url)
    if u.scheme and u.scheme != b.scheme:
        return url
    if u.netloc:
        return urlunsplit((b.scheme, u.netloc, u.path, u.query, u.fragment))
    if not u.path:
        return urlunsplit((b.scheme, b.netloc, b.path, u.query or b.query, u.fragment))
    way = (u.path if u.path[0] == "/" else b.path[:b.path.rfind("/") + 1] + u.path if b.path else "/" + u.path).split("/")
    out = []
    for x in way:
        if x == "..":
            if len(out) > 1:
                out.pop()
        elif x != ".":
            out.append(x)
    if way[-1] in (".", ".."):
        out.append("")
    return urlunsplit((b.scheme, b.netloc, "/".join(out) or "/", u.query, u.fragment))
def urldefrag(url):
    a, _, b = url.partition("#")
    return a, b
)py", nullptr},
    {"urllib.error", kPi, R"py(
class URLError(OSError):
    def __init__(self, reason, filename=None):
        super().__init__(reason)
        self.reason = reason
    def __str__(self):
        return "<urlopen error %s>" % self.reason
class HTTPError(URLError):
    def __init__(self, url, code, msg, hdrs, fp):
        super().__init__(msg)
        self.code = self.status = code
        self.msg, self.headers, self.hdrs, self.fp, self.filename, self.url = msg, hdrs, hdrs, fp, url, url
    def __str__(self):
        return "HTTP Error %s: %s" % (self.code, self.msg)
    def __repr__(self):
        return "<HTTPError %s: %r>" % (self.code, self.msg)
    def read(self, n=-1):
        return self.fp.read(n) if self.fp else b""
    def getcode(self):
        return self.code
    def geturl(self):
        return self.url
    def info(self):
        return self.headers
    def close(self):
        if self.fp:
            self.fp.close()
class ContentTooShortError(URLError): pass
)py", nullptr},
    {"urllib.request", kPi, R"py(
import http.client, sys
from urllib.parse import urlsplit, urljoin, quote, unquote, urlparse
from urllib.error import URLError, HTTPError
class Request:
    def __init__(self, url, data=None, headers={}, origin_req_host=None, unverifiable=False, method=None):
        self.full_url, self.data, self.method = url, data, method
        self.headers = {}
        for k, v in headers.items():
            self.add_header(k, v)
        s = urlsplit(url)
        self.type, self.host, self.selector = s.scheme, s.netloc, (s.path or "/") + ("?" + s.query if s.query else "")
    def add_header(self, k, v):
        self.headers[k.capitalize()] = v
    add_unredirected_header = add_header
    def has_header(self, k):
        return k in self.headers
    def get_header(self, k, otherwise=None):
        return self.headers.get(k, otherwise)
    def get_method(self):
        return self.method or ("POST" if self.data is not None else "GET")
    def get_full_url(self):
        return self.full_url
def urlopen(url, data=None, timeout=None, *, cafile=None, capath=None, cadefault=False, context=None):
    q = url if isinstance(url, Request) else Request(url, data)
    if data is not None:
        q.data = data
    if isinstance(q.data, str):
        raise TypeError("POST data should be bytes, an iterable of bytes, or a file object. It cannot be of type str.")
    method, body, to = q.get_method(), q.data, q.full_url
    for again in range(11):
        s = urlsplit(to)
        if s.scheme == "file":
            f = open(unquote(s.path), "rb")
            return f
        if s.scheme not in ("http", "https"):
            raise URLError("unknown url type: " + s.scheme) if s.scheme else ValueError("unknown url type: %r" % to)
        c = (http.client.HTTPSConnection if s.scheme == "https" else http.client.HTTPConnection)(s.netloc.rpartition("@")[2], timeout=timeout)
        h = {"Accept-Encoding": "identity", "User-Agent": "Python-urllib/3.13", "Connection": "close"}
        h.update({k.title() if k != "User-agent" else "User-Agent": v for k, v in q.headers.items()})
        if body is not None and "Content-Type" not in h:
            h["Content-Type"] = "application/x-www-form-urlencoded"
        try:
            c.request(method, (s.path or "/") + ("?" + s.query if s.query else ""), body, h)
        except OSError as e:
            raise URLError(e)
        r = c.getresponse()
        r.url = to
        where = r.headers.get("Location")
        if r.status in (301, 302, 303, 307, 308) and where:
            to = urljoin(to, where)
            r.close()
            if r.status in (301, 302, 303):
                method, body = "GET" if method != "HEAD" else "HEAD", None
            continue
        if not 200 <= r.status < 300:
            raise HTTPError(to, r.status, r.reason, r.headers, r)
        return r
    raise HTTPError(to, 310, "The HTTP server returned a redirect error that would lead to an infinite loop.", None, None)
def urlretrieve(url, filename=None, reporthook=None, data=None):
    with urlopen(url, data) as r:
        name, d = filename or "/tmp/" + (urlsplit(url).path.rpartition("/")[2] or "download"), r.read()
        with open(name, "wb") as f:
            f.write(d)
        return name, r.headers
def pathname2url(p):
    return quote(p)
def url2pathname(p):
    return unquote(p)
class _Opener:
    addheaders = []
    def open(self, url, data=None, timeout=None):
        q = url if isinstance(url, Request) else Request(url, data)
        for k, v in self.addheaders:
            q.add_header(k, v)
        return urlopen(q, data, timeout)
def build_opener(*handlers):
    return _Opener()
def install_opener(opener): pass
)py", nullptr},
    {"http", kPi, R"py(
import _web
class _Status:
    def __init__(self, n, text):
        self.value, self.phrase, self.name, self.description = n, text, text.upper().replace(" ", "_").replace("-", "_").replace("'", ""), ""
    def __int__(self): return self.value
    __index__ = __hash__ = __int__
    def __eq__(self, b): return self.value == (b.value if isinstance(b, _Status) else b)
    def __lt__(self, b): return self.value < int(b)
    def __le__(self, b): return self.value <= int(b)
    def __gt__(self, b): return self.value > int(b)
    def __ge__(self, b): return self.value >= int(b)
    def __str__(self): return str(self.value)
    def __repr__(self): return "<HTTPStatus.%s: %d>" % (self.name, self.value)
    def __format__(self, how): return format(self.value, how)
class _All:
    def __init__(self):
        self._all = {n: _Status(n, w) for n, w in _web.WORDS.items()}
        for s in self._all.values():
            setattr(self, s.name, s)
        self.IM_A_TEAPOT = self._all[418]
    def __call__(self, n):
        if n not in self._all:
            raise ValueError("%r is not a valid HTTPStatus" % n)
        return self._all[n]
    def __iter__(self): return iter(self._all.values())
HTTPStatus = _All()
)py", nullptr},
    {"http.client", kPi, R"py(
import socket, _net, _web
HTTP_PORT, HTTPS_PORT = 80, 443
OK, NOT_FOUND = 200, 404
responses = _web.WORDS
class HTTPException(Exception): pass
class NotConnected(HTTPException): pass
class InvalidURL(HTTPException): pass
class IncompleteRead(HTTPException):
    def __init__(self, partial, expected=None):
        super().__init__(partial)
        self.partial, self.expected = partial, expected
    def __repr__(self): return "IncompleteRead(%d bytes read%s)" % (len(self.partial), ", %d more expected" % self.expected if self.expected is not None else "")
    __str__ = __repr__
class ImproperConnectionState(HTTPException): pass
class CannotSendRequest(ImproperConnectionState): pass
class ResponseNotReady(ImproperConnectionState): pass
class BadStatusLine(HTTPException):
    def __init__(self, line):
        super().__init__(line or repr(line))
        self.line = line
class RemoteDisconnected(ConnectionResetError):
    def __init__(self, *args):
        super().__init__(*args)
class HTTPResponse:
    def __init__(self, sock, method="GET", ends=False):
        self._s, self._k, self._time, self._ends, self._back = sock, sock._k, sock.gettimeout(), ends, None
        first, h = _web.head(self._k, self._time)
        if h is None:
            raise RemoteDisconnected("Remote end closed connection without response")
        w = first.split(None, 2)
        if len(w) < 2 or w[0][:5] != "HTTP/" or not w[1].isdigit():
            raise BadStatusLine(first + "\r\n")
        self.version, self.status, self.reason = 10 if w[0] == "HTTP/1.0" else 11, int(w[1]), w[2].strip() if len(w) > 2 else ""
        self.code, self.headers, self.msg, self.url, self.closed = self.status, h, h, None, False
        self.chunked = "chunked" in (h.get("Transfer-Encoding") or "").lower()
        n = h.get("Content-Length")
        self.length = None if self.chunked or n is None else int(n)
        if method == "HEAD" or self.status in (204, 304) or 100 <= self.status < 200:
            self.length, self.chunked = 0, False
        self._left = 0  # of this chunk
        self.will_close = self.version == 10 or (h.get("Connection") or "").lower() == "close" or (self.length is None and not self.chunked)
    def _need(self, n, how):
        r = _net.get(self._k, n, self._time, how)
        if type(r) is not bytes:
            raise TimeoutError("timed out") if r is None else ConnectionResetError(104, "Connection reset by peer")
        return r
    def _some(self, n, how):  # how 0: what there is, 1: exactly so many (n < 0: all), 2: a line
        if self.closed or self.length == 0:
            return b""
        if self.chunked:
            if not self._left:
                self._left = int(self._need(65536, 2).split(b";")[0].strip() or b"0", 16)
                if not self._left:
                    while self._need(65536, 2) not in (b"\r\n", b"\n", b""):
                        pass
                    self.length = 0
                    return b""
            r = self._need(self._left if n < 0 else min(n, self._left), 0 if how == 1 else how)
            self._left -= len(r)
            if not self._left:
                self._need(65536, 2)
            return r
        most = n if self.length is None else self.length if n < 0 else min(n, self.length)
        r = self._need(most, how)
        if self.length is not None:
            self.length -= len(r)
        return r
    def read(self, n=-1):
        n = -1 if n is None else n
        out, have = [], 0
        while n < 0 or have < n:
            r = self._some(n - have if n >= 0 else -1, 1)
            if not r:
                break
            out.append(r)
            have += len(r)
            if not self.chunked and self.length is None and n < 0:
                break
        if n < 0:
            if self.length and not self.chunked:
                raise IncompleteRead(b"".join(out), self.length)
            self._over()
        return b"".join(out)
    def read1(self, n=-1): return self._some(n if n and n > 0 else 65536, 0)
    def readinto(self, buf):
        r = self.read(len(buf))
        memoryview(buf)[:len(r)] = r
        return len(r)
    def readline(self, n=-1):
        out = b""
        while out[-1:] != b"\n" and (n < 0 or len(out) < n):
            r = self._some(65536 if n < 0 else n - len(out), 2)
            if not r:
                break
            out += r
        return out
    def readlines(self): return list(self)
    def __iter__(self): return self
    def __next__(self):
        r = self.readline()
        if not r:
            raise StopIteration
        return r
    def _over(self):
        if self.will_close and self._ends:
            self._s.close()
    def getheader(self, name, otherwise=None):
        all = self.headers.get_all(name)
        return ", ".join(all) if all else otherwise
    def getheaders(self): return self.headers.items()
    def getcode(self): return self.status
    def geturl(self): return self.url
    def info(self): return self.headers
    def fileno(self): return self._k
    def isclosed(self): return self.closed or self.length == 0
    def readable(self): return True
    def close(self):
        if not self.closed:
            self.closed = True
            if self._back and self.length == 0:  # all has been read: the conversation can go on
                self._back()
            elif self._ends or self.will_close:
                self._s.close()
    def __enter__(self): return self
    def __exit__(self, a, b, c): self.close()
class HTTPConnection:
    default_port = 80
    def __init__(self, host, port=None, timeout=None, source_address=None, blocksize=8192):
        name, _, p = host.partition(":")
        if p and not p.isdigit():
            raise InvalidURL("nonnumeric port: '%s'" % p)
        self.host, self.port, self.timeout, self.sock, self._method, self._out, self.auto_open = name, port or (int(p) if p else self.default_port), timeout, None, None, None, 1
    def connect(self): self.sock = socket.create_connection((self.host, self.port), self.timeout)
    def set_debuglevel(self, n): pass
    def set_tunnel(self, *args, **named): pass
    def putrequest(self, method, url, skip_host=False, skip_accept_encoding=False):
        self._method, self._out = method, ["%s %s HTTP/1.1" % (method, url or "/")]
        if not skip_host:
            self.putheader("Host", self.host if self.port == self.default_port else "%s:%d" % (self.host, self.port))
        if not skip_accept_encoding:
            self.putheader("Accept-Encoding", "identity")
    def putheader(self, name, *values): self._out.append("%s: %s" % (name, "\r\n\t".join([v.decode() if isinstance(v, bytes) else str(v) for v in values])))
    def endheaders(self, body=None, *, encode_chunked=False):
        out, self._out = "\r\n".join(self._out) + "\r\n\r\n", None
        self.send(out.encode("latin-1") + (body if isinstance(body, bytes) else b""))
        if body is not None and not isinstance(body, bytes):
            self.send(body)
    def send(self, data):
        if self.sock is None:
            self.connect()
        if hasattr(data, "read"):
            data = data.read()
        if isinstance(data, str):
            data = data.encode("latin-1")
        for x in ([data] if isinstance(data, (bytes, bytearray, memoryview)) else data):
            self.sock.sendall(x)
    def request(self, method, url, body=None, headers={}, *, encode_chunked=False):
        names = [k.lower() for k in headers]
        if isinstance(body, str):
            body = body.encode("latin-1")
        elif hasattr(body, "read"):
            body = body.read()
            body = body.encode() if isinstance(body, str) else body
        self.putrequest(method, url, "host" in names, "accept-encoding" in names)
        if "content-length" not in names and (body is not None or method in ("POST", "PUT", "PATCH")):
            self.putheader("Content-Length", str(len(body) if body is not None else 0))
        for k, v in headers.items():
            self.putheader(k, v)
        self.endheaders(body)
    def getresponse(self):
        if self.sock is None or self._method is None:
            raise ResponseNotReady("Idle" if self.sock is None else "Request-sent")
        r = HTTPResponse(self.sock, self._method)
        self._method = None
        if r.will_close:
            self.sock, r._ends = None, True
        return r
    def close(self):
        s, self.sock = self.sock, None
        if s:
            s.close()
class HTTPSConnection(HTTPConnection):
    default_port = 443
    def __init__(self, host, port=None, *, timeout=None, source_address=None, context=None, blocksize=8192, **more):
        super().__init__(host, port, timeout, source_address, blocksize)
)py", nullptr},
    {"requests.exceptions", kPi, R"py(
class RequestException(OSError):
    def __init__(self, *args, response=None, request=None):
        super().__init__(*args)
        self.response, self.request = response, request
class HTTPError(RequestException): pass
class ConnectionError(RequestException): pass
class ProxyError(ConnectionError): pass
class SSLError(ConnectionError): pass
class Timeout(RequestException): pass
class ConnectTimeout(ConnectionError, Timeout): pass
class ReadTimeout(Timeout): pass
class URLRequired(RequestException): pass
class TooManyRedirects(RequestException): pass
class InvalidURL(RequestException, ValueError): pass
class MissingSchema(RequestException, ValueError): pass
class InvalidSchema(RequestException, ValueError): pass
class InvalidJSONError(RequestException): pass
class JSONDecodeError(InvalidJSONError, ValueError): pass
class ChunkedEncodingError(RequestException): pass
class ContentDecodingError(RequestException): pass
)py", nullptr},
    {"requests.adapters", kPi, R"py(
class HTTPAdapter:
    def __init__(self, *args, **named): pass
)py", nullptr},
    {"requests.auth", kPi, R"py(
class HTTPBasicAuth:
    def __init__(self, username, password): self.username, self.password = username, password
HTTPDigestAuth = HTTPBasicAuth
)py", nullptr},
    {"requests.structures", kPi, R"py(
import _web
def CaseInsensitiveDict(all=None, **more):
    h = _web.Headers(all, True)
    h.update(more)
    return h
)py", nullptr},
    {"requests", kPi, R"py(
import http.client, socket, time, datetime, json as _json, _web, _net
from urllib.parse import urlsplit, urlunsplit, urlencode, urljoin, quote
from requests import exceptions, adapters, auth as auth_, structures
from requests.exceptions import *
auth, __version__ = auth_, "2.32.5"
class _Codes:
    def __init__(self):
        for n, w in _web.WORDS.items():
            w = w.lower().replace(" ", "_").replace("-", "_").replace("'", "")
            setattr(self, w, n)
            setattr(self, w.upper(), n)
    def __getitem__(self, k): return getattr(self, k)
codes = _Codes()
class PreparedRequest:
    def __init__(self, method, url, headers, body): self.method, self.url, self.headers, self.body = method, url, headers, body
    def __repr__(self): return "<PreparedRequest [%s]>" % self.method
class Response:
    def __init__(self, r, url, request, took):
        self.raw, self.url, self.request, self.elapsed, self.history = r, url, request, datetime.timedelta(seconds=took), []
        self.status_code, self.reason, self.headers = r.status, r.reason, structures.CaseInsensitiveDict(r.headers.items())
        self._all, self.cookies = None, {}
        for x in r.headers.get_all("Set-Cookie") or []:
            k, _, v = x.partition(";")[0].partition("=")
            self.cookies[k.strip()] = v.strip()
        kind, given = r.headers.get_content_type(), r.headers.get_content_charset()
        self.encoding = given or ("utf-8" if kind == "application/json" else "ISO-8859-1" if kind[:5] == "text/" and "Content-Type" in r.headers else None)
        self.apparent_encoding, self._packed = "utf-8", (r.headers.get("Content-Encoding") or "").strip().lower() in ("gzip", "x-gzip", "deflate")
    def __repr__(self): return "<Response [%d]>" % self.status_code
    def __bool__(self): return self.ok
    @property
    def ok(self): return self.status_code < 400
    @property
    def is_redirect(self): return "location" in self.headers and self.status_code in (301, 302, 303, 307, 308)
    @property
    def content(self):
        if self._all is None:
            try:
                self._all = self.raw.read()
            except TimeoutError:
                raise ConnectionError("HTTPConnectionPool: Read timed out.", request=self.request)
            except http.client.IncompleteRead as e:
                raise ChunkedEncodingError("(%r, %r)" % ("Connection broken: %r" % e, e), request=self.request)
            self.raw.close()
            if self._packed and self._all:  # (it comes compressed, and nobody notices)
                import zlib
                try:
                    self._all = zlib.decompress(self._all, 47)
                except zlib.error as e:
                    raise ContentDecodingError("('Received response with content-encoding: %s, but failed to decode it.', %r)" % (self.headers["Content-Encoding"], e), request=self.request)
        return self._all
    @property
    def text(self): return self.content.decode(self.encoding or "utf-8", "replace")
    def json(self, **more):
        try:
            return _json.loads(self.content.decode("utf-8"))
        except ValueError as e:
            raise JSONDecodeError(str(e), request=self.request)
    def raise_for_status(self):
        n = self.status_code
        if n >= 400:
            raise HTTPError("%d %s Error: %s for url: %s" % (n, "Client" if n < 500 else "Server", self.reason, self.url), response=self, request=self.request)
    def iter_content(self, chunk_size=1, decode_unicode=False):
        if self._all is not None or (self._packed and self.content is not None):
            for i in range(0, len(self._all), chunk_size or len(self._all) or 1):
                yield self._all[i:i + (chunk_size or len(self._all))]
            return
        while True:
            r = self.raw.read1() if chunk_size is None else self.raw.read(chunk_size)
            if not r:
                return
            yield r
    def iter_lines(self, chunk_size=512, decode_unicode=False, delimiter=None):
        if self._all is not None or self._packed:
            for line in self.content.splitlines():
                yield line.decode(self.encoding or "utf-8") if decode_unicode else line
            return
        while True:
            line = self.raw.readline()
            if not line:
                return
            line = line.rstrip(b"\r\n")
            yield line.decode(self.encoding or "utf-8") if decode_unicode else line
    def __iter__(self): return self.iter_content(128)
    def close(self): self.raw.close()
    def __enter__(self): return self
    def __exit__(self, a, b, c): self.close()
def _parts(data, files):  # multipart/form-data
    import random
    mark, out = "".join(["%08x" % random.getrandbits(32) for i in range(4)]), []
    def add(top, body): out.append(("--%s\r\nContent-Disposition: form-data; %s\r\n\r\n" % (mark, top)).encode() + body + b"\r\n")
    for k, v in (data.items() if hasattr(data, "items") else data or []):
        add('name="%s"' % k, str(v).encode())
    for k, f in (files.items() if hasattr(files, "items") else files):
        name, kind = None, None
        if isinstance(f, (tuple, list)):
            name, kind, f = f[0], f[2] if len(f) > 2 else None, f[1]
        if name is None:
            name = str(getattr(f, "name", k)).rpartition("/")[2]
        body = f.read() if hasattr(f, "read") else f
        add('name="%s"; filename="%s"' % (k, name) + ("\r\nContent-Type: " + kind if kind else ""), body.encode() if isinstance(body, str) else bytes(body))
    return b"".join(out) + ("--%s--\r\n" % mark).encode(), "multipart/form-data; boundary=" + mark
class Session:
    def __init__(self):
        self.headers = structures.CaseInsensitiveDict({"User-Agent": "python-requests/2.32.5", "Accept-Encoding": "gzip, deflate", "Accept": "*/*", "Connection": "keep-alive"})
        self.auth, self.params, self.cookies, self.verify, self.proxies, self.max_redirects, self.trust_env = None, {}, {}, True, {}, 30, True
        self._kept = {}  # conversations that can go on, by whom they are with
    def __enter__(self): return self
    def __exit__(self, a, b, c): self.close()
    def close(self):
        for c in list(self._kept.values()): c.close()
        self._kept = {}
    def mount(self, prefix, adapter): pass
    def request(self, method, url, params=None, data=None, headers=None, cookies=None, files=None, auth=None, timeout=None, allow_redirects=True, proxies=None, hooks=None, stream=None, verify=None, cert=None, json=None):
        method, history = method.upper(), []
        s = urlsplit(url)
        if not s.scheme or "://" not in url:
            raise MissingSchema("Invalid URL %r: No scheme supplied. Perhaps you meant https://%s?" % (url, url))
        if s.scheme not in ("http", "https"):
            raise InvalidSchema("No connection adapters were found for %r" % url)
        if not s.netloc:
            raise InvalidURL("Invalid URL %r: No host supplied" % url)
        more = []
        for p in (self.params, params):
            if isinstance(p, (str, bytes)):
                more.append(p.decode() if isinstance(p, bytes) else p)
            elif p:
                more.append(urlencode({k: v for k, v in p.items() if v is not None} if hasattr(p, "items") else p, True))
        query = "&".join([x for x in [s.query] + more if x])
        url = urlunsplit((s.scheme, s.netloc, quote(s.path or "/", "/%:@!$&'()*+,;=~"), quote(query, "/%:@!$&'()*+,;=~?"), s.fragment))
        h = self.headers.copy()
        h.update({k: v for k, v in (headers or {}).items() if v is not None})
        body, kind = data, None
        if files:
            body, kind = _parts(data, files)
        elif json is not None and not data:
            body, kind = _json.dumps(json).encode(), "application/json"
        elif isinstance(data, dict) or (isinstance(data, (list, tuple)) and data):
            body, kind = urlencode(data, True).encode(), "application/x-www-form-urlencoded"
        elif isinstance(data, str):
            body = data.encode()
        elif hasattr(data, "read"):
            body = data.read()
        elif not data:
            body = None
        if kind and "Content-Type" not in h:
            h["Content-Type"] = kind
        jar = dict(self.cookies)
        jar.update(cookies or {})
        who = auth or self.auth or ((s.username, s.password or "") if s.username else None)
        if who:
            import base64
            a, b = (who.username, who.password) if hasattr(who, "username") else who
            h["Authorization"] = "Basic " + base64.b64encode(("%s:%s" % (a, b)).encode()).decode()
        t = timeout if isinstance(timeout, (tuple, list)) else (timeout, timeout)
        while True:
            s = urlsplit(url)
            if jar:
                h["Cookie"] = "; ".join(["%s=%s" % x for x in jar.items()])
            q = PreparedRequest(method, url, h.copy(), body)
            way = s.path + ("?" + s.query if s.query else "")
            where = s.scheme, s.netloc.rpartition("@")[2]
            c = self._kept.pop(where, None) if self._kept else None
            if c and (_net.over(c.sock._k) or _net.waits(c.sock._k)):  # the other side has hung up
                c.close()
                c = None
            goes_on = c is not None
            if not goes_on:
                c = (http.client.HTTPSConnection if s.scheme == "https" else http.client.HTTPConnection)(where[1], timeout=t[0])
            pool = "HTTP%sConnectionPool(host=%r, port=%s): " % ("S" if s.scheme == "https" else "", c.host, c.port)
            began = time.monotonic()
            try:
                if not goes_on:
                    c.connect()
            except TimeoutError:
                raise ConnectTimeout(pool + "Max retries exceeded with url: %s (Caused by ConnectTimeoutError(<urllib3.connection.HTTPConnection object at 0x7f9c1b50>, 'Connection to %s timed out. (connect timeout=%s)'))" % (way, c.host, t[0]), request=q)
            except socket.gaierror as e:
                raise ConnectionError(pool + "Max retries exceeded with url: %s (Caused by NameResolutionError(\"<urllib3.connection.HTTPConnection object at 0x7f9c1b50>: Failed to resolve '%s' (%s)\"))" % (way, c.host, e), request=q)
            except OSError as e:
                raise ConnectionError(pool + "Max retries exceeded with url: %s (Caused by NewConnectionError('<urllib3.connection.HTTPConnection object at 0x7f9c1b50>: Failed to establish a new connection: %s'))" % (way, e), request=q)
            c.sock.settimeout(t[1])
            try:
                c.request(method, way, body, dict(h.items()))
                r = c.getresponse()
            except TimeoutError:
                c.close()
                raise ReadTimeout(pool + "Read timed out. (read timeout=%s)" % t[1], request=q)
            except (http.client.HTTPException, OSError) as e:
                c.close()
                raise ConnectionError("('Connection aborted.', %r)" % e, request=q)
            r._ends = True
            if self._kept is not None and not r.will_close:
                r._back = lambda c=c, where=where: self._kept.update({where: c})
            a = Response(r, url, q, time.monotonic() - began)
            jar.update(a.cookies)
            self.cookies.update(a.cookies)
            if not (allow_redirects and a.is_redirect):
                break
            history.append(a)
            a.close()
            if len(history) > self.max_redirects:
                raise TooManyRedirects("Exceeded %d redirects." % self.max_redirects, request=q)
            url = urljoin(url, a.headers["location"])
            if a.status_code == 303 or (a.status_code in (301, 302) and method == "POST"):
                method, body = "GET" if method != "HEAD" else method, None
                h.pop("Content-Type")
        a.history = history
        if not stream:
            a.content
        return a
    def get(self, url, **more): return self.request("GET", url, **more)
    def options(self, url, **more): return self.request("OPTIONS", url, **more)
    def head(self, url, **more):
        more.setdefault("allow_redirects", False)
        return self.request("HEAD", url, **more)
    def post(self, url, data=None, json=None, **more): return self.request("POST", url, data=data, json=json, **more)
    def put(self, url, data=None, **more): return self.request("PUT", url, data=data, **more)
    def patch(self, url, data=None, **more): return self.request("PATCH", url, data=data, **more)
    def delete(self, url, **more): return self.request("DELETE", url, **more)
session = Session
def _once():
    s = Session()
    s._kept = None
    return s
def request(method, url, **more): return _once().request(method, url, **more)
def get(url, params=None, **more): return _once().request("GET", url, params=params, **more)
def options(url, **more): return _once().options(url, **more)
def head(url, **more): return _once().head(url, **more)
def post(url, data=None, json=None, **more): return _once().post(url, data, json, **more)
def put(url, data=None, **more): return _once().put(url, data, **more)
def patch(url, data=None, **more): return _once().patch(url, data, **more)
def delete(url, **more): return _once().delete(url, **more)
)py", nullptr},
    {"socketserver", kPi, R"py(
import socket, threading, select, sys, traceback, time
class BaseServer:
    timeout = None
    def __init__(self, server_address, RequestHandlerClass):
        self.server_address, self.RequestHandlerClass = server_address, RequestHandlerClass
        self._stop, self._idle = False, threading.Event()
        self._idle.set()
    def server_activate(self): pass
    def serve_forever(self, poll_interval=0.5):
        self._idle.clear()
        try:
            while not self._stop:
                if select.select([self], [], [], poll_interval)[0] and not self._stop:
                    self._handle_request_noblock()
                self.service_actions()
        finally:
            self._stop = False
            self._idle.set()
    def shutdown(self):
        self._stop = True
        self._idle.wait()
    def service_actions(self): pass
    def handle_request(self):
        if select.select([self], [], [], self.timeout)[0]:
            return self._handle_request_noblock()
        return self.handle_timeout()
    def _handle_request_noblock(self):
        try:
            request, client_address = self.get_request()
        except OSError:
            return
        if self.verify_request(request, client_address):
            try:
                self.process_request(request, client_address)
            except Exception:
                self.handle_error(request, client_address)
                self.shutdown_request(request)
        else:
            self.shutdown_request(request)
    def handle_timeout(self): pass
    def verify_request(self, request, client_address): return True
    def process_request(self, request, client_address):
        self.finish_request(request, client_address)
        self.shutdown_request(request)
    def server_close(self): pass
    def finish_request(self, request, client_address): self.RequestHandlerClass(request, client_address, self)
    def shutdown_request(self, request): self.close_request(request)
    def close_request(self, request): pass
    def handle_error(self, request, client_address):
        print("-" * 40, file=sys.stderr)
        print("Exception occurred during processing of request from", client_address, file=sys.stderr)
        traceback.print_exc()
        print("-" * 40, file=sys.stderr)
    def __enter__(self): return self
    def __exit__(self, a, b, c): self.server_close()
class TCPServer(BaseServer):
    address_family, socket_type, request_queue_size, allow_reuse_address, allow_reuse_port = 2, 1, 5, False, False
    def __init__(self, server_address, RequestHandlerClass, bind_and_activate=True):
        super().__init__(server_address, RequestHandlerClass)
        self.socket = socket.socket(self.address_family, self.socket_type)
        if bind_and_activate:
            try:
                self.server_bind()
                self.server_activate()
            except BaseException:
                self.server_close()
                raise
    def server_bind(self):
        self.socket.bind(self.server_address)
        self.server_address = self.socket.getsockname()
    def server_activate(self): self.socket.listen(self.request_queue_size)
    def server_close(self): self.socket.close()
    def fileno(self): return self.socket.fileno()
    def get_request(self): return self.socket.accept()
    def shutdown_request(self, request):
        try:
            request.shutdown(1)
        except OSError:
            pass
        self.close_request(request)
    def close_request(self, request): request.close()
class UDPServer(TCPServer):
    socket_type, max_packet_size = 2, 8192
    def get_request(self):
        data, who = self.socket.recvfrom(self.max_packet_size)
        return (data, self.socket), who
    def server_activate(self): pass
    def shutdown_request(self, request): self.close_request(request)
    def close_request(self, request): pass
class ThreadingMixIn:
    daemon_threads, block_on_close = False, True
    def process_request_thread(self, request, client_address):
        try:
            self.finish_request(request, client_address)
        except Exception:
            self.handle_error(request, client_address)
        finally:
            self.shutdown_request(request)
    def process_request(self, request, client_address):
        threading.Thread(target=self.process_request_thread, args=(request, client_address), daemon=self.daemon_threads).start()
class ThreadingTCPServer(ThreadingMixIn, TCPServer): pass
class ThreadingUDPServer(ThreadingMixIn, UDPServer): pass
class BaseRequestHandler:
    def __init__(self, request, client_address, server):
        self.request, self.client_address, self.server = request, client_address, server
        self.setup()
        try:
            self.handle()
        finally:
            self.finish()
    def setup(self): pass
    def handle(self): pass
    def finish(self): pass
class StreamRequestHandler(BaseRequestHandler):
    rbufsize, wbufsize, timeout, disable_nagle_algorithm = -1, 0, None, False
    def setup(self):
        self.connection = self.request
        if self.timeout is not None:
            self.connection.settimeout(self.timeout)
        self.rfile, self.wfile = self.connection.makefile("rb"), self.connection.makefile("wb", self.wbufsize)
    def finish(self):
        if not self.wfile.closed:
            try:
                self.wfile.flush()
            except OSError:
                pass
        self.wfile.close()
        self.rfile.close()
class DatagramRequestHandler(BaseRequestHandler):
    def setup(self):
        from io import BytesIO
        self.packet, self.socket = self.request
        self.rfile, self.wfile = BytesIO(self.packet), BytesIO()
    def finish(self): self.socket.sendto(self.wfile.getvalue(), self.client_address)
)py", nullptr},
    {"http.server", kPi, R"py(
import socketserver, socket, sys, time, os, _web, _net, html, mimetypes
from http import HTTPStatus
from urllib.parse import unquote
DEFAULT_ERROR_MESSAGE = """<!DOCTYPE HTML>
<html lang="en">
    <head>
        <meta charset="utf-8">
        <title>Error response</title>
    </head>
    <body>
        <h1>Error response</h1>
        <p>Error code: %(code)d</p>
        <p>Message: %(message)s.</p>
        <p>Error code explanation: %(code)s - %(explain)s.</p>
    </body>
</html>
"""
class HTTPServer(socketserver.TCPServer):
    allow_reuse_address = True
    def server_bind(self):
        super().server_bind()
        self.server_name, self.server_port = socket.getfqdn(self.server_address[0]), self.server_address[1]
class ThreadingHTTPServer(socketserver.ThreadingMixIn, HTTPServer):
    daemon_threads = True
class BaseHTTPRequestHandler(socketserver.StreamRequestHandler):
    sys_version, server_version, protocol_version, default_request_version = "Python/3.13.5", "BaseHTTP/0.6", "HTTP/1.0", "HTTP/0.9"
    error_message_format, error_content_type = DEFAULT_ERROR_MESSAGE, "text/html;charset=utf-8"
    responses = {n: (w, w) for n, w in _web.WORDS.items()}
    def handle(self):
        self.close_connection = True
        self.handle_one_request()
        while not self.close_connection:
            self.handle_one_request()
    def handle_one_request(self):
        try:
            self.requestline, self.headers = _web.head(self.connection._k, self.connection.gettimeout())
        except TimeoutError as e:
            self.log_error("Request timed out: %r", e)
            self.close_connection = True
            return
        if self.headers is None:
            self.close_connection = True
            return
        w = self.requestline.split()
        self.command, self.path, self.request_version, self._headers_buffer = None, "", "HTTP/0.9", []
        if len(w) != 3 or w[2][:5] != "HTTP/":
            self.close_connection = True
            return self.send_error(400, "Bad request syntax (%r)" % self.requestline)
        self.command, self.path, self.request_version = w
        c = (self.headers.get("Connection") or "").lower()
        self.close_connection = c == "close" or not (self.protocol_version >= "HTTP/1.1" and (w[2] >= "HTTP/1.1" or c == "keep-alive"))
        do = getattr(self, "do_" + self.command, None)
        if do is None:
            return self.send_error(501, "Unsupported method (%r)" % self.command)
        do()
        self.wfile.flush()
    def send_error(self, code, message=None, explain=None):
        code, word = int(code), _web.WORDS.get(int(code), "???")
        message = word if message is None else message
        self.log_error("code %d, message %s", code, message)
        self.send_response(code, message)
        self.send_header("Connection", "close")
        body = None
        if code >= 200 and code not in (204, 205, 304):
            body = (self.error_message_format % {"code": code, "message": html.escape(message, False), "explain": html.escape(explain or word, False)}).encode()
            self.send_header("Content-Type", self.error_content_type)
            self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        if self.command != "HEAD" and body:
            self.wfile.write(body)
    def send_response(self, code, message=None):
        self.log_request(code)
        self.send_response_only(code, message)
        self.send_header("Server", self.version_string())
        self.send_header("Date", self.date_time_string())
    def send_response_only(self, code, message=None):
        self._headers_buffer = [("%s %d %s\r\n" % (self.protocol_version, int(code), _web.WORDS.get(int(code), "") if message is None else message)).encode("latin-1")]
    def send_header(self, name, value):
        self._headers_buffer.append(("%s: %s\r\n" % (name, value)).encode("latin-1"))
        if name.lower() == "connection":
            self.close_connection = value.lower() == "close" or (self.close_connection and value.lower() != "keep-alive")
    def end_headers(self):
        self._headers_buffer.append(b"\r\n")
        self.flush_headers()
    def flush_headers(self):
        self.wfile.write(b"".join(self._headers_buffer))
        self._headers_buffer = []
    def log_request(self, code="-", size="-"): self.log_message('"%s" %s %s', self.requestline, str(int(code) if code != "-" else code), str(size))
    def log_error(self, format, *args): self.log_message(format, *args)
    def log_message(self, format, *args): print("%s - - [%s] %s" % (self.address_string(), self.log_date_time_string(), format % args), file=sys.stderr)
    def version_string(self): return self.server_version + " " + self.sys_version
    def date_time_string(self, timestamp=None): return _web.date(timestamp)
    def log_date_time_string(self): return time.strftime("%d/%b/%Y %H:%M:%S")
    def address_string(self): return self.client_address[0]
class SimpleHTTPRequestHandler(BaseHTTPRequestHandler):
    server_version, extensions_map = "SimpleHTTP/0.6", {}
    def __init__(self, *args, directory=None, **named):
        self.directory = directory or os.getcwd()
        super().__init__(*args, **named)
    def do_GET(self):
        f = self.send_head()
        if f:
            self.wfile.write(f)
    def do_HEAD(self): self.send_head()
    def translate_path(self, path): return os.path.join(self.directory, *[x for x in unquote(path.split("?")[0].split("#")[0]).split("/") if x not in ("", ".", "..")])
    def guess_type(self, path): return self.extensions_map.get(os.path.splitext(path)[1].lower()) or mimetypes.guess_type(path)[0] or "application/octet-stream"
    def send_head(self):
        path = self.translate_path(self.path)
        if os.path.isdir(path):
            if self.path.split("?")[0][-1:] != "/":
                self.send_response(301)
                self.send_header("Location", self.path + "/")
                self.send_header("Content-Length", "0")
                self.end_headers()
                return None
            for name in ("index.html", "index.htm"):
                if os.path.isfile(os.path.join(path, name)):
                    path = os.path.join(path, name)
                    break
            else:
                return self.list_directory(path)
        try:
            with open(path, "rb") as f:
                body = f.read()
        except OSError:
            self.send_error(404, "File not found")
            return None
        return self._with(body, self.guess_type(path))
    def _with(self, body, kind):
        self.send_response(200)
        self.send_header("Content-type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        return body
    def list_directory(self, path):
        title = "Directory listing for " + html.escape(unquote(self.path), False)
        rows = ["<li><a href=\"%s\">%s</a></li>" % (n, n) for n in [x + ("/" if os.path.isdir(os.path.join(path, x)) else "") for x in sorted(os.listdir(path))]]
        return self._with(("<!DOCTYPE HTML>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n<title>%s</title>\n</head>\n<body>\n<h1>%s</h1>\n<hr>\n<ul>\n%s\n</ul>\n<hr>\n</body>\n</html>\n" % (title, title, "\n".join(rows))).encode(), "text/html; charset=utf-8")
def test(HandlerClass=BaseHTTPRequestHandler, ServerClass=ThreadingHTTPServer, protocol="HTTP/1.0", port=8000, bind=None):
    with ServerClass((bind or "", port), HandlerClass) as s:
        print("Serving HTTP on 0.0.0.0 port %d (http://0.0.0.0:%d/) ..." % (port, port))
        s.serve_forever()
)py", nullptr},
    {"http.cookies", kPi, R"py(
class Morsel:
    def __init__(self, key, value):
        self.key, self.value, self.coded_value, self._more = key, value, value, {}
    def __setitem__(self, k, v): self._more[k.lower()] = v
    def __getitem__(self, k): return self._more.get(k.lower(), "")
    def OutputString(self): return "; ".join(["%s=%s" % (self.key, self.coded_value)] + [k.title() if v is True else "%s=%s" % (k.title() if k != "max-age" else "Max-Age", v) for k, v in self._more.items() if v not in ("", False)])
class CookieError(Exception): pass
class SimpleCookie:
    def __init__(self, input=None):
        self._all = {}
        if input: self.load(input)
    def load(self, s):
        for x in s.split(";"):
            k, eq, v = x.strip().partition("=")
            if eq: self._all[k] = Morsel(k, v.strip('"'))
    def __setitem__(self, k, v): self._all[k] = Morsel(k, str(v))
    def __getitem__(self, k): return self._all[k]
    def __contains__(self, k): return k in self._all
    def __iter__(self): return iter(self._all)
    def __len__(self): return len(self._all)
    def get(self, k, otherwise=None): return self._all.get(k, otherwise)
    def items(self): return self._all.items()
    def values(self): return self._all.values()
    def output(self, attrs=None, header="Set-Cookie:", sep="\r\n"): return sep.join([header + " " + m.OutputString() for m in self._all.values()])
)py", nullptr},
    {"selectors", kPi, R"py(
import select, _net
from collections import namedtuple
EVENT_READ, EVENT_WRITE = 1, 2
SelectorKey = namedtuple("SelectorKey", ["fileobj", "fd", "events", "data"])
class DefaultSelector:
    def __init__(self): self._all = []
    def __enter__(self): return self
    def __exit__(self, a, b, c): self.close()
    def _find(self, x):
        for k in self._all:
            if k.fileobj is x or k.fd == x: return k
    def register(self, fileobj, events, data=None):
        if events not in (1, 2, 3): raise ValueError("Invalid events: %r" % events)
        if self._find(fileobj): raise KeyError("%r is already registered" % fileobj)
        k = SelectorKey(fileobj, fileobj if type(fileobj) is int else fileobj.fileno(), events, data)
        self._all.append(k)
        return k
    def unregister(self, fileobj):
        k = self._find(fileobj)
        if not k: raise KeyError("%r is not registered" % fileobj)
        self._all.remove(k)
        return k
    def modify(self, fileobj, events, data=None):
        self.unregister(fileobj)
        return self.register(fileobj, events, data)
    def select(self, timeout=None):
        all, p = list(self._all), select.poll()
        for k in all:
            p.register(k.fileobj, (1 if k.events & 1 else 0) | (4 if k.events & 2 else 0))
        got = {fd: m for fd, m in p.poll(None if timeout is None else max(timeout, 0) * 1000)}
        out = []
        for k in all:
            m = got.get(k.fd, got.get(k.fileobj, 0) if type(k.fd) is int and k.fd < 0 else 0)
            m = ((1 if m & ~4 else 0) | (2 if m & ~1 else 0)) & k.events
            if m: out.append((k, m))
        return out
    def get_key(self, fileobj):
        k = self._find(fileobj)
        if not k: raise KeyError("%r is not registered" % fileobj)
        return k
    def get_map(self): return {k.fd: k for k in self._all}
    def close(self): self._all = []
BaseSelector = SelectSelector = PollSelector = EpollSelector = DefaultSelector
)py", nullptr},
    {"ipaddress", kPi, R"py(
class AddressValueError(ValueError): pass
class NetmaskValueError(ValueError): pass
def _number(s):
    p = s.split(".")
    if len(p) != 4: raise AddressValueError("Expected 4 octets in %r" % s)
    n = 0
    for x in p:
        if not x.isdigit(): raise AddressValueError("Only decimal digits permitted in %r in %r" % (x, s))
        if len(x) > 1 and x[0] == "0": raise AddressValueError("Leading zeros are not permitted in %r in %r" % (x, s))
        if int(x) > 255: raise AddressValueError("Octet %s (> 255) not permitted in %r" % (x, s))
        n = n << 8 | int(x)
    return n
class IPv4Address:
    version, max_prefixlen = 4, 32
    def __init__(self, a): self._n = a if type(a) is int else int.from_bytes(a, "big") if isinstance(a, bytes) else a._n if isinstance(a, IPv4Address) else _number(a)
    def __str__(self): return ".".join([str(self._n >> k & 255) for k in (24, 16, 8, 0)])
    def __repr__(self): return "IPv4Address(%r)" % str(self)
    def __int__(self): return self._n
    def __hash__(self): return self._n
    def __eq__(self, b): return isinstance(b, IPv4Address) and self._n == b._n
    def __lt__(self, b): return self._n < b._n
    def __le__(self, b): return self._n <= b._n
    def __gt__(self, b): return self._n > b._n
    def __ge__(self, b): return self._n >= b._n
    def __add__(self, k): return IPv4Address(self._n + k)
    def __sub__(self, k): return IPv4Address(self._n - k)
    def _in(self, *nets): return any([self in ip_network(n) for n in nets])
    @property
    def packed(self): return self._n.to_bytes(4, "big")
    @property
    def is_private(self): return self._in("0.0.0.0/8", "10.0.0.0/8", "127.0.0.0/8", "169.254.0.0/16", "172.16.0.0/12", "192.168.0.0/16", "192.0.2.0/24", "198.18.0.0/15", "198.51.100.0/24", "203.0.113.0/24", "240.0.0.0/4")
    @property
    def is_global(self): return not self.is_private and not self._in("100.64.0.0/10")
    @property
    def is_loopback(self): return self._n >> 24 == 127
    @property
    def is_multicast(self): return self._n >> 28 == 14
    @property
    def is_link_local(self): return self._in("169.254.0.0/16")
    @property
    def is_unspecified(self): return self._n == 0
    @property
    def is_reserved(self): return self._n >> 28 == 15
class IPv4Network:
    version = 4
    def __init__(self, a, strict=True):
        a, _, bits = str(a).partition("/")
        n = _number(a)
        if "." in bits:
            m = _number(bits)
            bits = bin(m).count("1")
        self.prefixlen = int(bits) if bits != "" else 32
        if not 0 <= self.prefixlen <= 32: raise NetmaskValueError("%r is not a valid netmask" % bits)
        mask = (1 << 32) - (1 << 32 - self.prefixlen)
        if n & ~mask and strict: raise ValueError("%s/%s has host bits set" % (a, self.prefixlen))
        self.network_address, self.netmask, self.hostmask = IPv4Address(n & mask), IPv4Address(mask), IPv4Address((1 << 32) - 1 - mask)
        self.num_addresses, self.broadcast_address = 1 << 32 - self.prefixlen, IPv4Address(n & mask | (1 << 32) - 1 - mask)
    @property
    def with_prefixlen(self): return str(self)
    @property
    def is_private(self): return self.network_address.is_private and self.broadcast_address.is_private
    def __str__(self): return "%s/%d" % (self.network_address, self.prefixlen)
    def __repr__(self): return "IPv4Network(%r)" % str(self)
    def __eq__(self, b): return isinstance(b, IPv4Network) and str(self) == str(b)
    def __contains__(self, a): return self.network_address._n <= a._n <= self.broadcast_address._n
    def __iter__(self):
        for k in range(self.num_addresses): yield self.network_address + k
    def __getitem__(self, k): return self.network_address + k if k >= 0 else self.broadcast_address + (k + 1)
    def hosts(self):
        if self.prefixlen >= 31: return iter(self)
        return (self.network_address + k for k in range(1, self.num_addresses - 1))
    def overlaps(self, b): return self.network_address in b or b.network_address in self
    def subnets(self, prefixlen_diff=1, new_prefix=None):
        p = new_prefix or self.prefixlen + prefixlen_diff
        for k in range(1 << p - self.prefixlen): yield IPv4Network("%s/%d" % (self.network_address + (k << 32 - p), p))
class IPv4Interface(IPv4Address):
    def __init__(self, a):
        a, _, bits = str(a).partition("/")
        super().__init__(a)
        self.ip, self.network = IPv4Address(a), IPv4Network("%s/%s" % (a, bits or 32), False)
        self.netmask = self.network.netmask
    def __str__(self): return "%s/%d" % (self.ip, self.network.prefixlen)
    def __repr__(self): return "IPv4Interface(%r)" % str(self)
def ip_address(a):
    try: return IPv4Address(a)
    except AddressValueError: raise ValueError("%r does not appear to be an IPv4 or IPv6 address" % a)
def ip_network(a, strict=True):
    try: return IPv4Network(a, strict)
    except AddressValueError: raise ValueError("%r does not appear to be an IPv4 or IPv6 network" % a)
def ip_interface(a): return IPv4Interface(a)
)py", nullptr},
    {"ntplib", kPi, R"py(
import socket, struct, time
class NTPException(Exception): pass
_from = 2208988800
def system_to_ntp_time(t): return t + _from
def ntp_to_system_time(t): return t - _from
def leap_to_text(n): return ["no warning", "last minute of the day has 61 seconds", "last minute of the day has 59 seconds", "unknown (clock unsynchronized)"][n]
def stratum_to_text(n): return "unspecified or invalid" if n == 0 else "primary reference (%s)" % n if n == 1 else "secondary reference (%s)" % n
def ref_id_to_text(n, stratum=2): return socket.inet_ntoa(struct.pack("!I", n))
class NTPStats:
    def __init__(self, raw, sent, came):
        w = struct.unpack("!BBbb11I", raw[:48])
        def at(i): return w[i] + w[i + 1] / 4294967296
        self.leap, self.version, self.mode, self.stratum, self.poll, self.precision = w[0] >> 6, w[0] >> 3 & 7, w[0] & 7, w[1], w[2], w[3]
        self.root_delay, self.root_dispersion, self.ref_id = w[4] / 65536, w[5] / 65536, w[6]
        self.ref_timestamp, self.orig_timestamp, self.recv_timestamp, self.tx_timestamp, self.dest_timestamp = at(7), at(9), at(11), at(13), came + _from
        self.orig_time, self.dest_time = sent, came
        self.ref_time, self.recv_time, self.tx_time = self.ref_timestamp - _from, self.recv_timestamp - _from, self.tx_timestamp - _from
        self.offset = (self.recv_time - sent + self.tx_time - came) / 2
        self.delay = came - sent - (self.tx_time - self.recv_time)
class NTPClient:
    def request(self, host, version=2, port="ntp", timeout=5):
        s = socket.socket(2, 2)
        try:
            s.settimeout(timeout)
            sent = time.time()
            n = system_to_ntp_time(sent)
            s.sendto(struct.pack("!B39xII", version << 3 | 3, int(n), int(n % 1 * 4294967296)), (host, 123 if port == "ntp" else port))
            raw = s.recv(256)
            return NTPStats(raw, sent, time.time())
        except TimeoutError: raise NTPException("No response received from %s." % host)
        finally: s.close()
)py", nullptr},
    {"paho", kPi, "", nullptr},
    {"paho.mqtt", kPi, R"py(
class MQTTException(Exception): pass
)py", nullptr},
    {"paho.mqtt.enums", kPi, R"py(
class CallbackAPIVersion:
    def __init__(self, n): self.value, self.name = n, "VERSION%d" % n
    def __repr__(self): return "<CallbackAPIVersion.%s: %d>" % (self.name, self.value)
CallbackAPIVersion.VERSION1, CallbackAPIVersion.VERSION2 = CallbackAPIVersion(1), CallbackAPIVersion(2)
class MQTTProtocolVersion: MQTTv31, MQTTv311, MQTTv5 = 3, 4, 5
class MQTTErrorCode: MQTT_ERR_SUCCESS, MQTT_ERR_NO_CONN, MQTT_ERR_CONN_REFUSED, MQTT_ERR_CONN_LOST = 0, 4, 5, 7
)py", nullptr},
    {"paho.mqtt.reasoncodes", kPi, R"py(
_words = {0: "Success", 4: "Disconnect with will message", 16: "No matching subscribers", 128: "Unspecified error", 130: "Protocol error", 132: "Unsupported protocol version", 133: "Client identifier not valid",
    134: "Bad user name or password", 135: "Not authorized", 136: "Server unavailable"}
class ReasonCode:
    def __init__(self, packetType, aName="Success", identifier=-1):
        self.packetType, self.value = packetType, identifier if identifier >= 0 else 0
        self._name = aName if identifier < 0 else "Granted QoS %d" % identifier if packetType == 9 and identifier < 3 else _words.get(identifier, "Unspecified error")
    @property
    def is_failure(self): return self.value >= 128
    def getName(self): return self._name
    def __str__(self): return self._name
    def __repr__(self): return "ReasonCode(%s, %r)" % (self.packetType, self._name)
    def __eq__(self, b): return self.value == b if type(b) is int else self._name == b if isinstance(b, str) else isinstance(b, ReasonCode) and self.value == b.value
    def __hash__(self): return self.value
    def __int__(self): return self.value
    def __le__(self, b): return self.value <= int(b)
    def json(self): return self._name
ReasonCodes = ReasonCode
)py", nullptr},
    {"paho.mqtt.properties", kPi, R"py(
class Properties:
    def __init__(self, packetType=0): self.packetType = packetType
)py", nullptr},
    {"paho.mqtt.client", kPi, R"py(
import socket, struct, threading, time, _net
from paho.mqtt.enums import CallbackAPIVersion, MQTTErrorCode, MQTTProtocolVersion
from paho.mqtt.reasoncodes import ReasonCode, ReasonCodes
from paho.mqtt.properties import Properties
from paho.mqtt import MQTTException
MQTTv31, MQTTv311, MQTTv5, MQTT_CLEAN_START_FIRST_ONLY = 3, 4, 5, 3
MQTT_ERR_AGAIN, MQTT_ERR_SUCCESS, MQTT_ERR_NOMEM, MQTT_ERR_PROTOCOL, MQTT_ERR_INVAL, MQTT_ERR_NO_CONN, MQTT_ERR_CONN_REFUSED, MQTT_ERR_NOT_FOUND, MQTT_ERR_CONN_LOST = -1, 0, 1, 2, 3, 4, 5, 6, 7
MQTT_ERR_KEEPALIVE, MQTT_ERR_QUEUE_SIZE = 16, 15
CONNACK_ACCEPTED = 0
MQTT_LOG_INFO, MQTT_LOG_NOTICE, MQTT_LOG_WARNING, MQTT_LOG_ERR, MQTT_LOG_DEBUG = 1, 2, 4, 8, 16
_why = ["Connection Accepted.", "Connection Refused: unacceptable protocol version.", "Connection Refused: identifier rejected.", "Connection Refused: broker unavailable.", "Connection Refused: bad user name or password.",
    "Connection Refused: not authorised."]
def connack_string(rc): return str(rc) if not type(rc) is int else _why[rc] if 0 <= rc < 6 else "Connection Refused: unknown reason."
def error_string(n): return {0: "No error.", 1: "Out of memory.", 2: "A network protocol error occurred when communicating with the broker.", 3: "Invalid function arguments provided.", 4: "The client is not currently connected.",
    5: "The connection was refused.", 7: "The connection was lost.", 16: "Connection lost due to keepalive timeout"}.get(n, "Unknown error.")
def topic_matches_sub(sub, topic):
    a, b = sub.split("/"), topic.split("/")
    if topic[:1] == "$" and sub[:1] in ("+", "#"): return False
    for i in range(len(a)):
        if a[i] == "#": return True
        if i >= len(b) or a[i] not in ("+", b[i]): return False
    return len(a) == len(b)
def _text(s):
    s = s.encode() if isinstance(s, str) else bytes(s)
    return struct.pack("!H", len(s)) + s
def _load(x):
    if x is None: return b""
    if isinstance(x, (bytes, bytearray)): return bytes(x)
    if isinstance(x, (str, int, float)): return str(x).encode()
    raise TypeError("payload must be a string, bytearray, int, float or None.")
class MQTTMessage:
    def __init__(self, mid=0, topic=b"", payload=b"", qos=0, retain=False):
        self.mid, self.topic, self.payload, self.qos, self.retain, self.dup, self.timestamp, self.properties = mid, topic, payload, qos, retain, False, time.monotonic(), None
class MQTTMessageInfo:
    def __init__(self, mid, rc=0): self.mid, self.rc, self._done = mid, rc, threading.Event()
    def __getitem__(self, i): return (self.rc, self.mid)[i]
    def __iter__(self): return iter((self.rc, self.mid))
    def __str__(self): return str((self.rc, self.mid))
    def is_published(self):
        if self.rc == 4: raise RuntimeError("Message publish failed: " + error_string(self.rc))
        return self._done.is_set()
    def wait_for_publish(self, timeout=None):
        if self.rc == 4: raise RuntimeError("Message publish failed: " + error_string(self.rc))
        self._done.wait(timeout)
class Client:
    def __init__(self, callback_api_version=CallbackAPIVersion.VERSION1, client_id="", clean_session=None, userdata=None, protocol=4, transport="tcp", reconnect_on_failure=True, manual_ack=False):
        if not isinstance(callback_api_version, CallbackAPIVersion):  # (as it was up to version 1.6)
            client_id, callback_api_version = callback_api_version, CallbackAPIVersion.VERSION1
        self._new, self._id, self._clean, self._data, self._again = callback_api_version.value == 2, client_id or "paho%x" % id(self), clean_session is not False, userdata, reconnect_on_failure
        self._s = self._k = self._thread = self._will = self._user = self._address = None
        self._mid, self._waits, self._own, self._on, self._over, self._keep, self._spoke, self._asked = 0, {}, [], False, False, 60, 0, None
        self._least, self._most, self._lock = 1, 120, threading.RLock()
        self.on_connect = self.on_disconnect = self.on_message = self.on_publish = self.on_subscribe = self.on_unsubscribe = self.on_log = self.on_connect_fail = self.on_pre_connect = None
    def user_data_set(self, x): self._data = x
    def user_data_get(self): return self._data
    def username_pw_set(self, username, password=None): self._user = None if username is None else (username, password)
    def will_set(self, topic, payload=None, qos=0, retain=False, properties=None): self._will = (topic, _load(payload), qos, retain)
    def will_clear(self): self._will = None
    def tls_set(self, *args, **named): pass
    tls_set_context = tls_insecure_set = enable_logger = ws_set_options = max_inflight_messages_set = max_queued_messages_set = tls_set
    def disable_logger(self): pass
    def reconnect_delay_set(self, min_delay=1, max_delay=120): self._least, self._most = min_delay, max_delay
    def message_callback_add(self, sub, callback): self._own = [x for x in self._own if x[0] != sub] + [(sub, callback)]
    def message_callback_remove(self, sub): self._own = [x for x in self._own if x[0] != sub]
    def _log(self, words):
        if self.on_log: self.on_log(self, self._data, 16, words)
    # ---- To the broker
    def connect_async(self, host, port=1883, keepalive=60, *args, **named): self._address, self._keep, self._over = (host, port), keepalive, False
    def connect(self, host, port=1883, keepalive=60, *args, **named):
        self.connect_async(host, port, keepalive)
        return self.reconnect()
    def reconnect(self):
        if not self._address: raise ValueError("Invalid host.")
        if self._s: self._s.close()
        self._on, self._over, self._asked = False, False, None
        s = socket.create_connection(self._address, 5)
        self._s, self._k = s, s._k
        flags = self._clean << 1
        if self._will: flags |= 4 | self._will[2] << 3 | bool(self._will[3]) << 5
        if self._user: flags |= 128 | (64 if self._user[1] is not None else 0)
        body = b"\0\x04MQTT\x04" + bytes([flags]) + struct.pack("!H", self._keep) + _text(self._id)
        if self._will: body += _text(self._will[0]) + _text(self._will[1])
        if self._user: body += _text(self._user[0]) + (_text(self._user[1]) if self._user[1] is not None else b"")
        self._log("Sending CONNECT")
        return self._send(0x10, body)
    def _send(self, kind, body):
        n, head = len(body), bytearray([kind])
        while True:
            head.append(n & 127 | (128 if n > 127 else 0))
            n >>= 7
            if not n: break
        with self._lock:
            if self._k is None: return 4
            r = _net.put(self._k, bytes(head) + body, 5)
            self._spoke = time.monotonic()
        return 0 if r is not None and r >= 0 else 4
    def _next(self):
        self._mid = self._mid % 65535 + 1
        return self._mid
    def is_connected(self): return self._on
    def disconnect(self, *args, **named):
        self._over = True
        if self._k is None: return 4
        self._send(0xE0, b"")
        s, self._s, self._k = self._s, None, None
        s.close()
        self._left(0)
        return 0
    def _left(self, rc):
        was, self._on = self._on, False
        if was and self.on_disconnect:
            if self._new: self.on_disconnect(self, self._data, None, ReasonCode(14, "Normal disconnection" if rc == 0 else "Unspecified error", 0 if rc == 0 else 128), None)
            else: self.on_disconnect(self, self._data, rc)
    def publish(self, topic, payload=None, qos=0, retain=False, properties=None):
        if not topic: raise ValueError("Invalid topic.")
        if "+" in topic or "#" in topic: raise ValueError("Publish topic cannot contain wildcards.")
        if qos not in (0, 1, 2): raise ValueError("Invalid QoS level.")
        load, mid = _load(payload), self._next()
        info = MQTTMessageInfo(mid, 0 if self._k is not None else 4)
        if self._k is None: return info
        if qos: self._waits[mid] = info
        info.rc = self._send(0x30 | qos << 1 | bool(retain), _text(topic) + (struct.pack("!H", mid) if qos else b"") + load)
        self._log("Sending PUBLISH '%s'" % topic)
        if not qos and not info.rc: self._sent(info)
        return info
    def _sent(self, info):
        info._done.set()
        if self.on_publish:
            if self._new: self.on_publish(self, self._data, info.mid, ReasonCode(4, "Success", 0), None)
            else: self.on_publish(self, self._data, info.mid)
    def subscribe(self, topic, qos=0, options=None, properties=None):
        all = [(topic, qos)] if isinstance(topic, str) else [topic] if isinstance(topic, tuple) else topic
        if self._k is None: return 4, None
        mid = self._next()
        return self._send(0x82, struct.pack("!H", mid) + b"".join([_text(t) + bytes([q if type(q) is int else 0]) for t, q in all])), mid
    def unsubscribe(self, topic, properties=None):
        if self._k is None: return 4, None
        mid = self._next()
        return self._send(0xA2, struct.pack("!H", mid) + b"".join([_text(t) for t in ([topic] if isinstance(topic, str) else topic)])), mid
    # ---- From the broker
    def _need(self, n):
        r = _net.get(self._k, n, 10, 1)
        if type(r) is not bytes or len(r) < n: raise ConnectionResetError
        return r
    def loop(self, timeout=1.0, max_packets=1):
        if self._k is None: return 4
        now = time.monotonic()
        if self._keep and self._asked and now - self._asked > self._keep: return self._lost(16)
        if self._keep and self._on and now - self._spoke >= self._keep:
            self._send(0xC0, b"")
            self._asked = self._asked or now
        r = _net.get(self._k, 1, min(timeout, self._keep) if self._keep else timeout, 0)
        if r is None: return 0
        try:
            if self._k is None: return 0 if self._over else 7
            if type(r) is not bytes or not r: raise ConnectionResetError
            n = shift = 0
            while True:
                b = self._need(1)[0]
                n |= (b & 127) << shift
                if b < 128: break
                shift += 7
            body = self._need(n) if n else b""
        except OSError: return 0 if self._over else self._lost(7)
        return self._take(r[0], body) or 0
    def _lost(self, rc):
        s, self._s, self._k = self._s, None, None
        if s: s.close()
        self._left(rc)
        return rc
    def _take(self, head, body):
        kind = head >> 4
        if kind == 2:
            rc, self._on = body[1], body[1] == 0
            if self.on_connect:
                flags = {"session present": body[0] & 1}
                if self._new: self.on_connect(self, self._data, flags, ReasonCode(2, "Success", {0: 0, 1: 132, 2: 133, 3: 136, 4: 134, 5: 135}.get(rc, 128)), None)
                else: self.on_connect(self, self._data, flags, rc)
            if rc:
                s, self._s, self._k = self._s, None, None
                if s: s.close()
                return 5
        elif kind == 3:
            t = body[0] << 8 | body[1]
            qos, at = head >> 1 & 3, 2 + t
            mid = body[at] << 8 | body[at + 1] if qos else 0
            m = MQTTMessage(mid, body[2:at].decode(), body[at + (2 if qos else 0):], qos, bool(head & 1))
            if qos: self._send(0x40 if qos == 1 else 0x50, struct.pack("!H", mid))
            found = [fn for sub, fn in self._own if topic_matches_sub(sub, m.topic)]
            for fn in found: fn(self, self._data, m)
            if not found and self.on_message: self.on_message(self, self._data, m)
        elif kind in (4, 7):
            info = self._waits.pop(body[0] << 8 | body[1], None)
            if info: self._sent(info)
        elif kind == 5: self._send(0x62, body[:2])
        elif kind == 6: self._send(0x70, body[:2])
        elif kind == 9 and self.on_subscribe:
            mid = body[0] << 8 | body[1]
            if self._new: self.on_subscribe(self, self._data, mid, [ReasonCode(9, "", q) for q in body[2:]], None)
            else: self.on_subscribe(self, self._data, mid, tuple(body[2:]))
        elif kind == 11 and self.on_unsubscribe:
            if self._new: self.on_unsubscribe(self, self._data, body[0] << 8 | body[1], [], None)
            else: self.on_unsubscribe(self, self._data, body[0] << 8 | body[1])
        elif kind == 13: self._asked = None
    # ---- For ever, or beside the program
    def loop_forever(self, timeout=1.0, max_packets=1, retry_first_connection=False):
        self._halt, wait = False, self._least
        if self._k is None and self._address and not self._over:
            while True:
                try:
                    self.reconnect()
                    break
                except OSError:
                    if self.on_connect_fail: self.on_connect_fail(self, self._data)
                    if not retry_first_connection and self._thread is None: raise
                    time.sleep(1)
        while not self._halt:
            rc = self.loop(timeout)
            if self._over or self._halt: return 0
            if not rc: continue
            if not self._again: return rc
            while not (self._over or self._halt):
                time.sleep(wait)
                wait = min(wait * 2, self._most)
                try:
                    self.reconnect()
                    wait = self._least
                    break
                except OSError:
                    if self.on_connect_fail: self.on_connect_fail(self, self._data)
        return 0
    def loop_start(self):
        if self._thread is not None: return 3
        self._thread = threading.Thread(target=self.loop_forever, daemon=True)
        self._thread.start()
        return 0
    def loop_stop(self, force=False):
        if self._thread is None: return 3
        self._halt = True
        if threading.current_thread() is not self._thread: self._thread.join()
        self._thread = None
        return 0
    def loop_read(self, max_packets=1): return self.loop(0)
    def loop_write(self, max_packets=1): return 0
    def loop_misc(self): return 0
    def want_write(self): return False
    def socket(self): return self._s
)py", nullptr},
    {"paho.mqtt.publish", kPi, R"py(
import paho.mqtt.client as _client
def multiple(msgs, hostname="localhost", port=1883, client_id="", keepalive=60, will=None, auth=None, tls=None, protocol=4, transport="tcp", proxy_args=None):
    c, left = _client.Client(client_id), []
    if auth: c.username_pw_set(auth["username"], auth.get("password"))
    if will: c.will_set(**will)
    def on(client, data, flags, rc):
        if rc: raise _client.MQTTException(_client.connack_string(rc))
        for m in msgs: left.append(client.publish(**m) if isinstance(m, dict) else client.publish(*m))
    c.on_connect = on
    c.connect(hostname, port, keepalive)
    while len(left) < len(msgs) or not all([x.is_published() for x in left]):
        rc = c.loop()
        if rc: raise _client.MQTTException(_client.error_string(rc))
    c.disconnect()
def single(topic, payload=None, qos=0, retain=False, hostname="localhost", port=1883, client_id="", keepalive=60, will=None, auth=None, tls=None, protocol=4, transport="tcp", proxy_args=None):
    multiple([{"topic": topic, "payload": payload, "qos": qos, "retain": retain}], hostname, port, client_id, keepalive, will, auth, tls, protocol, transport)
)py", nullptr},
    {"paho.mqtt.subscribe", kPi, R"py(
import paho.mqtt.client as _client
def callback(callback, topics, qos=0, userdata=None, hostname="localhost", port=1883, client_id="", keepalive=60, will=None, auth=None, tls=None, protocol=4, transport="tcp", clean_session=True, proxy_args=None):
    c = _client.Client(client_id, userdata=userdata)
    if auth: c.username_pw_set(auth["username"], auth.get("password"))
    if will: c.will_set(**will)
    def on(client, data, flags, rc):
        if rc: raise _client.MQTTException(_client.connack_string(rc))
        for t in ([topics] if isinstance(topics, str) else topics): client.subscribe(t, qos)
    c.on_connect, c.on_message = on, callback
    c.connect(hostname, port, keepalive)
    c.loop_forever()
def simple(topics, qos=0, msg_count=1, retained=True, hostname="localhost", port=1883, client_id="", keepalive=60, will=None, auth=None, tls=None, protocol=4, transport="tcp", clean_session=True, proxy_args=None):
    got = []
    def one(client, data, m):
        if m.retain and not retained: return
        got.append(m)
        if len(got) == msg_count: client.disconnect()
    callback(one, topics, qos, None, hostname, port, client_id, keepalive, will, auth, tls)
    return got[0] if msg_count == 1 else got
)py", nullptr}};

}  // namespace

const std::vector<Book>& webBooks() { return kBooks; }

}  // namespace ckt
