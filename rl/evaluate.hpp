// =============================================================================
//  rl/evaluate.hpp  -  how well does a policy do the task? (the skeleton's evaluate.py)
// =============================================================================
//  Runs one full episode per seed, with the policy's most likely action
//  (deterministic) or with sampled actions, and reports the success rate, the
//  mean time to success and every seed's result. An episode succeeds when both
//  arms stay within upright_tol of straight up for hold_seconds without a
//  break; its time to success is when that stretch began, i.e. how long the
//  swing-up took.
// =============================================================================
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "env.hpp"
#include "networks.hpp"
#include "normalize.hpp"
#include "parallel.hpp"

namespace rl {

struct EpisodeResult {
    uint64_t seed             = 0;
    bool     success          = false;
    double   time_to_success  = -1.0;  // s, -1 without success
    double   episode_return   = 0.0;
    double   upright_fraction = 0.0;   // share of the episode spent upright
    double   lqr_fraction     = 0.0;   // share of the episode the LQR drove the motors (lqr_handover)
    bool     upright_at_end   = false;
    bool     terminated       = false;  // the safety cut-out ended it
    double   seconds          = 0.0;    // episode length
};

struct EvalResult {
    double                     success_rate         = 0.0;
    double                     mean_time_to_success = -1.0;  // s, over the successful episodes; -1 if none
    double                     mean_return          = 0.0;
    double                     upright_fraction     = 0.0;
    double                     lqr_fraction         = 0.0;
    std::vector<EpisodeResult> episodes;  // per seed, in the order of the seeds
};

// Builds the environment for one evaluation episode, seeded (its start state depends on the seed).
using EnvFactory = std::function<PendulumEnv(uint64_t seed)>;

// Python: evaluate(agent, make_env, seeds, deterministic=True) -> success_rate, mean_time_to_success, per-seed results
inline EvalResult evaluate(const ActorCritic& agent, const RunningNorm& obs_norm, const EnvFactory& make_env,
                           const std::vector<uint64_t>& seeds, bool deterministic = true, ThreadPool* pool = nullptr) {
    EvalResult res;
    res.episodes.resize(seeds.size());
    auto run_one = [&](int k) {
        const uint64_t         seed = seeds[static_cast<size_t>(k)];
        PendulumEnv            env  = make_env(seed);
        Rng                    rng(mix_seed(seed, 0xE7A1u));  // action noise, if stochastic
        Mat                    obs(1, kObsDim), nobs, action;
        ActorCritic::Workspace ws;
        PolicyOutput           out;
        env.reset(obs.row(0));
        StepResult r;
        do {
            obs_norm.normalize(obs, nobs);
            if (deterministic) {
                agent.act(nobs, action, ws);
            } else {
                agent.get_action_and_value(nobs, rng, out, ws);
                action = out.action;
            }
            r = env.step(action.row(0), obs.row(0));
        } while (!r.terminated && !r.truncated);
        EpisodeResult& e   = res.episodes[static_cast<size_t>(k)];
        e.seed             = seed;
        e.success          = env.success();
        e.time_to_success  = env.time_to_success();
        e.episode_return   = env.episode_return();
        e.upright_fraction = env.upright_fraction();
        e.lqr_fraction     = env.lqr_fraction();
        e.upright_at_end   = env.upright_now();
        e.terminated       = r.terminated;
        e.seconds          = env.time();
    };
    const int n = static_cast<int>(seeds.size());
    if (pool) pool->run(n, run_one);
    else
        for (int k = 0; k < n; ++k) run_one(k);

    int    successes = 0;
    double tts       = 0.0;
    for (const EpisodeResult& e : res.episodes) {
        res.mean_return += e.episode_return;
        res.upright_fraction += e.upright_fraction;
        res.lqr_fraction += e.lqr_fraction;
        if (e.success) {
            ++successes;
            tts += e.time_to_success;
        }
    }
    if (n > 0) {
        res.success_rate = static_cast<double>(successes) / n;
        res.mean_return /= n;
        res.upright_fraction /= n;
        res.lqr_fraction /= n;
    }
    res.mean_time_to_success = successes > 0 ? tts / successes : -1.0;
    return res;
}

}  // namespace rl
