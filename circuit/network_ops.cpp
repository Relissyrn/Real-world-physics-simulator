// =============================================================================
//  circuit/network_ops.cpp  -  layers that work on each number by itself, or move numbers
// =============================================================================
//  The names and rules are those of ONNX (onnx.ai/onnx/operators). Every kind of number is
//  worked on as a double or as a whole number of 64 bits, a block at a time; only what large
//  networks do most often, with 32-bit floats, has a way of its own.
// =============================================================================
#include "network.hpp"
#include "network_curves.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <numeric>
#include <random>

namespace ckt {
namespace {

constexpr double kNan = std::numeric_limits<double>::quiet_NaN(), kInf = std::numeric_limits<double>::infinity(), kPi = 3.14159265358979323846;

size_t sizeIn(const Tensor& t) { return static_cast<size_t>(sizeOf(t.kind)); }
double steps(const Tensor& t) { return static_cast<double>(t.count()); }
Tensor scalar(Number k, double x) {
    Tensor r(k, {});
    return put(k, r.at(), 0, 1, &x), r;
}
double firstOf(const Tensor& t) {
    double x = 0.0;
    if (t.count() > 0) take(t.kind, t.at(), 0, 1, &x);
    return x;
}

// ---- One number at a time ----------------------------------------------------------------------------------------------------------------------
template <class F> void eachReal(Pass& o, const Tensor& a, Number gives, double heavy, F f) {
    Tensor&      r = o.make(0, gives, a.shape);
    const size_t n = static_cast<size_t>(a.count());
    o.work.steps += static_cast<double>(n) * heavy;
    if (a.kind == Number::F32 && gives == Number::F32) {
        const float* const x = a.as<float>();
        float* const       y = r.as<float>();
        return shareRows(n, 6.0 * heavy * static_cast<double>(n), [&](size_t i, size_t to) { for (; i < to; ++i) y[i] = static_cast<float>(f(static_cast<double>(x[i]))); });
    }
    const size_t from = sizeIn(a), to = static_cast<size_t>(sizeOf(gives));
    for (size_t i = 0; i < n; i += kBlock) {
        double       v[kBlock];
        const size_t some = std::min(kBlock, n - i);
        take(a.kind, a.at() + i * from, static_cast<long long>(from), some, v);
        for (size_t j = 0; j < some; ++j) v[j] = f(v[j]);
        put(gives, r.at() + i * to, static_cast<long long>(to), some, v);
    }
}
// Those that can be worked out in pairs (network_curves.hpp); numbers of other kinds go the long way.
template <class P, class F> void eachPair(Pass& o, const Tensor& a, double heavy, P pair, F f) {
    if (a.kind != Number::F32) return eachReal(o, a, a.kind, heavy, f);
    Tensor& r = o.make(0, a.kind, a.shape);
    o.work.steps += steps(a) * heavy;
    shareRows(static_cast<size_t>(a.count()), std::max(6.0, heavy) * steps(a), [&](size_t i, size_t to) { inPairs(a.as<float>() + i, r.as<float>() + i, to - i, pair); });
}
__m128d between(__m128d x, double low, double high) { return _mm_max_pd(both(low), _mm_min_pd(x, both(high))); }
__m128d choose(__m128d mask, __m128d yes, __m128d no) { return _mm_or_pd(_mm_and_pd(mask, yes), _mm_andnot_pd(mask, no)); }
__m128d below(__m128d x) { return _mm_cmplt_pd(x, both(0.0)); }
template <class F> void eachWhole(Pass& o, const Tensor& a, Number gives, F f) {
    Tensor&      r = o.make(0, gives, a.shape);
    const size_t n = static_cast<size_t>(a.count()), from = sizeIn(a), to = static_cast<size_t>(sizeOf(gives));
    o.work.steps += static_cast<double>(n);
    for (size_t i = 0; i < n; i += kBlock) {
        Big          v[kBlock];
        const size_t some = std::min(kBlock, n - i);
        take(a.kind, a.at() + i * from, static_cast<long long>(from), some, v);
        for (size_t j = 0; j < some; ++j) v[j] = static_cast<Big>(f(v[j]));
        put(gives, r.at() + i * to, static_cast<long long>(to), some, v);
    }
}
void between(Pass& o, const Tensor& a, float low, float high) {  // floating-point numbers of 32 bits
    Tensor& r = o.make(0, Number::F32, a.shape);
    o.work.steps += steps(a);
    shareRows(static_cast<size_t>(a.count()), 2.0 * steps(a), [&](size_t i, size_t to) { clip(to - i, a.as<float>() + i, low, high, r.as<float>() + i); });
}
double evenly(double x) { return std::nearbyint(x); }  // (halves go to the even neighbour)
double curve(int which, double x) {
    switch (which) {
        case 0: return std::fabs(x);
        case 1: return std::acos(x);
        case 2: return std::acosh(x);
        case 3: return std::asin(x);
        case 4: return std::asinh(x);
        case 5: return std::atan(x);
        case 6: return std::atanh(x);
        case 7: return std::ceil(x);
        case 8: return std::cos(x);
        case 9: return std::cosh(x);
        case 10: return std::erf(x);
        case 11: return std::exp(x);
        case 12: return std::floor(x);
        case 13: return std::log(x);
        case 14: return -x;
        case 15: return 1.0 / x;
        case 16: return evenly(x);
        case 17: return 1.0 / (1.0 + std::exp(-x));
        case 18: return x > 0.0 ? 1.0 : x < 0.0 ? -1.0 : x;
        case 19: return std::sin(x);
        case 20: return std::sinh(x);
        case 21: return std::sqrt(x);
        case 22: return std::tan(x);
        case 23: return std::tanh(x);
        case 24: return x < 0.0 ? 0.0 : x;                       // Relu (a NaN stays one)
        case 25: return x > 30.0 ? x + std::log1p(std::exp(-x)) : std::log1p(std::exp(x));  // Softplus
        case 26: return x / (1.0 + std::fabs(x));                // Softsign
        case 27: return x * std::max(0.0, std::min(1.0, x / 6.0 + 0.5));  // HardSwish
        case 28: return x * std::tanh(std::log1p(std::exp(x)));  // Mish
        default: return x;
    }
}
template <int which, int heavy> void oCurve(Pass& o) {
    const Tensor& a = o.at(0);
    if (isWhole(a.kind) && (which == 0 || which == 14 || which == 18 || which == 24)) return eachWhole(o, a, a.kind, [](Big x) { return which == 14 ? -x : which == 18 ? (x > 0) - (x < 0) : x < 0 ? (which == 0 ? -x : Big{0}) : x; });
    if (a.kind == Number::F32 && which == 24) return between(o, a, 0.0f, std::numeric_limits<float>::infinity());
    const auto exact = [](double x) { return curve(which, x); };
    if constexpr (which == 10) eachPair(o, a, heavy, erfOf, exact);
    else if constexpr (which == 11) eachPair(o, a, heavy, expOf, exact);
    else if constexpr (which == 17) eachPair(o, a, heavy, sigmoidOf, exact);
    else if constexpr (which == 23) eachPair(o, a, heavy, tanhOf, exact);
    else if constexpr (which == 27) eachPair(o, a, heavy, [](__m128d x) { return _mm_mul_pd(x, between(_mm_add_pd(_mm_div_pd(x, both(6.0)), both(0.5)), 0.0, 1.0)); }, exact);
    else eachReal(o, a, a.kind, heavy, exact);
}
void oLeaky(Pass& o) {
    const double by = o.number("alpha", 0.01);
    eachPair(o, o.at(0), 1, [=](__m128d x) { return choose(below(x), _mm_mul_pd(x, both(by)), x); }, [=](double x) { return x < 0.0 ? x * by : x; });
}
void oElu(Pass& o) {
    const double a = o.number("alpha", 1.0);
    eachPair(o, o.at(0), 12, [=](__m128d x) { return choose(below(x), _mm_mul_pd(both(a), powerOf(x).minusOne()), x); }, [=](double x) { return x < 0.0 ? a * std::expm1(x) : x; });
}
void oCelu(Pass& o) {
    const double a = o.number("alpha", 1.0);
    eachReal(o, o.at(0), o.at(0).kind, 12, [=](double x) { return std::max(0.0, x) + std::min(0.0, a * std::expm1(x / a)); });
}
void oSelu(Pass& o) {
    const double a = o.number("alpha", 1.67326319217681884765625), g = o.number("gamma", 1.05070102214813232421875);
    eachReal(o, o.at(0), o.at(0).kind, 12, [=](double x) { return g * (x > 0.0 ? x : a * std::expm1(x)); });
}
void oHardSigmoid(Pass& o) {
    const double a = o.number("alpha", 0.2), b = o.number("beta", 0.5);
    eachPair(o, o.at(0), 2, [=](__m128d x) { return between(_mm_add_pd(_mm_mul_pd(both(a), x), both(b)), 0.0, 1.0); }, [=](double x) { return std::max(0.0, std::min(1.0, a * x + b)); });
}
void oThresholded(Pass& o) {
    const double a = o.number("alpha", 1.0);
    eachReal(o, o.at(0), o.at(0).kind, 1, [=](double x) { return x > a ? x : 0.0; });
}
void oShrink(Pass& o) {
    const double l = o.number("lambd", 0.5), b = o.number("bias", 0.0);
    eachReal(o, o.at(0), o.at(0).kind, 1, [=](double x) { return x < -l ? x + b : x > l ? x - b : 0.0; });
}
void oGelu(Pass& o) {
    const auto half = [](__m128d x, __m128d y) { return _mm_mul_pd(_mm_mul_pd(both(0.5), x), _mm_add_pd(both(1.0), y)); };
    if (o.word("approximate", "none") == "tanh")
        return eachPair(o, o.at(0), 15, [=](__m128d x) { return half(x, tanhOf(_mm_mul_pd(both(std::sqrt(2.0 / kPi)), _mm_mul_pd(x, _mm_add_pd(both(1.0), _mm_mul_pd(both(0.044715), _mm_mul_pd(x, x))))))); },
                        [](double x) { return 0.5 * x * (1.0 + std::tanh(std::sqrt(2.0 / kPi) * (x + 0.044715 * x * x * x))); });
    eachPair(o, o.at(0), 15, [=](__m128d x) { return half(x, erfOf(_mm_mul_pd(x, both(std::sqrt(0.5))))); }, [](double x) { return 0.5 * x * std::erfc(-x / std::sqrt(2.0)); });
}
void oSwish(Pass& o) {
    const double a = o.number("alpha", 1.0);
    eachPair(o, o.at(0), 12, [=](__m128d x) { return _mm_mul_pd(x, sigmoidOf(_mm_mul_pd(both(a), x))); }, [=](double x) { return x / (1.0 + std::exp(-a * x)); });
}
void oClip(Pass& o) {
    const Tensor& a = o.at(0);
    if (isWhole(a.kind)) {
        const Big low = o.has(1) ? o.first(1) : std::numeric_limits<Big>::min(), high = o.has(2) ? o.first(2) : std::numeric_limits<Big>::max();
        return eachWhole(o, a, a.kind, [=](Big x) { return std::min(std::max(x, low), high); });
    }
    const double low = o.has(1) ? firstOf(o.in[1]) : o.number("min", -kInf), high = o.has(2) ? firstOf(o.in[2]) : o.number("max", kInf);
    if (a.kind == Number::F32) return between(o, a, static_cast<float>(low), static_cast<float>(high));
    eachReal(o, a, a.kind, 1, [=](double x) { return x < low ? std::min(low, high) : x > high ? high : x; });
}
void oIsNan(Pass& o) {
    eachReal(o, o.at(0), Number::Bool, 1, [](double x) { return std::isnan(x) ? 1.0 : 0.0; });
}
void oIsInf(Pass& o) {
    const bool up = o.whole("detect_positive", 1) != 0, down = o.whole("detect_negative", 1) != 0;
    eachReal(o, o.at(0), Number::Bool, 1, [=](double x) { return std::isinf(x) && (x > 0.0 ? up : down) ? 1.0 : 0.0; });
}
void oNot(Pass& o) {
    eachWhole(o, o.at(0), Number::Bool, [](Big x) { return x == 0; });
}
void oBitNot(Pass& o) {
    eachWhole(o, o.at(0), o.at(0).kind, [](Big x) { return ~x; });
}
void oSame(Pass& o) { o.out.resize(1), o.out[0] = o.at(0); }
void oDropout(Pass& o) {
    const Tensor& a       = o.at(0);
    const bool    trained = o.has(2) && firstOf(o.in[2]) != 0.0;
    const double  ratio   = o.has(1) ? firstOf(o.in[1]) : o.number("ratio", 0.5);
    oSame(o);
    if (o.wants(1)) {
        Tensor& mask = o.make(1, o.set >= 10 ? Number::Bool : a.kind, a.shape);
        const Big one = 1;
        for (long long i = 0; i < a.count(); ++i) put(mask.kind, mask.at() + i * sizeOf(mask.kind), 0, 1, &one);
    }
    if (trained && ratio > 0.0) o.wrong("training is not done here");
}
bool castKind(long long to, Number& k) {  // the numbers of ONNX for the kinds
    static const std::pair<int, Number> kAll[] = {{1, Number::F32}, {2, Number::U8}, {3, Number::I8}, {4, Number::U16}, {5, Number::I16}, {6, Number::I32}, {7, Number::I64}, {9, Number::Bool},
                                                {10, Number::F16}, {11, Number::F64}, {12, Number::U32}, {13, Number::U64}, {14, Number::C64}, {15, Number::C128}};
    for (const auto& a : kAll)
        if (a.first == to) return k = a.second, true;
    return false;
}
Number kindTo(const Pass& o, const char* name, Number otherwise) {
    Number k = otherwise;
    if (const Attribute* const a = o.find(name); a && !castKind(a->i, k)) o.wrong("it would give a kind of numbers that the lab does not know (" + std::to_string(a->i) + ")");
    return k;
}
void oCast(Pass& o) {
    o.work.steps += steps(o.at(0));
    o.out.resize(1), o.out[0] = convert(o.at(0), kindTo(o, "to", Number::F32));
}
void oCastLike(Pass& o) {
    o.work.steps += steps(o.at(0));
    o.out.resize(1), o.out[0] = convert(o.at(0), o.at(1).kind);
}

// ---- Two numbers at a time ---------------------------------------------------------------------------------------------------------------------
Shape spreadOf(const Pass& o, const Shape& a, const Shape& b) {
    Shape r(std::max(a.size(), b.size()), 1);
    for (size_t k = 0; k < r.size(); ++k) {
        const long long x = k < a.size() ? a[a.size() - 1 - k] : 1, y = k < b.size() ? b[b.size() - 1 - k] : 1;
        if (x != y && x != 1 && y != 1) o.wrong("the shapes " + shapeText(a) + " and " + shapeText(b) + " do not fit together");
        r[r.size() - 1 - k] = x == 1 ? y : x;
    }
    return r;
}
template <class T, class R, class F> void pairs(const Tensor& a, const Tensor& b, Tensor& r, F f) {  // numbers of T are compared or joined as R
    goOver<3>(r.shape, {spreadTo(a.shape, r.shape, sizeIn(a)), spreadTo(b.shape, r.shape, sizeIn(b)), stepsOf(r.shape, sizeOf(r.kind))}, {a.at(), b.at(), r.at()},
              [&](const std::array<char*, 3>& at, const std::array<long long, 3>& step, size_t n) {
                  T x[kBlock], y[kBlock];
                  R z[kBlock];
                  take(a.kind, at[0], step[0], n, x), take(b.kind, at[1], step[1], n, y);
                  for (size_t i = 0; i < n; ++i) z[i] = static_cast<R>(f(x[i], y[i]));
                  put(r.kind, at[2], step[2], n, z);
              });
}
template <class F> void floatPairs(const Tensor& a, const Tensor& b, Tensor& r, F f) {
    goOver<3>(r.shape, {spreadTo(a.shape, r.shape, 4), spreadTo(b.shape, r.shape, 4), stepsOf(r.shape, 4)}, {a.at(), b.at(), r.at()}, [&](const std::array<char*, 3>& at, const std::array<long long, 3>& step, size_t n) {
        const float *x = reinterpret_cast<const float*>(at[0]), *y = reinterpret_cast<const float*>(at[1]);
        float*       z = reinterpret_cast<float*>(at[2]);
        if (step[0] == 4 && step[1] == 4) for (size_t i = 0; i < n; ++i) z[i] = f(x[i], y[i]);
        else if (step[0] == 4 && step[1] == 0) for (size_t i = 0; i < n; ++i) z[i] = f(x[i], *y);
        else if (step[0] == 0 && step[1] == 4) for (size_t i = 0; i < n; ++i) z[i] = f(*x, y[i]);
        else for (size_t i = 0; i < n; ++i) z[i] = f(x[static_cast<long long>(i) * step[0] / 4], y[static_cast<long long>(i) * step[1] / 4]);
    });
}
enum Two { tAdd, tSub, tMul, tDiv, tPow, tMod, tFMod, tMax, tMin, tAnd, tOr, tXor, tLeft, tRight, tEqual, tLess, tLessEqual, tGreater, tGreaterEqual, tBoth, tEither, tOneOf, tPrelu, tFloorDiv, tSquared };
Big wholeOfTwo(int op, Big x, Big y, bool noSign) {
    using U = unsigned long long;
    switch (op) {
        case tAdd: return static_cast<Big>(static_cast<U>(x) + static_cast<U>(y));
        case tSub: return static_cast<Big>(static_cast<U>(x) - static_cast<U>(y));
        case tMul: return static_cast<Big>(static_cast<U>(x) * static_cast<U>(y));
        case tDiv: return y == 0 ? 0 : noSign ? static_cast<Big>(static_cast<U>(x) / static_cast<U>(y)) : y == -1 ? static_cast<Big>(0 - static_cast<U>(x)) : x / y;
        case tFloorDiv: return y == 0 ? 0 : y == -1 ? static_cast<Big>(0 - static_cast<U>(x)) : x / y - ((x % y != 0) && ((x < 0) != (y < 0)));
        case tPow: return static_cast<Big>(std::pow(static_cast<double>(x), static_cast<double>(y)));
        case tMod: {
            if (y == 0 || y == -1) return 0;
            if (noSign) return static_cast<Big>(static_cast<U>(x) % static_cast<U>(y));
            const Big r = x % y;
            return r != 0 && (r < 0) != (y < 0) ? r + y : r;
        }
        case tFMod: return y == 0 || y == -1 ? 0 : x % y;
        case tMax: return noSign ? static_cast<Big>(std::max(static_cast<U>(x), static_cast<U>(y))) : std::max(x, y);
        case tMin: return noSign ? static_cast<Big>(std::min(static_cast<U>(x), static_cast<U>(y))) : std::min(x, y);
        case tAnd: return x & y;
        case tOr: return x | y;
        case tXor: return x ^ y;
        case tLeft: return y > 63 ? 0 : static_cast<Big>(static_cast<U>(x) << y);
        case tRight: return y > 63 ? 0 : static_cast<Big>(static_cast<U>(x) >> y);
        case tEqual: return x == y;
        case tLess: return noSign ? static_cast<U>(x) < static_cast<U>(y) : x < y;
        case tLessEqual: return noSign ? static_cast<U>(x) <= static_cast<U>(y) : x <= y;
        case tGreater: return noSign ? static_cast<U>(x) > static_cast<U>(y) : x > y;
        case tGreaterEqual: return noSign ? static_cast<U>(x) >= static_cast<U>(y) : x >= y;
        case tBoth: return x && y;
        case tEither: return x || y;
        case tOneOf: return !x != !y;
        case tPrelu: return x < 0 ? x * y : x;
        case tSquared: return (x - y) * (x - y);
        default: return 0;
    }
}
double realOfTwo(int op, double x, double y) {
    switch (op) {
        case tAdd: return x + y;
        case tSub: return x - y;
        case tMul: return x * y;
        case tDiv: return x / y;
        case tFloorDiv: return std::floor(x / y);
        case tPow: return std::pow(x, y);
        case tMod: {
            const double r = std::fmod(x, y);
            return r != 0.0 && (r < 0.0) != (y < 0.0) ? r + y : r;
        }
        case tFMod: return std::fmod(x, y);
        case tMax: return std::isnan(x) || std::isnan(y) ? kNan : std::max(x, y);
        case tMin: return std::isnan(x) || std::isnan(y) ? kNan : std::min(x, y);
        case tEqual: return x == y;
        case tLess: return x < y;
        case tLessEqual: return x <= y;
        case tGreater: return x > y;
        case tGreaterEqual: return x >= y;
        case tPrelu: return x < 0.0 ? x * y : x;
        case tSquared: return (x - y) * (x - y);
        default: return kNan;
    }
}
Tensor joined2(Pass& o, int op, const Tensor& a, const Tensor& b) {
    const bool tests = (op >= tEqual && op <= tOneOf);
    Tensor     r(tests ? Number::Bool : a.kind, spreadOf(o, a.shape, b.shape));
    o.work.steps += steps(r) * (op == tPow || op == tFMod || op == tMod ? 15.0 : 1.0);
    if (isPair(a.kind)) o.wrong("complex numbers are not worked on here");
    if (a.kind == Number::F32 && b.kind == Number::F32 && op <= tDiv) {
        switch (op) {
            case tAdd: floatPairs(a, b, r, [](float x, float y) { return x + y; }); break;
            case tSub: floatPairs(a, b, r, [](float x, float y) { return x - y; }); break;
            case tMul: floatPairs(a, b, r, [](float x, float y) { return x * y; }); break;
            default: floatPairs(a, b, r, [](float x, float y) { return x / y; }); break;
        }
    } else if (isWhole(a.kind) && isWhole(b.kind)) {
        const bool noSign = a.kind == Number::U64;
        pairs<Big, Big>(a, b, r, [=](Big x, Big y) { return wholeOfTwo(op, x, y, noSign); });
    } else if (isWhole(r.kind)) {
        pairs<double, Big>(a, b, r, [=](double x, double y) { return realOfTwo(op, x, y); });
    } else {
        pairs<double, double>(a, b, r, [=](double x, double y) { return realOfTwo(op, x, y); });
    }
    return r;
}
template <int op> void oTwo(Pass& o) {
    const Tensor &a = o.at(0), b = o.at(1);
    o.out.resize(1);
    if (o.set < 7 && b.axes() < a.axes() && o.find("axis")) {  // (older models tell where the second one's axes lie)
        Shape        s(a.axes(), 1);
        const size_t from = axisOf(o, o.whole("axis", 0), a.axes());
        for (size_t k = 0; k < b.axes() && from + k < s.size(); ++k) s[from + k] = b.shape[k];
        return void(o.out[0] = joined2(o, op, a, viewOf(b, s)));
    }
    o.out[0] = joined2(o, op, a, b);
}
void oMod(Pass& o) {
    o.out.resize(1);
    o.out[0] = joined2(o, o.whole("fmod", 0) ? tFMod : tMod, o.at(0), o.at(1));
}
void oShift(Pass& o) {
    o.out.resize(1);
    o.out[0] = joined2(o, o.word("direction", "LEFT") == "LEFT" ? tLeft : tRight, o.at(0), o.at(1));
}
void oPrelu(Pass& o) {
    const Tensor &a = o.at(0), b = o.at(1);
    o.out.resize(1);
    if (b.axes() == 1 && a.axes() > 1 && b.shape[0] == a.shape[1] && b.shape[0] != a.shape.back()) {  // (one number for each channel)
        Shape s(a.axes(), 1);
        s[1] = b.shape[0];
        return void(o.out[0] = joined2(o, tPrelu, a, viewOf(b, s)));
    }
    o.out[0] = joined2(o, tPrelu, a, b);
}
template <int op, bool mean> void oMany(Pass& o) {
    Tensor r = o.at(0);
    for (size_t k = 1; k < o.in.size(); ++k) r = joined2(o, op, r, o.at(k));
    if (mean) r = joined2(o, tDiv, r, scalar(r.kind, static_cast<double>(o.in.size())));
    o.out.resize(1), o.out[0] = r;
}
void oWhere(Pass& o) {
    const Tensor &c = o.at(0), a = o.at(1), b = o.at(2);
    if (b.kind != a.kind || widthOf(c.kind) != 1) oddKind(b.kind != a.kind ? b.kind : c.kind);
    Tensor&       r = o.make(0, a.kind, spreadOf(o, spreadOf(o, a.shape, b.shape), c.shape));
    const size_t  size = sizeIn(a);
    o.work.steps += steps(r);
    goOver<4>(r.shape, {spreadTo(c.shape, r.shape, sizeIn(c)), spreadTo(a.shape, r.shape, size), spreadTo(b.shape, r.shape, size), stepsOf(r.shape, static_cast<int>(size))}, {c.at(), a.at(), b.at(), r.at()},
              [&](const std::array<char*, 4>& at, const std::array<long long, 4>& step, size_t n) {
                  for (size_t i = 0; i < n; ++i) {
                      const long long k = static_cast<long long>(i);
                      std::memcpy(at[3] + k * step[3], at[0][k * step[0]] ? at[1] + k * step[1] : at[2] + k * step[2], size);
                  }
              });
}

// ---- Shapes ------------------------------------------------------------------------------------------------------------------------------------
void oReshape(Pass& o) {
    const Tensor& a = o.at(0);
    Shape         s = o.list(1, "shape");
    const bool    zero = o.whole("allowzero", 0) != 0;
    double        known = 1.0;
    int           open = -1;
    for (size_t k = 0; k < s.size(); ++k) {
        if (s[k] == 0 && !zero) {
            if (k >= a.axes()) o.wrong("The dimension with value zero exceeds the dimension size of the input tensor.");
            s[k] = a.shape[k];
        }
        if (s[k] < 0) open = static_cast<int>(k);
        else known *= static_cast<double>(s[k]);
    }
    const double all = steps(a);
    if (open >= 0) s[static_cast<size_t>(open)] = known > 0.0 ? static_cast<long long>(all / known) : 0, known *= static_cast<double>(s[static_cast<size_t>(open)]);
    if (known != all) o.wrong("The input tensor cannot be reshaped to the requested shape. Input shape:" + shapeText(a.shape) + ", requested shape:" + shapeText(s));
    o.out.resize(1), o.out[0] = viewOf(a, s);
}
void oFlatten(Pass& o) {
    const Tensor& a = o.at(0);
    const long long axis = o.whole("axis", 1);
    const size_t    k = axis == static_cast<long long>(a.axes()) ? a.axes() : axisOf(o, axis, a.axes());
    long long       front = 1;
    for (size_t i = 0; i < k; ++i) front *= a.shape[i];
    o.out.resize(1), o.out[0] = viewOf(a, {front, front ? a.count() / front : 0});
}
void oSqueeze(Pass& o) {
    const Tensor&     a = o.at(0);
    std::vector<bool> goes(a.axes(), false);
    if (o.has(1) || o.find("axes")) for (long long k : o.list(1, "axes")) goes[axisOf(o, k, a.axes())] = true;
    else for (size_t k = 0; k < a.axes(); ++k) goes[k] = a.shape[k] == 1;
    Shape s;
    for (size_t k = 0; k < a.axes(); ++k)
        if (!goes[k]) s.push_back(a.shape[k]);
        else if (a.shape[k] != 1) o.wrong("Dimension of input " + std::to_string(k) + " must be 1 instead of " + std::to_string(a.shape[k]));
    o.out.resize(1), o.out[0] = viewOf(a, s);
}
void oUnsqueeze(Pass& o) {
    const Tensor&     a = o.at(0);
    const Shape       axes = o.list(1, "axes");
    std::vector<bool> own(a.axes() + axes.size(), false);
    for (long long k : axes) own[axisOf(o, k, own.size())] = true;
    Shape  s;
    size_t next = 0;
    for (bool x : own) s.push_back(x || next >= a.axes() ? 1 : a.shape[next++]);
    o.out.resize(1), o.out[0] = viewOf(a, s);
}
void oTranspose(Pass& o) {
    const Tensor&       a = o.at(0);
    std::vector<size_t> order;
    for (long long k : o.wholes("perm")) order.push_back(axisOf(o, k, a.axes()));
    if (order.empty()) for (size_t k = a.axes(); k-- > 0;) order.push_back(k);
    if (order.size() != a.axes()) o.wrong("perm size: " + std::to_string(order.size()) + " does not match input rank: " + std::to_string(a.axes()));
    o.work.steps += steps(a);
    o.out.resize(1), o.out[0] = turnedTo(a, order);
}
void oConcat(Pass& o) {
    std::vector<const Tensor*> all;
    for (size_t k = 0; k < o.in.size(); ++k)
        if (all.push_back(&o.at(k)); o.in[k].kind != o.in[0].kind) oddKind(o.in[k].kind);
    const Tensor& a = o.at(0);
    const size_t  axis = axisOf(o, o.whole("axis", 1), a.axes());
    Shape         s = a.shape;
    s[axis] = 0;
    for (const Tensor* t : all) {
        for (size_t k = 0; k < s.size(); ++k)
            if (t->axes() != s.size() || (k != axis && t->shape[k] != s[k])) o.wrong("Non concat axis dimensions must match: " + shapeText(a.shape) + " and " + shapeText(t->shape));
        s[axis] += t->shape[axis];
    }
    Tensor&     r = o.make(0, a.kind, s);
    const Shape to = stepsOf(s, sizeOf(a.kind));
    long long   from = 0;
    o.work.steps += steps(r);
    for (const Tensor* t : all) copyParts(sizeIn(a), r.at() + from, to, t->at(), stepsOf(t->shape, sizeOf(a.kind)), t->shape), from += t->shape[axis] * to[axis];
}
void oSplit(Pass& o) {
    const Tensor& a = o.at(0);
    const size_t  axis = axisOf(o, o.whole("axis", 0), a.axes());
    Shape         parts = o.list(1, "split");
    if (parts.empty()) {
        const long long n = static_cast<long long>(o.n.out.size());
        if (n < 1 || o.whole("num_outputs", n) != n) o.wrong("it has " + std::to_string(n) + " outputs, and not as many as 'num_outputs' says");
        const long long one = (a.shape[axis] + n - 1) / n;
        for (long long k = 0; k < n; ++k) parts.push_back(std::max(0ll, std::min(one, a.shape[axis] - k * one)));
    }
    if (!sensible(parts, 0) || std::accumulate(parts.begin(), parts.end(), 0ll) != a.shape[axis] || parts.size() < o.n.out.size()) o.wrong("the parts " + shapeText(parts) + " do not add up to " + std::to_string(a.shape[axis]));
    const Shape from = stepsOf(a.shape, sizeOf(a.kind));
    long long   at = 0;
    o.work.steps += steps(a);
    for (size_t k = 0; k < o.n.out.size(); ++k) {
        Shape s = a.shape;
        s[axis] = parts[k];
        Tensor& r = o.make(k, a.kind, s);
        copyParts(sizeIn(a), r.at(), stepsOf(s, sizeOf(a.kind)), a.at() + at * from[axis], from, s), at += parts[k];
    }
}
void oSlice(Pass& o) {
    const Tensor& a = o.at(0);
    const Shape   starts = o.list(1, "starts"), ends = o.list(2, "ends");
    Shape         axes = o.list(3, "axes"), by = o.has(4) ? numbersOf(o.in[4]) : Shape();
    if (axes.empty()) for (size_t k = 0; k < starts.size(); ++k) axes.push_back(static_cast<long long>(k));
    if (by.empty()) by.assign(starts.size(), 1);
    if (ends.size() != starts.size() || axes.size() != starts.size() || by.size() != starts.size()) o.wrong("'starts', 'ends', 'axes' and 'steps' must have the same length");
    Shape             s = a.shape, from = stepsOf(a.shape, sizeOf(a.kind));
    std::vector<bool> had(a.axes(), false);
    long long         at = 0;
    for (size_t k = 0; k < starts.size(); ++k) {
        const size_t    x = axisOf(o, axes[k], a.axes());
        const long long n = a.shape[x], step = std::clamp(by[k], -std::max(1ll, n), std::max(1ll, n));  // (more would not find more than one)
        if (step == 0) o.wrong("'step' value cannot be 0");
        o.need(!had[x], "'axes' has duplicates"), had[x] = true;
        long long b = starts[k] < 0 ? starts[k] + n : starts[k], e = ends[k] < 0 ? (ends[k] < -n ? -1 : ends[k] + n) : ends[k];
        b = step > 0 ? std::clamp(b, 0ll, n) : std::clamp(b, 0ll, std::max(0ll, n - 1)), e = step > 0 ? std::clamp(e, 0ll, n) : std::clamp(e, -1ll, n);
        s[x] = std::max(0ll, step > 0 ? (e - b + step - 1) / step : (b - e - step - 1) / -step);
        if (s[x] > 0) at += b * from[x];
        from[x] *= step;
    }
    Tensor& r = o.make(0, a.kind, s);
    o.work.steps += steps(r);
    if (r.count()) copyParts(sizeIn(a), r.at(), stepsOf(s, sizeOf(a.kind)), a.at() + at, from, s);
}
void oExpand(Pass& o) {
    const Tensor& a = o.at(0);
    Tensor&       r = o.make(0, a.kind, spreadOf(o, a.shape, numbersOf(o.at(1))));
    o.work.steps += steps(r);
    copyParts(sizeIn(a), r.at(), stepsOf(r.shape, sizeOf(a.kind)), a.at(), spreadTo(a.shape, r.shape, sizeIn(a)), r.shape);
}
void oTile(Pass& o) {
    const Tensor& a = o.at(0);
    const Shape   times = numbersOf(o.at(1));
    if (times.size() != a.axes() || !sensible(times, 0)) o.wrong("'repeat' input tensor must have the same length as the 'input' tensor");
    // (Between any two axes comes one that goes over the copies.)
    Shape many, from, s;
    const Shape own = stepsOf(a.shape, sizeOf(a.kind));
    for (size_t k = 0; k < a.axes(); ++k) many.push_back(times[k]), many.push_back(a.shape[k]), from.push_back(0), from.push_back(own[k]), s.push_back(times[k] * a.shape[k]);
    Tensor& r = o.make(0, a.kind, s);
    o.work.steps += steps(r);
    copyParts(sizeIn(a), r.at(), stepsOf(many, sizeOf(a.kind)), a.at(), from, many);
}
void oPad(Pass& o) {
    const Tensor&     a = o.at(0);
    const std::string mode = o.word("mode", "constant");
    const Shape       pads = o.has(1) ? numbersOf(o.in[1]) : o.find("pads") ? o.wholes("pads") : o.wholes("paddings"), axes = o.has(3) ? numbersOf(o.in[3]) : Shape();
    const size_t      n = a.axes(), some = axes.empty() ? n : axes.size();
    if (pads.size() != 2 * some || !sensible(pads, -kLongAxis)) o.wrong("'pads' has wrong number of values");
    Shape before(n, 0), s = a.shape;
    for (size_t k = 0; k < some; ++k) {
        const size_t x = axes.empty() ? k : axisOf(o, axes[k], n);
        before[x] = pads[k], s[x] += pads[k] + pads[some + k];
    }
    Tensor&      r = o.make(0, a.kind, s);
    const size_t size = sizeIn(a);
    const long long total = r.count();
    o.work.steps += steps(r);
    std::string fill(size, '\0');
    if (o.has(2) && o.in[2].count() > 0) fill = convert(o.in[2], a.kind).all->substr(0, size);
    else if (o.find("value")) {
        const double v = o.number("value", 0.0);
        put(a.kind, &fill[0], 0, 1, &v);
    }
    const Shape own = stepsOf(a.shape, static_cast<int>(size));
    Shape       at(n, 0);
    for (long long i = 0; i < total; ++i) {
        long long from = 0;
        bool      in = true;
        if (i % 65536 == 0) o.goOn();
        for (size_t k = 0; k < n && in; ++k) {
            long long       p = at[k] - before[k];
            const long long m = a.shape[k];
            if (p < 0 || p >= m) {
                if (mode == "constant" || m == 0) in = false;
                else if (mode == "edge") p = std::clamp(p, 0ll, m - 1);
                else if (mode == "wrap") p = (p % m + m) % m;
                else if (m == 1) p = 0;
                else {
                    const long long round = mode == "symmetric" ? 2 * m : 2 * (m - 1);
                    p = (p % round + round) % round;
                    if (p >= m) p = mode == "symmetric" ? round - 1 - p : round - p;
                }
            }
            from += p * own[k];
        }
        std::memcpy(r.at() + static_cast<size_t>(i) * size, in ? a.at() + from : fill.data(), size);
        for (size_t k = n; k-- > 0;) {
            if (++at[k] < s[k]) break;
            at[k] = 0;
        }
    }
}
void oShape(Pass& o) {
    const Shape&    s = o.at(0).shape;
    const long long n = static_cast<long long>(s.size());
    long long       from = o.whole("start", 0), to = o.whole("end", n);
    from = std::clamp(from < 0 ? from + n : from, 0ll, n), to = std::clamp(to < 0 ? to + n : to, 0ll, n);
    Tensor& r = o.make(0, Number::I64, {std::max(0ll, to - from)});
    for (long long k = from; k < to; ++k) r.as<Big>()[k - from] = s[static_cast<size_t>(k)];
}
void oThere(Pass& o) { *o.make(0, Number::Bool, {}).as<bool>() = o.has(0); }  // (what may be missing is a tensor here, or nothing)
void oSize(Pass& o) {
    const long long n = o.at(0).count();
    *o.make(0, Number::I64, {}).as<Big>() = n;
}
void oConstant(Pass& o) {
    o.out.resize(1);
    if (const Attribute* const a = o.find("value")) return void(o.out[0] = a->tensor);
    if (const Attribute* const a = o.find("value_float")) return void(o.out[0] = scalar(Number::F32, a->f));
    if (const Attribute* const a = o.find("value_int")) return void(*(o.out[0] = Tensor(Number::I64, {})).as<Big>() = a->i);
    if (const Attribute* const a = o.find("value_floats")) {
        o.out[0] = Tensor(Number::F32, {static_cast<long long>(a->floats.size())});
        for (size_t k = 0; k < a->floats.size(); ++k) o.out[0].as<float>()[k] = static_cast<float>(a->floats[k]);
        return;
    }
    if (const Attribute* const a = o.find("value_ints")) {
        o.out[0] = Tensor(Number::I64, {static_cast<long long>(a->ints.size())});
        if (!a->ints.empty()) std::memcpy(o.out[0].at(), a->ints.data(), a->ints.size() * 8);
        return;
    }
    o.wrong("a constant that is not made of numbers");
}
void oConstantOfShape(Pass& o) {
    const Attribute* const a = o.find("value");
    const Tensor           v = a && a->tensor ? a->tensor : scalar(Number::F32, 0.0);
    o.need(v.count() == 1, "its 'value' has to be one number");
    Tensor&                r = o.make(0, v.kind, numbersOf(o.at(0)));
    copyParts(sizeIn(v), r.at(), stepsOf(r.shape, sizeOf(v.kind)), v.at(), Shape(r.axes(), 0), r.shape);
}
void oRange(Pass& o) {
    const Tensor& a = o.at(0);
    const auto    sized = [&](double n) { return o.need(std::fabs(n) <= static_cast<double>(kLongAxis), "it would be too long"), static_cast<long long>(std::max(0.0, std::ceil(n))); };
    if (isWhole(a.kind)) {
        const Big       from = o.first(0), to = o.first(1), by = o.first(2);
        const long long n = by == 0 ? 0 : sized((static_cast<double>(to) - static_cast<double>(from)) / static_cast<double>(by));
        Tensor&         r = o.make(0, a.kind, {n});
        for (Big i = 0; i < n; ++i) {
            const Big x = from + i * by;
            put(a.kind, r.at() + i * sizeOf(a.kind), 0, 1, &x);
        }
        return;
    }
    const double from = firstOf(a), to = firstOf(o.at(1)), by = firstOf(o.at(2));
    Tensor&      r = o.make(0, a.kind, {sized((to - from) / by)});
    for (long long i = 0; i < r.count(); ++i) {
        const double x = from + static_cast<double>(i) * by;
        put(a.kind, r.at() + i * sizeOf(a.kind), 0, 1, &x);
    }
}
void oEye(Pass& o) {
    const Tensor& a = o.at(0, 2, 2);
    Tensor&       r = o.make(0, kindTo(o, "dtype", a.kind), a.shape);
    const Big     one = 1;
    for (long long i = 0, k = std::clamp(o.whole("k", 0), -kLongAxis, kLongAxis); i < a.shape[0]; ++i)
        if (i + k >= 0 && i + k < a.shape[1]) put(r.kind, r.at() + (i * a.shape[1] + i + k) * sizeOf(r.kind), 0, 1, &one);
}
void oDepth(Pass& o) {  // DepthToSpace: channels become a finer picture
    const Tensor&   a = o.at(0, 4, 4);
    const long long b = o.whole("blocksize", 1), n = a.shape[0], c = a.shape[1], h = a.shape[2], w = a.shape[3];
    o.need(b >= 1 && b <= std::max(1ll, c), "its 'blocksize' does not fit");
    const long long d = c / (b * b);
    const bool      crd = o.word("mode", "DCR") == "CRD";
    const Tensor    t = turnedTo(viewOf(a, crd ? Shape{n, d, b, b, h, w} : Shape{n, b, b, d, h, w}), crd ? std::vector<size_t>{0, 1, 4, 2, 5, 3} : std::vector<size_t>{0, 3, 4, 1, 5, 2});
    o.work.steps += steps(a);
    o.out.resize(1), o.out[0] = viewOf(t, {n, d, h * b, w * b});
}
void oSpace(Pass& o) {
    const Tensor&   a = o.at(0, 4, 4);
    const long long b = o.whole("blocksize", 1);
    o.need(b >= 1 && b <= std::max(1ll, a.shape[2]), "its 'blocksize' does not fit");
    const long long n = a.shape[0], c = a.shape[1], h = a.shape[2] / b, w = a.shape[3] / b;
    o.work.steps += steps(a);
    o.out.resize(1), o.out[0] = viewOf(turnedTo(viewOf(a, {n, c, h, b, w, b}), {0, 3, 5, 1, 2, 4}), {n, c * b * b, h, w});
}
void oTrilu(Pass& o) {
    Tensor          r = o.at(0, 2);
    r.all             = std::make_shared<std::string>(*r.all);
    const long long k = o.has(1) ? o.first(1) : 0, w = r.shape.back(), h = r.shape[r.axes() - 2];
    const bool      upper = o.whole("upper", 1) != 0;
    const size_t    size = sizeIn(r);
    for (long long i = 0; i < r.count(); ++i) {
        const long long x = i % w, y = i / w % h;
        if (upper ? x - y < k : x - y > k) std::memset(r.at() + static_cast<size_t>(i) * size, 0, size);
    }
    o.work.steps += steps(r);
    o.out.resize(1), o.out[0] = r;
}
void oCenter(Pass& o) {  // CenterCropPad
    const Tensor& a = o.at(0);
    const Shape   want = numbersOf(o.at(1));
    Shape         axes = o.wholes("axes"), s = a.shape, own = stepsOf(a.shape, sizeOf(a.kind));
    if (axes.empty()) for (size_t k = 0; k < a.axes(); ++k) axes.push_back(static_cast<long long>(k));
    o.need(want.size() >= axes.size(), "the wanted shape has too few numbers");
    Shape part = a.shape, from(a.axes(), 0), to(a.axes(), 0);
    for (size_t k = 0; k < axes.size(); ++k) {
        const size_t    x = axisOf(o, axes[k], a.axes());
        const long long n = a.shape[x], w = want[k];
        s[x] = w, part[x] = std::min(n, w), from[x] = to[x] = 0;
        if (w > n) to[x] = (w - n) / 2;
        else from[x] = (n - w) / 2;
    }
    Tensor&     r = o.make(0, a.kind, s);
    const Shape there = stepsOf(s, sizeOf(a.kind));
    long long   p = 0, q = 0;
    for (size_t k = 0; k < a.axes(); ++k) p += from[k] * own[k], q += to[k] * there[k];
    o.work.steps += steps(r);
    if (std::find(part.begin(), part.end(), 0) == part.end()) copyParts(sizeIn(a), r.at() + q, there, a.at() + p, own, part);
}

// ---- Picking and placing ----------------------------------------------------------------------------------------------------------------------
// The places i of a picker go along one axis of a; along the others they have to lie within it.
void beside(const Pass& o, const Shape& a, const Shape& i, size_t axis) {
    bool fine = a.size() == i.size();
    for (size_t k = 0; k < a.size() && fine; ++k) fine = k == axis || i[k] <= a[k];
    if (!fine) o.wrong("the shape of the indices " + shapeText(i) + " does not fit " + shapeText(a));
}
long long within(const Pass& o, long long i, long long n) {
    if (i < -n || i >= n) o.wrong("indices element out of data bounds, idx=" + std::to_string(i) + " must be within the inclusive range [" + std::to_string(-n) + "," + std::to_string(n - 1) + "]");
    return i < 0 ? i + n : i;
}
void oGather(Pass& o) {
    const Tensor &a = o.at(0), i = o.at(1);
    const size_t  axis = axisOf(o, o.whole("axis", 0), a.axes());
    const Shape   at = numbersOf(i);
    Shape         s(a.shape.begin(), a.shape.begin() + static_cast<std::ptrdiff_t>(axis));
    long long     front = 1, behind = 1;
    for (long long k : s) front *= k;
    for (size_t k = axis + 1; k < a.axes(); ++k) behind *= a.shape[k];
    s.insert(s.end(), i.shape.begin(), i.shape.end()), s.insert(s.end(), a.shape.begin() + static_cast<std::ptrdiff_t>(axis) + 1, a.shape.end());
    Tensor&      r = o.make(0, a.kind, s);
    const size_t row = static_cast<size_t>(behind) * sizeIn(a);
    char*        to = r.at();
    o.work.steps += steps(r);
    for (long long f = 0; f < front; ++f)
        for (long long k : at) std::memcpy(to, a.at() + static_cast<size_t>(f * a.shape[axis] + within(o, k, a.shape[axis])) * row, row), to += row;
}
void oGatherElements(Pass& o) {
    const Tensor &a = o.at(0), i = o.at(1);
    const size_t  axis = axisOf(o, o.whole("axis", 0), a.axes()), size = sizeIn(a);
    const Shape   at = numbersOf(i), own = stepsOf(a.shape, static_cast<int>(size));
    beside(o, a.shape, i.shape, axis);
    Tensor&       r = o.make(0, a.kind, i.shape);
    Shape         k(i.axes(), 0);
    o.work.steps += steps(r);
    for (size_t n = 0; n < at.size(); ++n) {
        long long from = 0;
        for (size_t x = 0; x < k.size(); ++x) from += (x == axis ? within(o, at[n], a.shape[x]) : k[x]) * own[x];
        std::memcpy(r.at() + n * size, a.at() + from, size);
        for (size_t x = k.size(); x-- > 0;) {
            if (++k[x] < i.shape[x]) break;
            k[x] = 0;
        }
    }
}
// Where the rows of 'at' lie: each names the first axes of a tensor.
std::vector<long long> spots(const Pass& o, const Tensor& a, const Tensor& i, size_t batch, long long& row) {
    o.need(i.axes() > batch && a.axes() > batch, "it has too few axes");
    for (size_t k = 0; k < batch; ++k) o.need(i.shape[k] == a.shape[k], "the first axes of data and indices have to be the same");
    const Shape     at = numbersOf(i), own = stepsOf(a.shape, 1);
    const size_t    last = static_cast<size_t>(i.shape.back());
    const long long many = last ? i.count() / static_cast<long long>(last) : 0;
    long long       each = 1, front = 1;
    for (size_t k = 0; k < batch; ++k) front *= a.shape[k];
    for (size_t k = batch; k + 1 < i.axes(); ++k) each *= i.shape[k];
    if (batch + last > a.axes()) o.wrong("last dimension of indices must not be larger than rank of input tensor");
    row = 1;
    for (size_t k = batch + last; k < a.axes(); ++k) row *= a.shape[k];
    long long              block = 1;
    for (size_t k = batch; k < a.axes(); ++k) block *= a.shape[k];
    std::vector<long long> r;
    for (long long n = 0; n < many; ++n) {
        long long from = front > 1 ? n / each * block : 0;
        for (size_t k = 0; k < last; ++k) from += within(o, at[static_cast<size_t>(n) * last + k], a.shape[batch + k]) * own[batch + k];
        r.push_back(from);
    }
    return r;
}
void oGatherNd(Pass& o) {
    const Tensor &a = o.at(0), i = o.at(1, 1);
    const size_t  batch = static_cast<size_t>(std::clamp(o.whole("batch_dims", 0), 0ll, 99ll)), last = static_cast<size_t>(i.shape.back());
    long long     row = 1;
    const auto    at = spots(o, a, i, batch, row);
    Shape         s(i.shape.begin(), i.shape.end() - 1);
    s.insert(s.end(), a.shape.begin() + static_cast<std::ptrdiff_t>(batch + last), a.shape.end());
    Tensor&      r = o.make(0, a.kind, s);
    const size_t size = sizeIn(a), bytes = static_cast<size_t>(row) * size;
    o.work.steps += steps(r);
    for (size_t n = 0; n < at.size(); ++n) std::memcpy(r.at() + n * bytes, a.at() + static_cast<size_t>(at[n]) * size, bytes);
}
int joinNamed(const Pass& o, const std::string& how) {
    if (how == "none") return -1;
    if (how == "add") return tAdd;
    if (how == "mul") return tMul;
    if (how == "max") return tMax;
    if (how == "min") return tMin;
    o.wrong("reduction '" + how + "'");
}
void joinInto(Number k, char* to, const char* what, int op) {
    if (isWhole(k)) {
        Big x, y;
        take(k, to, 0, 1, &x), take(k, what, 0, 1, &y), x = wholeOfTwo(op, x, y, k == Number::U64), put(k, to, 0, 1, &x);
    } else {
        double x, y;
        take(k, to, 0, 1, &x), take(k, what, 0, 1, &y), x = realOfTwo(op, x, y), put(k, to, 0, 1, &x);
    }
}
Tensor copyOf(const Tensor& t) {
    Tensor r = t;
    return r.all = std::make_shared<std::string>(*t.all), r;
}
void oScatterNd(Pass& o) {
    const Tensor &a = o.at(0), i = o.at(1), u = o.at(2);
    const int     how = joinNamed(o, o.word("reduction", "none"));
    long long     row = 1;
    const auto    at = spots(o, a, i, 0, row);
    const size_t  size = sizeIn(a);
    Tensor        r = copyOf(a);
    o.work.steps += steps(u);
    if (u.count() < static_cast<long long>(at.size()) * row) o.wrong("updates has too few numbers");
    if (u.kind != a.kind) oddKind(u.kind);
    for (size_t n = 0; n < at.size(); ++n)
        for (long long k = 0; k < row; ++k) {
            char* const       to = r.at() + static_cast<size_t>(at[n] + k) * size;
            const char* const what = u.at() + (n * static_cast<size_t>(row) + static_cast<size_t>(k)) * size;
            if (how < 0) std::memcpy(to, what, size);
            else joinInto(a.kind, to, what, how);
        }
    o.out.resize(1), o.out[0] = r;
}
void oScatter(Pass& o) {  // ScatterElements
    const Tensor &a = o.at(0), i = o.at(1), u = o.at(2);
    const int     how = joinNamed(o, o.word("reduction", "none"));
    const size_t  axis = axisOf(o, o.whole("axis", 0), a.axes()), size = sizeIn(a);
    const Shape   at = numbersOf(i), own = stepsOf(a.shape, static_cast<int>(size));
    beside(o, a.shape, i.shape, axis), o.of(2, i.count());
    if (u.kind != a.kind) oddKind(u.kind);
    Tensor        r = copyOf(a);
    Shape         k(i.axes(), 0);
    o.work.steps += steps(u);
    for (size_t n = 0; n < at.size(); ++n) {
        long long to = 0;
        for (size_t x = 0; x < k.size(); ++x) to += (x == axis ? within(o, at[n], a.shape[x]) : k[x]) * own[x];
        if (how < 0) std::memcpy(r.at() + to, u.at() + n * size, size);
        else joinInto(a.kind, r.at() + to, u.at() + n * size, how);
        for (size_t x = k.size(); x-- > 0;) {
            if (++k[x] < i.shape[x]) break;
            k[x] = 0;
        }
    }
    o.out.resize(1), o.out[0] = r;
}
void oNonZero(Pass& o) {
    const Tensor&          a = o.at(0);
    std::vector<long long> found;
    for (long long i = 0; i < a.count(); ++i) {
        double x;
        take(a.kind, a.at() + i * sizeOf(a.kind), 0, 1, &x);
        if (x != 0.0) found.push_back(i);
    }
    const long long n = static_cast<long long>(found.size()), axes = static_cast<long long>(a.axes());
    Tensor&         r = o.make(0, Number::I64, {axes, n});
    const Shape     own = stepsOf(a.shape, 1);
    o.work.steps += steps(a);
    for (long long k = 0; k < axes; ++k)
        for (long long i = 0; i < n; ++i) r.as<Big>()[k * n + i] = found[static_cast<size_t>(i)] / own[static_cast<size_t>(k)] % a.shape[static_cast<size_t>(k)];
}
void oCompress(Pass& o) {
    Tensor      a = o.at(0);
    const Shape c = numbersOf(o.at(1));
    size_t      axis = 0;
    if (o.find("axis")) axis = axisOf(o, o.whole("axis", 0), a.axes());
    else a = viewOf(a, {a.count()});
    std::vector<long long> kept;
    for (size_t k = 0; k < c.size() && static_cast<long long>(k) < a.shape[axis]; ++k)
        if (c[k]) kept.push_back(static_cast<long long>(k));
    Shape s = a.shape;
    s[axis] = static_cast<long long>(kept.size());
    Tensor&     r = o.make(0, a.kind, s);
    const Shape to = stepsOf(s, sizeOf(a.kind)), from = stepsOf(a.shape, sizeOf(a.kind));
    s[axis] = 1;
    for (size_t k = 0; k < kept.size(); ++k) copyParts(sizeIn(a), r.at() + static_cast<long long>(k) * to[axis], to, a.at() + kept[k] * from[axis], from, s);
}
void oOneHot(Pass& o) {
    const Tensor&   i = o.at(0);
    const Tensor    v = o.at(2);
    const long long deep = o.first(1);
    o.need(v.count() == 2, "its values are not two");
    Shape           s = i.shape;
    const size_t    axis = axisOf(o, o.whole("axis", -1), s.size() + 1);
    s.insert(s.begin() + static_cast<std::ptrdiff_t>(axis), deep);
    Tensor&      r = o.make(0, v.kind, s);
    const size_t size = sizeIn(v);
    copyParts(size, r.at(), stepsOf(s, static_cast<int>(size)), v.at(), Shape(s.size(), 0), s);
    long long behind = 1;
    for (size_t k = axis + 1; k < s.size(); ++k) behind *= s[k];
    const Shape at = numbersOf(convert(i, Number::I64));
    for (size_t n = 0; n < at.size(); ++n) {
        const long long k = at[n] < 0 ? at[n] + deep : at[n], e = static_cast<long long>(n);
        if (k >= 0 && k < deep) std::memcpy(r.at() + static_cast<size_t>((e / behind * deep + k) * behind + e % behind) * size, v.at() + size, size);
    }
}
void oReverse(Pass& o) {  // ReverseSequence
    const Tensor&      a = o.at(0, 2);
    const Shape        n = numbersOf(o.at(1));
    const size_t       batch = axisOf(o, o.whole("batch_axis", 1), a.axes()), time = axisOf(o, o.whole("time_axis", 0), a.axes());
    o.need(batch != time && static_cast<long long>(n.size()) == a.shape[batch], "Invalid 'sequence_lens' shape");
    for (long long k : n) o.need(k >= 0 && k <= a.shape[time], "Invalid sequence length");
    Tensor             r = copyOf(a);
    const Shape        own = stepsOf(a.shape, sizeOf(a.kind));
    Shape              s = a.shape;
    s[batch] = s[time] = 1;
    for (size_t b = 0; b < n.size(); ++b)
        for (long long t = 0; t < n[b]; ++t)
            copyParts(sizeIn(a), r.at() + static_cast<long long>(b) * own[batch] + t * own[time], own, a.at() + static_cast<long long>(b) * own[batch] + (n[b] - 1 - t) * own[time], own, s);
    o.out.resize(1), o.out[0] = r;
}
struct Rows {  // a tensor as rows along one axis
    size_t rows, n, step, front, behind;
    Rows(const Shape& s, size_t axis) : rows(1), n(static_cast<size_t>(s.empty() ? 1 : s[axis])), step(1), front(1), behind(1) {
        for (size_t k = 0; k < axis; ++k) front *= static_cast<size_t>(s[k]);
        for (size_t k = axis + 1; k < s.size(); ++k) behind *= static_cast<size_t>(s[k]);
        rows = front * behind, step = behind;
    }
    size_t from(size_t row) const { return row / behind * n * behind + row % behind; }
};
void oTopK(Pass& o) {
    const Tensor&   a = o.at(0);
    const size_t    axis = axisOf(o, o.whole("axis", -1), a.axes());
    const long long k = o.has(1) ? o.first(1) : o.whole("k", 1);
    const bool      most = o.whole("largest", 1) != 0;
    if (k < 0 || k > a.shape[axis]) o.wrong("k argument [" + std::to_string(k) + "] should not be greater than specified axis dim value [" + std::to_string(a.shape[axis]) + "]");
    Shape s = a.shape;
    s[axis] = k;
    Tensor &     v = o.make(0, a.kind, s), &i = o.make(1, Number::I64, s);
    const Rows   from(a.shape, axis), to(s, axis);
    const size_t size = sizeIn(a);
    o.work.steps += steps(a) * 6.0;
    std::vector<double> x(from.n);
    std::vector<size_t> order(from.n);
    for (size_t r = 0; r < from.rows; ++r) {
        for (size_t n = 0; n < from.n; ++n) take(a.kind, a.at() + (from.from(r) + n * from.step) * size, 0, 1, &x[n]), order[n] = n;
        std::partial_sort(order.begin(), order.begin() + static_cast<std::ptrdiff_t>(k), order.end(), [&](size_t p, size_t q) { return x[p] != x[q] ? (x[p] > x[q]) == most : p < q; });
        for (size_t n = 0; n < static_cast<size_t>(k); ++n) {
            std::memcpy(o.out[0].at() + (to.from(r) + n * to.step) * size, a.at() + (from.from(r) + order[n] * from.step) * size, size);
            i.as<Big>()[to.from(r) + n * to.step] = static_cast<Big>(order[n]);
        }
    }
    (void)v;
}
void oUnique(Pass& o) {
    Tensor     a = o.at(0);
    const bool sorted = o.whole("sorted", 1) != 0, flat = !o.find("axis");
    size_t     axis = 0;
    if (flat) a = viewOf(a, {a.count()});
    else axis = axisOf(o, o.whole("axis", 0), a.axes());
    // Slices along the axis are compared number by number.
    std::vector<size_t> order(a.axes());
    std::iota(order.begin(), order.end(), size_t{0});
    order.erase(order.begin() + static_cast<std::ptrdiff_t>(axis)), order.insert(order.begin(), axis);
    const Tensor             t = convert(turnedTo(a, order), isWhole(a.kind) ? Number::I64 : Number::F64);
    const size_t             n = static_cast<size_t>(a.shape[axis]), row = n ? static_cast<size_t>(t.count()) / n : 0;
    const auto               less = [&](size_t p, size_t q) {
        if (isWhole(a.kind)) return std::lexicographical_compare(t.as<Big>() + p * row, t.as<Big>() + (p + 1) * row, t.as<Big>() + q * row, t.as<Big>() + (q + 1) * row);
        return std::lexicographical_compare(t.as<double>() + p * row, t.as<double>() + (p + 1) * row, t.as<double>() + q * row, t.as<double>() + (q + 1) * row);
    };
    std::vector<size_t> by(n), group(n);
    std::iota(by.begin(), by.end(), size_t{0});
    std::stable_sort(by.begin(), by.end(), less);
    struct One {
        size_t first;
        Big    many;
    };
    std::vector<One> all;
    for (size_t k = 0; k < n; ++k) {
        if (k == 0 || less(by[k - 1], by[k])) all.push_back({by[k], 0});
        ++all.back().many, group[by[k]] = all.size() - 1;
    }
    std::vector<size_t> place(all.size()), rank(all.size());
    std::iota(place.begin(), place.end(), size_t{0});
    if (!sorted) std::sort(place.begin(), place.end(), [&](size_t p, size_t q) { return all[p].first < all[q].first; });
    for (size_t k = 0; k < place.size(); ++k) rank[place[k]] = k;
    Shape s = a.shape;
    s[axis] = static_cast<long long>(all.size());
    Tensor&     r = o.make(0, a.kind, s);
    const Shape to = stepsOf(s, sizeOf(a.kind)), from = stepsOf(a.shape, sizeOf(a.kind));
    s[axis] = 1;
    for (size_t k = 0; k < place.size(); ++k) copyParts(sizeIn(a), r.at() + static_cast<long long>(k) * to[axis], to, a.at() + static_cast<long long>(all[place[k]].first) * from[axis], from, s);
    const long long m = static_cast<long long>(all.size());
    Tensor          first = o.make(1, Number::I64, {m}), back = o.make(2, Number::I64, {static_cast<long long>(n)}), many = o.make(3, Number::I64, {m});
    for (size_t k = 0; k < place.size(); ++k) first.as<Big>()[k] = static_cast<Big>(all[place[k]].first), many.as<Big>()[k] = all[place[k]].many;
    for (size_t k = 0; k < n; ++k) back.as<Big>()[k] = static_cast<Big>(rank[group[k]]);
}

// ---- Whole axes into one number -----------------------------------------------------------------------------------------------------------------
enum Fold { fSum, fMean, fMax, fMin, fProd, fL1, fL2, fLogSum, fLogSumExp, fSumSquare };
template <int how> void oReduce(Pass& o) {
    const Tensor&     a = o.at(0);
    const Shape       axes = o.list(1, "axes");
    const bool        keep = o.whole("keepdims", 1) != 0;
    std::vector<bool> goes(a.axes(), false);
    for (long long k : axes) goes[axisOf(o, k, a.axes())] = true;
    if (axes.empty()) {
        if (o.whole("noop_with_empty_axes", 0)) {  // then each number is folded by itself
            if constexpr (how == fSum || how == fMean || how == fMax || how == fMin || how == fProd || how == fLogSumExp) return oSame(o);
            else return eachReal(o, a, a.kind, 1, [](double x) { return how == fL1 || how == fL2 ? std::fabs(x) : how == fLogSum ? std::log(x) : x * x; });
        }
        goes.assign(a.axes(), true);
    }
    Shape     s, whole = a.shape;
    long long each = 1;
    for (size_t k = 0; k < a.axes(); ++k) {
        if (goes[k]) each *= a.shape[k], whole[k] = 1;
        if (!goes[k]) s.push_back(a.shape[k]);
        else if (keep) s.push_back(1);
    }
    Tensor&      r = o.make(0, a.kind, s);
    const size_t n = static_cast<size_t>(r.count());
    o.work.steps += steps(a) * (how == fLogSumExp ? 12.0 : 1.0);
    Shape to = stepsOf(whole, 8);
    for (size_t k = 0; k < to.size(); ++k)
        if (whole[k] == 1) to[k] = 0;
    if (isWhole(a.kind) && how != fMean && how != fL2 && how != fLogSum && how != fLogSumExp) {
        const bool       big = a.kind == Number::U64;
        std::vector<Big> v(n, how == fProd ? 1 : how == fMax ? (big || a.kind == Number::Bool ? 0 : std::numeric_limits<Big>::min()) : how == fMin ? (big ? -1 : std::numeric_limits<Big>::max()) : 0);
        if (each == 0 && n) {  // (nothing at all: the smallest and largest of the kind)
            for (Big& x : v) x = how == fMax || how == fMin ? ((how == fMin) != (a.kind == Number::Bool && how != fMin) ? ((Big{1} << std::min(62, sizeOf(a.kind) * 8 - 1)) - 1) : 0) : x;
        }
        goOver<2>(a.shape, {stepsOf(a.shape, sizeOf(a.kind)), to}, {a.at(), reinterpret_cast<char*>(v.data())}, [&](const std::array<char*, 2>& at, const std::array<long long, 2>& step, size_t m) {
            Big x[kBlock];
            take(a.kind, at[0], step[0], m, x);
            char* p = at[1];
            for (size_t i = 0; i < m; ++i, p += step[1]) {
                Big& y = *reinterpret_cast<Big*>(p);
                y      = how == fL1 ? y + std::llabs(x[i]) : how == fSumSquare ? y + x[i] * x[i] : wholeOfTwo(how == fMax ? tMax : how == fMin ? tMin : how == fProd ? tMul : tAdd, y, x[i], big);
            }
        });
        return put(a.kind, r.at(), sizeOf(a.kind), n, v.data());
    }
    std::vector<double> v(n, how == fProd ? 1.0 : how == fMax || how == fLogSumExp ? -kInf : how == fMin ? kInf : 0.0), top;
    const auto          over = [&](auto&& f) {
        goOver<2>(a.shape, {stepsOf(a.shape, sizeOf(a.kind)), to}, {a.at(), reinterpret_cast<char*>(v.data())}, [&](const std::array<char*, 2>& at, const std::array<long long, 2>& step, size_t m) {
            double x[kBlock];
            take(a.kind, at[0], step[0], m, x);
            char* p = at[1];
            for (size_t i = 0; i < m; ++i, p += step[1]) f(*reinterpret_cast<double*>(p), x[i]);
        });
    };
    switch (how) {
        case fProd: over([](double& y, double x) { y *= x; }); break;
        case fMax: over([](double& y, double x) { y = std::isnan(x) || x > y ? x : y; }); break;
        case fMin: over([](double& y, double x) { y = std::isnan(x) || x < y ? x : y; }); break;
        case fL1: over([](double& y, double x) { y += std::fabs(x); }); break;
        case fL2: case fSumSquare: over([](double& y, double x) { y += x * x; }); break;
        case fLogSumExp: {
            over([](double& y, double x) { y = std::max(y, x); });
            top = v;
            for (double& x : top) x = std::isfinite(x) ? x : 0.0;
            std::fill(v.begin(), v.end(), 0.0);
            const double* const base = v.data();
            over([&](double& y, double x) { y += std::exp(x - top[static_cast<size_t>(&y - base)]); });
            break;
        }
        default: over([](double& y, double x) { y += x; }); break;
    }
    for (size_t i = 0; i < n; ++i) {
        if constexpr (how == fMean) v[i] /= static_cast<double>(each);
        if constexpr (how == fL2) v[i] = std::sqrt(v[i]);
        if constexpr (how == fLogSum) v[i] = std::log(v[i]);
        if constexpr (how == fLogSumExp) v[i] = std::log(v[i]) + top[i];
    }
    if (isWhole(a.kind)) for (double& x : v) x = std::trunc(x);
    put(a.kind, r.at(), sizeOf(a.kind), n, v.data());
}
template <bool most> void oArg(Pass& o) {
    const Tensor& a = o.at(0);
    const size_t  axis = axisOf(o, o.whole("axis", 0), a.axes()), size = sizeIn(a);
    const bool    keep = o.whole("keepdims", 1) != 0, last = o.whole("select_last_index", 0) != 0;
    const Rows    from(a.shape, axis);
    Shape         s = a.shape;
    s[axis] = 1;
    if (!keep) s.erase(s.begin() + static_cast<std::ptrdiff_t>(axis));
    Tensor& r = o.make(0, Number::I64, s);
    o.work.steps += steps(a);
    for (size_t k = 0; k < from.rows; ++k) {
        double best = 0.0;
        size_t at = 0;
        for (size_t n = 0; n < from.n; ++n) {
            double x;
            take(a.kind, a.at() + (from.from(k) + n * from.step) * size, 0, 1, &x);
            if (n == 0 || (most ? x > best : x < best) || (last && x == best)) best = x, at = n;
        }
        r.as<Big>()[k] = static_cast<Big>(at);
    }
}
template <bool product> void oRunning(Pass& o) {  // CumSum
    const Tensor& a = o.at(0);
    const size_t  axis = axisOf(o, o.first(1), a.axes()), size = sizeIn(a);
    const bool    without = o.whole("exclusive", 0) != 0, back = o.whole("reverse", 0) != 0;
    const Rows    from(a.shape, axis);
    Tensor&       r = o.make(0, a.kind, a.shape);
    o.work.steps += steps(a);
    for (size_t k = 0; k < from.rows; ++k) {
        double sum = product ? 1.0 : 0.0;
        for (size_t n = 0; n < from.n; ++n) {
            const size_t at = (from.from(k) + (back ? from.n - 1 - n : n) * from.step) * size;
            double       x;
            take(a.kind, a.at() + at, 0, 1, &x);
            const double was = sum;
            sum = product ? sum * x : sum + x;
            put(a.kind, r.at() + at, 0, 1, without ? &was : &sum);
        }
    }
}

// ---- Rows that add up to one ----------------------------------------------------------------------------------------------------------------------
// n numbers of 32 bits, 'step' apart, for 'side' such rows that lie side by side (at most kSide): e^(x - the largest), by the sum of all, or the logarithm of that.
constexpr size_t kSide = 64;
void softRows(const float* x, float* y, size_t n, size_t step, size_t side, bool logs) {
    std::vector<double> e(n * side + 1);             // (one more, here and below: they are taken in pairs)
    double              top[kSide + 1], sum[kSide + 1];
    std::fill(top, top + side + 1, -kInf), std::fill(sum, sum + side + 1, 0.0);
    for (size_t i = 0; i < n; ++i)
        for (size_t k = 0; k < side; ++k) top[k] = std::max(top[k], static_cast<double>(x[i * step + k]));
    const auto pair = [&](size_t at, size_t other, bool there, __m128d most, double* to) {
        const __m128d p = _mm_sub_pd(_mm_set_pd(there ? static_cast<double>(x[other]) : -kInf, static_cast<double>(x[at])), most), q = expOf(p);
        return _mm_storeu_pd(to, logs ? p : q), q;
    };
    if (side == 1) {
        for (size_t i = 0; i < n; i += 2) _mm_storeu_pd(sum, _mm_add_pd(_mm_loadu_pd(sum), pair(i * step, (i + 1) * step, i + 1 < n, both(top[0]), &e[i])));
        sum[0] += sum[1];
    } else {
        for (size_t i = 0; i < n; ++i)
            for (size_t k = 0; k < side; k += 2) _mm_storeu_pd(sum + k, _mm_add_pd(_mm_loadu_pd(sum + k), pair(i * step + k, i * step + k + 1, k + 1 < side, _mm_loadu_pd(top + k), &e[i * side + k])));
    }
    for (size_t k = 0; k < side && logs; ++k) sum[k] = std::log(sum[k]);
    for (size_t i = 0; i < n; ++i)
        for (size_t k = 0; k < side; ++k) y[i * step + k] = static_cast<float>(logs ? e[i * side + k] - sum[k] : e[i * side + k] / sum[k]);
}
template <int how> void oSoftmax(Pass& o) {  // 0 Softmax, 1 LogSoftmax, 2 Hardmax
    Tensor a = o.at(0);
    size_t axis = axisOf(o, o.whole("axis", o.set >= 13 ? -1 : 1), a.axes());
    const Shape was = a.shape;
    if (o.set < 13) {  // (all axes from there on are one)
        long long front = 1;
        for (size_t k = 0; k < axis; ++k) front *= a.shape[k];
        a = viewOf(a, {front, front ? a.count() / front : 0}), axis = 1;
    }
    Tensor          r(a.kind, a.shape);
    const Rows      from(a.shape, axis);
    const long long step = static_cast<long long>(from.step) * sizeOf(a.kind);
    o.work.steps += steps(a) * 12.0;
    if (a.kind == Number::F32 && a.count() > 0 && how != 2) {
        const size_t pieces = (from.step + kSide - 1) / kSide, blocks = from.rows / from.step;  // (of the rows that lie side by side)
        shareRows(blocks * pieces, 14.0 * steps(a), [&](size_t k, size_t to) {
            for (; k < to; ++k) {
                const size_t at = k / pieces * from.n * from.step + k % pieces * kSide;
                softRows(a.as<float>() + at, r.as<float>() + at, from.n, from.step, std::min(kSide, from.step - k % pieces * kSide), how == 1);
            }
        });
        o.out.resize(1), o.out[0] = viewOf(r, was);
        return;
    }
    std::vector<double> x(from.n);
    for (size_t k = 0; k < from.rows; ++k) {
        const size_t at = from.from(k) * sizeIn(a);
        take(a.kind, a.at() + at, step, from.n, x.data());
        const auto most = std::max_element(x.begin(), x.end());
        if constexpr (how == 2) {
            const size_t best = static_cast<size_t>(most - x.begin());
            std::fill(x.begin(), x.end(), 0.0);
            if (!x.empty()) x[best] = 1.0;
        } else if (!x.empty()) {
            const double top = *most;
            double       sum = 0.0;
            for (double v : x) sum += std::exp(v - top);
            for (double& v : x) v = how == 0 ? std::exp(v - top) / sum : v - top - std::log(sum);
        }
        put(a.kind, r.at() + at, step, from.n, x.data());
    }
    o.out.resize(1), o.out[0] = viewOf(r, was);
}

// ---- Pictures in another size ---------------------------------------------------------------------------------------------------------------------
struct Taps {  // for one place of the result: from where in the source, with which weights
    std::vector<long long> at;
    std::vector<double>    by;
};
// A place between the dots, as a number that can be cut off to a whole one: far outside, or none at all, is only 'outside'.
double placed(double x) { return x > -1e9 && x < 1e9 ? x : x > 0.0 ? 1e9 : -1e9; }
void oResize(Pass& o) {
    const Tensor&     a = o.at(0);
    const bool        old = o.n.op == "Upsample" || o.set < 11;
    const size_t      n = a.axes(), first = old ? 1 : 2;
    const std::string mode = o.word("mode", "nearest"), place = old ? "asymmetric" : o.word("coordinate_transformation_mode", "half_pixel"), round = old ? "floor" : o.word("nearest_mode", "round_prefer_floor");
    const std::string policy = o.word("keep_aspect_ratio_policy", "stretch");
    const bool        smooth = o.whole("antialias", 0) != 0, outside = o.whole("exclude_outside", 0) != 0;
    const double      cubic = o.number("cubic_coeff_a", -0.75), beyond = o.number("extrapolation_value", 0.0);
    std::vector<double> scale(n, 1.0), roi;
    Shape               s = a.shape, axes = o.wholes("axes");
    if (axes.empty()) for (size_t k = 0; k < n; ++k) axes.push_back(static_cast<long long>(k));
    if (!old && o.has(1)) {
        const Tensor t = convert(o.in[1], Number::F64);
        roi.assign(t.as<double>(), t.as<double>() + t.count());
    }
    std::vector<double> given;
    if (o.has(first) && o.in[first].count() > 0) {
        const Tensor t = convert(o.in[first], Number::F64);
        given.assign(t.as<double>(), t.as<double>() + t.count());
    } else if (const Attribute* const by = o.find("scales")) given = by->floats;
    if (!given.empty()) {
        if (given.size() != axes.size()) o.wrong("Resize: 'scales' has " + std::to_string(given.size()) + " numbers for " + std::to_string(axes.size()) + " axes");
        for (size_t k = 0; k < axes.size(); ++k) {
            const size_t x = axisOf(o, axes[k], n);
            o.need(given[k] > 0.0 && given[k] < 1e6, "Scale value should be greater than 0.");
            scale[x] = given[k], s[x] = static_cast<long long>(std::floor(static_cast<double>(static_cast<float>(static_cast<double>(a.shape[x]) * given[k]))));
        }
    } else {
        const Shape want = numbersOf(o.at(3));
        o.need(sensible(want, 0) && want.size() == axes.size(), "Resize: its 'sizes' do not fit the input");
        o.need(a.count() > 0, "Resize: there is nothing in the input");
        double      all = policy == "not_larger" ? kInf : 0.0;
        for (size_t k = 0; k < axes.size() && k < want.size(); ++k) {
            const size_t x = axisOf(o, axes[k], n);
            scale[x] = static_cast<double>(want[k]) / static_cast<double>(a.shape[x]), s[x] = want[k];
            all = policy == "not_larger" ? std::min(all, scale[x]) : std::max(all, scale[x]);
        }
        if (policy != "stretch")
            for (long long k : axes) {
                const size_t x = axisOf(o, k, n);
                scale[x] = all, s[x] = static_cast<long long>(std::floor(all * static_cast<double>(a.shape[x]) + 0.5));
            }
    }
    fits(Number::F64, s);
    for (long long& k : s) o.need(k <= 100000000, "Resize: the output would be too large"), k = std::max(0ll, k);
    Tensor t = convert(a, Number::F64);
    for (size_t x = 0; x < n; ++x) {
        const long long from = a.shape[x], to = s[x];
        if (from == 0) {  // (nothing stays nothing)
            Shape next = t.shape;
            next[x] = to, t = Tensor(Number::F64, next);
            continue;
        }
        const double    by = scale[x], wide = by * static_cast<double>(from);
        if (by == 1.0 && from == to && place != "tf_crop_and_resize") continue;
        double low = 0.0, high = 1.0;
        for (size_t k = 0; k < axes.size(); ++k)
            if (axisOf(o, axes[k], n) == x && roi.size() == 2 * axes.size()) low = roi[k], high = roi[k + axes.size()];
        // From which places of the source each place of the result comes: 'taps' are those of all of them, one behind the other.
        Taps                taps;
        std::vector<size_t> ends;
        std::vector<bool>   out;
        for (long long i = 0; i < to; ++i) {
            if (i % 1024 == 0) o.goOn();
            const double r = static_cast<double>(i), f = static_cast<double>(from);
            double       p = (r + 0.5) / by - 0.5;
            if (place == "asymmetric") p = r / by;
            else if (place == "align_corners") p = to == 1 ? 0.0 : r * (f - 1.0) / (wide - 1.0);
            else if (place == "pytorch_half_pixel") p = to > 1 ? p : 0.0;
            else if (place == "tf_half_pixel_for_nn") p = (r + 0.5) / by;
            else if (place == "half_pixel_symmetric") p = (r + 0.5) / by - 0.5 + f / 2.0 * (1.0 - static_cast<double>(to) / wide);
            else if (place == "tf_crop_and_resize") p = to > 1 ? low * (f - 1.0) + r * (high - low) * (f - 1.0) / static_cast<double>(to - 1) : 0.5 * (low + high) * (f - 1.0);
            out.push_back(place == "tf_crop_and_resize" && !(p >= 0.0 && p <= f - 1.0)), p = placed(p);
            const size_t first2 = taps.at.size();
            if (mode == "nearest") {
                const double c = round == "floor" ? std::floor(p) : round == "ceil" ? std::ceil(p) : round == "round_prefer_ceil" ? std::floor(p + 0.5) : std::ceil(p - 0.5);
                taps.at.push_back(static_cast<long long>(c)), taps.by.push_back(1.0);
            } else {
                const double narrow = smooth ? std::min(by, 1.0) : 1.0, reach = (mode == "cubic" ? 2.0 : 1.0) / narrow;
                const auto   weight = [&](double d) {
                    d = std::fabs(d * narrow);
                    if (mode != "cubic") return std::max(0.0, 1.0 - d);
                    return d <= 1.0 ? ((cubic + 2.0) * d - (cubic + 3.0)) * d * d + 1.0 : d < 2.0 ? ((cubic * d - 5.0 * cubic) * d + 8.0 * cubic) * d - 4.0 * cubic : 0.0;
                };
                double sum = 0.0;
                for (long long k = static_cast<long long>(std::floor(p - reach)) + 1, end = static_cast<long long>(std::ceil(p + reach)); k < end || taps.at.size() == first2; ++k) {
                    double w = weight(p - static_cast<double>(k));
                    if (outside && (k < 0 || k >= from)) w = 0.0;
                    taps.at.push_back(k), taps.by.push_back(w), sum += w;
                }
                for (size_t k = first2; k < taps.by.size() && (smooth || outside); ++k) taps.by[k] /= sum;
            }
            for (size_t k = first2; k < taps.at.size(); ++k) taps.at[k] = std::clamp(taps.at[k], 0ll, from - 1);
            ends.push_back(taps.at.size());
        }
        Shape next = t.shape;
        next[x] = to;
        Tensor     u(Number::F64, next);
        const Rows in(t.shape, x), into(next, x);
        for (size_t f = 0; f < in.front; ++f)
            for (size_t i = 0; i < ends.size(); ++i) {
                double* const z = u.as<double>() + (f * into.n + i) * in.behind;
                if (i % 256 == 0) o.goOn();
                for (size_t k = i ? ends[i - 1] : 0; k < ends[i]; ++k) {
                    const double* const y = t.as<double>() + (f * in.n + static_cast<size_t>(taps.at[k])) * in.behind;
                    const double        w = taps.by[k];
                    for (size_t b = 0; b < in.behind; ++b) z[b] += w * y[b];
                }
                if (out[i]) std::fill(z, z + in.behind, beyond);
            }
        o.work.steps += steps(u) * (mode == "nearest" ? 1.0 : mode == "linear" ? 3.0 : 6.0);
        t = u;
    }
    if (isWhole(a.kind) && mode != "nearest") {  // (they are rounded and stay within their kind)
        const double low = a.kind == Number::U8 ? 0.0 : -128.0, high = a.kind == Number::U8 ? 255.0 : 127.0;
        for (long long i = 0; i < t.count() && sizeOf(a.kind) == 1; ++i) t.as<double>()[i] = std::clamp(evenly(t.as<double>()[i]), low, high);
    }
    o.out.resize(1), o.out[0] = convert(t, a.kind);
}
void oGridSample(Pass& o) {
    const Tensor      a = convert(o.at(0, 3), Number::F64), g = convert(o.at(1, o.at(0).axes(), o.at(0).axes()), Number::F64);
    const std::string mode = o.word("mode", "linear"), pad = o.word("padding_mode", "zeros");
    const bool        corners = o.whole("align_corners", 0) != 0, near2 = mode == "nearest", cubic = mode == "cubic" || mode == "bicubic";
    const size_t      d = a.axes() - 2;
    o.need(g.shape.back() == static_cast<long long>(d) && g.shape[0] == a.shape[0] && a.count() > 0, "the grid does not fit the input");
    Shape             s{a.shape[0], a.shape[1]};
    s.insert(s.end(), g.shape.begin() + 1, g.shape.end() - 1);
    Tensor       r(Number::F64, s);
    const Shape  own = stepsOf(a.shape, 1);
    const size_t points = static_cast<size_t>(g.count()) / d / static_cast<size_t>(a.shape[0]), reach = near2 ? 1 : cubic ? 4 : 2;
    o.work.steps += steps(r) * 12.0;
    const auto mirrored = [&](double x, double low, double high) {
        const double span = high - low;
        if (span <= 0.0) return low;
        const double y = std::fmod(std::fabs(x - low), 2.0 * span);
        return low + (y > span ? 2.0 * span - y : y);
    };
    for (long long n = 0; n < a.shape[0]; ++n)
        for (size_t p = 0; p < points; ++p) {
            if (p % 1024 == 0) o.goOn();
            std::vector<Taps> taps(d);
            for (size_t k = 0; k < d; ++k) {
                const double m = static_cast<double>(a.shape[2 + k]), v = g.as<double>()[(static_cast<size_t>(n) * points + p) * d + (d - 1 - k)];
                double       x = corners ? (v + 1.0) / 2.0 * (m - 1.0) : ((v + 1.0) * m - 1.0) / 2.0;
                x = near2 ? evenly(placed(x)) : placed(x);
                const double base = near2 ? x : std::floor(x) - (cubic ? 1.0 : 0.0), f = x - std::floor(x);
                for (size_t q = 0; q < reach; ++q) {
                    double       at = base + static_cast<double>(q), w = 1.0;
                    const double e = std::fabs(x - at);
                    if (cubic) w = e <= 1.0 ? (1.25 * e - 2.25) * e * e + 1.0 : e < 2.0 ? ((-0.75 * e + 3.75) * e - 6.0) * e + 3.0 : 0.0;
                    else if (!near2) w = q ? f : 1.0 - f;
                    if (at < 0.0 || at > m - 1.0) {
                        if (pad == "zeros") w = 0.0;
                        else if (pad == "border") at = std::clamp(at, 0.0, m - 1.0);
                        else at = std::clamp(evenly(corners ? mirrored(at, 0.0, m - 1.0) : mirrored(at, -0.5, m - 0.5)), 0.0, m - 1.0);
                    }
                    taps[k].at.push_back(static_cast<long long>(std::clamp(at, 0.0, m - 1.0))), taps[k].by.push_back(w);
                }
            }
            for (long long c = 0; c < a.shape[1]; ++c) {
                double              sum = 0.0;
                std::vector<size_t> i(d, 0);
                for (bool more = true; more;) {
                    double    w = 1.0;
                    long long from = n * own[0] + c * own[1];
                    for (size_t k = 0; k < d; ++k) w *= taps[k].by[i[k]], from += taps[k].at[i[k]] * own[2 + k];
                    if (w != 0.0) sum += w * a.as<double>()[from];
                    more = false;
                    for (size_t k = d; k-- > 0 && !more;)
                        if (++i[k] < reach) more = true;
                        else i[k] = 0;
                }
                r.as<double>()[static_cast<size_t>((n * a.shape[1] + c)) * points + p] = sum;
            }
        }
    o.out.resize(1), o.out[0] = convert(r, o.at(0).kind);
}
void oAffineGrid(Pass& o) {
    const Tensor t = convert(o.at(0), Number::F64);
    const Shape  size = numbersOf(o.at(1));
    const bool   corners = o.whole("align_corners", 0) != 0;
    o.need(size.size() >= 3 && sensible(size, 1), "its 'size' does not fit");
    const size_t d = size.size() - 2;
    o.need(t.shape == Shape{size[0], static_cast<long long>(d), static_cast<long long>(d) + 1}, "'theta' does not fit its 'size'");
    Shape        s{size[0]};
    s.insert(s.end(), size.begin() + 2, size.end()), s.push_back(static_cast<long long>(d));
    Tensor          r(Number::F64, s);
    const long long points = r.count() / size[0] / static_cast<long long>(d);
    for (long long n = 0; n < size[0]; ++n)
        for (long long p = 0; p < points; ++p) {
            std::vector<double> x(d + 1, 1.0);
            long long           rest = p;
            for (size_t k = d; k-- > 0;) {
                const long long m = size[2 + k], i = rest % m;
                rest /= m;
                x[d - 1 - k] = corners ? (m > 1 ? -1.0 + 2.0 * static_cast<double>(i) / static_cast<double>(m - 1) : 0.0) : (2.0 * static_cast<double>(i) + 1.0) / static_cast<double>(m) - 1.0;
            }
            for (size_t k = 0; k < d; ++k)
                for (size_t j = 0; j <= d; ++j) r.as<double>()[static_cast<size_t>(n * points + p) * d + k] += t.as<double>()[(static_cast<size_t>(n) * d + k) * (d + 1) + j] * x[j];
        }
    o.work.steps += steps(r) * 4.0;
    o.out.resize(1), o.out[0] = convert(r, o.at(0).kind);
}

// ---- What detectors of things in pictures end with --------------------------------------------------------------------------------------------------
void oBoxes(Pass& o) {  // NonMaxSuppression
    const Tensor    box = convert(o.at(0, 3, 3), Number::F64), score = convert(o.at(1, 3, 3), Number::F64);
    const long long most = o.has(2) ? o.first(2) : 0, n = box.shape[1];
    o.need(box.shape[2] == 4 && box.shape[0] == score.shape[0] && score.shape[2] == n, "boxes and scores do not fit together");
    const double    alike = o.has(3) ? firstOf(o.in[3]) : 0.0, least = o.has(4) ? firstOf(o.in[4]) : -kInf;
    const bool      middle = o.whole("center_point_box", 0) != 0;
    std::vector<Big> found;
    const auto       corners = [&](const double* b, double* q) {
        if (middle) q[0] = b[1] - b[3] / 2.0, q[1] = b[0] - b[2] / 2.0, q[2] = b[1] + b[3] / 2.0, q[3] = b[0] + b[2] / 2.0;
        else q[0] = std::min(b[0], b[2]), q[1] = std::min(b[1], b[3]), q[2] = std::max(b[0], b[2]), q[3] = std::max(b[1], b[3]);
    };
    for (long long b = 0; b < score.shape[0]; ++b)
        for (long long c = 0; c < score.shape[1]; ++c) {
            const double* const    s = score.as<double>() + (b * score.shape[1] + c) * n;
            std::vector<long long> order, kept;
            for (long long i = 0; i < n; ++i)
                if (s[i] > least) order.push_back(i);
            std::stable_sort(order.begin(), order.end(), [&](long long p, long long q) { return s[p] > s[q]; });
            o.work.steps += static_cast<double>(n) * 6.0;
            for (long long i : order) {
                if (static_cast<long long>(kept.size()) >= most) break;
                o.goOn();
                double x[4], y[4];
                corners(box.as<double>() + (b * n + i) * 4, x);
                bool fine = true;
                for (long long k : kept) {
                    corners(box.as<double>() + (b * n + k) * 4, y);
                    const double both = std::max(0.0, std::min(x[2], y[2]) - std::max(x[0], y[0])) * std::max(0.0, std::min(x[3], y[3]) - std::max(x[1], y[1]));
                    const double all  = (x[2] - x[0]) * (x[3] - x[1]) + (y[2] - y[0]) * (y[3] - y[1]) - both;
                    o.work.steps += 12.0;
                    if (all > 0.0 && both / all > alike) {
                        fine = false;
                        break;
                    }
                }
                if (fine) kept.push_back(i), found.insert(found.end(), {b, c, i});
            }
        }
    Tensor& r = o.make(0, Number::I64, {static_cast<long long>(found.size()) / 3, 3});
    if (!found.empty()) std::memcpy(r.at(), found.data(), found.size() * 8);
}
void oRoiAlign(Pass& o) {
    const Tensor      a = convert(o.at(0, 4, 4), Number::F64), box = convert(o.at(1, 2, 2), Number::F64);
    const Shape       batch = numbersOf(o.at(2));
    o.need(box.shape[1] == 4 && static_cast<long long>(batch.size()) == box.shape[0] && a.count() > 0, "the boxes do not fit the input");
    for (long long k : batch) o.need(k >= 0 && k < a.shape[0], "a box lies in a picture that is not there");
    const std::string mode = o.word("mode", "avg");
    const bool        half = o.word("coordinate_transformation_mode", o.set >= 16 ? "half_pixel" : "output_half_pixel") == "half_pixel";
    const long long   h = o.whole("output_height", 1), w = o.whole("output_width", 1), given = o.whole("sampling_ratio", 0), high = a.shape[2], wide = a.shape[3];
    const double      by = o.number("spatial_scale", 1.0), shift = half ? 0.5 : 0.0;
    o.need(h >= 1 && w >= 1 && given >= 0 && given <= 10000, "its attributes make no sense");
    Tensor            r(Number::F64, {box.shape[0], a.shape[1], h, w});
    const auto        points = [&](double size) { return given > 0 ? given : std::max(1ll, static_cast<long long>(std::min(10000.0, std::ceil(placed(size))))); };
    for (long long n = 0; n < box.shape[0]; ++n) {
        const double* const b = box.as<double>() + n * 4;
        const double        x0 = b[0] * by - shift, y0 = b[1] * by - shift;
        double              x1 = b[2] * by - shift - x0, y1 = b[3] * by - shift - y0;
        if (!half) x1 = std::max(x1, 1.0), y1 = std::max(y1, 1.0);
        const double    dx = x1 / static_cast<double>(w), dy = y1 / static_cast<double>(h);
        const long long nx = points(dx), ny = points(dy);
        for (long long c = 0; c < a.shape[1]; ++c) {
            const double* const p = a.as<double>() + (batch[static_cast<size_t>(n)] * a.shape[1] + c) * high * wide;
            for (long long i = 0; i < h; ++i)
                for (long long j = 0; j < w; ++j) {
                    double sum = 0.0, most = -kInf;
                    for (long long q = 0; q < nx * ny; ++q) {
                        if (q % 4096 == 0) o.goOn();
                        double y = y0 + (static_cast<double>(i) + (static_cast<double>(q / nx) + 0.5) / static_cast<double>(ny)) * dy, x = x0 + (static_cast<double>(j) + (static_cast<double>(q % nx) + 0.5) / static_cast<double>(nx)) * dx;
                        if (!(y >= -1.0 && y <= static_cast<double>(high) && x >= -1.0 && x <= static_cast<double>(wide))) {
                            most = std::max(most, 0.0);
                            continue;
                        }
                        y = std::clamp(y, 0.0, static_cast<double>(high - 1)), x = std::clamp(x, 0.0, static_cast<double>(wide - 1));
                        const long long yl = static_cast<long long>(y), xl = static_cast<long long>(x), yh = std::min(yl + 1, high - 1), xh = std::min(xl + 1, wide - 1);
                        const double    fy = y - static_cast<double>(yl), fx = x - static_cast<double>(xl);
                        const double    v[4] = {p[yl * wide + xl] * (1 - fy) * (1 - fx), p[yl * wide + xh] * (1 - fy) * fx, p[yh * wide + xl] * fy * (1 - fx), p[yh * wide + xh] * fy * fx};
                        sum += v[0] + v[1] + v[2] + v[3], most = std::max(most, std::max(std::max(v[0], v[1]), std::max(v[2], v[3])));
                    }
                    r.as<double>()[((n * a.shape[1] + c) * h + i) * w + j] = mode == "max" ? most : sum / static_cast<double>(nx * ny);
                }
        }
        o.work.steps += static_cast<double>(a.shape[1] * h * w * nx * ny) * 8.0;
    }
    o.out.resize(1), o.out[0] = convert(r, o.at(0).kind);
}

// ---- Chance -------------------------------------------------------------------------------------------------------------------------------------
template <int how, bool like> void oRandom(Pass& o) {  // 0 even, 1 normal, 2 Bernoulli
    const Shape   s = like ? o.at(0).shape : o.wholes("shape");
    const Number    k = kindTo(o, "dtype", like ? (how == 2 || isReal(o.at(0).kind) ? o.at(0).kind : Number::F32) : Number::F32);
    const double  low = o.number(how == 1 ? "mean" : "low", 0.0), wide = how == 1 ? o.number("scale", 1.0) : o.number("high", 1.0) - low;
    static std::atomic<unsigned> luck{20260101u};  // (networks may run side by side)
    std::mt19937  g(o.find("seed") ? static_cast<unsigned>(static_cast<long long>(o.number("seed", 0.0) * 1000.0)) : luck.fetch_add(1));
    Tensor&       r = o.make(0, k, s);
    std::uniform_real_distribution<double> even(0.0, 1.0);
    std::normal_distribution<double>       normal(0.0, 1.0);
    o.work.steps += steps(r) * 10.0;
    for (long long i = 0; i < r.count(); ++i) {
        double x = how == 1 ? low + wide * normal(g) : low + wide * even(g);
        if constexpr (how == 2) {
            double p;
            take(o.at(0).kind, o.at(0).at() + i * sizeOf(o.at(0).kind), 0, 1, &p);
            x = even(g) < p ? 1.0 : 0.0;
        }
        put(k, r.at() + i * sizeOf(k), 0, 1, &x);
    }
}

// ---- Sound --------------------------------------------------------------------------------------------------------------------------------------
template <int how> void oWindow(Pass& o) {  // 0 Hann, 1 Hamming, 2 Blackman
    const long long n = o.first(0);
    const Number      k = kindTo(o, "output_datatype", Number::F32);
    const double    span = static_cast<double>(o.whole("periodic", 1) ? n : n - 1);
    Tensor&         r = o.make(0, k, {n});
    for (long long i = 0; i < n; ++i) {
        const double p = 2.0 * kPi * static_cast<double>(i) / span;
        const double x = how == 0 ? 0.5 - 0.5 * std::cos(p) : how == 1 ? 25.0 / 46.0 - 21.0 / 46.0 * std::cos(p) : 0.42 - 0.5 * std::cos(p) + 0.08 * std::cos(2.0 * p);
        put(k, r.at() + i * sizeOf(k), 0, 1, &x);
    }
}
void waves(std::vector<Pair>& x, bool back) {  // a Fourier transform of any length
    const size_t n = x.size();
    if ((n & (n - 1)) && n > 512) {  // (as a convolution, with transforms whose length is a power of two: Bluestein's way)
        size_t m = 1;
        while (m < 2 * n) m *= 2;
        std::vector<Pair> turn(n), p(m), q(m);
        for (size_t k = 0; k < n; ++k) turn[k] = std::polar(1.0, (back ? 1.0 : -1.0) * kPi * static_cast<double>(static_cast<unsigned long long>(k) * k % (2 * n)) / static_cast<double>(n)), p[k] = x[k] * turn[k];
        q[0] = 1.0;
        for (size_t k = 1; k < n; ++k) q[k] = q[m - k] = std::conj(turn[k]);
        waves(p, false), waves(q, false);
        for (size_t k = 0; k < m; ++k) p[k] *= q[k];
        waves(p, true);
        for (size_t k = 0; k < n; ++k) x[k] = p[k] * turn[k] / static_cast<double>(m);
        return;
    }
    if (n & (n - 1)) {
        std::vector<Pair> r(n), turn(n);
        for (size_t k = 0; k < n; ++k) turn[k] = std::polar(1.0, (back ? 2.0 : -2.0) * kPi * static_cast<double>(k) / static_cast<double>(n));
        for (size_t k = 0; k < n; ++k)
            for (size_t i = 0; i < n; ++i) r[k] += x[i] * turn[i * k % n];
        return void(x = r);
    }
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(x[i], x[j]);
    }
    for (size_t len = 2; len <= n; len *= 2)
        for (size_t k = 0; k < len / 2; ++k) {
            const Pair w = std::polar(1.0, (back ? 2.0 : -2.0) * kPi * static_cast<double>(k) / static_cast<double>(len));
            for (size_t i = k; i < n; i += len) {
                const Pair u = x[i], v = x[i + len / 2] * w;
                x[i] = u + v, x[i + len / 2] = u - v;
            }
        }
}
void oDft(Pass& o) {
    const Tensor    a = convert(o.at(0, 2), Number::F64);
    const bool      back = o.whole("inverse", 0) != 0, half = o.whole("onesided", 0) != 0;
    const size_t    axis = axisOf(o, o.set >= 20 ? (o.has(2) ? o.first(2) : -2) : o.whole("axis", 1), a.axes()), parts = static_cast<size_t>(a.shape.back());
    const long long n = o.has(1) ? o.first(1) : a.shape[axis];
    o.need(axis + 1 < a.axes() && (parts == 1 || parts == 2) && n >= 1 && n <= 30000000, "the input is no signal");
    Shape           s = a.shape, front(a.shape.begin(), a.shape.end() - 1);
    s[axis] = half ? n / 2 + 1 : n, s.back() = 2;
    Tensor     r(Number::F64, s);
    const Rows from(front, axis), to(Shape(s.begin(), s.end() - 1), axis);
    o.work.steps += steps(r) * 10.0;
    for (size_t k = 0; k < from.rows; ++k) {
        o.goOn();
        std::vector<Pair> x(static_cast<size_t>(n));
        for (size_t i = 0; i < x.size() && i < from.n; ++i) {
            const double* const p = a.as<double>() + (from.from(k) + i * from.step) * parts;
            x[i] = Pair(p[0], parts > 1 ? p[1] : 0.0);
        }
        waves(x, back);
        for (size_t i = 0; i < to.n; ++i) {
            double* const p = r.as<double>() + (to.from(k) + i * to.step) * 2;
            p[0] = x[i].real() / (back ? static_cast<double>(n) : 1.0), p[1] = x[i].imag() / (back ? static_cast<double>(n) : 1.0);
        }
    }
    o.out.resize(1), o.out[0] = convert(r, o.at(0).kind);
}
void oStft(Pass& o) {
    const Tensor    a = convert(o.at(0, 2, 3), Number::F64);
    const long long step = o.first(1), n = o.has(3) ? o.first(3) : o.at(2).count(), have = a.shape[1], parts = a.axes() > 2 ? a.shape[2] : 1;
    const Tensor    w = o.has(2) ? convert(o.in[2], Number::F64) : Tensor();
    const bool      half = o.whole("onesided", 1) != 0;
    o.need(step >= 1 && n >= 1 && n <= have && (parts == 1 || parts == 2) && (!w || w.count() >= n), "the frames do not fit the signal");
    const long long frames = (have - n) / step + 1, bins = half ? n / 2 + 1 : n;
    Tensor          r(Number::F64, {a.shape[0], frames, bins, 2});
    o.work.steps += steps(r) * 10.0;
    for (long long b = 0; b < a.shape[0]; ++b)
        for (long long f = 0; f < frames; ++f) {
            o.goOn();
            std::vector<Pair> x(static_cast<size_t>(n));
            for (long long i = 0; i < n; ++i) {
                const double* const p = a.as<double>() + (b * have + f * step + i) * parts;
                x[static_cast<size_t>(i)] = Pair(p[0], parts > 1 ? p[1] : 0.0) * (w ? w.as<double>()[i] : 1.0);
            }
            waves(x, false);
            for (long long i = 0; i < bins; ++i) r.as<double>()[((b * frames + f) * bins + i) * 2] = x[static_cast<size_t>(i)].real(), r.as<double>()[((b * frames + f) * bins + i) * 2 + 1] = x[static_cast<size_t>(i)].imag();
        }
    o.out.resize(1), o.out[0] = convert(r, o.at(0).kind);
}
void oMel(Pass& o) {
    const long long bins = o.first(0), n = o.first(1), rate = o.first(2), half = n / 2 + 1;
    const double    low = firstOf(o.at(3)), high = firstOf(o.at(4));
    const auto      mel = [](double f) { return 2595.0 * std::log10(1.0 + f / 700.0); };
    o.need(sensible({bins, n, rate}, 1), "its inputs make no sense");
    Tensor          r(Number::F64, {half, bins});
    std::vector<long long> at;
    for (long long k = 0; k < bins + 2; ++k) {
        const double m = mel(low) + static_cast<double>(k) * (mel(high) - mel(low)) / static_cast<double>(bins + 2);
        const double p = std::floor(static_cast<double>(n + 1) * 700.0 * (std::pow(10.0, m / 2595.0) - 1.0) / static_cast<double>(rate));
        o.need(std::fabs(p) < 2e8, "its inputs make no sense"), at.push_back(static_cast<long long>(p));
    }
    for (long long b = 0; b < bins; ++b) {
        const long long x = at[static_cast<size_t>(b)], y = at[static_cast<size_t>(b) + 1], z = at[static_cast<size_t>(b) + 2];
        const auto      put1 = [&](long long i, double v) { if (i >= 0 && i < half) r.as<double>()[i * bins + b] = v; };
        if (y == x) put1(y, 1.0);
        else for (long long i = x; i <= y; ++i) put1(i, static_cast<double>(i - x) / static_cast<double>(y - x));
        if (z > y) for (long long i = y; i < z; ++i) put1(i, static_cast<double>(z - i) / static_cast<double>(z - y));
    }
    o.out.resize(1), o.out[0] = convert(r, kindTo(o, "output_datatype", Number::F32));
}

// ---- Graphs within a layer ----------------------------------------------------------------------------------------------------------------------
std::vector<Tensor> runWithin(Pass& o, const Graph& g, const std::vector<Tensor>& in) {
    std::vector<Tensor> values = g.fixed;
    for (size_t k = 0; k < g.in.size() && k < in.size(); ++k) values[static_cast<size_t>(g.in[k])] = in[k];
    for (size_t k = 0; k < g.borrowed.size(); ++k) values[static_cast<size_t>(g.borrowed[k])] = o.in[o.n.own + g.first + k];
    runGraph(g, o.set, values, o.work, o.stop);
    std::vector<Tensor> r;
    for (int at : g.out)
        if (r.push_back(values[static_cast<size_t>(at)]); !r.back()) o.wrong("nothing has become of '" + g.ports[static_cast<size_t>(at)].name + "' in its graph");
    return r;
}
const Graph& graphIn(const Pass& o, const char* name) {
    const Attribute* const a = o.find(name);
    if (!a || !a->graph) o.wrong(std::string("it has no '") + name + "'");
    return *a->graph;
}
void oIf(Pass& o) { o.out = runWithin(o, graphIn(o, firstOf(o.at(0)) != 0.0 ? "then_branch" : "else_branch"), {}); }
Tensor stacked(const std::vector<Tensor>& all, const Port& like) {  // one behind the other along a new first axis
    if (all.empty()) {
        Shape s = like.shape;
        for (long long& n : s) n = std::max(0ll, n);
        return s.insert(s.begin(), 0), Tensor(like.kind, s);
    }
    Shape s = all[0].shape;
    s.insert(s.begin(), static_cast<long long>(all.size()));
    Tensor r(all[0].kind, s);
    for (size_t k = 0; k < all.size(); ++k)
        if (!all[k].all->empty()) std::memcpy(r.at() + k * all[0].all->size(), all[k].at(), std::min(all[k].all->size(), all[0].all->size()));
    return r;
}
void oLoop(Pass& o) {
    const Graph&        g = graphIn(o, "body");
    const Big           most = o.has(0) ? o.first(0) : std::numeric_limits<Big>::max();
    o.need(o.n.own >= 2 && g.out.size() + 1 >= o.n.own, "its 'body' does not fit its inputs");
    const size_t        kept = o.n.own - 2;
    bool                on = !o.has(1) || firstOf(o.in[1]) != 0.0;
    std::vector<Tensor> state(o.in.begin() + 2, o.in.begin() + static_cast<std::ptrdiff_t>(o.n.own));
    std::vector<std::vector<Tensor>> rows(g.out.size() - 1 - kept);
    for (Big i = 0; i < most && on; ++i) {
        if (i > 1000000) o.wrong("a loop that does not end");
        std::vector<Tensor> in{Tensor(Number::I64, {}), scalar(Number::Bool, 1.0)};
        *in[0].as<Big>() = i;
        in.insert(in.end(), state.begin(), state.end());
        const std::vector<Tensor> r = runWithin(o, g, in);
        on = firstOf(r[0]) != 0.0;
        for (size_t k = 0; k < kept; ++k) state[k] = r[1 + k];
        for (size_t k = 0; k < rows.size(); ++k) rows[k].push_back(r[1 + kept + k]);
    }
    o.out = state;
    for (size_t k = 0; k < rows.size(); ++k) o.out.push_back(stacked(rows[k], g.ports[static_cast<size_t>(g.out[1 + kept + k])]));
}
Tensor along(const Tensor& t, size_t axis, long long i) {  // one slice, without that axis
    Shape       s = t.shape;
    const Shape own = stepsOf(t.shape, sizeOf(t.kind));
    s[axis] = 1;
    Tensor r(t.kind, s);
    copyParts(sizeIn(t), r.at(), stepsOf(s, sizeOf(t.kind)), t.at() + i * own[axis], own, s);
    return s.erase(s.begin() + static_cast<std::ptrdiff_t>(axis)), viewOf(r, s);
}
void oScan(Pass& o) {
    if (o.set < 9) o.wrong("Scan of operator set 8 is not known here");
    const Graph& g = graphIn(o, "body");
    const size_t many = static_cast<size_t>(std::clamp(o.whole("num_scan_inputs", 1), 0ll, kLongAxis));
    o.need(many >= 1 && many <= o.n.own && g.out.size() + many >= o.n.own, "its 'body' does not fit its inputs");
    const size_t kept = o.n.own - many;
    const Shape  axes = o.wholes("scan_input_axes", Shape(many, 0)), way = o.wholes("scan_input_directions", Shape(many, 0));
    std::vector<Tensor>              state(o.in.begin(), o.in.begin() + static_cast<std::ptrdiff_t>(kept));
    std::vector<std::vector<Tensor>> rows(g.out.size() - kept);
    const Shape     outAxes = o.wholes("scan_output_axes", Shape(rows.size(), 0)), outWay = o.wholes("scan_output_directions", Shape(rows.size(), 0));
    o.need(axes.size() >= many && way.size() >= many && outAxes.size() >= rows.size() && outWay.size() >= rows.size(), "its attributes do not fit its inputs");
    const long long n = o.at(kept).shape[axisOf(o, axes[0], o.at(kept).axes())];
    for (size_t k = 0; k < many; ++k) o.need(o.at(kept + k).shape[axisOf(o, axes[k], o.at(kept + k).axes())] == n, "its inputs are not equally long");
    for (long long i = 0; i < n; ++i) {
        std::vector<Tensor> in = state;
        for (size_t k = 0; k < many; ++k) in.push_back(along(o.at(kept + k), axisOf(o, axes[k], o.at(kept + k).axes()), way[k] ? n - 1 - i : i));
        const std::vector<Tensor> r = runWithin(o, g, in);
        for (size_t k = 0; k < kept; ++k) state[k] = r[k];
        for (size_t k = 0; k < rows.size(); ++k) rows[k].push_back(r[kept + k]);
    }
    o.out = state;
    for (size_t k = 0; k < rows.size(); ++k) {
        if (outWay[k]) std::reverse(rows[k].begin(), rows[k].end());
        Tensor       t = stacked(rows[k], g.ports[static_cast<size_t>(g.out[kept + k])]);
        const size_t to = axisOf(o, outAxes[k], t.axes());
        if (to) {
            std::vector<size_t> order;
            for (size_t x = 1; x < t.axes(); ++x) order.push_back(x);
            order.insert(order.begin() + static_cast<std::ptrdiff_t>(to), 0), t = turnedTo(t, order);
        }
        o.out.push_back(t);
    }
}

struct Known {
    const char* name;
    LayerFn        fn;
};
constexpr Known kKnown[] = {
    {"Abs", oCurve<0, 1>}, {"Acos", oCurve<1, 15>}, {"Acosh", oCurve<2, 15>}, {"Asin", oCurve<3, 15>}, {"Asinh", oCurve<4, 15>}, {"Atan", oCurve<5, 15>}, {"Atanh", oCurve<6, 15>}, {"Ceil", oCurve<7, 1>}, {"Cos", oCurve<8, 12>},
    {"Cosh", oCurve<9, 15>}, {"Erf", oCurve<10, 15>}, {"Exp", oCurve<11, 10>}, {"Floor", oCurve<12, 1>}, {"Log", oCurve<13, 10>}, {"Neg", oCurve<14, 1>}, {"Reciprocal", oCurve<15, 2>}, {"Round", oCurve<16, 1>},
    {"Sigmoid", oCurve<17, 11>}, {"Sign", oCurve<18, 1>}, {"Sin", oCurve<19, 12>}, {"Sinh", oCurve<20, 15>}, {"Sqrt", oCurve<21, 3>}, {"Tan", oCurve<22, 15>}, {"Tanh", oCurve<23, 13>}, {"Relu", oCurve<24, 1>},
    {"Softplus", oCurve<25, 15>}, {"Softsign", oCurve<26, 3>}, {"HardSwish", oCurve<27, 2>}, {"Mish", oCurve<28, 25>}, {"LeakyRelu", oLeaky}, {"Elu", oElu}, {"Celu", oCelu}, {"Selu", oSelu}, {"HardSigmoid", oHardSigmoid},
    {"ThresholdedRelu", oThresholded}, {"Shrink", oShrink}, {"Gelu", oGelu}, {"Swish", oSwish}, {"Clip", oClip}, {"IsNaN", oIsNan}, {"IsInf", oIsInf}, {"Not", oNot}, {"BitwiseNot", oBitNot}, {"Identity", oSame}, {"OptionalGetElement", oSame}, {"OptionalHasElement", oThere}, {"Dropout", oDropout},
    {"Cast", oCast}, {"CastLike", oCastLike}, {"Add", oTwo<tAdd>}, {"Sub", oTwo<tSub>}, {"Mul", oTwo<tMul>}, {"Div", oTwo<tDiv>}, {"Pow", oTwo<tPow>}, {"Mod", oMod}, {"BitwiseAnd", oTwo<tAnd>}, {"BitwiseOr", oTwo<tOr>},
    {"BitwiseXor", oTwo<tXor>}, {"BitShift", oShift}, {"Equal", oTwo<tEqual>}, {"Less", oTwo<tLess>}, {"LessOrEqual", oTwo<tLessEqual>}, {"Greater", oTwo<tGreater>}, {"GreaterOrEqual", oTwo<tGreaterEqual>}, {"And", oTwo<tBoth>},
    {"Or", oTwo<tEither>}, {"Xor", oTwo<tOneOf>}, {"PRelu", oPrelu}, {"Max", oMany<tMax, false>}, {"Min", oMany<tMin, false>}, {"Sum", oMany<tAdd, false>}, {"Mean", oMany<tAdd, true>}, {"Where", oWhere},
    {"Reshape", oReshape}, {"Flatten", oFlatten}, {"Squeeze", oSqueeze}, {"Unsqueeze", oUnsqueeze}, {"Transpose", oTranspose}, {"Concat", oConcat}, {"Split", oSplit}, {"Slice", oSlice}, {"Expand", oExpand}, {"Tile", oTile},
    {"Pad", oPad}, {"Shape", oShape}, {"Size", oSize}, {"Constant", oConstant}, {"ConstantOfShape", oConstantOfShape}, {"Range", oRange}, {"EyeLike", oEye}, {"DepthToSpace", oDepth}, {"SpaceToDepth", oSpace}, {"Trilu", oTrilu},
    {"CenterCropPad", oCenter}, {"Gather", oGather}, {"GatherElements", oGatherElements}, {"GatherND", oGatherNd}, {"ScatterND", oScatterNd}, {"ScatterElements", oScatter}, {"Scatter", oScatter}, {"NonZero", oNonZero},
    {"Compress", oCompress}, {"OneHot", oOneHot}, {"ReverseSequence", oReverse}, {"TopK", oTopK}, {"Unique", oUnique}, {"ReduceSum", oReduce<fSum>}, {"ReduceMean", oReduce<fMean>}, {"ReduceMax", oReduce<fMax>},
    {"ReduceMin", oReduce<fMin>}, {"ReduceProd", oReduce<fProd>}, {"ReduceL1", oReduce<fL1>}, {"ReduceL2", oReduce<fL2>}, {"ReduceLogSum", oReduce<fLogSum>}, {"ReduceLogSumExp", oReduce<fLogSumExp>},
    {"ReduceSumSquare", oReduce<fSumSquare>}, {"ArgMax", oArg<true>}, {"ArgMin", oArg<false>}, {"CumSum", oRunning<false>}, {"CumProd", oRunning<true>}, {"Softmax", oSoftmax<0>}, {"LogSoftmax", oSoftmax<1>},
    {"Hardmax", oSoftmax<2>}, {"Resize", oResize}, {"Upsample", oResize}, {"GridSample", oGridSample}, {"AffineGrid", oAffineGrid}, {"NonMaxSuppression", oBoxes}, {"RoiAlign", oRoiAlign}, {"RandomUniform", oRandom<0, false>},
    {"RandomNormal", oRandom<1, false>}, {"RandomUniformLike", oRandom<0, true>}, {"RandomNormalLike", oRandom<1, true>}, {"Bernoulli", oRandom<2, true>}, {"HannWindow", oWindow<0>}, {"HammingWindow", oWindow<1>},
    {"BlackmanWindow", oWindow<2>}, {"DFT", oDft}, {"STFT", oStft}, {"MelWeightMatrix", oMel}, {"If", oIf}, {"Loop", oLoop}, {"Scan", oScan}};

}  // namespace

LayerFn opNamed(const std::string& domain, const std::string& name) {
    if (domain.empty())
        for (const Known& k : kKnown)
            if (name == k.name) return k.fn;
    if (domain == "com.microsoft" && name == "Gelu") return oGelu;
    return domain == "ai.onnx.ml" ? learnedNamed(name) : sumsNamed(domain, name);
}

}  // namespace ckt
