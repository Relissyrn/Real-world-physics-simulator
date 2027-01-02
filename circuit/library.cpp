// =============================================================================
//  circuit/library.cpp  -  what Python brings along: functions, methods, modules
// =============================================================================
//  What has to do with pins (gpiozero, RPi.GPIO, machine, Arduino) is in
//  gadgets.cpp.
// =============================================================================
#include "arrays.hpp"
#include "linux.hpp"

#include <algorithm>
#include <cstdlib>
#include <set>

namespace ckt {

long long daysOf(int year, int month, int day);  // both in modules.cpp: days since 1 January 1970
void      dateOf(long long days, int& year, int& month, int& day);

Value number(double x, char kind) { return kind == 'b' ? Value::of(x != 0.0) : kind == 'i' ? Value::of(static_cast<long long>(x)) : Value::of(x); }

namespace {

constexpr double kPi = 3.14159265358979323846;

const std::string&  text(const Value& v) { return static_cast<Str*>(v.o)->s; }
std::vector<Value>& items(const Value& v) { return static_cast<List*>(v.o)->v; }
bool                isText(const Value* v) { return v && v->is(Sort::Str); }
bool                isCall(const Value* v) { return v && (v->is(Sort::Func) || v->is(Sort::Native) || v->is(Sort::Bound) || v->is(Sort::Class)); }

Did needs(Call& c, const char* what) { return c.raise("TypeError", std::string(what)); }

// ---- Values from values ------------------------------------------------------------------------------------------------------
std::string trimmed(const std::string& s, const char* which = " \t\r\n") {
    const size_t a = s.find_first_not_of(which), b = s.find_last_not_of(which);
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

// What a method like __int__() of a program's own class gives.
bool own(Call& c, const Value& v, const char* name, Did& did) {
    Value said;
    if (!v.is(Sort::Instance) || !c.m.asks(v, name, {}, said)) return false;
    return did = c.give(said), true;
}
Did toInt(Call& c) {
    const Value* v = c.get(0, "x");
    if (!v) return c.give(Value::of(0));
    if (Did did; own(c, *v, "__int__", did)) return did;
    if (v->is(Sort::Array)) {  // (with only one number in it)
        if (arrayOf(*v).count() != 1) return c.raise("TypeError", "only 0-dimensional arrays can be converted to Python scalars");
        Pair x;
        take(arrayOf(*v).kind, arrayOf(*v).at(), 0, 1, &x);
        if (isWhole(arrayOf(*v).kind)) return c.give(Value::of(wholeIn(c.m, *v)));
        long long n;
        return c.m.whole(x.real(), n) ? c.give(Value::of(n)) : Did::Raise;
    }
    if (v->broken()) {
        long long n;
        return c.m.whole(v->f, n) ? c.give(Value::of(n)) : Did::Raise;
    }
    if (v->whole()) return c.give(Value::of(v->i));
    if (!isText(v) && !v->is(Sort::Bytes)) return needs(c, "int() needs a number or a text");
    std::string s;
    for (char k : trimmed(isText(v) ? text(*v) : static_cast<Bytes*>(v->o)->text()))
        if (k != '_') s += k;
    int base = static_cast<int>(c.whole(1, "base", 10));
    if (base == 0 || base == 16 || base == 8 || base == 2) {
        const size_t sign = !s.empty() && (s[0] == '-' || s[0] == '+') ? 1 : 0;
        if (s.size() > sign + 1 && s[sign] == '0' && std::strchr("xXbBoO", s[sign + 1])) {
            const int own = (s[sign + 1] | 32) == 'x' ? 16 : (s[sign + 1] | 32) == 'o' ? 8 : 2;
            if (base == 0 || base == own) base = own, s.erase(sign, 2);
        } else if (base == 0) {
            base = 10;
        }
    }
    char* end = nullptr;
    errno     = 0;
    const long long n = s.empty() || base < 2 || base > 36 ? 0 : std::strtoll(s.c_str(), &end, base);
    if (!end || *end) return c.raise("ValueError", "invalid literal for int() with base " + std::to_string(base) + ": " + c.m.repr(*v));
    if (errno == ERANGE) return c.raise("OverflowError", "whole numbers end at 9.2e18 here");
    return c.give(Value::of(n));
}
Did toFloat(Call& c) {
    const Value* v = c.get(0, "x");
    if (!v) return c.give(Value::of(0.0));
    if (v->number()) return c.give(Value::of(v->real()));
    if (v->is(Sort::Array)) {
        if (arrayOf(*v).count() != 1) return c.raise("TypeError", "only 0-dimensional arrays can be converted to Python scalars");
        if (isPair(arrayOf(*v).kind)) return c.raise("TypeError", "a complex number cannot become a float: take its .real");
        double x;
        return take(arrayOf(*v).kind, arrayOf(*v).at(), 0, 1, &x), c.give(Value::of(x));
    }
    if (Did did; own(c, *v, "__float__", did)) return did;
    if (!isText(v) && !v->is(Sort::Bytes)) return needs(c, "float() needs a number or a text");
    const std::string s   = trimmed(isText(v) ? text(*v) : static_cast<Bytes*>(v->o)->text());
    char*             end = nullptr;
    const double      x   = s.empty() ? 0.0 : std::strtod(s.c_str(), &end);
    if (!end || *end || s.find_first_of("xX") != std::string::npos) return c.raise("ValueError", "could not convert string to float: " + c.m.repr(*v));
    return c.give(Value::of(x));
}
Did toText(Call& c) {
    std::string s;
    if (c.n > 0 && c.pos[0].is(Sort::Bytes) && c.has(1, "encoding")) {  // str(b"...", "utf-8")
        const Value* how = c.get(1, "encoding");
        std::string  wrong;
        s = decoded(static_cast<Bytes*>(c.pos[0].o)->text(), isText(how) ? text(*how) : "utf-8", !c.has(2, "errors"), wrong);
        return wrong.empty() ? c.give(c.m.str(s)) : c.raise("UnicodeDecodeError", wrong);
    }
    return c.n > 0 && !c.m.words(c.f, c.pos[0], s) ? Did::Raise : c.give(c.m.str(s));
}
Did toBool(Call& c) { return c.give(Value::of(c.n > 0 && c.m.truth(c.pos[0]))); }
template <Sort S>
Did toList(Call& c) {
    std::vector<Value> v;
    if (c.n > 0 && !c.m.iterate(c.pos[0], v)) return Did::Raise;
    return c.give(c.m.list(std::move(v), S));
}
bool fill(Call& c, Dict& d) {
    if (c.n > 0) {
        if (c.pos[0].is(Sort::Dict)) {
            const auto from = static_cast<Dict*>(c.pos[0].o)->v;
            for (const auto& [k, v] : from) c.m.store(d, k, v);
        } else if (const Value of = c.pos[0]; of.is(Sort::Instance) && c.m.own(of, "keys")) {  // something else that has names
            Value              names, v;
            std::vector<Value> all;
            if (!c.m.asks(of, "keys", {}, names) || !c.m.iterate(names, all)) return false;
            for (const Value& k : all) {
                if (!c.m.asks(of, "__getitem__", {k}, v)) return needs(c, "dict() needs pairs of a key and a value"), false;
                c.m.store(d, k, v);
            }
        } else {
            std::vector<Value> pairs;
            if (!c.m.iterate(c.pos[0], pairs)) return false;
            for (const Value& p : pairs) {
                std::vector<Value> two;
                if (!c.m.iterate(p, two)) return false;
                if (two.size() != 2) return needs(c, "dict() needs pairs of a key and a value"), false;
                c.m.store(d, two[0], two[1]);
            }
        }
    }
    if (c.names)
        for (size_t i = 0; i < c.names->size(); ++i) c.m.store(d, c.m.str(c.m.nameOf((*c.names)[i])), c.pos[c.n + static_cast<int>(i)]);
    return true;
}
Did toDict(Call& c) {
    Dict*       d    = c.m.make<Dict>();
    const Value held = Value::of(static_cast<Object*>(d));
    return fill(c, *d) ? c.give(held) : Did::Raise;
}

// ---- Built-in functions ------------------------------------------------------------------------------------------------------------
bool isStderr(const Value& v);  // sys.stderr
Did fPrint(Call& c) {
    const Value *sep = c.get(-1, "sep"), *end = c.get(-1, "end"), *file = c.get(-1, "file");
    const std::string        between = isText(sep) ? text(*sep) : " ", last = isText(end) ? text(*end) : "\n";
    const std::vector<Value> all(c.pos, c.pos + c.n);  // (a __str__ of the program's own may move the stack)
    const Value              to    = file && !file->isNone() ? *file : c.m.screens[0];
    const bool               flush = c.yes(-1, "flush", false);
    std::string              s, one;
    if (to.is(Sort::Instance)) {  // one of the program's own: its write() gets each part
        const Value* const fn = c.m.own(to, "write");
        if (!fn) return c.raise("AttributeError", std::string("'") + c.m.typeName(to) + "' object has no attribute 'write'");
        const Value write = *fn;
        Value       none;
        for (int i = 0; i <= c.n; ++i) {
            if (i > 0 && i < c.n && !c.m.callNow(c.f, write, {to, c.m.str(between)}, none)) return Did::Raise;
            if (i < c.n && !c.m.words(c.f, all[static_cast<size_t>(i)], one)) return Did::Raise;
            if (!c.m.callNow(c.f, write, {to, c.m.str(i < c.n ? one : last)}, none)) return Did::Raise;
        }
        if (const Value* const out = flush ? c.m.own(to, "flush") : nullptr; out && !c.m.callNow(c.f, Value(*out), {to}, none)) return Did::Raise;
        c.f.clock += 2e-5;
        return c.nothing();
    }
    for (int i = 0; i < c.n; ++i) {
        if (!c.m.words(c.f, all[static_cast<size_t>(i)], one)) return Did::Raise;
        s += (i > 0 ? between : "") + one;
    }
    s += last;
    c.m.toil(s.size());
    c.f.clock += 2e-5;
    if (isFile(&to)) return filePrint(c, to, s) ? c.nothing() : Did::Raise;
    if (isStderr(to)) c.m.warn(s);
    else c.m.print(s);
    return c.nothing();
}
Did fInput(Call& c) {
    if (c.f.stage == 0) {
        std::string asked;
        if (c.n > 0 && !c.m.words(c.f, c.pos[0], asked)) return Did::Raise;
        c.m.print(asked);
        c.f.stage = 1;
    }
    const bool   terminal = !c.m.system || c.m.system->feed(c.m);  // (what is typed there shows; what comes through a pipe does not)
    size_t       end      = c.m.typed.find('\n');
    if (end == std::string::npos && (c.m.typedOver || c.m.typedEnd)) {  // (typedEnd: Ctrl+D at its terminal, for this once)
        c.f.stage = 0, c.m.typedEnd = false;
        if (c.m.typed.empty()) return c.raise("EOFError", "EOF when reading a line");
        end = c.m.typed.size();
    } else if (end == std::string::npos) {
        if (c.m.system) return c.m.system->park(c.f), Did::Again;  // (whoever gives it a line wakes it)
        return waits(c.m, c.f, kForever), Did::Again;
    }
    const std::string line = c.m.typed.substr(0, end);
    c.m.typed.erase(0, end + 1);
    if (c.m.system && terminal) c.m.system->echo(line + "\n");
    else if (!c.m.system) c.m.print(line + "\n");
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
        if (const Value n = c.m.counted(c.pos[i]); n.whole()) c.pos[i] = n;
        else return needs(c, (std::string("range() needs whole numbers, not '") + c.m.typeName(c.pos[i]) + "'").c_str());
    if (c.n < 1 || c.n > 3) return needs(c, "range() takes 1 to 3 arguments");
    const long long a = c.n > 1 ? c.pos[0].i : 0, b = c.n > 1 ? c.pos[1].i : c.pos[0].i, by = c.n > 2 ? c.pos[2].i : 1;
    if (by == 0) return c.raise("ValueError", "range() arg 3 must not be zero");
    return c.give(Value::of(static_cast<Object*>(c.m.make<Range>(a, b, by))));
}
Did fAbs(Call& c) {
    if (Did did; c.n == 1 && own(c, c.pos[0], "__abs__", did)) return did;
    if (c.n == 1 && ofArrays(c.pos[0])) return c.give(turned(c.m, kMax, c.pos[0]));
    if (c.n != 1 || !c.pos[0].number()) return needs(c, "abs() needs one number");
    return c.give(c.pos[0].t == Value::tFloat ? Value::of(std::fabs(c.pos[0].f)) : Value::of(c.pos[0].i < 0 ? -c.pos[0].i : c.pos[0].i));
}
Did fRound(Call& c) {
    const Value *v = c.get(0, "number"), *digits = c.get(1, "ndigits");
    if (Value said; v && v->is(Sort::Instance) && c.m.asks(*v, "__round__", digits ? std::vector<Value>{*digits} : std::vector<Value>{}, said)) return c.give(said);
    if (v && v->t > Value::tObject && digits && !digits->isNone()) return c.give(settled(c.m, roundArray(c.m, asArray(c.m, *v), static_cast<int>(std::clamp(digits->i, -300ll, 300ll)))));
    if (!v || !v->number()) return c.raise("TypeError", v ? std::string("type ") + c.m.typeName(*v) + " doesn't define __round__ method" : "round() needs a number");
    if (digits && !digits->isNone()) {
        if (!digits->whole()) return needs(c, "round() needs a whole number of digits");
        const int n = static_cast<int>(std::clamp(digits->i, -20ll, 20ll));
        if (n >= 0) {
            if (v->whole()) return c.give(Value::of(v->i));
            char b[400];
            std::snprintf(b, sizeof b, "%.*f", n, v->f);
            return c.give(Value::of(std::strtod(b, nullptr)));
        }
        if (v->whole()) {
            long long p = 1;
            for (int i = 0; i > n && p < 1000000000000000000ll; --i) p *= 10;
            if (n < -18) return n == -19 && std::fabs(v->real()) > 5e18 ? c.raise("OverflowError", "whole numbers end at 9.2e18 here") : c.give(Value::of(0));
            const long long down = v->i / p, left = std::llabs(v->i % p), half = p / 2;
            const bool      away = left > half || (left == half && down % 2 != 0);  // (the middle goes to the even one, as in Python)
            const long long to   = down + (!away ? 0 : v->i < 0 ? -1 : 1);
            long long       rough;  // (it tells whether there is such a number)
            return c.m.whole(static_cast<double>(to) * static_cast<double>(p), rough) ? c.give(Value::of(to * p)) : Did::Raise;
        }
        const double p = std::pow(10.0, -n);
        return c.give(Value::of(std::nearbyint(v->f / p) * p));
    }
    if (v->whole()) return c.give(Value::of(v->i));
    long long n;
    return c.m.whole(std::nearbyint(v->f), n) ? c.give(Value::of(n)) : Did::Raise;  // (to the even one, as Python does)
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
        c.m.toil(sizeof(Value));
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
    if (Did did; c.n == 1 && own(c, c.pos[0], "__reversed__", did)) return did;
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
    if (Value said; c.pos[0].is(Sort::Instance) && c.m.asks(c.pos[0], "__divmod__", {c.pos[1]}, said) && !isUndecided(said)) return c.give(said);
    if (Value said; c.pos[1].is(Sort::Instance) && c.m.asks(c.pos[1], "__rdivmod__", {c.pos[0]}, said) && !isUndecided(said)) return c.give(said);
    if (!c.m.binary(kFloor, c.pos[0], c.pos[1], q) || !c.m.binary(kMod, c.pos[0], c.pos[1], r)) return Did::Raise;
    return c.give(c.m.list({q, r}, Sort::Tuple));
}
Did fPow(Call& c) {
    Value p;
    if (c.n < 2) return needs(c, "pow() needs two numbers");
    if (c.n == 3) {  // with a modulus, as in ciphers
        const Value &x = c.pos[0], &y = c.pos[1], &m = c.pos[2];
        if (!x.whole() || !y.whole() || !m.whole() || y.i < 0 || m.i <= 0) return c.raise("ValueError", "pow() with three values needs whole numbers, the second not below 0 and the third above it");
        const auto    mod = static_cast<std::uint64_t>(m.i);
        std::uint64_t base = static_cast<std::uint64_t>((x.i % m.i + m.i) % m.i), r = 1 % mod;
        auto          times = [mod](std::uint64_t a, std::uint64_t b) {
            std::uint64_t sum = 0;
            for (; b; b >>= 1, a = (a + a) % mod)
                if (b & 1) sum = (sum + a) % mod;
            return sum;
        };
        for (auto n = static_cast<std::uint64_t>(y.i); n; n >>= 1, base = times(base, base))
            if (n & 1) r = times(r, base);
        return c.give(Value::of(static_cast<long long>(r)));
    }
    if (!c.m.binary(kPow, c.pos[0], c.pos[1], p)) return Did::Raise;
    return c.give(p);
}
Did fChr(Call& c) {
    const long long n = c.whole(0, "i", -1);
    if (n < 0 || n > 0x10FFFF) return c.raise("ValueError", "chr() needs a number from 0 to 0x10ffff");
    return c.give(c.m.str(utf8(static_cast<unsigned long>(n))));
}
Did fOrd(Call& c) {
    if (c.n == 1 && c.pos[0].is(Sort::Bytes) && static_cast<Bytes*>(c.pos[0].o)->size() == 1) return c.give(Value::of(static_cast<int>(static_cast<unsigned char>(*static_cast<Bytes*>(c.pos[0].o)->data()))));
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
    const Value n = c.n == 1 ? c.m.counted(c.pos[0]) : Value();
    if (!n.whole()) return needs(c, "a whole number is needed");
    std::string s;
    return c.m.format(Value::of(n.i), std::string("#") + T, s) ? c.give(c.m.str(s)) : Did::Raise;
}
Did fRepr(Call& c) {
    std::string s;
    if (c.n != 1) return needs(c, "repr() needs one value");
    return c.m.words(c.f, c.pos[0], s, true) ? c.give(c.m.str(s)) : Did::Raise;
}
Did fFormat(Call& c) {
    if (c.n < 1) return needs(c, "format() needs a value");
    const Value       v    = c.pos[0];
    const std::string spec = c.n > 1 && isText(&c.pos[1]) ? text(c.pos[1]) : "";
    std::string       s;
    return (spec.empty() && !c.m.own(v, "__format__") ? c.m.words(c.f, v, s) : c.m.format(v, spec, s)) ? c.give(c.m.str(s)) : Did::Raise;
}
Did fHash(Call& c) {
    if (c.n != 1) return needs(c, "hash() needs one value");
    return c.give(Value::of(c.pos[0].whole() ? c.pos[0].i : static_cast<long long>(c.m.hash(c.pos[0]))));
}
Did fId(Call& c) {
    if (c.n != 1) return needs(c, "id() needs one thing");
    const Value& v = c.pos[0];
    if (v.t == Value::tObject) return c.give(Value::of(static_cast<long long>(reinterpret_cast<std::uintptr_t>(v.o))));
    return c.give(Value::of(0x100000000ll * (v.t + 1) + (v.t == Value::tFloat ? static_cast<long long>(c.m.hash(v)) & 0xFFFFFFF : v.isNone() ? 0 : v.i & 0xFFFFFFF) * 16));  // (equal numbers are one thing here)
}
Did fCallable(Call& c) { return c.give(Value::of(c.n > 0 && isCall(&c.pos[0]) && !isEllipsis(c.pos[0]) && !isUndecided(c.pos[0]))); }
Did fSetattr(Call& c) {
    Did did;
    if (c.n != 3 || !isText(&c.pos[1])) return needs(c, "setattr() needs a thing, a name and a value");
    if (Value said; c.pos[0].is(Sort::Instance) && c.m.asks(c.pos[0], "__setattr__", {c.pos[1], c.pos[2]}, said)) return c.nothing();
    if (!c.m.setAttribute(c.f, c.pos[0], c.m.name(text(c.pos[1])), c.pos[2], did)) return Did::Raise;
    return did == Did::Again ? did : c.nothing();
}
Did fIter(Call& c) {
    Value it;
    if (c.n != 1) return needs(c, "iter() needs a list, a text or the like");
    if (c.pos[0].is(Sort::Gen)) return c.give(c.pos[0]);
    return c.m.iterator(c.pos[0], it) ? c.give(it) : Did::Raise;
}
Did fNext(Call& c) {
    Value v;
    if (c.n > 0 && c.pos[0].is(Sort::Gen)) return nextOf(c);
    if (c.n > 0 && c.pos[0].is(Sort::Iter) && static_cast<Iter*>(c.pos[0].o)->over.is(Sort::Gen)) return c.pos[0] = Value(static_cast<Iter*>(c.pos[0].o)->over), nextOf(c);
    if (Value it; c.n > 0 && c.m.own(c.pos[0], "__next__") && c.m.iterator(c.pos[0], it)) return c.m.next(*static_cast<Iter*>(it.o), v) ? c.give(v) : c.n > 1 ? c.give(c.pos[1]) : c.raise("StopIteration", "");
    if (c.n < 1 || !c.pos[0].is(Sort::Iter)) return needs(c, "next() needs what iter() gives");
    if (c.m.next(*static_cast<Iter*>(c.pos[0].o), v)) return c.give(v);
    return c.n > 1 ? c.give(c.pos[1]) : c.raise("StopIteration", "");
}
Did fExit(Call& c) {
    if (c.n > 0 && isText(&c.pos[0])) c.m.warn(text(c.pos[0]) + "\n");
    c.m.blame("SystemExit", "");
    // (What it ends with: a number, or 1 after words.)
    static_cast<Instance*>(c.m.thrown_.o)->attrs.back().second =
        c.n > 0 && !c.pos[0].isNone() ? c.m.list({isText(&c.pos[0]) ? Value::of(1) : c.pos[0]}, Sort::Tuple) : c.m.list({}, Sort::Tuple);  // (nothing, or None: 0)
    return Did::Raise;
}
Did fHasattr(Call& c) {
    Value v;
    if (c.n != 2 || !isText(&c.pos[1])) return needs(c, "hasattr() needs a thing and a name");
    const Did d = c.m.attributeOf(c.f, c.pos[0], c.m.name(text(c.pos[1])), v);
    if (d == Did::Again || (d == Did::Raise && !c.m.isError(c.m.thrown_, "AttributeError"))) return d;
    c.m.thrown_ = Value();
    return c.give(Value::of(d == Did::Done));
}
Did fGetattr(Call& c) {
    Value v;
    if (c.n < 2 || !isText(&c.pos[1])) return needs(c, "getattr() needs a thing and a name");
    const int id = c.m.name(text(c.pos[1]));
    if (const Special* p = c.m.special(c.pos[0], id); p && p->kind == Special::Property && c.n < 3) {
        c.m.wanted.gen = p->get, c.m.wanted.sent = c.pos[0];
        return Did::Run;
    }
    const Did d = c.m.attributeOf(c.f, c.pos[0], id, v);
    if (d == Did::Done) return c.give(v);
    if (d == Did::Again || c.n < 3 || !c.m.isError(c.m.thrown_, "AttributeError")) return d;
    c.m.thrown_ = Value();
    return c.give(c.pos[2]);
}
Did fSuper(Call& c) { return c.raise("RuntimeError", "super() can only be used in a method of a class, followed by a dot and a name"); }

Did fType(Call& c);
Did fSet(Call& c);
Did fFrozen(Call& c);
Did fIsinstance(Call& c);
Did fSlice(Call& c);
template <Special::Kind K>
Did fSpecial(Call& c) {
    const Value *get = c.get(0, "fget"), *set = c.get(1, "fset");
    if (!isCall(get)) return needs(c, "a function is needed here");
    Special*    p    = c.m.make<Special>(K);
    const Value held = Value::of(static_cast<Object*>(p));
    p->get = *get;
    if (set && isCall(set)) p->set = *set;
    if (const Value* const drop = c.get(2, "fdel"); drop && isCall(drop)) p->drop = *drop;
    return c.give(held);
}

Did fNothing(Call& c) { return c.raise("TypeError", "'ellipsis' object is not callable"); }
Did fUndecided(Call& c) { return c.raise("TypeError", "'NotImplementedType' object is not callable"); }
struct Named {
    const char* name;
    NativeFn    fn;
};
const Named kFunctions[] = {
    {"print", fPrint}, {"input", fInput}, {"open", fileOpen}, {"len", fLen}, {"range", fRange}, {"int", toInt}, {"float", toFloat}, {"complex", toComplex}, {"str", toText}, {"bool", toBool}, {"list", toList<Sort::List>},
    {"tuple", toList<Sort::Tuple>}, {"dict", toDict}, {"abs", fAbs}, {"round", fRound}, {"min", fBest<kLess>}, {"max", fBest<kGreater>}, {"sum", fSum}, {"sorted", fSorted},
    {"reversed", fReversed}, {"enumerate", fEnumerate}, {"zip", fZip}, {"map", fMap<false>}, {"filter", fMap<true>}, {"any", fEvery<false>}, {"all", fEvery<true>}, {"divmod", fDivmod},
    {"pow", fPow}, {"chr", fChr}, {"ord", fOrd}, {"hex", fBased<'x'>}, {"bin", fBased<'b'>}, {"oct", fBased<'o'>}, {"repr", fRepr}, {"format", fFormat}, {"callable", fCallable},
    {"exit", fExit}, {"quit", fExit}, {"hasattr", fHasattr}, {"getattr", fGetattr}, {"super", fSuper}, {"type", fType}, {"isinstance", fIsinstance}, {"set", fSet}, {"frozenset", fFrozen}, {"slice", fSlice},
    {"Ellipsis", fNothing}, {"NotImplemented", fUndecided}, {"property", fSpecial<Special::Property>}, {"staticmethod", fSpecial<Special::Static>}, {"classmethod", fSpecial<Special::Whole>},
    {"iter", fIter}, {"next", fNext}, {"setattr", fSetattr}, {"hash", fHash}, {"id", fId}, {"bytes", toBytes<Bytes::Fixed>}, {"bytearray", toBytes<Bytes::Array>}, {"memoryview", toBytes<Bytes::View>}};

const char* const kErrors[][2] = {  // each with what it is a special case of
    {"BaseException", nullptr}, {"Exception", "BaseException"}, {"KeyboardInterrupt", "BaseException"}, {"SystemExit", "BaseException"}, {"ArithmeticError", "Exception"},
    {"ZeroDivisionError", "ArithmeticError"}, {"OverflowError", "ArithmeticError"}, {"LookupError", "Exception"}, {"IndexError", "LookupError"}, {"KeyError", "LookupError"},
    {"ValueError", "Exception"}, {"TypeError", "Exception"}, {"AttributeError", "Exception"}, {"NameError", "Exception"}, {"UnboundLocalError", "NameError"}, {"RuntimeError", "Exception"},
    {"UnicodeError", "ValueError"}, {"UnicodeDecodeError", "UnicodeError"}, {"UnicodeEncodeError", "UnicodeError"}, {"struct.error", "Exception"}, {"EOFError", "Exception"},
    {"NotImplementedError", "RuntimeError"}, {"RecursionError", "RuntimeError"}, {"OSError", "Exception"}, {"TimeoutError", "OSError"}, {"FileNotFoundError", "OSError"}, {"FileExistsError", "OSError"},
    {"IsADirectoryError", "OSError"}, {"NotADirectoryError", "OSError"}, {"UnsupportedOperation", "OSError"}, {"JSONDecodeError", "ValueError"}, {"PermissionError", "OSError"}, {"ImportError", "Exception"},
    {"BlockingIOError", "OSError"}, {"ChildProcessError", "OSError"}, {"InterruptedError", "OSError"}, {"ProcessLookupError", "OSError"}, {"ConnectionError", "OSError"}, {"BrokenPipeError", "ConnectionError"},
    {"ConnectionAbortedError", "ConnectionError"}, {"ConnectionRefusedError", "ConnectionError"}, {"ConnectionResetError", "ConnectionError"}, {"FloatingPointError", "ArithmeticError"},
    {"BufferError", "Exception"}, {"ReferenceError", "Exception"}, {"SyntaxError", "Exception"}, {"IndentationError", "SyntaxError"}, {"SystemError", "Exception"}, {"UnicodeTranslateError", "UnicodeError"},
    {"Warning", "Exception"}, {"UserWarning", "Warning"}, {"DeprecationWarning", "Warning"}, {"PendingDeprecationWarning", "Warning"}, {"RuntimeWarning", "Warning"}, {"FutureWarning", "Warning"},
    {"ResourceWarning", "Warning"}, {"ImportWarning", "Warning"}, {"SyntaxWarning", "Warning"}, {"UnicodeWarning", "Warning"}, {"BytesWarning", "Warning"}, {"object", nullptr},
    {"ModuleNotFoundError", "ImportError"}, {"MemoryError", "Exception"}, {"AssertionError", "Exception"}, {"StopIteration", "Exception"}, {"StopAsyncIteration", "Exception"}, {"GeneratorExit", "BaseException"}, {"StatisticsError", "ValueError"}, {"BadPinFactory", "Exception"},
    {"numpy._core._exceptions.UFuncTypeError", "TypeError"}, {"numpy.exceptions.AxisError", "ValueError"}, {"numpy.linalg.LinAlgError", "ValueError"}, {"cv2.error", "Exception"},
    {"onnxruntime.capi.onnxruntime_pybind11_state.Fail", "Exception"}, {"onnxruntime.capi.onnxruntime_pybind11_state.InvalidArgument", "Exception"},
    {"onnxruntime.capi.onnxruntime_pybind11_state.NoSuchFile", "Exception"}, {"onnxruntime.capi.onnxruntime_pybind11_state.NoModel", "Exception"},
    {"onnxruntime.capi.onnxruntime_pybind11_state.EngineError", "Exception"},
    {"onnxruntime.capi.onnxruntime_pybind11_state.RuntimeException", "Exception"},
    {"onnxruntime.capi.onnxruntime_pybind11_state.InvalidProtobuf", "Exception"}, {"onnxruntime.capi.onnxruntime_pybind11_state.ModelLoaded", "Exception"},
    {"onnxruntime.capi.onnxruntime_pybind11_state.NotImplemented", "Exception"}, {"onnxruntime.capi.onnxruntime_pybind11_state.InvalidGraph", "Exception"},
    {"onnxruntime.capi.onnxruntime_pybind11_state.EPFail", "Exception"},
    {"lgpio.error", "Exception"}, {"GPIOPinInUse", "Exception"}, {"GPIOPinMissing", "ValueError"}, {"PinInvalidPin", "ValueError"}, {"OutputDeviceBadValue", "ValueError"}, {"InputDeviceError", "Exception"}, {"DistanceSensorNoEcho", "Exception"}};

Value native(Machine& m, NativeFn fn, const char* name) { return Value::of(static_cast<Object*>(m.make<Native>(fn, name))); }

Did fType(Call& c) {
    if (c.n == 3 && isText(&c.pos[0])) {  // type(name, bases, what it has): a new class
        const Value &bases = c.pos[1], &has = c.pos[2];
        if (!bases.is(Sort::Tuple)) return c.raise("TypeError", std::string("type.__new__() argument 2 must be tuple, not ") + c.m.typeName(bases));
        if (!has.is(Sort::Dict)) return c.raise("TypeError", std::string("type.__new__() argument 3 must be dict, not ") + c.m.typeName(has));
        for (const Value& b : items(bases))
            if (!b.is(Sort::Class)) return c.raise("TypeError", "a class can only be made from another class");
        Class* const x    = c.m.make<Class>();
        const Value  made = Value::of(static_cast<Object*>(x));
        x->name           = static_cast<Str*>(c.pos[0].o)->s;
        x->code           = c.f.frames.empty() ? 0 : c.f.frames.back().code;
        if (!heir(*x, items(bases))) return c.raise("TypeError", "Cannot create a consistent method resolution\norder (MRO) for bases");
        for (const auto& [key, v] : static_cast<Dict*>(has.o)->v)
            if (key.is(Sort::Str)) x->attrs.emplace_back(c.m.name(static_cast<Str*>(key.o)->s), v);
        if (Value fn = c.m.toldOf(made), said; fn.is(Sort::Func) && !c.m.callNow(c.f, fn, {made}, said)) return Did::Raise;
        return c.give(made);
    }
    if (c.n != 1) return needs(c, "type() takes 1 or 3 arguments");
    return c.give(c.m.kindOf(c.pos[0]));
}
bool isOne(Machine& m, const Value& v, const Value& cls, int depth = 0) {
    if (cls.is(Sort::Tuple)) return depth < 20 && std::any_of(items(cls).begin(), items(cls).end(), [&](const Value& k) { return isOne(m, v, k, depth + 1); });
    if (cls.is(Sort::Class)) {
        const Class& k = *static_cast<Class*>(cls.o);
        if (k.name == "object" || (v.is(Sort::Instance) && m.subclass(static_cast<Instance*>(v.o)->cls, cls))) return true;
        return (k.code < 0 && k.name == m.typeName(v)) || (k.code >= 0 && fitsAbstract(m, v, k));  // types.FunctionType, collections.abc.Iterable
    }
    if (cls.isNone()) return v.isNone();  // (int | None)
    if (!cls.is(Sort::Native)) return false;
    const char* name = static_cast<Native*>(cls.o)->name;
    if (std::strncmp(name, "numpy.", 6) == 0) return isArrayType(name, v);
    if (v.is(Sort::Array) && std::strcmp(name, "complex") == 0) return arrayOf(v).single && arrayOf(v).kind != Number::C64;
    if (v.t == Value::tReal && v.kind == Number::F64 && std::strcmp(name, "float") == 0) return true;  // (np.float64 is a float, too)
    return std::strcmp(name, m.typeName(v)) == 0 || (std::strcmp(name, "int") == 0 && v.t == Value::tBool);
}
Did fFrozen(Call& c) {
    if (c.n > 0 && c.pos[0].is(Sort::Set) && static_cast<Dict*>(c.pos[0].o)->frozen) return c.give(c.pos[0]);
    const Did went = fSet(c);
    if (went == Did::Done) static_cast<Dict*>(c.out.o)->frozen = true;
    return went;
}
Did fSet(Call& c) {
    std::vector<Value> v;
    if (c.n > 0 && !c.m.iterate(c.pos[0], v)) return Did::Raise;
    Dict*       d    = c.m.make<Dict>(Sort::Set);
    const Value held = Value::of(static_cast<Object*>(d));
    for (const Value& x : v) c.m.toil(sizeof(Value)), c.m.store(*d, x, Value::none());
    return c.give(held);
}
Did fSlice(Call& c) {  // slice(stop), slice(start, stop), slice(start, stop, step)
    if (c.n < 1 || c.n > 3) return needs(c, "slice() needs one, two or three values");
    const Value no = Value::none(), s = c.m.list({c.n > 1 ? c.pos[0] : no, c.n > 1 ? c.pos[1] : c.pos[0], c.n > 2 ? c.pos[2] : no}, Sort::Tuple);
    static_cast<List*>(s.o)->slice = true;
    return c.give(s);
}
Did sIndices(Call& c) {  // where it begins and ends in a row of n, and its steps
    const std::vector<Value>& v = items(c.self);
    long long                 from, to, step;
    if (c.n != 1 || !c.pos[0].whole()) return needs(c, "indices() needs a whole number: how long the row is");
    if (!c.m.cut(c.pos[0].i, v[0], v[1], v[2], from, to, step)) return Did::Raise;
    return c.give(c.m.list({Value::of(from), Value::of(to), Value::of(step)}, Sort::Tuple));
}
Did fIsinstance(Call& c) {
    if (c.n != 2) return needs(c, "isinstance() needs a value and a type");
    return c.give(Value::of(isOne(c.m, c.pos[0], c.pos[1])));
}

// ---- Methods of texts -------------------------------------------------------------------------------------------------------------------
std::string mine(const Call& c) { return c.m.toil(text(c.self).size()), text(c.self); }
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
    // (character by character, not byte by byte: a degree sign has two)
    if constexpr (Side <= 0)
        for (size_t end = a; a < b; a = end) {
            while (++end < b && (s[end] & 0xC0) == 0x80) {}
            if (c.m.search(which, s.substr(a, end - a)) == std::string::npos) break;
        }
    if constexpr (Side >= 0)
        for (size_t end = b; a < b; b = end) {
            while (--end > a && (s[end] & 0xC0) == 0x80) {}
            if (c.m.search(which, s.substr(end, b - end)) == std::string::npos) break;
        }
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
        while (most-- != 0 && (at = c.m.search(s, sep, from)) != std::string::npos) v.push_back(c.m.str(s.substr(from, at - from))), from = at + sep.size();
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
// The same from the end on: it matters if not all is to be split.
Did sSplitRight(Call& c) {
    long long most = c.whole(1, "maxsplit", -1);
    if (most < 0) return sSplit(c);
    const std::string  s   = mine(c);
    const Value*       by  = c.get(0, "sep");
    const std::string  sep = isText(by) ? text(*by) : "";
    const auto         gap = [](char k) { return std::strchr(" \t\r\n", k) != nullptr && k != 0; };
    std::vector<Value> v;
    size_t             end = s.size();
    if (isText(by) && sep.empty()) return c.raise("ValueError", "empty separator");
    if (!sep.empty()) {
        for (size_t at; most-- > 0 && end >= sep.size() && (at = s.rfind(sep, end - sep.size())) != std::string::npos; end = at) v.push_back(c.m.str(s.substr(at + sep.size(), end - at - sep.size())));
        v.push_back(c.m.str(s.substr(0, end)));
    } else {
        while (true) {
            while (end > 0 && gap(s[end - 1])) --end;
            if (end == 0) break;
            size_t from = end;
            if (most-- > 0) while (from > 0 && !gap(s[from - 1])) --from;
            else from = 0;  // (the rest as it is)
            v.push_back(c.m.str(s.substr(from, end - from)));
            end = from;
        }
    }
    c.m.toil(s.size());
    std::reverse(v.begin(), v.end());
    return c.give(c.m.list(std::move(v)));
}
template <bool Last>
Did sPartition(Call& c) {
    if (c.n < 1 || !isText(&c.pos[0])) return needs(c, "a text is needed");
    const std::string s = mine(c), by = text(c.pos[0]);
    if (by.empty()) return c.raise("ValueError", "empty separator");
    size_t at = c.m.search(s, by, 0);
    if constexpr (Last) at = at == std::string::npos ? at : s.rfind(by);
    if (at == std::string::npos) return c.give(c.m.list({c.m.str(Last ? "" : s), c.m.str(""), c.m.str(Last ? s : "")}, Sort::Tuple));
    return c.give(c.m.list({c.m.str(s.substr(0, at)), c.m.str(by), c.m.str(s.substr(at + by.size()))}, Sort::Tuple));
}
template <bool End>
Did sRemove(Call& c) {
    if (c.n < 1 || !isText(&c.pos[0])) return needs(c, "a text is needed");
    const std::string s = mine(c), &t = text(c.pos[0]);
    if (t.size() > s.size() || s.compare(End ? s.size() - t.size() : 0, t.size(), t) != 0) return c.give(c.m.str(s));
    return c.give(c.m.str(End ? s.substr(0, s.size() - t.size()) : s.substr(t.size())));
}
Did sSwapcase(Call& c) {
    std::string s = mine(c);
    for (char& k : s) k = k >= 'a' && k <= 'z' ? static_cast<char>(k - 32) : k >= 'A' && k <= 'Z' ? static_cast<char>(k + 32) : k;
    return c.give(c.m.str(s));
}
template <bool Upper>
Did sCased(Call& c) {
    const std::string s = mine(c);
    const auto        has = [&s](char a, char z) { return std::any_of(s.begin(), s.end(), [&](char k) { return k >= a && k <= z; }); };
    return c.give(Value::of(Upper ? has('A', 'Z') && !has('a', 'z') : has('a', 'z') && !has('A', 'Z')));
}
Did sSplitlines(Call& c) {
    std::vector<Value> v;
    const std::string  s = mine(c);
    for (size_t from = 0; from < s.size();) {
        const size_t at = std::min(s.find_first_of("\r\n", from), s.size());
        const size_t next = std::min(s.size(), at + (s.compare(at < s.size() ? at : 0, 2, "\r\n") == 0 ? 2 : 1));
        v.push_back(c.m.str(s.substr(from, (c.yes(0, "keepends", false) ? next : at) - from)));
        from = next;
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
        if (i) s += text(c.self);
        s += text(v[i]);
        if (s.size() > kLongestText) return c.raise("MemoryError", "the text gets too long");
    }
    return c.give(c.m.str(std::move(s)));
}
Did sReplace(Call& c) {
    if (c.n < 2 || !isText(&c.pos[0]) || !isText(&c.pos[1]) || text(c.pos[0]).empty()) return needs(c, "replace() needs two texts");
    const std::string &s = text(c.self), &a = text(c.pos[0]), &b = text(c.pos[1]);
    std::string        r;
    size_t             from = 0;
    long long          most = c.whole(2, "count", -1);
    for (size_t at; most-- != 0 && (at = c.m.search(s, a, from)) != std::string::npos; from = at + a.size()) {
        r.append(s, from, at - from).append(b);
        if (r.size() > kLongestText) return c.raise("MemoryError", "the text gets too long");
    }
    return c.give(c.m.str(r.append(s, from, std::string::npos)));
}
// What is left of the text from 'start' to 'end', the second and third argument, in bytes. (They count characters, from the end if
// they are below 0.) False: nothing, not even an empty text.
bool between(Call& c, size_t& from, size_t& to) {
    const std::string& s = text(c.self);
    long long          n = 0;
    c.m.length(c.self, n);
    c.m.toil(3 * s.size());
    long long a = c.whole(1, nullptr, 0), b = c.whole(2, nullptr, n);
    if (a < 0) a = std::max(0ll, a + n);
    b = std::min(n, b < 0 ? std::max(0ll, b + n) : b);
    if (a > b) return false;
    auto byte = [&](long long k) {
        if (n == static_cast<long long>(s.size())) return static_cast<size_t>(k);
        size_t i = 0;
        for (; i < s.size(); ++i)
            if ((s[i] & 0xC0) != 0x80 && k-- == 0) break;
        return i;
    };
    from = byte(a), to = byte(b);
    return true;
}
// find, index, rfind, rindex
template <bool Must, bool Last>
Did sFind(Call& c) {
    if (c.n < 1 || !isText(&c.pos[0])) return needs(c, "a text is needed");
    const std::string &s = text(c.self), &t = text(c.pos[0]);
    size_t             from, to, at = std::string::npos;
    if (between(c, from, to))
        for (size_t k = c.m.search(s, t, from); k != std::string::npos && k + t.size() <= to; k = c.m.search(s, t, k + 1)) {
            at = k;
            if constexpr (!Last) break;
        }
    if (at == std::string::npos) return Must ? c.raise("ValueError", "substring not found") : c.give(Value::of(-1));
    return c.give(Value::of(static_cast<long long>(at) - std::count_if(s.begin(), s.begin() + static_cast<std::ptrdiff_t>(at), [](char k) { return (k & 0xC0) == 0x80; })));
}
template <bool End>
Did sStarts(Call& c) {
    if (c.n < 1) return needs(c, "a text is needed");
    std::vector<Value> which{c.pos[0]};
    if (c.pos[0].is(Sort::Tuple)) which = items(c.pos[0]);
    size_t            from, to;
    const bool        any = between(c, from, to);
    const std::string s   = any ? text(c.self).substr(from, to - from) : "";
    bool              yes = false;
    for (const Value& w : which) {
        if (!isText(&w)) return needs(c, "a text is needed");
        const std::string& t = text(w);
        yes = yes || (any && t.size() <= s.size() && s.compare(End ? s.size() - t.size() : 0, t.size(), t) == 0);
    }
    return c.give(Value::of(yes));
}
Did sCount(Call& c) {
    if (c.n < 1 || !isText(&c.pos[0]) || text(c.pos[0]).empty()) return needs(c, "count() needs a text");
    const std::string &s = text(c.self), &t = text(c.pos[0]);
    long long          n = 0;
    size_t             from, to;
    if (between(c, from, to))
        for (size_t at = c.m.search(s, t, from); at != std::string::npos && at + t.size() <= to; at = c.m.search(s, t, at + t.size())) ++n;
    return c.give(Value::of(n));
}
template <char Align>
Did sAlign(Call& c) {  // ljust, rjust, center, zfill
    const std::string fill = Align == '0' ? "0" : c.n > 1 && isText(&c.pos[1]) ? text(c.pos[1]) : " ", s = mine(c);
    if (std::count_if(fill.begin(), fill.end(), [](char k) { return (k & 0xC0) != 0x80; }) != 1) return needs(c, "The fill character must be exactly one character long");
    long long n = 0;
    c.m.length(c.self, n);
    const long long width = std::clamp(c.whole(0, "width", 0), 0ll, 2ll * static_cast<long long>(kLongestText)), pad = std::max(0ll, width - n);
    if (static_cast<size_t>(pad) * fill.size() > kLongestText) return c.raise("MemoryError", "the text gets too long");
    const long long left = Align == '<' ? 0 : Align == '^' ? pad / 2 + (pad & width & 1) : pad;  // (where center() puts the odd one, '^' does not)
    const size_t    sign = Align == '0' && !s.empty() && (s[0] == '-' || s[0] == '+') ? 1 : 0;
    std::string     r    = s.substr(0, sign);
    for (long long i = 0; i < left; ++i) r += fill;
    r.append(s, sign, std::string::npos);
    for (long long i = left; i < pad; ++i) r += fill;
    c.m.toil(r.size());
    return c.give(c.m.str(std::move(r)));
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
Did sEncode(Call& c) {
    const Value*      how = c.get(0, "encoding");
    const std::string s = mine(c), code = isText(how) ? text(*how) : "utf-8";
    const bool        ascii = code == "ascii" || code == "us-ascii" || code == "ASCII", latin = code == "latin-1" || code == "latin1" || code == "iso-8859-1";
    if (!ascii && !latin) return code == "utf-8" || code == "utf8" || code == "UTF-8" ? c.give(c.m.data(s)) : c.raise("LookupError", "unknown encoding: " + code);
    const Value* errors = c.get(1, "errors");
    const bool   strict = !isText(errors) || text(*errors) == "strict", marks = isText(errors) && text(*errors) == "replace";
    std::string  r;
    long long    n = 0;
    for (size_t i = 0; i < s.size(); ++n) {
        const auto    b    = static_cast<unsigned char>(s[i]);
        const size_t  more = b < 0x80 ? 0 : b < 0xE0 ? 1 : b < 0xF0 ? 2 : 3;
        unsigned long u    = b < 0x80 ? b : b < 0xE0 ? b & 31u : b < 0xF0 ? b & 15u : b & 7u;
        for (size_t k = 1; k <= more && i + k < s.size(); ++k) u = u << 6 | (static_cast<unsigned char>(s[i + k]) & 63u);
        i += more + 1;
        if (u < (latin ? 256u : 128u)) r += static_cast<char>(u);
        else if (strict) return c.raise("UnicodeEncodeError", "'" + code + "' codec can't encode character '" + utf8(u) + "' in position " + std::to_string(n) + ": ordinal not in range(" + (latin ? "256)" : "128)"));
        else if (marks) r += '?';
    }
    return c.give(c.m.data(std::move(r)));
}
// str.format(): {} {1} {name} {0.x} {d[key]} {x!r} {x:>{width}}
struct Filling {
    Call&                                      c;
    std::vector<Value>                         given;
    std::vector<std::pair<std::string, Value>> named;
    int                                        next = 0;  // -1: the text counts by itself
    Value                                      from = Value();  // format_map(): where the names are looked up

    bool fail(const char* cls, const std::string& why) { return c.m.blame(cls, why); }
    static bool digits(const std::string& s) { return !s.empty() && s.size() < 10 && s.find_first_not_of("0123456789") == std::string::npos; }
    bool        value(const std::string& which, Value& v) {
        const size_t      end   = std::min(which.size(), which.find_first_of(".["));
        const std::string first = which.substr(0, end);
        const bool        own   = digits(first);
        if (own || first.empty()) {
            if (own && next > 0) return fail("ValueError", "cannot switch from automatic field numbering to manual field specification");
            if (!own && next < 0) return fail("ValueError", "cannot switch from manual field specification to automatic field numbering");
            const size_t n = own ? static_cast<size_t>(std::atoi(first.c_str())) : static_cast<size_t>(next++);
            if (own) next = -1;
            if (n >= given.size()) return fail("IndexError", "Replacement index " + std::to_string(n) + " out of range for positional args tuple");
            v = given[n];
        } else if (!from.nothing()) {
            const Value key = c.m.str(first);
            if (from.is(Sort::Instance) ? !c.m.asks(from, "__getitem__", {key}, v) && !fail("TypeError", "format_map() needs a dictionary") : !c.m.item(from, key, v)) return false;
        } else {
            const auto it = std::find_if(named.begin(), named.end(), [&](const auto& k) { return k.first == first; });
            if (it == named.end()) return c.m.blame("KeyError", c.m.str(first));
            v = it->second;
        }
        for (size_t i = end; i < which.size();) {
            Value x;
            if (which[i] == '.') {
                const size_t to = std::min(which.size(), which.find_first_of(".[", i + 1));
                const Did    d  = c.m.attributeOf(c.f, v, c.m.name(which.substr(i + 1, to - i - 1)), x);
                if (d != Did::Done) return d == Did::Raise ? false : fail("RuntimeError", "format() cannot wait for this value");
                i = to;
            } else {
                const size_t to = which.find(']', i);
                if (which[i] != '[' || to == std::string::npos) return fail("ValueError", "Missing ']' in format string");
                const std::string key = which.substr(i + 1, to - i - 1);
                if (!c.m.item(v, digits(key) ? Value::of(std::atoi(key.c_str())) : c.m.str(key), x)) return false;
                i = to + 1;
            }
            v = x;
        }
        return true;
    }
    bool write(const std::string& s, int level, std::string& out) {
        constexpr size_t kNone = std::string::npos;
        if (level > 1) return fail("ValueError", "Max string recursion exceeded");
        for (size_t i = 0; i < s.size(); ++i) {
            if ((s[i] == '{' || s[i] == '}') && i + 1 < s.size() && s[i + 1] == s[i]) {
                out += s[i++];
                continue;
            }
            if (s[i] == '}') return fail("ValueError", "Single '}' encountered in format string");
            if (s[i] != '{') {
                out += s[i];
                continue;
            }
            size_t j = i + 1, mark = kNone;  // the end, and where ! or : begins
            for (int open = 1; j < s.size(); ++j) {
                if (mark == kNone && s[j] == '[') j = std::min(s.find(']', j), s.size() - 1);
                else if (mark == kNone && (s[j] == ':' || s[j] == '!')) mark = j;
                else if (s[j] == '{') ++open;
                else if (s[j] == '}' && --open == 0) break;
            }
            if (j >= s.size()) return fail("ValueError", i + 1 >= s.size() ? "Single '{' encountered in format string" : "expected '}' before end of string");
            size_t            at    = std::min(mark, j);
            const std::string which = s.substr(i + 1, at - i - 1);
            char              how   = 0;
            if (s[at] == '!') {
                how = s[at + 1], at += 2;
                if (how != 'r' && how != 's' && how != 'a') return fail("ValueError", std::string("Unknown conversion specifier '") + how + "'");
                if (at < j && s[at] != ':') return fail("ValueError", "expected ':' after conversion specifier");
            }
            Value       v;
            std::string spec, one;
            if (!value(which, v)) return false;
            if (at < j && !write(s.substr(at + 1, j - at - 1), level + 1, spec)) return false;
            if (how || spec.empty()) {
                if (!how && c.m.own(v, "__format__") ? !c.m.format(v, spec, one) : !c.m.words(c.f, v, one, how == 'r' || how == 'a')) return false;
                if (!spec.empty()) v = c.m.str(one);
            }
            if (!spec.empty() && !c.m.format(v, spec, one)) return false;
            out += one;
            if (out.size() > kLongestText) return fail("MemoryError", "the text gets too long");
            i = j;
        }
        return true;
    }
};
Did sFormat(Call& c) {
    Filling f{c, std::vector<Value>(c.pos, c.pos + c.n), {}, 0};
    for (size_t i = 0; c.names && i < c.names->size(); ++i) f.named.emplace_back(c.m.nameOf((*c.names)[i]), c.pos[c.n + static_cast<int>(i)]);
    const std::string s = text(c.self);
    std::string       out;
    return f.write(s, 0, out) ? c.give(c.m.str(std::move(out))) : Did::Raise;
}
Did sFormatMap(Call& c) {
    if (c.n != 1) return needs(c, "format_map() needs a dictionary");
    Filling     f{c, {}, {}, 0, c.pos[0]};
    std::string out;
    return f.write(std::string(text(c.self)), 0, out) ? c.give(c.m.str(std::move(out))) : Did::Raise;
}
const Named kTextMethods[] = {
    {"format_map", sFormatMap}, {"upper", sUpper}, {"lower", sLower}, {"capitalize", sCapitalize}, {"title", sTitle}, {"strip", sStrip<0>}, {"lstrip", sStrip<-1>}, {"rstrip", sStrip<1>}, {"split", sSplit},
    {"splitlines", sSplitlines}, {"join", sJoin}, {"replace", sReplace}, {"find", sFind<false, false>}, {"index", sFind<true, false>}, {"startswith", sStarts<false>}, {"endswith", sStarts<true>},
    {"count", sCount}, {"ljust", sAlign<'<'>}, {"rjust", sAlign<'>'>}, {"center", sAlign<'^'>}, {"zfill", sAlign<'0'>}, {"isdigit", sIs<0>}, {"isnumeric", sIs<0>}, {"isalpha", sIs<1>},
    {"isalnum", sIs<2>}, {"isspace", sIs<3>}, {"rfind", sFind<false, true>}, {"rindex", sFind<true, true>}, {"encode", sEncode}, {"format", sFormat},
    {"partition", sPartition<false>}, {"rpartition", sPartition<true>}, {"rsplit", sSplitRight}, {"removeprefix", sRemove<false>}, {"removesuffix", sRemove<true>}, {"casefold", sLower}, {"swapcase", sSwapcase},
    {"isupper", sCased<true>}, {"islower", sCased<false>}};

// ---- Methods of lists and dicts ----------------------------------------------------------------------------------------------------------
// A deque that is full loses what is at its other end.
Did trim(Call& c, bool left) {
    const long long most = static_cast<List*>(c.self.o)->most, over = static_cast<long long>(items(c.self).size()) - most;
    if (most >= 0 && over > 0) {
        c.m.toil(4 * items(c.self).size());
        if (left) items(c.self).erase(items(c.self).begin(), items(c.self).begin() + static_cast<std::ptrdiff_t>(over));
        else items(c.self).resize(static_cast<size_t>(most));
    }
    return c.nothing();
}
Did lAppend(Call& c) {
    if (c.n != 1) return needs(c, "append() needs one value");
    c.m.grow(*static_cast<List*>(c.self.o), 1);
    items(c.self).push_back(c.pos[0]);
    return trim(c, true);
}
Did lExtend(Call& c) {
    std::vector<Value> v;
    if (c.n != 1) return needs(c, "extend() needs a list");
    if (!c.m.iterate(c.pos[0], v)) return Did::Raise;
    c.m.grow(*static_cast<List*>(c.self.o), v.size());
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
    c.m.toil(4 * (v.size() - static_cast<size_t>(i)));
    v.erase(v.begin() + static_cast<std::ptrdiff_t>(i));
    return c.give(x);
}
Did lInsert(Call& c) {
    auto& v = items(c.self);
    if (c.n != 2 || !c.pos[0].whole()) return needs(c, "insert() needs a place and a value");
    const long long n = static_cast<long long>(v.size()), i = c.pos[0].i < 0 ? std::max(0ll, c.pos[0].i + n) : std::min(n, c.pos[0].i);
    c.m.grow(*static_cast<List*>(c.self.o), 1);
    c.m.toil(4 * static_cast<size_t>(n - i));
    v.insert(v.begin() + static_cast<std::ptrdiff_t>(i), c.pos[1]);
    return c.nothing();
}
int whereIs(Call& c, bool part = false) {  // part: only from the second argument on, and up to the third
    const auto&     v = items(c.self);
    const long long n = static_cast<long long>(v.size()), a = part ? c.whole(1, nullptr, 0) : 0, b = part ? c.whole(2, nullptr, n) : n;
    const long long end = std::min(n, b < 0 ? b + n : b);
    for (long long k = std::max(0ll, a < 0 ? a + n : a); c.n > 0 && k < end; ++k) {
        const size_t i = static_cast<size_t>(k);
        c.m.toil(sizeof(Value));
        if (c.m.equal(v[i], c.pos[0])) return static_cast<int>(i);
    }
    return -1;
}
Did lRemove(Call& c) {
    const int i = whereIs(c);
    if (i < 0) return c.raise("ValueError", "list.remove(x): x not in list");
    c.m.toil(4 * items(c.self).size());
    items(c.self).erase(items(c.self).begin() + i);
    return c.nothing();
}
Did lIndex(Call& c) {
    const int i = whereIs(c, true);
    return i < 0 ? c.raise("ValueError", c.n > 0 ? c.m.repr(c.pos[0]) + " is not in list" : "index() needs a value") : c.give(Value::of(i));
}
Did lCount(Call& c) {
    long long n = 0;
    for (const Value& x : items(c.self)) c.m.toil(sizeof(Value)), n += c.n > 0 && c.m.equal(x, c.pos[0]);
    return c.give(Value::of(n));
}
Did lSort(Call& c) {
    std::vector<Value> v = items(c.self);
    if (!order(c, v)) return Did::Raise;
    items(c.self) = std::move(v);
    return c.nothing();
}
Did lReverse(Call& c) { return c.m.toil(4 * items(c.self).size()), std::reverse(items(c.self).begin(), items(c.self).end()), c.nothing(); }
Did lClear(Call& c) { return items(c.self).clear(), c.nothing(); }
Did lCopy(Call& c) { return c.give(c.m.list(items(c.self))); }
const Named kListMethods[] = {{"append", lAppend}, {"extend", lExtend}, {"pop", lPop}, {"insert", lInsert}, {"remove", lRemove}, {"index", lIndex}, {"count", lCount},
                              {"sort", lSort}, {"reverse", lReverse}, {"clear", lClear}, {"copy", lCopy}};

Did qAppendLeft(Call& c) {
    if (c.n != 1) return needs(c, "appendleft() needs one value");
    c.m.grow(*static_cast<List*>(c.self.o), 1);
    c.m.toil(4 * items(c.self).size());
    items(c.self).insert(items(c.self).begin(), c.pos[0]);
    return trim(c, false);
}
Did qPopLeft(Call& c) {
    auto& v = items(c.self);
    if (v.empty()) return c.raise("IndexError", "pop from an empty deque");
    const Value x = v.front();
    c.m.toil(4 * v.size());
    v.erase(v.begin());
    return c.give(x);
}
Did qRotate(Call& c) {
    auto&           v = items(c.self);
    const long long n = static_cast<long long>(v.size()), k = n ? ((c.whole(0, "n", 1) % n) + n) % n : 0;
    c.m.toil(4 * v.size());
    std::rotate(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(n - k), v.end());
    return c.nothing();
}
const Named kQueueMethods[] = {{"append", lAppend}, {"appendleft", qAppendLeft}, {"pop", lPop}, {"popleft", qPopLeft}, {"extend", lExtend}, {"remove", lRemove}, {"index", lIndex}, {"count", lCount},
                               {"rotate", qRotate}, {"reverse", lReverse}, {"clear", lClear}};

Dict& own(const Call& c) { return *static_cast<Dict*>(c.self.o); }
Did dGet(Call& c) {
    if (c.n < 1) return needs(c, "get() needs a key");
    const int i = c.m.find(own(c), c.pos[0]);
    return c.give(i >= 0 ? own(c).v[static_cast<size_t>(i)].second : c.n > 1 ? c.pos[1] : Value::none());
}
Did dSetdefault(Call& c) {
    if (c.n < 1) return needs(c, "setdefault() needs a key");
    if (const int i = c.m.find(own(c), c.pos[0]); i >= 0) return c.give(own(c).v[static_cast<size_t>(i)].second);
    const Value v = c.n > 1 ? c.pos[1] : Value::none();
    c.m.store(own(c), c.pos[0], v);
    return c.give(v);
}
template <Look::What Which>
Did dAll(Call& c) { return c.give(Value::of(static_cast<Object*>(c.m.make<Look>(c.self, Which)))); }
Did dPop(Call& c) {
    if (c.n < 1) return needs(c, "pop() needs a key");
    if (const int i = c.m.find(own(c), c.pos[0]); i >= 0) {
        const Value v = own(c).v[static_cast<size_t>(i)].second;
        c.m.remove(own(c), i);
        return c.give(v);
    }
    if (c.n > 1) return c.give(c.pos[1]);
    return c.m.blame("KeyError", c.pos[0]), Did::Raise;
}
Did dUpdate(Call& c) { return fill(c, own(c)) ? c.nothing() : Did::Raise; }
Did dClear(Call& c) { return own(c).v.clear(), own(c).places.clear(), c.nothing(); }
Did dCopy(Call& c) {
    if (own(c).frozen) return c.give(c.self);
    c.m.hold(own(c).v.size() * sizeof(own(c).v[0]));
    Dict* d = c.m.make<Dict>(c.self.o->sort);
    d->v    = own(c).v;
    return c.give(Value::of(static_cast<Object*>(d)));
}
const Named kDictMethods[] = {{"get", dGet}, {"setdefault", dSetdefault}, {"keys", dAll<Look::Keys>}, {"values", dAll<Look::Values>}, {"items", dAll<Look::Pairs>}, {"pop", dPop}, {"update", dUpdate}, {"clear", dClear}, {"copy", dCopy}};

// ---- Methods of sets
bool setOf(Call& c, const Value& v, Value& set) {  // what is no set yet becomes one
    if (v.is(Sort::Set)) return set = v, true;
    std::vector<Value> all;
    if (!c.m.iterate(v, all)) return false;
    Dict* d = c.m.make<Dict>(Sort::Set);
    set     = Value::of(static_cast<Object*>(d));
    for (const Value& x : all) c.m.toil(sizeof(Value)), c.m.store(*d, x, Value::none());
    return true;
}
template <int Op>  // union, intersection, difference, symmetric_difference
Did eJoined(Call& c) {
    Value all = c.self, other;
    if (c.n == 0) return dCopy(c);
    for (int i = 0; i < c.n; ++i)
        if (!setOf(c, c.pos[i], other) || !c.m.binary(Op, all, other, all)) return Did::Raise;
    return c.give(all);
}
template <int Op>
Did eChanged(Call& c) {  // update and the like: the same, but the set itself becomes it
    const Did d = eJoined<Op>(c);
    if (d != Did::Done) return d;
    own(c).v = static_cast<Dict*>(c.out.o)->v, own(c).places.clear();
    return c.nothing();
}
template <int Op>
Did eCompared(Call& c) {
    Value other;
    bool  r = false;
    if (c.n != 1) return needs(c, "another set is needed");
    return setOf(c, c.pos[0], other) && c.m.compare(Op, c.self, other, r) ? c.give(Value::of(r)) : Did::Raise;
}
Did eDisjoint(Call& c) {
    if (eJoined<kAnd>(c) != Did::Done) return Did::Raise;
    return c.give(Value::of(static_cast<Dict*>(c.out.o)->v.empty()));
}
Did eAdd(Call& c) { return c.n != 1 ? needs(c, "add() needs one value") : (c.m.store(own(c), c.pos[0], Value::none()), c.nothing()); }
template <bool Must>
Did eRemove(Call& c) {
    if (c.n != 1) return needs(c, "a value is needed");
    const int i = c.m.find(own(c), c.pos[0]);
    if (i >= 0) c.m.remove(own(c), i);
    else if (Must) return c.m.blame("KeyError", c.pos[0]), Did::Raise;
    return c.nothing();
}
Did ePop(Call& c) {
    if (own(c).v.empty()) return c.m.blame("KeyError", c.m.str("pop from an empty set")), Did::Raise;
    const Value x = own(c).v.front().first;
    c.m.remove(own(c), 0);
    return c.give(x);
}
const Named kSetMethods[] = {{"add", eAdd}, {"discard", eRemove<false>}, {"remove", eRemove<true>}, {"pop", ePop}, {"clear", dClear}, {"copy", dCopy}, {"union", eJoined<kOr>}, {"intersection", eJoined<kAnd>},
                             {"difference", eJoined<kSub>}, {"symmetric_difference", eJoined<kXor>}, {"update", eChanged<kOr>}, {"intersection_update", eChanged<kAnd>}, {"difference_update", eChanged<kSub>}, {"symmetric_difference_update", eChanged<kXor>},
                             {"issubset", eCompared<kLessEqual>}, {"issuperset", eCompared<kGreaterEqual>}, {"isdisjoint", eDisjoint}};

template <size_t N>
NativeFn among(const Named (&all)[N], const std::string& name) {
    for (const Named& k : all)
        if (name == k.name) return k.fn;
    return nullptr;
}

// ---- time ------------------------------------------------------------------------------------------------------------------------------------

template <int Unit>  // 0: s, 1: ms, 2: us
Did tSleep(Call& c) {
    const Value* v = c.get(0, nullptr);
    if (!v || !v->number()) return needs(c, "sleep() needs a number");
    const double s = v->real() * (Unit == 0 ? 1.0 : Unit == 1 ? 1e-3 : 1e-6);
    if (std::isnan(s)) return c.raise("ValueError", "Invalid value NaN (not a number)");
    if (s < 0.0) return c.raise("ValueError", "sleep length must be non-negative");
    if (s > 9.2e9) return c.raise("OverflowError", "timestamp out of range for platform time_t");
    naps(c.f, c.f.clock + s + (c.m.language == Language::Python ? 6e-5 : 0.0));  // (Linux always sleeps a little longer)
    return c.nothing();
}
Did tTime(Call& c) {
    const double t = c.m.epoch + c.f.clock - c.m.dawn();
    return c.give(c.m.language == Language::Python ? Value::of(t) : Value::of(static_cast<long long>(std::floor(t))));
}
Did tMonotonic(Call& c) { return c.give(Value::of(c.f.clock)); }
template <bool Date>
Did tNanos(Call& c) {
    const double from = Date ? c.m.epoch - c.m.dawn() : 0.0, whole = std::floor(from);
    return c.give(Value::of(static_cast<long long>(whole) * 1000000000 + static_cast<long long>(std::min((c.f.clock + from - whole) * 1e9, 7e18))));
}
constexpr long long kTicks = 1ll << 30;  // where MicroPython's ticks begin again
template <int Unit>
Did tTicks(Call& c) { return c.give(Value::of(static_cast<long long>(std::fmod((c.f.clock - c.m.began) * (Unit == 1 ? 1e3 : 1e6), static_cast<double>(kTicks))))); }
Did tTicksDiff(Call& c) {
    const long long d = (c.whole(0, nullptr, 0) - c.whole(1, nullptr, 0)) & (kTicks - 1);
    return c.give(Value::of(d >= kTicks / 2 ? d - kTicks : d));
}
Did tTicksAdd(Call& c) { return c.give(Value::of((c.whole(0, nullptr, 0) + c.whole(1, nullptr, 0)) & (kTicks - 1))); }
struct Date {
    int year, month, day, hour, minute, second, weekday, yearday;
};
Date dateOf(double t) {
    const long long s = static_cast<long long>(std::floor(t)), days = s >= 0 ? s / 86400 : -((86399 - s) / 86400), rest = s - days * 86400;
    Date            d{0, 0, 0, static_cast<int>(rest / 3600), static_cast<int>(rest / 60 % 60), static_cast<int>(rest % 60), static_cast<int>(((days + 3) % 7 + 7) % 7), 0};
    ckt::dateOf(days, d.year, d.month, d.day);
    d.yearday = static_cast<int>(days - daysOf(d.year, 1, 1)) + 1;
    return d;
}
// The time that a function is given, or the present one. False: it is none, or in no year from 1 to 9999.
bool dateIn(Call& c, Date& d) {
    const Value* v = c.get(0, nullptr);
    if (v && v->t != Value::tNone && !v->number()) return needs(c, "a time is a number of seconds"), false;
    const double t = v && v->number() ? v->real() + c.m.dawn() : c.m.epoch + c.f.clock;
    if (std::isnan(t)) return c.raise("ValueError", "Invalid value NaN (not a number)"), false;
    if (t < -62135596800.0 || t >= 253402300800.0) return c.raise("OverflowError", "timestamp out of range for platform time_t"), false;
    return d = dateOf(t), true;
}
Did tLocaltime(Call& c) {
    Date d;
    if (!dateIn(c, d)) return Did::Raise;
    std::vector<Value> v;
    for (int k : {d.year, d.month, d.day, d.hour, d.minute, d.second, d.weekday, d.yearday}) v.push_back(Value::of(k));
    if (c.m.language == Language::Python) v.push_back(Value::of(0));
    return c.give(c.m.list(std::move(v), Sort::Tuple));
}
Did tStruct(Call& c) {  // struct_time((2026, 1, 31, 12, 0, 0, 0, 0, -1))
    std::vector<Value> v;
    if (c.n < 1 || !c.m.iterate(c.pos[0], v)) return c.n < 1 ? needs(c, "struct_time() needs nine numbers") : Did::Raise;
    if (v.size() < 8) return c.raise("TypeError", "time.struct_time() takes an at least 9-sequence (" + std::to_string(v.size()) + "-sequence given)");
    return c.give(c.m.list(std::move(v), Sort::Tuple));
}
Did tMktime(Call& c) {
    std::vector<Value> v;
    if (c.n < 1 || !c.m.iterate(c.pos[0], v)) return c.n < 1 ? needs(c, "mktime() needs a time") : Did::Raise;
    if (v.size() < 8) return needs(c, "Tuple or struct_time argument required");
    long long n[6];
    for (size_t k = 0; k < 6; ++k) {
        if (!v[k].whole()) return needs(c, "an integer is required");
        n[k] = std::clamp(v[k].i, -1000000000000ll, 1000000000000ll);
    }
    const long long months = n[0] * 12 + n[1] - 1;  // (month 13 is January of the next year)
    if (months < 12 || months >= 10000 * 12) return c.raise("OverflowError", "mktime argument out of range");
    const long long s = (daysOf(static_cast<int>(months / 12), static_cast<int>(months % 12) + 1, 1) + n[2] - 1) * 86400 + n[3] * 3600 + n[4] * 60 + n[5];
    return c.give(c.m.language == Language::Python ? Value::of(static_cast<double>(s)) : Value::of(s - static_cast<long long>(c.m.dawn())));
}
std::string dateText(const std::string& f, const Date& d) {
    static const char* const kDays[]   = {"Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"};
    static const char* const kMonths[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
    const std::string        day = kDays[std::clamp(d.weekday, 0, 6)], month = kMonths[std::clamp(d.month - 1, 0, 11)];
    std::string              s;
    auto                     two = [&s](int n, const char* how = "%02d") {
        char b[24];
        std::snprintf(b, sizeof b, how, n);
        s += b;
    };
    // The week as ISO 8601 counts it: it belongs to the year that has its Thursday.
    const auto leap  = [](int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; };
    const auto weeks = [&](int y, int first) { return first == 3 || (leap(y) && first == 2) ? 53 : 52; };  // (first: the weekday of its 1 January)
    const int  first = ((d.weekday - (d.yearday - 1)) % 7 + 7) % 7;
    int        isoYear = d.year, isoWeek = (d.yearday - (d.weekday + 1) + 10) / 7;
    if (isoWeek < 1) --isoYear, isoWeek = weeks(isoYear, ((first - (leap(isoYear) ? 366 : 365)) % 7 + 7) % 7);
    else if (isoWeek > weeks(d.year, first)) ++isoYear, isoWeek = 1;
    for (size_t i = 0; i < f.size(); ++i) {
        if (f[i] != '%' || i + 1 >= f.size()) {
            s += f[i];
            continue;
        }
        switch (f[++i]) {
            case 'H': two(d.hour); break;
            case 'k': two(d.hour, "%2d"); break;
            case 'l': two((d.hour + 11) % 12 + 1, "%2d"); break;
            case 'P': s += d.hour < 12 ? "am" : "pm"; break;
            case 'r': two((d.hour + 11) % 12 + 1), s += ':', two(d.minute), s += ':', two(d.second), s += d.hour < 12 ? " AM" : " PM"; break;
            case 'U': two((d.yearday - 1 + 7 - (d.weekday + 1) % 7) / 7); break;  // (weeks that begin on Sunday)
            case 'W': two((d.yearday - 1 + 7 - d.weekday) / 7); break;            // (on Monday)
            case 'V': two(isoWeek); break;
            case 'G': two(isoYear, "%d"); break;
            case 'g': two(isoYear % 100); break;
            case 'C': two(d.year / 100); break;
            case 'n': s += '\n'; break;
            case 't': s += '\t'; break;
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
            case 'b': case 'h': s += month.substr(0, 3); break;
            case 'X': case 'T': two(d.hour), s += ':', two(d.minute), s += ':', two(d.second); break;
            case 'R': two(d.hour), s += ':', two(d.minute); break;
            case 'F': two(d.year, "%d-"), two(d.month), s += '-', two(d.day); break;
            case 'x': case 'D': two(d.month), s += '/', two(d.day), s += '/', two(d.year % 100); break;
            case 'c': s += day.substr(0, 3) + ' ' + month.substr(0, 3), two(d.day, " %2d "), two(d.hour), s += ':', two(d.minute), s += ':', two(d.second), two(d.year, " %d"); break;
            case 'e': two(d.day, "%2d"); break;
            case 'w': two((d.weekday + 1) % 7, "%d"); break;
            case 'u': two(d.weekday + 1, "%d"); break;
            case 'Z': s += "UTC"; break;
            case 'z': s += "+0000"; break;
            case '%': s += '%'; break;
            default: s += '%', s += f[i];
        }
    }
    return s;
}
Did tStrftime(Call& c) {
    if (c.n < 1 || !isText(&c.pos[0])) return needs(c, "strftime() needs a format");
    c.m.toil(800 * text(c.pos[0]).size());
    Date d = dateOf(c.m.epoch + c.f.clock);
    if (c.n > 1 && c.pos[1].is(Sort::Tuple) && items(c.pos[1]).size() >= 8) {
        int* const at[] = {&d.year, &d.month, &d.day, &d.hour, &d.minute, &d.second, &d.weekday, &d.yearday};
        for (size_t i = 0; i < 8; ++i) {
            const Value& v = items(c.pos[1])[i];
            if (!v.whole()) return needs(c, "an integer is required");
            *at[i] = static_cast<int>(std::clamp(v.i, -99999ll, 99999ll));
        }
    }
    return c.give(c.m.str(dateText(text(c.pos[0]), d)));
}
Did tCtime(Call& c) {
    Date d;
    return dateIn(c, d) ? c.give(c.m.str(dateText("%c", d))) : Did::Raise;
}
const std::vector<Entry> kTime = {
    {"sleep", tSleep<0>, 0, 0}, {"sleep_ms", tSleep<1>, 0, 0}, {"sleep_us", tSleep<2>, 0, 0}, {"time", tTime, 0, 0}, {"monotonic", tMonotonic, 0, 0}, {"perf_counter", tMonotonic, 0, 0},
    {"monotonic_ns", tNanos<false>, 0, 0}, {"perf_counter_ns", tNanos<false>, 0, 0}, {"time_ns", tNanos<true>, 0, 0}, {"ticks_ms", tTicks<1>, 0, 0}, {"ticks_us", tTicks<2>, 0, 0},
    {"ticks_diff", tTicksDiff, 0, 0}, {"ticks_add", tTicksAdd, 0, 0}, {"localtime", tLocaltime, 0, 0}, {"gmtime", tLocaltime, 0, 0}, {"strftime", tStrftime, 0, 0},
    {"ctime", tCtime, 0, 0}, {"struct_time", tStruct, 0, 0}, {"mktime", tMktime, 0, 0}};

// ---- math ------------------------------------------------------------------------------------------------------------------------------------
template <class F>
Did mathOf(Call& c, F f) {
    Value with[2];  // (an object of the program's own may say what number it is)
    for (int i = 0; i < std::min(c.n, 2); ++i) {
        with[i] = c.pos[i];
        if (Value said; with[i].is(Sort::Instance) && (c.m.asks(with[i], "__float__", {}, said) || c.m.asks(with[i], "__index__", {}, said))) with[i] = said;
    }
    if (c.n < 1 || !with[0].number() || (c.n > 1 && !with[1].number()))
        return needs(c, (c.n < 1 ? std::string("a number is needed") : std::string("must be real number, not ") + c.m.typeName(with[with[0].number() ? 1 : 0])).c_str());
    const double x = with[0].real(), y = c.n > 1 ? with[1].real() : 0.0, r = f(x, y);
    if (!std::isfinite(r) && std::isfinite(x) && std::isfinite(y)) return std::isnan(r) || x == 0.0 ? c.raise("ValueError", "math domain error") : c.raise("OverflowError", "math range error");
    return c.give(Value::of(r));
}
Did asWhole(Call& c, double x) {
    long long n;
    return c.m.whole(x, n) ? c.give(Value::of(n)) : Did::Raise;
}
// The sum without the errors of rounding on the way, as math.fsum() and statistics.mean() have it (Shewchuk's partial sums).
double exactSum(const std::vector<double>& all) {
    std::vector<double> parts;  // they do not overlap, and grow
    double              rough = 0.0;
    for (double x : all) {
        rough += x;
        size_t n = 0;
        for (double y : parts) {
            if (std::fabs(x) < std::fabs(y)) std::swap(x, y);
            const volatile double high = x + y, back = high - x;
            const double          low  = y - back;
            if (low != 0.0) parts[n++] = low;
            x = high;
        }
        parts.resize(n);
        parts.push_back(x);
    }
    if (!std::isfinite(rough)) return rough;
    double sum = 0.0, low = 0.0;
    size_t n   = parts.size();
    while (n > 0) {
        const double          x    = sum, y = parts[--n];
        const volatile double high = x + y, back = high - x;
        sum = high, low = y - back;
        if (low != 0.0) break;
    }
    if (n > 0 && ((low < 0.0 && parts[n - 1] < 0.0) || (low > 0.0 && parts[n - 1] > 0.0))) {  // half way between two numbers: the rest decides
        const volatile double more = low * 2.0, x = sum + more, back = x - sum;
        if (more == back) sum = x;
    }
    return sum;
}
bool numbers(Call& c, std::vector<double>& x, bool& whole) {
    std::vector<Value> v;
    if (c.n < 1) return needs(c, "a list of numbers is needed"), false;
    if (!c.m.iterate(c.pos[0], v)) return false;
    whole = true;
    for (const Value& a : v) {
        if (!a.number()) return needs(c, "a list of numbers is needed"), false;
        whole = whole && a.whole(), x.push_back(a.real());
    }
    return true;
}
Did mFsum(Call& c) {
    std::vector<double> x;
    bool                whole;
    return numbers(c, x, whole) ? c.give(Value::of(exactSum(x))) : Did::Raise;
}
Did mGcd(Call& c) {
    long long a = 0;
    for (int i = 0; i < c.n; ++i) {
        if (!c.pos[i].whole()) return needs(c, "gcd() needs whole numbers");
        for (long long b = std::llabs(c.pos[i].i); b;) a %= b, std::swap(a, b);
    }
    return c.give(Value::of(a));
}
Did mFactorial(Call& c) {
    const long long n = c.whole(0, nullptr, -1);
    if (c.n != 1 || !c.pos[0].whole()) return needs(c, "factorial() needs a whole number");
    if (n < 0) return c.raise("ValueError", "factorial() not defined for negative values");
    if (n > 20) return c.raise("OverflowError", "whole numbers end at 9.2e18 here");
    long long r = 1;
    for (long long k = 2; k <= n; ++k) r *= k;
    return c.give(Value::of(r));
}
Did mIsclose(Call& c) {
    const double a = c.num(0, "a", 0.0), b = c.num(1, "b", 0.0), rel = c.num(-1, "rel_tol", 1e-9), abs = c.num(-1, "abs_tol", 0.0);
    return c.give(Value::of(a == b || (std::isfinite(a) && std::isfinite(b) && std::fabs(a - b) <= std::max(rel * std::max(std::fabs(a), std::fabs(b)), abs))));
}
#define CKT_MATH(name, expression) {name, [](Call& c) { return mathOf(c, [](double x, double y) { return (void)x, (void)y, (expression); }); }, 0, 0}
#define CKT_WHOLE(name, result) {name, [](Call& c) { \
    if (Did did; c.n == 1 && name[0] != 'i' && own(c, c.pos[0], "__" name "__", did)) return did; \
    if (c.n != 1 || !c.pos[0].number()) return needs(c, name "() needs one number"); \
    if (c.pos[0].whole() && name[0] != 'i') return c.give(Value::of(c.pos[0].i)); \
    const double x = c.pos[0].real(); \
    return result; }, 0, 0}
const std::vector<Entry> kMath = {
    CKT_MATH("sin", std::sin(x)), CKT_MATH("cos", std::cos(x)), CKT_MATH("tan", std::tan(x)), CKT_MATH("asin", std::asin(x)), CKT_MATH("acos", std::acos(x)), CKT_MATH("atan", std::atan(x)),
    CKT_MATH("atan2", std::atan2(x, y)), CKT_MATH("sinh", std::sinh(x)), CKT_MATH("cosh", std::cosh(x)), CKT_MATH("tanh", std::tanh(x)), CKT_MATH("exp", std::exp(x)),
    CKT_MATH("asinh", std::asinh(x)), CKT_MATH("acosh", std::acosh(x)), CKT_MATH("atanh", std::atanh(x)), CKT_MATH("expm1", std::expm1(x)), CKT_MATH("log1p", std::log1p(x)),
    CKT_MATH("erf", std::erf(x)), CKT_MATH("erfc", std::erfc(x)), {"gcd", mGcd, 0, 0}, {"factorial", mFactorial, 0, 0}, {"isclose", mIsclose, 0, 0}, {"fsum", mFsum, 0, 0},
    CKT_MATH("sqrt", std::sqrt(x)), CKT_MATH("pow", std::pow(x, y)), CKT_MATH("hypot", std::hypot(x, y)), CKT_MATH("fabs", std::fabs(x)), CKT_MATH("fmod", std::fmod(x, y)),
    CKT_MATH("copysign", std::copysign(x, y)), CKT_MATH("log2", std::log2(x)), CKT_MATH("log10", std::log10(x)), CKT_MATH("degrees", x * 180.0 / kPi), CKT_MATH("radians", x * kPi / 180.0),
    {"log", [](Call& c) { return c.n > 1 ? mathOf(c, [](double x, double y) { return std::log(x) / std::log(y); }) : mathOf(c, [](double x, double) { return std::log(x); }); }, 0, 0},
    CKT_WHOLE("floor", asWhole(c, std::floor(x))), CKT_WHOLE("ceil", asWhole(c, std::ceil(x))), CKT_WHOLE("trunc", asWhole(c, std::trunc(x))),
    CKT_WHOLE("isnan", c.give(Value::of(std::isnan(x)))), CKT_WHOLE("isinf", c.give(Value::of(std::isinf(x)))), CKT_WHOLE("isfinite", c.give(Value::of(std::isfinite(x)))),
    CKT_MATH("cbrt", std::cbrt(x)), CKT_MATH("gamma", std::tgamma(x)), CKT_MATH("lgamma", std::lgamma(x)), CKT_MATH("exp2", std::exp2(x)), CKT_MATH("remainder", std::remainder(x, y)),
    CKT_MATH("ldexp", std::ldexp(x, static_cast<int>(std::clamp(y, -5000.0, 5000.0)))),
    {"pi", nullptr, kPi, 'd'}, {"tau", nullptr, 2.0 * kPi, 'd'}, {"e", nullptr, 2.718281828459045, 'd'}, {"inf", nullptr, HUGE_VAL, 'd'}};
#undef CKT_MATH
#undef CKT_WHOLE

// ---- random ------------------------------------------------------------------------------------------------------------------------------------
Did rRandint(Call& c) {
    const long long a = c.whole(0, "a", 0), b = c.whole(1, "b", 0);
    if (c.n < 2 || b < a) return c.raise("ValueError", "randint() needs a lowest and a highest whole number");
    return c.give(Value::of(a + static_cast<long long>(c.m.random() * static_cast<double>(b - a + 1))));
}
Did rRandrange(Call& c) {
    const long long a = c.n > 1 ? c.whole(0, nullptr, 0) : 0, b = c.n > 1 ? c.whole(1, nullptr, 0) : c.whole(0, nullptr, 0), by = c.whole(2, nullptr, 1);
    if (by == 0) return c.raise("ValueError", "zero step for randrange()");
    const long long n = by > 0 ? (b - a + by - 1) / by : (a - b - by - 1) / -by;
    if (n <= 0) return c.raise("ValueError", "empty range for randrange()");
    return c.give(Value::of(a + by * static_cast<long long>(c.m.random() * static_cast<double>(n))));
}
Did rChoice(Call& c) {
    if (c.n < 1) return needs(c, "choice() needs a list");
    std::vector<Value> v;
    const Value&       of    = c.pos[0];
    const bool         there = of.is(Sort::List) || of.is(Sort::Tuple), range = of.is(Sort::Range);
    if (!there && !range && !c.m.iterate(of, v)) return Did::Raise;
    long long n = static_cast<long long>(v.size());
    if (there || range) c.m.length(of, n);
    if (n == 0) return c.raise("IndexError", "cannot choose from an empty list");
    const long long i = static_cast<long long>(c.m.random() * static_cast<double>(n));
    if (range) return c.give(Value::of(static_cast<Range*>(of.o)->from + i * static_cast<Range*>(of.o)->by));
    return c.give((there ? items(of) : v)[static_cast<size_t>(i)]);
}
Did rShuffle(Call& c) {
    if (c.n < 1 || !c.pos[0].is(Sort::List)) return needs(c, "shuffle() needs a list");
    auto& v = items(c.pos[0]);
    c.m.toil(sizeof(Value) * v.size());
    for (size_t i = v.size(); i > 1; --i) std::swap(v[i - 1], v[static_cast<size_t>(c.m.random() * static_cast<double>(i))]);
    return c.nothing();
}
Did rSample(Call& c) {
    std::vector<Value> v;
    const long long    k = c.whole(1, "k", -1);
    if (c.n < 1 || !c.m.iterate(c.pos[0], v)) return c.n < 1 ? needs(c, "sample() needs a list") : Did::Raise;
    if (k < 0 || k > static_cast<long long>(v.size())) return c.raise("ValueError", "Sample larger than population or is negative");
    c.m.toil(sizeof(Value) * v.size());
    for (size_t i = 0; i < static_cast<size_t>(k); ++i) std::swap(v[i], v[i + static_cast<size_t>(c.m.random() * static_cast<double>(v.size() - i))]);
    v.resize(static_cast<size_t>(k));
    return c.give(c.m.list(std::move(v)));
}
Did rChoices(Call& c) {
    std::vector<Value> v, weights, out;
    const long long    k    = c.whole(-1, "k", 1);
    const Value*       each = c.get(1, "weights");
    if (c.n < 1 || !c.m.iterate(c.pos[0], v)) return c.n < 1 ? needs(c, "choices() needs a list") : Did::Raise;
    if (each && !each->isNone() && !c.m.iterate(*each, weights)) return Did::Raise;
    if (v.empty()) return c.raise("IndexError", "cannot choose from an empty list");
    if (weights.empty()) weights.assign(v.size(), Value::of(1));
    if (weights.size() != v.size()) return c.raise("ValueError", "The number of weights does not match the population");
    double sum = 0.0;
    for (const Value& w : weights) {
        if (!w.number() || !(w.real() >= 0.0)) return needs(c, "the weights must be numbers that are not below 0");
        sum += w.real();
    }
    if (!(sum > 0.0) || !std::isfinite(sum)) return c.raise("ValueError", "Total of weights must be greater than zero");
    if (k > static_cast<long long>(kLongestList)) return c.raise("MemoryError", "the list gets too long");
    for (long long i = 0; i < k; ++i) {
        double x  = c.m.random() * sum;
        size_t at = 0;
        while (at + 1 < v.size() && x >= weights[at].real()) x -= weights[at++].real();
        c.m.toil(sizeof(Value) * (at + 1));
        out.push_back(v[at]);
    }
    return c.give(c.m.list(std::move(out)));
}
const std::vector<Entry> kRandom = {
    {"random", [](Call& c) { return c.give(Value::of(c.m.random())); }, 0, 0},
    {"uniform", [](Call& c) { return c.give(Value::of(c.num(0, "a", 0.0) + (c.num(1, "b", 1.0) - c.num(0, "a", 0.0)) * c.m.random())); }, 0, 0},
    {"gauss", [](Call& c) { return c.give(Value::of(c.num(0, "mu", 0.0) + c.num(1, "sigma", 1.0) * std::sqrt(-2.0 * std::log(1.0 - c.m.random())) * std::cos(2.0 * kPi * c.m.random()))); }, 0, 0},
    {"getrandbits", [](Call& c) { return c.give(Value::of(static_cast<long long>(c.m.random() * std::pow(2.0, static_cast<double>(std::clamp(c.whole(0, nullptr, 1), 0ll, 53ll)))))); }, 0, 0},
    {"seed", [](Call& c) { return c.m.seed = 0x9E3779B97F4A7C15ull ^ (static_cast<std::uint64_t>(c.whole(0, nullptr, 0)) * 0xD1342543DE82EF95ull + 1u), c.nothing(); }, 0, 0},
    {"randint", rRandint, 0, 0}, {"randrange", rRandrange, 0, 0}, {"choice", rChoice, 0, 0}, {"shuffle", rShuffle, 0, 0}, {"sample", rSample, 0, 0},
    {"choices", rChoices, 0, 0}};

// ---- signal, threading, sys ------------------------------------------------------------------------------------------------------------------------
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
    Fiber* const f  = c.m.spawn(fn, std::move(args), c.f.clock + 1e-4);
    if (!f) return c.raise("OSError", "can't start another thread: there are too many");
    f->daemon = c.m.language == Language::Python;  // (with MicroPython it goes on when the program has come to its end)
    return c.give(Value::of(f->number));
}
const std::vector<Entry> kThreading = {{"Thread", hThread, 0, 0}, {"Timer", hTimer, 0, 0}, {"Event", [](Call& c) { return thing(c, Thing::Event, "Event"), Did::Done; }, 0, 0},
                                       {"Lock", [](Call& c) { return thing(c, Thing::Lock, "Lock"), Did::Done; }, 0, 0}, {"get_ident", ownNumber, 0, 0}};
const std::vector<Entry> kLowThread = {{"start_new_thread", hStartNew, 0, 0}, {"allocate_lock", [](Call& c) { return thing(c, Thing::Lock, "Lock"), Did::Done; }, 0, 0}, {"get_ident", ownNumber, 0, 0},
                                       {"exit", [](Call& c) { return c.raise("SystemExit", ""); }, 0, 0}, {"stack_size", [](Call& c) { return c.give(Value::of(0)); }, 0, 0}};
Did sPrintException(Call& c) {
    if (c.n < 1) return needs(c, "print_exception() needs an exception");
    const std::string s = c.m.trace(c.pos[0]);
    if (isFile(c.get(1, "file"))) return filePrint(c, *c.get(1, "file"), s) ? c.nothing() : Did::Raise;
    return c.m.print(s), c.nothing();
}
Did sInfo(Call& c) {
    const Value& e = c.m.lately;
    return c.give(c.m.list({e.is(Sort::Instance) ? static_cast<Instance*>(e.o)->cls : Value::none(), e.nothing() ? Value::none() : e, Value::none()}, Sort::Tuple));
}
const std::vector<Entry> kSys       = {{"exit", fExit, 0, 0}, {"maxsize", nullptr, 9.2e18, 'i'}, {"print_exception", sPrintException, 0, 0}, {"exc_info", sInfo, 0, 0}};
const std::vector<Entry> kErrno     = {{"ENOENT", nullptr, 2, 'i'}, {"EIO", nullptr, 5, 'i'}, {"EBADF", nullptr, 9, 'i'}, {"EAGAIN", nullptr, 11, 'i'}, {"ENOMEM", nullptr, 12, 'i'}, {"EACCES", nullptr, 13, 'i'},
                                       {"EEXIST", nullptr, 17, 'i'}, {"ENODEV", nullptr, 19, 'i'}, {"EISDIR", nullptr, 21, 'i'}, {"EINVAL", nullptr, 22, 'i'}, {"ENOSPC", nullptr, 28, 'i'},
                                       {"EADDRINUSE", nullptr, 98, 'i'}, {"ECONNABORTED", nullptr, 103, 'i'}, {"ECONNRESET", nullptr, 104, 'i'}, {"ENOTCONN", nullptr, 107, 'i'}, {"ETIMEDOUT", nullptr, 110, 'i'},
                                       {"ECONNREFUSED", nullptr, 111, 'i'}, {"EHOSTUNREACH", nullptr, 113, 'i'}, {"EALREADY", nullptr, 114, 'i'}, {"EINPROGRESS", nullptr, 115, 'i'},
                                       {"EWOULDBLOCK", nullptr, 11, 'i'}, {"EPIPE", nullptr, 32, 'i'}, {"ENETUNREACH", nullptr, 101, 'i'}, {"EISCONN", nullptr, 106, 'i'}};
const std::vector<Entry> kStdout    = {{"flush", [](Call& c) { return c.nothing(); }, 0, 0},
                                       {"write", [](Call& c) {
                                            if (c.n != 1 || !isText(&c.pos[0])) return needs(c, "write() needs a text");
                                            long long n = 0;
                                            c.m.length(c.pos[0], n), c.m.toil(text(c.pos[0]).size()), c.m.print(text(c.pos[0]));
                                            return c.give(Value::of(n));
                                        }, 0, 0}};
const std::vector<Entry> kStderr    = {{"flush", [](Call& c) { return c.nothing(); }, 0, 0},
                                       {"write", [](Call& c) {
                                            if (c.n != 1 || !isText(&c.pos[0])) return needs(c, "write() needs a text");
                                            long long n = 0;
                                            c.m.length(c.pos[0], n), c.m.toil(text(c.pos[0]).size()), c.m.warn(text(c.pos[0]));
                                            return c.give(Value::of(n));
                                        }, 0, 0}};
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
    std::vector<double> x;
    bool                whole;
    if (!numbers(c, x, whole)) return Did::Raise;
    if (x.size() < (Of == 2 ? 2u : 1u)) return c.raise("StatisticsError", Of == 2 ? "stdev requires at least two data points" : Of == 1 ? "no median for empty data" : "mean requires at least one data point");
    const size_t n    = x.size();
    double       mean = exactSum(x) / static_cast<double>(n);
    if (std::isfinite(mean)) {  // and what is left of the sum without so many times that mean, so that even its last digit is right
        std::vector<double> rest = x;
        rest.insert(rest.end(), n, -mean);
        mean += exactSum(rest) / static_cast<double>(n);
    }
    double r = mean;
    if constexpr (Of == 1) {
        std::stable_sort(x.begin(), x.end());  // (std::sort may run astray when there is a nan among them)
        const size_t half = x.size() / 2;
        r = x.size() % 2 ? x[half] : 0.5 * (x[half - 1] + x[half]);
        whole = whole && x.size() % 2;
    }
    if constexpr (Of == 2) {
        for (double& a : x) a = (a - mean) * (a - mean);
        r = std::sqrt(exactSum(x) / static_cast<double>(x.size() - 1)), whole = false;
    }
    return c.give(whole && r == std::floor(r) ? Value::of(static_cast<long long>(r)) : Value::of(r));
}
Did qDefaultDict(Call& c) {
    Dict* const d = c.m.make<Dict>();
    const Value held = Value::of(static_cast<Object*>(d)), fn = c.n > 0 ? c.pos[0] : Value::none();
    if (!fn.isNone() && !isCall(&fn)) return needs(c, "first argument must be callable or None");
    if (c.n > 1) ++c.pos, --c.n;
    else c.n = 0;
    if (!fill(c, *d)) return Did::Raise;
    if (!fn.isNone()) d->other = fn;
    return c.give(held);
}
const std::vector<Entry> kCollections = {{"deque", qDeque, 0, 0}, {"defaultdict", qDefaultDict, 0, 0}, {"OrderedDict", toDict, 0, 0}};
const std::vector<Entry> kStatistics  = {{"mean", qStatistics<0>, 0, 0}, {"median", qStatistics<1>, 0, 0}, {"stdev", qStatistics<2>, 0, 0}};
const std::vector<Entry> kNone;

enum { mTime, mMath, mRandom, mSignal, mThreading, mLowThread, mSys, mOs, mMicro, mGc, mGpiozero, mRpi, mGpio, mMachine, mCollections, mStatistics, mStdout, mStruct, mHex, mWires, mDraw, mOsPath, mIo, mJson, mCore, mErrno, mPatterns, mNumpy, mUlab, mUlabNumpy, mArrays, mNetworks, mCamera, mNet, mPillow, mVision, mTasks, mEsp, mInfrared, mCard, mLinux, mStderr, mBuiltins };
const struct {
    const char* name;
    int         id;
    int         where;  // 1: only on a Raspberry Pi, 2: only with MicroPython
} kModules[] = {{"_wires", mWires, 0}, {"_draw", mDraw, 0}, {"time", mTime, 0}, {"math", mMath, 0}, {"random", mRandom, 0}, {"sys", mSys, 0}, {"os", mOs, 0}, {"os.path", mOsPath, 1}, {"io", mIo, 0}, {"json", mJson, 0}, {"gc", mGc, 0}, {"_collections", mCollections, 0}, {"_core", mCore, 0}, {"_threading", mThreading, 0}, {"_re", mPatterns, 0}, {"errno", mErrno, 0}, {"uerrno", mErrno, 2}, {"statistics", mStatistics, 1}, {"_thread", mLowThread, 0}, {"_signal", mSignal, 1},
                {"gpiozero", mGpiozero, 1}, {"RPi", mRpi, 1}, {"RPi.GPIO", mGpio, 1}, {"utime", mTime, 2}, {"urandom", mRandom, 2},
                {"machine", mMachine, 2}, {"_machine", mMachine, 0}, {"micropython", mMicro, 2}, {"picozero", mGpiozero, 2}, {"struct", mStruct, 0}, {"ustruct", mStruct, 2}, {"binascii", mHex, 0}, {"ubinascii", mHex, 2}, {"usys", mSys, 2}, {"uos", mOs, 2}, {"uio", mIo, 2}, {"ujson", mJson, 2},
                {"numpy", mNumpy, 1}, {"ulab", mUlab, 2}, {"ulab.numpy", mUlabNumpy, 2}, {"_arrays", mArrays, 0}, {"_networks", mNetworks, 0}, {"_camera", mCamera, 0}, {"_net", mNet, 0}, {"_tasks", mTasks, 0}, {"_esp", mEsp, 0}, {"_ir", mInfrared, 0}, {"_card", mCard, 0}, {"_linux", mLinux, 1}, {"_pillow", mPillow, 0}, {"_vision", mVision, 1}, {"builtins", mBuiltins, 0}};
const std::vector<Entry>& entriesOf(int module) {
    switch (module) {
        case mTime: return kTime;
        case mMath: return kMath;
        case mRandom: return kRandom;
        case mSignal: return signalEntries();
        case mPatterns: return patternEntries();
        case mThreading: return kThreading;
        case mLowThread: return kLowThread;
        case mSys: return kSys;
        case mOs: return osEntries();
        case mOsPath: return osPathEntries();
        case mIo: return ioEntries();
        case mJson: return jsonEntries();
        case mCore: return coreEntries();
        case mErrno: return kErrno;
        case mMicro: return microEntries();
        case mGc: return gcEntries();
        case mCollections: return kCollections;
        case mStatistics: return kStatistics;
        case mStdout: return kStdout;
        case mGpiozero: return gpiozeroEntries();
        case mGpio: return gpioEntries();
        case mMachine: return machineEntries();
        case mStruct: return structEntries();
        case mHex: return hexEntries();
        case mWires: return wiresEntries();
        case mDraw: return drawEntries();
        case mNumpy: case mUlabNumpy: return arrayEntries(module == mUlabNumpy);
        case mArrays: return algebraEntries();
        case mNetworks: return networkEntries();
        case mCamera: return cameraEntries();
        case mNet: return netEntries();
        case mTasks: return taskEntries();
        case mEsp: return espEntries();
        case mInfrared: return infraredEntries();
        case mCard: return cardEntries();
        case mLinux: return linuxEntries();
        case mStderr: return kStderr;
        case mPillow: return pillowEntries();
        case mVision: return visionEntries();
        default: return kNone;
    }
}
bool isStderr(const Value& v) { return v.is(Sort::Module) && static_cast<Module*>(v.o)->id == mStderr; }

}  // namespace

// ---- For the machine ----------------------------------------------------------------------------------------------------------------------------------
bool builtin(Machine& m, int id, Value& out) {
    const auto known = m.builtins.find(id);
    if (known != m.builtins.end()) return out = known->second, true;
    const std::string s = m.nameOf(id);
    if (const size_t of = s.rfind(':'); of != std::string::npos) {  // (a library's names begin with its own: they lead to the same things)
        if (s.compare(of + 1, std::string::npos, "__name__") == 0) return out = m.str(s.substr(0, of)), true;
        if (std::string file; s.compare(of + 1, std::string::npos, "__file__") == 0 && m.ownModule(s.substr(0, of), &file)) return out = m.str(!file.empty() && file[0] == '/' ? file : m.home() + file), true;
        if (!builtin(m, m.name(s.substr(of + 1)), out)) return false;
        return m.builtins[id] = out, true;
    }
    for (const Named& k : kFunctions) {
        if (s != k.name) continue;
        out = native(m, k.fn, k.name);
        m.builtins[id] = out;
        return true;
    }
    for (const Entry& e : moreFunctions()) {
        if (s != e.name) continue;
        out = native(m, e.fn, e.name);
        m.builtins[id] = out;
        return true;
    }
    if (s == "IOError" || s == "EnvironmentError") return builtin(m, m.name("OSError"), out) && (m.builtins[id] = out, true);  // (two old names for the same)
    for (const auto& e : kErrors) {
        if (s != e[0]) continue;
        Class* c = m.make<Class>();
        out      = Value::of(static_cast<Object*>(c));
        c->name  = s;
        c->base  = Value::none();
        m.builtins[id] = out;
        Value base;
        if (e[1] && builtin(m, m.name(e[1]), base)) heir(*c, base);
        return true;
    }
    if (s == "__name__") return out = m.str("__main__"), true;
    if (s == "__doc__" && m.language == Language::Python) return out = Value::none(), true;
    if (s == "__file__" && m.traced) return !m.listedAs.empty() && m.listedAs[0] == '/' && (out = m.str(m.listedAs), true);  // (python3 -c and the prompt have none)
    if (s == "__file__") return out = m.str(m.home() + "main.py"), true;
    return false;
}
Value Machine::kindOf(const Value& v) {
    if (v.is(Sort::Instance)) return static_cast<Instance*>(v.o)->cls;
    if (Value k; ofArrays(v) && !single() && arrayModule(*this, typeName(v) + 6, k)) return k;  // numpy.float32
    const std::string name = typeName(v);
    for (const Named& k : kFunctions)
        if (name == k.name) return native(*this, k.fn, k.name);
    return kind(name.substr(name.rfind('.') + 1));
}
std::string nativeModule(const std::string& name, Language l) {
    for (const auto& k : kModules)
        if (name == k.name && k.where != (l == Language::Python ? 2 : 1))
            for (const auto& first : kModules)
                if (first.id == k.id) return first.name;
    return "";
}
bool moduleNamed(Machine& m, const std::string& name, Value& out) {
    if (m.ownModule(name) || (name == "__main__" && m.language == Language::Python)) return out = Value::of(static_cast<Object*>(m.make<Module>(kBook, name))), true;
    for (const auto& k : kModules) {
        if (name != k.name || k.where == (m.language == Language::Python ? 2 : 1)) continue;
        out = Value::of(static_cast<Object*>(m.make<Module>(k.id)));
        return true;
    }
    if (!bookNamed(name, m.language) && !packageNamed(name, m.language) && !m.ownFolder(name)) return false;
    return out = Value::of(static_cast<Object*>(m.make<Module>(kBook, name))), true;
}
std::string moduleHint(const Machine& m, const std::string& name) {
    if (m.language == Language::Python && (name == "machine" || name == "utime" || name == "picozero")) return " (it belongs to MicroPython; a Raspberry Pi has gpiozero and RPi.GPIO)";
    if (m.language == Language::MicroPython && (name == "gpiozero" || name.compare(0, 3, "RPi") == 0)) return " (it belongs to the Raspberry Pi; MicroPython has machine.Pin)";
    if (m.traced) return std::string();  // (under the lab's Linux: as Python says it. pip tells what the lab can do about it.)
    if (m.language == Language::Python) return ". The lab's own Python does not have it. If your computer's Python has: choose \"Real Python\" above the program, and that one runs it";
    return " on this simulated computer";
}
// The book that is the other half of a native module, if the program has it. (A program looks up time.sleep each time anew: so all
// of them are looked up once.)
static const std::string& halfNamed(const Machine& m, const Module& mod) {
    constexpr size_t                      kAll = std::size(kModules);
    static const std::vector<std::string> kHalves = [] {
        std::vector<std::string> all{""};
        for (Language l : {Language::Python, Language::MicroPython, Language::Arduino})
            for (const auto& k : kModules) {
                const Book* const b = k.where != (l == Language::Python ? 2 : 1) ? halfOf(k.name, l) : nullptr;
                all.push_back(b ? b->name : "");
            }
        return all;
    }();
    const size_t here = m.language == Language::Python ? 0 : m.language == Language::MicroPython ? 1 : 2;
    for (size_t k = 0; k < kAll; ++k)
        if (kModules[k].id == mod.id && kModules[k].where != (here == 0 ? 2 : 1)) return kHalves[1 + here * kAll + k];
    return kHalves[0];
}
bool moduleAttribute(Machine& m, const Module& mod, const std::string& name, Value& out) {
    if (mod.id == kBook && mod.name == "__main__") {  // the program itself
        out = m.globals[static_cast<size_t>(m.name(name))];
        return !out.nothing() || ((name == "__name__" || name == "__file__" || name == "__doc__") && builtin(m, m.name(name), out));
    }
    if (mod.id == mSys && name == "modules") {
        Dict* const d = m.make<Dict>();
        out           = Value::of(static_cast<Object*>(d));
        std::vector<std::string> all{"sys", "builtins", "__main__"};
        for (const auto& b : m.books)
            if (b.second.begun) all.push_back(m.nameOf(b.first));
        for (const std::string& n : all)
            if (Value v; moduleNamed(m, n, v)) m.store(*d, m.str(n), v);
        return true;
    }
    if (name == "__name__" || name == "__file__" || name == "__doc__") {
        std::string is = mod.name, file;
        for (const auto& k : kModules)
            if (mod.id != kBook && k.id == mod.id && is.empty()) is = k.name;
        const bool own = mod.id == kBook && m.ownModule(is, &file);
        if (name[2] == 'f' && !own) return false;
        if (const Value v = name[2] == 'd' && mod.id == kBook ? m.globals[static_cast<size_t>(m.name(mod.name + ":__doc__"))] : Value(); !v.nothing()) return out = v, true;
        return out = name[2] == 'd' ? Value::none() : m.str(name[2] == 'n' ? is : !file.empty() && file[0] == '/' ? file : m.home() + file), true;
    }
    if (mod.id == mRpi && name == "GPIO") return moduleNamed(m, "RPi.GPIO", out);
    if (mod.id == mGpio && name == "VERSION") return out = m.str("0.7.2"), true;
    if (mod.id == mGpio && (name == "RPI_INFO" || name == "RPI_REVISION")) {  // which board it is, as the library tells it
        const std::string board = m.pace.board;
        const bool        five = board == "PI5", zero = board == "PIZERO";
        if (name == "RPI_REVISION") return out = Value::of(3), true;
        Dict* const d = m.make<Dict>();
        out           = Value::of(static_cast<Object*>(d));
        m.store(*d, m.str("P1_REVISION"), Value::of(3));
        for (const auto& e : {std::pair{"REVISION", five ? "c04170" : zero ? "902120" : "c03114"}, {"TYPE", five ? "Pi 5 Model B" : zero ? "Zero 2 W" : "Pi 4 Model B"},
                              {"MANUFACTURER", "Sony UK"}, {"PROCESSOR", five ? "BCM2712" : zero ? "BCM2837" : "BCM2711"}, {"RAM", zero ? "512M" : "4G"}})
            m.store(*d, m.str(e.first), m.str(e.second));
        return true;
    }
    if (mod.id == kBook) {
        const Value v = m.globals[static_cast<size_t>(m.name(mod.name + ":" + name))];
        return v.nothing() ? moduleNamed(m, mod.name + "." + name, out) : (out = v, true);
    }
    if (mod.id == mSys && (name == "stdout" || name == "stderr") && !m.screens[name == "stderr"].nothing()) return out = m.screens[name == "stderr"], true;
    if (mod.id == mSys && (name == "stdout" || name == "stderr" || name == "__stdout__" || name == "__stderr__")) return out = Value::of(static_cast<Object*>(m.make<Module>(name.find("err") == std::string::npos ? mStdout : mStderr))), true;
    if (mod.id == mSys && name == "platform") return out = m.str(m.language == Language::Python ? "linux" : std::strcmp(m.pace.board, "ESP32") == 0 ? "esp32" : "rp2"), true;
    if ((mod.id == mStatistics && name == "StatisticsError") || (mod.id == mJson && name == "JSONDecodeError")) return builtin(m, m.name(name), out);
    if (mod.id == mIo && (name == "UnsupportedOperation" || name == "SEEK_SET" || name == "SEEK_CUR" || name == "SEEK_END"))
        return name[0] == 'U' ? builtin(m, m.name(name), out) : (out = Value::of(name == "SEEK_SET" ? 0 : name == "SEEK_CUR" ? 1 : 2), true);
    if (mod.id == mErrno)
        if (const int n = errorNumber(m, name == "EWOULDBLOCK" ? "EAGAIN" : name)) return out = Value::of(n), true;
    if (mod.id == mErrno && name == "errorcode") {
        Dict* const d = m.make<Dict>();
        return out = Value::of(static_cast<Object*>(d)), errorCodes(m, *d), true;
    }
    if (mod.id == mOs && (name == "error" || name == "sep")) return name[0] == 'e' ? builtin(m, m.name("OSError"), out) : (out = m.str("/"), true);
    if (mod.id == mOs && name == "path") return moduleNamed(m, "os.path", out);
    if (mod.id == mOs && name == "environ") {
        if (!(out = m.globals[static_cast<size_t>(m.name("_os:environ"))]).nothing()) return true;  // (the half that is written in Python keeps it)
        Dict* const d = m.make<Dict>();
        out           = Value::of(static_cast<Object*>(d));
        for (const auto& e : {std::pair{"HOME", "/home/pi"}, {"USER", "pi"}, {"LANG", "en_GB.UTF-8"}}) m.store(*d, m.str(e.first), m.str(e.second));
        return true;
    }
    if (mod.id == mGpiozero && m.language == Language::Python) {
        for (const Entry& e : gpiozeroEntries())
            if (name == e.name) return out = native(m, e.fn, e.name), true;
        if (name == "GPIOPinInUse" || name == "GPIOPinMissing" || name == "PinInvalidPin" || name == "OutputDeviceBadValue" || name == "InputDeviceError" || name == "DistanceSensorNoEcho") return builtin(m, m.name(name), out);
        out = m.globals[static_cast<size_t>(m.name("_zero:" + name))];
        return !out.nothing() || moduleNamed(m, "gpiozero." + name, out);
    }
    if (mod.id == mStruct && name == "error") return builtin(m, m.name("struct.error"), out);
    if (mod.id == mArrays && (name == "AxisError" || name == "LinAlgError")) return builtin(m, m.name((name[0] == 'A' ? "numpy.exceptions." : "numpy.linalg.") + name), out);
    if (mod.id == mVision && name == "error") return builtin(m, m.name("cv2.error"), out);
    if (mod.id == mNetworks && builtin(m, m.name("onnxruntime.capi.onnxruntime_pybind11_state." + name), out)) return true;
    if (mod.id == mUlab && name == "__version__") return out = m.str("6.7.3-4D-c"), true;
    if (mod.id == mUlab && name == "numpy") return moduleNamed(m, "ulab.numpy", out);
    if (mod.id == mNumpy || mod.id == mUlabNumpy) {
        if (arrayModule(m, name, out)) return true;
        if (name == "linalg" || name == "fft" || name == "random") return moduleNamed(m, (mod.id == mNumpy ? "numpy." : "ulab.numpy.") + name, out);
    }
    if (mod.id == mMath && name == "nan") return out = Value::of(std::nan("")), true;
    if (mod.id == mBuiltins) return name[0] != '_' && builtin(m, m.name(name), out);
    const std::string& half   = halfNamed(m, mod);
    const auto         theirs = [&] { return !half.empty() && !(out = m.globals[static_cast<size_t>(m.name(half + ":" + name))]).nothing(); };
    if (mod.id == mGpiozero && theirs()) return true;  // (picozero has an RGBLED of its own)
    for (const std::vector<Entry>* all : {&entriesOf(mod.id), mod.id == mMachine ? &machinePorts() : &kNone})
        for (const Entry& e : *all) {
            if (name != e.name) continue;
            out = e.fn ? native(m, e.fn, e.name) : number(e.number, e.kind);
            return true;
        }
    return theirs();
}
bool moduleSet(Machine& m, const Module& mod, const std::string& name, const Value& to) {
    if (mod.id == kBook && mod.name == "__main__") return m.globals[static_cast<size_t>(m.name(name))] = to, true;
    if (mod.id == mSys && (name == "stdout" || name == "stderr")) return m.screens[name == "stderr"] = to.is(Sort::Module) ? Value() : to, true;
    const std::string space = mod.id == kBook ? mod.name : halfNamed(m, mod);
    if (space.empty()) return false;
    Value& at = m.globals[static_cast<size_t>(m.name(space + ":" + name))];
    if (mod.id != kBook && at.nothing()) return false;
    return at = to, true;
}
void moduleNames(const Machine& m, const Module& mod, std::vector<std::string>& names) {
    if (mod.id == kBook) names = m.namesIn(mod.name);
    for (const Entry& e : entriesOf(mod.id)) names.push_back(e.name);
    if (const std::string half = halfNamed(m, mod); !half.empty())
        for (const std::string& n : m.namesIn(half))
            if ((mod.id == mGpiozero ? n[0] >= 'A' && n[0] <= 'Z' && n != "Thread" : n[0] != '_') && std::find(names.begin(), names.end(), n) == names.end()) names.push_back(n);
    if (mod.id == mMachine)
        for (const Entry& e : machinePorts()) names.push_back(e.name);
    if (mod.id == mNumpy) arrayModuleNames(names);
}
bool constantOf(const char* type, const std::string& name, int& number) {
    static const struct {
        const char *of, *name;
        int         number;
    } kAll[] = {{"Pin", "IN", 0}, {"Pin", "OUT", 1}, {"Pin", "OPEN_DRAIN", 2}, {"Pin", "PULL_UP", 1}, {"Pin", "PULL_DOWN", 2}, {"Pin", "IRQ_FALLING", 4}, {"Pin", "IRQ_RISING", 8},
                {"Timer", "ONE_SHOT", 0}, {"Timer", "PERIODIC", 1}, {"ADC", "ATTN_0DB", 0}, {"ADC", "ATTN_2_5DB", 1}, {"ADC", "ATTN_6DB", 2}, {"ADC", "ATTN_11DB", 3}, {"ADC", "WIDTH_9BIT", 9},
                {"ADC", "WIDTH_10BIT", 10}, {"ADC", "WIDTH_11BIT", 11}, {"ADC", "WIDTH_12BIT", 12}, {"SPI", "MSB", 0}, {"SPI", "LSB", 1}, {"SoftSPI", "MSB", 0}, {"SoftSPI", "LSB", 1},
                {"I2CTarget", "IRQ_ADDR_MATCH_READ", 1}, {"I2CTarget", "IRQ_ADDR_MATCH_WRITE", 2}, {"I2CTarget", "IRQ_READ_REQ", 4}, {"I2CTarget", "IRQ_WRITE_REQ", 8},
                {"I2CTarget", "IRQ_END_READ", 16}, {"I2CTarget", "IRQ_END_WRITE", 32}};
    for (const auto& k : kAll)
        if (std::strcmp(type, k.of) == 0 && name == k.name) return number = k.number, true;
    return false;
}
bool nativeAttribute(Machine& m, const Native& n, const std::string& name, Value& out) {
    if (name == "__name__") return out = m.str(std::strncmp(n.name, "numpy.", 6) == 0 ? n.name + 6 : n.name), true;  // (of a type: type(3).__name__)
    if (const NativeFn fn = partOfFunction(n.fn, name)) return out = native(m, fn, n.name), true;                 // np.maximum.reduce
    if (int k; constantOf(n.name, name, k)) return out = Value::of(k), true;
    if (const NativeFn fn = bytesFunction(n, name)) return out = native(m, fn, "method"), true;
    if (const NativeFn fn = moreOfType(n, name)) return out = native(m, fn, "method"), true;
    // str.lower, as in sorted(names, key=str.lower)
    const Sort     of = n.fn == toText ? Sort::Str : n.fn == toList<Sort::List> ? Sort::List : n.fn == toDict ? Sort::Dict : n.fn == fSet || n.fn == fFrozen ? Sort::Set : Sort::Native;
    const NativeFn method = of == Sort::Set ? among(kSetMethods, name) : of == Sort::Str ? among(kTextMethods, name) : of == Sort::List ? among(kListMethods, name) : of == Sort::Dict ? among(kDictMethods, name) : nullptr;
    if (method) {
        Native* f = m.make<Native>(method, "method");
        f->of     = of;
        return out = Value::of(static_cast<Object*>(f)), true;
    }
    // bytes.decode, int.bit_length, tuple.index: whatever one of them can do.
    const std::string what = n.name;
    const Value       like = what == "bytes" ? m.data("") : what == "bytearray" ? m.data("", Bytes::Array) : what == "tuple" ? m.list({}, Sort::Tuple) : what == "str" ? m.str("") :
                             what == "int" || what == "bool" ? Value::of(1) : what == "float" ? Value::of(1.0) : Value();
    const NativeFn    fn   = like.nothing() ? nullptr : methodOf(like, name);
    if (!fn) return false;
    Native* f = m.make<Native>(fn, "method");
    f->counts = like.number(), f->of = f->counts ? Sort::Native : like.o->sort;
    return out = Value::of(static_cast<Object*>(f)), true;
}
NativeFn methodOf(const Value& v, const std::string& name) {
    if (v.is(Sort::Array) || v.t > Value::tObject)
        if (const NativeFn fn = arrayMethod(name)) return fn;
    if (const NativeFn fn = moreMethod(v, name)) return fn;
    if (v.is(Sort::Str)) return among(kTextMethods, name);
    if (v.is(Sort::List)) return static_cast<List*>(v.o)->queue ? among(kQueueMethods, name) : among(kListMethods, name);
    if (v.is(Sort::Tuple) && static_cast<List*>(v.o)->slice) return name == "indices" ? sIndices : nullptr;
    if (v.is(Sort::Tuple)) return name == "index" ? lIndex : name == "count" ? lCount : nullptr;
    if (v.is(Sort::Dict)) return among(kDictMethods, name);
    if (v.is(Sort::Set) && static_cast<Dict*>(v.o)->frozen && (name == "add" || name == "discard" || name == "remove" || name == "pop" || name == "clear" || name.find("update") != std::string::npos)) return nullptr;
    if (v.is(Sort::Set)) return among(kSetMethods, name);
    if (v.is(Sort::Look)) return name == "isdisjoint" && static_cast<Look*>(v.o)->what != Look::Values ? eDisjoint : nullptr;
    if (v.is(Sort::Bytes) || v.number()) return bytesMethod(v, name);
    if (v.is(Sort::Gadget)) return gadgetMethod(*static_cast<Gadget*>(v.o), name);
    if (v.is(Sort::Gen)) return genMethod(name);
    return nullptr;
}

// What dir() tells of it.
void methodNames(const Value& v, std::vector<std::string>& names) {
    static const std::vector<std::string> kAll = [] {
        std::vector<std::string> all = gadgetNames();
        for (const Named& k : kTextMethods) all.push_back(k.name);
        for (const Named& k : kListMethods) all.push_back(k.name);
        for (const Named& k : kQueueMethods) all.push_back(k.name);
        for (const Named& k : kDictMethods) all.push_back(k.name);
        for (const Named& k : kSetMethods) all.push_back(k.name);
        for (const Entry& e : moreMethods()) all.push_back(e.name);
        for (const char* k : {"decode", "hex", "to_bytes", "read", "readline", "readlines", "write", "seek", "tell", "close", "flush", "send", "throw"}) all.push_back(k);
        return all;
    }();
    for (const std::string& n : kAll)
        if (methodOf(v, n)) names.push_back(n);
}

// ---- For the editor --------------------------------------------------------------------------------------------------------------------------------------------
void colourLine(const std::string& line, Language language, int& state, std::vector<Ink>& ink) {
    static const std::set<std::string> kPython = {"False", "None", "True", "and", "as", "assert", "break", "class", "continue", "def", "del", "elif", "else", "except", "finally", "for", "from",
                                                  "global", "if", "import", "in", "is", "lambda", "nonlocal", "not", "or", "pass", "raise", "return", "try", "while", "with"};
    static const std::set<std::string> kSketch = {"if", "else", "for", "while", "do", "switch", "case", "default", "break", "continue", "return", "int", "long", "short", "char", "byte", "bool",
                                                  "boolean", "float", "double", "void", "unsigned", "signed", "const", "static", "volatile", "true", "false", "String", "word", "enum", "struct",
                                                  "uint8_t", "int8_t", "uint16_t", "int16_t", "uint32_t", "int32_t", "uint64_t", "int64_t", "size_t", "auto", "constexpr", "class", "public",
                                                  "private", "protected", "virtual", "override", "final", "operator", "this", "new", "delete", "nullptr", "typedef", "using", "union", "inline",
                                                  "extern", "sizeof", "static_cast", "const_cast", "reinterpret_cast", "explicit", "friend", "mutable", "noexcept"};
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
