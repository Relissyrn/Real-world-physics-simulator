// =============================================================================
//  circuit/numpy.cpp  -  the functions and methods of arrays
// =============================================================================
//  What goes over many numbers is here, under the names, with the arguments and by
//  the rules of numpy 2. What can be put together of that is written in Python, in
//  books_numpy.cpp. ulab, for MicroPython, hands out a part of the same functions.
// =============================================================================
#include "arrays.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <numeric>
#include <type_traits>

namespace ckt {

using Bits = unsigned long long;
constexpr double kHalfTurn = 3.14159265358979323846;

[[noreturn]] static void wrong(const char* cls, std::string text) { throw Trouble{cls, std::move(text)}; }

// ---- Arguments --------------------------------------------------------------------------------------------------------------------------
bool isGiven(const Value* v) { return v && !v->isNone(); }

const Value& neededIn(const Call& c, int i, const char* name) {
    const Value* const v = c.get(i, name);
    if (!v) wrong("TypeError", std::string("missing required argument '") + name + "' (pos " + std::to_string(i + 1) + ")");
    return *v;
}
Value arrayIn(Call& c, int i, const char* name) { return asArray(c.m, neededIn(c, i, name)); }
Number  kindIn(Call& c, int i, const char* name, Number otherwise) {
    const Value* const v = c.get(i, name);
    Number               k = otherwise;
    if (isGiven(v) && !kindIn(*v, k)) wrong("TypeError", "data type " + c.m.repr(*v) + " not understood. (The lab's arrays hold numbers: bool, int8 ... int64, uint8 ... uint64, float16, float32, float64, complex64, complex128)");
    return k;
}
long long wholeIn(const Machine& m, const Value& v) {
    if (v.whole()) return v.i;
    if (v.is(Sort::Array) && arrayOf(v).count() == 1 && isWhole(arrayOf(v).kind)) {
        Big x;
        return take(arrayOf(v).kind, arrayOf(v).at(), 0, 1, &x), x;
    }
    wrong("TypeError", std::string("'") + m.typeName(v) + "' object cannot be interpreted as an integer");
}
Shape shapeIn(Machine& m, const Value& v) {  // 3 or (2, 3)
    if (v.whole()) return {v.i};
    std::vector<Value> all;
    if (!m.iterate(v, all)) throw Raised{};
    Shape s;
    for (const Value& x : all) s.push_back(wholeIn(m, x));
    return s;
}
size_t axisIn(long long axis, size_t axes) {
    const long long n = static_cast<long long>(axes);
    if (axis < -n || axis >= n) wrong("numpy.exceptions.AxisError", "axis " + std::to_string(axis) + " is out of bounds for array of dimension " + std::to_string(n));
    return static_cast<size_t>(axis < 0 ? axis + n : axis);
}
std::vector<size_t> axesIn(Call& c, int i, const char* name, size_t axes) {  // None is all of them
    const Value* const  v = c.get(i, name);
    std::vector<size_t> r;
    if (!isGiven(v)) {
        r.resize(axes);
        std::iota(r.begin(), r.end(), size_t{0});
        return r;
    }
    for (long long k : shapeIn(c.m, *v)) {
        r.push_back(axisIn(k, axes));
        if (std::count(r.begin(), r.end(), r.back()) > 1) wrong("ValueError", "duplicate value in 'axis'");
    }
    return r;
}
// With out= the result goes into an array that is there already, with where= only a part of it.
Did finish(Call& c, const Value& r) {
    const Value *const out = c.get(99, "out"), *const where = c.get(99, "where");
    if (isGiven(out) && !out->is(Sort::Array)) wrong("TypeError", "return arrays must be of ArrayType");
    if (isGiven(where) && !(where->t == Value::tBool && where->i)) {
        const Value all  = asArray(c.m, r), into = isGiven(out) ? *out : newArray(c.m, arrayOf(all).kind, arrayOf(all).shape), look = asArray(c.m, *where);
        const Value mask = lookAt(c.m, arrayOf(look), arrayOf(into).shape, stepsFor(arrayOf(look), arrayOf(into).shape), arrayOf(look).from);
        const Value some = lookAt(c.m, arrayOf(all), arrayOf(into).shape, stepsFor(arrayOf(all), arrayOf(into).shape), arrayOf(all).from);
        arraySet(c.m, into, mask, arrayItem(c.m, some, mask));
        return c.give(into);
    }
    if (!isGiven(out)) return c.give(r.is(Sort::Array) && !arrayOf(r).single ? settled(c.m, r) : r);
    copyInto(c.m, arrayOf(*out), r);
    return c.give(*out);
}

namespace {

// ---- Functions of single numbers ------------------------------------------------------------------------------------------------------
constexpr double truth(bool b) { return b ? 1.0 : 0.0; }
constexpr struct One {
    const char* name;
    double (*f)(double);
    Pair (*p)(const Pair&);  // null: there is none for complex numbers
    Big (*w)(Big);           // null: whole numbers become numbers with a point first
    char gives;              // 'f': a number with a point, 's': one of the same kind, 'b': yes or no
} kOnes[] = {
    {"sqrt", [](double x) { return std::sqrt(x); }, [](const Pair& x) { return std::sqrt(x); }, nullptr, 'f'},
    {"cbrt", [](double x) { return std::cbrt(x); }, nullptr, nullptr, 'f'},
    {"exp", [](double x) { return std::exp(x); }, [](const Pair& x) { return std::exp(x); }, nullptr, 'f'},
    {"exp2", [](double x) { return std::exp2(x); }, nullptr, nullptr, 'f'},
    {"expm1", [](double x) { return std::expm1(x); }, nullptr, nullptr, 'f'},
    {"log", [](double x) { return std::log(x); }, [](const Pair& x) { return std::log(x); }, nullptr, 'f'},
    {"log2", [](double x) { return std::log2(x); }, nullptr, nullptr, 'f'},
    {"log10", [](double x) { return std::log10(x); }, [](const Pair& x) { return std::log10(x); }, nullptr, 'f'},
    {"log1p", [](double x) { return std::log1p(x); }, nullptr, nullptr, 'f'},
    {"sin", [](double x) { return std::sin(x); }, [](const Pair& x) { return std::sin(x); }, nullptr, 'f'},
    {"cos", [](double x) { return std::cos(x); }, [](const Pair& x) { return std::cos(x); }, nullptr, 'f'},
    {"tan", [](double x) { return std::tan(x); }, [](const Pair& x) { return std::tan(x); }, nullptr, 'f'},
    {"arcsin", [](double x) { return std::asin(x); }, nullptr, nullptr, 'f'},
    {"arccos", [](double x) { return std::acos(x); }, nullptr, nullptr, 'f'},
    {"arctan", [](double x) { return std::atan(x); }, nullptr, nullptr, 'f'},
    {"sinh", [](double x) { return std::sinh(x); }, [](const Pair& x) { return std::sinh(x); }, nullptr, 'f'},
    {"cosh", [](double x) { return std::cosh(x); }, [](const Pair& x) { return std::cosh(x); }, nullptr, 'f'},
    {"tanh", [](double x) { return std::tanh(x); }, [](const Pair& x) { return std::tanh(x); }, nullptr, 'f'},
    {"arcsinh", [](double x) { return std::asinh(x); }, nullptr, nullptr, 'f'},
    {"arccosh", [](double x) { return std::acosh(x); }, nullptr, nullptr, 'f'},
    {"arctanh", [](double x) { return std::atanh(x); }, nullptr, nullptr, 'f'},
    {"degrees", [](double x) { return x * (180.0 / kHalfTurn); }, nullptr, nullptr, 'f'},
    {"radians", [](double x) { return x * (kHalfTurn / 180.0); }, nullptr, nullptr, 'f'},
    {"rint", [](double x) { return std::nearbyint(x); }, nullptr, nullptr, 'f'},
    {"fabs", [](double x) { return std::fabs(x); }, nullptr, nullptr, 'f'},
    {"floor", [](double x) { return std::floor(x); }, nullptr, [](Big x) { return x; }, 's'},
    {"ceil", [](double x) { return std::ceil(x); }, nullptr, [](Big x) { return x; }, 's'},
    {"trunc", [](double x) { return std::trunc(x); }, nullptr, [](Big x) { return x; }, 's'},
    {"sign", [](double x) { return std::isnan(x) ? x : truth(x > 0.0) - truth(x < 0.0); }, nullptr, [](Big x) { return static_cast<Big>(x > 0) - static_cast<Big>(x < 0); }, 's'},
    {"square", [](double x) { return x * x; }, [](const Pair& x) { return Pair(x.real() * x.real() - x.imag() * x.imag(), 2.0 * x.real() * x.imag()); }, [](Big x) { return static_cast<Big>(static_cast<Bits>(x) * static_cast<Bits>(x)); }, 's'},
    {"reciprocal", [](double x) { return 1.0 / x; }, [](const Pair& x) { return 1.0 / x; }, [](Big x) { return x == 0 ? 0 : 1 / x; }, 's'},
    {"conjugate", [](double x) { return x; }, [](const Pair& x) { return std::conj(x); }, [](Big x) { return x; }, 's'},
    {"isnan", [](double x) { return truth(std::isnan(x)); }, [](const Pair& x) { return Pair(truth(std::isnan(x.real()) || std::isnan(x.imag()))); }, nullptr, 'b'},
    {"isinf", [](double x) { return truth(std::isinf(x)); }, [](const Pair& x) { return Pair(truth(std::isinf(x.real()) || std::isinf(x.imag()))); }, nullptr, 'b'},
    {"isfinite", [](double x) { return truth(std::isfinite(x)); }, [](const Pair& x) { return Pair(truth(std::isfinite(x.real()) && std::isfinite(x.imag()))); }, nullptr, 'b'},
    {"signbit", [](double x) { return truth(std::signbit(x)); }, nullptr, nullptr, 'b'},
    {"logical_not", [](double x) { return truth(x == 0.0); }, [](const Pair& x) { return Pair(truth(x == Pair(0.0))); }, nullptr, 'b'},
};
constexpr size_t kOneCount = sizeof(kOnes) / sizeof(kOnes[0]);
constexpr size_t one(const char* name) {  // its place in the table
    for (size_t i = 0; i < kOneCount; ++i) {
        const char *a = kOnes[i].name, *b = name;
        while (*a && *a == *b) ++a, ++b;
        if (*a == *b) return i;
    }
    return kOneCount;
}

Number broken(const Machine& m, Number k) { return !isWhole(k) ? k : m.single() ? Number::F32 : sizeOf(k) == 1 ? Number::F16 : sizeOf(k) == 2 ? Number::F32 : Number::F64; }

Value applied(Machine& m, const One& one, const Value& x) {
    const Array& a = arrayOf(x);
    if (isPair(a.kind) && !one.p) wrong("TypeError", std::string("ufunc '") + one.name + "' not supported for the input types, and the inputs could not be safely coerced to any supported types according to the casting rule ''safe''");
    const Number   k   = one.gives == 'b' ? Number::Bool : one.w && isWhole(a.kind) ? a.kind : broken(m, a.kind);
    const Value  out = newArray(m, k, a.shape);
    const Array& r   = arrayOf(out);
    m.reckon(static_cast<double>(a.count()) * (one.gives == 'f' ? 10.0 : 1.0));
    goOver<2>(a.shape, {a.steps, r.steps}, {a.at(), r.at()}, [&](const std::array<char*, 2>& at, const std::array<long long, 2>& step, size_t n) {
        const auto go = [&](auto like, auto f) {
            decltype(like) v[kBlock];
            take(a.kind, at[0], step[0], n, v);
            for (size_t i = 0; i < n; ++i) v[i] = f(v[i]);
            put(k, at[1], step[1], n, v);
        };
        if (isPair(a.kind)) go(Pair{}, one.p);
        else if (one.w && isWhole(a.kind)) go(Big{}, one.w);
        else go(double{}, one.f);
    });
    return out;
}
template <size_t I> Did oneOf(Call& c) { return finish(c, applied(c.m, kOnes[I], arrayIn(c, 0, "x"))); }

Did fAbs(Call& c) { return finish(c, turned(c.m, kMax, neededIn(c, 0, "x"))); }
Did fNegative(Call& c) { return finish(c, turned(c.m, kSub, neededIn(c, 0, "x"))); }
Did fPositive(Call& c) { return finish(c, turned(c.m, kAdd, neededIn(c, 0, "x"))); }
Did fInvert(Call& c) { return finish(c, turned(c.m, kXor, neededIn(c, 0, "x"))); }
Did fAround(Call& c) { return finish(c, roundArray(c.m, arrayIn(c, 0, "a"), static_cast<int>(std::clamp(c.whole(1, "decimals", 0), -300ll, 300ll)))); }

// The real or the imaginary part: the same bytes, looked at in another way.
Value partOf(Machine& m, const Value& x, bool imaginary) {
    const Array& a = arrayOf(x);
    if (!isPair(a.kind)) return imaginary ? newArray(m, a.kind, a.shape) : x;
    const Value r = lookAt(m, a, a.shape, a.steps, a.from + (imaginary ? sizeOf(a.kind) / 2 : 0));
    return arrayOf(r).kind = a.kind == Number::C64 ? Number::F32 : Number::F64, r;
}
template <bool Imaginary> Did fPart(Call& c) { return c.give(settled(c.m, partOf(c.m, arrayIn(c, 0, "val"), Imaginary))); }

// ---- Functions of two -------------------------------------------------------------------------------------------------------------------
template <int Op> Did twoOf(Call& c) {
    const Value &a = neededIn(c, 0, "x1"), &b = neededIn(c, 1, "x2");
    return finish(c, Op == kAt ? multiplied(c.m, a, b) : joinArrays(c.m, Op, a, b));
}
Did fDivmod(Call& c) { return c.give(c.m.list({joinArrays(c.m, kFloor, neededIn(c, 0, "x1"), neededIn(c, 1, "x2")), joinArrays(c.m, kMod, neededIn(c, 0, "x1"), neededIn(c, 1, "x2"))}, Sort::Tuple)); }

// Numbers along one axis, taken one place at a time: a[..., i, ...].
Value placeAlong(Machine& m, const Array& a, size_t axis, long long i) {
    Shape shape = a.shape, steps = a.steps;
    shape.erase(shape.begin() + static_cast<std::ptrdiff_t>(axis)), steps.erase(steps.begin() + static_cast<std::ptrdiff_t>(axis));
    return lookAt(m, a, std::move(shape), std::move(steps), a.from + i * a.steps[axis]);
}
size_t oneAxis(Call& c, int i, const char* name, size_t axes, long long otherwise) {
    const Value* const v = c.get(i, name);
    return axisIn(isGiven(v) ? wholeIn(c.m, *v) : otherwise, axes);
}

// ---- Sums, and what else is made of all numbers along some axes ----------------------------------------------------------------------
struct Groups {
    Shape stays, staySteps, along, alongSteps;
    Shape gives;          // the shape of the outcome
    bool  inner = false;  // the numbers that lie closest to each other are gone along
};
Groups groupsOf(const Array& a, const std::vector<size_t>& axes, bool keep) {
    Groups    g;
    long long least = std::numeric_limits<long long>::max();
    for (size_t k = 0; k < a.shape.size(); ++k) {
        const bool gone = std::find(axes.begin(), axes.end(), k) != axes.end();
        (gone ? g.along : g.stays).push_back(a.shape[k]), (gone ? g.alongSteps : g.staySteps).push_back(a.steps[k]);
        if (!gone || keep) g.gives.push_back(gone ? 1 : a.shape[k]);
        if (a.shape[k] > 1 && std::llabs(a.steps[k]) <= least) least = std::llabs(a.steps[k]), g.inner = gone;
    }
    return g;
}
// f(place, where its outcome goes) for each place of the axes that stay.
template <class F> void eachPlace(const Array& a, const Groups& g, const Array& out, F&& f) {
    goOver<2>(g.stays, {g.staySteps, stepsOf(g.stays, sizeOf(out.kind))}, {a.at(), out.at()}, [&](const std::array<char*, 2>& at, const std::array<long long, 2>& step, size_t n) {
        for (size_t i = 0; i < n; ++i) f(at[0] + step[0] * static_cast<long long>(i), at[1] + step[1] * static_cast<long long>(i));
    });
}
// f(place, step, how many): along some axes, in rows of those numbers that lie closest to each other.
template <class F> void inRows(const Shape& shape, const Shape& steps, const char* at, F&& f) {
    std::vector<size_t> order(shape.size());
    std::iota(order.begin(), order.end(), size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return std::llabs(steps[a]) > std::llabs(steps[b]); });
    Shape n, s;
    for (size_t k : order) {
        if (shape[k] == 0) return;
        if (shape[k] == 1) continue;
        if (!n.empty() && s.back() == steps[k] * shape[k]) n.back() *= shape[k], s.back() = steps[k];
        else n.push_back(shape[k]), s.push_back(steps[k]);
    }
    if (n.empty()) return f(at, 0ll, 1ll);
    const size_t last = n.size() - 1;
    Shape        i(n.size(), 0);
    for (;;) {
        f(at, s[last], n[last]);
        size_t k = last;
        for (; k > 0; --k) {
            at += s[k - 1];
            if (++i[k - 1] < n[k - 1]) break;
            at -= s[k - 1] * n[k - 1], i[k - 1] = 0;
        }
        if (k == 0) return;
    }
}
template <class T> T numberOf(const char* at) {
    T x;
    std::memcpy(&x, at, sizeof x);
    return x;
}
// As numpy adds up a row: in halves of halves, eight sums side by side. So the last digits are the same ones as there.
template <class T> T halves(const char* at, long long step, long long n) {
    constexpr bool      two   = !std::is_floating_point_v<T>;  // a complex number is two
    constexpr long long lanes = two ? 4 : 8, most = two ? 64 : 128;
    if (n < lanes) {
        T r = T(-0.0);
        for (long long i = 0; i < n; ++i) r += numberOf<T>(at + i * step);
        return r;
    }
    if (n <= most) {
        T r[8];
        for (long long k = 0; k < lanes; ++k) r[k] = numberOf<T>(at + k * step);
        long long i = lanes;
        for (; i < n - n % lanes; i += lanes)
            for (long long k = 0; k < lanes; ++k) r[k] += numberOf<T>(at + (i + k) * step);
        T sum = two ? (r[0] + r[1]) + (r[2] + r[3]) : ((r[0] + r[1]) + (r[2] + r[3])) + ((r[4] + r[5]) + (r[6] + r[7]));
        for (; i < n; ++i) sum += numberOf<T>(at + i * step);
        return sum;
    }
    const long long half = two ? (n - n % 8) / 2 : n / 2 - n / 2 % 8;
    return halves<T>(at, step, half) + halves<T>(at + half * step, step, n - half);
}
template <class T> void added(const Array& a, const Groups& g, const Array& out, bool times) {
    eachPlace(a, g, out, [&](const char* at, char* to) {
        T sum = times ? T(1) : T(0);
        inRows(g.along, g.alongSteps, at, [&](const char* p, long long step, long long n) {
            if constexpr (!std::is_same_v<T, Big>) {
                if (!times && g.inner) return void(sum += halves<T>(p, step, n));
                for (long long i = 0; i < n; ++i) times ? sum *= numberOf<T>(p + i * step) : sum += numberOf<T>(p + i * step);
            } else {
                for (long long i = 0; i < n; ++i) {
                    const Bits x = static_cast<Bits>(numberOf<Big>(p + i * step));
                    sum = static_cast<Big>(times ? static_cast<Bits>(sum) * x : static_cast<Bits>(sum) + x);
                }
            }
        });
        std::memcpy(to, &sum, sizeof sum);
    });
}
// A sum or a product; the kind in which it is worked out is also that of the result, but for numbers of 16 bits.
Value sumOf(Machine& m, const Value& x, const std::vector<size_t>& axes, bool keep, bool times, const Number* as = nullptr) {
    const Number   from  = arrayOf(x).kind;
    const Number   gives = as ? *as : m.single() ? (from == Number::Bool || !isWhole(from) ? Number::F32 : from) : !isWhole(from) ? from : from == Number::U8 || from == Number::U16 || from == Number::U32 || from == Number::U64 ? Number::U64 : Number::I64;
    const Number   in    = gives == Number::F16 ? Number::F32 : isWhole(gives) ? Number::I64 : gives;
    const Value  same  = from == in ? x : recast(m, arrayOf(x), in);
    const Array& a     = arrayOf(same);
    const Groups g     = groupsOf(a, axes, keep);
    const Value  out   = newArray(m, in, g.gives);
    m.reckon(static_cast<double>(a.count()));
    switch (in) {
        case Number::F32: added<float>(a, g, arrayOf(out), times); break;
        case Number::F64: added<double>(a, g, arrayOf(out), times); break;
        case Number::C64: added<std::complex<float>>(a, g, arrayOf(out), times); break;
        case Number::C128: added<Pair>(a, g, arrayOf(out), times); break;
        default: added<Big>(a, g, arrayOf(out), times);
    }
    return gives == in ? out : recast(m, arrayOf(out), gives);
}
template <bool Times> Did fSum(Call& c) {
    const Value a = arrayIn(c, 0, "a");
    const Number  k = kindIn(c, 2, "dtype", Number::Bool);
    Value       r = sumOf(c.m, a, axesIn(c, 1, "axis", arrayOf(a).shape.size()), c.yes(4, "keepdims", false), Times, isGiven(c.get(2, "dtype")) ? &k : nullptr);
    if (const Value* first = c.get(5, "initial"); isGiven(first)) r = joinArrays(c.m, Times ? kMul : kAdd, r, *first);
    return finish(c, r);
}
long long countAlong(const Array& a, const std::vector<size_t>& axes) {
    long long n = 1;
    for (size_t k : axes) n *= a.shape[k];
    return n;
}
Value meanOf(Machine& m, const Value& x, const std::vector<size_t>& axes, bool keep, const Number* as = nullptr) {
    const Number   from = arrayOf(x).kind, k = as ? *as : isWhole(from) ? (m.single() ? Number::F32 : Number::F64) : from, in = k == Number::F16 ? Number::F32 : k;
    const Value  sum  = sumOf(m, x, axes, keep, false, &in);
    const Value  mean = joinArrays(m, kDiv, sum, Value::of(static_cast<double>(countAlong(arrayOf(x), axes))));
    return k == in ? mean : recast(m, arrayOf(asArray(m, mean)), k);
}
Did fMean(Call& c) {
    const Value a = arrayIn(c, 0, "a");
    const Number  k = kindIn(c, 2, "dtype", Number::Bool);
    return finish(c, meanOf(c.m, a, axesIn(c, 1, "axis", arrayOf(a).shape.size()), c.yes(4, "keepdims", false), isGiven(c.get(2, "dtype")) ? &k : nullptr));
}
template <bool Root> Did fSpread(Call& c) {  // var and std
    Machine&                  m    = c.m;
    const Value               a    = arrayIn(c, 0, "a");
    const std::vector<size_t> axes = axesIn(c, 1, "axis", arrayOf(a).shape.size());
    Value                     x    = asArray(m, joinArrays(m, kSub, a, meanOf(m, a, axes, true)));
    if (isPair(arrayOf(x).kind)) x = asArray(m, turned(m, kMax, x));
    x = asArray(m, joinArrays(m, kMul, x, x));
    const double n = static_cast<double>(countAlong(arrayOf(x), axes)) - c.num(4, "ddof", 0.0);
    const Value  v = joinArrays(m, kDiv, sumOf(m, x, axes, c.yes(5, "keepdims", false), false), Value::of(std::max(0.0, n)));
    return finish(c, Root ? applied(m, kOnes[one("sqrt")], asArray(m, v)) : v);
}

template <class T> bool above(T a, T b, bool plus) {
    if constexpr (std::is_same_v<T, Big>)
        if (plus) return static_cast<Bits>(a) > static_cast<Bits>(b);
    return a > b;
}
template <class T> bool isNone(T x) {
    if constexpr (std::is_same_v<T, double>) return std::isnan(x);
    else return false;
}
// The largest number (or the smallest) along some axes, or where it is.
template <class T> void furthest(const Array& a, const Groups& g, const Array& out, bool least, bool where, bool skip) {
    const bool plus = a.kind == Number::U64;
    eachPlace(a, g, out, [&](char* at, char* to) {
        T         best{};
        long long place = 0, i = 0;
        bool      any = false;
        goOver<1>(g.along, {g.alongSteps}, {at}, [&](const std::array<char*, 1>& p, const std::array<long long, 1>& step, size_t n) {
            T x[kBlock];
            take(a.kind, p[0], step[0], n, x);
            for (size_t j = 0; j < n; ++j, ++i)
                if (!any || (!isNone(best) && (isNone(x[j]) ? !skip : least ? above(best, x[j], plus) : above(x[j], best, plus))) || (skip && isNone(best))) best = x[j], place = i, any = true;
        });
        if (where) std::memcpy(to, &place, sizeof place);
        else put(out.kind, to, 0, 1, &best);
    });
}
Value furthestOf(Machine& m, const Value& x, const std::vector<size_t>& axes, bool keep, bool least, bool where, bool skip = false) {
    const Array& a = arrayOf(x);
    if (isPair(a.kind)) wrong("TypeError", "complex numbers have no order: take their abs() or their real parts");
    if (countAlong(a, axes) == 0) wrong("ValueError", where ? std::string("attempt to get ") + (least ? "argmin" : "argmax") + " of an empty sequence" : std::string("zero-size array to reduction operation ") + (least ? "minimum" : "maximum") + " which has no identity");
    const Groups g   = groupsOf(a, axes, keep);
    const Value  out = newArray(m, where ? Number::I64 : a.kind, g.gives);
    m.reckon(static_cast<double>(a.count()));
    if (isWhole(a.kind)) furthest<Big>(a, g, arrayOf(out), least, where, skip);
    else furthest<double>(a, g, arrayOf(out), least, where, skip);
    return out;
}
template <bool Least> Did fMost(Call& c) {
    Value a = arrayIn(c, 0, "a");
    if (const Value* first = c.get(4, "initial"); isGiven(first)) {
        const std::vector<size_t> axes = axesIn(c, 1, "axis", arrayOf(a).shape.size());
        if (countAlong(arrayOf(a), axes) == 0) {
            const Value r = newArray(c.m, arrayOf(a).kind, groupsOf(arrayOf(a), axes, c.yes(3, "keepdims", false)).gives);
            return copyInto(c.m, arrayOf(r), *first), finish(c, r);
        }
        return finish(c, joinArrays(c.m, Least ? kMin : kMax, furthestOf(c.m, a, axes, c.yes(3, "keepdims", false), Least, false), *first));
    }
    return finish(c, furthestOf(c.m, a, axesIn(c, 1, "axis", arrayOf(a).shape.size()), c.yes(3, "keepdims", false), Least, false));
}
template <bool Least> Did fWhere(Call& c) {  // argmax, argmin
    const Value a = arrayIn(c, 0, "a");
    return finish(c, furthestOf(c.m, a, axesIn(c, 1, "axis", arrayOf(a).shape.size()), c.yes(3, "keepdims", false), Least, true));
}
// How many are not 0; all: whether each of them is; any: whether one is.
enum { cCount, cAll, cAny };
template <int What> Did fCount(Call& c) {
    const Value  x   = arrayIn(c, 0, "a");
    const Array& a   = arrayOf(x);
    const int    at  = What == cCount ? 2 : 3;
    const Groups g   = groupsOf(a, axesIn(c, 1, "axis", a.shape.size()), c.yes(at, "keepdims", false));
    const Value  out = newArray(c.m, What == cCount ? Number::I64 : Number::Bool, g.gives);
    c.m.reckon(static_cast<double>(a.count()));
    eachPlace(a, g, arrayOf(out), [&](char* from, char* to) {
        long long n = 0, all = 0;
        goOver<1>(g.along, {g.alongSteps}, {from}, [&](const std::array<char*, 1>& p, const std::array<long long, 1>& step, size_t k) {
            Pair v[kBlock];
            take(a.kind, p[0], step[0], k, v);
            for (size_t i = 0; i < k; ++i) n += v[i] != Pair(0.0);
            all += static_cast<long long>(k);
        });
        const Big r = What == cCount ? n : What == cAll ? Big{n == all} : Big{n > 0};
        put(arrayOf(out).kind, to, 0, 1, &r);
    });
    return finish(c, out);
}
template <class T> void goOnAdding(const Array& a, size_t axis, const Array& out, bool times) {
    Shape rest = a.shape, from = a.steps, to = out.steps;
    rest.erase(rest.begin() + static_cast<std::ptrdiff_t>(axis)), from.erase(from.begin() + static_cast<std::ptrdiff_t>(axis)), to.erase(to.begin() + static_cast<std::ptrdiff_t>(axis));
    goOver<2>(rest, {from, to}, {a.at(), out.at()}, [&](const std::array<char*, 2>& at, const std::array<long long, 2>& step, size_t n) {
        for (size_t i = 0; i < n; ++i) {
            const char* p = at[0] + step[0] * static_cast<long long>(i);
            char*       q = at[1] + step[1] * static_cast<long long>(i);
            T           sum = times ? T(1) : T(0);
            for (long long k = 0; k < a.shape[axis]; ++k, p += a.steps[axis], q += out.steps[axis]) {
                if constexpr (std::is_same_v<T, Big>) {
                    const Bits x = static_cast<Bits>(numberOf<Big>(p));
                    sum = static_cast<Big>(times ? static_cast<Bits>(sum) * x : static_cast<Bits>(sum) + x);
                } else {
                    times ? sum *= numberOf<T>(p) : sum += numberOf<T>(p);
                }
                std::memcpy(q, &sum, sizeof sum);
            }
        }
    });
}
template <bool Times> Did fCumulative(Call& c) {
    Machine&           m    = c.m;
    Value              x    = arrayIn(c, 0, "a");
    const Value* const axis = c.get(1, "axis");
    if (!isGiven(axis)) x = reshaped(m, x, {-1});
    const size_t along = isGiven(axis) ? axisIn(wholeIn(m, *axis), arrayOf(x).shape.size()) : 0;
    const Number   from  = arrayOf(x).kind, k = kindIn(c, 2, "dtype", m.single() ? Number::F32 : !isWhole(from) ? from : from == Number::U8 || (from >= Number::U16 && (from == Number::U16 || from == Number::U32 || from == Number::U64)) ? Number::U64 : Number::I64);
    const Number   in    = k == Number::F16 ? Number::F32 : isWhole(k) ? Number::I64 : k;
    const Value  same  = from == in ? x : recast(m, arrayOf(x), in), out = newArray(m, in, arrayOf(x).shape);
    m.toil(arrayOf(out).all->size());
    const auto go = [&](auto like) { goOnAdding<decltype(like)>(arrayOf(same), along, arrayOf(out), Times); };
    if (arrayOf(x).count() > 0) switch (in) {
            case Number::F32: go(float{}); break;
            case Number::F64: go(double{}); break;
            case Number::C64: go(std::complex<float>{}); break;
            case Number::C128: go(Pair{}); break;
            default: go(Big{});
        }
    return finish(c, k == in ? out : recast(m, arrayOf(out), k));
}

// np.maximum.reduce and the like: from place to place along an axis; all: every step of it is given.
Value reduced(Machine& m, int op, const Value& x, size_t axis, bool all) {
    const Array& a = arrayOf(x);
    if (op == kAdd && !all) return sumOf(m, x, {axis}, false, false);
    const long long n = a.shape[axis];
    if (n == 0) wrong("ValueError", "zero-size array to reduction operation which has no identity");
    Value              r = asArray(m, joinArrays(m, op, placeAlong(m, a, axis, 0), placeAlong(m, a, axis, 0)));  // (its kind)
    const Number         k = op == kAdd || op == kMul || op == kSub ? (isWhole(a.kind) && !m.single() ? Number::I64 : a.kind) : arrayOf(r).kind;
    std::vector<Value> steps;
    r = recast(m, arrayOf(placeAlong(m, a, axis, 0)), k);
    if (all) steps.push_back(r);
    for (long long i = 1; i < n; ++i) {
        r = asArray(m, joinArrays(m, op, r, placeAlong(m, a, axis, i)));
        if (all) steps.push_back(r);
    }
    if (!all) return r;
    const Value  out = newArray(m, arrayOf(r).kind, a.shape);
    for (long long i = 0; i < n; ++i) copyInto(m, arrayOf(placeAlong(m, arrayOf(out), axis, i)), steps[static_cast<size_t>(i)]);
    return out;
}
template <int Op> Did fReduce(Call& c) {
    Value              x    = arrayIn(c, 0, "array");
    const Value* const axis = c.get(1, "axis");
    if (axis && axis->isNone()) x = reshaped(c.m, x, {-1});
    const Value r = reduced(c.m, Op, x, isGiven(axis) ? axisIn(wholeIn(c.m, *axis), arrayOf(x).shape.size()) : 0, false);
    if (!c.yes(4, "keepdims", false)) return finish(c, r);
    Shape s = arrayOf(x).shape;
    s[isGiven(axis) ? axisIn(wholeIn(c.m, *axis), s.size()) : 0] = 1;
    return finish(c, reshaped(c.m, asArray(c.m, r), s));
}
template <int Op> Did fAccumulate(Call& c) {
    const Value x = arrayIn(c, 0, "array");
    return finish(c, reduced(c.m, Op, x, oneAxis(c, 1, "axis", arrayOf(x).shape.size(), 0), true));
}
template <int Op> Did fOuter(Call& c) {
    const Value a = arrayIn(c, 0, "A"), b = arrayIn(c, 1, "B");
    Shape       s = arrayOf(a).shape;
    s.insert(s.end(), arrayOf(b).shape.size(), 1);
    return finish(c, joinArrays(c.m, Op, reshaped(c.m, a, s), b));
}
template <int Op> Did fAtPlaces(Call& c) {  // np.add.at(a, places, b): the same place may come several times
    Machine&     m = c.m;
    const Value &a = neededIn(c, 0, "a"), &at = neededIn(c, 1, "indices");
    if (!a.is(Sort::Array)) wrong("TypeError", "first operand must be array");
    const Value places = asArray(m, at);
    if (arrayOf(places).kind == Number::Bool || arrayOf(places).shape.size() != 1) {
        arraySet(m, a, at, joinArrays(m, Op, arrayItem(m, a, at), neededIn(c, 2, "b")));
        return c.nothing();
    }
    const Value&    b = neededIn(c, 2, "b");
    const Value     with = asArray(m, b);
    const long long n = arrayOf(places).shape[0];
    const bool      each = arrayOf(with).shape.size() == arrayOf(a).shape.size() && !arrayOf(with).shape.empty() && arrayOf(with).shape[0] == n;
    for (long long i = 0; i < n; ++i) {
        const Value where = arrayItem(m, places, Value::of(i));
        arraySet(m, a, where, joinArrays(m, Op, arrayItem(m, a, where), each ? arrayItem(m, with, Value::of(i)) : b));
    }
    return c.nothing();
}
const struct {
    const char* name;
    int         op;
    NativeFn    fn, reduce, accumulate, outer, at;
} kTwos[] = {
    {"add", kAdd, twoOf<kAdd>, fReduce<kAdd>, fCumulative<false>, fOuter<kAdd>, fAtPlaces<kAdd>},
    {"subtract", kSub, twoOf<kSub>, fReduce<kSub>, fAccumulate<kSub>, fOuter<kSub>, fAtPlaces<kSub>},
    {"multiply", kMul, twoOf<kMul>, fReduce<kMul>, fAccumulate<kMul>, fOuter<kMul>, fAtPlaces<kMul>},
    {"divide", kDiv, twoOf<kDiv>, fReduce<kDiv>, fAccumulate<kDiv>, fOuter<kDiv>, fAtPlaces<kDiv>},
    {"floor_divide", kFloor, twoOf<kFloor>, fReduce<kFloor>, fAccumulate<kFloor>, fOuter<kFloor>, fAtPlaces<kFloor>},
    {"remainder", kMod, twoOf<kMod>, fReduce<kMod>, fAccumulate<kMod>, fOuter<kMod>, fAtPlaces<kMod>},
    {"fmod", kFMod, twoOf<kFMod>, fReduce<kFMod>, fAccumulate<kFMod>, fOuter<kFMod>, fAtPlaces<kFMod>},
    {"power", kPow, twoOf<kPow>, fReduce<kPow>, fAccumulate<kPow>, fOuter<kPow>, fAtPlaces<kPow>},
    {"maximum", kMax, twoOf<kMax>, fReduce<kMax>, fAccumulate<kMax>, fOuter<kMax>, fAtPlaces<kMax>},
    {"minimum", kMin, twoOf<kMin>, fReduce<kMin>, fAccumulate<kMin>, fOuter<kMin>, fAtPlaces<kMin>},
    {"fmax", kFMax, twoOf<kFMax>, fReduce<kFMax>, fAccumulate<kFMax>, fOuter<kFMax>, fAtPlaces<kFMax>},
    {"fmin", kFMin, twoOf<kFMin>, fReduce<kFMin>, fAccumulate<kFMin>, fOuter<kFMin>, fAtPlaces<kFMin>},
    {"arctan2", kAtan2, twoOf<kAtan2>, nullptr, nullptr, fOuter<kAtan2>, nullptr},
    {"hypot", kHypot, twoOf<kHypot>, fReduce<kHypot>, nullptr, fOuter<kHypot>, nullptr},
    {"copysign", kCopySign, twoOf<kCopySign>, nullptr, nullptr, fOuter<kCopySign>, nullptr},
    {"logaddexp", kLogAddExp, twoOf<kLogAddExp>, fReduce<kLogAddExp>, fAccumulate<kLogAddExp>, fOuter<kLogAddExp>, nullptr},
    {"heaviside", kHeaviside, twoOf<kHeaviside>, nullptr, nullptr, fOuter<kHeaviside>, nullptr},
    {"bitwise_and", kAnd, twoOf<kAnd>, fReduce<kAnd>, fAccumulate<kAnd>, fOuter<kAnd>, fAtPlaces<kAnd>},
    {"bitwise_or", kOr, twoOf<kOr>, fReduce<kOr>, fAccumulate<kOr>, fOuter<kOr>, fAtPlaces<kOr>},
    {"bitwise_xor", kXor, twoOf<kXor>, fReduce<kXor>, fAccumulate<kXor>, fOuter<kXor>, fAtPlaces<kXor>},
    {"left_shift", kShl, twoOf<kShl>, nullptr, nullptr, fOuter<kShl>, nullptr},
    {"right_shift", kShr, twoOf<kShr>, nullptr, nullptr, fOuter<kShr>, nullptr},
    {"logical_and", kBoth, twoOf<kBoth>, fReduce<kBoth>, fAccumulate<kBoth>, fOuter<kBoth>, nullptr},
    {"logical_or", kEither, twoOf<kEither>, fReduce<kEither>, fAccumulate<kEither>, fOuter<kEither>, nullptr},
    {"logical_xor", kOneOf, twoOf<kOneOf>, fReduce<kOneOf>, nullptr, fOuter<kOneOf>, nullptr},
    {"less", kLess, twoOf<kLess>, nullptr, nullptr, fOuter<kLess>, nullptr},
    {"less_equal", kLessEqual, twoOf<kLessEqual>, nullptr, nullptr, fOuter<kLessEqual>, nullptr},
    {"greater", kGreater, twoOf<kGreater>, nullptr, nullptr, fOuter<kGreater>, nullptr},
    {"greater_equal", kGreaterEqual, twoOf<kGreaterEqual>, nullptr, nullptr, fOuter<kGreaterEqual>, nullptr},
    {"equal", kEqual, twoOf<kEqual>, nullptr, nullptr, fOuter<kEqual>, nullptr},
    {"not_equal", kNotEqual, twoOf<kNotEqual>, nullptr, nullptr, fOuter<kNotEqual>, nullptr},
    {"matmul", kAt, twoOf<kAt>, nullptr, nullptr, nullptr, nullptr},
};

// ---- Making arrays ------------------------------------------------------------------------------------------------------------------------
Did fArray(Call& c) {  // array(object, dtype=None, copy=True, ndmin=0)
    const Value& of = neededIn(c, 0, "object");
    const Number   k  = kindIn(c, 1, "dtype", Number::Bool);
    const bool   as = isGiven(c.get(1, "dtype"));
    Value        r  = asArray(c.m, of, as ? &k : nullptr);
    if (((of.is(Sort::Array) && r.o == of.o) || !arrayOf(r).open) && c.yes(99, "copy", true)) r = recast(c.m, arrayOf(r), arrayOf(r).kind);
    if (of.is(Sort::Bytes) && !c.m.single()) wrong("ValueError", "np.array() of bytes would be a text; np.frombuffer(b, dtype=np.uint8) gives their numbers");
    if (const long long least = c.whole(99, "ndmin", 0); static_cast<long long>(arrayOf(r).shape.size()) < least) {
        Shape s = arrayOf(r).shape;
        s.insert(s.begin(), static_cast<size_t>(least) - s.size(), 1);
        r = reshaped(c.m, r, s);
    }
    return c.give(r);
}
Did fAsArray(Call& c) {
    const Number k = kindIn(c, 1, "dtype", Number::Bool);
    return c.give(asArray(c.m, neededIn(c, 0, "a"), isGiven(c.get(1, "dtype")) ? &k : nullptr));
}
Did fDense(Call& c) { return c.give(densely(c.m, arrayIn(c, 0, "a"))); }  // ascontiguousarray
Did fCopy(Call& c) {
    const Value a = arrayIn(c, 0, "a");
    return c.give(recast(c.m, arrayOf(a), arrayOf(a).kind));
}
Value filled(Machine& m, Number k, const Shape& s, const Value& with) {
    const Value r = newArray(m, k, s);
    return copyInto(m, arrayOf(r), with), r;
}
template <int With> Did fFilled(Call& c) {  // zeros, ones, empty
    const Shape s = shapeIn(c.m, neededIn(c, 0, "shape"));
    const Number  k = kindIn(c, 1, "dtype", usual(c.m, false));
    return c.give(With ? filled(c.m, k, s, Value::of(1)) : newArray(c.m, k, s));
}
template <int With> Did fLike(Call& c) {
    const Value a = arrayIn(c, 0, "a");
    const Number  k = kindIn(c, 1, "dtype", arrayOf(a).kind);
    const Value* const other = c.get(4, "shape");
    const Shape s = isGiven(other) ? shapeIn(c.m, *other) : arrayOf(a).shape;
    return c.give(With ? filled(c.m, k, s, Value::of(1)) : newArray(c.m, k, s));
}
Did fFull(Call& c) {
    const Shape  s    = shapeIn(c.m, neededIn(c, 0, "shape"));
    const Value& with = neededIn(c, 1, "fill_value");
    return c.give(filled(c.m, kindIn(c, 2, "dtype", arrayOf(asArray(c.m, with)).kind), s, with));
}
Did fFullLike(Call& c) {
    const Value a = arrayIn(c, 0, "a");
    return c.give(filled(c.m, kindIn(c, 2, "dtype", arrayOf(a).kind), arrayOf(a).shape, neededIn(c, 1, "fill_value")));
}
Did fArange(Call& c) {  // arange(stop), arange(start, stop, step)
    Machine&    m = c.m;
    const Value *first = c.get(0, "start"), *second = c.get(1, "stop"), *by = c.get(2, "step");
    if (!second && !first) wrong("TypeError", "arange() requires stop to be specified.");
    const Value one = Value::of(1), none = Value::of(0), from = isGiven(second) ? (isGiven(first) ? *first : none) : none, to = isGiven(second) ? *second : *first, step = isGiven(by) ? *by : one;
    for (const Value* v : {&from, &to, &step})
        if (!v->number()) wrong("TypeError", std::string("arange() needs numbers, not '") + m.typeName(*v) + "'");
    const bool whole = from.whole() && to.whole() && step.whole();
    const bool few   = std::max({std::fabs(from.real()), std::fabs(to.real()), std::fabs(step.real())}) <= 32768.0;
    const Number kinds = whole ? (m.single() && few ? Number::I16 : usual(m, true)) : from.t == Value::tReal && to.t != Value::tFloat && step.t != Value::tFloat ? from.kind : usual(m, false);
    const Number k     = kindIn(c, 3, "dtype", kinds);
    if (step.real() == 0.0) wrong("ZeroDivisionError", "division by zero");
    const double many = std::ceil((to.real() - from.real()) / step.real());
    if (!(many < 1e12)) wrong("ValueError", "Maximum allowed size exceeded");
    const long long n = std::max(0ll, static_cast<long long>(many));
    const Value     r = newArray(m, k, {n});
    // (numpy takes the difference of the first two: so 0, 0.1, 0.2, 0.30000000000000004)
    const double second2 = isWhole(k) ? std::trunc(from.real() + step.real()) - std::trunc(from.real()) : (from.real() + step.real()) - from.real();
    for (long long i = 0; i < n; i += static_cast<long long>(kBlock)) {
        const size_t some = static_cast<size_t>(std::min(static_cast<long long>(kBlock), n - i));
        char* const  at   = arrayOf(r).at() + i * sizeOf(k);
        if (whole) {
            Big x[kBlock];
            for (size_t j = 0; j < some; ++j) x[j] = from.i + (i + static_cast<long long>(j)) * step.i;
            put(k, at, sizeOf(k), some, x);
        } else {
            double x[kBlock];
            for (size_t j = 0; j < some; ++j) {
                const double at2 = static_cast<double>(i + static_cast<long long>(j));
                x[j] = at2 == 0.0 ? from.real() : at2 == 1.0 ? from.real() + step.real() : from.real() + at2 * second2;
            }
            put(k, at, sizeOf(k), some, x);
        }
    }
    return c.give(r);
}
Did fLinspace(Call& c) {  // linspace(start, stop, num=50, endpoint=True, retstep=False, dtype=None)
    Machine&     m = c.m;
    const Value  a = arrayIn(c, 0, "start"), b = arrayIn(c, 1, "stop");
    const long long n = c.whole(2, "num", 50);
    if (n < 0) wrong("ValueError", "Number of samples, " + std::to_string(n) + ", must be non-negative.");
    const bool  ends = c.yes(3, "endpoint", true);
    const Number  k = kindIn(c, 5, "dtype", usual(m, false)), wide = m.single() ? Number::F32 : Number::F64;
    Shape       s(arrayOf(joinArrays(m, kSub, a, b).is(Sort::Array) ? joinArrays(m, kSub, a, b) : a).shape.size() + 1, 1);
    s[0]             = n;
    const Value  way = joinArrays(m, kSub, joinArrays(m, kMul, b, Value::of(1.0)), joinArrays(m, kMul, a, Value::of(1.0)));
    const double div = static_cast<double>(ends ? n - 1 : n);
    const Value  by  = div > 0.0 ? joinArrays(m, kDiv, way, Value::of(div)) : Value::of(std::nan(""));
    const Value  i   = newArray(m, wide, s);
    std::vector<double> x(static_cast<size_t>(n));
    std::iota(x.begin(), x.end(), 0.0);
    put(wide, arrayOf(i).at(), sizeOf(wide), x.size(), x.data());
    Value y = asArray(m, joinArrays(m, kAdd, joinArrays(m, kMul, i, div > 0.0 ? by : way), a));
    if (ends && n > 1) copyInto(m, arrayOf(placeAlong(m, arrayOf(y), 0, n - 1)), b);
    if (isWhole(k) && k != Number::Bool) y = applied(m, kOnes[one("floor")], y);  // (rounded down, not towards 0)
    if (arrayOf(y).kind != k) y = recast(m, arrayOf(y), k);
    return c.give(c.yes(4, "retstep", false) ? m.list({y, by}, Sort::Tuple) : y);
}
Did fEye(Call& c) {  // eye(N, M=None, k=0, dtype=float)
    const long long    n = wholeIn(c.m, neededIn(c, 0, "N")), off = c.whole(2, "k", 0);
    const Value* const other = c.get(1, "M");
    const long long    many  = isGiven(other) ? wholeIn(c.m, *other) : n;
    const Number         k     = kindIn(c, 3, "dtype", usual(c.m, false));
    const Value        r     = newArray(c.m, k, {n, many});
    const Big          one   = 1;
    for (long long i = std::max(0ll, -off); i < n && i + off < many; ++i) put(k, arrayOf(r).at() + (i * many + i + off) * sizeOf(k), 0, 1, &one);
    return c.give(r);
}
Did fFromBuffer(Call& c) {  // frombuffer(buffer, dtype=float, count=-1, offset=0): the same bytes
    const Value& of = neededIn(c, 0, "buffer");
    const Number   k  = kindIn(c, 1, "dtype", usual(c.m, false));
    if (of.is(Sort::Array)) wrong("TypeError", "it is an array already: take a.view(dtype)");
    if (!of.is(Sort::Bytes)) wrong("TypeError", std::string("a bytes-like object is required, not '") + c.m.typeName(of) + "'");
    const Bytes&    b    = *static_cast<Bytes*>(of.o);
    const long long size = sizeOf(k), from = c.whole(3, "offset", 0), all = static_cast<long long>(b.size());
    long long       n    = c.whole(2, "count", -1);
    if (from < 0 || from > all) wrong("ValueError", "offset must be non-negative and no greater than buffer length (" + std::to_string(all) + ")");
    if (n < 0 && (all - from) % size != 0) wrong("ValueError", "buffer size must be a multiple of element size");
    if (n < 0) n = (all - from) / size;
    if (n * size > all - from) wrong("ValueError", "buffer is smaller than requested size");
    Array* const a = c.m.make<Array>(k, Shape{n});
    a->steps = {size}, a->all = b.all, a->from = static_cast<long long>(b.from) + from, a->open = b.open;
    return c.give(Value::of(static_cast<Object*>(a)));
}

// ---- Shapes -------------------------------------------------------------------------------------------------------------------------------
Value rolledAxes(Machine& m, const Value& x, const std::vector<size_t>& order) {
    const Array& a = arrayOf(x);
    Shape        shape, steps;
    for (size_t k : order) shape.push_back(a.shape[k]), steps.push_back(a.steps[k]);
    return lookAt(m, a, std::move(shape), std::move(steps), a.from);
}
Value turnedRound(Machine& m, const Value& x) {
    std::vector<size_t> order(arrayOf(x).shape.size());
    std::iota(order.rbegin(), order.rend(), size_t{0});
    return rolledAxes(m, x, order);
}
// order='F': the first axis is the one that runs quickest.
bool otherWay(Call& c, int i) {
    const Value* const v = c.get(i, "order");
    return isGiven(v) && v->is(Sort::Str) && static_cast<Str*>(v->o)->s == "F";
}
Value intoShape(Call& c, const Value& a, Shape s, bool back) {
    if (!back) return reshaped(c.m, a, std::move(s));
    std::reverse(s.begin(), s.end());
    return turnedRound(c.m, reshaped(c.m, turnedRound(c.m, a), std::move(s)));
}
Did fReshape(Call& c) { return c.give(intoShape(c, arrayIn(c, 0, "a"), shapeIn(c.m, neededIn(c, 1, "shape")), otherWay(c, 2))); }
Did fRavel(Call& c) { return c.give(intoShape(c, arrayIn(c, 0, "a"), {-1}, otherWay(c, 1))); }
Did fTranspose(Call& c) {
    const Value        a = arrayIn(c, 0, "a");
    const Value* const v = c.get(1, "axes");
    if (!isGiven(v)) return c.give(turnedRound(c.m, a));
    const std::vector<size_t> order = axesIn(c, 1, "axes", arrayOf(a).shape.size());
    if (order.size() != arrayOf(a).shape.size()) wrong("ValueError", "axes don't match array");
    return c.give(rolledAxes(c.m, a, order));
}
Did fSwapaxes(Call& c) {
    const Value         a = arrayIn(c, 0, "a");
    const size_t        n = arrayOf(a).shape.size();
    std::vector<size_t> order(n);
    std::iota(order.begin(), order.end(), size_t{0});
    std::swap(order[oneAxis(c, 1, "axis1", n, 0)], order[oneAxis(c, 2, "axis2", n, 0)]);
    return c.give(rolledAxes(c.m, a, order));
}
Did fMoveaxis(Call& c) {
    const Value               a = arrayIn(c, 0, "a");
    const size_t              n = arrayOf(a).shape.size();
    const std::vector<size_t> from = axesIn(c, 1, "source", n), to = axesIn(c, 2, "destination", n);
    if (from.size() != to.size()) wrong("ValueError", "`source` and `destination` arguments must have the same number of elements");
    std::vector<size_t> order;
    for (size_t k = 0; k < n; ++k)
        if (std::find(from.begin(), from.end(), k) == from.end()) order.push_back(k);
    std::vector<std::pair<size_t, size_t>> put2;
    for (size_t k = 0; k < to.size(); ++k) put2.emplace_back(to[k], from[k]);
    std::sort(put2.begin(), put2.end());
    for (const auto& [at, axis] : put2) order.insert(order.begin() + static_cast<std::ptrdiff_t>(at), axis);
    return c.give(rolledAxes(c.m, a, order));
}
Did fExpandDims(Call& c) {
    const Value  x = arrayIn(c, 0, "a");
    const Array& a = arrayOf(x);
    const Shape  axes = shapeIn(c.m, neededIn(c, 1, "axis"));
    const size_t n = a.shape.size() + axes.size();
    std::vector<char> made(n, 0);
    for (long long k : axes) made[axisIn(k, n)] = 1;
    Shape  shape, steps;
    size_t from = 0;
    for (size_t k = 0; k < n; ++k)
        if (made[k]) shape.push_back(1), steps.push_back(0);
        else if (from < a.shape.size()) shape.push_back(a.shape[from]), steps.push_back(a.steps[from++]);
    if (from != a.shape.size()) wrong("ValueError", "repeated axis");
    return c.give(lookAt(c.m, a, std::move(shape), std::move(steps), a.from));
}
Did fSqueeze(Call& c) {
    const Value               x = arrayIn(c, 0, "a");
    const Array&              a = arrayOf(x);
    const bool                some = isGiven(c.get(1, "axis"));
    const std::vector<size_t> axes = axesIn(c, 1, "axis", a.shape.size());
    Shape                     shape, steps;
    for (size_t k = 0; k < a.shape.size(); ++k) {
        const bool goes = std::find(axes.begin(), axes.end(), k) != axes.end();
        if (some && goes && a.shape[k] != 1) wrong("ValueError", "cannot select an axis to squeeze out which has size not equal to one");
        if (!goes || a.shape[k] != 1) shape.push_back(a.shape[k]), steps.push_back(a.steps[k]);
    }
    return c.give(lookAt(c.m, a, std::move(shape), std::move(steps), a.from));
}
Did fFlip(Call& c) {
    const Value  x = arrayIn(c, 0, "m");
    const Array& a = arrayOf(x);
    Shape        steps = a.steps;
    long long    from = a.from;
    for (size_t k : axesIn(c, 1, "axis", a.shape.size())) from += a.steps[k] * std::max(0ll, a.shape[k] - 1), steps[k] = -steps[k];
    return c.give(lookAt(c.m, a, a.shape, std::move(steps), from));
}
Did fBroadcastTo(Call& c) {
    const Value  x = arrayIn(c, 0, "array");
    const Shape  s = shapeIn(c.m, neededIn(c, 1, "shape"));
    const Array& a = arrayOf(x);
    bool         fits = a.shape.size() <= s.size();
    for (size_t k = 0; k < a.shape.size() && fits; ++k) fits = a.shape[a.shape.size() - 1 - k] == 1 || a.shape[a.shape.size() - 1 - k] == s[s.size() - 1 - k];
    if (!fits) wrong("ValueError", "operands could not be broadcast together with remapped shapes [original->remapped]: " + shapeText(a.shape) + "  and requested shape " + shapeText(s));
    const Value r = lookAt(c.m, a, s, stepsFor(a, s), a.from);
    return arrayOf(r).open = false, c.give(r);
}
Value joinedAlong(Machine& m, const std::vector<Value>& all, size_t axis, const Number* as) {
    if (all.empty()) wrong("ValueError", "need at least one array to concatenate");
    Number  k = arrayOf(all[0]).kind;
    Shape s = arrayOf(all[0]).shape;
    s[axis] = 0;
    for (size_t i = 0; i < all.size(); ++i) {
        const Shape& t = arrayOf(all[i]).shape;
        k = joined(k, arrayOf(all[i]).kind);
        for (size_t j = 0; j < s.size(); ++j)
            if (j != axis && t[j] != s[j])
                wrong("ValueError", "all the input array dimensions except for the concatenation axis must match exactly, but along dimension " + std::to_string(j) + ", the array at index 0 has size " + std::to_string(s[j]) + " and the array at index " + std::to_string(i) + " has size " + std::to_string(t[j]));
        s[axis] += t[axis];
    }
    const Value  out = newArray(m, as ? *as : k, s);
    const Array& r   = arrayOf(out);
    long long    at  = r.from;
    for (const Value& v : all) {
        copyInto(m, arrayOf(lookAt(m, r, arrayOf(v).shape, r.steps, at)), v);
        at += arrayOf(v).shape[axis] * r.steps[axis];
    }
    return out;
}
Did fConcatenate(Call& c) {  // concatenate(arrays, axis=0, out=None, dtype=None)
    std::vector<Value> all;
    if (!c.m.iterate(neededIn(c, 0, "arrays"), all)) return Did::Raise;
    const Value* const axis = c.get(1, "axis");
    for (Value& v : all) {
        v = asArray(c.m, v);
        if (axis && axis->isNone()) v = reshaped(c.m, v, {-1});
        if (arrayOf(v).shape.empty()) wrong("ValueError", "zero-dimensional arrays cannot be concatenated");
        if (arrayOf(v).shape.size() != arrayOf(all[0]).shape.size())
            wrong("ValueError", "all the input arrays must have same number of dimensions, but the array at index 0 has " + std::to_string(arrayOf(all[0]).shape.size()) + " dimension(s) and the array at index " + std::to_string(&v - all.data()) + " has " + std::to_string(arrayOf(v).shape.size()) + " dimension(s)");
    }
    const Number k = kindIn(c, 99, "dtype", Number::Bool);
    if (all.empty()) wrong("ValueError", "need at least one array to concatenate");
    return finish(c, joinedAlong(c.m, all, isGiven(axis) ? axisIn(wholeIn(c.m, *axis), arrayOf(all[0]).shape.size()) : 0, isGiven(c.get(99, "dtype")) ? &k : nullptr));
}
Did fStack(Call& c) {
    std::vector<Value> all;
    if (!c.m.iterate(neededIn(c, 0, "arrays"), all)) return Did::Raise;
    if (all.empty()) wrong("ValueError", "need at least one array to stack");
    size_t axis = 0;
    for (Value& v : all) {
        v = asArray(c.m, v);
        if (&v == all.data()) axis = oneAxis(c, 1, "axis", arrayOf(v).shape.size() + 1, 0);
        Shape shape = arrayOf(v).shape, steps = arrayOf(v).steps;
        if (&v != all.data() && shape.size() + 1 != arrayOf(all[0]).shape.size()) wrong("ValueError", "all input arrays must have the same shape");
        shape.insert(shape.begin() + static_cast<std::ptrdiff_t>(axis), 1), steps.insert(steps.begin() + static_cast<std::ptrdiff_t>(axis), 0);
        if (&v != all.data() && shape != arrayOf(all[0]).shape) wrong("ValueError", "all input arrays must have the same shape");
        v = lookAt(c.m, arrayOf(v), std::move(shape), std::move(steps), arrayOf(v).from);
    }
    return finish(c, joinedAlong(c.m, all, axis, nullptr));
}
Did fRepeat(Call& c) {  // repeat(a, repeats, axis=None)
    Machine&           m = c.m;
    Value              x = arrayIn(c, 0, "a");
    const Value* const v = c.get(2, "axis");
    if (!isGiven(v)) x = reshaped(m, x, {-1});
    const size_t    axis = isGiven(v) ? axisIn(wholeIn(m, *v), arrayOf(x).shape.size()) : 0;
    const Shape     times = shapeIn(m, neededIn(c, 1, "repeats"));
    const long long n = arrayOf(x).shape[axis];
    if (times.size() != 1 && static_cast<long long>(times.size()) != n) wrong("ValueError", "operands could not be broadcast together with shape (" + std::to_string(n) + ",) (" + std::to_string(times.size()) + ",)");
    long long all = 0;
    for (long long i = 0; i < n; ++i) {
        const long long t = times[times.size() == 1 ? 0 : static_cast<size_t>(i)];
        if (t < 0) wrong("ValueError", "repeats may not contain negative values.");
        all += t;
    }
    Shape s = arrayOf(x).shape;
    s[axis] = all;
    const Value out = newArray(m, arrayOf(x).kind, s);
    long long   at = 0;
    for (long long i = 0; i < n; ++i) {
        const Value     here = placeAlong(m, arrayOf(x), axis, i);
        const long long t    = times[times.size() == 1 ? 0 : static_cast<size_t>(i)];
        for (long long k = 0; k < t; ++k) copyInto(m, arrayOf(placeAlong(m, arrayOf(out), axis, at++)), here);
    }
    return c.give(out);
}

// ---- Finding and sorting -------------------------------------------------------------------------------------------------------------------
Did fNonzero(Call& c) { return c.give(c.m.list(placesIn(c.m, arrayOf(arrayIn(c, 0, "a"))), Sort::Tuple)); }
Did fChoose(Call& c) {  // where(condition), where(condition, x, y)
    Machine&           m = c.m;
    const Value        q = arrayIn(c, 0, "condition");
    const Value *const x = c.get(1, "x"), *const y = c.get(2, "y");
    if (!x && !y) return c.give(m.list(placesIn(m, arrayOf(q)), Sort::Tuple));
    if (!x || !y) wrong("ValueError", "either both or neither of x and y should be given");
    const Number   k = kindOfBoth(m, *x, *y);
    const Value  a = asArray(m, *x), b = asArray(m, *y);
    const Shape  s = spread(spread(arrayOf(q).shape, arrayOf(a).shape), arrayOf(b).shape);
    const Value  out = newArray(m, k, s);
    const Array& r = arrayOf(out);
    m.toil(r.all->size() * 2);
    goOver<4>(s, {stepsFor(arrayOf(q), s), stepsFor(arrayOf(a), s), stepsFor(arrayOf(b), s), r.steps}, {arrayOf(q).at(), arrayOf(a).at(), arrayOf(b).at(), r.at()},
              [&](const std::array<char*, 4>& at, const std::array<long long, 4>& step, size_t n) {
                  Pair yes[kBlock];
                  take(arrayOf(q).kind, at[0], step[0], n, yes);
                  const auto go = [&](auto like) {
                      decltype(like) u[kBlock], v[kBlock];
                      take(arrayOf(a).kind, at[1], step[1], n, u), take(arrayOf(b).kind, at[2], step[2], n, v);
                      for (size_t i = 0; i < n; ++i)
                          if (yes[i] == Pair(0.0)) u[i] = v[i];
                      put(k, at[3], step[3], n, u);
                  };
                  if (isPair(k)) go(Pair{});
                  else if (isWhole(k)) go(Big{});
                  else go(double{});
              });
    return c.give(settled(m, out));
}
template <class T> bool before(T a, T b, bool plus) {  // numbers that are none come last
    if constexpr (std::is_same_v<T, double>) return a < b || (std::isnan(b) && !std::isnan(a));
    else return above(b, a, plus);
}
template <class T> void sortRows(const Array& a, size_t axis, const Array& out, bool places) {
    Shape rest = a.shape, from = a.steps, to = out.steps;
    rest.erase(rest.begin() + static_cast<std::ptrdiff_t>(axis)), from.erase(from.begin() + static_cast<std::ptrdiff_t>(axis)), to.erase(to.begin() + static_cast<std::ptrdiff_t>(axis));
    const size_t   n    = static_cast<size_t>(a.shape[axis]);
    const bool     plus = a.kind == Number::U64;
    std::vector<T> x(n);
    std::vector<Big> i(places ? n : 0);
    goOver<2>(rest, {from, to}, {a.at(), out.at()}, [&](const std::array<char*, 2>& at, const std::array<long long, 2>& step, size_t rows) {
        for (size_t r = 0; r < rows; ++r) {
            take(a.kind, at[0] + step[0] * static_cast<long long>(r), a.steps[axis], n, x.data());
            char* const goes = at[1] + step[1] * static_cast<long long>(r);
            if (places) {
                std::iota(i.begin(), i.end(), Big{0});
                std::stable_sort(i.begin(), i.end(), [&](Big p, Big q) { return before(x[static_cast<size_t>(p)], x[static_cast<size_t>(q)], plus); });
                put(out.kind, goes, out.steps[axis], n, i.data());
            } else {
                std::sort(x.begin(), x.end(), [&](T p, T q) { return before(p, q, plus); });
                put(out.kind, goes, out.steps[axis], n, x.data());
            }
        }
    });
}
Value sorted(Machine& m, const Value& x, size_t axis, bool places, const Array* into = nullptr) {
    const Array& a = arrayOf(x);
    if (isPair(a.kind)) wrong("TypeError", "complex numbers cannot be sorted here: take their abs()");
    const Value  out = into ? x : newArray(m, places ? (m.single() ? Number::U16 : Number::I64) : a.kind, a.shape);
    const double n   = static_cast<double>(a.count());
    m.reckon(n * 2.0 * std::log2(2.0 + static_cast<double>(a.shape[axis])));
    if (a.count() == 0) return out;
    if (isWhole(a.kind)) sortRows<Big>(a, axis, into ? *into : arrayOf(out), places);
    else sortRows<double>(a, axis, into ? *into : arrayOf(out), places);
    return out;
}
template <bool Places> Did fSort(Call& c) {  // sort(a, axis=-1), argsort
    Value              a = arrayIn(c, 0, "a");
    const Value* const v = c.get(1, "axis");
    if ((v && v->isNone()) || arrayOf(a).shape.empty()) a = reshaped(c.m, a, {-1});
    return c.give(sorted(c.m, a, isGiven(v) ? axisIn(wholeIn(c.m, *v), arrayOf(a).shape.size()) : arrayOf(a).shape.size() - 1, Places));
}
Did fSearchsorted(Call& c) {  // searchsorted(a, v, side='left', sorter=None)
    Machine&           m = c.m;
    Value              a = arrayIn(c, 0, "a");
    const Value        v = arrayIn(c, 1, "v");
    const Value *const side = c.get(2, "side"), *const order = c.get(3, "sorter");
    if (isGiven(order)) a = arrayItem(m, a, *order);
    if (arrayOf(a).shape.size() != 1) wrong("ValueError", "object too deep for desired array");
    const bool   right = isGiven(side) && m.show(*side) == "right";
    const Value  row   = recast(m, arrayOf(a), Number::F64), out = newArray(m, Number::I64, arrayOf(v).shape);
    const double* const from = reinterpret_cast<const double*>(arrayOf(row).at());
    const size_t n = static_cast<size_t>(arrayOf(a).shape[0]);
    std::vector<double> sortedOnes(n);
    if (n) std::memcpy(sortedOnes.data(), from, n * sizeof(double));
    m.toil(arrayOf(out).all->size() * 4);
    goOver<2>(arrayOf(v).shape, {arrayOf(v).steps, arrayOf(out).steps}, {arrayOf(v).at(), arrayOf(out).at()}, [&](const std::array<char*, 2>& at, const std::array<long long, 2>& step, size_t many) {
        double x[kBlock];
        Big    r[kBlock];
        take(arrayOf(v).kind, at[0], step[0], many, x);
        for (size_t i = 0; i < many; ++i) {
            const auto less = [](double p, double q) { return before(p, q, false); };
            r[i] = (right ? std::upper_bound(sortedOnes.begin(), sortedOnes.end(), x[i], less) : std::lower_bound(sortedOnes.begin(), sortedOnes.end(), x[i], less)) - sortedOnes.begin();
        }
        put(Number::I64, at[1], step[1], many, r);
    });
    return c.give(settled(m, out));
}
Did fUnique(Call& c) {  // unique(ar, return_index=False, return_inverse=False, return_counts=False)
    Machine&    m = c.m;
    const Value x = arrayIn(c, 0, "ar"), flat = reshaped(m, x, {-1});
    if (isGiven(c.get(4, "axis"))) wrong("NotImplementedError", "np.unique() along an axis is not in the lab's numpy");
    const Value order = sorted(m, flat, 0, true), row = arrayItem(m, flat, order), dense1 = densely(m, row);
    const long long n = arrayOf(row).shape[0];
    std::vector<Big> first, which(static_cast<size_t>(n)), many;
    const Array&     r    = arrayOf(dense1);
    const int        size = sizeOf(r.kind);
    std::vector<Big> at(static_cast<size_t>(n));
    if (n) take(arrayOf(order).kind, arrayOf(order).at(), sizeOf(arrayOf(order).kind), at.size(), at.data());
    std::vector<Big> starts;
    for (long long i = 0; i < n; ++i) {
        bool same = i > 0;
        if (same && isWhole(r.kind)) {
            Big p[2];
            take(r.kind, r.at() + (i - 1) * size, size, 2, p), same = p[0] == p[1];
        } else if (same) {
            Pair p[2];
            take(r.kind, r.at() + (i - 1) * size, size, 2, p), same = p[0] == p[1] || (std::isnan(p[0].real()) && std::isnan(p[1].real()));
        }
        if (!same) starts.push_back(i), first.push_back(at[static_cast<size_t>(i)]), many.push_back(0);
        ++many.back(), which[static_cast<size_t>(at[static_cast<size_t>(i)])] = static_cast<Big>(many.size()) - 1;
    }
    const auto rowOf = [&](const std::vector<Big>& v) {
        const Value w = newArray(m, Number::I64, {static_cast<long long>(v.size())});
        if (!v.empty()) std::memcpy(arrayOf(w).at(), v.data(), v.size() * sizeof(Big));
        return w;
    };
    const Value        ones = arrayItem(m, row, rowOf(starts));
    std::vector<Value> all  = {ones};
    if (c.yes(1, "return_index", false)) all.push_back(rowOf(first));
    if (c.yes(2, "return_inverse", false)) all.push_back(reshaped(m, rowOf(which), arrayOf(x).shape));
    if (c.yes(3, "return_counts", false)) all.push_back(rowOf(many));
    return c.give(all.size() == 1 ? ones : m.list(std::move(all), Sort::Tuple));
}
Did fTake(Call& c) {  // take(a, indices, axis=None)
    Machine&           m    = c.m;
    Value              a    = arrayIn(c, 0, "a");
    const Value        at   = arrayIn(c, 1, "indices");
    const Value* const axis = c.get(2, "axis");
    if (!isGiven(axis)) a = reshaped(m, a, {-1});
    std::vector<Value> index(isGiven(axis) ? axisIn(wholeIn(m, *axis), arrayOf(a).shape.size()) : 0, m.cutOf(Value::none(), Value::none(), Value::none()));
    index.push_back(at);
    return finish(c, arrayItem(m, a, m.list(std::move(index), Sort::Tuple)));
}
Did fClip(Call& c) {  // clip(a, min, max)
    const Value *low = c.get(1, "min"), *high = c.get(2, "max");
    if (!low) low = c.get(1, "a_min");
    if (!high) high = c.get(2, "a_max");
    Value r = arrayIn(c, 0, "a");
    if (isGiven(low)) r = joinArrays(c.m, kMax, r, *low);
    if (isGiven(high)) r = joinArrays(c.m, kMin, r, *high);
    return finish(c, r.is(Sort::Array) && c.pos[0].is(Sort::Array) && r.o == c.pos[0].o ? recast(c.m, arrayOf(r), arrayOf(r).kind) : r);
}
Did fBincount(Call& c) {  // bincount(x, weights=None, minlength=0)
    Machine&     m = c.m;
    const Value  x = arrayIn(c, 0, "x");
    const Value* weights = c.get(1, "weights");
    const Array& a = arrayOf(x);
    if (a.shape.size() != 1) wrong("ValueError", "object too deep for desired array");
    if (!isWhole(a.kind) && a.count() > 0) wrong("TypeError", std::string("Cannot cast array data from dtype('") + nameOf(a.kind) + "') to dtype('int64') according to the rule 'safe'");
    const size_t     n = static_cast<size_t>(a.shape[0]);
    std::vector<Big> v(n);
    if (n) take(a.kind, a.at(), a.steps[0], n, v.data());
    Big most = c.whole(2, "minlength", 0) - 1;
    for (Big k : v) {
        if (k < 0) wrong("ValueError", "'list' argument must have no negative elements");
        most = std::max(most, k);
    }
    const Value out = newArray(m, isGiven(weights) ? Number::F64 : Number::I64, {most + 1});
    m.toil(n * 8);
    if (isGiven(weights)) {
        const Value w = asArray(m, *weights);
        if (arrayOf(w).shape != a.shape) wrong("ValueError", "The weights and list don't have the same length.");
        std::vector<double> by(n), sum(static_cast<size_t>(most + 1), 0.0);
        if (n) take(arrayOf(w).kind, arrayOf(w).at(), arrayOf(w).steps[0], n, by.data());
        for (size_t i = 0; i < n; ++i) sum[static_cast<size_t>(v[i])] += by[i];
        if (!sum.empty()) std::memcpy(arrayOf(out).at(), sum.data(), sum.size() * sizeof(double));
    } else {
        std::vector<Big> many(static_cast<size_t>(most + 1), 0);
        for (Big k : v) ++many[static_cast<size_t>(k)];
        if (!many.empty()) std::memcpy(arrayOf(out).at(), many.data(), many.size() * sizeof(Big));
    }
    return c.give(out);
}
std::vector<double> rowIn(Call& c, int i, const char* name) {
    const Value a = reshaped(c.m, arrayIn(c, i, name), {-1});
    std::vector<double> v(static_cast<size_t>(arrayOf(a).shape[0]));
    if (!v.empty()) take(arrayOf(a).kind, arrayOf(a).at(), arrayOf(a).steps[0], v.size(), v.data());
    return v;
}
Did fInterp(Call& c) {  // interp(x, xp, fp, left=None, right=None)
    Machine&                  m = c.m;
    const Value               x = arrayIn(c, 0, "x");
    const std::vector<double> at = rowIn(c, 1, "xp"), is = rowIn(c, 2, "fp");
    if (at.empty() || at.size() != is.size()) wrong("ValueError", at.empty() ? "array of sample points is empty" : "fp and xp are not of the same length.");
    const double left = c.num(3, "left", is.front()), right = c.num(4, "right", is.back());
    const Value  out = newArray(m, usual(m, false), arrayOf(x).shape);
    m.toil(static_cast<size_t>(arrayOf(x).count()) * 32);
    goOver<2>(arrayOf(x).shape, {arrayOf(x).steps, arrayOf(out).steps}, {arrayOf(x).at(), arrayOf(out).at()}, [&](const std::array<char*, 2>& p, const std::array<long long, 2>& step, size_t n) {
        double v[kBlock];
        take(arrayOf(x).kind, p[0], step[0], n, v);
        for (size_t i = 0; i < n; ++i) {
            if (std::isnan(v[i])) continue;
            const size_t k = static_cast<size_t>(std::upper_bound(at.begin(), at.end(), v[i]) - at.begin());
            v[i] = v[i] > at.back() ? right : k == 0 ? left : k == at.size() || at[k - 1] == v[i] ? is[k - 1] : (is[k] - is[k - 1]) / (at[k] - at[k - 1]) * (v[i] - at[k - 1]) + is[k - 1];
        }
        put(arrayOf(out).kind, p[1], step[1], n, v);
    });
    return c.give(settled(m, out));
}
// Every number of one row times the other row that is moved along it: convolve() turns one of them round, correlate() does not.
Did fSlide(Call& c) {  // _slide(a, v): 'full'
    Machine&   m = c.m;
    const Value a = reshaped(m, arrayIn(c, 0, "a"), {-1}), v = reshaped(m, arrayIn(c, 1, "v"), {-1});
    if (arrayOf(a).count() == 0 || arrayOf(v).count() == 0) wrong("ValueError", "a cannot be empty");
    const Number   k = m.single() ? Number::F32 : joined(arrayOf(a).kind, arrayOf(v).kind);
    const size_t n = static_cast<size_t>(arrayOf(a).count()), w = static_cast<size_t>(arrayOf(v).count());
    const Value  out = newArray(m, k, {static_cast<long long>(n + w - 1)});
    m.reckon(static_cast<double>(n) * static_cast<double>(w) * (m.single() ? 2.0 : 0.3));
    const auto go = [&](auto like) {
        using T = decltype(like);
        std::vector<T> x(n), y(w), r(n + w - 1, T(0));
        take(arrayOf(a).kind, arrayOf(a).at(), arrayOf(a).steps[0], n, x.data()), take(arrayOf(v).kind, arrayOf(v).at(), arrayOf(v).steps[0], w, y.data());
        for (size_t i = 0; i < n; ++i)
            for (size_t j = 0; j < w; ++j) {
                if constexpr (std::is_same_v<T, Big>) r[i + j] = static_cast<Big>(static_cast<Bits>(r[i + j]) + static_cast<Bits>(x[i]) * static_cast<Bits>(y[j]));
                else r[i + j] += x[i] * y[j];
            }
        put(k, arrayOf(out).at(), sizeOf(k), r.size(), r.data());
    };
    if (isPair(k)) go(Pair{});
    else if (isWhole(k)) go(Big{});
    else go(double{});
    return c.give(out);
}

// ---- Products -------------------------------------------------------------------------------------------------------------------------------
Value dotted(Machine& m, const Value& x, const Value& y) {
    const Array &a = arrayOf(x), &b = arrayOf(y);
    if (a.shape.empty() || b.shape.empty()) return joinArrays(m, kMul, x, y);
    if (a.shape.size() <= 2 && b.shape.size() <= 2) {
        const long long p = a.shape.back(), q = b.shape[b.shape.size() == 1 ? 0 : b.shape.size() - 2];
        if (p != q) wrong("ValueError", "shapes " + closeText(a.shape) + " and " + closeText(b.shape) + " not aligned: " + std::to_string(p) + " (dim " + std::to_string(a.shape.size() - 1) + ") != " + std::to_string(q) + " (dim " + std::to_string(b.shape.size() == 1 ? 0 : b.shape.size() - 2) + ")");
        return multiplied(m, x, y);
    }
    // The last axis of the one with the last but one of the other.
    const long long     n = a.shape.back();
    std::vector<size_t> order;
    const size_t        axis = b.shape.size() == 1 ? 0 : b.shape.size() - 2;
    order.push_back(axis);
    Shape gives(a.shape.begin(), a.shape.end() - 1);
    for (size_t k = 0; k < b.shape.size(); ++k)
        if (k != axis) order.push_back(k), gives.push_back(b.shape[k]);
    if (b.shape[axis] != n) wrong("ValueError", "shapes " + closeText(a.shape) + " and " + closeText(b.shape) + " not aligned: " + std::to_string(n) + " (dim " + std::to_string(a.shape.size() - 1) + ") != " + std::to_string(b.shape[axis]) + " (dim " + std::to_string(axis) + ")");
    return reshaped(m, multiplied(m, reshaped(m, x, {-1, std::max(1ll, n)}), reshaped(m, rolledAxes(m, y, order), {std::max(1ll, n), -1})), gives);
}
Did fDot(Call& c) { return finish(c, dotted(c.m, arrayIn(c, 0, "a"), arrayIn(c, 1, "b"))); }

// einsum("ij,jk->ik", a, b): the letters name the axes; what the result does not name is added up.
Did fEinsum(Call& c) {
    Machine&          m = c.m;
    const std::string words = m.show(neededIn(c, 0, "subscripts"));
    std::string       in, to;
    for (char k : words)
        if (k != ' ') in += k;
    const size_t arrow = in.find("->");
    if (arrow != std::string::npos) to = in.substr(arrow + 2), in.erase(arrow);
    if (in.find('.') != std::string::npos) wrong("NotImplementedError", "np.einsum() with '...' is not in the lab's numpy: name all axes with letters");
    std::vector<std::string> of(1);
    for (char k : in) {
        if (k == ',') of.emplace_back();
        else if ((k | 32) < 'a' || (k | 32) > 'z') wrong("ValueError", std::string("invalid subscript '") + k + "' in einstein sum subscripts string, subscripts must be letters");
        else of.back() += k;
    }
    if (static_cast<int>(of.size()) != c.n - 1) wrong("ValueError", static_cast<int>(of.size()) > c.n - 1 ? "more operands provided to einstein sum function than specified in the subscripts string" : "fewer operands provided to einstein sum function than specified in the subscripts string");
    if (arrow == std::string::npos) {  // each letter that comes only once
        std::string letters = in;
        letters.erase(std::remove(letters.begin(), letters.end(), ','), letters.end());
        std::sort(letters.begin(), letters.end());
        for (char k : letters)
            if (std::count(letters.begin(), letters.end(), k) == 1) to += k;
    }
    std::vector<Value> sides;
    std::string        names = to;
    Shape              shape(to.size(), -1);
    Number               k = Number::Bool;
    for (size_t i = 0; i < of.size(); ++i) {
        sides.push_back(asArray(m, c.pos[i + 1]));
        const Array& a = arrayOf(sides.back());
        k = i ? joined(k, a.kind) : a.kind;
        if (a.shape.size() != of[i].size()) wrong("ValueError", "einstein sum subscripts string " + std::string(a.shape.size() < of[i].size() ? "contains too many subscripts" : "does not contain enough subscripts") + " for operand " + std::to_string(i));
        for (size_t j = 0; j < of[i].size(); ++j) {
            size_t at = names.find(of[i][j]);
            if (at == std::string::npos) at = names.size(), names += of[i][j], shape.push_back(-1);
            if (shape[at] > 1 && a.shape[j] != 1 && a.shape[j] != shape[at]) wrong("ValueError", "operands could not be broadcast together with remapped shapes: the axis '" + std::string(1, of[i][j]) + "' has " + std::to_string(shape[at]) + " and " + std::to_string(a.shape[j]) + " places");
            if (shape[at] < 1 || a.shape[j] != 1) shape[at] = a.shape[j];
        }
    }
    double work = static_cast<double>(of.size());
    for (size_t i = 0; i < names.size(); ++i) {
        if (shape[i] < 0) wrong("ValueError", std::string("einstein sum subscripts string included output subscript '") + names[i] + "' which never appeared in an input");
        work *= static_cast<double>(shape[i]);
    }
    if (std::any_of(to.begin(), to.end(), [&](char x) { return std::count(to.begin(), to.end(), x) > 1; })) wrong("ValueError", "einstein sum subscripts string includes output subscript multiple times");
    const Value out = newArray(m, k, Shape(shape.begin(), shape.begin() + static_cast<std::ptrdiff_t>(to.size())));
    m.reckon(work * 2.0);
    if (work == 0.0) return finish(c, out);
    std::vector<Shape> steps(of.size() + 1, Shape(names.size(), 0));
    for (size_t i = 0; i < of.size(); ++i)
        for (size_t j = 0; j < of[i].size(); ++j)
            if (arrayOf(sides[i]).shape[j] != 1) steps[i][names.find(of[i][j])] += arrayOf(sides[i]).steps[j];
    for (size_t j = 0; j < to.size(); ++j) steps.back()[j] = arrayOf(out).steps[j];
    std::vector<char*> at;
    for (const Value& v : sides) at.push_back(arrayOf(v).at());
    const auto go = [&](auto like) {
        using T = decltype(like);
        const size_t last = names.empty() ? 0 : names.size() - 1, sums = names.size() - to.size();
        const long long n = names.empty() ? 1 : shape[last];
        Shape        i(names.size(), 0);
        char*        goes = arrayOf(out).at();
        T            sum{};
        std::vector<T> x(static_cast<size_t>(n)), y(static_cast<size_t>(n));
        for (;;) {
            for (size_t s = 0; s < sides.size(); ++s) {
                take(arrayOf(sides[s]).kind, at[s], names.empty() ? 0 : steps[s][last], static_cast<size_t>(n), (s ? y : x).data());
                if (s)
                    for (size_t j = 0; j < x.size(); ++j) {
                        if constexpr (std::is_same_v<T, Big>) x[j] = static_cast<Big>(static_cast<Bits>(x[j]) * static_cast<Bits>(y[j]));
                        else x[j] *= y[j];
                    }
            }
            if (sums) {
                for (const T& v : x) {
                    if constexpr (std::is_same_v<T, Big>) sum = static_cast<Big>(static_cast<Bits>(sum) + static_cast<Bits>(v));
                    else sum += v;
                }
            } else {
                put(k, goes, names.empty() ? 0 : steps.back()[last], static_cast<size_t>(n), x.data());
            }
            // The next place of the other letters; when those that are added up are through, the sum is written.
            size_t j = last;
            for (; j > 0; --j) {
                if (sums && j == to.size()) put(k, goes, 0, 1, &sum), sum = T{};
                for (size_t s = 0; s < at.size(); ++s) at[s] += steps[s][j - 1];
                goes += steps.back()[j - 1];
                if (++i[j - 1] < shape[j - 1]) break;
                for (size_t s = 0; s < at.size(); ++s) at[s] -= steps[s][j - 1] * shape[j - 1];
                goes -= steps.back()[j - 1] * shape[j - 1], i[j - 1] = 0;
            }
            if (j == 0) {
                if (sums && to.empty()) put(k, goes, 0, 1, &sum);
                return;
            }
        }
    };
    if (isPair(k)) go(Pair{});
    else if (isWhole(k)) go(Big{});
    else go(double{});
    return finish(c, out);
}

}  // namespace

Did slideRows(Call& c) { return fSlide(c); }
Did toComplex(Call& c) {
    const Value *const a = c.get(0, "real"), *const b = c.get(1, "imag");
    if (Value said; a && !b && a->is(Sort::Instance) && (c.m.asks(*a, "__complex__", {}, said) || c.m.asks(*a, "__float__", {}, said))) {
        if (!said.number()) return c.give(said);
        return c.give(complexOf(c.m, said.real(), 0.0));
    }
    if (a && a->is(Sort::Str)) {  // "1+2j"
        std::string s;
        for (char k : static_cast<Str*>(a->o)->s)
            if (k != ' ' && k != '(' && k != ')') s += k;
        char*        end  = nullptr;
        const double x    = std::strtod(s.c_str(), &end), y = *end == '+' || *end == '-' ? std::strtod(end, &end) : 0.0;
        const bool   only = *end == 'j' && s.find_first_of("+-", 1) == std::string::npos;
        if (end == s.c_str() || (*end == 'j' ? end[1] : *end)) wrong("ValueError", "complex() arg is a malformed string");
        return c.give(only ? complexOf(c.m, 0.0, x) : complexOf(c.m, x, y));
    }
    Pair x[2];
    for (const Value* v : {a, b}) {
        if (!v) continue;
        const Value held = asArray(c.m, *v);
        if (arrayOf(held).count() != 1 || v->is(Sort::List)) wrong("TypeError", std::string("complex() ") + (v == a ? "first" : "second") + " argument must be a " + (v == a ? "string or a " : "") + "number, not '" + c.m.typeName(*v) + "'");
        take(arrayOf(held).kind, arrayOf(held).at(), 0, 1, &x[v == a ? 0 : 1]);
    }
    return c.give(complexOf(c.m, x[0].real() - x[1].imag(), x[0].imag() + x[1].real()));
}

// Rounds as numpy does: times a power of ten, to the nearest whole number, and back.
Value roundArray(Machine& m, const Value& a, int digits) {
    const Array& x = arrayOf(a);
    if (isWhole(x.kind) && digits >= 0) return recast(m, x, x.kind);
    const One& nearest = kOnes[one("rint")];
    if (digits == 0) return applied(m, nearest, a);
    const Value by = Value::of(std::pow(10.0, std::abs(digits)));
    const Value r  = joinArrays(m, digits > 0 ? kDiv : kMul, applied(m, nearest, asArray(m, joinArrays(m, digits > 0 ? kMul : kDiv, a, by))), by);
    return isWhole(x.kind) ? recast(m, arrayOf(asArray(m, r)), x.kind) : asArray(m, r);
}

namespace {

// ---- How they are printed ---------------------------------------------------------------------------------------------------------------
int limited(const Value& v) { return static_cast<int>(std::clamp(v.real(), 0.0, 2e9)); }  // (threshold=np.inf is usual)
Did fSetPrint(Call& c) {
    Writing&           w = c.m.writing;
    const Value* const small2 = c.get(4, "suppress");
    if (isGiven(c.get(99, "formatter"))) wrong("NotImplementedError", "formatter= is not in the lab's numpy: precision=, suppress=, threshold=, edgeitems= and linewidth= are");
    if (const Value* v = c.get(0, "precision"); isGiven(v)) w.precision = std::min(limited(*v), 30);
    if (const Value* v = c.get(1, "threshold"); isGiven(v)) w.threshold = limited(*v);
    if (const Value* v = c.get(2, "edgeitems"); isGiven(v)) w.edge = std::max(1, limited(*v));
    if (const Value* v = c.get(3, "linewidth"); isGiven(v)) w.width = limited(*v);
    if (isGiven(small2)) w.suppress = c.m.truth(*small2);
    return c.nothing();
}
Did fGetPrint(Call& c) {
    Dict* const    d = c.m.make<Dict>();
    const Value    held = Value::of(static_cast<Object*>(d));
    const Writing& w = c.m.writing;
    c.m.store(*d, c.m.str("precision"), Value::of(w.precision)), c.m.store(*d, c.m.str("threshold"), Value::of(w.threshold)), c.m.store(*d, c.m.str("edgeitems"), Value::of(w.edge));
    c.m.store(*d, c.m.str("linewidth"), Value::of(w.width)), c.m.store(*d, c.m.str("suppress"), Value::of(w.suppress));
    return c.give(held);
}
template <bool Quoted> Did fArrayText(Call& c) {  // array_str(a, max_line_width=None, precision=None, suppress_small=None), array_repr, array2string(..., separator=' ')
    const Value a = arrayIn(c, 0, "a");
    Writing     w = c.m.writing;
    if (isGiven(c.get(99, "formatter"))) wrong("NotImplementedError", "formatter= is not in the lab's numpy: precision=, suppress_small= and separator= are");
    if (const Value* v = c.get(1, "max_line_width"); isGiven(v)) w.width = limited(*v);
    if (const Value* v = c.get(2, "precision"); isGiven(v)) w.precision = std::min(limited(*v), 30);
    if (const Value* v = c.get(3, "suppress_small"); isGiven(v)) w.suppress = c.m.truth(*v);
    if (const Value* v = c.get(4, "separator"); isGiven(v)) w.between = c.m.show(*v);
    if (const Value* v = c.get(99, "threshold"); isGiven(v)) w.threshold = limited(*v);
    if (const Value* v = c.get(99, "edgeitems"); isGiven(v)) w.edge = std::max(1, limited(*v));
    return c.give(c.m.str(arrayText(c.m, a, Quoted, &w)));
}

// ---- Kinds --------------------------------------------------------------------------------------------------------------------------------
Did madeOf(Call& c, Number k) {
    Machine&           m = c.m;
    const Value* const v = c.get(0, "x");
    if (!v) return c.give(settled(m, newArray(m, k, {})));
    if (v->is(Sort::Str)) {
        const std::string& s = static_cast<Str*>(v->o)->s;
        char*              end = nullptr;
        const double       x = std::strtod(s.c_str(), &end);
        while (*end == ' ') ++end;
        if (end == s.c_str() || *end) wrong("ValueError", (isWhole(k) ? "invalid literal for int() with base 10: " : "could not convert string to float: ") + m.repr(*v));
        return c.give(settled(m, asArray(m, Value::of(x), &k)));
    }
    return c.give(settled(m, asArray(m, *v, &k)));
}
template <size_t K> Did kindOf(Call& c) { return madeOf(c, static_cast<Number>(K)); }
template <size_t... K> NativeFn makerOf(Number k, std::index_sequence<K...>) {
    static const NativeFn kAll[] = {kindOf<K>...};
    return kAll[static_cast<size_t>(k)];
}
Value function(Machine& m, NativeFn fn, const char* name) { return Value::of(static_cast<Object*>(m.make<Native>(fn, name))); }
Value kindItself(Machine& m, Number k) { return function(m, makerOf(k, std::make_index_sequence<14>{}), scalarName(k)); }
Value dtypeOf(Machine& m, Number k) { return Value::of(static_cast<Object*>(m.make<Dtype>(k))); }
Did   fDtype(Call& c) { return c.give(dtypeOf(c.m, kindIn(c, 0, "dtype", Number::F64))); }
Did   fNoMaker(Call& c) { return c.raise("TypeError", "this is only a name for several kinds of numbers: it is for isinstance() and np.issubdtype()"); }

bool belongs(Number k, const std::string& to) {
    const bool plus = k == Number::U8 || k == Number::U16 || k == Number::U32 || k == Number::U64;
    if (to == "generic") return true;
    if (to == "number") return k != Number::Bool;
    if (to == "integer") return isWhole(k) && k != Number::Bool;
    if (to == "signedinteger") return isWhole(k) && k != Number::Bool && !plus;
    if (to == "unsignedinteger") return plus;
    if (to == "inexact") return !isWhole(k);
    if (to == "floating") return isReal(k);
    if (to == "complexfloating") return isPair(k);
    return to == nameOf(k);
}
Did fIsSubdtype(Call& c) {  // issubdtype(a.dtype, np.integer)
    const Number   k  = kindIn(c, 0, "arg1", Number::F64);
    const Value& to = neededIn(c, 1, "arg2");
    Number         other;
    if (to.is(Sort::Native) && std::strncmp(static_cast<Native*>(to.o)->name, "numpy.", 6) == 0) return c.give(Value::of(belongs(k, static_cast<Native*>(to.o)->name + 6)));
    return c.give(Value::of(kindIn(to, other) && other == k));
}

// ---- Methods -------------------------------------------------------------------------------------------------------------------------------
Value itself(Call& c) { return asArray(c.m, c.self); }

// a.sum(axis=0) is np.sum(a, axis=0).
template <NativeFn F> Did own(Call& c) {
    std::vector<Value> all;
    all.reserve(static_cast<size_t>(c.n) + (c.names ? c.names->size() : 0) + 1);
    all.push_back(itself(c));
    all.insert(all.end(), c.pos, c.pos + c.n + static_cast<std::ptrdiff_t>(c.names ? c.names->size() : 0));
    Call      d{c.m, c.f, all.data(), c.n + 1, c.names, Value(), Value()};
    const Did did = F(d);
    if (isPlain(c.self) && d.out.is(Sort::Array)) arrayOf(d.out).plain = true;
    return c.out = std::move(d.out), did;
}
Shape shapeOf(Call& c) {  // reshape(2, 3) or reshape((2, 3))
    if (c.n <= 1) return shapeIn(c.m, neededIn(c, 0, "shape"));
    Shape s;
    for (int i = 0; i < c.n; ++i) s.push_back(wholeIn(c.m, c.pos[i]));
    return s;
}
Did aReshape(Call& c) { return c.give(intoShape(c, itself(c), shapeOf(c), otherWay(c, 99))); }
Did aTranspose(Call& c) {
    if (c.n == 0 || c.pos[0].isNone()) return c.give(turnedRound(c.m, itself(c)));
    const Value         a = itself(c);
    std::vector<size_t> order;
    for (long long k : shapeOf(c)) order.push_back(axisIn(k, arrayOf(a).shape.size()));
    std::vector<size_t> once = order;
    std::sort(once.begin(), once.end());
    if (order.size() != arrayOf(a).shape.size() || std::unique(once.begin(), once.end()) != once.end()) wrong("ValueError", "axes don't match array");
    return c.give(rolledAxes(c.m, a, order));
}
Did aFlatten(Call& c) {
    const Value flat = intoShape(c, itself(c), {-1}, otherWay(c, 0));
    return c.give(arrayOf(flat).all == arrayOf(itself(c)).all ? recast(c.m, arrayOf(flat), arrayOf(flat).kind) : flat);
}
Did aAsType(Call& c) {
    const Value a = itself(c);
    const Number  k = kindIn(c, 0, "dtype", Number::F64);
    if (isGiven(c.get(0, "dtype")) && k == arrayOf(a).kind && !c.yes(99, "copy", true)) return c.give(c.self);
    const Value r = recast(c.m, arrayOf(a), k);
    return c.give(c.self.is(Sort::Array) && !arrayOf(c.self).single ? r : settled(c.m, r));
}
Did aToFile(Call& c) {  // a.tofile("name"), a.tofile(f)
    const Value write = c.m.globals[static_cast<size_t>(c.m.name("_numpy:_tofile"))];
    if (write.nothing()) wrong("OSError", "a.tofile() needs 'import numpy'");
    return c.m.callNow(c.f, write, {itself(c), neededIn(c, 0, "fid")}, c.out) ? Did::Done : Did::Raise;
}
Value plainNumber(Machine& m, Number k, const char* at) {
    if (isPair(k)) return numberAt(m, k, at);
    if (isWhole(k)) {
        Big x;
        return take(k, at, 0, 1, &x), k == Number::Bool ? Value::of(x != 0) : Value::of(x);
    }
    double x;
    return take(k, at, 0, 1, &x), Value::of(x);
}
Value nested(Machine& m, const Array& a, size_t axis, const char* at) {
    if (axis == a.shape.size()) return plainNumber(m, a.kind, at);
    std::vector<Value> v;
    v.reserve(static_cast<size_t>(a.shape[axis]));
    for (long long i = 0; i < a.shape[axis]; ++i) v.push_back(nested(m, a, axis + 1, at + i * a.steps[axis]));
    return m.list(std::move(v));
}
Did aToList(Call& c) {
    const Value a = itself(c);
    c.m.hold(static_cast<size_t>(arrayOf(a).count()) * sizeof(Value)), c.m.toil(static_cast<size_t>(arrayOf(a).count()) * 16);
    return c.give(nested(c.m, arrayOf(a), 0, arrayOf(a).at()));
}
Did aToBytes(Call& c) { return c.give(c.m.data(c.m.rawOfArray(itself(c)), Bytes::Fixed)); }
Did aItem(Call& c) {
    const Value a = itself(c);
    if (c.n == 0) {
        if (arrayOf(a).count() != 1) wrong("ValueError", "can only convert an array of size 1 to a Python scalar");
        return c.give(plainNumber(c.m, arrayOf(a).kind, arrayOf(a).at()));
    }
    const Value at = c.n == 1 ? c.pos[0] : c.m.list(std::vector<Value>(c.pos, c.pos + c.n), Sort::Tuple);
    const Value r  = asArray(c.m, arrayItem(c.m, c.n == 1 && at.whole() ? reshaped(c.m, a, {-1}) : a, at));
    if (arrayOf(r).count() != 1) wrong("ValueError", "incorrect number of indices for array");
    return c.give(plainNumber(c.m, arrayOf(r).kind, arrayOf(r).at()));
}
Did aFill(Call& c) { return copyInto(c.m, arrayOf(itself(c)), neededIn(c, 0, "value")), c.nothing(); }
Did aSort(Call& c) {
    const Value a = itself(c);
    if (!arrayOf(a).open) wrong("ValueError", "sort array is read-only");
    if (arrayOf(a).shape.empty()) wrong("numpy.exceptions.AxisError", "axis -1 is out of bounds for array of dimension 0");
    sorted(c.m, a, oneAxis(c, 0, "axis", arrayOf(a).shape.size(), -1), false, &arrayOf(a));
    return c.nothing();
}
Did aView(Call& c) {  // the same bytes as numbers of another kind
    const Value  x = itself(c);
    const Array& a = arrayOf(x);
    const Number   k = kindIn(c, 0, "dtype", a.kind);
    Shape        shape = a.shape, steps = a.steps;
    if (sizeOf(k) != sizeOf(a.kind)) {
        if (shape.empty()) wrong("ValueError", "Changing the dtype of a 0d array is only supported if the itemsize is unchanged");
        if (steps.back() != sizeOf(a.kind) && shape.back() != 1) wrong("ValueError", "To change to a dtype of a different size, the last axis must be contiguous");
        const long long bytes = shape.back() * sizeOf(a.kind);
        if (bytes % sizeOf(k) != 0) wrong("ValueError", "When changing to a larger dtype, its size must be a divisor of the total size in bytes of the last axis of the array.");
        shape.back() = bytes / sizeOf(k), steps.back() = sizeOf(k);
    }
    const Value r = lookAt(c.m, a, std::move(shape), std::move(steps), a.from);
    return arrayOf(r).kind = k, c.give(r);
}
Did fDiagonal(Call& c) {  // diagonal(a, offset=0, axis1=0, axis2=1)
    const Value     x = arrayIn(c, 0, "a");
    const Array&    a = arrayOf(x);
    const long long off = c.whole(1, "offset", 0);
    if (a.shape.size() < 2) wrong("ValueError", "diag requires an array of at least two dimensions");
    const size_t p = oneAxis(c, 2, "axis1", a.shape.size(), 0), q = oneAxis(c, 3, "axis2", a.shape.size(), 1);
    if (p == q) wrong("ValueError", "axis1 and axis2 cannot be the same");
    Shape shape, steps;
    for (size_t k = 0; k < a.shape.size(); ++k)
        if (k != p && k != q) shape.push_back(a.shape[k]), steps.push_back(a.steps[k]);
    const long long n = std::max(0ll, std::min(a.shape[p] + std::min(0ll, off), a.shape[q] - std::max(0ll, off)));
    shape.push_back(n), steps.push_back(a.steps[p] + a.steps[q]);
    const Value r = lookAt(c.m, a, std::move(shape), std::move(steps), n ? a.from + (off < 0 ? -off * a.steps[p] : off * a.steps[q]) : a.from);
    return arrayOf(r).open = false, c.give(r);
}
Did fTrace(Call& c) {
    if (const Did did = fDiagonal(c); did != Did::Done) return did;
    const Value d = c.out;
    return c.give(settled(c.m, sumOf(c.m, d, {arrayOf(d).shape.size() - 1}, false, false)));
}

const struct {
    const char* name;
    NativeFn    fn;
} kMethods[] = {
    {"sum", own<fSum<false>>}, {"prod", own<fSum<true>>}, {"mean", own<fMean>}, {"std", own<fSpread<true>>}, {"var", own<fSpread<false>>}, {"min", own<fMost<true>>}, {"max", own<fMost<false>>},
    {"argmin", own<fWhere<true>>}, {"argmax", own<fWhere<false>>}, {"all", own<fCount<cAll>>}, {"any", own<fCount<cAny>>}, {"cumsum", own<fCumulative<false>>}, {"cumprod", own<fCumulative<true>>},
    {"round", own<fAround>}, {"clip", own<fClip>}, {"dot", own<fDot>}, {"ravel", own<fRavel>}, {"swapaxes", own<fSwapaxes>}, {"squeeze", own<fSqueeze>}, {"repeat", own<fRepeat>}, {"take", own<fTake>},
    {"nonzero", own<fNonzero>}, {"argsort", own<fSort<true>>}, {"searchsorted", own<fSearchsorted>}, {"diagonal", own<fDiagonal>}, {"trace", own<fTrace>}, {"copy", own<fCopy>},
    {"conj", own<oneOf<one("conjugate")>>}, {"conjugate", own<oneOf<one("conjugate")>>}, {"reshape", aReshape}, {"tofile", aToFile}, {"transpose", aTranspose}, {"flatten", aFlatten}, {"astype", aAsType}, {"tolist", aToList}, {"tobytes", aToBytes},
    {"item", aItem}, {"fill", aFill}, {"sort", aSort}, {"view", aView},
};

}  // namespace

// ---- For the machine ----------------------------------------------------------------------------------------------------------------------
NativeFn arrayMethod(const std::string& name) {
    for (const auto& k : kMethods)
        if (name == k.name) return k.fn;
    return nullptr;
}
void arrayMethodNames(std::vector<std::string>& names) {
    for (const auto& k : kMethods) names.push_back(k.name);
    for (const char* k : {"T", "dtype", "flags", "flat", "imag", "itemsize", "nbytes", "ndim", "real", "shape", "size", "strides"}) names.push_back(k);
}
NativeFn partOfFunction(NativeFn of, const std::string& name) {  // np.maximum.reduce
    for (const auto& k : kTwos)
        if (k.fn == of) return name == "reduce" ? k.reduce : name == "accumulate" ? k.accumulate : name == "outer" ? k.outer : name == "at" ? k.at : nullptr;
    return nullptr;
}
bool arrayAttribute(Machine& m, const Value& of, const std::string& n, Value& out) {
    const auto tuple = [&](const Shape& s) {
        std::vector<Value> v;
        for (long long k : s) v.push_back(Value::of(k));
        return m.list(std::move(v), Sort::Tuple);
    };
    if (of.is(Sort::Dtype)) {
        const Number        k = static_cast<Dtype*>(of.o)->kind;
        const std::string is = k == Number::Bool ? "b" : belongs(k, "unsignedinteger") ? "u" : isWhole(k) ? "i" : isReal(k) ? "f" : "c";
        if (n == "name") return out = m.str(nameOf(k)), true;
        if (n == "kind") return out = m.str(is), true;
        if (n == "itemsize") return out = Value::of(sizeOf(k)), true;
        if (n == "type") return out = kindItself(m, k), true;
        if (n == "str") return out = m.str((sizeOf(k) == 1 ? "|" : "<") + is + std::to_string(sizeOf(k))), true;
        return false;
    }
    if (n == "dtype") return out = dtypeOf(m, of.is(Sort::Array) ? arrayOf(of).kind : of.kind), true;
    if (n == "shape" && !of.is(Sort::Array)) return out = tuple({}), true;
    if (n != "shape" && n != "ndim" && n != "size" && n != "itemsize" && n != "nbytes" && n != "strides" && n != "T" && n != "mT" && n != "real" && n != "imag" && n != "flat" && n != "flags" && n != "data" && n != "base") return false;
    const Value  held = asArray(m, of);
    const Array& a    = arrayOf(held);
    if (a.plain) {
        Pair x;
        if (n != "real" && n != "imag") return false;
        return take(a.kind, a.at(), 0, 1, &x), out = Value::of(n == "real" ? x.real() : x.imag()), true;
    }
    if (n == "shape") return out = tuple(a.shape), true;
    if (n == "strides") return out = tuple(a.steps), true;
    if (n == "ndim") return out = Value::of(static_cast<long long>(a.shape.size())), true;
    if (n == "size") return out = Value::of(a.count()), true;
    if (n == "itemsize") return out = Value::of(sizeOf(a.kind)), true;
    if (n == "nbytes") return out = Value::of(a.count() * sizeOf(a.kind)), true;
    if (n == "T") return out = of.is(Sort::Array) ? turnedRound(m, held) : of, true;
    if (n == "mT") {
        if (a.shape.size() < 2) wrong("ValueError", "matrix transpose with ndim < 2 is undefined");
        std::vector<size_t> order(a.shape.size());
        std::iota(order.begin(), order.end(), size_t{0});
        std::swap(order[order.size() - 1], order[order.size() - 2]);
        return out = rolledAxes(m, held, order), true;
    }
    if (n == "real" || n == "imag") return out = settled(m, partOf(m, held, n == "imag")), true;
    if (n == "flat") return out = reshaped(m, held, {-1}), true;
    if (n == "flags") {
        Class* const    c    = m.make<Class>();
        const Value     cls  = Value::of(static_cast<Object*>(c));
        Instance* const f    = m.make<Instance>();
        out                  = Value::of(static_cast<Object*>(f));
        const bool rows = dense(a), columns = dense(arrayOf(turnedRound(m, held)));
        c->name = "flagsobj", f->cls = cls;
        const std::pair<const char*, bool> kAll[] = {{"c_contiguous", rows}, {"f_contiguous", columns}, {"contiguous", rows}, {"forc", rows || columns}, {"owndata", a.all.use_count() <= 1}, {"writeable", a.open}, {"aligned", true}};
        for (const auto& k : kAll) f->attrs.emplace_back(m.name(k.first), Value::of(k.second));
        return true;
    }
    if (n == "base") return out = Value::none(), true;
    if (!dense(a)) wrong("BufferError", "memoryview: underlying buffer is not contiguous");
    Bytes* const b = m.make<Bytes>(std::string(), Bytes::View);  // data: its bytes, not a copy of them
    b->all = a.all, b->from = static_cast<size_t>(a.from), b->most = static_cast<size_t>(a.count() * sizeOf(a.kind)), b->open = a.open;
    return out = Value::of(static_cast<Object*>(b)), true;
}
bool arraySetAttribute(Machine& m, const Value& of, const std::string& n, const Value& to) {
    Array& a = arrayOf(of);
    if (n == "shape") {
        const Value r = reshaped(m, of, shapeIn(m, to));
        if (arrayOf(r).all != a.all) wrong("AttributeError", "Incompatible shape for in-place modification. Use `.reshape()` to make a copy with the desired shape.");
        a.shape = arrayOf(r).shape, a.steps = arrayOf(r).steps;
        return true;
    }
    if (n == "real" || n == "imag" || n == "flat") return copyInto(m, n == "flat" ? a : arrayOf(partOf(m, of, n == "imag")), to), true;
    return false;
}
bool isArrayType(const std::string& type, const Value& v) {
    const std::string t = type.compare(0, 6, "numpy.") == 0 ? type.substr(6) : type;
    if (t == "ndarray") return v.is(Sort::Array) && !arrayOf(v).single;
    if (t == "dtype") return v.is(Sort::Dtype);
    if (v.is(Sort::Array)) return arrayOf(v).single && belongs(arrayOf(v).kind, t);
    return v.t > Value::tObject && belongs(v.kind, t);
}

namespace {

template <size_t... I> void addOnes(std::vector<Entry>& all, std::index_sequence<I...>) { (all.push_back({kOnes[I].name, oneOf<I>, 0, 0}), ...); }
const std::vector<Entry>& numpyEntries() {
    static const std::vector<Entry> kAll = [] {
        std::vector<Entry> all = {
            {"pi", nullptr, kHalfTurn, 'd'}, {"e", nullptr, 2.71828182845904523536, 'd'}, {"euler_gamma", nullptr, 0.57721566490153286061, 'd'}, {"inf", nullptr, std::numeric_limits<double>::infinity(), 'd'}, {"nan", nullptr, std::nan(""), 'd'},
            {"array", fArray, 0, 0}, {"asarray", fAsArray, 0, 0}, {"asanyarray", fAsArray, 0, 0}, {"ascontiguousarray", fDense, 0, 0}, {"copy", fCopy, 0, 0}, {"zeros", fFilled<0>, 0, 0}, {"empty", fFilled<0>, 0, 0}, {"ones", fFilled<1>, 0, 0},
            {"zeros_like", fLike<0>, 0, 0}, {"empty_like", fLike<0>, 0, 0}, {"ones_like", fLike<1>, 0, 0}, {"full", fFull, 0, 0}, {"full_like", fFullLike, 0, 0}, {"arange", fArange, 0, 0}, {"linspace", fLinspace, 0, 0}, {"eye", fEye, 0, 0},
            {"frombuffer", fFromBuffer, 0, 0}, {"abs", fAbs, 0, 0}, {"absolute", fAbs, 0, 0}, {"negative", fNegative, 0, 0}, {"positive", fPositive, 0, 0}, {"invert", fInvert, 0, 0}, {"bitwise_not", fInvert, 0, 0}, {"around", fAround, 0, 0}, {"round", fAround, 0, 0},
            {"real", fPart<false>, 0, 0}, {"imag", fPart<true>, 0, 0}, {"divmod", fDivmod, 0, 0}, {"sum", fSum<false>, 0, 0}, {"prod", fSum<true>, 0, 0}, {"mean", fMean, 0, 0}, {"std", fSpread<true>, 0, 0}, {"var", fSpread<false>, 0, 0},
            {"min", fMost<true>, 0, 0}, {"amin", fMost<true>, 0, 0}, {"max", fMost<false>, 0, 0}, {"amax", fMost<false>, 0, 0}, {"argmin", fWhere<true>, 0, 0}, {"argmax", fWhere<false>, 0, 0}, {"all", fCount<cAll>, 0, 0}, {"any", fCount<cAny>, 0, 0},
            {"count_nonzero", fCount<cCount>, 0, 0}, {"cumsum", fCumulative<false>, 0, 0}, {"cumprod", fCumulative<true>, 0, 0}, {"reshape", fReshape, 0, 0}, {"ravel", fRavel, 0, 0}, {"transpose", fTranspose, 0, 0}, {"swapaxes", fSwapaxes, 0, 0},
            {"moveaxis", fMoveaxis, 0, 0}, {"expand_dims", fExpandDims, 0, 0}, {"squeeze", fSqueeze, 0, 0}, {"flip", fFlip, 0, 0}, {"broadcast_to", fBroadcastTo, 0, 0}, {"concatenate", fConcatenate, 0, 0}, {"stack", fStack, 0, 0}, {"repeat", fRepeat, 0, 0},
            {"nonzero", fNonzero, 0, 0}, {"where", fChoose, 0, 0}, {"sort", fSort<false>, 0, 0}, {"argsort", fSort<true>, 0, 0}, {"searchsorted", fSearchsorted, 0, 0}, {"unique", fUnique, 0, 0}, {"take", fTake, 0, 0}, {"clip", fClip, 0, 0},
            {"bincount", fBincount, 0, 0}, {"interp", fInterp, 0, 0}, {"dot", fDot, 0, 0}, {"einsum", fEinsum, 0, 0}, {"diagonal", fDiagonal, 0, 0}, {"trace", fTrace, 0, 0}, {"issubdtype", fIsSubdtype, 0, 0},
            {"set_printoptions", fSetPrint, 0, 0}, {"get_printoptions", fGetPrint, 0, 0}, {"array2string", fArrayText<false>, 0, 0}, {"array_str", fArrayText<false>, 0, 0}, {"array_repr", fArrayText<true>, 0, 0}};
        addOnes(all, std::make_index_sequence<kOneCount>{});
        for (const auto& k : kTwos) all.push_back({k.name, k.fn, 0, 0});
        // Other names for the same.
        static const char* const kAlso[][2] = {{"asin", "arcsin"}, {"acos", "arccos"}, {"atan", "arctan"}, {"asinh", "arcsinh"}, {"acosh", "arccosh"}, {"atanh", "arctanh"}, {"atan2", "arctan2"}, {"rad2deg", "degrees"}, {"deg2rad", "radians"},
                                               {"conj", "conjugate"}, {"fix", "trunc"}, {"true_divide", "divide"}, {"mod", "remainder"}, {"pow", "power"}, {"concat", "concatenate"}, {"permute_dims", "transpose"}, {"bitwise_invert", "invert"}};
        for (const auto& k : kAlso) {
            Entry e = *std::find_if(all.begin(), all.end(), [&](const Entry& x) { return std::strcmp(x.name, k[1]) == 0; });
            e.name  = k[0];
            all.push_back(e);
        }
        return all;
    }();
    return kAll;
}
const std::vector<Entry>& ulabEntries() {  // what ulab has of it
    static const std::vector<Entry> kAll = [] {
        std::vector<Entry> all;
        for (const char* name : {"pi", "e", "inf", "nan", "array", "asarray", "zeros", "zeros_like", "ones", "ones_like", "empty", "full", "arange", "linspace", "eye", "frombuffer", "around", "sum", "mean", "std", "min", "max", "argmin", "argmax",
                                 "all", "any", "flip", "concatenate", "where", "nonzero", "sort", "argsort", "take", "clip", "bincount", "interp", "dot", "trace", "set_printoptions", "get_printoptions", "maximum", "minimum", "equal", "not_equal",
                                 "arctan2", "left_shift", "right_shift", "bitwise_and", "bitwise_or", "bitwise_xor", "sqrt", "exp", "expm1", "log", "log2", "log10", "sin", "cos", "tan", "sinh", "cosh", "tanh", "degrees", "radians", "floor", "ceil",
                                 "isfinite", "isinf", "real", "imag", "conjugate"})
            all.push_back(*std::find_if(numpyEntries().begin(), numpyEntries().end(), [&](const Entry& e) { return std::strcmp(e.name, name) == 0; }));
        static const char* const kOwn[][2] = {{"asin", "arcsin"}, {"acos", "arccos"}, {"atan", "arctan"}, {"asinh", "arcsinh"}, {"acosh", "arccosh"}, {"atanh", "arctanh"}, {"median", nullptr}};
        for (const auto& k : kOwn)
            if (k[1]) all.push_back(*std::find_if(numpyEntries().begin(), numpyEntries().end(), [&](const Entry& e) { return std::strcmp(e.name, k[0]) == 0; }));
        return all;
    }();
    return kAll;
}

}  // namespace

const std::vector<Entry>& arrayEntries(bool ofUlab) { return ofUlab ? ulabEntries() : numpyEntries(); }

// What a module has beside its functions: np.newaxis, np.float32, np.integer.
bool arrayModule(Machine& m, const std::string& n, Value& out) {
    if (n == "newaxis") return out = Value::none(), true;
    if (n == "ndarray") return out = function(m, fNoMaker, "numpy.ndarray"), true;
    if (n == "dtype") return out = function(m, fDtype, "numpy.dtype"), true;
    if (n == "__version__") return out = m.str(m.single() ? "6.5.3" : "2.2.4"), true;
    static const char* const kGroups[] = {"numpy.generic", "numpy.number", "numpy.integer", "numpy.signedinteger", "numpy.unsignedinteger", "numpy.inexact", "numpy.floating", "numpy.complexfloating"};
    for (const char* k : kGroups)
        if (n == k + 6) return out = function(m, fNoMaker, k), true;
    static const char* const kNo[] = {"int", "float", "complex", "float_"};  // (numpy has done away with these names)
    Number                     k;
    const bool               old = std::any_of(std::begin(kNo), std::end(kNo), [&](const char* x) { return n == x; });
    if (m.single() ? n == "float" || n == "bool" || ((n[0] == 'i' || n[0] == 'u') && n.size() > 3) : n.size() > 3 && !old)
        if (kindNamed(n, k)) return out = kindItself(m, m.single() && n == "float" ? Number::F32 : k), true;
    return false;
}
void arrayModuleNames(std::vector<std::string>& names) {
    for (const char* k : {"newaxis", "ndarray", "dtype", "bool", "int8", "int16", "int32", "int64", "uint8", "uint16", "uint32", "uint64", "float16", "float32", "float64", "complex64", "complex128", "number", "integer", "floating"}) names.push_back(k);
}
std::string Machine::rawOfArray(const Value& v) {
    const Value  a = densely(*this, v);
    const Array& x = arrayOf(a);
    toil(static_cast<size_t>(x.count() * sizeOf(x.kind)));
    return std::string(x.at(), static_cast<size_t>(x.count() * sizeOf(x.kind)));
}

}  // namespace ckt
