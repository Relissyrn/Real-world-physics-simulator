// =============================================================================
//  rl/train.hpp  -  the training loop (the skeleton's train.py)
// =============================================================================
//  Seeds every random stream from cfg.seed, builds the environments, the agent
//  and its optimiser, then repeats: anneal the learning rate, collect a
//  rollout, compute GAE, run the PPO update, log. Every eval_every updates
//  (and after the last) it evaluates the deterministic policy on fixed seeds
//  and saves it to cfg.out when it is the best so far: a higher success rate,
//  or the same rate and a higher return. A CSV log records every update, and an
//  observer, if given, sees the policy after each one.
// =============================================================================
#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <deque>
#include <functional>
#include <string>
#include <vector>

#include "buffer.hpp"
#include "checkpoint.hpp"
#include "config.hpp"
#include "env.hpp"
#include "evaluate.hpp"
#include "networks.hpp"
#include "normalize.hpp"
#include "parallel.hpp"
#include "ppo.hpp"
#include "rollout.hpp"

namespace rl {

struct TrainSummary {
    long long  steps       = 0;
    int        updates     = 0;
    double     seconds     = 0.0;
    bool       saved       = false;  // a checkpoint was written to cfg.out
    bool       interrupted = false;  // stopped early by the stop flag
    EvalResult best;                 // the evaluation of the saved policy
};

// Called after every update with the policy as it then is and the run so far (learning_check.cpp tests the
// policy with it as it learns). It cannot change the run, but it may set the stop flag.
using TrainObserver = std::function<void(const Checkpoint& policy, const TrainSummary& so_far)>;

// The evaluation seeds used during training. They are fixed, so runs compare; the
// final verdict on a policy should use other seeds (ppo_train eval does).
inline std::vector<uint64_t> eval_seeds(int n, uint64_t first = 1000) {
    std::vector<uint64_t> seeds;
    for (int i = 0; i < n; ++i) seeds.push_back(first + static_cast<uint64_t>(i));
    return seeds;
}

// policy.ckpt -> policy_log.csv
inline std::string default_log_path(const std::string& out) {
    const size_t slash = out.find_last_of("/\\");
    const size_t dot   = out.find_last_of('.');
    const bool   ext   = dot != std::string::npos && (slash == std::string::npos || dot > slash);
    return (ext ? out.substr(0, dot) : out) + "_log.csv";
}

inline bool file_exists(const std::string& path) {
    std::FILE* f = detail::open_file(path, "rb");
    if (f) std::fclose(f);
    return f != nullptr;
}

// Python: train(cfg). Progress goes to `con` (nullptr: silent). Setting *stop ends the run
// after the current update.
inline TrainSummary train(const Config& cfg, const std::atomic<bool>* stop = nullptr, std::FILE* con = stdout,
                          const TrainObserver& observer = nullptr) {
    using Clock      = std::chrono::steady_clock;
    const auto start = Clock::now();
    auto elapsed     = [&] { return std::chrono::duration<double>(Clock::now() - start).count(); };
// Progress output; a macro rather than a function so that the compiler checks the formats.
#define RL_SAY(...)                         \
    do {                                    \
        if (con) {                          \
            std::fprintf(con, __VA_ARGS__); \
            std::fflush(con);               \
        }                                   \
    } while (0)

    TrainSummary     sum;
    const EnvConfig& ec      = cfg.env;
    const int        threads = cfg.threads > 0 ? cfg.threads : ThreadPool::hardware_threads();
    ThreadPool       pool(threads);

    // One independent random stream per purpose, all from cfg.seed.
    VecEnv env(ec, cfg.n_envs, mix_seed(cfg.seed, 1));
    Rng    init_rng(mix_seed(cfg.seed, 2)), action_rng(mix_seed(cfg.seed, 3)), shuffle_rng(mix_seed(cfg.seed, 4));

    Checkpoint ck;  // the agent and its normaliser live here, ready to be saved
    ck.cfg                = cfg;
    ck.agent              = ActorCritic(kObsDim, ec.act_dim(), cfg.hidden, init_rng, cfg.init_log_std);
    ck.obs_norm           = RunningNorm(kObsDim, cfg.obs_clip);
    ActorCritic& agent    = ck.agent;
    RunningNorm& obs_norm = ck.obs_norm;
    Adam         optimizer;
    optimizer.lr = cfg.lr;
    optimizer.reset(agent.num_params());
    RolloutBuffer buffer(cfg.n_steps, cfg.n_envs, kObsDim, ec.act_dim());

    const long long batch       = static_cast<long long>(cfg.n_steps) * cfg.n_envs;
    const int       num_updates = static_cast<int>(std::max(1LL, cfg.total_steps / batch));

    // Evaluation: the real task, starting from hanging nearly at rest (with the episode's own balls and delay, if
    // they vary: the same ones in every evaluation, since they come from the seeds).
    EnvConfig eval_cfg     = ec;
    eval_cfg.random_start  = 0.0;
    eval_cfg.upright_start = 0.0;
    const EnvFactory            make_env = [eval_cfg](uint64_t s) { return PendulumEnv(eval_cfg, s); };
    const std::vector<uint64_t> seeds    = eval_seeds(cfg.eval_episodes);

    const std::string log_path = cfg.log.empty() ? default_log_path(cfg.out) : cfg.log;
    std::FILE*        csv      = detail::open_file(log_path, "w");
    if (csv)
        std::fprintf(csv, "update,steps,seconds,steps_per_second,lr,episodes,ep_return,ep_length,ep_success,"
                          "policy_loss,value_loss,entropy,approx_kl,clip_fraction,explained_variance,grad_norm,std,"
                          "eval_success_rate,eval_time_to_success,eval_return,saved\n");

    RL_SAY("PPO from scratch: double pendulum swing-up and balance\n");
    char motors[64];
    switch (ec.actuation) {
    case Actuation::Both: std::snprintf(motors, sizeof motors, "shoulder + elbow (%.3g / %.3g N m)", ec.torque1, ec.torque2); break;
    case Actuation::Shoulder: std::snprintf(motors, sizeof motors, "shoulder only (%.3g N m)", ec.torque1); break;
    case Actuation::Elbow: std::snprintf(motors, sizeof motors, "elbow only (%.3g N m)", ec.torque2); break;
    }
    char upright[64] = "";
    if (ec.upright_start > 0.0)
        std::snprintf(upright, sizeof upright, ", %.0f%% near upright", 100.0 * ec.upright_start);
    RL_SAY("  task     motors: %s, %.0f Hz control, %.3g s episodes, %.0f%% random starts%s\n", motors,
        1.0 / ec.control_dt, ec.episode_seconds, 100.0 * ec.random_start, upright);
    if (ec.varies()) RL_SAY("  varied   every episode has its own: %s\n", variation_text(ec).c_str());
    if (ec.lqr_handover) RL_SAY("  lqr      %s\n", Balancer::for_task(ec)->describe().c_str());
    std::string widths;
    for (int w : cfg.hidden) widths += std::to_string(w) + " -> ";
    RL_SAY("  network  %d -> %s%d (actor) and %d -> %s1 (critic), %d parameters\n", kObsDim, widths.c_str(), ec.act_dim(),
        kObsDim, widths.c_str(), static_cast<int>(agent.num_params()));
    RL_SAY("  ppo      %d envs x %d steps = %lld per update, %d updates, %d epochs of %d-sample minibatches\n", cfg.n_envs,
        cfg.n_steps, batch, num_updates, cfg.epochs, cfg.minibatch_size);
    RL_SAY("  run      %d threads, seed %llu, best policy -> %s, log -> %s\n\n", threads,
        static_cast<unsigned long long>(cfg.seed), cfg.out.c_str(), log_path.c_str());
    RL_SAY(" update      steps   time   steps/s | return  succ | pi_loss  v_loss  entropy  kl      clip  expl_v   std  | evaluation\n");

    env.reset();
    std::deque<EpisodeInfo> recent;  // the last 100 training episodes
    bool                    have_best = false, backed_up = false;
    double                  best_rate = 0.0, best_return = 0.0;
    ActorCritic::Workspace  ws;
    std::vector<double>     last_value;

    for (int update = 1; update <= num_updates; ++update) {
        if (stop && stop->load()) {
            sum.interrupted = true;
            break;
        }
        if (cfg.anneal_lr) optimizer.lr = cfg.lr * (1.0 - (update - 1.0) / num_updates);

        const RolloutResult ro = collect_rollout(env, agent, buffer, cfg.n_steps, obs_norm, cfg.gamma, action_rng, &pool);
        agent.get_value(ro.last_obs, last_value, ws);
        buffer.compute_gae(last_value, ro.last_done, cfg.gamma, cfg.gae_lambda);
        const UpdateStats us = ppo_update(agent, optimizer, buffer, cfg, shuffle_rng, &pool);
        sum.steps += batch;
        sum.updates = update;

        for (const EpisodeInfo& e : ro.stats.episodes) {
            recent.push_back(e);
            if (recent.size() > 100) recent.pop_front();
        }
        double ep_return = 0.0, ep_length = 0.0, ep_success = 0.0;
        for (const EpisodeInfo& e : recent) {
            ep_return += e.ret;
            ep_length += e.length;
            ep_success += e.success ? 1.0 : 0.0;
        }
        if (!recent.empty()) {
            const double n = static_cast<double>(recent.size());
            ep_return /= n;
            ep_length /= n;
            ep_success /= n;
        }
        double std_mean = 0.0;
        for (int j = 0; j < agent.act_dim(); ++j) std_mean += std::exp(agent.log_std()[j]) / agent.act_dim();

        // Evaluate, and keep the best policy.
        const bool  do_eval = update % cfg.eval_every == 0 || update == num_updates || (stop && stop->load());
        EvalResult  ev;
        bool        saved = false;
        std::string eval_text;
        if (do_eval) {
            ev = evaluate(agent, obs_norm, make_env, seeds, true, &pool);
            const bool better = !have_best || ev.success_rate > best_rate ||
                                (ev.success_rate == best_rate && ev.mean_return > best_return);
            if (better) {
                have_best   = true;
                best_rate   = ev.success_rate;
                best_return = ev.mean_return;
                ck.info     = {sum.steps, update, elapsed(), ev.success_rate, ev.mean_time_to_success, ev.mean_return};
                if (!backed_up) {  // keep the policy this run replaces
                    backed_up = true;
                    if (file_exists(cfg.out) && detail::replace_file(cfg.out, cfg.out + ".bak"))
                        RL_SAY("  (the previous %s is kept as %s.bak)\n", cfg.out.c_str(), cfg.out.c_str());
                }
                std::string error;
                saved = save_checkpoint(cfg.out, ck, error);
                if (saved) {
                    sum.saved = true;
                    sum.best  = ev;
                } else {
                    RL_SAY("  could not save the checkpoint: %s\n", error.c_str());
                }
            }
            const int successes = static_cast<int>(std::lround(ev.success_rate * cfg.eval_episodes));
            char      buf[96];
            if (ev.mean_time_to_success >= 0.0)
                std::snprintf(buf, sizeof buf, "%2d/%d up in %.1f s%s", successes, cfg.eval_episodes, ev.mean_time_to_success, saved ? "  *" : "");
            else
                std::snprintf(buf, sizeof buf, "%2d/%d, return %.2f%s", successes, cfg.eval_episodes, ev.mean_return, saved ? "  *" : "");
            eval_text = buf;
        }

        const double secs = elapsed();
        const int    mins = static_cast<int>(secs) / 60;
        RL_SAY("%7d %10lld  %3d:%02d  %7.0f | %6.2f  %3.0f%% | %7.4f  %6.4f  %6.3f  %7.5f  %5.3f  %6.3f  %5.3f | %s\n", update,
            sum.steps, mins, static_cast<int>(secs) - 60 * mins, static_cast<double>(sum.steps) / secs, ep_return,
            100.0 * ep_success, us.policy_loss, us.value_loss, us.entropy, us.approx_kl, us.clip_fraction,
            us.explained_variance, std_mean, eval_text.c_str());
        if (csv) {
            std::fprintf(csv, "%d,%lld,%.2f,%.1f,%.6g,%d,%.5f,%.1f,%.4f,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,", update,
                         sum.steps, secs, static_cast<double>(sum.steps) / secs, optimizer.lr,
                         static_cast<int>(ro.stats.episodes.size()), ep_return, ep_length, ep_success, us.policy_loss,
                         us.value_loss, us.entropy, us.approx_kl, us.clip_fraction, us.explained_variance, us.grad_norm,
                         std_mean);
            if (do_eval) std::fprintf(csv, "%.4f,%.4f,%.5f,%d\n", ev.success_rate, ev.mean_time_to_success, ev.mean_return, saved ? 1 : 0);
            else std::fprintf(csv, ",,,0\n");
            std::fflush(csv);
        }
        if (observer) observer(ck, sum);
    }
    if (csv) std::fclose(csv);
    sum.seconds = elapsed();
    return sum;
#undef RL_SAY
}

}  // namespace rl
