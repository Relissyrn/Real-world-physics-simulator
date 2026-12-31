# Sets that stay as they are, what dictionaries show of themselves, and the methods of bytes and numbers.
d, e = {"a": 1, "b": 2, "c": 3}, {"b": 5, "c": 3, "x": 0}
print(d.keys(), d.values(), d.items())
def t(f):
    try: print(repr(f()))
    except Exception as x: print(type(x).__name__, x)
t(lambda: sorted(d.keys() & e.keys())); t(lambda: sorted(d.keys() - e.keys())); t(lambda: sorted(d.keys() | e.keys())); t(lambda: sorted(d.keys() ^ e.keys()))
t(lambda: d.keys() == {"a", "b", "c"}); t(lambda: d.keys() >= {"a"}); t(lambda: "a" in d.keys()); t(lambda: ("a", 1) in d.items()); t(lambda: sorted(d.items() & e.items()))
t(lambda: d.keys()[0]); t(lambda: len(d.values())); t(lambda: d.keys() & ["a", "q"]); t(lambda: d.keys().isdisjoint({"q"})); t(lambda: type(d.keys()).__name__)
k = d.keys(); d["z"] = 9; t(lambda: list(k)); t(lambda: len(k))
t(lambda: list(reversed(d.keys()))); t(lambda: d.keys() + ["a"]); t(lambda: [*d.keys(), 1]); t(lambda: isinstance(d.keys(), list)); t(lambda: next(iter(d.items())))
def grow():
    for x in d: d[x + "1"] = 1
t(grow)
s = {1, 2}
def swell():
    for x in s: s.add(x + 10)
t(swell)

a = frozenset([1, 2, 3])
b = frozenset((3, 4))
print(a, type(a), len(a), 2 in a, frozenset(), set())
print(sorted(a | b), type(a | b).__name__, type(a & {3}).__name__, type({3} & a).__name__, sorted(a - b), sorted(a ^ b))
e = {a: "abc", b: "b"}
print(e[frozenset([3, 2, 1])], e.get(frozenset()), {frozenset([1]), frozenset([1])})
print(a == {1, 2, 3}, a == frozenset((1, 2, 3)), a < {1, 2, 3, 4}, a.issubset(range(9)), a.isdisjoint([7]))
print(isinstance(a, frozenset), isinstance(a, set), isinstance({1}, frozenset), isinstance(a, (set, frozenset)))
for what in ("add", "update", "pop"):
    try: getattr(a, what)
    except AttributeError as e: print(e)
c = a
c |= {9}
print(sorted(c), sorted(a), c.copy() is c, frozenset(a) is a)
try: hash({1})
except TypeError as e: print(e)
def again():
    raise
try:
    try: 1 / 0
    except ZeroDivisionError: again()
except ZeroDivisionError as e: print("again:", e)
def f(*args, **more): return args, more
print(f(1, k=2, *[3, 4]), f(k=1, *(5,), **{"z": 3}))
print(b"hello".translate(bytes.maketrans(b"el", b"ip")), bytes.maketrans(b"a", b"b")[97])
class P:
    def __init__(self, x): self.x = x
    def __reduce__(self): return P, (self.x,)
    def __getstate__(self): return self.x
print(P(3).__reduce__()[1])
from collections import ChainMap, UserDict, UserList
c = ChainMap({"a": 1}, {"a": 5, "b": 2})
print(c["a"], c["b"], len(c), sorted(c), "z" in c, c.get("z", 0), dict(c.items()), c)
c["b"] = 7
print(c.maps, c.parents["b"], c.new_child({"q": 1})["q"])
class D(UserDict):
    def __missing__(self, k): return k * 2
    def __setitem__(self, k, v): super().__setitem__(k, v + 1)
d = D({"a": 1}, b=2)
print(d, d["zz"], d.get("a"), d.pop("a"), d.setdefault("q", 5), dict(d))
l = UserList([3, 1, 2])
l.sort(); l.append(9); l += [4]
print(l, l[1:3], l + [1], len(l), l == [1, 2, 3, 9, 4], l * 2)
import numbers, operator, codecs
print(isinstance(True, numbers.Number), isinstance(2.5, numbers.Integral), operator.length_hint([1, 2]), codecs.encode("Hello", "rot13"), codecs.lookup("utf8").name)
m = __import__("math")
print(m.floor(2.5), __import__("os").path.basename("a/b"))

b = b"hello World\t-42 x"
print(b.capitalize(), b.title(), b.swapcase(), b.expandtabs(4), b.center(21, b"*"), b.ljust(20, b"."), b.rjust(20), b"-42".zfill(6), b"abc".center(6), b"abcd".center(7))
print(b.isalnum(), b"ab1".isalnum(), b"\xff".isascii(), b"".isascii(), b"ab".islower(), b"A1".isupper(), b" \n".isspace(), b"".isspace(), b"Ab Cd".istitle(), b"AB".istitle(), b"1a".islower())
t = bytes.maketrans(b"lo", b"01")
print(b.translate(t), b.translate(None, b"l"), bytearray(b"hello").translate(t, delete=b"h"), bytearray(b"abc").upper(), type(bytearray(b"a").title()).__name__)
print((3).real, (3).imag, (3).numerator, (3).denominator, (2.5).real, (2.5).imag, True.real, (5).conjugate(), (0.75).as_integer_ratio(), (10).as_integer_ratio(), (-2.0).as_integer_ratio(), (3.0).is_integer())
print((0.1).hex(), (-1.5).hex(), (0.0).hex(), (1e300).hex(), (5e-324).hex(), (1.0).hex(), float.fromhex("0x1.8p3"), float.fromhex("-0x.1"), float.fromhex(" 1.8p1 "), float.fromhex("ff"))
print(bytes.decode(b"abc"), bytes.hex(b"\x01\x02"), int.bit_length(255), tuple.index((1, 2, 3), 2), str.isascii("abc"), float.is_integer(2.0), bytes.join(b"-", [b"a", b"b"]), bytearray.decode(bytearray(b"xy")), str.zfill("7", 3))
print(list(map(bytes.decode, [b"a", b"b"])), sorted(["b", "A"], key=str.casefold), list(map(int.bit_length, [1, 2, 300])))
print("{a} and {b[0]:>4} {c.real}".format_map({"a": 1, "b": [2], "c": 7}))
class M:
    def __getitem__(self, k): return "<" + k + ">"
print("{x}{y}".format_map(M()))
s = {1, 2, 3}; s.symmetric_difference_update({3, 4}); print(sorted(s))
for f in (lambda: bytes.decode("a"), lambda: int.bit_length("a"), lambda: b"a".translate(b"abc"), lambda: b"a".center(5, b"ab"), lambda: "{z}".format_map({}), lambda: float.fromhex("zz"), lambda: float("nan").as_integer_ratio(), lambda: float("inf").as_integer_ratio()):
    try: print(f())
    except Exception as e: print(type(e).__name__)
