// =============================================================================
//  circuit/books_types.cpp  -  Python's libraries about its own functions and types
// =============================================================================
//  What libraries are built with: decorators, abstract classes, generators as
//  contexts, and looking at what a function takes.
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int           kPi = Book::Pi, kBoth = Book::Pi | Book::Micro;
const std::vector<Book> kBooks = {
    {"functools", kPi, R"py(
import _core
WRAPPER_ASSIGNMENTS = ("__module__", "__name__", "__qualname__", "__doc__")
WRAPPER_UPDATES = ("__dict__",)
def update_wrapper(wrapper, wrapped, assigned=WRAPPER_ASSIGNMENTS, updated=WRAPPER_UPDATES):
    for a in assigned:
        try:
            setattr(wrapper, a, getattr(wrapped, a))
        except AttributeError:
            pass
    for a in updated:
        getattr(wrapper, a).update(getattr(wrapped, a, {}))
    wrapper.__wrapped__ = wrapped
    return wrapper
def wraps(wrapped, assigned=WRAPPER_ASSIGNMENTS, updated=WRAPPER_UPDATES):
    return lambda wrapper: update_wrapper(wrapper, wrapped, assigned, updated)
class partial:
    def __init__(self, func, *args, **keywords):
        if not callable(func):
            raise TypeError("the first argument must be callable")
        if isinstance(func, partial):
            func, args, keywords = func.func, func.args + args, {**func.keywords, **keywords}
        self.func, self.args, self.keywords = func, args, keywords
    def __call__(self, *args, **more):
        return self.func(*self.args, *args, **{**self.keywords, **more})
    def __repr__(self):
        return "functools.partial(" + ", ".join([repr(self.func)] + [repr(x) for x in self.args] + ["%s=%r" % x for x in self.keywords.items()]) + ")"
_none = object()
def reduce(function, iterable, initial=_none):
    it = iter(iterable)
    r = next(it, _none) if initial is _none else initial
    if r is _none:
        raise TypeError("reduce() of empty iterable with no initial value")
    for x in it:
        r = function(r, x)
    return r
class CacheInfo:
    def __init__(self, hits, misses, maxsize, currsize):
        self.hits, self.misses, self.maxsize, self.currsize = hits, misses, maxsize, currsize
    def __iter__(self):
        return iter((self.hits, self.misses, self.maxsize, self.currsize))
    def __getitem__(self, k):
        return tuple(self)[k]
    def __repr__(self):
        return "CacheInfo(hits=%d, misses=%d, maxsize=%r, currsize=%d)" % tuple(self)
def _cached(fn, most, typed):
    known, tally = {}, [0, 0]
    def wrapper(*args, **named):
        key = (args, tuple(named.items())) if named else args
        if typed:
            key = (key, tuple([type(x) for x in args]), tuple([type(x) for x in named.values()]))
        if key in known:
            tally[0] += 1
            if most is not None:
                known[key] = known.pop(key)
            return known[key]
        tally[1] += 1
        r = fn(*args, **named)
        if most is not None and len(known) >= most:
            if not most:
                return r
            del known[next(iter(known))]
        known[key] = r
        return r
    def cache_clear():
        known.clear()
        tally[0] = tally[1] = 0
    wrapper.cache_info = lambda: CacheInfo(tally[0], tally[1], most, len(known))
    wrapper.cache_clear = cache_clear
    wrapper.cache_parameters = lambda: {"maxsize": most, "typed": typed}
    return update_wrapper(wrapper, fn)
def lru_cache(maxsize=128, typed=False):
    if callable(maxsize):
        return _cached(maxsize, 128, False)
    most = maxsize if maxsize is None else max(0, maxsize)
    return lambda fn: _cached(fn, most, typed)
def cache(user_function):
    return _cached(user_function, None, False)
def cmp_to_key(mycmp):
    class K:
        __hash__ = None
        def __init__(self, obj):
            self.obj = obj
        def __lt__(self, other):
            return mycmp(self.obj, other.obj) < 0
        def __gt__(self, other):
            return mycmp(self.obj, other.obj) > 0
        def __eq__(self, other):
            return mycmp(self.obj, other.obj) == 0
        def __le__(self, other):
            return mycmp(self.obj, other.obj) <= 0
        def __ge__(self, other):
            return mycmp(self.obj, other.obj) >= 0
    return K
# From the one that a class has: (turned round?, 1: and they are not equal, 2: or they are equal)
_ORDERS = {"__lt__": {"__gt__": (True, 1), "__le__": (False, 2), "__ge__": (True, 0)}, "__le__": {"__ge__": (True, 2), "__lt__": (False, 1), "__gt__": (True, 0)},
           "__gt__": {"__lt__": (True, 1), "__ge__": (False, 2), "__le__": (True, 0)}, "__ge__": {"__le__": (True, 2), "__gt__": (False, 1), "__lt__": (True, 0)}}
def _ordered(name, turned, how):
    def compare(self, other):
        r = getattr(type(self), name)(self, other)
        if r is NotImplemented:
            return r
        if turned:
            r = not r
        return (r and self != other) if how == 1 else (r or self == other) if how == 2 else r
    return compare
def total_ordering(cls):
    has = [n for c in _core.bases(cls) for n, x in _core.attrs(c)]
    for name in _ORDERS:
        if name in has:
            for other, how in _ORDERS[name].items():
                if other not in has:
                    fn = _ordered(name, *how)
                    fn.__name__ = other
                    setattr(cls, other, fn)
            return cls
    raise ValueError("must define at least one ordering operation: < > <= >=")
def singledispatch(func):
    registry = {object: func}
    def dispatch(cls):
        for c in cls.__mro__[:-1]:
            if c in registry:
                return registry[c]
        for c in registry:
            if c is not object and issubclass(cls, c):
                return registry[c]
        return func
    def register(cls, func=None):
        if not isinstance(cls, type):
            if func is None and getattr(cls, "__annotations__", None):
                func, (_, cls) = cls, next(iter(_core.module("typing").get_type_hints(cls).items()))
                return register(cls, func)
            if isinstance(cls, tuple) and cls and all([isinstance(x, type) for x in cls]):
                if func is None:
                    return lambda f: register(cls, f)
                for x in cls:
                    registry[x] = func
                return func
            raise TypeError("Invalid first argument to `register()`: %r. Use either `@register(some_class)` or plain `@register` on an annotated function." % (cls,))
        if func is None:
            return lambda f: register(cls, f)
        registry[cls] = func
        return func
    def wrapper(*args, **named):
        if not args:
            raise TypeError(wrapper.__name__ + " requires at least 1 positional argument")
        return dispatch(type(args[0]))(*args, **named)
    wrapper.register, wrapper.dispatch, wrapper.registry = register, dispatch, registry
    return update_wrapper(wrapper, func)
def __getattr__(name):
    if name in ("cached_property", "partialmethod", "singledispatchmethod"):
        return getattr(_core.module("_bound"), name)
    raise AttributeError("module 'functools' has no attribute '%s'" % name)
)py", nullptr},
    {"_bound", kPi, R"py(
import _core
from functools import partial, singledispatch
class cached_property:
    def __init__(self, func):
        self.func, self.attrname, self.__doc__ = func, None, func.__doc__
    def __set_name__(self, owner, name):
        self.attrname = name
    def __get__(self, instance, owner=None):
        if instance is None:
            return self
        if self.attrname is None:
            raise TypeError("Cannot use cached_property instance without calling __set_name__ on it.")
        x = self.func(instance)
        _core.put(instance, self.attrname, x)
        return x
class partialmethod:
    def __init__(self, func, *args, **keywords):
        self.func, self.args, self.keywords = func, args, keywords
    def __get__(self, obj, cls=None):
        fn = self.func
        return partial(fn.__get__(obj, cls) if hasattr(fn, "__get__") else fn, *self.args, **self.keywords)
class singledispatchmethod:
    def __init__(self, func):
        self.func, self.dispatcher = func, singledispatch(func)
    def register(self, cls, method=None):
        return self.dispatcher.register(cls, method)
    def __get__(self, obj, cls=None):
        return lambda *args, **named: self.dispatcher.dispatch(type(args[0])).__get__(obj, cls)(*args, **named)
)py", nullptr},
    {"types", kPi, R"py(
import _core
FunctionType = LambdaType = _core.type("function")
BuiltinFunctionType = BuiltinMethodType = _core.type("builtin_function_or_method")
GeneratorType, CoroutineType, ModuleType, CodeType = _core.type("generator"), _core.type("coroutine"), _core.type("module"), _core.type("code")
NoneType, EllipsisType, NotImplementedType, UnionType = type(None), type(...), type(NotImplemented), tuple
class _Method:
    def __new__(cls, function, instance):
        return _core.bound(function, instance)
MethodType = _core.type("method")
MethodType.__new__ = _Method.__new__
class SimpleNamespace:
    def __init__(self, **named):
        for k in named:
            setattr(self, k, named[k])
    def __eq__(self, other):
        return _core.attrs(self) == _core.attrs(other) if isinstance(other, SimpleNamespace) else NotImplemented
    def __repr__(self):
        return "namespace(" + ", ".join(["%s=%r" % x for x in _core.attrs(self)]) + ")"
class MappingProxyType:
    def __init__(self, mapping):
        self._d = mapping
    def __getitem__(self, k):
        return self._d[k]
    def __contains__(self, k):
        return k in self._d
    def __iter__(self):
        return iter(self._d)
    def __len__(self):
        return len(self._d)
    def __eq__(self, other):
        return self._d == (other._d if isinstance(other, MappingProxyType) else other)
    def __or__(self, other):
        return dict(self._d) | dict(other)
    def __repr__(self):
        return "mappingproxy(%r)" % (self._d,)
    def get(self, k, default=None):
        return self._d.get(k, default)
    def keys(self):
        return self._d.keys()
    def values(self):
        return self._d.values()
    def items(self):
        return self._d.items()
    def copy(self):
        return self._d.copy()
def new_class(name, bases=(), kwds=None, exec_body=None):
    d = {}
    if exec_body:
        exec_body(d)
    return type(name, tuple(bases), d)
)py", nullptr},
    {"typing", kBoth, R"py(
import _core
class _Kind:
    def __getitem__(self, k):
        return self
    def __or__(self, k):
        return self
    __ror__ = __or__
    def __call__(self, *a, **k):
        return self
    def __mro_entries__(self, bases):
        return ()
Any = Union = Optional = List = Dict = Tuple = Set = FrozenSet = Callable = Iterable = Iterator = Generator = Sequence = Mapping = Type = Literal = Final = ClassVar = _Kind()
Awaitable = Coroutine = AsyncIterator = AsyncIterable = AsyncGenerator = Deque = DefaultDict = OrderedDict = Counter = ChainMap = Text = AnyStr = Self = NoReturn = Never = Annotated = _Kind()
MutableMapping = MutableSequence = MutableSet = AbstractSet = Collection = Container = Hashable = Sized = Reversible = KeysView = ValuesView = ItemsView = ByteString = _Kind()
TypeVar = ParamSpec = TypeVarTuple = Concatenate = Unpack = TypeAlias = Required = NotRequired = LiteralString = ContextManager = AsyncContextManager = Pattern = Match = _Kind()
IO = TextIO = BinaryIO = SupportsInt = SupportsFloat = SupportsIndex = SupportsAbs = SupportsRound = SupportsBytes = TypeGuard = ForwardRef = _Kind()
TYPE_CHECKING = False
class _Of:
    def __class_getitem__(cls, k):
        return cls
class _Base(_Kind):
    def __init__(self, cls):
        self._cls = cls
    def __mro_entries__(self, bases):
        return (self._cls,)
Generic = Protocol = _Base(_Of)
class _Named:
    def __init_subclass__(cls):
        names = _core.hints(cls)
        cls._fields, cls._field_defaults = names, {n: getattr(cls, n) for n in names if hasattr(cls, n)}
class _Tuples(_Kind):
    def __mro_entries__(self, bases):
        from collections import _Row
        return (_Named, _Row)
    def __call__(self, typename, fields=(), **named):
        from collections import namedtuple
        return namedtuple(typename, [f[0] for f in fields] or list(named))
NamedTuple = _Tuples()
class _Dicts(_Kind):
    def __mro_entries__(self, bases):
        return (_Table,)
    def __call__(self, typename, fields=None, total=True):
        return dict
class _Table:
    def __new__(cls, *args, **named):
        return dict(*args, **named)
TypedDict = _Dicts()
def cast(kind, x):
    return x
def overload(fn):
    return fn
final = no_type_check = override = overload
def runtime_checkable(cls):
    cls._abc_has = tuple([n for n in dir(cls) if n[:4] != "_abc" and n not in ("__doc__", "__annotations__", "__class_getitem__")])
    return cls
def NewType(name, kind):
    return lambda x: x
def get_type_hints(x, globalns=None, localns=None, include_extras=False):
    r = {}
    for c in (reversed(x.__mro__) if isinstance(x, type) else (x,)):
        for n, k in getattr(c, "__annotations__", {}).items():
            while isinstance(k, str):
                k = eval(k, globalns, localns)
            r[n] = type(None) if k is None else k
    return r
def assert_type(x, kind):
    return x
def assert_never(x):
    raise AssertionError("Expected code to be unreachable, but got: %r" % (x,))
)py", nullptr},
    {"abc", kPi, R"py(
import _core
class ABC: pass
ABCMeta = ABC
_core.abstract(ABC)
def abstractmethod(funcobj):
    return _core.abstract(funcobj)
def abstractproperty(fn):
    return property(_core.abstract(fn))
)py", nullptr},
    {"numbers", kPi, R"py(
class Number:
    _abc_are = (int, bool, float, complex)
class Complex(Number):
    _abc_are = (int, bool, float, complex)
class Real(Complex):
    _abc_are = (int, bool, float)
class Rational(Real):
    _abc_are = (int, bool)
class Integral(Rational):
    _abc_are = (int, bool)
)py", nullptr},
    {"collections.abc", kPi, R"py(
class Hashable:
    _abc_has = ("__hash__",)
class Sized:
    _abc_has = ("__len__",)
class Container:
    _abc_has = ("__contains__",)
class Callable:
    _abc_has = ("__call__",)
class Iterable:
    _abc_has = ("__iter__",)
class Iterator(Iterable):
    _abc_has = ("__iter__", "__next__")
    def __iter__(self):
        return self
class Reversible(Iterable):
    _abc_has = ("__iter__", "__reversed__")
class Generator(Iterator):
    _abc_has = ("__iter__", "__next__", "send", "throw", "close")
class Awaitable:
    _abc_has = ("__await__",)
class Coroutine(Awaitable):
    _abc_has = ("__await__", "send", "throw", "close")
class AsyncIterable:
    _abc_has = ("__aiter__",)
class AsyncIterator(AsyncIterable):
    _abc_has = ("__aiter__", "__anext__")
    def __aiter__(self):
        return self
class Collection(Sized, Iterable, Container):
    _abc_has = ("__len__", "__iter__", "__contains__")
class Sequence(Reversible, Collection):
    _abc_are = (list, tuple, str, bytes, bytearray, range, memoryview)
    def __iter__(self):
        i = 0
        while True:
            try:
                x = self[i]
            except IndexError:
                return
            yield x
            i += 1
    def __contains__(self, value):
        for x in self:
            if x is value or x == value:
                return True
        return False
    def __reversed__(self):
        for i in range(len(self) - 1, -1, -1):
            yield self[i]
    def index(self, value, start=0, stop=None):
        for i in range(max(0, start), len(self) if stop is None else min(stop, len(self))):
            if self[i] is value or self[i] == value:
                return i
        raise ValueError
    def count(self, value):
        return sum([1 for x in self if x is value or x == value])
class MutableSequence(Sequence):
    _abc_are = (list, bytearray)
    def append(self, value):
        self.insert(len(self), value)
    def extend(self, values):
        for x in list(values):
            self.append(x)
    def pop(self, index=-1):
        x = self[index]
        del self[index]
        return x
    def remove(self, value):
        del self[self.index(value)]
    def clear(self):
        while len(self):
            self.pop()
    def reverse(self):
        n = len(self)
        for i in range(n // 2):
            self[i], self[n - i - 1] = self[n - i - 1], self[i]
    def __iadd__(self, values):
        self.extend(values)
        return self
ByteString = Sequence
class Set(Collection):
    _abc_are = (set,)
    def _from_iterable(cls, it):
        return cls(it)
    _from_iterable = classmethod(_from_iterable)
    def __le__(self, other):
        return len(self) <= len(other) and all([x in other for x in self]) if isinstance(other, Set) else NotImplemented
    def __lt__(self, other):
        return len(self) < len(other) and self <= other if isinstance(other, Set) else NotImplemented
    def __ge__(self, other):
        return len(self) >= len(other) and all([x in self for x in other]) if isinstance(other, Set) else NotImplemented
    def __gt__(self, other):
        return len(self) > len(other) and self >= other if isinstance(other, Set) else NotImplemented
    def __eq__(self, other):
        return len(self) == len(other) and self <= other if isinstance(other, Set) else NotImplemented
    def __and__(self, other):
        return self._from_iterable([x for x in other if x in self])
    __rand__ = __and__
    def __or__(self, other):
        return self._from_iterable([x for s in (self, other) for x in s])
    __ror__ = __or__
    def __sub__(self, other):
        return self._from_iterable([x for x in self if x not in other])
    def __xor__(self, other):
        return self._from_iterable([x for x in self if x not in other] + [x for x in other if x not in self])
    def isdisjoint(self, other):
        return not any([x in self for x in other])
class MutableSet(Set):
    _abc_are = (set,)
    def remove(self, value):
        if value not in self:
            raise KeyError(value)
        self.discard(value)
    def pop(self):
        for x in self:
            self.discard(x)
            return x
        raise KeyError
    def clear(self):
        for x in list(self):
            self.discard(x)
    def __ior__(self, it):
        for x in it:
            self.add(x)
        return self
    def __isub__(self, it):
        for x in list(it):
            self.discard(x)
        return self
    def __iand__(self, it):
        for x in self - it:
            self.discard(x)
        return self
class MappingView(Sized):
    def __init__(self, mapping):
        self._mapping = mapping
    def __len__(self):
        return len(self._mapping)
    def __repr__(self):
        return "%s(%r)" % (self.__class__.__name__, self._mapping)
class KeysView(MappingView, Set):
    def _from_iterable(cls, it):
        return set(it)
    _from_iterable = classmethod(_from_iterable)
    def __contains__(self, key):
        return key in self._mapping
    def __iter__(self):
        return iter(self._mapping)
class ItemsView(MappingView, Set):
    def _from_iterable(cls, it):
        return set(it)
    _from_iterable = classmethod(_from_iterable)
    def __contains__(self, item):
        try:
            return self._mapping[item[0]] == item[1]
        except KeyError:
            return False
    def __iter__(self):
        for k in self._mapping:
            yield k, self._mapping[k]
class ValuesView(MappingView, Collection):
    def __contains__(self, value):
        return any([x == value for x in self])
    def __iter__(self):
        for k in self._mapping:
            yield self._mapping[k]
class Mapping(Collection):
    _abc_are = (dict,)
    def get(self, key, default=None):
        try:
            return self[key]
        except KeyError:
            return default
    def __contains__(self, key):
        try:
            self[key]
        except KeyError:
            return False
        return True
    def keys(self):
        return KeysView(self)
    def items(self):
        return ItemsView(self)
    def values(self):
        return ValuesView(self)
    def __eq__(self, other):
        return dict(self.items()) == dict(other.items()) if isinstance(other, Mapping) else NotImplemented
class MutableMapping(Mapping):
    _abc_are = (dict,)
    _none = object()
    def pop(self, key, default=_none):
        try:
            x = self[key]
        except KeyError:
            if default is self._none:
                raise
            return default
        del self[key]
        return x
    def popitem(self):
        for k in self:
            x = self[k]
            del self[k]
            return k, x
        raise KeyError
    def clear(self):
        for k in list(self):
            del self[k]
    def update(self, other=(), **named):
        for k, x in (other.items() if isinstance(other, Mapping) else [(k, other[k]) for k in other.keys()] if hasattr(other, "keys") else other):
            self[k] = x
        for k in named:
            self[k] = named[k]
    def setdefault(self, key, default=None):
        try:
            return self[key]
        except KeyError:
            self[key] = default
        return default
)py", nullptr},
    {"inspect", kPi, R"py(
import _core, types
CO_VARARGS, CO_VARKEYWORDS, CO_GENERATOR, CO_COROUTINE = 4, 8, 32, 128
def isfunction(x): return isinstance(x, types.FunctionType)
def ismethod(x): return isinstance(x, types.MethodType)
def isbuiltin(x): return isinstance(x, types.BuiltinFunctionType)
def isroutine(x): return isfunction(x) or ismethod(x) or isbuiltin(x)
def isclass(x): return isinstance(x, type)
def ismodule(x): return isinstance(x, types.ModuleType)
def iscode(x): return isinstance(x, types.CodeType)
def isgenerator(x): return isinstance(x, types.GeneratorType)
def iscoroutine(x): return isinstance(x, types.CoroutineType)
def isawaitable(x): return iscoroutine(x) or hasattr(type(x), "__await__")
def isabstract(x): return isclass(x) and bool(dict(_core.attrs(x)).get("__abstractmethods__"))
def isdatadescriptor(x): return not isclass(x) and (hasattr(type(x), "__set__") or isinstance(x, property))
def _flags(x):
    from functools import partial
    while ismethod(x) or isinstance(x, partial):
        x = x.__func__ if ismethod(x) else x.func
    return x.__code__.co_flags if isfunction(x) else 0
def isgeneratorfunction(x): return bool(_flags(x) & 32)
def iscoroutinefunction(x): return bool(_flags(x) & 128)
def isasyncgenfunction(x): return False
def unwrap(func, stop=None):
    while hasattr(func, "__wrapped__") and not (stop and stop(func)):
        func = func.__wrapped__
    return func
def cleandoc(doc):
    lines = doc.expandtabs().split("\n")
    margin = min([len(s) - len(s.lstrip()) for s in lines[1:] if s.strip()] or [0])
    lines = [lines[0].lstrip()] + [s[margin:] for s in lines[1:]]
    while lines and not lines[-1]:
        lines.pop()
    while lines and not lines[0]:
        lines.pop(0)
    return "\n".join(lines)
def getdoc(x):
    doc = getattr(x, "__doc__", None)
    if doc is None and not (isclass(x) or isroutine(x) or ismodule(x)):
        doc = type(x).__doc__
    return cleandoc(doc) if isinstance(doc, str) else None
def getmembers(x, predicate=None):
    all = []
    for n in dir(x):
        try:
            v = getattr(x, n)
        except AttributeError:
            continue
        if not predicate or predicate(v):
            all.append((n, v))
    return all
def getmro(cls): return cls.__mro__
def getmodulename(path):
    name = path.split("/")[-1]
    return name[:-3] if name.endswith(".py") else None
def currentframe(): return None
def getsource(x): raise OSError("could not get source code")
getsourcelines = getsourcefile = getfile = getsource
class _Empty: pass
class _Kind:
    def __init__(self, n, name, description):
        self.value, self.name, self.description = n, name, description
    def __eq__(self, other):
        return self is other
    def __hash__(self):
        return self.value
    def __lt__(self, other):
        return self.value < other.value
    def __index__(self):
        return self.value
    def __str__(self):
        return self.name
    def __repr__(self):
        return "<_ParameterKind.%s: %d>" % (self.name, self.value)
def formatannotation(annotation, base_module=None):
    if isinstance(annotation, type):
        where = getattr(annotation, "__module__", "builtins")
        return annotation.__qualname__ if where in ("builtins", base_module) else where + "." + annotation.__qualname__
    return repr(annotation).replace("typing.", "")
class Parameter:
    empty = _Empty
    POSITIONAL_ONLY, POSITIONAL_OR_KEYWORD = _Kind(0, "POSITIONAL_ONLY", "positional-only"), _Kind(1, "POSITIONAL_OR_KEYWORD", "positional or keyword")
    VAR_POSITIONAL, KEYWORD_ONLY = _Kind(2, "VAR_POSITIONAL", "variadic positional"), _Kind(3, "KEYWORD_ONLY", "keyword-only")
    VAR_KEYWORD = _Kind(4, "VAR_KEYWORD", "variadic keyword")
    def __init__(self, name, kind, default=_Empty, annotation=_Empty):
        self.name, self.kind, self.default, self.annotation = name, kind, default, annotation
    def replace(self, **k):
        return Parameter(k.get("name", self.name), k.get("kind", self.kind), k.get("default", self.default), k.get("annotation", self.annotation))
    def __eq__(self, other):
        return isinstance(other, Parameter) and (self.name, self.kind, self.default) == (other.name, other.kind, other.default)
    def __hash__(self):
        return hash((self.name, self.kind))
    def __str__(self):
        s = {2: "*", 4: "**"}.get(self.kind.value, "") + self.name
        if self.annotation is not _Empty:
            s += ": " + formatannotation(self.annotation)
            return s if self.default is _Empty else s + " = " + repr(self.default)
        return s if self.default is _Empty else s + "=" + repr(self.default)
    def __repr__(self):
        return '<Parameter "%s">' % (self,)
class BoundArguments:
    def __init__(self, signature, arguments):
        self.signature, self.arguments = signature, arguments
    def args(self):
        r = []
        for n, p in self.signature.parameters.items():
            if p.kind.value > 2 or (n not in self.arguments and p.kind.value != 2):
                break
            if p.kind.value == 2:
                r.extend(self.arguments.get(n, ()))
            else:
                r.append(self.arguments[n])
        return tuple(r)
    args = property(args)
    def kwargs(self):
        r, late = {}, False
        for n, p in self.signature.parameters.items():
            if n not in self.arguments:
                late = True
            elif p.kind.value == 4:
                r.update(self.arguments[n])
            elif p.kind.value == 3 or (late and p.kind.value == 1):
                r[n] = self.arguments[n]
        return r
    kwargs = property(kwargs)
    def apply_defaults(self):
        old, self.arguments = self.arguments, {}
        for n, p in self.signature.parameters.items():
            if n in old:
                self.arguments[n] = old[n]
            elif p.default is not _Empty:
                self.arguments[n] = p.default
            elif p.kind.value in (2, 4):
                self.arguments[n] = () if p.kind.value == 2 else {}
    def __repr__(self):
        return "<BoundArguments (%s)>" % ", ".join(["%s=%r" % x for x in self.arguments.items()])
class Signature:
    empty = _Empty
    def __init__(self, parameters=None, return_annotation=_Empty):
        self.parameters = {p.name: p for p in parameters or ()}
        self.return_annotation = return_annotation
    def replace(self, **k):
        return Signature(k.get("parameters", self.parameters.values()), k.get("return_annotation", self.return_annotation))
    def _bind(self, args, named, partly):
        named, args, r = dict(named), list(args), {}
        for n, p in self.parameters.items():
            k = p.kind.value
            if k == 2:
                if args:
                    r[n], args = tuple(args), []
            elif k == 4:
                if named:
                    r[n], named = named, {}
            elif k < 2 and args:
                if n in named:
                    raise TypeError("multiple values for argument %r" % n)
                r[n] = args.pop(0)
            elif n in named:
                r[n] = named.pop(n)
            elif p.default is _Empty and not partly:
                raise TypeError("missing a required %sargument: %r" % ("keyword-only " if k == 3 else "", n))
        if args:
            raise TypeError("too many positional arguments")
        if named:
            raise TypeError("got an unexpected keyword argument %r" % list(named)[0])
        return BoundArguments(self, r)
    def bind(self, *args, **named):
        return self._bind(args, named, False)
    def bind_partial(self, *args, **named):
        return self._bind(args, named, True)
    def __eq__(self, other):
        return isinstance(other, Signature) and list(self.parameters.values()) == list(other.parameters.values())
    def __str__(self):
        r, star = [], False
        for p in self.parameters.values():
            if p.kind.value == 3 and not star:
                r.append("*")
            star = star or p.kind.value in (2, 3)
            r.append(str(p))
        s = "(" + ", ".join(r) + ")"
        return s if self.return_annotation is _Empty else s + " -> " + formatannotation(self.return_annotation)
    def __repr__(self):
        return "<Signature %s>" % (self,)
def _parameters(f):
    code, P, said = f.__code__, Parameter, f.__annotations__
    told = lambda x: said.get(x, _Empty)
    n, only, names, plain, byname = code.co_argcount, code.co_kwonlyargcount, code.co_varnames, f.__defaults__ or (), f.__kwdefaults__ or {}
    all = [P(x, P.POSITIONAL_OR_KEYWORD, plain[i - n + len(plain)] if i >= n - len(plain) else _Empty, told(x)) for i, x in enumerate(names[:n])]
    rest = list(names[n + only:])
    if code.co_flags & 4:
        all.append(P(rest[0], P.VAR_POSITIONAL, _Empty, told(rest.pop(0))))
    all += [P(x, P.KEYWORD_ONLY, byname.get(x, _Empty), told(x)) for x in names[n:n + only]]
    if code.co_flags & 8:
        all.append(P(rest[0], P.VAR_KEYWORD, _Empty, told(rest.pop(0))))
    return all
def signature(callable, follow_wrapped=True):
    from functools import partial
    f = callable
    if follow_wrapped:
        f = unwrap(f)
    if ismethod(f):
        return Signature(_parameters(f.__func__)[1:], f.__annotations__.get("return", _Empty))
    if isfunction(f):
        return Signature(_parameters(f), f.__annotations__.get("return", _Empty))
    if isinstance(f, partial):
        all, bound = list(signature(f.func).parameters.values()), f.func
        given = signature(f.func).bind_partial(*f.args, **f.keywords).arguments
        k = len(f.args)
        r = []
        for p in all:
            if p.kind.value < 2 and k > 0:
                k -= 1
            else:
                r.append(p.replace(default=given[p.name], kind=Parameter.KEYWORD_ONLY) if p.name in given and p.kind.value in (1, 3) else p)
        return Signature(r)
    if isclass(f):
        for c in f.__mro__:
            for n, x in _core.attrs(c):
                if n in ("__init__", "__new__") and isfunction(x):
                    return Signature(_parameters(x)[1:])
        if not isbuiltin(f) and hasattr(f, "__module__") and f.__module__ != "builtins":
            return Signature()
    elif hasattr(type(f), "__call__") and ismethod(f.__call__):
        return signature(f.__call__)
    if not callable_(f):
        raise TypeError("%r is not a callable object" % (f,))
    raise ValueError("no signature found for builtin %r" % (f,))
callable_ = callable
class FullArgSpec:
    def __init__(self, *row):
        self.args, self.varargs, self.varkw, self.defaults, self.kwonlyargs, self.kwonlydefaults, self.annotations = self._row = row
    def __iter__(self):
        return iter(self._row)
    def __getitem__(self, k):
        return self._row[k]
    def __repr__(self):
        return "FullArgSpec(args=%r, varargs=%r, varkw=%r, defaults=%r, kwonlyargs=%r, kwonlydefaults=%r, annotations=%r)" % self._row
def getfullargspec(func):
    f = func.__func__ if ismethod(func) else func
    all, by = _parameters(f), lambda k: [p.name for p in _parameters(f) if p.kind.value == k]
    return FullArgSpec(by(1), (by(2) or [None])[0], (by(4) or [None])[0], f.__defaults__, by(3), f.__kwdefaults__, {n: x for n, x in sorted(f.__annotations__.items(), key=lambda x: x[0] != "return")})
)py", nullptr},
    {"operator", kPi, R"py(
def add(a, b): return a + b
def sub(a, b): return a - b
def mul(a, b): return a * b
def truediv(a, b): return a / b
def floordiv(a, b): return a // b
def mod(a, b): return a % b
def pow(a, b): return a ** b
def matmul(a, b): return a @ b
def and_(a, b): return a & b
def or_(a, b): return a | b
def xor(a, b): return a ^ b
def lshift(a, b): return a << b
def rshift(a, b): return a >> b
def neg(a): return -a
def pos(a): return +a
def invert(a): return ~a
def not_(a): return not a
def truth(a): return True if a else False
def eq(a, b): return a == b
def ne(a, b): return a != b
def lt(a, b): return a < b
def le(a, b): return a <= b
def gt(a, b): return a > b
def ge(a, b): return a >= b
def is_(a, b): return a is b
def is_not(a, b): return a is not b
def abs(a): return a if a >= 0 else -a
def index(a): return a.__index__()
def concat(a, b): return a + b
def contains(a, b): return b in a
def getitem(a, b): return a[b]
def setitem(a, b, c): a[b] = c
def delitem(a, b): del a[b]
def countOf(a, b): return len([x for x in a if x is b or x == b])
def indexOf(a, b):
    for i, x in enumerate(a):
        if x is b or x == b:
            return i
    raise ValueError("sequence.index(x): x not in sequence")
def length_hint(x, default=0):
    try:
        return len(x)
    except TypeError:
        return x.__length_hint__() if hasattr(x, "__length_hint__") else default
def iadd(a, b):
    a += b
    return a
def isub(a, b):
    a -= b
    return a
def imul(a, b):
    a *= b
    return a
def itruediv(a, b):
    a /= b
    return a
def iand(a, b):
    a &= b
    return a
def ior(a, b):
    a |= b
    return a
def ixor(a, b):
    a ^= b
    return a
inv, iconcat = invert, iadd
def _get(x, path):
    for n in path.split("."):
        x = getattr(x, n)
    return x
def itemgetter(*items):
    return (lambda x: x[items[0]]) if len(items) == 1 else lambda x: tuple([x[i] for i in items])
def attrgetter(*names):
    return (lambda x: _get(x, names[0])) if len(names) == 1 else lambda x: tuple([_get(x, n) for n in names])
def methodcaller(name, *args, **named):
    return lambda x: getattr(x, name)(*args, **named)
)py", nullptr},
    {"contextlib", kPi, R"py(
import sys
from functools import wraps
class AbstractContextManager:
    def __enter__(self):
        return self
    def __exit__(self, kind, e, where):
        return None
class ContextDecorator:
    def _recreate_cm(self):
        return self
    def __call__(self, func):
        def inner(*args, **named):
            with self._recreate_cm():
                return func(*args, **named)
        return wraps(func)(inner)
class _Managed(ContextDecorator):
    def __init__(self, fn, args, named):
        self._go, self._made = fn(*args, **named), (fn, args, named)
    def _recreate_cm(self):
        return _Managed(*self._made)
    def __enter__(self):
        try:
            return next(self._go)
        except StopIteration:
            raise RuntimeError("generator didn't yield")
    def __exit__(self, kind, e, where):
        if e is None:
            try:
                next(self._go)
            except StopIteration:
                return False
            raise RuntimeError("generator didn't stop")
        try:
            self._go.throw(e)
        except StopIteration as over:
            return over is not e
        except BaseException as other:
            if other is e:
                return False
            raise
        raise RuntimeError("generator didn't stop after throw()")
def contextmanager(func):
    def helper(*args, **named):
        return _Managed(func, args, named)
    return wraps(func)(helper)
def asynccontextmanager(func):  # (a 'yield' in an 'async def' is refused before this can be called)
    return func
class suppress(AbstractContextManager):
    def __init__(self, *exceptions):
        self._exceptions = exceptions
    def __exit__(self, kind, e, where):
        return e is not None and isinstance(e, self._exceptions)
class closing(AbstractContextManager):
    def __init__(self, thing):
        self.thing = thing
    def __enter__(self):
        return self.thing
    def __exit__(self, kind, e, where):
        self.thing.close()
class _Redirect(AbstractContextManager):
    def __init__(self, new_target):
        self._to, self._was = new_target, []
    def __enter__(self):
        self._was.append(getattr(sys, self._what))
        setattr(sys, self._what, self._to)
        return self._to
    def __exit__(self, kind, e, where):
        setattr(sys, self._what, self._was.pop())
class redirect_stdout(_Redirect):
    _what = "stdout"
class redirect_stderr(_Redirect):
    _what = "stderr"
class nullcontext(AbstractContextManager):
    def __init__(self, enter_result=None):
        self.enter_result = enter_result
    def __enter__(self):
        return self.enter_result
class ExitStack(AbstractContextManager):
    def __init__(self):
        self._all = []
    def push(self, exit):
        self._all.append(exit.__exit__ if hasattr(exit, "__exit__") else exit)
        return exit
    def enter_context(self, cm):
        x = cm.__enter__()
        self._all.append(cm.__exit__)
        return x
    def callback(self, callback, *args, **named):
        self._all.append(lambda kind, e, where: callback(*args, **named) and False)
        return callback
    def pop_all(self):
        new = type(self)()
        new._all, self._all = self._all, []
        return new
    def close(self):
        self.__exit__(None, None, None)
    def __exit__(self, kind, e, where):
        came, now = e, e
        while self._all:
            try:
                if self._all.pop()(type(now) if now else None, now, None):
                    now = None
            except BaseException as other:
                now = other
        if now is not None and now is not came:
            raise now
        return came is not None and now is None
)py", nullptr},
    {"colorsys", kPi, R"py(
def rgb_to_hsv(r, g, b):
    most, least = max(r, g, b), min(r, g, b)
    if most == least:
        return 0.0, 0.0, most
    d = most - least
    rc, gc, bc = (most - r) / d, (most - g) / d, (most - b) / d
    h = bc - gc if r == most else 2.0 + rc - bc if g == most else 4.0 + gc - rc
    return (h / 6.0) % 1.0, d / most, most
def hsv_to_rgb(h, s, v):
    if s == 0.0:
        return v, v, v
    i = int(h * 6.0)
    f = h * 6.0 - i
    p, q, t = v * (1.0 - s), v * (1.0 - s * f), v * (1.0 - s * (1.0 - f))
    return ((v, t, p), (q, v, p), (p, v, t), (p, q, v), (t, p, v), (v, p, q))[i % 6]
def rgb_to_hls(r, g, b):
    most, least = max(r, g, b), min(r, g, b)
    both, d = most + least, most - least
    l = both / 2.0
    if most == least:
        return 0.0, l, 0.0
    s = d / both if l <= 0.5 else d / (2.0 - most - least)
    rc, gc, bc = (most - r) / d, (most - g) / d, (most - b) / d
    h = bc - gc if r == most else 2.0 + rc - bc if g == most else 4.0 + gc - rc
    return (h / 6.0) % 1.0, l, s
def _part(m1, m2, h):
    h = h % 1.0
    return m1 + (m2 - m1) * h * 6.0 if h < 1 / 6 else m2 if h < 0.5 else m1 + (m2 - m1) * (2 / 3 - h) * 6.0 if h < 2 / 3 else m1
def hls_to_rgb(h, l, s):
    if s == 0.0:
        return l, l, l
    m2 = l * (1.0 + s) if l <= 0.5 else l + s - l * s
    m1 = 2.0 * l - m2
    return _part(m1, m2, h + 1 / 3), _part(m1, m2, h), _part(m1, m2, h - 1 / 3)
def rgb_to_yiq(r, g, b):
    y = 0.30 * r + 0.59 * g + 0.11 * b
    return y, 0.74 * (r - y) - 0.27 * (b - y), 0.48 * (r - y) + 0.41 * (b - y)
def yiq_to_rgb(y, i, q):
    r, g, b = y + 0.9468822170900693 * i + 0.6235565819861433 * q, y - 0.27478764629897834 * i - 0.6356910791873801 * q, y - 1.1085450346420322 * i + 1.7090069284064666 * q
    return tuple([max(0.0, min(1.0, x)) for x in (r, g, b)])
)py", nullptr},
    {"keyword", kPi, R"py(
kwlist = ["False", "None", "True", "and", "as", "assert", "async", "await", "break", "class", "continue", "def", "del", "elif", "else", "except", "finally", "for", "from", "global", "if", "import", "in", "is",
          "lambda", "nonlocal", "not", "or", "pass", "raise", "return", "try", "while", "with", "yield"]
softkwlist = ["_", "case", "match"]
def iskeyword(s): return s in kwlist
def issoftkeyword(s): return s in softkwlist
)py", nullptr},
    {"shlex", kPi, R"py(
def split(s, comments=False, posix=True):
    all, word, quote, i, begun = [], "", "", 0, False
    while i < len(s):
        c = s[i]
        i += 1
        if quote:
            if c == quote:
                quote = ""
            elif c == "\\" and quote == '"' and i < len(s) and s[i] in '"\\$`':
                word += s[i]
                i += 1
            else:
                word += c
        elif c in "\"'":
            quote, begun = c, True
        elif c == "\\":
            if i >= len(s):
                raise ValueError("No escaped character")
            word, begun = word + s[i], True
            i += 1
        elif c == "#" and comments and not begun:
            while i < len(s) and s[i] != "\n":
                i += 1
        elif c in " \t\r\n":
            if begun:
                all.append(word)
            word, begun = "", False
        else:
            word, begun = word + c, True
    if quote:
        raise ValueError("No closing quotation")
    return all + [word] if begun else all
def quote(s):
    if not s:
        return "''"
    return s if all([c.isalnum() or c in "@%+=:,./-_" for c in s]) else "'" + s.replace("'", "'\"'\"'") + "'"
def join(split_command):
    return " ".join([quote(x) for x in split_command])
)py", nullptr},
    {"getopt", kPi, R"py(
class GetoptError(Exception):
    def __init__(self, msg, opt=""):
        self.msg, self.opt = msg, opt
        Exception.__init__(self, msg, opt)
    def __str__(self):
        return self.msg
error = GetoptError
def getopt(args, shortopts, longopts=[], _mixed=False):
    longopts = [longopts] if isinstance(longopts, str) else list(longopts)
    args, opts, rest = list(args), [], []
    while args:
        a = args.pop(0)
        if a == "--":
            return opts, rest + args
        if a[:2] == "--":
            name, eq, x = a[2:].partition("=")
            fits = [o for o in longopts if o == name or o == name + "="] or [o for o in longopts if o.startswith(name)]
            if not fits:
                raise GetoptError("option --%s not recognized" % name, name)
            if len(fits) > 1:
                raise GetoptError("option --%s not a unique prefix" % name, name)
            name = fits[0].rstrip("=")
            if fits[0].endswith("="):
                if not eq:
                    if not args:
                        raise GetoptError("option --%s requires argument" % name, name)
                    x = args.pop(0)
            elif eq:
                raise GetoptError("option --%s must not have an argument" % name, name)
            opts.append(("--" + name, x))
        elif a[:1] == "-" and a != "-":
            a = a[1:]
            while a:
                o, a = a[0], a[1:]
                at = shortopts.find(o)
                if at < 0 or o == ":":
                    raise GetoptError("option -%s not recognized" % o, o)
                x = ""
                if shortopts[at + 1:at + 2] == ":":
                    if not a:
                        if not args:
                            raise GetoptError("option -%s requires argument" % o, o)
                        a = args.pop(0)
                    x, a = a, ""
                opts.append(("-" + o, x))
        elif _mixed:
            rest.append(a)
        else:
            return opts, [a] + args
    return opts, rest
def gnu_getopt(args, shortopts, longopts=[]):
    return getopt(args, shortopts, longopts, True)
)py", nullptr},
    {"codecs", kPi, R"py(
BOM_UTF8, BOM_UTF16_LE, BOM_UTF16_BE = b"\xef\xbb\xbf", b"\xff\xfe", b"\xfe\xff"
_open = open
def _rot(s):
    return "".join([chr((ord(c) - (65 if c < "a" else 97) + 13) % 26 + (65 if c < "a" else 97)) if "A" <= c <= "Z" or "a" <= c <= "z" else c for c in s])
class CodecInfo:
    def __init__(self, name):
        self.name = name
    def encode(self, x, errors="strict"):
        return encode(x, self.name, errors), len(x)
    def decode(self, x, errors="strict"):
        return decode(x, self.name, errors), len(x)
    def streamreader(self, stream, errors="strict"):
        return _Stream(stream, self.name, errors)
    streamwriter = streamreader
class _Stream:  # codecs.getwriter("utf-8")(sys.stdout.buffer)
    def __init__(self, stream, name, errors="strict"):
        self.stream, self._name, self._errors = stream, name, errors
    def write(self, s):
        self.stream.write(encode(s, self._name, self._errors))
    def read(self, n=-1):
        return decode(self.stream.read(n), self._name, self._errors)
    def readline(self):
        return decode(self.stream.readline(), self._name, self._errors)
    def __iter__(self):
        return iter([decode(x, self._name, self._errors) for x in self.stream])
    def __getattr__(self, name):
        return getattr(self.stream, name)
def lookup(encoding):
    n = encoding.lower().replace("_", "-")
    n = {"utf8": "utf-8", "u8": "utf-8", "latin1": "iso8859-1", "latin-1": "iso8859-1", "us-ascii": "ascii", "rot13": "rot13", "rot-13": "rot13"}.get(n, n)
    if n not in ("rot13", "hex", "hex-codec", "base64", "base64-codec"):
        try:
            "".encode(n)
        except (LookupError, ValueError):
            raise LookupError("unknown encoding: " + encoding)
    return CodecInfo(n)
def getreader(encoding):
    return lookup(encoding).streamreader
getwriter = getreader
def getencoder(encoding):
    return lookup(encoding).encode
def getdecoder(encoding):
    return lookup(encoding).decode
def encode(obj, encoding="utf-8", errors="strict"):
    if encoding in ("rot13", "rot_13"):
        return _rot(obj)
    if encoding in ("hex", "hex_codec"):
        return obj.hex().encode()
    if encoding in ("base64", "base64_codec"):
        import base64
        return base64.encodebytes(obj)
    return obj.encode(encoding, errors)
def decode(obj, encoding="utf-8", errors="strict"):
    if encoding in ("rot13", "rot_13"):
        return _rot(obj)
    if encoding in ("hex", "hex_codec"):
        return bytes.fromhex(obj.decode() if isinstance(obj, bytes) else obj)
    if encoding in ("base64", "base64_codec"):
        import base64
        return base64.b64decode(obj)
    return obj.decode(encoding, errors)
def open(filename, mode="r", encoding=None, errors="strict", buffering=-1):
    return _open(filename, mode, encoding=encoding)
class _Bit:  # a text that comes in parts: a character may be cut in two
    def __init__(self, errors="strict"):
        self._rest, self._errors = b"", errors
    def decode(self, b, final=False):
        b, n = self._rest + bytes(b), 0
        for k in range(1, min(4, len(b)) + 1):
            c = b[-k]
            if c & 0xC0 != 0x80:
                n = k if c >= 0xF0 and k < 4 or 0xE0 <= c < 0xF0 and k < 3 or 0xC0 <= c < 0xE0 and k < 2 else 0
                break
        if final:
            n = 0
        self._rest = b[len(b) - n:] if n else b""
        return (b[:len(b) - n] if n else b).decode("utf-8", self._errors)
    def reset(self):
        self._rest = b""
def getincrementaldecoder(encoding):
    if encoding.lower().replace("_", "-") not in ("utf-8", "utf8", "ascii"):
        raise LookupError("unknown encoding: " + encoding)
    return _Bit
)py", nullptr},
    {"calendar", kPi, R"py(
import _core
MONDAY, TUESDAY, WEDNESDAY, THURSDAY, FRIDAY, SATURDAY, SUNDAY = 0, 1, 2, 3, 4, 5, 6
day_name = ["Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"]
day_abbr = [n[:3] for n in day_name]
month_name = ["", "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"]
month_abbr = [n[:3] for n in month_name]
_first = [0]
def isleap(year): return year % 4 == 0 and (year % 100 != 0 or year % 400 == 0)
def leapdays(y1, y2): return len([y for y in range(y1, y2) if isleap(y)])
def _days(year, month, day):  # since 1 January 1970
    y = year - (month <= 2)
    era = y // 400
    of = y - era * 400
    return era * 146097 + of * 365 + of // 4 - of // 100 + (153 * (month + (9 if month <= 2 else -3)) + 2) // 5 + day - 1 - 719468
def weekday(year, month, day): return (_days(year, month, day) + 3) % 7
def monthrange(year, month):
    if not 1 <= month <= 12:
        raise ValueError("bad month number %r; must be 1-12" % month)
    return weekday(year, month, 1), 28 + isleap(year) if month == 2 else 30 if month in (4, 6, 9, 11) else 31
def timegm(t): return ((_days(t[0], t[1], t[2]) * 24 + t[3]) * 60 + t[4]) * 60 + t[5]
def firstweekday(): return _first[0]
def setfirstweekday(day): _first[0] = day
def monthcalendar(year, month):
    begin, n = monthrange(year, month)
    all = [0] * ((begin - _first[0]) % 7) + list(range(1, n + 1))
    all += [0] * (-len(all) % 7)
    return [all[i:i + 7] for i in range(0, len(all), 7)]
def month(year, month, w=2, l=1):
    w = max(2, w)
    rows = [("%s %d" % (month_name[month], year)).center(7 * (w + 1) - 1).rstrip()]
    rows.append(" ".join([day_name[(i + _first[0]) % 7][:w].center(w) for i in range(7)]).rstrip())
    rows += [" ".join([("%2d" % d if d else "").center(w) for d in week]).rstrip() for week in monthcalendar(year, month)]
    return ("\n" * l).join(rows) + "\n" * l
def prmonth(year, month_, w=0, l=0):
    print(month(year, month_, w, max(1, l)), end="")
)py", nullptr}};

}  // namespace

const std::vector<Book>& typesBooks() { return kBooks; }

}  // namespace ckt
