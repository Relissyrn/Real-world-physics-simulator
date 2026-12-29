// =============================================================================
//  circuit/pictures.cpp  -  reads and writes the files of pictures
// =============================================================================
//  JPEG as ITU-T T.81 describes it, with the arithmetic of the library that nearly
//  everybody uses (libjpeg): so a picture becomes the same bytes here as there, and
//  the other way round. Read are the plain kind and the one that gets clearer
//  while it loads (progressive). PNG as the W3C describes it, BMP, PPM and PGM.
//  Files come from anywhere: nothing in them is taken for granted.
// =============================================================================
#include "pictures.hpp"
#include "packed.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace ckt {

namespace {

using U8  = unsigned char;
using U32 = std::uint32_t;

struct Damaged {
    std::string why;
};
[[noreturn]] void damaged(const char* why) { throw Damaged{why}; }

U8 bounded(int v) { return static_cast<U8>(v < 0 ? 0 : v > 255 ? 255 : v); }

// ---- JPEG: what both ways share --------------------------------------------------------------------------------------------------
const int kZigZag[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
                         35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
// Cosines, times 2^13.
constexpr int k0298 = 2446, k0390 = 3196, k0541 = 4433, k0765 = 6270, k0899 = 7373, k1175 = 9633, k1501 = 12299, k1847 = 15137, k1961 = 16069, k2053 = 16819, k2562 = 20995, k3072 = 25172;
int down(int v, int bits) { return (v + (1 << (bits - 1))) >> bits; }

// Eight numbers at a time: from a block of frequencies to brightnesses. 'bits': what is taken off again at the end.
template <int step> void back8(const int* in, int* out, int bits) {
    const int z2 = in[2 * step], z3 = in[6 * step], z1 = (z2 + z3) * k0541, a2 = z1 - z3 * k1847, a3 = z1 + z2 * k0765;
    const int a0 = (in[0] + in[4 * step]) * 8192, a1 = (in[0] - in[4 * step]) * 8192;
    const int e0 = a0 + a3, e3 = a0 - a3, e1 = a1 + a2, e2 = a1 - a2;
    int       t0 = in[7 * step], t1 = in[5 * step], t2 = in[3 * step], t3 = in[1 * step];
    const int s1 = -(t0 + t3) * k0899, s2 = -(t1 + t2) * k2562, s5 = (t0 + t2 + t1 + t3) * k1175, s3 = s5 - (t0 + t2) * k1961, s4 = s5 - (t1 + t3) * k0390;
    t0 = t0 * k0298 + s1 + s3, t1 = t1 * k2053 + s2 + s4, t2 = t2 * k3072 + s2 + s3, t3 = t3 * k1501 + s1 + s4;
    out[0] = down(e0 + t3, bits), out[7 * step] = down(e0 - t3, bits), out[1 * step] = down(e1 + t2, bits), out[6 * step] = down(e1 - t2, bits);
    out[2 * step] = down(e2 + t1, bits), out[5 * step] = down(e2 - t1, bits), out[3 * step] = down(e3 + t0, bits), out[4 * step] = down(e3 - t0, bits);
}
void backTo(const int* block, U8* at, size_t stride) {
    int t[64];
    for (int k = 0; k < 8; ++k) back8<8>(block + k, t + k, 11);
    for (int k = 0; k < 8; ++k, at += stride) {
        int row[8];
        back8<1>(t + 8 * k, row, 18);
        for (int i = 0; i < 8; ++i) at[i] = bounded(row[i] + 128);
    }
}
// And the other way: the result is 8 times as large as it should be.
template <int step> void over8(int* d, bool last) {
    const int t0 = d[0] + d[7 * step], t7 = d[0] - d[7 * step], t1 = d[1 * step] + d[6 * step], t6 = d[1 * step] - d[6 * step];
    const int t2 = d[2 * step] + d[5 * step], t5 = d[2 * step] - d[5 * step], t3 = d[3 * step] + d[4 * step], t4 = d[3 * step] - d[4 * step];
    const int e0 = t0 + t3, e3 = t0 - t3, e1 = t1 + t2, e2 = t1 - t2, bits = last ? 15 : 11;
    d[0] = last ? down(e0 + e1, 2) : (e0 + e1) * 4, d[4 * step] = last ? down(e0 - e1, 2) : (e0 - e1) * 4;
    const int z1 = (e2 + e3) * k0541;
    d[2 * step] = down(z1 + e3 * k0765, bits), d[6 * step] = down(z1 - e2 * k1847, bits);
    const int s1 = -(t4 + t7) * k0899, s2 = -(t5 + t6) * k2562, s5 = (t4 + t6 + t5 + t7) * k1175, s3 = s5 - (t4 + t6) * k1961, s4 = s5 - (t5 + t7) * k0390;
    d[7 * step] = down(t4 * k0298 + s1 + s3, bits), d[5 * step] = down(t5 * k2053 + s2 + s4, bits), d[3 * step] = down(t6 * k3072 + s2 + s3, bits), d[1 * step] = down(t7 * k1501 + s1 + s4, bits);
}

// ---- Reading a JPEG ----------------------------------------------------------------------------------------------------------------
struct Words {  // Huffman's: short words for what is frequent
    bool         there = false;
    U8           values[256] = {};
    int          first[18] = {}, last[18] = {}, from[18] = {};  // by length: the smallest and the largest word, and where their values begin
    std::int16_t quick[512] = {};                              // the first nine bits: length << 8 | value, or -1
    void         make(const U8* counts, const U8* v, size_t n) {
        std::copy(v, v + n, values);
        std::fill(std::begin(quick), std::end(quick), static_cast<std::int16_t>(-1));
        int code = 0, k = 0;
        for (int l = 1; l <= 16; ++l) {
            first[l] = code, from[l] = k;
            for (int i = 0; i < counts[l - 1]; ++i, ++code, ++k)
                if (l <= 9)
                    for (int q = code << (9 - l); q < (code + 1) << (9 - l) && q < 512; ++q) quick[q] = static_cast<std::int16_t>(l << 8 | values[k]);
            last[l] = code - 1;
            if (code > 1 << l) damaged("its code table is damaged");
            code <<= 1;
        }
        last[17] = 1 << 30, first[17] = 0, there = true;
    }
};
struct Plane {  // one of its three colours
    int                       id = 0, across = 1, along = 1, table = 0, dc = 0, ac = 0, was = 0;  // across, along: how many blocks of it in each unit
    int                       w = 0, h = 0, wide = 0, high = 0;   // dots that count; blocks that are kept
    std::vector<std::int16_t> numbers;                            // 64 for each block
    std::vector<U8>           dots;
    size_t                    stride() const { return static_cast<size_t>(wide) * 8; }
};

class Jpeg {
public:
    explicit Jpeg(const std::string& s) : s_(s) {}
    void read(Picture& p, bool grey) {
        at_ = 2;
        for (bool over = false; !over;) {
            const int m = marker();
            if (m == 0xd9) break;
            if (m >= 0xd0 && m <= 0xd7) continue;
            const size_t from = at_, size = static_cast<size_t>(two());
            if (size < 2 || from + size > s_.size()) {
                if (seen_) break;  // (its end is missing: what there is will do)
                damaged("it ends too early");
            }
            end_ = from + size;
            switch (m) {
                case 0xdb: tables(); break;
                case 0xc4: codes(); break;
                case 0xc0: case 0xc1: case 0xc2: frame(m == 0xc2); break;
                case 0xc3: case 0xc5: case 0xc6: case 0xc7: case 0xc9: case 0xca: case 0xcb: case 0xcd: case 0xce: case 0xcf: damaged("it is of a rare kind that cannot be read here");
                case 0xdd: rest_ = two(); break;
                case 0xee: if (size >= 14 && s_.compare(at_, 5, "Adobe") == 0) adobe_ = byte(at_ + 11); break;
                case 0xe1: exif(p); break;
                case 0xda: scan(), end_ = at_; break;
                default: break;
            }
            at_ = end_;
            if (at_ + 1 >= s_.size()) over = true;
        }
        if (planes_.empty() || !seen_) damaged("there is no picture in it");
        finish(p, grey);
    }

private:
    const std::string& s_;
    size_t             at_ = 0, end_ = 0;
    int                quant_[4][64] = {};
    Words              dc_[4], ac_[4];
    std::vector<Plane> planes_;
    int                w_ = 0, h_ = 0, most_ = 1, tall_ = 1, unitsX_ = 0, unitsY_ = 0, rest_ = 0, adobe_ = -1, run_ = 0;
    bool               clearer_ = false, seen_ = false;
    // bits
    U32                bits_ = 0;
    int                have_ = 0;
    bool               dry_  = false;

    int byte(size_t k) const { return k < s_.size() ? static_cast<U8>(s_[k]) : 0; }
    int two() { return at_ += 2, byte(at_ - 2) << 8 | byte(at_ - 1); }
    int marker() {
        while (at_ < s_.size() && byte(at_) != 0xff) ++at_;
        while (at_ < s_.size() && byte(at_) == 0xff) ++at_;
        return at_ < s_.size() ? byte(at_++) : 0xd9;
    }
    void exif(Picture& p) {  // only how it was held
        const size_t t = at_ + 6;
        if (s_.compare(at_, 6, std::string("Exif\0\0", 6)) != 0 || t + 8 > end_) return;
        const bool little = byte(t) == 'I';
        const auto num    = [&](size_t k, int n) {
            U32 v = 0;
            for (int i = 0; i < n; ++i) v = v << 8 | static_cast<U32>(byte(little ? k + static_cast<size_t>(n - 1 - i) : k + static_cast<size_t>(i)));
            return v;
        };
        const size_t dir = t + num(t + 4, 4);
        if (dir + 2 > end_ || dir < t) return;
        const size_t n = num(dir, 2);
        for (size_t k = 0; k < n && dir + 2 + 12 * (k + 1) <= end_; ++k)
            if (num(dir + 2 + 12 * k, 2) == 0x0112)
                if (const U32 v = num(dir + 2 + 12 * k + 8, 2); v >= 1 && v <= 8) p.held = static_cast<int>(v);
    }
    void tables() {
        while (at_ < end_) {
            const int k = byte(at_++), fine = k >> 4;
            if ((k & 15) > 3 || at_ + (fine ? 128u : 64u) > end_) damaged("a table is damaged");
            for (int i : kZigZag) quant_[k & 15][i] = fine ? two() : byte(at_++);
        }
    }
    void codes() {
        while (at_ + 17 <= end_) {
            const int k = byte(at_++);
            size_t    n = 0;
            U8        counts[16];
            for (U8& c : counts) c = static_cast<U8>(byte(at_++)), n += c;
            if ((k & 15) > 3 || (k >> 4) > 1 || n > 256 || at_ + n > end_) damaged("a code table is damaged");
            (k >> 4 ? ac_ : dc_)[k & 15].make(counts, reinterpret_cast<const U8*>(s_.data()) + at_, n);
            at_ += n;
        }
    }
    void frame(bool clearer) {
        if (!planes_.empty() || at_ + 6 > end_) damaged("its head is damaged");
        clearer_ = clearer;
        if (byte(at_++) != 8) damaged("its colours have more than 8 bits, which cannot be read here");
        h_ = two(), w_ = two();
        const int n = byte(at_++);
        if (w_ < 1 || h_ < 1 || static_cast<long long>(w_) * h_ > kMostDots || (n != 1 && n != 3) || at_ + static_cast<size_t>(3 * n) > end_) damaged(n == 4 ? "it is made for printing (four colours), which cannot be read here" : "its head is damaged");
        for (int k = 0; k < n; ++k) {
            Plane p;
            p.id = byte(at_), p.across = byte(at_ + 1) >> 4, p.along = byte(at_ + 1) & 15, p.table = byte(at_ + 2) & 3, at_ += 3;
            if (p.across < 1 || p.across > 4 || p.along < 1 || p.along > 4) damaged("its head is damaged");
            most_ = std::max(most_, p.across), tall_ = std::max(tall_, p.along);
            planes_.push_back(p);
        }
        if (n == 1) most_ = tall_ = planes_[0].across = planes_[0].along = 1;
        unitsX_ = (w_ + 8 * most_ - 1) / (8 * most_), unitsY_ = (h_ + 8 * tall_ - 1) / (8 * tall_);
        for (Plane& p : planes_) {
            p.w = (w_ * p.across + most_ - 1) / most_, p.h = (h_ * p.along + tall_ - 1) / tall_;
            p.wide = unitsX_ * p.across, p.high = unitsY_ * p.along;
            p.numbers.assign(static_cast<size_t>(p.wide) * static_cast<size_t>(p.high) * 64, 0);
        }
    }

    // ---- Bits
    void fill() {
        while (have_ <= 24) {
            int b = 0;
            if (!dry_ && at_ < s_.size()) {
                b = byte(at_);
                if (b == 0xff) {
                    if (byte(at_ + 1) == 0) at_ += 2;
                    else dry_ = true, b = 0;  // (a marker: there is nothing more before it)
                } else ++at_;
            } else dry_ = true;
            bits_ |= static_cast<U32>(b) << (24 - have_), have_ += 8;
        }
    }
    int get(int n) {
        if (n == 0) return 0;
        if (have_ < n) fill();
        const int v = static_cast<int>(bits_ >> (32 - n));
        bits_ <<= n, have_ -= n;
        return v;
    }
    int word(const Words& c) {
        if (have_ < 16) fill();
        if (const int q = c.quick[bits_ >> 23]; q >= 0) {
            bits_ <<= q >> 8, have_ -= q >> 8;
            return q & 255;
        }
        for (int l = 10; l <= 16; ++l)
            if (const int v = static_cast<int>(bits_ >> (32 - l)); v <= c.last[l] && v >= c.first[l]) {
                bits_ <<= l, have_ -= l;
                return c.values[(c.from[l] + v - c.first[l]) & 255];
            }
        if (dry_) return bits_ = 0, have_ = 0, 0;
        damaged("its data are damaged");
    }
    static int signedBy(int v, int n) { return n && v < 1 << (n - 1) ? v - (1 << n) + 1 : v; }

    // ---- A scan: blocks after blocks
    int start_ = 0, stop_ = 63, high_ = 0, low_ = 0;
    void block(Plane& p, std::int16_t* b) {
        const Words &d = dc_[p.dc], &a = ac_[p.ac];
        if (!clearer_) {
            const int n = word(d) & 15;
            p.was += signedBy(get(n), n), b[0] = static_cast<std::int16_t>(p.was);
            for (int k = 1; k < 64; ++k) {
                const int rs = word(a), s = rs & 15;
                if (!s) {
                    if (rs != 0xf0) break;
                    k += 15;
                    continue;
                }
                k += rs >> 4;
                const int v = signedBy(get(s), s);
                if (k < 64) b[kZigZag[k]] = static_cast<std::int16_t>(v);
            }
        } else if (start_ == 0) {
            if (high_) {
                if (get(1)) b[0] = static_cast<std::int16_t>(b[0] | 1 << low_);
            } else {
                const int n = word(d) & 15;
                p.was += signedBy(get(n), n), b[0] = static_cast<std::int16_t>(p.was * (1 << low_));
            }
        } else if (!high_) {  // frequencies for the first time
            if (run_ > 0) return void(--run_);
            for (int k = start_; k <= stop_; ++k) {
                const int rs = word(a), r = rs >> 4, s = rs & 15;
                if (!s) {
                    if (r < 15) {
                        run_ = (1 << r) - 1 + get(r);
                        break;
                    }
                    k += 15;
                    continue;
                }
                k += r;
                const int v = signedBy(get(s), s);
                if (k < 64) b[kZigZag[k]] = static_cast<std::int16_t>(v * (1 << low_));
            }
        } else {  // one bit more for each
            const int plus = 1 << low_, minus = -(1 << low_);
            int       k    = start_;
            const auto better = [&](std::int16_t& v) {
                if (get(1) && !(v & plus)) v = static_cast<std::int16_t>(v + (v >= 0 ? plus : minus));
            };
            if (run_ == 0) {
                for (; k <= stop_; ++k) {
                    const int rs = word(a);
                    int       r = rs >> 4, v = 0;
                    if (rs & 15) v = get(1) ? plus : minus;
                    else if (r < 15) {
                        run_ = (1 << r) + get(r);
                        break;
                    }
                    for (; k <= stop_; ++k) {
                        std::int16_t& at = b[kZigZag[k]];
                        if (at) better(at);
                        else if (r-- == 0) {
                            if (v) at = static_cast<std::int16_t>(v);
                            break;
                        }
                    }
                    if (dry_ && have_ <= 0) return;
                }
            }
            if (run_ > 0) {
                for (; k <= stop_; ++k)
                    if (std::int16_t& at = b[kZigZag[k]]; at) better(at);
                --run_;
            }
        }
    }
    void scan() {
        const int n = byte(at_++);
        if (planes_.empty() || n < 1 || n > 4 || at_ + static_cast<size_t>(2 * n) + 3 > end_) damaged("a part of it is damaged");
        std::vector<Plane*> now;
        for (int k = 0; k < n; ++k, at_ += 2) {
            Plane* which = nullptr;
            for (Plane& p : planes_)
                if (p.id == byte(at_)) which = &p;
            if (!which || std::find(now.begin(), now.end(), which) != now.end()) damaged("a part of it is damaged");
            which->dc = byte(at_ + 1) >> 4 & 3, which->ac = byte(at_ + 1) & 3;
            now.push_back(which);
        }
        start_ = byte(at_), stop_ = byte(at_ + 1), high_ = byte(at_ + 2) >> 4, low_ = byte(at_ + 2) & 15;
        if (!clearer_) start_ = 0, stop_ = 63, high_ = low_ = 0;
        if (start_ > stop_ || stop_ > 63 || low_ > 13 || (start_ > 0 && n > 1)) damaged("a part of it is damaged");
        for (const Plane* p : now)
            if ((start_ == 0 && !high_ && !dc_[p->dc].there) || (stop_ > 0 && (start_ > 0 || !clearer_) && !ac_[p->ac].there)) damaged("a code table is missing");
        at_ = end_, seen_ = true;
        begin();
        Plane&    f     = *now[0];
        const int wide  = n == 1 ? (f.w + 7) / 8 : unitsX_, high = n == 1 ? (f.h + 7) / 8 : unitsY_;
        int       left  = rest_;
        for (int y = 0; y < high; ++y)
            for (int x = 0; x < wide; ++x) {
                if (rest_ && left-- == 0) {  // here it begins anew: what is damaged before does no harm behind
                    const size_t from = at_;
                    int          m    = marker();
                    if (m < 0xd0 || m > 0xd7) at_ = from;
                    begin(), left = rest_ - 1;
                }
                if (dry_ && have_ <= 0) return;  // (the rest is missing)
                if (n == 1) block(f, &f.numbers[(static_cast<size_t>(y) * static_cast<size_t>(f.wide) + static_cast<size_t>(x)) * 64]);
                else
                    for (Plane* p : now)
                        for (int j = 0; j < p->along; ++j)
                            for (int i = 0; i < p->across; ++i) block(*p, &p->numbers[(static_cast<size_t>(y * p->along + j) * static_cast<size_t>(p->wide) + static_cast<size_t>(x * p->across + i)) * 64]);
            }
    }
    void begin() {
        bits_ = 0, have_ = 0, dry_ = false, run_ = 0;
        for (Plane& p : planes_) p.was = 0;
    }

    // ---- From numbers to dots
    // As large as the whole picture: between two dots lies what is between them.
    std::vector<U8> spread(const Plane& p) const {
        const size_t W = static_cast<size_t>(w_) + 8, w = static_cast<size_t>(p.w), h = static_cast<size_t>(p.h), H = static_cast<size_t>(h_);
        const int    ax = most_ / p.across, ay = tall_ / p.along;
        std::vector<U8> r(W * H);
        const auto   from = [&](size_t y) { return p.dots.data() + std::min(y, h - 1) * p.stride(); };
        const bool   even = most_ % p.across == 0 && tall_ % p.along == 0;
        if (even && ax == 1 && ay == 1) {
            for (size_t y = 0; y < H; ++y) std::copy(from(y), from(y) + w, &r[y * W]);
        } else if (even && ax == 2 && ay == 1 && w > 2) {
            for (size_t y = 0; y < H; ++y) {
                const U8* in  = from(y);
                U8*       out = &r[y * W];
                for (size_t x = 0; x < w; ++x) {
                    const int v = in[x] * 3;
                    out[2 * x]     = static_cast<U8>(x == 0 ? in[0] : (v + in[x - 1] + 1) >> 2);
                    out[2 * x + 1] = static_cast<U8>(x + 1 == w ? in[x] : (v + in[x + 1] + 2) >> 2);
                }
            }
        } else if (even && ax == 2 && ay == 2 && w > 2) {
            std::vector<int> sum(w);
            for (size_t y = 0; y < H; ++y) {
                const size_t   row = y / 2;
                const U8 *const a = from(row), *const b = y & 1 ? from(row + 1) : from(row ? row - 1 : 0);
                for (size_t x = 0; x < w; ++x) sum[x] = a[x] * 3 + b[x];
                U8* out = &r[y * W];
                for (size_t x = 0; x < w; ++x) {
                    out[2 * x]     = static_cast<U8>(((x == 0 ? sum[0] * 4 : sum[x] * 3 + sum[x - 1]) + 8) >> 4);
                    out[2 * x + 1] = static_cast<U8>(((x + 1 == w ? sum[x] * 4 : sum[x] * 3 + sum[x + 1]) + 7) >> 4);
                }
            }
        } else if (even && ax == 1 && ay == 2) {
            for (size_t y = 0; y < H; ++y) {
                const size_t   row = y / 2;
                const U8 *const a = from(row), *const b = y & 1 ? from(row + 1) : from(row ? row - 1 : 0);
                for (size_t x = 0; x < w; ++x) r[y * W + x] = static_cast<U8>((a[x] * 3 + b[x] + (y & 1 ? 2 : 1)) >> 2);
            }
        } else {
            for (size_t y = 0; y < H; ++y)
                for (size_t x = 0; x < static_cast<size_t>(w_); ++x) r[y * W + x] = from(y * static_cast<size_t>(p.along) / static_cast<size_t>(tall_))[std::min(w - 1, x * static_cast<size_t>(p.across) / static_cast<size_t>(most_))];
        }
        return r;
    }
    void finish(Picture& p, bool grey) {
        for (Plane& q : planes_) {
            if (grey && &q != &planes_[0]) break;
            q.dots.resize(q.stride() * static_cast<size_t>(q.high) * 8);
            const int* const by = quant_[q.table];
            int              b[64];
            for (int y = 0; y < q.high; ++y)
                for (int x = 0; x < q.wide; ++x) {
                    const std::int16_t* n = &q.numbers[(static_cast<size_t>(y) * static_cast<size_t>(q.wide) + static_cast<size_t>(x)) * 64];
                    for (int k = 0; k < 64; ++k) b[k] = std::clamp(n[k] * by[k], -65536, 65535);
                    backTo(b, &q.dots[static_cast<size_t>(y) * 8 * q.stride() + static_cast<size_t>(x) * 8], q.stride());
                }
            std::vector<std::int16_t>().swap(q.numbers);
        }
        const int    held = p.held;
        const size_t W    = static_cast<size_t>(w_) + 8;
        const bool   plain = planes_.size() == 3 && (adobe_ == 0 || (adobe_ < 0 && planes_[0].id == 'R' && planes_[1].id == 'G' && planes_[2].id == 'B'));  // (its colours are not mixed)
        p      = Picture(w_, h_, planes_.size() == 1 || grey ? 1 : 3);
        p.held = held;
        const std::vector<U8> a = spread(planes_[0]);
        if (p.each == 1) {
            for (int y = 0; y < h_; ++y) std::copy(&a[static_cast<size_t>(y) * W], &a[static_cast<size_t>(y) * W] + w_, p.row(y));
            if (grey && plain && planes_.size() == 3) damaged("its colours cannot be read as grey here");
            return;
        }
        const std::vector<U8> b = spread(planes_[1]), c = spread(planes_[2]);
        for (int y = 0; y < h_; ++y) {
            U8*          out = p.row(y);
            const size_t k   = static_cast<size_t>(y) * W;
            for (size_t x = k; x < k + static_cast<size_t>(w_); ++x, out += 3) {
                if (plain) {
                    out[0] = a[x], out[1] = b[x], out[2] = c[x];
                    continue;
                }
                const int cb = b[x] - 128, cr = c[x] - 128;
                out[0] = bounded(a[x] + ((91881 * cr + 32768) >> 16));
                out[1] = bounded(a[x] + ((-22554 * cb - 46802 * cr + 32768) >> 16));
                out[2] = bounded(a[x] + ((116130 * cb + 32768) >> 16));
            }
        }
    }
};

// ---- Writing a JPEG ----------------------------------------------------------------------------------------------------------------
const U8 kLight[64] = {16, 11, 10, 16, 24,  40,  51,  61,  12, 12, 14, 19, 26,  58,  60,  55,  14, 13, 16, 24, 40,  57,  69,  56,  14, 17, 22, 29, 51,  87,  80,  62,
                       18, 22, 37, 56, 68,  109, 103, 77,  24, 35, 55, 64, 81,  104, 113, 92,  49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99};
const U8 kColour[64] = {17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99, 24, 26, 56, 99, 99, 99, 99, 99, 47, 66, 99, 99, 99, 99, 99, 99,
                        99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99};
struct Code {
    std::vector<U8> counts, values;
};
const Code kCodes[4] = {
    {{0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0}, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}},
    {{0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d},
     {0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0,
      0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49,
      0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89,
      0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5,
      0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8,
      0xf9, 0xfa}},
    {{0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0}, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}},
    {{0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77},
     {0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71, 0x13, 0x22, 0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33, 0x52, 0xf0,
      0x15, 0x62, 0x72, 0xd1, 0x0a, 0x16, 0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48,
      0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87,
      0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3,
      0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8,
      0xf9, 0xfa}}};

class Bits {  // the first bit of a byte is its highest
public:
    explicit Bits(std::string& to) : to_(to) {}
    void put(U32 v, int n) {
        have_ += n, bits_ |= static_cast<std::uint64_t>(v) << (64 - have_);
        while (have_ >= 8) {
            const char c = static_cast<char>(bits_ >> 56);
            to_ += c, bits_ <<= 8, have_ -= 8;
            if (static_cast<U8>(c) == 0xff) to_ += '\0';
        }
    }
    void end() {
        if (have_) put((1u << (8 - have_)) - 1, 8 - have_);
    }

private:
    std::string&  to_;
    std::uint64_t bits_ = 0;
    int           have_ = 0;
};

// ---- PNG -----------------------------------------------------------------------------------------------------------------------------
U32 crcOf(const char* p, size_t n, U32 c = 0) {
    static const std::array<U32, 256> kTable = [] {
        std::array<U32, 256> t{};
        for (U32 k = 0; k < 256; ++k) {
            U32 v = k;
            for (int i = 0; i < 8; ++i) v = v & 1 ? v >> 1 ^ 0xedb88320u : v >> 1;
            t[k] = v;
        }
        return t;
    }();
    c = ~c;
    for (size_t k = 0; k < n; ++k) c = kTable[(c ^ static_cast<U8>(p[k])) & 255] ^ c >> 8;
    return ~c;
}
U32  big4(const std::string& s, size_t k) { return static_cast<U32>(static_cast<U8>(s[k])) << 24 | static_cast<U32>(static_cast<U8>(s[k + 1])) << 16 | static_cast<U32>(static_cast<U8>(s[k + 2])) << 8 | static_cast<U8>(s[k + 3]); }
void put4(std::string& s, U32 v) { for (int k = 24; k >= 0; k -= 8) s += static_cast<char>(v >> k & 255); }

int nearestOf(int a, int b, int c) {  // Paeth's
    const int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}
void readPng(const std::string& s, Picture& to) {
    int         w = 0, h = 0, depth = 0, kind = -1, woven = 0;
    std::string packed, colours, solid;
    for (size_t at = 8; at + 12 <= s.size();) {
        const size_t      n    = big4(s, at);
        const std::string name = s.substr(at + 4, 4);
        if (n > s.size() - at - 12) damaged("it ends too early");
        const size_t d = at + 8;
        if (name == "IHDR" && n >= 13) {
            const U32 a = big4(s, d), b = big4(s, d + 4);
            if (a < 1 || b < 1 || a > 65535 || b > 65535 || static_cast<long long>(a) * b > kMostDots) damaged("its size is damaged, or too large");
            w = static_cast<int>(a), h = static_cast<int>(b), depth = static_cast<U8>(s[d + 8]), kind = static_cast<U8>(s[d + 9]), woven = static_cast<U8>(s[d + 12]);
        } else if (name == "PLTE") colours = s.substr(d, n);
        else if (name == "tRNS") solid = s.substr(d, n);
        else if (name == "IDAT") packed.append(s, d, n);
        else if (name == "IEND") break;
        at = d + n + 4;
    }
    const int parts = kind == 0 || kind == 3 ? 1 : kind == 2 ? 3 : kind == 4 ? 2 : kind == 6 ? 4 : 0;
    if (!parts || !w || (depth != 8 && depth != 16 && !(parts == 1 && (depth == 1 || depth == 2 || depth == 4))) || (kind == 3 && (depth == 16 || colours.size() < 3))) damaged("its head is damaged");
    const int  each  = kind == 0 ? 1 : kind == 2 ? 3 : kind == 3 ? (solid.empty() ? 3 : 4) : 4;
    to = Picture(w, h, each);
    const auto wide  = [&](int dots) { return (static_cast<size_t>(dots) * static_cast<size_t>(parts * depth) + 7) / 8; };
    static const int kX[7] = {0, 4, 0, 2, 0, 1, 0}, kY[7] = {0, 0, 4, 0, 2, 0, 1}, kDx[7] = {8, 8, 4, 4, 2, 2, 1}, kDy[7] = {8, 8, 8, 4, 4, 2, 2};
    size_t most = 0;
    for (int pass = 0; pass < (woven ? 7 : 1); ++pass) {
        const int a = woven ? (w - kX[pass] + kDx[pass] - 1) / kDx[pass] : w, b = woven ? (h - kY[pass] + kDy[pass] - 1) / kDy[pass] : h;
        if (a > 0 && b > 0) most += (wide(a) + 1) * static_cast<size_t>(b);
    }
    std::string raw;
    if (packed.size() < 6 || !inflate(packed, 2, raw, most) || raw.size() < most) damaged("its data are damaged");
    const size_t step = std::max<size_t>(1, static_cast<size_t>(parts * depth) / 8);
    size_t       from = 0;
    for (int pass = 0; pass < (woven ? 7 : 1); ++pass) {
        const int a = woven ? (w - kX[pass] + kDx[pass] - 1) / kDx[pass] : w, b = woven ? (h - kY[pass] + kDy[pass] - 1) / kDy[pass] : h;
        if (a <= 0 || b <= 0) continue;
        const size_t n = wide(a);
        for (int y = 0; y < b; ++y, from += n + 1) {
            U8* const       row = reinterpret_cast<U8*>(&raw[from + 1]);
            const U8* const up  = y ? row - n - 1 : nullptr;
            const int       how = static_cast<U8>(raw[from]);
            if (how > 4) damaged("its data are damaged");
            for (size_t k = 0; k < n; ++k) {
                const int left = k >= step ? row[k - step] : 0, above = up ? up[k] : 0, corner = up && k >= step ? up[k - step] : 0;
                row[k] = static_cast<U8>(row[k] + (how == 1 ? left : how == 2 ? above : how == 3 ? (left + above) / 2 : how == 4 ? nearestOf(left, above, corner) : 0));
            }
            U8* const line = to.row(woven ? kY[pass] + y * kDy[pass] : y);
            for (int x = 0; x < a; ++x) {
                U8* const at = line + (woven ? kX[pass] + x * kDx[pass] : x) * each;
                const auto part = [&](int k) { return depth == 16 ? row[static_cast<size_t>(x * parts + k) * 2] : row[static_cast<size_t>(x * parts + k)]; };
                if (depth < 8) {
                    const int v = row[static_cast<size_t>(x * depth) / 8] >> (8 - depth - x * depth % 8) & ((1 << depth) - 1);
                    if (kind == 0) at[0] = static_cast<U8>(v * 255 / ((1 << depth) - 1));
                    else {
                        for (size_t k = 0; k < 3; ++k) at[k] = static_cast<size_t>(v) * 3 + k < colours.size() ? static_cast<U8>(colours[static_cast<size_t>(v) * 3 + k]) : U8{0};
                        if (each == 4) at[3] = static_cast<size_t>(v) < solid.size() ? static_cast<U8>(solid[static_cast<size_t>(v)]) : U8{255};
                    }
                } else if (kind == 3) {
                    const size_t v = part(0);
                    for (size_t k = 0; k < 3; ++k) at[k] = v * 3 + k < colours.size() ? static_cast<U8>(colours[v * 3 + k]) : U8{0};
                    if (each == 4) at[3] = v < solid.size() ? static_cast<U8>(solid[v]) : U8{255};
                } else if (kind == 4) at[0] = at[1] = at[2] = part(0), at[3] = part(1);
                else
                    for (int k = 0; k < parts; ++k) at[k] = part(k);
            }
        }
    }
}

// ---- BMP, PPM, PGM -------------------------------------------------------------------------------------------------------------------
void readBmp(const std::string& s, Picture& to) {
    const auto num = [&](size_t k, int n) {
        U32 v = 0;
        for (int i = n - 1; i >= 0; --i) v = v << 8 | (k + static_cast<size_t>(i) < s.size() ? static_cast<U8>(s[k + static_cast<size_t>(i)]) : 0u);
        return v;
    };
    const int  w = static_cast<int>(num(18, 4)), h0 = static_cast<int>(num(22, 4)), bits = static_cast<int>(num(28, 2)), how = static_cast<int>(num(30, 4));
    const long long h = std::abs(static_cast<long long>(h0));
    if (s.size() < 54 || w < 1 || h < 1 || w > 65535 || h > 65535 || w * h > kMostDots) damaged("its size is damaged, or too large");
    if ((bits != 8 && bits != 24 && bits != 32) || (how != 0 && !(how == 3 && bits == 32))) damaged("it is of a rare kind that cannot be read here");
    const size_t from = num(10, 4), n = (static_cast<size_t>(w) * static_cast<size_t>(bits / 8) + 3) / 4 * 4, table = 14 + num(14, 4);
    if (from > s.size() || n * static_cast<size_t>(h) > s.size() - from) damaged("it ends too early");
    bool grey = bits == 8;  // (each colour is as bright as its number says)
    for (size_t k = 0; k < 256 && grey; ++k)
        for (size_t i = 0; i < 3; ++i) grey = grey && (table + 4 * k + 4 > from || num(table + 4 * k + i, 1) == k);
    to = Picture(w, static_cast<int>(h), grey ? 1 : 3);
    for (int y = 0; y < to.h; ++y) {
        const U8* in  = reinterpret_cast<const U8*>(s.data()) + from + n * static_cast<size_t>(h0 > 0 ? to.h - 1 - y : y);
        U8*       out = to.row(y);
        for (int x = 0; x < w; ++x, out += to.each) {
            if (grey) out[0] = in[x];
            else if (bits == 8) {
                const size_t k = table + static_cast<size_t>(in[x]) * 4;
                for (size_t i = 0; i < 3; ++i) out[i] = static_cast<U8>(num(k + 2 - i, 1));
            } else {
                const U8* p = in + x * bits / 8;
                out[0] = p[2], out[1] = p[1], out[2] = p[0];
            }
        }
    }
}
void readPpm(const std::string& s, Picture& to) {
    size_t     at  = 2;
    const auto num = [&] {
        while (at < s.size() && (s[at] == ' ' || s[at] == '\n' || s[at] == '\r' || s[at] == '\t' || s[at] == '#'))
            if (s[at] == '#') while (at < s.size() && s[at] != '\n') ++at;
            else ++at;
        int v = 0;
        for (; at < s.size() && s[at] >= '0' && s[at] <= '9' && v < 100000; ++at) v = v * 10 + s[at] - '0';
        return v;
    };
    const int w = num(), h = num(), most = num(), each = s[1] == '6' ? 3 : 1;
    ++at;
    if (w < 1 || h < 1 || w > 65535 || h > 65535 || static_cast<long long>(w) * h > kMostDots || most < 1 || most > 255) damaged("its head is damaged");
    to = Picture(w, h, each);
    if (at > s.size() || to.dots.size() > s.size() - at) damaged("it ends too early");
    for (size_t k = 0; k < to.dots.size(); ++k) to.dots[k] = static_cast<U8>(most == 255 ? static_cast<U8>(s[at + k]) : static_cast<U8>(s[at + k]) * 255 / most);
}

}  // namespace

const char* pictureKind(const std::string& s) {
    if (s.size() > 4 && s.compare(0, 3, "\xff\xd8\xff") == 0) return "JPEG";
    if (s.size() > 8 && s.compare(0, 8, "\x89PNG\r\n\x1a\n") == 0) return "PNG";
    if (s.size() > 26 && s[0] == 'B' && s[1] == 'M') return "BMP";
    if (s.size() > 8 && s[0] == 'P' && (s[1] == '5' || s[1] == '6') && (s[2] == '\n' || s[2] == ' ' || s[2] == '\r' || s[2] == '\t')) return "PPM";
    return "";
}

bool readPicture(const std::string& file, Picture& to, std::string& why, bool grey) {
    const std::string kind = pictureKind(file);
    to                     = Picture();
    try {
        if (kind == "JPEG") Jpeg(file).read(to, grey);
        else if (kind == "PNG") readPng(file, to);
        else if (kind == "BMP") readBmp(file, to);
        else if (kind == "PPM") readPpm(file, to);
        else damaged("it is no picture that can be read here (.jpg, .png, .bmp, .ppm)");
    } catch (const Damaged& d) {
        return why = d.why, to = Picture(), false;
    }
    if (grey && to.each != 1) to = withEach(to, 1);
    return true;
}

std::string jpegOf(const Picture& p, int quality, bool fine) {
    if (p.w < 1 || p.h < 1 || p.w > 65500 || p.h > 65500) return "";
    const bool colour = p.each > 1;
    quality           = std::clamp(quality, 1, 100);
    const int scale   = quality < 50 ? 5000 / quality : 200 - 2 * quality;
    int       by[2][64];
    for (int k = 0; k < 64; ++k) by[0][k] = std::clamp((kLight[k] * scale + 50) / 100, 1, 255), by[1][k] = std::clamp((kColour[k] * scale + 50) / 100, 1, 255);
    std::string r("\xff\xd8\xff\xe0\0\x10JFIF\0\1\1\0\0\1\0\1\0\0", 20);
    const auto  head = [&](int mark, size_t n) { r += '\xff', r += static_cast<char>(mark), r += static_cast<char>((n + 2) >> 8), r += static_cast<char>((n + 2) & 255); };
    for (int t = 0; t < (colour ? 2 : 1); ++t) {
        head(0xdb, 65), r += static_cast<char>(t);
        for (int k : kZigZag) r += static_cast<char>(by[t][k]);
    }
    const int parts = colour ? 3 : 1, across = colour && !fine ? 2 : 1;
    head(0xc0, static_cast<size_t>(6 + 3 * parts));
    for (int v : {8, p.h >> 8, p.h & 255, p.w >> 8, p.w & 255, parts}) r += static_cast<char>(v);
    for (int k = 0; k < parts; ++k)
        for (int v : {k + 1, k == 0 ? across << 4 | across : 0x11, k ? 1 : 0}) r += static_cast<char>(v);
    struct Word {
        U32 code = 0;
        int n    = 0;
    };
    std::vector<Word> words[4];
    for (int t = 0; t < (colour ? 4 : 2); ++t) {
        head(0xc4, 17 + kCodes[t].values.size()), r += static_cast<char>((t & 1) << 4 | t >> 1);
        words[t].resize(256);
        U32    code = 0;
        size_t k    = 0;
        for (size_t l = 0; l < 16; ++l, code <<= 1) {
            r += static_cast<char>(kCodes[t].counts[l]);
            for (int i = 0; i < kCodes[t].counts[l]; ++i) words[t][kCodes[t].values[k++]] = {code++, static_cast<int>(l) + 1};
        }
        for (U8 v : kCodes[t].values) r += static_cast<char>(v);
    }
    head(0xda, static_cast<size_t>(4 + 2 * parts)), r += static_cast<char>(parts);
    for (int k = 0; k < parts; ++k) r += static_cast<char>(k + 1), r += static_cast<char>(k ? 0x11 : 0);
    r += '\0', r += '\x3f', r += '\0';

    // Its colours, apart: how bright, how blue, how red. The last dots go on beyond the edge.
    const int             unit = 8 * across, W = (p.w + unit - 1) / unit * unit, H = (p.h + unit - 1) / unit * unit;
    const size_t          stride = static_cast<size_t>(W);
    std::vector<U8>       plane[3];
    for (int k = 0; k < parts; ++k) plane[k].resize(stride * static_cast<size_t>(H));
    for (int y = 0; y < H; ++y) {
        const U8*    in = p.row(std::min(y, p.h - 1));
        const size_t at = static_cast<size_t>(y) * stride;
        for (int x = 0; x < W; ++x) {
            const U8* q = in + std::min(x, p.w - 1) * p.each;
            const size_t k = at + static_cast<size_t>(x);
            if (!colour) {
                plane[0][k] = q[0];
                continue;
            }
            const int R = q[0], G = q[1], B = q[2];
            plane[0][k] = static_cast<U8>((19595 * R + 38470 * G + 7471 * B + 32768) >> 16);
            plane[1][k] = static_cast<U8>((-11059 * R - 21709 * G + 32768 * B + (128 << 16) + 32767) >> 16);
            plane[2][k] = static_cast<U8>((32768 * R - 27439 * G - 5329 * B + (128 << 16) + 32767) >> 16);
        }
    }
    size_t half = stride;
    if (across == 2) {  // one of these two for four dots
        half = stride / 2;
        const size_t rows = static_cast<size_t>(p.h + 1) / 2;  // (below them the last of these goes on)
        for (int k = 1; k < 3; ++k) {
            std::vector<U8> q(half * static_cast<size_t>(H) / 2);
            for (size_t y = 0; y < static_cast<size_t>(H) / 2; ++y)
                for (size_t x = 0; x < half; ++x) {
                    const U8* a = &plane[k][2 * std::min(y, rows - 1) * stride + 2 * x];
                    q[y * half + x] = static_cast<U8>((a[0] + a[1] + a[stride] + a[stride + 1] + (x & 1 ? 2 : 1)) >> 2);
                }
            plane[k].swap(q);
        }
    }
    Bits bits(r);
    int  was[3] = {};
    const auto block = [&](int which, size_t x, size_t y) {
        const size_t s = which ? half : stride;
        const std::vector<Word>&dc = words[which ? 2 : 0], &ac = words[which ? 3 : 1];
        if (!which && (x >= static_cast<size_t>(p.w) || y >= static_cast<size_t>(p.h))) return bits.put(dc[0].code, dc[0].n), bits.put(ac[0].code, ac[0].n);  // (beyond the picture: as the one before)
        const U8*    a = &plane[which][y * s + x];
        int          d[64];
        for (size_t j = 0; j < 8; ++j)
            for (size_t i = 0; i < 8; ++i) d[8 * j + i] = a[j * s + i] - 128;
        for (int k = 0; k < 8; ++k) over8<1>(d + 8 * k, false);
        for (int k = 0; k < 8; ++k) over8<8>(d + k, true);
        const int* const q = by[which ? 1 : 0];
        int              v[64];
        for (int k = 0; k < 64; ++k) {
            const int at = kZigZag[k], full = q[at] * 8, size = (std::abs(d[at]) + full / 2) / full;
            v[k] = d[at] < 0 ? -size : size;
        }
        const auto say = [&](const std::vector<Word>& w, int before, int x2) {
            int n = 0;
            for (int m = std::abs(x2); m; m >>= 1) ++n;
            const Word& c = w[static_cast<size_t>(before << 4 | n)];
            bits.put(c.code, c.n);
            if (n) bits.put(static_cast<U32>(x2 < 0 ? x2 + (1 << n) - 1 : x2), n);
        };
        say(dc, 0, v[0] - was[which]), was[which] = v[0];
        int none = 0;
        for (int k = 1; k < 64; ++k) {
            if (!v[k]) {
                ++none;
                continue;
            }
            for (; none > 15; none -= 16) bits.put(ac[0xf0].code, ac[0xf0].n);
            say(ac, none, v[k]), none = 0;
        }
        if (none) bits.put(ac[0].code, ac[0].n);
    };
    for (size_t y = 0; y < static_cast<size_t>(H / unit); ++y)
        for (size_t x = 0; x < static_cast<size_t>(W / unit); ++x) {
            const size_t n = static_cast<size_t>(across);
            for (size_t j = 0; j < n; ++j)
                for (size_t i = 0; i < n; ++i) block(0, (x * n + i) * 8, (y * n + j) * 8);
            for (int k = 1; k < parts; ++k) block(k, x * 8, y * 8);
        }
    bits.end();
    return r += "\xff\xd9", r;
}

std::string pngOf(const Picture& p) {
    std::string r("\x89PNG\r\n\x1a\n", 8);
    const auto  chunk = [&](const char* name, const std::string& d) {
        put4(r, static_cast<U32>(d.size()));
        const std::string all = name + d;
        r += all, put4(r, crcOf(all.data(), all.size()));
    };
    std::string head;
    put4(head, static_cast<U32>(p.w)), put4(head, static_cast<U32>(p.h));
    for (int v : {8, p.each == 1 ? 0 : p.each == 3 ? 2 : 6, 0, 0, 0}) head += static_cast<char>(v);
    chunk("IHDR", head);
    std::string  raw;
    const size_t n = static_cast<size_t>(p.w) * static_cast<size_t>(p.each), step = static_cast<size_t>(p.each);
    raw.reserve((n + 1) * static_cast<size_t>(p.h));
    for (int y = 0; y < p.h; ++y) {  // each row as what it differs from the one above, or from its own dots before
        const U8 *row = p.row(y), *up = y ? p.row(y - 1) : nullptr;
        long long a = 0, b = 0;
        for (size_t k = step; k < n; ++k) a += std::abs(static_cast<signed char>(row[k] - row[k - step])), b += up ? std::abs(static_cast<signed char>(row[k] - up[k])) : 256;
        const bool above = b <= a;
        raw += static_cast<char>(above ? 2 : 1);
        for (size_t k = 0; k < n; ++k) raw += static_cast<char>(row[k] - (above ? up ? up[k] : 0 : k >= step ? row[k - step] : 0));
    }
    std::string packed = "\x78\x01" + deflated(raw);
    put4(packed, adler(raw));
    chunk("IDAT", packed), chunk("IEND", "");
    return r;
}

std::string bmpOf(const Picture& p) {
    const size_t each = p.each == 1 ? 1 : p.each == 4 ? 4 : 3, n = (static_cast<size_t>(p.w) * each + 3) / 4 * 4, table = each == 1 ? 1024 : 0, from = 54 + table, size = from + n * static_cast<size_t>(p.h);
    std::string  r;
    const auto   num = [&r](size_t v, int bytes) { for (int k = 0; k < bytes; ++k) r += static_cast<char>(v >> 8 * k & 255); };
    r.reserve(size), r += "BM", num(size, 4), num(0, 4), num(from, 4), num(40, 4), num(static_cast<size_t>(p.w), 4), num(static_cast<size_t>(p.h), 4), num(1, 2), num(each * 8, 2);
    for (int k = 0; k < 6; ++k) num(0, 4);
    for (size_t k = 0; k < table / 4; ++k) num(k << 16 | k << 8 | k, 4);
    for (int y = p.h - 1; y >= 0; --y) {
        const U8* q = p.row(y);
        for (int x = 0; x < p.w; ++x, q += p.each) {
            if (each == 1) r += static_cast<char>(q[0]);
            else r += static_cast<char>(q[2]), r += static_cast<char>(q[1]), r += static_cast<char>(q[0]);
            if (each == 4) r += static_cast<char>(q[3]);
        }
        r.append(n - static_cast<size_t>(p.w) * each, '\0');
    }
    return r;
}

std::string ppmOf(const Picture& p) {
    const Picture q = p.each == 4 ? withEach(p, 3) : p;
    std::string   r = std::string(q.each == 1 ? "P5\n" : "P6\n") + std::to_string(q.w) + " " + std::to_string(q.h) + "\n255\n";
    return r.append(reinterpret_cast<const char*>(q.dots.data()), q.dots.size());
}

Picture reduced(const Picture& p, int by) {
    Picture r(std::max(1, p.w / by), std::max(1, p.h / by), p.each);
    const auto        e = static_cast<size_t>(p.each), n = static_cast<size_t>(by), row = static_cast<size_t>(r.w) * e;
    std::vector<unsigned> sum(row);
    for (int y = 0; y < r.h; ++y) {
        std::fill(sum.begin(), sum.end(), 0u);
        unsigned rows = 0;
        for (int j = y * by; j < std::min(p.h, (y + 1) * by); ++j, ++rows) {
            const unsigned char* q = p.row(j);
            for (size_t x = 0; x < row; x += e)
                for (size_t i = 0; i < n && (x / e * n + i) < static_cast<size_t>(p.w); ++i, q += e)
                    for (size_t k = 0; k < e; ++k) sum[x + k] += q[k];
        }
        const unsigned all = rows * static_cast<unsigned>(std::min(by, p.w));
        for (size_t x = 0; x < row; ++x) r.row(y)[x] = static_cast<unsigned char>((sum[x] + all / 2) / all);
    }
    return r;
}
Picture upright(const Picture& p) {
    if (p.held <= 1 || p.held > 8) return p;
    Picture r(p.held > 4 ? p.h : p.w, p.held > 4 ? p.w : p.h, p.each);
    for (int y = 0; y < p.h; ++y)
        for (int x = 0; x < p.w; ++x) {
            const int X = p.w - 1 - x, Y = p.h - 1 - y;
            int       a = x, b = y;
            switch (p.held) {
                case 2: a = X; break;
                case 3: a = X, b = Y; break;
                case 4: b = Y; break;
                case 5: a = y, b = x; break;
                case 6: a = Y, b = x; break;
                case 7: a = Y, b = X; break;
                default: a = y, b = X; break;
            }
            std::copy(p.row(y) + x * p.each, p.row(y) + (x + 1) * p.each, r.row(b) + a * p.each);
        }
    return r;
}

Picture withEach(const Picture& p, int each) {
    if (p.each == each) return p;
    Picture r(p.w, p.h, each);
    r.held = p.held;
    const size_t n = static_cast<size_t>(p.w) * static_cast<size_t>(p.h);
    const U8*    a = p.dots.data();
    U8*          b = r.dots.data();
    for (size_t k = 0; k < n; ++k, a += p.each, b += each) {
        if (each == 1) b[0] = static_cast<U8>((19595 * a[0] + 38470 * a[1] + 7471 * a[2] + 32768) >> 16);
        else b[0] = a[0], b[1] = p.each == 1 ? a[0] : a[1], b[2] = p.each == 1 ? a[0] : a[2];
        if (each == 4) b[3] = 255;
    }
    return r;
}

}  // namespace ckt
