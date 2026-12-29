# Annotations that are only texts until somebody asks for them.
from __future__ import annotations
import dataclasses, inspect, typing
def f(a: int, b: dict[str, int] | None = None, c: "x" = 1, d: tuple[int, ...] = ()) -> list[int]: ...
print(f.__annotations__)
print(inspect.signature(f))
@dataclasses.dataclass
class P:
    n: int
    m: Undefined = None
print([(x.name, x.type) for x in dataclasses.fields(P)], P(1))
class K:
    def me(self, o: K, n: int = 3) -> K: ...
print(K.me.__annotations__, typing.get_type_hints(K.me)["o"] is K, sorted(typing.get_type_hints(K.me)))
try: typing.get_type_hints(f)
except NameError as e: print("nobody knows it:", e)
