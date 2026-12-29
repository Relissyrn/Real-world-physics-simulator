// =============================================================================
//  circuit/canvas.cpp  -  drawing into a picture's memory
// =============================================================================
//  What lies beneath MicroPython's framebuf, Adafruit's GFX and Python's PIL: points,
//  lines, shapes and letters, put into rows of bytes in the order in which a display
//  wants them. The libraries around it are in the books.
// =============================================================================
#include "font.hpp"
#include "machine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace ckt {
namespace {

// The first seven are framebuf's formats. (TFT: RGB565 with the high byte first, as colour displays want it.)
// (RGBA: how much one sees of a dot comes last, and is the highest byte of its number.)
enum Format { VLSB, RGB565, GS4, HLSB, HMSB, GS2, GS8, RGB888, TFT, RGBA };

Gadget& mine(const Call& c) { return *static_cast<Gadget*>(c.self.o); }

// num: width, height, format, dots from row to row, how it is turned (quarters to the right); flag[0]: colour 2 inverts;
// call[0]: the bytes, call[1]: for each row as it is seen the first and the last dot that were drawn, if anybody wants to know;
// flag[1]: a dot that is drawn as it was does not count
struct Span {
    std::uint16_t from = 0xffff, to = 0;
    bool          none() const { return to < from; }
    void          add(Span o) { from = std::min(from, o.from), to = std::max(to, o.to); }
};
struct Paint {
    Gadget&     g;
    Bytes&      b;
    char*       p;
    size_t      size;
    int         W, H, format, stride, turn, w, h;  // W, H: as it lies in the memory; w, h: as it is seen
    bool        inverts;
    long long   dots = 0;
    char*       spans = nullptr;
    explicit Paint(Gadget& of)
        : g(of), b(*static_cast<Bytes*>(of.call[0].o)), p(b.data()), size(b.size()), W(static_cast<int>(of.num[0])), H(static_cast<int>(of.num[1])), format(static_cast<int>(of.num[2])),
          stride(static_cast<int>(of.num[3])), turn(static_cast<int>(of.num[4]) & 3), w(turn & 1 ? H : W), h(turn & 1 ? W : H), inverts(of.flag[0]) {
        if (of.call[1].is(Sort::Bytes)) spans = static_cast<Bytes*>(of.call[1].o)->data();
    }
    Span span(int row) const {
        Span s;
        return std::memcpy(&s, spans + static_cast<size_t>(row) * sizeof s, sizeof s), s;
    }
    void span(int row, Span s) const { std::memcpy(spans + static_cast<size_t>(row) * sizeof s, &s, sizeof s); }
    bool inside(int& x, int& y) const {
        if (x < 0 || y < 0 || x >= w || y >= h) return false;
        const int a = x, c = y;
        if (turn == 1) x = W - 1 - c, y = a;
        else if (turn == 2) x = W - 1 - a, y = H - 1 - c;
        else if (turn == 3) x = c, y = H - 1 - a;
        return true;
    }
    static void bits(char& at, int shift, int mask, long long c) { at = static_cast<char>((static_cast<unsigned char>(at) & ~(mask << shift)) | ((static_cast<int>(c) & mask) << shift)); }
    void put(int x, int y, long long c) {
        if (!spans) return dot(x, y, c);
        const long long was = g.flag[1] ? get(x, y) : 0;
        dot(x, y, c);
        if (x < 0 || y < 0 || x >= w || y >= h || (g.flag[1] && get(x, y) == was)) return;
        Span s = span(y);
        s.add({static_cast<std::uint16_t>(x), static_cast<std::uint16_t>(x)}), span(y, s);
    }
    void dot(int x, int y, long long c) {
        if (!inside(x, y)) return;
        const size_t n = static_cast<size_t>(x) + static_cast<size_t>(y) * static_cast<size_t>(stride);
        const auto   i = [&](size_t k) { return k < size; };
        const auto   one = [&](size_t k, int bit) {
            if (!i(k)) return;
            if (inverts && c == 2) p[k] = static_cast<char>(p[k] ^ (1 << bit));
            else bits(p[k], bit, 1, c != 0);
        };
        ++dots;
        switch (format) {
            case VLSB: one(static_cast<size_t>(y >> 3) * static_cast<size_t>(stride) + static_cast<size_t>(x), y & 7); break;
            case HLSB: one(n >> 3, 7 - static_cast<int>(n & 7)); break;
            case HMSB: one(n >> 3, static_cast<int>(n & 7)); break;
            case GS2: if (i(n >> 2)) bits(p[n >> 2], static_cast<int>(n & 3) * 2, 3, c); break;
            case GS4: if (i(n >> 1)) bits(p[n >> 1], n & 1 ? 0 : 4, 15, c); break;
            case GS8: if (i(n)) p[n] = static_cast<char>(c); break;
            case RGB565: if (i(2 * n + 1)) p[2 * n] = static_cast<char>(c), p[2 * n + 1] = static_cast<char>(c >> 8); break;
            case TFT: if (i(2 * n + 1)) p[2 * n] = static_cast<char>(c >> 8), p[2 * n + 1] = static_cast<char>(c); break;
            case RGBA: if (i(4 * n + 3)) p[4 * n] = static_cast<char>(c >> 16), p[4 * n + 1] = static_cast<char>(c >> 8), p[4 * n + 2] = static_cast<char>(c), p[4 * n + 3] = static_cast<char>(c >> 24); break;
            default: if (i(3 * n + 2)) p[3 * n] = static_cast<char>(c >> 16), p[3 * n + 1] = static_cast<char>(c >> 8), p[3 * n + 2] = static_cast<char>(c); break;
        }
    }
    long long get(int x, int y) const {
        if (!inside(x, y)) return 0;
        const size_t n = static_cast<size_t>(x) + static_cast<size_t>(y) * static_cast<size_t>(stride);
        const auto   u = [&](size_t k) { return k < size ? static_cast<long long>(static_cast<unsigned char>(p[k])) : 0ll; };
        switch (format) {
            case VLSB: return u(static_cast<size_t>(y >> 3) * static_cast<size_t>(stride) + static_cast<size_t>(x)) >> (y & 7) & 1;
            case HLSB: return u(n >> 3) >> (7 - (n & 7)) & 1;
            case HMSB: return u(n >> 3) >> (n & 7) & 1;
            case GS2: return u(n >> 2) >> ((n & 3) * 2) & 3;
            case GS4: return u(n >> 1) >> (n & 1 ? 0 : 4) & 15;
            case GS8: return u(n);
            case RGB565: return u(2 * n) | u(2 * n + 1) << 8;
            case TFT: return u(2 * n) << 8 | u(2 * n + 1);
            case RGBA: return u(4 * n + 3) << 24 | u(4 * n) << 16 | u(4 * n + 1) << 8 | u(4 * n + 2);
            default: return u(3 * n) << 16 | u(3 * n + 1) << 8 | u(3 * n + 2);
        }
    }
    void box(int x, int y, int bw, int bh, long long c) {
        const int x1 = std::min(w, x + bw), y1 = std::min(h, y + bh);
        for (int j = std::max(0, y); j < y1; ++j)
            for (int i = std::max(0, x); i < x1; ++i) put(i, j, c);
    }
    void frame(int x, int y, int bw, int bh, long long c) {
        if (bw <= 0 || bh <= 0) return;
        box(x, y, bw, 1, c);
        if (bh > 1) box(x, y + bh - 1, bw, 1, c);
        box(x, y + 1, 1, bh - 2, c);
        if (bw > 1) box(x + bw - 1, y + 1, 1, bh - 2, c);
    }
    // The dots of a line. It may lead far out of the picture: only those that can be seen are worked out.
    void line(int x0, int y0, int x1, int y1, long long c) {
        const long long dx = std::abs(static_cast<long long>(x1) - x0), dy = std::abs(static_cast<long long>(y1) - y0), n = std::max(dx, dy);
        long long       from = 0, to = n;
        const auto      sees = [&](int a, int z, long long d, int most) {  // a +- k d / n lies between 0 and most
            if (d == 0) return void(to = a < 0 || a > most ? -1 : to);
            const double lo = a < z ? -a : a - most, hi = a < z ? most - a : a, steps = static_cast<double>(n) / static_cast<double>(d);
            from = std::max(from, static_cast<long long>(std::floor((lo - 1.0) * steps)));
            to   = std::min(to, static_cast<long long>(std::ceil((hi + 1.0) * steps)));
        };
        sees(x0, x1, dx, w - 1), sees(y0, y1, dy, h - 1);
        const auto on = [&](int a, int z, long long d, long long k) {
            const long long q = n > 0 ? (2 * k * d + n) / (2 * n) : 0;
            return static_cast<int>(a < z ? a + q : a - q);
        };
        for (long long k = from; k <= to; ++k) put(on(x0, x1, dx, k), on(y0, y1, dy, k), c);
    }
    // A wide one, as PIL draws it: a rectangle that lies aslant.
    void wide(int x0, int y0, int x1, int y1, long long c, int thick) {
        const double l = std::hypot(static_cast<double>(x1) - x0, static_cast<double>(y1) - y0), half = 0.5 * (thick - 1);
        if (l <= 0.0) return put(x0, y0, c);
        const auto   nearest = [](double v) { return static_cast<int>(v < 0.0 ? -std::ceil(-v - 0.5) : std::ceil(v - 0.5)); };
        const double more = std::floor(half + 0.5) / l, less = std::ceil(half - 0.5) / l, dx = x1 - x0, dy = y1 - y0;
        const auto   other = [](double v) { return static_cast<int>(v < 0.0 ? -std::floor(0.5 - v) : std::floor(v + 0.5)); };
        const int    left = nearest(less * dy), right = nearest(more * dy), above = other(less * dx), below = other(more * dx);
        shape({{x0 - left, y0 + below}, {x1 - left, y1 + below}, {x1 + right, y1 - above}, {x0 + right, y0 - above}}, c, Rounded::Pil);
    }
    // The quarter of a ring, as framebuf and Adafruit's GFX work it out: for each row, from the middle one on, its innermost and its outermost dot.
    // Where the curve is steep it is the closest one in each row, where it is flat the closest one in each column.
    static std::vector<std::pair<int, int>> quarter(int rx, int ry) {
        std::vector<std::pair<int, int>> rows(static_cast<size_t>(ry) + 1, {rx + 1, -1});
        const auto half = [&](int across, int along, bool steep) {
            const double A = static_cast<double>(across) * across, B = static_cast<double>(along) * along;
            for (int far = across, k = 0; B * far >= A * k && far >= 0 && k <= along;) {
                auto& row  = rows[static_cast<size_t>(steep ? k : far)];
                row.first  = std::min(row.first, steep ? far : k);
                row.second = std::max(row.second, steep ? far : k);
                ++k;
                const double off = B * (static_cast<double>(far) * far - A) + A * k * k;  // 0: it lies on the curve
                if (2.0 * off + B * (1.0 - 2.0 * far) > 0.0) --far;
            }
        };
        return half(rx, ry, true), half(ry, rx, false), rows;
    }
    // An ellipse around (x, y); quarters: 1 right above, 2 left above, 4 left below, 8 right below.
    void round(int x, int y, int rx, int ry, long long c, bool full, int quarters = 15, int wide = 0, int high = 0) {
        // (wide and high: the middle is so many dots larger, which makes boxes with round corners; -1: the two halves share a row)
        if (rx < 0 || ry < 0) return;
        const std::vector<std::pair<int, int>> rows = quarter(rx, ry);
        dots += (rx + ry) / 4;
        for (int j = ry; j >= 0; --j) {
            const int i = rows[static_cast<size_t>(j)].second, from = full ? 0 : rows[static_cast<size_t>(j)].first;
            if (i < 0) continue;
            const auto row = [&](int yy, int right, int left) {
                if (yy < 0 || yy >= h) return;
                if (full && (quarters & right) && (quarters & left)) return box(x - i, yy, 2 * i + 1 + wide, 1, c);
                if (quarters & right) box(x + wide + from, yy, i - from + 1, 1, c);
                if (quarters & left) box(x - i, yy, i - from + 1 - (from == 0 && (quarters & right) && wide == 0 ? 1 : 0), 1, c);
            };
            row(y - j, 1, 2);
            if (j > 0 || high != 0) row(y + high + j, 8, 4);
            else if (!(quarters & 1) || !(quarters & 2)) row(y, 8 & (quarters & 1 ? 0 : 15), 4 & (quarters & 2 ? 0 : 15));
        }
    }
    // The same as PIL works it out, in halves of a dot, as the middle may lie between two of them: of the three dots that may come next the one closest to the curve.
    static std::vector<std::pair<int, int>> bow(int a, int b) {
        std::vector<std::pair<int, int>> rows;
        if (a < 0 || b < 0) return rows;
        const double A = static_cast<double>(a) * a, B = static_cast<double>(b) * b;
        const auto   off = [&](double x, double y) { return std::fabs(B * x * x + A * y * y - A * B); };
        int          x = a, y = b % 2;
        rows.emplace_back(x, x);
        while (x != a % 2 || y != b) {
            const double up = off(x, y + 2.0), aslant = x > 1 ? off(x - 2.0, y + 2.0) : 1e300, left = x > 1 ? off(x - 2.0, y) : 1e300;
            const bool   stays = left < std::min(up, aslant);
            if (stays || aslant < up) x -= 2;
            if (stays) rows.back().first = x;
            else y += 2, rows.emplace_back(x, x);
        }
        return rows;
    }
    // An ellipse in the box from (x0, y0) to (x1, y1) as PIL draws it. thick: how wide its rim is, inwards; 0: it is full. Of it all, or what lies
    // between two angles (in degrees, clockwise, 0 is on the right) as a slice of a pie or as a chord cuts it off; or only the chord itself, or the
    // line from the middle to the first angle: those are 'thick' wide.
    enum class Part { All, Slice, Chord, ChordLine, Side };
    void oval(int x0, int y0, int x1, int y1, long long c, int thick, Part part, double from, double to) {
        const int wide = x1 - x0, high = y1 - y0;
        if (wide < 0 || high < 0 || (thick == 0 && wide + high == 0)) return;  // (a full one of a single dot PIL leaves out)
        if (part != Part::All) {
            while (to < from) to += 360.0;
            if (to - from >= 360.0 && (part == Part::Slice || part == Part::Chord)) part = Part::All;
        }
        const double k = 0.017453292519943295, turns = std::floor(from / 360.0) * 360.0;
        from -= turns, to -= turns;
        const double px = wide * std::cos(from * k), py = high * std::sin(from * k), qx = wide * std::cos(to * k), qy = high * std::sin(to * k);
        const auto   beyond = [&](double x, double y) { return (qx - px) * (y - py) - (qy - py) * (x - px); };
        const double side   = beyond(wide * std::cos(0.5 * (from + to) * k), high * std::sin(0.5 * (from + to) * k)) < 0.0 ? -1.0 : 1.0;
        const auto   in     = [&](double x, int y) {
            if (part == Part::Chord) return side * beyond(x, y) >= -1e-9;
            if (part == Part::ChordLine) return side * beyond(x, y) >= -1e-9 && side * beyond(x, y) <= 2.0 * thick * std::hypot(qx - px, qy - py) + 1e-9;
            if (part == Part::Side) return std::fabs(px * y - py * x) <= thick * std::hypot(px, py) + 1e-9 && px * x + py * y >= -1e-9;
            double angle = std::atan2(static_cast<double>(y) * wide, x * high) / k;
            while (angle < from - 1e-9) angle += 360.0;
            return angle <= to + 1e-9;
        };
        const auto row = [&](int l, int r, int y) {  // from l to r, in halves from the middle
            const int yy = (y + y0 + y1) / 2;
            if (yy < 0 || yy >= h || l > r) return;
            const int first = (l + x0 + x1) / 2, last = (r + x0 + x1) / 2;
            if (part == Part::All) return box(first, yy, last - first + 1, 1, c);
            for (int x = std::max(0, first); x <= std::min(w - 1, last); ++x)  // (PIL rounds the borders to halves of a dot, and then to the left)
                if (const double q = 2 * x - x0 - x1; in(q - 0.5, y) || in(q + 0.5, y) || in(q + 1.5 - 1e-6, y)) put(x, yy, c);
        };
        const std::vector<std::pair<int, int>> outer = bow(wide, high), inner = thick > 0 && (part == Part::All || part == Part::Slice || part == Part::Chord) ? bow(wide - 2 * (thick - 1), high - 2 * (thick - 1)) : std::vector<std::pair<int, int>>();
        dots += (wide + high) / 4;
        for (size_t j = 0; j < outer.size(); ++j) {
            const int y = high % 2 + 2 * static_cast<int>(j), r = outer[j].second, l = j < inner.size() ? inner[j].first : -r;
            for (const int s : {y, -y}) {
                if (l <= wide % 2) row(-r, r, s);
                else row(-r, -l, s), row(l, r, s);
                if (y == 0) break;
            }
        }
    }
    void corners(int x, int y, int bw, int bh, int r, long long c, bool full) {
        if (bw <= 0 || bh <= 0) return;
        r = std::clamp(r, 0, std::min(bw, bh) / 2);
        round(x + r, y + r, r, r, c, full, 15, bw - 1 - 2 * r, bh - 1 - 2 * r);
        if (full) return box(x, y + r + 1, bw, bh - 2 - 2 * r, c);
        box(x + r + 1, y, bw - 2 - 2 * r, 1, c), box(x + r + 1, y + bh - 1, bw - 2 - 2 * r, 1, c);
        box(x, y + r + 1, 1, bh - 2 - 2 * r, c), box(x + bw - 1, y + r + 1, 1, bh - 2 - 2 * r, c);
    }
    // What lies between these corners. The edges cross a row between two dots: which one is taken differs from library to library.
    enum class Rounded { Nearest, Pil, Gfx };
    void shape(const std::vector<std::pair<int, int>>& v, long long c, Rounded how) {
        int top = h, bottom = -1;
        for (const auto& q : v) top = std::min(top, q.second), bottom = std::max(bottom, q.second);
        std::vector<double> at;
        for (int y = std::max(0, top); y <= std::min(h - 1, bottom); ++y) {
            at.clear();
            for (size_t k = 0; k < v.size(); ++k) {
                const auto &a = v[k], &d = v[(k + 1) % v.size()], &hi = a.second < d.second ? a : d, &lo = a.second < d.second ? d : a;
                if (hi.second == lo.second) {
                    if (y == hi.second) box(std::min(a.first, d.first), y, std::abs(a.first - d.first) + 1, 1, c);
                    continue;
                }
                if (y == lo.second) put(lo.first, y, c);  // (the row below its last crossing: without this, points at the bottom would be missing)
                if (y < hi.second || y >= lo.second) continue;
                const double off = static_cast<double>(y - hi.second) * (lo.first - hi.first) / (lo.second - hi.second);
                at.push_back(hi.first + (how == Rounded::Gfx ? std::trunc(off) : off));
            }
            std::sort(at.begin(), at.end());
            for (size_t k = 0; k + 1 < at.size(); k += 2) {
                const int x0 = static_cast<int>(std::floor(at[k] + 0.5)), x1 = static_cast<int>(how == Rounded::Pil ? std::ceil(at[k + 1] - 0.5) : std::floor(at[k + 1] + 0.5));
                box(x0, y, x1 - x0 + 1, 1, c);
            }
        }
    }
    void outline(const std::vector<std::pair<int, int>>& v, long long c) {
        for (size_t k = 0; k < v.size(); ++k) line(v[k].first, v[k].second, v[(k + 1) % v.size()].first, v[(k + 1) % v.size()].second, c);
    }
    // One letter in a cell of 'cell' x 8 dots, each sx by sy large; under < 0: what is behind it stays.
    void letter(int ch, int x, int y, long long c, long long under, int sx, int sy, int cell) {
        ++dots;
        if (x >= w || y >= h || x + cell * sx <= 0 || y + 8 * sy <= 0) return;
        const unsigned char* d = letterDots(ch);
        for (int i = 0; i < cell; ++i)
            for (int j = 0; j < 8; ++j) {
                const bool on = i < 5 && ((d[i] >> j) & 1);
                if (!on && under < 0) continue;
                if (sx == 1 && sy == 1) put(x + i, y + j, on ? c : under);
                else box(x + i * sx, y + j * sy, sx, sy, on ? c : under);
            }
    }
    // Letters of any size: the dots of the small ones are joined by strokes. 'size' is that of a font; y is where its line begins.
    struct Glyph {
        double first = 0.0, last = 4.0, step, thick;  // of 5 columns, those that it uses
        double advance;
        Glyph(int ch, double size) : step((0.73 * size - std::max(1.0, 0.1 * size)) / 6.0), thick(std::max(1.0, 0.1 * size)) {
            const unsigned char* d = letterDots(ch);
            int a = 5, z = -1;
            for (int i = 0; i < 5; ++i)
                if (d[i]) a = std::min(a, i), z = i;
            if (z >= 0 && !(ch >= '0' && ch <= '9')) first = a, last = z;
            advance = ch == ' ' ? 0.32 * size : (last - first) * step + thick + 0.09 * size;
        }
    };
    void blend(int x, int y, long long c, double a) {
        if (a >= 0.999) return put(x, y, c);
        if (a <= 0.001) return;
        const long long was = get(x, y);
        const auto      mix = [&](int shift) { return static_cast<long long>(((was >> shift) & 255) + (((c >> shift) & 255) - ((was >> shift) & 255)) * a + 0.5) << shift; };
        put(x, y, format == RGBA ? mix(24) | mix(16) | mix(8) | mix(0) : format == RGB888 ? mix(16) | mix(8) | mix(0) : mix(0));
    }
    double script(int ch, double x, double y, long long c, double large, bool soft) {
        const Glyph q(ch, large);
        ++dots;
        if (x > w + large || y > h + large || x < -2.0 * large || y < -2.0 * large) return x + q.advance;
        const unsigned char* d  = letterDots(ch);
        const double         t  = soft ? q.thick : std::max(1.0, std::floor(q.thick + 0.5)), r = 0.5 * t;
        const auto           on = [&](int i, int j) { return i >= 0 && i < 5 && j >= 0 && j < 8 && ((d[i] >> j) & 1); };
        // (Without grey the strokes have to lie on whole dots, or they get uneven.)
        const auto           snap = [&](double v) { return soft ? v : std::floor(v - r + 0.5) + r; };
        const auto           at   = [&](int i, int j) { return std::pair<double, double>(snap(x + (i - q.first) * q.step + 0.5 * q.thick + 0.03 * large), snap(y + 0.2 * large + j * q.step + 0.5 * q.thick)); };
        std::vector<std::pair<std::pair<double, double>, std::pair<double, double>>> strokes;
        for (int i = 0; i < 5; ++i)
            for (int j = 0; j < 8; ++j) {
                if (!on(i, j)) continue;
                const bool right = on(i + 1, j), down = on(i, j + 1);
                if (right) strokes.emplace_back(at(i, j), at(i + 1, j));
                if (down) strokes.emplace_back(at(i, j), at(i, j + 1));
                if (on(i + 1, j + 1) && !right && !down) strokes.emplace_back(at(i, j), at(i + 1, j + 1));
                if (on(i - 1, j + 1) && !down && !on(i - 1, j)) strokes.emplace_back(at(i, j), at(i - 1, j + 1));
                strokes.emplace_back(at(i, j), at(i, j));
            }
        if (strokes.empty()) return x + q.advance;
        double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
        for (const auto& s : strokes)
            for (const auto& e : {s.first, s.second}) x0 = std::min(x0, e.first), x1 = std::max(x1, e.first), y0 = std::min(y0, e.second), y1 = std::max(y1, e.second);
        for (int v = std::max(0, static_cast<int>(y0 - r - 1.0)); v <= std::min(h - 1, static_cast<int>(y1 + r + 1.0)); ++v)
            for (int u = std::max(0, static_cast<int>(x0 - r - 1.0)); u <= std::min(w - 1, static_cast<int>(x1 + r + 1.0)); ++u) {
                double best = 1e9;
                for (const auto& s : strokes) {
                    const double dx = s.second.first - s.first.first, dy = s.second.second - s.first.second, px = u + 0.5 - s.first.first, py = v + 0.5 - s.first.second, l = dx * dx + dy * dy;
                    const double k = l > 0.0 ? std::clamp((px * dx + py * dy) / l, 0.0, 1.0) : 0.0;
                    best = std::min(best, soft ? std::hypot(px - k * dx, py - k * dy) : l > 0.0 && dx != 0.0 && dy != 0.0 ? std::hypot(px - k * dx, py - k * dy) : std::max(std::fabs(px - k * dx), std::fabs(py - k * dy)));
                }
                if (soft) blend(u, v, c, std::clamp(r + 0.5 - best, 0.0, 1.0));
                else if (best <= r + 1e-9) put(u, v, c);
            }
        return x + q.advance;
    }
};
Did over(Call& c, const Paint& p) {
    c.f.clock += static_cast<double>(p.dots) * 0.2 * c.m.pace.instruction;
    return c.nothing();
}
int at(Call& c, int i, const char* name = nullptr, long long otherwise = 0) { return static_cast<int>(std::clamp(c.whole(i, name, otherwise), -100000ll, 100000ll)); }
// Where a box begins and how large it is: x and width, or y and height. However large the numbers are, its two ends are where they should be.
struct Reach {
    int from = 0, size = 0;
    Reach(Call& c, int i, int n) {
        const long long a = std::clamp(c.whole(i, nullptr, 0), -1000000000000ll, 1000000000000ll), b = a + std::clamp(c.whole(n, nullptr, 0), -1ll, 1000000000000ll);
        from = static_cast<int>(std::clamp(a, -100000ll, 100000ll)), size = static_cast<int>(std::clamp(b, -100000ll, 100000ll)) - from;
    }
};
// The next letter of a text: its number.
int nextLetter(const std::string& s, size_t& k) {
    const unsigned char a = static_cast<unsigned char>(s[k++]);
    if (a < 0xc0) return a;
    int       u = a < 0xe0 ? a & 31 : a < 0xf0 ? a & 15 : a & 7;
    for (int more = a < 0xe0 ? 1 : a < 0xf0 ? 2 : 3; more > 0 && k < s.size() && (static_cast<unsigned char>(s[k]) & 0xc0) == 0x80; --more) u = u << 6 | (static_cast<unsigned char>(s[k++]) & 63);
    return u;
}
bool textIn(Call& c, int i, std::string& s) {
    const Value* v = c.get(i, "s");
    if (v && v->is(Sort::Str)) return s = static_cast<Str*>(v->o)->s, true;
    return c.raise("TypeError", v ? "a text is needed, and this is no text: use str(...)" : "the text is missing"), false;
}

// ---- As framebuf calls them
Did cPixel(Call& c) {
    Paint p(mine(c));
    if (c.n < 3) return c.give(Value::of(p.get(at(c, 0), at(c, 1))));
    p.put(at(c, 0), at(c, 1), c.whole(2, "c", 1));
    return over(c, p);
}
Did cFill(Call& c) {
    Paint p(mine(c));
    p.box(0, 0, p.w, p.h, c.whole(0, "c", 0));
    p.dots /= 8;
    return over(c, p);
}
Did cHline(Call& c) {
    Paint       p(mine(c));
    const Reach x(c, 0, 2);
    return p.box(x.from, at(c, 1), x.size, 1, c.whole(3, "c", 1)), over(c, p);
}
Did cVline(Call& c) {
    Paint       p(mine(c));
    const Reach y(c, 1, 2);
    return p.box(at(c, 0), y.from, 1, y.size, c.whole(3, "c", 1)), over(c, p);
}
Did cLine(Call& c) {
    Paint     p(mine(c));
    const int thick = at(c, 5, nullptr, 1);
    if (thick > 1) p.wide(at(c, 0), at(c, 1), at(c, 2), at(c, 3), c.whole(4, "c", 1), thick);
    else p.line(at(c, 0), at(c, 1), at(c, 2), at(c, 3), c.whole(4, "c", 1));
    return over(c, p);
}
Did cRect(Call& c) {
    Paint       p(mine(c));
    const Reach x(c, 0, 2), y(c, 1, 3);
    if (c.yes(5, "f", false)) p.box(x.from, y.from, x.size, y.size, c.whole(4, "c", 1));
    else p.frame(x.from, y.from, x.size, y.size, c.whole(4, "c", 1));
    return over(c, p);
}
Did cFillRect(Call& c) {
    Paint       p(mine(c));
    const Reach x(c, 0, 2), y(c, 1, 3);
    return p.box(x.from, y.from, x.size, y.size, c.whole(4, "c", 1)), over(c, p);
}
Did cEllipse(Call& c) { Paint p(mine(c)); return p.round(at(c, 0), at(c, 1), at(c, 2), at(c, 3), c.whole(4, "c", 1), c.yes(5, "f", false), at(c, 6, "m", 15)), over(c, p); }
Did cPoly(Call& c) {  // x, y, [x0, y0, x1, y1 ...], c, f; how its edges are rounded: 0 framebuf, 1 PIL, 2 Adafruit GFX
    Paint              p(mine(c));
    std::vector<Value> v;
    if (c.n < 3 || !c.m.iterate(c.pos[2], v)) return c.n < 3 ? c.raise("TypeError", "the points are missing") : Did::Raise;
    std::vector<std::pair<int, int>> q;
    const auto                       place = [](const Value& x) { return static_cast<int>(std::clamp(x.real(), -1e5, 1e5)); };
    for (size_t k = 0; k + 1 < v.size(); k += 2) {
        if (!v[k].number() || !v[k + 1].number()) return c.raise("TypeError", "the points are numbers: x0, y0, x1, y1 ...");
        q.emplace_back(at(c, 0) + place(v[k]), at(c, 1) + place(v[k + 1]));
    }
    p.dots += static_cast<long long>(q.size());
    if (c.yes(4, "f", false)) p.shape(q, c.whole(3, "c", 1), static_cast<Paint::Rounded>(std::clamp(at(c, 5), 0, 2)));
    else p.outline(q, c.whole(3, "c", 1));
    return over(c, p);
}
Did cText(Call& c) {
    Paint       p(mine(c));
    std::string s;
    if (!textIn(c, 0, s)) return Did::Raise;
    int x = at(c, 1);
    for (size_t k = 0; k < s.size(); x += 8) p.letter(nextLetter(s, k), x, at(c, 2), c.whole(3, "c", 1), -1, 1, 1, 8);
    return over(c, p);
}
Did cScroll(Call& c) {
    Paint     p(mine(c));
    const int dx = at(c, 0), dy = at(c, 1);
    for (int j = 0; j < p.h; ++j)
        for (int i = 0; i < p.w; ++i) {
            const int x = dx > 0 ? p.w - 1 - i : i, y = dy > 0 ? p.h - 1 - j : j;
            if (x - dx >= 0 && x - dx < p.w && y - dy >= 0 && y - dy < p.h) p.put(x, y, p.get(x - dx, y - dy));
        }
    return over(c, p);
}
Did cBlit(Call& c) {  // from, x, y, key, palette, where (only the dots that are not 0 there)
    Paint        p(mine(c));
    const Value* v = c.get(0, "fbuf");
    if (!v || !v->is(Sort::Gadget) || static_cast<Gadget*>(v->o)->thing != Thing::Canvas) return c.raise("TypeError", "a FrameBuffer is needed");
    const Paint     q(*static_cast<Gadget*>(v->o));
    const long long key = c.whole(3, "key", -1);
    const Value*    pal = c.get(4, "palette");
    const Value*    where = c.get(5, nullptr);
    Gadget*         mask  = where && where->is(Sort::Gadget) && static_cast<Gadget*>(where->o)->thing == Thing::Canvas ? static_cast<Gadget*>(where->o) : nullptr;
    const int       x0 = at(c, 1), y0 = at(c, 2);
    for (int j = std::max(0, -y0); j < std::min(q.h, p.h - y0); ++j)
        for (int i = std::max(0, -x0); i < std::min(q.w, p.w - x0); ++i) {
            long long x = q.get(i, j);
            if (x == key || (mask && Paint(*mask).get(i, j) == 0)) continue;
            if (pal && pal->is(Sort::Gadget) && static_cast<Gadget*>(pal->o)->thing == Thing::Canvas) x = Paint(*static_cast<Gadget*>(pal->o)).get(static_cast<int>(x), 0);
            p.put(x0 + i, y0 + j, x);
        }
    return over(c, p);
}
// ---- And for the other libraries
Did cRound(Call& c) {
    Paint       p(mine(c));
    const Reach x(c, 0, 2), y(c, 1, 3);
    return p.corners(x.from, y.from, x.size, y.size, at(c, 4), c.whole(5, nullptr, 1), c.yes(6, nullptr, false)), over(c, p);
}
// Letters in cells of 6 x 8 dots, as large as wished: text, x, y, colour, colour behind (-1: none), sizes, where a new line begins,
// whether it goes on in the next line at the edge. Gives where the next letter would come.
Did cLetters(Call& c) {
    Paint       p(mine(c));
    std::string s;
    if (!textIn(c, 0, s)) return Did::Raise;
    int             x = at(c, 1), y = at(c, 2);
    const long long ink = c.whole(3, nullptr, 1), under = c.whole(4, nullptr, -1);
    const int       sx = std::clamp(at(c, 5, nullptr, 1), 1, 64), sy = std::clamp(at(c, 6, nullptr, sx), 1, 64), left = at(c, 7);
    const bool      wraps = c.yes(8, nullptr, false);
    for (size_t k = 0; k < s.size();) {
        const int u = nextLetter(s, k);
        if (u == '\r') continue;
        if (u == '\n') {
            x = left, y += 8 * sy;
            continue;
        }
        if (wraps && x + 6 * sx > p.w) x = left, y += 8 * sy;
        p.letter(u, x, y, ink, under, sx, sy, 6);
        x += 6 * sx;
    }
    over(c, p);
    return c.give(c.m.list({Value::of(x), Value::of(y)}, Sort::Tuple));
}
Did cScript(Call& c) {  // text, x, y, colour, size, with grey: gives where the next letter would come
    Paint       p(mine(c));
    std::string s;
    if (!textIn(c, 0, s)) return Did::Raise;
    double x = c.num(1, nullptr, 0.0);
    for (size_t k = 0; k < s.size();) x = p.script(nextLetter(s, k), x, c.num(2, nullptr, 0.0), c.whole(3, nullptr, 1), std::clamp(c.num(4, nullptr, 10.0), 4.0, 400.0), c.yes(5, nullptr, false));
    over(c, p);
    return c.give(Value::of(x));
}
Did cWidth(Call& c) {  // text, size: how wide script() makes it
    std::string s;
    if (!textIn(c, 0, s)) return Did::Raise;
    double x = 0.0;
    for (size_t k = 0; k < s.size();) x += Paint::Glyph(nextLetter(s, k), std::clamp(c.num(1, nullptr, 10.0), 4.0, 400.0)).advance;
    return c.give(Value::of(x));
}
Did cOval(Call& c) {  // from x0, y0 to x1, y1, colour, how wide its rim is (0: full), which part of it (see oval()), from this angle, to that
    Paint p(mine(c));
    p.oval(at(c, 0), at(c, 1), at(c, 2), at(c, 3), c.whole(4, nullptr, 1), std::clamp(at(c, 5), 0, 10000), static_cast<Paint::Part>(std::clamp(at(c, 6), 0, 4)), std::clamp(c.num(7, nullptr, 0.0), -1e6, 1e6),
           std::clamp(c.num(8, nullptr, 0.0), -1e6, 1e6));
    return over(c, p);
}
Did cBitmap(Call& c) {  // x, y, bytes, w, h, colour, colour behind, which bit is on the left (0: the highest)
    Paint       p(mine(c));
    std::string s;
    if (c.n < 5 || !bytesIn(c, c.pos[2], s, "bitmap")) return c.n < 5 ? c.raise("TypeError", "x, y, the bytes, width and height are needed") : Did::Raise;
    const int       bw = at(c, 3), bh = at(c, 4), row = (bw + 7) / 8;
    const long long ink = c.whole(5, nullptr, 1), under = c.whole(6, nullptr, -1);
    const bool      low = c.yes(7, nullptr, false);
    const int       x0 = at(c, 0), y0 = at(c, 1);
    for (int j = std::max(0, -y0); j < std::min(bh, p.h - y0); ++j)
        for (int i = std::max(0, -x0); i < std::min(bw, p.w - x0); ++i) {
            const size_t k  = static_cast<size_t>(j) * static_cast<size_t>(row) + static_cast<size_t>(i / 8);
            const bool   on = k < s.size() && ((static_cast<unsigned char>(s[k]) >> (low ? i & 7 : 7 - (i & 7))) & 1);
            if (on || under >= 0) p.put(x0 + i, y0 + j, on ? ink : under);
        }
    return over(c, p);
}
Did cTurn(Call& c) { return mine(c).num[4] = static_cast<double>(c.whole(0, nullptr, 0) & 3), c.nothing(); }
Did cSize(Call& c) {
    const Paint p(mine(c));
    return c.give(c.m.list({Value::of(p.w), Value::of(p.h)}, Sort::Tuple));
}
// ---- For a display with a memory of its own, which has to follow: from watch() on it is known what has been drawn. changes()
// gives it as boxes, (x, y, w, h, the dots' bytes), and forgets it. A box costs a display some 11 bytes: rows go together if
// that is less than what lies between them.
void forget(const Paint& p) {
    for (int k = 0; k < std::max(p.W, p.H); ++k) p.span(k, Span());
}
Did cWatch(Call& c) {  // watch(whether only what is different counts)
    Gadget&     g = mine(c);
    const Paint p(g);
    g.flag[1] = c.yes(0, nullptr, false);
    g.call[1] = c.m.data(std::string(static_cast<size_t>(std::max(p.W, p.H)) * sizeof(Span), '\0'));
    return forget(Paint(g)), c.nothing();
}
Did cChanges(Call& c) {
    const Paint p(mine(c));
    if (!p.spans || (p.format != TFT && p.format != RGB565 && p.format != RGB888)) return c.raise("RuntimeError", "watch() must come first");
    const int          kBox = 11, deep = p.format == RGB888 ? 3 : 2;  // bytes
    std::vector<Value> all;
    for (int y = 0; y < p.h;) {
        Span s = p.span(y);
        if (s.none()) {
            ++y;
            continue;
        }
        const auto wide = [](Span q) { return q.to - q.from + 1; };
        int        end  = y + 1;
        for (; end < p.h; ++end) {
            const Span n = p.span(end);
            Span       both = s;
            both.add(n);
            if (n.none() || deep * wide(both) * (end - y + 1) > deep * wide(s) * (end - y) + kBox + deep * wide(n)) break;
            s = both;
        }
        std::string dots;
        dots.reserve(static_cast<size_t>(deep * (end - y) * wide(s)));
        for (int j = y; j < end; ++j)
            for (int i = s.from; i <= s.to; ++i)
                for (int k = deep - 1; k >= 0; --k) dots += static_cast<char>(p.get(i, j) >> (8 * k));
        all.push_back(c.m.list({Value::of(static_cast<int>(s.from)), Value::of(y), Value::of(wide(s)), Value::of(end - y), c.m.data(std::move(dots))}, Sort::Tuple));
        y = end;
    }
    forget(p);
    return c.give(c.m.list(std::move(all)));
}
// The whole of another one, stretched to this size and with other colours: from, how: 0 as they are, 1 to black and white at
// 'at', 2 grey to colour, 3 colour to grey, 4 colour to RGB565, 5 RGB565 to colour; 'at'; whether left and right are swapped.
Did cTake(Call& c) {
    Paint        p(mine(c));
    const Value* v = c.get(0, nullptr);
    if (!v || !v->is(Sort::Gadget) || static_cast<Gadget*>(v->o)->thing != Thing::Canvas) return c.raise("TypeError", "a picture is needed");
    const Paint q(*static_cast<Gadget*>(v->o));
    const int   how = at(c, 1), limit = at(c, 2, nullptr, 128), mirror = at(c, 3);
    for (int j = 0; j < p.h && q.w > 0; ++j)
        for (int i = 0; i < p.w; ++i) {
            const int       from = static_cast<int>(static_cast<long long>(i) * q.w / p.w);
            const long long x = q.get(mirror ? q.w - 1 - from : from, static_cast<int>(static_cast<long long>(j) * q.h / p.h)), r = x >> 16 & 255, g = x >> 8 & 255, b = x & 255;
            p.put(i, j, how == 1 ? (x >= limit ? 255 : 0) : how == 2 ? x << 16 | x << 8 | x : how == 3 ? (299 * r + 587 * g + 114 * b) / 1000 : how == 4 ? (r >> 3) << 11 | (g >> 2) << 5 | b >> 3
                                                          : how == 5 ? (x >> 11 & 31) * 255 / 31 << 16 | (x >> 5 & 63) * 255 / 63 << 8 | (x & 31) * 255 / 31 : x);
        }
    return over(c, p);
}

// Another one of the same size, turned about its middle by an angle (against the clock); where it was not, nothing changes
Did cSpin(Call& c) {
    Paint        p(mine(c));
    const Value* v = c.get(0, nullptr);
    if (!v || !v->is(Sort::Gadget) || static_cast<Gadget*>(v->o)->thing != Thing::Canvas) return c.raise("TypeError", "a picture is needed");
    const Paint  q(*static_cast<Gadget*>(v->o));
    const double a = c.num(1, nullptr, 0.0) * 0.017453292519943295, co = std::cos(a), si = std::sin(a), mx = 0.5 * p.w, my = 0.5 * p.h;
    for (int j = 0; j < p.h; ++j)
        for (int i = 0; i < p.w; ++i) {
            const double dx = i + 0.5 - mx, dy = j + 0.5 - my, x = std::floor(dx * co - dy * si + mx), y = std::floor(dx * si + dy * co + my);
            if (x >= 0.0 && y >= 0.0 && x < q.w && y < q.h) p.put(i, j, q.get(static_cast<int>(x), static_cast<int>(y)));
        }
    return over(c, p);
}
// canvas(bytes, width, height, format, dots from row to row)
Did newCanvas(Call& c) {
    const Value* v = c.get(0, "buffer");
    if (!v || !v->is(Sort::Bytes)) return c.raise("TypeError", "a bytearray is needed, in which the picture lies");
    const long long w = c.whole(1, "width", 0), h = c.whole(2, "height", 0), format = c.whole(3, "format", 0), stride = c.whole(4, "stride", w);
    if (w < 1 || h < 1 || w > 0xffff || h > 0xffff || stride < w || format < 0 || format > RGBA) return c.raise("ValueError", "a picture has a width, a height and one of framebuf's formats");
    const long long dots = stride * h, need = format == VLSB ? stride * ((h + 7) / 8) : format == HLSB || format == HMSB ? (dots + 7) / 8 : format == GS2 ? (dots + 3) / 4 : format == GS4 ? (dots + 1) / 2 : format == GS8 ? dots : format == RGB565 || format == TFT ? 2 * dots : format == RGBA ? 4 * dots : 3 * dots;
    if (static_cast<long long>(static_cast<Bytes*>(v->o)->size()) < need - (format == RGB565 ? 2 * (stride - w) : 0))
        return c.raise("ValueError", "the buffer is too small: " + std::to_string(w) + " x " + std::to_string(h) + " dots need " + std::to_string(need) + " bytes in this format");
    const Value held = *v;
    Gadget*     g    = c.m.make<Gadget>(Thing::Canvas, "FrameBuffer");
    c.out            = Value::of(static_cast<Object*>(g));
    g->num[0] = static_cast<double>(w), g->num[1] = static_cast<double>(h), g->num[2] = static_cast<double>(format), g->num[3] = static_cast<double>(stride), g->call[0] = held;
    g->flag[0] = c.yes(5, nullptr, false);
    return Did::Done;
}
const std::vector<Entry> kDraw = {{"canvas", newCanvas, 0, 0}};

const struct {
    const char* name;
    NativeFn    fn;
} kMethods[] = {{"pixel", cPixel}, {"fill", cFill}, {"hline", cHline}, {"vline", cVline}, {"line", cLine}, {"rect", cRect}, {"fill_rect", cFillRect}, {"ellipse", cEllipse}, {"poly", cPoly}, {"text", cText},
                {"scroll", cScroll}, {"blit", cBlit}, {"round", cRound}, {"oval", cOval}, {"script", cScript}, {"width", cWidth}, {"letters", cLetters}, {"bitmap", cBitmap}, {"turn", cTurn}, {"size", cSize}, {"take", cTake}, {"watch", cWatch}, {"changes", cChanges}, {"spin", cSpin}};

}  // namespace

const std::vector<Entry>& drawEntries() { return kDraw; }
NativeFn                  canvasMethod(const std::string& name) {
    for (const auto& k : kMethods)
        if (name == k.name) return k.fn;
    return nullptr;
}

}  // namespace ckt
