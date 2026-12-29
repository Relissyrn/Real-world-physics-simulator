// =============================================================================
//  circuit/network_sums.cpp  -  layers that multiply and add up
// =============================================================================
//  Matrices, filters that go over a picture, normalisation, memory cells, and the same with
//  numbers of 8 bits.
//
//  A filter's work is done by matrices too: what it sees at each place of the picture is
//  laid out as a column, for as many places at a time as fit into the processor's memory.
// =============================================================================
#include "network.hpp"
#include "network_curves.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <numeric>

namespace ckt {
namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
double steps(const Tensor& t) { return static_cast<double>(t.count()); }
double firstOf(const Tensor& t) {
    double x = 0.0;
    if (t.count() > 0) take(t.kind, t.at(), 0, 1, &x);
    return x;
}
Tensor floats(const Tensor& t) { return convert(t, Number::F32); }
Tensor doubles(const Tensor& t) { return convert(t, Number::F64); }
void   give(Pass& o, size_t i, const Tensor& t, Number k) {
    if (o.out.size() <= i) o.out.resize(i + 1);
    o.out[i] = convert(t, k);
}
size_t at0(long long n) { return static_cast<size_t>(n); }

// ---- Matrices --------------------------------------------------------------------------------------------------------------------------------------
Shape spreadOf(const Pass& o, const Shape& a, const Shape& b) {
    Shape r(std::max(a.size(), b.size()), 1);
    for (size_t k = 0; k < r.size(); ++k) {
        const long long x = k < a.size() ? a[a.size() - 1 - k] : 1, y = k < b.size() ? b[b.size() - 1 - k] : 1;
        if (x != y && x != 1 && y != 1) o.wrong("the shapes " + shapeText(a) + " and " + shapeText(b) + " do not fit together");
        r[r.size() - 1 - k] = x == 1 ? y : x;
    }
    return r;
}
struct Stack2 {  // many matrices behind each other, and which of them belong together
    Shape                                  front, shape;
    size_t                                 m, k, n;
    std::vector<std::pair<size_t, size_t>> pairs;  // the first number of each
};
Stack2 stackOf(const Pass& o, const Tensor& a, const Tensor& b) {
    Shape x = a.shape, y = b.shape;
    if (x.empty() || y.empty()) o.wrong("MatMul: a number alone is no matrix");
    const bool row = x.size() == 1, column = y.size() == 1;
    if (row) x.insert(x.begin(), 1);
    if (column) y.push_back(1);
    Stack2 s;
    s.m = at0(x[x.size() - 2]), s.k = at0(x.back()), s.n = at0(y.back());
    if (y[y.size() - 2] != x.back()) o.wrong("matmul_helper.h MatMul dimension mismatch: Left shape: " + shapeText(a.shape) + ", right shape: " + shapeText(b.shape));
    const Shape fa(x.begin(), x.end() - 2), fb(y.begin(), y.end() - 2);
    s.front = s.shape = spreadOf(o, fa, fb);
    if (!row) s.shape.push_back(static_cast<long long>(s.m));
    if (!column) s.shape.push_back(static_cast<long long>(s.n));
    const Shape sa = spreadTo(fa, s.front, 1), sb = spreadTo(fb, s.front, 1);
    Shape       i(s.front.size(), 0);
    size_t      many = 1;
    for (long long n : s.front) many *= at0(n);
    for (size_t p = 0; p < many; ++p) {
        long long u = 0, v = 0;
        for (size_t k = 0; k < i.size(); ++k) u += i[k] * sa[k], v += i[k] * sb[k];
        s.pairs.emplace_back(at0(u) * s.m * s.k, at0(v) * s.k * s.n);
        for (size_t k = i.size(); k-- > 0;) {
            if (++i[k] < s.front[k]) break;
            i[k] = 0;
        }
    }
    return s;
}
Tensor product(Pass& o, const Tensor& a, const Tensor& b) {
    const Stack2 s = stackOf(o, a, b);
    const double many = static_cast<double>(s.pairs.size()) * static_cast<double>(s.m) * static_cast<double>(s.k) * static_cast<double>(s.n);
    o.work.sums += many;
    if (a.kind == Number::F32 || a.kind == Number::F16) {
        const Tensor x = floats(a), y = floats(b);
        Tensor       r(Number::F32, s.shape);
        const auto   pieces = [&](size_t p, size_t to) { for (; p < to; ++p) addProducts(s.m, s.k, s.n, x.as<float>() + s.pairs[p].first, s.k, y.as<float>() + s.pairs[p].second, s.n, r.as<float>() + p * s.m * s.n, s.n); };
        if (s.pairs.size() < 8) pieces(0, s.pairs.size());  // (each of them is shared)
        else shareRows(s.pairs.size(), many, pieces);
        return convert(r, a.kind);
    }
    const auto plain = [&](auto zero, Number k) {
        using T = decltype(zero);
        const Tensor x = convert(a, k), y = convert(b, k);
        Tensor       r(k, s.shape);
        for (size_t p = 0; p < s.pairs.size(); ++p)
            for (size_t i = 0; i < s.m; ++i)
                for (size_t j = 0; j < s.k; ++j) {
                    const T        v = x.as<T>()[s.pairs[p].first + i * s.k + j];
                    const T* const u = y.as<T>() + s.pairs[p].second + j * s.n;
                    T* const       w = r.as<T>() + (p * s.m + i) * s.n;
                    for (size_t q = 0; q < s.n; ++q) w[q] += v * u[q];
                }
        return convert(r, a.kind);
    };
    return isWhole(a.kind) ? plain(Big{0}, Number::I64) : plain(0.0, Number::F64);
}
void oMatMul(Pass& o) {
    o.out.resize(1);
    o.out[0] = product(o, o.at(0), o.at(1));
}
Tensor flipped(const Tensor& t) {  // its last two axes change places
    if (t.axes() < 2) throw NetworkFault{"a tensor " + shapeText(t.shape) + " is no matrix"};
    std::vector<size_t> order(t.axes());
    std::iota(order.begin(), order.end(), size_t{0});
    std::swap(order[t.axes() - 1], order[t.axes() - 2]);
    return turnedTo(t, order);
}
void scaleBy(Tensor& t, double by) {
    if (by == 1.0) return;
    Tensor d = doubles(t);
    for (long long i = 0; i < d.count(); ++i) d.as<double>()[i] *= by;
    t = convert(d, t.kind);
}
// The curve that may come right after a layer (Relu ...).
void bend(Tensor& t, const std::string& how, const std::vector<double>& with) {
    float* const p = t.as<float>();
    const float  a = with.empty() ? 0.0f : static_cast<float>(with[0]), b = with.size() > 1 ? static_cast<float>(with[1]) : 0.0f;
    const auto   each = [&](double heavy, auto f) {
        shareRows(at0(t.count()), heavy * steps(t), [&](size_t i, size_t to) { for (; i < to; ++i) p[i] = f(p[i]); });
    };
    if (how == "Relu") shareRows(at0(t.count()), 2.0 * steps(t), [&](size_t i, size_t to) { clip(to - i, p + i, 0.0f, static_cast<float>(kInf), p + i); });
    if (how == "Clip") shareRows(at0(t.count()), 2.0 * steps(t), [&](size_t i, size_t to) { clip(to - i, p + i, a, b, p + i); });
    if (how == "LeakyRelu") each(5.0, [=](float x) { return x < 0.0f ? x * a : x; });
    if (how == "Tanh") shareRows(at0(t.count()), 12.0 * steps(t), [&](size_t i, size_t to) { inPairs(p + i, p + i, to - i, tanhOf); });
    if (how == "Sigmoid") shareRows(at0(t.count()), 12.0 * steps(t), [&](size_t i, size_t to) { inPairs(p + i, p + i, to - i, sigmoidOf); });
    if (how == "HardSigmoid") each(5.0, [=](float x) { return std::max(0.0f, std::min(1.0f, a * x + b)); });
}
void bendAfter(Pass& o, Tensor& t) {
    const std::string how = o.word("activation", "");
    if (how.empty()) return;
    const Attribute* const with = o.find("activation_params");
    bend(t, how, with ? with->floats : std::vector<double>()), o.work.steps += steps(t);
}
void oFusedMatMul(Pass& o) {
    const Tensor a = o.whole("transA", 0) ? flipped(o.at(0)) : o.at(0), b = o.whole("transB", 0) ? flipped(o.at(1)) : o.at(1);
    o.out.resize(1);
    o.out[0] = product(o, a, b);
    scaleBy(o.out[0], o.number("alpha", 1.0));
}
void oGemm(Pass& o) {
    const Tensor a = o.whole("transA", 0) ? flipped(o.at(0)) : o.at(0), &b = o.at(1);
    const bool   across = o.whole("transB", 0) != 0;
    if (a.axes() != 2 || b.axes() != 2) o.wrong("Gemm needs two matrices");
    const size_t m = at0(a.shape[0]), k = at0(a.shape[1]), n = at0(b.shape[across ? 0 : 1]);
    if (at0(b.shape[across ? 1 : 0]) != k) o.wrong("GEMM: Dimension mismatch, W: " + shapeText(b.shape) + " K: " + std::to_string(k) + " N:" + std::to_string(n));
    const Shape s{a.shape[0], static_cast<long long>(n)};
    const double alpha = o.number("alpha", 1.0), beta = o.number("beta", 1.0);
    if (a.kind != Number::F32) {  // (seldom)
        const Tensor r = product(o, a, across ? flipped(b) : b);
        Tensor       d = doubles(r);
        const Tensor c = o.has(2) ? doubles(o.in[2]) : Tensor();
        const Shape  by = c ? spreadTo(c.shape, s, 1) : Shape();
        for (size_t i = 0; i < m; ++i)
            for (size_t j = 0; j < n; ++j) d.as<double>()[i * n + j] = alpha * d.as<double>()[i * n + j] + (c ? beta * c.as<double>()[static_cast<long long>(i) * by[0] + static_cast<long long>(j) * by[1]] : 0.0);
        return give(o, 0, d, a.kind);
    }
    Tensor& r = o.make(0, Number::F32, s);
    if (across) addDots(m, k, n, a.as<float>(), k, b.as<float>(), k, r.as<float>(), n);
    else addProducts(m, k, n, a.as<float>(), k, b.as<float>(), n, r.as<float>(), n);
    o.work.sums += static_cast<double>(m) * static_cast<double>(k) * static_cast<double>(n);
    o.work.steps += static_cast<double>(m * n);
    float* const p = r.as<float>();
    if (alpha != 1.0) for (size_t i = 0; i < m * n; ++i) p[i] *= static_cast<float>(alpha);
    if (o.has(2)) {
        const Tensor c = floats(o.in[2]);
        const Shape  by = spreadTo(c.shape, s, 1);
        for (size_t i = 0; i < m; ++i)
            for (size_t j = 0; j < n; ++j) p[i * n + j] += static_cast<float>(beta) * c.as<float>()[static_cast<long long>(i) * by[0] + static_cast<long long>(j) * by[1]];
    }
    bendAfter(o, r);
}
void oEinsum(Pass& o) {
    std::string how = o.word("equation", ""), text;
    for (char c : how) if (c != ' ') text += c;
    const size_t             arrow = text.find("->");
    std::vector<std::string> terms(1);
    for (char c : text.substr(0, arrow)) if (c == ',') terms.emplace_back(); else terms.back() += c;
    if (terms.size() != o.in.size()) o.wrong("the equation names " + std::to_string(terms.size()) + " tensors");
    // "..." stands for axes without names: they get those of capital letters that lie behind 'Z' in the table.
    size_t dots = 0;
    for (size_t t = 0; t < terms.size(); ++t) {
        const bool some = terms[t].find("...") != std::string::npos;
        if (some ? o.at(t).axes() + 3 < terms[t].size() : o.at(t).axes() != terms[t].size()) o.wrong("the equation does not fit the shape " + shapeText(o.at(t).shape));
        if (some) dots = std::max(dots, o.at(t).axes() + 3 - terms[t].size());
    }
    const auto open = [&](std::string s, size_t many) {
        if (const size_t at = s.find("..."); at != std::string::npos) {
            std::string names;
            for (size_t k = dots - many; k < dots; ++k) names += static_cast<char>(1 + k);
            s.replace(at, 3, names);
        }
        return s;
    };
    for (size_t t = 0; t < terms.size(); ++t) terms[t] = open(terms[t], terms[t].find("...") == std::string::npos ? 0 : o.at(t).axes() + 3 - terms[t].size());
    std::string out;
    if (arrow != std::string::npos) out = open(text.substr(arrow + 2), dots);
    else {
        std::map<char, int> many;
        for (const std::string& t : terms) for (char c : t) ++many[c];
        for (size_t k = 0; k < dots; ++k) out += static_cast<char>(1 + k);
        for (const auto& c : many) if (c.second == 1 && c.first > 32) out += c.first;
    }
    std::map<char, long long> size;
    for (size_t t = 0; t < terms.size(); ++t) {
        if (terms[t].size() != o.at(t).axes()) o.wrong("the equation does not fit the shape " + shapeText(o.at(t).shape));
        for (size_t k = 0; k < terms[t].size(); ++k) {
            long long& n = size.emplace(terms[t][k], 1).first->second;
            if (n == 1) n = o.at(t).shape[k];
            else if (o.at(t).shape[k] != n && o.at(t).shape[k] != 1) o.wrong("Einsum operands could not be broadcast together");
        }
    }
    std::string names = out;
    for (const auto& c : size) if (names.find(c.first) == std::string::npos) names += c.first;
    Shape shape, all;
    for (char c : out) o.need(size.count(c) == 1, "the equation gives an axis that no tensor has");
    for (char c : out) shape.push_back(size[c]);
    for (char c : names) all.push_back(size[c]);
    const Number          kind = o.at(0).kind;
    std::vector<Tensor> in;
    std::vector<Shape>  by;
    for (size_t t = 0; t < terms.size(); ++t) {
        in.push_back(doubles(o.at(t)));
        const Shape own = stepsOf(in[t].shape, 1);
        Shape       s(names.size(), 0);
        for (size_t k = 0; k < terms[t].size(); ++k) if (in[t].shape[k] != 1) s[names.find(terms[t][k])] += own[k];
        by.push_back(s);
    }
    Tensor      r(Number::F64, shape);
    const Shape to = stepsOf(shape, 1);
    Shape       i(names.size(), 0), at(terms.size(), 0);
    double      many = 1.0;
    for (long long n : all) many *= static_cast<double>(n);
    o.work.sums += many * static_cast<double>(std::max<size_t>(1, terms.size() - 1));
    long long place = 0;
    for (double left = many; left > 0.0; --left) {
        double x = 1.0;
        if (std::fmod(left, 65536.0) == 0.0) o.goOn();
        for (size_t t = 0; t < in.size(); ++t) x *= in[t].as<double>()[at[t]];
        r.as<double>()[place] += x;
        for (size_t k = names.size(); k-- > 0;) {
            ++i[k];
            for (size_t t = 0; t < in.size(); ++t) at[t] += by[t][k];
            if (k < to.size()) place += to[k];
            if (i[k] < all[k]) break;
            for (size_t t = 0; t < in.size(); ++t) at[t] -= by[t][k] * all[k];
            if (k < to.size()) place -= to[k] * all[k];
            i[k] = 0;
        }
    }
    give(o, 0, r, kind);
}
void oDet(Pass& o) {
    const Tensor a = doubles(o.at(0, 2));
    const size_t n = at0(a.shape.back()), many = n ? at0(a.count()) / (n * n) : 0;
    o.need(a.shape[a.axes() - 2] == a.shape.back(), "its matrices are not square");
    Tensor       r(Number::F64, Shape(a.shape.begin(), a.shape.end() - 2));
    for (size_t p = 0; p < many; ++p) {
        std::vector<double> x(a.as<double>() + p * n * n, a.as<double>() + (p + 1) * n * n);
        double              det = 1.0;
        for (size_t k = 0; k < n && det != 0.0; ++k) {
            size_t top = k;
            for (size_t i = k; i < n; ++i) if (std::fabs(x[i * n + k]) > std::fabs(x[top * n + k])) top = i;
            if (top != k) {
                for (size_t j = 0; j < n; ++j) std::swap(x[k * n + j], x[top * n + j]);
                det = -det;
            }
            det *= x[k * n + k];
            for (size_t i = k + 1; i < n && det != 0.0; ++i) {
                const double f = x[i * n + k] / x[k * n + k];
                for (size_t j = k; j < n; ++j) x[i * n + j] -= f * x[k * n + j];
            }
        }
        r.as<double>()[p] = det;
    }
    o.work.sums += static_cast<double>(many * n * n * n) / 3.0;
    give(o, 0, r, o.at(0).kind);
}

// ---- Windows that go over a picture ---------------------------------------------------------------------------------------------------------------
Window windowOf(const Pass& o, const Shape& in, const Shape& kernel, bool pool) {
    const size_t      d = kernel.size();
    const std::string how = o.word("auto_pad", "NOTSET");
    const Shape       pads = o.wholes("pads", Shape(2 * d, 0));
    const bool        ceil = o.whole("ceil_mode", 0) != 0;
    Window            w{kernel, o.wholes("strides", Shape(d, 1)), Shape(d, 0), Shape(d, 0), o.wholes("dilations", Shape(d, 1)), Shape(d, 0)};
    if (w.stride.empty()) w.stride.assign(d, 1);
    if (w.wide.empty()) w.wide.assign(d, 1);
    if (in.size() != d + 2 || pads.size() != 2 * d || w.stride.size() != d || w.wide.size() != d) o.wrong("the window does not fit the input " + shapeText(in));
    if (!sensible(kernel, 1) || !sensible(w.stride, 1) || !sensible(w.wide, 1) || !sensible(pads, -kLongAxis)) o.wrong("the attributes of its window make no sense");
    double places = 1.0;
    for (long long k : kernel) places *= static_cast<double>(k);
    o.need(places < 3e7, "its window is too large");
    for (size_t k = 0; k < d; ++k) {
        const long long n = in[2 + k], reach = w.wide[k] * (kernel[k] - 1) + 1, step = w.stride[k];
        w.before[k] = pads[k], w.after[k] = pads[d + k];
        if (how == "SAME_UPPER" || how == "SAME_LOWER") {
            w.out[k] = (n + step - 1) / step;
            const long long more = std::max(0ll, (w.out[k] - 1) * step + reach - n);
            w.before[k] = how == "SAME_UPPER" ? more / 2 : (more + 1) / 2, w.after[k] = more - w.before[k];
            continue;
        }
        if (how == "VALID") w.before[k] = w.after[k] = 0;
        const long long room = n + w.before[k] + w.after[k] - reach;
        if (room < 0) o.wrong("the window is larger than the picture " + shapeText(in));
        w.out[k] = (pool && ceil ? (room + step - 1) / step : room / step) + 1;
        if (pool && ceil && (w.out[k] - 1) * step >= n + w.before[k]) --w.out[k];  // (it would begin behind the picture)
    }
    return w;
}
size_t many(const Shape& s) {
    size_t n = 1;
    for (long long k : s) n *= at0(k);
    return n;
}
// For each step of the kernel and each place of the result (from ... to): where in one channel of the picture that is, or -1.
struct Sight {
    size_t           kernel, count;
    std::vector<int> at;
    Sight(const Window& w, const Shape& picture, size_t from, size_t to) : kernel(many(w.kernel)), count(to - from), at(kernel * count) {
        const size_t d = w.kernel.size();
        if (d == 2) {  // a picture: row by row
            const size_t wide = at0(w.out[1]);
            for (size_t e = 0; e < kernel; ++e) {
                const long long down = static_cast<long long>(e) / w.kernel[1] * w.wide[0] - w.before[0], right = static_cast<long long>(e) % w.kernel[1] * w.wide[1] - w.before[1];
                int* const      to2 = &at[e * count];
                for (size_t p = 0; p < count;) {
                    const size_t    row = (from + p) / wide, first = (from + p) % wide, some = std::min(count - p, wide - first);
                    const long long y = static_cast<long long>(row) * w.stride[0] + down, line = y < 0 || y >= picture[0] ? -1 : y * picture[1];
                    for (size_t j = 0; j < some; ++j) {
                        const long long x = static_cast<long long>(first + j) * w.stride[1] + right;
                        to2[p + j] = line < 0 || x < 0 || x >= picture[1] ? -1 : static_cast<int>(line + x);
                    }
                    p += some;
                }
            }
            return;
        }
        Shape        place(d), step(d);
        for (size_t p = 0; p < count; ++p) {
            size_t rest = from + p;
            for (size_t k = d; k-- > 0;) place[k] = static_cast<long long>(rest % at0(w.out[k])), rest /= at0(w.out[k]);
            for (size_t e = 0; e < kernel; ++e) {
                size_t more = e;
                for (size_t k = d; k-- > 0;) step[k] = static_cast<long long>(more % at0(w.kernel[k])), more /= at0(w.kernel[k]);
                long long i = 0;
                for (size_t k = 0; k < d && i >= 0; ++k) {
                    const long long x = place[k] * w.stride[k] + step[k] * w.wide[k] - w.before[k];
                    i = x < 0 || x >= picture[k] ? -1 : i * picture[k] + x;
                }
                at[e * count + p] = static_cast<int>(i);
            }
        }
    }
};
Shape pictureOf(const Tensor& t) { return Shape(t.shape.begin() + 2, t.shape.end()); }
Shape resultOf(long long n, long long c, const Shape& out) {
    Shape s{n, c};
    s.insert(s.end(), out.begin(), out.end());
    return s;
}
// One filter for each channel: along the rows of the picture.
template <class T, class S> void eachChannel(Pass& o, const Window& win, const Shape& picture, size_t n, size_t c, const T* x, const T* w, S* r) {
    struct Column {
        long long x, from, to;  // of the filter: where it begins in the picture, and for which places of the result it lies within that
    };
    const long long     h = picture[0], wide = picture[1], ow = win.out[1], sw = win.stride[1];
    const size_t        kernel = many(win.kernel), in = many(picture), out = many(win.out);
    std::vector<Column> columns;
    long long           lo = 0, hi = ow;  // for these places all of it does
    for (long long e = 0; e < win.kernel[1]; ++e) {
        const long long at = e * win.wide[1] - win.before[1], from = at >= 0 ? 0 : (-at + sw - 1) / sw, to = std::min(ow, wide > at ? (wide - at + sw - 1) / sw : 0);
        columns.push_back({at, from, to}), lo = std::max(lo, from), hi = std::min(hi, to);
    }
    if (lo >= hi) lo = hi = 0;
    shareRows(n * c, 3.0 * static_cast<double>(n * c) * static_cast<double>(out) * static_cast<double>(kernel), [&](size_t k, size_t last) {
        std::vector<T>        by(kernel);
        std::vector<const T*> from(kernel);
        for (; k < last; ++k) {
            o.goOn();
            for (long long i = 0; i < win.out[0]; ++i) {
                S* const to = r + k * out + i * ow;
                size_t   terms = 0;
                for (long long e = 0; e < win.kernel[0]; ++e) {
                    const long long y = i * win.stride[0] + e * win.wide[0] - win.before[0];
                    if (y < 0 || y >= h) continue;
                    const T *const line = x + k * in + y * wide, *const f = w + k % c * kernel + e * win.kernel[1];
                    for (size_t a = 0; a < columns.size(); ++a) {
                        const Column& is = columns[a];
                        for (long long j = is.from; j < std::min(is.to, lo); ++j) to[j] += f[a] * line[is.x + j * sw];
                        for (long long j = std::max(is.from, hi); j < is.to; ++j) to[j] += f[a] * line[is.x + j * sw];
                        if (hi > lo) by[terms] = f[a], from[terms++] = line + (is.x + lo * sw);
                    }
                }
                addRows(at0(hi - lo), terms, by.data(), from.data(), at0(sw), to + lo);
            }
        }
    });
}
Tensor convolved(Pass& o, const Tensor& x, const Tensor& w, const Tensor& bias) {
    if (x.axes() < 3 || w.axes() != x.axes()) o.wrong("X num_dims does not match W num_dims. X: " + shapeText(x.shape) + " W: " + shapeText(w.shape));
    const size_t groups = at0(std::clamp(o.whole("group", 1), 1ll, kLongAxis)), n = at0(x.shape[0]), c = at0(x.shape[1]), m = at0(w.shape[0]), each = at0(w.shape[1]);
    if (static_cast<double>(each) * static_cast<double>(groups) != static_cast<double>(c) || m % groups) o.wrong("Input channels C is not equal to kernel channels * group. C: " + std::to_string(c) + " kernel channels: " + std::to_string(each) + " group: " + std::to_string(groups));
    const Window win = windowOf(o, x.shape, Shape(w.shape.begin() + 2, w.shape.end()), false);
    const Shape  picture = pictureOf(x);
    const size_t in = many(picture), out = many(win.out), kernel = many(win.kernel), rows = each * kernel, mine = m / groups;
    Tensor       r(Number::F32, resultOf(x.shape[0], w.shape[0], win.out));
    const double sums = static_cast<double>(n) * static_cast<double>(m) * static_cast<double>(rows) * static_cast<double>(out);
    o.work.sums += sums;
    if (bias) {
        const Tensor b = floats(bias);
        o.need(at0(b.count()) == m, "its bias does not have one number for each kernel");
        for (size_t k = 0; k < n * m; ++k) std::fill(r.as<float>() + k * out, r.as<float>() + (k + 1) * out, b.as<float>()[k % m]);
    }
    if (n * c * in == 0 || out == 0) return r;
    const bool straight = kernel == 1 && in == out && std::all_of(win.stride.begin(), win.stride.end(), [](long long s) { return s == 1; }) && many(win.before) == 0 && win.before == win.after;
    if (each == 1 && mine == 1 && picture.size() == 2) return eachChannel(o, win, picture, n, c, x.as<float>(), w.as<float>(), r.as<float>()), r;
    if (straight) {
        for (size_t k = 0; k < n; ++k)
            for (size_t g = 0; g < groups; ++g) {
                o.goOn();
                addProducts(mine, each, out, w.as<float>() + g * mine * rows, rows, x.as<float>() + (k * c + g * each) * in, in, r.as<float>() + (k * m + g * mine) * out, out);
            }
        return r;
    }
    const size_t block = std::clamp<size_t>(65536 / std::max<size_t>(1, rows), rows > 1000000 ? 1 : 8, std::max<size_t>(256, out / 32)), blocks = (out + block - 1) / block;
    const auto   work = [&](size_t b, size_t last) {
        std::vector<float> seen(rows * block);
        for (; b < last; ++b) {
            const size_t from = b * block, to = std::min(out, from + block), some = to - from;
            const Sight  sight(win, picture, from, to);
            for (size_t k = 0; k < n; ++k)
                for (size_t g = 0; g < groups; ++g) {
                    o.goOn();
                    for (size_t j = 0; j < each; ++j) {
                        const float* const p = x.as<float>() + (k * c + g * each + j) * in;
                        for (size_t e = 0; e < kernel; ++e) {
                            const int* const at = &sight.at[e * some];
                            float* const     q = &seen[(j * kernel + e) * some];
                            for (size_t i = 0; i < some; ++i) q[i] = at[i] < 0 ? 0.0f : p[at[i]];
                        }
                    }
                    addProducts(mine, rows, some, w.as<float>() + g * mine * rows, rows, seen.data(), some, r.as<float>() + (k * m + g * mine) * out + from, out);
                }
        }
    };
    if (blocks < 4) work(0, blocks);  // (then the products are shared)
    else shareRows(blocks, sums, work);
    return r;
}
void oConv(Pass& o) {
    Tensor r = convolved(o, floats(o.at(0)), floats(o.at(1)), o.has(2) ? o.in[2] : Tensor());
    if (o.has(3)) {  // (FusedConv may add another picture)
        const Tensor more = floats(o.of(3, r.count()));
        for (long long i = 0; i < r.count(); ++i) r.as<float>()[i] += more.as<float>()[i];
    }
    bendAfter(o, r);
    give(o, 0, r, o.at(0).kind);
}
void oConvTranspose(Pass& o) {
    const Tensor x = floats(o.at(0, 3)), w = floats(o.at(1, o.at(0).axes(), o.at(0).axes()));
    const size_t groups = at0(std::clamp(o.whole("group", 1), 1ll, kLongAxis)), n = at0(x.shape[0]), c = at0(x.shape[1]), each = at0(w.shape[1]), m = each * groups, d = x.axes() - 2;
    if (at0(w.shape[0]) != c || c % groups || w.count() == 0) o.wrong("filter number not equal to input channel number. filter_number: " + std::to_string(w.shape[0]) + " num_input_channels: " + std::to_string(c));
    const Shape  picture = pictureOf(x), given = o.wholes("output_shape"), more = o.wholes("output_padding", Shape(d, 0)), pads = o.wholes("pads", Shape(2 * d, 0));
    const std::string how = o.word("auto_pad", "NOTSET");
    // It is the other way round: each number of the input is spread over a window of the result.
    Window win{Shape(w.shape.begin() + 2, w.shape.end()), o.wholes("strides", Shape(d, 1)), Shape(d, 0), Shape(d, 0), o.wholes("dilations", Shape(d, 1)), picture};
    Shape  result(d);
    if (win.stride.empty()) win.stride.assign(d, 1);
    if (win.wide.empty()) win.wide.assign(d, 1);
    o.need(win.stride.size() == d && win.wide.size() == d && pads.size() == 2 * d && (more.empty() || more.size() == d) && (given.empty() || given.size() >= d), "the attributes of its window do not fit the input");
    o.need(sensible(win.stride, 1) && sensible(win.wide, 1) && sensible(pads, -kLongAxis) && sensible(more, 0) && sensible(given, 0), "the attributes of its window make no sense");
    for (size_t k = 0; k < d; ++k) {
        const long long full = win.stride[k] * (picture[k] - 1) + (more.empty() ? 0 : more[k]) + (win.kernel[k] - 1) * win.wide[k] + 1;
        win.before[k] = pads[k];
        result[k] = full - pads[k] - pads[d + k];
        if (!given.empty() || how == "SAME_UPPER" || how == "SAME_LOWER") {
            result[k] = given.empty() ? picture[k] * win.stride[k] : given[given.size() - d + k];
            const long long all = std::max(0ll, full - result[k]);
            win.before[k] = how == "SAME_UPPER" ? all / 2 : given.empty() || how == "SAME_LOWER" ? all - all / 2 : all / 2;
        }
    }
    Tensor       r(Number::F32, resultOf(x.shape[0], static_cast<long long>(m), result));
    const size_t in = many(picture), out = many(result), kernel = many(win.kernel), mine = c / groups;
    o.work.sums += static_cast<double>(n * c * each) * static_cast<double>(kernel) * static_cast<double>(in);
    // First the windows that belong to a block of the input's places, all in one product. Then they are laid over each other.
    const size_t       rows = each * kernel, block = std::max<size_t>(4, (size_t{1} << 18) / std::max<size_t>(1, rows));
    std::vector<float> across(rows * c), windows;
    for (size_t g = 0; g < groups; ++g) turn(mine, rows, sizeof(float), reinterpret_cast<const char*>(w.as<float>() + g * mine * rows), reinterpret_cast<char*>(&across[g * mine * rows]));
    for (size_t from = 0; from < in; from += block) {
        const size_t some = std::min(in - from, block);
        const Sight  sight(win, result, from, from + some);
        for (size_t k = 0; k < n * groups; ++k) {
            o.goOn();
            const size_t g = k % groups;
            windows.assign(rows * some, 0.0f);
            shareRows(rows, static_cast<double>(rows) * static_cast<double>(mine * some), [&](size_t row, size_t to) {
                addProducts(to - row, mine, some, &across[g * mine * rows + row * mine], mine, x.as<float>() + k * mine * in + from, in, &windows[row * some], some);
            });
            shareRows(each, 4.0 * static_cast<double>(rows * some), [&](size_t q, size_t last) {
                for (; q < last; ++q)
                    for (size_t e = 0; e < kernel; ++e) {
                        const float* const p  = &windows[(q * kernel + e) * some];
                        const int* const   at = &sight.at[e * some];
                        float* const       to = r.as<float>() + (k * each + q) * out;
                        for (size_t i = 0; i < some; ++i)
                            if (at[i] >= 0) to[at[i]] += p[i];
                    }
            });
        }
    }
    if (o.has(2)) {
        const Tensor b = floats(o.of(2, static_cast<long long>(m)));
        for (size_t k = 0; k < n * m; ++k) for (size_t i = 0; i < out; ++i) r.as<float>()[k * out + i] += b.as<float>()[k % m];
    }
    give(o, 0, r, o.at(0).kind);
}
enum { pMax, pMean, pPower };
template <int how> void oPool(Pass& o) {
    const Tensor x = floats(o.at(0));
    const Window win = windowOf(o, x.shape, o.wholes("kernel_shape"), true);
    const bool   all = o.whole("count_include_pad", 0) != 0, rows = o.whole("storage_order", 0) == 0;
    const double p = o.find("p") ? (o.set < 2 ? o.number("p", 2.0) : static_cast<double>(o.whole("p", 2))) : 2.0;
    const Shape  picture = pictureOf(x);
    const size_t in = many(picture), out = many(win.out), channels = at0(x.shape[0] * x.shape[1]);
    Tensor       r(Number::F32, resultOf(x.shape[0], x.shape[1], win.out)), where;
    if constexpr (how == pMax)
        if (o.wants(1)) where = Tensor(Number::I64, r.shape);
    o.work.steps += static_cast<double>(channels * out) * static_cast<double>(many(win.kernel));
    const size_t block = std::clamp<size_t>(8000000 / many(win.kernel), 1, 1024);
    for (size_t from = 0; from < out; from += block) {
        const size_t        to = std::min(out, from + block), some = to - from;
        const Sight         sight(win, picture, from, to);
        std::vector<double> n(some);
        // How many numbers each window has: with the padding, but not what lies behind that.
        for (size_t i = 0; i < some && how == pMean; ++i) {
            size_t rest = from + i;
            double here = 1.0;
            for (size_t k = win.kernel.size(); k-- > 0;) {
                const long long at = static_cast<long long>(rest % at0(win.out[k])) * win.stride[k] - win.before[k];
                rest /= at0(win.out[k]);
                long long count = 0;
                for (long long e = 0; e < win.kernel[k]; ++e) {
                    const long long y = at + e * win.wide[k];
                    count += all ? o.set < 19 || y < picture[k] + win.after[k] : y >= 0 && y < picture[k];  // (what lies behind the padding counted in older models)
                }
                here *= static_cast<double>(count);
            }
            n[i] = here;
        }
        shareRows(channels, 10.0 * static_cast<double>(channels * some) * static_cast<double>(sight.kernel), [&](size_t c, size_t last) { std::vector<double> v(some); for (; c < last; ++c) {
            o.goOn();
            const float* const q = x.as<float>() + c * in;
            std::vector<int>   best(where ? some : 0, 0);
            std::fill(v.begin(), v.end(), how == pMax ? -kInf : 0.0);
            for (size_t e = 0; e < sight.kernel; ++e) {
                const int* const at = &sight.at[e * some];
                for (size_t i = 0; i < some; ++i) {
                    if (at[i] < 0) continue;
                    const double y = static_cast<double>(q[at[i]]);
                    if constexpr (how == pMax) {
                        if (y > v[i]) {
                            v[i] = y;
                            if (where) best[i] = at[i];
                        }
                    } else v[i] += how == pMean ? y : std::pow(std::fabs(y), p);
                }
            }
            for (size_t i = 0; i < some; ++i) {
                r.as<float>()[c * out + from + i] = static_cast<float>(how == pMean ? v[i] / n[i] : how == pPower ? std::pow(v[i], 1.0 / p) : v[i]);
                if (!where) continue;
                long long at = best[i];
                if (!rows && picture.size() == 2) at = at % picture[1] * picture[0] + at / picture[1];
                where.as<Big>()[c * out + from + i] = static_cast<Big>(c * in) + at;
            }
        } });
    }
    give(o, 0, r, o.at(0).kind);
    if (where) o.out.resize(2), o.out[1] = where;
}
template <int how> void oWhole(Pass& o) {  // GlobalAveragePool and the like
    const Tensor x = floats(o.at(0, 2));
    const size_t channels = at0(x.shape[0] * x.shape[1]), n = channels ? at0(x.count()) / channels : 0;
    Tensor       r(Number::F32, resultOf(x.shape[0], x.shape[1], Shape(x.axes() - 2, 1)));
    const double p = static_cast<double>(o.whole("p", 2));
    o.work.steps += steps(x);
    for (size_t c = 0; c < channels; ++c) {
        double v = how == pMax ? -kInf : 0.0;
        for (size_t i = 0; i < n; ++i) {
            const double y = static_cast<double>(x.as<float>()[c * n + i]);
            v = how == pMax ? std::max(v, y) : v + (how == pMean ? y : std::pow(std::fabs(y), p));
        }
        r.as<float>()[c] = static_cast<float>(how == pMean ? v / static_cast<double>(n) : how == pPower ? std::pow(v, 1.0 / p) : v);
    }
    give(o, 0, r, o.at(0).kind);
}
void oMaxUnpool(Pass& o) {
    const Tensor& x = o.at(0);
    const Shape   at = numbersOf(o.of(1, x.count())), kernel = o.wholes("kernel_shape"), stride = o.wholes("strides", Shape(kernel.size(), 1)), pads = o.wholes("pads", Shape(2 * kernel.size(), 0));
    o.need(x.axes() == kernel.size() + 2 && stride.size() == kernel.size() && pads.size() == 2 * kernel.size() && sensible(kernel, 1) && sensible(stride, 1) && sensible(pads, 0), "the attributes of its window do not fit the input");
    Shape         s = x.shape;
    for (size_t k = 0; k < kernel.size(); ++k) s[2 + k] = (x.shape[2 + k] - 1) * stride[k] - pads[k] - pads[kernel.size() + k] + kernel[k];
    const Shape small2 = s;
    if (o.has(2)) s = numbersOf(o.in[2]);
    fits(x.kind, small2), o.need(sensible(small2, 1) && s.size() == small2.size(), "its result would have no sensible shape");
    Tensor&      r = o.make(0, x.kind, s);
    const size_t size = at0(sizeOf(x.kind));
    const Shape  from = stepsOf(small2, 1), to = stepsOf(s, 1);
    for (size_t i = 0; i < at.size(); ++i) {  // (the places are those of the smaller picture)
        long long p = 0;
        for (size_t k = 0; k < s.size(); ++k) p += at[i] / from[k] % small2[k] * to[k];
        if (p >= 0 && p < r.count()) std::memcpy(r.at() + at0(p) * size, x.at() + i * size, size);
    }
}
void oCol2Im(Pass& o) {
    const Tensor x = floats(o.at(0, 3, 3));
    const Shape  picture = numbersOf(o.at(1)), block = numbersOf(o.at(2));
    const size_t d = picture.size();
    const Shape  pads = o.wholes("pads", Shape(2 * d, 0));
    Window       win{block, o.wholes("strides", Shape(d, 1)), Shape(d, 0), Shape(d, 0), o.wholes("dilations", Shape(d, 1)), Shape(d, 0)};
    o.need(block.size() == d && pads.size() == 2 * d && win.stride.size() == d && win.wide.size() == d && sensible(picture, 1) && sensible(block, 1) && sensible(win.stride, 1) && sensible(win.wide, 1) && sensible(pads, 0), "its attributes do not fit the picture");
    for (size_t k = 0; k < d; ++k) win.before[k] = pads[k], win.after[k] = pads[d + k], win.out[k] = (picture[k] + pads[k] + pads[d + k] - win.wide[k] * (block[k] - 1) - 1) / win.stride[k] + 1;
    double all = 1.0, windows = 1.0;
    for (size_t k = 0; k < d; ++k) all *= static_cast<double>(block[k]), windows *= static_cast<double>(std::max(0ll, win.out[k]));
    o.need(windows == static_cast<double>(x.shape[2]) && all <= static_cast<double>(x.shape[1]) && std::fmod(static_cast<double>(x.shape[1]), all) == 0.0, "the shape of the input does not fit the picture and its blocks");
    const size_t kernel = many(block), places = many(win.out), n = at0(x.shape[0]), c = at0(x.shape[1]) / kernel, in = many(picture);
    Tensor       r(Number::F32, resultOf(x.shape[0], static_cast<long long>(c), picture));
    const Sight  sight(win, picture, 0, places);
    for (size_t k = 0; k < n * c; ++k)
        for (size_t e = 0; e < kernel; ++e)
            for (size_t i = 0; i < places; ++i)
                if (const int at = sight.at[e * places + i]; at >= 0) r.as<float>()[k * in + static_cast<size_t>(at)] += x.as<float>()[(k * kernel + e) * places + i];
    o.work.steps += steps(x);
    give(o, 0, r, o.at(0).kind);
}

// ---- Normalisation ---------------------------------------------------------------------------------------------------------------------------------
void oBatchNorm(Pass& o) {
    const long long own = o.at(0, 1).axes() > 1 ? o.at(0).shape[1] : 1;
    const Tensor x = floats(o.at(0)), scale = floats(o.of(1, own)), b = floats(o.of(2, own)), mean = floats(o.of(3, own)), var = floats(o.of(4, own));
    const double eps = o.number("epsilon", 1e-5), keep = o.number("momentum", 0.9);
    const bool   learns = o.whole("training_mode", 0) != 0;
    const size_t n = at0(x.shape[0]), c = x.axes() > 1 ? at0(x.shape[1]) : 1, each = n * c > 0 ? at0(x.count()) / (n * c) : 0;
    Tensor       r(Number::F32, x.shape), m(Number::F32, mean.shape), v(Number::F32, var.shape);
    o.work.steps += steps(x) * 2.0;
    for (size_t k = 0; k < c; ++k) {
        double mu = static_cast<double>(mean.as<float>()[k]), s2 = static_cast<double>(var.as<float>()[k]);
        if (learns) {
            double sum = 0.0, squares = 0.0;
            for (size_t i = 0; i < n; ++i) for (size_t j = 0; j < each; ++j) sum += static_cast<double>(x.as<float>()[(i * c + k) * each + j]);
            sum /= static_cast<double>(n * each);
            for (size_t i = 0; i < n; ++i) for (size_t j = 0; j < each; ++j) squares += std::pow(static_cast<double>(x.as<float>()[(i * c + k) * each + j]) - sum, 2.0);
            squares /= static_cast<double>(n * each);
            m.as<float>()[k] = static_cast<float>(mu * keep + sum * (1.0 - keep)), v.as<float>()[k] = static_cast<float>(s2 * keep + squares * (1.0 - keep));
            mu = sum, s2 = squares;
        }
        const float by = static_cast<float>(static_cast<double>(scale.as<float>()[k]) / std::sqrt(s2 + eps)), plus = static_cast<float>(static_cast<double>(b.as<float>()[k]) - mu * static_cast<double>(by));
        for (size_t i = 0; i < n; ++i) addScaled(each, x.as<float>() + (i * c + k) * each, by, plus, r.as<float>() + (i * c + k) * each);
    }
    give(o, 0, r, o.at(0).kind);
    if (learns && o.wants(1)) give(o, 1, m, o.at(3).kind), give(o, 2, v, o.at(4).kind);
}
// Pieces of 'each' numbers get the mean 0 and the spread 1 (or only the latter).
void evened(const Tensor& x, Tensor& r, size_t each, double eps, bool centred, std::vector<double>* means = nullptr, std::vector<double>* spreads = nullptr) {
    for (size_t k = 0; each && k < at0(x.count()) / each; ++k) {
        const float* const p = x.as<float>() + k * each;
        double             mean = 0.0, sum = 0.0;
        if (centred) for (size_t i = 0; i < each; ++i) mean += static_cast<double>(p[i]) / static_cast<double>(each);
        for (size_t i = 0; i < each; ++i) sum += (static_cast<double>(p[i]) - mean) * (static_cast<double>(p[i]) - mean);
        const double by = 1.0 / std::sqrt(sum / static_cast<double>(each) + eps);
        for (size_t i = 0; i < each; ++i) r.as<float>()[k * each + i] = static_cast<float>((static_cast<double>(p[i]) - mean) * by);
        if (means) means->push_back(mean);
        if (spreads) spreads->push_back(by);
    }
}
void scaled(Tensor& r, const Tensor& scale, const Tensor& bias) {
    const Shape one = scale ? spreadTo(scale.shape, r.shape, 1) : Shape(), two = bias ? spreadTo(bias.shape, r.shape, 1) : Shape();
    const Tensor s = scale ? floats(scale) : Tensor(), b = bias ? floats(bias) : Tensor();
    Shape        i(r.axes(), 0);
    for (long long n = 0; n < r.count(); ++n) {
        long long p = 0, q = 0;
        for (size_t k = 0; k < i.size(); ++k) p += s ? i[k] * one[k] : 0, q += b ? i[k] * two[k] : 0;
        if (s) r.as<float>()[n] *= s.as<float>()[p];
        if (b) r.as<float>()[n] += b.as<float>()[q];
        for (size_t k = i.size(); k-- > 0;) {
            if (++i[k] < r.shape[k]) break;
            i[k] = 0;
        }
    }
}
template <bool centred> void oLayerNorm(Pass& o) {
    const Tensor x = floats(o.at(0));
    const size_t axis = axisOf(o, o.whole("axis", -1), x.axes());
    size_t       each = 1;
    for (size_t k = axis; k < x.axes(); ++k) each *= at0(x.shape[k]);
    Tensor              r(Number::F32, x.shape);
    std::vector<double> means, spreads;
    evened(x, r, each, o.number("epsilon", 1e-5), centred, &means, &spreads);
    scaled(r, o.has(1) ? o.in[1] : Tensor(), o.has(2) ? o.in[2] : Tensor());
    o.work.steps += steps(x) * 5.0;
    give(o, 0, r, o.at(0).kind);
    Shape s = x.shape;
    for (size_t k = axis; k < s.size(); ++k) s[k] = 1;
    for (size_t k = 1; k < 3; ++k) {
        if (!o.wants(k)) continue;
        Tensor t(Number::F32, s);
        for (size_t i = 0; i < means.size(); ++i) t.as<float>()[i] = static_cast<float>(k == 1 ? means[i] : spreads[i]);
        give(o, k, t, Number::F32);
    }
}
void oInstanceNorm(Pass& o) {
    const Tensor x = floats(o.at(0, 2));
    const bool   groups = o.n.op == "GroupNormalization";
    const long long c = x.shape[1], pieces = groups ? o.whole("num_groups", 1) : c;
    o.need(x.count() == 0 || (pieces >= 1 && pieces <= c && c % pieces == 0), "its groups do not fit the channels");
    Tensor          r(Number::F32, x.shape);
    evened(x, r, x.count() ? at0(x.count() / (x.shape[0] * pieces)) : 0, o.number("epsilon", 1e-5), true);
    Tensor scale = o.at(1), bias = o.at(2);
    const auto wide = [&](Tensor t) {  // one number for each channel, or (in older models) for each group
        o.need(t.axes() == 1 && t.shape[0] >= std::min(1ll, c) && (t.shape[0] == c || c % t.shape[0] == 0), "its scale or bias does not fit the channels");
        if (t.shape[0] != c) {
            const Tensor f = floats(t);
            Tensor       all(Number::F32, {c});
            for (long long k = 0; k < c; ++k) all.as<float>()[k] = f.as<float>()[k / (c / t.shape[0])];
            t = all;
        }
        Shape s(x.axes() - 1, 1);
        return s[0] = c, viewOf(t, s);
    };
    scaled(r, wide(scale), wide(bias));
    o.work.steps += steps(x) * 5.0;
    give(o, 0, r, o.at(0).kind);
}
void oMvn(Pass& o) {  // MeanVarianceNormalization
    const Tensor      x = doubles(o.at(0));
    std::vector<bool> goes(x.axes(), false);
    for (long long k : o.wholes("axes", {0, 2, 3})) goes[axisOf(o, k, x.axes())] = true;
    Shape s = x.shape;
    for (size_t k = 0; k < s.size(); ++k) if (goes[k]) s[k] = 1;
    const size_t        n = many(s);
    const Shape         by = spreadTo(s, x.shape, 1);
    std::vector<double> sum(n), squares(n);
    std::vector<size_t> place(at0(x.count()));
    Shape               i(x.axes(), 0);
    for (size_t p = 0; p < place.size(); ++p) {
        long long q = 0;
        for (size_t k = 0; k < i.size(); ++k) q += i[k] * by[k];
        place[p] = at0(q), sum[place[p]] += x.as<double>()[p], squares[place[p]] += x.as<double>()[p] * x.as<double>()[p];
        for (size_t k = i.size(); k-- > 0;) {
            if (++i[k] < x.shape[k]) break;
            i[k] = 0;
        }
    }
    const double each = static_cast<double>(place.size()) / static_cast<double>(std::max<size_t>(1, n));
    Tensor       r(Number::F64, x.shape);
    for (size_t p = 0; p < place.size(); ++p) {
        const double mean = sum[place[p]] / each;
        r.as<double>()[p] = (x.as<double>()[p] - mean) / (std::sqrt(std::max(0.0, squares[place[p]] / each - mean * mean)) + 1e-9);
    }
    o.work.steps += steps(x) * 5.0;
    give(o, 0, r, o.at(0).kind);
}
void oLpNorm(Pass& o) {
    const Tensor x = doubles(o.at(0));
    const size_t axis = axisOf(o, o.whole("axis", -1), x.axes());
    const bool   first = o.whole("p", 2) == 1;
    size_t       behind = 1, n = at0(x.shape[axis]);
    for (size_t k = axis + 1; k < x.axes(); ++k) behind *= at0(x.shape[k]);
    Tensor r(Number::F64, x.shape);
    for (size_t row = 0; row < at0(x.count()) / std::max<size_t>(1, n); ++row) {
        const size_t from = row / behind * n * behind + row % behind;
        double       sum = 0.0;
        for (size_t i = 0; i < n; ++i) sum += first ? std::fabs(x.as<double>()[from + i * behind]) : std::pow(x.as<double>()[from + i * behind], 2.0);
        if (!first) sum = std::sqrt(sum);
        for (size_t i = 0; i < n; ++i) r.as<double>()[from + i * behind] = sum == 0.0 ? 0.0 : x.as<double>()[from + i * behind] / sum;
    }
    o.work.steps += steps(x) * 3.0;
    give(o, 0, r, o.at(0).kind);
}
void oLrn(Pass& o) {
    const Tensor    x = doubles(o.at(0, 2));
    const long long size = std::clamp(o.whole("size", 1), 1ll, kLongAxis), c = x.shape[1], n = x.shape[0], each = x.count() / std::max(1ll, n * c);
    const double    alpha = o.number("alpha", 1e-4), beta = o.number("beta", 0.75), bias = o.number("bias", 1.0);
    Tensor          r(Number::F64, x.shape);
    for (long long k = 0; k < n * c; ++k)
        for (long long i = 0; i < each; ++i) {
            double sum = 0.0;
            if (i % 4096 == 0) o.goOn();
            for (long long j = std::max(0ll, k % c - (size - 1) / 2); j <= std::min(c - 1, k % c + size / 2); ++j) sum += std::pow(x.as<double>()[(k / c * c + j) * each + i], 2.0);
            r.as<double>()[k * each + i] = x.as<double>()[k * each + i] / std::pow(bias + alpha / static_cast<double>(size) * sum, beta);
        }
    o.work.steps += steps(x) * static_cast<double>(size + 15);
    give(o, 0, r, o.at(0).kind);
}

// ---- Memory cells -----------------------------------------------------------------------------------------------------------------------------------
struct Curves {
    std::vector<std::string> names;
    std::vector<double>      alpha, beta;
    void to(size_t k, float* p, size_t n) const {
        const std::string& how = names[k];
        const float        a = static_cast<float>(k < alpha.size() ? alpha[k] : how == "LeakyRelu" ? 0.01 : how == "HardSigmoid" ? 0.2 : 1.0), b = static_cast<float>(k < beta.size() ? beta[k] : how == "HardSigmoid" ? 0.5 : 0.0);
        const auto         each = [p, n](auto f) {
            for (size_t i = 0; i < n; ++i) p[i] = f(p[i]);
        };
        if (how == "Tanh") inPairs(p, p, n, tanhOf);
        else if (how == "Sigmoid") inPairs(p, p, n, sigmoidOf);
        else if (how == "Relu") each([](float x) { return std::max(0.0f, x); });
        else if (how == "LeakyRelu") each([=](float x) { return x < 0.0f ? a * x : x; });
        else if (how == "HardSigmoid") each([=](float x) { return std::max(0.0f, std::min(1.0f, a * x + b)); });
        else if (how == "Affine") each([=](float x) { return a * x + b; });
        else if (how == "ScaledTanh") each([=](float x) { return a * std::tanh(b * x); });
        else if (how == "Elu") each([=](float x) { return x < 0.0f ? a * std::expm1(x) : x; });
        else if (how == "Softsign") each([](float x) { return x / (1.0f + std::fabs(x)); });
        else if (how == "Softplus") each([](float x) { return std::log1p(std::exp(x)); });
    }
};
template <int gates> void oCells(Pass& o) {  // 1 RNN, 3 GRU, 4 LSTM
    Tensor       x = floats(o.at(0));
    const Tensor w = floats(o.at(1)), r = floats(o.at(2)), b = o.has(3) ? floats(o.in[3]) : Tensor(), peep = gates == 4 && o.has(7) ? floats(o.in[7]) : Tensor();
    const bool   turned2 = o.whole("layout", 0) != 0, both = o.word("direction", "forward") == "bidirectional", back = o.word("direction", "forward") == "reverse", later = o.whole("linear_before_reset", 0) != 0, tied = o.whole("input_forget", 0) != 0;
    if (turned2) x = turnedTo(x, {1, 0, 2});
    (void)o.at(0, 3, 3), (void)o.at(1, 3, 3), (void)o.at(2, 3, 3);
    const size_t steps2 = at0(x.shape[0]), n = at0(x.shape[1]), in = at0(x.shape[2]), dirs = both ? 2 : 1, h = at0(r.shape[2]);
    const long long wide = static_cast<long long>(dirs * h);
    o.need(w.shape == Shape{static_cast<long long>(dirs), static_cast<long long>(gates * h), x.shape[2]} && r.shape == Shape{static_cast<long long>(dirs), static_cast<long long>(gates * h), r.shape[2]}, "its weights do not fit the input");
    o.need((!b || b.count() == 2 * gates * wide) && (!peep || peep.count() == 3 * wide), "its bias or its peepholes do not fit its weights");
    const float  clip = static_cast<float>(o.number("clip", 0.0));
    Tensor       first = o.has(5) ? floats(o.in[5]) : Tensor(Number::F32, {static_cast<long long>(dirs), x.shape[1], static_cast<long long>(h)});
    Tensor       cell = gates == 4 && o.has(6) ? floats(o.in[6]) : Tensor(Number::F32, {static_cast<long long>(dirs), x.shape[1], static_cast<long long>(h)});
    if (turned2 && o.has(5)) first = turnedTo(first, {1, 0, 2});
    if (turned2 && gates == 4 && o.has(6)) cell = turnedTo(cell, {1, 0, 2});
    first.all = std::make_shared<std::string>(*first.all), cell.all = std::make_shared<std::string>(*cell.all);
    const Shape lengths = o.has(4) ? numbersOf(o.in[4]) : Shape(n, static_cast<long long>(steps2));
    o.need(first.shape == Shape{static_cast<long long>(dirs), x.shape[1], r.shape[2]} && cell.shape == first.shape && lengths.size() == n, "its first state or its lengths do not fit the input");
    for (long long k : lengths) o.need(k >= 0 && k <= x.shape[0], "Invalid value/s in sequence_lens. All values must be > 0 and < seq_length.");
    const size_t some = gates == 1 ? 1 : gates == 3 ? 2 : 3;
    Curves       curves;
    if (const Attribute* const a = o.find("activations")) curves.names = a->words;
    if (const Attribute* const a = o.find("activation_alpha")) curves.alpha = a->floats;
    if (const Attribute* const a = o.find("activation_beta")) curves.beta = a->floats;
    if (curves.names.empty()) for (size_t d = 0; d < dirs; ++d) for (size_t k = 0; k < some; ++k) curves.names.push_back(gates == 1 || k > 0 ? "Tanh" : "Sigmoid");
    if (curves.names.size() < some * dirs) o.wrong("it needs " + std::to_string(some * dirs) + " activations");
    Tensor y(Number::F32, {static_cast<long long>(steps2), static_cast<long long>(dirs), static_cast<long long>(n), static_cast<long long>(h)});
    o.work.sums += static_cast<double>(steps2 * n * dirs * gates) * static_cast<double>(h * (in + h));
    o.work.steps += static_cast<double>(steps2 * n * dirs * gates * h) * 11.0;
    std::vector<float> s(gates * h), old(h);
    for (size_t d = 0; d < dirs; ++d) {
        const float *const wd = w.as<float>() + d * gates * h * in, *const rd = r.as<float>() + d * gates * h * h, *const bd = b ? b.as<float>() + d * 2 * gates * h : nullptr, *const pd = peep ? peep.as<float>() + d * 3 * h : nullptr;
        const auto         gate = [&](size_t g, const float* xt, const float* ht, float* to) {  // x W + h R + b
            for (size_t i = 0; i < h; ++i) to[i] = bd ? bd[g * h + i] + bd[(gates + g) * h + i] : 0.0f;
            addDots(1, in, h, xt, in, wd + g * h * in, in, to, h), addDots(1, h, h, ht, h, rd + g * h * h, h, to, h);
        };
        const auto cut = [&](float* p) { if (clip > 0.0f) for (size_t i = 0; i < h; ++i) p[i] = std::min(std::max(p[i], -clip), clip); };
        for (size_t k = 0; k < n; ++k) {
            float *const ht = first.as<float>() + (d * n + k) * h, *const ct = cell.as<float>() + (d * n + k) * h;
            const size_t length = at0(lengths[k]);
            for (size_t t = 0; t < length; ++t) {
                o.goOn();
                const size_t       at = back || d == 1 ? length - 1 - t : t;
                const float* const xt = x.as<float>() + (at * n + k) * in;
                if constexpr (gates == 1) {
                    gate(0, xt, ht, s.data()), cut(s.data()), curves.to(d, s.data(), h);
                    std::copy(s.begin(), s.end(), ht);
                } else if constexpr (gates == 3) {  // z: how much stays, r: how much of the old goes into the new
                    float *const z = s.data(), *const rt = z + h, *const nt = rt + h;
                    gate(0, xt, ht, z), gate(1, xt, ht, rt), cut(z), cut(rt), curves.to(d * 2, z, h), curves.to(d * 2, rt, h);
                    if (later) {
                        std::fill(old.begin(), old.end(), 0.0f);
                        for (size_t i = 0; i < h; ++i) old[i] = bd ? bd[(gates + 2) * h + i] : 0.0f, nt[i] = bd ? bd[2 * h + i] : 0.0f;
                        addDots(1, h, h, ht, h, rd + 2 * h * h, h, old.data(), h), addDots(1, in, h, xt, in, wd + 2 * h * in, in, nt, h);
                        for (size_t i = 0; i < h; ++i) nt[i] += rt[i] * old[i];
                    } else {
                        for (size_t i = 0; i < h; ++i) old[i] = rt[i] * ht[i];
                        gate(2, xt, old.data(), nt);
                    }
                    cut(nt), curves.to(d * 2 + 1, nt, h);
                    for (size_t i = 0; i < h; ++i) ht[i] = (1.0f - z[i]) * nt[i] + z[i] * ht[i];
                } else {  // i: what is written, o: what is shown, f: what is kept, c: what is new
                    float *const it = s.data(), *const ot = it + h, *const ft = ot + h, *const nt = ft + h;
                    gate(0, xt, ht, it), gate(1, xt, ht, ot), gate(2, xt, ht, ft), gate(3, xt, ht, nt);
                    if (pd) for (size_t i = 0; i < h; ++i) it[i] += pd[i] * ct[i], ft[i] += pd[2 * h + i] * ct[i];
                    cut(it), cut(ft), cut(nt), curves.to(d * 3, it, h), curves.to(d * 3, ft, h), curves.to(d * 3 + 1, nt, h);
                    for (size_t i = 0; i < h; ++i) ct[i] = (tied ? 1.0f - it[i] : ft[i]) * ct[i] + it[i] * nt[i];
                    if (pd) for (size_t i = 0; i < h; ++i) ot[i] += pd[h + i] * ct[i];
                    cut(ot), curves.to(d * 3, ot, h);
                    std::copy(ct, ct + h, old.begin()), curves.to(d * 3 + 2, old.data(), h);
                    for (size_t i = 0; i < h; ++i) ht[i] = ot[i] * old[i];
                }
                std::copy(ht, ht + h, y.as<float>() + ((at * dirs + d) * n + k) * h);
            }
        }
    }
    const Number kind = o.at(0).kind;
    if (o.wants(0)) give(o, 0, turned2 ? turnedTo(y, {2, 0, 1, 3}) : y, kind);
    if (o.wants(1)) give(o, 1, turned2 ? turnedTo(first, {1, 0, 2}) : first, kind);
    if constexpr (gates == 4)
        if (o.wants(2)) give(o, 2, turned2 ? turnedTo(cell, {1, 0, 2}) : cell, kind);
}

// ---- Numbers of 8 bits --------------------------------------------------------------------------------------------------------------------------------
double evenly(double x) { return std::nearbyint(x); }
void   bounds(Number k, double& low, double& high) {
    low  = k == Number::I8 ? -128.0 : k == Number::I16 ? -32768.0 : k == Number::I32 ? -2147483648.0 : 0.0;
    high = k == Number::I8 ? 127.0 : k == Number::U8 ? 255.0 : k == Number::I16 ? 32767.0 : k == Number::U16 ? 65535.0 : k == Number::U32 ? 4294967295.0 : 2147483647.0;
}
// Which of the scales belongs to which number: one for all, one for each step along an axis, or one for each piece of it.
struct Scales {
    Tensor      by, zero;
    Shape       step, whole;
    size_t      axis = 0;
    long long   block = 0;
    Scales(const Pass& o, const Shape& s, const Tensor& scale, const Tensor& nothing) : by(doubles(scale)), zero(nothing ? doubles(nothing) : Tensor(Number::F64, scale.shape)), step(s.size(), 0), whole(s) {
        block = std::clamp(o.whole("block_size", 0), 0ll, kLongAxis);
        o.need(zero.count() == by.count(), "it has not as many zero points as scales");
        if (by.count() == 1 && by.axes() < 2) return;
        axis = axisOf(o, o.whole("axis", 1), s.size());
        if (block <= 0) block = 1;
        bool fine = by.axes() == 1 && by.count() * block >= s[axis];
        if (by.axes() == s.size() && by.axes() > 1) {
            fine = true, step = stepsOf(by.shape, 1);
            for (size_t k = 0; k < s.size(); ++k) fine = fine && (k == axis ? by.shape[k] * block >= s[k] : by.shape[k] == s[k]);
        } else step[axis] = 1;
        o.need(fine, "its scales do not fit the shape of the input");
    }
    template <class F> void pieces(F&& f) const {  // f(where one begins, how long it is, its scale, its zero): they can be done in any order
        const size_t n = many(whole);
        const double worth = 4.0 * static_cast<double>(n);
        const auto   zeroAt = [this](size_t c) { return static_cast<int>(std::clamp(zero.as<double>()[c], -1e6, 1e6)); };
        if (by.count() == 1 && by.axes() < 2) return shareRows(n, worth, [&](size_t i, size_t to) { f(i, to - i, by.as<double>()[0], zeroAt(0)); });
        if (by.axes() != 1 || block != 1) return each([&](size_t i, double b, double z) { f(i, 1, b, static_cast<int>(std::clamp(z, -1e6, 1e6))); });
        size_t behind = 1;
        for (size_t k = axis + 1; k < whole.size(); ++k) behind *= at0(whole[k]);
        if (n > 0) shareRows(n / behind, worth, [&](size_t i, size_t to) { for (; i < to; ++i) f(i * behind, behind, by.as<double>()[i % at0(whole[axis])], zeroAt(i % at0(whole[axis]))); });
    }
    template <class F> void each(F&& f) const {
        Shape i(whole.size(), 0);
        for (size_t n = 0, all = many(whole); n < all; ++n) {
            long long p = 0;
            for (size_t k = 0; k < i.size(); ++k) p += (k == axis && block > 0 ? i[k] / block : i[k]) * step[k];
            f(n, by.as<double>()[p], zero.as<double>()[p]);
            for (size_t k = i.size(); k-- > 0;) {
                if (++i[k] < whole[k]) break;
                i[k] = 0;
            }
        }
    }
};
void oQuantize(Pass& o) {
    const Tensor& x = o.at(0);
    Number          k = o.has(2) ? o.in[2].kind : Number::U8;
    if (!o.has(2) && o.find("output_dtype")) k = o.whole("output_dtype", 2) == 3 ? Number::I8 : o.whole("output_dtype", 2) == 5 ? Number::I16 : o.whole("output_dtype", 2) == 4 ? Number::U16 : Number::U8;
    const Scales scales(o, x.shape, o.at(1), o.has(2) ? o.in[2] : Tensor());
    o.work.steps += steps(x) * 2.0;
    if (x.kind == Number::F32 && (k == Number::I8 || k == Number::U8)) {
        Tensor& r = o.make(0, k, x.shape);
        return scales.pieces([&](size_t i, size_t n, double by, int zero) { toCodes(n, x.as<float>() + i, static_cast<float>(by), zero, k, r.at() + i); });
    }
    const Tensor v = doubles(x);
    Tensor       r(Number::F64, x.shape);
    double       low, high;
    bounds(k, low, high);
    const bool whole = isWhole(x.kind);
    scales.each([&](size_t i, double by, double zero) {
        const double q = whole || x.kind == Number::F64 ? v.as<double>()[i] / by : static_cast<double>(static_cast<float>(v.as<double>()[i] / by));
        r.as<double>()[i] = std::clamp(evenly(q) + zero, low, high);
    });
    give(o, 0, r, k);
}
void oDequantize(Pass& o) {
    const Tensor& x = o.at(0);
    const Scales  scales(o, x.shape, o.at(1), o.has(2) ? o.in[2] : Tensor());
    o.work.steps += steps(x) * 2.0;
    if (o.at(1).kind == Number::F32 && (x.kind == Number::I8 || x.kind == Number::U8)) {
        Tensor& r = o.make(0, Number::F32, x.shape);
        return scales.pieces([&](size_t i, size_t n, double by, int zero) { toReals(n, x.at() + i, x.kind, zero, static_cast<float>(by), r.as<float>() + i); });
    }
    const Tensor v = doubles(x);
    Tensor       r(Number::F64, x.shape);
    scales.each([&](size_t i, double by, double zero) { r.as<double>()[i] = (v.as<double>()[i] - zero) * by; });
    give(o, 0, r, o.at(1).kind);
}
void oDynamicQuantize(Pass& o) {
    const Tensor x = floats(o.at(0));
    float        low = 0.0f, high = 0.0f;
    for (long long i = 0; i < x.count(); ++i) low = std::min(low, x.as<float>()[i]), high = std::max(high, x.as<float>()[i]);
    const float  by = high == low ? 1.0f : (high - low) / 255.0f;
    const double zero = std::clamp(evenly(static_cast<double>(0.0f - low / by)), 0.0, 255.0);
    Tensor       r(Number::U8, x.shape), s(Number::F32, {}), z(Number::U8, {});
    shareRows(at0(x.count()), 4.0 * steps(x), [&](size_t i, size_t to) { toCodes(to - i, x.as<float>() + i, by, static_cast<int>(zero), Number::U8, r.at() + i); });
    *s.as<float>() = by, *z.as<unsigned char>() = static_cast<unsigned char>(zero);
    o.work.steps += steps(x) * 3.0;
    o.out = {r, s, z};
}
std::vector<short> shorts(const Tensor& t, const Tensor& zero, size_t each) {  // without their zero; each: so many numbers share one
    const Shape        z = zero ? numbersOf(zero) : Shape(1, 0);
    const size_t       n = at0(t.count()), one = z.size() == 1 ? std::max<size_t>(1, n) : std::max<size_t>(1, each);
    std::vector<short> r(n);
    if (z.empty()) throw NetworkFault{"a zero point is empty"};
    if (t.kind == Number::I8 || t.kind == Number::U8) {
        for (size_t i = 0; i < n; i += one) toShorts(std::min(one, n - i), t.at() + i, t.kind, static_cast<short>(z[i / one % z.size()]), &r[i]);
        return r;
    }
    const Shape v = numbersOf(t);
    for (size_t i = 0; i < n; ++i) r[i] = static_cast<short>(v[i] - z[i / one % z.size()]);
    return r;
}
// Products of whole numbers: the rows of a with the columns of b.
Tensor smallProduct(Pass& o, const Tensor& a, const Tensor& za, const Tensor& b, const Tensor& zb) {
    const Stack2 s = stackOf(o, a, b);
    // (The zeros can be one for each row of a, and one for each column of b.)
    const std::vector<short> x = shorts(a, za, s.k), y = shorts(b, zb, 1);
    std::vector<short>       across(s.k * s.n);
    Tensor                   r(Number::I32, s.shape);
    o.work.sums8 += static_cast<double>(s.pairs.size() * s.m) * static_cast<double>(s.k * s.n);
    for (size_t p = 0; p < s.pairs.size(); ++p) {
        turn(s.k, s.n, sizeof(short), reinterpret_cast<const char*>(y.data() + s.pairs[p].second), reinterpret_cast<char*>(across.data()));
        addSmall(s.m, s.k, s.n, x.data() + s.pairs[p].first, across.data(), r.as<int>() + p * s.m * s.n);
    }
    return r;
}
void oMatMulInteger(Pass& o) {
    o.out.resize(1);
    o.out[0] = smallProduct(o, o.at(0), o.has(2) ? o.in[2] : Tensor(), o.at(1), o.has(3) ? o.in[3] : Tensor());
}
// Sums become small numbers again: by * sum + zero; 'by' can be another one for each channel or column.
void settle(Pass& o, const Tensor& sums, const Tensor& sa, const Tensor& sb, const Tensor& sy, const Tensor& zy, size_t each) {
    const Tensor a = doubles(sa), b = doubles(sb), y = doubles(sy);
    o.need(a.count() > 0 && b.count() > 0 && y.count() > 0, "one of its scales is empty");
    const double zero = firstOf(zy);
    const size_t nb = at0(b.count()), n = at0(sums.count()), one = nb == 1 ? n : std::max<size_t>(1, each);
    const auto   by = [&](size_t i) { return static_cast<float>(a.as<double>()[0]) * static_cast<float>(b.as<double>()[nb == 1 ? 0 : i / one % nb]) / static_cast<float>(y.as<double>()[0]); };
    const int*   from = sums.as<int>();
    o.work.steps += steps(sums);
    if (zy.kind == Number::I8 || zy.kind == Number::U8) {
        Tensor r(zy.kind, sums.shape);
        const auto some = [&](size_t i, size_t to) { toCodes(to - i, from + i, by(i), static_cast<int>(zero), zy.kind, r.at() + i); };
        if (nb == 1) shareRows(n, 4.0 * steps(sums), some);
        else shareRows((n + one - 1) / one, 4.0 * steps(sums), [&](size_t k, size_t to) { for (; k < to; ++k) some(k * one, std::min(n, (k + 1) * one)); });
        return give(o, 0, r, zy.kind);
    }
    double low, high;
    bounds(zy.kind, low, high);
    Tensor r(Number::F64, sums.shape);
    for (size_t i = 0; i < n; ++i) r.as<double>()[i] = std::clamp(evenly(static_cast<double>(static_cast<float>(from[i]) * by(i))) + zero, low, high);
    give(o, 0, r, zy.kind);
}
void oQLinearMatMul(Pass& o) {
    const Tensor sums = smallProduct(o, o.at(0), o.at(2), o.at(3), o.at(5));
    settle(o, sums, o.at(1), o.at(4), o.at(6), o.at(7), 1);
}
Tensor smallConvolved(Pass& o, const Tensor& x, const Tensor& zx, const Tensor& w, const Tensor& zw, const Tensor& bias) {
    if (x.axes() < 3 || w.axes() != x.axes()) o.wrong("X num_dims does not match W num_dims. X: " + shapeText(x.shape) + " W: " + shapeText(w.shape));
    const size_t groups = at0(std::clamp(o.whole("group", 1), 1ll, kLongAxis)), n = at0(x.shape[0]), c = at0(x.shape[1]), m = at0(w.shape[0]), each = at0(w.shape[1]), mine = m / groups;
    const Window win = windowOf(o, x.shape, Shape(w.shape.begin() + 2, w.shape.end()), false);
    const Shape  picture = pictureOf(x);
    const size_t in = many(picture), out = many(win.out), kernel = many(win.kernel), rows = each * kernel;
    if (static_cast<double>(each) * static_cast<double>(groups) != static_cast<double>(c) || m % groups) o.wrong("Input channels C is not equal to kernel channels * group.");
    const std::vector<short> p = shorts(x, zx, 1), f = shorts(w, zw, rows);
    Tensor                   r(Number::I32, resultOf(x.shape[0], w.shape[0], win.out));
    const double             all = static_cast<double>(n * m) * static_cast<double>(rows) * static_cast<double>(out);
    o.work.sums8 += all;
    if (bias) {
        const Shape b = numbersOf(bias);
        o.need(b.size() == m, "its bias does not have one number for each kernel");
        for (size_t k = 0; k < n * m; ++k) std::fill(r.as<int>() + k * out, r.as<int>() + (k + 1) * out, static_cast<int>(b[k % m]));
    }
    if (n * c * in == 0 || out == 0) return r;
    if (each == 1 && mine == 1 && picture.size() == 2) return eachChannel(o, win, picture, n, c, p.data(), f.data(), r.as<int>()), r;
    const size_t block = std::clamp<size_t>(131072 / std::max<size_t>(1, rows), 4, 256), blocks = (out + block - 1) / block;
    const auto   work = [&](size_t b, size_t last) {
        std::vector<short> seen(rows * block);
        std::vector<int>   sums(block * mine);
        for (; b < last; ++b) {
            const size_t from = b * block, to = std::min(out, from + block), some = to - from;
            const Sight  sight(win, picture, from, to);
            for (size_t k = 0; k < n; ++k)
                for (size_t g = 0; g < groups; ++g) {
                    o.goOn();
                    for (size_t j = 0; j < each; ++j) {
                        const short* const q = p.data() + (k * c + g * each + j) * in;
                        for (size_t e = 0; e < kernel; ++e) {
                            const int* const at = &sight.at[e * some];
                            short* const     s = &seen[j * kernel + e];
                            for (size_t i = 0; i < some; ++i) s[i * rows] = at[i] < 0 ? short{0} : q[at[i]];
                        }
                    }
                    std::fill(sums.begin(), sums.end(), 0);
                    addSmall(some, rows, mine, seen.data(), f.data() + g * mine * rows, sums.data());
                    for (size_t q = 0; q < mine; ++q) {
                        int* const s = r.as<int>() + (k * m + g * mine + q) * out + from;
                        for (size_t i = 0; i < some; ++i) s[i] += sums[i * mine + q];
                    }
                }
        }
    };
    if (blocks < 4) work(0, blocks);
    else shareRows(blocks, all, work);
    return r;
}
void oConvInteger(Pass& o) {
    o.out.resize(1);
    o.out[0] = smallConvolved(o, o.at(0), o.has(2) ? o.in[2] : Tensor(), o.at(1), o.has(3) ? o.in[3] : Tensor(), Tensor());
}
void oQLinearConv(Pass& o) {
    const Tensor sums = smallConvolved(o, o.at(0), o.at(2), o.at(3), o.at(5), o.has(8) ? o.in[8] : Tensor());
    settle(o, sums, o.at(1), o.at(4), o.at(6), o.at(7), at0(sums.count()) / std::max<size_t>(1, at0(sums.shape[0] * sums.shape[1])));
}
// Layers of onnxruntime's own for small numbers: worked on as real ones.
Tensor realOf(const Tensor& t, const Tensor& scale, const Tensor& zero) {
    const double by = firstOf(scale), z = zero ? firstOf(zero) : 0.0;
    if ((t.kind == Number::I8 || t.kind == Number::U8) && scale.kind == Number::F32 && std::fabs(z) < 1e6) {
        Tensor r(Number::F32, t.shape);
        return shareRows(at0(t.count()), 4.0 * steps(t), [&](size_t i, size_t to) { toReals(to - i, t.at() + i, t.kind, static_cast<int>(z), static_cast<float>(by), r.as<float>() + i); }), r;
    }
    Tensor r = doubles(t);
    for (long long i = 0; i < r.count(); ++i) r.as<double>()[i] = (r.as<double>()[i] - z) * by;
    return floats(r);
}
Tensor smallOf(const Tensor& t, const Tensor& scale, const Tensor& zero, Number k) {
    const double by = static_cast<double>(static_cast<float>(firstOf(scale))), z = zero ? firstOf(zero) : 0.0;
    if (t.kind == Number::F32 && (k == Number::I8 || k == Number::U8) && std::fabs(z) < 1e6) {
        Tensor r(k, t.shape);
        return shareRows(at0(t.count()), 4.0 * steps(t), [&](size_t i, size_t to) { toCodes(to - i, t.as<float>() + i, static_cast<float>(by), static_cast<int>(z), k, r.at() + i); }), r;
    }
    Tensor       r = doubles(t);
    double       low, high;
    bounds(k, low, high);
    for (long long i = 0; i < r.count(); ++i) r.as<double>()[i] = std::clamp(evenly(static_cast<double>(static_cast<float>(r.as<double>()[i] / by))) + z, low, high);
    return convert(r, k);
}
void sub(Pass& o, const char* name, std::vector<Tensor> in, Tensor& to) {  // another layer does it
    Pass p{o.n, o.g, o.set, std::move(in), {}, {}, o.stop};
    opNamed("", name)(p);
    to = p.out[0], o.work.steps += p.work.steps + p.work.sums, o.work.sums8 += p.work.sums8;
}
template <int which> void oQLinearTwo(Pass& o) {  // A, its scale, its zero, B ..., scale and zero of the result
    Tensor r;
    sub(o, which ? "Mul" : "Add", {realOf(o.at(0), o.at(1), o.has(2) ? o.in[2] : Tensor()), realOf(o.at(3), o.at(4), o.has(5) ? o.in[5] : Tensor())}, r);
    o.out.resize(1), o.out[0] = smallOf(r, o.at(6), o.has(7) ? o.in[7] : Tensor(), o.at(0).kind);
}
template <int which> void oQLinearOne(Pass& o) {  // X, its scale, its zero, scale and zero of the result
    static const char* const kNames[] = {"Sigmoid", "LeakyRelu", "GlobalAveragePool", "AveragePool", "Softmax"};
    Tensor                   x = realOf(o.at(0), o.at(1), o.has(2) ? o.in[2] : Tensor()), r;
    const bool               last = (which == 2 || which == 3) && o.whole("channels_last", 0) != 0;
    std::vector<size_t>      there{0, x.axes() - 1}, back{0};
    if (last) {
        (void)o.at(0, 3);
        for (size_t k = 1; k + 1 < x.axes(); ++k) there.push_back(k), back.push_back(k + 1);
        back.push_back(1), x = turnedTo(x, there);
    }
    sub(o, kNames[which], {x}, r);
    if (last) r = turnedTo(r, back);
    o.out.resize(1), o.out[0] = smallOf(r, o.at(3), o.has(4) ? o.in[4] : Tensor(), o.at(0).kind);
}
void oQLinearConcat(Pass& o) {  // scale, zero, and then three for each
    std::vector<Tensor> in;
    for (size_t k = 2; k + 2 < o.n.own; k += 3) in.push_back(realOf(o.at(k), o.at(k + 1), o.at(k + 2)));
    Tensor r;
    sub(o, "Concat", in, r);
    o.out.resize(1), o.out[0] = smallOf(r, o.at(0), o.at(1), o.at(1).kind);
}
void oQGemm(Pass& o) {  // A, scale, zero, B, scale, zero, C, scale and zero of the result
    const Tensor a = o.whole("transA", 0) ? flipped(o.at(0)) : o.at(0), b = o.whole("transB", 0) ? flipped(o.at(3)) : o.at(3);
    o.need(a.axes() == 2 && b.axes() == 2, "it needs two matrices");
    Tensor       sums = smallProduct(o, a, o.at(2), b, o.has(5) ? o.in[5] : Tensor());
    if (o.has(6)) {
        const Shape c = numbersOf(o.in[6]), by = spreadTo(o.in[6].shape, sums.shape, 1);
        for (long long i = 0; i < sums.shape[0]; ++i) for (long long j = 0; j < sums.shape[1]; ++j) sums.as<int>()[i * sums.shape[1] + j] += static_cast<int>(c[at0(i * by[0] + j * by[1])]);
    }
    if (o.has(7)) {
        Tensor by = floats(o.at(1));
        return settle(o, sums, by, o.at(4), o.at(7), o.at(8), 1);
    }
    Tensor       r = doubles(sums);
    const double by = firstOf(o.at(1)) * firstOf(o.at(4)) * o.number("alpha", 1.0);
    for (long long i = 0; i < r.count(); ++i) r.as<double>()[i] *= by;
    give(o, 0, r, Number::F32);
}
void oMatMulToFloat(Pass& o) {  // MatMulIntegerToFloat: A, B, scale A, scale B, zero A, zero B, bias
    const Tensor sums = smallProduct(o, o.at(0), o.has(4) ? o.in[4] : Tensor(), o.at(1), o.has(5) ? o.in[5] : Tensor());
    const Tensor sb = doubles(o.at(3)), bias = o.has(6) ? doubles(o.in[6]) : Tensor();
    Tensor       r = doubles(sums);
    const size_t n = r.axes() ? at0(r.shape.back()) : 1, nb = at0(sb.count());
    o.need((nb == 1 || nb == n) && (!bias || at0(bias.count()) == n), "its scales or its bias do not fit the result");
    for (size_t i = 0; i < at0(r.count()); ++i) r.as<double>()[i] = r.as<double>()[i] * firstOf(o.at(2)) * sb.as<double>()[nb == 1 ? 0 : i % n] + (bias ? bias.as<double>()[i % n] : 0.0);
    give(o, 0, r, Number::F32);
}
void oDynamicMatMul(Pass& o) {  // DynamicQuantizeMatMul: A, B, scale B, zero B, bias
    Pass p{o.n, o.g, o.set, {o.at(0)}, {}, {}, o.stop};
    oDynamicQuantize(p);
    Pass q{o.n, o.g, o.set, {p.out[0], o.at(1), p.out[1], o.at(2), p.out[2], o.has(3) ? o.in[3] : Tensor(), o.has(4) ? o.in[4] : Tensor()}, {}, {}, o.stop};
    oMatMulToFloat(q);
    o.out = q.out, o.work += p.work, o.work += q.work;
}

struct Known {
    const char* domain;
    const char* name;
    LayerFn        fn;
};
constexpr const char *kPlain = "", *kRuntime = "com.microsoft";
constexpr Known kKnown[] = {
    {kPlain, "MatMul", oMatMul}, {kPlain, "Gemm", oGemm}, {kPlain, "Einsum", oEinsum}, {kPlain, "Det", oDet}, {kPlain, "Conv", oConv}, {kPlain, "ConvTranspose", oConvTranspose}, {kPlain, "MaxPool", oPool<pMax>},
    {kPlain, "AveragePool", oPool<pMean>}, {kPlain, "LpPool", oPool<pPower>}, {kPlain, "GlobalAveragePool", oWhole<pMean>}, {kPlain, "GlobalMaxPool", oWhole<pMax>}, {kPlain, "GlobalLpPool", oWhole<pPower>},
    {kPlain, "MaxUnpool", oMaxUnpool}, {kPlain, "Col2Im", oCol2Im}, {kPlain, "BatchNormalization", oBatchNorm}, {kPlain, "InstanceNormalization", oInstanceNorm}, {kPlain, "GroupNormalization", oInstanceNorm},
    {kPlain, "LayerNormalization", oLayerNorm<true>}, {kPlain, "RMSNormalization", oLayerNorm<false>}, {kPlain, "MeanVarianceNormalization", oMvn}, {kPlain, "LpNormalization", oLpNorm}, {kPlain, "LRN", oLrn},
    {kPlain, "RNN", oCells<1>}, {kPlain, "GRU", oCells<3>}, {kPlain, "LSTM", oCells<4>}, {kPlain, "QuantizeLinear", oQuantize}, {kPlain, "DequantizeLinear", oDequantize}, {kPlain, "DynamicQuantizeLinear", oDynamicQuantize},
    {kPlain, "MatMulInteger", oMatMulInteger}, {kPlain, "QLinearMatMul", oQLinearMatMul}, {kPlain, "ConvInteger", oConvInteger}, {kPlain, "QLinearConv", oQLinearConv}, {kRuntime, "QuantizeLinear", oQuantize},
    {kRuntime, "DequantizeLinear", oDequantize}, {kRuntime, "FusedConv", oConv}, {kRuntime, "FusedGemm", oGemm}, {kRuntime, "FusedMatMul", oFusedMatMul}, {kRuntime, "QLinearAdd", oQLinearTwo<0>}, {kRuntime, "QLinearMul", oQLinearTwo<1>},
    {kRuntime, "QLinearSigmoid", oQLinearOne<0>}, {kRuntime, "QLinearLeakyRelu", oQLinearOne<1>}, {kRuntime, "QLinearGlobalAveragePool", oQLinearOne<2>}, {kRuntime, "QLinearAveragePool", oQLinearOne<3>},
    {kRuntime, "QLinearSoftmax", oQLinearOne<4>}, {kRuntime, "QLinearConcat", oQLinearConcat}, {kRuntime, "QGemm", oQGemm}, {kRuntime, "MatMulIntegerToFloat", oMatMulToFloat}, {kRuntime, "DynamicQuantizeMatMul", oDynamicMatMul}};

}  // namespace

LayerFn sumsNamed(const std::string& domain, const std::string& name) {
    for (const Known& k : kKnown)
        if (name == k.name && domain == k.domain) return k.fn;
    return nullptr;
}

}  // namespace ckt
