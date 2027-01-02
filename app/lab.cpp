// app/lab.cpp - the circuit lab: its time, undo, files, the mouse, keys and settings.
#include "lab.hpp"

namespace dpapp {

namespace {

constexpr double kBudget   = 0.010;  // s: the simulation may compute this long for each frame
constexpr size_t kUndoMost = 200, kUndoBytes = 250u << 20;
constexpr double kReview   = 0.5;    // s between two looks at what is wrong

constexpr wchar_t kFileKinds[] = L"Circuits (*.circuit)\0*.circuit\0All files\0*.*\0";
constexpr wchar_t kOpenKinds[] = L"Circuits and programs\0*.circuit;*.ino;*.py;*.hex\0Circuits (*.circuit)\0*.circuit\0Programs (*.ino, *.py, *.hex)\0*.ino;*.py;*.hex\0All files\0*.*\0";

}  // namespace

bool endsWith(const std::wstring& path, const wchar_t* end) {
    const size_t n = std::wcslen(end);
    return path.size() > n && _wcsicmp(path.c_str() + path.size() - n, end) == 0;
}
bool readFile(const std::wstring& path, std::string& bytes) {
    FILE* f = openFile(path, L"rb");
    if (!f) return false;
    char   buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0 && bytes.size() < (64u << 20)) bytes.append(buf, n);  // (more than a circuit can have)
    fclose(f);
    return true;
}

bool writeFile(const std::wstring& path, const std::string& bytes) {
    FILE* f = openFile(path, L"wb");
    if (!f) return false;
    const bool ok = fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    return fclose(f) == 0 && ok;
}

std::wstring labValue(double v, const char* unit, int digits, bool trim) { return fromUtf8(ckt::showValue(v, unit, digits, trim)); }

std::wstring clipboardText(HWND window) {
    std::wstring t;
    if (!OpenClipboard(window)) return t;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (const wchar_t* p = static_cast<const wchar_t*>(GlobalLock(h))) {
            t.assign(p, wcsnlen(p, 1u << 21));
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return t;
}

bool setClipboardText(HWND window, const std::wstring& t) {
    if (!OpenClipboard(window)) return false;
    EmptyClipboard();
    std::wstring lines;  // Windows ends lines with \r\n
    for (wchar_t c : t) lines += c == L'\n' ? std::wstring(L"\r\n") : std::wstring(1, c);
    const size_t bytes = (lines.size() + 1) * sizeof(wchar_t);
    bool         ok    = false;
    if (HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
        std::memcpy(GlobalLock(h), lines.c_str(), bytes);
        GlobalUnlock(h);
        ok = SetClipboardData(CF_UNICODETEXT, h) != nullptr;
        if (!ok) GlobalFree(h);
    }
    CloseClipboard();
    return ok;
}

double Lab::round125(double v, int by) {
    const double e = std::floor(std::log10(v) + 1e-9), m = v / std::pow(10.0, e);
    int          i = m < 1.42 ? 0 : m < 3.17 ? 1 : m < 7.08 ? 2 : 3;
    i += by + 3 * static_cast<int>(e);
    const int q = i >= 0 ? i / 3 : -((2 - i) / 3), r = i - 3 * q;
    return (r == 0 ? 1.0 : r == 1 ? 2.0 : 5.0) * std::pow(10.0, q);
}

// ---- Opening and closing it ----------------------------------------------------------------------------------------------
// Whatever was there before, the pendulum, the bench or the ball drop, waits as it was left.
void App::openLab(bool on) {
    if (on == labOpen_ || dragBall_ || scrubbing_ || activeSlider_ >= 0 || nav_ != Nav::None || grab_.spot.what != Spot::kNothing) return;
    if (typing_ >= 0 && !endTyping(true)) endTyping(false);
    if (on) {
        // What is not shown any more is not under the mouse either.
        hoverSlider_ = hoverButton_ = hoverGizmo_ = hoverDrop_ = hoverPhaseMode_ = tipItem_ = noteSlider_ = pressedButton_ = -1;
        hoverBall_  = 0;
        hoverChart_ = false;
        hoverSpot_  = Spot{};
        if (!lab_) {
            lab_ = std::make_unique<Lab>(*this);
            for (const auto& s : labSettings_) lab_->setting(s.first, s.second);
            labSettings_.clear();
            lab_->bringCircuit();
        }
    } else {
        lab_->leave();
    }
    labOpen_  = on;
    relayout_ = true;
}

bool App::isCircuit(const std::wstring& path) { return path.size() > 8 && _wcsicmp(path.c_str() + path.size() - 8, L".circuit") == 0; }

void App::openCircuit(const std::wstring& path) {
    openLab(true);
    if (labOpen_) lab_->openFile(path);  // (else the mouse holds something)
}

Lab::Lab(App& app) : a_(app) {
    now_ = nowSeconds();
    live_.doors = &door_;
}
void Lab::afresh() {
    browser_.leave(&live_);
    live_       = ckt::Live();
    live_.doors = &door_;
    door_.circuit(run_);
    landAll();
}

void Lab::discard() {
    safeRelease(field_.bitmap);
    for (ID2D1Bitmap1*& b : thumbs_) safeRelease(b);
    for (auto& s : screens_) safeRelease(s.second.bitmap);
    screens_.clear();
    for (Opened& p : opened_) safeRelease(p.is.bitmap);
    safeRelease(cardPicture_.bitmap);
    dropNetworks();
}

// ---- Changes, and back ---------------------------------------------------------------------------------------------------
void Lab::before(const std::wstring& what, const std::string& group) {
    const double now    = nowSeconds();
    const bool   goesOn = !group.empty() && group == group_ && !undo_.empty() && (now - groupT_ < 1.5 || held());
    group_  = group;
    groupT_ = now;
    if (goesOn) return;
    undo_.push_back({sheet_, what, picked_, run_, sheet_.bytes() + 40 * picked_.size()});
    size_t held = 0;
    for (const Before& b : undo_) held += b.bytes;
    while (undo_.size() > kUndoMost || (held > kUndoBytes && undo_.size() > 1)) held -= undo_.front().bytes, undo_.erase(undo_.begin());
    redo_.clear();
}

void Lab::changed() {
    sheet_.tidy();
    values();
}

void Lab::values() {
    for (auto it = picked_.begin(); it != picked_.end();) it = sheet_.part(*it) < 0 && sheet_.wire(*it) < 0 ? picked_.erase(it) : std::next(it);
    ++version_;
    look();
    bringCode();
    live_.update(sheet_);
    changedAt_ = nowSeconds();
    reviewAt_  = std::min(reviewAt_, changedAt_ + 0.15);
    chartAt_   = changedAt_ + 0.2;
    topAge_ = strongestAge_ = 1e9;  // (other values: other scales)
}

void Lab::undoRedo(bool redo) {
    std::vector<Before>&from = redo ? redo_ : undo_, &to = redo ? undo_ : redo_;
    if (from.empty()) return a_.showNotice(redo ? L"There is nothing to do again" : L"There is nothing to undo");
    drop();
    endEdit(false);
    Before b = std::move(from.back());
    from.pop_back();
    to.push_back({sheet_, b.what, picked_, run_, sheet_.bytes() + 40 * picked_.size()});
    const bool other = b.run != run_;
    sheet_  = std::move(b.sheet);
    picked_ = std::move(b.picked);
    run_    = b.run;
    group_.clear();
    if (other) afresh(), watchTime();
    changed();
    if (other) fit();
    a_.showNotice((redo ? L"Done again: " : L"Undone: ") + b.what);
}

void Lab::load(ckt::Sheet s, const std::wstring& what) {
    drop();
    endEdit(false);
    if (!sheet_.parts.empty()) before(what);
    static int count = 1;
    run_   = ++count;  // (never the number of one that undo goes back to)
    sheet_ = std::move(s);
    picked_.clear();
    steady_.clear();  // (its parts may have the same numbers)
    log_.clear();
    file_.clear();
    group_.clear();
    codeFocus_ = false;
    afresh();
    markA_ = markB_ = heldEnd_ = -1.0;
    paused_                    = false;
    for (Range& r : ranges_) r = Range{};
    for (Range& r : xyRanges_) r = Range{};
    for (bool& t : tight_) t = false;
    flows_.clear(), stress_.clear(), shafts_.clear(), trails_.clear(), netShown_.clear();
    top_ = 1e-3, strongest_ = 0.0;
    codeFor_ = consoleFor_ = 0;
    cardSeen_ = CardSeen{}, cardLands_ = 0.0;
    cardOpen_.clear();
    refused_.clear();
    watchTime();
    tab_ = std::clamp(static_cast<int>(sheet_.option("tab", 0.0)), 0, static_cast<int>(kTabs) - 1);
    xy_    = sheet_.option("xy", 0.0) > 0.5;
    apart_ = sheet_.option("apart", 0.0) > 0.5;
    changed();
    fit(true, true);
}

void Lab::newCircuit() {
    load(ckt::Sheet(), L"a new circuit");
    a_.showNotice(L"An empty sheet: drag parts onto it from the left. Ctrl+Z brings the last circuit back");
}

// ---- Time ------------------------------------------------------------------------------------------------------------------
void Lab::restart() {
    bringCode();
    live_.restart();
    landAll();
    for (const ckt::Part& p : sheet_.parts)
        if (ckt::isBoard(p.is) && ckt::lacksCode(p) && !builder_.works(p.id)) build(p, false);
    log_.clear();
    markA_ = markB_ = heldEnd_ = -1.0;
    reviewAt_                  = 0.0;
    consoleFor_                = 0;
}

// Time goes on; how much of it could be calculated. When the scope has just begun to look for the bits of a message that is on
// its way without them, the rest of that message goes by at once, however slowly time goes.
double Lab::goOn(double seconds, double budget) {
    browser_.before(live_, seconds);
    live_.skip(budget);
    return live_.run(seconds, budget);
}

void Lab::step() {
    paused_ = true;
    goOn(speed_ / 60.0, 0.05);
}

void Lab::setSpeed(double v) {
    speed_ = std::clamp(v, 1e-10, 100.0);
    if (std::fabs(speed_ - 1.0) < 0.02) speed_ = 1.0;
    pace_ = 1.0, owed_ = 0.0;
    sheet_.setOption("speed", speed_);
}

void Lab::setWindow(double seconds) {
    live_.window(std::clamp(seconds, 1e-9, 1e4));
    sheet_.setOption("window", live_.window());
    markA_ = markB_ = -1.0;
    chartAt_        = nowSeconds() + 0.2;
}

// Four periods of the slowest source; five seconds where there is none, or where a computer or a motor sets the pace.
void Lab::autoTime() {
    double slow = 0.0;
    bool   calm = false;
    for (const ckt::Part& p : sheet_.parts) {
        if (p.is == ckt::Is::Sine || (p.is == ckt::Is::Generator && p.get("shape") < 3.5)) slow = slow > 0.0 ? std::min(slow, p.get("hertz")) : p.get("hertz");
        if (ckt::isBoard(p.is) || ckt::isControl(p.is) || p.is == ckt::Is::Motor || p.is == ckt::Is::Servo) calm = true;
    }
    if (calm || slow <= 0.0) return setWindow(5.0), setSpeed(1.0);
    setWindow(round125(4.0 / slow));
    setSpeed(slow < 5.0 ? 1.0 : round125(2.0 / slow));
}

void Lab::watchTime() {
    if (sheet_.option("window").empty() || sheet_.option("speed").empty()) return autoTime();
    setWindow(sheet_.option("window", 0.02));
    setSpeed(sheet_.option("speed", 1.0));
}

std::wstring Lab::speedText(double v) const {
    if (v == 1.0) return L"real time";
    if (v > 1.0) return wfmt(L"%.3g" U_TIMES L" faster", v);
    return labValue(v, "s", 3, true) + L" a second";
}

void Lab::follow(double& top, double& age, double most, double dt) const {
    const double hold = std::clamp(live_.window() / std::max(1e-12, speed_ * std::max(0.1, pace_)), 1.0, 6.0);
    age = most >= 0.97 * top ? 0.0 : age + dt;
    if (most > top) top = most;
    else if (age > hold) top += (most - top) * (1.0 - std::exp(-dt / 0.5));
}

void Lab::frame(double dt) {
    now_  = nowSeconds();
    tick_ = now_ >= tickAt_;
    if (tick_) tickAt_ = now_ + 0.2;
    if (!held()) {
        if (a_.mouseInside_) aim(a_.mouseX_, a_.mouseY_);  // (what is under a mouse at rest changes too)
        else hover_ = Id{}, under_ = Under{};
    }
    if (!held()) built();
    if (cardLands_ > 0.0 && (now_ >= cardLands_ || !codeFocus_)) cardLands_ = 0.0, values();
    const bool runs = !paused_ && !gallery_ && live_.error().empty();  // (behind the gallery nobody sees it)
    live_.gate(0.5 * speed_), live_.persistence(0.03 * speed_);  // (meters settle within half a second of yours; so long an eye sees what has gone)
    // A Raspberry Pi's terminal is as large as the console shows it: ls, ps and top lay out what they say for that.
    if (consoleRows_ > 0 && consoleWide_ > 0)
        if (const ckt::Part* const shown = onlyPart())
            if (ckt::Computer* const pc = live_.computer(livePart(shown->id))) pc->window(static_cast<int>(consoleWide_), consoleRows_);
    if (runs) {
        // What a frame could not compute of its time the next ones may make up for, a twentieth of a second at most. So a burst of
        // work costs no time: a message between two computers is one, every bit of it with its edges.
        const double due = std::min(dt, 0.1) * speed_, want = due + owed_, most = 0.05 * speed_;
        if (!live_.engine() || live_.engine()->count() == 0) {
            pace_ = 1.0, owed_ = 0.0;  // (nothing to calculate, nothing to be late with)
        } else if (due > 0.0) {
            const double missing = std::max(0.0, want - goOn(want, kBudget)), lost = std::max(0.0, missing - most);
            owed_ = std::min(missing, most);
            pace_ += (std::max(0.0, due - lost) / due - pace_) * std::min(1.0, dt / 0.4);
        }
    } else {
        owed_ = 0.0;
    }
    if (!runs && tick_ && browser_.on() && browser_.asked()) a_.showNotice(L"A browser asks for a page of the lab. It comes as soon as time goes on: Space");
    for (const ckt::Event& e : live_.events()) event(e);
    live_.measureWires(runs);
    // What the picture shows: smoothed a little while time goes on, as it is at the moment while it stands still.
    const size_t nets = live_.engine() ? static_cast<size_t>(live_.engine()->nets()) + 1 : 0;
    const double soft = runs && netShown_.size() == nets ? 1.0 - std::exp(-dt / 0.07) : 1.0;
    netShown_.resize(nets);
    double most = 1e-3;
    for (size_t n = 0; n < nets; ++n) {
        const double             v = live_.net(static_cast<int>(n));
        const ckt::Live::NetLook q = runs ? live_.seenNet(static_cast<int>(n)) : ckt::Live::NetLook{std::max(v, 0.0), std::max(-v, 0.0), std::fabs(v)};
        Level&                   s = netShown_[n];
        s.above += (q.above - s.above) * soft, s.below += (q.below - s.below) * soft;
        if (!std::isfinite(s.above) || !std::isfinite(s.below)) s = Level{};
        if (std::isfinite(q.peak)) most = std::max(most, q.peak);
    }
    // The strongest colour stands for the highest voltage there is, or was a moment ago.
    if (runs || most > top_) follow(top_, topAge_, most, dt);
    for (size_t i = 0; i < live_.sheet().parts.size(); ++i) {
        const ckt::Part&   p = live_.sheet().parts[i];
        const ckt::Device* d = live_.device(static_cast<int>(i));
        if (!d) continue;
        if (p.is == ckt::Is::Motor && runs) {  // (no quicker than the eye can follow)
            float& a = shafts_[p.id];
            a = std::fmod(a + static_cast<float>(std::clamp(d->seen(ckt::kSpeedRpm) * 2.0 * kPi / 60.0 * speed_, -15.0, 15.0) * dt), 2.0f * static_cast<float>(kPi));
        }
        if (p.is == ckt::Is::Pendulum && runs) {
            std::vector<Point>& way = trails_[p.id];
            Point               ball[2];
            ballsOf(p, d, ball);
            way.push_back(ball[1]);
            if (way.size() > 48) way.erase(way.begin(), way.end() - 48);
        }
        if (!tick_) continue;
        double worst = 0.0;
        for (const ckt::Limit& l : live_.limits(static_cast<int>(i)))
            if (l.allowed > 0.0) worst = std::max(worst, (l.slow ? l.lasting : l.now) / l.allowed);
        stress_[p.id] = static_cast<float>(worst);
    }
    if (tick_ || !runs) balance_ = live_.balance();
    if (now_ >= reviewAt_) {
        findings_ = ckt::review(live_);
        reviewAt_ = now_ + (runs ? kReview : 1e9);
    }
    if (showField_) readField();
    glide(dt);
    compute();
}

bool Lab::awaited() const { return browser_.on() && !paused_ && !gallery_ && live_.error().empty(); }

bool Lab::animating() const {
    if (!paused_ && !gallery_ && live_.error().empty()) return true;
    return edit_ || codeFocus_ || cardLands_ > 0.0 || glides_ || !builder_.idle() || (gallery_ && missing_) || nowSeconds() < chartAt_ + 0.1 || reviewAt_ < now_ + 1.0 || nowSeconds() < changedAt_ + 0.4 ||
           (showField_ && (field_.version != version_ || field_.next < static_cast<int>(field_.stretches.size())));
}

void Lab::event(const ckt::Event& e) {
    log_.push_back(e);
    if (log_.size() > 50) log_.erase(log_.begin());
    a_.showNotice(fromUtf8(e.text), true);
    reviewAt_ = 0.0;
}

// ---- Files -----------------------------------------------------------------------------------------------------------------
bool Lab::openFile(const std::wstring& path) {
    if (const ckt::Part* p = onlyPart(); p && p->is == ckt::Is::SdCard && !App::isCircuit(path)) return putOnCard(p->id, {path});
    if (isFolder(path)) return openFolder(path);
    if (isProgram(path)) return openProgram(path);
    if (const int camera = isPicture(path) ? cameraFor() : 0) return loadPicture(camera, path);
    if (const ckt::Part* p = onlyPart(); p && ckt::isBoard(p->is) && !App::isCircuit(path)) return addFile(p->id, path);
    std::string bytes, error;
    if (!readFile(path, bytes)) {
        a_.showNotice(L"Could not open " + fileNameOf(path), true);
        return false;
    }
    ckt::Sheet s;
    if (!s.load(bytes, error)) {
        a_.showNotice(fileNameOf(path) + L": " + fromUtf8(error), true);
        return false;
    }
    load(std::move(s), L"opening " + fileNameOf(path));
    file_ = path;
    a_.showNotice(L"Opened " + fileNameOf(path));
    return true;
}

void Lab::openDialog() {
    endEdit(true);
    wchar_t            file[MAX_PATH] = {};
    const std::wstring folder         = setupsFolder();
    OPENFILENAMEW      ofn{};
    ofn.lStructSize     = sizeof(ofn);
    ofn.hwndOwner       = a_.hwnd_;
    ofn.lpstrFilter     = kOpenKinds;
    ofn.lpstrFile       = file;
    ofn.nMaxFile        = MAX_PATH;
    ofn.lpstrInitialDir = folder.empty() ? nullptr : folder.c_str();
    ofn.lpstrTitle      = L"Open a circuit, or a program for the computer that is picked";
    ofn.Flags           = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    const bool ok       = GetOpenFileNameW(&ofn) != FALSE;
    a_.lastFrame_       = 0.0;  // (the dialog held the program)
    if (ok) openFile(file);
}

// The circuit as a file of its own, or as a netlist for SPICE.
void Lab::saveDialog(bool spice) {
    endEdit(true);
    wchar_t      file[MAX_PATH] = {};
    std::wstring name = fromUtf8(sheet_.title), safe;
    if (name.empty()) name = L"My circuit";
    if (!file_.empty()) name = fileNameOf(file_).substr(0, fileNameOf(file_).find_last_of(L'.'));
    for (wchar_t c : name) safe += wcschr(L"\\/:*?\"<>|", c) ? L'-' : c;
    safe.copy(file, MAX_PATH - 1);
    const std::wstring folder = setupsFolder();
    OPENFILENAMEW      ofn{};
    ofn.lStructSize     = sizeof(ofn);
    ofn.hwndOwner       = a_.hwnd_;
    ofn.lpstrFilter     = spice ? L"SPICE netlists (*.cir)\0*.cir\0All files\0*.*\0" : kFileKinds;
    ofn.lpstrFile       = file;
    ofn.nMaxFile        = MAX_PATH;
    ofn.lpstrInitialDir = folder.empty() ? nullptr : folder.c_str();
    ofn.lpstrDefExt     = spice ? L"cir" : L"circuit";
    ofn.lpstrTitle      = spice ? L"Export the circuit for SPICE" : L"Save the circuit";
    ofn.Flags           = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    const bool ok       = GetSaveFileNameW(&ofn) != FALSE;
    a_.lastFrame_       = 0.0;
    if (!ok) return;
    if (!spice && sheet_.title.empty()) sheet_.title = toUtf8(fileNameOf(file).substr(0, fileNameOf(file).find_last_of(L'.')));
    const bool written = writeFile(file, spice ? ckt::spiceOf(sheet_) : sheet_.save());
    if (written && !spice) file_ = file;
    a_.showNotice((written ? L"Saved: " : L"Could not save ") + fileNameOf(file), !written);
}

// What the scope holds, as a table: the time and each trace, one row for each of its points.
void Lab::csvDialog() {
    const ckt::Record& r = live_.record;
    std::string        t = "time (s)";
    std::vector<int>   places;
    for (int k = 0; k < ckt::Record::kMost; ++k) {
        const ckt::Channel& c = live_.channels()[static_cast<size_t>(k)];
        if (c.part) places.push_back(k), t += ',' + c.name + " (" + c.unit + ")";
    }
    if (places.empty() || r.count() == 0) return a_.showNotice(L"Nothing is on the scope yet: pick a part and switch its voltage or current on", true);
    t += '\n';
    char number[40];
    for (size_t i = 0; i < r.count(); ++i) {
        std::snprintf(number, sizeof(number), "%.9g", r[i].t1);
        t += number;
        for (int k : places) std::snprintf(number, sizeof(number), ",%.6g", static_cast<double>(r[i].last[k])), t += number;
        t += '\n';
    }
    wchar_t            file[MAX_PATH] = L"scope.csv";
    const std::wstring folder         = setupsFolder();
    OPENFILENAMEW      ofn{};
    ofn.lStructSize     = sizeof(ofn);
    ofn.hwndOwner       = a_.hwnd_;
    ofn.lpstrFilter     = L"Tables (*.csv)\0*.csv\0All files\0*.*\0";
    ofn.lpstrFile       = file;
    ofn.nMaxFile        = MAX_PATH;
    ofn.lpstrInitialDir = folder.empty() ? nullptr : folder.c_str();
    ofn.lpstrDefExt     = L"csv";
    ofn.lpstrTitle      = L"Export what the scope holds";
    ofn.Flags           = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    const bool ok       = GetSaveFileNameW(&ofn) != FALSE;
    a_.lastFrame_       = 0.0;
    if (!ok) return;
    const bool written = writeFile(file, t);
    a_.showNotice(written ? wfmt(L"Saved %u rows: ", static_cast<unsigned>(r.count())) + fileNameOf(file) : L"Could not save " + fileNameOf(file), !written);
}

void Lab::copyPicked(bool cutToo) {
    if (picked_.empty()) return a_.showNotice(L"Pick parts to copy first: click one, or drag a frame around them");
    if (!setClipboardText(a_.hwnd_, fromUtf8(sheet_.save(picked_)))) return a_.showNotice(L"The clipboard is in use by another program", true);
    if (cutToo) erasePicked();
}

void Lab::putText(TextEdit& to) {
    if (!to.put(clipboardText(a_.hwnd_))) a_.showNotice(L"What is in the clipboard is too long for this", true);
}

void Lab::paste() {
    const std::string text = toUtf8(clipboardText(a_.hwnd_));
    ckt::Sheet        piece;
    std::string       error;
    const size_t      at = text.find("circuit lab");
    if (at == std::string::npos || !piece.load(text.substr(at), error)) return a_.showNotice(L"The clipboard holds no circuit: Ctrl+C copies the parts that are picked", true);
    // Under the mouse, or a little beside where it was; and not on top of anything.
    int              dx = 2, dy = 2;
    const ckt::Rect  b = piece.bounds();
    if (inside(area_, a_.mouseX_, a_.mouseY_) && a_.mouseInside_) {
        const ckt::Spot m = spotAt(a_.mouseX_, a_.mouseY_);
        dx = m.x - static_cast<int>(std::lround(0.5 * (b.x0 + b.x1))), dy = m.y - static_cast<int>(std::lround(0.5 * (b.y0 + b.y1)));
    }
    const ckt::Spot to = sheet_.room(piece, {dx, dy});
    before(L"pasting");
    std::set<int> ids;
    if (!sheet_.paste(text.substr(at), to.x, to.y, ids, error)) {
        undo_.pop_back();
        return a_.showNotice(fromUtf8(error), true);
    }
    picked_ = ids;
    changed();
    reveal();
}

// ---- Settings ----------------------------------------------------------------------------------------------------------------
std::wstring Lab::settings() const {
    std::wstring t;
    auto item = [&](const wchar_t* key, const std::wstring& value) { t += std::wstring(L"lab ") + key + L" = " + value + L"\r\n"; };
    item(L"view", wfmt(L"%d %d %d %d %d", showVolts_, showDots_, showNumbers_, showField_, american_));
    item(L"scope", wfmt(L"%.3f %d", static_cast<double>(scopeShare_), scopeOpen_));
    item(L"program", wfmt(L"%.3f %.0f", static_cast<double>(codeShare_), static_cast<double>(consoleH_)));
    item(L"shelf", wfmt(L"%d", shelfGroup_));
    return t;
}

void Lab::setting(const std::wstring& key, const std::wstring& value) {
    std::vector<double> v;
    for (const wchar_t* at = value.c_str(); *at;) {
        wchar_t*     end = nullptr;
        const double x   = std::wcstod(at, &end);
        if (end == at || !std::isfinite(x)) return;
        v.push_back(x);
        at = end;
    }
    auto on = [&](size_t i) { return v[i] > 0.5; };
    if (key == L"lab view" && v.size() == 5) showVolts_ = on(0), showDots_ = on(1), showNumbers_ = on(2), showField_ = on(3), american_ = on(4);
    else if (key == L"lab scope" && v.size() == 2) scopeShare_ = std::clamp(static_cast<float>(v[0]), 0.12f, 0.75f), scopeOpen_ = on(1);
    else if (key == L"lab program" && v.size() == 2) codeShare_ = std::clamp(static_cast<float>(v[0]), 0.2f, 0.6f), consoleH_ = std::clamp(static_cast<float>(v[1]), 80.0f, 900.0f);
    else if (key == L"lab shelf" && v.size() == 1) shelfGroup_ = std::clamp(static_cast<int>(v[0]), 0, static_cast<int>(ckt::kGroups) - 1);
}

// The circuit as it is now, in a file beside the settings.
void Lab::keepCircuit() const {
    const std::wstring folder = settingsFolder(true);
    if (!folder.empty() && !sheet_.parts.empty()) writeFile(folder + L"\\last.circuit", sheet_.save());
}

void Lab::leave() {
    keepCircuit();
    browser_.leave(&live_);
    gallery_ = menu_.open = false;
}

void Lab::bringCircuit() {
    std::string        bytes, error;
    ckt::Sheet         s;
    const std::wstring folder = settingsFolder(false), last = folder + L"\\last.circuit";
    if (!folder.empty() && readFile(last, bytes) && s.load(bytes, error) && !s.parts.empty()) return load(std::move(s), L"");
    load(ckt::exampleNamed("pi")->make(), L"");
    if (error.empty()) return;
    // One that cannot be read (it may be from a later version) must not be written over on the way out.
    if (MoveFileExW(last.c_str(), (folder + L"\\unreadable.circuit").c_str(), MOVEFILE_REPLACE_EXISTING))
        a_.showNotice(L"The last circuit could not be opened (" + fromUtf8(error) + L"). It is kept: %APPDATA%\\Double Pendulum\\unreadable.circuit", true);
}

// ---- The mouse -----------------------------------------------------------------------------------------------------------------
void Lab::aim(float x, float y) {
    const Hot*  h  = hotAt(x, y);
    const Id    id = h ? h->id : Id{};
    const Under u  = h || !inside(area_, x, y) ? Under{} : under(x, y);
    if (id != hover_ || u.what != under_.what || u.id != under_.id || u.pin != under_.pin) {
        hoverT_ = nowSeconds();
        if (a_.hwnd_) SetTimer(a_.hwnd_, 2, 650, nullptr);  // (a tooltip is due then, also while nothing moves)
    }
    if (id != hover_) used_ = Id{};
    hover_ = id, under_ = u;
}

void Lab::mouseDown(float x, float y, int button, bool twice) {
    if (held()) return;
    aim(x, y);
    const Hot* h = hotAt(x, y);
    if (edit_ && edit_->id != Id{wSearch, 0, 0} && !(h && h->id == Id{wEdit, 0, 0})) {  // a click beside a line takes what was written
        if (!endEdit(true)) endEdit(false);
    } else if (edit_ && !inside(shelf_, x, y)) {
        endEdit(false);
    }
    if (codeFocus_ && !(h && (h->id.what == wCode || h->id.what == wConsole))) codeFocus_ = false;
    if (openedFocus_ && !(h && h->id.what == wOpened)) openedFocus_ = 0;
    moved_ = false, holdButton_ = button, pressX_ = x, pressY_ = y;
    auto hold = [this](Hold what) {
        hold_ = what;
        if (a_.hwnd_) SetCapture(a_.hwnd_);
    };
    if (button != 1) {  // moves the sheet; the right one, released where it was pressed, opens a menu
        if (menu_.open) return void(menu_.open = false);
        if (h && h->id == Id{wScope, 10, 0}) {
            double t0 = 0.0, t1 = 0.0;
            scopeTimes(t0, t1);
            heldFrom_ = t1;
            return hold(Hold::Back);
        }
        if (h && h->id.what == wOpened && h->drop) {
            gripHot_ = *h, grip_ = h->id;
            hold(Hold::Widget);
            const auto act = gripHot_.drag;
            return pressTwice_ = false, act(x, y, true);
        }
        if (h || !inside(area_, x, y)) return;
        if (button == 3 && drop()) return;
        panX0_ = panX_, panY0_ = panY_;
        return hold(Hold::Pan);
    }
    if (h) {
        if (twice && h->twice) {
            const std::function<void()> act = h->twice;  // (a copy: what it does may draw the window anew, or open a dialog)
            return act();
        }
        gripHot_ = *h, grip_ = h->id, pressTwice_ = twice;
        hold(Hold::Widget);
        if (gripHot_.drag) {
            const auto act = gripHot_.drag;
            act(x, y, true);
        }
        return;
    }
    if (!inside(area_, x, y)) return;
    sheetDown(x, y, twice);
    if (held() && a_.hwnd_) SetCapture(a_.hwnd_);
}

void Lab::mouseMove(float x, float y) {
    if (held() && std::hypot(x - pressX_, y - pressY_) >= 4.0f && (hold_ == Hold::Pan || hold_ == Hold::Back)) moved_ = true;
    switch (hold_) {
    case Hold::Widget:
        if (gripHot_.drag) {
            const auto act = gripHot_.drag;
            act(x, y, false);
        }
        break;
    case Hold::Pan:
        if (moved_) panX_ = panX0_ + x - pressX_, panY_ = panY0_ + y - pressY_, fitted_ = glides_ = false;
        break;
    case Hold::Back: {  // the scope's picture goes with the mouse, back in time and forth
        if (!moved_) break;
        const double to = heldFrom_ - static_cast<double>((x - pressX_) / std::max(1.0f, 0.6f * (scope_.right - scope_.left))) * live_.window();
        heldEnd_        = to >= live_.time() ? -1.0 : std::max(to, live_.record.from() + live_.window());
        break;
    }
    case Hold::Wire: leadWire(x, y); break;
    case Hold::None:
        aim(x, y);
        if (hover_.what == wOpened && hover_.b == 0) touch(hover_.a, 0, x, y);
        if (pulled_.on) leadWire(x, y);
        if (carried_.on) moveCarried(x, y);
        return;
    default: sheetMove(x, y); break;
    }
    if (a_.hwnd_) SetCursor(LoadCursorW(nullptr, cursor()));  // (while the mouse is held, Windows does not ask for it)
}

void Lab::mouseUp(float x, float y, int button) {
    if (!held() || button != holdButton_) return;
    const Hold hold = hold_;
    if (hold == Hold::Widget) {
        const Hot h = std::move(gripHot_);
        gripHot_ = Hot{}, hold_ = Hold::None, grip_ = Id{}, used_ = h.id;
        if (a_.hwnd_) ReleaseCapture();
        const Hot* now  = hotAt(x, y);
        const bool same = now && now->id == h.id;
        if (carried_.on && carried_.dragged) {  // a part from the shelf: put down here, or, after a click, with the next one
            if (inside(area_, x, y) && !now) place(x, y);
            else if (same) carried_.dragged = false;
            else carried_.on = false;
        } else if (h.drop) {
            h.drop(x, y);
        } else if (same && h.click) {
            h.click();
        }
    } else if (hold == Hold::Pan || hold == Hold::Back) {
        hold_ = Hold::None;
        if (a_.hwnd_) ReleaseCapture();
        if (!moved_ && button == 3 && hold == Hold::Pan) partMenu(x, y);
    } else {
        sheetUp(x, y);
        if (a_.hwnd_) ReleaseCapture();
    }
    aim(x, y);
}

void Lab::mouseLost() {
    if (!held()) return;
    if (hold_ == Hold::Press || hold_ == Hold::Grab || hold_ == Hold::Draw) {
        sheetUp(a_.mouseX_, a_.mouseY_);
    } else if (hold_ == Hold::Widget) {
        if (carried_.dragged) carried_.on = false;
        const Hot h = std::move(gripHot_);
        gripHot_ = Hot{}, grip_ = Id{}, hold_ = Hold::None;
        if (h.drop) h.drop(a_.mouseX_, a_.mouseY_);
    } else {
        drop();
    }
    hold_ = Hold::None;
}

// A touchpad sends small parts of a notch, many a second: what moves in steps waits until they make a whole one.
double Lab::wholeNotches(Id over, double notches) {
    const double now = nowSeconds();
    if (over != wheelOver_ || notches * wheelRest_ < 0.0 || now - wheelAt_ > 0.6) wheelRest_ = 0.0;
    wheelOver_ = over, wheelAt_ = now;
    const double whole = std::trunc(wheelRest_ + notches + std::copysign(1e-6, notches));
    wheelRest_ += notches - whole;
    return whole;
}

// Over a slider or an instrument the wheel changes that; elsewhere on a panel it scrolls; on the sheet it zooms, and with
// Shift it turns the value of the part there.
void Lab::mouseWheel(float x, float y, double notches, WPARAM keys) {
    if (hold_ != Hold::None && hold_ != Hold::Pan) return;
    const bool  fine = (keys & (MK_SHIFT | MK_CONTROL)) != 0;
    const float by   = static_cast<float>(notches);
    aim(x, y);
    if (menu_.open) {
        menu_.scroll -= 60.0f * by;
        return;
    }
    if (gallery_) {
        galleryScroll_ -= 90.0f * by;
        return;
    }
    const Hot* h = hotAt(x, y);
    if (h && (h->id.what == wRow || h->id.what == wValue) && sideMost_ <= 0.0f)  // (a panel that needs no scrolling: the whole row will do)
        for (const Hot& k : hots_)
            if (k.id == Id{wDial, h->id.a, h->id.b}) h = &k;
    if (h && h->wheel) {
        const auto   act = h->wheel;
        const double n   = h->steps ? wholeNotches(h->id, notches) : notches;
        if (n != 0.0) act(n, fine);
        return;
    }
    if (!a_.focus_ && inside(side_, x, y)) {
        sideScroll_ = std::clamp(sideScroll_ - 60.0f * by, 0.0f, sideMost_);
    } else if (!a_.focus_ && inside(shelf_, x, y)) {
        shelfScroll_ = std::clamp(shelfScroll_ - 60.0f * by, 0.0f, shelfMost_);
    } else if (inside(area_, x, y)) {
        const int    part = fine && under_.what == Under::Part ? sheet_.part(under_.id) : -1;
        const double n = part >= 0 ? wholeNotches({wUnder, under_.id, 0}, notches) : 0.0;
        if (part < 0) zoom(x, y, std::pow(1.15f, by));
        else if (n != 0.0) turnValue(part, n, (keys & MK_CONTROL) != 0);
    }
}

LPCWSTR Lab::cursor() const {
    switch (hold_) {
    case Hold::Pan: return moved_ ? IDC_SIZEALL : IDC_ARROW;
    case Hold::Back: return IDC_SIZEWE;
    case Hold::Move: return moved_ ? IDC_SIZEALL : IDC_HAND;
    case Hold::Stretch: return IDC_SIZEALL;
    case Hold::Wire: return IDC_CROSS;
    case Hold::Choose:
    case Hold::Draw: return IDC_CROSS;
    case Hold::Press:
    case Hold::Grab: return IDC_HAND;
    case Hold::Widget: return carried_.on ? IDC_SIZEALL : gripHot_.cursor;
    default: break;
    }
    if (const Hot* h = hotAt(a_.mouseX_, a_.mouseY_)) return h->cursor;
    if (!inside(area_, a_.mouseX_, a_.mouseY_)) return IDC_ARROW;
    if (carried_.on) return IDC_SIZEALL;
    if (pulled_.on || under_.what == Under::Pin || under_.what == Under::Joint || paperUnder(a_.mouseX_, a_.mouseY_)) return IDC_CROSS;
    return under_.what == Under::Nothing ? IDC_ARROW : IDC_HAND;
}

// ---- Keys ----------------------------------------------------------------------------------------------------------------------
bool Lab::key(WPARAM k, LPARAM lp) {
    // (Ctrl with Alt is AltGr, which types characters such as { and [ on many keyboards)
    const bool shift = GetKeyState(VK_SHIFT) < 0, ctrl = GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_MENU) >= 0, again = (lp & (1 << 30)) != 0;
    swallow_ = false;
    if (edit_) {  // a line is being written: the keys are for it
        TextEdit& t = edit_->text;
        edit_->bad = false, edit_->since = now_;
        if (k == VK_RETURN) {
            if (edit_->id == Id{wConsole, 0, 0}) sendLine();
            else if (!endEdit(true) && edit_) edit_->bad = true;
        } else if (k == VK_ESCAPE) {
            endEdit(false);
        } else if (k == VK_TAB) {
            const Id from = edit_->id;
            if (!endEdit(true)) endEdit(false);
            if (from.what == wValue) nextValue(from, shift);
        } else if (edit_->id == Id{wConsole, 0, 0} && consoleKey(k, ctrl)) {  // (a terminal's own keys)
        } else if (ctrl && k == 'A') t.all();
        else if (ctrl && k == 'Z') t.undo();
        else if (ctrl && k == 'Y') t.redo();
        else if (ctrl && k == 'V') putText(t);
        else if (ctrl && (k == 'C' || k == 'X')) {
            if (t.chosen() && setClipboardText(a_.hwnd_, t.selection()) && k == 'X') t.put(L"");
        } else t.key(static_cast<unsigned>(k), shift, ctrl, 1);
        return true;
    }
    if (codeFocus_ && codeKey(k, shift, ctrl)) return true;
    if (openedFocus_ && !ctrl && !menu_.open && !gallery_ && openedKey(k)) return true;
    if (k == VK_ESCAPE) {
        if (menu_.open) menu_.open = false;
        else if (gallery_) gallery_ = false;
        else if (drop()) return true;
        else if (!picked_.empty()) picked_.clear();
        else if (a_.fullscreen_) a_.setFullscreen(false);
        else a_.openLab(false);
        return true;
    }
    if (ctrl) {
        if (again && k != 'Z' && k != 'Y') return false;
        switch (k) {
        case 'Z': undoRedo(shift); return true;
        case 'Y': undoRedo(true); return true;
        case 'S': saveDialog(false); return true;
        case 'O': openDialog(); return true;
        case 'N': newCircuit(); return true;
        case 'E': csvDialog(); return true;
        case 'C':
        case 'X': copyPicked(k == 'X'); return true;
        case 'V': paste(); return true;
        case 'D': twin(); return true;
        case 'A':
            for (const ckt::Part& p : sheet_.parts) picked_.insert(p.id);
            for (const ckt::Wire& w : sheet_.wires) picked_.insert(w.id);
            return true;
        default: return false;
        }
    }
    switch (k) {
    case VK_SPACE:
        if (!again) pause(!paused_);
        return true;
    case 'R':
        if (carried_.on || !picked_.empty()) turnPicked(shift ? 3 : 1);
        else if (!again) restart();
        return true;
    case 'X': mirrorPicked(); return true;
    case 'W':
        if (!again && !pulled_.on && !held() && inside(area_, a_.mouseX_, a_.mouseY_)) {
            beginWire(under_.what == Under::Nothing || under_.what == Under::Part ? spotAt(a_.mouseX_, a_.mouseY_) : under_.at);
            pulled_.clicking = true;
        }
        return true;
    case 'A':
    case VK_OEM_2:  // the shelf's search
    case VK_DIVIDE:
        if (!again) openSearch(), swallow_ = true;
        return true;
    case 'F':
    case VK_HOME: fit(shift || picked_.empty()); return true;
    case 'C': showVolts_ = !showVolts_; return true;
    case 'D': showDots_ = !showDots_; return true;
    case 'V': showNumbers_ = !showNumbers_; return true;
    case 'M': showField_ = !showField_; return true;
    case 'U': american_ = !american_; return true;
    case 'G':
        if (!again) gallery_ = !gallery_;
        return true;
    case 'S':
        step();
        return true;
    case VK_LEFT:
    case VK_RIGHT:
    case VK_UP:
    case VK_DOWN:
        if (!picked_.empty()) nudge(k == VK_LEFT ? -1 : k == VK_RIGHT ? 1 : 0, k == VK_UP ? -1 : k == VK_DOWN ? 1 : 0);
        else if (k == VK_RIGHT) step();
        return true;
    case VK_DELETE:
    case VK_BACK: erasePicked(); return true;
    case VK_OEM_PLUS:
    case VK_ADD: setSpeed(speed_ * 1.25); return true;
    case VK_OEM_MINUS:
    case VK_SUBTRACT: setSpeed(speed_ / 1.25); return true;
    case VK_OEM_4: setWindow(round125(live_.window(), -1)); return true;  // [ and ]
    case VK_OEM_6: setWindow(round125(live_.window(), 1)); return true;
    case 'E':
        if (!again) a_.openLab(false);
        return true;
    default: break;
    }
    if (k >= '1' && k < static_cast<WPARAM>('1' + kTabs)) {
        tab_       = static_cast<int>(k - '1');
        scopeOpen_ = true;
        chartAt_   = now_;
        return true;
    }
    return false;
}

// Tab in a value: takes it, and goes on to the next one on the panel.
void Lab::nextValue(Id from, bool backwards) {
    std::vector<Id> rows;
    for (const Hot& h : hots_)
        if (h.id.what == wRow) rows.push_back(h.id);
    for (size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].a != from.a || rows[i].b != from.b) continue;
        const Id next = rows[(i + (backwards ? rows.size() - 1 : 1)) % rows.size()];
        for (const Hot& h : hots_)
            if (h.id == Id{wValue, next.a, next.b} && h.click) {
                const std::function<void()> act = h.click;
                return act();
            }
    }
}

void Lab::typed(wchar_t c) {
    if (swallow_) {
        swallow_ = false;
        return;
    }
    if (c == L'\t' && GetKeyState(VK_SHIFT) < 0) return;
    if (edit_) {
        if (c >= 32 && c != 127) edit_->text.type(c), edit_->bad = false, edit_->since = now_;
        return;
    }
    if (ckt::Windows* w = openedWindows(); w && c != 27) return w->press(c);  // (Esc has gone there as a key)
    if (!codeFocus_ || c == 127 || (c < 32 && ((c != L'\r' && c != L'\t') || GetKeyState(VK_CONTROL) < 0))) return;
    code_.type(c);
    codeChanged();
}

}  // namespace dpapp
