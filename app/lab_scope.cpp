// app/lab_scope.cpp - the circuit lab's instruments: an oscilloscope, the spectrum of what it shows, the frequency response,
// a sweep of one value, and noise. Voltages, currents and powers each have a pane of their own: never two scales in one.
#include "lab.hpp"

namespace dpapp {

namespace {

const wchar_t* const kTabNames[5] = {L"Scope", L"Spectrum", L"Frequency response", L"Sweep", L"Noise"};
const wchar_t* const kTabTips[5]  = {
    L"The course of voltages, currents and powers in time.",
    L"Which frequencies are in what the scope shows, by the Fourier transform.",
    L"How much of a source\u2019s signal arrives, and how late, at every frequency.",
    L"What the traces come to rest at while one value is turned from end to end: the characteristic of a diode, a thermometer.",
    L"The noise of warm resistors and of the grains of currents, and which parts it comes from.",
};

// In the order of the scope's places. Each is told from its neighbours with any kind of colour vision; as four of the light
// ones are pale, a trace always has its name beside it.
constexpr uint32_t kTracesDark[8]  = {0x338CED, 0xE76624, 0x00A888, 0xD28E05, 0xE24D8B, 0x0AAC23, 0x9887EF, 0xEB6263};
constexpr uint32_t kTracesLight[8] = {0x257DE0, 0xF47230, 0x00B894, 0xF2A600, 0xEE7FAC, 0x008A17, 0x6A4CE2, 0xEC4647};

constexpr float kLeft = 58.0f, kFoot = 19.0f, kGap = 9.0f;  // room for the numbers at the axes, and between panes
constexpr int   kAnalysisPoints = 240;

const char* const kUnits[3] = {"V", "A", "W"};
const int         kWhats[3] = {ckt::kTraceVolts, ckt::kTraceAmps, ckt::kTraceWatts};

int paneOf(const char* unit) { return *unit == 'V' ? 0 : *unit == 'A' ? 1 : 2; }

// The least that a pane shows from edge to edge: less than this is nothing, and not to be blown up.
constexpr double kLeast[3] = {2e-5, 2e-7, 2e-7};

// The next of 1, 2 and 5 times a power of ten that is not smaller.
double roundUp(double v) {
    if (!(v > 0.0) || !std::isfinite(v)) return 1.0;
    const double p = std::pow(10.0, std::floor(std::log10(v) + 1e-9)), m = v / p;
    return (m < 1.0001 ? 1.0 : m < 2.0001 ? 2.0 : m < 5.0001 ? 5.0 : 10.0) * p;
}

}  // namespace

Lab::Colour Lab::traceColour(int place) const { return hex((theme::light ? kTracesLight : kTracesDark)[place & 7]); }

// ---- Axes -------------------------------------------------------------------------------------------------------------------
float Lab::Axis::at(double v) const {
    const double u = log ? std::log(std::max(v, 1e-300) / lo) / std::log(hi / lo) : (v - lo) / (hi - lo);
    return a + (b - a) * static_cast<float>(std::clamp(u, -20.0, 20.0));
}
double Lab::Axis::of(float p) const {
    const double u = static_cast<double>((p - a) / (b - a));
    return log ? lo * std::pow(hi / lo, u) : lo + (hi - lo) * u;
}

// Round numbers along an axis, about 'most' of them.
std::vector<double> Lab::marks(const Axis& x, int most) const {
    std::vector<double> out;
    if (!(x.hi > x.lo) || most < 1) return out;
    if (!x.log) {
        double step = roundUp((x.hi - x.lo) / most);
        if (x.angle)
            for (double v : {15.0, 30.0, 45.0, 90.0, 180.0, 360.0, 720.0, 1440.0})
                if (step = v; (x.hi - x.lo) / v <= most + 0.5) break;
        auto many = [&] { return std::floor(x.hi / step + 1e-6) - std::ceil(x.lo / step - 1e-6) + 1.0; };
        for (int i = 0; i < 4 && many() < 2.0; ++i) step = x.angle ? 0.5 * step : roundUp(0.4 * step);  // (one number alone says nothing of the scale)
        for (double v = std::ceil(x.lo / step - 1e-6) * step; v <= x.hi + 1e-6 * step && out.size() < 60; v += step) out.push_back(std::fabs(v) < 1e-6 * step ? 0.0 : v);
        return out;
    }
    const double decades = std::log10(x.hi / x.lo);
    const int    each    = std::max(1, static_cast<int>(std::ceil(decades / most)));
    for (int e = static_cast<int>(std::floor(std::log10(x.lo) + 1e-9)); e <= static_cast<int>(std::ceil(std::log10(x.hi))); ++e)
        for (double m : {1.0, 2.0, 5.0}) {
            if (m > 1.0 && decades > 0.45 * most) continue;
            const double v = m * std::pow(10.0, e);
            if (v >= x.lo * 0.9999 && v <= x.hi * 1.0001 && (m > 1.0 || e % each == 0)) out.push_back(v);
        }
    return out;
}

void Lab::axisX(const Box& r, const Axis& x, const char* unit, bool numbers) {
    for (double v : marks(x, std::max(2, static_cast<int>((r.right - r.left) / 92.0f)))) {
        const float p = x.at(v);
        stroke(p, r.top, p, r.bottom, hex(theme::kInk, 0.075f));
        if (numbers) write(labValue(v, unit, 3, true), {p - 50.0f, r.bottom + 2.0f, p + 50.0f, r.bottom + kFoot}, kFontSmallCenter, hex(theme::kFaint));
    }
}

void Lab::axisY(const Box& r, const Axis& y, const char* unit) {
    float last = 1e9f;
    for (double v : marks(y, std::clamp(static_cast<int>((r.bottom - r.top) / 30.0f), 2, 6))) {
        const float p = y.at(v);
        stroke(r.left, p, r.right, p, hex(theme::kInk, v == 0.0 && !y.log ? 0.2f : 0.075f));
        if (std::fabs(p - last) < 13.0f) continue;  // (in a low pane they would lie on each other)
        last = p;
        write(labValue(v, unit, 3, true), {r.left - kLeft, p - 8.0f, r.left - 7.0f, p + 8.0f}, kFontSmallRight, hex(theme::kFaint));
    }
}

// The range of a pane: round numbers around what there is to show. It grows at once and shrinks only after a while. A
// thousandth of the largest value in the panes 'beside' it is nothing: a clock that rests at 20 uV instead of 0 V is flat.
void Lab::readRange(Range& r, double lo, double hi, bool zero, const char* unit, double beside) {
    if (!(hi >= lo) || !std::isfinite(lo) || !std::isfinite(hi)) return;
    if (zero) lo = std::min(lo, 0.0), hi = std::max(hi, 0.0);
    const double least = std::max({kLeast[paneOf(unit)], 2e-6 * std::max(std::fabs(lo), std::fabs(hi)), 1e-3 * beside});
    if (hi - lo < least) {
        const double middle = 0.5 * (lo + hi);
        lo = middle - 0.5 * least, hi = middle + 0.5 * least;
        if (zero) lo = std::min(lo, 0.0), hi = std::max(hi, 0.0);
    }
    const double step = roundUp((hi - lo) / 4.0);
    lo = std::floor(lo / step + 0.02) * step, hi = std::ceil(hi / step - 0.02) * step;
    const double slack = 1e-6 * (hi - lo);
    const bool   grows = lo < r.lo - slack || hi > r.hi + slack, calm = hi - lo < 0.62 * (r.hi - r.lo);
    if (!r.set || grows || (calm && now_ - r.calm > 1.2)) r.lo = lo, r.hi = hi, r.calm = now_, r.set = true;
    else if (!calm) r.calm = now_;
}

// A trickle through the insulation, or a few microvolts beside five volts, is nothing: so it reads 0, instead of a number
// that changes all the time.
double Lab::noughted(double v, const char* unit, double scale) {
    const double least = *unit == 'V' ? 1e-6 : 1e-9;
    return std::fabs(v) < std::max(least, 4e-4 * scale) && (*unit == 'V' || *unit == 'A' || *unit == 'W') ? 0.0 : v;
}

// ---- The strip under the sheet --------------------------------------------------------------------------------------------------
void Lab::drawInstruments() {
    fill(scope_, hex(theme::kPanel));
    hot(scope_, {wScope, 0, 0}, nullptr).cursor = IDC_ARROW;
    stroke(scope_.left, scope_.top + 0.5f, scope_.right, scope_.top + 0.5f, hex(theme::kLine));
    const float top = scope_.top, right0 = scope_.right - 10.0f;
    const bool  narrow = scope_.right - scope_.left < 940.0f;
    if (scopeOpen_) {
        const Id split{wSplit, 0, 0};
        Hot&     h = hot({scope_.left, top - 3.0f, scope_.right, top + 4.0f}, split, nullptr);
        h.cursor   = IDC_SIZENS;
        h.drag     = [this](float, float y, bool) { scopeShare_ = std::clamp((a_.clientH_ - y) / a_.clientH_, 0.12f, 0.75f), laidW_ = 0.0f; };
        if (over(split) || down(split)) fill({scope_.left, top - 0.5f, scope_.right, top + 1.5f}, hex(theme::kAccent));
    }
    float x = scope_.left + 8.0f;
    for (int i = 0; i < kTabs; ++i) {
        const std::wstring name = narrow && i == tBode ? L"Response" : kTabNames[i];
        const float        w    = widthOf(name, kFontButton) + 20.0f;
        const Id           id{wTabs, i, 0};
        const bool         on = scopeOpen_ && i == tab_;
        Hot&               h  = hot(boxOf(x, top + 4.0f, w, 28.0f), id, [this, i] { tab_ = i, scopeOpen_ = true, chartAt_ = now_; });
        h.tip = kTabTips[i], h.keys = std::wstring(1, static_cast<wchar_t>(L'1' + i));
        write(name, boxOf(x, top + 5.0f, w, 24.0f), kFontButton, hex(on || over(id) ? theme::kText : theme::kMuted));
        if (on) fill({x + 5.0f, top + 30.0f, x + w - 5.0f, top + 32.0f}, hex(theme::kAccent));
        x += w;
    }
    iconButton(boxOf(right0 - 24.0f, top + 5.0f, 24.0f, 24.0f), {wScope, 1, 0}, scopeOpen_ ? Icon::Down : Icon::Up, [this] { scopeOpen_ = !scopeOpen_, chartAt_ = now_; }, scopeOpen_ ? L"Folds the instruments away." : L"Shows the instruments.", L"", true);
    if (!scopeOpen_) return;
    float right = right0 - 32.0f;
    drawTabTools(right, x + 8.0f);
    const Box r{scope_.left + 10.0f, top + 40.0f, right0, scope_.bottom - 8.0f};
    if (r.bottom - r.top < 40.0f) return;
    if (tab_ == tScope) {
        if (xy_) drawXY(r);
        else drawScope(r);
    } else {
        drawChart(r);
    }
}

// How wide the list beside a plot is: in a narrow window only names and what they are now.
float Lab::listWidth(float W, float share, float most) { return W < 500.0f ? std::clamp(0.36f * W, 132.0f, 170.0f) : std::clamp(share * W, 216.0f, most); }

// What can be set on the instrument that is shown, from the right.
void Lab::drawTabTools(float right, float left) {
    const float y = scope_.top + 6.0f;
    auto        words2 = [&](const std::wstring& s) {
        const float w = widthOf(s, kFontSmall);
        if (right - w < left) return;
        write(s, {right - w, y, right + 10.0f, y + 22.0f}, kFontSmall, hex(theme::kFaint));
        right -= w + 6.0f;
    };
    auto put = [&](int id, const std::wstring& label, bool on, std::function<void()> act, const wchar_t* tip, const wchar_t* keys = L"") {
        const float w = widthOf(label, kFontSmall) + 16.0f;
        if (right - w < left) return;
        chip(right - w, y, {wScope, id, 0}, label, on, std::move(act), tip, keys);
        right -= w + 5.0f;
    };
    auto number = [&](int id, const std::wstring& shown, float w, std::function<bool(double)> set, const wchar_t* tip) {
        if (right - w < left) return;
        const Box r = {right - w, y, right, y + 22.0f};
        line(r, {wScope, id, 0}, shown, kFontSmall, hex(theme::kText), [set](const std::wstring& t) {
            double v = 0.0;
            return ckt::parseValue(toUtf8(t), v) && set(v);
        }, tip);
        edge(r, 4.0f, hex(theme::kLine));
        right -= w + 5.0f;
    };
    auto band = [&](const char* low, const char* high, double lo, double hi, double least, const char* unit) {
        if (right - left < 200.0f) return;  // (both, or none)
        number(20, labValue(hi, unit, 4, true), 74.0f, [this, high, lo](double v) { return v > lo && (sheet_.setOption(high, v), chartAt_ = now_, true); }, L"To where: click to type another number.");
        words2(L"to");
        number(21, labValue(lo, unit, 4, true), 74.0f, [this, low, hi, least](double v) { return v < hi && v >= least && (sheet_.setOption(low, v), chartAt_ = now_, true); }, L"From where: click to type another number.");
        words2(L"from");
    };
    switch (tab_) {
        case tScope: {
            const bool steps = right - left > 140.0f;  // (else only the number)
            if (steps) put(2, L"+", false, [this] { setWindow(round125(live_.window(), 1)); }, L"Shows more time.", L"]  \u00B7  or the wheel over the scope");
            number(3, labValue(live_.window(), "s", 3, true), 62.0f, [this](double v) { return v > 0.0 && (setWindow(v), true); }, L"How much time the scope shows. Click to type another, for example 20 ms.");
            if (steps) put(4, L"\u2212", false, [this] { setWindow(round125(live_.window(), -1)); }, L"Shows less time.", L"[  \u00B7  or the wheel over the scope");
            int  used = 0, units = 0;
            bool unit[3] = {};
            for (const ckt::Channel& c : live_.channels())
                if (c.part) ++used, unit[paneOf(c.unit)] = true;
            for (bool b : unit) units += b;
            const bool stacks = !xy_ && (used > units || apart_);
            if (steps && right - left > (stacks ? 290.0f : 200.0f)) words2(L"shows");
            if (used > 1) put(5, L"X against Y", xy_, [this] { xy_ = !xy_, sheet_.setOption("xy", xy_ ? 1.0 : 0.0); }, L"Draws the other traces against the first one, instead of against the time: a characteristic, or a Lissajous figure.");
            if (!xy_) put(6, L"Stands still", trigger_, [this] { trigger_ = !trigger_; }, L"A repeating signal always begins at the same point of its wave, so that its picture stands still (a scope\u2019s trigger). It is used when the picture would otherwise run by too fast to see.");
            if (stacks)
                put(8, L"Stacked", apart_, [this] { apart_ = !apart_, sheet_.setOption("apart", apart_ ? 1.0 : 0.0); },
                    L"Gives every trace a pane of its own, one below the other, as a logic analyser does: for the signals of a bus, which would cover each other in one pane.");
            if (heldEnd_ >= 0.0) put(7, L"Back to now", true, [this] { heldEnd_ = -1.0; }, L"The scope is looking back in time.");
            break;
        }
        case tSpectrum: words2(wfmt(L"of the last ") + labValue(live_.window(), "s", 3, true)); break;
        case tBode:
        case tNoise: {
            band("from", "to", sheet_.option("from", 10.0), sheet_.option("to", 1e6), 1e-6, "Hz");
            if (tab_ == tNoise) {
                const std::wstring at = chartTab_ == tNoise && !chart_.curves.empty() ? fromUtf8(chart_.curves[0].name) : L"\u2013";
                put(24, L"At: " + at + L" \u25BE", false, [this, edge2 = right, y] {
                    std::vector<Item> m;
                    m.push_back({L"Where there is the most of it", L"", [this] { sheet_.setOption("noise", std::string()), chartAt_ = now_; }, noiseAt() == 0});
                    for (const ckt::Channel& c : live_.channels())
                        if (const int i = c.part && c.what == ckt::kTraceVolts ? sheet_.part(c.part) : -1; i >= 0)
                            m.push_back({fromUtf8(c.name), L"", [this, name = sheet_.parts[static_cast<size_t>(i)].name] { sheet_.setOption("noise", name), chartAt_ = now_; }, noiseAt() == c.part});
                    openMenu({edge2 - 160.0f, y, edge2, y + 24.0f}, 240.0f, std::move(m));
                }, L"The voltage on the scope whose noise is measured.");
                break;
            }
            const int source = sourceOf();
            put(22, L"Signal: " + (source ? fromUtf8(sheet_.parts[static_cast<size_t>(sheet_.part(source))].name) : L"none") + L" \u25BE", false, [this, at = right, y] {
                std::vector<Item> m;
                for (const ckt::Part& p : sheet_.parts)
                    if (p.is == ckt::Is::Sine || p.is == ckt::Is::Generator || p.is == ckt::Is::Supply || p.is == ckt::Is::Battery || p.is == ckt::Is::CurrentSource)
                        m.push_back({fromUtf8(p.name) + L"  " + fromUtf8(p.kind().name), L"", [this, name = p.name] { sheet_.setOption("source", name), chartAt_ = now_; }, sourceOf() == p.id});
                if (m.empty()) m.push_back({L"There is no source on the sheet", L"", nullptr, false, true});
                openMenu({at - 160.0f, y, at, y + 24.0f}, 240.0f, std::move(m));
            }, L"The source whose signal is followed through the circuit. All others stay at rest.");
            break;
        }
        case tSweep: {
            int    part = 0, field = 0;
            double lo = 0.0, hi = 1.0;
            bool   log = false;
            if (sweepOf(part, field)) {
                sweepBand(part, field, lo, hi, log);
                const char* unit = part ? sheet_.parts[static_cast<size_t>(sheet_.part(part))].kind().fields[static_cast<size_t>(field)].unit : ckt::kCelsius;
                band("low", "high", lo, hi, -1e30, unit);
            }
            put(23, L"Turned: " + sweepName(part, field) + L" \u25BE", false, [this, at = right, y] { sweepMenu({at - 200.0f, y, at, y + 24.0f}); }, L"Which value is turned from end to end while the circuit settles at each step.");
            break;
        }
        default: break;
    }
}

// The part that the frequency response starts from.
int Lab::sourceOf() const {
    const std::string wanted = sheet_.option("source");
    for (const ckt::Part& p : sheet_.parts)
        if (!wanted.empty() && p.name == wanted) return p.id;
    return ckt::signalOf(sheet_);
}

int Lab::noiseAt() const {
    const std::string wanted = sheet_.option("noise");
    for (const ckt::Part& p : sheet_.parts)
        if (!wanted.empty() && p.name == wanted) return p.id;
    return 0;
}

// ---- The value that a sweep turns ---------------------------------------------------------------------------------------------------
bool Lab::sweepOf(int& part, int& field) const {
    part = field = 0;
    const std::string want = sheet_.option("sweep");
    if (want == "air") return true;
    const size_t dot = want.find('.');
    if (dot != std::string::npos)
        for (const ckt::Part& p : sheet_.parts)
            if (p.name == want.substr(0, dot) && p.kind().field(want.substr(dot + 1).c_str()) >= 0) return part = p.id, field = p.kind().field(want.substr(dot + 1).c_str()), true;
    // Not chosen yet: the first source's voltage, or else the first value that there is.
    for (int pass = 0; pass < 2; ++pass)
        for (const ckt::Part& p : sheet_.parts)
            for (size_t i = 0; i < p.kind().fields.size(); ++i) {
                const ckt::Field& f = p.kind().fields[i];
                if (!f.main || f.scale == ckt::sChoice || ckt::isBoard(p.is)) continue;
                if (pass == 0 && !(p.kind().group == ckt::gSource && std::strcmp(f.key, "volts") == 0)) continue;
                return part = p.id, field = static_cast<int>(i), true;
            }
    return false;
}

std::wstring Lab::sweepName(int part, int field) const {
    if (!part) return sheet_.option("sweep") == "air" ? L"the temperature of the air" : L"nothing";
    const ckt::Part& p = sheet_.parts[static_cast<size_t>(sheet_.part(part))];
    return fromUtf8(p.name + ", " + p.kind().fields[static_cast<size_t>(field)].label);
}

void Lab::sweepBand(int part, int field, double& lo, double& hi, bool& log) const {
    lo = -40.0, hi = 85.0, log = false;
    if (part) {
        const ckt::Part&  p = sheet_.parts[static_cast<size_t>(sheet_.part(part))];
        const ckt::Field& f = p.kind().fields[static_cast<size_t>(field)];
        const double      v = p.v[static_cast<size_t>(field)];
        if (f.scale == ckt::sLog || f.scale == ckt::sLogZero) lo = std::max(f.lo, v / 100.0), hi = std::min(f.hi, v > 0.0 ? 100.0 * v : f.hi), log = lo > 0.0;
        else lo = std::max(f.lo, std::min(0.0, v)), hi = std::min(f.hi, v > 0.0 ? 2.0 * v : f.hi);
        if (std::strcmp(f.unit, "%") == 0) lo = f.lo, hi = f.hi;
        if (!(hi > lo)) lo = f.lo, hi = f.hi;
    }
    lo = sheet_.option("low", lo), hi = sheet_.option("high", hi);
    log = log && lo > 0.0 && hi / lo > 15.0;
}

void Lab::sweepMenu(const Box& by) {
    std::vector<Item> m;
    int               part = 0, field = 0;
    sweepOf(part, field);
    auto set = [this](const std::string& what) {
        return [this, what] {
            sheet_.setOption("sweep", what);
            sheet_.setOption("low", std::string()), sheet_.setOption("high", std::string());  // (the usual range of that value)
            chartAt_ = now_;
        };
    };
    m.push_back({L"The temperature of the air", L"", set("air"), sheet_.option("sweep") == "air"});
    for (const ckt::Part& p : sheet_.parts) {
        bool head = false;
        if (ckt::isBoard(p.is) || p.name.empty()) continue;
        for (size_t i = 0; i < p.kind().fields.size(); ++i) {
            const ckt::Field& f = p.kind().fields[i];
            if (!f.main || f.scale == ckt::sChoice) continue;
            if (!head) m.push_back({fromUtf8(p.name + "  " + p.kind().name), L"", nullptr, false, true}), head = true;
            m.push_back({fromUtf8(f.label), labValue(p.v[i], f.unit, 3, true), set(p.name + "." + f.key), p.id == part && static_cast<int>(i) == field});
        }
    }
    openMenu(by, 270.0f, std::move(m));
}

// ---- The scope ----------------------------------------------------------------------------------------------------------------------------
// What it shows: the last stretch of time; from 0 on right after the start; or, for a wave that would run by too fast to be
// seen, a stretch that begins where the wave rises through its middle.
void Lab::scopeTimes(double& t0, double& t1) {
    const double       w = live_.window(), now = live_.time();
    const ckt::Record& r = live_.record;
    still_ = false;
    if (heldEnd_ >= 0.0) {  // looking back
        t1 = std::clamp(heldEnd_, std::min(r.from() + w, now), now), t0 = t1 - w;
        return;
    }
    if (now < w) {
        t0 = 0.0, t1 = w;
        return;
    }
    t1 = now, t0 = now - w;
    if (!trigger_ || speed_ < 3.0 * w) return;
    for (int k = 0; k < ckt::Record::kMost; ++k) {
        if (!live_.channels()[static_cast<size_t>(k)].part) continue;
        const double at = r.still(k, now, w);
        if (at < 0.0) continue;
        t0 = at, t1 = at + w, still_ = true;
        return;
    }
}

// One trace. Where a bin of the record is narrower than a pixel, all that fall into one are drawn as one stroke from the
// lowest value to the highest; where whole waves do, these strokes become an even band.
void Lab::drawTrace(const Axis& x, const Axis& y, int k, double t0, double t1, const Colour& c) {
    const ckt::Record&  rec = live_.record;
    const float         px  = 96.0f / a_.dpi_;
    std::vector<Point>& pts = scratch_;
    pts.clear();
    struct Column {
        float  x = 0.0f;
        double first = 0.0, last = 0.0, low = 0.0, high = 0.0;
        int    rises = 0;
        long   at = -(1l << 30);
    } now;
    bool dense = false;
    auto cutLine = [&] {
        if (pts.size() > 1) a_.polyline(pts, c, 2.0f, a_.plotStroke_);
        else if (pts.size() == 1) a_.disc(pts[0], 1.2f, c);
        pts.clear();
    };
    auto flush = [&] {
        if (now.at < -(1l << 29)) return;
        const float yl = y.at(now.low), yh = y.at(now.high);
        if (now.rises > 0 && yl - yh > 5.0f) {
            if (dense) {
                if (!pts.empty()) cutLine();
                fill({now.x - px, yh, now.x, yl}, {c.r, c.g, c.b, 0.5f});
                fill({now.x - px, yh - 0.8f, now.x, yh + 0.8f}, c), fill({now.x - px, yl - 0.8f, now.x, yl + 0.8f}, c);
                return;
            }
            dense = true;
        } else {
            dense = false;
        }
        // The line goes on straight to the column's last value; on its way it touches the extremes, if they lie outside.
        const float ya = y.at(now.first), yb = y.at(now.last);
        const bool  low = yl > std::max(ya, yb) + 0.4f, high = yh < std::min(ya, yb) - 0.4f;
        if (low || high) {
            const float x0 = now.x - px;
            pts.push_back({x0, ya});
            const bool up = now.last >= now.first;
            if (up ? low : high) pts.push_back({x0 + 0.35f * px, up ? yl : yh});
            if (up ? high : low) pts.push_back({x0 + 0.65f * px, up ? yh : yl});
        }
        pts.push_back({now.x, yb});
    };
    double was = 0.0;
    for (size_t i = rec.find(t0); i < rec.count(); ++i) {
        const ckt::Record::Bin& b = rec[i];
        if (b.t0 >= t1) break;
        if (!std::isfinite(b.first[k]) || !std::isfinite(b.last[k])) continue;
        const bool gap = now.at > -(1l << 29) && b.t0 > was + 1e-9 * std::fabs(was);
        was            = b.t1;
        const float xe = x.at(b.t1);
        const long  at = std::lround(xe / px);
        if (gap) flush(), cutLine(), now = Column{};
        if (now.at < -(1l << 29)) pts.push_back({x.at(b.t0), y.at(b.first[k])});
        if (at != now.at) {
            flush();
            now = {xe, b.first[k], b.last[k], b.low[k], b.high[k], b.rises[k], at};
        } else {
            now.last = b.last[k], now.low = std::min<double>(now.low, b.low[k]), now.high = std::max<double>(now.high, b.high[k]), now.rises += b.rises[k];
        }
    }
    flush();
    cutLine();
}

void Lab::drawScope(const Box& r) {
    std::vector<int> places;
    for (int k = 0; k < ckt::Record::kMost; ++k)
        if (live_.channels()[static_cast<size_t>(k)].part) places.push_back(k);
    if (places.empty()) {
        const float cy = 0.5f * (r.top + r.bottom);
        write(L"Nothing is on the scope yet", {r.left, cy - 24.0f, r.right, cy - 4.0f}, kFontButton, hex(theme::kMuted));
        write(L"Pick a part and switch its voltage, current or power on at the right, or right-click a wire.", {r.left, cy - 4.0f, r.right, cy + 14.0f}, kFontSmallCenter, hex(theme::kFaint));
        return;
    }
    const float W = r.right - r.left, listW = listWidth(W, 0.36f, 424.0f);
    const Box   plots{r.left + kLeft, r.top, r.right - listW - 14.0f, r.bottom - kFoot};
    if (plots.right - plots.left < 60.0f) return;
    double t0 = 0.0, t1 = 1.0;
    scopeTimes(t0, t1);
    const Axis   x{t0, t1, false, plots.left, plots.right};
    const double base = still_ || (heldEnd_ < 0.0 && live_.time() < live_.window()) ? t0 : live_.time();  // where its numbers count from
    // The mouse on it.
    const Id me{wScope, 10, 0};
    {
        Hot& h   = hot(plots, me, nullptr);
        h.cursor = IDC_CROSS;
        h.drag   = [this, x, t0, first = std::make_shared<float>(0.0f)](float mx, float, bool pressed) {
            const double t = std::clamp(x.of(mx), x.lo, x.hi) - (still_ ? t0 : 0.0);
            if (pressed) *first = mx, markA_ = markB_ = -1.0, markStill_ = still_, markFrom_ = t;
            else if (std::fabs(mx - *first) > 3.0f || markA_ >= 0.0) markA_ = std::max(0.0, std::min(markFrom_, t)), markB_ = std::max(0.0, std::max(markFrom_, t));
        };
        h.wheel = [this](double n, bool) { setWindow(round125(live_.window(), -static_cast<int>(n))); };
        h.steps = true;
    }
    // The panes: one for each unit, or stacked: one for each trace.
    const auto unitOf = [this](int k) { return paneOf(live_.channels()[static_cast<size_t>(k)].unit); };
    const auto home   = [&](int k) { return apart_ ? 3 + k : unitOf(k); };
    int  used = 0;
    int  kind[kPanes];
    for (int& u : kind) u = -1;
    for (int k : places) kind[home(k)] = unitOf(k);
    for (int u : kind) used += u >= 0;
    const float gap   = used > 3 ? 5.0f : kGap;
    const float ph    = (plots.bottom - plots.top - gap * static_cast<float>(used - 1)) / static_cast<float>(used);
    const bool  aims  = (over(me) || down(me)) && inside(plots, a_.mouseX_, a_.mouseY_);
    const float cross = std::round(a_.mouseX_) + 0.5f;
    const double when = x.of(cross);
    const double off  = markStill_ ? t0 : 0.0;
    const bool   marked = markA_ >= 0.0 && markB_ > markA_ && markStill_ == still_;
    const double m0 = marked ? markA_ + off : t0, m1 = marked ? markB_ + off : t1;
    double       most[3] = {};  // of each unit
    if (apart_)
        for (int k : places)
            if (const ckt::Record::Figures f = live_.record.figures(k, t0, t1, false); f.any) most[unitOf(k)] = std::max({most[unitOf(k)], std::fabs(f.low), std::fabs(f.high)});
    float top = plots.top;
    for (int u = 0; u < kPanes; ++u) {
        if (kind[u] < 0) continue;
        const char* const unit = kUnits[kind[u]];
        const Box q{plots.left, top, plots.right, top + ph};
        double    lo = 1e300, hi = -1e300;
        for (int k : places) {
            if (home(k) != u) continue;
            const ckt::Record::Figures f = live_.record.figures(k, t0, t1, false);
            if (f.any) lo = std::min(lo, f.low), hi = std::max(hi, f.high);
        }
        readRange(ranges_[u], lo, hi, !tight_[u], unit, most[kind[u]]);
        const float air = std::min(5.0f, 0.12f * ph);
        const Axis  y{ranges_[u].lo, ranges_[u].hi, false, q.bottom - air, q.top + air};
        fill(q, hex(theme::kField, 0.75f));
        axisX(q, {x.lo - base, x.hi - base, false, x.a, x.b}, "s", q.bottom > plots.bottom - 2.0f);
        axisY(q, y, unit);
        edge(q, 0.0f, hex(theme::kLine));
        Hot& scale  = hot({q.left - kLeft, q.top, q.left - 1.0f, q.bottom}, {wScope, 11, u}, nullptr);
        scale.cursor = IDC_ARROW, scale.tip = tight_[u] ? L"Double-click: the scale begins at zero again." : L"Double-click: a scale that fits closely around the traces, to see a small ripple on a large voltage.";
        scale.twice  = [this, u] { tight_[u] = !tight_[u], ranges_[u] = Range{}; };
        clip(q);
        if (marked) fill({x.at(m0), q.top, x.at(m1), q.bottom}, hex(theme::kAccent, 0.12f)), stroke(x.at(m0), q.top, x.at(m0), q.bottom, hex(theme::kAccent, 0.8f)), stroke(x.at(m1), q.top, x.at(m1), q.bottom, hex(theme::kAccent, 0.8f));
        // What its part is made for, if that is near.
        std::vector<std::pair<Box, std::wstring>> names;
        int alone = -1;
        for (int k : places)
            if (home(k) == u) alone = alone == -1 ? k : -2;
        if (alone >= 0) {
            const char* what = kind[u] == 0 ? "Voltage" : kind[u] == 1 ? "Current" : "Heat";
            for (const ckt::Limit& l : live_.limits(livePart(live_.channels()[static_cast<size_t>(alone)].part)))
                if (std::strcmp(l.what, what) == 0 && l.allowed > 0.0 && l.allowed < ranges_[u].hi * 1.0001 && l.allowed > ranges_[u].lo) {
                    const float ly = y.at(l.allowed);
                    a_.line({q.left, ly}, {q.right, ly}, hex(theme::kMuted), 1.3f, a_.dashStroke_);
                    const std::wstring name = L"made for " + labValue(l.allowed, l.unit, 3, true);
                    const float        w = widthOf(name, kFontSmall) + 6.0f;
                    // At its left end or its right one, above the line or below; it stays there while no trace runs through it.
                    auto place = [&](int i) { return boxOf(i & 2 ? q.right - w - 4.0f : q.left + 4.0f, i & 1 ? ly + 1.0f : ly - 16.5f, w, 15.5f); };
                    auto free  = [&](int i) {
                        const Box b = place(i);
                        if (b.top < q.top || b.bottom > q.bottom) return false;
                        const ckt::Record::Figures f = live_.record.figures(alone, x.of(b.left), x.of(b.right), false);
                        return !f.any || y.at(f.high) > b.bottom || y.at(f.low) < b.top;
                    };
                    for (int i = 0; i < 4 && !free(nameAt_[u]); ++i)
                        if (free(i)) nameAt_[u] = i;
                    if (place(nameAt_[u]).top < q.top) nameAt_[u] |= 1;
                    else if (place(nameAt_[u]).bottom > q.bottom) nameAt_[u] &= ~1;
                    names.push_back({place(nameAt_[u]), name});
                }
        }
        a_.live_ = true;  // (from here on it changes all the time, or lies over what does)
        for (size_t i = places.size(); i-- > 0;)  // (the first one on top)
            if (home(places[i]) == u) drawTrace(x, y, places[i], t0, t1, traceColour(places[i]));
        for (const auto& n : names) round(n.first, 3.0f, hex(theme::kPanel, 0.85f)), write(n.second, {n.first.left + 3.0f, n.first.top, n.first.right + 8.0f, n.first.bottom}, kFontSmall, hex(theme::kMuted));
        if (aims) {
            stroke(cross, q.top, cross, q.bottom, hex(theme::kInk, 0.45f));
            for (int k : places) {
                double v = 0.0;
                if (home(k) != u || !live_.record.at(k, when, v)) continue;
                a_.disc({cross, y.at(v)}, 4.5f, hex(theme::kPanel)), a_.disc({cross, y.at(v)}, 3.2f, traceColour(k));
            }
        }
        a_.live_ = false;
        unclip();
        top += ph + gap;
    }
    a_.live_ = true;
    if (marked) {  // how long it is
        const std::wstring s = labValue(m1 - m0, "s", 4) + L"   1/t = " + labValue(1.0 / (m1 - m0), "Hz", 4);
        const float        w = widthOf(s, kFontSmall) + 14.0f, mx = std::clamp(0.5f * (x.at(m0) + x.at(m1)), plots.left + 0.5f * w, std::max(plots.left + 0.5f * w, plots.right - 0.5f * w));
        round(boxOf(mx - 0.5f * w, plots.top + 3.0f, w, 18.0f), 4.0f, hex(theme::kSurface, 0.94f));
        edge(boxOf(mx - 0.5f * w, plots.top + 3.0f, w, 18.0f), 4.0f, hex(theme::kAccent, 0.7f));
        write(s, boxOf(mx - 0.5f * w, plots.top + 3.0f, w, 18.0f), kFontSmallCenter, hex(theme::kText));
    }
    a_.live_ = false;
    drawTraceList({plots.right + 14.0f, r.top - 2.0f, r.right, r.bottom}, places, m0, m1, aims ? when : -1.0, aims ? when - base : 0.0);
}

// The traces with their names and figures; under the crosshair, what they were there.
void Lab::drawTraceList(const Box& r, const std::vector<int>& places, double t0, double t1, double when, double shown) {
    const float W = r.right - r.left, nameW = W < 200.0f ? 0.52f * W : std::clamp(0.24f * W, 78.0f, 110.0f);
    const int   columns = W > 390.0f ? 5 : W > 320.0f ? 4 : W > 250.0f ? 3 : W > 200.0f ? 2 : 1;
    const float cw = (W - nameW) / static_cast<float>(columns);
    // Which figures: with less room, those that say the most.
    static const int kShown[5][5] = {{0, 0, 0, 0, 0}, {0, 4, 0, 0, 0}, {0, 2, 4, 0, 0}, {0, 1, 2, 4, 0}, {0, 1, 2, 3, 4}};
    const int*       show  = kShown[columns - 1];
    const wchar_t*   heads[5] = {L"now", L"mean", L"RMS", L"peak\u2013peak", L"frequency"};
    for (int i = 0; i < columns; ++i) {
        const float x1 = r.left + nameW + cw * static_cast<float>(i + 1);
        write(show[i] == 0 && when >= 0.0 ? L"at " + labValue(shown, "s", 3, true) : heads[show[i]], {x1 - cw - 20.0f, r.top, x1, r.top + 16.0f}, kFontSmallRight, hex(show[i] == 0 && when >= 0.0 ? theme::kText : theme::kFaint));
    }
    const float rowH = std::clamp((r.bottom - r.top - 18.0f) / static_cast<float>(places.size()), 15.0f, 23.0f);
    float       y    = r.top + 18.0f;
    for (int k : places) {
        if (y + rowH > r.bottom + 2.0f) break;
        const ckt::Channel& c = live_.channels()[static_cast<size_t>(k)];
        const Id            id{wScope, 12, k}, off{wScope, 13, k};
        const Box           row = boxOf(r.left - 4.0f, y, W + 8.0f, rowH);
        Hot&                h   = hot(row, id, [this, part = c.part] {
            if (sheet_.part(part) >= 0) picked_ = {part}, showPart(part);
        });
        h.tip = L"Click to pick its part.";
        const bool o = over(id) || over(off);
        if (o || picked_.count(c.part)) round(row, 4.0f, hex(theme::kInk, o ? 0.06f : 0.035f));
        round(boxOf(r.left, y + 0.5f * rowH - 1.5f, 14.0f, 3.0f), 1.5f, traceColour(k));
        write(cut(fromUtf8(c.name), nameW - 22.0f - (o ? 14.0f : 0.0f), kFontKey), {r.left + 20.0f, y, r.left + nameW, y + rowH}, kFontKey, hex(theme::kText));
        if (o) iconButton(boxOf(r.left + nameW - 16.0f, y + 0.5f * rowH - 8.0f, 16.0f, 16.0f), off, Icon::Close, [this, part = c.part, what = c.what] { setTrace(part, what); }, L"Takes it off the scope.", L"", true);
        const ckt::Record::Figures f = live_.record.figures(k, t0, t1, false);
        const double               scale = f.any ? std::max(std::fabs(f.low), std::fabs(f.high)) : 0.0;
        auto                       say   = [&](double u, int digits) { return labValue(noughted(u, c.unit, scale), c.unit, digits); };
        // (of a wave that goes on, more than the screen shows tells how often it repeats)
        const bool   measured = markA_ >= 0.0 && markB_ > markA_ && markStill_ == still_;
        const double from     = measured || xy_ ? t0 : std::max(live_.record.from(), t1 - 3.0 * live_.window());
        for (int i = 0; i < columns; ++i) {
            const float x1 = r.left + nameW + cw * static_cast<float>(i + 1);
            const int   s  = show[i];
            std::wstring v;
            if (s == 0 && when >= 0.0) {
                double u = 0.0;
                v = live_.record.at(k, when, u) ? say(u, 4) : L"\u2013";
            } else {
                v = steady({wScope, 30 + s, k}, [&] {
                    const double now = live_.channelNow(k);
                    if (s == 0) return std::isfinite(now) ? say(now, 3) : std::wstring(L"\u2013");
                    const double hertz = s == 4 && f.any ? live_.record.figures(k, from, t1).hertz : 0.0;
                    if (!f.any || (s == 4 && hertz <= 0.0) || (s == 2 && c.what == ckt::kTraceWatts)) return std::wstring(L"\u2013");
                    return s == 1 ? say(f.mean, 3) : s == 2 ? say(f.rms, 3) : s == 3 ? say(f.high - f.low, 3) : labValue(hertz, "Hz", 4);
                });
            }
            write(v, {x1 - cw - 4.0f, y, x1, y + rowH}, s == 0 ? kFontValue : kFontSmallRight, hex(s == 0 ? theme::kText : theme::kMuted));
        }
        y += rowH;
    }
    // A wire whose messages are handed over whole seems to rest: that has to be said.
    std::wstring names;
    ckt::Unseen  all;
    for (int k : places) {
        const ckt::Channel& c = live_.channels()[static_cast<size_t>(k)];
        const int           p = livePart(c.part);
        if (p < 0 || c.what != ckt::kTraceVolts || live_.sheet().parts[static_cast<size_t>(p)].is != ckt::Is::Probe) continue;
        const ckt::Unseen one = live_.hidden(live_.nets().pins[static_cast<size_t>(p)][0]);
        if (one.each <= 0.0) continue;
        names += (names.empty() ? L"" : L", ") + fromUtf8(live_.sheet().parts[static_cast<size_t>(p)].name);
        all.each = std::max(all.each, one.each), all.most = all.most > 0.0 ? std::min(all.most, one.most) : one.most;
    }
    const std::wstring bits = L"Show the bits";
    const float        wide = widthOf(bits, kFontSmall) + 16.0f;
    if (names.empty() || y + 32.0f > r.bottom || W < wide) return;
    const std::wstring most = labValue(round125(0.63 * all.most), "s", 1, true);  // (rounded, it is no more than that)
    chip(r.right - wide, y + 8.0f, {wScope, 14, 0}, bits, false, [this, all] { setWindow(round125(std::min(10.0 * all.each, 0.63 * all.most))); },
         (L"Once a message has gone over the wires bit by bit, and has been understood, the next ones are handed over whole: that saves much time. With " + most + L" or less on the scope every bit is sent; then the time goes on much slower.").c_str());
    if (W - wide > 120.0f) write(cut(names + L": without the bits, to save time", W - wide - 10.0f, kFontSmall), {r.left, y + 8.0f, r.right - wide - 8.0f, y + 30.0f}, kFontSmall, hex(theme::kMuted));
}

// The other traces against the first one.
void Lab::drawXY(const Box& r) {
    std::vector<int> places;
    for (int k = 0; k < ckt::Record::kMost; ++k)
        if (live_.channels()[static_cast<size_t>(k)].part) places.push_back(k);
    if (places.size() < 2) {
        write(L"This needs two traces on the scope: the first goes to the right, the second up.", r, kFontSmallCenter, hex(theme::kFaint));
        return;
    }
    const float  W = r.right - r.left, listW = listWidth(W, 0.36f, 424.0f);
    const Box    q{r.left + kLeft, r.top, r.right - listW - 14.0f, r.bottom - kFoot};
    const double t1 = heldEnd_ >= 0.0 ? heldEnd_ : live_.time(), t0 = std::max(0.0, t1 - live_.window());
    const std::vector<ckt::Channel>& ch = live_.channels();
    const char*  across = ch[static_cast<size_t>(places[0])].unit;
    const char*  up     = ch[static_cast<size_t>(places[1])].unit;
    double       lo = 1e300, hi = -1e300;
    for (size_t i = 0; i < places.size(); ++i) {
        const ckt::Record::Figures f = live_.record.figures(places[i], t0, t1, false);
        if (i == 0 && f.any) readRange(xyRanges_[0], f.low, f.high, true, across);
        else if (f.any && std::strcmp(ch[static_cast<size_t>(places[i])].unit, up) == 0) lo = std::min(lo, f.low), hi = std::max(hi, f.high);
    }
    readRange(xyRanges_[1], lo, hi, true, up);
    const Axis x{xyRanges_[0].lo, xyRanges_[0].hi, false, q.left + 6.0f, q.right - 6.0f}, y{xyRanges_[1].lo, xyRanges_[1].hi, false, q.bottom - 5.0f, q.top + 5.0f};
    fill(q, hex(theme::kField, 0.75f));
    axisX(q, x, across, true);
    axisY(q, y, up);
    edge(q, 0.0f, hex(theme::kLine));
    Hot& h   = hot(q, {wScope, 14, 0}, nullptr);
    h.cursor = IDC_CROSS;
    h.wheel  = [this](double n, bool) { setWindow(round125(live_.window(), -static_cast<int>(n))); };
    h.steps  = true;
    clip(q);
    a_.live_ = true;
    for (size_t i = places.size(); i-- > 1;) {
        const int k = places[i], first = places[0];
        if (std::strcmp(ch[static_cast<size_t>(k)].unit, up) != 0) continue;
        std::vector<Point>& pts = scratch_;
        pts.clear();
        for (size_t n = live_.record.find(t0); n < live_.record.count(); ++n) {
            const ckt::Record::Bin& b = live_.record[n];
            if (!std::isfinite(b.last[first]) || !std::isfinite(b.last[k])) continue;
            const Point p{x.at(b.last[first]), y.at(b.last[k])};
            if (pts.empty() || std::hypot(p.x - pts.back().x, p.y - pts.back().y) > 0.8f) pts.push_back(p);
        }
        a_.polyline(pts, traceColour(k), 1.7f, a_.plotStroke_);
        if (!pts.empty()) a_.disc(pts.back(), 5.0f, hex(theme::kPanel)), a_.disc(pts.back(), 3.6f, traceColour(k));
    }
    write(fromUtf8(ch[static_cast<size_t>(places[0])].name) + L" \u2192", {q.left, q.bottom - 20.0f, q.right - 8.0f, q.bottom - 4.0f}, kFontSmallRight, hex(theme::kMuted));
    a_.live_ = false;
    unclip();
    drawTraceList({q.right + 14.0f, r.top - 2.0f, r.right, r.bottom}, places, t0, t1, -1.0, 0.0);
}

// ---- The other instruments --------------------------------------------------------------------------------------------------------------------
// Works out what the tab shows: the spectrum a few times a second, the others when the circuit or their settings have changed.
void Lab::compute() {
    if (!scopeOpen_ || a_.focus_ || tab_ == tScope) return;
    if (tab_ == tSpectrum) {
        if (chartTab_ == tab_ && !tick_) return;
        const double t1 = live_.time();
        chart_          = ckt::spectrum(live_.record, live_.channels(), t1 - live_.window(), t1);
        chartTab_       = tab_;
        return;
    }
    if (held() || now_ < chartAt_) return;
    std::string key;
    for (const char* k : {"from", "to", "low", "high", "sweep", "source", "noise"}) key += sheet_.option(k) + "|";
    if (chartTab_ == tab_ && chartVersion_ == version_ && chartFor_ == key) return;
    chartTab_ = tab_, chartVersion_ = version_, chartFor_ = key;
    if (tab_ == tSweep) {
        int    part = 0, field = 0;
        double lo = 0.0, hi = 1.0;
        bool   log = false;
        if (!sweepOf(part, field)) chart_ = ckt::Chart{}, chart_.error = "There is no value to turn yet: put parts on the sheet.";
        else sweepBand(part, field, lo, hi, log), chart_ = ckt::sweep(sheet_, part, field, lo, hi, log, 160);
    } else {
        const double from = std::max(1e-9, sheet_.option("from", 10.0)), to = std::max(from * 1.01, sheet_.option("to", 1e6));
        if (tab_ == tBode) chart_ = ckt::bode(sheet_, sourceOf(), from, to, kAnalysisPoints);
        else chart_ = ckt::noise(sheet_, noiseAt(), from, to, kAnalysisPoints, noiseTotal_, shares_);
    }
    for (ckt::Curve& c : chart_.curves)  // in the colour that the scope has it in
        for (int k = 0; k < ckt::Record::kMost; ++k)
            if (live_.channels()[static_cast<size_t>(k)].part && live_.channels()[static_cast<size_t>(k)].name == c.name) c.place = k;
}

void Lab::drawChart(const Box& r) {
    const ckt::Chart& c = chart_;
    if (chartTab_ != tab_ || !c.error.empty() || c.x.size() < 2 || c.curves.empty()) {
        const std::wstring s = chartTab_ != tab_ ? L"" : c.error.empty() ? L"There is nothing to show yet." : fromUtf8(c.error);
        write(s, r, kFontSmallCenter, hex(theme::kMuted));
        return;
    }
    const float W = r.right - r.left, listW = listWidth(W, 0.34f, 380.0f);
    const Box   plots{r.left + kLeft, r.top, r.right - listW - 14.0f, r.bottom - kFoot};
    const bool  spectral = tab_ == tSpectrum, logX = c.log || spectral;
    const size_t begin = spectral ? 1 : 0;
    const Axis  x{c.x[begin], c.x.back(), logX, plots.left, plots.right};
    // The panes: gain and phase, or one for each unit.
    struct Pane {
        const char* unit;
        bool        log, phase;
        double      lo, hi;
    };
    std::vector<Pane> panes;
    if (tab_ == tBode) panes = {{"dB", false, false, 0.0, 0.0}, {"\xC2\xB0", false, true, 0.0, 0.0}};
    else
        for (const ckt::Curve& k : c.curves)
            if (std::none_of(panes.begin(), panes.end(), [&](const Pane& p) { return std::strcmp(p.unit, k.unit) == 0; })) panes.push_back({k.unit, spectral || tab_ == tNoise, false, 0.0, 0.0});
    auto shows  = [&](const Pane& p, const ckt::Curve& k) { return tab_ == tBode || std::strcmp(p.unit, k.unit) == 0; };
    auto values = [&](const Pane& p, const ckt::Curve& k) -> const std::vector<double>& { return p.phase ? k.y2 : k.y; };
    for (Pane& p : panes) {
        double lo = 1e300, hi = -1e300;
        for (const ckt::Curve& k : c.curves) {
            if (!shows(p, k)) continue;
            const std::vector<double>& v = values(p, k);
            for (size_t i = begin; i < v.size(); ++i)
                if (std::isfinite(v[i]) && (!p.log || v[i] > 0.0)) lo = std::min(lo, v[i]), hi = std::max(hi, v[i]);
        }
        if (!(hi >= lo)) lo = p.log ? 1e-3 : 0.0, hi = 1.0;
        if (p.log) {
            hi = std::pow(10.0, std::ceil(std::log10(std::max(hi, 1e-18) * 1.05)));
            lo = spectral ? hi * 1e-5 : std::pow(10.0, std::floor(std::log10(std::max(lo, 1e-9 * hi) * 0.95)));
        } else if (p.phase) {
            lo = 45.0 * std::floor(lo / 45.0 + 0.02), hi = 45.0 * std::ceil(hi / 45.0 - 0.02);
            if (hi - lo < 90.0) hi = lo + 90.0;
        } else {
            if (tab_ == tBode) lo = std::max(lo, hi - 120.0);
            const double least = std::max(tab_ == tBode ? 6.0 : 1e-12, 1e-6 * std::fabs(hi));
            if (hi - lo < least) hi += 0.5 * least, lo -= 0.5 * least;
            const double step = roundUp((hi - lo) / 4.0);
            lo = std::floor(lo / step + 0.02) * step, hi = std::ceil(hi / step - 0.02) * step;
        }
        p.lo = lo, p.hi = hi;
    }
    const Id    me{wScope, 15, 0};
    hot(plots, me, nullptr).cursor = IDC_CROSS;
    const bool  aims  = over(me) && inside(plots, a_.mouseX_, a_.mouseY_);
    // The crosshair stands on a point that was worked out.
    size_t at = begin;
    if (aims)
        for (size_t i = begin; i < c.x.size(); ++i)
            if (std::fabs(x.at(c.x[i]) - a_.mouseX_) < std::fabs(x.at(c.x[at]) - a_.mouseX_)) at = i;
    if (aims && spectral)  // (or on the highest one close to the mouse: a peak is hard to hit)
        for (size_t i = begin, best = at; i < c.x.size(); ++i)
            if (std::fabs(x.at(c.x[i]) - a_.mouseX_) < 6.0f && c.curves[0].y[i] > c.curves[0].y[best]) best = at = i;
    const float cross = x.at(c.x[at]);
    const float share = tab_ == tBode ? 0.6f : 1.0f / static_cast<float>(panes.size()), whole = plots.bottom - plots.top - kGap * static_cast<float>(panes.size() - 1);
    float       top   = plots.top;
    for (size_t n = 0; n < panes.size(); ++n) {
        const Pane& p = panes[n];
        const float h = whole * (tab_ == tBode && n == 1 ? 1.0f - share : share);
        const Box   q{plots.left, top, plots.right, top + h};
        const Axis  y{p.lo, p.hi, p.log, q.bottom - 5.0f, q.top + 5.0f, p.phase};
        fill(q, hex(theme::kField, 0.75f));
        axisX(q, x, c.unit, n + 1 == panes.size());
        axisY(q, y, p.unit);
        edge(q, 0.0f, hex(theme::kLine));
        clip(q);
        if (!logX && x.lo < 0.0 && x.hi > 0.0) stroke(x.at(0.0), q.top, x.at(0.0), q.bottom, hex(theme::kInk, 0.2f));
        for (size_t k = c.curves.size(); k-- > 0;) {
            if (!shows(p, c.curves[k])) continue;
            const std::vector<double>& v   = values(p, c.curves[k]);
            std::vector<Point>&        pts = scratch_;
            pts.clear();
            for (size_t i = begin; i < v.size() && i < c.x.size(); ++i) {
                if (!std::isfinite(v[i])) {
                    a_.polyline(pts, traceColour(c.curves[k].place), 2.0f, a_.plotStroke_);
                    pts.clear();
                    continue;
                }
                const Point s{x.at(c.x[i]), y.at(p.log ? std::max(v[i], 0.1 * p.lo) : v[i])};
                // (of many points in one column of pixels, the highest)
                if (pts.size() > 1 && s.x - pts[pts.size() - 2].x < 0.7f) pts.back().y = std::min(pts.back().y, s.y);
                else pts.push_back(s);
            }
            a_.polyline(pts, traceColour(c.curves[k].place), 2.0f, a_.plotStroke_);
        }
        if (aims) {
            stroke(cross, q.top, cross, q.bottom, hex(theme::kInk, 0.45f));
            for (const ckt::Curve& k : c.curves) {
                if (!shows(p, k) || at >= values(p, k).size() || !std::isfinite(values(p, k)[at])) continue;
                const Point s{cross, y.at(p.log ? std::max(values(p, k)[at], p.lo) : values(p, k)[at])};
                a_.disc(s, 4.5f, hex(theme::kPanel)), a_.disc(s, 3.2f, traceColour(k.place));
            }
        }
        unclip();
        top += h + kGap;
    }
    // The curves by name, with what they are at the crosshair, or else with what there is to say of each as a whole.
    const float L = plots.right + 14.0f, R = r.right;
    float       y = r.top - 2.0f;
    auto        fact = [&](const std::wstring& what, const std::wstring& value) {
        if (y + 17.0f > r.bottom + 4.0f) return;
        write(what, {L + 20.0f, y, R, y + 17.0f}, kFontSmall, hex(theme::kMuted));
        write(value, {L, y, R, y + 17.0f}, kFontSmallRight, hex(theme::kText));
        y += 17.0f;
    };
    write(aims ? fromUtf8(c.label) + L": " + labValue(c.x[at], c.unit, 4) : fromUtf8(c.label), {L, y, R + 20.0f, y + 16.0f}, kFontSmall, hex(aims ? theme::kText : theme::kFaint));
    y += 19.0f;
    for (size_t n = 0; n < c.curves.size(); ++n) {
        const ckt::Curve& k = c.curves[n];
        if (y + 19.0f > r.bottom + 4.0f) break;
        round(boxOf(L, y + 8.0f, 14.0f, 3.0f), 1.5f, traceColour(k.place));
        const bool   there = aims && at < k.y.size() && std::isfinite(k.y[at]);
        std::wstring value;
        if (there) value = labValue(k.y[at], tab_ == tBode ? "dB" : k.unit, 4) + (tab_ == tBode && at < k.y2.size() ? L"   " + wfmt(L"%.1f" U_DEG, k.y2[at]) : L"");
        write(cut(fromUtf8(k.name), R - L - 24.0f - widthOf(value, kFontValue), kFontKey), {L + 20.0f, y, R, y + 19.0f}, kFontKey, hex(theme::kText));
        write(value, {L, y, R, y + 19.0f}, kFontValue, hex(theme::kText));
        y += 20.0f;
        if (aims) continue;
        if (spectral) {
            double hertz = 0.0, amplitude = 0.0, distortion = 0.0;
            if (ckt::strongest(c, n, hertz, amplitude, distortion)) {
                fact(L"strongest", labValue(amplitude, k.unit) + L" at " + labValue(hertz, "Hz", 4));
                if (c.curves.size() < 4) fact(L"its harmonics", wfmt(distortion < 0.001 ? L"%.3f %%" : L"%.2g %%", 100.0 * distortion)), fact(L"constant part", labValue(k.y[0], k.unit));
            }
        } else if (tab_ == tBode) {
            size_t most = 0;
            for (size_t i = 0; i < k.y.size(); ++i)
                if (k.y[i] > k.y[most]) most = i;
            fact(L"at most", labValue(k.y[most], "dB") + L" at " + labValue(c.x[most], "Hz", 3));
            // Where it is 3 dB below that, on both sides.
            size_t a = most, b = most;
            while (a > 0 && k.y[a] > k.y[most] - 3.0103) --a;
            while (b + 1 < k.y.size() && k.y[b] > k.y[most] - 3.0103) ++b;
            auto corner = [&](size_t i, size_t j) {  // between two points
                const double u = (k.y[most] - 3.0103 - k.y[i]) / (k.y[j] - k.y[i]);
                return c.x[i] * std::pow(c.x[j] / c.x[i], std::clamp(u, 0.0, 1.0));
            };
            const bool low = k.y[a] <= k.y[most] - 3.0103, high = k.y[b] <= k.y[most] - 3.0103;
            if (low && a < most) fact(L"3 dB less at", labValue(corner(a, a + 1), "Hz"));
            if (high && b > most) fact(low && a < most ? L"and at" : L"3 dB less at", labValue(corner(b, b - 1), "Hz"));
        } else if (tab_ == tSweep) {
            double lo = 1e300, hi = -1e300;
            for (double v : k.y)
                if (std::isfinite(v)) lo = std::min(lo, v), hi = std::max(hi, v);
            if (hi >= lo && c.curves.size() < 6) fact(L"from \u2026 to", labValue(lo, k.unit) + L" \u2026 " + labValue(hi, k.unit));
        } else {
            fact(L"in this band", labValue(noiseTotal_, "V") + L" RMS");
        }
    }
    if (tab_ != tNoise || shares_.empty() || aims) return;
    y += 4.0f;
    if (y + 34.0f < r.bottom) write(L"Where it comes from", {L, y, R, y + 16.0f}, kFontSmall, hex(theme::kFaint)), y += 18.0f;
    for (size_t i = 0; i < shares_.size() && y + 18.0f <= r.bottom + 2.0f && shares_[i].part2 > 0.001; ++i) {
        const int n = sheet_.part(shares_[i].part);
        if (n < 0) continue;
        const Id  id{wPart, shares_[i].part, 99};
        const Box row = boxOf(L - 4.0f, y, R - L + 8.0f, 18.0f);
        hot(row, id, [this, part = shares_[i].part] { picked_ = {part}, showPart(part); }).tip = L"Click to pick it.";
        if (over(id)) round(row, 4.0f, hex(theme::kInk, 0.06f));
        write(fromUtf8(sheet_.parts[static_cast<size_t>(n)].name), {L, y, R, y + 18.0f}, kFontSmall, hex(theme::kText));
        const float x0 = L + 58.0f, x1 = R - 46.0f, w = (x1 - x0) * static_cast<float>(std::clamp(shares_[i].part2, 0.0, 1.0));
        if (w > 1.0f) round({x0, y + 5.0f, x0 + std::max(w, 3.0f), y + 13.0f}, 2.0f, hex(theme::kAccent, 0.85f));
        write(wfmt(L"%.3g %%", 100.0 * shares_[i].part2), {L, y, R, y + 18.0f}, kFontSmallRight, hex(theme::kMuted));
        y += 18.0f;
    }
}

}  // namespace dpapp
