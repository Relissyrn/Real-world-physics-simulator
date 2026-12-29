# Operators, comparisons, conversions and copies that a program's own classes answer.
import functools, copy, operator
def t(f, *a):
    try: print(f.__name__ if a else "-", repr(f(*a)))
    except Exception as e: print(f.__name__ if a else "-", type(e).__name__, e)
class V:
    def __init__(self, x): self.x = x
    def __eq__(self, o): return self.x == o.x if isinstance(o, V) else NotImplemented
    def __lt__(self, o): return self.x < o.x if isinstance(o, V) else NotImplemented
    def __add__(self, o):
        if isinstance(o, V): return V(self.x + o.x)
        if isinstance(o, (int, float)): return V(self.x + o)
        return NotImplemented
    __radd__ = __add__
    def __mul__(self, k): return V(self.x * k) if isinstance(k, (int, float)) else NotImplemented
    def __rmul__(self, k): return self * k
    def __hash__(self): return hash(self.x)
    def __repr__(self): return "V(%r)" % self.x
class W:
    def __radd__(self, o): return "radd"
    def __gt__(self, o): return "gt"
    def __eq__(self, o): return "eq"
    def __rmatmul__(self, o): return "rmatmul"
    def __rsub__(self, o): return "rsub"
    def __ror__(self, o): return "ror"
    def __rtruediv__(self, o): return "rdiv"
t(lambda: V(1) == V(1)); t(lambda: V(1) == 1); t(lambda: V(1) != 1); t(lambda: V(1) != V(1)); t(lambda: V(1) < V(2)); t(lambda: V(1) > V(2)); t(lambda: V(1) < 3); t(lambda: V(1) <= V(2))
t(lambda: V(1) + V(2)); t(lambda: V(1) + 2); t(lambda: 2 + V(1)); t(lambda: V(1) + "x"); t(lambda: "x" + V(1)); t(lambda: V(1) + W()); t(lambda: V(3) * 2); t(lambda: 2 * V(3)); t(lambda: V(1) * V(2)); t(lambda: [1] * V(2))
t(lambda: V(1) < W()); t(lambda: V(1) == W()); t(lambda: 5 == W()); t(lambda: 5 < W()); t(lambda: V(1) @ W()); t(lambda: 5 - W()); t(lambda: {1} | W()); t(lambda: 1.5 / W()); t(lambda: [1] + W())
t(lambda: sum([V(1), V(2)], V(0))); t(lambda: sum([V(1), V(2)])); t(lambda: sorted([V(3), V(1)])); t(lambda: max(V(3), V(1))); t(lambda: {V(1): 2}[V(1)]); t(lambda: len({V(1), V(1), V(2)})); t(lambda: V(1) in [V(2), V(1)]); t(lambda: [V(2), V(1)].index(V(1)))
t(lambda: NotImplemented); t(lambda: bool(V(0))); t(lambda: V(1) is V(1)); t(lambda: V(2) == V(2) and 5)
@functools.total_ordering
class T:
    def __init__(self, x): self.x = x
    def __eq__(self, o): return self.x == o.x
    def __lt__(self, o): return self.x < o.x
t(lambda: [T(1) <= T(2), T(1) >= T(2), T(1) > T(2), T(2) >= T(2), T(1) != T(2)])
class G:
    def __getitem__(self, i):
        if i > 3: raise IndexError("no")
        return i * i
t(lambda: list(G())); t(lambda: 4 in G()); t(lambda: 5 in G()); t(lambda: [x for x in G()]); t(lambda: list(reversed("ab"))); t(lambda: dict(zip(G(), "abcd")))
class D:
    def __get__(self, o, t): return ("get", o is None, t.__name__)
    def __set__(self, o, v): o.__dict__["kept"] = v
class E:
    d = D()
t(lambda: E.d); t(lambda: E().d)
class A:
    def __getattr__(self, n):
        if n.startswith("x"): return n
        raise AttributeError(n)
    def __delattr__(self, n): print("del", n)
    def __setattr__(self, n, v): object.__setattr__(self, n, v * 2)
def da():
    a = A(); a.q = 4; del a.q; return a.q, a.xyz, hasattr(a, "xx"), hasattr(a, "yy"), getattr(a, "yy", 7)
t(da)
class I:
    def __index__(self): return 2
    def __int__(self): return 7
    def __float__(self): return 1.5
    def __round__(self, n=None): return ("round", n)
    def __trunc__(self): return 3
    def __abs__(self): return "abs"
    def __divmod__(self, o): return "divmod"
    def __pow__(self, o, m=None): return "pow"
    def __bytes__(self): return b"bytes"
    def __len__(self): return 9
    def __bool__(self): return False
t(lambda: [10, 11, 12][I()]); t(lambda: list(range(I()))); t(lambda: int(I())); t(lambda: float(I())); t(lambda: round(I(), 2)); t(lambda: round(I())); t(lambda: abs(I())); t(lambda: divmod(I(), 2)); t(lambda: I() ** 2); t(lambda: pow(I(), 2)); t(lambda: bytes(I())); t(lambda: len(I())); t(lambda: bool(I()))
t(lambda: "%d %s" % (I(), "x")); t(lambda: hex(I())); t(lambda: [1, 2, 3][:I()]); t(lambda: "ab" * I()); t(lambda: operator.index(I()))
class Cp:
    def __copy__(self): return "copied"
    def __deepcopy__(self, memo): return "deep"
t(lambda: copy.copy(Cp())); t(lambda: copy.deepcopy([Cp()]))
class Sl:
    __slots__ = ("a", "b")
    def __init__(self): self.a = 1
def sl():
    s = Sl(); s.b = 2
    try: s.c = 3
    except AttributeError as e: return "refused"
    return "taken"
t(sl)
class CG:
    def __class_getitem__(cls, k): return (cls.__name__, k)
t(lambda: CG[5])
class Er(Exception):
    def __init__(self, a, b): super().__init__(a, b); self.b = b
    def __str__(self): return "Er: " + super().__str__()
t(lambda: str(Er(1, 2))); t(lambda: repr(Er(1, 2))); t(lambda: Er(1, 2).args)
class Er2(ValueError):
    def __str__(self): return "[" + super().__str__() + "]"
def er():
    raise Er2("what")
t(er)
class O:
    def __repr__(self): return "<O " + str(super().__repr__().startswith("<")) + ">"
    def __eq__(self, o): return super().__eq__(o) is NotImplemented
    def __hash__(self): return super().__hash__()
t(lambda: O()); t(lambda: O() == O()); t(lambda: hash(O()) != 0)
class Ctx:
    def __enter__(self): return self
    def __exit__(self, *a): return a[0] is KeyError
def cx():
    with Ctx() as c: raise KeyError("x")
    return "swallowed"
t(cx)
class Cm:
    n = 0
    def __iadd__(self, o): self.n += o; return self
    def __ilshift__(self, o): self.n = -o; return self
    def __isub__(self, o): return NotImplemented
    def __sub__(self, o): return "sub"
def cm():
    a = Cm(); a += 3; b = a.n; a <<= 5; c = a.n; a -= 1; return b, c, a
t(cm)
t(lambda: (3).__class__ is int, ) ; t(lambda: "a".__class__ == str); t(lambda: type(V(1)) is V); t(lambda: V(1).__class__ is V); t(lambda: type(V(1)).__name__); t(lambda: V.__name__ + V.__module__ + V.__qualname__)
t(lambda: isinstance(NotImplemented, object)); t(lambda: operator.add(V(1), 2)); t(lambda: operator.lt(V(1), V(2))); t(lambda: functools.reduce(operator.add, [V(1), V(2)]))
t(lambda: [].__class__([1])); t(lambda: V(1).__class__(5)); t(lambda: type(5)("7")); t(lambda: (lambda: 1).__name__)
