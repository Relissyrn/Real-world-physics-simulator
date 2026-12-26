// =============================================================================
//  circuit/vision_filters.cpp  -  OpenCV: stretching, turning, blurring, edges, shapes that grow and shrink
// =============================================================================
#include "vision.hpp"

#include <cfloat>
#include <cmath>
#include <cstring>
#include <utility>

namespace ckt {
namespace vision {
namespace {

constexpr double kTurn = 3.14159265358979323846;

double dotsOf(const Mat& a) { return static_cast<double>(a.h) * a.w; }
int    borderIn(Call& c, int i, int otherwise) { return wholeIn(c, i, "borderType", otherwise) & 15; }
bool   anchorIn(Call& c, int i, int w, int h, int& x, int& y) {  // false: its middle
    double u = -1.0, v = -1.0;
    pairIn(c, i, "anchor", u, v);
    x = u < 0.0 ? w / 2 : static_cast<int>(u), y = v < 0.0 ? h / 2 : static_cast<int>(v);
    return x < w && y < h;
}
void sizeIn(Call& c, int i, const char* name, int& w, int& h, const char* where) {
    double a = 0.0, b = 0.0;
    if (!pairIn(c, i, name, a, b)) assertion("ksize.width > 0 && ksize.height > 0", where);
    w = static_cast<int>(a), h = static_cast<int>(b);
}

// ---- Sums over rows, and then over columns ------------------------------------------------------------------------------------------------------
// The rows of the sums are given to put(y, row). With W = int the weights are whole numbers and nothing is lost.
template <class W, class Put>
void sweep(const Mat& a, const std::vector<W>& kx, int ax, const std::vector<W>& ky, int ay, int border, Put&& put) {
    const int    nx = static_cast<int>(kx.size()), ny = static_cast<int>(ky.size());
    const size_t e = static_cast<size_t>(a.c), row = a.row(), left = static_cast<size_t>(ax) * e, wide = row + static_cast<size_t>(nx - 1) * e;
    std::vector<int> place(static_cast<size_t>(a.w + nx - 1));
    for (int x = 0; x < a.w + nx - 1; ++x) place[static_cast<size_t>(x)] = beyond(x - ax, a.w, border);
    std::vector<W>              line(wide), sums(row);
    std::vector<std::vector<W>> kept(static_cast<size_t>(ny), std::vector<W>(row));
    const auto fill = [&](int y, std::vector<W>& to) {  // the sums along the row y of the picture
        const int from = beyond(y, a.h, border);
        std::fill(to.begin(), to.end(), W(0));
        if (from < 0) return;
        withKind(a.kind, [&](auto t) {
            using T    = decltype(t);
            const T* p = a.at<T>(from);
            for (size_t x = 0; x < row; ++x) line[left + x] = static_cast<W>(p[x]);
            for (int x = 0; x < a.w + nx - 1; ++x) {
                if (x == ax) x += a.w;
                if (x >= a.w + nx - 1) break;
                const int at = place[static_cast<size_t>(x)];
                for (size_t k = 0; k < e; ++k) line[static_cast<size_t>(x) * e + k] = at < 0 ? W(0) : static_cast<W>(p[static_cast<size_t>(at) * e + k]);
            }
        });
        for (int k = 0; k < nx; ++k) {
            const W by = kx[static_cast<size_t>(k)];
            if (by == W(0)) continue;
            const W* const p = line.data() + static_cast<size_t>(k) * e;
            for (size_t x = 0; x < row; ++x) to[x] += by * p[x];
        }
    };
    for (int j = 0; j < ny - 1; ++j) fill(j - ay, kept[static_cast<size_t>(j)]);
    for (int y = 0; y < a.h; ++y) {
        fill(y - ay + ny - 1, kept[static_cast<size_t>((y + ny - 1) % ny)]);
        std::fill(sums.begin(), sums.end(), W(0));
        for (int j = 0; j < ny; ++j) {
            const W by = ky[static_cast<size_t>(j)];
            if (by == W(0)) continue;
            const W* const p = kept[static_cast<size_t>((y + j) % ny)].data();
            for (size_t x = 0; x < row; ++x) sums[x] += by * p[x];
        }
        put(y, sums.data());
    }
}
template <class W, class T> void putRow(T* to, const W* from, size_t n, double more) {
    if constexpr (std::is_same_v<W, float>)
        for (size_t x = 0; x < n; ++x) to[x] = fit<T>(from[x] + static_cast<float>(more));
    else if constexpr (std::is_same_v<W, int>)
        for (size_t x = 0; x < n; ++x) to[x] = more == 0.0 ? fit<T>(from[x]) : fit<T>(from[x] + more);
    else
        for (size_t x = 0; x < n; ++x) to[x] = fit<T>(from[x] + more);
}
template <class W> Mat swept(Machine& m, const Mat& a, Number to, const std::vector<W>& kx, int ax, const std::vector<W>& ky, int ay, double more, int border) {
    Mat r = newMat(m, a.h, a.w, a.c, to);
    withKind(to, [&](auto t) {
        using T = decltype(t);
        sweep<W>(a, kx, ax, ky, ay, border, [&](int y, const W* row) { putRow<W, T>(r.at<T>(y), row, a.row(), more); });
    });
    return r;
}

// ---- The bell curve ----------------------------------------------------------------------------------------------------------------------------------
std::vector<double> bellWeights(int n, double sigma) {
    if (sigma <= 0.0) {
        if (n == 1) return {1.0};
        if (n == 3) return {0.25, 0.5, 0.25};
        if (n == 5) return {0.0625, 0.25, 0.375, 0.25, 0.0625};
        if (n == 7) return {0.03125, 0.109375, 0.21875, 0.28125, 0.21875, 0.109375, 0.03125};
        if (n == 9) return {4.0 / 256, 13.0 / 256, 30.0 / 256, 51.0 / 256, 60.0 / 256, 51.0 / 256, 30.0 / 256, 13.0 / 256, 4.0 / 256};
    }
    const double        s = sigma > 0.0 ? sigma : n * 0.15 + 0.35, scale = -0.125 / (s * s);
    std::vector<double> r(static_cast<size_t>(n));
    double              sum = 0.0;
    for (int i = 0; i < n; ++i) {
        const int x = 2 * i + 1 - n;
        sum += r[static_cast<size_t>(i)] = std::exp(static_cast<double>(x * x) * scale);
    }
    for (double& x : r) x *= 1.0 / sum;
    return r;
}
template <class W> std::vector<W> inFixedPoint(const std::vector<double>& k, int bits) {  // what rounding takes from one weight is given to the next
    const double   whole = static_cast<double>(1ll << bits);
    const size_t   n     = k.size(), half = n / 2;
    std::vector<W> r(n);
    double         left = 0.0, sum = 0.0;
    for (size_t i = 0; i < half; ++i) {
        const double v = k[i] * whole + left, w = std::nearbyint(v);
        left = v - w;
        r[i] = r[n - 1 - i] = static_cast<W>(w), sum += 2.0 * w;
    }
    r[half] = static_cast<W>(whole - sum);
    return r;
}
template <class W> std::vector<W> as(const std::vector<double>& k) {
    std::vector<W> r;
    for (double x : k) r.push_back(static_cast<W>(x));
    return r;
}

// ---- Stretching --------------------------------------------------------------------------------------------------------------------------------------------
enum { kNearest, kLinear, kCubic, kArea, kLanczos, kLinearExact, kNearestExact };
struct Along {  // which of the old dots a new one is made of
    int                taps = 2;
    std::vector<int>   at;
    std::vector<float> by;
};
void cubic(float x, float* k) {
    constexpr float A = -0.75f;
    k[0] = ((A * (x + 1) - 5 * A) * (x + 1) + 8 * A) * (x + 1) - 4 * A, k[1] = ((A + 2) * x - (A + 3)) * x * x + 1;
    k[2] = ((A + 2) * (1 - x) - (A + 3)) * (1 - x) * (1 - x) + 1, k[3] = 1.0f - k[0] - k[1] - k[2];
}
void lanczos(float x, float* k) {
    static constexpr double s45 = 0.70710678118654752440, kSigns[8][2] = {{1, 0}, {-s45, -s45}, {0, 1}, {s45, -s45}, {-1, 0}, {s45, s45}, {0, -1}, {-s45, s45}};
    float        sum = 0.0f;
    const double y0 = -(x + 3) * kTurn * 0.25, s0 = std::sin(y0), c0 = std::cos(y0);
    for (int i = 0; i < 8; ++i) {
        const float d = x + 3 - static_cast<float>(i);
        const double y = -d * kTurn * 0.25;
        k[i] = std::fabs(d) >= 1e-6f ? static_cast<float>((kSigns[i][0] * s0 + kSigns[i][1] * c0) / (y * y)) : 1e30f;
        sum += k[i];
    }
    for (int i = 0; i < 8; ++i) k[i] *= 1.0f / sum;
}
Along along(int from, int to, double scale, int how, bool edges) {  // edges: along rows OpenCV looks at them more closely than along columns
    Along r;
    r.taps = how == kCubic ? 4 : how == kLanczos ? 8 : 2;
    for (int d = 0; d < to; ++d) {
        float f;
        int   s;
        if (how == kArea) {
            s = static_cast<int>(std::floor(d * scale)), f = static_cast<float>((d + 1) - (s + 1) * (1.0 / scale));
            f = f <= 0 ? 0.0f : f - std::floor(f);
        } else {
            f = static_cast<float>((d + 0.5) * scale - 0.5), s = static_cast<int>(std::floor(f));
            f -= static_cast<float>(s);
        }
        if (edges && r.taps == 2) {
            if (s < 0) f = 0.0f, s = 0;
            if (s >= from - 1) f = 0.0f, s = from - 1;
        }
        float k[8] = {1.0f - f, f};
        if (how == kCubic) cubic(f, k);
        if (how == kLanczos) lanczos(f, k);
        for (int i = 0; i < r.taps; ++i) r.at.push_back(std::clamp(s - r.taps / 2 + 1 + i, 0, from - 1)), r.by.push_back(k[i]);
    }
    return r;
}
template <class T, class W, class K> void stretch(const Mat& a, Mat& r, const Along& x, const Along& y, int how) {
    const auto     n = static_cast<size_t>(x.taps), e = static_cast<size_t>(a.c), row = r.row();
    std::vector<K> bx, by;
    constexpr bool fixed = std::is_same_v<T, U8>;
    for (float f : x.by) bx.push_back(fixed ? static_cast<K>(fit<S16>(f * 2048.0f)) : static_cast<K>(f));
    for (float f : y.by) by.push_back(fixed ? static_cast<K>(fit<S16>(f * 2048.0f)) : static_cast<K>(f));
    std::vector<std::vector<W>> kept(n, std::vector<W>(row));
    std::vector<int>            which(n, -1);
    std::vector<const W*>       rows(n);
    for (int j = 0; j < r.h; ++j) {
        for (size_t t = 0; t < n; ++t) {  // the rows that are needed now; most of them were there before
            const int want = y.at[static_cast<size_t>(j) * n + t];
            size_t    slot = 0;
            while (slot < n && which[slot] != want) ++slot;
            if (slot == n) {
                for (slot = 0; slot < n; ++slot) {
                    bool wanted = false;
                    for (size_t o = 0; o < n; ++o) wanted = wanted || (which[slot] >= 0 && which[slot] == y.at[static_cast<size_t>(j) * n + o]);
                    if (!wanted) break;
                }
                const T* const p  = a.at<T>(want);
                W* const       to = kept[slot].data();
                for (size_t i = 0; i < static_cast<size_t>(r.w); ++i)
                    for (size_t k = 0; k < e; ++k) {
                        W v = 0;
                        for (size_t o = 0; o < n; ++o) v += static_cast<W>(p[static_cast<size_t>(x.at[i * n + o]) * e + k]) * bx[i * n + o];
                        to[i * e + k] = v;
                    }
                which[slot] = want;
            }
            rows[t] = kept[slot].data();
        }
        const K* const b  = &by[static_cast<size_t>(j) * n];
        T* const       to = r.at<T>(j);
        if constexpr (fixed) {
            if (n == 2)
                for (size_t i = 0; i < row; ++i) to[i] = static_cast<U8>((((b[0] * (rows[0][i] >> 4)) >> 16) + ((b[1] * (rows[1][i] >> 4)) >> 16) + 2) >> 2);
            else {
                constexpr float scale = 1.0f / (2048.0f * 2048.0f);
                const size_t    fast  = how == kCubic ? row / 8 * 8 : 0;  // (OpenCV works out eight at a time in floating point, and the rest in whole numbers)
                const float     f[4]  = {static_cast<float>(b[0]) * scale, static_cast<float>(b[1]) * scale, static_cast<float>(b[2]) * scale, static_cast<float>(b[3]) * scale};
                for (size_t i = 0; i < fast; ++i) to[i] = fit<U8>(static_cast<float>(rows[0][i]) * f[0] + (static_cast<float>(rows[1][i]) * f[1] + (static_cast<float>(rows[2][i]) * f[2] + static_cast<float>(rows[3][i]) * f[3])));
                for (size_t i = fast; i < row; ++i) {
                    int v = 1 << 21;
                    for (size_t o = 0; o < n; ++o) v += rows[o][i] * b[o];
                    to[i] = fit<U8>(v >> 22);
                }
            }
        } else
            for (size_t i = 0; i < row; ++i) {
                W v = 0;
                for (size_t o = 0; o < n; ++o) v += rows[o][i] * b[o];
                to[i] = fit<T>(v);
            }
    }
}
struct Share {
    int   to, from;
    float by;
};
std::vector<Share> shares(int from, int to, double scale) {  // how much of each old dot lies within a new one
    std::vector<Share> r;
    for (int d = 0; d < to; ++d) {
        const double f1 = d * scale, f2 = f1 + scale, cell = std::min(scale, from - f1);
        int          s2 = std::min(static_cast<int>(std::floor(f2)), from - 1), s1 = std::min(static_cast<int>(std::ceil(f1)), s2);
        if (s1 - f1 > 1e-3) r.push_back({d, s1 - 1, static_cast<float>((s1 - f1) / cell)});
        for (int s = s1; s < s2; ++s) r.push_back({d, s, static_cast<float>(1.0 / cell)});
        if (f2 - s2 > 1e-3) r.push_back({d, s2, static_cast<float>(std::min(std::min(f2 - s2, 1.0), cell) / cell)});
    }
    return r;
}
template <class T> void shrink(const Mat& a, Mat& r, double sx, double sy) {
    using W          = std::conditional_t<std::is_same_v<T, double>, double, float>;
    const size_t e   = static_cast<size_t>(a.c), row = r.row();
    const int    ix  = fit<int>(sx), iy = fit<int>(sy);
    if (std::fabs(sx - ix) < DBL_EPSILON && std::fabs(sy - iy) < DBL_EPSILON) {  // whole numbers of them
        const float by = 1.0f / static_cast<float>(ix * iy);
        for (int y = 0; y < r.h; ++y)
            for (int x = 0; x < r.w; ++x)
                for (size_t k = 0; k < e; ++k) {
                    std::conditional_t<std::is_integral_v<T>, int, W> sum = 0;
                    int                                               n   = 0;
                    for (int j = y * iy; j < std::min(a.h, (y + 1) * iy); ++j)
                        for (int i = x * ix; i < std::min(a.w, (x + 1) * ix); ++i) sum += a.at<T>(j)[static_cast<size_t>(i) * e + k], ++n;
                    T& to = r.at<T>(y)[static_cast<size_t>(x) * e + k];
                    if (n < ix * iy) to = fit<T>(static_cast<float>(sum) / static_cast<float>(std::max(n, 1)));
                    else if constexpr (std::is_integral_v<T>) to = ix == 2 && iy == 2 ? static_cast<T>((sum + 2) >> 2) : fit<T>(static_cast<float>(sum) * by);
                    else to = static_cast<T>(sum * static_cast<W>(by));
                }
        return;
    }
    const std::vector<Share> xs = shares(a.w, r.w, sx), ys = shares(a.h, r.h, sy);
    std::vector<W>           line(row), sum(row, W(0));
    int                      now = 0;
    const auto               put = [&](int y) {
        for (size_t i = 0; i < row; ++i) r.at<T>(y)[i] = fit<T>(sum[i]);
    };
    for (const Share& j : ys) {
        std::fill(line.begin(), line.end(), W(0));
        const T* const p = a.at<T>(j.from);
        for (const Share& i : xs)
            for (size_t k = 0; k < e; ++k) line[static_cast<size_t>(i.to) * e + k] += static_cast<W>(p[static_cast<size_t>(i.from) * e + k]) * static_cast<W>(i.by);
        if (j.to != now) {
            put(now), now = j.to;
            for (size_t i = 0; i < row; ++i) sum[i] = static_cast<W>(j.by) * line[i];
        } else
            for (size_t i = 0; i < row; ++i) sum[i] += static_cast<W>(j.by) * line[i];
    }
    put(now);
}
Mat resized(Machine& m, const Mat& a, int w, int h, double sx, double sy, int how) {
    if (w == a.w && h == a.h) return Mat(a);
    Mat r = newMat(m, h, w, a.c, a.kind);
    if (how == kNearest || how == kNearestExact) {
        const size_t        wide = static_cast<size_t>(sizeOf(a.kind)) * static_cast<size_t>(a.c);
        std::vector<size_t> at;
        const auto          place = [&](int i, int n, int to, double scale) {
            if (how == kNearest) return std::min(static_cast<int>(std::floor(i * scale)), n - 1);
            const long long step = ((static_cast<long long>(n) << 16) + to / 2) / to;
            return static_cast<int>(std::min<long long>((step * i + step / 2 - n % 2) >> 16, n - 1));
        };
        for (int x = 0; x < w; ++x) at.push_back(static_cast<size_t>(place(x, a.w, w, sx)) * wide);
        for (int y = 0; y < h; ++y) {
            const char* const from = a.at<char>() + static_cast<size_t>(place(y, a.h, h, sy)) * static_cast<size_t>(a.w) * wide;
            char*             to   = r.at<char>() + static_cast<size_t>(y) * static_cast<size_t>(w) * wide;
            for (size_t x : at) std::memcpy(to, from + x, wide), to += wide;
        }
        return r;
    }
    if (how == kLinearExact) how = kLinear;
    if (how == kLinear && std::fabs(sx - 2.0) < DBL_EPSILON && std::fabs(sy - 2.0) < DBL_EPSILON) how = kArea;
    withKind(a.kind, [&](auto t) {
        using T = decltype(t);
        if (how == kArea && sx >= 1.0 && sy >= 1.0) return shrink<T>(a, r, sx, sy);
        const Along x = along(a.w, w, sx, how, true), y = along(a.h, h, sy, how, false);
        if constexpr (std::is_same_v<T, U8>) stretch<U8, int, int>(a, r, x, y, how);
        else if constexpr (std::is_same_v<T, double>) stretch<double, double, float>(a, r, x, y, how);
        else stretch<T, float, float>(a, r, x, y, how);
    });
    return r;
}
Did resize(Call& c) {
    static constexpr char kFn[] = "resize";
    const Mat a = matIn(c, 0, "src", kFn);
    double    w = 0.0, h = 0.0, fx = numberIn(c, 3, "fx", 0.0), fy = numberIn(c, 4, "fy", 0.0);
    if (a.empty()) assertion("!ssize.empty()", kFn);
    const bool to = pairIn(c, 1, "dsize", w, h) && (w != 0.0 || h != 0.0);
    if (!to) {
        if (fx <= 0.0 || fy <= 0.0) assertion("inv_scale_x > 0", kFn);
        w = rounded(a.w * fx), h = rounded(a.h * fy);
    } else fx = std::floor(w) / a.w, fy = std::floor(h) / a.h;
    if (w < 1.0 || h < 1.0) assertion("!dsize.empty()", kFn);
    if (w * h > 1e8) fault("error: (-4:Insufficient memory) Failed to allocate " + std::to_string(static_cast<long long>(w * h * a.c)) + " bytes", "OutOfMemoryError");
    const int how = wholeIn(c, 5, "interpolation", kLinear) & 7;
    Mat       r   = resized(c.m, a, static_cast<int>(w), static_cast<int>(h), 1.0 / fx, 1.0 / fy, how);
    const double n = static_cast<double>(r.count());
    return give(c, std::move(r), how == kNearest ? 0.5 * n : how == kArea ? static_cast<double>(a.count()) : how == kCubic ? 8.0 * n : how == kLanczos ? 20.0 * n : 3.0 * n, 2);
}

// ---- Turning and bending -----------------------------------------------------------------------------------------------------------------------------------------
struct From {  // which place of the old picture a dot of the new one is taken from
    float x, y;
};
template <class Where> Mat bent(Call& c, const Mat& a, int w, int h, int how, int border, const std::array<double, 4>& with, const Mat* under, Where&& where) {
    Mat          r = newMat(c.m, h, w, a.c, a.kind);
    const size_t e = static_cast<size_t>(a.c);
    if (under && under->count() == r.count() && under->kind == r.kind) std::memcpy(r.at<char>(), under->at<char>(), r.count() * static_cast<size_t>(sizeOf(r.kind)));
    withKind(a.kind, [&](auto t) {
        using T = decltype(t);
        T outside[4];
        for (size_t k = 0; k < 4; ++k) outside[k] = fit<T>(with[k]);
        const auto dot = [&](int x, int y) -> const T* {  // null: nothing is there
            if (static_cast<unsigned>(x) < static_cast<unsigned>(a.w) && static_cast<unsigned>(y) < static_cast<unsigned>(a.h)) return a.at<T>(y) + static_cast<size_t>(x) * e;
            if (border == Constant || border == 5) return nullptr;
            return a.at<T>(beyond(y, a.h, border)) + static_cast<size_t>(beyond(x, a.w, border)) * e;
        };
        for (int y = 0; y < h; ++y) {
            T* to = r.at<T>(y);
            for (int x = 0; x < w; ++x, to += e) {
                const From f = where(x, y);
                if (!(std::fabs(f.x) < 1e8f && std::fabs(f.y) < 1e8f)) {
                    for (size_t k = 0; k < e; ++k) to[k] = outside[k % 4];
                    continue;
                }
                if (how == kNearest) {
                    const T* const p = dot(static_cast<int>(f.x), static_cast<int>(f.y));
                    if (!p && border == 5) continue;
                    for (size_t k = 0; k < e; ++k) to[k] = p ? p[k] : outside[k % 4];
                    continue;
                }
                const int   ix = static_cast<int>(std::floor(f.x)), iy = static_cast<int>(std::floor(f.y));
                const float u = f.x - static_cast<float>(ix), v = f.y - static_cast<float>(iy);
                if (how == kLinear) {
                    const T *const p00 = dot(ix, iy), *const p01 = dot(ix + 1, iy), *const p10 = dot(ix, iy + 1), *const p11 = dot(ix + 1, iy + 1);
                    if (border == 5 && (!p00 || !p01 || !p10 || !p11)) continue;
                    for (size_t k = 0; k < e; ++k) {
                        const double b00 = p00 ? p00[k] : outside[k % 4], b01 = p01 ? p01[k] : outside[k % 4], b10 = p10 ? p10[k] : outside[k % 4], b11 = p11 ? p11[k] : outside[k % 4];
                        const float  g0 = static_cast<float>(static_cast<double>(u) * (b01 - b00) + b00), g1 = static_cast<float>(static_cast<double>(u) * (b11 - b10) + b10);
                        to[k] = fit<T>(static_cast<float>(static_cast<double>(v) * static_cast<double>(g1 - g0) + static_cast<double>(g0)));
                    }
                    continue;
                }
                const int n = how == kCubic ? 4 : 8;  // the place is known to 1/32 of a dot
                float     kx[8], ky[8];
                const int px = rounded(f.x * 32.0f), py = rounded(f.y * 32.0f), jx = (px >> 5) - n / 2 + 1, jy = (py >> 5) - n / 2 + 1;
                (n == 4 ? cubic : lanczos)(static_cast<float>(px & 31) / 32.0f, kx), (n == 4 ? cubic : lanczos)(static_cast<float>(py & 31) / 32.0f, ky);
                for (size_t k = 0; k < e; ++k) {
                    float sum = 0.0f;
                    for (int j = 0; j < n; ++j) {
                        float line = 0.0f;
                        for (int i = 0; i < n; ++i) {
                            const T* const p = dot(jx + i, jy + j);
                            line += static_cast<float>(p ? p[k] : outside[k % 4]) * kx[i];
                        }
                        sum += line * ky[j];
                    }
                    to[k] = fit<T>(sum);
                }
            }
        }
    });
    return r;
}
std::vector<double> matrixIn(Call& c, int i, const char* name, int h, int w, const char* where) {
    const Mat a = asKind(c.m, matIn(c, i, name, where), Number::F64);
    if (static_cast<int>(a.count()) != h * w || a.h != h) assertion("(M0.type() == CV_32F || M0.type() == CV_64F) && M0.rows == " + std::to_string(h) + " && M0.cols == " + std::to_string(w), where);
    return std::vector<double>(a.at<double>(), a.at<double>() + a.count());
}
Mat ofNumbers(Machine& m, int h, int w, const std::vector<double>& all) {
    Mat r = newMat(m, h, w, 1, Number::F64);
    std::copy(all.begin(), all.end(), r.at<double>());
    return r;
}
std::vector<double> affineBack(std::vector<double> M) {
    double d = M[0] * M[4] - M[1] * M[3];
    d = d != 0.0 ? 1.0 / d : 0.0;
    const double a = M[4] * d, b = M[0] * d;
    M[0] = a, M[1] *= -d, M[3] *= -d, M[4] = b;
    const double x = -M[0] * M[2] - M[1] * M[5], y = -M[3] * M[2] - M[4] * M[5];
    return M[2] = x, M[5] = y, M;
}
bool solve(std::vector<std::vector<double>> a, std::vector<double>& x) {  // each row with its right side at the end
    const size_t n = a.size();
    for (size_t k = 0; k < n; ++k) {
        size_t best = k;
        for (size_t j = k + 1; j < n; ++j)
            if (std::fabs(a[j][k]) > std::fabs(a[best][k])) best = j;
        if (std::fabs(a[best][k]) < 1e-300) return false;
        std::swap(a[k], a[best]);
        for (size_t j = k + 1; j < n; ++j) {
            const double by = a[j][k] / a[k][k];
            for (size_t i = k; i <= n; ++i) a[j][i] -= by * a[k][i];
        }
    }
    x.assign(n, 0.0);
    for (size_t k = n; k-- > 0;) {
        double v = a[k][n];
        for (size_t i = k + 1; i < n; ++i) v -= a[k][i] * x[i];
        x[k] = v / a[k][k];
    }
    return true;
}
Did warpAffine(Call& c) {
    static constexpr char kFn[] = "warpAffine";
    const Mat           a = matIn(c, 0, "src", kFn);
    std::vector<double> M = matrixIn(c, 1, "M", 2, 3, kFn);
    double              w = a.w, h = a.h;
    pairIn(c, 2, "dsize", w, h);
    if (a.empty()) assertion("src.cols > 0 && src.rows > 0", kFn);
    if (w <= 0.0 || h <= 0.0) w = a.w, h = a.h;
    const int flags = wholeIn(c, 4, "flags", kLinear), how = (flags & 7) == kArea ? kLinear : flags & 7, border = wholeIn(c, 5, "borderMode", Constant);
    if (!(flags & 16)) M = affineBack(M);
    const Mat                   under = border == 5 && given(c, 3, "dst") ? matIn(c, 3, "dst", kFn) : Mat();
    const std::array<double, 4> with  = scalarIn(c, 6, "borderValue", {});
    std::array<float, 6>        f{};
    for (size_t k = 0; k < 6; ++k) f[k] = static_cast<float>(M[k]);
    Mat r;
    if (how == kLinear)
        r = bent(c, a, static_cast<int>(w), static_cast<int>(h), how, border, with, &under, [&](int x, int y) {
            const float mx = static_cast<float>(y) * f[1] + f[2], my = static_cast<float>(y) * f[4] + f[5];
            return From{static_cast<float>(static_cast<double>(f[0]) * x + static_cast<double>(mx)), static_cast<float>(static_cast<double>(f[3]) * x + static_cast<double>(my))};
        });
    else {  // here a place is a whole number of 1/1024
        const int more = how == kNearest ? 512 : 16;
        r = bent(c, a, static_cast<int>(w), static_cast<int>(h), how, border, with, &under, [&](int x, int y) {
            const int X = fit<int>((M[1] * y + M[2]) * 1024.0) + more + fit<int>(M[0] * x * 1024.0), Y = fit<int>((M[4] * y + M[5]) * 1024.0) + more + fit<int>(M[3] * x * 1024.0);
            return how == kNearest ? From{static_cast<float>(X >> 10), static_cast<float>(Y >> 10)} : From{static_cast<float>(X >> 5) / 32.0f, static_cast<float>(Y >> 5) / 32.0f};
        });
    }
    return give(c, r, (how == kNearest ? 2.0 : how == kLinear ? 10.0 : 40.0) * static_cast<double>(r.count()), 3);
}
std::vector<double> inverse3(const std::vector<double>& m) {
    const double d = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
    if (d == 0.0) return std::vector<double>(9, 0.0);
    const double b = 1.0 / d;
    return {(m[4] * m[8] - m[5] * m[7]) * b, (m[2] * m[7] - m[1] * m[8]) * b, (m[1] * m[5] - m[2] * m[4]) * b, (m[5] * m[6] - m[3] * m[8]) * b, (m[0] * m[8] - m[2] * m[6]) * b,
            (m[2] * m[3] - m[0] * m[5]) * b, (m[3] * m[7] - m[4] * m[6]) * b, (m[1] * m[6] - m[0] * m[7]) * b, (m[0] * m[4] - m[1] * m[3]) * b};
}
Did warpPerspective(Call& c) {
    static constexpr char kFn[] = "warpPerspective";
    const Mat           a = matIn(c, 0, "src", kFn);
    std::vector<double> M = matrixIn(c, 1, "M", 3, 3, kFn);
    double              w = a.w, h = a.h;
    pairIn(c, 2, "dsize", w, h);
    if (a.empty()) assertion("_src.total() > 0", kFn);
    if (w <= 0.0 || h <= 0.0) w = a.w, h = a.h;
    const int flags = wholeIn(c, 4, "flags", kLinear), how = (flags & 7) == kArea ? kLinear : flags & 7, border = wholeIn(c, 5, "borderMode", Constant);
    if (!(flags & 16)) M = inverse3(M);
    const Mat under = border == 5 && given(c, 3, "dst") ? matIn(c, 3, "dst", kFn) : Mat();
    const Mat r = bent(c, a, static_cast<int>(w), static_cast<int>(h), how, border, scalarIn(c, 6, "borderValue", {}), &under, [&](int x, int y) {
        const double W = M[6] * x + M[7] * y + M[8], by = W != 0.0 ? 1.0 / W : 0.0, X = (M[0] * x + M[1] * y + M[2]) * by, Y = (M[3] * x + M[4] * y + M[5]) * by;
        return how == kNearest ? From{static_cast<float>(fit<int>(X)), static_cast<float>(fit<int>(Y))} : From{static_cast<float>(X), static_cast<float>(Y)};
    });
    return give(c, r, (how == kNearest ? 4.0 : how == kLinear ? 14.0 : 45.0) * static_cast<double>(r.count()), 3);
}
Did remap(Call& c) {
    static constexpr char kFn[] = "remap";
    const Mat a = matIn(c, 0, "src", kFn);
    Mat       x = matIn(c, 1, "map1", kFn);
    const int how = wholeIn(c, 3, "interpolation", kLinear) & 7, border = wholeIn(c, 5, "borderMode", Constant);
    const Mat y   = given(c, 2, "map2") ? asKind(c.m, matIn(c, 2, "map2", kFn), Number::F32) : Mat();
    x = asKind(c.m, x, Number::F32);
    if (x.c == 2 ? y.h != 0 : x.c != 1 || y.count() != x.count()) assertion("((map1.type() == CV_32FC2 || map1.type() == CV_16SC2) && map2.empty()) || (map1.type() == CV_32FC1 && map2.type() == CV_32FC1)", kFn);
    const Mat r = bent(c, a, x.w, x.h, how == kArea ? kLinear : how, border, scalarIn(c, 6, "borderValue", {}), nullptr, [&](int i, int j) {
        const float* const p = x.at<float>(j) + static_cast<size_t>(i) * static_cast<size_t>(x.c);
        const From         f{p[0], x.c == 2 ? p[1] : y.at<float>(j)[i]};
        return how == kNearest ? From{static_cast<float>(rounded(f.x)), static_cast<float>(rounded(f.y))} : f;
    });
    return give(c, r, 12.0 * static_cast<double>(r.count()), 4);
}
Did getRotationMatrix2D(Call& c) {
    double x = 0.0, y = 0.0;
    pairIn(c, 0, "center", x, y);
    const double angle = numberIn(c, 1, "angle", 0.0) * kTurn / 180.0, scale = numberIn(c, 2, "scale", 1.0), a = std::cos(angle) * scale, b = std::sin(angle) * scale;
    return give(c, ofNumbers(c.m, 2, 3, {a, b, (1.0 - a) * x - b * y, -b, a, b * x + (1.0 - a) * y}), 100.0);
}
template <int N> Did fromPoints(Call& c) {  // getAffineTransform, getPerspectiveTransform
    const char* const           fn = N == 3 ? "getAffineTransform" : "getPerspectiveTransform";
    const std::vector<Dot>      p = dotsIn(c, 0, "src", fn), q = dotsIn(c, 1, "dst", fn);
    if (p.size() != N || q.size() != N) assertion("src.checkVector(2, CV_32F) == " + std::to_string(N) + " && dst.checkVector(2, CV_32F) == " + std::to_string(N), fn);
    std::vector<std::vector<double>> a;
    std::vector<double>              x;
    for (size_t k = 0; k < static_cast<size_t>(N); ++k) {
        if constexpr (N == 3) a.push_back({p[k].x, p[k].y, 1, 0, 0, 0, q[k].x}), a.push_back({0, 0, 0, p[k].x, p[k].y, 1, q[k].y});
        else a.push_back({p[k].x, p[k].y, 1, 0, 0, 0, -p[k].x * q[k].x, -p[k].y * q[k].x, q[k].x}), a.push_back({0, 0, 0, p[k].x, p[k].y, 1, -p[k].x * q[k].y, -p[k].y * q[k].y, q[k].y});
    }
    if (!solve(a, x)) x.assign(N == 3 ? 6 : 8, 0.0);
    if constexpr (N == 4) x.push_back(1.0);
    return give(c, ofNumbers(c.m, N == 3 ? 2 : 3, 3, x), 500.0);
}
Did invertAffineTransform(Call& c) {
    const Mat a = matIn(c, 0, "M", "invertAffineTransform");
    return give(c, asKind(c.m, ofNumbers(c.m, 2, 3, affineBack(matrixIn(c, 0, "M", 2, 3, "invertAffineTransform"))), a.kind), 50.0);
}
Did perspectiveTransform(Call& c) {
    const Mat                 a = matIn(c, 0, "src", "perspectiveTransform"), x = asKind(c.m, a, Number::F64);
    const std::vector<double> M = matrixIn(c, 1, "m", 3, 3, "perspectiveTransform");
    if (a.c != 2 || (a.kind != Number::F32 && a.kind != Number::F64)) assertion("scn + 1 == m.cols && (depth == CV_32F || depth == CV_64F)", "perspectiveTransform");
    Mat r = newMat(c.m, a.h, a.w, 2, Number::F64);
    for (size_t k = 0; k < x.count(); k += 2) {
        const double u = x.at<double>()[k], v = x.at<double>()[k + 1], w = M[6] * u + M[7] * v + M[8], by = std::fabs(w) > DBL_EPSILON ? 1.0 / w : 0.0;
        r.at<double>()[k] = (M[0] * u + M[1] * v + M[2]) * by, r.at<double>()[k + 1] = (M[3] * u + M[4] * v + M[5]) * by;
    }
    return give(c, asKind(c.m, r, a.kind), 10.0 * static_cast<double>(x.count()), 2);
}
Did transform(Call& c) {  // each dot times a matrix
    const Mat a = matIn(c, 0, "src", "transform"), x = asKind(c.m, a, Number::F64), M = asKind(c.m, matIn(c, 1, "m", "transform"), Number::F64);
    if (M.w != a.c && M.w != a.c + 1) assertion("scn == m.cols || scn + 1 == m.cols", "transform");
    Mat r = newMat(c.m, a.h, a.w, M.h, Number::F64);
    for (size_t k = 0; k < static_cast<size_t>(a.h) * static_cast<size_t>(a.w); ++k)
        for (int j = 0; j < M.h; ++j) {
            double v = M.w > a.c ? M.at<double>(j)[a.c] : 0.0;
            for (int i = 0; i < a.c; ++i) v += M.at<double>(j)[i] * x.at<double>()[k * static_cast<size_t>(a.c) + static_cast<size_t>(i)];
            r.at<double>()[k * static_cast<size_t>(M.h) + static_cast<size_t>(j)] = v;
        }
    return give(c, asKind(c.m, r, a.kind), 3.0 * static_cast<double>(x.count()), 2);
}

// ---- Blurring ---------------------------------------------------------------------------------------------------------------------------------------------------------
Mat boxed(Machine& m, const Mat& a, Number to, int kw, int kh, int ax, int ay, bool even, int border) {
    Mat              r = newMat(m, a.h, a.w, a.c, to);
    const size_t     e = static_cast<size_t>(a.c), row = a.row();
    const int        area = kw * kh;
    std::vector<int> place(static_cast<size_t>(a.w + kw));
    for (int x = 0; x < a.w + kw; ++x) place[static_cast<size_t>(x)] = beyond(x - ax, a.w, border);
    withKind(a.kind, [&](auto t) {
        using T = decltype(t);
        using W = std::conditional_t<std::is_integral_v<T> && sizeof(T) <= 2, int, double>;
        std::vector<std::vector<W>> kept(static_cast<size_t>(kh), std::vector<W>(row));
        std::vector<W>              sum(row, W(0));
        const auto                  fill = [&](int y, std::vector<W>& to2) {
            const int from = beyond(y, a.h, border);
            if (from < 0) return std::fill(to2.begin(), to2.end(), W(0));
            const T* const p = a.at<T>(from);
            for (size_t k = 0; k < e; ++k) {
                const auto at = [&](int x) { return place[static_cast<size_t>(x)] < 0 ? W(0) : static_cast<W>(p[static_cast<size_t>(place[static_cast<size_t>(x)]) * e + k]); };
                W          s  = 0;
                for (int x = 0; x < kw; ++x) s += at(x);
                for (int x = 0; x < a.w; ++x) {
                    to2[static_cast<size_t>(x) * e + k] = s;
                    s += at(x + kw) - at(x);
                }
            }
        };
        for (int j = 0; j < kh - 1; ++j) {
            fill(j - ay, kept[static_cast<size_t>(j)]);
            for (size_t x = 0; x < row; ++x) sum[x] += kept[static_cast<size_t>(j)][x];
        }
        // Bytes are divided in whole numbers as long as their sum has 16 bits.
        const bool     fixed = even && a.kind == Number::U8 && to == Number::U8 && area <= 256;
        const double   part  = static_cast<double>(1 << 23) / area;
        unsigned       by    = static_cast<unsigned>(part), more = static_cast<unsigned>(area / 2);
        if (part - by < 0.5) ++more;
        else ++by;
        const double scale = 1.0 / area;
        withKind(to, [&](auto u) {
            using R = decltype(u);
            for (int y = 0; y < a.h; ++y) {
                std::vector<W>& last = kept[static_cast<size_t>((y + kh - 1) % kh)];
                fill(y - ay + kh - 1, last);
                R* const q = r.at<R>(y);
                for (size_t x = 0; x < row; ++x) sum[x] += last[x];
                if (fixed && area > 1)
                    for (size_t x = 0; x < row; ++x) q[x] = static_cast<R>(((static_cast<unsigned>(sum[x]) + more) * by) >> 23);
                else if (!even || area == 1)
                    for (size_t x = 0; x < row; ++x) q[x] = fit<R>(sum[x]);
                else if constexpr (std::is_same_v<W, int>)
                    for (size_t x = 0; x < row; ++x) q[x] = fit<R>(static_cast<float>(sum[x]) * static_cast<float>(scale));
                else
                    for (size_t x = 0; x < row; ++x) q[x] = fit<R>(sum[x] * scale);
                const std::vector<W>& first = kept[static_cast<size_t>(y % kh)];
                for (size_t x = 0; x < row; ++x) sum[x] -= first[x];
            }
        });
    });
    return r;
}
template <bool Plain> Did box(Call& c) {  // blur, boxFilter
    const char* const fn = Plain ? "blur" : "boxFilter";
    const Mat         a  = matIn(c, 0, "src", fn);
    Number              to = a.kind;
    if (!Plain) depthOf(wholeIn(c, 1, "ddepth", -1), to);
    int w = 0, h = 0, x = 0, y = 0;
    sizeIn(c, Plain ? 1 : 2, "ksize", w, h, fn);
    if (w <= 0 || h <= 0 || a.empty()) assertion("ksize.width > 0 && ksize.height > 0", fn);
    if (!anchorIn(c, Plain ? 3 : 4, w, h, x, y)) assertion("anchor.inside(Rect(0, 0, ksize.width, ksize.height))", "normalizeAnchor");
    return give(c, boxed(c.m, a, to, w, h, x, y, Plain || c.yes(5, "normalize", true), borderIn(c, Plain ? 4 : 6, Reflect101)), 2.0 * static_cast<double>(a.count()), Plain ? 2 : 3);
}
Did gaussianBlur(Call& c) {
    static constexpr char kFn[] = "GaussianBlur";
    const Mat a = matIn(c, 0, "src", kFn);
    int       w = 0, h = 0;
    sizeIn(c, 1, "ksize", w, h, kFn);
    double sx = numberIn(c, 2, "sigmaX", 0.0), sy = numberIn(c, 4, "sigmaY", 0.0);
    if (sy <= 0.0) sy = sx;
    const double wide = a.kind == Number::U8 ? 3.0 : 4.0;
    if (w <= 0 && sx > 0.0) w = rounded(sx * wide * 2.0 + 1.0) | 1;
    if (h <= 0 && sy > 0.0) h = rounded(sy * wide * 2.0 + 1.0) | 1;
    if (w <= 0 || h <= 0 || w % 2 == 0 || h % 2 == 0) assertion("ksize.width > 0 && ksize.width % 2 == 1 && ksize.height > 0 && ksize.height % 2 == 1", "createGaussianKernels");
    if (a.empty()) assertion("!_src.empty()", kFn);
    return give(c, bell(c.m, a, w, h, std::max(sx, 0.0), std::max(sy, 0.0), borderIn(c, 5, Reflect101)), 0.15 * (w + h + 2) * static_cast<double>(a.count()), 3);
}
Did getGaussianKernel(Call& c) {
    const int n = wholeIn(c, 0, "ksize", 1);
    if (n <= 0) assertion("n > 0", "getGaussianKernelBitExact");
    Number k = Number::F64;
    depthOf(wholeIn(c, 2, "ktype", 6), k);
    return give(c, asKind(c.m, ofNumbers(c.m, n, 1, bellWeights(n, numberIn(c, 1, "sigma", 0.0))), k), 20.0 * n);
}
inline void order(__m128i& a, __m128i& b) {
    const __m128i t = a;
    a = _mm_min_epu8(a, b), b = _mm_max_epu8(t, b);
}
// The pairs that have to be put in order for the middle one of n numbers to come to its place: Batcher's way of sorting,
// without what does not matter for that one.
std::vector<std::pair<size_t, size_t>> halfSorted(size_t n) {
    std::vector<std::pair<size_t, size_t>> all, needed;
    for (size_t p = 1; p < n; p *= 2)
        for (size_t k = p; k >= 1; k /= 2)
            for (size_t j = k % p; j + k < n; j += 2 * k)
                for (size_t i = j; i < j + k && i + k < n; ++i)
                    if (i / (2 * p) == (i + k) / (2 * p)) all.push_back({i, i + k});
    std::vector<bool> matters(n, false);
    matters[n / 2] = true;
    for (size_t q = all.size(); q-- > 0;) {
        const auto [a, b] = all[q];
        if (!matters[a] && !matters[b]) continue;
        matters[a] = matters[b] = true, needed.push_back(all[q]);
    }
    std::reverse(needed.begin(), needed.end());
    return needed;
}
Did medianBlur(Call& c) {
    static constexpr char kFn[] = "medianBlur";
    const Mat a = matIn(c, 0, "src", kFn);
    const int n = wholeIn(c, 1, "ksize", 3), half = n / 2;
    if (n % 2 != 1 || a.empty()) assertion("(ksize % 2 == 1) && (_src0.dims() <= 2 )", kFn);
    if (a.kind != Number::U8 && (n > 5 || a.kind == Number::I32 || a.kind == Number::F64 || a.kind == Number::I8)) assertion("(ksize == 3 || ksize == 5) || depth == CV_8U", kFn);
    const size_t e = static_cast<size_t>(a.c), wide = static_cast<size_t>(a.w + 2 * half) * e;
    Mat          r = newMat(c.m, a.h, a.w, a.c, a.kind);
    if (a.kind == Number::U8 && n == 1) return give(c, a, 0.0, 2);
    if (a.kind == Number::U8) {
        // The picture with its rim repeated around it.
        std::vector<U8> all(wide * static_cast<size_t>(a.h + 2 * half));
        for (int y = 0; y < a.h + 2 * half; ++y) {
            const U8* const p = a.at<U8>(std::clamp(y - half, 0, a.h - 1));
            U8* const       q = &all[static_cast<size_t>(y) * wide];
            std::memcpy(q + static_cast<size_t>(half) * e, p, a.row());
            for (int x = 0; x < half; ++x) std::memcpy(q + static_cast<size_t>(x) * e, p, e), std::memcpy(q + static_cast<size_t>(half + a.w + x) * e, p + static_cast<size_t>(a.w - 1) * e, e);
        }
        const std::vector<std::pair<size_t, size_t>> pairs = n == 5 ? halfSorted(25) : std::vector<std::pair<size_t, size_t>>{};
        for (int y = 0; y < a.h; ++y) {
            U8* const    to  = r.at<U8>(y);
            const size_t row = a.row();
            size_t       x   = 0;
            if (n == 5) {  // sixteen at a time, too; the last ones once more if they are fewer
                const U8* const p = &all[static_cast<size_t>(y) * wide];
                U8              last[16 * 25], out[16];
                for (; x < row; x += 16) {
                    const bool whole = x + 16 + 4 * e <= wide;
                    __m128i    v[25];
                    if (!whole)
                        for (size_t k = 0; k < 25; ++k)
                            for (size_t i = 0; i < 16; ++i) last[k * 16 + i] = p[k / 5 * wide + (x + i < row ? x + i : row - 1) + k % 5 * e];
                    for (size_t k = 0; k < 25; ++k) v[k] = _mm_loadu_si128(reinterpret_cast<const __m128i*>(whole ? p + k / 5 * wide + x + k % 5 * e : last + k * 16));
                    for (const auto& [i, j] : pairs) order(v[i], v[j]);
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(out), v[12]);
                    std::memcpy(to + x, out, std::min<size_t>(16, row - x));
                }
                continue;
            }
            if (n == 3) {
                const U8 *const p0 = &all[static_cast<size_t>(y) * wide], *const p1 = p0 + wide, *const p2 = p1 + wide;
                U8        last[16 * 9], out[16];
                for (; x < row; x += 16) {  // sixteen at a time, each of them sorted as far as it is needed
                    const bool whole = x + 16 + 2 * e <= wide;
                    __m128i    v[9];
                    if (!whole)
                        for (size_t k = 0; k < 9; ++k)
                            for (size_t i = 0; i < 16; ++i) last[k * 16 + i] = (k < 3 ? p0 : k < 6 ? p1 : p2)[(x + i < row ? x + i : row - 1) + k % 3 * e];
                    for (size_t k = 0; k < 9; ++k) v[k] = _mm_loadu_si128(reinterpret_cast<const __m128i*>(whole ? (k < 3 ? p0 : k < 6 ? p1 : p2) + x + k % 3 * e : last + k * 16));
                    order(v[1], v[2]), order(v[4], v[5]), order(v[7], v[8]), order(v[0], v[1]), order(v[3], v[4]), order(v[6], v[7]), order(v[1], v[2]), order(v[4], v[5]), order(v[7], v[8]);
                    order(v[0], v[3]), order(v[5], v[8]), order(v[4], v[7]), order(v[3], v[6]), order(v[1], v[4]), order(v[2], v[5]), order(v[4], v[7]), order(v[4], v[2]), order(v[6], v[4]), order(v[4], v[2]);
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(out), v[4]);
                    std::memcpy(to + x, out, std::min<size_t>(16, row - x));
                }
                continue;
            }
            for (size_t k = 0; k < e; ++k) {  // how often each number is there; most of it stays when the window goes on
                std::array<int, 256> often{};
                const int            want = n * n / 2;
                for (int j = 0; j < n; ++j)
                    for (int i = 0; i < n; ++i) ++often[all[static_cast<size_t>(y + j) * wide + static_cast<size_t>(i) * e + k]];
                int at = 0, below = 0;  // 'below' of them are less than 'at'
                for (int i = 0; i < a.w; ++i) {
                    while (below > want) below -= often[static_cast<size_t>(--at)];
                    while (below + often[static_cast<size_t>(at)] <= want) below += often[static_cast<size_t>(at++)];
                    to[static_cast<size_t>(i) * e + k] = static_cast<U8>(at);
                    if (i + 1 == a.w) break;
                    for (int j = 0; j < n; ++j) {
                        const U8* const p = &all[static_cast<size_t>(y + j) * wide + static_cast<size_t>(i) * e + k];
                        const U8        gone = p[0], come = p[static_cast<size_t>(n) * e];
                        --often[gone], ++often[come];
                        below += (come < at) - (gone < at);
                    }
                }
            }
        }
    } else
        withKind(a.kind, [&](auto t) {
            using T = decltype(t);
            std::vector<T> v(static_cast<size_t>(n * n));
            for (int y = 0; y < a.h; ++y)
                for (int x = 0; x < a.w; ++x)
                    for (int k = 0; k < a.c; ++k) {
                        size_t i = 0;
                        for (int j = -half; j <= half; ++j)
                            for (int o = -half; o <= half; ++o) v[i++] = a.at<T>(std::clamp(y + j, 0, a.h - 1))[std::clamp(x + o, 0, a.w - 1) * a.c + k];
                        std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end());
                        r.at<T>(y)[x * a.c + k] = v[v.size() / 2];
                    }
        });
    return give(c, r, (n == 3 ? 3.0 : n == 5 ? 12.0 : 30.0) * static_cast<double>(a.count()), 2);
}
Did bilateralFilter(Call& c) {
    static constexpr char kFn[] = "bilateralFilter";
    const Mat a  = matIn(c, 0, "src", kFn);
    int       d  = wholeIn(c, 1, "d", 0);
    double    sc = numberIn(c, 2, "sigmaColor", 1.0), ss = numberIn(c, 3, "sigmaSpace", 1.0);
    if ((a.kind != Number::U8 && a.kind != Number::F32) || (a.c != 1 && a.c != 3)) assertion("(src.type() == CV_8UC1 || src.type() == CV_8UC3) || (src.type() == CV_32FC1 || src.type() == CV_32FC3)", kFn);
    if (sc <= 0.0) sc = 1.0;
    if (ss <= 0.0) ss = 1.0;
    const int    radius = std::max(d <= 0 ? rounded(ss * 1.5) : d / 2, 1), border = borderIn(c, 5, Reflect101);
    const double kc = -0.5 / (sc * sc), ks = -0.5 / (ss * ss);
    struct Near {
        int   x, y;
        float by;
    };
    std::vector<Near> around;
    for (int y = -radius; y <= radius; ++y)
        for (int x = -radius; x <= radius; ++x) {
            const double r = std::sqrt(static_cast<double>(y) * y + static_cast<double>(x) * x);
            if (r <= radius) around.push_back({x, y, static_cast<float>(std::exp(r * r * ks))});
        }
    std::vector<float> like(static_cast<size_t>(256 * a.c));
    for (size_t k = 0; k < like.size(); ++k) like[k] = static_cast<float>(std::exp(static_cast<double>(k * k) * kc));
    Mat              r = newMat(c.m, a.h, a.w, a.c, a.kind);
    std::vector<int> px(static_cast<size_t>(a.w + 2 * radius)), py(static_cast<size_t>(a.h + 2 * radius));
    for (int x = 0; x < a.w + 2 * radius; ++x) px[static_cast<size_t>(x)] = beyond(x - radius, a.w, border == Constant ? Replicate : border);
    for (int y = 0; y < a.h + 2 * radius; ++y) py[static_cast<size_t>(y)] = beyond(y - radius, a.h, border == Constant ? Replicate : border);
    withKind(a.kind, [&](auto t) {
        using T = decltype(t);
        for (int y = 0; y < a.h; ++y)
            for (int x = 0; x < a.w; ++x) {
                const T* const p = a.at<T>(y) + x * a.c;
                float          sum[3] = {}, all = 0.0f;
                for (const Near& o : around) {
                    const T* const q = a.at<T>(py[static_cast<size_t>(y + o.y + radius)]) + px[static_cast<size_t>(x + o.x + radius)] * a.c;
                    float          far = 0.0f, by = o.by;
                    for (int k = 0; k < a.c; ++k) far += std::fabs(static_cast<float>(q[k]) - static_cast<float>(p[k]));
                    if constexpr (std::is_same_v<T, U8>) by *= like[static_cast<size_t>(far)];
                    else by *= static_cast<float>(std::exp(static_cast<double>(far) * static_cast<double>(far) * kc));
                    for (int k = 0; k < a.c; ++k) sum[k] += static_cast<float>(q[k]) * by;
                    all += by;
                }
                for (int k = 0; k < a.c; ++k) r.at<T>(y)[x * a.c + k] = a.c == 1 ? fit<T>(sum[k] / all) : fit<T>(sum[k] * (1.0f / all));
            }
    });
    return give(c, r, 2.0 * static_cast<double>(around.size()) * static_cast<double>(a.count()), 4);
}

// ---- Any weights at all ---------------------------------------------------------------------------------------------------------------------------------------------------
Mat weighed(Machine& m, const Mat& a, Number to, const Mat& kernel, int ax, int ay, double more, int border) {
    struct Weight {
        int   x, y;
        float by;
    };
    std::vector<Weight> all;
    const Mat           k = asKind(m, kernel, Number::F32);
    for (int y = 0; y < k.h; ++y)
        for (int x = 0; x < k.w; ++x)
            if (k.at<float>(y)[x] != 0.0f) all.push_back({x, y, k.at<float>(y)[x]});
    const size_t       e = static_cast<size_t>(a.c), row = a.row(), wide = row + static_cast<size_t>(k.w - 1) * e;
    std::vector<int>   place(static_cast<size_t>(a.w + k.w - 1));
    std::vector<float> rows(wide * static_cast<size_t>(k.h)), sums(row);
    Mat                r = newMat(m, a.h, a.w, a.c, to);
    for (int x = 0; x < a.w + k.w - 1; ++x) place[static_cast<size_t>(x)] = beyond(x - ax, a.w, border);
    withKind(a.kind, [&](auto t) {
        using T         = decltype(t);
        const auto fill = [&](int y) {  // a row of the picture and what lies beside it
            float* const   q    = &rows[static_cast<size_t>((y + ay) % k.h) * wide];
            const int      from = beyond(y, a.h, border);
            const T* const p    = from < 0 ? nullptr : a.at<T>(from);
            for (size_t x = 0; x < place.size(); ++x)
                for (size_t i = 0; i < e; ++i) q[x * e + i] = !p || place[x] < 0 ? 0.0f : static_cast<float>(p[static_cast<size_t>(place[x]) * e + i]);
        };
        for (int y = 0; y < k.h - 1; ++y) fill(y - ay);
        withKind(to, [&](auto u) {
            using R = decltype(u);
            for (int y = 0; y < a.h; ++y) {
                fill(y - ay + k.h - 1);
                std::fill(sums.begin(), sums.end(), static_cast<float>(more));
                for (const Weight& w : all) {
                    const float* const p = &rows[static_cast<size_t>((y + w.y) % k.h) * wide + static_cast<size_t>(w.x) * e];
                    for (size_t x = 0; x < row; ++x) sums[x] += w.by * p[x];
                }
                for (size_t x = 0; x < row; ++x) r.at<R>(y)[x] = fit<R>(sums[x]);
            }
        });
    });
    return r;
}
Did filter2D(Call& c) {
    static constexpr char kFn[] = "filter2D";
    const Mat a = matIn(c, 0, "src", kFn), k = matIn(c, 2, "kernel", kFn);
    Number      to = a.kind;
    depthOf(wholeIn(c, 1, "ddepth", -1), to);
    int x = 0, y = 0;
    if (a.empty() || k.empty() || k.c != 1) assertion("!_src.empty() && _kernel.channels() == 1", kFn);
    if (!anchorIn(c, 4, k.w, k.h, x, y)) assertion("anchor.inside(Rect(0, 0, ksize.width, ksize.height))", "normalizeAnchor");
    return give(c, weighed(c.m, a, to, k, x, y, numberIn(c, 5, "delta", 0.0), borderIn(c, 6, Reflect101)), 0.5 * static_cast<double>(k.count()) * static_cast<double>(a.count()), 3);
}
bool smooth(const std::vector<double>& k, std::vector<int>& to) {  // weights that are the same from both ends, add up to 1 and are whole numbers of 256ths
    double sum = 0.0;
    for (size_t i = 0; i < k.size(); ++i) {
        const double v = k[i] * 256.0;
        if (k[i] < 0.0 || k[i] != k[k.size() - 1 - i] || v != std::floor(v)) return false;
        sum += k[i], to.push_back(static_cast<int>(v));
    }
    return std::fabs(sum - 1.0) < 1e-6;
}
Did sepFilter2D(Call& c) {
    static constexpr char kFn[] = "sepFilter2D";
    const Mat a = matIn(c, 0, "src", kFn), kx = asKind(c.m, matIn(c, 2, "kernelX", kFn), Number::F64), ky = asKind(c.m, matIn(c, 3, "kernelY", kFn), Number::F64);
    Number      to = a.kind;
    depthOf(wholeIn(c, 1, "ddepth", -1), to);
    int x = 0, y = 0;
    if (!anchorIn(c, 5, static_cast<int>(kx.count()), static_cast<int>(ky.count()), x, y)) assertion("anchor.inside(Rect(0, 0, ksize.width, ksize.height))", "normalizeAnchor");
    const std::vector<double> wx(kx.at<double>(), kx.at<double>() + kx.count()), wy(ky.at<double>(), ky.at<double>() + ky.count());
    std::vector<int> ix, iy;
    if (a.kind == Number::U8 && to == Number::U8 && smooth(wx, ix) && smooth(wy, iy)) {  // then OpenCV has whole numbers
        const int more = rounded(numberIn(c, 6, "delta", 0.0) * 65536.0) + (1 << 15);
        Mat       r    = newMat(c.m, a.h, a.w, a.c, to);
        sweep<int>(a, ix, x, iy, y, borderIn(c, 7, Reflect101), [&](int j, const int* row) {
            for (size_t k = 0; k < a.row(); ++k) r.at<U8>(j)[k] = fit<U8>((row[k] + more) >> 16);
        });
        return give(c, r, 0.3 * static_cast<double>(wx.size() + wy.size()) * static_cast<double>(a.count()));
    }
    return give(c, swept<float>(c.m, a, to, as<float>(wx), x, as<float>(wy), y, numberIn(c, 6, "delta", 0.0), borderIn(c, 7, Reflect101)), 0.3 * static_cast<double>(wx.size() + wy.size()) * static_cast<double>(a.count()), 4);
}
std::vector<double> slopes(int order, int n) {  // Sobel's weights; order: how often the slope is taken
    if (n == 1) return {1.0};
    std::vector<double> k = {1.0};
    const auto          with = [&](double first, double second) {
        std::vector<double> r(k.size() + 1, 0.0);
        for (size_t i = 0; i < k.size(); ++i) r[i] += first * k[i], r[i + 1] += second * k[i];
        k = r;
    };
    for (int i = 0; i < n - order - 1; ++i) with(1.0, 1.0);
    for (int i = 0; i < order; ++i) with(-1.0, 1.0);
    return k;
}
Number depthFor(Call& c, int i, const Mat& a) {
    Number to = a.kind;
    depthOf(wholeIn(c, i, "ddepth", -1), to);
    if (sizeOf(to) < sizeOf(a.kind) && !isReal(to)) assertion("ddepth >= sdepth", "getLinearFilter");
    return to;
}
Did sobelCall(Call& c) {
    static constexpr char kFn[] = "Sobel";
    const Mat a  = matIn(c, 0, "src", kFn);
    const int dx = wholeIn(c, 2, "dx", 0), dy = wholeIn(c, 3, "dy", 0), n = wholeIn(c, 5, "ksize", 3);
    if (n != -1 && (n < 1 || n > 31 || n % 2 == 0)) fault("error: (-211:One of the arguments' values is out of range) The kernel size must be odd and not larger than 31", "getSobelKernels");
    if (dx < 0 || dy < 0 || dx + dy < 1 || (n > 1 && (dx >= n || dy >= n))) assertion("dx >= 0 && dy >= 0 && dx+dy > 0", "getSobelKernels");
    return give(c, sobel(c.m, a, dx, dy, n, depthFor(c, 1, a), numberIn(c, 6, "scale", 1.0), numberIn(c, 7, "delta", 0.0), borderIn(c, 8, Reflect101)), 0.5 * std::max(3, n) * static_cast<double>(a.count()), 4);
}
Did scharr(Call& c) {
    const Mat a = matIn(c, 0, "src", "Scharr");
    const int dx = wholeIn(c, 2, "dx", 0), dy = wholeIn(c, 3, "dy", 0);
    if (dx < 0 || dy < 0 || dx + dy != 1) assertion("dx >= 0 && dy >= 0 && dx+dy == 1", "getScharrKernels");
    return give(c, sobel(c.m, a, dx, dy, -1, depthFor(c, 1, a), numberIn(c, 5, "scale", 1.0), numberIn(c, 6, "delta", 0.0), borderIn(c, 7, Reflect101)), 1.5 * static_cast<double>(a.count()), 4);
}
Did laplacian(Call& c) {
    static constexpr char kFn[] = "Laplacian";
    const Mat    a = matIn(c, 0, "src", kFn);
    const int    n = wholeIn(c, 3, "ksize", 1), border = borderIn(c, 6, Reflect101);
    const double scale = numberIn(c, 4, "scale", 1.0), more = numberIn(c, 5, "delta", 0.0);
    const Number   to    = depthFor(c, 1, a);
    if (n < 1 || n % 2 == 0 || n > 31) assertion("ksize % 2 == 1", kFn);
    if (n <= 3) {
        const double p = n == 1 ? 0.0 : 2.0 * scale, q = n == 1 ? scale : 0.0;
        const Mat    k = ofNumbers(c.m, 3, 3, {p, q, p, q, -4.0 * (p + q), q, p, q, p});
        return give(c, weighed(c.m, a, to, k, 1, 1, more, border), 2.5 * static_cast<double>(a.count()), 2);
    }
    const Mat x = sobel(c.m, a, 2, 0, n, Number::F64, 1.0, 0.0, border), y = sobel(c.m, a, 0, 2, n, Number::F64, 1.0, 0.0, border);
    Mat       r = newMat(c.m, a.h, a.w, a.c, to);
    withKind(to, [&](auto t) {
        using T = decltype(t);
        for (size_t k = 0; k < r.count(); ++k) r.at<T>()[k] = fit<T>((x.at<double>()[k] + y.at<double>()[k]) * scale + more);
    });
    return give(c, r, 1.2 * n * static_cast<double>(a.count()), 2);
}
Did cannyCall(Call& c) {
    static constexpr char kFn[] = "Canny";
    const Mat a = matIn(c, 0, c.get(0, "dx") && !c.get(0, "image") ? "dx" : "image", kFn);
    if (const Value* const y = c.get(1, "dy"); y && y->is(Sort::Array) && arrayOf(*y).shape.size() > 1) {  // the slopes are known already
        const Mat b = matIn(c, 1, "dy", kFn);
        if (a.kind != Number::I16 || b.kind != Number::I16 || a.count() != b.count()) assertion("_dx.depth() == CV_16S && _dy.type() == _dx.type() && _dx.sameSize(_dy)", kFn);
        return give(c, canny(c.m, a, b, numberIn(c, 2, "threshold1", 0.0), numberIn(c, 3, "threshold2", 0.0), c.yes(5, "L2gradient", false)), 6.0 * static_cast<double>(a.count()));
    }
    double     low = numberIn(c, 1, "threshold1", 0.0), high = numberIn(c, 2, "threshold2", 0.0);
    const int  n = wholeIn(c, 4, "apertureSize", 3);
    const bool exact = c.yes(5, "L2gradient", false);
    if (a.kind != Number::U8 || a.empty()) assertion("_src.depth() == CV_8U", kFn);
    if (n % 2 == 0 || (n != -1 && (n < 3 || n > 7))) fault("error: (-206:Bad flag (parameter or structure field)) Aperture size should be odd between 3 and 7", kFn);
    if (n == 7) low /= 16.0, high /= 16.0;
    const double scale = n == 7 ? 1.0 / 16.0 : 1.0;
    const Mat    x = sobel(c.m, a, 1, 0, n, Number::I16, scale, 0.0, Replicate), y = sobel(c.m, a, 0, 1, n, Number::I16, scale, 0.0, Replicate);
    return give(c, canny(c.m, x, y, low, high, exact), 10.0 * static_cast<double>(a.count()));
}

// ---- Shapes that grow and shrink ------------------------------------------------------------------------------------------------------------------------------------------------
template <class T> inline T further(T a, T b, bool grow) { return grow ? std::max(a, b) : std::min(a, b); }
template <class T> void further(T* to, const T* with, size_t n, bool grow) {
    size_t x = 0;
    if constexpr (std::is_same_v<T, U8>)
        for (; x + 16 <= n; x += 16) {
            const __m128i a = _mm_loadu_si128(reinterpret_cast<const __m128i*>(to + x)), b = _mm_loadu_si128(reinterpret_cast<const __m128i*>(with + x));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(to + x), grow ? _mm_max_epu8(a, b) : _mm_min_epu8(a, b));
        }
    for (; x < n; ++x) to[x] = further(to[x], with[x], grow);
}
struct Shape2 {
    int                              w = 3, h = 3, x = 1, y = 1;  // how large it is, and where its anchor lies
    std::vector<std::pair<int, int>> on;
    bool full() const { return static_cast<int>(on.size()) == w * h; }
};
Mat grownOnce(Machine& m, const Mat& a, const Shape2& s, bool grow) {
    Mat          r = newMat(m, a.h, a.w, a.c, a.kind);
    const size_t e = static_cast<size_t>(a.c), row = a.row(), wide = row + static_cast<size_t>(s.w - 1) * e;
    withKind(a.kind, [&](auto t) {
        using T         = decltype(t);
        const T nothing = grow ? std::numeric_limits<T>::lowest() : std::numeric_limits<T>::max();  // what lies outside counts for nothing
        std::vector<T> all(wide * static_cast<size_t>(a.h + s.h - 1), nothing);
        for (int y = 0; y < a.h; ++y) std::memcpy(&all[static_cast<size_t>(y + s.y) * wide + static_cast<size_t>(s.x) * e], a.at<T>(y), row * sizeof(T));
        for (int y = 0; y < a.h; ++y) {
            T* const to = r.at<T>(y);
            std::fill(to, to + row, nothing);
            for (const std::pair<int, int>& p : s.on) further(to, &all[static_cast<size_t>(y + p.second) * wide + static_cast<size_t>(p.first) * e], row, grow);
        }
    });
    return r;
}
Mat grown(Machine& m, Mat a, const Shape2& s, bool grow, int times) {
    if (!s.full() || s.on.size() < 4) {
        for (int k = 0; k < times; ++k) a = grownOnce(m, a, s, grow);
        return a;
    }
    Shape2 across, down;  // a rectangle goes along the rows first, and then along the columns
    across.w = s.w, across.x = s.x, across.h = 1, across.y = 0, down.h = s.h, down.y = s.y, down.w = 1, down.x = 0;
    for (int x = 0; x < s.w; ++x) across.on.push_back({x, 0});
    for (int y = 0; y < s.h; ++y) down.on.push_back({0, y});
    for (int k = 0; k < times; ++k) a = grownOnce(m, grownOnce(m, a, across, grow), down, grow);
    return a;
}
Shape2 kernelIn(Call& c, int i, int anchor, const char* where) {
    Shape2 s;
    if (given(c, i, "kernel")) {
        const Mat k = asKind(c.m, matIn(c, i, "kernel", where), Number::F64);
        if (!k.empty()) {
            s.w = k.w, s.h = k.h;
            for (int y = 0; y < k.h; ++y)
                for (int x = 0; x < k.w; ++x)
                    if (k.at<double>(y)[x] != 0.0) s.on.push_back({x, y});
        }
    }
    if (s.on.empty() && s.w == 3 && s.h == 3)
        for (int k = 0; k < 9; ++k) s.on.push_back({k % 3, k / 3});
    if (!anchorIn(c, anchor, s.w, s.h, s.x, s.y)) assertion("anchor.inside(Rect(0, 0, ksize.width, ksize.height))", "normalizeAnchor");
    return s;
}
double effort(const Shape2& s, const Mat& a, int times) { return (s.full() ? 0.2 * (s.w + s.h) : 0.2 * static_cast<double>(s.on.size())) * times * static_cast<double>(a.count()); }
template <bool Grow> Did morph(Call& c) {  // erode, dilate
    const char* const fn = Grow ? "dilate" : "erode";
    const Mat         a  = matIn(c, 0, "src", fn);
    const Shape2      s  = kernelIn(c, 1, 3, fn);
    const int         n  = std::clamp(wholeIn(c, 4, "iterations", 1), 0, 1000);
    if (a.empty()) assertion("!_src.empty()", fn);
    return give(c, grown(c.m, a, s, Grow, n), effort(s, a, n), 2);
}
Did morphologyEx(Call& c) {
    static constexpr char kFn[] = "morphologyEx";
    const Mat    a  = matIn(c, 0, "src", kFn);
    const int    op = wholeIn(c, 1, "op", 0), n = std::clamp(wholeIn(c, 5, "iterations", 1), 0, 1000);
    const Shape2 s  = kernelIn(c, 2, 4, kFn);
    if (a.empty()) assertion("!_src.empty()", kFn);
    const auto less = [&](const Mat& x, const Mat& y) {
        Mat r = newMat(c.m, a.h, a.w, a.c, a.kind);
        withKind(a.kind, [&](auto t) {
            using T = decltype(t);
            for (size_t k = 0; k < r.count(); ++k) {
                if constexpr (std::is_integral_v<T>) r.at<T>()[k] = fit<T>(static_cast<double>(x.at<T>()[k]) - static_cast<double>(y.at<T>()[k]));
                else r.at<T>()[k] = x.at<T>()[k] - y.at<T>()[k];
            }
        });
        return r;
    };
    const auto both = [&](bool first) { return grown(c.m, grown(c.m, a, s, first, n), s, !first, n); };
    Mat        r;
    switch (op) {
        case 0: r = grown(c.m, a, s, false, n); break;
        case 1: r = grown(c.m, a, s, true, n); break;
        case 2: r = both(false); break;                                                       // open: what is thin goes
        case 3: r = both(true); break;                                                        // close: what is a small hole goes
        case 4: r = less(grown(c.m, a, s, true, n), grown(c.m, a, s, false, n)); break;       // the rim
        case 5: r = less(a, both(false)); break;
        case 6: r = less(both(true), a); break;
        default: fault("error: (-5:Bad argument) unknown morphological operation", kFn);
    }
    return give(c, r, 2.0 * effort(s, a, n), 3);
}
Did getStructuringElement(Call& c) {
    const int shape = wholeIn(c, 0, "shape", 0);
    int       w = 0, h = 0, x = 0, y = 0;
    sizeIn(c, 1, "ksize", w, h, "getStructuringElement");
    if (w <= 0 || h <= 0) assertion("ksize.width > 0 && ksize.height > 0", "getStructuringElement");
    if (shape < 0 || shape > 2) assertion("shape == MORPH_RECT || shape == MORPH_CROSS || shape == MORPH_ELLIPSE", "getStructuringElement");
    if (!anchorIn(c, 2, w, h, x, y)) assertion("anchor.inside(Rect(0, 0, ksize.width, ksize.height))", "normalizeAnchor");
    Mat          r  = newMat(c.m, h, w, 1, Number::U8);
    const int    ry = h / 2, rx = w / 2;
    const double by = ry ? 1.0 / (static_cast<double>(ry) * ry) : 0.0;
    for (int j = 0; j < h; ++j) {
        int from = 0, to = 0;
        if (shape == 0 || (shape == 1 && j == y) || (w == 1 && h == 1)) to = w;
        else if (shape == 1) from = x, to = x + 1;
        else if (const int dy = j - ry; std::abs(dy) <= ry) {
            const int dx = rounded(rx * std::sqrt((ry * ry - dy * dy) * by));
            from = std::max(rx - dx, 0), to = std::min(rx + dx + 1, w);
        }
        for (int i = from; i < to; ++i) r.at<U8>(j)[i] = 1;
    }
    return give(c, r, static_cast<double>(r.count()));
}
Did adaptiveThreshold(Call& c) {
    static constexpr char kFn[] = "adaptiveThreshold";
    const Mat    a = matIn(c, 0, "src", kFn);
    const double top = numberIn(c, 1, "maxValue", 255.0), less = numberIn(c, 5, "C", 0.0);
    const int    how = wholeIn(c, 2, "adaptiveMethod", 0), type = wholeIn(c, 3, "thresholdType", 0), n = wholeIn(c, 4, "blockSize", 3);
    if (a.kind != Number::U8 || a.c != 1) assertion("src.type() == CV_8UC1", kFn);
    if (n % 2 != 1 || n <= 1) assertion("blockSize % 2 == 1 && blockSize > 1", kFn);
    if (type != 0 && type != 1) fault("error: (-206:Bad flag (parameter or structure field)) Unknown/unsupported threshold type", kFn);
    const Mat mean = how == 0 ? boxed(c.m, a, Number::U8, n, n, n / 2, n / 2, true, Replicate) : asKind(c.m, bell(c.m, asKind(c.m, a, Number::F32), n, n, 0.0, 0.0, Replicate), Number::U8);
    const int by   = static_cast<int>(type == 0 ? std::ceil(less) : std::floor(less));
    const U8  on   = top < 0.0 ? U8(0) : fit<U8>(top);
    Mat       r    = newMat(c.m, a.h, a.w, 1, Number::U8);
    for (size_t k = 0; k < a.count(); ++k) {
        const int d = a.at<U8>()[k] - mean.at<U8>()[k];
        r.at<U8>()[k] = (type == 0 ? d > -by : d <= -by) ? on : U8(0);
    }
    return give(c, r, (how == 0 ? 3.0 : 0.4 * n) * static_cast<double>(a.count()), 6);
}

// ---- Half as large, twice as large; sums from the corner -----------------------------------------------------------------------------------------------------------------------------------
Did pyrDown(Call& c) {
    const Mat a = matIn(c, 0, "src", "pyrDown");
    double    w = (a.w + 1) / 2, h = (a.h + 1) / 2;
    pairIn(c, 2, "dstsize", w, h);
    if (a.empty() || std::abs(static_cast<int>(w) * 2 - a.w) > 2 || std::abs(static_cast<int>(h) * 2 - a.h) > 2) assertion("ssize.width > 0 && ssize.height > 0 && std::abs(dsize.width*2 - ssize.width) <= 2 && std::abs(dsize.height*2 - ssize.height) <= 2", "pyrDown");
    Mat                       r = newMat(c.m, static_cast<int>(h), static_cast<int>(w), a.c, a.kind);
    const std::vector<double> k = {1.0, 4.0, 6.0, 4.0, 1.0};
    withKind(a.kind, [&](auto t) {
        using T = decltype(t);
        sweep<double>(a, k, 2, k, 2, borderIn(c, 3, Reflect101), [&](int y, const double* row) {
            if (y % 2 || y / 2 >= r.h) return;
            for (int x = 0; x < r.w; ++x)
                for (int i = 0; i < a.c; ++i) {
                    const double v = row[std::min(2 * x, a.w - 1) * a.c + i];
                    r.at<T>(y / 2)[x * a.c + i] = std::is_integral_v<T> ? fit<T>(std::floor((v + 128.0) / 256.0)) : static_cast<T>(v / 256.0);
                }
        });
    });
    return give(c, r, 3.0 * static_cast<double>(a.count()), 1);
}
Did pyrUp(Call& c) {
    const Mat a = matIn(c, 0, "src", "pyrUp");
    double    w = a.w * 2, h = a.h * 2;
    pairIn(c, 2, "dstsize", w, h);
    if (a.empty() || std::abs(static_cast<int>(w) - a.w * 2) != static_cast<int>(w) % 2 || std::abs(static_cast<int>(h) - a.h * 2) != static_cast<int>(h) % 2) assertion("std::abs(dsize.width - ssize.width*2) == dsize.width % 2 && std::abs(dsize.height - ssize.height*2) == dsize.height % 2", "pyrUp");
    Mat        r  = newMat(c.m, static_cast<int>(h), static_cast<int>(w), a.c, a.kind);
    const auto at = [](int i, int n) { return i < 0 ? std::min(1, n - 1) : i >= n ? n - 1 : i; };
    withKind(a.kind, [&](auto t) {
        using T = decltype(t);
        for (int y = 0; y < r.h; ++y)
            for (int x = 0; x < r.w; ++x) {
                const int jy = std::min(y / 2, a.h - 1), jx = std::min(x / 2, a.w - 1);
                for (int k = 0; k < a.c; ++k) {
                    const auto across = [&](int j) {
                        const T* const p = a.at<T>(at(j, a.h));
                        const auto     v = [&](int i) { return static_cast<double>(p[at(i, a.w) * a.c + k]); };
                        return x % 2 ? 4.0 * (v(jx) + v(jx + 1)) : v(jx - 1) + 6.0 * v(jx) + v(jx + 1);
                    };
                    const double s = y % 2 ? 4.0 * (across(jy) + across(jy + 1)) : across(jy - 1) + 6.0 * across(jy) + across(jy + 1);
                    r.at<T>(y)[x * a.c + k] = std::is_integral_v<T> ? fit<T>(std::floor((s + 32.0) / 64.0)) : static_cast<T>(s / 64.0);
                }
            }
    });
    return give(c, r, 3.0 * static_cast<double>(r.count()), 1);
}
Did integral(Call& c) {
    const Mat a = matIn(c, 0, "src", "integral");
    Number      to = a.kind == Number::U8 ? Number::I32 : Number::F64;
    depthOf(wholeIn(c, 2, "sdepth", -1), to);
    Mat r = newMat(c.m, a.h + 1, a.w + 1, a.c, to);
    withKind(a.kind, [&](auto t) {
        using T = decltype(t);
        withKind(to, [&](auto u) {
            using R = decltype(u);
            if constexpr (sizeof(R) >= 4)
                for (int y = 0; y < a.h; ++y)
                    for (int k = 0; k < a.c; ++k) {
                        R sum = 0;
                        for (int x = 0; x < a.w; ++x) {
                            sum += static_cast<R>(a.at<T>(y)[x * a.c + k]);
                            r.at<R>(y + 1)[(x + 1) * a.c + k] = r.at<R>(y)[(x + 1) * a.c + k] + sum;
                        }
                    }
        });
    });
    return give(c, r, static_cast<double>(a.count()), 1);
}
Did distanceTransform(Call& c) {  // how far it is from each dot to the next one that is 0
    static constexpr char kFn[] = "distanceTransform";
    const Mat a    = matIn(c, 0, "src", kFn);
    int       type = wholeIn(c, 1, "distanceType", 2), size = wholeIn(c, 2, "maskSize", 3);
    if (a.kind != Number::U8 || a.c != 1) assertion("src.type() == CV_8UC1", kFn);
    if (type != 1 && type != 2 && type != 3) fault("error: (-5:Bad argument) Unknown distance type", kFn);
    if (type != 2) size = 3;
    Mat r = newMat(c.m, a.h, a.w, 1, Number::F32);
    if (size == 0) {  // exactly: along the columns, and then the lowest of the parabolas along each row
        const double        far = 1e12;
        std::vector<double> d(a.count());
        for (int x = 0; x < a.w; ++x) {
            double last = 1e6;
            for (int y = 0; y < a.h; ++y) last = a.at<U8>(y)[x] ? last + 1.0 : 0.0, d[static_cast<size_t>(y) * a.row() + static_cast<size_t>(x)] = last;
            last = 1e6;
            for (int y = a.h; y-- > 0;) {
                double& v = d[static_cast<size_t>(y) * a.row() + static_cast<size_t>(x)];
                last = a.at<U8>(y)[x] ? last + 1.0 : 0.0, v = std::min(v, last);
            }
        }
        std::vector<int>    v(static_cast<size_t>(a.w));
        std::vector<double> z(static_cast<size_t>(a.w) + 1);
        for (int y = 0; y < a.h; ++y) {
            const double* const g = &d[static_cast<size_t>(y) * a.row()];
            size_t              k = 0;
            v[0] = 0, z[0] = -far, z[1] = far;
            for (int q = 1; q < a.w; ++q) {
                const auto meet = [&](int p) { return (g[q] * g[q] + static_cast<double>(q) * q - g[p] * g[p] - static_cast<double>(p) * p) / (2.0 * (q - p)); };
                double     s    = meet(v[k]);
                while (k > 0 && s <= z[k]) s = meet(v[--k]);
                ++k, v[k] = q, z[k] = s, z[k + 1] = far;
            }
            k = 0;
            for (int q = 0; q < a.w; ++q) {
                while (z[k + 1] < q) ++k;
                r.at<float>(y)[q] = static_cast<float>(std::sqrt(static_cast<double>(q - v[k]) * (q - v[k]) + g[v[k]] * g[v[k]]));
            }
        }
    } else {  // by steps to the neighbours, there and back
        const float    s1 = type == 2 ? (size == 5 ? 1.0f : 0.955f) : 1.0f, s2 = type == 1 ? 2.0f : type == 3 ? 1.0f : size == 5 ? 1.4f : 1.3693f, s3 = 2.1969f;
        const auto     whole = [](float f) { return static_cast<unsigned>(rounded(f * 65536.0f)); };
        const unsigned near1 = whole(s1), near2 = whole(s2), near3 = whole(s3), most = 0x7FFFFFFFu >> 2;
        const int      wide = a.w + 4;
        std::vector<unsigned> t(static_cast<size_t>(wide) * static_cast<size_t>(a.h + 4), most);
        const auto     go = [&](int y, int x, int way) {
            unsigned& at = t[static_cast<size_t>(y + 2) * static_cast<size_t>(wide) + static_cast<size_t>(x + 2)];
            if (!a.at<U8>(y)[x]) return void(at = 0);
            const unsigned* const p = &at;
            unsigned              v = way > 0 ? most : at;
            const auto            by = [&](int dy, int dx, unsigned cost) { v = std::min(v, p[(dy * wide + dx) * -way] + cost); };
            by(0, 1, near1), by(1, 0, near1), by(1, 1, near2), by(1, -1, near2);
            if (size == 5) by(2, 1, near3), by(2, -1, near3), by(1, 2, near3), by(1, -2, near3);
            at = v;
        };
        for (int y = 0; y < a.h; ++y)
            for (int x = 0; x < a.w; ++x) go(y, x, 1);
        for (int y = a.h; y-- > 0;)
            for (int x = a.w; x-- > 0;) {
                go(y, x, -1);
                r.at<float>(y)[x] = static_cast<float>(t[static_cast<size_t>(y + 2) * static_cast<size_t>(wide) + static_cast<size_t>(x + 2)]) * (1.0f / 65536.0f);
            }
    }
    return give(c, r, 12.0 * dotsOf(a), 3);
}

}  // namespace

Mat bell(Machine& m, const Mat& a, int kw, int kh, double sx, double sy, int border) {
    if (border != Constant && a.h == 1) kh = 1;
    if (border != Constant && a.w == 1) kw = 1;
    const std::vector<double> x = bellWeights(kw, sx), y = kh == kw && std::fabs(sx - sy) < DBL_EPSILON ? x : bellWeights(kh, sy);
    if (a.kind == Number::U8) {
        Mat r = newMat(m, a.h, a.w, a.c, a.kind);
        sweep<int>(a, inFixedPoint<int>(x, 8), kw / 2, inFixedPoint<int>(y, 8), kh / 2, border, [&](int j, const int* row) {
            for (size_t i = 0; i < a.row(); ++i) r.at<U8>(j)[i] = static_cast<U8>((row[i] + (1 << 15)) >> 16);
        });
        return r;
    }
    if (a.kind == Number::U16) {
        Mat r = newMat(m, a.h, a.w, a.c, a.kind);
        sweep<double>(a, inFixedPoint<double>(x, 16), kw / 2, inFixedPoint<double>(y, 16), kh / 2, border, [&](int j, const double* row) {
            for (size_t i = 0; i < a.row(); ++i) r.at<std::uint16_t>(j)[i] = static_cast<std::uint16_t>(std::floor((row[i] + 2147483648.0) / 4294967296.0));
        });
        return r;
    }
    if (a.kind == Number::F64) return swept<double>(m, a, a.kind, x, kw / 2, y, kh / 2, 0.0, border);
    return swept<float>(m, a, a.kind, as<float>(x), kw / 2, as<float>(y), kh / 2, 0.0, border);
}
Mat sobel(Machine& m, const Mat& grey, int dx, int dy, int size, Number to, double scale, double delta, int border) {
    std::vector<double> x, y;
    if (size < 0) x = dx ? std::vector<double>{-1.0, 0.0, 1.0} : std::vector<double>{3.0, 10.0, 3.0}, y = dy ? std::vector<double>{-1.0, 0.0, 1.0} : std::vector<double>{3.0, 10.0, 3.0};
    else x = slopes(dx, size == 1 && dx > 0 ? 3 : size), y = slopes(dy, size == 1 && dy > 0 ? 3 : size);
    const int ax = static_cast<int>(x.size() / 2), ay = static_cast<int>(y.size() / 2);
    if (grey.kind == Number::U8 && scale == 1.0 && size <= 7) return swept<int>(m, grey, to, as<int>(x), ax, as<int>(y), ay, delta, border);
    for (double& v : dx == 0 ? x : y) v *= scale;
    if (to == Number::F64 || grey.kind == Number::F64 || grey.kind == Number::I32) return swept<double>(m, grey, to, x, ax, y, ay, delta, border);
    return swept<float>(m, grey, to, as<float>(x), ax, as<float>(y), ay, delta, border);
}
Mat canny(Machine& m, const Mat& dx, const Mat& dy, double low, double high, bool exact) {
    if (low > high) std::swap(low, high);
    if (exact) {
        low = std::min(32767.0, low), high = std::min(32767.0, high);
        if (low > 0.0) low *= low;
        if (high > 0.0) high *= high;
    }
    const int           least = static_cast<int>(std::floor(low)), sure = static_cast<int>(std::floor(high)), w = dx.w, h = dx.h;
    const size_t        wide = static_cast<size_t>(w) + 2;
    std::vector<int>    size(wide * static_cast<size_t>(h + 2), 0);  // with a rim of zeros
    std::vector<S16>    X(static_cast<size_t>(w) * static_cast<size_t>(h)), Y(X.size());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {  // of several colours the one with the steepest slope counts
            const S16 *const p = dx.at<S16>(y) + x * dx.c, *const q = dy.at<S16>(y) + x * dx.c;
            int              best = 0, most = -1;
            for (int k = 0; k < dx.c; ++k) {
                const int v = exact ? p[k] * p[k] + q[k] * q[k] : std::abs(p[k]) + std::abs(q[k]);
                if (v > most) most = v, best = k;
            }
            const size_t at = static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x);
            size[static_cast<size_t>(y + 1) * wide + static_cast<size_t>(x + 1)] = most, X[at] = p[best], Y[at] = q[best];
        }
    std::vector<U8>     map(wide * static_cast<size_t>(h + 2), U8(1));  // 0: perhaps, 1: no, 2: an edge
    std::vector<size_t> open;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t at = static_cast<size_t>(y + 1) * wide + static_cast<size_t>(x + 1);
            const int    v  = size[at];
            if (v <= least) continue;
            const size_t    i    = static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x);
            const int       xs   = X[i], ys = Y[i];
            const long long ax   = std::abs(xs), ay = static_cast<long long>(std::abs(ys)) << 15, flat = ax * 13573, steep = flat + (ax << 16);
            bool            peak;
            if (ay < flat) peak = v > size[at - 1] && v >= size[at + 1];
            else if (ay > steep) peak = v > size[at - wide] && v >= size[at + wide];
            else peak = (xs ^ ys) < 0 ? v > size[at - wide + 1] && v > size[at + wide - 1] : v > size[at - wide - 1] && v > size[at + wide + 1];
            if (!peak) continue;
            if (v > sure) map[at] = 2, open.push_back(at);
            else map[at] = 0;
        }
    while (!open.empty()) {  // from the sure ones along those that may be
        const size_t at = open.back();
        open.pop_back();
        for (const size_t to : {at - wide - 1, at - wide, at - wide + 1, at - 1, at + 1, at + wide - 1, at + wide, at + wide + 1})
            if (!map[to]) map[to] = 2, open.push_back(to);
    }
    Mat r = newMat(m, h, w, 1, Number::U8);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) r.at<U8>(y)[x] = map[static_cast<size_t>(y + 1) * wide + static_cast<size_t>(x + 1)] == 2 ? 255 : 0;
    return r;
}

const std::vector<Function>& filterFunctions() {
    static const std::vector<Function> kAll = {
        {"resize", resize}, {"warpAffine", warpAffine}, {"warpPerspective", warpPerspective}, {"remap", remap}, {"getRotationMatrix2D", getRotationMatrix2D}, {"getAffineTransform", fromPoints<3>},
        {"getPerspectiveTransform", fromPoints<4>}, {"invertAffineTransform", invertAffineTransform}, {"perspectiveTransform", perspectiveTransform}, {"transform", transform}, {"blur", box<true>}, {"boxFilter", box<false>},
        {"GaussianBlur", gaussianBlur}, {"getGaussianKernel", getGaussianKernel}, {"medianBlur", medianBlur}, {"bilateralFilter", bilateralFilter}, {"filter2D", filter2D}, {"sepFilter2D", sepFilter2D}, {"Sobel", sobelCall},
        {"Scharr", scharr}, {"Laplacian", laplacian}, {"Canny", cannyCall}, {"erode", morph<false>}, {"dilate", morph<true>}, {"morphologyEx", morphologyEx}, {"getStructuringElement", getStructuringElement},
        {"adaptiveThreshold", adaptiveThreshold}, {"pyrDown", pyrDown}, {"pyrUp", pyrUp}, {"integral", integral}, {"distanceTransform", distanceTransform}};
    return kAll;
}

}  // namespace vision
}  // namespace ckt
