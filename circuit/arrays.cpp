// =============================================================================
//  circuit/arrays.cpp  -  arrays of numbers: arithmetic, indices, how they are written
// =============================================================================
//  The rules are those of numpy 2: which kind of number comes out of two others, that
//  a plain 1 or 0.5 takes on the kind of the array beside it, how shapes spread over
//  each other, and to the last space how an array is printed. ulab has rules of its own.
// =============================================================================
#include "arrays.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <type_traits>

namespace ckt {

namespace {

using Bits = unsigned long long;

[[noreturn]] void wrong(const char* cls, std::string text) { throw Trouble{cls, std::move(text)}; }

const struct {
    const char *  name, *scalar, *code;
    unsigned char size;
    char          sort;  // bool, signed, unsigned, float, complex
} kKinds[] = {{"bool", "numpy.bool", "?", 1, 'b'}, {"int8", "numpy.int8", "b", 1, 'i'}, {"uint8", "numpy.uint8", "B", 1, 'u'}, {"int16", "numpy.int16", "h", 2, 'i'}, {"uint16", "numpy.uint16", "H", 2, 'u'},
              {"int32", "numpy.int32", "i", 4, 'i'}, {"uint32", "numpy.uint32", "I", 4, 'u'}, {"int64", "numpy.int64", "l", 8, 'i'}, {"uint64", "numpy.uint64", "L", 8, 'u'}, {"float16", "numpy.float16", "e", 2, 'f'},
              {"float32", "numpy.float32", "f", 4, 'f'}, {"float64", "numpy.float64", "d", 8, 'f'}, {"complex64", "numpy.complex64", "F", 8, 'c'}, {"complex128", "numpy.complex128", "D", 16, 'c'}};
const auto& about(Number k) { return kKinds[static_cast<size_t>(k)]; }

// ---- Numbers as they lie in memory ----------------------------------------------------------------------------------------------
struct Truth {
    unsigned char is;
};
struct Half {
    std::uint16_t bits;
};
template <class F> void typed(Number k, F&& f) {
    switch (k) {
        case Number::Bool: return f(Truth{});
        case Number::I8: return f(std::int8_t{});
        case Number::U8: return f(std::uint8_t{});
        case Number::I16: return f(std::int16_t{});
        case Number::U16: return f(std::uint16_t{});
        case Number::I32: return f(std::int32_t{});
        case Number::U32: return f(std::uint32_t{});
        case Number::I64: return f(std::int64_t{});
        case Number::U64: return f(std::uint64_t{});
        case Number::F16: return f(Half{});
        case Number::F32: return f(float{});
        case Number::F64: return f(double{});
        case Number::C64: return f(std::complex<float>{});
        case Number::C128: return f(Pair{});
    }
}
Big wholeOf(double x) {
    if (x >= 9223372036854775808.0) return x < 18446744073709551616.0 ? static_cast<Big>(static_cast<Bits>(x)) : std::numeric_limits<Big>::min();
    return x > -9223372036854775808.0 ? static_cast<Big>(x) : std::numeric_limits<Big>::min();  // (also if x is none)
}
template <class To, class T> To as(const T& x) {
    if constexpr (std::is_same_v<T, Truth>) return as<To>(x.is != 0 ? 1 : 0);
    else if constexpr (std::is_same_v<T, Half>) return as<To>(ofHalf(x.bits));
    else if constexpr (std::is_same_v<T, std::complex<float>> || std::is_same_v<T, Pair>) {
        if constexpr (std::is_same_v<To, Pair>) return Pair(x.real(), x.imag());
        else return as<To>(static_cast<double>(x.real()));
    } else if constexpr (std::is_same_v<To, Pair>) return Pair(static_cast<double>(x), 0.0);
    else if constexpr (std::is_same_v<To, Big> && std::is_floating_point_v<T>) return wholeOf(static_cast<double>(x));
    else return static_cast<To>(x);
}
template <class T, class From> T stored(const From& x) {
    if constexpr (std::is_same_v<T, Truth>) return Truth{static_cast<unsigned char>(x != From(0) ? 1 : 0)};
    else if constexpr (std::is_same_v<T, Half>) return Half{static_cast<std::uint16_t>(toHalf(as<double>(x)))};
    else if constexpr (std::is_same_v<T, std::complex<float>>) {
        const Pair p = as<Pair>(x);
        return {static_cast<float>(p.real()), static_cast<float>(p.imag())};
    } else if constexpr (std::is_same_v<T, Pair>) return as<Pair>(x);
    else if constexpr (std::is_floating_point_v<T>) return static_cast<T>(as<double>(x));
    else return static_cast<T>(as<Big>(x));
}
template <class To> void takeAs(Number k, const char* from, long long step, size_t n, To* to) {
    typed(k, [&](auto like) {
        using T = decltype(like);
        for (size_t i = 0; i < n; ++i, from += step) {
            T x;
            std::memcpy(&x, from, sizeof x);
            to[i] = as<To>(x);
        }
    });
}
template <class From> void putAs(Number k, char* to, long long step, size_t n, const From* from) {
    typed(k, [&](auto like) {
        using T = decltype(like);
        for (size_t i = 0; i < n; ++i, to += step) {
            const T x = stored<T>(from[i]);
            std::memcpy(to, &x, sizeof x);
        }
    });
}

}  // namespace

double ofHalf(unsigned bits) {
    const int    e = static_cast<int>(bits >> 10 & 31), m = static_cast<int>(bits & 1023);
    const double x = e == 31 ? (m ? std::numeric_limits<double>::quiet_NaN() : std::numeric_limits<double>::infinity()) : e ? std::ldexp(1024.0 + m, e - 25) : std::ldexp(static_cast<double>(m), -24);
    return bits & 0x8000u ? -x : x;
}
unsigned toHalf(double x) {
    const unsigned sign = std::signbit(x) ? 0x8000u : 0u;
    const double   a    = std::fabs(x);
    if (std::isnan(x)) return sign | 0x7E00u;
    if (a >= 65520.0) return sign | 0x7C00u;
    if (a < 6.103515625e-05) return sign | static_cast<unsigned>(std::nearbyint(a * 16777216.0));
    int          e;
    const double m = std::frexp(a, &e);
    return sign | static_cast<unsigned>((e + 14) * 1024 + static_cast<int>(std::nearbyint(m * 2048.0)) - 1024);  // (2048 is one more in the exponent)
}

int         sizeOf(Number k) { return about(k).size; }
const char* nameOf(Number k) { return about(k).name; }
const char* scalarName(Number k) { return about(k).scalar; }

Number joined(Number a, Number b) {
    if (a > b) std::swap(a, b);
    if (a == b || a == Number::Bool) return b;
    if (isPair(b)) {
        const bool fits = b == Number::C128 || a == Number::F16 || a == Number::F32 || a == Number::C64 || (isWhole(a) && sizeOf(a) <= 2);
        return fits ? b : Number::C128;
    }
    if (isReal(b)) {
        if (isReal(a) || b == Number::F64) return b;
        const int need = sizeOf(a) == 1 ? 2 : sizeOf(a) == 2 ? 4 : 8;
        return need <= sizeOf(b) ? b : need == 4 ? Number::F32 : Number::F64;
    }
    // Two whole ones: the wider, or one of twice the size if a number without a sign meets one with a sign that is not wider.
    const bool plusA = about(a).sort == 'u', plusB = about(b).sort == 'u';
    if (plusA == plusB) return sizeOf(a) > sizeOf(b) ? a : b;
    const Number plus = plusA ? a : b, other = plusA ? b : a;
    if (sizeOf(other) > sizeOf(plus)) return other;
    return sizeOf(plus) == 1 ? Number::I16 : sizeOf(plus) == 2 ? Number::I32 : sizeOf(plus) == 4 ? Number::I64 : Number::F64;
}
bool kindNamed(const std::string& name, Number& k) {
    const std::string s = !name.empty() && std::strchr("<=|", name[0]) ? name.substr(1) : name;
    for (size_t i = 0; i < std::size(kKinds); ++i)
        if (s == kKinds[i].name || s == kKinds[i].code || (s.size() >= 2 && s[0] == kKinds[i].sort && s.substr(1) == std::to_string(kKinds[i].size))) return k = static_cast<Number>(i), true;
    static const std::pair<const char*, Number> kMore[] = {{"int", Number::I64}, {"uint", Number::U64}, {"float", Number::F64}, {"complex", Number::C128}, {"bool_", Number::Bool}, {"b1", Number::Bool}, {"single", Number::F32},
                                                         {"double", Number::F64}, {"half", Number::F16}, {"byte", Number::I8}, {"ubyte", Number::U8}, {"short", Number::I16}, {"ushort", Number::U16}, {"intc", Number::I32},
                                                         {"uintc", Number::U32}, {"int_", Number::I64}, {"long", Number::I64}, {"ulong", Number::U64}, {"intp", Number::I64}, {"uintp", Number::U64}, {"q", Number::I64}, {"Q", Number::U64},
                                                         {"longlong", Number::I64}, {"ulonglong", Number::U64}, {"csingle", Number::C64}, {"cdouble", Number::C128}, {"float_", Number::F64}};
    for (const auto& [n, kind] : kMore)
        if (s == n) return k = kind, true;
    return false;
}
bool kindIn(const Value& v, Number& k) {
    if (v.is(Sort::Dtype)) return k = static_cast<Dtype*>(v.o)->kind, true;
    if (v.is(Sort::Str)) return kindNamed(static_cast<Str*>(v.o)->s, k);
    if (!v.is(Sort::Native)) return false;
    const std::string n = static_cast<Native*>(v.o)->name;
    if (n.compare(0, 6, "numpy.") == 0) return kindNamed(n.substr(6), k);
    return (n == "bool" || n == "int" || n == "float" || n == "complex") && kindNamed(n, k);
}

void take(Number k, const char* from, long long step, size_t n, Big* to) { takeAs(k, from, step, n, to); }
void take(Number k, const char* from, long long step, size_t n, double* to) { takeAs(k, from, step, n, to); }
void take(Number k, const char* from, long long step, size_t n, Pair* to) { takeAs(k, from, step, n, to); }
void put(Number k, char* to, long long step, size_t n, const Big* from) { putAs(k, to, step, n, from); }
void put(Number k, char* to, long long step, size_t n, const double* from) { putAs(k, to, step, n, from); }
void put(Number k, char* to, long long step, size_t n, const Pair* from) { putAs(k, to, step, n, from); }

// ---- Shapes --------------------------------------------------------------------------------------------------------------------------
std::string shapeText(const Shape& s) {
    std::string r = "(";
    for (size_t i = 0; i < s.size(); ++i) r += (i ? ", " : "") + std::to_string(s[i]);
    return r + (s.size() == 1 ? ",)" : ")");
}
std::string closeText(const Shape& s) {
    std::string r = shapeText(s);
    r.erase(std::remove(r.begin(), r.end(), ' '), r.end());
    return r;
}
Shape stepsOf(const Shape& s, int size) {
    Shape     r(s.size());
    long long n = size;
    for (size_t k = s.size(); k-- > 0;) r[k] = n, n *= std::max(1ll, s[k]);
    return r;
}
bool dense(const Array& a) {
    long long n = sizeOf(a.kind);
    for (size_t k = a.shape.size(); k-- > 0; n *= a.shape[k]) {
        if (a.shape[k] == 0) return true;
        if (a.shape[k] != 1 && a.steps[k] != n) return false;
    }
    return true;
}
Shape spread(const Shape& a, const Shape& b) {
    Shape r(std::max(a.size(), b.size()), 1);
    for (size_t k = 0; k < r.size(); ++k) {
        const long long x = k < a.size() ? a[a.size() - 1 - k] : 1, y = k < b.size() ? b[b.size() - 1 - k] : 1;
        if (x != y && x != 1 && y != 1) wrong("ValueError", "operands could not be broadcast together with shapes " + closeText(a) + " " + closeText(b) + " ");
        r[r.size() - 1 - k] = x == 1 ? y : x;
    }
    return r;
}
Shape stepsFor(const Array& a, const Shape& s) {
    Shape r(s.size(), 0);
    for (size_t k = 0; k < a.shape.size(); ++k)
        if (a.shape[a.shape.size() - 1 - k] != 1) r[s.size() - 1 - k] = a.steps[a.shape.size() - 1 - k];
    return r;
}

// ---- Making them -----------------------------------------------------------------------------------------------------------------------
Value newArray(Machine& m, Number k, Shape shape) {
    if (shape.size() > kMostAxes) wrong("ValueError", "maximum supported dimension for an ndarray is " + std::to_string(kMostAxes) + " here, found " + std::to_string(shape.size()));
    double n = sizeOf(k);
    for (long long s : shape) {
        if (s < 0) wrong("ValueError", "negative dimensions are not allowed");
        n *= static_cast<double>(s);
    }
    if (n > 5e8) {
        char b[40];
        std::snprintf(b, sizeof b, n > 1e9 ? "%.3g GiB" : "%.3g MiB", n / (n > 1e9 ? 1073741824.0 : 1048576.0));
        wrong("MemoryError", std::string("Unable to allocate ") + b + " for an array with shape " + shapeText(shape) + " and data type " + nameOf(k));
    }
    const size_t bytes = static_cast<size_t>(n);
    m.hold(bytes, bytes), m.toil(bytes / 8);
    Array* const a = m.make<Array>(k, std::move(shape));
    const Value  v = Value::of(static_cast<Object*>(a));
    a->all   = std::make_shared<std::string>(bytes, '\0');
    a->steps = stepsOf(a->shape, sizeOf(k));
    return v;
}
Value lookAt(Machine& m, const Array& a, Shape shape, Shape steps, long long from) {
    Array* const r = m.make<Array>(a.kind, std::move(shape));
    r->steps = std::move(steps), r->all = a.all, r->from = from, r->open = a.open;
    return Value::of(static_cast<Object*>(r));
}
Number usual(const Machine& m, bool whole) { return m.single() ? Number::F32 : whole ? Number::I64 : Number::F64; }

Value numberAt(Machine& m, Number k, const char* at) {
    if (isPair(k)) {
        const Value v = newArray(m, k, {});
        std::memcpy(arrayOf(v).at(), at, static_cast<size_t>(sizeOf(k)));
        return arrayOf(v).single = true, v;
    }
    if (isWhole(k)) {
        Big x;
        take(k, at, 0, 1, &x);
        return m.single() ? k == Number::Bool ? Value::of(x != 0) : Value::of(x) : Value::of(k, x);
    }
    double x;
    take(k, at, 0, 1, &x);
    return m.single() ? Value::of(x) : Value::of(k, x);
}
Value settled(Machine& m, const Value& a) { return arrayOf(a).shape.empty() ? numberAt(m, arrayOf(a).kind, arrayOf(a).at()) : a; }
Value complexOf(Machine& m, double real, double imaginary) {
    const Pair  x(real, imaginary);
    const Value v = newArray(m, m.single() ? Number::C64 : Number::C128, {});
    put(arrayOf(v).kind, arrayOf(v).at(), 0, 1, &x);
    return arrayOf(v).single = arrayOf(v).plain = true, v;
}

// Copies numbers from one shape into the same one of another kind.
static void copyNumbers(Number to, char* at, const Shape& steps, Number from, const char* what, const Shape& whatSteps, const Shape& shape) {
    const size_t size = static_cast<size_t>(sizeOf(to));
    goOver<2>(shape, {steps, whatSteps}, {at, const_cast<char*>(what)}, [&](const std::array<char*, 2>& p, const std::array<long long, 2>& s, size_t n) {
        if (to == from) {
            if (s[0] == static_cast<long long>(size) && s[1] == s[0]) std::memcpy(p[0], p[1], n * size);
            else
                for (size_t i = 0; i < n; ++i) std::memcpy(p[0] + s[0] * static_cast<long long>(i), p[1] + s[1] * static_cast<long long>(i), size);
            return;
        }
        if (isPair(from) && isPair(to)) {
            Pair x[kBlock];
            take(from, p[1], s[1], n, x), put(to, p[0], s[0], n, x);
        } else if (isWhole(from) && (isWhole(to) || from != Number::U64)) {
            Big x[kBlock];
            take(from, p[1], s[1], n, x), put(to, p[0], s[0], n, x);
        } else if (isWhole(to) && to != Number::Bool) {
            Big x[kBlock];
            take(from, p[1], s[1], n, x), put(to, p[0], s[0], n, x);
        } else {
            double x[kBlock];
            take(from, p[1], s[1], n, x), put(to, p[0], s[0], n, x);
        }
    });
}
Value recast(Machine& m, const Array& a, Number k) {
    const Value v = newArray(m, k, a.shape);
    Array&      r = arrayOf(v);
    m.toil(r.all->size());
    copyNumbers(k, r.at(), r.steps, a.kind, a.at(), a.steps, a.shape);
    return v;
}
Value densely(Machine& m, const Value& a, const Number* as) {
    const Array& x = arrayOf(a);
    return dense(x) && (!as || *as == x.kind) ? a : recast(m, x, as ? *as : x.kind);
}
static std::string wishText(const Shape& s) {  // (2,newaxis,3): what is left open at the front is left out
    size_t from = 0;
    while (from < s.size() && s[from] < 0) ++from;
    std::string r;
    for (size_t k = from; k < s.size(); ++k) r += (r.empty() ? "" : ",") + (s[k] < 0 ? std::string("newaxis") : std::to_string(s[k]));
    return "(" + r + (s.size() == 1 ? ",)" : ")");
}
Value reshaped(Machine& m, const Value& a, Shape shape) {
    const Array& x     = arrayOf(a);
    long long    known = 1;
    int          open  = -1;
    for (size_t k = 0; k < shape.size(); ++k) {
        if (shape[k] >= 0) known *= shape[k];
        else if (shape[k] != -1) wrong("ValueError", "negative dimensions not allowed");
        else if (open >= 0) wrong("ValueError", "can only specify one unknown dimension");
        else open = static_cast<int>(k);
    }
    const long long n = x.count();
    if (open >= 0 ? known == 0 || n % known != 0 : known != n) wrong("ValueError", "cannot reshape array of size " + std::to_string(n) + " into shape " + wishText(shape));
    if (open >= 0) shape[static_cast<size_t>(open)] = n / known;
    if (shape.size() > kMostAxes) wrong("ValueError", "maximum supported dimension for an ndarray is " + std::to_string(kMostAxes) + " here, found " + std::to_string(shape.size()));
    const Value  flat = densely(m, a);
    const Array& f    = arrayOf(flat);
    Shape        steps = stepsOf(shape, sizeOf(f.kind));
    return lookAt(m, f, std::move(shape), std::move(steps), f.from);
}

// ---- From lists -----------------------------------------------------------------------------------------------------------------------
namespace {

struct Found {
    Shape shape;
    Number  kind = Number::Bool;
    bool  any  = false;  // a number has been seen
};
bool isRow(const Value& v) { return v.is(Sort::List) || (v.is(Sort::Tuple) && !static_cast<List*>(v.o)->slice) || v.is(Sort::Range); }
void meet(Found& f, Number k) { f.kind = f.any ? joined(f.kind, k) : k, f.any = true; }

// What shape lists within lists have, and which kind of number fits all that is in them.
void look(Machine& m, const Value& v, size_t depth, Found& f, bool first) {
    const auto uneven = [&] {
        Shape s(f.shape.begin(), f.shape.begin() + static_cast<std::ptrdiff_t>(depth));
        wrong("ValueError", "setting an array element with a sequence. The requested array has an inhomogeneous shape after " + std::to_string(depth) + " dimensions. The detected shape was " + shapeText(s) + " + inhomogeneous part.");
    };
    const auto axis = [&](size_t at, long long n) {
        if (at < f.shape.size() ? f.shape[at] != n : !first) uneven();
        if (at == f.shape.size()) f.shape.push_back(n);
        if (f.shape.size() > kMostAxes) wrong("ValueError", "setting an array element with a sequence. The requested array would exceed the maximum number of dimension of " + std::to_string(kMostAxes) + ".");
    };
    if (v.number()) {
        if (depth != f.shape.size()) uneven();
        meet(f, v.t == Value::tBool ? Number::Bool : v.t == Value::tInt ? Number::I64 : v.t == Value::tFloat ? Number::F64 : v.kind);
        return;
    }
    if (v.is(Sort::Array)) {
        const Array& a = arrayOf(v);
        for (size_t k = 0; k < a.shape.size(); ++k) axis(depth + k, a.shape[k]);
        if (f.shape.size() != depth + a.shape.size()) uneven();
        return meet(f, a.kind);
    }
    if (v.is(Sort::Range)) {
        axis(depth, static_cast<Range*>(v.o)->count());
        if (f.shape.size() != depth + 1) uneven();
        return meet(f, Number::I64);
    }
    if (isRow(v)) {
        const auto& l = static_cast<List*>(v.o)->v;
        axis(depth, static_cast<long long>(l.size()));
        m.toil(l.size() * 8);
        for (size_t i = 0; i < l.size(); ++i) look(m, l[i], depth + 1, f, first && i == 0);
        if (l.empty() && f.shape.size() != depth + 1) uneven();
        return;
    }
    if (v.is(Sort::Str)) wrong("TypeError", "arrays of texts are not in the lab's numpy, only arrays of numbers. (Keep texts in a list)");
    wrong("TypeError", std::string("an array holds numbers here, not '") + m.typeName(v) + "'");
}
void putValue(Machine& m, Number k, char* at, const Value& v) {
    if (v.is(Sort::Array) && arrayOf(v).count() == 1) return copyNumbers(k, at, {}, arrayOf(v).kind, arrayOf(v).at(), {}, {});
    if (!v.number()) wrong(v.is(Sort::Str) ? "ValueError" : "TypeError", v.is(Sort::Str) ? "could not convert string to float: " + m.repr(v) : std::string("float() argument must be a string or a real number, not '") + m.typeName(v) + "'");
    if (v.whole()) {
        const Big x = v.i;
        if (v.t == Value::tInt && isWhole(k) && k != Number::Bool && k != Number::I64 && !m.single()) {
            Big back;
            put(k, at, 0, 1, &x), take(k, at, 0, 1, &back);
            if (back != x || (k == Number::U64 && x < 0)) wrong("OverflowError", "Python integer " + std::to_string(x) + " out of bounds for " + nameOf(k));
        }
        return put(k, at, 0, 1, &x);
    }
    const double x = v.real();
    put(k, at, 0, 1, &x);
}
void fill(Machine& m, Number k, char*& at, const Value& v) {
    const long long size = sizeOf(k);
    if (v.is(Sort::Array)) {
        const Array& a = arrayOf(v);
        copyNumbers(k, at, stepsOf(a.shape, sizeOf(k)), a.kind, a.at(), a.steps, a.shape);
        at += a.count() * size;
    } else if (v.is(Sort::Range)) {
        const Range& r = *static_cast<Range*>(v.o);
        for (long long i = 0; i < r.count(); ++i, at += size) putValue(m, k, at, Value::of(r.from + i * r.by));
    } else if (isRow(v)) {
        for (const Value& x : static_cast<List*>(v.o)->v) fill(m, k, at, x);
    } else {
        putValue(m, k, at, v), at += size;
    }
}

}  // namespace

Value asArray(Machine& m, const Value& v, const Number* as) {
    if (v.is(Sort::Array)) return !as || *as == arrayOf(v).kind ? v : recast(m, arrayOf(v), *as);
    if (v.is(Sort::Bytes)) {
        const Bytes& b = *static_cast<Bytes*>(v.o);
        const Value  r = newArray(m, Number::U8, {static_cast<long long>(b.size())});
        std::memcpy(arrayOf(r).at(), b.data(), b.size());
        return as && *as != Number::U8 ? recast(m, arrayOf(r), *as) : r;
    }
    if (v.is(Sort::Instance)) {
        if (Value made; m.asks(v, "__array__", {}, made) && made.is(Sort::Array)) return asArray(m, made, as);
    }
    if (v.is(Sort::Dict) || v.is(Sort::Set) || v.is(Sort::Look) || v.is(Sort::Gen) || v.is(Sort::Iter)) wrong("TypeError", std::string("an array cannot be made of a '") + m.typeName(v) + "'; make a list of it first");
    Found f;
    look(m, v, 0, f, true);
    const Number  k = as ? *as : m.single() ? (f.any && f.kind == Number::Bool ? Number::Bool : Number::F32) : f.any ? f.kind : Number::F64;
    const Value r = newArray(m, k, f.shape);
    m.toil(arrayOf(r).all->size());
    char* at = arrayOf(r).at();
    if (arrayOf(r).count() > 0) fill(m, k, at, v);
    return r;
}

// Do two arrays look at the same bytes, but not at the same places in the same order?
static bool entangled(const Array& to, const Array& what) { return to.all == what.all && !(to.from == what.from && to.steps == what.steps && to.shape == what.shape); }

void copyInto(Machine& m, const Array& to, const Value& what) {
    const Number  k    = to.kind;
    const Value from = asArray(m, what);
    if (what.t == Value::tInt && isWhole(k)) {  // (300 does not fit into a uint8)
        char at[16];
        putValue(m, k, at, what);
    }
    const Array& x = arrayOf(from);
    Shape        s = x.shape;
    while (s.size() > to.shape.size() && s[0] == 1) s.erase(s.begin());
    bool fits = s.size() <= to.shape.size();
    for (size_t i = 0; i < s.size() && fits; ++i) fits = s[s.size() - 1 - i] == 1 || s[s.size() - 1 - i] == to.shape[to.shape.size() - 1 - i];
    if (!fits) wrong("ValueError", "could not broadcast input array from shape " + closeText(x.shape) + " into shape " + closeText(to.shape));
    const Value  held = entangled(to, x) ? recast(m, x, x.kind) : from;
    const Array& y    = arrayOf(held);
    Shape        steps(to.shape.size(), 0);
    for (size_t i = 0; i < s.size(); ++i)
        if (s[s.size() - 1 - i] != 1) steps[steps.size() - 1 - i] = y.steps[y.steps.size() - 1 - i];
    m.toil(static_cast<size_t>(to.count() * sizeOf(k)));
    copyNumbers(k, to.at(), to.steps, y.kind, y.at(), steps, to.shape);
}

// ---- Arithmetic -----------------------------------------------------------------------------------------------------------------------
namespace {

struct Side {
    Value        held;
    const Array* a    = nullptr;
    char         weak = 0;  // a number of Python's own, whole ('i'), with a point ('f') or complex ('c'): it takes on the kind of what it meets
};
Side sideOf(Machine& m, const Value& v) {
    Side s;
    s.weak = v.t == Value::tInt || (m.single() && v.whole()) ? 'i' : v.t == Value::tFloat ? 'f' : isPlain(v) ? 'c' : 0;
    s.held = asArray(m, v), s.a = &arrayOf(s.held);
    return s;
}
bool holds(Number k, Big x) { return k == Number::I64 || (k == Number::U64 ? x >= 0 : isWhole(k) && k != Number::Bool && (about(k).sort == 'u' ? x >= 0 && x >> (8 * sizeOf(k)) == 0 : x >> (8 * sizeOf(k) - 1) == 0 || x >> (8 * sizeOf(k) - 1) == -1)); }

// ulab knows bytes, 16-bit numbers and floats; a plain number becomes the smallest of them that holds it.
Number least(const Side& s) {
    if (s.weak == 'f') return Number::F32;
    if (s.weak == 'c') return Number::C64;
    if (s.weak != 'i') return s.a->kind == Number::Bool ? Number::U8 : s.a->kind;
    Big x;
    take(s.a->kind, s.a->at(), 0, 1, &x);
    for (Number k : {Number::U8, Number::I8, Number::U16, Number::I16})
        if (holds(k, x)) return k;
    return Number::F32;
}
Number metSmall(const Side& x, const Side& y) {
    Number a = least(x), b = least(y);
    if (a > b) std::swap(a, b);
    if (a == b || b >= Number::F32) return b;
    if (a == Number::I16 && b == Number::U16) return Number::F32;
    return a == Number::I8 && b == Number::U16 ? Number::I16 : a == Number::I8 && b == Number::U8 ? Number::I16 : b;
}
// The kind in which two sides are worked on. Numbers of Python take on the kind of the other side.
Number met(Machine& m, Side& x, Side& y) {
    if (m.single()) return metSmall(x, y);
    if (!x.weak == !y.weak) return joined(x.a->kind, y.a->kind);
    Side&      weak = x.weak ? x : y;
    const Number k    = (x.weak ? y : x).a->kind;
    const Number to   = weak.weak == 'c' ? (k == Number::F16 || k == Number::F32 || k == Number::C64 ? Number::C64 : Number::C128) : weak.weak == 'f' ? (isWhole(k) ? Number::F64 : k) : k == Number::Bool ? Number::I64 : k;
    if (weak.a->kind != to && !isWhole(to)) weak.held = recast(m, *weak.a, to), weak.a = &arrayOf(weak.held);
    return to;
}
void mustHold(const Side& s, Number k) {
    if (s.weak != 'i' || !isWhole(k)) return;
    Big x;
    take(s.a->kind, s.a->at(), 0, 1, &x);
    if (!holds(k, x)) wrong("OverflowError", "Python integer " + std::to_string(x) + " out of bounds for " + nameOf(k));
}

const char* const kNames[] = {"add", "subtract", "multiply", "divide", "floor_divide", "remainder", "power", "bitwise_and", "bitwise_or", "bitwise_xor", "left_shift", "right_shift", "less", "less_equal", "greater", "greater_equal", "equal",
                              "not_equal", "matmul", "maximum", "minimum", "fmax", "fmin", "arctan2", "hypot", "copysign", "fmod", "logaddexp", "logical_and", "logical_or", "logical_xor", "heaviside"};

Big power(Big base, Big n) {
    Bits r = 1, b = static_cast<Bits>(base);
    for (; n > 0; n >>= 1, b *= b)
        if (n & 1) r *= b;
    return static_cast<Big>(r);
}
// Python rounds a quotient down. (What is divided by 0 is 0 in numpy.)
void split(Big a, Big b, Big& n, Big& rest) {
    n = rest = 0;
    if (b == 0) return;
    if (b == -1) return void(n = static_cast<Big>(0 - static_cast<Bits>(a)));
    n = a / b, rest = a % b;
    if (rest != 0 && (rest < 0) != (b < 0)) --n, rest += b;
}
double floored(double a, double b, double& rest) {
    rest = std::fmod(a, b);
    if (b == 0.0) return a / b;
    double n = (a - rest) / b;
    if (rest != 0.0) {
        if ((b < 0.0) != (rest < 0.0)) rest += b, n -= 1.0;
    } else {
        rest = std::copysign(0.0, b);
    }
    if (n == 0.0) return std::copysign(0.0, a / b);
    const double down = std::floor(n);
    return n - down > 0.5 ? down + 1.0 : down;
}
// f(a, b) for each pair. (A function of its own for every operation, so that the loops are short ones.)
template <class T, class R, class F> void each(const T* a, const T* b, R* r, size_t n, F&& f) {
    for (size_t i = 0; i < n; ++i) r[i] = f(a[i], b[i]);
}
void join(int op, bool plus, const Big* a, const Big* b, Big* r, size_t n) {
    const auto u = [](Big x) { return static_cast<Bits>(x); };
    const auto s = [](Bits x) { return static_cast<Big>(x); };
    switch (op) {
        case kAdd: return each(a, b, r, n, [&](Big x, Big y) { return s(u(x) + u(y)); });
        case kSub: return each(a, b, r, n, [&](Big x, Big y) { return s(u(x) - u(y)); });
        case kMul: return each(a, b, r, n, [&](Big x, Big y) { return s(u(x) * u(y)); });
        case kFloor: case kMod:
            return each(a, b, r, n, [&](Big x, Big y) {
                if (plus) return y == 0 ? 0 : s(op == kFloor ? u(x) / u(y) : u(x) % u(y));
                Big q, rest;
                split(x, y, q, rest);
                return op == kFloor ? q : rest;
            });
        case kFMod: return each(a, b, r, n, [&](Big x, Big y) { return y == 0 || y == -1 ? 0 : plus ? s(u(x) % u(y)) : x % y; });
        case kPow: return each(a, b, r, n, power);
        case kAnd: return each(a, b, r, n, [](Big x, Big y) { return x & y; });
        case kOr: return each(a, b, r, n, [](Big x, Big y) { return x | y; });
        case kXor: return each(a, b, r, n, [](Big x, Big y) { return x ^ y; });
        case kShl: return each(a, b, r, n, [&](Big x, Big y) { return y < 0 || y > 63 ? 0 : s(u(x) << y); });
        case kShr: return each(a, b, r, n, [&](Big x, Big y) { return y < 0 || y > 63 ? (x < 0 && !plus ? Big{-1} : Big{0}) : plus ? s(u(x) >> y) : x >> y; });
        case kMax: case kFMax: return each(a, b, r, n, [&](Big x, Big y) { return (plus ? u(x) > u(y) : x > y) ? x : y; });
        case kMin: case kFMin: return each(a, b, r, n, [&](Big x, Big y) { return (plus ? u(x) < u(y) : x < y) ? x : y; });
        default: break;
    }
}
void join(int op, bool, const double* a, const double* b, double* r, size_t n) {
    switch (op) {
        case kAdd: return each(a, b, r, n, [](double x, double y) { return x + y; });
        case kSub: return each(a, b, r, n, [](double x, double y) { return x - y; });
        case kMul: return each(a, b, r, n, [](double x, double y) { return x * y; });
        case kDiv: return each(a, b, r, n, [](double x, double y) { return x / y; });
        case kFloor: case kMod:
            return each(a, b, r, n, [&](double x, double y) {
                double       rest;
                const double q = floored(x, y, rest);
                return op == kFloor ? q : rest;
            });
        case kFMod: return each(a, b, r, n, [](double x, double y) { return std::fmod(x, y); });
        case kPow: return each(a, b, r, n, [](double x, double y) { return y == 2.0 ? x * x : std::pow(x, y); });
        case kMax: return each(a, b, r, n, [](double x, double y) { return x >= y || std::isnan(x) ? x : y; });
        case kMin: return each(a, b, r, n, [](double x, double y) { return x <= y || std::isnan(x) ? x : y; });
        case kFMax: return each(a, b, r, n, [](double x, double y) { return x >= y || std::isnan(y) ? x : y; });
        case kFMin: return each(a, b, r, n, [](double x, double y) { return x <= y || std::isnan(y) ? x : y; });
        case kAtan2: return each(a, b, r, n, [](double x, double y) { return std::atan2(x, y); });
        case kHypot: return each(a, b, r, n, [](double x, double y) { return std::hypot(x, y); });
        case kCopySign: return each(a, b, r, n, [](double x, double y) { return std::copysign(x, y); });
        case kLogAddExp: return each(a, b, r, n, [](double x, double y) { return x == y ? x + 0.69314718055994530942 : std::max(x, y) + std::log1p(std::exp(-std::fabs(x - y))); });
        case kHeaviside: return each(a, b, r, n, [](double x, double y) { return std::isnan(x) ? x : x == 0.0 ? y : x > 0.0 ? 1.0 : 0.0; });
        default: break;
    }
}
void join(int op, bool, const Pair* a, const Pair* b, Pair* r, size_t n) {
    switch (op) {
        case kAdd: return each(a, b, r, n, [](const Pair& x, const Pair& y) { return x + y; });
        case kSub: return each(a, b, r, n, [](const Pair& x, const Pair& y) { return x - y; });
        case kMul: return each(a, b, r, n, [](const Pair& x, const Pair& y) { return Pair(x.real() * y.real() - x.imag() * y.imag(), x.real() * y.imag() + x.imag() * y.real()); });
        case kDiv: return each(a, b, r, n, [](const Pair& x, const Pair& y) { return x / y; });
        case kPow: return each(a, b, r, n, [](const Pair& x, const Pair& y) { return y == Pair(2.0) ? x * x : std::pow(x, y); });
        default: break;
    }
}
template <class T> void test(int op, bool plus, const T* a, const T* b, Big* r, size_t n) {
    if constexpr (std::is_same_v<T, Pair>) {
        each(a, b, r, n, [&](const T& x, const T& y) { return (x == y) == (op == kEqual) ? Big{1} : Big{0}; });
    } else {
        const auto less = [&](T x, T y) {
            if constexpr (std::is_same_v<T, Big>)
                if (plus) return static_cast<Bits>(x) < static_cast<Bits>(y);
            return x < y;
        };
        switch (op) {
            case kLess: return each(a, b, r, n, [&](T x, T y) { return Big{less(x, y)}; });
            case kLessEqual: return each(a, b, r, n, [&](T x, T y) { return Big{less(x, y) || x == y}; });
            case kGreater: return each(a, b, r, n, [&](T x, T y) { return Big{less(y, x)}; });
            case kGreaterEqual: return each(a, b, r, n, [&](T x, T y) { return Big{less(y, x) || x == y}; });
            case kEqual: return each(a, b, r, n, [](T x, T y) { return Big{x == y}; });
            case kNotEqual: return each(a, b, r, n, [](T x, T y) { return Big{!(x == y)}; });
            case kBoth: return each(a, b, r, n, [](T x, T y) { return Big{x != T(0) && y != T(0)}; });
            case kEither: return each(a, b, r, n, [](T x, T y) { return Big{x != T(0) || y != T(0)}; });
            case kOneOf: return each(a, b, r, n, [](T x, T y) { return Big{(x != T(0)) != (y != T(0))}; });
            default: break;
        }
    }
}
bool tests(int op) { return (op >= kLess && op <= kNotEqual) || (op >= kBoth && op <= kOneOf); }

template <class T> void work(int op, bool plus, const Side& x, const Side& y, const Array& out) {
    goOver<3>(out.shape, {stepsFor(*x.a, out.shape), stepsFor(*y.a, out.shape), out.steps}, {x.a->at(), y.a->at(), out.at()}, [&](const std::array<char*, 3>& at, const std::array<long long, 3>& step, size_t n) {
        T a[kBlock], b[kBlock];
        take(x.a->kind, at[0], step[0], n, a), take(y.a->kind, at[1], step[1], n, b);
        if (tests(op)) {
            Big r[kBlock];
            test(op, plus, a, b, r, n), put(out.kind, at[2], step[2], n, r);
        } else {
            T r[kBlock];
            join(op, plus, a, b, r, n), put(out.kind, at[2], step[2], n, r);
        }
    });
}
// a += b: may the result go into an array of this kind?
bool goesInto(Number from, Number to) {
    const auto rank = [](Number k) { return about(k).sort == 'b' ? 0 : about(k).sort == 'u' ? 1 : about(k).sort == 'i' ? 2 : about(k).sort == 'f' ? 3 : 4; };
    return rank(from) <= rank(to);
}

}  // namespace

Value joinArrays(Machine& m, int op, const Value& a, const Value& b, const Value* into) {
    Side x = sideOf(m, a), y = sideOf(m, b);
    if (x.a->kind == Number::Bool && x.weak) x.weak = 0;
    Number as = met(m, x, y);
    const bool bits = op >= kAnd && op <= kShr, logic = op >= kBoth && op <= kOneOf;
    if (!tests(op)) mustHold(x, as), mustHold(y, as);
    else if (isWhole(as) && !logic) as = x.weak || y.weak ? Number::I64 : as;  // (whether a byte is less than 300 can be asked)
    Number gives = tests(op) ? Number::Bool : as;
    const auto unfit = [&] {
        wrong("TypeError", std::string("ufunc '") + kNames[op] + "' not supported for the input types, and the inputs could not be safely coerced to any supported types according to the casting rule ''safe''");
    };
    if (bits && !isWhole(as)) unfit();
    if (!tests(op) && as == Number::Bool) {
        if (op == kSub) wrong("TypeError", "numpy boolean subtract, the `-` operator, is not supported, use the bitwise_xor, the `^` operator, or the logical_xor function instead.");
        if (op == kAdd || op == kMul) gives = Number::Bool;  // (or, and)
        else if (op == kFloor || op == kMod || op == kPow || op == kFMod || op == kShl || op == kShr) as = gives = Number::I8;
    }
    const bool broken = op == kDiv || op == kAtan2 || op == kHypot || op == kCopySign || op == kLogAddExp || op == kHeaviside;
    if (broken && isWhole(as)) as = gives = m.single() ? Number::F32 : op == kDiv || sizeOf(as) > 2 ? Number::F64 : sizeOf(as) == 1 ? Number::F16 : Number::F32;
    if (m.single() && op == kPow) as = gives = Number::F32;
    if (isPair(as) && (op > kPow && op != kEqual && op != kNotEqual)) unfit();
    if (isPair(as) && (op == kFloor || op == kMod)) unfit();
    if (op == kPow && isWhole(as) && about(as).sort == 'i') {
        const Value   e = densely(m, y.held);
        const Array&  p = arrayOf(e);
        for (long long i = 0; i < p.count(); ++i) {
            Big n;
            take(p.kind, p.at() + i * sizeOf(p.kind), 0, 1, &n);
            if (n < 0) wrong("ValueError", "Integers to negative integer powers are not allowed.");
        }
    }
    const Shape shape = spread(x.a->shape, y.a->shape);
    Value       out;
    if (into) {
        const Array& t = arrayOf(*into);
        if (!t.open) wrong("ValueError", "output array is read-only");
        if (spread(t.shape, shape) != t.shape) wrong("ValueError", "non-broadcastable output operand with shape " + closeText(t.shape) + " doesn't match the broadcast shape " + closeText(shape));
        if (!goesInto(gives, t.kind) && !m.single())
            wrong("numpy._core._exceptions.UFuncTypeError", std::string("Cannot cast ufunc '") + kNames[op] + "' output from dtype('" + nameOf(gives) + "') to dtype('" + nameOf(t.kind) + "') with casting rule 'same_kind'");
        out = *into;
        for (Side* s : {&x, &y})
            if (entangled(t, *s->a)) s->held = recast(m, *s->a, s->a->kind), s->a = &arrayOf(s->held);
    } else {
        out = newArray(m, gives, shape);
    }
    const Array& t = arrayOf(out);
    m.reckon(static_cast<double>(t.count()) * (op == kPow || op >= kFMax ? 10.0 : 1.0));
    if (isPair(as)) work<Pair>(op, false, x, y, t);
    else if (isReal(as)) work<double>(op, false, x, y, t);
    else work<Big>(op, as == Number::U64, x, y, t);
    if (into) return out;
    const Value r = settled(m, out);
    if ((isPlain(a) || isPlain(b)) && (isPlain(a) || a.t < Value::tObject) && (isPlain(b) || b.t < Value::tObject)) {  // all of it is Python's own
        if (r.is(Sort::Array)) arrayOf(r).plain = true;
        else return gives == Number::Bool ? Value::of(r.i != 0) : r;
    }
    return r;
}

Number kindOfBoth(Machine& m, const Value& a, const Value& b) {
    Side x = sideOf(m, a), y = sideOf(m, b);
    return met(m, x, y);
}

Value turned(Machine& m, int op, const Value& a) {
    const Value  held = asArray(m, a);
    const Array& x    = arrayOf(held);
    if (op == kXor && !isWhole(x.kind)) wrong("TypeError", "ufunc 'invert' not supported for the input types, and the inputs could not be safely coerced to any supported types according to the casting rule ''safe''");
    if (op == kSub && x.kind == Number::Bool) wrong("TypeError", "The numpy boolean negative, the `-` operator, is not supported, use the `~` operator or the logical_not function instead.");
    const Number   gives = op == kMax && x.kind == Number::C128 ? Number::F64 : op == kMax && x.kind == Number::C64 ? Number::F32 : x.kind;
    const Value  out   = newArray(m, gives, x.shape);
    const Array& t     = arrayOf(out);
    m.reckon(static_cast<double>(x.count()));
    goOver<2>(x.shape, {x.steps, t.steps}, {x.at(), t.at()}, [&](const std::array<char*, 2>& at, const std::array<long long, 2>& step, size_t n) {
        if (isWhole(x.kind)) {
            Big v[kBlock];
            take(x.kind, at[0], step[0], n, v);
            for (size_t i = 0; i < n; ++i)
                v[i] = op == kXor ? (x.kind == Number::Bool ? Big{v[i] == 0} : ~v[i]) : op == kSub || (op == kMax && v[i] < 0 && x.kind != Number::U64) ? static_cast<Big>(0 - static_cast<Bits>(v[i])) : v[i];
            put(t.kind, at[1], step[1], n, v);
        } else if (isReal(x.kind)) {
            double v[kBlock];
            take(x.kind, at[0], step[0], n, v);
            for (size_t i = 0; i < n; ++i) v[i] = op == kSub ? -v[i] : op == kMax ? std::fabs(v[i]) : v[i];
            put(t.kind, at[1], step[1], n, v);
        } else {
            Pair v[kBlock];
            take(x.kind, at[0], step[0], n, v);
            for (size_t i = 0; i < n; ++i) v[i] = op == kSub ? -v[i] : op == kMax ? Pair(std::hypot(v[i].real(), v[i].imag()), 0.0) : v[i];
            put(t.kind, at[1], step[1], n, v);
        }
    });
    const Value r = settled(m, out);
    if (isPlain(a)) {
        if (r.is(Sort::Array)) arrayOf(r).plain = true;
        else return Value::of(r.f);
    }
    return r;
}

// Rows times columns, for each pair of matrices.
template <class T> static void multiply(const Array& l, const Array& r, const Array& out, size_t rows, size_t inner, size_t columns, const std::vector<std::pair<long long, long long>>& pairs) {
    std::vector<T> a(rows * inner), b(inner * columns), c(rows * columns);
    const auto     all = [](Number k, const char* from, std::vector<T>& to) {
        const int size = sizeOf(k);
        for (size_t i = 0; i < to.size(); i += kBlock) {
            const size_t n = std::min(kBlock, to.size() - i);
            if constexpr (std::is_same_v<T, float>) {
                double x[kBlock];
                take(k, from + static_cast<std::ptrdiff_t>(i) * size, size, n, x);
                for (size_t j = 0; j < n; ++j) to[i + j] = static_cast<float>(x[j]);
            } else {
                take(k, from + static_cast<std::ptrdiff_t>(i) * size, size, n, to.data() + i);
            }
        }
    };
    char* at = out.at();
    for (const auto& [p, q] : pairs) {
        all(l.kind, l.at() + p, a), all(r.kind, r.at() + q, b);
        std::fill(c.begin(), c.end(), T(0));
        for (size_t i = 0; i < rows; ++i)
            for (size_t k = 0; k < inner; ++k) {
                const T        x = a[i * inner + k];
                const T* const y = b.data() + k * columns;
                T* const       z = c.data() + i * columns;
                for (size_t j = 0; j < columns; ++j)
                    if constexpr (std::is_same_v<T, Big>) z[j] = static_cast<Big>(static_cast<Bits>(z[j]) + static_cast<Bits>(x) * static_cast<Bits>(y[j]));
                    else z[j] += x * y[j];
            }
        const int size = sizeOf(out.kind);
        for (size_t i = 0; i < c.size(); i += kBlock, at += static_cast<std::ptrdiff_t>(kBlock) * size) {
            const size_t n = std::min(kBlock, c.size() - i);
            if constexpr (std::is_same_v<T, float>) {
                double x[kBlock];
                for (size_t j = 0; j < n; ++j) x[j] = static_cast<double>(c[i + j]);
                put(out.kind, at, size, n, x);
            } else {
                put(out.kind, at, size, n, c.data() + i);
            }
            if (n < kBlock) {
                at += static_cast<std::ptrdiff_t>(n) * size;
                break;
            }
        }
    }
}
Value multiplied(Machine& m, const Value& a, const Value& b) {
    const Side x = sideOf(m, a), y = sideOf(m, b);
    if (x.a->shape.empty() || y.a->shape.empty()) wrong("ValueError", std::string("matmul: Input operand ") + (x.a->shape.empty() ? "0" : "1") + " does not have enough dimensions (has 0, gufunc core with signature (n?,k),(k,m?)->(n?,m?) requires 1)");
    const Number  k = m.single() ? Number::F32 : joined(x.a->kind, y.a->kind);
    const Value l = densely(m, x.held), r = densely(m, y.held);
    Shape       s = arrayOf(l).shape, t = arrayOf(r).shape;
    const bool  row = s.size() == 1, column = t.size() == 1;
    if (row) s.insert(s.begin(), 1);
    if (column) t.push_back(1);
    const long long rows = s[s.size() - 2], inner = s.back(), columns = t.back();
    if (t[t.size() - 2] != inner)
        wrong("ValueError", "matmul: Input operand 1 has a mismatch in its core dimension 0, with gufunc signature (n?,k),(k,m?)->(n?,m?) (size " + std::to_string(t[t.size() - 2]) + " is different from " + std::to_string(inner) + ")");
    const Shape outerA(s.begin(), s.end() - 2), outerB(t.begin(), t.end() - 2), outer = spread(outerA, outerB);
    Shape       gives = outer;
    if (!row) gives.push_back(rows);
    if (!column) gives.push_back(columns);
    const Value out  = newArray(m, k, gives);
    long long   many = 1;
    for (long long n : outer) many *= n;
    const double work = static_cast<double>(many) * static_cast<double>(rows) * static_cast<double>(inner) * static_cast<double>(columns) * (isPair(k) ? 4.0 : 1.0);
    m.reckon(work * (m.single() ? 2.0 : 0.3));  // (several at once, where the processor can)
    // Where the matrix number n of a row of them lies, if it spreads.
    const auto place = [&](const Shape& of, long long n, long long step) {
        long long at = 0;
        for (size_t i = 0; i < of.size(); ++i) {
            const long long full = outer[outer.size() - 1 - i], here = n % full, len = of[of.size() - 1 - i];
            n /= full, at += len != 1 ? here * step : 0, step *= len;
        }
        return at;
    };
    std::vector<std::pair<long long, long long>> pairs;
    if (rows > 0 && columns > 0)
        for (long long n = 0; n < many; ++n) pairs.emplace_back(place(outerA, n, rows * inner * sizeOf(arrayOf(l).kind)), place(outerB, n, inner * columns * sizeOf(arrayOf(r).kind)));
    const auto go = [&](auto like) { multiply<decltype(like)>(arrayOf(l), arrayOf(r), arrayOf(out), static_cast<size_t>(rows), static_cast<size_t>(inner), static_cast<size_t>(columns), pairs); };
    if (isPair(k)) go(Pair{});
    else if (isWhole(k)) go(Big{});
    else if (k == Number::F64) go(double{});
    else go(float{});
    return settled(m, out);
}

// ---- Indices -----------------------------------------------------------------------------------------------------------------------------
bool isEllipsis(const Value& v) { return v.is(Sort::Native) && std::strcmp(static_cast<Native*>(v.o)->name, "Ellipsis") == 0; }

namespace {

// Which numbers of an array the brackets behind it mean.
struct Spot {
    Shape                  shape, steps;  // of the axes that are left
    long long              from  = 0;     // in bytes
    bool                   rows  = false; // there are rows of places in it, a[[0, 2]] or a[a > 0]:
    Shape                  across;        // their shape
    std::vector<long long> each;          // how many bytes further each of them begins
    size_t                 place = 0;     // before which of the axes that are left theirs come
    bool                   mask  = false;
};

long long within(long long i, long long n, size_t axis) {
    if (i < -n || i >= n) wrong("IndexError", "index " + std::to_string(i) + " is out of bounds for axis " + std::to_string(axis) + " with size " + std::to_string(n));
    return i < 0 ? i + n : i;
}

}  // namespace

// The places where a mask is true: a row of them for each of its axes.
std::vector<Value> placesIn(Machine& m, const Array& mask) {
    std::vector<Value>                  rows;
    std::vector<std::vector<long long>> at(mask.shape.size());
    Shape                               i(mask.shape.size(), 0);
    const Value                         flat = recast(m, mask, Number::Bool);
    const char*                         p    = arrayOf(flat).at();
    for (long long k = 0, n = mask.count(); k < n; ++k) {
        if (p[k])
            for (size_t j = 0; j < i.size(); ++j) at[j].push_back(i[j]);
        for (size_t j = i.size(); j-- > 0;) {
            if (++i[j] < mask.shape[j]) break;
            i[j] = 0;
        }
    }
    for (const auto& row : at) {
        rows.push_back(newArray(m, Number::I64, {static_cast<long long>(row.size())}));
        if (!row.empty()) std::memcpy(arrayOf(rows.back()).at(), row.data(), row.size() * sizeof(long long));
    }
    return rows;
}

namespace {

Spot spotOf(Machine& m, const Array& a, const Value& at) {
    std::vector<Value> parts;
    if (at.is(Sort::Tuple) && !static_cast<List*>(at.o)->slice) parts = static_cast<List*>(at.o)->v;
    else parts.push_back(at);
    // Lists become arrays, masks rows of places.
    struct Part {
        Value       v;
        std::vector<Value> rows;
        size_t      axes = 1;
    };
    std::vector<Part> all;
    size_t            used = 0;
    bool              rest = false, some = false, masked = false;
    for (const Value& v : parts) {
        Part p;
        p.v = v;
        if (v.isNone() || v.t == Value::tBool || (v.t == Value::tWhole && v.kind == Number::Bool)) p.axes = 0;  // (a[True] is a[None], a[False] has nothing in it)
        else if (isEllipsis(v)) {
            if (rest) wrong("IndexError", "an index can only have a single ellipsis ('...')");
            rest = true, p.axes = 0;
        } else if (v.is(Sort::Array) || v.is(Sort::List) || (v.is(Sort::Tuple) && !static_cast<List*>(v.o)->slice) || v.is(Sort::Range)) {
            Value row = asArray(m, v);
            if (arrayOf(row).count() == 0 && !v.is(Sort::Array)) row = recast(m, arrayOf(row), Number::I64);
            const Array& r = arrayOf(row);
            if (r.kind == Number::Bool && (!m.single() || r.shape.size() > 0)) {
                for (size_t k = 0; k < r.shape.size(); ++k)
                    if (used + k >= a.shape.size() || r.shape[k] != a.shape[used + k]) {
                        if (used + k >= a.shape.size()) wrong("IndexError", "too many indices for array: array is " + std::to_string(a.shape.size()) + "-dimensional, but " + std::to_string(used + r.shape.size()) + " were indexed");
                        wrong("IndexError", "boolean index did not match indexed array along axis " + std::to_string(used + k) + "; size of axis is " + std::to_string(a.shape[used + k]) + " but size of corresponding boolean axis is " + std::to_string(r.shape[k]));
                    }
                p.rows = placesIn(m, r), p.axes = r.shape.size(), masked = true;
            } else {
                if (!isWhole(r.kind)) wrong("IndexError", "arrays used as indices must be of integer (or boolean) type");
                p.rows.push_back(row);
            }
            some = true;
        } else if (!v.whole() && !(v.is(Sort::Tuple) && static_cast<List*>(v.o)->slice)) {
            wrong("IndexError", "only integers, slices (`:`), ellipsis (`...`), numpy.newaxis (`None`) and integer or boolean arrays are valid indices");
        }
        used += p.axes;
        all.push_back(std::move(p));
    }
    if (used > a.shape.size()) wrong("IndexError", "too many indices for array: array is " + std::to_string(a.shape.size()) + "-dimensional, but " + std::to_string(used) + " were indexed");

    Spot   s;
    size_t axis = 0;
    int    gap  = 0;  // 0: no row of places yet, 1: they have begun, 2: something else has come after them, 3: and then more of them
    std::vector<std::pair<Value, size_t>> rows;  // and which axis each of them belongs to
    s.from = a.from, s.rows = some, s.mask = masked && all.size() == 1;
    const auto stays = [&](long long n, long long step) {
        s.shape.push_back(n), s.steps.push_back(step);
        if (gap == 1) gap = 2;
    };
    const auto begins = [&] {
        if (gap == 0) gap = 1, s.place = s.shape.size();
        else if (gap == 2) gap = 3;
    };
    for (const Part& p : all) {
        if (!p.rows.empty() || (p.axes == 0 && p.v.is(Sort::Array))) {
            begins();
            for (const Value& r : p.rows) rows.emplace_back(r, axis++);
        } else if (p.axes == 0 && !isEllipsis(p.v)) {
            stays(p.v.isNone() || p.v.i ? 1 : 0, 0);
        } else if (isEllipsis(p.v)) {
            const size_t left = a.shape.size() - used;
            if (left == 0 && gap == 1) gap = 2;
            for (size_t k = 0; k < left; ++k, ++axis) stays(a.shape[axis], a.steps[axis]);
        } else if (p.v.whole()) {
            if (some) begins();
            s.from += within(p.v.i, a.shape[axis], axis) * a.steps[axis], ++axis;
        } else {
            const auto& q = static_cast<List*>(p.v.o)->v;
            long long   from, to, step;
            if (!m.cut(a.shape[axis], q[0], q[1], q[2], from, to, step)) throw Raised{};
            const long long n = step > 0 ? (to > from ? (to - from + step - 1) / step : 0) : (from > to ? (from - to - step - 1) / -step : 0);
            if (n > 0) s.from += from * a.steps[axis];
            stays(n, step * a.steps[axis]), ++axis;
        }
    }
    for (; axis < a.shape.size(); ++axis) s.shape.push_back(a.shape[axis]), s.steps.push_back(a.steps[axis]);
    if (!some) return s;
    if (gap == 3) s.place = 0;
    for (const auto& r : rows) {
        const Shape& b = arrayOf(r.first).shape;
        for (size_t k = 0; k < std::min(b.size(), s.across.size()); ++k)
            if (const long long x = b[b.size() - 1 - k], y = s.across[s.across.size() - 1 - k]; x != y && x != 1 && y != 1) {
                std::string shapes;
                for (const auto& q : rows) shapes += closeText(arrayOf(q.first).shape) + " ";
                wrong("IndexError", "shape mismatch: indexing arrays could not be broadcast together with shapes " + shapes);
            }
        s.across = spread(s.across, b);
    }
    long long n = 1;
    for (long long k : s.across) n *= k;
    m.hold(static_cast<size_t>(n) * sizeof(long long)), m.toil(static_cast<size_t>(n) * sizeof(long long) * rows.size());
    s.each.assign(static_cast<size_t>(n), 0);
    for (const auto& [r, k] : rows) {
        const Array& b    = arrayOf(r);
        size_t       done = 0;
        const auto   axisHere = k;
        goOver<1>(s.across, {stepsFor(b, s.across)}, {b.at()}, [&](const std::array<char*, 1>& p, const std::array<long long, 1>& step, size_t count) {
            Big x[kBlock];
            take(b.kind, p[0], step[0], count, x);
            for (size_t i = 0; i < count; ++i) s.each[done++] += within(x[i], a.shape[axisHere], axisHere) * a.steps[axisHere];
        });
    }
    return s;
}
// The shape of what comes out, and the steps of it without the axes that belong to the rows of places.
Shape wholeShape(const Spot& s) {
    Shape r = s.shape;
    r.insert(r.begin() + static_cast<std::ptrdiff_t>(s.place), s.across.begin(), s.across.end());
    return r;
}
// f(where one part of the array begins, where its counterpart in an array of the whole shape does)
template <class F> void eachPart(const Spot& s, const Shape& steps, F&& f) {
    Shape     i(s.across.size(), 0);
    long long at = 0;
    for (long long e : s.each) {
        f(e, at);
        for (size_t j = i.size(); j-- > 0;) {
            at += steps[s.place + j];
            if (++i[j] < s.across[j]) break;
            at -= i[j] * steps[s.place + j], i[j] = 0;
        }
    }
}
Shape without(const Shape& steps, const Spot& s) {
    Shape r = steps;
    r.erase(r.begin() + static_cast<std::ptrdiff_t>(s.place), r.begin() + static_cast<std::ptrdiff_t>(s.place + s.across.size()));
    return r;
}

}  // namespace

Value arrayItem(Machine& m, const Value& of, const Value& at) {
    const Array& a = arrayOf(of);
    if (at.whole() && at.t != Value::tBool && !(at.t == Value::tWhole && at.kind == Number::Bool)) {  // the most usual one
        if (a.shape.empty()) wrong("IndexError", "too many indices for array: array is 0-dimensional, but 1 were indexed");
        const long long from = a.from + within(at.i, a.shape[0], 0) * a.steps[0];
        if (a.shape.size() == 1) return numberAt(m, a.kind, &(*a.all)[0] + from);
        return lookAt(m, a, Shape(a.shape.begin() + 1, a.shape.end()), Shape(a.steps.begin() + 1, a.steps.end()), from);
    }
    const Spot s = spotOf(m, a, at);
    if (!s.rows) {
        const Value r = lookAt(m, a, s.shape, s.steps, s.from);
        const bool  dots = isEllipsis(at) || (at.is(Sort::Tuple) && std::any_of(static_cast<List*>(at.o)->v.begin(), static_cast<List*>(at.o)->v.end(), isEllipsis));
        return dots ? r : settled(m, r);
    }
    const Value  out  = newArray(m, a.kind, wholeShape(s));
    const Array& r    = arrayOf(out);
    const Shape  rest = without(r.steps, s);
    char* const  base = &(*a.all)[0] + s.from;
    const size_t size = static_cast<size_t>(sizeOf(a.kind));
    m.toil(r.all->size());
    if (r.count() > 0)
        eachPart(s, r.steps, [&](long long from, long long to) {
            if (s.shape.empty()) std::memcpy(r.at() + to, base + from, size);
            else copyNumbers(a.kind, r.at() + to, rest, a.kind, base + from, s.steps, s.shape);
        });
    return settled(m, out);
}
void arraySet(Machine& m, const Value& of, const Value& at, const Value& to) {
    const Array& a = arrayOf(of);
    if (!a.open) wrong("ValueError", "assignment destination is read-only");
    if (at.whole() && at.t != Value::tBool && a.shape.size() == 1 && to.number()) return putValue(m, a.kind, &(*a.all)[0] + a.from + within(at.i, a.shape[0], 0) * a.steps[0], to);
    const Spot s = spotOf(m, a, at);
    if (!s.rows) return copyInto(m, arrayOf(lookAt(m, a, s.shape, s.steps, s.from)), to);
    const Shape shape = wholeShape(s);
    Value       what  = asArray(m, to);
    if (to.t == Value::tInt && isWhole(a.kind)) {
        char here[16];
        putValue(m, a.kind, here, to);
    }
    if (arrayOf(what).all == a.all) what = recast(m, arrayOf(what), arrayOf(what).kind);
    const Array& w = arrayOf(what);
    bool         fits = true;
    Shape        ws   = w.shape;
    while (ws.size() > shape.size() && ws[0] == 1) ws.erase(ws.begin());
    fits = ws.size() <= shape.size();
    for (size_t k = 0; k < ws.size() && fits; ++k) fits = ws[ws.size() - 1 - k] == 1 || ws[ws.size() - 1 - k] == shape[shape.size() - 1 - k];
    if (!fits && s.mask && s.shape.empty()) wrong("ValueError", "NumPy boolean array indexing assignment cannot assign " + std::to_string(w.count()) + " input values to the " + std::to_string(s.each.size()) + " output values where the mask is true");
    if (!fits) wrong("ValueError", "shape mismatch: value array of shape " + closeText(w.shape) + "  could not be broadcast to indexing result of shape " + closeText(shape));
    Shape steps(shape.size(), 0);
    for (size_t k = 0; k < ws.size(); ++k)
        if (ws[ws.size() - 1 - k] != 1) steps[steps.size() - 1 - k] = w.steps[w.steps.size() - 1 - k];
    const Shape rest = without(steps, s);
    char* const base = &(*a.all)[0] + s.from;
    m.toil(s.each.size() * static_cast<size_t>(sizeOf(a.kind)));
    for (long long k : shape)
        if (k == 0) return;
    eachPart(s, steps, [&](long long from, long long here) { copyNumbers(a.kind, base + from, s.steps, w.kind, w.at() + here, rest, s.shape); });
}
bool arrayTruth(const Array& a) {
    if (a.count() > 1) wrong("ValueError", "The truth value of an array with more than one element is ambiguous. Use a.any() or a.all()");
    if (a.count() == 0) wrong("ValueError", "The truth value of an empty array is ambiguous. Use `array.size > 0` to check that an array is not empty.");
    Pair x;
    take(a.kind, a.at(), 0, 1, &x);
    return x != Pair(0.0);
}

// ---- How they are written --------------------------------------------------------------------------------------------------------------
namespace {

// The shortest row of figures that is this number and no other one of its kind; power: that of ten that its first figure has.
std::string figures(double x, Number k, int& power) {
    char b[48];
    x = std::fabs(x), power = 0;
    if (x == 0.0) return "0";
    for (int n = 0; n < 17; ++n) {
        std::snprintf(b, sizeof b, "%.*e", n, x);
        const double back = std::strtod(b, nullptr);
        if (k == Number::F64 || k == Number::C128 ? back == x : k == Number::F16 ? toHalf(back) == toHalf(x) : static_cast<float>(back) == static_cast<float>(x)) break;
    }
    const char* const e = std::strchr(b, 'e');
    power = std::atoi(e + 1);
    std::string s(static_cast<const char*>(b), e);
    if (s.size() > 1) s.erase(1, 1);
    while (s.size() > 1 && s.back() == '0') s.pop_back();
    return s;
}
std::string signOf(double x, bool plus) { return std::signbit(x) ? "-" : plus ? "+" : ""; }
// 12.5 with at most so many figures after the point, and at least so many; "3." of a whole one.
std::string plainly(double x, Number k, int most, int least, bool plus = false) {
    int         power;
    std::string f = figures(x, k, power), s;
    const int   after = static_cast<int>(f.size()) - 1 - power;
    if (after > most) {
        std::vector<char> b(static_cast<size_t>(std::max(0, power) + most + 40));
        std::snprintf(b.data(), b.size(), "%.*f", most, std::fabs(x));
        s = b.data();
        if (most == 0) s += '.';
        while (s.back() == '0') s.pop_back();
    } else if (power < 0) {
        s = "0." + std::string(static_cast<size_t>(-power - 1), '0') + f;
        if (x == 0.0) s = "0.";
    } else {
        if (static_cast<int>(f.size()) < power + 1) f.append(static_cast<size_t>(power + 1) - f.size(), '0');
        s = f.substr(0, static_cast<size_t>(power + 1)) + "." + f.substr(static_cast<size_t>(power + 1));
        if (x == 0.0) s = "0.";
    }
    const int has = static_cast<int>(s.size() - s.find('.') - 1);
    if (has < least) s.append(static_cast<size_t>(least - has), '0');
    return signOf(x, plus) + s;
}
// 1.25e-07 in the same way.
std::string withPower(double x, Number k, int most, int least, int powerFigures, bool plus = false) {
    int         power;
    std::string f = figures(x, k, power);
    if (static_cast<int>(f.size()) - 1 > most) {
        char b[48];
        std::snprintf(b, sizeof b, "%.*e", most, std::fabs(x));
        const char* const e = std::strchr(b, 'e');
        power = std::atoi(e + 1), f = std::string(static_cast<const char*>(b), e);
        if (f.size() > 1) f.erase(1, 1);
        while (f.size() > 1 && f.back() == '0') f.pop_back();
    }
    std::string s = f.substr(0, 1) + "." + f.substr(1);
    if (static_cast<int>(f.size()) - 1 < least) s.append(static_cast<size_t>(least + 1) - f.size(), '0');
    std::string p = std::to_string(std::abs(power));
    if (static_cast<int>(p.size()) < powerFigures) p.insert(0, static_cast<size_t>(powerFigures) - p.size(), '0');
    return signOf(x, plus) + s + (power < 0 ? "e-" : "e+") + p;
}

// All numbers of an array are written alike: so many places before the point, so many after it.
struct Form {
    Number kind;
    bool plus, powers = false;
    int  left = 0, right = 0, precision, least = 0, powerSize = -1;
    Form(const std::vector<double>& v, Number k, const Writing& w, bool sign) : kind(k), plus(sign), precision(w.precision) {
        double max = 0.0, min = 0.0;
        bool   all = true, any = false, minus = false;
        for (double x : v) {
            if (!std::isfinite(x)) all = false, minus = minus || x < 0.0;
            else {
                any = true;
                if (const double a = std::fabs(x); a != 0.0) max = std::max(max, a), min = min == 0.0 ? a : std::min(min, a);
            }
        }
        powers = max != 0.0 && (max >= 1e8 || (!w.suppress && (min < 0.0001 || max / min > 1000.0)));
        if (any) {
            int after = 0;
            for (double x : v) {
                if (!std::isfinite(x)) continue;
                const std::string s   = powers ? withPower(x, k, precision, 0, 2, plus) : plainly(x, k, precision, 0, plus);
                const size_t      dot = s.find('.'), e = s.find('e');
                left  = std::max(left, static_cast<int>(dot));
                after = std::max(after, static_cast<int>((powers ? e : s.size()) - dot - 1));
                if (powers) powerSize = std::max(powerSize, static_cast<int>(s.size() - e) - 2);
            }
            if (powers) precision = least = after, right = powerSize + 2 + after;
            else right = after;
        } else {
            powers = false;
        }
        if (!all) {
            const int beside = right + 1;
            left = std::max({left, 3 - beside, 3 + (plus || minus ? 1 : 0) - beside});
        }
    }
    std::string operator()(double x) const {
        std::string s;
        if (!std::isfinite(x)) {
            s = std::isnan(x) ? (plus ? "+nan" : "nan") : x < 0.0 ? "-inf" : plus ? "+inf" : "inf";
            const int all = left + right + 1;
            return static_cast<int>(s.size()) < all ? std::string(static_cast<size_t>(all) - s.size(), ' ') + s : s;
        }
        s = powers ? withPower(x, kind, precision, least, powerSize, plus) : plainly(x, kind, precision, 0, plus);
        const int dot = static_cast<int>(s.find('.'));
        if (dot < left) s.insert(0, static_cast<size_t>(left - dot), ' ');
        if (!powers) s.append(static_cast<size_t>(std::max(0, left + 1 + right - static_cast<int>(s.size()))), ' ');
        return s;
    }
};
std::string wholeText(Number k, Big x) { return k == Number::U64 ? std::to_string(static_cast<Bits>(x)) : std::to_string(x); }

// The places whose numbers are written: all of them, or only those near the edges.
void edges(const Array& a, size_t axis, long long at, long long edge, std::vector<long long>& places) {
    if (axis == a.shape.size()) return places.push_back(at);
    const long long n = a.shape[axis];
    for (long long i = 0; i < n; ++i) {
        if (edge > 0 && n > 2 * edge && i == edge) i = n - edge;
        edges(a, axis + 1, at + i * a.steps[axis], edge, places);
    }
}

struct Writer {
    const Array&                                a;
    const Writing&                              how;
    std::string                                 separator;
    std::vector<std::string>                    words;   // what stands for each number, in the order of edges()
    size_t                                      next = 0;
    long long                                   edge = 0;  // 0: all are shown
    std::string rowOf(size_t axis, const std::string& indent, int width) {
        if (axis == a.shape.size()) return words[next++];
        const std::string further = indent + " ";
        const long long   n = a.shape[axis];
        const bool        some = edge > 0 && n > 2 * edge;
        std::string       bare = separator;
        while (!bare.empty() && bare.back() == ' ') bare.pop_back();
        std::string s;
        if (axis + 1 == a.shape.size()) {
            const int   most = width - std::max(1, static_cast<int>(bare.size()));
            std::string line = indent;
            const auto  add  = [&](const std::string& word) {
                if (line.size() + word.size() > static_cast<size_t>(std::max(0, most)) && line.size() > indent.size()) {
                    while (!line.empty() && line.back() == ' ') line.pop_back();
                    s += line + "\n", line = indent;
                }
                line += word;
            };
            for (long long i = 0; i < n; ++i) {
                if (some && i == edge) add("..."), line += separator, i = n - edge;
                add(words[next++]);
                if (i + 1 < n) line += separator;
            }
            s += line;
        } else {
            const std::string between = bare + std::string(a.shape.size() - axis - 1, '\n');
            for (long long i = 0; i < n; ++i) {
                if (some && i == edge) s += indent + "..." + between, i = n - edge;
                s += indent + rowOf(axis + 1, further, width - 1);
                if (i + 1 < n) s += between;
            }
        }
        return "[" + (s.size() > indent.size() ? s.substr(indent.size()) : "") + "]";
    }
};

double most(Number k) { return k == Number::F16 ? 1e3 : k == Number::F32 || k == Number::C64 ? 1e6 : 1e16; }  // from there on a number that stands alone is written with a power of ten
std::string pairText(const Pair& x, Number k) {  // (1+2j)
    const auto part = [&](double v, bool plus) {
        if (!std::isfinite(v)) return std::string(std::isnan(v) ? (plus ? "+nan" : "nan") : v < 0.0 ? "-inf" : plus ? "+inf" : "inf");
        std::string s = v == 0.0 || (std::fabs(v) < most(k) && std::fabs(v) >= 1e-4) ? plainly(v, k, 400, 0, plus) : withPower(v, k, 20, 0, 2, plus);
        if (const size_t dot = s.find('.'); dot + 1 == s.size() || s[dot + 1] == 'e') s.erase(dot, 1);
        return s;
    };
    return x.real() == 0.0 && !std::signbit(x.real()) ? part(x.imag(), false) + "j" : "(" + part(x.real(), false) + part(x.imag(), true) + "j)";
}

// ulab writes numbers as MicroPython does, and leaves out more.
std::string smallText(const Machine& m, const Array& a, size_t axis, long long at) {
    if (axis == a.shape.size()) {
        double x;
        take(a.kind, &(*a.all)[0] + at, 0, 1, &x);
        return a.kind == Number::Bool ? (x != 0.0 ? "True" : "False") : m.show(isWhole(a.kind) ? Value::of(static_cast<Big>(x)) : Value::of(x));
    }
    const bool        last = axis + 1 == a.shape.size();
    const long long   n    = a.shape[axis];
    std::string       s    = "[";
    const std::string gap  = last ? ", " : ",\n" + std::string(7 + axis, ' ');
    for (long long i = 0; i < n; ++i) {
        if (n > 10 && i == 3) s += "..." + gap, i = n - 3;
        s += smallText(m, a, axis + 1, at + i * a.steps[axis]) + (i + 1 < n ? gap : "");
    }
    return s + "]";
}

}  // namespace

std::string longText(const Array& a) {
    Pair x;
    return take(a.kind, a.at(), 0, 1, &x), pairText(x, Number::C128);
}
std::string scalarText(const Value& v, bool quoted) {
    std::string s;
    if (v.t == Value::tWhole) {
        if (v.kind == Number::Bool) return std::string(quoted ? "np." : "") + (v.i ? "True" : "False") + (quoted ? "_" : "");
        s = wholeText(v.kind, v.i);
    } else if (!std::isfinite(v.f)) {
        s = std::isnan(v.f) ? "nan" : v.f < 0.0 ? "-inf" : "inf";
    } else if (const double a = std::fabs(v.f); a == 0.0 || (a < most(v.kind) && a >= 1e-4)) {
        s = plainly(v.f, v.kind, 400, 1);
    } else {
        s = withPower(v.f, v.kind, 20, 0, 2);
        if (const size_t dot = s.find(".e"); dot != std::string::npos) s.erase(dot, 1);
    }
    return quoted ? std::string("np.") + nameOf(v.kind) + "(" + s + ")" : s;
}

std::string dtypeText(const Dtype& d, bool quoted) { return quoted ? std::string("dtype('") + nameOf(d.kind) + "')" : nameOf(d.kind); }

std::string arrayText(const Machine& m, const Value& v, bool quoted, const Writing* how) {
    const Array&   a = arrayOf(v);
    const Writing& w = how ? *how : m.writing;
    if (a.plain) {
        Pair x;
        return take(a.kind, a.at(), 0, 1, &x), pairText(x, a.kind);
    }
    if (m.single()) return "array(" + smallText(m, a, 0, a.from) + ", dtype=" + (a.kind == Number::Bool ? "bool" : nameOf(a.kind)) + ")";
    if (a.shape.empty() && (a.single || !quoted)) {
        if (isPair(a.kind)) {
            Pair x;
            take(a.kind, a.at(), 0, 1, &x);
            std::string s = pairText(x, a.kind);
            if (quoted && s[0] == '(') s = s.substr(1, s.size() - 2);
            return quoted ? std::string("np.") + nameOf(a.kind) + "(" + s + ")" : s;
        }
        if (isWhole(a.kind)) {
            Big x;
            return take(a.kind, a.at(), 0, 1, &x), scalarText(Value::of(a.kind, x), false);
        }
        double x;
        return take(a.kind, a.at(), 0, 1, &x), scalarText(Value::of(a.kind, x), false);
    }
    const long long count = a.count();
    std::string     s     = "[]";
    if (count > 0) {
        Writer t{a, w, quoted ? ", " : w.between, {}, 0, count > w.threshold ? static_cast<long long>(std::max(1, w.edge)) : 0};
        std::vector<long long> places;
        edges(a, 0, 0, t.edge, places);
        m.toil(places.size() * 32);
        const char* const at = a.at();
        if (isWhole(a.kind)) {
            size_t wide = a.kind == Number::Bool && !a.shape.empty() ? 5 : 0;
            for (long long p : places) {
                Big x;
                take(a.kind, at + p, 0, 1, &x);
                t.words.push_back(a.kind == Number::Bool ? (x ? "True" : "False") : wholeText(a.kind, x));
                wide = std::max(wide, t.words.back().size());
            }
            for (std::string& x : t.words) x.insert(0, wide - x.size(), ' ');
        } else {
            std::vector<double> real, other;
            for (long long p : places) {
                Pair x;
                take(a.kind, at + p, 0, 1, &x);
                real.push_back(x.real()), other.push_back(x.imag());
            }
            const Form r(real, a.kind, w, false);
            for (double x : real) t.words.push_back(r(x));
            if (isPair(a.kind)) {
                const Form i(other, a.kind, w, true);
                for (size_t k = 0; k < other.size(); ++k) {
                    std::string  x   = i(other[k]);
                    const size_t end = x.find_last_not_of(' ') + 1;
                    t.words[k] += x.insert(end, 1, 'j');
                }
            }
        }
        s = t.rowOf(0, quoted ? "       " : " ", quoted ? w.width - 1 : w.width);
    }
    if (!quoted) return s;
    std::string more;
    if (count == 0 && a.shape != Shape{0}) more = "shape=" + shapeText(a.shape);
    if ((a.kind != Number::I64 && a.kind != Number::F64 && a.kind != Number::Bool && a.kind != Number::C128) || count == 0) more += std::string(more.empty() ? "" : ", ") + "dtype=" + nameOf(a.kind);
    if (count > w.threshold && count > 0) more = "shape=" + shapeText(a.shape) + (more.empty() ? "" : ", ") + more;
    s = "array(" + s;
    if (more.empty()) return s + ")";
    s += ",", more += ")";
    const size_t line = s.size() - (s.rfind('\n') == std::string::npos ? 0 : s.rfind('\n') + 1);
    return s + (line + more.size() + 1 > static_cast<size_t>(w.width) ? "\n      " : " ") + more;
}

}  // namespace ckt
