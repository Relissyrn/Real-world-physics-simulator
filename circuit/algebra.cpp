// =============================================================================
//  circuit/algebra.cpp  -  matrices, Fourier transforms and random numbers for arrays
// =============================================================================
//  The module _arrays, on which numpy.linalg, numpy.fft, numpy.random and np.load (all
//  of them in books_numpy.cpp) stand. The random numbers are those of numpy: with the
//  same seed the same ones come, from RandomState as well as from default_rng.
// =============================================================================
#include "arrays.hpp"
#include "packed.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <numeric>
#include <type_traits>

namespace ckt {
namespace {

using Bits = std::uint64_t;
constexpr double kTiny = std::numeric_limits<double>::epsilon();

[[noreturn]] void wrong(const char* cls, std::string text) { throw Trouble{cls, std::move(text)}; }
[[noreturn]] void noSolution(const char* text) { wrong("numpy.linalg.LinAlgError", text); }
long long         wholeOf(Call& c, int i, const char* name) { return wholeIn(c.m, neededIn(c, i, name)); }

double other(double x) { return x; }  // (the conjugate, if it has one)
Pair   other(const Pair& x) { return std::conj(x); }
double realOf(double x) { return x; }
double realOf(const Pair& x) { return x.real(); }

// ---- Stacks of matrices -------------------------------------------------------------------------------------------------------------------
template <class T> struct Matrix {
    size_t         rows = 0, columns = 0;
    std::vector<T> v;
    Matrix(size_t r, size_t c) : rows(r), columns(c), v(r * c) {}
    T&       operator()(size_t r, size_t c) { return v[r * columns + c]; }
    const T& operator()(size_t r, size_t c) const { return v[r * columns + c]; }
};
template <class T> Matrix<T> across(const Matrix<T>& a) {  // its rows are the columns of the other
    Matrix<T> r(a.columns, a.rows);
    for (size_t i = 0; i < a.rows; ++i)
        for (size_t k = 0; k < a.columns; ++k) r(k, i) = other(a(i, k));
    return r;
}
// All the matrices that one array holds: its last two axes are theirs.
struct Stack {
    Value  held;
    Shape  front;            // the other axes
    size_t many = 1, rows = 0, columns = 0;
    bool   pairs = false;
    Number   real = Number::F64, kind = Number::F64;  // of the results: numbers with a point, and those like the elements
    template <class T> Matrix<T> at(size_t i) const {
        Matrix<T> r(rows, columns);
        if (!r.v.empty()) std::memcpy(static_cast<void*>(r.v.data()), arrayOf(held).at() + i * r.v.size() * sizeof(T), r.v.size() * sizeof(T));
        return r;
    }
    Value made(Machine& m, const Shape& own, bool reals = false) const {
        Shape s = front;
        s.insert(s.end(), own.begin(), own.end());
        return newArray(m, reals ? Number::F64 : pairs ? Number::C128 : Number::F64, s);
    }
    Value given(Machine& m, const Value& v, bool reals = false) const {  // in single precision, if the matrix was
        const Number k = reals ? real : kind;
        return arrayOf(v).kind == k ? v : recast(m, arrayOf(v), k);
    }
};
Stack stackIn(Call& c, int i, const char* name, bool square, bool row = false) {
    Value        v = arrayIn(c, i, name);
    Stack        s;
    if (row) {
        Shape t = arrayOf(v).shape;
        t.push_back(1), v = reshaped(c.m, v, t);
    }
    const Array& a = arrayOf(v);
    if (a.shape.size() < 2) noSolution((std::to_string(a.shape.size()) + "-dimensional array given. Array must be at least two-dimensional").c_str());
    s.rows = static_cast<size_t>(a.shape[a.shape.size() - 2]), s.columns = static_cast<size_t>(a.shape.back());
    if (square && s.rows != s.columns) noSolution("Last 2 dimensions of the array must be square");
    s.front.assign(a.shape.begin(), a.shape.end() - 2);
    for (long long k : s.front) s.many *= static_cast<size_t>(k);
    s.pairs = isPair(a.kind);
    const bool single = a.kind == Number::F32 || a.kind == Number::C64 || c.m.single();
    s.real = single ? Number::F32 : Number::F64, s.kind = !s.pairs ? s.real : single ? Number::C64 : Number::C128;
    const Number in = s.pairs ? Number::C128 : Number::F64;
    s.held = densely(c.m, v, &in);
    return s;
}
template <class T> void write(const Value& to, size_t i, const Matrix<T>& r) {
    if (!r.v.empty()) std::memcpy(arrayOf(to).at() + i * r.v.size() * sizeof(T), static_cast<const void*>(r.v.data()), r.v.size() * sizeof(T));
}
void write(const Value& to, size_t i, const std::vector<double>& r) {
    if (!r.empty()) std::memcpy(arrayOf(to).at() + i * r.size() * sizeof(double), r.data(), r.size() * sizeof(double));
}
void work(Machine& m, const Stack& s, double each) { m.reckon(static_cast<double>(s.many) * each * (s.pairs ? 4.0 : 1.0)); }
double cube(size_t n) { return static_cast<double>(n) * static_cast<double>(n) * static_cast<double>(n); }

// ---- Solving ------------------------------------------------------------------------------------------------------------------------------
// Into a lower and an upper triangle, the largest number of each column first; false: it has no inverse.
template <class T> bool factor(Matrix<T>& a, std::vector<size_t>& order, bool& odd) {
    const size_t n = a.rows;
    order.resize(n), std::iota(order.begin(), order.end(), size_t{0}), odd = false;
    bool whole = true;
    for (size_t k = 0; k < n; ++k) {
        size_t best = k;
        for (size_t i = k + 1; i < n; ++i)
            if (std::abs(a(i, k)) > std::abs(a(best, k))) best = i;
        if (a(best, k) == T(0.0)) {
            whole = false;
            continue;
        }
        if (best != k) {
            std::swap_ranges(&a.v[k * n], &a.v[k * n] + n, &a.v[best * n]), std::swap(order[k], order[best]), odd = !odd;
        }
        for (size_t i = k + 1; i < n; ++i) {
            const T by = a(i, k) /= a(k, k);
            if (by != T(0.0))
                for (size_t j = k + 1; j < n; ++j) a(i, j) -= by * a(k, j);
        }
    }
    return whole;
}
template <class T> Value solved(Machine& m, const Stack& a, const Stack& b) {
    const Value out = b.made(m, {static_cast<long long>(b.rows), static_cast<long long>(b.columns)});
    for (size_t i = 0; i < b.many; ++i) {
        Matrix<T>           lu = a.at<T>(a.many == 1 ? 0 : i);
        const Matrix<T>     y  = b.at<T>(i);
        Matrix<T>           x(b.rows, b.columns);
        std::vector<size_t> order;
        bool                odd;
        if (!factor(lu, order, odd)) noSolution("Singular matrix");
        const size_t n = lu.rows;
        for (size_t c = 0; c < x.columns; ++c) {
            for (size_t r = 0; r < n; ++r) {
                T sum = y(order[r], c);
                for (size_t k = 0; k < r; ++k) sum -= lu(r, k) * x(k, c);
                x(r, c) = sum;
            }
            for (size_t r = n; r-- > 0;) {
                T sum = x(r, c);
                for (size_t k = r + 1; k < n; ++k) sum -= lu(r, k) * x(k, c);
                x(r, c) = sum / lu(r, r);
            }
        }
        write(out, i, x);
    }
    return out;
}
Did fSolve(Call& c) {  // solve(a, b): b is one row of numbers, or the columns of a matrix
    const bool row = arrayOf(arrayIn(c, 1, "b")).shape.size() == 1;
    Stack      a   = stackIn(c, 0, "a", true), b = stackIn(c, 1, "b", false, row);
    if (a.rows != b.rows) wrong("ValueError", std::string(row ? "solve1" : "solve") + ": Input operand 1 has a mismatch in its core dimension 0, with gufunc signature " + (row ? "(m,m),(m)->(m)" : "(m,m),(m,n)->(m,n)") + " (size " + std::to_string(b.rows) + " is different from " + std::to_string(a.rows) + ")");
    if (a.many != b.many && a.many != 1) {
        if (b.many != 1) wrong("ValueError", "solve: both have several matrices, but not as many");
        Shape s = a.front;  // (one right side for all of them)
        s.push_back(static_cast<long long>(b.rows)), s.push_back(static_cast<long long>(b.columns));
        const Array& r = arrayOf(b.held);
        b.held = densely(c.m, lookAt(c.m, r, s, stepsFor(r, s), r.from)), b.front = a.front, b.many = a.many;
    }
    if (a.pairs != b.pairs) {  // both as complex numbers
        Stack& real = a.pairs ? b : a;
        real.held = recast(c.m, arrayOf(real.held), Number::C128), real.pairs = true;
    }
    b.kind = joined(a.kind, b.kind);
    work(c.m, b, cube(a.rows) * 0.7 / static_cast<double>(std::max<size_t>(1, a.many == 1 ? b.many : 1)) + 2.0 * static_cast<double>(a.rows) * static_cast<double>(a.rows) * static_cast<double>(b.columns));
    Value r = b.given(c.m, a.pairs ? solved<Pair>(c.m, a, b) : solved<double>(c.m, a, b));
    if (row) {
        Shape s = arrayOf(r).shape;
        s.pop_back(), r = reshaped(c.m, r, s);
    }
    return c.give(r);
}
template <class T> Value determined(Machine& m, const Stack& a) {  // the determinants: (their signs, the logarithms of their sizes, themselves)
    const Value signs = a.made(m, {}), sizes = a.made(m, {}, true), all = a.made(m, {});
    for (size_t i = 0; i < a.many; ++i) {
        Matrix<T>           lu = a.at<T>(i);
        std::vector<size_t> order;
        bool                odd;
        const bool          whole = factor(lu, order, odd);
        T                   sign  = odd ? T(-1.0) : T(1.0), product = sign;
        double              size  = 0.0;
        for (size_t k = 0; k < lu.rows && whole; ++k) product *= lu(k, k), sign *= lu(k, k) / std::abs(lu(k, k)), size += std::log(std::abs(lu(k, k)));
        if (!whole) sign = product = T(0.0), size = -std::numeric_limits<double>::infinity();
        std::memcpy(arrayOf(signs).at() + i * sizeof(T), static_cast<const void*>(&sign), sizeof(T)), std::memcpy(arrayOf(all).at() + i * sizeof(T), static_cast<const void*>(&product), sizeof(T));
        std::memcpy(arrayOf(sizes).at() + i * sizeof(double), &size, sizeof size);
    }
    return m.list({settled(m, a.given(m, signs)), settled(m, a.given(m, sizes, true)), settled(m, a.given(m, all))}, Sort::Tuple);
}
Did fDet(Call& c) {
    const Stack a = stackIn(c, 0, "a", true);
    work(c.m, a, cube(a.rows) * 0.7);
    return c.give(a.pairs ? determined<Pair>(c.m, a) : determined<double>(c.m, a));
}
template <class T> Value halved(Machine& m, const Stack& a) {  // l @ l.T is the matrix
    const Value out = a.made(m, {static_cast<long long>(a.rows), static_cast<long long>(a.rows)});
    for (size_t i = 0; i < a.many; ++i) {
        const Matrix<T> x = a.at<T>(i);
        Matrix<T>       l(a.rows, a.rows);
        for (size_t c = 0; c < a.rows; ++c)
            for (size_t r = c; r < a.rows; ++r) {
                T sum = x(r, c);
                for (size_t k = 0; k < c; ++k) sum -= l(r, k) * other(l(c, k));
                if (r == c && !(realOf(sum) > 0.0)) noSolution("Matrix is not positive definite");
                l(r, c) = r == c ? T(std::sqrt(realOf(sum))) : sum / l(c, c);
            }
        write(out, i, l);
    }
    return a.given(m, out);
}
Did fCholesky(Call& c) {
    const Stack a = stackIn(c, 0, "a", true);
    work(c.m, a, cube(a.rows) / 3.0);
    return c.give(a.pairs ? halved<Pair>(c.m, a) : halved<double>(c.m, a));
}

// ---- A matrix whose columns stand at right angles, times a triangle --------------------------------------------------------------------------
// Column by column a mirror takes all numbers below the diagonal away (Householder); the signs come out as LAPACK's do.
template <class T> void mirrored(Matrix<T>& r, Matrix<T>& q) {  // q: square
    const size_t rows = r.rows, n = std::min(r.rows, r.columns);
    std::vector<std::vector<T>> mirrors;
    std::vector<T>              tau(n, T(0.0));
    for (size_t k = 0; k < n; ++k) {
        std::vector<T> v(rows - k);
        double         rest = 0.0;
        for (size_t i = k + 1; i < rows; ++i) v[i - k] = r(i, k), rest += std::norm(r(i, k));
        const T first = r(k, k);
        if (rest > 0.0 || std::imag(Pair(first)) != 0.0) {
            const double size = std::sqrt(std::norm(first) + rest), to = realOf(first) >= 0.0 ? -size : size;
            tau[k] = (T(to) - first) / to;
            for (size_t i = 1; i < v.size(); ++i) v[i] /= first - T(to);
            v[0] = T(1.0);
            for (size_t c = k; c < r.columns; ++c) {
                T sum{};
                for (size_t i = k; i < rows; ++i) sum += other(v[i - k]) * r(i, c);
                sum *= other(tau[k]);
                for (size_t i = k; i < rows; ++i) r(i, c) -= v[i - k] * sum;
            }
            for (size_t i = k + 1; i < rows; ++i) r(i, k) = T(0.0);
        }
        mirrors.push_back(std::move(v));
    }
    for (size_t i = 0; i < rows; ++i) q(i, i) = T(1.0);
    for (size_t k = n; k-- > 0;) {
        if (tau[k] == T(0.0)) continue;
        for (size_t c = k; c < rows; ++c) {
            T sum{};
            for (size_t i = k; i < rows; ++i) sum += other(mirrors[k][i - k]) * q(i, c);
            sum *= tau[k];
            for (size_t i = k; i < rows; ++i) q(i, c) -= mirrors[k][i - k] * sum;
        }
    }
}
template <class T> Value rightAngled(Machine& m, const Stack& a, bool all) {
    const size_t n = all ? a.rows : std::min(a.rows, a.columns);
    const Value  qs = a.made(m, {static_cast<long long>(a.rows), static_cast<long long>(n)}), rs = a.made(m, {static_cast<long long>(n), static_cast<long long>(a.columns)});
    for (size_t i = 0; i < a.many; ++i) {
        Matrix<T> r = a.at<T>(i), q(a.rows, a.rows), qn(a.rows, n), rn(n, a.columns);
        mirrored(r, q);
        for (size_t p = 0; p < a.rows; ++p)
            for (size_t k = 0; k < n; ++k) qn(p, k) = q(p, k);
        for (size_t p = 0; p < n; ++p)
            for (size_t k = p; k < a.columns; ++k) rn(p, k) = r(p, k);
        write(qs, i, qn), write(rs, i, rn);
    }
    return m.list({a.given(m, qs), a.given(m, rs)}, Sort::Tuple);
}
Did fQr(Call& c) {  // qr(a, complete)
    const Stack a = stackIn(c, 0, "a", false);
    work(c.m, a, 4.0 * cube(std::max(a.rows, a.columns)));
    return c.give(a.pairs ? rightAngled<Pair>(c.m, a, c.yes(1, "complete", false)) : rightAngled<double>(c.m, a, c.yes(1, "complete", false)));
}

// ---- Eigenvalues ----------------------------------------------------------------------------------------------------------------------------
double signOf(double x) { return x < 0.0 ? -1.0 : 1.0; }
Pair   signOf(const Pair& x) { return x == Pair(0.0) ? Pair(1.0) : x / std::abs(x); }

// Of a symmetric matrix: turned in one plane after the other, until nothing is left beside the diagonal (Jacobi).
template <class T> void levelled(Matrix<T>& a, Matrix<T>& v, std::vector<double>& w) {
    const size_t n = a.rows;
    for (size_t i = 0; i < n; ++i) {
        v(i, i) = T(1.0), a(i, i) = T(realOf(a(i, i)));
        for (size_t k = i + 1; k < n; ++k) a(i, k) = other(a(k, i));  // (the lower half counts, as in numpy)
    }
    for (int sweep = 0; sweep < 60; ++sweep) {
        double off = 0.0, all = 0.0;
        for (size_t p = 0; p < n; ++p)
            for (size_t q = 0; q < n; ++q) (p == q ? all : off) += std::norm(a(p, q));
        if (off <= 1e-34 * all || off == 0.0) break;
        for (size_t p = 0; p < n; ++p)
            for (size_t q = p + 1; q < n; ++q) {
                const double size = std::abs(a(p, q));
                if (size == 0.0) continue;
                const T      way = signOf(a(p, q));
                const double theta = (realOf(a(q, q)) - realOf(a(p, p))) / (2.0 * size), t = signOf(theta) / (std::fabs(theta) + std::sqrt(theta * theta + 1.0));
                const double cs = 1.0 / std::sqrt(t * t + 1.0);
                const T      sn = way * (t * cs);
                for (size_t k = 0; k < n; ++k) {
                    const T x = a(k, p), y = a(k, q);
                    a(k, p) = cs * x - other(sn) * y, a(k, q) = sn * x + cs * y;
                }
                for (size_t k = 0; k < n; ++k) {
                    const T x = a(p, k), y = a(q, k);
                    a(p, k) = cs * x - sn * y, a(q, k) = other(sn) * x + cs * y;
                }
                for (size_t k = 0; k < n; ++k) {
                    const T x = v(k, p), y = v(k, q);
                    v(k, p) = cs * x - other(sn) * y, v(k, q) = sn * x + cs * y;
                }
                a(p, q) = a(q, p) = T(0.0);
            }
    }
    std::vector<size_t> order(n);
    std::iota(order.begin(), order.end(), size_t{0});
    std::sort(order.begin(), order.end(), [&](size_t x, size_t y) { return realOf(a(x, x)) < realOf(a(y, y)); });
    const Matrix<T> was = v;
    for (size_t k = 0; k < n; ++k) {
        w[k] = realOf(a(order[k], order[k]));
        for (size_t i = 0; i < n; ++i) v(i, k) = was(i, order[k]);
    }
}
template <class T> Value symmetric(Machine& m, const Stack& a) {
    const long long n = static_cast<long long>(a.rows);
    const Value     ws = a.made(m, {n}, true), vs = a.made(m, {n, n});
    for (size_t i = 0; i < a.many; ++i) {
        Matrix<T>           x = a.at<T>(i), v(a.rows, a.rows);
        std::vector<double> w(a.rows);
        for (const T& k : x.v)
            if (!std::isfinite(std::abs(k))) noSolution("Eigenvalues did not converge");
        levelled(x, v, w);
        write(ws, i, w), write(vs, i, v);
    }
    return m.list({a.given(m, ws, true), a.given(m, vs)}, Sort::Tuple);
}
Did fEigh(Call& c) {
    const Stack a = stackIn(c, 0, "a", true);
    work(c.m, a, 20.0 * cube(a.rows));
    return c.give(a.pairs ? symmetric<Pair>(c.m, a) : symmetric<double>(c.m, a));
}
// Of any matrix: it is made a triangle by many small turns (QR with shifts, in complex numbers), and its vectors are read off that.
void triangled(Matrix<Pair>& h, Matrix<Pair>& q) {
    const size_t n = h.rows;
    for (size_t i = 0; i < n; ++i) q(i, i) = 1.0;
    for (size_t k = 0; k + 2 < n; ++k) {  // first all but one number below the diagonal go
        std::vector<Pair> v(n - k - 1);
        double            rest = 0.0;
        for (size_t i = 0; i < v.size(); ++i) v[i] = h(i + k + 1, k), rest += std::norm(v[i]);
        if (rest - std::norm(v[0]) == 0.0) continue;
        v[0] += signOf(v[0]) * std::sqrt(rest);
        double size = 0.0;
        for (const Pair& x : v) size += std::norm(x);
        for (size_t c = 0; c < n; ++c) {
            Pair sum = 0.0;
            for (size_t i = 0; i < v.size(); ++i) sum += std::conj(v[i]) * h(i + k + 1, c);
            for (size_t i = 0; i < v.size(); ++i) h(i + k + 1, c) -= 2.0 / size * sum * v[i];
        }
        for (Matrix<Pair>* m : {&h, &q})
            for (size_t r = 0; r < n; ++r) {
                Pair sum = 0.0;
                for (size_t i = 0; i < v.size(); ++i) sum += (*m)(r, i + k + 1) * v[i];
                for (size_t i = 0; i < v.size(); ++i) (*m)(r, i + k + 1) -= 2.0 / size * sum * std::conj(v[i]);
            }
        for (size_t i = k + 2; i < n; ++i) h(i, k) = 0.0;
    }
    size_t end = n;
    for (int tries = 0; end > 1;) {
        size_t from = end - 1;
        for (; from > 0; --from) {
            const double near2 = std::abs(h(from, from)) + std::abs(h(from - 1, from - 1));
            if (std::abs(h(from, from - 1)) <= kTiny * (near2 > 0.0 ? near2 : 1.0)) {
                h(from, from - 1) = 0.0;
                break;
            }
        }
        if (from == end - 1) {
            --end, tries = 0;
            continue;
        }
        if (++tries > 300) noSolution("Eigenvalues did not converge");
        // The shift: that eigenvalue of the last four numbers which lies closer to the last one.
        const Pair a = h(end - 2, end - 2), b = h(end - 2, end - 1), c = h(end - 1, end - 2), d = h(end - 1, end - 1), half = (a - d) / 2.0, root = std::sqrt(half * half + b * c);
        const Pair below = std::abs(half + root) > std::abs(half - root) ? half + root : half - root;
        const Pair shift = tries % 11 == 10 ? d + std::abs(c) : below == Pair(0.0) ? d : d - b * c / below;
        std::vector<std::pair<double, Pair>> turns;
        for (size_t i = from; i < end; ++i) h(i, i) -= shift;
        for (size_t k = from; k + 1 < end; ++k) {
            const Pair   x = h(k, k), y = h(k + 1, k);
            const double size = std::sqrt(std::norm(x) + std::norm(y)), cs = size == 0.0 ? 1.0 : std::abs(x) / size;
            const Pair   sn = size == 0.0 ? Pair(0.0) : signOf(x) * std::conj(y) / size;
            for (size_t j = k; j < n; ++j) {
                const Pair p = h(k, j), r = h(k + 1, j);
                h(k, j) = cs * p + sn * r, h(k + 1, j) = -std::conj(sn) * p + cs * r;
            }
            turns.emplace_back(cs, sn);
        }
        for (size_t k = from; k + 1 < end; ++k) {
            const double cs = turns[k - from].first;
            const Pair   sn = turns[k - from].second;
            for (size_t i = 0; i < std::min(k + 2, end); ++i) {
                const Pair p = h(i, k), r = h(i, k + 1);
                h(i, k) = cs * p + std::conj(sn) * r, h(i, k + 1) = -sn * p + cs * r;
            }
            for (size_t i = 0; i < n; ++i) {
                const Pair p = q(i, k), r = q(i, k + 1);
                q(i, k) = cs * p + std::conj(sn) * r, q(i, k + 1) = -sn * p + cs * r;
            }
        }
        for (size_t i = from; i < end; ++i) h(i, i) += shift;
    }
}
Did fEig(Call& c) {  // (eigenvalues, vectors as columns)
    const Stack a = stackIn(c, 0, "a", true);
    const size_t n = a.rows;
    work(c.m, a, 25.0 * cube(n));
    Stack out = a;
    out.pairs = true, out.kind = a.real == Number::F32 ? Number::C64 : Number::C128;
    const Value ws = out.made(c.m, {static_cast<long long>(n)}), vs = out.made(c.m, {static_cast<long long>(n), static_cast<long long>(n)});
    bool        real = !a.pairs;
    for (size_t i = 0; i < a.many; ++i) {
        Matrix<Pair> t(n, n), q(n, n), v(n, n), w(1, n);
        if (a.pairs) t = a.at<Pair>(i);
        else {
            const Matrix<double> x = a.at<double>(i);
            std::copy(x.v.begin(), x.v.end(), t.v.begin());
        }
        double size = 0.0;
        for (const Pair& x : t.v) size = std::max(size, std::abs(x));
        if (!std::isfinite(size)) noSolution("Array must not contain infs or NaNs");
        triangled(t, q);
        for (size_t k = 0; k < n; ++k) {
            w(0, k) = t(k, k);
            if (!a.pairs && std::fabs(t(k, k).imag()) <= 1e-13 * size * static_cast<double>(n)) w(0, k) = t(k, k).real();
            real = real && w(0, k).imag() == 0.0;
            std::vector<Pair> x(n, 0.0);
            x[k] = 1.0;
            for (size_t r = k; r-- > 0;) {
                Pair sum = 0.0;
                for (size_t j = r + 1; j <= k; ++j) sum -= t(r, j) * x[j];
                Pair by = t(r, r) - t(k, k);
                if (std::abs(by) < kTiny * size) by = kTiny * size;
                x[r] = sum / by;
            }
            double length = 0.0;
            for (size_t r = 0; r < n; ++r) {
                Pair sum = 0.0;
                for (size_t j = 0; j <= k; ++j) sum += q(r, j) * x[j];
                v(r, k) = sum, length += std::norm(sum);
            }
            // (The way it points is free: here so that its largest number is a real one.)
            size_t most = 0;
            for (size_t r = 1; r < n; ++r)
                if (std::abs(v(r, k)) > std::abs(v(most, k)) * (1.0 + 1e-9)) most = r;
            const Pair by = std::conj(signOf(v(most, k))) / std::sqrt(length);
            for (size_t r = 0; r < n; ++r) {
                v(r, k) *= by;
                if (w(0, k).imag() == 0.0 && !a.pairs) v(r, k) = v(r, k).real();
            }
        }
        for (size_t k = 0; !a.pairs && k + 1 < n; ++k) {  // of a pair the one above the axis comes first
            if (w(0, k).imag() >= 0.0 || std::abs(w(0, k + 1) - std::conj(w(0, k))) > 1e-9 * size) continue;
            std::swap(w(0, k), w(0, k + 1));
            for (size_t r = 0; r < n; ++r) std::swap(v(r, k), v(r, k + 1));
            ++k;
        }
        write(ws, i, w), write(vs, i, v);
    }
    if (!real) return c.give(c.m.list({out.given(c.m, ws), out.given(c.m, vs)}, Sort::Tuple));
    return c.give(c.m.list({recast(c.m, arrayOf(ws), a.real), recast(c.m, arrayOf(vs), a.real)}, Sort::Tuple));
}
// u @ diag(s) @ vh is the matrix: its columns are turned against each other until all stand at right angles (Jacobi).
template <class T> void singular(const Matrix<T>& a, Matrix<T>& u, std::vector<double>& s, Matrix<T>& v) {  // at least as many rows as columns; u: square
    const size_t rows = a.rows, n = a.columns;
    Matrix<T>    x = a;
    for (size_t i = 0; i < n; ++i) v(i, i) = T(1.0);
    for (int sweep = 0; sweep < 60; ++sweep) {
        bool turned2 = false;
        for (size_t p = 0; p < n; ++p)
            for (size_t q = p + 1; q < n; ++q) {
                double pp = 0.0, qq = 0.0;
                T      pq{};
                for (size_t i = 0; i < rows; ++i) pp += std::norm(x(i, p)), qq += std::norm(x(i, q)), pq += other(x(i, p)) * x(i, q);
                const double size = std::abs(pq);
                if (size <= 1e-16 * std::sqrt(pp * qq) || size == 0.0) continue;
                turned2 = true;
                const double theta = (qq - pp) / (2.0 * size), t = signOf(theta) / (std::fabs(theta) + std::sqrt(theta * theta + 1.0)), cs = 1.0 / std::sqrt(t * t + 1.0);
                const T      sn = signOf(pq) * (t * cs);
                for (Matrix<T>* m : {&x, &v})
                    for (size_t i = 0; i < m->rows; ++i) {
                        const T y = (*m)(i, p), z = (*m)(i, q);
                        (*m)(i, p) = cs * y - other(sn) * z, (*m)(i, q) = sn * y + cs * z;
                    }
            }
        if (!turned2) break;
    }
    std::vector<double> size(n);
    for (size_t k = 0; k < n; ++k) {
        for (size_t i = 0; i < rows; ++i) size[k] += std::norm(x(i, k));
        size[k] = std::sqrt(size[k]);
    }
    std::vector<size_t> order(n);
    std::iota(order.begin(), order.end(), size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](size_t p, size_t q) { return size[p] > size[q]; });
    const Matrix<T> was = v;
    Matrix<T>       base(rows, n);
    for (size_t k = 0; k < n; ++k) {
        s[k] = size[order[k]];
        for (size_t i = 0; i < n; ++i) v(i, k) = was(i, order[k]);
        for (size_t i = 0; i < rows; ++i) base(i, k) = s[k] > kTiny * s[0] * static_cast<double>(rows) ? x(i, order[k]) / s[k] : T(0.0);
    }
    // What is missing of u: any directions that stand at right angles to all others.
    size_t have = 0;
    while (have < n && s[have] > kTiny * s[0] * static_cast<double>(rows)) ++have;
    for (size_t k = 0; k < rows; ++k)
        for (size_t i = 0; i < rows; ++i) u(i, k) = k < have ? base(i, k) : T(0.0);
    for (size_t k = have, unit = 0; k < rows; ++unit) {
        std::vector<T> e(rows, T(0.0));
        e[unit % rows] = T(1.0);
        for (int twice = 0; twice < 2; ++twice)
            for (size_t j = 0; j < k; ++j) {
                T sum{};
                for (size_t i = 0; i < rows; ++i) sum += other(u(i, j)) * e[i];
                for (size_t i = 0; i < rows; ++i) e[i] -= sum * u(i, j);
            }
        double length = 0.0;
        for (const T& y : e) length += std::norm(y);
        if (length < 1e-6 && unit < 4 * rows) continue;
        for (size_t i = 0; i < rows; ++i) u(i, k) = e[i] / std::sqrt(length);
        ++k;
    }
}
template <class T> Value singulars(Machine& m, const Stack& a, bool full) {
    const size_t    few = std::min(a.rows, a.columns);
    const long long rows = static_cast<long long>(a.rows), columns = static_cast<long long>(a.columns), n = static_cast<long long>(few);
    const Value     us = a.made(m, {rows, full ? rows : n}), ss = a.made(m, {n}, true), vs = a.made(m, {full ? columns : n, columns});
    for (size_t i = 0; i < a.many; ++i) {
        const Matrix<T>     x = a.at<T>(i), tall = a.rows >= a.columns ? x : across(x);
        Matrix<T>           u(tall.rows, tall.rows), v(tall.columns, tall.columns);
        std::vector<double> s(few);
        for (const T& k : x.v)
            if (!std::isfinite(std::abs(k))) noSolution("SVD did not converge");
        singular(tall, u, s, v);
        const Matrix<T> left = a.rows >= a.columns ? u : v, right = across(a.rows >= a.columns ? v : u);
        Matrix<T>       lu(a.rows, full ? a.rows : few), rv(full ? a.columns : few, a.columns);
        for (size_t r = 0; r < lu.rows; ++r)
            for (size_t k = 0; k < lu.columns; ++k) lu(r, k) = left(r, k);
        for (size_t r = 0; r < rv.rows; ++r)
            for (size_t k = 0; k < rv.columns; ++k) rv(r, k) = right(r, k);
        write(us, i, lu), write(ss, i, s), write(vs, i, rv);
    }
    return m.list({a.given(m, us), a.given(m, ss, true), a.given(m, vs)}, Sort::Tuple);
}
Did fSvd(Call& c) {  // svd(a, full)
    const Stack a = stackIn(c, 0, "a", false);
    work(c.m, a, 20.0 * static_cast<double>(a.rows) * static_cast<double>(a.columns) * static_cast<double>(std::min(a.rows, a.columns)));
    return c.give(a.pairs ? singulars<Pair>(c.m, a, c.yes(1, "full", true)) : singulars<double>(c.m, a, c.yes(1, "full", true)));
}

// ---- Fourier ----------------------------------------------------------------------------------------------------------------------------------
constexpr double kHalfTurn = 3.14159265358979323846;

void halvesTogether(std::vector<Pair>& x, const std::vector<Pair>& turns) {  // as many as a power of two; turns: exp(+-2 pi i k / n)
    const size_t n = x.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(x[i], x[j]);
    }
    for (size_t half = 1; half < n; half *= 2)
        for (size_t i = 0; i < n; i += 2 * half)
            for (size_t k = 0; k < half; ++k) {
                const Pair &w = turns[k * (n / (2 * half))], &b = x[i + k + half];
                const Pair  y(b.real() * w.real() - b.imag() * w.imag(), b.real() * w.imag() + b.imag() * w.real());
                x[i + k + half] = x[i + k] - y, x[i + k] += y;
            }
}
struct Fourier {
    size_t            n, wide = 1;
    std::vector<Pair> turns, chirp, other2, back;  // chirp: for any other number of them it is a convolution (Bluestein)
    static std::vector<Pair> round(size_t n, double way) {
        std::vector<Pair> r(n);
        for (size_t k = 0; k < n; ++k) r[k] = std::polar(1.0, way * 2.0 * kHalfTurn * static_cast<double>(k) / static_cast<double>(n));
        return r;
    }
    Fourier(size_t many, double way) : n(many) {
        while (wide < n) wide *= 2;
        if (wide == n) {
            turns = round(n, way);
            return;
        }
        wide = 1;
        while (wide < 2 * n - 1) wide *= 2;
        turns = round(wide, -1.0), back = round(wide, 1.0), chirp.resize(n), other2.assign(wide, 0.0);
        for (size_t k = 0; k < n; ++k) {
            const Bits square = static_cast<Bits>(k) * k % (2 * static_cast<Bits>(n));
            chirp[k] = std::polar(1.0, way * kHalfTurn * static_cast<double>(square) / static_cast<double>(n));
            other2[k] = std::conj(chirp[k]);
            if (k) other2[wide - k] = other2[k];
        }
        halvesTogether(other2, turns);
    }
    void operator()(std::vector<Pair>& x) const {
        if (chirp.empty()) return halvesTogether(x, turns);
        std::vector<Pair> y(wide, 0.0);
        for (size_t k = 0; k < n; ++k) y[k] = x[k] * chirp[k];
        halvesTogether(y, turns);
        for (size_t k = 0; k < wide; ++k) y[k] *= other2[k];
        halvesTogether(y, back);
        for (size_t k = 0; k < n; ++k) x[k] = y[k] * chirp[k] / static_cast<double>(wide);
    }
};
Did fFft(Call& c) {  // fft(a, n, axis, way, scale, half): way -1 there, 1 back; half: 1 only the first half of it is given, 2 only that is there
    Machine&     m = c.m;
    const Value  x = arrayIn(c, 0, "a");
    const Array& a = arrayOf(x);
    if (a.shape.empty()) wrong("ValueError", "tuple index out of range");
    const size_t    axis = axisIn(c.whole(2, "axis", -1), a.shape.size());
    const int       half = static_cast<int>(c.whole(5, "half", 0));
    const long long there = a.shape[axis], n = isGiven(c.get(1, "n")) ? wholeOf(c, 1, "n") : half == 2 ? 2 * (there - 1) : there;
    const double    way = c.num(3, "way", -1.0), scale = c.num(4, "scale", 1.0);
    if (n < 1) wrong("ValueError", "Invalid number of FFT data points (" + std::to_string(n) + ") specified.");
    const Number k = a.kind == Number::F32 || a.kind == Number::F16 || a.kind == Number::C64 || m.single() ? (half == 2 ? Number::F32 : Number::C64) : half == 2 ? Number::F64 : Number::C128;
    Shape      s = a.shape, rest = a.shape, from = a.steps, to;
    s[axis] = half == 1 ? n / 2 + 1 : n;
    const Value  out = newArray(m, k, s);
    const Array& r   = arrayOf(out);
    to = r.steps;
    rest.erase(rest.begin() + static_cast<std::ptrdiff_t>(axis)), from.erase(from.begin() + static_cast<std::ptrdiff_t>(axis)), to.erase(to.begin() + static_cast<std::ptrdiff_t>(axis));
    const Fourier     f(static_cast<size_t>(n), way);
    std::vector<Pair> v(static_cast<size_t>(n));
    m.reckon(static_cast<double>(r.count()) * 5.0 * std::log2(2.0 + static_cast<double>(n)));
    goOver<2>(rest, {from, to}, {a.at(), r.at()}, [&](const std::array<char*, 2>& at, const std::array<long long, 2>& step, size_t rows) {
        for (size_t i = 0; i < rows; ++i) {
            std::fill(v.begin(), v.end(), Pair(0.0));
            take(a.kind, at[0] + step[0] * static_cast<long long>(i), a.steps[axis], static_cast<size_t>(std::min(n, half == 2 ? std::min(there, n / 2 + 1) : there)), v.data());
            if (half == 2) {
                v[0] = v[0].real();
                if (n % 2 == 0) v[static_cast<size_t>(n / 2)] = v[static_cast<size_t>(n / 2)].real();
                for (size_t j = 1; j < v.size() - j; ++j) v[v.size() - j] = std::conj(v[j]);
            }
            f(v);
            if (scale != 1.0)
                for (Pair& y : v) y *= scale;
            put(k, at[1] + step[1] * static_cast<long long>(i), r.steps[axis], static_cast<size_t>(s[axis]), v.data());
        }
    });
    return c.give(out);
}

// ---- Random numbers ---------------------------------------------------------------------------------------------------------------------------
Bits timesWide(Bits a, Bits b, Bits& high) {  // both halves of a product
    const Bits al = a & 0xFFFFFFFFu, ah = a >> 32, bl = b & 0xFFFFFFFFu, bh = b >> 32;
    const Bits ll = al * bl, lh = al * bh, hl = ah * bl, mid = (ll >> 32) + (lh & 0xFFFFFFFFu) + (hl & 0xFFFFFFFFu);
    high = ah * bh + (lh >> 32) + (hl >> 32) + (mid >> 32);
    return mid << 32 | (ll & 0xFFFFFFFFu);
}
// The Mersenne Twister of np.random.seed() and RandomState.
struct Twister {
    std::uint32_t key[624], at, has;
    double        gauss;
    std::uint32_t next32() {
        if (at >= 624) {
            for (size_t i = 0; i < 624; ++i) {
                const std::uint32_t y = (key[i] & 0x80000000u) | (key[(i + 1) % 624] & 0x7FFFFFFFu);
                key[i] = key[(i + 397) % 624] ^ (y >> 1) ^ (y & 1u ? 0x9908B0DFu : 0u);
            }
            at = 0;
        }
        std::uint32_t y = key[at++];
        y ^= y >> 11, y ^= y << 7 & 0x9D2C5680u, y ^= y << 15 & 0xEFC60000u;
        return y ^ y >> 18;
    }
    Bits next64() {
        const Bits high = next32();
        return high << 32 | next32();
    }
    double next() {
        const double a = next32() >> 5, b = next32() >> 6;
        return (a * 67108864.0 + b) / 9007199254740992.0;
    }
    std::uint32_t below(std::uint32_t most) {  // 0 ... most, by cutting off bits
        std::uint32_t mask = most;
        for (int k = 1; k < 32; k *= 2) mask |= mask >> k;
        for (;;)
            if (const std::uint32_t x = next32() & mask; x <= most) return x;
    }
    std::uint32_t cut(std::uint32_t most) { return below(most); }
    Bits          wide(Bits most) {
        Bits mask = most;
        for (int k = 1; k < 64; k *= 2) mask |= mask >> k;
        for (;;)
            if (const Bits x = next64() & mask; x <= most) return x;
    }
    double normal() {
        if (has) return has = 0, gauss;
        double x, y, r;
        do x = 2.0 * next() - 1.0, y = 2.0 * next() - 1.0, r = x * x + y * y;
        while (r >= 1.0 || r == 0.0);
        const double f = std::sqrt(-2.0 * std::log(r) / r);
        return gauss = f * x, has = 1, f * y;
    }
    double waiting() { return -std::log(1.0 - next()); }
    static constexpr bool kNewer = false;
};
// The generator of np.random.default_rng(): PCG64.
struct Hills {  // for the normal distribution (Marsaglia and Tsang's ziggurat, with 256 layers)
    double wide[256], high[256];
    Bits   inside[256];
    static constexpr double kEnd = 3.6541528853610087963519472518, kArea = 0.0049286732339746518, kSteps = 4503599627370496.0;
    Hills() {
        double x1 = kEnd;
        wide[255] = x1 / kSteps, high[255] = std::exp(-0.5 * x1 * x1);
        inside[0] = static_cast<Bits>(x1 * high[255] / kArea * kSteps), wide[0] = kArea / high[255] / kSteps, high[0] = 1.0;
        for (size_t i = 254; i > 0; --i) {
            const double x = std::sqrt(-2.0 * std::log(kArea / x1 + high[i + 1]));
            inside[i + 1] = static_cast<Bits>(x / x1 * kSteps), wide[i] = x / kSteps, high[i] = std::exp(-0.5 * x * x), x1 = x;
        }
        inside[1] = 0;
    }
};
struct Slope {  // and for the exponential one
    double wide[256], high[256];
    Bits   inside[256];
    static constexpr double kEnd = 7.69711747013104972, kArea = 0.0039496598225815571993, kSteps = 9007199254740992.0;
    Slope() {
        double x = kEnd;
        wide[255] = x / kSteps, high[255] = std::exp(-x);
        inside[0] = static_cast<Bits>(x * high[255] / kArea * kSteps), wide[0] = kArea / high[255] / kSteps, high[0] = 1.0;
        for (size_t i = 254; i > 0; --i) {
            const double was = x;
            x = -std::log(kArea / x + high[i + 1]);
            inside[i + 1] = static_cast<Bits>(x / was * kSteps), wide[i] = x / kSteps, high[i] = std::exp(-x);
        }
        inside[1] = 0;
    }
};
struct Pcg {
    Bits          high, low, addHigh, addLow;
    std::uint32_t has, kept;
    void step() {
        constexpr Bits kHigh = 2549297995355413924ull, kLow = 4865540595714422341ull;
        Bits           up, l = timesWide(low, kLow, up);
        up += high * kLow + low * kHigh;
        l += addLow, high = up + addHigh + (l < addLow), low = l;
    }
    Bits next64() {
        step();
        const Bits     x = high ^ low;
        const unsigned by = static_cast<unsigned>(high >> 58);
        return x >> by | x << ((64 - by) & 63);
    }
    std::uint32_t next32() {
        if (has) return has = 0, kept;
        const Bits x = next64();
        return has = 1, kept = static_cast<std::uint32_t>(x >> 32), static_cast<std::uint32_t>(x);
    }
    double        next() { return static_cast<double>(next64() >> 11) * (1.0 / 9007199254740992.0); }
    std::uint32_t below(std::uint32_t most) {  // by a product (Lemire)
        if (most == 0xFFFFFFFFu) return next32();
        const std::uint32_t many = most + 1;
        Bits                x = static_cast<Bits>(next32()) * many;
        if (static_cast<std::uint32_t>(x) < many)
            for (const std::uint32_t least = (0xFFFFFFFFu - most) % many; static_cast<std::uint32_t>(x) < least;) x = static_cast<Bits>(next32()) * many;
        return static_cast<std::uint32_t>(x >> 32);
    }
    Bits wide(Bits most) {
        if (most == ~Bits{0}) return next64();
        const Bits many = most + 1;
        Bits       up, x = timesWide(next64(), many, up);
        if (x < many)
            for (const Bits least = (~Bits{0} - most) % many; x < least;) x = timesWide(next64(), many, up);
        return up;
    }
    std::uint32_t cut(std::uint32_t most) {  // by cutting off bits: so it shuffles
        std::uint32_t mask = most;
        for (int k = 1; k < 32; k *= 2) mask |= mask >> k;
        for (;;)
            if (const std::uint32_t x = next32() & mask; x <= most) return x;
    }
    double normal() {
        static const Hills h;
        for (;;) {
            Bits         r = next64();
            const size_t i = static_cast<size_t>(r & 0xFF);
            r >>= 8;
            const Bits   far2 = r >> 1 & 0x000FFFFFFFFFFFFFull;
            const double x = static_cast<double>(far2) * h.wide[i] * (r & 1 ? -1.0 : 1.0);
            if (far2 < h.inside[i]) return x;
            if (i == 0) {
                for (;;) {
                    const double p = -1.0 / Hills::kEnd * std::log1p(-next()), q = -std::log1p(-next());
                    if (q + q > p * p) return (far2 >> 8 & 1) ? -(Hills::kEnd + p) : Hills::kEnd + p;
                }
            }
            if ((h.high[i - 1] - h.high[i]) * next() + h.high[i] < std::exp(-0.5 * x * x)) return x;
        }
    }
    double waiting() {
        static const Slope h;
        for (;;) {
            Bits         r = next64() >> 3;
            const size_t i = static_cast<size_t>(r & 0xFF);
            r >>= 8;
            const double x = static_cast<double>(r) * h.wide[i];
            if (r < h.inside[i]) return x;
            if (i == 0) return Slope::kEnd - std::log1p(-next());
            if ((h.high[i - 1] - h.high[i]) * next() + h.high[i] < std::exp(-x)) return x;
        }
    }
    static constexpr bool kNewer = true;
};

Bytes& stateOf(Call& c) {
    const Value& v = neededIn(c, 0, "state");
    if (!v.is(Sort::Bytes)) wrong("TypeError", "the state of a random number generator is needed");
    return *static_cast<Bytes*>(v.o);
}
// f(generator): with that one whose state it is.
template <class F> void with(Bytes& state, F&& f) {
    const auto go = [&](auto like) {
        std::memcpy(static_cast<void*>(&like), &(*state.all)[state.from], sizeof like);
        f(like);
        std::memcpy(&(*state.all)[state.from], static_cast<const void*>(&like), sizeof like);
    };
    if (state.size() == sizeof(Twister)) go(Twister{});
    else if (state.size() == sizeof(Pcg)) go(Pcg{});
    else wrong("ValueError", "this is not the state of a random number generator");
}
Did fSeeded(Call& c) {  // seeded(newer, words): words of 32 bits
    std::vector<Value>         given;
    std::vector<std::uint32_t> words;
    if (!c.m.iterate(neededIn(c, 1, "words"), given)) return Did::Raise;
    for (const Value& v : given) words.push_back(static_cast<std::uint32_t>(wholeIn(c.m, v)));
    std::string state;
    if (!c.yes(0, "newer", false)) {
        Twister t{};
        const auto spread2 = [&](std::uint32_t seed) {
            for (std::uint32_t i = 0; i < 624; ++i) t.key[i] = seed, seed = 1812433253u * (seed ^ seed >> 30) + i + 1;
        };
        if (words.size() == 1) spread2(words[0]);
        else if (!words.empty()) {
            spread2(19650218u);
            size_t i = 1, j = 0;
            for (size_t k = std::max<size_t>(624, words.size()); k > 0; --k) {
                t.key[i] = (t.key[i] ^ (t.key[i - 1] ^ t.key[i - 1] >> 30) * 1664525u) + words[j] + static_cast<std::uint32_t>(j);
                if (++i >= 624) t.key[0] = t.key[623], i = 1;
                if (++j >= words.size()) j = 0;
            }
            for (size_t k = 623; k > 0; --k) {
                t.key[i] = (t.key[i] ^ (t.key[i - 1] ^ t.key[i - 1] >> 30) * 1566083941u) - static_cast<std::uint32_t>(i);
                if (++i >= 624) t.key[0] = t.key[623], i = 1;
            }
            t.key[0] = 0x80000000u;
        }
        t.at = 624;
        state.assign(reinterpret_cast<const char*>(&t), sizeof t);
        return c.give(c.m.data(std::move(state), Bytes::Array));
    }
    // numpy's SeedSequence: the words are stirred into a pool of four, and out of it come as many as are wanted.
    std::uint32_t pool[4], by = 0x43B0D7E5u;
    const auto    hashed = [&](std::uint32_t x) { return x ^= by, by *= 0x931E8875u, x *= by, x ^ x >> 16; };
    const auto    mixed  = [](std::uint32_t x, std::uint32_t y) { return x = 0xCA01F9DDu * x - 0x4973F715u * y, x ^ x >> 16; };
    for (size_t i = 0; i < 4; ++i) pool[i] = hashed(i < words.size() ? words[i] : 0u);
    for (size_t from = 0; from < 4; ++from)
        for (size_t to = 0; to < 4; ++to)
            if (from != to) pool[to] = mixed(pool[to], hashed(pool[from]));
    for (size_t from = 4; from < words.size(); ++from)
        for (std::uint32_t& to : pool) to = mixed(to, hashed(words[from]));
    Bits          out[4] = {};
    std::uint32_t out2   = 0x8B51F9DDu;
    for (size_t i = 0; i < 8; ++i) {
        std::uint32_t x = pool[i % 4] ^ out2;
        out2 *= 0x58F38DEDu, x *= out2, x ^= x >> 16;
        out[i / 2] |= static_cast<Bits>(x) << (i % 2 * 32);
    }
    Pcg p{};
    p.addHigh = out[2] << 1 | out[3] >> 63, p.addLow = out[3] << 1 | 1u;
    p.step();
    p.low += out[1], p.high += out[0] + (p.low < out[1]);
    p.step();
    state.assign(reinterpret_cast<const char*>(&p), sizeof p);
    return c.give(c.m.data(std::move(state), Bytes::Array));
}
template <class G> double fewWaiting(G& g, double mean) {  // how many events there are, if 'mean' are to be expected (Poisson)
    if (mean < 10.0) {
        const double least = std::exp(-mean);
        double       product = 1.0, n = 0.0;
        while ((product *= g.next()) > least) ++n;
        return n;
    }
    const double root = std::sqrt(mean), log = std::log(mean), b = 0.931 + 2.53 * root, a = -0.059 + 0.02483 * b, inverse = 1.1239 + 1.1328 / (b - 3.4), v = 0.9277 - 3.6224 / (b - 2.0);
    for (;;) {
        const double u = g.next() - 0.5, w = g.next(), us = 0.5 - std::fabs(u), k = std::floor((2.0 * a / us + b) * u + mean + 0.43);
        if (us >= 0.07 && w <= v) return k;
        if (k < 0.0 || (us < 0.013 && w > us)) continue;
        if (std::log(w) + std::log(inverse) - std::log(a / (us * us) + b) <= -mean + k * log - std::lgamma(k + 1.0)) return k;
    }
}
template <class G> double fewOf(G& g, double n, double p) {  // how many of n tries succeed, each with the probability p
    if (p > 0.5) return n - fewOf(g, n, 1.0 - p);
    if (n * p >= 30.0) {
        double r = 0.0;
        for (double k = 0.0; k < n; ++k) r += g.next() < p;
        return r;
    }
    const double least = std::exp(n * std::log1p(-p)), most = std::min(n, n * p + 10.0 * std::sqrt(n * p * (1.0 - p) + 1.0));
    double       x = 0.0, px = least, u = g.next();
    while (u > px)
        if (++x > most) x = 0.0, px = least, u = g.next();
        else u -= px, px = (n - x + 1.0) * p * px / (x * (1.0 - p));
    return x;
}
// Whole numbers of 1, 8 or 16 bits: several are taken out of the same 32 bits.
template <class G> struct Pieces {
    G&            g;
    unsigned      bits;
    std::uint32_t held = 0;
    unsigned      left = 0;
    std::uint32_t next() {
        if (left == 0) held = g.next32(), left = 32 / bits - 1;
        else held >>= bits, --left;
        return held & ((1u << bits) - 1);
    }
    std::uint32_t below(std::uint32_t most) {
        const std::uint32_t all = (1u << bits) - 1, many = most + 1;
        if (most == all) return next();
        if constexpr (G::kNewer) {
            std::uint32_t x = next() * many;
            if ((x & all) < many)
                for (const std::uint32_t least = (all - most) % many; (x & all) < least;) x = next() * many;
            return x >> bits;
        } else {
            std::uint32_t mask = most;
            for (int k = 1; k < 32; k *= 2) mask |= mask >> k;
            for (;;)
                if (const std::uint32_t x = next() & mask; x <= most) return x;
        }
    }
};
// draw(state, what, shape, a, b, bits): 0 evenly in 0 ... 1, 1 normal, 2 whole numbers from a to b (of so many bits), 3 waiting times, 4 how many of a (Poisson),
// 5 as 0 but of 32 bits, 6 how many of a tries succeed with the probability b
Did fDraw(Call& c) {
    Bytes&          state = stateOf(c);
    const long long what = wholeOf(c, 1, "what");
    const Value&    size = neededIn(c, 2, "shape");
    const Shape     s = size.isNone() ? Shape() : shapeIn(c.m, size);
    const Value     out = newArray(c.m, what == 2 || what == 4 || what == 6 ? Number::I64 : Number::F64, s);
    const size_t    n = static_cast<size_t>(arrayOf(out).count());
    const long long low = what == 2 ? wholeOf(c, 3, "a") : 0, high = what == 2 ? wholeOf(c, 4, "b") : 0;
    const double    mean = what == 4 || what == 6 ? c.num(3, "a", 1.0) : 0.0, chance = what == 6 ? c.num(4, "b", 0.5) : 0.0;
    const long long bits = c.whole(5, "bits", 64);
    if (what == 6 && !(mean >= 0.0 && mean < 1e8 && chance >= 0.0 && chance <= 1.0)) wrong("ValueError", mean < 0.0 ? "n < 0" : "p < 0, p > 1 or p is NaN");
    if (what == 2 && low > high) wrong("ValueError", "low >= high");
    if (what == 4 && !(mean >= 0.0 && mean < 1e15)) wrong("ValueError", "lam < 0 or lam is NaN");
    c.m.reckon(static_cast<double>(n) * 12.0);
    char* const at = arrayOf(out).at();
    with(state, [&](auto& g) {
        const Bits most = static_cast<Bits>(high) - static_cast<Bits>(low);
        Pieces<std::decay_t<decltype(g)>> few{g, bits == 1 || bits == 8 ? static_cast<unsigned>(bits) : 16u};
        for (size_t i = 0; i < n; ++i) {
            double    x = 0.0;
            long long w = 0;
            switch (what) {
                case 0: x = g.next(); break;
                case 1: x = g.normal(); break;
                case 3: x = g.waiting(); break;
                case 4: w = static_cast<long long>(fewWaiting(g, mean)); break;
                case 5: x = (g.next32() >> 8) * (1.0 / 16777216.0); break;
                case 6: w = static_cast<long long>(mean > 0.0 && chance > 0.0 ? fewOf(g, mean, chance) : 0.0); break;
                default: {
                    Bits y = 0;
                    if (most == 0) y = 0;
                    else if (bits < 32) y = few.below(static_cast<std::uint32_t>(most));
                    else y = most <= 0xFFFFFFFFu ? g.below(static_cast<std::uint32_t>(most)) : g.wide(most);
                    w = static_cast<long long>(static_cast<Bits>(low) + y);
                }
            }
            if (what == 2 || what == 4 || what == 6) std::memcpy(at + i * 8, &w, 8);
            else std::memcpy(at + i * 8, &x, 8);
        }
    });
    return c.give(settled(c.m, out));
}
Did fShuffled(Call& c) {  // shuffled(state, n, last, cut): the numbers 0 ... n - 1 in another order; last: only so many places at the end are drawn
    Bytes&          state = stateOf(c);
    const long long n = wholeOf(c, 1, "n"), last = c.whole(2, "last", n);
    if (n < 0 || n > 100000000) wrong("ValueError", "that many numbers cannot be put into another order");
    const Value       out = newArray(c.m, Number::I64, {n});
    std::vector<long long> v(static_cast<size_t>(n));
    std::iota(v.begin(), v.end(), 0ll);
    c.m.reckon(static_cast<double>(n) * 8.0);
    with(state, [&](auto& g) {
        const bool cut = c.yes(3, "cut", false);
        for (long long i = n - 1; i >= std::max(1ll, n - last); --i) std::swap(v[static_cast<size_t>(i)], v[cut ? g.cut(static_cast<std::uint32_t>(i)) : g.below(static_cast<std::uint32_t>(i))]);
    });
    if (n) std::memcpy(arrayOf(out).at(), v.data(), v.size() * sizeof(long long));
    return c.give(out);
}
Did fUnpacked(Call& c) {  // unpacked(bytes, from, most, ends): what 'deflate' has packed, as in a .zip; 'ends': and where that is over
    const Value& of = neededIn(c, 0, "bytes");
    if (!of.is(Sort::Bytes)) wrong("TypeError", "bytes are needed");
    std::string       out;
    const std::string in = static_cast<Bytes*>(of.o)->text();
    c.m.toil(in.size() * 16);
    size_t end = 0;
    if (!inflate(in, static_cast<size_t>(std::max(0ll, c.whole(1, "from", 0))), out, static_cast<size_t>(std::clamp(c.whole(2, "most", 1 << 28), 0ll, 1ll << 28)), &end)) wrong("ValueError", end >= in.size() ? "the packed data end too early" : "the packed data are damaged");
    c.m.hold(out.size(), out.size());
    const Value is = c.m.data(std::move(out), Bytes::Fixed);
    return c.give(c.yes(3, "ends", false) ? c.m.list({is, Value::of(static_cast<long long>(end))}, Sort::Tuple) : is);
}
Did fPacked(Call& c) {  // packed(bytes)
    const Value& of = neededIn(c, 0, "bytes");
    if (!of.is(Sort::Bytes)) wrong("TypeError", "bytes are needed");
    const std::string in = static_cast<Bytes*>(of.o)->text();
    c.m.toil(in.size() * 40);
    std::string out = deflated(in);
    c.m.hold(out.size(), out.size());
    return c.give(c.m.data(std::move(out), Bytes::Fixed));
}
Did fAdler(Call& c) {  // adler(bytes, before)
    const Value& of = neededIn(c, 0, "bytes");
    if (!of.is(Sort::Bytes)) wrong("TypeError", "bytes are needed");
    const std::string in = static_cast<Bytes*>(of.o)->text();
    c.m.toil(in.size() * 8);
    return c.give(Value::of(static_cast<long long>(adler(in, static_cast<std::uint32_t>(c.whole(1, "before", 1))))));
}

// How a file of np.save() names a kind of numbers: '<f4'.
constexpr std::pair<Number, const char*> kCodes[] = {{Number::Bool, "|b1"}, {Number::I8, "|i1"}, {Number::U8, "|u1"}, {Number::I16, "<i2"}, {Number::U16, "<u2"}, {Number::I32, "<i4"}, {Number::U32, "<u4"},
                                                   {Number::I64, "<i8"}, {Number::U64, "<u8"}, {Number::F16, "<f2"}, {Number::F32, "<f4"}, {Number::F64, "<f8"}, {Number::C64, "<c8"}, {Number::C128, "<c16"}};
Did fCode(Call& c) {
    const Value a = asArray(c.m, neededIn(c, 0, "a"));
    for (const auto& k : kCodes)
        if (k.first == arrayOf(a).kind) return c.give(c.m.str(k.second));
    return c.nothing();
}
// The numbers of such a file for ulab, which has fewer kinds: numbers(bytes, '<f8', 128)
Did fNumbers(Call& c) {
    const Value&      from = neededIn(c, 0, "a");
    const std::string code = c.m.show(neededIn(c, 1, "kind"));
    const long long   at   = wholeOf(c, 2, "at");
    for (const auto& k : kCodes) {
        if (code != k.second) continue;
        const Number is = k.first, to = is <= Number::U16 ? is : isPair(is) ? Number::C64 : isReal(is) ? Number::F32 : Number::Bool;
        if (isWhole(is) && is > Number::U16) break;
        if (!from.is(Sort::Bytes)) break;
        const std::string b = static_cast<const Bytes*>(from.o)->text();
        if (at < 0 || static_cast<size_t>(at) > b.size()) break;
        const size_t size = static_cast<size_t>(sizeOf(is)), n = (b.size() - static_cast<size_t>(at)) / size;
        const Value  r    = newArray(c.m, to, {static_cast<long long>(n)});
        char* const  out  = arrayOf(r).at();
        for (size_t i = 0; i < n; ++i) {
            const char* const p = b.data() + static_cast<size_t>(at) + i * size;
            Pair              x;
            take(is, p, 0, 1, &x), put(to, out + i * static_cast<size_t>(sizeOf(to)), 0, 1, &x);
        }
        return c.give(r);
    }
    return c.raise("TypeError", "wrong dtype");
}

void overBoth(std::vector<Pair>& x, size_t h, size_t w, double way) {  // along the rows, and then along the columns
    const Fourier     along(w, way), down(h, way);
    std::vector<Pair> line(w), column(h);
    for (size_t y = 0; y < h; ++y) {
        std::copy(x.begin() + static_cast<std::ptrdiff_t>(y * w), x.begin() + static_cast<std::ptrdiff_t>((y + 1) * w), line.begin());
        along(line);
        std::copy(line.begin(), line.end(), x.begin() + static_cast<std::ptrdiff_t>(y * w));
    }
    for (size_t i = 0; i < w; ++i) {
        for (size_t y = 0; y < h; ++y) column[y] = x[y * w + i];
        down(column);
        for (size_t y = 0; y < h; ++y) x[y * w + i] = column[y];
    }
}

}  // namespace

void productsAt(const std::vector<double>& a, int h, int w, const std::vector<double>& t, int th, int tw, std::vector<double>& out) {
    size_t H = 1, W = 1;
    while (H < static_cast<size_t>(h)) H *= 2;
    while (W < static_cast<size_t>(w)) W *= 2;
    std::vector<Pair> z(H * W, 0.0);  // both at once: one of them is the real part
    for (size_t y = 0; y < static_cast<size_t>(h); ++y)
        for (size_t x = 0; x < static_cast<size_t>(w); ++x) z[y * W + x].real(a[y * static_cast<size_t>(w) + x]);
    for (size_t y = 0; y < static_cast<size_t>(th); ++y)
        for (size_t x = 0; x < static_cast<size_t>(tw); ++x) z[y * W + x].imag(t[y * static_cast<size_t>(tw) + x]);
    overBoth(z, H, W, -1.0);
    std::vector<Pair> r(H * W);
    for (size_t y = 0; y < H; ++y)
        for (size_t x = 0; x < W; ++x) {
            const Pair p = z[y * W + x], q = std::conj(z[(H - y) % H * W + (W - x) % W]);
            r[y * W + x] = 0.5 * (p + q) * std::conj(Pair(0.0, -0.5) * (p - q));
        }
    overBoth(r, H, W, 1.0);
    out.clear();
    for (size_t y = 0; y + static_cast<size_t>(th) <= static_cast<size_t>(h); ++y)
        for (size_t x = 0; x + static_cast<size_t>(tw) <= static_cast<size_t>(w); ++x) out.push_back(r[y * W + x].real() / static_cast<double>(H * W));
}
const std::vector<Entry>& algebraEntries() {
    static const std::vector<Entry> kAll = {
        {"solve", fSolve, 0, 0}, {"det", fDet, 0, 0}, {"cholesky", fCholesky, 0, 0}, {"qr", fQr, 0, 0}, {"eigh", fEigh, 0, 0}, {"eig", fEig, 0, 0}, {"svd", fSvd, 0, 0},
        {"fft", fFft, 0, 0}, {"seeded", fSeeded, 0, 0}, {"draw", fDraw, 0, 0}, {"shuffled", fShuffled, 0, 0}, {"unpacked", fUnpacked, 0, 0}, {"packed", fPacked, 0, 0}, {"adler", fAdler, 0, 0}, {"slide", slideRows, 0, 0}, {"code", fCode, 0, 0}, {"numbers", fNumbers, 0, 0}};
    return kAll;
}

}  // namespace ckt
