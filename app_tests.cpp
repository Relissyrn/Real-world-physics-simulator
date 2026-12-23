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
//    map of chaos         the GPU's single-precision map against a CPU reference
//                         (Direct3D 11, the WARP software device if there is no GPU)
//
//  Build:  build.bat, or
//          g++ -std=c++17 -O2 app_tests.cpp app/*.cpp -o app_tests.exe -ld2d1 -ldwrite
//              -ld3d11 -ldxgi -lshell32 -lole32 -lcomdlg32 -lwindowscodecs
//          (32-bit g++: add -msse2 -mfpmath=sse)
//     or:  cl /std:c++17 /O2 /EHsc /utf-8 app_tests.cpp app\*.cpp
//  Exit code 0 when every check passes. Names of parts (set-ups, csv, rewind, undo, poincare, settings, themes, drop,
//  bench, map) on the command line run only those.
// ===========================================================================
#include "app/app.hpp"  // the simulator's parts (app/*.cpp), built with this file instead of pendulum_sim.cpp

#include <cstdio>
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
    SetProcessDPIAware();
    const struct {
        const char* name;
        void (*run)();
    } parts[] = {
        {"set-ups", &AppChecks::setupText}, {"csv", &AppChecks::csv},           {"rewind", &AppChecks::rewind},
        {"undo", &AppChecks::undo},         {"poincare", &AppChecks::poincare}, {"settings", &AppChecks::settings},
        {"themes", &AppChecks::themes},     {"drop", &AppChecks::ballDrop},     {"bench", &AppChecks::hardwareBench},
        {"map", &AppChecks::map},
    };
    for (const auto& part : parts)
        if (argc < 2 || std::any_of(argv + 1, argv + argc, [&](const char* name) { return std::strcmp(name, part.name) == 0; })) part.run();
    std::printf("==========\n");
    if (gFailed == 0 && gChecks > 0) std::printf("All %d checks passed.\n", gChecks);
    else std::printf("%d of %d checks FAILED.\n", gFailed, gChecks);
    return gFailed == 0 && gChecks > 0 ? 0 : 1;
}
