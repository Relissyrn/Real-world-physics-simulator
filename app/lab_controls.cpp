// app/lab_controls.cpp - what hands work: a keypad, a rotary encoder, a joystick, the dome of a motion sensor; and the stepper
// motors with the boards that drive them. How they look, and how the mouse works them where they lie on the sheet.
#include "lab_pen.hpp"

namespace dpapp {

namespace {

using ckt::Is;

// Where the hand takes hold (steps from the middle of the part).
constexpr float kKnobX = 1.2f, kKnobR = 2.7f, kPushR = 1.2f;  // the encoder's knob, and its middle
constexpr float kStickX = 1.0f, kStickR = 3.1f, kTiltR = 1.45f, kCapR = 1.6f, kClickX = 3.85f, kClickY = 3.05f, kClickR = 0.5f;
constexpr float kDomeX = 1.65f, kDomeR = 2.3f;
constexpr double kClick = 2.0 * kPi / 20.0;  // rad: from one click of the encoder to the next

// The keys of a keypad, row by row. The narrow one has three in a row, and wider ones.
struct Keys {
    bool  narrow;
    float w, h = 0.86f, apart;  // half their size; from the middle of one to the next one's
    explicit Keys(const ckt::Part& p) : narrow(p.get("kind") > 0.5), w(narrow ? 1.34f : 0.99f), apart(narrow ? 3.1f : 2.36f) {}
    bool          has(int key) const { return !narrow || key % 4 < 3; }
    D2D1_POINT_2F at(int key) const { return {apart * (static_cast<float>(key % 4) - (narrow ? 1.0f : 1.5f)), -4.15f + 2.12f * static_cast<float>(key / 4)}; }
};
bool within(const D2D1_POINT_2F& q, float x, float y, float r) { return std::hypot(q.x - x, q.y - y) <= r; }

// How a stepper motor's wires are coloured.
constexpr uint32_t kSmallWires[5] = {0x3B82F0, 0xF08DB8, 0xF3CF35, 0xF28A2A, 0xE5443C}, kLargeWires[4] = {0x3B82F0, 0xE5443C, 0x16191D, 0x35A85C};

}  // namespace

// ---- Hands -------------------------------------------------------------------------------------------------------------------------
// A place on the sheet as the part itself sees it, however it is turned and mirrored: steps from its middle.
D2D1_POINT_2F Lab::seenFrom(const ckt::Part& p, const Point& onSheet) {
    Point q{onSheet.x - static_cast<float>(p.at.x), onSheet.y - static_cast<float>(p.at.y)};
    for (int i = 0; i < (p.turn & 3); ++i) q = {q.y, -q.x};
    if (p.flip) q.x = -q.x;
    return q;
}

// What of a part the mouse can work at this place: a key (1 to 16), the knob or the stick (1), what presses it (2), the dome (1). 0: nothing.
int Lab::gripAt(float x, float y, const ckt::Part& p) const {
    const Point q = seenFrom(p, toSheet(x, y));
    switch (p.is) {
        case Is::Keypad: {
            const Keys keys(p);
            for (int k = 0; k < 16; ++k)
                if (const Point c = keys.at(k); keys.has(k) && std::fabs(q.x - c.x) <= keys.w && std::fabs(q.y - c.y) <= keys.h) return k + 1;
            return 0;
        }
        case Is::Encoder: return within(q, kKnobX, 0.0f, kPushR) ? kPushes : within(q, kKnobX, 0.0f, kKnobR) ? 1 : 0;
        case Is::Joystick: return within(q, kClickX, kClickY, kClickR + 0.2f) ? kPushes : within(q, kStickX, 0.0f, kStickR) ? 1 : 0;
        case Is::Pir: return within(q, kDomeX, 0.0f, kDomeR) ? 1 : 0;
        default: return 0;
    }
}

// How far round its knob the mouse is, on the sheet: a knob turns as one sees it, also if its board lies on its side.
double Lab::knobAngle(float x, float y, const ckt::Part& p) const {
    Point c{p.flip ? -kKnobX : kKnobX, 0.0f};
    for (int i = 0; i < (p.turn & 3); ++i) c = {-c.y, c.x};
    const Point q = toSheet(x, y);
    return std::atan2(q.y - static_cast<float>(p.at.y) - c.y, q.x - static_cast<float>(p.at.x) - c.x);
}

void Lab::takeGrip(float x, float y, const ckt::Part& p, int grip) {
    hold_ = Hold::Grab, held_ = Held{}, held_.part = p.id, held_.ball = grip;
    if (p.is == Is::Encoder) held_.angle = knobAngle(x, y, p), held_.clicks = p.get("turned");
    pullGrip(x, y);
}
void Lab::pullGrip(float x, float y) {
    const int i = sheet_.part(held_.part);
    if (i < 0) return;
    const ckt::Part& p = sheet_.parts[static_cast<size_t>(i)];
    switch (p.is) {
        case Is::Pendulum: return pullBall(x, y);
        case Is::Encoder: {
            const double now = knobAngle(x, y, p);
            held_.turned += std::remainder(now - held_.angle, 2.0 * kPi), held_.angle = now;
            const ckt::Field& f = p.kind().fields[static_cast<size_t>(p.kind().field("turned"))];
            return setField(p.id, p.kind().field("turned"), std::clamp(held_.clicks + std::round(held_.turned / kClick), f.lo, f.hi));
        }
        case Is::Joystick: {  // (its right stays right in the mirror)
            const Point q = seenFrom(p, toSheet(x, y));
            return live_.hold(p.id, held_.ball, (q.x - kStickX) / (p.flip ? -kTiltR : kTiltR), -q.y / kTiltR);
        }
        default: return live_.hold(p.id, held_.ball, 0.0, 0.0);
    }
}

// ---- How they look -------------------------------------------------------------------------------------------------------------------
void Lab::drawControl(const Pen& pen, const ckt::Part& p, int live, float alpha, bool tiny) {
    const ckt::Kind&   k     = p.kind();
    const ckt::Device* d     = live >= 0 ? live_.device(live) : nullptr;
    auto               paint = [&](uint32_t rgb, float strength = 1.0f) { return hex(rgb, strength * alpha); };
    auto               seen  = [&](ckt::Seen s) { return d ? d->seen(s) : 0.0; };
    const Colour       white = paint(0xFFFFFF, 0.92f), dim = paint(0xFFFFFF, 0.6f), dark = paint(0x14171B), metal = paint(theme::light ? 0xC3CAD1 : 0xAEB6BF), rim = paint(0x6D7782), amber = paint(0xFFC14D, 0.95f);
    const bool         warm  = p.is == Is::GearStepper || p.is == Is::Stepper || p.is == Is::Uln2003 || p.is == Is::A4988;
    std::wstring       first, second;  // what it says of itself
    if (d && !tiny) {
        const std::wstring all = fromUtf8(d->words());
        first                  = all.substr(0, all.find(L'\n'));
        if (all.find(L'\n') != std::wstring::npos) second = all.substr(all.find(L'\n') + 1);
    }
    // Something that turns: a line from the middle, clockwise from the top. (On a running sheet it is drawn last, over everything.)
    auto pointer = [&](float x, float y, double angle, float from, float to, float w, const Colour& c) {
        const Point  m = pen.at(x, y);
        const float  s = static_cast<float>(std::sin(angle)) * kStep, u = -static_cast<float>(std::cos(angle)) * kStep;
        const Point  a{m.x + from * s, m.y + from * u}, b{m.x + to * s, m.y + to * u};
        if (live >= 0) marks_.push_back({b, a, 0.0f, w * thick_, c});
        else a_.line(a, b, c, w * thick_, a_.roundStroke_);
    };
    switch (p.is) {
        case Is::Keypad: {
            drawCard(pen, p, live, alpha, tiny, 0x23292F);
            const Keys     keys(p);
            const unsigned down = static_cast<unsigned>(seen(ckt::kLevel));
            for (int i = 0; i < 16; ++i) {
                if (!keys.has(i)) continue;
                const Point    c      = keys.at(i);
                const bool     red    = i % 4 == 3 || i == 12 || i == 14, held = (down >> i & 1) != 0;
                const uint32_t colour = red ? 0xBF3A34 : 0x2B62C4;
                if (held) pen.light(c.x, c.y, 0.8f, 0xFFD27A, 0.9);
                pen.box(c.x - keys.w, c.y - keys.h, c.x + keys.w, c.y + keys.h, 3.0f, paint(held ? blend(colour, 0xFFFFFF, 0.38) : colour), held ? white : paint(0x0B0D10, 0.75f), held ? 1.8f : 1.0f);
                if (!tiny) pen.word(std::wstring(1, L"123A456B789C*0#D"[i]), c.x, c.y, kFontButton, white);
            }
            break;
        }
        case Is::Encoder: {
            drawCard(pen, p, live, alpha, tiny, 0x17323F);
            const bool   pushed = seen(ckt::kClosed) > 0.5;
            const double turned = seen(ckt::kAngle);
            const Point  c      = pen.at(kKnobX, 0.0f);
            pen.disc(kKnobX, 0.0f, kKnobR, metal), pen.ring(kKnobX, 0.0f, kKnobR, rim, 1.0f), pen.disc(kKnobX, 0.0f, kKnobR - 0.28f, paint(0x262C33));
            for (int i = 0; i < 20; ++i) {  // its ridges: one for each click
                const float t = static_cast<float>(turned + i * kClick), s = std::sin(t) * kStep, u = -std::cos(t) * kStep;
                a_.line({c.x + 2.02f * s, c.y + 2.02f * u}, {c.x + 2.34f * s, c.y + 2.34f * u}, paint(0x5B6570), 1.3f * thick_, a_.roundStroke_);
            }
            pen.disc(kKnobX, 0.0f, kPushR, pushed ? paint(blend(0x343C45, 0xFFD27A, 0.45)) : paint(0x3A434D)), pen.ring(kKnobX, 0.0f, kPushR, pushed ? amber : paint(0x0F1215, 0.8f), 1.2f);
            pointer(kKnobX, 0.0f, turned, 1.32f, 1.95f, 2.6f, white);
            break;
        }
        case Is::Joystick: {
            drawCard(pen, p, live, alpha, tiny, 0x1B1F24);
            const float x = kStickX + (p.flip ? -kTiltR : kTiltR) * static_cast<float>(seen(ckt::kAngle)), y = -kTiltR * static_cast<float>(seen(ckt::kAngle2));
            const bool  pushed = seen(ckt::kClosed) > 0.5;
            pen.disc(kStickX, 0.0f, kStickR, paint(0x2A3037)), pen.ring(kStickX, 0.0f, kStickR, paint(0x69737E), 1.2f);
            for (float s : {-1.0f, 1.0f}) pen.line(kStickX + 2.35f * s, 0.0f, kStickX + 2.85f * s, 0.0f, paint(0x7E8994), 1.2f), pen.line(kStickX, 2.35f * s, kStickX, 2.85f * s, paint(0x7E8994), 1.2f);
            pen.disc(0.5f * (x + kStickX), 0.5f * y, 0.95f, paint(0x0C0E11));
            pen.disc(x, y, kCapR, paint(pushed ? blend(0x3A434D, 0xFFD27A, 0.4) : 0x3A434D)), pen.ring(x, y, kCapR, pushed ? amber : paint(0x8C97A3), 1.3f), pen.ring(x, y, 1.05f, paint(0x14181C, 0.7f), 1.1f);
            pen.disc(kClickX, kClickY, kClickR, pushed ? amber : paint(0x3A434D)), pen.ring(kClickX, kClickY, kClickR, paint(0x8C97A3), 1.1f);  // (a hand presses the stick itself: here a button does it)
            break;
        }
        case Is::Pir: {
            drawCard(pen, p, live, alpha, tiny, 0x1F6B3F);
            const bool moves = seen(ckt::kClosed) > 0.5, high = seen(ckt::kGlow) > 0.5;
            if (moves) pen.light(kDomeX, 0.0f, 1.5f, 0xFF9A5A, 0.8);
            pen.disc(kDomeX, 0.0f, kDomeR, paint(theme::light ? 0xF4F6F8 : 0xE4E9EE)), pen.ring(kDomeX, 0.0f, kDomeR, paint(0x8995A1), 1.2f);
            const Colour facet = paint(moves ? 0xF08A4B : 0xB4BEC8);
            for (float r : {0.75f, 1.6f}) pen.ring(kDomeX, 0.0f, r, facet, 1.0f);
            for (int i = 0; i < 12; ++i) {
                const float t = static_cast<float>(i * kPi / 6.0), from = i % 2 ? 1.6f : 0.75f;
                pen.line(kDomeX + from * std::cos(t), from * std::sin(t), kDomeX + kDomeR * std::cos(t), kDomeR * std::sin(t), facet, 1.0f);
            }
            if (!tiny) {
                if (high) pen.light(-2.55f, -0.75f, 0.35f, 0xFF5A48, 0.9);
                pen.disc(-2.55f, -0.75f, 0.16f, high ? paint(0xFF7A68) : paint(0x0A0C0F, 0.7f));  // (while OUT is high)
                if (live >= 0 && first.empty()) pen.label(L"no power", kDomeX, 2.8f, 0, kFontPin, amber);
            }
            break;
        }
        case Is::GearStepper: {
            // A plug with wires of five colours, two ears, a can, and a shaft that does not sit in its middle.
            for (size_t i = 0; i < 5; ++i) pen.line(static_cast<float>(k.pins[i].x), static_cast<float>(k.pins[i].y), -4.6f, static_cast<float>(k.pins[i].y), live < 0 && tiny ? hex(theme::kText, 0.6f * alpha) : pen.pin(static_cast<int>(i)), kLead);
            constexpr float c = 0.92f, r = 2.75f, axis = c + 0.8f;  // where the can and the shaft have their middles
            pen.box(c - 0.7f, -3.7f, c + 0.7f, 3.7f, 5.0f, metal, rim, 1.1f);
            for (float s : {-1.0f, 1.0f}) pen.disc(c, 3.25f * s, 0.24f, paint(theme::light ? 0xF4F6F8 : 0x1B2127));
            pen.box(-4.6f, -2.65f, -1.4f, 2.65f, 3.0f, paint(0xEEF1F4), rim, 1.0f);
            for (size_t i = 0; i < 5; ++i) {
                const float y = static_cast<float>(k.pins[i].y);
                pen.disc(-4.22f, y, 0.24f, paint(kSmallWires[i]));
                if (!tiny) pen.label(pinWord(k.pins[i].name), -3.9f, y, 1, kFontPin, paint(0x2A323B));
            }
            pen.disc(c, 0.0f, r, metal), pen.ring(c, 0.0f, r, rim, 1.2f), pen.ring(c, 0.0f, r - 0.42f, paint(0x8C97A3, 0.5f), 1.0f);
            pen.disc(axis, 0.0f, 0.72f, paint(0x98A3AE)), pen.ring(axis, 0.0f, 0.72f, rim, 1.0f);
            pointer(axis, 0.0f, seen(ckt::kAngle), 0.0f, 1.75f, 4.2f, paint(theme::kAccent)), pen.disc(axis, 0.0f, 0.36f, paint(0xD6AE55));
            break;
        }
        case Is::Stepper: {
            for (size_t i = 0; i < 4; ++i) pen.line(static_cast<float>(k.pins[i].x), static_cast<float>(k.pins[i].y), k.x0, static_cast<float>(k.pins[i].y), live < 0 && tiny ? hex(theme::kText, 0.6f * alpha) : pen.pin(static_cast<int>(i)), kLead);
            pen.box(k.x0, k.y0, k.x1, k.y1, 9.0f, paint(0x23282E), paint(theme::light ? 0x14171B : 0x5C6773, 0.9f), 1.2f);
            constexpr float c = 0.75f, h = 3.35f, cut_ = 0.75f;  // the front plate: where its middle is, half its size, its corners
            pen.shape({{c - h + cut_, -h}, {c + h - cut_, -h}, {c + h, -h + cut_}, {c + h, h - cut_}, {c + h - cut_, h}, {c - h + cut_, h}, {c - h, h - cut_}, {c - h, -h + cut_}}, metal, rim, 1.1f);
            for (float s : {-1.0f, 1.0f})
                for (float t : {-1.0f, 1.0f}) pen.disc(c + 2.62f * s, 2.62f * t, 0.3f, paint(0x3A434D)), pen.ring(c + 2.62f * s, 2.62f * t, 0.3f, rim, 1.0f);
            for (size_t i = 0; i < 4; ++i) {
                const float y = static_cast<float>(k.pins[i].y);
                pen.disc(-3.95f, y, 0.24f, paint(kLargeWires[i])), pen.ring(-3.95f, y, 0.24f, paint(0xFFFFFF, 0.45f), 1.0f);
                if (!tiny) pen.label(pinWord(k.pins[i].name), -3.6f, y, 1, kFontPin, white);
            }
            pen.disc(c, 0.0f, 1.75f, paint(theme::light ? 0xDCE1E6 : 0xC9D0D7)), pen.ring(c, 0.0f, 1.75f, rim, 1.0f);
            pointer(c, 0.0f, seen(ckt::kAngle), 0.0f, 2.35f, 4.6f, paint(theme::kAccent)), pen.disc(c, 0.0f, 0.42f, paint(0x7E8994));
            break;
        }
        case Is::Uln2003: {
            drawCard(pen, p, live, alpha, tiny, 0x1C5A86);
            pen.box(-1.75f, -3.3f, 1.75f, 1.55f, 2.0f, dark, paint(0x000000, 0.5f), 1.0f);
            if (!tiny) pen.disc(-1.4f, -2.95f, 0.12f, paint(0xFFFFFF, 0.35f)), pen.word(L"ULN2003", 0.0f, -0.9f, kFontPin, dim);
            for (int i = 0; i < 4; ++i) {
                const float  x    = -1.95f + 1.3f * static_cast<float>(i);
                const double glow = d ? d->share(6 + i) : 0.0;
                if (glow > 0.02) pen.light(x, 2.75f, 0.42f, 0xFF4B3E, std::pow(glow, 0.45));
                pen.disc(x, 2.75f, 0.27f, paint(blend(0x5A2320, 0xFF6A5C, std::pow(glow, 0.45))));
                if (!tiny) pen.word(std::wstring(1, L"ABCD"[i]), x, 3.45f, kFontPin, dim);
            }
            break;
        }
        case Is::A4988: {
            drawCard(pen, p, live, alpha, tiny, 0x8E2430);
            pen.box(-1.5f, -4.2f, 1.5f, -1.2f, 2.0f, dark, paint(0x000000, 0.5f), 1.0f);
            if (p.get("sink") > 0.5) {
                pen.box(-1.25f, -3.95f, 1.25f, -1.45f, 1.0f, paint(0x7FA6C9), paint(0x3F5A72), 1.0f);
                for (float x : {-0.75f, -0.25f, 0.25f, 0.75f}) pen.line(x, -3.8f, x, -1.6f, paint(0x3F5A72), 1.4f);
            } else if (!tiny) {
                pen.word(L"A4988", 0.0f, -2.7f, kFontPin, dim);
            }
            // The little screw that sets its limit, a quarter of a turn to each side of its middle.
            const double at = std::log(std::clamp(p.get("amps"), 0.05, 2.5) / 0.35) / std::log(2.5 / 0.35) * 0.75 * kPi;
            pen.disc(0.0f, 3.05f, 0.55f, paint(0xD9DEE3)), pen.ring(0.0f, 3.05f, 0.55f, paint(0x4A535D), 1.0f);
            for (double t : {at, at + 0.5 * kPi}) {
                const float x = 0.36f * static_cast<float>(std::sin(t)), y = 0.36f * static_cast<float>(std::cos(t));
                pen.line(-x, 3.05f + y, x, 3.05f - y, paint(0x39424C), 1.5f);
            }
            if (tiny) break;
            const bool runs = seen(ckt::kLevel) > 0.5;
            pen.word(first, 0.0f, -0.1f, kFontPin, white);
            if (second.find(L", ") != std::wstring::npos && runs) {  // the currents of its two windings, one below the other
                pen.word(second.substr(0, second.find(L", ")), 0.0f, 0.95f, kFontPin, amber), pen.word(second.substr(second.find(L", ") + 2), 0.0f, 1.9f, kFontPin, amber);
            } else {
                const size_t half = second.size() > 11 ? second.find(L' ', 8) : std::wstring::npos;  // (there is little room)
                pen.word(second.substr(0, half), 0.0f, 0.95f, kFontPin, amber);
                if (half != std::wstring::npos) pen.word(second.substr(half + 1), 0.0f, 1.9f, kFontPin, amber);
            }
            break;
        }
        default: break;
    }
    // One that becomes hot glows.
    if (warm && d && !d->burnt && d->celsius() > 60.0) pen.light(p.is == Is::Stepper ? 0.75f : 0.0f, 0.0f, 2.2f, 0xFF5A2A, std::min(1.0, (d->celsius() - 60.0) / 90.0));
}

}  // namespace dpapp
