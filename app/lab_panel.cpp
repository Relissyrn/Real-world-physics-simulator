// app/lab_panel.cpp - the circuit lab's frame: where everything is, its widgets, the bar at the top, the shelf of parts, the
// ready circuits, menus and tooltips.
#include "lab.hpp"

namespace dpapp {

namespace {

constexpr float kRow = 26.0f;

// What a part is called where there is little room.
std::wstring shortName(ckt::Is is) {
    switch (is) {
        case ckt::Is::Pot: return L"Pot";
        case ckt::Is::Changeover: return L"Changeover";
        case ckt::Is::Generator: return L"Generator";
        case ckt::Is::CurrentSource: return L"Current";
        case ckt::Is::VoltageGain: return L"Amplifier";
        case ckt::Is::CurrentGain: return L"V to I";
        case ckt::Is::Npn: return L"NPN";
        case ckt::Is::Pnp: return L"PNP";
        case ckt::Is::Nmos: return L"N-MOSFET";
        case ckt::Is::Pmos: return L"P-MOSFET";
        case ckt::Is::Regulator: return L"Regulator";
        case ckt::Is::Schmitt: return L"Schmitt";
        case ckt::Is::Adc: return L"ADC";
        case ckt::Is::Ultrasonic: return L"Distance";
        case ckt::Is::Plates: return L"Plates";
        case ckt::Is::Line: return L"Cable";
        case ckt::Is::Coil: return L"Shaped coil";
        case ckt::Is::CoilPair: return L"Two coils";
        case ckt::Is::Pi5: return L"Pi 5";
        case ckt::Is::Pi4: return L"Pi 4";
        case ckt::Is::PiZero: return L"Pi Zero 2 W";
        case ckt::Is::Pico: return L"Pico";
        case ckt::Is::PicoW: return L"Pico W";
        case ckt::Is::EspCam: return L"ESP32-CAM";
        case ckt::Is::Router: return L"Wi-Fi router";
        case ckt::Is::Nano: return L"Nano";
        case ckt::Is::Tft: return L"Colour LCD";
        case ckt::Is::Lcd16: return L"16-pin LCD";
        case ckt::Is::Damp: return L"DHT22";
        case ckt::Is::Dallas: return L"DS18B20";
        case ckt::Is::Pendulum: return L"Pendulum";
        case ckt::Is::Encoder: return L"Encoder";
        case ckt::Is::GearStepper: return L"28BYJ-48";
        case ckt::Is::Uln2003: return L"ULN2003";
        case ckt::Is::Pir: return L"PIR sensor";
        case ckt::Is::Remote: return L"Remote";
        case ckt::Is::Infrared: return L"IR receiver";
        case ckt::Is::Stepper: return L"Stepper";
        case ckt::Is::A4988: return L"A4988";
        default: return fromUtf8(ckt::kindOf(is).name);
    }
}

}  // namespace

// ---- Where everything is ---------------------------------------------------------------------------------------------------
void Lab::layout() {
    const float W = a_.clientW_, H = a_.clientH_, s = a_.dpi_ / 96.0f;
    auto        snap  = [s](float v) { return std::round(v * s) / s; };
    const bool  other = W != laidW_ || H != laidH_ || a_.focus_ != laidFocus_;
    if (held() && !other) return;  // nothing moves away under the mouse
    const Box was = area_;
    if (a_.focus_) {
        area_ = {0.0f, 0.0f, W, H};
        bar_ = shelf_ = side_ = scope_ = {0.0f, 0.0f, 0.0f, 0.0f};
    } else {
        const ckt::Part* p      = onlyPart();
        const float      shelfW = snap(W < 1250.0f ? 174.0f : 212.0f), usual = W < 1250.0f ? 300.0f : 348.0f;
        const float      sideW  = snap(p && ((ckt::isBoard(p->is) && (boardTab_ == 0 || boardTab_ == 4)) || showsCard(*p)) ? std::clamp(codeShare_ * W, usual, std::max(usual, 0.6f * W)) : usual);
        const float      barH   = snap(kBarH);  // (all edges on whole pixels: the kept pictures must not overlap)
        const float      scopeH = snap(scopeOpen_ ? std::clamp(scopeShare_ * H, 130.0f, std::max(130.0f, H - barH - 160.0f)) : 34.0f);
        bar_   = {0.0f, 0.0f, W, barH};
        shelf_ = {0.0f, barH, shelfW, H};
        side_  = {W - sideW, barH, W, H};
        scope_ = {shelfW, H - scopeH, W - sideW, H};
        area_  = {shelfW, barH, W - sideW, H - scopeH};
    }
    // The circuit stays where it is in the window; if it was shown as a whole, it is again: at once in another window, and
    // gliding there when only a panel has changed its size.
    const bool moved = was.left != area_.left || was.top != area_.top || was.right != area_.right || was.bottom != area_.bottom;
    panX_ += was.left - area_.left, panY_ += was.top - area_.top, goal_.panX += was.left - area_.left, goal_.panY += was.top - area_.top;
    if (moved && fitted_) fit(true, other);
    else if (area_.right < was.right)
        if (const ckt::Part* p = onlyPart()) show(sheet_.part(p->id));
    if (a_.focus_ != laidFocus_)
        for (Opened& o : opened_)
            if (!o.moved) o.right = 0.0f;  // (it looks for another place)
    laidW_ = W, laidH_ = H, laidFocus_ = a_.focus_;
}

void Lab::draw() {
    made_.clear();
    clips_.clear();
    thick_ = 1.0f;
    const std::shared_ptr<ckt::Mind> mind = netSeen_.lock();
    netSeen_.reset();
    if (touched_.x != a_.mouseX_ || touched_.y != a_.mouseY_ || held() || glides_ || carried_.on || pulled_.on || edit_) touchedAt_ = now_, touched_ = {a_.mouseX_, a_.mouseY_};
    if (showField_) drawSheet();  // (the picture of the field changes all the time)
    else kept(a_.phaseLayer_, area_, &Lab::drawSheet, paused_ || now_ < touchedAt_ + 0.3 || a_.pictureWanted_ ? 0.0 : 0.04);
    if (!a_.focus_) {
        kept(a_.scopeLayer_, scope_, &Lab::drawInstruments);
        kept(a_.energyLayer_, shelf_, &Lab::drawShelf);
        kept(a_.overlayLayer_, side_, &Lab::drawSide);
        kept(a_.panelLayer_, bar_, &Lab::drawBar);
    }
    if (mind && mind != netSeen_.lock()) leaveNetwork(*mind);
    if (carried_.on && !inside(area_, a_.mouseX_, a_.mouseY_) && a_.mouseInside_) {  // on its way from the shelf
        const Box r = boxOf(a_.mouseX_ - 40.0f, a_.mouseY_ - 20.0f, 80.0f, 40.0f);
        round({r.left - 4.0f, r.top - 4.0f, r.right + 4.0f, r.bottom + 4.0f}, 7.0f, hex(theme::kSurface, 0.9f));
        drawTile(carried_.part.is, r);
    }
    if (gallery_) drawGallery();
    if (menu_.open) drawMenu();
    hots_.swap(made_);
    drawSheetTip();
    drawTip();
}

void Lab::kept(RetainedLayer& l, const Box& r, void (Lab::*paint)(), double hold) {
    a_.beginLayer(l, r, 1.0f / 256.0f, hold);
    (this->*paint)();
    a_.endLayer(l);
}

// ---- Widgets ---------------------------------------------------------------------------------------------------------------
Lab::Hot& Lab::hot(const Box& r, Id id, std::function<void()> click) {
    made_.emplace_back();
    Hot& h = made_.back();
    h.at   = r;
    if (!clips_.empty()) {
        const Box& c = clips_.back();
        h.at         = {std::max(r.left, c.left), std::max(r.top, c.top), std::min(r.right, c.right), std::min(r.bottom, c.bottom)};
    }
    h.id    = id;
    h.click = std::move(click);
    return h;
}

const Lab::Hot* Lab::hotAt(float x, float y) const {
    for (size_t i = hots_.size(); i-- > 0;)
        if (inside(hots_[i].at, x, y)) return &hots_[i];
    return nullptr;
}

void Lab::clip(const Box& r) {
    a_.clip(r);
    Box c = r;
    if (!clips_.empty()) c = {std::max(c.left, clips_.back().left), std::max(c.top, clips_.back().top), std::min(c.right, clips_.back().right), std::min(c.bottom, clips_.back().bottom)};
    clips_.push_back(c);
}
void Lab::unclip() {
    a_.unclip();
    clips_.pop_back();
}

const std::wstring& Lab::steady(Id id, const std::function<std::wstring()>& make) {
    const auto it = steady_.find(id);
    if (it != steady_.end() && !tick_) return it->second;
    return steady_[id] = make();
}

std::wstring Lab::cut(const std::wstring& s, float width, FontId f) {
    if (widthOf(s, f) <= width) return s;
    size_t lo = 0, hi = s.size();
    while (lo + 1 < hi) {
        const size_t mid = (lo + hi) / 2;
        (widthOf(s.substr(0, mid) + U_ELLIPSIS, f) <= width ? lo : hi) = mid;
    }
    while (lo > 0 && s[lo - 1] == L' ') --lo;
    return s.substr(0, lo) + U_ELLIPSIS;
}

float Lab::paragraph(const std::wstring& s, float x, float y, float width, FontId font, const Colour& c, float lineH) {
    for (size_t from = 0; from <= s.size();) {
        const size_t end = std::min(s.find(L'\n', from), s.size());
        for (const std::wstring& l : a_.wrapText(s.substr(from, end - from), width, font)) {
            write(l, boxOf(x, y, width + 20.0f, lineH), font, c);
            y += lineH;
        }
        if (end == from) y += 0.5f * lineH;  // (an empty line)
        from = end + 1;
    }
    return y;
}

void Lab::drawIcon(Icon icon, float x, float y, const Colour& c) {
    auto shape = [&](std::initializer_list<Point> q) {
        scratch_.clear();
        for (const Point& p : q) scratch_.push_back({x + p.x, y + p.y});
        a_.polygon(scratch_.data(), static_cast<UINT32>(scratch_.size()), c, c, 0.5f);
    };
    auto arc = [&](float r, float from, float to) {
        scratch_.clear();
        for (int i = 0; i <= 14; ++i) {
            const float t = (from + (to - from) * static_cast<float>(i) / 14.0f) * static_cast<float>(kPi) / 180.0f;
            scratch_.push_back({x + r * std::cos(t), y + r * std::sin(t)});
        }
        a_.polyline(scratch_, c, 1.7f, a_.roundStroke_);
    };
    auto stroked = [&](std::initializer_list<Point> q) {
        scratch_.clear();
        for (const Point& p : q) scratch_.push_back({x + p.x, y + p.y});
        a_.polyline(scratch_, c, 1.6f, a_.roundStroke_);
    };
    switch (icon) {
        case Icon::Play: shape({{-4.0f, -6.0f}, {6.5f, 0.0f}, {-4.0f, 6.0f}}); break;
        case Icon::Pause: fill({x - 5.0f, y - 6.0f, x - 1.5f, y + 6.0f}, c), fill({x + 1.5f, y - 6.0f, x + 5.0f, y + 6.0f}, c); break;
        case Icon::Restart: arc(5.6f, -50.0f, 230.0f), shape({{0.6f, -8.4f}, {5.4f, -4.6f}, {-0.2f, -1.9f}}); break;
        case Icon::Step: shape({{-5.5f, -5.5f}, {3.0f, 0.0f}, {-5.5f, 5.5f}}), fill({x + 3.6f, y - 5.5f, x + 5.8f, y + 5.5f}, c); break;
        case Icon::Undo: arc(5.0f, -150.0f, 60.0f), shape({{-7.6f, -1.8f}, {-1.6f, -2.4f}, {-5.6f, -7.6f}}); break;
        case Icon::Redo: arc(5.0f, -30.0f, -240.0f), shape({{7.6f, -1.8f}, {1.6f, -2.4f}, {5.6f, -7.6f}}); break;
        case Icon::Up: stroked({{-3.6f, 1.6f}, {0.0f, -2.0f}, {3.6f, 1.6f}}); break;
        case Icon::Down: stroked({{-3.6f, -1.6f}, {0.0f, 2.0f}, {3.6f, -1.6f}}); break;
        case Icon::Right: stroked({{-1.6f, -3.6f}, {2.0f, 0.0f}, {-1.6f, 3.6f}}); break;
        case Icon::Left: stroked({{1.6f, -3.6f}, {-2.0f, 0.0f}, {1.6f, 3.6f}}); break;
        case Icon::Close: stroked({{-3.6f, -3.6f}, {3.6f, 3.6f}}), stroked({{-3.6f, 3.6f}, {3.6f, -3.6f}}); break;
        case Icon::Search: a_.circle({x - 1.0f, y - 1.0f}, 4.2f, c, 1.5f), stroke(x + 2.2f, y + 2.2f, x + 5.4f, y + 5.4f, c, 1.7f); break;
        case Icon::Stop: fill({x - 5.0f, y - 5.0f, x + 5.0f, y + 5.0f}, c); break;
    }
}

void Lab::button(const Box& r, Id id, const std::wstring& label, bool on, std::function<void()> click, const wchar_t* tip, const wchar_t* keys) {
    Hot& h = hot(r, id, std::move(click));
    h.tip = tip, h.keys = keys;
    const bool o = over(id), press = down(id);
    round(r, 6.0f, on ? hex(0x1F6FEB, press ? 0.6f : o ? 1.0f : 0.82f) : hex(press ? theme::kBtnDown : o ? theme::kBtnHot : theme::kBtnFill));
    edge(r, 6.0f, on ? hex(0x388BFD) : hex(o ? theme::kBtnEdgeHot : theme::kBtnEdge));
    write(label, r, kFontButton, hex(on ? 0xFFFFFF : o ? theme::kText : theme::kBtnText));
}

void Lab::iconButton(const Box& r, Id id, Icon icon, std::function<void()> click, const wchar_t* tip, const wchar_t* keys, bool quiet, bool dead) {
    Hot& h = hot(r, id, std::move(click));
    h.tip = tip, h.keys = keys;
    const bool o = over(id) && !dead;
    if (!quiet) {
        round(r, 6.0f, hex(down(id) ? theme::kBtnDown : o ? theme::kBtnHot : theme::kBtnFill));
        edge(r, 6.0f, hex(o ? theme::kBtnEdgeHot : theme::kBtnEdge));
    } else if (o) {
        round(r, 5.0f, hex(theme::kInk, down(id) ? 0.12f : 0.07f));
    }
    drawIcon(icon, 0.5f * (r.left + r.right), 0.5f * (r.top + r.bottom), hex(dead ? theme::kFaint : o ? theme::kText : theme::kBtnText, dead ? 0.6f : 1.0f));
}

void Lab::link(float& right, float y, Id id, const std::wstring& label, std::function<void()> click, const wchar_t* tip, const wchar_t* keys) {
    const Box r = {right - widthOf(label, kFontSmall) - 10.0f, y, right, y + 20.0f};
    Hot&      h = hot(r, id, std::move(click));
    h.tip = tip, h.keys = keys;
    if (over(id)) round(r, 4.0f, hex(theme::kInk, down(id) ? 0.12f : 0.07f));
    write(label, {r.left + 5.0f, y, r.right, y + 20.0f}, kFontSmall, hex(over(id) ? theme::kText : theme::kMuted));
    right = r.left - 2.0f;
}

float Lab::chip(float x, float y, Id id, const std::wstring& label, bool on, std::function<void()> click, const wchar_t* tip, const wchar_t* keys) {
    const float w = widthOf(label, kFontSmall) + 16.0f;
    const Box   r = boxOf(x, y, w, 22.0f);
    Hot&        h = hot(r, id, std::move(click));
    h.tip = tip, h.keys = keys;
    const bool o = over(id);
    round(r, 5.0f, on ? hex(theme::kAccent, o ? 0.28f : 0.2f) : hex(o ? theme::kBtnHot : theme::kSurface, 0.94f));
    edge(r, 5.0f, on ? hex(theme::kAccent, 0.75f) : hex(o ? theme::kBtnEdgeHot : theme::kLine));
    write(label, {x + 8.0f, y, x + w, y + 22.0f}, kFontSmall, hex(on || o ? theme::kText : theme::kMuted));
    return w;
}

void Lab::tick(float x, float y, float width, Id id, const std::wstring& label, bool on, std::function<void()> click, const wchar_t* tip) {
    Hot& h = hot(boxOf(x - 4.0f, y, width + 8.0f, 24.0f), id, std::move(click));
    h.tip  = tip;
    if (over(id)) round(boxOf(x - 4.0f, y, width + 8.0f, 24.0f), 5.0f, hex(theme::kInk, 0.035f));
    const Box b = boxOf(x, y + 5.0f, 14.0f, 14.0f);
    round(b, 3.5f, on ? hex(theme::kAccent) : hex(theme::kField));
    edge(b, 3.5f, hex(on ? theme::kAccent : theme::kBtnEdgeHot), 1.2f);
    if (on) {
        scratch_ = {{x + 3.4f, y + 12.2f}, {x + 6.1f, y + 15.0f}, {x + 10.8f, y + 9.4f}};
        a_.polyline(scratch_, hex(theme::light ? 0xFFFFFF : 0x0D1117), 1.9f, a_.roundStroke_);
    }
    write(cut(label, width - 22.0f, kFontBody), {x + 22.0f, y, x + width + 10.0f, y + 24.0f}, kFontBody, hex(over(id) ? theme::kText : theme::kMuted));
}

void Lab::section(const std::wstring& title, float& y) {
    write(title, boxOf(sideX_, y, sideW_, 18.0f), kFontSection, hex(theme::kCaption));
    stroke(sideX_, y + 20.5f, sideX_ + sideW_, y + 20.5f, hex(theme::kLine));
    y += 26.0f;
}

bool Lab::folding(int which, const std::wstring& title, float& y) {
    const Id  id{wFold, which, 0};
    const Box r = boxOf(sideX_ - 6.0f, y - 3.0f, sideW_ + 12.0f, 24.0f);
    hot(r, id, [this, which] { folded_[which] = !folded_[which]; });
    if (over(id)) round(r, 5.0f, hex(theme::kInk, 0.035f));
    const Colour c = hex(over(id) ? theme::kMuted : theme::kCaption);
    write(title, boxOf(sideX_, y, sideW_, 18.0f), kFontSection, c);
    drawIcon(folded_[which] ? Icon::Right : Icon::Down, sideX_ + widthOf(title, kFontSection) + 11.0f, y + 9.5f, c);
    stroke(sideX_, y + 20.5f, sideX_ + sideW_, y + 20.5f, hex(theme::kLine));
    y += 26.0f;
    return !folded_[which];
}

// A value with its slider: drag it, turn it with the wheel, or click the number and type.
void Lab::dial(const Dial& d, float& y) {
    const ckt::Field&  f     = d.field;
    const float        L = sideX_, R = sideX_ + sideW_, x0 = L + dialLabel_ * sideW_, x1 = R - 0.27f * sideW_, cy = y + 0.5f * kRow;
    const Id           value{wValue, d.id.a, d.id.b};
    const std::wstring label = fromUtf8(f.label);
    const Box          row   = boxOf(L - 6.0f, y, sideW_ + 12.0f, kRow);
    auto               reset = [set = d.set, usual = d.usual] { set(usual); };
    Hot&               all   = hot(row, {wRow, d.id.a, d.id.b}, nullptr);
    all.cursor = IDC_ARROW, all.twice = reset, all.title = label, all.tip = fromUtf8(f.about);
    all.keys   = L"Click the number to type one: 4.7k, 100n, 2.2m  \u00B7  double-click: " + labValue(d.usual, f.unit, 4, true);
    const bool grabbed = down(d.id), o = grabbed || over(d.id) || over(all.id) || over(value);
    if (o) round(row, 6.0f, hex(theme::kInk, 0.035f));
    write(cut(label, x0 - 14.0f - L, kFontBody), {L, y, x0, y + kRow}, kFontBody, hex(o ? theme::kText : theme::kMuted));

    Hot& track = hot({x0 - 9.0f, y, x1 + 9.0f, y + kRow}, d.id, nullptr);
    track.twice = reset, track.title = label, track.tip = made_[made_.size() - 2].tip, track.keys = made_[made_.size() - 2].keys;
    track.drag = [this, d, x0, x1](float x, float, bool) {
        double v = fromSlider(d.field, static_cast<double>((x - x0) / (x1 - x0)));
        if (d.sold && v > 0.0 && GetKeyState(VK_SHIFT) >= 0) v = std::clamp(ckt::nearestE24(v), d.field.lo, d.field.hi);
        d.set(v);
    };
    track.wheel = [this, d](double notches, bool fine) { d.set(turned(d.field, d.value, notches, fine, d.sold)); };
    track.steps = true;
    const float u = static_cast<float>(toSlider(f, d.value)), kx = x0 + (x1 - x0) * u;
    round({x0, cy - 2.0f, x1, cy + 2.0f}, 2.0f, hex(theme::kTrack));
    if (kx > x0 + 0.5f) round({x0, cy - 2.0f, kx, cy + 2.0f}, 2.0f, hex(theme::kAccent, o ? 1.0f : 0.8f));
    const float kr = grabbed ? 7.5f : o ? 7.0f : 6.0f;
    a_.disc({kx, cy}, kr, hex(theme::kKnob));
    a_.circle({kx, cy}, kr, hex(theme::kAccent), 2.0f);

    const Box at{x1 + 12.0f, y + 2.0f, R + 4.0f, y + kRow - 2.0f};
    if (edit_ && edit_->id == value) return drawEdit(at, kFontBody), y += kRow, void();
    const std::wstring shown = labValue(d.value, f.unit, 5, true);
    Hot& number   = hot(at, value, [this, d, value] {
        beginEdit(value, labValue(d.value, d.field.unit, 6, true), [this, d](const std::wstring& t) {
            double v = 0.0;
            if (!typedValue(d.field, t, v)) return false;
            const double kept = std::clamp(v, d.field.lo, d.field.hi);
            if (kept != v) a_.showNotice(fromUtf8(d.field.label) + L" was kept within its range: " + labValue(d.field.lo, d.field.unit, 3, true) + L" to " + labValue(d.field.hi, d.field.unit, 3, true), true);
            d.set(kept);
            return true;
        });
    });
    number.cursor = IDC_IBEAM, number.title = label;
    number.tip    = L"From " + labValue(f.lo, f.unit, 3, true) + L" to " + labValue(f.hi, f.unit, 3, true) + L". Click to type a value: 4.7k, 4k7, 100n, 2.2m, 1e-6.";
    if (over(value)) round(at, 4.0f, hex(theme::kInk, 0.06f));
    write(shown, {x1 + 8.0f, y, R, y + kRow}, kFontValue, hex(theme::kText));
    y += kRow;
}

// ---- Lines that can be written ---------------------------------------------------------------------------------------------
void Lab::line(const Box& r, Id id, const std::wstring& shown, FontId font, const Colour& colour, std::function<bool(const std::wstring&)> apply, const std::wstring& tip) {
    if (edit_ && edit_->id == id) return drawEdit(r, font);
    Hot& h   = hot(r, id, [this, id, shown, apply] { beginEdit(id, shown, apply); });
    h.cursor = IDC_IBEAM, h.tip = tip;
    if (over(id)) round(r, 4.0f, hex(theme::kInk, 0.06f)), edge(r, 4.0f, hex(theme::kLine));
    write(cut(shown, r.right - r.left - 12.0f, font), {r.left + 6.0f, r.top, r.right, r.bottom}, font, colour);
}

void Lab::beginEdit(Id id, const std::wstring& text, std::function<bool(const std::wstring&)> apply) {
    if (!endEdit(true)) endEdit(false);
    edit_        = std::make_unique<Edit>();
    edit_->id    = id;
    edit_->apply = std::move(apply);
    edit_->since = now_;
    edit_->text.set(text);
    edit_->text.all();
    codeFocus_ = false;
}

bool Lab::endEdit(bool apply) {
    if (!edit_) return true;
    std::unique_ptr<Edit> e = std::move(edit_);
    if (e->id == Id{wSearch, 0, 0} && !apply) search_.clear();
    if (apply && e->apply && !e->apply(e->text.text())) {
        if (!edit_) edit_ = std::move(e);
        return false;
    }
    return true;
}

void Lab::drawEdit(const Box& r, FontId font) {
    Edit&               e = *edit_;
    const std::wstring& s = e.text.lines()[0];
    round(r, 4.0f, hex(theme::kField));
    edge(r, 4.0f, hex(e.bad ? theme::kBad : theme::kAccent), 1.4f);
    const float room = r.right - r.left - 12.0f;
    auto        upTo = [&](int col) { return widthOf(s.substr(0, static_cast<size_t>(col)), font); };
    const float at   = upTo(e.text.caret().col);
    e.scroll         = std::clamp(e.scroll, std::max(0.0f, at - room), at);
    const float x    = r.left + 6.0f - e.scroll, y0 = 0.5f * (r.top + r.bottom) - 8.5f;
    clip({r.left + 3.0f, r.top, r.right - 3.0f, r.bottom});
    if (e.text.chosen()) fill({x + upTo(e.text.from().col), y0, x + upTo(e.text.to().col), y0 + 17.0f}, hex(theme::kAccent, 0.32f));
    write(s, {x, r.top, x + 2000.0f, r.bottom}, font, hex(theme::kText));
    if (std::fmod(now_ - e.since, 1.06) < 0.53) fill({x + at, y0, x + at + 1.3f, y0 + 17.0f}, hex(theme::kText));
    unclip();
    Hot& h   = hot(r, {wEdit, 0, 0}, nullptr);
    h.cursor = IDC_IBEAM;
    h.drag   = [this, x, font](float mx, float, bool first) {
        if (!edit_) return;
        const std::wstring t = edit_->text.lines()[0];
        int                col = 0;
        for (float was = 0.0f; col < static_cast<int>(t.size()); ++col) {
            const float next = widthOf(t.substr(0, static_cast<size_t>(col) + 1), font);
            if (mx - x < 0.5f * (was + next)) break;
            was = next;
        }
        edit_->text.go({0, col}, !first || GetKeyState(VK_SHIFT) < 0);
        edit_->since = now_;
    };
    h.twice = [this] {
        if (edit_) edit_->text.word(edit_->text.caret());
    };
}

// ---- Menus and tooltips ----------------------------------------------------------------------------------------------------
void Lab::openMenu(const Box& by, float width, std::vector<Item> items) {
    menu_.open = true, menu_.by = by, menu_.width = width, menu_.items = std::move(items), menu_.scroll = 0.0f;
}

void Lab::drawMenu() {
    const float W = a_.clientW_, H = a_.clientH_, rowH = 25.0f;
    float       full = 10.0f;
    for (const Item& i : menu_.items) full += i.head ? rowH + 2.0f : rowH;
    const float below = H - menu_.by.bottom - 10.0f, above = menu_.by.top - 10.0f;
    const bool  under = full <= below || below >= above;
    const float h = std::min(full, under ? below : above), x = std::clamp(menu_.by.left, 6.0f, std::max(6.0f, W - menu_.width - 6.0f));
    const Box   r = boxOf(x, under ? menu_.by.bottom + 4.0f : menu_.by.top - 4.0f - h, menu_.width, h);
    menu_.most    = std::max(0.0f, full - h);
    menu_.scroll  = std::clamp(menu_.scroll, 0.0f, menu_.most);
    Hot& around   = hot({0.0f, 0.0f, W, H}, {wMenu, 0, 0}, nullptr);
    around.cursor = IDC_ARROW;
    around.drag   = [this](float, float, bool) { menu_.open = false; };
    round({r.left + 2.0f, r.top + 4.0f, r.right + 2.0f, r.bottom + 4.0f}, 8.0f, hex(0x000000, theme::kShadowAlpha));
    round(r, 8.0f, hex(theme::kSurface, 0.99f));
    edge(r, 8.0f, hex(theme::kLine));
    hot(r, {wMenu, 1, 0}, nullptr).cursor = IDC_ARROW;
    clip({r.left, r.top + 4.0f, r.right, r.bottom - 4.0f});
    float y = r.top + 5.0f - menu_.scroll;
    for (size_t i = 0; i < menu_.items.size(); ++i) {
        const Item& m = menu_.items[i];
        const Id    id{wItem, static_cast<int>(i), 0};
        const Box   q = boxOf(r.left + 5.0f, y, menu_.width - 10.0f, rowH);
        if (m.head) {
            write(cut(m.label, menu_.width - 24.0f, kFontSection), boxOf(q.left + 8.0f, y + 3.0f, menu_.width, rowH), kFontSection, hex(theme::kCaption));
            y += rowH + 2.0f;
            continue;
        }
        Hot& h2 = hot(q, id, [this, act = m.act] {
            menu_.open = false;
            if (act) act();
        });
        h2.tip  = m.tip;
        if (over(id)) round(q, 5.0f, hex(theme::kAccent, 0.18f));
        if (m.on) {
            scratch_ = {{q.left + 7.0f, y + 13.0f}, {q.left + 10.0f, y + 16.0f}, {q.left + 15.0f, y + 9.0f}};
            a_.polyline(scratch_, hex(theme::kAccent), 1.8f, a_.roundStroke_);
        }
        const float hint = m.hint.empty() ? 0.0f : widthOf(m.hint, kFontSmall);
        write(cut(m.label, menu_.width - 42.0f - hint, kFontBody), {q.left + 22.0f, y, q.right, y + rowH}, kFontBody, hex(theme::kText));
        write(m.hint, {q.left, y, q.right - 8.0f, y + rowH}, kFontSmallRight, hex(theme::kFaint));
        y += rowH;
    }
    unclip();
}

void Lab::drawTip() {
    if (hover_ == Id{} || hover_ == used_ || held() || carried_.on || a_.pictureWanted_ || a_.gifRecording_ || !a_.mouseInside_ || now_ - hoverT_ < 0.6 || (menu_.open && hover_.what != wItem)) return;
    const Hot* h = nullptr;
    for (const Hot& k : hots_)
        if (k.id == hover_) h = &k;
    if (!h || (h->tip.empty() && h->title.empty())) return;
    const float               w = 304.0f, inner = w - 24.0f, lh = 16.5f;
    std::vector<std::wstring> about, keys;
    for (size_t from = 0; from < h->tip.size();) {
        const size_t end = std::min(h->tip.find(L'\n', from), h->tip.size());
        for (std::wstring& l : a_.wrapText(h->tip.substr(from, end - from), inner, kFontSmall)) about.push_back(std::move(l));
        from = end + 1;
    }
    if (!h->keys.empty()) keys = a_.wrapText(h->keys, inner, kFontSmall);
    const float H = 18.0f + (h->title.empty() ? 0.0f : 20.0f) + lh * static_cast<float>(about.size()) + (keys.empty() ? 0.0f : 5.0f + lh * static_cast<float>(keys.size()));
    // Beside the shelf and the side panel, else under what it is about.
    float x = std::clamp(h->at.left, 8.0f, std::max(8.0f, a_.clientW_ - 8.0f - w)), y = h->at.bottom + 8.0f;
    if (hover_.what != wItem && h->at.right <= shelf_.right + 1.0f && h->at.top > bar_.bottom) x = shelf_.right + 8.0f, y = h->at.top;
    else if (h->at.left >= side_.left - 1.0f && h->at.top > bar_.bottom && side_.right > side_.left) x = side_.left - 10.0f - w, y = h->at.top - 4.0f;
    else if (y + H > a_.clientH_ - 8.0f) y = h->at.top - 8.0f - H;
    y = std::clamp(y, 8.0f, std::max(8.0f, a_.clientH_ - 8.0f - H));
    round(boxOf(x + 2.0f, y + 4.0f, w, H), 8.0f, hex(0x000000, theme::kShadowAlpha));
    round(boxOf(x, y, w, H), 8.0f, hex(theme::kSurface, 0.98f));
    edge(boxOf(x, y, w, H), 8.0f, hex(theme::kLine));
    y += 9.0f;
    if (!h->title.empty()) write(cut(h->title, inner, kFontKey), boxOf(x + 12.0f, y - 1.0f, inner, 20.0f), kFontKey, hex(theme::kText)), y += 20.0f;
    for (const std::wstring& l : about) write(l, boxOf(x + 12.0f, y, inner + 12.0f, lh), kFontSmall, hex(theme::kText, 0.9f)), y += lh;
    if (!keys.empty()) y += 5.0f;
    for (const std::wstring& l : keys) write(l, boxOf(x + 12.0f, y, inner + 12.0f, lh), kFontSmall, hex(theme::kFaint)), y += lh;
}

// ---- The bar at the top ----------------------------------------------------------------------------------------------------
void Lab::drawBar() {
    fill(bar_, hex(theme::kPanel));
    stroke(0.0f, bar_.bottom - 0.5f, bar_.right, bar_.bottom - 0.5f, hex(theme::kLine));
    hot(bar_, {wBar, 0, 0}, nullptr).cursor = IDC_ARROW;
    const bool  narrow = bar_.right < 1330.0f, tight = bar_.right < 1120.0f;
    const float y = 8.0f, h = 30.0f;
    float       x = 8.0f;
    {
        const std::wstring label = L"Pendulum";
        const Box          r     = boxOf(x, y, widthOf(label, kFontBody) + 26.0f, h);
        const Id           id{wBar, 1, 0};
        Hot&               b = hot(r, id, [this] { a_.openLab(false); });
        b.tip = L"Back to the pendulum. The circuit stays as it is and waits.", b.keys = L"E or Esc";
        if (over(id)) round(r, 5.0f, hex(theme::kInk, 0.07f));
        const Colour c = hex(over(id) ? theme::kText : theme::kMuted);
        drawIcon(Icon::Left, x + 9.0f, y + 0.5f * h, c);
        write(label, {x + 18.0f, y, r.right, y + h}, kFontBody, c);
        x = r.right + 8.0f;
    }
    stroke(x, y + 4.0f, x, y + h - 4.0f, hex(theme::kLine));
    x += 6.0f;
    const float titleW = tight ? 130.0f : narrow ? 170.0f : 250.0f;
    line(boxOf(x, y + 2.0f, titleW, h - 4.0f), {wBar, 2, 0}, sheet_.title.empty() ? L"A new circuit" : fromUtf8(sheet_.title), kFontKey, hex(theme::kText),
         [this](const std::wstring& t) {
             before(L"the title", "title");
             sheet_.title = toUtf8(t);
             return true;
         },
         L"The name of this circuit: click to write another.");
    x += titleW + 10.0f;

    iconButton(boxOf(x, y, 38.0f, h), {wBar, 3, 0}, paused_ ? Icon::Play : Icon::Pause, [this] { pause(!paused_); }, paused_ ? L"Lets the time go on." : L"Stops the time. You can still measure, wire and change values.", L"Space");
    iconButton(boxOf(x + 42.0f, y, 32.0f, h), {wBar, 4, 0}, Icon::Restart, [this] { restart(); }, L"Switches everything off and on again: the time starts at 0, capacitors are as they were, burnt parts are whole, programs start.", L"R");
    iconButton(boxOf(x + 78.0f, y, 32.0f, h), {wBar, 5, 0}, Icon::Step, [this] { step(); }, L"Stops, and goes on by one picture: 1/60 of what one second shows.", L"S or \u2192");
    x += 124.0f;

    // The speed: from a billionth of real time to ten times as fast.
    const float  w = tight ? 84.0f : 128.0f, cy = y + 0.5f * h;
    const Id     id{wBar, 6, 0};
    const double u = std::clamp((std::log10(speed_) + 9.0) / 10.0, 0.0, 1.0);
    Hot&         slide = hot(boxOf(x - 8.0f, y, w + 16.0f, h), id, nullptr);
    slide.title = L"Speed", slide.tip = L"How much of the circuit's time passes in one second of yours. Mains needs 20 ms for a wave, a radio signal less than a millionth of a second: slow the time down until you can watch.";
    slide.keys  = L"+ and \u2212  \u00B7  double-click: the speed that suits this circuit";
    slide.drag  = [this, x, w](float mx, float, bool) { setSpeed(std::pow(10.0, std::clamp(static_cast<double>((mx - x) / w), 0.0, 1.0) * 10.0 - 9.0)); };
    slide.wheel = [this](double n, bool fine) { setSpeed(speed_ * std::pow(fine ? 1.05 : 1.25, n)); };
    slide.twice = [this] { autoTime(); };
    round({x, cy - 2.0f, x + w, cy + 2.0f}, 2.0f, hex(theme::kTrack));
    const float real = x + w * 0.9f, kx = x + w * static_cast<float>(u);
    stroke(real, cy + 5.0f, real, cy + 9.0f, hex(theme::kMuted));
    round({x, cy - 2.0f, kx, cy + 2.0f}, 2.0f, hex(theme::kAccent, over(id) || down(id) ? 1.0f : 0.8f));
    a_.disc({kx, cy}, over(id) || down(id) ? 7.0f : 6.0f, hex(theme::kKnob));
    a_.circle({kx, cy}, over(id) || down(id) ? 7.0f : 6.0f, hex(theme::kAccent), 2.0f);
    x += w + 14.0f;
    const bool   lags  = !paused_ && pace_ < 0.85 && live_.error().empty();
    const float  textW = 118.0f;
    line(boxOf(x - 6.0f, y - 1.0f, textW, 17.0f), {wBar, 7, 0}, speedText(speed_), kFontSmall, hex(theme::kText),
         [this](const std::wstring& t) {
             double v = 1.0;
             if (t.find(L"real") == std::wstring::npos && (!ckt::parseValue(toUtf8(t.substr(0, t.find(L" a "))), v) || v <= 0.0)) return false;
             setSpeed(v);
             return true;
         },
         L"Click to type a speed, for example 5 ms (a second), or 1 for real time.");
    if (lags) write(L"manages " + steady({wBar, 8, 0}, [&] { return labValue(speed_ * pace_, "s", 2, true); }), boxOf(x, y + 15.0f, textW, 15.0f), kFontSmall, hex(theme::kWarn));
    else a_.liveText(paused_ ? L"stopped at " + labValue(live_.time(), "s", 5) : L"t = " + labValue(live_.time(), "s", 3), boxOf(x, y + 15.0f, textW + 20.0f, 15.0f), kFontSmall, hex(paused_ ? theme::kWarn : theme::kMuted));
    x += textW + 14.0f;

    // From the right: help, theme, text size, files.
    float right = bar_.right - 8.0f;
    const float ly = y + 5.0f;
    link(right, ly, {wBar, 20, 0}, L"Help", [this] { a_.showHelp_ = true; }, L"The keys, and how it works.", L"H or F1");
    if (!narrow) {
        link(right, ly, {wBar, 21, 0}, L"A+", [this] { a_.setTextSize(a_.textSize_ + 0.1f); }, L"Larger text.", L"Ctrl+=");
        link(right, ly, {wBar, 22, 0}, L"A\u2212", [this] { a_.setTextSize(a_.textSize_ - 0.1f); }, L"Smaller text.", L"Ctrl+\u2212");
        link(right, ly, {wBar, 23, 0}, theme::light ? L"Dark" : L"Light", [this] { a_.setTheme(!theme::light); }, L"Dark or light colours.", L"L");
    }
    link(right, ly, {wBar, 24, 0}, L"More \u25BE", [this, at = right, narrow, tight] {
        std::vector<Item> m;
        if (tight) m.push_back({L"Ready circuits", L"G", [this] { gallery_ = true; }}), m.push_back({L"New", L"Ctrl+N", [this] { newCircuit(); }});
        if (narrow) m.push_back({L"Open\u2026", L"Ctrl+O", [this] { openDialog(); }}), m.push_back({L"Save\u2026", L"Ctrl+S", [this] { saveDialog(false); }});
        m.push_back({L"Export for SPICE\u2026", L"", [this] { saveDialog(true); }, false, false, L"Writes the circuit as a netlist, which ngspice, LTspice and others read."});
        m.push_back({L"Export the scope as CSV\u2026", L"Ctrl+E", [this] { csvDialog(); }, false, false, L"A table of what the scope holds, for a spreadsheet or Python."});
        m.push_back({L"Save a picture", L"F12", [this] { a_.pictureWanted_ = true; }});
        m.push_back({L"American symbols", L"U", [this] { american_ = !american_; }, american_});
        if (narrow) {
            m.push_back({theme::light ? L"Dark colours" : L"Light colours", L"L", [this] { a_.setTheme(!theme::light); }});
            m.push_back({L"Larger text", L"Ctrl+=", [this] { a_.setTextSize(a_.textSize_ + 0.1f); }}), m.push_back({L"Smaller text", L"Ctrl+\u2212", [this] { a_.setTextSize(a_.textSize_ - 0.1f); }});
        }
        openMenu({at - 40.0f, 12.0f, at, 34.0f}, 250.0f, std::move(m));
    });
    if (!narrow) {
        link(right, ly, {wBar, 25, 0}, L"Save", [this] { saveDialog(false); }, L"Saves the circuit as a small text file.", L"Ctrl+S");
        link(right, ly, {wBar, 26, 0}, L"Open", [this] { openDialog(); }, L"Opens a circuit, or a program (.ino, .py, .hex) for the computer that is picked. You can also drop the file on the window.", L"Ctrl+O");
    }
    if (!tight) {
        link(right, ly, {wBar, 27, 0}, L"New", [this] { newCircuit(); }, L"An empty sheet. Ctrl+Z brings this circuit back.", L"Ctrl+N");
        right -= 4.0f;
        const float bw = widthOf(L"Ready circuits", kFontButton) + 22.0f;
        button({right - bw, y, right, y + h}, {wBar, 28, 0}, L"Ready circuits", gallery_, [this] { gallery_ = !gallery_; }, L"Circuits to start from: from an LED to a radio wave in a cable, and programs for the mini-computers.", L"G");
        right -= bw + 8.0f;
    }
    iconButton(boxOf(right - 28.0f, y, 28.0f, h), {wBar, 29, 0}, Icon::Redo, [this] { undoRedo(true); }, L"Does the last change again.", L"Ctrl+Y", true, redo_.empty());
    iconButton(boxOf(right - 58.0f, y, 28.0f, h), {wBar, 30, 0}, Icon::Undo, [this] { undoRedo(false); }, undo_.empty() ? L"Nothing to undo." : L"Takes the last change back.", L"Ctrl+Z", true, undo_.empty());
}

// ---- The shelf of parts ----------------------------------------------------------------------------------------------------
// Those of the group chosen; or, while something is searched for, all that it fits, the closest first.
std::vector<ckt::Is> Lab::tiles() const {
    if (search_.find_first_not_of(L' ') != std::wstring::npos) return ckt::findKinds(toUtf8(search_));
    std::vector<ckt::Is> out;
    for (int i = 0; i < ckt::kKinds; ++i)
        if (ckt::kindOf(static_cast<ckt::Is>(i)).group == shelfGroup_) out.push_back(static_cast<ckt::Is>(i));
    return out;
}

void Lab::openSearch() {
    search_.clear();
    shelfScroll_ = 0.0f;
    beginEdit({wSearch, 0, 0}, L"", [this](const std::wstring&) {  // Enter: takes the first one found
        const std::vector<ckt::Is> found = tiles();
        const bool                 any   = !search_.empty() && !found.empty();
        search_.clear();
        if (any) carry(found.front(), false);
        return true;
    });
}

void Lab::drawShelf() {
    fill(shelf_, hex(theme::kPanel));
    stroke(shelf_.right - 0.5f, shelf_.top, shelf_.right - 0.5f, shelf_.bottom, hex(theme::kLine));
    hot(shelf_, {wShelf, 0, 0}, nullptr).cursor = IDC_ARROW;
    const float L = shelf_.left + 10.0f, W = shelf_.right - shelf_.left - 20.0f;
    float       y = shelf_.top + 10.0f;
    const Box   box = boxOf(L, y, W, 28.0f);
    const bool  searching = edit_ && edit_->id == Id{wSearch, 0, 0};
    if (searching) {
        drawEdit(box, kFontBody);
        search_ = edit_->text.text();
        if (search_.empty()) write(L"What are you looking for?", {box.left + 9.0f, box.top, box.right, box.bottom}, kFontBody, hex(theme::kFaint));
    } else {
        const Id id{wSearch, 1, 0};
        Hot&     h = hot(box, id, [this] { openSearch(); });
        h.cursor = IDC_IBEAM, h.tip = L"Finds a part by its name, a component's number (2N3904) or what it does.", h.keys = L"A or /  \u00B7  Enter takes the first one found";
        round(box, 5.0f, hex(theme::kField));
        edge(box, 5.0f, hex(over(id) ? theme::kBtnEdgeHot : theme::kLine));
        drawIcon(Icon::Search, box.left + 15.0f, box.top + 14.0f, hex(theme::kFaint));
        write(L"Find a part", {box.left + 28.0f, box.top, box.right, box.bottom}, kFontBody, hex(theme::kFaint));
    }
    y += 36.0f;
    // The groups: as many in a row as fit, each as wide as its name asks for.
    float wide[ckt::kGroups] = {};
    for (int g = 0; g < ckt::kGroups; ++g) wide[g] = widthOf(fromUtf8(ckt::kGroupNames[g]), kFontSmall) + 10.0f;
    for (int g = 0; g < ckt::kGroups;) {
        int   end = g;
        float sum = 0.0f;
        while (end < ckt::kGroups && (end == g || sum + wide[end] + 4.0f * static_cast<float>(end - g) <= W)) sum += wide[end++];
        const float more = end < ckt::kGroups || end - g > 2 ? (W - 4.0f * static_cast<float>(end - g - 1) - sum) / static_cast<float>(end - g) : 0.0f;
        float       x    = L;
        for (; g < end; ++g) {
            const Box  r = boxOf(x, y, wide[g] + more, 23.0f);
            const Id   id{wGroup, g, 0};
            const bool on = g == shelfGroup_ && search_.empty(), o = over(id);
            hot(r, id, [this, g] {
                if (edit_ && edit_->id == Id{wSearch, 0, 0}) endEdit(false);
                shelfGroup_ = g, shelfScroll_ = 0.0f, search_.clear();
            });
            round(r, 5.0f, on ? hex(theme::kAccent, 0.2f) : hex(o ? theme::kBtnHot : theme::kBtnFill));
            edge(r, 5.0f, on ? hex(theme::kAccent, 0.75f) : hex(o ? theme::kBtnEdgeHot : theme::kBtnEdge));
            write(fromUtf8(ckt::kGroupNames[g]), r, kFontSmallCenter, hex(on || o ? theme::kText : theme::kMuted));
            x += wide[g] + more + 4.0f;
        }
        y += 26.0f;
    }
    y += 6.0f;
    // The parts of the group, or what was found.
    const std::vector<ckt::Is> all  = tiles();
    const float                foot = 40.0f, tw = 0.5f * (W - 6.0f), th = 72.0f;
    const Box                  room{shelf_.left, y, shelf_.right - 1.0f, shelf_.bottom - foot};
    const int                  rows = (static_cast<int>(all.size()) + 1) / 2;
    shelfMost_   = std::max(0.0f, static_cast<float>(rows) * (th + 6.0f) - (room.bottom - room.top));
    shelfScroll_ = std::clamp(shelfScroll_, 0.0f, shelfMost_);
    clip(room);
    for (size_t i = 0; i < all.size(); ++i) {
        const ckt::Kind& k = ckt::kindOf(all[i]);
        const Box        r = boxOf(L + static_cast<float>(i % 2) * (tw + 6.0f), y + static_cast<float>(i / 2) * (th + 6.0f) - shelfScroll_, tw, th);
        if (r.bottom < room.top || r.top > room.bottom) continue;
        const Id id{wTile, static_cast<int>(all[i]), 0};
        Hot&     h = hot(r, id, nullptr);
        h.title    = fromUtf8(k.name), h.tip = fromUtf8(std::string(k.brief) + "\n" + k.about);
        h.keys     = L"Drag it onto the sheet, or click it and then the place  \u00B7  R turns it, X mirrors it, Shift+click places several";
        h.drag     = [this, is = all[i]](float x, float py, bool first) {
            if (first) {
                if (edit_ && edit_->id == Id{wSearch, 0, 0}) endEdit(false);
                carry(is, true);
            }
            moveCarried(x, py);
        };
        const bool o = over(id) || (carried_.on && carried_.part.is == all[i]);
        round(r, 6.0f, hex(o ? theme::kBtnHot : theme::kCard));
        edge(r, 6.0f, hex(carried_.on && carried_.part.is == all[i] ? theme::kAccent : o ? theme::kBtnEdgeHot : theme::kLine));
        drawTile(all[i], {r.left + 8.0f, r.top + 6.0f, r.right - 8.0f, r.bottom - 21.0f});
        const std::wstring whole = fromUtf8(k.name);
        write(cut(widthOf(whole, kFontSmall) > tw - 8.0f ? shortName(all[i]) : whole, tw - 6.0f, kFontSmall), {r.left, r.bottom - 20.0f, r.right, r.bottom - 3.0f}, kFontSmallCenter, hex(o ? theme::kText : theme::kMuted));
    }
    if (all.empty()) paragraph(L"No part is called that. Try \u201Cregulator\u201D, \u201C555\u201D or \u201CArduino\u201D.", L, y + 6.0f, W, kFontSmall, hex(theme::kFaint));
    unclip();
    if (shelfMost_ > 0.0f) {  // how far it is scrolled
        const float full = room.bottom - room.top, part = full * full / (full + shelfMost_), at = room.top + (full - part) * shelfScroll_ / shelfMost_;
        round(boxOf(shelf_.right - 5.5f, at, 3.0f, part), 1.5f, hex(theme::kInk, 0.16f));
    }
    stroke(shelf_.left, room.bottom + 0.5f, shelf_.right, room.bottom + 0.5f, hex(theme::kLine));
    write(carried_.on ? L"Click where it is to go" : L"Drag a part onto the sheet.", boxOf(L, room.bottom + 4.0f, W, 16.0f), kFontSmall, hex(theme::kMuted));
    write(carried_.on ? L"R turns, X mirrors, Esc lets go" : L"From a pin, drag a wire.", boxOf(L, room.bottom + 20.0f, W, 16.0f), kFontSmall, hex(theme::kFaint));
}

// ---- The ready circuits ----------------------------------------------------------------------------------------------------
// A whole circuit, small.
void Lab::drawMiniature(const ckt::Sheet& s, const Box& r) {
    const ckt::Rect b = s.bounds();
    if (b.x1 <= b.x0) return;
    const float k = std::min({(r.right - r.left) / static_cast<float>((b.x1 - b.x0) * kStep), (r.bottom - r.top) / static_cast<float>((b.y1 - b.y0) * kStep), 0.8f});
    D2D1_MATRIX_3X2_F was;
    a_.dc_->GetTransform(&was);
    a_.dc_->SetTransform(D2D1::Matrix3x2F::Translation(-static_cast<float>(0.5 * (b.x0 + b.x1)) * kStep, -static_cast<float>(0.5 * (b.y0 + b.y1)) * kStep) * D2D1::Matrix3x2F::Scale(k, k) *
                         D2D1::Matrix3x2F::Translation(0.5f * (r.left + r.right), 0.5f * (r.top + r.bottom)) * *D2D1::Matrix3x2F::ReinterpretBaseType(&was));
    thick_ = std::max(1.0f, 0.55f / k);
    std::set<ckt::Spot> ends;
    std::vector<Point>  pts;
    for (const ckt::Wire& w : s.wires) {
        pts.clear();
        for (const ckt::Spot& q : w.pts) pts.push_back({static_cast<float>(q.x) * kStep, static_cast<float>(q.y) * kStep});
        a_.polyline(pts, hex(theme::kAccent, 0.85f), 1.8f * thick_, a_.roundStroke_);
        ends.insert(w.pts.front()), ends.insert(w.pts.back());
    }
    const Colour ink = hex(theme::kText, 0.9f);
    for (const ckt::Part& p : s.parts) {
        if (p.is == ckt::Is::Note) continue;
        if (ckt::isBoard(p.is))
            for (size_t i = 0; i < p.kind().pins.size(); ++i) {
                const ckt::Spot q = p.pin(static_cast<int>(i)), c = p.place(p.kind().pins[i].x > 0 ? 6 : -6, p.kind().pins[i].y);
                if (ends.count(q)) a_.line({static_cast<float>(q.x) * kStep, static_cast<float>(q.y) * kStep}, {static_cast<float>(c.x) * kStep, static_cast<float>(c.y) * kStep}, hex(theme::kAccent, 0.85f), 1.8f * thick_, a_.roundStroke_);
            }
        drawSymbol(p, -1, 1.0f, isCard(p.is) || p.is == ckt::Is::Led || p.is == ckt::Is::Rgb || p.is == ckt::Is::Solar ? nullptr : &ink, true);
    }
    thick_ = 1.0f;
    a_.dc_->SetTransform(was);
}

// Some bring a file from this program's own folder along: the network that was trained last.
void Lab::openExample(const ckt::Example& e) {
    ckt::Sheet  s = e.make();
    std::string bytes;
    if (e.brings && readFile(exeDirectory() + fromUtf8(e.brings), bytes))
        for (ckt::Part& p : s.parts)
            if (ckt::isBoard(p.is)) p.files.put(e.brings, bytes);
    load(std::move(s), fromUtf8(std::string("opening ") + e.title));
    if (e.brings && bytes.empty()) a_.showNotice(fromUtf8(e.brings) + L" is not beside this program. Train one with ppo_train.exe, or give the computer one of yours: + File.", true);
}

// The picture of a ready circuit, drawn once into a bitmap of its own.
ID2D1Bitmap1* Lab::thumb(size_t i, float w, float h, bool make) {
    const float key = a_.dpi_ * (theme::light ? -1.0f : 1.0f) * (american_ ? 1.5f : 1.0f);
    if (thumbs_.size() != ckt::examples().size() || thumbKey_ != key) {
        for (ID2D1Bitmap1*& b : thumbs_) safeRelease(b);
        thumbs_.assign(ckt::examples().size(), nullptr);
        thumbKey_ = key;
    }
    if (thumbs_[i] || !make) return thumbs_[i];
    const float             s = a_.dpi_ / 96.0f;
    D2D1_BITMAP_PROPERTIES1 bp{};
    bp.pixelFormat   = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
    bp.dpiX = bp.dpiY = a_.dpi_;
    bp.bitmapOptions  = D2D1_BITMAP_OPTIONS_TARGET;
    if (FAILED(a_.dc_->CreateBitmap(D2D1::SizeU(static_cast<UINT32>(std::ceil(w * s)), static_cast<UINT32>(std::ceil(h * s))), nullptr, 0, &bp, &thumbs_[i]))) return nullptr;
    D2D1_MATRIX_3X2_F was;
    a_.dc_->GetTransform(&was);
    a_.dc_->SetTarget(thumbs_[i]);
    a_.dc_->SetTransform(D2D1::Matrix3x2F::Identity());
    const D2D1_COLOR_F clear{0.0f, 0.0f, 0.0f, 0.0f};
    a_.dc_->Clear(&clear);
    drawMiniature(ckt::examples()[i].make(), {8.0f, 7.0f, w - 8.0f, h - 7.0f});
    a_.dc_->SetTarget(a_.target_);
    a_.dc_->SetTransform(was);
    return thumbs_[i];
}

void Lab::drawGallery() {
    const float W = a_.clientW_, H = a_.clientH_, w = std::min(1180.0f, W - 60.0f), h = std::min(800.0f, H - 50.0f);
    const Box   r = boxOf(0.5f * (W - w), 0.5f * (H - h), w, h);
    fill({0.0f, 0.0f, W, H}, hex(0x000000, theme::light ? 0.35f : 0.6f));
    hot({0.0f, 0.0f, W, H}, {wGallery, 0, 0}, [this] { gallery_ = false; }).cursor = IDC_ARROW;
    round(r, 12.0f, hex(theme::kPanel));
    edge(r, 12.0f, hex(theme::kLine));
    hot(r, {wGallery, 1, 0}, nullptr).cursor = IDC_ARROW;
    write(L"Ready circuits", boxOf(r.left + 24.0f, r.top + 14.0f, 400.0f, 28.0f), kFontTitle, hex(theme::kText));
    write(L"Each one is running as soon as you open it. Change it, break it, build on it: Ctrl+Z brings back what you had.", boxOf(r.left + 24.0f, r.top + 42.0f, w - 80.0f, 18.0f), kFontSmall, hex(theme::kMuted));
    iconButton(boxOf(r.right - 44.0f, r.top + 14.0f, 28.0f, 28.0f), {wGallery, 2, 0}, Icon::Close, [this] { gallery_ = false; }, L"", L"", true);
    const Box room{r.left + 1.0f, r.top + 70.0f, r.right - 1.0f, r.bottom - 8.0f};
    const int columns = std::clamp(static_cast<int>((w - 36.0f) / 222.0f), 2, 5);
    const float gap = 12.0f, cw = (w - 48.0f - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns), picture = 104.0f, ch = picture + 60.0f;
    clip(room);
    float       y = room.top + 4.0f - galleryScroll_, top = y;
    int         column = 0;
    std::string group;
    missing_ = false;
    const double until = nowSeconds() + 0.012;  // (they are drawn once, as many in each frame as there is time for)
    for (size_t i = 0; i < ckt::examples().size(); ++i) {
        const ckt::Example& e = ckt::examples()[i];
        if (group != e.group) {
            if (column) y += ch + gap;
            column = 0, group = e.group;
            write(fromUtf8(group), boxOf(r.left + 24.0f, y, 400.0f, 18.0f), kFontSection, hex(theme::kCaption));
            y += 24.0f;
        }
        const Box q = boxOf(r.left + 24.0f + static_cast<float>(column) * (cw + gap), y, cw, ch);
        if (q.bottom > room.top && q.top < room.bottom) {
            const Id id{wExample, static_cast<int>(i), 0};
            hot(q, id, [this, i] {
                gallery_ = false;
                openExample(ckt::examples()[i]);
            });
            round(q, 8.0f, hex(over(id) ? theme::kBtnHot : theme::kCard));
            edge(q, 8.0f, hex(over(id) ? theme::kAccent : theme::kLine), over(id) ? 1.4f : 1.0f);
            if (ID2D1Bitmap1* b = thumb(i, cw - 2.0f, picture, nowSeconds() < until)) a_.dc_->DrawBitmap(b, boxOf(q.left + 1.0f, q.top + 1.0f, cw - 2.0f, picture), 1.0f, D2D1_INTERPOLATION_MODE_LINEAR);
            else missing_ = true;
            stroke(q.left + 10.0f, q.top + picture + 1.0f, q.right - 10.0f, q.top + picture + 1.0f, hex(theme::kLine));
            write(cut(fromUtf8(e.title), cw - 20.0f, kFontKey), boxOf(q.left + 10.0f, q.top + picture + 4.0f, cw - 16.0f, 20.0f), kFontKey, hex(theme::kText));
            float ty = q.top + picture + 24.0f;
            for (const std::wstring& l : a_.wrapText(fromUtf8(e.brief), cw - 20.0f, kFontSmall)) write(l, boxOf(q.left + 10.0f, ty, cw, 15.0f), kFontSmall, hex(theme::kMuted)), ty += 15.0f;
        }
        if (++column == columns) column = 0, y += ch + gap;
    }
    if (column) y += ch + gap;
    unclip();
    galleryMost_   = std::max(0.0f, y - top - (room.bottom - room.top) + 6.0f);
    galleryScroll_ = std::clamp(galleryScroll_, 0.0f, galleryMost_);
    if (galleryMost_ > 0.0f) {
        const float full = room.bottom - room.top, part = full * full / (full + galleryMost_), at = room.top + (full - part) * galleryScroll_ / galleryMost_;
        round(boxOf(r.right - 9.0f, at, 4.0f, part), 2.0f, hex(theme::kInk, 0.2f));
    }
}

}  // namespace dpapp
