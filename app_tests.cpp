// ===========================================================================
//  app_tests.cpp - checks of the simulator program itself (app/*.cpp),
//  without its window: what physics_tests.cpp and rl_tests.cpp do not cover.
//
//    set-ups as text      saving and opening give back the very same run
//    CSV export           its rows, their spacing, physics they must obey, rewind
//    rewind               a replay goes through the snapshots exactly
//    undo                 sliders as one step, presets with the whole run
//    Poincare section     one point for a periodic motion, a spray for chaos
//    settings             kept and read back (also with LF line ends, or damaged)
//    themes               text and curves contrast enough with their background
//    ball drop            its physics against other calculations, playing, picking, labels,
//                         and that the pendulum waits exactly as it was
//    hardware bench       every rig, dragging parts, cards, wires and the target, swapping, undo,
//                         replays, files and settings, typed values, and that the pendulum waits
//    circuit lab          every ready circuit, a circuit built with the mouse, typed values, moving groups and
//                         wires, undo, programs, files; kept pictures are what drawing would give, and no
//                         words are cut or lie over each other
//    cameras              a digit written on the sheet before a camera, the view of the network that reads it, windows that
//                         programs open, pictures from files
//    Wi-Fi                a board's page and its button through a real connection of this computer's, the router's panel, its name
//                         and a new one, and a program of this computer's own Python in the simulated network
//    map of chaos         the GPU's single-precision map against a CPU reference
//                         (Direct3D 11, the WARP software device if there is no GPU)
//
//  Build:  build.bat, or
//          g++ -std=c++17 -O2 app_tests.cpp app/*.cpp circuit/*.cpp -o app_tests.exe -ld2d1 -ldwrite
//              -ld3d11 -ldxgi -lshell32 -lole32 -lcomdlg32 -lwindowscodecs -lws2_32
//          (32-bit g++: add -msse2 -mfpmath=sse)
//     or:  cl /std:c++17 /O2 /EHsc /utf-8 app_tests.cpp app\*.cpp circuit\*.cpp
//  Exit code 0 when every check passes. Names of parts (set-ups, csv, rewind, undo, poincare, settings, themes, drop,
//  bench, lab, programs, cameras, wifi, map) on the command line run only those.
// ===========================================================================
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef UNICODE
#define UNICODE
#endif
#include <winsock2.h>   // (before windows.h)

#include "app/lab.hpp"  // the simulator's parts (app/*.cpp), built with this file instead of pendulum_sim.cpp
#include "circuit/cards.hpp"
#include "circuit/infrared.hpp"
#include "circuit/models.hpp"

#include <chrono>
#include <cstdio>
#include <future>
#include <random>

namespace {

int gChecks = 0, gFailed = 0;

void check(bool ok, const char* what, const char* detail = "") {
    ++gChecks;
    if (!ok) ++gFailed;
    std::printf("  [%s] %s%s%s\n", ok ? " OK " : "FAIL", what, *detail ? ": " : "", detail);
}

std::string fmt(const char* f, ...) {
    char    b[512];
    va_list a;
    va_start(a, f);
    std::vsnprintf(b, sizeof(b), f, a);
    va_end(a);
    return b;
}

bool sameState(const dp::State& a, const dp::State& b) {
    return a.th1 == b.th1 && a.th2 == b.th2 && a.w1 == b.w1 && a.w2 == b.w2;
}

std::vector<std::string> split(const std::string& s, char c) {
    std::vector<std::string> out(1);
    for (char ch : s) {
        if (ch == c) out.emplace_back();
        else out.back() += ch;
    }
    return out;
}

// WCAG 2 contrast ratio of two sRGB colours (1 to 21).
double contrast(uint32_t a, uint32_t b) {
    auto lum = [](uint32_t c) {
        double l[3];
        for (int i = 0; i < 3; ++i) {
            const double v = ((c >> (16 - 8 * i)) & 0xFF) / 255.0;
            l[i]           = v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
        }
        return 0.2126 * l[0] + 0.7152 * l[1] + 0.0722 * l[2];
    };
    const double x = lum(a), y = lum(b);
    return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

}  // namespace

namespace dpapp {
// Friend of App (app/app.hpp): the checks see its insides.
struct AppChecks {
    static void run(App& a, int steps) {
        for (int i = 0; i < steps; ++i) a.stepOnce();
    }

    static void setupText() {
        std::printf("Set-ups as text\n");
        for (int p = 0; p < kPresetCount; ++p) {
            App a;
            a.loadPreset(p);
            run(a, 777);  // a moment of the run, not its start
            for (bool oneLine : {false, true}) {
                const std::wstring text = a.setupText(oneLine, L"Check");
                App b;
                const bool ok = b.loadSetupText(text, L"", L"");
                check(ok && std::memcmp(&a.params_, &b.params_, sizeof(dp::Params)) == 0 && sameState(a.sim_.state(), b.sim_.state()) &&
                          a.sim_.integrator() == b.sim_.integrator() && a.sim_.timeStep() == b.sim_.timeStep(),
                      fmt("%ls, %s: the same parameters and moment, to the last bit", kPresets[p].name, oneLine ? "one line" : "file").c_str());
            }
        }
        {  // other settings than a preset's
            App a;
            a.loadPreset(1);
            a.setParamValue(kLength2, 0.73);
            a.setParamValue(kTimeStep, 0.25);
            a.sim_.setIntegrator(dp::Integrator::EulerCromer);
            run(a, 100);
            App b;
            b.loadSetupText(a.setupText(false, L"Changed"), L"", L"");
            check(std::memcmp(&a.params_, &b.params_, sizeof(dp::Params)) == 0 && b.sim_.timeStep() == a.sim_.timeStep() &&
                      b.sim_.integrator() == dp::Integrator::EulerCromer && sameState(a.sim_.state(), b.sim_.state()),
                  "changed length, time step and integrator come back too");
            // Running both on gives the same run: what a shared set-up promises.
            run(a, 3000);
            run(b, 3000);
            check(sameState(a.sim_.state(), b.sim_.state()), "and the two runs stay identical over 3000 more steps");
        }
        {
            App b;
            const bool ok = b.loadSetupText(L"Double Pendulum set-up: arm 1 length = 99 m; angle 1 = 1", L"", L"");
            check(ok && b.params_.arm[0].length == kSliders[kLength1].hi && b.noticeBad_,
                  "a value beyond its slider is kept within it, with a notice saying so");
            check(!b.loadSetupText(L"Hello, this is not a set-up", L"", L"") && b.params_.arm[0].length == kSliders[kLength1].hi,
                  "other text is refused and changes nothing");
        }
    }

    static void csv() {
        std::printf("CSV export\n");
        App a;
        a.loadPreset(0);  // the prototype: no friction, no air
        run(a, 2000);     // 1 s
        size_t            n    = 0;
        const std::string text = a.csvText(n);
        std::vector<std::string> lines = split(text, '\n');
        while (!lines.empty() && lines.back().empty()) lines.pop_back();
        check(n == 101 && lines.size() == n + 1, fmt("1 s gives 101 rows, 0 to 1 s (%zu)", n).c_str());
        const size_t columns = split(lines[0], ',').size();
        bool         shape   = columns == 18;
        double       worstDt = 0.0, worstPos = 0.0, eMin = 1e300, eMax = -1e300;
        double       lastT = -1.0;
        const double L1    = a.params_.arm[0].length;
        for (size_t i = 1; i < lines.size(); ++i) {
            std::vector<std::string> f = split(lines[i], ',');
            if (f.size() != columns || lines[i].back() != '\r') shape = false;
            if (f.size() < 18) break;
            const double t = std::stod(f[0]), th1 = std::stod(f[1]), x1 = std::stod(f[5]), y1 = std::stod(f[6]), e = std::stod(f[13]);
            if (lastT >= 0.0) worstDt = std::max(worstDt, std::fabs(t - lastT - 0.01));
            lastT    = t;
            worstPos = std::max(worstPos, std::fabs(x1 - L1 * std::sin(th1)) + std::fabs(y1 + L1 * std::cos(th1)));
            eMin     = std::min(eMin, e);
            eMax     = std::max(eMax, e);
        }
        check(shape, "a header and 18 columns on every row, with Windows line ends");
        check(worstDt < 1e-6, fmt("rows 10 ms apart (worst off by %.1g s)", worstDt).c_str());
        check(worstPos < 1e-5, fmt("ball 1's position agrees with arm 1's angle (%.1g m)", worstPos).c_str());
        check((eMax - eMin) / eMax < 1e-5, fmt("mechanical energy stays constant without losses (%.2g J spread)", eMax - eMin).c_str());
        a.seek(0.5);
        size_t m = 0;
        a.csvText(m);
        check(m == 51, fmt("rewound to 0.5 s, it exports up to there (%zu rows)", m).c_str());
    }

    static void rewind() {
        std::printf("Rewind\n");
        App a;
        a.loadPreset(0);
        run(a, 8000);  // 4 s
        const dp::State end   = a.sim_.state();
        const double    t     = a.sim_.time();
        const auto      before = gReplayChecks;
        a.seek(1.3);
        check(a.replay_ && std::fabs(a.sim_.time() - 1.3) < 1e-3, "seeking shows the run at 1.3 s");
        while (a.sim_.time() < t - 1e-9) a.stepOnce();
        check(sameState(a.sim_.state(), end), "running on from there arrives exactly where the run was");
        check(gReplayChecks > before && gReplayMisses == 0,
              fmt("the replay met each of %llu snapshots on the way exactly", gReplayChecks - before).c_str());
    }

    static void undo() {
        std::printf("Undo\n");
        App a;
        a.loadPreset(0);
        a.undoQuiet_ = false;
        run(a, 1000);
        a.setParamValue(kLength1, 1.2);  // two quick changes of one slider: one step
        a.setParamValue(kLength1, 1.5);
        a.setParamValue(kBall1, 2.0);
        check(a.undo_.size() == 2, fmt("two changes of a slider in a row are one step (%zu steps)", a.undo_.size()).c_str());
        a.undoRedo(false);
        check(a.params_.arm[0].bobMass == 1.0 && a.params_.arm[0].length == 1.5, "undo: the ball's mass back, the length kept");
        a.undoRedo(false);
        check(a.params_.arm[0].length == 1.0, "undo again: the length back");
        a.undoRedo(true);
        check(a.params_.arm[0].length == 1.5 && a.redo_.size() == 1, "redo: the length again");
        a.undoRedo(false);
        const dp::State s     = a.sim_.state();
        const double    t     = a.sim_.time();
        const size_t    trail = a.trail_.size(), rows = a.log_.size();
        a.loadPreset(3);
        check(a.preset_ == 3 && a.sim_.time() == 0.0, "a preset starts its own run");
        a.undoRedo(false);
        check(a.preset_ == 0 && a.sim_.time() == t && sameState(a.sim_.state(), s) && a.trail_.size() == trail && a.log_.size() == rows,
              "undoing it brings back the run as it was: time, moment, trail and data");
        a.undoRedo(true);
        check(a.preset_ == 3 && a.sim_.time() == 0.0, "redo: the preset again");
        a.setParamValue(kGravity, 5.0);
        check(a.redo_.empty(), "a new change ends what could be redone");
    }

    static void poincare() {
        std::printf("Poincare section\n");
        auto section = [](int preset, size_t want, App& a) {
            a.loadPreset(preset);
            a.poincare_ = true;
            a.sectionTrack();
            const double start = nowSeconds();
            while (a.section_.size() < want && !a.secDone_ && nowSeconds() - start < 60.0) a.sectionCompute();
        };
        {
            App a;
            section(4, 50, a);  // the normal mode: periodic
            double lo2 = 1e9, hi2 = -1e9, loW = 1e9, hiW = -1e9;
            for (const auto& p : a.section_) {
                lo2 = std::min<double>(lo2, p.a2), hi2 = std::max<double>(hi2, p.a2);
                loW = std::min<double>(loW, p.w2), hiW = std::max<double>(hiW, p.w2);
            }
            check(a.section_.size() >= 50, fmt("the normal mode crosses 50 times (%zu)", a.section_.size()).c_str());
            // (The mode is exact only for small swings: at the preset's amplitude it is nearly periodic, and
            // the points make a small loop rather than one point.)
            const double w = std::max(std::fabs(loW), std::fabs(hiW));
            check(hi2 - lo2 < 0.01 && hiW - loW < 0.03 * w,
                  fmt("a nearly periodic motion stays at nearly one point (%.3f rad and %.1f%% of %.2f rad/s across)", hi2 - lo2,
                      100.0 * (hiW - loW) / w, w).c_str());
            // Each point lies where arm 1 swings forward through straight down: check one by a fine run.
            const auto&    p  = a.section_[10];
            dp::Simulation fine = a.sim_;
            fine.setTimeStep(1e-5);
            fine.reset(a.initial_);
            while (fine.time() + fine.timeStep() < p.t) fine.step();
            check(std::fabs(wrapAngle(fine.state().th1)) < 1e-3 && std::fabs(wrapAngle(fine.state().th2) - p.a2) < 1e-3,
                  "a crossing is where a fine run has arm 1 at 0 degrees");
        }
        {
            App a;
            section(0, 300, a);  // the prototype: chaotic
            double lo2 = 1e9, hi2 = -1e9;
            for (const auto& p : a.section_) lo2 = std::min<double>(lo2, p.a2), hi2 = std::max<double>(hi2, p.a2);
            check(hi2 - lo2 > 2.0, fmt("a chaotic motion spreads its points (over %.1f rad of arm 2)", hi2 - lo2).c_str());
            a.loadPreset(1);
            a.sectionTrack();
            check(a.section_.empty(), "another set-up starts the section afresh");
        }
    }

    static void settings() {
        std::printf("Settings\n");
        App a;
        a.loadPreset(2);
        a.showTrail_  = false;
        a.motionBlur_ = true;
        a.poincare_   = true;
        a.folded_[0]  = true;
        a.folded_[1]  = false;
        a.textSize_   = 1.3f;
        theme::apply(true);
        const std::wstring text = a.settingsText(nullptr);
        theme::apply(false);
        for (int lf = 0; lf < 2; ++lf) {
            std::wstring t = text;
            if (lf) t.erase(std::remove(t.begin(), t.end(), L'\r'), t.end());
            App b;
            b.applySettings(t, SW_SHOWNORMAL, false);
            check(b.preset_ == 2 && !b.showTrail_ && b.motionBlur_ && b.poincare_ && b.folded_[0] && !b.folded_[1] &&
                      theme::light && std::fabs(b.textSize_ - 1.3f) < 1e-6f,
                  lf ? "read back with LF line ends" : "kept and read back: preset, view, folds, theme, text size");
            theme::apply(false);
        }
        {  // a set-up of one's own: from its start, with the time scale
            App c;
            c.loadPreset(0);
            c.setParamValue(kLength2, 0.7);
            c.setParamValue(kTimeScale, 0.5);
            run(c, 500);
            App d;
            d.applySettings(c.settingsText(nullptr), SW_SHOWNORMAL, false);
            check(d.params_.arm[1].length == 0.7 && d.timeScale_ == 0.5 && sameState(d.sim_.state(), c.initial_),
                  "a changed set-up comes back from its start, with its time scale");
            theme::apply(false);
        }
        {
            App e;
            e.applySettings(L"Double Pendulum settings\r\nwindow = a b c\r\npreset = 99\r\ntheme = purple\r\ntext size = 900%\r\n"
                            L"set-up = nonsense\r\ntrail = 0\r\n",
                            SW_SHOWNORMAL, false);
            check(e.preset_ == 0 && !e.showTrail_ && e.textSize_ == 1.0f, "damaged lines are skipped, the good ones kept");
            theme::apply(false);
        }
    }

    static void themes() {
        std::printf("Themes\n");
        for (bool light : {false, true}) {
            theme::apply(light);
            const char* n = light ? "light" : "dark";
            struct Pair { const char* what; uint32_t fg, bg; double least; };
            const Pair pairs[] = {
                {"text on the panel", theme::kText, theme::kPanel, 7.0},
                {"muted text on the panel", theme::kMuted, theme::kPanel, 4.5},
                {"muted text on a card", theme::kMuted, theme::kCard, 4.5},
                {"captions on the panel", theme::kCaption, theme::kPanel, 3.0},
                {"button labels", theme::kBtnText, theme::kBtnFill, 4.5},
                {"text over the 3D view (top)", theme::kViewText1, theme::kViewTop, 4.5},
                {"text over the 3D view (bottom)", theme::kViewText1, theme::kViewBottom, 4.5},
                {"arm 1's colour on a card", theme::kArm1, theme::kCard, 3.0},
                {"arm 2's colour on a card", theme::kArm2, theme::kCard, 3.0},
                {"kinetic energy's curve", theme::kKinetic, theme::kCard, 3.0},
                {"potential energy's curve", theme::kPotential, theme::kCard, 3.0},
                {"the configuration chart's curve", theme::kPhase, theme::kCard, 3.0},
                {"the ball drop's heights", theme::kAccent, theme::kCard, 3.0},
                {"the ball drop's elastic forces", theme::kPull, theme::kCard, 3.0},
            };
            for (const Pair& p : pairs) {
                const double c = contrast(p.fg, p.bg);
                check(c >= p.least, fmt("%s: %s (%.1f : 1, at least %.1f)", n, p.what, c, p.least).c_str());
            }
        }
        theme::apply(false);
    }

    // The ball drop laid out as in a window of that size (DIPs), framed, with nothing drawn.
    static void layOut(App& a, float w, float h) {
        a.clientW_ = w;
        a.clientH_ = h;
        a.computeLayout();
        a.autoFrame_ = true;
        a.dropFrame(0.0);
        a.dropCamera(0.0);
        a.view_   = a.viewGoal_;
        a.camera_ = a.cameraFor(a.view_);
    }
    static bool inside(const D2D1_RECT_F& r, D2D1_POINT_2F p) { return p.x >= r.left && p.x <= r.right && p.y >= r.top && p.y <= r.bottom; }

    static void ballDrop() {
        std::printf("Ball drop\n");
        App a, twin;  // the twin never sees a ball fall
        for (App* p : {&a, &twin}) {
            p->loadPreset(1);
            p->undoQuiet_ = false;
            run(*p, 3001);
        }
        check(a.createDeviceIndependentResources(), "fonts to measure the labels with");
        layOut(twin, 1454.0f, 753.0f);
        const auto view = a.viewGoal_ = a.view_;
        a.activate(kBtnDrop);
        layOut(a, 1454.0f, 753.0f);
        check(a.dropOpen_ && a.drops_.size() == static_cast<size_t>(kDropBalls) && a.dropT_ == 0.0 && a.dropPlaying(), "it opens with eight balls, falling");

        // The first touches from 1 m, as a separate calculation with SciPy (an adaptive integrator) gives them.
        const double other[kDropBalls][4] = {{55, 8.55, 4.15, 12.00},   {164, 8.39, 5.03, 60.68},  {190, 4.81, 2.80, 54.62}, {850, 13.74, 9.14, 70.84},
                                             {784, 10.70, 7.27, 76.33}, {1016, 3.45, 1.71, 23.32}, {903, 1.23, 0.77, 74.54}, {2922, 0.45, 0.21, 8.98}};
        int    same = 0;
        double worstFall = 0.0, worstPush = 0.0, worstBalance = 0.0;
        for (int i = 0; i < kDropBalls; ++i) {
            const App::DropRun&   d = a.drops_[static_cast<size_t>(i)];
            const bounce::Bounce& b = d.flight.bounces.front();
            const bounce::Touch&  t = b.touch;
            same += std::lround(t.force) == std::lround(other[i][0]) && std::fabs(1e3 * t.squash - other[i][1]) < 0.0051 &&
                    std::fabs(1e3 * t.contact - other[i][2]) < 0.0051 && std::fabs(1e2 * b.rebound - other[i][3]) < 0.0051;
            // The fall with air drag has a closed form: v = vt sqrt(1 - exp(-2 g h / vt^2)), t = vt / g acosh(exp(g h / vt^2)).
            const double r = d.ball.radius(), m = d.ball.mass, vt2 = 2.0 * m * 9.81 / (1.225 * 0.47 * kPi * r * r), vt = std::sqrt(vt2);
            worstFall = std::max({worstFall, std::fabs(t.speed / (vt * std::sqrt(1.0 - std::exp(-2.0 * 9.81 / vt2))) - 1.0),
                                  std::fabs(b.lands / (vt / 9.81 * std::acosh(std::exp(9.81 / vt2))) - 1.0)});
            // The forces played back turn the ball round: their sum over the touch is its change of momentum.
            double    push = 0.0;
            const int n    = 4000;
            for (int k = 0; k < n; ++k) push += d.flight.at(b.lands + (k + 0.5) / n * t.contact).force * t.contact / n;
            worstPush    = std::max(worstPush, std::fabs(push / (m * (t.speed + t.after.v + 9.81 * t.contact)) - 1.0));
            worstBalance = std::max(worstBalance, std::fabs(d.flight.drop.balance));
        }
        check(same == kDropBalls, fmt("force, squash, touch and rebound as calculated separately, for %d of 8 balls", same).c_str());
        check(worstFall < 1e-9, fmt("the falls agree with their closed form (%.1g off at worst)", worstFall).c_str());
        check(worstPush < 2e-3, fmt("the forces shown add up to each ball's change of momentum (%.1g off at worst)", worstPush).c_str());
        check(worstBalance < 1e-6, fmt("no energy is missing after the bounce (%.1g of it at worst)", worstBalance).c_str());

        // Playing it at 60 frames a second.
        double from = 1e9, to = 0.0;
        for (const App::DropRun& d : a.drops_) {
            from = std::min(from, d.flight.bounces.front().lands);
            to   = std::max(to, d.flight.bounces.front().leaves);
        }
        int slow = 0, frames = 0;
        for (; a.dropPlaying() && frames < 10000; ++frames) {
            slow += a.dropT_ >= from && a.dropT_ <= to;
            a.dropFrame(1.0 / 60.0);
        }
        check(std::abs(slow - 150) <= 2 && a.dropT_ == a.dropEnd_ && !a.dropPlaying() && !a.viewMoving(),
              fmt("the first touches take %.2f s in slow motion; then all lie still (after %.1f s)", slow / 60.0, frames / 60.0).c_str());
        a.dropActivate(kBtnPause);
        check(a.dropT_ == 0.0 && a.dropPlaying(), "Space then drops them again");
        a.dropActivate(kBtnDropSlow);
        for (int i = 0; i < 60; ++i) a.dropFrame(1.0 / 60.0);
        check(std::fabs(a.dropT_ - 1.0) < 1e-9, "without slow motion, a second takes a second");
        a.dropActivate(kBtnDropSlow);
        a.dropT_ = from - 0.05;
        const double t0 = a.dropT_;
        for (int i = 0; i < 40; ++i) a.dropKey(VK_RIGHT, true);
        const double t1 = a.dropT_;
        for (int i = 0; i < 40; ++i) a.dropKey(VK_LEFT, true);
        check(a.dropPaused_ && t1 > from && std::fabs(a.dropT_ - t0) < 1e-6,
              fmt("40 steps on and 40 back, through the landing, arrive where they began (%.1g s off)", std::fabs(a.dropT_ - t0)).c_str());

        // The view and the labels, in a usual window, the smallest one and a full screen.
        const float  windows[3][2] = {{1454.0f, 753.0f}, {960.0f, 590.0f}, {1920.0f, 1080.0f}};
        const double heights[4]    = {1.0, 0.1, 3.0, 1.0};
        int          framed = 0, found = 0, close = 0, clash = 0, named = 0, lanes = 0;
        a.dropT_ = 0.0;
        for (const float* w : windows)
            for (const double h : heights) {
                a.setParamValue(kDropHeight, h);
                layOut(a, w[0], w[1]);
                a.makeDropCurves();
                v3d::V3       pts[32];
                D2D1_POINT_2F p{};
                const int     n  = a.dropFramePoints(pts);
                bool          in = true;
                for (int i = 0; i < n; ++i) in = in && a.onCanvas(pts[i], p) && inside(a.canvas_, p);
                framed += in;
                for (int i = 0; i < kDropBalls; ++i)
                    for (const double t : {0.0, 0.3, 0.8}) {  // 't' as a share of the drop
                        a.dropT_ = t * a.dropEnd_;
                        found += a.onCanvas(a.dropCentre(i, a.dropT_), p) && a.hitDrop(p.x, p.y) == i;
                    }
                a.dropT_ = 0.0;
                const D2D1_RECT_F plot = a.dropHeightPlot();
                for (int i = 0; i < kDropBalls; ++i) lanes += a.dropLaneAt(plot.top + (plot.bottom - plot.top) * (static_cast<float>(i) + 0.5f) / 8.0f) == i;
                for (size_t i = 0; i < a.dropLabels_.size(); ++i) {
                    const D2D1_RECT_F& l = a.dropLabels_[i].at;
                    const float        lx = 0.5f * (l.left + l.right), ly = 0.5f * (l.top + l.bottom);
                    clash += !inside(a.phaseRect_, {l.left, l.top}) || !inside(a.phaseRect_, {l.right, l.bottom}) || a.hitDropCurve(lx, ly) != a.dropLabels_[i].ball;
                    for (size_t k = 0; k < i; ++k) {
                        const D2D1_RECT_F& o = a.dropLabels_[k].at;
                        clash += l.left < o.right && o.left < l.right && l.top < o.bottom && o.top < l.bottom;
                    }
                }
                named += static_cast<int>(a.dropLabels_.size());
                for (int i = 0; i < kDropBalls; ++i) {  // up close: the whole ball, large
                    a.dropPick(i);
                    layOut(a, w[0], w[1]);
                    const v3d::V3 c = a.dropCentre(i, a.drops_[static_cast<size_t>(i)].flight.bounces.front().lands);
                    const float   r = a.dropRadius(i);
                    D2D1_POINT_2F lo{}, hi{};
                    close += a.onCanvas(c - v3d::V3{0.0f, 0.0f, r}, lo) && a.onCanvas(c + v3d::V3{0.0f, 0.0f, r}, hi) && inside(a.canvas_, lo) &&
                             inside(a.canvas_, hi) && lo.y - hi.y > 0.2f * a.canvas_.bottom;
                    a.dropPick(i);
                }
            }
        check(framed == 12, fmt("the asphalt and every ball are in the view, from 0.1, 1 and 3 m in three windows (%d of 12)", framed).c_str());
        check(found == 12 * 24, fmt("the mouse finds each ball where it is shown (%d of 288)", found).c_str());
        check(close == 12 * 8, fmt("up close, each ball fills a fifth of the view or more, all of it in there (%d of 96)", close).c_str());
        check(lanes == 12 * 8, fmt("the mouse finds each ball's lane in the height chart (%d of 96)", lanes).c_str());
        check(named == 12 * 8 && clash == 0, fmt("the force chart names all eight balls, no name over another (%d of 96, %d clashes)", named, clash).c_str());

        a.orbit(500.0f, -2000.0f);
        const bool above = a.viewGoal_.pitch == 0.0f;
        a.snapView(6);
        a.view_ = a.viewGoal_;
        a.orbit(0.0f, 30.0f);
        check(above && a.viewGoal_.pitch < -1.0f, "the view turns down to the asphalt, not under it; from the bottom view it turns back up");
        a.cameraView();

        // Moving along the height chart, and picking with the keys.
        layOut(a, 1454.0f, 753.0f);
        a.dropActivate(kBtnReset);
        const D2D1_RECT_F plot = a.dropHeightPlot();
        a.beginScrub(0.25f * (3.0f * plot.left + plot.right));
        const bool held = std::fabs(a.dropT_ - 0.25 * a.dropEnd_) < 1e-5 && !a.dropPlaying();
        a.scrubTo(plot.right + 500.0f);
        const bool last = a.dropT_ == a.dropEnd_;
        a.scrubTo(plot.left - 500.0f);
        a.endScrub();
        ReleaseCapture();
        check(held && last && a.dropT_ == 0.0 && a.dropPlaying(), "dragging along the height chart goes to that moment; let go, it plays on");
        a.dropT_ = 2.0;
        a.dropKey('7', false);
        check(a.dropBall_ == 6 && a.dropT_ == 0.0 && a.dropStop() == a.drops_[6].flight.end(), "7 shows the golf ball up close, from the start");
        a.dropKey('2', false);
        const bool other2 = a.dropBall_ == 1;
        a.dropKey('2', false);
        check(other2 && a.dropBall_ == -1, "2 the tennis ball; 2 again all of them");

        // The sliders: what is shown is worked out for them.
        double psi = 0.0, cm = 0.0;
        check(parseTyped(kDropPressure, L"0.55 bar", 1.0, psi) && std::fabs(psi - 7.977) < 1e-3 && parseTyped(kDropHeight, L"205 cm", 1.0, cm) &&
                  std::fabs(cm - 2.05) < 1e-12, "typed values: 0.55 bar is 7.98 psi, 205 cm is 2.05 m");
        const auto runs = a.dropRuns_;
        const std::vector<bounce::Moment> steel = a.drops_[kDropSteel].flight.path;
        a.setParamValue(kDropPressure, 11.0);
        a.setParamValue(kDropPressure, 12.0);
        a.dropFrame(0.0);
        check(a.dropRuns_ == runs + 1 && steel.size() == a.drops_[kDropSteel].flight.path.size() && a.drops_[kDropBasketball].flight.drop.rebound > 0.75,
              "a harder basketball bounces higher; two changes in a frame are worked out once");
        a.setParamValue(kDropHeight, 2.05);
        a.setParamValue(kDropAir, 0.0);
        a.setParamValue(kDropGravity, 1.62);
        a.dropFrame(0.0);
        bool as = true;
        for (int i = 0; i < kDropBalls; ++i) {
            const App::DropRun& d = a.drops_[static_cast<size_t>(i)];
            const bounce::Drop  o = bounce::Faller(i == kDropBasketball ? bounce::basketball(12.0 * bounce::kPsi) : bounce::eightBalls()[static_cast<size_t>(i)],
                                                  bounce::kAsphalt, 0.0, 1.62).drop(2.05);
            as = as && o.rebound == d.flight.drop.rebound && o.first.force == d.flight.drop.first.force && o.bounces == d.flight.drop.bounces;
        }
        check(as, "from 2.05 m on the Moon: the same as ball_drop.hpp gives directly, to the last bit");

        // The pendulum's keys do nothing to it meanwhile, and it goes on as if it had never waited.
        for (const int key : {'A', 'C', 'G', 'I', 'K', 'P', 'T'}) a.dropKey(static_cast<WPARAM>(key), false);
        for (int i = 0; i < 30; ++i) a.dropFrame(1.0 / 60.0);
        a.dropPick(3);
        a.dropKey(VK_ESCAPE, false);
        const bool stays = a.dropOpen_ && a.dropBall_ == -1;
        check(a.settingsText(nullptr) == twin.settingsText(nullptr), "closed there, the program would keep the same settings as at the pendulum");
        a.dropKey(VK_ESCAPE, false);
        check(stays && !a.dropOpen_, "Esc: back to all the balls, then to the pendulum");
        check(a.settingsText(nullptr) == twin.settingsText(nullptr) && App::sameView(a.viewGoal_, view) && a.undo_.size() == twin.undo_.size() &&
                  a.trail_.size() == twin.trail_.size() && a.log_.size() == twin.log_.size(),
              "its settings, view, undo steps, trail and data are as they were left");
        run(a, 4000);
        run(twin, 4000);
        check(sameState(a.sim_.state(), twin.sim_.state()) && a.sim_.time() == twin.sim_.time(), "and it swings on exactly as one that never waited");
    }

    // The hardware bench laid out as in a window of that size (DIPs), framed, with nothing drawn.
    static void layOutBench(App& a, float w, float h) {
        a.clientW_ = w;
        a.clientH_ = h;
        a.computeLayout();
        a.autoFrame_ = true;
        a.updateCamera(0.0);
        a.view_   = a.viewGoal_;
        a.camera_ = a.cameraFor(a.view_);
    }
    // Drags with the left button, as the window passes it on; `steps` of the simulation go by at each of ten stops.
    static void drag(App& a, D2D1_POINT_2F from, D2D1_POINT_2F to, int steps = 0) {
        a.onMouseMove(from.x, from.y);
        a.onMouseDown(from.x, from.y, false);
        for (int i = 1; i <= 10; ++i) {
            const float u = 0.1f * static_cast<float>(i);
            a.onMouseMove(from.x + (to.x - from.x) * u, from.y + (to.y - from.y) * u);
            run(a, steps);
        }
        a.onMouseUp(to.x, to.y);
    }
    static void click(App& a, D2D1_POINT_2F at) {
        a.onMouseMove(at.x, at.y);
        a.onMouseDown(at.x, at.y, false);
        a.onMouseUp(at.x, at.y);
    }
    static D2D1_POINT_2F mid(const D2D1_RECT_F& r) { return {0.5f * (r.left + r.right), 0.5f * (r.top + r.bottom)}; }
    static std::string   onBench(const App& a) { return hw::toText(a.bench_); }
    static bool          has(const App& a, int item) {
        return std::any_of(a.bench_.parts.begin(), a.bench_.parts.end(), [&](const hw::Part& p) { return p.item == item; });
    }
    // The place of a part's card, port, or tile on the shelf (which is scrolled to it).
    static D2D1_POINT_2F cardOf(const App& a, int id) {
        const hw::Part* p = a.bench_.find(id);
        return a.fromBoard({p->x + 0.55f * hw::kCardW, p->y + 0.4f * hw::kCardH});
    }
    static D2D1_POINT_2F portOf(const App& a, int id, int port) { return a.fromBoard(App::portPlace(*a.bench_.find(id), port)); }
    static D2D1_POINT_2F tileOf(App& a, int item) {
        for (int tab = 1; tab < 7; ++tab) {
            a.shelfTab_ = tab;
            const std::vector<int> items = a.shelfItems();
            const auto             at    = std::find(items.begin(), items.end(), item);
            if (at == items.end()) continue;
            const int i    = static_cast<int>(at - items.begin());
            a.shelfScroll_ = 0.0f;
            a.shelfScroll_ = std::max(0.0f, a.shelfTile(i).bottom - a.shelfRoom().bottom);
            return mid(a.shelfTile(i));
        }
        return {};
    }
    static bool sameHardware(const App& a, const App& b) {
        bool same = a.hwState_.joules == b.hwState_.joules && a.hwState_.phase == b.hwState_.phase;
        for (int j = 0; j < 2; ++j) {
            const hw::AxisState &p = a.hwState_.a[j], &q = b.hwState_.a[j];
            same = same && p.torque == q.torque && p.amps == q.amps && p.winding == q.winding && p.angle == q.angle && p.ref == q.ref;
        }
        return same;
    }

    static void hardwareBench() {
        std::printf("Hardware bench\n");
        App a, twin;  // the twin never opens the bench
        for (App* p : {&a, &twin}) {
            p->loadPreset(1);
            p->undoQuiet_ = false;
            run(*p, 3001);
        }
        check(a.createDeviceIndependentResources(), "fonts to measure the labels with");
        a.activate(kBtnBench);
        layOutBench(a, 1454.0f, 753.0f);
        check(a.benchOpen_ && a.sim_.time() == 0.0 && !a.paused_ && a.bench_.parts.size() == 5 && a.undo_.empty(),
              "it opens with a rig of its own, running from the start");

        // Every rig to start with, run as in the window.
        const wchar_t* const expected[hw::kStarterCount] = {L"BALANCING", L"HOLDING", L"FOLLOWING THE BEAT", L"HOLDING", L"FOLLOWING THE BEAT",
                                                            L"BALANCING"};
        for (int i = 0; i < hw::kStarterCount; ++i) {
            a.onKey(static_cast<WPARAM>('1' + i), 0);
            run(a, 32000);  // 8 s
            uint32_t           color  = 0;
            const std::wstring status = a.benchStatus(color);
            const bool fine = a.findings_.size() == 1 && a.findings_[0].level == hw::kFine;
            check(status == expected[i] && fine && !a.sim_.diverged(),
                  fmt("%d, %s: after 8 s it says %ls, and the review finds nothing", i + 1, hw::kStarters[i].name, status.c_str()).c_str());
        }

        // The mouse finds everything where it is shown, in a usual window, the smallest one and a full screen.
        const float windows[3][2] = {{1454.0f, 753.0f}, {960.0f, 590.0f}, {1920.0f, 1080.0f}};
        int cards = 0, ports = 0, wires = 0, bodies = 0, cardsHit = 0, portsHit = 0, wiresHit = 0, bodiesHit = 0, hidden = 0, framed = 0, tiles = 0,
            tilesHit = 0;
        for (const float* w : windows)
            for (int i = 0; i < hw::kStarterCount; ++i) {
                a.loadStarter(i);
                run(a, 4000);
                layOutBench(a, w[0], w[1]);
                const D2D1_RECT_F room = a.boardRoom();
                for (const hw::Part& p : a.bench_.parts) {
                    const D2D1_POINT_2F c = cardOf(a, p.id);
                    ++cards;
                    cardsHit += inside(room, a.fromBoard({p.x, p.y})) && inside(room, a.fromBoard({p.x + hw::kCardW, p.y + hw::kCardH})) &&
                                a.benchSpot(c.x, c.y) == App::Spot{App::Spot::kCard, p.id, -1};
                    int       list[6];
                    const int n = hw::portsOf(p, list);
                    for (int k = 0; k < n; ++k) {
                        const D2D1_POINT_2F q = portOf(a, p.id, list[k]);
                        ++ports;
                        portsHit += a.benchSpot(q.x, q.y) == App::Spot{App::Spot::kPort, p.id, list[k]};
                    }
                }
                std::vector<D2D1_POINT_2F> path;
                for (size_t k = 0; k < a.bench_.wires.size(); ++k) {
                    a.wireRoute(k, path);
                    const hw::Wire& wire = a.bench_.wires[k];
                    bool            hit  = false;
                    for (const D2D1_POINT_2F& q : path) {
                        const D2D1_POINT_2F c = a.fromBoard(q);
                        hit = hit || a.benchSpot(c.x, c.y) == App::Spot{App::Spot::kWire, static_cast<int>(k), -1};
                        for (const hw::Part& p : a.bench_.parts)
                            hidden += p.id != wire.from && p.id != wire.to && q.x > p.x && q.x < p.x + hw::kCardW && q.y > p.y &&
                                q.y < p.y + hw::kCardH;
                    }
                    ++wires;
                    wiresHit += hit;
                }
                std::vector<App::Body> seen = a.floorBodies();
                App::Body              b;
                for (int j = 0; j < 2; ++j) {
                    if (a.motorBody(j, b)) seen.push_back(b);
                    if (a.sensorBody(j, b)) seen.push_back(b);
                }
                for (const App::Body& q : seen) {
                    // (Its middle, or a corner that sticks out behind the others.)
                    bool hit = false;
                    for (float u = -0.9f; u < 1.0f; u += 0.3f)
                        for (float v = -0.9f; v < 1.0f; v += 0.3f)
                            for (float t : {-0.95f, 0.95f}) {
                                D2D1_POINT_2F at{};
                                if (a.onCanvas(q.c + q.ax * u + q.az * v + q.ay * t, at)) hit = hit || a.hitBody(at.x, at.y) == q.part;
                            }
                    ++bodies;
                    bodiesHit += hit;
                }
                const D2D1_RECT_F scope = a.scopeRect();
                bool              clear = true;
                for (int k = 0; k < 32; ++k) {  // wherever the arms get
                    const float   t = 2.0f * v3d::kPiF * static_cast<float>(k) / 32.0f;
                    D2D1_POINT_2F at{};
                    clear = clear && a.onCanvas({a.rig_.S * std::cos(t), a.rig_.y2, a.rig_.H + a.rig_.S * std::sin(t)}, at) &&
                            inside(a.canvas_, at) && !inside(scope, at);
                }
                framed += clear;
            }
        for (int item = 0; item < hw::kItemCount; ++item) {
            if (hw::kCatalogue[item].kind == hw::kPendulum) continue;
            const D2D1_POINT_2F at = tileOf(a, item);
            ++tiles;
            tilesHit += a.benchSpot(at.x, at.y) == App::Spot{App::Spot::kTile, item, -1};
        }
        check(cardsHit == cards && portsHit == ports,
              fmt("the mouse finds every card and port where it is shown (%d of %d, %d of %d)", cardsHit, cards, portsHit, ports).c_str());
        check(wiresHit == wires && hidden == 0,
              fmt("and every wire; none runs under a card that is not its own (%d of %d, %d points under one)", wiresHit, wires, hidden).c_str());
        check(bodiesHit == bodies && tilesHit == tiles,
              fmt("and every part in the view and on the shelf (%d of %d, %d of %d)", bodiesHit, bodies, tilesHit, tiles).c_str());
        check(framed == 3 * hw::kStarterCount, fmt("wherever the arms get is in the view, beside the scope (%d of 18)", framed).c_str());

        // Parts from the shelf: every one onto the board, and what goes on a joint onto both joints. Each is one step to undo.
        a.loadStarter(1);
        layOutBench(a, 1454.0f, 753.0f);
        const std::string workshop = onBench(a);
        int onto = 0, back = 0, all = 0, mounted = 0, unmounted = 0, joints = 0;
        for (int item = 0; item < hw::kItemCount; ++item) {
            const int kind = hw::kCatalogue[item].kind;
            if (kind == hw::kPendulum) continue;
            const size_t steps = a.undo_.size();
            drag(a, tileOf(a, item), {0.5f * (a.board_.left + a.board_.right), a.board_.bottom - 24.0f});
            ++all;
            const bool same = a.undo_.size() == steps;  // (the computer that is there already)
            onto += has(a, item) && a.undo_.size() <= steps + 1;
            if (!same) a.undoRedo(false);
            back += onBench(a) == workshop;
            layOutBench(a, 1454.0f, 753.0f);
            if (kind != hw::kMotor && kind != hw::kServo && kind != hw::kSensor) continue;
            for (int j = 0; j < 2; ++j) {
                D2D1_POINT_2F at{};
                a.jointPlace(j, at);
                drag(a, tileOf(a, item), at);
                const hw::Part* there = a.bench_.onJoint(j, kind == hw::kSensor);
                ++joints;
                mounted += there && there->item == item && a.picked_ == there->id;
                a.undoRedo(false);
                unmounted += onBench(a) == workshop;
            }
        }
        check(onto == all && back == all,
              fmt("each part of the shelf can be dragged onto the board, and undone (%d and %d of %d)", onto, back, all).c_str());
        check(mounted == joints && unmounted == joints,
              fmt("each motor, servo and sensor onto either joint, and undone (%d and %d of %d)", mounted, unmounted, joints).c_str());

        // A click on the shelf puts a motor in the place of the one picked.
        const int re30 = hw::findItem("maxon-re30-gp32");
        a.pickPart(a.bench_.actuator(1)->id);
        click(a, tileOf(a, re30));
        check(a.bench_.actuator(1)->item == re30 && a.bench_.into(a.bench_.actuator(1)->id, hw::iPhase),
              "a click on the shelf swaps the motor picked; its wires stay");
        a.undoRedo(false);

        // Cards: moved, onto the shelf, and what is picked with the keys.
        const hw::Part        lipo = a.bench_.parts[3];
        const dp::State       still = a.sim_.state();
        const D2D1_POINT_2F   at   = cardOf(a, lipo.id);
        a.boardFitted_ = false;
        drag(a, at, {at.x + 100.0f, at.y + 170.0f});
        const hw::Part* moved = a.bench_.find(lipo.id);
        const float     mx = moved->x - lipo.x - 100.0f / a.boardZoom_, my = moved->y - lipo.y - 170.0f / a.boardZoom_;
        check(std::fabs(mx) <= 0.5f * hw::kGrid + 0.01f && std::fabs(my) <= 0.5f * hw::kGrid + 0.01f && moved->x == hw::snapped(moved->x) &&
              sameState(still, a.sim_.state()),
              fmt("a card goes where it is dragged, to the grid (%.1f and %.1f units off); the run is not disturbed", static_cast<double>(mx),
                  static_cast<double>(my)).c_str());
        a.undoRedo(false);
        layOutBench(a, 1454.0f, 753.0f);
        const size_t steps = a.undo_.size();
        drag(a, cardOf(a, lipo.id), {60.0f, 500.0f});
        const bool gone = !a.bench_.find(lipo.id) && a.undo_.size() == steps + 1 && a.findings_[0].level == hw::kProblem;
        a.undoRedo(false);
        check(gone && onBench(a) == workshop,
              "a card dragged onto the shelf is off the bench, and the review misses it; one step back brings it home");
        a.boardFitted_ = true;
        layOutBench(a, 1454.0f, 753.0f);

        // Wires: plugged in, refused, unplugged, picked and deleted.
        const int uno = a.bench_.computer()->id, driver = a.bench_.parts[5].id, motor = a.bench_.actuator(0)->id;
        drag(a, portOf(a, uno, hw::iPower), portOf(a, lipo.id, hw::oPower));
        const hw::Wire* fed = a.bench_.into(uno, hw::iPower);
        check(fed && fed->from == lipo.id && a.benchRig_.computerSupply >= 0, "a wire dragged from the computer to the battery runs it from there");
        a.undoRedo(false);
        a.notice_.clear();
        drag(a, portOf(a, uno, hw::oControl), portOf(a, motor, hw::iPhase));
        check(onBench(a) == workshop && a.noticeBad_ && !a.notice_.empty(),
              fmt("one that makes no sense is refused: \"%ls\"", a.notice_.c_str()).c_str());
        drag(a, portOf(a, driver, hw::iPower), {0.5f * (a.board_.left + a.board_.right), a.board_.bottom - 20.0f});
        const bool out = !a.bench_.into(driver, hw::iPower);
        a.undoRedo(false);
        check(out && onBench(a) == workshop, "a wire's end pulled off a part and let go is unplugged");
        std::vector<D2D1_POINT_2F> path;
        a.wireRoute(0, path);
        const hw::Wire first = a.bench_.wires[0];
        for (const D2D1_POINT_2F& q : path) {
            const D2D1_POINT_2F c = a.fromBoard(q);
            if (a.benchSpot(c.x, c.y) == App::Spot{App::Spot::kWire, 0, -1}) click(a, c);
        }
        const bool chosen = a.wirePicked_ && a.pickedWire_ == first;
        a.onKey(VK_DELETE, 1 << 24);  // (the key above the arrows, not the numpad's)
        const bool cut = std::find(a.bench_.wires.begin(), a.bench_.wires.end(), first) == a.bench_.wires.end();
        a.undoRedo(false);
        check(chosen && cut && onBench(a) == workshop, "a click picks a wire, and Delete unplugs it");

        // In the view: the motors change places, the ring is dragged, a ball is pulled at.
        a.loadStarter(3);
        run(a, 8000);
        layOutBench(a, 1454.0f, 753.0f);
        const int shoulder = a.bench_.actuator(0)->id, elbow = a.bench_.actuator(1)->id;
        App::Body     servo;
        D2D1_POINT_2F grip{}, joint{};
        a.motorBody(0, servo);
        bool found = false;
        for (float u = -0.9f; u < 1.0f && !found; u += 0.2f)
            for (float v = -0.9f; v < 1.0f && !found; v += 0.2f)
                found = a.onCanvas(servo.c + servo.ax * u + servo.az * v - servo.ay, grip) &&
                        a.benchSpot(grip.x, grip.y) == App::Spot{App::Spot::kBody, shoulder, -1};
        a.jointPlace(1, joint);
        drag(a, grip, joint);
        const bool changed = a.bench_.actuator(0)->id == elbow && a.bench_.actuator(1)->id == shoulder;
        a.undoRedo(false);
        check(found && changed && a.bench_.actuator(0)->id == shoulder, "the shoulder's servo dragged onto the elbow: the two change places");
        double worst = 0.0;
        for (const auto& to : {std::pair<double, double>{-0.3, 0.2}, {0.1, 0.5}, {0.42, -0.1}, {-0.2, -0.35}}) {
            D2D1_POINT_2F ring[3], goal{};
            float         r = 0.0f;
            a.targetPlace(ring, r);
            a.onCanvas({static_cast<float>(to.first), a.rig_.y2, a.rig_.H + static_cast<float>(to.second)}, goal);
            drag(a, ring[2], goal, 100);
            run(a, 12000);  // 3 s
            const dp::Kinematics k = dp::kinematics(a.sim_.model(), a.sim_.state());
            worst = std::max(worst, std::hypot(k.tip.x - to.first, k.tip.y - to.second));
        }
        check(worst < 0.01, fmt("the ring is dragged about, and the end of the arms goes there (within %.1f mm)", 1e3 * worst).c_str());
        const double before = a.sim_.state().th1;
        a.jointPlace(1, joint);
        a.onMouseMove(joint.x, joint.y);
        a.onMouseDown(joint.x, joint.y, false);
        const bool holds = a.grab_.spot == App::Spot{App::Spot::kBall, 1, -1};
        a.onMouseMove(joint.x + 90.0f, joint.y - 60.0f);
        run(a, 1200);
        const double pulled = std::fabs(a.sim_.state().th1 - before) / hw::kDeg;
        a.onMouseUp(joint.x + 90.0f, joint.y - 60.0f);
        run(a, 8000);
        const double after = std::fabs(a.sim_.state().th1 - before) / hw::kDeg;
        check(holds && pulled > 0.5 && after < 0.3,
              fmt("pulled at by the mouse the arm gives %.1f degrees, and goes back (%.2f off)", pulled, after).c_str());

        // Rewinding goes through all of it again, to the last bit: the parts and values changed on the way, and the pull.
        a.loadStarter(1);
        run(a, 4000);
        a.pullTo(2, 0.3f, 0.1f);
        run(a, 2000);
        a.pullTo(0, 0.0f, 0.0f);
        run(a, 3000);
        a.pickPart(a.bench_.actuator(0)->id);
        a.onKey(VK_OEM_6, 0);  // ]: the next motor
        run(a, 3000);
        a.setParamValue(kBench0 + hw::gTarget1, 40.0);
        a.setParamValue(kBall2, 0.06);
        run(a, 6000);
        App copy;  // (only its state, to compare with)
        copy.hwState_ = a.hwState_;
        const dp::State   end    = a.sim_.state();
        const double      t      = a.sim_.time();
        const std::string last   = onBench(a);
        const auto        checks = gReplayChecks, misses = gReplayMisses;
        a.seek(0.6);
        const bool early = std::fabs(a.sim_.time() - 0.6) < 1e-3 && onBench(a) == workshop && a.params_.arm[1].bobMass != 0.06;
        while (a.sim_.time() < t - 1e-9) a.stepOnce();
        check(early && sameState(a.sim_.state(), end) && sameHardware(a, copy) && onBench(a) == last && gReplayChecks > checks &&
              gReplayMisses == misses,
              fmt("rewound over a pull, a new motor and new values, it replays exactly, through %llu snapshots", gReplayChecks - checks).c_str());

        // Saved and opened: the same bench, and the same run from there on.
        for (const bool oneLine : {false, true}) {
            App b;
            const bool ok = b.loadSetupText(a.setupText(oneLine, L"Check"), L"", L"");
            App c;
            c.loadSetupText(a.setupText(oneLine, L"Check"), L"", L"");
            const bool same = ok && b.benchOpen_ && onBench(b) == onBench(a) && std::memcmp(&a.params_, &b.params_, sizeof(dp::Params)) == 0 &&
                              sameState(a.sim_.state(), b.sim_.state());
            run(b, 4000);
            run(c, 4000);
            check(same && sameState(b.sim_.state(), c.sim_.state()) && sameHardware(b, c),
                  oneLine ? "the same as one line of text"
                  : "saved and opened, it is the same bench, pendulum and moment, and runs the same each time");
            b.loadSetupText(twin.setupText(oneLine, L"Check"), L"", L"");
            check(!b.benchOpen_ && b.params_.arm[0].length == twin.params_.arm[0].length,
                  oneLine ? "and a pendulum's line of text" : "a set-up without hardware opens at the pendulum");
        }
        {
            App b;
            b.applySettings(a.settingsText(nullptr), SW_SHOWNORMAL, false);
            const bool there = b.benchOpen_ && onBench(b) == onBench(a) && b.sim_.time() == 0.0;
            b.openBench(false);
            check(there && !b.benchOpen_ && b.preset_ == 1, "the settings bring back the bench that was open, and the pendulum behind it");
            App c;
            c.applySettings(b.settingsText(nullptr), SW_SHOWNORMAL, false);
            const bool closed = !c.benchOpen_;
            c.openBench(true);
            check(closed && onBench(c) == onBench(a), "and one that was closed, when it is opened again");
            theme::apply(false);
        }
        {  // its data
            size_t            n    = 0;
            const std::string text = a.csvText(n);
            const std::vector<std::string> lines = split(text, '\n');
            const size_t columns = split(lines[0], ',').size();
            bool         good    = n > 100 && columns == 27;
            double       volts   = 0.0, off = 1e9;
            for (size_t i = 1; i + 1 < lines.size(); ++i) {
                const std::vector<std::string> f = split(lines[i], ',');
                good = good && f.size() == columns;
                if (!good) break;
                volts = std::max(volts, std::stod(f[24]));
                off   = std::max(std::fabs(std::stod(f[1]) - std::stod(f[18])), std::fabs(std::stod(f[2]) - std::stod(f[19])));
            }
            check(good && volts > 11.0 && volts < 13.0, fmt("CSV: 27 columns on each of %zu rows, with the supply's voltage (%.1f V)", n, volts).c_str());
            check(off < 0.05, fmt("and at the end both arms are where the program wants them (%.3f rad off)", off).c_str());
        }

        // Values are shown as they are read back: every field of every part, at its catalogue value and its ends.
        int fields = 0, read = 0;
        auto reads = [&](const hw::Field& f, double v) {
            double       unit = 1.0, got = 0.0;
            std::wstring unitText;
            const std::wstring typed = fieldTyped(f, v, unit, unitText);
            const bool   bare = parseField(f, typed, unit, got) &&
                                std::fabs(got - v) <= 0.006 * std::max(std::fabs(v), 1e-3 * (f.hi - f.lo)) + 0.51 * (fieldRound(f, v) != v);
            ++fields;
            read += bare;
            if (!bare) std::printf("       %s: %.6g is written \"%ls\", read as %.6g\n", f.label, v, typed.c_str(), got);
        };
        for (int item = 0; item < hw::kItemCount; ++item) {
            int              n    = 0;
            const hw::Field* list = hw::fieldsOf(hw::kCatalogue[item].kind, n);
            for (int i = 0; i < n; ++i)
                if (hw::fieldApplies(hw::kCatalogue[item], i)) reads(list[i], hw::kCatalogue[item].v[i]);
        }
        for (const hw::Field& f : hw::kProgramFields)
            for (double v : {f.lo, f.hi}) reads(f, v);
        check(read == fields, fmt("a value typed as it is shown is that value (%d of %d)", read, fields).c_str());
        double nm = 0.0, rpm = 0.0;
        const hw::Field* actuator = nullptr;
        int              count    = 0;
        actuator = hw::fieldsOf(hw::kMotor, count);
        check(parseField(actuator[hw::aTorque], L"11 kg cm", 1.0, nm) && std::fabs(nm - 1.0787) < 1e-3 &&
              parseField(actuator[hw::aRpm], L"10 rad/s", 1.0, rpm) && std::fabs(rpm - 95.49) < 0.01,
              "typed values: 11 kg cm is 1.08 N m, 10 rad/s is 95.5 rpm");

        // A hundred and fifty changes at random; undone one by one each bench comes back, and redone the last.
        a.loadStarter(1);
        a.undo_.clear();
        std::mt19937 random(7);
        auto         pick = [&](int n) { return static_cast<int>(random() % static_cast<unsigned>(n)); };
        std::vector<std::string> were;
        bool                     sound = true;
        while (were.size() < 150) {
            const std::string was    = onBench(a);
            const size_t      before2 = a.undo_.size();
            a.undoGroup_ = -1;
            switch (pick(9)) {
            case 0: a.pickPart(a.bench_.parts[static_cast<size_t>(pick(static_cast<int>(a.bench_.parts.size())))].id); break;
            case 1: a.swapPicked(pick(2) ? 1 : -1); break;
            case 2:
            case 3: if (const int item = pick(hw::kItemCount); hw::kCatalogue[item].kind != hw::kPendulum) a.addItem(item); break;
            case 4: a.removePicked(); break;
            case 5: a.benchActivate(kBtnBenchMode0 + pick(hw::kModeCount)); break;
            case 6: {
                const int id = pick(2) ? kBench0 + pick(hw::gFields) : kBenchPart0 + pick(hw::kMaxFields);
                if (const hw::Field* f = a.benchField(id)) a.setParamValue(id, f->lo + (f->hi - f->lo) * pick(101) / 100.0);
                break;
            }
            case 7: if (!a.findings_[0].fix.label.empty()) a.benchActivate(kBtnBenchFix0); break;
            default: if (pick(6) == 0) a.loadStarter(pick(hw::kStarterCount)); break;
            }
            if (a.undo_.size() > before2) were.push_back(was);
            run(a, pick(200));
            sound = sound && !a.sim_.diverged() && a.undo_.size() == were.size() && a.undo_.size() <= before2 + 1;
        }
        const std::string final = onBench(a);
        int               undone = 0;
        for (size_t i = were.size(); i-- > 0;) {
            a.undoRedo(false);
            undone += onBench(a) == were[i];
            run(a, 3);
        }
        for (size_t i = 0; i < were.size(); ++i) a.undoRedo(true);
        check(sound && undone == 150 && onBench(a) == final,
              fmt("150 changes at random, each one step to undo: every bench comes back (%d), and redone the last", undone).c_str());

        // Closed, the pendulum goes on as if it had never waited; opened again, the bench does.
        run(a, 777);
        const double      at2  = a.sim_.time();
        const dp::State   left = a.sim_.state();
        const std::string bench = onBench(a);
        a.pickPart(0);
        a.onKey(VK_ESCAPE, 0);
        check(!a.benchOpen_ && a.undo_.size() == twin.undo_.size() && a.trail_.size() == twin.trail_.size() && a.log_.size() == twin.log_.size() &&
              a.preset_ == 1,
              "Esc: back to the pendulum; its undo steps, trail and data are as they were left");
        run(a, 4000);
        run(twin, 4000);
        check(sameState(a.sim_.state(), twin.sim_.state()) && a.sim_.time() == twin.sim_.time(), "and it swings on exactly as one that never waited");
        a.onKey('W', 0);
        check(a.benchOpen_ && a.sim_.time() == at2 && sameState(a.sim_.state(), left) && onBench(a) == bench, "W: the bench again, as it was left");
    }

    // ---- The circuit lab. Its widgets are made as they are drawn, so it gets something to draw on; a window it does not need
    using Point = D2D1_POINT_2F;

    static bool surface(App& a, int w, int h) {  // of that size, in pixels and DIPs
        if (a.dc_) a.dc_->SetTarget(nullptr);
        safeRelease(a.target_);
        D2D1_BITMAP_PROPERTIES1 bp{};
        bp.pixelFormat   = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
        bp.dpiX = bp.dpiY = a.dpi_ = 96.0f;
        bp.bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET;
        a.clientW_ = static_cast<float>(w), a.clientH_ = static_cast<float>(h);
        if (!a.dc_ || FAILED(a.dc_->CreateBitmap(D2D1::SizeU(static_cast<UINT32>(w), static_cast<UINT32>(h)), nullptr, 0, &bp, &a.target_))) return false;
        a.dc_->SetTarget(a.target_);
        a.dc_->SetDpi(96.0f, 96.0f);
        return true;
    }
    static bool drawable(App& a, int w, int h) {
        if (!a.createDeviceIndependentResources()) return false;
        const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
        for (const D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP})
            if (SUCCEEDED(D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 3, D3D11_SDK_VERSION, &a.d3d_, nullptr, &a.d3dContext_))) break;
        IDXGIDevice* dxgi = nullptr;
        bool         ok   = a.d3d_ && SUCCEEDED(a.d3d_->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void**>(&dxgi))) && SUCCEEDED(a.d2d_->CreateDevice(dxgi, &a.d2dDevice_)) &&
                  SUCCEEDED(a.d2dDevice_->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &a.dc_));
        safeRelease(dxgi);
        if (ok) a.dc_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        return ok && SUCCEEDED(a.dc_->CreateSolidColorBrush(hex(0xFFFFFF), &a.brush_)) && surface(a, w, h);
    }
    // One frame of the lab; 'kept': with the pictures that it keeps, as in the program.
    static bool frame(App& a, double dt = 0.0, bool kept = true) {
        a.lab_->frame(dt);
        a.computeLayout();
        if (kept) {
            a.prepareRetained();
        } else {
            safeRelease(a.retained_);
            for (RetainedLayer* l : {&a.panelLayer_, &a.overlayLayer_, &a.energyLayer_, &a.phaseLayer_, &a.scopeLayer_}) l->valid = false;
        }
        a.dc_->BeginDraw();
        a.dc_->SetTransform(D2D1::Matrix3x2F::Identity());
        a.lab_->draw();
        const bool ok = SUCCEEDED(a.dc_->EndDraw());
        ++a.frameCounter_;
        a.trimTextCache(false);
        return ok;
    }
    static std::vector<uint8_t> pixels(App& a) {
        const D2D1_SIZE_U       size = a.target_->GetPixelSize();
        std::vector<uint8_t>    out;
        D2D1_BITMAP_PROPERTIES1 bp{};
        bp.pixelFormat = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
        bp.dpiX = bp.dpiY = 96.0f;
        bp.bitmapOptions  = D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
        ID2D1Bitmap1*     copy = nullptr;
        D2D1_MAPPED_RECT  m{};
        if (SUCCEEDED(a.dc_->CreateBitmap(size, nullptr, 0, &bp, &copy)) && SUCCEEDED(copy->CopyFromBitmap(nullptr, a.target_, nullptr)) && SUCCEEDED(copy->Map(D2D1_MAP_OPTIONS_READ, &m))) {
            out.resize(static_cast<size_t>(size.width) * size.height * 4);
            for (UINT32 y = 0; y < size.height; ++y) std::memcpy(out.data() + static_cast<size_t>(y) * size.width * 4, m.bits + static_cast<size_t>(y) * m.pitch, static_cast<size_t>(size.width) * 4);
            copy->Unmap();
        }
        safeRelease(copy);
        return out;
    }

    // The mouse and the keys, as the window passes them on.
    static void aimAt(App& a, Point p) {
        a.mouseX_ = p.x, a.mouseY_ = p.y, a.mouseInside_ = true;
        a.lab_->mouseMove(p.x, p.y);
        frame(a);
    }
    static void press(App& a, Point p, bool twice = false) {
        aimAt(a, p);
        a.lab_->mouseDown(p.x, p.y, 1, twice);
        frame(a);
    }
    static void letGo(App& a) {
        a.lab_->mouseUp(a.mouseX_, a.mouseY_, 1);
        frame(a);
    }
    static void clickOn(App& a, Point p) { press(a, p), letGo(a); }
    static void pull(App& a, Point from, Point to, int steps = 6) {
        press(a, from);
        for (int i = 1; i <= steps; ++i) aimAt(a, {from.x + (to.x - from.x) * static_cast<float>(i) / static_cast<float>(steps), from.y + (to.y - from.y) * static_cast<float>(i) / static_cast<float>(steps)});
        letGo(a);
    }
    static void type(App& a, const wchar_t* text) {
        for (; *text; ++text) a.lab_->typed(*text);
        frame(a);
    }
    static void strike(App& a, WPARAM key) { a.lab_->key(key, 0), frame(a); }
    static bool widget(const App& a, int what, int first, int second, Point& at) {  // the middle of one that is on the picture
        for (const Lab::Hot& h : a.lab_->hots_)
            if (h.id == Lab::Id{what, first, second} && h.at.right > h.at.left && h.at.bottom > h.at.top) return at = {0.5f * (h.at.left + h.at.right), 0.5f * (h.at.top + h.at.bottom)}, true;
        return false;
    }
    static bool clickWidget(App& a, int what, int first, int second) {
        Point p{};
        if (!widget(a, what, first, second, p)) return false;
        clickOn(a, p);
        return true;
    }
    static const ckt::Part* part(const App& a, const char* name) {
        for (const ckt::Part& p : a.lab_->sheet_.parts)
            if (p.name == name) return &p;
        return nullptr;
    }
    static Point pinOf(const App& a, const char* name, const char* pin) {
        const ckt::Part* p = part(a, name);
        const int        k = p ? p->kind().pin(pin) : -1;
        return k < 0 ? Point{-1.0f, -1.0f} : a.lab_->toWindow(static_cast<float>(p->pin(k).x), static_cast<float>(p->pin(k).y));
    }
    // What is connected to what: the nets of the pins, numbered as they come; of the parts from 'first' on.
    static std::vector<int> joined(const ckt::Sheet& s, size_t first = 0, size_t count = 1000000) {
        const ckt::Nets    n = s.nets();
        std::map<int, int> number{{0, 0}};
        std::vector<int>   out;
        for (size_t i = first; i < std::min(s.parts.size(), first + std::min(count, s.parts.size())); ++i)
            for (int net : n.pins[i]) out.push_back(number.emplace(net, static_cast<int>(number.size())).first->second);
        return out;
    }
    static void openExample(App& a, const char* key) {
        a.lab_->openExample(*ckt::exampleNamed(key));
        frame(a);
    }
    static std::string text(const App& a) { return a.lab_->sheet_.save(); }

    // Words that are cut, that leave 'r', or that lie over others there: of the calls that a layer has recorded.
    static std::string untidy(App& a, const RetainedLayer& layer, const D2D1_RECT_F& r) {
        struct Words {
            float         x0, x1, y;
            const DrawCall* call;
        };
        std::vector<Words> all;
        std::string        bad;
        for (size_t i = 0; i < layer.count; ++i) {
            const DrawCall& d = layer.calls[i];
            if (d.kind != DrawCall::kText || d.font == kFontHelp || d.font == kFontCode || d.text.empty()) continue;
            const FontId f  = static_cast<FontId>(d.font);
            const float  w  = a.textWidth(d.text, f), k = d.transform._11;
            const float  x  = a.fontAlign_[f] == DWRITE_TEXT_ALIGNMENT_TRAILING ? d.v[2] - w : a.fontAlign_[f] == DWRITE_TEXT_ALIGNMENT_CENTER ? 0.5f * (d.v[0] + d.v[2] - w) : d.v[0];
            const Words  me = {x * k + d.transform._31, (x + w) * k + d.transform._31, 0.5f * (d.v[1] + d.v[3]) * k + d.transform._32, &d};
            if (me.y < r.top || me.y > r.bottom) continue;  // scrolled away
            if (d.text.size() > 1 && d.text.find(U_ELLIPSIS[0]) != std::wstring::npos && d.text.back() == U_ELLIPSIS[0]) bad += " '" + toUtf8(d.text) + "' is cut;";
            if (me.x0 < r.left - 0.6f || me.x1 > r.right + 0.6f) bad += " '" + toUtf8(d.text) + "' runs out;";
            for (const Words& o : all)
                if (std::fabs(o.y - me.y) < 8.0f && std::min(o.x1, me.x1) - std::max(o.x0, me.x0) > 2.0f && o.call->text != d.text) bad += " '" + toUtf8(o.call->text) + "' and '" + toUtf8(d.text) + "' are at one place;";
            all.push_back(me);
        }
        return bad;
    }

    // All words that a layer has written there.
    static std::string wordsOn(const RetainedLayer& layer, const D2D1_RECT_F& r) {
        std::string all;
        for (size_t i = 0; i < layer.count; ++i) {
            const DrawCall& d = layer.calls[i];
            const float     y = 0.5f * (d.v[1] + d.v[3]) * d.transform._11 + d.transform._32;
            if (d.kind == DrawCall::kText && y > r.top && y < r.bottom) all += toUtf8(d.text) + "|";
        }
        return all;
    }

    // Computers that talk: what the displays show, what the side panel lists, and what the scope says about it.
    static void labTalks() {
        App a;
        if (!drawable(a, 1440, 900)) return check(false, "there is something to draw on");
        a.loadPreset(1);
        a.openLab(true);
        Lab& l   = *a.lab_;
        auto run = [&](double seconds) {
            for (int i = 0; i < 2000 && seconds > 0.0; ++i) {
                const double from = l.live_.time();
                frame(a, 1.0 / 60.0), seconds -= l.live_.time() - from;
            }
        };
        struct Dot {
            int c[3];  // red, green, blue
        };
        auto seen = [&](const std::vector<uint8_t>& p, Point at) {
            const size_t i = (static_cast<size_t>(at.y) * a.target_->GetPixelSize().width + static_cast<size_t>(at.x)) * 4;
            return i + 2 < p.size() ? Dot{{p[i + 2], p[i + 1], p[i]}} : Dot{{0, 0, 0}};
        };
        auto place = [&](const char* name) {
            const ckt::Part* p = part(a, name);
            return p ? l.livePart(p->id) : -1;
        };

        // Each light of the ring has the colour that its chip was given.
        openExample(a, "ring"), l.fit(), run(1.0), frame(a, 0.0, false);  // (nothing kept from an earlier frame)
        {
            const ckt::Part*    u = part(a, "U1");
            const ckt::Screen*  s = l.live_.device(place("U1"))->screen();
            const auto          p = pixels(a);
            int                 good = 0;
            std::string         bad;
            for (int i = 0; i < 24; ++i) {
                const float         t = 2.0f * static_cast<float>(kPi) * static_cast<float>(i) / 24.0f;
                const Dot           d = seen(p, l.toWindow(static_cast<float>(u->at.x) + 4.7f * std::sin(t), static_cast<float>(u->at.y) - 4.7f * std::cos(t)));
                const std::uint32_t c = s->dots[static_cast<size_t>(i)];
                const int           w[3] = {static_cast<int>(c >> 16 & 255), static_cast<int>(c >> 8 & 255), static_cast<int>(c & 255)};
                bool                same = c != 0;
                for (int j = 0; j < 3; ++j)
                    for (int k = 0; k < 3; ++k) same = same && (w[j] < w[k] + 8 || d.c[j] > d.c[k] + 5);
                good += same;
                if (!same) bad += fmt(" light %d is %d %d %d instead of %d %d %d;", i, d.c[0], d.c[1], d.c[2], w[0], w[1], w[2]);
            }
            check(good == 24, "the 24 lights of a ring are drawn in the colours that their chips were given", bad.c_str());
        }
        // The scope leaves the bits out while its window is wide, says so, and shows them if it is asked to.
        {
            const bool said = wordsOn(a.scopeLayer_, l.scope_).find("DIN: without the bits") != std::string::npos || wordsOn(a.overlayLayer_, l.scope_).find("DIN: without the bits") != std::string::npos ||
                              wordsOn(a.phaseLayer_, l.scope_).find("DIN: without the bits") != std::string::npos;
            const bool asked  = clickWidget(a, Lab::wScope, 14, 0);
            const double window = l.live_.window();
            run(0.002);
            Point      at{};
            const bool gone = !widget(a, Lab::wScope, 14, 0, at);
            // (until the next picture goes to the ring: then the wire moves 24 times for each light)
            double low = 1e9, high = -1e9;
            int    edges = 0;
            for (int i = 0; i < 1500 && edges < 100; ++i) {
                frame(a, 1.0 / 60.0);
                const double v = l.live_.net(l.live_.nets().pins[static_cast<size_t>(place("U1"))][static_cast<size_t>(part(a, "U1")->kind().pin("DIN"))]);
                low = std::min(low, v), high = std::max(high, v);
                const ckt::Record::Figures f = l.live_.record.figures(1, std::max(0.0, l.live_.time() - window), l.live_.time());
                if (f.any && f.hertz > 7.9e5 && f.hertz < 8.1e5) edges = 100;
            }
            check(said && asked && std::fabs(window - 1e-4) < 1e-9 && gone && edges == 100, fmt("the scope says that bits are left out; asked for them it shows %.0f us, with 800,000 pulses a second", 1e6 * window).c_str(),
                  fmt("%d %d %d, %d edges, %.2f to %.2f V", said, asked, gone, edges, low, high).c_str());
        }
        // In the middle of a long message to a display time is slowed down to a thousandth, and only then the scope looks closely:
        // the rest of that message would take many seconds, without a single bit to be seen.
        openExample(a, "weather"), run(2.0);
        {
            const int  scl = l.live_.nets().pins[static_cast<size_t>(place("SCL"))][0];
            int        still = 0;
            for (int i = 0; i < 2000 && still < 3; ++i) l.live_.run(1e-3, 1.0), still = l.live_.net(scl) < 0.5 ? still + 1 : 0;  // (its clock stays down for 3 ms: a long one has begun)
            l.setSpeed(1e-3), l.setWindow(2e-4);
            const double rest   = l.live_.blind();
            int          frames = 0;
            for (; frames < 100 && l.live_.blind() > 0.0; ++frames) frame(a, 1.0 / 60.0);
            const double after = l.live_.blind();
            // And the next one has all its bits.
            double hertz = 0.0;
            l.setSpeed(0.05);
            for (int i = 0; i < 3000 && hertz < 3.5e5; ++i) {
                frame(a, 1.0 / 60.0);
                const ckt::Record::Figures f = l.live_.record.figures(0, l.live_.time() - 1e-4, l.live_.time());
                if (f.any) hertz = f.hertz;
            }
            check(still == 3 && rest > 5e-3 && after <= 0.0 && frames < 30 && hertz > 3.5e5 && hertz < 4.1e5, "a scope that begins to look closely in the middle of a long message does not wait for its end, and shows the bits of the next one",
                  fmt("%.1f ms of it were left, over after %d frames at a thousandth of the speed; then %.0f kHz", 1e3 * rest, frames, 1e-3 * hertz).c_str());
        }
        // However much the scope shows, time does not go faster than it should while messages go by without their bits.
        {
            std::string bad;
            double      asked = 0.0;
            for (const char* key : {"weather", "clock"}) {  // (both have probes on their bus: a Pico, whose messages go in one go, and an Uno, whose chip hands over byte by byte)
                openExample(a, key), run(1.0);
                for (const double window : {0.01, 0.02, 0.05, 0.1, 0.2, 0.5}) {
                    l.setWindow(window), frame(a, 1.0 / 60.0), frame(a, 1.0 / 60.0);
                    if (l.live_.blind() > 0.0) for (int i = 0; i < 100 && l.live_.blind() > 0.0; ++i) frame(a, 1.0 / 60.0);  // (the rest of the message that is under way)
                    const double from = l.live_.time(), owed = l.owed_;
                    for (int i = 0; i < 12; ++i) frame(a, 1.0 / 60.0);
                    const double went = l.live_.time() - from;
                    // (What earlier frames could not compute these may make up for, on a slow computer: that much more is no haste.)
                    if (went > 12.0 / 60.0 + (owed - l.owed_) + 1e-9) bad += fmt(" %s, %.0f ms: %.3f s instead of 0.2;", key, 1e3 * window, went);
                    asked += 0.2;
                }
            }
            check(bad.empty(), fmt("with 10 to 500 ms on the scope, a probe on a bus never makes time go faster than it should (%.1f s)", asked).c_str(), bad.c_str());
        }
        // The needle of the instrument follows the knob.
        openExample(a, "dial"), l.fit(), run(1.0);
        {
            auto needle = [&] {
                const ckt::Part* u    = part(a, "U1");
                const Point      from = l.toWindow(static_cast<float>(u->at.x) - 10.0f, static_cast<float>(u->at.y) - 7.5f), to = l.toWindow(static_cast<float>(u->at.x) + 10.0f, static_cast<float>(u->at.y) + 7.5f);
                const auto       p    = pixels(a);
                double           x = 0.0, n = 0.0;
                for (float yy = from.y; yy < to.y; yy += 1.0f)
                    for (float xx = from.x; xx < to.x; xx += 1.0f)
                        if (const Dot d = seen(p, {xx, yy}); d.c[0] > 180 && d.c[1] > 180 && d.c[2] < 70) x += (xx - from.x) / (to.x - from.x), n += 1.0;
                return std::pair<double, double>{n > 0.0 ? x / n : -1.0, n};
            };
            // Its sketch wipes the needle out and draws it anew: a picture that is taken just then shows a piece of it. The fullest of some pictures counts.
            // None of them may be a kept one: the sheet is drawn 25 times a second by this computer's clock, and a quick one calculates half a second in less time.
            auto whole = [&] {
                std::pair<double, double> best{-1.0, 0.0};
                for (int i = 0; i < 20; ++i) {
                    frame(a, 1.0 / 60.0, false);
                    if (const auto now = needle(); now.second > best.second) best = now;
                }
                return best;
            };
            const auto left = whole();
            l.sheet_.parts[static_cast<size_t>(l.sheet_.part(part(a, "RV1")->id))].put("turn", 80.0), l.values(), run(0.5);
            const auto right = whole();
            check(left.second > 25.0 && right.second > 25.0 && left.first < 0.5 && right.first > left.first + 0.1, "the needle on the colour display follows the knob", fmt("%.0f dots at %.2f, then %.0f at %.2f", left.second, left.first, right.second, right.first).c_str());
        }
        // The Buses tab: who is there, and the last that was said.
        openExample(a, "gps"), run(2.4);
        {
            l.picked_ = {part(a, "PI1")->id}, l.boardTab_ = 3, frame(a), run(0.1);
            const std::string w = wordsOn(a.overlayLayer_, l.side_);
            std::string       bad;
            for (const char* want : {"U1  GPS receiver", "speaks", "U2  ", "hears it", "SPI", "serial", "GPGLL,4851.5"})
                if (w.find(want) == std::string::npos) bad += std::string(" no '") + want + "';";
            // Thermometers whose wires were pulled off: the computer calls them, and nobody is there.
            openExample(a, "warmest");
            for (ckt::Part& p : l.sheet_.parts)
                if (p.is == ckt::Is::Dallas) p.at.x += 40;
            l.changed(), l.picked_ = {part(a, "PICO1")->id}, l.boardTab_ = 3, run(0.3), l.saidFor_ = 0, frame(a);  // (the list is renewed five times a second, by the clock)
            const std::string nobody = wordsOn(a.overlayLayer_, l.side_);
            if (nobody.find("nobody answers") == std::string::npos) bad += " without its sensors: " + nobody.substr(0, 300) + ";";
            l.boardTab_ = 0;
            check(bad.empty(), "the side panel lists who hangs on a computer's pins and what was said last, and that nobody answers", bad.c_str());
        }
        // Two computers on one bus: the one that asks lists the other one by its address, and the one that is called lists itself.
        {
            std::string bad;
            const auto  lacks = [&](const char* whose, const std::string& words, std::initializer_list<const char*> wanted) {
                for (const char* want : wanted)
                    if (words.find(want) == std::string::npos) bad += std::string(" ") + whose + ": no '" + want + "' in " + words.substr(0, 400) + ";";
            };
            openExample(a, "asks"), run(1.2);
            l.picked_ = {part(a, "UNO1")->id}, l.boardTab_ = 3, l.saidFor_ = 0, frame(a);
            lacks("the Uno that asks", wordsOn(a.overlayLayer_, l.side_), {"0x08|", "NANO1  Arduino Nano|", "answers|", "0x08 NANO1|", "00 00|"});
            l.picked_ = {part(a, "NANO1")->id}, l.saidFor_ = 0, frame(a);
            lacks("the Nano that is called", wordsOn(a.overlayLayer_, l.side_), {"0x08|", "this computer|", "is called|", "as 0x08|", "00 00|"});
            // The name of the other one has its room: the arrow behind it begins where the longest name ends.
            float name = 0.0f, arrow = 0.0f;
            l.picked_ = {part(a, "UNO1")->id}, l.saidFor_ = 0, frame(a);
            for (size_t i = 0; i < a.overlayLayer_.count; ++i) {
                const DrawCall& d = a.overlayLayer_.calls[i];
                if (d.kind != DrawCall::kText) continue;
                if (const std::string words = toUtf8(d.text); words == "0x08 NANO1" && name == 0.0f) name = d.v[0] + l.widthOf(d.text, kFontSmall);
                else if ((words == "\xe2\x86\x90" || words == "\xe2\x86\x92") && arrow == 0.0f && name > 0.0f) arrow = d.v[0];
            }
            if (name == 0.0f || arrow == 0.0f || arrow < name + 2.0f) bad += fmt(" the name ends at %.1f and the arrow begins at %.1f;", name, arrow);
            // A Pico that sleeps lightly does not hear its address: the one that calls it sees why nobody answers.
            openExample(a, "registers");
            for (ckt::Part& p : l.sheet_.parts)
                if (p.name == "PICO1") p.text = "from machine import Pin, I2CTarget\nimport machine, time\nport = I2CTarget(0, 0x41, mem=bytearray(8), scl=Pin(5), sda=Pin(4))\ntime.sleep_ms(300)\nmachine.lightsleep(60000)\n";
            l.changed(), l.runProgram(part(a, "PICO1")->id), run(0.9);
            l.picked_ = {part(a, "ESP1")->id}, l.boardTab_ = 3, l.saidFor_ = 0, frame(a);
            lacks("beside a Pico that sleeps", wordsOn(a.overlayLayer_, l.side_), {"0x41|", "PICO1  Raspberry Pi Pico|", "sleeps|", "nobody answers|"});
            l.boardTab_ = 0;
            check(bad.empty(), "two computers on one bus: each lists the other one, what came and what went, and that one of them sleeps", bad.c_str());
        }
        // Time that a frame could not compute is made up for, and never more than that: the circuit's clock does not run ahead of the window's.
        {
            std::string bad;
            openExample(a, "asks"), frame(a);
            const double from = l.live_.time(), before = l.owed_;
            double       most = 0.0;
            for (int i = 0; i < 90; ++i) frame(a, 1.0 / 60.0), most = std::max(most, l.owed_);
            const double went = l.live_.time() - from;
            if (went > 1.5 + before + 1e-9 || went <= 0.0) bad += fmt(" in 1.5 s of the window the circuit went on by %.4f s;", went);
            if (most > 0.05 * l.speed_ + 1e-12 || l.owed_ < 0.0) bad += fmt(" it owes %.4f s, and owed up to %.4f s;", l.owed_, most);
            if (!(l.pace_ > 0.0 && l.pace_ <= 1.0)) bad += fmt(" a pace of %.3f;", l.pace_);
            // A debt that nothing could pay is cut down to that twentieth, and counts as time that is lost; it is forgotten when time stands still.
            l.owed_ = 30.0, l.pace_ = 1.0, frame(a, 1.0 / 60.0);
            if (l.owed_ > 0.05 * l.speed_ + 1e-12 || l.pace_ >= 1.0) bad += fmt(" of a debt of 30 s it keeps %.4f s, and calls its pace %.3f;", l.owed_, l.pace_);
            l.owed_ = 0.03, l.pause(true), frame(a, 1.0 / 60.0);
            if (l.owed_ != 0.0) bad += fmt(" it owes %.4f s while time stands still;", l.owed_);
            l.pause(false), l.setSpeed(l.speed_);
            check(bad.empty(), "what a frame cannot compute of its time the next ones make up for: a twentieth of a second at most, and never ahead of the clock", bad.c_str());
        }
    }

    // In a folder of its own, with nobody's settings.
    template <class F>
    static void elsewhere(F does) {
        wchar_t temp[MAX_PATH] = L"";
        GetTempPathW(MAX_PATH, temp);
        const std::wstring home = std::wstring(temp) + L"pendulum_lab_check_" + std::to_wstring(GetCurrentProcessId());
        CreateDirectoryW(home.c_str(), nullptr);
        const std::wstring homeWas = gSettingsHome;
        gSettingsHome              = home;
        does(home);
        for (const wchar_t* name : {L"\\last.circuit", L"\\one.circuit", L"\\bad.circuit", L"\\unreadable.circuit"}) DeleteFileW((home + name).c_str());
        RemoveDirectoryW(home.c_str());
        gSettingsHome = homeWas;
    }
    static void circuitLab() {
        std::printf("Circuit lab\n");
        elsewhere([](const std::wstring& home) {
            {
                App a;
                check(drawable(a, 1440, 900), "there is something to draw on");
                if (a.dc_) labOn(a, home);
            }
            labLarge(home);
            labTalks();
        });
    }
    static void labSoftware() {
        std::printf("Real software in the circuit lab\n");
        elsewhere([](const std::wstring& home) { labPrograms(home); });
    }
    static void labSights() {
        std::printf("Cameras and neural networks in the circuit lab\n");
        elsewhere([](const std::wstring& home) { labPictures(home); });
    }
    static void labWireless() {
        std::printf("Wi-Fi in the circuit lab\n");
        elsewhere([](const std::wstring& home) { labAir(home); });
    }

    static void labByHand() {
        std::printf("Keys, knobs and motors in the circuit lab\n");
        elsewhere([](const std::wstring&) { labHands(), labColours(); });
    }
    static void labSixteenPins() {
        std::printf("A text display in the circuit lab\n");
        elsewhere([](const std::wstring&) { labLetters(); });
    }
    // A remote control, and the receiver that a hand can cover: both are worked with the mouse where they lie on the sheet.
    static void labRemotes() {
        std::printf("A remote control in the circuit lab\n");
        elsewhere([](const std::wstring&) { labRays(); });
    }
    static void labRays() {
        App a;
        if (!drawable(a, 1440, 900)) return check(false, "something to draw on for a remote control");
        a.openLab(true);
        Lab& l   = *a.lab_;
        auto run = [&](double seconds) {
            const double end = l.live_.time() + seconds;
            for (int i = 0; i < 20000 && l.live_.time() < end - 1e-9; ++i) frame(a, 1.0 / 60.0, false);
        };
        auto device = [&](const char* name) { return static_cast<const ckt::Live&>(l.live_).device(l.livePart(part(a, name)->id)); };
        auto seen   = [&](const char* name, ckt::Seen what) { return device(name) ? device(name)->seen(what) : -1e9; };
        auto said   = [&](const char* name) { return static_cast<const ckt::Live&>(l.live_).computer(l.livePart(part(a, name)->id))->program().printed(); };
        auto on     = [&](const char* name, float x, float y) {  // a place of a part, seen from its middle (steps), however it lies
            const ckt::Part& p = *part(a, name);
            Point            q{p.flip ? -x : x, y};
            for (int i = 0; i < (p.turn & 3); ++i) q = {-q.y, q.x};
            return l.toWindow(static_cast<float>(p.at.x) + q.x, static_cast<float>(p.at.y) + q.y);
        };
        struct Dot {
            int red, green, blue;
            int light() const { return (red + green + blue) / 3; }
        };
        auto dot = [&](Point p) {  // the picture there
            const std::vector<uint8_t> dots = pixels(a);
            const size_t               i    = (static_cast<size_t>(p.y) * a.target_->GetPixelSize().width + static_cast<size_t>(p.x)) * 4;
            return i + 2 < dots.size() ? Dot{dots[i + 2], dots[i + 1], dots[i]} : Dot{0, 0, 0};
        };
        // Where a key is: they stay as one reads them, also in the mirror.
        auto key = [&](int kind, size_t i, float dx = 0.0f, float dy = 0.0f) {
            const ckt::RemoteKind& k = ckt::remoteKind(kind);
            const float            x = 2.25f * static_cast<float>(k.keys[i].x - 1) + dx, y = -4.65f + 10.4f / static_cast<float>(k.rows - 1) * static_cast<float>(k.keys[i].y) + dy;
            return on("RC1", part(a, "RC1")->flip ? -x : x, y);
        };
        auto named = [&](const char* label) {
            const ckt::RemoteKind& k = ckt::remoteKind(0);
            for (size_t i = 0; i < k.keys.size(); ++i)
                if (std::strcmp(k.keys[i].label, label) == 0) return key(0, i);
            return Point{-1.0f, -1.0f};
        };

        // Every key of the six remote controls, however they lie: what is pressed is the one that is drawn there, and it shows.
        {
            std::string bad;
            int         pressed = 0;
            struct Lie {
                int    kind, turn;
                bool   flip;
                size_t every;
            };
            std::vector<Lie> lies;
            for (int kind = 0; kind < ckt::kRemoteKinds; ++kind) lies.push_back({kind, kind & 3, (kind & 1) != 0, 1});
            for (int how = 1; how < 8; ++how) lies.push_back({0, how & 3, (how & 4) != 0, 4});
            for (const Lie& w : lies) {
                ckt::Sheet s;
                ckt::Part  p = ckt::makePart(ckt::Is::Remote, {0, 0});
                p.name = "RC1", p.turn = w.turn, p.flip = w.flip, p.put("kind", w.kind);
                s.add(p), l.load(s, L"one alone"), l.fit(), frame(a), run(0.05);
                const size_t steps = l.undo_.size();
                for (size_t i = 0; i < ckt::remoteKind(w.kind).keys.size(); i += w.every) {
                    const Point at = key(w.kind, i), corner = key(w.kind, i, 0.7f, 0.45f);
                    aimAt(a, at);
                    const int before = dot(corner).light();
                    press(a, at), run(0.02);
                    const double down = seen("RC1", ckt::kLevel);
                    const int    then = dot(corner).light();
                    letGo(a), run(0.02), ++pressed;
                    if (down != std::ldexp(1.0, static_cast<int>(i)) || seen("RC1", ckt::kLevel) != 0.0)
                        bad += fmt(" %s, key %d, turned %d%s: %.0f, then %.0f;", ckt::remoteKind(w.kind).name, static_cast<int>(i) + 1, w.turn, w.flip ? ", mirrored" : "", down, seen("RC1", ckt::kLevel));
                    if (std::abs(then - before) < 8) bad += fmt(" %s, key %d, turned %d%s: it does not show that it is down (%d, %d);", ckt::remoteKind(w.kind).name, static_cast<int>(i) + 1, w.turn, w.flip ? ", mirrored" : "", before, then);
                }
                if (l.undo_.size() != steps) bad += " a key makes a step that can be undone;";
            }
            check(bad.empty(), fmt("%d keys of six remote controls under the mouse, however they lie", pressed).c_str(), bad.substr(0, 800).c_str());
        }
        // The lamp: 2 makes it green, 1 red, and >|| switches it off. The panel says what is sent.
        {
            std::string bad;
            openExample(a, "irlamp"), run(0.3);
            const std::string was   = text(a);
            const size_t      steps = l.undo_.size();
            const Point       halo  = on("D1", 2.3f, 1.5f), paper = on("D1", 0.4f, -7.3f);  // beside the lamp, in its light; and far from it
            press(a, named("2")), run(0.12);
            std::string side;  // (its readings are renewed five times a second, by the clock on the wall)
            for (int i = 0; i < 60 && side.find("0x18") == std::string::npos; ++i) Sleep(10), frame(a), side = wordsOn(a.overlayLayer_, l.side_);
            if (side.find("Sends") == std::string::npos || side.find("NEC") == std::string::npos || side.find("0x18") == std::string::npos) bad += " the panel does not say what it sends: " + side.substr(0, 300) + ";";
            if (seen("IR1", ckt::kLevel) < 0.5 || device("RC1")->words() != "sends 2: NEC, address 0x00, command 0x18") bad += " while 2 is down it says: " + device("RC1")->words() + ";";
            letGo(a), run(0.3);
            const Dot green = dot(halo);
            if (said("UNO1").find("Protocol=NEC Address=0x0 Command=0x18 Raw-Data=0xE718FF00 32 bits LSB first") == std::string::npos) bad += " the Arduino has not printed the key: " + said("UNO1").substr(0, 200) + ";";
            if (green.green < green.red + 8 || green.green < green.blue + 8) bad += fmt(" after 2 the lamp is not green: %d %d %d;", green.red, green.green, green.blue);
            press(a, named("1")), run(0.1), letGo(a), run(0.3);
            const Dot red = dot(halo);
            if (red.red < red.green + 8 || red.red < red.blue + 8) bad += fmt(" after 1 the lamp is not red: %d %d %d;", red.red, red.green, red.blue);
            press(a, named(">||")), run(0.1), letGo(a), run(0.3);
            const Dot off = dot(halo), empty = dot(paper);
            if (std::abs(off.red - empty.red) > 5 || std::abs(off.green - empty.green) > 5 || std::abs(off.blue - empty.blue) > 5)
                bad += fmt(" after >|| the lamp is not off: %d %d %d beside it, %d %d %d far from it;", off.red, off.green, off.blue, empty.red, empty.green, empty.blue);
            if (device("RC1")->words() != "sent >||: NEC, address 0x00, command 0x43") bad += " afterwards it says: " + device("RC1")->words() + ";";
            if (text(a) != was || l.undo_.size() != steps) bad += " the sheet has changed;";
            check(bad.empty(), "keys pressed with the mouse colour a lamp and switch it off", bad.substr(0, 900).c_str());
        }
        // A hand before the receiver: the mouse held on its lens. Nothing gets through then, whatever is sent.
        {
            std::string bad;
            openExample(a, "irlamp"), run(0.3);
            const ckt::Part&  remote = *part(a, "RC1");
            const int         id = remote.id, held = remote.kind().field("held");
            const Point       lens = on("IR1", 1.15f, 0.5f);  // (where the third finger will be)
            const int         dark = dot(lens).light();
            press(a, lens), run(0.05);
            const std::string covered = device("IR1")->words();
            const Dot         finger  = dot(lens);
            l.setField(id, held, 14.0), run(0.3);  // (a key is held down by its value meanwhile: the mouse has one hand only)
            const std::string quiet = said("UNO1");
            l.setField(id, held, 0.0), run(0.1), letGo(a), run(0.1);
            const std::string open = device("IR1")->words();
            l.setField(id, held, 14.0), run(0.3), l.setField(id, held, 0.0), run(0.1);
            if (covered != "no light gets in" || finger.light() < dark + 60 || finger.red < finger.blue + 20) bad += fmt(" under the mouse it says '%s', and the picture there is %d %d %d;", covered.c_str(), finger.red, finger.green, finger.blue);
            if (!quiet.empty()) bad += " it hears through the hand: " + quiet.substr(0, 120) + ";";
            if (open == "no light gets in" || said("UNO1").find("Command=0x18") == std::string::npos) bad += " after the hand has gone it says '" + open + "', and the Arduino prints: " + said("UNO1").substr(0, 120) + ";";
            check(bad.empty(), "the mouse on the receiver is a hand before it", bad.substr(0, 900).c_str());
        }
    }
    // A memory card: a click takes it out, files of this computer are put on it, and what programs have written there can be read and kept.
    static void labFiles() {
        std::printf("A memory card in the circuit lab\n");
        elsewhere([](const std::wstring& home) { labCard(home); });
    }
    static void labCard(const std::wstring& home) {
        App a;
        if (!drawable(a, 1440, 900)) return check(false, "something to draw on for a memory card");
        a.openLab(true);
        Lab& l   = *a.lab_;
        auto run = [&](double seconds) {  // of the circuit's time
            for (int i = 0; i < 4000 && seconds > 0.0; ++i) {
                const double from = l.live_.time();
                frame(a, 1.0 / 60.0, i % 10 == 0), seconds -= l.live_.time() - from;
            }
            frame(a);
        };
        auto until = [&](double seconds, const std::function<bool()>& so) {  // of this computer's: some things are looked at only now and then
            const double end = nowSeconds() + seconds;
            while (!so() && nowSeconds() < end) frame(a, 1.0 / 60.0), Sleep(2);
            return frame(a), so();
        };
        auto side  = [&] { return frame(a), wordsOn(a.overlayLayer_, l.side_); };
        auto shows = [&](const char* words) { return until(8.0, [&] { return side().find(words) != std::string::npos; }) ? std::string() : std::string(" the panel does not say '") + words + "' but " + side().substr(0, 500) + ";"; };
        auto names = [&](const char* name) {
            std::string s;
            for (const auto& f : part(a, name)->files.all()) s += (s.empty() ? "" : " ") + f.first;
            return s;
        };
        auto printed = [&] { return static_cast<const ckt::Live&>(l.live_).computer(l.livePart(part(a, "UNO1")->id))->program().printed(); };
        auto onIt    = [&](const char* name, const std::string& path) {  // what is really on the card
            ckt::CardLook seen;
            std::string   bytes;
            return ckt::lookAtCard(l.live_.device(l.livePart(part(a, name)->id)), seen) && ckt::readCard(*seen.store, path, bytes) ? bytes : std::string("(nothing)");
        };
        auto row = [&](const std::string& path) {  // in the list
            until(8.0, [&] { return std::any_of(l.cardSeen_.all.begin(), l.cardSeen_.all.end(), [&](const Lab::OnCard& f) { return f.path == path; }); });
            for (size_t k = 0; k < l.cardSeen_.all.size(); ++k)
                if (l.cardSeen_.all[k].path == path) return static_cast<int>(k);
            return -7;
        };
        auto pick = [&](const char* name) { l.picked_ = {part(a, name)->id}, l.showFile(""), frame(a); };
        auto edit = [&](const wchar_t* code) {  // instead of what is in the editor
            clickOn(a, {l.codeAt_.left + 60.0f, l.codeAt_.top + 10.0f});
            l.code_.all(), l.code_.put(code), l.codeChanged(), frame(a);
        };
        std::string bad;
        openExample(a, "logbook"), l.fit(), pick("U1"), run(3.5);
        {   // What its program writes grows there before one's eyes, and is kept if somebody wants it.
            bad += shows("awake"), bad += shows("LOG.CSV");
            if (!clickWidget(a, Lab::wCard, row("LOG.CSV"), 0) || l.writtenFile_ != "LOG.CSV") bad += " the file does not open;";
            bad += shows("written by a program"), bad += shows("time,celsius,humidity"), run(3.0), bad += shows("2026-01-01 12:00:05,21.5,45.0");
            if (!clickWidget(a, Lab::wCard, -2, 2) || names("U1") != "LOG.CSV" || l.codeFile_ != "LOG.CSV") bad += " it is not kept: " + names("U1") + ";";
            const std::string kept = *part(a, "U1")->files.find("LOG.CSV");
            run(2.5);  // (from now on it is another one again)
            if (onIt("U1", "LOG.CSV").compare(0, kept.size(), kept) != 0 || onIt("U1", "LOG.CSV").size() <= kept.size()) bad += " its program does not go on with it;";
            if (!until(8.0, [&] { return l.writtenFile_ == "LOG.CSV"; })) bad += " it still shows the one that was kept;";
            l.undoRedo(false), frame(a);
            if (!names("U1").empty()) bad += " undo leaves " + names("U1") + ";";
            check(bad.empty(), "what a program writes on a card is listed and grows before one's eyes, and is kept if one wants to", bad.substr(0, 1200).c_str());
        }
        {   // A click on the card itself takes it out, and another one puts it in again.
            bad.clear();
            pick("U1"), run(1.0);
            const ckt::Part* u     = part(a, "U1");
            auto             click = [&](float x) { clickOn(a, l.toWindow(static_cast<float>(u->at.x) + x, static_cast<float>(u->at.y))), u = part(a, "U1"); };
            const size_t     lines = printed().size();
            click(5.2f);
            if (u->get("card") > 0.5) bad += " it does not come out;";
            bad += shows("lies beside its slot");
            for (int k = 0; k < 30 && printed().find("No card!", lines) == std::string::npos; ++k) run(0.1);
            if (printed().find("No card!", lines) == std::string::npos) bad += " its program does not notice: " + printed().substr(lines) + ";";
            const int id = u->id;
            if (!until(8.0, [&] { return std::any_of(l.findings_.begin(), l.findings_.end(), [&](const ckt::Finding& f) { return f.part == id && f.text == "No card is in the slot of U1."; }); })) bad += " nobody says that it is missing;";
            // In the middle a click only picks a module that is not picked yet, also a double one. Then it takes the card out, or puts it in.
            pick("U2"), frame(a), frame(a), click(1.0f);  // (the panel of the Uno would lie over it)
            if (u->get("card") > 0.5 || l.picked_ != std::set<int>{id}) bad += " a click that picks the module puts it in;";
            pick("U2"), frame(a), frame(a);
            const Point mid = l.toWindow(static_cast<float>(u->at.x) + 1.0f, static_cast<float>(u->at.y));
            for (const bool twice : {false, true}) a.onMouseMove(mid.x, mid.y), a.onMouseDown(mid.x, mid.y, twice), a.onMouseUp(mid.x, mid.y), frame(a);
            if (part(a, "U1")->get("card") > 0.5) bad += " a double click that picks the module puts it in;";
            click(1.0f);
            if (u->get("card") < 0.5) bad += " it does not go in again;";
            click(8.0f);
            if (u->get("card") < 0.5) bad += " a click beside it takes it out;";
            const size_t then = printed().size();
            run(2.2), bad += shows("awake");
            if (printed().find(" bytes", then) == std::string::npos) bad += " its program does not go on;";
            for (const double is : {0.0, 1.0})  // (a hint that comes or goes moves the button)
                if (!until(8.0, [&] { return std::fabs(part(a, "U1")->get("card") - is) < 0.5 || (clickWidget(a, Lab::wCard, -1, 3), false); }))
                    bad += is > 0.5 ? " the button does not put it in;" : " the button does not take it out;";
            check(bad.empty(), "a click on the card takes it out of its slot, whatever its program does with it, and puts it in again", bad.substr(0, 1200).c_str());
        }
        {   // Files and folders of this computer, one that is written here, other names, and everything undone again.
            bad.clear();
            const std::wstring at = home + L"\\card";
            for (const wchar_t* f : {L"", L"\\pictures", L"\\pictures\\old"}) CreateDirectoryW((at + f).c_str(), nullptr);
            const std::vector<std::pair<std::wstring, std::string>> files = {
                {L"\\notes.txt", "from this computer\r\n"}, {L"\\pictures\\one of them.txt", "1"}, {L"\\pictures\\old\\two.bin", std::string("\x01\x00\x02", 3)}};
            for (const auto& [name, bytes] : files) writeBytes(at + name, bytes);
            pick("UNO1"), l.boardTab_ = 0, frame(a);
            edit(L"#include <SD.h>\nbool ready = false;\nvoid setup() { Serial.begin(115200); }\nvoid loop() {\n  if (!ready) ready = SD.begin(10);\n  File f = SD.open(\"notes.txt\");\n"
                 L"  if (f) { while (f.available()) Serial.write(f.read()); f.close(); }\n  else ready = false;\n  delay(200);\n}\n");
            clickWidget(a, Lab::wCode, 1, 0), pick("U1");
            const std::string before = text(a);
            auto              says   = [&](const char* words) {
                const size_t from = printed().size();
                for (int k = 0; k < 40 && printed().find(words, from) == std::string::npos; ++k) run(0.1);  // (it may have to start the card once more)
                if (printed().find(words, from) == std::string::npos) bad += std::string(" the program does not read '") + words + "' but " + printed().substr(std::min(from, printed().size())) + ";";
            };
            if (!l.takes(at + L"\\notes.txt") || !l.takes(at + L"\\pictures")) bad += " files are not taken;";
            l.openFile(at + L"\\notes.txt"), frame(a), says("from this computer");
            l.openFiles({at + L"\\pictures", at + L"\\notes.txt"}), frame(a);
            if (names("U1") != "notes.txt pictures/old/two.bin pictures/one of them.txt") bad += " there is " + names("U1") + ";";
            Point p{};
            if (!clickWidget(a, Lab::wCard, row("pictures"), 0) || !widget(a, Lab::wCard, row("pictures/one of them.txt"), 0, p) || widget(a, Lab::wCard, row("pictures/old/two.bin"), 0, p)) bad += " the folder does not open;";
            if (side().find("4 files, ") == std::string::npos || side().find("2 files|") == std::string::npos) bad += " the panel counts " + side().substr(0, 300) + ";";
            clickWidget(a, Lab::wCard, row("pictures/old"), 0), clickWidget(a, Lab::wCard, row("pictures/old/two.bin"), 0);
            if (l.codeFile_ != "pictures/old/two.bin" || side().find("01 00 02") == std::string::npos) bad += " a file that is no text is not shown byte by byte;";
            // One is changed: its lines still end as they did.
            clickWidget(a, Lab::wCard, -2, 0), clickWidget(a, Lab::wCard, row("notes.txt"), 0), edit(L"changed here\n");
            const size_t was = onIt("U1", "notes.txt").size();
            auto         has = [&](const char* path, const char* what) { return until(8.0, [&] { return onIt("U1", path) == what; }); };  // (it comes there a moment after the last letter)
            if (was != 20 || !has("notes.txt", "changed here\r\n")) bad += fmt(" it had %d bytes at first, and then '", static_cast<int>(was)) + onIt("U1", "notes.txt") + "';";
            says("changed here");
            // Its name: another one may not have the same, and some are none at all.
            const int id = part(a, "U1")->id;
            auto      named = [&](const wchar_t* name) {
                clickWidget(a, Lab::wCard, id, 7), strike(a, VK_END);
                for (int k = 0; k < 40; ++k) strike(a, VK_BACK);
                type(a, name), strike(a, VK_RETURN);
                return names("U1");
            };
            for (const wchar_t* wrong : {L"PICTURES/One of Them.txt", L"what?.txt", L"a//b"}) {
                if (named(wrong).find("notes.txt") != 0 || !a.noticeBad_) bad += " " + toUtf8(wrong) + " is taken for a name;";
                strike(a, VK_ESCAPE);
            }
            if (named(L"texts/notes.txt").find("texts/notes.txt") == std::string::npos || onIt("U1", "texts/notes.txt") != "changed here\r\n" || onIt("U1", "notes.txt") != "(nothing)") bad += " it does not get another name: " + names("U1") + ";";
            // A new one
            clickWidget(a, Lab::wCard, -2, 0), clickWidget(a, Lab::wCard, -1, 1), type(a, L"notes.txt"), strike(a, VK_RETURN);
            if (l.codeFile_ != "notes.txt" || !l.codeFocus_) bad += " a new file does not open;";
            type(a, L"written here"), has("notes.txt", "written here"), says("written here");
            // One with its folder is erased, and comes back.
            clickWidget(a, Lab::wCard, -2, 0), clickWidget(a, Lab::wCard, row("pictures"), 1);
            if (names("U1") != "notes.txt texts/notes.txt" || onIt("U1", "pictures/one of them.txt") != "(nothing)") bad += " the folder is still there: " + names("U1") + ";";
            l.undoRedo(false), frame(a);
            if (onIt("U1", "pictures/old/two.bin") != files[2].second) bad += " undo does not bring it back;";
            for (int i = 0; i < 100 && text(a) != before; ++i) l.undoRedo(false);
            frame(a);
            if (text(a) != before || onIt("U1", "notes.txt") != "(nothing)") bad += " undo does not go back to the beginning;";
            for (const auto& [name, bytes] : files) DeleteFileW((at + name).c_str());
            for (const wchar_t* f : {L"\\pictures\\old", L"\\pictures", L""}) RemoveDirectoryW((at + f).c_str());
            check(bad.empty(), "files and folders are put on a card, opened, changed, named and erased, its program reads them, and undo takes all of it back", bad.substr(0, 1500).c_str());
        }
        {   // All that programs have written at once; a card as it is sold with exFAT; what is dropped goes to the part under the mouse.
            bad.clear();
            openExample(a, "site"), l.fit(), pick("U1"), run(0.5);
            const Point esp = l.toWindow(static_cast<float>(part(a, "ESP1")->at.x), static_cast<float>(part(a, "ESP1")->at.y)), card = l.toWindow(static_cast<float>(part(a, "U1")->at.x), static_cast<float>(part(a, "U1")->at.y));
            auto        drops = [&](Point p) { return l.dropAt(p.x, p.y), l.picked_.size() == 1 ? *l.picked_.begin() : 0; };
            if (drops(esp) != part(a, "ESP1")->id || drops(card) != part(a, "U1")->id || drops({l.area_.left + 5.0f, l.area_.top + 5.0f}) != part(a, "U1")->id) bad += " what is dropped goes elsewhere;";
            if (!clickWidget(a, Lab::wCard, row("evening.png"), 0) || l.cardSize_.first != 480 || l.cardSize_.second != 320 || !l.cardPicture_.bitmap) bad += " a picture is not shown;";
            pick("U1"), l.setField(part(a, "U1")->id, part(a, "U1")->kind().field("size"), 5.0), frame(a), bad += shows("It has exFAT");
            if (!clickWidget(a, Lab::wCard, -1, 4)) bad += " it cannot be formatted;";
            bad += shows("4 files, ");
            if (onIt("U1", "notes/hello.txt") != "These words lie on a memory card.\n") bad += " after that there is " + onIt("U1", "notes/hello.txt") + ";";
            l.undoRedo(false), l.undoRedo(false), frame(a);
            if (part(a, "U1")->get("size") > 4.0) bad += " undo leaves another card there;";
            openExample(a, "logbook"), pick("U1"), run(2.5), row("LOG.CSV");
            if (!clickWidget(a, Lab::wCard, -1, 2) || names("U1") != "LOG.CSV") bad += " not all of it is kept;";
            clickWidget(a, Lab::wCard, row("LOG.CSV"), 1);
            if (!names("U1").empty() || onIt("U1", "LOG.CSV") != "(nothing)") bad += " it is not erased;";
            run(3.5);  // (it has to find out first that the card was out, and to start it again)
            if (onIt("U1", "LOG.CSV").find("time,celsius") != 0) bad += " its program does not begin a new one: " + onIt("U1", "LOG.CSV") + ";";
            check(bad.empty(), "a picture on a card is shown, one with exFAT is formatted, files that are dropped go to the part under the mouse, and all that is written can be kept", bad.substr(0, 1200).c_str());
        }
    }
    // An RGB LED has the colour that its crystals mix, on the sheet and in words; without resistors it dies, and a click gives each colour its own.
    static void labColours() {
        App a;
        if (!drawable(a, 1440, 900)) return check(false, "something to draw on for an RGB LED");
        a.openLab(true);
        Lab& l   = *a.lab_;
        auto run = [&](double seconds) {
            const double end = l.live_.time() + seconds;
            for (int i = 0; i < 20000 && l.live_.time() < end - 1e-9; ++i) frame(a, 1.0 / 60.0, false);
        };
        auto set = [&](const char* name, const char* field, double v) { l.setField(part(a, name)->id, part(a, name)->kind().field(field), v); };
        struct Dot {
            int c[3];  // red, green, blue
        };
        auto dot = [&](float x, float y) {  // at this place of D1
            const std::vector<uint8_t> p  = pixels(a);
            const Point                at = l.toWindow(static_cast<float>(part(a, "D1")->at.x) + x, static_cast<float>(part(a, "D1")->at.y) + y);
            const size_t               i  = (static_cast<size_t>(at.y) * a.target_->GetPixelSize().width + static_cast<size_t>(at.x)) * 4;
            return i + 2 < p.size() ? Dot{{p[i + 2], p[i + 1], p[i]}} : Dot{{0, 0, 0}};
        };
        auto says = [&](const std::string& words) {  // the panel, whose readings are renewed five times a second by the clock on the wall
            std::string side;
            l.picked_ = {part(a, "D1")->id};
            for (int i = 0; i < 60; ++i, Sleep(10)) {
                frame(a), side = wordsOn(a.overlayLayer_, l.side_);
                if (side.find(words) != std::string::npos) return std::string();
            }
            return " the panel does not say '" + words + "': " + side.substr(0, 400) + ";";
        };
        auto shines = [](const Dot& d, const std::string& colours, int by) {  // these of R, G and B are more than the others
            bool so = true;
            for (int i = 0; i < 3; ++i)
                for (int k = 0; k < 3; ++k)
                    if (colours.find("RGB"[i]) != std::string::npos && colours.find("RGB"[k]) == std::string::npos) so = so && d.c[i] > d.c[k] + by;
            return so;
        };
        {
            std::string bad;
            openExample(a, "mixer"), l.fit();
            const struct {
                double      red, green, blue;
                const char *name, *colours;
            } kTries[] = {{100, 0, 0, "red", "R"}, {0, 100, 0, "green", "G"}, {0, 0, 100, "blue", "B"}, {100, 100, 0, "yellow", "RG"}, {100, 0, 100, "magenta", "RB"}, {0, 100, 100, "light blue", "GB"}, {100, 100, 90, "white", "RGB"}};
            for (const auto& t : kTries) {
                set("RV1", "turn", t.red), set("RV2", "turn", t.green), set("RV3", "turn", t.blue), run(0.3);
                const Dot d = dot(-1.2f, 1.0f);
                if (!shines(d, t.colours, 50) || (std::string(t.colours) == "RGB" && std::min({d.c[0], d.c[1], d.c[2]}) < 215)) bad += fmt(" %s looks like %d %d %d;", t.name, d.c[0], d.c[1], d.c[2]);
                bad += says(std::string("Its light|") + t.name + ", ");
            }
            // Through a clear housing each crystal is seen by itself.
            set("D1", "lens", 1.0), set("RV2", "turn", 0.0), run(0.3);
            const Dot red = dot(-0.3f, -2.0f), green = dot(-0.3f, 0.0f), blue = dot(-0.3f, 2.0f), housing = dot(-1.2f, 1.0f);
            if (!shines(red, "R", 100) || !shines(blue, "B", 100) || green.c[1] > 150 || std::max({housing.c[0], housing.c[1], housing.c[2]}) > 150)
                bad += fmt(" clear: red %d %d %d, green %d %d %d, blue %d %d %d, housing %d %d %d;", red.c[0], red.c[1], red.c[2], green.c[0], green.c[1], green.c[2], blue.c[0], blue.c[1], blue.c[2], housing.c[0], housing.c[1], housing.c[2]);
            check(bad.empty(), "an RGB LED looks as its three crystals mix, and the panel names the colour", bad.substr(0, 900).c_str());
        }
        {
            std::string bad;
            auto        mended = [&](const std::string& offer) {  // the button with these words is pressed
                l.picked_ = {part(a, "D1")->id};
                for (int i = 0; i < 100; ++i, Sleep(10)) {
                    frame(a);
                    for (size_t k = 0; k < l.findings_.size(); ++k)
                        if (l.findings_[k].part == part(a, "D1")->id && l.findings_[k].offer.find(offer) == 0) return clickWidget(a, Lab::wFinding, static_cast<int>(k), 1);
                }
                return false;
            };
            // One crystal dies, the others go on.
            openExample(a, "mixer"), l.fit(), set("RV2", "turn", 100.0), set("R1", "ohms", 1.0), run(0.5);
            const Dot without = dot(-1.2f, 1.0f);
            if (!shines(without, "G", 50)) bad += fmt(" without red it looks like %d %d %d;", without.c[0], without.c[1], without.c[2]);
            bad += says("Burnt out|red");
            if (!mended("Make R1 ")) bad += " no button for R1;";
            run(0.5);
            const Dot with = dot(-1.2f, 1.0f);
            if (!shines(with, "RG", 50)) bad += fmt(" mended it looks like %d %d %d;", with.c[0], with.c[1], with.c[2]);
            // An Uno's pins straight at its legs.
            ckt::Draft d("No resistors", "");
            d.put(ckt::Is::Uno, "UNO1", 10, 12).text = "void setup() { for (int p = 9; p < 12; p++) { pinMode(p, OUTPUT); digitalWrite(p, HIGH); } }\nvoid loop() {}\n";
            d.put(ckt::Is::Rgb, "D1", 34, 9);
            d.wire("UNO1.~11 29,8 29,7 D1.R"), d.wire("UNO1.~10 D1.G"), d.wire("UNO1.~9 29,10 29,11 D1.B"), d.wire("D1.COM 39,9 39,11"), d.ground(39, 11), d.wire("UNO1.GND 1,10"), d.ground(1, 10);
            d.set("window", 0.5), d.set("speed", 1.0);  // (its limits are about the mean over the window)
            l.load(d.done(), L"no resistors"), l.fit(), run(1.0);
            const std::string was = text(a);
            auto              resistors = [&] { return std::count_if(l.sheet_.parts.begin(), l.sheet_.parts.end(), [](const ckt::Part& p) { return p.is == ckt::Is::Resistor; }); };
            if (!mended("Give each colour its resistor")) bad += " no button for three resistors;";
            if (resistors() != 3) bad += fmt(" %d resistors, and it says: ", static_cast<int>(resistors())) + toUtf8(a.notice_) + ";";
            l.live_.replace(part(a, "UNO1")->id), run(1.0);
            double most = 0.0, least = 1e9;
            for (const ckt::Limit& q : l.live_.limits(l.livePart(part(a, "D1")->id))) most = std::max(most, q.now / q.allowed), least = std::min(least, q.now / q.allowed);
            if (most > 0.9 || least < 0.3) bad += fmt(" then the colours have %.2f to %.2f of their current;", least, most);
            l.undoRedo(false), frame(a);
            if (text(a) != was) bad += " undo does not take them away again;";
            check(bad.empty(), "a crystal burns out by itself, and one click gives each colour its resistor", bad.substr(0, 900).c_str());
        }
        // The colour picker: half a turn of its knob is a quarter of the circle of colours.
        {
            std::string bad;
            auto        said = [&] { return static_cast<const ckt::Live&>(l.live_).computer(l.livePart(part(a, "PI1")->id))->program().printed(); };
            openExample(a, "picker"), l.fit(), run(1.0);
            const Dot   first = dot(-1.2f, 1.0f);
            const ckt::Part& knob = *part(a, "EN1");
            const Point c = l.toWindow(static_cast<float>(knob.at.x) + (knob.flip ? -1.2f : 1.2f), static_cast<float>(knob.at.y));
            auto        at = [&](double degrees) { return Point{c.x + 30.0f * static_cast<float>(std::cos(degrees * kPi / 180.0)), c.y + 30.0f * static_cast<float>(std::sin(degrees * kPi / 180.0))}; };
            press(a, at(10.0));
            for (int i = 1; i <= 10; ++i) aimAt(a, at(10.0 + 18.0 * i)), run(0.03);
            letGo(a), run(0.8);
            const Dot then = dot(-1.2f, 1.0f);
            int       jumps = 0;  // (red comes in 100 pulses a second, and a picture takes in less than two)
            for (int i = 0; i < 12; ++i) {
                frame(a, 1.0 / 60.0, false);
                const Dot now = dot(-1.2f, 1.0f);
                for (int k = 0; k < 3; ++k) jumps = std::max(jumps, std::abs(now.c[k] - then.c[k]));
            }
            if (jumps > 12) bad += fmt(" its light jumps by %d of 255;", jumps);
            if (!shines(first, "R", 60) || !shines(then, "G", 30) || said().find("hue 0.25 #80ff00\n") == std::string::npos)
                bad += fmt(" first %d %d %d, then %d %d %d: ", first.c[0], first.c[1], first.c[2], then.c[0], then.c[1], then.c[2]) + said();
            press(a, c), run(0.1), letGo(a), run(0.2);
            if (said().find("The knob sets the saturation") == std::string::npos) bad += " its middle: " + said();
            check(bad.empty(), "a Raspberry Pi's knob picks the colour of an RGB LED", bad.substr(0, 900).c_str());
        }
    }
    // The display with sixteen pins: its letters on the glass, the light behind them, and what the panel says about it and mends.
    static void labLetters() {
        App a;
        if (!drawable(a, 1440, 900)) return check(false, "something to draw on for a display with sixteen pins");
        a.openLab(true);
        Lab& l   = *a.lab_;
        auto run = [&](double seconds) {
            const double end = l.live_.time() + seconds;
            for (int i = 0; i < 20000 && l.live_.time() < end - 1e-9; ++i) frame(a, 1.0 / 60.0, false);
        };
        auto set    = [&](const char* name, const char* field, double v) { l.setField(part(a, name)->id, part(a, name)->kind().field(field), v); };
        auto device = [&](const std::string& name) { return static_cast<const ckt::Live&>(l.live_).device(l.livePart(part(a, name.c_str())->id)); };
        auto words  = [&](const std::string& name) {
            std::string t = device(name)->screen()->words;
            std::replace(t.begin(), t.end(), '\n', '|');
            return t;
        };
        // How light the picture is where its dots are: those that are on and those that are off, and how many look like the other kind.
        struct Glass {
            double on = 0.0, off = 0.0;
            int    wrong = 0, lit = 0;
        };
        auto glass = [&](const std::string& name, double over = 0.5) {
            const ckt::Part&           p = *part(a, name.c_str());
            const ckt::Screen&         s = *device(name)->screen();
            const std::vector<uint8_t> dots = pixels(a);
            const size_t               wide = a.target_->GetPixelSize().width;
            const float                step = 0.18f, high = 0.2052f;
            std::vector<double>        all;
            std::vector<char>          is;
            Glass                      g;
            int                        none = 0;
            for (int y = 0; y < s.h; ++y)
                for (int x = 0; x < s.w; ++x) {
                    if (x % 6 == 5 || y % 9 == 8) continue;
                    Point q{step * (static_cast<float>(x) + 0.4f - 0.5f * static_cast<float>(s.w)), 0.6f + high * (static_cast<float>(y) + 0.4f - 0.5f * static_cast<float>(s.h))};
                    for (int i = 0; i < (p.turn & 3); ++i) q = {-q.y, q.x};
                    const Point  w = l.toWindow(static_cast<float>(p.at.x) + q.x, static_cast<float>(p.at.y) + q.y);
                    const size_t i = (static_cast<size_t>(w.y) * wide + static_cast<size_t>(w.x)) * 4;
                    all.push_back(i + 2 < dots.size() ? (dots[i] + dots[i + 1] + dots[i + 2]) / 3.0 : 0.0), is.push_back(s.dots[static_cast<size_t>(y) * static_cast<size_t>(s.w) + static_cast<size_t>(x)] > 255.0 * over);
                    if (is.back()) g.on += all.back(), ++g.lit;
                    else g.off += all.back(), ++none;
                }
            g.on /= std::max(1, g.lit), g.off /= std::max(1, none);
            for (size_t k = 0; k < all.size(); ++k) g.wrong += std::fabs(all[k] - (is[k] ? g.on : g.off)) > std::fabs(all[k] - (is[k] ? g.off : g.on));
            return g;
        };
        auto says = [&](const char* name, const std::string& want) {  // the panel, whose readings are renewed five times a second by the clock on the wall
            std::string side;
            l.picked_ = {part(a, name)->id};
            for (int i = 0; i < 60; ++i, Sleep(10)) {
                frame(a), side = wordsOn(a.overlayLayer_, l.side_);
                if (side.find(want) != std::string::npos) return std::string();
            }
            return " the panel does not say '" + want + "': " + side.substr(0, 400) + ";";
        };
        auto mended = [&](const char* name, const std::string& offer) {  // the button with these words is pressed
            l.picked_ = {part(a, name)->id};
            for (int i = 0; i < 100; ++i, Sleep(10)) {
                frame(a);
                for (size_t k = 0; k < l.findings_.size(); ++k)
                    if (l.findings_[k].part == part(a, name)->id && l.findings_[k].offer.find(offer) == 0) return clickWidget(a, Lab::wFinding, static_cast<int>(k), 1);
            }
            return false;
        };
        // Blue and green ones, turned and mirrored in all ways, at the same wires of one Uno. Each dot is where it belongs.
        {
            std::string bad;
            for (int half = 0; half < 2; ++half) {
                ckt::Draft d("Eight ways", "");
                ckt::Part& p = d.put(ckt::Is::Uno, "PC1", 0, 0);
                p.text = "#include <LiquidCrystal.h>\nLiquidCrystal lcd(12, 11, 5, 4, 3, 2);\nvoid setup() { lcd.begin(16, 2); lcd.print(\"Hello, way up!\"); lcd.setCursor(0, 1); lcd.print(\"gjpqy 0123456789\"); }\nvoid loop() {}\n";
                auto join = [&](const std::string& pin, const std::string& net) {
                    ckt::Spot at;
                    if (!d.sheet.pinAt(pin, at)) bad += " there is no pin " + pin + ";";
                    else if (net == "GND") d.ground(at.x, at.y);
                    else d.label(net.c_str(), at.x, at.y);
                };
                const char* const kPairs[][2] = {{"RS", "12"}, {"E", "~11"}, {"D4", "~5"}, {"D5", "4"}, {"D6", "~3"}, {"D7", "2"}, {"VDD", "5V"}, {"VSS", "GND"}, {"V0", "GND"}, {"RW", "GND"}, {"A", "5V"}, {"K", "GND"}};
                for (const auto& q : kPairs)
                    if (std::string(q[1]) != "GND") join(std::string("PC1.") + q[1], q[0] == std::string("A") ? "VDD" : q[0]);
                join("PC1.GND", "GND");
                for (int k = 0; k < 4; ++k) {
                    const std::string n = "U" + std::to_string(k + 1);
                    d.put(ckt::Is::Lcd16, n.c_str(), 30 + 30 * (k % 2), k < 2 ? -14 : 14, 4 * half + k, {{"glass", 4.9}, {"colour", k & 1 ? 1.0 : 0.0}});
                    for (const auto& q : kPairs) join(n + "." + q[0], std::string(q[1]) == "GND" ? "GND" : q[0] == std::string("A") ? "VDD" : q[0]);
                }
                d.set("window", 1.0), d.set("speed", 1.0);
                l.load(d.done(), L"eight ways"), l.fit(), run(0.9);
                for (int k = 0; k < 4; ++k) {
                    const std::string n = "U" + std::to_string(k + 1);
                    const Glass       g = glass(n);
                    const bool        green = k & 1;  // (on it a dot that is on is dark)
                    if (words(n) != "Hello, way up!  |gjpqy 0123456789" || g.lit < 200 || g.wrong > 0 || (green ? g.off - g.on : g.on - g.off) < 60.0)
                        bad += fmt(" turned %d%s: %d dots are on, %.0f and %.0f bright, %d look wrong, '", k, half ? ", mirrored" : "", g.lit, g.on, g.off, g.wrong) + words(n) + "';";
                }
            }
            check(bad.empty(), "every dot of a display with sixteen pins is where it belongs, however it lies", bad.substr(0, 900).c_str());
        }
        // The knob for its glass and the light behind it: seen, said, and mended.
        {
            std::string bad;
            openExample(a, "hello"), l.fit(), run(0.9);
            const Glass right = glass("LCD1");
            if (right.wrong > 0 || right.on - right.off < 60.0) bad += fmt(" right: %.0f and %.0f bright, %d wrong;", right.on, right.off, right.wrong);
            bad += says("LCD1", "Between VDD and V0|4.4") + says("LCD1", "Best read at|4.50 V") + says("LCD1", "Light behind it|6.");
            set("RV1", "turn", 40.0), run(1.2);
            if (const Glass pale = glass("LCD1", 0.1); pale.lit > 0) bad += fmt(" pale: %d dots are still to be seen;", pale.lit);
            bad += says("LCD1", "The letters of LCD1 can hardly be seen");
            if (!mended("LCD1", "Turn RV1")) bad += " no button for the knob;";
            run(1.2);
            if (const Glass again = glass("LCD1"); again.wrong > 0 || again.on - again.off < 60.0 || again.lit < 100) bad += fmt(" mended: %.0f and %.0f bright, %d wrong, the knob at %.0f %%;", again.on, again.off, again.wrong, part(a, "RV1")->get("turn"));
            set("RV1", "turn", 0.0), set("LCD1", "glass", 3.7), run(1.2);
            if (const Glass all = glass("LCD1"); all.off > 0.0 || all.lit < 1000) bad += fmt(" too much: only %d dots are on;", all.lit);
            // Its light: less current, less light; far too much, and it is dark until somebody takes a larger resistor.
            set("LCD1", "glass", 4.5), set("RV1", "turn", 6.0), run(0.9);
            const Glass bright = glass("LCD1");
            set("R1", "ohms", 1e4), run(0.9);
            const Glass dim = glass("LCD1");
            set("R1", "ohms", 1e9), run(0.9);
            const Glass none = glass("LCD1");
            if (bright.on < dim.on + 15.0 || dim.on < none.on + 15.0) bad += fmt(" its light: %.0f, with 10 k\xCE\xA9 %.0f, without %.0f;", bright.on, dim.on, none.on);
            set("LCD1", "light", 0.0), set("R1", "ohms", 1.0), run(5.0), bad += says("LCD1", "Light behind it|burnt out");
            if (device("LCD1")->burnt || words("LCD1").find("hello, world!") != 0) bad += " without its light it does not go on: '" + words("LCD1") + "';";
            if (!mended("LCD1", "Make R1 ")) bad += " no button for its resistor;";
            run(0.9);
            if (const Glass fresh = glass("LCD1"); fresh.on < dim.on + 15.0) bad += fmt(" a new one is only %.0f bright, R1 has %.0f ohms;", fresh.on, part(a, "R1")->get("ohms"));
            check(bad.empty(), "its knob and its light are seen on the glass, explained at the side and mended by a click", bad.substr(0, 1200).c_str());
        }
        // What one types runs along it; and somebody plays with the mouse.
        {
            std::string bad;
            openExample(a, "typed"), run(1.0);
            l.picked_ = {part(a, "PI1")->id}, frame(a);
            Point at{};
            if (!widget(a, Lab::wConsole, 0, 0, at)) bad += " there is no line to type into;";
            clickOn(a, at), type(a, L"made by hand"), strike(a, VK_RETURN);
            bool ran = false;
            for (int k = 0; k < 60 && !ran; ++k) run(0.1), ran = words("LCD1").find("|made by hand") != std::string::npos;
            if (!ran) bad += " what was typed does not run along it: '" + words("LCD1") + "';";
            openExample(a, "jump"), l.fit(), run(1.0);
            const ckt::Part& s1 = *part(a, "S1");
            const Point      b  = l.toWindow(static_cast<float>(s1.at.x), static_cast<float>(s1.at.y));
            press(a, b), run(0.25);
            const std::string up = words("LCD1");
            letGo(a), run(1.2);
            const std::string down = words("LCD1");
            if (up.size() < 20 || up[2] != '#' || up[19] == '#') bad += " he does not jump: '" + up + "';";
            if (down.size() < 20 || down[2] == '#' || down[19] != '#') bad += " he does not come down: '" + down + "';";
            check(bad.empty(), "what one types runs along the display, and its runner jumps under the mouse", bad.substr(0, 900).c_str());
        }
        // The console of a Raspberry Pi is the terminal of its Linux: Ctrl+C ends the program, a command answers, Ctrl+Z stops what
        // runs, the arrows bring earlier lines back, and the terminal has as many columns and lines as the console shows.
        {
            std::string bad;
            openExample(a, "pi"), run(1.0);
            l.picked_ = {part(a, "PI1")->id}, frame(a);
            Point at{};
            if (!widget(a, Lab::wConsole, 0, 0, at)) bad += " there is no line to type into;";
            clickOn(a, at);
            const auto said   = [&] { return static_cast<const ckt::Live&>(l.live_).computer(l.livePart(part(a, "PI1")->id))->program().printed(); };
            const auto prompt = [&] {
                const std::string s = said();
                return s.size() > 19 && s.compare(s.size() - 19, 19, "pi@raspberrypi:~ $ ") == 0;
            };
            const auto line = [&] { return l.edit_ ? l.edit_->text.text() : std::wstring(L"(no line)"); };
            if (said().find("on\n") == std::string::npos) bad += " its program has printed nothing;";
            l.consoleKey('C', true), run(0.5);
            const auto tail = [&] { return " '" + said().substr(said().size() > 160 ? said().size() - 160 : 0) + "';"; };
            if (said().find("KeyboardInterrupt") == std::string::npos || said().find("(the program has ended") == std::string::npos) bad += " Ctrl+C does not end the program:" + tail();
            const std::string size = fmt("\n%d\n%d\n", std::clamp(static_cast<int>(l.consoleWide_), 20, 500), std::clamp(l.consoleRows_, 4, 200));
            const wchar_t* const nap = L"tput cols; tput lines; python3 -c 'import time; time.sleep(30)'";
            type(a, nap), strike(a, VK_RETURN), run(0.8);
            if (l.consoleRows_ < 2 || said().find(size) == std::string::npos) bad += " the terminal is not as large as the console (" + size.substr(1, size.size() - 2) + "): '" + said().substr(said().size() > 60 ? said().size() - 60 : 0) + "';";
            if (prompt()) bad += " a program that sleeps is over at once;";
            l.consoleKey('Z', true), run(0.5);
            if (said().find("^Z") == std::string::npos || said().find("[1]+  Stopped                 python3 -c 'import time; time.sleep(30)'") == std::string::npos || !prompt()) bad += " Ctrl+Z does not stop what runs:" + tail();
            type(a, L"kill %1; jobs"), strike(a, VK_RETURN), run(0.5);
            if (said().find("Terminated") == std::string::npos || !prompt()) bad += " kill %1 does not end it:" + tail();
            strike(a, VK_UP);
            if (line() != L"kill %1; jobs") bad += " the arrow up does not bring the last line back;";
            strike(a, VK_UP);
            if (line() != nap) bad += " nor the one before it;";
            strike(a, VK_DOWN), strike(a, VK_DOWN);
            if (!line().empty()) bad += " the arrow down does not come back to an empty line;";
            type(a, L"exit"), strike(a, VK_RETURN), run(0.5);
            if (prompt() || said().find("logout") == std::string::npos) bad += " exit does not end the shell:" + tail();
            check(bad.empty(), "a Raspberry Pi's console is its terminal: Ctrl+C, Ctrl+Z, earlier lines, and as many columns and lines as it shows", bad.substr(0, 900).c_str());
        }
    }
    // Keys, a knob, a stick, a dome and a pendulum's balls, worked with the mouse where they lie on the sheet.
    static void labHands() {
        App a;
        if (!drawable(a, 1440, 900)) return check(false, "something to draw on for what hands work");
        a.openLab(true);
        Lab& l   = *a.lab_;
        auto run = [&](double seconds) {
            const double end = l.live_.time() + seconds;
            for (int i = 0; i < 20000 && l.live_.time() < end - 1e-9; ++i) frame(a, 1.0 / 60.0, false);
        };
        auto device = [&](const char* name) { return static_cast<const ckt::Live&>(l.live_).device(l.livePart(part(a, name)->id)); };
        auto seen   = [&](const char* name, ckt::Seen what) { return device(name) ? device(name)->seen(what) : -1e9; };
        auto volts  = [&](const char* probe) { return l.live_.net(l.live_.nets().pins[static_cast<size_t>(l.livePart(part(a, probe)->id))][0]); };
        auto said   = [&](const char* name) { return static_cast<const ckt::Live&>(l.live_).computer(l.livePart(part(a, name)->id))->program().printed(); };
        // A place of a part, seen from its middle (steps), however it lies: where it is in the window.
        auto on = [&](const char* name, float x, float y) {
            const ckt::Part& p = *part(a, name);
            Point            q{p.flip ? -x : x, y};
            for (int i = 0; i < (p.turn & 3); ++i) q = {-q.y, q.x};
            return l.toWindow(static_cast<float>(p.at.x) + q.x, static_cast<float>(p.at.y) + q.y);
        };
        auto key = [](int k, bool narrow) { return narrow ? Point{3.1f * static_cast<float>(k % 4 - 1), -4.15f + 2.12f * static_cast<float>(k / 4)} : Point{2.36f * (static_cast<float>(k % 4) - 1.5f), -4.15f + 2.12f * static_cast<float>(k / 4)}; };
        auto light = [&](Point p) {  // how light the picture is there
            const std::vector<uint8_t> dots = pixels(a);
            const size_t               i    = (static_cast<size_t>(p.y) * a.target_->GetPixelSize().width + static_cast<size_t>(p.x)) * 4;
            return i + 2 < dots.size() ? (dots[i] + dots[i + 1] + dots[i + 2]) / 3 : 0;
        };
        auto alone = [&](ckt::Is is, const char* name, int turn, bool flip, const char* field = nullptr, double v = 0.0) {
            ckt::Sheet s;
            ckt::Part  p = ckt::makePart(is, {0, 0});
            p.name = name, p.turn = turn, p.flip = flip;
            if (field) p.put(field, v);
            s.add(p), l.load(s, L"one alone"), l.fit(), frame(a), run(0.05);
        };

        // Every key, however the keypad lies: what is pressed is the one that is drawn there, and it lights up.
        {
            std::string bad;
            int         pressed = 0;
            for (int how = 0; how < 16; ++how) {
                const bool narrow = how >= 8;
                alone(ckt::Is::Keypad, "KP1", how & 3, (how & 4) != 0, "kind", narrow);
                const size_t steps = l.undo_.size();
                for (int k = 0; k < 16; ++k) {
                    if (narrow && k % 4 == 3) continue;
                    const Point q = key(k, narrow), p = on("KP1", q.x, q.y), corner = on("KP1", q.x + (narrow ? 1.1f : 0.75f), q.y + 0.6f);
                    aimAt(a, p);
                    const int before = k == how ? light(corner) : 0;
                    press(a, p), run(0.03);
                    const double down = seen("KP1", ckt::kLevel);
                    if (k == how && light(corner) < before + 15) bad += fmt(" turned %d%s: the key does not light up;", how & 3, how & 4 ? ", mirrored" : "");
                    letGo(a), run(0.03), ++pressed;
                    if (down != std::ldexp(1.0, k) || seen("KP1", ckt::kLevel) != 0.0) bad += fmt(" key %d, turned %d%s: %.0f, then %.0f;", k + 1, how & 3, how & 4 ? ", mirrored" : "", down, seen("KP1", ckt::kLevel));
                }
                if (l.undo_.size() != steps) bad += " a key makes a step that can be undone;";
            }
            check(bad.empty(), fmt("%d keys under the mouse, however the keypad lies", pressed).c_str(), bad.substr(0, 700).c_str());
        }
        // The lock: 2, 5, 8, 0 and #.
        {
            std::string bad;
            openExample(a, "lock"), run(0.6);
            const double shut  = seen("SV1", ckt::kAngle);
            auto         words = [&] { return device("U1") && device("U1")->screen() ? device("U1")->screen()->words : std::string(); };
            for (const int k : {1, 5, 9, 13}) press(a, on("KP1", key(k, false).x, key(k, false).y)), run(0.08), letGo(a), run(0.08);
            if (words() != "The code, then #\n****            ") bad += " after four keys: " + words() + ";";
            const std::string was   = text(a);
            const size_t      steps = l.undo_.size();
            press(a, on("KP1", key(14, false).x, key(14, false).y)), run(0.08);
            std::string side;  // its panel is open: whoever works a part has picked it. (Its readings are renewed five times a second, by the clock on the wall)
            for (int i = 0; i < 60 && side.find("# is down") == std::string::npos; ++i) Sleep(10), frame(a), side = wordsOn(a.overlayLayer_, l.side_);
            if (side.find("# is down") == std::string::npos) bad += " the panel does not say which key is down: " + side.substr(0, 300) + ";";
            letGo(a), run(0.7);
            if (words() != "Open            \nfor 4 seconds   ") bad += " after #: " + words() + ";";
            if (seen("SV1", ckt::kAngle) < shut + 1.35) bad += fmt(" the bolt has turned by %.2f rad;", seen("SV1", ckt::kAngle) - shut);
            if (text(a) != was || l.undo_.size() != steps) bad += " the sheet has changed;";
            check(bad.empty(), "a code typed with the mouse opens the lock", bad.c_str());
        }
        // The knob goes round with the mouse, clockwise as one sees it, and its middle presses.
        {
            std::string bad;
            for (int how = 0; how < 8; ++how) {
                alone(ckt::Is::Encoder, "EN1", how & 3, (how & 4) != 0);
                const size_t steps = l.undo_.size();
                const Point c = on("EN1", 1.2f, 0.0f), edge = on("EN1", 1.2f + 2.0f, 0.0f);
                const float r = std::hypot(edge.x - c.x, edge.y - c.y);
                auto        at = [&](double degrees) { return Point{c.x + r * static_cast<float>(std::cos(degrees * kPi / 180.0)), c.y + r * static_cast<float>(std::sin(degrees * kPi / 180.0))}; };
                press(a, at(10.0));
                for (int i = 1; i <= 25; ++i) aimAt(a, at(10.0 + 18.0 * i));  // (once round, and a quarter more)
                letGo(a);
                const double there = part(a, "EN1")->get("turned");
                press(a, at(0.0));
                for (int i = 1; i <= 7; ++i) aimAt(a, at(-18.0 * i));
                letGo(a), run(0.6);
                const double back = part(a, "EN1")->get("turned"), turned = seen("EN1", ckt::kAngle) * 20.0 / (2.0 * kPi);
                press(a, c), run(0.05);
                const bool in = seen("EN1", ckt::kClosed) > 0.5;
                letGo(a), run(0.05);
                if (there != 25.0 || back != 18.0 || std::fabs(turned - 18.0) > 0.01 || !in || seen("EN1", ckt::kClosed) > 0.5 || part(a, "EN1")->get("turned") != 18.0)
                    bad += fmt(" turned %d%s: %.0f clicks, then %.0f, the shaft at %.2f, %s;", how & 3, how & 4 ? ", mirrored" : "", there, back, turned, in ? "pressed" : "not pressed");
                if (l.undo_.size() != steps + 1) bad += fmt(" two drags make %d steps that can be undone;", static_cast<int>(l.undo_.size() - steps));  // (as with a slider)
                l.undoRedo(false), frame(a);
                if (!part(a, "EN1") || part(a, "EN1")->get("turned") != 0.0) bad += " undo does not turn it back;";
            }
            openExample(a, "knob"), run(0.3);
            const Point c = on("EN1", 1.2f, 0.0f);
            press(a, {c.x + 26.0f, c.y});
            for (int i = 1; i <= 5; ++i) aimAt(a, {c.x + 26.0f * static_cast<float>(std::cos(i * kPi / 10.0)), c.y + 26.0f * static_cast<float>(std::sin(i * kPi / 10.0))});
            letGo(a), run(0.4);
            const std::vector<uint32_t> dots = device("U1")->screen()->dots;
            if (dots.size() != 24 || dots[5] == 0 || dots[6] != 0 || dots[0] == 0 || dots[23] != 0) bad += " the lights have not gone five further;";
            press(a, c), run(0.1), letGo(a), run(0.1);
            if (said("PICO1").find("The knob sets their colour") == std::string::npos) bad += " the program does not feel the middle: " + said("PICO1") + ";";
            check(bad.empty(), "a knob goes round with the mouse and is pressed, however it lies", bad.substr(0, 700).c_str());
        }
        // The stick follows the mouse and springs back; its button brings the servos back.
        {
            std::string bad;
            for (int how = 0; how < 8; ++how) {
                alone(ckt::Is::Joystick, "JS1", how & 3, (how & 4) != 0);
                for (const Point way : {Point{1.0f, 0.0f}, Point{0.0f, -1.0f}, Point{-0.7f, 0.7f}}) {  // on the sheet
                    const Point c = on("JS1", 1.0f, 0.0f), s = l.toWindow(static_cast<float>(part(a, "JS1")->at.x) + 1.0f, static_cast<float>(part(a, "JS1")->at.y));
                    const float step = s.x - l.toWindow(static_cast<float>(part(a, "JS1")->at.x), static_cast<float>(part(a, "JS1")->at.y)).x;
                    const Point to{c.x + 1.3f * step * way.x, c.y + 1.3f * step * way.y}, rim{to.x - 1.6f * step * way.y, to.y + 1.6f * step * way.x};
                    press(a, c), aimAt(a, to), run(0.2);
                    const int    bright = light({rim.x, rim.y});  // the edge of its cap has come here
                    const double far2   = std::hypot(seen("JS1", ckt::kAngle), seen("JS1", ckt::kAngle2));
                    letGo(a), run(0.3);
                    const double rest = std::hypot(seen("JS1", ckt::kAngle), seen("JS1", ckt::kAngle2));
                    if (bright < light({rim.x, rim.y}) + 40 || std::fabs(far2 - 1.3 / 1.45) > 0.03 || rest > 0.01)
                        bad += fmt(" turned %d%s, towards %.1f, %.1f: %.2f of the way, %d there, then %.2f;", how & 3, how & 4 ? ", mirrored" : "", way.x, way.y, far2, bright, rest);
                }
            }
            openExample(a, "stick"), run(0.6);
            const double was  = seen("SV1", ckt::kAngle), other = seen("SV2", ckt::kAngle);
            const Point  c    = on("JS1", 1.0f, 0.0f);
            const float  step = l.toWindow(1.0f, 0.0f).x - l.toWindow(0.0f, 0.0f).x;
            press(a, c), aimAt(a, {c.x + 3.0f * step, c.y}), run(0.3);
            const double high = volts("VRx");
            letGo(a), run(0.3);
            const double there = seen("SV1", ckt::kAngle), middle = volts("VRx");
            run(0.3);
            if (!(high > 4.9) || std::fabs(middle - 2.5) > 0.1 || !(there > was + 0.4) || std::fabs(seen("SV1", ckt::kAngle) - there) > 0.01 || std::fabs(seen("SV2", ckt::kAngle) - other) > 0.01)
                bad += fmt(" VRx goes to %.2f V and back to %.2f V, one servo turns by %.2f rad and then by %.2f, the other by %.2f;", high, middle, there - was, seen("SV1", ckt::kAngle) - there, seen("SV2", ckt::kAngle) - other);
            press(a, on("JS1", 3.85f, 3.05f)), run(0.1), letGo(a), run(0.6);
            if (std::fabs(seen("SV1", ckt::kAngle) - was) > 0.03) bad += fmt(" pressed, the servo comes back to %.2f instead of %.2f;", seen("SV1", ckt::kAngle), was);
            check(bad.empty(), "a stick follows the mouse, springs back and is pressed, however it lies", bad.substr(0, 700).c_str());
        }
        // The sensor's dome, and the pendulum's balls.
        {
            std::string bad;
            openExample(a, "watch"), run(2.5);
            if (said("PI1") != "Ready\n") bad += " before: " + said("PI1") + ";";
            press(a, on("PIR1", 1.65f, 0.0f)), run(0.5);
            const bool feels = seen("PIR1", ckt::kClosed) > 0.5;
            letGo(a), run(0.5);
            if (!feels || seen("PIR1", ckt::kClosed) > 0.5 || said("PI1").find(" visitor1.jpg\n") == std::string::npos) bad += " after: " + said("PI1") + ";";
            alone(ckt::Is::Pendulum, "DP1", 0, false);
            for (const int ball : {2, 1}) {
                Point balls[2];
                l.ballsOf(*part(a, "DP1"), device("DP1"), balls);
                const Point from = balls[ball - 1], to{from.x + 2.5f, from.y - 1.0f};
                press(a, l.toWindow(from.x, from.y)), aimAt(a, l.toWindow(to.x, to.y)), run(1.5);
                l.ballsOf(*part(a, "DP1"), device("DP1"), balls);
                const float away = std::hypot(balls[ball - 1].x - to.x, balls[ball - 1].y - to.y), moved = std::hypot(balls[ball - 1].x - from.x, balls[ball - 1].y - from.y);
                letGo(a), run(0.4);
                l.ballsOf(*part(a, "DP1"), device("DP1"), balls);
                const float swung = std::hypot(balls[ball - 1].x - to.x, balls[ball - 1].y - to.y);
                if (away > 0.6f * std::hypot(2.5f, 1.0f) || moved < 1.0f || swung < 0.3f) bad += fmt(" ball %d: %.2f steps from the mouse, %.2f from where it was, and %.2f after it was let go;", ball, away, moved, swung);
            }
            check(bad.empty(), "a visitor is seen, and a pendulum's balls are pulled and let go", bad.c_str());
        }
        // What the panel says of a motor that loses its steps.
        {
            std::string bad;
            openExample(a, "steps"), run(0.3), l.picked_ = {part(a, "M1")->id};
            l.setField(part(a, "M1")->id, part(a, "M1")->kind().field("load"), 60.0), run(1.0), frame(a);
            const std::string side = wordsOn(a.overlayLayer_, l.side_);
            if (seen("M1", ckt::kLevel) < 100.0 || side.find("steps") == std::string::npos) bad = fmt(" %.0f steps are lost, and the panel says: ", seen("M1", ckt::kLevel)) + side.substr(0, 400);
            check(bad.empty(), "the panel counts the steps that a motor has lost", bad.c_str());
        }
    }

    // What a browser gets that asks there: over a real connection of this computer's, and all of it.
    static std::string fetched(const std::string& where, const std::string& how) {
        std::string host = where.substr(std::min(where.size(), where.find("//") + 2));
        host = host.substr(0, host.find('/'));
        const size_t colon = host.find(':');
        ckt::Address there = 0;
        if (!ckt::addressOf(host.substr(0, colon), there)) return "no address: " + where;
        sockaddr_in to{};
        to.sin_family      = AF_INET;
        to.sin_port        = htons(static_cast<u_short>(colon == std::string::npos ? 80 : std::atoi(host.c_str() + colon + 1)));
        to.sin_addr.s_addr = htonl(there);
        const SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
        if (s == INVALID_SOCKET) return "no socket";
        const DWORD most = 20000;  // ms
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&most), sizeof(most));
        std::string all;
        if (connect(s, reinterpret_cast<const sockaddr*>(&to), sizeof(to)) != 0) all = "refused";
        else {
            const std::string text = how + " HTTP/1.1\r\nHost: " + host + "\r\nConnection: close\r\nContent-Length: 0\r\n\r\n";
            send(s, text.data(), static_cast<int>(text.size()), 0);
            char piece[4096];
            for (int n = 0; (n = recv(s, piece, sizeof(piece), 0)) > 0;) all.append(piece, static_cast<size_t>(n));
        }
        closesocket(s);
        return all;
    }
    // This computer's browser at a board's page, the panels of a router and of a board with a radio, and real Python in the simulated network.
    static void labAir(const std::wstring& home) {
        App a;
        if (!drawable(a, 1440, 900)) return check(false, "something to draw on for the Wi-Fi");
        a.openLab(true);
        Lab&         l = *a.lab_;
        std::wstring opened;
        l.opens_   = [&opened](const std::wstring& where) { opened = where; };  // (instead of a real browser)
        auto until = [&](double most, const std::function<bool()>& so) {        // of the circuit's time
            const double end = l.live_.time() + most;
            for (int i = 0; i < 20000 && !so() && l.live_.time() < end; ++i) frame(a, 1.0 / 60.0, i % 10 == 0);
            return frame(a), so();
        };
        auto run      = [&](double seconds) { until(seconds, [] { return false; }); };
        auto computer = [&](const char* name) -> const ckt::Computer* {
            const ckt::Part* p = part(a, name);
            return p ? static_cast<const ckt::Live&>(l.live_).computer(l.livePart(p->id)) : nullptr;
        };
        auto printed = [&](const char* name) { return computer(name) ? computer(name)->program().printed() : std::string("no computer"); };
        auto side    = [&] { return frame(a), wordsOn(a.overlayLayer_, l.side_); };
        auto lacks   = [](const std::string& w, std::initializer_list<const char*> all) {
            std::string bad;
            for (const char* want : all)
                if (w.find(want) == std::string::npos) bad += std::string(" no '") + want + "';";
            return bad.empty() ? bad : bad + " in " + w.substr(0, 600) + ";";
        };
        auto asks = [&](const std::string& where, const char* how) {  // the lab goes on while the browser waits
            std::future<std::string> answer = std::async(std::launch::async, fetched, where, std::string(how));
            for (int i = 0; i < 3000 && answer.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready; ++i) frame(a, 1.0 / 60.0, i % 10 == 0), Sleep(1);
            return answer.get();
        };

        // The board's own page, as this computer's browser gets it.
        std::string where;
        {
            std::string bad;
            openExample(a, "web"), l.picked_ = {part(a, "ESP1")->id}, l.boardTab_ = 5, frame(a);
            const int esp = part(a, "ESP1")->id;
            Point     p{};
            if (!until(10.0, [&] { return widget(a, Lab::wAir, esp, 4, p); })) bad += " there is no button for the page; " + side();
            else {
                bad += lacks(side(), {"\u201CLab\u201D", "192.168.1.141", "dBm", "Answers at port|80", "NET1"});
                clickWidget(a, Lab::wAir, esp, 4);
                where = toUtf8(opened);
                if (where.compare(0, 20, "http://127.168.1.141") != 0) bad += " the browser is sent to '" + where + "';";
                else {
                    const std::string page = asks(where, "GET /"), state = asks(where, "GET /state"), lamp = asks(where, "POST /lamp");
                    if (page.find("200 OK") == std::string::npos || page.find("<title>ESP32</title>") == std::string::npos || page.find("</html>") == std::string::npos) bad += " the page: " + page.substr(0, 300) + ";";
                    if (state.find("\"lit\":false") == std::string::npos || lamp.find("\"lit\":true") == std::string::npos) bad += " the lamp: " + lamp.substr(0, 300) + ";";
                    until(5.0, [&] { return side().find("POST /lamp") != std::string::npos; });  // (the list holds still for a moment each time)
                    if (l.live_.device(l.livePart(part(a, "D1")->id))->seen(ckt::kGlow) < 0.2) bad += " it does not shine;";
                    bad += lacks(side(), {"Browser", "GET /state", "POST /lamp", "127.168.1.141"});
                }
            }
            check(bad.empty(), "a board's page and its button, over a real connection as a browser has it", bad.c_str());
        }
        // What was said, in the router's panel; its name is changed there, and the board does not find it any more. And the browser goes with its circuit.
        {
            std::string bad;
            const int   net = part(a, "NET1")->id;
            l.picked_ = {net}, frame(a), l.sideScroll_ = 0.0f;
            bad += lacks(side(), {"Network", "Password", "WHO IS IN ITS NETWORK", "192.168.1.141", "ESP1", "Browser"});
            const std::string was = text(a);
            Point             p{};
            if (!widget(a, Lab::wText, net, 0, p)) bad += " its name cannot be written;";
            else {
                clickOn(a, p);
                if (l.edit_) l.edit_->text.all(), type(a, L"Home"), strike(a, VK_RETURN);
                if (part(a, "NET1")->text != "Home\n12345678") bad += " its words are '" + part(a, "NET1")->text + "';";
                l.live_.restart(), run(3.0);
                l.picked_ = {part(a, "ESP1")->id}, l.boardTab_ = 5, frame(a);
                if (side().find("192.168.1.141|") != std::string::npos) bad += " the board is still in: " + side() + ";";
                l.undoRedo(false), frame(a);
                if (text(a) != was) bad += " undo does not bring the name back;";
            }
            if (!until(8.0, [&] { return !l.flights_.empty(); })) bad += " nothing flies from board to board;";
            openExample(a, "divider"), frame(a);
            if (!l.flights_.empty()) bad += " what was said there flies on in the next circuit;";
            run(0.1);
            if (!where.empty() && asks(where, "GET /") != "refused") bad += " somebody still answers for the closed circuit;";
            check(bad.empty(), "the router's panel: who is there, and its name", bad.c_str());
        }
        // A board without any router: the tab puts one there, and the program gets in. Beside it another one gets another name.
        {
            std::string bad;
            ckt::Sheet  s;
            ckt::Part   p = ckt::makePart(ckt::Is::Esp32, {0, 0});
            p.name = "ESP1";
            p.text = "import network, time\nw = network.WLAN(network.STA_IF)\nw.active(True)\nw.connect('Lab', '12345678')\nwhile not w.isconnected(): time.sleep(0.1)\nprint('in as', w.ifconfig()[0])\ntime.sleep(100)\n";
            s.add(p);
            l.load(s, L"a board alone"), l.picked_ = {part(a, "ESP1")->id}, l.boardTab_ = 5, frame(a), run(1.0);
            if (!clickWidget(a, Lab::wAir, part(a, "ESP1")->id, 3)) bad += " there is no button for a router; " + side();
            else if (!until(12.0, [&] { return printed("ESP1").find("in as 192.168.1.141") != std::string::npos; })) bad += " it does not get in: " + printed("ESP1") + ";";
            const ckt::Part* net = nullptr;
            for (const ckt::Part& q : l.sheet_.parts)
                if (q.is == ckt::Is::Router) net = &q;
            if (!net) bad += " there is no router;";
            else {
                const ckt::Rect b = l.sheet_.box(*net);
                const Point     from = l.toWindow(static_cast<float>(b.x0), static_cast<float>(b.y0)), to = l.toWindow(static_cast<float>(b.x1), static_cast<float>(b.y1));
                if (from.x < l.area_.left || from.y < l.area_.top || to.x > l.area_.right || to.y > l.area_.bottom) bad += " it is put where nobody sees it;";
                const std::string tip = toUtf8(l.airText(*part(a, "ESP1"))), its = toUtf8(l.airText(*net));
                if (tip.find("192.168.1.141") == std::string::npos || its.find("ESP1") == std::string::npos) bad += " pointing at them says '" + tip + "' and '" + its + "';";
                l.picked_ = {net->id};
                const std::string copy = l.sheet_.save(l.picked_);
                std::string       error;
                std::set<int>     ids;
                l.sheet_.paste(copy, 0, 40, ids, error);
                if (l.sheet_.parts.back().text.compare(0, 6, "Lab 2\n") != 0) bad += " the second router is called '" + l.sheet_.parts.back().text + "' " + error + ";";
            }
            check(bad.empty(), "a router is put beside a board that looks for one, and a second one gets a name of its own", bad.c_str());
        }
        // A program of this computer's own Python on a board of the simulated network: it asks a sketch's server, and answers a sketch.
        if (PythonDoor::python().empty()) {
            std::printf("  [ -- ] this computer's own Python in the simulated network: there is none\n");
        } else {
            std::string bad;
            ckt::Sheet  s;
            const auto  put = [&s](ckt::Is is, const char* name, int x, const std::string& program, const char* key, double value) {
                ckt::Part q = ckt::makePart(is, {x, 0});
                q.name = name, q.text = program, q.put(key, value), s.add(q);
            };
            put(ckt::Is::Router, "NET1", -60, "Lab\n12345678", "on", 1.0);
            const std::string in = "#include <WiFi.h>\n#include <WebServer.h>\n#include <HTTPClient.h>\nWebServer server(80);\nvoid in() { Serial.begin(115200); WiFi.begin(\"Lab\", \"12345678\"); while (WiFi.status() != WL_CONNECTED) delay(100); }\n";
            put(ckt::Is::Esp32, "ESP1", 0, in + "void setup() { in(); server.on(\"/\", []() { server.send(200, \"text/plain\", \"I am the ESP32, and you are \" + server.client().remoteIP().toString()); }); server.begin(); }\nvoid loop() { server.handleClient(); }\n", "language", 1.0);
            put(ckt::Is::Esp32, "ESP2", 40, in + "void setup() { in(); int code = 0; HTTPClient http; while (code != 200) { http.begin(\"http://192.168.1.101:8000/hello\"); code = http.GET(); if (code == 200) Serial.println(http.getString()); http.end(); delay(200); } }\nvoid loop() { delay(1000); }\n", "language", 1.0);
            put(ckt::Is::Pi5, "PI1", 80,
                "import http.client, http.server, socket, sys, time\n"
                "while True:\n    try:\n        c = http.client.HTTPConnection('192.168.1.141', timeout=3)\n        c.request('GET', '/')\n        break\n    except OSError as e: time.sleep(0.2)\n"
                "print(sys.implementation.name, c.getresponse().read().decode(), socket.gethostbyname('router'))\n"
                "class Page(http.server.BaseHTTPRequestHandler):\n    def do_GET(self):\n        text = ('Python says ' + self.path + ' to ' + self.client_address[0]).encode()\n"
                "        self.send_response(200); self.send_header('Content-Length', str(len(text))); self.end_headers(); self.wfile.write(text)\n    def log_message(self, *all): pass\n"
                "http.server.HTTPServer(('', 8000), Page).handle_request()\nprint('done')\n"
                "from flask import Flask\nFlask('page').run(host='0.0.0.0')\nprint('the server has stopped')\ntry:\n    time.sleep(1000)\nexcept KeyboardInterrupt:\n    print('so has the program')\n", "chip", 1.0);
            l.load(s, L"three boards"), l.picked_ = {part(a, "PI1")->id}, l.boardTab_ = 0, frame(a);
            clickWidget(a, Lab::wCode, 1, 0);  // (it does not start before somebody has allowed it)
            const double end = nowSeconds() + 90.0;
            while (nowSeconds() < end && printed("ESP2").find("Python says") == std::string::npos && (!computer("PI1") || computer("PI1")->mistake().text.empty())) frame(a, 1.0 / 60.0), Sleep(1);
            // The button Stop is Ctrl+C: Flask closes its door and comes back, a program that sleeps wakes up.
            const auto waits = [&](const char* what) {
                while (nowSeconds() < end && printed("PI1").find(what) == std::string::npos && computer("PI1") && computer("PI1")->mistake().text.empty()) frame(a, 1.0 / 60.0), Sleep(1);
                run(0.2);
            };
            waits("Running on"), clickWidget(a, Lab::wCode, 2, 0), waits("the server has stopped"), clickWidget(a, Lab::wCode, 2, 0), waits("(the program has ended)");
            std::string all = printed("PI1");
            if (const size_t from = all.find("done\n") + 5, to = all.find("the server has stopped"); to != std::string::npos && from < to) all.erase(from, to - from);  // (what Flask says)
            if (all != "cpython I am the ESP32, and you are 192.168.1.101 192.168.1.1\ndone\nthe server has stopped\nso has the program\n(the program has ended)\n") bad += " it prints '" + printed("PI1").substr(0, 300) + "' " + (computer("PI1") ? computer("PI1")->mistake().text : "") + ";";
            if (printed("ESP2").find("Python says /hello to 192.168.1.142") != 0) bad += " the sketch gets '" + printed("ESP2").substr(0, 300) + "';";
            check(bad.empty(), "a program of this computer's own Python talks with simulated boards, and only with them; Stop reaches it, also in Flask", bad.c_str());
        }
        (void)home;
    }
    // A camera's sheet of paper, the windows that programs open, and what the side panel shows of neural networks.
    static void labPictures(const std::wstring& home) {
        App a;
        if (!drawable(a, 1440, 900)) return check(false, "something to draw on for the cameras");
        a.openLab(true);
        Lab& l   = *a.lab_;
        auto run = [&](double seconds) {
            for (int i = 0; i < 4000 && seconds > 0.0; ++i) {
                const double from = l.live_.time();
                frame(a, 1.0 / 60.0, i % 10 == 0), seconds -= l.live_.time() - from;
            }
            frame(a);
        };
        auto computer = [&]() -> const ckt::Computer* { return static_cast<const ckt::Live&>(l.live_).computer(l.livePart(part(a, "PI1")->id)); };
        auto last     = [&] {  // what its program has said last
            std::string s = computer() ? computer()->program().printed() : "";
            if (const size_t end = s.find("(the program has ended)"); end != std::string::npos) s.resize(end);
            while (!s.empty() && s.back() == '\n') s.pop_back();
            return s.substr(s.rfind('\n') + 1);
        };
        auto side = [&] { return frame(a), wordsOn(a.overlayLayer_, l.side_); };
        auto edit = [&](const wchar_t* code) {  // instead of what is in the editor
            l.picked_ = {part(a, "PI1")->id}, l.boardTab_ = 0, frame(a);
            clickOn(a, {l.codeAt_.left + 60.0f, l.codeAt_.top + 10.0f});
            l.code_.all(), l.code_.put(code), l.codeChanged(), frame(a);
            clickWidget(a, Lab::wCode, 1, 0);
        };

        // Something else is written on the sheet of paper, with the mouse; undo takes it back.
        openExample(a, "digits"), l.fit(), l.picked_.clear(), run(0.8);
        {
            std::string bad;
            const int   cam = part(a, "CAM1")->id;
            auto        paper = [&](float u, float v) {  // where a place of the sheet is in the window
                const ckt::Part& p = *part(a, "CAM1");
                const Point      c = l.toWindow(static_cast<float>(p.at.x), static_cast<float>(p.at.y));
                float            u0, v0, u1, v1;
                l.paperAt(c.x, c.y, p, u0, v0), l.paperAt(c.x + 10.0f, c.y + 10.0f, p, u1, v1);
                return Point{c.x + 10.0f * (u - u0) / (u1 - u0), c.y + 10.0f * (v - v0) / (v1 - v0)};
            };
            const std::string was = text(a), three = last();
            const bool        cleared = clickWidget(a, Lab::wPaper, cam, 11);
            run(0.6);
            const std::string nothing = last();
            press(a, paper(-180.0f, -300.0f));  // a seven
            for (int i = 1; i <= 8; ++i) aimAt(a, paper(-180.0f + 45.0f * static_cast<float>(i), -300.0f));
            for (int i = 1; i <= 8; ++i) aimAt(a, paper(180.0f - 25.0f * static_cast<float>(i), -300.0f + 78.0f * static_cast<float>(i)));
            letGo(a), run(0.6);
            const std::string seven = last(), drawn = part(a, "CAM1")->text;
            l.undoRedo(false), l.undoRedo(false), frame(a);
            const bool back = text(a) == was;
            l.undoRedo(true), l.undoRedo(true), frame(a);
            const bool again = part(a, "CAM1")->text == drawn;
            // Whoever watches the Raspberry Pi's panel keeps it while they write; the camera's frame picks the camera.
            const ckt::Part& c    = *part(a, "CAM1");
            const Point      edge = l.toWindow(static_cast<float>(c.at.x) - 10.5f, static_cast<float>(c.at.y));
            l.picked_ = {part(a, "PI1")->id}, frame(a);
            press(a, paper(300.0f, 300.0f)), letGo(a), frame(a);
            if (l.picked_ != std::set<int>{part(a, "PI1")->id} || part(a, "CAM1")->text == drawn) bad += " writing has closed the computer's panel;";
            l.undoRedo(false), frame(a);
            press(a, edge), letGo(a), frame(a);
            if (l.picked_ != std::set<int>{cam}) bad += " the camera's frame does not pick it;";
            if (three.compare(0, 2, "3:") != 0 || !cleared || nothing != "Nothing that I know" || seven.compare(0, 2, "7:") != 0) bad = " it says \"" + three + "\", of the empty sheet \"" + nothing + "\", of the seven \"" + seven + "\" (" + drawn + ");";
            if (!back || !again) bad += " undo or redo;";
            check(bad.empty(), "a digit is written before the camera with the mouse, and the network reads it; undo and redo", bad.c_str());

            // What the network does with it: how large it is, and each number that is pointed at.
            bad.clear();
            l.picked_ = {part(a, "PI1")->id}, l.boardTab_ = 4, frame(a), run(0.4);
            std::string w = side();
            l.sideScroll_ = 1e6f, w += side() + side();
            for (const char* want : {"digits.tflite", "14,410 weights in 4 layers", "Conv 3\u00D73", "16 maps of 5\u00D75", "32 neurons", "Dense \u00B7 softmax"})
                if (w.find(want) == std::string::npos) bad += std::string(" no '") + want + "' in " + w.substr(w.size() > 500 ? w.size() - 500 : 0) + ";";
            // The strongest of its ten outputs is the seven: pointed at, it says how sure it is.
            int stages = 0;
            for (const Lab::Hot& h : l.hots_)
                if (h.id.what == Lab::wNet) stages = std::max(stages, h.id.a + 1);
            Point     p{};
            if (!widget(a, Lab::wNet, stages - 1, -2, p) && !widget(a, Lab::wNet, stages - 1, 0, p)) bad += fmt(" its %d stages have no outputs;", stages);
            else {
                std::string told;
                D2D1_RECT_F box{};
                for (const Lab::Hot& h : l.hots_)
                    if (h.id == Lab::Id{Lab::wNet, stages - 1, -2}) box = h.at;
                for (float x = box.left + 2.0f; x < box.right; x += 6.0f) {
                    aimAt(a, {x, p.y}), frame(a);
                    for (const Lab::Hot& h : l.hots_)
                        if (h.id == l.hover_ && h.id.what == Lab::wNet && told.find(toUtf8(h.title)) == std::string::npos) told += toUtf8(h.title) + "|";
                }
                for (const char* want : {"Number 0", "Number 7", "Number 9"})
                    if (told.find(want) == std::string::npos) bad += std::string(" pointing shows no '") + want + "' but " + told.substr(0, 200) + ";";
            }
            check(bad.empty(), "the Network tab shows the layers, and says of each number what it is", bad.c_str());

            // The file by itself, beside a program that does not run it.
            bad.clear();
            edit(L"print('hello')\n"), run(0.2);
            l.showFile("digits.tflite"), frame(a), frame(a);
            const std::string f = side();
            for (const char* want : {"14,410 weights in 4 layers", "Conv 3\u00D73"})
                if (f.find(want) == std::string::npos) bad += std::string(" no '") + want + "';";
            clickOn(a, {l.codeAt_.left + 60.0f, l.codeAt_.top + 60.0f}), type(a, L"x");
            if (*part(a, "PI1")->files.find("digits.tflite") != ckt::modelNamed("digits.tflite")) bad += " typing has changed the file;";
            check(bad.empty(), "a network's file shows what is in it, and nobody can write into it", bad.c_str());
            l.showFile("");
        }

        // A program opens windows, one of them over the sheet; it is moved, made larger and closed, and keys go to it.
        {
            std::string bad;
            edit(L"import cv2\nimport numpy as np\na = np.zeros((120, 160, 3), np.uint8)\na[:] = (40, 200, 30)\nwhile True:\n    cv2.imshow('Green', a)\n    k = cv2.waitKey(20)\n    if k == ord('x'):\n        break\n    if k != -1:\n        print('key', k)\nprint('the end')\n");
            run(0.4);
            if (l.opened_.size() != 1 || l.opened_[0].title != "Green") bad += fmt(" %d windows;", static_cast<int>(l.opened_.size()));
            else {
                const int   key = l.opened_[0].key;
                const Point at0 = {l.opened_[0].x, l.opened_[0].y};
                const float wide0 = l.opened_[0].wide;
                const auto  p = pixels(a);
                const size_t dot = (static_cast<size_t>(at0.y + 0.5f * l.opened_[0].high) * a.target_->GetPixelSize().width + static_cast<size_t>(at0.x + 0.5f * wide0)) * 4;
                if (dot + 2 >= p.size() || p[dot] != 40 || p[dot + 1] != 200 || p[dot + 2] != 30) bad += " its colour;";
                Point title{}, corner{}, body{};
                widget(a, Lab::wOpened, key, 1, title);
                pull(a, title, {title.x - 80.0f, title.y + 60.0f});
                if (std::fabs(l.opened_[0].x - at0.x + 80.0f) > 1.5f || std::fabs(l.opened_[0].y - at0.y - 60.0f) > 1.5f) bad += fmt(" it was moved by %.0f, %.0f;", l.opened_[0].x - at0.x, l.opened_[0].y - at0.y);
                widget(a, Lab::wOpened, key, 3, corner);
                pull(a, corner, {corner.x + 50.0f, corner.y + 40.0f});
                if (std::fabs(l.opened_[0].wide - wide0 - 50.0f) > 1.5f) bad += fmt(" it became %.0f wider;", l.opened_[0].wide - wide0);
                const size_t parts = l.sheet_.parts.size();
                widget(a, Lab::wOpened, key, 0, body), clickOn(a, body), type(a, L"r"), run(0.1), strike(a, VK_DELETE), run(0.1), strike(a, VK_LEFT), run(0.1);
                const std::string said = computer()->program().printed();
                if (said.find("key 114\nkey 255\nkey 81\n") == std::string::npos || l.sheet_.parts.size() != parts) bad += " the keys: " + said + ";";
                clickWidget(a, Lab::wOpened, key, 2), run(0.2);  // (its program opens it again)
                if (l.opened_.size() != 1) bad += " it stays closed;";
                else {
                    widget(a, Lab::wOpened, l.opened_[0].key, 0, body), clickOn(a, body), type(a, L"x"), run(0.2);
                    if (!l.opened_.empty() || last().find("the end") == std::string::npos) bad += " it does not end: " + last() + ";";
                }
            }
            check(bad.empty(), "a program's window shows its picture; it is moved, made larger and closed, and the keys go to the program", bad.c_str());
        }

        // Sliders in a window, and the mouse in its picture: the program hears of both.
        {
            std::string bad;
            edit(L"import cv2\nimport numpy as np\ndef heard(what, x, y, flags, param):\n    print('mouse', what, x, y, flags)\ncv2.namedWindow('Set')\n"
                 L"for name in ('Low', 'High'):\n    cv2.createTrackbar(name, 'Set', 20, 200, lambda x, name=name: print(name, x))\n"
                 L"cv2.waitKey(300)\ncv2.imshow('Set', np.zeros((60, 80), np.uint8))\ncv2.setMouseCallback('Set', heard)\nwhile True:\n    cv2.waitKey(20)\n");
            run(0.2);
            const auto all = [&] { return l.opened_.size() == 1 ? l.opened_[0].high : 0.0f; };
            const float low = all();
            run(0.4);
            if (low < 60.0f || all() < low + 60.0f) bad += fmt(" it is %.0f high, and with a picture %.0f;", low, all());
            else {
                const int   key = l.opened_[0].key;
                const Lab::Hot* slider = nullptr;
                for (const Lab::Hot& h : l.hots_)
                    if (h.id == Lab::Id{Lab::wOpened, key, 101}) slider = &h;
                Point body{};
                if (!slider || !widget(a, Lab::wOpened, key, 0, body)) bad += " there is no slider;";
                else {
                    const D2D1_RECT_F at = slider->at;  // (its line begins and ends 9 dots before)
                    pull(a, {at.left + 30.0f, 0.5f * (at.top + at.bottom)}, {0.5f * (at.left + at.right), 0.5f * (at.top + at.bottom)});
                    run(0.1);
                    if (last() != "High 100") bad += " the slider: " + last() + ";";
                    clickOn(a, body), run(0.1);
                    if (computer()->program().printed().find("mouse 1 40 30 1\nmouse 4 40 30 0\n") == std::string::npos) bad += " the mouse: " + computer()->program().printed() + ";";
                }
            }
            check(bad.empty(), "a program's window has its sliders over its picture, and the program hears what the mouse does there", bad.c_str());
        }

        // A picture from a file stands before the camera.
        {
            std::string  bad;
            const int    cam = part(a, "CAM1")->id;
            ckt::Picture red(320, 240, 3);
            for (int y = 0; y < red.h; ++y)
                for (int x = 0; x < red.w; ++x) red.row(y)[3 * x] = 220, red.row(y)[3 * x + 1] = 30, red.row(y)[3 * x + 2] = 20;
            const std::wstring at = home + L"\\red.png";
            const std::string  bytes = ckt::pngOf(red);
            writeBytes(at, bytes);
            l.picked_ = {cam}, frame(a);
            const bool taken = l.takes(at);
            l.openFiles({at}), frame(a);
            const ckt::Part* p = part(a, "CAM1");
            if (!taken || std::lround(p->get("scene")) != 1 || !p->files.find(ckt::kPictureFile)) bad += " it was not taken;";
            edit(L"from picamera2 import Picamera2\nfrom time import sleep\ncam = Picamera2()\ncam.start()\nsleep(0.5)\na = cam.capture_array()[240, 320]\nprint('red' if a[0] > 2 * a[1] and a[0] > 2 * a[2] else a)\n");
            run(1.2);
            if (last().find("red") == std::string::npos && computer()->program().printed().find("red") == std::string::npos) bad += " the camera sees " + last() + ";";
            DeleteFileW(at.c_str());
            check(bad.empty(), "a picture from a file is put before the camera, and it sees that", bad.c_str());
        }
    }
    // Programs of several files, what they write, machine code, and programs that run in this computer's own Python.
    static void labPrograms(const std::wstring& home) {
        App a;
        if (!drawable(a, 1440, 900)) return check(false, "something to draw on for the programs");
        a.openLab(true);
        Lab& l   = *a.lab_;
        auto run = [&](double seconds) {  // of the circuit's time
            for (int i = 0; i < 4000 && seconds > 0.0; ++i) {
                const double from = l.live_.time();
                frame(a, 1.0 / 60.0, i % 10 == 0), seconds -= l.live_.time() - from;
            }
            frame(a);
        };
        // Until something is so, but only for so many seconds of this computer's: a compiler or another Python takes its time.
        auto until = [&](double seconds, const std::function<bool()>& so) {
            const double end = nowSeconds() + seconds;
            while (!so() && nowSeconds() < end) frame(a, 1.0 / 60.0), Sleep(2);
            return frame(a), so();
        };
        auto computer = [&](const char* name) -> const ckt::Computer* {
            const ckt::Part* p = part(a, name);
            return p ? static_cast<const ckt::Live&>(l.live_).computer(l.livePart(p->id)) : nullptr;
        };
        auto printed = [&](const char* name) { return computer(name) ? computer(name)->program().printed() : std::string("no computer"); };
        auto names   = [&](const char* name) {
            std::string s;
            for (const auto& f : part(a, name)->files.all()) s += (s.empty() ? "" : " ") + f.first;
            return s;
        };
        auto side = [&] { return frame(a), wordsOn(a.overlayLayer_, l.side_); };
        auto edit = [&](const wchar_t* code) {  // instead of what is in the editor
            clickOn(a, {l.codeAt_.left + 60.0f, l.codeAt_.top + 10.0f});
            l.code_.all(), l.code_.put(code), l.codeChanged(), frame(a);
        };
        const std::wstring at = home + L"\\programs";
        const std::vector<std::wstring> folders = {L"", L"\\kit", L"\\kit\\deep", L"\\kit\\__pycache__", L"\\blink", L"\\empty", L"\\robot"};
        for (const std::wstring& f : folders) CreateDirectoryW((at + f).c_str(), nullptr);
        const std::vector<std::pair<std::wstring, std::string>> files = {
            {L"\\start.py", "\xEF\xBB\xBFimport helper, nothing_like_this_is_here_but_that_is_no_matter as x\r\nfrom kit.deep import low\r\n"},
            {L"\\helper.py", "import kit.more\r\ndef twice(x):\r\n    return kit.more.LOTS * x\r\n"},
            {L"\\other.py", "print('nobody has asked for me')\r\n"},
            {L"\\kit\\more.py", "LOTS = 2\r\n"},
            {L"\\kit\\deep\\__init__.py", ""},
            {L"\\kit\\deep\\low.py", "from ..more import LOTS\r\nname = 'kit of ' + str(LOTS)\r\n"},
            {L"\\kit\\__pycache__\\more.pyc", std::string("\x01\x00\x02", 3)},
            {L"\\data.csv", "1;2;3\r\n"},
            {L"\\network.bin", std::string("\x08\x07\x00\x12\x34", 5)},
            {L"\\blink\\blink.ino", "#include \"pins.h\"\r\nextern int count;\r\nvoid setup() { pinMode(kLed, OUTPUT); Serial.begin(9600); }\r\nvoid loop() { digitalWrite(kLed, HIGH); count = more(count); Serial.println(count); delay(100); }\r\n"},
            {L"\\blink\\pins.h", "#pragma once\r\nconst int kLed = 13;\r\nint more(int x);\r\n"},
            {L"\\blink\\more.cpp", "#include \"pins.h\"\r\nint count = 5;\r\nint more(int x) { return x + 1; }\r\n"},
            {L"\\blink\\notes.txt", "not for the compiler"},
            {L"\\robot\\robot.py", "print(open('map.txt').read())\r\n"},
            {L"\\robot\\map.txt", "a wall"},
            {L"\\toggle.hex", ":0E000000259A1D9A80E090E00197F1F7FACF63\r\n:00000001FF\r\n"},  // sbi DDRB,5; again: sbi PINB,5; 65536 times 4 cycles; rjmp again
        };
        for (const auto& [name, bytes] : files) writeBytes(at + name, bytes);

        // A program comes with the modules that it imports and that lie beside it, and with nothing else.
        openExample(a, "pi");
        l.picked_ = {part(a, "PI1")->id}, l.boardTab_ = 0, frame(a);
        {
            const std::string before = text(a);
            const bool        opened = l.openFile(at + L"\\start.py");
            const std::string came   = names("PI1");
            const bool        added  = l.addFile(part(a, "PI1")->id, at + L"\\data.csv") && l.addFile(part(a, "PI1")->id, at + L"\\network.bin");
            l.showFile("");
            edit(L"import helper, time\nfrom kit.deep import low\nwith open('log.txt', 'w') as f:\n    for k in range(3):\n        f.write('line %d\\n' % helper.twice(k))\n"
                 L"print(low.name, open('data.csv').read().strip(), len(open('network.bin', 'rb').read()))\n");
            const bool ran = clickWidget(a, Lab::wCode, 1, 0);
            run(0.3);
            check(opened && came == "helper.py kit/deep/__init__.py kit/deep/low.py kit/more.py" && added && ran && printed("PI1").compare(0, 17, "kit of 2 1;2;3 5\n") == 0,
                  "a program comes with the modules that it imports, folders and all; data are put beside it, and it reads them", ("files: " + came + "; it says " + printed("PI1").substr(0, 200)).c_str());

            // Their tabs: a folder opens, a module of it is changed, a file is taken off and brought back.
            // (By number: data.csv 1, helper.py 2, kit/deep/__init__.py 3, kit/deep/low.py 4, kit/more.py 5, network.bin 6)
            Point p{};
            std::string bad;
            if (!widget(a, Lab::wCode, 10, 2, p) || !widget(a, Lab::wCode, 10, 6, p) || widget(a, Lab::wCode, 10, 5, p)) bad += " the tabs at first;";
            if (!clickWidget(a, Lab::wCode, 16, 1) || !clickWidget(a, Lab::wCode, 10, 5) || l.codeFile_ != "kit/more.py") bad += " the module in the folder does not open;";
            edit(L"LOTS = 7\n");
            clickWidget(a, Lab::wCode, 1, 0), run(0.3);
            if (printed("PI1").find("kit of 7 ") == std::string::npos) bad += " the change is not used: " + printed("PI1").substr(0, 100) + ";";
            if (!clickWidget(a, Lab::wCode, 10, 6) || side().find("08 07 00 12 34") == std::string::npos) bad += " a file that is no text is not shown byte by byte;";
            if (!clickWidget(a, Lab::wCode, 11, 6) || names("PI1").find("network.bin") != std::string::npos) bad += " a file is not taken off;";
            l.undoRedo(false), frame(a);
            if (names("PI1").find("network.bin") == std::string::npos) bad += " undo does not bring it back;";
            if (!clickWidget(a, Lab::wCode, 17, 1) || names("PI1") != "data.csv helper.py network.bin") bad += " a folder is not taken off: " + names("PI1") + ";";
            l.undoRedo(false), frame(a);
            if (names("PI1").find("kit/deep/low.py") == std::string::npos) bad += " undo does not bring the folder back;";
            check(bad.empty(), "the files have tabs, and folders open: a module is changed, others are taken off, and undo brings them back", bad.c_str());

            // What the program has written is there to be read, and is kept if somebody wants it.
            bad.clear();
            l.showFile(""), clickWidget(a, Lab::wCode, 1, 0), run(0.3);
            if (!clickWidget(a, Lab::wCode, 14, 1) || side().find("line 14|") == std::string::npos) bad += " it is not shown;";
            if (names("PI1").find("log.txt") != std::string::npos || !clickWidget(a, Lab::wCode, 15, 1) || names("PI1").find("log.txt") == std::string::npos || l.codeFile_ != "log.txt" || l.code_.text() != L"line 0\nline 7\nline 14\n") bad += " it is not kept;";
            check(bad.empty(), "what a program has written is shown, and is put beside it if one wants to keep it", bad.c_str());

            // A mistake in a module: a click leads there.
            l.showFile("helper.py");
            edit(L"import kit.more\ndef twice(x):\n    return kit.more.LOTS * y\n");
            clickWidget(a, Lab::wCode, 1, 0), run(0.3), l.showFile(""), frame(a);
            const std::string wrong = computer("PI1") ? computer("PI1")->mistake().text : "";
            const bool        leads = clickWidget(a, Lab::wCode, 4, 0) && l.codeFile_ == "helper.py" && l.code_.selection().find(L"return kit.more.LOTS * y") != std::wstring::npos;
            check(wrong.find("helper.py, line 3: ") == 0 && leads, "a mistake in a module is told with its place, and a click leads there", wrong.c_str());
            for (int i = 0; i < 100 && text(a) != before; ++i) l.undoRedo(false);
            check(text(a) == before, "undo goes back to the program that was there first");
        }

        // Folders and several files at once.
        openExample(a, "motor");
        l.picked_ = {part(a, "UNO1")->id}, frame(a);
        {
            std::string bad;
            const bool  took = l.takes(at + L"\\blink");
            l.openFiles({at + L"\\blink"});
            run(0.35);
            if (!took || names("UNO1") != "more.cpp pins.h" || printed("UNO1").compare(0, 9, "6\r\n7\r\n8\r\n") != 0) bad += " the folder of a sketch: " + names("UNO1") + ", it says " + printed("UNO1").substr(0, 60) + (computer("UNO1") ? computer("UNO1")->mistake().text : "") + ";";
            const std::string was = text(a);
            if (l.openFile(at + L"\\empty") || !a.noticeBad_ || l.openFile(at + L"\\start.py") || !a.noticeBad_ || text(a) != was) bad += " an empty folder or a program in Python changes something on an Uno;";
            openExample(a, "pi"), l.picked_ = {part(a, "PI1")->id}, frame(a);
            l.openFiles({at + L"\\robot"}), run(0.2);
            if (names("PI1") != "map.txt" || printed("PI1").compare(0, 7, "a wall\n") != 0) bad += " the folder of a program: " + names("PI1") + ", it says " + printed("PI1").substr(0, 60) + ";";
            l.openFiles({at + L"\\data.csv", at + L"\\kit", at + L"\\robot\\robot.py"}), frame(a);
            if (names("PI1") != "data.csv kit/deep/__init__.py kit/deep/low.py kit/more.py map.txt") bad += " several at once: " + names("PI1") + ";";
            check(bad.empty(), "the folder of a sketch, that of a program, and several files dropped at once are what they were meant to be", bad.c_str());
        }

        // Machine code: from a .hex file, beside a chip that runs other code, while the circuit is changed. It is saved with the circuit.
        openExample(a, "sine");
        {
            std::string bad;
            auto        volts = [&](const std::string& name, const char* pin) {
                const ckt::Part* p = part(a, name.c_str());
                const int        i = p ? l.livePart(p->id) : -1, k = p ? p->kind().pin(pin) : -1;
                return i < 0 || k < 0 ? -99.0 : l.live_.net(l.live_.nets().pins[static_cast<size_t>(i)][static_cast<size_t>(k)]);
            };
            l.before(L"a second board");
            const int       id     = l.sheet_.parts[static_cast<size_t>(l.sheet_.add(ckt::makePart(ckt::Is::Nano, {60, 12})))].id;
            const ckt::Part nano   = l.sheet_.parts.back();
            const std::string second = nano.name;
            l.sheet_.add(ckt::makePart(ckt::Is::Probe, nano.pin(nano.kind().pin("D13")))), l.changed();
            l.setSpeed(0.05), l.picked_ = {id}, l.boardTab_ = 0, frame(a);
            if (!l.openFile(at + L"\\toggle.hex")) bad += " the .hex file is refused;";
            int    turns = 0;
            double was   = volts(second, "D13"), low = 9.0, high = -9.0;
            for (int i = 0; i < 4000 && turns < 6 && l.live_.time() < 0.15; ++i) {  // (a slow computer needs more rounds)
                l.live_.run(5e-4, 0.05);
                const double v = volts(second, "D13"), s = volts("C2", "1");
                turns += (v > 2.5) != (was > 2.5), was = v, low = std::min(low, s), high = std::max(high, s);
                if (i == 40) {  // (a change of the other one's circuit)
                    l.before(L"a value"), l.sheet_.parts[static_cast<size_t>(l.sheet_.part(part(a, "R1")->id))].put("ohms", 1100.0), l.values();
                    l.before(L"a lamp"), l.sheet_.add(ckt::makePart(ckt::Is::Led, {60, 40})), l.changed();
                }
            }
            const double t = l.live_.time();
            if (turns < 6 || t > 0.115)  // (each 16.4 ms, from its start on)
                bad += fmt(" pin 13 of %s turns %d times in %.4f s, and is at %.2f V (%s);", second.c_str(), turns, t, was, !computer(second.c_str()) ? "it is not there" : !computer(second.c_str())->on() ? "it is off" : computer(second.c_str())->mistake().text.c_str());
            if (high - low < 3.0) bad += fmt(" the first one's sine goes from %.2f to %.2f V;", low, high);
            frame(a);
            if (side().find("Machine code|") == std::string::npos) bad += " it does not say that this is machine code;";
            const std::string saved = text(a);
            writeBytes(at + L"\\two.circuit", saved);
            openExample(a, "led");
            if (!l.openFile(at + L"\\two.circuit") || text(a) != saved) bad += " it does not come back from its file;";
            frame(a), run(0.002);
            if (!computer("UNO1") || !computer("UNO1")->translated() || l.builder_.works(part(a, "UNO1")->id) || !ckt::codeOf(ckt::Is::Uno, part(a, "UNO1")->text, part(a, "UNO1")->files)) bad += " after opening, the code has to be made again;";
            check(bad.empty(), "machine code from a file runs beside another chip's, while the circuit is changed; both are saved with it", bad.c_str());
        }

        // A computer without the Arduino IDE says so, and the sketch goes on as it was.
        {
            const wchar_t* const kHide[] = {L"LOCALAPPDATA", L"ProgramFiles", L"PATH"};
            std::vector<std::wstring> was;
            for (const wchar_t* n : kHide) was.push_back(environmentOf(n)), SetEnvironmentVariableW(n, at.c_str());
            openExample(a, "motor");
            l.picked_ = {part(a, "UNO1")->id}, l.boardTab_ = 0, frame(a);
            const int  id   = part(a, "UNO1")->id;
            const bool none = SketchBuilder::compiler().empty(), asked = clickWidget(a, Lab::wCode, 3, 1);
            const bool told = until(20.0, [&] { return l.refused_.count(id) != 0; }) && side().find("not compiled|") != std::string::npos;
            run(0.1);
            check(none && asked && told && !ckt::runsCode(*part(a, "UNO1")) && computer("UNO1") && computer("UNO1")->translated() && l.refused_[id].why.find(L"arduino.cc") != std::wstring::npos,
                  "without the Arduino IDE it is said that there is no compiler, and the sketch runs on", toUtf8(l.refused_.count(id) ? l.refused_[id].why : L"nothing is said").c_str());
            for (size_t i = 0; i < was.size(); ++i) SetEnvironmentVariableW(kHide[i], was[i].empty() ? nullptr : was[i].c_str());
        }
        // What its messages mean.
        {
            static const struct {
                const char *said, *wrong;
                int         line;
            } kSaid[] = {
                {"C:\\x\\sketch.ino: In function 'void loop()':\r\nC:\\x\\sketch.ino:7:48: error: 'x' was not declared in this scope\r\n  7 | x = 1;\r\nError during build: exit status 1\r\n", "'x' was not declared in this scope", 7},
                {"In file included from C:\\x\\sketch.ino:1:0:\r\nC:\\x\\pins.h:2:22: error: expected ';' before 'int'\r\n", "pins.h, line 2: expected ';' before 'int'", 0},
                {"C:\\x\\sketch.ino:3:10: fatal error: Nobody.h: No such file or directory\r\ncompilation terminated.\r\n", "Nobody.h: No such file or directory", 3},
                {"C:\\t\\cc.o: In function `loop':\r\nC:\\x\\sketch.ino:9: undefined reference to `missing()'\r\ncollect2.exe: error: ld returned 1 exit status\r\n", "nothing defines `missing()'", 0},
                {"Sketch too big; see https://support.arduino.cc for tips\r\nError during build: text section exceeds available space in board\r\n", "Sketch too big; see https://support.arduino.cc for tips", 0},
                {"Error during build: Platform 'arduino:avr' not found: platform not installed\r\n", "The Arduino IDE has no compiler for this board yet: install \"Arduino AVR Boards\" in its Boards Manager.", 0},
                {"", "The compiler made nothing of this sketch, and does not say why.", 0},
            };
            std::string bad;
            for (const auto& k : kSaid) {
                SketchBuilder::Result r;
                r.job.files.put("pins.h", "x");
                SketchBuilder::understand(k.said, r);
                if (r.wrong != k.wrong || r.line != k.line) bad += fmt("\n    line %d: ", r.line) + r.wrong;
            }
            check(bad.empty(), "what the compiler says becomes the mistake and its line in the sketch", bad.c_str());
        }
        // With it: a sketch of several files and a library of the chip's own, which the lab itself does not know.
        if (SketchBuilder::compiler().empty()) {
            std::printf("  [ -- ] the Arduino IDE's compiler: there is none on this computer\n");
        } else {
            openExample(a, "motor"), l.picked_ = {part(a, "UNO1")->id}, frame(a);
            const int id = part(a, "UNO1")->id;
            l.openFile(at + L"\\blink"), frame(a);
            const bool asked = clickWidget(a, Lab::wCode, 3, 1), works = l.builder_.works(id) || !l.builder_.idle();
            const bool made  = until(240.0, [&] { return ckt::runsCode(*part(a, "UNO1")) || l.refused_.count(id) != 0; });
            run(0.35);
            const std::string said = printed("UNO1");
            check(asked && works && made && ckt::runsCode(*part(a, "UNO1")) && said.find("6\r\n7\r\n8\r\n") != std::string::npos, "the Arduino IDE's compiler makes machine code of a sketch of several files, and that runs",
                  (toUtf8(l.refused_.count(id) ? l.refused_[id].why : L"") + " it says " + said.substr(0, 100)).c_str());
        }

        // This computer's own Python: it does not start before somebody has allowed it; then its pins are the circuit's.
        if (PythonDoor::python().empty()) {
            std::printf("  [ -- ] this computer's own Python: there is none\n");
        } else {
            openExample(a, "pi"), l.picked_ = {part(a, "PI1")->id}, l.boardTab_ = 0, frame(a);
            const int pi = part(a, "PI1")->id;
            l.addFile(pi, at + L"\\kit"), l.showFile("");
            edit(L"import sys, os\nfrom gpiozero import LED\nfrom kit.deep import low\nled = LED(18)\nled.on()\nwith open('seen.txt', 'w') as f:\n    f.write(low.name)\n"
                 L"print(sys.implementation.name, low.name, os.path.basename(low.__file__))\ninput()\n");
            std::string bad;
            if (!clickWidget(a, Lab::wCode, 3, 1) || !ckt::runsOutside(*part(a, "PI1"))) bad += " it cannot be chosen;";
            for (int i = 0; i < 60; ++i) frame(a, 1.0 / 60.0);
            if (!l.asks(*part(a, "PI1")) || side().find("waits for you|") == std::string::npos || !printed("PI1").empty() || !l.door_.folderOf(pi).empty()) bad += " it does not wait: " + printed("PI1") + ";";
            if (!clickWidget(a, Lab::wCode, 1, 0) || !until(90.0, [&] { return printed("PI1").find('\n') != std::string::npos || (computer("PI1") && !computer("PI1")->mistake().text.empty()); })) bad += " it does not start;";
            if (printed("PI1").find("cpython kit of 2 low.py") != 0) bad += " it says '" + printed("PI1").substr(0, 200) + "' " + (computer("PI1") ? computer("PI1")->mistake().text : "") + ";";
            const std::wstring place = l.door_.folderOf(pi);
            std::string        seen;
            if (place.empty() || !readFile(place + L"\\seen.txt", seen) || seen != "kit of 2") bad += " what it has written is not in its folder;";
            const int i = l.livePart(pi);
            run(0.01);
            if (const double v = l.live_.net(l.live_.nets().pins[static_cast<size_t>(i)][static_cast<size_t>(part(a, "PI1")->kind().pin("GPIO18"))]); v < 2.5) bad += fmt(" its pin is at %.2f V;", v);
            // The same circuit in another window has to ask again.
            {
                writeBytes(at + L"\\real.circuit", text(a));
                App b;
                if (drawable(b, 1280, 720)) {
                    b.openLab(true);
                    b.lab_->openFile(at + L"\\real.circuit");
                    for (int k = 0; k < 30; ++k) frame(b, 1.0 / 60.0);
                    if (!part(b, "PI1") || !b.lab_->asks(*part(b, "PI1"))) bad += " a circuit from a file runs it without a word;";
                }
            }
            if (!clickWidget(a, Lab::wCode, 3, 0) || ckt::runsOutside(*part(a, "PI1"))) bad += " the lab's own cannot be chosen again;";
            DeleteFileW((place + L"\\seen.txt").c_str());
            // When the lab closes, its copies of the circuit's files go; what a program has written, or has changed, stays.
            std::wstring left;
            {
                PythonDoor door;
                ckt::Files with;
                with.put("kit/one.txt", "1"), with.put("kit/deep/two.txt", "2"), with.put("three.txt", "3");
                const std::string says = "print('What a program writes is written here')\n";
                door.circuit(100000), door.allow(says, with);  // (a number that no circuit here has)
                const auto link = door.open(7, says, with, ckt::Abode());
                left = door.folderOf(7);
                std::string one, main;
                if (!link || !readFile(left + L"\\kit\\one.txt", one) || one != "1" || !readFile(left + L"\\main.py", main) || main != says) bad += " its files are not beside it;";
                writeBytes(left + L"\\new.txt", "4"), writeBytes(left + L"\\three.txt", "3+");  // (one that did it itself might be at it twice)
            }
            std::string two, three;
            const auto  is = [&left](const wchar_t* name) { return GetFileAttributesW((left + name).c_str()) != INVALID_FILE_ATTRIBUTES; };
            if (left.empty() || is(L"\\main.py") || is(L"\\kit") || !readFile(left + L"\\new.txt", two) || two != "4" || !readFile(left + L"\\three.txt", three) || three != "3+")
                bad += " afterwards not just what it has written is left (" + two + ", " + three + ");";
            for (const wchar_t* name : {L"\\new.txt", L"\\three.txt"}) DeleteFileW((left + name).c_str());
            RemoveDirectoryW(left.c_str());
            check(bad.empty(), "this computer's Python waits until it is allowed to run a program; then its pins are the circuit's", bad.c_str());
        }

        for (const auto& [name, bytes] : files) DeleteFileW((at + name).c_str());
        for (const wchar_t* name : {L"\\two.circuit", L"\\real.circuit"}) DeleteFileW((at + name).c_str());
        for (auto f = folders.rbegin(); f != folders.rend(); ++f) RemoveDirectoryW((at + *f).c_str());
    }


    static void writeBytes(const std::wstring& path, const std::string& bytes) {
        const HANDLE f    = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        DWORD        done = 0;
        if (f != INVALID_HANDLE_VALUE) WriteFile(f, bytes.data(), static_cast<DWORD>(bytes.size()), &done, nullptr), CloseHandle(f);
    }

    // Copies of everything, sheets that are full, circuits that are too large, and a last circuit that cannot be read.
    static void labLarge(const std::wstring& home) {
        const std::string damaged = "circuit lab 1\npart nonsense X1 0,0\n";
        writeBytes(home + L"\\last.circuit", damaged);
        App a;
        if (!drawable(a, 1280, 800)) return check(false, "something to draw on for the large circuits");
        a.openLab(true);
        Lab&        l = *a.lab_;
        std::string kept(200, '\0');
        const HANDLE f    = CreateFileW((home + L"\\unreadable.circuit").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        DWORD        size = 0;
        if (f != INVALID_HANDLE_VALUE) ReadFile(f, &kept[0], static_cast<DWORD>(kept.size()), &size, nullptr), CloseHandle(f);
        kept.resize(size);
        check(part(a, "PI1") && kept == damaged && GetFileAttributesW((home + L"\\last.circuit").c_str()) == INVALID_FILE_ATTRIBUTES && a.noticeBad_,
              "a last circuit that cannot be read is kept under another name, and it is said");

        const auto all = [&l] {
            l.picked_.clear();
            for (const ckt::Part& p : l.sheet_.parts) l.picked_.insert(p.id);
            for (const ckt::Wire& w : l.sheet_.wires) l.picked_.insert(w.id);
        };
        std::string bad;
        for (const char* key : {"counter", "mains", "pi"}) {
            openExample(a, key);
            const std::string was   = text(a);
            const size_t      parts = l.sheet_.parts.size(), wires = l.sheet_.wires.size();
            const int         nets  = l.sheet_.nets().count;
            all(), l.twin();
            for (int i = 0; i < 60; ++i) frame(a, 1.0 / 60.0, i > 57);
            const ckt::Rect b = l.sheet_.bounds();
            const Point     p = l.toWindow(static_cast<float>(b.x0), static_cast<float>(b.y0)), q = l.toWindow(static_cast<float>(b.x1), static_cast<float>(b.y1));
            const bool      seen  = p.x >= l.area_.left && p.y >= l.area_.top && q.x <= l.area_.right && q.y <= l.area_.bottom;
            const bool      twice = l.sheet_.parts.size() == 2 * parts && l.sheet_.wires.size() == 2 * wires && l.sheet_.nets().count == 2 * nets && joined(l.sheet_, 0, parts) == joined(l.sheet_, parts);
            l.undoRedo(false);
            if (!seen || !twice || text(a) != was) bad += std::string(" ") + key + (twice ? "" : ": not twice the same") + (seen ? ";" : ", not to be seen;");
        }
        check(bad.empty(), "a copy of everything stands beside it, is a circuit like it, and is to be seen", bad.c_str());

        // A sheet that is full takes nothing more, and nothing is done by halves. It can be saved, and opened again.
        const auto many = [](ckt::Is is, int n, int row, int step) {
            ckt::Sheet s;
            for (int i = 0; i < n; ++i) s.add(ckt::makePart(is, {(i % row) * step - row * step / 2, (i / row) * step - n / row * step / 2}));
            return s;
        };
        const int most = static_cast<int>(ckt::Sheet::kMostParts);
        l.load(many(ckt::Is::Resistor, most / 2 + 1, 40, 8), L"many parts");
        std::string  was   = text(a);
        const size_t steps = l.undo_.size();
        all(), l.twin();
        const bool refused = text(a) == was && l.undo_.size() == steps && a.noticeBad_;
        l.load(many(ckt::Is::Resistor, most, 60, 8), L"as many as there can be");
        was = text(a);
        l.carry(ckt::Is::Led, false), l.place(400.0f, 300.0f);
        ckt::Sheet  back;
        std::string why;
        check(refused && text(a) == was && !l.carried_.on && back.load(was, why) && back.save() == was,
              fmt("a sheet takes %d parts: more are refused as a whole, and it can be saved and opened again", most).c_str(), why.c_str());

        // More than can be simulated: it is said in words, there is no use in starting again, and a step back it goes on.
        openExample(a, "led");
        l.load(many(ckt::Is::Pi5, 1200, 40, 40), L"many computers");
        frame(a, 1.0 / 60.0);
        Point      at{};
        const bool said = l.live_.error().find("too large") != std::string::npos && !widget(a, Lab::wMistake, 0, 0, at);
        int        told = 0;
        for (const ckt::Finding& found : ckt::review(l.live_)) told += found.level == ckt::Finding::Problem;
        l.undoRedo(false);
        const double t = l.live_.time();
        for (int i = 0; i < 5; ++i) frame(a, 1.0 / 60.0);
        check(said && told == 1 && l.live_.error().empty() && l.live_.time() > t && part(a, "D1"),
              "1200 Raspberry Pis are too many to simulate: it says so, and nothing else, and after a step back all goes on", fmt("%d problems. %s", told, l.live_.error().c_str()).c_str());

        // Texts that are too long are not taken.
        TextEdit line(true), page;
        line.set(L"a"), page.set(L"b");
        const bool too = line.put(std::wstring(5000, L'x')) || page.put(std::wstring(200000, L'x'));
        check(!too && line.text() == L"a" && page.text() == L"b" && page.put(std::wstring(199999, L'x')) && line.put(L" name"), "a line of 5000 characters and a program of 200001 are refused");
        a.openLab(false);
    }

    static void labOn(App& a, const std::wstring& home) {
        a.loadPreset(1);
        run(a, 300);
        const dp::State pendulum = a.sim_.state();
        a.openLab(true);
        Lab& l = *a.lab_;
        check(a.labOpen_ && frame(a) && part(a, "PI1") && !l.hots_.empty(), "E opens it, with the Raspberry Pi's circuit at first");

        // Every ready circuit: it runs, is drawn, and nothing is wrong with it. Each of its parts can be picked.
        std::string bad;
        int         parts = 0;
        for (const ckt::Example& e : ckt::examples()) {
            openExample(a, e.key);
            bool fine = true;
            for (int i = 0; i < 20; ++i) fine = frame(a, 1.0 / 60.0) && fine;
            l.reviewAt_ = 0.0, frame(a);
            if (!fine || !l.live_.error().empty() || !(l.live_.time() > 0.0)) bad += std::string(" ") + e.key + " " + l.live_.error();
            const bool lacks = e.brings && GetFileAttributesW((exeDirectory() + fromUtf8(e.brings)).c_str()) == INVALID_FILE_ATTRIBUTES;  // (its network belongs to whoever has trained it)
            for (const ckt::Finding& f : l.findings_)  // (one of them wants real Python, and waits until it is allowed to)
                if (f.level != ckt::Finding::Note && f.text.find("waits for you") == std::string::npos && !lacks) bad += std::string(" ") + e.key + ": " + f.text;
            for (size_t i = 0; i < l.sheet_.parts.size(); ++i) {
                l.picked_ = {l.sheet_.parts[i].id};
                if (!frame(a)) bad += std::string(" ") + e.key + ": " + l.sheet_.parts[i].name;
                ++parts;
            }
        }
        check(bad.empty(), fmt("%d ready circuits run and are drawn, each of their %d parts picked", static_cast<int>(ckt::examples().size()), parts).c_str(), bad.c_str());

        // The pictures that are kept show what drawing them would: also when time has just been stopped.
        bad.clear();
        int most = 0;
        for (const char* key : {"pi", "mains", "servo", "amplifier", "motor", "garden"})
            for (bool light : {false, true}) {
                theme::apply(light);
                openExample(a, key);
                a.mouseInside_ = false;
                for (int i = 0; i < 25; ++i) frame(a, 1.0 / 60.0);
                l.pause(true);
                l.reviewAt_ = 0.0, l.tickAt_ = 0.0, frame(a);
                l.tickAt_ = 1e300, l.touchedAt_ = l.now_;
                for (int i = 0; i < 3; ++i) frame(a);
                const std::vector<uint8_t> shown = pixels(a);
                frame(a, 0.0, false);
                const std::vector<uint8_t> drawn = pixels(a);
                l.tickAt_ = 0.0;
                size_t       others = 0, x0 = 100000, y0 = 100000, x1 = 0, y1 = 0;  // how many, and where
                int          far_   = 0;
                const size_t wide   = std::max<size_t>(1, a.target_->GetPixelSize().width);
                for (size_t i = 0; i < std::min(shown.size(), drawn.size()); ++i) {
                    const int d = std::abs(static_cast<int>(shown[i]) - static_cast<int>(drawn[i]));
                    far_ = std::max(far_, d), others += d > 3;
                    if (d > 3) x0 = std::min(x0, i / 4 % wide), x1 = std::max(x1, i / 4 % wide), y0 = std::min(y0, i / 4 / wide), y1 = std::max(y1, i / 4 / wide);
                }
                most = std::max(most, far_);
                // (An edge covers a sixteenth of a pixel more or less, now and then: Direct2D's rounding.)
                if (shown.empty() || shown.size() != drawn.size() || others > 24 || far_ > 16) bad += fmt(" %s: %zu bytes differ by up to %d, from (%zu, %zu) to (%zu, %zu);", key, others, far_, x0, y0, x1, y1);
            }
        theme::apply(false);
        check(bad.empty(), fmt("the pictures that it keeps are what drawing would give (within %d of 255)", most).c_str(), bad.c_str());

        // A circuit from nothing, with the mouse alone.
        l.newCircuit(), frame(a);
        l.pause(false);
        for (int i = 0; i < 40; ++i) frame(a, 1.0 / 20.0);
        check(l.pace_ == 1.0, "an empty sheet is not called slow: there is nothing to calculate");
        const auto drop = [&](int group, ckt::Is is, float x, float y) {
            Point tile{};
            if (!clickWidget(a, Lab::wGroup, group, 0) || !widget(a, Lab::wTile, static_cast<int>(is), 0, tile)) return false;
            pull(a, tile, l.toWindow(x, y));
            return !l.sheet_.parts.empty() && l.sheet_.parts.back().is == is;
        };
        const size_t steps = l.undo_.size();
        bool         ok    = drop(ckt::gSource, ckt::Is::Battery, -8.0f, 0.0f) && drop(ckt::gBasic, ckt::Is::Resistor, 0.0f, -6.0f) && drop(ckt::gDiode, ckt::Is::Led, 8.0f, 0.0f);
        strike(a, 'R');  // the LED, which is still picked, stands upright
        ok = ok && drop(ckt::gWiring, ckt::Is::Ground, -8.0f, 6.0f) && l.sheet_.parts.size() == 4;
        check(ok, "parts are dragged from the shelf onto the sheet, and turned");
        const std::string battery = l.sheet_.parts[0].name, led = l.sheet_.parts[2].name, ground = l.sheet_.parts[3].name;
        pull(a, pinOf(a, battery.c_str(), "+"), pinOf(a, "R1", "1"));
        pull(a, pinOf(a, "R1", "2"), pinOf(a, led.c_str(), "A"));
        pull(a, pinOf(a, led.c_str(), "K"), pinOf(a, battery.c_str(), "-"));
        pull(a, pinOf(a, ground.c_str(), l.sheet_.parts[3].kind().pins[0].name), pinOf(a, battery.c_str(), "-"));
        const std::vector<int> want = {1, 0, 1, 2, 2, 0, 0};
        ok = joined(l.sheet_) == want;
        for (int i = 0; i < 30; ++i) frame(a, 1.0 / 60.0);
        const double amps = l.live_.through(l.livePart(part(a, "R1")->id)), drop_ = l.live_.across(l.livePart(part(a, led.c_str())->id));
        check(ok && l.sheet_.wires.size() == 4 && std::fabs(amps * 1000.0 + drop_ - 9.0) < 0.05 && drop_ > 1.5 && drop_ < 2.4,
              fmt("wires are drawn from pin to pin, and at once a current flows: %.2f mA, the LED has %.2f V", 1e3 * amps, drop_).c_str(), joined(l.sheet_) == want ? "" : text(a).c_str());
        {
            const std::string whole = text(a);
            const size_t      now   = l.undo_.size();
            while (l.undo_.size() > steps) l.undoRedo(false);
            const bool empty = l.sheet_.parts.empty() && l.sheet_.wires.empty();
            while (!l.redo_.empty()) l.undoRedo(true);
            check(empty && now == steps + 9 && text(a) == whole, fmt("undo takes the %zu steps back one by one, and redo brings them all again", now - steps).c_str());
        }

        // Values: typed, refused, turned with the wheel and Shift.
        clickOn(a, l.toWindow(static_cast<float>(part(a, "R1")->at.x), static_cast<float>(part(a, "R1")->at.y)));
        const int id = part(a, "R1")->id;
        ok = clickWidget(a, Lab::wValue, id, 0) && l.edit_;
        if (ok) l.edit_->text.all(), type(a, L"4k7"), strike(a, VK_RETURN);
        ok = ok && !l.edit_ && part(a, "R1")->get("ohms") == 4700.0;
        ok = ok && clickWidget(a, Lab::wValue, id, 0) && l.edit_;
        if (ok) l.edit_->text.all(), type(a, L"abc"), strike(a, VK_RETURN);
        ok = ok && l.edit_ && l.edit_->bad;
        strike(a, VK_ESCAPE);
        ok = ok && !l.edit_ && part(a, "R1")->get("ohms") == 4700.0;
        for (int i = 0; i < 30; ++i) frame(a, 1.0 / 60.0);
        const double less = l.live_.through(l.livePart(id));
        check(ok && less < 0.3 * amps && less > 0.15 * amps, fmt("a value is typed (4k7), and what is no value is refused; now %.2f mA flow", 1e3 * less).c_str());
        const Point at   = l.toWindow(static_cast<float>(part(a, "R1")->at.x), static_cast<float>(part(a, "R1")->at.y));
        const float size = l.zoom_;
        a.onMouseMove(at.x, at.y), a.onWheel(at.x, at.y, 1.0, 0), frame(a);
        ok = l.zoom_ > size && part(a, "R1")->get("ohms") == 4700.0;
        a.onWheel(at.x, at.y, 1.0, MK_SHIFT), frame(a);
        ok = ok && part(a, "R1")->get("ohms") == 5100.0;
        a.onWheel(at.x, at.y, -2.0, MK_SHIFT), frame(a);
        ok = ok && part(a, "R1")->get("ohms") == 4300.0;
        for (int i = 0; i < 12; ++i) {  // (a touchpad: a twelfth of a notch in each message)
            a.onWheel(at.x, at.y, 1.0 / 12.0, MK_SHIFT), frame(a);
            ok = ok && part(a, "R1")->get("ohms") == (i < 11 ? 4300.0 : 4700.0);
        }
        check(ok && l.hintText(l.under_) == L"Shift + wheel: Resistance", "the wheel over a part zooms; with Shift, as the label there says, a notch is one sold value on");
        Point        scope{};
        const double window = l.live_.window();
        l.setTrace(id, 1), frame(a);
        ok = widget(a, Lab::wScope, 10, 0, scope);
        a.onMouseMove(scope.x, scope.y);
        for (int i = 0; i < 12; ++i) a.onWheel(scope.x, scope.y, 1.0 / 12.0, 0), frame(a);
        ok = ok && std::fabs(l.live_.window() / Lab::round125(window, -1) - 1.0) < 1e-9;
        a.onWheel(scope.x, scope.y, -1.0, 0), frame(a);
        check(ok && std::fabs(l.live_.window() / window - 1.0) < 1e-9, "a notch over the scope is one step of its time, also in the small parts that a touchpad sends");

        // Whatever is moved, turned or mirrored: the wires follow, and everything stays connected as it was.
        bad.clear();
        int          moves = 0, met = 0;
        std::mt19937 rng(7);
        for (const ckt::Example& e : ckt::examples()) {
            openExample(a, e.key);
            const std::vector<int> before = joined(l.sheet_);
            for (int k = 0; k < 6; ++k) {
                l.picked_.clear();
                for (const ckt::Part& p : l.sheet_.parts)
                    if (k == 0 || rng() % 3 == 0) l.picked_.insert(p.id);
                for (const ckt::Wire& w : l.sheet_.wires)
                    if (k == 0 || rng() % 3 == 0) l.picked_.insert(w.id);
                if (k == 0) l.turnPicked(1), l.nudge(3, -2), l.mirrorPicked();
                else l.nudge(k % 2 ? 60 : -45, 50 + 7 * k);
                ++moves;
                if (joined(l.sheet_) == before) continue;
                ++met;
                if (a.notice_.find(L" are connected now") == std::wstring::npos) bad += fmt(" %s, move %d;", e.key, k);
                break;
            }
        }
        check(bad.empty(), fmt("%d groups moved, turned and mirrored: the connections stay, or a message says what is connected now (%d)", moves, met).c_str(), bad.c_str());

        // A stretch of a wire is drawn aside: that wire, and no other; the connections stay.
        bad.clear();
        int drawn = 0;
        for (const char* key : {"divider", "relay", "amplifier", "opamp"}) {
            openExample(a, key);
            const std::vector<int> before = joined(l.sheet_);
            const std::string      was    = text(a);
            for (size_t w = 0; w < l.sheet_.wires.size(); ++w) {
                const ckt::Wire wire = l.sheet_.wires[w];
                for (size_t s = 0; s + 1 < wire.pts.size(); ++s) {
                    const ckt::Spot p = wire.pts[s], q = wire.pts[s + 1];
                    const Point     mid = l.toWindow(0.5f * static_cast<float>(p.x + q.x), 0.5f * static_cast<float>(p.y + q.y));
                    const Lab::Under u = l.under(mid.x, mid.y);
                    if (std::abs(p.x - q.x) + std::abs(p.y - q.y) < 4 || u.what != Lab::Under::Wire || u.id != wire.id || !Lab::inside(l.area_, mid.x, mid.y) || l.hotAt(mid.x, mid.y)) continue;
                    const float to = l.zoom_ * Lab::kStep * 1.0f;
                    pull(a, mid, p.x == q.x ? Point{mid.x + to, mid.y} : Point{mid.x, mid.y + to});
                    ++drawn;
                    const int now = l.sheet_.wire(wire.id);
                    if (joined(l.sheet_) != before) bad += fmt(" %s: wire %zu, stretch %zu changes the connections;", key, w, s);
                    if (now >= 0 && l.sheet_.wires[static_cast<size_t>(now)].pts == wire.pts) bad += fmt(" %s: wire %zu, stretch %zu does not move;", key, w, s);
                    while (text(a) != was && !l.undo_.empty()) l.undoRedo(false);
                    frame(a);
                }
            }
        }
        check(bad.empty() && drawn > 25, fmt("%d stretches of wires drawn aside: each moves, and the connections stay", drawn).c_str(), bad.c_str());

        // The same once more: beside the first, connected like it, and with nothing between the two.
        bad.clear();
        for (const ckt::Example& e : ckt::examples()) {
            openExample(a, e.key);
            const std::vector<int> before = joined(l.sheet_);
            const size_t           n      = l.sheet_.parts.size();
            for (const ckt::Part& p : l.sheet_.parts) l.picked_.insert(p.id);
            for (const ckt::Wire& w : l.sheet_.wires) l.picked_.insert(w.id);
            l.twin(), frame(a);
            const bool named = std::any_of(l.sheet_.parts.begin(), l.sheet_.parts.end(), [](const ckt::Part& p) { return p.is == ckt::Is::Label; });  // (labels join what has the same name)
            if (l.sheet_.parts.size() != 2 * n || (!named && (joined(l.sheet_, 0, n) != before || joined(l.sheet_, n) != before))) bad += std::string(" ") + e.key;
        }
        check(bad.empty(), "a circuit doubled: the second is connected like the first, which keeps its connections", bad.c_str());

        // A button on the sheet conducts while the mouse holds it.
        openExample(a, "relay");
        {
            const ckt::Part* s1 = part(a, "S1");
            const int        s  = s1->id;
            const Point      on = l.toWindow(static_cast<float>(s1->at.x), static_cast<float>(s1->at.y));
            press(a, on);
            for (int i = 0; i < 60; ++i) frame(a, 1.0 / 60.0);
            const double lamp = l.live_.through(l.livePart(part(a, "LA1")->id)), closed = l.live_.through(l.livePart(s));
            letGo(a);
            for (int i = 0; i < 60; ++i) frame(a, 1.0 / 60.0);
            check(closed > 1e-3 && std::fabs(lamp) > 0.2 && std::fabs(l.live_.through(l.livePart(s))) < 1e-6 && std::fabs(l.live_.through(l.livePart(part(a, "LA1")->id))) < 1e-6,
                  fmt("a button conducts while the mouse holds it: %.1f mA switch the relay, and that %.2f A for the lamp", 1e3 * closed, std::fabs(lamp)).c_str());
        }

        // A program is written, has a mistake, is mended and runs.
        openExample(a, "pi");
        {
            const int  pi    = part(a, "PI1")->id;
            const auto write = [&](const wchar_t* code) {
                clickOn(a, {l.codeAt_.left + 60.0f, l.codeAt_.top + 10.0f});
                l.code_.all(), strike(a, VK_DELETE);
                for (const wchar_t* c = code; *c; ++c)
                    if (*c == L'\n') strike(a, VK_RETURN), l.typed(L'\r');  // (Windows sends both)
                    else l.typed(*c);
                frame(a);
                return clickWidget(a, Lab::wCode, 1, 0);
            };
            l.picked_ = {pi}, l.boardTab_ = 0, frame(a), frame(a);
            ok = write(L"for i in range(3):\nprint(i * 7");
            for (int i = 0; i < 6; ++i) frame(a, 1.0 / 60.0);
            const ckt::Computer* c = l.live_.computer(l.livePart(pi));
            const bool mistake = c && !c->translated() && c->mistake().line == 2;
            std::string said = c ? fmt("%d, line %d; ", c->translated(), c->mistake().line) : "none; ";
            ok = write(L"for i in range(3):\nprint(i * 7)") && ok;
            for (int i = 0; i < 30; ++i) frame(a, 1.0 / 60.0);
            c = l.live_.computer(l.livePart(pi));
            const bool runs = c && c->program().printed().compare(0, 7, "0\n7\n14\n") == 0 && part(a, "PI1")->text == "for i in range(3):\n    print(i * 7)";
            if (ok && mistake && runs) said.clear();
            else said += part(a, "PI1")->text + (c ? c->program().printed() : "");
            check(ok && mistake && runs, "a program is typed (the editor indents it), its mistake is found, and mended it runs", said.c_str());
        }

        // Files: what was drawn comes back from them; what is no circuit changes nothing.
        openExample(a, "wien");
        {
            const std::string was = text(a);
            const auto write = [&](const wchar_t* name, const std::string& bytes) {
                const HANDLE f    = CreateFileW((home + name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                DWORD        done = 0;
                if (f != INVALID_HANDLE_VALUE) WriteFile(f, bytes.data(), static_cast<DWORD>(bytes.size()), &done, nullptr), CloseHandle(f);
            };
            write(L"\\one.circuit", was), write(L"\\bad.circuit", "circuit 1\nresistor R1 what ever\n\xFF\xFE");
            openExample(a, "led");
            const std::string led_ = text(a);
            const bool refused = !l.openFile(home + L"\\bad.circuit") && text(a) == led_ && !l.openFile(home + L"\\none.circuit") && text(a) == led_;
            const bool opened  = l.openFile(home + L"\\one.circuit") && text(a) == was;
            check(refused && opened, "a circuit is opened from its file; a damaged file and one that is not there change nothing");
        }

        // Its settings and its last circuit are there the next time; the pendulum has waited.
        l.showVolts_ = false, l.american_ = true, l.scopeShare_ = 0.41f, l.shelfGroup_ = 3;
        const std::string  was   = text(a);
        const std::wstring lines = a.settingsText(nullptr);
        a.openLab(false);
        check(!a.labOpen_ && sameState(a.sim_.state(), pendulum), "the pendulum has waited, exactly as it was");
        {
            App b;
            b.applySettings(lines, SW_SHOWNORMAL, false);
            theme::apply(false);
            check(drawable(b, 1280, 720), "a second program");
            b.openLab(true);
            const Lab& m = *b.lab_;
            check(frame(b) && text(b) == was && !m.showVolts_ && m.american_ && std::fabs(m.scopeShare_ - 0.41f) < 1e-3f && m.shelfGroup_ == 3, "the next time the last circuit is there, and the view as it was set");
        }
        a.openLab(true);
        l.showVolts_ = true, l.american_ = false, l.scopeShare_ = 0.30f;

        // The scope: a pane for each unit, or stacked: one for each trace, in the order of their list. The switch is saved.
        bad.clear();
        for (int traces : {2, 3, 8}) {
            ckt::Sheet s = ckt::exampleNamed("counter")->make();
            for (ckt::Part& p : s.parts)
                if (p.is == ckt::Is::Resistor && traces == 8) p.trace = ckt::kTraceVolts;
                else if (p.is == ckt::Is::Led && traces == 8 && p.name != "D3") p.trace = ckt::kTraceVolts;
                else if (p.is == ckt::Is::Probe && p.name == "Q3" && traces == 2) p.trace = 0;
            l.load(std::move(s), L"traces");
            for (int i = 0; i < 40; ++i) frame(a, 1.0 / 60.0);
            std::vector<float> tops;
            auto count = [&] {
                tops.clear();
                for (const Lab::Hot& h : l.hots_)
                    if (h.id.what == Lab::wScope && h.id.a == 11) tops.push_back(h.at.top);
                return static_cast<int>(tops.size());
            };
            const int apart = count();
            if (apart != traces || !std::is_sorted(tops.begin(), tops.end())) bad += fmt(" %d traces in %d panes;", traces, apart);
            if (!clickWidget(a, Lab::wScope, 8, 0) || !frame(a) || count() != 1 || l.sheet_.option("apart", 9.0) != 0.0) bad += fmt(" %d traces are not brought together;", traces);
            if (!clickWidget(a, Lab::wScope, 8, 0) || !frame(a) || count() != traces || l.sheet_.option("apart", 9.0) != 1.0) bad += fmt(" %d traces are not stacked again;", traces);
        }
        check(bad.empty(), "the scope stacks its traces, each in a pane of its own, or brings those of a unit together", bad.c_str());

        // In every window: the panels lie side by side and leave room for the sheet.
        bad.clear();
        for (const auto& [w, h] : std::vector<std::pair<int, int>>{{960, 600}, {1100, 700}, {1280, 720}, {1440, 900}, {1920, 1080}, {3840, 2160}}) {
            surface(a, w, h);
            openExample(a, "motor");
            for (bool board : {false, true}) {
                l.picked_.clear();
                if (board) l.picked_ = {part(a, "UNO1")->id};
                frame(a), frame(a);
                const D2D1_RECT_F s = l.area_, all[] = {l.bar_, l.shelf_, l.side_, l.scope_, l.area_};
                bool side = s.right - s.left > 0.25f * static_cast<float>(w) && s.bottom - s.top > 0.35f * static_cast<float>(h);
                for (const D2D1_RECT_F& p : all) {
                    side = side && p.left >= 0.0f && p.top >= 0.0f && p.right <= static_cast<float>(w) && p.bottom <= static_cast<float>(h);
                    for (const D2D1_RECT_F& q : all)
                        if (&p != &q && std::min(p.right, q.right) - std::max(p.left, q.left) > 1e-3f && std::min(p.bottom, q.bottom) - std::max(p.top, q.top) > 1e-3f) side = false;
                }
                if (!side) bad += fmt(" %d x %d;", w, h);
            }
        }
        check(bad.empty(), "from 960 x 600 to 3840 x 2160 the panels lie side by side and leave room for the sheet", bad.c_str());

        // The words: of every part, with all its values shown, in a usual and in a narrow window.
        bad.clear();
        int kinds = 0;
        l.folded_[0] = false;
        for (int w : {1440, 1180, 960}) {
            surface(a, w, 2400);  // (so high that nothing is scrolled away)
            for (int k = 0; k < ckt::kKinds; ++k) {
                const ckt::Kind& kind = ckt::kindOf(static_cast<ckt::Is>(k));
                ckt::Sheet       s;
                s.parts.push_back(ckt::makePart(kind.is));
                s.parts.back().id = 1, s.parts.back().name = "X1";
                l.load(std::move(s), L"a part");
                l.picked_ = {1};
                for (int tab = 0; tab < (ckt::isBoard(kind.is) ? 6 : 1); ++tab) {
                    if (tab == 5 && !ckt::hasRadio(kind.is)) continue;
                    l.boardTab_ = tab;
                    frame(a), frame(a, 1.0 / 60.0), frame(a);
                    const std::string u = untidy(a, a.overlayLayer_, l.side_);
                    if (!u.empty()) bad += fmt("\n    %d wide, ", w) + kind.name + ":" + u;
                }
                ++kinds;
            }
            for (int g = 0; g < static_cast<int>(ckt::kGroups); ++g) {
                l.shelfGroup_ = g, frame(a);
                const std::string u = untidy(a, a.energyLayer_, l.shelf_);
                if (!u.empty()) bad += fmt("\n    %d wide, shelf:", w) + u;
            }
            const std::string u = untidy(a, a.panelLayer_, l.bar_);
            if (!u.empty()) bad += fmt("\n    %d wide, bar:", w) + u;
        }
        l.folded_[0] = true, l.boardTab_ = 0;
        check(bad.empty(), fmt("%d parts, all their values shown: no words are cut, run out or lie over others", kinds).c_str(), bad.c_str());
    }

    static void map() {
        std::printf("Map of chaos\n");
        ID3D11Device*        dev = nullptr;
        ID3D11DeviceContext* ctx = nullptr;
        const D3D_FEATURE_LEVEL want = D3D_FEATURE_LEVEL_11_0;
        const char*            kind  = "";
        for (const D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
            if (SUCCEEDED(D3D11CreateDevice(nullptr, type, nullptr, 0, &want, 1, D3D11_SDK_VERSION, &dev, nullptr, &ctx))) {
                kind = type == D3D_DRIVER_TYPE_HARDWARE ? "the GPU" : "WARP, the software device";
                break;
            }
        }
        check(dev != nullptr, fmt("a Direct3D 11 device (%s)", dev ? kind : "none").c_str());
        if (!dev) return;
        for (int preset : {0, 1}) {  // without losses, and with friction and air drag
            App a;
            a.d3d_        = dev;
            a.d3dContext_ = ctx;
            dev->AddRef();
            ctx->AddRef();
            a.loadPreset(preset);
            for (int i = 0; i < 20000 && !a.mapDone_ && !a.mapFailed_; ++i) a.mapUpdate(0.016);
            check(a.mapDone_, fmt("%ls: the map is computed to %.0f s", kPresets[preset].name, App::kMapSeconds).c_str());
            if (!a.mapDone_) continue;
            // A CPU reference in double precision, by the simulator's own model, at the map's step: up to
            // 5 s they agree; beyond, chaos makes any two integrations part.
            int agree = 0, samples = 0, cantOk = 0, cants = 0;
            for (int k = 0; k < 400; ++k) {
                const int px = (k * 37 + 11) % App::kMapSize, py = (k * 91 + 5) % App::kMapSize;
                const double th1 = ((px + 0.5) / App::kMapSize * 2.0 - 1.0) * kPi, th2 = (1.0 - (py + 0.5) / App::kMapSize * 2.0) * kPi;
                const size_t i = static_cast<size_t>(py) * App::kMapSize + px;
                const float  g = a.mapFlip_[i];
                if (a.mapCant_[i]) {
                    ++cants;
                    if (g == 0.0f) ++cantOk;
                    continue;
                }
                dp::Simulation ref = a.sim_;
                ref.setDrive(dp::Drive{});
                ref.setIntegrator(dp::Integrator::RK4);
                ref.setTimeStep(a.mapH_);
                dp::State s0;
                s0.th1 = th1;
                s0.th2 = th2;
                ref.reset(s0);
                double c = 0.0;
                while (ref.time() < 5.0 && ref.step()) {
                    if (std::fabs(ref.state().th1) > kPi) { c = ref.time(); break; }
                    if (std::fabs(ref.state().th2) > kPi) { c = -ref.time(); break; }
                }
                ++samples;
                if (c != 0.0) {  // flipped within 5 s: the GPU must say the same arm, at the same step
                    if ((g > 0.0f) == (c > 0.0) && std::fabs(std::fabs(g) - std::fabs(c)) <= 1.01 * a.mapH_) ++agree;
                } else if (g == 0.0f || std::fabs(g) > 4.9f) {  // not within 5 s: nor on the GPU
                    ++agree;
                }
            }
            check(agree == samples, fmt("%ls: the GPU agrees with the CPU for %d of %d points within 5 s", kPresets[preset].name, agree, samples).c_str());
            check(cantOk == cants, fmt("%ls: no flip where there is too little energy (%d points)", kPresets[preset].name, cants).c_str());
        }
        ctx->Release();
        dev->Release();
    }
};
}  // namespace dpapp

int main(int argc, char** argv) {
    using dpapp::AppChecks;
    std::setvbuf(stdout, nullptr, _IONBF, 0);  // (a run that is stopped shows how far it got)
    SetProcessDPIAware();
    const struct {
        const char* name;
        void (*run)();
    } parts[] = {
        {"set-ups", &AppChecks::setupText}, {"csv", &AppChecks::csv},           {"rewind", &AppChecks::rewind},
        {"undo", &AppChecks::undo},         {"poincare", &AppChecks::poincare}, {"settings", &AppChecks::settings},
        {"themes", &AppChecks::themes},     {"drop", &AppChecks::ballDrop},     {"bench", &AppChecks::hardwareBench},
        {"lab", &AppChecks::circuitLab},    {"programs", &AppChecks::labSoftware}, {"cameras", &AppChecks::labSights},
        {"wifi", &AppChecks::labWireless},  {"hands", &AppChecks::labByHand},      {"letters", &AppChecks::labSixteenPins},
        {"cards", &AppChecks::labFiles},    {"remote", &AppChecks::labRemotes},
        {"map", &AppChecks::map},
    };
    for (const auto& part : parts)
        if (argc < 2 || std::any_of(argv + 1, argv + argc, [&](const char* name) { return std::strcmp(name, part.name) == 0; })) part.run();
    std::printf("==========\n");
    if (gFailed == 0 && gChecks > 0) std::printf("All %d checks passed.\n", gChecks);
    else std::printf("%d of %d checks FAILED.\n", gFailed, gChecks);
    return gFailed == 0 && gChecks > 0 ? 0 : 1;
}
