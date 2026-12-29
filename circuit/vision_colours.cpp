// =============================================================================
//  circuit/vision_colours.cpp  -  OpenCV: colours, thresholds, arithmetic, histograms
// =============================================================================
#include "vision.hpp"

#include <cfloat>
#include <cmath>
#include <cstring>

namespace ckt {
namespace vision {

// ---- What all of them need -------------------------------------------------------------------------------------------------------------------
void fault(const std::string& what, const char* where) { throw Trouble{"cv2.error", "OpenCV(4.12.0) " + what + (where && *where ? std::string(" in function '") + where + "'" : "") + "\n"}; }
void assertion(const std::string& what, const char* where) { fault("error: (-215:Assertion failed) " + what, where); }
bool given(Call& c, int i, const char* name) {
    const Value* const v = c.get(i, name);
    return v && !v->isNone();
}
double numberIn(Call& c, int i, const char* name, double otherwise) { return given(c, i, name) ? c.num(i, name, otherwise) : otherwise; }
int    wholeIn(Call& c, int i, const char* name, int otherwise) {
    if (!given(c, i, name)) return otherwise;
    const Value& v = *c.get(i, name);
    if (v.is(Sort::Instance) || v.number()) return static_cast<int>(std::clamp(c.whole(i, name, otherwise), -2147483647ll, 2147483647ll));
    fault(std::string(":-1: error: (-5:Bad argument) in function\n> Overload resolution failed:\n>  - Argument '") + name + "' is required to be an integer", nullptr);
}
Value tuple(Machine& m, std::vector<Value> all) { return m.list(std::move(all), Sort::Tuple); }
bool  depthOf(int depth, Number& k) {
    static constexpr Number kAll[] = {Number::U8, Number::I8, Number::U16, Number::I16, Number::I32, Number::F32, Number::F64};
    if (depth < 0 || (depth & 7) > 6) return false;
    return k = kAll[depth & 7], true;
}
Mat newMat(Machine& m, int h, int w, int c, Number k) {
    Mat r;
    r.h = h, r.w = w, r.c = c, r.kind = k;
    r.held = c == 1 ? newArray(m, k, {h, w}) : newArray(m, k, {h, w, c});
    return r;
}
Mat asKind(Machine& m, const Mat& a, Number k) {
    if (a.kind == k) return a;
    Mat r = newMat(m, a.h, a.w, a.c, k);
    withKind(a.kind, [&](auto x) {
        using A       = decltype(x);
        const A* from = a.at<A>();
        withKind(k, [&](auto y) {
            using B = decltype(y);
            B* to   = r.at<B>();
            for (size_t i = 0; i < a.count(); ++i) to[i] = fit<B>(static_cast<double>(from[i]));
        });
    });
    return r;
}
Mat matIn(Call& c, int i, const char* name, const char* where) {
    const Value* const v = c.get(i, name);
    if (!v) fault(std::string(":-1: error: (-5:Bad argument) in function '") + where + "'\n> Overload resolution failed:\n>  - " + where + "() missing required argument '" + name + "' (pos " + std::to_string(i + 1) + ")", nullptr);
    if (v->isNone()) assertion(std::string(where) == "resize" ? "!ssize.empty()" : "!_src.empty()", where);
    Value held = *v;
    if (v->is(Sort::Instance) && !v->is(Sort::Array)) held = asArray(c.m, *v);
    if (!held.is(Sort::Array)) fault(std::string(":-1: error: (-5:Bad argument) in function '") + where + "'\n> Overload resolution failed:\n>  - " + name + " is not a numpy array, neither a scalar", nullptr);
    Mat          r;
    const Array& a = arrayOf(held);
    r.kind = a.kind == Number::I64 || a.kind == Number::U64 ? Number::I32 : a.kind;  // (OpenCV 4 has no longer whole numbers; and none that are only true or false)
    static constexpr int kNumbers[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 23, 11, 12, 14, 15};  // numpy's numbers for its kinds
    if (!withKind(r.kind, [](auto) {})) fault(std::string(":-1: error: (-5:Bad argument) in function '") + where + "'\n> Overload resolution failed:\n>  - " + name + " data type = " + std::to_string(kNumbers[static_cast<size_t>(a.kind)]) + " is not supported", nullptr);
    if (a.shape.size() > 3 || (a.shape.size() == 3 && a.shape[2] > 512)) assertion("dims <= 2", where);
    r.held = r.kind == Number::I32 ? densely(c.m, held, &r.kind) : densely(c.m, held);
    r.h    = a.shape.empty() ? 1 : static_cast<int>(a.shape[0]);
    r.w    = a.shape.size() < 2 ? 1 : static_cast<int>(a.shape[1]);
    r.c    = a.shape.size() < 3 ? 1 : static_cast<int>(a.shape[2]);
    return r;
}
std::array<double, 4> scalarIn(Call& c, int i, const char* name, std::array<double, 4> otherwise) {
    const Value* const v = c.get(i, name);
    if (!v || v->isNone()) return otherwise;
    std::array<double, 4> r{};
    if (v->number()) return r[0] = v->real(), r;
    std::vector<Value> all;
    if (v->is(Sort::Array)) {
        const Value  held = asArray(c.m, *v);
        const Number   f64  = Number::F64;
        const Value  d    = densely(c.m, held, &f64);
        const double* p   = reinterpret_cast<const double*>(arrayOf(d).at());
        for (long long k = 0; k < std::min(4ll, arrayOf(d).count()); ++k) r[static_cast<size_t>(k)] = p[k];
        return r;
    }
    if (!c.m.iterate(*v, all) || all.size() > 4) fault(std::string(":-1: error: (-5:Bad argument) in function\n> Overload resolution failed:\n>  - Scalar value for argument '") + name + "' is not numeric", nullptr);
    for (size_t k = 0; k < all.size(); ++k) r[k] = all[k].number() ? all[k].real() : 0.0;
    return r;
}
bool pairIn(Call& c, int i, const char* name, double& a, double& b) {
    const Value* const v = c.get(i, name);
    if (!v || v->isNone()) return false;
    std::vector<Value> all;
    if (v->is(Sort::Array)) {
        const std::array<double, 4> r = scalarIn(c, i, name, {});
        return a = r[0], b = r[1], true;
    }
    if (v->number() || !c.m.iterate(*v, all) || all.size() != 2 || !all[0].number() || !all[1].number())
        fault(std::string(":-1: error: (-5:Bad argument) in function\n> Overload resolution failed:\n>  - Can't parse '") + name + "'. Expected sequence length 2", nullptr);
    return a = all[0].real(), b = all[1].real(), true;
}
Value settle(Call& c, Mat r, int dst) {
    if (dst < 0) return r.held;
    const Value* const v = c.get(dst, "dst");
    if (!v || !v->is(Sort::Array)) return r.held;
    const Array& to = arrayOf(*v);
    if (to.kind != r.kind || to.count() != static_cast<long long>(r.count()) || to.shape[0] != r.h || !to.open) return r.held;
    return copyInto(c.m, to, to.shape == arrayOf(r.held).shape ? r.held : reshaped(c.m, r.held, to.shape)), *v;
}
Did give(Call& c, Mat r, double sums, int dst) {
    c.m.reckon(sums);
    return c.give(settle(c, std::move(r), dst));
}

namespace {

Mat maskIn(Call& c, int i, const Mat& a, const char* where) {
    if (!given(c, i, "mask")) return Mat();
    Mat m = matIn(c, i, "mask", where);
    if (m.kind != Number::U8 || m.h != a.h || m.w != a.w || m.c != 1) assertion("mask.empty() || mask.type() == CV_8U", where);
    return m;
}
double dotsOf(const Mat& a) { return static_cast<double>(a.h) * a.w; }

// ---- Colours ---------------------------------------------------------------------------------------------------------------------------------------
// A dot after the other: f(from, to).
template <class T, class F> Mat each(Machine& m, const Mat& a, int c, F&& f) {
    Mat            r = newMat(m, a.h, a.w, c, a.kind);
    const T*       p = a.at<T>();
    T*             q = r.at<T>();
    const size_t   n = static_cast<size_t>(a.h) * static_cast<size_t>(a.w), from = static_cast<size_t>(a.c), to = static_cast<size_t>(c);
    for (size_t i = 0; i < n; ++i, p += from, q += to) f(p, q);
    return r;
}
template <class T> T opaque() {
    if constexpr (std::is_integral_v<T>) return std::numeric_limits<T>::max();
    else return T(1);
}
template <class T> Mat greyOf(Machine& m, const Mat& a, int red) {
    return each<T>(m, a, 1, [&](const T* p, T* q) {
        if constexpr (std::is_integral_v<T>) *q = static_cast<T>((p[2 - red] * 3735 + p[1] * 19235 + p[red] * 9798 + (1 << 14)) >> 15);
        else *q = static_cast<T>(static_cast<float>(p[2 - red]) * 0.114f + static_cast<float>(p[1]) * 0.587f + static_cast<float>(p[red]) * 0.299f);
    });
}
void hsv(const U8* p, U8* q, int red, int around) {
    static const std::array<std::array<int, 256>, 3> kParts = [] {
        std::array<std::array<int, 256>, 3> t{};
        for (size_t i = 1; i < 256; ++i) t[0][i] = rounded((255 << 12) / static_cast<double>(i)), t[1][i] = rounded((180 << 12) / (6.0 * static_cast<double>(i))), t[2][i] = rounded((256 << 12) / (6.0 * static_cast<double>(i)));
        return t;
    }();
    const int b = p[2 - red], g = p[1], r = p[red], v = std::max({b, g, r}), diff = v - std::min({b, g, r});
    const int s = (diff * kParts[0][static_cast<size_t>(v)] + (1 << 11)) >> 12;
    int       h = v == r ? g - b : v == g ? b - r + 2 * diff : r - g + 4 * diff;
    h = (h * kParts[around == 180 ? 1 : 2][static_cast<size_t>(diff)] + (1 << 11)) >> 12;
    if (h < 0) h += around;
    q[0] = fit<U8>(h), q[1] = static_cast<U8>(s), q[2] = static_cast<U8>(v);
}
void hsvBack(float h, float s, float v, float* bgr, float scale) {
    if (s == 0.0f) return void(bgr[0] = bgr[1] = bgr[2] = v);
    h *= scale;
    while (h < 0.0f) h += 6.0f;
    while (h >= 6.0f) h -= 6.0f;
    int sector = static_cast<int>(std::floor(h));
    h -= static_cast<float>(sector);
    if (static_cast<unsigned>(sector) >= 6u) sector = 0, h = 0.0f;
    static constexpr int kWhich[6][3] = {{1, 3, 0}, {1, 0, 2}, {3, 0, 1}, {0, 2, 1}, {0, 1, 3}, {2, 1, 0}};
    const float          t[4]         = {v, v * (1.0f - s), v * (1.0f - s * h), v * (1.0f - s * (1.0f - h))};
    for (int k = 0; k < 3; ++k) bgr[k] = t[kWhich[sector][k]];
}
template <class T> void hsvOfReal(const T* p, T* q, int red) {
    const float b = static_cast<float>(p[2 - red]), g = static_cast<float>(p[1]), r = static_cast<float>(p[red]), v = std::max({r, g, b});
    float       diff = v - std::min({r, g, b});
    const float s = diff / static_cast<float>(std::fabs(v) + FLT_EPSILON);
    diff = static_cast<float>(60.0 / static_cast<double>(diff + FLT_EPSILON));
    float h = v == r ? (g - b) * diff : v == g ? (b - r) * diff + 120.0f : (r - g) * diff + 240.0f;
    if (h < 0.0f) h += 360.0f;
    q[0] = static_cast<T>(h), q[1] = static_cast<T>(s), q[2] = static_cast<T>(v);
}
Mat fromI420(Machine& m, const Mat& a, int red, const char* where) {
    if (a.h % 3 != 0 || a.w % 2 != 0 || a.kind != Number::U8) assertion("sz.width % 2 == 0 && sz.height % 3 == 0", where);
    const int h = a.h * 2 / 3, w = a.w;
    Mat       r = newMat(m, h, w, 3, Number::U8);
    const U8 *const Y = a.at<U8>(), *const U = Y + static_cast<size_t>(h) * static_cast<size_t>(w), *const V = U + static_cast<size_t>(h / 2) * static_cast<size_t>(w / 2);
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) {
            const size_t k = static_cast<size_t>(j / 2) * static_cast<size_t>(w / 2) + static_cast<size_t>(i / 2);
            const int    y = std::max(0, Y[static_cast<size_t>(j) * static_cast<size_t>(w) + static_cast<size_t>(i)] - 16) * 1220542, u = U[k] - 128, v = V[k] - 128, half = 1 << 19;
            U8* const    q = r.at<U8>(j) + 3 * i;
            q[red] = fit<U8>((y + half + 1673527 * v) >> 20), q[1] = fit<U8>((y + half - 852492 * v - 409993 * u) >> 20), q[2 - red] = fit<U8>((y + half + 2116026 * u) >> 20);
        }
    return r;
}
// L*a*b* of bytes goes through tables of whole numbers.
struct LabTables {
    std::array<int, 256>  light{}, y{}, root{};  // of a byte: how much light it is (0 ... 2040); of an L: Y and its cube root (16384 is white)
    std::array<int, 2048> cube{};                // the cube root of 0 ... 2040, 32768 is 1
    std::array<U8, 4096>  back{};                // of light (0 ... 4095) the byte
};
const LabTables& labTables() {
    static const LabTables kAll = [] {
        LabTables t;
        for (size_t i = 0; i < 256; ++i) {
            const double x = static_cast<double>(i) / 255.0, f = static_cast<double>(i) * 100.0 * 16384.0 / (255.0 * 116.0) + 16.0 * 16384.0 / 116.0;
            t.light[i] = rounded(2040.0 * (x <= 0.04045 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4)));
            t.y[i]     = i <= 20 ? rounded(static_cast<double>(i) * 16384.0 * 180.0 / (17.0 * 29.0 * 29.0 * 29.0)) : rounded(f * f * f / (16384.0 * 16384.0));
            t.root[i]  = i <= 20 ? rounded(16384.0 * (16.0 / 116.0 + static_cast<double>(i) * 5.0 / (3.0 * 17.0 * 29.0))) : rounded(f);
        }
        for (size_t i = 0; i < t.cube.size(); ++i) {
            const double x = static_cast<double>(i) / 2040.0;
            t.cube[i]      = rounded(32768.0 * (x < 216.0 / 24389.0 ? x * (841.0 / 108.0) + 16.0 / 116.0 : std::cbrt(x)));
        }
        t.cube[49] = 9454, t.cube[628] = 22126;  // (almost at a half; OpenCV finds these)
        for (size_t i = 0; i < t.back.size(); ++i) {
            const double x = static_cast<double>(i) / 4096.0;
            t.back[i]      = static_cast<U8>(rounded(255.0 * (x <= 0.0031308 ? x * 12.92 : 1.055 * std::pow(x, 1.0 / 2.4) - 0.055)));
        }
        return t;
    }();
    return kAll;
}
void toLab(const U8* p, U8* q, int red) {
    static const LabTables& t = labTables();
    const int  b = t.light[p[2 - red]], g = t.light[p[1]], r = t.light[p[red]];
    const auto f = [&](int cr, int cg, int cb) { return t.cube[static_cast<size_t>((r * cr + g * cg + b * cb + (1 << 11)) >> 12)]; };
    const int  x = f(1777, 1541, 778), y = f(871, 2929, 296), z = f(73, 448, 3575), half = (128 << 15) + (1 << 14);
    q[0] = fit<U8>((296 * y - 1336934 + (1 << 14)) >> 15), q[1] = fit<U8>((500 * (x - y) + half) >> 15), q[2] = fit<U8>((200 * (y - z) + half) >> 15);
}
void fromLab(const U8* p, U8* q, int to) {
    static const LabTables& t = labTables();
    const auto cube = [](int v) { return v <= 3390 ? v * 108 / 841 - 290 : v * v / 16384 * v / 16384; };
    const int  y = t.y[p[0]], root = t.root[p[0]], x = cube(root + ((5 * p[1] * 53687 + (1 << 7)) >> 13) - 4194), z = cube(root - ((p[2] * 41943 + (1 << 4)) >> 9) + 10485 - 1);
    const auto light = [&](int cx, int cy, int cz) { return t.back[static_cast<size_t>(std::clamp((cx * x + cy * y + cz * z + (1 << 13)) >> 14, 0, 4095))]; };
    q[to] = light(12615, -6296, -2223), q[1] = light(-3773, 7684, 185), q[2 - to] = light(217, -836, 4715);
}
void toLab(const float* bgr, float* lab) {  // with the white of daylight
    float c[3] = {bgr[2], bgr[1], bgr[0]};
    for (float& x : c) x = x <= 0.04045f ? x / 12.92f : std::pow((x + 0.055f) / 1.055f, 2.4f);
    const float x = (0.412453f * c[0] + 0.357580f * c[1] + 0.180423f * c[2]) / 0.950456f, y = 0.212671f * c[0] + 0.715160f * c[1] + 0.072169f * c[2], z = (0.019334f * c[0] + 0.119193f * c[1] + 0.950227f * c[2]) / 1.088754f;
    const auto  f = [](float t) { return t > 0.008856f ? std::cbrt(t) : 7.787f * t + 16.0f / 116.0f; };
    lab[0] = y > 0.008856f ? 116.0f * std::cbrt(y) - 16.0f : 903.3f * y, lab[1] = 500.0f * (f(x) - f(y)), lab[2] = 200.0f * (f(y) - f(z));
}
void fromLab(const float* lab, float* bgr) {
    const float fy = lab[0] <= 8.0f ? 7.787f * lab[0] / 903.3f + 16.0f / 116.0f : (lab[0] + 16.0f) / 116.0f, y = lab[0] <= 8.0f ? lab[0] / 903.3f : fy * fy * fy, fx = lab[1] / 500.0f + fy, fz = fy - lab[2] / 200.0f;
    const auto  back = [](float f) { return f <= 6.0f / 29.0f ? (f - 16.0f / 116.0f) / 7.787f : f * f * f; };
    const float x = back(fx) * 0.950456f, z = back(fz) * 1.088754f;
    const float c[3] = {0.055648f * x - 0.204043f * y + 1.057311f * z, -0.969256f * x + 1.875991f * y + 0.041556f * z, 3.240479f * x - 1.537150f * y - 0.498535f * z};
    for (int k = 0; k < 3; ++k) {
        const float v = std::clamp(c[k], 0.0f, 1.0f);
        bgr[k]        = v <= 0.0031308f ? 12.92f * v : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
    }
}
void toHls(const float* bgr, float* q) {
    const float b = bgr[0], g = bgr[1], r = bgr[2], top = std::max({r, g, b}), low = std::min({r, g, b}), diff = top - low, l = (top + low) * 0.5f;
    q[0] = q[2] = 0.0f, q[1] = l;
    if (diff <= FLT_EPSILON) return;
    q[2] = l < 0.5f ? diff / (top + low) : diff / (2.0f - top - low);
    const float k = 60.0f / diff;
    const double times = k;  // (what is added is added before it is rounded)
    q[0] = static_cast<float>(top == r ? (g - b) * times + (g < b ? 360.0 : 0.0) : top == g ? (b - r) * times + 120.0 : (r - g) * times + 240.0);
}
void fromHls(const float* p, float* bgr) {
    const float l = p[1], s = p[2];
    if (s == 0.0f) return void(bgr[0] = bgr[1] = bgr[2] = l);
    const float p2 = l <= 0.5f ? l * (1.0f + s) : l + s - l * s, p1 = 2.0f * l - p2;
    float       h  = p[0] / 60.0f;
    const int   n  = static_cast<int>(std::floor(h));
    h -= static_cast<float>(n);
    static constexpr int kWhich[6][3] = {{1, 3, 0}, {1, 0, 2}, {3, 0, 1}, {0, 2, 1}, {0, 1, 3}, {2, 1, 0}};
    const float          t[4]         = {p2, p1, p1 + (p2 - p1) * (1.0f - h), p1 + (p2 - p1) * h};
    for (int k = 0; k < 3; ++k) bgr[k] = t[kWhich[((n % 6) + 6) % 6][k]];
}

Did cvtColor(Call& c) {
    static constexpr char kFn[] = "cvtColor";
    const Mat a    = matIn(c, 0, "src", kFn);
    const int code = wholeIn(c, 1, "code", -1);
    if (a.empty()) assertion("!_src.empty()", kFn);
    Machine&     m    = c.m;
    const double dots = dotsOf(a);
    const auto   need = [&](bool fine) {
        if (!fine) fault("error: (-2:Unspecified error) in function '" + std::string(kFn) + "'\n> Invalid number of channels in input image:\n>     'VScn::contains(scn)'\n> where\n>     'scn' is " + std::to_string(a.c), nullptr);
    };
    const bool colour = a.c == 3 || a.c == 4;
    Mat        r;
    const auto depth = [&](auto f) {  // for pictures of bytes, shorts and floats
        if (a.kind == Number::U8) r = f(U8{});
        else if (a.kind == Number::U16) r = f(std::uint16_t{});
        else if (a.kind == Number::F32) r = f(0.0f);
        else fault("error: (-2:Unspecified error) in function '" + std::string(kFn) + "'\n> Unsupported depth of input image:\n>     'VDepth::contains(depth)'\n> where\n>     'depth' is " + std::string(a.kind == Number::F64 ? "6 (CV_64F)" : a.kind == Number::I32 ? "4 (CV_32S)" : "3 (CV_16S)"), nullptr);
    };
    const auto swapped = [&](int to, bool swap) {
        need(to == 4 || to == 3 ? colour : false);
        depth([&](auto x) {
            using T = decltype(x);
            return each<T>(m, a, to, [&](const T* p, T* q) {
                const T b = p[swap ? 2 : 0], g = p[1], e = p[swap ? 0 : 2];
                if (to == 4) q[3] = a.c == 4 ? p[3] : opaque<T>();
                q[0] = b, q[1] = g, q[2] = e;
            });
        });
        return give(c, r, dots, 2);
    };
    // Those that are worked out with a point: bytes stand for 0 ... 1.
    const auto real = [&](auto f, std::array<float, 3> times, std::array<float, 3> more, bool back) {
        if (a.kind == Number::U8)
            r = each<U8>(m, a, 3, [&](const U8* p, U8* q) {
                float v[3], u[3];
                for (int k = 0; k < 3; ++k) v[k] = back ? (static_cast<float>(p[k]) - more[static_cast<size_t>(k)]) / times[static_cast<size_t>(k)] : static_cast<float>(p[k]) * (1.0f / 255.0f);
                f(v, u);
                for (int k = 0; k < 3; ++k) q[k] = fit<U8>(back ? u[k] * 255.0f : u[k] * times[static_cast<size_t>(k)] + more[static_cast<size_t>(k)]);
            });
        else if (a.kind == Number::F32) r = each<float>(m, a, 3, [&](const float* p, float* q) { f(p, q); });
        else assertion("depth == CV_8U || depth == CV_32F", kFn);
        return give(c, r, 30.0 * dots, 2);
    };
    const int red = code == 7 || code == 11 || code == 37 || code == 41 || code == 67 || code == 83 || code == 45 || code == 53 ? 0 : 2;  // where it is in the picture that is given
    switch (code) {
        case 0: case 1: case 2: case 3: case 4: case 5: return swapped(code == 0 || code == 2 || code == 5 ? 4 : 3, code >= 2);  // BGR2BGRA, BGRA2BGR, BGR2RGBA, RGBA2BGR, BGR2RGB, BGRA2RGBA
        case 6: case 7: case 10: case 11:
            need(colour);
            depth([&](auto x) { return greyOf<decltype(x)>(m, a, red); });
            return give(c, r, dots, 2);
        case 8: case 9: {
            need(a.c == 1);
            const int to = code == 8 ? 3 : 4;
            depth([&](auto x) {
                using T = decltype(x);
                return each<T>(m, a, to, [&](const T* p, T* q) {
                    q[0] = q[1] = q[2] = *p;
                    if (to == 4) q[3] = opaque<T>();
                });
            });
            return give(c, r, dots, 2);
        }
        case 36: case 37: case 82: case 83: {  // to YCrCb, YUV
            need(colour);
            const bool uv = code >= 82;
            if (a.kind == Number::U8)
                r = each<U8>(m, a, 3, [&](const U8* p, U8* q) {
                    const int y = (p[2 - red] * 1868 + p[1] * 9617 + p[red] * 4899 + (1 << 13)) >> 14, half = (128 << 14) + (1 << 13);
                    const int cr = ((p[red] - y) * (uv ? 14369 : 11682) + half) >> 14, cb = ((p[2 - red] - y) * (uv ? 8061 : 9241) + half) >> 14;
                    q[0] = fit<U8>(y), q[1] = fit<U8>(uv ? cb : cr), q[2] = fit<U8>(uv ? cr : cb);
                });
            else if (a.kind == Number::F32)
                r = each<float>(m, a, 3, [&](const float* p, float* q) {
                    const float y = p[2 - red] * 0.114f + p[1] * 0.587f + p[red] * 0.299f, cr = (p[red] - y) * (uv ? 0.877f : 0.713f) + 0.5f, cb = (p[2 - red] - y) * (uv ? 0.492f : 0.564f) + 0.5f;
                    q[0] = y, q[1] = uv ? cb : cr, q[2] = uv ? cr : cb;
                });
            else assertion("depth == CV_8U || depth == CV_32F", kFn);
            return give(c, r, 4.0 * dots, 2);
        }
        case 38: case 39: case 84: case 85: {  // from them
            need(colour);
            const bool uv = code >= 84;
            const int  to = code == 38 || code == 84 ? 2 : 0;
            if (a.kind == Number::F32) {
                r = each<float>(m, a, 3, [&](const float* p, float* q) {
                    const float y = p[0], cr = p[uv ? 2 : 1] - 0.5f, cb = p[uv ? 1 : 2] - 0.5f;
                    q[2 - to] = y + cb * (uv ? 2.032f : 1.773f), q[1] = y + cr * (uv ? -0.581f : -0.714f) + cb * (uv ? -0.395f : -0.344f), q[to] = y + cr * (uv ? 1.140f : 1.403f);
                });
                return give(c, r, 4.0 * dots, 2);
            }
            if (a.kind != Number::U8) assertion("depth == CV_8U || depth == CV_32F", kFn);
            r = each<U8>(m, a, 3, [&](const U8* p, U8* q) {
                const int y = p[0], cr = p[uv ? 2 : 1] - 128, cb = p[uv ? 1 : 2] - 128, half = 1 << 13;
                q[2 - to] = fit<U8>(y + ((cb * (uv ? 33292 : 29049) + half) >> 14)), q[1] = fit<U8>(y + ((cb * (uv ? -6472 : -5636) + cr * (uv ? -9519 : -11698) + half) >> 14));
                q[to]     = fit<U8>(y + ((cr * (uv ? 18678 : 22987) + half) >> 14));
            });
            return give(c, r, 4.0 * dots, 2);
        }
        case 40: case 41: case 66: case 67:  // to HSV; _FULL: a circle has 256 steps
            need(colour);
            if (a.kind == Number::U8) r = each<U8>(m, a, 3, [&](const U8* p, U8* q) { hsv(p, q, red, code < 60 ? 180 : 256); });
            else if (a.kind == Number::F32) r = each<float>(m, a, 3, [&](const float* p, float* q) { hsvOfReal(p, q, red); });
            else assertion("depth == CV_8U || depth == CV_32F", kFn);
            return give(c, r, 5.0 * dots, 2);
        case 54: case 55: case 70: case 71: {  // from it
            need(colour);
            const int   to    = code == 54 || code == 70 ? 2 : 0;
            const float scale = code < 60 ? 6.0f / 180.0f : 6.0f / 255.0f;
            if (a.kind == Number::U8)
                r = each<U8>(m, a, 3, [&, x = 0](const U8* p, U8* q) mutable {
                    float      bgr[3];
                    const bool fast = x < a.w / 16 * 16;  // (OpenCV works out sixteen at a time and leaves out what is behind the point; the last ones of a row it rounds)
                    x = x + 1 == a.w ? 0 : x + 1;
                    hsvBack(p[0], static_cast<float>(p[1]) * (1.0f / 255.0f), static_cast<float>(p[2]) * (1.0f / 255.0f), bgr, scale);
                    for (float& v : bgr) v = fast ? std::floor(v * 255.0f) : v * 255.0f;
                    q[2 - to] = fit<U8>(bgr[0]), q[1] = fit<U8>(bgr[1]), q[to] = fit<U8>(bgr[2]);
                });
            else if (a.kind == Number::F32)
                r = each<float>(m, a, 3, [&](const float* p, float* q) {
                    float bgr[3];
                    hsvBack(p[0], p[1], p[2], bgr, 6.0f / 360.0f);
                    q[2 - to] = bgr[0], q[1] = bgr[1], q[to] = bgr[2];
                });
            else assertion("depth == CV_8U || depth == CV_32F", kFn);
            return give(c, r, 8.0 * dots, 2);
        }
        case 44: case 45:  // to L*a*b*
            need(colour);
            if (a.kind == Number::U8) return r = each<U8>(m, a, 3, [&](const U8* p, U8* q) { toLab(p, q, red); }), give(c, r, 10.0 * dots, 2);
            return real([&](const float* p, float* q) {
                const float bgr[3] = {p[2 - red], p[1], p[red]};
                toLab(bgr, q);
            }, {}, {}, false);
        case 56: case 57:
            need(a.c == 3);
            if (a.kind == Number::U8) return r = each<U8>(m, a, 3, [&](const U8* p, U8* q) { fromLab(p, q, code == 56 ? 2 : 0); }), give(c, r, 10.0 * dots, 2);
            return real([&](const float* p, float* q) {
                fromLab(p, q);
                if (code == 57) std::swap(q[0], q[2]);
            }, {}, {}, true);
        case 52: case 53:  // to HLS
            need(colour);
            return real([&](const float* p, float* q) {
                const float bgr[3] = {p[2 - red], p[1], p[red]};
                toHls(bgr, q);
            }, {0.5f, 255.0f, 255.0f}, {0.0f, 0.0f, 0.0f}, false);
        case 60: case 61:
            need(a.c == 3);
            return real([&](const float* p, float* q) {
                fromHls(p, q);
                if (code == 61) std::swap(q[0], q[2]);
            }, {0.5f, 255.0f, 255.0f}, {0.0f, 0.0f, 0.0f}, true);
        case 100: case 101: need(a.c == 1); return give(c, fromI420(m, a, code == 100 ? 0 : 2, kFn), 4.0 * dots, 2);  // YUV420 as a camera gives it
        case 106:
            need(a.c == 1);
            r = newMat(m, a.h * 2 / 3, a.w, 1, Number::U8);
            std::memcpy(r.at<U8>(), a.at<U8>(), r.count());
            return give(c, r, 0.2 * dots, 2);
        default: fault("error: (-206:Bad flag (parameter or structure field)) Unknown/unsupported color conversion code", kFn);
    }
}

// ---- What is bright and what is dark ------------------------------------------------------------------------------------------------------------------------
double otsu(const std::array<int, 256>& h, double total) {  // so that both sides differ most
    double mu = 0.0;
    for (int i = 0; i < 256; ++i) mu += i * static_cast<double>(h[static_cast<size_t>(i)]);
    const double scale = 1.0 / total;
    mu *= scale;
    double mu1 = 0.0, q1 = 0.0, most = 0.0, at = 0.0;
    for (int i = 0; i < 256; ++i) {
        const double p = h[static_cast<size_t>(i)] * scale;
        mu1 *= q1, q1 += p;
        const double q2 = 1.0 - q1;
        if (std::min(q1, q2) < FLT_EPSILON || std::max(q1, q2) > 1.0 - FLT_EPSILON) continue;
        mu1 = (mu1 + i * p) / q1;
        const double mu2 = (mu - q1 * mu1) / q2, sigma = q1 * q2 * (mu1 - mu2) * (mu1 - mu2);
        if (sigma > most) most = sigma, at = i;
    }
    return at;
}
double triangle(std::array<int, 256> h) {
    int left = 0, right = 0, top = 0, most = 0;
    for (int i = 0; i < 256; ++i)
        if (h[static_cast<size_t>(i)] > 0) {
            left = i;
            break;
        }
    if (left > 0) --left;
    for (int i = 255; i > 0; --i)
        if (h[static_cast<size_t>(i)] > 0) {
            right = i;
            break;
        }
    if (right < 255) ++right;
    for (int i = 0; i < 256; ++i)
        if (h[static_cast<size_t>(i)] > most) most = h[static_cast<size_t>(i)], top = i;
    const bool turn = top - left < right - top;
    if (turn) std::reverse(h.begin(), h.end()), left = 255 - right, top = 255 - top;
    double at = left, far = 0.0;
    for (int i = left + 1; i <= top; ++i) {
        const double d = static_cast<double>(most) * i + static_cast<double>(left - top) * h[static_cast<size_t>(i)];
        if (d > far) far = d, at = i;
    }
    --at;
    return turn ? 255 - at : at;
}
Did threshold(Call& c) {
    static constexpr char kFn[] = "threshold";
    const Mat a    = matIn(c, 0, "src", kFn);
    double    at   = numberIn(c, 1, "thresh", 0.0);
    const double top = numberIn(c, 2, "maxval", 255.0);
    int       type = wholeIn(c, 3, "type", 0);
    if (const int by = type & 24; by) {
        if (a.kind != Number::U8 || a.c != 1)
            fault("error: (-2:Unspecified error) in function '" + std::string(kFn) + "'\n> THRESH_" + (by == 8 ? "OTSU" : "TRIANGLE") + " mode:\n>     'src_type == CV_8UC1 || src_type == CV_16UC1'\n> where\n>     'src_type' is not (" + nameOf(a.kind) + ", " + std::to_string(a.c) + " channels)", nullptr);
        std::array<int, 256> h{};
        for (size_t k = 0; k < a.count(); ++k) ++h[a.at<U8>()[k]];
        at = by == 8 ? otsu(h, static_cast<double>(a.count())) : triangle(h);
    }
    type &= 7;
    if (type > 4) fault("error: (-206:Bad flag (parameter or structure field)) Unknown threshold type", kFn);
    if (a.kind == Number::U8 || a.kind == Number::I16 || a.kind == Number::U16) at = std::floor(at);
    const double edge = a.kind == Number::F32 ? static_cast<double>(static_cast<float>(at)) : at;
    Mat r = newMat(c.m, a.h, a.w, a.c, a.kind);
    withKind(a.kind, [&](auto x) {
        using T         = decltype(x);
        const T* const p = a.at<T>();
        T* const       q = r.at<T>();
        const T        high = fit<T>(top), cut = fit<T>(at);
        for (size_t k = 0; k < a.count(); ++k) {
            const bool above = static_cast<double>(p[k]) > edge;
            q[k] = type == 0 ? (above ? high : T(0)) : type == 1 ? (above ? T(0) : high) : type == 2 ? (above ? cut : p[k]) : type == 3 ? (above ? p[k] : T(0)) : above ? T(0) : p[k];
        }
    });
    c.m.reckon(0.5 * static_cast<double>(a.count()));
    return c.give(tuple(c.m, {Value::of(at), settle(c, r, 4)}));
}
Did inRange(Call& c) {
    const Mat a = matIn(c, 0, "src", "inRange");
    std::array<double, 4> low = scalarIn(c, 1, "lowerb", {}), high = scalarIn(c, 2, "upperb", {});
    if (a.kind == Number::F32)
        for (size_t k = 0; k < 4; ++k) low[k] = static_cast<double>(static_cast<float>(low[k])), high[k] = static_cast<double>(static_cast<float>(high[k]));
    if (a.c > 4) assertion("scn <= 4", "inRange");
    Mat r = newMat(c.m, a.h, a.w, 1, Number::U8);
    withKind(a.kind, [&](auto x) {
        using T           = decltype(x);
        const T* p        = a.at<T>();
        U8*      q        = r.at<U8>();
        const auto across = static_cast<size_t>(a.c);
        for (size_t k = 0; k < r.count(); ++k, p += across) {
            bool in = true;
            for (size_t e = 0; e < across; ++e) in = in && static_cast<double>(p[e]) >= low[e] && static_cast<double>(p[e]) <= high[e];
            q[k] = in ? 255 : 0;
        }
    });
    return give(c, r, static_cast<double>(a.count()), 3);
}
Did lut(Call& c) {
    const Mat a = matIn(c, 0, "src", "LUT"), t = matIn(c, 1, "lut", "LUT");
    if (a.kind != Number::U8 || t.h * t.w != 256 || (t.c != 1 && t.c != a.c)) assertion("(lutcn == cn || lutcn == 1) && _lut.total() == 256 && _lut.isContinuous() && (depth == CV_8U || depth == CV_8S)", "LUT");
    Mat r = newMat(c.m, a.h, a.w, a.c, t.kind);
    withKind(t.kind, [&](auto x) {
        using T         = decltype(x);
        const T* const l = t.at<T>();
        const size_t   n = static_cast<size_t>(t.c);
        for (size_t k = 0; k < a.count(); ++k) r.at<T>()[k] = l[a.at<U8>()[k] * n + k % n];
    });
    return give(c, r, 0.5 * static_cast<double>(a.count()), 2);
}

// ---- Arithmetic ------------------------------------------------------------------------------------------------------------------------------------------------
enum How { kAdds, kTakes, kApart, kTimes, kOver, kAnd, kOr, kXor, kLeast, kMost };
// A picture with another one, or with one number for each channel (a plain number is only for the first one, as in the real cv2).
template <How H> Did both(Call& c) {
    static constexpr const char* kNames[] = {"add", "subtract", "absdiff", "multiply", "divide", "bitwise_and", "bitwise_or", "bitwise_xor", "min", "max"};
    const char* const            fn       = kNames[H];
    const Value *const v1 = c.get(0, "src1"), *const v2 = c.get(1, "src2");
    if (!v1 || v1->isNone() || !v2 || v2->isNone()) fault("error: (-209:Sizes of input arguments do not match) The operation is neither 'array op array' (where arrays have the same size and type), nor 'array op scalar', nor 'scalar op array'", fn);
    const auto one = [](const Value& v) { return !v.is(Sort::Array) || arrayOf(v).single; };
    bool       flat1 = one(*v1), flat2 = one(*v2);
    Mat        a = flat1 ? Mat() : matIn(c, 0, "src1", fn), b = flat2 ? Mat() : matIn(c, 1, "src2", fn);
    if (flat1 && flat2) flat1 = false, a = newMat(c.m, 1, 1, 1, Number::F64), *a.at<double>() = scalarIn(c, 0, "src1", {})[0];
    if (!flat1 && !flat2 && (a.h != b.h || a.w != b.w || a.c != b.c)) {
        const auto numbers = [](const Mat& x, const Mat& of) { return static_cast<int>(x.count()) == of.c || (x.count() == 4 && of.c < 4); };  // (np.array([1, 2, 3]) is one for each channel)
        if (b.kind == Number::F64 && numbers(b, a)) flat2 = true;
        else if (a.kind == Number::F64 && numbers(a, b)) flat1 = true;
        else fault("error: (-209:Sizes of input arguments do not match) The operation is neither 'array op array' (where arrays have the same size and the same number of channels), nor 'array op scalar', nor 'scalar op array'", fn);
    }
    const std::array<double, 4> s1 = flat1 ? scalarIn(c, 0, "src1", {}) : std::array<double, 4>{}, s2 = flat2 ? scalarIn(c, 1, "src2", {}) : std::array<double, 4>{};
    const Mat&   of      = flat1 ? b : a;
    constexpr bool scales = H == kTimes || H == kOver, masks = H != kTimes && H != kOver && H != kApart && H != kLeast && H != kMost;
    const double scale   = scales ? numberIn(c, 3, "scale", 1.0) : 1.0;
    Number         to      = of.kind;
    const bool   depth   = H == kAdds || H == kTakes || scales ? depthOf(wholeIn(c, 4, "dtype", -1), to) : false;
    if (!flat1 && !flat2 && a.kind != b.kind && !depth)
        fault(H >= kAnd && H <= kXor ? "error: (-209:Sizes of input arguments do not match) The operation is neither 'array op array' (where arrays have the same size and type), nor 'array op scalar', nor 'scalar op array'"
                                     : "error: (-5:Bad argument) When the input arrays in add/subtract/multiply/divide functions have different types, the output array type must be explicitly specified", fn);
    const Mat mask = masks && given(c, 3, "mask") ? matIn(c, 3, "mask", fn) : Mat();
    if (mask.h && (mask.kind != Number::U8 || mask.h != of.h || mask.w != of.w)) assertion("(mtype == CV_8U || mtype == CV_8S) && _mask.sameSize(*psrc1)", fn);
    Mat r = newMat(c.m, of.h, of.w, of.c, to);
    if (const Value* const d = c.get(2, "dst"); mask.h && d && d->is(Sort::Array) && arrayOf(*d).kind == to && arrayOf(*d).count() == static_cast<long long>(r.count())) copyInto(c.m, arrayOf(r.held), reshaped(c.m, *d, arrayOf(r.held).shape));
    const auto   n = of.count();
    const auto   e = static_cast<size_t>(of.c);
    const auto   go = [&](auto get1, auto get2, auto set) {
        for (size_t k = 0; k < n; ++k)
            if (!mask.h || mask.at<U8>()[k / e]) set(k, get1(k), get2(k));
    };
    if constexpr (H == kAnd || H == kOr || H == kXor) {
        const size_t wide = static_cast<size_t>(sizeOf(of.kind));
        std::array<std::string, 2> flat;
        for (int side = 0; side < 2; ++side)
            if (side ? flat2 : flat1)
                for (size_t k = 0; k < e; ++k) withKind(of.kind, [&](auto x) {
                    using T   = decltype(x);
                    const T v = fit<T>((side ? s2 : s1)[k % 4]);
                    flat[static_cast<size_t>(side)].append(reinterpret_cast<const char*>(&v), sizeof v);
                });
        const char *const p = flat1 ? flat[0].data() : a.at<char>(), *const q = flat2 ? flat[1].data() : b.at<char>();
        char* const       t = r.at<char>();
        for (size_t k = 0; k < n * wide; ++k) {
            if (mask.h && !mask.at<U8>()[k / (e * wide)]) continue;
            const char x = p[flat1 ? k % (e * wide) : k], y = q[flat2 ? k % (e * wide) : k];
            t[k] = static_cast<char>(H == kAnd ? x & y : H == kOr ? x | y : x ^ y);
        }
    } else if (of.kind == Number::U8 && to == Number::U8 && !flat1 && !flat2 && !scales) {
        const U8 *const p = a.at<U8>(), *const q = b.at<U8>();
        U8* const       t = r.at<U8>();
        go([&](size_t k) { return static_cast<int>(p[k]); }, [&](size_t k) { return static_cast<int>(q[k]); }, [&](size_t k, int x, int y) { t[k] = fit<U8>(H == kAdds ? x + y : H == kTakes ? x - y : H == kApart ? std::abs(x - y) : H == kLeast ? std::min(x, y) : std::max(x, y)); });
    } else {
        const Number   f64 = Number::F64;
        const Mat    x = flat1 ? Mat() : asKind(c.m, a, f64), y = flat2 ? Mat() : asKind(c.m, b, f64);
        const double *const p = flat1 ? nullptr : x.at<double>(), *const q = flat2 ? nullptr : y.at<double>();
        withKind(to, [&](auto z) {
            using T    = decltype(z);
            T* const t = r.at<T>();
            go([&](size_t k) { return p ? p[k] : s1[k % e % 4]; }, [&](size_t k) { return q ? q[k] : s2[k % e % 4]; }, [&](size_t k, double u, double v) {
                double w = 0.0;
                switch (H) {
                    case kAdds: w = u + v; break;
                    case kTakes: w = u - v; break;
                    case kApart: w = std::fabs(u - v); break;
                    case kTimes: w = scale == 1.0 ? u * v : u * v * scale; break;
                    case kOver: w = v == 0.0 && std::is_integral_v<T> ? 0.0 : u * scale / v; break;
                    case kLeast: w = std::min(u, v); break;
                    default: w = std::max(u, v); break;
                }
                t[k] = fit<T>(w);
            });
        });
    }
    return give(c, r, 0.5 * static_cast<double>(n), 2);
}
Did bitwiseNot(Call& c) {
    const Mat a = matIn(c, 0, "src", "bitwise_not"), mask = given(c, 2, "mask") ? matIn(c, 2, "mask", "bitwise_not") : Mat();
    Mat       r = newMat(c.m, a.h, a.w, a.c, a.kind);
    const size_t wide = static_cast<size_t>(sizeOf(a.kind)) * static_cast<size_t>(a.c), n = a.count() * static_cast<size_t>(sizeOf(a.kind));
    for (size_t k = 0; k < n; ++k)
        if (!mask.h || mask.at<U8>()[k / wide]) r.at<U8>()[k] = static_cast<U8>(~a.at<U8>()[k]);
    return give(c, r, 0.2 * static_cast<double>(n), 1);
}
Did addWeighted(Call& c) {
    const Mat    a = matIn(c, 0, "src1", "addWeighted"), b = matIn(c, 2, "src2", "addWeighted");
    const double x = numberIn(c, 1, "alpha", 1.0), y = numberIn(c, 3, "beta", 1.0), more = numberIn(c, 4, "gamma", 0.0);
    if (a.h != b.h || a.w != b.w || a.c != b.c) fault("error: (-209:Sizes of input arguments do not match) The operation is neither 'array op array' (where arrays have the same size and the same number of channels), nor 'array op scalar', nor 'scalar op array'", "arithm_op");
    Number to = a.kind;
    depthOf(wholeIn(c, 6, "dtype", -1), to);
    Mat r = newMat(c.m, a.h, a.w, a.c, to);
    if (a.kind == Number::U8 && b.kind == Number::U8 && to == Number::U8) {
        const double u = static_cast<float>(x), v = static_cast<float>(y), g = static_cast<float>(more);
        for (size_t k = 0; k < a.count(); ++k) r.at<U8>()[k] = fit<U8>(static_cast<float>(a.at<U8>()[k] * u + static_cast<double>(static_cast<float>(b.at<U8>()[k] * v + g))));  // (rounded where OpenCV does)
    } else {
        const Mat p = asKind(c.m, a, Number::F64), q = asKind(c.m, b, Number::F64);
        withKind(to, [&](auto z) {
            using T = decltype(z);
            for (size_t k = 0; k < a.count(); ++k) r.at<T>()[k] = fit<T>(p.at<double>()[k] * x + q.at<double>()[k] * y + more);
        });
    }
    return give(c, r, 2.0 * static_cast<double>(a.count()), 5);
}
Mat scaled(Machine& m, const Mat& a, Number to, double times, double more, bool size) {  // size: without its sign
    Mat r = newMat(m, a.h, a.w, a.c, to);
    withKind(a.kind, [&](auto x) {
        using A = decltype(x);
        withKind(to, [&](auto z) {
            using T       = decltype(z);
            const A* p    = a.at<A>();
            T*       q    = r.at<T>();
            const auto go = [&](auto s, auto o) {
                for (size_t k = 0; k < a.count(); ++k) {
                    const auto v = static_cast<decltype(s)>(p[k]) * s + o;
                    q[k]         = fit<T>(size ? std::fabs(v) : v);
                }
            };
            constexpr bool single = (sizeof(A) <= 2 && sizeof(T) <= 4) || (std::is_same_v<A, float> && !std::is_same_v<T, double>);
            if (const bool exact = !single && !size; exact) go(times, more);
            else go(static_cast<float>(times), static_cast<float>(more));
        });
    });
    return r;
}
Did convertScaleAbs(Call& c) {
    const Mat a = matIn(c, 0, "src", "convertScaleAbs");
    return give(c, scaled(c.m, a, Number::U8, numberIn(c, 2, "alpha", 1.0), numberIn(c, 3, "beta", 0.0), true), 2.0 * static_cast<double>(a.count()), 1);
}
struct Extremes {
    double least = 0.0, most = 0.0;
    size_t low = 0, high = 0;
    bool   any = false;
};
Extremes extremes(const Mat& a, const Mat& mask) {
    Extremes r;
    withKind(a.kind, [&](auto x) {
        using T    = decltype(x);
        const T* p = a.at<T>();
        for (size_t k = 0; k < a.count(); ++k) {
            if (mask.h && !mask.at<U8>()[k / static_cast<size_t>(a.c)]) continue;
            const double v = static_cast<double>(p[k]);
            if (!r.any || v < r.least) r.least = v, r.low = k;
            if (!r.any || v > r.most) r.most = v, r.high = k;
            r.any = true;
        }
    });
    return r;
}
double normOf(const Mat& a, int type, const Mat& mask) {
    double r = 0.0;
    withKind(a.kind, [&](auto x) {
        using T    = decltype(x);
        const T* p = a.at<T>();
        for (size_t k = 0; k < a.count(); ++k) {
            if (!mask.empty() && !mask.at<U8>()[k / static_cast<size_t>(a.c)]) continue;
            const double v = std::fabs(static_cast<double>(p[k]));
            r = type == 1 ? std::max(r, v) : type == 2 ? r + v : r + v * v;
        }
    });
    return type == 4 ? std::sqrt(r) : r;
}
Did norm(Call& c) {
    const Mat          a    = matIn(c, 0, "src1", "norm");
    const Value* const b    = c.get(1, "src2");
    const bool         two  = b && b->is(Sort::Array);
    const int          type = two ? wholeIn(c, 2, "normType", 4) : wholeIn(c, 1, "normType", 4);
    Mat                d    = a;
    const int          m    = two ? 3 : 2;
    const Mat          mask = maskIn(c, m, a, "norm");
    if (two) {
        const Mat x = asKind(c.m, a, Number::F64), y = asKind(c.m, matIn(c, 1, "src2", "norm"), Number::F64);
        if (x.count() != y.count()) assertion("_src1.sameSize(_src2) && _src1.type() == _src2.type()", "norm");
        d = newMat(c.m, a.h, a.w, a.c, Number::F64);
        for (size_t k = 0; k < d.count(); ++k) d.at<double>()[k] = x.at<double>()[k] - y.at<double>()[k];
    }
    c.m.reckon(static_cast<double>(a.count()));
    return c.give(Value::of(normOf(d, type & 7, mask)));
}
Did normalize(Call& c) {
    const Mat    a     = matIn(c, 0, "src", "normalize");
    const double alpha = numberIn(c, 2, "alpha", 1.0), beta = numberIn(c, 3, "beta", 0.0);
    const int    type  = wholeIn(c, 4, "norm_type", 4);
    Number         to    = a.kind;
    depthOf(wholeIn(c, 5, "dtype", -1), to);
    const Mat mask = given(c, 6, "mask") ? matIn(c, 6, "mask", "normalize") : Mat();
    double    times = 1.0, more = 0.0;
    if (type == 32) {
        const Extremes e    = extremes(a, mask);
        const double   low  = std::min(alpha, beta), high = std::max(alpha, beta);
        times = (high - low) * (e.most - e.least > DBL_EPSILON ? 1.0 / (e.most - e.least) : 0.0);
        if (to == Number::F32) times = static_cast<double>(static_cast<float>(times)), more = static_cast<double>(static_cast<float>(low) - static_cast<float>(e.least * times));
        else more = low - e.least * times;
    } else {
        const double n = normOf(a, type & 7, mask);
        times          = n > DBL_EPSILON ? alpha / n : 0.0;
    }
    return give(c, scaled(c.m, a, to, times, more, false), 3.0 * static_cast<double>(a.count()), 1);
}
Did magnitude(Call& c) {
    const Mat x = matIn(c, 0, "x", "magnitude"), y = matIn(c, 1, "y", "magnitude");
    if (x.kind != y.kind || x.count() != y.count() || (x.kind != Number::F32 && x.kind != Number::F64)) assertion("src1.size() == src2.size() && type == src2.type() && (depth == CV_32F || depth == CV_64F)", "magnitude");
    Mat r = newMat(c.m, x.h, x.w, x.c, x.kind);
    for (size_t k = 0; k < x.count(); ++k)
        if (x.kind == Number::F32) r.at<float>()[k] = std::sqrt(x.at<float>()[k] * x.at<float>()[k] + y.at<float>()[k] * y.at<float>()[k]);
        else r.at<double>()[k] = std::sqrt(x.at<double>()[k] * x.at<double>()[k] + y.at<double>()[k] * y.at<double>()[k]);
    return give(c, r, 4.0 * static_cast<double>(x.count()), 2);
}
float angleOf(float y, float x) {  // in degrees, 0 ... 360; at most a hundredth of one wrong
    constexpr float p1 = 0.9997878412794807f * 57.29577951308232f, p3 = -0.3258083974640975f * 57.29577951308232f, p5 = 0.1555786518463281f * 57.29577951308232f, p7 = -0.04432655554792128f * 57.29577951308232f;
    const float     ax = std::fabs(x), ay = std::fabs(y), t = std::min(ax, ay) / (std::max(ax, ay) + 2.220446049250313e-16f), t2 = t * t;
    float           a  = (((p7 * t2 + p5) * t2 + p3) * t2 + p1) * t;
    if (ax < ay) a = 90.0f - a;
    if (x < 0.0f) a = 180.0f - a;
    return y < 0.0f ? 360.0f - a : a;
}
Did cartToPolar(Call& c) {
    const Mat x = matIn(c, 0, "x", "cartToPolar"), y = matIn(c, 1, "y", "cartToPolar");
    if (x.kind != y.kind || x.count() != y.count() || (x.kind != Number::F32 && x.kind != Number::F64)) assertion("Src1.type() == Src2.type() && (depth == CV_32F || depth == CV_64F)", "cartToPolar");
    const float turn = c.yes(4, "angleInDegrees", false) ? 1.0f : 0.017453292519943295f;
    Mat          r = newMat(c.m, x.h, x.w, x.c, x.kind), a = newMat(c.m, x.h, x.w, x.c, x.kind);
    withKind(x.kind, [&](auto z) {
        using T = decltype(z);
        for (size_t k = 0; k < x.count(); ++k) {
            const T u = x.at<T>()[k], v = y.at<T>()[k];
            r.at<T>()[k] = static_cast<T>(std::sqrt(u * u + v * v)), a.at<T>()[k] = static_cast<T>(angleOf(static_cast<float>(v), static_cast<float>(u)) * turn);
        }
    });
    c.m.reckon(20.0 * static_cast<double>(x.count()));
    return c.give(tuple(c.m, {r.held, a.held}));
}

// ---- Its rows and channels --------------------------------------------------------------------------------------------------------------------------------------
Did split(Call& c) {
    const Mat          a = matIn(c, 0, "m", "split");
    std::vector<Value> all;
    const size_t       wide = static_cast<size_t>(sizeOf(a.kind)), e = static_cast<size_t>(a.c), n = static_cast<size_t>(a.h) * static_cast<size_t>(a.w);
    for (size_t k = 0; k < e; ++k) {
        Mat r = newMat(c.m, a.h, a.w, 1, a.kind);
        for (size_t i = 0; i < n; ++i) std::memcpy(r.at<char>() + i * wide, a.at<char>() + (i * e + k) * wide, wide);
        all.push_back(r.held);
    }
    c.m.reckon(0.5 * static_cast<double>(a.count()));
    return c.give(tuple(c.m, std::move(all)));
}
std::vector<Mat> several(Call& c, int i, const char* name, const char* where) {  // a list of pictures
    std::vector<Value> all;
    if (!c.get(i, name) || !c.m.iterate(*c.get(i, name), all) || all.empty()) assertion("mv && n > 0", where);
    std::vector<Mat> r;
    for (const Value& v : all) {
        Value one[1] = {v};
        Call  k      = c;
        k.pos = one, k.n = 1;
        r.push_back(matIn(k, 0, nullptr, where));
    }
    return r;
}
Did merge(Call& c) {
    const std::vector<Mat> all = several(c, 0, "mv", "merge");
    int                    e   = 0;
    for (const Mat& a : all) {
        if (a.h != all[0].h || a.w != all[0].w || a.kind != all[0].kind) assertion("mv[i].size == mv[0].size && mv[i].depth() == depth", "merge");
        e += a.c;
    }
    Mat          r    = newMat(c.m, all[0].h, all[0].w, e, all[0].kind);
    const size_t wide = static_cast<size_t>(sizeOf(r.kind)), n = static_cast<size_t>(r.h) * static_cast<size_t>(r.w);
    size_t       at   = 0;
    for (const Mat& a : all) {
        const size_t own = static_cast<size_t>(a.c) * wide;
        for (size_t i = 0; i < n; ++i) std::memcpy(r.at<char>() + i * static_cast<size_t>(e) * wide + at, a.at<char>() + i * own, own);
        at += own;
    }
    return give(c, r, 0.5 * static_cast<double>(r.count()), 1);
}
// The dot (x, y) of the new one is that at place(x, y) of the old one.
template <class F> Mat placed(Machine& m, const Mat& a, int h, int w, F&& place) {
    Mat          r    = newMat(m, h, w, a.c, a.kind);
    const size_t wide = static_cast<size_t>(sizeOf(a.kind)) * static_cast<size_t>(a.c);
    char*        to   = r.at<char>();
    const char*  from = a.at<char>();
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x, to += wide) {
            const std::pair<int, int> p = place(x, y);
            std::memcpy(to, from + (static_cast<size_t>(p.second) * static_cast<size_t>(a.w) + static_cast<size_t>(p.first)) * wide, wide);
        }
    return r;
}
Did flip(Call& c) {
    const Mat a = matIn(c, 0, "src", "flip");
    const int how = wholeIn(c, 1, "flipCode", 0);
    return give(c, placed(c.m, a, a.h, a.w, [&](int x, int y) { return std::pair<int, int>(how != 0 ? a.w - 1 - x : x, how <= 0 ? a.h - 1 - y : y); }), dotsOf(a), 2);
}
Did rotate(Call& c) {  // 0: a quarter with the clock, 1: half round, 2: a quarter against it
    const Mat a = matIn(c, 0, "src", "rotate");
    const int how = wholeIn(c, 1, "rotateCode", 0);
    return give(c, placed(c.m, a, how == 1 ? a.h : a.w, how == 1 ? a.w : a.h, [&](int x, int y) { return how == 1 ? std::pair<int, int>(a.w - 1 - x, a.h - 1 - y) : how == 0 ? std::pair<int, int>(y, a.h - 1 - x) : std::pair<int, int>(a.w - 1 - y, x); }), dotsOf(a), 2);
}
Did transpose(Call& c) {
    const Mat a = matIn(c, 0, "src", "transpose");
    return give(c, placed(c.m, a, a.w, a.h, [&](int x, int y) { return std::pair<int, int>(y, x); }), dotsOf(a), 1);
}
Did copyMakeBorder(Call& c) {
    const Mat a = matIn(c, 0, "src", "copyMakeBorder");
    const int top = wholeIn(c, 1, "top", 0), bottom = wholeIn(c, 2, "bottom", 0), left = wholeIn(c, 3, "left", 0), right = wholeIn(c, 4, "right", 0), how = wholeIn(c, 5, "borderType", Constant) & 15;
    if (top < 0 || bottom < 0 || left < 0 || right < 0) assertion("top >= 0 && bottom >= 0 && left >= 0 && right >= 0 && _src.dims() <= 2", "copyMakeBorder");
    const std::array<double, 4> with = scalarIn(c, 7, "value", {});
    Mat                         r    = newMat(c.m, a.h + top + bottom, a.w + left + right, a.c, a.kind);
    withKind(a.kind, [&](auto x) {
        using T = decltype(x);
        for (int y = 0; y < r.h; ++y)
            for (int i = 0; i < r.w; ++i) {
                const int v = beyond(y - top, a.h, how), u = beyond(i - left, a.w, how);
                T* const  to = r.at<T>(y) + static_cast<size_t>(i) * static_cast<size_t>(a.c);
                for (int e = 0; e < a.c; ++e) to[e] = u < 0 || v < 0 ? fit<T>(with[static_cast<size_t>(e % 4)]) : a.at<T>(v)[u * a.c + e];
            }
    });
    return give(c, r, dotsOf(r), 6);
}
template <bool Down> Did joinedUp(Call& c) {
    const char* const      fn  = Down ? "vconcat" : "hconcat";
    const std::vector<Mat> all = several(c, 0, "src", fn);
    int                    h = 0, w = 0;
    for (const Mat& a : all) {
        if (a.kind != all[0].kind || a.c != all[0].c || (Down ? a.w != all[0].w : a.h != all[0].h)) assertion(Down ? "src[i].dims <= 2 && src[i].cols == src[0].cols && src[i].type() == src[0].type()" : "src[i].dims <= 2 && src[i].rows == src[0].rows && src[i].type() == src[0].type()", fn);
        h = Down ? h + a.h : a.h, w = Down ? a.w : w + a.w;
    }
    Mat          r    = newMat(c.m, h, w, all[0].c, all[0].kind);
    const size_t wide = static_cast<size_t>(sizeOf(r.kind)) * static_cast<size_t>(r.c);
    int          at   = 0;
    for (const Mat& a : all) {
        for (int y = 0; y < a.h; ++y) std::memcpy(r.at<char>() + (static_cast<size_t>(Down ? at + y : y) * static_cast<size_t>(w) + static_cast<size_t>(Down ? 0 : at)) * wide, a.at<char>() + static_cast<size_t>(y) * static_cast<size_t>(a.w) * wide, static_cast<size_t>(a.w) * wide);
        at += Down ? a.h : a.w;
    }
    return give(c, r, 0.3 * static_cast<double>(r.count()), 1);
}

// ---- Numbers about it ----------------------------------------------------------------------------------------------------------------------------------------------
struct Sums {
    std::array<double, 4> sum{}, squares{};
    double                n = 0.0;
};
Sums sumsOf(const Mat& a, const Mat& mask) {
    Sums s;
    withKind(a.kind, [&](auto x) {
        using T         = decltype(x);
        const T*     p  = a.at<T>();
        const size_t e  = static_cast<size_t>(a.c), n = static_cast<size_t>(a.h) * static_cast<size_t>(a.w);
        for (size_t k = 0; k < n; ++k, p += e) {
            if (mask.h && !mask.at<U8>()[k]) continue;
            s.n += 1.0;
            for (size_t i = 0; i < std::min(e, size_t{4}); ++i) s.sum[i] += static_cast<double>(p[i]), s.squares[i] += static_cast<double>(p[i]) * static_cast<double>(p[i]);
        }
    });
    return s;
}
Did mean(Call& c) {
    const Mat  a = matIn(c, 0, "src", "mean");
    const Sums s = sumsOf(a, maskIn(c, 1, a, "mean"));
    c.m.reckon(static_cast<double>(a.count()));
    std::vector<Value> r;
    for (double v : s.sum) r.push_back(Value::of(s.n > 0.0 ? v * (1.0 / s.n) : 0.0));
    return c.give(tuple(c.m, std::move(r)));
}
Did meanStdDev(Call& c) {
    const Mat  a = matIn(c, 0, "src", "meanStdDev");
    const Sums s = sumsOf(a, maskIn(c, 3, a, "meanStdDev"));
    Mat        x = newMat(c.m, a.c, 1, 1, Number::F64), y = newMat(c.m, a.c, 1, 1, Number::F64);
    for (int k = 0; k < std::min(a.c, 4); ++k) {
        const double v = s.n > 0.0 ? s.sum[static_cast<size_t>(k)] / s.n : 0.0;
        x.at<double>()[k] = v, y.at<double>()[k] = std::sqrt(std::max(0.0, s.n > 0.0 ? s.squares[static_cast<size_t>(k)] / s.n - v * v : 0.0));
    }
    c.m.reckon(2.0 * static_cast<double>(a.count()));
    return c.give(tuple(c.m, {x.held, y.held}));
}
Did sumElems(Call& c) {
    const Mat  a = matIn(c, 0, "src", "sum");
    const Sums s = sumsOf(a, Mat());
    c.m.reckon(static_cast<double>(a.count()));
    std::vector<Value> r;
    for (double v : s.sum) r.push_back(Value::of(v));
    return c.give(tuple(c.m, std::move(r)));
}
Did countNonZero(Call& c) {
    const Mat a = matIn(c, 0, "src", "countNonZero");
    if (a.c != 1) assertion("cn == 1", "countNonZero");
    long long n = 0;
    withKind(a.kind, [&](auto x) {
        using T = decltype(x);
        for (size_t k = 0; k < a.count(); ++k) n += a.at<T>()[k] != T(0);
    });
    c.m.reckon(0.5 * static_cast<double>(a.count()));
    return c.give(Value::of(n));
}
Did minMaxLoc(Call& c) {
    const Mat a = matIn(c, 0, "src", "minMaxIdx");
    if (a.c != 1) assertion("(cn == 1 && (_mask.empty() || _mask.type() == CV_8U)) || (cn > 1 && _mask.empty() && !minIdx && !maxIdx)", "minMaxIdx");
    const Extremes e = extremes(a, maskIn(c, 1, a, "minMaxIdx"));
    const auto     at = [&](size_t k) { return tuple(c.m, {Value::of(e.any ? static_cast<long long>(k % static_cast<size_t>(a.w)) : -1ll), Value::of(e.any ? static_cast<long long>(k / static_cast<size_t>(a.w)) : -1ll)}); };
    c.m.reckon(static_cast<double>(a.count()));
    return c.give(tuple(c.m, {Value::of(e.least), Value::of(e.most), at(e.low), at(e.high)}));
}
Did equalizeHist(Call& c) {
    const Mat a = matIn(c, 0, "src", "equalizeHist");
    if (a.kind != Number::U8 || a.c != 1) assertion("_src.type() == CV_8UC1", "equalizeHist");
    std::array<int, 256> h{};
    for (size_t k = 0; k < a.count(); ++k) ++h[a.at<U8>()[k]];
    Mat                 r = newMat(c.m, a.h, a.w, 1, Number::U8);
    std::array<U8, 256> t{};
    size_t              i = 0;
    const int           all = static_cast<int>(a.count());
    while (i < 255 && h[i] == 0) ++i;
    if (h[i] == all) t.fill(static_cast<U8>(i));
    else {
        const float scale = 255.0f / static_cast<float>(all - h[i]);
        int         sum   = 0;
        for (++i; i < 256; ++i) sum += h[i], t[i] = fit<U8>(static_cast<float>(sum) * scale);
    }
    for (size_t k = 0; k < a.count(); ++k) r.at<U8>()[k] = t[a.at<U8>()[k]];
    return give(c, r, 2.0 * static_cast<double>(a.count()), 1);
}
std::vector<double> numbersIn(Call& c, int i, const char* name) {
    std::vector<Value>  all;
    std::vector<double> r;
    if (const Value* const v = c.get(i, name); v && !v->isNone() && c.m.iterate(*v, all))
        for (const Value& x : all) r.push_back(x.number() ? x.real() : 0.0);
    return r;
}
Did calcHist(Call& c) {  // of one channel or of two
    static constexpr char kFn[] = "calcHist";
    const std::vector<Mat>    all = several(c, 0, "images", kFn);
    const Mat&                a   = all[0];
    const std::vector<double> channels = numbersIn(c, 1, "channels"), sizes = numbersIn(c, 3, "histSize"), ranges = numbersIn(c, 4, "ranges");
    const Mat                 mask = maskIn(c, 2, a, kFn);
    if (channels.empty() || channels.size() > 2 || channels.size() != sizes.size() || (!ranges.empty() && ranges.size() != 2 * sizes.size())) fault("error: (-215:Assertion failed) rsz == dims*2 || (rsz == 0 && images.depth(0) == CV_8U)", kFn);
    const size_t dims = channels.size();
    int          bins[2] = {1, 1}, at[2] = {0, 0};
    double       low[2] = {0.0, 0.0}, high[2] = {256.0, 256.0};
    for (size_t k = 0; k < dims; ++k) {
        bins[k] = static_cast<int>(std::clamp(sizes[k], 1.0, 65536.0)), at[k] = static_cast<int>(channels[k]);
        if (at[k] < 0 || at[k] >= a.c) assertion("0 <= c && c < images[j].channels()", kFn);
        if (!ranges.empty()) low[k] = ranges[2 * k], high[k] = ranges[2 * k + 1];
    }
    Mat r = newMat(c.m, bins[0], dims == 2 ? bins[1] : 1, 1, Number::F32);
    withKind(a.kind, [&](auto x) {
        using T      = decltype(x);
        const T* p   = a.at<T>();
        for (size_t k = 0; k < static_cast<size_t>(a.h) * static_cast<size_t>(a.w); ++k, p += a.c) {
            if (mask.h && !mask.at<U8>()[k]) continue;
            int place = 0;
            for (size_t d = 0; d < dims && place >= 0; ++d) {
                const double v = static_cast<double>(p[at[d]]), i = std::floor((v - low[d]) * bins[d] / (high[d] - low[d]));
                place = v < low[d] || v >= high[d] || i < 0.0 || i >= bins[d] ? -1 : place * bins[d] + static_cast<int>(i);
            }
            if (place >= 0) r.at<float>()[place] += 1.0f;
        }
    });
    return give(c, r, 2.0 * static_cast<double>(a.count()));
}
Did compareHist(Call& c) {
    const Mat a = asKind(c.m, matIn(c, 0, "H1", "compareHist"), Number::F64), b = asKind(c.m, matIn(c, 1, "H2", "compareHist"), Number::F64);
    const int how = wholeIn(c, 2, "method", 0);
    if (a.count() != b.count()) assertion("H1.type() == H2.type() && H1.depth() == CV_32F", "compareHist");
    double       r = 0.0, s1 = 0.0, s2 = 0.0, s11 = 0.0, s12 = 0.0, s22 = 0.0;
    const double n = static_cast<double>(a.count());
    for (size_t k = 0; k < a.count(); ++k) {
        const double x = a.at<double>()[k], y = b.at<double>()[k];
        s1 += x, s2 += y, s11 += x * x, s12 += x * y, s22 += y * y;
        if (how == 1 && std::fabs(x) > DBL_EPSILON) r += (x - y) * (x - y) / x;
        else if (how == 4 && std::fabs(x + y) > DBL_EPSILON) r += (x - y) * (x - y) / (x + y);
        else if (how == 2) r += std::min(x, y);
        else if (how == 3) r += std::sqrt(x * y);
        else if (how == 5 && std::fabs(x) > DBL_EPSILON) r += x * std::log(x / (std::fabs(y) > DBL_EPSILON ? y : 1e-10));
    }
    if (how == 4) r *= 2.0;
    if (how == 0) {
        const double up = s12 - s1 * s2 / n, down = (s11 - s1 * s1 / n) * (s22 - s2 * s2 / n);
        r = std::fabs(down) > DBL_EPSILON ? up / std::sqrt(down) : 1.0;
    }
    if (how == 3) {
        const double both = s1 * s2;
        r = std::sqrt(std::max(1.0 - r * (std::fabs(both) > FLT_EPSILON ? 1.0 / std::sqrt(both) : 1.0), 0.0));
    }
    c.m.reckon(4.0 * n);
    return c.give(Value::of(r));
}
Did faultCall(Call& c) {  // fault(what, where): for Python's side
    const Value *const what = c.get(0, "what"), *const where = c.get(1, "where");
    fault(what && what->is(Sort::Str) ? static_cast<Str*>(what->o)->s : "", where && where->is(Sort::Str) ? static_cast<Str*>(where->o)->s.c_str() : nullptr);
}
Did greyOfFile(Call& c) {  // greyOfFile(image, png): as those who read .png files make it, and those who read others
    const Mat a = matIn(c, 0, "image", "imread");
    if (a.kind != Number::U8 || a.c < 3) return c.give(a.held);
    const bool png = c.yes(1, "png", false);
    return give(c, each<U8>(c.m, a, 1, [&](const U8* p, U8* q) { *q = static_cast<U8>(png ? (p[2] * 9797 + p[1] * 19234 + p[0] * 3737) >> 15 : (p[2] * 4899 + p[1] * 9617 + p[0] * 1868 + (1 << 13)) >> 14); }), dotsOf(a));
}
Did reduceRows(Call& c) {  // reduce(src, dim, rtype): 0 the sum, 1 the mean, 2 the largest, 3 the smallest of each column (dim 0) or row (dim 1)
    const Mat a = matIn(c, 0, "src", "reduce");
    const int dim = wholeIn(c, 1, "dim", 0), how = wholeIn(c, 2, "rtype", 0);
    Number      to = how >= 2 ? a.kind : a.kind;
    depthOf(wholeIn(c, 4, "dtype", -1), to);
    const Mat           x = asKind(c.m, a, Number::F64);
    Mat                 r = newMat(c.m, dim == 0 ? 1 : a.h, dim == 0 ? a.w : 1, a.c, to);
    std::vector<double> all(r.count(), how == 2 ? -DBL_MAX : how == 3 ? DBL_MAX : 0.0);
    for (int y = 0; y < a.h; ++y)
        for (int i = 0; i < a.w; ++i)
            for (int e = 0; e < a.c; ++e) {
                double&      t = all[static_cast<size_t>(dim == 0 ? i : y) * static_cast<size_t>(a.c) + static_cast<size_t>(e)];
                const double v = x.at<double>(y)[i * a.c + e];
                t = how == 2 ? std::max(t, v) : how == 3 ? std::min(t, v) : t + v;
            }
    withKind(to, [&](auto z) {
        using T = decltype(z);
        for (size_t k = 0; k < all.size(); ++k) r.at<T>()[k] = fit<T>(how == 1 ? all[k] / (dim == 0 ? a.h : a.w) : all[k]);
    });
    return give(c, r, static_cast<double>(a.count()), 3);
}
Did compare(Call& c) {  // CMP_EQ, GT, GE, LT, LE, NE
    const Mat a = matIn(c, 0, "src1", "compare");
    const Value* const v = c.get(1, "src2");
    const bool flat = v && !v->is(Sort::Array);
    const Mat  b = flat ? Mat() : matIn(c, 1, "src2", "compare");
    const int  how = wholeIn(c, 2, "cmpop", 0);
    if (!flat && (b.h != a.h || b.w != a.w || b.c != a.c || b.kind != a.kind)) assertion("_src1.sameSize(_src2) && _src1.type() == _src2.type()", "compare");
    const double s = flat ? scalarIn(c, 1, "src2", {})[0] : 0.0;
    Mat          r = newMat(c.m, a.h, a.w, a.c, Number::U8);
    withKind(a.kind, [&](auto x) {
        using T = decltype(x);
        for (size_t k = 0; k < a.count(); ++k) {
            const double p = static_cast<double>(a.at<T>()[k]), q = flat ? s : static_cast<double>(b.at<T>()[k]);
            r.at<U8>()[k] = (how == 0 ? p == q : how == 1 ? p > q : how == 2 ? p >= q : how == 3 ? p < q : how == 4 ? p <= q : p != q) ? 255 : 0;
        }
    });
    return give(c, r, static_cast<double>(a.count()), 3);
}

// ---- What moves -------------------------------------------------------------------------------------------------------------------------------------------------------
// mixtures(image, weights, variances, means, used, rate, threshold, shadows, ratio, tau, fresh, most, least, start): the mask. (Zivkovic's MOG2)
Did mixtures(Call& c) {  // for each dot up to five colours that it often has, with how often and how much they vary
    static constexpr char kFn[] = "apply";
    const Mat   a = matIn(c, 0, "image", kFn), image = asKind(c.m, a, Number::F32), weights = matIn(c, 1, "weights", kFn), vars = matIn(c, 2, "variances", kFn), means = matIn(c, 3, "means", kFn), used = matIn(c, 4, "used", kFn);
    const float rate = static_cast<float>(numberIn(c, 5, "rate", 0.002)), T = static_cast<float>(numberIn(c, 6, "threshold", 16.0)), ratio = static_cast<float>(numberIn(c, 8, "ratio", 0.9)), tau = static_cast<float>(numberIn(c, 9, "tau", 0.5));
    const float fresh = static_cast<float>(numberIn(c, 10, "fresh", 9.0)), most = static_cast<float>(numberIn(c, 11, "most", 75.0)), least = static_cast<float>(numberIn(c, 12, "least", 4.0)), start = static_cast<float>(numberIn(c, 13, "start", 15.0));
    const bool  shadows = c.yes(7, "shadows", true);
    const int   e = a.c, all = weights.c;
    if (a.empty() || e > 4 || vars.count() != weights.count() || weights.h != a.h || weights.w != a.w || static_cast<int>(means.count()) != a.h * a.w * all * e || used.count() != static_cast<size_t>(a.h) * static_cast<size_t>(a.w)) assertion("frame size and type do not change", kFn);
    const float prune = -rate * 0.05f, stay = 1.0f - rate;
    Mat         r     = newMat(c.m, a.h, a.w, 1, Number::U8);
    const float* p = image.at<float>();
    float *      w = weights.at<float>(), *v = vars.at<float>(), *mean = means.at<float>();
    for (size_t k = 0; k < r.count(); ++k, p += e, w += all, v += all, mean += all * e) {
        bool       back = false, found = false;
        int        n    = used.at<U8>()[k];
        float      total = 0.0f;
        const auto swap = [&](int i) {
            std::swap(w[i], w[i - 1]), std::swap(v[i], v[i - 1]);
            for (int o = 0; o < e; ++o) std::swap(mean[i * e + o], mean[(i - 1) * e + o]);
        };
        for (int i = 0; i < n; ++i) {
            float weight = stay * w[i] + prune;
            int   up     = 0;
            if (!found) {
                float d[4] = {}, d2 = 0.0f;
                for (int o = 0; o < e; ++o) d[o] = mean[i * e + o] - p[o], d2 += d[o] * d[o];
                if (total < ratio && d2 < T * v[i]) back = true;
                if (d2 < fresh * v[i]) {
                    found = true, weight += rate;
                    const float by = rate / weight;
                    for (int o = 0; o < e; ++o) mean[i * e + o] -= by * d[o];
                    v[i] = std::min(std::max(v[i] + by * (d2 - v[i]), least), most);
                    for (int j = i; j > 0 && !(weight < w[j - 1]); --j) swap(j), ++up;
                }
            }
            if (weight < -prune) weight = 0.0f, --n;
            w[i - up] = weight, total += weight;
        }
        const float by = std::fabs(total) > FLT_EPSILON ? 1.0f / total : 0.0f;
        for (int i = 0; i < n; ++i) w[i] *= by;
        if (!found && rate > 0.0f) {
            const int i = n == all ? all - 1 : n++;
            if (n == 1) w[i] = 1.0f;
            else {
                w[i] = rate;
                for (int j = 0; j < n - 1; ++j) w[j] *= stay;
            }
            for (int o = 0; o < e; ++o) mean[i * e + o] = p[o];
            v[i] = start;
            for (int j = n - 1; j > 0 && !(rate < w[j - 1]); --j) swap(j);
        }
        used.at<U8>()[k] = static_cast<U8>(n);
        bool  shade = false;
        float sum   = 0.0f;
        for (int i = 0; i < n && !back && shadows; ++i) {  // the same colour, but darker
            float up = 0.0f, down = 0.0f, d2 = 0.0f;
            for (int o = 0; o < e; ++o) up += p[o] * mean[i * e + o], down += mean[i * e + o] * mean[i * e + o];
            if (down == 0.0f) break;
            if (up <= down && up >= tau * down) {
                const float dark = up / down;
                for (int o = 0; o < e; ++o) d2 += (dark * mean[i * e + o] - p[o]) * (dark * mean[i * e + o] - p[o]);
                if (d2 < T * v[i] * dark * dark) {
                    shade = true;
                    break;
                }
            }
            sum += w[i];
            if (sum > ratio) break;
        }
        r.at<U8>()[k] = back ? 0 : shade ? 127 : 255;
    }
    return give(c, r, 40.0 * static_cast<double>(r.count()));
}

}  // namespace

Mat toGrey(Machine& m, const Mat& a, bool redFirst) {
    if (a.c < 3) return a;
    Mat r;
    withKind(a.kind, [&](auto x) {
        using T = decltype(x);
        if constexpr (sizeof(T) <= 4 && !std::is_same_v<T, std::int32_t>) r = greyOf<T>(m, a, redFirst ? 0 : 2);
    });
    return r;
}
int beyond(int p, int n, int border) {
    if (static_cast<unsigned>(p) < static_cast<unsigned>(n)) return p;
    if (border == Replicate) return p < 0 ? 0 : n - 1;
    if (border == Reflect || border == Reflect101) {
        if (n == 1) return 0;
        const int d = border == Reflect101;
        do p = p < 0 ? -p - 1 + d : n - 1 - (p - n) - d;
        while (static_cast<unsigned>(p) >= static_cast<unsigned>(n));
        return p;
    }
    if (border == Wrap) return ((p % n) + n) % n;
    return -1;
}

const std::vector<Function>& colourFunctions() {
    static const std::vector<Function> kAll = {
        {"cvtColor", cvtColor}, {"threshold", threshold}, {"inRange", inRange}, {"LUT", lut}, {"add", both<kAdds>}, {"subtract", both<kTakes>}, {"absdiff", both<kApart>}, {"multiply", both<kTimes>}, {"divide", both<kOver>},
        {"bitwise_and", both<kAnd>}, {"bitwise_or", both<kOr>}, {"bitwise_xor", both<kXor>}, {"bitwise_not", bitwiseNot}, {"min", both<kLeast>}, {"max", both<kMost>}, {"addWeighted", addWeighted}, {"convertScaleAbs", convertScaleAbs},
        {"norm", norm}, {"normalize", normalize}, {"magnitude", magnitude}, {"cartToPolar", cartToPolar}, {"split", split}, {"merge", merge}, {"flip", flip}, {"rotate", rotate}, {"transpose", transpose},
        {"copyMakeBorder", copyMakeBorder}, {"hconcat", joinedUp<false>}, {"vconcat", joinedUp<true>}, {"mean", mean}, {"meanStdDev", meanStdDev}, {"sumElems", sumElems}, {"countNonZero", countNonZero}, {"minMaxLoc", minMaxLoc},
        {"equalizeHist", equalizeHist}, {"calcHist", calcHist}, {"compareHist", compareHist}, {"reduce", reduceRows}, {"compare", compare}, {"mixtures", mixtures}, {"fault", faultCall}, {"greyOfFile", greyOfFile}};
    return kAll;
}

}  // namespace vision

const std::vector<Entry>& visionEntries() {
    static const std::vector<Entry> kAll = [] {
        std::vector<Entry> r;
        for (const auto* of : {&vision::colourFunctions(), &vision::filterFunctions(), &vision::shapeFunctions(), &vision::drawingFunctions()})
            for (const vision::Function& f : *of) r.push_back({f.name, f.fn, 0, 0});
        return r;
    }();
    return kAll;
}

}  // namespace ckt
