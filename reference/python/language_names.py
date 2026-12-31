# How functions and classes call themselves: texts, names, annotations, signatures.
words = """What this program says.

It has two lines."""
import inspect, sys
def f(a, b=2, *c, d, e=5, **g):
    """Adds
    things."""
    return a
class C:
    "A class."
    def m(self):
        'method'
    @property
    def p(self):
        """prop"""
        return 1
    @staticmethod
    def s(): "static"
    @classmethod
    def c(cls): "class"
def g(): pass
print(repr(words), __doc__); print(repr(f.__doc__)); print(repr(C.__doc__)); print(repr(C.m.__doc__)); print(repr(C().m.__doc__)); print(repr(C().__doc__)); print(repr(g.__doc__)); print(repr(C.s.__doc__), repr(C.c.__doc__))
print(__name__, f.__name__, C.__name__, C.m.__qualname__, C().m.__name__, f.__module__, C.__module__, f.__defaults__, f.__kwdefaults__)
print(C.__dict__["p"].__doc__, C().m.__self__.__class__.__name__, C().m.__func__ is C.m)
import functools
@functools.wraps(f)
def h(*a): return f(*a, d=1)
print(h.__name__, repr(h.__doc__), h.__wrapped__ is f)
print(inspect.getdoc(f))
print(f.__code__.co_argcount, f.__code__.co_varnames[:4], f.__code__.co_name)
f.mine = 5
print(f.mine, f.__dict__)
print(vars(C())) ; print(sorted(k for k in vars(C) if k[:1] != "_"))
print(C.__bases__, C.__mro__ == (C, object))
print(sys.modules["__main__"].__name__, sys.modules[__name__].f is f)
print(callable(f), callable(C), callable(5))
def outer():
    def inner(): pass
    return inner
print(outer().__qualname__, outer.__qualname__)
help_ = f.__doc__.strip().splitlines(); print(help_)
print(f.__annotations__)
def an(a: int, b: "str" = "x") -> float: ...
print(an.__annotations__)
class K:
    x: int = 5
    y: str
print(K.__annotations__)
print(type(f).__name__, type(C.m).__name__, type(C().m).__name__, type(len).__name__, type(C).__name__, type(sys).__name__, type(None).__name__, type(...).__name__, type(NotImplemented).__name__)

import typing, functools, dataclasses
from typing import Optional, List, Dict
def f(a: int, b: "str" = "x", *c: float, d: bool = True, **e) -> List[int]: ...
print(sorted(f.__annotations__), f.__annotations__["a"], f.__annotations__["b"], f.__annotations__["c"])
print(inspect.signature(f).parameters["b"], "|", inspect.signature(f).parameters["a"].annotation, inspect.signature(f).return_annotation is inspect.Signature.empty)
def g(a: int, b: str = "x", *c, d: bool = True) -> float: ...
print(inspect.signature(g)); print(inspect.getfullargspec(g)); print(typing.get_type_hints(g))
def h(a, b=1): ...
print(h.__annotations__, inspect.signature(h))
class K:
    x: int = 5
    y: str
    z: "K"
print(K.__annotations__["x"], list(K.__annotations__), typing.get_type_hints(K)["z"] is K)
class L(K): w: float = 1.0
print(L.__annotations__, list(typing.get_type_hints(L)))
@dataclasses.dataclass
class P:
    n: int
    s: str = "q"
    l: list = dataclasses.field(default_factory=list)
print([(x.name, x.type) for x in dataclasses.fields(P)], P(3), P.__annotations__["n"](7.9))
@functools.singledispatch
def show(x): return "any %r" % x
@show.register
def _(x: int): return "int %d" % x
@show.register(list)
def _(x): return "list %d" % len(x)
@show.register
def _(x: str) -> str: return "str " + x
print(show(5), show("a"), show([1, 2]), show(2.5), show(True))
@functools.wraps(g)
def gg(*a, **k): return g(*a, **k)
print(inspect.signature(gg), gg.__annotations__ == g.__annotations__, gg.__wrapped__ is g)
class M:
    def m(self, v: int, *, k: "int | None" = None) -> "M": return self
    @property
    def p(self) -> int: return 1
    @staticmethod
    def s(q: bytes): ...
print(inspect.signature(M.m), inspect.signature(M().m), M().m.__annotations__["v"], inspect.signature(M.s))
g.__annotations__["b"] = bytes; print(inspect.signature(g), g.__dict__)
class NT(typing.NamedTuple):
    a: int
    b: str = "d"
n = NT(1); print(n, n._fields, NT._field_defaults, n._replace(a=5), n == (1, "d"), n._asdict())
def outer():
    class In:
        def me(self): ...
    def inner(): ...
    return In, inner
I, i = outer(); print(I.__qualname__, I.me.__qualname__, i.__qualname__, i.__name__, repr(i)[:32], repr(I()).split(" at ")[0], repr(I))
try: i(1)
except TypeError as e: print(e)
try: I().me(1)
except TypeError as e: print(e)
