// =============================================================================
//  rl/buffer.hpp  -  rollout storage and GAE (the skeleton's buffer.py)
// =============================================================================
//  Holds n_steps vectorised steps of n_envs environments; sample t * n_envs + e
//  is step t of environment e.
//
//  `done` follows CleanRL: done[t][e] = 1 when obs[t][e] is the first
//  observation of a new episode, i.e. step t - 1 ended one. Step t therefore
//  looks past itself only if done[t + 1] = 0 (last_done = 0 for the last step).
//  Truncated episodes have the discounted value of their final observation
//  already added to their last reward (see rollout.hpp), so here every
//  episode end simply cuts the recursion.
//
//  Generalised advantage estimation (Schulman et al., 2016):
//      delta_t = r_t + gamma * (1 - done_t+1) * V_t+1 - V_t
//      A_t     = delta_t + gamma * lambda * (1 - done_t+1) * A_t+1
//      returns = A + V      (the critic's regression targets)
// =============================================================================
#pragma once

#include <algorithm>
#include <numeric>
#include <vector>

#include "nn.hpp"

namespace rl {

// One minibatch: the skeleton's dict {obs, actions, old_logp, advantages, returns},
// plus the values the rollout saw (for the clipped value loss).
struct Minibatch {
    Mat                 obs, actions;
    std::vector<double> old_logp, advantages, returns, old_values;
    int                 size() const { return obs.rows; }
};

class RolloutBuffer {
public:
    RolloutBuffer(int n_steps, int n_envs, int obs_dim, int act_dim) : n_steps_(n_steps), n_envs_(n_envs) {
        const size_t n = static_cast<size_t>(size());
        obs.resize(size(), obs_dim);
        actions.resize(size(), act_dim);
        logp.assign(n, 0.0);
        rewards.assign(n, 0.0);
        dones.assign(n, 0.0);
        values.assign(n, 0.0);
        advantages.assign(n, 0.0);
        returns.assign(n, 0.0);
    }

    void reset() { pos_ = 0; }
    int  size() const { return n_steps_ * n_envs_; }
    int  n_steps() const { return n_steps_; }
    int  n_envs() const { return n_envs_; }
    bool full() const { return pos_ == n_steps_; }

    // Python: add(obs, action, logp, reward, done, value) -> None. One vectorised step: row e of
    // each argument belongs to environment e.
    void add(const Mat& step_obs, const Mat& step_actions, const std::vector<double>& step_logp,
             const std::vector<double>& step_rewards, const std::vector<double>& step_dones,
             const std::vector<double>& step_values) {
        if (full()) return;
        for (int e = 0; e < n_envs_; ++e) {
            const int    i = pos_ * n_envs_ + e;
            const size_t k = static_cast<size_t>(i), ke = static_cast<size_t>(e);
            std::copy(step_obs.row(e), step_obs.row(e) + obs.cols, obs.row(i));
            std::copy(step_actions.row(e), step_actions.row(e) + actions.cols, actions.row(i));
            logp[k]    = step_logp[ke];
            rewards[k] = step_rewards[ke];
            dones[k]   = step_dones[ke];
            values[k]  = step_values[ke];
        }
        ++pos_;
    }

    // Python: compute_gae(last_value, last_done, gamma, lam) -> advantages, returns
    // (stored in the members of those names). last_value and last_done belong to the
    // observation that follows the last stored step.
    void compute_gae(const std::vector<double>& last_value, const std::vector<double>& last_done, double gamma, double lam) {
        for (int e = 0; e < n_envs_; ++e) {
            double gae = 0.0;
            for (int t = n_steps_ - 1; t >= 0; --t) {
                const size_t i = static_cast<size_t>(t * n_envs_ + e);
                double next_value, next_nonterminal;
                if (t == n_steps_ - 1) {
                    next_nonterminal = 1.0 - last_done[static_cast<size_t>(e)];
                    next_value       = last_value[static_cast<size_t>(e)];
                } else {
                    const size_t j = i + static_cast<size_t>(n_envs_);
                    next_nonterminal = 1.0 - dones[j];
                    next_value       = values[j];
                }
                const double delta = rewards[i] + gamma * next_value * next_nonterminal - values[i];
                gae           = delta + gamma * lam * next_nonterminal * gae;
                advantages[i] = gae;
                returns[i]    = gae + values[i];
            }
        }
    }

    // Python: minibatches(batch_size) -> iterator of dicts. Every sample once, in random order,
    // cut into minibatches of batch_size (the last one smaller if the sizes do not divide).
    std::vector<Minibatch> minibatches(int batch_size, Rng& rng) const {
        std::vector<int> order(static_cast<size_t>(size()));
        std::iota(order.begin(), order.end(), 0);
        rng.shuffle(order);
        std::vector<Minibatch> out;
        for (int start = 0; start < size(); start += batch_size) {
            const int n = std::min(batch_size, size() - start);
            out.emplace_back();
            gather(order.data() + start, n, out.back());
        }
        return out;
    }

    // Copies the samples idx[0 .. n) into mb.
    void gather(const int* idx, int n, Minibatch& mb) const {
        mb.obs.resize(n, obs.cols);
        mb.actions.resize(n, actions.cols);
        mb.old_logp.resize(static_cast<size_t>(n));
        mb.advantages.resize(static_cast<size_t>(n));
        mb.returns.resize(static_cast<size_t>(n));
        mb.old_values.resize(static_cast<size_t>(n));
        for (int r = 0; r < n; ++r) {
            const int    i = idx[r];
            const size_t k = static_cast<size_t>(i), kr = static_cast<size_t>(r);
            std::copy(obs.row(i), obs.row(i) + obs.cols, mb.obs.row(r));
            std::copy(actions.row(i), actions.row(i) + actions.cols, mb.actions.row(r));
            mb.old_logp[kr]   = logp[k];
            mb.advantages[kr] = advantages[k];
            mb.returns[kr]    = returns[k];
            mb.old_values[kr] = values[k];
        }
    }

    // Storage, step-major.
    Mat                 obs, actions;
    std::vector<double> logp, rewards, dones, values, advantages, returns;

private:
    int n_steps_ = 0, n_envs_ = 0, pos_ = 0;
};

}  // namespace rl
