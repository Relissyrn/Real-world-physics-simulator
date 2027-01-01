// app/lab_pen.hpp - draws in a part's own coordinates, as it lies turned and mirrored on the circuit lab's sheet: what the symbols
// (lab_symbols.cpp) and the pictures of the modules (lab_modules.cpp) are made with.
#pragma once
#include "lab.hpp"

namespace dpapp {

constexpr float    kBody = 1.7f, kLead = 2.0f, kFine = 1.1f;                          // DIPs: how wide lines are
constexpr uint32_t kLedPaper = 0x0D0F12, kLedInks[4] = {0xFF4238, 0x3DE06A, 0x55A4FF, 0xF1F6FF};  // what LEDs stand on; red, green, blue, white

inline uint32_t blend(uint32_t a, uint32_t b, double t) {
    uint32_t c = 0;
    for (int s : {0, 8, 16}) c |= static_cast<uint32_t>(std::lround((a >> s & 255) + (static_cast<double>(b >> s & 255) - (a >> s & 255)) * std::clamp(t, 0.0, 1.0))) << s;
    return c;
}

// How a pin is called inside a chip: "/Q" is a Q with a bar over it.
inline std::wstring pinWord(const std::string& name) {
    if (name == "clock") return L"";
    if (name == "/set") return L"S\u0305";
    if (name == "/reset") return L"R\u0305";
    if (name == "/Q") return L"Q\u0305";
    std::wstring s = fromUtf8(name);
    for (wchar_t& c : s) c = c == L'-' ? L'\u2212' : c;  // (V-: a minus, not a hyphen)
    return s;
}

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
    // Words along the part's own x axis, or down its y axis, readable however it is turned. side 1: they begin at (x, y); -1: they end there.
    void label(const std::wstring& s, float x, float y, int side, FontId f, const Colour& c, bool down = false) const {
        const Point q = at(x, y), e = down ? at(x, y + 1.0f) : at(x + 1.0f, y);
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

}  // namespace dpapp
