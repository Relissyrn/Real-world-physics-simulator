// =============================================================================
//  rl/config.hpp  -  every setting of a training run (the skeleton's config.py)
// =============================================================================
//  Config holds the PPO hyper-parameters (the skeleton's fields keep their
//  names) and EnvConfig the control task. Every field is also an option,
//  "--gae-lambda 0.9" on the command line and "gae-lambda = 0.9" in the text
//  that checkpoints store, so a checkpoint records exactly how it was made.
// =============================================================================
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

#include "../pendulum_physics.hpp"

namespace rl {

enum class Actuation {
    Both,      // motors in the pivot and in the joint
    Shoulder,  // pivot motor only (a "pendubot")
    Elbow      // joint motor only (an "acrobot")
};

// ---- The control task -----------------------------------------------------------------
// Swing the pendulum up from hanging and balance it upside down, with motors in the bearings.
struct EnvConfig {
    // The pendulum, built as in the simulator (steel balls, aluminium rods). The defaults
    // are the simulator's prototype set-up: 1 kg balls on 1 m weightless rods.
    double length1     = 1.0;  // m
    double length2     = 1.0;  // m
    double ball1       = 1.0;  // kg
    double ball2       = 1.0;  // kg
    double rod1        = 0.0;  // kg, 0 = weightless
    double rod2        = 0.0;  // kg
    double gravity     = dp::kEarthGravity;
    double friction    = 0.0;  // N m s/rad, viscous friction of each bearing
    double air_density = 0.0;  // kg/m^3, 0 = vacuum

    // Motors: the action, clipped to [-1, 1], times the motor's torque limit.
    Actuation actuation = Actuation::Both;
    double    torque1   = 15.0;  // N m, shoulder motor (in the pivot)
    double    torque2   = 10.0;  // N m, elbow motor (in the joint)

    // Time
    double control_dt      = 0.02;   // s between actions (50 Hz); the torques are held in between
    double physics_dt      = 0.002;  // s, RK4 step (rounded so that it divides control_dt)
    double episode_seconds = 10.0;   // time limit, after which an episode is truncated

    // Start of an episode
    double random_start  = 0.5;   // chance of a random state instead of hanging at rest
    double start_noise   = 0.05;  // rad and rad/s: largest perturbation of the hanging start
    double start_speed   = 2.0;   // rad/s: largest angular velocity of a random start
    double upright_start = 0.0;   // chance of a start near upright: a curriculum for tasks whose balance
                                  // is hard to find by chance (the acrobot); the rest start hanging
    double upright_noise = 0.1;   // rad and rad/s: largest perturbation of the upright start

    // A pendulum and a delay of its own for every episode. The policy is not told which, so it has to
    // learn to cope with all of them. Each is drawn evenly from its range.
    double ball_min  = 1.0;  // each ball weighs from this ...
    double ball_max  = 1.0;  // ... up to this times ball1 or ball2
    double delay_min = 0.0;  // s from reading the pendulum to acting on it, in whole control steps
    double delay_max = 0.0;

    // Handover: near the top an LQR controller (lqr.hpp) drives the motors instead of the policy.
    bool   lqr_handover  = false;
    double lqr_lookahead = 3.0;  // s: it takes over where a simulation of it this long catches the
                                 // pendulum; 0 = only inside the region measured when it is designed

    // Termination: the safety cut-out
    double max_speed = 20.0;  // rad/s: an arm turning faster than this ends the episode

    // Reward per second of simulated time (a step earns control_dt times this):
    //     w_height  * h                    tip height, 0 hanging straight down .. 1 straight up
    //   + w_upright * u                    u = exp(-(e1^2 + e2^2) / (2 upright_sigma^2)),
    //                                      e_i = angle of arm i from straight up
    //   - w_speed   * u * (w1^2 + w2^2)    moving fast near the top
    //   - w_control * |action|^2           motor effort
    // and -terminal_penalty once, when the cut-out ends an episode.
    double w_height         = 1.0;
    double w_upright        = 1.0;
    double upright_sigma    = 0.3;  // rad
    double w_speed          = 0.02;
    double w_control        = 0.01;
    double terminal_penalty = 0.0;

    // Success: both arms within upright_tol of straight up for hold_seconds without a break.
    double upright_tol  = 10.0;  // degrees
    double hold_seconds = 2.0;   // s

    int act_dim() const { return actuation == Actuation::Both ? 2 : 1; }

    int  delay_steps(double seconds) const { return static_cast<int>(std::lround(seconds / control_dt)); }
    bool varies() const { return ball_min != 1.0 || ball_max != 1.0 || delay_steps(delay_max) > 0; }

    dp::Params params() const {
        dp::Params p;
        p.arm[0].length  = length1;
        p.arm[1].length  = length2;
        p.arm[0].bobMass = ball1;
        p.arm[1].bobMass = ball2;
        p.arm[0].rodMass = rod1;
        p.arm[1].rodMass = rod2;
        p.gravity        = gravity;
        p.jointFriction  = friction;
        p.airDensity     = air_density;
        dp::applyRealMaterials(p);
        return p;
    }
};

// ---- A training run ----------------------------------------------------------------------
struct Config {
    // The skeleton's fields
    double    gamma          = 0.99;     // discount per step
    double    gae_lambda     = 0.95;     // GAE lambda
    double    clip_eps       = 0.2;      // PPO clip range of the probability ratio
    double    lr             = 3e-4;     // Adam learning rate
    int       epochs         = 10;       // passes over each rollout
    int       minibatch_size = 512;      // samples per gradient step
    double    ent_coef       = 0.0;      // entropy bonus weight
    double    vf_coef        = 0.5;      // value-loss weight
    double    max_grad_norm  = 0.5;      // the gradient's global norm is clipped to this
    int       n_steps        = 256;      // steps per environment per rollout
    int       n_envs         = 16;       // environments run side by side
    long long total_steps    = 5000000;  // environment steps in all
    uint64_t  seed           = 1;

    // More PPO settings
    std::vector<int> hidden       = {64, 64};  // hidden layer widths of the actor and of the critic
    double           init_log_std = 0.0;       // initial log standard deviation of the policy
    bool             anneal_lr    = true;      // learning rate falls linearly to 0
    bool             norm_adv     = true;      // advantages normalised per minibatch
    bool             clip_vloss   = false;     // PPO2's clipped value loss
    double           target_kl    = 0.0;       // ends an update's epochs early above this KL (0 = never)
    double           obs_clip     = 10.0;      // normalised observations are clipped to +-this

    // The run
    int         threads       = 0;   // worker threads; 0 = one per logical processor
    int         eval_every    = 10;  // updates between evaluations
    int         eval_episodes = 20;  // episodes (seeds) per evaluation
    std::string out           = "policy.ckpt";
    std::string log;                 // CSV progress log; empty = next to `out`

    EnvConfig env;
};

// ---- Options --------------------------------------------------------------------------------
struct Option {
    std::string                                      name;  // as on the command line, without "--"
    std::string                                      help;
    std::function<bool(Config&, const std::string&)> set;   // false if the text is not a valid value
    std::function<std::string(const Config&)>        get;
};

namespace detail {

inline bool parse_value(const std::string& s, double& v) {
    if (s.empty()) return false;
    char*        end = nullptr;
    const double x   = std::strtod(s.c_str(), &end);
    if (*end != '\0' || !std::isfinite(x)) return false;
    v = x;
    return true;
}
inline bool parse_value(const std::string& s, long long& v) {  // also accepts "5e6"
    double x;
    if (!parse_value(s, x) || x != std::floor(x) || std::fabs(x) > 9.0e18) return false;
    v = static_cast<long long>(x);
    return true;
}
inline bool parse_value(const std::string& s, int& v) {
    long long x;
    if (!parse_value(s, x) || x < -2147483647LL || x > 2147483647LL) return false;
    v = static_cast<int>(x);
    return true;
}
inline bool parse_value(const std::string& s, uint64_t& v) {
    if (s.empty() || s[0] == '-') return false;
    char*                    end = nullptr;
    const unsigned long long x   = std::strtoull(s.c_str(), &end, 10);
    if (*end != '\0') return false;
    v = static_cast<uint64_t>(x);
    return true;
}
inline bool parse_value(const std::string& s, bool& v) {
    if (s == "1" || s == "true" || s == "yes" || s == "on") v = true;
    else if (s == "0" || s == "false" || s == "no" || s == "off") v = false;
    else return false;
    return true;
}
inline bool parse_value(const std::string& s, std::string& v) {
    v = s;
    return true;
}
inline bool parse_value(const std::string& s, std::vector<int>& v) {  // "64,64"
    std::vector<int> out;
    size_t           start = 0;
    for (;;) {
        const size_t comma = s.find(',', start);
        int          width;
        if (!parse_value(s.substr(start, comma - start), width) || width < 1 || width > 4096) return false;
        out.push_back(width);
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    v = out;
    return true;
}
inline bool parse_value(const std::string& s, Actuation& v) {
    if (s == "both") v = Actuation::Both;
    else if (s == "shoulder") v = Actuation::Shoulder;
    else if (s == "elbow") v = Actuation::Elbow;
    else return false;
    return true;
}

// The shortest text that reads back as exactly the same double.
inline std::string format_value(double v) {
    char buf[40];
    for (int precision = 6; precision <= 17; ++precision) {
        std::snprintf(buf, sizeof buf, "%.*g", precision, v);
        if (std::strtod(buf, nullptr) == v) break;
    }
    return buf;
}
inline std::string format_value(long long v) { return std::to_string(v); }
inline std::string format_value(int v) { return std::to_string(v); }
inline std::string format_value(uint64_t v) { return std::to_string(static_cast<unsigned long long>(v)); }
inline std::string format_value(bool v) { return v ? "true" : "false"; }
inline std::string format_value(const std::string& v) { return v; }
inline std::string format_value(const std::vector<int>& v) {
    std::string s;
    for (size_t i = 0; i < v.size(); ++i) s += (i ? "," : "") + std::to_string(v[i]);
    return s;
}
inline std::string format_value(Actuation v) {
    return v == Actuation::Both ? "both" : v == Actuation::Shoulder ? "shoulder" : "elbow";
}

// An option bound to the field that `ref` returns.
template <class Ref>
Option make_option(const char* name, const char* help, Ref ref) {
    Option o;
    o.name = name;
    o.help = help;
    o.set  = [ref](Config& c, const std::string& text) { return parse_value(text, ref(c)); };
    o.get  = [ref](const Config& c) { return format_value(ref(const_cast<Config&>(c))); };  // read only
    return o;
}

}  // namespace detail

// Every option, in the order they are listed and saved.
inline const std::vector<Option>& config_options() {
    using detail::make_option;
    static const std::vector<Option> options = {
        // PPO (the skeleton's config.py)
        make_option("gamma", "discount factor per step", [](Config& c) -> double& { return c.gamma; }),
        make_option("gae-lambda", "GAE lambda", [](Config& c) -> double& { return c.gae_lambda; }),
        make_option("clip-eps", "PPO clip range", [](Config& c) -> double& { return c.clip_eps; }),
        make_option("lr", "Adam learning rate", [](Config& c) -> double& { return c.lr; }),
        make_option("epochs", "passes over each rollout", [](Config& c) -> int& { return c.epochs; }),
        make_option("minibatch-size", "samples per gradient step", [](Config& c) -> int& { return c.minibatch_size; }),
        make_option("ent-coef", "entropy bonus weight", [](Config& c) -> double& { return c.ent_coef; }),
        make_option("vf-coef", "value-loss weight", [](Config& c) -> double& { return c.vf_coef; }),
        make_option("max-grad-norm", "clip of the gradient's global norm", [](Config& c) -> double& { return c.max_grad_norm; }),
        make_option("n-steps", "steps per environment per rollout", [](Config& c) -> int& { return c.n_steps; }),
        make_option("n-envs", "environments run side by side", [](Config& c) -> int& { return c.n_envs; }),
        make_option("total-steps", "environment steps in all", [](Config& c) -> long long& { return c.total_steps; }),
        make_option("seed", "random seed of the run", [](Config& c) -> uint64_t& { return c.seed; }),
        make_option("hidden", "hidden layer widths, e.g. 64,64", [](Config& c) -> std::vector<int>& { return c.hidden; }),
        make_option("init-log-std", "initial log standard deviation of the policy", [](Config& c) -> double& { return c.init_log_std; }),
        make_option("anneal-lr", "learning rate falls linearly to 0", [](Config& c) -> bool& { return c.anneal_lr; }),
        make_option("norm-adv", "normalise advantages per minibatch", [](Config& c) -> bool& { return c.norm_adv; }),
        make_option("clip-vloss", "use PPO2's clipped value loss", [](Config& c) -> bool& { return c.clip_vloss; }),
        make_option("target-kl", "end an update early above this KL (0 = never)", [](Config& c) -> double& { return c.target_kl; }),
        make_option("obs-clip", "clip of the normalised observations", [](Config& c) -> double& { return c.obs_clip; }),
        // The run
        make_option("threads", "worker threads (0 = one per logical processor)", [](Config& c) -> int& { return c.threads; }),
        make_option("eval-every", "updates between evaluations", [](Config& c) -> int& { return c.eval_every; }),
        make_option("eval-episodes", "episodes per evaluation", [](Config& c) -> int& { return c.eval_episodes; }),
        make_option("out", "checkpoint file (the best policy)", [](Config& c) -> std::string& { return c.out; }),
        make_option("log", "CSV progress log (default: next to --out)", [](Config& c) -> std::string& { return c.log; }),
        // The pendulum
        make_option("length1", "arm 1 length [m]", [](Config& c) -> double& { return c.env.length1; }),
        make_option("length2", "arm 2 length [m]", [](Config& c) -> double& { return c.env.length2; }),
        make_option("ball1", "ball 1 mass [kg]", [](Config& c) -> double& { return c.env.ball1; }),
        make_option("ball2", "ball 2 mass [kg]", [](Config& c) -> double& { return c.env.ball2; }),
        make_option("rod1", "rod 1 mass [kg], 0 = weightless", [](Config& c) -> double& { return c.env.rod1; }),
        make_option("rod2", "rod 2 mass [kg], 0 = weightless", [](Config& c) -> double& { return c.env.rod2; }),
        make_option("gravity", "gravity [m/s^2]", [](Config& c) -> double& { return c.env.gravity; }),
        make_option("friction", "bearing friction [N m s/rad]", [](Config& c) -> double& { return c.env.friction; }),
        make_option("air-density", "air density [kg/m^3], 0 = vacuum", [](Config& c) -> double& { return c.env.air_density; }),
        // Motors and time
        make_option("actuation", "motors: both, shoulder or elbow", [](Config& c) -> Actuation& { return c.env.actuation; }),
        make_option("torque1", "shoulder motor torque limit [N m]", [](Config& c) -> double& { return c.env.torque1; }),
        make_option("torque2", "elbow motor torque limit [N m]", [](Config& c) -> double& { return c.env.torque2; }),
        make_option("control-dt", "time between actions [s]", [](Config& c) -> double& { return c.env.control_dt; }),
        make_option("physics-dt", "RK4 step [s]", [](Config& c) -> double& { return c.env.physics_dt; }),
        make_option("episode-seconds", "episode time limit [s]", [](Config& c) -> double& { return c.env.episode_seconds; }),
        // Episodes
        make_option("random-start", "chance of a random start state", [](Config& c) -> double& { return c.env.random_start; }),
        make_option("start-noise", "perturbation of the hanging start [rad, rad/s]", [](Config& c) -> double& { return c.env.start_noise; }),
        make_option("start-speed", "largest speed of a random start [rad/s]", [](Config& c) -> double& { return c.env.start_speed; }),
        make_option("upright-start", "chance of a start near upright (curriculum)", [](Config& c) -> double& { return c.env.upright_start; }),
        make_option("upright-noise", "perturbation of the upright start [rad, rad/s]", [](Config& c) -> double& { return c.env.upright_noise; }),
        make_option("ball-min", "lightest balls of an episode, times ball1, ball2", [](Config& c) -> double& { return c.env.ball_min; }),
        make_option("ball-max", "heaviest balls of an episode, times ball1, ball2", [](Config& c) -> double& { return c.env.ball_max; }),
        make_option("delay-min", "shortest delay of an episode [s]", [](Config& c) -> double& { return c.env.delay_min; }),
        make_option("delay-max", "longest delay of an episode [s]", [](Config& c) -> double& { return c.env.delay_max; }),
        make_option("lqr-handover", "an LQR controller balances near the top", [](Config& c) -> bool& { return c.env.lqr_handover; }),
        make_option("lqr-lookahead", "LQR handover look-ahead [s], 0 = region only", [](Config& c) -> double& { return c.env.lqr_lookahead; }),
        make_option("max-speed", "safety cut-out speed [rad/s]", [](Config& c) -> double& { return c.env.max_speed; }),
        // Reward and success
        make_option("w-height", "reward weight of the tip height", [](Config& c) -> double& { return c.env.w_height; }),
        make_option("w-upright", "reward weight of the upright bonus", [](Config& c) -> double& { return c.env.w_upright; }),
        make_option("upright-sigma", "width of the upright bonus [rad]", [](Config& c) -> double& { return c.env.upright_sigma; }),
        make_option("w-speed", "penalty weight of speed near the top", [](Config& c) -> double& { return c.env.w_speed; }),
        make_option("w-control", "penalty weight of motor effort", [](Config& c) -> double& { return c.env.w_control; }),
        make_option("terminal-penalty", "penalty for tripping the cut-out", [](Config& c) -> double& { return c.env.terminal_penalty; }),
        make_option("upright-tol", "success: largest angle from upright [deg]", [](Config& c) -> double& { return c.env.upright_tol; }),
        make_option("hold-seconds", "success: time held upright [s]", [](Config& c) -> double& { return c.env.hold_seconds; }),
    };
    return options;
}

// "gae_lambda" and "--gae-lambda" both name the option "gae-lambda".
inline std::string option_key(std::string name) {
    while (!name.empty() && name[0] == '-') name.erase(0, 1);
    for (char& ch : name)
        if (ch == '_') ch = '-';
    return name;
}

inline const Option* find_option(const std::string& name) {
    const std::string key = option_key(name);
    for (const Option& o : config_options())
        if (o.name == key) return &o;
    return nullptr;
}

// Sets one option; on failure says why in `error`.
inline bool set_option(Config& c, const std::string& name, const std::string& value, std::string& error) {
    const Option* o = find_option(name);
    if (!o) {
        error = "unknown option --" + option_key(name);
        return false;
    }
    if (!o->set(c, value)) {
        error = "invalid value '" + value + "' for --" + o->name;
        return false;
    }
    return true;
}

// Checks that the settings make sense together.
inline bool validate(const Config& c, std::string& error) {
    const EnvConfig& e = c.env;
    auto fail = [&](const char* what) {
        error = what;
        return false;
    };
    if (!(c.gamma > 0.0 && c.gamma <= 1.0)) return fail("gamma must be in (0, 1]");
    if (!(c.gae_lambda >= 0.0 && c.gae_lambda <= 1.0)) return fail("gae-lambda must be in [0, 1]");
    if (!(c.clip_eps > 0.0)) return fail("clip-eps must be positive");
    if (!(c.lr > 0.0)) return fail("lr must be positive");
    if (c.epochs < 1 || c.minibatch_size < 1 || c.n_steps < 1 || c.n_envs < 1) return fail("epochs, minibatch-size, n-steps and n-envs must be at least 1");
    if (c.total_steps < 1) return fail("total-steps must be at least 1");
    if (c.hidden.empty()) return fail("hidden needs at least one layer");
    if (c.ent_coef < 0.0 || c.vf_coef < 0.0 || c.max_grad_norm < 0.0 || c.target_kl < 0.0) return fail("ent-coef, vf-coef, max-grad-norm and target-kl cannot be negative");
    if (!(c.obs_clip > 0.0)) return fail("obs-clip must be positive");
    if (c.threads < 0 || c.eval_every < 1 || c.eval_episodes < 1) return fail("threads cannot be negative; eval-every and eval-episodes must be at least 1");
    if (c.out.empty()) return fail("out cannot be empty");
    if (!(e.length1 > 0.0 && e.length2 > 0.0 && e.ball1 > 0.0 && e.ball2 > 0.0)) return fail("arm lengths and ball masses must be positive");
    if (e.rod1 < 0.0 || e.rod2 < 0.0 || e.friction < 0.0 || e.air_density < 0.0) return fail("rod masses, friction and air density cannot be negative");
    if (!(e.gravity > 0.0)) return fail("gravity must be positive");
    if (e.torque1 < 0.0 || e.torque2 < 0.0) return fail("torque limits cannot be negative");
    if (!(e.control_dt > 0.0 && e.physics_dt > 0.0 && e.physics_dt <= e.control_dt)) return fail("need 0 < physics-dt <= control-dt");
    if (!(e.episode_seconds >= e.control_dt)) return fail("episode-seconds must be at least control-dt");
    if (!(e.random_start >= 0.0 && e.random_start <= 1.0)) return fail("random-start must be in [0, 1]");
    if (e.start_noise < 0.0 || e.start_speed < 0.0) return fail("start-noise and start-speed cannot be negative");
    if (!(e.upright_start >= 0.0 && e.random_start + e.upright_start <= 1.0 + 1e-12))
        return fail("upright-start must be at least 0, and random-start + upright-start at most 1");
    if (e.upright_noise < 0.0) return fail("upright-noise cannot be negative");
    if (!(e.ball_min > 0.0 && e.ball_min <= e.ball_max)) return fail("need 0 < ball-min <= ball-max");
    if (!(e.delay_min >= 0.0 && e.delay_min <= e.delay_max && e.delay_max <= 1.0)) return fail("need 0 <= delay-min <= delay-max <= 1 second");
    for (double delay : {e.delay_min, e.delay_max})
        if (std::fabs(delay - e.delay_steps(delay) * e.control_dt) > 1e-9) return fail("delays must be whole multiples of control-dt");
    if (!(e.lqr_lookahead >= 0.0 && e.lqr_lookahead <= 60.0)) return fail("lqr-lookahead must be in [0, 60] seconds");
    if (!(e.max_speed > 0.0)) return fail("max-speed must be positive");
    if (!(e.upright_sigma > 0.0)) return fail("upright-sigma must be positive");
    if (!(e.upright_tol > 0.0 && e.upright_tol < 180.0)) return fail("upright-tol must be in (0, 180) degrees");
    if (e.hold_seconds < 0.0) return fail("hold-seconds cannot be negative");
    return true;
}

// Parses "--name value" and "--name=value" pairs; a yes/no option given alone means "true".
inline bool parse_args(Config& c, const std::vector<std::string>& args, std::string& error) {
    for (size_t i = 0; i < args.size(); ++i) {
        std::string arg = args[i];
        if (arg.size() < 3 || arg.compare(0, 2, "--") != 0) {
            error = "expected an option such as --lr, got '" + arg + "'";
            return false;
        }
        std::string  value;
        const size_t eq = arg.find('=');
        if (eq != std::string::npos) {
            value = arg.substr(eq + 1);
            arg   = arg.substr(0, eq);
        } else {
            const Option* o       = find_option(arg);
            const bool    is_flag = o && (o->get(c) == "true" || o->get(c) == "false");
            const bool    next_is_value = i + 1 < args.size() && args[i + 1].compare(0, 2, "--") != 0;
            if (next_is_value) value = args[++i];
            else if (is_flag) value = "true";
            else {
                error = "option " + arg + " needs a value";
                return false;
            }
        }
        if (!set_option(c, arg, value, error)) return false;
    }
    return validate(c, error);
}

// "name = value" lines, one per option.
inline std::string config_to_text(const Config& c) {
    std::string s;
    for (const Option& o : config_options()) s += o.name + " = " + o.get(c) + "\n";
    return s;
}

// Reads text written by config_to_text. Names it does not know are skipped, so files
// written by a later version still load; options that are absent keep their defaults.
inline bool config_from_text(const std::string& text, Config& c, std::string& error) {
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(start, end - start);
        start = end + 1;
        const size_t eq = line.find('=');
        if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
        auto trim = [](std::string s) {
            const size_t a = s.find_first_not_of(" \t\r");
            const size_t b = s.find_last_not_of(" \t\r");
            return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
        };
        const std::string name = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
        const Option*     o    = find_option(name);
        if (o && !o->set(c, value)) {
            error = "invalid value '" + value + "' for " + name;
            return false;
        }
    }
    return true;
}

}  // namespace rl
