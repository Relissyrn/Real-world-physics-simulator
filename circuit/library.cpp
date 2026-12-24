// =============================================================================
//  circuit/library.cpp  -  what Python brings along: functions, methods, modules
// =============================================================================
//  What has to do with pins (gpiozero, RPi.GPIO, machine, Arduino) is in
//  gadgets.cpp.
// =============================================================================
#include "machine.hpp"

#include <algorithm>
#include <cstdlib>
#include <set>

namespace ckt {

Value number(double x, char kind) { return kind == 'b' ? Value::of(x != 0.0) : kind == 'i' ? Value::of(static_cast<long long>(x)) : Value::of(x); }

namespace {

constexpr double kPi = 3.14159265358979323846;

std::string&        text(const Value& v) { return static_cast<Str*>(v.o)->s; }
std::vector<Value>& items(const Value& v) { return static_cast<List*>(v.o)->v; }
bool                isText(const Value* v) { return v && v->is(Sort::Str); }
bool                isCall(const Value* v) { return v && (v->is(Sort::Func) || v->is(Sort::Native) || v->is(Sort::Bound) || v->is(Sort::Class)); }

Did needs(Call& c, const char* what) { return c.raise("TypeError", std::string(what)); }

// ---- Values from values ------------------------------------------------------------------------------------------------------
std::string trimmed(const std::string& s, const char* which = " \t\r\n") {
    const size_t a = s.find_first_not_of(which), b = s.find_last_not_of(which);
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

Did toInt(Call& c) {
    const Value* v = c.get(0, "x");
    if (!v) return c.give(Value::of(0));
    if (v->t == Value::tFloat) {
        if (!std::isfinite(v->f)) return c.raise("ValueError", "cannot convert this float to an integer: " + floatText(v->f));
        if (std::fabs(v->f) > 9.2e18) return c.raise("OverflowError", "whole numbers end at 9.2e18 here");
        return c.give(Value::of(static_cast<long long>(v->f)));
    }
    if (v->whole()) return c.give(Value::of(v->i));
    if (!isText(v)) return needs(c, "int() needs a number or a text");
    std::string s;
    for (char k : trimmed(text(*v)))
        if (k != '_') s += k;
    int base = static_cast<int>(c.whole(1, "base", 10));
    if (base == 0 || base == 16 || base == 2) {
        const size_t sign = !s.empty() && (s[0] == '-' || s[0] == '+') ? 1 : 0;
        if (s.size() > sign + 1 && s[sign] == '0' && std::strchr("xXbB", s[sign + 1])) {
            const int own = (s[sign + 1] | 32) == 'x' ? 16 : 2;
            if (base == 0 || base == own) base = own, s.erase(sign, 2);
        } else if (base == 0) {
            base = 10;
        }
    }
    char*           end = nullptr;
    const long long n   = s.empty() || base < 2 || base > 36 ? 0 : std::strtoll(s.c_str(), &end, base);
    if (!end || *end) return c.raise("ValueError", "invalid literal for int() with base " + std::to_string(base) + ": " + c.m.repr(*v));
    return c.give(Value::of(n));
}
Did toFloat(Call& c) {
    const Value* v = c.get(0, "x");
    if (!v) return c.give(Value::of(0.0));
    if (v->number()) return c.give(Value::of(v->real()));
    if (!isText(v)) return needs(c, "float() needs a number or a text");
    const std::string s   = trimmed(text(*v));
    char*             end = nullptr;
    const double      x   = s.empty() ? 0.0 : std::strtod(s.c_str(), &end);
    if (!end || *end || s.find_first_of("xX") != std::string::npos) return c.raise("ValueError", "could not convert string to float: " + c.m.repr(*v));
    return c.give(Value::of(x));
}
Did toText(Call& c) {
    std::string s;
    return c.n > 0 && !c.m.words(c.f, c.pos[0], s) ? Did::Raise : c.give(c.m.str(s));
}
Did toBool(Call& c) { return c.give(Value::of(c.n > 0 && c.m.truth(c.pos[0]))); }
template <Sort S>
Did toList(Call& c) {
    std::vector<Value> v;
    if (c.n > 0 && !c.m.iterate(c.pos[0], v)) return Did::Raise;
    return c.give(c.m.list(std::move(v), S));
}
Value* find(Dict& d, const Value& key, const Machine& m) {
    for (auto& [k, v] : d.v)
        if (m.equal(k, key)) return &v;
    return nullptr;
}
void put(Dict& d, const Value& key, const Value& v, const Machine& m) {
    if (Value* old = find(d, key, m)) *old = v;
    else d.v.emplace_back(key, v);
}
bool fill(Call& c, Dict& d) {
    if (c.n > 0) {
        if (c.pos[0].is(Sort::Dict)) {
            const auto from = static_cast<Dict*>(c.pos[0].o)->v;
            for (const auto& [k, v] : from) put(d, k, v, c.m);
        } else {
            std::vector<Value> pairs;
            if (!c.m.iterate(c.pos[0], pairs)) return false;
            for (const Value& p : pairs) {
                std::vector<Value> two;
                if (!c.m.iterate(p, two)) return false;
                if (two.size() != 2) return needs(c, "dict() needs pairs of a key and a value"), false;
                put(d, two[0], two[1], c.m);
            }
        }
    }
    if (c.names)
        for (size_t i = 0; i < c.names->size(); ++i) put(d, c.m.str(c.m.nameOf((*c.names)[i])), c.pos[c.n + static_cast<int>(i)], c.m);
    return true;
}
Did toDict(Call& c) {
    Dict*       d    = c.m.make<Dict>();
    const Value held = Value::of(static_cast<Object*>(d));
    return fill(c, *d) ? c.give(held) : Did::Raise;
}

// ---- Built-in functions ------------------------------------------------------------------------------------------------------------
Did fPrint(Call& c) {
    const Value *sep = c.get(-1, "sep"), *end = c.get(-1, "end");
    const std::string        between = isText(sep) ? text(*sep) : " ", last = isText(end) ? text(*end) : "\n";
    const std::vector<Value> all(c.pos, c.pos + c.n);  // (a __str__ of the program's own may move the stack)
    std::string              s, one;
    for (int i = 0; i < c.n; ++i) {
        if (!c.m.words(c.f, all[static_cast<size_t>(i)], one)) return Did::Raise;
        s += (i > 0 ? between : "") + one;
    }
    s += last;
    c.m.print(s);
    c.f.clock += 2e-5;
    return c.nothing();
}
Did fInput(Call& c) {
    if (c.f.stage == 0) {
        if (c.n > 0) c.m.print(c.m.show(c.pos[0]));
        c.f.stage = 1;
    }
    const size_t end = c.m.typed.find('\n');
    if (end == std::string::npos) return waits(c.m, c.f, kForever), Did::Again;
    const std::string line = c.m.typed.substr(0, end);
    c.m.typed.erase(0, end + 1);
    c.m.print(line + "\n");
    c.f.stage = 0;
    return c.give(c.m.str(line));
}
Did fLen(Call& c) {
    long long n;
    if (c.n != 1) return needs(c, "len() takes exactly one argument");
    if (!c.m.length(c.pos[0], n)) return needs(c, (std::string("object of type '") + c.m.typeName(c.pos[0]) + "' has no len()").c_str());
    return c.give(Value::of(n));
}
Did fRange(Call& c) {
    for (int i = 0; i < c.n; ++i)
        if (!c.pos[i].whole()) return needs(c, (std::string("range() needs whole numbers, not '") + c.m.typeName(c.pos[i]) + "'").c_str());
    if (c.n < 1 || c.n > 3) return needs(c, "range() takes 1 to 3 arguments");
    const long long a = c.n > 1 ? c.pos[0].i : 0, b = c.n > 1 ? c.pos[1].i : c.pos[0].i, by = c.n > 2 ? c.pos[2].i : 1;
    if (by == 0) return c.raise("ValueError", "range() arg 3 must not be zero");
    return c.give(Value::of(static_cast<Object*>(c.m.make<Range>(a, b, by))));
}
Did fAbs(Call& c) {
    if (c.n != 1 || !c.pos[0].number()) return needs(c, "abs() needs one number");
    return c.give(c.pos[0].t == Value::tFloat ? Value::of(std::fabs(c.pos[0].f)) : Value::of(c.pos[0].i < 0 ? -c.pos[0].i : c.pos[0].i));
}
Did fRound(Call& c) {
    const Value *v = c.get(0, "number"), *digits = c.get(1, "ndigits");
    if (!v || !v->number()) return needs(c, "round() needs a number");
    if (digits && !digits->isNone()) {
        const int n = static_cast<int>(std::clamp(digits->i, -20ll, 20ll));
        if (n >= 0) {
            if (v->whole()) return c.give(Value::of(v->i));
            char b[400];
            std::snprintf(b, sizeof b, "%.*f", n, v->f);
            return c.give(Value::of(std::strtod(b, nullptr)));
        }
        const double p = std::pow(10.0, -n), x = std::nearbyint(v->real() / p) * p;
        return c.give(v->whole() ? Value::of(static_cast<long long>(x)) : Value::of(x));
    }
    if (v->whole()) return c.give(Value::of(v->i));
    if (!std::isfinite(v->f) || std::fabs(v->f) > 9.2e18) return c.raise("ValueError", "cannot round this to a whole number: " + floatText(v->f));
    return c.give(Value::of(static_cast<long long>(std::nearbyint(v->f))));  // (to the even one, as Python does)
}
template <int Op>
Did fBest(Call& c) {
    std::vector<Value> v;
    if (c.n == 1) {
        if (!c.m.iterate(c.pos[0], v)) return Did::Raise;
    } else {
        v.assign(c.pos, c.pos + c.n);
    }
    const Value *otherwise = c.get(-1, "default"), *by = c.get(-1, "key");
    if (v.empty()) return otherwise ? c.give(*otherwise) : c.raise("ValueError", std::string(Op == kLess ? "min" : "max") + "() of nothing at all");
    const Value key = by ? *by : Value::none();
    Value       best = v[0], bestKey = v[0];
    if (isCall(&key) && !c.m.callNow(c.f, key, {v[0]}, bestKey)) return Did::Raise;
    for (size_t i = 1; i < v.size(); ++i) {
        Value k = v[i];
        if (isCall(&key) && !c.m.callNow(c.f, key, {v[i]}, k)) return Did::Raise;
        bool better;
        if (!c.m.compare(Op, k, bestKey, better)) return Did::Raise;
        if (better) best = v[i], bestKey = k;
    }
    return c.give(best);
}
Did fSum(Call& c) {
    std::vector<Value> v;
    if (c.n < 1 || !c.m.iterate(c.pos[0], v)) return c.n < 1 ? needs(c, "sum() needs a list") : Did::Raise;
    const Value* start = c.get(1, "start");
    Value        sum   = start ? *start : Value::of(0);
    for (const Value& x : v) {
        Value next;
        if (!c.m.binary(kAdd, sum, x, next)) return Did::Raise;
        sum = next;
    }
    return c.give(sum);
}
// Puts a list in order; false: two of them cannot be compared, or the key's function has failed.
bool order(Call& c, std::vector<Value>& v) {
    const Value *by = c.get(-1, "key"), key = by ? *by : Value::none();
    const bool   down = c.yes(-1, "reverse", false);
    std::vector<std::pair<Value, Value>> all;
    for (const Value& x : v) {
        Value k = x;
        if (isCall(&key) && !c.m.callNow(c.f, key, {x}, k)) return false;
        all.emplace_back(k, x);
    }
    bool fine = true;
    std::stable_sort(all.begin(), all.end(), [&](const auto& a, const auto& b) {
        bool less = false;
        if (fine) fine = c.m.compare(down ? kGreater : kLess, a.first, b.first, less);
        return fine && less;
    });
    if (!fine) return false;
    for (size_t i = 0; i < v.size(); ++i) v[i] = all[i].second;
    return true;
}
Did fSorted(Call& c) {
    std::vector<Value> v;
    if (c.n < 1) return needs(c, "sorted() needs a list");
    if (!c.m.iterate(c.pos[0], v) || !order(c, v)) return Did::Raise;
    return c.give(c.m.list(std::move(v)));
}
Did fReversed(Call& c) {
    std::vector<Value> v;
    if (c.n < 1 || !c.m.iterate(c.pos[0], v)) return c.n < 1 ? needs(c, "reversed() needs a list") : Did::Raise;
    std::reverse(v.begin(), v.end());
    return c.give(c.m.list(std::move(v)));
}
Did fEnumerate(Call& c) {
    std::vector<Value> v;
    if (c.n < 1 || !c.m.iterate(c.pos[0], v)) return c.n < 1 ? needs(c, "enumerate() needs a list") : Did::Raise;
    long long i = c.whole(1, "start", 0);
    for (Value& x : v) x = c.m.list({Value::of(i++), x}, Sort::Tuple);
    return c.give(c.m.list(std::move(v)));
}
Did fZip(Call& c) {
    std::vector<std::vector<Value>> all(static_cast<size_t>(c.n));
    size_t                          least = c.n > 0 ? static_cast<size_t>(-1) : 0;
    for (int i = 0; i < c.n; ++i) {
        if (!c.m.iterate(c.pos[i], all[static_cast<size_t>(i)])) return Did::Raise;
        least = std::min(least, all[static_cast<size_t>(i)].size());
    }
    std::vector<Value> v;
    for (size_t k = 0; k < least; ++k) {
        std::vector<Value> one;
        for (const auto& a : all) one.push_back(a[k]);
        v.push_back(c.m.list(std::move(one), Sort::Tuple));
    }
    return c.give(c.m.list(std::move(v)));
}
template <bool Filter>
Did fMap(Call& c) {
    if (c.n < 2) return needs(c, "a function and a list are needed");
    const Value        fn = c.pos[0];
    std::vector<Value> v, all;
    if (!c.m.iterate(c.pos[1], v)) return Did::Raise;
    std::vector<Value> second;
    const bool         two = !Filter && c.n > 2;
    if constexpr (!Filter) {
        if (two && !c.m.iterate(c.pos[2], second)) return Did::Raise;
    }
    for (size_t i = 0; i < v.size() && (!two || i < second.size()); ++i) {
        Value r = v[i];
        if (!(Filter && fn.isNone()) && !c.m.callNow(c.f, fn, two ? std::vector<Value>{v[i], second[i]} : std::vector<Value>{v[i]}, r)) return Did::Raise;
        if (!Filter) all.push_back(r);
        else if (c.m.truth(r)) all.push_back(v[i]);
    }
    return c.give(c.m.list(std::move(all)));
}
template <bool All>
Did fEvery(Call& c) {
    std::vector<Value> v;
    if (c.n < 1 || !c.m.iterate(c.pos[0], v)) return c.n < 1 ? needs(c, "a list is needed") : Did::Raise;
    bool r = All;
    for (const Value& x : v) r = All ? r && c.m.truth(x) : r || c.m.truth(x);
    return c.give(Value::of(r));
}
Did fDivmod(Call& c) {
    Value q, r;
    if (c.n != 2) return needs(c, "divmod() needs two numbers");
    if (!c.m.binary(kFloor, c.pos[0], c.pos[1], q) || !c.m.binary(kMod, c.pos[0], c.pos[1], r)) return Did::Raise;
    return c.give(c.m.list({q, r}, Sort::Tuple));
}
Did fPow(Call& c) {
    Value p;
    if (c.n < 2) return needs(c, "pow() needs two numbers");
    if (!c.m.binary(kPow, c.pos[0], c.pos[1], p)) return Did::Raise;
    return c.give(p);
}
Did fChr(Call& c) {
    const long long n = c.whole(0, "i", -1);
    if (n < 0 || n > 0x10FFFF) return c.raise("ValueError", "chr() needs a number from 0 to 0x10ffff");
    std::string s;
    const auto  u = static_cast<unsigned long>(n);
    if (u < 0x80) s += static_cast<char>(u);
    else if (u < 0x800) s += static_cast<char>(0xC0 | (u >> 6)), s += static_cast<char>(0x80 | (u & 63));
    else if (u < 0x10000) s += static_cast<char>(0xE0 | (u >> 12)), s += static_cast<char>(0x80 | ((u >> 6) & 63)), s += static_cast<char>(0x80 | (u & 63));
    else s += static_cast<char>(0xF0 | (u >> 18)), s += static_cast<char>(0x80 | ((u >> 12) & 63)), s += static_cast<char>(0x80 | ((u >> 6) & 63)), s += static_cast<char>(0x80 | (u & 63));
    return c.give(c.m.str(s));
}
Did fOrd(Call& c) {
    if (c.n != 1 || !isText(&c.pos[0]) || text(c.pos[0]).empty()) return needs(c, "ord() needs one character");
    const std::string& s = text(c.pos[0]);
    const auto         b = static_cast<unsigned char>(s[0]);
    long long          u = b < 0x80 ? b : b < 0xE0 ? b & 31 : b < 0xF0 ? b & 15 : b & 7;
    size_t             i = 1;
    for (; i < s.size() && (s[i] & 0xC0) == 0x80; ++i) u = u << 6 | (s[i] & 63);
    if (i < s.size()) return needs(c, "ord() needs one character, not several");
    return c.give(Value::of(u));
}
template <char T>
Did fBased(Call& c) {
    if (c.n != 1 || !c.pos[0].whole()) return needs(c, "a whole number is needed");
    bool ok;
    return c.give(c.m.str(c.m.format(Value::of(c.pos[0].i), std::string("#") + T, ok)));
}
Did fRepr(Call& c) { return c.n == 1 ? c.give(c.m.str(c.m.repr(c.pos[0]))) : needs(c, "repr() needs one value"); }
Did fFormat(Call& c) {
    if (c.n < 1) return needs(c, "format() needs a value");
    bool              ok;
    const std::string s = c.m.format(c.pos[0], c.n > 1 && isText(&c.pos[1]) ? text(c.pos[1]) : "", ok);
    return ok ? c.give(c.m.str(s)) : c.raise("ValueError", "this format does not suit the value");
}
Did fCallable(Call& c) { return c.give(Value::of(c.n > 0 && isCall(&c.pos[0]))); }
Did fExit(Call& c) { return c.raise("SystemExit", ""); }
Did fHasattr(Call& c) {
    Value v;
    if (c.n != 2 || !isText(&c.pos[1])) return needs(c, "hasattr() needs a thing and a name");
    const bool has = c.m.attribute(c.pos[0], c.m.name(text(c.pos[1])), v);
    c.m.thrown_    = Value();
    return c.give(Value::of(has));
}
Did fGetattr(Call& c) {
    Value v;
    if (c.n < 2 || !isText(&c.pos[1])) return needs(c, "getattr() needs a thing and a name");
    if (c.m.attribute(c.pos[0], c.m.name(text(c.pos[1])), v)) return c.give(v);
    if (c.n < 3) return Did::Raise;
    c.m.thrown_ = Value();
    return c.give(c.pos[2]);
}
Did fSuper(Call& c) { return c.raise("RuntimeError", "super() can only be used in a method of a class, followed by a dot and a name"); }

Did fType(Call& c);
Did fSet(Call& c);
Did fIsinstance(Call& c);

struct Named {
    const char* name;
    NativeFn    fn;
};
const Named kFunctions[] = {
    {"print", fPrint}, {"input", fInput}, {"len", fLen}, {"range", fRange}, {"int", toInt}, {"float", toFloat}, {"str", toText}, {"bool", toBool}, {"list", toList<Sort::List>},
    {"tuple", toList<Sort::Tuple>}, {"dict", toDict}, {"abs", fAbs}, {"round", fRound}, {"min", fBest<kLess>}, {"max", fBest<kGreater>}, {"sum", fSum}, {"sorted", fSorted},
    {"reversed", fReversed}, {"enumerate", fEnumerate}, {"zip", fZip}, {"map", fMap<false>}, {"filter", fMap<true>}, {"any", fEvery<false>}, {"all", fEvery<true>}, {"divmod", fDivmod},
    {"pow", fPow}, {"chr", fChr}, {"ord", fOrd}, {"hex", fBased<'x'>}, {"bin", fBased<'b'>}, {"oct", fBased<'o'>}, {"repr", fRepr}, {"format", fFormat}, {"callable", fCallable},
    {"exit", fExit}, {"quit", fExit}, {"hasattr", fHasattr}, {"getattr", fGetattr}, {"super", fSuper}, {"type", fType}, {"isinstance", fIsinstance}, {"set", fSet}};

const char* const kErrors[][2] = {  // each with what it is a special case of
    {"BaseException", nullptr}, {"Exception", "BaseException"}, {"KeyboardInterrupt", "BaseException"}, {"SystemExit", "BaseException"}, {"ArithmeticError", "Exception"},
    {"ZeroDivisionError", "ArithmeticError"}, {"OverflowError", "ArithmeticError"}, {"LookupError", "Exception"}, {"IndexError", "LookupError"}, {"KeyError", "LookupError"},
    {"ValueError", "Exception"}, {"TypeError", "Exception"}, {"AttributeError", "Exception"}, {"NameError", "Exception"}, {"UnboundLocalError", "NameError"}, {"RuntimeError", "Exception"},
    {"NotImplementedError", "RuntimeError"}, {"RecursionError", "RuntimeError"}, {"OSError", "Exception"}, {"IOError", "OSError"}, {"TimeoutError", "OSError"}, {"ImportError", "Exception"},
    {"ModuleNotFoundError", "ImportError"}, {"MemoryError", "Exception"}, {"AssertionError", "Exception"}, {"StopIteration", "Exception"}, {"BadPinFactory", "Exception"},
    {"GPIOPinInUse", "Exception"}, {"PinInvalidPin", "ValueError"}, {"OutputDeviceBadValue", "ValueError"}, {"InputDeviceError", "Exception"}, {"DistanceSensorNoEcho", "Exception"}};

Value native(Machine& m, NativeFn fn, const char* name) { return Value::of(static_cast<Object*>(m.make<Native>(fn, name))); }

Did fType(Call& c) {
    if (c.n != 1) return needs(c, "type() needs one value");
    const Value& v = c.pos[0];
    if (v.is(Sort::Instance)) return c.give(static_cast<Instance*>(v.o)->cls);
    const char* name = c.m.typeName(v);
    for (const Named& k : kFunctions)
        if (std::strcmp(k.name, name) == 0) return c.give(native(c.m, k.fn, k.name));
    Class* x = c.m.make<Class>();
    x->name  = std::strrchr(name, '.') ? std::strrchr(name, '.') + 1 : name;
    return c.give(Value::of(static_cast<Object*>(x)));
}
bool isOne(const Machine& m, const Value& v, const Value& cls) {
    if (cls.is(Sort::Tuple)) return std::any_of(items(cls).begin(), items(cls).end(), [&](const Value& k) { return isOne(m, v, k); });
    if (cls.is(Sort::Class)) return v.is(Sort::Instance) && m.subclass(static_cast<Instance*>(v.o)->cls, cls);
    if (!cls.is(Sort::Native)) return false;
    const char* name = static_cast<Native*>(cls.o)->name;
    return std::strcmp(name, m.typeName(v)) == 0 || (std::strcmp(name, "int") == 0 && v.t == Value::tBool);
}
Did fSet(Call& c) { return c.raise("NotImplementedError", "sets are not supported here: use a list, or the keys of a dict"); }
Did fIsinstance(Call& c) {
    if (c.n != 2) return needs(c, "isinstance() needs a value and a type");
    return c.give(Value::of(isOne(c.m, c.pos[0], c.pos[1])));
}

// ---- Methods of texts -------------------------------------------------------------------------------------------------------------------
std::string mine(const Call& c) { return text(c.self); }
template <int (*F)(int)>
std::string each(std::string s) {
    for (char& k : s)
        if (!(k & 0x80)) k = static_cast<char>(F(k));
    return s;
}
int upper(int k) { return k >= 'a' && k <= 'z' ? k - 32 : k; }
int lower(int k) { return k >= 'A' && k <= 'Z' ? k + 32 : k; }
Did sUpper(Call& c) { return c.give(c.m.str(each<upper>(mine(c)))); }
Did sLower(Call& c) { return c.give(c.m.str(each<lower>(mine(c)))); }
Did sCapitalize(Call& c) {
    std::string s = each<lower>(mine(c));
    if (!s.empty()) s[0] = static_cast<char>(upper(s[0]));
    return c.give(c.m.str(s));
}
Did sTitle(Call& c) {
    std::string s = each<lower>(mine(c));
    for (size_t i = 0; i < s.size(); ++i)
        if (i == 0 || lower(s[i - 1]) == upper(s[i - 1])) s[i] = static_cast<char>(upper(s[i]));
    return c.give(c.m.str(s));
}
template <int Side>
Did sStrip(Call& c) {
    const std::string s = mine(c), which = c.n > 0 && isText(&c.pos[0]) ? text(c.pos[0]) : " \t\r\n";
    size_t            a = 0, b = s.size();
    if constexpr (Side <= 0)
        while (a < b && which.find(s[a]) != std::string::npos) ++a;
    if constexpr (Side >= 0)
        while (b > a && which.find(s[b - 1]) != std::string::npos) --b;
    return c.give(c.m.str(s.substr(a, b - a)));
}
Did sSplit(Call& c) {
    const std::string  s = mine(c);
    std::vector<Value> v;
    long long          most = c.whole(1, "maxsplit", -1);
    const Value*       by   = c.get(0, "sep");
    if (isText(by) && !text(*by).empty()) {
        const std::string sep = text(*by);
        size_t            from = 0, at;
        while (most-- != 0 && (at = s.find(sep, from)) != std::string::npos) v.push_back(c.m.str(s.substr(from, at - from))), from = at + sep.size();
        v.push_back(c.m.str(s.substr(from)));
    } else {
        size_t i = 0;
        while (true) {
            while (i < s.size() && std::strchr(" \t\r\n", s[i])) ++i;
            if (i >= s.size()) break;
            size_t j = i;
            if (most-- == 0) j = s.size();
            while (j < s.size() && !std::strchr(" \t\r\n", s[j])) ++j;
            v.push_back(c.m.str(s.substr(i, j - i)));
            i = j;
        }
    }
    return c.give(c.m.list(std::move(v)));
}
Did sSplitlines(Call& c) {
    std::vector<Value> v;
    const std::string  s = mine(c);
    for (size_t from = 0; from < s.size();) {
        const size_t at = std::min(s.find('\n', from), s.size());
        v.push_back(c.m.str(s.substr(from, at - from)));
        from = at + 1;
    }
    return c.give(c.m.list(std::move(v)));
}
Did sJoin(Call& c) {
    std::vector<Value> v;
    if (c.n != 1) return needs(c, "join() needs a list of texts");
    if (!c.m.iterate(c.pos[0], v)) return Did::Raise;
    std::string s;
    for (size_t i = 0; i < v.size(); ++i) {
        if (!isText(&v[i])) return needs(c, ("join(): element " + std::to_string(i) + " is not a text but '" + c.m.typeName(v[i]) + "'").c_str());
        s += (i ? mine(c) : "") + text(v[i]);
    }
    return c.give(c.m.str(s));
}
Did sReplace(Call& c) {
    if (c.n < 2 || !isText(&c.pos[0]) || !isText(&c.pos[1]) || text(c.pos[0]).empty()) return needs(c, "replace() needs two texts");
    std::string       s = mine(c);
    const std::string a = text(c.pos[0]), b = text(c.pos[1]);
    for (size_t at = s.find(a); at != std::string::npos; at = s.find(a, at + b.size())) s.replace(at, a.size(), b);
    return c.give(c.m.str(s));
}
template <bool Must>
Did sFind(Call& c) {
    if (c.n < 1 || !isText(&c.pos[0])) return needs(c, "a text is needed");
    const size_t at = mine(c).find(text(c.pos[0]));
    if constexpr (Must) {
        if (at == std::string::npos) return c.raise("ValueError", "substring not found");
    }
    return c.give(Value::of(at == std::string::npos ? -1ll : static_cast<long long>(at)));
}
template <bool End>
Did sStarts(Call& c) {
    const std::string s = mine(c);
    if (c.n < 1) return needs(c, "a text is needed");
    std::vector<Value> which{c.pos[0]};
    if (c.pos[0].is(Sort::Tuple)) which = items(c.pos[0]);
    bool yes = false;
    for (const Value& w : which) {
        if (!isText(&w)) return needs(c, "a text is needed");
        const std::string& t = text(w);
        yes = yes || (t.size() <= s.size() && s.compare(End ? s.size() - t.size() : 0, t.size(), t) == 0);
    }
    return c.give(Value::of(yes));
}
Did sCount(Call& c) {
    if (c.n < 1 || !isText(&c.pos[0]) || text(c.pos[0]).empty()) return needs(c, "count() needs a text");
    const std::string s = mine(c), t = text(c.pos[0]);
    long long         n = 0;
    for (size_t at = s.find(t); at != std::string::npos; at = s.find(t, at + t.size())) ++n;
    return c.give(Value::of(n));
}
template <char Align>
Did sAlign(Call& c) {  // ljust, rjust, center, zfill
    bool              ok;
    const std::string fill = c.n > 1 && isText(&c.pos[1]) ? text(c.pos[1]) : " ", width = std::to_string(std::clamp(c.whole(0, "width", 0), 0ll, 500ll));
    if constexpr (Align == '0') {
        std::string s = mine(c);
        const bool  sign = !s.empty() && (s[0] == '-' || s[0] == '+');
        while (static_cast<long long>(s.size()) < c.whole(0, "width", 0) && s.size() < 500) s.insert(sign ? 1 : 0, 1, '0');
        return c.give(c.m.str(s));
    }
    return c.give(c.m.str(c.m.format(c.self, std::string(1, fill[0]) + Align + width, ok)));
}
template <int Which>
Did sIs(Call& c) {
    const std::string s   = mine(c);
    bool              yes = !s.empty();
    for (char k : s) {
        const bool digit = k >= '0' && k <= '9', letter = (lower(k) >= 'a' && lower(k) <= 'z') || (k & 0x80);
        yes = yes && (Which == 0 ? digit : Which == 1 ? letter : Which == 2 ? digit || letter : std::strchr(" \t\r\n", k) != nullptr);
    }
    return c.give(Value::of(yes));
}
Did sSame(Call& c) { return c.give(c.self); }  // encode, decode: texts are bytes here
Did sFormat(Call& c) {
    const std::string s = mine(c);
    std::string       out;
    int               next = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if ((s[i] == '{' || s[i] == '}') && i + 1 < s.size() && s[i + 1] == s[i]) {
            out += s[i++];
            continue;
        }
        if (s[i] != '{') {
            out += s[i];
            continue;
        }
        const size_t end = s.find('}', i);
        if (end == std::string::npos) return c.raise("ValueError", "a '{' has no '}' in this text");
        const std::string in    = s.substr(i + 1, end - i - 1);
        const size_t      colon = in.find(':');
        std::string       which = in.substr(0, colon), spec = colon == std::string::npos ? "" : in.substr(colon + 1);
        bool              quoted = false;
        if (which.size() > 1 && which[which.size() - 2] == '!') quoted = which.back() == 'r', which.resize(which.size() - 2);
        const Value* v = which.empty() ? c.get(next++, nullptr) : which.find_first_not_of("0123456789") == std::string::npos ? c.get(std::atoi(which.c_str()), nullptr) : c.get(-1, which.c_str());
        if (!v) return c.raise("IndexError", "format() has nothing for {" + which + "}");
        bool ok;
        out += c.m.format(quoted ? c.m.str(c.m.repr(*v)) : *v, spec, ok);
        if (!ok) return c.raise("ValueError", "'" + spec + "' is not a format for '" + c.m.typeName(*v) + "'");
        i = end;
    }
    return c.give(c.m.str(out));
}
const Named kTextMethods[] = {
    {"upper", sUpper}, {"lower", sLower}, {"capitalize", sCapitalize}, {"title", sTitle}, {"strip", sStrip<0>}, {"lstrip", sStrip<-1>}, {"rstrip", sStrip<1>}, {"split", sSplit},
    {"splitlines", sSplitlines}, {"join", sJoin}, {"replace", sReplace}, {"find", sFind<false>}, {"index", sFind<true>}, {"startswith", sStarts<false>}, {"endswith", sStarts<true>},
    {"count", sCount}, {"ljust", sAlign<'<'>}, {"rjust", sAlign<'>'>}, {"center", sAlign<'^'>}, {"zfill", sAlign<'0'>}, {"isdigit", sIs<0>}, {"isnumeric", sIs<0>}, {"isalpha", sIs<1>},
    {"isalnum", sIs<2>}, {"isspace", sIs<3>}, {"encode", sSame}, {"decode", sSame}, {"format", sFormat}};

// ---- Methods of lists and dicts ----------------------------------------------------------------------------------------------------------
// A deque that is full loses what is at its other end.
Did trim(Call& c, bool left) {
    const long long most = static_cast<List*>(c.self.o)->most, over = static_cast<long long>(items(c.self).size()) - most;
    if (most >= 0 && over > 0) {
        if (left) items(c.self).erase(items(c.self).begin(), items(c.self).begin() + static_cast<std::ptrdiff_t>(over));
        else items(c.self).resize(static_cast<size_t>(most));
    }
    return c.nothing();
}
Did lAppend(Call& c) {
    if (c.n != 1) return needs(c, "append() needs one value");
    if (items(c.self).size() > 2000000) return c.raise("MemoryError", "the list gets too long");
    items(c.self).push_back(c.pos[0]);
    return trim(c, true);
}
Did lExtend(Call& c) {
    std::vector<Value> v;
    if (c.n != 1) return needs(c, "extend() needs a list");
    if (!c.m.iterate(c.pos[0], v)) return Did::Raise;
    items(c.self).insert(items(c.self).end(), v.begin(), v.end());
    return trim(c, true);
}
Did lPop(Call& c) {
    auto&     v = items(c.self);
    long long i = c.whole(0, "index", -1);
    if (v.empty()) return c.raise("IndexError", static_cast<List*>(c.self.o)->queue ? "pop from an empty deque" : "pop from empty list");
    if (i < 0) i += static_cast<long long>(v.size());
    if (i < 0 || i >= static_cast<long long>(v.size())) return c.raise("IndexError", "pop index out of range");
    const Value x = v[static_cast<size_t>(i)];
    v.erase(v.begin() + static_cast<std::ptrdiff_t>(i));
    return c.give(x);
}
Did lInsert(Call& c) {
    auto& v = items(c.self);
    if (c.n != 2 || !c.pos[0].whole()) return needs(c, "insert() needs a place and a value");
    const long long n = static_cast<long long>(v.size()), i = c.pos[0].i < 0 ? std::max(0ll, c.pos[0].i + n) : std::min(n, c.pos[0].i);
    v.insert(v.begin() + static_cast<std::ptrdiff_t>(i), c.pos[0].nothing() ? Value() : c.pos[1]);
    return c.nothing();
}
int whereIs(Call& c) {
    const auto& v = items(c.self);
    for (size_t i = 0; c.n > 0 && i < v.size(); ++i)
        if (c.m.equal(v[i], c.pos[0])) return static_cast<int>(i);
    return -1;
}
Did lRemove(Call& c) {
    const int i = whereIs(c);
    if (i < 0) return c.raise("ValueError", "list.remove(x): x not in list");
    items(c.self).erase(items(c.self).begin() + i);
    return c.nothing();
}
Did lIndex(Call& c) {
    const int i = whereIs(c);
    return i < 0 ? c.raise("ValueError", c.n > 0 ? c.m.repr(c.pos[0]) + " is not in list" : "index() needs a value") : c.give(Value::of(i));
}
Did lCount(Call& c) {
    long long n = 0;
    for (const Value& x : items(c.self)) n += c.n > 0 && c.m.equal(x, c.pos[0]);
    return c.give(Value::of(n));
}
Did lSort(Call& c) {
    std::vector<Value> v = items(c.self);
    if (!order(c, v)) return Did::Raise;
    items(c.self) = std::move(v);
    return c.nothing();
}
Did lReverse(Call& c) { return std::reverse(items(c.self).begin(), items(c.self).end()), c.nothing(); }
Did lClear(Call& c) { return items(c.self).clear(), c.nothing(); }
Did lCopy(Call& c) { return c.give(c.m.list(items(c.self))); }
const Named kListMethods[] = {{"append", lAppend}, {"extend", lExtend}, {"pop", lPop}, {"insert", lInsert}, {"remove", lRemove}, {"index", lIndex}, {"count", lCount},
                              {"sort", lSort}, {"reverse", lReverse}, {"clear", lClear}, {"copy", lCopy}};

Did qAppendLeft(Call& c) {
    if (c.n != 1) return needs(c, "appendleft() needs one value");
    items(c.self).insert(items(c.self).begin(), c.pos[0]);
    return trim(c, false);
}
Did qPopLeft(Call& c) {
    auto& v = items(c.self);
    if (v.empty()) return c.raise("IndexError", "pop from an empty deque");
    const Value x = v.front();
    v.erase(v.begin());
    return c.give(x);
}
Did qRotate(Call& c) {
    auto&           v = items(c.self);
    const long long n = static_cast<long long>(v.size()), k = n ? ((c.whole(0, "n", 1) % n) + n) % n : 0;
    std::rotate(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(n - k), v.end());
    return c.nothing();
}
const Named kQueueMethods[] = {{"append", lAppend}, {"appendleft", qAppendLeft}, {"pop", lPop}, {"popleft", qPopLeft}, {"extend", lExtend}, {"remove", lRemove}, {"index", lIndex}, {"count", lCount},
                               {"rotate", qRotate}, {"reverse", lReverse}, {"clear", lClear}};

Dict& own(const Call& c) { return *static_cast<Dict*>(c.self.o); }
Did dGet(Call& c) {
    if (c.n < 1) return needs(c, "get() needs a key");
    const Value* v = find(own(c), c.pos[0], c.m);
    return c.give(v ? *v : c.n > 1 ? c.pos[1] : Value::none());
}
Did dSetdefault(Call& c) {
    if (c.n < 1) return needs(c, "setdefault() needs a key");
    if (const Value* v = find(own(c), c.pos[0], c.m)) return c.give(*v);
    const Value v = c.n > 1 ? c.pos[1] : Value::none();
    put(own(c), c.pos[0], v, c.m);
    return c.give(v);
}
template <int Which>
Did dAll(Call& c) {
    std::vector<Value> v;
    for (const auto& [k, x] : own(c).v) v.push_back(Which == 0 ? k : Which == 1 ? x : c.m.list({k, x}, Sort::Tuple));
    return c.give(c.m.list(std::move(v)));
}
Did dPop(Call& c) {
    if (c.n < 1) return needs(c, "pop() needs a key");
    auto& d = own(c).v;
    for (size_t i = 0; i < d.size(); ++i) {
        if (!c.m.equal(d[i].first, c.pos[0])) continue;
        const Value v = d[i].second;
        d.erase(d.begin() + static_cast<std::ptrdiff_t>(i));
        return c.give(v);
    }
    if (c.n > 1) return c.give(c.pos[1]);
    return c.m.blame("KeyError", c.pos[0]), Did::Raise;
}
Did dUpdate(Call& c) { return fill(c, own(c)) ? c.nothing() : Did::Raise; }
Did dClear(Call& c) { return own(c).v.clear(), c.nothing(); }
Did dCopy(Call& c) {
    Dict* d = c.m.make<Dict>();
    d->v    = own(c).v;
    return c.give(Value::of(static_cast<Object*>(d)));
}
const Named kDictMethods[] = {{"get", dGet}, {"setdefault", dSetdefault}, {"keys", dAll<0>}, {"values", dAll<1>}, {"items", dAll<2>}, {"pop", dPop}, {"update", dUpdate}, {"clear", dClear}, {"copy", dCopy}};

template <size_t N>
NativeFn among(const Named (&all)[N], const std::string& name) {
    for (const Named& k : all)
        if (name == k.name) return k.fn;
    return nullptr;
}

// ---- time ------------------------------------------------------------------------------------------------------------------------------------
constexpr double kNoon = 1767268800.0;  // every run begins at noon on 1 January 2026

template <int Unit>  // 0: s, 1: ms, 2: us
Did tSleep(Call& c) {
    const Value* v = c.get(0, nullptr);
    if (!v || !v->number()) return needs(c, "sleep() needs a number");
    const double s = v->real() * (Unit == 0 ? 1.0 : Unit == 1 ? 1e-3 : 1e-6);
    if (s < 0.0) return c.raise("ValueError", "sleep length must be non-negative");
    c.f.clock += s + (c.m.language == Language::Python ? 6e-5 : 0.0);  // (Linux always sleeps a little longer)
    return c.nothing();
}
Did tTime(Call& c) { return c.give(Value::of(kNoon + c.f.clock)); }
Did tMonotonic(Call& c) { return c.give(Value::of(c.f.clock)); }
Did tNanos(Call& c) { return c.give(Value::of(static_cast<long long>(c.f.clock * 1e9))); }
constexpr long long kTicks = 1ll << 30;  // where MicroPython's ticks begin again
template <int Unit>
Did tTicks(Call& c) { return c.give(Value::of(static_cast<long long>((c.f.clock - c.m.began) * (Unit == 1 ? 1e3 : 1e6)) % kTicks)); }
Did tTicksDiff(Call& c) {
    const long long d = (c.whole(0, nullptr, 0) - c.whole(1, nullptr, 0)) & (kTicks - 1);
    return c.give(Value::of(d >= kTicks / 2 ? d - kTicks : d));
}
Did tTicksAdd(Call& c) { return c.give(Value::of((c.whole(0, nullptr, 0) + c.whole(1, nullptr, 0)) & (kTicks - 1))); }
struct Date {
    int year, month, day, hour, minute, second, weekday, yearday;
};
Date dateOf(double t) {
    const long long s = static_cast<long long>(std::floor(t)), days = s / 86400;
    Date            d{1970, 1, 1, static_cast<int>(s / 3600 % 24), static_cast<int>(s / 60 % 60), static_cast<int>(s % 60), static_cast<int>((days + 3) % 7), 0};
    long long       left = days;
    auto            leap = [](int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; };
    while (left >= (leap(d.year) ? 366 : 365)) left -= leap(d.year) ? 366 : 365, ++d.year;
    d.yearday = static_cast<int>(left) + 1;
    const int lengths[] = {31, leap(d.year) ? 29 : 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    for (int m = 0; m < 12 && left >= lengths[m]; ++m) left -= lengths[m], ++d.month;
    d.day = static_cast<int>(left) + 1;
    return d;
}
Did tLocaltime(Call& c) {
    const Date         d = dateOf(c.num(0, nullptr, kNoon + c.f.clock));
    std::vector<Value> v;
    for (int k : {d.year, d.month, d.day, d.hour, d.minute, d.second, d.weekday, d.yearday}) v.push_back(Value::of(k));
    if (c.m.language == Language::Python) v.push_back(Value::of(0));
    return c.give(c.m.list(std::move(v), Sort::Tuple));
}
Did tStrftime(Call& c) {
    if (c.n < 1 || !isText(&c.pos[0])) return needs(c, "strftime() needs a format");
    Date d = dateOf(kNoon + c.f.clock);
    if (c.n > 1 && c.pos[1].is(Sort::Tuple) && items(c.pos[1]).size() >= 8) {
        int* const at[] = {&d.year, &d.month, &d.day, &d.hour, &d.minute, &d.second, &d.weekday, &d.yearday};
        for (size_t i = 0; i < 8; ++i) *at[i] = static_cast<int>(items(c.pos[1])[i].i);
    }
    static const char* const kDays[]   = {"Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"};
    static const char* const kMonths[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
    const std::string        f = text(c.pos[0]), day = kDays[std::clamp(d.weekday, 0, 6)], month = kMonths[std::clamp(d.month - 1, 0, 11)];
    std::string              s;
    auto                     two = [&s](int n, const char* how = "%02d") {
        char b[24];
        std::snprintf(b, sizeof b, how, n);
        s += b;
    };
    for (size_t i = 0; i < f.size(); ++i) {
        if (f[i] != '%' || i + 1 >= f.size()) {
            s += f[i];
            continue;
        }
        switch (f[++i]) {
            case 'H': two(d.hour); break;
            case 'I': two((d.hour + 11) % 12 + 1); break;
            case 'M': two(d.minute); break;
            case 'S': two(d.second); break;
            case 'p': s += d.hour < 12 ? "AM" : "PM"; break;
            case 'Y': two(d.year, "%d"); break;
            case 'y': two(d.year % 100); break;
            case 'm': two(d.month); break;
            case 'd': two(d.day); break;
            case 'j': two(d.yearday, "%03d"); break;
            case 'A': s += day; break;
            case 'a': s += day.substr(0, 3); break;
            case 'B': s += month; break;
            case 'b': s += month.substr(0, 3); break;
            case 'X': case 'T': two(d.hour), s += ':', two(d.minute), s += ':', two(d.second); break;
            default: s += f[i];
        }
    }
    return c.give(c.m.str(s));
}
const std::vector<Entry> kTime = {
    {"sleep", tSleep<0>, 0, 0}, {"sleep_ms", tSleep<1>, 0, 0}, {"sleep_us", tSleep<2>, 0, 0}, {"time", tTime, 0, 0}, {"monotonic", tMonotonic, 0, 0}, {"perf_counter", tMonotonic, 0, 0},
    {"monotonic_ns", tNanos, 0, 0}, {"perf_counter_ns", tNanos, 0, 0}, {"time_ns", tNanos, 0, 0}, {"ticks_ms", tTicks<1>, 0, 0}, {"ticks_us", tTicks<2>, 0, 0},
    {"ticks_diff", tTicksDiff, 0, 0}, {"ticks_add", tTicksAdd, 0, 0}, {"localtime", tLocaltime, 0, 0}, {"gmtime", tLocaltime, 0, 0}, {"strftime", tStrftime, 0, 0}};

// ---- math ------------------------------------------------------------------------------------------------------------------------------------
template <class F>
Did mathOf(Call& c, F f) {
    if (c.n < 1 || !c.pos[0].number() || (c.n > 1 && !c.pos[1].number())) return needs(c, "a number is needed");
    const double x = c.pos[0].real(), y = c.n > 1 ? c.pos[1].real() : 0.0, r = f(x, y);
    if (!std::isfinite(r) && std::isfinite(x) && std::isfinite(y)) return std::isnan(r) || x == 0.0 ? c.raise("ValueError", "math domain error") : c.raise("OverflowError", "math range error");
    return c.give(Value::of(r));
}
Did asWhole(Call& c, double x) {
    if (!(std::fabs(x) < 9.2e18)) return c.raise("OverflowError", "whole numbers end at 9.2e18 here");
    return c.give(Value::of(static_cast<long long>(x)));
}
#define CKT_MATH(name, expression) {name, [](Call& c) { return mathOf(c, [](double x, double y) { return (void)x, (void)y, (expression); }); }, 0, 0}
const std::vector<Entry> kMath = {
    CKT_MATH("sin", std::sin(x)), CKT_MATH("cos", std::cos(x)), CKT_MATH("tan", std::tan(x)), CKT_MATH("asin", std::asin(x)), CKT_MATH("acos", std::acos(x)), CKT_MATH("atan", std::atan(x)),
    CKT_MATH("atan2", std::atan2(x, y)), CKT_MATH("sinh", std::sinh(x)), CKT_MATH("cosh", std::cosh(x)), CKT_MATH("tanh", std::tanh(x)), CKT_MATH("exp", std::exp(x)),
    CKT_MATH("sqrt", std::sqrt(x)), CKT_MATH("pow", std::pow(x, y)), CKT_MATH("hypot", std::hypot(x, y)), CKT_MATH("fabs", std::fabs(x)), CKT_MATH("fmod", std::fmod(x, y)),
    CKT_MATH("copysign", std::copysign(x, y)), CKT_MATH("log2", std::log2(x)), CKT_MATH("log10", std::log10(x)), CKT_MATH("degrees", x * 180.0 / kPi), CKT_MATH("radians", x * kPi / 180.0),
    {"log", [](Call& c) { return c.n > 1 ? mathOf(c, [](double x, double y) { return std::log(x) / std::log(y); }) : mathOf(c, [](double x, double) { return std::log(x); }); }, 0, 0},
    {"floor", [](Call& c) { return asWhole(c, std::floor(c.num(0, nullptr, 0.0))); }, 0, 0},
    {"ceil", [](Call& c) { return asWhole(c, std::ceil(c.num(0, nullptr, 0.0))); }, 0, 0},
    {"trunc", [](Call& c) { return asWhole(c, std::trunc(c.num(0, nullptr, 0.0))); }, 0, 0},
    {"isnan", [](Call& c) { return c.give(Value::of(std::isnan(c.num(0, nullptr, 0.0)))); }, 0, 0},
    {"isinf", [](Call& c) { return c.give(Value::of(std::isinf(c.num(0, nullptr, 0.0)))); }, 0, 0},
    {"pi", nullptr, kPi, 'd'}, {"tau", nullptr, 2.0 * kPi, 'd'}, {"e", nullptr, 2.718281828459045, 'd'}, {"inf", nullptr, HUGE_VAL, 'd'}};
#undef CKT_MATH

// ---- random ------------------------------------------------------------------------------------------------------------------------------------
Did rRandint(Call& c) {
    const long long a = c.whole(0, "a", 0), b = c.whole(1, "b", 0);
    if (c.n < 2 || b < a) return c.raise("ValueError", "randint() needs a lowest and a highest whole number");
    return c.give(Value::of(a + static_cast<long long>(c.m.random() * static_cast<double>(b - a + 1))));
}
Did rRandrange(Call& c) {
    const long long a = c.n > 1 ? c.whole(0, nullptr, 0) : 0, b = c.n > 1 ? c.whole(1, nullptr, 0) : c.whole(0, nullptr, 0), by = std::max(1ll, c.whole(2, nullptr, 1));
    if (b <= a) return c.raise("ValueError", "there is no number in this range");
    return c.give(Value::of(a + by * static_cast<long long>(c.m.random() * static_cast<double>((b - a + by - 1) / by))));
}
Did rChoice(Call& c) {
    std::vector<Value> v;
    if (c.n < 1 || !c.m.iterate(c.pos[0], v)) return c.n < 1 ? needs(c, "choice() needs a list") : Did::Raise;
    if (v.empty()) return c.raise("IndexError", "cannot choose from an empty list");
    return c.give(v[static_cast<size_t>(c.m.random() * static_cast<double>(v.size()))]);
}
Did rShuffle(Call& c) {
    if (c.n < 1 || !c.pos[0].is(Sort::List)) return needs(c, "shuffle() needs a list");
    auto& v = items(c.pos[0]);
    for (size_t i = v.size(); i > 1; --i) std::swap(v[i - 1], v[static_cast<size_t>(c.m.random() * static_cast<double>(i))]);
    return c.nothing();
}
const std::vector<Entry> kRandom = {
    {"random", [](Call& c) { return c.give(Value::of(c.m.random())); }, 0, 0},
    {"uniform", [](Call& c) { return c.give(Value::of(c.num(0, "a", 0.0) + (c.num(1, "b", 1.0) - c.num(0, "a", 0.0)) * c.m.random())); }, 0, 0},
    {"gauss", [](Call& c) { return c.give(Value::of(c.num(0, "mu", 0.0) + c.num(1, "sigma", 1.0) * std::sqrt(-2.0 * std::log(1.0 - c.m.random())) * std::cos(2.0 * kPi * c.m.random()))); }, 0, 0},
    {"getrandbits", [](Call& c) { return c.give(Value::of(static_cast<long long>(c.m.random() * std::pow(2.0, static_cast<double>(std::clamp(c.whole(0, nullptr, 1), 0ll, 53ll)))))); }, 0, 0},
    {"seed", [](Call& c) { return c.m.seed = 0x9E3779B97F4A7C15ull ^ (static_cast<std::uint64_t>(c.whole(0, nullptr, 0)) * 0xD1342543DE82EF95ull + 1u), c.nothing(); }, 0, 0},
    {"randint", rRandint, 0, 0}, {"randrange", rRandrange, 0, 0}, {"choice", rChoice, 0, 0}, {"shuffle", rShuffle, 0, 0}};

// ---- signal, threading, sys ------------------------------------------------------------------------------------------------------------------------
Did sPause(Call& c) { return c.f.clock = 1e290, c.nothing(); }  // for ever, or until Ctrl+C
Gadget* thing(Call& c, Thing t, const char* name) {
    Gadget* g = c.m.make<Gadget>(t, name);
    c.out     = Value::of(static_cast<Object*>(g));
    return g;
}
Did hThread(Call& c) {
    const Value *target = c.get(-1, "target"), *args = c.get(-1, "args");
    if (!isCall(target)) return needs(c, "Thread() needs target=a function (without brackets after its name)");
    Gadget* g  = thing(c, Thing::Thread, "Thread");
    g->call[0] = *target;
    if (args && (args->is(Sort::Tuple) || args->is(Sort::List))) g->call[1] = *args;
    else if (args) return needs(c, "args must be a tuple: args=(1,)");
    g->flag[0] = c.yes(-1, "daemon", false);
    return Did::Done;
}
Did hTimer(Call& c) {
    const Value *fn = c.get(1, "function"), *args = c.get(2, "args");
    if (!isCall(fn)) return needs(c, "Timer() needs a time in seconds and a function");
    Gadget* g  = thing(c, Thing::Thread, "Timer");
    g->call[0] = *fn;
    if (args && (args->is(Sort::Tuple) || args->is(Sort::List))) g->call[1] = *args;
    g->flag[0] = g->flag[1] = true;
    g->num[0]               = std::max(0.0, c.num(0, "interval", 0.0));
    return Did::Done;
}
Did hStartNew(Call& c) {
    if (c.n < 1 || !isCall(&c.pos[0])) return needs(c, "start_new_thread() needs a function and its arguments");
    std::vector<Value> args;
    if (c.n > 1 && !c.m.iterate(c.pos[1], args)) return Did::Raise;
    if (args.size() > static_cast<size_t>(kMostArguments)) return needs(c, "too many arguments");
    const Value fn = c.pos[0];
    c.m.spawn(fn, std::move(args), c.f.clock + 1e-4);
    return c.nothing();
}
const std::vector<Entry> kSignal    = {{"pause", sPause, 0, 0}};
const std::vector<Entry> kThreading = {{"Thread", hThread, 0, 0}, {"Timer", hTimer, 0, 0}, {"Event", [](Call& c) { return thing(c, Thing::Event, "Event"), Did::Done; }, 0, 0},
                                       {"Lock", [](Call& c) { return thing(c, Thing::Lock, "Lock"), Did::Done; }, 0, 0}, {"RLock", [](Call& c) { return thing(c, Thing::Lock, "Lock"), Did::Done; }, 0, 0}};
const std::vector<Entry> kLowThread = {{"start_new_thread", hStartNew, 0, 0}, {"allocate_lock", [](Call& c) { return thing(c, Thing::Lock, "Lock"), Did::Done; }, 0, 0}};
const std::vector<Entry> kSys       = {{"exit", fExit, 0, 0}, {"maxsize", nullptr, 9.2e18, 'i'}};
const std::vector<Entry> kOs        = {{"system", [](Call& c) { return c.give(Value::of(0)); }, 0, 0}};
const std::vector<Entry> kMicro     = {{"const", [](Call& c) { return c.n > 0 ? c.give(c.pos[0]) : needs(c, "const() needs a value"); }, 0, 0}};
const std::vector<Entry> kGc        = {{"collect", [](Call& c) { return c.nothing(); }, 0, 0}, {"mem_free", [](Call& c) { return c.give(Value::of(190000)); }, 0, 0}};
Did qDeque(Call& c) {
    std::vector<Value> v;
    if (c.n > 0 && !c.m.iterate(c.pos[0], v)) return Did::Raise;
    c.out   = c.m.list(std::move(v));
    List& l = *static_cast<List*>(c.out.o);
    l.queue = true;
    const Value* most = c.get(1, "maxlen");
    if (most && !most->isNone()) {
        if (!most->whole() || most->i < 0) return c.raise("ValueError", "maxlen must be non-negative");
        l.most = most->i;
        if (static_cast<long long>(l.v.size()) > l.most) l.v.erase(l.v.begin(), l.v.end() - static_cast<std::ptrdiff_t>(l.most));
    }
    return Did::Done;
}
// statistics: mean, median, and the spread of a sample (Of 0, 1, 2)
template <int Of>
Did qStatistics(Call& c) {
    std::vector<Value>  v;
    std::vector<double> x;
    if (c.n < 1) return needs(c, "a list of numbers is needed");
    if (!c.m.iterate(c.pos[0], v)) return Did::Raise;
    bool whole = true;
    for (const Value& a : v) {
        if (!a.number()) return needs(c, "a list of numbers is needed");
        whole = whole && a.whole(), x.push_back(a.real());
    }
    if (x.size() < (Of == 2 ? 2u : 1u)) return c.raise("statistics.StatisticsError", Of == 2 ? "stdev requires at least two data points" : Of == 1 ? "no median for empty data" : "mean requires at least one data point");
    double sum = 0.0;
    for (double a : x) sum += a;
    const double mean = sum / static_cast<double>(x.size());
    double       r    = mean;
    if constexpr (Of == 1) {
        std::sort(x.begin(), x.end());
        const size_t half = x.size() / 2;
        r = x.size() % 2 ? x[half] : 0.5 * (x[half - 1] + x[half]);
        whole = whole && x.size() % 2;
    }
    if constexpr (Of == 2) {
        sum = 0.0;
        for (double a : x) sum += (a - mean) * (a - mean);
        r = std::sqrt(sum / static_cast<double>(x.size() - 1)), whole = false;
    }
    return c.give(whole && r == std::floor(r) ? Value::of(static_cast<long long>(r)) : Value::of(r));
}
const std::vector<Entry> kCollections = {{"deque", qDeque, 0, 0}};
const std::vector<Entry> kStatistics  = {{"mean", qStatistics<0>, 0, 0}, {"median", qStatistics<1>, 0, 0}, {"stdev", qStatistics<2>, 0, 0}};
const std::vector<Entry> kNone;

enum { mTime, mMath, mRandom, mSignal, mThreading, mLowThread, mSys, mOs, mMicro, mGc, mGpiozero, mRpi, mGpio, mMachine, mSpidev, mCollections, mStatistics };
const struct {
    const char* name;
    int         id;
    int         where;  // 1: only on a Raspberry Pi, 2: only with MicroPython
} kModules[] = {{"time", mTime, 0}, {"math", mMath, 0}, {"random", mRandom, 0}, {"sys", mSys, 0}, {"os", mOs, 0}, {"gc", mGc, 0}, {"collections", mCollections, 0}, {"statistics", mStatistics, 1}, {"_thread", mLowThread, 0}, {"signal", mSignal, 1},
                {"threading", mThreading, 1}, {"gpiozero", mGpiozero, 1}, {"RPi", mRpi, 1}, {"RPi.GPIO", mGpio, 1}, {"spidev", mSpidev, 1}, {"utime", mTime, 2}, {"urandom", mRandom, 2},
                {"machine", mMachine, 2}, {"micropython", mMicro, 2}, {"picozero", mGpiozero, 2}};
const std::vector<Entry>& entriesOf(int module) {
    switch (module) {
        case mTime: return kTime;
        case mMath: return kMath;
        case mRandom: return kRandom;
        case mSignal: return kSignal;
        case mThreading: return kThreading;
        case mLowThread: return kLowThread;
        case mSys: return kSys;
        case mOs: return kOs;
        case mMicro: return kMicro;
        case mGc: return kGc;
        case mCollections: return kCollections;
        case mStatistics: return kStatistics;
        case mGpiozero: return gpiozeroEntries();
        case mGpio: return gpioEntries();
        case mMachine: return machineEntries();
        case mSpidev: return spidevEntries();
        default: return kNone;
    }
}

}  // namespace

// ---- For the machine ----------------------------------------------------------------------------------------------------------------------------------
bool builtin(Machine& m, int id, Value& out) {
    const auto known = m.builtins.find(id);
    if (known != m.builtins.end()) return out = known->second, true;
    const std::string s = m.nameOf(id);
    for (const Named& k : kFunctions) {
        if (s != k.name) continue;
        out = native(m, k.fn, k.name);
        m.builtins[id] = out;
        return true;
    }
    for (const auto& e : kErrors) {
        if (s != e[0]) continue;
        Class* c = m.make<Class>();
        out      = Value::of(static_cast<Object*>(c));
        c->name  = s;
        c->base  = Value::none();
        m.builtins[id] = out;
        Value base;
        if (e[1] && builtin(m, m.name(e[1]), base)) c->base = base;
        return true;
    }
    if (s == "__name__") return out = m.str("__main__"), true;
    return false;
}
bool moduleNamed(Machine& m, const std::string& name, Value& out) {
    for (const auto& k : kModules) {
        if (name != k.name || k.where == (m.language == Language::Python ? 2 : 1)) continue;
        out = Value::of(static_cast<Object*>(m.make<Module>(k.id)));
        return true;
    }
    return false;
}
std::string moduleHint(const Machine& m, const std::string& name) {
    if (m.language == Language::Python && (name == "machine" || name == "utime" || name == "picozero")) return " (it belongs to MicroPython; a Raspberry Pi has gpiozero and RPi.GPIO)";
    if (m.language == Language::MicroPython && (name == "gpiozero" || name.compare(0, 3, "RPi") == 0)) return " (it belongs to the Raspberry Pi; MicroPython has machine.Pin)";
    return " on this simulated computer";
}
bool moduleAttribute(Machine& m, const Module& mod, const std::string& name, Value& out) {
    if (mod.id == mRpi && name == "GPIO") return moduleNamed(m, "RPi.GPIO", out);
    if (mod.id == mSys && name == "argv") return out = m.list({m.str("program.py")}), true;
    if (mod.id == mSys && name == "platform") return out = m.str(m.language == Language::Python ? "linux" : "rp2"), true;
    if (mod.id == mSys && name == "version") return out = m.str("3.13 (simulated)"), true;
    if (mod.id == mMath && name == "nan") return out = Value::of(std::nan("")), true;
    for (const Entry& e : entriesOf(mod.id)) {
        if (name != e.name) continue;
        out = e.fn ? native(m, e.fn, e.name) : number(e.number, e.kind);
        return true;
    }
    return false;
}
void moduleNames(const Module& mod, std::vector<std::string>& names) {
    for (const Entry& e : entriesOf(mod.id)) names.push_back(e.name);
}
bool nativeAttribute(Machine& m, const Native& n, const std::string& name, Value& out) {
    if (name == "__name__") return out = m.str(n.name), true;  // (of a type: type(3).__name__)
    static const struct {
        const char *of, *name;
        int         number;
    } kAll[] = {{"Pin", "IN", 0}, {"Pin", "OUT", 1}, {"Pin", "OPEN_DRAIN", 2}, {"Pin", "PULL_UP", 1}, {"Pin", "PULL_DOWN", 2}, {"Pin", "IRQ_FALLING", 4}, {"Pin", "IRQ_RISING", 8},
                {"Timer", "ONE_SHOT", 0}, {"Timer", "PERIODIC", 1}, {"ADC", "ATTN_0DB", 0}, {"ADC", "ATTN_2_5DB", 1}, {"ADC", "ATTN_6DB", 2}, {"ADC", "ATTN_11DB", 3}, {"ADC", "WIDTH_9BIT", 9},
                {"ADC", "WIDTH_10BIT", 10}, {"ADC", "WIDTH_11BIT", 11}, {"ADC", "WIDTH_12BIT", 12}};
    for (const auto& k : kAll)
        if (std::strcmp(n.name, k.of) == 0 && name == k.name) return out = Value::of(k.number), true;
    return false;
}
NativeFn methodOf(const Value& v, const std::string& name) {
    if (v.is(Sort::Str)) return among(kTextMethods, name);
    if (v.is(Sort::List)) return static_cast<List*>(v.o)->queue ? among(kQueueMethods, name) : among(kListMethods, name);
    if (v.is(Sort::Tuple)) return name == "index" ? lIndex : name == "count" ? lCount : nullptr;
    if (v.is(Sort::Dict)) return among(kDictMethods, name);
    if (v.is(Sort::Gadget)) return gadgetMethod(*static_cast<Gadget*>(v.o), name);
    return nullptr;
}

// ---- For the editor --------------------------------------------------------------------------------------------------------------------------------------------
void colourLine(const std::string& line, Language language, int& state, std::vector<Ink>& ink) {
    static const std::set<std::string> kPython = {"False", "None", "True", "and", "as", "assert", "break", "class", "continue", "def", "del", "elif", "else", "except", "finally", "for", "from",
                                                  "global", "if", "import", "in", "is", "lambda", "nonlocal", "not", "or", "pass", "raise", "return", "try", "while", "with"};
    static const std::set<std::string> kSketch = {"if", "else", "for", "while", "do", "switch", "case", "default", "break", "continue", "return", "int", "long", "short", "char", "byte", "bool",
                                                  "boolean", "float", "double", "void", "unsigned", "signed", "const", "static", "volatile", "true", "false", "String", "word", "enum", "struct",
                                                  "uint8_t", "int8_t", "uint16_t", "int16_t", "uint32_t", "int32_t", "size_t", "auto", "constexpr"};
    const bool python = language != Language::Arduino;
    ink.assign(line.size(), Ink::Plain);
    size_t i = 0;
    while (i < line.size()) {
        const char c = line[i];
        if (state == 1 || state == 2) {  // in a text over several lines
            const char q = state == 1 ? '"' : '\'';
            ink[i]       = Ink::Text;
            if (c == q && line.compare(i, 3, std::string(3, q)) == 0) {
                ink[i + 1] = ink[i + 2] = Ink::Text;
                i += 3, state = 0;
            } else {
                ++i;
            }
            continue;
        }
        if (state == 3) {  // in a /* comment */
            ink[i] = Ink::Comment;
            if (line.compare(i, 2, "*/") == 0) ink[i + 1] = Ink::Comment, i += 2, state = 0;
            else ++i;
            continue;
        }
        if (python ? c == '#' : line.compare(i, 2, "//") == 0) {
            std::fill(ink.begin() + static_cast<std::ptrdiff_t>(i), ink.end(), Ink::Comment);
            break;
        }
        if (!python && line.compare(i, 2, "/*") == 0) {
            state = 3;
            continue;
        }
        if (c == '"' || c == '\'') {
            if (python && line.compare(i, 3, std::string(3, c)) == 0) {
                ink[i] = ink[i + 1] = ink[i + 2] = Ink::Text;
                i += 3, state = c == '"' ? 1 : 2;
                continue;
            }
            ink[i++] = Ink::Text;
            while (i < line.size()) {
                ink[i] = Ink::Text;
                if (line[i] == '\\' && i + 1 < line.size()) ink[++i] = Ink::Text;
                else if (line[i] == c) break;
                ++i;
            }
            ++i;
            continue;
        }
        auto letter = [](char k) { return (k >= 'a' && k <= 'z') || (k >= 'A' && k <= 'Z') || k == '_' || (k & 0x80); };
        auto digit  = [](char k) { return k >= '0' && k <= '9'; };
        if (letter(c)) {
            size_t j = i;
            while (j < line.size() && (letter(line[j]) || digit(line[j]))) ++j;
            const std::string w   = line.substr(i, j - i);
            Ink               how = (python ? kPython : kSketch).count(w) ? Ink::Word : Ink::Plain;
            size_t            k   = j;
            while (k < line.size() && line[k] == ' ') ++k;
            if (how == Ink::Plain && k < line.size() && line[k] == '(') how = Ink::Known;  // it is called, or defined
            std::fill(ink.begin() + static_cast<std::ptrdiff_t>(i), ink.begin() + static_cast<std::ptrdiff_t>(j), how);
            i = j;
            continue;
        }
        if (digit(c)) {
            while (i < line.size() && (digit(line[i]) || letter(line[i]) || line[i] == '.')) ink[i++] = Ink::Number;
            continue;
        }
        if (!python && c == '#') {
            while (i < line.size() && line[i] != ' ') ink[i++] = Ink::Word;
            continue;
        }
        ++i;
    }
}

}  // namespace ckt
