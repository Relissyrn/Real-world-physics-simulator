# functools, contextlib, abc and collections.abc, and some small modules.
import functools, collections, contextlib, itertools, operator, abc, collections.abc, colorsys, keyword, shlex, getopt, codecs, calendar, numbers
def t(f):
    try: print(repr(f()))
    except Exception as x: print(type(x).__name__, x)

# functools
class C:
    n = 0
    @functools.cached_property
    def big(self): C.n += 1; return C.n
    @functools.lru_cache(maxsize=2)
    def sq(self, x): C.n += 10; return x * x
    @functools.singledispatchmethod
    def on(self, x): return "any"
    @on.register(int)
    def _(self, x): return "int"
    def base(self, a, b): return (a, b)
    pm = functools.partialmethod(base, 1)
c = C(); t(lambda: (c.big, c.big, C.n, c.__dict__)); t(lambda: (c.sq(3), c.sq(3), c.sq(4), c.sq(5), c.sq(3), C.n)); t(lambda: (c.on(1), c.on("a"), c.pm(2)))
t(lambda: C.sq.cache_info()); p = functools.partial(int, base=2); t(lambda: (p("101"), p.func is int, p.keywords, p.args)); t(lambda: functools.reduce(operator.add, [1, 2, 3], 10)); t(lambda: repr(functools.partial(f1, 1, k=2)).split(" at ")[0])
def f1(*a, **k): return a, k
t(lambda: functools.cmp_to_key(lambda a, b: b - a)(3) < functools.cmp_to_key(lambda a, b: b - a)(2)); t(lambda: sorted([3, 1, 2], key=functools.cmp_to_key(lambda a, b: b - a)))
t(lambda: functools.reduce(operator.add, []))

# contextlib
@contextlib.contextmanager
def cm(x):
    print("in", x)
    try: yield x * 2
    except ValueError as e: print("caught", e)
    finally: print("out")
def c1():
    with cm(2) as a, cm(a): raise ValueError("v")
t(c1)
@cm(5)
def deco(): return "deco"
t(deco)
def c2():
    with contextlib.suppress(KeyError, ZeroDivisionError): {}["x"]
    class Q:
        def close(self): print("closed")
    with contextlib.closing(Q()) as q: pass
    with contextlib.nullcontext(7) as n: print(n)
    with contextlib.ExitStack() as st:
        st.enter_context(cm(8)); st.callback(print, "called", end="!\n"); st.push(lambda *a: print("exit", a[0]))
t(c2)
def c3():
    with contextlib.redirect_stdout(__import__("io").StringIO()) as s: print("hidden")
    return s.getvalue()
t(c3)

# abc
class A(abc.ABC):
    @abc.abstractmethod
    def a(self): ...
    @property
    @abc.abstractmethod
    def b(self): ...
class B(A):
    def a(self): return 1
t(lambda: A()); t(lambda: B()); t(lambda: sorted(B.__abstractmethods__))
class D(B): b = 3
t(lambda: D().a()); t(lambda: issubclass(D, A)); t(lambda: isinstance(D(), A))
class Seq(collections.abc.Sequence):
    def __init__(self, x): self.x = x
    def __len__(self): return len(self.x)
    def __getitem__(self, i): return self.x[i]
s = Seq([3, 1, 2]); t(lambda: (list(s), 1 in s, s.index(2), s.count(3), list(reversed(s))))
class MM(collections.abc.MutableMapping):
    def __init__(self): self.d = {}
    def __getitem__(self, k): return self.d[k]
    def __setitem__(self, k, v): self.d[k] = v
    def __delitem__(self, k): del self.d[k]
    def __iter__(self): return iter(self.d)
    def __len__(self): return len(self.d)
m = MM(); m["a"] = 1; m.update(b=2, c=3); t(lambda: (dict(m), m.get("z", 9), m.pop("a"), list(m.items()), "b" in m, m.setdefault("q", 5), m == {"b": 2, "c": 3, "q": 5}, len(m))); t(lambda: m.popitem()); t(lambda: sorted(m.keys() & {"b", "x"}))
t(lambda: [isinstance(x, collections.abc.Iterable) for x in ([], "a", 5, {}, iter([]), s, range(3))]); t(lambda: [isinstance(x, collections.abc.Hashable) for x in ([], "a", 5, {}, (), s)]); t(lambda: [isinstance(x, collections.abc.Mapping) for x in ([], {}, m)]); t(lambda: [isinstance(x, collections.abc.Sequence) for x in ([], {}, "a", (), s, range(2), {1})]); t(lambda: [isinstance(x, collections.abc.Callable) for x in (len, t, C, 5)]); t(lambda: [isinstance(x, numbers.Number) for x in (1, 2.5, 1j, "a", True)])
class MS(collections.abc.MutableSet):
    def __init__(self, i=()): self.s = list(dict.fromkeys(i))
    def __contains__(self, x): return x in self.s
    def __iter__(self): return iter(self.s)
    def __len__(self): return len(self.s)
    def add(self, x): self.s.append(x) if x not in self.s else None
    def discard(self, x): self.s.remove(x) if x in self.s else None
a, b = MS([1, 2, 3]), MS([2, 3, 4]); t(lambda: (sorted(a & b), sorted(a | b), sorted(a - b), sorted(a ^ b), a <= b, a == MS([3, 2, 1]), a.isdisjoint(MS([9])))); t(lambda: (a.remove(1), sorted(a))); t(lambda: a.remove(77))

# little ones
t(lambda: colorsys.rgb_to_hsv(0.2, 0.4, 0.4)); t(lambda: colorsys.hsv_to_rgb(0.5, 0.5, 0.4)); t(lambda: colorsys.rgb_to_hls(0.2, 0.4, 0.4)); t(lambda: colorsys.hls_to_rgb(0.5, 0.3, 1 / 3)); t(lambda: keyword.iskeyword("for")); t(lambda: keyword.iskeyword("four"))
t(lambda: shlex.split("a 'b c' \"d \\\" e\" f\\ g # h")); t(lambda: shlex.quote("a b'c")); t(lambda: shlex.join(["a", "b c"])); t(lambda: shlex.split("a 'b"))
t(lambda: getopt.getopt(["-a", "-b", "5", "--long=7", "--flag", "x", "y"], "ab:", ["long=", "flag"])); t(lambda: getopt.getopt(["-z"], "ab:")); t(lambda: getopt.gnu_getopt(["x", "-a", "y"], "ab:"))
t(lambda: codecs.encode("hello", "rot13")); t(lambda: codecs.decode(b"68656c6c6f", "hex")); t(lambda: codecs.lookup("utf8").name); t(lambda: codecs.BOM_UTF8)
t(lambda: calendar.monthrange(2028, 2)); t(lambda: calendar.isleap(2100)); t(lambda: calendar.month_name[3]); t(lambda: calendar.day_abbr[0]); print(calendar.month(2026, 2)); t(lambda: calendar.timegm((2026, 1, 1, 0, 0, 0))); t(lambda: calendar.weekday(2026, 12, 27)); t(lambda: calendar.monthcalendar(2026, 2)[0])
t(lambda: operator.itemgetter(1, 2)([5, 6, 7])); t(lambda: operator.attrgetter("a.b")(type("X", (), {"a": type("Y", (), {"b": 4})}))); t(lambda: operator.methodcaller("split", ",")("a,b")); t(lambda: operator.indexOf([4, 5], 5)); t(lambda: operator.length_hint([1, 2])); t(lambda: operator.concat([1], [2]))
