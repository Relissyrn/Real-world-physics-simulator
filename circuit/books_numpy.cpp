// =============================================================================
//  circuit/books_numpy.cpp  -  the part of numpy and ulab that is written in Python
// =============================================================================
//  What can be put together of the functions in numpy.cpp and algebra.cpp: stacking
//  and splitting, statistics, polynomials, files, numpy.linalg, numpy.fft and
//  numpy.random. MicroPython's ulab has a small part of the same.
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int           kPi = Book::Pi, kMicro = Book::Micro, kBoth = Book::Pi | Book::Micro;
const std::vector<Book> kBooks = {
    // What both have.
    {"_ndboth", kBoth, R"py(
import _arrays
try:
    import numpy as np
except ImportError:
    from ulab import numpy as np
def diff(a, n=1, axis=-1, prepend=None, append=None):
    a = np.asarray(a)
    if prepend is not None or append is not None:
        side = list(a.shape)
        side[axis] = 1
        all = [a]
        if prepend is not None:
            p = np.asarray(prepend)
            all.insert(0, p if len(p.shape) else np.full(tuple(side), prepend))
        if append is not None:
            p = np.asarray(append)
            all.append(p if len(p.shape) else np.full(tuple(side), append))
        a = np.concatenate(all, axis=axis)
    axis %= len(a.shape)
    front = (slice(None),) * axis
    for i in range(n):
        a = a[front + (slice(1, None),)] - a[front + (slice(None, -1),)] if a.dtype != np.bool else a[front + (slice(1, None),)] != a[front + (slice(None, -1),)]
    return a
def roll(a, shift, axis=None):
    a = np.asarray(a)
    if axis is None:
        return roll(a.reshape((-1,)), shift, 0).reshape(a.shape)
    if isinstance(axis, tuple):
        for k in range(len(axis)):
            a = roll(a, shift[k] if isinstance(shift, tuple) else shift, axis[k])
        return a
    axis %= len(a.shape)
    n = a.shape[axis]
    if n == 0:
        return a.copy()
    k, front = -shift % n, (slice(None),) * axis
    return np.concatenate((a[front + (slice(k, None),)], a[front + (slice(None, k),)]), axis=axis)
def polyval(p, x):
    x = np.asarray(x)
    y = np.zeros(x.shape, dtype=x.dtype) if len(x.shape) else 0
    for k in p:
        y = y * x + k
    return y
def polyfit(x, y, deg=None, rcond=None, full=False, w=None, cov=False):
    if deg is None or (len(np.asarray(y).shape) == 0):
        x, y, deg = np.arange(len(x)) * 1.0, x, (y if deg is None else deg)
    x, y = np.asarray(x) * 1.0, np.asarray(y) * 1.0
    if deg < 0:
        raise ValueError("expected deg >= 0")
    if len(x) == 0:
        raise TypeError("expected non-empty vector for x")
    if len(x) != len(y):
        raise TypeError("expected x and y to have same length")
    a = np.ones((len(x), deg + 1))
    for k in range(deg - 1, -1, -1):
        a[:, k] = a[:, k + 1] * x
    if w is not None:
        w = np.asarray(w) * 1.0
        a, y = a * w.reshape((-1, 1)), y * (w if len(y.shape) == 1 else w.reshape((-1, 1)))
    scale = np.sqrt(np.sum(a * a, axis=0))
    scale = np.where(scale == 0, 1.0, scale)
    q, r = _arrays.qr(a / scale)
    right = np.dot(q.T, y)
    c = _arrays.solve(r, right)
    c = (c.T / scale).T
    if cov:
        back = _arrays.solve(r, np.eye(deg + 1))
        base = np.dot(back, back.T) / np.outer(scale, scale)
        left = y - np.dot(a, c)
        return c, base * (np.sum(left * left, axis=0) / (len(x) - deg - 1) if cov != "unscaled" else 1)
    return c
def convolve(a, v, mode="full"):
    a, v = np.asarray(a), np.asarray(v)
    if len(v) > len(a):
        a, v = v, a
    if len(a) == 0 or len(v) == 0:
        raise ValueError(("a" if len(a) == 0 else "v") + " cannot be empty")
    all = _arrays.slide(a, v)
    if mode == "full":
        return all
    if mode == "same":
        k = (len(v) - 1) // 2
        return all[k:k + len(a)]
    if mode == "valid":
        return all[len(v) - 1:len(a)]
    raise ValueError("mode must be one of 'valid', 'same', or 'full' (got '" + str(mode) + "')")
def cross(a, b, axis=-1):
    a, b = np.asarray(a), np.asarray(b)
    if a.shape[-1] != 3 or b.shape[-1] != 3:
        raise ValueError("incompatible dimensions for cross product\n(dimension must be 2 or 3)" if a.shape[-1] != 2 else "both vectors must have 3 elements")
    x, y, z, u, v, w = a[..., 0], a[..., 1], a[..., 2], b[..., 0], b[..., 1], b[..., 2]
    r = (y * w - z * v, z * u - x * w, x * v - y * u)
    return np.stack(r, axis=-1) if hasattr(np, "stack") else np.concatenate([np.asarray(k).reshape((-1, 1)) for k in r], axis=1) if len(a.shape) > 1 or len(b.shape) > 1 else np.array(r)
def outer(a, b, out=None):
    return np.asarray(a).reshape((-1, 1)) * np.asarray(b).reshape((1, -1))
def diag(v, k=0):
    v = np.asarray(v)
    if len(v.shape) == 2:
        return np.diagonal(v, k).copy()
    if len(v.shape) != 1:
        raise ValueError("Input must be 1- or 2-d.")
    n = len(v) + abs(k)
    r = np.zeros((n, n), dtype=v.dtype)
    i = np.arange(len(v))
    r[i - min(k, 0), i + max(k, 0)] = v
    return r
def trapezoid(y, x=None, dx=1.0, axis=-1):
    y = np.asarray(y)
    axis %= len(y.shape)
    front = (slice(None),) * axis
    a, b = y[front + (slice(1, None),)], y[front + (slice(None, -1),)]
    if x is not None:
        x = np.asarray(x)
        d = diff(x, axis=axis if len(x.shape) > 1 else 0)
        dx = d if len(d.shape) > 1 else d.reshape(tuple([-1 if i == axis else 1 for i in range(len(y.shape))]))
    return np.sum(dx * (a + b) / 2.0, axis=axis)
trapz = trapezoid
def median(a, axis=None, out=None, overwrite_input=False, keepdims=False):
    a = np.asarray(a)
    if isinstance(axis, tuple):
        rest = [k for k in range(len(a.shape)) if k not in axis and k - len(a.shape) not in axis]
        a, axis = np.transpose(a, rest + [k for k in range(len(a.shape)) if k not in rest]).reshape(tuple([a.shape[k] for k in rest] + [-1])), -1
    was = a.shape
    if axis is None:
        a, axis = a.reshape((-1,)), 0
    a = np.sort(a, axis=axis)
    axis %= len(a.shape)
    n, front = a.shape[axis], (slice(None),) * axis
    if n == 0:
        return np.nan
    m = np.mean(a[front + (slice((n - 1) // 2, n // 2 + 1),)], axis=axis)
    if hasattr(np, "ndarray") and a.dtype.kind == "f":
        last = a[front + (n - 1,)]
        m = np.where(last != last, np.nan, m) if len(np.asarray(m).shape) else (m if last == last else last)
    if keepdims:
        return np.asarray(m).reshape((1,) * len(was) if len(was) != len(a.shape) else tuple([1 if k == axis else was[k] for k in range(len(was))]))
    return m
def logspace(start, stop, num=50, endpoint=True, base=10.0, dtype=None):
    r = np.power(base, np.linspace(start, stop, num, endpoint)) if hasattr(np, "power") else np.asarray(base) ** np.linspace(start, stop, num, endpoint)
    return r if dtype is None else np.array(r, dtype=dtype)
def delete(arr, obj, axis=None):
    a = np.asarray(arr)
    if axis is None:
        a, axis = a.reshape((-1,)), 0
    axis %= len(a.shape)
    n = a.shape[axis]
    keep = [True] * n
    for k in (range(n)[obj] if isinstance(obj, slice) else [obj] if isinstance(obj, int) else [int(k) for k in obj]):
        if k < -n or k >= n:
            raise IndexError("index %d is out of bounds for axis %d with size %d" % (k, axis, n))
        keep[k] = False
    return np.take(a, np.array([k for k in range(n) if keep[k]], dtype=np.uint16 if n < 65536 else np.int64), axis=axis)
class vectorize:
    def __init__(self, fn, otypes=None, **more):
        self.fn, self.otypes, self.__name__ = fn, otypes, getattr(fn, "__name__", "vectorized")
    def __call__(self, *all, **named):
        def shape_of(a):
            return a.shape if hasattr(a, "shape") else ()
        all = [np.asarray(a) if not isinstance(a, (int, float)) else a for a in all]
        shapes = [shape_of(a) for a in all]
        most = max([len(s) for s in shapes])
        shape = [1] * most
        for s in shapes:
            for k in range(len(s)):
                if s[len(s) - 1 - k] != 1:
                    shape[most - 1 - k] = s[len(s) - 1 - k]
        shape = tuple(shape)
        n = 1
        for k in shape:
            n *= k
        rows = [([a] * n if isinstance(a, (int, float)) or not a.shape else (a if a.shape == shape else np.broadcast_to(a, shape)).reshape((-1,)).tolist()) for a in all]
        got = [self.fn(*x, **named) for x in zip(*rows)]
        if got and isinstance(got[0], tuple):
            return tuple([np.array([g[k] for g in got]).reshape(shape) for k in range(len(got[0]))])
        kind = self.otypes if not isinstance(self.otypes, (list, tuple)) else self.otypes[0]
        r = np.array(got) if kind is None else np.array(got, dtype=kind)
        return r.reshape(shape) if shape else r[0]
def _head(b):
    if b[:6] != b"\x93NUMPY":
        raise ValueError("the file is not one of np.save()" if b[:2] != b"\x80\x04" else "Cannot load file containing pickled data when allow_pickle=False")
    if b[6] == 1:
        n, at = b[8] | b[9] << 8, 10
    else:
        n, at = b[8] | b[9] << 8 | b[10] << 16 | b[11] << 24, 12
    text = bytes(b[at:at + n]).decode()
    kind = text.split("'descr'")[1].split("'")[1]
    shape = [int(k) for k in text.split("'shape'")[1].split("(")[1].split(")")[0].split(",") if k.strip()]
    return kind, "True" in text.split("'fortran_order'")[1].split(",")[0], tuple(shape), at + n
def _array(b):
    kind, turned, shape, at = _head(b)
    if kind[0] == ">":
        raise ValueError("numbers with the high byte first (" + kind + ") cannot be read here")
    a = np.frombuffer(bytes(b[at:]) if at % 8 else b[at:], dtype=kind if kind[0] != "|" else kind[1:]) if hasattr(np, "ndarray") else _arrays.numbers(b, kind, at)
    if turned:
        return a.reshape(tuple(reversed(shape))).T
    return a.reshape(shape)
def _bytes(a):
    a = np.asarray(a)
    shape = "(" + ", ".join([str(k) for k in a.shape]) + ("," if len(a.shape) == 1 else "") + ")"
    head = "{'descr': '" + _arrays.code(a) + "', 'fortran_order': False, 'shape': " + shape + ", }"
    head += " " * (-(len(head) + 11) % 64) + "\n"
    return b"\x93NUMPY\x01\x00" + bytes([len(head) & 255, len(head) >> 8]) + head.encode() + a.tobytes()
)py", nullptr},
    {"_numpy", kPi, R"py(
import numpy as np, _arrays, builtins as _b
from _ndboth import *
from _ndboth import _array, _bytes
import numpy.linalg, numpy.random, numpy.fft
AxisError = _arrays.AxisError
little_endian = True
False_, True_ = np.bool(False), np.bool(True)
def _given(shape):
    return (shape,) if isinstance(shape, (int, np.integer)) else tuple(shape)

# ---- What an array is
def shape(a):
    return np.asarray(a).shape
def ndim(a):
    return np.asarray(a).ndim
def size(a, axis=None):
    return np.asarray(a).size if axis is None else np.asarray(a).shape[axis]
def isscalar(x):
    return isinstance(x, (int, float, str, bytes, np.generic))
def iterable(x):
    try:
        iter(x)
        return True
    except TypeError:
        return False
def iscomplexobj(x):
    return np.asarray(x).dtype.kind == "c"
def isrealobj(x):
    return not iscomplexobj(x)
def iscomplex(x):
    return np.imag(np.asarray(x)) != 0
def isreal(x):
    return np.imag(np.asarray(x)) == 0
def result_type(*all):
    r = None
    for x in all:
        y = np.asarray(x) if isinstance(x, (int, float, np.ndarray, np.generic, list)) else np.zeros(1, dtype=x)
        y = y.reshape(-1)[:0]
        r = y if r is None else np.concatenate((r, y))
    return r.dtype
promote_types = result_type
def can_cast(a, to, casting="safe"):
    a = np.asarray(a).dtype if isinstance(a, (np.ndarray, np.generic)) else np.dtype(a)
    to = np.dtype(to)
    if casting == "unsafe":
        return True
    if casting == "same_kind":
        return "buifc".index(a.kind) <= "buifc".index(to.kind) or (a.kind, to.kind) in (("i", "i"), ("f", "f"), ("c", "c"))
    return result_type(a, to) == to
class iinfo:
    def __init__(self, of):
        d = np.dtype(of) if not isinstance(of, (np.ndarray, np.generic)) else of.dtype
        if d.kind not in "iu":
            raise ValueError("Invalid integer data type '" + d.kind + "'.")
        self.dtype, self.kind, self.bits = d, d.kind, d.itemsize * 8
        self.min = 0 if d.kind == "u" else -(1 << self.bits - 1) if self.bits < 64 else -9223372036854775807 - 1
        self.max = ~np.uint64(0) if self.bits == 64 and d.kind == "u" else 9223372036854775807 if self.bits == 64 else (1 << self.bits - (d.kind == "i")) - 1
    def __str__(self):
        return "Machine parameters for %s\n%s\nmin = %s\nmax = %s\n%s\n" % (self.dtype.name, "-" * 63, self.min, self.max, "-" * 63)
    def __repr__(self):
        return "iinfo(min=%s, max=%s, dtype=%s)" % (self.min, self.max, self.dtype.name)
class finfo:
    def __init__(self, of):
        d = np.dtype(of) if not isinstance(of, (np.ndarray, np.generic)) else of.dtype
        if d.kind == "c":
            d = np.dtype("float32" if d.itemsize == 8 else "float64")
        if d.kind != "f":
            raise ValueError("data type " + repr(of) + " not inexact")
        t = d.type
        self.dtype, self.bits = d, d.itemsize * 8
        self.nmant, self.precision, self.maxexp, self.minexp = {16: (10, 3, 16, -14), 32: (23, 6, 128, -126), 64: (52, 15, 1024, -1022)}[self.bits]
        self.eps, self.epsneg, self.tiny = t(2.0 ** -self.nmant), t(2.0 ** (-self.nmant - 1)), t(2.0 ** self.minexp)
        self.smallest_normal, self.smallest_subnormal = self.tiny, t(2.0 ** self.minexp * 2.0 ** -self.nmant)
        self.max = t((2.0 - 2.0 ** -self.nmant) * 2.0 ** (self.maxexp - 1))
        self.min, self.resolution = -self.max, t(10.0 ** -self.precision)
    def __str__(self):
        line = "-" * 63 + "\n"
        return ("Machine parameters for " + self.dtype.name + "\n" + line + "precision = %s   resolution = %s\nmachep = %s   eps =        %s\nnegep =  %s   epsneg =     %s\n" % (self.precision, self.resolution, -self.nmant, self.eps, -self.nmant - 1, self.epsneg)
            + "minexp = %s   tiny =       %s\nmaxexp = %s   max =        %s\nnexp =   %s   min =        -max\nsmallest_normal = %s   smallest_subnormal = %s\n" % (self.minexp, self.tiny, self.maxexp, self.max, self.bits - self.nmant - 1, self.smallest_normal, self.smallest_subnormal) + line)
    def __repr__(self):
        return "finfo(resolution=%s, min=%s, max=%s, dtype=%s)" % (self.resolution, self.min, self.max, self.dtype.name)
_errors = {"divide": "warn", "over": "warn", "under": "ignore", "invalid": "warn"}
def geterr():
    return dict(_errors)
def seterr(all=None, **more):
    was = dict(_errors)
    if all is not None:
        for k in _errors:
            _errors[k] = all
    _errors.update(more)
    return was
class errstate:
    def __init__(self, **how):
        self.how = how
    def __enter__(self):
        self.was = seterr(**self.how)
    def __exit__(self, *e):
        seterr(**self.was)
    def __call__(self, fn):
        def run(*a, **k):
            with self:
                return fn(*a, **k)
        return run

# ---- New arrays
def identity(n, dtype=float):
    return np.eye(n, dtype=dtype)
def geomspace(start, stop, num=50, endpoint=True, dtype=None):
    sign = -1.0 if start < 0 else 1.0
    r = sign * 10.0 ** np.linspace(np.log10(abs(start)), np.log10(abs(stop)), num, endpoint)
    if num > 0:
        r[0] = start
        if endpoint and num > 1:
            r[-1] = stop
    return r if dtype is None else r.astype(dtype)
def tri(N, M=None, k=0, dtype=float):
    return (np.arange(N).reshape(-1, 1) >= np.arange(-k, (N if M is None else M) - k)).astype(dtype)
def tril(m, k=0):
    m = np.asarray(m)
    return np.where(tri(*m.shape[-2:], k=k, dtype=bool), m, np.zeros(1, m.dtype))
def triu(m, k=0):
    m = np.asarray(m)
    return np.where(tri(*m.shape[-2:], k=k - 1, dtype=bool), np.zeros(1, m.dtype), m)
def tril_indices(n, k=0, m=None):
    return np.nonzero(tri(n, m, k, bool))
def triu_indices(n, k=0, m=None):
    return np.nonzero(~tri(n, m, k - 1, bool))
def diagflat(v, k=0):
    return diag(np.asarray(v).ravel(), k)
def diag_indices(n, ndim=2):
    return (np.arange(n),) * ndim
def fill_diagonal(a, val, wrap=False):
    n = _b.min(a.shape)
    a[(np.arange(n),) * a.ndim] = val
def vander(x, N=None, increasing=False):
    x = np.asarray(x)
    N = len(x) if N is None else N
    r = x.reshape(-1, 1) ** np.arange(N)
    return r if increasing else r[:, ::-1]
def fromfunction(function, shape, dtype=float, **more):
    return function(*indices(shape, dtype=dtype), **more)
def fromiter(iter, dtype, count=-1):
    return np.array(list(iter) if count < 0 else [x for x, _ in _b.zip(iter, _b.range(count))], dtype=dtype)
def fromstring(string, dtype=float, count=-1, sep=""):
    r = np.array([float(x) for x in (string.split(sep) if sep.strip() else string.split()) if x.strip()], dtype=dtype)
    return r if count < 0 else r[:count]
def meshgrid(*xi, copy=True, sparse=False, indexing="xy"):
    xi = [np.asarray(x).ravel() for x in xi]
    n = len(xi)
    place = list(range(n))
    if indexing == "xy" and n > 1:
        place[0], place[1] = 1, 0
    shape = [0] * n
    for k in range(n):
        shape[place[k]] = xi[k].size
    r = [xi[k].reshape([xi[k].size if i == place[k] else 1 for i in range(n)]) for k in range(n)]
    return tuple(r) if sparse else tuple([np.broadcast_to(x, shape).copy() for x in r])
def indices(dimensions, dtype=int, sparse=False):
    n = len(dimensions)
    r = [np.arange(dimensions[k], dtype=dtype).reshape([-1 if i == k else 1 for i in range(n)]) for k in range(n)]
    return tuple(r) if sparse else np.stack([np.broadcast_to(x, tuple(dimensions)) for x in r]) if n else np.zeros((0,), dtype)
class _Grid:
    def __init__(self, sparse):
        self.sparse = sparse
    def __getitem__(self, key):
        def row(s):
            start, step = s.start or 0, 1 if s.step is None else s.step
            if isinstance(step, complex) if False else np.asarray(step).dtype.kind == "c":
                return np.linspace(start, s.stop, int(abs(step)))
            return np.arange(start, s.stop, step)
        if isinstance(key, slice):
            return row(key)
        rows = [row(k) for k in key]
        r = meshgrid(*rows, indexing="ij", sparse=self.sparse)
        return r if self.sparse else np.stack(r)
mgrid, ogrid = _Grid(False), _Grid(True)
class _Joined:
    def __init__(self, axis):
        self.axis = axis
    def __getitem__(self, key):
        key = key if isinstance(key, tuple) else (key,)
        parts = [np.arange(k.start or 0, k.stop, 1 if k.step is None else k.step) if isinstance(k, slice) else np.atleast_1d(k) for k in key]
        return np.concatenate(parts) if self.axis == 0 else np.concatenate([p.reshape(-1, 1) if p.ndim == 1 else p for p in parts], axis=1)
r_, c_ = _Joined(0), _Joined(1)
class _Slices:
    def __getitem__(self, key):
        return key
s_ = _Slices()
def ix_(*all):
    n = len(all)
    return tuple([(np.nonzero(np.asarray(a))[0] if np.asarray(a).dtype == bool else np.asarray(a)).reshape([-1 if i == k else 1 for i in range(n)]) for k, a in enumerate(all)])
)py" R"py(
# ---- Shapes
def atleast_1d(*all):
    r = [np.asarray(a).reshape(-1) if np.asarray(a).ndim == 0 else np.asarray(a) for a in all]
    return r[0] if len(r) == 1 else tuple(r)
def atleast_2d(*all):
    r = [np.asarray(a).reshape(1, -1) if np.asarray(a).ndim < 2 else np.asarray(a) for a in all]
    return r[0] if len(r) == 1 else tuple(r)
def atleast_3d(*all):
    r = []
    for a in all:
        a = np.asarray(a)
        r.append(a.reshape(1, -1, 1) if a.ndim < 2 else a[:, :, None] if a.ndim == 2 else a)
    return r[0] if len(r) == 1 else tuple(r)
def vstack(tup, dtype=None):
    return np.concatenate([atleast_2d(a) for a in tup], axis=0, dtype=dtype)
row_stack = vstack
def hstack(tup, dtype=None):
    all = [atleast_1d(a) for a in tup]
    return np.concatenate(all, axis=0 if all and all[0].ndim == 1 else 1, dtype=dtype)
def dstack(tup):
    return np.concatenate([atleast_3d(a) for a in tup], axis=2)
def column_stack(tup):
    return np.concatenate([np.asarray(a).reshape(-1, 1) if np.asarray(a).ndim < 2 else np.asarray(a) for a in tup], axis=1)
def block(arrays):
    if not isinstance(arrays, list):
        return atleast_1d(arrays)
    def deep(x):
        return 1 + deep(x[0]) if isinstance(x, list) else 0
    n = deep(arrays)
    def make(x, level):
        if not isinstance(x, list):
            x = np.asarray(x)
            return x.reshape((1,) * (n - x.ndim) + x.shape) if x.ndim < n else x
        return np.concatenate([make(k, level + 1) for k in x], axis=level - n)
    return make(arrays, 0)
def array_split(ary, indices_or_sections, axis=0):
    ary = np.asarray(ary)
    n = ary.shape[axis]
    if isinstance(indices_or_sections, (int, np.integer)):
        k = int(indices_or_sections)
        if k <= 0:
            raise ValueError("number sections must be larger than 0.")
        each, more = divmod(n, k)
        cuts = [0]
        for i in range(k):
            cuts.append(cuts[-1] + each + (1 if i < more else 0))
    else:
        cuts = [0] + [int(k) for k in indices_or_sections] + [n]
    front = (slice(None),) * (axis % ary.ndim)
    return [ary[front + (slice(cuts[i], cuts[i + 1]),)] for i in range(len(cuts) - 1)]
def split(ary, indices_or_sections, axis=0):
    if isinstance(indices_or_sections, (int, np.integer)) and np.asarray(ary).shape[axis] % indices_or_sections:
        raise ValueError("array split does not result in an equal division")
    return array_split(ary, indices_or_sections, axis)
def vsplit(ary, k):
    return split(ary, k, 0)
def hsplit(ary, k):
    return split(ary, k, 1 if np.asarray(ary).ndim > 1 else 0)
def dsplit(ary, k):
    return split(ary, k, 2)
def tile(A, reps):
    A, reps = np.asarray(A), _given(reps)
    n = _b.max(A.ndim, len(reps))
    A, reps = A.reshape((1,) * (n - A.ndim) + A.shape), (1,) * (n - len(reps)) + reps
    inner = []
    outer = []
    for k in range(n):
        inner += [1, A.shape[k]]
        outer += [reps[k], A.shape[k]]
    return np.broadcast_to(A.reshape(inner), outer).copy().reshape([A.shape[k] * reps[k] for k in range(n)])
def pad(array, pad_width, mode="constant", constant_values=0, end_values=0, **more):
    a = np.asarray(array)
    p = np.broadcast_to(np.asarray(pad_width), (a.ndim, 2)).tolist()
    if mode == "constant":
        v = np.broadcast_to(np.asarray(constant_values), (a.ndim, 2))
        r = a
        for k in range(a.ndim):
            before, after = list(r.shape), list(r.shape)
            before[k], after[k] = p[k]
            r = np.concatenate((np.full(before, v[k, 0], a.dtype), r, np.full(after, v[k, 1], a.dtype)), axis=k)
        return r
    if callable(mode):
        raise NotImplementedError("np.pad() with a function is not in the lab's numpy")
    for k in range(a.ndim):
        n, (b, e) = a.shape[k], p[k]
        i = np.arange(-b, n + e)
        if mode == "edge":
            i = np.clip(i, 0, n - 1)
        elif mode == "wrap":
            i = i % n
        elif mode == "symmetric":
            i = i % (2 * n)
            i = np.where(i < n, i, 2 * n - 1 - i)
        elif mode == "reflect":
            i = i % _b.max(1, 2 * n - 2)
            i = np.where(i < n, i, 2 * n - 2 - i)
        else:
            raise ValueError("mode '%s' is not supported" % mode)
        a = np.take(a, i, axis=k)
    return a
def fliplr(m):
    return np.flip(m, 1)
def flipud(m):
    return np.flip(m, 0)
def rot90(m, k=1, axes=(0, 1)):
    m = np.asarray(m)
    k %= 4
    if k == 0:
        return m[...]
    if k == 2:
        return np.flip(m, axes)
    return np.swapaxes(np.flip(m, axes[1]), *axes) if k == 1 else np.flip(np.swapaxes(m, *axes), axes[1])
def rollaxis(a, axis, start=0):
    n = np.asarray(a).ndim
    axis, start = axis % n, start % n if start < 0 else start
    return np.moveaxis(a, axis, start - 1 if axis < start else start)
def append(arr, values, axis=None):
    if axis is None:
        return np.concatenate((np.asarray(arr).ravel(), np.asarray(values).ravel()))
    return np.concatenate((arr, values), axis=axis)
def insert(arr, obj, values, axis=None):
    a = np.asarray(arr)
    if axis is None:
        a, axis = a.ravel(), 0
    axis %= a.ndim
    n = a.shape[axis]
    one = isinstance(obj, (int, np.integer))
    at = [int(obj)] if one else list(range(n)[obj]) if isinstance(obj, slice) else [int(k) for k in obj]
    at = [k + n if k < 0 else k for k in at]
    if any([k < 0 or k > n for k in at]):
        raise IndexError("index %d is out of bounds for axis %d with size %d" % (obj if one else at[0], axis, n))
    values = np.array(values, dtype=a.dtype, ndmin=a.ndim)
    if one:
        values = np.moveaxis(values, 0, axis) if values.ndim == a.ndim and np.asarray(values).shape[axis] == 1 and a.ndim > 1 else values
        many = values.shape[axis] if values.ndim == a.ndim else 1
        at = at * many
    order = sorted(range(len(at)), key=lambda i: at[i])
    shape = list(a.shape)
    shape[axis] += len(at)
    r = np.empty(shape, dtype=a.dtype)
    places = [0] * len(at)
    for k, i in enumerate(order):
        places[i] = at[i] + k
    old = np.ones(shape[axis], dtype=bool)
    old[places] = False
    front = (slice(None),) * axis
    r[front + (np.nonzero(old)[0],)] = a
    r[front + (np.array(places, dtype=int),)] = values
    return r
def resize(a, new_shape):
    a, new_shape = np.asarray(a).ravel(), _given(new_shape)
    n = 1
    for k in new_shape:
        n *= k
    return np.zeros(new_shape, a.dtype) if a.size == 0 else a[np.arange(n) % a.size].reshape(new_shape)
def broadcast_shapes(*all):
    return broadcast_arrays(*[np.broadcast_to(np.zeros(1), s) for s in all])[0].shape if all else ()
def broadcast_arrays(*all):
    all = [np.asarray(a) for a in all]
    s = all[0]
    for a in all[1:]:
        s = np.broadcast_to(np.zeros(1), s.shape) + np.broadcast_to(np.zeros(1), a.shape)
    return tuple([np.broadcast_to(a, s.shape) for a in all])
def trim_zeros(filt, trim="fb"):
    at = np.nonzero(np.asarray(filt))[0]
    if len(at) == 0:
        return filt[:0]
    return filt[at[0] if "f" in trim else 0:at[-1] + 1 if "b" in trim else len(filt)]
def ndindex(*shape):
    shape = shape[0] if len(shape) == 1 and isinstance(shape[0], tuple) else shape
    def go(front, rest):
        if not rest:
            yield front
        else:
            for k in range(rest[0]):
                for x in go(front + (k,), rest[1:]):
                    yield x
    return go((), tuple(shape))
def ndenumerate(arr):
    arr = np.asarray(arr)
    for k in ndindex(*arr.shape):
        yield k, arr[k]
def nditer(op, *more, **how):
    return iter(np.asarray(op).ravel())
def unravel_index(indices, shape, order="C"):
    shape, i, r = _given(shape), np.asarray(indices), []
    n = 1
    for k in shape:
        n *= k
    if np.any(i < 0) or np.any(i >= n):
        raise ValueError("index %d is out of bounds for array with size %d" % (int(np.max(i)), n))
    for k in reversed(shape):
        r.insert(0, i % k)
        i = i // k
    return tuple(r)
def ravel_multi_index(multi_index, dims, mode="raise", order="C"):
    r = np.asarray(multi_index[0]) * 0
    for i, n in _b.zip(multi_index, dims):
        r = r * n + np.asarray(i)
    return r
)py" R"py(
# ---- Statistics
def ptp(a, axis=None, out=None, keepdims=False):
    return np.max(a, axis=axis, keepdims=keepdims) - np.min(a, axis=axis, keepdims=keepdims)
def average(a, axis=None, weights=None, returned=False, keepdims=False):
    a = np.asarray(a)
    if weights is None:
        r = np.mean(a, axis=axis, keepdims=keepdims)
        return (r, np.asarray(a.size / np.asarray(r).size)) if returned else r
    w = np.asarray(weights)
    if w.shape != a.shape:
        if axis is None:
            raise TypeError("Axis must be specified when shapes of a and weights differ.")
        w = np.broadcast_to(w.reshape([-1 if i == axis % a.ndim else 1 for i in range(a.ndim)]), a.shape)
    all = np.sum(w, axis=axis, keepdims=keepdims)
    if np.any(all == 0):
        raise ZeroDivisionError("Weights sum to zero, can't be normalized")
    r = np.sum(a * w, axis=axis, keepdims=keepdims) / all
    return (r, all) if returned else r
def quantile(a, q, axis=None, out=None, overwrite_input=False, method="linear", keepdims=False):
    a, q = np.asarray(a), np.asarray(q)
    if np.any(q < 0) or np.any(q > 1):
        raise ValueError("Quantiles must be in the range [0, 1]")
    kind = a.dtype if a.dtype.kind == "f" else np.dtype(float)
    was = a.ndim
    if axis is None:
        a, axis = a.ravel(), 0
    axis %= a.ndim
    a = np.moveaxis(np.sort(a, axis=axis), axis, 0)
    n = a.shape[0]
    at = q * (n - 1)
    low = np.floor(at)
    if method == "nearest":
        r = np.take(a, np.round(at).astype(int), axis=0)
    elif method == "lower":
        r = np.take(a, low.astype(int), axis=0)
    elif method == "higher":
        r = np.take(a, np.ceil(at).astype(int), axis=0)
    else:
        x, y = np.take(a, low.astype(int), axis=0), np.take(a, np.minimum(low + 1, n - 1).astype(int), axis=0)
        t = (at - low).reshape(q.shape + (1,) * (a.ndim - 1)) if q.ndim or a.ndim > 1 else at - low
        if method == "midpoint":
            t = np.where(t == 0, 0.0, 0.5)
        d = np.subtract(y, x)
        r = np.where(t >= 0.5, y - d * (1 - t), x + d * t)
    if method == "linear" and kind != np.float64:
        r = np.asarray(r).astype(kind)
    if keepdims:
        s = [1] * was if was != a.ndim else [1 if i == axis else k for i, k in enumerate(np.moveaxis(a, 0, axis).shape)]
        r = np.asarray(r).reshape(list(q.shape) + s)
    return r[()] if isinstance(r, np.ndarray) and r.ndim == 0 else r
def percentile(a, q, axis=None, out=None, overwrite_input=False, method="linear", keepdims=False):
    q = np.asarray(q) / 100
    if np.any(q < 0) or np.any(q > 1):
        raise ValueError("Percentiles must be in the range [0, 100]")
    return quantile(a, q, axis, method=method, keepdims=keepdims)
def _whole(a, with_):
    a = np.asarray(a)
    bad = np.isnan(a) if a.dtype.kind in "fc" else np.zeros(a.shape, bool)
    return np.where(bad, np.asarray(with_, a.dtype), a), bad
def nansum(a, axis=None, dtype=None, keepdims=False):
    return np.sum(_whole(a, 0)[0], axis=axis, dtype=dtype, keepdims=keepdims)
def nanprod(a, axis=None, keepdims=False):
    return np.prod(_whole(a, 1)[0], axis=axis, keepdims=keepdims)
def nancumsum(a, axis=None):
    return np.cumsum(_whole(a, 0)[0], axis=axis)
def nanmean(a, axis=None, dtype=None, keepdims=False):
    x, bad = _whole(a, 0)
    return np.sum(x, axis=axis, keepdims=keepdims) / np.sum(~bad, axis=axis, keepdims=keepdims)
def nanvar(a, axis=None, dtype=None, ddof=0, keepdims=False):
    x, bad = _whole(a, 0)
    n = np.sum(~bad, axis=axis, keepdims=True)
    d = np.where(bad, 0, x - np.sum(x, axis=axis, keepdims=True) / n)
    return np.sum(d * d, axis=axis, keepdims=keepdims) / (np.sum(~bad, axis=axis, keepdims=keepdims) - ddof)
def nanstd(a, axis=None, dtype=None, ddof=0, keepdims=False):
    return np.sqrt(nanvar(a, axis, dtype, ddof, keepdims))
def nanmin(a, axis=None, keepdims=False):
    return np.fmin.reduce(np.asarray(a) if axis is not None else np.ravel(a), axis=axis or 0, keepdims=keepdims)
def nanmax(a, axis=None, keepdims=False):
    return np.fmax.reduce(np.asarray(a) if axis is not None else np.ravel(a), axis=axis or 0, keepdims=keepdims)
def nanargmin(a, axis=None):
    return np.argmin(_whole(a, np.inf)[0], axis=axis)
def nanargmax(a, axis=None):
    return np.argmax(_whole(a, -np.inf)[0], axis=axis)
def nanmedian(a, axis=None):
    a = np.asarray(a)
    if axis is None:
        return median(a[~np.isnan(a)])
    return apply_along_axis(lambda x: median(x[~np.isnan(x)]), axis, a)
def nanpercentile(a, q, axis=None):
    a = np.asarray(a)
    return percentile(a[~np.isnan(a)], q) if axis is None else apply_along_axis(lambda x: percentile(x[~np.isnan(x)], q), axis, a)
def cov(m, y=None, rowvar=True, bias=False, ddof=None):
    m = atleast_2d(np.asarray(m, float))
    if not rowvar and m.shape[0] != 1:
        m = m.T
    if y is not None:
        y = atleast_2d(np.asarray(y, float))
        m = np.concatenate((m, y.T if not rowvar and y.shape[0] != 1 else y))
    d = m - np.mean(m, axis=1, keepdims=True)
    return np.squeeze(np.dot(d, d.T) / (m.shape[1] - ((0 if bias else 1) if ddof is None else ddof)))[()]
def corrcoef(x, y=None, rowvar=True):
    c = np.asarray(cov(x, y, rowvar))
    if c.ndim == 0:
        return c / c
    s = np.sqrt(np.diagonal(c))
    return np.clip(c / s[:, None] / s[None, :], -1, 1)
def correlate(a, v, mode="valid"):
    a, v = np.asarray(a), np.conjugate(np.asarray(v))
    r = _arrays.slide(a, v[::-1])
    n, k = _b.max(len(a), len(v)), _b.min(len(a), len(v))
    if mode == "full":
        return r
    if mode == "same":
        i = (k - 1) // 2 if len(a) >= len(v) else k - 1 - (k - 1) // 2
        return r[i:i + n]
    return r[k - 1:n]
def histogram_bin_edges(a, bins=10, range=None, weights=None):
    a = np.asarray(a).ravel()
    if isinstance(bins, str):
        if a.size == 0:
            bins = 1
        else:
            sturges = ptp(a) / (np.log2(a.size) + 1.0)
            if bins == "auto":
                fd = 2.0 * (percentile(a, 75) - percentile(a, 25)) * a.size ** (-1.0 / 3.0)
                width = _b.min(fd, sturges) if fd else sturges
            elif bins == "sqrt":
                width = ptp(a) / np.sqrt(a.size)
            else:
                width = sturges
            bins = int(np.ceil(ptp(a) / width)) if width else 1
    if isinstance(bins, (int, np.integer)):
        if range is not None:
            low, high = range
        elif a.size == 0:
            low, high = 0.0, 1.0
        else:
            low, high = np.min(a), np.max(a)
        if low > high:
            raise ValueError("max must be larger than min in range parameter.")
        if low == high:
            low, high = low - 0.5, high + 0.5
        return np.linspace(low, high, bins + 1)
    bins = np.asarray(bins)
    if np.any(bins[:-1] > bins[1:]):
        raise ValueError("`bins` must increase monotonically, when an array")
    return bins
def histogram(a, bins=10, range=None, density=None, weights=None):
    a = np.asarray(a).ravel()
    edges = histogram_bin_edges(a, bins, range, weights)
    keep = (a >= edges[0]) & (a <= edges[-1])
    i = np.minimum(np.searchsorted(edges, a[keep], side="right") - 1, len(edges) - 2)
    n = np.bincount(i, None if weights is None else np.asarray(weights).ravel()[keep], minlength=len(edges) - 1)
    if density:
        return n / diff(edges) / np.sum(n), edges
    return n, edges
def histogram2d(x, y, bins=10, range=None, density=None, weights=None):
    x, y = np.asarray(x), np.asarray(y)
    one = isinstance(bins, (int, np.integer))
    p = histogram_bin_edges(x, bins if one else bins[0], range and range[0])
    q = histogram_bin_edges(y, bins if one else bins[1], range and range[1])
    keep = (x >= p[0]) & (x <= p[-1]) & (y >= q[0]) & (y <= q[-1])
    i = np.minimum(np.searchsorted(p, x[keep], side="right") - 1, len(p) - 2)
    k = np.minimum(np.searchsorted(q, y[keep], side="right") - 1, len(q) - 2)
    h = np.bincount(i * (len(q) - 1) + k, None if weights is None else np.asarray(weights)[keep], minlength=(len(p) - 1) * (len(q) - 1)).reshape(len(p) - 1, len(q) - 1).astype(float)
    if density:
        h = h / np.sum(h) / diff(p)[:, None] / diff(q)[None, :]
    return h, p, q
def digitize(x, bins, right=False):
    bins = np.asarray(bins)
    if len(bins) > 1 and bins[0] > bins[-1]:
        return len(bins) - np.searchsorted(bins[::-1], x, side="right" if right else "left")
    return np.searchsorted(bins, x, side="left" if right else "right")
def gradient(f, *varargs, axis=None, edge_order=1):
    f = np.asarray(f)
    axes = list(range(f.ndim)) if axis is None else [k % f.ndim for k in _given(axis)]
    steps = list(varargs) if len(varargs) == len(axes) else [varargs[0]] * len(axes) if varargs else [1.0] * len(axes)
    r = []
    for k, h in _b.zip(axes, steps):
        a = np.moveaxis(f, k, 0) * 1.0
        n = a.shape[0]
        if n < edge_order + 1:
            raise ValueError("Shape of array too small to calculate a numerical gradient, at least (edge_order + 1) elements are required.")
        g, h = np.empty(a.shape), np.asarray(h)
        side = [-1] + [1] * (a.ndim - 1)
        if h.ndim == 0:
            g[1:-1] = (a[2:] - a[:-2]) / (2.0 * h)
            g[0], g[-1] = (a[1] - a[0]) / h, (a[-1] - a[-2]) / h
            if edge_order == 2:
                g[0], g[-1] = (-1.5 * a[0] + 2.0 * a[1] - 0.5 * a[2]) / h, (1.5 * a[-1] - 2.0 * a[-2] + 0.5 * a[-3]) / h
        else:
            d = diff(h)
            p, q = d[:-1].reshape(side), d[1:].reshape(side)
            g[1:-1] = -q / (p * (p + q)) * a[:-2] + (q - p) / (p * q) * a[1:-1] + p / (q * (p + q)) * a[2:]
            g[0], g[-1] = (a[1] - a[0]) / d[0], (a[-1] - a[-2]) / d[-1]
        r.append(np.moveaxis(g, 0, k))
    return r[0] if len(r) == 1 else tuple(r)
def ediff1d(ary, to_end=None, to_begin=None):
    r = [diff(np.asarray(ary).ravel())]
    if to_begin is not None:
        r.insert(0, np.asarray(to_begin).ravel())
    if to_end is not None:
        r.append(np.asarray(to_end).ravel())
    return np.concatenate(r)
)py" R"py(
# ---- Equal, in, among
def isclose(a, b, rtol=1e-05, atol=1e-08, equal_nan=False):
    a, b = np.asarray(a), np.asarray(b)
    r = (np.abs(a - b) <= atol + rtol * np.abs(b)) & np.isfinite(b) | (a == b)
    return r | (np.isnan(a) & np.isnan(b)) if equal_nan else r
def allclose(a, b, rtol=1e-05, atol=1e-08, equal_nan=False):
    return bool(np.all(isclose(a, b, rtol, atol, equal_nan)))
def array_equal(a1, a2, equal_nan=False):
    a1, a2 = np.asarray(a1), np.asarray(a2)
    if a1.shape != a2.shape:
        return False
    return bool(np.all((a1 == a2) | ((a1 != a1) & (a2 != a2)) if equal_nan else a1 == a2))
def array_equiv(a1, a2):
    try:
        return bool(np.all(np.asarray(a1) == np.asarray(a2)))
    except ValueError:
        return False
def isin(element, test_elements, assume_unique=False, invert=False):
    a, t = np.asarray(element), np.unique(np.asarray(test_elements).ravel())
    if t.size == 0:
        r = np.zeros(a.shape, bool)
    else:
        r = t[np.minimum(np.searchsorted(t, a), t.size - 1)] == a
    return ~r if invert else r
def in1d(ar1, ar2, assume_unique=False, invert=False):
    return isin(np.asarray(ar1).ravel(), ar2, invert=invert)
def intersect1d(ar1, ar2, assume_unique=False):
    a = np.unique(ar1)
    return a[isin(a, ar2)]
def setdiff1d(ar1, ar2, assume_unique=False):
    a = np.unique(ar1)
    return a[isin(a, ar2, invert=True)]
def union1d(ar1, ar2):
    return np.unique(np.concatenate((np.asarray(ar1).ravel(), np.asarray(ar2).ravel())))
def setxor1d(ar1, ar2, assume_unique=False):
    return union1d(setdiff1d(ar1, ar2), setdiff1d(ar2, ar1))
def argwhere(a):
    a = atleast_1d(a)
    return np.stack(np.nonzero(a), axis=1)
def flatnonzero(a):
    return np.nonzero(np.ravel(a))[0]
def nan_to_num(x, copy=True, nan=0.0, posinf=None, neginf=None):
    x = np.asarray(x)
    if x.dtype.kind != "f":
        return x
    most = finfo(x.dtype).max
    r = np.where(np.isnan(x), nan, np.where(x == np.inf, most if posinf is None else posinf, np.where(x == -np.inf, -most if neginf is None else neginf, x))).astype(x.dtype)
    return r if r.ndim else r[()]
def select(condlist, choicelist, default=0):
    r = default
    for c, x in _b.zip(reversed(condlist), reversed(choicelist)):
        r = np.where(c, x, r)
    return r
def piecewise(x, condlist, funclist, *args, **kw):
    x = np.asarray(x)
    condlist = [condlist] if not isinstance(condlist, (list, tuple)) else [np.broadcast_to(np.asarray(c), x.shape) for c in condlist]
    if len(funclist) == len(condlist) + 1:
        rest = np.zeros(x.shape, bool)
        for c in condlist:
            rest = rest | c
        condlist = list(condlist) + [~rest]
    r = np.zeros(x.shape, x.dtype)
    for c, f in _b.zip(condlist, funclist):
        r[c] = f(x[c], *args, **kw) if callable(f) else f
    return r
def choose(a, choices, out=None, mode="raise"):
    a = np.asarray(a)
    all = np.stack(broadcast_arrays(a, *choices)[1:])
    return np.take_along_axis(all, np.broadcast_to(a, all.shape[1:])[None], 0)[0]
def compress(condition, a, axis=None, out=None):
    a = np.asarray(a)
    return np.take(a, np.nonzero(np.asarray(condition))[0], axis=axis)
def extract(condition, arr):
    return np.ravel(arr)[np.nonzero(np.ravel(condition))[0]]
def place(arr, mask, vals):
    n = int(np.count_nonzero(mask))
    arr[np.asarray(mask).astype(bool)] = resize(vals, n)
def putmask(a, mask, values):
    v = np.broadcast_to(np.asarray(values), a.shape) if np.asarray(values).size in (1, a.size) else resize(values, a.shape)
    a[np.asarray(mask).astype(bool)] = v[np.asarray(mask).astype(bool)]
def put(a, ind, v, mode="raise"):
    ind = np.asarray(ind)
    a.ravel()[ind] = v if np.asarray(v).size in (1, ind.size) else resize(v, ind.shape)
def copyto(dst, src, casting="same_kind", where=True):
    if where is True:
        dst[...] = src
    else:
        putmask(dst, np.broadcast_to(where, dst.shape), np.broadcast_to(src, dst.shape))
def _along(a, i, axis):
    return tuple([i if k == axis % a.ndim else np.arange(a.shape[k]).reshape([-1 if j == k else 1 for j in range(a.ndim)]) for k in range(a.ndim)])
def take_along_axis(arr, indices, axis=-1):
    arr = np.asarray(arr)
    if axis is None:
        arr, axis = arr.ravel(), 0
    return arr[_along(arr, np.asarray(indices), axis)]
def put_along_axis(arr, indices, values, axis):
    arr[_along(arr, np.asarray(indices), axis)] = values
def partition(a, kth, axis=-1):
    return np.sort(a, axis=axis)
def argpartition(a, kth, axis=-1):
    return np.argsort(a, axis=axis)
def lexsort(keys, axis=-1):
    i = np.arange(np.asarray(keys[0]).shape[-1])
    for k in keys:
        i = i[np.argsort(np.asarray(k)[i], kind="stable")]
    return i
def apply_along_axis(func1d, axis, arr, *args, **kw):
    a = np.moveaxis(np.asarray(arr), axis, -1)
    shape = a.shape[:-1]
    r = [np.asarray(func1d(row, *args, **kw)) for row in a.reshape(-1, a.shape[-1])]
    out = np.stack(r).reshape(shape + r[0].shape)
    return np.moveaxis(out, -1, axis) if r[0].ndim == 1 else out
def apply_over_axes(func, a, axes):
    for k in _given(axes):
        r = np.asarray(func(a, k))
        a = r if r.ndim == np.asarray(a).ndim else np.expand_dims(r, k)
    return a
def frompyfunc(func, nin, nout):
    return vectorize(func)
)py" R"py(
# ---- Products, polynomials, windows
def inner(a, b):
    a, b = np.asarray(a), np.asarray(b)
    return a * b if a.ndim == 0 or b.ndim == 0 else tensordot(a, b, axes=(-1, -1))
def vdot(a, b):
    return np.dot(np.conjugate(np.asarray(a)).ravel(), np.asarray(b).ravel())
def vecdot(x1, x2, axis=-1):
    return np.sum(np.conjugate(np.asarray(x1)) * np.asarray(x2), axis=axis)
def tensordot(a, b, axes=2):
    a, b = np.asarray(a), np.asarray(b)
    if isinstance(axes, (int, np.integer)):
        p, q = list(range(a.ndim - axes, a.ndim)), list(range(axes))
    else:
        p, q = [[k % x.ndim for k in _given(s)] for x, s in _b.zip((a, b), axes)]
    if [a.shape[k] for k in p] != [b.shape[k] for k in q]:
        raise ValueError("shape-mismatch for sum")
    u, v = [k for k in range(a.ndim) if k not in p], [k for k in range(b.ndim) if k not in q]
    n = 1
    for k in p:
        n *= a.shape[k]
    x = np.transpose(a, u + p).reshape(-1, n) if a.ndim else a.reshape(1, 1)
    y = np.transpose(b, q + v).reshape(n, -1) if b.ndim else b.reshape(1, 1)
    r = np.matmul(x, y).reshape([a.shape[k] for k in u] + [b.shape[k] for k in v])
    return r if r.ndim else r[()]
def kron(a, b):
    a, b = np.asarray(a), np.asarray(b)
    n = _b.max(a.ndim, b.ndim)
    a, b = a.reshape((1,) * (n - a.ndim) + a.shape), b.reshape((1,) * (n - b.ndim) + b.shape)
    x, y = [], []
    for k in range(n):
        x += [a.shape[k], 1]
        y += [1, b.shape[k]]
    return (a.reshape(x) * b.reshape(y)).reshape([a.shape[k] * b.shape[k] for k in range(n)])
def polyadd(a, b):
    a, b = atleast_1d(a), atleast_1d(b)
    n = _b.max(len(a), len(b))
    return np.concatenate((np.zeros(n - len(a), a.dtype), a)) + np.concatenate((np.zeros(n - len(b), b.dtype), b))
def polysub(a, b):
    return polyadd(a, -atleast_1d(b))
def polymul(a, b):
    return convolve(atleast_1d(a), atleast_1d(b))
def polyder(p, m=1):
    p = np.asarray(p)
    for i in range(m):
        p = p[:-1] * np.arange(len(p) - 1, 0, -1)
    return p
def polyint(p, m=1, k=0):
    p = np.asarray(p)
    for i in range(m):
        p = np.concatenate((p / np.arange(len(p), 0, -1), [k]))
    return p
def polydiv(u, v):
    u, v = atleast_1d(u) * 1.0, atleast_1d(v) * 1.0
    r, q = u.copy(), np.zeros(_b.max(len(u) - len(v) + 1, 1))
    for k in range(len(u) - len(v) + 1):
        q[k] = r[k] / v[0]
        r[k:k + len(v)] -= q[k] * v
    while len(r) > 1 and abs(r[0]) <= 1e-14 * np.max(np.abs(u)):
        r = r[1:]
    return q, r
def roots(p):
    p = atleast_1d(p)
    at = np.nonzero(p)[0]
    if len(at) == 0:
        return np.array([])
    end = len(p) - at[-1] - 1
    p = p[at[0]:at[-1] + 1] * 1.0
    n = len(p)
    r = np.array([])
    if n > 1:
        a = diag(np.ones(n - 2), -1)
        a[0, :] = -p[1:] / p[0]
        r = np.linalg.eigvals(a)
    return np.concatenate((r, np.zeros(end, r.dtype)))
def poly(seq):
    a = np.asarray(seq) * 1.0
    if a.ndim == 2:
        a = np.linalg.eigvals(a)
    r = np.ones(1)
    for x in a:
        r = convolve(r, np.stack((np.ones(1, a.dtype)[0], -x)))
    return np.real(r).copy() if r.dtype.kind == "c" and allclose(np.imag(r), 0) else r
class poly1d:
    def __init__(self, c, r=False, variable="x"):
        c = poly(c) if r else atleast_1d(c.coeffs if isinstance(c, poly1d) else c)
        at = np.nonzero(c)[0]
        self.coeffs, self.variable = (c[at[0]:] if len(at) else c[-1:]), variable
        self.c = self.coef = self.coefficients = self.coeffs
        self.order = self.o = len(self.coeffs) - 1
    def __call__(self, x):
        return polyval(self.coeffs, x)
    def __getitem__(self, k):
        return self.coeffs[self.order - k] if 0 <= k <= self.order else 0
    def __len__(self):
        return self.order
    def __add__(self, o):
        return poly1d(polyadd(self.coeffs, poly1d(o).coeffs))
    def __sub__(self, o):
        return poly1d(polysub(self.coeffs, poly1d(o).coeffs))
    def __mul__(self, o):
        return poly1d(polymul(self.coeffs, poly1d(o).coeffs))
    def __neg__(self):
        return poly1d(-self.coeffs)
    def __truediv__(self, o):
        q, r = polydiv(self.coeffs, poly1d(o).coeffs)
        return poly1d(q), poly1d(r)
    def __pow__(self, n):
        r = poly1d([1])
        for i in range(n):
            r = r * self
        return r
    __radd__, __rmul__ = __add__, __mul__
    def __eq__(self, o):
        return array_equal(self.coeffs, o.coeffs)
    def __getattr__(self, name):
        if name in ("roots", "r"):
            return roots(self.coeffs)
        raise AttributeError("'poly1d' object has no attribute '" + name + "'")
    def deriv(self, m=1):
        return poly1d(polyder(self.coeffs, m))
    def integ(self, m=1, k=0):
        return poly1d(polyint(self.coeffs, m, k))
    def __repr__(self):
        return "poly1d(" + repr(self.coeffs)[6:]
def sinc(x):
    y = np.pi * np.where(np.asarray(x) == 0, 1.0e-20, x)
    return np.sin(y) / y
def angle(z, deg=False):
    r = np.arctan2(np.imag(np.asarray(z)), np.real(np.asarray(z)))
    return np.degrees(r) if deg else r
def unwrap(p, discont=None, axis=-1, period=6.283185307179586):
    p = np.asarray(p) * 1.0
    d = diff(p, axis=axis)
    m = np.mod(d + period / 2, period) - period / 2
    m = np.where((m == -period / 2) & (d > 0), period / 2, m)
    fix = np.where(np.abs(d) < (period / 2 if discont is None else _b.max(discont, period / 2)), 0, m - d)
    front = (slice(None),) * (axis % p.ndim)
    r = p.copy()
    r[front + (slice(1, None),)] = p[front + (slice(1, None),)] + np.cumsum(fix, axis=axis)
    return r
def _window(M, f):
    if M < 1:
        return np.array([])
    return np.ones(1) if M == 1 else f(np.arange(1 - M, M, 2))
def hanning(M):
    return _window(M, lambda n: 0.5 + 0.5 * np.cos(np.pi * n / (M - 1)))
def hamming(M):
    return _window(M, lambda n: 0.54 + 0.46 * np.cos(np.pi * n / (M - 1)))
def blackman(M):
    return _window(M, lambda n: 0.42 + 0.5 * np.cos(np.pi * n / (M - 1)) + 0.08 * np.cos(2.0 * np.pi * n / (M - 1)))
def bartlett(M):
    return _window(M, lambda n: np.where(n <= 0, 1 + n / (M - 1), 1 - n / (M - 1)))
def i0(x):
    x = np.asarray(x) * 1.0
    r = t = np.ones(x.shape)
    for k in range(1, 60):
        t = t * (x / (2 * k)) ** 2
        r = r + t
    return r
def kaiser(M, beta):
    return _window(M, lambda n: i0(beta * np.sqrt(1 - (n / (M - 1)) ** 2)) / i0(beta))
def packbits(a, axis=None, bitorder="big"):
    a = (np.ravel(a) != 0).astype(np.uint8)
    a = np.concatenate((a, np.zeros(-len(a) % 8, np.uint8))).reshape(-1, 8)
    by = np.array([128, 64, 32, 16, 8, 4, 2, 1] if bitorder == "big" else [1, 2, 4, 8, 16, 32, 64, 128])
    return np.sum(a * by, axis=1).astype(np.uint8)
def unpackbits(a, axis=None, count=None, bitorder="big"):
    by = np.arange(7, -1, -1) if bitorder == "big" else np.arange(8)
    r = (np.ravel(a)[:, None] >> by & 1).astype(np.uint8).ravel()
    return r if count is None else r[:count]
)py" R"py(
# ---- Files
def _open(file, how, end=""):
    if hasattr(file, "read") or hasattr(file, "write"):
        return file, False
    file = str(file)
    return open(file if not end or file.endswith(end) else file + end, how), True
def save(file, arr, allow_pickle=True, fix_imports=True):
    f, own = _open(file, "wb", ".npy")
    f.write(_bytes(arr))
    if own:
        f.close()
def _short(n):
    return bytes([n & 255, n >> 8 & 255])
def _long(n):
    return _short(n) + _short(n >> 16)
def savez(file, *args, **kwds):
    import binascii
    all = {"arr_%d" % k: a for k, a in enumerate(args)}
    all.update(kwds)
    out, last = b"", b""
    for name, a in all.items():
        data, name = _bytes(a), name.encode() + b".npy"
        what = b"\x14\x00\x00\x00\x00\x00\x00\x00\x21\x00" + _long(binascii.crc32(data)) + _long(len(data)) * 2 + _short(len(name)) + b"\x00\x00"
        last += b"PK\x01\x02\x14\x00" + what + b"\x00" * 6 + b"\x00\x00\x80\x01" + _long(len(out)) + name
        out += b"PK\x03\x04" + what + name + data
    out += last + b"PK\x05\x06\x00\x00\x00\x00" + _short(len(all)) * 2 + _long(len(last)) + _long(len(out)) + b"\x00\x00"
    f, own = _open(file, "wb", ".npz")
    f.write(out)
    if own:
        f.close()
savez_compressed = savez
class NpzFile:
    def __init__(self, data):
        self._data, self._at = data, {}
        def two(i):
            return data[i] | data[i + 1] << 8
        def four(i):
            return two(i) | two(i + 2) << 16
        end = data.rfind(b"PK\x05\x06")
        if end < 0:
            raise ValueError("File is not a zip file")
        at = four(end + 16)
        for i in range(two(end + 10)):
            n = two(at + 28)
            name = data[at + 46:at + 46 + n].decode()
            head = four(at + 42)
            self._at[name[:-4] if name.endswith(".npy") else name] = (head + 30 + two(head + 26) + two(head + 28), two(at + 10), four(at + 20), four(at + 24))
            at += 46 + n + two(at + 30) + two(at + 32)
        self.files = list(self._at)
    def __getitem__(self, name):
        if name not in self._at:
            raise KeyError(name + " is not a file in the archive")
        at, how, packed, size = self._at[name]
        if how == 0:
            return _array(self._data[at:at + size])
        if how != 8:
            raise ValueError("this way of packing files is not known here")
        return _array(_arrays.unpacked(self._data[at:at + packed], 0, size))
    def __contains__(self, name):
        return name in self._at
    def __iter__(self):
        return iter(self.files)
    def __len__(self):
        return len(self.files)
    def keys(self):
        return self.files
    def items(self):
        return [(k, self[k]) for k in self.files]
    def values(self):
        return [self[k] for k in self.files]
    def get(self, name, default=None):
        return self[name] if name in self._at else default
    def close(self):
        pass
    def __enter__(self):
        return self
    def __exit__(self, *e):
        pass
def load(file, mmap_mode=None, allow_pickle=False, **more):
    f, own = _open(file, "rb")
    data = f.read()
    if own:
        f.close()
    if len(data) == 0:
        raise EOFError("No data left in file")
    return NpzFile(data) if data[:2] == b"PK" else _array(data).copy()
def fromfile(file, dtype=float, count=-1, sep="", offset=0):
    if hasattr(file, "read"):
        b = file.read()
    else:
        with open(file, "r" if sep else "rb") as f:
            b = f.read()
    if sep:
        return fromstring(b, dtype, count, sep)
    size = np.dtype(dtype).itemsize
    b = b[offset:]
    return np.frombuffer(b[:len(b) // size * size], dtype=dtype, count=count).copy()
def _tofile(a, file):
    if hasattr(file, "write"):
        file.write(a.tobytes())
    else:
        with open(file, "wb") as f:
            f.write(a.tobytes())
def loadtxt(fname, dtype=float, comments="#", delimiter=None, converters=None, skiprows=0, usecols=None, unpack=False, ndmin=0, encoding=None, max_rows=None):
    lines = fname if isinstance(fname, list) else None
    if lines is None:
        f, own = _open(fname, "r")
        lines = f.read().split("\n")
        if own:
            f.close()
    rows = []
    for line in lines[skiprows:]:
        line = line.split(comments)[0].strip() if comments else line.strip()
        if not line or (max_rows is not None and len(rows) >= max_rows):
            continue
        words = line.split(delimiter)
        if usecols is not None:
            words = [words[k] for k in _given(usecols)]
        if rows and len(words) != len(rows[0]):
            raise ValueError("the number of columns changed from %d to %d at row %d; use `usecols` to select a subset and avoid this error" % (len(rows[0]), len(words), len(rows) + 1))
        rows.append([float(converters[k](w)) if converters and k in converters else float(w) for k, w in enumerate(words)])
    r = np.array(rows, dtype=dtype)
    if ndmin < 2:
        r = np.squeeze(r)
        if r.ndim < ndmin:
            r = atleast_1d(r)
    return r.T if unpack else r
def genfromtxt(fname, dtype=float, comments="#", delimiter=None, skip_header=0, usecols=None, filling_values=np.nan, unpack=False, names=None, **more):
    f, own = _open(fname, "r")
    lines = f.read().split("\n")
    if own:
        f.close()
    rows = []
    for line in lines[skip_header + (1 if names is True else 0):]:
        line = line.split(comments)[0].strip()
        if line:
            row = []
            for w in line.split(delimiter):
                try:
                    row.append(float(w))
                except ValueError:
                    row.append(filling_values)
            rows.append(row if usecols is None else [row[k] for k in _given(usecols)])
    r = np.squeeze(np.array(rows, dtype=dtype))
    return r.T if unpack else r
def savetxt(fname, X, fmt="%.18e", delimiter=" ", newline="\n", header="", footer="", comments="# ", encoding=None):
    X = np.asarray(X)
    X = X.reshape(-1, 1) if X.ndim < 2 else X
    f, own = _open(fname, "w")
    if header:
        f.write(comments + header.replace("\n", "\n" + comments) + newline)
    for row in X.tolist():
        if isinstance(fmt, (list, tuple)):
            f.write(delimiter.join([one % x for one, x in _b.zip(fmt, row)]) + newline)
        elif fmt.count("%") == 1:
            f.write(delimiter.join([fmt % x for x in row]) + newline)
        else:
            f.write(fmt % tuple(row) + newline)
    if footer:
        f.write(comments + footer.replace("\n", "\n" + comments) + newline)
    if own:
        f.close()
)py", nullptr},
    {"numpy.linalg", kPi, R"py(
import numpy as np, _arrays
from collections import namedtuple
LinAlgError = _arrays.LinAlgError
def _square(a):
    a = np.asarray(a)
    if a.ndim < 2:
        raise LinAlgError("%d-dimensional array given. Array must be at least two-dimensional" % a.ndim)
    if a.shape[-1] != a.shape[-2]:
        raise LinAlgError("Last 2 dimensions of the array must be square")
    return a
def solve(a, b):
    return _arrays.solve(a, b)
def inv(a):
    a = _square(a)
    return _arrays.solve(a, np.broadcast_to(np.eye(a.shape[-1]), a.shape))
def det(a):
    return _arrays.det(_square(a))[2]
EigResult = namedtuple("EigResult", "eigenvalues eigenvectors")
EighResult = namedtuple("EighResult", "eigenvalues eigenvectors")
QRResult = namedtuple("QRResult", "Q R")
SlogdetResult = namedtuple("SlogdetResult", "sign logabsdet")
SVDResult = namedtuple("SVDResult", "U S Vh")
def slogdet(a):
    s, l, d = _arrays.det(_square(a))
    return SlogdetResult(s, l)
def eig(a):
    return EigResult(*_arrays.eig(_square(a)))
def eigvals(a):
    return _arrays.eig(_square(a))[0]
def _half(a, UPLO):
    a = _square(a)
    return np.swapaxes(np.conjugate(a), -1, -2) if UPLO in "Uu" else a
def eigh(a, UPLO="L"):
    return EighResult(*_arrays.eigh(_half(a, UPLO)))
def eigvalsh(a, UPLO="L"):
    return _arrays.eigh(_half(a, UPLO))[0]
def cholesky(a, upper=False):
    l = _arrays.cholesky(_square(a))
    return np.swapaxes(np.conjugate(l), -1, -2) if upper else l
def qr(a, mode="reduced"):
    q, r = _arrays.qr(a, mode == "complete")
    return r if mode == "r" else QRResult(q, r)
def svd(a, full_matrices=True, compute_uv=True, hermitian=False):
    u, s, v = _arrays.svd(a, full_matrices)
    return SVDResult(u, s, v) if compute_uv else s
def svdvals(x):
    return _arrays.svd(x, False)[1]
def norm(x, ord=None, axis=None, keepdims=False):
    x = np.asarray(x)
    if x.dtype.kind not in "fc":
        x = x.astype(float)
    if axis is None:
        if ord is None or (ord == 2 and x.ndim == 1) or (ord == "fro" and x.ndim == 2):
            flat = np.abs(x.ravel()) if x.dtype.kind == "c" else x.ravel()
            r = np.sqrt(np.dot(flat, flat))
            return np.asarray(r).reshape((1,) * x.ndim) if keepdims else r
        axis = tuple(range(x.ndim))
    axis = axis if isinstance(axis, tuple) else (axis,)
    a = np.abs(x)
    if len(axis) == 1:
        k = axis[0]
        if ord is None or ord == 2:
            return np.sqrt(np.sum(a * a, axis=k, keepdims=keepdims))
        if ord == np.inf:
            return np.max(a, axis=k, keepdims=keepdims)
        if ord == -np.inf:
            return np.min(a, axis=k, keepdims=keepdims)
        if ord == 0:
            return np.sum((a != 0).astype(x.dtype), axis=k, keepdims=keepdims)
        if ord == 1:
            return np.sum(a, axis=k, keepdims=keepdims)
        if isinstance(ord, str):
            raise ValueError("Invalid norm order '" + ord + "' for vectors")
        return np.sum(a ** ord, axis=k, keepdims=keepdims) ** (1.0 / ord)
    if len(axis) != 2:
        raise ValueError("Improper number of dimensions to norm.")
    p, q = axis[0] % x.ndim, axis[1] % x.ndim
    if ord is None or ord == "fro":
        r = np.sqrt(np.sum(a * a, axis=axis))
    elif ord in (1, -1):
        s = np.sum(a, axis=p)
        r = (np.max if ord == 1 else np.min)(s, axis=q - 1 if q > p else q)
    elif ord in (np.inf, -np.inf):
        s = np.sum(a, axis=q)
        r = (np.max if ord > 0 else np.min)(s, axis=p - 1 if p > q else p)
    elif ord in (2, -2, "nuc"):
        s = _arrays.svd(np.moveaxis(x, (p, q), (-2, -1)), False)[1]
        r = np.sum(s, axis=-1) if ord == "nuc" else np.max(s, axis=-1) if ord == 2 else np.min(s, axis=-1)
    else:
        raise ValueError("Invalid norm order for matrices.")
    return np.asarray(r).reshape([1 if k in (p, q) else n for k, n in enumerate(x.shape)]) if keepdims else r
def vector_norm(x, axis=None, keepdims=False, ord=2):
    x = np.asarray(x)
    return norm(x.ravel() if axis is None else x, ord, 0 if axis is None else axis, keepdims)
def matrix_norm(x, keepdims=False, ord="fro"):
    return norm(x, ord, (-2, -1), keepdims)
def cond(x, p=None):
    if p is None or p in (2, -2):
        s = svdvals(x)
        return s[..., 0] / s[..., -1] if p != -2 else s[..., -1] / s[..., 0]
    return norm(x, p, (-2, -1)) * norm(inv(x), p, (-2, -1))
def matrix_rank(A, tol=None, hermitian=False, rtol=None):
    A = np.asarray(A)
    if A.ndim < 2:
        return int(not np.all(A == 0))
    s = svdvals(A)
    if tol is None:
        tol = np.max(s, axis=-1, keepdims=True) * (max(A.shape[-2:]) * np.finfo(s.dtype).eps if rtol is None else rtol)
    return np.count_nonzero(s > tol, axis=-1)
def matrix_power(a, n):
    a = _square(a)
    if n < 0:
        a, n = inv(a), -n
    r = None
    if n == 0:
        return np.broadcast_to(np.eye(a.shape[-1], dtype=a.dtype), a.shape).copy()
    while n:
        if n & 1:
            r = a if r is None else np.matmul(r, a)
        n >>= 1
        a = np.matmul(a, a) if n else a
    return r
def pinv(a, rcond=None, hermitian=False, rtol=None):
    a = np.asarray(a)
    u, s, v = _arrays.svd(np.conjugate(a), False)
    least = (1e-15 if rcond is None and rtol is None else rcond if rtol is None else rtol) * np.max(s, axis=-1, keepdims=True)
    s = np.where(s > least, 1.0 / np.where(s > least, s, 1), 0).astype(s.dtype)
    return np.matmul(np.swapaxes(v, -1, -2), s[..., None] * np.swapaxes(u, -1, -2))
def lstsq(a, b, rcond=None):
    a, b = np.asarray(a), np.asarray(b)
    m, n = a.shape
    if m != b.shape[0]:
        raise LinAlgError("Incompatible dimensions")
    row = b.ndim == 1
    b = b.reshape(m, -1)
    u, s, v = _arrays.svd(a, False)
    if rcond is None:
        rcond = np.finfo(s.dtype).eps * max(m, n)
    keep = s > rcond * (s[0] if len(s) else 0)
    rank = int(np.count_nonzero(keep))
    x = np.matmul(np.conjugate(v[:rank]).T, np.matmul(np.conjugate(u[:, :rank]).T, b) / s[:rank, None])
    left = np.array([], dtype=x.dtype)
    if rank == n and m > n:
        d = np.abs(b - np.matmul(a, x))
        left = np.sum(d * d, axis=0)
    return (x[:, 0] if row else x), left, np.int32(rank), s
def multi_dot(arrays):
    r = np.asarray(arrays[0])
    for a in arrays[1:]:
        r = np.dot(r, a)
    return r
def cross(x1, x2, axis=-1):
    return np.cross(x1, x2)
def outer(x1, x2):
    return np.outer(x1, x2)
def matmul(x1, x2):
    return np.matmul(x1, x2)
def matrix_transpose(x):
    return np.swapaxes(x, -1, -2)
def trace(x, offset=0):
    return np.trace(x, offset, -2, -1)
def diagonal(x, offset=0):
    return np.diagonal(x, offset, -2, -1)
def tensordot(x1, x2, axes=2):
    return np.tensordot(x1, x2, axes)
def vecdot(x1, x2, axis=-1):
    return np.vecdot(x1, x2, axis)
)py", nullptr},
    {"numpy.fft", kPi, R"py(
import numpy as np, _arrays
def _scale(n, norm, back):
    if n < 1:
        raise ValueError("Invalid number of FFT data points (%d) specified." % n)
    if norm == "ortho":
        return 1.0 / float(np.sqrt(n))
    if norm not in (None, "backward", "forward"):
        raise ValueError('Invalid norm value ' + str(norm) + '; should be "backward", "ortho" or "forward".')
    return 1.0 / n if back == (norm != "forward") else 1.0
def _one(a, n, axis, norm, back, half=0):
    a = np.asarray(a)
    if n is None:
        n = a.shape[axis] if half != 2 else 2 * (a.shape[axis] - 1)
    return _arrays.fft(a, n, axis, 1 if back else -1, _scale(n, norm, back), half)
def fft(a, n=None, axis=-1, norm=None):
    return _one(a, n, axis, norm, False)
def ifft(a, n=None, axis=-1, norm=None):
    return _one(a, n, axis, norm, True)
def rfft(a, n=None, axis=-1, norm=None):
    return _one(a, n, axis, norm, False, 1)
def irfft(a, n=None, axis=-1, norm=None):
    return _one(a, n, axis, norm, True, 2)
def hfft(a, n=None, axis=-1, norm=None):
    a = np.conjugate(np.asarray(a))
    n = 2 * (a.shape[axis] - 1) if n is None else n
    return irfft(a, n, axis) * (n * _scale(n, norm, False))
def ihfft(a, n=None, axis=-1, norm=None):
    a = np.asarray(a)
    n = a.shape[axis] if n is None else n
    return np.conjugate(rfft(a, n, axis)) * _scale(n, norm, True)
def _many(a, s, axes, norm, f):
    a = np.asarray(a)
    axes = list(range(a.ndim)) if axes is None else list(axes)
    for k in reversed(range(len(axes))):
        a = f(a, None if s is None else s[k], axes[k], norm)
    return a
def fftn(a, s=None, axes=None, norm=None):
    return _many(a, s, axes, norm, fft)
def ifftn(a, s=None, axes=None, norm=None):
    return _many(a, s, axes, norm, ifft)
def fft2(a, s=None, axes=(-2, -1), norm=None):
    return _many(a, s, axes, norm, fft)
def ifft2(a, s=None, axes=(-2, -1), norm=None):
    return _many(a, s, axes, norm, ifft)
def rfftn(a, s=None, axes=None, norm=None):
    axes = list(range(np.asarray(a).ndim)) if axes is None else list(axes)
    return _many(rfft(a, None if s is None else s[-1], axes[-1], norm), None if s is None else s[:-1], axes[:-1], norm, fft)
def irfftn(a, s=None, axes=None, norm=None):
    axes = list(range(np.asarray(a).ndim)) if axes is None else list(axes)
    return irfft(_many(a, None if s is None else s[:-1], axes[:-1], norm, ifft), None if s is None else s[-1], axes[-1], norm)
def rfft2(a, s=None, axes=(-2, -1), norm=None):
    return rfftn(a, s, axes, norm)
def irfft2(a, s=None, axes=(-2, -1), norm=None):
    return irfftn(a, s, axes, norm)
def fftfreq(n, d=1.0):
    return np.concatenate((np.arange(0, (n - 1) // 2 + 1), np.arange(-(n // 2), 0))) * (1.0 / (n * d))
def rfftfreq(n, d=1.0):
    return np.arange(0, n // 2 + 1) * (1.0 / (n * d))
def _moved(x, axes, way):
    x = np.asarray(x)
    axes = range(x.ndim) if axes is None else [axes] if isinstance(axes, int) else axes
    for k in axes:
        n = x.shape[k] // 2
        x = np.roll(x, n if way > 0 else -n, k)
    return x
def fftshift(x, axes=None):
    return _moved(x, axes, 1)
def ifftshift(x, axes=None):
    return _moved(x, axes, -1)
)py", nullptr},
    {"numpy.random", kPi, R"py(
import numpy as np, _arrays, random as _random
def _words(seed):
    if seed is None:
        return [_random.getrandbits(32) for i in range(4)]
    if isinstance(seed, (int, np.integer)):
        seed = int(seed)
        if seed < 0:
            raise ValueError("expected non-negative integer")
        r = [seed & 0xFFFFFFFF]
        while seed >> 32:
            seed >>= 32
            r.append(seed & 0xFFFFFFFF)
        return r
    r = []
    for k in seed:
        r += _words(k)
    return r
def _many(shape):
    n = 1
    for k in (shape if isinstance(shape, (tuple, list)) else (shape,)):
        n *= int(k)
    return n
class _Base:
    def _draw(self, what, size, a=0, b=0, bits=64):
        return _arrays.draw(self._state, what, size, a, b, bits)
    def _bits(self, dtype):
        d = np.dtype(dtype)
        return 1 if d.kind == "b" else d.itemsize * 8
    def _spread(self, what, size, *with_):  # as many as the arrays among the parameters have
        if size is None:
            for x in with_:
                if isinstance(x, (np.ndarray, list, tuple)):
                    size = np.broadcast_arrays(*with_)[0].shape
                    break
        return self._draw(what, size)
    def uniform(self, low=0.0, high=1.0, size=None):
        r = self._spread(0, size, low, high)
        low = np.asarray(low) if isinstance(low, (list, tuple)) else low
        high = np.asarray(high) if isinstance(high, (list, tuple)) else high
        return _plain(low + (high - low) * r)
    def normal(self, loc=0.0, scale=1.0, size=None):
        if np.any(np.asarray(scale) < 0):
            raise ValueError("scale < 0")
        r = self._spread(1, size, loc, scale)
        loc = np.asarray(loc) if isinstance(loc, (list, tuple)) else loc
        scale = np.asarray(scale) if isinstance(scale, (list, tuple)) else scale
        return _plain(loc + scale * r)
    def exponential(self, scale=1.0, size=None):
        return _plain(scale * self._spread(3, size, scale))
    def standard_exponential(self, size=None):
        return _plain(self._draw(3, size))
    def lognormal(self, mean=0.0, sigma=1.0, size=None):
        return _plain(np.exp(self.normal(mean, sigma, size)))
    def poisson(self, lam=1.0, size=None):
        if isinstance(lam, (list, tuple, np.ndarray)):
            lam = np.asarray(lam)
            return np.array([int(self._draw(4, None, float(x))) for x in lam.ravel()]).reshape(lam.shape)
        return _plain(self._draw(4, size, float(lam)))
    def binomial(self, n, p, size=None):
        if not 0 <= p <= 1:
            raise ValueError("p < 0, p > 1 or p is NaN")
        r = self._draw(6, size, n, p)
        return int(r) if size is None else r
    def shuffle(self, x, axis=0):
        n = len(x) if axis == 0 else x.shape[axis]
        order = _arrays.shuffled(self._state, n, n, True)
        if isinstance(x, np.ndarray):
            x[...] = np.take(x, order, axis=axis)
        else:
            x[:] = [x[i] for i in order.tolist()]
    def permutation(self, x, axis=0):
        if isinstance(x, (int, np.integer)):
            return _arrays.shuffled(self._state, int(x), int(x), True)
        x = np.asarray(x)
        return np.take(x, _arrays.shuffled(self._state, x.shape[axis], x.shape[axis], True), axis=axis)
    def bytes(self, length):
        return self._draw(2, (length + 3) // 4, 0, 0xFFFFFFFF).astype(np.uint32).tobytes()[:length]
def _plain(x):
    return float(x) if isinstance(x, (np.floating, float)) else int(x) if isinstance(x, np.integer) else x
def _several(p, a):
    p = np.asarray(p, float)
    if p.ndim != 1:
        raise ValueError("'p' must be 1-dimensional")
    if p.size != a:
        raise ValueError("'a' and 'p' must have same size")
    if np.any(p < 0):
        raise ValueError("probabilities are not non-negative" if False else "Probabilities are not non-negative")
    if abs(float(np.sum(p)) - 1.0) > 1.5e-8:
        raise ValueError("probabilities do not sum to 1" if False else "Probabilities do not sum to 1")
    return p
class RandomState(_Base):
    def __init__(self, seed=None):
        self.seed(seed)
    def seed(self, seed=None):
        if isinstance(seed, (int, np.integer)) and not 0 <= seed < 4294967296:
            raise ValueError("Seed must be between 0 and 2**32 - 1")
        self._state = _arrays.seeded(False, _words(seed))
    def get_state(self):
        return bytes(self._state)
    def set_state(self, state):
        self._state = bytearray(state)
    def random_sample(self, size=None):
        return _plain(self._draw(0, size))
    random = ranf = sample = random_sample
    def rand(self, *shape):
        return _plain(self._draw(0, shape or None))
    def randn(self, *shape):
        return _plain(self._draw(1, shape or None))
    def standard_normal(self, size=None):
        return _plain(self._draw(1, size))
    def randint(self, low, high=None, size=None, dtype=int):
        low, high = (0, low) if high is None else (low, high)
        if isinstance(low, (list, np.ndarray)) or isinstance(high, (list, np.ndarray)):
            low, high = np.broadcast_arrays(low, high)
            return np.array([int(self._draw(2, None, int(a), int(b) - 1)) for a, b in zip(low.ravel(), high.ravel())], dtype=dtype).reshape(low.shape)
        if low >= high:
            raise ValueError("low >= high")
        r = self._draw(2, size, int(low), int(high) - 1, self._bits(dtype))
        return int(r) if size is None else r.astype(dtype)
    def random_integers(self, low, high=None, size=None):
        return self.randint(1 if high is None else low, (low if high is None else high) + 1, size)
    def choice(self, a, size=None, replace=True, p=None):
        n = int(a) if isinstance(a, (int, np.integer)) else len(a)
        if n <= 0 and (size is None or _many(size)):
            raise ValueError("'a' cannot be empty unless no samples are taken" if not isinstance(a, int) else "a must be greater than 0 unless no samples are taken")
        many = 1 if size is None else _many(size)
        if p is not None:
            p = _several(p, n)
        if replace:
            if p is None:
                i = self.randint(0, n, size)
            else:
                cdf = np.cumsum(p)
                cdf /= cdf[-1]
                i = np.searchsorted(cdf, self.random_sample(size), side="right")
        else:
            if many > n:
                raise ValueError("Cannot take a larger sample than population when 'replace=False'")
            if p is None:
                i = self.permutation(n)[:many]
            else:
                i = _found(self.random_sample, p, many)
            i = int(i[0]) if size is None else i.reshape(size)
        if isinstance(a, (int, np.integer)):
            return int(i) if size is None else i
        return a[i] if isinstance(a, np.ndarray) or size is None else np.asarray(a)[i] if not isinstance(a[0], str) else [a[k] for k in i.ravel().tolist()]
def _found(draw, p, many):
    if np.count_nonzero(p > 0) < many:
        raise ValueError("Fewer non-zero entries in p than size")
    p, found = p.copy(), np.zeros(0, int)
    while len(found) < many:
        x = np.atleast_1d(draw(many - len(found)))
        p[found] = 0
        cdf = np.cumsum(p)
        cdf /= cdf[-1]
        new = np.searchsorted(cdf, x, side="right")
        first = np.unique(new, return_index=True)[1]
        found = np.concatenate((found, new[np.sort(first)]))
    return found
class BitGenerator:
    pass
class PCG64(BitGenerator):
    def __init__(self, seed=None):
        self._state = _arrays.seeded(True, _words(seed))
class MT19937(BitGenerator):
    def __init__(self, seed=None):
        self._state = _arrays.seeded(False, _words(seed))
class Generator(_Base):
    def __init__(self, bit_generator):
        self.bit_generator, self._state = bit_generator, bit_generator._state
    def random(self, size=None, dtype=np.float64, out=None):
        r = self._draw(5 if np.dtype(dtype).itemsize == 4 else 0, size if out is None else out.shape)
        if out is not None:
            out[...] = r
            return out
        return _plain(r) if size is None else r.astype(dtype)
    def standard_normal(self, size=None, dtype=np.float64, out=None):
        r = self._draw(1, size if out is None else out.shape)
        if out is not None:
            out[...] = r
            return out
        return _plain(r) if size is None else r.astype(dtype)
    def integers(self, low, high=None, size=None, dtype=np.int64, endpoint=False):
        low, high = (0, low) if high is None else (low, high)
        if isinstance(low, (list, np.ndarray)) or isinstance(high, (list, np.ndarray)):
            low, high = np.broadcast_arrays(low, high)
            return np.array([int(self._draw(2, None, int(a), int(b) - (0 if endpoint else 1))) for a, b in zip(low.ravel(), high.ravel())], dtype=dtype).reshape(low.shape)
        if low > high or (low == high and not endpoint):
            raise ValueError("low > high" if endpoint else "low >= high")
        r = self._draw(2, size, int(low), int(high) - (0 if endpoint else 1), self._bits(dtype))
        return np.asarray(r).astype(dtype)[()] if size is None else r.astype(dtype)
    def choice(self, a, size=None, replace=True, p=None, axis=0, shuffle=True):
        n = int(a) if isinstance(a, (int, np.integer)) else np.asarray(a).shape[axis] if not isinstance(a, (list, tuple)) else len(a)
        many = 1 if size is None else _many(size)
        if n <= 0 and many:
            raise ValueError("a cannot be empty unless no samples are taken")
        if p is not None:
            p = _several(p, n)
        if replace:
            if p is None:
                i = self._draw(2, size, 0, n - 1)
            else:
                cdf = np.cumsum(p)
                cdf /= cdf[-1]
                i = np.searchsorted(cdf, self._draw(0, size), side="right")
        else:
            if many > n:
                raise ValueError("Cannot take a larger sample than population when replace is False")
            if p is not None:
                i = _found(lambda k: self._draw(0, k), p, many)
            elif n > 10000 and many > n // (50 if shuffle else 20):
                i = _arrays.shuffled(self._state, n, many)[n - many:]
            else:
                seen, i = set(), []
                for j in range(n - many, n):
                    v = int(self._draw(2, None, 0, j))
                    v = j if v in seen else v
                    seen.add(v)
                    i.append(v)
                i = np.array(i, dtype=np.int64)
                if shuffle:
                    i = i[_arrays.shuffled(self._state, many)]
            i = i[0] if size is None else i.reshape(size)
        if isinstance(a, (int, np.integer)):
            return i
        if isinstance(a, (list, tuple)) and a and isinstance(a[0], str):
            return a[int(i)] if size is None else [a[k] for k in i.ravel().tolist()]
        return np.take(np.asarray(a), i, axis=axis)
    def permuted(self, x, axis=None, out=None):
        x = np.asarray(x)
        if axis is None:
            return self.permutation(x.ravel()).reshape(x.shape)
        return np.apply_along_axis(self.permutation, axis, x)
def default_rng(seed=None):
    if isinstance(seed, Generator):
        return seed
    return Generator(seed if isinstance(seed, BitGenerator) else PCG64(seed))
_all = RandomState()
seed, rand, randn, randint, random_sample, random, ranf, sample = _all.seed, _all.rand, _all.randn, _all.randint, _all.random_sample, _all.random, _all.ranf, _all.sample
uniform, normal, standard_normal, exponential, poisson, binomial, choice, shuffle = _all.uniform, _all.normal, _all.standard_normal, _all.exponential, _all.poisson, _all.binomial, _all.choice, _all.shuffle
permutation, lognormal, random_integers, standard_exponential, get_state, set_state = _all.permutation, _all.lognormal, _all.random_integers, _all.standard_exponential, _all.get_state, _all.set_state
)py", nullptr},
    // ---- ulab, for MicroPython
    {"_ulab.numpy", kMicro, R"py(
from _ndboth import diff, roll, polyval, polyfit, convolve, cross, diag, trapz, median, logspace, delete, vectorize, _array, _bytes
from ulab import numpy as np
import ulab.numpy.linalg, ulab.numpy.fft, ulab.numpy.random
def size(a, axis=None):
    a = np.asarray(a)
    if axis is not None:
        return a.shape[axis]
    n = 1
    for k in a.shape:
        n *= k
    return n
def compress(condition, a, axis=None):
    return np.take(a, np.nonzero(np.asarray(condition))[0], axis=axis)
def ndinfo(a):
    print("class: ndarray")
    print("shape:", a.shape)
    print("strides:", a.strides)
    print("itemsize:", a.itemsize)
    print("data pointer: 0x20010000")
    print("type:", {0: "bool"}.get(a.dtype, chr(a.dtype) if isinstance(a.dtype, int) else a.dtype))
def save(file, a):
    with open(file, "wb") as f:
        f.write(_bytes(a))
def load(file):
    with open(file, "rb") as f:
        return _array(f.read())
def loadtxt(file, delimiter=None, comments="#", max_rows=-1, usecols=None, dtype=None, skiprows=0):
    rows = []
    with open(file) as f:
        for line in f.read().split("\n")[skiprows:]:
            line = line.split(comments)[0].strip()
            if line and (max_rows < 0 or len(rows) < max_rows):
                words = line.split(delimiter) if delimiter else line.split()
                rows.append([float(words[k]) for k in (range(len(words)) if usecols is None else [usecols] if isinstance(usecols, int) else usecols)])
    r = np.array(rows) if dtype is None else np.array(rows, dtype=dtype)
    return r if len(rows) > 1 and len(rows[0]) > 1 else r.reshape((-1,))
def savetxt(file, a, delimiter=" ", header="", footer="", comments="# "):
    with open(file, "w") as f:
        if header:
            f.write(comments + header + "\n")
        for row in a:
            f.write((delimiter.join([str(x) for x in row]) if hasattr(row, "shape") else str(row)) + "\n")
        if footer:
            f.write(comments + footer + "\n")
)py", nullptr},
    {"ulab.numpy.linalg", kMicro, R"py(
from ulab import numpy as np
import _arrays
def _square(a):
    if len(a.shape) != 2 or a.shape[0] != a.shape[1]:
        raise ValueError("input must be square matrix")
    return a
def inv(a):
    try:
        return _arrays.solve(_square(a), np.eye(a.shape[0]))
    except _arrays.LinAlgError:
        raise ValueError("input matrix is singular")
def det(a):
    return _arrays.det(_square(a))[2]
def eig(a):
    if not np.all(abs(_square(a) - a.T) < 1e-4 * np.max(abs(a))):
        raise ValueError("input matrix is asymmetric")
    return _arrays.eigh(a)
def cholesky(a):
    try:
        return _arrays.cholesky(_square(a))
    except _arrays.LinAlgError:
        raise ValueError("matrix is not positive definite")
def qr(m, mode="reduced"):
    return _arrays.qr(m, mode == "complete")
def norm(x, axis=None):
    x = np.asarray(x)
    return np.sqrt(np.sum(x * x)) if axis is None else np.sqrt(np.sum(x * x, axis=axis))
)py", nullptr},
    {"ulab.numpy.fft", kMicro, R"py(
from ulab import numpy as np
import _arrays
def _both(re, im, way):
    n = len(re)
    if n & (n - 1) or n == 0:
        raise ValueError("input array length must be power of 2")
    r = _arrays.fft(re, n, -1, way, 1.0 if way < 0 else 1.0 / n)
    if im is not None:
        s = _arrays.fft(im, n, -1, way, 1.0 if way < 0 else 1.0 / n)
        return np.real(r) - np.imag(s), np.imag(r) + np.real(s)
    return np.real(r), np.imag(r)
def fft(r, c=None):
    return _both(np.asarray(r), c, -1)
def ifft(r, c=None):
    return _both(np.asarray(r), c, 1)
)py", nullptr},
    {"ulab.numpy.random", kMicro, R"py(
from ulab import numpy as np
import _arrays
class Generator:
    def __init__(self, seed=0):
        self._state = _arrays.seeded(True, [seed & 0xFFFFFFFF])
    def _draw(self, what, size):
        r = _arrays.draw(self._state, what, size)
        return r if size is None else np.array(r, dtype=np.float)
    def random(self, size=None):
        return self._draw(0, size)
    def normal(self, loc=0.0, scale=1.0, size=None):
        return loc + scale * self._draw(1, size)
    def uniform(self, low=0.0, high=1.0, size=None):
        return low + (high - low) * self._draw(0, size)
)py", nullptr},
    {"ulab.utils", kMicro, R"py(
from ulab import numpy as np
def spectrogram(a, scratchpad=None, out=None, log=False):
    re, im = np.fft.fft(a)
    r = np.sqrt(re * re + im * im)
    r = np.log(r) if log else r
    if out is not None:
        out[:] = r
        return out
    return r
def _from(kind, size):
    def read(buffer, count=-1, offset=0, out=None, byteswap=False):
        a = np.frombuffer(buffer, dtype=kind, count=count, offset=offset)
        r = np.array(a, dtype=np.float)
        if out is not None:
            out[:] = r
            return out
        return r
    return read
from_uint16_buffer, from_int16_buffer = _from(np.uint16, 2), _from(np.int16, 2)
)py", nullptr},
    {"ulab.scipy.signal", kMicro, R"py(
from ulab import numpy as np
def sosfilt(sos, x, zi=None):
    x = [float(k) for k in x]
    state = [[0.0, 0.0] for s in sos] if zi is None else [[float(k) for k in z] for z in zi]
    for s, z in zip(sos, state):
        b0, b1, b2, a0, a1, a2 = [float(k) for k in s]
        for i in range(len(x)):
            y = b0 * x[i] + z[0]
            z[0] = b1 * x[i] - a1 * y + z[1]
            z[1] = b2 * x[i] - a2 * y
            x[i] = y
    return np.array(x) if zi is None else (np.array(x), np.array(state))
)py", nullptr},
    {"ulab.scipy", kMicro, "import ulab.scipy.signal\n", nullptr},
};

}  // namespace

const std::vector<Book>& numpyBooks() { return kBooks; }

}  // namespace ckt
