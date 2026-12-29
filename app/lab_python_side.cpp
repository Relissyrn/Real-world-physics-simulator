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
    if isinstance(x, Function):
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
    if callable(getattr(x, "write", None)) and t is not type:  # a file, or whatever is like one
        x = _ask(HELP, "_Far", (_give(x.write),))
        _recent.append(x)
        return (..., THING, x._id)
    if callable(x):
        n = _number()
        _functions[n] = x
        return (..., FUNCTION, n, _takes(x), str(getattr(x, "__name__", t.__name__)))
    raise TypeError("the lab cannot take a value of the type " + t.__name__)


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
    cls, args = v[2], _take(v[3])
    if type(cls) is str:
        return struct.error(*args) if cls == "struct.error" else getattr(builtins, cls, RuntimeError)(*args)
    return _marked(cls)(*args)


def _thing(id, sort, name, of):
    if sort == "class":
        if id not in _classes:
            base = Thing if of is None else getattr(builtins, of, Exception) if type(of) is str else _marked(of)
            if issubclass(base, BaseException):
                _classes[id] = type(name, (base,), {"_of": id, "__module__": "the lab"})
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
            x = object.__new__(k)
        _adopt(x, id)
        if name == "Image" and sort == "object" and "PIL" not in Finder.names:  # one of the lab's Pillow becomes one of the real
            from PIL import Image
            return Image.frombytes(x.mode, x.size, x.tobytes())
    else:
        _counts[id] += 1
    return x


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
)py",
R"py(        return _ask(GET, (..., THING, cls._of), name)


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


def _libraries(names):
    names = set(names) - {"datetime"} - set(getattr(sys, "stdlib_module_names", ()))
    for package in ("numpy", "PIL", "cv2", "onnxruntime", "tflite_runtime", "ai_edge_litert", "pynmea2"):  # (the real ones are better, if they are there)
        if importlib.util.find_spec(package) is not None:
            names = {n for n in names if n.split(".")[0] != package}
    for n in list(names):  # luma.core.render needs luma.core, and that luma
        while "." in n:
            n = n.rpartition(".")[0]
            names.add(n)
    Finder.names = frozenset(names)
    after = {"asyncio": _asyncio, "cv2": _cv2, "PIL.Image": _pil, "subprocess": _subprocess, "glob": _glob, "onnxruntime": _onnx, "tflite_runtime.interpreter": _lite,
             "ai_edge_litert.interpreter": _lite}
    Finder.after = {n: change for n, change in after.items() if n not in names}
    sys.meta_path.insert(0, Finder)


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

    class moment(datetime.datetime):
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
)py",
R"py(                if woken or alone:
                    break
            return got

    class Loop(asyncio.SelectorEventLoop):
        def __init__(self, selector=None):
            super().__init__(selector or Selector())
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
            if self._dp_strand is not None:
                _tell(WAKE, self._dp_strand)

    import warnings
    with warnings.catch_warnings():  # (Python 3.14 still has policies, and complains of whoever uses them)
        warnings.simplefilter("ignore")
        if hasattr(asyncio, "WindowsSelectorEventLoopPolicy"):
            class Policy(asyncio.WindowsSelectorEventLoopPolicy):
                _loop_factory = Loop
            asyncio.set_event_loop_policy(Policy())
        else:
            asyncio.new_event_loop = asyncio.events.new_event_loop = Loop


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
_COMMANDS = frozenset("sudo vcgencmd hostname uname i2cdetect free df top cat clear shutdown poweroff halt reboot systemctl service raspi-config raspi-gpio pinctrl modprobe dtoverlay".split())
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
    return line if first and first[0].rpartition("/")[2] in _COMMANDS else None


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
                    return io.StringIO(text) if plain else io.BytesIO(text.encode())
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
    return signal.default_int_handler if before is None else before


def _work():  # functions of the program that the lab calls
    mine = _allocate()
    mine.acquire()
    while True:
        while _calls:
            try:
                _, id, at, function, plain, args = _calls.pop(0)
            except IndexError:
                break
            s = Strand(id, at)
            _enter(s)
            f = _functions.get(function)
            fine, value = True, None
            try:
                if f is not None:
                    value = f(*(args if plain else _take(args)))
                value = _give(value) if type(value) in _PLAIN or isinstance(value, (Thing, list, tuple)) else None
            except SystemExit:
                pass
            except BaseException as e:
                fine, value = False, type(e).__name__ + ": " + str(e)
                _report(e)
                fine, value = True, None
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

)py",
R"py(    def readline(self, size=-1):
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
    import traceback
    if isinstance(e, KeyboardInterrupt):
        return print("KeyboardInterrupt")
    t = traceback.TracebackException.from_exception(e)
    one = t
    while one is not None:
        one.stack = traceback.StackSummary.from_list([f for f in one.stack if f.filename != __file__])
        for f in one.stack:
            if os.path.dirname(f.filename) == _folder:
                f.filename = os.path.basename(f.filename)
        one = one.__cause__ or (None if one.__suppress_context__ else one.__context__)
    sys.stdout.write("".join(t.format()))


def _small(n):
    return n if n < 2 else _small(n - 1) + _small(n - 2)


def _main():
    global _slow
    s = Strand(0, 0.0)
    _strands[0] = _here[_ident()] = s
    best = 1e9
    for _ in range(12):  # how quick this computer is: a call of a small function
        begin = _used(s)
        _small(15)
        best = min(best, (_used(s) - begin) / 1973)
    s.mark = _used(s)
    _real.new(_listen, ())
    _slow, names = _ask(HELLO, sys.version.split()[0], best, threading.get_native_id(), importlib.util.find_spec("numpy") is not None)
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
