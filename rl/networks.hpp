// =============================================================================
//  rl/networks.hpp  -  the actor-critic (the skeleton's networks.py)
// =============================================================================
//  Actor:  MLP obs -> mean of a diagonal Gaussian policy, with a learned
//          log standard deviation per action that does not depend on obs
//  Critic: a separate MLP obs -> state value
//  Hidden layers use tanh. Initialisation follows the usual PPO practice
//  (CleanRL, Stable-Baselines3): orthogonal weights with gain sqrt 2 in the
//  hidden layers, 0.01 for the action mean (near-zero, unbiased first
//  actions) and 1 for the value; zero biases; log std = init_log_std.
//
//  Gaussian with mean mu and log standard deviation s (per action dimension j):
//      log pi(a | obs) = sum_j [ -(a_j - mu_j)^2 / (2 e^(2 s_j)) - s_j - log(2 pi) / 2 ]
//      entropy         = sum_j [ s_j + (1 + log(2 pi)) / 2 ]
//  and the derivatives back-propagated in backward():
//      d log pi / d mu_j = (a_j - mu_j) / e^(2 s_j)
//      d log pi / d s_j  = (a_j - mu_j)^2 / e^(2 s_j) - 1
// =============================================================================
#pragma once

#include <cmath>
#include <vector>

#include "nn.hpp"

namespace rl {

// What get_action_and_value() returns, one entry per row of obs.
struct PolicyOutput {
    Mat                 action;    // the sampled actions (or a copy of the scored ones)
    std::vector<double> log_prob;  // log pi(action | obs)
    std::vector<double> entropy;   // entropy of pi(. | obs)
    std::vector<double> value;     // V(obs)
};

class ActorCritic {
public:
    // The activations of the last forward pass, which backward() needs.
    struct Workspace {
        MlpCache actor, critic;
        Mat      d_mean, d_value;
    };

    ActorCritic() = default;

    // A new network with random initial parameters.
    ActorCritic(int obs_dim, int act_dim, const std::vector<int>& hidden, Rng& rng, double init_log_std = 0.0) {
        build(obs_dim, act_dim, hidden);
        auto init = [&](const Mlp& net, double output_gain) {
            for (size_t l = 0; l < net.layers.size(); ++l) {
                const Layer& ly   = net.layers[l];
                const bool   last = l + 1 == net.layers.size();
                orthogonal_init(params.data() + ly.w, ly.in, ly.out, last ? output_gain : std::sqrt(2.0), rng);
            }
        };
        init(actor_, 0.01);
        init(critic_, 1.0);
        for (int j = 0; j < act_dim_; ++j) params[log_std_ + static_cast<size_t>(j)] = init_log_std;
    }

    // The same shape with every parameter 0, to be filled from a checkpoint.
    static ActorCritic with_layout(int obs_dim, int act_dim, const std::vector<int>& hidden) {
        ActorCritic ac;
        ac.build(obs_dim, act_dim, hidden);
        return ac;
    }

    int                     obs_dim() const { return obs_dim_; }
    int                     act_dim() const { return act_dim_; }
    const std::vector<int>& hidden() const { return hidden_; }
    size_t                  num_params() const { return params.size(); }
    size_t                  log_std_offset() const { return log_std_; }
    const double*           log_std() const { return params.data() + log_std_; }
    const Mlp&              actor_net() const { return actor_; }   // where the layers sit in params
    const Mlp&              critic_net() const { return critic_; }

    // Python: get_value(obs) -> value, shape [N]
    void get_value(const Mat& obs, std::vector<double>& value, Workspace& ws) const {
        mlp_forward(critic_, params.data(), obs, ws.critic);
        const Mat& v = ws.critic.act.back();
        value.resize(static_cast<size_t>(obs.rows));
        for (int i = 0; i < obs.rows; ++i) value[static_cast<size_t>(i)] = v(i, 0);
    }

    // Python: get_action_and_value(obs) -> action, log_prob, entropy, value  (samples the action)
    void get_action_and_value(const Mat& obs, Rng& rng, PolicyOutput& out, Workspace& ws) const {
        forward(obs, ws);
        const Mat&    mean = ws.actor.act.back();
        const double* s    = log_std();
        out.action.resize(obs.rows, act_dim_);
        for (int i = 0; i < obs.rows; ++i)
            for (int j = 0; j < act_dim_; ++j) out.action(i, j) = mean(i, j) + std::exp(s[j]) * rng.normal();
        score(out, ws);
    }

    // Python: get_action_and_value(obs, action) -> ...  (scores the given action instead of sampling)
    void get_action_and_value(const Mat& obs, const Mat& action, PolicyOutput& out, Workspace& ws) const {
        forward(obs, ws);
        out.action = action;
        score(out, ws);
    }

    // The most likely action (the mean): what the trained policy does when it is used.
    void act(const Mat& obs, Mat& action, Workspace& ws) const {
        mlp_forward(actor_, params.data(), obs, ws.actor);
        action = ws.actor.act.back();
    }

    // Back-propagation for the batch of the last scored get_action_and_value() on ws:
    // d_log_prob[i] and d_value[i] are a loss's derivatives with respect to log_prob[i] and
    // value[i]; the loss's gradient with respect to every parameter is added to grad.
    void backward(const Mat& action, const double* d_log_prob, const double* d_value, Workspace& ws, double* grad) const {
        const int     n    = action.rows;
        const Mat&    mean = ws.actor.act.back();
        const double* s    = log_std();
        double*       g_s  = grad + log_std_;
        double        inv_var[kMaxActions];
        for (int j = 0; j < act_dim_; ++j) inv_var[j] = std::exp(-2.0 * s[j]);
        ws.d_mean.resize(n, act_dim_);
        for (int i = 0; i < n; ++i) {
            for (int j = 0; j < act_dim_; ++j) {
                const double diff = action(i, j) - mean(i, j);
                ws.d_mean(i, j) = d_log_prob[i] * diff * inv_var[j];
                g_s[j] += d_log_prob[i] * (diff * diff * inv_var[j] - 1.0);
            }
        }
        mlp_backward(actor_, params.data(), ws.actor, ws.d_mean, grad);
        ws.d_value.resize(n, 1);
        for (int i = 0; i < n; ++i) ws.d_value(i, 0) = d_value[i];
        mlp_backward(critic_, params.data(), ws.critic, ws.d_value, grad);
    }

    // Every trainable parameter: the actor's layers, the log standard deviations, the critic's layers.
    std::vector<double> params;

    static constexpr int kMaxActions = 8;

private:
    void build(int obs_dim, int act_dim, const std::vector<int>& hidden) {
        obs_dim_ = obs_dim;
        act_dim_ = std::min(act_dim, kMaxActions);
        hidden_  = hidden;
        std::vector<int> sizes(1, obs_dim);
        sizes.insert(sizes.end(), hidden.begin(), hidden.end());
        sizes.push_back(act_dim_);
        size_t n = 0;
        actor_   = Mlp::make(sizes, n);
        log_std_ = n;
        n += static_cast<size_t>(act_dim_);
        sizes.back() = 1;
        critic_      = Mlp::make(sizes, n);
        params.assign(n, 0.0);
    }

    void forward(const Mat& obs, Workspace& ws) const {
        mlp_forward(actor_, params.data(), obs, ws.actor);
        mlp_forward(critic_, params.data(), obs, ws.critic);
    }

    // log_prob, entropy and value of out.action under the policy of the last forward pass.
    void score(PolicyOutput& out, const Workspace& ws) const {
        const Mat&    mean = ws.actor.act.back();
        const Mat&    v    = ws.critic.act.back();
        const double* s    = log_std();
        const int     n    = out.action.rows;
        double        inv_std[kMaxActions];
        double        sum_s = 0.0;
        for (int j = 0; j < act_dim_; ++j) {
            inv_std[j] = std::exp(-s[j]);
            sum_s += s[j];
        }
        const double log_norm = -sum_s - 0.5 * kLog2Pi * act_dim_;
        out.log_prob.resize(static_cast<size_t>(n));
        out.entropy.assign(static_cast<size_t>(n), sum_s + 0.5 * (1.0 + kLog2Pi) * act_dim_);
        out.value.resize(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) {
            double q = 0.0;
            for (int j = 0; j < act_dim_; ++j) {
                const double z = (out.action(i, j) - mean(i, j)) * inv_std[j];
                q += z * z;
            }
            out.log_prob[static_cast<size_t>(i)] = log_norm - 0.5 * q;
            out.value[static_cast<size_t>(i)]    = v(i, 0);
        }
    }

    Mlp              actor_, critic_;
    size_t           log_std_ = 0;
    int              obs_dim_ = 0, act_dim_ = 0;
    std::vector<int> hidden_;
};

}  // namespace rl
