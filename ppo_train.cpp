// =============================================================================
//  ppo_train.cpp  -  teaches the double pendulum to swing up and balance, with PPO
// =============================================================================
//  PPO is written from scratch in rl/ (networks, back-propagation, Adam;
//  standard C++ only). The environment is the simulator's own physics engine
//  with motors in the two bearings.
//
//    ppo_train [train] [--option value ...]   train; the best policy goes to policy.ckpt
//    ppo_train eval [checkpoint] [...]        evaluate a trained policy on new seeds
//    ppo_train export [checkpoint] [...]      write it as ONNX and JSON files for other programs
//    ppo_train options                        list every option with its default
//
//  DoublePendulum.exe runs the trained policy live: press A.
//
//  Build: run build.bat, or
//    g++ -std=c++17 -O2 -msse2 -mfpmath=sse -static ppo_train.cpp -o ppo_train.exe
// =============================================================================
#include "rl/export.hpp"
#include "rl/train.hpp"

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

std::atomic<bool> gStop{false};

// Started by double-clicking (the console window is its own and closes on exit): keep the results on screen.
void pauseIfOwnConsole() {
#ifdef _WIN32
    DWORD ids[2], mode;
    const bool interactive = GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode) &&
                             GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &mode);
    if (interactive && GetConsoleProcessList(ids, 2) == 1) {
        std::printf("\nPress Enter to close this window.");
        std::fflush(stdout);
        std::getchar();
    }
#endif
}

void onInterrupt(int) {
    if (gStop.exchange(true)) std::_Exit(130);  // a second Ctrl+C quits at once
    std::signal(SIGINT, onInterrupt);            // some C libraries reset the handler
}

void usage() {
    std::printf(
        "Trains a controller for the double pendulum with PPO: swing up from hanging, then balance upside down.\n"
        "\n"
        "  ppo_train [train] [--option value ...]\n"
        "      Train a policy. The best one so far is saved to --out (default policy.ckpt), and every update\n"
        "      is logged to a CSV file next to it. Ctrl+C stops after the current update.\n"
        "      Example: ppo_train --total-steps 2e6 --seed 7 --out runs/seed7.ckpt\n"
        "\n"
        "  ppo_train eval [checkpoint] [--episodes N] [--first-seed S] [--stochastic]\n"
        "                 [--random-start P] [--start-speed W] [--upright-start P] [--upright-noise D]\n"
        "                 [--balls F] [--delay S]\n"
        "                 [--lqr-handover 0|1] [--lqr-lookahead S] [--episode-seconds T] [--verbose]\n"
        "      Evaluate a policy (default policy.ckpt) on seeds it was not selected on. Episodes start\n"
        "      hanging nearly at rest; --random-start P starts that share of them in a random state\n"
        "      instead (any angles, speeds up to --start-speed rad/s, default as in training), and\n"
        "      --upright-start P that share near upright, off by up to --upright-noise rad and rad/s\n"
        "      (to test the balance on its own). --balls 1.5 makes both balls 1.5 times as heavy, and\n"
        "      --delay 0.06 lets the policy act 60 ms after it has read the pendulum; without them, balls\n"
        "      and delay are as in training. --lqr-handover 1 lets an LQR controller balance near\n"
        "      the top, also for a policy trained without it; 0 turns it off. It takes over where a\n"
        "      simulation of it, --lqr-lookahead S seconds long (default as in training), catches the\n"
        "      pendulum; 0 limits it to the region measured when it is designed.\n"
        "\n"
        "  ppo_train export [checkpoint] [--out NAME]\n"
        "      Write a policy (default policy.ckpt) as files for other programs: NAME.onnx, an ONNX\n"
        "      model (observation in, action out, the normaliser built in), and NAME.json, every\n"
        "      parameter by its PyTorch name, the normaliser, the motors, the LQR of a handover\n"
        "      policy, the configuration and worked examples. NAME defaults to the checkpoint's path\n"
        "      without .ckpt. Check the files with: python check_export.py NAME.json\n"
        "\n"
        "  ppo_train options\n"
        "      List every training option with its default value.\n"
        "\n"
        "DoublePendulum.exe runs the trained policy live: press A.\n");
}

int listOptions() {
    const rl::Config defaults;
    std::printf("Training options (ppo_train --name value):\n\n");
    for (const rl::Option& o : rl::config_options())
        std::printf("  --%-18s %-14s %s\n", o.name.c_str(), o.get(defaults).c_str(), o.help.c_str());
    return 0;
}

int trainCommand(const std::vector<std::string>& args) {
    rl::Config  cfg;
    std::string error;
    if (!rl::parse_args(cfg, args, error)) {
        std::fprintf(stderr, "ppo_train: %s\n(ppo_train options lists them all)\n", error.c_str());
        return 2;
    }
    std::signal(SIGINT, onInterrupt);
    const rl::TrainSummary s = rl::train(cfg, &gStop, stdout);
    std::printf("\n%s after %lld steps (%d updates) in %.1f min.\n", s.interrupted ? "Stopped" : "Finished", s.steps,
                s.updates, s.seconds / 60.0);
    if (s.saved) {
        const int ok = static_cast<int>(std::lround(s.best.success_rate * cfg.eval_episodes));
        std::printf("Best policy: %d/%d evaluation episodes swung up and balanced", ok, cfg.eval_episodes);
        if (s.best.mean_time_to_success >= 0.0) std::printf(", in %.2f s on average", s.best.mean_time_to_success);
        std::printf(".\nSaved to %s. Check it on new seeds with:  ppo_train eval %s\n", cfg.out.c_str(), cfg.out.c_str());
        std::printf("Watch it in the simulator: start DoublePendulum.exe and press A.\n");
    }
    return 0;
}

// Where evaluation episodes start, e.g. "hanging nearly at rest" or "50% hanging nearly at rest or 50% random states ...".
std::string startDescription(const rl::EnvConfig& e) {
    char random[64], upright[64];
    std::snprintf(random, sizeof random, "random states (speeds up to %.3g rad/s)", e.start_speed);
    std::snprintf(upright, sizeof upright, "near upright (off by up to %.3g rad and rad/s)", e.upright_noise);
    const std::pair<double, std::string> parts[] = {{1.0 - e.random_start - e.upright_start, "hanging nearly at rest"},
                                                    {e.random_start, random},
                                                    {e.upright_start, upright}};
    std::vector<std::pair<double, std::string>> used;
    for (const auto& p : parts)
        if (p.first > 1e-9) used.push_back(p);
    if (used.size() == 1) return used[0].second;
    std::string text;
    for (size_t i = 0; i < used.size(); ++i) {
        char share[16];
        std::snprintf(share, sizeof share, "%.0f%% ", 100.0 * used[i].first);
        text += (i == 0 ? "" : i + 1 == used.size() ? " or " : ", ") + std::string(share) + used[i].second;
    }
    return text;
}

int evalCommand(const std::vector<std::string>& args) {
    std::string path = "policy.ckpt";
    int         episodes = 100;
    uint64_t    first = 1000000;  // far from the seeds that chose the policy during training
    bool        stochastic = false, verbose = false, lqrSet = false, lqr = false;
    double      randomStart = 0.0, uprightStart = 0.0, uprightNoise = -1.0, seconds = 0.0, startSpeed = -1.0, lookahead = -1.0;
    double      balls = 1.0, delay = 0.0;
    bool        ballsSet = false, delaySet = false;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& a    = args[i];
        auto               next = [&](auto& value) {
            if (i + 1 >= args.size() || !rl::detail::parse_value(args[i + 1], value)) {
                std::fprintf(stderr, "ppo_train eval: %s needs a valid value\n", a.c_str());
                std::exit(2);
            }
            ++i;
        };
        if (a == "--episodes") next(episodes);
        else if (a == "--first-seed") next(first);
        else if (a == "--random-start") next(randomStart);
        else if (a == "--upright-start") next(uprightStart);
        else if (a == "--upright-noise") next(uprightNoise);
        else if (a == "--lqr-handover") {
            next(lqr);
            lqrSet = true;
        }
        else if (a == "--lqr-lookahead") next(lookahead);
        else if (a == "--start-speed") next(startSpeed);
        else if (a == "--episode-seconds") next(seconds);
        else if (a == "--balls") {
            next(balls);
            ballsSet = true;
        }
        else if (a == "--delay") {
            next(delay);
            delaySet = true;
        }
        else if (a == "--stochastic") stochastic = true;
        else if (a == "--verbose") verbose = true;
        else if (a.compare(0, 2, "--") != 0) path = a;
        else {
            std::fprintf(stderr, "ppo_train eval: unknown option %s\n", a.c_str());
            return 2;
        }
    }
    if (episodes < 1 || randomStart < 0.0 || uprightStart < 0.0 || randomStart + uprightStart > 1.0 + 1e-12 || seconds < 0.0 ||
        lookahead > 60.0) {
        std::fprintf(stderr, "ppo_train eval: invalid settings\n");
        return 2;
    }

    rl::Checkpoint ck;
    std::string    error;
    if (!rl::load_checkpoint(path, ck, error)) {
        std::fprintf(stderr, "ppo_train eval: %s\n", error.c_str());
        return 1;
    }
    rl::EnvConfig e = ck.cfg.env;
    e.random_start  = randomStart;
    e.upright_start = uprightStart;
    if (uprightNoise >= 0.0) e.upright_noise = uprightNoise;
    if (lqrSet) e.lqr_handover = lqr;
    if (lookahead >= 0.0) e.lqr_lookahead = lookahead;
    if (startSpeed >= 0.0) e.start_speed = startSpeed;
    if (seconds > 0.0) e.episode_seconds = seconds;
    if (ballsSet) e.ball_min = e.ball_max = balls;
    if (delaySet) e.delay_min = e.delay_max = delay;
    rl::Config changed = ck.cfg;
    changed.env        = e;
    if (!rl::validate(changed, error)) {
        std::fprintf(stderr, "ppo_train eval: %s\n", error.c_str());
        return 2;
    }

    const rl::TrainingInfo& info = ck.info;
    std::printf("%s: trained for %lld steps (%d updates, %.1f min)", path.c_str(), info.global_step, info.update,
                info.wall_seconds / 60.0);
    if (info.eval_success_rate >= 0.0) std::printf(", chosen at %.0f%% success", 100.0 * info.eval_success_rate);
    std::printf("\n");
    if (e.lqr_handover) std::printf("LQR handover: %s.\n", rl::Balancer::for_task(e)->describe().c_str());
    const rl::EnvFactory  makeEnv = [e](uint64_t s) { return rl::PendulumEnv(e, s); };
    std::vector<uint64_t> seeds;
    for (int i = 0; i < episodes; ++i) seeds.push_back(first + static_cast<uint64_t>(i));
    rl::ThreadPool       pool(rl::ThreadPool::hardware_threads());
    const rl::EvalResult r = rl::evaluate(ck.agent, ck.obs_norm, makeEnv, seeds, !stochastic, &pool);

    const std::string varied = rl::variation_text(e);
    std::printf("%d episodes of %.3g s from %s, %s%s%s actions:\n", episodes, e.episode_seconds, startDescription(e).c_str(),
                varied.c_str(), varied.empty() ? "" : ", ", stochastic ? "sampled" : "deterministic");
    if (verbose || episodes <= 20) {
        std::printf("      seed  result      swing-up  upright  return\n");
        for (const rl::EpisodeResult& ep : r.episodes) {
            const char* what = ep.success ? "balanced" : ep.terminated ? "cut out" : "failed";
            std::printf("  %8llu  %-10s  ", static_cast<unsigned long long>(ep.seed), what);
            if (ep.success) std::printf("%6.2f s", ep.time_to_success);
            else std::printf("       -");
            std::printf("  %6.0f%%  %6.2f\n", 100.0 * ep.upright_fraction, ep.episode_return);
        }
    }
    std::vector<double> times;
    int                 cutOuts = 0, upAtEnd = 0;
    for (const rl::EpisodeResult& ep : r.episodes) {
        if (ep.success) times.push_back(ep.time_to_success);
        cutOuts += ep.terminated ? 1 : 0;
        upAtEnd += ep.upright_at_end ? 1 : 0;
    }
    std::sort(times.begin(), times.end());
    std::printf("  success rate          %.1f%% (%d/%d)\n", 100.0 * r.success_rate, static_cast<int>(times.size()), episodes);
    if (!times.empty())
        std::printf("  time to success       mean %.2f s, median %.2f s, worst %.2f s\n", r.mean_time_to_success,
                    times[times.size() / 2], times.back());
    std::printf("  upright at the end    %d/%d\n", upAtEnd, episodes);
    std::printf("  time spent upright    %.1f%%\n", 100.0 * r.upright_fraction);
    if (e.lqr_handover) std::printf("  LQR in control        %.1f%% of the time\n", 100.0 * r.lqr_fraction);
    std::printf("  safety cut-outs       %d\n", cutOuts);
    std::printf("  mean return           %.3f\n", r.mean_return);
    return 0;
}

}  // namespace

int exportCommand(const std::vector<std::string>& args) {
    std::string path = "policy.ckpt", base;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a == "--out" && i + 1 < args.size()) base = args[++i];
        else if (a.compare(0, 2, "--") != 0) path = a;
        else {
            std::fprintf(stderr, "ppo_train export: %s\n", a == "--out" ? "--out needs a file name" : ("unknown option " + a).c_str());
            return 2;
        }
    }
    rl::Checkpoint ck;
    std::string    error;
    if (!rl::load_checkpoint(path, ck, error)) {
        std::fprintf(stderr, "ppo_train export: %s\n", error.c_str());
        return 1;
    }
    auto strip = [](std::string& s, const char* ext) {
        const size_t n = std::strlen(ext);
        if (s.size() > n && s.compare(s.size() - n, n, ext) == 0) s.erase(s.size() - n);
    };
    if (base.empty()) base = path;
    for (const char* ext : {".ckpt", ".onnx", ".json"}) strip(base, ext);
    const size_t      slash  = path.find_last_of("/\\");
    const std::string source = slash == std::string::npos ? path : path.substr(slash + 1);  // the name only: no local folders

    rl::ExportedFiles files;
    if (!rl::export_policy(ck, source, base, files, error)) {
        std::fprintf(stderr, "ppo_train export: %s\n", error.c_str());
        return 1;
    }
    const rl::EnvConfig& e   = ck.cfg.env;
    const int            act = ck.agent.act_dim();
    std::printf("%s: %d parameters; motors: %s; %s\n", path.c_str(), static_cast<int>(ck.agent.num_params()),
                rl::exported::join(rl::exported::motor_names(e), " and ").c_str(),
                e.lqr_handover ? "LQR handover (its controller is in the .json)" : "no LQR handover");
    std::printf("  %s  (%.1f KB)\n      ONNX model, opset 13, float32: observation [N, %d] -> action [N, %d], value [N, 1],\n"
                "      action_mean [N, %d]; the normaliser is built in\n",
                files.onnx_path.c_str(), files.onnx_bytes / 1024.0, rl::kObsDim, act, act);
    std::printf("  %s  (%.1f KB)\n      the parameters by PyTorch name, the normaliser, the motors,%s the configuration\n"
                "      and %d worked examples\n",
                files.json_path.c_str(), files.json_bytes / 1024.0, e.lqr_handover ? " the LQR," : "",
                static_cast<int>(rl::exported::example_states().size()));
    std::printf("Check them with:  python check_export.py %s\n", files.json_path.c_str());
    return 0;
}

int main(int argc, char** argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    std::string              command = "train";
    if (!args.empty() && args[0].compare(0, 2, "--") != 0) {
        command = args[0];
        args.erase(args.begin());
    }
    if (command == "help" || command == "-h" || command == "/?" ||
        std::find(args.begin(), args.end(), "--help") != args.end()) {
        usage();
        return 0;
    }
    int result = 2;
    if (command == "train") result = trainCommand(args);
    else if (command == "eval") result = evalCommand(args);
    else if (command == "export") result = exportCommand(args);
    else if (command == "options") result = listOptions();
    else {
        std::fprintf(stderr, "ppo_train: unknown command '%s'\n\n", command.c_str());
        usage();
    }
    pauseIfOwnConsole();
    return result;
}
