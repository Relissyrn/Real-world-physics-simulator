// =============================================================================
//  circuit/books_standard.cpp  -  the part of Python's own library that is written in Python
// =============================================================================
//  asyncio with its tasks, events and queues, the many ways to go through things
//  (itertools), functools, collections, csv, logging, enum, dataclasses and smaller
//  ones. What MicroPython has of it is there on the small boards too.
// =============================================================================
#include "machine.hpp"

namespace ckt {

namespace {

constexpr int           kPi = Book::Pi, kMicro = Book::Micro, kBoth = Book::Pi | Book::Micro;
const std::vector<Book> kBooks = {
    {"_lazy", kBoth | Book::Sketch, R"py(
def enumerate(it, start=0):
    for x in it:
        yield start, x
        start += 1
def zip(*all):
    all = [iter(i) for i in all]
    while all:
        row = []
        for i in all:
            x = next(i, all)
            if x is all:
                return
            row.append(x)
        yield tuple(row)
def map(fn, *all):
    for x in zip(*all):
        yield fn(*x)
def filter(fn, it):
    for x in it:
        if (fn(x) if fn is not None else x):
            yield x
def _calls(fn, end):
    while True:
        x = fn()
        if x == end:
            return
        yield x
def _new(cls, *args, **named):
    x = cls.__new__(cls, *args, **named)
    if isinstance(x, cls):
        x.__init__(*args, **named)
    return x
)py", nullptr},
    {"asyncio", kBoth, R"py(
import time, _core, _net
from _threading import Event as _Bell
class CancelledError(BaseException): pass
class InvalidStateError(Exception): pass
class QueueEmpty(Exception): pass
class QueueFull(Exception): pass
TimeoutError = TimeoutError
FIRST_COMPLETED = "FIRST_COMPLETED"
FIRST_EXCEPTION = "FIRST_EXCEPTION"
ALL_COMPLETED = "ALL_COMPLETED"
_now = None
_made = 0

class Handle:
    def __init__(self, when, fn, args):
        self._when, self._fn, self._args, self._off = when, fn, args, False
    def cancel(self):
        self._off = True
    def cancelled(self):
        return self._off
    def when(self):
        return self._when / 1e9

class Future:
    _state = 0
    def __init__(self, loop=None):
        self._result = None
        self._error = None
        self._after = []
    def done(self):
        return self._state != 0
    def cancelled(self):
        return self._state == 2
    def result(self):
        if self._state == 0:
            raise InvalidStateError("Result is not set.")
        self._after = None
        if self._error is not None:
            raise self._error
        return self._result
    def exception(self):
        if self._state == 0:
            raise InvalidStateError("Exception is not set.")
        if self._state == 2:
            raise self._error
        self._after = None
        return self._error
    def set_result(self, x):
        if self._state:
            raise InvalidStateError("invalid state")
        self._result = x
        self._end(1)
    def set_exception(self, e):
        if self._state:
            raise InvalidStateError("invalid state")
        self._error = e() if callable(e) else e
        self._end(1)
    def cancel(self, msg=None):
        if self._state:
            return False
        self._error = CancelledError()
        self._end(2)
        return True
    def add_done_callback(self, fn, context=None):
        if self._state:
            _loop.call_soon(fn, self)
        else:
            self._after.append(fn)
    def remove_done_callback(self, fn):
        if self._after and fn in self._after:
            self._after.remove(fn)
            return 1
        return 0
    def _end(self, how):
        self._state = how
        after, self._after = self._after, []
        for fn in after or []:
            _loop.call_soon(fn, self)
        return after
    def __await__(self):
        if self._state == 0:
            yield self
        return self.result()
    __iter__ = __await__

class Task(Future):
    def __init__(self, coro, name=None):
        global _made
        super().__init__()
        _made += 1
        self._coro, self._name = coro, name or "Task-%d" % _made
        self._waits, self._must = None, False
        _all.append(self)
        _loop.call_soon(self._step)
    def get_name(self):
        return self._name
    def set_name(self, name):
        self._name = name
    def get_coro(self):
        return self._coro
    def cancel(self, msg=None):
        if self._state:
            return False
        waits = self._waits
        if waits is not None and type(waits) is not Handle and waits.cancel():
            return True
        self._must = True
        if waits is not None:
            waits.cancel()
            self._waits = None
            _loop.call_soon(self._step)
        return True
    def _step(self, of=None):
        global _now
        if self._state:
            return
        before, _now, self._waits = _now, self, None
        try:
            if self._must:
                self._must = False
                what = self._coro.throw(CancelledError())
            else:
                what = self._coro.send(None)
        except StopIteration as e:
            _all.remove(self)
            self.set_result(e.value)
        except CancelledError as e:
            _all.remove(self)
            self._error = e
            self._end(2)
        except Exception as e:
            _all.remove(self)
            self._error = e
            if not self._end(1) and self is not _loop._main:
                _core.lost(self._name, e)
        else:
            if what is None:
                _loop.call_soon(self._step)
            elif type(what) is int:
                self._waits = _loop._at(what, self._step, ())
            else:
                self._waits = what
                what.add_done_callback(self._step)
                if self._must and what.cancel():
                    self._must = False
        _now = before

class Loop:
    def __init__(self):
        self._ready, self._timers, self._bell = [], [], _Bell()
        self._stop, self._main, self._runs, self._ends, self._kept = False, None, False, [], {}
    def time(self):
        return time.monotonic()
    def is_running(self):
        return self._runs
    def is_closed(self):
        return False
    def call_soon(self, fn, *args):
        h = Handle(0, fn, args)
        self._ready.append(h)
        return h
    def call_soon_threadsafe(self, fn, *args):
        h = self.call_soon(fn, *args)
        self._bell.set()
        return h
    def call_later(self, delay, fn, *args):
        return self._at(time.monotonic_ns() + int(delay * 1000000000), fn, args)
    def call_at(self, when, fn, *args):
        return self._at(int(when * 1000000000), fn, args)
    def _at(self, when, fn, args):
        h, t = Handle(when, fn, args), self._timers
        i = len(t)
        while i and t[i - 1]._when > when:
            i -= 1
        t.insert(i, h)
        return h
    def _go(self, until):
        self._runs = True
        while not self._stop and not (until and until._state):
            timers = self._timers
            if timers:
                now = time.monotonic_ns()
                while timers and timers[0]._when <= now:
                    self._ready.append(timers.pop(0))
            if self._ends:
                self._look(0 if self._ready or (timers and timers[0]._off) else (timers[0]._when - now) / 1e9 if timers else None)
            if self._ready:
                ready, self._ready = self._ready, []
                for h in ready:
                    if not h._off:
                        h._fn(*h._args)
            elif timers and timers[0]._off:
                timers.pop(0)
            elif not self._ends:
                self._bell.wait((timers[0]._when - now) / 1e9 if timers else None)
                self._bell.clear()
        self._stop = self._runs = False
    # Conversations in the network: a future that is done as soon as something can be read (1) or written (2) there
    def _on(self, k, mask):
        f = Future()
        self._ends.append((k, mask, f))
        return f
    def _look(self, seconds):
        ends = self._ends = [e for e in self._ends if not e[2]._state]
        if ends:
            got = _net.wait([(k, mask) for k, mask, f in ends], seconds, self._bell)
            self._bell.clear()
            for i in range(len(got)):
                if got[i]:
                    ends[i][2].set_result(got[i])
    def run_until_complete(self, what):
        before, main = self._main, ensure_future(what)
        self._main = main
        self._go(main)
        self._main = before
        if not main._state:
            raise RuntimeError("Event loop stopped before Future completed.")
        return main.result()
    def run_forever(self):
        self._go(None)
    def stop(self):
        self._stop = True
        self._bell.set()
    def close(self):
        pass
    def create_task(self, coro, name=None):
        return _task(coro, name)
    def create_future(self):
        return Future()
    def run_in_executor(self, pool, fn, *args):
        return ensure_future(to_thread(fn, *args))
    def set_exception_handler(self, fn):
        pass
    def add_signal_handler(self, sig, fn, *args):
        pass
    def set_debug(self, on):
        pass

_all = []
_loop = Loop()
def get_event_loop():
    return _loop
def get_running_loop():
    if not _loop._runs:
        raise RuntimeError("no running event loop")
    return _loop
def new_event_loop():
    global _loop, _all
    _loop, _all = Loop(), []
    return _loop
def set_event_loop(loop):
    pass
def iscoroutine(x):
    return _core.kind(x) == "coroutine"
def isfuture(x):
    return isinstance(x, Future)
def create_task(coro, name=None, context=None):
    if _core.big():
        get_running_loop()
    return _task(coro, name)
def _task(coro, name=None):
    if not iscoroutine(coro) and _core.kind(coro) != "generator":
        raise TypeError("a coroutine was expected, got " + repr(coro))
    return Task(coro, name)
def ensure_future(x, loop=None):
    if isinstance(x, Future):
        return x
    return _task(x if _core.kind(x) != "" else _wrap(x))
async def _wrap(x):
    return await x
def current_task():
    return _now
def all_tasks():
    return set(_all)
def run(coro, debug=None):
    if _loop._runs:
        raise RuntimeError("asyncio.run() cannot be called from a running event loop")
    try:
        return _loop.run_until_complete(coro)
    finally:
        if _core.big() and _all:
            rest = list(_all)
            for t in rest:
                t.cancel()
            _loop.run_until_complete(gather(*rest, return_exceptions=True))
def sleep(delay, result=None):
    yield time.monotonic_ns() + int(delay * 1000000000) if delay > 0 else None
    return result
def sleep_ms(ms):
    yield time.monotonic_ns() + int(ms * 1000000)
sleep = _core.coroutine(sleep)
sleep_ms = _core.coroutine(sleep_ms)

def gather(*all, return_exceptions=False):
    tasks = [ensure_future(a) for a in all]
    out = Future()
    left = [len(tasks)]
    def done(t):
        left[0] -= 1
        if out._state:
            return
        if t._error is not None and not return_exceptions:
            t._after = None
            out.set_exception(t._error)
        elif left[0] == 0:
            r = []
            for t in tasks:
                t._after = None
                r.append(t._result if t._error is None else t._error)
            out.set_result(r)
    if not tasks:
        out.set_result([])
    for t in tasks:
        t.add_done_callback(done)
    def cancel(msg=None):
        some = False
        for t in tasks:
            some = t.cancel() or some
        return some
    out.cancel = cancel
    return out
async def wait_for(aw, timeout):
    t = ensure_future(aw)
    if timeout is None:
        return await t
    late = []
    def over():
        late.append(1)
        t.cancel()
    h = _loop.call_later(timeout, over)
    try:
        return await t
    except CancelledError:
        if late and t._state:
            raise TimeoutError()
        t.cancel()
        raise
    finally:
        h.cancel()
def wait_for_ms(aw, ms):
    return wait_for(aw, ms / 1000)
async def wait(all, timeout=None, return_when=ALL_COMPLETED):
    all = set(ensure_future(a) for a in all)
    out = Future()
    def look(t=None):
        done = [a for a in all if a._state]
        if out._state == 0 and (len(done) == len(all) or (done and (return_when == FIRST_COMPLETED or (return_when == FIRST_EXCEPTION and any(d._error is not None for d in done))))):
            out.set_result(None)
    def over():
        if out._state == 0:
            out.set_result(None)
    for a in all:
        a.add_done_callback(look)
    h = None if timeout is None else _loop.call_later(timeout, over)
    look()
    await out
    if h:
        h.cancel()
    return set(a for a in all if a._state), set(a for a in all if not a._state)
def as_completed(all, timeout=None):
    q = Queue()
    n = 0
    for a in all:
        ensure_future(a).add_done_callback(q.put_nowait)
        n += 1
    async def one():
        return (await q.get()).result()
    for i in range(n):
        yield one()
def shield(aw):
    inner, out = ensure_future(aw), Future()
    def done(t):
        if not out._state:
            t._after = None
            if t._error is not None:
                out.set_exception(t._error)
            else:
                out.set_result(t._result)
    inner.add_done_callback(done)
    return out
async def to_thread(fn, *args, **named):
    from threading import Thread
    out = Future()
    def work():
        try:
            r = fn(*args, **named)
        except Exception as e:
            _loop.call_soon_threadsafe(out.set_exception, e)
        else:
            _loop.call_soon_threadsafe(out.set_result, r)
    Thread(target=work, daemon=True).start()
    return await out
)py" R"py(
class Event:
    def __init__(self):
        self._on, self._who = False, []
    def is_set(self):
        return self._on
    def set(self):
        self._on = True
        who, self._who = self._who, []
        for f in who:
            if not f._state:
                f.set_result(True)
    def clear(self):
        self._on = False
    async def wait(self):
        if not self._on:
            f = Future()
            self._who.append(f)
            await f
        return True
class ThreadSafeFlag:  # MicroPython: it may be set by an interrupt
    def __init__(self):
        self._on, self._who = False, None
    def _give(self):
        if self._on and self._who and not self._who._state:
            self._on = False
            self._who.set_result(None)
    def set(self):
        self._on = True
        _loop.call_soon_threadsafe(self._give)
    def clear(self):
        self._on = False
    async def wait(self):
        if self._on:
            self._on = False
        else:
            self._who = Future()
            await self._who
class Lock:
    def __init__(self):
        self._left, self._who = 1, []
    def locked(self):
        return self._left == 0
    async def acquire(self):
        if self._left and not self._who:
            self._left -= 1
            return True
        f = Future()
        self._who.append(f)
        try:
            await f
        except CancelledError:
            if f in self._who:
                self._who.remove(f)
            elif f._state == 1:
                self._pass()
            raise
        return True
    def _pass(self):
        while self._who:
            f = self._who.pop(0)
            if not f._state:
                return f.set_result(True)
        self._left += 1
    def release(self):
        if type(self) is Lock and self._left:
            raise RuntimeError("Lock is not acquired.")
        self._pass()
    async def __aenter__(self):
        await self.acquire()
    async def __aexit__(self, a, b, c):
        self.release()
class Semaphore(Lock):
    def __init__(self, value=1):
        super().__init__()
        self._left = value
BoundedSemaphore = Semaphore
class Condition:
    def __init__(self, lock=None):
        self._lock, self._all = lock or Lock(), []
        self.acquire, self.release, self.locked = self._lock.acquire, self._lock.release, self._lock.locked
    async def wait(self):
        f = Future()
        self._all.append(f)
        self._lock.release()
        try:
            await f
        finally:
            await self._lock.acquire()
        return True
    async def wait_for(self, ready):
        while not ready():
            await self.wait()
        return True
    def notify(self, n=1):
        while n > 0 and self._all:
            f = self._all.pop(0)
            if not f._state:
                f.set_result(True)
                n -= 1
    def notify_all(self):
        self.notify(len(self._all))
    async def __aenter__(self):
        await self._lock.acquire()
    async def __aexit__(self, a, b, c):
        self._lock.release()
class Queue:
    def __init__(self, maxsize=0):
        self.maxsize, self._q, self._get, self._put, self._open, self._joined = maxsize, [], [], [], 0, Event()
        self._joined.set()
    def qsize(self):
        return len(self._q)
    def empty(self):
        return not self._q
    def full(self):
        return 0 < self.maxsize <= len(self._q)
    def _in(self, x):
        self._q.append(x)
    def _out(self):
        return self._q.pop(0)
    def _wake(self, who):
        while who:
            f = who.pop(0)
            if not f._state:
                return f.set_result(None)
    def put_nowait(self, x):
        if self.full():
            raise QueueFull()
        self._in(x)
        self._open += 1
        self._joined.clear()
        self._wake(self._get)
    def get_nowait(self):
        if not self._q:
            raise QueueEmpty()
        x = self._out()
        self._wake(self._put)
        return x
    async def put(self, x):
        while self.full():
            f = Future()
            self._put.append(f)
            await f
        self.put_nowait(x)
    async def get(self):
        while not self._q:
            f = Future()
            self._get.append(f)
            await f
        return self.get_nowait()
    def task_done(self):
        self._open -= 1
        if self._open == 0:
            self._joined.set()
    async def join(self):
        await self._joined.wait()
class LifoQueue(Queue):
    def _out(self):
        return self._q.pop()
class PriorityQueue(Queue):
    def _in(self, x):
        i = len(self._q)
        while i and x < self._q[i - 1]:
            i -= 1
        self._q.insert(i, x)
class timeout:
    def __init__(self, delay):
        self._delay, self._late = delay, False
    def _over(self):
        self._late = True
        self._task.cancel()
    async def __aenter__(self):
        self._task = _now
        self._h = None if self._delay is None else _loop.call_later(self._delay, self._over)
        return self
    async def __aexit__(self, kind, e, where):
        if self._h:
            self._h.cancel()
        if self._late and isinstance(e, CancelledError):
            raise TimeoutError()
    def expired(self):
        return self._late
class TaskGroup:
    def __init__(self):
        self._all, self._bad = [], None
    def _done(self, t):
        t._after = None
        if t._state == 1 and t._error is not None and self._bad is None:
            self._bad = t._error
            for a in self._all:
                a.cancel()
    def create_task(self, coro, name=None):
        t = create_task(coro, name=name)
        self._all.append(t)
        t.add_done_callback(self._done)
        return t
    async def __aenter__(self):
        return self
    async def __aexit__(self, kind, e, where):
        if e is not None:
            for a in self._all:
                a.cancel()
        while any(not t._state for t in self._all):
            await wait(self._all)
        await sleep(0)
        if self._bad is not None:
            raise self._bad
)py" R"py(
# ---- Conversations in the network
_big = _core.big()
class IncompleteReadError(EOFError):
    def __init__(self, partial, expected):
        super().__init__("%d bytes read on a total of %s expected bytes" % (len(partial), "undefined" if expected is None else expected))
        self.partial, self.expected = partial, expected
class LimitOverrunError(Exception): pass
class Stream:
    def __init__(self, s, e=None):
        self.s, self.e, self._k, self._buf, self._out, self._shut, self._pump = s, e or {}, getattr(s, "_k", None), b"", [], False, None
        if self._k is not None:
            s.setblocking(False)
        self.transport = self
    def _broken(self):
        _net.fails("ECONNRESET")
    async def _get(self, n, how):  # as soon as there is something; how 2: no more than a line
        if self._k is None:  # a serial port
            while not self.s.any():
                await sleep_ms(1)
            return self.s.readline() if how == 2 else self.s.read(self.s.any() if n < 0 else min(n, self.s.any()))
        while True:
            r = _net.get(self._k, n, 0, how)
            if r is None:
                await _loop._on(self._k, 1)
            elif type(r) is int:
                self._broken()
            else:
                return r
    async def read(self, n=-1):
        all = []
        if self._buf and n:
            r = self._buf if n < 0 else self._buf[:n]
            self._buf = self._buf[len(r):]
            if n > 0:
                return r
            all.append(r)
        if n >= 0:
            return await self._get(n, 0) if n else b""
        while True:
            r = await self._get(-1, 0)
            if not r:
                return b"".join(all)
            all.append(r)
    async def readinto(self, buf):
        r = await self.read(len(buf))
        memoryview(buf)[:len(r)] = r
        return len(r)
    async def readexactly(self, n):
        r = b""
        while len(r) < n:
            x = await self.read(n - len(r))
            if not x:
                raise IncompleteReadError(r, n) if _big else EOFError()
            r += x
        return r
    async def readline(self):
        r, self._buf = self._buf, b""
        if b"\n" in r:
            i = r.index(b"\n") + 1
            self._buf = r[i:]
            return r[:i]
        while r[-1:] != b"\n":
            x = await self._get(-1, 2)
            if not x:
                break
            r += x
        return r
    async def readuntil(self, separator=b"\n"):
        r, self._buf = self._buf, b""
        while True:
            i = r.find(separator)
            if i >= 0:
                i += len(separator)
                self._buf = r[i:]
                return r[:i]
            x = await self._get(-1, 0)
            if not x:
                raise IncompleteReadError(r, None)
            r += x
    def at_eof(self):
        return not self._buf and self._k is not None and _net.over(self._k)
    def __aiter__(self):
        return self
    async def __anext__(self):
        r = await self.readline()
        if not r:
            raise StopAsyncIteration
        return r
    def write(self, data):
        if self._k is None:
            return self.s.write(data)
        if isinstance(data, str):
            if _big:
                raise TypeError("data argument must be a bytes-like object, not 'str'")
            data = data.encode()
        data = bytes(data)
        if not self._out:
            n = _net.put(self._k, data, 0, False)
            if n < 0:
                return None if _big else self._broken()
            data = data[n:]
        if data:
            self._out.append(data)
            if _big and self._pump is None:
                self._pump = create_task(self._rest())
    def writelines(self, all):
        for x in all:
            self.write(x)
    async def _rest(self):
        try:
            await self.drain()
        except OSError:
            pass
        self._pump = None
    async def drain(self):
        if not self._out:
            return await sleep(0)
        while self._out:
            n = _net.put(self._k, self._out[0], 0, False)
            if n < 0:
                self._out = []
                self._broken()
            if n < len(self._out[0]):
                self._out[0] = self._out[0][n:]
                await _loop._on(self._k, 2)
            else:
                self._out.pop(0)
    def close(self):
        if _big and not self._shut:  # (with MicroPython wait_closed() does it)
            self._shut = True
            if self._out:
                self._end = create_task(self._last())
            else:
                self.s.close()
    async def _last(self):
        await self._rest()
        self.s.close()
    async def wait_closed(self):
        if not _big:
            self.s.close()
        elif self._shut and self._out:
            await self._end
    def abort(self):
        self._out, self._shut = [], True
        self.s.close()
    def is_closing(self):
        return self._shut
    def can_write_eof(self):
        return True
    def write_eof(self):
        _net.shut(self._k)
    def get_extra_info(self, name, default=None):
        if not _big:
            return self.e[name]
        return self.s.getpeername() if name == "peername" else self.s.getsockname() if name == "sockname" else self.s if name == "socket" else default
    aclose = wait_closed
    async def awrite(self, data, off=0, sz=-1):
        self.write(data[off:off + sz] if off or sz != -1 else data)
        await self.drain()
    awritestr = awrite
StreamReader = StreamWriter = Stream

async def _reach(host, port, more):  # a socket that is on
    import socket
    ip = await to_thread(socket.gethostbyname, host) if _big and not host.replace(".", "").isdigit() else socket.getaddrinfo(host, port)[0][-1][0]
    s = socket.socket()
    try:
        if more.get("local_addr"):
            s.bind(more["local_addr"])
        if not _net.call(s._k, ip, port):
            _net.fails("ENETUNREACH" if _big else "EHOSTUNREACH")
        while _net.way(s._k) == 0:
            await _loop._on(s._k, 2)
        w = _net.way(s._k)
        if w != 1 and _big:
            raise (ConnectionRefusedError if w == 2 else OSError)(111 if w == 2 else 113, "Connect call failed %r" % ((ip, port),))
        if w != 1:
            _net.fails("ECONNRESET" if w == 2 else "ECONNABORTED")
    except BaseException:
        s.close()
        raise
    return s
async def open_connection(host=None, port=None, ssl=None, **more):
    s = await _reach(host, port, more)
    x = Stream(s, {"peername": (host, port)})
    return x, x
class Server:
    def __init__(self, s, made):  # made(end): what is done with a caller
        self.sockets, self._made, self._open = (s,), made, True
        self.task = create_task(self._serve(s))
    async def _serve(self, s):
        import socket
        while True:
            k = _net.accept(s._k, 0)
            if k is None:
                await _loop._on(s._k, 1)
                continue
            r = self._made(Stream(socket.socket(2, 1, 0, k), {"peername": _net.far(k)}))
            if _core.kind(r) in ("coroutine", "generator"):
                create_task(r)
    def close(self):
        if self._open:
            self._open = False
            self.task.cancel()
            self.sockets[0].close()
            self.sockets = ()
    def is_serving(self):
        return self._open
    async def start_serving(self):
        pass
    async def serve_forever(self):
        try:
            await self.task
        finally:
            self.close()
    async def wait_closed(self):
        if self._open or not _big:
            try:
                await self.task
            except CancelledError:
                pass
    async def __aenter__(self):
        return self
    async def __aexit__(self, kind, e, where):
        self.close()
def _door(host, port, backlog):
    import socket
    s = socket.socket()
    try:
        s.bind((host if host and host != "::" else "0.0.0.0", port or 0))
        s.listen(backlog or (100 if _big else 5))
    except OSError:
        s.close()
        raise
    s.setblocking(False)
    return s
async def start_server(cb, host=None, port=None, backlog=None, ssl=None, **more):
    return Server(_door(host, port, backlog), lambda x: cb(x, x))

# ---- The same with protocols, as only the big Python has it
class BaseProtocol:
    def connection_made(self, transport): pass
    def connection_lost(self, exc): pass
    def pause_writing(self): pass
    def resume_writing(self): pass
class Protocol(BaseProtocol):
    def data_received(self, data): pass
    def eof_received(self): pass
class DatagramProtocol(BaseProtocol):
    def datagram_received(self, data, addr): pass
    def error_received(self, exc): pass
BaseTransport = Transport = DatagramTransport = Stream
async def _speak(x, p):
    e = None
    try:
        while not x._shut:
            r = await x._get(65536, 0)
            if not r:
                p.eof_received()
                break
            p.data_received(r)
    except OSError as wrong:
        e = wrong
    x.close()
    p.connection_lost(e)
class _Post:  # of datagrams
    def __init__(self, s, p):
        self._s, self._p, self._shut = s, p, False
    def sendto(self, data, addr=None):
        self._s.send(data) if addr is None else self._s.sendto(data, addr)
    def close(self):
        if not self._shut:
            self._shut = True
            self._s.close()
            _loop.call_soon(self._p.connection_lost, None)
    abort = close
    def is_closing(self):
        return self._shut
    def get_extra_info(self, name, default=None):
        return self._s.getsockname() if name == "sockname" else self._s if name == "socket" else default
    async def _listen(self):
        while not self._shut:
            p = _net.take(self._s._k, 0)
            if p is None:
                await _loop._on(self._s._k, 1)
            else:
                self._p.datagram_received(p[0], (p[1], p[2]))
def _begin(x, factory):
    p = factory()
    p.connection_made(x)
    return p
async def _create_server(self, factory, host=None, port=None, backlog=100, **more):
    return Server(_door(host, port, backlog), lambda x: _speak(x, _begin(x, factory)))
async def _create_connection(self, factory, host=None, port=None, **more):
    x = Stream(await _reach(host, port, more))
    p = _begin(x, factory)
    create_task(_speak(x, p))
    return x, p
async def _create_datagram_endpoint(self, factory, local_addr=None, remote_addr=None, allow_broadcast=None, sock=None, **more):
    import socket
    s = sock or socket.socket(2, 2)
    s.setblocking(False)
    if allow_broadcast:
        s.setsockopt(1, 6, 1)
    if local_addr:
        s.bind(local_addr)
    if remote_addr:
        s.connect(remote_addr)
    p = factory()
    x = _Post(s, p)
    p.connection_made(x)
    create_task(x._listen())
    return x, p
async def _sock_accept(self, s):
    while not _net.waits(s._k):
        await self._on(s._k, 1)
    c = s.accept()
    c[0].setblocking(False)
    return c
async def _sock_recv(self, s, n):
    while not s._waits():
        await self._on(s._k, 1)
    return s.recv(n)
async def _sock_recvfrom(self, s, n):
    while not s._waits():
        await self._on(s._k, 1)
    return s.recvfrom(n)
async def _sock_sendall(self, s, data):
    x = Stream(s)
    x._out.append(bytes(data))
    await x.drain()
async def _sock_connect(self, s, address):
    e = s._call(address)
    if e == "EINPROGRESS":
        await self._on(s._k, 2)
        e = s._call(address)
    if e and e != "EISCONN":
        _net.fails(e)
async def _getaddrinfo(self, host, port, **more):
    import socket
    return await to_thread(socket.getaddrinfo, host, port)
def _watch(self, x, mask, fn, args):
    k = x if type(x) is int else x.fileno()
    def again(f):
        if self._kept.get((k, mask)) is again and f._state == 1:
            fn(*args)
            if self._kept.get((k, mask)) is again:
                self._on(k, mask).add_done_callback(again)
    self._kept[(k, mask)] = again
    self._on(k, mask).add_done_callback(again)
def _unwatch(self, x, mask):
    return self._kept.pop((x if type(x) is int else x.fileno(), mask), None) is not None
if _big:
    Loop.create_server, Loop.create_connection, Loop.create_datagram_endpoint = _create_server, _create_connection, _create_datagram_endpoint
    Loop.sock_accept, Loop.sock_recv, Loop.sock_recvfrom, Loop.sock_sendall, Loop.sock_connect, Loop.getaddrinfo = _sock_accept, _sock_recv, _sock_recvfrom, _sock_sendall, _sock_connect, _getaddrinfo
    Loop.add_reader, Loop.remove_reader = lambda self, x, fn, *args: _watch(self, x, 1, fn, args), lambda self, x: _unwatch(self, x, 1)
    Loop.add_writer, Loop.remove_writer = lambda self, x, fn, *args: _watch(self, x, 2, fn, args), lambda self, x: _unwatch(self, x, 2)
)py", nullptr},
    {"uasyncio", kMicro, R"py(
from asyncio import *
from asyncio import Stream, StreamReader, StreamWriter, Server, open_connection, start_server
from asyncio import sleep, sleep_ms, run, create_task, gather, wait_for, wait_for_ms, Event, Lock, ThreadSafeFlag, current_task, get_event_loop, new_event_loop
from asyncio import CancelledError, TimeoutError, Task, Loop
)py", nullptr},
    {"collections", kBoth, R"py(
import _core
from _collections import deque, defaultdict, OrderedDict
class _Row:
    def __init__(self, *row, **named):
        names = self._fields
        row = list(row)
        if len(row) > len(names):
            raise TypeError("%s() takes %d positional arguments but %d were given" % (self.__class__.__name__, len(names) + 1, len(row) + 1))
        for n in names[len(row):]:
            if n in named:
                row.append(named.pop(n))
            elif n in self._field_defaults:
                row.append(self._field_defaults[n])
            else:
                raise TypeError("%s() missing 1 required positional argument: '%s'" % (self.__class__.__name__, n))
        if named:
            raise TypeError("%s() got an unexpected keyword argument '%s'" % (self.__class__.__name__, list(named)[0]))
        self._row = tuple(row)
        for n, x in zip(names, row):
            setattr(self, n, x)
    def __getitem__(self, i):
        return self._row[i]
    def __iter__(self):
        return iter(self._row)
    def __len__(self):
        return len(self._row)
    def __contains__(self, x):
        return x in self._row
    def __hash__(self):
        return hash(self._row)
    def __eq__(self, other):
        return self._row == (other._row if isinstance(other, _Row) else other)
    def __lt__(self, other):
        return self._row < (other._row if isinstance(other, _Row) else other)
    def __le__(self, other):
        return self._row <= (other._row if isinstance(other, _Row) else other)
    def __gt__(self, other):
        return self._row > (other._row if isinstance(other, _Row) else other)
    def __ge__(self, other):
        return self._row >= (other._row if isinstance(other, _Row) else other)
    def __add__(self, other):
        return self._row + tuple(other)
    def __repr__(self):
        return self.__class__.__name__ + "(" + ", ".join(["%s=%r" % x for x in zip(self._fields, self._row)]) + ")"
    def _asdict(self):
        return dict(zip(self._fields, self._row))
    def _replace(self, **named):
        return self.__class__(*[named.get(n, x) for n, x in zip(self._fields, self._row)])
    def index(self, x):
        return self._row.index(x)
    def count(self, x):
        return self._row.count(x)
def namedtuple(typename, field_names, rename=False, defaults=None, module=None):
    if isinstance(field_names, str):
        field_names = field_names.replace(",", " ").split()
    class made(_Row): pass
    made._fields = tuple(field_names)
    made._field_defaults = dict(zip(made._fields[len(made._fields) - len(defaults):], defaults)) if defaults else {}
    return _core.named(made, typename)
class ChainMap:
    def __init__(self, *maps):
        self.maps = list(maps) or [{}]
    def __getitem__(self, k):
        for d in self.maps:
            if k in d:
                return d[k]
        return self.__missing__(k)
    def __missing__(self, k):
        raise KeyError(k)
    def get(self, k, default=None):
        return self[k] if k in self else default
    def _all(self):
        d = {}
        for m in reversed(self.maps):
            d.update(m)
        return d
    def __len__(self): return len(self._all())
    def __iter__(self): return iter(self._all())
    def __contains__(self, k): return any([k in d for d in self.maps])
    def __bool__(self): return any([bool(d) for d in self.maps])
    def __eq__(self, other): return self._all() == (other._all() if isinstance(other, ChainMap) else other)
    def __repr__(self): return "%s(%s)" % (self.__class__.__name__, ", ".join([repr(d) for d in self.maps]))
    def keys(self): return self._all().keys()
    def values(self): return self._all().values()
    def items(self): return self._all().items()
    def new_child(self, m=None, **named): return self.__class__(dict(m or {}, **named), *self.maps)
    @property
    def parents(self): return self.__class__(*self.maps[1:])
    def copy(self): return self.__class__(dict(self.maps[0]), *self.maps[1:])
    def __setitem__(self, k, v): self.maps[0][k] = v
    def __delitem__(self, k): del self.maps[0][k]
    def pop(self, k, *args): return self.maps[0].pop(k, *args)
    def clear(self): self.maps[0].clear()
    def update(self, *of, **named): self.maps[0].update(*of, **named)
class UserDict:
    def __init__(self, of=None, **named):
        self.data = {}
        if of is not None:
            self.update(of)
        if named:
            self.update(named)
    def __getitem__(self, k):
        if k in self.data:
            return self.data[k]
        if hasattr(self.__class__, "__missing__"):
            return self.__class__.__missing__(self, k)
        raise KeyError(k)
    def get(self, k, default=None): return self[k] if k in self else default
    def __setitem__(self, k, v): self.data[k] = v
    def __delitem__(self, k): del self.data[k]
    def __len__(self): return len(self.data)
    def __iter__(self): return iter(self.data)
    def __contains__(self, k): return k in self.data
    def __eq__(self, other): return self.data == (other.data if isinstance(other, UserDict) else other)
    def __repr__(self): return repr(self.data)
    def keys(self): return self.data.keys()
    def values(self): return self.data.values()
    def items(self): return self.data.items()
    def update(self, of=(), **named):
        for k, v in (of.items() if hasattr(of, "items") else of):
            self[k] = v
        for k in named:
            self[k] = named[k]
    def pop(self, k, *args):
        if k in self:
            v = self[k]
            del self[k]
            return v
        if args:
            return args[0]
        raise KeyError(k)
    def setdefault(self, k, default=None):
        try: return self[k]
        except KeyError: self[k] = default
        return default
    def clear(self): self.data.clear()
    def copy(self): return self.__class__(self.data)
class UserList:
    def __init__(self, of=None): self.data = [] if of is None else list(of)
    def __getitem__(self, i): return self.__class__(self.data[i]) if isinstance(i, slice) else self.data[i]
    def __setitem__(self, i, v): self.data[i] = v
    def __delitem__(self, i): del self.data[i]
    def __len__(self): return len(self.data)
    def __iter__(self): return iter(self.data)
    def __contains__(self, x): return x in self.data
    def __eq__(self, other): return self.data == (other.data if isinstance(other, UserList) else other)
    def __lt__(self, other): return self.data < (other.data if isinstance(other, UserList) else other)
    def __repr__(self): return repr(self.data)
    def __add__(self, other): return self.__class__(self.data + list(other))
    def __radd__(self, other): return self.__class__(list(other) + self.data)
    def __iadd__(self, other):
        self.data += list(other)
        return self
    def __mul__(self, n): return self.__class__(self.data * n)
    __rmul__ = __mul__
    def append(self, x): self.data.append(x)
    def insert(self, i, x): self.data.insert(i, x)
    def pop(self, i=-1): return self.data.pop(i)
    def remove(self, x): self.data.remove(x)
    def clear(self): self.data.clear()
    def copy(self): return self.__class__(self)
    def count(self, x): return self.data.count(x)
    def index(self, x, *args): return self.data.index(x, *args)
    def reverse(self): self.data.reverse()
    def sort(self, key=None, reverse=False): self.data.sort(key=key, reverse=reverse)
    def extend(self, other): self.data.extend(list(other))
class Counter:
    def __init__(self, of=None, **named):
        self._d = {}
        self.update(of, **named)
    def update(self, of=None, **named):
        d = self._d
        for k, n in (of.items() if hasattr(of, "items") else [(x, 1) for x in of or ()]):
            d[k] = d.get(k, 0) + n
        for k in named:
            d[k] = d.get(k, 0) + named[k]
    def subtract(self, of):
        for k, n in (of.items() if hasattr(of, "items") else [(x, 1) for x in of]):
            self._d[k] = self._d.get(k, 0) - n
    def __getitem__(self, k):
        return self._d.get(k, 0)
    def __setitem__(self, k, n):
        self._d[k] = n
    def __delitem__(self, k):
        del self._d[k]
    def __contains__(self, k):
        return k in self._d
    def __iter__(self):
        return iter(self._d)
    def __len__(self):
        return len(self._d)
    def __eq__(self, other):
        return self._d == (other._d if isinstance(other, Counter) else other)
    def __add__(self, other):
        r = Counter(self)
        r.update(other)
        return r
    def __repr__(self):
        return "Counter({" + ", ".join(["%r: %r" % x for x in self.most_common()]) + "})" if self._d else "Counter()"
    def get(self, k, other=None):
        return self._d.get(k, other)
    def keys(self):
        return self._d.keys()
    def values(self):
        return self._d.values()
    def items(self):
        return self._d.items()
    def total(self):
        return sum(self._d.values())
    def elements(self):
        for k, n in self._d.items():
            for i in range(n):
                yield k
    def most_common(self, n=None):
        all = sorted(self._d.items(), key=lambda x: x[1], reverse=True)
        return all if n is None else all[:n]
)py", nullptr},
    {"ucollections", kMicro, "from collections import *\nfrom collections import deque, namedtuple, OrderedDict\n", nullptr},
    {"itertools", kPi, R"py(
def count(start=0, step=1):
    while True:
        yield start
        start += step
def cycle(it):
    all = []
    for x in it:
        all.append(x)
        yield x
    while all:
        for x in all:
            yield x
def repeat(x, times=None):
    while times is None or times > 0:
        yield x
        if times is not None:
            times -= 1
def _chain(all):
    for it in all:
        for x in it:
            yield x
class chain:
    def __init__(self, *all):
        self._go = _chain(all)
    def __iter__(self):
        return self._go
    def __next__(self):
        return next(self._go)
    @staticmethod
    def from_iterable(all):
        return _chain(all)
def islice(it, *cut):
    cut = slice(*cut)
    at, end, by = cut.start or 0, cut.stop, cut.step or 1
    if end is not None and at >= end:
        return
    i = 0
    for x in it:
        if i == at:
            yield x
            at += by
        i += 1
        if end is not None and (i >= end or at >= end):
            return
def takewhile(ok, it):
    for x in it:
        if not ok(x):
            return
        yield x
def dropwhile(ok, it):
    drops = True
    for x in it:
        if drops and ok(x):
            continue
        drops = False
        yield x
def filterfalse(ok, it):
    for x in it:
        if not (ok(x) if ok else x):
            yield x
def compress(it, which):
    for x, yes in zip(it, which):
        if yes:
            yield x
def starmap(fn, it):
    for x in it:
        yield fn(*x)
def accumulate(it, func=None, initial=None):
    sum, first = initial, initial is None
    if not first:
        yield sum
    for x in it:
        sum = x if first else func(sum, x) if func else sum + x
        first = False
        yield sum
def zip_longest(*all, fillvalue=None):
    all, end = [iter(i) for i in all], []
    while True:
        row, some = [], False
        for i in all:
            x = next(i, end)
            some = some or x is not end
            row.append(fillvalue if x is end else x)
        if not some:
            return
        yield tuple(row)
def pairwise(it):
    first, last = True, None
    for x in it:
        if not first:
            yield last, x
        first, last = False, x
def batched(it, n):
    row = []
    for x in it:
        row.append(x)
        if len(row) == n:
            yield tuple(row)
            row = []
    if row:
        yield tuple(row)
def product(*all, repeat=1):
    all = [list(i) for i in all] * repeat
    at = [0] * len(all)
    if any(not i for i in all):
        return
    while True:
        yield tuple([i[k] for i, k in zip(all, at)])
        n = len(at) - 1
        while n >= 0:
            at[n] += 1
            if at[n] < len(all[n]):
                break
            at[n] = 0
            n -= 1
        if n < 0:
            return
def permutations(it, r=None):
    all = list(it)
    r = len(all) if r is None else r
    for at in product(range(len(all)), repeat=r):
        if len(set(at)) == r:
            yield tuple([all[k] for k in at])
def combinations(it, r):
    all = list(it)
    n, at = len(all), list(range(r))
    if r > n:
        return
    while True:
        yield tuple([all[k] for k in at])
        i = r - 1
        while i >= 0 and at[i] == i + n - r:
            i -= 1
        if i < 0:
            return
        at[i] += 1
        for k in range(i + 1, r):
            at[k] = at[k - 1] + 1
def combinations_with_replacement(it, r):
    all = list(it)
    for at in product(range(len(all)), repeat=r):
        if list(at) == sorted(at):
            yield tuple([all[k] for k in at])
def groupby(it, key=None):
    row, last = [], None
    for x in it:
        k = key(x) if key else x
        if row and k != last:
            yield last, iter(row)
            row = []
        last = k
        row.append(x)
    if row:
        yield last, iter(row)
def tee(it, n=2):
    all = list(it)
    return tuple([iter(all) for i in range(n)])
)py", nullptr},
    {"functools", kMicro, R"py(
class partial:
    def __init__(self, func, *args, **keywords):
        self.func, self.args, self.keywords = func, args, keywords
    def __call__(self, *args, **more):
        named = dict(self.keywords)
        named.update(more)
        return self.func(*self.args, *args, **named)
partialmethod = partial
def reduce(fn, it, *first):
    it = iter(it)
    r = first[0] if first else next(it)
    for x in it:
        r = fn(r, x)
    return r
class _Info:
    def __init__(self, hits, misses, maxsize, currsize):
        self.hits, self.misses, self.maxsize, self.currsize = hits, misses, maxsize, currsize
    def __repr__(self):
        return "CacheInfo(hits=%d, misses=%d, maxsize=%r, currsize=%d)" % (self.hits, self.misses, self.maxsize, self.currsize)
class _Cached:
    def __init__(self, fn, most):
        self.__wrapped__, self._most, self._known, self._hits, self._misses = fn, most, {}, 0, 0
    def __call__(self, *args, **named):
        key = args if not named else (args, tuple(named.items()))
        known = self._known
        if key in known:
            self._hits += 1
            if self._most is not None:
                known[key] = known.pop(key)
            return known[key]
        self._misses += 1
        r = self.__wrapped__(*args, **named)
        if self._most is not None and len(known) >= self._most:
            if not self._most:
                return r
            del known[next(iter(known))]
        known[key] = r
        return r
    def cache_info(self):
        return _Info(self._hits, self._misses, self._most, len(self._known))
    def cache_clear(self):
        self._known, self._hits, self._misses = {}, 0, 0
def lru_cache(maxsize=128, typed=False):
    if callable(maxsize):
        return _Cached(maxsize, 128)
    return lambda fn: _Cached(fn, maxsize)
def cache(fn):
    return _Cached(fn, None)
def wraps(fn, *more):
    return lambda g: g
def update_wrapper(g, fn, *more):
    return g
def cmp_to_key(cmp):
    class K:
        def __init__(self, x):
            self.x = x
        def __lt__(self, other):
            return cmp(self.x, other.x) < 0
        def __gt__(self, other):
            return cmp(self.x, other.x) > 0
        def __eq__(self, other):
            return cmp(self.x, other.x) == 0
    return K
def total_ordering(cls):
    return cls
)py", nullptr},
    {"csv", kPi, R"py(
import _core
QUOTE_MINIMAL, QUOTE_ALL, QUOTE_NONNUMERIC, QUOTE_NONE = 0, 1, 2, 3
class Error(Exception): pass
class _Way:
    def __init__(self, dialect="excel", delimiter=None, quotechar='"', quoting=0, lineterminator="\r\n", skipinitialspace=False, **more):
        self.delimiter, self.quotechar, self.quoting = delimiter or ("\t" if dialect == "excel-tab" else ","), quotechar, quoting
        self.lineterminator, self.skipinitialspace = "\n" if dialect == "unix" else lineterminator, skipinitialspace
class _Reader:
    def __init__(self, it, way):
        self._it, self._way, self.line_num = iter(it), way, 0
    def __iter__(self):
        return self
    def __next__(self):
        w = self._way
        line = next(self._it)
        self.line_num += 1
        row = _core.split(line, w.delimiter, w.quotechar, w.skipinitialspace)
        while row is None:
            more = next(self._it, None)
            if more is None:
                raise Error("unexpected end of data")
            line += more
            self.line_num += 1
            row = _core.split(line, w.delimiter, w.quotechar, w.skipinitialspace)
        if w.quoting == QUOTE_NONNUMERIC:
            row = [float(x) if x and x[0] in "0123456789+-." else x for x in row]
        return row
class _Writer:
    def __init__(self, f, way):
        self._f, self._way = f, way
    def writerow(self, row):
        w = self._way
        return self._f.write(_core.join(row, w.delimiter, w.quotechar, w.quoting) + w.lineterminator)
    def writerows(self, rows):
        for r in rows:
            self.writerow(r)
def reader(f, dialect="excel", **way):
    return _Reader(f, _Way(dialect, **way))
def writer(f, dialect="excel", **way):
    return _Writer(f, _Way(dialect, **way))
class DictReader:
    def __init__(self, f, fieldnames=None, restkey=None, restval=None, dialect="excel", **way):
        self._r, self._names, self._key, self._val = reader(f, dialect, **way), fieldnames, restkey, restval
    def _get(self):
        if self._names is None:
            self._names = next(self._r, None)
        return self._names
    fieldnames = property(_get)
    def __iter__(self):
        return self
    def __next__(self):
        names = self._get()
        row = next(self._r)
        while not row:
            row = next(self._r)
        d = dict(zip(names, row))
        if len(row) > len(names):
            d[self._key] = row[len(names):]
        for n in names[len(row):]:
            d[n] = self._val
        return d
class DictWriter:
    def __init__(self, f, fieldnames, restval="", extrasaction="raise", dialect="excel", **way):
        self._w, self.fieldnames, self._val, self._raise = writer(f, dialect, **way), fieldnames, restval, extrasaction == "raise"
    def writeheader(self):
        return self._w.writerow(self.fieldnames)
    def writerow(self, d):
        if self._raise:
            wrong = [k for k in d if k not in self.fieldnames]
            if wrong:
                raise ValueError("dict contains fields not in fieldnames: " + ", ".join([repr(x) for x in wrong]))
        return self._w.writerow([d.get(n, self._val) for n in self.fieldnames])
    def writerows(self, rows):
        for d in rows:
            self.writerow(d)
)py", nullptr},
    {"logging", kBoth, R"py(
import sys, time, _core
CRITICAL, FATAL, ERROR, WARNING, WARN, INFO, DEBUG, NOTSET = 50, 50, 40, 30, 30, 20, 10, 0
_names = {50: "CRITICAL", 40: "ERROR", 30: "WARNING", 20: "INFO", 10: "DEBUG", 0: "NOTSET"}
BASIC_FORMAT = "%(levelname)s:%(name)s:%(message)s"
def getLevelName(n):
    return _names.get(n, "Level %s" % n)
class LogRecord:
    def __init__(self, name, level, text):
        self.name, self.levelno, self.levelname, self.message = name, level, getLevelName(level), text
        self.created = time.time()
        self.msecs = int(self.created * 1000) % 1000
    def getMessage(self):
        return self.message
class Formatter:
    def __init__(self, fmt=None, datefmt=None, style="%"):
        self._fmt, self._date, self._style = fmt or ("{message}" if style == "{" else "%(message)s"), datefmt, style
    def formatTime(self, r, datefmt=None):
        t = time.localtime(r.created)
        if datefmt or self._date:
            return time.strftime(datefmt or self._date, t)
        return "%04d-%02d-%02d %02d:%02d:%02d,%03d" % (tuple(t[:6]) + (r.msecs,))
    def format(self, r):
        d = {"name": r.name, "levelname": r.levelname, "levelno": r.levelno, "message": r.message, "msecs": r.msecs, "created": r.created, "threadName": "MainThread",
             "module": "main", "filename": "main.py", "funcName": "<module>", "lineno": _core.line(), "process": 1000}
        if "asctime" in self._fmt:
            d["asctime"] = self.formatTime(r)
        return self._fmt % d if self._style == "%" else self._fmt.format(**d)
class Handler:
    def __init__(self, level=NOTSET):
        self.level, self.formatter = level, None
    def setLevel(self, level):
        self.level = _level(level)
    def setFormatter(self, f):
        self.formatter = f
    def format(self, r):
        return (self.formatter or Formatter(BASIC_FORMAT)).format(r)
    def handle(self, r):
        if r.levelno >= self.level:
            self.emit(r)
    def close(self):
        pass
class StreamHandler(Handler):
    terminator = "\n"
    def __init__(self, stream=None):
        super().__init__()
        self.stream = stream or sys.stderr
    def emit(self, r):
        self.stream.write(self.format(r) + self.terminator)
        self.flush()
    def flush(self):
        self.stream.flush()
class FileHandler(StreamHandler):
    def __init__(self, filename, mode="a", encoding=None, delay=False):
        super().__init__(open(filename, mode))
    def close(self):
        self.stream.close()
class NullHandler(Handler):
    def emit(self, r):
        pass
def _level(x):
    if isinstance(x, str):
        for n in _names:
            if _names[n] == x.upper():
                return n
        raise ValueError("Unknown level: %r" % x)
    return x
class Logger:
    def __init__(self, name, level=NOTSET):
        self.name, self.level, self.handlers, self.propagate, self.disabled = name, level, [], True, False
    def setLevel(self, level):
        self.level = _level(level)
    def getEffectiveLevel(self):
        return self.level or root.level
    def isEnabledFor(self, level):
        return level >= self.getEffectiveLevel()
    def addHandler(self, h):
        if h not in self.handlers:
            self.handlers.append(h)
    def removeHandler(self, h):
        if h in self.handlers:
            self.handlers.remove(h)
    def hasHandlers(self):
        return bool(self.handlers or (self.propagate and root.handlers))
    def getChild(self, name):
        return getLogger(self.name + "." + name)
    def log(self, level, msg, *args, exc_info=None, extra=None, stack_info=False):
        if self.disabled or not self.isEnabledFor(level):
            return
        text = str(msg) if not args else str(msg) % (args[0] if len(args) == 1 and isinstance(args[0], dict) else args)
        if exc_info:
            text += "\n" + _core.trace().rstrip()
        r = LogRecord(self.name, level, text)
        some = False
        for h in self.handlers + (root.handlers if self.propagate and self is not root else []):
            h.handle(r)
            some = True
        if not some and level >= WARNING:
            sys.stderr.write(text + "\n")
    def debug(self, msg, *args, **more):
        self.log(DEBUG, msg, *args, **more)
    def info(self, msg, *args, **more):
        self.log(INFO, msg, *args, **more)
    def warning(self, msg, *args, **more):
        self.log(WARNING, msg, *args, **more)
    warn = warning
    def error(self, msg, *args, **more):
        self.log(ERROR, msg, *args, **more)
    def critical(self, msg, *args, **more):
        self.log(CRITICAL, msg, *args, **more)
    fatal = critical
    def exception(self, msg, *args, **more):
        self.log(ERROR, msg, *args, exc_info=True, **more)
root = Logger("root", WARNING)
_all = {}
def getLogger(name=None):
    if not name or name == "root":
        return root
    if name not in _all:
        _all[name] = Logger(name)
    return _all[name]
def basicConfig(filename=None, filemode="a", format=None, datefmt=None, style="%", level=None, stream=None, handlers=None, force=False, encoding=None):
    if force:
        root.handlers = []
    if not root.handlers:
        for h in handlers or [FileHandler(filename, filemode) if filename else StreamHandler(stream)]:
            if h.formatter is None:
                h.setFormatter(Formatter(format or BASIC_FORMAT, datefmt, style))
            root.addHandler(h)
        if level is not None:
            root.setLevel(level)
def _ready():
    if not root.handlers:
        basicConfig()
def debug(msg, *args, **more):
    _ready(), root.debug(msg, *args, **more)
def info(msg, *args, **more):
    _ready(), root.info(msg, *args, **more)
def warning(msg, *args, **more):
    _ready(), root.warning(msg, *args, **more)
warn = warning
def error(msg, *args, **more):
    _ready(), root.error(msg, *args, **more)
def critical(msg, *args, **more):
    _ready(), root.critical(msg, *args, **more)
def exception(msg, *args, **more):
    _ready(), root.exception(msg, *args, **more)
def log(level, msg, *args, **more):
    _ready(), root.log(level, msg, *args, **more)
def disable(level=CRITICAL):
    root.disabled = True
def shutdown():
    pass
)py", nullptr},
    {"heapq", kBoth, R"py(
def _up(h, i):
    x = h[i]
    while i and x < h[(i - 1) // 2]:
        h[i] = h[(i - 1) // 2]
        i = (i - 1) // 2
    h[i] = x
def _down(h, i):
    x, n = h[i], len(h)
    while 2 * i + 1 < n:
        k = 2 * i + 1
        if k + 1 < n and h[k + 1] < h[k]:
            k += 1
        if not h[k] < x:
            break
        h[i] = h[k]
        i = k
    h[i] = x
def heappush(h, x):
    h.append(x)
    _up(h, len(h) - 1)
def heappop(h):
    last = h.pop()
    if not h:
        return last
    first, h[0] = h[0], last
    _down(h, 0)
    return first
def heapify(h):
    for i in range(len(h) // 2 - 1, -1, -1):
        _down(h, i)
def heapreplace(h, x):
    first, h[0] = h[0], x
    _down(h, 0)
    return first
def heappushpop(h, x):
    return heapreplace(h, x) if h and h[0] < x else x
def nlargest(n, it, key=None):
    return sorted(it, key=key, reverse=True)[:n]
def nsmallest(n, it, key=None):
    return sorted(it, key=key)[:n]
def merge(*all):
    return iter(sorted([x for it in all for x in it]))
)py", nullptr},
    {"uheapq", kMicro, "from heapq import *\n", nullptr},
    {"bisect", kBoth, R"py(
def bisect_left(a, x, lo=0, hi=None):
    hi = len(a) if hi is None else hi
    while lo < hi:
        m = (lo + hi) // 2
        if a[m] < x:
            lo = m + 1
        else:
            hi = m
    return lo
def bisect_right(a, x, lo=0, hi=None):
    hi = len(a) if hi is None else hi
    while lo < hi:
        m = (lo + hi) // 2
        if x < a[m]:
            hi = m
        else:
            lo = m + 1
    return lo
bisect = bisect_right
def insort_right(a, x):
    a.insert(bisect_right(a, x), x)
insort = insort_right
def insort_left(a, x):
    a.insert(bisect_left(a, x), x)
)py", nullptr},
    {"copy", kBoth, R"py(
import _core
def copy(x):
    if hasattr(x, "__copy__"):
        return x.__copy__()
    if isinstance(x, (list, dict, set, bytearray)):
        return x[:] if isinstance(x, (list, bytearray)) else x.copy()
    return _core.twin(x)
def deepcopy(x, memo=None):
    if x is None or isinstance(x, (int, float, str, bytes)):
        return x
    memo = {} if memo is None else memo
    if id(x) in memo:
        return memo[id(x)]
    if isinstance(x, list):
        r = memo[id(x)] = []
        for y in x:
            r.append(deepcopy(y, memo))
        return r
    if isinstance(x, dict):
        r = memo[id(x)] = {}
        for k in x:
            r[deepcopy(k, memo)] = deepcopy(x[k], memo)
        return r
    if isinstance(x, (tuple, set)):
        return type(x)([deepcopy(y, memo) for y in x])
    if hasattr(x, "__deepcopy__"):
        r = memo[id(x)] = x.__deepcopy__(memo)
        return r
    r = memo[id(x)] = copy(x)
    if r is not x:
        for name, y in _core.attrs(x):
            setattr(r, name, deepcopy(y, memo))
    return r
)py", nullptr},
    {"string", kPi, R"py(
ascii_lowercase = "abcdefghijklmnopqrstuvwxyz"
ascii_uppercase = "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
ascii_letters = ascii_lowercase + ascii_uppercase
digits = "0123456789"
hexdigits = digits + "abcdefABCDEF"
octdigits = "01234567"
punctuation = "!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~"
whitespace = " \t\n\r\x0b\x0c"
printable = digits + ascii_letters + punctuation + whitespace
def capwords(s, sep=None):
    return (sep or " ").join([w.capitalize() for w in s.split(sep)])
)py", nullptr},
    {"__future__", kBoth, "annotations = division = print_function = unicode_literals = absolute_import = generator_stop = None\n", nullptr},
    {"dataclasses", kPi, R"py(
import _core
class _Missing: pass
MISSING = _Missing()
class Field:
    def __init__(self, default, factory, init, repr, compare):
        self.default, self.default_factory, self.init, self.repr, self.compare, self.name = default, factory, init, repr, compare, None
    type = property(lambda self: self._of.__annotations__[self.name])
def field(default=MISSING, default_factory=MISSING, init=True, repr=True, compare=True, hash=None, metadata=None, kw_only=False):
    return Field(default, default_factory, init, repr, compare)
class FrozenInstanceError(AttributeError): pass
def _of(cls):
    r = {}
    for c in reversed(_core.bases(cls)[1:]):
        r.update(dict(_core.attrs(c)).get("__dataclass_fields__", {}))
    own = dict(_core.attrs(cls))
    for n in _core.hints(cls):
        f = own.get(n, MISSING)
        if not isinstance(f, Field):
            f = Field(f, MISSING, True, True, True)
        f.name, f._of = n, cls
        r[n] = f
    return list(r.values())
class FrozenInstanceError(AttributeError): pass
def _fixed(self, name, value=MISSING):
    raise FrozenInstanceError("cannot %s field %r" % ("delete" if value is MISSING else "assign to", name))
def dataclass(cls=None, init=True, repr=True, eq=True, order=False, unsafe_hash=False, frozen=False, slots=False, kw_only=False):
    if cls is None:
        return lambda c: dataclass(c, init, repr, eq, order, unsafe_hash, frozen)
    all = _of(cls)
    own = [n for n, x in _core.attrs(cls)]
    name = cls.__name__
    def begin(self, *args, **named):
        i = 0
        for f in all:
            if f.init and i < len(args):
                x = args[i]
                i += 1
            elif f.init and f.name in named:
                x = named.pop(f.name)
            elif f.default is not MISSING:
                x = f.default
            elif f.default_factory is not MISSING:
                x = f.default_factory()
            elif f.init:
                raise TypeError("%s.__init__() missing 1 required positional argument: '%s'" % (name, f.name))
            else:
                continue
            _core.put(self, f.name, x)
        if i < len(args):
            raise TypeError("%s.__init__() takes %d positional arguments but %d were given" % (name, len(all) + 1, len(args) + 1))
        if named:
            raise TypeError("%s.__init__() got an unexpected keyword argument '%s'" % (name, list(named)[0]))
        if hasattr(self, "__post_init__"):
            self.__post_init__()
    def row(self):
        return [getattr(self, f.name) for f in all if f.compare]
    if init and "__init__" not in own:
        cls.__init__ = begin
    if repr and "__repr__" not in own:
        cls.__repr__ = lambda self: self.__class__.__name__ + "(" + ", ".join(["%s=%r" % (f.name, getattr(self, f.name)) for f in all if f.repr]) + ")"
    if eq and "__eq__" not in own:
        cls.__eq__ = lambda self, other: row(self) == row(other) if type(other) is type(self) else NotImplemented
    if order:
        cls.__lt__ = lambda self, other: row(self) < row(other) if type(other) is type(self) else NotImplemented
        cls.__le__ = lambda self, other: row(self) <= row(other) if type(other) is type(self) else NotImplemented
        cls.__gt__ = lambda self, other: row(self) > row(other) if type(other) is type(self) else NotImplemented
        cls.__ge__ = lambda self, other: row(self) >= row(other) if type(other) is type(self) else NotImplemented
    if frozen:
        cls.__hash__ = lambda self: hash(tuple(row(self)))
        cls.__setattr__, cls.__delattr__ = _fixed, _fixed
    cls.__dataclass_fields__ = {f.name: f for f in all}
    for f in all:
        if f.name in own and f.default is MISSING:
            _core.drop(cls, f.name)
        elif f.name in own:
            _core.put(cls, f.name, f.default)
    return cls
def fields(x):
    return tuple(x.__dataclass_fields__.values())
def is_dataclass(x):
    return hasattr(x, "__dataclass_fields__")
def asdict(x):
    if is_dataclass(x):
        return {f.name: asdict(getattr(x, f.name)) for f in fields(x)}
    if isinstance(x, (list, tuple)):
        return type(x)([asdict(y) for y in x])
    if isinstance(x, dict):
        return {k: asdict(x[k]) for k in x}
    return x
def astuple(x):
    return tuple([getattr(x, f.name) for f in fields(x)])
def replace(_of, **named):
    d = {f.name: getattr(_of, f.name) for f in fields(_of) if f.init}
    d.update(named)
    return _of.__class__(**d)
)py", nullptr},
    {"enum", kPi, R"py(
import _core
_type = type
class auto: pass
class Enum:
    def __init_subclass__(cls):
        all, last = {}, 0
        for c in reversed(_core.bases(cls)[1:]):
            all.update(getattr(c, "__members__", {}))
        for name, x in _core.attrs(cls):
            if name[0] == "_" or _core.isfunction(x):
                continue
            x = x if x is not auto and not isinstance(x, auto) else cls._next(last)
            last = x
            for m in all.values():
                if m.value == x:
                    break
            else:
                m = _core.bare(cls)
                m.name = m._name_ = name
                m.value = m._value_ = x
            all[name] = m
            _core.put(cls, name, m)
        cls.__members__ = all
    def _next(last):
        return last + 1
    _next = staticmethod(_next)
    def __call_class__(cls, x, names=None, module=None, qualname=None, type=None, start=1):
        if names is not None:
            all, last = dict(names) if isinstance(names, dict) else {}, None
            for n in () if all else names.replace(",", " ").split() if isinstance(names, str) else names:
                if isinstance(n, str):
                    all[n] = last = start if last is None else cls._next(last)
                else:
                    all[n[0]] = n[1]
            return _type(x, (cls,), all)
        for m in cls.__members__.values():
            if m.value == x:
                return m
        raise ValueError("%r is not a valid %s" % (x, cls.__name__))
    def __repr__(self):
        return "<%s.%s: %r>" % (self.__class__.__name__, self.name, self.value)
    def __str__(self):
        return "%s.%s" % (self.__class__.__name__, self.name)
    def __hash__(self):
        return hash(self.name)
    def __eq__(self, other):
        return self is other
class IntEnum(Enum):
    def __int__(self):
        return self.value
    __index__ = __int__
    def __str__(self):
        return str(self.value)
    def __eq__(self, other):
        return self.value == (other.value if isinstance(other, Enum) else other)
    def __lt__(self, other):
        return self.value < int(other)
    def __le__(self, other):
        return self.value <= int(other)
    def __gt__(self, other):
        return self.value > int(other)
    def __ge__(self, other):
        return self.value >= int(other)
    def __add__(self, other):
        return self.value + int(other)
    __radd__ = __add__
    def __sub__(self, other):
        return self.value - int(other)
    def __mul__(self, other):
        return self.value * int(other)
    __rmul__ = __mul__
    def __and__(self, other):
        return self.value & int(other)
    def __or__(self, other):
        return self.value | int(other)
    def __hash__(self):
        return hash(self.value)
class StrEnum(Enum):
    def __str__(self):
        return self.value
    def __eq__(self, other):
        return self.value == (other.value if isinstance(other, Enum) else other)
    def __hash__(self):
        return hash(self.value)
class IntFlag(IntEnum):
    def _next(last):
        return last * 2 or 1
    _next = staticmethod(_next)
Flag = IntFlag
def unique(cls):
    return cls
)py", nullptr},
    {"argparse", kPi, R"py(
from types import SimpleNamespace as Namespace
class ArgumentParser:
    def __init__(self, description=None, **more):
        self._all = []
    def add_argument(self, *names, dest=None, default=None, type=None, action=None, help=None, **more):
        name = dest or [n for n in names if n[:2] == "--" or n[0] != "-" or len(names) == 1][0].lstrip("-").replace("-", "_")
        if action in ("store_true", "store_false") and default is None:
            default = action == "store_false"
        self._all.append((name, type(default) if type and isinstance(default, str) else default))
        return self
    def add_argument_group(self, *a, **k):
        return self
    add_mutually_exclusive_group = add_argument_group
    def set_defaults(self, **named):
        for k in named:
            self._all.append((k, named[k]))
    def parse_args(self, args=None, namespace=None):
        return Namespace(**dict(self._all))
    def parse_known_args(self, args=None, namespace=None):
        return self.parse_args(), []
)py", nullptr},
    {"platform", kPi, "import os\ndef system():\n    return 'Linux'\ndef machine():\n    return 'aarch64'\ndef node():\n    return os.uname().nodename\ndef release():\n    return os.uname().release\n"
                       "def version():\n    return os.uname().version\ndef uname():\n    return os.uname()\ndef processor():\n    return ''\ndef architecture():\n    return ('64bit', 'ELF')\n"
                       "def python_version():\n    return '3.13.5'\ndef python_version_tuple():\n    return ('3', '13', '5')\ndef python_implementation():\n    return 'CPython'\n"
                       "def platform(aliased=False, terse=False):\n    return 'Linux-%s-aarch64-with-glibc2.41' % os.uname().release\n", nullptr},
    {"traceback", kPi, R"py(
import sys, _core
def format_exc(limit=None):
    return _core.trace()
def print_exc(limit=None, file=None):
    (file or sys.stderr).write(_core.trace())
def format_exception(*e):
    return [_core.trace()]
def print_exception(*e, file=None):
    print_exc(file=file)
)py", nullptr},
    {"pathlib", kPi, R"py(
import os, time
class Path:
    def __init__(self, *parts):
        self._p = os.path.join(*[str(p) for p in parts]) if parts else "."
    def __str__(self):
        return self._p
    __fspath__ = __str__
    def __repr__(self):
        return "PosixPath(%r)" % self._p
    def __truediv__(self, other):
        return Path(self._p, other)
    def __eq__(self, other):
        return isinstance(other, Path) and self._p == other._p
    def __lt__(self, other):
        return self._p < other._p
    def __hash__(self):
        return hash(self._p)
    name = property(lambda self: os.path.basename(self._p))
    parent = property(lambda self: Path(os.path.dirname(self._p) or "."))
    stem = property(lambda self: os.path.splitext(os.path.basename(self._p))[0])
    suffix = property(lambda self: os.path.splitext(self._p)[1])
    parts = property(lambda self: tuple(self._p.split("/")))
    def exists(self):
        return os.path.exists(self._p)
    def is_file(self):
        return os.path.isfile(self._p)
    def is_dir(self):
        return os.path.isdir(self._p)
    def open(self, mode="r", **more):
        return open(self._p, mode)
    def read_text(self, encoding=None):
        with open(self._p) as f:
            return f.read()
    def read_bytes(self):
        with open(self._p, "rb") as f:
            return f.read()
    def write_text(self, text, encoding=None):
        with open(self._p, "w") as f:
            return f.write(text)
    def write_bytes(self, data):
        with open(self._p, "wb") as f:
            return f.write(data)
    def unlink(self, missing_ok=False):
        if self.exists() or not missing_ok:
            os.remove(self._p)
    def mkdir(self, mode=511, parents=False, exist_ok=False):
        os.makedirs(self._p, exist_ok=exist_ok)
    def rename(self, to):
        os.rename(self._p, str(to))
        return Path(to)
    def iterdir(self):
        return iter([Path(self._p, n) if self._p != "." else Path(n) for n in os.listdir(self._p)])
    def glob(self, pattern):
        first, star, last = pattern.partition("*")
        return iter([p for p in self.iterdir() if p.name.startswith(first) and p.name.endswith(last)])
    def with_suffix(self, s):
        return Path(os.path.splitext(self._p)[0] + s)
    def with_name(self, n):
        return self.parent / n
    def resolve(self):
        return Path(os.path.abspath(self._p))
    absolute = resolve
    def joinpath(self, *more):
        return Path(self._p, *more)
    def touch(self):
        open(self._p, "a").close()
    def home():
        return Path("/home/pi")
    home = staticmethod(home)
    def cwd():
        return Path("/home/pi")
    cwd = staticmethod(cwd)
PurePath = PosixPath = Path
)py", nullptr},
    {"subprocess", kPi, R"py(
import io, sys, time, _shell
# Other programs, started from this one. On a Raspberry Pi with the lab's Linux each of them runs beside it, as a program of its own.
PIPE, STDOUT, DEVNULL = -1, -2, -3
class SubprocessError(Exception): pass
class TimeoutExpired(SubprocessError):
    def __init__(self, cmd, timeout, output=None, stderr=None):
        self.cmd, self.timeout, self.output, self.stdout, self.stderr = cmd, timeout, output, output, stderr
    def __str__(self):
        return "Command '%s' timed out after %s seconds" % (self.cmd, self.timeout)
class CalledProcessError(SubprocessError):
    def __init__(self, returncode, cmd, output=None, stderr=None):
        self.returncode, self.cmd, self.output, self.stdout, self.stderr = returncode, cmd, output, output, stderr
    def __str__(self):
        if self.returncode < 0:
            return "Command '%s' died with signal %d." % (self.cmd, -self.returncode)
        return "Command '%s' returned non-zero exit status %d." % (self.cmd, self.returncode)
class CompletedProcess:
    def __init__(self, args, returncode, stdout=None, stderr=None):
        self.args, self.returncode, self.stdout, self.stderr = args, returncode, stdout, stderr
    def check_returncode(self):
        if self.returncode:
            raise CalledProcessError(self.returncode, self.args, self.stdout, self.stderr)
    def __repr__(self):
        return "CompletedProcess(args=%r, returncode=%d%s%s)" % (self.args, self.returncode, "" if self.stdout is None else ", stdout=%r" % self.stdout, "" if self.stderr is None else ", stderr=%r" % self.stderr)
class _Old:  # on a computer without the lab's Linux a command has answered at once
    def __init__(self, p, args, shell, stdout, stderr, text):
        out, wrong, p.returncode = _shell.run(args, shell)
        if stderr == STDOUT:
            out, wrong = out + wrong, ""
        p.pid, p.stdin, p.stdout, p.stderr = 1302, None, self.pipe(out, stdout, text), self.pipe(wrong, stderr, text)
    def pipe(self, text, to, plain):
        if to is None:
            print(text, end="")
        elif to == PIPE:
            return io.StringIO(text) if plain else io.BytesIO(text.encode())
        elif hasattr(to, "write"):
            to.write(text)
class Popen:
    def __init__(self, args, bufsize=-1, executable=None, stdin=None, stdout=None, stderr=None, preexec_fn=None, close_fds=True, shell=False, cwd=None, env=None, universal_newlines=None, text=None,
                 encoding=None, errors=None, **more):
        self.args, self.returncode, self._sent = args, None, 0
        plain = bool(text or universal_newlines or encoding or errors)
        if _shell.linux() is None:
            _Old(self, args, shell, stdout, stderr, plain)
            return
        sys.stdout.flush()
        self.pid, i, o, e = _shell.begin(args, shell, stdin, stdout, stderr, cwd, env)
        self.stdin = _shell.Writes(i, plain) if i is not None else None
        self.stdout = _shell.Reads(o, plain) if o is not None else None
        self.stderr = _shell.Reads(e, plain) if e is not None else None
    def _ended(self, status):
        self.returncode = -self._sent if self._sent and status == 128 + self._sent else status
    def poll(self):
        if self.returncode is None:
            import _linux
            status = _linux.wait(self.pid, False)
            if status is not None:
                self._ended(status)
        return self.returncode
    def wait(self, timeout=None):
        if self.returncode is None:
            import _linux
            if timeout is None:
                self._ended(_linux.wait(self.pid))
            else:
                end = time.monotonic() + timeout
                while self.poll() is None:
                    if time.monotonic() >= end:
                        raise TimeoutExpired(self.args, timeout)
                    time.sleep(min(0.01, max(0.0005, end - time.monotonic())))
        return self.returncode
    def communicate(self, input=None, timeout=None):
        if self.returncode is not None and self.stdin is None:  # (the old way: all is there already)
            return self.stdout.read() if self.stdout else None, self.stderr.read() if self.stderr else None
        if self.stdin is not None:
            if input:
                try:
                    self.stdin.write(input)
                except BrokenPipeError:
                    pass
            self.stdin.close()
        if timeout is not None:
            end = time.monotonic() + timeout
            while self.poll() is None:
                for s in (self.stdout, self.stderr):
                    if s is not None:
                        s.more(False)
                if time.monotonic() >= end:
                    raise TimeoutExpired(self.args, timeout)
                time.sleep(min(0.01, max(0.0005, end - time.monotonic())))
        out = self.stdout.read() if self.stdout else None
        wrong = self.stderr.read() if self.stderr else None
        self.wait()
        return out, wrong
    def send_signal(self, sig):
        if self.returncode is None and _shell.linux() is not None:
            import _linux
            self._sent = int(sig)
            _linux.kill(self.pid, int(sig))
    def terminate(self):
        self.send_signal(15)
    def kill(self):
        self.send_signal(9)
    def __enter__(self):
        return self
    def __exit__(self, *a):
        for s in (self.stdin, self.stdout, self.stderr):
            if s is not None and hasattr(s, "close"):
                s.close()
        if self.returncode is None:
            self.wait()
def run(cmd, input=None, capture_output=False, timeout=None, check=False, **more):
    if capture_output:
        more["stdout"] = more["stderr"] = PIPE
    if input is not None:
        more["stdin"] = PIPE
    p = Popen(cmd, **more)
    try:
        out, wrong = p.communicate(input, timeout)
    except TimeoutExpired as e:
        p.kill()
        e.output, e.stderr = p.communicate()
        e.stdout = e.output
        raise
    if check and p.returncode:
        raise CalledProcessError(p.returncode, cmd, out, wrong)
    return CompletedProcess(cmd, p.returncode, out, wrong)
def call(cmd, timeout=None, **more):
    p = Popen(cmd, **more)
    try:
        return p.wait(timeout)
    except TimeoutExpired:
        p.kill()
        p.wait()
        raise
def check_call(cmd, **more):
    code = call(cmd, **more)
    if code:
        raise CalledProcessError(code, cmd)
    return 0
def check_output(cmd, **more):
    return run(cmd, stdout=PIPE, check=True, **more).stdout
def getstatusoutput(cmd, **more):
    p = Popen(cmd, shell=True, stdout=PIPE, stderr=STDOUT, text=True)
    out = p.communicate()[0]
    return p.returncode, out.rstrip("\n")
def getoutput(cmd, **more):
    return getstatusoutput(cmd)[1]
def list2cmdline(seq):
    import shlex
    return " ".join([shlex.quote(s) for s in seq])
)py", nullptr}};

}  // namespace

const std::vector<Book>& standardBooks() { return kBooks; }

}  // namespace ckt
