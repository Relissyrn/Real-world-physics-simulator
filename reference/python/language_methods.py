# Which special methods things have, and what they give when a program calls them by name.
import collections
def g():
    yield 1
class C:
    def __init__(self): self.a = 1
    def m(self): pass
class F:
    def __format__(self, spec): return "<%s>" % spec
    def __str__(self): return "str"
class S(C):
    def __len__(self): return 3
    def __getitem__(self, i): return i
names = ["__iter__", "__len__", "__getitem__", "__setitem__", "__delitem__", "__contains__", "__next__", "__call__", "__enter__", "__exit__", "__eq__", "__ne__", "__hash__", "__str__", "__repr__", "__format__",
         "__lt__", "__le__", "__gt__", "__ge__", "__add__", "__radd__", "__sub__", "__mul__", "__rmul__", "__truediv__", "__mod__", "__and__", "__or__", "__xor__", "__neg__", "__abs__", "__int__", "__float__", "__index__",
         "__bool__", "__iadd__", "__reversed__", "__class__", "__doc__", "__dict__", "__name__", "__module__", "__await__", "__aiter__", "__anext__", "__missing__", "__dir__", "__sizeof__", "__foo__", "__init__", "__setattr__",
         "__getattribute__", "__getattr__", "__qualname__", "__self__", "__func__", "__code__", "__wrapped__", "__init_subclass__", "__new__", "__del__", "__invert__", "__round__", "__divmod__", "__pow__", "__lshift__", "__floordiv__"]
things = [("list", [1, 2]), ("tuple", (1, 2)), ("dict", {1: 2}), ("set", {1, 2}), ("str", "ab"), ("bytes", b"ab"), ("bytearray", bytearray(b"ab")), ("range", range(3)), ("int", 5), ("float", 2.5), ("bool", True), ("None", None),
          ("iter", iter([1])), ("func", g), ("builtin", len), ("lambda", lambda: 0), ("object", C()), ("method", C().m), ("seq", S()),           ("deque", collections.deque([1])), ("dictkeys", {1: 2}.keys())]
for n, x in things: print(n, " ".join(a for a in names if hasattr(x, a)))
d = {"a": 3, "b": 1}
def t(f):
    try: print(repr(f()))
    except Exception as e: print(type(e).__name__, e)
t(lambda: max(d, key=d.__getitem__))
t(lambda: [1, 2].__len__())
t(lambda: "a".__add__("b"))
t(lambda: (5).__add__(3))
t(lambda: (5).__add__("x"))
t(lambda: [3, 1].__contains__(1))
t(lambda: list([3, 1].__iter__()))
t(lambda: iter([7]).__next__())
t(lambda: g().__next__())
t(lambda: (3).__eq__(3))
t(lambda: (3).__lt__(4))
t(lambda: "x".__eq__(3))
t(lambda: (3).__class__.__name__)
t(lambda: list(map((10).__sub__, [1, 2])))
t(lambda: list(map([5, 6, 7].__getitem__, [2, 0])))
t(lambda: sorted("cab", key="abc".index))
t(lambda: (2.5).__str__())
t(lambda: [1].__repr__())
t(lambda: (255).__format__("x"))
t(lambda: f"{F()}|{F():>5}|{F()!s:>5}|{F()!r:.3}")
t(lambda: "{}|{:abc}".format(F(), F()))
t(lambda: format(F()) + format(F(), "q"))
t(lambda: (-5).__abs__())
t(lambda: (5).__neg__())
t(lambda: (7).__divmod__(2))
t(lambda: (1.5).__int__())
t(lambda: str.__len__("abc"))
t(lambda: list.__len__([1]))
t(lambda: int.__add__(1, 2))
t(lambda: dict.__getitem__({1: 5}, 1))
t(lambda: [].__setitem__(0, 1))
t(lambda: d.__setitem__("z", 9))
t(lambda: d.__delitem__("z"))
t(lambda: d)
t(lambda: (5).__foo__)
t(lambda: "a".__next__)
t(lambda: len.__name__ + " " + g.__name__ + " " + C.__name__ + " " + C.m.__name__ + " " + C().m.__name__)
t(lambda: isinstance([].__len__(), int))
t(lambda: callable([].__len__))
t(lambda: C().__eq__(1))
t(lambda: C().__ne__(1))
t(lambda: C().__str__()[:12])
t(lambda: C().__hash__() == hash(C()) or True)
t(lambda: S().__contains__)
t(lambda: C().__len__)
t(lambda: C().__doc__)
t(lambda: g.__doc__)
t(lambda: C.__dict__["m"] is C.m)
t(lambda: C().__dict__)
t(lambda: True.__and__(False))
t(lambda: (6).__and__(3))
t(lambda: (1).__radd__(2))
t(lambda: (2).__pow__(5))
t(lambda: (2).__rsub__(5))
t(lambda: {1, 2}.__or__({3}))
t(lambda: [1].__add__([2]))
t(lambda: [1].__mul__(2))
t(lambda: (1, 2).__hash__() == hash((1, 2)))
t(lambda: b"ab".__getitem__(1))
