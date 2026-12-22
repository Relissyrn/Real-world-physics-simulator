// ===========================================================================
//  app_tests.cpp - checks of the simulator program itself (pendulum_sim.cpp),
//  without its window: what physics_tests.cpp and rl_tests.cpp do not cover.
//
//    set-ups as text      saving and opening give back the very same run
//    CSV export           its rows, their spacing, physics they must obey, rewind
//    rewind               a replay goes through the snapshots exactly
//    undo                 sliders as one step, presets with the whole run
//    Poincare section     one point for a periodic motion, a spray for chaos
//    settings             kept and read back (also with LF line ends, or damaged)
//    themes               text and curves contrast enough with their background
//    map of chaos         the GPU's single-precision map against a CPU reference
//                         (Direct3D 11, the WARP software device if there is no GPU)
//
//  Build:  g++ -std=c++17 -O2 app_tests.cpp -o app_tests.exe -ld2d1 -ldwrite
//              -ld3d11 -ldxgi -lshell32 -lole32 -lcomdlg32 -lwindowscodecs
//          (32-bit g++: add -msse2 -mfpmath=sse; or build.bat, which does it)
//     or:  cl /std:c++17 /O2 /EHsc /utf-8 app_tests.cpp
//  Exit code 0 when every check passes.
// ===========================================================================
#define DP_NO_WINMAIN    // pendulum_sim.cpp without its WinMain
#define DP_REPLAY_CHECK  // and counting whether replays reach every snapshot exactly
#include "pendulum_sim.cpp"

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

namespace {
// Friend of App (pendulum_sim.cpp): the checks see its insides.
struct AppChecks {
    static void windowOnly() {  // (the window's entry points, unused here)
        (void)&App::init;
        (void)&App::idle;
    }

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
            };
            for (const Pair& p : pairs) {
                const double c = contrast(p.fg, p.bg);
                check(c >= p.least, fmt("%s: %s (%.1f : 1, at least %.1f)", n, p.what, c, p.least).c_str());
            }
        }
        theme::apply(false);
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
}  // namespace

int main() {
    SetProcessDPIAware();
    AppChecks::windowOnly();
    AppChecks::setupText();
    AppChecks::csv();
    AppChecks::rewind();
    AppChecks::undo();
    AppChecks::poincare();
    AppChecks::settings();
    AppChecks::themes();
    AppChecks::map();
    std::printf("==========\n");
    if (gFailed == 0) std::printf("All %d checks passed.\n", gChecks);
    else std::printf("%d of %d checks FAILED.\n", gFailed, gChecks);
    return gFailed == 0 ? 0 : 1;
}
