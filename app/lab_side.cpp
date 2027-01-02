// app/lab_side.cpp - the circuit lab's side panel: what is picked, with its values, readings and limits; the program of a
// mini-computer with its console; and, with nothing picked, the circuit as a whole: what is wrong with it, and its energy.
#include "lab.hpp"

#include "../circuit/cards.hpp"
#include "../circuit/letters.hpp"
#include "../circuit/light.hpp"
#include "../circuit/modules.hpp"
#include "../circuit/runner.hpp"

namespace dpapp {

namespace {

constexpr float kLine = 17.0f;  // of the program and the console

// How far a logarithmic slider that can also be zero goes down from its upper end.
constexpr double kDecades = 6.0;

double three(double v) {  // to three figures
    if (v == 0.0 || !std::isfinite(v)) return v;
    const double p = std::pow(10.0, std::floor(std::log10(std::fabs(v))) - 2.0);
    return std::round(v / p) * p;
}

std::vector<std::string> choicesOf(const ckt::Field& f) {
    std::vector<std::string> out(1);
    for (const char* c = f.choices ? f.choices : ""; *c; ++c) {
        if (*c == '|') out.emplace_back();
        else out.back() += *c;
    }
    return out;
}

}  // namespace

// ---- Values and sliders ----------------------------------------------------------------------------------------------------
double Lab::toSlider(const ckt::Field& f, double v) {
    double u = 0.0;
    switch (f.scale) {
        case ckt::sLog: u = std::log(std::max(v, f.lo) / f.lo) / std::log(f.hi / f.lo); break;
        case ckt::sLogZero: u = v <= 0.0 ? 0.0 : std::max(0.03, 1.0 + std::log10(v / f.hi) / kDecades); break;
        case ckt::sWhole:
            if (f.lo >= 1.0 && f.hi > 100.0 * f.lo) u = std::log(std::max(v, f.lo) / f.lo) / std::log(f.hi / f.lo);
            else u = (v - f.lo) / (f.hi - f.lo);
            break;
        default: u = (v - f.lo) / (f.hi - f.lo); break;
    }
    return std::clamp(u, 0.0, 1.0);
}

double Lab::fromSlider(const ckt::Field& f, double u) {
    u = std::clamp(u, 0.0, 1.0);
    double v = 0.0;
    switch (f.scale) {
        case ckt::sLog: v = three(f.lo * std::pow(f.hi / f.lo, u)); break;
        case ckt::sLogZero: v = u < 0.02 ? 0.0 : three(f.hi * std::pow(10.0, kDecades * (std::max(u, 0.03) - 1.0))); break;
        case ckt::sWhole: v = std::round(f.lo >= 1.0 && f.hi > 100.0 * f.lo ? f.lo * std::pow(f.hi / f.lo, u) : f.lo + (f.hi - f.lo) * u); break;
        default: {
            const double step = std::pow(10.0, std::floor(std::log10(f.hi - f.lo)) - 2.0);
            v                 = std::round((f.lo + (f.hi - f.lo) * u) / step) * step;
        }
    }
    return std::clamp(v, f.lo, f.hi);
}

// The value after so many whole notches of the wheel: as many of the values that are sold, or on by at least one step of
// what it is rounded to.
double Lab::turned(const ckt::Field& f, double was, double notches, bool fine, bool sold) {
    if (sold && !fine) return std::clamp(ckt::stepE24(was, static_cast<int>(notches)), f.lo, f.hi);
    const double u = toSlider(f, was);
    double       v = was;
    for (double by = (fine ? 0.002 : 0.012) * std::fabs(notches); v == was && by < 2.0; by *= 1.5) {
        v = fromSlider(f, u + (notches > 0.0 ? by : -by));
        if ((v - was) * notches < 0.0) v = was;  // (rounding must not turn it round)
    }
    return v;
}

// Reads "4.7k", "50 Hz", "2.5 m" (of cable: metres, not thousandths), "3 cm".
bool Lab::typedValue(const ckt::Field& f, const std::wstring& t, double& v) {
    std::string s = toUtf8(t);
    while (!s.empty() && s.back() == ' ') s.pop_back();
    if (std::strcmp(f.unit, "m") == 0 && !s.empty() && s.back() == 'm') {
        s.pop_back();
        double unit = 1.0;
        if (!s.empty() && s.back() == 'c') s.pop_back(), unit = 0.01;
        if (!ckt::parseValue(s, v)) return false;
        v *= unit;
        return true;
    }
    if (std::strcmp(f.unit, "%") == 0 && !s.empty() && s.back() == '%') s.pop_back();
    if (!ckt::takesPrefix(f.unit)) {  // "150 mm" for a value in mm: the unit as it is written is no prefix
        const std::string unit = f.unit;
        if (!unit.empty() && s.size() > unit.size() && s.compare(s.size() - unit.size(), unit.size(), unit) == 0) s.resize(s.size() - unit.size());
    }
    return ckt::parseValue(s, v);
}

bool Lab::soldInSteps(const ckt::Part& p, int field) {
    const std::string key = p.kind().fields[static_cast<size_t>(field)].key;
    switch (p.is) {
        case ckt::Is::Resistor:
        case ckt::Is::Pot: return key == "ohms";
        case ckt::Is::Capacitor:
        case ckt::Is::Electrolytic: return key == "farads";
        case ckt::Is::Inductor: return key == "henries";
        case ckt::Is::Zener: return key == "volts";
        default: return false;
    }
}

void Lab::setField(int id, int field, double v) {
    const int i = sheet_.part(id);
    if (i < 0) return;
    ckt::Part&        p = sheet_.parts[static_cast<size_t>(i)];
    const ckt::Field& f = p.kind().fields[static_cast<size_t>(field)];
    if (f.scale == ckt::sWhole || f.scale == ckt::sChoice) v = std::round(v);
    if (p.v[static_cast<size_t>(field)] == v) return;
    if (std::strcmp(f.key, "chip") == 0) return ckt::boardOf(p.is).fixed > 0.0 ? realPython(id, v > 0.5) : machineCode(id, v > 0.5);
    before(fromUtf8(p.name + (p.name.empty() ? "" : ", ") + f.label), "value " + std::to_string(id) + ":" + std::to_string(field));
    p.v[static_cast<size_t>(field)] = v;
    for (const ckt::Model& m : p.kind().models)  // it is no longer the component that it was, if this is one of that one's values
        if (p.model == m.name)
            for (const auto& q : m.values)
                if (std::strcmp(q.first, f.key) == 0 && q.second != v) {
                    p.model.clear();
                    return values();
                }
    values();
}

void Lab::setModel(int id, const std::string& name) {
    const int i = sheet_.part(id);
    if (i < 0) return;
    before(L"another component");
    ckt::applyModel(sheet_.parts[static_cast<size_t>(i)], name);
    values();
}

void Lab::setTrace(int id, int what) {
    const int i = sheet_.part(id);
    if (i < 0) return;
    ckt::Part& p = sheet_.parts[static_cast<size_t>(i)];
    if (!(p.trace & what)) {
        int used = 0;
        for (const ckt::Channel& c : live_.channels()) used += c.part != 0;
        if (used >= ckt::Record::kMost) return a_.showNotice(L"The scope has eight traces, and all are in use: take one off first", true);
        scopeOpen_ = true;
    }
    before(L"what the scope shows");
    p.trace ^= what;
    values();
}

void Lab::mend(const ckt::Finding& f) {
    std::string error;
    ckt::Sheet  s = sheet_;
    if (!ckt::mend(s, f, error)) return a_.showNotice(fromUtf8(error.empty() ? "That cannot be done here" : error), true);
    before(fromUtf8(f.offer));
    std::set<int> added;
    for (const ckt::Part& p : s.parts)
        if (sheet_.part(p.id) < 0) added.insert(p.id);
    sheet_ = std::move(s);
    changed();
    live_.forget();
    if (!added.empty()) picked_.swap(added), reveal(), picked_.swap(added);  // (what it has brought is to be seen)
    if (f.renew) live_.replace(f.part);
    if (const int i = sheet_.part(f.other ? f.other : f.part); f.fix == ckt::Finding::Text && i >= 0 && ckt::isBoard(sheet_.parts[static_cast<size_t>(i)].is)) runProgram(sheet_.parts[static_cast<size_t>(i)].id);
    reviewAt_ = 0.0;
}

// ---- The panel ---------------------------------------------------------------------------------------------------------------
void Lab::drawSide() {
    fill(side_, hex(theme::kPanel));
    hot(side_, {wSide, 0, 0}, nullptr).cursor = IDC_ARROW;
    sideX_ = side_.left + 14.0f, sideW_ = side_.right - side_.left - 28.0f;
    const ckt::Part* p     = onlyPart();
    const bool       board = p && ckt::isBoard(p->is);
    const int        now   = picked_.size() == 1 ? *picked_.begin() : picked_.empty() ? 0 : -1;
    if (now != sideFor_) sideFor_ = now, sideScroll_ = 0.0f;
    float y = side_.top + 12.0f;
    const auto wider = [this] {  // its left edge can be moved
        stroke(side_.left + 0.5f, side_.top, side_.left + 0.5f, side_.bottom, hex(theme::kLine));
        const Id split{wSplit, 1, 0};
        Hot&     h = hot({side_.left - 4.0f, side_.top, side_.left + 5.0f, side_.bottom}, split, nullptr);
        h.cursor   = IDC_SIZEWE;
        h.drag     = [this](float x, float, bool) { codeShare_ = std::clamp((a_.clientW_ - x) / a_.clientW_, 0.2f, 0.6f), laidW_ = 0.0f; };
        if (over(split) || down(split)) fill({side_.left - 1.0f, side_.top, side_.left + 1.0f, side_.bottom}, hex(theme::kAccent));
    };
    if (p && p->is == ckt::Is::SdCard) {
        watchCode();
        onCard(*p, livePart(p->id));
        if (showsCard(*p)) return sideMost_ = 0.0f, drawCardFile(*p, livePart(p->id), y), wider();
    }
    if (board) {
        drawHead(*p, y);
        drawBoardTabs(*p, y);
        if (boardTab_ == 0 || boardTab_ == 4) {
            sideMost_ = 0.0f;
            if (boardTab_ == 0) drawProgram(*p, livePart(p->id), y);
            else drawScrolled(y, [&](const Box& r) { drawNetworks(*p, livePart(p->id), r, y); });
            return wider();
        }
    }
    stroke(side_.left + 0.5f, side_.top, side_.left + 0.5f, side_.bottom, hex(theme::kLine));
    drawScrolled(y, [&](const Box&) {
        if (board && boardTab_ == 1) drawPins(*p, livePart(p->id), y);
        else if (board && boardTab_ == 3) drawBuses(*p, livePart(p->id), y);
        else if (board && boardTab_ == 5) drawWifi(*p, livePart(p->id), y);
        else if (p) drawPart(*p, y);
        else if (picked_.size() == 1 && sheet_.wire(*picked_.begin()) >= 0) drawWireInfo(sheet_.wires[static_cast<size_t>(sheet_.wire(*picked_.begin()))], y);
        else if (!picked_.empty()) drawMany(y);
        else drawCircuit(y);
    });
}

// What may be longer than the panel is high: from y to its end. (paint moves y on.)
void Lab::drawScrolled(float& y, const std::function<void(const Box&)>& paint) {
    const float top = y;
    const Box   r   = {side_.left + 1.0f, top - 4.0f, side_.right, side_.bottom};
    clip(r);
    y -= sideScroll_;
    paint(r);
    unclip();
    sideMost_   = std::max(0.0f, y + sideScroll_ + 14.0f - side_.bottom);
    sideScroll_ = std::clamp(sideScroll_, 0.0f, sideMost_);
    if (sideMost_ > 0.0f) {
        const float full = side_.bottom - top, part = full * full / (full + sideMost_), at = top + (full - part) * sideScroll_ / sideMost_;
        round(boxOf(side_.right - 5.5f, at, 3.0f, part), 1.5f, hex(theme::kInk, 0.18f));
    }
}

// Its name, what it is, and what can be done with it as a whole.
void Lab::drawHead(const ckt::Part& p, float& y) {
    const int  id    = p.id;
    const bool words = p.is == ckt::Is::Label || p.is == ckt::Is::Note || p.is == ckt::Is::Ground;
    float      right = sideX_ + sideW_ + 5.0f;
    link(right, y + 1.0f, {wSide, 1, 0}, L"Delete", [this] { erasePicked(); }, L"Takes it off the sheet, with the wires that then lead nowhere.", L"Del");
    link(right, y + 1.0f, {wSide, 2, 0}, L"Duplicate", [this] { twin(); }, L"One more like it, beside it.", L"Ctrl+D");
    link(right, y + 1.0f, {wSide, 3, 0}, L"Mirror", [this] { mirrorPicked(); }, L"Left becomes right. The wires follow.", L"X");
    link(right, y + 1.0f, {wSide, 4, 0}, L"Turn", [this] { turnPicked(1); }, L"A quarter turn to the right. The wires follow.", L"R  \u00B7  Shift+R: to the left");
    if (words) {
        write(fromUtf8(p.kind().name), boxOf(sideX_, y, sideW_, 22.0f), kFontHeading, hex(theme::kText));
    } else {
        line({sideX_ - 6.0f, y, std::max(sideX_ + 60.0f, right - 6.0f), y + 23.0f}, {wName, id, 0}, fromUtf8(p.name), kFontHeading, hex(theme::kText),
             [this, id](const std::wstring& t) {
                 const int i = sheet_.part(id);
                 if (i < 0 || toUtf8(t) == sheet_.parts[static_cast<size_t>(i)].name) return true;
                 before(L"the name");
                 if (sheet_.rename(id, toUtf8(t))) return values(), true;
                 undo_.pop_back();
                 a_.showNotice(L"Another part has that name, or it is none: letters, digits and _", true);
                 return false;
             },
             L"Its name: click to write another.");
    }
    y += 24.0f;
    if (!words) write(fromUtf8(p.kind().name), boxOf(sideX_, y, sideW_, 18.0f), kFontBody, hex(theme::kMuted)), y += 18.0f;
    y += 6.0f;
}

void Lab::drawPart(const ckt::Part& p, float& y) {
    const int  live = livePart(p.id), id = p.id;
    const bool board = ckt::isBoard(p.is);
    if (!board) drawHead(p, y);
    if (p.is == ckt::Is::Label || p.is == ckt::Is::Note) {
        line(boxOf(sideX_, y, sideW_, 26.0f), {wText, id, 0}, fromUtf8(p.text), kFontBody, hex(theme::kText), [this, id](const std::wstring& t) {
            const int i = sheet_.part(id);
            if (i < 0) return true;
            before(L"its words", "text" + std::to_string(id));
            sheet_.parts[static_cast<size_t>(i)].text = toUtf8(t);
            return changed(), true;
        });
        edge(boxOf(sideX_, y, sideW_, 26.0f), 4.0f, hex(theme::kLine));
        y += 36.0f;
    }
    const ckt::Device* d      = live >= 0 ? live_.device(live) : nullptr;
    const bool         ruined = d && d->burnt;
    if (ruined) {  // what became of it
        const float top = y;
        const std::vector<std::wstring> lines = a_.wrapText(fromUtf8(d->fault), sideW_ - 24.0f, kFontBody);
        const Box   r   = boxOf(sideX_, y, sideW_, 26.0f + 17.0f * static_cast<float>(lines.size()) + 34.0f);
        round(r, 7.0f, hex(theme::kBad, 0.10f)), edge(r, 7.0f, hex(theme::kBad, 0.6f));
        write(L"Destroyed", boxOf(sideX_ + 12.0f, y + 6.0f, sideW_, 18.0f), kFontKey, hex(theme::kBad));
        y += 25.0f;
        for (const std::wstring& l : lines) write(l, boxOf(sideX_ + 12.0f, y, sideW_, 17.0f), kFontBody, hex(theme::kText)), y += 17.0f;
        button(boxOf(sideX_ + 12.0f, y + 4.0f, 118.0f, 26.0f), {wSide, 5, 0}, L"Put in a new one", false, [this, id] { live_.replace(id), reviewAt_ = 0.0; }, L"The same part, whole again. If nothing else changes, it will go the same way.");
        y = top + (r.bottom - r.top) + 10.0f;
    }
    // What the review says about it.
    for (size_t i = 0; i < findings_.size(); ++i)
        if (findings_[i].part == id && !(ruined && findings_[i].renew && findings_[i].fix == ckt::Finding::Replace)) drawFinding(static_cast<int>(i), y);
    if (p.is == ckt::Is::Router) drawCell(p, y);
    if (p.is == ckt::Is::SdCard) drawCardFiles(p, live, y);
    drawFields(p, y);
    if (p.is == ckt::Is::Router) drawNet(p, y);
    if (p.is == ckt::Is::Camera) drawCameraButtons(p, y);
    if (p.is == ckt::Is::Resistor) drawBands(p, y);
    if (live >= 0 && live_.deviceOf(live) >= 0) {
        if (!board) drawReadings(p, live, y);
        drawLimits(live, y);
    }
    if (!board && p.is != ckt::Is::Camera) drawTraces(p, y);
    if (*p.kind().about && folding(2, L"ABOUT", y)) {
        y = paragraph(fromUtf8(p.kind().about), sideX_, y, sideW_, kFontSmall, hex(theme::kMuted)) + 4.0f;
        for (const ckt::Model& m : p.kind().models)
            if (p.model == m.name && *m.about) y = paragraph(fromUtf8(std::string(m.name) + ": " + m.about), sideX_, y + 2.0f, sideW_, kFontSmall, hex(theme::kFaint)) + 4.0f;
        if (p.is != ckt::Is::Label && p.is != ckt::Is::Note && p.kind().pins.size() > 2 && !board) {
            std::wstring pins = L"Pins: ";
            for (size_t i = 0; i < p.kind().pins.size(); ++i) pins += (i ? L", " : L"") + fromUtf8(p.kind().pins[i].name);
            y = paragraph(pins, sideX_, y + 2.0f, sideW_, kFontSmall, hex(theme::kFaint)) + 4.0f;
        }
    }
}

void Lab::drawFields(const ckt::Part& p, float& y) {
    const ckt::Kind& k = p.kind();
    if (k.fields.empty()) return;
    const int id = p.id;
    if (!k.models.empty()) {  // which component it stands for
        const std::wstring shown = p.model.empty() ? L"My own values" : fromUtf8(p.model);
        const Box          r     = boxOf(sideX_, y, sideW_, 27.0f);
        const Id           me{wModel, id, 0};
        Hot&               h = hot(r, me, [this, id, r, is = p.is, model = p.model] {
            std::vector<Item> m;
            for (const ckt::Model& q : ckt::kindOf(is).models)
                m.push_back({fromUtf8(q.name), L"", [this, id, name = std::string(q.name)] { setModel(id, name); }, model == q.name, false, fromUtf8(q.about)});
            openMenu(r, std::max(r.right - r.left, 240.0f), std::move(m));
        });
        h.title = L"Component", h.tip = L"Real components with the numbers from their data sheets. Change a value, and it is one of your own.";
        round(r, 5.0f, hex(over(me) ? theme::kBtnHot : theme::kField)), edge(r, 5.0f, hex(over(me) ? theme::kBtnEdgeHot : theme::kLine));
        write(cut(shown, sideW_ - 40.0f, kFontBody), {r.left + 10.0f, r.top, r.right, r.bottom}, kFontBody, hex(theme::kText));
        drawIcon(Icon::Down, r.right - 14.0f, 0.5f * (r.top + r.bottom), hex(theme::kMuted));
        y += 34.0f;
    }
    float longest = 0.0f;
    for (const ckt::Field& f : k.fields)
        if (f.main || !folded_[0]) longest = std::max(longest, widthOf(fromUtf8(f.label), kFontBody));
    dialLabel_ = std::clamp((longest + 20.0f) / sideW_, 0.36f, std::max(0.52f, 0.73f - 38.0f / sideW_));  // (at least 38 are left for the slider)
    auto show = [&](size_t i) {
        const ckt::Field& f = k.fields[i];
        const int         field = static_cast<int>(i);
        if (!matters(p, f)) return;
        if (f.scale == ckt::sChoice) return drawChoice(p, field, y);
        Dial d;
        d.id    = {wDial, id, field};
        d.field = f;
        d.value = p.v[i];
        d.usual = f.start;
        for (const ckt::Model& m : k.models)
            if (p.model == m.name)
                for (const auto& q : m.values)
                    if (std::strcmp(q.first, f.key) == 0) d.usual = q.second;
        d.sold = soldInSteps(p, field);
        d.set  = [this, id, field](double v) { setField(id, field, v); };
        dial(d, y);
    };
    bool more = false;
    for (size_t i = 0; i < k.fields.size(); ++i)
        if (k.fields[i].main) show(i);
        else more = true;
    y += 6.0f;
    if (!more) return;
    if (folding(0, L"ALL VALUES", y)) {
        for (size_t i = 0; i < k.fields.size(); ++i)
            if (!k.fields[i].main) show(i);
        y += 6.0f;
    }
}

// One of a few names: side by side if there is room, else from a menu.
void Lab::drawChoice(const ckt::Part& p, int field, float& y) {
    const ckt::Field&              f     = p.kind().fields[static_cast<size_t>(field)];
    const std::vector<std::string> names = choicesOf(f);
    const int                      id    = p.id, now = std::clamp(static_cast<int>(p.v[static_cast<size_t>(field)]), 0, static_cast<int>(names.size()) - 1);
    const float                    x0    = sideX_ + (dialLabel_ - 0.03f) * sideW_;
    write(fromUtf8(f.label), boxOf(sideX_, y, x0 - sideX_, 26.0f), kFontBody, hex(theme::kMuted));
    float wide = 0.0f;
    for (const std::string& n : names) wide += widthOf(fromUtf8(n), kFontSmall) + 20.0f;
    if (wide <= sideX_ + sideW_ - x0 && names.size() < 5) {
        float x = x0;
        for (size_t i = 0; i < names.size(); ++i)
            x += chip(x, y + 2.0f, {wChoice, id * 64 + field, static_cast<int>(i)}, fromUtf8(names[i]), static_cast<int>(i) == now, [this, id, field, i] { setField(id, field, static_cast<double>(i)); }, fromUtf8(f.about).c_str()) + 4.0f;
    } else {
        const Box r = {x0, y + 1.0f, sideX_ + sideW_, y + 25.0f};
        const Id  me{wChoice, id * 64 + field, -1};
        Hot&      h = hot(r, me, [this, id, field, names, now, r] {
            std::vector<Item> m;
            for (size_t i = 0; i < names.size(); ++i) m.push_back({fromUtf8(names[i]), L"", [this, id, field, i] { setField(id, field, static_cast<double>(i)); }, static_cast<int>(i) == now});
            openMenu(r, r.right - r.left, std::move(m));
        });
        h.title = fromUtf8(f.label), h.tip = fromUtf8(f.about);
        round(r, 5.0f, hex(over(me) ? theme::kBtnHot : theme::kField)), edge(r, 5.0f, hex(over(me) ? theme::kBtnEdgeHot : theme::kLine));
        write(cut(fromUtf8(names[static_cast<size_t>(now)]), r.right - r.left - 34.0f, kFontBody), {r.left + 9.0f, r.top, r.right, r.bottom}, kFontBody, hex(theme::kText));
        drawIcon(Icon::Down, r.right - 13.0f, 0.5f * (r.top + r.bottom), hex(theme::kMuted));
    }
    y += 27.0f;
}

// A resistor as one holds it in the hand, with the rings that say its value.
void Lab::drawBands(const ckt::Part& p, float& y) {
    static const struct {
        uint32_t       rgb;
        const wchar_t* name;
    } kRings[12] = {{0x17191C, L"black"}, {0x8A5A2B, L"brown"}, {0xD9352B, L"red"}, {0xF08A24, L"orange"}, {0xF2D024, L"yellow"}, {0x2E9E4B, L"green"}, {0x2E67D1, L"blue"}, {0x8E4EC6, L"violet"}, {0x8A929B, L"grey"}, {0xF4F6F8, L"white"},
                    {0xC9A227, L"gold"}, {0xBFC5CC, L"silver"}};
    const double ohms = p.get("ohms"), tol = p.get("tol");
    if (!(ohms >= 0.1) || ohms > 9.95e10) return;
    int    power = static_cast<int>(std::floor(std::log10(ohms) + 1e-9)) - 1;
    int    two   = static_cast<int>(std::lround(ohms / std::pow(10.0, power)));
    if (two >= 100) two /= 10, ++power;
    const bool exact = std::fabs(two * std::pow(10.0, power) - ohms) < 0.006 * ohms;
    if (power < -2 || !exact) return;
    const int   rings[4] = {two / 10, two % 10, power == -1 ? 10 : power == -2 ? 11 : power, tol <= 1.01 ? 1 : tol <= 2.01 ? 2 : tol <= 5.01 ? 10 : 11};
    const float x = sideX_, w = 92.0f, cy = y + 13.0f;
    stroke(x, cy, x + w, cy, hex(theme::kMuted), 1.6f);
    round({x + 14.0f, cy - 8.0f, x + w - 14.0f, cy + 8.0f}, 7.0f, hex(tol <= 2.01 ? 0x8FB4CE : 0xDCC39A));
    std::wstring names;
    for (int i = 0; i < 4; ++i) {
        const float at = x + (i < 3 ? 24.0f + 11.0f * static_cast<float>(i) : 66.0f);
        fill({at, cy - 8.0f, at + 5.0f, cy + 8.0f}, hex(kRings[rings[i]].rgb));
        names += (i ? L", " : L"") + std::wstring(kRings[rings[i]].name);
    }
    write(cut(names, sideW_ - w - 10.0f, kFontSmall), {x + w + 10.0f, y, sideX_ + sideW_, y + 26.0f}, kFontSmall, hex(theme::kMuted));
    y += 32.0f;
}

// ---- What it measures ----------------------------------------------------------------------------------------------------------
// What else there is to tell of a part: how fast it turns, how hot it is, what its shape makes of it.
std::vector<std::pair<std::wstring, std::wstring>> Lab::seenOf(const ckt::Part& p, int live) const {
    using ckt::Is;
    auto oneLine = [](const std::string& s) {  // what a module says, with commas instead of new lines
        std::wstring t = fromUtf8(s);
        for (size_t at = t.find(L'\n'); at != std::wstring::npos; at = t.find(L'\n')) t.replace(at, 1, L", ");
        return t;
    };
    std::vector<std::pair<std::wstring, std::wstring>> t;
    const ckt::Device* d = live_.device(live);
    if (!d) return t;
    auto say = [&](const wchar_t* what, std::wstring value) {
        if (value.size() > 1 && value[0] == L'-' && value[1] >= L'0' && value[1] <= L'9') {  // a real minus, and none before what rounds to nothing
            const std::wstring number = value.substr(1, value.find_first_not_of(L"0123456789.", 1) - 1);
            if (number.find_first_of(L"123456789") == std::wstring::npos) value.erase(0, 1);
            else value[0] = L'\u2212';
        }
        t.push_back({what, std::move(value)});
    };
    auto seen = [&](ckt::Seen s) { return d->seen(s); };
    auto share = [&](double v) { return wfmt(L"%.0f %%", 100.0 * v); };
    switch (p.is) {
        case Is::Npn:
        case Is::Pnp: {
            const double ib = live_.amps(live, 1), ic = live_.amps(live, 0), ce = std::fabs(live_.volts(live, 0) - live_.volts(live, 2)), be = live_.volts(live, 1) - live_.volts(live, 2);
            say(L"Base", labValue(ib, "A") + L", " + labValue(be, "V"));
            if (std::fabs(ic) < 1e-6) say(L"State", L"blocks");
            else if (ce < 0.3) say(L"State", L"switched through");
            else say(L"Current gain now", wfmt(L"%.0f", ic / ib));
            break;
        }
        case Is::Nmos:
        case Is::Pmos: {
            const double gs = live_.volts(live, 1) - live_.volts(live, 2), ds = std::fabs(live_.volts(live, 0) - live_.volts(live, 2)), id = std::fabs(live_.amps(live, 0));
            say(L"Gate", labValue(gs, "V"));
            say(L"Drain to source", id < 1e-6 ? L"blocks" : labValue(ds / id, ckt::kOhm));
            break;
        }
        case Is::Motor: say(L"Speed", wfmt(L"%.0f rpm", seen(ckt::kSpeedRpm))); break;
        case Is::Servo: say(L"Angle", wfmt(L"%+.1f" U_DEG, seen(ckt::kAngle) * 180.0 / kPi)); break;
        case Is::Keypad: say(L"Its keys", d->words().empty() ? L"all up" : fromUtf8(d->words())); break;
        case Is::Encoder: say(L"Turned", fromUtf8(d->words())), say(L"Its middle", seen(ckt::kClosed) > 0.5 ? L"pressed" : L"up"); break;
        case Is::Joystick:
            for (int pin : {2, 3}) say(pin == 2 ? L"VRx, against GND" : L"VRy, against GND", labValue(live_.volts(live, pin) - live_.volts(live, 0), "V"));
            say(L"Its button", seen(ckt::kClosed) > 0.5 ? L"pressed" : L"up");
            break;
        case Is::Pir: say(L"State", d->words().empty() ? L"no power" : fromUtf8(d->words())); break;
        case Is::Remote:
        case Is::Infrared: {  // "sends CH+: NEC, address 0x00, command 0x47": what a program wants to know of it has rows of its own
            std::wstring all = fromUtf8(d->words());
            const size_t device = all.find(L", address "), key = all.find(L", command "), colon = all.find(L": ");
            if (key != std::wstring::npos && device != std::wstring::npos) {
                const bool   down = all.rfind(L", held down") != std::wstring::npos;
                const size_t first = all.find(L' ') + 1, from = colon < device ? colon + 2 : first;
                if (colon < device) say(all[3] == L'd' ? L"Sends" : L"Sent", all.substr(first, colon - first));
                say(p.is == Is::Remote ? L"Language" : L"Heard", all.substr(from, device - from) + (down ? L", held down" : L""));
                say(L"Address", all.substr(device + 10, key - device - 10)), say(L"Command", all.substr(key + 10, all.find(L',', key + 10) - key - 10));
            } else if (const size_t comma = all.find(L", here it needs "); comma != std::wstring::npos) {
                say(L"State", L"the light is too weak"), say(L"It gets", all.substr(colon + 2, comma - colon - 2) + L" mW/m\u00B2"), say(L"It needs", all.substr(comma + 16));
            } else if (const size_t of = all.find(L" of no language"); of != std::wstring::npos) {
                say(L"Heard", all.substr(6, of - 6)), say(L"Language", L"none that it knows");
            } else {
                say(L"State", all.empty() ? L"no power" : all);
            }
            break;
        }
        case Is::GearStepper:
        case Is::Stepper: {
            const double lost = seen(ckt::kLevel);
            say(L"Its shaft", oneLine(d->words().substr(0, d->words().find('\n')))), say(L"Speed", wfmt(L"%.1f rpm", seen(ckt::kSpeedRpm)));
            say(L"Steps lost", lost == 0.0 ? L"none" : wfmt(L"%.0f", std::fabs(lost))), say(L"Its windings", wfmt(L"%.0f " U_DEG L"C", d->celsius()));
            break;
        }
        case Is::Uln2003: {
            std::wstring lit;
            for (int k = 0; k < 4; ++k) lit += d->share(6 + k) > 0.3 ? std::wstring(1, L"ABCD"[k]) : std::wstring(1, L'\u2013');
            say(L"Its lights", lit), say(L"The chip", wfmt(L"%.0f " U_DEG L"C", d->celsius()));
            break;
        }
        case Is::A4988: say(L"State", oneLine(d->words())), say(L"The chip", wfmt(L"%.0f " U_DEG L"C", d->celsius())); break;
        case Is::Battery: say(L"Charge", share(seen(ckt::kCharge))); break;
        case Is::Led:
        case Is::Lamp: say(L"Brightness", share(live_.seenLight(live))); break;
        case Is::Rgb: {
            double       light[3];
            std::wstring each, gone;
            for (int k = 0; k < 3; ++k) {
                light[k] = live_.seenColour(live, k), each += (k ? L", " : L"") + share(light[k]);
                if (static_cast<int>(seen(ckt::kLost)) >> k & 1) gone += (gone.empty() ? L"" : L", ") + fromUtf8(ckt::kCrystals[k].name);
            }
            const ckt::Mix m = ckt::mixOf(light[0] * p.get("lr"), light[1] * p.get("lg"), light[2] * p.get("lb"));
            say(L"Its light", fromUtf8(m.name) + (m.candela > 1e-6 ? L", " + labValue(m.candela, "cd") : L""));
            say(L"Red, green, blue", each);
            if (!gone.empty()) say(L"Burnt out", gone);
            break;
        }
        case Is::Relay: say(L"Contact", seen(ckt::kClosed) > 0.99 ? L"pulled in" : seen(ckt::kClosed) < 0.01 ? L"at rest" : L"moving"); break;
        case Is::Thermistor:
        case Is::Photoresistor: say(L"Resistance", labValue(seen(ckt::kResistance), ckt::kOhm)); break;
        case Is::Inductor: say(L"Inductance now", labValue(seen(ckt::kInductance), "H")); break;
        case Is::Coil: say(L"Inductance", labValue(seen(ckt::kInductance), "H")), say(L"Resistance", labValue(seen(ckt::kResistance), ckt::kOhm)); break;
        case Is::Wire: say(L"Resistance", labValue(seen(ckt::kResistance), ckt::kOhm)), say(L"Inductance", labValue(seen(ckt::kInductance), "H")); break;
        case Is::CoilPair: say(L"Coupling k", wfmt(L"%.4f", seen(ckt::kCoupling))), say(L"Inductance of coil 1", labValue(seen(ckt::kInductance), "H")); break;
        case Is::Plates: say(L"Capacitance", labValue(seen(ckt::kCapacitance), "F")); break;
        case Is::Line: say(L"A wave takes", labValue(p.get("metres") / (2.99792458e8 * p.get("speed") / 100.0), "s")); break;
        case Is::Timer:
        case Is::Not:
        case Is::Schmitt:
        case Is::And:
        case Is::Or:
        case Is::Nand:
        case Is::Nor:
        case Is::Xor:
        case Is::FlipFlop: say(p.is == Is::FlipFlop ? L"Q" : L"Output", seen(ckt::kLevel) > 0.5 ? L"high" : L"low"); break;
        case Is::Regulator: say(L"State", seen(ckt::kLevel) > 0.5 ? L"regulates" : L"too hot, and off"); break;
        case Is::Adc: say(L"Last measured", wfmt(L"%.0f of 1023", seen(ckt::kLevel))); break;
        case Is::Pendulum: {
            auto turn = [](double a) { return a * 180.0 / kPi - 360.0 * std::round(a / (2.0 * kPi)); };
            say(L"Upper arm", wfmt(L"%+.1f" U_DEG, turn(seen(ckt::kAngle)))), say(L"Its motor", wfmt(L"%+.1f N m", seen(ckt::kTorque1)));
            say(L"Lower arm", wfmt(L"%+.1f" U_DEG, turn(seen(ckt::kAngle2)))), say(L"Its motor", wfmt(L"%+.1f N m", seen(ckt::kTorque2)));
            say(L"Upright", seen(ckt::kUpright) > 0.0 ? wfmt(L"for %.1f s", seen(ckt::kUpright)) : L"no");
            break;
        }
        case Is::Camera: {
            const ckt::Camera* const   cam = dynamic_cast<const ckt::Camera*>(d);
            const ckt::Camera::Use&    use = cam->use;
            const bool                 now = use.at >= 0.0 && live_.time() - use.at < 1.5;
            say(L"Its ribbon", cam->joined ? L"leads to a computer" : L"leads nowhere");
            say(L"The program gets", now ? wfmt(L"%d \u00D7 %d", use.w, use.h) : L"nothing at the moment");
            if (!now) break;
            say(L"Exposure", labValue(use.exposure, "s", 3)), say(L"Gain", wfmt(L"%.2f \u00D7", use.gain));
            say(L"Of all that it sees", share(static_cast<double>(use.wide) * use.high / (static_cast<double>(cam->sensor().w) * cam->sensor().h)));
            break;
        }
        case Is::Oled: say(L"Display", seen(ckt::kGlow) > 0.0 ? L"on" : L"off"); break;
        case Is::TextLcd:
        case Is::Lcd16:
            if (const ckt::TextPanel* const glass = dynamic_cast<const ckt::TextPanel*>(d); glass && dynamic_cast<const ckt::Listener*>(d)->ready()) {
                const ckt::TextPanel::Contrast c = glass->contrast();
                say(L"Between VDD and V0", labValue(c.volts, "V", 3)), say(L"Best read at", labValue(c.best, "V", 3));
            }
            if (p.is == Is::TextLcd) say(L"Light behind it", seen(ckt::kGlow) > 0.5 ? L"on" : L"off");
            else if (!d->fault.empty() && !d->burnt) say(L"Light behind it", L"burnt out");
            else say(L"Light behind it", live_.seenLight(live) > 1e-3 ? labValue(live_.seenLight(live) * p.get("amps"), "A", 3) + L" of " + labValue(p.get("amps"), "A", 3, true) : std::wstring(L"off"));
            break;
        case Is::Motion: say(L"State", d->words().empty() ? L"measures" : L"asleep: a program must wake it"); break;
        case Is::Clock: say(L"Its time", oneLine(d->words())); break;
        case Is::Volts16: say(L"Last measured", d->words().empty() ? L"nothing yet" : oneLine(d->words())); break;
        case Is::Power: say(L"It measures", oneLine(d->words())); break;
        case Is::Gps:
            if (d->words().empty()) say(L"State", L"looks for satellites");
            else say(L"It is at", oneLine(d->words()));
            break;
        case Is::Damp: say(L"Last measured", d->words().empty() ? L"nothing yet" : oneLine(d->words())); break;
        case Is::Dallas: say(L"Its number", fromUtf8(d->words())); break;
        case Is::Tft: say(L"Light behind it", seen(ckt::kGlow) > 0.5 ? L"on" : L"off"); break;
        case Is::SdCard:
            if (ckt::CardLook c; ckt::lookAtCard(d, c)) say(L"Blocks read", std::to_wstring(c.blocksRead)), say(L"Blocks written", std::to_wstring(c.blocksWritten));
            break;
        case Is::Digits8:
        case Is::Digits4: say(L"It shows", seen(ckt::kGlow) > 0.5 ? fromUtf8(d->screen()->words) : L"nothing: a program must wake it"); break;
        case Is::Matrix:
        case Is::Banner: say(L"State", seen(ckt::kGlow) > 0.5 ? L"awake" : L"asleep: a program must wake it"); break;
        case Is::Strip:
        case Is::Ring:
        case Is::Square: say(L"Brightness", share(seen(ckt::kGlow) * seen(ckt::kGlow))); break;
        case Is::Dac12: say(L"Its number", fromUtf8(d->words()) + L" of 4095"); break;
        case Is::Servos16: say(L"Its pulses", fromUtf8(d->words())); break;
        case Is::Expander: {
            std::wstring bits;
            for (int k = 7; k >= 0; --k) bits += static_cast<int>(seen(ckt::kLevel)) >> k & 1 ? L'1' : L'0';
            say(L"P7 to P0", bits);
            break;
        }
        default: break;
    }
    const double hot = d->celsius();
    if (ckt::isModule(p.is))
        if (const int a = ckt::addressOf(d); a >= 0) say(L"Address on the bus", fromUtf8(ckt::addressText(a)));
    if (std::fabs(hot - d->ambient) > 0.3 && !ckt::isBoard(p.is)) say(p.is == Is::Lamp ? L"Its wire" : L"Temperature", labValue(hot, ckt::kCelsius, 3));
    return t;
}

std::wstring Lab::seenText(const ckt::Part& p, int live) const {
    std::wstring t;
    for (const auto& s : seenOf(p, live)) t += (t.empty() ? L"" : L"   ") + s.first + L" " + s.second;
    return t;
}

void Lab::drawReadings(const ckt::Part& p, int live, float& y) {
    if (!folding(1, L"READINGS", y)) return;
    if (p.is == ckt::Is::Camera || p.kind().pins.empty()) {  // (no voltages that would say something)
        int k = 0;
        for (const auto& s : seenOf(p, live)) {
            write(s.first, boxOf(sideX_, y, sideW_, 19.0f), kFontBody, hex(theme::kMuted));
            write(steady({wReading, p.id, 100 + k}, [&] { return s.second; }), boxOf(sideX_, y, sideW_, 19.0f), kFontValue, hex(theme::kText));
            y += 19.0f, ++k;
        }
        y += 8.0f;
        return;
    }
    const float c1 = sideX_ + 0.55f * sideW_, c2 = sideX_ + 0.78f * sideW_, c3 = sideX_ + sideW_;
    int         a = 0, b = 0;
    ckt::mainPins(p, a, b);
    const std::vector<ckt::Pin>& pins = p.kind().pins;
    write(L"now", {c1 - 90.0f, y - 26.0f, c1, y - 8.0f}, kFontSmallRight, hex(theme::kFaint));
    write(L"mean", {c2 - 90.0f, y - 26.0f, c2, y - 8.0f}, kFontSmallRight, hex(theme::kFaint));
    write(L"RMS", {c3 - 90.0f, y - 26.0f, c3, y - 8.0f}, kFontSmallRight, hex(theme::kFaint));
    auto row = [&](int k, const std::wstring& label, double now, double mean, double rms, const char* unit) {
        write(label, boxOf(sideX_, y, sideW_, 19.0f), kFontBody, hex(theme::kMuted));
        const double values3[3] = {now, mean, rms};
        const float  at[3]      = {c1, c2, c3};
        for (int i = 0; i < 3; ++i)
            if (!std::isnan(values3[i])) write(steady({wReading, p.id * 8 + k, i}, [&] { return labValue(values3[i], unit); }), {at[i] - 90.0f, y, at[i], y + 19.0f}, i ? kFontSmallRight : kFontValue, hex(i ? theme::kMuted : theme::kText));
        y += 19.0f;
    };
    const ckt::Live::Means m     = live_.meter(live);
    const double           none  = std::nan("");
    const bool             named = pins.size() > 2 || std::strcmp(pins[static_cast<size_t>(a)].name, "1") != 0;
    const double watts = noughted(live_.watts(live), "W", m.rmsVolts * m.rmsAmps);
    std::wstring           volts = L"Voltage";
    if (named) {  // (in a narrow window its unit must do to say that it is a voltage)
        const std::wstring between = fromUtf8(std::string(pins[static_cast<size_t>(a)].name) + "\xE2\x80\x93" + pins[static_cast<size_t>(b)].name);
        volts = widthOf(L"Voltage " + between, kFontBody) + 66.0f > c1 - sideX_ ? between : L"Voltage " + between;
    }
    row(0, volts, noughted(live_.across(live), "V", m.rmsVolts), noughted(m.volts, "V", m.rmsVolts), m.rmsVolts, "V");
    row(1, p.is == ckt::Is::Rgb ? L"Current, all three" : L"Current", noughted(live_.through(live), "A", m.rmsAmps), noughted(m.amps, "A", m.rmsAmps), m.rmsAmps, "A");
    row(2, watts < 0.0 || m.watts < 0.0 ? L"Power (gives: " U_MINUS L")" : L"Power", watts, noughted(m.watts, "W", m.rmsVolts * m.rmsAmps), none, "W");
    int k = 3;
    for (const auto& s : seenOf(p, live)) {
        write(s.first, boxOf(sideX_, y, sideW_, 19.0f), kFontBody, hex(theme::kMuted));
        write(steady({wReading, p.id, 100 + k}, [&] { return s.second; }), boxOf(sideX_, y, sideW_, 19.0f), kFontValue, hex(theme::kText));
        y += 19.0f, ++k;
    }
    y += 8.0f;
}

void Lab::drawLimits(int live, float& y) {
    const std::vector<ckt::Limit> all = live_.limits(live);
    if (all.empty()) return;
    section(L"HOW NEAR TO ITS LIMITS", y);
    for (size_t i = 0; i < all.size(); ++i) {
        const ckt::Limit& l     = all[i];
        // Heat and currents harm by what they are on average; a voltage or a pin at once.
        const double      now   = l.slow ? l.mean : std::max(l.now, 0.0), share = l.allowed > 0.0 ? now / l.allowed : 0.0, most = l.allowed > 0.0 ? l.most / l.allowed : 0.0;
        const uint32_t    c     = share > 1.0 ? theme::kBad : share > 0.7 ? theme::kWarn : theme::kAccent;
        write(fromUtf8(l.what) + (l.slow ? L", on average" : L""), boxOf(sideX_, y, sideW_, 17.0f), kFontBody, hex(theme::kMuted));
        write(steady({wLimit, sideFor_, static_cast<int>(i)}, [&] { return labValue(noughted(now, l.unit, 1e-3 * l.allowed), l.unit) + L" of " + labValue(l.allowed, l.unit, 3, true) + (share > 1.0 ? L"  too much" : L""); }), boxOf(sideX_, y, sideW_, 17.0f), kFontSmallRight, hex(share > 1.0 ? theme::kBad : theme::kText));
        const Box bar = boxOf(sideX_, y + 18.0f, sideW_, 5.0f);
        round(bar, 2.5f, hex(theme::kTrack));
        const float w = sideW_ * static_cast<float>(std::clamp(share, 0.0, 1.0));
        if (w > 1.0f) round(boxOf(sideX_, y + 18.0f, std::max(w, 5.0f), 5.0f), 2.5f, hex(c));
        const float at = sideX_ + sideW_ * static_cast<float>(std::clamp(most, 0.0, 1.0));  // the most so far
        if (most > share + 0.02) fill({at - 1.0f, y + 16.5f, at + 1.0f, y + 24.5f}, hex(most > 1.0 ? theme::kBad : theme::kText, 0.7f));
        y += 30.0f;
    }
    y += 2.0f;
}

void Lab::drawTraces(const ckt::Part& p, float& y) {
    const bool device = p.is != ckt::Is::Ground && p.is != ckt::Is::Label && p.is != ckt::Is::Note && p.is != ckt::Is::Probe && !p.kind().pins.empty();
    if (!device && p.is != ckt::Is::Probe) return;
    section(L"ON THE SCOPE", y);
    const struct {
        int            bit;
        const wchar_t *name, *tip;
    } kWhat[3] = {{ckt::kTraceVolts, L"Voltage", L"Draws its voltage on the scope."}, {ckt::kTraceAmps, L"Current", L"Draws its current on the scope."}, {ckt::kTraceWatts, L"Power", L"Draws the power that it takes on the scope."}};
    float x = sideX_;
    for (const auto& w : kWhat) {
        if (!device && w.bit != ckt::kTraceVolts) break;
        const bool on = (p.trace & w.bit) != 0;
        const float from = x;
        x += chip(x, y, {wTrace, p.id, w.bit}, std::wstring(on ? L"    " : L"") + w.name, on, [this, id = p.id, bit = w.bit] { setTrace(id, bit); }, w.tip) + 6.0f;
        if (!on) continue;
        for (size_t i = 0; i < live_.channels().size(); ++i)
            if (live_.channels()[i].part == p.id && live_.channels()[i].what == w.bit) a_.disc({from + 12.0f, y + 11.0f}, 4.0f, traceColour(static_cast<int>(i)));
    }
    y += 32.0f;
}

// ---- A wire, several things, nothing -------------------------------------------------------------------------------------------------
void Lab::drawWireInfo(const ckt::Wire& w, float& y) {
    const int i = liveWire(w.id);
    float     right = sideX_ + sideW_ + 5.0f;
    link(right, y + 1.0f, {wSide, 1, 0}, L"Delete", [this] { erasePicked(); }, L"Takes this wire away.", L"Del");
    write(L"Wire", boxOf(sideX_, y, sideW_, 22.0f), kFontHeading, hex(theme::kText));
    y += 26.0f;
    if (i < 0) return;
    const int net = live_.nets().wires[static_cast<size_t>(i)];
    write(L"Net " + fromUtf8(live_.nets().names[static_cast<size_t>(net)]), boxOf(sideX_, y, sideW_, 18.0f), kFontBody, hex(theme::kMuted));
    y += 26.0f;
    section(L"READINGS", y);
    auto row = [&](int k, const wchar_t* label, const std::function<std::wstring()>& make) {
        write(label, boxOf(sideX_, y, sideW_, 19.0f), kFontBody, hex(theme::kMuted));
        write(steady({wReading, w.id * 8 + k, 20}, make), boxOf(sideX_, y, sideW_, 19.0f), kFontValue, hex(theme::kText));
        y += 19.0f;
    };
    row(0, L"Voltage to ground", [&] { return labValue(live_.net(net), "V"); });
    row(1, L"Current in this wire", [&] { return labValue(std::fabs(live_.wireAmps(i)), "A"); });
    row(2, L"Length, as drawn", [&] { return labValue(ckt::Sheet::length(w) * 2.54e-3, "m"); });
    y += 8.0f;
    float x = sideX_;
    chip(x, y, {wSide, 7, 0}, L"Voltage on the scope", false, [this, at = w.pts[w.pts.size() / 2]] {
        if (!roomForOne()) return;
        before(L"a probe");
        ckt::Part p = ckt::makePart(ckt::Is::Probe, at);
        p.trace     = ckt::kTraceVolts;
        picked_     = {sheet_.parts[static_cast<size_t>(sheet_.add(p))].id};
        changed();
    }, L"Puts a probe on it: its voltage then shows on the scope.");
    y += 36.0f;
    // What this net joins: a way to check a drawing.
    section(L"IT CONNECTS", y);
    int shown = 0;
    for (size_t k = 0; k < live_.sheet().parts.size(); ++k) {
        const ckt::Part& p = live_.sheet().parts[k];
        if (p.is == ckt::Is::Label || p.is == ckt::Is::Note || p.is == ckt::Is::Probe || p.is == ckt::Is::Ground) continue;
        for (size_t j = 0; j < p.kind().pins.size(); ++j) {
            if (live_.nets().pins[k][j] != net || live_.nets().loose[k][j]) continue;
            const Id  id{wPart, p.id, static_cast<int>(j)};
            const Box r = boxOf(sideX_ - 6.0f, y, sideW_ + 12.0f, 21.0f);
            hot(r, id, [this, part = p.id] { picked_ = {part}, show(sheet_.part(part)); });
            if (over(id)) round(r, 5.0f, hex(theme::kInk, 0.05f));
            write(fromUtf8(p.name) + L"  " + fromUtf8(p.kind().pins[j].name), boxOf(sideX_, y, sideW_, 21.0f), kFontBody, hex(over(id) ? theme::kText : theme::kMuted));
            const double a = live_.amps(static_cast<int>(k), static_cast<int>(j));
            write(steady(id, [&] { return labValue(std::fabs(a), "A") + (std::fabs(a) < 1e-12 ? L"" : a > 0.0 ? L" in" : L" out"); }), boxOf(sideX_, y, sideW_, 21.0f), kFontSmallRight, hex(theme::kText));
            y += 21.0f;
            if (++shown >= 40) return;
        }
    }
    y += 4.0f;
    y = paragraph(L"What flows into a net flows out of it again: Kirchhoff\u2019s first law.", sideX_, y, sideW_, kFontSmall, hex(theme::kFaint));
}

void Lab::drawMany(float& y) {
    int    parts = 0, wires = 0;
    double watts = 0.0;
    for (int id : picked_) {
        if (sheet_.part(id) >= 0) ++parts, watts += live_.watts(livePart(id));
        else ++wires;
    }
    write(wfmt(L"%d part%ls, %d wire%ls", parts, parts == 1 ? L"" : L"s", wires, wires == 1 ? L"" : L"s"), boxOf(sideX_, y, sideW_, 22.0f), kFontHeading, hex(theme::kText));
    y += 34.0f;
    float x = sideX_;
    x += chip(x, y, {wSide, 11, 0}, L"Turn", false, [this] { turnPicked(1); }, L"All of it together, a quarter to the right.", L"R") + 6.0f;
    x += chip(x, y, {wSide, 12, 0}, L"Mirror", false, [this] { mirrorPicked(); }, L"All of it together.", L"X") + 6.0f;
    x += chip(x, y, {wSide, 13, 0}, L"Copy", false, [this] { twin(); }, L"The same once more. With Ctrl+C and Ctrl+V you can take it to another circuit, or into a message: it is text.", L"Ctrl+D") + 6.0f;
    chip(x, y, {wSide, 14, 0}, L"Delete", false, [this] { erasePicked(); }, L"Takes it all away.", L"Del");
    y += 38.0f;
    section(L"TOGETHER", y);
    write(watts < 0.0 ? L"They give" : L"They take", boxOf(sideX_, y, sideW_, 19.0f), kFontBody, hex(theme::kMuted));
    write(steady({wReading, -1, 0}, [&] { return labValue(std::fabs(watts), "W"); }), boxOf(sideX_, y, sideW_, 19.0f), kFontValue, hex(theme::kText));
    y += 32.0f;
    y = paragraph(L"Drag them: the wires to the rest follow. The arrow keys move them by one step.", sideX_, y, sideW_, kFontSmall, hex(theme::kFaint));
}

// One thing that the review found, with its remedy.
void Lab::drawFinding(int i, float& y) {
    const ckt::Finding& f  = findings_[static_cast<size_t>(i)];
    const uint32_t      c  = f.level == ckt::Finding::Problem ? theme::kBad : f.level == ckt::Finding::Warning ? theme::kWarn : theme::kAccent;
    const std::vector<std::wstring> text = a_.wrapText(fromUtf8(f.text), sideW_ - 34.0f, kFontKey), why = a_.wrapText(fromUtf8(f.why), sideW_ - 34.0f, kFontSmall);
    const float h = 14.0f + 17.0f * static_cast<float>(text.size()) + 15.5f * static_cast<float>(why.size()) + (f.offer.empty() ? 0.0f : 31.0f);
    const Box   r = boxOf(sideX_, y, sideW_, h);
    const Id    id{wFinding, i, 0};
    hot(r, id, [this, part = f.part, line = f.line] {
        if (!part || sheet_.part(part) < 0) return;
        picked_ = {part};
        show(sheet_.part(part));
        if (line > 0) boardTab_ = 0, watchCode(), code_.go({line - 1, 0}), showCaret();
    });
    round(r, 7.0f, hex(over(id) ? theme::kBtnHot : theme::kCard));
    edge(r, 7.0f, hex(c, 0.55f));
    a_.disc({r.left + 13.0f, r.top + 15.5f}, 4.0f, hex(c));
    float ty = y + 7.0f;
    for (const std::wstring& l : text) write(l, boxOf(sideX_ + 25.0f, ty, sideW_, 17.0f), kFontKey, hex(theme::kText)), ty += 17.0f;
    for (const std::wstring& l : why) write(l, boxOf(sideX_ + 25.0f, ty, sideW_, 15.5f), kFontSmall, hex(theme::kMuted)), ty += 15.5f;
    if (!f.offer.empty()) {
        const std::wstring offer = cut(fromUtf8(f.offer), sideW_ - 56.0f, kFontButton);
        button(boxOf(sideX_ + 24.0f, ty + 3.0f, widthOf(offer, kFontButton) + 22.0f, 25.0f), {wFinding, i, 1}, offer, false, [this, f] { mend(f); }, L"Changes the circuit so. Ctrl+Z takes it back.");
    }
    y += h + 7.0f;
}

void Lab::drawCircuit(float& y) {
    write(L"The circuit", boxOf(sideX_, y, sideW_, 22.0f), kFontHeading, hex(theme::kText));
    y += 27.0f;
    if (!sheet_.about.empty()) y = paragraph(fromUtf8(sheet_.about), sideX_, y, sideW_, kFontSmall, hex(theme::kMuted), 16.0f) + 8.0f;
    if (sheet_.parts.empty() && sheet_.wires.empty()) {  // nothing yet: how to begin
        section(L"HOW TO BEGIN", y);
        static const wchar_t* const kSteps[] = {
            L"Drag parts from the left onto the sheet, or press A and type a name: \u201C2N3904\u201D, \u201CArduino\u201D.",
            L"Drag from pin to pin: that is a wire. R turns a part, X mirrors it, and its wires follow.",
            L"Click a part to change its values here; Shift and the wheel over it turn its main value. Click a switch to work it.",
            L"Give the circuit a ground: that point counts as 0 V.",
            L"There is nothing to start: it runs while you build it, by the laws that a real one obeys."};
        int number = 0;
        for (const wchar_t* t : kSteps) {
            write(std::to_wstring(++number), boxOf(sideX_ + 2.0f, y, 20.0f, 16.0f), kFontKey, hex(theme::kAccent));
            y = paragraph(t, sideX_ + 22.0f, y, sideW_ - 22.0f, kFontSmall, hex(theme::kMuted), 16.0f) + 7.0f;
        }
        y += 6.0f;
        button(boxOf(sideX_, y, widthOf(L"Ready circuits", kFontButton) + 26.0f, 28.0f), {wSide, 30, 0}, L"Ready circuits", false, [this] { gallery_ = true; }, L"From an LED to a radio wave in a cable, and programs for the mini-computers.", L"G");
        y += 40.0f;
        return;
    }
    int problems = 0;
    for (const ckt::Finding& f : findings_) problems += f.level != ckt::Finding::Note;
    if (folding(3, L"CHECKED FOR MISTAKES", y)) {
        for (size_t i = 0; i < findings_.size() && i < 8; ++i) drawFinding(static_cast<int>(i), y);
        if (findings_.size() > 8) write(wfmt(L"and %d more", static_cast<int>(findings_.size()) - 8), boxOf(sideX_, y, sideW_, 18.0f), kFontSmall, hex(theme::kFaint)), y += 20.0f;
        if (problems == 0 && !sheet_.parts.empty()) {
            a_.disc({sideX_ + 13.0f, y + 9.0f}, 4.0f, hex(theme::kGood));
            write(L"Nothing wrong so far", boxOf(sideX_ + 25.0f, y, sideW_, 18.0f), kFontBody, hex(theme::kText));
            y += 26.0f;
        }
    }
    if (folding(4, L"ENERGY", y)) {
        auto row = [&](int k, const wchar_t* label, double v, const char* unit, uint32_t c) {
            write(label, boxOf(sideX_, y, sideW_, 19.0f), kFontBody, hex(theme::kMuted));
            write(steady({wReading, -2, k}, [&] { return labValue(v, unit); }), boxOf(sideX_, y, sideW_, 19.0f), kFontValue, hex(c));
            y += 19.0f;
        };
        const ckt::Live::Balance& b   = balance_;
        const double              all = std::max({b.given, b.used, std::fabs(b.kept)}), kept = std::fabs(b.kept) < 1e-3 * all ? 0.0 : b.kept, off = std::fabs(b.off) / std::max(1e-12, all);
        row(0, L"The sources give", b.given, "W", theme::kText);
        row(1, L"It becomes heat, light, work", b.used, "W", theme::kText);
        row(kept < 0.0 ? 2 : 3, kept < 0.0 ? L"Comes back out of the fields" : L"Goes into the fields", std::fabs(kept), "W", theme::kText);
        row(4, L"In fields and moving masses", b.stored, "J", theme::kText);
        row(5, L"Does not add up (rounding)", std::fabs(b.off) < 1e-15 ? 0.0 : std::fabs(b.off), "W", off < 1e-3 ? theme::kGood : off < 2e-2 ? theme::kWarn : theme::kBad);
        y += 8.0f;
    }
    if (folding(5, L"SURROUNDINGS", y)) {
        static const ckt::Field kAir{"celsius", "Air", ckt::kCelsius, -40.0, 85.0, 25.0, ckt::sLinear, true, "The temperature around the circuit. Semiconductors, resistors and batteries feel it."};
        Dial d;
        d.id    = {wDial, -1, 0};
        d.field = kAir;
        d.value = sheet_.option("celsius", 25.0), d.usual = 25.0;
        d.set   = [this](double v) {
            before(L"the temperature of the air", "celsius");
            sheet_.setOption("celsius", v);
            values();
        };
        dial(d, y);
        const double dice = sheet_.option("dice", 0.0);
        tick(sideX_, y, sideW_ - 74.0f, {wSide, 20, 0}, L"Parts with tolerances", dice > 0.0, [this, dice] {
            before(L"tolerances");
            sheet_.setOption("dice", dice > 0.0 ? 0.0 : 1.0);
            values();
        }, L"Every resistor, capacitor and coil then deviates from its value by up to its tolerance, as real ones do.");
        if (dice > 0.0) {
            float right = sideX_ + sideW_ + 4.0f;
            link(right, y + 2.0f, {wSide, 21, 0}, L"Others", [this, dice] { before(L"other parts", "dice"), sheet_.setOption("dice", dice + 1.0), values(); }, L"Takes other ones from the box: other deviations.");
        }
        y += 25.0f;
        const bool wires = sheet_.option("wires", 0.0) > 0.5;
        tick(sideX_, y, sideW_, {wSide, 22, 0}, L"Wires have a resistance", wires, [this, wires] {
            before(L"real wires");
            sheet_.setOption("wires", wires ? 0.0 : 1.0);
            values();
        }, L"Every wire counts as thin copper of its length on the sheet, 2.54 mm for a step of the grid: large currents lose voltage on their way.");
        y += 31.0f;
    }
    if (!log_.empty() && folding(6, L"WHAT HAPPENED", y))
        for (size_t i = log_.size(); i-- > 0 && log_.size() - i <= 6;) {
            write(labValue(log_[i].t, "s", 4), boxOf(sideX_, y, sideW_, 17.0f), kFontSmall, hex(theme::kFaint));
            y = paragraph(fromUtf8(log_[i].text), sideX_, y + 15.0f, sideW_, kFontSmall, hex(theme::kMuted)) + 5.0f;
        }
}

// ---- The mini-computers: their program --------------------------------------------------------------------------------------------------
void Lab::drawBoardTabs(const ckt::Part& p, float& y) {
    constexpr int               kAll = 6;
    static const wchar_t* const kNames[kAll] = {L"Program", L"Network", L"Pins", L"Buses", L"Wi-Fi", L"Board"};
    static const int            kWhich[kAll] = {0, 4, 1, 3, 5, 2};
    static const wchar_t* const kTips[kAll]  = {L"What it does: write it, run it, read what it prints.", L"Its neural network: the layers, and what comes out of each of them while the program runs.",
                                           L"What each pin is doing now, with its voltage and its current.", L"Which displays, sensors and other modules it can talk to, and what is being said.",
                                           L"Which network it is in, who else is there, and what goes through the air.",
                                           L"Its supply, its limits, and what there is to know about it."};
    const bool thinks = !networksOf(p, livePart(p.id)).empty();
    const bool radio  = ckt::hasRadio(p.is);
    if ((!thinks && boardTab_ == 4) || (!radio && boardTab_ == 5)) boardTab_ = 0;
    const auto  has = [&](int n) { return n == 4 ? thinks : n == 5 ? radio : true; };
    float       x = sideX_, all = 0.0f;
    for (int i = 0; i < kAll; ++i) all += has(kWhich[i]) ? widthOf(kNames[i], kFontButton) + 22.0f : 0.0f;
    const float spare = std::min(0.0f, (sideW_ - all) / (4.0f + (thinks ? 1.0f : 0.0f) + (radio ? 1.0f : 0.0f)));
    for (int i = 0; i < kAll; ++i) {
        const int n = kWhich[i];
        if (!has(n)) continue;
        const float w = widthOf(kNames[i], kFontButton) + 22.0f + spare;
        const Id    id{wTabs, 10 + n, 0};
        const bool  on = n == boardTab_;
        hot(boxOf(x, y, w, 27.0f), id, [this, n] { boardTab_ = n, sideScroll_ = 0.0f, codeFocus_ = false; }).tip = kTips[i];
        write(kNames[i], boxOf(x, y, w, 25.0f), kFontButton, hex(on || over(id) ? theme::kText : theme::kMuted));
        if (on) fill({x + 5.0f, y + 25.0f, x + w - 5.0f, y + 27.0f}, hex(theme::kAccent));
        x += w;
    }
    stroke(side_.left, y + 27.0f, side_.right, y + 27.0f, hex(theme::kLine));
    y += 36.0f;
}

void Lab::watchCode() {
    const ckt::Part* p = onlyPart();
    if (!p || !(ckt::isBoard(p->is) || p->is == ckt::Is::SdCard)) {
        codeFor_ = 0, codeFocus_ = false;
        return;
    }
    if (codeFor_ != p->id) writtenFile_.clear();
    if (codeFor_ != p->id || !p->files.find(codeFile_)) codeFile_.clear();
    const std::string* const file = shownFile(*p);
    const std::string&       text = file ? *file : p->text;
    if (file && !isText(*file)) codeFocus_ = false;
    else if (codeFor_ != p->id || codeWas_ != text) {
        const bool         same = codeFor_ == p->id;
        const TextEdit::At at   = code_.caret();
        code_.set(fromUtf8(text));
        codeFor_ = p->id, codeWas_ = text;
        if (same) code_.go(at);
        else codeScroll_ = codeSide_ = 0.0f, consoleScroll_ = 0.0f, codeFocus_ = false;
    }
    if (codeVersion_ == code_.version()) return;
    codeVersion_                    = code_.version();
    // Its colours are those of its language.
    const auto             ends     = [this](const char* e) { return codeFile_.size() > std::strlen(e) && codeFile_.compare(codeFile_.size() - std::strlen(e), std::string::npos, e) == 0; };
    const bool             python   = ends(".py"), cpp = ends(".h") || ends(".hpp") || ends(".c") || ends(".cpp") || ends(".ino");
    const ckt::Language    own      = ckt::isBoard(p->is) ? ckt::languageOf(*p) : ckt::Language::MicroPython;
    const ckt::Language    language = cpp ? ckt::Language::Arduino : python && own == ckt::Language::Arduino ? ckt::Language::Python : own;
    int                    state    = 0;
    std::vector<ckt::Ink>  ink;
    codeInks_.resize(code_.lines().size());
    codeWide_ = 0;
    for (size_t i = 0; i < code_.lines().size(); ++i) {
        const std::wstring& w = code_.lines()[i];
        const std::string   s = toUtf8(w);
        ink.clear();
        if (codeFile_.empty() || python || cpp) ckt::colourLine(s, language, state, ink);
        ink.resize(s.size(), ckt::Ink::Plain);
        std::vector<ckt::Ink>& out = codeInks_[i];
        out.assign(w.size(), ckt::Ink::Plain);
        if (s.size() == w.size()) out = ink;
        else
            for (size_t at = 0, k = 0; k < w.size(); ++k) {  // (one byte or several for each character)
                out[k] = at < ink.size() ? ink[at] : ckt::Ink::Plain;
                at += w[k] < 0x80 ? 1 : w[k] < 0x800 ? 2 : IS_HIGH_SURROGATE(w[k]) ? 4 : IS_LOW_SURROGATE(w[k]) ? 0 : 3;
            }
        codeWide_ = std::max(codeWide_, static_cast<int>(w.size()));
    }
}

void Lab::codeChanged() {
    const int i = sheet_.part(codeFor_);
    if (i < 0) return;
    std::string t = toUtf8(code_.text());
    const bool  card = sheet_.parts[static_cast<size_t>(i)].is == ckt::Is::SdCard;
    if (card && codeWas_.find("\r\n") != std::string::npos)  // (its lines go on ending as they did)
        for (size_t k = t.find('\n'); k != std::string::npos; k = t.find('\n', k + 2)) t.insert(k, 1, '\r');
    if (t != codeWas_) {
        before(codeFile_.empty() ? std::wstring(L"the program") : fromUtf8(codeFile_), "code" + std::to_string(codeFor_) + codeFile_);
        codeWas_ = t;
        ckt::Part& p = sheet_.parts[static_cast<size_t>(i)];
        if (codeFile_.empty()) p.text = std::move(t);
        else p.files.put(codeFile_, std::move(t));
        if (card) cardLands_ = now_ + 0.8;  // (somebody has to take it out for that: not for every letter)
        else values();
    }
    caretSince_ = now_;
    showCaret();
}

void Lab::showCaret() {
    const float h = codeAt_.bottom - codeAt_.top - 8.0f, w = codeAt_.right - codeAt_.left - kGutter - 14.0f, cw = widthOf(L"0000000000", kFontCode) / 10.0f;
    if (h <= 0.0f || cw <= 0.0f) return;
    const float y = kLine * static_cast<float>(code_.caret().line), x = cw * static_cast<float>(code_.caret().col);
    codeScroll_ = std::clamp(codeScroll_, y + kLine - h, y);
    codeSide_   = std::clamp(codeSide_, x + 2.0f * cw - w, x);
    codeScroll_ = std::max(codeScroll_, 0.0f), codeSide_ = std::max(codeSide_, 0.0f);
}

bool Lab::codeKey(WPARAM k, bool shift, bool ctrl) {
    caretSince_ = now_;
    if (k == VK_ESCAPE) return codeFocus_ = false, true;
    const ckt::Part* const p = onlyPart();
    const bool board = p && ckt::isBoard(p->is);
    if (k == VK_F5 || (ctrl && k == VK_RETURN)) return board && (runProgram(codeFor_), true);
    if (ctrl) {
        const std::wstring mark = board && ckt::languageOf(*p) == ckt::Language::Arduino ? L"//" : L"#";
        switch (k) {
            case 'A': return code_.all(), true;
            case 'C':
            case 'X':
                if (!code_.chosen()) code_.row(code_.caret().line);  // nothing selected: the whole line
                if (setClipboardText(a_.hwnd_, code_.selection()) && k == 'X') code_.put(L""), codeChanged();
                return true;
            case 'V': return putText(code_), codeChanged(), true;
            case 'Z': return (shift ? code_.redo() : code_.undo()), codeChanged(), true;
            case 'Y': return code_.redo(), codeChanged(), true;
            case VK_OEM_2: return code_.comment(mark), codeChanged(), true;
            case 'S':
            case 'O':
            case 'N':
            case 'E':
            case '0':
            case VK_OEM_PLUS:
            case VK_OEM_MINUS: return false;  // these are the lab's and the program's
            default: break;
        }
    }
    if ((k >= VK_F1 && k <= VK_F12)) return false;
    const int page = std::max(1, static_cast<int>((codeAt_.bottom - codeAt_.top) / kLine) - 2);
    if (code_.key(static_cast<unsigned>(k), shift, ctrl, page)) codeChanged();
    return true;  // (letters come as characters; none of them means anything else while one writes)
}

void Lab::drawProgram(const ckt::Part& p, int live, float& y) {
    watchCode();
    const int             id = p.id;
    const ckt::Computer*  c  = live >= 0 ? static_cast<const ckt::Live&>(live_).computer(live) : nullptr;
    const ckt::Board&     b  = ckt::boardOf(p.is);
    const bool            changed = live_.edited(id), over_ = c && c->program().over(), waits = asks(p);
    float                 x = sideX_;
    button(boxOf(x, y, 78.0f, 28.0f), {wCode, 1, 0}, changed || waits ? L"Run it" : L"Run again", changed || waits, [this, id] { runProgram(id); }, L"Starts the program, as it is written now, from its first line.", L"F5 or Ctrl+Enter");
    x += 84.0f;
    button(boxOf(x, y, 54.0f, 28.0f), {wCode, 2, 0}, L"Stop", false, [this, live] {
        if (ckt::Computer* k = live_.computer(live)) k->interrupt();
    }, L"Interrupts it, as Ctrl+C in a terminal does.");
    x += 64.0f;
    if (b.both) {
        for (int i = 0; i < 2; ++i)
            x += chip(x, y + 3.0f, {wCode, 3, i}, i ? L"Arduino C++" : L"MicroPython", (p.get("language") > 0.5) == (i == 1), [this, id, i] {
                const int at = sheet_.part(id);
                if (at < 0) return;
                ckt::Part&        q   = sheet_.parts[static_cast<size_t>(at)];
                const ckt::Board& own = ckt::boardOf(q.is);
                if ((q.get("language") > 0.5) == (i == 1)) return;
                before(L"the language");
                // A program that nobody has touched gives way to its twin in the other language; one's own stays.
                if (q.text == (i ? own.starter : own.other)) q.text = i ? own.other : own.starter;
                q.put("language", i);
                codeVersion_ = 0;
                values();
                runProgram(id);
            }, i ? L"The program is written in Arduino\u2019s C++." : L"The program is written in MicroPython.") + 4.0f;
    }
    const bool chipped = p.is == ckt::Is::Uno || p.is == ckt::Is::Nano, works = builder_.works(id);
    if (chipped && ckt::looksLikeHex(p.text)) {
        x += chip(x, y + 3.0f, {wCode, 3, 2}, L"Machine code", true, nullptr, L"This is a .hex file: machine code for an ATmega328P. The simulated chip carries it out, instruction by instruction.") + 4.0f;
    } else if (chipped) {
        for (int i = 0; i < 2; ++i)
            x += chip(x, y + 3.0f, {wCode, 3, i}, i ? L"Machine code" : L"Interpreted", ckt::runsCode(p) == (i == 1), [this, id, i] { machineCode(id, i == 1); },
                      i ? L"The Arduino IDE\u2019s own compiler translates the sketch, with the libraries that you have installed. The simulated ATmega328P then carries out the machine code, instruction by instruction, as a real board does."
                        : L"The lab reads the sketch itself: it starts at once, and knows the usual libraries.") + 4.0f;
    }
    if (b.fixed > 0.0) {
        const std::wstring real = L"The Python that is installed on your computer runs the program, with every package that you have there: NumPy, OpenCV, PyTorch ... Its pins, buses and sensors are still those of this circuit, "
                                  L"and what it computes takes as long as this Raspberry Pi would need.\n" + (PythonDoor::python().empty() ? L"There is none here yet. It is free, from python.org." : PythonDoor::python());
        for (int i = 0; i < 2; ++i)
            x += chip(x, y + 3.0f, {wCode, 3, i}, i ? L"Real Python" : L"Lab\u2019s Python", ckt::runsOutside(p) == (i == 1), [this, id, i] { realPython(id, i == 1); },
                      i ? real.c_str() : L"The lab has a Python of its own: it starts at once, and knows the usual modules for sensors and displays.") + 4.0f;
    }
    // What it is at, at the right.
    std::wstring says;
    uint32_t     tone = theme::kMuted;
    const auto   refused = refused_.find(id);
    if (works) says = std::wstring(L"compiling").append(1 + static_cast<size_t>(now_ * 3.0) % 3, L'.'), tone = theme::kAccent;
    else if (refused != refused_.end()) says = refused->second.line > 0 ? L"the compiler found a mistake" : L"not compiled", tone = theme::kBad;
    else if (waits) says = L"waits for you", tone = theme::kWarn;
    else if (c) {
        if (c->burnt) says = L"destroyed", tone = theme::kBad;
        else if (!c->on()) says = L"no power", tone = theme::kWarn;
        else if (!c->translated()) says = L"has a mistake", tone = theme::kBad;
        else if (!c->mistake().text.empty()) says = L"stopped by a mistake", tone = theme::kBad;
        else if (const double until = c->asleep(); until >= 0.0) {
            says = L"sleeps", tone = theme::kAccent;
            if (until > 1e299) says += L" until a pin wakes it";
            else says += wfmt(L", wakes in %.1f s", std::max(0.0, until - live_.time()));
        }
        else if (over_) says = L"has ended";
        else says = L"running", tone = theme::kGood;
        if (changed && c->on()) says += L"  \u00B7  not yet as written", tone = theme::kWarn;
    }
    // (Beside the buttons, or else a row further down.)
    const bool here = widthOf(says, kFontSmall) < sideX_ + sideW_ - x - 4.0f;
    if (here) write(says, {x, y, sideX_ + sideW_, y + 28.0f}, kFontSmallRight, hex(tone));
    y += 35.0f;
    x = drawFiles(p, y);
    if (!here) write(cut(says, std::max(0.0f, sideX_ + sideW_ - x - 4.0f), kFontSmall), {x, y - 29.0f, sideX_ + sideW_, y - 7.0f}, kFontSmallRight, hex(tone));
    if (waits) {
        const std::vector<std::wstring> ask = a_.wrapText(L"This program is to run in your computer\u2019s own Python, and with your rights: it could read, change or delete your files, and use the internet. "
                                                          L"Press \u201CRun it\u201D if you know what it does.", sideW_ - 20.0f, kFontSmall);
        const Box r = boxOf(sideX_, y, sideW_, 10.0f + 16.0f * static_cast<float>(ask.size()));
        fill(r, hex(theme::kWarn, 0.13f));
        for (size_t i = 0; i < ask.size(); ++i) write(ask[i], boxOf(r.left + 10.0f, r.top + 5.0f + 16.0f * static_cast<float>(i), sideW_, 16.0f), kFontSmall, hex(theme::kText));
        y = r.bottom + 7.0f;
    }

    const float bottom = side_.bottom - 12.0f, most = std::max(80.0f, bottom - y - 160.0f);
    consoleH_ = std::clamp(consoleH_, 80.0f, most);
    const float middle = bottom - consoleH_;
    // The mistake, under the program.
    std::wstring mistake = works || waits ? L"" : refused != refused_.end() ? refused->second.why : c ? fromUtf8(c->mistake().text) : L"";
    int          wrongAt = refused != refused_.end() ? refused->second.line : c ? c->mistake().line : 0;
    std::string  wrongIn;
    if (!mistake.empty() && wrongAt > 0) mistake.insert(0, wfmt(L"Line %d: ", wrongAt));
    else if (const size_t k = mistake.find(L", line "); k != std::wstring::npos && p.files.find(toUtf8(mistake.substr(0, k)))) wrongIn = toUtf8(mistake.substr(0, k)), wrongAt = _wtoi(mistake.c_str() + k + 7);
    const std::vector<std::wstring> lines = mistake.empty() ? std::vector<std::wstring>() : a_.wrapText(mistake, sideW_ - 20.0f, kFontSmall);
    const float                     mh = lines.empty() ? 0.0f : 10.0f + 16.0f * static_cast<float>(lines.size());
    const std::string* const file = shownFile(p);
    const std::string*       written = nullptr;
    if (c && !writtenFile_.empty())
        if (const auto it = c->disk().written.find(writtenFile_); it != c->disk().written.end()) written = it->second.get();
    if (written) drawWritten({sideX_, y, sideX_ + sideW_, middle - 9.0f - mh}, p, writtenFile_, *written, c->disk().changes);
    else if (file && !isText(*file)) {
        const Box in = {sideX_, y, sideX_ + sideW_, middle - 9.0f - mh};
        if (!drawNetworkFile(in, p, live)) drawData(in, codeFile_, *file);
    }
    else drawCode({sideX_, y, sideX_ + sideW_, middle - 9.0f - mh}, p, live);
    if (!lines.empty()) {
        const Box r = {sideX_, middle - 9.0f - mh, sideX_ + sideW_, middle - 9.0f};
        if (wrongAt > 0) hot(r, {wCode, 4, 0}, [this, wrongAt, wrongIn] { showFile(wrongIn, wrongAt - 1); }).tip = L"Click to go to that line.";
        fill(r, hex(theme::kBad, 0.13f));
        for (size_t i = 0; i < lines.size(); ++i) write(lines[i], boxOf(r.left + 10.0f, r.top + 5.0f + 16.0f * static_cast<float>(i), sideW_, 16.0f), kFontSmall, hex(theme::kText));
    }
    const Id split{wSplit, 2, 0};
    Hot&     h = hot({sideX_, middle - 8.0f, sideX_ + sideW_, middle}, split, nullptr);
    h.cursor   = IDC_SIZENS;
    h.drag     = [this, bottom, most](float, float my, bool) { consoleH_ = std::clamp(bottom - my - 4.0f, 80.0f, most); };
    fill({sideX_ + 0.5f * sideW_ - 16.0f, middle - 5.0f, sideX_ + 0.5f * sideW_ + 16.0f, middle - 3.0f}, hex(over(split) || down(split) ? theme::kAccent : theme::kTrack));
    drawConsole({sideX_, middle, sideX_ + sideW_, bottom}, p, live);
    y = bottom;
}

// The program: line numbers, colours, the line that is being carried out, and the caret.
void Lab::drawCode(const Box& r, const ckt::Part& p, int live) {
    codeAt_ = r;
    const ckt::Computer* c  = live >= 0 ? static_cast<const ckt::Live&>(live_).computer(live) : nullptr;
    const float          cw = widthOf(L"0000000000", kFontCode) / 10.0f, x0 = r.left + kGutter, rows = r.bottom - r.top - 8.0f;
    const std::vector<std::wstring>& lines = code_.lines();
    codeScroll_ = std::clamp(codeScroll_, 0.0f, std::max(0.0f, kLine * static_cast<float>(lines.size()) + 2.0f * kLine - rows));
    codeSide_   = std::clamp(codeSide_, 0.0f, std::max(0.0f, cw * static_cast<float>(codeWide_ + 4) - (r.right - x0)));
    round(r, 5.0f, hex(theme::kField));
    edge(r, 5.0f, codeFocus_ ? hex(theme::kAccent, 0.8f) : hex(theme::kLine));
    Hot& h   = hot(r, {wCode, 0, 0}, nullptr);
    h.cursor = IDC_IBEAM;
    auto placeAt = [this, r, x0, cw](float x, float y) {
        return TextEdit::At{static_cast<int>(std::floor((y - r.top - 4.0f + codeScroll_) / kLine)), static_cast<int>(std::lround((x - x0 - 4.0f + codeSide_) / cw))};
    };
    h.drag = [this, placeAt, x0](float x, float y, bool first) {
        if (first) {
            if (!endEdit(true)) endEdit(false);
            codeFocus_ = true;
        }
        caretSince_ = now_;
        const TextEdit::At at = placeAt(x, y);
        if (first && x < x0) code_.row(std::clamp(at.line, 0, static_cast<int>(code_.lines().size()) - 1));
        else code_.go(at, !first || GetKeyState(VK_SHIFT) < 0);
        if (!first) showCaret();
    };
    h.twice = [this] { code_.word(code_.caret()); };
    h.wheel = [this](double notches, bool side) { (side ? codeSide_ : codeScroll_) -= static_cast<float>(notches) * 3.0f * kLine; };
    clip({r.left + 1.0f, r.top + 1.0f, r.right - 1.0f, r.bottom - 1.0f});
    const bool same = !live_.edited(p.id);
    const int  at   = c && same && codeFile_.empty() && c->on() && c->translated() && !c->program().over() ? c->program().line() : 0;
    const auto refused = refused_.find(p.id);
    const bool main    = codeFile_.empty();
    const int  bad     = !main ? 0 : refused != refused_.end() ? (refused->second.text == p.text ? refused->second.line : 0) : c && same && !c->mistake().text.empty() ? c->mistake().line : 0;
    const TextEdit::At from = code_.from(), to = code_.to();
    const bool light = theme::light;
    const uint32_t inks[6] = {theme::kText, light ? 0xCF222Eu : 0xFF7B72u, light ? 0x0550AEu : 0x79C0FFu, light ? 0x0A5C36u : 0x9BE28Au,
                              light ? 0x6E7781u : 0x7D8793u, light ? 0x8250DFu : 0xD2A8FFu};
    for (int i = std::max(0, static_cast<int>(codeScroll_ / kLine) - 1); i < static_cast<int>(lines.size()); ++i) {
        const float y = r.top + 4.0f + kLine * static_cast<float>(i) - codeScroll_;
        if (y > r.bottom) break;
        const std::wstring& s = lines[static_cast<size_t>(i)];
        if (i + 1 == bad) fill({r.left, y, r.right, y + kLine}, hex(theme::kBad, 0.18f));
        else if (i + 1 == at) fill({r.left, y, r.right, y + kLine}, hex(theme::kGood, 0.13f)), fill({r.left + 1.0f, y, r.left + 4.0f, y + kLine}, hex(theme::kGood));
        else if (codeFocus_ && i == code_.caret().line && !code_.chosen()) fill({x0, y, r.right, y + kLine}, hex(theme::kInk, 0.045f));
        write(std::to_wstring(i + 1), {r.left, y, x0 - 9.0f, y + kLine}, kFontSmallRight, hex(theme::kFaint, i + 1 == at || i == code_.caret().line ? 1.0f : 0.75f));
        clip({x0, r.top + 1.0f, r.right - 1.0f, r.bottom - 1.0f});
        const float x = x0 + 4.0f - codeSide_;
        if (code_.chosen() && i >= from.line && i <= to.line) {
            const int a = i == from.line ? from.col : 0, z = i == to.line ? to.col : static_cast<int>(s.size()) + 1;
            if (z > a) fill({x + cw * static_cast<float>(a), y, x + cw * static_cast<float>(z), y + kLine}, hex(theme::kAccent, codeFocus_ ? 0.32f : 0.18f));
        }
        const std::vector<ckt::Ink>& ink = static_cast<size_t>(i) < codeInks_.size() ? codeInks_[static_cast<size_t>(i)] : std::vector<ckt::Ink>();
        for (size_t a = 0; a < s.size();) {
            size_t z = a + 1;
            const ckt::Ink k = a < ink.size() ? ink[a] : ckt::Ink::Plain;
            while (z < s.size() && (z < ink.size() ? ink[z] : ckt::Ink::Plain) == k) ++z;
            const size_t word = s.find_first_not_of(L' ', a);
            if (word < z) write(s.substr(word, z - word), {x + cw * static_cast<float>(word), y, x + 4000.0f, y + kLine}, kFontCode, hex(inks[static_cast<int>(k)]));
            a = z;
        }
        if (codeFocus_ && i == code_.caret().line && std::fmod(now_ - caretSince_, 1.06) < 0.53) {
            const float cx = x + cw * static_cast<float>(code_.caret().col);
            fill({cx, y + 1.0f, cx + 1.4f, y + kLine - 1.0f}, hex(theme::kText));
        }
        unclip();
    }
    unclip();
    const float full = kLine * static_cast<float>(lines.size() + 2);
    if (full > rows + 1.0f) round(boxOf(r.right - 5.0f, r.top + 3.0f + (rows - rows * rows / full) * codeScroll_ / (full - rows), 3.0f, rows * rows / full), 1.5f, hex(theme::kInk, 0.18f));
}

// What the program prints, and a line to type for it.
void Lab::drawConsole(const Box& r, const ckt::Part& p, int live) {
    const ckt::Computer* c = live >= 0 ? static_cast<const ckt::Live&>(live_).computer(live) : nullptr;
    round(r, 5.0f, hex(theme::light ? 0xF0F3F6 : 0x05070A));
    edge(r, 5.0f, hex(theme::kLine));
    const float cw = widthOf(L"0000000000", kFontCode) / 10.0f, foot = 27.0f, room = r.bottom - r.top - foot - 8.0f;
    const size_t wide = static_cast<size_t>(std::max(10.0f, (r.right - r.left - 20.0f) / cw));
    consoleRows_      = std::max(1, static_cast<int>(room / kLine));
    if (c && (consoleFor_ != p.id || consoleSeen_ != c->program().printedInAll() || consoleWide_ != wide)) {
        consoleFor_ = p.id, consoleSeen_ = c->program().printedInAll(), consoleWide_ = wide;
        consoleLines_.assign(1, std::wstring());
        for (const char32_t ch : c->program().screen()) {
            if (ch == U'\n') {
                consoleLines_.emplace_back();
                continue;
            }
            if (consoleLines_.back().size() >= wide) consoleLines_.emplace_back();
            if (ch >= 0x10000) consoleLines_.back() += static_cast<wchar_t>(0xD7C0 + (ch >> 10));
            consoleLines_.back() += static_cast<wchar_t>(ch >= 0x10000 ? 0xDC00 + (ch & 0x3FF) : ch);
        }
        if (consoleLines_.size() > 1 && consoleLines_.back().empty()) consoleLines_.pop_back();
    }
    const float full = kLine * static_cast<float>(consoleLines_.size()), most = std::max(0.0f, full - room);
    consoleScroll_   = std::clamp(consoleScroll_, 0.0f, most);  // counted from the end, which stays in sight
    Hot& h   = hot({r.left, r.top, r.right, r.bottom - foot}, {wConsole, 1, 0}, nullptr);
    h.cursor = IDC_ARROW, h.tip = L"What the program prints.";
    h.wheel  = [this](double notches, bool) { consoleScroll_ += static_cast<float>(notches) * 3.0f * kLine; };
    clip({r.left + 1.0f, r.top + 2.0f, r.right - 1.0f, r.bottom - foot});
    const float y0 = r.top + 5.0f - (most - consoleScroll_);
    for (size_t i = 0; i < consoleLines_.size(); ++i) {
        const float y = y0 + kLine * static_cast<float>(i);
        if (y < r.top - kLine || y > r.bottom) continue;
        write(consoleLines_[i], {r.left + 10.0f, y, r.right, y + kLine}, kFontCode, hex(theme::kText, 0.92f));
    }
    if (consoleLines_.size() <= 1 && (consoleLines_.empty() || consoleLines_[0].empty())) write(L"What the program prints appears here.", {r.left + 10.0f, r.top + 5.0f, r.right, r.top + 23.0f}, kFontSmall, hex(theme::kFaint));
    unclip();
    if (most > 0.0f) round(boxOf(r.right - 5.0f, r.top + 3.0f + (room - room * room / full) * (1.0f - consoleScroll_ / most), 3.0f, room * room / full), 1.5f, hex(theme::kInk, 0.18f));
    stroke(r.left, r.bottom - foot, r.right, r.bottom - foot, hex(theme::kLine));
    const Box q = {r.left + 1.0f, r.bottom - foot + 1.0f, r.right - 1.0f, r.bottom - 1.0f};
    const Id  id{wConsole, 0, 0};
    if (edit_ && edit_->id == id) return drawEdit(q, kFontCode);
    Hot& k   = hot(q, id, [this, id] { beginEdit(id, L"", nullptr); });
    const bool terminal = ckt::boardOf(p.is).fixed > 0.0 && !ckt::runsOutside(p);  // a Raspberry Pi in the lab: it has a terminal
    k.cursor = IDC_IBEAM;
    k.tip    = !terminal ? L"A line for the program: input() or Serial.read() gets it."
                         : L"A line for the program: input() gets it. When the program has ended, or you have stopped it, the line is a command for the Raspberry Pi\u2019s Linux: "
                           L"ls, python3 main.py, pinctrl, help ... Ctrl+C interrupts what runs, Ctrl+Z stops it until fg or bg lets it go on, Ctrl+D ends what it reads, "
                           L"and the arrows up and down bring back earlier lines.";
    write(terminal ? L"> type a line for the program, or a command" : L"> type a line for the program", {q.left + 9.0f, q.top, q.right, q.bottom}, kFontSmall,
          hex(over(id) ? theme::kMuted : theme::kFaint));
}

void Lab::sendLine() {  // Enter in the console's line: the program gets it, and the next one can be typed
    const ckt::Part* p = onlyPart();
    if (!p || !edit_) return;
    const std::wstring line = edit_->text.text();
    if (ckt::Computer* c = live_.computer(livePart(p->id))) c->type(toUtf8(line));
    if (!line.empty() && (consoleTyped_.empty() || consoleTyped_.back() != line)) consoleTyped_.push_back(line);
    if (consoleTyped_.size() > 200) consoleTyped_.erase(consoleTyped_.begin());
    consoleBack_ = 0;
    edit_->text.set(L"");
}

// In the console's line some keys are a terminal's: Ctrl+C interrupts what runs (unless something is marked: then it is copied), Ctrl+Z
// stops it for the time being (in an empty line: otherwise it takes back what was typed), Ctrl+D tells whoever reads that nothing more
// comes, and the arrows up and down bring back what was typed before.
bool Lab::consoleKey(WPARAM k, bool ctrl) {
    const ckt::Part* p = onlyPart();
    if (!p || !edit_) return false;
    TextEdit&      t = edit_->text;
    ckt::Computer* c = live_.computer(livePart(p->id));
    if (ctrl && k == 'C' && !t.chosen()) {
        if (c) c->interrupt();
        t.set(L""), consoleBack_ = 0;
        return true;
    }
    if (ctrl && k == 'D') {
        if (c && t.text().empty()) c->end();
        return true;
    }
    if (ctrl && k == 'Z' && t.text().empty() && ckt::boardOf(p->is).fixed > 0.0 && !ckt::runsOutside(*p)) {
        if (c) c->suspend();
        return true;
    }
    if (!ctrl && (k == VK_UP || k == VK_DOWN)) {
        if (k == VK_UP && consoleBack_ < consoleTyped_.size()) ++consoleBack_;
        else if (k == VK_DOWN && consoleBack_ > 0) --consoleBack_;
        else return true;
        t.set(consoleBack_ ? consoleTyped_[consoleTyped_.size() - consoleBack_] : std::wstring());
        t.key(VK_END, false, false, 1);
        return true;
    }
    return false;
}

void Lab::drawPins(const ckt::Part& p, int live, float& y) {
    const ckt::Board&    b = ckt::boardOf(p.is);
    const ckt::Computer* c = live >= 0 ? static_cast<const ckt::Live&>(live_).computer(live) : nullptr;
    if (!c) return;
    drawLimits(live, y);
    section(L"PINS IN USE", y);
    const float c1 = sideX_ + 0.76f * sideW_, c2 = sideX_ + sideW_;
    write(L"voltage", {c1 - 90.0f, y - 26.0f, c1, y - 8.0f}, kFontSmallRight, hex(theme::kFaint)), write(L"current", {c2 - 90.0f, y - 26.0f, c2, y - 8.0f}, kFontSmallRight, hex(theme::kFaint));
    int shown = 0;
    for (size_t i = 0; i < b.pins.size(); ++i) {
        const ckt::HeaderPin& q     = b.pins[i];
        const bool            loose = live_.nets().loose[static_cast<size_t>(live)][i];
        const ckt::PinLook    s     = q.gpio >= 0 ? c->look(static_cast<int>(i)) : ckt::PinLook{};
        if (loose && s.mode == ckt::PinLook::Free && !s.dead) continue;
        ++shown;
        std::wstring what;
        if (s.dead) what = L"destroyed";
        else if (q.gpio < 0) what = q.foot == ckt::Foot::Ground ? L"ground" : q.foot == ckt::Foot::Camera ? L"a camera" : L"supply";
        else
            switch (s.mode) {
                case ckt::PinLook::Output: what = s.high ? L"output, high" : L"output, low"; break;
                case ckt::PinLook::Pwm: what = wfmt(L"PWM %.0f %%, ", 100.0 * s.duty) + labValue(s.hertz, "Hz", 3, true); break;
                case ckt::PinLook::Analog: what = wfmt(L"analog, %.0f %%", 100.0 * s.duty); break;
                case ckt::PinLook::Drain: what = L"I\u00B2C"; break;
                case ckt::PinLook::Wave: what = L"a signal of its own"; break;
                case ckt::PinLook::Input: what = s.pull == ckt::PinHost::Up ? L"input, pulled up" : s.pull == ckt::PinHost::Down ? L"input, pulled down" : L"input"; break;
                default: what = L"not used"; break;
            }
        write(fromUtf8(q.name), boxOf(sideX_, y, sideW_, 20.0f), kFontKey, hex(s.dead ? theme::kBad : theme::kText));
        write(cut(what, 0.36f * sideW_, kFontSmall), boxOf(sideX_ + 0.21f * sideW_, y, sideW_, 20.0f), kFontSmall, hex(s.dead ? theme::kBad : theme::kMuted));
        if (!loose) {
            const double volts = live_.volts(live, static_cast<int>(i)) - live_.volts(live, ckt::bottomOf(p)), amps = live_.amps(live, static_cast<int>(i));
            write(steady({wReading, static_cast<int>(i), 30}, [&] { return labValue(volts, "V"); }), {c1 - 90.0f, y, c1, y + 20.0f}, kFontSmallRight, hex(theme::kText));
            write(steady({wReading, static_cast<int>(i), 31}, [&] { return labValue(std::fabs(amps), "A") + (std::fabs(amps) < 1e-9 ? L"" : amps > 0.0 ? L" in" : L" out"); }), {c2 - 90.0f, y, c2, y + 20.0f}, kFontSmallRight, hex(theme::kText));
        }
        y += 20.0f;
    }
    if (!shown) y = paragraph(L"Nothing is connected to its pins yet. Drag a wire from one of them.", sideX_, y, sideW_, kFontSmall, hex(theme::kFaint));
    y += 10.0f;
    // The program's variables, as it goes on.
    const auto vars = c->program().variables();
    if (vars.empty()) return;
    section(L"ITS VARIABLES", y);
    for (size_t i = 0; i < vars.size() && i < 24; ++i) {
        write(cut(fromUtf8(vars[i].first), 0.4f * sideW_, kFontBody), boxOf(sideX_, y, sideW_, 19.0f), kFontBody, hex(theme::kMuted));
        write(steady({wReading, static_cast<int>(i), 32}, [&] { return cut(fromUtf8(vars[i].second), 0.56f * sideW_, kFontSmall); }), boxOf(sideX_, y, sideW_, 19.0f), kFontSmallRight, hex(theme::kText));
        y += 19.0f;
    }
}

}  // namespace dpapp
