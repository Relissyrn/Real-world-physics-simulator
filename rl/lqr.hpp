// =============================================================================
//  rl/lqr.hpp  -  an LQR controller that balances the pendulum near the top
// =============================================================================
//  For the "handover": a trained network swings the pendulum up, and near the
//  top a linear-quadratic regulator (LQR) takes over the motors. It is designed
//  from the task's own physics and timing:
//
//  1. One control step (the torques held for control_dt, RK4 steps as in the
//     environment) is linearised around upright at rest, by central differences:
//         x' = A x + B u,   x = (e1, e2, w1, w2),   e = angle of an arm from upright,
//                           u = action, one value per motor as the policy's
//  2. The discrete Riccati equation is solved by iteration. It gives the
//     cost-to-go V(x) = x'Px and the gain K = (R + B'PB)^-1 B'PA; the action is
//     u = -Kx, clipped to [-1, 1]. Weights per control step: Q = diag(10, 10, 1, 1)
//     on x, R = 1 per (N m)^2 of motor torque.
//  3. Where the clipped controller works is measured in the full nonlinear
//     physics: the region V(x) <= c, with c the largest value (by bisection) for
//     which all of 128 states on the boundary V = c come to rest upright within
//     3 s while V stays at most 50c (on the way to a catch V often rises above c,
//     up to about 40c). In tests 99.7 % of the states inside the region are caught.
//  4. When it takes over, by EnvConfig::lqr_lookahead:
//     - Look-ahead (the default, 3 s): wherever a simulation of the controller
//       from the current state, that long, catches the pendulum: its cost falls
//       below c/1000 before an arm falls more than 90 deg from upright or the
//       cut-out trips. It keeps the motors while the cost stays at most the
//       highest the simulation predicted on the way (in training the pendulum
//       follows the prediction exactly). Beyond that it looks ahead again, and
//       hands the pendulum back to the network if it can no longer catch it.
//     - Region (0): inside the region V <= c. It keeps the motors while V <= 50c,
//       and beyond that hands the pendulum back to the network.
// =============================================================================
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <mutex>
#include <string>

#include "config.hpp"
#include "nn.hpp"
#include "task.hpp"

namespace rl {

class Balancer {
public:
    using Vec4 = std::array<double, 4>;
    using Mat4 = std::array<Vec4, 4>;

    // The controller for a task (pendulum, motors, timing). Designing one takes a fraction of a
    // second, so each design is made once and shared.
    static std::shared_ptr<const Balancer> for_task(const EnvConfig& c) {
        static std::mutex                                             mutex;
        static std::map<std::string, std::shared_ptr<const Balancer>> cache;
        const std::string                                             key = design_key(c);
        std::lock_guard<std::mutex>                                   lock(mutex);
        const auto                                                    found = cache.find(key);
        if (found != cache.end()) return found->second;
        auto made = std::make_shared<const Balancer>(c);
        cache.emplace(key, made);
        return made;
    }

    explicit Balancer(const EnvConfig& c) : cfg_(c), m_(c.act_dim()), model_(c.params()) {
        substeps_        = std::max(1, static_cast<int>(std::lround(c.control_dt / c.physics_dt)));
        h_               = c.control_dt / substeps_;
        lookahead_steps_ = c.lqr_lookahead > 0.0 ? std::max(1, static_cast<int>(std::lround(c.lqr_lookahead / c.control_dt))) : 0;
        design();
    }

    bool   ok() const { return ok_; }  // false if no stabilising design was found
    int    act_dim() const { return m_; }
    double threshold() const { return c_; }  // the measured region is cost() <= threshold()
    double lookahead_seconds() const { return lookahead_steps_ * cfg_.control_dt; }  // 0: the region rule
    int    riccati_iterations() const { return iterations_; }

    // Cost-to-go of the linearised system: V(x) = x'Px.
    double cost(const dp::State& s) const { return quad(P_, deviation(s)); }

    // The controller's action: u = -Kx, clipped to [-1, 1].
    void act(const dp::State& s, double* clipped) const {
        const Vec4 x = deviation(s);
        for (int i = 0; i < m_; ++i) {
            double u = 0.0;
            for (int j = 0; j < 4; ++j) u -= K_[i][j] * x[j];
            clipped[i] = std::isfinite(u) ? std::clamp(u, -1.0, 1.0) : 0.0;
        }
    }

    // Whether the controller alone, from s, catches the pendulum within the look-ahead time (none with
    // the region rule): its cost falls below c/1000 before an arm falls more than 90 deg from upright
    // or the cut-out trips. peak: the highest cost on the way.
    bool catches(const dp::State& s, double* peak = nullptr) const { return catches_within(s, lookahead_steps_, peak); }

    // Decides, before each control step, whether the LQR drives the motors (rules: see the top of
    // this file). hold carries the decision from step to step, starting at 0: 0 while the network
    // drives, otherwise the cost up to which the LQR keeps the motors without looking again.
    static constexpr double kHold = 50.0;  // the region rule keeps the motors while cost <= kHold c
    bool in_control(const dp::State& s, double& hold) const {
        bool   take  = false;
        double limit = 0.0;
        if (ok_) {
            const double v = cost(s);
            if (hold > 0.0 && v <= hold) return true;
            if (lookahead_steps_ > 0) {
                take  = catches(s, &limit);
                limit = std::max(limit, 1e-3 * c_);
            } else {
                take  = v <= c_;
                limit = kHold * c_;
            }
        }
        hold = take ? limit : 0.0;
        return take;
    }

    // How far from upright the controller takes over with the pendulum at rest, by the rule in use:
    // the nearest and the farthest over all directions of tilt, in radians, at most 90 deg. Measured
    // on first use (for the look-ahead that takes a fraction of a second).
    void reach_at_rest(double& nearest, double& farthest) const {
        std::call_once(reach_once_, [this] { measure_reach(); });
        nearest  = reach_near_;
        farthest = reach_far_;
    }

    // The rule in use, in words, for messages.
    std::string describe() const {
        if (!ok_) return "no LQR controller could be designed for this pendulum: the network acts alone";
        char text[200];
        if (lookahead_steps_ > 0)
            std::snprintf(text, sizeof text, "an LQR controller takes over where a %.3g s look-ahead shows it catching the pendulum", lookahead_seconds());
        else
            std::snprintf(text, sizeof text, "an LQR controller takes over inside its measured region near the top");
        std::string out = text;
        double      nearest, farthest;
        reach_at_rest(nearest, farthest);
        std::snprintf(text, sizeof text, " (at rest: within %.1f to %.1f deg of upright)", nearest * 180.0 / dp::kPi, farthest * 180.0 / dp::kPi);
        return out + text;
    }

    // The design, for tests and messages.
    const Mat4&                    A() const { return A_; }
    const std::array<Vec4, kMaxAct>& B_columns() const { return Bc_; }  // column i: the effect of motor action i
    const Mat4&                    P() const { return P_; }
    const std::array<Vec4, kMaxAct>& K() const { return K_; }
    const Vec4&                    Q() const { return Q_; }
    const std::array<double, kMaxAct>& R() const { return R_; }

private:
    EnvConfig                   cfg_;
    int                         m_          = 1;
    dp::Model                   model_;  // the pendulum and its motors, as the environment simulates them
    int                         substeps_   = 1;
    double                      h_          = 0.002;
    int                         lookahead_steps_ = 0;  // control steps; 0: the region rule
    bool                        ok_         = false;
    int                         iterations_ = 0;
    double                      c_          = 0.0;
    mutable std::once_flag      reach_once_;
    mutable double              reach_near_ = 0.0, reach_far_ = 0.0;
    Mat4                        A_{}, P_{}, L_{};  // L: Cholesky factor of P
    std::array<Vec4, kMaxAct>   Bc_{}, K_{};
    Vec4                        Q_{{10.0, 10.0, 1.0, 1.0}};
    std::array<double, kMaxAct> R_{};

    // One control step, as the environment takes it: the action u held for control_dt.
    void control_step(dp::Model& model, dp::State& s, const double* u) const {
        model.setDrive(drive_for(cfg_, u));
        for (int k = 0; k < substeps_; ++k) dp::step(model, s, h_, dp::Integrator::RK4);
    }

    // The controller alone from start, for at most `steps` control steps (see catches()).
    bool catches_within(const dp::State& start, int steps, double* peak) const {
        dp::Model model  = model_;  // a copy of its own: environments run in parallel
        dp::State s      = start;
        double    top    = 0.0;
        bool      caught = false;
        for (int k = 0; ok_; ++k) {
            if (!dp::isFinite(s) || std::fabs(s.w1) > cfg_.max_speed || std::fabs(s.w2) > cfg_.max_speed ||
                std::fabs(from_upright(s.th1)) > 0.5 * dp::kPi || std::fabs(from_upright(s.th2)) > 0.5 * dp::kPi)
                break;
            const double v = cost(s);
            top            = std::max(top, v);
            if (v <= 1e-3 * c_) {
                caught = true;
                break;
            }
            if (k >= steps) break;
            double u[kMaxAct] = {0.0, 0.0};
            act(s, u);
            control_step(model, s, u);
        }
        if (peak) *peak = top;
        return caught;
    }

    static Vec4      deviation(const dp::State& s) { return {from_upright(s.th1), from_upright(s.th2), s.w1, s.w2}; }
    static dp::State from_deviation(const Vec4& x) {
        dp::State s;
        s.th1 = dp::kPi + x[0];
        s.th2 = dp::kPi + x[1];
        s.w1  = x[2];
        s.w2  = x[3];
        return s;
    }
    static double quad(const Mat4& M, const Vec4& x) {
        double v = 0.0;
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j) v += x[i] * M[i][j] * x[j];
        return v;
    }
    static std::string design_key(const EnvConfig& c) {
        char key[440];
        std::snprintf(key, sizeof key, "%.17g %.17g %.17g %.17g %.17g %.17g %.17g %.17g %.17g %d %.17g %.17g %.17g %.17g %.17g %.17g",
                      c.length1, c.length2, c.ball1, c.ball2, c.rod1, c.rod2, c.gravity, c.friction, c.air_density,
                      static_cast<int>(c.actuation), c.torque1, c.torque2, c.control_dt, c.physics_dt, c.max_speed,
                      c.lqr_lookahead);
        return key;
    }

    void design() {
        dp::Model model = model_;

        // 1. Linearisation by central differences.
        const double eps = 1e-6;
        for (int j = 0; j < 4 + m_; ++j) {
            Vec4   xp{}, xm{};
            double up[kMaxAct] = {0.0, 0.0}, um[kMaxAct] = {0.0, 0.0};
            if (j < 4) {
                xp[j] = eps;
                xm[j] = -eps;
            } else {
                up[j - 4] = eps;
                um[j - 4] = -eps;
            }
            dp::State sp = from_deviation(xp), sm = from_deviation(xm);
            control_step(model, sp, up);
            control_step(model, sm, um);
            const Vec4 fp = deviation(sp), fm = deviation(sm);
            for (int i = 0; i < 4; ++i) {
                const double d = (fp[i] - fm[i]) / (2.0 * eps);
                if (j < 4) A_[i][j] = d;
                else Bc_[j - 4][i] = d;
            }
        }
        for (int i = 0; i < m_; ++i) {
            const double limit = cfg_.actuation == Actuation::Elbow ? cfg_.torque2 : i == 0 ? cfg_.torque1 : cfg_.torque2;
            R_[i] = std::max(limit * limit, 1e-9);  // 1 per (N m)^2, with u = torque / limit
        }

        // 2. The discrete Riccati equation, by iteration from P = Q.
        for (int i = 0; i < 4; ++i) P_[i][i] = Q_[i];
        bool converged = false;
        while (!converged && iterations_ < 200000) {
            ++iterations_;
            const Mat4 next = riccati_step(P_);
            double     change = 0.0, size = 0.0;
            bool       finite = true;
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j) {
                    change = std::max(change, std::fabs(next[i][j] - P_[i][j]));
                    size   = std::max(size, std::fabs(next[i][j]));
                    finite = finite && std::isfinite(next[i][j]);
                }
            if (!finite) return;
            P_        = next;
            converged = change <= 1e-12 * size;
        }
        if (!converged || !cholesky()) return;
        gain(P_, K_);

        // 3. The region where the clipped controller catches the pendulum.
        auto caught = [&](const Vec4& x, double c) {
            dp::State s     = from_deviation(x);
            const int steps = static_cast<int>(std::lround(3.0 / cfg_.control_dt));
            for (int k = 0; k < steps; ++k) {
                double u[kMaxAct] = {0.0, 0.0};
                act(s, u);
                control_step(model, s, u);
                if (!dp::isFinite(s) || std::fabs(s.w1) > cfg_.max_speed || std::fabs(s.w2) > cfg_.max_speed) return false;
                if (cost(s) > kHold * c) return false;  // it would hand the pendulum back
            }
            return cost(s) <= 1e-3 * c;
        };
        auto all_caught = [&](double c) {
            Rng rng(0x1A0Bu);  // the same 128 directions for every c
            for (int n = 0; n < 128; ++n) {
                Vec4   z{};
                double norm = 0.0;
                for (double& v : z) {
                    v = rng.normal();
                    norm += v * v;
                }
                // x = sqrt(c) L'^-1 z / |z| lies on V(x) = c
                Vec4 x{};
                for (int i = 3; i >= 0; --i) {
                    double v = z[i] / std::sqrt(norm);
                    for (int k = i + 1; k < 4; ++k) v -= L_[k][i] * x[k];
                    x[i] = v / L_[i][i];
                }
                for (double& v : x) v *= std::sqrt(c);
                if (!caught(x, c)) return false;
            }
            return true;
        };
        double lo = 1e-6, hi = 1e3;
        if (!all_caught(lo)) return;  // it cannot even hold the pendulum: no handover
        if (all_caught(hi)) {
            lo = hi;
        } else {
            for (int it = 0; it < 12; ++it) {  // c to within 0.5 %
                const double mid = std::sqrt(lo * hi);
                (all_caught(mid) ? lo : hi) = mid;
            }
        }
        c_  = lo;
        ok_ = true;
    }

    // See reach_at_rest(). The region: the ellipse of P's angle block. The look-ahead: the first miss
    // along 32 directions of tilt (a tilt and its mirror image behave alike), to within 0.01 deg.
    void measure_reach() const {
        if (!ok_) return;
        const double a = P_[0][0], b = P_[0][1], d = P_[1][1];
        const double mid = 0.5 * (a + d), half = std::sqrt(0.25 * (a - d) * (a - d) + b * b);
        const double cap = 0.5 * dp::kPi;
        reach_near_      = std::min(std::sqrt(c_ / (mid + half)), cap);
        reach_far_       = mid - half > 0.0 ? std::min(std::sqrt(c_ / (mid - half)), cap) : cap;
        if (lookahead_steps_ == 0) return;
        reach_near_ = cap;
        reach_far_  = 0.0;
        for (int k = 0; k < 32; ++k) {
            const double phi  = dp::kPi * k / 32.0;
            auto         at   = [&](double r) { return catches(from_deviation({r * std::cos(phi), r * std::sin(phi), 0.0, 0.0})); };
            const double step = 0.5 * dp::kPi / 180.0;
            int          n    = 1;  // 180 steps of 0.5 deg reach the cap
            while (n <= 180 && at(n * step)) ++n;
            double reach = (n - 1) * step;
            if (n <= 180) {  // a miss before the cap: narrow it down
                double miss = n * step;
                for (int it = 0; it < 6; ++it) {
                    const double r = 0.5 * (reach + miss);
                    (at(r) ? reach : miss) = r;
                }
            }
            reach_near_ = std::min(reach_near_, reach);
            reach_far_  = std::max(reach_far_, reach);
        }
    }

    // K = (R + B'PB)^-1 B'PA for a given P (m = 1 or 2 motors).
    void gain(const Mat4& P, std::array<Vec4, kMaxAct>& K) const {
        double S[kMaxAct][kMaxAct] = {}, T[kMaxAct][4] = {};
        for (int a = 0; a < m_; ++a) {
            Vec4 PB{};  // P times column a of B
            for (int i = 0; i < 4; ++i)
                for (int k = 0; k < 4; ++k) PB[i] += P[i][k] * Bc_[a][k];
            for (int b = 0; b < m_; ++b) {
                S[a][b] = a == b ? R_[a] : 0.0;
                for (int i = 0; i < 4; ++i) S[a][b] += Bc_[b][i] * PB[i];
            }
            for (int j = 0; j < 4; ++j)
                for (int i = 0; i < 4; ++i) T[a][j] += PB[i] * A_[i][j];
        }
        if (m_ == 1) {
            for (int j = 0; j < 4; ++j) K[0][j] = T[0][j] / S[0][0];
        } else {
            const double det = S[0][0] * S[1][1] - S[0][1] * S[1][0];
            for (int j = 0; j < 4; ++j) {
                K[0][j] = (S[1][1] * T[0][j] - S[0][1] * T[1][j]) / det;
                K[1][j] = (S[0][0] * T[1][j] - S[1][0] * T[0][j]) / det;
            }
        }
    }

    // One step of the Riccati iteration: Q + A'PA - A'PB K, with K the gain for P.
    Mat4 riccati_step(const Mat4& P) const {
        std::array<Vec4, kMaxAct> K{};
        gain(P, K);
        Mat4 PA{}, next{};
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j)
                for (int k = 0; k < 4; ++k) PA[i][j] += P[i][k] * A_[k][j];
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j) {
                double v = i == j ? Q_[i] : 0.0;
                for (int k = 0; k < 4; ++k) v += A_[k][i] * PA[k][j];
                for (int a = 0; a < m_; ++a) {
                    double bpa = 0.0;  // (B'PA)[a][i]
                    for (int k = 0; k < 4; ++k) bpa += Bc_[a][k] * PA[k][i];
                    v -= bpa * K[a][j];
                }
                next[i][j] = v;
            }
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < i; ++j) next[i][j] = next[j][i] = 0.5 * (next[i][j] + next[j][i]);
        return next;
    }

    bool cholesky() {
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j <= i; ++j) {
                double v = P_[i][j];
                for (int k = 0; k < j; ++k) v -= L_[i][k] * L_[j][k];
                if (i == j) {
                    if (!(v > 0.0)) return false;
                    L_[i][i] = std::sqrt(v);
                } else {
                    L_[i][j] = v / L_[j][j];
                }
            }
        return true;
    }
};

}  // namespace rl
