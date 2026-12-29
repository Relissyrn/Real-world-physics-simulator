// app/lab_displays.cpp - what the modules look like that do not hang on an I2C bus (circuit/signals.cpp): LED squares, digits of
// seven segments, a colour display, lights that each have a colour of their own, and the sensors with one wire or two.
#include "lab_pen.hpp"

#include "../circuit/font.hpp"
#include "../circuit/modules.hpp"

namespace dpapp {

namespace {

// One digit about (x, y), leaning a little; w and h: from the middle of its left line to that of its right one, and from top to
// bottom. Bit 0 is the line at the top, 1 to 5 follow clockwise, 6 is the one in the middle.
template <class P>
void drawDigit(const P& pen, float x, float y, float w, float h, int lit, const D2D1_COLOR_F& ink, const D2D1_COLOR_F& dark) {
    const float t = 0.115f * w, gap = 0.045f * w, a = 0.5f * w, b = 0.5f * h;
    auto        at = [&](float u, float v) { return D2D1_POINT_2F{x + u - 0.1f * v, y + v}; };
    for (int k = 0; k < 7; ++k) {
        const D2D1_COLOR_F& c = lit >> k & 1 ? ink : dark;
        if (k % 3 == 0) {  // a line across: 0 at the top, 6 in the middle, 3 below
            const float v = k == 0 ? -b : k == 3 ? b : 0.0f, u = a - gap;
            pen.shape({at(-u, v), at(-u + t, v - t), at(u - t, v - t), at(u, v), at(u - t, v + t), at(-u + t, v + t)}, c, c, 0.2f);
        } else {
            const float u = k < 3 ? a : -a, v0 = (k == 1 || k == 5 ? -b : 0.0f) + gap, v1 = v0 + b - 2.0f * gap;
            pen.shape({at(u, v0), at(u + t, v0 + t), at(u + t, v1 - t), at(u, v1), at(u - t, v1 - t), at(u - t, v0 + t)}, c, c, 0.2f);
        }
    }
}

uint32_t rainbow(double t) {  // t: once around from 0 to 1
    uint32_t c = 0;
    for (int k = 0; k < 3; ++k) c = c << 8 | static_cast<uint32_t>(std::lround(255.0 * std::clamp(std::fabs(std::fmod(t * 6.0 + (k == 0 ? 0.0 : k == 1 ? 4.0 : 2.0), 6.0) - 3.0) - 1.0, 0.0, 1.0)));
    return c;
}

}  // namespace

// ---- The double pendulum --------------------------------------------------------------------------------------------------------
// Where its two balls are, in steps from its middle. It hangs down on the sheet however the part is turned.
void Lab::ballsOf(const ckt::Part& p, const ckt::Device* d, Point (&ball)[2]) {
    const double k  = ckt::kReach / (p.get("length1") + p.get("length2")), a = d ? d->seen(ckt::kAngle) : p.get("from1") * kPi / 180.0, b = d ? d->seen(ckt::kAngle2) : p.get("from2") * kPi / 180.0;
    const double l1 = k * p.get("length1"), l2 = k * p.get("length2");
    ball[0] = {static_cast<float>(l1 * std::sin(a)), static_cast<float>(l1 * std::cos(a))};
    ball[1] = {ball[0].x + static_cast<float>(l2 * std::sin(b)), ball[0].y + static_cast<float>(l2 * std::cos(b))};
}
void Lab::drawPendulum(const Pen& pen, const ckt::Part& p, const ckt::Device* d, bool on, float alpha) {
    auto         paint = [&](uint32_t rgb, float strength = 1.0f) { return hex(rgb, strength * alpha); };
    const Colour one = paint(theme::kArm1), two = paint(theme::kArm2), metal = paint(theme::light ? 0x7B8794 : 0x9AA5B1), dark = paint(theme::light ? 0x39434E : 0x2A323B);
    Point        ball[2];
    ballsOf(p, d, ball);
    if (!d && (pen.tiny || pen.ghost) && p.get("from1") == 0.0 && p.get("from2") == 0.0) ball[0] = {3.3f, -3.4f}, ball[1] = {1.1f, -7.6f};  // (a picture: one sees both arms)
    const Point c  = pen.at(0.0f, 0.0f);
    auto        at = [&](const Point& q) { return Point{c.x + q.x * kStep, c.y + q.y * kStep}; };
    auto        size = [&](const char* key) { return kStep * std::clamp(0.62f * static_cast<float>(std::cbrt(p.get(key))), 0.34f, 1.05f); };
    const float r1 = size("ball1"), r2 = size("ball2"), rod = std::max(1.0f, 0.34f * kStep);
    // The circle that the lower ball can reach, and the stand.
    a_.circle(c, static_cast<float>(ckt::kReach) * kStep, paint(theme::kInk, 0.07f), 1.0f);
    if (!d) {
        a_.line(c, at(ball[0]), one, rod, a_.roundStroke_), a_.line(at(ball[0]), at(ball[1]), two, rod, a_.roundStroke_);
        a_.disc(c, 0.62f * kStep, dark), a_.disc(c, 0.3f * kStep, metal), a_.disc(at(ball[0]), r1, one), a_.disc(at(ball[1]), r2, two);
        return;
    }
    // What moves is drawn last, over everything else.
    const std::vector<Point>& way = trails_[p.id];
    for (size_t i = 1; i < way.size(); ++i) {
        const float old = static_cast<float>(i) / static_cast<float>(way.size());
        marks_.push_back({at(way[i]), at(way[i - 1]), 0.0f, 0.7f * rod * old + 0.5f, paint(theme::kArm2, 0.5f * old * old)});
    }
    if (held_.part == p.id && hold_ == Hold::Grab) marks_.push_back({at(held_.to), at(ball[held_.ball - 1]), 0.0f, 1.4f, paint(theme::kInk, 0.6f)});
    marks_.push_back({at(ball[0]), c, 0.0f, rod, one}), marks_.push_back({at(ball[1]), at(ball[0]), 0.0f, rod, two});
    marks_.push_back({c, {}, 0.62f * kStep, 0.0f, dark}), marks_.push_back({c, {}, 0.3f * kStep, 0.0f, d->burnt ? paint(theme::kBad) : metal});
    marks_.push_back({at(ball[0]), {}, r1, 0.0f, one}), marks_.push_back({at(ball[1]), {}, r2, 0.0f, two});
    if (!on) pen.label(L"its sensors have no power", 0.0f, 10.1f, 0, kFontPin, paint(theme::kWarn));
}

void Lab::drawKit(const Pen& pen, const ckt::Part& p, const ckt::Device* d, bool on, float alpha) {
    using ckt::Is;
    const ckt::Kind&   k     = p.kind();
    const ckt::Screen* s     = d ? d->screen() : nullptr;
    const bool         tiny  = pen.tiny || !s, dead = d && !on;
    auto               paint = [&](uint32_t rgb, float strength = 1.0f) { return hex(rgb, strength * alpha); };
    const Colour       white = paint(0xFFFFFF, 0.92f), soft = paint(0xFFFFFF, 0.62f), amber = paint(0xFFC14D, 0.95f), edge = paint(0x2B333D);
    auto               right = [&](const std::wstring& t, float y, const Colour& c) { pen.label(t, k.x1 - 0.28f, y, -1, kFontPin, c); };
    const uint32_t     ink   = kLedInks[std::clamp(static_cast<int>(p.get("colour")), 0, 3)];
    switch (p.is) {
        case Is::Matrix:
        case Is::Banner: {
            const int   many = p.is == Is::Banner ? 4 : 1;
            const float x0 = p.is == Is::Banner ? -14.4f : -2.35f, step = p.is == Is::Banner ? 0.88f : 0.95f, side = 8.0f * step, y0 = -0.5f * side;
            for (int i = 0; i < many; ++i) pen.box(x0 + side * static_cast<float>(i), y0, x0 + side * static_cast<float>(i + 1), y0 + side, 1.5f, paint(kLedPaper), edge, 1.0f);
            if (!tiny) {
                drawScreen(pen, p, *s, x0, y0, x0 + side * static_cast<float>(many), y0 + side, alpha);
                pen.label(many > 1 ? L"4 x MAX7219" : L"MAX7219", x0, 4.4f, 1, kFontPin, soft);
                if (dead) pen.label(L"no power", x0 + 0.5f * side * static_cast<float>(many), 0.0f, 0, kFontPin, amber);
                break;
            }
            static const int kHeart[8] = {0x00, 0x36, 0x7F, 0x7F, 0x7F, 0x3E, 0x1C, 0x08};
            for (int x = 0; x < 8 * many; ++x)
                for (int y = 0; y < 8; ++y) {
                    const bool lit = many == 1 ? (kHeart[y] >> (7 - x) & 1) != 0 : x > 0 && x < 31 && (x - 1) % 6 < 5 && (ckt::letterDots("HELLO"[(x - 1) / 6])[(x - 1) % 6] >> y & 1);
                    if (lit) pen.disc(x0 + step * (static_cast<float>(x) + 0.5f), y0 + step * (static_cast<float>(y) + 0.5f), 0.46f * step, paint(ink));
                }
            break;
        }
        case Is::Digits8:
        case Is::Digits4: {
            const bool     eight = p.is == Is::Digits8;
            const int      many  = eight ? 8 : 4;
            const float    x0 = eight ? -11.5f : -4.5f, x1 = eight ? 11.2f : 6.6f, high = eight ? 3.1f : 2.6f, step = (x1 - x0 - 0.5f) / static_cast<float>(many), w = 0.52f * step, h = 1.2f * high;
            const double   glow = tiny ? 1.0 : s->back;
            const Colour   lamp = paint(blend(kLedPaper, ink, 0.3 + 0.7 * glow)), dark = paint(blend(kLedPaper, ink, 0.09));
            static const int kEight[8] = {0x06, 0x5B, 0xCF, 0x66, 0x6D, 0xFD, 0x07, 0x7F}, kFour[4] = {0x06, 0xDB, 0x4F, 0x66};
            pen.box(x0, -high, x1, high, 2.0f, paint(kLedPaper), edge, 1.0f);
            for (int i = 0; i < many; ++i) {
                const int   lit = tiny ? (eight ? kEight[i] : kFour[i]) : i < static_cast<int>(s->dots.size()) ? static_cast<int>(s->dots[static_cast<size_t>(i)]) : 0;
                const float x   = x0 + 0.25f + step * (static_cast<float>(i) + (eight ? 0.46f : 0.5f));
                drawDigit(pen, x, 0.0f, w, h, lit, lamp, dark);
                if (eight) pen.disc(x + 0.5f * w + 0.36f, 0.5f * h, 0.19f, lit & 0x80 ? lamp : dark);
                else if (i == 1)  // the colon
                    for (float y : {-0.24f, 0.24f}) pen.disc(x + 0.5f * step - 0.1f * y * h, y * h, 0.19f, lit & 0x80 ? lamp : dark);
            }
            if (tiny) break;
            pen.label(eight ? L"MAX7219" : L"TM1637", eight ? x0 : x1, high + (eight ? 1.0f : 0.72f), eight ? 1 : -1, kFontPin, soft);
            if (dead) pen.label(L"no power", 0.5f * (x0 + x1), 0.0f, 0, kFontPin, amber);
            break;
        }
        case Is::Tft: {
            constexpr float x0 = -7.2f, y0 = -8.85f, x1 = 7.2f, y1 = 9.15f;
            pen.box(x0 - 0.3f, y0 - 0.3f, x1 + 0.3f, y1 + 0.3f, 2.0f, paint(kLedPaper), edge, 1.0f);
            if (!pen.tiny && d) pen.label(L"ST7735", x0 - 0.2f, 10.03f, 1, kFontPin, soft), pen.label(p.get("tab") > 0.5 ? L"green tab" : L"black tab", 6.6f, 10.03f, -1, kFontPin, soft);
            if (tiny) {  // a picture
                a_.fillRect(pen.boxAt(x0, y0, x1, y1), paint(0x3F8CE0));
                pen.disc(2.6f, -4.0f, 2.3f, paint(0xFFE066));
                pen.shape({{x0, 3.4f}, {-3.4f, -1.2f}, {0.6f, 3.0f}, {3.2f, 0.4f}, {x1, 4.6f}, {x1, y1}, {x0, y1}}, paint(0x2E8B57), paint(0x2E8B57), 0.4f);
                a_.fillRect(pen.boxAt(x0, 6.0f, x1, y1), paint(0x1D5FA8));
                break;
            }
            if (dead) {
                a_.fillRect(pen.boxAt(x0, y0, x1, y1), paint(0x1A1D22));
                pen.label(L"no power", 0.0f, 0.0f, 0, kFontPin, amber);
                break;
            }
            drawScreen(pen, p, *s, x0, y0, x1, y1, alpha);
            if (d->seen(ckt::kGlow) < 0.5) a_.fillRect(pen.boxAt(x0, y0, x1, y1), paint(0x08090B, 0.9f));  // (no light behind it)
            break;
        }
        case Is::Strip:
        case Is::Ring:
        case Is::Square: {
            static const int kRings[4] = {8, 12, 16, 24};
            const int        n         = s ? s->w : p.is == Is::Strip ? static_cast<int>(p.get("count")) : p.is == Is::Ring ? kRings[std::clamp(static_cast<int>(p.get("size")), 0, 3)] : 64;
            float            pitch = 1.33f, x0 = -5.3f, y0 = -4.0f * pitch;
            int              wide = 8;
            if (p.is == Is::Strip) {  // in as many rows as let them be largest
                pitch = 0.0f;
                for (int rows = 1; rows <= 3; ++rows) {
                    const int   per  = (n + rows - 1) / rows;
                    const float size = std::min({20.4f / static_cast<float>(per), 4.7f / static_cast<float>(rows), 2.2f});
                    if (size > 1.3f * pitch) pitch = size, wide = per;
                }
                x0 = -10.4f, y0 = -0.5f * pitch * static_cast<float>((n + wide - 1) / wide);
            } else if (p.is == Is::Ring) {
                pitch = std::min(2.05f, 4.7f * 2.0f * static_cast<float>(kPi) / static_cast<float>(n));
                pen.ring(0.0f, 0.0f, 4.7f, paint(0x000000, 0.55f), 2.4f * kStep), pen.ring(0.0f, 0.0f, 5.9f, paint(0xFFFFFF, 0.2f), 0.8f), pen.ring(0.0f, 0.0f, 3.5f, paint(0xFFFFFF, 0.2f), 0.8f);
            }
            const float half = 0.39f * pitch;
            auto        spot = [&](int i) {
                if (p.is != Is::Ring) return Point{x0 + pitch * (static_cast<float>(i % wide) + 0.5f), y0 + pitch * (static_cast<float>(i / wide) + 0.5f)};
                const float t = 2.0f * static_cast<float>(kPi) * static_cast<float>(i) / static_cast<float>(n);
                return Point{4.7f * std::sin(t), -4.7f * std::cos(t)};
            };
            for (int i = 0; i < n; ++i) {
                const Point q = spot(i);
                pen.box(q.x - half, q.y - half, q.x + half, q.y + half, 1.2f, paint(0xDDE2E7), paint(0x9AA3AD, 0.8f), 0.7f);
            }
            for (int pass = 0; pass < 2; ++pass)  // the light falls on the neighbours, too
                for (int i = 0; i < n; ++i) {
                    const Point    q    = spot(i);
                    const uint32_t c    = s ? s->dots[static_cast<size_t>(i)] : rainbow(p.is == Is::Square ? (i % 8 + i / 8) / 16.0 : i / static_cast<double>(n));
                    const uint32_t most = std::max({c >> 16 & 255, c >> 8 & 255, c & 255});
                    if (!most) {
                        if (pass) pen.disc(q.x, q.y, 0.78f * half, paint(0x6B737C));
                        continue;
                    }
                    // An eye takes a tenth of the light for a good third of it.
                    const double   how  = std::pow(most / 255.0, 0.45);
                    const uint32_t pure = (c >> 16 & 255) * 255 / most << 16 | (c >> 8 & 255) * 255 / most << 8 | (c & 255) * 255 / most;
                    if (pass) pen.disc(q.x, q.y, 0.8f * half, paint(blend(blend(0x6B737C, pure, how), 0xFFFFFF, 0.22 * how)));
                    else if (!pen.tiny)
                        for (float r : {2.3f, 1.55f}) pen.disc(q.x, q.y, r * half, paint(pure, 0.2f * static_cast<float>(how)));
                }
            if (pen.tiny) break;
            if (p.is == Is::Strip) {
                if (pitch > 1.15f && n <= wide)
                    for (int i = 0; i < n; ++i) pen.word(std::to_wstring(i), spot(i).x, y0 + pitch + 0.45f, kFontPin, soft);
                if (dead) pen.label(L"no power", -10.4f, -2.45f, 1, kFontPin, amber);
            } else if (p.is == Is::Ring) {
                pen.word(L"0", 0.0f, -2.9f, kFontPin, soft);
                pen.arc(0.0f, 0.0f, 2.9f, -78.0f, -40.0f, soft, 1.1f);
                const float t = -40.0f * static_cast<float>(kPi) / 180.0f;
                pen.head(2.9f * std::cos(t), 2.9f * std::sin(t), -std::sin(t), std::cos(t), 0.42f, soft);
                pen.word(std::to_wstring(n) + L" LEDs", 0.0f, -0.5f, kFontPin, soft), pen.word(p.get("type") > 0.5 ? L"SK6812" : L"WS2812B", 0.0f, 0.55f, kFontPin, soft);
                if (dead) pen.word(L"no power", 0.0f, 1.8f, kFontPin, amber);
            } else {
                pen.label(p.get("type") > 0.5 ? L"SK6812" : L"WS2812B", -5.3f, 6.1f, 1, kFontPin, soft);
                if (dead) pen.label(L"no power", 5.3f, 6.1f, -1, kFontPin, amber);
            }
            break;
        }
        case Is::Gps: {
            pen.box(0.3f, -4.1f, 5.4f, 1.0f, 1.5f, paint(0xC9B58A), paint(0x8A7A55), 1.0f), pen.box(0.75f, -3.65f, 4.95f, 0.55f, 1.0f, paint(0xDDD5C0), paint(0xF4EFE2), 1.0f);  // its aerial
            pen.disc(2.35f, -1.05f, 0.24f, paint(0x8C8F94));
            if (pen.tiny || !d) break;
            if (dead) {
                right(L"no power", 2.0f, amber), right(L"NEO-6M", 4.4f, soft);
                break;
            }
            // Where it takes itself to be, as it says it.
            const std::wstring all = fromUtf8(d->words());
            const size_t       a = all.find(L", "), b = a == std::wstring::npos ? a : all.find(L", ", a + 2);
            if (b == std::wstring::npos) right(L"searching ...", 2.0f, amber);
            else right(all.substr(0, a), 1.75f, white), right(all.substr(a + 2, b - a - 2), 2.7f, white), right(all.substr(b + 2), 3.65f, soft);
            right(L"NEO-6M", 4.5f, soft);
            break;
        }
        case Is::Damp: {
            const bool     blue = p.get("type") > 0.5;
            const uint32_t body = blue ? 0x4C9BDC : 0xE6EAEE, slit = blue ? 0x1E4E78 : 0x7B848E;
            pen.box(0.1f, -3.4f, 2.7f, 0.5f, 1.5f, paint(body), paint(slit), 1.0f);
            for (int x = 0; x < 3; ++x)
                for (int y = 0; y < 5; ++y) {
                    const float u = 0.42f + 0.72f * static_cast<float>(x), v = -3.0f + 0.66f * static_cast<float>(y);
                    a_.fillRect(pen.boxAt(u, v, u + 0.5f, v + 0.36f), paint(slit, 0.85f));
                }
            if (pen.tiny || !d) break;
            if (dead) right(L"no power", 1.6f, amber);
            else right(labValue(p.get("celsius"), ckt::kCelsius, 3, true), 1.2f, white), right(wfmt(L"%.0f %%", p.get("percent")), 2.2f, white);
            right(blue ? L"DHT11" : L"DHT22", 3.4f, soft);
            break;
        }
        default: {  // the DS18B20: a small case with three legs
            for (float x : {1.55f, 2.2f, 2.85f}) pen.line(x, -0.9f, x, 0.1f, paint(0xC9CFD6), 1.6f);
            pen.shape({{1.15f, -0.8f}, {1.15f, -2.0f}, {1.5f, -2.55f}, {2.9f, -2.55f}, {3.25f, -2.0f}, {3.25f, -0.8f}}, paint(0x0B0D10), paint(0x6B737C), 1.0f);
            if (pen.tiny || !d) break;
            pen.word(L"18B20", 2.2f, -1.6f, kFontPin, paint(0xC4CBD3));
            if (dead) right(L"no power", 1.0f, amber);
            else right(labValue(p.get("celsius"), ckt::kCelsius, 3, true), 1.0f, white);
            const std::wstring number = fromUtf8(d->words());  // 28- and twelve digits: the last ones are enough to tell one from another
            right(L"\u2026" + number.substr(number.size() > 6 ? number.size() - 6 : 0), 2.1f, soft);
            break;
        }
    }
}

}  // namespace dpapp
