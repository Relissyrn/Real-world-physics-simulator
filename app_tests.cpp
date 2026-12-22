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
//    map of chaos         the GPU's single-precision map against a CPU reference
//                         (Direct3D 11, the WARP software device if there is no GPU)
//
//  Build:  build.bat, or
//          g++ -std=c++17 -O2 app_tests.cpp app/*.cpp -o app_tests.exe -ld2d1 -ldwrite
//              -ld3d11 -ldxgi -lshell32 -lole32 -lcomdlg32 -lwindowscodecs
//          (32-bit g++: add -msse2 -mfpmath=sse)
//     or:  cl /std:c++17 /O2 /EHsc /utf-8 app_tests.cpp app\*.cpp
//  Exit code 0 when every check passes.
// ===========================================================================
#include "app/app.hpp"  // the simulator's parts (app/*.cpp), built with this file instead of pendulum_sim.cpp

#include <cstdio>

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

int main() {
    using dpapp::AppChecks;
    SetProcessDPIAware();
    AppChecks::setupText();
    AppChecks::csv();
    AppChecks::rewind();
    AppChecks::undo();
    AppChecks::poincare();
    AppChecks::settings();
    AppChecks::themes();
    AppChecks::ballDrop();
    AppChecks::map();
    std::printf("==========\n");
    if (gFailed == 0) std::printf("All %d checks passed.\n", gChecks);
    else std::printf("%d of %d checks FAILED.\n", gFailed, gChecks);
    return gFailed == 0 ? 0 : 1;
}
