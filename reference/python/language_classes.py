# Class bodies with any statements in them, descriptors, __new__, and classes with several bases.
import sys
class A:
    if sys.version_info >= (3, 0):
        kind = "three"
        def only(self): return "only"
    else: kind = "two"
    table = {}
    for i in range(3): table[i] = i * i
    del i
    try: import nothing_there
    except ImportError: nothing_there = None
    class Meta:
        name = "inner"
        class Deeper: x = 1
    def __init__(self): self.meta = self.Meta()
    squares = [k * k for k in range(4)]
    def with_default(self, x=kind): return x
    with open(__file__) as fh: first = fh.readline().strip()
    del fh
    print("in the body", kind)
    a = b = 7
    (c, d) = 1, 2
    while c < 5: c += 1
    lam = lambda self, x: x + 1
print(A.kind, A().only(), A.table, A.nothing_there, A.Meta.name, A.Meta.Deeper.x, A().meta.name, A.squares, A().with_default(), A.first, A.a, A.b, A.c, A().lam(3), hasattr(A, "i"))
print(A.Meta.__qualname__, A.Meta.Deeper.__qualname__, A.Meta, A().meta.__class__.__name__)
print(sorted(k for k in vars(A) if k[0] != "_"))
class P:
    subs = []
    def __init_subclass__(cls, **k): super().__init_subclass__(**k); P.subs.append(cls.__name__)
class Q(P): pass
class R(Q): pass
print(P.subs)
class N:
    def __set_name__(self, owner, name): self.at = owner.__name__ + "." + name
    def __get__(self, o, t=None): return self if o is None else "%s of %s" % (self.at, type(o).__name__)
class U:
    x = N(); y = N()
print(U.x.at, U().y)
class Typed:
    def __init__(self, kind, start=None): self.kind, self.start = kind, start
    def __set_name__(self, owner, name): self.name = "_" + name
    def __get__(self, o, t): return self if o is None else getattr(o, self.name, self.start)
    def __set__(self, o, v):
        if not isinstance(v, self.kind): raise TypeError("%s must be %s, not %s" % (self.name[1:], self.kind.__name__, type(v).__name__))
        setattr(o, self.name, v)
    def __delete__(self, o): delattr(o, self.name)
class Pt:
    x = Typed(int, 0); y = Typed(int, 0)
    def __init__(self, x, y): self.x, self.y = x, y
p = Pt(1, 2); p.x = 5; print(p.x, p.y, p.__dict__); del p.x; print(p.x)
try: p.y = "a"
except TypeError as e: print(e)
class Single:
    _it = None
    def __new__(cls, *a):
        if cls._it is None: cls._it = super().__new__(cls); print("made")
        return cls._it
    def __init__(self, v): self.v = v
a, b = Single(1), Single(2); print(a is b, a.v)
class F:
    def __new__(cls, x): return "not an F" if x else object.__new__(cls)
    def __init__(self, x): print("init", x)
print(F(1), type(F(0)).__name__)
d = p.__dict__; d["new"] = 4; print(p.new, vars(p) is not None, sorted(vars(p)))
p.__dict__.update(q=1, r=2); print(p.q + p.r)

class A:
    def __init__(self, *a): print("A", a); self.a = 1
    def who(self): return "A"
    @property
    def p(self): return "pA"
    @classmethod
    def make(cls): return cls.__name__
class B(A):
    def __init__(self, *a): print("B"); super().__init__(*a)
    def who(self): return "B" + super().who()
    @classmethod
    def make(cls): return "B:" + super().make()
class C(A):
    def __init__(self, *a): print("C"); super().__init__(*a)
    def who(self): return "C" + super().who()
    @property
    def p(self): return "pC" + super().p
class D(B, C):
    def __init__(self, *a): print("D"); super(D, self).__init__(*a)
    def who(self): return "D" + super().who()
d = D(5)
print(d.who(), d.a, d.p, D.make(), isinstance(d, C), issubclass(D, B), issubclass(B, C))
try:
    class E(A, D): pass
except TypeError as e: print("TypeError:", e)
class Mix:
    def hello(self): return "hello from " + type(self).__name__ + str(self.n)
class N(Mix, dict if False else object):
    n = 3
print(N().hello())
class T1:
    def run(self): return ["T1"]
class M1:
    def run(self): return ["M1"] + super().run()
class M2:
    def run(self): return ["M2"] + super().run()
class X(M1, M2, T1): pass
print(X().run())
Y = type("Y", (M2, T1), {"z": 4}); print(Y().run(), Y.z)
class Err(ValueError, KeyError): pass
try: raise Err("both")
except KeyError as e: print("caught", type(e).__name__, isinstance(e, ValueError), e.args)
from abc import ABC, ABCMeta, abstractmethod
class Q(metaclass=ABCMeta):
    @abstractmethod
    def f(self): ...
class R(Q):
    def f(self): return "f"
print(R().f())
import threading
class W(threading.Thread):
    def __init__(self, n):
        super(W, self).__init__(daemon=True)
        self.n = n
    def run(self): print("thread", self.n)
w = W(7); w.start(); w.join()
