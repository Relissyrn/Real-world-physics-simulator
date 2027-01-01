// app/lab_python_side.cpp - what a program in this computer's Python meets instead of a Raspberry Pi (see lab_python.hpp)
//
// It runs there first, and then the program. (In pieces: a compiler takes no longer texts.)
#include "lab_python.hpp"

namespace dpapp {

std::string pythonSide() {
    std::string s;
    for (const char* const part : {
R"py(# A Raspberry Pi of the circuit lab, as a program finds it that runs in this computer's own Python.
# Its pins, buses and libraries are the lab's: what is done with them goes there and back (circuit/outside.cpp).
# Its time is the circuit's: what a thread computes counts as long as a Raspberry Pi would need for it.
import sys
sys.setswitchinterval(0.001)
import _thread, builtins, ctypes, io, marshal, msvcrt, os, signal, struct, threading, time, types, weakref
import importlib.util
from collections import deque
from importlib.machinery import ModuleSpec

HELLO, CALL, GET, SET, IMPORT, HELP, PRINT, BEGIN, LIVES, END, WAIT, WAKE, DONE, OVER, GONE, KNOWS, STOPPED, NETS = range(18)
THING, FUNCTION, BUFFER, LIST, METHOD, FAULT, ARRAY, KIND = range(8)

_in, _out = (msvcrt.open_osfhandle(int(h), way | os.O_BINARY) for h, way in zip(os.environ.pop("DP_LINK").split(","), (os.O_RDONLY, os.O_WRONLY)))
_events = os.dup(0)  # (While one thread waits for what comes in there, nobody else may even ask what kind of file it is: that would wait too.)
_nothing = os.open(os.devnull, os.O_RDONLY)
os.dup2(_nothing, 0)
os.close(_nothing)
_folder, _program = os.getcwd(), sys.argv[1]
_dumps, _loads, _ident, _allocate, _getframe = marshal.dumps, marshal.loads, _thread.get_ident, _thread.allocate_lock, sys._getframe
_real = types.SimpleNamespace(sleep=time.sleep, gmtime=time.gmtime, strftime=time.strftime, ctime=time.ctime, asctime=time.asctime, signal=signal.signal, getsignal=signal.getsignal,
                              start=threading.Thread.start, inner=threading.Thread._bootstrap_inner, join=threading.Thread.join, new=_thread.start_new_thread)


# ---- Threads and their time --------------------------------------------------------------------------------------------
_query = ctypes.PyDLL("kernel32").QueryThreadCycleTime  # (cycles that the thread has computed; PyDLL: no other thread gets in between)
_query.argtypes = (ctypes.c_void_p, ctypes.c_void_p)
_this = ctypes.c_void_p(-2)
ctypes.WinDLL("winmm").timeBeginPeriod(1)  # (else a thread that wants its turn gets it after 16 ms, not 1)


class Strand:  # a thread, or a function of the program that the lab calls
    __slots__ = ("id", "base", "mark", "count", "ref", "turn", "answer")

    def __init__(self, id, base):
        self.id, self.base, self.answer = id, base, None
        self.count = ctypes.c_ulonglong()
        self.ref = ctypes.byref(self.count)
        self.turn = _allocate()
        self.turn.acquire()
        self.mark = 0


_here, _strands, _slow, _numbers = {}, {}, 0.0, [0]


def _me():
    s = _here.get(_ident())
    return s if s is not None else _stranger()


def _used(s):
    _query(_this, s.ref)
    return s.count.value


def _now(s=None):
    s = s or _me()
    return s.base + (_used(s) - s.mark) * _slow


def _enter(s):
    _strands[s.id] = _here[_ident()] = s
    s.mark = _used(s)
    _tell(LIVES, threading.get_native_id())


def _leave(s):
    _here.pop(_ident(), None)
    _strands.pop(s.id, None)


def _number():
    with _door:
        _numbers[0] += 1
        return _numbers[0]


def _stranger():  # a thread that a package has started without Python's knowing
    first = _strands[0]
    s = Strand(_number(), max(t.base for t in list(_strands.values())))
    data = _dumps((BEGIN, 0, s.base, 0, 0, s.id), 2)
    with _door:
        os.write(_out, struct.pack("<I", len(data)) + data)
    _enter(s)
    return s


# ---- To the lab and back ---------------------------------------------------------------------------------------------------
_door, _reading, _waiting, _rest, _dead = _allocate(), _allocate(), set(), b"", []


def _line():  # of the program, that is at work here
    f = _getframe(2)
    while f is not None:
        if f.f_code.co_filename == _program:
            return f.f_lineno
        f = f.f_back
    return 0


def _tell(what, *more):  # without waiting for an answer
    s = _me()
    used = _used(s)
    data = _dumps((what, s.id, s.base + (used - s.mark) * _slow, used, _line() if s.id == 0 else 0) + more, 2)
    with _door:
        os.write(_out, struct.pack("<I", len(data)) + data)


def _receive():
    global _rest
    b = _rest
    while len(b) < 4 or len(b) < 4 + int.from_bytes(b[:4], "little"):
        if len(b) > 65536:  # a large one: all of it at once
            n = 4 + int.from_bytes(b[:4], "little")
            parts, have = [b], len(b)
            while have < n:
                more = os.read(_in, min(n - have, 1 << 20))
                if not more:
                    os._exit(1)
                parts.append(more)
                have += len(more)
            b = b"".join(parts)
            break
        more = os.read(_in, 65536)
        if not more:  # the lab is gone
            os._exit(1)
        b += more
    n = 4 + int.from_bytes(b[:4], "little")
    _rest = b[n:]
    return _loads(b[4:n])


def _trip(s, data):
    if _dead:
        _bury()
    _waiting.add(s)
    with _door:
        os.write(_out, struct.pack("<I", len(data)) + data)
    while s.answer is None:
        if _reading.acquire(False):  # one of those who wait reads for all
            while s.answer is None:
                a = _receive()
                t = _strands.get(a[0])
                if t is not None:
                    t.answer = a
                    if t is not s:
                        _let(t.turn)
            _reading.release()
        else:
            s.turn.acquire()
    _waiting.discard(s)
    for t in list(_waiting):
        if t.answer is None:
            _let(t.turn)
            break
    a, s.answer = s.answer, None
    if len(a) > 6:
        _written(a[6])
    return a


def _written(files):  # by the lab's libraries: a photo, say
    for name, data in files.items():
        path = os.path.join(_folder, name)
        try:
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with _files.open(path, "wb") as f:
                f.write(data)
        except OSError as e:
            print("(%s could not be written: %s)" % (name, e.strerror))


def _let(lock):
    try:
        lock.release()
    except RuntimeError:
        pass


def _ask(what, *more):
    s = _me()
    used = _used(s)
    a = _trip(s, _dumps((what, s.id, s.base + (used - s.mark) * _slow, used, _line() if s.id == 0 else 0) + more, 2))
    value = a[4] if a[3] else _take(a[4])
    s.base = a[2]
    s.mark = _used(s)
    if a[1]:
        return value
    if type(value) is KeyboardInterrupt:
        return _stopped()
    raise value


def _do(thing, name, args, names):  # calls something of the lab's
    lent = []
    args = _pack(args, lent) if args else ()
    names = {k: _give(v, lent) for k, v in names.items()} if names else None
    s = _me()
    used = _used(s)
    a = _trip(s, _dumps((CALL, s.id, s.base + (used - s.mark) * _slow, used, _line() if s.id == 0 else 0, (..., THING, thing), name, args, names), 2))
    value = a[4] if a[3] else a[4] if name is ... else _take(a[4])
    if a[5]:
        for k, now in a[5]:
            _restore(lent[k], now)
    s.base = a[2]
    s.mark = _used(s)
    if a[1]:
        return value
    if type(value) is KeyboardInterrupt:
        return _stopped()
    raise value


# ---- Values ----------------------------------------------------------------------------------------------------------------------
_PLAIN = frozenset((int, float, str, bool, bytes, complex, type(None)))
_NUMBERS = frozenset("bool int8 uint8 int16 uint16 int32 uint32 int64 uint64 float16 float32 float64 complex64 complex128".split())
_functions = {}


def _pack(args, lent):
    for x in args:
        if type(x) not in _PLAIN:
            return tuple([_give(x, lent) for x in args])
    return args


def _give(x, lent=None):
    t = type(x)
    if t in _PLAIN:
        return x
    if isinstance(x, Thing):
        return (..., THING, x._id)
    if t is Kind:
        return (..., THING, x._of)
    if isinstance(x, (list, tuple)):
        y = list(x) if _PLAIN.issuperset(map(type, x)) else [_give(v) for v in x]
        if isinstance(x, tuple):
            return tuple(y)
        if lent is None:
            return y
        lent.append(x)
        return (..., LIST, y)
    if isinstance(x, dict):
        return {_give(k): _give(v) for k, v in x.items()}
    if t.__module__ == "numpy" and hasattr(x, "tobytes"):
        if x.ndim == 0:
            return x.item()
        if x.dtype == "uint8" and x.ndim == 1:
            if lent is None:
                return x.tobytes()
            lent.append(x)
            return (..., BUFFER, x.tobytes())
        if x.dtype.name not in _NUMBERS or not x.dtype.isnative:
            return x.tolist()
        if lent is not None:
            lent.append(x)
        return (..., ARRAY, x.dtype.name, x.shape, x.tobytes())
    if isinstance(x, (bytearray, memoryview)) or t.__name__ == "array":
        if lent is None:
            return bytes(x)
        lent.append(x)
        return (..., BUFFER, bytes(x))
    if isinstance(x, (set, frozenset)):
        return {_give(v) for v in x}
    if isinstance(x, (range, type({}.keys()), type({}.values()), type({}.items()))) or t.__name__ == "deque":
        return [_give(v) for v in x]
    for base in (bool, int, float, str, bytes):
        if isinstance(x, base):
            return base(x)
    if isinstance(x, Function) or (isinstance(x, BaseException) and getattr(x, "_id", None) is not None):
        return (..., THING, x._id)
    if t.__module__.startswith("PIL."):
        return _picture(x)
    if t.__module__.startswith("torch") and hasattr(x, "tolist"):
        return _give(x.tolist())
    kind = getattr(x, "__name__", "") if t is type and x.__module__ == "numpy" else x.name if t.__module__.startswith("numpy") and hasattr(x, "itemsize") else ""
    if kind in _NUMBERS or kind == "bool_":  # np.uint8 or a.dtype
        return (..., KIND, kind.rstrip("_"), t is not type)
    if isinstance(x, os.PathLike):
        return os.fspath(x).replace("\\", "/")
    if t is types.GeneratorType:  # the lab asks for one after the other
        x = _ask(HELP, "_Row", (_give(_one_by_one(x)),))
        _recent.append(x)
        return (..., THING, x._id)
    if callable(getattr(x, "write", None)) and t is not type:  # a file, or whatever is like one
        x = _ask(HELP, "_Far", (_give(x.write),))
        _recent.append(x)
        return (..., THING, x._id)
    if callable(x):
        n = _number()
        _functions[n] = x
        return (..., FUNCTION, n, _takes(x), str(getattr(x, "__name__", t.__name__)))
    raise TypeError("the lab cannot take a value of the type " + t.__name__)


def _one_by_one(row):
    def one():
        for x in row:
            return (x,)
    return one


_recent = deque(maxlen=8)


def _picture(x):  # one of the real Pillow's becomes one of the lab's
    if hasattr(x, "tobytes"):
        if x.mode not in ("1", "L", "RGB"):
            x = x.convert("RGB")
        make = _in_lab("PIL.Image", "frombytes")
        got, x = _raw(make._id, (x.mode, x.size, x.tobytes()), None), object.__new__(Thing)
        _adopt(x, got[2])
    elif "Font" in type(x).__name__:  # (the lab has one font only)
        x = _in_lab("PIL.ImageFont", "load_default")()
    else:
        raise TypeError("the lab cannot take a value of the type " + type(x).__name__)
    _recent.append(x)  # (it must be there until it has been used)
    return (..., THING, x._id)


def _takes(f):  # how many arguments it must be given
    try:
        if isinstance(f, types.MethodType):
            return f.__func__.__code__.co_argcount - len(f.__func__.__defaults__ or ()) - 1
        if isinstance(f, types.FunctionType):
            return f.__code__.co_argcount - len(f.__defaults__ or ())
        import inspect
        return sum(p.default is p.empty and p.kind in (p.POSITIONAL_ONLY, p.POSITIONAL_OR_KEYWORD) for p in inspect.signature(f).parameters.values())
    except (TypeError, ValueError, AttributeError):
        return 0


def _restore(x, now):  # the lab has changed what it was lent
    if isinstance(x, list):
        x[:] = now
    elif type(x).__name__ == "array":
        y = type(x)(x.typecode)
        y.frombytes(now)
        x[:] = y
    elif type(x).__module__ == "numpy":
        import numpy
        x[...] = numpy.frombuffer(now, x.dtype).reshape(x.shape)
    else:
        x[:] = now


def _take(v):
    t = type(v)
    if t is tuple:
        return _marked(v) if v and v[0] is ... else tuple([_take(x) for x in v])
    if t is list:
        return [_take(x) for x in v]
    if t is dict:
        return {_take(k): _take(x) for k, x in v.items()}
    return v


_things, _counts, _classes, _named = {}, {}, {}, {}


def _marked(v):
    what = v[1]
    if what == THING:
        return _thing(*v[2:])
    if what == METHOD:
        return METHOD_OF_IT
    if what == BUFFER:
        return bytearray(v[2])
    if what == FUNCTION:
        return _functions.get(v[2])
    if what == ARRAY:
        import numpy
        x = numpy.frombuffer(bytearray(v[4]), v[2]).reshape(v[3])
        return x if v[3] else x[()]
    if what == KIND:
        import numpy
        x = getattr(numpy, "bool_" if v[2] == "bool" else v[2])
        return numpy.dtype(x) if v[3] else x
    cls, args, its, number = v[2], _take(v[3]), v[4], v[5]
    if number in _raised:  # one of the program's own comes back
        return _raised.pop(number)
    if type(cls) is str:
        return struct.error(*args) if cls == "struct.error" else getattr(builtins, cls, RuntimeError)(*args)
    e = _marked(its)
    e.args = args
    return e


def _thing(id, sort, name, of):
    if sort == "class":
        if id not in _classes:
            base = Thing if of is None else getattr(builtins, of, Exception) if type(of) is str else _marked(of)
            if issubclass(base, BaseException):
                _classes[id] = type(name, (base,), {"_of": id, "_id": None, "__module__": "the lab", "__getattr__": _fault_has, "__str__": _fault_says})
            else:
                _classes[id] = Kind(name, (base,), {"_of": id, "_made": True, "__module__": "the lab"})
        return _classes[id]
    if sort == "function" and name[:1].isupper():  # (a class of the libraries that the lab has built in)
        k = _named.get(name)
        if k is None or k._of not in (None, id):
            k = _named[name] = Kind(name, (Thing,), {"_made": True, "__module__": "the lab"})
        k._of = id
        return k
    ref = _things.get(id)
    x = ref() if ref is not None else None
    if x is None:
        if sort == "function":
            x = Function(id, name)
        elif sort == "module":
            x = Module(name or "module")
            x.__dict__["_id"] = id
        else:
            if of is None:
                k = _named.get(name)
                if k is None:
                    k = _named[name] = Kind(name, (Thing,), {"_made": True, "__module__": "the lab"})
            else:
                k = _marked(of) if type(of) is tuple else Thing
            x = k.__new__(k) if issubclass(k, BaseException) else object.__new__(k)
        _adopt(x, id)
        if name == "Image" and sort == "object" and "PIL" not in Finder.names:  # one of the lab's Pillow becomes one of the real
            from PIL import Image
            return Image.frombytes(x.mode, x.size, x.tobytes())
    else:
        _counts[id] += 1
    return x


def _fault_has(self, name):  # an exception of the lab's: what else it knows
    if self._id is None or name[:1] == "_":
)py",
R"py(        raise AttributeError("'%s' object has no attribute '%s'" % (type(self).__name__, name))
    v = _ask(GET, (..., THING, self._id), name)
    return types.MethodType(_method(name), self) if v is METHOD_OF_IT else v


def _fault_says(self):
    return Exception.__str__(self) if self._id is None else _help("str", self)


_raised = {}  # what functions of the program have raised while the lab had called them. It may come back


def _failed(e):  # what the lab is told of it: its class (or it itself, if it is the lab's), what it was given, its number, how it looks
    n, k = _number(), type(e)
    _raised[n] = e
    if len(_raised) > 32:
        del _raised[next(iter(_raised))]
    if getattr(e, "_id", None) is not None:
        k = (..., THING, e._id)
    elif getattr(k, "_of", None) is not None:
        k = (..., THING, k._of)
    else:
        k = next(b.__name__ for b in k.__mro__ if b.__module__ == "builtins")
    try:
        args = tuple([_give(x) for x in e.args])
    except Exception:
        args = (str(e),)
    return k, args, n, _words(e)


def _adopt(x, id):
    x.__dict__["_id"] = id
    _counts[id] = 1
    _things[id] = weakref.ref(x, lambda _, id=id: _dead.append((id, _things.pop(id, None), _counts.pop(id, 0))[::2]))


def _bury():
    global _dead
    gone, _dead = _dead, []
    _tell(GONE, gone)


class MethodOfIt:
    pass


METHOD_OF_IT = MethodOfIt()


def _method(name):
    def call(self, *a, **k):
        return _do(self._id, name, a, k)
    call.__name__ = call.__qualname__ = name
    return call


class Kind(type):  # of the lab's classes
    def __getattr__(cls, name):
        if name.startswith("__") or type.__getattribute__(cls, "_of") is None:
            raise AttributeError("type object '%s' has no attribute '%s'" % (cls.__name__, name))
        return _ask(GET, (..., THING, cls._of), name)


class Thing(metaclass=Kind):  # something that is in the lab
    _of = None
    _id = None

    def __init__(self, *a, **k):
        if type(self)._of is None:
            raise TypeError("cannot create '%s' instances" % type(self).__name__)
        got = _raw(type(self)._of, a, k)
        _adopt(self, got[2])

    def __getattr__(self, name):
        if self._id is None or (name.startswith("__") and name.endswith("__")):
            raise AttributeError("'%s' object has no attribute '%s'" % (type(self).__name__, name))
        v = _ask(GET, (..., THING, self._id), name)
        if v is METHOD_OF_IT:
            v = _method(name)
            for k in type(self).__mro__:
                if "_made" in k.__dict__:
                    setattr(k, name, v)
                    break
            return types.MethodType(v, self)
        return v

    def __setattr__(self, name, value):
        own = "_made" not in type(self).__dict__
        if name[0] == "_" and own:
            return object.__setattr__(self, name, value)
        if own:  # a class of the program's that is derived from one of the lab's
            for k in type(self).__mro__:
                if "_made" in k.__dict__:
                    break
                if name in k.__dict__:
                    return object.__setattr__(self, name, value)
        try:
            _ask(SET, (..., THING, self._id), name, _give(value))
        except (AttributeError, TypeError):
            if not own:
                raise
            object.__setattr__(self, name, value)

    def __call__(self, *a, **k):
        return _do(self._id, None, a, k)

    def __repr__(self):
        return _help("repr", self) if self._id is not None else object.__repr__(self)

    def __str__(self):
        return _help("str", self) if self._id is not None else object.__repr__(self)

    def __len__(self):
        return _help("len", self)

    def __bool__(self):
        return _help("bool", self)

    def __iter__(self):
        return _help("iter", self)

    def __next__(self):
        return _help("next", self)

    def __getitem__(self, k):
        return _help("_item", self, _key(k))

    def __setitem__(self, k, v):
        _help("_put", self, _key(k), v)

    def __delitem__(self, k):
        _help("_cut", self, _key(k))

    def __contains__(self, k):
        return _help("_has", self, k)

    def __enter__(self):
        return _help("_enter", self)

    def __exit__(self, *_):
        return bool(_help("_leave", self))

    def __eq__(self, other):
        if type(self).__name__ == "numpy.ndarray":
            return _help("_op", "eq", self, other)
        return self is other or (isinstance(other, Thing) and _help("_same", self, other))

    def __ne__(self, other):
        return _help("_op", "ne", self, other) if type(self).__name__ == "numpy.ndarray" else not self == other

    def __float__(self):
        return _help("float", self)

    def __int__(self):
        return _help("int", self)

    __hash__ = object.__hash__


def _operator(name, turned=False):
    def f(self, other=None):
        return _help("_op", name, other, self) if turned else _help("_op", name, self, other)
    return f


for _name in "add sub mul truediv floordiv mod pow matmul and or xor lshift rshift lt le gt ge neg invert abs".split():
    setattr(Thing, "__%s__" % _name, _operator(_name))
    if _name not in ("lt", "le", "gt", "ge", "neg", "invert", "abs"):
        setattr(Thing, "__r%s__" % _name, _operator(_name, True))


class Function:  # one of the lab's
    def __init__(self, id, name):
        self.__name__ = self.__qualname__ = name

    def __call__(self, *a, **k):
        return _do(self._id, None, a, k)

    def __repr__(self):
        return "<function %s of the lab>" % self.__name__


def _key(k):  # what stands in the brackets; the lab has to make its own slices
    if type(k) is tuple:
        return tuple([_key(x) for x in k])
    if type(k) is slice:
        return _ask(HELP, "slice", (_give(k.start), _give(k.stop), _give(k.step)))
    return _ask(HELP, "_dots", ()) if k is ... else k


def _raw(of, a, k):  # makes a new one; what comes back is only its number
    s = _me()
    lent = []
    args = _pack(a, lent) if a else ()
    names = {n: _give(v, lent) for n, v in k.items()} if k else None
    used = _used(s)
    r = _trip(s, _dumps((CALL, s.id, s.base + (used - s.mark) * _slow, used, _line() if s.id == 0 else 0, (..., THING, of), None, args, names), 2))
    if r[1]:
        got = r[4]
    else:
        got = _take(r[4])
    s.base = r[2]
    s.mark = _used(s)
    if r[1]:
        return got
    if type(got) is KeyboardInterrupt:
        return _stopped()
    raise got


def _help(name, *args):
    return _ask(HELP, name, tuple([_give(x) for x in args]))


_modules = {}


def _in_lab(module, name):  # what its own library has under this name
    if module not in _modules:
        _modules[module] = _ask(IMPORT, module)
    return _ask(GET, (..., THING, _modules[module].__dict__["_id"]), name)


class Mapped:  # picamera2's MappedArray. Its array is a copy here, and goes back in the end
    def __init__(self, request, stream, reshape=True, write=True):
        self._of, self._write, self.array = (request, stream, reshape, write), write, None

    def __enter__(self):
        self._lab = _in_lab("picamera2", "MappedArray")(*self._of)
        self._lab.__enter__()
        self.array = self._lab.array
        return self

    def __exit__(self, *_):
        if self._write and not isinstance(self.array, Thing):
            _help("_fill", self._lab, self.array)
        self._lab.__exit__(None, None, None)
        self.array = None


# ---- Its libraries --------------------------------------------------------------------------------------------------------------------
class Module(types.ModuleType):
    def __getattr__(self, name):
        if name == "__all__":
            return [n for n in _ask(HELP, "_names", ((..., THING, self._id),)) if n[:1] != "_"]
        if name.startswith("__") and name != "__version__":
            raise AttributeError(name)
        v = _ask(GET, (..., THING, self._id), name)
        if name.isupper() or isinstance(v, (Function, type)):  # (they stay as they are)
            self.__dict__[name] = v
        return v


class Finder:
    names, after = frozenset(), {}

    @classmethod
    def find_spec(cls, name, path=None, target=None):
        if name in cls.after:  # one that is changed a little when it has been loaded
            change = cls.after.pop(name)
            spec = importlib.util.find_spec(name)
            if spec is not None and spec.loader is not None:
                load = spec.loader.exec_module

                def exec_module(module):
                    load(module)
                    change(module)
                spec.loader.exec_module = exec_module
            return spec
        if name not in cls.names or os.path.exists(os.path.join(_folder, *name.split(".")) + ".py"):
            return None
        return ModuleSpec(name, cls, is_package=any(n.startswith(name + ".") for n in cls.names))

    @staticmethod
    def create_module(spec):
        if spec.name == "luma.core.render" and "PIL" not in Finder.names:
            m = types.ModuleType(spec.name)
            m.canvas = Canvas
            return m
        m = _ask(IMPORT, spec.name)
        m.__dict__.update(__name__=spec.name, __file__="the lab's own library")
        if spec.name.startswith("picamera2"):
            m.__dict__["MappedArray"] = Mapped
        return m

    @staticmethod
    def exec_module(module):
        pass


class Canvas:  # luma's, for the real Pillow
    def __init__(self, device, background=None, dither=False):
        from PIL import Image
        self.device = device
        self.image = Image.new("RGB" if dither else device.mode, device.size) if background is None else background.copy()

    def __enter__(self):
        from PIL import ImageDraw
        self.draw = ImageDraw.Draw(self.image)
        return self.draw

    def __exit__(self, kind, value, trace):
        if kind is None:
            self.device.display(self.image)
        return False


def _mentions(package):  # does one of the program's files import it?
    import re
    for name in os.listdir(_folder):
        if name.endswith(".py") and os.path.join(_folder, name) != __file__:
            with open(os.path.join(_folder, name), encoding="utf-8", errors="replace") as f:
                if re.search(r"^[ \t]*(from|import)[ \t]+%s\b" % package, f.read(), re.M):
                    return True
    return False


def _libraries(names):
    speaking = "requests urllib3 werkzeug flask flask_cors websockets websocket rel paho ntplib".split()  # (these need the lab's network, if they are the lab's)
    gone = set(getattr(sys, "stdlib_module_names", ())) | {"datetime"}
    for package in "numpy PIL cv2 onnxruntime tflite_runtime ai_edge_litert pynmea2 jinja2 markupsafe".split() + speaking:
        if importlib.util.find_spec(package) is not None or (package in speaking and not _air):  # the real ones are better, if they are there
            gone.add(package)
    if "flask" not in gone and _mentions("flask"):  # the lab's Flask goes together with the lab's werkzeug: they share their classes
        gone -= {"werkzeug", "jinja2", "markupsafe"}
    names = {n for n in names if n.partition(".")[0] not in gone}
    for n in list(names):  # luma.core.render needs luma.core, and that luma
        while "." in n:
            n = n.rpartition(".")[0]
            names.add(n)
    Finder.names = frozenset(names)
    after = {"asyncio": _asyncio, "traceback": _traceback, "cv2": _cv2, "PIL.Image": _pil, "subprocess": _subprocess, "glob": _glob, "onnxruntime": _onnx, "tflite_runtime.interpreter": _lite,
             "ai_edge_litert.interpreter": _lite}
    if _air:
        after["socket"], after["ssl"], after["urllib.request"] = _socket, _veil, _urllib
    Finder.after = {n: change for n, change in after.items() if n not in names}
    sys.meta_path.insert(0, Finder)


# ---- The network ---------------------------------------------------------------------------------------------------------------------------
# With a router on the sheet this Raspberry Pi is in the lab's network, and not in this computer's. Python's own module socket stays as it is:
# below it lies _socket, and here is one whose sockets are in the lab (its module _net: circuit/air_python.cpp), with a select() for them. So all
# that speaks through them does it there: requests, http.server, asyncio, and whatever else is installed.
_air, _radios, _left, _twins = False, {}, [], {}


def _radio(name, *args):  # calls a function of the lab's _net. A signal that somebody handles does not end it.
    while _left:  # (sockets that nobody has closed)
        _hang_up(_left.pop())
    f = _radios.get(name)
    if f is None:
        f = _radios[name] = _in_lab("_net", name)
    while True:
        s = _me()
        used = _used(s)
        a = _trip(s, _dumps((CALL, s.id, s.base + (used - s.mark) * _slow, used, _line() if s.id == 0 else 0, (..., THING, f._id), None, args, None), 2))
        s.base = a[2]
        s.mark = _used(s)
        value = a[4] if a[3] else _take(a[4])
        if a[1]:
            return value
        if type(value) is not KeyboardInterrupt:
            raise value
        _stopped()


def _hang_up(k):
    if _twins.get(k, 1) > 1:
        _twins[k] -= 1
    else:
        _twins.pop(k, None)
        _radio("close", k)


def _of_linux():  # the numbers of its errors: programs for a Raspberry Pi know these
    import errno
    for name, n in dict(EWOULDBLOCK=11, ENOTSOCK=88, EDESTADDRREQ=89, EMSGSIZE=90, EPROTOTYPE=91, ENOPROTOOPT=92, EPROTONOSUPPORT=93, EOPNOTSUPP=95, EAFNOSUPPORT=97,
                        EADDRINUSE=98, EADDRNOTAVAIL=99, ENETDOWN=100, ENETUNREACH=101, ENETRESET=102, ECONNABORTED=103, ECONNRESET=104, ENOBUFS=105, EISCONN=106,
                        ENOTCONN=107, ESHUTDOWN=108, ETIMEDOUT=110, ECONNREFUSED=111, EHOSTDOWN=112, EHOSTUNREACH=113, EALREADY=114, EINPROGRESS=115).items():
        setattr(errno, name, n)
        errno.errorcode[n] = name


def _wrong(n, text):  # the error of this number, as Linux would raise it
    kind = {11: BlockingIOError, 114: BlockingIOError, 115: BlockingIOError, 32: BrokenPipeError, 103: ConnectionAbortedError, 104: ConnectionResetError,
            110: TimeoutError, 111: ConnectionRefusedError}.get(n, OSError)
    return kind(n, text)


def _sockets():
    import _socket as real
    m = types.ModuleType("_socket")
    m.__dict__.update({k: v for k, v in real.__dict__.items() if k[:2] != "__"})
    m.EAI_NONAME, m.EAI_AGAIN, m.EAI_FAMILY, m.SO_REUSEPORT, m.MSG_DONTWAIT, m.MSG_NOSIGNAL, m.has_ipv6 = -2, -3, -6, 15, 64, 16384, False
    standard = [None]

    def find(host):  # the address of a name
        if isinstance(host, (bytes, bytearray)):
            host = host.decode()
        if not host:
            return "0.0.0.0"
        if host == "<broadcast>":
            return "255.255.255.255"
        if host.count(".") == 3 and host.replace(".", "").isdigit():
            return real.inet_ntoa(real.inet_aton(host))
        a = _radio("find", host, None)
        if a:
            return a
        raise real.gaierror(-3, "Temporary failure in name resolution") if _radio("about")[0] == "0.0.0.0" else real.gaierror(-2, "Name or service not known")

    def to(address, who):
        if type(address) is not tuple or len(address) != 2:
)py",
R"py(            raise TypeError("%s(): AF_INET address must be tuple, not %s" % (who, type(address).__name__) if type(address) is not tuple else "AF_INET address must be a pair (host, port)")
        if not isinstance(address[1], int):
            raise TypeError("'%s' object cannot be interpreted as an integer" % type(address[1]).__name__)
        if not 0 <= address[1] < 65536:
            raise OverflowError("%s(): port must be 0-65535." % who)
        return find(address[0]), int(address[1])

    class Socket:
        __slots__ = ("_fd", "_kind", "_time", "_all", "_ended", "_calls", "_set", "family", "type", "proto")

        def __init__(self, family=-1, type=-1, proto=-1, fileno=None):
            self._fd, self._time, self._all, self._ended, self._calls, self._set = -1, standard[0], False, False, False, {}
            family, self._kind = 2 if family == -1 else int(family), 1 if type == -1 else int(type)
            for slot, v in ((Socket.family, family), (Socket.type, self._kind), (Socket.proto, 0 if proto == -1 else int(proto))):
                slot.__set__(self, v)  # (the class above this one has properties of the same names)
            if family != 2 or self._kind not in (1, 2):
                raise _wrong(97, "Address family not supported by protocol (the lab's network has AF_INET with SOCK_STREAM and SOCK_DGRAM)")
            self._fd = _radio("open", self._kind == 1) if fileno is None else int(fileno)
            if self._fd < 0:
                raise _wrong(24, "Too many open files") if fileno is None else ValueError("negative file descriptor")

        def __del__(self):
            if getattr(self, "_fd", -1) >= 0:
                _left.append(self._fd)

        def fileno(self):
            return self._fd

        def detach(self):
            k, self._fd = self._fd, -1
            return k

        def close(self):
            if self._fd >= 0:
                _hang_up(self.detach())

        @property
        def timeout(self):
            return self._time

        def gettimeout(self):
            return self._time

        def settimeout(self, t):
            if t is not None and t < 0:
                raise ValueError("Timeout value out of range")
            self._time = None if t is None else float(t)

        def setblocking(self, on):
            self._time = None if on else 0.0

        def getblocking(self):
            return self._time != 0

        def setsockopt(self, level, what, value=None, size=None):
            if (level, what) == (m.SOL_SOCKET, m.SO_BROADCAST):
                self._all = bool(value)
            elif (level, what) == (m.IPPROTO_IP, m.IP_ADD_MEMBERSHIP) and _radio("about")[0] == "0.0.0.0":
                raise _wrong(19, "No such device")
            self._set[level, what] = value

        def getsockopt(self, level, what, size=0):
            if (level, what) == (m.SOL_SOCKET, m.SO_ERROR):
                return {2: 111, 3: 113, 4: 104}.get(_radio("way", self._fd) if self._kind == 1 else 1, 0)
            v = self._kind if (level, what) == (m.SOL_SOCKET, m.SO_TYPE) else self._set.get((level, what), 0)
            return int(v).to_bytes(size, "little") if size and isinstance(v, int) else v

        # What _net says instead of bytes: None it takes too long, -1 the connection is broken, -2 there is none
        def _bad(self, r):
            if self._fd < 0:
                raise _wrong(9, "Bad file descriptor")
            if r is None:
                raise _wrong(11, "Resource temporarily unavailable") if self._time == 0 else TimeoutError("timed out")
            raise _wrong(107, "Transport endpoint is not connected") if r == -2 else _wrong(104, "Connection reset by peer")

        def _broken(self, r):  # the same for whoever wants to send
            if self._fd < 0 or r is None:
                self._bad(None)
            ended, self._ended = self._ended, True
            raise _wrong(32, "Broken pipe") if ended or r == -2 else _wrong(104, "Connection reset by peer")

        def _call(self, address):  # the number of the error, and its words
            ip, port = to(address, "connect")
            if self._fd < 0:
                return 9, "Bad file descriptor"
            if self._kind == 2:
                if _radio("link") != 4 and ip[:4] != "127.":
                    return 101, "Network is unreachable"
                _radio("hears", self._fd, ip, port)
                if not _radio("here", self._fd)[1]:
                    _radio("bind", self._fd, "0.0.0.0", 0)
                return 0, ""
            w = _radio("way", self._fd)
            if w == 1:
                return 106, "Transport endpoint is already connected"
            if not (self._calls and w == 0):
                if not _radio("call", self._fd, ip, port):
                    return 101, "Network is unreachable"
            elif self._time == 0:
                return 114, "Operation already in progress"
            w, self._calls = _radio("way", self._fd, self._time), True
            if w == 0:
                return (115, "Operation now in progress") if self._time == 0 else (11, "timed out")
            self._calls = False
            return (0, "") if w == 1 else (111, "Connection refused") if w == 2 else (113, "No route to host")

        def connect(self, address):
            n, text = self._call(address)
            if n:
                raise TimeoutError(text) if text == "timed out" else _wrong(n, text)

        def connect_ex(self, address):
            return self._call(address)[0]

        def bind(self, address):
            ip, port = to(address, "bind")
            if ip != "0.0.0.0" and ip[:4] != "127." and ip != _radio("about")[0] and not (self._kind == 2 and int(ip.split(".")[0]) >= 224):
                raise _wrong(99, "Cannot assign requested address")
            if not _radio("bind", self._fd, ip, port):
                raise _wrong(9, "Bad file descriptor") if self._fd < 0 else _wrong(98, "Address already in use")

        def listen(self, backlog=128):
            if not _radio("listen", self._fd, max(int(backlog), 1)):
                raise _wrong(9, "Bad file descriptor") if self._fd < 0 else _wrong(22, "Invalid argument")

        def _accept(self):
            k = _radio("accept", self._fd, self._time)
            if k is None:
                self._bad(None)
            return k, _radio("far", k)

        def getsockname(self):
            if self._fd < 0:
                raise _wrong(9, "Bad file descriptor")
            ip, port = _radio("here", self._fd)
            there = _radio("far", self._fd)[0] if self._kind == 2 and ip == "0.0.0.0" else "0.0.0.0"
            return ip if there == "0.0.0.0" else "127.0.0.1" if there[:4] == "127." else _radio("about")[0], port

        def getpeername(self):
            there = _radio("far", self._fd)
            if not there[1]:
                raise _wrong(107, "Transport endpoint is not connected")
            return there

        def recv(self, n, flags=0):
            if n < 0:
                raise ValueError("negative buffersize in recv")
            t = 0 if flags & 64 else self._time
            if self._kind == 2:
                p = _radio("take", self._fd, t, flags & 2 != 0)
                return self._bad(None) if p is None else p[0][:n]
            r = _radio("get", self._fd, n, t, 3 if flags & 2 else 1 if flags & m.MSG_WAITALL else 0)
            return r if type(r) is bytes else self._bad(r)

        def recvfrom(self, n, flags=0):
            if self._kind == 1:
                return self.recv(n, flags), _radio("far", self._fd)
            p = _radio("take", self._fd, 0 if flags & 64 else self._time, flags & 2 != 0)
            return self._bad(None) if p is None else (p[0][:n], (p[1], p[2]))

        def recv_into(self, buffer, nbytes=0, flags=0):
            to = memoryview(buffer).cast("B")
            r = self.recv(nbytes or len(to), flags)
            to[:len(r)] = r
            return len(r)

        def recvfrom_into(self, buffer, nbytes=0, flags=0):
            to = memoryview(buffer).cast("B")
            r, who = self.recvfrom(nbytes or len(to), flags)
            to[:len(r)] = r
            return len(r), who

        def send(self, data, flags=0):
            data = bytes(data)
            if self._kind == 2:
                there = _radio("far", self._fd)
                if not there[1]:
                    raise _wrong(89, "Destination address required")
                return self.sendto(data, there)
            r = _radio("put", self._fd, data, 0 if flags & 64 else self._time, self._time != 0)
            if r is None or r < 0 or (r == 0 and data):
                self._broken(r or None)
            return r

        def sendall(self, data, flags=0):
            data = bytes(data)
            if self._kind == 2:
                self.send(data)
                return
            r = _radio("put", self._fd, data, self._time)
            if r is None or r < 0:
                self._broken(r)

        def sendto(self, data, *more):
            ip, port = to(more[-1], "sendto")
            if self._fd < 0:
                raise _wrong(9, "Bad file descriptor")
            if not self._all and ip[-4:] == ".255":
                raise PermissionError(13, "Permission denied")
            if len(data) > 65507:
                raise _wrong(90, "Message too long")
            r = _radio("send", self._fd, bytes(data), ip, port)
            if r < 0:
                raise _wrong(101, "Network is unreachable")
            return r

        def shutdown(self, how):
            if how:
                if _radio("way", self._fd) != 1:
                    raise _wrong(107, "Transport endpoint is not connected")
                _radio("shut", self._fd)
                self._ended = True

    def getaddrinfo(host, port, family=0, type=0, proto=0, flags=0):
        if family not in (0, 2):
            raise real.gaierror(-9, "Address family for hostname not supported")
        ip = find(host) if host is not None else "0.0.0.0" if flags & 1 else "127.0.0.1"
        if isinstance(port, (bytes, bytearray)):
            port = port.decode()
        if isinstance(port, str):
            try:
                port = int(port) if port.isdigit() else {"mqtt": 1883, "http-alt": 8080}.get(port) or real.getservbyname(port)
            except OSError:
                raise real.gaierror(-8, "Servname not supported for ai_socktype") from None
        return [(2, t, p, "", (ip, port or 0)) for t, p in ((1, 6), (2, 17), (3, 0)) if type in (0, t) and proto in (0, p)]

    def gethostbyaddr(ip):
        ip = find(ip)
        if ip[:4] == "127." or ip == _radio("about")[0]:
            return _radio("name"), [], [ip]
        raise real.herror(1, "Unknown host")

    def dup(k):
        _twins[k] = _twins.get(k, 1) + 1
        return k

    def setdefaulttimeout(t):
        standard[0] = None if t is None else float(t)

    m.socket = m.SocketType = Socket
    m.getaddrinfo, m.gethostbyaddr, m.gethostbyname, m.gethostbyname_ex = getaddrinfo, gethostbyaddr, find, lambda host: (host, [], [find(host)])
    m.gethostname, m.getnameinfo, m.close, m.dup = lambda: _radio("name"), lambda address, flags: (address[0], str(address[1])), _hang_up, dup
    m.setdefaulttimeout, m.getdefaulttimeout = setdefaulttimeout, lambda: standard[0]
    m.if_nameindex, m.if_nametoindex, m.if_indextoname = lambda: [(1, "lo"), (3, "wlan0")], lambda name: {"lo": 1, "wlan0": 3}[name], lambda n: {1: "lo", 3: "wlan0"}[n]

    def select(rlist, wlist, xlist, timeout=None):
        reads, writes, masks = list(rlist), list(wlist), {}

        def number(x):
            return x if type(x) is int else x.fileno()
        for those, bit in ((reads, 1), (writes, 2)):
            for x in those:
                k = number(x)
                if k < 0:
                    raise ValueError("file descriptor cannot be a negative integer (%d)" % k)
                masks[k] = masks.get(k, 0) | bit
        if not masks:
            _sleep(timeout or 0) if timeout is not None else signal.pause()
            return [], [], []
        got = dict(zip(masks, _radio("wait", tuple(masks.items()), timeout) or [0] * len(masks)))
        return [x for x in reads if got[number(x)] & 5], [x for x in writes if got[number(x)] & 6], []
    ready = types.ModuleType("select")
    ready.select, ready.error = select, OSError
    sys.modules["_socket"], sys.modules["select"] = m, ready
    for name in ("http_proxy", "https_proxy", "all_proxy", "ftp_proxy"):  # (they would be this computer's)
        os.environ.pop(name, None)


def _socket(socket):  # (Windows would want a handle of its own for this)
    socket.socket.get_inheritable, socket.socket.set_inheritable = lambda self: False, lambda self, inheritable: None


def _urllib(request):
    request.getproxies_registry, request.proxy_bypass_registry = dict, lambda host: 0


def _veil(ssl):  # Who says https in the lab only does as if: its boards' libraries encrypt nothing.
    import socket

    class Veiled(socket.socket):
        context = server_hostname = session = None
        server_side = False

        def version(self): return "TLSv1.3"
        def cipher(self): return "TLS_AES_256_GCM_SHA384", "TLSv1.3", 256
        def getpeercert(self, binary_form=False): return b"" if binary_form else {}
        def selected_alpn_protocol(self): return None
        selected_npn_protocol = compression = selected_alpn_protocol
        def do_handshake(self, block=False): pass
        def pending(self): return 0
        def unwrap(self): return self
        def read(self, len=1024, buffer=None): return self.recv(len) if buffer is None else self.recv_into(buffer, len)
        def write(self, data): return self.send(data)

    def wrap_socket(self, sock, server_side=False, do_handshake_on_connect=True, suppress_ragged_eofs=True, server_hostname=None, session=None):
        t = sock.gettimeout()
        new = Veiled(sock.family, sock.type, sock.proto, sock.detach())
        new.settimeout(t)
        new.context, new.server_side, new.server_hostname = self, server_side, server_hostname
        return new
    ssl.SSLContext.wrap_socket = wrap_socket


# ---- Time --------------------------------------------------------------------------------------------------------------------------------
_NOON = 1767268800  # every run of the lab begins at noon on 1 January 2026


def _sleep(seconds):
    if seconds < 0:
        raise ValueError("sleep length must be non-negative")
    _ask(HELP, "_sleep", (float(seconds),))


def _clock():
    time.sleep = _sleep
    time.time = lambda: _NOON + _now()
    time.time_ns = lambda: _NOON * 1000000000 + int(_now() * 1e9)
    time.monotonic = time.perf_counter = threading._time = _now_only
    time.monotonic_ns = time.perf_counter_ns = lambda: int(_now() * 1e9)
    time.process_time = time.thread_time = _now_only
    time.process_time_ns = time.thread_time_ns = time.monotonic_ns
    time.gmtime = time.localtime = lambda s=None: _real.gmtime(time.time() if s is None else s)
    time.strftime = lambda how, t=None: _real.strftime(how, time.gmtime() if t is None else t)
    time.asctime = lambda t=None: _real.asctime(time.gmtime() if t is None else t)
    time.ctime = lambda s=None: _real.asctime(time.gmtime(s))
    import datetime

    class date(datetime.date):
        @classmethod
        def today(cls):
            t = time.gmtime()
            return cls(t[0], t[1], t[2])

)py",
R"py(    class moment(datetime.datetime):
        @classmethod
        def now(cls, tz=None):
            d = cls.fromtimestamp(time.time(), datetime.timezone.utc)
            return d.replace(tzinfo=None) if tz is None else d.astimezone(tz)

        @classmethod
        def utcnow(cls):
            return cls.now()

        @classmethod
        def today(cls):
            return cls.now()
    date.__name__ = date.__qualname__ = "date"
    moment.__name__ = moment.__qualname__ = "datetime"
    date.__module__ = moment.__module__ = "datetime"
    datetime.date, datetime.datetime = date, moment


def _now_only():
    return _now()


# ---- Threads that wait for each other -------------------------------------------------------------------------------------------------------
class Lock:
    __slots__ = ("_lock", "_guard", "_since", "_line", "__weakref__")

    def __init__(self):
        self._lock, self._guard, self._since, self._line = _allocate(), _allocate(), 0.0, []

    def _late(self):  # it was let go at a moment that this thread has not come to yet
        s = _me()
        n = _now(s)
        if self._since > n:
            s.base += self._since - n
        return True

    def acquire(self, blocking=True, timeout=-1):
        if timeout != -1 and (not blocking or timeout < 0):
            raise ValueError("timeout value must be a non-negative number" if blocking else "can't specify a timeout for a non-blocking call")
        if self._lock.acquire(False):
            return self._late()
        if not blocking:
            return False
        s = _me()
        end = None if timeout == -1 else _now(s) + timeout
        while True:
            with self._guard:
                got = self._lock.acquire(False)
                if not got and s.id not in self._line:
                    self._line.append(s.id)
            if got:
                return self._late()
            try:
                woken = _ask(WAIT, None if end is None else max(0.0, end - _now(s)))
            except BaseException:
                self._out(s)
                raise
            if not woken:
                self._out(s)
                return self._lock.acquire(False)

    def _out(self, s):
        with self._guard:
            if s.id in self._line:
                self._line.remove(s.id)

    def release(self):
        n = _now()
        with self._guard:
            self._lock.release()
            self._since = n
            who = self._line.pop(0) if self._line else None
        if who is not None:
            _tell(WAKE, who)

    def locked(self):
        return self._lock.locked()

    __enter__ = acquire

    def __exit__(self, *_):
        self.release()

    def __repr__(self):
        return "<%s lock>" % ("locked" if self.locked() else "unlocked")

    def _at_fork_reinit(self):
        self.__init__()


def _start(self):
    s = _me()
    self._dp_id, self._dp_at, self._dp_over = _number(), _now(s), threading.Event()
    _tell(BEGIN, self._dp_id)
    _real.start(self)


def _inner(self):
    if not hasattr(self, "_dp_id"):
        return _real.inner(self)
    s = Strand(self._dp_id, self._dp_at)
    _enter(s)
    try:
        _real.inner(self)
    finally:
        self._dp_over.set()
        _tell(END)
        _leave(s)


def _join(self, timeout=None):
    if self is threading.current_thread():
        raise RuntimeError("cannot join current thread")
    if hasattr(self, "_dp_over") and not self._dp_over.wait(timeout):
        return
    _real.join(self)


def _new_thread(function, args, kwargs={}):
    n, at = _number(), _now()

    def run():
        s = Strand(n, at)
        _enter(s)
        try:
            function(*args, **kwargs)
        except SystemExit:
            pass
        except BaseException as e:
            _report(e)
        finally:
            _tell(END)
            _leave(s)
    _tell(BEGIN, n)
    return _real.new(run, ())


def _threads():
    _thread.allocate_lock = _thread.allocate = threading._allocate_lock = threading.Lock = Lock
    _thread.start_new_thread = _thread.start_new = _new_thread
    threading._CRLock = None
    threading.Thread.start, threading.Thread._bootstrap_inner, threading.Thread.join = _start, _inner, _join
    import queue
    queue.SimpleQueue = queue._PySimpleQueue
    queue.time = _now_only
    try:
        import _queue
        _queue.SimpleQueue = queue._PySimpleQueue
    except ImportError:
        pass


def _asyncio(asyncio):
    import selectors

    class Selector(selectors.SelectSelector):
        def select(self, timeout=None):
            got = super().select(0)
            end = None if timeout is None else _now() + timeout
            alone = len(self.get_map()) < 2  # (only the loop's own: it is told when there is something)
            while not got and (end is None or _now() < end):
                left = None if end is None else end - _now()
                woken = _ask(WAIT, left if alone else 0.005 if left is None else min(0.005, left))
                got = super().select(0)
                if woken or alone:
                    break
            return got

    class Loop(asyncio.SelectorEventLoop):
        def __init__(self, selector=None):
            super().__init__(selector or (selectors.SelectSelector if _air else Selector)())
            self._clock_resolution = 1e-9
            self._dp_strand = None

        def run_forever(self):
            self._dp_strand = _me().id
            try:
                super().run_forever()
            finally:
                self._dp_strand = None

        def _write_to_self(self):
            super()._write_to_self()
            if self._dp_strand is not None and not _air:
                _tell(WAKE, self._dp_strand)

        def _sock_connect_cb(self, fut, sock, address):
            n = 0 if not _air or fut.done() else sock.getsockopt(65535, 4103)  # (SO_ERROR)
            if n:  # (Python makes this computer's kind of error of the number, and not that of Linux)
                return fut.set_exception(_wrong(n, "Connect call failed %s" % (address,)))
            super()._sock_connect_cb(fut, sock, address)

    import warnings
    with warnings.catch_warnings():  # (Python 3.14 still has policies, and complains of whoever uses them)
        warnings.simplefilter("ignore")
        if hasattr(asyncio, "WindowsSelectorEventLoopPolicy"):
            class Policy(asyncio.WindowsSelectorEventLoopPolicy):
                _loop_factory = Loop
            asyncio.set_event_loop_policy(Policy())
            asyncio.WindowsSelectorEventLoopPolicy._loop_factory = asyncio.WindowsProactorEventLoopPolicy._loop_factory = Loop
        else:
            asyncio.new_event_loop = asyncio.events.new_event_loop = Loop
    asyncio.SelectorEventLoop = asyncio.ProactorEventLoop = Loop


def _cv2(cv2):  # Its windows are in the lab; and a Raspberry Pi there does not look through this computer's own camera.
    def mine(name):
        def f(*a, **k):
            return _in_lab("cv2", name)(*a, **k)
        f.__name__ = f.__qualname__ = name
        return f
    for name in ("imshow waitKey waitKeyEx pollKey namedWindow destroyWindow destroyAllWindows moveWindow resizeWindow setWindowTitle getWindowProperty setWindowProperty "
                 "startWindowThread createTrackbar getTrackbarPos setTrackbarPos setTrackbarMax setTrackbarMin getMouseWheelDelta").split():
        setattr(cv2, name, mine(name))

    def setMouseCallback(windowName, onMouse, param=None):  # (param may be anything: it stays here)
        _in_lab("cv2", "setMouseCallback")(windowName, onMouse if not callable(onMouse) else lambda event, x, y, flags, _: onMouse(event, x, y, flags, param))
    cv2.setMouseCallback = setMouseCallback
    real = cv2.VideoCapture

    class VideoCapture:
        def __new__(cls, *a, **k):
            films = a and not isinstance(a[0], int) and not str(a[0]).startswith("/dev/")
            return real(*a, **k) if films else _in_lab("cv2", "VideoCapture")(*a, **k)
    cv2.VideoCapture = VideoCapture


# ---- Neural networks -----------------------------------------------------------------------------------------------------------------------
# Their runtimes compute with the widest vectors that there are here: in a cycle they do some times as much as on a Raspberry Pi.
# And the lab shows what goes on in a network: for those who look it gets what went in, and works it out once more.
_nets, _watched = [], [False]


class Net:
    __slots__ = ("number", "of", "model", "ports", "runs", "at", "takes", "feed", "told", "given")


def _network(cls, name, source, feed):
    begins, real, there = cls.__init__, getattr(cls, name), ctypes.windll.kernel32.IsProcessorFeaturePresent
    more = 1.2 if there(41) else 0.8 if there(40) else 0.0  # AVX-512, AVX2: about so, by a MobileNet and what it is known to take on Raspberry Pis

    def __init__(self, *a, **k):
        begins(self, *a, **k)
        n = self._dp_net = Net()
        n.number, n.of, n.model, n.ports, n.runs, n.at, n.takes, n.feed, n.told, n.given = _number(), weakref.ref(self), source(*a, **k), None, 0, 0.0, 0.0, None, 0, False
        _nets.append(n)

    def run(self, *a, **k):
        s, n = _me(), self._dp_net
        begin = _used(s)
        fed = feed(self, n, *a, **k)
        used = _used(s)
        s.mark += used - begin  # (what the lab wants to know costs the program no time)
        at = _now(s)
        try:
            out = real(self, *a, **k)
        finally:
            s.base += more * max(0, _used(s) - used - 300000) * _slow  # (so much is needed for the call itself)
        n.at = _now(s)
        n.takes, n.feed = n.at - at, fed
        n.runs += 1
        return out
    for f, was in ((__init__, begins), (run, real)):
        f.__name__, f.__qualname__, f.__doc__, f.__wrapped__ = was.__name__, was.__qualname__, was.__doc__, was
    cls.__init__ = __init__
    setattr(cls, name, run)


def _fed_lite(self, n):  # (what lies in its inputs may be gone after the run)
    if n.ports is None:
        n.ports = [(d["name"], d["index"], int(d["shape"].prod()) > 20000) for d in self.get_input_details()]
    return {name: self.get_tensor(at) for name, at, large in n.ports if not large or _watched[0] or n.runs == 0}


def _lite(m):
    _network(m.Interpreter, "invoke", lambda model_path=None, model_content=None, *a, **k: model_path or model_content, _fed_lite)


def _onnx(m):
    _network(m.InferenceSession, "run", lambda path_or_bytes=None, *a, **k: path_or_bytes, lambda self, n, output_names=None, input_feed=None, *a, **k: input_feed)


def _tell_nets(watch):  # (in a thread of its own)
    _watched[0] = watch
    gone, all = [n for n in _nets if n.of() is None], []
    for n in gone:
        _nets.remove(n)
    for n in list(_nets):
        if n.given and (n.told == n.runs or not watch):
            continue
        name, data, values = "", None, None
        if not isinstance(n.model, (bytes, bytearray, memoryview)):
            name = os.path.basename(os.fsdecode(n.model))
        if not n.given:
            n.given = True
            if not name:
                data = bytes(n.model)
            elif os.path.getsize(n.model) < 40000000:
                with _files.open(n.model, "rb") as f:
                    data = f.read()
            n.model = n.model if name else b""
        runs, feed = n.runs, n.feed
        if watch:
            n.told = runs
            if feed:
                import numpy
                values = [(k, x.dtype.name, x.shape, x.tobytes()) for k, x in ((k, numpy.asarray(x)) for k, x in feed.items()) if x.dtype.name in _NUMBERS and x.nbytes < 40000000]
        all.append((n.number, name, data, runs, n.at, n.takes, values))
    if all or gone:
        data = _dumps((NETS, 0, 0.0, 0, 0, all, [n.number for n in gone]), 2)
        with _door:
            os.write(_out, struct.pack("<I", len(data)) + data)


def _pil(image):
    def show(self, title=None, **more):
        _picture(self)
        _recent[-1].show(title)
    image.Image.show = show


# ---- Files and commands of the Raspberry Pi's Linux: the lab has them, not this computer ---------------------------------------------------
_COMMANDS = frozenset("sudo vcgencmd hostname uname i2cdetect free df top cat clear shutdown poweroff halt reboot systemctl service raspi-config raspi-gpio pinctrl modprobe dtoverlay ir-keytable ir-ctl".split())
_files = types.SimpleNamespace(open=io.open, listdir=os.listdir, exists=os.path.exists, isfile=os.path.isfile, isdir=os.path.isdir, system=os.system)


def _linux(path):
    if type(path) is int:
        return None
    try:
        path = os.fsdecode(path).replace("\\", "/")
    except TypeError:
        return None
    return path if path.startswith(("/sys/", "/proc/", "/etc/")) else None


def _open(file, mode="r", *a, **k):
    path = _linux(file)
    if path is None:
        return _files.open(file, mode, *a, **k)
    if mode[:1] != "r" or "+" in mode:
        raise PermissionError(13, "Permission denied", path)
    text = _ask(HELP, "_read", (path, mode))
    return io.StringIO(text) if type(text) is str else io.BytesIO(text)


def _special():
    def way(real, name, *more):
        def f(path=".", *a, **k):
            mine = _linux(path)
            return real(path, *a, **k) if mine is None else _ask(HELP, name, (mine,) + more)
        return f
    builtins.open = io.open = _open
    os.listdir = way(_files.listdir, "_list")
    os.path.exists, os.path.isfile, os.path.isdir = way(_files.exists, "_there", 0), way(_files.isfile, "_there", 1), way(_files.isdir, "_there", 2)

    def system(command):
        line = _command(command)
        if line is None:
            sys.stdout.flush()
            return _files.system(command)
        out, wrong, code = _ask(HELP, "_shell", (line, True))
        print(out + wrong, end="")
        return code << 8
    os.system = system


def _glob(glob):
    real = glob.iglob

    def iglob(pathname, *a, **k):  # (glob() asks it too)
        mine = _linux(pathname)
        return real(pathname, *a, **k) if mine is None else iter(_ask(HELP, "_glob", (mine,)))
    glob.iglob = iglob


def _command(args):  # as one line
    if isinstance(args, (str, bytes, os.PathLike)):
        args = [args]
    line = " ".join([os.fsdecode(a) if isinstance(a, (str, bytes, os.PathLike)) else str(a) for a in args])
    first = line.split(None, 1)
    return line if first and (first[0].rpartition("/")[2] in _COMMANDS or (_air and first[0].rpartition("/")[2] in ("ip", "ping", "ifconfig", "iwconfig", "iwgetid"))) else None


def _subprocess(subprocess):
    class Popen(subprocess.Popen):
        _said = False

        def __init__(self, args, bufsize=-1, executable=None, stdin=None, stdout=None, stderr=None, *a, **k):
            line = _command(args)
            if line is None:
                return super().__init__(args, bufsize, executable, stdin, stdout, stderr, *a, **k)
            self._said, self.args, self.pid, self.stdin = True, args, 1302, None
            out, wrong, self.returncode = _ask(HELP, "_shell", (line, bool(k.get("shell"))))
            if stderr == subprocess.STDOUT:
                out, wrong = out + wrong, ""
            plain = k.get("text") or k.get("universal_newlines") or k.get("encoding") or k.get("errors")

            def pipe(text, to):
                if to is None:
                    print(text, end="")
                elif to == subprocess.PIPE:
)py",
R"py(                    return io.StringIO(text) if plain else io.BytesIO(text.encode())
            self.stdout, self.stderr = pipe(out, stdout), pipe(wrong, stderr)

        def communicate(self, input=None, timeout=None):
            if not self._said:
                return super().communicate(input, timeout)
            return self.stdout and self.stdout.read(), self.stderr and self.stderr.read()

        def wait(self, timeout=None):
            return self.returncode if self._said else super().wait(timeout)

        def poll(self):
            return self.returncode if self._said else super().poll()

        def send_signal(self, sig):
            return None if self._said else super().send_signal(sig)

        def terminate(self):
            return None if self._said else super().terminate()

        kill = terminate

        def __exit__(self, *a):
            return None if self._said else super().__exit__(*a)

        def __del__(self, *a, **k):
            return None if self._said else super().__del__(*a, **k)
    subprocess.Popen = Popen


# ---- What the lab says unasked: call this function, stop, ... ----------------------------------------------------------------------------------
_stop, _handler, _calls, _idle = False, None, [], []


def _listen():
    global _stop
    b = b""
    while True:
        more = os.read(_events, 65536)
        if not more:
            os._exit(1)
        b += more
        while len(b) >= 4 and len(b) >= 4 + int.from_bytes(b[:4], "little"):
            n = 4 + int.from_bytes(b[:4], "little")
            e, b = _loads(b[4:n]), b[n:]
            if e[0] == 0:
                _calls.append(e)
                if _idle:
                    _let(_idle.pop())
                else:
                    _real.new(_work, ())
            elif e[0] == 1:
                _stop = True
                _real.new(_insist, ())
            elif e[0] == 2:
                _functions.pop(e[1], None)
            elif e[0] == 3:
                _show()
            elif e[0] == 4:
                try:
                    _tell_nets(e[1])
                except Exception:  # (then there is nothing to see)
                    pass


def _insist():  # (the first thread may be where it must not be interrupted)
    for _ in range(2000):
        if not _stop:
            break
        _thread.interrupt_main()
        _real.sleep(0.005)


def _interrupted(number, frame):
    f = frame
    while f is not None and f.f_code.co_filename != __file__:
        f = f.f_back
    if f is None or f.f_code is _main.__code__:  # (not while it is talking to the lab: _insist() comes again)
        _stopped()


def _stopped():
    global _stop
    _stop = False
    _tell(STOPPED)
    if callable(_handler):
        return _handler(signal.SIGINT, _getframe(1))
    if _handler != signal.SIG_IGN:
        raise KeyboardInterrupt


def _getsignal(number):
    if number != signal.SIGINT:
        return _real.getsignal(number)
    return signal.default_int_handler if _handler is None else _handler


def _signal(number, handler):
    global _handler
    if number != signal.SIGINT:
        return _real.signal(number, handler)
    before, _handler = _handler, None if handler in (signal.SIG_DFL, signal.default_int_handler) else handler
    if (before is None) != (_handler is None):
        _tell(STOPPED, _handler is not None)  # (else Ctrl+C goes through what the lab is just doing for it, a server for example)
    return signal.default_int_handler if before is None else before


def _work():  # functions of the program that the lab calls
    mine = _allocate()
    mine.acquire()
    while True:
        while _calls:
            try:
                _, id, at, function, plain, args, names = _calls.pop(0)
            except IndexError:
                break
            s = Strand(id, at)
            _enter(s)
            f = _functions.get(function)
            fine, value = True, None
            try:
                if f is not None:
                    value = f(*(args if plain else _take(args)), **((names if plain else _take(names)) or {}))
                value = _give(value) if type(value) in _PLAIN or isinstance(value, (Thing, list, tuple, dict, types.GeneratorType)) else None
            except SystemExit:
                pass
            except BaseException as e:
                fine, value = False, _failed(e)
            sys.stdout.flush()
            _tell(DONE, id, fine, value)
            _leave(s)
        _idle.append(mine)
        if _calls:
            continue
        mine.acquire()


# ---- The console ------------------------------------------------------------------------------------------------------------------------------------
class Bytes(io.RawIOBase):
    def writable(self):
        return True

    def write(self, b):
        sys.stdout.write(bytes(b).decode("utf-8", "replace"))
        return len(b)


class Console(io.TextIOBase):
    encoding, errors, name, mode = "utf-8", "replace", "<stdout>", "w"

    def __init__(self):
        self._text, self._ahead = "", 0
        self.buffer = Bytes()

    def writable(self):
        return True

    def write(self, s):
        if type(s) is not str:
            raise TypeError("write() argument must be str, not " + type(s).__name__)
        self._text += s
        if "\n" in s or len(self._text) > 4000:
            self.flush()
        return len(s)

    def flush(self):
        text, self._text = self._text, ""
        for at in range(0, len(text), 50000):
            some = text[at:at + 50000]
            _tell(PRINT, some.encode("utf-8", "replace").decode())
            self._ahead += 1 + len(some) // 1000
            if self._ahead > 500:  # now and then it waits until the circuit has got here
                self._ahead = 0
                _ask(HELP, "_same", (0, 0))


class Keyboard(io.TextIOBase):
    encoding, errors, name, mode = "utf-8", "replace", "<stdin>", "r"

    def readable(self):
        return True

    def readline(self, size=-1):
        return _input() + "\n"

    read = readline

    def __next__(self):
        return self.readline()

    def __iter__(self):
        return self


def _input(prompt=""):
    sys.stdout.flush()
    return _ask(HELP, "input", (str(prompt),))


def _brief(v):
    t = type(v)
    if t in _PLAIN:
        s = repr(v)
    elif t.__module__ == "numpy" and hasattr(v, "shape"):
        s = "%s %s" % ("\u00d7".join(map(str, v.shape)), v.dtype) if v.shape else repr(v)
    elif t.__module__.startswith("torch") and hasattr(v, "shape"):
        s = "%s %s" % (t.__name__, "\u00d7".join(map(str, v.shape)))
    elif t in (list, tuple, set, dict):
        s = repr(v) if len(v) <= 30 and _PLAIN.issuperset(map(type, v)) and (t is not dict or _PLAIN.issuperset(map(type, v.values()))) else "%s of %d" % (t.__name__, len(v))
    else:
        s = t.__name__
    return s if len(s) <= 60 else s[:57] + "..."


def _show():  # its variables, for the lab
    all = []
    for name, v in list(sys.modules["__main__"].__dict__.items()):
        if name[:1] != "_" and not isinstance(v, (type, types.ModuleType, types.FunctionType, types.BuiltinFunctionType, Function)) and len(all) < 200:
            try:
                all.append((name, _brief(v)))
            except Exception:
                pass
    data = _dumps((KNOWS, 0, 0.0, 0, 0, all), 2)
    with _door:
        os.write(_out, struct.pack("<I", len(data)) + data)


# ---- The program --------------------------------------------------------------------------------------------------------------------------------------------
def _where(e):  # the last place in it that led to this, and the words for it
    import traceback
    if isinstance(e, SyntaxError) and e.filename and e.lineno:
        return os.path.basename(e.filename), e.lineno, "%s: %s" % (type(e).__name__, e.msg)
    file, line, t = "", 0, e.__traceback__
    while t is not None:
        name = t.tb_frame.f_code.co_filename
        if name == _program or os.path.dirname(name) == _folder:
            file, line = os.path.basename(name), t.tb_lineno
        t = t.tb_next
    return file, line, traceback.format_exception_only(type(e), e)[-1].strip()


def _report(e):
    sys.stdout.write(_words(e))


def _traceback(module):  # what lies between a function of the program and the lab that has called it is left out
    def without(walk):
        return lambda tb: ((f, where) for f, where in walk(tb) if f.f_code.co_filename != __file__)
    for name in ("walk_tb", "_walk_tb_with_full_positions"):  # (the second one since Python 3.11)
        if hasattr(module, name):
            setattr(module, name, without(getattr(module, name)))


def _words(e):
    import traceback
    if isinstance(e, KeyboardInterrupt):
        return "KeyboardInterrupt\n"
    t = traceback.TracebackException.from_exception(e)
    one = t
    while one is not None:
        one.stack = traceback.StackSummary.from_list([f for f in one.stack if f.filename != __file__])
        for f in one.stack:
            if os.path.dirname(f.filename) == _folder:
                f.filename = os.path.basename(f.filename)
        one = one.__cause__ or (None if one.__suppress_context__ else one.__context__)
    return "".join(t.format())


def _small(n):
    return n if n < 2 else _small(n - 1) + _small(n - 2)


def _main():
    global _slow, _air
    s = Strand(0, 0.0)
    _strands[0] = _here[_ident()] = s
    best = 1e9
    for _ in range(12):  # how quick this computer is: a call of a small function
        begin = _used(s)
        _small(15)
        best = min(best, (_used(s) - begin) / 1973)
    s.mark = _used(s)
    _real.new(_listen, ())
    _slow, names, _air = _ask(HELLO, sys.version.split()[0], best, threading.get_native_id(), importlib.util.find_spec("numpy") is not None)
    sys.stdout = sys.stderr = sys.__stdout__ = sys.__stderr__ = Console()
    sys.stdin = sys.__stdin__ = Keyboard()
    builtins.input = _input
    _real.signal(signal.SIGINT, _interrupted)
    signal.signal, signal.getsignal = _signal, _getsignal
    signal.pause = lambda: _ask(HELP, "_pause", ())
    os.geteuid = os.getuid = lambda: 0
    _special()
    _clock()
    _threads()
    if _air:
        _of_linux()
        _sockets()
    _libraries(names)
    sys.argv = [_program]
    sys.path[0] = _folder
    main = types.ModuleType("__main__")
    main.__file__, main.__builtins__ = _program, builtins
    sys.modules["_dp_side"], sys.modules["__main__"] = sys.modules["__main__"], main
    over = ("", 0, "")
    try:
        with open(_program, encoding="utf-8") as f:
            text = f.read()
        code = compile(text, _program, "exec", dont_inherit=True)
        s.mark = _used(s)
        _tell(LIVES, threading.get_native_id())
        exec(code, main.__dict__)
    except SystemExit as e:
        if type(e.code) is str:
            print(e.code)
    except KeyboardInterrupt:
        print("KeyboardInterrupt")
    except BaseException as e:
        over = _where(e)
        _report(e)
    try:
        for f in reversed(getattr(threading, "_threading_atexits", [])):  # (the threads of a pool wait for this)
            f()
        for t in threading.enumerate():
            if t is not threading.current_thread() and not t.daemon:
                t.join()
        import atexit
        atexit._run_exitfuncs()
    except BaseException as e:
        _report(e)
    sys.stdout.flush()
    _ask(HELP, "_last", ())
    _tell(OVER, "" if over[0] == _program else over[0], over[1], over[2])
    os.read(_in, 1)  # (the lab ends it)


_main()
)py"}) s += part;
    return s;
}

}  // namespace dpapp
