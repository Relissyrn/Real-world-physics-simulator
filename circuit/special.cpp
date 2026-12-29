// =============================================================================
//  circuit/special.cpp  -  the names with two underscores that things have
//  without saying so: [1, 2].__len__(), max(d, key=d.__getitem__),
//  super().__str__(), f.__name__, f.__doc__. Only Python has them; the small
//  MicroPython does without.
// =============================================================================
#include "arrays.hpp"

#include <string>
#include <vector>

namespace ckt {
namespace {

Bytes& rawOf(const Value& v) { return *static_cast<Bytes*>(v.o); }

// Whose a method is.
enum Who : unsigned {
    kList = 1, kTuple = 2, kDict = 4, kSet = 8, kText = 16, kFixed = 32, kChanging = 64, kView = 128, kSpan = 256, kInt = 512, kFloat = 1024, kNone = 2048, kGiver = 4096, kIter = 8192,
    kLines = 16384, kQueue = 32768, kNumbers = 65536, kThing = 131072, kCallable = 262144, kOther = 524288, kLook = 1048576, kParts = 2097152,
    kBytes = kFixed | kChanging, kRow = kList | kTuple | kText | kBytes | kQueue, kNumber = kInt | kFloat, kTable = kDict | kSet, kEverything = 0xFFFFFFFFu
};
unsigned who(const Value& v) {
    switch (v.t) {
        case Value::tNothing: case Value::tNone: return kNone;
        case Value::tBool: case Value::tInt: return kInt;
        case Value::tFloat: return kFloat;
        case Value::tWhole: case Value::tReal: return kNumbers;
        default: break;
    }
    switch (v.o->sort) {
        case Sort::Str: return kText;
        case Sort::List: return static_cast<List*>(v.o)->queue ? kQueue : kList;
        case Sort::Tuple: return static_cast<List*>(v.o)->slice ? kOther : kTuple;
        case Sort::Dict: return kDict;
        case Sort::Set: return kSet;
        case Sort::Look: return static_cast<Look*>(v.o)->what == Look::Values ? kParts : kLook;
        case Sort::Bytes: return rawOf(v).kind == Bytes::Fixed ? kFixed : rawOf(v).kind == Bytes::Array ? kChanging : kView;
        case Sort::Range: return kSpan;
        case Sort::Gen: return kGiver;
        case Sort::Iter: return kIter;
        case Sort::Gadget: return static_cast<Gadget*>(v.o)->thing == Thing::File ? kLines : kOther;
        case Sort::Array: return kNumbers;
        case Sort::Instance: return kThing;
        case Sort::Func: case Sort::Native: case Sort::Bound: case Sort::Class: return isUndecided(v) || isEllipsis(v) ? kOther : kCallable;
        default: return kOther;
    }
}
unsigned whoIs(const char* type) {  // of the types that are built in
    static const struct {
        const char* name;
        unsigned    is;
    } kTypes[] = {{"int", kInt}, {"bool", kInt}, {"float", kFloat}, {"str", kText}, {"list", kList}, {"tuple", kTuple}, {"dict", kDict}, {"set", kSet}, {"frozenset", kSet},
                  {"bytes", kFixed}, {"bytearray", kChanging}, {"memoryview", kView}, {"range", kSpan}};
    for (const auto& k : kTypes)
        if (std::strcmp(k.name, type) == 0) return k.is;
    return 0;
}

bool ofTypes(const Value& v) {  // int, None, or several of them: int | None
    if (!v.is(Sort::Tuple)) return v.isNone() || isType(v);
    const auto& all = static_cast<List*>(v.o)->v;
    return !all.empty() && std::all_of(all.begin(), all.end(), [](const Value& x) { return x.isNone() || isType(x); });
}

// x.__add__(y), and int.__add__(x, y): whose method it is, and what it is given.
struct Given {
    Value        self;
    const Value* pos;
    int          n;
    Given(const Call& c, int least, int most) : self(c.self), pos(c.pos), n(c.n) {
        if (self.nothing()) {
            if (n < 1) throw Trouble{"TypeError", "this method needs an argument: whose it is"};
            self = *pos++, --n;
        }
        if (n < least || n > most) throw Trouble{"TypeError", "expected " + std::to_string(n < least ? least : most) + " argument" + (least == 1 ? "" : "s") + ", got " + std::to_string(n)};
    }
};
Did undecided(Call& c) { return builtin(c.m, c.m.name("NotImplemented"), c.out) ? Did::Done : Did::Raise; }
Did through(Call& c, const char* function, int most = 0) {  // what a built-in function does with it
    const Given        g(c, 0, most);
    std::vector<Value> with(g.pos, g.pos + g.n);
    Value              fn;
    with.insert(with.begin(), g.self);
    return builtin(c.m, c.m.name(function), fn) && c.m.callNow(c.f, fn, std::move(with), c.out) ? Did::Done : Did::Raise;
}

// ---- Rows and tables ---------------------------------------------------------------------------------------------------------------------------------------------------
Did lengthOf(Call& c) {
    const Given g(c, 0, 0);
    long long   n = 0;
    return c.m.length(g.self, n) ? c.give(Value::of(n)) : c.raise("TypeError", std::string("object of type '") + c.m.typeName(g.self) + "' has no len()");
}
Did iterOf(Call& c) {
    const Given g(c, 0, 0);
    if (g.self.is(Sort::Gen)) return c.give(g.self);
    return c.m.iterator(g.self, c.out) ? Did::Done : Did::Raise;
}
Did nextOne(Call& c) {
    const Given g(c, 0, 0);
    const bool  more = g.self.is(Sort::Iter) ? c.m.next(*static_cast<Iter*>(g.self.o), c.out) : fileLine(c.m, *static_cast<Gadget*>(g.self.o), c.out);
    return more ? Did::Done : c.raise("StopIteration", "");
}
Did itemOf(Call& c) {
    const Given g(c, 1, 1);
    return c.m.item(g.self, g.pos[0], c.out) ? Did::Done : Did::Raise;
}
Did itemSet(Call& c) {
    const Given g(c, 2, 2);
    return c.m.setItem(g.self, g.pos[0], g.pos[1]) ? c.nothing() : Did::Raise;
}
Did itemDropped(Call& c) {
    const Given g(c, 1, 1);
    return c.m.dropItem(g.self, g.pos[0]) ? c.nothing() : Did::Raise;
}
Did holds(Call& c) {
    const Given g(c, 1, 1);
    bool        is = false;
    return c.m.contains(g.self, g.pos[0], is) ? c.give(Value::of(is)) : Did::Raise;
}
Did extended(Call& c) {  // a += b
    const Given        g(c, 1, 1);
    std::vector<Value> more;
    if (g.self.is(Sort::Bytes)) {
        if (!g.pos[0].is(Sort::Bytes)) return c.raise("TypeError", std::string("can't concat ") + c.m.typeName(g.pos[0]) + " to bytearray");
        const std::string s = rawOf(g.pos[0]).text();
        if (rawOf(g.self).size() + s.size() > kLongestData) return c.raise("MemoryError", "these are too many bytes");
        c.m.hold(s.size());
        return rawOf(g.self).all->append(s), c.give(g.self);
    }
    if (!c.m.iterate(g.pos[0], more)) return Did::Raise;
    List& l = *static_cast<List*>(g.self.o);
    c.m.grow(l, more.size());
    return l.v.insert(l.v.end(), more.begin(), more.end()), c.give(g.self);
}

// ---- Comparing and reckoning ----------------------------------------------------------------------------------------------------------------------------------------------
template <int Op>
Did compares(Call& c) {
    const Given    g(c, 1, 1);
    const Value &  a = g.self, &b = g.pos[0];
    const unsigned x = who(a), y = who(b);
    if (!(x & (kRow | kTable | kLook | kNumber | kNumbers | kSpan | kView))) {  // it knows only whether it is the same one
        const bool same = a.t == b.t && (a.t != Value::tObject || a.o == b.o);
        if (x == kThing && Op == kNotEqual)
            if (Value said; c.m.asks(a, "__eq__", {b}, said)) return isUndecided(said) ? c.give(said) : c.give(Value::of(!c.m.truth(said)));
        return (Op == kEqual || Op == kNotEqual) && same ? c.give(Value::of(Op == kEqual)) : undecided(c);
    }
    const bool fits = x == kInt ? y == kInt : x == kFloat ? (y & kNumber) != 0 : x == kNumbers || x == y || ((x & kBytes) && (y & kBytes)) || ((x & (kSet | kLook)) && (y & (kSet | kLook)));
    if (!fits || ((x & (kDict | kSpan | kView)) && Op != kEqual && Op != kNotEqual)) return undecided(c);
    return c.m.compared(Op, a, b, c.out) ? Did::Done : Did::Raise;
}
template <int Op, bool Turned>
Did reckons(Call& c) {
    const Given    g(c, 1, Op == kPow ? 2 : 1);
    const Value    one = Turned ? g.pos[0] : g.self, two = Turned ? g.self : g.pos[0];
    const unsigned x = who(g.self), y = who(g.pos[0]);
    if ((x == kInt && y != kInt) || (x == kFloat && !(y & kNumber)) || ((x & kTable) && x != y)) return undecided(c);
    if (g.n > 1 && !g.pos[1].isNone()) return through(c, "pow", 2);
    if (x == kText && Op == kMod) return c.m.percent(&c.f, static_cast<Str*>(one.o)->s, two, c.out) ? Did::Done : Did::Raise;
    if ((x & kBytes) && Op == kMod) return c.m.percent(&c.f, rawOf(one).text(), two, c.out, &rawOf(one)) ? Did::Done : Did::Raise;
    return c.m.binary(Op, one, two, c.out) ? Did::Done : Did::Raise;
}
template <char Sign>
Did signs(Call& c) {
    const Given g(c, 0, 0);
    const Value v = g.self;
    if constexpr (Sign == '~') {
        return c.give(Value::of(~v.i));
    } else {
        const bool turns = Sign == '-' || (Sign == 'a' && v.real() < 0.0);
        return c.give(v.broken() ? Value::of(turns ? -v.real() : std::fabs(v.real()) == 0.0 && Sign == 'a' ? 0.0 : v.real()) : Value::of(turns ? -v.i : v.i));
    }
}
template <char To>
Did becomes(Call& c) {
    const Given g(c, 0, 0);
    if constexpr (To == 'b') {
        return c.give(Value::of(c.m.truth(g.self)));
    } else if constexpr (To == 'f') {
        return c.give(Value::of(c.m.kept(g.self.real())));
    } else {
        long long n = g.self.i;
        if (g.self.broken() && !c.m.whole(g.self.real(), n)) return Did::Raise;
        return c.give(Value::of(n));
    }
}

// ---- What it is -------------------------------------------------------------------------------------------------------------------------------------------------------------
bool isError(const Machine& m, const Value& v) { return v.is(Sort::Instance) && !m.given(v).nothing(); }
Did  text(Call& c) {  // str(x), without asking a __str__() of its class again
    const Given g(c, 0, 0);
    std::string s;
    if (g.self.is(Sort::Str)) return c.give(g.self);
    if (isError(c.m, g.self)) return c.give(c.m.str(c.m.show(g.self)));
    return c.m.words(c.f, g.self, s, g.self.is(Sort::Instance)) ? c.give(c.m.str(s)) : Did::Raise;
}
Did written(Call& c) {  // repr(x), without asking its __repr__() again
    const Given g(c, 0, 0);
    std::string s;
    if (g.self.is(Sort::Instance)) return c.give(c.m.str(c.m.repr(g.self)));
    return c.m.words(c.f, g.self, s, true) ? c.give(c.m.str(s)) : Did::Raise;
}
Did formatted(Call& c) {
    const Given g(c, 1, 1);
    if (!g.pos[0].is(Sort::Str)) return c.raise("TypeError", std::string("__format__() argument must be str, not ") + c.m.typeName(g.pos[0]));
    const std::string how = static_cast<Str*>(g.pos[0].o)->s;
    std::string       s;
    if (!how.empty() && g.self.is(Sort::Instance)) return c.raise("TypeError", std::string("unsupported format string passed to ") + c.m.typeName(g.self) + ".__format__");
    return (how.empty() ? c.m.words(c.f, g.self, s) : c.m.format(g.self, how, s)) ? c.give(c.m.str(s)) : Did::Raise;
}
Did hashed(Call& c) {
    const Given g(c, 0, 0);
    if (g.self.is(Sort::Instance)) return c.give(Value::of(static_cast<long long>(c.m.address(g.self.o) >> 4)));
    return c.give(Value::of(g.self.whole() ? g.self.i : static_cast<long long>(c.m.hash(g.self))));
}
Did sized(Call& c) {
    const Given g(c, 0, 0);
    return c.give(Value::of(static_cast<long long>(g.self.t == Value::tObject ? 48 + g.self.o->bytes() : 28)));
}
Did rounded(Call& c) { return through(c, "round", 1); }
Did divides(Call& c) { return through(c, "divmod", 1); }
Did backwards(Call& c) { return through(c, "reversed"); }
Did directory(Call& c) { return through(c, "dir"); }
Did nothing(Call& c) { return c.nothing(); }
Did binds(Call& c) {  // f.__get__(object, class): the function as a method of this object
    const Given g(c, 1, 2);
    if (g.pos[0].isNone()) return c.give(g.self);
    Bound* const b = c.m.make<Bound>();
    c.out          = Value::of(static_cast<Object*>(b));
    b->self = g.pos[0], b->fn = g.self;
    return Did::Done;
}

// ---- Attributes, and new things ------------------------------------------------------------------------------------------------------------------------------------------------
int nameIn(Call& c, const Value& v) {
    if (!v.is(Sort::Str)) throw Trouble{"TypeError", std::string("attribute name must be string, not '") + c.m.typeName(v) + "'"};
    return c.m.name(static_cast<Str*>(v.o)->s);
}
Did attributeSet(Call& c) {
    const Given g(c, 2, 2);
    Did         did;
    return !c.m.setAttribute(c.f, g.self, nameIn(c, g.pos[0]), g.pos[1], did) ? Did::Raise : did == Did::Again ? did : c.nothing();
}
Did attributeDropped(Call& c) {
    const Given g(c, 1, 1);
    return c.m.dropAttribute(g.self, nameIn(c, g.pos[0])) ? c.nothing() : Did::Raise;
}
Did attributeGiven(Call& c) {
    const Given g(c, 1, 1);
    return c.m.attributeOf(c.f, g.self, nameIn(c, g.pos[0]), c.out);
}
Did newborn(Call& c) {  // object.__new__(cls)
    const int at = c.self.nothing() ? 0 : -1;
    if (at == 0 && (c.n < 1 || !c.pos[0].is(Sort::Class))) return c.raise("TypeError", "object.__new__(X): X must be a class");
    const Value cls = at == 0 ? c.pos[0] : c.self;
    Instance*   x   = c.m.make<Instance>();
    const Value held = Value::of(static_cast<Object*>(x));
    Value       base;
    x->cls = cls;
    if (!cls.is(Sort::Class)) return c.raise("TypeError", "object.__new__(X): X must be a class");
    if (builtin(c.m, c.m.name("BaseException"), base) && c.m.subclass(cls, base)) x->attrs.emplace_back(c.m.name("args"), c.m.list(std::vector<Value>(c.pos + at + 1, c.pos + c.n), Sort::Tuple));
    return c.give(held);
}
// What an __init__() does that is built in: an exception keeps what it is given.
Did begun(Call& c) {
    const Given g(c, 0, 1000000);
    if (!g.self.is(Sort::Instance)) return c.nothing();
    Instance& x = *static_cast<Instance*>(g.self.o);
    Value     base;
    builtin(c.m, c.m.name("BaseException"), base);
    if (!c.m.subclass(x.cls, base)) {
        const int born = c.m.name("__new__");  // (that has had them already)
        if (g.n > 0)
            for (const Class* k : lineOf(x.cls))
                if (std::any_of(k->attrs.begin(), k->attrs.end(), [born](const auto& a) { return a.first == born; })) return c.nothing();
        return g.n ? c.raise("TypeError", "object.__init__() takes exactly one argument (the instance to initialize)") : c.nothing();
    }
    const int   args = c.m.name("args");
    const Value all  = c.m.list(std::vector<Value>(g.pos, g.pos + g.n), Sort::Tuple);
    for (auto& [k, v] : x.attrs)
        if (k == args) return v = all, c.nothing();
    x.attrs.emplace_back(args, all);
    return c.nothing();
}

const struct Method {
    const char* name;
    NativeFn    fn;
    unsigned    whose;
} kMethods[] = {
    {"__len__", lengthOf, kRow | kTable | kSpan | kView | kNumbers | kLook | kParts}, {"__iter__", iterOf, kRow | kTable | kLook | kParts | kSpan | kView | kNumbers | kGiver | kIter | kLines}, {"__next__", nextOne, kIter | kLines},
    {"__getitem__", itemOf, kRow | kDict | kSpan | kView | kNumbers}, {"__setitem__", itemSet, kList | kDict | kChanging | kQueue | kView | kNumbers}, {"__delitem__", itemDropped, kList | kDict | kChanging | kQueue},
    {"__contains__", holds, kRow | kTable | kSpan | kNumbers | kLook}, {"__reversed__", backwards, kList | kDict | kSpan | kQueue | kLook | kParts}, {"__iadd__", extended, kList | kChanging | kQueue},
    {"__eq__", compares<kEqual>, kEverything}, {"__ne__", compares<kNotEqual>, kEverything}, {"__lt__", compares<kLess>, kEverything}, {"__le__", compares<kLessEqual>, kEverything},
    {"__gt__", compares<kGreater>, kEverything}, {"__ge__", compares<kGreaterEqual>, kEverything},
    {"__add__", reckons<kAdd, false>, kRow | kNumber | kNumbers}, {"__radd__", reckons<kAdd, true>, kNumber | kNumbers}, {"__sub__", reckons<kSub, false>, kNumber | kNumbers | kSet | kLook},
    {"__rsub__", reckons<kSub, true>, kNumber | kNumbers | kSet | kLook}, {"__mul__", reckons<kMul, false>, kRow | kNumber | kNumbers}, {"__rmul__", reckons<kMul, true>, kRow | kNumber | kNumbers},
    {"__truediv__", reckons<kDiv, false>, kNumber | kNumbers}, {"__rtruediv__", reckons<kDiv, true>, kNumber | kNumbers}, {"__floordiv__", reckons<kFloor, false>, kNumber | kNumbers},
    {"__rfloordiv__", reckons<kFloor, true>, kNumber | kNumbers}, {"__mod__", reckons<kMod, false>, kNumber | kNumbers | kText | kBytes}, {"__rmod__", reckons<kMod, true>, kNumber | kNumbers},
    {"__pow__", reckons<kPow, false>, kNumber | kNumbers}, {"__rpow__", reckons<kPow, true>, kNumber | kNumbers}, {"__and__", reckons<kAnd, false>, kInt | kNumbers | kSet | kLook},
    {"__rand__", reckons<kAnd, true>, kInt | kNumbers | kSet | kLook}, {"__or__", reckons<kOr, false>, kInt | kNumbers | kTable | kLook}, {"__ror__", reckons<kOr, true>, kInt | kNumbers | kTable | kLook},
    {"__xor__", reckons<kXor, false>, kInt | kNumbers | kSet | kLook}, {"__rxor__", reckons<kXor, true>, kInt | kNumbers | kSet | kLook}, {"__lshift__", reckons<kShl, false>, kInt | kNumbers},
    {"__rlshift__", reckons<kShl, true>, kInt | kNumbers}, {"__rshift__", reckons<kShr, false>, kInt | kNumbers}, {"__rrshift__", reckons<kShr, true>, kInt | kNumbers},
    {"__neg__", signs<'-'>, kNumber}, {"__pos__", signs<'+'>, kNumber}, {"__abs__", signs<'a'>, kNumber}, {"__invert__", signs<'~'>, kInt}, {"__bool__", becomes<'b'>, kNumber | kNone | kSpan},
    {"__int__", becomes<'i'>, kNumber}, {"__trunc__", becomes<'i'>, kNumber}, {"__index__", becomes<'i'>, kInt}, {"__float__", becomes<'f'>, kNumber}, {"__round__", rounded, kNumber}, {"__divmod__", divides, kNumber},
    {"__str__", text, kEverything}, {"__repr__", written, kEverything}, {"__format__", formatted, kEverything}, {"__hash__", hashed, kEverything & ~(kList | kTable | kChanging | kQueue | kLook)},
    {"__sizeof__", sized, kEverything}, {"__dir__", directory, kEverything}, {"__setattr__", attributeSet, kEverything}, {"__delattr__", attributeDropped, kEverything},
    {"__getattribute__", attributeGiven, kEverything}, {"__init__", begun, kEverything}, {"__new__", newborn, kEverything}, {"__init_subclass__", nothing, kEverything}, {"__subclasshook__", undecided, kEverything}};

Value table(Machine& m, const std::vector<std::pair<int, Value>>& all, const Value& whose = Value()) {
    Dict* const d    = m.make<Dict>();
    const Value held = Value::of(static_cast<Object*>(d));
    for (const auto& [k, v] : all)
        if (const std::string n = m.nameOf(k); whose.nothing() || (n != "__name__" && n != "__qualname__" && n != "__doc__" && n != "__module__" && n != "__annotations__")) m.store(*d, m.str(n), v);
    d->whose = whose;
    return held;
}
Value codeOf(Machine& m, const Code& code) {  // f.__code__
    Instance* const    x    = m.make<Instance>();
    const Value        held = Value::of(static_cast<Object*>(x));
    std::vector<Value> names;
    for (const int k : code.paramNames) names.push_back(m.str(m.nameOf(k)));
    for (const int k : code.rests) names.push_back(m.str(m.nameOf(k)));
    x->cls = m.kind("code");
    x->attrs.emplace_back(m.name("co_name"), m.str(code.name.substr(code.name.rfind('.') + 1)));
    x->attrs.emplace_back(m.name("co_argcount"), Value::of(code.params));
    x->attrs.emplace_back(m.name("co_kwonlyargcount"), Value::of(code.only));
    x->attrs.emplace_back(m.name("co_varnames"), m.list(std::move(names), Sort::Tuple));
    x->attrs.emplace_back(m.name("co_flags"), Value::of((code.rest ? 4 : 0) | (code.more ? 8 : 0) | (code.gives == 1 ? 32 : code.gives == 2 ? 128 : 0)));
    x->attrs.emplace_back(m.name("co_firstlineno"), Value::of(code.lines.empty() ? 0 : *std::max_element(code.lines.begin(), code.lines.begin() + 1)));
    return held;
}
bool ofFunction(Machine& m, const Value& of, const std::string& name, Value& out) {
    const Func& f    = *static_cast<Func*>(of.o);
    const Code& code = m.program.code[static_cast<size_t>(f.code)];
    if (name == "__doc__") return out = code.doc.nothing() ? Value::none() : code.doc, true;
    if (name == "__qualname__") return out = m.str(code.name), true;
    if (name == "__module__") return out = m.str(m.moduleOf(f.code)), true;
    if (name == "__code__") return out = codeOf(m, code), true;
    if (name == "__dict__") return out = table(m, f.attrs, of), true;
    if (name != "__defaults__" && name != "__kwdefaults__") return false;
    const size_t only = static_cast<size_t>(code.only), plain = f.defaults.size() - std::min(only, f.defaults.size());
    if (name == "__defaults__") return out = plain == 0 ? Value::none() : m.list(std::vector<Value>(f.defaults.begin(), f.defaults.begin() + static_cast<std::ptrdiff_t>(plain)), Sort::Tuple), true;
    std::vector<std::pair<int, Value>> all;
    for (size_t k = 0; k < only && plain + k < f.defaults.size(); ++k)
        if (!f.defaults[plain + k].nothing()) all.emplace_back(code.paramNames[static_cast<size_t>(code.params) + k], f.defaults[plain + k]);
    return out = all.empty() ? Value::none() : table(m, all), true;
}

}  // namespace

bool isUndecided(const Value& v) { return v.is(Sort::Native) && std::strcmp(static_cast<Native*>(v.o)->name, "NotImplemented") == 0; }
bool isType(const Value& v) {
    static const char* const kTypes[] = {"int", "float", "complex", "str", "bool", "list", "tuple", "dict", "set", "frozenset", "bytes", "bytearray", "memoryview", "range", "type", "slice", "property", "staticmethod",
                                         "classmethod", "enumerate", "zip", "map", "filter", "reversed", "super"};
    if (!v.is(Sort::Native)) return v.is(Sort::Class);
    const char* const n = static_cast<Native*>(v.o)->name;
    return std::strncmp(n, "numpy.", 6) == 0 || std::any_of(std::begin(kTypes), std::end(kTypes), [n](const char* k) { return std::strcmp(k, n) == 0; });
}
// isinstance([], collections.abc.Iterable): what has certain methods (_abc_has), or is one of certain types (_abc_are).
bool fitsAbstract(Machine& m, const Value& v, const Class& k) {
    for (const auto& [id, what] : std::vector<std::pair<int, Value>>(k.attrs)) {
        const std::string n = m.nameOf(id);
        if ((n != "_abc_has" && n != "_abc_are") || !what.is(Sort::Tuple)) continue;
        const std::vector<Value> all = static_cast<List*>(what.o)->v;
        if (n == "_abc_are") return std::any_of(all.begin(), all.end(), [&](const Value& t) { return t.is(Sort::Native) && std::strcmp(static_cast<Native*>(t.o)->name, m.typeName(v)) == 0; });
        return std::all_of(all.begin(), all.end(), [&](const Value& t) {
            const std::string s = t.is(Sort::Str) ? static_cast<Str*>(t.o)->s : "";
            if (const Value* const fn = v.is(Sort::Instance) ? m.own(v, s.c_str()) : nullptr) return !fn->isNone();
            if (v.is(Sort::Instance) && s != "__hash__") return false;
            Value      got;
            const bool is = m.attribute(v, m.name(s), got) && !got.isNone();
            return m.thrown_ = Value(), is;
        });
    }
    return false;
}
bool unionOf(Machine& m, const Value& a, const Value& b, Value& result) {
    if ((!isType(a) && !isType(b)) || !ofTypes(a) || !ofTypes(b)) return false;
    std::vector<Value> all;
    for (const Value* const v : {&a, &b}) {
        if (v->is(Sort::Tuple)) all.insert(all.end(), static_cast<List*>(v->o)->v.begin(), static_cast<List*>(v->o)->v.end());
        else all.push_back(*v);
    }
    return result = m.list(std::move(all), Sort::Tuple), true;
}

// What an attribute with two underscores is that nobody has written down.
bool specialAttribute(Machine& m, const Value& of, const std::string& name, Value& out) {
    if (name.size() < 5 || name[0] != '_' || name[1] != '_' || m.language != Language::Python) return false;
    if (of.is(Sort::Bound)) {
        const Bound& b = *static_cast<Bound*>(of.o);
        if (name == "__self__") return out = b.self, true;
        if (name == "__func__") return out = b.fn, true;
        if (const Gadget* const g = b.self.is(Sort::Gadget) ? static_cast<Gadget*>(b.self.o) : nullptr; g && g->thing == Thing::Outer && (name == "__name__" || name == "__qualname__") && g->call[0].is(Sort::Str))
            return out = g->call[0], true;
        if (name == "__name__" || name == "__doc__" || name == "__qualname__" || name == "__module__" || name == "__code__" || name == "__defaults__" || name == "__kwdefaults__" || name == "__dict__" ||
            name == "__wrapped__" || name == "__annotations__")
            return m.attribute(b.fn, m.name(name), out);
    }
    if (name == "__annotations__") {
        if (of.is(Sort::Instance)) return specialAttribute(m, static_cast<Instance*>(of.o)->cls, name, out);
        const auto space = [&m](int code) { return code < 0 || m.moduleOf(code) == "__main__" ? std::string() : m.moduleOf(code); };
        if (of.is(Sort::Class)) {
            Class& c = *static_cast<Class*>(of.o);
            if (c.code < 0) return false;
            if (!c.hinted) out = m.hinted(c.hints, space(c.code)), c.hints = out, c.hinted = true;
            return out = c.hints, true;
        }
        if (!of.is(Sort::Func)) return false;
        Func& f = *static_cast<Func*>(of.o);
        if (f.code < 0) return false;
        for (const auto& [k, v] : f.attrs)
            if (m.nameOf(k) == "__wrapped__") return m.attribute(Value(v), m.name(name), out);
        out = m.hinted(m.program.code[static_cast<size_t>(f.code)].hints, space(f.code));
        return f.attrs.emplace_back(m.name(name), out), true;
    }
    if (of.is(Sort::Func) && ofFunction(m, of, name, out)) return true;
    if (of.is(Sort::Func) && name == "__get__") {
        Bound* const b = m.make<Bound>();
        out            = Value::of(static_cast<Object*>(b));
        b->self = of, b->fn = Value::of(static_cast<Object*>(m.make<Native>(binds, "__get__")));
        return true;
    }
    if (isType(of) && (name == "__bases__" || name == "__mro__")) {
        const Class* const c = of.is(Sort::Class) ? static_cast<Class*>(of.o) : nullptr;
        std::vector<Value> all;
        Value              more;
        if (name == "__mro__") all.push_back(of);
        if (c) all.insert(all.end(), name == "__mro__" ? c->line.begin() : c->bases.begin(), name == "__mro__" ? c->line.end() : c->bases.end());
        else if (std::strcmp(static_cast<Native*>(of.o)->name, "bool") == 0 && builtin(m, m.name("int"), more)) all.push_back(more);
        if (!(c && c->name == "object") && builtin(m, m.name("object"), more) && (name == "__mro__" || all.empty())) all.push_back(more);
        return out = m.list(std::move(all), Sort::Tuple), true;
    }
    const unsigned is = who(of), type = of.is(Sort::Native) ? whoIs(static_cast<Native*>(of.o)->name) : 0;
    if (name == "__class__") return out = m.kindOf(of), true;
    if (name == "__call__") return is == kCallable && (out = of, true);
    if (name == "__doc__") return out = Value::none(), true;
    if (name == "__self__" && of.is(Sort::Native)) return out = Value::none(), true;
    if (name == "__qualname__" && (of.is(Sort::Class) || of.is(Sort::Native) || of.is(Sort::Gen))) return m.attribute(of, m.name("__name__"), out);
    if (name == "__name__" && of.is(Sort::Gen)) {
        const std::string& s = m.program.code[static_cast<size_t>(static_cast<Gen*>(of.o)->frame.code)].name;
        return out = m.str(s.substr(s.rfind('.') + 1)), true;
    }
    if (name == "__module__") {
        const Value cls = of.is(Sort::Instance) ? static_cast<Instance*>(of.o)->cls : of;
        if (cls.is(Sort::Class)) return out = m.str(static_cast<Class*>(cls.o)->code < 0 ? "builtins" : m.moduleOf(static_cast<Class*>(cls.o)->code)), true;
        if (of.is(Sort::Native)) return out = m.str("builtins"), true;
        return false;
    }
    if (name == "__hash__" && ((type ? type : is) & (kList | kTable | kChanging | kQueue | kLook))) return out = Value::none(), true;
    const bool     free = type != 0 || of.is(Sort::Class);  // int.__add__: whose it is comes with the arguments
    const unsigned whose = type ? type : of.is(Sort::Class) ? static_cast<unsigned>(kThing) : is;
    for (const Method& k : kMethods) {
        if (!(k.whose & whose) || name != k.name) continue;
        const Value fn = Value::of(static_cast<Object*>(m.make<Native>(k.fn, k.name)));
        if (free) return out = fn, true;
        Bound* const b = m.make<Bound>();
        out            = Value::of(static_cast<Object*>(b));
        b->self = of, b->fn = fn;
        return true;
    }
    return false;
}

}  // namespace ckt
