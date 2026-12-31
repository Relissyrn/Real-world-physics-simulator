// =============================================================================
//  circuit/books_talk.cpp  -  WebSockets in a Raspberry Pi's Python: websockets and websocket-client
// =============================================================================
//  Messages both ways over one connection that begins as a request to a web server.
//  _frames, how they are packed, serves the sketches' libraries as well.
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int           kPi = Book::Pi, kBoth = Book::Pi | Book::Sketch;
const std::vector<Book> kBooks = {
    {"_frames", kBoth, R"py(
import _net
from hashlib import sha1
from binascii import b2a_base64
def key(k): return b2a_base64(sha1((k + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode()).digest()).decode().strip()
def frame(kind, b, masks=False, last=True):  # (who calls has to say that it masks its bytes: this one with 0)
    n, m, k = len(b), 128 if masks else 0, kind | (128 if last else 0)
    h = bytes([k, m | n]) if n < 126 else bytes([k, m | 126, n >> 8, n & 255]) if n < 65536 else bytes([k, m | 127]) + n.to_bytes(8, "big")
    return h + (bytes(4) if masks else b"") + b
def bare(w, b): return _net.masked(b, w) if any(w) else b
def taken(k, seconds, most=0):  # (is it the end of its message?, its kind, its bytes); None: nothing yet; False: it is over; a number: too large
    h = _net.get(k, 2, seconds, 1)
    if h is None: return None
    if type(h) is not bytes or len(h) < 2: return False
    n = h[1] & 127
    if n > 125:
        x = _net.get(k, 2 if n == 126 else 8, 5, 1)
        if type(x) is not bytes or not x: return False
        n = int.from_bytes(x, "big")
    if most and n > most: return n
    w = _net.get(k, 4, 5, 1) if h[1] & 128 else b""
    b = _net.get(k, n, 10, 1) if n else b""
    if type(b) is not bytes or len(b) < n: return False
    return h[0] >> 7, h[0] & 15, bare(w, b)
)py", nullptr},
    {"websockets.frames", kPi, R"py(
CODES = {1000: "OK", 1001: "going away", 1002: "protocol error", 1003: "unsupported data", 1005: "no status received [internal]", 1006: "abnormal closure [internal]", 1007: "invalid frame payload data",
    1008: "policy violation", 1009: "message too big", 1010: "mandatory extension", 1011: "internal error", 1012: "service restart", 1013: "try again later", 1014: "bad gateway",
    1015: "TLS handshake failure [internal]"}
class CloseCode:
    NORMAL_CLOSURE = 1000
    GOING_AWAY = 1001
    PROTOCOL_ERROR = 1002
    UNSUPPORTED_DATA = 1003
    NO_STATUS_RCVD = 1005
    ABNORMAL_CLOSURE = 1006
    INVALID_DATA = 1007
    POLICY_VIOLATION = 1008
    MESSAGE_TOO_BIG = 1009
    INTERNAL_ERROR = 1011
    SERVICE_RESTART = 1012
    TRY_AGAIN_LATER = 1013
class Opcode:
    CONT = 0
    TEXT = 1
    BINARY = 2
    CLOSE = 8
    PING = 9
    PONG = 10
class Close:
    def __init__(self, code, reason=""): self.code, self.reason = code, reason
    def __str__(self):
        what = CODES.get(self.code) or ("registered" if 3000 <= self.code < 4000 else "private use" if 4000 <= self.code < 5000 else "unknown")
        return "%d (%s)%s" % (self.code, what, " " + self.reason if self.reason else "")
    def __repr__(self): return "Close(code=%r, reason=%r)" % (self.code, self.reason)
    def __eq__(self, b): return isinstance(b, Close) and (self.code, self.reason) == (b.code, b.reason)
)py", nullptr},
    {"websockets.exceptions", kPi, R"py(
class WebSocketException(Exception): pass
class ConnectionClosed(WebSocketException):
    def __init__(self, rcvd=None, sent=None, rcvd_then_sent=None):
        super().__init__(rcvd, sent, rcvd_then_sent)
        self.rcvd, self.sent, self.rcvd_then_sent = rcvd, sent, rcvd_then_sent
    def __str__(self):
        a, b = self.rcvd, self.sent
        if a is None: return "sent %s; no close frame received" % b if b else "no close frame received or sent"
        if b is None: return "received %s; no close frame sent" % a
        return "received %s; then sent %s" % (a, b) if self.rcvd_then_sent else "sent %s; then received %s" % (b, a)
    @property
    def code(self): return self.rcvd.code if self.rcvd else 1006
    @property
    def reason(self): return self.rcvd.reason if self.rcvd else ""
class ConnectionClosedOK(ConnectionClosed): pass
class ConnectionClosedError(ConnectionClosed): pass
class InvalidURI(WebSocketException):
    def __init__(self, uri, msg): self.uri, self.msg = uri, msg
    def __str__(self): return "%s isn't a valid URI: %s" % (self.uri, self.msg)
class InvalidHandshake(WebSocketException): pass
class SecurityError(InvalidHandshake): pass
class InvalidMessage(InvalidHandshake): pass
class InvalidStatus(InvalidHandshake):
    def __init__(self, response): self.response, self.status_code, self.headers = response, response.status_code, response.headers
    def __str__(self): return "server rejected WebSocket connection: HTTP %d" % self.status_code
InvalidStatusCode = InvalidStatus
class InvalidHeader(InvalidHandshake):
    def __init__(self, name, value=None): self.name, self.value = name, value
    def __str__(self): return "missing %s header" % self.name if self.value is None else "invalid %s header: %s" % (self.name, self.value) if self.value else "empty %s header" % self.name
class InvalidUpgrade(InvalidHeader): pass
class InvalidOrigin(InvalidHeader):
    def __init__(self, origin): super().__init__("Origin", origin)
class NegotiationError(InvalidHandshake): pass
class InvalidState(WebSocketException, AssertionError): pass
class ProtocolError(WebSocketException): pass
WebSocketProtocolError = ProtocolError
class PayloadTooBig(WebSocketException): pass
class ConcurrencyError(WebSocketException, RuntimeError): pass
)py", nullptr},
    {"websockets.protocol", kPi, R"py(
from enum import IntEnum
class State(IntEnum):
    CONNECTING = 0
    OPEN = 1
    CLOSING = 2
    CLOSED = 3
CONNECTING, OPEN, CLOSING, CLOSED = State.CONNECTING, State.OPEN, State.CLOSING, State.CLOSED
)py", nullptr},
    {"websockets.datastructures", kPi, R"py(
from _web import Headers
)py", nullptr},
    {"websockets.http11", kPi, R"py(
from _web import Headers
class Request:
    def __init__(self, path, headers): self.path, self.headers = path, headers
class Response:
    def __init__(self, status_code, reason_phrase, headers=None, body=b""):
        self.status_code, self.reason_phrase, self.headers, self.body = status_code, reason_phrase, headers if headers is not None else Headers(), body
    def serialize(self): return ("HTTP/1.1 %d %s\r\n%s\r\n" % (self.status_code, self.reason_phrase, "".join(["%s: %s\r\n" % x for x in self.headers.items()]))).encode() + self.body
)py", nullptr},
    {"websockets.version", kPi, R"py(
version = tag = commit = "15.0.1"
)py", nullptr},
    {"_ws", kPi, R"py(
# What the connections of asyncio and those of threads have in common
import logging, uuid
from random import getrandbits
from binascii import b2a_base64
from _frames import key, frame, bare, taken
from _web import Headers, WORDS, date
from websockets.frames import Close, CODES
from websockets.exceptions import *
from websockets.http11 import Request, Response
from websockets.protocol import State, CONNECTING, OPEN, CLOSING, CLOSED
WHO = "Python/3.11 websockets/15.0.1"
FINE = 1000, 1001, 1005
BYTES = bytes, bytearray, memoryview
class Talk:
    subprotocol = request = response = None
    latency = 0.0
    def _new(self, client, logger=None, max_size=1048576, max_queue=16, ping_interval=20, ping_timeout=20, close_timeout=10, **more):
        self.id, self.state, self._client, self._rcvd, self._sent, self._order = uuid.uuid4(), OPEN, client, None, None, None
        self._most, self._many, self._every, self._wait, self._last = max_size or 0, max_queue or 1000000, ping_interval, ping_timeout, close_timeout
        self._msgs, self._parts, self._text, self._pings, self._busy = [], [], False, {}, False
        self.logger = logger or logging.getLogger("websockets.client" if client else "websockets.server")
    @property
    def close_code(self): return None if self.state != CLOSED else self._rcvd.code if self._rcvd else 1006
    @property
    def close_reason(self): return None if self.state != CLOSED else self._rcvd.reason if self._rcvd else ""
    @property
    def closed(self): return self.state == CLOSED
    @property
    def open(self): return self.state == OPEN
    @property
    def path(self): return self.request.path if self.request else None
    @property
    def request_headers(self): return self.request.headers
    def _why(self):
        a, b = self._rcvd, self._sent
        return (ConnectionClosedOK if a and b and a.code in FINE and b.code in FINE else ConnectionClosedError)(a, b, self._order)
    def _shut(self, code, reason=""):  # says good-bye
        if self.state == OPEN:
            self._sent, self.state = Close(code, reason), CLOSING
            self._put(8, code.to_bytes(2, "big") + reason.encode())
    def _got(self, last, kind, b):  # a frame: (message, is it a text?) at the end of one; False: it was the last of all
        if kind == 8:
            self._rcvd = Close(int.from_bytes(b[:2], "big"), b[2:].decode("utf-8", "replace")) if len(b) > 1 else Close(1005)
            if self._sent: self._order = False
            else:
                self._order, self._sent, self.state = True, self._rcvd, CLOSING
                self._put(8, b)
            return False
        if kind == 9: self._put(10, b)
        elif kind == 10: self._pong(b)
        else:
            if kind: self._parts, self._text = [], kind == 1
            self._parts.append(b)
            if last:
                b, self._parts = b"".join(self._parts) if len(self._parts) > 1 else b, []
                return b, self._text
        return None
    def _shown(self, m, decode):
        b, text = m
        return b.decode() if (text if decode is None else decode) else b
    def _bytes(self, m, text=None):  # what is sent: (kind, bytes), or None: it is made of pieces
        if isinstance(m, str): return 2 if text is False else 1, m.encode()
        if isinstance(m, BYTES): return 1 if text else 2, bytes(m)
        if isinstance(m, dict): raise TypeError("data is a dict-like object")
        return None
    def _piece(self, c, first):
        if not isinstance(c, (str,) + BYTES): raise TypeError("iterable must contain bytes or str")
        if first is not None and isinstance(c, str) != isinstance(first, str): raise TypeError("iterable must contain uniform types")
        return c.encode() if isinstance(c, str) else bytes(c)
    def respond(self, status, text):
        b, n = text.encode(), int(status)
        return Response(n, WORDS.get(n, ""), Headers([("Date", date()), ("Connection", "close"), ("Content-Length", str(len(b))), ("Content-Type", "text/plain; charset=utf-8")], True), b)
    def _judge(self, request, origins, subprotocols, select):  # the answer to one who wants a WebSocket
        h, asked = request.headers, [x.strip() for x in (request.headers.get("Sec-WebSocket-Protocol") or "").split(",") if x.strip()]
        self.request = request
        try:
            for name, want in (("Connection", "upgrade"), ("Upgrade", "websocket")):
                if want not in [x.strip() for x in (h.get(name) or "").lower().split(",")]: raise InvalidUpgrade(name, h.get(name))
            for name in ("Sec-WebSocket-Key", "Sec-WebSocket-Version"):
                if not h.get(name): raise InvalidHeader(name)
            if origins is not None and h.get("Origin") not in origins: raise InvalidOrigin(h.get("Origin"))
            if select: self.subprotocol = select(self, asked)
            elif subprotocols:
                good = [x for x in subprotocols if x in asked]
                if not good: raise NegotiationError("missing subprotocol" if not asked else "invalid subprotocol")
                self.subprotocol = good[0]
        except InvalidUpgrade as e:
            r = self.respond(426, "Failed to open a WebSocket connection: %s.\n\nYou cannot access a WebSocket server directly with a browser. You need a WebSocket client.\n" % e)
            r.headers["Upgrade"] = "websocket"
            return r
        except InvalidHandshake as e: return self.respond(403 if isinstance(e, InvalidOrigin) else 400, "Failed to open a WebSocket connection: %s.\n" % e)
        all = [("Date", date()), ("Upgrade", "websocket"), ("Connection", "Upgrade"), ("Sec-WebSocket-Accept", key(h.get("Sec-WebSocket-Key")))]
        if self.subprotocol: all.append(("Sec-WebSocket-Protocol", self.subprotocol))
        return Response(101, "Switching Protocols", Headers(all, True))
def asked(first, lines):  # the first line of a request and those after it
    w = first.split(" ")
    if len(w) != 3 or w[2][:5] != "HTTP/": raise InvalidMessage("did not receive a valid HTTP request")
    return Request(w[1], lines)
class Way:  # where a uri leads, and how one asks there
    def __init__(self, uri, origin=None, subprotocols=None, additional_headers=None, extra_headers=None, user_agent_header=WHO, **more):
        from urllib.parse import urlsplit
        u = urlsplit(uri)
        if u.scheme not in ("ws", "wss"): raise InvalidURI(uri, "scheme isn't ws or wss")
        if not u.hostname: raise InvalidURI(uri, "hostname isn't provided")
        self.host, self.port, self.key = u.hostname, u.port or (443 if u.scheme == "wss" else 80), b2a_base64(b"".join([bytes([getrandbits(8)]) for i in range(16)])).decode().strip()
        h = Headers([("Host", self.host + (":%d" % self.port if u.port else "")), ("Upgrade", "websocket"), ("Connection", "Upgrade"), ("Sec-WebSocket-Key", self.key), ("Sec-WebSocket-Version", "13")], True)
        if u.username: h["Authorization"] = "Basic " + b2a_base64(("%s:%s" % (u.username, u.password or "")).encode()).decode().strip()
        if origin: h["Origin"] = origin
        if subprotocols: h["Sec-WebSocket-Protocol"] = ", ".join(subprotocols)
        h.extend(additional_headers or extra_headers or [])
        if user_agent_header and "User-Agent" not in h: h["User-Agent"] = user_agent_header
        self.request = Request((u.path or "/") + ("?" + u.query if u.query else ""), h)
    def text(self): return ("GET %s HTTP/1.1\r\n%s\r\n" % (self.request.path, "".join(["%s: %s\r\n" % x for x in self.request.headers.items()]))).encode()
    def answer(self, first, lines):
        w = (first or "").split(" ", 2)
        if len(w) < 2 or w[0][:5] != "HTTP/": raise InvalidMessage("did not receive a valid HTTP response")
        return Response(int(w[1]), w[2] if len(w) > 2 else "", lines)
    def check(self, r, c):
        if r.status_code != 101: raise InvalidStatus(r)
        if "upgrade" not in (r.headers.get("Connection") or "").lower(): raise InvalidUpgrade("Connection", r.headers.get("Connection"))
        if r.headers.get("Sec-WebSocket-Accept") != key(self.key): raise InvalidHeader("Sec-WebSocket-Accept", r.headers.get("Sec-WebSocket-Accept"))
        c.request, c.response, c.subprotocol = self.request, r, r.headers.get("Sec-WebSocket-Protocol")
def checks(credentials, check, realm):  # basic_auth(): asks for name and password
    from _web import Headers
    from binascii import a2b_base64
    known = credentials if credentials is None or isinstance(credentials, list) else [credentials]
    def ask(c, request):
        w = (request.headers.get("Authorization") or "").split(" ")
        name, _, word = a2b_base64(w[1]).decode().partition(":") if len(w) == 2 and w[0].lower() == "basic" else ("", "", "")
        c.username = name
        if (name, word) in known if known is not None else check and check(name, word): return None
        r = c.respond(401, "Invalid credentials\n" if len(w) == 2 else "Missing credentials\n")
        r.headers["WWW-Authenticate"] = 'Basic realm="%s", charset="UTF-8"' % realm
        return r
    return ask
)py", nullptr},
    {"websockets.asyncio", kPi, "", nullptr},
    {"websockets.asyncio.connection", kPi, R"py(
import asyncio, os
from _ws import *
class Connection(Talk):
    def __init__(self, x, client, more):
        self._new(client, **more)
        self._x, self._came, self._room, self._gone, self._alive = x, asyncio.Event(), asyncio.Event(), asyncio.Event(), None
        self.transport = x
    def _start(self):
        self._task = asyncio.create_task(self._read())
        if self._every: self._alive = asyncio.create_task(self._keep())
    def _put(self, kind, b, last=True): self._x.write(frame(kind, b, self._client, last))
    async def _frame(self):
        x = self._x
        h = await x.readexactly(2)
        n = h[1] & 127
        if n > 125: n = int.from_bytes(await x.readexactly(2 if n == 126 else 8), "big")
        if self._most and n > self._most: return n
        w = await x.readexactly(4) if h[1] & 128 else b""
        b = await x.readexactly(n) if n else b""
        return h[0] >> 7, h[0] & 15, bare(w, b)
    async def _read(self):
        try:
            while True:
                f = await self._frame()
                if type(f) is int:
                    self._shut(1009, "frame with %d bytes exceeds limit of %d bytes" % (f, self._most))
                    break
                m = self._got(*f)
                if m is False: break
                if m:
                    while len(self._msgs) >= self._many:
                        self._room.clear()
                        await self._room.wait()
                    self._msgs.append(m)
                    self._came.set()
            await self._x.drain()
            if self._client and self._rcvd: await asyncio.wait_for(self._x.read(1), 1)  # (the server is the one that hangs up)
        except (asyncio.IncompleteReadError, OSError, asyncio.TimeoutError): pass
        finally: self._end()
    def _end(self):
        if self.state == CLOSED: return
        self.state = CLOSED
        self._x.close()
        if self._alive: self._alive.cancel()
        for w, t in self._pings.values():
            if not w.done(): w.set_exception(self._why())
        self._pings = {}
        self._came.set()
        self._gone.set()
    async def _keep(self):  # is the other one still there?
        try:
            while True:
                await asyncio.sleep(max(0, self._every - self.latency))
                w = await self.ping()
                if self._wait is not None:
                    try: await asyncio.wait_for(asyncio.shield(w), self._wait)
                    except asyncio.TimeoutError:
                        self._shut(1011, "keepalive ping timeout")
                        self._task.cancel()
                        return
        except ConnectionClosed: pass
    def _pong(self, b):
        b = bytes(b)
        if b not in self._pings: return
        for k in list(self._pings):  # (it answers those before as well)
            w, t = self._pings.pop(k)
            self.latency = asyncio.get_running_loop().time() - t
            if not w.done(): w.set_result(self.latency)
            if k == b: break
    @property
    def remote_address(self): return self._x.get_extra_info("peername")
    @property
    def local_address(self): return self._x.get_extra_info("sockname")
    async def recv(self, decode=None):
        if self._busy: raise ConcurrencyError("cannot call recv while another coroutine is already running recv or recv_streaming")
        self._busy = True
        try:
            while not self._msgs:
                if self.state == CLOSED: raise self._why()
                self._came.clear()
                await self._came.wait()
        finally: self._busy = False
        m = self._msgs.pop(0)
        self._room.set()
        return self._shown(m, decode)
    def __aiter__(self): return self
    async def __anext__(self):
        try: return await self.recv()
        except ConnectionClosedOK: raise StopAsyncIteration
    async def _ready(self):
        if self.state != OPEN:
            await self._gone.wait()
            raise self._why()
    async def send(self, message, *, text=None):
        m = self._bytes(message, text)
        await self._ready()
        if m: self._put(m[0], m[1])
        else:
            first = kind = None
            if hasattr(message, "__aiter__"):
                all = []
                async for c in message: all.append(c)
                message = all
            elif not hasattr(message, "__iter__"): raise TypeError("data must be str, bytes, iterable, or async iterable")
            for c in message:
                b = self._piece(c, first)
                kind = (1 if isinstance(c, str) else 2) if first is None else 0
                first = c
                self._put(kind, b, False)
            if first is not None: self._put(0, b"", True)
        try: await self._x.drain()
        except OSError:
            await self._gone.wait()
            raise self._why()
    async def close(self, code=1000, reason=""):
        self._shut(int(code), reason)
        try: await asyncio.wait_for(self._gone.wait(), self._last)
        except asyncio.TimeoutError: self._task.cancel()
        await self._gone.wait()
    async def wait_closed(self): await self._gone.wait()
    async def ping(self, data=None):
        await self._ready()
        b = os.urandom(4) if data is None else data.encode() if isinstance(data, str) else bytes(data)
        if b in self._pings: raise ConcurrencyError("already waiting for a pong with the same data")
        loop = asyncio.get_running_loop()
        w = loop.create_future()
        self._pings[b] = (w, loop.time())
        self._put(9, b)
        return w
    async def pong(self, data=b""):
        await self._ready()
        self._put(10, data.encode() if isinstance(data, str) else bytes(data))
    async def __aenter__(self): return self
    async def __aexit__(self, kind, e, where): await self.close(1000 if kind is None else 1011)
def broadcast(connections, message, raise_exceptions=False, **more):
    if not isinstance(message, (str,) + BYTES): raise TypeError("data must be str or bytes")
    for c in list(connections):
        if c.state == OPEN: c._put(*c._bytes(message))
async def head(x):  # the first line and those after it
    first, all = (await x.readline()).decode("latin-1").rstrip("\r\n"), Headers(None, True)
    while first:
        line = (await x.readline()).decode("latin-1")
        if line in ("\r\n", "\n", ""): break
        k, _, v = line.partition(":")
        all.add(k, v.strip())
    return first, all
)py", nullptr},
    {"websockets.asyncio.server", kPi, R"py(
import asyncio, _core
from _ws import *
from _ws import asked, checks
from websockets.asyncio.connection import Connection, broadcast, head
class ServerConnection(Connection):
    server = username = None
class Server:
    def __init__(self, handler, more):
        self._handler, self._more, self.connections = handler, more, set()
        self.logger = more.get("logger") or logging.getLogger("websockets.server")
        self.handler = handler
    async def _call(self, x):
        more, c = self._more, None
        try:
            first, lines = await asyncio.wait_for(head(x), more.get("open_timeout", 10))
            if not first: return x.close()
            c = ServerConnection(x, False, {k: v for k, v in more.items() if k != "logger"})
            c.server, c.logger = self, self.logger
            q, c.request = asked(first, lines), None
            c.request, r = q, None
            if more.get("process_request"):
                r = more["process_request"](c, q)
                if _core.kind(r) in ("coroutine", "generator"): r = await r
            if r is None: r = c._judge(q, more.get("origins"), more.get("subprotocols"), more.get("select_subprotocol"))
            if r.status_code == 101 or more.get("process_response"):
                if more.get("process_response"):
                    n = more["process_response"](c, q, r)
                    if _core.kind(n) in ("coroutine", "generator"): n = await n
                    r = n or r
                for k, v in (more.get("extra_headers") or {}).items() if r.status_code == 101 and isinstance(more.get("extra_headers"), dict) else []: r.headers.add(k, v)
            if more.get("server_header", WHO): r.headers.setdefault("Server", more.get("server_header", WHO))
            c.response = r
            x.write(r.serialize())
            await x.drain()
            if r.status_code != 101:
                self.logger.info("connection rejected (%d %s)", r.status_code, r.reason_phrase)
                return x.close()
        except Exception as e:
            if not isinstance(e, (OSError, asyncio.TimeoutError)): self.logger.error("opening handshake failed", exc_info=True)
            return x.close()
        self.logger.info("connection open")
        self.connections.add(c)
        c._start()
        try:
            await (self._handler(c, c.path) if _core.takes(self._handler) == 2 else self._handler(c))
        except ConnectionClosedOK: await c.close()
        except Exception:
            self.logger.error("connection handler failed", exc_info=True)
            await c.close(1011)
        else: await c.close()
        finally:
            self.connections.discard(c)
            c._end()
        self.logger.info("connection closed")
    async def _open(self, host, port):
        self._door = await asyncio.start_server(lambda x, y: self._call(x), host if not isinstance(host, (list, tuple)) else host[0], port)
        self.sockets = self._door.sockets
        self.logger.info("server listening on %s:%d", *self.sockets[0].getsockname()[:2])
        return self
    def is_serving(self): return self._door.is_serving()
    def get_loop(self): return asyncio.get_running_loop()
    def close(self, close_connections=True, code=1001, reason=""):
        if self._door.is_serving():
            self.logger.info("server closing")
            self._door.close()
            if close_connections:
                for c in list(self.connections): asyncio.create_task(c.close(code, reason))
    async def start_serving(self): pass
    async def wait_closed(self):
        await self._door.wait_closed()
        for c in list(self.connections): await c.wait_closed()
    async def serve_forever(self):
        try: await self._door.serve_forever()
        finally: self.close()
    async def __aenter__(self): return self
    async def __aexit__(self, kind, e, where):
        self.close()
        await self.wait_closed()
class serve:
    def __init__(self, handler, host=None, port=None, **more): self._server, self._at = Server(handler, more), (host, port)
    def __await__(self): return self._server._open(*self._at).__await__()
    async def __aenter__(self): return await self._server._open(*self._at)
    async def __aexit__(self, kind, e, where):
        self._server.close()
        await self._server.wait_closed()
def basic_auth(realm="", credentials=None, check_credentials=None): return checks(credentials, check_credentials, realm)
)py", nullptr},
    {"websockets.asyncio.client", kPi, R"py(
import asyncio
from random import random
from _ws import *
from _ws import Way
from websockets.asyncio.connection import Connection, head
class ClientConnection(Connection): pass
class connect:
    def __init__(self, uri, **more): self.uri, self._more, self._delay, self.connection = uri, more, 0, None
    async def _shake(self, way):
        x, _ = await asyncio.open_connection(way.host, way.port)
        try:
            x.write(way.text())
            r = way.answer(*await head(x))
            if r.status_code != 101 and r.headers.get("Content-Length"): r.body = await x.readexactly(int(r.headers["Content-Length"]))
            c = ClientConnection(x, True, self._more)
            way.check(r, c)
        except BaseException:
            x.close()
            raise
        c._start()
        return c
    async def _open(self):
        try: self.connection = await asyncio.wait_for(self._shake(Way(self.uri, **self._more)), self._more.get("open_timeout", 10))
        except asyncio.TimeoutError: raise TimeoutError("timed out during opening handshake")
        return self.connection
    def __await__(self): return self._open().__await__()
    async def __aenter__(self): return await self._open()
    async def __aexit__(self, kind, e, where): await self.connection.close()
    def __aiter__(self): return self
    async def __anext__(self):  # one connection after the other
        if self.connection: await self.connection.close()
        while True:
            try:
                await self._open()
                self._delay = 0
                return self.connection
            except (OSError, InvalidStatus, TimeoutError) as e:
                if isinstance(e, InvalidStatus) and e.status_code not in (500, 502, 503, 504): raise
                t = 5 * random() if not self._delay else self._delay
                self._delay = min(90.0, 3.0 if not self._delay else self._delay * 1.618)
                logging.getLogger("websockets.client").info("connect failed; reconnecting in %.1f seconds: %s: %s", t, type(e).__name__, e)
                await asyncio.sleep(t)
)py", nullptr},
    {"websockets.sync", kPi, "", nullptr},
    {"websockets.sync.connection", kPi, R"py(
import _net, os, threading, time
from _ws import *
class Connection(Talk):
    def __init__(self, s, client, more):
        self._new(client, **more)
        self.socket, self._k, self._cv, self._to, self._from = s, s._k, threading.Condition(), threading.Lock(), (s.getpeername(), s.getsockname())
        self.remote_address, self.local_address = self._from
    def _start(self):
        self._t = threading.Thread(target=self._read, daemon=True)
        self._t.start()
        if self._every: threading.Thread(target=self._keep, daemon=True).start()
    def _put(self, kind, b, last=True):
        with self._to: return _net.put(self._k, frame(kind, b, self._client, last), None, True)
    def _read(self):
        while True:
            f = taken(self._k, None, self._most)
            if type(f) is int: self._shut(1009, "frame with %d bytes exceeds limit of %d bytes" % (f, self._most))
            if not f or type(f) is int: break
            m = self._got(*f)
            if m is False: break
            if m:
                with self._cv:
                    while len(self._msgs) >= self._many and self.state < CLOSED: self._cv.wait()
                    self._msgs.append(m)
                    self._cv.notify_all()
        if self._client and self._rcvd: _net.get(self._k, 1, 1, 0)
        self._end()
    def _end(self):
        with self._cv:
            if self.state == CLOSED: return
            self.state = CLOSED
            self.socket.close()
            for w, t in self._pings.values(): w.set()
            self._pings = {}
            self._cv.notify_all()
    def _keep(self):
        while self.state == OPEN:
            with self._cv: self._cv.wait_for(lambda: self.state != OPEN, self._every)
            if self.state != OPEN: return
            if not self.ping().wait(self._wait):
                self._shut(1011, "keepalive ping timeout")
                self._end()
    def _pong(self, b):
        b = bytes(b)
        if b not in self._pings: return
        for k in list(self._pings):
            w, t = self._pings.pop(k)
            self.latency = time.monotonic() - t
            w.set()
            if k == b: break
    def recv(self, timeout=None, decode=None):
        with self._cv:
            if self._busy: raise ConcurrencyError("cannot call recv while another thread is already running recv or recv_streaming")
            self._busy = True
            try:
                if not self._cv.wait_for(lambda: self._msgs or self.state == CLOSED, timeout): raise TimeoutError("timed out in %.1fs" % timeout)
                if not self._msgs: raise self._why()
                m = self._msgs.pop(0)
                self._cv.notify_all()
            finally: self._busy = False
        return self._shown(m, decode)
    def __iter__(self): return self
    def __next__(self):
        try: return self.recv()
        except ConnectionClosedOK: raise StopIteration
    def _ready(self):
        if self.state != OPEN:
            self.wait_closed()
            raise self._why()
    def wait_closed(self):
        with self._cv: self._cv.wait_for(lambda: self.state == CLOSED)
    def send(self, message, text=None):
        m = self._bytes(message, text)
        self._ready()
        if m: self._put(m[0], m[1])
        else:
            if not hasattr(message, "__iter__"): raise TypeError("data must be str, bytes, or iterable")
            first = None
            for c in message:
                b = self._piece(c, first)
                self._put((1 if isinstance(c, str) else 2) if first is None else 0, b, False)
                first = c
            if first is not None: self._put(0, b"", True)
    def close(self, code=1000, reason=""):
        self._shut(int(code), reason)
        with self._cv: fine = self._cv.wait_for(lambda: self.state == CLOSED, self._last)
        if not fine: self._end()
    def ping(self, data=None):
        self._ready()
        b = os.urandom(4) if data is None else data.encode() if isinstance(data, str) else bytes(data)
        if b in self._pings: raise ConcurrencyError("already waiting for a pong with the same data")
        w = threading.Event()
        self._pings[b] = (w, time.monotonic())
        self._put(9, b)
        return w
    def pong(self, data=b""):
        self._ready()
        self._put(10, data.encode() if isinstance(data, str) else bytes(data))
    def __enter__(self): return self
    def __exit__(self, kind, e, where): self.close(1000 if kind is None else 1011)
)py", nullptr},
    {"websockets.sync.client", kPi, R"py(
import socket
from _ws import *
from _ws import Way
from _web import head
from websockets.sync.connection import Connection
class ClientConnection(Connection): pass
def connect(uri, **more):
    way, wait = Way(uri, **more), more.get("open_timeout", 10)
    s = socket.create_connection((way.host, way.port), wait)
    try:
        s.sendall(way.text())
        try: first, lines = head(s._k, wait, True)
        except TimeoutError: raise TimeoutError("timed out while waiting for handshake response")
        c = ClientConnection(s, True, more)
        way.check(way.answer(first, lines), c)
    except BaseException:
        s.close()
        raise
    c._start()
    return c
)py", nullptr},
    {"websockets.sync.server", kPi, R"py(
import socket, threading, _core
from _ws import *
from _ws import asked, checks
from _web import head
from websockets.sync.connection import Connection
class ServerConnection(Connection):
    username = None
class Server:
    def __init__(self, s, handler, more):
        self.socket, self.handler, self._more, self._over = s, handler, more, threading.Event()
        self.logger = more.get("logger") or logging.getLogger("websockets.server")
        self.logger.info("server listening on %s:%d", *s.getsockname()[:2])
    def _call(self, s):
        more, log = self._more, self.logger
        try:
            first, lines = head(s._k, more.get("open_timeout", 10), True)
            if not first: return s.close()
            c = ServerConnection(s, False, {k: v for k, v in more.items() if k != "logger"})
            c.logger, q = log, asked(first, lines)
            c.request = q
            r = more["process_request"](c, q) if more.get("process_request") else None
            if r is None: r = c._judge(q, more.get("origins"), more.get("subprotocols"), more.get("select_subprotocol"))
            if more.get("process_response"): r = more["process_response"](c, q, r) or r
            if more.get("server_header", WHO): r.headers.setdefault("Server", more.get("server_header", WHO))
            c.response = r
            s.sendall(r.serialize())
            if r.status_code != 101:
                log.info("connection rejected (%d %s)", r.status_code, r.reason_phrase)
                return s.close()
        except Exception as e:
            if not isinstance(e, OSError): log.error("opening handshake failed", exc_info=True)
            return s.close()
        log.info("connection open")
        c._start()
        try: self.handler(c)
        except ConnectionClosedOK: c.close()
        except Exception:
            log.error("connection handler failed", exc_info=True)
            c.close(1011)
        else: c.close()
        log.info("connection closed")
    def serve_forever(self):
        while not self._over.is_set():
            try: s, _ = self.socket.accept()
            except TimeoutError: continue
            except OSError: break
            s.settimeout(None)
            threading.Thread(target=self._call, args=(s,), daemon=True).start()
    def shutdown(self):
        self._over.set()
        self.socket.close()
    def fileno(self): return self.socket.fileno()
    def __enter__(self): return self
    def __exit__(self, kind, e, where): self.shutdown()
def serve(handler, host=None, port=None, *, sock=None, **more):
    if sock is None:
        sock = socket.socket()
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        sock.bind((host or "", port or 0))
        sock.listen(100)
    sock.settimeout(0.5)
    return Server(sock, handler, more)
def basic_auth(realm="", credentials=None, check_credentials=None): return checks(credentials, check_credentials, realm)
)py", nullptr},
    {"websockets.server", kPi, R"py(
from websockets.asyncio.server import serve, broadcast, basic_auth, Server, ServerConnection
WebSocketServer = Server
WebSocketServerProtocol = ServerConnection
)py", nullptr},
    {"websockets.client", kPi, R"py(
from websockets.asyncio.client import connect, ClientConnection
WebSocketClientProtocol = ClientConnection
)py", nullptr},
    {"websockets.typing", kPi, R"py(
Data = str
Origin = Subprotocol = str
)py", nullptr},
    {"websockets", kPi, R"py(
from websockets.exceptions import *
from websockets.frames import Close, CloseCode, Opcode
from websockets.datastructures import Headers
from websockets.http11 import Request, Response
from websockets.protocol import State
from websockets.server import serve, broadcast, basic_auth, Server, WebSocketServer, WebSocketServerProtocol, ServerConnection
from websockets.client import connect, WebSocketClientProtocol, ClientConnection
from websockets.version import version as __version__
)py", nullptr},
    {"websocket", kPi, R"py(
import _net, logging, os, socket, threading, time
from binascii import b2a_base64
from _frames import key, frame, taken
from _web import head, Headers
class ABNF:
    OPCODE_CONT = 0
    OPCODE_TEXT = 1
    OPCODE_BINARY = 2
    OPCODE_CLOSE = 8
    OPCODE_PING = 9
    OPCODE_PONG = 10
    OPCODE_MAP = {0: "cont", 1: "text", 2: "binary", 8: "close", 9: "ping", 10: "pong"}
STATUS_NORMAL, STATUS_GOING_AWAY, STATUS_PROTOCOL_ERROR, STATUS_UNSUPPORTED_DATA_TYPE, STATUS_ABNORMAL_CLOSED, STATUS_UNEXPECTED_CONDITION = 1000, 1001, 1002, 1003, 1006, 1011
class WebSocketException(Exception): pass
class WebSocketProtocolException(WebSocketException): pass
class WebSocketPayloadException(WebSocketException): pass
class WebSocketConnectionClosedException(WebSocketException): pass
class WebSocketTimeoutException(WebSocketException): pass
class WebSocketProxyException(WebSocketException): pass
class WebSocketAddressException(WebSocketException): pass
class WebSocketBadStatusException(WebSocketException):
    def __init__(self, message, status_code, status_message=None, resp_headers=None, resp_body=None):
        super().__init__(message)
        self.status_code, self.resp_headers, self.resp_body = status_code, resp_headers, resp_body
_timeout, _trace, _log = None, False, logging.getLogger("websocket")
def setdefaulttimeout(t):
    global _timeout
    _timeout = t
def getdefaulttimeout(): return _timeout
def enableTrace(traceable, handler=None, level="DEBUG"):
    global _trace
    _trace = traceable
def _tell(title, text):
    if _trace: print("--- %s ---\n%s\n-----------------------" % (title, text))
class WebSocket:
    def __init__(self, get_mask_key=None, sockopt=None, sslopt=None, fire_cont_frame=False, enable_multithread=True, **more):
        self.sock, self.connected, self._wait, self._lock, self._parts, self._kind = None, False, _timeout, threading.Lock(), [], 0
        self.subprotocol = self.status = self.headers = None
    def settimeout(self, t): self._wait = t
    def gettimeout(self): return self._wait
    timeout = property(gettimeout, settimeout)
    def getsubprotocol(self): return self.subprotocol
    def getstatus(self): return self.status
    def getheaders(self): return self.headers
    def fileno(self): return self.sock.fileno()
    def connect(self, url, timeout=None, header=None, cookie=None, origin=None, suppress_origin=False, host=None, subprotocols=None, **more):
        from urllib.parse import urlsplit
        u = urlsplit(url)
        if u.scheme not in ("ws", "wss"): raise ValueError("scheme %s is invalid" % u.scheme if u.scheme else "url is invalid")
        if not u.hostname: raise ValueError("hostname is invalid")
        if timeout is not None: self._wait = timeout
        port, own = u.port or (443 if u.scheme == "wss" else 80), b2a_base64(os.urandom(16)).decode().strip()
        at = u.hostname + ("" if port in (80, 443) else ":%d" % port)
        try: s = socket.create_connection((u.hostname, port), self._wait)
        except socket.gaierror as e: raise WebSocketAddressException(e)
        except TimeoutError: raise WebSocketTimeoutException("Connection timed out")
        lines = ["GET %s HTTP/1.1" % ((u.path or "/") + ("?" + u.query if u.query else "")), "Upgrade: websocket", "Host: " + (host or at)]
        if not suppress_origin: lines.append("Origin: " + (origin or "%s://%s" % ("https" if u.scheme == "wss" else "http", at)))
        lines += ["Sec-WebSocket-Key: " + own, "Sec-WebSocket-Version: 13", "Connection: Upgrade"]
        if subprotocols: lines.append("Sec-WebSocket-Protocol: " + ",".join(subprotocols))
        lines += ["%s: %s" % x for x in header.items()] if isinstance(header, dict) else list(header or [])
        if cookie: lines.append("Cookie: " + cookie)
        _tell("request header", "\r\n".join(lines))
        s.sendall(("\r\n".join(lines) + "\r\n\r\n").encode())
        try: first, h = head(s._k, self._wait)
        except TimeoutError:
            s.close()
            raise WebSocketTimeoutException("Connection timed out")
        w = (first or "").split(" ", 2)
        if len(w) < 2:
            s.close()
            raise WebSocketConnectionClosedException("Connection to remote host was lost.")
        _tell("response header", first + "\n" + "".join(["%s: %s\n" % x for x in h.items()]))
        self.status, self.headers = int(w[1]), {k.lower(): v for k, v in h.items()}
        if self.status != 101 or h.get("Sec-WebSocket-Accept") != key(own):
            s.close()
            if self.status == 101: raise WebSocketException("Invalid WebSocket Header")
            raise WebSocketBadStatusException("Handshake status %d %s -+-+- %s" % (self.status, w[2] if len(w) > 2 else "", self.headers), self.status, None, self.headers)
        s.settimeout(None)
        self.sock, self.connected, self.subprotocol, self._url = s, True, h.get("Sec-WebSocket-Protocol"), url
    def send(self, payload, opcode=1):
        b = payload.encode() if isinstance(payload, str) else bytes(payload)
        if not self.sock: raise WebSocketConnectionClosedException("socket is already closed.")
        if _trace: print("++Sent raw: %r\n++Sent decoded: fin=1 opcode=%d data=%r" % (frame(opcode, b, True), opcode, b))
        with self._lock: n = _net.put(self.sock._k, frame(opcode, b, True), self._wait, True)
        if n is None: raise WebSocketTimeoutException("Connection timed out")
        if n < 0: raise BrokenPipeError(32, "Broken pipe")
        return n
    def send_text(self, s): return self.send(s, 1)
    def send_bytes(self, b): return self.send(b, 2)
    send_binary = send_bytes
    def ping(self, payload=""): self.send(payload, 9)
    def pong(self, payload=""): self.send(payload, 10)
    def recv_data(self, control_frame=False):
        while True:
            if not self.sock: raise WebSocketConnectionClosedException("socket is already closed.")
            f = taken(self.sock._k, self._wait)
            if f is None: raise WebSocketTimeoutException("Connection timed out")
            if f is False:
                self.shutdown()
                raise WebSocketConnectionClosedException("Connection to remote host was lost.")
            last, kind, b = f
            if _trace: print("++Rcv decoded: fin=%d opcode=%d data=%r" % (last, kind, b))
            if kind == 8:
                if self.connected: self.send(b[:2] or b"\x03\xe8", 8)
                self.connected = False
                return kind, b
            if kind == 9: self.pong(b)
            if kind > 8:
                if control_frame: return kind, b
                continue
            if kind: self._kind, self._parts = kind, []
            self._parts.append(b)
            if last: return self._kind, b"".join(self._parts)
    def recv(self):
        kind, b = self.recv_data()
        return b.decode() if kind == 1 else b if kind == 2 else ""
    def __iter__(self): return self
    def __next__(self): return self.recv()
    next = __next__
    def send_close(self, status=1000, reason=b""):
        self.connected = False
        self.send(status.to_bytes(2, "big") + (reason.encode() if isinstance(reason, str) else reason), 8)
    def close(self, status=1000, reason=b"", timeout=3):
        if self.connected:
            try:
                self.send_close(status, reason)
                end = time.monotonic() + timeout
                while time.monotonic() < end:
                    f = taken(self.sock._k, max(0.0, end - time.monotonic()))
                    if not f or f[1] == 8: break
            except (OSError, WebSocketException): pass
        self.shutdown()
    def shutdown(self):
        s, self.sock, self.connected = self.sock, None, False
        if s: s.close()
    abort = shutdown
    def __enter__(self): return self
    def __exit__(self, kind, e, where): self.close()
def create_connection(url, timeout=None, class_=WebSocket, **options):
    w = class_()
    w.settimeout(timeout if timeout is not None else _timeout)
    w.connect(url, **options)
    return w
class WebSocketApp:
    def __init__(self, url, header=None, on_open=None, on_reconnect=None, on_message=None, on_error=None, on_close=None, on_ping=None, on_pong=None, on_cont_message=None, keep_running=True, get_mask_key=None, cookie=None, subprotocols=None, on_data=None, socket=None):
        self.url, self.header, self.cookie, self.subprotocols, self.keep_running, self.sock = url, header, cookie, subprotocols, False, None
        self.on_open, self.on_reconnect, self.on_message, self.on_error, self.on_close, self.on_ping, self.on_pong, self.on_data = on_open, on_reconnect, on_message, on_error, on_close, on_ping, on_pong, on_data
        self.last_ping_tm = self.last_pong_tm = 0.0
    def send(self, data, opcode=1):
        if not self.sock or not self.sock.send(data, opcode): raise WebSocketConnectionClosedException("Connection is already closed.")
    def send_text(self, s): self.send(s, 1)
    def send_bytes(self, b): self.send(b, 2)
    def close(self, **more):
        self.keep_running = False
        if self.sock:
            s, self.sock = self.sock, None
            s.close(**more)
    def _call(self, fn, *args):
        if fn is None: return
        try: fn(self, *args)
        except Exception as e:
            _log.error("error from callback %s: %s" % (getattr(fn, "__name__", fn), e))
            if self.on_error: self.on_error(self, e)
    def _keep(self, every, payload):
        w = self.sock
        while self.keep_running and self.sock is w:
            time.sleep(every)
            if self.keep_running and self.sock is w and w.connected:
                self.last_ping_tm = time.time()
                try: w.ping(payload)
                except (OSError, WebSocketException): return
    def _once(self, options, every, limit, payload, again):  # one connection until its end: (code, reason), or what went wrong
        w = self.sock = WebSocket()
        w.settimeout(_timeout)
        w.connect(self.url, header=self.header() if callable(self.header) else self.header, cookie=self.cookie, subprotocols=self.subprotocols, **options)
        self.last_ping_tm = self.last_pong_tm = 0.0
        if every: threading.Thread(target=self._keep, args=(every, payload), daemon=True).start()
        self._call(self.on_reconnect if again and self.on_reconnect else self.on_open)
        while self.keep_running and self.sock is w:
            try: kind, b = w.recv_data(True)
            except WebSocketTimeoutException: continue
            except WebSocketConnectionClosedException:
                if self.sock is not w: break
                raise
            if kind == 8: return (int.from_bytes(b[:2], "big"), b[2:].decode()) if len(b) > 1 else (None, None)
            if kind == 9: self._call(self.on_ping, b)
            elif kind == 10:
                self.last_pong_tm = time.time()
                self._call(self.on_pong, b)
            else:
                m = b.decode() if kind == 1 else b
                self._call(self.on_data, m, kind, True)
                self._call(self.on_message, m)
        return None, None
    def run_forever(self, sockopt=None, sslopt=None, ping_interval=0, ping_timeout=None, ping_payload="", dispatcher=None, reconnect=None, origin=None, host=None, suppress_origin=False, **more):
        if ping_timeout is not None and ping_timeout <= 0: raise WebSocketException("Ensure ping_timeout > 0")
        if ping_interval and ping_timeout and ping_interval <= ping_timeout: raise WebSocketException("Ensure ping_interval > ping_timeout")
        if self.sock: raise WebSocketException("socket is already opened")
        self.keep_running, wrong, again = True, False, False
        if dispatcher is not None:
            return dispatcher._goes(lambda: self.run_forever(ping_interval=ping_interval, ping_timeout=ping_timeout, ping_payload=ping_payload, reconnect=reconnect, origin=origin, host=host, suppress_origin=suppress_origin))
        while True:
            how = (None, None)
            try: how = self._once({"origin": origin, "host": host, "suppress_origin": suppress_origin}, ping_interval, ping_timeout, ping_payload, again)
            except Exception as e:
                wrong = True
                _log.error("%s - %s" % (e, "reconnect" if reconnect else "goodbye"))
                self._call(self.on_error, e)
            w, self.sock = self.sock, None
            if w: w.shutdown()
            if not reconnect or not self.keep_running or how[0] is not None:
                self.keep_running = False
                self._call(self.on_close, *how)
                return wrong
            again = True
            time.sleep(reconnect)
__version__ = "1.8.0"
)py", nullptr},
    {"rel", kPi, R"py(
import threading
_all, _over = [], threading.Event()
def _goes(fn):
    t = threading.Thread(target=fn, daemon=True)
    t.start()
    _all.append(t)
def signal(n, fn): pass
def abort(): _over.set()
def dispatch():
    while not _over.is_set() and any([t.is_alive() for t in _all]): _over.wait(0.2)
)py", nullptr}};

}  // namespace

const std::vector<Book>& talkBooks() { return kBooks; }

}  // namespace ckt
