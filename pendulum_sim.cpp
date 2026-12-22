// =============================================================================
//  pendulum_sim.cpp  -  Double pendulum: real-world physics simulator (Windows)
// =============================================================================
//  Real-time graphical front-end for pendulum_physics.hpp:
//    * fixed-step RK4 integration, decoupled from the frame rate and running
//      at true real-time speed (1 simulated second = 1 second at x1.00)
//    * the pendulum's world in 3D (Direct3D 11, viewport3d.hpp), in the style
//      of Blender's viewport: the rig on a floor grid, orbit / pan / zoom,
//      numpad views and a navigation gizmo
//    * the interface in Direct2D and DirectWrite, drawn over the 3D view:
//      live readouts, energy chart, configuration-space plot, parameter
//      sliders, presets, and balls you can drag and throw with the mouse
//    * agent mode (key A): a policy trained with PPO (ppo_train.exe, rl/)
//      drives motors in the bearings to swing the pendulum up and balance it
//  Only Win32, Direct3D 11, Direct2D and DirectWrite are used. They ship with
//  Windows, so there is nothing else to install.
//
//  Build: run build.bat, or
//    g++ -std=c++17 -O2 -msse2 -mfpmath=sse -mwindows -static pendulum_sim.cpp
//        -o DoublePendulum.exe -ld2d1 -ldwrite -ld3d11 -ldxgi -lshell32
//  Run:   DoublePendulum.exe [policy.ckpt]   (a policy named here starts in agent mode)
// =============================================================================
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

#include "pendulum_physics.hpp"
#include "rl/checkpoint.hpp"
#include "viewport3d.hpp"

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

namespace {

using dp::kPi;

// ---- Small utilities ------------------------------------------------------------------
template <class T>
void safeRelease(T*& p) {
    if (p) {
        p->Release();
        p = nullptr;
    }
}

D2D1_COLOR_F hex(uint32_t rgb, float alpha = 1.0f) {
    return D2D1::ColorF(static_cast<float>((rgb >> 16) & 0xFF) / 255.0f,
                        static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
                        static_cast<float>(rgb & 0xFF) / 255.0f, alpha);
}

D2D1_COLOR_F mix(const D2D1_COLOR_F& a, const D2D1_COLOR_F& b, float t) {
    return D2D1::ColorF(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t);
}

std::wstring wfmt(const wchar_t* fmt, ...) {
    wchar_t buf[256];
    va_list args;
    va_start(args, fmt);
    std::vswprintf(buf, sizeof(buf) / sizeof(buf[0]), fmt, args);
    va_end(args);
    return buf;
}

std::wstring energyText(double joules) {
    const double a = std::fabs(joules);
    if (a < 0.01) return wfmt(L"%.2f mJ", joules * 1000.0);
    if (a < 10.0) return wfmt(L"%.3f J", joules);
    if (a < 1000.0) return wfmt(L"%.2f J", joules);
    return wfmt(L"%.0f J", joules);
}

// To three figures, for values that change as the run plays.
std::wstring energyShort(double joules) {
    const double a = std::fabs(joules);
    if (a < 0.01) return wfmt(L"%.1f mJ", joules * 1000.0);
    if (a < 10.0) return wfmt(L"%.2f J", joules);
    if (a < 100.0) return wfmt(L"%.1f J", joules);
    return wfmt(L"%.0f J", joules);
}

double wrapAngle(double a) { return std::remainder(a, dp::kTwoPi); }  // [-pi, pi]

std::wstring angleText(double radians) { return wfmt(L"%+.1f" U_DEG, wrapAngle(radians) * 180.0 / kPi); }

// 1, 2, 2.5 or 5 times a power of ten, at least `rough`.
double niceStep(double rough) {
    if (!(rough > 0.0)) return 1.0;
    const double p = std::pow(10.0, std::floor(std::log10(rough)));
    const double m = rough / p;
    return (m <= 1.0 ? 1.0 : m <= 2.0 ? 2.0 : m <= 2.5 ? 2.5 : m <= 5.0 ? 5.0 : 10.0) * p;
}

// Fewest decimals that show multiples of `step` exactly.
int decimalsFor(double step) {
    for (int d = 0; d < 6; ++d) {
        const double scaled = step * std::pow(10.0, d);
        if (std::fabs(scaled - std::round(scaled)) < 1e-6 * scaled) return d;
    }
    return 6;
}

double nowSeconds() {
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
Fn loadProc(const wchar_t* module, const char* name) {
    HMODULE h = GetModuleHandleW(module);
    if (!h) h = LoadLibraryW(module);
    if (!h) return nullptr;
    return reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(h, name)));
}

void enableDpiAwareness() {
    using SetContextFn = BOOL(WINAPI*)(HANDLE);
    if (auto setContext = loadProc<SetContextFn>(L"user32.dll", "SetProcessDpiAwarenessContext")) {
        // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
        if (setContext(reinterpret_cast<HANDLE>(static_cast<LONG_PTR>(-4)))) return;
    }
    SetProcessDPIAware();
}

float dpiForWindow(HWND hwnd) {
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

void useDarkTitleBar(HWND hwnd, bool dark = true) {
    using SetAttributeFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    if (auto setAttribute = loadProc<SetAttributeFn>(L"dwmapi.dll", "DwmSetWindowAttribute")) {
        const BOOL on = dark ? TRUE : FALSE;  // DWMWA_USE_IMMERSIVE_DARK_MODE is 20 (19 on early Windows 10 builds)
        if (FAILED(setAttribute(hwnd, 20, &on, sizeof(on)))) setAttribute(hwnd, 19, &on, sizeof(on));
    }
}

// The folder of this program, with a trailing backslash.
std::wstring exeDirectory() {
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return L"";
    std::wstring dir(path, n);
    return dir.substr(0, dir.find_last_of(L"\\/") + 1);
}

std::wstring fileNameOf(const std::wstring& path) { return path.substr(path.find_last_of(L"\\/") + 1); }

std::wstring widen(const std::string& s) { return std::wstring(s.begin(), s.end()); }  // ASCII messages

// Same physical pendulum (a reloaded policy may have been trained on another one).
bool samePendulum(const rl::EnvConfig& a, const rl::EnvConfig& b) {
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
size_t countUpTo(const Ring<T>& r, double t) {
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

// ---- Map of chaos: a compute shader -----------------------------------------------------------------
// One thread per pixel: a pendulum released at rest from the pixel's two angles (theta 1 across, from
// -180 to 180 degrees; theta 2 up), stepped with RK4 in single precision, until an arm first goes over
// the top. The equations are those of dp::rates, with the bearings' friction and the air's drag.
// Each pass steps them on by a few hundred steps, so that the map fills in as the frames go by.
inline constexpr char kMapShader[] = R"hlsl(
cbuffer Map : register(b0)
{
    float4 mass;   // x = M11 (arm 1 about the pivot, with ball 2), y = L1 S2, z = M22, w = time step
    float4 grav;   // x, y = gravity's torque coefficients of arms 1, 2; z = bearing friction; w = time at the pass's start
    float4 drag;   // x, y = balls 1, 2 (1/2 rho Cd pi r^2); z, w = rods 1, 2 (1/2 rho Cd D)
    float4 arms;   // x = L1, y = L2
    uint4  grid;   // x = pixels a side, y = steps this pass, z = 1 to start afresh
};
RWStructuredBuffer<float4> state : register(u0);
RWStructuredBuffer<float>  flip  : register(u1);  // 0 not yet; t: arm 1 went over at t; -t: arm 2; 1e9: blew up

static const float PI = 3.14159265;
static const float xg[8] = {-0.9602899, -0.7966665, -0.5255324, -0.1834346, 0.1834346, 0.5255324, 0.7966665, 0.9602899};
static const float wg[8] = {0.1012285, 0.2223810, 0.3137066, 0.3626838, 0.3626838, 0.3137066, 0.2223810, 0.1012285};

float4 rates(float4 s)
{
    float L1 = arms.x, L2 = arms.y;
    float tj = -grav.z * (s.w - s.z);  // the joint's friction, on arm 2
    float Q1 = -grav.z * s.z - tj, Q2 = tj;
    float c1 = cos(s.x), s1 = sin(s.x), c2 = cos(s.y), s2 = sin(s.y);
    if (drag.x > 0.0) { float v = L1 * s.z; Q1 -= drag.x * abs(v) * v * L1; }
    if (drag.y > 0.0)
    {
        float vx = L1 * s.z * c1 + L2 * s.w * c2, vy = L1 * s.z * s1 + L2 * s.w * s2;
        float sp = sqrt(vx * vx + vy * vy);
        float fx = -drag.y * sp * vx, fy = -drag.y * sp * vy;
        Q1 += (fx * c1 + fy * s1) * L1;
        Q2 += (fx * c2 + fy * s2) * L2;
    }
    if (drag.z > 0.0) Q1 -= drag.z * abs(s.z) * s.z * L1 * L1 * L1 * L1 * 0.25;
    float d = s.x - s.y, sd = sin(d), cd = cos(d);
    if (drag.w > 0.0)
    {
        float u0 = L1 * s.z * cd;
        [unroll] for (int i = 0; i < 8; ++i)
        {
            float x = 0.5 * L2 * (1.0 + xg[i]);
            float u = u0 + x * s.w;
            float f = -drag.w * abs(u) * u * (0.5 * L2 * wg[i]);
            Q1 += f * L1 * cd;
            Q2 += f * x;
        }
    }
    float M12 = mass.y * cd;
    float F1 = -mass.y * sd * s.w * s.w - grav.x * s1 + Q1;
    float F2 =  mass.y * sd * s.z * s.z - grav.y * s2 + Q2;
    float det = mass.x * mass.z - M12 * M12;
    return float4(s.z, s.w, (mass.z * F1 - M12 * F2) / det, (mass.x * F2 - M12 * F1) / det);
}

[numthreads(64, 1, 1)]
void csMap(uint3 id : SV_DispatchThreadID)
{
    uint n = grid.x, i = id.x;
    if (i >= n * n) return;
    if (grid.z != 0u)
    {
        float th1 = ((float(i % n) + 0.5) / float(n) * 2.0 - 1.0) * PI;
        float th2 = (1.0 - (float(i / n) + 0.5) / float(n) * 2.0) * PI;
        state[i] = float4(th1, th2, 0.0, 0.0);
        flip[i] = 0.0;
    }
    if (flip[i] != 0.0) return;
    float4 s = state[i];
    float h = mass.w, t = grav.w, f = 0.0;
    [loop] for (uint k = 0u; k < grid.y; ++k)
    {
        float4 k1 = rates(s);
        float4 k2 = rates(s + k1 * (0.5 * h));
        float4 k3 = rates(s + k2 * (0.5 * h));
        float4 k4 = rates(s + k3 * h);
        s += (k1 + 2.0 * k2 + 2.0 * k3 + k4) * (h / 6.0);
        t += h;
        if (abs(s.x) > PI) { f = t; break; }
        if (abs(s.y) > PI) { f = -t; break; }
        if (!(abs(s.z) < 1e4 && abs(s.w) < 1e4)) { f = 1e9; break; }
    }
    state[i] = s;
    flip[i] = f;
}
)hlsl";

// The colour of the trails at speed fraction u (0..1), as sRGB 0..1.
void speedColor(float u, float rgb[3]) {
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
double speedScale(double gravity, double reach) {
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
enum ParamId { kGravity, kLength1, kLength2, kBall1, kBall2, kRod1, kRod2, kFriction, kAir, kTimeScale, kTimeStep, kParamCount };

enum class Mapping { Linear, Power, Log };

struct SliderSpec {
    const wchar_t* label;
    double         lo, hi;
    Mapping        mapping;
    double         power;      // Mapping::Power exponent: finer control near `lo`
    double         snapZero;   // values below this snap to exactly 0 (sliders starting at 0)
    double         reference;  // real-world reference value marked on the track (< lo: none)
};

const SliderSpec kSliders[kParamCount] = {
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
};

// What each slider sets, for its tooltip: what it is, the real-world mark on its track, and the units
// a typed value may have (without one, the unit the value is shown in).
struct SliderInfo {
    const wchar_t* about;
    const wchar_t* mark;   // what the tick on the track is (null: none)
    const wchar_t* units;
};

const SliderInfo kSliderInfo[kParamCount] = {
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
};

double sliderToValue(const SliderSpec& s, double u) {
    u = std::clamp(u, 0.0, 1.0);
    switch (s.mapping) {
    case Mapping::Linear: return s.lo + (s.hi - s.lo) * u;
    case Mapping::Power:  return s.lo + (s.hi - s.lo) * std::pow(u, s.power);
    case Mapping::Log:    return s.lo * std::pow(s.hi / s.lo, u);
    }
    return s.lo;
}

double valueToSlider(const SliderSpec& s, double v) {
    v = std::clamp(v, s.lo, s.hi);
    switch (s.mapping) {
    case Mapping::Linear: return (v - s.lo) / (s.hi - s.lo);
    case Mapping::Power:  return std::pow((v - s.lo) / (s.hi - s.lo), 1.0 / s.power);
    case Mapping::Log:    return std::log(v / s.lo) / std::log(s.hi / s.lo);
    }
    return 0.0;
}

std::wstring valueText(int id, double v);

// Physical parameters as shown on the sliders (friction in mN m s).
double readParam(const dp::Params& p, int id) {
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
    kButtonCount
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
constexpr double kPhaseWindow  = 30.0;    // simulated seconds of configuration-space path
constexpr double kPhaseDt      = 1.0 / 40.0;
// Rewind: a snapshot of the run every kSnapDt of simulated time, the last minute of them (and room
// for the extra ones taken when the run is changed); the plots and the trail keep as much.
constexpr double kSnapDt       = 1.0 / 60.0;
constexpr size_t kSnapCount    = 3900;    // 66 s
constexpr size_t kTrailCount   = 14000;   // 70 s
constexpr size_t kEnergyCount  = 2200;    // 73 s
constexpr size_t kPhaseCount   = 2800;    // 70 s

#ifdef DP_REPLAY_CHECK
unsigned long long gReplayChecks = 0, gReplayMisses = 0;  // snapshots a replay reached, and missed
#endif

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
} gProfile;
#define PROFILE(statement) statement
#else
#define PROFILE(statement)
#endif

// The energy chart's plot, inside its card r.
D2D1_RECT_F energyPlot(const D2D1_RECT_F& r) {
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
// live) drawn over it. Comparing the lists catches any change, whatever made it.
struct DrawCall {
    enum Kind : uint8_t { kRect, kRectEdge, kRound, kRoundEdge, kLine, kDisc, kCircle, kPolygon, kText, kClip, kUnclip };
    Kind                       kind = kRect;
    uint8_t                    font = 0;
    D2D1_MATRIX_3X2_F          transform{};
    float                      v[6] = {};        // the corners and radius, the ends, or the centre and radius; the width
    D2D1_COLOR_F               color{}, edge{};  // (edge: a polygon's outline)
    ID2D1StrokeStyle*          style = nullptr;
    std::wstring               text;
    std::vector<D2D1_POINT_2F> points;  // a polygon's corners
    D2D1_RECT_F                clip{};  // a live call: what it is clipped to (DIPs)
};

bool operator==(const DrawCall& a, const DrawCall& b) {
    return a.kind == b.kind && a.font == b.font && a.style == b.style &&
           std::memcmp(&a.transform, &b.transform, sizeof(a.transform)) == 0 && std::memcmp(a.v, b.v, sizeof(a.v)) == 0 &&
           std::memcmp(&a.color, &b.color, sizeof(a.color)) == 0 && std::memcmp(&a.edge, &b.edge, sizeof(a.edge)) == 0 &&
           a.text == b.text && a.points.size() == b.points.size() &&
           (a.points.empty() || std::memcmp(a.points.data(), b.points.data(), a.points.size() * sizeof(D2D1_POINT_2F)) == 0);
}

struct RetainedLayer {
    D2D1_RECT_F           area{};  // DIPs, on whole pixels; the layers' areas do not overlap
    std::vector<DrawCall> calls;   // the still calls: last frame's, and this frame's as far as recorded
    std::vector<DrawCall> live;    // this frame's live calls
    size_t                count = 0, liveCount = 0;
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

Rig rigFor(const dp::Params& p) {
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
    g.block     = {0.0f, g.e1 + gap + g.blockHalf.y, g.H};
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
EnergyShape energyShape(const dp::Params& p) {
    const dp::ArmInertia A = dp::armInertia(p.arm[0]), B = dp::armInertia(p.arm[1]);
    return {(A.S + B.m * A.L) * p.gravity, B.S * p.gravity};
}

// How far either way from hanging an arm can swing, with energy e for the k (1 - cos th) of potential
// energy that takes: pi if it can go over the top (so also for an infinite e).
double swingLimit(double e, double k) {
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
ReachOutline outlineOf(const double (&h)[kReachDirs]) {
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
double closestCos(double psi, double lo, double hi) {
    double d = std::fmod(psi - lo, dp::kTwoPi);  // how far round from lo psi is
    if (d < 0.0) d += dp::kTwoPi;
    return d <= hi - lo ? 1.0 : std::cos(std::min(d - (hi - lo), dp::kTwoPi - d));
}

// Everywhere the pendulum can get with energy e (J above hanging at rest; infinite for anywhere the
// arms reach): its potential energy cannot be more than e.
ReachOutline reachOutline(const dp::Params& p, const Rig& g, double e) {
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
ReachOutline uprightOutline(const dp::Params& p, const Rig& g, double tilt) {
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
PoseSample poseOf(const dp::Simulation& sim) {
    const dp::Kinematics k = dp::kinematics(sim.model(), sim.state());
    return {sim.time(), static_cast<float>(k.joint.x), static_cast<float>(k.joint.y), static_cast<float>(k.tip.x),
            static_cast<float>(k.tip.y)};
}

// Around the pendulum in all of the poses, and in their mirror images across the post, so that the
// stand stays in the middle of a view framed on it.
ReachOutline posesOutline(const Rig& g, const std::vector<PoseSample>& poses) {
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
int rigFramePoints(const Rig& g, const ReachOutline& reach, bool closeUp, v3d::V3* out) {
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
int numpadKey(WPARAM key, LPARAM lp) {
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

// =============================================================================================
class App {
    friend struct AppChecks;  // app_tests.cpp
public:
    App() = default;
    ~App();
    App(const App&)            = delete;
    App& operator=(const App&) = delete;

    bool init(HINSTANCE instance, int showCmd, const std::wstring& policyFile);
    void frame();
    void idle();

private:
    // window and graphics
    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT handleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    bool    createDeviceIndependentResources();
    HRESULT createDeviceResources();
    HRESULT createTarget();
    void    discardDeviceResources();
    void    onResize();
    void    computeLayout();
    void    render(double dt);
    bool    animating() const;

    // drawing primitives
    void  fillRect(const D2D1_RECT_F& r, const D2D1_COLOR_F& c);
    void  strokeRect(const D2D1_RECT_F& r, const D2D1_COLOR_F& c);
    void  clip(const D2D1_RECT_F& r);  // to r, axis-aligned, until unclip
    void  unclip();
    void  fillRound(const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& c);
    void  strokeRound(const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& c, float width = 1.0f);
    void  line(D2D1_POINT_2F a, D2D1_POINT_2F b, const D2D1_COLOR_F& c, float width = 1.0f, ID2D1StrokeStyle* style = nullptr);
    void  disc(D2D1_POINT_2F p, float r, const D2D1_COLOR_F& c);
    void  circle(D2D1_POINT_2F p, float r, const D2D1_COLOR_F& c, float width = 1.0f, ID2D1StrokeStyle* style = nullptr);
    void  polyline(const std::vector<D2D1_POINT_2F>& pts, const D2D1_COLOR_F& c, float width, ID2D1StrokeStyle* style);
    void  polygon(const D2D1_POINT_2F* pts, UINT32 n, const D2D1_COLOR_F& fill, const D2D1_COLOR_F& edge);
    void  text(const std::wstring& s, const D2D1_RECT_F& r, FontId f, const D2D1_COLOR_F& c);
    float textWidth(const std::wstring& s, FontId f);
    const TextEntry* shapedText(const std::wstring& s, FontId f);
    void  trimTextCache(bool all);

    void  shadowText(const std::wstring& s, const D2D1_RECT_F& r, FontId f, const D2D1_COLOR_F& c);
    float infoText(const std::wstring& s, float x, float y, float right, float lineHeight, FontId f, const D2D1_COLOR_F& c);
    std::vector<std::wstring> wrapText(const std::wstring& s, float width, FontId f);

    // retained drawing (see RetainedLayer)
    void        beginLayer(RetainedLayer& l, const D2D1_RECT_F& area);
    void        endLayer(RetainedLayer& l);
    DrawCall*   recordCall(DrawCall::Kind kind);
    void        commitCall();
    void        play(const DrawCall& d);
    void        liveText(const std::wstring& s, const D2D1_RECT_F& r, FontId f, const D2D1_COLOR_F& c);
    bool        prepareRetained();

    // the charts' curves, kept tessellated in stretches (see CurveChunk)
    ID2D1GeometryRealization* realize(const std::vector<D2D1_POINT_2F>& pts, const std::vector<size_t>& figures, float width,
                                      ID2D1StrokeStyle* style);
    ID2D1StrokeStyle*         dashAt(float phase);
    float                     energyDashPhase(double t, float pw) const;
    void                      makeEnergyCurves(uint64_t from, uint64_t to, float pw, float ph);
    CurveChunk                makePhaseChunk(uint64_t number, const D2D1_RECT_F& plot);
    bool        keepEnergyCurves(const D2D1_RECT_F& plot, size_t first, size_t last, uint64_t& from, uint64_t& to);
    bool        keepPhaseChunks(const D2D1_RECT_F& plot, size_t first, size_t last, size_t& from, size_t& to);
    static void releaseChunk(CurveChunk& c);
    static void releaseChunks(std::vector<CurveChunk>& chunks);

    // 3D view (Direct3D, viewport3d.hpp), with Blender's turntable navigation
    struct View {
        float   yaw = 0.0f, pitch = 0.0f, dist = 1.0f;
        v3d::V3 target;
    };
    enum class Nav { None, Orbit, Pan, Zoom };
    void         updateCamera(double dt);
    static bool  sameView(const View& a, const View& b);
    bool         viewMoving() const;
    v3d::Camera  cameraFor(const View& v) const;
    void         frameGoal();
    void         frameAll();
    void         cameraView();
    void         snapView(int axisView);
    void         orbit(float dx, float dy);
    void         orbitStep(float yaw, float pitch);
    void         pan(float dx, float dy);
    void         zoomBy(float factor, bool smooth);
    void         setOrtho(bool on);
    std::wstring viewName() const;
    bool         drawWorld();
    void         queueTorque(v3d::V3 c, float radiusDips, double toward, double u, uint32_t color);
    void         queueArrow(v3d::V3 from, v3d::V3 vec, uint32_t color);

    // 2D overlays on the 3D view
    void          drawCanvas();
    void          drawCursor3D();
    void          drawGizmo();
    D2D1_POINT_2F gizmoCentre() const;
    D2D1_POINT_2F gizmoButton(int i) const;
    void          gizmoBalls(GizmoBall out[6]) const;
    int           hitGizmo(float x, float y) const;
    void          drawCanvasInfo();
    void  drawEnergyChart(const D2D1_RECT_F& r);
    void  drawPhasePlot(const D2D1_RECT_F& r);
    void  drawPanel();
    void  drawSection(const wchar_t* title, float& y);
    // A heading that folds its section away (which: 0 motion, 1 energy, 2 parameters); folded, a
    // summary shows on it instead. Returns whether the section shows.
    bool  drawFoldable(int which, const wchar_t* title, float& y);
    bool  folded_[3]  = {false, true, false};  // energy: the chart's legend shows its energies already
    bool  relayout_   = false;                 // the panel's height changed: draw once more at its new scale
    float foldedH_[3] = {106.0f, 116.0f, 316.0f};  // each section's height when last shown open
    float panelFullH_ = 890.0f;                    // the panel's height with every section open
    void  drawSlider(int id, float y);
    void  drawButton(int id, const D2D1_RECT_F& r, const std::wstring& label, bool active);
    void  drawHelp();
    void  drawBanner(const std::wstring& title, const std::wstring& detail, uint32_t color, float below);

    // simulation control
    void         loadPreset(int index);
    void         restart(const dp::State& s);
    void         advance(double realDt);
    void         singleStep(double seconds);
    bool         stepOnce();
    void         record(bool force);
    bool         poseAt(double t, double& th1, double& th2) const;
    void         clearHistory();

    // rewind
    void         snapshot();
    void         load(const Snapshot& s);
    void         seek(double t);
    void         stepBack(double seconds);
    void         goLive();
    void         runChanged();
    double       chartEnd() const;
    double       chartTimeAt(float x) const;
    bool         overChart(float x, float y) const;
    void         beginScrub(float x);
    void         scrubTo(float x);
    void         endScrub();
    void         scrollScrub(double dt);
    double       paramValue(int id) const;
    double       presetValue(int id) const;
    void         setParamValue(int id, double v);
    std::wstring paramText(int id) const;
    bool         isModified() const;

    // typing a slider's value (click it), and the tooltips
    void beginTyping(int id);
    bool endTyping(bool apply);  // false: what was typed is no value (typing goes on)
    void typingKey(WPARAM key);
    void typingChar(wchar_t c);
    int  hitValue(D2D1_POINT_2F q) const;
    void drawTyping(int id);
    void drawTooltip();
    std::wstring setupName() const;

    // agent mode
    void         setAgent(bool on);
    void         openPolicy(const std::wstring& path);

    // Saving and sharing: set-ups as text (files or the clipboard), pictures of the window.
    std::wstring setupText(bool oneLine, const std::wstring& name, const dp::State* state = nullptr) const;
    // Settings kept between runs (%APPDATA%\Double Pendulum\settings.ini): the window, what is shown,
    // and the set-up last used, from its start.
    std::wstring settingsSetup_;  // the set-up as read, kept if agent mode was on at the end
    void         loadSettings(int showCmd, bool setupGiven);
    void         applySettings(const std::wstring& text, int showCmd, bool setupGiven);
    std::wstring settingsText(const WINDOWPLACEMENT* wp) const;  // (the window's lines only with its placement)
    void         saveSettings();
    bool         loadSetupText(const std::wstring& text, const std::wstring& name, const std::wstring& note);
    void         saveSetupDialog();
    void         openSetupDialog();
    void         openSetupFile(const std::wstring& path);
    void         copySetup();
    void         pasteSetup();
    void         savePicture();  // during render, after drawing, before presenting
    void         showNotice(const std::wstring& text, bool bad = false);
    void         drawNotice();
    void         drawLink(int id, float& right, float y, const std::wstring& label);
    std::wstring setupTitle_, setupNote_;  // a set-up opened or pasted: its name and where it came from
    std::wstring notice_;                  // a short message at the bottom of the view, until noticeUntil_
    double       noticeUntil_ = 0.0;
    bool         noticeBad_   = false;
    bool         pictureWanted_ = false;  // F12: the next frame is saved
    ID3D11Texture2D* staging_   = nullptr;  // the back buffer copied where the CPU can read it
    // The map of chaos (M): over the 3D view, how soon an arm goes over the top from every pair of
    // starting angles, computed on the GPU a pass a frame, and read back a frame late.
    static constexpr int    kMapSize    = 384;    // pixels a side
    static constexpr double kMapSeconds = 60.0;   // simulated time it looks ahead
    static constexpr double kMapFastest = 0.5;    // s: the colour scale's start (log scale)
    bool                       mapOpen_ = false, mapDone_ = false, mapFresh_ = true, mapPending_ = false;
    bool                       mapFailed_ = false;
    double                     mapT_ = 0.0, mapPendingT_ = 0.0, mapShownT_ = 0.0, mapH_ = 0.005, mapSteps_ = 40.0;
    dp::Params                 mapParams_;
    std::vector<float>         mapFlip_;     // as the shader keeps them, for the readout
    std::vector<uint8_t>       mapCant_;     // 1 where the pendulum has too little energy ever to go over
    std::vector<uint32_t>      mapPixels_;
    ID3D11ComputeShader*       mapCS_      = nullptr;
    ID3D11Buffer*              mapState_   = nullptr, *mapFlipBuf_ = nullptr, *mapStaging_ = nullptr, *mapCB_ = nullptr;
    ID3D11UnorderedAccessView* mapStateUAV_ = nullptr, *mapFlipUAV_ = nullptr;
    ID2D1Bitmap*               mapBitmap_  = nullptr;
    D2D1_RECT_F                mapRect_{};    // where the image is drawn
    bool  mapInit();
    void  mapRelease();
    void  mapUpdate(double dt);  // during render: read back the last pass, and run the next
    void  drawMap();
    bool  mapAngles(float x, float y, double& th1, double& th2) const;
    float mapValueAt(double th1, double th2, bool& cant) const;  // the shader's flip value there
    void  mapStart(double th1, double th2);
    std::wstring mapSays(float f, bool cant) const;
    // A short GIF of the 3D view (Shift+F12): frames kept while recording, then written on a thread.
    void startGif();
    void stopGif();
    void captureGifFrame();  // during render, like savePicture
    void readGifFrame();     // the frame copied last time: read a frame later, so the GPU has finished it
    bool                              gifPending_ = false;
    double                            gifPendingAt_ = 0.0;
    void gifSaved(bool ok, std::wstring* message);
    bool                              gifRecording_ = false, gifSaving_ = false;
    double                            gifStart_ = 0.0, gifNext_ = 0.0;
    int                               gifSrcW_ = 0, gifSrcH_ = 0, gifW_ = 0, gifH_ = 0, gifTenths_ = -1;
    std::vector<std::vector<uint8_t>> gifFrames_;  // 24-bit BGR, gifW_ x gifH_
    std::vector<double>               gifTimes_;   // when each was shown, from the start
    ID3D11Texture2D*                  gifStaging_ = nullptr;
    std::thread                       gifThread_;
    std::wstring                      windowTitle_;
    void         pollPolicy(bool now);
    void         takeOver();
    void         controlMotors();
    bool         decisionDue(double t, double h, double& next) const;
    bool         decide(const dp::State& s, double& hold, double* action);
    void         predictPoses(double ahead, double every, std::vector<PoseSample>& out);
    void         trackPoses();
    bool         agentActive() const { return agentOn_ && policyLoaded_; }

    // input
    D2D1_POINT_2F toPanel(float x, float y) const;
    bool          inCanvas(float x, float y) const;
    int           hitBall(float x, float y) const;
    int           hitSlider(D2D1_POINT_2F q, bool trackOnly) const;
    int           hitButton(D2D1_POINT_2F q) const;
    void          updateHover();
    void          onMouseDown(float x, float y, bool doubleClick);
    void          onMouseMove(float x, float y);
    void          onMouseUp(float x, float y);
    void          onNavButton(int button, bool down, float x, float y);
    void          beginNav(Nav mode, int button, float x, float y);
    void          endNav(bool apply);
    void          onWheel(float x, float y, double notches, WPARAM keys);
    void          onKey(WPARAM key, LPARAM lp);
    void          setFocus(bool on);
    void          setFullscreen(bool on);
    bool          overPanel(float x) const { return !focus_ && x >= panel_.left; }
    void          onNumpad(int key);
    void          onCaptureLost();
    void          activate(int button);
    void          beginDrag(int ball);
    void          dragTo(float x, float y);
    void          endDrag();
    void          setSliderFromX(int id, float panelX);
    LPCWSTR       cursorShape() const;

    // window
    HWND  hwnd_      = nullptr;
    float dpi_       = 96.0f;  // the window's DPI times the text size (what Direct2D draws at)
    float winDpi_    = 96.0f;  // the window's DPI
    float textSize_  = 1.0f;   // as chosen (Ctrl+= / Ctrl+-); the window may allow less
    float panelScroll_ = 0.0f; // DIPs: when larger text makes the panel taller than the window
    float panelMaxScroll() const { return std::max(0.0f, panelContentH_ * panelScale_ - clientH_); }
    void  setTheme(bool light);
    void  setTextSize(float size);
    float clientW_   = 1.0f, clientH_ = 1.0f;  // DIPs
    bool  minimized_ = false, occluded_ = false;
    bool  trackingMouse_ = false, mouseInside_ = false;
    float mouseX_ = 0.0f, mouseY_ = 0.0f;

    // device-independent resources
    ID2D1Factory1*     d2d_         = nullptr;
    IDWriteFactory*    dwrite_      = nullptr;
    ID2D1StrokeStyle*  roundStroke_ = nullptr;  // round caps and joins: rods, outlines
    ID2D1StrokeStyle*  plotStroke_  = nullptr;  // round caps, bevel joins: long polylines (cheaper to tessellate)
    ID2D1StrokeStyle*  dashStroke_  = nullptr;
    ID2D1StrokeStyle*  cursorStroke_ = nullptr;  // the 3D cursor's ring: 8 dashes, for a 10 DIP radius at 1.5 DIPs
    IDWriteTextFormat* font_[kFontCount] = {};
    DWRITE_TEXT_ALIGNMENT fontAlign_[kFontCount] = {};
    std::unordered_map<std::wstring, TextEntry> textCache_[kFontCount];
    unsigned frameCounter_ = 0;

    // device resources: Direct3D draws the 3D view and Direct2D the interface over it, both into
    // the back buffer of the window's swap chain
    ID3D11Device*             d3d_        = nullptr;
    ID3D11DeviceContext*      d3dContext_ = nullptr;
    IDXGISwapChain1*          swapChain_  = nullptr;
    ID3D11Texture2D*          backBuffer_ = nullptr;
    ID2D1Device*              d2dDevice_  = nullptr;
    ID2D1DeviceContext*       dc_         = nullptr;  // Direct2D, drawing into target_
    ID2D1Bitmap1*             target_     = nullptr;  // the back buffer, as Direct2D sees it
    ID2D1SolidColorBrush*     brush_      = nullptr;
    ID2D1LinearGradientBrush* background_ = nullptr;
    v3d::Renderer             renderer_;
    std::wstring              renderError_;  // why the 3D view cannot be shown (empty: it can)
    ID2D1DeviceContext1*      dc1_ = nullptr;  // dc_ as Direct2D 1.2 has it, to keep tessellations (null before Windows 8.1)

    // what is kept from frame to frame, so as not to draw it again
    RetainedLayer              panelLayer_, overlayLayer_;  // the side panel; the labels and controls over the 3D view
    RetainedLayer              energyLayer_, phaseLayer_;   // the charts' insides: grids and labels
    ID2D1Bitmap1*              retained_ = nullptr;         // what the layers draw, each in its area: the window's size
    RetainedLayer*             rec_  = nullptr;             // the layer being recorded
    bool                       live_ = false;               // the calls being recorded are live ones
    std::vector<D2D1_RECT_F>   recClips_;                   // the clips recorded and in force (DIPs), innermost last
    DrawCall                   call_;                       // the call being recorded
    CurveChunk                 energyCurves_;                // the energy chart's kept curves
    std::vector<CurveChunk>    phaseChunks_;                 // the configuration plot's, oldest first
    ChunkKey                   energyKey_, phaseKey_;        // what they were made for
    ID2D1StrokeStyle*          dash_      = nullptr;         // dashStroke_ starting at dashPhase_
    float                      dashPhase_ = 0.0f;
    std::vector<D2D1_POINT_2F> chunkPoints_;
    std::vector<size_t>        chunkFigures_;

    // simulation
    dp::Simulation sim_;
    dp::Params     params_;
    dp::Params     presetParams_;
    dp::State      initial_;
    int            preset_      = 0;
    double         timeScale_   = 1.0;
    double         accumulator_ = 0.0;
    bool           paused_      = false;
    bool           showTrail_   = true;
    bool           showGhosts_  = false;  // G: see-through copies of the arms at earlier moments
    bool           motionBlur_  = true;   // B: the arms smear as they move, while the run plays
    bool           showForces_  = false;  // F: arrows on the balls for velocity, weight and the arms' pull
    // Chaos (K): copies of the pendulum with ball 2 started a hair off, stepped along with it, to watch
    // them agree and then split. They start again whenever the pendulum is put somewhere (a restart, a
    // drag, a rewind): the state they were last stepped with is no longer the pendulum's.
    static constexpr int    kTwins     = 8;
    static constexpr double kTwinNudge = 0.001 * kPi / 180.0;  // rad: copy k is (k + 1) times this off
    struct TwinPoint {
        double t;
        float  x, y;  // ball 2, from the pivot (m)
    };
    struct SpreadPoint {
        float t;       // s since they started
        float degrees; // the largest angle between a copy's arm and the pendulum's
    };
    bool                     chaos_ = false;
    bool                     twinsSeeded_ = false;
    dp::State                twins_[kTwins];
    bool                     twinOk_[kTwins] = {};
    std::vector<TwinPoint>   twinTrail_[kTwins];
    std::vector<v3d::LinePoint> twinLine_;
    dp::State                twinMain_;           // the pendulum's state the copies were last stepped with
    double                   twinStart_  = 0.0;   // simulated time they started at
    double                   twinApart_  = -1.0;  // s after the start when they were first 1 degree apart
    double                   lastSpreadT_ = -1.0, lastTwinTrailT_ = -1.0;
    std::vector<SpreadPoint> spread_;
    void   seedTwins();
    void   syncTwins();
    void   stepTwins(double h);
    void   sampleTwins();
    double twinSpread() const;     // degrees
    double twinTenfold() const;    // seconds for the spread to grow tenfold, from a fit; 0 before it can tell
    void   drawChaosCard(float x, float& y);
    bool           showHelp_    = false;
    bool           focus_       = false;  // Tab: the side panel and the plots are hidden, the 3D view fills the window
    bool           fullscreen_  = false;  // F11: the window covers its monitor, with no frame
    WINDOWPLACEMENT windowed_{};          // where the window was before it went full screen

    // agent mode: a policy trained by ppo_train.exe drives motors in the two bearings
    bool                       agentOn_      = false;
    bool                       policyLoaded_ = false;
    rl::Checkpoint             policy_;
    std::wstring               policyPath_;             // the checkpoint file in use, watched for updates
    std::wstring               policyError_;            // why it could not be loaded (empty: no file yet)
    FILETIME                   policySeen_{};           // last-write time of the file last read
    double                     policyNextCheck_ = 0.0;  // wall-clock time of the next look at the file
    rl::ActorCritic::Workspace policyWs_;
    rl::Mat                    policyObs_{1, rl::kObsDim}, policyAct_;
    double                     agentAction_[rl::kMaxAct] = {};  // clipped action, held between decisions
    double                     agentNextControl_  = 0.0;       // simulated time of the next decision
    double                     agentUprightSince_ = -1.0;      // start of the current upright stretch (-1: not upright)
    std::shared_ptr<const rl::Balancer> balancer_;  // the LQR near the top, for a policy trained with lqr_handover
    bool                                lqrOn_ = false;  // the LQR drives the motors at the moment
    double                              lqrHold_ = 0.0;  // Balancer::in_control's hold, carried between decisions

    // history
    Ring<TrailPoint>   trail_{kTrailCount};
    Ring<EnergySample> energy_{kEnergyCount};
    Ring<PhasePoint>   phase_{kPhaseCount};
    double lastTrailT_ = 0.0, lastEnergyT_ = 0.0, lastPhaseT_ = 0.0;
    double trailFrom_  = -1.0;  // the trail starts after this time (when an arm's length was changed)

    // rewind: snapshots of the last minute of the run. While the past is shown (replay_), the run goes
    // on from it as it went before, through the snapshots ahead, and is live again after the last one.
    Ring<Snapshot> snaps_{kSnapCount};
    uint64_t       steps_       = 0;      // time steps since the run started
    double         lastSnapT_   = 0.0;
    bool           replay_      = false;
    size_t         nextSnap_    = 0;      // in a replay: the snapshot ahead
    bool           scrubbing_   = false;  // dragging along the energy chart's time axis
    bool           scrubPaused_ = false;  // paused when that began
    bool           hoverChart_  = false;  // the mouse is over the chart's time axis
    // Poincare section (P): where arm 2 is (angle, angular velocity) each time arm 1 swings forward
    // through straight down, over the whole run, shown in the configuration chart instead of the path.
    struct SectionPoint {
        double t;
        float  a2, w2;  // rad (wrapped), rad/s
    };
    // The dots come from a copy of the run stepped ahead of it, a few milliseconds a frame while the
    // section shows (the same parameters, integrator and step: the same motion), so that thousands
    // gather in seconds. The copy starts afresh from the pendulum when it is put somewhere else.
    static constexpr size_t   kSectionMost   = 20000;    // crossings
    static constexpr double   kSectionLength = 36000.0;  // s of simulated time
    // The run's data for CSV export (Ctrl+E): 100 rows a simulated second, the last 10 minutes, as the
    // run is computed (a replay goes over rows already kept; a change after a rewind drops the old future).
    struct LogRow {
        double t, th1, th2, w1, w2;               // s, rad (not wrapped: full turns count), rad/s
        float  x1, y1, x2, y2, v1, v2;            // the balls from the pivot (m, y up), their speeds (m/s)
        float  kinetic, potential, lost, work;    // J
        float  u1, u2;                            // N m: the motors
    };
    static constexpr double kLogDt      = 0.01;
    static constexpr size_t kLogMostRows = 60000;
    std::vector<LogRow> log_;
    // Undo (Ctrl+Z) and redo (Ctrl+Y): what was changed on purpose. A record holds the settings and the
    // moment shown; a change that moved the pendulum (a preset, a set-up, a throw, a restart) puts it
    // back where it was, a change of a slider or the integrator only the setting, the run going on.
    struct UndoRecord {
        std::wstring   what;  // as the notice says it
        bool           moved;
        dp::Params     params, presetParams;
        dp::Integrator method;
        double         step, timeScale;
        int            preset;
        std::wstring   title, note;
        dp::State      initial, state;
        // The run itself, for the latest records that moved the pendulum: undoing one brings it all back,
        // its time, trail, charts and rewind. (Without it, the pendulum starts again from the moment kept.)
        struct Run {
            dp::Simulation     sim;
            uint64_t           steps;
            Ring<TrailPoint>   trail;
            Ring<EnergySample> energy;
            Ring<PhasePoint>   phase;
            Ring<Snapshot>     snaps;
            std::vector<LogRow> log;
            double lastTrailT, lastEnergyT, lastPhaseT, lastSnapT, trailFrom;
        };
        std::shared_ptr<const Run> run;
    };
    static constexpr int kUndoRuns = 6;  // records that keep their run (a few MB each)
    void trimUndoRuns();
    std::vector<UndoRecord> undo_, redo_;
    int    undoGroup_  = -1;    // the slider whose changes go on as one (a drag, wheel turns, + and -)
    double undoGroupT_ = -1e9;
    bool   undoQuiet_  = true;  // (while starting up)
    UndoRecord undoRecord(const std::wstring& what, bool moved) const;
    void       pushUndo(const std::wstring& what, bool moved);
    void       undoRedo(bool redo);
    void exportCsvDialog();
    std::string csvText(size_t& rows) const;  // the run up to the moment shown, as CSV
    bool                      poincare_ = false;
    std::vector<SectionPoint> section_;
    dp::Simulation            secSim_;
    bool                      secSeeded_ = false, secDone_ = false;
    dp::State                 secLast_;              // the pendulum's state at the last look, to notice jumps
    double                    secLastT_ = -1.0;
    dp::Params                secParams_;
    dp::Integrator            secMethod_ = dp::Integrator::RK4;
    double                    secStep_   = 0.0;
    std::vector<uint16_t>     secHits_;              // dots per pixel of the bitmap
    std::vector<uint32_t>     secPixels_;
    ID2D1Bitmap*              secBitmap_ = nullptr;
    int                       secW_ = 0, secH_ = 0;  // the bitmap's pixels
    size_t                    secDrawn_ = 0;         // dots in it
    float                     secRange_ = 0.0f, secRangeDrawn_ = -1.0f;  // rad/s, half the height
    D2D1_RECT_F               phaseMode_[2] = {};    // the Path / Poincare switch, window DIPs
    int                       hoverPhaseMode_ = -1;
    void sectionTrack();    // every frame: whether the pendulum was put somewhere else
    void sectionCompute();  // while it shows: step the copy on
    void drawSectionPlot(const D2D1_RECT_F& plot);
    double         chartEnd_    = 0.0;    // in a replay: the time at the chart's right edge

    // layout (DIPs)
    D2D1_RECT_F   canvas_{}, panel_{}, energyRect_{}, phaseRect_{};
    float         panelScale_    = 1.0f;
    float         panelContentH_ = 890.0f;
    double        energyTop_  = 0.0;   // y-axis top of the energy chart
    double        energyTarget_ = 0.0; // the top energyTop_ is easing towards

    // 3D view
    Rig         rig_;
    v3d::Camera camera_;              // the last frame's camera, for picking
    View        view_, viewGoal_;     // the view shown, and the one it eases towards (Blender's smooth view)
    bool        viewReady_  = false;
    bool        ortho_      = false;  // orthographic projection (numpad 5)
    bool        autoOrtho_  = false;  // made orthographic by an axis view: orbiting turns it back (auto perspective)
    bool        autoFrame_  = true;   // the view shows the whole rig and follows its size, until the user pans or zooms
    bool        cameraView_ = true;   // the camera view (numpad 0), which the program starts with
    int         axisView_   = 0;      // 1-6: right, left, back, front, top, bottom view (as gizmo item + 1); 0: none
    ReachOutline reach_;              // where the pendulum can get with frameEnergy_, or where it balances
    double      frameEnergy_    = 0.0;    // J: the energy the view is framed for (infinite in agent mode)
    bool        frameEnergyNew_ = true;   // started, thrown or changed: frame for the energy it has now
    bool        closeUp_        = false;  // agent mode: the view is closed in on the pendulum balancing upright
    bool        pushIn_         = false;  // the view is moving in to that close-up, slowly, towards ...
    View        pushGoal_;                // ... this goal (any other goal moves at the usual pace)
    bool        track_          = false;  // agent mode, until it balances: the view follows the pendulum
    double      trackTime_      = -1.0;   // the simulated time it was last framed for
    ReachOutline upright_;                // where the pendulum is while it balances: the close-up's room
    std::vector<PoseSample> poseHistory_, poses_;  // its recent poses; those and the ones ahead
    float       frameKey_[18] = {};   // what the view was framed for: the rig, the canvas, the pendulum, its energy
    std::vector<v3d::LinePoint> trailPoints_;
    std::vector<v3d::V3>        arcPoints_;
    Nav   nav_       = Nav::None;     // orbiting, panning or zooming with the mouse
    int   navButton_ = 0;             // the button doing it: 1 left, 2 middle, 3 right
    float navX_ = 0.0f, navY_ = 0.0f;
    int   hoverGizmo_ = -1, gizmoPress_ = -1;  // gizmo items (see GizmoBall)
    bool  gizmoMoved_ = false;        // the press on the gizmo turned into a drag
    float pressX_ = 0.0f, pressY_ = 0.0f;

    // widgets (panel coordinates)
    D2D1_RECT_F sliderRow_[kParamCount]   = {};
    D2D1_RECT_F sliderHit_[kParamCount]   = {};
    float       sliderX0_[kParamCount]    = {};
    float       sliderX1_[kParamCount]    = {};
    D2D1_RECT_F buttonRect_[kButtonCount] = {};
    D2D1_RECT_F sliderValue_[kParamCount] = {};  // where each slider's value is shown: a click types one
    int hoverSlider_ = -1, activeSlider_ = -1;
    // typing a value
    int          typing_ = -1;        // the slider whose value is being typed, or -1
    std::wstring typed_;
    size_t       caret_     = 0;
    bool         typedAll_  = false;  // all of it is selected: a key typed replaces it
    bool         typedBad_  = false;  // Enter found no value in it
    double       typedUnit_ = 1.0;    // what a number typed without a unit is multiplied by
    std::wstring typedUnitText_;      // that unit, shown in the box
    double       caretSince_ = 0.0;   // the caret blinks from then
    // tooltips: what the mouse rests on (a slider, or kTipButton + a button), and since when
    static constexpr int kTipButton = 100;
    int          tipItem_  = -1;
    double       tipSince_ = 0.0;
    int          noteSlider_ = -1;    // a note under a typed value (kept within the range), until noteUntil_
    std::wstring note_;
    double       noteUntil_ = 0.0;
    int hoverButton_ = -1, pressedButton_ = -1;
    int hoverBall_   = 0, dragBall_ = 0;
    struct DragSample { double t, angle; };
    std::vector<DragSample> dragSamples_;

    // timing
    double lastFrame_ = 0.0;
    double fps_       = 0.0;
    bool   waited_    = false;  // the last frame ended by waiting for input
};

App::~App() {
    discardDeviceResources();
    trimTextCache(true);
    for (IDWriteTextFormat*& f : font_) safeRelease(f);
    safeRelease(roundStroke_);
    safeRelease(plotStroke_);
    safeRelease(dashStroke_);
    safeRelease(cursorStroke_);
    safeRelease(dash_);
    safeRelease(dwrite_);
    safeRelease(d2d_);
}

// ---- Start-up ------------------------------------------------------------------------------
bool App::init(HINSTANCE instance, int showCmd, const std::wstring& policyFile) {
    enableDpiAwareness();
    if (!createDeviceIndependentResources()) {
        MessageBoxW(nullptr, L"Direct2D / DirectWrite could not be initialised.", L"Double Pendulum", MB_ICONERROR);
        return false;
    }

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc   = &App::wndProc;
    wc.hInstance     = instance;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon         = LoadIconW(nullptr, IDI_APPLICATION);
    wc.lpszClassName = L"DoublePendulumSimulator";
    if (!RegisterClassExW(&wc)) return false;

    // 1440 x 900 DIPs of client area, limited to the work area of the screen.
    const float sysDpi = dpiForWindow(nullptr);
    RECT work{0, 0, 1600, 1000};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int workW = work.right - work.left, workH = work.bottom - work.top;
    RECT wr{0, 0, static_cast<LONG>(1440.0f * sysDpi / 96.0f), static_cast<LONG>(900.0f * sysDpi / 96.0f)};
    AdjustWindowRectEx(&wr, WS_OVERLAPPEDWINDOW, FALSE, 0);
    const int ww = std::min<int>(wr.right - wr.left, workW * 96 / 100);
    const int wh = std::min<int>(wr.bottom - wr.top, workH * 96 / 100);

    hwnd_ = CreateWindowExW(0, wc.lpszClassName, L"Double Pendulum " U_EMDASH L" real-world physics simulator",
                            WS_OVERLAPPEDWINDOW, work.left + (workW - ww) / 2, work.top + (workH - wh) / 2, ww, wh,
                            nullptr, nullptr, instance, this);
    if (!hwnd_) return false;
    useDarkTitleBar(hwnd_);
    DragAcceptFiles(hwnd_, TRUE);  // a policy file dropped on the window runs in agent mode
    loadPreset(0);
    policyPath_ = exeDirectory() + L"policy.ckpt";
    const bool setupFile = policyFile.size() > 8 && _wcsicmp(policyFile.c_str() + policyFile.size() - 8, L".dpsetup") == 0;
    if (setupFile) {  // a set-up named on the command line (or opened from Explorer): start from it
        openSetupFile(policyFile);
    } else if (!policyFile.empty()) {  // a policy named on the command line: start in agent mode, hanging at rest
        openPolicy(policyFile);
        restart(dp::State{});
        setAgent(true);
    }
    loadSettings(showCmd, !policyFile.empty());  // (shows the window, where it was)
    undoQuiet_ = false;  // (what it started with is not to be undone)
    UpdateWindow(hwnd_);
    return true;
}

bool App::createDeviceIndependentResources() {
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), nullptr,
                                 reinterpret_cast<void**>(&d2d_))))
        return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(&dwrite_))))
        return false;

    const D2D1_STROKE_STYLE_PROPERTIES round = D2D1::StrokeStyleProperties(
        D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND);
    if (FAILED(d2d_->CreateStrokeStyle(&round, nullptr, 0, &roundStroke_))) return false;
    const D2D1_STROKE_STYLE_PROPERTIES plot = D2D1::StrokeStyleProperties(
        D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_BEVEL);
    if (FAILED(d2d_->CreateStrokeStyle(&plot, nullptr, 0, &plotStroke_))) return false;
    const D2D1_STROKE_STYLE_PROPERTIES dash = D2D1::StrokeStyleProperties(
        D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_ROUND, 10.0f, D2D1_DASH_STYLE_CUSTOM);
    const float dashes[2] = {4.0f, 3.0f};
    if (FAILED(d2d_->CreateStrokeStyle(&dash, dashes, 2, &dashStroke_))) return false;
    const float eighth = 0.25f * v3d::kPiF * 10.0f / 1.5f;  // an eighth of the ring, in stroke widths
    const float ring[2] = {eighth, eighth};
    if (FAILED(d2d_->CreateStrokeStyle(&dash, ring, 2, &cursorStroke_))) return false;

    struct FontSpec {
        FontId                id;
        float                 size;
        DWRITE_FONT_WEIGHT    weight;
        DWRITE_TEXT_ALIGNMENT align;
    };
    const FontSpec specs[] = {
        {kFontTitle,       20.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING},
        {kFontHeading,     15.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING},
        {kFontSection,     11.0f, DWRITE_FONT_WEIGHT_BOLD,      DWRITE_TEXT_ALIGNMENT_LEADING},
        {kFontBody,        13.0f, DWRITE_FONT_WEIGHT_NORMAL,    DWRITE_TEXT_ALIGNMENT_LEADING},
        {kFontBodyRight,   13.0f, DWRITE_FONT_WEIGHT_NORMAL,    DWRITE_TEXT_ALIGNMENT_TRAILING},
        {kFontKey,         13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING},
        {kFontValue,       13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING},
        {kFontButton,      13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER},
        {kFontSmall,       11.5f, DWRITE_FONT_WEIGHT_NORMAL,    DWRITE_TEXT_ALIGNMENT_LEADING},
        {kFontSmallRight,  11.5f, DWRITE_FONT_WEIGHT_NORMAL,    DWRITE_TEXT_ALIGNMENT_TRAILING},
        {kFontSmallCenter, 11.5f, DWRITE_FONT_WEIGHT_NORMAL,    DWRITE_TEXT_ALIGNMENT_CENTER},
        {kFontBadge,       11.0f, DWRITE_FONT_WEIGHT_BOLD,      DWRITE_TEXT_ALIGNMENT_CENTER},
        {kFontHelp,        13.5f, DWRITE_FONT_WEIGHT_NORMAL,    DWRITE_TEXT_ALIGNMENT_LEADING},
    };
    for (const FontSpec& s : specs) {
        IDWriteTextFormat*& f = font_[s.id];
        if (FAILED(dwrite_->CreateTextFormat(L"Segoe UI", nullptr, s.weight, DWRITE_FONT_STYLE_NORMAL,
                                             DWRITE_FONT_STRETCH_NORMAL, s.size, L"en-us", &f)))
            return false;
        f->SetTextAlignment(s.align);
        f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        fontAlign_[s.id] = s.align;
    }
    font_[kFontHelp]->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    font_[kFontHelp]->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    return true;
}

HRESULT App::createDeviceResources() {
    if (dc_) return S_OK;
    RECT rc;
    GetClientRect(hwnd_, &rc);

    // Direct3D 11 on the graphics card, or on the processor (WARP) if the card has no driver for it.
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
                                        D3D_FEATURE_LEVEL_10_0};
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;  // Direct2D draws with the same device
    HRESULT    hr    = E_FAIL;
    for (const D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
        hr = D3D11CreateDevice(nullptr, type, nullptr, flags, levels, 4, D3D11_SDK_VERSION, &d3d_, nullptr, &d3dContext_);
        if (hr == E_INVALIDARG)  // a Direct3D runtime that does not know feature level 11.1
            hr = D3D11CreateDevice(nullptr, type, nullptr, flags, levels + 1, 3, D3D11_SDK_VERSION, &d3d_, nullptr,
                                   &d3dContext_);
        if (SUCCEEDED(hr)) break;
    }
    if (FAILED(hr)) return hr;

    IDXGIDevice1*  dxgiDevice = nullptr;
    IDXGIAdapter*  adapter    = nullptr;
    IDXGIFactory2* factory    = nullptr;
    hr = d3d_->QueryInterface(__uuidof(IDXGIDevice1), reinterpret_cast<void**>(&dxgiDevice));
    if (SUCCEEDED(hr)) {
        dxgiDevice->SetMaximumFrameLatency(1);  // never queue frames ahead: the least lag behind the mouse
        hr = dxgiDevice->GetAdapter(&adapter);
    }
    if (SUCCEEDED(hr)) hr = adapter->GetParent(__uuidof(IDXGIFactory2), reinterpret_cast<void**>(&factory));
    if (SUCCEEDED(hr)) {
        DXGI_SWAP_CHAIN_DESC1 sd{};
        sd.Width            = static_cast<UINT>(std::max<LONG>(1, rc.right - rc.left));
        sd.Height           = static_cast<UINT>(std::max<LONG>(1, rc.bottom - rc.top));
        sd.Format           = DXGI_FORMAT_B8G8R8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.BufferUsage      = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.Scaling          = DXGI_SCALING_STRETCH;
        sd.AlphaMode        = DXGI_ALPHA_MODE_IGNORE;
        // The flip model where Windows has it (10 and later), else the older blit model.
        for (const DXGI_SWAP_EFFECT effect :
             {DXGI_SWAP_EFFECT_FLIP_DISCARD, DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, DXGI_SWAP_EFFECT_DISCARD}) {
            sd.SwapEffect  = effect;
            sd.BufferCount = effect == DXGI_SWAP_EFFECT_DISCARD ? 1 : 2;
            hr = factory->CreateSwapChainForHwnd(d3d_, hwnd_, &sd, nullptr, nullptr, &swapChain_);
            if (SUCCEEDED(hr)) break;
        }
    }
    if (SUCCEEDED(hr)) factory->MakeWindowAssociation(hwnd_, DXGI_MWA_NO_ALT_ENTER);  // no full screen on Alt+Enter
    if (SUCCEEDED(hr)) hr = d2d_->CreateDevice(dxgiDevice, &d2dDevice_);
    if (SUCCEEDED(hr)) hr = d2dDevice_->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc_);
    if (SUCCEEDED(hr) && FAILED(dc_->QueryInterface(__uuidof(ID2D1DeviceContext1), reinterpret_cast<void**>(&dc1_))))
        dc1_ = nullptr;  // before Windows 8.1: the charts' curves are tessellated every frame
    safeRelease(factory);
    safeRelease(adapter);
    safeRelease(dxgiDevice);
    if (SUCCEEDED(hr)) hr = createTarget();
    if (SUCCEEDED(hr)) {
        dc_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        hr = dc_->CreateSolidColorBrush(hex(0xFFFFFF), &brush_);
    }
    if (SUCCEEDED(hr)) {
        ID2D1GradientStopCollection* stops = nullptr;
        const D2D1_GRADIENT_STOP bg[2] = {{0.0f, hex(theme::kBgTop)}, {1.0f, hex(theme::kBgBottom)}};
        hr = dc_->CreateGradientStopCollection(bg, 2, &stops);
        if (SUCCEEDED(hr))
            hr = dc_->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, 1)), stops, &background_);
        safeRelease(stops);
    }
    if (FAILED(hr)) {
        discardDeviceResources();
        return hr;
    }

    // The 3D view: its shaders, meshes and states. Without it, the rest of the window still works.
    std::string error;
    renderError_.clear();
    if (!renderer_.init(d3d_, d3dContext_, error)) renderError_ = widen(error);
    return S_OK;
}

// Direct2D draws into the swap chain's back buffer through a bitmap that shares its memory.
HRESULT App::createTarget() {
    HRESULT       hr      = swapChain_->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&backBuffer_));
    IDXGISurface* surface = nullptr;
    if (SUCCEEDED(hr)) hr = backBuffer_->QueryInterface(__uuidof(IDXGISurface), reinterpret_cast<void**>(&surface));
    if (SUCCEEDED(hr)) {
        D2D1_BITMAP_PROPERTIES1 bp{};
        bp.pixelFormat   = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE);
        bp.dpiX          = dpi_;
        bp.dpiY          = dpi_;
        bp.bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
        hr = dc_->CreateBitmapFromDxgiSurface(surface, &bp, &target_);
    }
    safeRelease(surface);
    if (SUCCEEDED(hr)) {
        dc_->SetTarget(target_);
        dc_->SetDpi(dpi_, dpi_);
    }
    return hr;
}

void App::discardDeviceResources() {
    renderer_.release();
    safeRelease(staging_);
    safeRelease(gifStaging_);
    mapRelease();
    safeRelease(secBitmap_);
    secRangeDrawn_ = -1.0f;
    safeRelease(retained_);  // (the layers' areas of it: prepareRetained)
    releaseChunk(energyCurves_);
    releaseChunks(phaseChunks_);
    safeRelease(dc1_);
    safeRelease(background_);
    safeRelease(brush_);
    if (dc_) dc_->SetTarget(nullptr);
    safeRelease(target_);
    safeRelease(dc_);
    safeRelease(d2dDevice_);
    safeRelease(backBuffer_);
    safeRelease(swapChain_);
    if (d3dContext_) {
        d3dContext_->ClearState();
        d3dContext_->Flush();
    }
    safeRelease(d3dContext_);
    safeRelease(d3d_);
}

// ---- Window messages ---------------------------------------------------------------------------
LRESULT CALLBACK App::wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    App* app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
        app->hwnd_ = hwnd;
        app->winDpi_ = app->dpi_ = dpiForWindow(hwnd);
    }
    return app ? app->handleMessage(hwnd, msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT App::handleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    const float toDip = 96.0f / dpi_;
    switch (msg) {
    case WM_SIZE:
        minimized_ = (wp == SIZE_MINIMIZED);
        onResize();
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO* mmi        = reinterpret_cast<MINMAXINFO*>(lp);
        mmi->ptMinTrackSize.x = static_cast<LONG>(960.0f * winDpi_ / 96.0f);
        mmi->ptMinTrackSize.y = static_cast<LONG>(620.0f * winDpi_ / 96.0f);
        return 0;
    }
    case WM_DPICHANGED: {  // the new size comes with WM_SIZE, which also gives Direct2D the new DPI
        winDpi_ = dpi_ = static_cast<float>(HIWORD(wp));  // (onResize applies the text size)
        const RECT* r = reinterpret_cast<const RECT*>(lp);
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        onResize();
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        render(0.0);
        return 0;
    }
    case WM_ENTERSIZEMOVE:  // keep animating inside the modal move/resize loop
        SetTimer(hwnd, 1, 10, nullptr);
        return 0;
    case WM_EXITSIZEMOVE:
        KillTimer(hwnd, 1);
        return 0;
    case WM_TIMER:  // 1: the modal move/resize loop; 2: a tooltip or a note is due; 3: the caret blinks; 4: a notice ends
        if (wp == 1) frame();
        else if (wp == 2 || wp == 4) KillTimer(hwnd, wp);  // (the message itself wakes the main loop, which draws a frame)
        return 0;
    case WM_CHAR:
        typingChar(static_cast<wchar_t>(wp));
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        onMouseDown(static_cast<float>(GET_X_LPARAM(lp)) * toDip, static_cast<float>(GET_Y_LPARAM(lp)) * toDip,
                    msg == WM_LBUTTONDBLCLK);
        return 0;
    case WM_MOUSEMOVE:
        onMouseMove(static_cast<float>(GET_X_LPARAM(lp)) * toDip, static_cast<float>(GET_Y_LPARAM(lp)) * toDip);
        return 0;
    case WM_LBUTTONUP:
        onMouseUp(static_cast<float>(GET_X_LPARAM(lp)) * toDip, static_cast<float>(GET_Y_LPARAM(lp)) * toDip);
        return 0;
    case WM_MBUTTONDOWN:
    case WM_MBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONDBLCLK:
    case WM_MBUTTONUP:
    case WM_RBUTTONUP: {
        const bool down = msg != WM_MBUTTONUP && msg != WM_RBUTTONUP;
        const bool middle = msg == WM_MBUTTONDOWN || msg == WM_MBUTTONDBLCLK || msg == WM_MBUTTONUP;
        onNavButton(middle ? 2 : 3, down, static_cast<float>(GET_X_LPARAM(lp)) * toDip,
                    static_cast<float>(GET_Y_LPARAM(lp)) * toDip);
        return 0;
    }
    case WM_MOUSEWHEEL: {
        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd, &pt);
        onWheel(static_cast<float>(pt.x) * toDip, static_cast<float>(pt.y) * toDip,
                static_cast<double>(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA, GET_KEYSTATE_WPARAM(wp));
        return 0;
    }
    case WM_MOUSELEAVE:
        tipItem_       = -1;
        trackingMouse_ = false;
        mouseInside_   = false;
        hoverBall_     = 0;
        hoverSlider_   = -1;
        hoverButton_   = -1;
        hoverGizmo_    = -1;
        return 0;
    case WM_CAPTURECHANGED:
        onCaptureLost();
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            SetCursor(LoadCursorW(nullptr, cursorShape()));
            return TRUE;
        }
        break;
    case WM_KEYDOWN:
        onKey(wp, lp);
        return 0;
    case WM_SYSCOMMAND:  // Alt pressed and released alone (Alt+drag orbits): don't enter the window menu
        if ((wp & 0xFFF0) == SC_KEYMENU && lp == 0) return 0;
        break;
    case WM_DROPFILES: {
        HDROP        drop = reinterpret_cast<HDROP>(wp);
        const UINT   n    = DragQueryFileW(drop, 0, nullptr, 0);
        std::wstring file(n, L'\0');
        if (n > 0) DragQueryFileW(drop, 0, &file[0], n + 1);
        DragFinish(drop);
        if (file.size() > 8 && _wcsicmp(file.c_str() + file.size() - 8, L".dpsetup") == 0) {
            openSetupFile(file);
        } else if (!file.empty()) {
            openPolicy(file);
            setAgent(true);
        }
        return 0;
    }
    case kMsgGifSaved:
        gifSaved(wp != 0, reinterpret_cast<std::wstring*>(lp));
        return 0;
    case WM_ENDSESSION:  // Windows is shutting down or signing out: the window may get no WM_DESTROY
        if (wp) saveSettings();
        return 0;
    case WM_DESTROY:
        saveSettings();
        if (gifThread_.joinable()) gifThread_.join();  // a GIF being written is finished first
        KillTimer(hwnd, 1);
        discardDeviceResources();
        PostQuitMessage(0);
        return 0;
    case WM_NCDESTROY:
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        hwnd_ = nullptr;
        break;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void App::onResize() {
    if (!hwnd_) return;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    const LONG w = rc.right - rc.left, h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;
    // Larger text, as far as the window keeps the layout's least room (960 x 620 DIPs).
    const float room = std::max(1.0f, std::min(static_cast<float>(w) * 96.0f / winDpi_ / 960.0f, static_cast<float>(h) * 96.0f / winDpi_ / 620.0f));
    const float dpi  = winDpi_ * std::min(textSize_, room);
    if (dpi != dpi_) {
        dpi_      = dpi;
        relayout_ = true;
        if (dc_) dc_->SetDpi(dpi_, dpi_);
    }
    clientW_ = static_cast<float>(w) * 96.0f / dpi_;
    clientH_ = static_cast<float>(h) * 96.0f / dpi_;
    if (swapChain_) {  // the buffers can only be resized once nothing refers to them
        dc_->SetTarget(nullptr);
        safeRelease(target_);
        safeRelease(backBuffer_);
        d3dContext_->ClearState();
        d3dContext_->Flush();
        HRESULT hr = swapChain_->ResizeBuffers(0, static_cast<UINT>(w), static_cast<UINT>(h), DXGI_FORMAT_UNKNOWN, 0);
        if (SUCCEEDED(hr)) hr = createTarget();
        if (FAILED(hr)) discardDeviceResources();
    }
}

void App::computeLayout() {
    // Edges on whole pixels: the 3D view fills the canvas exactly, and Direct2D draws the rest around it.
    const float s    = dpi_ / 96.0f;
    auto        snap = [s](float v) { return std::round(v * s) / s; };
    // Folded sections leave room for larger text, but the panel grows at most a tenth wider, so as not
    // to take much from the 3D view.
    // (Larger text: the panel as at 100%, scaled up with the rest, and scrolling if it no longer fits.)
    const float fitH = clientH_ * dpi_ / winDpi_;
    panelScale_ = std::clamp(std::min(fitH / panelContentH_, 1.1f * fitH / panelFullH_), 0.55f, 1.0f);
    panelScroll_ = std::clamp(panelScroll_, 0.0f, panelMaxScroll());
    relayout_   = false;
    if (focus_) {  // the 3D view alone, across the whole window
        canvas_     = D2D1::RectF(0.0f, 0.0f, clientW_, clientH_);
        panel_      = D2D1::RectF(clientW_, 0.0f, clientW_, clientH_);
        energyRect_ = phaseRect_ = D2D1::RectF(0.0f, clientH_, 0.0f, clientH_);
        return;
    }
    const float panelW = kPanelWidth * panelScale_;
    panel_  = D2D1::RectF(snap(clientW_ - panelW), 0.0f, clientW_, clientH_);
    const float stripH = std::clamp(clientH_ * 0.25f, 150.0f, 250.0f);
    canvas_ = D2D1::RectF(0.0f, 0.0f, panel_.left, snap(clientH_ - stripH));
    const float pad = 12.0f, top = canvas_.bottom, bottom = clientH_ - pad, side = bottom - top;
    phaseRect_  = D2D1::RectF(panel_.left - pad - side, top, panel_.left - pad, bottom);
    energyRect_ = D2D1::RectF(pad, top, phaseRect_.left - pad, bottom);
}

// ---- Main loop -----------------------------------------------------------------------------------
void App::frame() {
    PROFILE(gProfile.mark(Profile::kWait));
    const double now = nowSeconds();
    double       dt  = lastFrame_ > 0.0 ? std::min(now - lastFrame_, 0.25) : 0.0;
    lastFrame_ = now;
    if (!hwnd_ || minimized_) return;  // nothing to show: the simulation waits
    if (waited_) {  // woken by input after idling: step one normal frame, not the whole wait
        waited_ = false;
        dt      = std::min(dt, 1.0 / 60.0);
    } else if (dt > 0.0) {
        fps_ = fps_ > 0.0 ? fps_ + (1.0 / dt - fps_) * 0.05 : 1.0 / dt;
    }
    if (agentOn_) pollPolicy(false);
    scrollScrub(dt);
    advance(dt);
    sectionTrack();
    if (poincare_ && !focus_) sectionCompute();
    if (replay_)  // the energy chart keeps the moment shown in sight
        chartEnd_ = std::clamp(chartEnd_, std::max(sim_.time(), kEnergyWindow), sim_.time() + kEnergyWindow);
    updateHover();
    PROFILE(gProfile.mark(Profile::kSim));
    render(dt);
}

// Between frames: give the CPU back when there is nothing new to show.
void App::idle() {
    if (minimized_ || (!occluded_ && !animating())) {  // nothing will change until there is input
        waited_ = true;
        WaitMessage();
    } else if (occluded_) {  // hidden: Present does not wait for the display, so don't spin
        Sleep(30);
    } else if (nowSeconds() - lastFrame_ < 0.002) {  // Present did not wait for v-sync (remote desktop, ...)
        Sleep(1);
    }
}

// True while the picture changes without input: the simulation is running or a view is easing.
bool App::animating() const {
    if (!dc_) return true;  // device resources are being recreated
    if (!paused_ && dragBall_ == 0 && !sim_.diverged()) return true;
    return scrubbing_ || viewMoving() || energyTop_ != energyTarget_ || gifRecording_ || relayout_ ||
           (mapOpen_ && !mapDone_ && !mapFailed_) || (poincare_ && !focus_ && !agentOn_ && !secDone_);  // (scrubbing: the chart may scroll)
}

void App::render(double dt) {
    if (!hwnd_ || minimized_) return;
    if (FAILED(createDeviceResources())) return;
    if (occluded_) {  // hidden (the screen is locked, ...): only check whether it shows again
        if (swapChain_->Present(0, DXGI_PRESENT_TEST) == DXGI_STATUS_OCCLUDED) return;
        occluded_ = false;
    }
    computeLayout();
    updateCamera(dt);
    if (pictureWanted_) {  // a picture shows the window without what the mouse is over
        hoverSlider_ = hoverButton_ = hoverGizmo_ = -1;
        hoverBall_                              = 0;
        hoverChart_                             = false;
        tipItem_                                = -1;
    }
    const bool world = drawWorld();  // the 3D view, straight into the back buffer
    PROFILE(gProfile.mark(Profile::kWorld));

    prepareRetained();
    dc_->BeginDraw();
    dc_->SetTransform(D2D1::Matrix3x2F::Identity());
    background_->SetStartPoint(D2D1::Point2F(0.0f, 0.0f));
    background_->SetEndPoint(D2D1::Point2F(0.0f, clientH_));
    if (!world) fillRect(canvas_, hex(theme::kViewBottom));
    drawCanvas();
    PROFILE(dc_->Flush(); gProfile.mark(Profile::kOverlay));
    if (!focus_) {
        dc_->FillRectangle(D2D1::RectF(0.0f, canvas_.bottom, panel_.left, clientH_), background_);
        drawEnergyChart(energyRect_);
        PROFILE(dc_->Flush(); gProfile.mark(Profile::kEnergy));
        drawPhasePlot(phaseRect_);
        PROFILE(dc_->Flush(); gProfile.mark(Profile::kPhase));
        drawPanel();
        if (!pictureWanted_ && !gifRecording_) drawTooltip();  // (a tooltip's card is over the 3D view)
        PROFILE(dc_->Flush(); gProfile.mark(Profile::kPanel));
    }
    if (mapOpen_) {
        mapUpdate(dt);
        drawMap();
    }
    if (showHelp_) drawHelp();
    if (!pictureWanted_ && !gifRecording_) drawNotice();

    HRESULT hr = dc_->EndDraw();
    PROFILE(gProfile.mark(Profile::kEndDraw));
    if (SUCCEEDED(hr) && pictureWanted_) {
        pictureWanted_ = false;
        savePicture();
    }
    if (SUCCEEDED(hr) && gifRecording_) captureGifFrame();
    if (SUCCEEDED(hr)) {
        hr = swapChain_->Present(1, 0);  // waits for the display's next refresh
        if (hr == DXGI_STATUS_OCCLUDED) occluded_ = true;
    }
    PROFILE(gProfile.mark(Profile::kPresent); gProfile.endFrame(nowSeconds()));
    if (FAILED(hr)) discardDeviceResources();  // the device was lost (driver update, ...): made again next frame
    if (++frameCounter_ % 16 == 0) trimTextCache(false);
}

// ---- Simulation control --------------------------------------------------------------------------
void App::loadPreset(int index) {
    pushUndo(std::wstring(kPresets[index].name) + L" preset", true);
    if (agentOn_) setAgent(false);  // presets show the free pendulum
    preset_ = index;
    setupTitle_.clear();
    const Preset& pr = kPresets[index];
    dp::Params p;
    p.arm[0].length  = pr.L1;
    p.arm[1].length  = pr.L2;
    p.arm[0].bobMass = pr.ball1;
    p.arm[1].bobMass = pr.ball2;
    p.arm[0].rodMass = pr.rod1;
    p.arm[1].rodMass = pr.rod2;
    p.gravity        = pr.gravity;
    p.jointFriction  = pr.friction;
    p.airDensity     = pr.air;
    dp::applyRealMaterials(p);
    params_ = presetParams_ = p;
    sim_.setParams(p);

    dp::State s;
    s.th1 = pr.th1 * kPi / 180.0;
    s.th2 = pr.normalMode ? s.th1 * dp::normalModes(sim_.model()).shape[0] : pr.th2 * kPi / 180.0;
    initial_ = s;
    restart(s);
}

void App::restart(const dp::State& s) {
    sim_.reset(s);
    log_.clear();
    steps_ = 0;
    poseHistory_.clear();
    trackTime_         = -1.0;  // follow it from where it starts, also while paused
    frameEnergyNew_    = true;
    accumulator_       = 0.0;
    agentNextControl_  = 0.0;  // the agent decides afresh at once
    agentUprightSince_ = -1.0;
    lqrOn_             = false;
    lqrHold_           = 0.0;
    clearHistory();
    record(true);
}

void App::advance(double realDt) {
    if (paused_ || dragBall_ != 0 || sim_.diverged() || realDt <= 0.0) {
        accumulator_ = 0.0;
        return;
    }
    accumulator_ += std::min(realDt, 0.1) * timeScale_;
    const double start = nowSeconds();
    int steps = 0;
    while (accumulator_ >= sim_.timeStep()) {  // (a replay may change the time step as it was changed)
        const double h = sim_.timeStep();
        if (!stepOnce()) {  // numerical blow-up: the panel and canvas report it
            accumulator_ = 0.0;
            break;
        }
        accumulator_ -= h;
        // Never spend more than ~25 ms per frame on physics; drop the backlog instead.
        if ((++steps & 255) == 0 && nowSeconds() - start > 0.025) {
            accumulator_ = 0.0;
            break;
        }
    }
}

// Steps on by about `seconds` of simulated time (at least one step), and pauses.
void App::singleStep(double seconds) {
    paused_      = true;
    accumulator_ = 0.0;
    const double end = sim_.time() + seconds;
    do {
        if (!stepOnce()) break;
    } while (sim_.time() + 0.5 * sim_.timeStep() <= end);
}

// One time step: the agent decides if it is due, then the physics moves on. A live run is recorded.
// A replay goes on as the run went before: at each snapshot ahead it takes that over, so that what
// was changed there (a parameter, the integrator, the motors) is changed again, and after the last one
// it is live.
bool App::stepOnce() {
    if (chaos_) syncTwins();
    const double h = sim_.timeStep();
    controlMotors();
    if (!sim_.step()) return false;
    if (chaos_) stepTwins(h);
    ++steps_;
    if (!replay_) {
        record(false);
    } else if (nextSnap_ < snaps_.size() && snaps_[nextSnap_].step <= steps_) {
#ifdef DP_REPLAY_CHECK  // test builds: the replay must arrive at each snapshot exactly
        const Snapshot&  ahead = snaps_[nextSnap_];
        const dp::State &a = sim_.state(), &b = ahead.sim.state();
        ++gReplayChecks;
        if (ahead.step != steps_ || sim_.time() != ahead.t || a.th1 != b.th1 || a.th2 != b.th2 || a.w1 != b.w1 ||
            a.w2 != b.w2 || a.dissipated != b.dissipated || sim_.flips(0) != ahead.sim.flips(0) ||
            sim_.flips(1) != ahead.sim.flips(1) || sim_.motorWork() != ahead.sim.motorWork())
            ++gReplayMisses;
#endif
        load(snaps_[nextSnap_]);
        if (++nextSnap_ == snaps_.size()) replay_ = false;
    }
    if (chaos_) twinMain_ = sim_.state();  // (a replay's snapshot is the very state it stepped to)
    return true;
}

// ---- Poincare section -----------------------------------------------------------------------------------
// Each frame: the section is of the motion from where the pendulum was last put: it starts afresh
// after a restart, a drag or an opened set-up (the pendulum moved without time going on), or with other
// parameters, integrator or step (other motion). A rewind keeps it: the run replays exactly.
void App::sectionTrack() {
    const dp::State& s = sim_.state();
    const double     t = sim_.time();
    const bool moved = s.th1 != secLast_.th1 || s.th2 != secLast_.th2 || s.w1 != secLast_.w1 || s.w2 != secLast_.w2;
    if (!secSeeded_ || std::memcmp(&sim_.params(), &secParams_, sizeof(dp::Params)) != 0 || sim_.integrator() != secMethod_ ||
        sim_.timeStep() != secStep_ || (moved && (t == secLastT_ || (t == 0.0 && secLastT_ > 0.0)))) {
        secSeeded_ = false;  // (sectionCompute seeds the copy when it is wanted)
        secParams_ = sim_.params();
        secMethod_ = sim_.integrator();
        secStep_   = sim_.timeStep();
        section_.clear();
    }
    secLast_  = s;
    secLastT_ = t;
}

// Steps the copy on for about 2.5 ms, noting where arm 1 swings forward through straight down:
// a dot at arm 2's angle and angular velocity then, found between the two states (linearly).
void App::sectionCompute() {
    if (agentOn_) return;  // (the motors respond to the moment: no copy can run ahead)
    if (!secSeeded_) {
        secSim_    = sim_;
        secSim_.setDrive(dp::Drive{});
        secSeeded_ = true;
        secDone_   = false;
    }
    if (secDone_) return;
    const double start = nowSeconds();
    for (int k = 1;; ++k) {
        const dp::State before = secSim_.state();
        const double    t0     = secSim_.time();
        if (!secSim_.step() || secSim_.time() >= kSectionLength || section_.size() >= kSectionMost) {
            secDone_ = true;
            return;
        }
        const dp::State& st = secSim_.state();
        const double     a = wrapAngle(before.th1), b = a + (st.th1 - before.th1);
        if (a < 0.0 && b >= 0.0 && st.w1 > 0.0) {
            const double f = -a / (b - a);
            section_.push_back({t0 + f * (secSim_.time() - t0), static_cast<float>(wrapAngle(before.th2 + f * (st.th2 - before.th2))),
                                static_cast<float>(before.w2 + f * (st.w2 - before.w2))});
        }
        if ((k & 255) == 0 && nowSeconds() - start > 0.0025) return;
    }
}

// The dots, kept in a bitmap of the plot's pixels: those of new crossings are added as they come;
// it is drawn again when the plot's size or scale changes, or after a rewind.
void App::drawSectionPlot(const D2D1_RECT_F& plot) {
    const float s = dpi_ / 96.0f;
    const int   w = std::max(8, static_cast<int>(std::lround((plot.right - plot.left) * s)));
    const int   h = std::max(8, static_cast<int>(std::lround((plot.bottom - plot.top) * s)));
    const size_t n = section_.size();
    // The scale: the largest angular velocity, rounded up to a nice number.
    float most = 1.0f;
    for (size_t i = 0; i < n; ++i) most = std::max(most, std::fabs(section_[i].w2));
    secRange_ = static_cast<float>(niceStep(most * 1.05));
    if (!secBitmap_ || w != secW_ || h != secH_) {
        safeRelease(secBitmap_);
        secW_ = w;
        secH_ = h;
        dc_->CreateBitmap(D2D1::SizeU(static_cast<UINT32>(w), static_cast<UINT32>(h)), nullptr, 0,
                          D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dpi_, dpi_),
                          &secBitmap_);
        secRangeDrawn_ = -1.0f;
    }
    if (!secBitmap_) return;
    const size_t px = static_cast<size_t>(w) * h;
    bool         changed = false;
    if (secRangeDrawn_ != secRange_ || n < secDrawn_ || secHits_.size() != px) {  // from the start
        secHits_.assign(px, 0);
        secPixels_.assign(px, 0);
        secDrawn_      = 0;
        secRangeDrawn_ = secRange_;
        changed        = true;
    }
    const float  r = static_cast<float>(theme::kPhase >> 16 & 0xFF) / 255.0f, g = static_cast<float>(theme::kPhase >> 8 & 0xFF) / 255.0f,
                 b = static_cast<float>(theme::kPhase & 0xFF) / 255.0f;
    for (size_t i = secDrawn_; i < n; ++i) {
        const SectionPoint& q = section_[i];
        const int x = static_cast<int>((q.a2 / kPi + 1.0) * 0.5 * w);
        const int y = static_cast<int>((1.0f - q.w2 / secRange_) * 0.5f * static_cast<float>(h));
        if (x < 0 || x >= w || y < 0 || y >= h) continue;
        const size_t k = static_cast<size_t>(y) * w + x;
        if (secHits_[k] < 1000) ++secHits_[k];
        // More dots in a pixel, brighter: from faint to white.
        const float a = std::min(1.0f, 0.55f + 0.15f * static_cast<float>(secHits_[k] - 1));
        const float l = std::min(1.0f, 0.1f * static_cast<float>(secHits_[k] - 1));
        const auto  ch = [&](float c) { return static_cast<uint32_t>((c + (1.0f - c) * l) * a * 255.0f + 0.5f); };
        secPixels_[k] = (static_cast<uint32_t>(a * 255.0f + 0.5f) << 24) | (ch(r) << 16) | (ch(g) << 8) | ch(b);
        changed       = true;
    }
    secDrawn_ = n;
    if (changed) secBitmap_->CopyFromMemory(nullptr, secPixels_.data(), static_cast<UINT32>(w) * 4);
    dc_->DrawBitmap(secBitmap_, plot, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
}

// ---- Chaos: copies started a hair apart -----------------------------------------------------------------
void App::seedTwins() {
    const dp::State& s = sim_.state();
    for (int k = 0; k < kTwins; ++k) {
        twins_[k] = s;
        twins_[k].th2 += (k + 1) * kTwinNudge;
        twinOk_[k] = true;
        twinTrail_[k].clear();
    }
    twinMain_    = s;
    twinStart_   = sim_.time();
    twinApart_   = -1.0;
    lastSpreadT_ = lastTwinTrailT_ = -1.0;
    spread_.clear();
    twinsSeeded_ = true;
    sampleTwins();
}

void App::syncTwins() {
    const dp::State& s = sim_.state();
    if (!twinsSeeded_ || s.th1 != twinMain_.th1 || s.th2 != twinMain_.th2 || s.w1 != twinMain_.w1 || s.w2 != twinMain_.w2)
        seedTwins();
}

// One step of the copies, with the pendulum's own parameters, integrator and step.
void App::stepTwins(double h) {
    for (int k = 0; k < kTwins; ++k) {
        if (!twinOk_[k]) continue;
        dp::step(sim_.model(), twins_[k], h, sim_.integrator());
        if (!dp::isFinite(twins_[k]) || std::fabs(twins_[k].w1) > 1e4 || std::fabs(twins_[k].w2) > 1e4) twinOk_[k] = false;
    }
    sampleTwins();
}

double App::twinSpread() const {
    const dp::State& s   = sim_.state();
    double           most = 0.0;
    for (int k = 0; k < kTwins; ++k)
        if (twinOk_[k])
            most = std::max({most, std::fabs(wrapAngle(twins_[k].th1 - s.th1)), std::fabs(wrapAngle(twins_[k].th2 - s.th2))});
    return most * 180.0 / kPi;
}

// The spread every 20 ms of simulated time (the last 60 s), and ball 2 of each copy for its trail.
void App::sampleTwins() {
    const double t = sim_.time();
    if (lastSpreadT_ < 0.0 || t - lastSpreadT_ >= 0.02 - 1e-9) {
        const double d = twinSpread();
        spread_.push_back({static_cast<float>(t - twinStart_), static_cast<float>(d)});
        if (spread_.size() > 3000) spread_.erase(spread_.begin(), spread_.begin() + 500);
        if (twinApart_ < 0.0 && d >= 1.0) twinApart_ = t - twinStart_;
        lastSpreadT_ = t;
    }
    if (lastTwinTrailT_ < 0.0 || t - lastTwinTrailT_ >= kTrailDt - 1e-9) {
        for (int k = 0; k < kTwins; ++k) {
            if (!twinOk_[k]) continue;
            const dp::Kinematics q = dp::kinematics(sim_.model(), twins_[k]);
            std::vector<TwinPoint>& tr = twinTrail_[k];
            tr.push_back({t, static_cast<float>(q.tip.x), static_cast<float>(q.tip.y)});
            size_t old = 0;
            while (old < tr.size() && tr[old].t < t - 1.5) ++old;
            if (old > 64) tr.erase(tr.begin(), tr.begin() + static_cast<std::ptrdiff_t>(old));
        }
        lastTwinTrailT_ = t;
    }
}

// How fast the copies part: a straight line fitted to log10 of the spread against time, over its
// last climb from below 0.01 degree to 1 degree (before that, the gap only wobbles about as the arms
// swing; after it, the copies are simply elsewhere). Its slope gives the time for a tenfold growth: ln 10 over the pendulum's
// largest Lyapunov exponent.
double App::twinTenfold() const {
    if (twinApart_ < 0.0) return 0.0;
    float from = -1.0f;  // the last moment below 0.01 degree
    for (const SpreadPoint& q : spread_) {
        if (q.t > twinApart_) break;
        if (q.degrees < 0.01f) from = q.t;
    }
    if (from < 0.0f) return 0.0;  // (it started wider, or the start has scrolled away)
    double n = 0.0, st = 0.0, sy = 0.0, stt = 0.0, sty = 0.0;
    for (const SpreadPoint& q : spread_) {
        if (q.t > twinApart_) break;
        if (q.t < from) continue;
        const double y = std::log10(static_cast<double>(q.degrees));
        n += 1.0;
        st += q.t;
        sy += y;
        stt += static_cast<double>(q.t) * q.t;
        sty += q.t * y;
    }
    const double den = n * stt - st * st;
    if (n < 5.0 || den <= 0.0) return 0.0;
    const double slope = (n * sty - st * sy) / den;  // decades per second
    return slope > 1e-3 ? 1.0 / slope : 0.0;
}

// The card at the top left: how far apart the copies are, on a log scale, over time.
void App::drawChaosCard(float x, float& y) {
    const float w = 340.0f, plotH = 64.0f;
    const D2D1_RECT_F card = D2D1::RectF(x - 8.0f, y, x - 8.0f + w, y + 46.0f + plotH + 22.0f);
    fillRound(card, 8.0f, hex(theme::kSurface, 0.72f));
    strokeRound(card, 8.0f, hex(theme::kInk, 0.08f));
    float ty = y + 6.0f;
    text(wfmt(L"Chaos: %d copies, ball 2 started 0.001" U_DEG U_ENDASH L"0.008" U_DEG L" off", kTwins),
         D2D1::RectF(x, ty, card.right - 8.0f, ty + 18.0f), kFontSmall, hex(theme::kViewText));
    ty += 18.0f;
    const double d = twinSpread(), t = sim_.time() - twinStart_;
    auto deg = [](double v) {
        return v < 0.01 ? wfmt(L"%.4f" U_DEG, v) : v < 1.0 ? wfmt(L"%.3f" U_DEG, v) : v < 10.0 ? wfmt(L"%.1f" U_DEG, v) : wfmt(L"%.0f" U_DEG, v);
    };
    std::wstring now = L"Up to " + deg(d) + L" apart";
    if (twinApart_ >= 0.0) {
        now += wfmt(L"  " U_DOT L"  within 1" U_DEG L" for %.1f s", twinApart_);
        if (const double ten = twinTenfold(); ten > 0.0) now += wfmt(L"  " U_DOT L"  " U_TIMES L"10 every %.2f s", ten);
    } else if (t > 0.0) {
        now += wfmt(L" after %.1f s", t);
    }
    liveText(now, D2D1::RectF(x, ty, card.right - 8.0f, ty + 18.0f), kFontSmall, hex(twinApart_ >= 0.0 ? theme::kWarn : theme::kGood));
    ty += 22.0f;
    // The plot: 0.001 to 180 degrees, log scale; time from the start, at least 10 s across (then all of it).
    const D2D1_RECT_F plot = D2D1::RectF(x + 34.0f, ty, card.right - 10.0f, ty + plotH);
    const float lo = -3.0f, hi = std::log10(180.0f);
    auto py = [&](float degrees) {
        const float v = std::clamp(std::log10(std::max(degrees, 1e-4f)), lo, hi);
        return plot.bottom - (v - lo) / (hi - lo) * (plot.bottom - plot.top);
    };
    static const struct { float v; const wchar_t* label; } kTicks[4] = {{0.001f, L"0.001" U_DEG}, {0.1f, L"0.1" U_DEG}, {1.0f, L"1" U_DEG}, {180.0f, L"180" U_DEG}};
    for (const auto& tk : kTicks) {
        const float yy = py(tk.v);
        line(D2D1::Point2F(plot.left, yy), D2D1::Point2F(plot.right, yy), hex(theme::kInk, tk.v == 1.0f ? 0.22f : 0.08f), 1.0f);
        text(tk.label, D2D1::RectF(x - 6.0f, yy - 8.0f, plot.left - 4.0f, yy + 8.0f), kFontSmallRight, hex(theme::kViewText, 0.7f));
    }
    const float span = static_cast<float>(std::max(10.0, t));
    text(wfmt(L"%.0f s", span), D2D1::RectF(plot.right - 60.0f, plot.bottom + 2.0f, plot.right, plot.bottom + 18.0f), kFontSmallRight,
         hex(theme::kViewText, 0.7f));
    text(L"0", D2D1::RectF(plot.left, plot.bottom + 2.0f, plot.left + 30.0f, plot.bottom + 18.0f), kFontSmall, hex(theme::kViewText, 0.7f));
    live_ = true;
    const float  t0   = spread_.empty() ? 0.0f : spread_.front().t;
    const float  from = std::max(0.0f, span - (span > 60.0f ? 60.0f : span));
    const size_t n    = spread_.size(), every = std::max<size_t>(1, n / 300);
    D2D1_POINT_2F prev{};
    bool          have = false;
    for (size_t i = 0; i < n; i += every) {
        const SpreadPoint& q = spread_[i];
        if (q.t < from || q.t < t0) continue;
        const D2D1_POINT_2F pt = D2D1::Point2F(plot.left + (q.t - from) / (span - from) * (plot.right - plot.left), py(q.degrees));
        if (have) line(prev, pt, hex(q.degrees >= 1.0f ? theme::kWarn : theme::kGood), 1.6f);
        prev = pt;
        have = true;
    }
    live_ = false;
    y = card.bottom + 6.0f;
}

void App::record(bool force) {
    const double     t = sim_.time();
    const dp::State& s = sim_.state();
    if (force || t - lastSnapT_ >= kSnapDt - 1e-9) snapshot();
    if (force || t - lastTrailT_ >= kTrailDt) {
        const dp::Kinematics k = dp::kinematics(sim_.model(), s);
        trail_.push({t, static_cast<float>(k.tip.x), static_cast<float>(k.tip.y), static_cast<float>(wrapAngle(s.th1)),
                     static_cast<float>(wrapAngle(s.th2)), static_cast<float>(std::hypot(k.jointVel.x, k.jointVel.y)),
                     static_cast<float>(std::hypot(k.tipVel.x, k.tipVel.y))});
        lastTrailT_ = t;
    }
    if (force || t - lastEnergyT_ >= kEnergyDt) {
        const dp::Energy e = sim_.energy();
        energy_.push({t, static_cast<float>(e.kinetic), static_cast<float>(e.potential), static_cast<float>(e.total()),
                      static_cast<float>(e.total() + s.dissipated - sim_.motorWork())});
        lastEnergyT_ = t;
    }
    if (force || log_.empty() || t - log_.back().t >= kLogDt - 1e-9) {
        while (!log_.empty() && log_.back().t >= t - 1e-9) log_.pop_back();  // (after a rewind, the run went otherwise)
        const dp::Kinematics k = dp::kinematics(sim_.model(), s);
        const dp::Energy     e = sim_.energy();
        const dp::Drive&     d = sim_.drive();
        log_.push_back({t, s.th1, s.th2, s.w1, s.w2, static_cast<float>(k.joint.x), static_cast<float>(k.joint.y),
                        static_cast<float>(k.tip.x), static_cast<float>(k.tip.y), static_cast<float>(std::hypot(k.jointVel.x, k.jointVel.y)),
                        static_cast<float>(std::hypot(k.tipVel.x, k.tipVel.y)), static_cast<float>(e.kinetic),
                        static_cast<float>(e.potential), static_cast<float>(s.dissipated), static_cast<float>(sim_.motorWork()),
                        static_cast<float>(d.shoulder), static_cast<float>(d.elbow)});
        if (log_.size() > kLogMostRows + 6000) log_.erase(log_.begin(), log_.begin() + 6000);
    }
    if (force || t - lastPhaseT_ >= kPhaseDt) {
        phase_.push({t, static_cast<float>(wrapAngle(s.th1)), static_cast<float>(wrapAngle(s.th2))});
        lastPhaseT_ = t;
    }
}

// The arms' angles at time t (up to the moment shown), from the trail's samples; false before them.
bool App::poseAt(double t, double& th1, double& th2) const {
    const double now = sim_.time();
    if (t > now || trail_.empty() || t < std::max(trail_[0].t, trailFrom_)) return false;
    const size_t end = countUpTo(trail_, now), i = countUpTo(trail_, t);
    if (i == 0) return false;
    const TrailPoint& a = trail_[i - 1];
    double tb, b1, b2;  // the next sample, or the state shown
    if (i < end) {
        tb = trail_[i].t;
        b1 = trail_[i].th1;
        b2 = trail_[i].th2;
    } else {
        tb = now;
        b1 = sim_.state().th1;
        b2 = sim_.state().th2;
    }
    const double f = tb > a.t ? std::clamp((t - a.t) / (tb - a.t), 0.0, 1.0) : 1.0;
    th1 = a.th1 + f * std::remainder(b1 - a.th1, 2.0 * kPi);  // the short way round
    th2 = a.th2 + f * std::remainder(b2 - a.th2, 2.0 * kPi);
    return true;
}

void App::clearHistory() {
    trail_.clear();
    energy_.clear();
    phase_.clear();
    snaps_.clear();
    replay_    = false;  // the run goes on live from where it is shown
    trailFrom_ = -1.0;
    energyTop_ = 0.0;
}

// ---- Rewind ----------------------------------------------------------------------------------------
// Snapshots of the last minute of the run let it be shown as it was at any moment since, and go on
// from there exactly as it went before: the simulation is deterministic.

// Keeps the run as it is now, to rewind to (in place of a snapshot of the same step: what was
// changed since).
void App::snapshot() {
    Snapshot s;
    s.t    = sim_.time();
    s.step = steps_;
    s.sim  = sim_;
    std::copy(agentAction_, agentAction_ + rl::kMaxAct, s.action);
    s.nextControl  = agentNextControl_;
    s.uprightSince = agentUprightSince_;
    s.lqrHold      = lqrHold_;
    s.agentOn      = agentOn_;
    s.lqrOn        = lqrOn_;
    s.trailFrom    = trailFrom_;
    if (!snaps_.empty() && snaps_.back().step == steps_) snaps_.back() = s;
    else snaps_.push(s);
    lastSnapT_ = s.t;
}

// Puts the run back as it was at snapshot s: the sliders show its parameters.
void App::load(const Snapshot& s) {
    bool same = agentOn_ == s.agentOn;
    for (int id = kGravity; id <= kAir && same; ++id) same = readParam(params_, id) == readParam(s.sim.params(), id);
    if (!same) frameEnergyNew_ = true;  // frame the view for it, as when it was changed
    sim_    = s.sim;
    steps_  = s.step;
    params_ = sim_.params();
    std::copy(s.action, s.action + rl::kMaxAct, agentAction_);
    agentNextControl_  = s.nextControl;
    agentUprightSince_ = s.uprightSince;
    lqrHold_           = s.lqrHold;
    agentOn_           = s.agentOn;
    lqrOn_             = s.lqrOn;
    trailFrom_         = s.trailFrom;
}

// Shows the run at simulated time t, or as near as the recording goes: the snapshot before t, run on
// to it. Everything after it stays recorded, to replay or to go back to.
void App::seek(double t) {
    if (snaps_.empty() || dragBall_) return;
    if (!replay_) {  // where the run has got to: the end of the recording
        snapshot();
        chartEnd_ = std::max(sim_.time(), kEnergyWindow);
    }
    t = std::clamp(t, snaps_[0].t, snaps_.back().t);
    const size_t i = std::max<size_t>(countUpTo(snaps_, t), 1) - 1;
    load(snaps_[i]);
    nextSnap_    = i + 1;
    replay_      = nextSnap_ < snaps_.size();
    accumulator_ = 0.0;
    while (replay_ && sim_.time() + 0.5 * sim_.timeStep() <= t)
        if (!stepOnce()) break;
}

void App::stepBack(double seconds) {
    if (snaps_.empty() || dragBall_) return;
    paused_ = true;
    seek(sim_.time() - seconds);
}

// Back to where the run had got to.
void App::goLive() {
    if (replay_) seek(snaps_.back().t);
}

// The run has just been changed (a parameter, the integrator, the motors): the change is kept, to
// rewind through. Changed in the past, the run drops the future it had and goes on live from there.
void App::runChanged() {
    if (replay_) {
        replay_ = false;
        const double t    = sim_.time();
        const double none = -std::numeric_limits<double>::infinity();
        snaps_.keep(nextSnap_);
        trail_.keep(countUpTo(trail_, t));
        energy_.keep(countUpTo(energy_, t));
        phase_.keep(countUpTo(phase_, t));
        lastTrailT_  = trail_.empty() ? none : trail_.back().t;
        lastEnergyT_ = energy_.empty() ? none : energy_.back().t;
        lastPhaseT_  = phase_.empty() ? none : phase_.back().t;
    }
    snapshot();
}

// The time at the energy chart's right edge: it moves on with the run, and keeps still while the past
// is shown (frame() keeps the moment shown in sight).
double App::chartEnd() const { return replay_ ? chartEnd_ : std::max(sim_.time(), kEnergyWindow); }

double App::chartTimeAt(float x) const {
    const D2D1_RECT_F p = energyPlot(energyRect_);
    return chartEnd() + (static_cast<double>(x - p.left) / (p.right - p.left) - 1.0) * kEnergyWindow;
}

// Whether the mouse at (x, y) is over the energy chart's plot, where dragging rewinds.
bool App::overChart(float x, float y) const {
    if (focus_ || energyRect_.right - energyRect_.left < 160.0f) return false;  // (not drawn)
    const D2D1_RECT_F p = energyPlot(energyRect_);
    if (p.right - p.left < 20.0f || p.bottom - p.top < 20.0f) return false;
    return x >= p.left - 4.0f && x <= p.right + 4.0f && y >= p.top - 8.0f && y <= energyRect_.bottom;
}

// Dragging along the energy chart shows the run at the time under the mouse, paused; let go, it goes
// on from there (if it was running), replaying what it did.
void App::beginScrub(float x) {
    scrubbing_   = true;
    scrubPaused_ = paused_;
    paused_      = true;
    SetCapture(hwnd_);
    scrubTo(x);
}

void App::scrubTo(float x) {
    const D2D1_RECT_F p = energyPlot(energyRect_);
    seek(chartTimeAt(std::clamp(x, p.left, p.right)));
}

void App::endScrub() {
    if (!scrubbing_) return;
    scrubbing_   = false;
    paused_      = scrubPaused_;
    accumulator_ = 0.0;
}

// Held beyond either end of the chart, the mouse scrolls it through the recording: faster further out.
void App::scrollScrub(double dt) {
    if (!scrubbing_ || !replay_ || dt <= 0.0) return;
    const D2D1_RECT_F p    = energyPlot(energyRect_);
    const float       over = mouseX_ < p.left ? mouseX_ - p.left : mouseX_ > p.right ? mouseX_ - p.right : 0.0f;
    if (over == 0.0f) return;
    const double hi    = std::max(snaps_.back().t, kEnergyWindow);  // the chart as the run had got to
    const double lo    = std::min(hi, std::max(kEnergyWindow, snaps_[0].t + kEnergyWindow));  // the oldest snapshot
    const double speed = kEnergyWindow * std::clamp(std::fabs(over) / 100.0, 0.1, 1.5);  // s per s
    chartEnd_ = std::clamp(chartEnd_ + (over < 0.0f ? -speed : speed) * dt, lo, hi);
    scrubTo(mouseX_);
}

double App::paramValue(int id) const {
    if (id == kTimeScale) return timeScale_;
    if (id == kTimeStep) return sim_.timeStep() * 1000.0;
    return readParam(params_, id);
}

double App::presetValue(int id) const {
    if (id == kTimeScale) return 1.0;
    if (id == kTimeStep) return 0.5;
    return readParam(presetParams_, id);
}

App::UndoRecord App::undoRecord(const std::wstring& what, bool moved) const {
    UndoRecord r{what,    moved,       params_,    presetParams_, sim_.integrator(), sim_.timeStep(), timeScale_,
                 preset_, setupTitle_, setupNote_, initial_,      sim_.state(),      nullptr};
    if (moved && !replay_ && !sim_.diverged())
        r.run = std::make_shared<const UndoRecord::Run>(UndoRecord::Run{sim_, steps_, trail_, energy_, phase_, snaps_, log_,
                                                                        lastTrailT_, lastEnergyT_, lastPhaseT_, lastSnapT_, trailFrom_});
    return r;
}

// Only the latest few records keep their run, of the undo and the redo list together.
void App::trimUndoRuns() {
    int kept = 0;
    for (std::vector<UndoRecord>* list : {&redo_, &undo_})
        for (auto it = list->rbegin(); it != list->rend(); ++it)
            if (it->run && ++kept > kUndoRuns) it->run.reset();
}

// Before a change: keeps how things were. A new change ends what could be redone.
void App::pushUndo(const std::wstring& what, bool moved) {
    if (undoQuiet_) return;
    if (moved && replay_) runChanged();  // (shown in the past: the run goes on from there, as after any change)
    undo_.push_back(undoRecord(what, moved));
    if (undo_.size() > 200) undo_.erase(undo_.begin());
    redo_.clear();
    trimUndoRuns();
    undoGroup_ = -1;
}

// Goes back (or forward again) one change; the way things are goes on the other list.
void App::undoRedo(bool redo) {
    std::vector<UndoRecord>& from = redo ? redo_ : undo_;
    std::vector<UndoRecord>& to   = redo ? undo_ : redo_;
    if (dragBall_ || activeSlider_ >= 0 || scrubbing_) return;  // (not while the mouse holds something)
    if (typing_ >= 0) endTyping(false);
    if (from.empty()) {
        showNotice(redo ? L"Nothing to redo" : L"Nothing to undo", false);
        return;
    }
    const UndoRecord r = from.back();
    from.pop_back();
    if (r.moved && replay_) runChanged();
    to.push_back(undoRecord(r.what, r.moved));
    trimUndoRuns();
    undoGroup_ = -1;
    if (r.moved && agentOn_) setAgent(false);
    params_       = r.params;
    presetParams_ = r.presetParams;
    sim_.setParams(params_);
    sim_.setIntegrator(r.method);
    sim_.setTimeStep(r.step);
    timeScale_   = r.timeScale;
    preset_      = r.preset;
    setupTitle_  = r.title;
    setupNote_   = r.note;
    accumulator_ = 0.0;
    if (r.moved) {
        initial_ = r.initial;  // (R starts that set-up again from its start)
        restart(r.state);
        if (r.run) {  // the run as it was: its time, trail, charts and rewind
            const UndoRecord::Run& h = *r.run;
            sim_         = h.sim;
            steps_       = h.steps;
            trail_       = h.trail;
            energy_      = h.energy;
            phase_       = h.phase;
            snaps_       = h.snaps;
            log_         = h.log;
            lastTrailT_  = h.lastTrailT;
            lastEnergyT_ = h.lastEnergyT;
            lastPhaseT_  = h.lastPhaseT;
            lastSnapT_   = h.lastSnapT;
            trailFrom_   = h.trailFrom;
            agentNextControl_ = sim_.time();
            secSeeded_ = false;  // (the Poincare section of that run is computed again)
            section_.clear();
        }
    } else {
        trailFrom_      = sim_.time();
        frameEnergyNew_ = true;
        runChanged();
    }
    showNotice((redo ? L"Redone: " : L"Undone: ") + r.what, false);
}

// Light or dark: the colours change at once (the retained layers see their calls change); what
// Direct2D or Direct3D keeps of them is made again.
void App::setTheme(bool light) {
    if (light == theme::light) return;
    theme::apply(light);
    if (hwnd_) useDarkTitleBar(hwnd_, !light);
    if (dc_) {  // the background's gradient, and the Poincare section's dots
        safeRelease(background_);
        ID2D1GradientStopCollection* stops = nullptr;
        const D2D1_GRADIENT_STOP bg[2] = {{0.0f, hex(theme::kBgTop)}, {1.0f, hex(theme::kBgBottom)}};
        if (SUCCEEDED(dc_->CreateGradientStopCollection(bg, 2, &stops)))
            dc_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, 1)), stops,
                                           &background_);
        safeRelease(stops);
        if (!background_) discardDeviceResources();
    }
    secRangeDrawn_ = -1.0f;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

// 80% to 150% in tenths; the window may allow less (onResize), which the notice says.
void App::setTextSize(float size) {
    textSize_ = std::clamp(std::round(size * 10.0f) / 10.0f, 0.8f, 1.5f);
    onResize();
    computeLayout();
    const float shown = dpi_ / winDpi_;
    showNotice(std::fabs(shown - textSize_) < 0.005f ? wfmt(L"Text size %.0f%%", textSize_ * 100.0f)
                                                     : wfmt(L"Text size %.0f%%: the most this window has room for (%.0f%% chosen)",
                                                            shown * 100.0f, textSize_ * 100.0f),
               false);
}

void App::setParamValue(int id, double v) {
    const SliderSpec& spec = kSliders[id];
    v = std::clamp(v, spec.lo, spec.hi);
    if (spec.lo == 0.0 && v < spec.snapZero) v = 0.0;
    if (v != paramValue(id)) {  // one step for a drag, or for changes of one slider less than 1.5 s apart
        const double now = nowSeconds();
        if (!(undoGroup_ == id && (activeSlider_ == id || now - undoGroupT_ < 1.5))) {
            pushUndo(spec.label, false);
            undoGroup_ = id;
        }
        undoGroupT_ = now;
    }
    switch (id) {
    case kTimeScale: timeScale_ = v; return;
    case kTimeStep:
        sim_.setTimeStep(v / 1000.0);
        accumulator_ = 0.0;
        runChanged();
        return;
    case kGravity:  params_.gravity        = v; break;
    case kLength1:  params_.arm[0].length  = v; break;
    case kLength2:  params_.arm[1].length  = v; break;
    case kBall1:    params_.arm[0].bobMass = v; break;
    case kBall2:    params_.arm[1].bobMass = v; break;
    case kRod1:     params_.arm[0].rodMass = v; break;
    case kRod2:     params_.arm[1].rodMass = v; break;
    case kFriction: params_.jointFriction  = v / 1000.0; break;
    case kAir:      params_.airDensity     = v; break;
    default:        return;
    }
    dp::applyRealMaterials(params_);  // balls are steel, rods aluminium: sizes follow the masses
    sim_.setParams(params_);
    if (id == kLength1 || id == kLength2) trailFrom_ = sim_.time();  // the path so far no longer fits it
    if (id != kFriction && id != kAir) frameEnergyNew_ = true;  // its energy has changed
    runChanged();
}

std::wstring App::paramText(int id) const { return valueText(id, paramValue(id)); }

// A slider's value as the panel shows it.
std::wstring valueText(int id, double v) {
    switch (id) {
    case kGravity: return wfmt(L"%.2f m/s" U_SQ, v);
    case kLength1:
    case kLength2: return wfmt(L"%.2f m", v);
    case kBall1:
    case kBall2:   return v < 1.0 ? wfmt(L"%.0f g", v * 1000.0) : wfmt(L"%.2f kg", v);
    case kRod1:
    case kRod2:
        if (v <= 0.0) return L"weightless";
        return v < 1.0 ? wfmt(L"%.0f g", v * 1000.0) : wfmt(L"%.2f kg", v);
    case kFriction:
        if (v <= 0.0) return L"none";
        return wfmt(v < 10.0 ? L"%.2f mN" U_DOT L"m" U_DOT L"s" : L"%.0f mN" U_DOT L"m" U_DOT L"s", v);
    case kAir:       return v <= 0.0 ? std::wstring(L"vacuum") : wfmt(L"%.3f kg/m" U_CUBE, v);
    case kTimeScale: return wfmt(U_TIMES L"%.2f", v);
    case kTimeStep:  return wfmt(L"%.2f ms", v);
    default:         return L"";
    }
}

// Typing a value: the number the box starts with, in the unit the value is shown in, and that unit
// (what a number typed without a unit is multiplied by).
std::wstring typedStart(int id, double v, double& unit, std::wstring& unitText) {
    unit = 1.0;
    switch (id) {
    case kGravity: unitText = L"m/s" U_SQ; return wfmt(L"%.2f", v);
    case kLength1:
    case kLength2: unitText = L"m"; return wfmt(L"%.2f", v);
    case kBall1:
    case kBall2:
    case kRod1:
    case kRod2:
        if (v < 1.0) {
            unit     = 0.001;
            unitText = L"g";
            return wfmt(L"%.0f", v * 1000.0);
        }
        unitText = L"kg";
        return wfmt(L"%.2f", v);
    case kFriction:  unitText = L"mN" U_DOT L"m" U_DOT L"s"; return wfmt(v < 10.0 ? L"%.2f" : L"%.0f", v);
    case kAir:       unitText = L"kg/m" U_CUBE; return wfmt(L"%.3f", v);
    case kTimeScale: unitText = U_TIMES; return wfmt(L"%.2f", v);
    case kTimeStep:  unitText = L"ms"; return wfmt(L"%.2f", v);
    default:         unitText.clear(); return L"";
    }
}

// Reads a typed value for slider id: a number with or without a unit (see kSliderInfo), or a name for
// one (Moon, vacuum, ...). False when it is neither.
bool parseTyped(int id, const std::wstring& typed, double unit, double& v) {
    std::wstring t;
    for (wchar_t c : typed) {
        if (c == L',') c = L'.';  // a decimal comma
        else if (c == 0x2212) c = L'-';
        else if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
        t += c;
    }
    const size_t a = t.find_first_not_of(L' '), b = t.find_last_not_of(L' ');
    if (a == std::wstring::npos) return false;
    t = t.substr(a, b - a + 1);
    struct Name {
        int            id;
        const wchar_t* name;
        double         value;
    };
    static const Name kNames[] = {
        {kGravity, L"earth", 9.81},     {kGravity, L"moon", 1.62},   {kGravity, L"mars", 3.71},
        {kGravity, L"venus", 8.87},     {kGravity, L"jupiter", 24.79}, {kAir, L"vacuum", 0.0},
        {kAir, L"sea level", 1.225},    {kFriction, L"none", 0.0},   {kRod1, L"weightless", 0.0},
        {kRod2, L"weightless", 0.0},
    };
    for (const Name& n : kNames)
        if (n.id == id && t == n.name) {
            v = n.value;
            return true;
        }
    wchar_t*     end = nullptr;
    const double x   = std::wcstod(t.c_str(), &end);
    if (end == t.c_str() || !std::isfinite(x)) return false;
    std::wstring u;  // the unit, without spaces, dots and powers' marks
    for (const wchar_t* c = end; *c; ++c) {
        if (*c == L' ' || *c == L'.' || *c == L'*' || *c == L'^' || *c == 0x00B7) continue;
        u += *c == 0x00B2 ? L'2' : *c == 0x00B3 ? L'3' : *c == 0x00D7 ? L'x' : (*c == 0x00B5 || *c == 0x03BC) ? L'u' : *c;
    }
    if (u.empty()) {
        v = x * unit;
        return true;
    }
    struct Unit {
        int            id;
        const wchar_t* unit;
        double         scale;
    };
    static const Unit kUnits[] = {
        {kGravity, L"m/s2", 1.0}, {kGravity, L"ms-2", 1.0},   {kLength1, L"m", 1.0},     {kLength1, L"cm", 0.01},
        {kLength1, L"mm", 0.001}, {kBall1, L"kg", 1.0},       {kBall1, L"g", 0.001},     {kFriction, L"mnms", 1.0},
        {kFriction, L"nms", 1000.0}, {kAir, L"kg/m3", 1.0},   {kAir, L"g/l", 1.0},       {kTimeScale, L"x", 1.0},
        {kTimeScale, L"%", 0.01}, {kTimeStep, L"ms", 1.0},     {kTimeStep, L"s", 1000.0}, {kTimeStep, L"us", 0.001},
    };
    const int kind = id == kLength2 ? kLength1 : (id == kBall2 || id == kRod1 || id == kRod2) ? kBall1 : id;  // same units
    for (const Unit& n : kUnits)
        if (n.id == kind && u == n.unit) {
            v = x * n.scale;
            return true;
        }
    return false;
}

bool App::isModified() const {
    for (int id = kGravity; id <= kAir; ++id)
        if (std::fabs(readParam(params_, id) - readParam(presetParams_, id)) > 1e-12) return true;
    return false;
}

std::wstring App::setupName() const {
    if (agentOn_) return L"PPO agent  " U_DOT L"  swing up and balance";
    if (preset_ >= 0) return kPresets[preset_].name;
    return setupTitle_.empty() ? L"The trained policy's pendulum" : setupTitle_;
}

// ---- Saving and sharing --------------------------------------------------------------------------------
// A set-up is a few lines of text: the parameters, the integrator and its time step, and the moment
// shown (the angles and angular velocities), all with every digit, so the run goes on from it exactly
// as it did here. The same lines joined by "; " make one line, to paste in a message.

namespace {
constexpr wchar_t kSetupHeader[] = L"Double Pendulum set-up";

std::wstring setupsFolder() {  // Documents\Double Pendulum
    wchar_t dir[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, dir))) return L"";
    std::wstring d = std::wstring(dir) + L"\\Double Pendulum";
    CreateDirectoryW(d.c_str(), nullptr);
    return d;
}

FILE* openFile(const std::wstring& path, const wchar_t* mode) {
    FILE* f = nullptr;
    return _wfopen_s(&f, path.c_str(), mode) == 0 ? f : nullptr;
}

std::wstring stemOf(const std::wstring& path) {
    std::wstring f   = fileNameOf(path);
    const size_t dot = f.find_last_of(L'.');
    return dot == std::wstring::npos ? f : f.substr(0, dot);
}

std::string toUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
    return s;
}

std::wstring fromUtf8(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

// The shortest decimal that reads back as exactly v (9.81, not 9.8100000000000005).
std::wstring exactNumber(double v) {
    for (int digits = 1; digits <= 17; ++digits) {
        const std::wstring t = wfmt(L"%.*g", digits, v);
        if (std::wcstod(t.c_str(), nullptr) == v) return t;
    }
    return wfmt(L"%.17g", v);
}

std::wstring trimmed(const std::wstring& s) {
    const size_t a = s.find_first_not_of(L" \t\uFEFF"), b = s.find_last_not_of(L" \t");
    return a == std::wstring::npos ? std::wstring() : s.substr(a, b - a + 1);
}

std::wstring lowered(std::wstring s) {
    for (wchar_t& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}
}  // namespace

std::wstring App::setupText(bool oneLine, const std::wstring& name, const dp::State* state) const {
    const dp::Params& p   = params_;
    const dp::State&  st  = state ? *state : sim_.state();
    const wchar_t*    sep = oneLine ? L"; " : L"\r\n";
    std::wstring      clean;  // the name, on one line and without the separator
    for (wchar_t c : name) clean += (c == L';' || c == L'\r' || c == L'\n') ? L' ' : c;
    std::wstring t = std::wstring(kSetupHeader) + (oneLine ? L": " : L"\r\n");
    t += L"name = " + trimmed(clean);
    auto item = [&](const wchar_t* key, double v, const wchar_t* unit) {
        t += sep;
        t += std::wstring(key) + L" = " + exactNumber(v) + L" " + unit;
    };
    // (plain ASCII, so it survives any message or editor)
    item(L"gravity", p.gravity, L"m/s^2");
    item(L"arm 1 length", p.arm[0].length, L"m");
    item(L"arm 2 length", p.arm[1].length, L"m");
    item(L"ball 1 mass", p.arm[0].bobMass, L"kg");
    item(L"ball 2 mass", p.arm[1].bobMass, L"kg");
    item(L"rod 1 mass", p.arm[0].rodMass, L"kg");
    item(L"rod 2 mass", p.arm[1].rodMass, L"kg");
    item(L"bearing friction", p.jointFriction, L"N m s/rad");
    item(L"air density", p.airDensity, L"kg/m^3");
    t += sep;
    t += L"integrator = " + widen(dp::integratorName(sim_.integrator()));
    item(L"time step", sim_.timeStep(), L"s");
    item(L"angle 1", st.th1, wfmt(L"rad (%.1f deg)", st.th1 * 180.0 / kPi).c_str());
    item(L"angle 2", st.th2, wfmt(L"rad (%.1f deg)", st.th2 * 180.0 / kPi).c_str());
    item(L"angular velocity 1", st.w1, L"rad/s");
    item(L"angular velocity 2", st.w2, L"rad/s");
    if (!oneLine) t += L"\r\n";
    return t;
}

// ---- Settings ---------------------------------------------------------------------------------------------
namespace {
std::wstring settingsPath(bool create) {
    wchar_t dir[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, dir))) return L"";
    const std::wstring d = std::wstring(dir) + L"\\Double Pendulum";
    if (create) CreateDirectoryW(d.c_str(), nullptr);
    return d + L"\\settings.ini";
}
}  // namespace

// Reads the settings, if there are any, and shows the window where it was. What a file or a policy
// named on the command line starts with is kept; else the set-up last used starts again.
void App::loadSettings(int showCmd, bool setupGiven) {
    std::string bytes;
    if (FILE* f = openFile(settingsPath(false), L"rb")) {
        char   buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0 && bytes.size() < (1u << 16)) bytes.append(buf, n);
        fclose(f);
    }
    applySettings(fromUtf8(bytes), showCmd, setupGiven);
}

// What the settings say, applied (the window's place only if there is a window).
void App::applySettings(const std::wstring& all, int showCmd, bool setupGiven) {
    WINDOWPLACEMENT    wp{};
    wp.length         = sizeof(wp);
    const bool placed = hwnd_ && GetWindowPlacement(hwnd_, &wp) != FALSE;
    bool       moved = false, maximized = false;
    int        preset = 0;
    double     timeScale = 0.0;
    int        themeSet  = -1;
    std::wstring setup;
    size_t at = 0;
    while (at < all.size()) {
        size_t end = all.find(L'\n', at);
        if (end == std::wstring::npos) end = all.size();
        std::wstring line = all.substr(at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == L'\r') line.pop_back();  // (CR LF line ends)
        const size_t eq = line.find(L'=');
        if (eq == std::wstring::npos) continue;
        const std::wstring key = lowered(trimmed(line.substr(0, eq))), value = trimmed(line.substr(eq + 1));
        const double       v   = std::wcstod(value.c_str(), nullptr);
        const bool         on  = v != 0.0;
        if (key == L"window") {
            long r[4] = {};
            if (swscanf_s(value.c_str(), L"%ld %ld %ld %ld", &r[0], &r[1], &r[2], &r[3]) == 4) {
                const RECT rc{r[0], r[1], r[2], r[3]};
                // Only where a screen still is, and not too small to use.
                if (rc.right - rc.left >= 480 && rc.bottom - rc.top >= 320 && MonitorFromRect(&rc, MONITOR_DEFAULTTONULL)) {
                    wp.rcNormalPosition = rc;
                    moved               = true;
                }
            }
        } else if (key == L"maximized") maximized = on;
        else if (key == L"trail") showTrail_ = on;
        else if (key == L"motion blur") motionBlur_ = on;
        else if (key == L"ghosts") showGhosts_ = on;
        else if (key == L"arrows") showForces_ = on;
        else if (key == L"poincare") poincare_ = on;
        else if (key == L"focus") focus_ = on;
        else if (key == L"theme") themeSet = value == L"light" ? 1 : value == L"dark" ? 0 : -1;
        else if (key == L"text size" && v >= 50.0 && v <= 200.0) textSize_ = std::clamp(std::round(static_cast<float>(v) / 10.0f) / 10.0f, 0.8f, 1.5f);
        else if (key == L"fold motion") folded_[0] = on;
        else if (key == L"fold energy") folded_[1] = on;
        else if (key == L"fold parameters") folded_[2] = on;
        else if (key == L"preset") preset = static_cast<int>(v);
        else if (key == L"time scale") timeScale = v;
        else if (key == L"set-up") setup = value;
    }
    settingsSetup_ = setup;
    if (themeSet < 0) {  // as yet unset: as Windows has its apps
        DWORD light = 0, size = sizeof(light);
        themeSet = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                                L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size) == ERROR_SUCCESS && light != 0;
    }
    setTheme(themeSet == 1);
    onResize();  // (the text size)
    if (!setupGiven) {
        if (!setup.empty()) {
            if (loadSetupText(setup, L"", L"The set-up last used")) notice_.clear();  // (quietly)
        } else if (preset > 0 && preset < kPresetCount) {
            loadPreset(preset);
        }
        if (timeScale > 0.0) setParamValue(kTimeScale, std::clamp(timeScale, kSliders[kTimeScale].lo, kSliders[kTimeScale].hi));
    }
    const bool minimized = showCmd == SW_SHOWMINIMIZED || showCmd == SW_MINIMIZE || showCmd == SW_SHOWMINNOACTIVE;
    if (placed && moved) {
        wp.showCmd = minimized ? static_cast<UINT>(showCmd) : maximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
        SetWindowPlacement(hwnd_, &wp);
    } else if (hwnd_) {
        ShowWindow(hwnd_, !minimized && maximized ? SW_SHOWMAXIMIZED : showCmd);
    }
}

// Writes the settings: when the window closes, or Windows ends the session.
void App::saveSettings() {
    if (!hwnd_) return;
    WINDOWPLACEMENT wp{};
    wp.length = sizeof(wp);
    if (fullscreen_) wp = windowed_;  // (where it goes back to)
    else if (!GetWindowPlacement(hwnd_, &wp)) return;
    const std::string bytes = toUtf8(settingsText(&wp));
    const std::wstring path = settingsPath(true);
    if (path.empty()) return;
    if (FILE* f = openFile(path, L"wb")) {
        fwrite(bytes.data(), 1, bytes.size(), f);
        fclose(f);
    }
}

std::wstring App::settingsText(const WINDOWPLACEMENT* wp) const {
    std::wstring t = L"Double Pendulum settings\r\n";
    auto item = [&](const wchar_t* key, const std::wstring& value) { t += std::wstring(key) + L" = " + value + L"\r\n"; };
    auto flag = [&](const wchar_t* key, bool on) { item(key, on ? L"1" : L"0"); };
    if (wp) {
        const RECT& r = wp->rcNormalPosition;
        item(L"window", wfmt(L"%ld %ld %ld %ld", r.left, r.top, r.right, r.bottom));
        flag(L"maximized", wp->showCmd == SW_SHOWMAXIMIZED || (wp->showCmd == SW_SHOWMINIMIZED && (wp->flags & WPF_RESTORETOMAXIMIZED)));
    }
    flag(L"trail", showTrail_);
    flag(L"motion blur", motionBlur_);
    flag(L"ghosts", showGhosts_);
    flag(L"arrows", showForces_);
    flag(L"poincare", poincare_);
    flag(L"focus", focus_);
    item(L"theme", theme::light ? L"light" : L"dark");
    item(L"text size", wfmt(L"%.0f%%", textSize_ * 100.0f));
    flag(L"fold motion", folded_[0]);
    flag(L"fold energy", folded_[1]);
    flag(L"fold parameters", folded_[2]);
    // The set-up, from its start: a preset as it is by its number; else all of it, on one line.
    if (agentOn_) {  // (the agent's pendulum is no set-up: the one before it is kept)
        if (!settingsSetup_.empty()) item(L"set-up", settingsSetup_);
    } else if (preset_ >= 0 && !isModified() && sim_.integrator() == dp::Integrator::RK4 &&
               std::fabs(sim_.timeStep() - 0.0005) < 1e-12 && std::fabs(timeScale_ - 1.0) < 1e-12) {
        item(L"preset", wfmt(L"%d", preset_));
    } else {
        item(L"set-up", setupText(true, setupName() + (preset_ >= 0 && isModified() ? L" (changed)" : L""), &initial_));
        item(L"time scale", exactNumber(timeScale_));
    }
    return t;
}

// Starts the run a set-up describes. Values beyond the sliders' ranges are kept within them; what is
// left out stays as it is (angles: hanging at rest). False, with a notice, if it is no set-up.
bool App::loadSetupText(const std::wstring& text, const std::wstring& name, const std::wstring& note) {
    const std::wstring all = trimmed(text);
    if (lowered(all.substr(0, wcslen(kSetupHeader))) != lowered(kSetupHeader)) {
        showNotice(L"That is not a Double Pendulum set-up", true);
        return false;
    }
    dp::Params     p     = params_;
    dp::State      st;
    double         h     = sim_.timeStep();
    dp::Integrator integ = sim_.integrator();
    std::wstring   title;
    bool           kept = false;
    auto clamp = [&kept](double v, double lo, double hi) {
        const double c = std::clamp(v, lo, hi);
        if (c != v) kept = true;
        return c;
    };
    size_t at = wcslen(kSetupHeader);
    while (at < all.size() && (all[at] == L':' || all[at] == L' ')) ++at;  // the one-line form's "set-up: "
    while (at < all.size()) {
        const size_t       end  = all.find_first_of(L";\r\n", at);
        const std::wstring part = all.substr(at, end == std::wstring::npos ? std::wstring::npos : end - at);
        at = end == std::wstring::npos ? all.size() : end + 1;
        const size_t eq = part.find(L'=');
        if (eq == std::wstring::npos) continue;
        const std::wstring key = lowered(trimmed(part.substr(0, eq))), value = trimmed(part.substr(eq + 1));
        if (key == L"name") {
            title = value;
            continue;
        }
        if (key == L"integrator") {
            for (int m = 0; m < 3; ++m)
                if (lowered(value) == lowered(widen(dp::integratorName(static_cast<dp::Integrator>(m)))))
                    integ = static_cast<dp::Integrator>(m);
            continue;
        }
        wchar_t*     stop = nullptr;
        const double v    = std::wcstod(value.c_str(), &stop);
        if (stop == value.c_str() || !std::isfinite(v)) continue;
        const SliderSpec* sl = kSliders;
        if (key == L"gravity") p.gravity = clamp(v, sl[kGravity].lo, sl[kGravity].hi);
        else if (key == L"arm 1 length") p.arm[0].length = clamp(v, sl[kLength1].lo, sl[kLength1].hi);
        else if (key == L"arm 2 length") p.arm[1].length = clamp(v, sl[kLength2].lo, sl[kLength2].hi);
        else if (key == L"ball 1 mass") p.arm[0].bobMass = clamp(v, sl[kBall1].lo, sl[kBall1].hi);
        else if (key == L"ball 2 mass") p.arm[1].bobMass = clamp(v, sl[kBall2].lo, sl[kBall2].hi);
        else if (key == L"rod 1 mass") p.arm[0].rodMass = clamp(v, sl[kRod1].lo, sl[kRod1].hi);
        else if (key == L"rod 2 mass") p.arm[1].rodMass = clamp(v, sl[kRod2].lo, sl[kRod2].hi);
        else if (key == L"bearing friction") p.jointFriction = clamp(v, 0.0, sl[kFriction].hi / 1000.0);  // (slider: mN m s)
        else if (key == L"air density") p.airDensity = clamp(v, sl[kAir].lo, sl[kAir].hi);
        else if (key == L"time step") h = clamp(v, sl[kTimeStep].lo / 1000.0, sl[kTimeStep].hi / 1000.0);  // (slider: ms)
        else if (key == L"angle 1") st.th1 = v;
        else if (key == L"angle 2") st.th2 = v;
        else if (key == L"angular velocity 1") st.w1 = clamp(v, -1e3, 1e3);
        else if (key == L"angular velocity 2") st.w2 = clamp(v, -1e3, 1e3);
    }
    pushUndo(L"opening a set-up", true);
    if (agentOn_) setAgent(false);  // a set-up is the free pendulum
    dp::applyRealMaterials(p);
    params_ = presetParams_ = p;  // double-clicking a slider goes back to the set-up's value
    sim_.setParams(p);
    sim_.setTimeStep(h);
    sim_.setIntegrator(integ);
    preset_     = -1;
    setupTitle_ = title.empty() ? (name.empty() ? std::wstring(L"Your set-up") : name) : title;
    setupNote_  = note;
    initial_    = st;
    restart(st);
    showNotice(kept ? L"Opened \u201C" + setupTitle_ + L"\u201D: some values were kept within the sliders' ranges"
                    : L"Opened \u201C" + setupTitle_ + L"\u201D",
               kept);
    return true;
}

void App::openSetupFile(const std::wstring& path) {
    std::string bytes;
    if (FILE* f = openFile(path, L"rb")) {
        char   buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0 && bytes.size() < (1u << 20)) bytes.append(buf, n);
        fclose(f);
    } else {
        showNotice(L"Could not open " + fileNameOf(path), true);
        return;
    }
    loadSetupText(fromUtf8(bytes), stemOf(path), L"A set-up opened from " + fileNameOf(path));
}

void App::saveSetupDialog() {
    if (typing_ >= 0 && !endTyping(true)) endTyping(false);
    const std::wstring name = preset_ >= 0 ? std::wstring(kPresets[preset_].name) + L" (my moment)"
                                           : setupTitle_.empty() ? std::wstring(L"My set-up") : setupTitle_;
    wchar_t file[MAX_PATH] = {};
    std::wstring safe;  // a file name from the set-up's name
    for (wchar_t c : name) safe += wcschr(L"\\/:*?\"<>|", c) ? L'-' : c;
    safe.copy(file, MAX_PATH - 1);
    const std::wstring folder = setupsFolder();
    OPENFILENAMEW      ofn{};
    ofn.lStructSize     = sizeof(ofn);
    ofn.hwndOwner       = hwnd_;
    ofn.lpstrFilter     = L"Double Pendulum set-ups (*.dpsetup)\0*.dpsetup\0All files\0*.*\0";
    ofn.lpstrFile       = file;
    ofn.nMaxFile        = MAX_PATH;
    ofn.lpstrInitialDir = folder.empty() ? nullptr : folder.c_str();
    ofn.lpstrDefExt     = L"dpsetup";
    ofn.lpstrTitle      = L"Save the set-up and the moment shown";
    ofn.Flags           = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    const bool ok       = GetSaveFileNameW(&ofn) != FALSE;
    lastFrame_          = 0.0;  // the dialog held the program: the run goes on from where it was
    if (!ok) return;
    const std::string bytes = toUtf8(setupText(false, stemOf(file)));
    FILE*             f     = openFile(file, L"wb");
    const bool written = f && fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    if (f) fclose(f);
    showNotice(written ? L"Set-up saved: " + fileNameOf(file) : L"Could not save " + fileNameOf(file), !written);
}

// Saves the run's data up to the moment shown as CSV: a header row, then a row every 10 ms of
// simulated time, in SI units, with a full stop for the decimals.
void App::exportCsvDialog() {
    if (typing_ >= 0 && !endTyping(true)) endTyping(false);
    size_t n = 0;
    const std::string out = csvText(n);
    if (n < 2) {
        showNotice(L"Nothing to export yet: let the pendulum run a moment", true);
        return;
    }
    SYSTEMTIME tm;
    GetLocalTime(&tm);
    std::wstring safe;
    for (wchar_t c : setupName() + wfmt(L" %04d-%02d-%02d %02d.%02d", tm.wYear, tm.wMonth, tm.wDay, tm.wHour, tm.wMinute))
        safe += wcschr(L"\\/:*?\"<>|", c) ? L'-' : c;
    wchar_t file[MAX_PATH] = {};
    safe.copy(file, MAX_PATH - 1);
    const std::wstring folder = setupsFolder();
    OPENFILENAMEW      ofn{};
    ofn.lStructSize     = sizeof(ofn);
    ofn.hwndOwner       = hwnd_;
    ofn.lpstrFilter     = L"CSV files (*.csv)\0*.csv\0All files\0*.*\0";
    ofn.lpstrFile       = file;
    ofn.nMaxFile        = MAX_PATH;
    ofn.lpstrInitialDir = folder.empty() ? nullptr : folder.c_str();
    ofn.lpstrDefExt     = L"csv";
    ofn.lpstrTitle      = L"Export the run's data as CSV";
    ofn.Flags           = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    const bool ok       = GetSaveFileNameW(&ofn) != FALSE;
    lastFrame_          = 0.0;  // the dialog held the program: the run goes on from where it was
    if (!ok) return;
    FILE*      f       = openFile(file, L"wb");
    const bool written = f && fwrite(out.data(), 1, out.size(), f) == out.size();
    if (f) fclose(f);
    showNotice(written ? wfmt(L"Exported %zu rows (%.1f s of the run): ", n, log_[n - 1].t - log_[0].t) + fileNameOf(file)
                       : L"Could not save " + fileNameOf(file),
               !written);
}

std::string App::csvText(size_t& n) const {
    const double now = sim_.time();
    n = log_.size();
    while (n > 0 && log_[n - 1].t > now + 1e-9) --n;
    std::string out;
    out.reserve(n * 220 + 400);
    out += "t_s,theta1_rad,theta2_rad,omega1_rad_s,omega2_rad_s,x1_m,y1_m,x2_m,y2_m,speed1_m_s,speed2_m_s,"
           "kinetic_J,potential_J,mechanical_J,lost_J,motor_work_J,torque1_Nm,torque2_Nm\r\n";
    char row[512];
    for (size_t i = 0; i < n; ++i) {
        const LogRow& r = log_[i];
        std::snprintf(row, sizeof(row), "%.4f,%.9g,%.9g,%.9g,%.9g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.7g,%.7g,%.7g,%.7g,%.7g,%.6g,%.6g\r\n",
                      r.t, r.th1, r.th2, r.w1, r.w2, r.x1, r.y1, r.x2, r.y2, r.v1, r.v2, r.kinetic, r.potential,
                      static_cast<double>(r.kinetic) + r.potential, r.lost, r.work, r.u1, r.u2);
        out += row;
    }
    return out;
}

void App::openSetupDialog() {
    if (typing_ >= 0 && !endTyping(true)) endTyping(false);
    wchar_t            file[MAX_PATH] = {};
    const std::wstring folder         = setupsFolder();
    OPENFILENAMEW      ofn{};
    ofn.lStructSize     = sizeof(ofn);
    ofn.hwndOwner       = hwnd_;
    ofn.lpstrFilter     = L"Double Pendulum set-ups (*.dpsetup)\0*.dpsetup\0All files\0*.*\0";
    ofn.lpstrFile       = file;
    ofn.nMaxFile        = MAX_PATH;
    ofn.lpstrInitialDir = folder.empty() ? nullptr : folder.c_str();
    ofn.lpstrTitle      = L"Open a set-up";
    ofn.Flags           = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    const bool ok       = GetOpenFileNameW(&ofn) != FALSE;
    lastFrame_          = 0.0;
    if (ok) openSetupFile(file);
}

void App::copySetup() {
    const std::wstring t = setupText(true, setupName());
    if (!OpenClipboard(hwnd_)) return;
    EmptyClipboard();
    const size_t bytes = (t.size() + 1) * sizeof(wchar_t);
    if (HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
        std::memcpy(GlobalLock(h), t.c_str(), bytes);
        GlobalUnlock(h);
        if (!SetClipboardData(CF_UNICODETEXT, h)) GlobalFree(h);
    }
    CloseClipboard();
    showNotice(L"Set-up copied: paste it in a message, and Ctrl+V in the simulator opens it");
}

void App::pasteSetup() {
    std::wstring t;
    if (OpenClipboard(hwnd_)) {
        if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
            if (const wchar_t* p = static_cast<const wchar_t*>(GlobalLock(h))) {
                t.assign(p, wcsnlen(p, 1u << 20));
                GlobalUnlock(h);
            }
        }
        CloseClipboard();
    }
    const size_t at = lowered(t).find(lowered(kSetupHeader));  // (it may come with other text around it)
    if (at == std::wstring::npos) {
        showNotice(L"The clipboard holds no set-up: Ctrl+C copies one", true);
        return;
    }
    loadSetupText(t.substr(at), L"", L"A set-up pasted from the clipboard");
}

// Saves the frame just drawn (still in the back buffer) as a PNG in Pictures\Double Pendulum, and
// puts it on the clipboard (as a bitmap, and as PNG for the programs that take that).
void App::savePicture() {
    D3D11_TEXTURE2D_DESC d{};
    backBuffer_->GetDesc(&d);
    if (staging_) {
        D3D11_TEXTURE2D_DESC sd{};
        staging_->GetDesc(&sd);
        if (sd.Width != d.Width || sd.Height != d.Height) safeRelease(staging_);
    }
    if (!staging_) {
        D3D11_TEXTURE2D_DESC sd = d;
        sd.Usage                = D3D11_USAGE_STAGING;
        sd.BindFlags            = 0;
        sd.CPUAccessFlags       = D3D11_CPU_ACCESS_READ;
        sd.MiscFlags            = 0;
        sd.SampleDesc           = {1, 0};
        if (FAILED(d3d_->CreateTexture2D(&sd, nullptr, &staging_))) {
            showNotice(L"The picture could not be taken", true);
            return;
        }
    }
    d3dContext_->CopyResource(staging_, backBuffer_);
    D3D11_MAPPED_SUBRESOURCE m{};
    if (FAILED(d3dContext_->Map(staging_, 0, D3D11_MAP_READ, 0, &m))) {
        showNotice(L"The picture could not be taken", true);
        return;
    }
    const UINT           w = d.Width, h = d.Height, stride = (w * 3 + 3) & ~3u;  // 24-bit rows, 4-byte aligned
    std::vector<uint8_t> bgr(static_cast<size_t>(stride) * h);
    for (UINT y = 0; y < h; ++y) {
        const uint8_t* src = static_cast<const uint8_t*>(m.pData) + static_cast<size_t>(y) * m.RowPitch;
        uint8_t*       dst = bgr.data() + static_cast<size_t>(y) * stride;
        for (UINT x = 0; x < w; ++x) std::memcpy(dst + 3 * x, src + 4 * x, 3);
    }
    d3dContext_->Unmap(staging_, 0);

    // PNG, encoded by Windows (WIC) into memory.
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);  // (once is enough; again is harmless)
    std::vector<uint8_t>   png;
    IWICImagingFactory*    wic   = nullptr;
    IStream*               mem   = nullptr;
    IWICBitmapEncoder*     enc   = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    IPropertyBag2*         props = nullptr;
    WICPixelFormatGUID     fmt   = GUID_WICPixelFormat24bppBGR;
    bool ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) &&
              SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &mem)) &&
              SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) &&
              SUCCEEDED(enc->Initialize(mem, WICBitmapEncoderNoCache)) && SUCCEEDED(enc->CreateNewFrame(&frame, &props)) &&
              SUCCEEDED(frame->Initialize(props)) && SUCCEEDED(frame->SetSize(w, h)) &&
              SUCCEEDED(frame->SetPixelFormat(&fmt)) && IsEqualGUID(fmt, GUID_WICPixelFormat24bppBGR) &&
              SUCCEEDED(frame->WritePixels(h, stride, static_cast<UINT>(bgr.size()), bgr.data())) &&
              SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit());
    if (ok) {
        STATSTG stat{};
        HGLOBAL hg = nullptr;
        ok = SUCCEEDED(mem->Stat(&stat, STATFLAG_NONAME)) && SUCCEEDED(GetHGlobalFromStream(mem, &hg));
        if (ok) {
            png.resize(static_cast<size_t>(stat.cbSize.QuadPart));
            std::memcpy(png.data(), GlobalLock(hg), png.size());
            GlobalUnlock(hg);
        }
    }
    safeRelease(props);
    safeRelease(frame);
    safeRelease(enc);
    safeRelease(mem);
    safeRelease(wic);

    // The file: Pictures\Double Pendulum\Double Pendulum 2026-12-22 14.30.05.png
    std::wstring path;
    wchar_t      dir[MAX_PATH] = {};
    if (ok && SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_MYPICTURES, nullptr, SHGFP_TYPE_CURRENT, dir))) {
        std::wstring folder = std::wstring(dir) + L"\\Double Pendulum";
        CreateDirectoryW(folder.c_str(), nullptr);
        SYSTEMTIME t;
        GetLocalTime(&t);
        path = folder + wfmt(L"\\Double Pendulum %04d-%02d-%02d %02d.%02d.%02d.png", t.wYear, t.wMonth, t.wDay, t.wHour,
                             t.wMinute, t.wSecond);
        for (int n = 2; GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES && n < 100; ++n)  // two in a second
            path = path.substr(0, path.size() - (n == 2 ? 4 : 8)) + wfmt(L" (%d).png", n);
        FILE* f = openFile(path, L"wb");
        ok      = f && fwrite(png.data(), 1, png.size(), f) == png.size();
        if (f) fclose(f);
    }

    // The clipboard: a bottom-up 24-bit bitmap, which every program takes, and the PNG itself.
    bool copied = false;
    if (OpenClipboard(hwnd_)) {
        EmptyClipboard();
        BITMAPINFOHEADER bi{};
        bi.biSize        = sizeof(bi);
        bi.biWidth       = static_cast<LONG>(w);
        bi.biHeight      = static_cast<LONG>(h);  // bottom-up
        bi.biPlanes      = 1;
        bi.biBitCount    = 24;
        bi.biCompression = BI_RGB;
        bi.biSizeImage   = static_cast<DWORD>(bgr.size());
        if (HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, sizeof(bi) + bgr.size())) {
            uint8_t* q = static_cast<uint8_t*>(GlobalLock(g));
            std::memcpy(q, &bi, sizeof(bi));
            for (UINT y = 0; y < h; ++y)
                std::memcpy(q + sizeof(bi) + static_cast<size_t>(h - 1 - y) * stride, bgr.data() + static_cast<size_t>(y) * stride, stride);
            GlobalUnlock(g);
            copied = SetClipboardData(CF_DIB, g) != nullptr;
            if (!copied) GlobalFree(g);
        }
        if (!png.empty()) {
            if (HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, png.size())) {
                std::memcpy(GlobalLock(g), png.data(), png.size());
                GlobalUnlock(g);
                if (!SetClipboardData(RegisterClipboardFormatW(L"PNG"), g)) GlobalFree(g);
            }
        }
        CloseClipboard();
    }
    if (ok) showNotice(L"Picture saved in Pictures\\Double Pendulum" + std::wstring(copied ? L", and copied" : L"") + L": " +
                       fileNameOf(path));
    else showNotice(copied ? L"The picture is copied, but could not be saved" : L"The picture could not be saved", true);
}

// ---- GIF -------------------------------------------------------------------------------------------
namespace {
// Codes packed into bytes, least significant bit first, in sub-blocks of up to 255 bytes.
struct GifBits {
    std::vector<uint8_t>& out;
    uint32_t              acc = 0;
    int                   n   = 0;
    uint8_t               block[255] = {};
    int                   used = 0;
    void code(uint32_t c, int size) {
        acc |= c << n;
        n += size;
        while (n >= 8) {
            byte(static_cast<uint8_t>(acc & 0xFF));
            acc >>= 8;
            n -= 8;
        }
    }
    void byte(uint8_t b) {
        block[used++] = b;
        if (used == 255) flush();
    }
    void flush() {
        if (!used) return;
        out.push_back(static_cast<uint8_t>(used));
        out.insert(out.end(), block, block + used);
        used = 0;
    }
    void finish() {
        if (n > 0) byte(static_cast<uint8_t>(acc & 0xFF));
        acc = 0;
        n   = 0;
        flush();
        out.push_back(0);  // the block terminator
    }
};

// GIF's LZW compression of 8-bit colour indices (as in Charlie Tangora's public-domain gif.h).
void gifLzw(const uint8_t* idx, size_t count, std::vector<uint8_t>& out, std::vector<uint16_t>& tree,
            std::vector<uint32_t>& used) {
    constexpr int      kMin   = 8;
    constexpr uint32_t kClear = 1u << kMin;
    out.push_back(kMin);
    GifBits bits{out};
    if (tree.size() != 4096 * 256) tree.assign(4096 * 256, 0);
    auto clearTree = [&] {  // (only the entries set: clearing all 2 MB each time would be slow)
        for (const uint32_t u : used) tree[u] = 0;
        used.clear();
    };
    clearTree();
    int      size = kMin + 1;
    uint32_t top  = kClear + 1;  // the last code given out
    int      cur  = -1;
    bits.code(kClear, size);
    for (size_t i = 0; i < count; ++i) {
        const uint8_t v = idx[i];
        if (cur < 0) {
            cur = v;
        } else if (tree[static_cast<size_t>(cur) * 256 + v]) {
            cur = tree[static_cast<size_t>(cur) * 256 + v];
        } else {
            bits.code(static_cast<uint32_t>(cur), size);
            tree[static_cast<size_t>(cur) * 256 + v] = static_cast<uint16_t>(++top);
            used.push_back(static_cast<uint32_t>(cur) * 256 + v);
            if (top >= (1u << size)) ++size;
            if (top == 4095) {  // the table is full: start it again
                bits.code(kClear, size);
                clearTree();
                size = kMin + 1;
                top  = kClear + 1;
            }
            cur = v;
        }
    }
    if (cur >= 0) bits.code(static_cast<uint32_t>(cur), size);
    bits.code(kClear, size);
    bits.code(kClear + 1, kMin + 1);  // the end
    bits.finish();
}

void put16(std::vector<uint8_t>& o, int v) {
    o.push_back(static_cast<uint8_t>(v & 0xFF));
    o.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

// Writes the frames (24-bit BGR, w x h, shown at `times`) as a looping GIF. One palette serves every
// frame (255 colours, chosen by Windows from a few of the frames; index 255 is transparent), so a frame
// need only hold the rectangle that changed, with what stayed the same transparent.
bool writeGif(const std::wstring& path, int w, int h, const std::vector<std::vector<uint8_t>>& frames,
              const std::vector<double>& times, std::wstring& error) {
    const size_t px = static_cast<size_t>(w) * h;
    // The palette, from up to 6 frames stacked.
    const int            samples = static_cast<int>(std::min<size_t>(6, frames.size()));
    std::vector<uint8_t> stack;
    for (int k = 0; k < samples; ++k) {
        const std::vector<uint8_t>& f = frames[frames.size() * static_cast<size_t>(k) / static_cast<size_t>(samples)];
        stack.insert(stack.end(), f.begin(), f.end());
    }
    IWICImagingFactory* wic = nullptr;
    IWICBitmap*         bmp = nullptr;
    IWICPalette*        pal = nullptr;
    WICColor            cols[256] = {};
    UINT                ncols     = 0;
    const bool ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) &&
                    SUCCEEDED(wic->CreateBitmapFromMemory(static_cast<UINT>(w), static_cast<UINT>(h * samples),
                                                          GUID_WICPixelFormat24bppBGR, static_cast<UINT>(w * 3),
                                                          static_cast<UINT>(stack.size()), stack.data(), &bmp)) &&
                    SUCCEEDED(wic->CreatePalette(&pal)) && SUCCEEDED(pal->InitializeFromBitmap(bmp, 255, FALSE)) &&
                    SUCCEEDED(pal->GetColors(256, cols, &ncols)) && ncols > 0;
    safeRelease(pal);
    safeRelease(bmp);
    safeRelease(wic);
    if (!ok) {
        error = L"no palette could be made";
        return false;
    }
    ncols = std::min(ncols, 255u);
    uint8_t rgb[256][3] = {};
    for (UINT i = 0; i < ncols; ++i) {
        rgb[i][0] = static_cast<uint8_t>((cols[i] >> 16) & 0xFF);
        rgb[i][1] = static_cast<uint8_t>((cols[i] >> 8) & 0xFF);
        rgb[i][2] = static_cast<uint8_t>(cols[i] & 0xFF);
    }
    // Each colour's nearest palette entry, found once for each of 64 x 64 x 64 boxes of colours.
    std::vector<uint8_t> nearest(64 * 64 * 64, 255);
    auto indexOf = [&](const uint8_t* bgr) {
        const size_t key = (static_cast<size_t>(bgr[2] >> 2) << 12) | (static_cast<size_t>(bgr[1] >> 2) << 6) | (bgr[0] >> 2);
        uint8_t&     n   = nearest[key];
        if (n == 255) {
            const int r = (bgr[2] & 0xFC) | 2, g = (bgr[1] & 0xFC) | 2, b = (bgr[0] & 0xFC) | 2;
            int       best = 1 << 30;
            for (UINT i = 0; i < ncols; ++i) {
                const int dr = r - rgb[i][0], dg = g - rgb[i][1], db = b - rgb[i][2];
                const int d  = 2 * dr * dr + 4 * dg * dg + 3 * db * db;
                if (d < best) {
                    best = d;
                    n    = static_cast<uint8_t>(i);
                }
            }
        }
        return n;
    };

    std::vector<uint8_t> out;
    out.reserve(4u << 20);
    const char head[] = "GIF89a";
    out.insert(out.end(), head, head + 6);
    put16(out, w);
    put16(out, h);
    out.push_back(0xF7);  // a global colour table of 256 entries
    out.push_back(0);
    out.push_back(0);
    for (int i = 0; i < 256; ++i) out.insert(out.end(), rgb[i], rgb[i] + 3);
    const uint8_t loop[] = {0x21, 0xFF, 0x0B, 'N', 'E', 'T', 'S', 'C', 'A', 'P', 'E', '2', '.', '0', 0x03, 0x01, 0x00, 0x00, 0x00};
    out.insert(out.end(), loop, loop + sizeof(loop));  // loop for ever

    std::vector<uint8_t>  shown(px, 255), idx(px), sub;
    std::vector<uint16_t> tree;
    std::vector<uint32_t> used;
    size_t                delayAt = 0;  // where the last frame's delay is written, to lengthen it
    int                   shownCs = 0;  // centiseconds of the GIF so far
    for (size_t f = 0; f < frames.size(); ++f) {
        const uint8_t* src = frames[f].data();
        for (size_t i = 0; i < px; ++i) idx[i] = indexOf(src + 3 * i);
        // How long it shows: until the next frame was shown (the last as long as one frame lasts).
        const double next  = f + 1 < frames.size() ? times[f + 1] - times[0] : times[f] - times[0] + 1.0 / kGifFps;
        const int    until = static_cast<int>(std::lround(next * 100.0));
        int          delay = std::max(until - shownCs, 2);  // (viewers show shorter delays as 0.1 s)
        // The rectangle that changed.
        int x0 = w, y0 = h, x1 = -1, y1 = -1;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (idx[static_cast<size_t>(y) * w + x] != shown[static_cast<size_t>(y) * w + x]) {
                    x0 = std::min(x0, x);
                    x1 = std::max(x1, x);
                    y0 = std::min(y0, y);
                    y1 = std::max(y1, y);
                }
        if (x1 < 0 && f > 0) {  // nothing changed: the last frame shows longer
            const int d = (out[delayAt] | (out[delayAt + 1] << 8)) + delay;
            out[delayAt]     = static_cast<uint8_t>(d & 0xFF);
            out[delayAt + 1] = static_cast<uint8_t>(d >> 8);
            shownCs += delay;
            continue;
        }
        const int sw = x1 - x0 + 1, sh = y1 - y0 + 1;
        sub.resize(static_cast<size_t>(sw) * sh);
        for (int y = 0; y < sh; ++y)
            for (int x = 0; x < sw; ++x) {
                const size_t i = static_cast<size_t>(y + y0) * w + (x + x0);
                sub[static_cast<size_t>(y) * sw + x] = f > 0 && idx[i] == shown[i] ? 255 : idx[i];
                shown[i]                             = idx[i];
            }
        const uint8_t gce[] = {0x21, 0xF9, 0x04, static_cast<uint8_t>((1 << 2) | 1)};  // keep the last frame; 255 is transparent
        out.insert(out.end(), gce, gce + 4);
        delayAt = out.size();
        put16(out, delay);
        out.push_back(255);
        out.push_back(0);
        out.push_back(0x2C);
        put16(out, x0);
        put16(out, y0);
        put16(out, sw);
        put16(out, sh);
        out.push_back(0);
        gifLzw(sub.data(), sub.size(), out, tree, used);
        shownCs += delay;
    }
    out.push_back(0x3B);
    FILE*      file    = openFile(path, L"wb");
    const bool written = file && fwrite(out.data(), 1, out.size(), file) == out.size();
    if (file) fclose(file);
    if (!written) error = L"the file could not be written";
    return written;
}

// Puts a file on the clipboard, as Explorer's Copy does: it pastes as the file itself.
bool copyFileToClipboard(HWND hwnd, const std::wstring& path) {
    const size_t bytes = sizeof(DROPFILES) + (path.size() + 2) * sizeof(wchar_t);
    HGLOBAL      g     = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes);
    if (!g) return false;
    auto* df   = static_cast<DROPFILES*>(GlobalLock(g));
    df->pFiles = sizeof(DROPFILES);
    df->fWide  = TRUE;
    std::memcpy(reinterpret_cast<uint8_t*>(df) + sizeof(DROPFILES), path.c_str(), path.size() * sizeof(wchar_t));
    GlobalUnlock(g);
    if (!OpenClipboard(hwnd)) {
        GlobalFree(g);
        return false;
    }
    EmptyClipboard();
    const bool ok = SetClipboardData(CF_HDROP, g) != nullptr;
    if (!ok) GlobalFree(g);
    if (HGLOBAL e = GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD))) {  // a copy, not a move
        *static_cast<DWORD*>(GlobalLock(e)) = DROPEFFECT_COPY;
        GlobalUnlock(e);
        if (!SetClipboardData(RegisterClipboardFormatW(L"Preferred DropEffect"), e)) GlobalFree(e);
    }
    CloseClipboard();
    return ok;
}
}  // namespace

void App::startGif() {
    if (gifSaving_) {
        showNotice(L"Still saving the last GIF", true);
        return;
    }
    gifRecording_ = true;
    gifStart_ = gifNext_ = nowSeconds();
    gifSrcW_ = gifSrcH_ = gifW_ = gifH_ = 0;
    gifTenths_                          = -1;
    gifPending_                         = false;
    gifFrames_.clear();
    gifTimes_.clear();
    notice_.clear();
    tipItem_ = -1;
    wchar_t title[256] = {};
    GetWindowTextW(hwnd_, title, 256);
    windowTitle_ = title;
}

// Called as each frame is drawn: keeps the 3D view's pixels (scaled down to at most kGifMaxWidth)
// 30 times a second, until the GIF's length is reached or the view changes size.
void App::captureGifFrame() {
    const double now = nowSeconds();
    if (now - gifStart_ >= kGifSeconds) {
        stopGif();
        return;
    }
    const int tenths = static_cast<int>((now - gifStart_) * 10.0);
    if (tenths != gifTenths_) {  // the time so far in the title, outside what is recorded
        gifTenths_ = tenths;
        SetWindowTextW(hwnd_, (wfmt(L"\u25CF Recording a GIF  %.1f s  " U_DOT L"  ", tenths / 10.0) + windowTitle_).c_str());
    }
    if (now < gifNext_ - 0.25 / kGifFps) return;  // (a little early is close enough: frames come at the display's rate)
    gifNext_ = std::max(gifNext_ + 1.0 / kGifFps, now - 0.5 / kGifFps);
    const float s  = dpi_ / 96.0f;
    const int   x0 = static_cast<int>(std::lround(canvas_.left * s)), y0 = static_cast<int>(std::lround(canvas_.top * s));
    const int   w = camera_.width, h = camera_.height;
    D3D11_TEXTURE2D_DESC d{};
    backBuffer_->GetDesc(&d);
    if (w < 16 || h < 16 || x0 < 0 || y0 < 0 || x0 + w > static_cast<int>(d.Width) || y0 + h > static_cast<int>(d.Height) ||
        (gifSrcW_ && (w != gifSrcW_ || h != gifSrcH_))) {  // the view changed size: the GIF ends here (stopGif reads the last)
        stopGif();
        return;
    }
    if (!gifSrcW_) {
        gifSrcW_ = w;
        gifSrcH_ = h;
        gifW_    = std::min(w, kGifMaxWidth);
        gifH_    = std::max(1, static_cast<int>(std::lround(static_cast<double>(h) * gifW_ / w)));
        gifFrames_.reserve(static_cast<size_t>(kGifSeconds * kGifFps) + 8);
    }
    if (gifStaging_) {
        D3D11_TEXTURE2D_DESC sd{};
        gifStaging_->GetDesc(&sd);
        if (static_cast<int>(sd.Width) != w || static_cast<int>(sd.Height) != h) safeRelease(gifStaging_);
    }
    if (!gifStaging_) {
        D3D11_TEXTURE2D_DESC sd = d;
        sd.Width                = static_cast<UINT>(w);
        sd.Height               = static_cast<UINT>(h);
        sd.Usage                = D3D11_USAGE_STAGING;
        sd.BindFlags            = 0;
        sd.CPUAccessFlags       = D3D11_CPU_ACCESS_READ;
        sd.MiscFlags            = 0;
        sd.SampleDesc           = {1, 0};
        if (FAILED(d3d_->CreateTexture2D(&sd, nullptr, &gifStaging_))) {
            stopGif();
            return;
        }
    }
    readGifFrame();
    const D3D11_BOX box{static_cast<UINT>(x0), static_cast<UINT>(y0), 0, static_cast<UINT>(x0 + w), static_cast<UINT>(y0 + h), 1};
    d3dContext_->CopySubresourceRegion(gifStaging_, 0, 0, 0, 0, backBuffer_, 0, &box);
    gifPending_   = true;
    gifPendingAt_ = now - gifStart_;
}

void App::readGifFrame() {
    if (!gifPending_ || !gifStaging_) return;
    gifPending_ = false;
    const int w = gifSrcW_, h = gifSrcH_;
    D3D11_MAPPED_SUBRESOURCE m{};
    if (FAILED(d3dContext_->Map(gifStaging_, 0, D3D11_MAP_READ, 0, &m))) return;
    // Each pixel of the GIF is the average of the box of the view's pixels it covers.
    std::vector<uint8_t> f(static_cast<size_t>(gifW_) * gifH_ * 3);
    for (int y = 0; y < gifH_; ++y) {
        const int sy0 = y * h / gifH_, sy1 = std::max(sy0 + 1, (y + 1) * h / gifH_);
        for (int x = 0; x < gifW_; ++x) {
            const int sx0 = x * w / gifW_, sx1 = std::max(sx0 + 1, (x + 1) * w / gifW_);
            unsigned  sum[3] = {0, 0, 0};
            for (int yy = sy0; yy < sy1; ++yy) {
                const uint8_t* row = static_cast<const uint8_t*>(m.pData) + static_cast<size_t>(yy) * m.RowPitch;
                for (int xx = sx0; xx < sx1; ++xx)
                    for (int c = 0; c < 3; ++c) sum[c] += row[4 * xx + c];
            }
            const unsigned n = static_cast<unsigned>((sy1 - sy0) * (sx1 - sx0));
            for (int c = 0; c < 3; ++c) f[(static_cast<size_t>(y) * gifW_ + x) * 3 + c] = static_cast<uint8_t>((sum[c] + n / 2) / n);
        }
    }
    d3dContext_->Unmap(gifStaging_, 0);
    gifFrames_.push_back(std::move(f));
    gifTimes_.push_back(gifPendingAt_);
}

// Ends the recording, and writes the GIF on another thread (it takes a second or two).
void App::stopGif() {
    if (!gifRecording_) return;
    gifRecording_ = false;
    readGifFrame();
    SetWindowTextW(hwnd_, windowTitle_.c_str());
    if (gifFrames_.size() < 2) {
        gifFrames_.clear();
        showNotice(L"The GIF was too short to keep", true);
        return;
    }
    wchar_t dir[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_MYPICTURES, nullptr, SHGFP_TYPE_CURRENT, dir))) {
        gifFrames_.clear();
        showNotice(L"The GIF could not be saved: no Pictures folder", true);
        return;
    }
    const std::wstring folder = std::wstring(dir) + L"\\Double Pendulum";
    CreateDirectoryW(folder.c_str(), nullptr);
    SYSTEMTIME t;
    GetLocalTime(&t);
    std::wstring path = folder + wfmt(L"\\Double Pendulum %04d-%02d-%02d %02d.%02d.%02d.gif", t.wYear, t.wMonth, t.wDay,
                                      t.wHour, t.wMinute, t.wSecond);
    for (int n = 2; GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES && n < 100; ++n)
        path = path.substr(0, path.size() - (n == 2 ? 4 : 8)) + wfmt(L" (%d).gif", n);
    gifSaving_ = true;
    if (gifThread_.joinable()) gifThread_.join();
    gifThread_ = std::thread([hwnd = hwnd_, path, w = gifW_, h = gifH_, frames = std::move(gifFrames_),
                              times = std::move(gifTimes_)]() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        std::wstring error;
        const bool   ok  = writeGif(path, w, h, frames, times, error);
        auto*        msg = new std::wstring(ok ? path : error);
        CoUninitialize();
        if (!PostMessageW(hwnd, kMsgGifSaved, ok ? 1 : 0, reinterpret_cast<LPARAM>(msg))) delete msg;  // (the window is gone)
    });
    gifFrames_.clear();
    gifTimes_.clear();
}

void App::gifSaved(bool ok, std::wstring* message) {
    std::unique_ptr<std::wstring> text(message);
    if (gifThread_.joinable()) gifThread_.join();
    gifSaving_ = false;
    if (!ok) {
        showNotice(L"The GIF could not be saved: " + *text, true);
        return;
    }
    WIN32_FILE_ATTRIBUTE_DATA a{};
    const double mb = GetFileAttributesExW(text->c_str(), GetFileExInfoStandard, &a) ? a.nFileSizeLow / 1048576.0 : 0.0;
    const bool copied = copyFileToClipboard(hwnd_, *text);
    showNotice(wfmt(L"GIF saved in Pictures\\Double Pendulum (%.1f MB)", mb) +
               (copied ? L", and copied as a file to paste: " : L": ") + fileNameOf(*text));
}

// ---- Map of chaos ----------------------------------------------------------------------------------------
void App::mapRelease() {
    safeRelease(mapCS_);
    safeRelease(mapStateUAV_);
    safeRelease(mapFlipUAV_);
    safeRelease(mapState_);
    safeRelease(mapFlipBuf_);
    safeRelease(mapStaging_);
    safeRelease(mapCB_);
    safeRelease(mapBitmap_);
    mapFresh_   = true;  // what the buffers held is gone: start again
    mapPending_ = false;
}

bool App::mapInit() {
    if (mapCS_) return true;
    if (mapFailed_ || !d3d_) return false;
    mapFailed_ = true;  // until it works
    if (d3d_->GetFeatureLevel() < D3D_FEATURE_LEVEL_11_0) return false;
    const auto compile = v3d::detail::shaderCompiler();
    if (!compile) return false;
    ID3DBlob *code = nullptr, *messages = nullptr;
    const HRESULT hr = compile(kMapShader, sizeof(kMapShader) - 1, "map", nullptr, nullptr, "csMap", "cs_5_0",
                               D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &messages);
    safeRelease(messages);
    if (FAILED(hr)) return false;
    const bool shader = SUCCEEDED(d3d_->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &mapCS_));
    safeRelease(code);
    if (!shader) return false;
    const UINT n = kMapSize * kMapSize;
    auto structured = [&](UINT stride, ID3D11Buffer** buf, ID3D11UnorderedAccessView** uav) {
        D3D11_BUFFER_DESC d{};
        d.ByteWidth           = stride * n;
        d.Usage               = D3D11_USAGE_DEFAULT;
        d.BindFlags           = D3D11_BIND_UNORDERED_ACCESS;
        d.MiscFlags           = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        d.StructureByteStride = stride;
        if (FAILED(d3d_->CreateBuffer(&d, nullptr, buf))) return false;
        D3D11_UNORDERED_ACCESS_VIEW_DESC v{};
        v.Format             = DXGI_FORMAT_UNKNOWN;
        v.ViewDimension      = D3D11_UAV_DIMENSION_BUFFER;
        v.Buffer.NumElements = n;
        return SUCCEEDED(d3d_->CreateUnorderedAccessView(*buf, &v, uav));
    };
    D3D11_BUFFER_DESC st{};
    st.ByteWidth      = 4 * n;
    st.Usage          = D3D11_USAGE_STAGING;
    st.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    D3D11_BUFFER_DESC cb{};
    cb.ByteWidth      = 80;
    cb.Usage          = D3D11_USAGE_DYNAMIC;
    cb.BindFlags      = D3D11_BIND_CONSTANT_BUFFER;
    cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (!structured(16, &mapState_, &mapStateUAV_) || !structured(4, &mapFlipBuf_, &mapFlipUAV_) ||
        FAILED(d3d_->CreateBuffer(&st, nullptr, &mapStaging_)) || FAILED(d3d_->CreateBuffer(&cb, nullptr, &mapCB_))) {
        mapRelease();
        return false;
    }
    mapFailed_ = false;
    mapFresh_  = true;
    return true;
}

// The flip value the map has for these angles (radians, wrapped), and whether there is too little energy.
float App::mapValueAt(double th1, double th2, bool& cant) const {
    const int n = kMapSize;
    const int px = std::clamp(static_cast<int>((wrapAngle(th1) / kPi + 1.0) * 0.5 * n), 0, n - 1);
    const int py = std::clamp(static_cast<int>((1.0 - wrapAngle(th2) / kPi) * 0.5 * n), 0, n - 1);
    const size_t i = static_cast<size_t>(py) * n + px;
    cant = i < mapCant_.size() && mapCant_[i];
    return i < mapFlip_.size() ? mapFlip_[i] : 0.0f;
}

std::wstring App::mapSays(float f, bool cant) const {
    if (cant) return L"never: too little energy for either arm to go over the top";
    if (f >= 1e8f) return L"the single-precision integration blew up here";
    if (f > 0.0f) return wfmt(L"arm 1 goes over the top after %.1f s", f);
    if (f < 0.0f) return wfmt(L"arm 2 goes over the top after %.1f s", -f);
    return mapDone_ ? wfmt(L"neither arm goes over within %.0f s", kMapSeconds) : wfmt(L"not within the %.0f s computed yet", mapShownT_);
}

bool App::mapAngles(float x, float y, double& th1, double& th2) const {
    const D2D1_RECT_F& r = mapRect_;
    if (x < r.left || x >= r.right || y < r.top || y >= r.bottom) return false;
    // The centre of the map's pixel there: the very angles it was computed from.
    const int px = std::clamp(static_cast<int>((x - r.left) / (r.right - r.left) * kMapSize), 0, kMapSize - 1);
    const int py = std::clamp(static_cast<int>((y - r.top) / (r.bottom - r.top) * kMapSize), 0, kMapSize - 1);
    th1 = ((px + 0.5) / kMapSize * 2.0 - 1.0) * kPi;
    th2 = (1.0 - (py + 0.5) / kMapSize * 2.0) * kPi;
    return true;
}

void App::mapUpdate(double dt) {
    if (!mapInit()) return;
    const dp::Params& p = sim_.params();
    if (std::memcmp(&p, &mapParams_, sizeof(p)) != 0) mapFresh_ = true;  // the sliders moved: compute it again
    // The last pass's results, copied a frame ago: the GPU has them by now.
    if (mapPending_) {
        D3D11_MAPPED_SUBRESOURCE m{};
        if (SUCCEEDED(d3dContext_->Map(mapStaging_, 0, D3D11_MAP_READ, 0, &m))) {
            const size_t n = static_cast<size_t>(kMapSize) * kMapSize;
            mapFlip_.assign(static_cast<const float*>(m.pData), static_cast<const float*>(m.pData) + n);
            d3dContext_->Unmap(mapStaging_, 0);
            mapShownT_ = mapPendingT_;
            if (mapShownT_ >= kMapSeconds - 1e-9) mapDone_ = true;
            // The colours: log of the time to the first flip, on the trails' plasma scale, from yellow
            // (at once) to purple (late); dark where it did not happen.
            mapPixels_.resize(n);
            const double span = std::log(kMapSeconds / kMapFastest);
            for (size_t i = 0; i < n; ++i) {
                const float f = mapFlip_[i];
                uint32_t    c;
                if (mapCant_[i]) {
                    c = 0x262C38;
                } else if (f == 0.0f || f >= 1e8f) {
                    c = mapDone_ ? 0x05060A : 0x12151B;
                } else {
                    const double u = std::clamp(std::log(std::fabs(f) / kMapFastest) / span, 0.0, 1.0);
                    float rgb[3];
                    speedColor(static_cast<float>(1.0 - u), rgb);
                    c = (static_cast<uint32_t>(rgb[0] * 255.0f + 0.5f) << 16) | (static_cast<uint32_t>(rgb[1] * 255.0f + 0.5f) << 8) |
                        static_cast<uint32_t>(rgb[2] * 255.0f + 0.5f);
                }
                mapPixels_[i] = 0xFF000000u | c;
            }
            if (!mapBitmap_ && dc_)
                dc_->CreateBitmap(D2D1::SizeU(kMapSize, kMapSize), nullptr, 0,
                                  D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
                                  &mapBitmap_);
            if (mapBitmap_) mapBitmap_->CopyFromMemory(nullptr, mapPixels_.data(), kMapSize * 4);
        }
        mapPending_ = false;
    }
    if (mapFresh_) {
        mapFresh_  = false;
        mapDone_   = false;
        mapParams_ = p;
        mapT_      = 0.0;
        mapShownT_ = 0.0;
        mapFlip_.assign(static_cast<size_t>(kMapSize) * kMapSize, 0.0f);
        // Too little energy: released at rest with potential energy V, an arm can only go over if V is
        // at least the lowest potential energy with that arm straight up.
        const dp::ArmInertia& A = sim_.model().inertia(0);
        const dp::ArmInertia& B = sim_.model().inertia(1);
        const double k1 = (A.S + B.m * A.L) * p.gravity, k2 = B.S * p.gravity, least = -std::fabs(k1 - k2);
        mapCant_.resize(static_cast<size_t>(kMapSize) * kMapSize);
        for (int py = 0; py < kMapSize; ++py)
            for (int px = 0; px < kMapSize; ++px) {
                const double th1 = ((px + 0.5) / kMapSize * 2.0 - 1.0) * kPi, th2 = (1.0 - (py + 0.5) / kMapSize * 2.0) * kPi;
                mapCant_[static_cast<size_t>(py) * kMapSize + px] = -k1 * std::cos(th1) - k2 * std::cos(th2) < least ? 1 : 0;
            }
        // A step small enough for the shorter arm's swing; more steps a pass while frames stay quick.
        const double shorter = std::min(p.arm[0].length, p.arm[1].length);
        mapH_ = std::clamp(0.015 * std::sqrt(shorter / std::max(p.gravity, 0.01)), 0.0005, 0.005);
    } else if (mapDone_) {
        return;
    } else if (dt > 0.0) {
        mapSteps_ = std::clamp(dt < 0.022 ? mapSteps_ * 1.2 : dt > 0.03 ? mapSteps_ * 0.7 : mapSteps_, 10.0, 2000.0);
    }
    if (mapT_ >= kMapSeconds - 1e-9) return;
    const int steps = static_cast<int>(std::max(1.0, std::min(mapSteps_, std::ceil((kMapSeconds - mapT_) / mapH_))));
    // The constants, as the shader's cbuffer lays them out.
    const dp::ArmInertia& A = sim_.model().inertia(0);
    const dp::ArmInertia& B = sim_.model().inertia(1);
    const double rho = p.airDensity;
    struct {
        float    mass[4], grav[4], drag[4], arms[4];
        uint32_t grid[4];
    } c{};
    c.mass[0] = static_cast<float>(A.J + B.m * A.L * A.L);
    c.mass[1] = static_cast<float>(A.L * B.S);
    c.mass[2] = static_cast<float>(B.J);
    c.mass[3] = static_cast<float>(mapH_);
    c.grav[0] = static_cast<float>((A.S + B.m * A.L) * p.gravity);
    c.grav[1] = static_cast<float>(B.S * p.gravity);
    c.grav[2] = static_cast<float>(p.jointFriction);
    c.grav[3] = static_cast<float>(mapT_);
    if (rho > 0.0) {
        for (int a = 0; a < 2; ++a) {
            const double r = p.arm[a].bobRadius;
            c.drag[a]      = static_cast<float>(r > 0.0 ? 0.5 * rho * p.sphereDragCoef * kPi * r * r : 0.0);
            c.drag[2 + a]  = static_cast<float>(0.5 * rho * p.rodDragCoef * p.arm[a].rodDiameter);
        }
    }
    c.arms[0] = static_cast<float>(p.arm[0].length);
    c.arms[1] = static_cast<float>(p.arm[1].length);
    c.grid[0] = kMapSize;
    c.grid[1] = static_cast<uint32_t>(steps);
    c.grid[2] = mapT_ == 0.0 ? 1u : 0u;
    D3D11_MAPPED_SUBRESOURCE m{};
    if (FAILED(d3dContext_->Map(mapCB_, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return;
    std::memcpy(m.pData, &c, sizeof(c));
    d3dContext_->Unmap(mapCB_, 0);
    ID3D11UnorderedAccessView* uavs[2] = {mapStateUAV_, mapFlipUAV_};
    d3dContext_->CSSetShader(mapCS_, nullptr, 0);
    d3dContext_->CSSetConstantBuffers(0, 1, &mapCB_);
    d3dContext_->CSSetUnorderedAccessViews(0, 2, uavs, nullptr);
    d3dContext_->Dispatch((kMapSize * kMapSize + 63) / 64, 1, 1);
    ID3D11UnorderedAccessView* none[2] = {nullptr, nullptr};
    d3dContext_->CSSetUnorderedAccessViews(0, 2, none, nullptr);
    d3dContext_->CSSetShader(nullptr, nullptr, 0);
    d3dContext_->CopyResource(mapStaging_, mapFlipBuf_);
    mapT_ = std::min(kMapSeconds, mapT_ + steps * mapH_);
    mapPending_  = true;
    mapPendingT_ = mapT_;
}

// Starts the pendulum at rest from these angles, as a set-up of its own, and closes the map.
void App::mapStart(double th1, double th2) {
    bool        cant = false;
    const float f    = mapValueAt(th1, th2, cant);
    pushUndo(L"starting from the map", true);
    if (agentOn_) setAgent(false);
    dp::State st;
    st.th1      = th1;
    st.th2      = th2;
    preset_     = -1;
    presetParams_ = params_;
    setupTitle_ = wfmt(L"From the map: %.0f" U_DEG L" / %.0f" U_DEG, th1 * 180.0 / kPi, th2 * 180.0 / kPi);
    setupNote_  = L"Released at rest from a point of the map of chaos (M): " + mapSays(f, cant) +
                  L", by the map's own single-precision run";
    initial_    = st;
    restart(st);
    paused_  = false;
    mapOpen_ = false;
    showNotice(L"Started from " + wfmt(L"%.0f" U_DEG L" / %.0f" U_DEG, th1 * 180.0 / kPi, th2 * 180.0 / kPi) + L": the map says " +
               mapSays(f, cant));
}

// The map, over the 3D view: the image with its axes, a readout of the point under the mouse, the
// colour scale, and how far the computation has got.
void App::drawMap() {
    fillRect(canvas_, hex(0x000000, 0.6f));
    const float cw = canvas_.right - canvas_.left, ch = canvas_.bottom - canvas_.top;
    const float side = std::floor(std::max(120.0f, std::min(ch - 208.0f, cw - 240.0f)));
    const float W = std::max(side + 120.0f, 700.0f), H = side + 214.0f;
    const float bx = canvas_.left + std::floor(0.5f * (cw - W)), by = canvas_.top + std::floor(0.5f * (ch - H));
    const D2D1_RECT_F box = D2D1::RectF(bx, by, bx + W, by + H);
    fillRound(box, 12.0f, hex(theme::kCard));
    strokeRound(box, 12.0f, hex(theme::kLine));
    const float L = bx + std::floor(0.5f * (W - side)) + 10.0f;  // (room on the left for the angles)
    text(L"Map of chaos", D2D1::RectF(bx + 24.0f, by + 14.0f, box.right - 24.0f, by + 42.0f), kFontTitle, hex(theme::kText));
    text(mapDone_ ? std::wstring(L"done") : wfmt(L"computing: %.0f of %.0f s", mapShownT_, kMapSeconds),
         D2D1::RectF(bx + 24.0f, by + 18.0f, box.right - 24.0f, by + 40.0f), kFontSmallRight, hex(mapDone_ ? theme::kGood : theme::kMuted));
    text(L"Released at rest from every pair of angles: how soon an arm first goes over the top",
         D2D1::RectF(bx + 24.0f, by + 44.0f, box.right - 24.0f, by + 62.0f), kFontSmall, hex(theme::kMuted));
    mapRect_ = D2D1::RectF(L, by + 90.0f, L + side, by + 90.0f + side);
    if (mapFailed_) {
        text(L"The map needs a Direct3D 11 graphics card (compute shaders)", mapRect_, kFontBody, hex(theme::kWarn));
    } else if (mapBitmap_) {
        dc_->DrawBitmap(mapBitmap_, mapRect_, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    } else {
        fillRect(mapRect_, hex(0x12151B));
    }
    strokeRound(mapRect_, 1.0f, hex(theme::kLine));
    // Axes: theta 1 across, theta 2 up.
    for (int k = -2; k <= 2; ++k) {
        const float fx = mapRect_.left + (k + 2) * 0.25f * side, fy = mapRect_.top + (2 - k) * 0.25f * side;
        const std::wstring v = k == 0 ? L"0" U_DEG : wfmt(L"%ls%d" U_DEG, k < 0 ? U_MINUS : L"", std::abs(k) * 90);
        line(D2D1::Point2F(fx, mapRect_.bottom), D2D1::Point2F(fx, mapRect_.bottom + 5.0f), hex(theme::kMuted));
        text(v, D2D1::RectF(fx - 30.0f, mapRect_.bottom + 6.0f, fx + 30.0f, mapRect_.bottom + 22.0f), kFontSmallCenter, hex(theme::kMuted));
        line(D2D1::Point2F(mapRect_.left - 5.0f, fy), D2D1::Point2F(mapRect_.left, fy), hex(theme::kMuted));
        text(v, D2D1::RectF(mapRect_.left - 70.0f, fy - 8.0f, mapRect_.left - 8.0f, fy + 8.0f), kFontSmallRight, hex(theme::kMuted));
    }
    text(U_THETA U_SUB1 L"  (arm 1)", D2D1::RectF(mapRect_.right - 120.0f, mapRect_.bottom + 22.0f, mapRect_.right, mapRect_.bottom + 40.0f),
         kFontSmallRight, hex(theme::kArm1));
    text(U_THETA U_SUB2 L"  (arm 2)", D2D1::RectF(mapRect_.left - 70.0f, mapRect_.top - 22.0f, mapRect_.left + 80.0f, mapRect_.top - 4.0f), kFontSmall,
         hex(theme::kArm2));
    // Where the current set-up starts: a ring.
    {
        const double i1 = wrapAngle(initial_.th1), i2 = wrapAngle(initial_.th2);
        const D2D1_POINT_2F c = D2D1::Point2F(mapRect_.left + static_cast<float>((i1 / kPi + 1.0) * 0.5) * side,
                                              mapRect_.top + static_cast<float>((1.0 - i2 / kPi) * 0.5) * side);
        circle(c, 6.0f, hex(0x000000, 0.6f), 3.0f);
        circle(c, 6.0f, hex(0xFFFFFF), 1.5f);
    }
    // The point under the mouse.
    float ty = mapRect_.bottom + 44.0f;
    double th1, th2;
    std::wstring say = L"Point at the map to read it; click to start the pendulum there";
    if (mapAngles(mouseX_, mouseY_, th1, th2)) {
        bool        cant = false;
        const float f    = mapValueAt(th1, th2, cant);
        say = wfmt(U_THETA U_SUB1 L" %.0f" U_DEG L",  " U_THETA U_SUB2 L" %.0f" U_DEG L":  ", th1 * 180.0 / kPi, th2 * 180.0 / kPi) +
              mapSays(f, cant) + L"  " U_DOT L"  click to start it";
        line(D2D1::Point2F(mouseX_, mapRect_.top), D2D1::Point2F(mouseX_, mapRect_.bottom), hex(0xFFFFFF, 0.35f));
        line(D2D1::Point2F(mapRect_.left, mouseY_), D2D1::Point2F(mapRect_.right, mouseY_), hex(0xFFFFFF, 0.35f));
    }
    text(say, D2D1::RectF(bx + 24.0f, ty, box.right - 24.0f, ty + 18.0f), kFontSmall, hex(theme::kText));
    ty += 26.0f;
    // The colour scale.
    float lx = bx + 24.0f;
    const std::wstring first = L"Goes over after";
    text(first, D2D1::RectF(lx, ty, lx + 120.0f, ty + 18.0f), kFontSmall, hex(theme::kMuted));
    lx += textWidth(first, kFontSmall) + 8.0f;
    constexpr int kSteps = 32;
    const float   gw     = 150.0f;
    for (int i = 0; i < kSteps; ++i) {
        float rgb[3];
        speedColor(1.0f - (static_cast<float>(i) + 0.5f) / kSteps, rgb);
        fillRect(D2D1::RectF(lx + gw * i / kSteps, ty + 5.0f, lx + gw * (i + 1) / kSteps + 0.5f, ty + 13.0f), D2D1::ColorF(rgb[0], rgb[1], rgb[2], 1.0f));
    }
    text(wfmt(L"%.1f s", kMapFastest), D2D1::RectF(lx - 40.0f, ty + 14.0f, lx + 40.0f, ty + 30.0f), kFontSmallCenter, hex(theme::kMuted));
    text(L"5 s", D2D1::RectF(lx + gw * 0.5f - 40.0f, ty + 14.0f, lx + gw * 0.5f + 40.0f, ty + 30.0f), kFontSmallCenter, hex(theme::kMuted));
    text(wfmt(L"%.0f s", kMapSeconds), D2D1::RectF(lx + gw - 40.0f, ty + 14.0f, lx + gw + 40.0f, ty + 30.0f), kFontSmallCenter, hex(theme::kMuted));
    lx += gw + 24.0f;
    auto swatch = [&](uint32_t c, const std::wstring& label) {
        fillRect(D2D1::RectF(lx, ty + 3.0f, lx + 12.0f, ty + 15.0f), hex(c));
        strokeRound(D2D1::RectF(lx, ty + 3.0f, lx + 12.0f, ty + 15.0f), 1.0f, hex(theme::kLine));
        text(label, D2D1::RectF(lx + 18.0f, ty, lx + 400.0f, ty + 18.0f), kFontSmall, hex(theme::kMuted));
        lx += 30.0f + textWidth(label, kFontSmall);
    };
    swatch(0x05060A, wfmt(L"not within %.0f s", kMapSeconds));
    swatch(0x262C38, L"never: too little energy");
    ty += 34.0f;
    text(L"The sliders change the map  " U_DOT L"  the ring is where the pendulum started  " U_DOT L"  M or Esc closes",
         D2D1::RectF(bx + 24.0f, ty, box.right - 24.0f, ty + 18.0f), kFontSmall, hex(theme::kFaint));
}

void App::showNotice(const std::wstring& text, bool bad) {
    notice_      = text;
    noticeBad_   = bad;
    noticeUntil_ = nowSeconds() + 4.0;
    if (hwnd_) SetTimer(hwnd_, 4, 4100, nullptr);  // to take it away while nothing else moves
}

// The notice: a small card at the top of the 3D view, under where the paused badge shows.
void App::drawNotice() {
    if (notice_.empty() || nowSeconds() >= noticeUntil_) return;
    const float w  = std::min(textWidth(notice_, kFontSmall) + 32.0f, canvas_.right - canvas_.left - 40.0f);
    const float cx = 0.5f * (canvas_.left + canvas_.right), top = canvas_.top + 56.0f;
    const D2D1_RECT_F b = D2D1::RectF(cx - 0.5f * w, top, cx + 0.5f * w, top + 32.0f);
    const uint32_t    c = noticeBad_ ? theme::kWarn : theme::kGood;
    fillRound(b, 8.0f, hex(theme::kSurface, 0.96f));
    strokeRound(b, 8.0f, hex(c, 0.7f));
    text(notice_, D2D1::RectF(b.left + 12.0f, b.top, b.right - 12.0f, b.bottom), kFontSmallCenter, hex(theme::kText));
}

// ---- Agent mode ------------------------------------------------------------------------------------
// A policy trained by ppo_train.exe (see rl/) drives motors in the pivot and in the joint. It
// runs on the pendulum it was trained on, deciding 50 times a second as in training.
void App::setAgent(bool on) {
    agentOn_           = false;
    frameEnergyNew_    = true;  // the view no longer has to allow for the motors
    agentAction_[0]    = agentAction_[1] = 0.0;
    agentUprightSince_ = -1.0;
    lqrOn_             = false;
    lqrHold_           = 0.0;
    sim_.setDrive(dp::Drive{});
    if (on) {
        chaos_ = false;  // the copies would have no motors
        pollPolicy(true);  // (re)load the file first
        agentOn_ = true;
        if (policyLoaded_) {
            takeOver();
            return;
        }
    }
    runChanged();  // the pendulum swings on, free
}

// Uses another policy file from now on (it is read by the next pollPolicy).
void App::openPolicy(const std::wstring& path) {
    wchar_t     full[MAX_PATH];
    const DWORD n = GetFullPathNameW(path.c_str(), MAX_PATH, full, nullptr);
    policyPath_   = (n > 0 && n < MAX_PATH) ? std::wstring(full, n) : path;
    policyLoaded_ = false;
    policyError_.clear();
    policySeen_ = FILETIME{};
    sim_.setDrive(dp::Drive{});
}

// Reads the policy file when it is new or has changed. Training replaces the file each time it
// finds a better policy, so the agent improves live while ppo_train runs. Looks once a second.
void App::pollPolicy(bool now) {
    const double t = nowSeconds();
    if (!now && t < policyNextCheck_) return;
    policyNextCheck_ = t + 1.0;

    HANDLE f = CreateFileW(policyPath_.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {  // not there (yet), or being replaced: a loaded policy stays in use
        const DWORD err = GetLastError();
        if (!policyLoaded_ && err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND && err != ERROR_SHARING_VIOLATION)
            policyError_ = L"the file cannot be opened";
        return;
    }
    FILETIME      stamp{};
    LARGE_INTEGER size{};
    std::string   bytes;
    bool ok = GetFileTime(f, nullptr, nullptr, &stamp) && GetFileSizeEx(f, &size) && size.QuadPart > 0 &&
              size.QuadPart < (64LL << 20);
    const bool fresh = CompareFileTime(&stamp, &policySeen_) != 0;
    if (ok && fresh) {
        bytes.resize(static_cast<size_t>(size.QuadPart));
        DWORD got = 0;
        ok = ReadFile(f, &bytes[0], static_cast<DWORD>(bytes.size()), &got, nullptr) && got == bytes.size();
    }
    CloseHandle(f);
    if (!fresh) return;
    if (!ok) {
        if (!policyLoaded_) policyError_ = L"the file cannot be read";
        return;
    }
    policySeen_ = stamp;

    rl::Checkpoint ck;
    std::string    error;
    if (!rl::checkpoint_from_bytes(bytes.data(), bytes.size(), ck, error)) {
        if (!policyLoaded_) policyError_ = widen(error);
        return;
    }
    const bool samePend = policyLoaded_ && samePendulum(policy_.cfg.env, ck.cfg.env);
    policy_       = std::move(ck);
    policyLoaded_ = true;
    policyError_.clear();
    balancer_ = policy_.cfg.env.lqr_handover ? rl::Balancer::for_task(policy_.cfg.env) : nullptr;  // designed once
    lqrOn_    = false;
    lqrHold_  = 0.0;
    agentNextControl_ = sim_.time();  // the new policy decides at the next step
    if (agentOn_ && !samePend) takeOver();
    else if (agentOn_) runChanged();
}

// Puts the trained policy's pendulum in place and lets the agent take over the motion as it is
// (or from hanging at rest after a blow-up). R then starts a swing-up from hanging at rest.
void App::takeOver() {
    const dp::Params p = policy_.cfg.env.params();
    params_ = presetParams_ = p;
    sim_.setParams(p);
    preset_ = -1;
    setupTitle_.clear();
    for (int i = 0; i < kPresetCount && preset_ < 0; ++i) {
        const Preset& pr = kPresets[i];
        if (pr.L1 == p.arm[0].length && pr.L2 == p.arm[1].length && pr.ball1 == p.arm[0].bobMass &&
            pr.ball2 == p.arm[1].bobMass && pr.rod1 == p.arm[0].rodMass && pr.rod2 == p.arm[1].rodMass &&
            pr.gravity == p.gravity && pr.friction == p.jointFriction && pr.air == p.airDensity)
            preset_ = i;
    }
    const dp::State s = sim_.diverged() ? dp::State{} : sim_.state();
    initial_ = dp::State{};
    paused_  = false;
    restart(s);
}

// Every control_dt of simulated time the policy reads the angles and angular velocities and
// picks the motor torques, which are then held until its next decision, exactly as in training.
void App::controlMotors() {
    if (!agentActive()) return;
    const double t = sim_.time();
    if (!decisionDue(t, sim_.timeStep(), agentNextControl_)) return;
    lqrOn_ = decide(sim_.state(), lqrHold_, agentAction_);
    sim_.setDrive(rl::drive_for(policy_.cfg.env, agentAction_));

    if (!rl::is_upright(policy_.cfg.env, sim_.state())) agentUprightSince_ = -1.0;
    else if (agentUprightSince_ < 0.0) agentUprightSince_ = t;
}

// Whether the agent decides at time t, for a simulation with time step h; next is when it decides
// next, and moves on when it does.
bool App::decisionDue(double t, double h, double& next) const {
    if (t + 0.5 * h < next) return false;
    const double dt = policy_.cfg.env.control_dt;
    next += dt;
    if (next <= t) next = t + dt;
    return true;
}

// The agent's clipped action for state s: near the top the LQR's, as in training (hold is its
// hysteresis), else the policy's mean action, with no exploration noise. Returns whether the LQR decided.
bool App::decide(const dp::State& s, double& hold, double* action) {
    if (balancer_ && balancer_->in_control(s, hold)) {
        balancer_->act(s, action);
        return true;
    }
    double obs[rl::kObsDim];
    rl::observe(s, obs);
    policy_.obs_norm.normalize(obs, policyObs_.row(0));
    policy_.agent.act(policyObs_, policyAct_, policyWs_);
    rl::clip_action(policy_.cfg.env, policyAct_.row(0), action);
    return false;
}

// Where the agent will take the pendulum over the next `ahead` of simulated time: its poses every
// `every`, appended to out. A copy of the simulation is driven as controlMotors drives the real one,
// with a time step of at least 2 ms, which is plenty for the view.
void App::predictPoses(double ahead, double every, std::vector<PoseSample>& out) {
    dp::Simulation sim = sim_;
    const double   h   = std::max(sim.timeStep(), 0.002);
    sim.setTimeStep(h);
    double next = agentNextControl_, hold = lqrHold_, action[rl::kMaxAct];
    std::copy(agentAction_, agentAction_ + rl::kMaxAct, action);
    const double end = sim.time() + ahead;
    for (double sample = sim.time() + every; sim.time() < end;) {
        if (decisionDue(sim.time(), h, next)) {
            decide(sim.state(), hold, action);
            sim.setDrive(rl::drive_for(policy_.cfg.env, action));
        }
        if (!sim.step()) break;
        if (sim.time() >= sample - 0.5 * h) {
            out.push_back(poseOf(sim));
            sample += every;
        }
    }
}

// Agent mode: the view follows the pendulum. It frames where the pendulum has been over the last
// kTrackBack and where the agent will take it over the next kTrackAhead (both of real time, so they
// stretch with the time scale).
void App::trackPoses() {
    const double t = sim_.time(), back = kTrackBack * timeScale_, ahead = kTrackAhead * timeScale_;
    if (!poseHistory_.empty() && t < poseHistory_.back().t) poseHistory_.clear();
    if (poseHistory_.empty() || t > poseHistory_.back().t) poseHistory_.push_back(poseOf(sim_));
    size_t old = 0;
    while (old < poseHistory_.size() && poseHistory_[old].t < t - back) ++old;
    poseHistory_.erase(poseHistory_.begin(), poseHistory_.begin() + static_cast<std::ptrdiff_t>(old));
    poses_ = poseHistory_;
    predictPoses(ahead, ahead / 30.0, poses_);
    reach_ = posesOutline(rig_, poses_);
}

// ---- Drawing primitives -----------------------------------------------------------------------------
D2D1_RECT_F intersection(const D2D1_RECT_F& a, const D2D1_RECT_F& b) {
    return D2D1::RectF(std::max(a.left, b.left), std::max(a.top, b.top), std::min(a.right, b.right), std::min(a.bottom, b.bottom));
}

// While a layer is recorded (rec_), each primitive is kept as a DrawCall instead of being drawn.
void setFloats(DrawCall& d, float a, float b, float c, float e, float r = 0.0f, float w = 0.0f) {
    d.v[0] = a;
    d.v[1] = b;
    d.v[2] = c;
    d.v[3] = e;
    d.v[4] = r;
    d.v[5] = w;
}

void App::fillRect(const D2D1_RECT_F& r, const D2D1_COLOR_F& c) {
    if (DrawCall* d = recordCall(DrawCall::kRect)) {
        setFloats(*d, r.left, r.top, r.right, r.bottom);
        d->color = c;
        return commitCall();
    }
    PROFILE(++gProfile.shapes);
    brush_->SetColor(c);
    dc_->FillRectangle(r, brush_);
}

void App::strokeRect(const D2D1_RECT_F& r, const D2D1_COLOR_F& c) {
    if (DrawCall* d = recordCall(DrawCall::kRectEdge)) {
        setFloats(*d, r.left, r.top, r.right, r.bottom);
        d->color = c;
        return commitCall();
    }
    PROFILE(++gProfile.shapes);
    brush_->SetColor(c);
    dc_->DrawRectangle(r, brush_);
}

void App::clip(const D2D1_RECT_F& r) {
    if (DrawCall* d = recordCall(DrawCall::kClip)) {
        setFloats(*d, r.left, r.top, r.right, r.bottom);
        // Where it clips (as Direct2D has it: the bounds of r transformed), for live calls within it.
        const D2D1::Matrix3x2F& m = *D2D1::Matrix3x2F::ReinterpretBaseType(&d->transform);
        const D2D1_POINT_2F     a = m.TransformPoint(D2D1::Point2F(r.left, r.top)), b = m.TransformPoint(D2D1::Point2F(r.right, r.bottom));
        D2D1_RECT_F c = D2D1::RectF(std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y));
        if (!recClips_.empty()) c = intersection(c, recClips_.back());
        recClips_.push_back(c);
        return commitCall();
    }
    dc_->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED);
}

void App::unclip() {
    if (recordCall(DrawCall::kUnclip)) {
        if (!recClips_.empty()) recClips_.pop_back();
        return commitCall();
    }
    dc_->PopAxisAlignedClip();
}

void App::fillRound(const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& c) {
    if (DrawCall* d = recordCall(DrawCall::kRound)) {
        setFloats(*d, r.left, r.top, r.right, r.bottom, radius);
        d->color = c;
        return commitCall();
    }
    PROFILE(++gProfile.shapes);
    brush_->SetColor(c);
    dc_->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), brush_);
}

void App::strokeRound(const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& c, float width) {
    if (DrawCall* d = recordCall(DrawCall::kRoundEdge)) {
        setFloats(*d, r.left, r.top, r.right, r.bottom, radius, width);
        d->color = c;
        return commitCall();
    }
    PROFILE(++gProfile.shapes);
    brush_->SetColor(c);
    dc_->DrawRoundedRectangle(D2D1::RoundedRect(r, radius, radius), brush_, width);
}

void App::line(D2D1_POINT_2F a, D2D1_POINT_2F b, const D2D1_COLOR_F& c, float width, ID2D1StrokeStyle* style) {
    if (DrawCall* d = recordCall(DrawCall::kLine)) {
        setFloats(*d, a.x, a.y, b.x, b.y, 0.0f, width);
        d->color = c;
        d->style = style;
        return commitCall();
    }
    PROFILE(++gProfile.shapes);
    brush_->SetColor(c);
    dc_->DrawLine(a, b, brush_, width, style);
}

void App::disc(D2D1_POINT_2F p, float r, const D2D1_COLOR_F& c) {
    if (DrawCall* d = recordCall(DrawCall::kDisc)) {
        setFloats(*d, p.x, p.y, 0.0f, 0.0f, r);
        d->color = c;
        return commitCall();
    }
    PROFILE(++gProfile.shapes);
    brush_->SetColor(c);
    dc_->FillEllipse(D2D1::Ellipse(p, r, r), brush_);
}

void App::circle(D2D1_POINT_2F p, float r, const D2D1_COLOR_F& c, float width, ID2D1StrokeStyle* style) {
    if (DrawCall* d = recordCall(DrawCall::kCircle)) {
        setFloats(*d, p.x, p.y, 0.0f, 0.0f, r, width);
        d->color = c;
        d->style = style;
        return commitCall();
    }
    PROFILE(++gProfile.shapes);
    brush_->SetColor(c);
    dc_->DrawEllipse(D2D1::Ellipse(p, r, r), brush_, width, style);
}

void App::polyline(const std::vector<D2D1_POINT_2F>& pts, const D2D1_COLOR_F& c, float width, ID2D1StrokeStyle* style) {
    if (pts.size() < 2) return;
    PROFILE(++gProfile.geometries; gProfile.points += static_cast<unsigned>(pts.size()));
    ID2D1PathGeometry* geometry = nullptr;
    if (FAILED(d2d_->CreatePathGeometry(&geometry))) return;
    ID2D1GeometrySink* sink = nullptr;
    if (SUCCEEDED(geometry->Open(&sink))) {
        sink->BeginFigure(pts[0], D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddLines(pts.data() + 1, static_cast<UINT32>(pts.size() - 1));
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        const HRESULT hr = sink->Close();
        safeRelease(sink);
        if (SUCCEEDED(hr)) {
            brush_->SetColor(c);
            dc_->DrawGeometry(geometry, brush_, width, style);
        }
    }
    safeRelease(geometry);
}

void App::polygon(const D2D1_POINT_2F* pts, UINT32 n, const D2D1_COLOR_F& fill, const D2D1_COLOR_F& edge) {
    if (DrawCall* d = recordCall(DrawCall::kPolygon)) {
        d->points.assign(pts, pts + n);
        d->color = fill;
        d->edge  = edge;
        return commitCall();
    }
    PROFILE(++gProfile.geometries; gProfile.points += n);
    ID2D1PathGeometry* geometry = nullptr;
    if (FAILED(d2d_->CreatePathGeometry(&geometry))) return;
    ID2D1GeometrySink* sink = nullptr;
    if (SUCCEEDED(geometry->Open(&sink))) {
        sink->BeginFigure(pts[0], D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLines(pts + 1, n - 1);
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        const HRESULT hr = sink->Close();
        safeRelease(sink);
        if (SUCCEEDED(hr)) {
            brush_->SetColor(fill);
            dc_->FillGeometry(geometry, brush_);
            brush_->SetColor(edge);
            dc_->DrawGeometry(geometry, brush_, 1.0f);
        }
    }
    safeRelease(geometry);
}

const TextEntry* App::shapedText(const std::wstring& s, FontId f) {
    std::unordered_map<std::wstring, TextEntry>& cache = textCache_[f];
    auto it = cache.find(s);
    if (it == cache.end()) {
        TextEntry e;
        // A zero-size layout box: the text is positioned by hand in text() using its metrics.
        PROFILE(++gProfile.layouts; ULONG64 c0 = 0; QueryThreadCycleTime(GetCurrentThread(), &c0);
                gProfile.newLayouts += L"[" + s + L"] ");
        if (FAILED(dwrite_->CreateTextLayout(s.c_str(), static_cast<UINT32>(s.size()), font_[f], 0.0f, 0.0f, &e.layout)))
            return nullptr;
        e.layout->GetMetrics(&e.metrics);
        PROFILE(ULONG64 c1 = 0; QueryThreadCycleTime(GetCurrentThread(), &c1); gProfile.layoutCycles += c1 - c0);
        it = cache.emplace(s, e).first;
    }
    it->second.lastUsed = frameCounter_;
    return &it->second;
}

void App::trimTextCache(bool all) {
    for (std::unordered_map<std::wstring, TextEntry>& cache : textCache_) {
        for (auto it = cache.begin(); it != cache.end();) {
            if (all || frameCounter_ - it->second.lastUsed > 3) {
                it->second.layout->Release();
                it = cache.erase(it);
            } else {
                ++it;
            }
        }
    }
}

// Draws a single line of text aligned inside r (horizontally as the font specifies, vertically centred).
void App::text(const std::wstring& s, const D2D1_RECT_F& r, FontId f, const D2D1_COLOR_F& c) {
    if (DrawCall* d = recordCall(DrawCall::kText)) {
        setFloats(*d, r.left, r.top, r.right, r.bottom);
        d->font  = static_cast<uint8_t>(f);
        d->color = c;
        d->text  = s;
        if (f != kFontHelp) shapedText(s, f);  // keeps its layout in the cache, for when the layer is drawn again
        return commitCall();
    }
    brush_->SetColor(c);
    if (f == kFontHelp) {  // wrapped paragraph: drawn rarely, no caching needed
        dc_->DrawText(s.c_str(), static_cast<UINT32>(s.size()), font_[f], &r, brush_);
        return;
    }
    PROFILE(++gProfile.texts);
    const TextEntry* e = shapedText(s, f);
    if (!e) return;
    const DWRITE_TEXT_METRICS& m = e->metrics;
    float x = r.left;
    if (fontAlign_[f] == DWRITE_TEXT_ALIGNMENT_TRAILING) x = r.right - m.width;
    else if (fontAlign_[f] == DWRITE_TEXT_ALIGNMENT_CENTER) x = (r.left + r.right - m.width) * 0.5f;
    const float y = (r.top + r.bottom - m.height) * 0.5f;
    dc_->DrawTextLayout(D2D1::Point2F(x - m.left, y - m.top), e->layout, brush_);
}

float App::textWidth(const std::wstring& s, FontId f) {
    const TextEntry* e = shapedText(s, f);
    return e ? e->metrics.widthIncludingTrailingWhitespace : 0.0f;
}

// ---- Retained drawing (see RetainedLayer) ----------------------------------------------------------------
// The calls between beginLayer and endLayer are recorded; endLayer draws them.
void App::beginLayer(RetainedLayer& l, const D2D1_RECT_F& area) {
    const float       s = dpi_ / 96.0f, e = 1e-3f;  // (an edge on a whole pixel stays there, whatever the rounding)
    const D2D1_RECT_F a = D2D1::RectF(std::floor(area.left * s + e) / s, std::floor(area.top * s + e) / s,
                                      std::ceil(area.right * s - e) / s, std::ceil(area.bottom * s - e) / s);
    if (std::memcmp(&a, &l.area, sizeof(a)) != 0) l.valid = false;  // what the bitmap has is elsewhere
    l.area = a;
    l.count   = 0;
    l.changed = false;
    l.liveCount = 0;
    rec_      = &l;
    recClips_.clear();
}

// The call to fill in while a layer is recorded (then commitCall), with the transform in force; else null.
DrawCall* App::recordCall(DrawCall::Kind kind) {
    if (!rec_) return nullptr;
    DrawCall& d = call_;
    d.kind      = kind;
    d.font      = 0;
    dc_->GetTransform(&d.transform);
    std::fill(std::begin(d.v), std::end(d.v), 0.0f);
    d.color = d.edge = D2D1_COLOR_F{};
    d.style          = nullptr;
    d.text.clear();
    d.points.clear();
    d.clip = live_ ? (recClips_.empty() ? rec_->area : intersection(rec_->area, recClips_.back())) : D2D1_RECT_F{};
    return &d;
}

// Keeps the call recorded: a live one to draw this frame; a still one in its place in the list,
// noting whether it differs from the one there last frame. (Assigning reuses the strings' memory.)
void App::commitCall() {
    RetainedLayer& l = *rec_;
    if (live_) {
        if (l.liveCount == l.live.size()) l.live.push_back(call_);
        else l.live[l.liveCount] = call_;
        ++l.liveCount;
        return;
    }
    if (l.count == l.calls.size()) {
        l.calls.push_back(call_);
        l.changed = true;
    } else if (!(l.calls[l.count] == call_)) {
        l.calls[l.count] = call_;
        l.changed        = true;
    }
    ++l.count;
}

void App::play(const DrawCall& d) {
    const D2D1_RECT_F r = D2D1::RectF(d.v[0], d.v[1], d.v[2], d.v[3]);
    switch (d.kind) {
    case DrawCall::kRect: fillRect(r, d.color); break;
    case DrawCall::kRectEdge: strokeRect(r, d.color); break;
    case DrawCall::kClip: clip(r); break;
    case DrawCall::kUnclip: unclip(); break;
    case DrawCall::kRound: fillRound(r, d.v[4], d.color); break;
    case DrawCall::kRoundEdge: strokeRound(r, d.v[4], d.color, d.v[5]); break;
    case DrawCall::kLine: line(D2D1::Point2F(d.v[0], d.v[1]), D2D1::Point2F(d.v[2], d.v[3]), d.color, d.v[5], d.style); break;
    case DrawCall::kDisc: disc(D2D1::Point2F(d.v[0], d.v[1]), d.v[4], d.color); break;
    case DrawCall::kCircle: circle(D2D1::Point2F(d.v[0], d.v[1]), d.v[4], d.color, d.v[5], d.style); break;
    case DrawCall::kPolygon: polygon(d.points.data(), static_cast<UINT32>(d.points.size()), d.color, d.edge); break;
    case DrawCall::kText: text(d.text, r, static_cast<FontId>(d.font), d.color); break;
    }
}

// Text that changes from frame to frame: drawn over the layer's bitmap.
void App::liveText(const std::wstring& s, const D2D1_RECT_F& r, FontId f, const D2D1_COLOR_F& c) {
    live_ = true;
    text(s, r, f, c);
    live_ = false;
}

// The bitmap the layers keep their still parts in (see RetainedLayer), each in its own area. It is as
// big as the window, so that they are drawn into it at the same places and with the same transforms
// as into the window: text snaps to the same pixels. Called before a frame is drawn: when it is made
// again (the window's size changed), the layers draw theirs again.
bool App::prepareRetained() {
    if (!target_) return false;
    const D2D1_SIZE_U size = target_->GetPixelSize();
    if (retained_) {
        const D2D1_SIZE_U have = retained_->GetPixelSize();
        float             dx = 0.0f, dy = 0.0f;
        retained_->GetDpi(&dx, &dy);
        if (have.width == size.width && have.height == size.height && dx == dpi_) return true;
        safeRelease(retained_);
    }
    for (RetainedLayer* l : {&panelLayer_, &overlayLayer_, &energyLayer_, &phaseLayer_}) l->valid = false;
    D2D1_BITMAP_PROPERTIES1 bp{};
    bp.pixelFormat   = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
    bp.dpiX          = dpi_;
    bp.dpiY          = dpi_;
    bp.bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET;
    if (FAILED(dc_->CreateBitmap(size, nullptr, 0, &bp, &retained_))) retained_ = nullptr;
    return retained_ != nullptr;
}

// Draws the layer recorded: its still part from the bitmap while it is the same as last frame (drawn
// into the bitmap first when it changed), clipped to its area; then its live part, each call clipped
// as it was when recorded.
void App::endLayer(RetainedLayer& l) {
    rec_ = nullptr;
    if (l.count != l.calls.size()) {  // fewer calls than last frame
        l.calls.resize(l.count);
        l.changed = true;
    }
    l.changes = l.changed ? l.changes + 1 : 0;
    if (l.changed) l.valid = false;
    const D2D1::Matrix3x2F identity = D2D1::Matrix3x2F::Identity();
    // A change now and then is drawn into the bitmap; one every frame (a slider being dragged, the
    // view turning) is drawn straight into the window instead, which saves drawing it twice.
    if (!l.valid && l.changes < 2 && retained_ && l.area.right > l.area.left && l.area.bottom > l.area.top) {
        PROFILE(++gProfile.layerBitmaps);
        dc_->SetTarget(retained_);
        dc_->SetTransform(identity);
        dc_->PushAxisAlignedClip(l.area, D2D1_ANTIALIAS_MODE_ALIASED);
        const D2D1_COLOR_F clear{0.0f, 0.0f, 0.0f, 0.0f};
        dc_->Clear(&clear);  // (within the clip)
        for (const DrawCall& d : l.calls) {
            dc_->SetTransform(d.transform);
            play(d);
        }
        dc_->SetTransform(identity);
        dc_->PopAxisAlignedClip();
        dc_->SetTarget(target_);
        l.valid = true;
        for (RetainedLayer* o : {&panelLayer_, &overlayLayer_, &energyLayer_, &phaseLayer_})  // (focus mode: the
            if (o != &l && o->area.left < l.area.right && l.area.left < o->area.right &&     //  view has the window)
                o->area.top < l.area.bottom && l.area.top < o->area.bottom)
                o->valid = false;
    }
    dc_->SetTransform(identity);
    dc_->PushAxisAlignedClip(l.area, D2D1_ANTIALIAS_MODE_ALIASED);
    if (l.valid) {
        dc_->DrawBitmap(retained_, &l.area, 1.0f, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, &l.area, nullptr);
    } else {
        PROFILE(++gProfile.layerDirect);
        for (const DrawCall& d : l.calls) {
            dc_->SetTransform(d.transform);
            play(d);
        }
    }
    dc_->SetTransform(identity);
    dc_->PopAxisAlignedClip();
    for (size_t i = 0; i < l.liveCount;) {
        const D2D1_RECT_F c = l.live[i].clip;
        dc_->PushAxisAlignedClip(c, D2D1_ANTIALIAS_MODE_ALIASED);
        for (; i < l.liveCount && std::memcmp(&l.live[i].clip, &c, sizeof(c)) == 0; ++i) {
            dc_->SetTransform(l.live[i].transform);
            play(l.live[i]);
        }
        dc_->SetTransform(identity);
        dc_->PopAxisAlignedClip();
    }
}

// ---- Coordinates -------------------------------------------------------------------------------------
D2D1_POINT_2F App::toPanel(float x, float y) const {
    return D2D1::Point2F((x - panel_.left) / panelScale_, (y + panelScroll_) / panelScale_);
}

bool App::inCanvas(float x, float y) const {
    return x >= canvas_.left && x < canvas_.right && y >= canvas_.top && y < canvas_.bottom;
}

// ---- 3D view: navigation -------------------------------------------------------------------------------
// Blender's turntable navigation: the view orbits a target point and keeps the world's Z axis up.
// The axis views (numpad 1, 3, 7 or the gizmo) switch to an orthographic projection, and orbiting
// away from one switches back (auto perspective). Views change smoothly (smooth view).
v3d::Camera App::cameraFor(const View& v) const {
    const float s = dpi_ / 96.0f;
    const int   w = std::max(1, static_cast<int>(std::lround((canvas_.right - canvas_.left) * s)));
    const int   h = std::max(1, static_cast<int>(std::lround((canvas_.bottom - canvas_.top) * s)));
    v3d::Camera c;
    c.yaw    = v.yaw;
    c.pitch  = v.pitch;
    c.dist   = v.dist;
    c.target = v.target;
    c.ortho  = ortho_;
    // A 50 mm lens on a 36 mm sensor across the wider side, as in Blender's viewport.
    const float aspect = static_cast<float>(w) / static_cast<float>(h), t = 18.0f / 50.0f;
    c.fovY = 2.0f * std::atan(aspect >= 1.0f ? t / aspect : t);
    c.update(w, h);
    return c;
}

bool App::sameView(const View& a, const View& b) {
    return a.yaw == b.yaw && a.pitch == b.pitch && a.dist == b.dist && a.target.x == b.target.x &&
           a.target.y == b.target.y && a.target.z == b.target.z;
}

bool App::viewMoving() const { return !sameView(view_, viewGoal_); }

// Sets the goal view's distance and target so that the rig, and everywhere the arms can get with the
// energy the view is framed for, are as large as they fit in the canvas, in its middle. In a close-up
// of the pendulum balancing, and while the view follows it in agent mode, the top of the post stands
// in for the rest of the rig.
void App::frameGoal() {
    const float W = canvas_.right - canvas_.left, Hc = canvas_.bottom - canvas_.top;
    if (W < 40.0f || Hc < 40.0f) return;
    View probe   = viewGoal_;
    probe.dist   = 1.0f;
    probe.target = {};
    const v3d::Camera c = cameraFor(probe);

    v3d::V3 pts[2 * kRigFramePoints];
    int     n = rigFramePoints(rig_, reach_, closeUp_ || track_, pts);
    if (track_) {
        // Following the pendulum, the view is no closer than the close-up: the close-up's room, moved
        // to the middle of the pendulum's, has to fit as well.
        const int m = rigFramePoints(rig_, upright_, true, pts + n);
        auto centre = [](const v3d::V3* q, int count) {
            v3d::V3 lo = q[0], hi = q[0];
            for (int i = 1; i < count; ++i) {
                lo = {std::min(lo.x, q[i].x), std::min(lo.y, q[i].y), std::min(lo.z, q[i].z)};
                hi = {std::max(hi.x, q[i].x), std::max(hi.y, q[i].y), std::max(hi.z, q[i].z)};
            }
            return (lo + hi) * 0.5f;
        };
        const v3d::V3 shift = centre(pts, n) - centre(pts + n, m);
        for (int i = n; i < n + m; ++i) pts[i] = pts[i] + shift;
        n += m;
    }
    v3d::V3 mid;
    for (int i = 0; i < n; ++i) mid = mid + pts[i];
    mid = mid * (1.0f / static_cast<float>(n));
    float px[2 * kRigFramePoints], py[2 * kRigFramePoints], pz[2 * kRigFramePoints];
    for (int i = 0; i < n; ++i) {
        const v3d::V3 d = pts[i] - mid;
        px[i] = v3d::dot(d, c.right);
        py[i] = v3d::dot(d, c.up);
        pz[i] = v3d::dot(d, c.back);
    }
    // The part of the canvas to fill, in normalised device coordinates (-1 .. 1, y up). The top of
    // the reach comes up beside the view's name and the set-up's, at the top left (drawCanvasInfo).
    // At the bottom is the line of hints. At the sides, room for the gizmo's column at the right and a
    // little on the left, shared out evenly so that the rig stands in the middle (the gizmo is at the
    // top, and where the room at the sides limits the size, as in the top view, the rig's ends are
    // half way down).
    const float left = std::min(74.0f, 0.125f * W), right = left;
    const float top = std::min(16.0f, 0.04f * Hc), bottom = std::min(30.0f, 0.06f * Hc);
    const float x0 = -1.0f + 2.0f * left / W, x1 = 1.0f - 2.0f * right / W;
    const float y0 = -1.0f + 2.0f * bottom / Hc, y1 = 1.0f - 2.0f * top / Hc;

    // From distance d, with the target moved by (sx, sy) across the view, point i shows at
    //   ((px - sx) / (k tanX), (py - sy) / (k tanY)),  k = d - pz  (orthographic: k = d).
    float sx = 0.0f, sy = 0.0f;
    auto  fits = [&](float d) {
        sx = sy = 0.0f;
        for (int pass = 0;; ++pass) {
            float lx = 1e30f, hx = -1e30f, ly = 1e30f, hy = -1e30f;
            for (int i = 0; i < n; ++i) {
                const float k = ortho_ ? d : d - pz[i];
                if (k < 0.05f * d) return false;  // the point would be beside or behind the eye
                const float x = (px[i] - sx) / (k * c.tanX), y = (py[i] - sy) / (k * c.tanY);
                lx = std::min(lx, x);
                hx = std::max(hx, x);
                ly = std::min(ly, y);
                hy = std::max(hy, y);
            }
            if (pass == 3) return hx - lx <= x1 - x0 && hy - ly <= y1 - y0;
            sx += 0.5f * ((lx + hx) - (x0 + x1)) * d * c.tanX;  // centre the picture in the free part
            sy += 0.5f * ((ly + hy) - (y0 + y1)) * d * c.tanY;
        }
    };
    float lo = 0.0f, hi = 1.0f;
    for (int i = 0; i < 40 && !fits(hi); ++i) hi *= 2.0f;
    for (int i = 0; i < 32; ++i) {
        const float m = 0.5f * (lo + hi);
        if (fits(m)) hi = m;
        else lo = m;
    }
    fits(hi);
    viewGoal_.dist   = hi;
    viewGoal_.target = mid + c.right * sx + c.up * sy;
}

// Home: shows the whole rig again, and keeps it in view as it changes size.
void App::frameAll() {
    autoFrame_ = true;
    pushIn_    = false;
    frameGoal();
}

// The view the program starts with (numpad 0): the rig from the front, a little to the right and above.
void App::cameraView() {
    viewGoal_.yaw   = view_.yaw + static_cast<float>(std::remainder(kCameraYaw - view_.yaw, dp::kTwoPi));
    viewGoal_.pitch = kCameraPitch;
    cameraView_ = true;
    axisView_   = 0;
    ortho_      = false;
    autoOrtho_  = false;
    frameAll();
}

// Looks along an axis: 1 right, 2 left, 3 back, 4 front, 5 top, 6 bottom (the gizmo's items + 1).
void App::snapView(int v) {
    static const float kYaw[6]   = {0.5f * v3d::kPiF, -0.5f * v3d::kPiF, v3d::kPiF, 0.0f, 0.0f, 0.0f};
    static const float kPitch[6] = {0.0f, 0.0f, 0.0f, 0.0f, 0.5f * v3d::kPiF, -0.5f * v3d::kPiF};
    viewGoal_.yaw   = view_.yaw + static_cast<float>(std::remainder(kYaw[v - 1] - view_.yaw, dp::kTwoPi));
    viewGoal_.pitch = kPitch[v - 1];
    axisView_   = v;
    cameraView_ = false;
    if (!ortho_) {
        ortho_     = true;
        autoOrtho_ = true;
    }
    if (autoFrame_) frameGoal();
}

// Orbits with the mouse: the world turns with it, 0.4 degrees per DIP, like Blender's turntable.
void App::orbit(float dx, float dy) {
    const float k = 0.4f * v3d::kPiF / 180.0f;
    view_.yaw  -= dx * k;
    view_.pitch = std::clamp(view_.pitch + dy * k, -0.5f * v3d::kPiF, 0.5f * v3d::kPiF);
    viewGoal_.yaw   = view_.yaw;
    viewGoal_.pitch = view_.pitch;
    axisView_   = 0;
    cameraView_ = false;
    if (autoOrtho_) {
        ortho_     = false;
        autoOrtho_ = false;
    }
}

// Orbits by a step (numpad 2, 4, 6, 8), smoothly.
void App::orbitStep(float yaw, float pitch) {
    viewGoal_.yaw  += yaw;
    viewGoal_.pitch = std::clamp(viewGoal_.pitch + pitch, -0.5f * v3d::kPiF, 0.5f * v3d::kPiF);
    axisView_   = 0;
    cameraView_ = false;
    if (autoOrtho_) {
        ortho_     = false;
        autoOrtho_ = false;
    }
}

// Pans with the mouse: the world moves with it.
void App::pan(float dx, float dy) {
    const v3d::Camera c = cameraFor(view_);
    const float       w = c.pixelSize(view_.dist) * dpi_ / 96.0f;  // metres per DIP at the target
    view_.target     = view_.target - c.right * (dx * w) + c.up * (dy * w);
    viewGoal_.target = view_.target;
    autoFrame_  = false;
    cameraView_ = false;
}

// Zooms towards the target: smoothly for the wheel and the keys, at once when dragging.
void App::zoomBy(float factor, bool smooth) {
    if (smooth) {
        viewGoal_.dist = std::clamp(viewGoal_.dist * factor, 0.02f, 500.0f);
    } else {
        view_.dist     = std::clamp(view_.dist * factor, 0.02f, 500.0f);
        viewGoal_.dist = view_.dist;
    }
    autoFrame_  = false;
    cameraView_ = false;
}

void App::setOrtho(bool on) {
    ortho_      = on;
    autoOrtho_  = false;
    cameraView_ = cameraView_ && !on;
    if (autoFrame_) frameGoal();
}

std::wstring App::viewName() const {
    static const wchar_t* const kNames[7] = {L"User", L"Right", L"Left", L"Back", L"Front", L"Top", L"Bottom"};
    return std::wstring(cameraView_ ? L"Camera" : kNames[axisView_]) + (ortho_ ? L" Orthographic" : L" Perspective");
}

// Eases the view towards its goal, and frames the rig again when it changes size or energy.
void App::updateCamera(double dt) {
    const dp::Params& p = sim_.params();
    rig_ = rigFor(p);
    // The energy the view is framed for. Without motors the pendulum can only lose energy, so the view
    // is framed for what it has when it is started, thrown or changed, and stays put as it slows down
    // (it widens if the integrator's error adds energy). It stays as it is while a ball is held. The
    // agent's motors can take the pendulum anywhere.
    const double e = sim_.energy().total();
    if (agentOn_ || !std::isfinite(e)) {
        frameEnergy_ = std::numeric_limits<double>::infinity();
    } else if (dragBall_ == 0 && (frameEnergyNew_ || e > frameEnergy_ * 1.002 + 1e-6)) {
        frameEnergy_    = e;
        frameEnergyNew_ = false;
    }
    // Balanced upright, the pendulum needs only the top of that room: once the agent has held it there
    // for kCloseUpAfter, the view closes in on it (slowly, below). It pulls back as soon as the
    // pendulum leaves upright or moves fast, as when it is thrown or reset, but not for a nudge the
    // agent takes in its stride. While a ball is held, the view stays as it is.
    const bool wasCloseUp = closeUp_;
    if (dragBall_ == 0) {
        const dp::State& st     = sim_.state();
        const bool       steady = agentActive() && rl::is_upright(policy_.cfg.env, st) &&
                                  std::fabs(st.w1) <= kCloseUpSpin && std::fabs(st.w2) <= kCloseUpSpin;
        closeUp_ = steady && (closeUp_ || (agentUprightSince_ >= 0.0 && sim_.time() - agentUprightSince_ >= kCloseUpAfter));
        // Until then (swinging up, or thrown off balance), the view follows the pendulum (trackPoses).
        track_ = agentActive() && autoFrame_ && !closeUp_;
    }
    const float key[18] = {rig_.S, rig_.H, rig_.y2, rig_.r1, rig_.r2, rig_.baseHalf.x, rig_.baseHalf.y,
                           canvas_.right - canvas_.left, canvas_.bottom - canvas_.top,
                           static_cast<float>(p.arm[0].length), static_cast<float>(p.arm[0].bobMass),
                           static_cast<float>(p.arm[1].bobMass), static_cast<float>(p.arm[0].rodMass),
                           static_cast<float>(p.arm[1].rodMass), static_cast<float>(p.gravity),
                           static_cast<float>(frameEnergy_), closeUp_ ? 1.0f : 0.0f, track_ ? 1.0f : 0.0f};
    const bool changed = !std::equal(key, key + 18, frameKey_);
    std::copy(key, key + 18, frameKey_);
    if (changed) {
        upright_ = uprightOutline(p, rig_, kCloseUpTilt);
        reach_   = closeUp_ ? upright_ : reachOutline(p, rig_, frameEnergy_);
    }
    bool refit = changed;
    if (track_ && dragBall_ == 0 && (changed || sim_.time() != trackTime_)) {  // it has moved on
        trackTime_ = sim_.time();
        trackPoses();
        refit = true;
    }
    if (!viewReady_) {  // the first frame: the camera view
        cameraView();
        view_      = viewGoal_;
        viewReady_ = true;
    } else if (refit && autoFrame_) {
        frameGoal();
        if (closeUp_ && !wasCloseUp) {
            pushIn_   = true;
            pushGoal_ = viewGoal_;
        }
    }
    if (dt <= 0.0) return;
    // The view eases towards its goal as Blender's smooth view does, in about a quarter of a second;
    // closing in on the balancing pendulum takes it a little over a second. Following the pendulum, it
    // widens as fast but closes in as slowly, so that it does not pump in and out.
    if (pushIn_ && (!sameView(viewGoal_, pushGoal_) || !viewMoving())) pushIn_ = false;
    const float fast = static_cast<float>(1.0 - std::exp(-dt * 12.0)), slow = static_cast<float>(1.0 - std::exp(-dt * 3.0));
    const float k    = pushIn_ ? slow : fast;
    auto        ease = [k](float& a, float b, float eps) { a = std::fabs(b - a) <= eps ? b : a + (b - a) * k; };
    ease(view_.yaw, viewGoal_.yaw, 1e-4f);
    ease(view_.pitch, viewGoal_.pitch, 1e-4f);
    const float ld = std::log(view_.dist), lg = std::log(viewGoal_.dist);  // zoom at an even pace
    const float kd = pushIn_ || (track_ && lg < ld) ? slow : fast;
    view_.dist = std::fabs(lg - ld) <= 1e-4f ? viewGoal_.dist : std::exp(ld + (lg - ld) * kd);
    const float eps = 1e-4f * view_.dist;
    ease(view_.target.x, viewGoal_.target.x, eps);
    ease(view_.target.y, viewGoal_.target.y, eps);
    ease(view_.target.z, viewGoal_.target.z, eps);
}

// ---- 3D view: drawing ------------------------------------------------------------------------------------
// Draws the world straight into the back buffer: the stand, the arms and balls with their outlines,
// the soft shadows of a light above to the front left, the floor grid, the trail and the motors'
// torques.
bool App::drawWorld() {
    camera_ = cameraFor(view_);
    if (!renderer_.ready()) return false;
    using v3d::V3;
    const v3d::Camera&   cam = camera_;
    const float          s   = dpi_ / 96.0f;  // pixels per DIP
    const Rig&           g   = rig_;
    const dp::Kinematics k   = dp::kinematics(sim_.model(), sim_.state());
    const V3 pivot{0.0f, g.y1, g.H};
    const V3 ball1{static_cast<float>(k.joint.x), g.y1, g.H + static_cast<float>(k.joint.y)};
    const V3 hub2{ball1.x, g.y2, ball1.z};  // arm 2 turns here, on the axle out of ball 1
    const V3 ball2{static_cast<float>(k.tip.x), g.y2, g.H + static_cast<float>(k.tip.y)};
    // True sizes, but never thinner on screen than a few DIPs (radius: balls 7, rods 1.5, wires 1).
    auto atLeast = [&](float r, V3 at, float dips) {
        return std::max(r, dips * s * cam.pixelSize(std::max(cam.depthOf(at), 1e-3f)));
    };
    const float rb1 = atLeast(g.r1, ball1, 7.0f), rb2 = atLeast(g.r2, ball2, 7.0f);
    const float rr1 = atLeast(g.rod1, (pivot + ball1) * 0.5f, g.wire1 ? 1.0f : 1.5f);
    const float rr2 = atLeast(g.rod2, (hub2 + ball2) * 0.5f, g.wire2 ? 1.0f : 1.5f);

    // Agent mode: a motor behind the bearing block turns arm 1, one on the elbow axle turns arm 2.
    const rl::EnvConfig* env      = agentActive() ? &policy_.cfg.env : nullptr;
    const bool           shoulder = env && env->torque1 > 0.0, elbow = env && env->torque2 > 0.0;
    const V3 dy1{0.0f, 0.5f * g.hubT, 0.0f}, dy2{0.0f, 0.5f * g.hub2T, 0.0f};
    const V3 bearing{0.0f, g.block.y - g.blockHalf.y, g.H};  // where the shoulder axle leaves the block
    const V3 motor1a{0.0f, g.block.y + g.blockHalf.y, g.H}, motor1b = motor1a + V3{0.0f, 1.6f * g.u, 0.0f};
    const V3 motor2a{ball1.x, g.y1 - 0.8f * g.r1, ball1.z}, motor2b{ball1.x, g.y2 + 0.5f * g.hub2T + 0.08f * g.u, ball1.z};
    const float motor2R = std::min(std::max(1.8f * g.axle2R, 0.32f * g.u), std::max(0.9f * g.r1, 1.5f * g.axle2R));

    v3d::FrameInputs in;
    in.bgTop          = v3d::srgb(theme::kViewTop);
    in.bgBottom       = v3d::srgb(theme::kViewBottom);
    in.keyDir         = v3d::normalize({-0.45f, -0.55f, 1.0f});
    in.keyIntensity   = 0.85f;
    in.shadowStrength = 0.45f;
    auto caster = [&in](V3 a, V3 b, float r) -> uint32_t {  // a shadow caster, and its bit for the self mask
        if (in.casterCount >= v3d::kMaxCasters) return 0u;
        in.casters[in.casterCount] = {a, b, r};
        return 1u << in.casterCount++;
    };
    const uint32_t cBall1  = caster(ball1, ball1, rb1), cBall2 = caster(ball2, ball2, rb2);
    const uint32_t cRod1   = caster(pivot, ball1, rr1), cRod2 = caster(hub2, ball2, rr2);
    const uint32_t cHub1   = caster(pivot, pivot, 0.85f * g.hubR), cHub2 = caster(hub2, hub2, 0.85f * g.hub2R);
    const uint32_t cAxle1  = caster(bearing, pivot, g.axleR), cAxle2 = caster(ball1, hub2, g.axle2R);
    const uint32_t cPost   = caster({0.0f, g.post.y, g.baseT}, {0.0f, g.post.y, g.H}, 1.1f * g.postHalf.x);
    const uint32_t cBlock  = caster(g.block, g.block, 1.2f * g.blockHalf.x);
    const uint32_t cMotor1 = shoulder ? caster(motor1a, motor1b, 0.75f * g.u) : 0u;
    const uint32_t cMotor2 = elbow ? caster(motor2a, motor2b, motor2R) : 0u;
    in.aoRect[0]  = g.base.x - g.baseHalf.x;  // the base plate darkens the floor around it
    in.aoRect[1]  = g.base.y - g.baseHalf.y;
    in.aoRect[2]  = g.base.x + g.baseHalf.x;
    in.aoRect[3]  = g.base.y + g.baseHalf.y;
    in.aoReach    = 0.05f * g.S + 4.0f * g.u;
    in.aoStrength = 0.35f;
    in.edgeReach    = g.baseT;  // the plate's edge on the floor, and its sides, darken where they meet
    in.edgeStrength = 0.6f;
    in.footRect[0]  = g.post.x - g.postHalf.x;  // and the plate and the post where the post stands
    in.footRect[1]  = g.post.y - g.postHalf.y;
    in.footRect[2]  = g.post.x + g.postHalf.x;
    in.footRect[3]  = g.post.y + g.postHalf.y;
    in.footZ        = g.baseT;
    in.footReach    = 4.0f * g.postHalf.x;
    in.footStrength = 0.6f;

    // The floor grid, with Blender's red X and green Y axis lines. In an axis view the grid lies in
    // the view's plane instead, behind everything.
    const V3 X{1.0f, 0.0f, 0.0f}, Y{0.0f, 1.0f, 0.0f}, Z{0.0f, 0.0f, 1.0f};
    in.grid.u      = X;
    in.grid.v      = Y;
    in.grid.uColor = v3d::rgba(theme::kAxisX, 0.85f);
    in.grid.vColor = v3d::rgba(theme::kAxisY, 0.85f);
    if (ortho_ && axisView_ > 0 && !viewMoving()) {
        in.grid.background = true;
        const int axis = (axisView_ - 1) / 2;  // the axis looked along
        if (axis == 0) {
            in.grid.u      = Y;
            in.grid.uColor = v3d::rgba(theme::kAxisY, 0.85f);
        }
        if (axis != 2) {
            in.grid.v         = Z;
            in.grid.vColor    = v3d::rgba(theme::kAxisZ, 0.85f);
            in.shadowStrength = 0.0f;  // the floor is seen edge on
            in.aoStrength     = 0.0f;
        }
    }
    if (!renderer_.begin(cam, in)) return false;

    // The materials: polished steel balls, each with a band of its arm's colour painted round it
    // across the rod (the arms swing in the plane the camera faces, so the band shows in every pose,
    // on ball 1 either side of the hub of arm 2; a cap on the free end would turn away with the
    // arm); brushed aluminium rods and hubs; ground steel axles and wires; a stand painted light
    // grey, so the pendulum's shadow shows on it.
    const V3      steel{0.60f, 0.60f, 0.61f}, aluminium{0.91f, 0.92f, 0.92f};  // what the metals reflect
    v3d::Material base, stand, axle, alu, wire, motor, balls[2];
    base.color      = v3d::linear(0x8A8A8A);
    base.roughness  = 0.6f;
    stand.color     = v3d::linear(0xB4B4B4);
    stand.roughness = 0.55f;
    axle.color      = steel;
    axle.metallic   = 1.0f;
    axle.roughness  = 0.15f;
    alu.color       = aluminium;
    alu.metallic    = 1.0f;
    alu.roughness   = 0.4f;
    wire.color      = steel;
    wire.metallic   = 1.0f;
    wire.roughness  = 0.3f;
    motor.color     = v3d::linear(0x30343A);
    motor.metallic  = 0.3f;
    motor.roughness = 0.55f;
    for (int b = 0; b < 2; ++b) {
        balls[b].color          = steel;
        balls[b].metallic       = 1.0f;
        balls[b].roughness      = 0.08f;
        balls[b].paintFrom      = -0.32f;  // the band: 19 degrees either side of the ball's equator
        balls[b].paintTo        = 0.32f;
        balls[b].paintColor     = v3d::linear(b == 0 ? theme::kArm1 : theme::kArm2);
        balls[b].paintRoughness = 0.3f;
    }
    balls[0].paintAxis = v3d::normalize(pivot - ball1);
    balls[1].paintAxis = v3d::normalize(hub2 - ball2);

    // Every object has a thin dark outline. The arm being dragged has an orange one, like Blender's
    // active object, and the arm under the mouse a light one.
    const int marked = dragBall_ ? dragBall_ : (nav_ == Nav::None ? hoverBall_ : 0);
    auto object = [&](v3d::Mesh m, const v3d::Placement& at, v3d::Material mat, uint32_t self, int arm) {
        mat.selfMask = self;
        renderer_.mesh(m, at, mat);
        if (arm != 0 && arm == marked)
            renderer_.outline(m, at, v3d::rgba(dragBall_ ? theme::kSelect : 0xDDDDDD, 1.0f), (dragBall_ ? 2.0f : 1.5f) * s);
        else
            renderer_.outline(m, at, v3d::Rgba{0.06f, 0.06f, 0.06f, 1.0f}, s);
    };
    // the stand
    object(v3d::kBox, v3d::boxAt(g.base, g.baseHalf), base, 0u, 0);
    object(v3d::kBox, v3d::boxAt(g.post, g.postHalf), stand, cPost, 0);
    object(v3d::kBox, v3d::boxAt(g.block, g.blockHalf), stand, cBlock, 0);
    object(v3d::kCylinder, v3d::between(bearing, pivot, g.axleR), axle, cAxle1, 0);
    if (shoulder) object(v3d::kCylinder, v3d::between(motor1a, motor1b, 0.75f * g.u), motor, cMotor1, 0);
    // arm 1, with the axle arm 2 turns on
    object(v3d::kCylinder, v3d::between(pivot - dy1, pivot + dy1, g.hubR), alu, cHub1, 1);
    object(v3d::kCylinder, v3d::between(pivot, ball1, rr1), g.wire1 ? wire : alu, cRod1, 1);
    object(v3d::kSphere, v3d::sphereAt(ball1, rr1), g.wire1 ? wire : alu, cRod1, 1);  // rounded end of a thick bar
    object(v3d::kSphere, v3d::sphereAt(ball1, rb1), balls[0], cBall1, 1);
    object(v3d::kCylinder, v3d::between(ball1, hub2, g.axle2R), axle, cAxle2, 1);
    if (elbow) object(v3d::kCylinder, v3d::between(motor2a, motor2b, motor2R), motor, cMotor2, 1);
    // arm 2
    object(v3d::kCylinder, v3d::between(hub2 - dy2, hub2 + dy2, g.hub2R), alu, cHub2, 2);
    object(v3d::kCylinder, v3d::between(hub2, ball2, rr2), g.wire2 ? wire : alu, cRod2, 2);
    object(v3d::kSphere, v3d::sphereAt(ball2, rr2), g.wire2 ? wire : alu, cRod2, 2);
    object(v3d::kSphere, v3d::sphereAt(ball2, rb2), balls[1], cBall2, 2);

    // The motors' torques, as arcs around the bearings, in front of the arms they turn.
    if (env) {
        const dp::Drive& d  = sim_.drive();
        const dp::State& st = sim_.state();
        if (shoulder)
            queueTorque(pivot - V3{0.0f, g.e1 + 0.15f * g.u, 0.0f}, 26.0f, st.th1 + kPi, d.shoulder / env->torque1,
                        theme::kArm1);
        if (elbow) {
            const float ballDips = rb1 / (s * cam.pixelSize(std::max(cam.depthOf(ball1), 1e-3f)));
            queueTorque(hub2 - V3{0.0f, g.e2 + 0.15f * g.u, 0.0f}, ballDips + 14.0f, st.th2 + kPi, d.elbow / env->torque2,
                        theme::kArm2);
        }
    }

    // Arrows on the balls: velocity, weight and the pull of the arms. Not while a ball is dragged:
    // the mouse moves it then, not the forces.
    if (showForces_ && dragBall_ == 0 && !sim_.diverged()) {
        const dp::State&  st  = sim_.state();
        const dp::State   dot = dp::rates(sim_.model(), st);  // with the motors' torques, friction and drag
        const dp::Params& pp  = sim_.params();
        const double L1 = pp.arm[0].length, L2 = pp.arm[1].length;
        const double s1 = std::sin(st.th1), c1 = std::cos(st.th1), s2 = std::sin(st.th2), c2 = std::cos(st.th2);
        // Each ball's acceleration (it is at its arm's end), and its velocity.
        const double ax1 = L1 * (dot.w1 * c1 - st.w1 * st.w1 * s1), az1 = L1 * (dot.w1 * s1 + st.w1 * st.w1 * c1);
        const double ax2 = ax1 + L2 * (dot.w2 * c2 - st.w2 * st.w2 * s2);
        const double az2 = az1 + L2 * (dot.w2 * s2 + st.w2 * st.w2 * c2);
        const double vx[2] = {k.jointVel.x, k.tipVel.x}, vz[2] = {k.jointVel.y, k.tipVel.y};
        const double ax[2] = {ax1, ax2}, az[2] = {az1, az2};
        // The forces per kilogram of ball, to one scale: the weight is 0.18 of the pendulum's reach
        // long. Velocity: how far the ball goes in 0.1 s. The arms' pull is what is left of m a
        // after the weight and the air's drag: along the rod it is the rod's tension; it pushes
        // sideways too when the rods have mass, the bearings have friction or the motors drive.
        const double grav  = pp.gravity;
        const float  perMs = static_cast<float>(0.18 * g.S / std::max(grav, 1e-6));  // metres of arrow per m/s^2
        const float  cap   = 1.2f * g.S;
        const V3     from[2] = {ball1, ball2};
        auto vec = [cap](double x, double z, float scale) {
            const V3    v{static_cast<float>(x) * scale, 0.0f, static_cast<float>(z) * scale};
            const float len = v3d::length(v);
            return len > cap ? v * (cap / len) : v;
        };
        for (int b = 0; b < 2; ++b) {
            const double mass = pp.arm[b].bobMass, rad = pp.arm[b].bobRadius;
            const double kd   = pp.airDensity > 0.0 && rad > 0.0 ? 0.5 * pp.airDensity * pp.sphereDragCoef * kPi * rad * rad : 0.0;
            const double sp   = std::hypot(vx[b], vz[b]);
            const double px   = ax[b] + kd * sp * vx[b] / mass, pz = az[b] + kd * sp * vz[b] / mass + grav;  // pull / m
            queueArrow(from[b], vec(px, pz, perMs), theme::kPull);
            queueArrow(from[b], vec(0.0, -grav, perMs), theme::kWeight);
            queueArrow(from[b], vec(vx[b], vz[b], 0.1f), theme::kVelocity);
        }
    }

    // The paths of both balls, coloured by speed (one scale for both, see speedScale) and fading
    // and thinning with age (up to the moment shown: a replay has more).
    if (showTrail_ && trail_.size() >= 2) {
        const double now   = sim_.time();
        const float  L1    = static_cast<float>(sim_.params().arm[0].length);  // the trail starts again when it changes
        const float  vTop  = static_cast<float>(speedScale(sim_.params().gravity, g.S));
        const size_t first = countUpTo(trail_, std::max(now - kTrailSeconds, trailFrom_)), end = countUpTo(trail_, now);
        for (int b = 0; b < 2; ++b) {
            trailPoints_.clear();
            for (size_t i = first; i < end; ++i) {
                const TrailPoint& q     = trail_[i];
                const float       fresh = static_cast<float>(std::clamp(1.0 - (now - q.t) / kTrailSeconds, 0.0, 1.0));
                if (fresh <= 0.0f) continue;
                float rgb[3];
                speedColor((b == 0 ? q.v1 : q.v2) / vTop, rgb);
                const V3 at = b == 0 ? V3{L1 * std::sin(q.th1), g.y1, g.H - L1 * std::cos(q.th1)} : V3{q.x, g.y2, g.H + q.y};
                trailPoints_.push_back({at, {rgb[0], rgb[1], rgb[2], 0.95f * fresh * fresh}, (0.75f + 2.25f * fresh) * s});
            }
            renderer_.polyline(trailPoints_.data(), trailPoints_.size(), false);
        }
    }

    // Faintly, how far the balls can reach: the circle ball 1 moves on, and the one ball 2 reaches with
    // the arms in line, each as far round as the pendulum's energy takes it. They go all the way round
    // when it can go over the top, and in agent mode, where the motors can take it anywhere.
    const dp::Params& p        = sim_.params();
    const EnergyShape es       = energyShape(p);
    const double      energy   = agentOn_ ? std::numeric_limits<double>::infinity() : sim_.energy().total();
    const double      limit[2] = {swingLimit(energy, es.a1), swingLimit(energy, es.a1 + es.a2)};
    const float       reach[2] = {static_cast<float>(p.arm[0].length), g.S}, plane[2] = {g.y1, g.y2};
    for (int r = 0; r < 2; ++r) {
        const bool  whole = limit[r] >= kPi;
        const float span  = whole ? 2.0f * v3d::kPiF : 2.0f * static_cast<float>(limit[r]);
        if (span < 0.02f) continue;  // hanging still
        const int n = whole ? 96 : 1 + static_cast<int>(std::ceil(span * 96.0f / (2.0f * v3d::kPiF)));
        arcPoints_.resize(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) {
            const float a = whole ? span * static_cast<float>(i) / static_cast<float>(n)
                                  : span * (static_cast<float>(i) / static_cast<float>(n - 1) - 0.5f);
            arcPoints_[static_cast<size_t>(i)] = {reach[r] * std::sin(a), plane[r], g.H - reach[r] * std::cos(a)};
        }
        renderer_.polyline(arcPoints_.data(), static_cast<size_t>(n), v3d::Rgba{1.0f, 1.0f, 1.0f, r == 0 ? 0.10f : 0.14f}, s,
                           whole);
    }

    // Chaos: each copy's colour, and how much of it shows: none while it is within 1.5 pixels of the
    // pendulum, all of it from 8 pixels apart, so the copies peel away from it as they part.
    static const uint32_t kTwinColors[kTwins] = {0xFF6B6B, 0xFFA94D, 0xFFD43B, 0x69DB7C, 0x38D9A9, 0x4DABF7, 0x9775FA, 0xF783AC};
    auto apart = [&](V3 from, V3 to) {
        float px, py, qx, qy;
        if (!cam.project(from, px, py) || !cam.project(to, qx, qy)) return 0.0f;
        const float d = std::hypot(px - qx, py - qy) / s;  // DIPs
        const float u = std::clamp((d - 1.5f) / 6.5f, 0.0f, 1.0f);
        return u * u * (3.0f - 2.0f * u);
    };
    if (chaos_) {
        syncTwins();
        for (int tw = 0; tw < kTwins; ++tw) {  // ball 2's last 1.5 s, fading with age
            const std::vector<TwinPoint>& tr = twinTrail_[tw];
            if (!twinOk_[tw] || tr.size() < 2) continue;
            const dp::Kinematics q  = dp::kinematics(sim_.model(), twins_[tw]);
            const float          on = apart(ball2, {static_cast<float>(q.tip.x), g.y2, g.H + static_cast<float>(q.tip.y)});
            if (on <= 0.0f) continue;
            twinLine_.clear();
            const double now = sim_.time();
            for (const TwinPoint& tp : tr) {
                if (tp.t < now - 1.5 || tp.t > now) continue;
                const float age = static_cast<float>((now - tp.t) / 1.5);
                twinLine_.push_back({{tp.x, g.y2, g.H + tp.y}, v3d::rgba(kTwinColors[tw], on * 0.85f * (1.0f - age)), 2.0f * s});
            }
            if (twinLine_.size() >= 2) renderer_.polyline(twinLine_.data(), twinLine_.size(), false);
        }
    }
    renderer_.grid();  // after the solid objects, which hide it
    renderer_.flushLines(true);

    // See-through copies of the arms at earlier moments, last: the scene shows through them. They
    // are lit evenly (the arms' shadows do not fall on them) and cast no shadows themselves.
    const uint32_t armCasters = cBall1 | cBall2 | cRod1 | cRod2 | cHub2 | cAxle2 | cMotor2;
    auto armsAt = [&](double th1, double th2, V3& b1, V3& h2, V3& b2) {
        dp::State st;
        st.th1                 = th1;
        st.th2                 = th2;
        const dp::Kinematics q = dp::kinematics(sim_.model(), st);
        b1 = {static_cast<float>(q.joint.x), g.y1, g.H + static_cast<float>(q.joint.y)};
        h2 = {b1.x, g.y2, b1.z};
        b2 = {static_cast<float>(q.tip.x), g.y2, g.H + static_cast<float>(q.tip.y)};
    };
    auto copyAt = [&](double th1, double th2, float opacity, bool arm1, bool arm2) {
        V3 b1, h2, b2;
        armsAt(th1, th2, b1, h2, b2);
        auto part = [&](v3d::Mesh m, const v3d::Placement& at, v3d::Material mat) {
            mat.selfMask = armCasters;
            renderer_.ghost(m, at, mat, opacity);
        };
        if (arm1) {
            v3d::Material b = balls[0];
            b.paintAxis     = v3d::normalize(pivot - b1);
            part(v3d::kSphere, v3d::sphereAt(b1, rb1), b);
            if (rr1 > 0.6f * rb1) part(v3d::kSphere, v3d::sphereAt(b1, rr1), g.wire1 ? wire : alu);
            part(v3d::kCylinder, v3d::between(pivot, b1, rr1), g.wire1 ? wire : alu);
            part(v3d::kCylinder, v3d::between(b1, h2, g.axle2R), axle);
        }
        if (arm2) {
            v3d::Material b = balls[1];
            b.paintAxis     = v3d::normalize(h2 - b2);
            part(v3d::kSphere, v3d::sphereAt(b2, rb2), b);
            if (rr2 > 0.6f * rb2) part(v3d::kSphere, v3d::sphereAt(b2, rr2), g.wire2 ? wire : alu);
            part(v3d::kCylinder, v3d::between(h2 - dy2, h2 + dy2, g.hub2R), alu);
            part(v3d::kCylinder, v3d::between(h2, b2, rr2), g.wire2 ? wire : alu);
        }
    };
    const double now = sim_.time();
    // Motion blur: while the run plays, copies spread over the last frame's exposure (a 60th of a
    // second, in the simulation's time), fading with age, so a fast ball smears like a photo of it.
    // As many as keep them 1.5 pixels apart (up to 48); none for an arm that moves less than 2 pixels.
    if (motionBlur_ && !paused_ && dragBall_ == 0 && !scrubbing_ && !sim_.diverged()) {
        const double exposure = timeScale_ / 60.0;
        double       a1 = 0.0, a2 = 0.0;
        if (poseAt(now - exposure, a1, a2)) {
            V3 b1, h2, b2;
            armsAt(a1, a2, b1, h2, b2);
            auto pixels = [&](V3 from, V3 to) {
                float px, py, qx, qy;
                if (!cam.project(from, px, py) || !cam.project(to, qx, qy)) return 0.0f;
                return std::hypot(px - qx, py - qy);
            };
            const float d1 = pixels(ball1, b1), d2 = std::max(d1, pixels(ball2, b2));
            const float gap = 1.5f * s;
            const int   n   = d2 < 2.0f * s ? 0 : std::min(48, static_cast<int>(std::ceil(d2 / gap)));
            for (int j = 1; j <= n; ++j) {
                const double t = now - exposure * j / n;
                double       c1, c2;
                if (!poseAt(t, c1, c2)) break;
                copyAt(c1, c2, 0.6f * (1.0f - (static_cast<float>(j) - 0.5f) / static_cast<float>(n)), d1 >= 2.0f * s, true);
            }
        }
    }
    // Ghosts: the arms as they were 0.05, 0.1 ... 0.3 s ago (simulated time), like a stroboscope photo.
    if (showGhosts_) {
        constexpr int    kGhosts  = 6;
        constexpr double kGhostDt = 0.05;
        for (int i = 1; i <= kGhosts; ++i) {
            double c1, c2;
            if (!poseAt(now - kGhostDt * i, c1, c2)) break;
            copyAt(c1, c2, 0.42f * (1.0f - static_cast<float>(i - 1) / kGhosts), true, true);
        }
    }
    if (chaos_) {  // the copies, in their colours, where they are apart from the pendulum
        for (int tw = 0; tw < kTwins; ++tw) {
            if (!twinOk_[tw]) continue;
            V3 b1, h2, b2;
            armsAt(twins_[tw].th1, twins_[tw].th2, b1, h2, b2);
            const float on1 = apart(ball1, b1), on2 = std::max(on1, apart(ball2, b2));
            if (on2 <= 0.0f) continue;
            v3d::Material tint[2] = {balls[0], balls[1]};
            for (v3d::Material& m : tint) {
                m.paintFrom      = -1.01f;  // all over
                m.paintTo        = 1.01f;
                m.paintColor     = v3d::linear(kTwinColors[tw]);
                m.paintRoughness = 0.35f;
                m.selfMask       = armCasters;
            }
            v3d::Material rod = g.wire2 ? wire : alu;
            rod.selfMask      = armCasters;
            if (on1 > 0.0f) {
                renderer_.ghost(v3d::kSphere, v3d::sphereAt(b1, rb1), tint[0], 0.6f * on1);
                v3d::Material rod1 = g.wire1 ? wire : alu;
                rod1.selfMask      = armCasters;
                renderer_.ghost(v3d::kCylinder, v3d::between(pivot, b1, rr1), rod1, 0.45f * on1);
            }
            renderer_.ghost(v3d::kSphere, v3d::sphereAt(b2, rb2), tint[1], 0.6f * on2);
            renderer_.ghost(v3d::kCylinder, v3d::between(h2, b2, rr2), rod, 0.45f * on2);
        }
    }
    renderer_.flushGhosts();
    renderer_.finish(backBuffer_, static_cast<int>(std::lround(canvas_.left * s)), static_cast<int>(std::lround(canvas_.top * s)));
    return true;
}

// A motor's torque: an arc around its bearing that sweeps up to 270 degrees at the motor's limit,
// with an arrowhead the way the torque turns (counter-clockwise seen from the front when positive,
// as angles count). The radius is in DIPs, so it reads the same at any zoom.
void App::queueTorque(v3d::V3 c, float radiusDips, double toward, double u, uint32_t color) {
    u = std::clamp(u, -1.0, 1.0);
    if (std::fabs(u) < 0.02) return;
    const float px = camera_.pixelSize(std::max(camera_.depthOf(c), 1e-3f)) * dpi_ / 96.0f;  // metres per DIP
    const float R  = radiusDips * px;
    auto at = [&](double a) {  // a: angle from straight down, as for the arms
        return c + v3d::V3{R * static_cast<float>(std::sin(a)), 0.0f, -R * static_cast<float>(std::cos(a))};
    };
    const double sweep = 1.5 * kPi * u, a0 = toward - 0.5 * sweep, a1 = toward + 0.5 * sweep;
    const int    n     = 2 + static_cast<int>(std::fabs(sweep) * 12.0);
    arcPoints_.resize(static_cast<size_t>(n) + 1);
    for (int i = 0; i <= n; ++i) arcPoints_[static_cast<size_t>(i)] = at(a0 + (a1 - a0) * i / n);
    const float s = dpi_ / 96.0f;
    renderer_.polyline(arcPoints_.data(), arcPoints_.size(), v3d::Rgba{0.02f, 0.03f, 0.04f, 0.55f}, 5.5f * s, false);
    renderer_.polyline(arcPoints_.data(), arcPoints_.size(), v3d::rgba(color, 0.95f), 2.5f * s, false);
    // The arrowhead: a cone along the arc, pointing the way the motor turns its arm.
    const float   dir = u > 0.0 ? 1.0f : -1.0f;
    const v3d::V3 tangent{dir * static_cast<float>(std::cos(a1)), 0.0f, dir * static_cast<float>(std::sin(a1))};
    const v3d::V3 tail = at(a1);
    v3d::Material m;
    m.color = v3d::linear(color);
    m.unlit = 1.0f;
    renderer_.mesh(v3d::kCone, v3d::between(tail, tail + tangent * (11.0f * px), 6.0f * px), m);
}

// An arrow in the 3D view from `from` along `vec` (world metres), drawn as the torques are: a line
// on a dark backing, and a cone for its head, sized in DIPs. Too short to show: none.
void App::queueArrow(v3d::V3 from, v3d::V3 vec, uint32_t color) {
    const float   len = v3d::length(vec);
    const v3d::V3 tip = from + vec;
    const float   px  = camera_.pixelSize(std::max(camera_.depthOf(tip), 1e-3f)) * dpi_ / 96.0f;  // metres per DIP
    if (len < 4.0f * px) return;
    const v3d::V3 dir      = vec * (1.0f / len);
    const float   head     = std::min(11.0f * px, 0.6f * len);
    const v3d::V3 base     = tip - dir * head;
    const float   s        = dpi_ / 96.0f;
    const v3d::V3 shaft[2] = {from, base};
    renderer_.polyline(shaft, 2, v3d::Rgba{0.02f, 0.03f, 0.04f, 0.55f}, 5.5f * s, false);
    renderer_.polyline(shaft, 2, v3d::rgba(color, 0.95f), 2.5f * s, false);
    v3d::Material m;
    m.color = v3d::linear(color);
    m.unlit = 1.0f;
    renderer_.mesh(v3d::kCone, v3d::between(base, tip, head * 6.0f / 11.0f), m);
}

// ---- 2D overlays on the 3D view -------------------------------------------------------------------------
void App::drawCanvas() {
    beginLayer(overlayLayer_, canvas_);  // kept while the view and the labels stay as they are
    drawCursor3D();
    drawCanvasInfo();
    drawGizmo();
    endLayer(overlayLayer_);
}

// Text with a soft shadow, so it reads over the 3D view.
void App::shadowText(const std::wstring& s, const D2D1_RECT_F& r, FontId f, const D2D1_COLOR_F& c) {
    text(s, D2D1::RectF(r.left + 1.0f, r.top + 1.0f, r.right + 1.0f, r.bottom + 1.0f), f, hex(theme::kViewShadow, 0.8f * c.a));
    text(s, r, f, c);
}

// A line of text drawn over the 3D view, kept left of `right` (see wrapText). Returns the height it takes.
float App::infoText(const std::wstring& s, float x, float y, float right, float lineHeight, FontId f,
                    const D2D1_COLOR_F& c) {
    const std::vector<std::wstring> lines = wrapText(s, right - x, f);
    for (const std::wstring& l : lines) {
        shadowText(l, D2D1::RectF(x, y, right, y + lineHeight), f, c);
        y += lineHeight;
    }
    return lineHeight * static_cast<float>(lines.size());
}

// The lines s takes in the given width: it breaks at its "  ·  " separators, or at spaces where one
// part is too long on its own.
std::vector<std::wstring> App::wrapText(const std::wstring& s, float width, FontId f) {
    static const std::wstring kSep = L"  " U_DOT L"  ";
    const float maxWidth = std::max(width, 80.0f);
    auto        fits     = [&](const std::wstring& t) { return textWidth(t, f) <= maxWidth; };
    std::vector<std::wstring> lines;
    std::wstring              line;
    for (size_t start = 0; start <= s.size();) {
        const size_t       at   = s.find(kSep, start);
        const std::wstring part = s.substr(start, at == std::wstring::npos ? std::wstring::npos : at - start);
        start = at == std::wstring::npos ? s.size() + 1 : at + kSep.size();
        if (!line.empty() && fits(line + kSep + part)) {
            line += kSep + part;
            continue;
        }
        if (!line.empty()) lines.push_back(line);
        line = part;
        while (!fits(line)) {  // too long by itself: break it after the last word that fits
            size_t cut = std::wstring::npos;
            for (size_t sp = line.find(L' ', 1); sp != std::wstring::npos && fits(line.substr(0, sp)); sp = line.find(L' ', sp + 1))
                cut = sp;
            const size_t next = cut == std::wstring::npos ? cut : line.find_first_not_of(L' ', cut);
            if (next == std::wstring::npos) break;  // one word wider than the room: it sticks out
            lines.push_back(line.substr(0, cut));
            line.erase(0, next);
        }
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}

// Blender's 3D cursor, at the world origin: a red and white ring with a cross hair.
void App::drawCursor3D() {
    float sx, sy;
    if (!camera_.project({0.0f, 0.0f, 0.0f}, sx, sy)) return;
    const float k = 96.0f / dpi_;
    const float x = canvas_.left + sx * k, y = canvas_.top + sy * k;
    for (int i = 0; i < 4; ++i) {
        const float dx = i == 0 ? 1.0f : i == 1 ? -1.0f : 0.0f, dy = i == 2 ? 1.0f : i == 3 ? -1.0f : 0.0f;
        line(D2D1::Point2F(x + dx * 5.0f, y + dy * 5.0f), D2D1::Point2F(x + dx * 16.0f, y + dy * 16.0f),
             hex(0x000000, 0.75f), 1.0f);
    }
    circle(D2D1::Point2F(x, y), 10.0f, hex(0xFFFFFF), 1.5f);
    circle(D2D1::Point2F(x, y), 10.0f, hex(0xFF2A2A), 1.5f, cursorStroke_);  // red dashes over the white ring
}

D2D1_POINT_2F App::gizmoCentre() const { return D2D1::Point2F(canvas_.right - 64.0f, canvas_.top + 64.0f); }

D2D1_POINT_2F App::gizmoButton(int i) const {
    const D2D1_POINT_2F c = gizmoCentre();
    return D2D1::Point2F(c.x, c.y + kGizmoArea + 24.0f + 34.0f * static_cast<float>(i));
}

void App::gizmoBalls(GizmoBall out[6]) const {
    const D2D1_POINT_2F c = gizmoCentre();
    for (int a = 0; a < 3; ++a) {
        const v3d::V3 e{a == 0 ? 1.0f : 0.0f, a == 1 ? 1.0f : 0.0f, a == 2 ? 1.0f : 0.0f};
        const float   x = v3d::dot(e, camera_.right) * kGizmoR, y = v3d::dot(e, camera_.up) * kGizmoR;
        const float   z = v3d::dot(e, camera_.back);
        out[2 * a]     = {2 * a, c.x + x, c.y - y, z};
        out[2 * a + 1] = {2 * a + 1, c.x - x, c.y + y, -z};
    }
}

int App::hitGizmo(float x, float y) const {
    for (int i = 0; i < kGizmoButtons; ++i) {
        const D2D1_POINT_2F b = gizmoButton(i);
        if (std::hypot(x - b.x, y - b.y) <= kGizmoButton + 1.0f) return 7 + i;
    }
    GizmoBall balls[6];
    gizmoBalls(balls);
    int   best  = -1;
    float bestZ = -2.0f;
    for (const GizmoBall& b : balls) {
        if (std::hypot(x - b.x, y - b.y) <= kGizmoBall + 1.5f && b.z > bestZ) {  // the one in front
            best  = b.item;
            bestZ = b.z;
        }
    }
    if (best >= 0) return best;
    const D2D1_POINT_2F c = gizmoCentre();
    return std::hypot(x - c.x, y - c.y) <= kGizmoArea ? 6 : -1;
}

// The navigation gizmo: the world axes as the view shows them. The positive axes have lettered
// balls; click a ball to look along its axis, drag anywhere on the gizmo to orbit.
void App::drawGizmo() {
    const D2D1_POINT_2F c   = gizmoCentre();
    const int           hot = gizmoPress_ >= 0 ? gizmoPress_ : hoverGizmo_;
    if (hot >= 0 && hot <= 6) disc(c, kGizmoArea, hex(theme::kInk, 0.1f));
    GizmoBall balls[6];
    gizmoBalls(balls);
    std::sort(balls, balls + 6, [](const GizmoBall& a, const GizmoBall& b) { return a.z < b.z; });  // back to front
    static const uint32_t       kColors[3]  = {theme::kAxisX, theme::kAxisY, theme::kAxisZ};
    static const wchar_t* const kLetters[3] = {L"X", L"Y", L"Z"};
    for (const GizmoBall& b : balls) {
        const int           axis = b.item / 2;
        const bool          neg = (b.item & 1) != 0, lit = hot == b.item;
        const D2D1_POINT_2F p   = D2D1::Point2F(b.x, b.y);
        const D2D1_RECT_F   box = D2D1::RectF(p.x - 12.0f, p.y - 10.0f, p.x + 12.0f, p.y + 10.0f);
        const D2D1_COLOR_F  col = hex(kColors[axis]);
        if (!neg) {
            line(c, p, col, 2.0f);
            disc(p, kGizmoBall, lit ? mix(col, hex(0xFFFFFF), 0.4f) : col);
            text(kLetters[axis], box, kFontBadge, hex(0x000000, 0.85f));
        } else {
            disc(p, kGizmoBall - 1.0f, lit ? mix(col, hex(0xFFFFFF), 0.25f) : mix(col, hex(0x303030), 0.6f));
            circle(p, kGizmoBall - 1.0f, col, 1.2f);
            if (lit) text(std::wstring(U_MINUS) + kLetters[axis], box, kFontBadge, hex(0x000000, 0.85f));
        }
    }

    // Below it: zoom (drag), pan (drag), the camera view, perspective / orthographic, focus mode.
    const D2D1_COLOR_F ic = hex(0xE6E6E6);
    for (int i = 0; i < kGizmoButtons; ++i) {
        const D2D1_POINT_2F b   = gizmoButton(i);
        const bool          lit = hot == 7 + i, on = (i == 2 && cameraView_) || (i == 4 && focus_);
        disc(b, kGizmoButton, on ? hex(0x4772B3, lit ? 1.0f : 0.85f) : hex(lit ? 0x6A6A6A : 0x1E1E1E, lit ? 0.85f : 0.55f));
        switch (i) {
        case 0:  // a magnifying glass
            circle(D2D1::Point2F(b.x - 1.5f, b.y - 1.5f), 4.5f, ic, 1.5f);
            line(D2D1::Point2F(b.x + 1.8f, b.y + 1.8f), D2D1::Point2F(b.x + 5.5f, b.y + 5.5f), ic, 2.0f, roundStroke_);
            break;
        case 1:  // arrows in four directions
            line(D2D1::Point2F(b.x - 7.5f, b.y), D2D1::Point2F(b.x + 7.5f, b.y), ic, 1.3f, roundStroke_);
            line(D2D1::Point2F(b.x, b.y - 7.5f), D2D1::Point2F(b.x, b.y + 7.5f), ic, 1.3f, roundStroke_);
            for (int d = 0; d < 4; ++d) {
                const float ux = d == 0 ? 1.0f : d == 1 ? -1.0f : 0.0f, uy = d == 2 ? 1.0f : d == 3 ? -1.0f : 0.0f;
                const D2D1_POINT_2F tip = D2D1::Point2F(b.x + 7.5f * ux, b.y + 7.5f * uy);
                line(tip, D2D1::Point2F(b.x + 4.6f * ux - 2.7f * uy, b.y + 4.6f * uy + 2.7f * ux), ic, 1.3f, roundStroke_);
                line(tip, D2D1::Point2F(b.x + 4.6f * ux + 2.7f * uy, b.y + 4.6f * uy - 2.7f * ux), ic, 1.3f, roundStroke_);
            }
            break;
        case 2: {  // a camera
            fillRound(D2D1::RectF(b.x - 6.5f, b.y - 4.0f, b.x + 2.0f, b.y + 4.0f), 1.5f, ic);
            const D2D1_POINT_2F lens[3] = {D2D1::Point2F(b.x + 1.5f, b.y), D2D1::Point2F(b.x + 6.5f, b.y - 3.5f),
                                           D2D1::Point2F(b.x + 6.5f, b.y + 3.5f)};
            polygon(lens, 3, ic, ic);
            break;
        }
        case 3: {  // a grid: square when orthographic, in perspective otherwise
            const float back = ortho_ ? 5.5f : 3.2f, front = 5.5f;  // half widths of the far and near edges
            for (int j = 0; j < 3; ++j) {
                const float f = 0.5f * static_cast<float>(j);
                const float yy = b.y - 5.5f + 11.0f * f, half = back + (front - back) * f;
                line(D2D1::Point2F(b.x - half, yy), D2D1::Point2F(b.x + half, yy), ic, 1.2f);
                line(D2D1::Point2F(b.x - back + 2.0f * back * f, b.y - 5.5f),
                     D2D1::Point2F(b.x - front + 2.0f * front * f, b.y + 5.5f), ic, 1.2f);
            }
            break;
        }
        default:  // four corners: pointing out to fill the window, in to bring the panel back
            for (int q = 0; q < 4; ++q) {
                const float sx = (q & 1) ? 1.0f : -1.0f, sy = (q & 2) ? 1.0f : -1.0f;
                const float corner = focus_ ? 2.5f : 6.0f;  // how far out the arms meet
                const D2D1_POINT_2F m = D2D1::Point2F(b.x + sx * corner, b.y + sy * corner);
                line(D2D1::Point2F(b.x + sx * 6.0f, b.y + sy * 2.5f), m, ic, 1.4f, roundStroke_);
                line(m, D2D1::Point2F(b.x + sx * 2.5f, b.y + sy * 6.0f), ic, 1.4f, roundStroke_);
            }
            break;
        }
    }
}

void App::drawCanvasInfo() {
    const dp::Params& p = sim_.params();
    const float x = canvas_.left + 16.0f, r = canvas_.right - 140.0f;
    // A long heading ends left of the middle, where the framed pendulum stands upright (in the
    // camera view a little left of it).
    const float column = 0.5f * (canvas_.left + canvas_.right) - 44.0f;
    float y = canvas_.top + 10.0f;

    // As in Blender's viewport: the view's name, and in an orthographic view the grid's scale (the
    // finest grid lines drawn clearly: the grid fades a level in from 6 to 24 pixels per cell).
    std::wstring view = viewName();
    if (ortho_) {
        const float    px   = camera_.pixelSize(view_.dist);  // metres per pixel
        const wchar_t* unit = L"10 Meters";
        if (0.01f / px >= 18.0f) unit = L"Centimeters";
        else if (0.1f / px >= 18.0f) unit = L"10 Centimeters";
        else if (1.0f / px >= 18.0f) unit = L"Meters";
        view += L"   ";
        view += unit;
    }
    shadowText(view, D2D1::RectF(x, y, r, y + 18.0f), kFontBody, hex(theme::kViewText));
    y += 20.0f;

    y += infoText(setupName() + (isModified() ? L"  (modified)" : L""), x, y, column, 22.0f, kFontHeading, hex(theme::kText));
    if (showTrail_) {  // the trails' speed scale
        y += 4.0f;
        const std::wstring label = L"Trail speed";
        const float        w     = textWidth(label, kFontSmall);
        shadowText(label, D2D1::RectF(x, y, x + w + 4.0f, y + 18.0f), kFontSmall, hex(theme::kViewText));
        const float bx = x + w + 10.0f, bw = 120.0f;
        constexpr int kSteps = 24;
        for (int i = 0; i < kSteps; ++i) {
            float rgb[3];
            speedColor((static_cast<float>(i) + 0.5f) / kSteps, rgb);
            fillRect(D2D1::RectF(bx + bw * i / kSteps, y + 6.0f, bx + bw * (i + 1) / kSteps + 0.5f, y + 12.0f),
                     D2D1::ColorF(rgb[0], rgb[1], rgb[2], 1.0f));
        }
        const std::wstring top = wfmt(L"0 " U_ENDASH L" %g m/s", speedScale(sim_.params().gravity, rig_.S));
        shadowText(top, D2D1::RectF(bx + bw + 8.0f, y, bx + bw + 160.0f, y + 18.0f), kFontSmall, hex(theme::kViewText));
        y += 18.0f;
    }
    if (showForces_) {  // what the arrows are
        y += 4.0f;
        float lx = x;
        struct Key {
            uint32_t       color;
            const wchar_t* label;
        };
        const Key keys[3] = {{theme::kVelocity, L"velocity: where the ball is in 0.1 s"}, {theme::kWeight, L"weight"},
                                    {theme::kPull, L"the arms' pull"}};
        for (const Key& kk : keys) {
            line(D2D1::Point2F(lx, y + 9.0f), D2D1::Point2F(lx + 14.0f, y + 9.0f), hex(kk.color), 2.5f);
            const float w = textWidth(kk.label, kFontSmall);
            shadowText(kk.label, D2D1::RectF(lx + 20.0f, y, lx + 24.0f + w, y + 18.0f), kFontSmall, hex(theme::kViewText));
            lx += 36.0f + w;
        }
        y += 18.0f;
        y += infoText(L"Forces per kilogram of ball, to one scale: the weight is g, and weight and pull add up to the "
                      L"ball's acceleration (but for the air's drag)",
                      x, y, column, 17.0f, kFontSmall,
                      hex(theme::kViewText, 0.85f));
    }
    if (chaos_ && twinsSeeded_) {
        y += 8.0f;
        drawChaosCard(x + 8.0f, y);
    }
    if (focus_) {  // the panel's clock is hidden: the time here, and how fast it runs when not in real time
        std::wstring clock = wfmt(L"t = %.2f s", sim_.time());
        if (std::fabs(timeScale_ - 1.0) > 1e-6) clock += wfmt(L"  " U_DOT L"  " U_TIMES L"%.2f", timeScale_);
        live_ = true;
        shadowText(clock, D2D1::RectF(x, y + 2.0f, r, y + 20.0f), kFontBody, hex(theme::kViewText));
        live_ = false;
        y += 22.0f;
    }

    // What is simulated, at the bottom left: the pendulum swings up across the top of the view, but
    // never below its lowest point, and its base stands in the middle, left of the line of hints.
    std::wstring blurb;
    if (agentOn_) {  // which policy, and how well it did in training
        blurb = fileNameOf(policyPath_);
        if (!policyLoaded_) {
            blurb += L": no policy loaded";
        } else {
            const rl::TrainingInfo& ti = policy_.info;
            blurb += wfmt(L"  " U_DOT L"  %.2f M steps of PPO training", static_cast<double>(ti.global_step) / 1e6);
            if (ti.eval_success_rate >= 0.0) {
                blurb += wfmt(L"  " U_DOT L"  swung up and balanced in %.0f%% of its tests", 100.0 * ti.eval_success_rate);
                if (ti.eval_time_to_success >= 0.0) blurb += wfmt(L", upright after %.1f s", ti.eval_time_to_success);
            }
            if (policy_.cfg.env.lqr_handover)
                blurb += balancer_ && balancer_->ok() ? L"  " U_DOT L"  an LQR controller balances it near the top"
                                                      : L"  " U_DOT L"  no LQR controller fits this pendulum";
        }
    } else {
        blurb = preset_ >= 0            ? std::wstring(kPresets[preset_].blurb)
                : !setupTitle_.empty() ? setupNote_
                                       : std::wstring(L"The pendulum the PPO policy was trained on: press A to run the policy");
    }

    // The real objects being simulated.
    std::wstring bodies = wfmt(L"Steel balls %.0f mm and %.0f mm across", 2000.0 * p.arm[0].bobRadius, 2000.0 * p.arm[1].bobRadius);
    if (p.arm[0].rodMass <= 0.0 && p.arm[1].rodMass <= 0.0) {
        bodies += L"  " U_DOT L"  weightless rods";
    } else {
        auto rodText = [](const dp::Arm& a) {
            return a.rodMass > 0.0 ? wfmt(L"%.1f mm", a.rodDiameter * 1000.0) : std::wstring(L"weightless");
        };
        bodies += L"  " U_DOT L"  aluminium rods " + rodText(p.arm[0]) + L" and " + rodText(p.arm[1]) + L" thick";
    }
    std::wstring env = wfmt(L"g = %.2f m/s" U_SQ, p.gravity);
    env += p.airDensity > 0.0 ? wfmt(L"  " U_DOT L"  air " U_RHO L" = %.3f kg/m" U_CUBE, p.airDensity)
                              : std::wstring(L"  " U_DOT L"  vacuum");
    env += p.jointFriction > 0.0 ? wfmt(L"  " U_DOT L"  bearing friction %.2f mN" U_DOT L"m" U_DOT L"s", p.jointFriction * 1000.0)
                                 : std::wstring(L"  " U_DOT L"  frictionless bearings");
    if (agentActive()) {
        const rl::EnvConfig& ec = policy_.cfg.env;
        const double         hz = 1.0 / ec.control_dt;
        switch (ec.actuation) {
        case rl::Actuation::Both:
            env += wfmt(L"  " U_DOT L"  motors %.3g / %.3g N" U_DOT L"m at %.0f Hz", ec.torque1, ec.torque2, hz);
            break;
        case rl::Actuation::Shoulder: env += wfmt(L"  " U_DOT L"  shoulder motor %.3g N" U_DOT L"m at %.0f Hz", ec.torque1, hz); break;
        case rl::Actuation::Elbow:    env += wfmt(L"  " U_DOT L"  elbow motor %.3g N" U_DOT L"m at %.0f Hz", ec.torque2, hz); break;
        }
    }
    const std::wstring hint =
        std::wstring(agentOn_ ? L"Drag a ball to throw it off balance" : L"Drag a ball to move it, let go while moving to throw it") +
        L"  " U_DOT L"  drag elsewhere to orbit, Shift+drag to pan, wheel to zoom" + (focus_ ? L"  " U_DOT L"  Tab shows the panel" : L"") +
        L"  " U_DOT L"  H help";
    {
        const float right = canvas_.left + 0.34f * (canvas_.right - canvas_.left);  // left of the base
        const float hints = canvas_.right - 16.0f - textWidth(hint, kFontSmallRight);
        const std::vector<std::wstring> lines[3] = {wrapText(blurb, right - x, kFontSmall), wrapText(bodies, right - x, kFontSmall),
                                                    wrapText(env, right - x, kFontSmall)};
        const uint32_t colors[3] = {theme::kViewText1, theme::kViewText2, theme::kViewText2};
        // On the row of hints if they leave room, else above them; a little space after the blurb.
        float yb = canvas_.bottom - (right + 24.0f <= hints ? 9.0f : 31.0f) - 2.0f;
        for (const std::vector<std::wstring>& l : lines) yb -= 18.0f * static_cast<float>(l.size());
        for (int i = 0; i < 3; ++i) {
            for (const std::wstring& l : lines[i]) {
                shadowText(l, D2D1::RectF(x, yb, right, yb + 18.0f), kFontSmall, hex(colors[i]));
                yb += 18.0f;
            }
            if (i == 0) yb += 2.0f;
        }
    }

    // Status banners.
    if (!renderError_.empty()) {
        std::wstring why = renderError_.substr(0, renderError_.find_first_of(L"\r\n"));
        if (why.size() > 110) why = why.substr(0, 107) + L"...";
        drawBanner(L"The 3D view could not be started", why, theme::kBad, y);
    } else if (sim_.diverged()) {
        drawBanner(L"The numerical integration blew up", L"Use a smaller time step or the RK4 integrator, then press R", theme::kBad, y);
    } else if (agentOn_ && !policyLoaded_) {
        if (policyError_.empty())
            drawBanner(L"No trained policy yet", L"Train one with ppo_train.exe (a few minutes): " + fileNameOf(policyPath_) +
                       L" is picked up here as soon as training saves it", theme::kWarn, y);
        else
            drawBanner(fileNameOf(policyPath_) + L" cannot be used", policyError_, theme::kWarn, y);
    }
    if (!sim_.diverged() && (paused_ || agentActive() || replay_)) {  // a badge left of the gizmo
        uint32_t     color = theme::kWarn;
        std::wstring label = L"PAUSED  " U_DOT L"  Space to resume", brief = L"PAUSED";
        if (replay_) {  // the past: how far back
            const double back = snaps_.back().t - sim_.time();
            if (paused_) {
                brief = wfmt(L"REWOUND %.2f s", back);
                label = brief + L"  " U_DOT L"  Space to replay";
            } else {
                color = theme::kAccent;
                brief = label = wfmt(L"REPLAY  " U_DOT L"  LIVE IN %.1f s", back);
            }
        } else if (!paused_) {
            const bool up = agentUprightSince_ >= 0.0;
            color = up ? theme::kGood : theme::kAccent;
            brief = up ? wfmt(L"UPRIGHT FOR %.1f s", sim_.time() - agentUprightSince_) : lqrOn_ ? L"LQR CATCHING" : L"SWINGING UP";
            label = lqrOn_ && up ? L"LQR  " U_DOT L"  " + brief : brief;
        }
        auto width = [&](const std::wstring& s) {
            return std::max(s.size() > 20 ? 236.0f : 176.0f, textWidth(s, kFontBadge) + 36.0f);
        };
        const float right = canvas_.right - 134.0f;
        float       w     = width(label);
        if (right - w < 0.5f * (canvas_.left + canvas_.right) + 24.0f) {  // keep clear of the upright pendulum
            label = brief;
            w     = width(brief);
        }
        const D2D1_RECT_F b = D2D1::RectF(right - w, canvas_.top + 14.0f, right, canvas_.top + 40.0f);
        fillRound(b, 13.0f, hex(theme::kChip, 0.8f));
        fillRound(b, 13.0f, hex(color, 0.16f));
        strokeRound(b, 13.0f, hex(color, 0.6f));
        liveText(label, b, kFontBadge, hex(color));  // counts in tenths of a second in a replay or upright
    }

    shadowText(hint, D2D1::RectF(canvas_.left, canvas_.bottom - 28.0f, canvas_.right - 16.0f, canvas_.bottom - 8.0f), kFontSmallRight,
               hex(theme::kViewText2));
}

// A message across the top of the canvas.
void App::drawBanner(const std::wstring& title, const std::wstring& detail, uint32_t color, float below) {
    const float w  = std::min(620.0f, canvas_.right - canvas_.left - 40.0f);
    const float cx = (canvas_.left + canvas_.right) * 0.5f, top = std::max(canvas_.top + 124.0f, below + 14.0f);
    const D2D1_RECT_F b = D2D1::RectF(cx - w * 0.5f, top, cx + w * 0.5f, top + 50.0f);
    fillRound(b, 8.0f, hex(theme::kChip, 0.88f));
    fillRound(b, 8.0f, hex(color, 0.16f));
    strokeRound(b, 8.0f, hex(color, 0.6f));
    text(title, D2D1::RectF(b.left, b.top + 5.0f, b.right, b.top + 25.0f), kFontButton, hex(color));
    text(detail, D2D1::RectF(b.left, b.top + 25.0f, b.right, b.bottom - 5.0f), kFontSmallCenter, hex(theme::kText));
}

// ---- Charts --------------------------------------------------------------------------------------------
constexpr float    kEnergyWidths[4] = {1.5f, 1.5f, 1.6f, 2.0f};  // kinetic, potential, mechanical, balance (dashed)
constexpr float    kDashes[2]       = {4.0f, 3.0f};              // the balance curve's dash and gap, in its widths
inline uint32_t energyColor(int k) { return (k == 0 ? theme::kKinetic : k == 1 ? theme::kPotential : k == 2 ? theme::kMechanical : theme::kBalance); }
constexpr float    kEnergyAlphas[4] = {0.9f, 0.9f, 0.95f, 1.0f};

float energyValue(const EnergySample& s, int curve) {
    return curve == 0 ? s.kinetic : curve == 1 ? s.potential : curve == 2 ? s.mechanical : s.balance;
}

// Where a configuration (the arms' angles) is on the configuration plot, a square.
D2D1_POINT_2F phasePlotPoint(const D2D1_RECT_F& plot, double a1, double a2) {
    const float size = plot.right - plot.left;
    return D2D1::Point2F(plot.left + static_cast<float>((a1 + kPi) / dp::kTwoPi) * size,
                         plot.bottom - static_cast<float>((a2 + kPi) / dp::kTwoPi) * size);
}

bool phaseWraps(const PhasePoint& a, const PhasePoint& b) {  // an angle went round from -180 to 180 degrees, or back
    return std::fabs(b.a1 - a.a1) > kPi || std::fabs(b.a2 - a.a2) > kPi;
}

// A stroke to keep tessellated (Direct2D 1.2): the figures are pts[figures[i]] .. pts[figures[i + 1] - 1],
// the last one to the end.
ID2D1GeometryRealization* App::realize(const std::vector<D2D1_POINT_2F>& pts, const std::vector<size_t>& figures, float width,
                                       ID2D1StrokeStyle* style) {
    PROFILE(++gProfile.geometries; gProfile.points += static_cast<unsigned>(pts.size()));
    ID2D1PathGeometry* geometry = nullptr;
    if (FAILED(d2d_->CreatePathGeometry(&geometry))) return nullptr;
    ID2D1GeometryRealization* kept = nullptr;
    ID2D1GeometrySink*        sink = nullptr;
    if (SUCCEEDED(geometry->Open(&sink))) {
        for (size_t f = 0; f < figures.size(); ++f) {
            const size_t a = figures[f], b = f + 1 < figures.size() ? figures[f + 1] : pts.size();
            if (b < a + 2) continue;
            sink->BeginFigure(pts[a], D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddLines(pts.data() + a + 1, static_cast<UINT32>(b - a - 1));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
        }
        const HRESULT hr = sink->Close();
        safeRelease(sink);
        const float tolerance = D2D1::ComputeFlatteningTolerance(D2D1::Matrix3x2F::Identity(), dpi_, dpi_);
        if (SUCCEEDED(hr) && FAILED(dc1_->CreateStrokedGeometryRealization(geometry, tolerance, width, style, &kept)))
            kept = nullptr;
    }
    safeRelease(geometry);
    return kept;
}

// The balance curve's dashes, starting phase stroke widths into their pattern.
ID2D1StrokeStyle* App::dashAt(float phase) {
    if (!dash_ || phase != dashPhase_) {
        safeRelease(dash_);
        const D2D1_STROKE_STYLE_PROPERTIES p = D2D1::StrokeStyleProperties(
            D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_ROUND, 10.0f, D2D1_DASH_STYLE_CUSTOM, phase);
        if (FAILED(d2d_->CreateStrokeStyle(&p, kDashes, 2, &dash_))) dash_ = nullptr;
        dashPhase_ = phase;
    }
    return dash_ ? dash_ : dashStroke_;
}

void App::releaseChunk(CurveChunk& c) {
    for (ID2D1GeometryRealization*& r : c.curve) safeRelease(r);
}

void App::releaseChunks(std::vector<CurveChunk>& chunks) {
    for (CurveChunk& c : chunks) releaseChunk(c);
    chunks.clear();
}

// The balance curve's dash phase at time t, in its widths: the dashes keep their places along the time
// axis, so they go on unbroken from the kept curve to the newest samples, and move with the chart as
// it scrolls (the curve is level, but for numerical error).
float App::energyDashPhase(double t, float pw) const {
    const double period = kDashes[0] + kDashes[1], u = t / kEnergyWindow * pw / kEnergyWidths[3];
    return static_cast<float>(u - period * std::floor(u / period));
}

// The energy chart's curves through the stretches of kEnergyChunk samples numbered from .. to, at the
// plot's size and scale: from the first sample's time across, and from the zero line up.
void App::makeEnergyCurves(uint64_t from, uint64_t to, float pw, float ph) {
    CurveChunk& c = energyCurves_;
    releaseChunk(c);
    c.number        = from;
    c.last          = to;
    c.top           = energyTop_;
    const size_t i0 = static_cast<size_t>(from * kEnergyChunk - energy_.serial(0));
    const size_t i1 = static_cast<size_t>(to * kEnergyChunk + kEnergyChunk - energy_.serial(0));
    c.t0            = energy_[i0].t;
    c.t1            = energy_[i1].t;
    chunkFigures_.assign(1, 0);
    for (int k = 0; k < 4; ++k) {
        chunkPoints_.clear();
        for (size_t i = i0; i <= i1; ++i)
            chunkPoints_.push_back(D2D1::Point2F(static_cast<float>((energy_[i].t - c.t0) / kEnergyWindow) * pw,
                                                 -static_cast<float>(energyValue(energy_[i], k) / c.top) * ph));
        c.curve[k] = realize(chunkPoints_, chunkFigures_, kEnergyWidths[k], k == 3 ? dashAt(energyDashPhase(c.t0, pw)) : plotStroke_);
    }
}

// The energy chart's curves change only at their newest end as it scrolls, so they are kept
// tessellated as far as the last whole stretch of kEnergyChunk samples in sight, and moved along.
// They are made again when another stretch is complete (about once a second), the plot's size or
// scale changes, or their samples are dropped. Sets the serials of the samples they cover, from ..
// to (sharing the ends with what is drawn afresh); false when there are none.
bool App::keepEnergyCurves(const D2D1_RECT_F& plot, size_t first, size_t last, uint64_t& from, uint64_t& to) {
    const float    pw = plot.right - plot.left, ph = plot.bottom - plot.top;
    const ChunkKey key{energy_.generation(), pw, ph, 0.0f, dpi_};
    CurveChunk&    c = energyCurves_;
    // Up to 3% taller or shorter, the curves are only stretched to the scale: no one sees them thicken.
    if (!(key == energyKey_) || (c.curve[0] && std::fabs(c.top / energyTop_ - 1.0) > 0.03)) {
        releaseChunk(c);
        energyKey_ = key;
    }
    if (!dc1_ || last < first + 2) return false;
    const uint64_t N = kEnergyChunk, oldest = energy_.serial(0), newest = energy_.serial(energy_.size() - 1);
    const uint64_t a = energy_.serial(first), b = energy_.serial(last - 1);
    if (newest < N) return false;
    const uint64_t n0 = std::max(a / N, (oldest + N - 1) / N);  // the stretches in sight whose first sample is kept,
    const uint64_t n1 = std::min(b / N, newest / N - 1);        // and whose last one has been taken
    if (n0 > n1) return false;
    // Kept further back than in sight is fine (it is clipped); not as far as needed, made again.
    if (!c.curve[0] || c.number > n0 || c.last < n1) makeEnergyCurves(n0, n1, pw, ph);
    if (!c.curve[0]) return false;
    from = c.number * N;
    to   = c.last * N + N;
    return true;
}

// A stretch of the configuration plot's path: points number*kPhaseChunk .. +kPhaseChunk, broken where
// an angle wraps around.
CurveChunk App::makePhaseChunk(uint64_t number, const D2D1_RECT_F& plot) {
    CurveChunk c;
    c.number        = number;
    const size_t i0 = static_cast<size_t>(number * kPhaseChunk - phase_.serial(0)), i1 = i0 + kPhaseChunk;
    c.t0            = phase_[i0].t;
    c.t1            = phase_[i1].t;
    chunkPoints_.clear();
    chunkFigures_.assign(1, 0);
    for (size_t i = i0; i <= i1; ++i) {
        if (i > i0 && phaseWraps(phase_[i - 1], phase_[i])) chunkFigures_.push_back(chunkPoints_.size());
        chunkPoints_.push_back(phasePlotPoint(plot, phase_[i].a1, phase_[i].a2));
    }
    c.curve[0] = realize(chunkPoints_, chunkFigures_, 1.2f, plotStroke_);
    return c;
}

// The configuration plot's path, points first .. last - 1, kept tessellated in stretches of
// kPhaseChunk points (it does not move). Sets the points they cover, from .. to; false: none.
bool App::keepPhaseChunks(const D2D1_RECT_F& plot, size_t first, size_t last, size_t& from, size_t& to) {
    const ChunkKey key{phase_.generation(), plot.left, plot.top, plot.right - plot.left, dpi_};
    if (!(key == phaseKey_)) {
        releaseChunks(phaseChunks_);
        phaseKey_ = key;
    }
    if (!dc1_ || last < first + 2) return false;
    const uint64_t N = kPhaseChunk, oldest = phase_.serial(0);
    const uint64_t a = phase_.serial(first), b = phase_.serial(last - 1);
    if (b < N) return false;
    const uint64_t n0 = (a + N - 1) / N, n1 = b / N - 1;  // the stretches within the path shown
    if (n0 > n1) {
        releaseChunks(phaseChunks_);
        return false;
    }
    std::vector<CurveChunk>& c = phaseChunks_;
    while (!c.empty() && (c.front().number < n0 || c.front().number > n1)) {
        safeRelease(c.front().curve[0]);
        c.erase(c.begin());
    }
    while (!c.empty() && c.back().number > n1) {
        safeRelease(c.back().curve[0]);
        c.pop_back();
    }
    if (c.empty()) c.push_back(makePhaseChunk(n0, plot));
    while (c.front().number > n0) {
        CurveChunk k = makePhaseChunk(c.front().number - 1, plot);
        c.insert(c.begin(), k);
    }
    while (c.back().number < n1) {
        CurveChunk k = makePhaseChunk(c.back().number + 1, plot);
        c.push_back(k);
    }
    from = static_cast<size_t>(n0 * N - oldest);
    to   = static_cast<size_t>(n1 * N + N - oldest);
    return true;
}

void App::drawEnergyChart(const D2D1_RECT_F& r) {
    if (r.right - r.left < 160.0f) return;
    // The card, its legend and its grid are kept (see RetainedLayer), with the legend's readouts and the
    // time axis, which moves along, live; the curves are drawn over them. The card's edge is drawn after
    // the layer, which nothing in the card touches: it reaches over the 3D view, where a layer may not.
    beginLayer(energyLayer_, D2D1::RectF(r.left - 2.0f, r.top, r.right + 2.0f, r.bottom + 2.0f));
    fillRound(r, 10.0f, hex(theme::kCard, 0.92f));
    clip(r);

    // Header with a legend that doubles as a live readout.
    const dp::Energy e    = sim_.energy();
    const double     diss = sim_.state().dissipated;
    text(L"ENERGY", D2D1::RectF(r.left + 14.0f, r.top + 8.0f, r.left + 80.0f, r.top + 26.0f), kFontSection, hex(theme::kCaption));
    struct Item {
        const wchar_t* name;
        uint32_t       color;
        double         value;
        bool           dashed;
    };
    const bool motors   = agentOn_ || sim_.motorWork() != 0.0;  // the balance then counts the motors' work
    const Item items[4] = {
        {L"Kinetic", theme::kKinetic, e.kinetic, false},
        {L"Potential", theme::kPotential, e.potential, false},
        {L"Mechanical", theme::kMechanical, e.total(), false},
        {motors ? L"Mechanical + dissipated " U_MINUS L" motor work" : L"Mechanical + dissipated", theme::kBalance,
         e.total() + diss - sim_.motorWork(), true},
    };
    float lx = r.left + 78.0f;
    for (const Item& it : items) {
        const std::wstring s = std::wstring(it.name) + L"  " + energyText(it.value);
        const float        y = r.top + 17.0f;
        line(D2D1::Point2F(lx, y), D2D1::Point2F(lx + 14.0f, y), hex(it.color), 2.0f, it.dashed ? dashStroke_ : nullptr);
        const float w = textWidth(s, kFontSmall);
        liveText(s, D2D1::RectF(lx + 19.0f, r.top + 8.0f, lx + 19.0f + w + 4.0f, r.top + 26.0f), kFontSmall, hex(theme::kText, 0.85f));
        lx += 19.0f + w + 18.0f;
    }

    const D2D1_RECT_F plot = energyPlot(r);
    const float pw = plot.right - plot.left, ph = plot.bottom - plot.top;
    if (pw < 20.0f || ph < 20.0f) {
        unclip();
        endLayer(energyLayer_);
        strokeRound(r, 10.0f, hex(theme::kLine));
        return;
    }
    const double now  = sim_.time();
    const double tEnd = chartEnd(), tStart = tEnd - kEnergyWindow;
    // The samples in the window, and one either side of it.
    const size_t first = std::max<size_t>(countUpTo(energy_, tStart - kEnergyDt), 1) - 1;
    const size_t last  = std::min(countUpTo(energy_, tEnd + kEnergyDt) + 1, energy_.size());

    // Y axis: 0 .. a round number above the largest visible value (eases when it changes).
    double ymax = 0.0;
    for (size_t i = first; i < last; ++i) {
        const EnergySample& s = energy_[i];
        if (s.t < tStart || s.t > tEnd) continue;
        ymax = std::max({ymax, static_cast<double>(s.kinetic), static_cast<double>(s.potential),
                         static_cast<double>(s.mechanical), static_cast<double>(s.balance)});
    }
    if (ymax <= 1e-9) ymax = 1e-3;
    const double topStep = niceStep(ymax / 6.0);
    const double target  = std::ceil(ymax * 1.04 / topStep) * topStep;
    energyTarget_ = target;
    if (energyTop_ <= 0.0 || target > energyTop_ || target < 0.5 * energyTop_) energyTop_ = target;  // jump: never clip a curve
    else if (energyTop_ - target < 1e-3 * target) energyTop_ = target;                                 // settled
    else energyTop_ += (target - energyTop_) * 0.08;                                                 // ease down slowly

    auto xmap = [&](double t) { return plot.left + static_cast<float>((t - tStart) / kEnergyWindow) * pw; };
    auto ymap = [&](double v) { return plot.bottom - static_cast<float>(v / energyTop_) * ph; };

    const double gstep    = niceStep(energyTop_ / 4.0);
    const int    decimals = decimalsFor(gstep);
    for (int i = 0;; ++i) {
        const double v = gstep * i;
        if (v > energyTop_ * 1.0001) break;
        const float y = ymap(v);
        line(D2D1::Point2F(plot.left, y), D2D1::Point2F(plot.right, y), hex(theme::kInk, i == 0 ? 0.14f : 0.05f));
        text(wfmt(L"%.*f", decimals, v), D2D1::RectF(r.left + 4.0f, y - 9.0f, plot.left - 8.0f, y + 9.0f), kFontSmallRight,
             hex(theme::kFaint));
    }
    live_ = true;  // the time axis moves along with the run
    for (double t = std::ceil(tStart / 5.0) * 5.0; t <= tEnd + 1e-9; t += 5.0) {
        const float x = xmap(t);
        line(D2D1::Point2F(x, plot.bottom), D2D1::Point2F(x, plot.bottom + 4.0f), hex(theme::kFaint));
        text(wfmt(L"%.0f s", t), D2D1::RectF(x - 30.0f, plot.bottom + 4.0f, x + 30.0f, plot.bottom + 20.0f), kFontSmallCenter,
             hex(theme::kFaint));
    }
    live_ = false;
    text(L"J", D2D1::RectF(r.left + 4.0f, plot.top - 26.0f, plot.left - 8.0f, plot.top - 10.0f), kFontSmallRight, hex(theme::kFaint));
    unclip();
    endLayer(energyLayer_);
    strokeRound(r, 10.0f, hex(theme::kLine));
    dc_->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED);

    // The curves, up to the moment shown; in a replay, faintly on from there. They are kept tessellated
    // (see keepEnergyCurves), with only the newest samples, not yet a whole stretch, drawn afresh. Each is
    // opaque, in its colour mixed with the card's, so that the pieces meet without a bead where their
    // round ends overlap (the card hardly changes from top to bottom, with only 8% of the window's
    // gradient showing through it).
    const bool         past = replay_ || scrubbing_;
    const float        xNow = past ? std::clamp(xmap(now), plot.left, plot.right) : plot.right;
    const D2D1_COLOR_F card = mix(mix(hex(theme::kBgTop), hex(theme::kBgBottom), 0.5f * (plot.top + plot.bottom) / clientH_),
                                  hex(theme::kCard), 0.92f);
    uint64_t   keptFrom = 0, keptTo = 0;  // serials
    const bool kept = keepEnergyCurves(plot, first, last, keptFrom, keptTo);
    const uint64_t oldest = energy_.serial(0), sFirst = energy_.serial(first), sLast = energy_.serial(last - 1);
    std::vector<D2D1_POINT_2F> pts;
    auto points = [&](int k, size_t from, size_t to) {  // curve k's samples from .. to - 1
        pts.clear();
        for (size_t i = from; i < to; ++i) pts.push_back(D2D1::Point2F(xmap(energy_[i].t), ymap(energyValue(energy_[i], k))));
    };
    auto curves = [&](float left, float right, float alpha) {
        if (right <= left) return;
        dc_->PushAxisAlignedClip(D2D1::RectF(left, plot.top - 3.0f, right, plot.bottom + 1.0f), D2D1_ANTIALIAS_MODE_ALIASED);
        for (int k = 0; k < 4; ++k) {
            const D2D1_COLOR_F c = mix(card, hex(energyColor(k)), kEnergyAlphas[k] * alpha);
            const float        w = kEnergyWidths[k];
            auto fresh = [&](size_t from, size_t to) {  // samples from .. to - 1, drawn afresh
                if (to < from + 2) return;
                points(k, from, to);
                polyline(pts, c, w, k == 3 ? dashAt(energyDashPhase(energy_[from].t, pw)) : plotStroke_);
            };
            if (alpha < 1.0f) {  // faint: translucent, in one piece (no joins to show), from just before left
                const size_t shown = countUpTo(energy_, now), from = std::max(first, shown > 3 ? shown - 3 : 0);
                if (last < from + 2) continue;
                points(k, from, last);
                polyline(pts, hex(energyColor(k), kEnergyAlphas[k] * alpha), w,
                         k == 3 ? dashAt(energyDashPhase(energy_[from].t, pw)) : plotStroke_);
                continue;
            }
            if (!kept) {
                fresh(first, last);
                continue;
            }
            if (sFirst < keptFrom) fresh(first, static_cast<size_t>(keptFrom - oldest) + 1);  // older (the oldest kept)
            const CurveChunk& kc = energyCurves_;
            if (kc.curve[k]) {
                brush_->SetColor(c);
                dc_->SetTransform(D2D1::Matrix3x2F::Scale(1.0f, static_cast<float>(kc.top / energyTop_)) *
                                  D2D1::Matrix3x2F::Translation(xmap(kc.t0), plot.bottom));
                dc1_->DrawGeometryRealization(kc.curve[k], brush_);
                dc_->SetTransform(D2D1::Matrix3x2F::Identity());
            }
            if (keptTo < sLast) fresh(static_cast<size_t>(keptTo - oldest), last);  // the newest
        }
        dc_->PopAxisAlignedClip();
    };
    curves(plot.left, xNow, 1.0f);
    curves(xNow, plot.right, 0.3f);

    // Dragging along the chart rewinds: a faint line follows the mouse over the stretch recorded, and a
    // bright one marks the moment shown.
    if (hoverChart_ && !snaps_.empty()) {
        const double hi = replay_ ? snaps_.back().t : now;
        const float  x  = xmap(std::clamp(chartTimeAt(mouseX_), snaps_[0].t, hi));
        line(D2D1::Point2F(x, plot.top), D2D1::Point2F(x, plot.bottom), hex(theme::kInk, 0.25f));
    }
    if (past) {
        line(D2D1::Point2F(xNow, plot.top - 5.0f), D2D1::Point2F(xNow, plot.bottom), hex(theme::kText, 0.9f), 1.5f);
        disc(D2D1::Point2F(xNow, plot.top - 5.0f), 3.5f, hex(theme::kText));
    }
    dc_->PopAxisAlignedClip();
}

void App::drawPhasePlot(const D2D1_RECT_F& r) {
    if (r.right - r.left < 120.0f) return;
    beginLayer(phaseLayer_, D2D1::RectF(r.left - 2.0f, r.top, r.right + 2.0f, r.bottom + 2.0f));  // all but the path
    fillRound(r, 10.0f, hex(theme::kCard, 0.92f));  // (its edge after the layer, as in drawEnergyChart)
    {  // the switch: the path, or the Poincare section
        static const wchar_t* const kModes[2] = {L"Path", L"Poincar\u00E9"};
        float right = r.right - 10.0f;
        for (int i = 1; i >= 0; --i) {
            const float tw = textWidth(kModes[i], kFontSmall);
            phaseMode_[i]  = D2D1::RectF(right - tw - 12.0f, r.top + 6.0f, right, r.top + 26.0f);
            const bool on = (i == 1) == poincare_, hot = hoverPhaseMode_ == i;
            if (on) fillRound(phaseMode_[i], 4.0f, hex(theme::kPhase, 0.22f));
            else if (hot) fillRound(phaseMode_[i], 4.0f, hex(theme::kInk, 0.07f));
            text(kModes[i], D2D1::RectF(phaseMode_[i].left + 6.0f, r.top + 7.0f, phaseMode_[i].right - 6.0f, r.top + 25.0f), kFontSmall,
                 hex(on ? theme::kText : hot ? theme::kText : theme::kMuted));
            right = phaseMode_[i].left - 2.0f;
        }
        // The title, in what room the switch leaves: shorter if need be, or none.
        const wchar_t* const titles[2] = {poincare_ ? L"POINCAR\u00C9" : L"CONFIGURATION", poincare_ ? L"SECTION" : L"ANGLES"};
        for (const wchar_t* t : titles)
            if (r.left + 14.0f + textWidth(t, kFontSection) + 8.0f <= right) {
                text(t, D2D1::RectF(r.left + 14.0f, r.top + 8.0f, right, r.top + 26.0f), kFontSection, hex(theme::kCaption));
                break;
            }
    }

    const float size = std::min(r.right - r.left - 50.0f, r.bottom - r.top - 58.0f);
    if (size < 40.0f) {
        endLayer(phaseLayer_);
        return strokeRound(r, 10.0f, hex(theme::kLine));
    }
    const float left = r.left + 34.0f + (r.right - r.left - 46.0f - size) * 0.5f, top = r.top + 34.0f;
    const D2D1_RECT_F plot = D2D1::RectF(left, top, left + size, top + size);
    fillRect(plot, hex(theme::kPlotBg, theme::kPlotBgAlpha));
    for (int k = 1; k < 4; ++k) {
        const float f = plot.left + size * 0.25f * static_cast<float>(k), g = plot.top + size * 0.25f * static_cast<float>(k);
        const D2D1_COLOR_F c = hex(theme::kInk, k == 2 ? 0.09f : 0.04f);
        line(D2D1::Point2F(f, plot.top), D2D1::Point2F(f, plot.bottom), c);
        line(D2D1::Point2F(plot.left, g), D2D1::Point2F(plot.right, g), c);
    }
    strokeRect(plot, hex(theme::kLine));
    const D2D1_COLOR_F lc = hex(theme::kFaint);
    text(U_MINUS L"180" U_DEG, D2D1::RectF(plot.left - 30.0f, plot.bottom + 2.0f, plot.left + 30.0f, plot.bottom + 18.0f), kFontSmallCenter, lc);
    text(L"180" U_DEG, D2D1::RectF(plot.right - 30.0f, plot.bottom + 2.0f, plot.right + 30.0f, plot.bottom + 18.0f), kFontSmallCenter, lc);
    if (poincare_) {  // arm 2's angle across, its angular velocity up, each time arm 1 swings forward through 0
        text(U_THETA U_SUB2, D2D1::RectF(plot.left, plot.bottom + 2.0f, plot.right, plot.bottom + 18.0f), kFontSmallCenter, hex(theme::kArm2));
        text(wfmt(L"%g", secRange_ > 0.0f ? secRange_ : 1.0f), D2D1::RectF(r.left + 2.0f, plot.top - 8.0f, plot.left - 4.0f, plot.top + 8.0f),
             kFontSmallRight, lc);
        text(U_OMEGA U_SUB2, D2D1::RectF(r.left + 2.0f, plot.top + size * 0.5f - 8.0f, plot.left - 4.0f, plot.top + size * 0.5f + 8.0f),
             kFontSmallRight, hex(theme::kArm2));
        text(wfmt(U_MINUS L"%g", secRange_ > 0.0f ? secRange_ : 1.0f),
             D2D1::RectF(r.left + 2.0f, plot.bottom - 8.0f, plot.left - 4.0f, plot.bottom + 8.0f), kFontSmallRight, lc);
    } else {
    text(U_THETA U_SUB1, D2D1::RectF(plot.left, plot.bottom + 2.0f, plot.right, plot.bottom + 18.0f), kFontSmallCenter, hex(theme::kArm1));
    text(L"180" U_DEG, D2D1::RectF(r.left + 2.0f, plot.top - 8.0f, plot.left - 4.0f, plot.top + 8.0f), kFontSmallRight, lc);
    text(U_THETA U_SUB2, D2D1::RectF(r.left + 2.0f, plot.top + size * 0.5f - 8.0f, plot.left - 4.0f, plot.top + size * 0.5f + 8.0f),
         kFontSmallRight, hex(theme::kArm2));
    }

    // Path through configuration space, fading with age; broken where an angle wraps around. It ends at
    // the moment shown (a replay has more). It is kept tessellated in stretches (see keepPhaseChunks),
    // with only the oldest and newest points, not a whole stretch, drawn afresh.
    endLayer(phaseLayer_);
    strokeRound(r, 10.0f, hex(theme::kLine));
    if (poincare_) {
        drawSectionPlot(plot);
        const size_t n = section_.size();
        std::wstring note;
        if (agentOn_) note = L"not in agent mode";
        else if (n == 0) note = secDone_ ? L"arm 1 never swings through 0" U_DEG : L"computing" U_ELLIPSIS;
        else note = wfmt(L"%zu  " U_DOT L"  %.0f s", n, secSim_.time());
        text(note, D2D1::RectF(plot.left + 4.0f, plot.top + 2.0f, plot.right - 4.0f, plot.top + 18.0f), kFontSmall, hex(theme::kMuted));
        return;
    }
    const double now   = sim_.time();
    const size_t first = countUpTo(phase_, now - kPhaseWindow), n = countUpTo(phase_, now);
    if (n == 0) return;
    dc_->PushAxisAlignedClip(plot, D2D1_ANTIALIAS_MODE_ALIASED);
    auto fade = [&](double t) {  // the colour of the path drawn at time t (alpha 0: faded away)
        const float fresh = static_cast<float>(std::clamp(1.0 - (now - t) / kPhaseWindow, 0.0, 1.0));
        return hex(theme::kPhase, fresh > 0.0f ? 0.15f + 0.75f * fresh * fresh : 0.0f);
    };
    std::vector<D2D1_POINT_2F> pts;
    auto flush = [&](size_t lastIndex) {
        const D2D1_COLOR_F c = fade(phase_[lastIndex].t);
        if (pts.size() >= 2 && c.a > 0.0f) polyline(pts, c, 1.2f, plotStroke_);
        pts.clear();
    };
    auto direct = [&](size_t from, size_t to) {  // points from .. to - 1, in polylines of up to 64
        for (size_t i = from; i < to; ++i) {
            if (i > from && phaseWraps(phase_[i - 1], phase_[i])) flush(i - 1);
            pts.push_back(phasePlotPoint(plot, phase_[i].a1, phase_[i].a2));
            if (pts.size() >= 64) {
                const D2D1_POINT_2F last = pts.back();
                flush(i);
                pts.push_back(last);
            }
        }
        if (to > from) flush(to - 1);
    };
    size_t keptFrom = 0, keptTo = 0;
    if (keepPhaseChunks(plot, first, n, keptFrom, keptTo)) {
        direct(first, keptFrom + 1);
        for (const CurveChunk& c : phaseChunks_) {
            const D2D1_COLOR_F color = fade(c.t1);
            if (!c.curve[0] || color.a <= 0.0f) continue;
            brush_->SetColor(color);
            dc1_->DrawGeometryRealization(c.curve[0], brush_);
        }
        direct(keptTo, n);
    } else {
        direct(first, n);
    }
    const dp::State& s   = sim_.state();
    const D2D1_POINT_2F cur = phasePlotPoint(plot, wrapAngle(s.th1), wrapAngle(s.th2));
    disc(cur, 6.0f, hex(theme::kPhase, 0.25f));
    disc(cur, 3.0f, hex(theme::kInk));
    dc_->PopAxisAlignedClip();
}

// ---- Side panel ------------------------------------------------------------------------------------------
void App::drawSection(const wchar_t* title, float& y) {
    const float L = kPad, R = kPanelWidth - kPad;
    text(title, D2D1::RectF(L, y, R, y + 18.0f), kFontSection, hex(theme::kCaption));
    line(D2D1::Point2F(L, y + 20.5f), D2D1::Point2F(R, y + 20.5f), hex(theme::kLine));
    y += 26.0f;
}

bool App::drawFoldable(int which, const wchar_t* title, float& y) {
    const float L = kPad, R = kPanelWidth - kPad;
    const int   id = kBtnFoldMotion + which;
    buttonRect_[id] = D2D1::RectF(L - 6.0f, y - 3.0f, R + 6.0f, y + 21.0f);
    const bool hot  = hoverButton_ == id;
    if (hot) fillRound(buttonRect_[id], 5.0f, hex(theme::kInk, 0.035f));
    const D2D1_COLOR_F c = hex(hot ? theme::kMuted : theme::kCaption);
    text(title, D2D1::RectF(L, y, R, y + 18.0f), kFontSection, c);
    // A chevron after the title: down when open, right when folded.
    const float cx = L + textWidth(title, kFontSection) + 10.0f, cy = y + 9.5f;
    if (folded_[which]) {
        line(D2D1::Point2F(cx - 1.5f, cy - 3.5f), D2D1::Point2F(cx + 2.0f, cy), c, 1.4f);
        line(D2D1::Point2F(cx + 2.0f, cy), D2D1::Point2F(cx - 1.5f, cy + 3.5f), c, 1.4f);
    } else {
        line(D2D1::Point2F(cx - 3.5f, cy - 1.5f), D2D1::Point2F(cx, cy + 2.0f), c, 1.4f);
        line(D2D1::Point2F(cx, cy + 2.0f), D2D1::Point2F(cx + 3.5f, cy - 1.5f), c, 1.4f);
    }
    line(D2D1::Point2F(L, y + 20.5f), D2D1::Point2F(R, y + 20.5f), hex(theme::kLine));
    y += 26.0f;
    return !folded_[which];
}

void App::drawSlider(int id, float y) {
    const SliderSpec& spec = kSliders[id];
    const float L = kPad, R = kPanelWidth - kPad;
    const float x0 = L + 122.0f, x1 = R - 96.0f, cy = y + 13.0f;
    sliderRow_[id] = D2D1::RectF(L - 6.0f, y, R + 6.0f, y + 26.0f);
    sliderHit_[id] = D2D1::RectF(x0 - 10.0f, y, x1 + 10.0f, y + 26.0f);
    sliderX0_[id]  = x0;
    sliderX1_[id]  = x1;

    const bool active = activeSlider_ == id, hot = active || hoverSlider_ == id;
    if (hot) fillRound(sliderRow_[id], 6.0f, hex(theme::kInk, 0.035f));
    text(spec.label, D2D1::RectF(L, y, x0 - 8.0f, y + 26.0f), kFontBody, hex(hot ? theme::kText : theme::kMuted));

    const float u  = static_cast<float>(valueToSlider(spec, paramValue(id)));
    const float kx = x0 + (x1 - x0) * u;
    fillRound(D2D1::RectF(x0, cy - 2.0f, x1, cy + 2.0f), 2.0f, hex(theme::kTrack));
    if (kx > x0 + 0.5f) fillRound(D2D1::RectF(x0, cy - 2.0f, kx, cy + 2.0f), 2.0f, hex(theme::kAccent, hot ? 1.0f : 0.8f));
    if (spec.reference >= spec.lo) {  // tick at the real-world reference value
        const float rx = x0 + (x1 - x0) * static_cast<float>(valueToSlider(spec, spec.reference));
        line(D2D1::Point2F(rx, cy + 5.0f), D2D1::Point2F(rx, cy + 10.0f), hex(theme::kMuted), 1.0f);
    }
    const float kr = active ? 8.0f : (hot ? 7.5f : 6.5f);
    disc(D2D1::Point2F(kx, cy), kr, hex(theme::kKnob));
    circle(D2D1::Point2F(kx, cy), kr, hex(theme::kAccent), 2.0f);
    sliderValue_[id] = D2D1::RectF(x1 + 12.0f, y + 2.0f, R + 4.0f, y + 24.0f);
    if (typing_ == id) drawTyping(id);
    else text(paramText(id), D2D1::RectF(x1 + 8.0f, y, R, y + 26.0f), kFontValue, hex(theme::kText));
}

// The box a value is typed in, over the slider's value (live: the caret blinks).
void App::drawTyping(int id) {
    const D2D1_RECT_F b = sliderValue_[id];
    live_ = true;
    fillRound(b, 4.0f, hex(theme::kField));
    strokeRound(b, 4.0f, hex(typedBad_ ? theme::kBad : theme::kAccent), 1.5f);
    const float ux = b.right - 6.0f - textWidth(typedUnitText_, kFontSmall), tx = b.left + 6.0f;
    text(typedUnitText_, D2D1::RectF(ux, b.top, b.right - 6.0f, b.bottom), kFontSmall, hex(theme::kMuted));
    const float tw = typed_.empty() ? 0.0f : textWidth(typed_, kFontKey);
    if (typedAll_ && !typed_.empty()) fillRect(D2D1::RectF(tx - 1.0f, b.top + 4.0f, tx + tw + 1.0f, b.bottom - 4.0f), hex(theme::kAccent, 0.35f));
    if (!typed_.empty()) text(typed_, D2D1::RectF(tx, b.top, ux, b.bottom), kFontKey, hex(theme::kText));
    if (!typedAll_ && std::fmod(nowSeconds() - caretSince_, 1.06) < 0.53) {
        const float cx = tx + (caret_ == 0 ? 0.0f : textWidth(typed_.substr(0, caret_), kFontKey));
        line(D2D1::Point2F(cx + 0.5f, b.top + 5.0f), D2D1::Point2F(cx + 0.5f, b.bottom - 5.0f), hex(theme::kText), 1.2f);
    }
    live_ = false;
}

// A small text button, placed left of `right` (which moves left past it).
void App::drawLink(int id, float& right, float y, const std::wstring& label) {
    const float       w = textWidth(label, kFontSmall);
    const D2D1_RECT_F r = D2D1::RectF(right - w - 10.0f, y, right, y + 20.0f);
    buttonRect_[id]     = r;
    const bool hot = hoverButton_ == id, down = pressedButton_ == id && hot;
    if (hot) fillRound(r, 4.0f, hex(theme::kInk, down ? 0.12f : 0.07f));
    text(label, D2D1::RectF(r.left + 5.0f, y + 1.0f, r.right - 5.0f, y + 19.0f), kFontSmall, hex(hot ? theme::kText : theme::kMuted));
    right = r.left - 2.0f;
}

void App::drawButton(int id, const D2D1_RECT_F& r, const std::wstring& label, bool active) {
    buttonRect_[id] = r;
    const bool hot = hoverButton_ == id, down = pressedButton_ == id && hot;
    D2D1_COLOR_F fill = hex(down ? theme::kBtnDown : hot ? theme::kBtnHot : theme::kBtnFill);
    D2D1_COLOR_F edge = hex(hot ? theme::kBtnEdgeHot : theme::kBtnEdge);
    if (active) {
        fill = hex(0x1F6FEB, down ? 0.6f : hot ? 1.0f : 0.82f);
        edge = hex(0x388BFD);
    }
    fillRound(r, 6.0f, fill);
    strokeRound(r, 6.0f, edge);
    text(label, r, kFontButton, hex(active ? 0xFFFFFF : hot ? theme::kText : theme::kBtnText));
}

void App::drawPanel() {
    beginLayer(panelLayer_, D2D1::RectF(panel_.left, 0.0f, clientW_, clientH_));  // kept but for its readouts
    fillRect(panel_, hex(theme::kPanel));
    line(D2D1::Point2F(panel_.left + 0.5f, 0.0f), D2D1::Point2F(panel_.left + 0.5f, clientH_), hex(theme::kLine));
    panelScroll_ = std::clamp(panelScroll_, 0.0f, panelMaxScroll());
    dc_->SetTransform(D2D1::Matrix3x2F::Scale(panelScale_, panelScale_) * D2D1::Matrix3x2F::Translation(panel_.left, -panelScroll_));

    const float L = kPad, R = kPanelWidth - kPad;
    float y = 14.0f;

    // Title
    text(L"Double Pendulum", D2D1::RectF(L, y, R, y + 28.0f), kFontTitle, hex(theme::kText));
#ifdef DP_REPLAY_CHECK
    liveText(wfmt(L"replay %u / %u missed", static_cast<unsigned>(gReplayChecks), static_cast<unsigned>(gReplayMisses)),
             D2D1::RectF(L, y, R, y + 28.0f), kFontSmallRight, hex(gReplayMisses ? theme::kBad : theme::kGood));
#else
    liveText(animating() ? wfmt(L"%.0f fps", fps_) : std::wstring(L"idle"), D2D1::RectF(L, y, R, y + 28.0f), kFontSmallRight,
             hex(theme::kFaint));
#endif
    y += 27.0f;
    text(L"Real-world physics simulator", D2D1::RectF(L, y, R, y + 16.0f), kFontSmall, hex(theme::kMuted));
    {
        float right = R + 5.0f;
        drawLink(kBtnTextBigger, right, y - 2.0f, L"A+");
        drawLink(kBtnTextSmaller, right, y - 2.0f, L"A" U_MINUS);
        drawLink(kBtnTheme, right, y - 2.0f, theme::light ? L"Dark" : L"Light");
    }
    y += 25.0f;

    // Status
    {
        const wchar_t* label = L"RUNNING";
        uint32_t       color = theme::kGood;
        if (sim_.diverged()) {
            label = L"UNSTABLE";
            color = theme::kBad;
        } else if (dragBall_) {
            label = L"DRAGGING";
            color = theme::kAccent;
        } else if (paused_) {
            label = L"PAUSED";
            color = theme::kWarn;
        } else if (replay_) {
            label = L"REPLAY";
            color = theme::kAccent;
        } else if (agentOn_) {
            label = policyLoaded_ ? L"AGENT" : L"NO POLICY";
            color = policyLoaded_ ? theme::kPhase : theme::kWarn;
        }
        const D2D1_RECT_F pill = D2D1::RectF(L, y, L + 104.0f, y + 24.0f);
        fillRound(pill, 12.0f, hex(color, 0.13f));
        strokeRound(pill, 12.0f, hex(color, 0.45f));
        disc(D2D1::Point2F(L + 14.0f, y + 12.0f), 3.5f, hex(color));
        text(label, D2D1::RectF(L + 20.0f, y, pill.right - 4.0f, y + 24.0f), kFontBadge, hex(color));
        liveText(wfmt(paused_ ? L"t = %.2f s" : L"t = %.1f s", sim_.time()), D2D1::RectF(pill.right + 14.0f, y, R, y + 24.0f), kFontBody,
                 hex(theme::kText));
        text(wfmt(U_TIMES L"%.2f", timeScale_), D2D1::RectF(L, y, R, y + 24.0f), kFontBodyRight, hex(theme::kMuted));
        y += 34.0f;
    }

    // Motion. While the run plays, values have fewer decimals, so they do not flicker; paused, all of them.
    const dp::State&     s    = sim_.state();
    const dp::Kinematics km   = dp::kinematics(sim_.model(), s);
    const bool           fine = paused_ || dragBall_ != 0 || sim_.diverged();
    auto angle  = [fine](double a) { return fine ? angleText(a) : wfmt(L"%+.0f" U_DEG, wrapAngle(a) * 180.0 / kPi); };
    auto energy = [fine](double j) { return fine ? energyText(j) : energyShort(j); };
    const float c1 = L + 252.0f, c2 = R;  // right edges of the two value columns
    float sectionTop = y + 26.0f;  // where a section's content starts, to measure it
    if (!drawFoldable(0, L"MOTION", y)) {  // folded: the angles, in the arms' colours
        liveText(angle(s.th1), D2D1::RectF(c1 - 92.0f, y - 26.0f, c1, y - 8.0f), kFontValue, hex(theme::kArm1));
        liveText(angle(s.th2), D2D1::RectF(c2 - 92.0f, y - 26.0f, c2, y - 8.0f), kFontValue, hex(theme::kArm2));
    } else {
    text(L"ARM 1", D2D1::RectF(c1 - 92.0f, y - 26.0f, c1, y - 8.0f), kFontSmallRight, hex(theme::kArm1));
    text(L"ARM 2", D2D1::RectF(c2 - 92.0f, y - 26.0f, c2, y - 8.0f), kFontSmallRight, hex(theme::kArm2));
    auto row2 = [&](const std::wstring& label, const std::wstring& a, const std::wstring& b) {
        text(label, D2D1::RectF(L, y, c1 - 92.0f, y + 18.0f), kFontBody, hex(theme::kMuted));
        liveText(a, D2D1::RectF(c1 - 92.0f, y, c1, y + 18.0f), kFontValue, hex(theme::kText));
        liveText(b, D2D1::RectF(c2 - 92.0f, y, c2, y + 18.0f), kFontValue, hex(theme::kText));
        y += 18.0f;
    };
    const wchar_t* const omega = fine ? L"%+.2f rad/s" : L"%+.1f rad/s";
    const wchar_t* const speed = fine ? L"%.2f m/s" : L"%.1f m/s";
    row2(L"Angle " U_THETA, angle(s.th1), angle(s.th2));
    row2(L"Angular velocity " U_OMEGA, wfmt(omega, s.w1), wfmt(omega, s.w2));
    row2(L"Ball speed", wfmt(speed, std::hypot(km.jointVel.x, km.jointVel.y)), wfmt(speed, std::hypot(km.tipVel.x, km.tipVel.y)));
    row2(L"Flips over the top", wfmt(L"%d", sim_.flips(0)), wfmt(L"%d", sim_.flips(1)));
    if (agentActive()) {  // shoulder motor turns arm 1, elbow motor turns arm 2 against arm 1
        const dp::Drive& d = sim_.drive();
        const wchar_t* const torque = fine ? L"%+.2f N" U_DOT L"m" : L"%+.1f N" U_DOT L"m";
        row2(L"Motor torque " U_TAU, wfmt(torque, d.shoulder), wfmt(torque, d.elbow));
    } else {
        row2(L"Motor torque " U_TAU, L"off", L"off");
    }
    y += 8.0f;
    foldedH_[0] = y - sectionTop;
    }

    // Energy
    const dp::Energy e        = sim_.energy();
    const double     err      = std::fabs(sim_.energyBalanceError());
    const uint32_t   errColor = err < 1e-6 ? theme::kGood : err < 1e-3 ? theme::kWarn : theme::kBad;
    sectionTop = y + 26.0f;
    if (!drawFoldable(1, L"ENERGY", y)) {  // folded: the mechanical energy, and the balance's error if it shows
        const bool   off = err >= 1e-6;
        std::wstring sum = L"mechanical " + energy(e.total()) + (off ? wfmt(L"  " U_DOT L"  error %.1e", err) : L"");
        liveText(sum, D2D1::RectF(L + 120.0f, y - 26.0f, R, y - 8.0f), kFontSmallRight, hex(off ? errColor : theme::kMuted));
    } else {
    auto row1 = [&](const std::wstring& label, const std::wstring& value, uint32_t dot, uint32_t valueColor) {
        if (dot) disc(D2D1::Point2F(L + 4.0f, y + 9.0f), 3.0f, hex(dot));
        text(label, D2D1::RectF(L + 14.0f, y, R - 100.0f, y + 18.0f), kFontBody, hex(theme::kMuted));
        liveText(value, D2D1::RectF(R - 130.0f, y, R, y + 18.0f), kFontValue, hex(valueColor));
        y += 18.0f;
    };
    row1(L"Kinetic", energy(e.kinetic), theme::kKinetic, theme::kText);
    row1(L"Potential", energy(e.potential), theme::kPotential, theme::kText);
    row1(L"Mechanical (kinetic + potential)", energy(e.total()), theme::kMechanical, theme::kText);
    row1(L"Lost to friction and air drag", energy(s.dissipated), 0, theme::kText);
    row1(L"Put in by the motors", energy(sim_.motorWork()), 0, theme::kText);
    row1(L"Energy-balance error (numerical)", wfmt(L"%.1e", err), 0, errColor);
    y += 8.0f;
    foldedH_[1] = y - sectionTop;
    }

    // Parameters
    sectionTop = y + 26.0f;
    if (!drawFoldable(2, L"PARAMETERS", y)) {  // folded: the arms and the balls; the sliders cannot be hit
        text(wfmt(L"arms %.3g + %.3g m  " U_DOT L"  balls %.3g + %.3g kg", paramValue(1), paramValue(2), paramValue(3), paramValue(4)),
             D2D1::RectF(L + 120.0f, y - 26.0f, R, y - 8.0f), kFontSmallRight, hex(theme::kMuted));
        for (int i = 0; i < kParamCount; ++i) sliderRow_[i] = sliderHit_[i] = sliderValue_[i] = D2D1::RectF(0.0f, 0.0f, 0.0f, 0.0f);
    } else {
    for (int i = 0; i < kParamCount; ++i) {
        drawSlider(i, y);
        y += 26.0f;
    }
    const dp::NormalModes nm = dp::normalModes(sim_.model());
    text(L"Small-swing periods (normal modes)", D2D1::RectF(L, y + 2.0f, R, y + 20.0f), kFontSmall, hex(theme::kMuted));
    text(nm.omega[0] > 0.0 ? wfmt(L"%.2f s  " U_DOT L"  %.2f s", nm.period(0), nm.period(1)) : std::wstring(L"n/a"),
         D2D1::RectF(L, y + 2.0f, R, y + 20.0f), kFontSmallRight, hex(theme::kText));
    y += 30.0f;
    foldedH_[2] = y - sectionTop;
    }

    // Controls
    drawSection(L"CONTROLS", y);
    {
        const float gap = 7.0f, bw = (R - L - 4.0f * gap) / 5.0f;
        const std::wstring labels[5] = {paused_ ? (replay_ ? L"Replay" : L"Resume") : L"Pause", L"Reset", L"Step", L"Trail",
                                        L"Agent"};
        const bool         active[5] = {false, false, false, showTrail_, agentOn_};
        for (int i = 0; i < 5; ++i) {
            const float bx = L + static_cast<float>(i) * (bw + gap);
            drawButton(kBtnPause + i, D2D1::RectF(bx, y, bx + bw, y + 30.0f), labels[i], active[i]);
        }
        y += 40.0f;
    }
    drawSection(L"PRESETS", y);
    {  // on the heading, right to left: a picture, and saving and opening set-ups
        float right = R + 4.0f;
        if (gifRecording_) {  // the time recorded so far, in red, as the window's title shows it
            const std::wstring label = wfmt(L"\u25CF %.1f s", std::min(nowSeconds() - gifStart_, kGifSeconds));
            const float        w     = textWidth(label, kFontSmall);
            buttonRect_[kBtnGif]     = D2D1::RectF(right - w - 10.0f, y - 27.0f, right, y - 7.0f);
            if (hoverButton_ == kBtnGif) fillRound(buttonRect_[kBtnGif], 4.0f, hex(theme::kInk, 0.07f));
            text(label, D2D1::RectF(right - w - 5.0f, y - 26.0f, right - 5.0f, y - 8.0f), kFontSmall, hex(theme::kBad));
            right -= w + 12.0f;
        } else {
            drawLink(kBtnGif, right, y - 27.0f, gifSaving_ ? L"Saving GIF" U_ELLIPSIS : L"GIF");
        }
        drawLink(kBtnPicture, right, y - 27.0f, L"Picture");
        drawLink(kBtnOpenSetup, right, y - 27.0f, L"Open" U_ELLIPSIS);
        drawLink(kBtnSaveSetup, right, y - 27.0f, L"Save" U_ELLIPSIS);
        drawLink(kBtnExportCsv, right, y - 27.0f, L"CSV" U_ELLIPSIS);
    }
    {
        const float gap = 8.0f, bw = (R - L - 2.0f * gap) / 3.0f;
        for (int i = 0; i < kPresetCount; ++i) {
            const float bx = L + static_cast<float>(i % 3) * (bw + gap), by = y + static_cast<float>(i / 3) * 36.0f;
            drawButton(kBtnPreset0 + i, D2D1::RectF(bx, by, bx + bw, by + 30.0f), kPresets[i].name, i == preset_);
        }
        y += 2.0f * 36.0f + 6.0f;
    }
    {
        static const wchar_t* const kMethods[3] = {L"RK4  (4th order, accurate)", L"Euler-Cromer  (the prototype's)",
                                                   L"Euler  (1st order, unstable)"};
        text(L"Integrator", D2D1::RectF(L, y, L + 100.0f, y + 30.0f), kFontBody, hex(theme::kMuted));
        drawButton(kBtnIntegrator, D2D1::RectF(L + 96.0f, y, R, y + 30.0f), kMethods[static_cast<int>(sim_.integrator())],
                   sim_.integrator() != dp::Integrator::RK4);
        y += 40.0f;
    }
    text(L"Space pause  " U_DOT L"  R reset  " U_DOT L"  " U_LEFT L" " U_RIGHT L" step  " U_DOT L"  A agent  " U_DOT L"  Tab panel  " U_DOT
         L"  H help",
         D2D1::RectF(L, y, R, y + 16.0f), kFontSmall, hex(theme::kMuted));
    y += 26.0f;
    float full = y;
    for (int i = 0; i < 3; ++i)
        if (folded_[i]) full += foldedH_[i];
    if (std::fabs(y - panelContentH_) > 0.5f || std::fabs(full - panelFullH_) > 0.5f) relayout_ = true;  // (a section folded or opened)
    panelContentH_ = y;
    panelFullH_    = full;

    dc_->SetTransform(D2D1::Matrix3x2F::Identity());
    if (const float most = panelMaxScroll(); most > 0.0f) {  // where the panel is scrolled to
        const float h = std::max(30.0f, clientH_ * clientH_ / (clientH_ + most)), top = (clientH_ - h) * panelScroll_ / most;
        fillRound(D2D1::RectF(clientW_ - 6.0f, top + 2.0f, clientW_ - 2.0f, top + h - 2.0f), 2.0f, hex(theme::kInk, 0.25f));
    }
    endLayer(panelLayer_);
}

// A card left of the panel, beside what it is about: a slider or a button the mouse rests on, the slider
// whose value is being typed (with how to type it), or a note about a value just typed.
void App::drawTooltip() {
    if (showHelp_) return;
    const double now = nowSeconds();
    // what is typed first, then a note about a value just typed, then what the mouse rests on
    const bool note = typing_ < 0 && noteSlider_ >= 0 && now < noteUntil_;
    const int  item = typing_ >= 0 ? typing_ : note ? noteSlider_ : tipItem_ >= 0 && now - tipSince_ >= 0.6 ? tipItem_ : -1;
    if (item < 0) return;
    std::wstring       title, about, more, hint;
    D2D1_RECT_F        at{};  // panel coordinates
    D2D1_COLOR_F       hintColor = hex(theme::kFaint);
    if (item < kTipButton) {
        const SliderSpec& spec = kSliders[item];
        const SliderInfo& info = kSliderInfo[item];
        at                     = sliderRow_[item];
        title                  = spec.label;
        if (note) {
            about     = note_;
            hintColor = hex(theme::kWarn);
        } else {
            about = info.about;
            more  = L"From " + valueText(item, spec.lo) + L" to " + valueText(item, spec.hi);
            if (info.mark) more += L"  " U_DOT L"  the tick: " + std::wstring(info.mark) + L", " + valueText(item, spec.reference);
            if (typing_ == item && noteSlider_ != item && now < noteUntil_) {  // about the slider typed before
                hint      = note_;
                hintColor = hex(theme::kWarn);
            } else if (typing_ == item) {
                hint      = typedBad_ ? L"That is not a value: type a number, in " + std::wstring(info.units)
                                      : L"Enter: set it  " U_DOT L"  Esc: leave it  " U_DOT L"  Tab: the next one  " U_DOT
                                        L"  units: " + std::wstring(info.units);
                hintColor = hex(typedBad_ ? theme::kBad : theme::kMuted);
            } else {
                hint = L"Click the value to type one  " U_DOT L"  double-click: the preset's value  " U_DOT
                       L"  wheel: nudge it (Shift: finer)";
            }
        }
    } else {
        const int b = item - kTipButton;
        at          = buttonRect_[b];
        if (b >= kBtnPreset0 && b < kBtnPreset0 + kPresetCount) {
            title = std::wstring(L"Preset: ") + kPresets[b - kBtnPreset0].name;
            about = kPresets[b - kBtnPreset0].blurb;
            hint  = wfmt(L"Key %d  " U_DOT L"  sets every slider and the starting angles", b - kBtnPreset0 + 1);
        } else {
            switch (b) {
            case kBtnPause:
                title = paused_ ? (replay_ ? L"Replay" : L"Resume") : L"Pause";
                about = paused_ && replay_ ? L"Plays on from the moment shown: what follows is worked out again, the same as before."
                                           : L"Stops and starts the simulation. While it is stopped, the program uses no power.";
                hint  = L"Space";
                break;
            case kBtnReset:
                title = L"Reset";
                about = L"Starts the run again from its starting angles, with the sliders as they are.";
                hint  = L"R";
                break;
            case kBtnStep:
                title = L"Step";
                about = L"Pauses, then moves the run on by 1/60 s; Shift + " U_RIGHT L" moves it a whole second.";
                hint  = L"S or " U_RIGHT L"  " U_DOT L"  " U_LEFT L" steps back";
                break;
            case kBtnTrail:
                title = L"Trail";
                about = wfmt(L"Shows the path of the lower ball over the last %.1f s.", kTrailSeconds);
                hint  = L"T  " U_DOT L"  C clears it and the plots";
                break;
            case kBtnAgent:
                title = L"Agent";
                about = L"A neural network trained with PPO swings the pendulum up from hanging and balances it upright, "
                        L"with motors in both bearings.";
                hint  = L"A  " U_DOT L"  drop a .ckpt file on the window to run another policy";
                break;
            case kBtnSaveSetup:
                title = L"Save the set-up";
                about = L"Saves the sliders and the moment shown (the angles and how fast the arms turn) as a small "
                        L".dpsetup text file. Whoever opens it sees the same run from there: the simulation is exact.";
                hint  = L"Ctrl+S  " U_DOT L"  Ctrl+C copies it as a line of text, to paste in a message";
                break;
            case kBtnExportCsv:
                title = L"Export the run's data";
                about = L"Saves the run as a CSV file, for a spreadsheet or Python: a row every 10 ms of simulated time "
                        L"(up to the last 10 minutes, to the moment shown), with the angles, angular velocities, the balls' "
                        L"positions and speeds, the energies and the motors' torques, in SI units.";
                hint  = L"Ctrl+E";
                break;
            case kBtnOpenSetup:
                title = L"Open a set-up";
                about = L"Opens a .dpsetup file and starts its run from the moment it was saved.";
                hint  = L"Ctrl+O  " U_DOT L"  or drop the file on the window  " U_DOT L"  Ctrl+V pastes a set-up copied as text";
                break;
            case kBtnFoldMotion:
            case kBtnFoldEnergy:
            case kBtnFoldParams:
                title = folded_[b - kBtnFoldMotion] ? L"Show this section" : L"Fold this section away";
                about = folded_[b - kBtnFoldMotion] ? L"It shows a summary on its heading while folded."
                                                    : L"Its heading then shows a summary, and the panel's text grows to "
                                                      L"use the room.";
                break;
            case kBtnTheme:
                title = theme::light ? L"Dark theme" : L"Light theme";
                about = theme::light ? L"Dark colours, as in Blender: easy on the eyes in a dim room."
                                     : L"Light colours: easier to read in daylight, and for printing a picture.";
                hint  = L"L";
                break;
            case kBtnTextSmaller:
            case kBtnTextBigger:
                title = wfmt(L"Text size: %.0f%%", textSize_ * 100.0f);
                about = L"Makes the text, the panel, the charts and the labels over the 3D view smaller or larger. "
                        L"When the panel no longer fits, the wheel scrolls it (over a slider's track it still nudges the value).";
                hint  = L"Ctrl+=  /  Ctrl+-  " U_DOT L"  Ctrl+0: 100%";
                break;
            case kBtnGif:
                title = L"Animated GIF";
                about = wfmt(L"Records the next %.0f seconds of the 3D view as a looping GIF, saves it in Pictures\\Double "
                             L"Pendulum and copies the file, to paste in a message. Click again to stop sooner.",
                             kGifSeconds);
                hint  = L"Shift+F12";
                break;
            case kBtnPicture:
                title = L"Picture";
                about = L"Saves a PNG picture of the window in Pictures\\Double Pendulum, and copies it to the "
                        L"clipboard, to paste in a message or a document.";
                hint  = L"F12";
                break;
            case kBtnIntegrator:
                title = L"Integrator";
                about = L"How the motion is worked out step by step. RK4 is accurate; Euler-Cromer is what the "
                        L"prototype used; plain Euler gains energy until it blows up. Click to go round them.";
                hint  = L"I";
                break;
            default: return;
            }
        }
    }
    // Lay it out: wrapped lines in a card 320 DIPs wide, its top level with the item, kept in the window.
    const float w = 320.0f, pad = 12.0f, inner = w - 2.0f * pad;
    const std::vector<std::wstring> aboutLines = about.empty() ? std::vector<std::wstring>() : wrapText(about, inner, kFontSmall);
    const std::vector<std::wstring> moreLines  = more.empty() ? std::vector<std::wstring>() : wrapText(more, inner, kFontSmall);
    const std::vector<std::wstring> hintLines  = hint.empty() ? std::vector<std::wstring>() : wrapText(hint, inner, kFontSmall);
    const float lh = 16.5f;
    const float h  = pad + 20.0f + lh * static_cast<float>(aboutLines.size() + moreLines.size()) +
                    (hintLines.empty() ? 0.0f : 6.0f + lh * static_cast<float>(hintLines.size())) + pad - 2.0f;
    const float right = panel_.left - 10.0f, left = std::max(8.0f, right - w);
    const float top   = std::clamp(at.top * panelScale_ - panelScroll_ - 4.0f, 8.0f, std::max(8.0f, clientH_ - 8.0f - h));
    const D2D1_RECT_F card = D2D1::RectF(left, top, left + w, top + h);
    fillRound(D2D1::RectF(card.left + 2.0f, card.top + 4.0f, card.right + 2.0f, card.bottom + 4.0f), 8.0f, hex(0x000000, theme::kShadowAlpha));
    fillRound(card, 8.0f, hex(theme::kSurface, 0.98f));
    strokeRound(card, 8.0f, hex(note ? theme::kWarn : theme::kLine));
    float y = top + pad - 2.0f;
    text(title, D2D1::RectF(left + pad, y, card.right - pad, y + 20.0f), kFontKey, hex(theme::kText));
    y += 20.0f;
    for (const std::wstring& l : aboutLines) {
        text(l, D2D1::RectF(left + pad, y, card.right - pad, y + lh), kFontSmall, hex(note ? theme::kWarn : theme::kText, note ? 1.0f : 0.9f));
        y += lh;
    }
    for (const std::wstring& l : moreLines) {
        text(l, D2D1::RectF(left + pad, y, card.right - pad, y + lh), kFontSmall, hex(theme::kMuted));
        y += lh;
    }
    if (!hintLines.empty()) y += 6.0f;
    for (const std::wstring& l : hintLines) {
        text(l, D2D1::RectF(left + pad, y, card.right - pad, y + lh), kFontSmall, hintColor);
        y += lh;
    }
}

void App::drawHelp() {
    struct Row {
        const wchar_t* key;
        const wchar_t* what;
    };
    static const Row rows[] = {
        {L"Drag a ball", L"Move it; release while moving to throw it"},
        {L"Drag the view", L"Orbit  (Shift: pan, Ctrl: zoom; the middle button too; Alt over a ball)"},
        {L"Right drag  /  wheel", L"Pan  /  zoom the view  (Ctrl / Shift + wheel: pan sideways / up and down)"},
        {L"Numpad 1, 3, 7", L"Front, right, top view  (Ctrl: back, left, bottom)  " U_DOT L"  9: the opposite view"},
        {L"Numpad 2 4 6 8", L"Orbit in 15" U_DEG L" steps  " U_DOT L"  5: perspective / orthographic  " U_DOT L"  + " U_MINUS L": zoom"},
        {L"Numpad 0  /  Home", L"Back to the camera view  /  frame the whole pendulum"},
        {L"Gizmo (top right)", L"Click an axis to look along it, drag it to orbit; buttons: zoom, pan, camera, ortho"},
        {L"Tab  /  F11", L"Hide / show the panel and the plots (the last gizmo button too)  /  full screen"},
        {L"Drag a slider", L"Change a parameter  (wheel: fine steps, double-click: preset value, click the value: type it)"},
        {L"Space", L"Pause / resume"},
        {L"R", L"Restart from the initial position"},
        {U_LEFT L"  " U_RIGHT L"  or  S", L"Step 1/60 s back or forward  (pauses; Shift: a whole second)"},
        {L"Drag the energy chart", L"Rewind: the last minute is kept, and replays exactly from any moment"},
        {L"End", L"Back to now, after rewinding"},
        {L"1 " U_ENDASH L" 6", L"Load a preset"},
        {L"A", L"Agent mode: a policy trained with PPO drives motors in both bearings"},
        {L"Drop a file", L"Drop a policy (.ckpt) on the window to run it in agent mode"},
        {L"I", L"Switch integrator: RK4 / Euler-Cromer / Euler"},
        {L"T  /  C", L"Toggle the trails (both balls, coloured by speed)  /  clear the trails and the plots"},
        {L"F", L"Arrows on the balls: velocity, weight and the arms' pull"},
        {L"K", L"Chaos: 8 copies started 0.001" U_ENDASH L"0.008" U_DEG L" apart, to watch them split"},
        {L"P", L"Poincar\u00E9 section instead of the path: arm 2 each time arm 1 passes 0" U_DEG},
        {L"M", L"Map of chaos: how soon an arm flips, from any start; click it to start there"},
        {L"Ctrl+S  /  Ctrl+O", L"Save the set-up and the moment shown  /  open one (or drop a .dpsetup file)"},
        {L"Ctrl+E", L"Export the run's data as CSV: a row every 10 ms, up to the last 10 minutes"},
        {L"L", L"Light or dark theme"},
        {L"Ctrl+=  /  -  /  0", L"Larger  /  smaller text  /  back to 100%"},
        {L"Ctrl+Z  /  Ctrl+Y", L"Undo  /  redo a change of a slider, preset, set-up, throw or restart"},
        {L"Ctrl+C  /  Ctrl+V", L"Copy the set-up as a line of text, to paste in a message  /  open one pasted"},
        {L"F12", L"Save a picture of the window (Pictures\\Double Pendulum), and copy it"},
        {L"Shift+F12", L"Record a 4 s GIF of the 3D view (again: stop); saved there and copied as a file"},
        {L"G  /  B", L"Ghosts: the arms 0.05" U_ENDASH L"0.3 s ago  /  motion blur on or off"},
        {L"+  /  " U_MINUS, L"Faster / slower time  (the keys next to 0, not the numpad's)"},
        {L"H,  F1,  Esc", L"Show / hide this help  (Esc also leaves full screen)"},
    };
    static const wchar_t kPhysics[] =
        L"Each arm is a solid aluminium rod with a solid steel ball at its end, so its mass, centre of mass and "
        L"moment of inertia follow from real dimensions (a 1 kg steel ball is 62 mm across). The bearings have "
        L"viscous friction, and the air pushes back on the balls and along the rods with quadratic drag, "
        L"F = " U_HALF U_RHO L" Cd A |v| v. Lagrange's equations of motion are integrated with a fixed-step "
        L"4th-order Runge" U_ENDASH L"Kutta method at true real-time speed.\n\n"
        L"Friction and drag can only remove energy, so kinetic + potential + dissipated energy must stay constant "
        L"(minus the work of the motors in agent mode). The dashed green line and the energy-balance error show how "
        L"accurate the integration is: switch to the Euler integrators to see why the method matters.";
    static const wchar_t kAgent[] =
        L"Press A and a neural network trained by reinforcement learning (PPO, written from scratch in rl/) drives a "
        L"motor in the pivot and one in the joint. Fifty times a second it reads the angles and angular velocities "
        L"and picks the two torques, drawn as arcs around the bearings. It swings the pendulum up from hanging and "
        L"balances it upside down: throw it off balance and it catches it again. Train your own policy with "
        L"ppo_train.exe; this window picks up every better policy as soon as training saves it. A policy can also "
        L"be trained for the elbow motor alone (the acrobot), and to hand the pendulum over to an LQR controller "
        L"near the top: the badge shows when the LQR is in control.";

    // Wrapped paragraphs, measured first so the box fits its contents.
    const float W = 720.0f, L = 30.0f, R = W - 30.0f;
    IDWriteTextLayout* para[2] = {};
    float              paraH[2] = {};
    const wchar_t*     paraText[2] = {kPhysics, kAgent};
    for (int i = 0; i < 2; ++i) {
        const UINT32 n = static_cast<UINT32>(std::wcslen(paraText[i]));
        if (SUCCEEDED(dwrite_->CreateTextLayout(paraText[i], n, font_[kFontHelp], R - L, 2000.0f, &para[i]))) {
            DWRITE_TEXT_METRICS m{};
            para[i]->GetMetrics(&m);
            paraH[i] = m.height;
        }
    }
    const float rowsH = 25.0f * static_cast<float>(sizeof(rows) / sizeof(rows[0]));
    const float H     = 64.0f + rowsH + 2.0f * (14.0f + 30.0f) + paraH[0] + paraH[1] + 48.0f;

    fillRect(D2D1::RectF(0.0f, 0.0f, clientW_, clientH_), hex(0x000000, 0.62f));
    const float sc = std::min(1.0f, std::min((clientW_ - 40.0f) / W, (clientH_ - 40.0f) / H));
    dc_->SetTransform(D2D1::Matrix3x2F::Scale(sc, sc) *
                      D2D1::Matrix3x2F::Translation((clientW_ - W * sc) * 0.5f, (clientH_ - H * sc) * 0.5f));
    const D2D1_RECT_F box = D2D1::RectF(0.0f, 0.0f, W, H);
    fillRound(box, 14.0f, hex(theme::kCard));
    strokeRound(box, 14.0f, hex(theme::kLine));

    float y = 22.0f;
    text(L"How to use", D2D1::RectF(L, y, R, y + 30.0f), kFontTitle, hex(theme::kText));
    y += 42.0f;
    for (const Row& r : rows) {
        text(r.key, D2D1::RectF(L, y, L + 160.0f, y + 22.0f), kFontKey, hex(theme::kAccent));
        text(r.what, D2D1::RectF(L + 160.0f, y, R, y + 22.0f), kFontBody, hex(theme::kText));
        y += 25.0f;
    }
    static const wchar_t* const kHeadings[2] = {L"The physics", L"Agent mode"};
    for (int i = 0; i < 2; ++i) {
        y += 14.0f;
        text(kHeadings[i], D2D1::RectF(L, y, R, y + 24.0f), kFontHeading, hex(theme::kText));
        y += 30.0f;
        if (para[i]) {
            brush_->SetColor(hex(theme::kMuted));
            dc_->DrawTextLayout(D2D1::Point2F(L, y), para[i], brush_);
            safeRelease(para[i]);
        }
        y += paraH[i];
    }
    text(L"Click anywhere or press H to close", D2D1::RectF(L, H - 36.0f, R, H - 14.0f), kFontSmallCenter, hex(theme::kFaint));
    dc_->SetTransform(D2D1::Matrix3x2F::Identity());
}

// ---- Input -------------------------------------------------------------------------------------------------
// The ball under the mouse (1 or 2; 0: none), with a generous margin around small balls.
int App::hitBall(float x, float y) const {
    if (!viewReady_) return 0;
    const float          s = dpi_ / 96.0f;
    const Rig&           g = rig_;
    const dp::Kinematics k = dp::kinematics(sim_.model(), sim_.state());
    const v3d::V3 centre[2] = {{static_cast<float>(k.joint.x), g.y1, g.H + static_cast<float>(k.joint.y)},
                               {static_cast<float>(k.tip.x), g.y2, g.H + static_cast<float>(k.tip.y)}};
    const float   radius[2] = {g.r1, g.r2};
    float         d[2] = {1e9f, 1e9f}, r[2] = {0.0f, 0.0f};
    for (int i = 0; i < 2; ++i) {
        float sx, sy;
        if (!camera_.project(centre[i], sx, sy)) continue;
        d[i] = std::hypot(x - (canvas_.left + sx / s), y - (canvas_.top + sy / s));
        const float dips = radius[i] / (s * camera_.pixelSize(std::max(camera_.depthOf(centre[i]), 1e-3f)));
        r[i] = std::max(std::max(dips, 7.0f) + 8.0f, 18.0f);
    }
    if (d[1] <= r[1] && (d[1] <= d[0] || d[0] > r[0])) return 2;
    if (d[0] <= r[0]) return 1;
    return 0;
}

int App::hitSlider(D2D1_POINT_2F q, bool trackOnly) const {
    for (int i = 0; i < kParamCount; ++i) {
        const D2D1_RECT_F& r = trackOnly ? sliderHit_[i] : sliderRow_[i];
        if (q.x >= r.left && q.x <= r.right && q.y >= r.top && q.y < r.bottom) return i;
    }
    return -1;
}

int App::hitValue(D2D1_POINT_2F q) const {
    for (int i = 0; i < kParamCount; ++i) {
        const D2D1_RECT_F& r = sliderValue_[i];
        if (q.x >= r.left && q.x <= r.right && q.y >= r.top - 2.0f && q.y < r.bottom + 2.0f) return i;  // the whole row's height
    }
    return -1;
}

int App::hitButton(D2D1_POINT_2F q) const {
    for (int i = 0; i < kButtonCount; ++i) {
        const D2D1_RECT_F& r = buttonRect_[i];
        if (q.x >= r.left && q.x <= r.right && q.y >= r.top && q.y <= r.bottom) return i;
    }
    return -1;
}

void App::updateHover() {
    hoverBall_   = 0;
    hoverSlider_ = -1;
    hoverButton_ = -1;
    hoverGizmo_  = -1;
    hoverChart_  = false;
    hoverPhaseMode_ = -1;
    if (!mouseInside_ || showHelp_ || activeSlider_ >= 0 || dragBall_ || scrubbing_ || nav_ != Nav::None) return;
    if (overPanel(mouseX_)) {
        const D2D1_POINT_2F q = toPanel(mouseX_, mouseY_);
        hoverSlider_ = hitSlider(q, false);
        hoverButton_ = hitButton(q);
    } else if (inCanvas(mouseX_, mouseY_)) {
        if (mapOpen_) return;
        hoverGizmo_ = hitGizmo(mouseX_, mouseY_);
        if (hoverGizmo_ < 0 && GetKeyState(VK_MENU) >= 0) hoverBall_ = hitBall(mouseX_, mouseY_);
    } else {
        hoverChart_     = overChart(mouseX_, mouseY_);
        hoverPhaseMode_ = -1;
        for (int i = 0; i < 2; ++i) {
            const D2D1_RECT_F& m = phaseMode_[i];
            if (!focus_ && mouseX_ >= m.left && mouseX_ <= m.right && mouseY_ >= m.top && mouseY_ <= m.bottom) hoverPhaseMode_ = i;
        }
    }
    // A tooltip shows when the mouse rests on a slider or a button (drawTooltip); a timer wakes the
    // program to show it when nothing else is moving.
    const int item = hoverSlider_ >= 0 ? hoverSlider_ : hoverButton_ >= 0 ? kTipButton + hoverButton_ : -1;
    if (item != tipItem_) {
        tipItem_  = item;
        tipSince_ = nowSeconds();
        if (item >= 0 && hwnd_) SetTimer(hwnd_, 2, 650, nullptr);
    }
}

void App::onMouseDown(float x, float y, bool doubleClick) {
    mouseX_ = x;
    mouseY_ = y;
    if (showHelp_) {
        showHelp_ = false;
        return;
    }
    if (mapOpen_ && inCanvas(x, y)) {  // a point of the map starts the pendulum there; elsewhere, the map closes
        double th1, th2;
        if (mapAngles(x, y, th1, th2)) mapStart(th1, th2);
        else mapOpen_ = false;
        return;
    }
    if (nav_ != Nav::None) return;  // already navigating with another button
    tipItem_ = -1;
    if (typing_ >= 0) {  // a click in the box keeps typing; anywhere else sets what was typed (if it is a value)
        if (overPanel(x) && hitValue(toPanel(x, y)) == typing_) {
            typedAll_   = false;
            caret_      = typed_.size();
            caretSince_ = nowSeconds();
            return;
        }
        if (!endTyping(true)) endTyping(false);
    }
    if (overPanel(x)) {
        const D2D1_POINT_2F q = toPanel(x, y);
        const int value = hitValue(q);
        if (value >= 0) {  // type a value
            beginTyping(value);
            return;
        }
        const int row = hitSlider(q, false);
        if (row >= 0 && doubleClick) {  // double-click: back to the preset's value
            undoGroup_ = -1;
            setParamValue(row, presetValue(row));
            return;
        }
        const int slider = hitSlider(q, true);
        if (slider >= 0) {
            undoGroup_    = -1;  // (a new drag: a step of its own)
            activeSlider_ = slider;
            SetCapture(hwnd_);
            setSliderFromX(slider, q.x);
            return;
        }
        const int button = hitButton(q);
        if (button >= 0) {
            pressedButton_ = button;
            SetCapture(hwnd_);
        }
        return;
    }
    if (hoverPhaseMode_ >= 0) {  // the configuration chart: the path, or the Poincare section
        poincare_ = hoverPhaseMode_ == 1;
        return;
    }
    if (overChart(x, y)) {  // rewind along the energy chart
        beginScrub(x);
        SetCursor(LoadCursorW(nullptr, cursorShape()));
        return;
    }
    if (!inCanvas(x, y)) return;
    const int item = hitGizmo(x, y);
    if (item >= 0) {  // the gizmo: a click acts on release, a drag orbits (or zooms, or pans)
        gizmoPress_ = item;
        gizmoMoved_ = false;
        pressX_     = x;
        pressY_     = y;
        beginNav(item == 7 ? Nav::Zoom : item == 8 ? Nav::Pan : Nav::Orbit, 1, x, y);
        return;
    }
    const int ball = GetKeyState(VK_MENU) < 0 ? 0 : hitBall(x, y);  // with Alt the view moves, even over a ball
    if (ball) {
        beginDrag(ball);
        SetCapture(hwnd_);
        dragTo(x, y);
        return;
    }
    const bool shift = GetKeyState(VK_SHIFT) < 0, ctrl = GetKeyState(VK_CONTROL) < 0;
    beginNav(shift ? Nav::Pan : ctrl ? Nav::Zoom : Nav::Orbit, 1, x, y);
}

void App::onMouseMove(float x, float y) {
    mouseX_      = x;
    mouseY_      = y;
    mouseInside_ = true;
    if (!trackingMouse_) {
        TRACKMOUSEEVENT tme{};
        tme.cbSize     = sizeof(tme);
        tme.dwFlags    = TME_LEAVE;
        tme.hwndTrack  = hwnd_;
        trackingMouse_ = TrackMouseEvent(&tme) != FALSE;
    }
    if (activeSlider_ >= 0) {
        setSliderFromX(activeSlider_, toPanel(x, y).x);
    } else if (dragBall_) {
        dragTo(x, y);
    } else if (scrubbing_) {
        scrubTo(x);
        SetCursor(LoadCursorW(nullptr, cursorShape()));  // the window has the capture: no WM_SETCURSOR
    } else if (nav_ != Nav::None) {
        const bool click = gizmoPress_ >= 0 && gizmoPress_ != 7 && gizmoPress_ != 8;  // a press that may be a click
        if (click && !gizmoMoved_) {
            if (std::hypot(x - pressX_, y - pressY_) < 3.0f) return;
            gizmoMoved_ = true;
        }
        const float dx = x - navX_, dy = y - navY_;
        navX_ = x;
        navY_ = y;
        if (nav_ == Nav::Orbit) orbit(dx, dy);
        else if (nav_ == Nav::Pan) pan(dx, dy);
        else zoomBy(std::exp(0.006f * dy), false);  // up zooms in, down zooms out
        SetCursor(LoadCursorW(nullptr, cursorShape()));  // the window has the capture: no WM_SETCURSOR
    }
    updateHover();
}

void App::onMouseUp(float x, float y) {
    mouseX_ = x;
    mouseY_ = y;
    activeSlider_ = -1;
    if (pressedButton_ >= 0) {
        const int button = pressedButton_;
        pressedButton_ = -1;
        if (hitButton(toPanel(x, y)) == button) activate(button);
    }
    if (dragBall_) endDrag();
    endScrub();
    if (nav_ != Nav::None && navButton_ == 1) endNav(true);
    if (GetCapture() == hwnd_ && nav_ == Nav::None) ReleaseCapture();
}

// The middle button orbits (Shift: pans, Ctrl: zooms) and the right button pans, as in Blender.
void App::onNavButton(int button, bool down, float x, float y) {
    mouseX_ = x;
    mouseY_ = y;
    if (!down) {
        if (nav_ != Nav::None && navButton_ == button) {
            endNav(false);
            if (GetCapture() == hwnd_ && !dragBall_ && !scrubbing_ && activeSlider_ < 0 && pressedButton_ < 0) ReleaseCapture();
        }
        return;
    }
    if (showHelp_ || nav_ != Nav::None || dragBall_ || scrubbing_ || activeSlider_ >= 0 || pressedButton_ >= 0 ||
        !inCanvas(x, y))
        return;
    const bool shift = GetKeyState(VK_SHIFT) < 0, ctrl = GetKeyState(VK_CONTROL) < 0;
    beginNav(button == 3 || shift ? Nav::Pan : ctrl ? Nav::Zoom : Nav::Orbit, button, x, y);
}

void App::beginNav(Nav mode, int button, float x, float y) {
    nav_       = mode;
    navButton_ = button;
    navX_      = x;
    navY_      = y;
    hoverBall_ = 0;
    SetCapture(hwnd_);
    SetCursor(LoadCursorW(nullptr, cursorShape()));
}

// Ends a mouse navigation. A press on the gizmo that did not move is a click, which acts now:
// a ball looks along its axis (along the opposite one if that is the view already).
void App::endNav(bool apply) {
    const int  item  = gizmoPress_;
    const bool click = apply && item >= 0 && !gizmoMoved_;
    nav_        = Nav::None;
    navButton_  = 0;
    gizmoPress_ = -1;
    gizmoMoved_ = false;
    if (!click) return;
    if (item <= 5) snapView(axisView_ == item + 1 ? (item ^ 1) + 1 : item + 1);
    else if (item == 9) cameraView();
    else if (item == 10) setOrtho(!ortho_);
    else if (item == 11) setFocus(!focus_);
}

void App::onCaptureLost() {
    activeSlider_  = -1;
    pressedButton_ = -1;
    if (dragBall_) endDrag();
    endScrub();
    if (nav_ != Nav::None) endNav(false);
}

void App::onWheel(float x, float y, double notches, WPARAM keys) {
    if (showHelp_ || (mapOpen_ && inCanvas(x, y))) return;
    if (inCanvas(x, y)) {  // zoom, as in Blender (Ctrl: pan sideways, Shift: pan up and down)
        const float step = static_cast<float>(notches) * 40.0f;
        if (keys & MK_CONTROL) pan(step, 0.0f);
        else if (keys & MK_SHIFT) pan(0.0f, step);
        else zoomBy(std::pow(1.2f, static_cast<float>(-notches)), true);
        return;
    }
    if (!overPanel(x)) return;
    if (panelMaxScroll() > 0.0f && hitSlider(toPanel(x, y), true) < 0) {  // the panel is taller than the window: scroll it
        panelScroll_ = std::clamp(panelScroll_ - static_cast<float>(notches) * 60.0f, 0.0f, panelMaxScroll());
        updateHover();
        return;
    }
    const int id = hitSlider(toPanel(x, y), false);
    if (id < 0) return;
    if (typing_ >= 0 && !endTyping(true)) endTyping(false);
    const bool   fine = (keys & (MK_SHIFT | MK_CONTROL)) != 0;
    const double u    = valueToSlider(kSliders[id], paramValue(id)) + notches * (fine ? 0.002 : 0.01);
    setParamValue(id, sliderToValue(kSliders[id], u));
}

void App::setSliderFromX(int id, float panelX) {
    const double u = (panelX - sliderX0_[id]) / (sliderX1_[id] - sliderX0_[id]);
    setParamValue(id, sliderToValue(kSliders[id], u));
}

// ---- Typing a value ----------------------------------------------------------------------------------
// A click on a slider's value turns it into a box with the value selected. Enter sets what was typed,
// Esc leaves it as it was, Tab and the up and down keys go on to the next or the previous slider. A value
// beyond the slider's range is kept within it, with a note saying so.
void App::beginTyping(int id) {
    folded_[2] = false;
    typing_     = id;
    typed_      = typedStart(id, paramValue(id), typedUnit_, typedUnitText_);
    caret_      = typed_.size();
    typedAll_   = true;
    typedBad_   = false;
    caretSince_ = nowSeconds();
    if (hwnd_) SetTimer(hwnd_, 3, 530, nullptr);  // the caret blinks while nothing else moves
}

bool App::endTyping(bool apply) {
    if (typing_ < 0) return true;
    const int id = typing_;
    if (apply) {
        double v = 0.0;
        if (!parseTyped(id, typed_, typedUnit_, v)) {
            typedBad_   = true;
            caretSince_ = nowSeconds();
            return false;
        }
        const SliderSpec& spec = kSliders[id];
        if (v < spec.lo - 1e-9 * spec.hi || v > spec.hi * (1.0 + 1e-9)) {
            note_       = std::wstring(spec.label) + L" was kept within its range: " + valueText(id, spec.lo) + L" to " +
                    valueText(id, spec.hi);
            noteSlider_ = id;
            noteUntil_  = nowSeconds() + 4.0;
            if (hwnd_) SetTimer(hwnd_, 2, 4100, nullptr);  // to take the note away
        }
        undoGroup_ = -1;
        setParamValue(id, v);
    }
    typing_   = -1;
    typedBad_ = false;
    if (hwnd_) KillTimer(hwnd_, 3);
    return true;
}

// Enter, Esc, Tab and Backspace act as characters, so they keep their place among the characters
// typed before them (a key's character comes after the key, behind keys pressed meanwhile).
void App::typingChar(wchar_t c) {
    if (typing_ < 0) return;
    caretSince_ = nowSeconds();
    if (c == L'\r' || c == 27) {
        endTyping(c == L'\r');
        return;
    }
    if (c == L'\t') {  // set it, and type the next (or with Shift the previous) slider's value
        const int id = typing_, step = GetKeyState(VK_SHIFT) < 0 ? kParamCount - 1 : 1;
        if (endTyping(true)) beginTyping((id + step) % kParamCount);
        return;
    }
    if (c == L'\b') {
        if (typedAll_) {
            typed_.clear();
            caret_ = 0;
        } else if (caret_ > 0) {
            typed_.erase(--caret_, 1);
        }
        typedAll_ = false;
        typedBad_ = false;
        return;
    }
    if (c < 32 || c == 127) return;
    std::wstring t = typedAll_ ? std::wstring() : typed_;
    size_t       at = typedAll_ ? 0 : caret_;
    t.insert(at, 1, c);
    const D2D1_RECT_F& b    = sliderValue_[typing_];
    const float        room = b.right - b.left - 14.0f - textWidth(typedUnitText_, kFontSmall);
    if (t.size() > 24 || textWidth(t, kFontKey) > room) return;  // it would not fit in the box
    typed_      = t;
    caret_      = at + 1;
    typedAll_   = false;
    typedBad_   = false;
    caretSince_ = nowSeconds();
}

void App::typingKey(WPARAM key) {
    const bool ctrl = GetKeyState(VK_CONTROL) < 0;
    caretSince_ = nowSeconds();
    auto clearAll = [&] {
        if (!typedAll_) return false;
        typed_.clear();
        caret_    = 0;
        typedAll_ = false;
        return true;
    };
    switch (key) {
    case VK_UP:
    case VK_DOWN: {  // set it, and type the previous (or the next) slider's value
        const int id = typing_, step = key == VK_UP ? kParamCount - 1 : 1;
        if (endTyping(true)) beginTyping((id + step) % kParamCount);
        break;
    }
    case VK_DELETE:
        if (!clearAll() && caret_ < typed_.size()) typed_.erase(caret_, 1);
        typedBad_ = false;
        break;
    case VK_LEFT:
        if (typedAll_) caret_ = 0;
        else if (caret_ > 0) --caret_;
        typedAll_ = false;
        break;
    case VK_RIGHT:
        if (typedAll_) caret_ = typed_.size();
        else if (caret_ < typed_.size()) ++caret_;
        typedAll_ = false;
        break;
    case VK_HOME: caret_ = 0; typedAll_ = false; break;
    case VK_END:  caret_ = typed_.size(); typedAll_ = false; break;
    case 'A':
        if (ctrl) typedAll_ = true;
        break;
    case 'V':  // paste: the first line of the clipboard's text
        if (ctrl && OpenClipboard(hwnd_)) {
            if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
                if (const wchar_t* p = static_cast<const wchar_t*>(GlobalLock(h))) {
                    for (; *p && *p != L'\r' && *p != L'\n'; ++p) typingChar(*p);
                    GlobalUnlock(h);
                }
            }
            CloseClipboard();
        }
        break;
    default: break;  // other keys (Enter, Esc, Tab too) type through WM_CHAR, and work no shortcuts meanwhile
    }
}

void App::onKey(WPARAM key, LPARAM lp) {
    if (typing_ >= 0) return typingKey(key);
    if (scrubbing_) return;  // the mouse holds the run in the past
    const int pad = numpadKey(key, lp);
    if (pad >= 0) {
        onNumpad(pad);
        return;
    }
    if (GetKeyState(VK_CONTROL) < 0 && !(lp & (1 << 30))) {  // saving and sharing (not while a key repeats)
        switch (key) {
        case 'S': saveSetupDialog(); return;
        case 'E': exportCsvDialog(); return;
        case 'Z': undoRedo(GetKeyState(VK_SHIFT) < 0); return;
        case VK_OEM_PLUS:
        case VK_ADD: setTextSize(textSize_ + 0.1f); return;
        case VK_OEM_MINUS:
        case VK_SUBTRACT: setTextSize(textSize_ - 0.1f); return;
        case '0':
        case VK_NUMPAD0: setTextSize(1.0f); return;
        case 'Y': undoRedo(true); return;
        case 'O': openSetupDialog(); return;
        case 'C': copySetup(); return;
        case 'V': pasteSetup(); return;
        default: break;
        }
    }
    if (key >= '1' && key < static_cast<WPARAM>('1' + kPresetCount)) {
        loadPreset(static_cast<int>(key - '1'));
        return;
    }
    switch (key) {
    case VK_SPACE: activate(kBtnPause); break;
    case 'R':      activate(kBtnReset); break;
    case 'L':      activate(kBtnTheme); break;
    case 'S':
    case VK_RIGHT:  // a frame on (Shift: a second)
        if (GetKeyState(VK_SHIFT) < 0) singleStep(1.0);
        else activate(kBtnStep);
        break;
    case VK_LEFT:   stepBack(GetKeyState(VK_SHIFT) < 0 ? 1.0 : 1.0 / 60.0); break;  // a frame back (Shift: a second)
    case VK_END:    goLive(); break;  // the End key (the numpad's 1 is the front view)
    case 'T':      activate(kBtnTrail); break;
    case 'G':      showGhosts_ = !showGhosts_; break;
    case 'B':      motionBlur_ = !motionBlur_; break;
    case 'F':      showForces_ = !showForces_; break;
    case 'M':
        mapOpen_ = !mapOpen_;
        break;
    case 'P':
        poincare_ = !poincare_;
        break;
    case 'K':
        if (agentOn_) {
            showNotice(L"The copies are for the free pendulum: press A to stop the agent first", true);
        } else {
            chaos_ = !chaos_;
            if (chaos_) seedTwins();
        }
        break;
    case 'A':      activate(kBtnAgent); break;
    case 'I':      activate(kBtnIntegrator); break;
    case 'C':
        clearHistory();
        record(true);
        break;
    case 'H':
    case VK_F1:        showHelp_ = !showHelp_; break;
    case VK_ESCAPE:  // the help first, then the map, then full screen
        if (showHelp_) showHelp_ = false;
        else if (mapOpen_) mapOpen_ = false;
        else setFullscreen(false);
        break;
    case VK_TAB:  // not while a key repeats, nor while the mouse holds something the layout would move
    case VK_F11:
        if ((lp & (1 << 30)) || activeSlider_ >= 0 || pressedButton_ >= 0 || dragBall_ || nav_ != Nav::None) break;
        if (key == VK_TAB) setFocus(!focus_);
        else setFullscreen(!fullscreen_);
        break;
    case VK_HOME:      frameAll(); break;  // the Home key itself (the numpad's 7 is the top view)
    case VK_F12:
        if (lp & (1 << 30)) break;  // (not while it repeats)
        if (GetKeyState(VK_SHIFT) < 0) activate(kBtnGif);
        else pictureWanted_ = true;
        break;
    case VK_OEM_PLUS:  setParamValue(kTimeScale, timeScale_ * 1.25); break;
    case VK_OEM_MINUS: setParamValue(kTimeScale, timeScale_ / 1.25); break;
    default: break;
    }
}

// Focus mode: the side panel and the plots step aside, and the 3D view takes the whole window
// (computeLayout); the view frames the pendulum again for its new size (updateCamera).
void App::setFocus(bool on) {
    if (on && typing_ >= 0 && !endTyping(true)) endTyping(false);  // the panel goes
    focus_ = on;
}

// Full screen: the window loses its frame and covers the monitor it is on; back in a window, it
// returns to where it was, maximized or not.
void App::setFullscreen(bool on) {
    if (on == fullscreen_ || !hwnd_) return;
    const LONG_PTR style = GetWindowLongPtrW(hwnd_, GWL_STYLE);
    if (on) {
        MONITORINFO mi{};
        mi.cbSize         = sizeof(mi);
        windowed_.length = sizeof(windowed_);
        if (!GetWindowPlacement(hwnd_, &windowed_) ||
            !GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &mi))
            return;
        fullscreen_ = true;
        SetWindowLongPtrW(hwnd_, GWL_STYLE, style & ~static_cast<LONG_PTR>(WS_OVERLAPPEDWINDOW));
        SetWindowPos(hwnd_, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        fullscreen_ = false;
        SetWindowLongPtrW(hwnd_, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(hwnd_, &windowed_);
        SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
}

// The numpad works the view, as in Blender. Steps orbit the way a mouse drag would.
void App::onNumpad(int key) {
    const bool  ctrl    = GetKeyState(VK_CONTROL) < 0;
    const float step    = 15.0f * v3d::kPiF / 180.0f;
    const float panStep = 0.1f * (canvas_.bottom - canvas_.top);  // DIPs
    switch (key) {
    case 0: cameraView(); break;
    case 1: snapView(ctrl ? 3 : 4); break;  // front (Ctrl: back)
    case 3: snapView(ctrl ? 2 : 1); break;  // right (Ctrl: left)
    case 7: snapView(ctrl ? 6 : 5); break;  // top (Ctrl: bottom)
    case 9:                                 // the opposite view
        if (axisView_ > 0) snapView(((axisView_ - 1) ^ 1) + 1);
        else orbitStep(v3d::kPiF, -2.0f * viewGoal_.pitch);
        break;
    case 5: setOrtho(!ortho_); break;
    case 2:
        if (ctrl) pan(0.0f, -panStep);
        else orbitStep(0.0f, step);
        break;
    case 8:
        if (ctrl) pan(0.0f, panStep);
        else orbitStep(0.0f, -step);
        break;
    case 4:
        if (ctrl) pan(panStep, 0.0f);
        else orbitStep(step, 0.0f);
        break;
    case 6:
        if (ctrl) pan(-panStep, 0.0f);
        else orbitStep(-step, 0.0f);
        break;
    case 10: frameAll(); break;  // "view selected": the pendulum is all there is
    case 11: zoomBy(1.0f / 1.2f, true); break;
    case 12: zoomBy(1.2f, true); break;
    default: break;
    }
}

void App::activate(int button) {
    switch (button) {
    case kBtnPause:
        if (sim_.diverged()) {  // after a blow-up, Space restarts the run
            restart(initial_);
            paused_ = false;
        } else {
            paused_ = !paused_;
        }
        accumulator_ = 0.0;
        break;
    case kBtnReset:
        pushUndo(L"restart", true);
        restart(initial_);
        break;
    case kBtnStep:  singleStep(1.0 / 60.0); break;
    case kBtnTrail: showTrail_ = !showTrail_; break;
    case kBtnAgent: setAgent(!agentOn_); break;
    case kBtnSaveSetup: saveSetupDialog(); break;
    case kBtnExportCsv: exportCsvDialog(); break;
    case kBtnOpenSetup: openSetupDialog(); break;
    case kBtnPicture:   pictureWanted_ = true; break;
    case kBtnGif:       gifRecording_ ? stopGif() : startGif(); break;
    case kBtnTheme:       setTheme(!theme::light); break;
    case kBtnTextSmaller: setTextSize(textSize_ - 0.1f); break;
    case kBtnTextBigger:  setTextSize(textSize_ + 0.1f); break;
    case kBtnFoldMotion:
    case kBtnFoldEnergy:
    case kBtnFoldParams:
        folded_[button - kBtnFoldMotion] = !folded_[button - kBtnFoldMotion];
        if (button == kBtnFoldParams && typing_ >= 0) endTyping(false);
        break;
    case kBtnIntegrator:
        pushUndo(L"integrator", false);
        sim_.setIntegrator(static_cast<dp::Integrator>((static_cast<int>(sim_.integrator()) + 1) % 3));
        runChanged();
        break;
    default:
        if (button >= kBtnPreset0 && button < kBtnPreset0 + kPresetCount) loadPreset(button - kBtnPreset0);
        break;
    }
}

void App::beginDrag(int ball) {
    pushUndo(L"moving the pendulum", true);
    dragBall_    = ball;
    accumulator_ = 0.0;
    dragSamples_.clear();
    clearHistory();
}

// Moves the dragged arm to where the mouse ray meets the plane it swings in. (Seen edge on, the
// plane is met at the point of the ray nearest the arm's bearing instead.)
void App::dragTo(float x, float y) {
    const float s = dpi_ / 96.0f;
    v3d::V3     o, d;
    camera_.ray((x - canvas_.left) * s, (y - canvas_.top) * s, o, d);
    dp::State            st    = sim_.state();
    const dp::Kinematics km    = dp::kinematics(sim_.model(), st);
    const float          plane = dragBall_ == 1 ? rig_.y1 : rig_.y2;
    const v3d::V3        c     = dragBall_ == 1 ? v3d::V3{0.0f, plane, rig_.H}
                                                : v3d::V3{static_cast<float>(km.joint.x), plane,
                                                          rig_.H + static_cast<float>(km.joint.y)};
    const float   t   = std::fabs(d.y) > 0.08f ? (plane - o.y) / d.y : -1.0f;
    const v3d::V3 hit = t > 0.0f ? o + d * t : o + d * v3d::dot(c - o, d);
    const double  wx = hit.x, wy = hit.z - rig_.H;  // physics coordinates: the pivot at the origin, y up
    double angle;
    if (dragBall_ == 1) {  // rotate arm 1 about the pivot; arm 2 keeps its direction
        angle  = std::atan2(wx, -wy);
        angle  = st.th1 + std::remainder(angle - st.th1, dp::kTwoPi);  // continuous with the old angle
        st.th1 = angle;
    } else {               // rotate arm 2 about the joint
        angle  = std::atan2(wx - km.joint.x, -(wy - km.joint.y));
        angle  = st.th2 + std::remainder(angle - st.th2, dp::kTwoPi);
        st.th2 = angle;
    }
    st.w1 = st.w2 = 0.0;
    sim_.setState(st);
    const double now = nowSeconds();
    dragSamples_.push_back({now, angle});
    while (dragSamples_.size() > 2 && now - dragSamples_.front().t > 0.25) dragSamples_.erase(dragSamples_.begin());
}

void App::endDrag() {
    dp::State s = sim_.state();
    const double now = nowSeconds();
    dragSamples_.push_back({now, dragBall_ == 1 ? s.th1 : s.th2});
    // Throw: least-squares angular velocity over the last 80 ms of mouse motion.
    double st = 0.0, sa = 0.0;
    int    n  = 0;
    for (const DragSample& d : dragSamples_) {
        if (now - d.t > 0.08) continue;
        st += d.t;
        sa += d.angle;
        ++n;
    }
    double omega = 0.0;
    if (n >= 2) {
        const double mt = st / n, ma = sa / n;
        double num = 0.0, den = 0.0;
        for (const DragSample& d : dragSamples_) {
            if (now - d.t > 0.08) continue;
            num += (d.t - mt) * (d.angle - ma);
            den += (d.t - mt) * (d.t - mt);
        }
        if (den > 1e-9) omega = std::clamp(num / den, -40.0, 40.0);
    }
    if (dragBall_ == 1) s.w1 = omega;
    else s.w2 = omega;
    dragBall_ = 0;
    dragSamples_.clear();
    initial_ = s;  // R now replays this throw
    restart(s);
}

LPCWSTR App::cursorShape() const {
    if (nav_ != Nav::None && (gizmoPress_ < 0 || gizmoMoved_ || gizmoPress_ == 7 || gizmoPress_ == 8)) return IDC_SIZEALL;
    if (scrubbing_ || hoverChart_) return IDC_SIZEWE;
    if (dragBall_ || hoverBall_ || activeSlider_ >= 0 || hoverButton_ >= 0 || hoverGizmo_ >= 0 || gizmoPress_ >= 0)
        return IDC_HAND;
    if (mouseInside_ && overPanel(mouseX_) && !focus_) {
        const D2D1_POINT_2F q = toPanel(mouseX_, mouseY_);
        if (hitValue(q) >= 0) return IDC_IBEAM;
        if (hitSlider(q, true) >= 0) return IDC_HAND;
    }
    return IDC_ARROW;
}

}  // namespace

// =============================================================================================
#ifndef DP_NO_WINMAIN  // (app_tests.cpp includes this file and has its own main)
int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int showCmd) {
    std::wstring policy;  // DoublePendulum.exe [policy.ckpt]
    int          argc = 0;
    if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        if (argc >= 2) policy = argv[1];
        LocalFree(argv);
    }
    App app;
    if (!app.init(instance, showCmd, policy)) return 1;
    MSG msg{};
    for (;;) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) return static_cast<int>(msg.wParam);
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        app.frame();
        app.idle();
    }
}
#endif  // DP_NO_WINMAIN
