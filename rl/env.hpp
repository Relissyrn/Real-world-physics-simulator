// =============================================================================
//  rl/env.hpp  -  the control task: swing the double pendulum up and balance it
// =============================================================================
//  The pendulum is the simulator's own physics (pendulum_physics.hpp): compound
//  arms, bearing friction, air drag, RK4. Motors in the pivot ("shoulder") and
//  in the joint ("elbow") apply the torques the policy picks every control_dt
//  and hold them in between, as a digital controller would.
//
//  observation  cos th1, sin th1, cos th2, sin th2, w1, w2
//               (angles from hanging straight down, as in the simulator)
//               With delay_max, the state of some control steps ago: the
//               controller acts late, by a time of its own in every episode.
//  action       one value per motor, clipped to [-1, 1], times its torque limit
//  reward       tip height, a bonus for being upright, small penalties for
//               speed near the top and for motor effort (see EnvConfig)
//  episode end  terminated: an arm turned faster than max_speed and the
//                           safety cut-out stopped it; nothing follows
//               truncated:  the time limit; the motion would have gone on, so
//                           the learner bootstraps from the last observation
// =============================================================================
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "config.hpp"
#include "lqr.hpp"
#include "nn.hpp"
#include "parallel.hpp"
#include "task.hpp"

namespace rl {

// The balls and the delay of the episodes, e.g. "balls 0.8 to 1.8 times as heavy, acting 0 to 80 ms late".
// Empty if they are the pendulum's own balls and there is no delay.
inline std::string variation_text(const EnvConfig& c) {
    std::string text;
    char        part[80];
    if (c.ball_min != 1.0 || c.ball_max != 1.0) {
        if (c.ball_min == c.ball_max) std::snprintf(part, sizeof part, "balls %.3g times as heavy", c.ball_min);
        else std::snprintf(part, sizeof part, "balls %.3g to %.3g times as heavy", c.ball_min, c.ball_max);
        text = part;
    }
    const int    least = c.delay_steps(c.delay_min), most = c.delay_steps(c.delay_max);
    const double ms = 1000.0 * c.control_dt;
    if (most > 0) {
        if (least == most) std::snprintf(part, sizeof part, "acting %.0f ms late", most * ms);
        else std::snprintf(part, sizeof part, "acting %.0f to %.0f ms late", least * ms, most * ms);
        text += (text.empty() ? "" : ", ") + std::string(part);
    }
    return text;
}

// ---- One environment ------------------------------------------------------------------------
struct StepResult {
    double reward     = 0.0;
    bool   terminated = false;  // the episode ended for good (safety cut-out)
    bool   truncated  = false;  // the time limit cut the episode short
};

class PendulumEnv {
public:
    explicit PendulumEnv(const EnvConfig& cfg = EnvConfig{}, uint64_t seed = 0)
        : cfg_(cfg), model_(cfg.params()), rng_(seed) {
        if (cfg.lqr_handover) balancer_ = Balancer::for_task(cfg);
        substeps_  = std::max(1, static_cast<int>(std::lround(cfg.control_dt / cfg.physics_dt)));
        h_         = cfg.control_dt / substeps_;
        max_steps_ = std::max(1, static_cast<int>(std::lround(cfg.episode_seconds / cfg.control_dt)));
    }

    int              obs_dim() const { return kObsDim; }
    int              act_dim() const { return cfg_.act_dim(); }
    const EnvConfig& config() const { return cfg_; }
    void             seed(uint64_t s) { rng_.reseed(s); }

    // Starts an episode from a state drawn as the config says; writes its first observation.
    void reset(double* obs) {
        dp::State    s;
        const double pick = rng_.uniform();
        if (pick < cfg_.random_start) {
            s.th1 = rng_.uniform(-dp::kPi, dp::kPi);
            s.th2 = rng_.uniform(-dp::kPi, dp::kPi);
            s.w1  = rng_.uniform(-cfg_.start_speed, cfg_.start_speed);
            s.w2  = rng_.uniform(-cfg_.start_speed, cfg_.start_speed);
        } else if (pick < cfg_.random_start + cfg_.upright_start) {  // near upright (the curriculum)
            const double n = cfg_.upright_noise;
            s.th1 = dp::kPi + rng_.uniform(-n, n);
            s.th2 = dp::kPi + rng_.uniform(-n, n);
            s.w1  = rng_.uniform(-n, n);
            s.w2  = rng_.uniform(-n, n);
        } else {  // hanging, nearly at rest
            const double n = cfg_.start_noise;
            s.th1 = rng_.uniform(-n, n);
            s.th2 = rng_.uniform(-n, n);
            s.w1  = rng_.uniform(-n, n);
            s.w2  = rng_.uniform(-n, n);
        }
        if (cfg_.varies()) {  // this episode's balls and delay
            EnvConfig own = cfg_;
            own.ball1 *= rng_.uniform(cfg_.ball_min, cfg_.ball_max);
            own.ball2 *= rng_.uniform(cfg_.ball_min, cfg_.ball_max);
            model_ = dp::Model(own.params());
            const int least = cfg_.delay_steps(cfg_.delay_min), most = cfg_.delay_steps(cfg_.delay_max);
            late_ = least + static_cast<int>(rng_.below(static_cast<uint64_t>(most - least + 1)));
        }
        reset_to(s, obs);
    }

    // Starts an episode from the given state (with the balls and the delay of the last reset()).
    void reset_to(const dp::State& start, double* obs) {
        s_              = start;
        s_.dissipated   = 0.0;
        steps_          = 0;
        return_         = 0.0;
        run_            = 0;
        run_start_      = 0.0;
        success_time_   = -1.0;
        upright_steps_  = 0;
        lqr_hold_       = 0.0;
        lqr_steps_      = 0;
        model_.setDrive(dp::Drive{});
        seen_.assign(static_cast<size_t>(late_) + 1, s_);
        observe(s_, obs);
    }

    StepResult step(const double* action, double* obs) {
        double a[kMaxAct] = {0.0, 0.0};
        if (balancer_ && balancer_->in_control(reading(), lqr_hold_)) {  // near the top, the LQR drives the motors
            balancer_->act(reading(), a);
            ++lqr_steps_;
        } else {
            clip_action(cfg_, action, a);
        }
        model_.setDrive(drive_for(cfg_, a));
        const dp::State before = s_;
        for (int k = 0; k < substeps_; ++k) dp::step(model_, s_, h_, dp::Integrator::RK4);
        ++steps_;

        StepResult r;
        if (!dp::isFinite(s_)) {  // cannot happen with sane settings; keep the last good state
            s_           = before;
            r.terminated = true;
        } else if (std::fabs(s_.w1) > cfg_.max_speed || std::fabs(s_.w2) > cfg_.max_speed) {
            r.terminated = true;
        }
        r.reward = cfg_.control_dt * reward_rate(cfg_, s_, a);
        if (r.terminated) r.reward -= cfg_.terminal_penalty;
        r.truncated = !r.terminated && steps_ >= max_steps_;
        return_ += r.reward;

        // Success: upright without a break for hold_seconds; its time is when that stretch began.
        if (is_upright(cfg_, s_)) {
            if (run_ == 0) run_start_ = time();
            ++run_;
            ++upright_steps_;
            if (success_time_ < 0.0 && run_ * cfg_.control_dt >= cfg_.hold_seconds - 1e-9) success_time_ = run_start_;
        } else {
            run_ = 0;
        }
        seen_[static_cast<size_t>(steps_) % seen_.size()] = s_;
        observe(reading(), obs);
        return r;
    }

    const dp::State& state() const { return s_; }
    const dp::Model& model() const { return model_; }  // this episode's pendulum
    int              delay_steps() const { return late_; }  // this episode's delay, in control steps
    // What the controller knows: the state when it was last read, delay_steps() ago (the start until then).
    const dp::State& reading() const { return seen_[static_cast<size_t>(steps_ + 1) % seen_.size()]; }
    double           time() const { return steps_ * cfg_.control_dt; }
    int              steps() const { return steps_; }
    int              max_steps() const { return max_steps_; }
    double           episode_return() const { return return_; }
    bool             success() const { return success_time_ >= 0.0; }
    double           time_to_success() const { return success_time_; }  // s; -1 if not (yet) a success
    bool             upright_now() const { return run_ > 0; }
    double           upright_fraction() const { return steps_ > 0 ? static_cast<double>(upright_steps_) / steps_ : 0.0; }
    bool             lqr_in_control() const { return lqr_hold_ > 0.0; }  // the LQR drove the motors in the last step
    double           lqr_fraction() const { return steps_ > 0 ? static_cast<double>(lqr_steps_) / steps_ : 0.0; }
    const Balancer*  balancer() const { return balancer_.get(); }  // null without lqr_handover

private:
    EnvConfig cfg_;
    dp::Model model_;
    Rng       rng_;
    dp::State s_;
    int                    late_ = 0;                // this episode's delay, in control steps
    std::vector<dp::State> seen_ = {dp::State{}};    // the last late_ + 1 states, by step number
    int       substeps_      = 1;
    double    h_             = 0.002;
    int       max_steps_     = 1;
    int       steps_         = 0;
    double    return_        = 0.0;
    int       run_           = 0;     // steps upright without a break
    double    run_start_     = 0.0;   // when that stretch began
    double    success_time_  = -1.0;
    int       upright_steps_ = 0;
    std::shared_ptr<const Balancer> balancer_;  // set with lqr_handover
    double                          lqr_hold_  = 0.0;  // Balancer::in_control's hold: > 0 while the LQR drives
    int                             lqr_steps_ = 0;
};

// ---- Several environments side by side --------------------------------------------------
struct EpisodeInfo {
    double ret             = 0.0;
    int    length          = 0;
    bool   success         = false;
    double time_to_success = -1.0;
    bool   terminated      = false;
};

class VecEnv {
public:
    VecEnv(const EnvConfig& cfg, int n, uint64_t seed) {
        envs_.reserve(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) envs_.emplace_back(cfg, mix_seed(seed, static_cast<uint64_t>(i)));
        obs_.resize(n, kObsDim);
        final_obs_.resize(n, kObsDim);
        rewards_.assign(static_cast<size_t>(n), 0.0);
        dones_.assign(static_cast<size_t>(n), 0.0);
        terminated_.assign(static_cast<size_t>(n), 0);
        truncated_.assign(static_cast<size_t>(n), 0);
        ended_.resize(static_cast<size_t>(n));
    }

    int size() const { return static_cast<int>(envs_.size()); }
    int obs_dim() const { return kObsDim; }
    int act_dim() const { return envs_.front().act_dim(); }

    void reset() {
        for (int i = 0; i < size(); ++i) envs_[static_cast<size_t>(i)].reset(obs_.row(i));
        std::fill(dones_.begin(), dones_.end(), 0.0);
        finished_.clear();
    }

    // Steps env i with row i of `actions`. An env whose episode ends starts the next one at
    // once: obs() then holds the new episode's first observation and final_obs() the old one's
    // last, which the learner needs to bootstrap a truncated episode.
    void step(const Mat& actions, ThreadPool* pool = nullptr) {
        const int n     = size();
        const int parts = pool ? std::min(n, pool->size()) : 1;
        auto run_part = [&](int p) {
            for (int i = n * p / parts; i < n * (p + 1) / parts; ++i) step_one(i, actions.row(i));
        };
        if (parts > 1) pool->run(parts, run_part);
        else run_part(0);
        finished_.clear();
        for (int i = 0; i < n; ++i)
            if (dones_[static_cast<size_t>(i)] != 0.0) finished_.push_back(ended_[static_cast<size_t>(i)]);
    }

    const Mat&                      obs() const { return obs_; }
    const Mat&                      final_obs() const { return final_obs_; }
    const std::vector<double>&      rewards() const { return rewards_; }
    const std::vector<uint8_t>&     terminated() const { return terminated_; }
    const std::vector<uint8_t>&     truncated() const { return truncated_; }
    // 1 where obs() is the first observation of an episode that the last step() started
    // (CleanRL's "next_done"); all 0 after reset().
    const std::vector<double>&      dones() const { return dones_; }
    const std::vector<EpisodeInfo>& finished() const { return finished_; }  // episodes the last step() ended
    PendulumEnv&                    env(int i) { return envs_[static_cast<size_t>(i)]; }

private:
    void step_one(int i, const double* action) {
        const size_t     k = static_cast<size_t>(i);
        PendulumEnv&     e = envs_[k];
        const StepResult r = e.step(action, obs_.row(i));
        rewards_[k]    = r.reward;
        terminated_[k] = r.terminated ? 1 : 0;
        truncated_[k]  = r.truncated ? 1 : 0;
        dones_[k]      = (r.terminated || r.truncated) ? 1.0 : 0.0;
        if (r.terminated || r.truncated) {
            std::copy(obs_.row(i), obs_.row(i) + kObsDim, final_obs_.row(i));
            ended_[k] = {e.episode_return(), e.steps(), e.success(), e.time_to_success(), r.terminated};
            e.reset(obs_.row(i));
        }
    }

    std::vector<PendulumEnv> envs_;
    Mat                      obs_, final_obs_;
    std::vector<double>      rewards_, dones_;
    std::vector<uint8_t>     terminated_, truncated_;  // bytes, not vector<bool>: written from several threads
    std::vector<EpisodeInfo> ended_, finished_;
};

}  // namespace rl
