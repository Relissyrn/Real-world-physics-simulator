# Generators and lists that are given to functions with a star, and what these make of them.
def gen(n):
    for i in range(n): yield i * i
def bad():
    yield 1
    raise ValueError("in the middle")
def call(f, *a, **n): return f(*a, **n)
print(call(list, gen(3)), call(tuple, gen(3)), call(sum, gen(4), 10), call(sorted, gen(4), reverse=True), call(max, gen(4)), call("-".join, (str(x) for x in gen(3))), call(set, gen(2)), call(any, gen(3)), call(bytes, gen(4)))
print(list(call(zip, gen(3), gen(2))), list(call(map, str, gen(2))), list(call(enumerate, gen(2), start=5)), list(call(filter, None, gen(3))), call(dict, ((x, x + 1) for x in gen(3))), call(min, gen(3), key=lambda x: -x))
try: call(list, bad())
except ValueError as e: print("ValueError:", e)
class C:
    def __len__(self): return 3
    def __iter__(self): yield from gen(2)
print(call(list, C()), call(len, C()), call(sum, C()), [*gen(3)], (*gen(2), 7), {*gen(2)}, print(*gen(3), sep="+"))
l = [5]; call(l.extend, gen(3)); print(l); a, *b = gen(4); print(a, b)
import time
def slow():
    for i in range(3): time.sleep(0.4); yield i
t = time.time(); print(call(list, slow()), round(time.time() - t, 1)); print(list(slow()), round(time.time() - t, 1))
