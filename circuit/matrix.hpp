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
        n_ = n;
        row_.assign(1, 0);
        col_.assign(1, 0);
        where_.assign((n + 1) * (n + 1), 0);
        planned_ = false;
    }
    int size() const { return n_; }
    int slots() const { return static_cast<int>(row_.size()); }
    int slotRow(int slot) const { return row_[slot]; }
    int slotCol(int slot) const { return col_[slot]; }

    // The place of an entry in the list of values.
    int slot(int row, int col) {
        if (row == 0 || col == 0) return 0;
        int& s = where_[row * (n_ + 1) + col];
        if (s == 0) {
            s = slots();
            row_.push_back(row);
            col_.push_back(col);
            planned_ = false;
        }
        return s;
    }

    // Eliminates; picks a new order first if there is none, or if the old one no longer suits the numbers. False if the
    // equations have no single solution: stuck() is then an unknown that they leave open.
    bool factor(const std::vector<T>& a) {
        if (planned_ && eliminate(a)) return true;
        return plan(a) && eliminate(a);
    }
    int  stuck() const { return stuck_; }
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
        auto             at = [this](std::vector<int>& m, int r, int c) -> int& { return m[r * (n_ + 1) + c]; };
        std::vector<int> slotOf = where_;                          // of each entry, those that fill in included
        std::vector<T>   w(a.begin(), a.end());
        std::vector<std::vector<int>> rows(n_ + 1), cols(n_ + 1);  // the entries that are still there
        for (int s = 1; s < slots(); ++s) {
            rows[row_[s]].push_back(col_[s]);
            cols[col_[s]].push_back(row_[s]);
        }
        // A row in amps and a row in volts cannot be compared as they are: each by its own largest entry.
        std::vector<double> scale(n_ + 1, 0.0);
        for (int r = 1; r <= n_; ++r) {
            for (int c : rows[r]) scale[r] = std::max(scale[r], std::abs(w[at(slotOf, r, c)]));
            if (!(scale[r] > 0.0)) {
                stuck_ = r;
                return false;
            }
            scale[r] = 1.0 / scale[r];
        }
        std::vector<char> done(n_ + 1, 0);  // columns
        steps_.clear();
        lSlot_.clear();
        lRow_.clear();
        uSlot_.clear();
        uCol_.clear();
        target_.clear();
        for (int k = 0; k < n_; ++k) {
            // Of the entries at least a hundredth of the largest in their column, the one with the fewest others in its
            // row and column; of equals, the largest.
            double bestCost = 1e300, bestSize = 0.0;
            int    pr = 0, pc = 0, empty = 0;
            for (int c = 1; c <= n_; ++c) {
                if (done[c]) continue;
                double largest = 0.0;
                for (int r : cols[c]) largest = std::max(largest, std::abs(w[at(slotOf, r, c)]) * scale[r]);
                if (!(largest > 1e-20)) {
                    empty = c;
                    continue;
                }
                for (int r : cols[c]) {
                    const double size = std::abs(w[at(slotOf, r, c)]) * scale[r];
                    if (size < 0.01 * largest) continue;
                    const double cost = (rows[r].size() - 1.0) * (cols[c].size() - 1.0);
                    if (cost < bestCost || (cost == bestCost && size > bestSize)) {
                        bestCost = cost;
                        bestSize = size;
                        pr       = r;
                        pc       = c;
                    }
                }
            }
            if (pr == 0) {
                stuck_ = empty;
                return false;
            }
            Step s{};
            s.pivot       = at(slotOf, pr, pc);
            s.row         = pr;
            s.col         = pc;
            s.l0          = static_cast<int>(lSlot_.size());
            s.u0          = static_cast<int>(uSlot_.size());
            const T pivot = w[s.pivot];
            s.least       = std::abs(pivot) * 1e-9;
            done[pc]      = 1;
            for (int c : rows[pr]) {
                cols[c].erase(std::find(cols[c].begin(), cols[c].end(), pr));
                if (c == pc) continue;
                uSlot_.push_back(at(slotOf, pr, c));
                uCol_.push_back(c);
            }
            s.u1 = static_cast<int>(uSlot_.size());
            for (int r : cols[pc]) {
                const int ls = at(slotOf, r, pc);
                lSlot_.push_back(ls);
                lRow_.push_back(r);
                rows[r].erase(std::find(rows[r].begin(), rows[r].end(), pc));
                const T l = w[ls] / pivot;
                for (int j = s.u0; j < s.u1; ++j) {
                    int& t = at(slotOf, r, uCol_[j]);
                    if (t == 0) {  // fills in
                        t = static_cast<int>(w.size());
                        w.push_back(T(0));
                        rows[r].push_back(uCol_[j]);
                        cols[uCol_[j]].push_back(r);
                    }
                    w[t] -= l * w[uSlot_[j]];
                    target_.push_back(t);
                }
            }
            s.l1 = static_cast<int>(lSlot_.size());
            cols[pc].clear();
            rows[pr].clear();
            steps_.push_back(s);
        }
        w_.assign(w.size(), T(0));
        inverse_.assign(n_, T(0));
        y_.assign(n_, T(0));
        planned_ = true;
        return true;
    }

    int                    n_ = 0, stuck_ = 0;
    bool                   planned_ = false;
    std::vector<int>       row_, col_;  // of each slot
    std::vector<int>       where_;      // the slot of each entry
    std::vector<Step>      steps_;
    std::vector<int>       lSlot_, lRow_, uSlot_, uCol_, target_;
    std::vector<T>         w_, inverse_;
    mutable std::vector<T> y_;
};

}  // namespace ckt
