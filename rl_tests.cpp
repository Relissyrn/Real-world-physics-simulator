// =============================================================================
//  rl_tests.cpp  -  checks the from-scratch PPO in rl/ against independent maths
// =============================================================================
//  Build:  g++ -std=c++17 -O2 -msse2 -mfpmath=sse rl_tests.cpp -o rl_tests.exe
//  Run:    rl_tests.exe        (exit code 0 = all checks passed)
// =============================================================================
#include "rl/export.hpp"
#include "rl/train.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

using namespace rl;

namespace {

int gFailures = 0;

void result(bool ok, const char* name, const std::string& detail) {
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", name);
    if (!detail.empty()) std::printf("         %s\n", detail.c_str());
    if (!ok) ++gFailures;
}

std::string fmt(const char* f, double a = 0, double b = 0, double c = 0, double d = 0) {
    char buf[300];
    std::snprintf(buf, sizeof buf, f, a, b, c, d);
    return buf;
}

Mat randomMat(int r, int c, Rng& rng, double scale = 1.0) {
    Mat m(r, c);
    for (double& v : m.data) v = scale * rng.normal();
    return m;
}

// ---------------------------------------------------------------------------------
void testRng() {
    Rng a(42), b(42), c(43);
    bool same = true, differs = false;
    for (int i = 0; i < 1000; ++i) {
        const uint64_t x = a.next_u64(), y = b.next_u64(), z = c.next_u64();
        same    = same && x == y;
        differs = differs || x != z;
    }
    Rng    r(7);
    const int n = 1000000;
    double su = 0, su2 = 0, sn = 0, sn2 = 0, sn4 = 0;
    int    counts[10] = {};
    for (int i = 0; i < n; ++i) {
        const double u = r.uniform(), z = r.normal();
        su += u;
        su2 += u * u;
        sn += z;
        sn2 += z * z;
        sn4 += z * z * z * z;
        ++counts[r.below(10)];
    }
    const double mu = su / n, vu = su2 / n - mu * mu, mn = sn / n, vn = sn2 / n - mn * mn, kurt = sn4 / n;
    int worstBin = 0;
    for (int k : counts) worstBin = std::max(worstBin, std::abs(k - n / 10));
    const bool ok = same && differs && std::fabs(mu - 0.5) < 2e-3 && std::fabs(vu - 1.0 / 12) < 1e-3 && std::fabs(mn) < 4e-3 &&
                    std::fabs(vn - 1.0) < 5e-3 && std::fabs(kurt - 3.0) < 0.03 && worstBin < 1500;
    result(ok, "Random numbers: reproducible, uniform and normal moments",
           fmt("uniform mean %.4f var %.5f (0.5, 0.08333); normal mean %+.4f var %.4f", mu, vu, mn, vn) +
               fmt(" kurtosis %.3f (0, 1, 3)", kurt));
}

void testOrthogonalInit() {
    Rng    rng(3);
    double worst = 0.0;
    const int shapes[][2] = {{6, 64}, {64, 64}, {64, 2}, {64, 1}, {3, 5}};
    for (const auto& sh : shapes) {
        const int in = sh[0], out = sh[1];
        const double gain = 1.7;
        std::vector<double> w(static_cast<size_t>(in) * out);
        orthogonal_init(w.data(), in, out, gain, rng);
        auto W = [&](int j, int k) { return w[static_cast<size_t>(k) * out + j]; };  // torch's weight[j][k]
        // out >= in: the columns of weight are orthonormal (x gain), else its rows are.
        if (out >= in) {
            for (int k1 = 0; k1 < in; ++k1)
                for (int k2 = 0; k2 < in; ++k2) {
                    double s = 0;
                    for (int j = 0; j < out; ++j) s += W(j, k1) * W(j, k2);
                    worst = std::max(worst, std::fabs(s - (k1 == k2 ? gain * gain : 0.0)));
                }
        } else {
            for (int j1 = 0; j1 < out; ++j1)
                for (int j2 = 0; j2 < out; ++j2) {
                    double s = 0;
                    for (int k = 0; k < in; ++k) s += W(j1, k) * W(j2, k);
                    worst = std::max(worst, std::fabs(s - (j1 == j2 ? gain * gain : 0.0)));
                }
        }
    }
    result(worst < 1e-12, "Orthogonal initialisation gives orthonormal rows or columns (x gain)",
           fmt("5 shapes: max deviation from gain^2 I is %.1e", worst));
}

void testMlpGradient() {
    Rng                 rng(11);
    size_t              n   = 0;
    const Mlp           net = Mlp::make({5, 7, 6, 3}, n);
    std::vector<double> p(n);
    for (double& v : p) v = 0.5 * rng.normal();
    const Mat x = randomMat(9, 5, rng), c = randomMat(9, 3, rng);
    auto loss = [&](const std::vector<double>& q) {
        MlpCache cache;
        mlp_forward(net, q.data(), x, cache);
        double s = 0;
        for (size_t i = 0; i < c.data.size(); ++i) s += c.data[i] * cache.act.back().data[i];
        return s;
    };
    MlpCache cache;
    mlp_forward(net, p.data(), x, cache);
    std::vector<double> g(n, 0.0);
    mlp_backward(net, p.data(), cache, c, g.data());
    double worst = 0, scale = 0;
    for (size_t i = 0; i < n; ++i) {
        std::vector<double> q = p;
        const double        h = 1e-6;
        q[i] += h;
        const double fp = loss(q);
        q[i] -= 2 * h;
        const double fm = loss(q);
        const double num = (fp - fm) / (2 * h);
        worst = std::max(worst, std::fabs(num - g[i]));
        scale = std::max(scale, std::fabs(num));
    }
    result(worst / scale < 1e-7, "MLP back-propagation matches finite differences",
           fmt("5-7-6-3 tanh network, all %.0f parameters: max error %.1e of the largest gradient", static_cast<double>(n), worst / scale));
}

// A minibatch whose probability ratios fall both inside and outside the clip range.
Minibatch makeMinibatch(const ActorCritic& ac, int n, Rng& rng) {
    Minibatch mb;
    mb.obs = randomMat(n, ac.obs_dim(), rng);
    ActorCritic::Workspace ws;
    PolicyOutput           out;
    ac.get_action_and_value(mb.obs, rng, out, ws);
    mb.actions  = out.action;
    mb.old_logp = out.log_prob;
    for (double& l : mb.old_logp) l += 0.4 * rng.normal();  // ratios spread around 1
    mb.advantages.resize(static_cast<size_t>(n));
    mb.returns.resize(static_cast<size_t>(n));
    mb.old_values.resize(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        mb.advantages[static_cast<size_t>(i)] = rng.normal();
        mb.returns[static_cast<size_t>(i)]    = out.value[static_cast<size_t>(i)] + rng.normal();
        mb.old_values[static_cast<size_t>(i)] = out.value[static_cast<size_t>(i)] + 0.3 * rng.normal();
    }
    return mb;
}

void testPpoGradient() {
    for (int clipV = 0; clipV < 2; ++clipV) {
        Rng         rng(21 + clipV);
        ActorCritic ac(kObsDim, 2, {16, 12}, rng, -0.3);
        for (double& v : ac.params) v += 0.05 * rng.normal();  // move away from the special initial values
        const Minibatch mb = makeMinibatch(ac, 40, rng);
        Config          cfg;
        cfg.ent_coef   = 0.013;
        cfg.vf_coef    = 0.7;
        cfg.clip_vloss = clipV != 0;
        PpoScratch          scratch;
        std::vector<double> g;
        LossStats           stats;
        ppo_loss(ac, mb, cfg, &g, &stats, nullptr, scratch);

        double      worst = 0, scale = 0;
        ActorCritic probe = ac;
        for (size_t i = 0; i < ac.params.size(); ++i) {
            const double h = 1e-6;
            probe.params[i] = ac.params[i] + h;
            const double fp = ppo_loss(probe, mb, cfg, nullptr, nullptr, nullptr, scratch);
            probe.params[i] = ac.params[i] - h;
            const double fm = ppo_loss(probe, mb, cfg, nullptr, nullptr, nullptr, scratch);
            probe.params[i] = ac.params[i];
            const double num = (fp - fm) / (2 * h);
            worst = std::max(worst, std::fabs(num - g[i]));
            scale = std::max(scale, std::fabs(num));
        }
        // The same gradient with 4 threads, bit for bit.
        ThreadPool          pool(4);
        std::vector<double> g4;
        ppo_loss(ac, mb, cfg, &g4, nullptr, &pool, scratch);
        const bool sameThreads = g4 == g;
        char name[160];
        std::snprintf(name, sizeof name, "PPO loss gradient matches finite differences (%s value loss)",
                      clipV ? "clipped" : "plain");
        result(worst / scale < 1e-6 && stats.clip_fraction > 0.2 && stats.clip_fraction < 0.8 && sameThreads, name,
               fmt("all %.0f parameters (actor, log std, critic): max error %.1e of the largest gradient; %.0f%% of ratios clipped",
                   static_cast<double>(ac.params.size()), worst / scale, 100.0 * stats.clip_fraction) +
                   (sameThreads ? "; identical with 4 threads" : "; DIFFERS with 4 threads"));
    }
}

void testGaussianPolicy() {
    Rng         rng(5);
    ActorCritic ac(kObsDim, 2, {8}, rng);
    ac.params[ac.log_std_offset()]     = 0.3;
    ac.params[ac.log_std_offset() + 1] = -0.5;
    Mat obs(1, kObsDim);
    for (double& v : obs.data) v = rng.normal();
    ActorCritic::Workspace ws;
    Mat                    mean;
    ac.act(obs, mean, ws);
    const double sd[2] = {std::exp(0.3), std::exp(-0.5)};

    // Sample many actions for one observation: their mean and spread, and -E[log p] = entropy.
    const int n = 200000;
    Mat       many(n, kObsDim);
    for (int i = 0; i < n; ++i) std::copy(obs.row(0), obs.row(0) + kObsDim, many.row(i));
    PolicyOutput out;
    ac.get_action_and_value(many, rng, out, ws);
    double m[2] = {}, v[2] = {}, negLogp = 0, worstLogp = 0;
    for (int i = 0; i < n; ++i) {
        double manual = 0;
        for (int j = 0; j < 2; ++j) {
            const double a = out.action(i, j), z = (a - mean(0, j)) / sd[j];
            m[j] += a;
            v[j] += (a - mean(0, j)) * (a - mean(0, j));
            manual += -0.5 * z * z - std::log(sd[j]) - 0.5 * std::log(2 * kPi);
        }
        worstLogp = std::max(worstLogp, std::fabs(manual - out.log_prob[static_cast<size_t>(i)]));
        negLogp -= out.log_prob[static_cast<size_t>(i)];
    }
    const double entropy  = 0.3 - 0.5 + 2 * 0.5 * (1 + std::log(2 * kPi));
    const double errMean  = std::max(std::fabs(m[0] / n - mean(0, 0)) / sd[0], std::fabs(m[1] / n - mean(0, 1)) / sd[1]);
    const double errSd    = std::max(std::fabs(std::sqrt(v[0] / n) / sd[0] - 1), std::fabs(std::sqrt(v[1] / n) / sd[1] - 1));
    const double errEnt   = std::fabs(out.entropy[0] - entropy);
    const double errMcEnt = std::fabs(negLogp / n - entropy);
    result(worstLogp < 1e-12 && errEnt < 1e-12 && errMean < 0.01 && errSd < 0.01 && errMcEnt < 0.01,
           "Gaussian policy: samples, log-probabilities and entropy",
           fmt("log-prob error %.1e; sample mean off by %.4f sd, spread off by %.2f%%; entropy %.4f",
               worstLogp, errMean, 100 * errSd, entropy) + fmt(", Monte Carlo estimate %.4f", negLogp / n));
}

void testGae() {
    Rng       rng(9);
    const int T = 9, E = 3;
    const double gamma = 0.97, lam = 0.9;
    RolloutBuffer buf(T, E, 2, 1);
    std::vector<std::vector<double>> r(T, std::vector<double>(E)), v(T, std::vector<double>(E)), d(T, std::vector<double>(E));
    for (int t = 0; t < T; ++t) {
        Mat o(E, 2), a(E, 1);
        std::vector<double> lp(E, 0.0);
        for (int e = 0; e < E; ++e) {
            r[t][e] = rng.normal();
            v[t][e] = rng.normal();
            d[t][e] = (t > 0 && rng.uniform() < 0.25) ? 1.0 : 0.0;
        }
        buf.add(o, a, lp, r[t], d[t], v[t]);
    }
    std::vector<double> lastV(E), lastD(E);
    for (int e = 0; e < E; ++e) {
        lastV[e] = rng.normal();
        lastD[e] = e == 1 ? 1.0 : 0.0;
    }
    buf.compute_gae(lastV, lastD, gamma, lam);

    // Reference: A_t = sum_k (gamma lambda)^k delta_t+k, stopping at the end of the episode.
    double worst = 0, worstMc = 0;
    for (int e = 0; e < E; ++e) {
        auto nextDone  = [&](int t) { return t + 1 < T ? d[t + 1][e] : lastD[e]; };
        auto nextValue = [&](int t) { return t + 1 < T ? v[t + 1][e] : lastV[e]; };
        for (int t = 0; t < T; ++t) {
            double A = 0, w = 1;
            for (int k = t; k < T; ++k) {
                const double delta = r[k][e] + gamma * nextValue(k) * (1 - nextDone(k)) - v[k][e];
                A += w * delta;
                if (nextDone(k) != 0.0) break;
                w *= gamma * lam;
            }
            const size_t i = static_cast<size_t>(t * E + e);
            worst = std::max({worst, std::fabs(A - buf.advantages[i]), std::fabs(A + v[t][e] - buf.returns[i])});
        }
    }
    // lambda = 1: the returns are the plain discounted sums, bootstrapped at the end of the rollout.
    buf.compute_gae(lastV, lastD, gamma, 1.0);
    for (int e = 0; e < E; ++e)
        for (int t = 0; t < T; ++t) {
            double G = 0, w = 1;
            int    k = t;
            for (; k < T; ++k) {
                G += w * r[k][e];
                w *= gamma;
                if ((k + 1 < T ? d[k + 1][e] : lastD[e]) != 0.0) break;
            }
            if (k == T) G += w * lastV[e];  // the episode runs on past the rollout
            worstMc = std::max(worstMc, std::fabs(G - buf.returns[static_cast<size_t>(t * E + e)]));
        }
    result(worst < 1e-12 && worstMc < 1e-12, "GAE matches the explicit sums of TD errors",
           fmt("9 steps x 3 envs with random episode ends: max error %.1e; with lambda = 1 the returns are the "
               "discounted reward sums (error %.1e)", worst, worstMc));
}

void testRunningNorm() {
    Rng                 rng(4);
    RunningNorm         norm(3, 5.0);
    std::vector<double> all[3];
    const double        mu[3] = {2.0, -7.0, 0.1}, sd[3] = {0.5, 3.0, 0.01};
    for (int b = 0; b < 12; ++b) {
        Mat batch(1 + b * 7, 3);
        for (int i = 0; i < batch.rows; ++i)
            for (int j = 0; j < 3; ++j) {
                batch(i, j) = mu[j] + sd[j] * rng.normal();
                all[j].push_back(batch(i, j));
            }
        norm.update(batch);
    }
    // The exact combination of the prior (count 1e-4, mean 0, variance 1) with all the data.
    double worst = 0;
    for (int j = 0; j < 3; ++j) {
        const double N = static_cast<double>(all[j].size()), c0 = 1e-4;
        double       m = 0;
        for (double x : all[j]) m += x;
        m /= N;
        double v = 0;
        for (double x : all[j]) v += (x - m) * (x - m);
        v /= N;
        const double mean = N * m / (N + c0);
        const double var  = (c0 * 1.0 + N * v + c0 * N / (N + c0) * m * m) / (N + c0);
        worst = std::max({worst, std::fabs(norm.mean()[j] - mean) / sd[j], std::fabs(norm.var()[j] / var - 1)});
    }
    double in[3] = {mu[0] + sd[0], mu[1], mu[2] + 100 * sd[2]}, out[3];
    norm.normalize(in, out);
    const bool mapped = std::fabs(out[0] - 1) < 0.05 && std::fabs(out[1]) < 0.05 && out[2] == 5.0;  // the last is clipped
    result(worst < 1e-10 && mapped, "Running normaliser: batch updates equal the statistics of all the data",
           fmt("12 batches of different sizes: max relative error %.1e; normalise(mean + sd) = %.3f, far outliers clip at 5",
               worst, out[0]));
}

void testAdamAndClip() {
    // Three steps by hand.
    Adam opt;
    opt.lr = 0.1;
    std::vector<double> p = {1.0, -2.0}, ref = p, m(2, 0.0), v(2, 0.0);
    const double        grads[3][2] = {{0.5, -1.0}, {0.2, 3.0}, {-0.7, 0.1}};
    for (int t = 1; t <= 3; ++t) {
        std::vector<double> g = {grads[t - 1][0], grads[t - 1][1]};
        opt.step(p, g);
        for (int i = 0; i < 2; ++i) {
            m[i] = 0.9 * m[i] + 0.1 * g[i];
            v[i] = 0.999 * v[i] + 0.001 * g[i] * g[i];
            const double mh = m[i] / (1 - std::pow(0.9, t)), vh = v[i] / (1 - std::pow(0.999, t));
            ref[i] -= 0.1 * mh / (std::sqrt(vh) + 1e-5);
        }
    }
    const double errStep = std::max(std::fabs(p[0] - ref[0]), std::fabs(p[1] - ref[1]));
    // It minimises a badly scaled quadratic.
    Adam q;
    q.lr = 0.05;
    std::vector<double> x = {5.0, -3.0, 0.0}, g(3);
    const double        a[3] = {100.0, 1.0, 0.01}, b[3] = {1.0, 2.0, -1.0};
    for (int it = 0; it < 3000; ++it) {
        for (int i = 0; i < 3; ++i) g[i] = 2 * a[i] * (x[i] - b[i]);
        q.step(x, g);
    }
    const double errMin = std::max({std::fabs(x[0] - b[0]), std::fabs(x[1] - b[1]), std::fabs(x[2] - b[2])});
    // Gradient clipping.
    std::vector<double> c = {3.0, 4.0};
    const double        before = clip_grad_norm(c, 0.5);
    const double        after  = std::hypot(c[0], c[1]);
    std::vector<double> small  = {0.1, 0.2};
    clip_grad_norm(small, 0.5);
    const bool clipOk = std::fabs(before - 5) < 1e-12 && std::fabs(after - 0.5) < 1e-6 && small[0] == 0.1 && small[1] == 0.2;
    result(errStep < 1e-14 && errMin < 1e-3 && clipOk, "Adam and gradient-norm clipping",
           fmt("3 steps vs the formulas: error %.1e; quadratic with curvatures 100 / 1 / 0.01 solved to %.1e; "
               "norm 5 clipped to %.6f, small gradients untouched", errStep, errMin, after));
}

void testMinibatches() {
    RolloutBuffer buf(10, 7, 2, 1);
    for (int t = 0; t < 10; ++t) {
        Mat o(7, 2), a(7, 1);
        std::vector<double> lp(7), r(7), d(7), v(7);
        for (int e = 0; e < 7; ++e) {
            const double id = t * 7 + e;
            o(e, 0) = id;
            o(e, 1) = -id;
            a(e, 0) = 2 * id;
            lp[e] = r[e] = v[e] = id;
            d[e] = 0;
        }
        buf.add(o, a, lp, r, d, v);
    }
    std::vector<double> last(7, 0.0);
    buf.compute_gae(last, last, 0.9, 0.9);
    Rng              rng(1);
    std::vector<int> seen(70, 0);
    bool             consistent = true;
    int              batches = 0, sizes = 0;
    for (const Minibatch& mb : buf.minibatches(16, rng)) {
        ++batches;
        sizes += mb.size();
        for (int i = 0; i < mb.size(); ++i) {
            const int id = static_cast<int>(mb.obs(i, 0));
            ++seen[static_cast<size_t>(id)];
            consistent = consistent && mb.obs(i, 1) == -id && mb.actions(i, 0) == 2 * id &&
                         mb.old_logp[static_cast<size_t>(i)] == id && mb.old_values[static_cast<size_t>(i)] == id &&
                         mb.advantages[static_cast<size_t>(i)] == buf.advantages[static_cast<size_t>(id)];
        }
    }
    const bool once = std::all_of(seen.begin(), seen.end(), [](int k) { return k == 1; });
    result(once && consistent && batches == 5 && sizes == 70, "Minibatches cover every sample once, with matching fields",
           fmt("70 samples in minibatches of 16: %.0f minibatches, every sample exactly once", batches));
}

// ---------------------------------------------------------------------------------
void testEnvPhysics() {
    EnvConfig cfg;
    cfg.friction    = 0.002;
    cfg.air_density = dp::kSeaLevelAirDensity;
    cfg.rod1        = 0.3;
    // 1. With the motors off, the environment is exactly the simulator's physics.
    PendulumEnv env(cfg, 1);
    double      obs[kObsDim];
    dp::State   s0;
    s0.th1 = 2.0;
    s0.th2 = -1.0;
    s0.w1  = 0.5;
    env.reset_to(s0, obs);
    dp::Model model(cfg.params());
    dp::State ref = s0;
    const double zero[2] = {0.0, 0.0};
    const double h       = cfg.control_dt / 10;  // 10 RK4 steps per action, as the environment computes it
    for (int i = 0; i < 100; ++i) {
        env.step(zero, obs);
        for (int k = 0; k < 10; ++k) dp::step(model, ref, h, dp::Integrator::RK4);
    }
    const bool same = env.state().th1 == ref.th1 && env.state().th2 == ref.th2 && env.state().w1 == ref.w1 && env.state().w2 == ref.w2;

    // 2. The torques that balance gravity hold the arms still: the action reaches the right motors with the right sign.
    EnvConfig hold;
    hold.torque1 = 40.0;
    hold.torque2 = 20.0;
    PendulumEnv env2(hold, 1);
    dp::State   s;
    s.th1 = 0.7;
    s.th2 = -0.4;
    env2.reset_to(s, obs);
    const dp::Model    m2(hold.params());
    const double       g = hold.gravity;
    const double       elbow = m2.inertia(1).S * g * std::sin(s.th2);
    const double       shoulder = (m2.inertia(0).S + m2.inertia(1).m * m2.inertia(0).L) * g * std::sin(s.th1) + elbow;
    const double       action[2] = {shoulder / hold.torque1, elbow / hold.torque2};
    for (int i = 0; i < 50; ++i) env2.step(action, obs);
    const double drift = std::max(std::fabs(env2.state().th1 - s.th1), std::fabs(env2.state().th2 - s.th2));
    result(same && drift < 1e-9, "Environment runs the simulator's physics, motors act as intended",
           fmt("motors off: identical to dp::step to the last bit (friction, drag, rods); holding torques "
               "%.2f / %.2f N m keep the arms still for 1 s (drift %.1e rad)", shoulder, elbow, drift));
}

void testEnvEpisodes() {
    EnvConfig cfg;
    cfg.episode_seconds = 1.0;
    double obs[kObsDim];
    const double zero[2] = {0.0, 0.0};
    // Truncation at the time limit, not before.
    PendulumEnv env(cfg, 3);
    env.reset(obs);
    int        steps = 0;
    StepResult r;
    do {
        r = env.step(zero, obs);
        ++steps;
    } while (!r.terminated && !r.truncated);
    const bool truncation = steps == 50 && r.truncated && !r.terminated;
    // Termination by the cut-out.
    dp::State fast;
    fast.w1 = 25.0;
    env.reset_to(fast, obs);
    const StepResult cut = env.step(zero, obs);
    // Rewards: upright at rest earns w_height + w_upright per second, hanging at rest 0.
    dp::State up;
    up.th1 = up.th2 = dp::kPi;
    env.reset_to(up, obs);
    const StepResult top  = env.step(zero, obs);
    dp::State        down;
    env.reset_to(down, obs);
    const StepResult bottom = env.step(zero, obs);
    // Success: balanced exactly upright, it stays there (for the 2 s needed at least).
    EnvConfig longer = cfg;
    longer.episode_seconds = 3.0;
    PendulumEnv env3(longer, 3);
    env3.reset_to(up, obs);
    do r = env3.step(zero, obs);
    while (!r.truncated && !r.terminated);
    // Start states: 30% random, 30% near upright (the curriculum), the rest hanging.
    EnvConfig mix     = cfg;
    mix.random_start  = 0.3;
    mix.upright_start = 0.3;
    PendulumEnv starts(mix, 11);
    int         count[3] = {0, 0, 0};
    bool        inside   = true;
    const int   resets   = 3000;
    for (int i = 0; i < resets; ++i) {
        starts.reset(obs);
        const dp::State& s  = starts.state();
        const double     wm = std::max(std::fabs(s.w1), std::fabs(s.w2));
        if (std::max(std::fabs(from_upright(s.th1)), std::fabs(from_upright(s.th2))) <= mix.upright_noise && wm <= mix.upright_noise)
            ++count[2];
        else if (std::max(std::fabs(s.th1), std::fabs(s.th2)) <= mix.start_noise && wm <= mix.start_noise)
            ++count[0];
        else {
            ++count[1];
            inside = inside && wm <= mix.start_speed;
        }
    }
    const double share[3] = {count[0] / double(resets), count[1] / double(resets), count[2] / double(resets)};
    const bool   mixed    = inside && std::fabs(share[0] - 0.4) < 0.03 && std::fabs(share[1] - 0.3) < 0.03 &&
                       std::fabs(share[2] - 0.3) < 0.03;
    // Same seed, same start.
    PendulumEnv a(cfg, 77), b(cfg, 77);
    double      oa[kObsDim], ob[kObsDim];
    a.reset(oa);
    b.reset(ob);
    const bool reproducible = std::equal(oa, oa + kObsDim, ob);
    const bool ok = truncation && cut.terminated && !cut.truncated && std::fabs(top.reward - 0.02 * 2.0) < 1e-9 &&
                    std::fabs(bottom.reward) < 1e-9 && env3.success() && std::fabs(env3.time_to_success() - 0.02) < 1e-9 &&
                    reproducible && mixed;
    result(ok, "Episodes: time-limit truncation, cut-out termination, rewards, success, start states",
           fmt("1 s episode truncated after %.0f steps; 25 rad/s trips the cut-out; reward per step upright %.4f, hanging %.4f",
               steps, top.reward, bottom.reward) +
               fmt("; held upright from t = %.2f s counts as success", env3.time_to_success()) +
               fmt("; starts %.1f%% hanging, %.1f%% random, %.1f%% near upright (asked: 40 / 30 / 30)", 100.0 * share[0],
                   100.0 * share[1], 100.0 * share[2]));
}

// Balls and a delay of its own for every episode (ball-min/max, delay-min/max).
void testEnvVaries() {
    EnvConfig plain, cfg;
    cfg.ball_min  = 0.8;
    cfg.ball_max  = 1.8;
    cfg.delay_min = 0.02;
    cfg.delay_max = 0.08;
    double obs[kObsDim], want[kObsDim];
    // 1. Each ball and the delay are drawn evenly from their ranges, independently, and the starts stay the same.
    PendulumEnv env(cfg, 5), usual(plain, 5);
    const int   resets = 4000;
    int         late[6] = {0, 0, 0, 0, 0, 0};
    double      sum[2] = {0.0, 0.0}, both = 0.0;
    bool        inside = true, sameStarts = true, usualStays = true;
    for (int i = 0; i < resets; ++i) {
        env.seed(100 + static_cast<uint64_t>(i));
        usual.seed(100 + static_cast<uint64_t>(i));
        env.reset(obs);
        usual.reset(want);
        sameStarts = sameStarts && std::equal(obs, obs + kObsDim, want);
        usualStays = usualStays && usual.delay_steps() == 0 && usual.model().params().arm[0].bobMass == 1.0 &&
                     usual.model().params().arm[1].bobMass == 1.0;
        const double b1 = env.model().params().arm[0].bobMass, b2 = env.model().params().arm[1].bobMass;
        inside = inside && std::min(b1, b2) >= 0.8 && std::max(b1, b2) <= 1.8;
        sum[0] += b1 / resets;
        sum[1] += b2 / resets;
        both += (b1 - 1.3) * (b2 - 1.3) / resets;
        ++late[std::clamp(env.delay_steps(), 0, 5)];
    }
    bool even = late[0] == 0 && late[5] == 0;
    for (int d = 1; d <= 4; ++d) even = even && std::fabs(late[d] / double(resets) - 0.25) < 0.03;
    const double correlation = both / (1.0 / 12.0);
    const bool   drawn       = inside && even && std::fabs(sum[0] - 1.3) < 0.02 && std::fabs(sum[1] - 1.3) < 0.02 && std::fabs(correlation) < 0.05;
    // 2. The episode is the simulator's physics with these balls, and the controller sees the state of `delay` steps ago.
    const double           action[2] = {0.3, -0.2};
    bool                   physics = true, delayed = true;
    double                 off     = 0.0;  // the observation against observe() of that state: compilers may round a sine's last digit differently
    std::vector<dp::State> path;
    for (uint64_t seed = 1; seed <= 20; ++seed) {
        env.seed(seed);
        env.reset(obs);
        EnvConfig own = cfg;
        own.ball1     = env.model().params().arm[0].bobMass;
        own.ball2     = env.model().params().arm[1].bobMass;
        dp::Model model(own.params());
        model.setDrive(drive_for(own, action));
        path.assign(1, env.state());
        for (int k = 1; k <= 30; ++k) {
            env.step(action, obs);
            dp::State next = path.back();
            for (int j = 0; j < 10; ++j) dp::step(model, next, cfg.control_dt / 10, dp::Integrator::RK4);
            path.push_back(next);
            physics = physics && next.th1 == env.state().th1 && next.w2 == env.state().w2;
            const dp::State &then = path[static_cast<size_t>(std::max(0, k - env.delay_steps()))], &read = env.reading();
            delayed = delayed && read.th1 == then.th1 && read.th2 == then.th2 && read.w1 == then.w1 && read.w2 == then.w2;
            observe(then, want);
            for (int j = 0; j < kObsDim; ++j) off = std::max(off, std::fabs(obs[j] - want[j]));
        }
    }
    // 3. Settings that make no sense are refused.
    auto refused = [](std::initializer_list<std::string> args) {
        Config      c;
        std::string error;
        return !parse_args(c, args, error);
    };
    const bool strict = refused({"--ball-min", "1.5"}) && refused({"--ball-min", "0"}) && refused({"--delay-min", "0.04"}) &&
                        refused({"--delay-max", "-0.02"}) && refused({"--delay-max", "0.03"}) && !refused({"--ball-max", "1.5", "--delay-max", "0.06"});
    result(drawn && sameStarts && usualStays && physics && delayed && off < 1e-15 && strict, "Every episode can have its own balls and its own delay",
           fmt("4000 episodes: balls 0.8 to 1.8 times as heavy (mean %.2f and %.2f, correlation %.2f), each delay in %.0f%% or so",
               sum[0], sum[1], correlation, 100.0 * late[1] / resets) +
               "; the physics is the simulator's to the last bit, the starts do not change, and the policy sees exactly the old state" +
               fmt(" (its observation to %.0e)", off));
}

void testRolloutBootstrap() {
    // Episodes of 5 steps, 12 steps per rollout: truncations at steps 4 and 9 of every env.
    EnvConfig cfg;
    cfg.episode_seconds = 0.1;
    cfg.random_start    = 1.0;
    auto run = [&](double gamma, RolloutBuffer& buf, RolloutResult& res) {
        VecEnv      env(cfg, 3, 5);
        Rng         init(1), act(2);
        ActorCritic ac(kObsDim, 2, {8}, init);
        for (double& v : ac.params) v += 0.3 * init.normal();  // a critic with clearly non-zero values
        RunningNorm norm(kObsDim);
        env.reset();
        res = collect_rollout(env, ac, buf, 12, norm, gamma, act);
    };
    RolloutBuffer a(12, 3, kObsDim, 2), b(12, 3, kObsDim, 2);
    RolloutResult ra, rb;
    run(0.99, a, ra);
    run(0.0, b, rb);  // gamma = 0 removes the bootstrap bonus and nothing else
    bool ok = ra.stats.episodes.size() == 6;
    for (int t = 0; t < 12; ++t)
        for (int e = 0; e < 3; ++e) {
            const size_t i     = static_cast<size_t>(t * 3 + e);
            const bool   trunc = t == 4 || t == 9;
            const double diff  = a.rewards[i] - b.rewards[i];
            ok = ok && (trunc ? std::fabs(diff) > 1e-6 : diff == 0.0);
            ok = ok && a.dones[i] == ((t == 5 || t == 10) ? 1.0 : 0.0);
        }
    ok = ok && ra.last_done == std::vector<double>(3, 0.0);
    // A terminated episode gets no bootstrap: the cut-out trips on the first step.
    EnvConfig cut = cfg;
    cut.max_speed = 1e-9;
    cfg           = cut;
    RolloutBuffer c(12, 3, kObsDim, 2), d(12, 3, kObsDim, 2);
    RolloutResult rc, rd;
    run(0.99, c, rc);
    run(0.0, d, rd);
    ok = ok && c.rewards == d.rewards;
    result(ok, "Rollouts: truncated episodes bootstrap from their final observation, terminated ones do not",
           "time-limit ends get gamma V(final obs) added to their last reward, and only those; cut-outs get nothing; "
           "done flags mark each new episode's first observation");
}

void testCheckpoint() {
    Rng        rng(8);
    Checkpoint ck;
    ck.cfg.env.torque1   = 12.5;
    ck.cfg.env.actuation = Actuation::Elbow;
    ck.cfg.hidden        = {32, 16};
    ck.cfg.lr            = 1.2345678901234e-4;
    ck.cfg.out           = "x y/z.ckpt";
    ck.agent             = ActorCritic(kObsDim, 1, {32, 16}, rng, -0.7);
    ck.obs_norm          = RunningNorm(kObsDim, 7.0);
    ck.obs_norm.update(randomMat(50, kObsDim, rng, 3.0));
    ck.info = {123456, 30, 61.5, 0.95, 3.25, 17.5};
    const std::string bytes = checkpoint_bytes(ck);
    Checkpoint        back;
    std::string       error;
    const bool        loaded = checkpoint_from_bytes(bytes.data(), bytes.size(), back, error);
    bool same = loaded && back.agent.params == ck.agent.params && back.obs_norm.mean() == ck.obs_norm.mean() &&
                back.obs_norm.var() == ck.obs_norm.var() && back.obs_norm.count() == ck.obs_norm.count() &&
                back.obs_norm.clip() == 7.0 && config_to_text(back.cfg) == config_to_text(ck.cfg) &&
                back.info.global_step == 123456 && back.info.eval_time_to_success == 3.25 && back.agent.hidden() == ck.agent.hidden();
    // Damaged or cut-short files are refused.
    std::string bad = bytes;
    bad[bad.size() / 2] ^= 0x10;
    Checkpoint junk;
    const bool refusesDamage = !checkpoint_from_bytes(bad.data(), bad.size(), junk, error);
    const bool refusesShort  = !checkpoint_from_bytes(bytes.data(), bytes.size() - 100, junk, error);
    // Every option survives the text round trip; the command line parses.
    Config parsed;
    std::string err2;
    const bool args = parse_args(parsed, {"--gae_lambda", "0.9", "--total-steps=2e6", "--clip-vloss", "--hidden", "128,64",
                                          "--ent-coef", "-0", "--actuation", "shoulder"}, err2) &&
                      parsed.gae_lambda == 0.9 && parsed.total_steps == 2000000 && parsed.clip_vloss &&
                      parsed.hidden == std::vector<int>{128, 64} && parsed.env.actuation == Actuation::Shoulder;
    Config     bad1;
    const bool rejects = !parse_args(bad1, {"--gamma", "1.5"}, err2) && !parse_args(bad1, {"--no-such-thing", "1"}, err2);
    result(same && refusesDamage && refusesShort && args && rejects, "Checkpoints and options round-trip exactly",
           fmt("%.0f bytes: parameters, normaliser, configuration and record read back identical; a flipped bit or a "
               "cut-short file is refused; command-line options parse and bad ones are rejected", static_cast<double>(bytes.size())));
}

// PPO on a problem with a known answer: a contextual bandit whose best action is a linear
// function of the observation. The whole pipeline (sampling, GAE, update) must find it.
void testPpoLearns() {
    Config cfg;
    cfg.n_steps        = 64;
    cfg.n_envs         = 8;
    cfg.minibatch_size = 128;
    cfg.lr             = 1e-3;
    cfg.hidden         = {32, 32};
    Rng           rng(17), data(18), shuffle(19);
    ActorCritic   ac(kObsDim, 1, cfg.hidden, rng);
    Adam          opt;
    opt.lr = cfg.lr;
    RolloutBuffer buf(cfg.n_steps, cfg.n_envs, kObsDim, 1);
    auto best = [](const double* o) { return 0.8 * o[0] - 0.5 * o[3]; };
    const Mat test = randomMat(2000, kObsDim, data);
    auto error = [&]() {
        ActorCritic::Workspace ws;
        Mat                    a;
        ac.act(test, a, ws);
        double e = 0;
        for (int i = 0; i < test.rows; ++i) e += (a(i, 0) - best(test.row(i))) * (a(i, 0) - best(test.row(i)));
        return e / test.rows;
    };
    const double           before = error();
    ActorCritic::Workspace ws;
    PolicyOutput           out;
    ThreadPool             pool(4);
    for (int update = 0; update < 60; ++update) {
        buf.reset();
        for (int t = 0; t < cfg.n_steps; ++t) {
            const Mat obs = randomMat(cfg.n_envs, kObsDim, data);
            ac.get_action_and_value(obs, rng, out, ws);
            std::vector<double> reward(static_cast<size_t>(cfg.n_envs)), done(static_cast<size_t>(cfg.n_envs), 1.0);
            for (int e = 0; e < cfg.n_envs; ++e) {
                const double miss = out.action(e, 0) - best(obs.row(e));
                reward[static_cast<size_t>(e)] = -miss * miss;
            }
            buf.add(obs, out.action, out.log_prob, reward, done, out.value);
        }
        buf.compute_gae(std::vector<double>(static_cast<size_t>(cfg.n_envs), 0.0),
                        std::vector<double>(static_cast<size_t>(cfg.n_envs), 1.0), cfg.gamma, cfg.gae_lambda);
        ppo_update(ac, opt, buf, cfg, shuffle, &pool);
    }
    const double after = error();
    result(after < 0.05 * before, "PPO learns a task with a known answer",
           fmt("contextual bandit, best action 0.8 x0 - 0.5 x3: mean squared miss of the policy %.4f before, %.5f after "
               "60 updates", before, after));
}

// Training is reproducible and does not depend on the number of threads.
// The LQR balancer: its linear model, the Riccati solution and the closed loop.
void testLqrDesign() {
    bool        ok = true;
    std::string detail;
    for (Actuation act : {Actuation::Elbow, Actuation::Both}) {
        EnvConfig cfg;
        cfg.actuation = act;
        const Balancer b(cfg);
        const int      m = b.act_dim();
        ok = ok && b.ok();
        // 1. The linear model predicts a control step of the full physics (deviations of 1e-4).
        PendulumEnv env(cfg, 1);
        Rng         rng(5);
        double      worstLin = 0.0, obs[kObsDim];
        for (int n = 0; n < 100; ++n) {
            double x[4], u[kMaxAct] = {0.0, 0.0};
            for (double& v : x) v = 1e-4 * rng.uniform(-1.0, 1.0);
            for (int i = 0; i < m; ++i) u[i] = 1e-4 * rng.uniform(-1.0, 1.0);
            dp::State s;
            s.th1 = dp::kPi + x[0];
            s.th2 = dp::kPi + x[1];
            s.w1  = x[2];
            s.w2  = x[3];
            env.reset_to(s, obs);
            env.step(u, obs);
            const dp::State& e       = env.state();
            const double     next[4] = {from_upright(e.th1), from_upright(e.th2), e.w1, e.w2};
            double           err = 0.0, size = 0.0;
            for (int i = 0; i < 4; ++i) {
                double lin = 0.0;
                for (int j = 0; j < 4; ++j) lin += b.A()[i][j] * x[j];
                for (int a = 0; a < m; ++a) lin += b.B_columns()[a][i] * u[a];
                err  = std::max(err, std::fabs(lin - next[i]));
                size = std::max(size, std::fabs(next[i]));
            }
            worstLin = std::max(worstLin, err / size);
        }
        // 2. K = (R + B'PB)^-1 B'PA, and P = Q + A'PA - (B'PA)'K: residuals relative to P.
        const auto& A = b.A();
        const auto& P = b.P();
        const auto& K = b.K();
        double      PA[4][4] = {}, BPA[kMaxAct][4] = {}, PB[kMaxAct][4] = {}, pmax = 0.0, gainRes = 0.0, ricRes = 0.0;
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j) {
                pmax = std::max(pmax, std::fabs(P[i][j]));
                for (int k = 0; k < 4; ++k) PA[i][j] += P[i][k] * A[k][j];
            }
        for (int a = 0; a < m; ++a)
            for (int j = 0; j < 4; ++j)
                for (int k = 0; k < 4; ++k) {
                    BPA[a][j] += b.B_columns()[a][k] * PA[k][j];
                    PB[a][j] += P[j][k] * b.B_columns()[a][k];
                }
        for (int a = 0; a < m; ++a)
            for (int j = 0; j < 4; ++j) {
                double v = -BPA[a][j];
                for (int c = 0; c < m; ++c) {
                    double s = a == c ? b.R()[a] : 0.0;  // (R + B'PB)[a][c]
                    for (int k = 0; k < 4; ++k) s += b.B_columns()[a][k] * PB[c][k];
                    v += s * K[c][j];
                }
                gainRes = std::max(gainRes, std::fabs(v) / pmax);
            }
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j) {
                double v = (i == j ? b.Q()[i] : 0.0) - P[i][j];
                for (int k = 0; k < 4; ++k) v += A[k][i] * PA[k][j];
                for (int a = 0; a < m; ++a) v -= BPA[a][i] * K[a][j];
                ricRes = std::max(ricRes, std::fabs(v) / pmax);
            }
        // 3. The closed loop x' = (A - BK) x: 10 s of it shrink every state a millionfold.
        double decay = 0.0;
        for (int j = 0; j < 4; ++j) {
            double x[4] = {0.0, 0.0, 0.0, 0.0};
            x[j]        = 1.0;
            for (int t = 0; t < 500; ++t) {
                double y[4] = {0.0, 0.0, 0.0, 0.0};
                for (int i = 0; i < 4; ++i)
                    for (int k = 0; k < 4; ++k) {
                        double mik = A[i][k];
                        for (int a = 0; a < m; ++a) mik -= b.B_columns()[a][i] * K[a][k];
                        y[i] += mik * x[k];
                    }
                std::copy(y, y + 4, x);
            }
            for (double v : x) decay = std::max(decay, std::fabs(v));
        }
        ok = ok && worstLin < 1e-3 && gainRes < 1e-9 && ricRes < 1e-9 && decay < 1e-6;
        detail += fmt(act == Actuation::Elbow ? "elbow only: linear model error %.0e, gain residual %.0e, Riccati residual %.0e, closed loop after 10 s %.0e"
                                              : "; both motors: %.0e, %.0e, %.0e, %.0e",
                      worstLin, gainRes, ricRes, decay);
        if (act == Actuation::Elbow)
            detail += fmt("; gain %.1f %.1f %.1f %.1f N m per rad and rad/s", -K[0][0] * cfg.torque2, -K[0][1] * cfg.torque2,
                          -K[0][2] * cfg.torque2, -K[0][3] * cfg.torque2);
    }
    result(ok, "LQR design: linear model, Riccati equation and a stable closed loop", detail);
}

// The handover: inside the measured region the LQR balances the pendulum on its own;
// elsewhere the policy's actions reach the motors untouched.
void testLqrHandover() {
    EnvConfig cfg;
    cfg.actuation       = Actuation::Elbow;
    cfg.lqr_handover    = true;
    cfg.episode_seconds = 6.0;
    const double zero[kMaxAct] = {0.0, 0.0};
    double       obs[kObsDim], obs2[kObsDim];
    // The environment from s, with the network's action held at 0. True if the LQR drove the motors
    // throughout and balanced the pendulum; first: whether it took over at once.
    auto lqr_balances = [&](const EnvConfig& c, const dp::State& s, bool* first) {
        PendulumEnv env(c, 1);
        env.reset_to(s, obs);
        StepResult r = env.step(zero, obs);
        if (first) *first = env.lqr_in_control();
        while (!r.terminated && !r.truncated) r = env.step(zero, obs);
        return env.success() && env.upright_now() && env.lqr_fraction() == 1.0;
    };

    // 1. The region rule: states spread through the region V(x) <= c, x = sqrt(c r) L'^-1 z / |z|, P = LL'.
    EnvConfig region     = cfg;
    region.lqr_lookahead = 0.0;
    const auto  rb       = Balancer::for_task(region);
    const auto& P        = rb->P();
    double      L[4][4]  = {};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j <= i; ++j) {
            double v = P[i][j];
            for (int k = 0; k < j; ++k) v -= L[i][k] * L[j][k];
            L[i][j] = i == j ? std::sqrt(v) : v / L[j][j];
        }
    Rng rng(21);
    int balanced = 0, starts = 300;
    for (int n = 0; n < starts; ++n) {
        double z[4], norm = 0.0, x[4];
        for (double& v : z) {
            v = rng.normal();
            norm += v * v;
        }
        const double radius = std::sqrt(rb->threshold() * std::pow(rng.uniform(), 0.5));  // r^(1/4) in |x|: uniform in volume
        for (int i = 3; i >= 0; --i) {
            double v = z[i] / std::sqrt(norm);
            for (int k = i + 1; k < 4; ++k) v -= L[k][i] * x[k];
            x[i] = v / L[i][i];
        }
        dp::State s;
        s.th1 = dp::kPi + radius * x[0];
        s.th2 = dp::kPi + radius * x[1];
        s.w1  = radius * x[2];
        s.w2  = radius * x[3];
        balanced += lqr_balances(region, s, nullptr) ? 1 : 0;
    }
    double nearest, farthest;
    rb->reach_at_rest(nearest, farthest);

    // 2. The look-ahead rule: states near the top (both arms within 15 deg of upright, turning at up to
    //    1 rad/s). The LQR must take over exactly where its look-ahead says it catches the pendulum, and
    //    then balance it without letting go.
    const auto lb = Balancer::for_task(cfg);
    Rng        near(5);
    int        tried = 400, predicted = 0, agreed = 0, kept = 0, inRegion = 0;
    for (int n = 0; n < tried; ++n) {
        const double d = 15.0 * dp::kPi / 180.0;
        dp::State    s;
        s.th1 = dp::kPi + near.uniform(-d, d);
        s.th2 = dp::kPi + near.uniform(-d, d);
        s.w1  = near.uniform(-1.0, 1.0);
        s.w2  = near.uniform(-1.0, 1.0);
        const bool catches = lb->catches(s);
        bool       first   = false;
        const bool held    = lqr_balances(cfg, s, &first);
        predicted += catches ? 1 : 0;
        agreed += first == catches ? 1 : 0;
        kept += catches && held ? 1 : 0;
        inRegion += catches && rb->cost(s) <= rb->threshold() ? 1 : 0;
    }
    double lnear, lfar;
    lb->reach_at_rest(lnear, lfar);

    // 3. From hanging, with random actions, the policy alone drives: identical to an environment without handover.
    EnvConfig   off = cfg;
    off.lqr_handover = false;
    PendulumEnv with(cfg, 9), without(off, 9);
    with.reset(obs);
    without.reset(obs2);
    Rng  act(3);
    bool same = true;
    for (int k = 0; k < 250; ++k) {
        const double u[kMaxAct] = {act.uniform(-1.0, 1.0), 0.0};
        with.step(u, obs);
        without.step(u, obs2);
        same = same && !with.lqr_in_control() && std::equal(obs, obs + kObsDim, obs2);
    }
    const double deg = 180.0 / dp::kPi;
    result(balanced >= starts * 0.99 && agreed == tried && kept == predicted && predicted > 2 * inRegion && same,
           "LQR handover: it takes over where it catches the pendulum, the rest is the policy's",
           fmt("elbow only. Region rule: %.0f / %.0f states spread through the region balanced by the LQR alone", balanced, starts) +
               fmt(" (at rest it reaches %.1f to %.1f deg from upright).", nearest * deg, farthest * deg) +
               fmt(" Look-ahead rule: its look-ahead catches %.0f of %.0f states near the top", predicted, tried) +
               fmt(" (%.0f of them inside the region); the LQR's first decision matched it in %.0f / %.0f", inRegion, agreed, tried) +
               fmt(" and it balanced %.0f of the %.0f, holding on throughout", kept, predicted) +
               fmt(" (at rest it reaches %.1f to %.1f deg).", lnear * deg, lfar * deg) +
               " Away from the top the motors get the policy's actions, bit for bit as without handover");
}

// ---- Reading the exported files back, without other software ------------------------------------
namespace readback {

// Protocol buffers: the fields of one message.
struct PbField {
    int         field = 0, wire = 0;
    uint64_t    v = 0;  // varint or fixed32
    std::string bytes;  // length-delimited
};

bool pb_fields(const std::string& m, std::vector<PbField>& out) {
    size_t i      = 0;
    auto   varint = [&](uint64_t& v) {
        v = 0;
        for (int shift = 0; shift < 64 && i < m.size(); shift += 7) {
            const unsigned char c = static_cast<unsigned char>(m[i++]);
            v |= static_cast<uint64_t>(c & 0x7F) << shift;
            if (!(c & 0x80)) return true;
        }
        return false;
    };
    while (i < m.size()) {
        uint64_t key = 0;
        if (!varint(key)) return false;
        PbField f;
        f.field = static_cast<int>(key >> 3);
        f.wire  = static_cast<int>(key & 7);
        if (f.wire == 0) {
            if (!varint(f.v)) return false;
        } else if (f.wire == 2) {
            uint64_t n = 0;
            if (!varint(n) || n > m.size() - i) return false;
            f.bytes = m.substr(i, static_cast<size_t>(n));
            i += static_cast<size_t>(n);
        } else if (f.wire == 5) {
            if (m.size() - i < 4) return false;
            for (int k = 0; k < 4; ++k) f.v |= static_cast<uint64_t>(static_cast<unsigned char>(m[i + k])) << (8 * k);
            i += 4;
        } else {
            return false;  // the exporter writes no other wire types
        }
        out.push_back(f);
    }
    return true;
}

struct Tensor {
    std::vector<int64_t> dims;
    std::vector<float>   v;
};

// An ONNX model as the exporter writes it, run with float32 arithmetic as a runtime would.
struct OnnxModel {
    struct Node {
        std::string              op, out;
        std::vector<std::string> in;
        int64_t                  transB = 0;
    };
    int64_t                       ir_version = 0, opset = 0;
    std::vector<Node>             nodes;
    std::map<std::string, Tensor> init;
    std::vector<std::string>      inputs, outputs;

    bool parse(const std::string& bytes) {
        std::vector<PbField> model, graph;
        if (!pb_fields(bytes, model)) return false;
        for (const PbField& f : model) {
            if (f.field == 1) ir_version = static_cast<int64_t>(f.v);
            if (f.field == 7 && !pb_fields(f.bytes, graph)) return false;
            std::vector<PbField> set;
            if (f.field == 8 && pb_fields(f.bytes, set))
                for (const PbField& g : set)
                    if (g.field == 2) opset = static_cast<int64_t>(g.v);
        }
        for (const PbField& f : graph) {
            std::vector<PbField> sub;
            if (f.wire != 2 || !pb_fields(f.bytes, sub)) continue;
            if (f.field == 1) {  // NodeProto
                Node n;
                for (const PbField& g : sub) {
                    if (g.field == 1) n.in.push_back(g.bytes);
                    if (g.field == 2) n.out = g.bytes;
                    if (g.field == 4) n.op = g.bytes;
                    std::vector<PbField> attr;
                    if (g.field == 5 && pb_fields(g.bytes, attr)) {
                        std::string name;
                        int64_t     value = 0;
                        for (const PbField& a : attr) {
                            if (a.field == 1) name = a.bytes;
                            if (a.field == 3) value = static_cast<int64_t>(a.v);
                        }
                        if (name == "transB") n.transB = value;
                    }
                }
                nodes.push_back(n);
            } else if (f.field == 5) {  // TensorProto
                Tensor      t;
                std::string name, raw;
                for (const PbField& g : sub) {
                    if (g.field == 1) t.dims.push_back(static_cast<int64_t>(g.v));
                    if (g.field == 8) name = g.bytes;
                    if (g.field == 9) raw = g.bytes;
                }
                t.v.resize(raw.size() / 4);
                for (size_t k = 0; k < t.v.size(); ++k) {
                    uint32_t u = 0;
                    for (int b = 0; b < 4; ++b) u |= static_cast<uint32_t>(static_cast<unsigned char>(raw[4 * k + b])) << (8 * b);
                    std::memcpy(&t.v[k], &u, 4);
                }
                init[name] = t;
            } else if (f.field == 11 || f.field == 12) {  // ValueInfoProto: its name
                for (const PbField& g : sub)
                    if (g.field == 1) (f.field == 11 ? inputs : outputs).push_back(g.bytes);
            }
        }
        return !nodes.empty();
    }

    // Every tensor of the graph for a batch of observations ([n, 6]); none if the graph cannot be run.
    std::map<std::string, Tensor> run(const Tensor& observation) const {
        std::map<std::string, Tensor> t = init;
        t["observation"]                = observation;
        for (const Node& n : nodes) {
            std::vector<const Tensor*> in;
            for (const std::string& name : n.in) {
                const auto it = t.find(name);
                if (it == t.end() || it->second.v.empty()) return {};  // an input that nothing has made
                in.push_back(&it->second);
            }
            const size_t arity = n.op == "Tanh" ? 1 : n.op == "Sub" || n.op == "Div" ? 2 : 3;
            if (in.size() != arity) return {};
            const Tensor& a = *in[0];
            Tensor        y = a;
            if (n.op == "Sub" || n.op == "Div") {  // [n, d] with [d]
                const std::vector<float>& b = in[1]->v;
                if (a.dims.empty() || b.size() != static_cast<size_t>(a.dims.back())) return {};
                for (size_t k = 0; k < y.v.size(); ++k) y.v[k] = n.op == "Sub" ? a.v[k] - b[k % b.size()] : a.v[k] / b[k % b.size()];
            } else if (n.op == "Clip") {  // between two scalars
                if (in[1]->v.size() != 1 || in[2]->v.size() != 1) return {};
                for (float& v : y.v) v = std::min(std::max(v, in[1]->v[0]), in[2]->v[0]);
            } else if (n.op == "Tanh") {
                for (float& v : y.v) v = std::tanh(v);
            } else if (n.op == "Gemm" && n.transB == 1) {  // a [rows, k] times b [m, k]^T, plus c [m]
                const Tensor& b = *in[1];
                const Tensor& c = *in[2];
                if (a.dims.size() != 2 || b.dims.size() != 2 || a.dims[1] != b.dims[1] || c.v.size() != static_cast<size_t>(b.dims[0]) ||
                    a.v.size() != static_cast<size_t>(a.dims[0] * a.dims[1]) || b.v.size() != static_cast<size_t>(b.dims[0] * b.dims[1]))
                    return {};
                const int64_t rows = a.dims[0], k = a.dims[1], m = b.dims[0];
                y.dims             = {rows, m};
                y.v.assign(static_cast<size_t>(rows * m), 0.0f);
                for (int64_t r = 0; r < rows; ++r)
                    for (int64_t j = 0; j < m; ++j) {
                        float sum = c.v[static_cast<size_t>(j)];
                        for (int64_t q = 0; q < k; ++q) sum += a.v[static_cast<size_t>(r * k + q)] * b.v[static_cast<size_t>(j * k + q)];
                        y.v[static_cast<size_t>(r * m + j)] = sum;
                    }
            } else {
                return {};  // not an operator the exporter writes
            }
            t[n.out] = y;
        }
        return t;
    }
};

// JSON, parsed strictly (RFC 8259: no trailing commas, no comments, no NaN).
struct Json {
    enum Kind { Null, Bool, Number, String, Array, Object } kind = Null;
    bool                     b   = false;
    double                   num = 0.0;
    std::string              str;
    std::vector<std::string> keys;   // an object's member names
    std::vector<Json>        items;  // an array's elements, or an object's values
    const Json*              get(const std::string& k) const {
        for (size_t i = 0; i < keys.size(); ++i)
            if (keys[i] == k) return &items[i];
        return nullptr;
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string& s) : s_(s) {}
    bool parse(Json& out) {
        space();
        if (!value(out)) return false;
        space();
        return i_ == s_.size();
    }

private:
    const std::string& s_;
    size_t             i_ = 0;

    bool at(char c) const { return i_ < s_.size() && s_[i_] == c; }
    bool digit() const { return i_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[i_])); }
    void space() {
        while (at(' ') || at('\n') || at('\r') || at('\t')) ++i_;
    }
    bool word(const char* w) {
        const size_t n = std::strlen(w);
        if (s_.compare(i_, n, w) != 0) return false;
        i_ += n;
        return true;
    }
    bool string(std::string& out) {
        if (!at('"')) return false;
        for (++i_; i_ < s_.size() && s_[i_] != '"'; ++i_) {
            const char c = s_[i_];
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (++i_ >= s_.size()) return false;
            const char e = s_[i_];
            if (e == '"' || e == '\\' || e == '/') out += e;
            else if (e == 'n') out += '\n';
            else if (e == 't') out += '\t';
            else if (e == 'r') out += '\r';
            else if (e == 'b') out += '\b';
            else if (e == 'f') out += '\f';
            else if (e == 'u' && i_ + 4 < s_.size()) {
                const unsigned long code = std::strtoul(s_.substr(i_ + 1, 4).c_str(), nullptr, 16);
                if (code >= 0x80) return false;  // the exporter writes ASCII only
                out += static_cast<char>(code);
                i_ += 4;
            } else {
                return false;
            }
        }
        if (!at('"')) return false;
        ++i_;
        return true;
    }
    bool number(double& v) {
        const size_t start = i_;
        if (at('-')) ++i_;
        if (!digit()) return false;
        if (at('0')) ++i_;
        else
            while (digit()) ++i_;
        if (at('.')) {
            ++i_;
            if (!digit()) return false;
            while (digit()) ++i_;
        }
        if (at('e') || at('E')) {
            ++i_;
            if (at('+') || at('-')) ++i_;
            if (!digit()) return false;
            while (digit()) ++i_;
        }
        v = std::strtod(s_.substr(start, i_ - start).c_str(), nullptr);
        return true;
    }
    bool value(Json& v) {
        if (at('{') || at('[')) {
            const bool object = at('{');
            const char close  = object ? '}' : ']';
            v.kind            = object ? Json::Object : Json::Array;
            ++i_;
            space();
            if (at(close)) {
                ++i_;
                return true;
            }
            for (;;) {
                space();
                if (object) {
                    std::string key;
                    if (!string(key)) return false;
                    space();
                    if (!at(':')) return false;
                    ++i_;
                    space();
                    v.keys.push_back(key);
                }
                Json item;
                if (!value(item)) return false;
                v.items.push_back(std::move(item));
                space();
                if (at(',')) {
                    ++i_;
                    continue;
                }
                if (!at(close)) return false;
                ++i_;
                return true;
            }
        }
        if (at('"')) {
            v.kind = Json::String;
            return string(v.str);
        }
        if (word("true")) {
            v.kind = Json::Bool;
            v.b    = true;
            return true;
        }
        if (word("false")) {
            v.kind = Json::Bool;
            return true;
        }
        if (word("null")) return true;
        v.kind = Json::Number;
        return number(v.num);
    }
};

// The numbers of a JSON array of numbers, or of an array of such arrays (row by row).
std::vector<double> numbers(const Json* j) {
    std::vector<double> out;
    if (!j) return out;
    if (j->kind == Json::Number) out.push_back(j->num);
    for (const Json& item : j->items) {
        const std::vector<double> inner = numbers(&item);
        out.insert(out.end(), inner.begin(), inner.end());
    }
    return out;
}

// The shape of a JSON array of numbers ([n]) or of equal rows of numbers ([rows, columns]); empty otherwise.
std::vector<int> shape(const Json* j) {
    if (!j || j->kind != Json::Array) return {};
    const int n = static_cast<int>(j->items.size());
    if (std::all_of(j->items.begin(), j->items.end(), [](const Json& x) { return x.kind == Json::Number; })) return {n};
    const std::vector<int> row = shape(&j->items[0]);
    for (const Json& x : j->items)
        if (row.size() != 1 || shape(&x) != row) return {};
    return {n, row[0]};
}

}  // namespace readback

void testExport() {
    using namespace readback;
    // Two policies: both motors with no LQR, and the acrobot with the LQR handover.
    Rng        rng(17);
    Checkpoint both, acro;
    both.cfg.hidden = {7, 5};
    both.agent      = ActorCritic(kObsDim, 2, {7, 5}, rng, -0.4);
    for (double& p : both.agent.params) p += 0.3 * rng.normal();  // larger than the initial weights: a real test
    both.obs_norm = RunningNorm(kObsDim, 4.0);
    both.obs_norm.update(randomMat(64, kObsDim, rng, 2.0));
    both.info                = {1000, 3, 9.5, 0.5, 2.25, 4.75};
    acro                     = both;
    acro.cfg.env.actuation   = Actuation::Elbow;
    acro.cfg.env.lqr_handover = true;
    acro.agent               = ActorCritic(kObsDim, 1, {7, 5}, rng, -0.4);
    for (double& p : acro.agent.params) p += 0.3 * rng.normal();

    // Each file is checked on its own, against the policy itself rather than the exporter's helpers,
    // and a failure says which file is wrong and in what way.
    bool   onnxDecodes = true, onnxGraph = true, onnxParams = true, onnxRuns = true;
    bool   jsonParses = true, jsonParams = true, jsonNorm = true, jsonLqr = true, jsonExamples = true, jsonConfig = true;
    double worst     = 0.0;
    int    atClip    = 0;  // observation values the normaliser clips: the ONNX model's clip must be the policy's
    size_t onnxBytes = 0, jsonBytes = 0;
    auto   torch_name = [](bool actor, size_t l) { return (actor ? "actor_mean." : "critic.") + std::to_string(2 * l); };
    for (const Checkpoint* ck : {&both, &acro}) {
        const ActorCritic&     ac  = ck->agent;
        const int              act = ac.act_dim();
        ActorCritic::Workspace ws;

        // ONNX: the structure, every weight and bias to the last float32 bit, and the graph's outputs.
        const std::string bytes = policy_onnx(*ck, "test.ckpt");
        onnxBytes               = bytes.size();
        OnnxModel   m;
        std::string ops;
        onnxDecodes = m.parse(bytes) && onnxDecodes;
        for (const auto& n : m.nodes) ops += n.op + " ";
        onnxGraph = onnxGraph && m.ir_version == 7 && m.opset == 13 && m.inputs == std::vector<std::string>{"observation"} &&
                    m.outputs == std::vector<std::string>{"action", "value", "action_mean"} &&
                    ops == "Sub Div Clip Gemm Tanh Gemm Tanh Gemm Clip Gemm Tanh Gemm Tanh Gemm ";
        for (const auto* net : {&ac.actor_net(), &ac.critic_net()})
            for (size_t l = 0; l < net->layers.size(); ++l) {
                const Layer&      ly   = net->layers[l];
                const std::string name = torch_name(net == &ac.actor_net(), l);
                const auto        w    = m.init.find(name + ".weight");
                const auto        b    = m.init.find(name + ".bias");
                if (w == m.init.end() || b == m.init.end() || w->second.dims != std::vector<int64_t>{ly.out, ly.in} ||
                    b->second.dims != std::vector<int64_t>{ly.out} || w->second.v.size() != static_cast<size_t>(ly.out * ly.in) ||
                    b->second.v.size() != static_cast<size_t>(ly.out)) {
                    onnxParams = false;
                    continue;
                }
                for (int o = 0; o < ly.out; ++o) {
                    for (int i = 0; i < ly.in; ++i)  // the policy keeps input i into output o at w + i * out + o
                        onnxParams = onnxParams && w->second.v[static_cast<size_t>(o * ly.in + i)] ==
                                                       static_cast<float>(ac.params[ly.w + static_cast<size_t>(i * ly.out + o)]);
                    onnxParams = onnxParams && b->second.v[static_cast<size_t>(o)] == static_cast<float>(ac.params[ly.b + static_cast<size_t>(o)]);
                }
            }
        const int n = 64;
        Tensor    obs;
        obs.dims = {n, kObsDim};
        Mat cobs(n, kObsDim), nobs, mean;
        for (int r = 0; r < n; ++r) {
            dp::State s;
            s.th1 = rng.uniform(-dp::kPi, dp::kPi);
            s.th2 = rng.uniform(-dp::kPi, dp::kPi);
            s.w1  = rng.uniform(-12.0, 12.0);  // fast enough that some observations reach the normaliser's clip
            s.w2  = rng.uniform(-12.0, 12.0);
            observe(s, cobs.row(r));
            for (int j = 0; j < kObsDim; ++j) obs.v.push_back(static_cast<float>(cobs(r, j)));
        }
        std::vector<double> value;
        ck->obs_norm.normalize(cobs, nobs);
        for (const double x : nobs.data) atClip += std::fabs(x) == ck->obs_norm.clip();
        ac.act(nobs, mean, ws);
        ac.get_value(nobs, value, ws);
        const auto out   = m.run(obs);
        const auto sized = [&](const char* name, int width) {
            const auto it = out.find(name);
            return it != out.end() && it->second.v.size() == static_cast<size_t>(n * width);
        };
        if (!sized("action", act) || !sized("action_mean", act) || !sized("value", 1)) {
            onnxRuns = false;
        } else {
            for (int r = 0; r < n; ++r) {
                for (int j = 0; j < act; ++j) {
                    const double am = mean(r, j);
                    worst = std::max(worst, std::fabs(out.at("action_mean").v[static_cast<size_t>(r * act + j)] - am) / (1.0 + std::fabs(am)));
                    worst = std::max(worst, std::fabs(out.at("action").v[static_cast<size_t>(r * act + j)] - std::clamp(am, -1.0, 1.0)));
                }
                worst = std::max(worst, std::fabs(out.at("value").v[static_cast<size_t>(r)] - value[static_cast<size_t>(r)]) /
                                            (1.0 + std::fabs(value[static_cast<size_t>(r)])));
            }
        }

        // JSON: strict syntax, then every number against the policy itself.
        const std::string text = policy_json(*ck, "test.ckpt");
        jsonBytes              = text.size();
        Json        doc;
        JsonParser  parser(text);
        const Json* params = nullptr;
        if (!parser.parse(doc) || !(params = doc.get("parameters"))) {
            jsonParses = false;
            continue;
        }
        // Each parameter by its PyTorch name and shape: weight [out][in], as torch.nn.Linear keeps it.
        size_t layers = 0;
        for (const auto* net : {&ac.actor_net(), &ac.critic_net()})
            for (size_t l = 0; l < net->layers.size(); ++l, ++layers) {
                const Layer&        ly   = net->layers[l];
                const std::string   name = torch_name(net == &ac.actor_net(), l);
                std::vector<double> w, b;
                for (int o = 0; o < ly.out; ++o) {
                    for (int i = 0; i < ly.in; ++i) w.push_back(ac.params[ly.w + static_cast<size_t>(i * ly.out + o)]);
                    b.push_back(ac.params[ly.b + static_cast<size_t>(o)]);
                }
                const Json* jw = params->get(name + ".weight");
                const Json* jb = params->get(name + ".bias");
                jsonParams = jsonParams && shape(jw) == std::vector<int>{ly.out, ly.in} && numbers(jw) == w &&
                             shape(jb) == std::vector<int>{ly.out} && numbers(jb) == b;
            }
        const Json* logstd = params->get("actor_logstd");
        jsonParams = jsonParams && params->items.size() == 2 * layers + 1 && shape(logstd) == std::vector<int>{1, act} &&
                     numbers(logstd) == std::vector<double>(ac.log_std(), ac.log_std() + act);

        const Json* norm = doc.get("normalizer");
        jsonNorm = jsonNorm && norm && numbers(norm->get("mean")) == ck->obs_norm.mean() &&
                   numbers(norm->get("var")) == ck->obs_norm.var() &&
                   numbers(norm->get("count")) == std::vector<double>{ck->obs_norm.count()} &&
                   numbers(norm->get("epsilon")) == std::vector<double>{RunningNorm::epsilon()} &&
                   numbers(norm->get("clip")) == std::vector<double>{ck->obs_norm.clip()};

        const Json* config   = doc.get("config");
        const Json* handover = config ? config->get("lqr-handover") : nullptr;
        jsonConfig = jsonConfig && handover && handover->kind == Json::Bool && handover->b == ck->cfg.env.lqr_handover;

        // The LQR controller of a handover policy, and null for the others.
        const std::shared_ptr<const Balancer> lqr = ck->cfg.env.lqr_handover ? Balancer::for_task(ck->cfg.env) : nullptr;
        const Json*                           jl  = doc.get("lqr");
        if (lqr) {
            std::vector<double> K, P;
            for (int j = 0; j < act; ++j) K.insert(K.end(), lqr->K()[static_cast<size_t>(j)].begin(), lqr->K()[static_cast<size_t>(j)].end());
            for (const auto& row : lqr->P()) P.insert(P.end(), row.begin(), row.end());
            jsonLqr = jsonLqr && jl && jl->kind == Json::Object && shape(jl->get("K")) == std::vector<int>{act, 4} &&
                      numbers(jl->get("K")) == K && shape(jl->get("P")) == std::vector<int>{4, 4} && numbers(jl->get("P")) == P &&
                      numbers(jl->get("region_threshold")) == std::vector<double>{lqr->threshold()};
        } else {
            jsonLqr = jsonLqr && jl && jl->kind == Json::Null;
        }

        // The worked examples: the states every export uses, and what the policy (and its LQR) computes for them.
        const Json*                  examples = doc.get("examples");
        const std::vector<dp::State> states   = exported::example_states();
        jsonExamples = jsonExamples && examples && examples->items.size() == states.size();
        for (size_t e = 0; jsonExamples && e < states.size(); ++e) {
            const dp::State&    s  = states[e];
            const Json&         ex = examples->items[e];
            Mat                 o(1, kObsDim), no, am;
            std::vector<double> v, clipped;
            observe(s, o.row(0));
            ck->obs_norm.normalize(o, no);
            ac.act(no, am, ws);
            ac.get_value(no, v, ws);
            for (int j = 0; j < act; ++j) clipped.push_back(std::clamp(am(0, j), -1.0, 1.0));
            jsonExamples = numbers(ex.get("state")) == std::vector<double>{s.th1, s.th2, s.w1, s.w2} &&
                           numbers(ex.get("observation")) == std::vector<double>(o.row(0), o.row(0) + kObsDim) &&
                           numbers(ex.get("action_mean")) == std::vector<double>(am.row(0), am.row(0) + act) &&
                           numbers(ex.get("action")) == clipped && numbers(ex.get("value")) == v;
            if (jsonExamples && lqr) {
                double u[ActorCritic::kMaxActions] = {};
                lqr->act(s, u);
                jsonExamples = numbers(ex.get("lqr_cost")) == std::vector<double>{lqr->cost(s)} &&
                               numbers(ex.get("lqr_action")) == std::vector<double>(u, u + act);
            }
        }
    }

    std::string onnxWrong, jsonWrong;
    auto        wrong = [](std::string& list, bool ok, const std::string& what) {
        if (!ok) list += (list.empty() ? "" : "; ") + what;
    };
    wrong(onnxWrong, onnxDecodes, "it does not decode");
    wrong(onnxWrong, onnxGraph, "it is not the expected graph");
    wrong(onnxWrong, onnxParams, "its weights or biases are not the policy's");
    wrong(onnxWrong, onnxRuns, "it cannot be run");
    wrong(onnxWrong, worst < 1e-5, fmt("its outputs differ from the policy's by up to %.1e (allowed 1e-5)", worst));
    wrong(onnxWrong, atClip > 0, "(the test) no state reaches the normaliser's clip, so the clip goes unchecked");
    result(onnxWrong.empty(), "Export: the ONNX model computes the policy",
           onnxWrong.empty() ? fmt("both motors, and the elbow alone with the LQR: the file (%.0f bytes) decodes to the expected graph,"
                                   " every weight and bias is the float32 of the policy's, and run in float32 on 64 states each"
                                   " (%.0f observation values at the normaliser's clip) it gives the policy's actions and values to %.1e",
                                   static_cast<double>(onnxBytes), static_cast<double>(atClip), worst)
                             : "wrong: " + onnxWrong);
    wrong(jsonWrong, jsonParses, "it does not parse as strict JSON");
    wrong(jsonWrong, jsonParams, "the parameters are not the policy's");
    wrong(jsonWrong, jsonNorm, "the normaliser is not the policy's");
    wrong(jsonWrong, jsonLqr, "the LQR is not the policy's");
    wrong(jsonWrong, jsonExamples, "the worked examples are not what the policy computes");
    wrong(jsonWrong, jsonConfig, "the configuration is not the policy's");
    result(jsonWrong.empty(), "Export: the JSON file holds the policy exactly",
           jsonWrong.empty() ? fmt("the file (%.0f bytes) parses strictly, and every parameter by its PyTorch name and shape, the"
                                   " normaliser, the LQR and the %.0f worked examples read back bit for bit",
                                   static_cast<double>(jsonBytes), static_cast<double>(exported::example_states().size()))
                             : "wrong: " + jsonWrong);
}

void testDeterminism() {
    auto run = [](int threads) {
        Config cfg;
        cfg.n_envs         = 6;
        cfg.n_steps        = 50;
        cfg.minibatch_size = 100;
        cfg.epochs         = 3;
        cfg.hidden         = {16, 16};
        ThreadPool    pool(threads);
        VecEnv        env(cfg.env, cfg.n_envs, mix_seed(cfg.seed, 1));
        Rng           init(mix_seed(cfg.seed, 2)), act(mix_seed(cfg.seed, 3)), shuffle(mix_seed(cfg.seed, 4));
        ActorCritic   ac(kObsDim, 2, cfg.hidden, init);
        RunningNorm   norm(kObsDim);
        Adam          opt;
        RolloutBuffer buf(cfg.n_steps, cfg.n_envs, kObsDim, 2);
        ActorCritic::Workspace ws;
        std::vector<double>    lastV;
        env.reset();
        for (int u = 0; u < 3; ++u) {
            const RolloutResult ro = collect_rollout(env, ac, buf, cfg.n_steps, norm, cfg.gamma, act, &pool);
            ac.get_value(ro.last_obs, lastV, ws);
            buf.compute_gae(lastV, ro.last_done, cfg.gamma, cfg.gae_lambda);
            ppo_update(ac, opt, buf, cfg, shuffle, &pool);
        }
        return ac.params;
    };
    const std::vector<double> a = run(1), b = run(1), c = run(5);
    result(a == b && a == c, "Training is reproducible and independent of the thread count",
           "3 updates (rollouts, GAE, PPO epochs): the same seed gives bit-identical networks with 1 and with 5 threads");
}

// learning_check.cpp watches a training run through train()'s observer: that must not change the run.
void testTrainObserver() {
    namespace fs = std::filesystem;
    std::error_code   ignore;
    const std::string file = (fs::temp_directory_path(ignore) / "rl_tests_observer").string();
    Config            cfg;
    cfg.n_envs         = 4;
    cfg.n_steps        = 64;
    cfg.minibatch_size = 64;
    cfg.epochs         = 3;
    cfg.hidden         = {16, 16};
    cfg.total_steps    = 6 * 256;
    cfg.eval_every     = 6;  // so the file it saves is the network after the last update
    cfg.eval_episodes  = 2;
    cfg.threads        = 2;
    cfg.out            = file + ".ckpt";
    cfg.log            = file + ".csv";
    auto saved         = [&](const std::atomic<bool>* stop, const TrainObserver& observer) {
        Checkpoint  ck;
        std::string error;
        train(cfg, stop, nullptr, observer);
        const bool ok = load_checkpoint(cfg.out, ck, error);
        for (const char* ext : {".ckpt", ".ckpt.tmp", ".ckpt.bak", ".csv"}) fs::remove(file + ext, ignore);
        return ok ? ck.agent.params : std::vector<double>();
    };
    const std::vector<double>        alone = saved(nullptr, nullptr);
    std::vector<std::vector<double>> seen;
    bool                             inOrder = true;
    const std::vector<double>        watched = saved(nullptr, [&](const Checkpoint& now, const TrainSummary& run) {
        seen.push_back(now.agent.params);
        inOrder = inOrder && run.updates == static_cast<int>(seen.size()) && run.steps == 256 * run.updates;
        evaluate(now.agent, now.obs_norm, [&](uint64_t s) { return PendulumEnv(cfg.env, s); }, eval_seeds(2, 7), false);
    });
    const bool everyUpdate = inOrder && seen.size() == 6 && std::adjacent_find(seen.begin(), seen.end()) == seen.end();
    std::atomic<bool> stop{false};
    int               calls = 0;
    saved(&stop, [&](const Checkpoint&, const TrainSummary&) { stop = ++calls == 2; });
    result(!alone.empty() && watched == alone && everyUpdate && seen.back() == alone && calls == 2,
           "An observer sees the policy after every update of a training run, and changes nothing",
           "6 updates, seen in order, end with the same network bit for bit when the policy is tested after each; the "
           "observer can stop the run");
}

}  // namespace

int main() {
    std::printf("PPO checks\n");
    std::printf("==========\n");
    testRng();
    testOrthogonalInit();
    testMlpGradient();
    testPpoGradient();
    testGaussianPolicy();
    testGae();
    testRunningNorm();
    testAdamAndClip();
    testMinibatches();
    testEnvPhysics();
    testEnvEpisodes();
    testEnvVaries();
    testRolloutBootstrap();
    testCheckpoint();
    testPpoLearns();
    testLqrDesign();
    testLqrHandover();
    testExport();
    testDeterminism();
    testTrainObserver();
    std::printf("==========\n");
    if (gFailures == 0) std::printf("All checks passed.\n");
    else std::printf("%d check(s) FAILED.\n", gFailures);
    return gFailures == 0 ? 0 : 1;
}
