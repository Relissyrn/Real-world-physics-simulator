// =============================================================================
//  circuit/matrix.hpp  -  solves the circuit's linear equations
// =============================================================================
//  Kirchhoff's laws give one equation for each net and each unknown current. Most
//  of the matrix is zero: a net only touches its neighbours. Lu keeps the entries
//  that are not, picks the order in which to eliminate the unknowns once (after
//  Markowitz: the pivot that fills in least, among those large enough to trust),
//  and writes down every multiplication that this order needs. The matrix is then
//  factored again and again, many thousands of times a second, by going down the list.
// =============================================================================
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

namespace ckt {

template <class T>
class Lu {
public:
    // The unknowns are 1 ... n; 0 is ground, whose row and column are left out: slot 0 takes what is written there.
    void clear(int n) {
        n_     = n;
        dense_ = false;
        row_.assign(1, 0);
        col_.assign(1, 0);
        there_.assign(static_cast<size_t>(n) + 1, {});
        planned_ = false;
    }
    int size() const { return n_; }
    int slots() const { return static_cast<int>(row_.size()); }
    int slotRow(int slot) const { return row_[slot]; }
    int slotCol(int slot) const { return col_[slot]; }

    // The place of an entry in the list of values.
    int slot(int row, int col) {
        if (row == 0 || col == 0) return 0;
        for (const Entry& e : there_[row])
            if (e.at == col) return e.slot;
        const int s = slots();
        there_[row].push_back({col, s});
        row_.push_back(row);
        col_.push_back(col);
        planned_ = false;
        return s;
    }

    // Eliminates; picks a new order first if there is none, or if the old one no longer suits the numbers. False if the
    // equations have no single solution: stuck() is then an unknown that they leave open.
    bool factor(const std::vector<T>& a) {
        if (planned_ && eliminate(a)) return true;
        return !dense_ && plan(a) && eliminate(a);
    }
    int  stuck() const { return stuck_; }
    bool dense() const { return dense_; }  // there are so many entries that it has given up
    void replan() { planned_ = false; }

    // x: the right-hand side by row, 1 ... n, on the way in, the unknowns on the way out.
    void solve(std::vector<T>& x) const {
        const int n = static_cast<int>(steps_.size());
        for (int k = 0; k < n; ++k) {
            const Step& s = steps_[k];
            const T     b = x[s.row];
            y_[k]         = b;
            if (b == T(0)) continue;
            for (int i = s.l0; i < s.l1; ++i) x[lRow_[i]] -= w_[lSlot_[i]] * b;
        }
        for (int k = n - 1; k >= 0; --k) {
            const Step& s = steps_[k];
            T           b = y_[k];
            for (int j = s.u0; j < s.u1; ++j) b -= w_[uSlot_[j]] * x[uCol_[j]];
            x[s.col] = b * inverse_[k];
        }
    }
    // The same for the matrix turned over (rows for columns): what one place in the circuit feels of all the others.
    void solveTurned(std::vector<T>& x) const {
        const int n = static_cast<int>(steps_.size());
        for (int k = 0; k < n; ++k) {
            const Step& s = steps_[k];
            const T     b = x[s.col] * inverse_[k];
            y_[k]         = b;
            if (b == T(0)) continue;
            for (int j = s.u0; j < s.u1; ++j) x[uCol_[j]] -= w_[uSlot_[j]] * b;
        }
        for (int k = n - 1; k >= 0; --k) {
            const Step& s = steps_[k];
            T           b = y_[k];
            for (int i = s.l0; i < s.l1; ++i) b -= w_[lSlot_[i]] * x[lRow_[i]];
            x[s.row] = b;
        }
    }

private:
    static constexpr size_t kMostProducts = size_t(1) << 25;  // (of ints: 128 MB. Three thousand resistors at random need a seventh of it)
    struct Entry {
        int at, slot;  // the column, in a list by rows; the row, in one by columns
    };
    struct Step {
        int    pivot, row, col;
        int    l0, l1, u0, u1;  // the entries below the pivot, and those to its right
        int    target;          // where the products go: a row of u1 - u0 slots for each entry below
        double least;           // the smallest pivot that still counts
    };

    bool eliminate(const std::vector<T>& a) {
        std::copy(a.begin(), a.end(), w_.begin());
        std::fill(w_.begin() + static_cast<int>(a.size()), w_.end(), T(0));
        T* const         w = w_.data();
        const int* const u = uSlot_.data();
        const int*       t = target_.data();
        for (size_t k = 0; k < steps_.size(); ++k) {
            const Step& s = steps_[k];
            const T     p = w[s.pivot];
            if (!(std::abs(p) > s.least)) return false;
            const T inv = T(1) / p;
            inverse_[k] = inv;
            for (int i = s.l0; i < s.l1; ++i) {
                T& l = w[lSlot_[i]];
                if (l == T(0)) {
                    t += s.u1 - s.u0;
                    continue;
                }
                l *= inv;
                const T m = l;
                for (int j = s.u0; j < s.u1; ++j) w[*t++] -= m * w[u[j]];
            }
        }
        return true;
    }

    // Picks the pivots with these numbers.
    bool plan(const std::vector<T>& a) {
        planned_ = false;
        std::vector<T>                  w(a.begin(), a.end());     // those that fill in are added at its end
        std::vector<std::vector<Entry>> rows(n_ + 1), cols(n_ + 1);  // the entries that are still there
        for (int s = 1; s < slots(); ++s) {
            rows[row_[s]].push_back({col_[s], s});
            cols[col_[s]].push_back({row_[s], s});
        }
        // A row in amps and a row in volts cannot be compared as they are: each by its own largest entry.
        std::vector<double> scale(n_ + 1, 0.0);
        for (int r = 1; r <= n_; ++r) {
            for (const Entry& e : rows[r]) scale[r] = std::max(scale[r], std::abs(w[e.slot]));
            if (!(scale[r] > 0.0)) {
                stuck_ = r;
                return false;
            }
            scale[r] = 1.0 / scale[r];
        }
        // Of a column's entries that are at least a hundredth of its largest, the one with the fewest others in its row and
        // column; of equals, the largest.
        struct Best {
            double cost = 0.0, size = 0.0;
            int    row = 0, slot = 0;  // 0: there is nothing left in this column
        };
        std::vector<Best> best(n_ + 1);
        auto better = [](const Best& p, const Best& q) { return p.cost < q.cost || (p.cost == q.cost && p.size > q.size); };
        auto look   = [&](int c) {
            double largest = 0.0;
            for (const Entry& e : cols[c]) largest = std::max(largest, std::abs(w[e.slot]) * scale[e.at]);
            best[c] = Best{1e300, 0.0, 0, 0};
            if (!(largest > 1e-20)) return;
            for (const Entry& e : cols[c]) {
                const Best b{(rows[e.at].size() - 1.0) * (cols[c].size() - 1.0), std::abs(w[e.slot]) * scale[e.at], e.at, e.slot};
                if (b.size >= 0.01 * largest && better(b, best[c])) best[c] = b;
            }
        };
        std::vector<int> left(n_), place(n_ + 1, 0), touched;  // the columns that are left; the slots of the row at hand, by column
        std::vector<char> marked(n_ + 1, 0);
        for (int c = 1; c <= n_; ++c) left[c - 1] = c, look(c);
        auto touch = [&](int c) {
            if (!marked[c]) marked[c] = 1, touched.push_back(c);
        };
        auto drop = [](std::vector<Entry>& from, int at) {
            from.erase(std::find_if(from.begin(), from.end(), [at](const Entry& e) { return e.at == at; }));
        };
        steps_.clear();
        lSlot_.clear();
        lRow_.clear();
        uSlot_.clear();
        uCol_.clear();
        target_.clear();
        for (int k = 0; k < n_; ++k) {
            Best p{1e300, 0.0, 0, 0};
            int  pc = 0, empty = 0;
            for (int c : left) {
                if (best[c].row == 0) empty = c;
                else if (better(best[c], p)) p = best[c], pc = c;
            }
            if (pc == 0) {
                stuck_ = empty;
                return false;
            }
            const int pr = p.row;
            Step      s{};
            s.pivot       = p.slot;
            s.row         = pr;
            s.col         = pc;
            s.l0          = static_cast<int>(lSlot_.size());
            s.u0          = static_cast<int>(uSlot_.size());
            const T pivot = w[s.pivot];
            s.least       = std::abs(pivot) * 1e-9;
            left.erase(std::lower_bound(left.begin(), left.end(), pc));
            for (const Entry& e : rows[pr]) {
                drop(cols[e.at], pr);
                if (e.at == pc) continue;
                uSlot_.push_back(e.slot);
                uCol_.push_back(e.at);
                touch(e.at);
            }
            s.u1 = static_cast<int>(uSlot_.size());
            if (target_.size() + cols[pc].size() * static_cast<size_t>(s.u1 - s.u0) > kMostProducts) {
                dense_ = true;
                stuck_ = 0;
                std::vector<int>().swap(target_);
                return false;
            }
            for (const Entry& e : cols[pc]) {
                const int r = e.at;
                lSlot_.push_back(e.slot);
                lRow_.push_back(r);
                drop(rows[r], pc);
                for (const Entry& q : rows[r]) place[q.at] = q.slot;
                const T l = w[e.slot] / pivot;
                for (int j = s.u0; j < s.u1; ++j) {
                    int& t = place[uCol_[j]];
                    if (t == 0) {  // fills in
                        t = static_cast<int>(w.size());
                        w.push_back(T(0));
                        rows[r].push_back({uCol_[j], t});
                        cols[uCol_[j]].push_back({r, t});
                    }
                    w[t] -= l * w[uSlot_[j]];
                    target_.push_back(t);
                }
                for (const Entry& q : rows[r]) place[q.at] = 0, touch(q.at);
            }
            s.l1 = static_cast<int>(lSlot_.size());
            cols[pc].clear();
            rows[pr].clear();
            steps_.push_back(s);
            // Only these can have another best entry now: something has changed in them, or in a row that they share.
            for (int c : touched) marked[c] = 0, look(c);
            touched.clear();
        }
        w_.assign(w.size(), T(0));
        inverse_.assign(n_, T(0));
        y_.assign(n_, T(0));
        planned_ = true;
        return true;
    }

    int                    n_ = 0, stuck_ = 0;
    bool                   planned_ = false, dense_ = false;
    std::vector<int>       row_, col_;  // of each slot
    std::vector<std::vector<Entry>> there_;  // the entries of each row
    std::vector<Step>      steps_;
    std::vector<int>       lSlot_, lRow_, uSlot_, uCol_, target_;
    std::vector<T>         w_, inverse_;
    mutable std::vector<T> y_;
};

}  // namespace ckt
