// app/common.hpp - what every part of the simulator shares: the headers, small utilities, the
// history's data, the theme, the presets and sliders, retained drawing's data and the rig's shapes.
#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d2d1_1.h>
#include <d2d1_2.h>  // geometry realizations: kept tessellations (Windows 8.1 and later)
#include <d2d1_2helper.h>
#include <d2d1helper.h>
#include <dwrite.h>
#include <commdlg.h>   // the set-up file dialogs
#include <objidl.h>
#include <shlobj.h>    // the Pictures and Documents folders
#include <wincodec.h>  // PNG pictures

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstring>
#include <cwchar>
#ifdef DP_PROFILE
#include <cstdio>
#include <map>
#include <tlhelp32.h>
#endif
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "../ball_drop.hpp"
#include "../hw/review.hpp"
#include "../pendulum_physics.hpp"
#include "../rl/checkpoint.hpp"
#include "../viewport3d.hpp"

#ifdef _MSC_VER
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "advapi32.lib")
#endif

// Non-ASCII text is written as escapes so the source compiles the same with any compiler or code page.
#define U_THETA  L"\u03B8"
#define U_OHM    L"\u03A9"
#define U_MICRO  L"\u00B5"
#define U_OMEGA  L"\u03C9"
#define U_RHO    L"\u03C1"
#define U_TAU    L"\u03C4"
#define U_LE     L"\u2264"
#define U_SUB1   L"\u2081"
#define U_SUB2   L"\u2082"
#define U_DEG    L"\u00B0"
#define U_SQ     L"\u00B2"
#define U_CUBE   L"\u00B3"
#define U_HALF   L"\u00BD"
#define U_TIMES  L"\u00D7"
#define U_DOT    L"\u00B7"
#define U_MINUS  L"\u2212"
#define U_ENDASH L"\u2013"
#define U_EMDASH L"\u2014"
#define U_RIGHT  L"\u2192"
#define U_LEFT   L"\u2190"
#define U_ELLIPSIS L"\u2026"

namespace dpapp {


using dp::kPi;

// ---- Small utilities ------------------------------------------------------------------
template <class T>
inline void safeRelease(T*& p) {
    if (p) {
        p->Release();
        p = nullptr;
    }
}

inline D2D1_COLOR_F hex(uint32_t rgb, float alpha = 1.0f) {
    return D2D1::ColorF(static_cast<float>((rgb >> 16) & 0xFF) / 255.0f,
                        static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
                        static_cast<float>(rgb & 0xFF) / 255.0f, alpha);
}

inline D2D1_COLOR_F mix(const D2D1_COLOR_F& a, const D2D1_COLOR_F& b, float t) {
    return D2D1::ColorF(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t);
}

inline std::string toUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
    return s;
}

inline std::wstring fromUtf8(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

inline std::wstring wfmt(const wchar_t* fmt, ...) {
    wchar_t buf[256];
    va_list args;
    va_start(args, fmt);
    std::vswprintf(buf, sizeof(buf) / sizeof(buf[0]), fmt, args);
    va_end(args);
    return buf;
}

inline std::wstring energyText(double joules) {
    const double a = std::fabs(joules);
    if (a < 0.01) return wfmt(L"%.2f mJ", joules * 1000.0);
    if (a < 10.0) return wfmt(L"%.3f J", joules);
    if (a < 1000.0) return wfmt(L"%.2f J", joules);
    return wfmt(L"%.0f J", joules);
}

// To three figures, for values that change as the run plays.
inline std::wstring energyShort(double joules) {
    const double a = std::fabs(joules);
    if (a < 0.01) return wfmt(L"%.1f mJ", joules * 1000.0);
    if (a < 10.0) return wfmt(L"%.2f J", joules);
    if (a < 100.0) return wfmt(L"%.1f J", joules);
    return wfmt(L"%.0f J", joules);
}

inline double wrapAngle(double a) { return std::remainder(a, dp::kTwoPi); }  // [-pi, pi]

// In degrees as the hardware bench writes an angle: from -175 to 185, so that an arm that sways about upright keeps its sign.
inline double writtenAngle(double radians) {
    const double d = std::remainder(radians * 180.0 / kPi, 360.0);
    return d < -175.0 ? d + 360.0 : d;
}

inline std::wstring angleText(double radians) { return wfmt(L"%+.1f" U_DEG, wrapAngle(radians) * 180.0 / kPi); }

// 1, 2, 2.5 or 5 times a power of ten, at least `rough`.
inline double niceStep(double rough) {
    if (!(rough > 0.0)) return 1.0;
    const double p = std::pow(10.0, std::floor(std::log10(rough)));
    const double m = rough / p;
    return (m <= 1.0 ? 1.0 : m <= 2.0 ? 2.0 : m <= 2.5 ? 2.5 : m <= 5.0 ? 5.0 : 10.0) * p;
}

// Fewest decimals that show multiples of `step` exactly.
inline int decimalsFor(double step) {
    for (int d = 0; d < 6; ++d) {
        const double scaled = step * std::pow(10.0, d);
        if (std::fabs(scaled - std::round(scaled)) < 1e-6 * scaled) return d;
    }
    return 6;
}

inline double nowSeconds() {
    static const double invFreq = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return 1.0 / static_cast<double>(f.QuadPart);
    }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) * invFreq;
}

template <class Fn>
inline Fn loadProc(const wchar_t* module, const char* name) {
    HMODULE h = GetModuleHandleW(module);
    if (!h) h = LoadLibraryW(module);
    if (!h) return nullptr;
    return reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(h, name)));
}

inline void enableDpiAwareness() {
    using SetContextFn = BOOL(WINAPI*)(HANDLE);
    if (auto setContext = loadProc<SetContextFn>(L"user32.dll", "SetProcessDpiAwarenessContext")) {
        // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
        if (setContext(reinterpret_cast<HANDLE>(static_cast<LONG_PTR>(-4)))) return;
    }
    SetProcessDPIAware();
}

inline float dpiForWindow(HWND hwnd) {
    using GetDpiFn = UINT(WINAPI*)(HWND);
    static const GetDpiFn getDpi = loadProc<GetDpiFn>(L"user32.dll", "GetDpiForWindow");
    if (getDpi && hwnd) {
        const UINT d = getDpi(hwnd);
        if (d) return static_cast<float>(d);
    }
    HDC dc = GetDC(nullptr);
    const int d = GetDeviceCaps(dc, LOGPIXELSX);
    ReleaseDC(nullptr, dc);
    return d > 0 ? static_cast<float>(d) : 96.0f;
}

inline void useDarkTitleBar(HWND hwnd, bool dark = true) {
    using SetAttributeFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    if (auto setAttribute = loadProc<SetAttributeFn>(L"dwmapi.dll", "DwmSetWindowAttribute")) {
        const BOOL on = dark ? TRUE : FALSE;  // DWMWA_USE_IMMERSIVE_DARK_MODE is 20 (19 on early Windows 10 builds)
        if (FAILED(setAttribute(hwnd, 20, &on, sizeof(on)))) setAttribute(hwnd, 19, &on, sizeof(on));
    }
}

// The folder of this program, with a trailing backslash.
inline std::wstring exeDirectory() {
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return L"";
    std::wstring dir(path, n);
    return dir.substr(0, dir.find_last_of(L"\\/") + 1);
}

inline FILE* openFile(const std::wstring& path, const wchar_t* mode) {
    FILE* f = nullptr;
    return _wfopen_s(&f, path.c_str(), mode) == 0 ? f : nullptr;
}

inline std::wstring fileNameOf(const std::wstring& path) { return path.substr(path.find_last_of(L"\\/") + 1); }

inline std::wstring widen(const std::string& s) { return std::wstring(s.begin(), s.end()); }  // ASCII messages

// Same physical pendulum (a reloaded policy may have been trained on another one).
inline bool samePendulum(const rl::EnvConfig& a, const rl::EnvConfig& b) {
    return a.length1 == b.length1 && a.length2 == b.length2 && a.ball1 == b.ball1 && a.ball2 == b.ball2 &&
           a.rod1 == b.rod1 && a.rod2 == b.rod2 && a.gravity == b.gravity && a.friction == b.friction &&
           a.air_density == b.air_density;
}

// Fixed-capacity circular buffer; index 0 is the oldest element.
template <class T>
class Ring {
public:
    explicit Ring(size_t capacity) : data_(capacity) {}
    void push(const T& v) {
        if (count_ < data_.size()) {
            data_[(head_ + count_) % data_.size()] = v;
            ++count_;
        } else {
            data_[head_] = v;
            head_ = (head_ + 1) % data_.size();
            ++dropped_;
        }
    }
    void clear() {
        head_ = count_ = 0;
        dropped_       = 0;
        ++generation_;
    }
    void keep(size_t n) {  // drops all but the oldest n
        if (n >= count_) return;
        count_ = n;
        ++generation_;
    }
    size_t   size() const { return count_; }
    bool     empty() const { return count_ == 0; }
    const T& operator[](size_t i) const { return data_[(head_ + i) % data_.size()]; }
    T&       back() { return data_[(head_ + count_ - 1) % data_.size()]; }
    const T& back() const { return data_[(head_ + count_ - 1) % data_.size()]; }
    // Element i's serial number, which stays with it while it is kept, and the generation, which
    // changes when elements other than the oldest are dropped (and serial numbers are given again).
    uint64_t serial(size_t i) const { return dropped_ + i; }
    unsigned generation() const { return generation_; }

private:
    std::vector<T> data_;
    size_t         head_ = 0, count_ = 0;
    uint64_t       dropped_    = 0;  // elements pushed out at the front since the last clear
    unsigned       generation_ = 0;
};

// How many elements of a ring kept in time order are at or before time t.
template <class T>
inline size_t countUpTo(const Ring<T>& r, double t) {
    size_t lo = 0, hi = r.size();
    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        if (r[mid].t <= t) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

struct TrailPoint   { double t; float x, y, th1, th2, v1, v2; };  // ball 2's position, the arms' angles (wrapped), the balls' speeds
struct EnergySample { double t; float kinetic, potential, mechanical, balance; };
struct PhasePoint   { double t; float a1, a2; };

// The whole state of a run at one moment, to rewind to: the simulation (with its parameters, time
// step, integrator and motor torques) and the agent's. The run goes on from it exactly as it did.
struct Snapshot {
    double         t    = 0.0;  // s, simulated
    uint64_t       step = 0;    // time steps since the run started
    dp::Simulation sim;
    double         action[rl::kMaxAct] = {};
    double         nextControl = 0.0, uprightSince = -1.0, lqrHold = 0.0;
    bool           agentOn = false, lqrOn = false;
    double         trailFrom = -1.0;  // where the trail starts (it restarts when an arm's length changes)
    std::shared_ptr<const hw::Bench> bench;     // on the hardware bench: what is on it, and the state of its parts
    std::shared_ptr<const hw::State> hardware;
};

// ---- Theme ------------------------------------------------------------------------------
namespace theme {
// The colours of the dark theme, or the light one (L): theme::apply sets them.
inline bool     light = false;
inline uint32_t kBgTop = 0x151B24, kBgBottom = 0x07090C, kPanel = 0x0D1117, kCard = 0x10151C, kLine = 0x232A34;
inline uint32_t kText = 0xE6EDF3, kMuted = 0x8B949E, kCaption = 0x6E7681, kFaint = 0x545D68, kAccent = 0x58A6FF;
inline uint32_t kArm1 = 0xF0883E, kArm2 = 0x3CCFD9;  // orange, cyan
inline uint32_t kGood = 0x3FB950, kWarn = 0xD29922, kBad = 0xF85149;
inline uint32_t kKinetic = 0x58A6FF, kPotential = 0xE3B341, kMechanical = 0xE6EDF3, kBalance = 0x3FB950, kPhase = 0xBC8CFF;
inline uint32_t kVelocity = 0x58A6FF, kWeight = 0xE3B341, kPull = 0xF778BA;  // the arrows (F): velocity, weight, the arms' pull
// Surfaces: cards and tooltips, chips over the 3D view, a value being typed, slider tracks and knobs, buttons.
inline uint32_t kInk = 0xFFFFFF;  // hover and grid lines: a little of it over a surface
inline uint32_t kSurface = 0x161B22, kChip = 0x1C1C1C, kField = 0x0D1117, kTrack = 0x30363D, kKnob = 0xE6EDF3;
inline uint32_t kBtnFill = 0x1A2029, kBtnHot = 0x262D37, kBtnDown = 0x30363D, kBtnEdge = 0x2D333B, kBtnEdgeHot = 0x3D4550,
                kBtnText = 0xC9D1D9;
inline uint32_t kPlotBg = 0x000000;
inline float    kPlotBgAlpha = 0.18f, kShadowAlpha = 0.35f;
// The 3D view, in the colours of Blender's viewport, and the text over it (with a shadow).
inline uint32_t kViewTop = 0x434343, kViewBottom = 0x2C2C2C;  // background, top to bottom
inline uint32_t kViewText = 0xE6E6E6, kViewText1 = 0xDCE1E6, kViewText2 = 0xC4CAD1, kViewShadow = 0x000000;
// The same in both.
// The trails' speed colours: the warm part of the "plasma" scale (perceptually even), slow to fast.
constexpr uint32_t kSpeedRamp[5] = {0x7E03A8, 0xB52F8C, 0xDE5F65, 0xF89540, 0xF0F921};
constexpr uint32_t kAxisX      = 0xFF3352;  // red
constexpr uint32_t kAxisY      = 0x8BDC00;  // green
constexpr uint32_t kAxisZ      = 0x2890FF;  // blue
constexpr uint32_t kSelect     = 0xFFAA33;  // outline of the arm being dragged (Blender's active object)

inline void apply(bool lightTheme) {
    light = lightTheme;
    if (!light) {
        kBgTop = 0x151B24; kBgBottom = 0x07090C; kPanel = 0x0D1117; kCard = 0x10151C; kLine = 0x232A34;
        kText = 0xE6EDF3; kMuted = 0x8B949E; kCaption = 0x6E7681; kFaint = 0x545D68; kAccent = 0x58A6FF;
        kArm1 = 0xF0883E; kArm2 = 0x3CCFD9; kGood = 0x3FB950; kWarn = 0xD29922; kBad = 0xF85149;
        kKinetic = 0x58A6FF; kPotential = 0xE3B341; kMechanical = 0xE6EDF3; kBalance = 0x3FB950; kPhase = 0xBC8CFF; kPull = 0xF778BA;
        kInk = 0xFFFFFF; kSurface = 0x161B22; kChip = 0x1C1C1C; kField = 0x0D1117; kTrack = 0x30363D; kKnob = 0xE6EDF3;
        kBtnFill = 0x1A2029; kBtnHot = 0x262D37; kBtnDown = 0x30363D; kBtnEdge = 0x2D333B; kBtnEdgeHot = 0x3D4550; kBtnText = 0xC9D1D9;
        kPlotBg = 0x000000; kPlotBgAlpha = 0.18f; kShadowAlpha = 0.35f;
        kViewTop = 0x434343; kViewBottom = 0x2C2C2C;
        kViewText = 0xE6E6E6; kViewText1 = 0xDCE1E6; kViewText2 = 0xC4CAD1; kViewShadow = 0x000000;
    } else {  // (GitHub's light colours; the lines and curves a shade darker, to stand out on white)
        kBgTop = 0xF6F8FA; kBgBottom = 0xE4E8ED; kPanel = 0xF6F8FA; kCard = 0xFFFFFF; kLine = 0xD0D7DE;
        kText = 0x1F2328; kMuted = 0x59636E; kCaption = 0x6E7781; kFaint = 0x8C959F; kAccent = 0x0969DA;
        kArm1 = 0xC4530A; kArm2 = 0x0B8A93; kGood = 0x1A7F37; kWarn = 0x9A6700; kBad = 0xCF222E;
        kKinetic = 0x0969DA; kPotential = 0xB07D00; kMechanical = 0x1F2328; kBalance = 0x1A7F37; kPhase = 0x8250DF; kPull = 0xBF3989;
        kInk = 0x000000; kSurface = 0xFFFFFF; kChip = 0xFFFFFF; kField = 0xFFFFFF; kTrack = 0xD0D7DE; kKnob = 0x57606A;
        kBtnFill = 0xF0F3F6; kBtnHot = 0xE6EAEF; kBtnDown = 0xD8DEE4; kBtnEdge = 0xD0D7DE; kBtnEdgeHot = 0xAFB8C1; kBtnText = 0x24292F;
        kPlotBg = 0x000000; kPlotBgAlpha = 0.035f; kShadowAlpha = 0.14f;
        kViewTop = 0xD2D5DA; kViewBottom = 0xAEB3BA;
        kViewText = 0x1E2329; kViewText1 = 0x1E2329; kViewText2 = 0x3A414A; kViewShadow = 0xFFFFFF;
    }
    kVelocity = kKinetic;
    kWeight   = kPotential;
}
}  // namespace theme


// The colour of the trails at speed fraction u (0..1), as sRGB 0..1.
inline void speedColor(float u, float rgb[3]) {
    u              = std::clamp(u, 0.0f, 1.0f) * 4.0f;
    const int   i  = std::min(static_cast<int>(u), 3);
    const float f  = u - static_cast<float>(i);
    for (int c = 0; c < 3; ++c) {
        const float a = static_cast<float>((theme::kSpeedRamp[i] >> (16 - 8 * c)) & 0xFF);
        const float b = static_cast<float>((theme::kSpeedRamp[i + 1] >> (16 - 8 * c)) & 0xFF);
        rgb[c]        = (a + (b - a) * f) / 255.0f;
    }
}

// The top of the trails' speed scale: the speed a ball reaches falling the pendulum's whole height
// (twice its reach), rounded up to 1, 2, 3, 4, 5, 6 or 8 times a power of ten.
inline double speedScale(double gravity, double reach) {
    const double v = 2.0 * std::sqrt(std::max(gravity * reach, 1e-9));
    const double e = std::pow(10.0, std::floor(std::log10(v)));
    for (double m : {1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 8.0, 10.0})
        if (m * e >= v * (1.0 - 1e-9)) return m * e;
    return 10.0 * e;
}

// ---- Presets ------------------------------------------------------------------------------
struct Preset {
    const wchar_t* name;
    const wchar_t* blurb;
    double L1, L2;      // m
    double ball1, ball2;  // kg, steel
    double rod1, rod2;  // kg, aluminium (0 = weightless)
    double gravity;     // m/s^2
    double friction;    // N m s/rad per bearing
    double air;         // kg/m^3
    double th1, th2;    // initial angles, degrees
    bool   normalMode;  // th2 follows th1 in the slow normal mode
};

const Preset kPresets[] = {
    {L"Prototype",
     L"The sim1.cpp set-up: 1 kg balls on 1 m weightless rods, no friction, no air, released from 90" U_DEG
     L"\u00A0/\u00A0" L"90" U_DEG,  // no-break spaces: the angles stay on one line
     1.0, 1.0, 1.0, 1.0, 0.0, 0.0, 9.81, 0.0, 0.0, 90.0, 90.0, false},
    {L"Lab rig",
     L"A tabletop double pendulum: aluminium arms, steel balls, ball bearings, still air at sea level",
     0.40, 0.35, 0.15, 0.10, 0.12, 0.10, 9.81, 0.0004, dp::kSeaLevelAirDensity, 120.0, 160.0, false},
    {L"Bars",
     L"Two solid aluminium bars: a compound double pendulum, as seen in science museums",
     0.60, 0.50, 0.01, 0.01, 1.00, 0.80, 9.81, 0.001, dp::kSeaLevelAirDensity, 135.0, 170.0, false},
    {L"Inverted",
     L"Balanced upside down and nudged by 0.1" U_DEG L": chaos amplifies the tiny difference",
     1.0, 1.0, 1.0, 1.0, 0.0, 0.0, 9.81, 0.0, 0.0, 179.9, 180.0, false},
    {L"Normal mode",
     L"A small swing in the slow normal mode: regular, predictable motion",
     1.0, 1.0, 1.0, 1.0, 0.0, 0.0, 9.81, 0.0, 0.0, 10.0, 0.0, true},
    {L"Whip",
     L"A heavy upper arm drives a light lower arm, which whips around",
     1.0, 0.6, 3.0, 0.1, 0.2, 0.02, 9.81, 0.0, dp::kSeaLevelAirDensity, 75.0, 0.0, false},
};
constexpr int kPresetCount = static_cast<int>(sizeof(kPresets) / sizeof(kPresets[0]));

// ---- Sliders ------------------------------------------------------------------------------
enum ParamId {
    kGravity, kLength1, kLength2, kBall1, kBall2, kRod1, kRod2, kFriction, kAir, kTimeScale, kTimeStep,
    kRunParams,  // how many the pendulum has; the ball drop's follow
    kDropHeight = kRunParams, kDropGravity, kDropAir, kDropPressure, kDropSpeed,
    kFixedParams,  // the sliders of kSliders; the hardware bench's follow: its program's, and those of the part picked
    kBench0     = kFixedParams,
    kBenchPart0 = kBench0 + hw::gFields,
    kParamCount = kBenchPart0 + hw::kMaxFields
};

enum class Mapping { Linear, Power, Log };

struct SliderSpec {
    const wchar_t* label;
    double         lo, hi;
    Mapping        mapping;
    double         power;      // Mapping::Power exponent: finer control near `lo`
    double         snapZero;   // values below this snap to exactly 0 (sliders starting at 0)
    double         reference;  // real-world reference value marked on the track (< lo: none)
};

const SliderSpec kSliders[kFixedParams] = {
    {L"Gravity",          0.5,  25.0,  Mapping::Linear, 1.0, 0.0,   9.81},   // m/s^2 (Earth)
    {L"Arm 1 length",     0.1,  2.0,   Mapping::Linear, 1.0, 0.0,   -1.0},   // m
    {L"Arm 2 length",     0.1,  2.0,   Mapping::Linear, 1.0, 0.0,   -1.0},   // m
    {L"Ball 1 mass",      0.01, 5.0,   Mapping::Power,  2.0, 0.0,   -1.0},   // kg
    {L"Ball 2 mass",      0.01, 5.0,   Mapping::Power,  2.0, 0.0,   -1.0},   // kg
    {L"Rod 1 mass",       0.0,  2.0,   Mapping::Power,  2.0, 0.004, -1.0},   // kg
    {L"Rod 2 mass",       0.0,  2.0,   Mapping::Power,  2.0, 0.004, -1.0},   // kg
    {L"Bearing friction", 0.0,  500.0, Mapping::Power,  3.0, 0.01,  -1.0},   // mN m s
    {L"Air density",      0.0,  3.0,   Mapping::Linear, 1.0, 0.01,  1.225},  // kg/m^3 (sea level)
    {L"Time scale",       0.05, 4.0,   Mapping::Log,    1.0, 0.0,   1.0},    // x real time
    {L"Time step",        0.05, 20.0,  Mapping::Log,    1.0, 0.0,   0.5},    // ms (default)
    {L"Drop height",      0.1,  3.0,   Mapping::Linear, 1.0, 0.0,   1.0},    // m, of the balls' lowest points
    {L"Gravity",          0.5,  25.0,  Mapping::Linear, 1.0, 0.0,   9.81},   // m/s^2 (Earth)
    {L"Air density",      0.0,  3.0,   Mapping::Linear, 1.0, 0.01,  1.225},  // kg/m^3 (sea level)
    {L"Basketball",       0.0,  13.0,  Mapping::Linear, 1.0, 0.0,   8.0},    // psi, over the air's
    {L"Time scale",       0.05, 4.0,   Mapping::Log,    1.0, 0.0,   1.0},    // x real time
};

// What each slider sets, for its tooltip: what it is, the real-world mark on its track, and the units
// a typed value may have (without one, the unit the value is shown in).
struct SliderInfo {
    const wchar_t* about;
    const wchar_t* mark;   // what the tick on the track is (null: none)
    const wchar_t* units;
};

const SliderInfo kSliderInfo[kFixedParams] = {
    {L"How fast things fall: 9.81 m/s" U_SQ L" on Earth, 1.62 on the Moon, 3.71 on Mars. Less gravity slows the swing, "
     L"by its square root.",
     L"Earth", L"m/s" U_SQ L", or type Earth, Moon, Mars, Venus or Jupiter"},
    {L"From the top bearing to the centre of ball 1. Longer arms swing more slowly.", nullptr, L"m, cm or mm"},
    {L"From the elbow bearing to the centre of ball 2.", nullptr, L"m, cm or mm"},
    {L"The steel ball at the end of arm 1. Its size follows its mass.", nullptr, L"kg or g"},
    {L"The steel ball at the end of arm 2. Its size follows its mass.", nullptr, L"kg or g"},
    {L"The aluminium rod of arm 1, its mass spread along it. 0 is the prototype's weightless rod.", nullptr, L"kg or g"},
    {L"The aluminium rod of arm 2, its mass spread along it. 0 is the prototype's weightless rod.", nullptr, L"kg or g"},
    {L"Friction in each bearing: the torque it takes per radian per second. Good ball bearings are below 1 mN" U_DOT L"m" U_DOT
     L"s.",
     nullptr, L"mN" U_DOT L"m" U_DOT L"s, or N" U_DOT L"m" U_DOT L"s"},
    {L"Air drag on the balls and rods. Air at sea level is 1.225 kg/m" U_CUBE L"; 0 is a vacuum.", L"sea level",
     L"kg/m" U_CUBE L" (or g/L), or type vacuum or sea level"},
    {L"How fast simulated time runs against real time. The physics is the same at any speed  (keys + and " U_MINUS L").",
     L"real time", U_TIMES L" or %"},
    {L"The integrator's step. Smaller steps are more accurate and cost more; RK4 needs no less than 0.5 ms.", L"default",
     L"ms or s"},
    {L"How high the balls are let go, from the asphalt to their lowest points.", L"as measured on real asphalt", L"m, cm or mm"},
    {L"How fast the balls fall: 9.81 m/s" U_SQ L" on Earth, 1.62 on the Moon, 3.71 on Mars.",
     L"Earth", L"m/s" U_SQ L", or type Earth, Moon, Mars, Venus or Jupiter"},
    {L"The air's drag slows the balls on their way: the light, large ones most. Air at sea level is 1.225 kg/m" U_CUBE
     L"; 0 is a vacuum.", L"sea level", L"kg/m" U_CUBE L" (or g/L), or type vacuum or sea level"},
    {L"The pressure in the basketball, over that of the air. It is what pushes back when the ball is squashed: pump the "
     L"ball up to give it a greater elastic force.", L"as in play", L"psi, bar or kPa"},
    {L"How fast simulated time runs against real time; the slow motion too  (keys + and " U_MINUS L").",
     L"real time", U_TIMES L" or %"},
};

inline double sliderToValue(const SliderSpec& s, double u) {
    u = std::clamp(u, 0.0, 1.0);
    switch (s.mapping) {
    case Mapping::Linear: return s.lo + (s.hi - s.lo) * u;
    case Mapping::Power:  return s.lo + (s.hi - s.lo) * std::pow(u, s.power);
    case Mapping::Log:    return s.lo * std::pow(s.hi / s.lo, u);
    }
    return s.lo;
}

inline double valueToSlider(const SliderSpec& s, double v) {
    v = std::clamp(v, s.lo, s.hi);
    switch (s.mapping) {
    case Mapping::Linear: return (v - s.lo) / (s.hi - s.lo);
    case Mapping::Power:  return std::pow((v - s.lo) / (s.hi - s.lo), 1.0 / s.power);
    case Mapping::Log:    return std::log(v / s.lo) / std::log(s.hi / s.lo);
    }
    return 0.0;
}

std::wstring valueText(int id, double v);
std::wstring typedStart(int id, double v, double& unit, std::wstring& unitText);  // (app/params.cpp)
bool         parseTyped(int id, const std::wstring& typed, double unit, double& v);
// The same for a number of a part or of the program on the hardware bench (app/bench.cpp).
std::wstring fieldText(const hw::Field& f, double v);
std::wstring fieldTyped(const hw::Field& f, double v, double& unit, std::wstring& unitText);
bool         parseField(const hw::Field& f, const std::wstring& typed, double unit, double& v);
const wchar_t* fieldUnits(const hw::Field& f);  // the units it can be typed in
double       fieldRound(const hw::Field& f, double v);

// Physical parameters as shown on the sliders (friction in mN m s).
inline double readParam(const dp::Params& p, int id) {
    switch (id) {
    case kGravity:  return p.gravity;
    case kLength1:  return p.arm[0].length;
    case kLength2:  return p.arm[1].length;
    case kBall1:    return p.arm[0].bobMass;
    case kBall2:    return p.arm[1].bobMass;
    case kRod1:     return p.arm[0].rodMass;
    case kRod2:     return p.arm[1].rodMass;
    case kFriction: return p.jointFriction * 1000.0;
    case kAir:      return p.airDensity;
    default:        return 0.0;
    }
}

constexpr int kDropBalls = 8;  // bounce::eightBalls: these of them are special
constexpr int kDropBasketball = 3, kDropSteel = 7;
constexpr int kBenchFindings  = 6;  // the most of the bench's review shown at once

enum ButtonId {
    kBtnPause,
    kBtnReset,
    kBtnStep,
    kBtnTrail,
    kBtnAgent,
    kBtnPreset0,
    kBtnIntegrator = kBtnPreset0 + kPresetCount,
    kBtnSaveSetup,  // the links on the presets' heading
    kBtnExportCsv,
    kBtnOpenSetup,
    kBtnPicture,
    kBtnGif,
    kBtnFoldMotion,  // the headings of the sections that fold: motion, energy, parameters
    kBtnFoldEnergy,
    kBtnFoldParams,
    kBtnTheme,  // the links on the panel's subtitle: light or dark, smaller or larger text
    kBtnTextSmaller,
    kBtnTextBigger,
    kBtnDrop,      // the ball drop, and back to the pendulum
    kBtnDropAll,   // its balls: all of them, or one up close
    kBtnDropBall0,
    kBtnDropSlow = kBtnDropBall0 + kDropBalls,
    kBtnLab,         // the circuit lab
    kBtnBench,       // the hardware bench, and back to the pendulum
    kBtnBenchMode0,  // what its program does (hw::Mode), and the program's switches
    kBtnBenchTune = kBtnBenchMode0 + hw::kModeCount,
    kBtnBenchModel,
    kBtnBenchSpare,
    kBtnBenchPrev,  // the part picked: the model before it and after it, a copy, off the bench, all its values, its joint
    kBtnBenchNext,
    kBtnBenchCopy,
    kBtnBenchRemove,
    kBtnBenchAll,
    kBtnBenchJoint0,
    kBtnBenchJoint1,
    kBtnBenchFix0,  // what the review offers to do
    kBtnBenchFinding0 = kBtnBenchFix0 + kBenchFindings,  // what it says: a click picks the part
    kButtonCount      = kBtnBenchFinding0 + kBenchFindings
};

enum FontId {
    kFontTitle,        // 20 semibold
    kFontHeading,      // 15 semibold
    kFontSection,      // 11 bold, section captions
    kFontBody,         // 13
    kFontBodyRight,    // 13, right-aligned
    kFontKey,          // 13 semibold
    kFontValue,        // 13 semibold, right-aligned
    kFontButton,       // 13 semibold, centred
    kFontSmall,        // 11.5
    kFontSmallRight,   // 11.5, right-aligned
    kFontSmallCenter,  // 11.5, centred
    kFontBadge,        // 11 bold, centred
    kFontHelp,         // 13.5, wrapping paragraph
    kFontCode,         // 13, every character as wide as the others: programs
    kFontPin,          // 9.5, the names of pins in the circuit lab
    kFontCount
};

constexpr double kGifSeconds   = 4.0;     // how long a GIF records (Shift+F12)
constexpr double kGifFps       = 30.0;
constexpr int    kGifMaxWidth  = 720;     // pixels: wider views are scaled down
constexpr UINT   kMsgGifSaved  = WM_APP + 7;  // from the thread writing a GIF: wParam ok, lParam a new std::wstring
constexpr float  kPanelWidth   = 388.0f;  // side panel width in DIPs (at scale 1)
constexpr float  kPad          = 18.0f;   // side panel padding
constexpr double kTrailSeconds = 3.5;     // simulated seconds of trail shown
constexpr double kTrailDt      = 1.0 / 200.0;
constexpr double kEnergyWindow = 20.0;    // simulated seconds shown in the energy chart
constexpr double kEnergyDt     = 1.0 / 30.0;
constexpr double kScopeWindow  = 10.0;    // simulated seconds shown in the hardware bench's scope
constexpr double kPhaseWindow  = 30.0;    // simulated seconds of configuration-space path
constexpr double kPhaseDt      = 1.0 / 40.0;
// Rewind: a snapshot of the run every kSnapDt of simulated time, the last minute of them (and room
// for the extra ones taken when the run is changed); the plots and the trail keep as much.
constexpr double kSnapDt       = 1.0 / 60.0;
constexpr size_t kSnapCount    = 3900;    // 66 s
constexpr size_t kTrailCount   = 14000;   // 70 s
constexpr size_t kEnergyCount  = 2200;    // 73 s
constexpr size_t kPhaseCount   = 2800;    // 70 s

inline unsigned long long gReplayChecks = 0, gReplayMisses = 0;  // snapshots a replay reached, and missed

#ifdef DP_PROFILE
// A profiling build (-DDP_PROFILE): the main thread's CPU time in each part of a frame, and the costly
// objects made, averaged over 600 frames and appended to dp_profile.txt in the temp folder. Direct2D
// is flushed after each part, so the work it defers lands in the part that queued it.
struct Profile {
    enum Part { kWait, kSim, kWorld, kOverlay, kEnergy, kPhase, kPanel, kEndDraw, kPresent, kCount };
    ULONG64  last = 0, cycles[kCount] = {};
    double   wall0 = -1.0, thread0 = 0.0, process0 = 0.0;
    unsigned frames = 0, texts = 0, layouts = 0, shapes = 0, geometries = 0, points = 0;
    unsigned layerBitmaps = 0, layerDirect = 0;  // retained layers drawn into their bitmaps, and drawn call by call
    ULONG64  layoutCycles = 0;                   // in making text layouts
    std::wstring newLayouts;                     // the texts laid out in the last frame

    static double seconds(const FILETIME& a, const FILETIME& b) {
        auto v = [](const FILETIME& f) { return static_cast<double>((static_cast<ULONG64>(f.dwHighDateTime) << 32) | f.dwLowDateTime); };
        return (v(a) + v(b)) * 1e-7;
    }
    static double threadCpu() {
        FILETIME c, e, k, u;
        GetThreadTimes(GetCurrentThread(), &c, &e, &k, &u);
        return seconds(k, u);
    }
    static double processCpu() {
        FILETIME c, e, k, u;
        GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u);
        return seconds(k, u);
    }
    void mark(Part p) {  // the CPU time since the last mark was spent in part p
        ULONG64 c = 0;
        QueryThreadCycleTime(GetCurrentThread(), &c);
        if (last) cycles[p] += c - last;
        last = c;
    }
    // The process's other threads: the CPU time each took since the last report, and the module of
    // the function it started in.
    std::map<DWORD, double> threadSeen;
    void threads(FILE* f, double perFrame) {
        typedef LONG(WINAPI * QueryThread)(HANDLE, int, PVOID, ULONG, PULONG);
        static const QueryThread query =
            reinterpret_cast<QueryThread>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationThread")));
        const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snap == INVALID_HANDLE_VALUE) return;
        THREADENTRY32 te{};
        te.dwSize = sizeof(te);
        for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
            if (te.th32OwnerProcessID != GetCurrentProcessId() || te.th32ThreadID == GetCurrentThreadId()) continue;
            const HANDLE h = OpenThread(THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
            if (!h) continue;
            FILETIME c, e, k, u;
            GetThreadTimes(h, &c, &e, &k, &u);
            const double cpu = seconds(k, u), before = threadSeen.count(te.th32ThreadID) ? threadSeen[te.th32ThreadID] : 0.0;
            threadSeen[te.th32ThreadID] = cpu;
            void* start = nullptr;
            if (query) query(h, 9 /* ThreadQuerySetWin32StartAddress */, &start, sizeof(start), nullptr);
            CloseHandle(h);
            wchar_t name[MAX_PATH] = L"?";
            HMODULE module = nullptr;
            if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                   static_cast<LPCWSTR>(start), &module))
                GetModuleFileNameW(module, name, MAX_PATH);
            const wchar_t* base = std::wcsrchr(name, L'\\');
            if ((cpu - before) * 1e3 / perFrame >= 0.01)
                std::fprintf(f, "  thread %5lu  %6.2f ms a frame  started in %ls\n", te.th32ThreadID, (cpu - before) * 1e3 / perFrame,
                             base ? base + 1 : name);
        }
        CloseHandle(snap);
    }
    void restart(double now) {
        for (ULONG64& c : cycles) c = 0;
        frames = texts = layouts = shapes = geometries = points = layerBitmaps = layerDirect = 0;
        layoutCycles = 0;
        wall0    = now;
        thread0  = threadCpu();
        process0 = processCpu();
    }
    void endFrame(double now) {
        if (wall0 < 0.0) return restart(now);
        if (++frames < 600) return newLayouts.clear();
        const double wall = now - wall0, thread = threadCpu() - thread0, process = processCpu() - process0;
        ULONG64 total = 0;
        for (ULONG64 c : cycles) total += c;
        const double us = total ? thread * 1e6 / static_cast<double>(total) / frames : 0.0;  // per cycle, per frame
        wchar_t path[MAX_PATH + 16] = L"";
        GetTempPathW(MAX_PATH, path);
        wcscat(path, L"dp_profile.txt");
        if (FILE* f = _wfopen(path, L"a")) {
            std::fprintf(f, "%u frames in %.2f s (%.1f fps): process %.1f%% of a core = %.2f ms a frame; main thread %.2f ms, "
                            "other threads %.2f ms\n",
                         frames, wall, frames / wall, 100.0 * process / wall, 1e3 * process / frames, 1e3 * thread / frames,
                         1e3 * (process - thread) / frames);
            static const char* const names[kCount] = {"between frames", "simulation", "3D view (D3D)", "3D overlay (D2D)",
                                                      "energy chart", "phase plot", "panel", "EndDraw", "Present"};
            for (int i = 0; i < kCount; ++i) std::fprintf(f, "  %-17s %6.0f us\n", names[i], static_cast<double>(cycles[i]) * us);
            std::fprintf(f, "  a frame: %.1f texts drawn, %.1f new text layouts, %.1f shapes, %.1f path geometries (%.0f points)\n",
                         texts / double(frames), layouts / double(frames), shapes / double(frames), geometries / double(frames),
                         points / double(frames));
            std::fprintf(f, "  text layouts took %.0f us a frame; retained layers: %u drawn into bitmaps, %u drawn call by call\n",
                         static_cast<double>(layoutCycles) * us, layerBitmaps, layerDirect);
            threads(f, frames);
            std::fprintf(f, "  laid out in the last frame: %ls\n", newLayouts.c_str());
            std::fclose(f);
        }
        restart(now);
    }
};
inline Profile gProfile;  // (one for the whole program)
#define PROFILE(statement) statement
#else
#define PROFILE(statement)
#endif

// The energy chart's plot, inside its card r.
inline D2D1_RECT_F energyPlot(const D2D1_RECT_F& r) {
    return D2D1::RectF(r.left + 52.0f, r.top + 36.0f, r.right - 14.0f, r.bottom - 24.0f);
}

// A shaped, measured piece of text. Shaping is the costly part of drawing text, so layouts
// are kept while they are in use and dropped a few frames after they stop being drawn.
struct TextEntry {
    IDWriteTextLayout*  layout = nullptr;
    DWRITE_TEXT_METRICS metrics{};
    unsigned            lastUsed = 0;
};

// Retained drawing. The side panel, the labels and controls over the 3D view and the charts' cards
// change seldom, but drawing them is most of a frame's work. So they are drawn as lists of calls to
// the drawing primitives, and what each list draws is kept in a bitmap: while the next frame's list
// is the same, the bitmap is shown instead, with only the readouts that change all the time (marked
// live) drawn over it. Comparing the lists catches any change, whatever made it. (Where colours drift
// all the time, a layer can have some slack in them, and hold its bitmap for a moment.)
struct DrawCall {
    enum Kind : uint8_t { kRect, kRectEdge, kRound, kRoundEdge, kLine, kDisc, kCircle, kPolyline, kPolygon, kText, kClip, kUnclip, kImage };
    Kind                       kind = kRect;
    uint8_t                    font = 0;
    D2D1_MATRIX_3X2_F          transform{};
    float                      v[6] = {};        // the corners and radius, the ends, or the centre and radius; the width
    D2D1_COLOR_F               color{}, edge{};  // (edge: a polygon's outline)
    ID2D1StrokeStyle*          style = nullptr;
    ID2D1Bitmap*               image = nullptr;  // (v[5]: which contents of it)
    std::wstring               text;
    std::vector<D2D1_POINT_2F> points;  // a polyline's or a polygon's
    D2D1_RECT_F                clip{};  // a live call: what it is clipped to (DIPs)
};

inline bool sameColour(const D2D1_COLOR_F& a, const D2D1_COLOR_F& b, float slack) {
    if (slack <= 0.0f) return std::memcmp(&a, &b, sizeof(a)) == 0;
    return std::fabs(a.r - b.r) <= slack && std::fabs(a.g - b.g) <= slack && std::fabs(a.b - b.b) <= slack && std::fabs(a.a - b.a) <= slack;
}

inline bool sameCall(const DrawCall& a, const DrawCall& b, float slack) {
    return a.kind == b.kind && a.font == b.font && a.style == b.style && a.image == b.image &&
           std::memcmp(&a.transform, &b.transform, sizeof(a.transform)) == 0 && std::memcmp(a.v, b.v, sizeof(a.v)) == 0 &&
           sameColour(a.color, b.color, slack) && sameColour(a.edge, b.edge, slack) &&
           a.text == b.text && a.points.size() == b.points.size() &&
           (a.points.empty() || std::memcmp(a.points.data(), b.points.data(), a.points.size() * sizeof(D2D1_POINT_2F)) == 0);
}

struct RetainedLayer {
    D2D1_RECT_F           area{};  // DIPs, on whole pixels; the layers' areas do not overlap
    std::vector<DrawCall> calls;   // the still calls: last frame's, and this frame's as far as recorded
    std::vector<DrawCall> live;    // this frame's live calls
    size_t                count = 0, liveCount = 0;
    float                 slack   = 0.0f;   // colours that differ by no more than this are the same
    double                hold    = 0.0;    // s: its bitmap is drawn again no sooner than so long after the last time
    double                drawnAt = 0.0;    // when that was
    bool                  stale   = false;  // its bitmap waits for that
    bool                  changed = false;  // this frame's still calls differ from last frame's
    int                   changes = 0;      // frames in a row with a change
    bool                  valid   = false;  // its area of the bitmap (App::retained_) shows its calls
};

// Stretches of a chart's curves, tessellated once: Direct2D 1.2 keeps the triangles on the GPU, and
// the energy chart moves them along as it scrolls. (Each one drawn costs about as much as
// tessellating a few dozen points, so they are not too short.)
struct CurveChunk {
    uint64_t number = 0, last = 0;        // its samples are number*N .. last*N + N by serial (N: kEnergyChunk, kPhaseChunk)
    double   t0 = 0.0, t1 = 0.0;          // the times of its first and last samples
    double   top = 0.0;                   // energy chart: the value at the top it was made for
    ID2D1GeometryRealization* curve[4] = {};  // energy chart: kinetic, potential, mechanical, balance; phase plot: [0]
};
constexpr uint64_t kEnergyChunk = 32;  // samples (about a second)
constexpr uint64_t kPhaseChunk  = 64;

// What a chart's kept stretches were made for: the samples (their ring's generation), the plot and the DPI.
struct ChunkKey {
    unsigned generation = ~0u;
    float    a = 0.0f, b = 0.0f, c = 0.0f, dpi = 0.0f;
    bool     operator==(const ChunkKey& o) const {
        return generation == o.generation && a == o.a && b == o.b && c == o.c && dpi == o.dpi;
    }
};

// How a ball of the ball drop looks, and what it is called.
struct BallLook {
    const wchar_t* name;        // under the ball, in the table and on the charts
    const wchar_t* title;       // in full
    const wchar_t* about;       // where its numbers come from
    uint32_t       color;       // sRGB; the steel ball is metal instead
    float          roughness;
    uint32_t       mark;        // a band painted round it, or a cap (see v3d::Material)
    float          markFrom, markTo;
    v3d::V3        markAxis;
};
extern const BallLook kBallLooks[kDropBalls];  // in the order of bounce::eightBalls (app/drop.cpp)

// ---- The rig in 3D ----------------------------------------------------------------------------
// The pendulum's world is in metres with Z up, as in Blender; the front view looks along +Y. The
// arms swing in planes parallel to X-Z, arm 2 in front of arm 1, so they can pass each other:
// arm 1 turns on an axle from a bearing block on a post behind it, and arm 2 turns on an axle
// that comes out of ball 1. Physics coordinates (x, y), with the pivot at the origin, become
// (x, plane, H + y). Every part is sized from the simulated pendulum.
struct Rig {
    float S = 1.0f;                  // reach: L1 + L2
    float u = 0.025f;                // size unit of the stand
    float H = 1.0f;                  // height of the pivot above the floor
    float y1 = 0.0f, y2 = 0.0f;      // planes of arm 1 and arm 2
    float e1 = 0.0f, e2 = 0.0f;      // half thickness of each arm (largest of ball, rod, hub)
    float r1 = 0.0f, r2 = 0.0f;      // ball radii
    float rod1 = 0.0f, rod2 = 0.0f;  // rod radii (a weightless rod is drawn as a thin wire)
    bool  wire1 = false, wire2 = false;
    float hubR = 0.0f, hubT = 0.0f, hub2R = 0.0f, hub2T = 0.0f;  // hubs clamping each rod to its axle
    float axleR = 0.0f, axle2R = 0.0f;
    float baseT = 0.0f;
    v3d::V3 base, baseHalf;          // base plate, post and bearing block: centres and half sizes
    v3d::V3 post, postHalf;
    v3d::V3 block, blockHalf;
};

// room (m): between arm 1 and the bearing block, for a motor that rides on the elbow.
inline Rig rigFor(const dp::Params& p, float room = 0.0f) {
    Rig g;
    const dp::Arm& a1 = p.arm[0];
    const dp::Arm& a2 = p.arm[1];
    g.S = static_cast<float>(a1.length + a2.length);
    g.u = 0.025f * std::clamp(g.S, 0.4f, 4.0f);
    const float u = g.u;
    g.r1    = static_cast<float>(a1.bobRadius);
    g.r2    = static_cast<float>(a2.bobRadius);
    g.wire1 = a1.rodMass <= 0.0;
    g.wire2 = a2.rodMass <= 0.0;
    g.rod1  = g.wire1 ? 0.1f * u : 0.5f * static_cast<float>(a1.rodDiameter);
    g.rod2  = g.wire2 ? 0.1f * u : 0.5f * static_cast<float>(a2.rodDiameter);
    g.hubR  = std::max(0.55f * u, 1.6f * g.rod1);
    g.hubT  = std::max(0.55f * u, 2.4f * g.rod1);  // thicker than the rod, whose end it hides
    g.hub2R = std::max(0.45f * u, 1.6f * g.rod2);
    g.hub2T = std::max(0.45f * u, 2.4f * g.rod2);
    g.axleR  = std::min(0.3f * u, 0.8f * g.hubR);
    g.axle2R = std::min(std::max(0.2f * u, 1.2f * g.rod2), std::max(0.6f * g.r1, 0.12f * u));
    g.e1 = std::max({g.r1, g.rod1, 0.5f * g.hubT});
    g.e2 = std::max({g.r2, g.rod2, 0.5f * g.hub2T});
    const float gap = 0.35f * u;  // clearance between the arms, and between arm 1 and the stand
    g.y1 = 0.0f;
    g.y2 = -(g.e1 + gap + g.e2);
    g.baseT = 0.6f * u;
    g.H = g.baseT + 0.12f * g.S + 0.05f + g.S + g.r2;  // hanging, ball 2 clears the base plate
    g.blockHalf = {0.9f * u, 0.8f * u, 0.9f * u};
    g.block     = {0.0f, g.e1 + gap + room + g.blockHalf.y, g.H};
    g.postHalf  = {0.6f * u, 0.6f * u, 0.5f * (g.H - g.baseT)};
    g.post      = {0.0f, g.block.y, 0.5f * (g.H + g.baseT)};
    const float front = g.y2 - g.e2 - 0.1f * g.S - 2.0f * u, back = g.block.y + g.blockHalf.y + 0.1f * g.S + 2.0f * u;
    g.baseHalf = {0.2f * g.S + 3.0f * u, 0.5f * (back - front), 0.5f * g.baseT};
    g.base     = {0.0f, 0.5f * (front + back), 0.5f * g.baseT};
    return g;
}

// How the pendulum's potential energy depends on the angles of the arms: a1 (1 - cos th1) +
// a2 (1 - cos th2), zero hanging straight down, as dp::energy has it.
struct EnergyShape {
    double a1 = 0.0, a2 = 0.0;  // J
};
inline EnergyShape energyShape(const dp::Params& p) {
    const dp::ArmInertia A = dp::armInertia(p.arm[0]), B = dp::armInertia(p.arm[1]);
    return {(A.S + B.m * A.L) * p.gravity, B.S * p.gravity};
}

// How far either way from hanging an arm can swing, with energy e for the k (1 - cos th) of potential
// energy that takes: pi if it can go over the top (so also for an infinite e).
inline double swingLimit(double e, double k) {
    if (!(e < 2.0 * k)) return kPi;
    return std::acos(std::clamp(1.0 - std::max(e, 0.0) / k, -1.0, 1.0));
}

// Outlines of where the pendulum can get: the polygon that tangent lines in kReachDirs directions cut
// out around the balls, the rods and the hub at the pivot, in physics coordinates (the pivot at the
// origin, y up). Directions psi count from straight down, counter-clockwise.
constexpr int kReachDirs = 64;
struct ReachOutline {
    float x[kReachDirs] = {}, y[kReachDirs] = {};
};

// The polygon's corners, where the tangent lines  x sin(psi) - y cos(psi) = h  of neighbouring
// directions meet; h[i] is how far the pendulum reaches in direction psi = 2 pi i / kReachDirs.
inline ReachOutline outlineOf(const double (&h)[kReachDirs]) {
    ReachOutline out;
    const double step = dp::kTwoPi / kReachDirs;
    for (int i = 0; i < kReachDirs; ++i) {
        const double p0 = step * i, p1 = step * (i + 1), h0 = h[i], h1 = h[(i + 1) % kReachDirs];
        out.x[i] = static_cast<float>((h1 * std::cos(p0) - h0 * std::cos(p1)) / std::sin(step));
        out.y[i] = static_cast<float>((h1 * std::sin(p0) - h0 * std::sin(p1)) / std::sin(step));
    }
    return out;
}

// The largest cos(t - psi) for t from lo to hi: 1 if psi is between them, else the cosine of the angle
// to the nearer one. Times an arm's length, how far the arm reaches in direction psi swinging from lo to hi.
inline double closestCos(double psi, double lo, double hi) {
    double d = std::fmod(psi - lo, dp::kTwoPi);  // how far round from lo psi is
    if (d < 0.0) d += dp::kTwoPi;
    return d <= hi - lo ? 1.0 : std::cos(std::min(d - (hi - lo), dp::kTwoPi - d));
}

// Everywhere the pendulum can get with energy e (J above hanging at rest; infinite for anywhere the
// arms reach): its potential energy cannot be more than e.
inline ReachOutline reachOutline(const dp::Params& p, const Rig& g, double e) {
    const EnergyShape k = energyShape(p);
    const double      L1 = p.arm[0].length, L2 = p.arm[1].length;
    const double      pad1 = std::max({g.r1, g.rod1, g.hub2R}), pad2 = std::max(g.r2, g.rod2);
    // Arm 1 swings up to al1 either way; with arm 1 at th[j], arm 2 swings up to be[j] either way.
    const double al1 = swingLimit(e, k.a1);
    constexpr int N = 240;  // even, so that th[N / 2] = 0
    double th[N + 1], be[N + 1];
    for (int j = 0; j <= N; ++j) {
        th[j] = al1 * (2.0 * j / N - 1.0);
        be[j] = swingLimit(e - k.a1 * (1.0 - std::cos(th[j])), k.a2);
    }
    // Ball 2 is bounded for arm 1 anywhere between th[j] and th[j + 1], where arm 2 can swing no
    // further than at the end nearer hanging.
    double h[kReachDirs];
    for (int i = 0; i < kReachDirs; ++i) {
        const double psi = dp::kTwoPi * i / kReachDirs;
        double       most = std::max(static_cast<double>(g.hubR), L1 * closestCos(psi, -al1, al1) + pad1);
        for (int j = 0; j < N; ++j) {
            const double b = std::max(be[j], be[j + 1]);
            most = std::max(most, L1 * closestCos(psi, th[j], th[j + 1]) + L2 * closestCos(psi, -b, b) + pad2);
        }
        h[i] = most;
    }
    return outlineOf(h);
}

// Where the pendulum is while it balances: both arms within `tilt` of straight up.
inline ReachOutline uprightOutline(const dp::Params& p, const Rig& g, double tilt) {
    const double L1 = p.arm[0].length, L2 = p.arm[1].length;
    const double pad1 = std::max({g.r1, g.rod1, g.hub2R}), pad2 = std::max(g.r2, g.rod2);
    double       h[kReachDirs];
    for (int i = 0; i < kReachDirs; ++i) {
        const double c = closestCos(dp::kTwoPi * i / kReachDirs, kPi - tilt, kPi + tilt);
        h[i] = std::max({static_cast<double>(g.hubR), L1 * c + pad1, (L1 + L2) * c + pad2});
    }
    return outlineOf(h);
}

// The centres of the balls at a moment, in physics coordinates.
struct PoseSample {
    double t;               // s
    float  x1, y1, x2, y2;  // m
};
inline PoseSample poseOf(const dp::Simulation& sim) {
    const dp::Kinematics k = dp::kinematics(sim.model(), sim.state());
    return {sim.time(), static_cast<float>(k.joint.x), static_cast<float>(k.joint.y), static_cast<float>(k.tip.x),
            static_cast<float>(k.tip.y)};
}

// Around the pendulum in all of the poses, and in their mirror images across the post, so that the
// stand stays in the middle of a view framed on it.
inline ReachOutline posesOutline(const Rig& g, const std::vector<PoseSample>& poses) {
    const double pad1 = std::max({g.r1, g.rod1, g.hub2R}), pad2 = std::max(g.r2, g.rod2);
    double       h[kReachDirs];
    for (int i = 0; i < kReachDirs; ++i) {
        const double psi = dp::kTwoPi * i / kReachDirs, ux = std::fabs(std::sin(psi)), uy = -std::cos(psi);
        double       most = g.hubR;
        for (const PoseSample& q : poses)
            most = std::max({most, std::fabs(q.x1) * ux + q.y1 * uy + pad1, std::fabs(q.x2) * ux + q.y2 * uy + pad2});
        h[i] = most;
    }
    return outlineOf(h);
}

// Points around everything the view has to show: where the arms can get, the bearing block, and the
// base. A close-up of the pendulum balancing shows the top of the post instead of the base: the
// pendulum's length of it below the pivot is kCloseUpPost.
constexpr int   kRigFramePoints = 2 * kReachDirs + 16;
constexpr float kCloseUpPost    = 0.25f;
inline int rigFramePoints(const Rig& g, const ReachOutline& reach, bool closeUp, v3d::V3* out) {
    int n = 0;
    for (int i = 0; i < kReachDirs; ++i) {  // at the back of arm 1 and the front of arm 2
        out[n++] = {reach.x[i], g.y1 + g.e1, g.H + reach.y[i]};
        out[n++] = {reach.x[i], g.y2 - g.e2, g.H + reach.y[i]};
    }
    for (int i = 0; i < 8; ++i) {
        const v3d::V3 corner = {(i & 1) ? 1.0f : -1.0f, (i & 2) ? 1.0f : -1.0f, (i & 4) ? 1.0f : -1.0f};
        out[n++] = {g.block.x + corner.x * g.blockHalf.x, g.block.y + corner.y * g.blockHalf.y, g.block.z + corner.z * g.blockHalf.z};
        if (!closeUp)
            out[n++] = {g.base.x + corner.x * g.baseHalf.x, g.base.y + corner.y * g.baseHalf.y, g.base.z + corner.z * g.baseHalf.z};
        else if (i < 4)
            out[n++] = {g.post.x + corner.x * g.postHalf.x, g.post.y + corner.y * g.postHalf.y, g.H - kCloseUpPost * g.S};
    }
    return n;
}

// The numpad key a key press stands for: 0-9, 10 for the decimal point, 11 for +, 12 for -; or -1.
// With NumLock off the numpad sends cursor keys, told apart from the real ones by the extended-key flag.
inline int numpadKey(WPARAM key, LPARAM lp) {
    if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9) return static_cast<int>(key - VK_NUMPAD0);
    if (key == VK_DECIMAL) return 10;
    if (key == VK_ADD) return 11;
    if (key == VK_SUBTRACT) return 12;
    if (lp & (1L << 24)) return -1;
    switch (key) {
    case VK_INSERT: return 0;
    case VK_END:    return 1;
    case VK_DOWN:   return 2;
    case VK_NEXT:   return 3;
    case VK_LEFT:   return 4;
    case VK_CLEAR:  return 5;
    case VK_RIGHT:  return 6;
    case VK_HOME:   return 7;
    case VK_UP:     return 8;
    case VK_PRIOR:  return 9;
    case VK_DELETE: return 10;
    default:        return -1;
    }
}

// The navigation gizmo at the top right of the canvas, as in Blender: a ball at the end of each
// world axis, seen from the view. Items: 0-5 the balls of +X, -X, +Y, -Y, +Z, -Z; 6 the rest of
// the gizmo; 7-10 the buttons below it (zoom, pan, camera view, perspective / orthographic).
struct GizmoBall {
    int   item;
    float x, y, z;  // DIPs; z: towards the viewer
};
constexpr float kGizmoR      = 33.0f;  // distance of the balls from the centre
constexpr float kGizmoBall   = 9.5f;
constexpr float kGizmoArea   = 47.0f;
constexpr float kGizmoButton = 14.0f;
constexpr int   kGizmoButtons = 5;  // under the gizmo: zoom, pan, camera view, orthographic, focus mode
constexpr float kCameraYaw   = 0.42f;  // the camera view (numpad 0): from the front, a little right and above
constexpr float kCameraPitch = 0.2f;
constexpr float kBenchYaw    = 0.62f;  // on the hardware bench further round: the motors are behind the arms
constexpr float kDropPitch   = 0.12f;  // the ball drop's: straight from the front, a little above
// Agent mode closes the view in on the pendulum once it has balanced upright for kCloseUpAfter of
// simulated time, with room for the arms to lean up to kCloseUpTilt either way. It counts as upright
// within the agent's own tolerance (10 degrees) while neither arm turns faster than kCloseUpSpin.
constexpr double kCloseUpAfter = 1.0;                 // s
constexpr double kCloseUpTilt  = 30.0 * kPi / 180.0;  // rad
constexpr double kCloseUpSpin  = 1.5;                 // rad/s
// Until then the view follows the pendulum, as large as in the close-up where it fits: it frames where
// the pendulum was over the last kTrackBack and where the agent will take it over the next kTrackAhead
// (s of real time). In the agent's swing-up that takes no more height than the close-up does.
constexpr double kTrackBack  = 0.1;
constexpr double kTrackAhead = 0.3;


}  // namespace dpapp
