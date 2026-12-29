# Methods that Python calls in the middle of something may wait: time passes, and nothing happens twice.
import time, threading
ev = threading.Event()
class S:
    n = 0
    def _r(self):
        ev.wait(0.01); self.n += 1; return self.n
    def __getitem__(self, i): return self._r() + i
    def __setitem__(self, i, v): self._r(); self.v = v
    def __delitem__(self, i): self._r()
    def __str__(self): return "S%d" % self._r()
    def __repr__(self): return "R%d" % self._r()
    def __float__(self): return float(self._r())
    def __int__(self): return self._r()
    def __bool__(self): return self._r() > 0
    def __call__(self, x): return self._r() * x
    def __contains__(self, x): return self._r() > x
    def __eq__(self, x): return self._r() == x
    def __lt__(self, x): return self._r() < x
    def __add__(self, x): return self._r() + x
    def __radd__(self, x): return self._r() + x
    def __iadd__(self, x): self._r(); return self
    def __format__(self, how): return "F%d%s" % (self._r(), how)
    def __neg__(self): return -self._r()
    def __getattr__(self, name):
        if name[0] == "_": raise AttributeError(name)
        return (name, self._r())
    @property
    def temp(self): return self._r()
    @temp.setter
    def temp(self, v): self._r()
    def __enter__(self): self._r(); return self
    def __exit__(self, *a): self._r()
    def __iter__(self): return self
    def __next__(self):
        if self._r() > 40: raise StopIteration
        return self.n
class L(S):
    def __len__(self): return self._r()
def key(x):
    ev.wait(0.01); return x
def t(name, fn):
    try: print(name, fn())
    except Exception as e: print(name, "->", type(e).__name__, e)
def use():
    with S() as s: return s.n
def put(): s = S(); s[1] = 2; return s.n
def drop(): s = S(); del s[1]; return s.n
def plus(): s = S(); s += 1; return s.n
def prop(): s = S(); s.temp = 3; return s.temp
t("getitem", lambda: S()[3]); t("setitem", put); t("delitem", drop); t("str", lambda: str(S())); t("repr", lambda: repr(S())); t("float", lambda: float(S())); t("int", lambda: int(S()))
t("len", lambda: len(L())); t("bool", lambda: bool(S())); t("if", lambda: 1 if S() else 2); t("call", lambda: S()(5)); t("in", lambda: 0 in S()); t("eq", lambda: S() == 1); t("lt", lambda: S() < 5)
t("add", lambda: S() + 1); t("radd", lambda: 1 + S()); t("iadd", plus); t("format", lambda: "{:x}".format(S())); t("fstring", lambda: f"{S():y}{S()}{S()!r}"); t("percent", lambda: "%s %d" % (S(), 4)); t("neg", lambda: -S())
t("getattr", lambda: S().color); t("prop", prop); t("with", use); t("for", lambda: len([x for x in S()])); t("next", lambda: next(S())); t("next2", lambda: next(S(), 5)); t("list", lambda: len(list(S())))
t("print", lambda: print(S(), S())); t("sorted", lambda: sorted([3, 1, 2], key=lambda x: (ev.wait(0.01), x)[1])); t("map", lambda: list(map(lambda x: (ev.wait(0.01), x)[1], [1, 2])))
t("max", lambda: max([1, 2], key=lambda x: (ev.wait(0.01), x)[1])); t("sum", lambda: sum(S())); t("tuple", lambda: tuple(S())[:2]); t("join", lambda: ",".join(str(x) for x in S())[:5]); t("not", lambda: not S())
t("hasattr", lambda: [hasattr(x, "__iter__") for x in ([], (), {}, "", set(), range(3), b"", 5, None, iter([]), (i for i in []))])
t("hasattr2", lambda: [[hasattr(x, n) for n in ("__len__", "__getitem__", "__next__", "__call__", "__contains__", "__enter__")] for x in ([], {}, "", 5, len, iter([]))])
class A:
    def __init__(self): ev.wait(0.01); self.x = 1
t("init", lambda: A().x)
t("mapf", lambda: list(map(key, [1, 2]))); t("filter", lambda: list(filter(key, [0, 1, 2]))); t("zip", lambda: list(zip(map(key, [1, 2]), S()))); t("enumerate", lambda: list(enumerate(map(key, [4, 5]))))
t("any", lambda: any(map(key, [0, 0, 3]))); t("sortm", lambda: (lambda l: (l.sort(key=key), l)[1])([3, 1, 2])); t("dictc", lambda: {i: key(i) for i in range(3)}); t("genx", lambda: sum(key(i) for i in range(4)))
t("min", lambda: min(S(), 5)); t("round", lambda: round(float(S()), 1)); t("strjoin", lambda: "-".join(map(str, [S(), S()]))); t("extend", lambda: (lambda l: (l.extend(map(key, [1, 2])), l)[1])([0]))
t("unpack", lambda: [*map(key, [1, 2])]); t("star", lambda: print(*map(key, [1, 2]))); t("dict", lambda: dict(a=S()["a"] if False else S()[1])); t("setattr", lambda: [getattr(S(), "temp"), getattr(S(), "color")])
def gen():
    for i in range(3):
        ev.wait(0.01); yield i
t("gen", lambda: [list(gen()), sorted(gen()), max(gen()), tuple(gen()), set(gen()), ",".join(str(i) for i in gen()), list(zip(gen(), gen())), list(map(str, gen())), dict(zip(gen(), gen())), next(gen()), 1 in gen()])
t("gen2", lambda: [list(enumerate(gen())), list(reversed(list(gen()))), sum(map(key, gen())), [x for x in map(key, gen())], bytes(gen()), all(gen()), any(gen())])
import functools
t("reduce", lambda: functools.reduce(lambda a, b: key(a) + b, [1, 2, 3])); t("partial", lambda: functools.partial(key, 3)())
import re
t("sub", lambda: re.sub("a", lambda m: str(key(5)), "banana"))

# These have so many names of their own that the machine has to make room while it calls them.
class Deep:
    def __init__(self, n): self.n = n
    def __iter__(self): return self
    def __next__(self):
        a1 = a2 = a3 = a4 = a5 = a6 = a7 = a8 = a9 = b1 = b2 = b3 = b4 = b5 = b6 = b7 = b8 = b9 = c1 = c2 = c3 = c4 = c5 = c6 = c7 = c8 = c9 = 1
        d1 = d2 = d3 = d4 = d5 = d6 = d7 = d8 = d9 = e1 = e2 = e3 = e4 = e5 = e6 = e7 = e8 = e9 = f1 = f2 = f3 = f4 = f5 = f6 = f7 = f8 = f9 = 2
        self.n -= 1
        if self.n < 0: raise StopIteration
        return self.deep(self.n, 6)
    def deep(self, x, k):
        a1 = a2 = a3 = a4 = a5 = a6 = a7 = a8 = a9 = b1 = b2 = b3 = b4 = b5 = b6 = b7 = b8 = b9 = c1 = c2 = c3 = c4 = c5 = c6 = c7 = c8 = c9 = [k]
        return x if k == 0 else self.deep(x, k - 1)
    def __str__(self): return "S%d" % self.deep(self.n, 8)
print(list(zip(Deep(3), Deep(4), "abc", [1.5, 2.5, 3.5])))
print(list(map(sum, [(i for i in range(3)), (i for i in range(4))])))
print(sorted([(i for i in range(3)), (i for i in range(2))], key=max) != 5)
print(Deep(1), Deep(2), "x", Deep(3), sep=", ")
print("%s %s %s" % (Deep(1), Deep(2), "end"), "{} {} {}".format(Deep(3), "mid", Deep(4)))
print(max(Deep(4), key=lambda x: Deep(1).deep(-x, 12)), min([Deep(1).n, 5]))
