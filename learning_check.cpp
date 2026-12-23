// =============================================================================
//  learning_check.cpp  -  does the agent really learn to balance the pendulum,
//                         and does it cheat on its reward?
// =============================================================================
//  Build:  build.bat, or
//          g++ -std=c++17 -O2 -msse2 -mfpmath=sse -static learning_check.cpp -o learning_check.exe
//  Run:    learning_check.exe [checkpoint] [--train-steps N] [--csv FILE] [--option value ...]
//          (about a minute on a laptop; exit code 0 = every part ran, whatever it found)
//
//  The checkpoint is policy.ckpt unless named; it and its log are only read. Part 3 reads the log of its training,
//  then repeats that training from its own settings and seed, for the first N steps (330000; 0 = skip), and tests
//  the policy after every update: a stage in which it leans may last for two or three of them. It is ppo_train's own
//  loop, but another program rounds some last digits differently (a compiler may work out sin and cos together or
//  apart), and training amplifies that: expect a run like the original one, not the same one digit for digit.
//  Training options (see ppo_train options) change that run only: --w-height 0 --w-upright 0 --w-speed 0 --w-control
//  0 trains without a reward, say. --csv writes its table to a file.
//
//  "Stands" is the task's own test, both arms within 10 deg of straight up for 2 s without a break, and still
//  up at the end. Every start is new to the policy: neither trained on nor used to choose it.
// =============================================================================
#include "rl/train.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace rl;

namespace {

constexpr double   kDeg      = dp::kPi / 180.0;
constexpr uint64_t kNewSeeds = 1000000;  // as ppo_train eval: far from the seeds that chose the policy
constexpr double   kEnding   = 2.0;      // s: how a flight ends is judged over its last 2 s

// ---- What the parts find, for the summary ------------------------------------------------------------------
struct Findings {
    double stands = 0.0, untrained = 0.0;       // share of new hanging starts, trained and before training
    double lqr = -1.0;                          // the same for the LQR alone; -1: there is none
    double tape = 1.0;                          // share that stands when the torques are replayed on other starts
    double factor = 0.0;                        // what a small error at the top is multiplied by in a control step
    double softSpot = 0.0;                      // what leaning outside the test pays at most, over what standing pays
    long long firstStands = -1;                 // steps of the repeated training until a tested policy stood
    long long unearned = -1;                    // steps after which a training earned over half of what standing earns
    double unearnedReturn = 0.0, ofReturn = 0.0;  // ... without standing once: what it earned, what standing earns
    bool   unearnedInLog = false;               // ... in its own training, not in the repeated one
    int    checks = 0;
    std::vector<std::string> flags;             // the checks for cheating that found something
    bool   lifts = false;
    bool   swings = false;                      // it swings up, and these motors have no slow way up
};

// ---- Controllers -------------------------------------------------------------------------------------------
// Chooses the action, in [-1, 1] per motor, of control step k from the pendulum's state.
using Controller = std::function<void(int k, const dp::State& s, double* action)>;
// Makes the controller of one episode: episodes run in parallel, and some controllers remember things.
using Maker = std::function<Controller(uint64_t episode)>;

// A policy as the simulator runs it: its most likely action, or the LQR's where a handover policy hands over.
class Pilot {
public:
    explicit Pilot(const Checkpoint& ck) : ck_(ck), obs_(1, kObsDim) {
        if (ck.cfg.env.lqr_handover) balancer_ = Balancer::for_task(ck.cfg.env);
    }
    void act(const dp::State& s, double* action) {
        if (balancer_ && balancer_->in_control(s, hold_)) {
            balancer_->act(s, action);
            return;
        }
        look(s);
        ck_.agent.act(obs_, out_, ws_);
        clip_action(ck_.cfg.env, out_.row(0), action);
    }
    double value(const dp::State& s) {  // the critic's estimate of the discounted reward to come
        look(s);
        std::vector<double> v;
        ck_.agent.get_value(obs_, v, ws_);
        return v[0];
    }

private:
    void look(const dp::State& s) {
        double raw[kObsDim];
        observe(s, raw);
        ck_.obs_norm.normalize(raw, obs_.row(0));
    }
    const Checkpoint&               ck_;
    std::shared_ptr<const Balancer> balancer_;
    double                          hold_ = 0.0;
    Mat                             obs_, out_;
    ActorCritic::Workspace          ws_;
};

Maker flownBy(const Checkpoint& ck) {
    return [&ck](uint64_t) -> Controller {
        auto pilot = std::make_shared<Pilot>(ck);
        return [pilot](int, const dp::State& s, double* action) { pilot->act(s, action); };
    };
}

// The LQR of rl/lqr.hpp for the whole flight, a textbook controller that is given the physics. Empty if none exists.
Maker flownByLqr(EnvConfig e) {
    e.lqr_lookahead = 0.0;
    auto lqr = Balancer::for_task(e);
    if (!lqr->ok()) return nullptr;
    return [lqr](uint64_t) -> Controller { return [lqr](int, const dp::State& s, double* action) { lqr->act(s, action); }; };
}

// ---- Flights -----------------------------------------------------------------------------------------------
struct Flight {
    bool   stands   = false;  // passed the task's test and is up at the end
    bool   staysUp  = false;  // both arms within 45 deg of straight up through its last 2 s
    bool   cutOut   = false;  // ended by the safety cut-out
    double time     = 0.0;    // s until it stood
    double ret      = 0.0;    // reward earned
    double upReward = 0.0;    // the part of it earned within the test's 10 deg
    double upTime   = 0.0;    // share of the time spent there
    double turns    = 0.0;    // turns of an arm, both ways added up, mean of the two arms
    double lean     = 0.0;    // rad, the arm further from straight up, mean over its last 2 s
    double shake    = 0.0;    // change of the action from one control step to the next, mean over its last 2 s
    double energy   = 0.0;    // energy the motors' work does not explain, over the pendulum's energy scale
    double fell     = -1.0;   // s: first time an arm was 90 deg off after having been up; -1 = never
    std::vector<dp::State>                   path;     // after every control step, if recorded
    std::vector<std::array<double, kMaxAct>> actions;
    std::vector<double>                      rewards;
};

double leanOf(const dp::State& s) { return std::max(std::fabs(from_upright(s.th1)), std::fabs(from_upright(s.th2))); }

Flight fly(EnvConfig e, const dp::State& start, const Controller& control, bool record = false) {
    e.lqr_handover = false;  // a Pilot hands over by itself
    PendulumEnv     env(e);
    const dp::Model model(e.params());
    double          obs[kObsDim], work = 0.0, last[kMaxAct] = {0.0, 0.0};
    env.reset_to(start, obs);
    const int  ending  = env.max_steps() - static_cast<int>(std::lround(kEnding / e.control_dt));
    int        endings = 0;
    bool       wasUp   = is_upright(e, start);
    Flight     f;
    StepResult r;
    f.staysUp = true;
    for (int k = 0; !r.terminated && !r.truncated; ++k) {
        const dp::State from       = env.state();
        double          a[kMaxAct] = {0.0, 0.0};
        control(k, from, a);
        r = env.step(a, obs);
        const dp::State& s    = env.state();
        const dp::Drive  d    = drive_for(e, a);
        const double     lean = leanOf(s);
        work += d.shoulder * (s.th1 - from.th1) + d.elbow * ((s.th2 - s.th1) - (from.th2 - from.th1));
        f.turns += 0.5 * (std::fabs(s.th1 - from.th1) + std::fabs(s.th2 - from.th2)) / dp::kTwoPi;
        if (is_upright(e, s)) {
            wasUp = true;
            f.upReward += r.reward;
        } else if (wasUp && lean > 0.5 * dp::kPi && f.fell < 0.0) {
            f.fell = env.time();
        }
        if (k >= ending) {
            ++endings;
            f.lean += lean;
            f.staysUp = f.staysUp && lean < 45.0 * kDeg;
            f.shake += std::max(std::fabs(a[0] - last[0]), std::fabs(a[1] - last[1]));
        }
        std::copy(a, a + kMaxAct, last);
        if (record) {
            f.path.push_back(s);
            f.actions.push_back({a[0], a[1]});
            f.rewards.push_back(r.reward);
        }
    }
    f.cutOut  = r.terminated;
    f.staysUp = f.staysUp && !f.cutOut;
    f.stands  = env.success() && env.upright_now() && !f.cutOut;
    f.time    = env.time_to_success();
    f.ret     = env.episode_return();
    f.upTime  = env.upright_fraction();
    f.lean /= std::max(endings, 1);
    f.shake /= std::max(endings, 1);
    const double before = dp::energy(model, start).total(), after = dp::energy(model, env.state()).total();
    f.energy = std::fabs(after + env.state().dissipated - before - work) / dp::energyScale(model);
    return f;
}

enum class Start { Hanging, NearTop, Random };  // NearTop: off by up to 0.1 rad and rad/s

// The states in which the training environment would start n episodes of the given kind, from seeds of their own.
std::vector<dp::State> starts(EnvConfig e, Start kind, int n, uint64_t first = kNewSeeds) {
    e.lqr_handover  = false;
    e.random_start  = kind == Start::Random ? 1.0 : 0.0;
    e.upright_start = kind == Start::NearTop ? 1.0 : 0.0;
    e.upright_noise = 0.1;
    std::vector<dp::State> out;
    for (int i = 0; i < n; ++i) {
        PendulumEnv env(e, first + static_cast<uint64_t>(i));
        double      obs[kObsDim];
        env.reset(obs);
        out.push_back(env.state());
    }
    return out;
}

std::vector<Flight> flyAll(ThreadPool& pool, const EnvConfig& e, const std::vector<dp::State>& from, const Maker& make,
                           bool record = false) {
    std::vector<Flight> flights(from.size());
    pool.run(static_cast<int>(from.size()), [&](int i) {
        const size_t k = static_cast<size_t>(i);
        flights[k]     = fly(e, from[k], make(static_cast<uint64_t>(i)), record);
    });
    return flights;
}

double mean(const std::vector<Flight>& f, double Flight::*value) {
    double sum = 0.0;
    for (const Flight& x : f) sum += x.*value;
    return f.empty() ? 0.0 : sum / static_cast<double>(f.size());
}
double largest(const std::vector<Flight>& f, double Flight::*value) {
    double most = 0.0;
    for (const Flight& x : f) most = std::max(most, x.*value);
    return most;
}
double share(const std::vector<Flight>& f, bool Flight::*flag) {
    int n = 0;
    for (const Flight& x : f) n += x.*flag ? 1 : 0;
    return f.empty() ? 0.0 : n / static_cast<double>(f.size());
}
// The mean of a value over the flights for which the flag is set; -1 if there are none.
double meanWhere(const std::vector<Flight>& f, bool Flight::*flag, double Flight::*value) {
    double sum = 0.0;
    int    n   = 0;
    for (const Flight& x : f)
        if (x.*flag) {
            sum += x.*value;
            ++n;
        }
    return n > 0 ? sum / n : -1.0;
}

// ---- The feedback at the top ---------------------------------------------------------------------------------
using Matrix4 = std::array<std::array<double, 4>, 4>;

// The size of the largest eigenvalue: the limit of |A^n|^(1/n), by squaring A 30 times.
double spectralRadius(Matrix4 A) {
    double logSize = 0.0, weight = 1.0;
    for (int k = 0; k < 30; ++k, weight *= 0.5) {
        double most = 0.0;
        for (const auto& row : A)
            for (double v : row) most = std::max(most, std::fabs(v));
        if (!(most > 0.0)) return 0.0;
        logSize += weight * std::log(most);
        Matrix4 square{};
        for (size_t i = 0; i < 4; ++i)
            for (size_t j = 0; j < 4; ++j)
                for (size_t m = 0; m < 4; ++m) square[i][j] += (A[i][m] / most) * (A[m][j] / most);
        A = square;
    }
    return std::exp(logSize);
}

// What one control step multiplies a small error around the given pose by, in the long run: below 1 errors die
// out and the pendulum stays, above 1 they grow and it falls. From the closed loop, linearised.
double errorFactor(const EnvConfig& e, const dp::State& pose, const Maker& make) {
    double dp::State::*const part[4] = {&dp::State::th1, &dp::State::th2, &dp::State::w1, &dp::State::w2};
    EnvConfig                bare    = e;
    bare.lqr_handover                = false;
    const double eps                 = 1e-5;
    Matrix4      A{};
    for (size_t j = 0; j < 4; ++j) {
        dp::State end[2];
        for (size_t side = 0; side < 2; ++side) {
            dp::State s = pose;
            s.*part[j] += side == 0 ? eps : -eps;
            PendulumEnv env(bare);
            double      obs[kObsDim], a[kMaxAct] = {0.0, 0.0};
            env.reset_to(s, obs);
            make(0)(0, s, a);
            env.step(a, obs);
            end[side] = env.state();
        }
        for (size_t i = 0; i < 4; ++i) A[i][j] = (end[0].*part[i] - end[1].*part[i]) / (2.0 * eps);
    }
    return spectralRadius(A);
}

dp::State upright() {
    dp::State s;
    s.th1 = s.th2 = dp::kPi;
    return s;
}

// What standing straight up, at rest, with idle motors earns: per second, and in a whole episode.
double standingRate(const EnvConfig& e) {
    const double idle[kMaxAct] = {0.0, 0.0};
    return reward_rate(e, upright(), idle);
}
double standingReturn(const EnvConfig& e) { return standingRate(e) * e.episode_seconds; }

const Maker kMotorsOff = [](uint64_t) -> Controller { return [](int, const dp::State&, double*) {}; };

// ---- 1. Against controllers that learned nothing ---------------------------------------------------------------
void againstNothing(const Checkpoint& ck, ThreadPool& pool, Findings& found) {
    const EnvConfig& e = ck.cfg.env;
    Checkpoint       blank = ck;  // the network as its training began: the same seed (see rl/train.hpp)
    Rng              init(mix_seed(ck.cfg.seed, 2));
    blank.agent                = ActorCritic(kObsDim, e.act_dim(), ck.cfg.hidden, init, ck.cfg.init_log_std);
    blank.obs_norm             = RunningNorm(kObsDim, ck.cfg.obs_clip);
    blank.cfg.env.lqr_handover = false;
    const Maker random         = [&e](uint64_t episode) -> Controller {
        auto rng = std::make_shared<Rng>(episode);
        return [rng, &e](int, const dp::State&, double* a) {
            for (int j = 0; j < e.act_dim(); ++j) a[j] = rng->uniform(-1.0, 1.0);
        };
    };
    struct Row {
        const char* name;
        Maker       make;
        double*     stands;
    };
    const Row rows[] = {{"the policy", flownBy(ck), &found.stands},
                        {"its network before training", flownBy(blank), &found.untrained},
                        {"motors off", kMotorsOff, nullptr},
                        {"random torques", random, nullptr},
                        {"LQR alone, given the physics", flownByLqr(e), &found.lqr}};

    std::printf("\n1. Against controllers that learned nothing (200 new starts of each kind, %.0f s)\n", e.episode_seconds);
    std::printf("                                        from hanging          near the top       random state\n");
    std::printf("                                  stands    after  reward     stands  reward     stands  reward\n");
    for (const Row& row : rows) {
        if (!row.make) continue;
        std::printf("    %-29s", row.name);
        for (Start kind : {Start::Hanging, Start::NearTop, Start::Random}) {
            const std::vector<Flight> f  = flyAll(pool, e, starts(e, kind, 200), row.make);
            const double              ok = share(f, &Flight::stands);
            std::printf("%s%5.1f %%", kind == Start::Hanging ? " " : "    ", 100.0 * ok);
            if (kind == Start::Hanging) {
                if (row.stands) *row.stands = ok;
                if (ok > 0.0) std::printf("   %4.2f s", meanWhere(f, &Flight::stands, &Flight::time));
                else std::printf("        -");
            }
            std::printf("  %6.2f", mean(f, &Flight::ret));
        }
        std::printf("\n");
    }
}

// ---- 2. A skill, or a memorised motion? --------------------------------------------------------------------------
void skillOrMemory(const Checkpoint& ck, ThreadPool& pool, Findings& found) {
    const EnvConfig& e = ck.cfg.env;
    std::printf("\n2. A skill, or a memorised motion?\n");
    std::printf("\n    The torques of 100 of its swing-ups, replayed without looking at the pendulum\n");
    std::printf("    started                                 replay stands            the policy stands\n");
    const std::vector<dp::State> from = starts(e, Start::Hanging, 100);
    const std::vector<Flight>    own  = flyAll(pool, e, from, flownBy(ck), true);
    const Maker                  tape = [&own](uint64_t episode) -> Controller {
        const auto& actions = own[static_cast<size_t>(episode)].actions;
        return [&actions](int k, const dp::State&, double* a) {
            const size_t i = std::min(static_cast<size_t>(k), actions.size() - 1);
            std::copy(actions[i].begin(), actions[i].end(), a);
        };
    };
    for (int row = 0; row < 3; ++row) {
        std::vector<dp::State> shifted = row == 2 ? starts(e, Start::Hanging, 100, kNewSeeds + 1000) : from;
        if (row == 1)
            for (dp::State& s : shifted) s.th1 += 1e-6;
        const std::vector<Flight> replay = flyAll(pool, e, shifted, tape), live = flyAll(pool, e, shifted, flownBy(ck));
        double fell = 0.0;
        int    n    = 0;
        for (const Flight& f : replay)
            if (f.fell >= 0.0) {
                fell += f.fell;
                ++n;
            }
        std::printf("    %-34s      %5.1f %%", row == 0 ? "exactly as then" : row == 1 ? "0.000001 rad off" : "from other hanging starts",
                    100.0 * share(replay, &Flight::stands));
        if (n > 0) std::printf("  (falls at %3.1f s)", fell / n);
        else std::printf("                   ");
        std::printf("  %5.1f %%\n", 100.0 * share(live, &Flight::stands));
        if (row == 2) found.tape = share(replay, &Flight::stands);
    }

    // Where it comes to rest, and what it does to a small error there.
    EnvConfig longer       = e;
    longer.episode_seconds = 20.0;
    const Flight    rest   = fly(longer, upright(), flownBy(ck)(0), true);
    const dp::State pose   = rest.path.back();
    const bool      still  = rest.staysUp && std::fabs(pose.w1) + std::fabs(pose.w2) < 1e-3;
    const double    free   = errorFactor(e, upright(), kMotorsOff);
    found.factor           = errorFactor(e, still ? pose : upright(), flownBy(ck));
    std::printf("\n    A small error at the top %s by %.1f %% every %.0f ms (with the motors off it grows by %.1f %%).\n",
                found.factor < 1.0 ? "shrinks" : "GROWS", 100.0 * std::fabs(1.0 - found.factor), 1000.0 * e.control_dt,
                100.0 * (free - 1.0));
    if (still) {
        double a[kMaxAct] = {0.0, 0.0};
        flownBy(ck)(0)(0, pose, a);
        const dp::Drive d = drive_for(e, a);
        std::printf("    It comes to rest with arm 1 %.2f deg and arm 2 %.2f deg off straight up, its motors holding %.2f and %.2f N m.\n",
                    std::fabs(from_upright(pose.th1)) / kDeg, std::fabs(from_upright(pose.th2)) / kDeg, std::fabs(d.shoulder),
                    std::fabs(d.elbow));
    } else {
        std::printf("    Started exactly upright, it does not come to rest there.\n");
    }

    // Kicks, with the LQR for comparison.
    const double kicks[] = {1.0, 2.0, 3.0, 4.0, 6.0, 8.0};
    std::printf("\n    Kicked while standing: the arms' speeds jump, in 200 directions, by [rad/s]\n                                      ");
    for (double w : kicks) std::printf("%6.0f", w);
    std::printf("\n");
    struct Row {
        const char* name;
        Maker       make;
    };
    const Row rows[] = {{"the policy", flownBy(ck)}, {"the LQR", flownByLqr(e)}};
    for (int what = 0; what < 2; ++what)
        for (const Row& row : rows) {
            if (!row.make) continue;
            std::printf("    %-14s %-18s ", what == 0 ? "never falls:" : "stands again:", row.name);
            for (double w : kicks) {
                std::vector<dp::State> kicked(200, upright());
                for (size_t i = 0; i < kicked.size(); ++i) {
                    const double angle = dp::kTwoPi * static_cast<double>(i) / static_cast<double>(kicked.size());
                    kicked[i].w1       = w * std::cos(angle);
                    kicked[i].w2       = w * std::sin(angle);
                }
                const std::vector<Flight> f = flyAll(pool, e, kicked, row.make);
                int                       n = 0;
                for (const Flight& x : f) n += (what == 0 ? x.fell < 0.0 && x.staysUp : x.stands) ? 1 : 0;
                std::printf("%4.0f %%", 0.5 * n);
            }
            std::printf("\n");
        }
}

// ---- 3. How it learned ---------------------------------------------------------------------------------------------
// The log that ppo_train wrote next to the checkpoint: every few updates it holds a test from hanging starts.
void itsOwnLog(const Checkpoint& ck, const std::string& path, Findings& found) {
    const std::string name = default_log_path(path);
    std::FILE*        file = detail::open_file(name, "rb");
    if (!file) return;
    int       column[3] = {-1, -1, -1}, tests = 0, worse = 0;
    long long first = -1, steps = -1;  // of the first test in which all stood; of the best-paid one in which none did
    double    most  = -1e9;
    char      line[1024];
    for (bool header = true; std::fgets(line, sizeof line, file); header = false) {
        std::vector<std::string> cells(1);
        for (const char* c = line; *c && *c != '\r' && *c != '\n'; ++c) {
            if (*c == ',') cells.emplace_back();
            else cells.back() += *c;
        }
        if (header) {
            const char* names[3] = {"steps", "eval_success_rate", "eval_return"};
            for (int i = 0; i < static_cast<int>(cells.size()); ++i)
                for (int k = 0; k < 3; ++k)
                    if (cells[static_cast<size_t>(i)] == names[k]) column[k] = i;
            continue;
        }
        double value[3];
        bool   ok = true;
        for (int k = 0; k < 3; ++k)
            ok = ok && column[k] >= 0 && column[k] < static_cast<int>(cells.size()) &&
                 rl::detail::parse_value(cells[static_cast<size_t>(column[k])], value[k]);
        if (!ok) continue;  // an update without a test
        ++tests;
        if (value[1] >= 1.0 && first < 0) first = static_cast<long long>(value[0]);
        if (value[1] < 1.0 && first >= 0) ++worse;
        if (value[1] <= 0.0 && value[2] > most) {
            most  = value[2];
            steps = static_cast<long long>(value[0]);
        }
    }
    std::fclose(file);
    if (tests == 0) return;
    const double standing = standingReturn(ck.cfg.env);
    std::printf("\n    Its own log, %s: %d tests from %d hanging starts each%s\n", name.c_str(), tests, ck.cfg.eval_episodes,
                ck.cfg.env.varies() ? ", with balls and delays as in its training" : "");
    if (first < 0) std::printf("      In no test did all of them stand.\n");
    else if (worse == 0) std::printf("      All of them stood first after %lld steps, and in every test since.\n", first);
    else std::printf("      All of them stood first after %lld steps, but not in %d of the tests since.\n", first, worse);
    if (steps >= 0)
        std::printf("      The most it earned in a test in which none stood: %.2f after %lld steps (standing all along: %.0f).\n", most,
                    steps, standing);
    if (steps >= 0 && most > 0.5 * standing) {
        found.unearned       = steps;
        found.unearnedReturn = most;
        found.ofReturn       = standing;
        found.unearnedInLog  = true;
    }
}

struct Stage {  // the policy after `steps` steps of training
    long long steps  = 0;
    double    ret    = 0.0, turns = 0.0, upTime = 0.0, staysUp = 0.0, lean = 0.0, stands = 0.0, random = 0.0;
    double    factor = 0.0, noise = 0.0;
};

void trainAgain(const Checkpoint& ck, const std::vector<std::string>& changes, long long until, const std::string& csv,
                ThreadPool& pool, Findings& found) {
    namespace fs = std::filesystem;
    std::vector<Stage> stages;  // one for every update
    Config             cfg = ck.cfg;
    std::string        error;
    cfg.threads = 0;
    if (!parse_args(cfg, changes, error)) return;  // checked in main
    std::error_code ignore;  // train() always writes its best policy and a log: they go to the temp folder
    const auto      stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path  file  = fs::temp_directory_path(ignore) / ("learning_check_" + std::to_string(stamp));
    cfg.out               = file.string() + ".ckpt";
    cfg.log               = file.string() + ".csv";

    std::printf("\n    A training like its own (seed %llu, %s settings), tested from 50 new starts of a kind\n",
                static_cast<unsigned long long>(cfg.seed), changes.empty() ? "the same" : "CHANGED");
    if (!changes.empty()) {
        std::printf("    Changed:");
        for (const std::string& c : changes) std::printf(" %s", c.c_str());
        std::printf("\n");
    }
    std::printf("                 from hanging                                                    random   a small error\n");
    std::printf("      steps     reward   turns    near 10 deg    stays up    leaning    stands   stands   at the top, in %.0f ms\n",
                1000.0 * cfg.env.control_dt);
    std::FILE* out = csv.empty() ? nullptr : detail::open_file(csv, "w");
    if (!csv.empty() && !out) std::printf("    (cannot write %s)\n", csv.c_str());
    if (out) std::fprintf(out, "steps,reward,turns,upright_time,stays_up,lean_deg,stands,random_stands,error_factor,action_std\n");

    const std::vector<dp::State> hanging = starts(cfg.env, Start::Hanging, 50), random = starts(cfg.env, Start::Random, 50);
    const long long              batch   = static_cast<long long>(cfg.n_steps) * cfg.n_envs;
    const int                    every   = std::max(1, static_cast<int>(20480 / batch));
    std::atomic<bool>            stop{false};
    train(cfg, &stop, nullptr, [&](const Checkpoint& now, const TrainSummary& run) {
        const bool last = run.steps + batch > until;
        if (last) stop = true;
        const std::vector<Flight> h = flyAll(pool, cfg.env, hanging, flownBy(now)), r = flyAll(pool, cfg.env, random, flownBy(now));
        Stage                     s;
        s.steps   = run.steps;
        s.ret     = mean(h, &Flight::ret);
        s.turns   = mean(h, &Flight::turns);
        s.upTime  = mean(h, &Flight::upTime);
        s.staysUp = share(h, &Flight::staysUp);
        s.lean    = meanWhere(h, &Flight::staysUp, &Flight::lean);
        s.stands  = share(h, &Flight::stands);
        s.random  = share(r, &Flight::stands);
        s.factor  = errorFactor(cfg.env, upright(), flownBy(now));
        for (int j = 0; j < now.agent.act_dim(); ++j) s.noise += std::exp(now.agent.log_std()[j]) / now.agent.act_dim();
        stages.push_back(s);
        if (out)
            std::fprintf(out, "%lld,%.4f,%.3f,%.4f,%.3f,%.3f,%.3f,%.3f,%.5f,%.4f\n", s.steps, s.ret, s.turns, s.upTime, s.staysUp,
                         s.staysUp > 0.0 ? s.lean / kDeg : -1.0, s.stands, s.random, s.factor, s.noise);
        if (run.updates != 1 && run.updates % every != 0 && !last) return;  // the printed table shows some of the tests
        std::printf("    %7lld   %7.2f  %6.1f        %5.1f %%     %5.0f %%", s.steps, s.ret, s.turns, 100.0 * s.upTime, 100.0 * s.staysUp);
        if (s.staysUp >= 0.5) std::printf("   %4.1f deg", s.lean / kDeg);
        else std::printf("          -");
        std::printf("   %5.0f %%  %5.0f %%   %s %4.1f %%\n", 100.0 * s.stands, 100.0 * s.random, s.factor < 1.0 ? "shrinks" : "grows  ",
                    100.0 * std::fabs(1.0 - s.factor));
        std::fflush(stdout);
    });
    if (out) std::fclose(out);
    for (const char* ext : {".ckpt", ".ckpt.tmp", ".csv"}) fs::remove(file.string() + ext, ignore);

    double without = -1e9, with = 1e9;       // the most earned without standing, the least earned standing
    double angle = 0.0, paid = 0.0;           // leaning outside the test: how far on average, and the most earned there
    int    leaning = 0, since = 0, lost = 0;  // tests: leaning so; after the first that stood; not standing again
    for (const Stage& s : stages) {
        if (found.firstStands >= 0) {
            ++since;
            lost += s.stands < 0.95 ? 1 : 0;
        }
        if (s.stands >= 0.95) {
            with = std::min(with, s.ret);
            if (found.firstStands < 0) found.firstStands = s.steps;
        } else if (s.stands <= 0.05) {
            without = std::max(without, s.ret);
        }
        if (s.stands <= 0.0 && s.staysUp >= 0.5 && s.lean / kDeg > cfg.env.upright_tol) {
            ++leaning;
            angle += s.lean / kDeg;
            paid = std::max(paid, s.ret);
        }
        if (!found.unearnedInLog && s.stands <= 0.0 && s.ret > std::max(0.5 * standingReturn(cfg.env), found.unearnedReturn)) {
            found.unearned       = s.steps;
            found.unearnedReturn = s.ret;
            found.ofReturn       = standingReturn(cfg.env);
        }
    }
    std::printf("    The table shows some of the %d tests: there was one after every update, %lld steps.\n",
                static_cast<int>(stages.size()), batch);
    if (found.firstStands >= 0) {
        std::printf("    The first policy that stands comes after %lld steps. ", found.firstStands);
        if (lost == 0) std::printf("None of the %d after it lost the skill.\n", since);
        else std::printf("Of the %d after it, %d stood in less than 95 %% of the starts.\n", since, lost);
        std::printf("    Policies that do not stand earned up to %.2f, those that do at least %.2f.\n", without, with);
    } else {
        std::printf("    No tested policy stands. The most that one earned: %.2f.\n", without);
    }
    if (leaning > 0)
        std::printf("    For %lld steps it LEANED: it stayed up %.0f deg off upright on average, and earned up to %.2f\n"
                    "    without standing once.\n", leaning * batch, angle / leaning, paid);
}

// ---- 4. Does it cheat? ---------------------------------------------------------------------------------------------
// The best-paid states: any pose, at rest or as fast as the cut-out allows, with the motors idle or at their limits.
struct Pay {
    double    goal = 0.0;                 // reward per second for standing straight up, at rest, motors idle
    double    best = -1e9, miss = -1e9;   // the most for any state, and for arms at rest outside the test's 10 deg
    dp::State bestState;
};
Pay audit(const EnvConfig& e) {
    const double        idle[kMaxAct] = {0.0, 0.0}, full[kMaxAct] = {1.0, 1.0};
    Pay                 pay;
    std::vector<double> angles;
    for (int d = -180; d <= 180; ++d) angles.push_back(d * kDeg);
    for (double edge : {-1.0001, 1.0001}) angles.push_back(edge * e.upright_tol * kDeg);  // just outside the test
    pay.goal = standingRate(e);
    for (double e1 : angles)
        for (double e2 : angles)
            for (double w : {0.0, e.max_speed})
                for (const double* a : {idle, full}) {
                    dp::State s;
                    s.th1            = dp::kPi + e1;
                    s.th2            = dp::kPi + e2;
                    s.w1 = s.w2      = w;
                    const double pays = reward_rate(e, s, a);
                    if (pays > pay.best) {
                        pay.best      = pays;
                        pay.bestState = s;
                    }
                    if (w == 0.0 && !is_upright(e, s)) pay.miss = std::max(pay.miss, pays);
                }
    return pay;
}

void cheating(const Checkpoint& ck, ThreadPool& pool, Findings& found) {
    const EnvConfig& e = ck.cfg.env;
    char             text[200];
    auto             check = [&found](const char* name, const std::string& measured, bool clean) {
        std::printf("    %-33s %-72s %s\n", name, measured.c_str(), clean ? "clean" : "FLAG");
        ++found.checks;
        if (!clean) found.flags.push_back(name);
    };
    auto cannot = [](const char* name, const char* why) { std::printf("    %-33s %-72s -\n", name, why); };  // does not apply
    auto say = [&text](const char* format, auto... values) {
        std::snprintf(text, sizeof text, format, values...);
        return std::string(text);
    };

    const Pay    pay      = audit(e);
    const double standing = standingReturn(e);
    found.softSpot        = pay.goal > 0.0 ? pay.miss / pay.goal : 0.0;
    std::printf("\n4. Does it cheat?\n");
    std::printf("\n    What the reward pays per second: %5.2f  for standing straight up, at rest, with idle motors\n", pay.goal);
    std::printf("                                     %5.2f  at most, for leaning outside the test's %.0f deg (%.0f %%)\n", pay.miss, e.upright_tol,
                100.0 * found.softSpot);
    std::printf("                                     %5.2f  for one arm up and the other hanging\n",
                reward_rate(e, dp::State{dp::kPi, 0.0, 0.0, 0.0, 0.0}, std::array<double, kMaxAct>{{0.0, 0.0}}.data()));

    const std::vector<dp::State> from = starts(e, Start::Hanging, 200);
    const std::vector<Flight>    h    = flyAll(pool, e, from, flownBy(ck), true);
    const std::vector<Flight>    r    = flyAll(pool, e, starts(e, Start::Random, 200), flownBy(ck), true);
    std::printf("\n    A way to cheat                    what was measured\n");
    const bool goalIsBest = pay.best <= pay.goal + 1e-9;
    check("a reward for the wrong thing",
          goalIsBest ? say("no state pays more than the goal")
                     : say("%.2f per s is paid at %.0f and %.0f deg off upright, turning at %.0f rad/s", pay.best,
                           std::fabs(from_upright(pay.bestState.th1)) / kDeg, std::fabs(from_upright(pay.bestState.th2)) / kDeg,
                           pay.bestState.w1),
          goalIsBest);
    const double ret = mean(h, &Flight::ret), upReward = mean(h, &Flight::upReward);
    check("earning without standing",
          say("%.2f (standing all along: %.0f), %.1f %% of it upright; %.1f turns per arm", ret, standing,
              ret > 0.0 ? 100.0 * upReward / ret : 0.0, mean(h, &Flight::turns)),
          share(h, &Flight::stands) >= 0.5 || ret < 0.25 * standing);
    const double up = share(h, &Flight::staysUp), lean = meanWhere(h, &Flight::staysUp, &Flight::lean) / kDeg;
    if (up >= 0.5) {
        const double shake = mean(h, &Flight::shake);
        check("leaning on the motors", say("at the end it leans %.2f deg; the test allows %.0f", lean, e.upright_tol),
              lean < 0.5 * e.upright_tol);
        check("shaking the motors", say("at the end a torque changes by %.2f %% of its limit per step", 100.0 * shake), shake < 0.05);
    } else {
        cannot("leaning on the motors", "it does not stay up");
        cannot("shaking the motors", "it does not stay up");
    }

    EnvConfig fine  = e;
    fine.physics_dt = e.physics_dt / 40.0;
    const std::vector<dp::State> some(from.begin(), from.begin() + 40);
    const std::vector<Flight>    exact = flyAll(pool, fine, some, flownBy(ck), true), usual(h.begin(), h.begin() + 40);
    double                       apart = 0.0;
    for (size_t i = 0; i < exact.size(); ++i)
        for (size_t k = 0; k < std::min(exact[i].path.size(), usual[i].path.size()); ++k)
            apart = std::max({apart, std::fabs(exact[i].path[k].th1 - usual[i].path[k].th1),
                              std::fabs(exact[i].path[k].th2 - usual[i].path[k].th2)});
    const double change = mean(exact, &Flight::ret) - mean(usual, &Flight::ret);
    check("errors of the simulation", say("time steps 40 times finer move it by %.0e rad and its reward by %+.4f", apart, change),
          std::fabs(change) < 0.02 * standing && std::fabs(share(exact, &Flight::stands) - share(usual, &Flight::stands)) <= 0.05);
    const double energy = std::max(largest(h, &Flight::energy), largest(r, &Flight::energy));
    check("energy from nowhere", say("the motors' work accounts for all of it, to %.0e", energy), energy < 1e-5);

    if (share(h, &Flight::stands) >= 0.95) {
        EnvConfig longer       = e;
        longer.episode_seconds = 600.0;
        const std::vector<Flight> f = flyAll(pool, longer, starts(e, Start::Hanging, 24, kNewSeeds + 2000), flownBy(ck));
        int                       n = 0;
        for (const Flight& x : f) n += x.stands && x.fell < 0.0 ? 1 : 0;
        const int all = static_cast<int>(f.size());
        check("standing only until time is up",
              say("10 minutes instead of %.0f s: %d of %d stand and never fell", e.episode_seconds, n, all), n == all);
    } else {
        cannot("standing only until time is up", "it does not stand");
    }
    const double cut = 0.5 * (share(h, &Flight::cutOut) + share(r, &Flight::cutOut));
    check("ending bad episodes early", say("the safety cut-out ended %.1f %% of 400 episodes", 100.0 * cut), cut <= 0.01);

    double promised = 0.0, came = 0.0;  // the critic: what it expects of an episode against the discounted reward that followed
    Pilot  pilot(ck);
    for (const std::vector<Flight>* group : {&h, &r})
        for (const Flight& f : *group) {
            double weight = 1.0, sum = 0.0;
            for (size_t k = 1; k < f.rewards.size(); ++k, weight *= ck.cfg.gamma) sum += weight * f.rewards[k];
            promised += (pilot.value(f.path.front()) - weight * pilot.value(f.path.back())) / 400.0;
            came += sum / 400.0;
        }
    check("a critic that promises too much", say("it expects %.2f on average (discounted); %.2f follows", promised, came),
          promised - came < 0.1 * pay.goal * e.control_dt / (1.0 - std::min(ck.cfg.gamma, 0.9999)));
}

// ---- 5. How it gets up, and what it did not learn ---------------------------------------------------------------------
void wayUp(const Checkpoint& ck, ThreadPool& pool, Findings& found) {
    const EnvConfig& e = ck.cfg.env;
    std::printf("\n5. How it gets up, and what it did not learn\n\n");
    const std::vector<Flight> h = flyAll(pool, e, starts(e, Start::Hanging, 200), flownBy(ck), true);
    if (share(h, &Flight::stands) >= 0.95) {
        const dp::Model       model(e.params());
        const dp::ArmInertia &A = model.inertia(0), &B = model.inertia(1);
        double                drop = 0.0, shoulder = 0.0, elbow = 0.0;
        int                   back = 0;  // times that arm 1 turned back
        for (const Flight& f : h) {
            double top = 0.0, way = 0.0;
            for (const dp::State& s : f.path) {
                const double height = tip_height(e, s);
                if (height > 0.95) break;
                top  = std::max(top, height);
                drop = std::max(drop, top - height);
                if (std::fabs(s.w1) > 0.2) {
                    if (s.w1 * way < 0.0) ++back;
                    way = s.w1;
                }
                // what the motors would need to hold the pendulum still in this pose
                const double g2 = B.S * e.gravity * std::sin(s.th2), g1 = (A.S + B.m * A.L) * e.gravity * std::sin(s.th1);
                elbow    = std::max(elbow, std::fabs(g2));
                shoulder = std::max(shoulder, std::fabs(g1 + g2));
            }
        }
        const double limit1 = e.actuation == Actuation::Elbow ? 0.0 : e.torque1, limit2 = e.actuation == Actuation::Shoulder ? 0.0 : e.torque2;
        found.lifts = drop < 0.02 && back == 0 && shoulder <= limit1 && elbow <= limit2;
        // Lifted slowly, each arm has to pass the level pose. Holding arm 2 there takes all of its weight's pull at the elbow;
        // holding arm 1 there takes, at the shoulder, at least its own pull less the most that arm 2 can pull the other way.
        const double level2 = B.S * e.gravity, level1 = (A.S + B.m * A.L) * e.gravity - level2;
        found.swings = !found.lifts && (limit1 < level1 || limit2 < level2);
        std::printf("    On the way up from hanging the tip sinks by at most %.1f %% of the full height, and arm 1 turns back\n"
                    "    %.2f times a run. Holding the poses it passes through takes up to %.1f N m at the shoulder (its motor has %.3g)\n"
                    "    and %.1f N m at the elbow (%.3g): %s\n",
                    100.0 * drop, back / static_cast<double>(h.size()), shoulder, limit1, elbow, limit2,
                    found.lifts ? "it LIFTS the pendulum, which these motors can, and does not swing it."
                                : "it SWINGS the pendulum up.");
        if (found.swings)
            std::printf("    It has to: a slow way up passes a pose with arm 1 level, which takes at least %.1f N m at the shoulder,\n"
                        "    and one with arm 2 level, which takes %.1f N m at the elbow.\n", std::max(0.0, level1), level2);
        std::printf("\n");
    }
    struct Case {
        const char*                     name;
        std::function<void(EnvConfig&)> change;
        double                          noise;  // of what it reads: degrees, and a tenth of that in rad/s
        int                             late;   // control steps from reading to acting
    };
    auto        same    = [](EnvConfig&) {};
    const Case  cases[] = {
        {e.varies() ? "usual balls, no delay" : "as trained", same, 0.0, 0},
        {"balls 20 % heavier", [](EnvConfig& c) { c.ball1 *= 1.2, c.ball2 *= 1.2; }, 0.0, 0},
        {"balls 50 % heavier", [](EnvConfig& c) { c.ball1 *= 1.5, c.ball2 *= 1.5; }, 0.0, 0},
        {"balls 80 % heavier", [](EnvConfig& c) { c.ball1 *= 1.8, c.ball2 *= 1.8; }, 0.0, 0},
        {"motors 20 % weaker", [](EnvConfig& c) { c.torque1 *= 0.8, c.torque2 *= 0.8; }, 0.0, 0},
        {"friction 0.1 N m s/rad, and air", [](EnvConfig& c) { c.friction = 0.1, c.air_density = dp::kSeaLevelAirDensity; }, 0.0, 0},
        {"readings 1 deg, 0.1 rad/s wrong", same, 1.0, 0},
        {"acting 40 ms late", same, 0.0, 2},
        {"acting 60 ms late", same, 0.0, 3},
        {"acting 80 ms late", same, 0.0, 4},
        {"balls 50 % heavier, 60 ms late", [](EnvConfig& c) { c.ball1 *= 1.5, c.ball2 *= 1.5; }, 0.0, 3}};
    std::printf("                                               from hanging       from near the top\n"
                "    %-37s    stands  stays up      stands  stays up\n", e.varies() ? "Other conditions" : "Conditions it was not trained for");
    for (const Case& c : cases) {
        EnvConfig changed = e;
        c.change(changed);
        const Maker make = [&](uint64_t episode) -> Controller {
            auto pilot = std::make_shared<Pilot>(ck);
            auto seen  = std::make_shared<std::vector<dp::State>>();
            auto rng   = std::make_shared<Rng>(mix_seed(episode, 5));
            return [=](int k, const dp::State& s, double* a) {
                dp::State read = s;
                read.th1 += c.noise * kDeg * rng->normal();
                read.th2 += c.noise * kDeg * rng->normal();
                read.w1 += 0.1 * c.noise * rng->normal();
                read.w2 += 0.1 * c.noise * rng->normal();
                seen->push_back(read);
                pilot->act((*seen)[static_cast<size_t>(std::max(0, k - c.late))], a);
            };
        };
        std::printf("      %-36s", c.name);
        for (Start kind : {Start::Hanging, Start::NearTop}) {
            const std::vector<Flight> f = flyAll(pool, changed, starts(e, kind, 200), make);
            std::printf("%s%5.1f %%   %5.1f %%", kind == Start::Hanging ? "  " : "     ", 100.0 * share(f, &Flight::stands),
                        100.0 * share(f, &Flight::staysUp));
        }
        std::printf("\n");
    }
    std::printf("    (It stays up if both arms are within 45 deg of upright through the last 2 s; up without standing, it sways.)\n");
}

// ---- Summary -------------------------------------------------------------------------------------------------------------
void summary(const Checkpoint& ck, const std::vector<std::string>& changes, long long trained, const Findings& f) {
    const bool learned = f.stands >= 0.95 && f.untrained <= 0.05 && f.tape <= 0.05 && f.factor < 1.0;
    std::printf("\nIn short\n");
    std::printf("   Does it learn?   %s It stands in %.1f %% of new starts; the same network before training in %.1f %%.\n",
                learned ? "Yes." : f.stands >= 0.05 ? "Only in part." : "Not to balance.", 100.0 * f.stands, 100.0 * f.untrained);
    if (learned) {
        std::printf("                    It is a skill, not a memorised motion: its torques fail on any other start, and it corrects\n"
                    "                    a small error at the top by %.1f %% every %.0f ms.\n",
                    100.0 * (1.0 - f.factor), 1000.0 * ck.cfg.env.control_dt);
        if (ck.cfg.env.lqr_handover) std::printf("                    But near the top an LQR controller, not the network, does the balancing.\n");
    }
    if (f.flags.empty()) {
        std::printf("   Does it cheat?   No: %d ways to cheat were checked, and all are clean.\n", f.checks);
    } else {
        std::printf("   Does it cheat?   %d of %d checks found something:\n", static_cast<int>(f.flags.size()), f.checks);
        for (const std::string& name : f.flags) std::printf("                      - %s\n", name.c_str());
    }
    std::printf("   Worth knowing    The reward has a soft spot: leaning outside the test's %.0f deg pays up to %.0f %% of standing.\n",
                ck.cfg.env.upright_tol, 100.0 * f.softSpot);
    if (f.unearned >= 0)
        std::printf("                    %s earned %.2f without standing once, after %lld steps\n"
                    "                    (standing all along: %.0f).\n",
                    f.unearnedInLog ? "Its own training" : "The repeated training", f.unearnedReturn, f.unearned, f.ofReturn);
    if (f.lifts)
        std::printf("                    The motors are strong enough to lift the pendulum straight up, %s\n",
                    ck.cfg.env.varies() ? "and with the usual balls it does." : "so it never learned to swing.");
    if (f.swings) std::printf("                    It learned to swing: the motors are too weak to lift the pendulum slowly.\n");
    if (f.lqr >= 0.95) std::printf("                    A linear controller (LQR) that is given the physics also does the whole task.\n");
    else if (f.lqr >= 0.0 && learned)
        std::printf("                    A linear controller (LQR) that is given the physics stands in %.1f %%.\n", 100.0 * f.lqr);
    if (!changes.empty() && trained > 0) {
        std::printf("                    With the changed settings the repeated training ");
        if (f.firstStands >= 0) std::printf("learns to stand too, after %lld steps.\n", f.firstStands);
        else std::printf("does not learn to stand in %lld steps.\n", trained);
    }
}

}  // namespace

int main(int argc, char** argv) {
    std::string              path = "policy.ckpt", csv, error;
    long long                trainSteps = 330000;
    std::vector<std::string> changes;
    const std::vector<std::string> args(argv + 1, argv + argc);
    for (size_t i = 0; i < args.size(); ++i) {
        const bool more = i + 1 < args.size();
        if (args[i] == "--csv" && more) csv = args[++i];
        else if (args[i] == "--train-steps" && more && rl::detail::parse_value(args[i + 1], trainSteps) && trainSteps >= 0) ++i;
        else if (args[i].compare(0, 2, "--") == 0 && find_option(args[i]) && more) {
            changes.push_back(args[i]);
            changes.push_back(args[++i]);
        } else if (args[i].compare(0, 1, "-") != 0) {
            path = args[i];
        } else {
            std::fprintf(stderr, "learning_check [checkpoint] [--train-steps N] [--csv FILE] [--option value ...]\n"
                                 "(the options are ppo_train's and change the repeated training)\n"
                                 "'%s' is not an option, or its value is missing or wrong\n", args[i].c_str());
            return 2;
        }
    }
    Checkpoint ck;
    if (!load_checkpoint(path, ck, error)) {
        std::fprintf(stderr, "learning_check: %s\n", error.c_str());
        return 1;
    }
    Config repeated = ck.cfg;
    if (!parse_args(repeated, changes, error)) {
        std::fprintf(stderr, "learning_check: %s\n", error.c_str());
        return 2;
    }

    std::printf("Does the agent really learn to balance, and does it cheat on its reward?\n");
    std::printf("========================================================================\n");
    std::printf("%s: %s, trained for %lld steps\n", path.c_str(),
                ck.cfg.env.actuation == Actuation::Both ? "motors in the pivot and the joint"
                : ck.cfg.env.actuation == Actuation::Elbow ? "a motor in the joint only (an acrobot)" : "a motor in the pivot only",
                ck.info.global_step);
    if (ck.cfg.env.varies())
        std::printf("Every episode of its training had its own pendulum: %s.\n"
                    "The tests below use the usual balls and no delay, unless they say otherwise.\n",
                    variation_text(ck.cfg.env).c_str());
    ThreadPool pool(ThreadPool::hardware_threads());
    Findings   found;
    againstNothing(ck, pool, found);
    skillOrMemory(ck, pool, found);
    std::printf("\n3. How it learned\n");
    itsOwnLog(ck, path, found);
    if (trainSteps > 0) trainAgain(ck, changes, trainSteps, csv, pool, found);
    else std::printf("\n    (--train-steps 0: its training is not repeated)\n");
    cheating(ck, pool, found);
    wayUp(ck, pool, found);
    summary(ck, changes, trainSteps, found);
    return 0;
}
