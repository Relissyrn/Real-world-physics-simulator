// =============================================================================
//  rl/task.hpp  -  the control task's pieces: observation, action, reward, success
// =============================================================================
//  Shared by the training environment (env.hpp), the LQR balancer (lqr.hpp)
//  and the simulator, which runs a trained policy with them.
// =============================================================================
#pragma once

#include <algorithm>
#include <cmath>

#include "config.hpp"

namespace rl {

constexpr int kObsDim = 6;
constexpr int kMaxAct = 2;

// ---- The task's pieces (also used by the simulator to run a trained policy) -----------
inline void observe(const dp::State& s, double* obs) {
    obs[0] = std::cos(s.th1);
    obs[1] = std::sin(s.th1);
    obs[2] = std::cos(s.th2);
    obs[3] = std::sin(s.th2);
    obs[4] = s.w1;
    obs[5] = s.w2;
}

// The policy's Gaussian samples are unbounded; the motors take them clipped to [-1, 1].
inline void clip_action(const EnvConfig& c, const double* raw, double* clipped) {
    for (int i = 0; i < c.act_dim(); ++i) clipped[i] = std::isfinite(raw[i]) ? std::clamp(raw[i], -1.0, 1.0) : 0.0;
}

// Motor torques for a clipped action.
inline dp::Drive drive_for(const EnvConfig& c, const double* clipped) {
    dp::Drive d;
    switch (c.actuation) {
    case Actuation::Both:
        d.shoulder = clipped[0] * c.torque1;
        d.elbow    = clipped[1] * c.torque2;
        break;
    case Actuation::Shoulder: d.shoulder = clipped[0] * c.torque1; break;
    case Actuation::Elbow:    d.elbow    = clipped[0] * c.torque2; break;
    }
    return d;
}

// Angle of an arm from straight up, in [-pi, pi].
inline double from_upright(double th) { return std::remainder(th - dp::kPi, dp::kTwoPi); }

// Both arms within upright_tol of straight up.
inline bool is_upright(const EnvConfig& c, const dp::State& s) {
    const double tol = c.upright_tol * dp::kPi / 180.0;
    return std::fabs(from_upright(s.th1)) <= tol && std::fabs(from_upright(s.th2)) <= tol;
}

// Height of the tip: 0 hanging straight down, 1 straight up.
inline double tip_height(const EnvConfig& c, const dp::State& s) {
    return (c.length1 * (1.0 - std::cos(s.th1)) + c.length2 * (1.0 - std::cos(s.th2))) / (2.0 * (c.length1 + c.length2));
}

// Reward per second of simulated time, for a state and the clipped action that led to it.
inline double reward_rate(const EnvConfig& c, const dp::State& s, const double* clipped) {
    const double e1 = from_upright(s.th1), e2 = from_upright(s.th2);
    const double u  = std::exp(-(e1 * e1 + e2 * e2) / (2.0 * c.upright_sigma * c.upright_sigma));
    double effort = 0.0;
    for (int i = 0; i < c.act_dim(); ++i) effort += clipped[i] * clipped[i];
    return c.w_height * tip_height(c, s) + c.w_upright * u - c.w_speed * u * (s.w1 * s.w1 + s.w2 * s.w2) -
           c.w_control * effort;
}

}  // namespace rl
