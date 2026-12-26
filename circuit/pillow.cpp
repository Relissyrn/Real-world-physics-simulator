// =============================================================================
//  circuit/pillow.cpp  -  what PIL does with whole pictures
// =============================================================================
//  Stretching, filters, other colours, one picture upon another. The numbers are worked
//  out as Pillow does it, with its fixed points and its ways of rounding, so that a
//  neural network gets the same dots here as it does on a real Raspberry Pi. Python's
//  side of it is in books_pil.cpp; there a picture is a bytearray, row after row.
// =============================================================================
#include "machine.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace ckt {
namespace {

using U8  = unsigned char;
using U32 = std::uint32_t;

U8  clip8(int v) { return static_cast<U8>(std::clamp(v, 0, 255)); }
U8  part255(U32 v) { return static_cast<U8>(((v + 128) + ((v + 128) >> 8)) >> 8); }  // v / 255, rounded
U8  greyOf(const U8* p) { return static_cast<U8>((p[0] * 19595u + p[1] * 38470u + p[2] * 7471u + 0x8000u) >> 16); }

// ---- The pictures as the program gives them: the bytes, how wide, how high, how many bytes for each dot -----------------------------------------
struct Look {
    const U8* p = nullptr;
    int       w = 0, h = 0, each = 1;
    const U8* row(int y) const { return p + static_cast<size_t>(y) * static_cast<size_t>(w) * static_cast<size_t>(each); }
    size_t    dots() const { return static_cast<size_t>(w) * static_cast<size_t>(h); }
    size_t    size() const { return dots() * static_cast<size_t>(each); }
};
struct Wrong {
    const char* cls;
    std::string text;
};
int whole(Call& c, int i, long long otherwise = 0) { return static_cast<int>(std::clamp(c.whole(i, nullptr, otherwise), -100000000ll, 100000000ll)); }
Look lookIn(Call& c, int i, int w, int h, int each) {
    const Value* const v = c.get(i, nullptr);
    if (!v || !v->is(Sort::Bytes)) throw Wrong{"TypeError", "a picture's bytes are needed"};
    const Bytes& b = *static_cast<Bytes*>(v->o);
    if (w < 0 || h < 0 || each < 1 || each > 4) throw Wrong{"ValueError", "a picture has a width and a height"};
    const Look r{reinterpret_cast<const U8*>(b.data()), w, h, each};
    if (b.size() < r.size()) throw Wrong{"ValueError", "not enough image data"};
    return r;
}
Look lookIn(Call& c) { return lookIn(c, 0, whole(c, 1), whole(c, 2), whole(c, 3, 1)); }  // most of them begin with bytes, w, h, each

struct Made {  // a new one
    std::string all;
    int         w, h, each;
    Made(int a, int b, int e) : w(a), h(b), each(e) {
        if (a < 0 || b < 0 || static_cast<double>(a) * b > 2e8) throw Wrong{"ValueError", "a picture of this size has no room here"};
        all.assign(static_cast<size_t>(a) * static_cast<size_t>(b) * static_cast<size_t>(e), '\0');
    }
    U8*  row(int y) { return reinterpret_cast<U8*>(&all[0]) + static_cast<size_t>(y) * static_cast<size_t>(w) * static_cast<size_t>(each); }
    Look look() const { return {reinterpret_cast<const U8*>(all.data()), w, h, each}; }
};
Did give(Call& c, Made&& m, double sums) {
    c.m.reckon(sums);
    return c.give(c.m.data(std::move(m.all), Bytes::Array));
}

// ---- Stretching ------------------------------------------------------------------------------------------------------------------------------------
double sinc(double x) { return x == 0.0 ? 1.0 : std::sin(x * 3.14159265358979323846) / (x * 3.14159265358979323846); }
double weightOf(int filter, double x) {  // with the numbers that PIL gives them
    const double a = std::fabs(x);
    switch (filter) {
        case 1: return -3.0 <= x && x < 3.0 ? sinc(x) * sinc(x / 3.0) : 0.0;                                            // LANCZOS
        case 3: return a < 1.0 ? (1.5 * a - 2.5) * a * a + 1.0 : a < 2.0 ? (((a - 5.0) * a + 8.0) * a - 4.0) * -0.5 : 0.0;  // BICUBIC
        case 4: return x > -0.5 && x <= 0.5 ? 1.0 : 0.0;                                                                 // BOX
        case 5: return a == 0.0 ? 1.0 : a >= 1.0 ? 0.0 : sinc(a) * (static_cast<double>(0.54f) + static_cast<double>(0.46f) * std::cos(a * 3.14159265358979323846));  // HAMMING
        default: return a < 1.0 ? 1.0 - a : 0.0;                                                                         // BILINEAR
    }
}
constexpr int kFine = 22;  // bits behind the point
struct Weights {           // for each dot of the new row: from where on, and how much each of them counts
    struct Dot {
        int from, n;
    };
    std::vector<Dot> dots;
    std::vector<int> all;
    int              most;
    Weights(int filter, int in, double from, double to, int out) : dots(static_cast<size_t>(out)) {
        static constexpr double kReach[] = {0.0, 3.0, 1.0, 2.0, 0.5, 1.0};
        const double scale = (to - from) / out, wide = std::max(1.0, scale), reach = kReach[filter] * wide;
        most = static_cast<int>(std::ceil(reach)) * 2 + 1;
        all.assign(static_cast<size_t>(out) * static_cast<size_t>(most), 0);
        std::vector<double> k(static_cast<size_t>(most));
        for (int x = 0; x < out; ++x) {
            const double middle = from + (x + 0.5) * scale;
            const int    a = std::max(0, static_cast<int>(middle - reach + 0.5)), n = std::max(0, std::min(in, static_cast<int>(middle + reach + 0.5)) - a);
            double       sum = 0.0;
            for (int i = 0; i < n; ++i) sum += k[static_cast<size_t>(i)] = weightOf(filter, (i + a - middle + 0.5) * (1.0 / wide));
            for (int i = 0; i < n; ++i) {
                const double v = (sum != 0.0 ? k[static_cast<size_t>(i)] / sum : k[static_cast<size_t>(i)]) * (1 << kFine);
                all[static_cast<size_t>(x) * static_cast<size_t>(most) + static_cast<size_t>(i)] = static_cast<int>(v < 0.0 ? v - 0.5 : v + 0.5);
            }
            dots[static_cast<size_t>(x)] = {a, n};
        }
    }
    const int* of(int x) const { return all.data() + static_cast<size_t>(x) * static_cast<size_t>(most); }
};
Made stretched(const Look& q, int w, int h, int filter, const std::array<double, 4>& box) {
    const bool across = w != q.w || box[0] != 0.0 || box[2] != w, down = h != q.h || box[1] != 0.0 || box[3] != h;
    Made       a(across ? w : q.w, q.h, q.each);
    if (across) {
        const Weights k(filter, q.w, box[0], box[2], w);
        for (int y = 0; y < q.h; ++y) {
            const U8* const from = q.row(y);
            U8*             to   = a.row(y);
            for (int x = 0; x < w; ++x) {
                const Weights::Dot d = k.dots[static_cast<size_t>(x)];
                const int* const   f = k.of(x);
                for (int e = 0; e < q.each; ++e) {
                    const U8* p   = from + static_cast<size_t>(d.from) * static_cast<size_t>(q.each) + e;
                    int       sum = 1 << (kFine - 1);
                    for (int i = 0; i < d.n; ++i, p += q.each) sum += *p * f[i];
                    *to++ = clip8(sum >> kFine);
                }
            }
        }
    } else std::memcpy(&a.all[0], q.p, q.size());
    if (!down) return a;
    Made             b(a.w, h, q.each);
    const Weights    k(filter, q.h, box[1], box[3], h);
    const int        n = a.w * q.each;
    std::vector<int> sum(static_cast<size_t>(n));
    for (int y = 0; y < h; ++y) {
        const Weights::Dot d = k.dots[static_cast<size_t>(y)];
        const int* const   f = k.of(y);
        std::fill(sum.begin(), sum.end(), 1 << (kFine - 1));
        for (int i = 0; i < d.n; ++i) {
            const U8* const p = a.row(d.from + i);
            for (int x = 0; x < n; ++x) sum[static_cast<size_t>(x)] += p[x] * f[i];
        }
        U8* const to = b.row(y);
        for (int x = 0; x < n; ++x) to[x] = clip8(sum[static_cast<size_t>(x)] >> kFine);
    }
    return b;
}
// A picture whose colours are multiplied by how much one sees of them, and back.
Made veiled(const Look& q) {
    Made r(q.w, q.h, 4);
    U8*  to = r.row(0);
    for (size_t k = 0; k < q.dots(); ++k, to += 4) {
        const U8* const p = q.p + 4 * k;
        for (int i = 0; i < 3; ++i) to[i] = part255(static_cast<U32>(p[i]) * p[3]);
        to[3] = p[3];
    }
    return r;
}
void unveil(Made& r) {
    U8* p = r.row(0);
    for (size_t k = 0; k < r.look().dots(); ++k, p += 4)
        if (p[3] != 0 && p[3] != 255)
            for (int i = 0; i < 3; ++i) p[i] = clip8(255 * p[i] / p[3]);
}
Did resize(Call& c) {  // resize(bytes, w, h, each, W, H, filter, x0, y0, x1, y1)
    const Look                  q = lookIn(c);
    const int                   w = whole(c, 4), h = whole(c, 5), filter = std::clamp(whole(c, 6), 0, 5);
    const std::array<double, 4> box{c.num(7, nullptr, 0.0), c.num(8, nullptr, 0.0), c.num(9, nullptr, q.w), c.num(10, nullptr, q.h)};
    if (w < 1 || h < 1) throw Wrong{"ValueError", "height and width must be > 0"};
    if (box[0] < 0.0 || box[1] < 0.0) throw Wrong{"ValueError", "box offset can't be negative"};
    if (box[2] > q.w || box[3] > q.h) throw Wrong{"ValueError", "box can't exceed original image size"};
    if (box[2] < box[0] || box[3] < box[1]) throw Wrong{"ValueError", "box can't be empty"};
    if (filter == 0) {
        Made             r(w, h, q.each);
        const double     sx = (box[2] - box[0]) / w, sy = (box[3] - box[1]) / h;
        std::vector<int> from(static_cast<size_t>(w));
        double           x = box[0] + 0.5 * sx, y = box[1] + 0.5 * sy;
        for (int& f : from) f = std::min(q.w - 1, static_cast<int>(x)), x += sx;
        for (int j = 0; j < h; ++j, y += sy) {
            const U8* const row = q.row(std::min(q.h - 1, static_cast<int>(y)));
            U8*             to  = r.row(j);
            for (int f : from)
                for (int e = 0; e < q.each; ++e) *to++ = row[f * q.each + e];
        }
        return give(c, std::move(r), 0.5 * w * h * q.each);
    }
    const double sums = 0.5 * q.each * ((box[2] - box[0]) * q.h + (box[3] - box[1]) * w + 4.0 * w * h);
    if (q.each != 4 || !c.yes(11, nullptr, true)) return give(c, stretched(q, w, h, filter, box), sums);
    const Made v = veiled(q);
    Made       r = stretched(v.look(), w, h, filter, box);
    return unveil(r), give(c, std::move(r), sums + 2.0 * q.w * q.h);
}
Did reduce(Call& c) {  // reduce(bytes, w, h, each, fx, fy): boxes of so many dots become one
    const Look q  = lookIn(c);
    const int  fx = whole(c, 4, 1), fy = whole(c, 5, 1);
    if (fx < 1 || fy < 1) throw Wrong{"ValueError", "scale must be > 0"};
    const Made v = q.each == 4 ? veiled(q) : Made(0, 0, 1);
    const Look f = q.each == 4 ? v.look() : q;
    Made       r((q.w + fx - 1) / fx, (q.h + fy - 1) / fy, q.each);
    for (int j = 0; j < r.h; ++j)
        for (int i = 0; i < r.w; ++i) {
            const int x1 = std::min(q.w, (i + 1) * fx), y1 = std::min(q.h, (j + 1) * fy);
            const U32 n  = static_cast<U32>((x1 - i * fx) * (y1 - j * fy)), times = static_cast<U32>(4294967296.0 / (256.0 * n));
            for (int e = 0; e < q.each; ++e) {
                U32 sum = n / 2;
                for (int y = j * fy; y < y1; ++y)
                    for (int x = i * fx; x < x1; ++x) sum += f.row(y)[x * q.each + e];
                r.row(j)[i * q.each + e] = static_cast<U8>((sum * times) >> 24);
            }
        }
    if (q.each == 4) unveil(r);
    return give(c, std::move(r), 0.5 * static_cast<double>(q.size()));
}

// ---- Other colours -----------------------------------------------------------------------------------------------------------------------------------
Did grey(Call& c) {
    const Look q = lookIn(c);
    if (q.each < 3) throw Wrong{"ValueError", "this picture has no colours"};
    Made r(q.w, q.h, 1);
    U8*  to = r.row(0);
    for (size_t k = 0; k < q.dots(); ++k) to[k] = greyOf(q.p + k * static_cast<size_t>(q.each));
    return give(c, std::move(r), static_cast<double>(q.dots()));
}
// To black and white, so that from afar it looks as it was: what a dot is too bright or too dark goes to its neighbours (Floyd and Steinberg).
Did dither(Call& c) {  // dither(bytes, w, h, each, how): how 0: without that, what is bright gets white
    const Look       q = lookIn(c);
    Made             r(q.w, q.h, 1);
    const bool       plain = whole(c, 4, 3) == 0;
    std::vector<int> errors(static_cast<size_t>(q.w) + 1, 0);
    for (int y = 0; y < q.h; ++y) {
        const U8* in  = q.row(y);
        U8* const out = r.row(y);
        int       l = 0, l0 = 0, l1 = 0;
        for (int x = 0; x < q.w; ++x, in += q.each) {
            const int is = q.each < 3 ? in[0] : (in[0] * 299 + in[1] * 587 + in[2] * 114) / 1000;
            if (plain) {
                out[x] = is >= 128 ? 255 : 0;
                continue;
            }
            l      = clip8(is + (l + errors[static_cast<size_t>(x) + 1]) / 16);
            out[x] = l > 128 ? 255 : 0;
            l -= out[x];
            const int l2 = l, d2 = l + l;
            l += d2, errors[static_cast<size_t>(x)] = l + l0;
            l += d2, l0 = l + l1, l1 = l2;
            l += d2;
        }
        errors[static_cast<size_t>(q.w)] = l0;
    }
    return give(c, std::move(r), 6.0 * static_cast<double>(q.dots()));
}
void toHsv(U8* to, const U8* p) {
    const int most = std::max({p[0], p[1], p[2]}), least = std::min({p[0], p[1], p[2]});
    to[2] = static_cast<U8>(most);
    if (most == least) return void(to[0] = to[1] = 0);
    const float all = static_cast<float>(most - least), s = all / static_cast<float>(most), r = static_cast<float>(most - p[0]) / all, g = static_cast<float>(most - p[1]) / all, b = static_cast<float>(most - p[2]) / all;
    float       h   = p[0] == most ? b - g : p[1] == most ? static_cast<float>(2.0 + static_cast<double>(r) - static_cast<double>(b)) : static_cast<float>(4.0 + static_cast<double>(g) - static_cast<double>(r));
    h     = static_cast<float>(std::fmod(static_cast<double>(h) / 6.0 + 1.0, 1.0));
    to[0] = clip8(static_cast<int>(static_cast<double>(h) * 255.0)), to[1] = clip8(static_cast<int>(static_cast<double>(s) * 255.0));
}
void fromHsv(U8* to, const U8* p) {
    const int v = p[2];
    if (p[1] == 0) return void(to[0] = to[1] = to[2] = p[2]);
    const float fh = static_cast<float>(p[0] * 6.0 / 255.0), fs = static_cast<float>(p[1] / 255.0);
    const int   i  = static_cast<int>(std::floor(static_cast<double>(fh)));
    const float f  = fh - static_cast<float>(i);
    const auto  at = [](double x) { return clip8(static_cast<int>(std::floor(x + 0.5))); };
    const U8    a = at(v * (1.0 - static_cast<double>(fs))), b = at(v * (1.0 - static_cast<double>(fs * f))), t = at(v * (1.0 - static_cast<double>(fs) * (1.0 - static_cast<double>(f)))), w = p[2];
    const U8    all[6][3] = {{w, t, a}, {b, w, a}, {a, w, t}, {a, b, w}, {t, a, w}, {w, a, b}};
    std::memcpy(to, all[i % 6], 3);
}
int  sixth(double v) { return static_cast<int>(v * 64.0 + 0.5); }  // (PIL's tables for YCbCr have 6 bits behind the point; numbers below zero lie one too high in them)
void toYcc(U8* to, const U8* p) {
    const int r = p[0], g = p[1], b = p[2];
    to[0] = static_cast<U8>((sixth(0.299 * r) + sixth(0.587 * g) + sixth(0.114 * b)) >> 6);
    to[1] = static_cast<U8>(((sixth(-0.16874 * r) + sixth(-0.33126 * g) + sixth(0.5 * b)) >> 6) + 128);
    to[2] = static_cast<U8>(((sixth(0.5 * r) + sixth(-0.41869 * g) + sixth(-0.08131 * b)) >> 6) + 128);
}
void fromYcc(U8* to, const U8* p) {
    const int y = p[0], cb = p[1] - 128, cr = p[2] - 128;
    to[0] = clip8(y + (sixth(1.40200 * cr) >> 6)), to[1] = clip8(y + ((sixth(-0.34414 * cb) + sixth(-0.71414 * cr)) >> 6)), to[2] = clip8(y + (sixth(1.77200 * cb) >> 6));
}
Did space(Call& c) {  // space(bytes, w, h, 3, how): 0 to HSV, 1 from it, 2 to YCbCr, 3 from it
    const Look q   = lookIn(c);
    const int  how = whole(c, 4) & 3;
    if (q.each != 3) throw Wrong{"ValueError", "this picture has no colours"};
    Made r(q.w, q.h, 3);
    U8*  to = r.row(0);
    for (size_t k = 0; k < q.size(); k += 3) (how == 0 ? toHsv : how == 1 ? fromHsv : how == 2 ? toYcc : fromYcc)(to + k, q.p + k);
    return give(c, std::move(r), 8.0 * static_cast<double>(q.dots()));
}
Did bands(Call& c) {  // bands(bytes, w, h, each, list): from which byte of each dot (-1: 255) those of the new one come
    const Look         q = lookIn(c);
    std::vector<Value> all;
    if (!c.get(4, nullptr) || !c.m.iterate(c.pos[4], all) || all.empty() || all.size() > 4) throw Wrong{"ValueError", "up to four bands are needed"};
    Made         r(q.w, q.h, static_cast<int>(all.size()));
    const size_t n = all.size(), each = static_cast<size_t>(q.each);
    U8* const    to = r.row(0);
    for (size_t e = 0; e < n; ++e) {
        const long long from = all[e].i;
        if (from >= q.each) throw Wrong{"ValueError", "band index out of range"};
        for (size_t k = 0; k < q.dots(); ++k) to[k * n + e] = from < 0 ? U8{255} : q.p[k * each + static_cast<size_t>(from)];
    }
    return give(c, std::move(r), 0.5 * static_cast<double>(q.dots() * n));
}
Did join(Call& c) {  // join(w, h, [bytes, bytes ...])
    const int          w = whole(c, 0), h = whole(c, 1);
    std::vector<Value> all;
    if (!c.get(2, nullptr) || !c.m.iterate(c.pos[2], all) || all.empty() || all.size() > 4) throw Wrong{"ValueError", "up to four bands are needed"};
    Made         r(w, h, static_cast<int>(all.size()));
    const size_t n = all.size(), dots = static_cast<size_t>(w) * static_cast<size_t>(h);
    U8* const    to = r.row(0);
    for (size_t e = 0; e < n; ++e) {
        if (!all[e].is(Sort::Bytes) || static_cast<Bytes*>(all[e].o)->size() < dots) throw Wrong{"ValueError", "images do not match"};
        const char* const from = static_cast<Bytes*>(all[e].o)->data();
        for (size_t k = 0; k < dots; ++k) to[k * n + e] = static_cast<U8>(from[k]);
    }
    return give(c, std::move(r), 0.5 * static_cast<double>(dots * n));
}
Did table(Call& c) {  // table(bytes, w, h, each, numbers): what becomes of each byte; 256 of them, or 256 for each band
    const Look         q = lookIn(c);
    std::vector<Value> all;
    if (!c.get(4, nullptr) || !c.m.iterate(c.pos[4], all)) throw Wrong{"TypeError", "a table is needed"};
    const size_t each = static_cast<size_t>(q.each), n = all.size();
    if (n != 256 && n != 256 * each) throw Wrong{"ValueError", "wrong number of lut entries"};
    std::vector<U8> t(256 * each);
    for (size_t k = 0; k < t.size(); ++k) {
        const Value& v = all[k % n];
        t[k]           = clip8(static_cast<int>(std::clamp(v.real(), -1e9, 1e9)));
    }
    Made      r(q.w, q.h, q.each);
    U8* const to = r.row(0);
    for (size_t k = 0; k < q.size(); ++k) to[k] = t[k % each * 256 + q.p[k]];
    return give(c, std::move(r), 0.3 * static_cast<double>(q.size()));
}

// ---- Filters ----------------------------------------------------------------------------------------------------------------------------------------
Did kernel(Call& c) {  // kernel(bytes, w, h, each, size, weights, scale, offset): 3 x 3 or 5 x 5; the rim stays as it is
    const Look         q = lookIn(c);
    const int          n = whole(c, 4, 3), half = n / 2;
    std::vector<Value> all;
    if ((n != 3 && n != 5) || !c.get(5, nullptr) || !c.m.iterate(c.pos[5], all) || static_cast<int>(all.size()) != n * n) throw Wrong{"ValueError", "bad kernel size"};
    const float        scale = static_cast<float>(c.num(6, nullptr, 1.0)), offset = static_cast<float>(c.num(7, nullptr, 0.0)) + 0.5f;
    std::vector<float> k;
    for (const Value& v : all) k.push_back(static_cast<float>(v.real()) / scale);
    Made r(q.w, q.h, q.each);
    std::memcpy(&r.all[0], q.p, q.size());
    for (int y = half; y < q.h - half; ++y)
        for (int x = half; x < q.w - half; ++x)
            for (int e = 0; e < q.each; ++e) {
                float sum = offset;
                for (int j = 0; j < n; ++j) {  // (its first row is the lowest one)
                    const U8* const p = q.row(y + half - j) + (x - half) * q.each + e;
                    float           part = 0.0f;
                    for (int i = 0; i < n; ++i) part += static_cast<float>(p[i * q.each]) * k[static_cast<size_t>(j * n + i)];
                    sum += part;
                }
                r.row(y)[x * q.each + e] = sum <= 0.0f ? U8{0} : sum >= 255.0f ? U8{255} : static_cast<U8>(sum);
            }
    return give(c, std::move(r), static_cast<double>(q.size()) * n * n);
}
// A row, each dot of which becomes the mean of those within 'reach' of it, which need not be a whole number.
void meanRow(const U8* in, U8* out, int n, int each, float reach) {
    const int r = static_cast<int>(reach);
    const U32 ww = static_cast<U32>(static_cast<float>(1 << 24) / (reach * 2.0f + 1.0f)), fw = ((1u << 24) - static_cast<U32>(r * 2 + 1) * ww) / 2;
    const auto at = [&](int x, int e) { return static_cast<U32>(in[std::clamp(x, 0, n - 1) * each + e]); };
    for (int e = 0; e < each; ++e) {
        U32 sum = 0;
        for (int k = -r; k <= r; ++k) sum += at(k, e);
        for (int x = 0; x < n; ++x) {
            out[x * each + e] = static_cast<U8>((sum * ww + (at(x - r - 1, e) + at(x + r + 1, e)) * fw + (1u << 23)) >> 24);
            sum += at(x + r + 1, e) - at(x - r, e);
        }
    }
}
Made blurred(const Look& q, float rx, float ry, int times) {
    Made       a(q.w, q.h, q.each);
    const auto n = [&](int k) { return static_cast<size_t>(k) * static_cast<size_t>(q.each); };
    std::memcpy(&a.all[0], q.p, q.size());
    if (q.w == 0 || q.h == 0) return a;
    std::vector<U8> x(n(std::max(q.w, q.h))), y(x.size());
    if (rx != 0.0f)
        for (int j = 0; j < q.h; ++j) {
            std::memcpy(x.data(), a.row(j), n(q.w));
            for (int k = 0; k < times; ++k) meanRow(x.data(), y.data(), q.w, q.each, rx), std::swap(x, y);
            std::memcpy(a.row(j), x.data(), n(q.w));
        }
    if (ry != 0.0f)
        for (int i = 0; i < q.w; ++i) {
            for (int j = 0; j < q.h; ++j) std::memcpy(&x[n(j)], a.row(j) + n(i), n(1));
            for (int k = 0; k < times; ++k) meanRow(x.data(), y.data(), q.h, q.each, ry), std::swap(x, y);
            for (int j = 0; j < q.h; ++j) std::memcpy(a.row(j) + n(i), &x[n(j)], n(1));
        }
    return a;
}
Did blur(Call& c) {  // blur(bytes, w, h, each, reach across, down, whether it is that of a bell (then three times the mean stands for it))
    const Look  q    = lookIn(c);
    const bool  bell = c.yes(6, nullptr, false);
    const auto  of   = [&](int k) {
        const float r = static_cast<float>(c.num(k, nullptr, 0.0));
        if (r < 0.0f) throw Wrong{"ValueError", "radius must be >= 0"};
        if (!bell || r == 0.0f) return r;
        const float s = r * r / 3.0f, wide = static_cast<float>(std::sqrt(12.0 * static_cast<double>(s) + 1.0)), l = static_cast<float>(std::floor((static_cast<double>(wide) - 1.0) / 2.0));
        const float a = (2.0f * l + 1.0f) * (l * (l + 1.0f) - 3.0f * s) / (6.0f * (s - (l + 1.0f) * (l + 1.0f)));
        return l + a;
    };
    const float rx = of(4), ry = of(5);
    if (rx > 1e5f || ry > 1e5f) throw Wrong{"ValueError", "this radius is too large"};
    return give(c, blurred(q, rx, ry, bell ? 3 : 1), (bell ? 12.0 : 4.0) * static_cast<double>(q.size()));
}
Did sharpen(Call& c) {  // sharpen(bytes, blurred, w, h, each, percent, threshold): what the blurred one has lost comes back, and more
    const int  w = whole(c, 2), h = whole(c, 3), each = whole(c, 4, 1), percent = whole(c, 5, 150), least = whole(c, 6, 3);
    const Look a = lookIn(c, 0, w, h, each), b = lookIn(c, 1, w, h, each);
    Made       r(w, h, each);
    U8* const  to = r.row(0);
    for (size_t k = 0; k < a.size(); ++k) {
        const int off = a.p[k] - b.p[k];
        to[k] = std::abs(off) > least ? clip8(a.p[k] + off * percent / 100) : a.p[k];
    }
    return give(c, std::move(r), 2.0 * static_cast<double>(a.size()));
}
Did rank(Call& c) {  // rank(bytes, w, h, each, size, which): of the dots around each one, the one with this place in their order
    const Look q = lookIn(c);
    const int  n = whole(c, 4, 3), which = whole(c, 5), half = n / 2;
    if (n < 1 || n % 2 == 0) throw Wrong{"ValueError", "bad filter size"};
    if (n > 255 || which < 0 || which >= n * n) throw Wrong{"ValueError", "bad rank value"};
    Made r(q.w, q.h, q.each);
    for (int e = 0; e < q.each; ++e)
        for (int y = 0; y < q.h; ++y) {
            std::array<int, 256> many{};
            const auto column = [&](int x, int add) {
                for (int j = -half; j <= half; ++j) many[q.row(std::clamp(y + j, 0, q.h - 1))[std::clamp(x, 0, q.w - 1) * q.each + e]] += add;
            };
            for (int i = -half; i <= half; ++i) column(i, 1);
            for (int x = 0; x < q.w; ++x) {
                int left = which, v = 0;
                while (left >= many[static_cast<size_t>(v)]) left -= many[static_cast<size_t>(v)], ++v;
                r.row(y)[x * q.each + e] = static_cast<U8>(v);
                column(x - half, -1), column(x + half + 1, 1);
            }
        }
    return give(c, std::move(r), static_cast<double>(q.size()) * (20.0 + 2.0 * n));
}

// ---- Two pictures ---------------------------------------------------------------------------------------------------------------------------------
// mix(bytes, bytes, w, h, each, how, much, more): each byte of the one with that of the other
Did mix(Call& c) {
    const int    w = whole(c, 2), h = whole(c, 3), each = whole(c, 4, 1), how = whole(c, 5);
    const Look   a = lookIn(c, 0, w, h, each), b = lookIn(c, 1, w, h, each);
    const float  much = static_cast<float>(c.num(6, nullptr, 0.0));
    const double scale = static_cast<double>(much), more = c.num(7, nullptr, 0.0);
    Made         r(w, h, each);
    U8* const    to = r.row(0);
    for (size_t k = 0; k < a.size(); ++k) {
        const int x = a.p[k], y = b.p[k];
        switch (how) {
            case 0: {  // blend
                const float v = static_cast<float>(x) + much * static_cast<float>(y - x);
                to[k] = v <= 0.0f ? U8{0} : v >= 255.0f ? U8{255} : static_cast<U8>(v);
                break;
            }
            case 1: to[k] = static_cast<U8>(std::abs(x - y)); break;
            case 2: to[k] = clip8(static_cast<int>((x + y) / scale + more)); break;
            case 3: to[k] = clip8(static_cast<int>((x - y) / scale + more)); break;
            case 4: to[k] = static_cast<U8>(x * y / 255); break;
            case 5: to[k] = static_cast<U8>(255 - (255 - x) * (255 - y) / 255); break;
            case 6: to[k] = static_cast<U8>(std::max(x, y)); break;
            case 7: to[k] = static_cast<U8>(std::min(x, y)); break;
            case 8: to[k] = static_cast<U8>(x + y); break;
            default: to[k] = static_cast<U8>(x - y); break;
        }
    }
    return give(c, std::move(r), 2.0 * static_cast<double>(a.size()));
}
// paste(to, w, h, each, from, fw, fh, x, y, mask or None, how many bytes for each dot of that): into the one that is there. from: bytes, or
// a colour's; where the mask is 255 it covers, where it is 0 nothing changes.
Did paste(Call& c) {
    const Look   q  = lookIn(c);
    U8* const    to = const_cast<U8*>(q.p);
    const int    fw = whole(c, 5), fh = whole(c, 6), x0 = whole(c, 7), y0 = whole(c, 8), deep = whole(c, 10, 1);
    const Value* given = c.get(4, nullptr);
    const bool   plain = given && given->is(Sort::Bytes) && static_cast<Bytes*>(given->o)->size() == static_cast<size_t>(q.each) && (fw != 1 || fh != 1);
    const Look   f     = plain ? lookIn(c, 4, 1, 1, q.each) : lookIn(c, 4, fw, fh, q.each);
    const Value* mask  = c.get(9, nullptr);
    const bool   has   = mask && !mask->isNone();
    const Look   v     = has ? lookIn(c, 9, fw, fh, deep) : Look();
    for (int j = std::max(0, -y0); j < std::min(fh, q.h - y0); ++j)
        for (int i = std::max(0, -x0); i < std::min(fw, q.w - x0); ++i) {
            U8* const       at   = to + (static_cast<size_t>(y0 + j) * static_cast<size_t>(q.w) + static_cast<size_t>(x0 + i)) * static_cast<size_t>(q.each);
            const U8* const from = plain ? f.p : f.row(j) + i * q.each;
            const U32       m    = has ? v.row(j)[i * deep + (deep == 4 ? 3 : 0)] : 255u;
            for (int e = 0; e < q.each; ++e) at[e] = m == 255 ? from[e] : m == 0 ? at[e] : part255(at[e] * (255 - m) + from[e] * m);
        }
    c.m.reckon(1.0 * fw * fh * q.each);
    return c.nothing();
}
Did over(Call& c) {  // over(below, above, w, h): both RGBA
    const int  w = whole(c, 2), h = whole(c, 3);
    const Look a = lookIn(c, 0, w, h, 4), b = lookIn(c, 1, w, h, 4);
    Made       r(w, h, 4);
    for (size_t k = 0; k < a.size(); k += 4) {
        U8* const       to  = r.row(0) + k;
        const U8 *const d = a.p + k, *const s = b.p + k;
        if (s[3] == 0) {
            std::memcpy(to, d, 4);
            continue;
        }
        const U32  rest = d[3] * (255u - s[3]), all = s[3] * 255u + rest, k1 = s[3] * 255u * 255u * 128u / all, k2 = 255u * 128u - k1;
        const auto by255 = [](U32 v) { return ((v >> 8) + v) >> 8; };
        for (int e = 0; e < 3; ++e) to[e] = static_cast<U8>(by255(s[e] * k1 + d[e] * k2 + (0x80u << 7)) >> 7);
        to[3] = static_cast<U8>(by255(all + 0x80u));
    }
    return give(c, std::move(r), 6.0 * static_cast<double>(a.dots()));
}

// ---- Turned and shifted ------------------------------------------------------------------------------------------------------------------------------
// affine(bytes, w, h, each, W, H, (a, b, c, d, e, f), filter, colour of what lies outside): the dot (x, y) comes from (a x + b y + c, d x + e y + f)
Did affine(Call& c) {
    const Look         q = lookIn(c);
    const int          w = whole(c, 4), h = whole(c, 5), filter = whole(c, 7);
    std::vector<Value> m;
    if (!c.get(6, nullptr) || !c.m.iterate(c.pos[6], m) || m.size() < 6) throw Wrong{"ValueError", "wrong number of matrix entries"};
    double a[6];
    for (size_t k = 0; k < 6; ++k) a[k] = m[k].real();
    const Look fill = lookIn(c, 8, 1, 1, q.each);
    Made       r(w, h, q.each);
    if (filter != 2 && filter != 3) {  // (with 16 bits behind the point, and one step after the other)
        const auto fixed = [](double v) { return static_cast<std::int64_t>(std::floor(v * 65536.0 + 0.5)); };
        for (int y = 0; y < h; ++y) {
            std::int64_t u = fixed(a[2] + a[0] * 0.5 + a[1] * 0.5) + y * fixed(a[1]), v = fixed(a[5] + a[3] * 0.5 + a[4] * 0.5) + y * fixed(a[4]);
            for (int x = 0; x < w; ++x, u += fixed(a[0]), v += fixed(a[3])) {
                const std::int64_t i = u >> 16, j = v >> 16;
                const bool         in = i >= 0 && i < q.w && j >= 0 && j < q.h;
                std::memcpy(r.row(y) + x * q.each, in ? q.row(static_cast<int>(j)) + i * q.each : fill.p, static_cast<size_t>(q.each));
            }
        }
        return give(c, std::move(r), 2.0 * w * h * q.each);
    }
    const Made veil = q.each == 4 ? veiled(q) : Made(0, 0, 1);
    const Look from = q.each == 4 ? veil.look() : q;
    const auto cubic = [](double v1, double v2, double v3, double v4, double d) {
        const double p1 = v2, p2 = -v1 + v3, p3 = 2.0 * (v1 - v2) + v3 - v4, p4 = -v1 + v2 - v3 + v4;
        return p1 + d * (p2 + d * (p3 + d * p4));
    };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            U8* const    to = r.row(y) + x * q.each;
            const double u = a[0] * (x + 0.5) + a[1] * (y + 0.5) + a[2], v = a[3] * (x + 0.5) + a[4] * (y + 0.5) + a[5];
            if (!(u >= 0.0 && u < q.w && v >= 0.0 && v < q.h)) {
                std::memcpy(to, fill.p, static_cast<size_t>(q.each));
                continue;
            }
            const double uu = u - 0.5, vv = v - 0.5, dx = uu - std::floor(uu), dy = vv - std::floor(vv);
            const int    i = static_cast<int>(std::floor(uu)), j = static_cast<int>(std::floor(vv));
            const auto   dot = [&](int ii, int jj, int e) { return static_cast<double>(from.row(std::clamp(jj, 0, q.h - 1))[std::clamp(ii, 0, q.w - 1) * q.each + e]); };
            for (int e = 0; e < q.each; ++e) {
                if (filter == 2) {
                    const double top = dot(i, j, e) * (1.0 - dx) + dot(i + 1, j, e) * dx, low = j + 1 >= 0 && j + 1 < q.h ? dot(i, j + 1, e) * (1.0 - dx) + dot(i + 1, j + 1, e) * dx : top;
                    to[e] = static_cast<U8>(top * (1.0 - dy) + low * dy);
                    continue;
                }
                double row[4];
                for (int k = 0; k < 4; ++k) row[k] = k > 0 && (j - 1 + k < 0 || j - 1 + k >= q.h) ? row[k - 1] : cubic(dot(i - 1, j - 1 + k, e), dot(i, j - 1 + k, e), dot(i + 1, j - 1 + k, e), dot(i + 2, j - 1 + k, e), dx);
                const double s = cubic(row[0], row[1], row[2], row[3], dy);
                to[e] = s <= 0.0 ? U8{0} : s >= 255.0 ? U8{255} : static_cast<U8>(s);
            }
        }
    if (q.each == 4) unveil(r);
    return give(c, std::move(r), (filter == 3 ? 30.0 : 10.0) * w * h * q.each);
}

// ---- Numbers about it ---------------------------------------------------------------------------------------------------------------------------------
Did histogram(Call& c) {  // histogram(bytes, w, h, each, mask or None)
    const Look             q    = lookIn(c);
    const Value* const     m    = c.get(4, nullptr);
    const Look             mask = m && !m->isNone() ? lookIn(c, 4, q.w, q.h, 1) : Look();
    const size_t           each = static_cast<size_t>(q.each);
    std::vector<long long> many(256 * each, 0);
    for (size_t k = 0; k < q.dots(); ++k)
        for (size_t e = 0; e < each && (!mask.p || mask.p[k]); ++e) ++many[256 * e + q.p[k * each + e]];
    std::vector<Value> all;
    for (long long n : many) all.push_back(Value::of(n));
    c.m.reckon(static_cast<double>(q.size()));
    return c.give(c.m.list(std::move(all)));
}
Did bounds(Call& c) {  // bounds(bytes, w, h, each): the box around all that is not 0 (of RGBA: that can be seen), or None
    const Look q = lookIn(c);
    int        x0 = q.w, y0 = q.h, x1 = -1, y1 = -1;
    for (int y = 0; y < q.h; ++y)
        for (int x = 0; x < q.w; ++x) {
            const U8* const p = q.row(y) + x * q.each;
            if (q.each == 4 ? p[3] == 0 : p[0] == 0 && (q.each == 1 || (p[1] == 0 && p[2] == 0))) continue;
            x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = y;
        }
    c.m.reckon(static_cast<double>(q.dots()));
    if (x1 < 0) return c.nothing();
    return c.give(c.m.list({Value::of(x0), Value::of(y0), Value::of(x1 + 1), Value::of(y1 + 1)}, Sort::Tuple));
}

template <NativeFn F>
Did safe(Call& c) {
    try {
        return F(c);
    } catch (const Wrong& w) {
        return c.raise(w.cls, w.text);
    }
}
const std::vector<Entry> kAll = {{"resize", safe<resize>, 0, 0}, {"reduce", safe<reduce>, 0, 0}, {"grey", safe<grey>, 0, 0}, {"dither", safe<dither>, 0, 0}, {"space", safe<space>, 0, 0}, {"bands", safe<bands>, 0, 0},
                                 {"join", safe<join>, 0, 0}, {"table", safe<table>, 0, 0}, {"kernel", safe<kernel>, 0, 0}, {"blur", safe<blur>, 0, 0}, {"sharpen", safe<sharpen>, 0, 0}, {"rank", safe<rank>, 0, 0},
                                 {"mix", safe<mix>, 0, 0}, {"paste", safe<paste>, 0, 0}, {"over", safe<over>, 0, 0}, {"affine", safe<affine>, 0, 0}, {"histogram", safe<histogram>, 0, 0}, {"bounds", safe<bounds>, 0, 0}};

}  // namespace

const std::vector<Entry>& pillowEntries() { return kAll; }

}  // namespace ckt
