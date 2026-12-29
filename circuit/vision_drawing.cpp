// =============================================================================
//  circuit/vision_drawing.cpp  -  OpenCV: lines, circles, polygons and letters
// =============================================================================
//  Places are kept in 1/65536 of a dot, as OpenCV does it, and the same dots are set.
//
//  The letters are A. V. Hershey's "simplex" ones, which he made at the U.S. National
//  Bureau of Standards; anyone may use them.
// =============================================================================
#include "vision.hpp"

#include <cfloat>
#include <climits>
#include <cmath>
#include <cstring>
#include <utility>

namespace ckt {
namespace vision {
namespace {

using Long = long long;

constexpr int    kShift = 16;
constexpr Long   kOne   = 1 << kShift;
constexpr double kTurn  = 3.14159265358979323846;
constexpr int    kSmooth = 16;  // cv2.LINE_AA

struct At {
    Long x, y;
    bool operator==(const At& o) const { return x == o.x && y == o.y; }
};

// Each of them: how wide it is, and then x and y of the ends of its strokes ('0' is 0, for y '7' is). A space lifts the pen.
const char* const kLetters[95] = {
    "@", ":5L5> 5948576859", "@4L4E <L<E", "E;P40 AP:0 4CBC 3=A=", "D8P83 <P<3 AI?K<L8L5K3I3G4E5D7C=A?@@?A=A:?8<787583:",
    "HEL37 8L:J:H9F7E5E3G3I4K6L8L:K=J@JCKEL A>?=>;>9@7B7D8E:E<C>A>", "JGCGDFEEEDDCBA=?:=8;77758493;3=4?5@<D=E>G>I=K;L9K8I8G9D;A@:B8D7F7G8G9", ":5J4K5L6K6I5G4F",
    ">;P9N7K5G4B4>597592;0", ">3P5N7K9G:B:>99755230", "@8L8@ 3I=C =I3C", "J=I=7 4@F@", ":6857485968665443", "J4@F@", ":5948576859", "FDP20",
    "D9L6K4H3C3@4;6897;7>8@;A@AC@H>K;L9L", "D6H8I;L;7", "D4G4H5J6K8L<L>K?J@H@F?D=A37A7", "D5L@L:D=D?C@BA?A=@:>8;78758493;", "D=L3>B> =L=7",
    "D?L5L4C5D8E;E>D@BA?A=@:>8;78758493;", "D@I?K<L:L7K5H4C4>5:78:7;7>8@:A=A>@A>C;D:D7C5A4>", "DAL77 3LAL",
    "D8L5K4I4G5E7D;C>B@@A>A;@9?8<78758493;3>4@6B9C=D?E@G@I?K<L8L", "D@E?B=@:?9?6@4B3E3F4I6K9L:L=K?I@E@@?;=8:787584:", ":5E4D5C6D5E 5948576859",
    ":5E4D5C6D5E 6857485968665443", "HDI4@D7", "J4CFC 4=F=", "H4ID@47", "B3G3H4J5K7L;L=K>J?H?F>D=C9A9> 998897:899",
    "KBDAF?G<G:F9E8B8?9=;<><@=A? <G:E9B9?:=;< BGA?A=C<E<G>HAHCGFFHDJBK?L<L9K7J5H4F3C3@4=5;7998<7?7B8D9E: CGB?B=C<", "B9L17 9LA7 4>>>",
    "E4L47 4L=L@KAJBHBFAD@C=B 4B=B@AA@B>B;A9@8=747", "EBGAI?K=L9L7K5I4G3D3?4<5:7897=7?8A:B<", "E4L47 4L;L>K@IAGBDB?A<@:>8;747", "C4L47 4LAL 4B<B 47A7",
    "B4L47 4LAL 4B<B", "EBGAI?K=L9L7K5I4G3D3?4<5:7897=7?8A:B<B? =?B?", "F4L47 BLB7 4BBB", "84L47", "@<L<<;9:8876748392<2>", "E4L47 BL4> 9CB7", "A4L47 47@7",
    "H4L47 4L<7 DL<7 DLD7", "F4L47 4LB7 BLB7", "F9L7K5I4G3D3?4<5:7897=7?8A:B<C?CDBGAI?K=L9L", "E4L47 4L=L@KAJBHBEAC@B=A4A",
    "F9L7K5I4G3D3?4<5:7897=7?8A:B<C?CDBGAI?K=L9L <;B5", "E4L47 4L=L@KAJBHBFAD@C=B4B ;BB7", "DAI?K<L8L5K3I3G4E5D7C=A?@@?A=A:?8<787583:", "@8L87 1L?L",
    "F4L4=5:78:7<7?8A:B=BL", "B1L97 AL97", "H2L77 <L77 <LA7 FLA7", "D3LA7 AL37", "B1L9B97 AL9B", "DAL37 3LAL 37A7", ">4P40 5P50 4P;P 40;0", ">0L>4",
    ">9P90 :P:0 3P:P 30:0", "@6F8I:F 3C8H=C 8H87", "@05@5", ":6L5K4I4G5F6G5H", "C?E?7 ?B=D;E8E6D4B3?3=4:6887;7=8?:", "C4L47 4B6D8E;E=D?B@?@=?:=8;787684:",
    "B?B=D;E8E6D4B3?3=4:6887;7=8?:", "C?L?7 ?B=D;E8E6D4B3?3=4:6887;7=8?:", "B3?\??\?A>C=D;E8E6D4B3?3=4:6887;7=8?:", "<:L8L6K5H57 2E9E",
    "C?E?5>2=1;08061 ?B=D;E8E6D4B3?3=4:6887;7=8?:", "C4L47 4A7D9E<E>D?A?7", "83L4K5L4M3L 4E47", ":5L6K7L6M5L 6E64513010", "A4L47 >E4; 8?\?7", "84L47",
    "N4E47 4A7D9E<E>D?A?7 ?ABDDEGEIDJAJ7", "C4E47 4A7D9E<E>D?A?7", "C8E6D4B3?3=4:6887;7=8?:@=@?\?B=D;E8E", "C4E40 4B6D8E;E=D?B@?@=?:=8;787684:",
    "C?E?0 ?B=D;E8E6D4B3?3=4:6887;7=8?:", "=4E47 4?5B7D9E<E", "A>B=D:E7E4D3B4@6?;>==>;>:=8:777483:", "<5L5;6887:7 2E9E", "C4E4;5877:7<8?; ?E?7", "@2E87 >E87",
    "F3E77 ;E77 ;E?7 CE?7", "A3E>7 >E37", "@2E87 >E8763412010", "A>E37 3E>E 37>7", ">9P7O6N5L5J6H7G8E8C6A 7O6M6K7I8H9F9D8B4@8>9<9:8877656371 6?8=8;79685654627190",
    "84P40", ">5P7O8N9L9J8H7G6E6C8A 7O8M8K7I6H5F5D6B:@6>5<5:6877858371 8?6=6;79889694827150", "H3=3?4B6C8C:B>?@>B>D?EA 3?4A6B8B:A>>@=B=D>EAEC"};

// ---- The picture that is drawn on --------------------------------------------------------------------------------------------------------------------------
struct Sheet {
    Call&       c;
    const char* where;
    Mat         m;
    size_t      wide;     // so many bytes for each dot
    std::string colour;
    double      dots = 0.0;
    const char* name;
    Sheet(Call& call, const char* fn, const char* called = "img") : c(call), where(fn), m(matIn(call, 0, called, fn)), name(called) {
        const Value& v = *call.get(0, name);
        if (v.is(Sort::Array) && !arrayOf(v).open) fault(std::string(":-1: error: (-5:Bad argument) in function '") + fn + "'\n> Overload resolution failed:\n>  - " + name + " marked as output argument, but provided NumPy array marked as readonly", nullptr);
        if (v.is(Sort::Array) && arrayOf(v).kind != m.kind) fault(std::string(":-1: error: (-5:Bad argument) in function '") + fn + "'\n> Overload resolution failed:\n>  - Layout of the output array " + name + " is incompatible with cv::Mat", nullptr);
        wide = static_cast<size_t>(sizeOf(m.kind)) * static_cast<size_t>(m.c);
        if (m.c > 4) assertion("cn <= 4", "scalarToRawData");
    }
    void ink(int i) {
        const Value* const v = c.get(i, "color");
        if (!v || v->isNone()) fault(std::string(":-1: error: (-5:Bad argument) in function '") + where + "'\n> Overload resolution failed:\n>  - " + where + "() missing required argument 'color' (pos " + std::to_string(i + 1) + ")", nullptr);
        const std::array<double, 4> s = scalarIn(c, i, "color", {});
        colour.clear();
        withKind(m.kind, [&](auto t) {
            using T = decltype(t);
            for (size_t k = 0; k < static_cast<size_t>(m.c); ++k) {
                const T x = fit<T>(s[k]);
                colour.append(reinterpret_cast<const char*>(&x), sizeof x);
            }
        });
    }
    char* at(Long x, Long y) const { return m.at<char>() + (static_cast<size_t>(y) * static_cast<size_t>(m.w) + static_cast<size_t>(x)) * wide; }
    void  dot(Long x, Long y) {
        if (x >= 0 && y >= 0 && x < m.w && y < m.h) std::memcpy(at(x, y), colour.data(), wide);
    }
    void row(Long y, Long x1, Long x2) {
        if (y < 0 || y >= m.h) return;
        x1 = std::max(x1, 0ll), x2 = std::min<Long>(x2, m.w - 1);
        dots += static_cast<double>(std::max(0ll, x2 - x1 + 1));
        for (char* p = x1 <= x2 ? at(x1, y) : nullptr; x1 <= x2; ++x1, p += wide) std::memcpy(p, colour.data(), wide);
    }
    void mix(Long x, Long y, int a) {  // for smooth lines, which only pictures of bytes have
        if (x < 0 || y < 0 || x >= m.w || y >= m.h) return;
        U8* const p = reinterpret_cast<U8*>(at(x, y));
        for (size_t k = 0; k < wide; ++k) {
            int v = p[k];
            const int to = static_cast<U8>(colour[k]);
            v += ((to - v) * a + 127) >> 8, v += ((to - v) * a + 127) >> 8;
            p[k] = static_cast<U8>(v);
        }
    }
    Did done() {  // the array of the program has it now, also if it is a part of a larger one
        const Value& v = *c.get(0, name);
        c.m.reckon(200.0 + 0.5 * dots);
        if (v.is(Sort::Array) && (arrayOf(v).all != arrayOf(m.held).all || arrayOf(v).from != arrayOf(m.held).from || v.o != m.held.o)) copyInto(c.m, arrayOf(v), m.held);
        return c.give(v.is(Sort::Array) ? v : m.held);
    }
};
At pointIn(Call& c, int i, const char* name, const char* where) {  // whole numbers only: the real one is as strict
    std::vector<Value> all;
    const Value* const v   = c.get(i, name);
    const auto         bad = [&](const std::string& why) { fault(std::string(":-1: error: (-5:Bad argument) in function '") + where + "'\n> Overload resolution failed:\n>  - " + why, nullptr); };
    if (!v || v->isNone()) bad(std::string(where) + "() missing required argument '" + name + "' (pos " + std::to_string(i + 1) + ")");
    if (v->number() || !c.m.iterate(*v, all)) bad(std::string("Can't parse '") + name + "'. Input argument doesn't provide sequence protocol");
    if (all.size() != 2) bad(std::string("Can't parse '") + name + "'. Expected sequence length 2, got " + std::to_string(all.size()));
    for (size_t k = 0; k < 2; ++k)
        if (!all[k].whole()) bad(std::string("Can't parse '") + name + "'. Sequence item with index " + std::to_string(k) + " has a wrong type");
    return {std::clamp<Long>(all[0].i, -1000000000, 1000000000), std::clamp<Long>(all[1].i, -1000000000, 1000000000)};
}
std::vector<At> outline(Call& c, const Value& v, const char* where) {  // of whole numbers
    Value one[1] = {v};
    Call  k      = c;
    k.pos = one, k.n = 1;
    const bool fine = v.is(Sort::Array) && (arrayOf(v).kind == Number::I32 || arrayOf(v).kind == Number::I64 || arrayOf(v).kind == Number::U64);
    if (!fine) assertion("p.checkVector(2, CV_32S) >= 0", where);
    std::vector<At> r;
    for (const Dot& d : dotsIn(k, 0, nullptr, where)) r.push_back({static_cast<Long>(d.x), static_cast<Long>(d.y)});
    return r;
}
std::vector<std::vector<At>> outlines(Call& c, int i, const char* name, const char* where) {  // a list of contours, or an array of them
    std::vector<Value>           all;
    std::vector<std::vector<At>> r;
    const Value* const           v = c.get(i, name);
    if (!v || !c.m.iterate(*v, all)) fault(std::string(":-1: error: (-5:Bad argument) in function '") + where + "'\n> Overload resolution failed:\n>  - Can't parse '" + name + "'. Input argument doesn't provide sequence protocol", nullptr);
    for (const Value& a : all) r.push_back(outline(c, a, where));
    return r;
}
bool clip(Long w, Long h, At& p, At& q) {  // the part of a line that lies in the picture; false: none of it
    const Long right = w - 1, bottom = h - 1;
    const auto side = [&](const At& a) { return (a.x < 0) + (a.x > right) * 2 + (a.y < 0) * 4 + (a.y > bottom) * 8; };
    if (w <= 0 || h <= 0) return false;
    int c1 = side(p), c2 = side(q);
    if ((c1 & c2) == 0 && (c1 | c2) != 0) {
        const auto cut = [&](int& s, At& a) {
            const Long to = s < 8 ? 0 : bottom;
            a.x += static_cast<Long>(static_cast<double>(to - a.y) * static_cast<double>(q.x - p.x) / static_cast<double>(q.y - p.y)), a.y = to;
            s = (a.x < 0) + (a.x > right) * 2;
        };
        if (c1 & 12) cut(c1, p);
        if (c2 & 12) cut(c2, q);
        if ((c1 & c2) == 0 && (c1 | c2) != 0) {
            const auto trim = [&](int& s, At& a) {
                const Long to = s == 1 ? 0 : right;
                a.y += static_cast<Long>(static_cast<double>(to - a.x) * static_cast<double>(q.y - p.y) / static_cast<double>(q.x - p.x)), a.x = to;
                s = 0;
            };
            if (c1) trim(c1, p);
            if (c2) trim(c2, q);
        }
    }
    return (c1 | c2) == 0;
}

// ---- Lines ----------------------------------------------------------------------------------------------------------------------------------------------------
void thin(Sheet& s, At p, At q, int ways) {  // Bresenham's; each step goes to one of 8 neighbours, or of 4
    if ((p.x < 0 || q.x < 0 || p.y < 0 || q.y < 0 || p.x >= s.m.w || q.x >= s.m.w || p.y >= s.m.h || q.y >= s.m.h) && !clip(s.m.w, s.m.h, p, q)) return;
    Long dx = q.x - p.x, dy = q.y - p.y, sx = 1, sy = 1;
    if (dx < 0) dx = -dx, dy = -dy, p = q;
    if (dy < 0) dy = -dy, sy = -1;
    const bool steep = dy > dx;
    if (steep) std::swap(dx, dy), std::swap(sx, sy);
    Long       err  = ways == 4 ? 0 : dx - 2 * dy;
    const Long plus = ways == 4 ? 2 * dx + 2 * dy : 2 * dx, minus = -2 * dy;
    s.dots += static_cast<double>(dx);
    for (Long n = ways == 4 ? dx + dy + 1 : dx + 1; n > 0; --n) {
        s.dot(p.x, p.y);
        const bool turn = err < 0;
        err += minus + (turn ? plus : 0);
        const Long along = turn && ways == 4 ? 0 : sx, across = turn ? sy : 0;
        p.x += steep ? across : along, p.y += steep ? along : across;
    }
}
struct Slant {  // a line between places in 1/65536, brought into an order in which it can be drawn
    bool flat;
    Long steps;  // how far it goes to the side with each dot
};
Slant slant(At& p, At& q) {
    Long       dx = q.x - p.x, dy = q.y - p.y;
    const bool flat = std::abs(dx) > std::abs(dy);
    if (flat ? dx < 0 : dy < 0) std::swap(p, q), dx = -dx, dy = -dy;
    return {flat, flat ? dy * kOne / (dx | 1) : dx * kOne / (dy | 1)};
}
void between(Sheet& s, At p, At q) {
    if (!clip(static_cast<Long>(s.m.w) << kShift, static_cast<Long>(s.m.h) << kShift, p, q)) return;
    const Slant k = slant(p, q);
    Long        n = (k.flat ? q.x - p.x : q.y - p.y) >> kShift;
    p.x += kOne >> 1, p.y += kOne >> 1;
    s.dot((q.x + (kOne >> 1)) >> kShift, (q.y + (kOne >> 1)) >> kShift);
    s.dots += static_cast<double>(n);
    for (; n >= 0; --n) {
        s.dot(p.x >> kShift, p.y >> kShift);
        p.x += k.flat ? kOne : k.steps, p.y += k.flat ? k.steps : kOne;
    }
}
void smooth(Sheet& s, At p, At q) {  // three dots across, each as dark as a bell curve has it there
    static constexpr U8  kSlopes[32]   = {181, 181, 181, 182, 182, 183, 184, 185, 187, 188, 190, 192, 194, 196, 198, 201, 203, 206, 209, 211, 214, 218, 221, 224, 227, 231, 235, 238, 242, 246, 250, 254};
    static constexpr int kFilter[64] = {168, 177, 185, 194, 202, 210, 218, 224, 231, 236, 241, 246, 249, 252, 254, 254, 254, 254, 252, 249, 246, 241, 236, 231, 224, 218, 210, 202, 194, 185, 177, 168,
                                        158, 149, 140, 131, 122, 114, 105, 97, 89, 82, 75, 68, 62, 56, 50, 45, 40, 36, 32, 28, 25, 22, 19, 16, 14, 12, 11, 9, 8, 7, 5, 5};
    if (s.m.kind != Number::U8 || s.m.c == 2) return thin(s, {p.x >> kShift, p.y >> kShift}, {q.x >> kShift, q.y >> kShift}, 8);
    if (!clip(static_cast<Long>(s.m.w) << kShift, static_cast<Long>(s.m.h) << kShift, p, q)) return;
    const Slant k = slant(p, q);
    Long &      along = k.flat ? p.x : p.y, &across = k.flat ? p.y : p.x, &end = k.flat ? q.x : q.y;
    end += kOne;
    Long       left = (end >> kShift) - (along >> kShift);
    across += ((k.steps * -(along & (kOne - 1))) >> kShift) + (kOne >> 1);
    int slope = static_cast<int>(k.steps >> (kShift - 5)) & 0x3f;
    if (k.steps < 0) slope ^= 0x3f;
    slope = slope & 0x20 ? 0x100 : kSlopes[slope];
    const int i = static_cast<int>(along >> (kShift - 7)) & 0x78, j = static_cast<int>(end >> (kShift - 7)) & 0x78, t0 = slope << 7, t1 = ((0x78 - i) | 4) * slope, t2 = (j | 4) * slope;
    int       ends[9];
    ends[0] = 0, ends[8] = slope, ends[1] = ends[3] = ((((j - i) & 0x78) | 4) * slope >> 8) & 0x1ff, ends[2] = (t1 >> 8) & 0x1ff, ends[4] = ((((j - i) + 0x80) | 4) * slope >> 8) & 0x1ff;
    ends[5] = ((t1 + t0) >> 8) & 0x1ff, ends[6] = (t2 >> 8) & 0x1ff, ends[7] = ((t2 + t0) >> 8) & 0x1ff;
    s.dots += 6.0 * static_cast<double>(left);
    const auto near2 = [](Long n) { return n >= 2 ? 2 : static_cast<int>(n); };
    Long       done  = 0;
    for (Long u = along >> kShift; left >= 0; ++u, across += k.steps, ++done, --left) {
        const Long v    = (across >> kShift) - 1;
        const int  much = ends[near2(done) * 3 + near2(left)], off = static_cast<int>(across >> (kShift - 5)) & 31;
        for (int o = 0; o < 3; ++o) {
            const int a = (much * kFilter[o == 0 ? off + 32 : o == 1 ? off : 63 - off] >> 8) & 0xff;
            if (k.flat) s.mix(u, v + o, a);
            else s.mix(v + o, u, a);
        }
    }
}

// ---- Areas ---------------------------------------------------------------------------------------------------------------------------------------------------------
void convex(Sheet& s, const std::vector<At>& v, int type, int shift) {
    const int  n    = static_cast<int>(v.size());
    const Long half = (1ll << shift) >> 1, more1 = type < kSmooth ? kOne >> 1 : kOne - 1, more2 = type < kSmooth ? kOne >> 1 : 0;
    if (n == 0) return;
    At   p0 = {v.back().x << (kShift - shift), v.back().y << (kShift - shift)};
    Long left = v[0].x, right = left, top = v[0].y, bottom = top;
    int  first = 0;
    for (int i = 0; i < n; ++i) {
        const At& q = v[static_cast<size_t>(i)];
        if (q.y < top) top = q.y, first = i;
        bottom = std::max(bottom, q.y), right = std::max(right, q.x), left = std::min(left, q.x);
        const At p = {q.x << (kShift - shift), q.y << (kShift - shift)};
        if (type >= kSmooth) smooth(s, p0, p);
        else if (shift == 0) thin(s, {p0.x >> kShift, p0.y >> kShift}, {p.x >> kShift, p.y >> kShift}, type == 4 ? 4 : 8);
        else between(s, p0, p);
        p0 = p;
    }
    left = (left + half) >> shift, right = (right + half) >> shift, top = (top + half) >> shift, bottom = (bottom + half) >> shift;
    if (n < 3 || right < 0 || bottom < 0 || left >= s.m.w || top >= s.m.h) return;
    bottom = std::min<Long>(bottom, s.m.h - 1);
    struct Side {
        int  at, way;
        Long x, step, end;
    } side[2] = {{first, 1, -kOne, 0, top}, {first, n - 1, -kOne, 0, top}};
    int edges = n;
    for (Long y = top; y <= bottom; ++y) {
        if (type < kSmooth || y < bottom || y == top)
            for (Side& e : side) {
                if (y < e.end) continue;
                int from = e.at, to = (from + e.way) % n;
                while (edges-- > 0) {
                    const Long ty = (v[static_cast<size_t>(to)].y + half) >> shift;
                    if (ty > y) {
                        const Long xs = v[static_cast<size_t>(from)].x << (kShift - shift), xe = v[static_cast<size_t>(to)].x << (kShift - shift);
                        e.end = ty, e.step = ((xe - xs) * 2 + (ty - y)) / (2 * (ty - y)), e.x = xs, e.at = to;
                        break;
                    }
                    from = to, to = (to + e.way) % n;
                }
            }
        if (edges < 0) break;
        const Side &a = side[side[0].x > side[1].x], &b = side[side[0].x <= side[1].x];
        s.row(y, (a.x + more1) >> kShift, (b.x + more2) >> kShift);
        for (Side& e : side) e.x += e.step;
    }
}
struct Edge {
    Long y0, y1, x, step;
};
void collect(Sheet& s, const std::vector<At>& v, std::vector<Edge>& edges, int type, int shift, At by) {  // the rim is drawn, and its sides are kept
    if (v.empty()) return;
    const Long more = by.y + ((1ll << shift) >> 1);
    const auto at   = [&](const At& p) { return At{(p.x + by.x) << (kShift - shift), (p.y + more) >> shift}; };
    At         p0   = at(v.back());
    for (const At& next : v) {
        const At p1 = at(next);
        At       a = p0, b = p1;
        if (type < kSmooth) {
            At t0 = {(p0.x + (kOne >> 1)) >> kShift, p0.y}, t1 = {(p1.x + (kOne >> 1)) >> kShift, p1.y};
            thin(s, t0, t1, type == 4 ? 4 : 8);
            const auto out = [&](const At& t) { return t.x < 0 || t.y < 0 || t.x >= s.m.w || t.y >= s.m.h; };
            if (out(t0) || out(t1)) {
                clip(s.m.w, s.m.h, t0, t1);
                if (t0.y != t1.y) a.y = t0.y, b.y = t1.y;
            }
            a.x = t0.x << kShift, b.x = t1.x << kShift;
        } else smooth(s, {p0.x, p0.y << kShift}, {p1.x, p1.y << kShift});
        if (p0.y != p1.y) {
            Edge e{};
            e.step = (b.x - a.x) / (b.y - a.y);
            if (p0.y < p1.y) e.y0 = p0.y, e.y1 = p1.y, e.x = a.x + (p0.y - a.y) * e.step;
            else e.y0 = p1.y, e.y1 = p0.y, e.x = b.x + (p1.y - b.y) * e.step;
            edges.push_back(e);
        }
        p0 = p1;
    }
}
void fillBetween(Sheet& s, std::vector<Edge> edges) {  // in each row from the first side to the second, from the third to the fourth ...
    if (edges.size() < 2) return;
    std::sort(edges.begin(), edges.end(), [](const Edge& a, const Edge& b) { return a.y0 != b.y0 ? a.y0 < b.y0 : a.x != b.x ? a.x < b.x : a.step < b.step; });
    Long bottom = LLONG_MIN;
    for (const Edge& e : edges) bottom = std::max(bottom, e.y1);
    bottom = std::min<Long>(bottom, s.m.h);
    std::vector<Edge> on, now;
    size_t            next = 0;
    for (Long y = edges[0].y0; y < bottom; ++y) {
        // Those that go on, in their order from left to right, and the new ones between them.
        now.clear();
        size_t i = 0;
        for (;;) {
            while (i < on.size() && on[i].y1 == y) ++i;
            const bool fresh = next < edges.size() && edges[next].y0 == y;
            if (i < on.size() && (!fresh || on[i].x < edges[next].x)) now.push_back(on[i++]);
            else if (fresh) now.push_back(edges[next++]);
            else break;
        }
        for (size_t k = 0; k + 1 < now.size(); k += 2) {
            const Long a = std::min(now[k].x, now[k + 1].x), b = std::max(now[k].x, now[k + 1].x);
            s.row(y, (a + kOne - 1) >> kShift, b >> kShift);
            now[k].x += now[k].step, now[k + 1].x += now[k + 1].step;
        }
        std::stable_sort(now.begin(), now.end(), [](const Edge& a, const Edge& b) { return a.x < b.x; });
        on.swap(now);
    }
}
void ring(Sheet& s, At m, Long r, bool fill) {  // a circle, one dot wide, or all of it
    Long err = 0, dx = r, dy = 0, plus = 1, minus = 2 * r - 1;
    while (dx >= dy) {
        for (const auto& p : {At{dx, dy}, At{dy, dx}})
            for (const Long y : {m.y - p.y, m.y + p.y}) {
                if (fill) s.row(y, m.x - p.x, m.x + p.x);
                else s.dot(m.x - p.x, y), s.dot(m.x + p.x, y);
            }
        ++dy, err += plus, plus += 2;
        if (err > 0) err -= minus, --dx, minus -= 2;
    }
    s.dots += 6.0 * static_cast<double>(r);
}
void many(Sheet& s, const std::vector<At>& v, bool closed, int thick, int type, int shift);
double sine(int degrees) { return static_cast<double>(static_cast<float>(std::round(std::sin(degrees * kTurn / 180.0) * 1e7) / 1e7)); }  // (OpenCV has a table with seven places)
void ellipse(Sheet& s, At m, Long a, Long b, int angle, int from, int to, int thick, int type) {
    a = std::abs(a), b = std::abs(b);
    const int size = static_cast<int>((std::max(a, b) + (kOne >> 1)) >> kShift), step = size < 3 ? 90 : size < 10 ? 30 : size < 15 ? 18 : 5;
    while (angle < 0) angle += 360;
    while (angle > 360) angle -= 360;
    if (from > to) std::swap(from, to);
    while (from < 0) from += 360, to += 360;
    while (to > 360) to -= 360, from -= 360;
    if (to - from > 360) from = 0, to = 360;
    const double    ca = sine(450 - angle), sa = sine(angle);
    std::vector<At> v;
    for (int i = from; i < to + step; i += step) {
        int t = std::min(i, to);
        if (t < 0) t += 360;
        const double x = static_cast<double>(a) * sine(450 - t), y = static_cast<double>(b) * sine(t), px = static_cast<double>(m.x) + x * ca - y * sa, py = static_cast<double>(m.y) + x * sa + y * ca;
        At           p = {static_cast<Long>(rounded(px / static_cast<double>(kOne))) * kOne, static_cast<Long>(rounded(py / static_cast<double>(kOne))) * kOne};
        p.x += rounded(px - static_cast<double>(p.x)), p.y += rounded(py - static_cast<double>(p.y));
        if (v.empty() || !(v.back() == p)) v.push_back(p);
    }
    if (v.size() == 1) v.assign(2, m);
    if (thick >= 0) many(s, v, false, thick, type, kShift);
    else if (to - from >= 360) convex(s, v, type, kShift);
    else {
        std::vector<Edge> edges;
        v.push_back(m);
        collect(s, v, edges, type, kShift, {0, 0});
        fillBetween(s, std::move(edges));
    }
}
void line(Sheet& s, At p, At q, int thick, int type, int ends, int shift) {  // ends: 1 the first one is round, 2 the second one, 3 both
    p.x <<= kShift - shift, p.y <<= kShift - shift, q.x <<= kShift - shift, q.y <<= kShift - shift;
    if (thick <= 1) {
        const auto whole = [](const At& a) { return At{(a.x + (kOne >> 1)) >> kShift, (a.y + (kOne >> 1)) >> kShift}; };
        if (type >= kSmooth) smooth(s, p, q);
        else if (type == 1 || type == 4 || shift == 0) thin(s, whole(p), whole(q), type == 4 ? 4 : 8);
        else between(s, p, q);
        return;
    }
    const double dx = static_cast<double>(p.x - q.x) / static_cast<double>(kOne), dy = static_cast<double>(q.y - p.y) / static_cast<double>(kOne), r = dx * dx + dy * dy;
    const Long   half = static_cast<Long>(thick) << (kShift - 1);
    if (r > DBL_EPSILON) {
        const double by = (static_cast<double>(half) + (thick & 1) * static_cast<double>(kOne) * 0.5) / std::sqrt(r);
        const At     d  = {rounded(dy * by), rounded(dx * by)};
        convex(s, {{p.x + d.x, p.y + d.y}, {p.x - d.x, p.y - d.y}, {q.x - d.x, q.y - d.y}, {q.x + d.x, q.y + d.y}}, type, kShift);
    }
    for (int k = 0; k < 2; ++k) {
        const At& m = k ? q : p;
        if (!(ends & (k + 1))) continue;
        if (type < kSmooth) ring(s, {(m.x + (kOne >> 1)) >> kShift, (m.y + (kOne >> 1)) >> kShift}, (half + (kOne >> 1)) >> kShift, true);
        else ellipse(s, m, half, half, 0, 0, 360, -1, type);
    }
}
void many(Sheet& s, const std::vector<At>& v, bool closed, int thick, int type, int shift) {
    if (v.empty()) return;
    int ends = 2 + !closed;
    At  p    = closed ? v.back() : v.front();
    for (size_t k = closed ? 0 : 1; k < v.size(); ++k) line(s, p, v[k], thick, type, ends, shift), p = v[k], ends = 2;
}

// ---- What the programs call --------------------------------------------------------------------------------------------------------------------------------------------
struct Style {
    int thick, type, shift;
};
Style styleIn(Call& c, const Sheet& s, int i, bool fills, const char* typeName = "lineType") {
    Style r{wholeIn(c, i, "thickness", 1), wholeIn(c, i + 1, typeName, 8), wholeIn(c, i + 2, "shift", 0)};
    if (r.thick > 32767 || (!fills && r.thick <= 0)) assertion("0 < thickness && thickness <= MAX_THICKNESS", s.where);
    if (r.shift < 0 || r.shift > kShift) assertion("0 <= shift && shift <= XY_SHIFT", s.where);
    if (r.type == kSmooth && s.m.kind != Number::U8) r.type = 8;
    return r;
}
Did drawLine(Call& c) {
    Sheet s(c, "line");
    s.ink(3);
    const Style t = styleIn(c, s, 4, false);
    line(s, pointIn(c, 1, "pt1", s.where), pointIn(c, 2, "pt2", s.where), t.thick, t.type, 3, t.shift);
    return s.done();
}
Did arrowedLine(Call& c) {
    Sheet s(c, "arrowedLine");
    s.ink(3);
    const Style  t = styleIn(c, s, 4, false, "line_type");
    const At     p = pointIn(c, 1, "pt1", s.where), q = pointIn(c, 2, "pt2", s.where);
    const double dx = static_cast<double>(p.x - q.x), dy = static_cast<double>(p.y - q.y), tip = std::sqrt(dx * dx + dy * dy) * numberIn(c, 7, "tipLength", 0.1), turn = std::atan2(dy, dx);
    line(s, p, q, t.thick, t.type, 3, t.shift);
    for (const double by : {kTurn / 4, -kTurn / 4}) line(s, {rounded(static_cast<double>(q.x) + tip * std::cos(turn + by)), rounded(static_cast<double>(q.y) + tip * std::sin(turn + by))}, q, t.thick, t.type, 3, t.shift);
    return s.done();
}
Did rectangle(Call& c) {  // from corner to corner, or (x, y, w, h)
    Sheet              s(c, "rectangle");
    std::vector<Value> all;
    const Value* const r   = c.get(1, "rec");
    const bool         box = r && c.m.iterate(*r, all) && all.size() == 4;
    const int          i   = box ? 2 : 3;
    s.ink(i);
    const Style t = styleIn(c, s, i + 1, true);
    At          p{}, q{};
    if (box) {
        for (const Value& v : all)
            if (!v.whole()) fault(":-1: error: (-5:Bad argument) in function 'rectangle'\n> Overload resolution failed:\n>  - Can't parse 'rec'. Expected sequence length 4, got a wrong type", nullptr);
        if (all[2].i <= 0 || all[3].i <= 0) return s.done();
        p = {all[0].i, all[1].i}, q = {all[0].i + all[2].i - (1ll << t.shift), all[1].i + all[3].i - (1ll << t.shift)};
    } else p = pointIn(c, 1, "pt1", s.where), q = pointIn(c, 2, "pt2", s.where);
    const std::vector<At> v = {p, {q.x, p.y}, q, {p.x, q.y}};
    if (t.thick >= 0) many(s, v, true, t.thick, t.type, t.shift);
    else convex(s, v, t.type, t.shift);
    return s.done();
}
Did circle(Call& c) {
    Sheet    s(c, "circle");
    const At m = pointIn(c, 1, "center", s.where);
    const Value* const v = c.get(2, "radius");
    if (!v || !v->whole()) fault(":-1: error: (-5:Bad argument) in function 'circle'\n> Overload resolution failed:\n>  - Argument 'radius' is required to be an integer", nullptr);
    const Long r = std::min(v->i, 100000000ll);
    s.ink(3);
    const Style t = styleIn(c, s, 4, true);
    if (r < 0) assertion("radius >= 0 && thickness <= MAX_THICKNESS && 0 <= shift && shift <= XY_SHIFT", s.where);
    if (t.thick > 1 || t.type != 8 || t.shift > 0) ellipse(s, {m.x << (kShift - t.shift), m.y << (kShift - t.shift)}, r << (kShift - t.shift), r << (kShift - t.shift), 0, 0, 360, t.thick, t.type);
    else ring(s, m, r, t.thick < 0);
    return s.done();
}
Did drawEllipse(Call& c) {  // by its centre, axes and angles, or as fitEllipse gives it
    Sheet              s(c, "ellipse");
    std::vector<Value> all, at, size;
    const Value* const box = c.get(1, "box");
    if (box && c.m.iterate(*box, all) && all.size() == 3) {
        const auto f = [](const Value& v) { return static_cast<float>(v.number() ? v.real() : 0.0); };
        if (!c.m.iterate(all[0], at) || !c.m.iterate(all[1], size) || at.size() != 2 || size.size() != 2) fault(":-1: error: (-5:Bad argument) in function 'ellipse'\n> Overload resolution failed:\n>  - Can't parse 'box'. Expected sequence length 3", nullptr);
        s.ink(2);
        const Style t = styleIn(c, s, 3, true);
        if (f(size[0]) < 0.0f || f(size[1]) < 0.0f) assertion("box.size.width >= 0 && box.size.height >= 0 && thickness <= MAX_THICKNESS", s.where);
        const auto place = [&](float v) { return (static_cast<Long>(rounded(v)) << kShift) + rounded((v - static_cast<float>(rounded(v))) * static_cast<float>(kOne)); };
        const auto half  = [&](float v) { return (static_cast<Long>(rounded(v)) << (kShift - 1)) + rounded((v - static_cast<float>(rounded(v))) * static_cast<float>(kOne >> 1)); };
        ellipse(s, {place(f(at[0])), place(f(at[1]))}, half(f(size[0])), half(f(size[1])), rounded(f(all[2])), 0, 360, t.thick, t.type);
        return s.done();
    }
    const At m = pointIn(c, 1, "center", s.where), a = pointIn(c, 2, "axes", s.where);
    s.ink(6);
    const Style t = styleIn(c, s, 7, true);
    if (a.x < 0 || a.y < 0) assertion("axes.width >= 0 && axes.height >= 0 && thickness <= MAX_THICKNESS && 0 <= shift && shift <= XY_SHIFT", s.where);
    const int up = kShift - t.shift;
    ellipse(s, {m.x << up, m.y << up}, a.x << up, a.y << up, rounded(numberIn(c, 3, "angle", 0.0)), rounded(numberIn(c, 4, "startAngle", 0.0)), rounded(numberIn(c, 5, "endAngle", 360.0)), t.thick, t.type);
    return s.done();
}
Did polylines(Call& c) {
    Sheet s(c, "polylines");
    s.ink(3);
    const Style t = styleIn(c, s, 4, false);
    for (const std::vector<At>& v : outlines(c, 1, "pts", s.where)) many(s, v, c.yes(2, "isClosed", false), t.thick, t.type, t.shift);
    return s.done();
}
Did fillPoly(Call& c) {
    Sheet s(c, "fillPoly");
    s.ink(2);
    int         type = wholeIn(c, 3, "lineType", 8), shift = std::clamp(wholeIn(c, 4, "shift", 0), 0, kShift);
    const At    by   = given(c, 5, "offset") ? pointIn(c, 5, "offset", s.where) : At{0, 0};
    if (type == kSmooth && s.m.kind != Number::U8) type = 8;
    std::vector<Edge> edges;
    for (const std::vector<At>& v : outlines(c, 1, "pts", s.where)) collect(s, v, edges, type, shift, by);
    fillBetween(s, std::move(edges));
    return s.done();
}
Did fillConvexPoly(Call& c) {
    Sheet s(c, "fillConvexPoly");
    s.ink(2);
    int type = wholeIn(c, 3, "lineType", 8);
    if (type == kSmooth && s.m.kind != Number::U8) type = 8;
    if (!c.get(1, "points")) assertion("points.checkVector(2, CV_32S) >= 0", s.where);
    convex(s, outline(c, *c.get(1, "points"), s.where), type, std::clamp(wholeIn(c, 4, "shift", 0), 0, kShift));
    return s.done();
}
Did drawContours(Call& c) {
    Sheet s(c, "drawContours", "image");
    s.ink(3);
    const std::vector<std::vector<At>> all = outlines(c, 1, "contours", s.where);
    const int                          which = wholeIn(c, 2, "contourIdx", -1), n = static_cast<int>(all.size());
    const Style                        t{wholeIn(c, 4, "thickness", 1), s.m.kind == Number::U8 ? wholeIn(c, 5, "lineType", 8) : 8, 0};
    const int                          deep = wholeIn(c, 7, "maxLevel", INT_MAX);
    const At                           by   = given(c, 8, "offset") ? pointIn(c, 8, "offset", s.where) : At{0, 0};
    std::vector<bool>                  on(all.size(), which < 0);
    if (which >= n) assertion("0 <= contourIdx && contourIdx < (int)last", s.where);
    if (which >= 0) on[static_cast<size_t>(which)] = true;
    if (given(c, 6, "hierarchy")) {  // with what lies in it, as deep as is wanted
        const Mat h = matIn(c, 6, "hierarchy", s.where);
        if (h.kind != Number::I32 || static_cast<int>(h.count()) != 4 * n) assertion("hierarchy.total() == ncontours && hierarchy.type() == CV_32SC4", s.where);
        for (int k = 0; k < n && deep != 0; ++k) {
            int  up = 0;  // in how many others it lies
            bool within = which < 0 || k == which;
            for (int at = h.at<int>()[4 * k + 3]; at >= 0 && at < n && up <= n; at = h.at<int>()[4 * at + 3]) ++up, within = within || at == which;
            on[static_cast<size_t>(k)] = within && up <= deep;
        }
    }
    std::vector<Edge> edges;
    for (int k = 0; k < n; ++k) {
        if (!on[static_cast<size_t>(k)]) continue;
        std::vector<At> v = all[static_cast<size_t>(k)];
        if (t.thick < 0) {
            collect(s, v, edges, t.type, 0, by);
            continue;
        }
        for (At& p : v) p.x += by.x, p.y += by.y;
        many(s, v, true, t.thick, t.type, 0);
    }
    if (t.thick < 0) fillBetween(s, std::move(edges));
    return s.done();
}
Did drawMarker(Call& c) {
    Sheet s(c, "drawMarker");
    s.ink(2);
    const At  p = pointIn(c, 1, "position", s.where);
    const int  kind  = wholeIn(c, 3, "markerType", 0);
    const Long half  = wholeIn(c, 4, "markerSize", 20) / 2;
    const int  thick = wholeIn(c, 5, "thickness", 1), type = wholeIn(c, 6, "line_type", 8);
    const auto go = [&](int x1, int y1, int x2, int y2) { line(s, {p.x + x1 * half, p.y + y1 * half}, {p.x + x2 * half, p.y + y2 * half}, thick, type, 3, 0); };
    if (kind == 1 || kind == 2) go(-1, -1, 1, 1), go(1, -1, -1, 1);
    if (kind == 3) go(0, -1, 1, 0), go(1, 0, 0, 1), go(0, 1, -1, 0), go(-1, 0, 0, -1);
    if (kind == 4) go(-1, -1, 1, -1), go(1, -1, 1, 1), go(1, 1, -1, 1), go(-1, 1, -1, -1);
    if (kind == 5) go(-1, 1, 1, 1), go(1, 1, 0, -1), go(0, -1, -1, 1);
    if (kind == 6) go(-1, -1, 1, -1), go(1, -1, 0, 1), go(0, 1, -1, -1);
    if (kind == 0 || kind == 2 || kind > 6 || kind < 0) go(-1, 0, 1, 0), go(0, -1, 0, 1);
    return s.done();
}

// ---- Letters ---------------------------------------------------------------------------------------------------------------------------------------------------------------
std::string textIn(Call& c, int i, const char* where) {
    const Value* const v = c.get(i, "text");
    if (!v || !v->is(Sort::Str)) fault(std::string(":-1: error: (-5:Bad argument) in function '") + where + "'\n> Overload resolution failed:\n>  - Can't convert object to 'str' for 'text'", nullptr);
    return static_cast<Str*>(v->o)->s;
}
const char* letter(char ch) { return kLetters[static_cast<unsigned char>(ch) >= 32 && static_cast<unsigned char>(ch) < 127 ? ch - 32 : '?' - 32]; }
double      scaleOf(int font, double scale) { return (font & 15) == 1 ? scale * 9.0 / 21.0 : (font & 15) == 5 ? scale * 0.8 : scale; }  // PLAIN is a small one
Did         putText(Call& c) {
    Sheet s(c, "putText");
    s.ink(5);
    const std::string text = textIn(c, 1, s.where);
    const At          org  = pointIn(c, 2, "org", s.where);
    const int         font = wholeIn(c, 3, "fontFace", 0), thick = std::max(1, wholeIn(c, 6, "thickness", 1));
    int               type = wholeIn(c, 7, "lineType", 8);
    if (type == kSmooth && s.m.kind != Number::U8) type = 8;
    const Long scale = rounded(std::clamp(scaleOf(font, numberIn(c, 4, "fontScale", 1.0)), -1000.0, 1000.0) * static_cast<double>(kOne)), up = c.yes(8, "bottomLeftOrigin", false) ? scale : -scale;
    const Long lean  = font & 16 ? scale / 4 : 0;
    Long       x     = org.x << kShift;
    for (const char ch : text) {
        const char*     p = letter(ch);
        const Long      w = *p++ - '0';
        std::vector<At> v;
        for (;; p += 2) {
            if (*p == ' ' || !*p) {
                if (v.size() > 1) many(s, v, false, thick, type, kShift);
                v.clear();
                if (!*p++) break;
            }
            if (!*p) break;
            const Long u = p[0] - '0', h = p[1] - '7';
            v.push_back({x + u * scale + h * lean, (org.y << kShift) + h * up});
        }
        x += w * scale;
    }
    return s.done();
}
Did getTextSize(Call& c) {
    const std::string text  = textIn(c, 0, "getTextSize");
    const int         font  = wholeIn(c, 1, "fontFace", 0), thick = wholeIn(c, 3, "thickness", 1);
    const double      scale = scaleOf(font, numberIn(c, 2, "fontScale", 1.0));
    double            wide  = 0.0;
    for (const char ch : text) wide += (letter(ch)[0] - '0') * scale;
    return c.give(tuple(c.m, {tuple(c.m, {Value::of(static_cast<Long>(rounded(wide + thick))), Value::of(static_cast<Long>(rounded(21.0 * scale + (thick + 1) / 2)))}), Value::of(static_cast<Long>(rounded(9.0 * scale + thick * 0.5)))}));
}

}  // namespace

const std::vector<Function>& drawingFunctions() {
    static const std::vector<Function> kAll = {{"line", drawLine}, {"arrowedLine", arrowedLine}, {"rectangle", rectangle}, {"circle", circle}, {"ellipse", drawEllipse}, {"polylines", polylines}, {"fillPoly", fillPoly}, {"fillConvexPoly", fillConvexPoly},
                                               {"drawContours", drawContours}, {"drawMarker", drawMarker}, {"putText", putText}, {"getTextSize", getTextSize}};
    return kAll;
}

}  // namespace vision
}  // namespace ckt
