// app/lab_symbols.cpp - the circuit lab's symbols: as circuit diagrams have them (IEC, or the American ones), with what each
// part is doing at the moment - a lever that closes, a shaft that turns, an LED that glows - and the mini-computers as boards.
#include "lab.hpp"

namespace dpapp {

namespace {

constexpr float kBody = 1.7f, kLead = 2.0f, kFine = 1.1f;  // DIPs: how wide lines are

constexpr uint32_t kLedColours[7] = {0xFF4A3D, 0xFF8A2B, 0xFFD233, 0x35DE68, 0x4B7BFF, 0xF2F6FF, 0xA86A86};  // the last one: infrared
constexpr uint32_t kMetals[4]     = {0xC77B45, 0xB4BBC4, 0x80868E, 0xDADFE5};                                // copper, aluminium, iron, silver

struct BoardLook {
    uint32_t       mask;           // the colour of the board
    const wchar_t* chip;
    float          chipY, saysY;   // where the chip is, and where it says what the program is doing (steps)
};
BoardLook lookOf(ckt::Is is) {
    switch (is) {
        case ckt::Is::Pi5: return {0x14603A, L"BCM2712", -3.5f, 5.0f};
        case ckt::Is::Pi4: return {0x14603A, L"BCM2711", -3.5f, 5.0f};
        case ckt::Is::PiZero: return {0x14603A, L"RP3A0", -3.5f, 5.0f};
        case ckt::Is::Pico: return {0x1A6B3E, L"RP2040", 0.6f, -6.9f};
        case ckt::Is::Uno: return {0x0B6672, L"ATmega328P", 1.6f, 6.2f};
        case ckt::Is::Nano: return {0x173F73, L"ATmega328P", -1.6f, 3.9f};
        default: return {0x23272E, L"ESP32", -3.4f, 3.4f};
    }
}

// How a pin is called inside a chip: "/Q" is a Q with a bar over it.
std::wstring pinWord(const std::string& name) {
    if (name == "clock") return L"";
    if (name == "/set") return L"S\u0305";
    if (name == "/reset") return L"R\u0305";
    if (name == "/Q") return L"Q\u0305";
    std::wstring s = fromUtf8(name);
    for (wchar_t& c : s) c = c == L'-' ? L'\u2212' : c;  // (V-: a minus, not a hyphen)
    return s;
}

}  // namespace

// Draws in a part's own coordinates (steps of the grid from its middle, y down), as it lies turned and mirrored on the sheet.
struct Lab::Pen {
    Lab&             l;
    App&             a;
    const ckt::Part& p;
    Colour           ink, face;  // of its lines, and of what is inside closed shapes
    float            alpha;
    bool             ghost;      // all in one colour: it is not on the sheet yet
    bool             tiny;       // on a tile, or in the picture of a whole circuit

    Point at(float x, float y) const {
        if (p.flip) x = -x;
        for (int i = 0; i < (p.turn & 3); ++i) {
            const float t = x;
            x = -y, y = t;
        }
        return {(static_cast<float>(p.at.x) + x) * kStep, (static_cast<float>(p.at.y) + y) * kStep};
    }
    Colour shade(uint32_t rgb, float strength = 1.0f) const { return hex(rgb, strength * alpha); }
    Colour soft(float strength) const { return {ink.r, ink.g, ink.b, ink.a * strength}; }
    Colour pin(int i) const {
        if (ghost) return ink;
        Colour c = l.pinColour(p, i);
        c.a *= alpha;
        return c;
    }
    void line(float x0, float y0, float x1, float y1, const Colour& c, float w = kBody) const { a.line(at(x0, y0), at(x1, y1), c, w * l.thick_, a.roundStroke_); }
    void line(float x0, float y0, float x1, float y1) const { line(x0, y0, x1, y1, ink); }
    void way(std::initializer_list<Point> q, const Colour& c, float w = kBody) const {
        std::vector<Point>& pts = l.scratch_;
        pts.clear();
        for (const Point& s : q) pts.push_back(at(s.x, s.y));
        if (pts.size() == 2) a.line(pts[0], pts[1], c, w * l.thick_, a.roundStroke_);
        else a.polyline(pts, c, w * l.thick_, a.roundStroke_);
    }
    void lead(int i, std::initializer_list<Point> q) const { way(q, pin(i), kLead); }  // from its pin to the body
    void shape(std::initializer_list<Point> q, const Colour& fill, const Colour& edge, float w = kBody) const {
        std::vector<Point>& pts = l.scratch_;
        pts.clear();
        for (const Point& s : q) pts.push_back(at(s.x, s.y));
        a.polygon(pts.data(), static_cast<UINT32>(pts.size()), fill, edge, w * l.thick_);
    }
    void shape(std::initializer_list<Point> q) const { shape(q, face, ink); }
    Box boxAt(float x0, float y0, float x1, float y1) const {
        const Point c = at(x0, y0), d = at(x1, y1);
        return {std::min(c.x, d.x), std::min(c.y, d.y), std::max(c.x, d.x), std::max(c.y, d.y)};
    }
    void box(float x0, float y0, float x1, float y1, float radius, const Colour& fill, const Colour& edge, float w = kBody) const {
        const Box r = boxAt(x0, y0, x1, y1);
        a.fillRound(r, radius, fill);
        a.strokeRound(r, radius, edge, w * l.thick_);
    }
    void box(float x0, float y0, float x1, float y1) const { box(x0, y0, x1, y1, 1.5f, face, ink); }
    void disc(float x, float y, float r, const Colour& c) const { a.disc(at(x, y), r * kStep, c); }
    void ring(float x, float y, float r, const Colour& c, float w = kBody) const { a.circle(at(x, y), r * kStep, c, w * l.thick_); }
    void round(float x, float y, float r) const { disc(x, y, r, face), ring(x, y, r, ink); }  // a round body
    void head(float x, float y, float dx, float dy, float size, const Colour& c) const {        // an arrow's: its tip is at (x, y)
        const float n = std::hypot(dx, dy);
        dx *= size / n, dy *= size / n;
        shape({{x, y}, {x - dx - 0.42f * dy, y - dy + 0.42f * dx}, {x - dx + 0.42f * dy, y - dy - 0.42f * dx}}, c, c, 0.6f);
    }
    void arrow(float x0, float y0, float x1, float y1, const Colour& c, float w = kFine, float size = 0.42f) const {
        line(x0, y0, x1, y1, c, w);
        head(x1, y1, x1 - x0, y1 - y0, size, c);
    }
    // n windings side by side from u0 to u1, 'high' steps to the side; upright: from top to bottom.
    void coil(float u0, float u1, float v, int n, float high, bool upright, const Colour& c) const {
        std::vector<Point>& pts = l.scratch_;
        pts.clear();
        const float r = 0.5f * (u1 - u0) / static_cast<float>(n);
        for (int k = 0; k < n; ++k)
            for (int i = k ? 1 : 0; i <= 8; ++i) {
                const float t = static_cast<float>(kPi) * static_cast<float>(i) / 8.0f, u = u0 + r * (2.0f * static_cast<float>(k) + 1.0f - std::cos(t)), w = v + high * std::sin(t);
                pts.push_back(upright ? at(w, u) : at(u, w));
            }
        a.polyline(pts, c, kBody * l.thick_, a.roundStroke_);
    }
    // Part of a circle, in degrees from +x towards +y.
    void arc(float x, float y, float r, float from, float to, const Colour& c, float w = kFine) const {
        std::vector<Point>& pts = l.scratch_;
        pts.clear();
        for (int i = 0; i <= 10; ++i) {
            const float t = (from + (to - from) * static_cast<float>(i) / 10.0f) * static_cast<float>(kPi) / 180.0f;
            pts.push_back(at(x + r * std::cos(t), y + r * std::sin(t)));
        }
        a.polyline(pts, c, w * l.thick_, a.roundStroke_);
    }
    // Upright words, centred.
    void word(const std::wstring& s, float x, float y, FontId f, const Colour& c) const {
        const Point q = at(x, y);
        l.words(s, q.x, q.y, f, c, 0);
    }
    // Words along the part's own x axis, readable however it is turned. side 1: they begin at (x, y); -1: they end there.
    void label(const std::wstring& s, float x, float y, int side, FontId f, const Colour& c) const {
        const Point q = at(x, y), e = at(x + 1.0f, y);
        if (std::fabs(e.x - q.x) > std::fabs(e.y - q.y)) return l.words(s, q.x, q.y, f, c, e.x > q.x ? side : -side);
        D2D1_MATRIX_3X2_F was;
        a.dc_->GetTransform(&was);
        a.dc_->SetTransform(D2D1::Matrix3x2F::Rotation(-90.0f, q) * *D2D1::Matrix3x2F::ReinterpretBaseType(&was));
        l.words(s, q.x, q.y, f, c, e.y < q.y ? side : -side);
        a.dc_->SetTransform(was);
    }
    void light(float x, float y, float r, uint32_t rgb, double how) const {  // a glow around it
        const float u = static_cast<float>(std::clamp(how, 0.0, 1.0));
        if (u < 0.01f) return;
        for (int i = 5; i >= 1; --i) a.disc(at(x, y), r * kStep * (0.45f + 0.42f * static_cast<float>(i)), shade(rgb, 0.105f * u));
    }
    void sound(float x, float y, double how) const {
        if (how < 0.02) return;
        for (int i = 0; i < 3; ++i) arc(x, y, 0.55f + 0.38f * static_cast<float>(i), -42.0f, 42.0f, soft(static_cast<float>(std::min(1.0, 0.35 + how)) * (1.0f - 0.25f * static_cast<float>(i))), 1.4f);
    }
    void sunrays() const {  // light that falls in
        for (float x : {-0.55f, 0.05f}) arrow(x - 0.62f, -1.12f, x, -0.5f, ink, kFine, 0.3f);
    }
    // A chip: a box with a lead to each of its pins, and their names inside.
    void chip(float x0, float y0, float x1, float y1) const {
        const std::vector<ckt::Pin>& pins = p.kind().pins;
        for (size_t i = 0; i < pins.size(); ++i) {
            const float x = static_cast<float>(pins[i].x), y = static_cast<float>(pins[i].y);
            lead(static_cast<int>(i), {{x, y}, {std::clamp(x, x0, x1), std::clamp(y, y0, y1)}});
        }
        box(x0, y0, x1, y1);
        if (tiny) {  // names that nobody could read are left out
            D2D1_MATRIX_3X2_F now;
            a.dc_->GetTransform(&now);
            if (std::hypot(now._11, now._12) < 0.6f) return;
        }
        for (const ckt::Pin& q : pins) {
            const float        x = static_cast<float>(q.x), y = static_cast<float>(q.y);
            const std::wstring s = pinWord(q.name);
            if (x < x0) label(s, x0 + 0.25f, y, 1, kFontPin, soft(0.8f));
            else if (x > x1) label(s, x1 - 0.25f, y, -1, kFontPin, soft(0.8f));
            else label(s, x, y < y0 ? y0 + 0.5f : y1 - 0.5f, 0, kFontPin, soft(0.8f));
        }
    }
};

void Lab::words(const std::wstring& s, float x, float y, FontId f, const Colour& c, int side) {
    const float w = widthOf(s, f), x0 = side < 0 ? x - w : side > 0 ? x : x - 0.5f * w;
    write(s, {x0, y - 12.0f, x0 + w, y + 12.0f}, f, c);
}

// ---- The mini-computers -----------------------------------------------------------------------------------------------------------
// A board from above: its header's pins with what each is doing, its chip, and what its program is at.
void Lab::drawBoard(const Pen& pen, const ckt::Part& p, int live, float alpha, bool tiny) {
    const ckt::Kind&     k    = p.kind();
    const ckt::Board&    b    = ckt::boardOf(p.is);
    const BoardLook      look = lookOf(p.is);
    const ckt::Computer* c    = live >= 0 ? live_.computer(live) : nullptr;
    const bool           on   = c && c->on(), broken = c && !c->fault.empty() && c->burnt;
    auto                 paint = [&](uint32_t rgb, float strength = 1.0f) { return hex(rgb, strength * alpha); };
    const Colour         white = paint(0xFFFFFF, 0.92f), dim = paint(0xFFFFFF, 0.5f), gold = paint(0xD0A85C);
    if (p.get("usb") > 0.5) {  // its cable
        pen.line(0.0f, k.y0 - 0.4f, 0.0f, k.y0 - 1.6f, paint(theme::light ? 0x8C959F : 0x6B747F), 6.0f);
        if (!tiny) pen.label(L"USB", 0.55f, k.y0 - 1.2f, 1, kFontPin, hex(theme::kFaint, alpha));
    }
    if (!tiny)
        for (size_t i = 0; i < b.pins.size(); ++i) {
            const float x = static_cast<float>(b.pins[i].x), y = static_cast<float>(b.pins[i].y);
            const bool  loose = live < 0 || live_.nets().loose[static_cast<size_t>(live)][i];
            pen.line(x, y, x > 0.0f ? 7.0f : -7.0f, y, loose ? hex(theme::kFaint, 0.55f * alpha) : pen.pin(static_cast<int>(i)), loose ? 1.3f : kLead);
        }
    pen.box(k.x0, k.y0, k.x1, k.y1, 7.0f, paint(look.mask), paint(theme::light ? 0x2A3138 : 0x5C6773, 0.9f), 1.2f);
    // The socket, the chip with its legs, and holes for screws.
    pen.box(-1.1f, k.y0 - 0.45f, 1.1f, k.y0 + 0.45f, 1.5f, paint(0xAEB6BF), paint(0x6E7781), 1.0f);
    const float half = p.is == ckt::Is::Uno || p.is == ckt::Is::Nano ? 2.05f : 1.8f;
    if (!tiny)
        for (int i = -3; i <= 3; ++i)
            for (float side : {-1.0f, 1.0f}) pen.line(side * half, look.chipY + 0.42f * static_cast<float>(i), side * (half + 0.22f), look.chipY + 0.42f * static_cast<float>(i), paint(0xAEB6BF, 0.8f), 1.2f);
    pen.box(-half, look.chipY - half, half, look.chipY + half, 2.0f, paint(p.is == ckt::Is::Esp32 ? 0xA9B1BA : 0x14171B), paint(0x000000, 0.5f), 1.0f);
    for (float x : {k.x0 + 0.62f, k.x1 - 0.62f})
        for (float y : {k.y0 + 0.62f, k.y1 - 0.62f}) pen.disc(x, y, 0.2f, paint(0x05070A, 0.55f));
    if (tiny) {
        for (const ckt::HeaderPin& q : b.pins) pen.disc(q.x > 0 ? 6.3f : -6.3f, static_cast<float>(q.y), 0.3f, gold);
        return;
    }
    pen.disc(-half + 0.35f, look.chipY - half + 0.35f, 0.12f, paint(0xFFFFFF, 0.35f));
    pen.label(look.chip, 0.0f, look.chipY, 0, kFontPin, paint(p.is == ckt::Is::Esp32 ? 0x22272E : 0xC4CBD3));
    pen.label(fromUtf8(b.name), 0.0f, k.y0 + 1.05f, 0, kFontPin, white);

    // What the pins do.
    for (size_t i = 0; i < b.pins.size(); ++i) {
        const ckt::HeaderPin& q     = b.pins[i];
        const float           y     = static_cast<float>(q.y), side = q.x > 0 ? 1.0f : -1.0f, x = side * 6.45f;
        const bool            loose = live < 0 || live_.nets().loose[static_cast<size_t>(live)][i];
        ckt::PinLook          s;
        if (c && q.gpio >= 0) s = c->look(static_cast<int>(i));
        const uint32_t lit = 0xFFC14D;
        if (q.gpio < 0) {
            const uint32_t rail = q.foot == ckt::Foot::Five || q.foot == ckt::Foot::Input ? 0xF0705E : q.foot == ckt::Foot::Three || q.foot == ckt::Foot::Rail ? 0xF2A65A : 0x14171B;
            pen.disc(x, y, 0.29f, q.foot == ckt::Foot::Ground ? paint(0x0A0C0F) : on ? paint(rail) : paint(rail, 0.45f));
            pen.ring(x, y, 0.29f, gold, kFine);
        } else if (s.dead) {
            pen.disc(x, y, 0.29f, paint(0x0A0C0F));
            pen.line(x - 0.22f, y - 0.22f, x + 0.22f, y + 0.22f, hex(0xFF5B52, alpha), 1.6f);
            pen.line(x - 0.22f, y + 0.22f, x + 0.22f, y - 0.22f, hex(0xFF5B52, alpha), 1.6f);
        } else if (s.mode == ckt::PinLook::Output) {
            if (s.high) pen.light(x, y, 0.5f, lit, 0.8);
            pen.disc(x, y, 0.29f, s.high ? paint(lit) : paint(0x0A0C0F));
            pen.ring(x, y, 0.29f, paint(lit, s.high ? 1.0f : 0.8f), kFine);
        } else if (s.mode == ckt::PinLook::Pwm || s.mode == ckt::PinLook::Analog) {  // filled as far as it is on
            const float high = 0.66f * static_cast<float>(std::clamp(s.duty, 0.0, 1.0));
            pen.box(x - 0.17f, y - 0.33f, x + 0.17f, y + 0.33f, 1.0f, paint(0x0A0C0F), paint(lit, 0.9f), kFine);
            if (high > 0.02f) a_.fillRect(pen.boxAt(x - 0.17f, y + 0.33f - high, x + 0.17f, y + 0.33f), paint(lit));
        } else if (s.mode == ckt::PinLook::Input) {
            pen.disc(x, y, 0.29f, paint(0x0A0C0F));
            pen.ring(x, y, 0.29f, paint(0x9AD1FF), kFine);
            if (on && live_.volts(live, static_cast<int>(i)) - live_.volts(live, ckt::bottomOf(p)) > 0.5 * (b.rises + b.falls) && !loose) pen.disc(x, y, 0.13f, paint(0x9AD1FF));
        } else {
            pen.disc(x, y, 0.29f, paint(0x0A0C0F, 0.75f));
            pen.ring(x, y, 0.29f, gold, kFine);
        }
        const bool         busy = !loose || (s.mode != ckt::PinLook::Free && q.gpio >= 0);
        const std::wstring name = fromUtf8(q.name);
        const int          out  = side > 0.0f ? -1 : 1;
        pen.label(name, x - side * 0.52f, y, out, kFontPin, busy ? white : dim);
        if (!q.also.empty()) pen.label(fromUtf8(q.also), x - side * (0.52f + 0.32f + widthOf(name, kFontPin) / kStep), y, out, kFontPin, paint(0xFFFFFF, busy ? 0.55f : 0.32f));
    }

    // What it is at.
    std::wstring says = L"";
    uint32_t     tone = 0xFFFFFF;
    if (broken) says = L"destroyed", tone = 0xFF7B72;
    else if (c && !on) says = L"no power", tone = 0xFFC14D;
    else if (c && !c->translated()) says = L"mistake", tone = 0xFF7B72;
    else if (c && !c->mistake().text.empty()) says = L"stopped", tone = 0xFF7B72;
    else if (c && c->program().over()) says = L"ended";
    else if (c && c->program().line() > 0) says = wfmt(L"line %d", c->program().line());
    pen.label(says, 0.0f, look.saysY + 0.55f, 0, kFontPin, paint(tone, 0.92f));
    // Two lights: power, and the LED that programs can switch.
    const float lx = b.led >= 0 ? -0.9f : 0.0f;
    if (on) pen.light(lx, look.saysY - 0.55f, 0.5f, 0x5BE37D, 0.7);
    pen.disc(lx, look.saysY - 0.55f, 0.2f, on ? paint(0x5BE37D) : paint(0x0A0C0F, 0.7f));
    if (b.led >= 0) {
        const double glow = c && on ? c->light() : 0.0;
        pen.light(0.9f, look.saysY - 0.55f, 0.6f, 0xFFD24D, glow);
        pen.disc(0.9f, look.saysY - 0.55f, 0.2f, glow > 0.02 ? paint(0xFFD24D, static_cast<float>(0.35 + 0.65 * glow)) : paint(0x0A0C0F, 0.7f));
    }
}

// ---- All the others ------------------------------------------------------------------------------------------------------------------
void Lab::drawSymbol(const ckt::Part& p, int live, float alpha, const Colour* only, bool tiny) {
    using ckt::Is;
    const ckt::Device* d     = live >= 0 ? live_.device(live) : nullptr;
    const bool         burnt = d && d->burnt;
    Pen                pen{*this, a_, p, only ? *only : hex(burnt ? theme::kFaint : theme::kText, 0.94f), hex(theme::light ? 0xFFFFFF : 0x121820), alpha, only != nullptr, tiny};
    pen.ink.a *= alpha, pen.face.a *= alpha;
    if (const auto hot = stress_.find(p.id); live >= 0 && hot != stress_.end() && hot->second > 0.7f && !burnt)  // near its limit: it shows
        pen.face = mix(pen.face, pen.shade(hot->second > 1.0f ? theme::kBad : theme::kWarn), 0.55f * std::min(1.0f, (hot->second - 0.6f) / 0.6f));
    auto seen = [&](ckt::Seen s) { return d ? d->seen(s) : 0.0; };
    auto ends = [&](float x) {  // the leads of a part that lies between its two pins
        pen.lead(0, {{-2.0f, 0.0f}, {-x, 0.0f}});
        pen.lead(1, {{x, 0.0f}, {2.0f, 0.0f}});
    };
    auto upright = [&](float y) {
        pen.lead(0, {{0.0f, -2.0f}, {0.0f, -y}});
        pen.lead(1, {{0.0f, y}, {0.0f, 2.0f}});
    };
    auto resistance = [&] {
        ends(1.15f);
        if (american_) pen.way({{-1.15f, 0.0f}, {-0.96f, -0.45f}, {-0.58f, 0.45f}, {-0.19f, -0.45f}, {0.19f, 0.45f}, {0.58f, -0.45f}, {0.96f, 0.45f}, {1.15f, 0.0f}}, pen.ink);
        else pen.box(-1.15f, -0.42f, 1.15f, 0.42f);
    };
    auto source = [&] {
        upright(1.1f);
        pen.round(0.0f, 0.0f, 1.1f);
    };
    const Colour red = hex(theme::kBad, alpha);
    switch (p.is) {
        case Is::Ground:
            pen.lead(0, {{0.0f, 0.0f}, {0.0f, 0.55f}});
            pen.line(-0.8f, 0.55f, 0.8f, 0.55f), pen.line(-0.48f, 0.87f, 0.48f, 0.87f), pen.line(-0.17f, 1.19f, 0.17f, 1.19f);
            break;
        case Is::Label: {
            const ckt::Rect b = sheet_.box(p);
            const float     w = std::max(static_cast<float>(std::max(b.x1 - b.x0, b.y1 - b.y0)), widthOf(fromUtf8(p.text), kFontKey) / kStep + 0.85f);
            const Colour    c = pen.pin(0);
            pen.shape({{0.0f, 0.0f}, {0.42f, -0.45f}, {w, -0.45f}, {w, 0.45f}, {0.42f, 0.45f}}, pen.face, c, 1.5f);  // (flat enough for one beside each pin of a header)
            std::wstring t = fromUtf8(p.text);
            if (t.size() > 1 && t[0] == L'-' && t[1] >= L'0' && t[1] <= L'9') t[0] = L'\u2212';  // (a real minus sign)
            if (!edit_ || edit_->id != Id{wWords, p.id, 0}) pen.label(t, 0.6f, 0.0f, 1, kFontKey, pen.ink);
            break;
        }
        case Is::Note: {
            if (edit_ && edit_->id == Id{wWords, p.id, 0}) break;
            const std::wstring t = fromUtf8(p.text);
            float              y = 0.0f;
            for (size_t from = 0; from <= t.size(); y += 1.4f) {
                const size_t end = std::min(t.find(L'\n', from), t.size());
                pen.label(t.substr(from, end - from), 0.2f, y, 1, kFontBody, pen.soft(0.72f));
                from = end + 1;
            }
            break;
        }
        case Is::Probe: {
            Colour c = pen.soft(0.6f);
            for (size_t i = 0; i < live_.channels().size(); ++i)
                if (live_.channels()[i].part == p.id && live >= 0) c = traceColour(static_cast<int>(i));
            pen.line(0.0f, 0.0f, 0.42f, -0.85f, pen.ink, 1.3f);
            pen.shape({{0.28f, -0.92f}, {0.58f, -0.78f}, {1.18f, -1.92f}, {0.78f, -2.12f}}, c, pen.ink, 1.0f);
            break;
        }
        case Is::Voltmeter:
        case Is::Ammeter:
            if (p.is == Is::Voltmeter) upright(1.0f);
            else ends(1.0f);
            pen.round(0.0f, 0.0f, 1.0f);
            pen.word(p.is == Is::Voltmeter ? L"V" : L"A", 0.0f, 0.0f, kFontButton, pen.ink);
            break;
        case Is::Resistor: resistance(); break;
        case Is::Pot: {
            resistance();
            const float x = 1.1f * static_cast<float>(2.0 * std::clamp(p.get("turn") / 100.0, 0.0, 1.0) - 1.0);
            pen.lead(2, {{0.0f, -2.0f}, {0.0f, -1.15f}, {x, -1.15f}, {x, -0.75f}});
            pen.head(x, american_ ? -0.3f : -0.44f, 0.0f, 1.0f, 0.42f, pen.pin(2));
            break;
        }
        case Is::Thermistor:
            resistance();
            pen.way({{-1.25f, 0.8f}, {-0.85f, 0.8f}, {0.75f, -0.8f}}, pen.ink, 1.3f);
            if (!tiny) pen.word(L"t\u00B0", 1.05f, -0.82f, kFontPin, pen.soft(0.8f));
            break;
        case Is::Photoresistor:
            resistance();
            pen.sunrays();
            break;
        case Is::Capacitor:
        case Is::Plates: {
            const float gap = p.is == Is::Plates ? 0.3f : 0.2f, high = p.is == Is::Plates ? 1.05f : 0.88f;
            ends(gap);
            if (p.is == Is::Plates && p.get("er") > 1.05) a_.fillRect(pen.boxAt(-gap, -high, gap, high), pen.shade(theme::kAccent, 0.22f));
            pen.line(-gap, -high, -gap, high, pen.pin(0), p.is == Is::Plates ? 3.6f : 2.6f);
            pen.line(gap, -high, gap, high, pen.pin(1), p.is == Is::Plates ? 3.6f : 2.6f);
            if (seen(ckt::kGlow) > 0.0) pen.light(0.0f, 0.0f, 0.8f, 0x9FC4FF, 1.0), pen.way({{-0.3f, 0.2f}, {-0.05f, -0.1f}, {0.05f, 0.15f}, {0.3f, -0.2f}}, hex(0xDCE9FF, alpha), 1.6f);
            break;
        }
        case Is::Electrolytic:
            pen.lead(0, {{-2.0f, 0.0f}, {-0.42f, 0.0f}});
            pen.lead(1, {{0.42f, 0.0f}, {2.0f, 0.0f}});
            if (american_) {
                pen.line(-0.2f, -0.88f, -0.2f, 0.88f, pen.pin(0), 2.6f), pen.line(-0.42f, 0.0f, -0.2f, 0.0f, pen.pin(0), kLead);
                pen.arc(1.32f, 0.0f, 1.1f, 128.0f, 232.0f, pen.pin(1), 2.6f), pen.line(0.22f, 0.0f, 0.42f, 0.0f, pen.pin(1), kLead);
            } else {
                pen.box(-0.42f, -0.88f, -0.14f, 0.88f, 0.0f, pen.face, pen.ink, 1.4f);
                pen.box(0.14f, -0.88f, 0.42f, 0.88f, 0.0f, pen.ink, pen.ink, 1.4f);
            }
            pen.word(L"+", -0.85f, -0.62f, kFontSmall, pen.ink);
            break;
        case Is::Inductor:
        case Is::Coil: {
            const float w = p.is == Is::Coil ? 1.5f : 1.3f;
            ends(w);
            pen.coil(-w, w, 0.0f, p.is == Is::Coil ? 6 : 4, -0.52f, false, pen.ink);
            break;
        }
        case Is::Transformer:
        case Is::CoilPair: {
            const bool core = p.is == Is::Transformer;
            const float x = core ? 0.78f : 1.0f;
            pen.lead(0, {{-2.0f, -2.0f}, {-x, -2.0f}, {-x, -1.4f}}), pen.lead(1, {{-2.0f, 2.0f}, {-x, 2.0f}, {-x, 1.4f}});
            pen.lead(2, {{2.0f, -2.0f}, {x, -2.0f}, {x, -1.4f}}), pen.lead(3, {{2.0f, 2.0f}, {x, 2.0f}, {x, 1.4f}});
            pen.coil(-1.4f, 1.4f, -x, 4, 0.42f, true, pen.ink), pen.coil(-1.4f, 1.4f, x, 4, -0.42f, true, pen.ink);
            if (core) pen.line(-0.13f, -1.45f, -0.13f, 1.45f), pen.line(0.13f, -1.45f, 0.13f, 1.45f);
            else
                for (float y : {-0.7f, 0.0f, 0.7f}) pen.arc(-1.0f, y, 1.0f, -26.0f, 26.0f, pen.soft(0.45f), 1.0f);
            pen.disc(-x - 0.38f, -1.45f, 0.11f, pen.ink), pen.disc(x + 0.38f, -1.45f, 0.11f, pen.ink);
            break;
        }
        case Is::Switch:
        case Is::Button: {
            ends(0.95f);
            const bool closed = d ? seen(ckt::kClosed) > 0.5 : p.is == Is::Switch ? p.get("on") > 0.5 : p.get("kind") > 0.5;
            if (p.is == Is::Switch) {
                pen.line(-0.9f, 0.0f, closed ? 0.9f : 0.72f, closed ? -0.05f : -0.88f, pen.ink, 2.2f);
            } else {
                const bool  under = p.get("kind") > 0.5;  // one that opens when it is pressed: its bridge lies below
                const float y     = under ? (closed ? 0.2f : 0.5f) : closed ? -0.18f : -0.55f;
                pen.line(-0.95f, y, 0.95f, y, pen.ink, 2.2f);
                pen.line(0.0f, y, 0.0f, y - (under ? 1.2f : 0.45f), pen.ink, 1.4f), pen.line(-0.35f, y - (under ? 1.2f : 0.45f), 0.35f, y - (under ? 1.2f : 0.45f), pen.ink, 2.2f);
            }
            pen.disc(-0.9f, 0.0f, 0.17f, pen.face), pen.ring(-0.9f, 0.0f, 0.17f, pen.ink, 1.4f);
            pen.disc(0.9f, 0.0f, 0.17f, pen.face), pen.ring(0.9f, 0.0f, 0.17f, pen.ink, 1.4f);
            break;
        }
        case Is::Changeover: {
            const bool lower = d ? seen(ckt::kClosed) > 0.5 : p.get("on") > 0.5;
            pen.lead(0, {{-2.0f, 0.0f}, {-0.95f, 0.0f}}), pen.lead(1, {{0.95f, -1.0f}, {2.0f, -1.0f}}), pen.lead(2, {{0.95f, 1.0f}, {2.0f, 1.0f}});
            pen.line(-0.9f, 0.0f, 0.75f, lower ? 0.92f : -0.92f, pen.ink, 2.2f);
            for (const Point& q : {Point{-0.9f, 0.0f}, Point{0.9f, -1.0f}, Point{0.9f, 1.0f}}) pen.disc(q.x, q.y, 0.17f, pen.face), pen.ring(q.x, q.y, 0.17f, pen.ink, 1.4f);
            break;
        }
        case Is::Fuse:
            ends(1.15f);
            pen.box(-1.15f, -0.36f, 1.15f, 0.36f);
            if (burnt) pen.way({{-1.15f, 0.0f}, {-0.4f, 0.02f}, {-0.28f, 0.16f}}, pen.ink, 1.3f), pen.way({{0.3f, -0.16f}, {0.42f, 0.0f}, {1.15f, 0.0f}}, pen.ink, 1.3f);
            else pen.line(-1.15f, 0.0f, 1.15f, 0.0f, pen.ink, 1.3f);
            break;
        case Is::Crystal:
            ends(0.58f);
            pen.line(-0.58f, -0.6f, -0.58f, 0.6f, pen.ink, 2.2f), pen.line(0.58f, -0.6f, 0.58f, 0.6f, pen.ink, 2.2f);
            pen.box(-0.3f, -0.82f, 0.3f, 0.82f);
            break;
        case Is::Battery: {
            upright(0.6f);
            pen.line(-0.95f, -0.6f, 0.95f, -0.6f, pen.ink, 1.8f), pen.line(-0.45f, -0.2f, 0.45f, -0.2f, pen.ink, 3.4f);
            pen.line(-0.95f, 0.2f, 0.95f, 0.2f, pen.ink, 1.8f), pen.line(-0.45f, 0.6f, 0.45f, 0.6f, pen.ink, 3.4f);
            pen.word(L"+", 0.62f, -1.02f, kFontSmall, pen.ink);
            break;
        }
        case Is::Supply:
            source();
            pen.word(L"+", 0.0f, -0.52f, kFontButton, pen.ink), pen.word(L"\u2212", 0.0f, 0.5f, kFontButton, pen.ink);
            break;
        case Is::Sine:
        case Is::Generator: {
            source();
            const int shape = p.is == Is::Sine ? 3 : static_cast<int>(p.get("shape"));
            // (its picture stays upright however the source lies)
            std::vector<Point>& q  = scratch_;
            const Point         c  = pen.at(0.0f, 0.0f);
            auto                to = [&](float x, float y) { q.push_back({c.x + x * kStep, c.y + y * kStep}); };
            q.clear();
            if (shape == 0) to(-0.65f, 0.35f), to(-0.65f, -0.35f), to(0.0f, -0.35f), to(0.0f, 0.35f), to(0.65f, 0.35f), to(0.65f, -0.35f);
            else if (shape == 1) to(-0.65f, 0.35f), to(-0.3f, -0.35f), to(0.05f, 0.35f), to(0.4f, -0.35f), to(0.65f, 0.15f);
            else if (shape == 2) to(-0.65f, 0.35f), to(0.0f, -0.35f), to(0.0f, 0.35f), to(0.65f, -0.35f), to(0.65f, 0.35f);
            else if (shape == 4) to(-0.7f, 0.35f), to(-0.2f, 0.35f), to(-0.2f, -0.35f), to(0.2f, -0.35f), to(0.2f, 0.35f), to(0.7f, 0.35f);
            else
                for (int i = 0; i <= 16; ++i) to(-0.65f + 1.3f * static_cast<float>(i) / 16.0f, -0.42f * std::sin(2.0f * static_cast<float>(kPi) * static_cast<float>(i) / 16.0f));
            a_.polyline(q, pen.ink, 1.6f, a_.roundStroke_);
            if (!tiny) pen.word(L"+", 0.42f, -1.38f, kFontSmall, pen.soft(0.8f));
            break;
        }
        case Is::CurrentSource:
            source();
            pen.arrow(0.0f, 0.68f, 0.0f, -0.72f, pen.ink, 1.6f, 0.5f);
            break;
        case Is::Solar: {
            upright(1.15f);
            const float sun = static_cast<float>(std::clamp(p.get("light") / 1000.0, 0.0, 1.0));
            pen.box(-1.15f, -1.15f, 1.15f, 1.15f, 2.0f, only ? pen.face : mix(pen.shade(0x0E1A33), pen.shade(0x2F62C4), sun), pen.ink);
            for (float t : {-0.38f, 0.38f}) pen.line(t, -1.15f, t, 1.15f, pen.shade(0xC9D8F2, 0.45f), 1.0f), pen.line(-1.15f, t, 1.15f, t, pen.shade(0xC9D8F2, 0.45f), 1.0f);
            if (!tiny) pen.word(L"+", 0.42f, -1.45f, kFontSmall, pen.soft(0.8f));
            break;
        }
        case Is::VoltageGain:
        case Is::CurrentGain:
            pen.lead(0, {{-2.0f, -1.0f}, {-1.3f, -1.0f}}), pen.lead(1, {{-2.0f, 1.0f}, {-1.3f, 1.0f}}), pen.lead(2, {{1.3f, -1.0f}, {2.0f, -1.0f}}), pen.lead(3, {{1.3f, 1.0f}, {2.0f, 1.0f}});
            pen.box(-1.3f, -1.5f, 1.3f, 1.5f);
            pen.word(L"+", -0.98f, -1.0f, kFontSmall, pen.ink), pen.word(L"\u2212", -0.98f, 1.0f, kFontSmall, pen.ink);
            pen.shape({{0.35f, -0.85f}, {1.05f, 0.0f}, {0.35f, 0.85f}, {-0.35f, 0.0f}}, pen.face, pen.ink, 1.4f);
            if (p.is == Is::VoltageGain) pen.word(L"+", 0.35f, -0.36f, kFontSmall, pen.ink), pen.word(L"\u2212", 0.35f, 0.32f, kFontSmall, pen.ink);
            else pen.arrow(0.35f, 0.5f, 0.35f, -0.52f, pen.ink, 1.3f, 0.36f);
            break;
        case Is::Diode:
        case Is::Zener:
        case Is::Led: {
            ends(0.6f);
            if (p.is == Is::Led) {
                const int      which = std::clamp(static_cast<int>(p.get("colour")), 0, 6);
                const uint32_t rgb   = kLedColours[which];
                // The eye sees four times the light as about twice as bright.
                const double how = burnt || live < 0 ? 0.0 : std::pow(std::clamp(live_.seenLight(live), 0.0, 1.5), 0.45) * (which == 6 ? 0.25 : 1.0);
                pen.light(0.0f, 0.0f, 1.25f, rgb, how);
                const Colour fill = only ? pen.face : mix(mix(pen.face, pen.shade(rgb), 0.16f), pen.shade(rgb), static_cast<float>(std::min(1.0, how)));
                pen.shape({{-0.6f, -0.68f}, {-0.6f, 0.68f}, {0.6f, 0.0f}}, fill, pen.ink);
                pen.arrow(0.1f, -0.72f, 0.55f, -1.4f, pen.ink, kFine, 0.32f), pen.arrow(0.55f, -0.55f, 1.0f, -1.23f, pen.ink, kFine, 0.32f);
            } else {
                pen.shape({{-0.6f, -0.68f}, {-0.6f, 0.68f}, {0.6f, 0.0f}});
            }
            if (p.is == Is::Zener) pen.way({{0.28f, -0.86f}, {0.6f, -0.68f}, {0.6f, 0.68f}, {0.92f, 0.86f}}, pen.ink, 2.2f);
            else pen.line(0.6f, -0.68f, 0.6f, 0.68f, pen.ink, 2.2f);
            break;
        }
        case Is::Npn:
        case Is::Pnp: {
            pen.round(0.25f, 0.0f, 1.2f);
            pen.lead(1, {{-2.0f, 0.0f}, {-0.35f, 0.0f}});
            pen.lead(0, {{1.0f, -2.0f}, {1.0f, -0.92f}, {-0.35f, -0.28f}}), pen.lead(2, {{1.0f, 2.0f}, {1.0f, 0.92f}, {-0.35f, 0.28f}});
            pen.line(-0.35f, -0.72f, -0.35f, 0.72f, pen.ink, 3.0f);
            const float s = p.is == Is::Npn ? 1.0f : -1.0f;  // the arrow shows which way the emitter's current goes
            pen.head(p.is == Is::Npn ? 0.84f : -0.05f, p.is == Is::Npn ? 0.845f : 0.42f, s * 1.35f, s * 0.64f, 0.5f, pen.pin(2));
            break;
        }
        case Is::Nmos:
        case Is::Pmos: {
            const bool n = p.is == Is::Nmos;
            pen.round(0.25f, 0.0f, 1.2f);
            pen.lead(1, {{-2.0f, 0.0f}, {-0.62f, 0.0f}});
            pen.lead(0, {{1.0f, -2.0f}, {1.0f, -0.6f}, {-0.3f, -0.6f}}), pen.lead(2, {{1.0f, 2.0f}, {1.0f, 0.6f}, {-0.3f, 0.6f}});
            pen.line(-0.62f, -0.62f, -0.62f, 0.62f, pen.pin(1), 2.2f);
            for (float y : {-0.6f, 0.0f, 0.6f}) pen.line(-0.3f, y - 0.2f, -0.3f, y + 0.2f, pen.ink, 2.6f);
            pen.way({{-0.3f, 0.0f}, {0.42f, 0.0f}, {0.42f, 0.6f}}, pen.pin(2), 1.5f);
            pen.head(n ? -0.22f : 0.3f, 0.0f, n ? -1.0f : 1.0f, 0.0f, 0.42f, pen.pin(2));
            // The diode that every power MOSFET has between its source and its drain.
            const float y = n ? 1.0f : -1.0f;
            pen.line(1.0f, -0.6f, 1.0f, 0.6f, pen.soft(0.7f), 1.0f);
            pen.shape({{0.8f, 0.18f * y}, {1.2f, 0.18f * y}, {1.0f, -0.16f * y}}, pen.soft(0.7f), pen.soft(0.7f), 0.6f), pen.line(0.8f, -0.18f * y, 1.2f, -0.18f * y, pen.soft(0.7f), 1.2f);
            break;
        }
        case Is::OpAmp:
        case Is::Comparator:
            pen.lead(0, {{-3.0f, 1.0f}, {-2.0f, 1.0f}}), pen.lead(1, {{-3.0f, -1.0f}, {-2.0f, -1.0f}}), pen.lead(2, {{2.2f, 0.0f}, {3.0f, 0.0f}});
            pen.lead(3, {{0.0f, -2.0f}, {0.0f, -0.8f}}), pen.lead(4, {{0.0f, 2.0f}, {0.0f, 0.8f}});
            pen.shape({{-2.0f, -1.7f}, {-2.0f, 1.7f}, {2.2f, 0.0f}});
            pen.word(L"\u2212", -1.55f, -0.98f, kFontButton, pen.ink), pen.word(L"+", -1.55f, 0.98f, kFontButton, pen.ink);
            if (p.is == Is::Comparator) pen.shape({{0.55f, -0.3f}, {0.85f, 0.0f}, {0.55f, 0.3f}, {0.25f, 0.0f}}, pen.face, pen.ink, 1.1f), pen.line(0.25f, 0.42f, 0.85f, 0.42f, pen.ink, 1.1f);
            break;
        case Is::Timer:
            pen.chip(-3.0f, -3.0f, 3.0f, 3.0f);
            pen.word(L"555", 0.0f, 0.0f, kFontHeading, pen.soft(0.55f));
            break;
        case Is::Regulator:
            pen.chip(-2.0f, -1.0f, 2.0f, 1.2f);
            if (!tiny) pen.word(labValue(p.get("volts"), "V", 3, true), 0.0f, -0.55f, kFontSmall, pen.ink);
            break;
        case Is::Not:
        case Is::Schmitt:
        case Is::And:
        case Is::Or:
        case Is::Nand:
        case Is::Nor:
        case Is::Xor: {
            const bool one = p.is == Is::Not || p.is == Is::Schmitt, inverts = one || p.is == Is::Nand || p.is == Is::Nor;
            const float x1 = one ? 0.9f : 1.5f, end = inverts ? x1 + 0.4f : x1;
            if (one) pen.lead(0, {{-2.0f, 0.0f}, {-1.0f, 0.0f}}), pen.lead(1, {{end, 0.0f}, {2.0f, 0.0f}});
            else {
                const float in = american_ && p.is != Is::And && p.is != Is::Nand ? -1.12f : -1.5f;
                pen.lead(0, {{-3.0f, -1.0f}, {in, -1.0f}}), pen.lead(1, {{-3.0f, 1.0f}, {in, 1.0f}}), pen.lead(2, {{end, 0.0f}, {3.0f, 0.0f}});
            }
            if (!american_) {
                if (one) pen.box(-1.0f, -1.0f, 0.9f, 1.0f);
                else pen.box(-1.5f, -1.5f, 1.5f, 1.5f);
                pen.word(p.is == Is::And || p.is == Is::Nand ? L"&" : p.is == Is::Or || p.is == Is::Nor ? L"\u22651" : p.is == Is::Xor ? L"=1" : p.is == Is::Not ? L"1" : L"", one ? -0.05f : 0.0f, one ? 0.0f : -0.2f, kFontButton, pen.ink);
            } else {  // the outlines that American diagrams have
                std::vector<Point>& q = scratch_;
                q.clear();
                auto bend = [&](Point from, Point by, Point to) {
                    for (int i = 1; i <= 8; ++i) {
                        const float t = static_cast<float>(i) / 8.0f, u = 1.0f - t;
                        q.push_back(pen.at(u * u * from.x + 2.0f * u * t * by.x + t * t * to.x, u * u * from.y + 2.0f * u * t * by.y + t * t * to.y));
                    }
                };
                if (one) {
                    for (const Point& s : {Point{-1.0f, -0.98f}, Point{-1.0f, 0.98f}, Point{0.9f, 0.0f}}) q.push_back(pen.at(s.x, s.y));
                } else if (p.is == Is::And || p.is == Is::Nand) {
                    q.push_back(pen.at(-1.5f, -1.45f)), q.push_back(pen.at(0.05f, -1.45f));
                    for (int i = 1; i < 12; ++i) {
                        const float t = static_cast<float>(kPi) * (static_cast<float>(i) / 12.0f - 0.5f);
                        q.push_back(pen.at(0.05f + 1.45f * std::cos(t), 1.45f * std::sin(t)));
                    }
                    q.push_back(pen.at(0.05f, 1.45f)), q.push_back(pen.at(-1.5f, 1.45f));
                } else {
                    q.push_back(pen.at(-1.4f, -1.45f));
                    bend({-1.4f, -1.45f}, {0.55f, -1.5f}, {1.5f, 0.0f}), bend({1.5f, 0.0f}, {0.55f, 1.5f}, {-1.4f, 1.45f}), bend({-1.4f, 1.45f}, {-0.6f, 0.0f}, {-1.4f, -1.45f});
                }
                a_.polygon(q.data(), static_cast<UINT32>(q.size()), pen.face, pen.ink, kBody);
                if (p.is == Is::Xor) {
                    q.clear();
                    q.push_back(pen.at(-1.75f, 1.45f));
                    bend({-1.75f, 1.45f}, {-0.95f, 0.0f}, {-1.75f, -1.45f});
                    a_.polyline(q, pen.ink, kBody, a_.roundStroke_);
                }
            }
            if (p.is == Is::Schmitt) pen.way({{-0.62f, 0.32f}, {-0.1f, 0.32f}, {-0.1f, -0.32f}, {0.28f, -0.32f}, {-0.24f, -0.32f}, {-0.24f, 0.32f}}, pen.ink, 1.2f);
            if (inverts) pen.disc(x1 + 0.2f, 0.0f, 0.2f, pen.face), pen.ring(x1 + 0.2f, 0.0f, 0.2f, pen.ink, 1.4f);
            break;
        }
        case Is::FlipFlop:
            pen.chip(-2.0f, -2.0f, 2.0f, 2.0f);
            pen.way({{-2.0f, 0.62f}, {-1.4f, 1.0f}, {-2.0f, 1.38f}}, pen.ink, 1.3f);  // the clock's input: it looks at edges
            break;
        case Is::Bridge:
            pen.chip(-3.0f, -3.0f, 3.0f, 3.0f);
            if (!tiny) pen.word(L"H bridge", 0.0f, 0.0f, kFontPin, pen.soft(0.55f));
            break;
        case Is::Adc:
            pen.chip(-3.0f, -4.7f, 3.0f, 3.7f);
            if (!tiny) pen.word(L"A/D", 0.0f, -0.5f, kFontSmall, pen.soft(0.55f));
            break;
        case Is::Lamp: {
            ends(1.0f);
            const double how = burnt || live < 0 ? 0.0 : std::pow(std::clamp(live_.seenLight(live), 0.0, 1.5), 0.4);
            pen.light(0.0f, 0.0f, 1.5f, 0xFFD27A, how);
            pen.disc(0.0f, 0.0f, 1.0f, only ? pen.face : mix(pen.face, pen.shade(0xFFDFA0), static_cast<float>(std::min(1.0, 0.9 * how))));
            pen.ring(0.0f, 0.0f, 1.0f, pen.ink);
            const Colour c = how > 0.6 ? hex(0x7A4A00, alpha) : pen.ink;
            pen.line(-0.7f, -0.7f, 0.7f, 0.7f, c), pen.line(-0.7f, 0.7f, 0.7f, -0.7f, c);
            break;
        }
        case Is::Motor: {
            ends(1.1f);
            pen.round(0.0f, 0.0f, 1.1f);
            pen.word(L"M", 0.0f, 0.0f, kFontButton, pen.ink);
            const auto  it = shafts_.find(p.id);
            const float t  = live >= 0 && it != shafts_.end() ? it->second : -0.5f * static_cast<float>(kPi);
            const Point c  = pen.at(0.0f, 0.0f);  // a mark on its shaft, seen from the front: + drives it clockwise
            const Mark  m{{c.x + 0.8f * kStep * std::cos(t), c.y + 0.8f * kStep * std::sin(t)}, {}, 0.16f * kStep, 0.0f, hex(theme::kAccent, alpha)};
            if (live >= 0) marks_.push_back(m);  // (it is drawn last: it moves)
            else a_.disc(m.at, m.r, m.c);
            break;
        }
        case Is::Servo: {
            pen.chip(-2.0f, -1.6f, 1.5f, 1.6f);
            const float t = static_cast<float>(seen(ckt::kAngle)) - 0.5f * static_cast<float>(kPi);  // straight up in the middle of its range
            const float x = 0.62f + 1.35f * std::cos(t), y = 0.35f + 1.35f * std::sin(t);
            pen.disc(0.62f, 0.35f, 0.5f, pen.soft(0.16f)), pen.ring(0.62f, 0.35f, 0.5f, pen.ink, 1.2f);
            if (live >= 0) marks_.push_back({pen.at(x, y), pen.at(0.62f, 0.35f), 0.0f, 4.2f * thick_, hex(theme::kAccent, alpha)}), marks_.push_back({pen.at(0.62f, 0.35f), {}, 0.17f * kStep, 0.0f, pen.ink});
            else pen.line(0.62f, 0.35f, x, y, hex(theme::kAccent, alpha), 4.2f), pen.disc(0.62f, 0.35f, 0.17f, pen.ink);
            break;
        }
        case Is::Relay: {
            const float x = -1.9f, at = d ? static_cast<float>(seen(ckt::kClosed)) : 0.0f;
            pen.lead(0, {{-3.0f, -2.0f}, {-3.0f, -1.35f}, {x, -1.35f}, {x, -0.7f}}), pen.lead(1, {{-3.0f, 2.0f}, {-3.0f, 1.35f}, {x, 1.35f}, {x, 0.7f}});
            pen.box(x - 0.85f, -0.7f, x + 0.85f, 0.7f);
            pen.line(x - 0.5f, 0.7f, x + 0.5f, -0.7f, pen.ink, 1.2f);
            pen.lead(2, {{2.0f, 2.0f}, {2.0f, 0.95f}}), pen.lead(4, {{1.0f, -2.0f}, {1.0f, -0.95f}}), pen.lead(3, {{3.0f, -2.0f}, {3.0f, -0.95f}});
            const float tip = 1.14f + 1.72f * at, tipY = -0.85f - 0.12f * (1.0f - 4.0f * (at - 0.5f) * (at - 0.5f));
            pen.line(2.0f, 0.9f, tip, tipY, pen.ink, 2.2f);
            for (float t = 0.0f; t < 0.99f; t += 0.25f) pen.line(x + 0.95f + t * (2.0f - 0.35f + 0.43f * (tip - 2.0f) - x - 0.6f), 0.0f, x + 0.95f + (t + 0.14f) * (2.0f - 0.35f + 0.43f * (tip - 2.0f) - x - 0.6f), 0.0f, pen.soft(0.6f), 1.1f);
            for (const Point& q : {Point{2.0f, 0.92f}, Point{1.0f, -0.92f}, Point{3.0f, -0.92f}}) pen.disc(q.x, q.y, 0.16f, pen.face), pen.ring(q.x, q.y, 0.16f, pen.ink, 1.4f);
            if (!tiny) pen.label(L"NC", 0.72f, -1.35f, -1, kFontPin, pen.soft(0.6f)), pen.label(L"NO", 2.72f, -1.35f, -1, kFontPin, pen.soft(0.6f));
            break;
        }
        case Is::Buzzer:
            ends(1.05f);
            pen.round(0.0f, 0.0f, 1.05f);
            pen.disc(0.0f, 0.0f, 0.3f, pen.soft(0.75f)), pen.ring(0.0f, 0.0f, 0.62f, pen.soft(0.45f), 1.0f);
            pen.word(L"+", -1.4f, -0.5f, kFontSmall, pen.soft(0.8f));
            pen.sound(0.75f, -0.75f, seen(ckt::kSound));
            break;
        case Is::Speaker:
            pen.lead(0, {{-2.0f, -1.0f}, {-0.65f, -1.0f}, {-0.65f, -0.6f}}), pen.lead(1, {{-2.0f, 1.0f}, {-0.65f, 1.0f}, {-0.65f, 0.6f}});
            pen.box(-0.95f, -0.6f, -0.3f, 0.6f);
            pen.shape({{-0.3f, -0.6f}, {0.85f, -1.75f}, {0.85f, 1.75f}, {-0.3f, 0.6f}});
            pen.sound(0.75f, 0.0f, seen(ckt::kSound));
            break;
        case Is::Ultrasonic:
            pen.chip(-2.0f, -2.5f, 2.4f, 2.5f);
            for (float y : {-1.25f, 1.25f}) pen.disc(1.2f, y, 0.95f, pen.soft(0.12f)), pen.ring(1.2f, y, 0.95f, pen.ink, 1.3f), pen.ring(1.2f, y, 0.55f, pen.soft(0.5f), 1.0f);
            if (seen(ckt::kSound) > 0.0 || seen(ckt::kLevel) > 0.0) pen.sound(2.0f, 0.0f, 1.0);
            break;
        case Is::Wire:
            ends(1.35f);
            pen.box(-1.35f, -0.24f, 1.35f, 0.24f, 3.0f, pen.shade(kMetals[std::clamp(static_cast<int>(p.get("metal")), 0, 3)]), pen.ink, 1.2f);
            break;
        case Is::Line: {
            pen.lead(0, {{-3.0f, -1.0f}, {-2.3f, -1.0f}, {-2.3f, 0.0f}, {-1.75f, 0.0f}}), pen.lead(2, {{3.0f, -1.0f}, {2.3f, -1.0f}, {2.3f, 0.0f}, {1.75f, 0.0f}});
            pen.lead(1, {{-3.0f, 1.0f}, {-1.3f, 1.0f}, {-1.3f, 0.65f}}), pen.lead(3, {{3.0f, 1.0f}, {1.3f, 1.0f}, {1.3f, 0.65f}});
            pen.box(-1.75f, -0.65f, 1.75f, 0.65f, 0.5f * kStep, pen.face, pen.ink);
            pen.line(-1.75f, 0.0f, 1.75f, 0.0f, pen.soft(0.55f), 1.4f);
            pen.arc(-1.3f, 0.0f, 0.64f, -88.0f, 88.0f, pen.soft(0.5f), 1.1f);
            break;
        }
        default:
            if (ckt::isBoard(p.is)) drawBoard(pen, p, live, alpha, tiny);
            break;
    }
    if (burnt && !ckt::isBoard(p.is)) {  // smoke has no symbol: a cross through it
        const ckt::Kind& k = p.kind();
        const float      x = 0.5f * (k.x0 + k.x1), y = 0.5f * (k.y0 + k.y1), r = std::min(1.0f, 0.55f * std::max(k.x1 - k.x0, k.y1 - k.y0));
        pen.line(x - r, y - r, x + r, y + r, red, 2.4f), pen.line(x - r, y + r, x + r, y - r, red, 2.4f);
    }
}

// The same small, for the shelf.
void Lab::drawTile(ckt::Is is, const Box& r) {
    const ckt::Kind& k = ckt::kindOf(is);
    ckt::Part        p = ckt::makePart(is);
    if (is == ckt::Is::Label) p.text = "OUT";
    if (is == ckt::Is::Note) p.text = "Words";
    float x0 = k.x0, y0 = k.y0, x1 = k.x1, y1 = k.y1;
    if (is == ckt::Is::Label) x1 = 3.1f;
    if (is == ckt::Is::Note) x1 = 3.0f;
    if (!ckt::isBoard(is))
        for (const ckt::Pin& q : k.pins)
            x0 = std::min(x0, static_cast<float>(q.x)), x1 = std::max(x1, static_cast<float>(q.x)), y0 = std::min(y0, static_cast<float>(q.y)), y1 = std::max(y1, static_cast<float>(q.y));
    const float s = std::min({(r.right - r.left) / ((x1 - x0) * kStep), (r.bottom - r.top) / ((y1 - y0) * kStep), 0.85f});
    D2D1_MATRIX_3X2_F was;
    a_.dc_->GetTransform(&was);
    a_.dc_->SetTransform(D2D1::Matrix3x2F::Translation(-0.5f * (x0 + x1) * kStep, -0.5f * (y0 + y1) * kStep) * D2D1::Matrix3x2F::Scale(s, s) *
                         D2D1::Matrix3x2F::Translation(0.5f * (r.left + r.right), 0.5f * (r.top + r.bottom)) * *D2D1::Matrix3x2F::ReinterpretBaseType(&was));
    const Colour ink = hex(theme::kText, 0.88f);
    drawSymbol(p, -1, 1.0f, ckt::isBoard(is) ? nullptr : &ink, true);
    a_.dc_->SetTransform(was);
}

}  // namespace dpapp
