// =============================================================================
//  circuit/network_lite.cpp  -  the layers of TensorFlow Lite
// =============================================================================
//  Pictures lie here with their channels last. With floating-point numbers the layers are
//  those of network_ops.cpp and network_sums.cpp, with the axes turned round.
//
//  Numbers of 8 bits stand for others: (x - zero) * scale. The boards work on them with whole
//  numbers alone, and so does the lab: a factor is a whole number of 32 bits and a shift, and
//  what is lost is rounded as TensorFlow Lite Micro does it. So the results are the same to the
//  last bit (gemmlowp's fixed-point arithmetic for the curves, too).
//
//  'set' is 1 for a microcontroller; a Raspberry Pi takes the curves from tables made with
//  floating-point numbers, which can differ by one step.
// =============================================================================
#include "network.hpp"
#include "network_curves.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <type_traits>

namespace ckt {
namespace {

size_t at0(long long n) { return static_cast<size_t>(n); }
double steps(const Tensor& t) { return static_cast<double>(t.count()); }

// ---- Factors made of whole numbers ----------------------------------------------------------------------------------------------------------------
constexpr int kLeast = std::numeric_limits<int>::min(), kMost = std::numeric_limits<int>::max();
struct Factor {
    int by = 0, shift = 0;  // by * 2^(shift - 31)
};
Factor factorOf(double x) {
    Factor r;
    if (x == 0.0) return r;
    long long q = static_cast<long long>(std::round(std::frexp(x, &r.shift) * 2147483648.0));
    if (q == (1ll << 31)) q /= 2, ++r.shift;
    if (r.shift < -31) r.shift = 0, q = 0;
    return r.by = static_cast<int>(q), r;
}
int high(int a, int b) {  // the upper half of twice the product, rounded
    if (a == b && a == kLeast) return kMost;
    const long long ab = static_cast<long long>(a) * b;
    return static_cast<int>((ab + (ab >= 0 ? (1 << 30) : 1 - (1 << 30))) / (1ll << 31));
}
int halved(int x, int times) {  // divided by 2^times, rounded; halves away from 0
    if (times <= 0) return x;
    const int mask = static_cast<int>((1ll << times) - 1), rest = x & mask;
    return (x >> times) + (rest > (mask >> 1) + (x < 0 ? 1 : 0) ? 1 : 0);
}
int doubled(int x, int times) { return static_cast<int>(static_cast<unsigned>(x) << std::min(31, std::max(0, times))); }
int scaledBy(int x, const Factor& f) { return halved(high(doubled(x, f.shift), f.by), -f.shift); }

// Numbers between -1 and 1 as whole ones of 32 bits (2^31 stands for 1), or with some bits in front of the point.
int widened(int x, int bits) {  // 2^bits times, but not beyond the ends
    const int end = (1 << (31 - bits)) - 1;
    return x > end ? kMost : x < -end ? kLeast : doubled(x, bits);
}
int expSmall(int a) {  // e^a for -1/4 <= a < 0
    const int x = a + (1 << 28), x2 = high(x, x), x3 = high(x2, x), x4 = high(x2, x2), more = halved(high(halved(x4, 2) + x3, 715827883) + x2, 1);
    return 1895147668 + high(1895147668, x + more);
}
int expBelow(int a, int front) {  // e^a for a <= 0, with so many bits in front of the point
    if (a == 0) return kMost;
    static const int kSteps[] = {1672461947, 1302514674, 790015084, 290630308, 39332535, 720401, 242};  // e^-1/4, e^-1/2 ... e^-16
    const int        behind = 31 - front, quarter = 1 << (behind - 2), part = (a & (quarter - 1)) - quarter, rest = part - a;
    int              r = expSmall(widened(part, front));
    for (int e = -2; e < 5 && front > e; ++e)
        if (rest & (1 << (behind + e))) r = high(r, kSteps[e + 2]);
    return r;
}
int inverse(int a) {  // for 0 <= a <= 1: x with (1 + a) / 2 * x = 1, two bits in front of the point
    const long long sum = static_cast<long long>(a) + kMost;
    const int       half = static_cast<int>((sum + 1) / 2);
    int             x = 1515870810 + high(half, -1010580540);
    for (int i = 0; i < 3; ++i) x += widened(high(x, (1 << 29) - high(half, x)), 2);
    return x;
}
int logistic(int a) {  // four bits in front of the point
    if (a == 0) return 1 << 30;
    const int r = widened(inverse(expBelow(a > 0 ? -a : a, 4)), 1);
    return a > 0 ? r : kMost - r;
}
int tangent(int a) {
    if (a == 0) return 0;
    const int r = widened(inverse(expBelow(a > 0 ? -a : a, 5)) - (1 << 29), 2);
    return a > 0 ? r : -r;
}
int radius(int front, int shift) { return static_cast<int>(std::floor(static_cast<double>((1 << front) - 1) * static_cast<double>(1ll << (31 - front)) / static_cast<double>(1ll << std::clamp(shift, 0, 62)))); }

// ---- Tensors with a scale -------------------------------------------------------------------------------------------------------------------------
bool   coded(const Port& p) { return !p.scale.empty() && isWhole(p.kind) && p.kind != Number::I32 && p.kind != Number::I64; }
double scaleOf(const Port& p, size_t k = 0) { return p.scale.empty() ? 1.0 : static_cast<double>(p.scale[p.scale.size() == 1 ? 0 : k % p.scale.size()]); }
int    zeroOf(const Port& p, size_t k = 0) { return p.zero.empty() ? 0 : static_cast<int>(p.zero[p.zero.size() == 1 ? 0 : k % p.zero.size()]); }
void   ends(Number k, int& low, int& high2) { low = k == Number::I8 ? -128 : k == Number::U8 ? 0 : k == Number::I16 ? -32768 : kLeast, high2 = k == Number::I8 ? 127 : k == Number::U8 ? 255 : k == Number::I16 ? 32767 : kMost; }
Tensor realOf(const Tensor& t, const Port& p) {  // what the numbers stand for
    if (!isWhole(t.kind) || p.scale.empty()) return convert(t, Number::F32);
    Tensor       r(Number::F32, t.shape);
    const Tensor w = convert(t, Number::I32);
    size_t       behind = 1;
    for (size_t k = p.axis + 1; k < t.axes(); ++k) behind *= at0(t.shape[k]);
    for (size_t i = 0; i < at0(t.count()); ++i) {
        const size_t c = p.scale.size() == 1 ? 0 : i / behind % p.scale.size();
        r.as<float>()[i] = static_cast<float>(scaleOf(p, c) * static_cast<double>(w.as<int>()[i] - zeroOf(p, c)));
    }
    return r;
}
Tensor codeOf(const Tensor& t, const Port& p) {
    if (!isWhole(p.kind) || p.scale.empty()) return convert(t, p.kind);
    Tensor      r(Number::I32, t.shape);
    const Tensor x = convert(t, Number::F32);
    const float by = static_cast<float>(scaleOf(p));
    int         low, high2;
    ends(p.kind, low, high2);
    for (long long i = 0; i < t.count(); ++i) r.as<int>()[i] = static_cast<int>(std::clamp(static_cast<double>(std::round(x.as<float>()[i] / by)) + zeroOf(p), static_cast<double>(low), static_cast<double>(high2)));
    return convert(r, p.kind);
}
Tensor wholes(const Tensor& t) { return convert(t, Number::I32); }
void   limits(const Pass& o, int& low, int& high2) {  // what the curve after a layer leaves
    const Port& p = o.portOut(0);
    ends(p.kind, low, high2);
    const auto at = [&](double x) { return zeroOf(p) + static_cast<int>(std::round(static_cast<float>(x) / static_cast<float>(scaleOf(p)))); };
    const int  how = static_cast<int>(o.whole("activation", 0));
    if (how == 1 || how == 3) low = std::max(low, at(0.0));
    if (how == 2) low = std::max(low, at(-1.0)), high2 = std::min(high2, at(1.0));
    if (how == 3) high2 = std::min(high2, at(6.0));
}
void bend(Pass& o, Tensor& t) {  // the same with floating-point numbers
    const long long how = o.whole("activation", 0);
    if (how == 0) return;
    o.work.steps += steps(t);
    float* const p = t.as<float>();
    const float  high2 = how == 2 ? 1.0f : how == 3 ? 6.0f : std::numeric_limits<float>::infinity();
    shareRows(at0(t.count()), (how == 4 ? 12.0 : 2.0) * steps(t), [&](size_t i, size_t to) {
        if (how == 4) inPairs(p + i, p + i, to - i, tanhOf);
        else clip(to - i, p + i, how == 2 ? -1.0f : 0.0f, high2, p + i);
    });
}

// ---- With the help of ONNX's layers ----------------------------------------------------------------------------------------------------------------
Attribute whole(long long i) {
    Attribute a;
    return a.i = i, a;
}
Attribute word(const char* s) {
    Attribute a;
    return a.s = s, a;
}
Attribute list(Shape s) {
    Attribute a;
    return a.ints = std::move(s), a;
}
Attribute number(double f) {
    Attribute a;
    return a.f = f, a;
}
std::vector<Tensor> many(Pass& o, const char* name, std::vector<Tensor> in, Attributes with = {}, size_t outs = 1, int set = 18) {
    Node n;
    n.op = name, n.name = o.n.name, n.with = std::move(with), n.own = in.size(), n.fn = opNamed("", name);
    for (size_t k = 0; k < outs; ++k) n.out.push_back(static_cast<int>(k));
    Pass p{n, o.g, set, std::move(in), {}, {}, o.stop};
    if (!n.fn) o.wrong(std::string("the lab lacks ") + name);
    n.fn(p);
    o.work += p.work;
    return std::move(p.out);
}
Tensor by(Pass& o, const char* name, std::vector<Tensor> in, Attributes with = {}, int set = 18) { return many(o, name, std::move(in), std::move(with), 1, set)[0]; }
Tensor numbers(const Shape& s) {
    Tensor t(Number::I64, {static_cast<long long>(s.size())});
    if (!s.empty()) std::memcpy(t.at(), s.data(), s.size() * 8);
    return t;
}
Tensor one(Number k, int v) {
    Tensor    t(k, {});
    const Big x = v;
    return put(k, t.at(), 0, 1, &x), t;
}
void   give(Pass& o, const Tensor& t) { o.out.assign(1, t); }
void   giveKind(Pass& o, const Tensor& t) { o.out.assign(1, convert(t, o.portOut(0).kind)); }
Tensor inward(const Tensor& t) { return turnedTo(t, {0, 3, 1, 2}); }   // the channels in front of the picture
Tensor outward(const Tensor& t) { return turnedTo(t, {0, 2, 3, 1}); }

// A layer whose numbers of 8 bits are worked on as those that they stand for.
template <class F> void asReals(Pass& o, F f) {
    std::vector<Tensor> in;
    (void)o.at(0);
    for (size_t k = 0; k < o.in.size(); ++k) in.push_back(!o.in[k] || !coded(o.portIn(k)) ? o.in[k] : realOf(o.in[k], o.portIn(k)));
    Tensor r = f(in);
    if (r.kind == Number::F32 && o.portOut(0).kind == Number::F32) bend(o, r);
    o.out.assign(1, coded(o.portOut(0)) && !isWhole(r.kind) ? codeOf(r, o.portOut(0)) : convert(r, o.portOut(0).kind));
}
struct Same {
    int         code;
    const char* name;
};
constexpr Same kOne[] = {{8, "Floor"}, {47, "Exp"}, {59, "Neg"}, {66, "Sin"}, {73, "Log"}, {75, "Sqrt"}, {87, "Not"}, {101, "Abs"}, {104, "Ceil"}, {108, "Cos"}, {111, "Elu"}, {116, "Round"}, {117, "HardSwish"}, {158, "Sign"}};
constexpr Same kTwo[] = {{42, "Div"}, {55, "Max"}, {57, "Min"}, {58, "Less"}, {61, "Greater"}, {62, "GreaterOrEqual"}, {63, "LessOrEqual"}, {71, "Equal"}, {78, "Pow"}, {84, "Or"}, {86, "And"}, {95, "Mod"}, {106, "Sum"}};
template <int code> void lOne(Pass& o) {
    for (const Same& s : kOne) if (s.code == code) return asReals(o, [&](const std::vector<Tensor>& in) { return by(o, s.name, {in[0]}); });
}
template <int code> void lTwo(Pass& o) {
    for (const Same& s : kTwo) if (s.code == code) return asReals(o, [&](const std::vector<Tensor>& in) { return by(o, s.name, in); });
}
void lNotEqual(Pass& o) {
    asReals(o, [&](const std::vector<Tensor>& in) { return by(o, "Not", {by(o, "Equal", in)}); });
}
void lRsqrt(Pass& o) {
    asReals(o, [&](const std::vector<Tensor>& in) { return by(o, "Reciprocal", {by(o, "Sqrt", {in[0]})}); });
}
void lSquare(Pass& o) {
    asReals(o, [&](const std::vector<Tensor>& in) { return by(o, "Mul", {in[0], in[0]}); });
}
void lSquaredDifference(Pass& o) {
    asReals(o, [&](const std::vector<Tensor>& in) {
        const Tensor d = by(o, "Sub", in);
        return by(o, "Mul", {d, d});
    });
}
void lFloorDiv(Pass& o) {
    asReals(o, [&](const std::vector<Tensor>& in) {
        if (!isWhole(in[0].kind)) return by(o, "Floor", {by(o, "Div", in)});
        return by(o, "Div", {by(o, "Sub", {in[0], by(o, "Mod", in)}), in[1]});
    });
}
void lGelu(Pass& o) {
    asReals(o, [&](const std::vector<Tensor>& in) { return by(o, "Gelu", {in[0]}, {{"approximate", word(o.whole("approximate", 0) ? "tanh" : "none")}}); });
}
template <int how> void lClip(Pass& o) {  // Relu ... for themselves
    const Tensor& x = o.at(0);
    if (!coded(o.portIn(0))) {
        Tensor r = convert(x, Number::F32);
        if (r.all == x.all) r.all = std::make_shared<std::string>(*x.all);
        for (long long i = 0; i < r.count(); ++i) {
            float& v = r.as<float>()[i];
            v = how == 19 ? std::max(0.0f, v) : how == 20 ? std::clamp(v, -1.0f, 1.0f) : how == 21 ? std::clamp(v, 0.0f, 6.0f) : std::clamp(v, 0.0f, 1.0f);
        }
        o.work.steps += steps(x);
        return giveKind(o, r);
    }
    const Port & a = o.portIn(0), &b = o.portOut(0);
    const Factor f = factorOf(scaleOf(a) / scaleOf(b));
    int          low, high2;
    ends(b.kind, low, high2);
    const auto at = [&](double v) { return zeroOf(b) + static_cast<int>(std::round(static_cast<float>(v) / static_cast<float>(scaleOf(b)))); };
    low = std::max(low, at(how == 20 ? -1.0 : 0.0));
    if constexpr (how != 19) high2 = std::min(high2, at(how == 21 ? 6.0 : 1.0));
    Tensor r = wholes(x);
    for (long long i = 0; i < r.count(); ++i) r.as<int>()[i] = std::clamp(zeroOf(b) + scaledBy(r.as<int>()[i] - zeroOf(a), f), low, std::max(low, high2));
    o.work.steps += steps(x) * 3.0;
    giveKind(o, r);
}
template <bool each> void lLeaky(Pass& o) {  // LeakyRelu, and PRelu with a slope for each
    const Port &a = o.portIn(0), &b = o.portOut(0);
    if (!coded(a)) return asReals(o, [&](const std::vector<Tensor>& in) { return each ? by(o, "PRelu", in) : by(o, "LeakyRelu", {in[0]}, {{"alpha", number(o.number("alpha", 0.0))}}); });
    const Factor f = factorOf(scaleOf(a) / scaleOf(b)), g = factorOf(scaleOf(a) * (each ? scaleOf(o.portIn(1)) : o.number("alpha", 0.0)) / scaleOf(b));
    Tensor       r = wholes(o.at(0));
    const Tensor slope = each ? wholes(by(o, "Expand", {o.at(1), numbers(r.shape)})) : Tensor();
    int          low, high2;
    ends(b.kind, low, high2);
    for (long long i = 0; i < r.count(); ++i) {
        const int x = r.as<int>()[i] - zeroOf(a);
        r.as<int>()[i] = std::clamp(zeroOf(b) + (x >= 0 ? scaledBy(x, f) : scaledBy(each ? x * (slope.as<int>()[i] - zeroOf(o.portIn(1))) : x, g)), low, high2);
    }
    o.work.steps += steps(r) * 3.0;
    giveKind(o, r);
}
template <bool tanh2> void lCurve(Pass& o) {
    const Port &a = o.portIn(0), &b = o.portOut(0);
    if (!coded(a) || o.set == 0 || a.kind == Number::I16) return asReals(o, [&](const std::vector<Tensor>& in) { return by(o, tanh2 ? "Tanh" : "Sigmoid", {in[0]}); });
    const Factor f = factorOf(scaleOf(a) * static_cast<double>(1 << 27));
    const int    reach = radius(4, f.shift);
    Tensor       r = wholes(o.at(0));
    int          low, high2;
    ends(b.kind, low, high2);
    for (long long i = 0; i < r.count(); ++i) {
        const int x = r.as<int>()[i] - zeroOf(a);
        r.as<int>()[i] = x <= -reach ? low : x >= reach ? high2 : tanh2 ? std::clamp(halved(tangent(scaledBy(x, f)), 24), low, high2) : std::clamp(halved(logistic(scaledBy(x, f)), 23) + low, low, high2);
    }
    o.work.steps += steps(r) * 25.0;
    giveKind(o, r);
}

// ---- Two at a time ------------------------------------------------------------------------------------------------------------------------------
template <class F> Tensor pairs(Pass& o, F f) {  // whole numbers of 32 bits
    const Tensor a = wholes(o.at(0)), b = wholes(o.at(1));
    const Shape  s = by(o, "Add", {a, b}).shape;
    const Tensor x = a.shape == s ? a : by(o, "Expand", {a, numbers(s)}), y = b.shape == s ? b : by(o, "Expand", {b, numbers(s)});
    Tensor       r(Number::I32, s);
    for (size_t i = 0, n = at0(r.count()); i < n; ++i) r.as<int>()[i] = f(x.as<int>()[i], y.as<int>()[i]);
    o.work.steps += steps(r) * 4.0;
    return r;
}
template <bool minus> void lAdd(Pass& o) {
    const Port &a = o.portIn(0), &b = o.portIn(1), &c = o.portOut(0);
    if (!coded(a) || !coded(c)) return asReals(o, [&](const std::vector<Tensor>& in) { return by(o, minus ? "Sub" : "Add", in); });
    const int    more = c.kind == Number::I16 ? 15 : 20;
    const double twice = 2.0 * std::max(scaleOf(a), scaleOf(b));
    const Factor fa = factorOf(scaleOf(a) / twice), fb = factorOf(scaleOf(b) / twice), fc = factorOf(twice / (static_cast<double>(1 << more) * scaleOf(c)));
    int          low, high2;
    limits(o, low, high2);
    const int za = zeroOf(a), zb = zeroOf(b), zc = zeroOf(c);
    giveKind(o, pairs(o, [&](int x, int y) {
        const int p = scaledBy((x - za) * (1 << more), fa), q = scaledBy((y - zb) * (1 << more), fb);
        return std::clamp(scaledBy(minus ? p - q : p + q, fc) + zc, low, high2);
    }));
}
void lMul(Pass& o) {
    const Port &a = o.portIn(0), &b = o.portIn(1), &c = o.portOut(0);
    if (!coded(a) || !coded(c)) return asReals(o, [&](const std::vector<Tensor>& in) { return by(o, "Mul", in); });
    const Factor f = factorOf(scaleOf(a) * scaleOf(b) / scaleOf(c));
    int          low, high2;
    limits(o, low, high2);
    const int za = zeroOf(a), zb = zeroOf(b), zc = zeroOf(c);
    giveKind(o, pairs(o, [&](int x, int y) { return std::clamp(zc + scaledBy((x - za) * (y - zb), f), low, high2); }));
}

// ---- Layers that multiply and add up --------------------------------------------------------------------------------------------------------------
// The sums of whole numbers become numbers of 8 bits: each channel has a factor of its own.
void settle(Pass& o, Tensor& sums, const Port& a, const Port& b, const Tensor& bias, size_t behind) {
    const Port&         c = o.portOut(0);
    int                 low, high2;
    limits(o, low, high2);
    o.need(!bias || bias.count() > 0, "its bias is empty");
    std::vector<Factor> f;
    for (size_t k = 0; k < std::max<size_t>(1, b.scale.size()); ++k) f.push_back(factorOf(scaleOf(a) * scaleOf(b, k) / scaleOf(c)));
    const Tensor plus = bias ? wholes(bias) : Tensor();
    const size_t channels = bias ? at0(bias.count()) : f.size();
    const int    zero = zeroOf(c);
    int* const   p = sums.as<int>();
    o.need(f.size() == 1 || f.size() == channels, "its bias and its scales do not fit each other");
    shareRows(at0(sums.count()), 12.0 * steps(sums), [&](size_t i, size_t to) {
        size_t k = i / behind % channels, left = behind - i % behind;
        while (i < to) {
            const unsigned more = plus ? static_cast<unsigned>(plus.as<int>()[k]) : 0u;
            const Factor   by2 = f[f.size() == 1 ? 0 : k];
            for (const size_t end = std::min(to, i + left); i < end; ++i) p[i] = std::clamp(scaledBy(static_cast<int>(static_cast<unsigned>(p[i]) + more), by2) + zero, low, high2);
            left = behind, k = k + 1 == channels ? 0 : k + 1;
        }
    });
    o.work.steps += steps(sums) * 3.0;
}
Attributes windowWith(const Pass& o) {
    return {{"auto_pad", word(o.whole("padding", 0) ? "VALID" : "SAME_UPPER")}, {"strides", list({std::max(1ll, o.whole("stride_h", 1)), std::max(1ll, o.whole("stride_w", 1))})}};
}
// Weights of 8 bits with an input of floating-point numbers: the input goes through 8 bits, too, each picture with a scale of its own.
Tensor coarse(const Tensor& t) {
    Tensor       r = t;
    r.all = std::make_shared<std::string>(*t.all);
    const size_t n = at0(t.shape.empty() ? 1 : t.shape[0]), each = n ? at0(t.count()) / n : 0;
    for (size_t k = 0; k < n; ++k) {
        float* const p = r.as<float>() + k * each;
        float        low = 0.0f, top = 0.0f;
        for (size_t i = 0; i < each; ++i) low = std::min(low, p[i]), top = std::max(top, p[i]);
        if (low == top) continue;
        const double by2 = (static_cast<double>(top) - static_cast<double>(low)) / 255.0, a = -128.0 - static_cast<double>(low) / by2, b = 127.0 - static_cast<double>(top) / by2;
        const double zero = std::clamp(std::round(128.0 - static_cast<double>(low) / by2 < 127.0 + static_cast<double>(top) / by2 ? a : b), -128.0, 127.0);
        const float  back = 1.0f / static_cast<float>(by2);
        for (size_t i = 0; i < each; ++i) p[i] = static_cast<float>((std::clamp(std::round(zero + static_cast<double>(p[i] * back)), -128.0, 127.0) - zero) * by2);
    }
    return r;
}
std::vector<short> shorts(const Tensor& t, int zero) {
    const size_t       n = at0(t.count());
    std::vector<short> r(n);
    if (t.kind == Number::I8 || t.kind == Number::U8) {
        shareRows(n, steps(t), [&](size_t i, size_t to) { toShorts(to - i, t.at() + i, t.kind, static_cast<short>(zero), &r[i]); });
        return r;
    }
    const Tensor w = wholes(t);
    for (size_t i = 0; i < n; ++i) r[i] = static_cast<short>(w.as<int>()[i] - zero);
    return r;
}
// The usual filters go over a picture whose channels come last as it is: what one sees at a place is nearly a piece of that. False: this one does not.
struct Glide {
    long long n, h, w, c, m, kh, kw, sh, sw, dh, dw, oh, ow, top, left;
    bool      deep, fits;
    Glide(const Pass& o, const Shape& x, const Shape& f, bool each)
        : n(x[0]), h(x[1]), w(x[2]), c(x[3]), m(each ? x[3] : f[0]), kh(f[1]), kw(f[2]), sh(std::max(1ll, o.whole("stride_h", 1))), sw(std::max(1ll, o.whole("stride_w", 1))),
          dh(std::max(1ll, o.whole("dilation_h", 1))), dw(std::max(1ll, o.whole("dilation_w", 1))), oh(0), ow(0), top(0), left(0), deep(each), fits(false) {
        if (std::max({kh, kw, sh, sw, dh, dw}) > 100000 || std::min({n, h, w, c, m, kh, kw}) < 1 || f[3] != c || (each && f[0] != 1)) return;
        const long long fh = (kh - 1) * dh + 1, fw = (kw - 1) * dw + 1;
        const bool      same = o.whole("padding", 0) == 0;
        if (!same && (h < fh || w < fw)) return;
        oh = same ? (h + sh - 1) / sh : (h - fh) / sh + 1, ow = same ? (w + sw - 1) / sw : (w - fw) / sw + 1;
        top = same ? std::max(0ll, (oh - 1) * sh + fh - h) / 2 : 0, left = same ? std::max(0ll, (ow - 1) * sw + fw - w) / 2 : 0;
        fits = true;
    }
    double sums() const { return static_cast<double>(n * oh * ow) * static_cast<double>(m) * static_cast<double>(kh * kw * (deep ? 1 : c)); }
};
template <class T, class S> void glide(const Pass& o, const Glide& g, const T* x, const T* f, S* r) {
    const auto rowsOf = [](size_t places, size_t k, size_t m, const T* a, const T* b, S* to) {
        if constexpr (std::is_same_v<T, float>) addDots(places, k, m, a, k, b, k, to, m);
        else addSmall(places, k, m, a, b, to);
    };
    if (!g.deep && g.kh == 1 && g.kw == 1 && g.sh == 1 && g.sw == 1) return rowsOf(at0(g.n * g.h * g.w), at0(g.c), at0(g.m), x, f, r);
    shareRows(at0(g.n * g.oh), (g.deep ? 4.0 : 1.0) * g.sums(), [&](size_t i, size_t to) {
        const size_t          kernel = at0(g.kh * g.kw), each = at0(g.kh * g.kw * g.c);
        std::vector<T>        seen(g.deep ? 0 : each * at0(g.ow));
        std::vector<const T*> a(kernel), b(kernel);
        for (; i < to; ++i) {
            o.goOn();
            const long long k = static_cast<long long>(i) / g.oh, y0 = static_cast<long long>(i) % g.oh * g.sh - g.top;
            if (!g.deep) std::fill(seen.begin(), seen.end(), T{0});
            for (long long j = 0; j < g.ow; ++j) {
                const long long x0 = j * g.sw - g.left;
                size_t          terms = 0;
                for (long long e = 0; e < g.kh; ++e) {
                    const long long y = y0 + e * g.dh;
                    if (y < 0 || y >= g.h) continue;
                    const T* const line = x + ((k * g.h + y) * g.w) * g.c;
                    if (!g.deep && g.dw == 1) {  // one piece of the row
                        const long long lo = std::max(0ll, -x0), hi = std::min(g.kw, g.w - x0);
                        if (lo < hi) std::copy(line + (x0 + lo) * g.c, line + (x0 + hi) * g.c, seen.data() + static_cast<size_t>(j) * each + at0((e * g.kw + lo) * g.c));
                        continue;
                    }
                    for (long long d = 0; d < g.kw; ++d) {
                        const long long z = x0 + d * g.dw;
                        if (z < 0 || z >= g.w) continue;
                        if (g.deep) a[terms] = line + z * g.c, b[terms++] = f + (e * g.kw + d) * g.c;
                        else std::copy(line + z * g.c, line + (z + 1) * g.c, seen.data() + static_cast<size_t>(j) * each + at0((e * g.kw + d) * g.c));
                    }
                }
                if (g.deep) addBoth(at0(g.c), terms, a.data(), b.data(), r + (static_cast<long long>(i) * g.ow + j) * g.c);
            }
            if (!g.deep) rowsOf(at0(g.ow), each, at0(g.m), seen.data(), f, r + static_cast<long long>(i) * g.ow * g.m);
        }
    });
}
template <bool deep> void lConv(Pass& o) {
    const Tensor &x = o.at(0), &w = o.at(1);
    const Port &  a = o.portIn(0), &b = o.portIn(1);
    if (x.axes() != 4 || w.axes() != 4) o.wrong("a picture has four axes");
    const bool  small = (x.kind == Number::I8 || x.kind == Number::U8) && (w.kind == Number::I8 || w.kind == Number::U8);
    const Glide g(o, x.shape, w.shape, deep);
    if (g.fits && (small || !isWhole(x.kind)) && (!o.has(2) || o.in[2].count() == g.m)) {
        const Tensor bias = o.has(2) ? o.in[2] : Tensor();
        Tensor       r(small ? Number::I32 : Number::F32, {g.n, g.oh, g.ow, g.m});
        if (small) {
            glide(o, g, shorts(x, zeroOf(a)).data(), shorts(w, zeroOf(b)).data(), r.as<int>());
            o.work.sums8 += g.sums();
            settle(o, r, a, b, bias, 1);
            return giveKind(o, r);
        }
        const bool   mixed = isWhole(w.kind);
        const Tensor y = mixed ? coarse(x) : convert(x, Number::F32), f = mixed ? realOf(w, b) : convert(w, Number::F32), plus = bias ? convert(bias, Number::F32) : Tensor();
        for (long long k = 0; plus && k < r.count(); k += g.m) std::copy(plus.as<float>(), plus.as<float>() + g.m, r.as<float>() + k);
        glide(o, g, y.as<float>(), f.as<float>(), r.as<float>());
        (mixed ? o.work.sums8 : o.work.sums) += g.sums();
        bend(o, r);
        return give(o, r);
    }
    Attributes with = windowWith(o);
    with["dilations"] = list({std::max(1ll, o.whole("dilation_h", 1)), std::max(1ll, o.whole("dilation_w", 1))});
    with["group"] = whole(deep ? x.shape[3] : x.shape[3] / std::max(1ll, w.shape[3]));
    const std::vector<size_t> order = deep ? std::vector<size_t>{3, 0, 1, 2} : std::vector<size_t>{0, 3, 1, 2};
    const Tensor              bias = o.has(2) ? o.in[2] : Tensor();
    if (!isWhole(x.kind)) {
        const bool mixed = isWhole(w.kind);
        Tensor     r = by(o, "Conv", {inward(mixed ? coarse(x) : x), turnedTo(mixed ? realOf(w, b) : convert(w, Number::F32), order), bias ? convert(bias, Number::F32) : Tensor()}, with);
        if (mixed) o.work.sums8 += o.work.sums, o.work.sums = 0.0;
        bend(o, r);
        return give(o, outward(r));
    }
    Tensor sums = by(o, "ConvInteger", {inward(x), turnedTo(w, order), one(x.kind, zeroOf(a)), one(w.kind, zeroOf(b))}, with);
    settle(o, sums, a, b, bias, at0(sums.shape[2] * sums.shape[3]));
    giveKind(o, outward(sums));
}
void lConvTranspose(Pass& o) {  // the size of the result, the filter, the picture, what is added
    const Shape  s = numbersOf(o.of(0, 4));
    const Tensor &w = o.at(1, 4, 4), &x = o.at(2, 4, 4);
    const Port & a = o.portIn(2), &b = o.portIn(1);
    Attributes   with{{"strides", list({o.whole("stride_h", 1), o.whole("stride_w", 1)})}, {"auto_pad", word("SAME_UPPER")}, {"output_shape", list({s[1], s[2]})}};
    const std::vector<size_t> order{3, 0, 1, 2};
    const Tensor              bias = o.has(3) ? o.in[3] : Tensor();
    if (!isWhole(x.kind)) {
        Tensor r = by(o, "ConvTranspose", {inward(x), turnedTo(realOf(w, b), order), bias ? convert(bias, Number::F32) : Tensor()}, with);
        bend(o, r);
        return give(o, outward(r));
    }
    // (The sums fit into 32-bit floats only up to 2^24, so that this goes by halves of the filter's bytes.)
    Tensor f = wholes(w), in = wholes(x), high2(Number::F32, w.shape), low(Number::F32, w.shape);
    for (long long i = 0; i < in.count(); ++i) in.as<int>()[i] -= zeroOf(a);
    for (long long i = 0; i < f.count(); ++i) {
        const int v = f.as<int>()[i] - zeroOf(b), q = v >> 4;
        high2.as<float>()[i] = static_cast<float>(q), low.as<float>()[i] = static_cast<float>(v - q * 16);
    }
    const Tensor there = inward(convert(in, Number::F32)), p = by(o, "ConvTranspose", {there, turnedTo(high2, order)}, with), q = by(o, "ConvTranspose", {there, turnedTo(low, order)}, with);
    Tensor       sums(Number::I32, p.shape);
    for (long long i = 0; i < sums.count(); ++i) sums.as<int>()[i] = static_cast<int>(p.as<float>()[i]) * 16 + static_cast<int>(q.as<float>()[i]);
    o.work.sums8 += o.work.sums / 2.0, o.work.sums = 0.0;
    settle(o, sums, a, b, bias, at0(sums.shape[2] * sums.shape[3]));
    giveKind(o, outward(sums));
}
void lFull(Pass& o) {  // FullyConnected
    const Tensor &x = o.at(0), &w = o.at(1, 2, 2);
    const Port &  a = o.portIn(0), &b = o.portIn(1);
    if (o.whole("weights_format", 0)) o.wrong("weights that are shuffled are not known here");
    const long long units = w.shape[0], in = w.shape[1], batch = in ? x.count() / in : 0;
    const bool      keep = o.whole("keep_dims", 0) != 0;
    if (batch * in != x.count() || (keep && (x.axes() < 1 || x.shape.back() != in))) o.wrong("its weights " + shapeText(w.shape) + " do not fit the input " + shapeText(x.shape));
    Shape           s{batch, units};
    if (keep) s = x.shape, s.back() = units;
    const Tensor bias = o.has(2) ? o.of(2, units) : Tensor();
    const double sums2 = static_cast<double>(batch) * static_cast<double>(units) * static_cast<double>(in);
    if (!isWhole(x.kind)) {
        const bool   mixed = isWhole(w.kind);
        const Tensor flat = viewOf(convert(x, Number::F32), {batch, in}), y = mixed ? coarse(flat) : flat, f = mixed ? realOf(w, b) : convert(w, Number::F32), plus = bias ? convert(bias, Number::F32) : Tensor();
        Tensor       r(Number::F32, s);
        for (long long k = 0; plus && k < batch * units; ++k) r.as<float>()[k] = plus.as<float>()[k % units];
        addDots(at0(batch), at0(in), at0(units), y.as<float>(), at0(in), f.as<float>(), at0(in), r.as<float>(), at0(units));
        (mixed ? o.work.sums8 : o.work.sums) += sums2;
        bend(o, r);
        return give(o, r);
    }
    Tensor sums(Number::I32, s);
    addSmall(at0(batch), at0(in), at0(units), shorts(x, zeroOf(a)).data(), shorts(w, zeroOf(b)).data(), sums.as<int>());
    o.work.sums8 += sums2;
    settle(o, sums, a, b, bias, 1);
    giveKind(o, sums);
}
Tensor flipped(const Tensor& t) {
    if (t.axes() < 2) throw NetworkFault{"a tensor " + shapeText(t.shape) + " is no matrix"};
    std::vector<size_t> order;
    for (size_t k = 0; k < t.axes(); ++k) order.push_back(k);
    std::swap(order[t.axes() - 1], order[t.axes() - 2]);
    return turnedTo(t, order);
}
void lMatMul(Pass& o) {
    const Tensor a = o.whole("adj_x", 0) ? flipped(o.at(0)) : o.at(0), b = o.whole("adj_y", 0) ? flipped(o.at(1)) : o.at(1);
    const Port & p = o.portIn(0), &q = o.portIn(1);
    if (!isWhole(a.kind)) return give(o, by(o, "MatMul", {a, isWhole(b.kind) ? realOf(b, q) : b}));
    Tensor sums = by(o, "MatMulInteger", {a, b, one(a.kind, zeroOf(p)), one(b.kind, zeroOf(q))});
    settle(o, sums, p, q, Tensor(), 1);
    giveKind(o, sums);
}

// ---- Windows and whole axes -------------------------------------------------------------------------------------------------------------------------
template <bool most> void lPool(Pass& o) {
    const Tensor&   x = o.at(0);
    const long long fh = o.whole("filter_h", 1), fw = o.whole("filter_w", 1);
    Attributes      with = windowWith(o);
    if (!isWhole(x.kind)) {
        with["kernel_shape"] = list({fh, fw});
        Tensor r = by(o, most ? "MaxPool" : "AveragePool", {inward(x)}, with);
        bend(o, r);
        return give(o, outward(r));
    }
    (void)o.at(0, 4, 4), o.need(fh >= 1 && fw >= 1, "its window makes no sense");
    const long long n = x.shape[0], h = x.shape[1], w = x.shape[2], c = x.shape[3], sh = with["strides"].ints[0], sw = with["strides"].ints[1];
    const bool      same = o.whole("padding", 0) == 0;
    const long long oh = same ? (h + sh - 1) / sh : (h - fh + sh) / sh, ow = same ? (w + sw - 1) / sw : (w - fw + sw) / sw;
    const long long top = same ? std::max(0ll, (oh - 1) * sh + fh - h) / 2 : 0, left = same ? std::max(0ll, (ow - 1) * sw + fw - w) / 2 : 0;
    int             low, high2;
    limits(o, low, high2);
    const Tensor     v = wholes(x);
    Tensor           r(Number::I32, {n, oh, ow, c});
    std::vector<int> sum(at0(c));
    int*             to = r.as<int>();
    for (long long i = 0; i < n * oh * ow; ++i, to += c) {
        if (i % 1024 == 0) o.goOn();
        const long long k = i / (oh * ow), y0 = i / ow % oh * sh - top, x0 = i % ow * sw - left;
        int             count = 0;
        std::fill(sum.begin(), sum.end(), most ? kLeast : 0);
        for (long long y = std::max(0ll, y0); y < std::min(h, y0 + fh); ++y)
            for (long long z = std::max(0ll, x0); z < std::min(w, x0 + fw); ++z, ++count) {
                const int* const p = v.as<int>() + ((k * h + y) * w + z) * c;
                for (size_t j = 0; j < sum.size(); ++j) sum[j] = most ? std::max(sum[j], p[j]) : sum[j] + p[j];
            }
        for (size_t j = 0; j < sum.size(); ++j) to[j] = std::clamp(most || count == 0 ? sum[j] : (sum[j] > 0 ? sum[j] + count / 2 : sum[j] - count / 2) / count, low, high2);
    }
    o.work.steps += steps(r) * static_cast<double>(fh * fw);
    giveKind(o, r);
}
Attributes axesOf(const Pass& o) { return {{"keepdims", whole(o.whole("keep_dims", 0))}}; }
template <bool sum> void lMean(Pass& o) {
    const Tensor& x = o.at(0);
    const Port &  a = o.portIn(0), &c = o.portOut(0);
    if (!coded(a)) return giveKind(o, by(o, sum ? "ReduceSum" : "ReduceMean", {isWhole(x.kind) ? x : convert(x, Number::F32), viewOf(o.at(1), {o.at(1).count()})}, axesOf(o)));
    Tensor          r = convert(by(o, "ReduceSum", {wholes(x), viewOf(o.at(1), {o.at(1).count()})}, axesOf(o)), Number::I32);
    const long long n = x.count() / std::max(1ll, r.count());
    Factor          f = factorOf(scaleOf(a) / scaleOf(c));
    if constexpr (!sum) {  // (the division goes into the factor)
        int shift = 0;
        while (n > 0 && (n >> (shift + 1)) > 0) ++shift;
        shift = std::min(std::min(shift, 32), 31 + f.shift);
        if (n > 0) f.by = static_cast<int>((static_cast<long long>(f.by) << shift) / n), f.shift -= shift;
    }
    int low, high2;
    ends(c.kind, low, high2);
    for (long long i = 0; i < r.count(); ++i) r.as<int>()[i] = std::clamp(scaledBy(r.as<int>()[i] - static_cast<int>(n) * zeroOf(a), f) + zeroOf(c), low, high2);
    o.work.steps += steps(r) * 3.0;
    giveKind(o, r);
}
template <int how> void lReduce(Pass& o) {  // 0 the largest, 1 the smallest, 2 the product, 3 any, 4 all
    const Tensor axes = viewOf(o.at(1), {o.at(1).count()});
    giveKind(o, by(o, how == 0 || how == 3 ? "ReduceMax" : how == 1 || how == 4 ? "ReduceMin" : "ReduceProd", {o.at(0), axes}, axesOf(o)));
}
template <bool most> void lArg(Pass& o) {
    giveKind(o, by(o, most ? "ArgMax" : "ArgMin", {o.at(0)}, {{"axis", whole(o.first(1))}, {"keepdims", whole(0)}}));
}
void lSoftmax(Pass& o) {
    const Tensor& x = o.at(0);
    const Port &  a = o.portIn(0), &c = o.portOut(0);
    const double  beta = o.number("beta", 1.0);
    const size_t  n = at0(x.shape.empty() ? 1 : x.shape.back()), rows = n ? at0(x.count()) / n : 0;
    o.work.steps += steps(x) * 15.0;
    if (!coded(a)) {
        Tensor r = beta == 1.0 ? x : convert(x, Number::F64);
        for (long long i = 0; i < r.count() && beta != 1.0; ++i) r.as<double>()[i] *= beta;
        const double was = o.work.steps;
        r = by(o, "Softmax", {r}, {{"axis", whole(-1)}});
        return o.work.steps = was, giveKind(o, r);
    }
    const Tensor v = wholes(x);
    Tensor       r(Number::I32, x.shape);
    int          low, high2;
    ends(c.kind, low, high2);
    const Factor f = factorOf(std::min(beta * scaleOf(a) * static_cast<double>(1 << 26), 2147483647.0));
    const int    least = -radius(5, f.shift), bits = 8 * sizeOf(c.kind);
    for (size_t k = 0; k < rows; ++k) {
        const int* const p = v.as<int>() + k * n;
        int* const       q = r.as<int>() + k * n;
        const int        top = *std::max_element(p, p + n);
        if (o.set == 0 || a.kind == Number::I16) {  // with floating-point numbers
            float sum = 0.0f;
            for (size_t i = 0; i < n; ++i) sum += static_cast<float>(std::exp(beta * scaleOf(a) * static_cast<double>(p[i] - top)));
            for (size_t i = 0; i < n; ++i) q[i] = std::clamp(static_cast<int>(static_cast<float>(std::exp(beta * scaleOf(a) * static_cast<double>(p[i] - top))) / (sum * static_cast<float>(scaleOf(c))) + 0.5f) + zeroOf(c), low, high2);
            continue;
        }
        int sum = 0;  // (12 bits in front of the point)
        for (size_t i = 0; i < n; ++i) if (p[i] - top >= least) sum += halved(expBelow(high(doubled(p[i] - top, f.shift), f.by), 5), 12);
        int zeros = 0;
        while (zeros < 31 && !(static_cast<unsigned>(sum) & (0x80000000u >> zeros))) ++zeros;
        const int over = 12 - zeros, part = static_cast<int>((static_cast<unsigned>(sum) << zeros) - 0x80000000u), one2 = widened(inverse(part), 1);
        for (size_t i = 0; i < n; ++i) q[i] = p[i] - top >= least ? std::clamp(halved(high(one2, expBelow(high(doubled(p[i] - top, f.shift), f.by), 5)), over + 31 - bits) + low, low, high2) : low;
    }
    giveKind(o, r);
}
void lLogSoftmax(Pass& o) {
    asReals(o, [&](const std::vector<Tensor>& in) { return by(o, "LogSoftmax", {in[0]}, {{"axis", whole(-1)}}); });
}
void lNormal(Pass& o) {
    asReals(o, [&](const std::vector<Tensor>& in) { return by(o, "LpNormalization", {in[0]}, {{"axis", whole(-1)}}); });
}

// ---- From one kind to another --------------------------------------------------------------------------------------------------------------------------
void lQuantize(Pass& o) {
    const Tensor& x = o.at(0);
    const Port &  a = o.portIn(0), &c = o.portOut(0);
    o.work.steps += steps(x) * 2.0;
    if (!isWhole(x.kind)) return give(o, codeOf(x, c));
    const Factor f = factorOf(scaleOf(a) / scaleOf(c));
    Tensor       r = wholes(x);
    int          low, high2;
    ends(c.kind, low, high2);
    if (r.all == x.all) r.all = std::make_shared<std::string>(*x.all);
    for (long long i = 0; i < r.count(); ++i) r.as<int>()[i] = std::clamp(scaledBy(r.as<int>()[i] - zeroOf(a), f) + zeroOf(c), low, high2);
    giveKind(o, r);
}
void lDequantize(Pass& o) {
    o.work.steps += steps(o.at(0)) * 2.0;
    give(o, realOf(o.at(0), o.portIn(0)));
}
void lCast(Pass& o) { o.work.steps += steps(o.at(0)), giveKind(o, o.at(0)); }

// ---- Shapes ----------------------------------------------------------------------------------------------------------------------------------------------
void lReshape(Pass& o) {
    Shape s = o.has(1) && o.in[1].kind == Number::I32 && o.in[1].axes() == 1 ? numbersOf(o.in[1]) : o.wholes("shape");
    if (s.size() == 1 && s[0] == 0) s.clear();  // (that is how a number alone was written)
    give(o, by(o, "Reshape", {o.at(0), numbers(s)}, {{"allowzero", whole(1)}}));
}
void lSqueeze(Pass& o) { give(o, by(o, "Squeeze", {o.at(0), o.wholes("axes").empty() ? Tensor() : numbers(o.wholes("axes"))})); }
void lExpandDims(Pass& o) { give(o, by(o, "Unsqueeze", {o.at(0), viewOf(o.at(1), {1})})); }
void lTranspose(Pass& o) { give(o, by(o, "Transpose", {o.at(0)}, {{"perm", list(numbersOf(o.at(1)))}})); }
void lConcat(Pass& o) {
    std::vector<Tensor> in;
    const Port&         c = o.portOut(0);
    for (size_t k = 0; k < o.in.size(); ++k) {  // (they should have the scale of the result)
        const bool other = coded(c) && (scaleOf(o.portIn(k)) != scaleOf(c) || zeroOf(o.portIn(k)) != zeroOf(c));
        in.push_back(other ? codeOf(realOf(o.at(k), o.portIn(k)), c) : o.at(k));
    }
    Tensor r = by(o, "Concat", in, {{"axis", whole(o.whole("axis", 0))}});
    if (r.kind == Number::F32) bend(o, r);
    give(o, r);
}
void lSplit(Pass& o) { o.out = many(o, "Split", {o.at(1)}, {{"axis", whole(o.first(0))}, {"num_outputs", whole(static_cast<long long>(o.n.out.size()))}}, o.n.out.size()); }
void lSplitV(Pass& o) {
    Shape           s = numbersOf(o.at(1));
    const long long axis = o.first(2), n = o.at(0).shape[axisOf(o, axis, o.at(0).axes())];
    long long       known = 0;
    for (long long k : s) known += std::max(0ll, k);
    for (long long& k : s) if (k < 0) k = n - known;
    o.out = many(o, "Split", {o.at(0), numbers(s)}, {{"axis", whole(axis)}}, o.n.out.size());
}
void lSlice(Pass& o) {
    const Tensor& x = o.at(0);
    const Shape   from = numbersOf(o.of(1, static_cast<long long>(x.axes()))), size = numbersOf(o.of(2, static_cast<long long>(x.axes())));
    Shape         to;
    o.need(sensible(from, 0) && sensible(size, -1), "it begins or ends at a place that makes no sense");
    for (size_t k = 0; k < x.axes(); ++k) to.push_back(size[k] < 0 ? x.shape[k] : from[k] + size[k]);
    give(o, by(o, "Slice", {x, numbers(from), numbers(to)}));
}
void lStridedSlice(Pass& o) {
    const Tensor&   x = o.at(0);
    const Shape     b = numbersOf(o.at(1)), e = numbersOf(o.at(2)), s = numbersOf(o.at(3));
    const long long noBegin = o.whole("begin_mask", 0), noEnd = o.whole("end_mask", 0), dots = o.whole("ellipsis_mask", 0), more = o.whole("new_mask", 0), less = o.whole("shrink_mask", 0);
    Shape           from, to, by2, axes, gone, own;
    size_t          named = 0;  // axes of x that the entries name, without the dots
    o.need(b.size() <= 32 && e.size() == b.size() && s.size() == b.size(), "its lists are not equally long");
    for (size_t k = 0; k < b.size(); ++k) named += !(dots >> k & 1) && !(more >> k & 1);
    size_t axis = 0, there = 0;
    for (size_t k = 0; k < b.size(); ++k) {
        if (dots >> k & 1) {
            const size_t skip = x.axes() - std::min(x.axes(), named);
            axis += skip, there += skip;
            continue;
        }
        if (more >> k & 1) {
            own.push_back(static_cast<long long>(there++));
            continue;
        }
        const bool one2 = (less >> k & 1) != 0;
        o.need(axis < x.axes(), "it names more axes than there are");
        const long long n = x.shape[axis], first = noBegin >> k & 1 ? (s[k] > 0 ? 0 : n - 1) : b[k];
        axes.push_back(static_cast<long long>(axis)), by2.push_back(one2 ? 1 : s[k]), from.push_back(first);
        const long long at = first < 0 ? first + n : first;
        to.push_back(one2 ? at + 1 : noEnd >> k & 1 ? (s[k] > 0 ? n : -n - 1) : e[k]);
        if (one2) from.back() = at, gone.push_back(static_cast<long long>(axis));
        else ++there;
        ++axis;
    }
    Tensor r = by(o, "Slice", {x, numbers(from), numbers(to), numbers(axes), numbers(by2)});
    if (!gone.empty()) r = by(o, "Squeeze", {r, numbers(gone)});
    if (!own.empty()) r = by(o, "Unsqueeze", {r, numbers(own)});
    give(o, r);
}
Tensor padded(Pass& o, const Tensor& x, const Shape& pairs2, const Tensor& with, const char* mode) {  // before and after each axis
    Shape        p;
    const size_t n = pairs2.size() / 2;
    for (size_t k = 0; k < n; ++k) p.push_back(pairs2[2 * k]);
    for (size_t k = 0; k < n; ++k) p.push_back(pairs2[2 * k + 1]);
    return by(o, "Pad", {x, numbers(p), with}, {{"mode", word(mode)}});
}
void lPad(Pass& o) {
    const Tensor with = o.has(2) ? o.in[2] : coded(o.portOut(0)) ? one(o.at(0).kind, zeroOf(o.portOut(0))) : Tensor();
    give(o, padded(o, o.at(0), numbersOf(o.at(1)), with, "constant"));
}
void lMirrorPad(Pass& o) { give(o, padded(o, o.at(0), numbersOf(o.at(1)), Tensor(), o.whole("mode", 0) ? "symmetric" : "reflect")); }
void lTile(Pass& o) { give(o, by(o, "Tile", {o.at(0), o.at(1)})); }
void lBroadcast(Pass& o) { give(o, by(o, "Expand", {o.at(0), o.at(1)})); }
void lPack(Pass& o) {
    std::vector<Tensor> in;
    const size_t        axes = o.at(0).axes() + 1;
    const long long     axis = static_cast<long long>(axisOf(o, o.whole("axis", 0), axes));
    for (size_t k = 0; k < o.in.size(); ++k) in.push_back(by(o, "Unsqueeze", {o.at(k), numbers({axis})}));
    give(o, by(o, "Concat", in, {{"axis", whole(axis)}}));
}
void lUnpack(Pass& o) {
    const long long     axis = static_cast<long long>(axisOf(o, o.whole("axis", 0), o.at(0).axes()));
    std::vector<Tensor> r = many(o, "Split", {o.at(0), numbers(Shape(o.n.out.size(), 1))}, {{"axis", whole(axis)}}, o.n.out.size());
    for (Tensor& t : r) t = by(o, "Squeeze", {t, numbers({axis})});
    o.out = r;
}
void lGather(Pass& o) {
    const long long batch = o.whole("batch_dims", 0);
    if (batch == 0) return give(o, by(o, "Gather", {o.at(0), o.at(1)}, {{"axis", whole(o.whole("axis", 0))}}));
    if (batch != 1 || o.whole("axis", 0) != 1) o.wrong("it gathers in a way that the lab does not know");
    if (o.at(0, 1).shape[0] != o.at(1, 1).shape[0]) o.wrong("data and indices have not the same number of pictures");
    std::vector<Tensor> rows;  // each picture with places of its own
    for (long long k = 0; k < o.at(0).shape[0]; ++k) {
        const Tensor at = numbers({k});
        const Tensor x = by(o, "Squeeze", {by(o, "Gather", {o.at(0), at}), numbers({0})}), i = by(o, "Squeeze", {by(o, "Gather", {o.at(1), at}), numbers({0})});
        rows.push_back(by(o, "Unsqueeze", {by(o, "Gather", {x, i}), numbers({0})}));
    }
    give(o, by(o, "Concat", rows, {{"axis", whole(0)}}));
}
void lLookup(Pass& o) { give(o, by(o, "Gather", {isWhole(o.at(1).kind) && o.portOut(0).kind == Number::F32 ? realOf(o.at(1), o.portIn(1)) : o.at(1), o.at(0)}, {{"axis", whole(0)}})); }
void lGatherNd(Pass& o) { give(o, by(o, "GatherND", {o.at(0), o.at(1)})); }
void lScatterNd(Pass& o) { give(o, by(o, "ScatterND", {Tensor(o.at(1).kind, numbersOf(o.at(2))), o.at(0), o.at(1)}, {{"reduction", word("add")}})); }
void lSelect(Pass& o) {
    Tensor c = o.at(0);
    if (c.axes() == 1 && o.at(1).axes() > 1 && c.shape[0] == o.at(1).shape[0] && o.at(1).shape.back() != c.shape[0]) {
        Shape s(o.at(1).axes(), 1);
        s[0] = c.shape[0], c = viewOf(c, s);
    }
    give(o, by(o, "Where", {c, o.at(1), o.at(2)}));
}
void lWhere(Pass& o) { giveKind(o, by(o, "Transpose", {by(o, "NonZero", {o.at(0)})})); }
void lShape(Pass& o) { giveKind(o, numbers(o.at(0).shape)); }
void lRank(Pass& o) { giveKind(o, one(Number::I32, static_cast<int>(o.at(0).axes()))); }
void lFill(Pass& o) { give(o, by(o, "Expand", {o.at(1), o.at(0)})); }
void lZeros(Pass& o) { give(o, Tensor(o.at(0).kind, o.at(0).shape)); }
void lRange(Pass& o) { give(o, by(o, "Range", {o.at(0), o.at(1), o.at(2)})); }
void lReverse(Pass& o) {
    const Tensor& x = o.at(0);
    const Shape   axes = numbersOf(o.at(1)), n(axes.size(), -1);
    give(o, by(o, "Slice", {x, numbers(n), numbers(Shape(axes.size(), std::numeric_limits<int>::min())), numbers(axes), numbers(n)}));
}
template <bool deeper> void lBlocks(Pass& o) {  // SpaceToDepth, DepthToSpace: with the channels last
    const Tensor&   x = o.at(0, 4, 4);
    const long long b = o.whole("block", 1), n = x.shape[0], h = x.shape[1], w = x.shape[2], c = x.shape[3];
    o.need(b >= 1 && b <= kLongAxis, "its blocks make no sense");
    o.work.steps += steps(x);
    if (deeper) return give(o, viewOf(turnedTo(viewOf(x, {n, h / b, b, w / b, b, c}), {0, 1, 3, 2, 4, 5}), {n, h / b, w / b, c * b * b}));
    give(o, viewOf(turnedTo(viewOf(x, {n, h, w, b, b, c / (b * b)}), {0, 1, 3, 2, 4, 5}), {n, h * b, w * b, c / (b * b)}));
}
void lSpaceToBatch(Pass& o) {
    const Shape     b = numbersOf(o.at(1)), p = numbersOf(o.at(2));
    if (o.at(0).axes() != 4 || b.size() != 2 || p.size() != 4 || !sensible(b, 1)) o.wrong("it is only known for pictures");
    const Tensor    x = padded(o, o.at(0), {0, 0, p[0], p[1], p[2], p[3], 0, 0}, coded(o.portOut(0)) ? one(o.at(0).kind, zeroOf(o.portOut(0))) : Tensor(), "constant");
    const long long n = x.shape[0], h = x.shape[1], w = x.shape[2], c = x.shape[3];
    give(o, viewOf(turnedTo(viewOf(x, {n, h / b[0], b[0], w / b[1], b[1], c}), {2, 4, 0, 1, 3, 5}), {n * b[0] * b[1], h / b[0], w / b[1], c}));
}
void lBatchToSpace(Pass& o) {
    const Shape   b = numbersOf(o.at(1)), p = numbersOf(o.at(2));
    const Tensor& x = o.at(0);
    if (x.axes() != 4 || b.size() != 2 || p.size() != 4 || !sensible(b, 1) || !sensible(p, 0)) o.wrong("it is only known for pictures");
    const long long n = x.shape[0] / (b[0] * b[1]), h = x.shape[1], w = x.shape[2], c = x.shape[3];
    const Tensor    r = viewOf(turnedTo(viewOf(x, {b[0], b[1], n, h, w, c}), {2, 3, 0, 4, 1, 5}), {n, h * b[0], w * b[1], c});
    give(o, by(o, "Slice", {r, numbers({p[0], p[2]}), numbers({h * b[0] - p[1], w * b[1] - p[3]}), numbers({1, 2})}));
}
void lBilinear(Pass& o) {
    const Tensor& x = o.at(0, 4, 4);
    const Shape   to = numbersOf(o.of(1, 2));
    Attributes    with{{"mode", word("linear")}, {"coordinate_transformation_mode", word(o.whole("align_corners", 0) ? "align_corners" : o.whole("half_pixel", 0) ? "half_pixel" : "asymmetric")}};
    asReals(o, [&](const std::vector<Tensor>& in) { return by(o, "Resize", {in[0], Tensor(), Tensor(), numbers({x.shape[0], to[0], to[1], x.shape[3]})}, with); });
}
// (Its own way to round: ONNX divides by out / in, this one multiplies by in / out, and now and then the last bit makes it another pixel.)
void lNearest(Pass& o) {
    const Tensor& x = o.at(0);
    const Shape   to = numbersOf(o.at(1));
    const bool    corners = o.whole("align_corners", 0) != 0, half = o.whole("half_pixel", 0) != 0;
    if (x.axes() != 4 || to.size() != 2 || to[0] < 1 || to[1] < 1 || x.count() < 1) o.wrong("it is only known for pictures");
    const auto from = [&](long long k, long long in, long long out) {
        const float scale = corners && out > 1 ? static_cast<float>(in - 1) / static_cast<float>(out - 1) : static_cast<float>(in) / static_cast<float>(out);
        const float at = (static_cast<float>(k) + (half ? 0.5f : 0.0f)) * scale;
        return std::clamp(static_cast<long long>(corners ? std::round(at) : std::floor(at)), 0ll, in - 1);
    };
    Tensor       y(x.kind, {x.shape[0], to[0], to[1], x.shape[3]});
    const size_t dot = at0(x.shape[3] * sizeOf(x.kind));
    char*        put = y.at();
    for (long long n = 0; n < x.shape[0]; ++n)
        for (long long i = 0; i < to[0]; ++i)
            for (long long j = 0, row = (n * x.shape[1] + from(i, x.shape[1], to[0])) * x.shape[2]; j < to[1]; ++j, put += dot) std::memcpy(put, x.at() + at0(row + from(j, x.shape[2], to[1])) * dot, dot);
    o.work.steps += steps(y);
    give(o, y);
}
void lOneHot(Pass& o) {  // indices, depth, on, off
    if (o.of(2, 1).kind != o.of(3, 1).kind) oddKind(o.in[3].kind);
    Tensor both(o.at(2).kind, {2});
    std::memcpy(both.at(), o.at(3).at(), at0(sizeOf(both.kind))), std::memcpy(both.at() + sizeOf(both.kind), o.at(2).at(), at0(sizeOf(both.kind)));
    give(o, by(o, "OneHot", {o.at(0), o.at(1), both}, {{"axis", whole(-1)}}));
}
void lTopK(Pass& o) {
    o.out = many(o, "TopK", {o.at(0), numbers({o.first(1)})}, {{"axis", whole(-1)}}, 2);
    o.out[1] = convert(o.out[1], Number::I32);
}
void lCumSum(Pass& o) { give(o, by(o, "CumSum", {o.at(0), o.at(1)}, {{"exclusive", whole(o.whole("exclusive", 0))}, {"reverse", whole(o.whole("reverse", 0))}})); }

// ---- Layers with a memory ---------------------------------------------------------------------------------------------------------------------------------
void lSvdf(Pass& o) {  // input, weights over the numbers, weights over the time, what is added, the memory
    const Tensor &x = o.at(0, 2, 2), &wf = o.at(1, 2, 2), &wt = o.at(2, 2, 2);
    Tensor        state = o.at(4);
    const size_t  rank = at0(std::max(1ll, o.whole("rank", 1))), batch = at0(x.shape[0]), in = at0(x.shape[1]), filters = at0(wf.shape[0]), units = filters / rank, time = at0(wt.shape[1]);
    o.need(wf.shape[1] == x.shape[1] && wt.shape[0] == wf.shape[0] && time >= 1 && units >= 1 && units * rank == filters && at0(state.count()) == batch * filters * time && (!o.has(3) || at0(o.in[3].count()) == units), "its weights and its memory do not fit together");
    const double  sums2 = static_cast<double>(batch * filters) * static_cast<double>(in + time);
    const size_t  size = at0(sizeOf(state.kind));
    for (size_t k = 0; k < batch * filters; ++k) std::memmove(state.at() + k * time * size, state.at() + (k * time + 1) * size, (time - 1) * size);
    if (!isWhole(x.kind)) {
        const Tensor f = realOf(wf, o.portIn(1)), t = realOf(wt, o.portIn(2)), bias = o.has(3) ? convert(o.in[3], Number::F32) : Tensor();
        Tensor       r(Number::F32, {x.shape[0], static_cast<long long>(units)});
        (isWhole(wf.kind) ? o.work.sums8 : o.work.sums) += sums2;
        for (size_t k = 0; k < batch * filters; ++k) {
            float *const row = state.as<float>() + k * time, sum = 0.0f;
            addDots(1, in, 1, x.as<float>() + k / filters * in, in, f.as<float>() + k % filters * in, in, &sum, 1), row[time - 1] = sum, sum = 0.0f;
            addDots(1, time, 1, row, time, t.as<float>() + k % filters * time, time, &sum, 1);
            r.as<float>()[k / filters * units + k % filters / rank] += sum;
        }
        for (size_t k = 0; bias && k < batch * units; ++k) r.as<float>()[k] += bias.as<float>()[k % units];
        bend(o, r);
        return give(o, r);
    }
    const Port & a = o.portIn(0), &pf = o.portIn(1), &pt = o.portIn(2), &ps = o.portIn(4), &c = o.portOut(0);
    const Factor one2 = factorOf(scaleOf(a) * scaleOf(pf) / scaleOf(ps)), two = factorOf(scaleOf(ps) * scaleOf(pt) / scaleOf(c));
    const Tensor v = wholes(x), f = wholes(wf), t = wholes(wt), bias = o.has(3) ? wholes(o.in[3]) : Tensor();
    Tensor       r(Number::I32, {x.shape[0], static_cast<long long>(units)});
    o.work.sums8 += sums2;
    if (state.kind != Number::I16) o.wrong("its memory must have 16 bits");
    for (size_t k = 0; k < batch * filters; ++k) {
        short* const row = state.as<short>() + k * time;
        int          sum = 0;
        for (size_t i = 0; i < in; ++i) sum += f.as<int>()[k % filters * in + i] * (v.as<int>()[k / filters * in + i] - zeroOf(a));
        row[time - 1] = static_cast<short>(std::clamp(scaledBy(sum, one2), -32768, 32767)), sum = 0;
        for (size_t i = 0; i < time; ++i) sum += t.as<int>()[k % filters * time + i] * row[i];
        r.as<int>()[k / filters * units + k % filters / rank] += sum;
    }
    int low, high2;
    ends(c.kind, low, high2);
    for (size_t k = 0; k < batch * units; ++k) r.as<int>()[k] = std::clamp(scaledBy(r.as<int>()[k] + (bias ? bias.as<int>()[k % units] : 0), two) + zeroOf(c), low, high2);
    giveKind(o, r);
}
void lLstm(Pass& o) {  // the input; weights of the input for i, f, c, o; of the last output; of the cell; what is added; ...; 18 the last output, 19 the cell
    if (o.has(16) || o.has(20) || o.has(21)) o.wrong("projections and normalised layers are not known here");
    const auto real = [&](size_t k) { return o.has(k) ? realOf(o.in[k], o.portIn(k)) : Tensor(); };
    Tensor     x = real(0);
    const bool first = o.whole("time_major", 0) != 0, tied = !o.has(1);
    (void)o.at(0, 3, 3), (void)o.at(18), (void)o.at(19);
    if (!first) x = turnedTo(x, {1, 0, 2});
    const size_t time = at0(x.shape[0]), batch = at0(x.shape[1]), in = at0(x.shape[2]), h = at0(o.at(2, 2, 2).shape[0]);
    const float  clip = static_cast<float>(o.number("cell_clip", 0.0));
    std::vector<Tensor> w, r, p, b;
    for (size_t k = 0; k < 4; ++k) w.push_back(real(1 + k)), r.push_back(real(5 + k)), b.push_back(real(12 + k));
    for (size_t k = 0; k < 3; ++k) p.push_back(real(9 + k));
    bool fine = at0(o.in[18].count()) == batch * h && at0(o.in[19].count()) == batch * h && o.in[18].kind == o.portIn(18).kind && o.in[19].kind == o.portIn(19).kind;
    for (size_t k = tied ? 1 : 0; k < 4; ++k) fine = fine && w[k] && r[k] && at0(w[k].count()) == h * in && at0(r[k].count()) == h * h && (!b[k] || at0(b[k].count()) == h);
    for (const Tensor& t : p) fine = fine && (!t || at0(t.count()) == h);
    o.need(fine, "its weights and its memory do not fit together");
    Tensor       y(Number::F32, {x.shape[0], x.shape[1], static_cast<long long>(h)});
    const double sums2 = static_cast<double>(time * batch * h) * static_cast<double>((tied ? 3 : 4) * (in + h));
    (isWhole(o.at(2).kind) ? o.work.sums8 : o.work.sums) += sums2;
    o.work.steps += static_cast<double>(time * batch * h) * 45.0;
    Tensor out = real(18), cell = real(19);
    if (out.all == o.in[18].all) out.all = std::make_shared<std::string>(*out.all);
    if (cell.all == o.in[19].all) cell.all = std::make_shared<std::string>(*cell.all);
    std::vector<float> g[4], shown(h);
    for (auto& v : g) v.resize(h);
    for (size_t t = 0; t < time; ++t)
        for (size_t k = 0; k < batch; ++k) {
            o.goOn();
            const float* const xt = x.as<float>() + (t * batch + k) * in;
            float *const       ht = out.as<float>() + k * h, *const ct = cell.as<float>() + k * h;
            for (size_t q = tied ? 1 : 0; q < 4; ++q) {
                for (size_t i = 0; i < h; ++i) g[q][i] = b[q] ? b[q].as<float>()[i] : 0.0f;
                addDots(1, in, h, xt, in, w[q].as<float>(), in, g[q].data(), h), addDots(1, h, h, ht, h, r[q].as<float>(), h, g[q].data(), h);
            }
            const auto gate = [&](size_t q, const Tensor& peep) {
                for (size_t i = 0; i < h && peep; ++i) g[q][i] += peep.as<float>()[i] * ct[i];
                inPairs(g[q].data(), g[q].data(), h, sigmoidOf);
            };
            gate(1, p[1]);
            if (!tied) gate(0, p[0]);
            inPairs(g[2].data(), g[2].data(), h, tanhOf);
            for (size_t i = 0; i < h; ++i) {
                ct[i] = g[1][i] * ct[i] + (tied ? 1.0f - g[1][i] : g[0][i]) * g[2][i];
                if (clip > 0.0f) ct[i] = std::clamp(ct[i], -clip, clip);
            }
            gate(3, p[2]), inPairs(ct, shown.data(), h, tanhOf);
            for (size_t i = 0; i < h; ++i) ht[i] = g[3][i] * shown[i];
            std::copy(ht, ht + h, y.as<float>() + (t * batch + k) * h);
        }
    const auto keep = [&](size_t k, const Tensor& t) {
        const Tensor v = codeOf(t, o.portIn(k));
        std::memcpy(o.in[k].at(), v.at(), v.all->size());
    };
    keep(18, out), keep(19, cell);
    give(o, codeOf(first ? y : turnedTo(y, {1, 0, 2}), o.portOut(0)));
}

struct Known {
    int         code;
    const char* name;
    LayerFn     fn;
};
constexpr Known kKnown[] = {
    {0, "ADD", lAdd<false>}, {1, "AVERAGE_POOL_2D", lPool<false>}, {2, "CONCATENATION", lConcat}, {3, "CONV_2D", lConv<false>}, {4, "DEPTHWISE_CONV_2D", lConv<true>}, {5, "DEPTH_TO_SPACE", lBlocks<false>},
    {6, "DEQUANTIZE", lDequantize}, {7, "EMBEDDING_LOOKUP", lLookup}, {8, "FLOOR", lOne<8>}, {9, "FULLY_CONNECTED", lFull}, {11, "L2_NORMALIZATION", lNormal}, {14, "LOGISTIC", lCurve<false>}, {16, "LSTM", nullptr},
    {17, "MAX_POOL_2D", lPool<true>}, {18, "MUL", lMul}, {19, "RELU", lClip<19>}, {20, "RELU_N1_TO_1", lClip<20>}, {21, "RELU6", lClip<21>}, {22, "RESHAPE", lReshape}, {23, "RESIZE_BILINEAR", lBilinear}, {25, "SOFTMAX", lSoftmax},
    {26, "SPACE_TO_DEPTH", lBlocks<true>}, {27, "SVDF", lSvdf}, {28, "TANH", lCurve<true>}, {34, "PAD", lPad}, {36, "GATHER", lGather}, {37, "BATCH_TO_SPACE_ND", lBatchToSpace}, {38, "SPACE_TO_BATCH_ND", lSpaceToBatch},
    {39, "TRANSPOSE", lTranspose}, {40, "MEAN", lMean<false>}, {41, "SUB", lAdd<true>}, {42, "DIV", lTwo<42>}, {43, "SQUEEZE", lSqueeze}, {44, "UNIDIRECTIONAL_SEQUENCE_LSTM", lLstm}, {45, "STRIDED_SLICE", lStridedSlice}, {47, "EXP", lOne<47>},
    {48, "TOPK_V2", lTopK}, {49, "SPLIT", lSplit}, {50, "LOG_SOFTMAX", lLogSoftmax}, {53, "CAST", lCast}, {54, "PRELU", lLeaky<true>}, {55, "MAXIMUM", lTwo<55>}, {56, "ARG_MAX", lArg<true>}, {57, "MINIMUM", lTwo<57>}, {58, "LESS", lTwo<58>},
    {59, "NEG", lOne<59>}, {60, "PADV2", lPad}, {61, "GREATER", lTwo<61>}, {62, "GREATER_EQUAL", lTwo<62>}, {63, "LESS_EQUAL", lTwo<63>}, {64, "SELECT", lSelect}, {65, "SLICE", lSlice}, {66, "SIN", lOne<66>}, {67, "TRANSPOSE_CONV", lConvTranspose},
    {69, "TILE", lTile}, {70, "EXPAND_DIMS", lExpandDims}, {71, "EQUAL", lTwo<71>}, {72, "NOT_EQUAL", lNotEqual}, {73, "LOG", lOne<73>}, {74, "SUM", lMean<true>}, {75, "SQRT", lOne<75>}, {76, "RSQRT", lRsqrt}, {77, "SHAPE", lShape},
    {78, "POW", lTwo<78>}, {79, "ARG_MIN", lArg<false>}, {81, "REDUCE_PROD", lReduce<2>}, {82, "REDUCE_MAX", lReduce<0>}, {83, "PACK", lPack}, {84, "LOGICAL_OR", lTwo<84>}, {85, "ONE_HOT", lOneHot}, {86, "LOGICAL_AND", lTwo<86>},
    {87, "LOGICAL_NOT", lOne<87>}, {88, "UNPACK", lUnpack}, {89, "REDUCE_MIN", lReduce<1>}, {90, "FLOOR_DIV", lFloorDiv}, {91, "REDUCE_ANY", lReduce<3>}, {92, "SQUARE", lSquare}, {93, "ZEROS_LIKE", lZeros}, {94, "FILL", lFill},
    {95, "FLOOR_MOD", lTwo<95>}, {96, "RANGE", lRange}, {97, "RESIZE_NEAREST_NEIGHBOR", lNearest}, {98, "LEAKY_RELU", lLeaky<false>}, {99, "SQUARED_DIFFERENCE", lSquaredDifference}, {100, "MIRROR_PAD", lMirrorPad},
    {101, "ABS", lOne<101>}, {102, "SPLIT_V", lSplitV}, {104, "CEIL", lOne<104>}, {105, "REVERSE_V2", lReverse}, {106, "ADD_N", lTwo<106>}, {107, "GATHER_ND", lGatherNd}, {108, "COS", lOne<108>}, {109, "WHERE", lWhere}, {110, "RANK", lRank},
    {111, "ELU", lOne<111>}, {114, "QUANTIZE", lQuantize}, {116, "ROUND", lOne<116>}, {117, "HARD_SWISH", lOne<117>}, {118, "IF", nullptr}, {119, "WHILE", nullptr}, {122, "SCATTER_ND", lScatterNd}, {123, "SELECT_V2", lSelect},
    {126, "BATCH_MATMUL", lMatMul}, {128, "CUMSUM", lCumSum}, {130, "BROADCAST_TO", lBroadcast}, {140, "REDUCE_ALL", lReduce<4>}, {150, "GELU", lGelu}, {152, "RELU_0_TO_1", lClip<152>}, {158, "SIGN", lOne<158>}};

}  // namespace

LayerFn liteNamed(int code) {
    for (const Known& k : kKnown)
        if (k.code == code) return k.fn;
    return nullptr;
}
const char* liteName(int code) {
    for (const Known& k : kKnown)
        if (k.code == code) return k.name;
    return "";
}

}  // namespace ckt
