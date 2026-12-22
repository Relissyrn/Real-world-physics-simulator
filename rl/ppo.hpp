// =============================================================================
//  rl/ppo.hpp  -  the PPO update (the skeleton's ppo.py)
// =============================================================================
//  Proximal Policy Optimization (Schulman et al., 2017), clipped objective.
//  For each minibatch, with r = pi_new(a|s) / pi_old(a|s) and advantages A:
//
//      L = mean( max(-A r, -A clip(r, 1 - eps, 1 + eps)) )      policy loss
//        + vf_coef  * mean( (V - R)^2 / 2 )                      value loss
//        - ent_coef * mean( entropy )                            exploration bonus
//
//  The gradient is derived by hand:
//      dL/dlog pi_i = -A_i r_i / n  where the unclipped term is the larger, else 0
//      dL/dV_i      = vf_coef (V_i - R_i) / n
//      dL/dlog_std  = -ent_coef (the entropy grows by 1 per unit of log std)
//  and back-propagated through the networks (ActorCritic::backward).
//
//  Each minibatch is cut into kLossParts slices that threads process in
//  parallel; their gradients are summed in a fixed order, so the result is the
//  same for any number of threads.
// =============================================================================
#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

#include "buffer.hpp"
#include "config.hpp"
#include "networks.hpp"
#include "parallel.hpp"

namespace rl {

struct UpdateStats {
    double policy_loss        = 0.0;
    double value_loss         = 0.0;
    double entropy            = 0.0;
    double approx_kl          = 0.0;  // mean of (r - 1) - log r, an unbiased, never negative estimate of KL(old || new)
    double clip_fraction      = 0.0;  // share of samples whose ratio left [1 - eps, 1 + eps]
    double explained_variance = 0.0;  // 1 - Var(R - V) / Var(R) of the rollout's values: 1 is perfect
    double grad_norm          = 0.0;  // before clipping, mean over the minibatches
    int    epochs             = 0;    // epochs run (fewer than cfg.epochs if target_kl ended the update)
};

struct LossStats {
    double policy_loss = 0.0, value_loss = 0.0, entropy = 0.0, approx_kl = 0.0, clip_fraction = 0.0;
};

// Scratch space reused from one minibatch to the next.
struct PpoScratch {
    struct Part {
        Minibatch              mb;
        ActorCritic::Workspace ws;
        PolicyOutput           out;
        std::vector<double>    grad, d_logp, d_value;
        LossStats              sums;
        double                 loss = 0.0;
    };
    std::vector<Part> parts;
};

constexpr int kLossParts = 8;

namespace detail {
inline void slice(const Minibatch& mb, int r0, int r1, Minibatch& out) {
    const int n = r1 - r0;
    out.obs.resize(n, mb.obs.cols);
    out.actions.resize(n, mb.actions.cols);
    std::copy(mb.obs.row(r0), mb.obs.row(r0) + static_cast<size_t>(n) * mb.obs.cols, out.obs.data.begin());
    std::copy(mb.actions.row(r0), mb.actions.row(r0) + static_cast<size_t>(n) * mb.actions.cols, out.actions.data.begin());
    auto part = [&](const std::vector<double>& from, std::vector<double>& to) {
        to.assign(from.begin() + r0, from.begin() + r1);
    };
    part(mb.old_logp, out.old_logp);
    part(mb.advantages, out.advantages);
    part(mb.returns, out.returns);
    part(mb.old_values, out.old_values);
}
}  // namespace detail

// The PPO loss of one minibatch (whose advantages are already normalised, if wanted).
// If grad is not null it receives dL/dparams. stats, if not null, receives the minibatch means.
inline double ppo_loss(const ActorCritic& agent, const Minibatch& mb, const Config& cfg, std::vector<double>* grad,
                       LossStats* stats, ThreadPool* pool, PpoScratch& scratch) {
    const int    n     = mb.size();
    const int    parts = std::max(1, std::min(kLossParts, n));
    const double inv_n = 1.0 / n;
    const double eps   = cfg.clip_eps;
    scratch.parts.resize(static_cast<size_t>(parts));

    auto work = [&](int p) {
        PpoScratch::Part& part = scratch.parts[static_cast<size_t>(p)];
        const int r0 = n * p / parts, r1 = n * (p + 1) / parts, m = r1 - r0;
        detail::slice(mb, r0, r1, part.mb);
        agent.get_action_and_value(part.mb.obs, part.mb.actions, part.out, part.ws);
        part.d_logp.resize(static_cast<size_t>(m));
        part.d_value.resize(static_cast<size_t>(m));
        LossStats s;
        double    loss = 0.0;
        for (int i = 0; i < m; ++i) {
            const size_t k        = static_cast<size_t>(i);
            const double logratio = part.out.log_prob[k] - part.mb.old_logp[k];
            const double ratio    = std::exp(logratio);
            const double adv      = part.mb.advantages[k];
            const double pg1      = -adv * ratio;
            const double pg2      = -adv * std::clamp(ratio, 1.0 - eps, 1.0 + eps);
            const double pg       = std::max(pg1, pg2);
            part.d_logp[k]        = pg1 >= pg2 ? -adv * ratio * inv_n : 0.0;  // the clipped term is constant in r

            const double v = part.out.value[k], ret = part.mb.returns[k];
            double       vloss, dv;
            if (cfg.clip_vloss) {  // PPO2: the value may not move further than eps from the rollout's value
                const double old  = part.mb.old_values[k];
                const double vc   = old + std::clamp(v - old, -eps, eps);
                const double lu   = (v - ret) * (v - ret), lc = (vc - ret) * (vc - ret);
                vloss             = 0.5 * std::max(lu, lc);
                dv                = lu >= lc ? v - ret : 0.0;  // when the clipped term is larger it is constant in v
            } else {
                vloss = 0.5 * (v - ret) * (v - ret);
                dv    = v - ret;
            }
            part.d_value[k] = cfg.vf_coef * dv * inv_n;

            const double h = part.out.entropy[k];
            loss += (pg + cfg.vf_coef * vloss - cfg.ent_coef * h) * inv_n;
            s.policy_loss += pg;
            s.value_loss += vloss;
            s.entropy += h;
            s.approx_kl += (ratio - 1.0) - logratio;
            s.clip_fraction += std::fabs(ratio - 1.0) > eps ? 1.0 : 0.0;
        }
        part.sums = s;
        part.loss = loss;
        if (grad) {
            part.grad.assign(agent.num_params(), 0.0);
            agent.backward(part.mb.actions, part.d_logp.data(), part.d_value.data(), part.ws, part.grad.data());
        }
    };
    if (pool) pool->run(parts, work);
    else
        for (int p = 0; p < parts; ++p) work(p);

    // Combine the parts in a fixed order.
    double    loss = 0.0;
    LossStats total;
    if (grad) grad->assign(agent.num_params(), 0.0);
    for (const PpoScratch::Part& part : scratch.parts) {
        loss += part.loss;
        total.policy_loss += part.sums.policy_loss;
        total.value_loss += part.sums.value_loss;
        total.entropy += part.sums.entropy;
        total.approx_kl += part.sums.approx_kl;
        total.clip_fraction += part.sums.clip_fraction;
        if (grad)
            for (size_t k = 0; k < part.grad.size(); ++k) (*grad)[k] += part.grad[k];
    }
    if (grad)  // the entropy bonus: d(-ent_coef * mean entropy) / d log_std_j = -ent_coef
        for (int j = 0; j < agent.act_dim(); ++j) (*grad)[agent.log_std_offset() + static_cast<size_t>(j)] -= cfg.ent_coef;
    if (stats) {
        stats->policy_loss   = total.policy_loss * inv_n;
        stats->value_loss    = total.value_loss * inv_n;
        stats->entropy       = total.entropy * inv_n;
        stats->approx_kl     = total.approx_kl * inv_n;
        stats->clip_fraction = total.clip_fraction * inv_n;
    }
    return loss;
}

// (a - mean) / (std + 1e-8), with the unbiased standard deviation, as torch's .std().
inline void normalize_advantages(std::vector<double>& adv) {
    const size_t n = adv.size();
    if (n < 2) return;
    double mean = 0.0;
    for (double a : adv) mean += a;
    mean /= static_cast<double>(n);
    double ss = 0.0;
    for (double a : adv) ss += (a - mean) * (a - mean);
    const double sd = std::sqrt(ss / static_cast<double>(n - 1));
    for (double& a : adv) a = (a - mean) / (sd + 1e-8);
}

// 1 - Var(y - y_pred) / Var(y); NaN if Var(y) = 0 (as CleanRL).
inline double explained_variance(const std::vector<double>& y_pred, const std::vector<double>& y) {
    const size_t n = y.size();
    if (n == 0) return std::numeric_limits<double>::quiet_NaN();
    double my = 0.0, md = 0.0;
    for (size_t i = 0; i < n; ++i) {
        my += y[i];
        md += y[i] - y_pred[i];
    }
    my /= static_cast<double>(n);
    md /= static_cast<double>(n);
    double vy = 0.0, vd = 0.0;
    for (size_t i = 0; i < n; ++i) {
        vy += (y[i] - my) * (y[i] - my);
        const double d = y[i] - y_pred[i] - md;
        vd += d * d;
    }
    return vy == 0.0 ? std::numeric_limits<double>::quiet_NaN() : 1.0 - vd / vy;
}

// Python: ppo_update(agent, optimizer, buffer, cfg) -> dict of statistics
inline UpdateStats ppo_update(ActorCritic& agent, Adam& optimizer, const RolloutBuffer& buffer, const Config& cfg, Rng& rng,
                              ThreadPool* pool = nullptr) {
    UpdateStats         st;
    PpoScratch          scratch;
    std::vector<double> grad;
    LossStats           ls;
    int                 count = 0;
    for (int epoch = 0; epoch < cfg.epochs; ++epoch) {
        double epoch_kl = 0.0;
        int    epoch_mb = 0;
        for (Minibatch& mb : buffer.minibatches(cfg.minibatch_size, rng)) {
            if (cfg.norm_adv) normalize_advantages(mb.advantages);
            ppo_loss(agent, mb, cfg, &grad, &ls, pool, scratch);
            st.grad_norm += clip_grad_norm(grad, cfg.max_grad_norm);
            optimizer.step(agent.params, grad);
            st.policy_loss += ls.policy_loss;
            st.value_loss += ls.value_loss;
            st.entropy += ls.entropy;
            st.approx_kl += ls.approx_kl;
            st.clip_fraction += ls.clip_fraction;
            epoch_kl += ls.approx_kl;
            ++epoch_mb;
            ++count;
        }
        st.epochs = epoch + 1;
        if (cfg.target_kl > 0.0 && epoch_mb > 0 && epoch_kl / epoch_mb > cfg.target_kl) break;
    }
    if (count > 0) {
        st.policy_loss /= count;
        st.value_loss /= count;
        st.entropy /= count;
        st.approx_kl /= count;
        st.clip_fraction /= count;
        st.grad_norm /= count;
    }
    st.explained_variance = explained_variance(buffer.values, buffer.returns);
    return st;
}

}  // namespace rl
