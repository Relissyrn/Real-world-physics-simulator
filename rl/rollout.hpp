// =============================================================================
//  rl/rollout.hpp  -  experience collection (the skeleton's rollout.py)
// =============================================================================
//  Runs the current (stochastic) policy for n_steps in every environment and
//  fills the buffer. Each observation is folded into the running normaliser
//  once, when the policy first sees it, and stored normalised as the policy
//  saw it.
//
//  Terminated and truncated episode ends are handled differently:
//    terminated  (safety cut-out) the episode is really over: nothing follows,
//                so the return stops there.
//    truncated   (time limit) the pendulum would have gone on moving; cutting
//                the return off would teach the critic that the clock matters.
//                So the discounted value of the episode's real final
//                observation, gamma * V(final_obs), is added to its last
//                reward, and the episode boundary then cuts the GAE recursion.
// =============================================================================
#pragma once

#include <vector>

#include "buffer.hpp"
#include "env.hpp"
#include "networks.hpp"
#include "normalize.hpp"

namespace rl {

struct RolloutStats {
    std::vector<EpisodeInfo> episodes;  // episodes that ended during the rollout
    double                   mean_reward = 0.0;  // per step, before any bootstrap bonus
};

struct RolloutResult {
    Mat                 last_obs;   // the next observations, normalised: their value bootstraps the last step
    std::vector<double> last_done;  // 1 where last_obs is the first observation of a new episode
    RolloutStats        stats;
};

// Python: collect_rollout(env, agent, buffer, n_steps, obs_norm) -> last_obs, last_done, stats
inline RolloutResult collect_rollout(VecEnv& env, const ActorCritic& agent, RolloutBuffer& buffer, int n_steps,
                                     RunningNorm& obs_norm, double gamma, Rng& rng, ThreadPool* pool = nullptr) {
    RolloutResult res;
    const int     n = env.size();
    buffer.reset();
    Mat                    nobs, final_rows;
    PolicyOutput           out;
    ActorCritic::Workspace ws, ws_final;
    std::vector<double>    done(static_cast<size_t>(n)), reward(static_cast<size_t>(n)), final_value;
    std::vector<int>       truncated;
    double                 reward_sum = 0.0;

    for (int t = 0; t < n_steps; ++t) {
        obs_norm.update(env.obs());
        obs_norm.normalize(env.obs(), nobs);
        done = env.dones();
        agent.get_action_and_value(nobs, rng, out, ws);
        env.step(out.action, pool);
        reward = env.rewards();
        for (double r : reward) reward_sum += r;

        // Bootstrap truncated episodes from their final observation.
        truncated.clear();
        for (int e = 0; e < n; ++e)
            if (env.truncated()[static_cast<size_t>(e)] && !env.terminated()[static_cast<size_t>(e)]) truncated.push_back(e);
        if (!truncated.empty()) {
            final_rows.resize(static_cast<int>(truncated.size()), env.obs_dim());
            for (size_t k = 0; k < truncated.size(); ++k)
                obs_norm.normalize(env.final_obs().row(truncated[k]), final_rows.row(static_cast<int>(k)));
            agent.get_value(final_rows, final_value, ws_final);
            for (size_t k = 0; k < truncated.size(); ++k) reward[static_cast<size_t>(truncated[k])] += gamma * final_value[k];
        }

        buffer.add(nobs, out.action, out.log_prob, reward, done, out.value);
        const std::vector<EpisodeInfo>& ended = env.finished();
        res.stats.episodes.insert(res.stats.episodes.end(), ended.begin(), ended.end());
    }
    obs_norm.normalize(env.obs(), res.last_obs);
    res.last_done         = env.dones();
    res.stats.mean_reward = reward_sum / (static_cast<double>(n_steps) * n);
    return res;
}

}  // namespace rl
