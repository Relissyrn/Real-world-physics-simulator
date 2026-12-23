// app/share.cpp - saving and sharing set-ups, settings, CSV export and pictures.
#include "app.hpp"

namespace dpapp {

// ---- Saving and sharing --------------------------------------------------------------------------------
// A set-up is a few lines of text: the parameters, the integrator and its time step, and the moment
// shown (the angles and angular velocities), all with every digit, so the run goes on from it exactly
// as it did here. The same lines joined by "; " make one line, to paste in a message. A bench has its
// parts, wires and program as further lines (see hw::toText); it starts afresh, with everything cold.

namespace {
constexpr wchar_t kSetupHeader[] = L"Double Pendulum set-up";

std::wstring setupsFolder() {  // Documents\Double Pendulum
    wchar_t dir[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, dir))) return L"";
    std::wstring d = std::wstring(dir) + L"\\Double Pendulum";
    CreateDirectoryW(d.c_str(), nullptr);
    return d;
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

std::vector<std::string> linesOf(const std::string& s) {
    std::vector<std::string> out;
    for (size_t at = 0; at < s.size();) {
        const size_t end = std::min(s.find('\n', at), s.size());
        if (end > at) out.push_back(s.substr(at, end - at));
        at = end + 1;
    }
    return out;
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
    if (benchOpen_)
        for (const std::string& line : linesOf(hw::toText(bench_))) t += sep + widen(line.c_str());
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
    bool       bench     = false;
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
        else if (key == L"bench") benchSetup_ = value;
        else if (key == L"bench open") bench = on;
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
        if (bench) openBench(true);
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
    // The pendulum's set-up and the hardware bench, whichever is shown.
    t += benchOpen_ ? pendulumSetup_ : pendulumSetupLines();
    const std::wstring bench = benchOpen_ ? setupText(true, setupName(), &initial_) : benchSetup_;
    if (!bench.empty()) item(L"bench", bench);
    flag(L"bench open", benchOpen_);
    return t;
}

// The pendulum's set-up, from its start: a preset as it is by its number; else all of it, on one line.
std::wstring App::pendulumSetupLines() const {
    const wchar_t* const end = L"\r\n";
    if (agentOn_)  // (the agent's pendulum is no set-up: the one before it is kept)
        return settingsSetup_.empty() ? std::wstring() : L"set-up = " + settingsSetup_ + end;
    if (preset_ >= 0 && !isModified() && sim_.integrator() == dp::Integrator::RK4 && std::fabs(sim_.timeStep() - 0.0005) < 1e-12 &&
        std::fabs(timeScale_ - 1.0) < 1e-12)
        return wfmt(L"preset = %d", preset_) + end;
    return L"set-up = " + setupText(true, setupName() + (preset_ >= 0 && isModified() ? L" (changed)" : L""), &initial_) + end + L"time scale = " +
           exactNumber(timeScale_) + end;
}

// Starts the run a set-up describes, on the hardware bench if it has parts, else without. Values beyond the
// sliders' ranges are kept within them; what is left out stays as it is (angles: hanging at rest). False,
// with a notice, if it is no set-up.
bool App::loadSetupText(const std::wstring& text, const std::wstring& name, const std::wstring& note) {
    const std::wstring all = trimmed(text);
    if (lowered(all.substr(0, wcslen(kSetupHeader))) != lowered(kSetupHeader)) {
        showNotice(L"That is not a Double Pendulum set-up", true);
        return false;
    }
    std::string hardware;  // the lines about a bench
    for (size_t from = 0; from < all.size();) {
        const size_t       end  = std::min(all.find_first_of(L";\r\n", from), all.size());
        const std::wstring part = trimmed(all.substr(from, end - from));
        from                    = end + 1;
        const std::wstring key  = lowered(trimmed(part.substr(0, part.find(L'='))));
        if (key != L"part" && key != L"wire" && key != L"program") continue;
        for (wchar_t c : part) hardware += c > 0 && c < 127 ? static_cast<char>(c) : '?';
        hardware += '\n';
    }
    hw::Bench   bench;
    std::string trouble;
    const bool  parts = !hardware.empty() && hw::fromText(hardware, bench, trouble);
    if (!hardware.empty() && !parts) {
        showNotice(L"There is no part in that set-up that this program knows", true);
        return false;
    }
    if (parts != benchOpen_) openBench(parts);
    if (parts != benchOpen_) return false;  // (the mouse holds something)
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
    if (parts) {
        dp::applyRealMaterials(p);
        benchStart(bench, p, st, title.empty() ? (name.empty() ? std::wstring(L"Your bench") : name) : title, note);
        showNotice(!trouble.empty() ? L"Opened \u201C" + setupTitle_ + L"\u201D, but " + widen(trouble.c_str())
                                    : L"Opened \u201C" + setupTitle_ + L"\u201D" +
                                        (kept ? L": some values were kept within the sliders' ranges" : L""),
                   kept || !trouble.empty());
        return true;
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
    out.reserve(n * (benchOpen_ ? 310 : 220) + 600);
    out += "t_s,theta1_rad,theta2_rad,omega1_rad_s,omega2_rad_s,x1_m,y1_m,x2_m,y2_m,speed1_m_s,speed2_m_s,"
           "kinetic_J,potential_J,mechanical_J,lost_J,motor_work_J,torque1_Nm,torque2_Nm";
    if (benchOpen_)  // where the program wants the arms, and how the hardware does
        out += ",target1_rad,target2_rad,current1_A,current2_A,winding1_C,winding2_C,supply_V,supply_A,computer_load";
    out += "\r\n";
    char row[512];
    for (size_t i = 0; i < n; ++i) {
        const LogRow& r = log_[i];
        std::snprintf(row, sizeof(row), "%.4f,%.9g,%.9g,%.9g,%.9g,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g,%.7g,%.7g,%.7g,%.7g,%.7g,%.6g,%.6g",
                      r.t, r.th1, r.th2, r.w1, r.w2, r.x1, r.y1, r.x2, r.y2, r.v1, r.v2, r.kinetic, r.potential,
                      static_cast<double>(r.kinetic) + r.potential, r.lost, r.work, r.u1, r.u2);
        out += row;
        if (benchOpen_) {
            const double target2 = static_cast<double>(r.ref1) + r.ref2;  // (kept: the elbow's, against arm 1)
            std::snprintf(row, sizeof(row), ",%.6g,%.6g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.4g", r.ref1, target2, r.amps1, r.amps2, r.heat1, r.heat2,
                          r.volts, r.amps, r.load);
            out += row;
        }
        out += "\r\n";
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


}  // namespace dpapp
