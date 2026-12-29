// =============================================================================
//  circuit/vision_shapes.cpp  -  OpenCV: contours and what one measures on them, spots, lines, circles, templates
// =============================================================================
#include "vision.hpp"

#include <cfloat>
#include <cmath>
#include <cstring>
#include <numeric>

namespace ckt {
namespace vision {
namespace {

constexpr double kTurn = 3.14159265358979323846;

struct Spot {
    int x, y;
    bool operator==(const Spot& o) const { return x == o.x && y == o.y; }
};
Value number(double v) { return Value::of(v); }
Value whole(long long v) { return Value::of(v); }
Value spotsOf(Machine& m, const std::vector<Spot>& all) {  // as OpenCV gives a contour: (n, 1, 2)
    const Value held = newArray(m, Number::I32, {static_cast<long long>(all.size()), 1, 2});
    if (!all.empty()) std::memcpy(arrayOf(held).at(), all.data(), all.size() * sizeof(Spot));
    return held;
}
Value reals(Machine& m, Shape shape, const std::vector<float>& all) {
    const Value held = newArray(m, Number::F32, std::move(shape));
    if (!all.empty()) std::memcpy(arrayOf(held).at(), all.data(), all.size() * sizeof(float));
    return held;
}
// The dots of a contour as they are: whole numbers, or not.
struct Outline {
    std::vector<Dot> dots;
    bool             real = false;
};
Outline outlineIn(Call& c, int i, const char* name, const char* where) {
    const Mat a = matIn(c, i, name, where);
    Outline   r;
    r.real = a.kind == Number::F32;
    if (a.empty()) return r;
    const bool two = a.c == 2 ? a.h == 1 || a.w == 1 : a.c == 1 && a.w == 2;
    if (!two || (a.kind != Number::F32 && a.kind != Number::I32)) assertion("npoints >= 0 && (depth == CV_32F || depth == CV_32S)", where);
    withKind(a.kind, [&](auto t) {
        using T    = decltype(t);
        const T* p = a.at<T>();
        for (size_t k = 0; k + 1 < a.count(); k += 2) r.dots.push_back({static_cast<double>(p[k]), static_cast<double>(p[k + 1])});
    });
    return r;
}
Value outlineOf(Machine& m, const std::vector<Dot>& all, bool real) {
    if (real) {
        std::vector<float> v;
        for (const Dot& d : all) v.push_back(static_cast<float>(d.x)), v.push_back(static_cast<float>(d.y));
        return reals(m, {static_cast<long long>(all.size()), 1, 2}, v);
    }
    std::vector<Spot> v;
    for (const Dot& d : all) v.push_back({static_cast<int>(d.x), static_cast<int>(d.y)});
    return spotsOf(m, v);
}

// ---- Contours: along the rims of what is not 0, as Suzuki and Abe described it ------------------------------------------------------------------------------
constexpr Spot kRound[8] = {{1, 0}, {1, -1}, {0, -1}, {-1, -1}, {-1, 0}, {-1, 1}, {0, 1}, {1, 1}};
struct Rim {
    std::vector<Spot> spots;
    bool              hole = false;
    int               parent = 0, next = -1, before = -1, child = -1, place = -1;  // (the picture itself is number 0)
};
struct Tracer {
    int              w, h;                  // with a rim of one dot
    std::vector<int> v;                     // 0, 1, and the numbers of the rims that were found: negative where nothing lies to the right of it
    std::vector<Rim> rims;
    int              step[16];
    int              number = 1;
    explicit Tracer(const Mat& a) : w(a.w + 2), h(a.h + 2), v(static_cast<size_t>(w) * static_cast<size_t>(h), 0), rims(2) {
        withKind(a.kind, [&](auto t) {
            using T = decltype(t);
            for (int y = 0; y < a.h; ++y)
                for (int x = 0; x < a.w; ++x) v[static_cast<size_t>(y + 1) * static_cast<size_t>(w) + static_cast<size_t>(x + 1)] = a.at<T>(y)[x] != T(0);
        });
        for (int k = 0; k < 16; ++k) step[k] = kRound[k % 8].y * w + kRound[k % 8].x;
        rims[1].hole = true;
    }
    void follow(size_t at, Spot p, bool hole, int mark, bool all, std::vector<Spot>& out) {
        int* const first = &v[at];
        int        s = hole ? 0 : 4, end = s;
        const int *second, *next = nullptr;
        do {
            s      = (s - 1) & 7;
            second = first + step[s];
        } while (*second == 0 && s != end);
        if (s == end) {  // a single dot
            *first = -mark;
            out.push_back(p);
            return;
        }
        int* here = first;
        int  last = s ^ 4;
        for (;;) {
            end = s;
            while (s < 15) {
                next = here + step[++s];
                if (*next != 0) break;
            }
            s &= 7;
            if (static_cast<unsigned>(s - 1) < static_cast<unsigned>(end)) *here = -mark;
            else if (*here == 1) *here = mark;
            if (s != last || all) out.push_back(p);
            last = s;
            p.x += kRound[s].x, p.y += kRound[s].y;
            if (next == first && here == second) break;
            here = const_cast<int*>(next), s = (s + 4) & 7;
        }
    }
    void run(int mode, bool all, Spot shift) {
        for (int y = 1; y < h - 1; ++y) {
            const size_t row  = static_cast<size_t>(y) * static_cast<size_t>(w);
            int          last = 0, before = 0;  // the rim that was met last in this row
            for (int x = 1; x < w; ++x) {
                int now = v[row + static_cast<size_t>(x)];
                if (now == before) continue;
                const auto mine = [](int n) { return n != 0 && n != 1; };
                bool       hole = false, take = before == 0 && now == 1;
                if (!take && now == 0 && before >= 1) {
                    take = hole = true;
                    if (mine(before)) last = x - 1;
                }
                if (take && mode == 0 && (hole || v[row + static_cast<size_t>(last)] > 0)) take = false;
                if (take) {
                    int parent = 1;
                    if (mode > 1 && (hole || mode == 3) && last > 0) {
                        parent = std::abs(v[row + static_cast<size_t>(last)]);
                        if (rims[static_cast<size_t>(parent)].hole == hole) parent = rims[static_cast<size_t>(parent)].parent;
                    }
                    last = x - hole;
                    Rim r;
                    r.hole = hole, r.parent = parent;
                    const int mark = static_cast<int>(rims.size());
                    follow(row + static_cast<size_t>(x - hole), {x - hole - 1 + shift.x, y - 1 + shift.y}, hole, mark, all, r.spots);
                    Rim& above = rims[static_cast<size_t>(parent)];  // the one that was found last comes first
                    r.next = above.child;
                    if (above.child >= 0) rims[static_cast<size_t>(above.child)].before = mark;
                    above.child = mark;
                    rims.push_back(std::move(r));
                    now = v[row + static_cast<size_t>(x)];
                }
                before = now;
                if (mine(now)) last = x;
            }
        }
    }
};
Did findContours(Call& c) {
    static constexpr char kFn[] = "findContours";
    const Mat a    = matIn(c, 0, "image", kFn);
    const int mode = wholeIn(c, 1, "mode", 1), how = wholeIn(c, 2, "method", 2);
    if (a.c != 1 || (a.kind != Number::U8 && a.kind != Number::I32)) fault("error: (-210:Unsupported format or combination of formats) [Start]FindContours supports only CV_8UC1 images when mode != CV_RETR_FLOODFILL otherwise supports CV_32SC1 images only", "startFindContours_Impl");
    if (mode < 0 || mode > 3) throw Trouble{"NotImplementedError", "the lab's cv2 has RETR_EXTERNAL, RETR_LIST, RETR_CCOMP and RETR_TREE"};
    if (how != 1 && how != 2) throw Trouble{"NotImplementedError", "the lab's cv2 has CHAIN_APPROX_NONE and CHAIN_APPROX_SIMPLE"};
    double dx = 0.0, dy = 0.0;
    pairIn(c, 5, "offset", dx, dy);
    Tracer t(a);
    t.run(mode, how == 1, {static_cast<int>(dx), static_cast<int>(dy)});
    // First each of them, then what lies in it, then the next one.
    std::vector<int>   order;
    std::vector<Value> all;
    double             dots = 0.0;
    for (int at = t.rims[1].child; at >= 0;) {
        Rim& r  = t.rims[static_cast<size_t>(at)];
        r.place = static_cast<int>(order.size());
        order.push_back(at), dots += static_cast<double>(r.spots.size());
        if (r.child >= 0) at = r.child;
        else {
            while (at > 1 && t.rims[static_cast<size_t>(at)].next < 0) at = t.rims[static_cast<size_t>(at)].parent;
            at = at > 1 ? t.rims[static_cast<size_t>(at)].next : -1;
        }
    }
    std::vector<Spot> tree;
    const auto        place = [&](int k) { return k > 1 ? t.rims[static_cast<size_t>(k)].place : -1; };
    for (int k : order) {
        const Rim& r = t.rims[static_cast<size_t>(k)];
        all.push_back(spotsOf(c.m, r.spots));
        tree.push_back({place(r.next), place(r.before)}), tree.push_back({place(r.child), place(r.parent)});
    }
    c.m.reckon(3.0 * a.h * a.w + 20.0 * dots);
    Value hierarchy = Value::none();
    if (!order.empty()) {
        hierarchy = newArray(c.m, Number::I32, {1, static_cast<long long>(order.size()), 4});
        std::memcpy(arrayOf(hierarchy).at(), tree.data(), tree.size() * sizeof(Spot));
    }
    return c.give(tuple(c.m, {tuple(c.m, std::move(all)), hierarchy}));
}

// ---- What one measures on them ----------------------------------------------------------------------------------------------------------------------------------------
double areaOf(const std::vector<Dot>& p) {
    double r = 0.0;
    for (size_t k = 0; k < p.size(); ++k) {
        const Dot& a = p[k ? k - 1 : p.size() - 1];
        r += static_cast<double>(static_cast<float>(a.x)) * static_cast<double>(static_cast<float>(p[k].y)) - static_cast<double>(static_cast<float>(a.y)) * static_cast<double>(static_cast<float>(p[k].x));
    }
    return r * 0.5;
}
Did contourArea(Call& c) {
    const Outline o = outlineIn(c, 0, "contour", "contourArea");
    const double  a = areaOf(o.dots);
    c.m.reckon(4.0 * static_cast<double>(o.dots.size()));
    return c.give(number(c.yes(1, "oriented", false) ? a : std::fabs(a)));
}
Did arcLength(Call& c) {
    const Outline o      = outlineIn(c, 0, "curve", "arcLength");
    const bool    closed = c.yes(1, "closed", false);
    double        r = 0.0;
    for (size_t k = closed ? 0 : 1; k < o.dots.size() && o.dots.size() > 1; ++k) {
        const Dot&  a = o.dots[k ? k - 1 : o.dots.size() - 1];
        const float dx = static_cast<float>(o.dots[k].x) - static_cast<float>(a.x), dy = static_cast<float>(o.dots[k].y) - static_cast<float>(a.y);
        r += static_cast<double>(std::sqrt(dx * dx + dy * dy));
    }
    c.m.reckon(6.0 * static_cast<double>(o.dots.size()));
    return c.give(number(r));
}
Did boundingRect(Call& c) {
    const Mat a = matIn(c, 0, "array", "boundingRect");
    double    x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
    if (a.kind == Number::U8 && a.c == 1) {  // around what is not 0
        for (int y = 0; y < a.h; ++y)
            for (int x = 0; x < a.w; ++x)
                if (a.at<U8>(y)[x]) x0 = std::min<double>(x0, x), x1 = std::max<double>(x1, x), y0 = std::min<double>(y0, y), y1 = y;
    } else
        for (const Dot& d : outlineIn(c, 0, "array", "boundingRect").dots) x0 = std::min(x0, d.x), x1 = std::max(x1, d.x), y0 = std::min(y0, d.y), y1 = std::max(y1, d.y);
    c.m.reckon(static_cast<double>(a.count()));
    if (x1 < x0) return c.give(tuple(c.m, {whole(0), whole(0), whole(0), whole(0)}));
    const long long x = static_cast<long long>(std::floor(x0)), y = static_cast<long long>(std::floor(y0));
    return c.give(tuple(c.m, {whole(x), whole(y), whole(static_cast<long long>(std::floor(x1)) - x + 1), whole(static_cast<long long>(std::floor(y1)) - y + 1)}));
}
struct Near {
    float x, y;
};
constexpr float kLittle = 1.0e-4f;
float           far(const Near& a, const Near& b) { return static_cast<float>(std::sqrt(static_cast<double>(a.x - b.x) * static_cast<double>(a.x - b.x) + static_cast<double>(a.y - b.y) * static_cast<double>(a.y - b.y))); }
struct Ring {
    Near  at{};
    float r = 0.0f;
};
Ring across(const Near& a, const Near& b) { return {{(a.x + b.x) / 2.0f, (a.y + b.y) / 2.0f}, far(a, b) / 2.0f + kLittle}; }
Ring through(const Near& a, const Near& b, const Near& p) {
    const Near  v1{b.x - a.x, b.y - a.y}, v2{p.x - a.x, p.y - a.y}, m1{(a.x + b.x) / 2.0f, (a.y + b.y) / 2.0f}, m2{(a.x + p.x) / 2.0f, (a.y + p.y) / 2.0f};
    const float c1 = m1.x * v1.x + m1.y * v1.y, c2 = m2.x * v2.x + m2.y * v2.y, det = v1.x * v2.y - v1.y * v2.x;
    if (std::fabs(det) <= kLittle) {  // on one line: the two that are farthest from each other
        const float d1 = far(a, b), d2 = far(a, p), d3 = far(b, p);
        return d1 >= d2 && d1 >= d3 ? across(a, b) : d2 >= d1 && d2 >= d3 ? across(a, p) : across(b, p);
    }
    const Near m{(c1 * v2.y - c2 * v1.y) / det, (v1.x * c2 - v2.x * c1) / det};
    return {m, far(m, a) + kLittle};
}
Did minEnclosingCircle(Call& c) {
    const Outline     o = outlineIn(c, 0, "points", "minEnclosingCircle");
    std::vector<Near> p;
    for (const Dot& d : o.dots) p.push_back({static_cast<float>(d.x), static_cast<float>(d.y)});
    const size_t n = p.size();
    Ring         r;
    double       work = 0.0;
    if (n == 1) r = {p[0], kLittle};
    if (n > 1) r = across(p[0], p[1]);
    for (size_t i = 2; i < n; ++i) {
        if (far(p[i], r.at) < r.r) continue;
        r = across(p[0], p[i]);
        for (size_t j = 1; j < i; ++j) {
            if (far(p[j], r.at) < r.r) continue;
            r = across(p[i], p[j]), work += static_cast<double>(j);
            for (size_t k = 0; k < j; ++k)
                if (far(p[k], r.at) >= r.r) r = through(p[i], p[j], p[k]);
        }
        if (work > 5e7) break;
    }
    c.m.reckon(20.0 * static_cast<double>(n) + 4.0 * work);
    return c.give(tuple(c.m, {tuple(c.m, {number(static_cast<double>(r.at.x)), number(static_cast<double>(r.at.y))}), number(static_cast<double>(r.r))}));
}
int  sign(double v) { return (v > 0.0) - (v < 0.0); }
// Sklansky's way along the sorted dots from one end to the highest (or the lowest) one.
std::vector<int> halfHull(const std::vector<Dot>& p, const std::vector<int>& order, int start, int end, int down, int turn) {
    const auto at = [&](int k) -> const Dot& { return p[static_cast<size_t>(order[static_cast<size_t>(k)])]; };
    if (start == end || (at(start).x == at(end).x && at(start).y == at(end).y)) return {start};
    const int        by = end > start ? 1 : -1;
    int              before = start, now = before + by, next = now + by;
    std::vector<int> r = {before, now, next};
    end += by;
    while (next != end) {
        const double ny = at(next).y - at(now).y;
        if (sign(ny) != down) {
            const double ax = at(now).x - at(before).x, bx = at(next).x - at(now).x, ay = at(now).y - at(before).y;
            if (sign(ay * bx - ax * ny) == turn && (ax != 0.0 || ay != 0.0)) before = now, now = next, next += by, r.push_back(next);
            else if (before == start) now = next, r[1] = now, next += by, r[2] = next;
            else r[r.size() - 2] = next, now = before, before = r[r.size() - 4], r.pop_back();
        } else next += by, r.back() = next;
    }
    r.pop_back();
    return r;
}
std::vector<int> hullOf(const std::vector<Dot>& p, bool clockwise) {  // the numbers of the dots that are its corners
    std::vector<int> order(p.size()), r;
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        const Dot &u = p[static_cast<size_t>(a)], &v = p[static_cast<size_t>(b)];
        return u.x != v.x ? u.x < v.x : u.y != v.y ? u.y < v.y : a < b;
    });
    const auto at = [&](int k) -> const Dot& { return p[static_cast<size_t>(order[static_cast<size_t>(k)])]; };
    const int  n = static_cast<int>(p.size());
    int        low = 0, high = 0;
    for (int k = 1; k < n; ++k) {
        if (at(low).y > at(k).y) low = k;
        if (at(high).y < at(k).y) high = k;
    }
    if (n == 0) return r;
    if (at(0).x == at(n - 1).x && at(0).y == at(n - 1).y) return {0};
    std::vector<int> left = halfHull(p, order, 0, high, -1, 1), right = halfHull(p, order, n - 1, high, -1, -1);
    const auto       both = [&](size_t a, size_t b) {
        for (size_t k = 0; k + 1 < a; ++k) r.push_back(order[static_cast<size_t>(left[k])]);
        for (size_t k = b; k-- > 1;) r.push_back(order[static_cast<size_t>(right[k])]);
    };
    if (!clockwise) std::swap(left, right);
    both(left.size(), right.size());
    const int stop = right.size() > 2 ? right[1] : left.size() > 2 ? left[left.size() - 2] : -1;
    left = halfHull(p, order, 0, low, 1, -1), right = halfHull(p, order, n - 1, low, 1, 1);
    if (clockwise) std::swap(left, right);
    size_t a = left.size(), b = right.size();
    if (stop >= 0) {  // if all of them lie on one line, the way back is the same as that there
        const int check = a > 2 ? left[1] : a + b > 2 ? right[2 - a] : -1;
        if (check == stop || (check >= 0 && at(check).x == at(stop).x && at(check).y == at(stop).y)) a = std::min<size_t>(a, 2), b = std::min<size_t>(b, 2);
    }
    both(a, b);
    // They are turned so that their numbers go up, or down, if that is possible.
    const int m = static_cast<int>(r.size());
    if (m < 3) return r;
    const auto k = [&](int i) { return r[static_cast<size_t>(i)]; };
    int        least = 0, most = 0, ups = 0;
    for (int i = 1; i < m; ++i) {
        ups += k(i - 1) < k(i);
        if (ups > 1 && ups <= i - 2) break;
        if (k(i) < k(least)) least = i;
        if (k(i) > k(most)) most = i;
    }
    const int apart = std::abs(most - least);
    if ((apart != 1 && apart != m - 1) || (ups > 1 && ups < m - 2)) return r;
    const bool up = (most + 1) % m == least;
    int        j  = up ? least : most;
    if (j == 0) return r;
    std::vector<int> turned;
    for (int i = 0; i < m; ++i) {
        const int next = (j + 1) % m;
        turned.push_back(k(j));
        if (i < m - 1 && up != (k(j) < k(next))) return r;
        j = next;
    }
    return turned;
}
Did convexHull(Call& c) {
    const Outline          o = outlineIn(c, 0, "points", "convexHull");
    const std::vector<int> h = hullOf(o.dots, c.yes(2, "clockwise", false));
    c.m.reckon(20.0 * static_cast<double>(o.dots.size()) * std::log2(static_cast<double>(o.dots.size()) + 2.0));
    if (!c.yes(3, "returnPoints", true)) {
        const Value r = newArray(c.m, Number::I32, {static_cast<long long>(h.size()), 1});
        if (!h.empty()) std::memcpy(arrayOf(r).at(), h.data(), h.size() * sizeof(int));
        return c.give(r);
    }
    std::vector<Dot> r;
    for (int k : h) r.push_back(o.dots[static_cast<size_t>(k)]);
    return c.give(outlineOf(c.m, r, o.real));
}
Did isContourConvex(Call& c) {
    const std::vector<Dot> p = outlineIn(c, 0, "contour", "isContourConvex").dots;
    int                    way = 0;
    for (size_t k = 0; k < p.size(); ++k) {
        const Dot &a = p[k], &b = p[(k + 1) % p.size()], &d = p[(k + 2) % p.size()];
        const int  s = sign((b.x - a.x) * (d.y - b.y) - (b.y - a.y) * (d.x - b.x));
        way |= s > 0 ? 1 : s < 0 ? 2 : 3;
        if (way == 3) return c.give(Value::of(false));
    }
    return c.give(Value::of(!p.empty()));
}
Did convexityDefects(Call& c) {  // where the hull does not lie on the contour: from, to, the farthest dot, and how far it is, in 1/256
    const Outline      o = outlineIn(c, 0, "contour", "convexityDefects");
    const Mat          h = matIn(c, 1, "convexhull", "convexityDefects");
    const int          n = static_cast<int>(o.dots.size()), m = static_cast<int>(h.count());
    if (n <= 3) return c.nothing();
    if (h.kind != Number::I32 || h.c != 1 || m <= 0) assertion("hpoints > 0", "convexityDefects");
    if (m < 3) return c.nothing();
    const int* const k = h.at<int>();
    for (int i = 2; i < m; ++i)
        if ((k[i] > k[i - 1]) != (k[1] > k[0])) fault("error: (-5:Bad argument) The convex hull indices are not monotonous, which can be in the case when the input contour contains self-intersections", "convexityDefects");
    const bool       up = ((k[1] > k[0]) + (k[2] > k[1]) + (k[0] > k[2])) != 1;
    std::vector<int> r;
    int              now = k[up ? m - 1 : 0];
    for (int i = 0; i < m; ++i) {
        const int    next = k[up ? i : m - 1 - i];
        if (now < 0 || now >= n || next < 0 || next >= n) assertion("0 <= hcurr && hcurr < npoints", "convexityDefects");
        const Dot    a = o.dots[static_cast<size_t>(now)], b = o.dots[static_cast<size_t>(next)];
        const double dx = b.x - a.x, dy = b.y - a.y, by = dx == 0.0 && dy == 0.0 ? 0.0 : 1.0 / std::sqrt(dx * dx + dy * dy);
        double       most = 0.0;
        int          at   = -1;
        for (int j = now + 1; j % n != next; ++j) {
            const Dot&   p = o.dots[static_cast<size_t>(j % n)];
            const double d = std::fabs(-dy * (p.x - a.x) + dx * (p.y - a.y)) * by;
            if (d > most) most = d, at = j % n;
        }
        if (at >= 0) r.insert(r.end(), {now, next, at, rounded(most * 256.0)});
        now = next;
    }
    if (r.empty()) return c.nothing();
    const Value v = newArray(c.m, Number::I32, {static_cast<long long>(r.size() / 4), 1, 4});
    std::memcpy(arrayOf(v).at(), r.data(), r.size() * sizeof(int));
    return c.give(v);
}

// ---- Rectangles, ellipses and lines that fit best ---------------------------------------------------------------------------------------------------------------------------------
struct Tilted {
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f, turn = 0.0f;
};
Value boxOf(Machine& m, const Tilted& b) {
    const auto n = [](float v) { return number(static_cast<double>(v)); };
    return tuple(m, {tuple(m, {n(b.x), n(b.y)}), tuple(m, {n(b.w), n(b.h)}), n(b.turn)});
}
Did minAreaRect(Call& c) {  // one side of it lies on a side of the hull: each of them is tried ("rotating calipers")
    const Outline          o = outlineIn(c, 0, "points", "minAreaRect");
    const std::vector<int> h = hullOf(o.dots, false);
    const size_t           n = h.size();
    std::vector<Near>      p, v;
    Tilted                 r;
    for (int k : h) p.push_back({static_cast<float>(o.dots[static_cast<size_t>(k)].x), static_cast<float>(o.dots[static_cast<size_t>(k)].y)});
    c.m.reckon(30.0 * static_cast<double>(o.dots.size()) + 60.0 * static_cast<double>(n));
    double angle = 0.0;
    if (n > 2) {
        std::vector<float> by(n);
        size_t             at[4] = {0, 0, 0, 0};  // the lowest, the rightmost, the highest and the leftmost one
        for (size_t k = 0; k < n; ++k) {
            if (p[k].x < p[at[3]].x) at[3] = k;
            if (p[k].x > p[at[1]].x) at[1] = k;
            if (p[k].y > p[at[2]].y) at[2] = k;
            if (p[k].y < p[at[0]].y) at[0] = k;
            const Near& q = p[(k + 1) % n];
            v.push_back({q.x - p[k].x, q.y - p[k].y});
            by[k] = static_cast<float>(1.0 / std::sqrt(static_cast<double>(v[k].x) * static_cast<double>(v[k].x) + static_cast<double>(v[k].y) * static_cast<double>(v[k].y)));
        }
        float way = 0.0f;
        for (size_t k = 0; k < n && way == 0.0f; ++k) {
            const Near&  a = v[k ? k - 1 : n - 1];
            const double s = static_cast<double>(a.x) * static_cast<double>(v[k].y) - static_cast<double>(a.y) * static_cast<double>(v[k].x);
            if (s != 0.0) way = s > 0.0 ? 1.0f : -1.0f;
        }
        float  a = way, b = 0.0f, least = FLT_MAX, best[4] = {};
        size_t left = 0, low = 0;
        for (size_t k = 0; k < n; ++k) {
            const Near  t[4] = {v[at[0]], {v[at[1]].y, -v[at[1]].x}, {-v[at[2]].x, -v[at[2]].y}, {-v[at[3]].y, v[at[3]].x}};
            size_t      main = 0;
            for (size_t i = 1; i < 4; ++i)
                if (t[i].y * t[main].x - t[i].x * t[main].y < 0.0f) main = i;
            const size_t i = at[main];
            const float  x = v[i].x * by[i], y = v[i].y * by[i];
            a = main == 0 ? x : main == 1 ? y : main == 2 ? -x : -y, b = main == 0 ? y : main == 1 ? -x : main == 2 ? -y : x;
            at[main] = (at[main] + 1) % n;
            const float width = (p[at[1]].x - p[at[3]].x) * a + (p[at[1]].y - p[at[3]].y) * b, height = -(p[at[2]].x - p[at[0]].x) * b + (p[at[2]].y - p[at[0]].y) * a, area = width * height;
            if (area <= least) least = area, left = at[3], low = at[0], best[0] = a, best[1] = width, best[2] = b, best[3] = height;
        }
        const float A1 = best[0], B1 = best[2], A2 = -best[2], B2 = best[0], C1 = A1 * p[left].x + p[left].y * B1, C2 = A2 * p[low].x + p[low].y * B2, d = 1.0f / (A1 * B2 - A2 * B1);
        const float px = (C1 * B2 - C2 * B1) * d, py = (A1 * C2 - A2 * C1) * d, ux = A1 * best[1], uy = B1 * best[1], wx = A2 * best[3], wy = B2 * best[3];
        r.x = px + (ux + wx) * 0.5f, r.y = py + (uy + wy) * 0.5f;
        r.w = static_cast<float>(std::sqrt(static_cast<double>(ux) * static_cast<double>(ux) + static_cast<double>(uy) * static_cast<double>(uy)));
        r.h = static_cast<float>(std::sqrt(static_cast<double>(wx) * static_cast<double>(wx) + static_cast<double>(wy) * static_cast<double>(wy)));
        angle = static_cast<double>(static_cast<float>(std::atan2(static_cast<double>(uy), static_cast<double>(ux))));
    } else if (n == 2) {
        const double dx = static_cast<double>(p[1].x - p[0].x), dy = static_cast<double>(p[1].y - p[0].y);
        r.x = (p[0].x + p[1].x) * 0.5f, r.y = (p[0].y + p[1].y) * 0.5f, r.w = static_cast<float>(std::sqrt(dx * dx + dy * dy));
        angle = static_cast<double>(static_cast<float>(std::atan2(dy, dx)));
    } else if (n == 1) r.x = p[0].x, r.y = p[0].y;
    r.turn = static_cast<float>(angle * 180.0 / kTurn);
    return c.give(boxOf(c.m, r));
}
bool boxIn(Call& c, const Value& v, Tilted& b) {
    std::vector<Value> all, at, size;
    const auto         f = [](const Value& n) { return static_cast<float>(n.number() ? n.real() : 0.0); };
    if (!c.m.iterate(v, all) || all.size() != 3 || !all[2].number() || !c.m.iterate(all[0], at) || !c.m.iterate(all[1], size) || at.size() != 2 || size.size() != 2) return false;
    b = {f(at[0]), f(at[1]), f(size[0]), f(size[1]), f(all[2])};
    return true;
}
Did boxPoints(Call& c) {
    Tilted b;
    if (!c.get(0, "box") || !boxIn(c, *c.get(0, "box"), b)) fault(":-1: error: (-5:Bad argument) in function 'boxPoints'\n> Overload resolution failed:\n>  - Can't parse 'box'. Expected sequence length 3", nullptr);
    const double turn = static_cast<double>(b.turn) * kTurn / 180.0;
    const float  p = static_cast<float>(std::cos(turn)) * 0.5f, q = static_cast<float>(std::sin(turn)) * 0.5f;
    std::vector<float> r = {b.x - q * b.h - p * b.w, b.y + p * b.h - q * b.w, b.x + q * b.h - p * b.w, b.y - p * b.h - q * b.w};
    r.insert(r.end(), {2 * b.x - r[0], 2 * b.y - r[1], 2 * b.x - r[2], 2 * b.y - r[3]});
    return c.give(reals(c.m, {4, 2}, r));
}
bool leastSquares(const std::vector<std::vector<double>>& rows, const std::vector<double>& right, std::vector<double>& x) {
    const size_t                     n = rows[0].size();
    std::vector<std::vector<double>> a(n, std::vector<double>(n + 1, 0.0));
    for (size_t r = 0; r < rows.size(); ++r)
        for (size_t i = 0; i < n; ++i) {
            for (size_t j = 0; j < n; ++j) a[i][j] += rows[r][i] * rows[r][j];
            a[i][n] += rows[r][i] * right[r];
        }
    for (size_t k = 0; k < n; ++k) {
        size_t best = k;
        for (size_t j = k + 1; j < n; ++j)
            if (std::fabs(a[j][k]) > std::fabs(a[best][k])) best = j;
        if (std::fabs(a[best][k]) < 1e-14) return false;
        std::swap(a[k], a[best]);
        for (size_t j = 0; j < n; ++j) {
            if (j == k) continue;
            const double by = a[j][k] / a[k][k];
            for (size_t i = k; i <= n; ++i) a[j][i] -= by * a[k][i];
        }
    }
    x.resize(n);
    for (size_t k = 0; k < n; ++k) x[k] = a[k][n] / a[k][k];
    return true;
}
Did fitEllipse(Call& c) {
    static constexpr char kFn[] = "fitEllipseNoDirect";
    std::vector<Dot>      p     = outlineIn(c, 0, "points", "fitEllipse").dots;
    if (p.size() < 5) fault("error: (-201:Incorrect size of input array) There should be at least 5 points to fit the ellipse", "fitEllipse");
    double cx = 0.0, cy = 0.0, s = 0.0;
    for (const Dot& d : p) cx += d.x, cy += d.y;
    cx /= static_cast<double>(p.size()), cy /= static_cast<double>(p.size());
    for (const Dot& d : p) s += std::fabs(d.x - cx) + std::fabs(d.y - cy);
    const double                     scale = 100.0 / std::max(s, static_cast<double>(FLT_EPSILON));
    std::vector<std::vector<double>> rows;
    std::vector<double>              right(p.size(), 10000.0), g, m;
    const auto                       found = [&] {
        rows.clear();
        for (const Dot& d : p) {
            const double x = (d.x - cx) * scale, y = (d.y - cy) * scale;
            rows.push_back({-x * x, -y * y, -x * y, x, y});
        }
        return leastSquares(rows, right, g) && leastSquares({{2.0 * g[0], g[2]}, {g[2], 2.0 * g[1]}}, {g[3], g[4]}, m);
    };
    if (!found()) {  // the points lie on a line: then each one is moved a little (by OpenCV at random)
        const double off = s / (static_cast<double>(p.size()) * 2.0) * 1e-3;
        for (size_t k = 0; k < p.size(); ++k) p[k].x += (k & 1 ? off : -off) * (k % 3 ? 1.0 : 0.4), p[k].y += (k & 2 ? off : -off) * (k % 5 ? 0.7 : 1.0);
        if (!found()) fault("error: (-2:Unspecified error) the points lie on a line", kFn);
    }
    rows.clear(), right.assign(p.size(), 1.0);
    for (const Dot& d : p) {
        const double x = (d.x - cx) * scale - m[0], y = (d.y - cy) * scale - m[1];
        rows.push_back({x * x, y * y, x * y});
    }
    if (!leastSquares(rows, right, g)) fault("error: (-2:Unspecified error) the points lie on a line", kFn);
    const double turn = -0.5 * std::atan2(g[2], g[1] - g[0]), t = std::fabs(g[2]) > 1e-8 ? g[2] / std::sin(-2.0 * turn) : g[1] - g[0];
    const auto   half = [](double v) { return v = std::fabs(v), v > 1e-8 ? std::sqrt(2.0 / v) : v; };
    Tilted       b;
    b.x = static_cast<float>(m[0] / scale + cx), b.y = static_cast<float>(m[1] / scale + cy), b.w = static_cast<float>(half(g[0] + g[1] - t) * 2.0 / scale), b.h = static_cast<float>(half(g[0] + g[1] + t) * 2.0 / scale);
    if (b.w > b.h) std::swap(b.w, b.h), b.turn = static_cast<float>(90.0 + turn * 180.0 / kTurn);
    c.m.reckon(100.0 * static_cast<double>(p.size()));
    return c.give(boxOf(c.m, b));
}
Did fitLine(Call& c) {
    const std::vector<Dot> p = outlineIn(c, 0, "points", "fitLine").dots;
    if (wholeIn(c, 1, "distType", 2) != 2) throw Trouble{"NotImplementedError", "the lab's cv2.fitLine has DIST_L2"};
    if (p.empty()) assertion("npoints2 >= 0 || npoints3 >= 0", "fitLine");
    double       x = 0.0, y = 0.0, x2 = 0.0, y2 = 0.0, xy = 0.0;
    const double n = static_cast<double>(p.size());
    for (const Dot& d : p) x += d.x, y += d.y, x2 += d.x * d.x, y2 += d.y * d.y, xy += d.x * d.y;
    x /= n, y /= n, x2 /= n, y2 /= n, xy /= n;
    const double t = std::atan2(2.0 * (xy - x * y), (x2 - x * x) - (y2 - y * y)) / 2.0;
    c.m.reckon(6.0 * n);
    return c.give(reals(c.m, {4, 1}, {static_cast<float>(std::cos(t)), static_cast<float>(std::sin(t)), static_cast<float>(x), static_cast<float>(y)}));
}

// ---- Fewer corners ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------
std::vector<Dot> simpler(const std::vector<Dot>& src, bool wantClosed, double eps) {  // Douglas and Peucker, with OpenCV's tidying at the end
    struct Slice {
        int start, end;
    };
    std::vector<Dot>   r;
    std::vector<Slice> todo;
    int                count = static_cast<int>(src.size()), pos = 0, rounds = 3;
    bool               closed = wantClosed, close = false;
    if (count == 0) return r;
    eps *= eps;
    Slice      one{0, 0}, two{0, 0};
    const auto read = [&](const std::vector<Dot>& from, int& p) {
        const Dot d = from[static_cast<size_t>(p)];
        if (++p >= count) p = 0;
        return d;
    };
    Dot start{-1e6, -1e6}, end{0.0, 0.0};
    if (!closed) {
        two.start = count, end = src.front(), start = src.back();
        if (start.x != end.x || start.y != end.y) one = {0, count - 1}, todo.push_back(one);
        else closed = true, rounds = 1;
    }
    if (closed) {  // two dots that lie far from each other
        two.start = 0;
        for (int i = 0; i < rounds; ++i) {
            double most = 0.0;
            pos   = (pos + two.start) % count;
            start = read(src, pos);
            for (int j = 1; j < count; ++j) {
                const Dot    p = read(src, pos);
                const double d = (p.x - start.x) * (p.x - start.x) + (p.y - start.y) * (p.y - start.y);
                if (d > most) most = d, two.start = j;
            }
            close = most <= eps;
        }
        if (!close) {
            two.end = one.start = pos % count;
            one.end = two.start = (two.start + one.start) % count;
            todo.push_back(two), todo.push_back(one);
        } else r.push_back(start);
    }
    while (!todo.empty()) {
        one = todo.back(), todo.pop_back();
        end = src[static_cast<size_t>(one.end)], pos = one.start, start = read(src, pos);
        if (pos != one.end) {
            const double dx = end.x - start.x, dy = end.y - start.y;
            double       most = 0.0;
            while (pos != one.end) {
                const Dot    p = read(src, pos);
                const double d = std::fabs((p.y - start.y) * dx - (p.x - start.x) * dy);
                if (d > most) most = d, two.start = (pos + count - 1) % count;
            }
            close = most * most <= eps * (dx * dx + dy * dy);
        } else close = true, start = src[static_cast<size_t>(one.start)];
        if (close) r.push_back(start);
        else two.end = one.end, one.end = two.start, todo.push_back(two), todo.push_back(one);
    }
    if (!closed) r.push_back(src.back());
    // What lies almost on a straight line is taken out.
    closed = wantClosed;
    count  = static_cast<int>(r.size());
    int left = count;
    pos      = closed ? count - 1 : 0;
    start    = read(r, pos);
    int put  = pos;
    Dot p    = read(r, pos);
    for (int i = !closed; i < count - !closed && left > 2; ++i) {
        end = read(r, pos);
        const double dx = end.x - start.x, dy = end.y - start.y, d = std::fabs((p.x - start.x) * dy - (p.y - start.y) * dx), on = (p.x - start.x) * (end.x - p.x) + (p.y - start.y) * (end.y - p.y);
        if (d * d <= 0.5 * eps * (dx * dx + dy * dy) && dx != 0.0 && dy != 0.0 && on >= 0.0) {
            --left, r[static_cast<size_t>(put)] = start = end;
            if (++put >= count) put = 0;
            p = read(r, pos), ++i;
            continue;
        }
        r[static_cast<size_t>(put)] = start = p;
        if (++put >= count) put = 0;
        p = end;
    }
    if (!closed) r[static_cast<size_t>(put)] = p;
    r.resize(static_cast<size_t>(left));
    return r;
}
Did approxPolyDP(Call& c) {
    const Outline o   = outlineIn(c, 0, "curve", "approxPolyDP");
    const double  eps = numberIn(c, 1, "epsilon", 0.0);
    if (eps < 0.0 || !(eps < 1e30)) fault("error: (-211:One of the arguments' values is out of range) Epsilon not valid.", "approxPolyDP");
    c.m.reckon(15.0 * static_cast<double>(o.dots.size()) * std::log2(static_cast<double>(o.dots.size()) + 2.0));
    return c.give(outlineOf(c.m, simpler(o.dots, c.yes(2, "closed", false), eps), o.real));
}
Did pointPolygonTest(Call& c) {
    const std::vector<Dot> p = outlineIn(c, 0, "contour", "pointPolygonTest").dots;
    double                 x = 0.0, y = 0.0, least = DBL_MAX;
    pairIn(c, 1, "pt", x, y);
    const bool measure = c.yes(2, "measureDist", false);
    x = static_cast<double>(static_cast<float>(x)), y = static_cast<double>(static_cast<float>(y));
    c.m.reckon(10.0 * static_cast<double>(p.size()));
    if (p.empty()) return c.give(number(measure ? -DBL_MAX : -1.0));
    bool in = false;
    for (size_t k = 0; k < p.size(); ++k) {
        const Dot &  a = p[k ? k - 1 : p.size() - 1], &b = p[k];
        const double dx = b.x - a.x, dy = b.y - a.y, u = x - a.x, v = y - a.y, long2 = dx * dx + dy * dy, t = u * dx + v * dy;
        const double d = t <= 0.0 || long2 == 0.0 ? u * u + v * v : t >= long2 ? (x - b.x) * (x - b.x) + (y - b.y) * (y - b.y) : (dy * u - dx * v) * (dy * u - dx * v) / long2;
        least = std::min(least, d);
        if ((a.y <= y) != (b.y <= y) && (dy < 0.0 ? dy * u - dx * v : dx * v - dy * u) > 0.0) in = !in;
    }
    if (least == 0.0) return c.give(number(0.0));
    return c.give(number((in ? 1.0 : -1.0) * (measure ? std::sqrt(least) : 1.0)));
}

// ---- Moments ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
Did moments(Call& c) {  // the ten sums; books_vision.cpp works out the others
    const Mat             a = matIn(c, 0, "array", "moments");
    std::array<double, 10> m{};  // 00 10 01 20 11 02 30 21 12 03
    const bool line = (a.kind == Number::I32 || a.kind == Number::F32) && ((a.c == 2 && (a.w == 1 || a.h == 1)) || (a.c == 1 && a.w == 2));
    if (a.empty()) return c.give(tuple(c.m, std::vector<Value>(10, number(0.0))));
    if (line) {
        const std::vector<Dot> p = outlineIn(c, 0, "array", "moments").dots;
        std::array<double, 10> s{};
        for (size_t k = 0; k < p.size(); ++k) {
            const Dot &  o = p[k ? k - 1 : p.size() - 1], &q = p[k];
            const double x2 = q.x * q.x, y2 = q.y * q.y, u2 = o.x * o.x, v2 = o.y * o.y, d = o.x * q.y - q.x * o.y, X = o.x + q.x, Y = o.y + q.y;
            s[0] += d, s[1] += d * X, s[2] += d * Y, s[3] += d * (o.x * X + x2), s[4] += d * (o.x * (Y + o.y) + q.x * (Y + q.y)), s[5] += d * (o.y * Y + y2), s[6] += d * X * (u2 + x2), s[9] += d * Y * (v2 + y2);
            s[7] += d * (u2 * (3 * o.y + q.y) + 2 * q.x * o.x * Y + x2 * (o.y + 3 * q.y)), s[8] += d * (v2 * (3 * o.x + q.x) + 2 * q.y * o.y * X + y2 * (o.x + 3 * q.x));
        }
        if (std::fabs(s[0]) > FLT_EPSILON) {
            static constexpr double kBy[10] = {0.5, 1.0 / 6, 1.0 / 6, 1.0 / 12, 1.0 / 24, 1.0 / 12, 0.05, 1.0 / 60, 1.0 / 60, 0.05};
            for (size_t k = 0; k < 10; ++k) m[k] = s[k] * (s[0] > 0.0 ? kBy[k] : -kBy[k]);
        }
        c.m.reckon(50.0 * static_cast<double>(p.size()));
    } else {
        if (a.c != 1) assertion("src.channels() == 1", "moments");
        const bool flat = c.yes(1, "binaryImage", false);
        withKind(a.kind, [&](auto t) {
            using T = decltype(t);
            for (int y = 0; y < a.h; ++y) {
                double x0 = 0.0, x1 = 0.0, x2 = 0.0, x3 = 0.0;
                for (int x = 0; x < a.w; ++x) {
                    const double v = flat ? (a.at<T>(y)[x] != T(0) ? 1.0 : 0.0) : static_cast<double>(a.at<T>(y)[x]), xv = x * v;
                    x0 += v, x1 += xv, x2 += x * xv, x3 += static_cast<double>(x) * x * xv;
                }
                const double Y = y;
                m[0] += x0, m[1] += x1, m[2] += Y * x0, m[3] += x2, m[4] += Y * x1, m[5] += Y * Y * x0, m[6] += x3, m[7] += Y * x2, m[8] += Y * Y * x1, m[9] += Y * Y * Y * x0;
            }
        });
        c.m.reckon(4.0 * static_cast<double>(a.count()));
    }
    std::vector<Value> r;
    for (double v : m) r.push_back(number(v));
    return c.give(tuple(c.m, std::move(r)));
}

// ---- Spots that hang together --------------------------------------------------------------------------------------------------------------------------------------------------------------------------
Did components(Call& c) {  // components(image, connectivity, stats)
    static constexpr char kFn[] = "connectedComponents_sub1";
    const Mat a     = matIn(c, 0, "image", kFn);
    const int ways  = wholeIn(c, 1, "connectivity", 8);
    if (a.kind != Number::U8 || a.c != 1) assertion("iDepth == CV_8U || iDepth == CV_8S", kFn);
    if (ways != 4 && ways != 8) assertion("connectivity == 8 || connectivity == 4", kFn);
    const size_t     w = static_cast<size_t>(a.w), n = static_cast<size_t>(a.h) * w;
    std::vector<int> root(n);
    const auto       find = [&](int k) {
        while (root[static_cast<size_t>(k)] != k) k = root[static_cast<size_t>(k)] = root[static_cast<size_t>(root[static_cast<size_t>(k)])];
        return k;
    };
    const U8* const p = a.at<U8>();
    for (int y = 0; y < a.h; ++y)
        for (int x = 0; x < a.w; ++x) {
            const size_t k = static_cast<size_t>(y) * w + static_cast<size_t>(x);
            root[k] = static_cast<int>(k);
            if (!p[k]) continue;
            const auto join = [&](size_t o) {
                if (!p[o]) return;
                const int u = find(static_cast<int>(o)), v = find(static_cast<int>(k));
                if (u != v) root[static_cast<size_t>(std::max(u, v))] = std::min(u, v);
            };
            if (x) join(k - 1);
            if (y) join(k - w);
            if (y && ways == 8 && x) join(k - w - 1);
            if (y && ways == 8 && x + 1 < a.w) join(k - w + 1);
        }
    // Their numbers: in the order in which one meets them. (With 8 ways OpenCV goes over blocks of 2 x 2 dots.)
    Mat              r = newMat(c.m, a.h, a.w, 1, Number::I32);
    std::vector<int> number2(n, 0);
    int              count = 1;
    const int        block = ways == 8 ? 2 : 1;
    for (int y = 0; y < a.h; y += block)
        for (int x = 0; x < a.w; x += block)
            for (int j = y; j < std::min(a.h, y + block); ++j)
                for (int i = x; i < std::min(a.w, x + block); ++i) {
                    const size_t k = static_cast<size_t>(j) * w + static_cast<size_t>(i);
                    if (!p[k]) continue;
                    int& at = number2[static_cast<size_t>(find(static_cast<int>(k)))];
                    if (!at) at = count++;
                    r.at<int>()[k] = at;
                }
    c.m.reckon(6.0 * static_cast<double>(n));
    if (!c.yes(2, "stats", false)) return c.give(tuple(c.m, {whole(count), r.held}));
    Mat                 s = newMat(c.m, count, 5, 1, Number::I32), m = newMat(c.m, count, 2, 1, Number::F64);
    std::vector<double> sx(static_cast<size_t>(count), 0.0), sy(sx);
    for (int k = 0; k < count; ++k) s.at<int>(k)[0] = s.at<int>(k)[1] = 2147483647, s.at<int>(k)[2] = s.at<int>(k)[3] = -1;
    for (int y = 0; y < a.h; ++y)
        for (int x = 0; x < a.w; ++x) {
            const int  k = r.at<int>(y)[x];
            int* const q = s.at<int>(k);
            q[0] = std::min(q[0], x), q[1] = std::min(q[1], y), q[2] = std::max(q[2], x), q[3] = std::max(q[3], y), ++q[4];
            sx[static_cast<size_t>(k)] += x, sy[static_cast<size_t>(k)] += y;
        }
    for (int k = 0; k < count; ++k) {
        int* const q = s.at<int>(k);
        if (q[4] == 0) {  // (nothing at all is 0)
            q[0] = -1, q[1] = -1, q[2] = 0, q[3] = 0;
            m.at<double>(k)[0] = m.at<double>(k)[1] = std::numeric_limits<double>::quiet_NaN();
            continue;
        }
        q[2] -= q[0] - 1, q[3] -= q[1] - 1;
        m.at<double>(k)[0] = sx[static_cast<size_t>(k)] / q[4], m.at<double>(k)[1] = sy[static_cast<size_t>(k)] / q[4];
    }
    return c.give(tuple(c.m, {whole(count), r.held, s.held, m.held}));
}
Did findNonZero(Call& c) {
    const Mat         a = matIn(c, 0, "src", "findNonZero");
    std::vector<Spot> r;
    if (a.c != 1) assertion("src.channels() == 1 && src.dims == 2", "findNonZero");
    withKind(a.kind, [&](auto t) {
        using T = decltype(t);
        for (int y = 0; y < a.h; ++y)
            for (int x = 0; x < a.w; ++x)
                if (a.at<T>(y)[x] != T(0)) r.push_back({x, y});
    });
    c.m.reckon(static_cast<double>(a.count()));
    return r.empty() ? c.nothing() : c.give(spotsOf(c.m, r));
}
Did floodFill(Call& c) {  // floodFill(image, mask, seedPoint, newVal, loDiff, upDiff, flags) -> (how many, image, mask, rect)
    static constexpr char kFn[] = "floodFill";
    const Value* const    v = c.get(0, "image");
    const Mat             a = matIn(c, 0, "image", kFn);
    double                sx = 0.0, sy = 0.0;
    pairIn(c, 2, "seedPoint", sx, sy);
    const std::array<double, 4> with = scalarIn(c, 3, "newVal", {}), low = scalarIn(c, 4, "loDiff", {}), high = scalarIn(c, 5, "upDiff", {});
    const int                   flags = wholeIn(c, 6, "flags", 4), ways = (flags & 255) == 8 ? 8 : 4, x0 = static_cast<int>(sx), y0 = static_cast<int>(sy), mark = (flags >> 8) & 255 ? (flags >> 8) & 255 : 1;
    const bool                  fixed = flags & (1 << 16), only = flags & (1 << 17);
    if (x0 < 0 || y0 < 0 || x0 >= a.w || y0 >= a.h) fault("error: (-211:One of the arguments' values is out of range) Seed point is outside of image", kFn);
    const Mat mask = given(c, 1, "mask") ? matIn(c, 1, "mask", kFn) : newMat(c.m, a.h + 2, a.w + 2, 1, Number::U8);
    if (mask.kind != Number::U8 || mask.h != a.h + 2 || mask.w != a.w + 2) assertion("mask.rows == size.height+2 && mask.cols == size.width+2", kFn);
    std::memset(mask.at<U8>(), 1, mask.row()), std::memset(mask.at<U8>(mask.h - 1), 1, mask.row());  // (its rim is a wall, and stays there)
    for (int y = 0; y < mask.h; ++y) mask.at<U8>(y)[0] = mask.at<U8>(y)[mask.w - 1] = 1;
    const size_t      e = static_cast<size_t>(a.c);
    std::vector<Spot> open = {{x0, y0}};
    int               l = x0, r = x0, t = y0, b = y0;
    long long         count = 0;
    withKind(a.kind, [&](auto z) {
        using T = decltype(z);
        const std::vector<T> old(a.at<T>(), a.at<T>() + a.count());
        const auto           at   = [&](int x, int y) { return &old[(static_cast<size_t>(y) * static_cast<size_t>(a.w) + static_cast<size_t>(x)) * e]; };
        const auto           like = [&](const T* p, const T* q) {
            for (size_t k = 0; k < e; ++k) {
                const double d = static_cast<double>(p[k]) - static_cast<double>(q[k]);
                if (d < -low[k % 4] || d > high[k % 4]) return false;
            }
            return true;
        };
        const auto fill = [&](int x, int y) {
            mask.at<U8>(y + 1)[x + 1] = static_cast<U8>(mark);
            if (!only)
                for (size_t k = 0; k < e; ++k) a.at<T>(y)[static_cast<size_t>(x) * e + k] = fit<T>(with[k % 4]);
            l = std::min(l, x), r = std::max(r, x), t = std::min(t, y), b = std::max(b, y), ++count;
        };
        if (mask.at<U8>(y0 + 1)[x0 + 1]) return;
        fill(x0, y0);
        while (!open.empty()) {
            const Spot s = open.back();
            open.pop_back();
            for (int k = 0; k < 8; k += ways == 8 ? 1 : 2) {
                const int x = s.x + kRound[k].x, y = s.y + kRound[k].y;
                if (x < 0 || y < 0 || x >= a.w || y >= a.h || mask.at<U8>(y + 1)[x + 1] || !like(at(x, y), fixed ? at(x0, y0) : at(s.x, s.y))) continue;
                fill(x, y), open.push_back({x, y});
            }
        }
    });
    const auto back = [&](const Value& to, const Mat& from) {
        if (to.is(Sort::Array) && arrayOf(to).all != arrayOf(from.held).all && arrayOf(to).open) copyInto(c.m, arrayOf(to), from.held);
    };
    back(*v, a);
    if (given(c, 1, "mask")) back(*c.get(1, "mask"), mask);
    c.m.reckon(10.0 * static_cast<double>(count));
    const Value rect = count ? tuple(c.m, {whole(l), whole(t), whole(r - l + 1), whole(b - t + 1)}) : tuple(c.m, {whole(0), whole(0), whole(0), whole(0)});
    return c.give(tuple(c.m, {whole(count), *v, given(c, 1, "mask") ? *c.get(1, "mask") : mask.held, rect}));
}

// ---- Lines and circles: each dot of an edge votes for those that it could lie on -------------------------------------------------------------------------------------------------------------------------
int angles(double least, double most, double step) {
    int n = static_cast<int>(std::floor((most - least) / step)) + 1;
    if (n > 1 && std::fabs(kTurn - (n - 1) * step) < step / 2) --n;
    return n;
}
Did houghLines(Call& c) {
    static constexpr char kFn[] = "HoughLines";
    const Mat    a = matIn(c, 0, "image", kFn);
    const float  rho = static_cast<float>(numberIn(c, 1, "rho", 1.0)), theta = static_cast<float>(numberIn(c, 2, "theta", 0.017453292519943295));
    const int    least = wholeIn(c, 3, "threshold", 100);
    const double from = numberIn(c, 7, "min_theta", 0.0), to = numberIn(c, 8, "max_theta", kTurn);
    if (a.kind != Number::U8 || a.c != 1) assertion("img.type() == CV_8UC1", kFn);
    if (rho <= 0.0f || theta <= 0.0f || to < from) assertion("rho > 0 && theta > 0", kFn);
    const int           n = angles(from, to, static_cast<double>(theta)), many = rounded(static_cast<float>((a.w + a.h) * 2 + 1) / rho);
    std::vector<float>  s, k;
    for (int i = 0; i < n; ++i) {
        const double turn = from + i * static_cast<double>(theta);
        s.push_back(static_cast<float>(std::sin(turn) * static_cast<double>(1.0f / rho))), k.push_back(static_cast<float>(std::cos(turn) * static_cast<double>(1.0f / rho)));
    }
    const int         wide = many + 2;
    std::vector<int>  votes(static_cast<size_t>(n + 2) * static_cast<size_t>(wide), 0), best;
    double            dots = 0.0;
    for (int y = 0; y < a.h; ++y)
        for (int x = 0; x < a.w; ++x) {
            if (!a.at<U8>(y)[x]) continue;
            dots += 1.0;
            for (int i = 0; i < n; ++i) ++votes[static_cast<size_t>((i + 1) * wide + rounded(static_cast<float>(x) * k[static_cast<size_t>(i)] + static_cast<float>(y) * s[static_cast<size_t>(i)]) + (many - 1) / 2 + 1)];
        }
    c.m.reckon(3.0 * n * dots + 4.0 * static_cast<double>(votes.size()) + static_cast<double>(a.count()));
    const auto v = [&](int at) { return votes[static_cast<size_t>(at)]; };
    for (int r = 0; r < many; ++r)
        for (int i = 0; i < n; ++i) {
            const int at = (i + 1) * wide + r + 1;
            if (v(at) > least && v(at) > v(at - 1) && v(at) >= v(at + 1) && v(at) > v(at - wide) && v(at) >= v(at + wide)) best.push_back(at);
        }
    if (best.empty()) return c.nothing();
    std::sort(best.begin(), best.end(), [&](int p, int q) { return v(p) != v(q) ? v(p) > v(q) : p < q; });
    std::vector<float> r;
    for (int at : best) {
        const int i = at / wide - 1;
        r.push_back((static_cast<float>(at - (i + 1) * wide - 1) - static_cast<float>(many - 1) * 0.5f) * rho), r.push_back(static_cast<float>(from) + static_cast<float>(i) * theta);
    }
    return c.give(reals(c.m, {static_cast<long long>(best.size()), 1, 2}, r));
}
Did houghLinesP(Call& c) {
    static constexpr char kFn[] = "HoughLinesP";
    const Mat   a = matIn(c, 0, "image", kFn);
    const float rho = static_cast<float>(numberIn(c, 1, "rho", 1.0)), theta = static_cast<float>(numberIn(c, 2, "theta", 0.017453292519943295));
    const int   least = wholeIn(c, 3, "threshold", 50), shortest = rounded(numberIn(c, 5, "minLineLength", 0.0)), gapMost = rounded(numberIn(c, 6, "maxLineGap", 0.0)), w = a.w, h = a.h;
    if (a.kind != Number::U8 || a.c != 1) assertion("image.type() == CV_8UC1", "HoughLinesProbabilistic");
    if (rho <= 0.0f || theta <= 0.0f) assertion("rho > 0 && theta > 0", kFn);
    const int          n = angles(0.0, kTurn, static_cast<double>(theta)), many = rounded(static_cast<float>((w + h) * 2 + 1) / rho);
    std::vector<int>   votes(static_cast<size_t>(n) * static_cast<size_t>(many), 0);
    std::vector<float> k(static_cast<size_t>(n)), s(k);
    for (int i = 0; i < n; ++i) k[static_cast<size_t>(i)] = static_cast<float>(std::cos(static_cast<double>(i) * static_cast<double>(theta)) * static_cast<double>(1.0f / rho)), s[static_cast<size_t>(i)] = static_cast<float>(std::sin(static_cast<double>(i) * static_cast<double>(theta)) * static_cast<double>(1.0f / rho));
    std::vector<U8>   mask(a.count(), U8(0));
    std::vector<Spot> dots;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (a.at<U8>(y)[x]) mask[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] = 1, dots.push_back({x, y});
    c.m.reckon(4.0 * n * static_cast<double>(dots.size()) + static_cast<double>(a.count()));
    std::vector<int> r;
    std::uint64_t    state = ~std::uint64_t{0};  // the dots are taken by chance, with OpenCV's own numbers
    const auto       place = [&](int i, int x, int y) { return static_cast<size_t>(i) * static_cast<size_t>(many) + static_cast<size_t>(rounded(static_cast<float>(x) * k[static_cast<size_t>(i)] + static_cast<float>(y) * s[static_cast<size_t>(i)]) + (many - 1) / 2); };
    for (int count = static_cast<int>(dots.size()); count > 0; --count) {
        state = static_cast<std::uint64_t>(static_cast<std::uint32_t>(state)) * 4164903690u + (state >> 32);
        const size_t at = static_cast<std::uint32_t>(state) % static_cast<std::uint32_t>(count);
        const Spot   p  = dots[at];
        dots[at] = dots[static_cast<size_t>(count - 1)];
        if (!mask[static_cast<size_t>(p.y) * static_cast<size_t>(w) + static_cast<size_t>(p.x)]) continue;
        int most = least - 1, best = 0;
        for (int i = 0; i < n; ++i)
            if (const int v = ++votes[place(i, p.x, p.y)]; v > most) most = v, best = i;
        if (most < least) continue;
        // From here along the line, both ways.
        constexpr int kShift = 16;
        const float   dirX = -s[static_cast<size_t>(best)], dirY = k[static_cast<size_t>(best)];
        const bool    flat = std::fabs(dirX) > std::fabs(dirY);
        int           x0 = p.x, y0 = p.y, dx0, dy0;
        if (flat) dx0 = dirX > 0.0f ? 1 : -1, dy0 = rounded(dirY * static_cast<float>(1 << kShift) / std::fabs(dirX)), y0 = (y0 << kShift) + (1 << (kShift - 1));
        else dy0 = dirY > 0.0f ? 1 : -1, dx0 = rounded(dirX * static_cast<float>(1 << kShift) / std::fabs(dirY)), x0 = (x0 << kShift) + (1 << (kShift - 1));
        Spot       ends[2] = {p, p};
        const auto spot = [&](int x, int y) { return flat ? Spot{x, y >> kShift} : Spot{x >> kShift, y}; };
        for (int way = 0; way < 2; ++way) {
            int gap = 0;
            for (int x = x0, y = y0;; x += way ? -dx0 : dx0, y += way ? -dy0 : dy0) {
                const Spot q = spot(x, y);
                if (q.x < 0 || q.x >= w || q.y < 0 || q.y >= h) break;
                if (mask[static_cast<size_t>(q.y) * static_cast<size_t>(w) + static_cast<size_t>(q.x)]) gap = 0, ends[way] = q;
                else if (++gap > gapMost) break;
            }
        }
        const bool good = std::abs(ends[1].x - ends[0].x) >= shortest || std::abs(ends[1].y - ends[0].y) >= shortest;
        for (int way = 0; way < 2; ++way)
            for (int x = x0, y = y0;; x += way ? -dx0 : dx0, y += way ? -dy0 : dy0) {
                const Spot q  = spot(x, y);
                U8&        on = mask[static_cast<size_t>(q.y) * static_cast<size_t>(w) + static_cast<size_t>(q.x)];
                if (on && good)
                    for (int i = 0; i < n; ++i) --votes[place(i, q.x, q.y)];
                on = 0;
                if (q == ends[way]) break;
            }
        if (good) r.insert(r.end(), {ends[0].x, ends[0].y, ends[1].x, ends[1].y});
    }
    if (r.empty()) return c.nothing();
    const Value v = newArray(c.m, Number::I32, {static_cast<long long>(r.size() / 4), 1, 4});
    std::memcpy(arrayOf(v).at(), r.data(), r.size() * sizeof(int));
    return c.give(v);
}
Did houghCircles(Call& c) {
    static constexpr char kFn[] = "HoughCircles";
    const Mat    a = matIn(c, 0, "image", kFn);
    const int    how = wholeIn(c, 1, "method", 3);
    const float  dp = std::max(static_cast<float>(numberIn(c, 2, "dp", 1.0)), 1.0f), apart = static_cast<float>(numberIn(c, 3, "minDist", 1.0));
    const double edge = numberIn(c, 5, "param1", 100.0), enough = numberIn(c, 6, "param2", 100.0);
    int          low = std::max(0, wholeIn(c, 7, "minRadius", 0)), high = wholeIn(c, 8, "maxRadius", 0);
    if (how != 3) throw Trouble{"NotImplementedError", "the lab's cv2.HoughCircles has HOUGH_GRADIENT"};
    if (a.kind != Number::U8 || a.c != 1 || a.empty()) assertion("!_image.empty() && _image.type() == CV_8UC1 && (_image.isMat() || _image.isUMat())", kFn);
    if (apart <= 0.0f || edge <= 0.0 || enough <= 0.0) assertion("dp > 0 && minDist > 0 && param1 > 0 && param2 > 0", kFn);
    const bool centresOnly = high < 0;
    if (high <= 0) high = std::max(a.h, a.w);
    else if (high <= low) high = low + 2;
    const int   least = rounded(enough), canny1 = rounded(edge), w = static_cast<int>(std::ceil(static_cast<float>(a.w) / dp)), h = static_cast<int>(std::ceil(static_cast<float>(a.h) / dp)), wide = w + 2;
    const Mat   dx = sobel(c.m, a, 1, 0, 3, Number::I16, 1.0, 0.0, Replicate), dy = sobel(c.m, a, 0, 1, 3, Number::I16, 1.0, 0.0, Replicate), edges = canny(c.m, dx, dy, std::max(1, canny1 / 2), canny1, false);
    const float idp = 1.0f / dp;
    std::vector<int>  votes(static_cast<size_t>(wide) * static_cast<size_t>(h + 2), 0), centres;
    std::vector<Near> on;
    double            work = 0.0;
    for (int y = 0; y < a.h; ++y)
        for (int x = 0; x < a.w; ++x) {
            if (!edges.at<U8>(y)[x]) continue;
            const float vx = dx.at<S16>(y)[x], vy = dy.at<S16>(y)[x], size = std::sqrt(vx * vx + vy * vy);
            if (size < 1.0f) continue;
            on.push_back({static_cast<float>(x), static_cast<float>(y)});
            int       sx = rounded(vx * idp * 1024.0f / size), sy = rounded(vy * idp * 1024.0f / size);
            const int x0 = rounded(static_cast<float>(x) * idp * 1024.0f), y0 = rounded(static_cast<float>(y) * idp * 1024.0f);
            for (int way = 0; way < 2; ++way, sx = -sx, sy = -sy)
                for (int r = low, x1 = x0 + low * sx, y1 = y0 + low * sy; r <= high; ++r, x1 += sx, y1 += sy) {
                    const int x2 = x1 >> 10, y2 = y1 >> 10;
                    if (x2 < 0 || x2 >= w || y2 < 0 || y2 >= h) break;
                    ++votes[static_cast<size_t>(y2 * wide + x2)], work += 1.0;
                }
        }
    const auto v = [&](int at) { return votes[static_cast<size_t>(at)]; };
    for (int y = 1; y < h + 1; ++y)
        for (int x = 1; x < w; ++x)
            if (const int at = y * wide + x; v(at) > least && v(at) > v(at - 1) && v(at) >= v(at + 1) && v(at) > v(at - wide) && v(at) >= v(at + wide)) centres.push_back(at);
    std::sort(centres.begin(), centres.end(), [&](int p, int q) { return v(p) != v(q) ? v(p) > v(q) : p < q; });
    struct Found {
        float x, y, r;
        int   votes;
    };
    std::vector<Found> all;
    for (int at : centres) {
        const float cx = (static_cast<float>(at % wide) + 0.5f) * dp, cy = (static_cast<float>(at / wide) + 0.5f) * dp;
        if (centresOnly) {
            all.push_back({cx, cy, 0.0f, v(at)});
            continue;
        }
        const int        bins = rounded(static_cast<float>(high - low) / dp * 10.0f);
        std::vector<int> often(static_cast<size_t>(std::max(bins, 1)), 0);
        int              n = 0;
        for (const Near& p : on) {
            const float d2 = (p.x - cx) * (p.x - cx) + (p.y - cy) * (p.y - cy);
            if (d2 < static_cast<float>(low * low) || d2 > static_cast<float>(high * high)) continue;
            ++often[static_cast<size_t>(std::clamp(rounded((std::sqrt(d2) - static_cast<float>(low)) / dp * 10.0f), 0, bins - 1))], ++n;
        }
        work += 6.0 * static_cast<double>(on.size());
        int   most = 0;
        float best = 0.0f;
        for (int j = n ? bins - 1 : 0; j > 0; --j) {
            if (!often[static_cast<size_t>(j)]) continue;
            const int top = j;
            int       some = 0;
            for (; j > top - 10 && j >= 0; --j) some += often[static_cast<size_t>(j)];
            const float r = static_cast<float>(top + j) / 2.0f / 10.0f * dp + static_cast<float>(low);
            if (static_cast<float>(some) * best >= static_cast<float>(most) * r || (best < FLT_EPSILON && some >= most)) best = r, most = some;
        }
        if (most > least) all.push_back({cx, cy, best, most});
    }
    if (!centresOnly) std::sort(all.begin(), all.end(), [](const Found& p, const Found& q) { return p.votes != q.votes ? p.votes > q.votes : p.r != q.r ? p.r > q.r : p.x != q.x ? p.x < q.x : p.y < q.y; });
    std::vector<Found> kept;
    for (const Found& f : all) {
        bool free = true;
        for (const Found& o : kept) free = free && (f.x - o.x) * (f.x - o.x) + (f.y - o.y) * (f.y - o.y) >= apart * apart;
        if (free) kept.push_back(f);
    }
    c.m.reckon(20.0 * static_cast<double>(a.count()) + 2.0 * work);
    if (kept.empty()) return c.nothing();
    std::vector<float> r;
    for (const Found& f : kept) r.insert(r.end(), {f.x, f.y, f.r});
    return c.give(reals(c.m, {1, static_cast<long long>(kept.size()), 3}, r));
}

// ---- Where a small picture is found in a large one ------------------------------------------------------------------------------------------------------------------------------------------------------------
Did matchTemplate(Call& c) {
    static constexpr char kFn[] = "matchTemplate";
    Mat       a = matIn(c, 0, "image", kFn), t = matIn(c, 1, "templ", kFn);
    const int how = wholeIn(c, 2, "method", 5), e = a.c;
    if (how < 0 || how > 5) assertion("TM_SQDIFF <= method && method <= TM_CCOEFF_NORMED", kFn);
    if ((a.kind != Number::U8 && a.kind != Number::F32) || a.kind != t.kind || a.c != t.c) assertion("(depth == CV_8U || depth == CV_32F) && type == _templ.type() && _img.dims() <= 2", kFn);
    if (given(c, 4, "mask")) throw Trouble{"NotImplementedError", "the lab's cv2.matchTemplate has no mask"};
    if (a.h < t.h || a.w < t.w) {
        if (a.h > t.h || a.w > t.w) assertion("_img.size().height <= _templ.size().height && _img.size().width <= _templ.size().width", kFn);
        std::swap(a, t);
    }
    const int           h = a.h - t.h + 1, w = a.w - t.w + 1;
    const double        area = static_cast<double>(t.h) * t.w, places = static_cast<double>(h) * w;
    std::vector<double> sums(static_cast<size_t>(h) * static_cast<size_t>(w), 0.0);  // of the products
    if (a.kind == Number::U8 && places * area * e < 4e8) {
        const size_t     row = t.row();
        std::vector<S16> small(t.count());
        for (size_t k = 0; k < small.size(); ++k) small[k] = t.at<U8>()[k];
        const __m128i zero = _mm_setzero_si128();
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                long long sum = 0;
                for (int j = 0; j < t.h; ++j) {
                    const U8*        p = a.at<U8>(y + j) + x * e;
                    const S16*       q = &small[static_cast<size_t>(j) * row];
                    __m128i          s = zero;
                    size_t           k = 0;
                    for (; k + 8 <= row; k += 8) s = _mm_add_epi32(s, _mm_madd_epi16(_mm_unpacklo_epi8(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(p + k)), zero), _mm_loadu_si128(reinterpret_cast<const __m128i*>(q + k))));
                    alignas(16) int four[4];
                    _mm_store_si128(reinterpret_cast<__m128i*>(four), s);
                    sum += static_cast<long long>(four[0]) + four[1] + four[2] + four[3];
                    for (; k < row; ++k) sum += p[k] * q[k];
                }
                sums[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] = static_cast<double>(sum);
            }
    } else {
        const Mat           x = asKind(c.m, a, Number::F64), y = asKind(c.m, t, Number::F64);
        std::vector<double> big(static_cast<size_t>(a.h) * static_cast<size_t>(a.w)), few(static_cast<size_t>(t.h) * static_cast<size_t>(t.w)), part;
        for (int k = 0; k < e; ++k) {
            for (size_t i = 0; i < big.size(); ++i) big[i] = x.at<double>()[i * static_cast<size_t>(e) + static_cast<size_t>(k)];
            for (size_t i = 0; i < few.size(); ++i) few[i] = y.at<double>()[i * static_cast<size_t>(e) + static_cast<size_t>(k)];
            productsAt(big, a.h, a.w, few, t.h, t.w, part);
            for (size_t i = 0; i < sums.size(); ++i) sums[i] += a.kind == Number::U8 ? std::floor(part[i] + 0.5) : part[i];
        }
    }
    // The sums over each place of the picture, and over the template.
    const size_t        across = static_cast<size_t>(a.w) + 1;
    std::vector<double> total(across * static_cast<size_t>(a.h + 1) * static_cast<size_t>(e), 0.0), square(across * static_cast<size_t>(a.h + 1), 0.0), mean(static_cast<size_t>(e), 0.0);
    double              tt = 0.0;
    withKind(a.kind, [&](auto z) {
        using T = decltype(z);
        for (size_t k = 0; k < t.count(); ++k) mean[k % static_cast<size_t>(e)] += static_cast<double>(t.at<T>()[k]), tt += static_cast<double>(t.at<T>()[k]) * static_cast<double>(t.at<T>()[k]);
        for (int y = 0; y < a.h; ++y) {
            std::vector<double> line(static_cast<size_t>(e), 0.0);
            double              s2 = 0.0;
            for (int x = 0; x < a.w; ++x) {
                const size_t to = static_cast<size_t>(y + 1) * across + static_cast<size_t>(x + 1);
                for (int k = 0; k < e; ++k) {
                    const double v = static_cast<double>(a.at<T>(y)[x * e + k]);
                    line[static_cast<size_t>(k)] += v, s2 += v * v;
                    total[to * static_cast<size_t>(e) + static_cast<size_t>(k)] = total[(to - across) * static_cast<size_t>(e) + static_cast<size_t>(k)] + line[static_cast<size_t>(k)];
                }
                square[to] = square[to - across] + s2;
            }
        }
    });
    double ofMean = 0.0;
    for (double& v : mean) v /= area, ofMean += v * v;
    const bool   norms = how % 2 == 1, less = how >= 4;
    const double size = std::sqrt(std::max(0.0, less ? tt - ofMean * area : tt));
    Mat          r = newMat(c.m, h, w, 1, Number::F32);
    if (how == 5 && tt / area - ofMean < DBL_EPSILON) {  // the template is all of one colour
        for (size_t k = 0; k < r.count(); ++k) r.at<float>()[k] = 1.0f;
        return give(c, r, places);
    }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t p0 = static_cast<size_t>(y) * across + static_cast<size_t>(x), p1 = p0 + static_cast<size_t>(t.w), p2 = p0 + static_cast<size_t>(t.h) * across, p3 = p2 + static_cast<size_t>(t.w);
            double       v = sums[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)], own = 0.0, all = square[p3] - square[p2] - square[p1] + square[p0];
            if (less)
                for (size_t k = 0; k < static_cast<size_t>(e); ++k) {
                    const size_t n = static_cast<size_t>(e);
                    const double s = total[p3 * n + k] - total[p2 * n + k] - total[p1 * n + k] + total[p0 * n + k];
                    v -= s * mean[k], own += s * s / area;
                }
            if (how < 2) v = std::max(0.0, all - 2.0 * v + tt);
            if (norms) {
                const double under = less ? std::max(0.0, all - own) : all, by = under <= std::min(0.5, 10.0 * static_cast<double>(FLT_EPSILON) * all) ? 0.0 : std::sqrt(under) * size;
                if (std::fabs(v) < by) v /= by;
                else if (std::fabs(v) < by * 1.125) v = v > 0.0 ? 1.0 : -1.0;
                else v = how != 1 ? 0.0 : 1.0;
            }
            r.at<float>(y)[x] = static_cast<float>(v);
        }
    return give(c, r, std::min(0.5 * places * area * e, 120.0 * static_cast<double>(a.count())));
}

}  // namespace

std::vector<Dot> dotsIn(Call& c, int i, const char* name, const char* where) { return outlineIn(c, i, name, where).dots; }

const std::vector<Function>& shapeFunctions() {
    static const std::vector<Function> kAll = {
        {"findContours", findContours}, {"contourArea", contourArea}, {"arcLength", arcLength}, {"boundingRect", boundingRect}, {"minEnclosingCircle", minEnclosingCircle}, {"convexHull", convexHull}, {"isContourConvex", isContourConvex},
        {"convexityDefects", convexityDefects}, {"minAreaRect", minAreaRect}, {"boxPoints", boxPoints}, {"fitEllipse", fitEllipse}, {"fitLine", fitLine}, {"approxPolyDP", approxPolyDP}, {"pointPolygonTest", pointPolygonTest},
        {"sums", moments}, {"components", components}, {"findNonZero", findNonZero}, {"floodFill", floodFill}, {"HoughLines", houghLines}, {"HoughLinesP", houghLinesP}, {"HoughCircles", houghCircles}, {"matchTemplate", matchTemplate}};
    return kAll;
}

}  // namespace vision
}  // namespace ckt
