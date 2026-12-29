// =============================================================================
//  circuit/network_learned.cpp  -  what scikit-learn learns
// =============================================================================
//  The layers of ai.onnx.ml: lines, trees and support vectors, and what comes before and
//  after them, such as scales, gaps that are filled, and labels. They decide as onnxruntime
//  does, also where two labels have the same score; that is why the sums are done with the
//  same numbers as there (32 bits) and in the same order.
//
//  Texts are the numbers under which they stand in Network::texts.
// =============================================================================
#include "network.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace ckt {
namespace {

using Floats = std::vector<float>;

size_t at0(long long n) { return static_cast<size_t>(n); }
Tensor floats(const Tensor& t) { return convert(t, Number::F32); }
template <class T> std::vector<T> realsIn(const Pass& o, const char* name) {
    const Attribute* const a = o.find(name);
    if (!a) return {};
    std::vector<T> r;
    if (a->tensor && a->floats.empty()) {
        const Tensor t = convert(a->tensor, Number::F64);
        for (long long k = 0; k < t.count(); ++k) r.push_back(static_cast<T>(t.as<double>()[k]));
    }
    for (double x : a->floats) r.push_back(static_cast<T>(x));
    return r;
}
struct Rows {  // samples below each other; one alone may come without that axis
    size_t n, wide;
};
Rows rowsOf(const Pass& o, const Tensor& x) {
    if (x.axes() != 1 && x.axes() != 2) o.wrong("Input shape needs to be at least a single dimension, and at most two.");
    return {x.axes() == 1 ? 1 : at0(x.shape[0]), at0(x.shape.back())};
}

// ---- Scores ---------------------------------------------------------------------------------------------------------------------------------
float logistic(float x) {
    const float w = 1.0f / (1.0f + std::exp(-std::fabs(x)));
    return x < 0.0f ? 1.0f - w : w;
}
float probit(float p) {
    const float x = 2.0f * p - 1.0f, l = std::log((1.0f - x) * (1.0f + x)), a = 2.0f / (3.14159265f * 0.147f) + 0.5f * l;
    return std::sqrt(2.0f) * (x < 0.0f ? -1.0f : 1.0f) * std::sqrt(-a + std::sqrt(a * a - l / 0.147f));
}
enum class Second { None, Rest, Minus };  // where there is one score for two labels, the other one gets: nothing, 1 - it, - it
void finish(const std::string& how, Floats& s, Second second) {
    if (how == "PROBIT") {
        for (float& x : s) x = probit(x);
    } else if (s.size() == 1) {
        const float x = s[0];
        if (second == Second::None) return;
        if (second == Second::Rest) s = {1.0f - x, x};  // (whatever 'how' says)
        else if (how == "LOGISTIC") s = {logistic(-x), logistic(x)};
        else s = {-x, x};
    } else if (how == "LOGISTIC") {
        for (float& x : s) x = logistic(x);
    } else if ((how == "SOFTMAX" || how == "SOFTMAX_ZERO") && !s.empty()) {
        const float top = *std::max_element(s.begin(), s.end());
        float       sum = 0.0f;
        for (float& x : s)
            if (how == "SOFTMAX_ZERO" && std::fabs(x) <= 1e-7f) x *= std::exp(-top);
            else x = std::exp(x - top), sum += x;
        for (float& x : s) x /= sum;
    }
}
Shape labelsOf(const Pass& o) {
    for (const char* const name : {"classlabels_int64s", "classlabels_ints", "classlabels_strings"})
        if (Shape s = o.wholes(name); !s.empty()) return s;
    o.wrong("it has no labels");
}
struct Verdict {  // what a classifier gives: a label for each sample, and a row of scores
    Tensor label, score;
    size_t wide;
    Verdict(Pass& o, size_t n, size_t many) : label(o.make(0, Number::I64, {static_cast<long long>(n)})), score(o.make(1, Number::F32, {static_cast<long long>(n), static_cast<long long>(many)})), wide(many) {}
    void row(size_t i, long long what, const Floats& s) {
        label.as<long long>()[i] = what;
        for (size_t k = 0; k < wide; ++k) score.as<float>()[i * wide + k] = k < s.size() ? s[k] : 0.0f;
    }
};

// ---- Lines ----------------------------------------------------------------------------------------------------------------------------------
void oLinear(Pass& o) {
    const bool   sorts = o.n.op == "LinearClassifier";
    const Tensor x     = floats(o.at(0));
    const Rows   r     = rowsOf(o, x);
    const Floats by = realsIn<float>(o, "coefficients"), plus = realsIn<float>(o, "intercepts");
    const Shape  labels = sorts ? labelsOf(o) : Shape();
    const size_t rows   = sorts ? plus.size() : at0(std::max(1LL, o.whole("targets", 1)));
    const bool   pair   = rows == 1 && labels.size() == 2;
    if (rows == 0 || by.size() / rows < r.wide || (rows > 1 && sorts && labels.size() < rows)) o.wrong("its numbers do not fit to the " + std::to_string(r.wide) + " columns that it gets");
    fits(Number::F32, {static_cast<long long>(r.n), static_cast<long long>(rows)});
    const std::string how = o.word("post_transform", "NONE");
    std::vector<Floats> all(r.n, Floats(rows));
    for (size_t i = 0; i < r.n; ++i)
        for (size_t k = 0; k < rows; ++k) {
            double sum = plus.size() == rows ? static_cast<double>(plus[k]) : 0.0;
            for (size_t j = 0; j < r.wide; ++j) sum += static_cast<double>(by[k * r.wide + j]) * static_cast<double>(x.as<float>()[i * r.wide + j]);
            all[i][k] = static_cast<float>(sum);
        }
    o.work.sums += static_cast<double>(r.n) * static_cast<double>(rows * r.wide);
    if (sorts) {
        Verdict v(o, r.n, pair ? 2 : rows);
        for (size_t i = 0; i < r.n; ++i) {
            const size_t    best = static_cast<size_t>(std::max_element(all[i].begin(), all[i].end()) - all[i].begin());
            const long long what = rows > 1 ? labels[best] : pair ? labels[all[i][0] > 0.0f] : all[i][0] > 0.0f;
            finish(how, all[i], pair ? Second::Rest : Second::None);
            v.row(i, what, all[i]);
        }
        return;
    }
    const Tensor y = o.make(0, Number::F32, {static_cast<long long>(r.n), static_cast<long long>(rows)});
    for (size_t i = 0; i < r.n; ++i) finish(how, all[i], Second::None), std::copy(all[i].begin(), all[i].end(), y.as<float>() + i * rows);
}

// ---- Trees ----------------------------------------------------------------------------------------------------------------------------------
enum Branches { bLeaf, bAtMost, bBelow, bAtLeast, bAbove, bEqual, bOther };
struct Forest : Ready {  // laid out once, when the network is read
    struct Branch {
        Branches how     = bLeaf;
        bool     gaps    = false;  // a number that is missing goes to 'yes'
        size_t   feature = 0, yes = 0, no = 0, first = 0, many = 0;  // of a leaf: which of 'leaves'
        double   at      = 0.0;
    };
    struct Leaf {
        size_t to;
        double by;
    };
    std::vector<Branch> all;
    std::vector<Leaf>   leaves;
    std::vector<size_t> roots;
    std::vector<double> base;
    size_t              outs = 1, features = 0;
    bool                one = false, positive = true;  // two labels, of which only one gets scores; none of them is negative
};
template <class T> struct Sum {
    T    x    = 0;
    bool some = false;
};
template <class T> long long decide(const Forest& f, const Shape& labels, std::vector<Sum<T>>& s, Second& second) {
    const auto pair = [&] {  // of two labels
        const T x = s.size() > 1 && s[1].some ? s[1].x : s[0].some ? s[0].x : T(0);
        if (!f.one) return static_cast<long long>(x > T(0));
        second = f.positive ? Second::Rest : Second::Minus;
        return labels[f.positive ? static_cast<double>(x) > 0.5 : x > T(0)];
    };
    const auto base = [&](size_t k) { return static_cast<T>(f.base[k]); };
    second          = Second::None;
    if (f.outs == 1) {
        if (f.base.size() == 2) s[0].x += base(1), s.push_back(s[0]), s[1].some = true, s[0].x = -s[0].x;
        else if (f.base.size() == 1) s[0].x += base(0);
        s[0].some = true;
        return pair();
    }
    if (f.outs == 2) {
        if (f.base.size() == 2 && s[1].some) s[1].x = base(1) + s[0].x, s[0].x = -s[1].x;
        else if (f.base.size() == 2) s[1].x += base(1), s[0].x += base(0);
        else if (f.base.size() < 2) {
            if (f.base.size() == 1) s[0].x += base(0);
            else second = Second::Minus;
            if (!s[1].some) s.pop_back();
        }
        return pair();
    }
    size_t best = s.size();
    for (size_t k = 0; k < s.size(); ++k) {
        if (k < f.base.size()) s[k].x += base(k), s[k].some = true;
        if (s[k].some && (best == s.size() || s[k].x > s[best].x)) best = k;
    }
    return labels[best == s.size() ? 0 : best];
}
template <class T> void walk(Pass& o, const Forest& f, const T* x, const Rows& r) {
    const bool        sorts  = o.n.op == "TreeEnsembleClassifier";
    const Shape       labels = sorts ? labelsOf(o) : Shape();
    const std::string how = o.word("post_transform", "NONE"), together = o.word("aggregate_function", "SUM");
    const int         most = together == "MAX" ? 1 : together == "MIN" ? -1 : 0;
    const auto        out  = static_cast<long long>(f.outs);
    std::vector<Verdict> v;
    Tensor               y;
    if (sorts) v.emplace_back(o, r.n, f.outs);
    else y = o.make(0, Number::F32, {static_cast<long long>(r.n), out});
    double seen = 0.0;
    for (size_t i = 0; i < r.n; ++i, x += r.wide) {
        std::vector<Sum<T>> s(f.outs);
        for (size_t k : f.roots) {
            for (; f.all[k].how != bLeaf; seen += 4.0) {
                const Forest::Branch& b   = f.all[k];
                const T               a   = x[b.feature], at = static_cast<T>(b.at);
                bool                  yes = b.gaps && std::isnan(a);
                switch (b.how) {
                    case bAtMost: yes = yes || a <= at; break;
                    case bBelow: yes = yes || a < at; break;
                    case bAtLeast: yes = yes || a >= at; break;
                    case bAbove: yes = yes || a > at; break;
                    case bEqual: yes = yes || !(a < at || a > at || std::isnan(a)); break;
                    default: yes = yes || a < at || a > at || std::isnan(a); break;
                }
                k = yes ? b.yes : b.no;
            }
            for (size_t j = 0; j < f.all[k].many; ++j) {
                const Forest::Leaf& l  = f.leaves[f.all[k].first + j];
                Sum<T>&             to = s[l.to];
                const T             by = static_cast<T>(l.by);
                if (most == 0) to.x += by;
                else if (!to.some || (most > 0 ? by > to.x : by < to.x)) to.x = by;
                to.some = true;
            }
        }
        Second second = Second::None;
        Floats r32;
        if (sorts) {
            const long long what = decide(f, labels, s, second);
            for (const Sum<T>& k : s) r32.push_back(k.some ? static_cast<float>(k.x) : 0.0f);
            finish(how, r32, second);
            v[0].row(i, what, r32);
            continue;
        }
        for (size_t k = 0; k < s.size(); ++k) {  // (one of many targets for which no leaf says anything stays 0)
            if (together == "AVERAGE") s[k].x /= static_cast<T>(f.roots.size());
            if (f.base.size() == f.outs && (s[k].some || f.outs == 1)) s[k].x += static_cast<T>(f.base[k]);
            r32.push_back(static_cast<float>(s[k].x));
        }
        finish(how, r32, Second::None);
        std::copy(r32.begin(), r32.end(), y.as<float>() + i * f.outs);
    }
    o.work.steps += seen;
}
void oTrees(Pass& o) {
    const auto* const f = static_cast<const Forest*>(o.n.ready.get());
    const Rows        r = rowsOf(o, o.at(0));
    if (!f || r.wide < f->features) o.wrong("its trees look at " + std::to_string(f ? f->features : 0) + " columns, and it gets " + std::to_string(r.wide));
    if (o.at(0).kind == Number::F64) walk(o, *f, o.at(0).as<double>(), r);
    else {
        const Tensor x = floats(o.at(0));
        walk(o, *f, x.as<float>(), r);
    }
}

// ---- Support vectors ------------------------------------------------------------------------------------------------------------------------
struct Kernel {
    std::string how;
    float       gamma = 0.0f, zero = 0.0f, power = 0.0f;
    explicit Kernel(const Pass& o) : how(o.word("kernel_type", "LINEAR")) {
        const Floats p = realsIn<float>(o, "kernel_params");
        if (p.size() == 3) gamma = p[0], zero = p[1], power = p[2];
    }
    float operator()(const float* a, const float* b, size_t n) const {
        float sum = 0.0f;
        if (how == "RBF") {
            for (size_t k = 0; k < n; ++k) sum += (a[k] - b[k]) * (a[k] - b[k]);
            return std::exp(-gamma * sum);
        }
        for (size_t k = 0; k < n; ++k) sum += a[k] * b[k];
        if (how == "LINEAR") return sum;
        sum = gamma * sum + zero;
        return how == "SIGMOID" ? std::tanh(sum) : power == 2.0f ? sum * sum : power == 3.0f ? sum * sum * sum : std::pow(sum, power);
    }
};
// From what speaks for each label against each other one to one probability for each (Wu, Lin and Weng 2004, the second way).
Floats together(const std::vector<Floats>& r) {
    const size_t        n = r.size();
    Floats              p(n, 1.0f / static_cast<float>(n)), qp(n);
    std::vector<Floats> q(n, Floats(n));
    for (size_t i = 0; i < n; ++i)
        for (size_t j = 0; j < n; ++j)
            if (j != i) q[i][i] += r[j][i] * r[j][i], q[i][j] = -r[j][i] * r[i][j];
    for (int go = 0; go < 100; ++go) {
        float all = 0.0f, worst = 0.0f;
        for (size_t i = 0; i < n; ++i) {
            qp[i] = 0.0f;
            for (size_t j = 0; j < n; ++j) qp[i] += q[i][j] * p[j];
            all += p[i] * qp[i];
        }
        for (float x : qp) worst = std::max(worst, std::fabs(x - all));
        if (worst < 0.005f / static_cast<float>(n)) break;
        for (size_t i = 0; i < n; ++i) {
            const float d = (all - qp[i]) / q[i][i];
            p[i] += d;
            all = (all + d * (d * q[i][i] + 2.0f * qp[i])) / (1.0f + d) / (1.0f + d);
            for (size_t j = 0; j < n; ++j) qp[j] = (qp[j] + d * q[i][j]) / (1.0f + d), p[j] /= 1.0f + d;
        }
    }
    return p;
}
void oVectors(Pass& o) {  // SVMClassifier, SVMRegressor
    const bool   sorts = o.n.op == "SVMClassifier";
    const Tensor x     = floats(o.at(0));
    const Rows   r     = rowsOf(o, x);
    const Floats by = realsIn<float>(o, "coefficients"), rho = realsIn<float>(o, "rho"), with = realsIn<float>(o, "support_vectors"), a = realsIn<float>(o, "prob_a"), b = realsIn<float>(o, "prob_b");
    const Shape  labels = sorts ? labelsOf(o) : Shape(), each = o.wholes("vectors_per_class");
    const size_t c      = std::max<size_t>(1, labels.size()), pairs = c * (c - 1) / 2;
    const Kernel kernel(o);
    long long    all = sorts ? 0 : std::clamp(o.whole("n_supports", 0), 0ll, kLongAxis);
    if (c > 4096) o.wrong("it has more labels than the lab can deal with");
    for (long long k : each) all += sorts ? std::clamp(k, 0ll, kLongAxis) : 0;
    const size_t n     = at0(std::min(all, kLongAxis));
    const bool   right = !rho.empty() && by.size() < size_t{1} << 28 && (n == 0 ? by.size() / c >= r.wide : with.size() >= n && with.size() / n == r.wide && by.size() / n >= std::max<size_t>(1, c - 1));
    if (!right || (sorts && n && (each.size() != c || rho.size() < pairs || a.size() != b.size() || (!a.empty() && a.size() < pairs)))) o.wrong("its numbers do not fit to the " + std::to_string(r.wide) + " columns that it gets");
    o.work.sums += static_cast<double>(r.n) * static_cast<double>((n ? n : c) * r.wide + n * (c - 1)), o.work.steps += 4.0 * static_cast<double>(r.n) * static_cast<double>(n);
    const auto nearTo = [&](const float* row) {  // how near a sample lies to each of the vectors
        Floats k(n);
        for (size_t v = 0; v < n; ++v) k[v] = kernel(row, with.data() + v * r.wide, r.wide);
        return k;
    };
    const auto line = [&](const float* row, size_t k) {
        double sum = static_cast<double>(rho[0]);
        for (size_t j = 0; j < r.wide; ++j) sum += static_cast<double>(by[k * r.wide + j]) * static_cast<double>(row[j]);
        return static_cast<float>(sum);
    };
    if (!sorts) {
        const Tensor y   = o.make(0, Number::F32, {static_cast<long long>(r.n), 1});
        const bool   one = o.whole("one_class", 0) != 0;
        for (size_t i = 0; i < r.n; ++i) {
            const float* const row = x.as<float>() + i * r.wide;
            float              s   = 0.0f;
            if (n) {
                const Floats k   = nearTo(row);
                double       sum = static_cast<double>(rho[0]);
                for (size_t v = 0; v < n; ++v) sum += static_cast<double>(k[v]) * static_cast<double>(by[v]);
                s = static_cast<float>(sum);
            } else s = line(row, 0);
            y.as<float>()[i] = one ? (s > 0.0f ? 1.0f : -1.0f) : s;
        }
        return;
    }
    const std::string how = o.word("post_transform", "NONE");
    const bool        positive = std::all_of(by.begin(), by.end(), [](float k) { return k >= 0.0f; }), odds = n && !a.empty();
    Verdict           y(o, r.n, n && !odds ? std::max<size_t>(2, pairs) : c);
    for (size_t i = 0; i < r.n; ++i) {
        const float* const row = x.as<float>() + i * r.wide;
        Floats             s;
        size_t             best = 0;
        if (!n) {
            for (size_t k = 0; k < c; ++k) s.push_back(line(row, k));
            best = static_cast<size_t>(std::max_element(s.begin(), s.end()) - s.begin());
            if (c == 2 && a.empty() && (positive ? s[best] >= 0.5f : s[best] > 0.0f)) best = 1;
        } else {
            const Floats        like = nearTo(row);
            std::vector<int>    votes(c);
            std::vector<size_t> from(c + 1);
            std::vector<Floats> against(c, Floats(c));
            for (size_t k = 0; k < c; ++k) from[k + 1] = from[k] + at0(std::max(0LL, each[k]));
            for (size_t p = 0, q = 0; p + 1 < c; ++p)
                for (size_t k = p + 1; k < c; ++k, ++q) {
                    double sum = 0.0;
                    for (size_t v = from[p]; v < from[p + 1]; ++v) sum += static_cast<double>(by[(k - 1) * n + v] * like[v]);
                    for (size_t v = from[k]; v < from[k + 1]; ++v) sum += static_cast<double>(by[p * n + v] * like[v]);
                    s.push_back(static_cast<float>(sum + static_cast<double>(rho[q])));
                    ++votes[s.back() > 0.0f ? p : k];
                    if (odds) against[p][k] = std::min(std::max(1.0f - logistic(s.back() * a[q] + b[q]), 1e-7f), 1.0f - 1e-7f), against[k][p] = 1.0f - against[p][k];
                }
            best = static_cast<size_t>(std::max_element(votes.begin(), votes.end()) - votes.begin());
            if (odds) s = together(against);
        }
        finish(how, s, n && !odds && c <= 2 ? (how == "NONE" ? Second::Minus : Second::Rest) : Second::None);
        y.row(i, labels[best], s);
    }
}

// ---- Before and after them --------------------------------------------------------------------------------------------------------------------
void oScaler(Pass& o) {
    const Tensor x = floats(o.at(0));
    const Rows   r = rowsOf(o, x);
    const Floats minus = realsIn<float>(o, "offset"), by = realsIn<float>(o, "scale");
    if (minus.size() != by.size() || (by.size() != 1 && by.size() != r.wide)) o.wrong("Either both scale and offset can be of feature size (" + std::to_string(r.wide) + ") or 1");
    const Tensor y = o.make(0, Number::F32, x.shape);
    for (size_t i = 0; i < r.n * r.wide; ++i) y.as<float>()[i] = (x.as<float>()[i] - minus[by.size() == 1 ? 0 : i % r.wide]) * by[by.size() == 1 ? 0 : i % r.wide];
    o.work.steps += static_cast<double>(x.count()) * 2.0;
}
void oNormalizer(Pass& o) {
    const Tensor      x   = floats(o.at(0));
    const Rows        r   = rowsOf(o, x);
    const std::string how = o.word("norm", "MAX");
    const Tensor      y   = o.make(0, Number::F32, x.shape);
    for (size_t i = 0; i < r.n && r.wide; ++i) {
        const float* const p = x.as<float>() + i * r.wide;
        float              sum = how == "MAX" ? p[0] : 0.0f;
        for (size_t k = 0; k < r.wide; ++k) sum = how == "MAX" ? std::max(sum, p[k]) : sum + (how == "L1" ? std::fabs(p[k]) : p[k] * p[k]);
        if (how == "L2") sum = std::sqrt(sum);
        for (size_t k = 0; k < r.wide; ++k) y.as<float>()[i * r.wide + k] = std::equal_to<float>()(sum, 0.0f) ? p[k] : p[k] / sum;
    }
    o.work.steps += static_cast<double>(x.count()) * 3.0;
}
void oPickColumns(Pass& o) {  // ArrayFeatureExtractor
    const Tensor& x = o.at(0);
    const Shape   at = numbersOf(o.at(1));
    if (x.axes() == 0 || at.empty()) o.wrong("it needs at least one column");
    const size_t c = at0(x.shape.back()), size = at0(sizeOf(x.kind)), n = c ? at0(x.count()) / c : 0;
    Shape        s = x.shape;
    s.back()       = static_cast<long long>(at.size());
    if (x.axes() == 1) s = {1, s[0]};
    const Tensor r = o.make(0, x.kind, s);
    for (size_t i = 0; i < n; ++i)
        for (size_t k = 0; k < at.size(); ++k) {
            if (at[k] < 0 || at0(at[k]) >= c) o.wrong("Invalid Y argument: index is out of range: Y[" + std::to_string(k) + "] (" + std::to_string(at[k]) + ") >=" + std::to_string(c));
            std::memcpy(r.at() + (i * at.size() + k) * size, x.at() + (i * c + at0(at[k])) * size, size);
        }
    o.work.steps += static_cast<double>(r.count());
}
void oBinarizer(Pass& o) {
    const Tensor x  = floats(o.at(0)), y = o.make(0, Number::F32, x.shape);
    const float  at = static_cast<float>(o.number("threshold", 0.0));
    for (long long i = 0; i < x.count(); ++i) y.as<float>()[i] = x.as<float>()[i] > at ? 1.0f : 0.0f;
    o.work.steps += static_cast<double>(x.count());
}
void oImputer(Pass& o) {  // numbers that are missing get another one in their place
    const Tensor&             x      = o.at(0);
    const bool                whole  = x.kind == Number::I64;
    const std::vector<double> reals  = realsIn<double>(o, "imputed_value_floats");
    const Shape               wholes = o.wholes("imputed_value_int64s");
    const size_t              many   = whole ? wholes.size() : reals.size();
    if (x.axes() == 0 || many == 0) o.wrong("it has nothing to put in the place of what is missing");
    const size_t wide = at0(x.shape[x.axes() == 1 ? 0 : 1]);
    const Tensor f = whole ? x : floats(x), y = o.make(0, whole ? Number::I64 : Number::F32, x.shape);
    const float  gap = static_cast<float>(o.number("replaced_value_float", 0.0));
    const auto   none = o.whole("replaced_value_int64", 0);
    for (size_t i = 0; i < at0(x.count()); ++i) {
        const size_t k = many == wide ? i % wide : 0;
        if (whole) y.as<long long>()[i] = f.as<long long>()[i] == none ? wholes[k] : f.as<long long>()[i];
        else {
            const float v = f.as<float>()[i];
            y.as<float>()[i] = (std::isnan(v) && std::isnan(gap)) || std::equal_to<float>()(v, gap) ? static_cast<float>(reals[k]) : v;
        }
    }
    o.work.steps += static_cast<double>(x.count());
}
void oSideBySide(Pass& o) {  // FeatureVectorizer
    const Shape wide = o.wholes("inputdimensions");
    if (wide.size() != o.in.size()) o.wrong("Number of inputs (" + std::to_string(o.in.size()) + ") does not match number of inputdimensions values (" + std::to_string(wide.size()) + ").");
    long long all = 0, n = 0;
    for (long long k : wide) all += std::min(std::max(0LL, k), 1LL << 24);
    for (size_t k = 0; k < o.in.size(); ++k) {
        const long long rows = o.at(k).axes() > 1 ? o.at(k).shape[0] : 1;
        if (o.at(k).axes() == 0 || (k && rows != n)) o.wrong("its inputs have different numbers of samples");
        n = rows;
    }
    const Tensor y = o.make(0, Number::F32, {n, all});
    size_t       at = 0;
    for (size_t k = 0; k < o.in.size(); ++k) {
        const Tensor x = floats(o.at(k));
        const size_t own = n ? at0(x.count() / n) : 0, take = at0(std::min(std::max(0LL, wide[k]), 1LL << 24));
        for (size_t i = 0; i < at0(n); ++i) std::copy_n(x.as<float>() + i * own, std::min(own, take), y.as<float>() + i * at0(all) + at);
        at += take;
    }
    o.work.steps += static_cast<double>(y.count());
}
void oOneHot(Pass& o) {  // OneHotEncoder
    const bool   texts = o.portIn(0).words;
    const Shape  cats  = o.wholes(texts ? "cats_strings" : "cats_int64s");
    const Tensor x     = convert(o.at(0), Number::I64);
    if (cats.empty()) o.wrong("it has no categories of this kind");
    std::map<long long, size_t> at;
    for (size_t k = 0; k < cats.size(); ++k) at[cats[k]] = k;
    Shape s = x.shape;
    s.push_back(static_cast<long long>(cats.size()));
    const Tensor y = o.make(0, Number::F32, s);
    for (size_t i = 0; i < at0(x.count()); ++i) {
        const auto k = at.find(x.as<long long>()[i]);
        if (k != at.end()) y.as<float>()[i * cats.size() + k->second] = 1.0f;
        else if (o.whole("zeros", 1) == 0) o.wrong("Unknown Category and zeros = 0.");
    }
    o.work.steps += static_cast<double>(y.count());
}
void oOneForAnother(Pass& o) {  // LabelEncoder, CategoryMapper
    const Tensor        x     = convert(o.at(0), Number::F64);
    const bool          texts = o.portIn(0).words, to = o.portOut(0).words;
    std::vector<double> keys, values;
    const auto          add = [&o](std::vector<double>& all, std::initializer_list<const char*> names) {
        for (const char* const name : names) {
            if (!all.empty()) return;
            for (long long k : o.wholes(name)) all.push_back(static_cast<double>(k));
            if (all.empty()) all = realsIn<double>(o, name);
        }
    };
    Number   kind  = Number::I64;
    double other = to ? static_cast<double>(o.whole("default_string", 0)) : static_cast<double>(o.whole("default_int64", -1));
    if (o.n.op == "CategoryMapper") {
        add(keys, {texts ? "cats_strings" : "cats_int64s"}), add(values, {to ? "cats_strings" : "cats_int64s"});
    } else if (const Shape all = o.wholes("classes_strings"); !all.empty()) {  // (the first version: a text and its place)
        for (size_t k = 0; k < all.size(); ++k) keys.push_back(static_cast<double>(k)), values.push_back(static_cast<double>(all[k]));
        if (texts) keys.swap(values);
    } else {
        add(keys, {texts ? "keys_strings" : "keys_int64s", "keys_floats", "keys_tensor"}), add(values, {to ? "values_strings" : "values_int64s", "values_floats", "values_tensor"});
        const Attribute *const given = o.find("values_tensor"), *const rest = o.find("default_tensor");
        if (!to && o.wholes("values_int64s").empty()) kind = given && given->tensor ? given->tensor.kind : Number::F32;
        if (kind == Number::F32) other = o.number("default_float", 0.0);
        if (kind == Number::F64) other = 0.0;
        if (rest && rest->tensor && rest->tensor.count() > 0) other = convert(rest->tensor, Number::F64).as<double>()[0];
    }
    if (keys.size() != values.size() || keys.empty()) o.wrong("it has not as many keys as values");
    std::map<double, double> all;
    double                   gap = other;
    for (size_t k = 0; k < keys.size(); ++k)
        if (std::isnan(keys[k])) gap = values[k];
        else all.emplace(keys[k], values[k]);
    Tensor y(Number::F64, x.shape);
    for (long long i = 0; i < x.count(); ++i) {
        const double v = x.as<double>()[i];
        const auto   k = std::isnan(v) ? all.end() : all.find(v);
        y.as<double>()[i] = std::isnan(v) ? gap : k == all.end() ? other : k->second;
    }
    if (o.out.empty()) o.out.resize(1);
    o.out[0] = convert(y, kind);
    o.work.steps += 4.0 * static_cast<double>(x.count());
}

}  // namespace

std::shared_ptr<const Ready> readyFor(const Node& n) {
    if (n.domain != "ai.onnx.ml" || n.op.rfind("TreeEnsemble", 0) != 0 || !n.fn) return nullptr;
    const Graph none;
    const Pass  o{n, none, 0, {}, {}, {}};
    const auto  f     = std::make_shared<Forest>();
    const bool  sorts = n.op == "TreeEnsembleClassifier";
    const std::string prefix = sorts ? "class_" : "target_";
    const Shape tree = o.wholes("nodes_treeids"), id = o.wholes("nodes_nodeids"), feature = o.wholes("nodes_featureids"), yes = o.wholes("nodes_truenodeids"), no = o.wholes("nodes_falsenodeids"),
                gaps = o.wholes("nodes_missing_value_tracks_true"), wt = o.wholes((prefix + "treeids").c_str()), wn = o.wholes((prefix + "nodeids").c_str()), wi = o.wholes((prefix + "ids").c_str());
    std::vector<double>    value = realsIn<double>(o, "nodes_values"), weight = realsIn<double>(o, (prefix + "weights").c_str());
    const Attribute* const modes = o.find("nodes_modes");
    if (value.empty()) value = realsIn<double>(o, "nodes_values_as_tensor");
    if (weight.empty()) weight = realsIn<double>(o, (prefix + "weights_as_tensor").c_str());
    f->base = realsIn<double>(o, "base_values");
    if (f->base.empty()) f->base = realsIn<double>(o, "base_values_as_tensor");
    f->outs = sorts ? labelsOf(o).size() : at0(std::max(1LL, o.whole("n_targets", 1)));
    const size_t many = tree.size();
    const auto   bad  = [&o] { o.wrong("its trees are damaged"); };
    if (many == 0 || f->outs > 100000 || !modes || modes->words.size() != many || (!gaps.empty() && gaps.size() != many) || wn.size() != wt.size() || wi.size() != wt.size() || weight.size() != wt.size()) bad();
    for (const size_t size : {id.size(), feature.size(), yes.size(), no.size(), value.size()})
        if (size != many) bad();
    using Place = std::pair<long long, long long>;
    std::map<Place, size_t> places;
    for (size_t k = 0; k < many; ++k)
        if (!places.emplace(Place{tree[k], id[k]}, k).second) bad();
    const auto at = [&](long long t, long long i) {
        const auto k = places.find({t, i});
        if (k == places.end()) bad();
        return k->second;
    };
    static const std::map<std::string, Branches> kModes = {{"LEAF", bLeaf}, {"BRANCH_LEQ", bAtMost}, {"BRANCH_LT", bBelow}, {"BRANCH_GTE", bAtLeast}, {"BRANCH_GT", bAbove}, {"BRANCH_EQ", bEqual}, {"BRANCH_NEQ", bOther}};
    std::vector<char> below(many);  // it hangs below another one
    f->all.resize(many);
    for (size_t k = 0; k < many; ++k) {
        Forest::Branch& b   = f->all[k];
        const auto      how = kModes.find(modes->words[k]);
        if (how == kModes.end()) bad();
        b.how = how->second;
        if (b.how == bLeaf) continue;
        if (feature[k] < 0 || feature[k] > 100000000) bad();
        b.feature = at0(feature[k]), b.at = value[k], b.gaps = !gaps.empty() && gaps[k] != 0, b.yes = at(tree[k], yes[k]), b.no = at(tree[k], no[k]);
        f->features = std::max(f->features, b.feature + 1);
        for (size_t next : {b.yes, b.no})
            if (below[next]++) bad();  // (so nothing goes round in a circle that can be reached from a root)
    }
    for (size_t k = 0; k < many; ++k)
        if (!below[k]) f->roots.push_back(k);
    std::vector<std::vector<size_t>> of(many);
    for (size_t k = 0; k < wt.size(); ++k) {
        if (wi[k] < 0 || at0(wi[k]) >= f->outs) bad();
        of[at(wt[k], wn[k])].push_back(k), f->positive = f->positive && weight[k] >= 0.0;
    }
    for (size_t k = 0; k < many; ++k) {
        if (f->all[k].how != bLeaf) continue;
        f->all[k].first = f->leaves.size(), f->all[k].many = of[k].size();
        for (size_t w : of[k]) f->leaves.push_back({at0(wi[w]), weight[w]});
    }
    f->one = sorts && f->outs == 2 && std::all_of(wi.begin(), wi.end(), [&](long long k) { return k == wi[0]; });
    return f;
}

LayerFn learnedNamed(const std::string& name) {
    static const std::map<std::string, LayerFn> kAll = {{"LinearClassifier", oLinear}, {"LinearRegressor", oLinear}, {"TreeEnsembleClassifier", oTrees}, {"TreeEnsembleRegressor", oTrees}, {"SVMClassifier", oVectors},
                                                        {"SVMRegressor", oVectors}, {"Scaler", oScaler}, {"Normalizer", oNormalizer}, {"ArrayFeatureExtractor", oPickColumns}, {"Binarizer", oBinarizer}, {"Imputer", oImputer},
                                                        {"FeatureVectorizer", oSideBySide}, {"OneHotEncoder", oOneHot}, {"LabelEncoder", oOneForAnother}, {"CategoryMapper", oOneForAnother}};
    const auto k = kAll.find(name);
    return k == kAll.end() ? nullptr : k->second;
}

}  // namespace ckt
