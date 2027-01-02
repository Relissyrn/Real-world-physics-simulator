// app/lab_modules.cpp - the modules that computers talk to, as the small boards that they are: what a display shows, what a
// sensor feels, which outputs are on. And what is said over a computer's buses, conversation by conversation.
#include "lab_pen.hpp"

#include "../circuit/modules.hpp"

namespace dpapp {

namespace {

struct CardLook {
    uint32_t       mask;    // the colour of the board
    const wchar_t* chip;
    float          lx, ly;  // where its light is (steps)
};
CardLook lookOf(ckt::Is is) {
    switch (is) {
        case ckt::Is::Oled: return {0x14315E, L"SSD1306", 6.45f, -4.45f};
        case ckt::Is::TextLcd: return {0x1B6B3F, L"HD44780", 10.45f, -4.17f};
        case ckt::Is::Lcd16: return {0x1B6B3F, L"HD44780", 10.3f, 4.25f};
        case ckt::Is::Climate: return {0x5A2E83, L"BME280", 2.5f, -3.5f};
        case ckt::Is::Motion: return {0x1B4B91, L"MPU-6050", 3.5f, -5.5f};
        case ckt::Is::Lux: return {0x1F5C8F, L"BH1750", 2.5f, -4.5f};
        case ckt::Is::Clock: return {0x123F63, L"DS3231", 3.5f, -5.5f};
        case ckt::Is::Volts16: return {0x16408A, L"ADS1115", 3.5f, -5.5f};
        case ckt::Is::Power: return {0x2B2F83, L"INA219", 3.5f, -3.5f};
        case ckt::Is::Dac12: return {0x9C2531, L"MCP4725", 2.5f, -3.5f};
        case ckt::Is::Expander: return {0x0F5F7A, L"PCF8574", 0.25f, -4.45f};
        case ckt::Is::Servos16: return {0x0F4C81, L"PCA9685", 1.1f, -8.5f};
        case ckt::Is::Gps: return {0x1B4B91, L"NEO-6M", 5.5f, -4.5f};
        case ckt::Is::Damp: return {0x2A2F37, L"DHT22", -2.5f, -3.5f};
        case ckt::Is::Dallas: return {0x2A2F37, L"DS18B20", 3.5f, -2.5f};
        case ckt::Is::Tft: return {0x8E2A32, L"ST7735", 7.2f, 10.03f};
        case ckt::Is::SdCard: return {0x1B4B91, L"", 7.35f, -5.35f};
        case ckt::Is::Matrix: return {0x17462F, L"MAX7219", 7.5f, -4.45f};
        case ckt::Is::Banner: return {0x17462F, L"MAX7219", 16.5f, -4.45f};
        case ckt::Is::Digits8: return {0x17462F, L"MAX7219", 13.5f, -4.45f};
        case ckt::Is::Digits4: return {0x14315E, L"TM1637", 6.55f, -3.4f};
        case ckt::Is::Strip: return {0x23282E, L"WS2812B", 12.5f, -2.45f};
        case ckt::Is::Ring: return {0x23282E, L"WS2812B", 6.5f, -6.5f};
        case ckt::Is::Square: return {0x23282E, L"WS2812B", 7.5f, -6.45f};
        case ckt::Is::Pendulum: return {theme::light ? 0xE9EDF1u : 0x1A2129u, L"AS5048A", 10.2f, -10.2f};
        default: return {0x2A2F37, L"AT24C256", 2.5f, -3.5f};
    }
}

// An LCD's window, the places of its letters, and its darkest dots: without the light behind them, and with it. (light: a share of
// what it is made for. The eye takes a third of it for more than two thirds.)
struct Glass {
    uint32_t window, place, dot;
};
constexpr int kLit = 32;  // so many steps its brightness has
int   litOf(double light) { return static_cast<int>(std::lround(kLit * std::cbrt(std::clamp(light, 0.0, 1.0)))); }
Glass glassOf(bool green, int lit) {
    static const Glass kDark[2] = {{0x0C1632, 0x0E1A3A, 0x33456F}, {0x77864B, 0x717F46, 0x27300F}}, kBright[2] = {{0x2145C6, 0x274DD0, 0xF3F8FF}, {0xA9C726, 0xA1BE20, 0x18250A}};
    const Glass &a = kDark[green ? 1 : 0], &b = kBright[green ? 1 : 0];
    const double t = static_cast<double>(lit) / kLit;
    return {blend(a.window, b.window, t), blend(a.place, b.place, t), blend(a.dot, b.dot, t)};
}
constexpr uint32_t kOledPaper = 0x05070A, kOledInks[3] = {0xE9F3FF, 0x46BDFF, 0xFFDF45};  // white, blue, yellow

}  // namespace

// What a display shows. Its picture is a bitmap with as many pixels to a dot as it has on the screen, so that the dots stay
// sharp; from three on there is a gap between them, as there is on a real one.
void Lab::drawScreen(const Pen& pen, const ckt::Part& p, const ckt::Screen& s, float x0, float y0, float x1, float y1, float alpha) {
    if (s.w <= 0 || s.h <= 0 || s.dots.size() != static_cast<size_t>(s.w * s.h)) return;
    if (p.flip) x1 = -std::exchange(x0, -x1);  // (a board seen from its other side still has letters that can be read)
    D2D1_MATRIX_3X2_F was;
    a_.dc_->GetTransform(&was);
    const bool  letters = p.is == ckt::Is::TextLcd || p.is == ckt::Is::Lcd16, green = letters && p.get("colour") > 0.5, leds = p.is == ckt::Is::Matrix || p.is == ckt::Is::Banner;
    const int   lit  = litOf(p.is == ckt::Is::Lcd16 ? live_.seenLight(livePart(p.id)) : s.back);
    const float dot  = (x1 - x0) * kStep * std::hypot(was._11, was._12) * a_.dpi_ / 96.0f / static_cast<float>(s.w);
    const int   cell = std::clamp(static_cast<int>(std::ceil(dot - 0.05f)), 1, leds ? 20 : 6), shade = static_cast<int>(p.get("colour")), look = shade * (kLit + 1) + lit, w = s.w * cell, h = s.h * cell;
    Shown&      q    = screens_[p.id];
    q.frame          = screenFrame_;
    if (!q.bitmap || q.cell != cell || q.picture != s.changed || q.look != look) {
        // The colours of all brightnesses, for the strip at the top and for the rest.
        uint32_t    inks[2][256];
        const Glass glass = glassOf(green, lit);
        const int   strip = !letters && shade == 2 ? 16 : 0;
        for (int v = 0; v < 256; ++v) {
            const double t = v / 255.0;
            inks[0][v]     = 0xFF000000u | (letters ? blend(glass.place, glass.dot, t) : blend(kOledPaper, kOledInks[2], t));
            inks[1][v]     = letters ? inks[0][v] : 0xFF000000u | blend(kOledPaper, kOledInks[shade == 0 ? 0 : 1], t);
        }
        const uint32_t gap = 0xFF000000u | (leds ? kLedPaper : letters ? glass.window : kOledPaper);
        pixels_.assign(static_cast<size_t>(w * h), gap);
        const int wide = cell >= 3 && !s.colour ? cell - 1 : cell;
        if (leds) {  // round ones: how much of each pixel does one cover?
            const uint32_t lamp = kLedInks[std::clamp(shade, 0, 3)];
            double         cover[20 * 20];
            for (int k = 0; k < cell * cell; ++k) cover[k] = cell < 3 ? 1.0 : std::clamp(0.44 * cell + 0.5 - std::hypot(k % cell + 0.5 - 0.5 * cell, k / cell + 0.5 - 0.5 * cell), 0.0, 1.0);
            for (int y = 0; y < s.h; ++y)
                for (int x = 0; x < s.w; ++x) {
                    const uint32_t c = blend(kLedPaper, lamp, std::max(0.09, s.dots[static_cast<size_t>(y * s.w + x)] / 255.0));
                    for (int k = 0; k < cell * cell; ++k) pixels_[static_cast<size_t>((y * cell + k / cell) * w + x * cell + k % cell)] = 0xFF000000u | blend(kLedPaper, c, cover[k]);
                }
        }
        for (int y = 0; y < s.h && !leds; ++y)
            for (int x = 0; x < s.w; ++x) {
                if (letters && (x % 6 == 5 || y % 9 == 8)) continue;  // (between two letters there is nothing)
                const uint32_t v = s.dots[static_cast<size_t>(y * s.w + x)], c = s.colour ? 0xFF000000u | v : inks[y < strip ? 0 : 1][v & 255];
                for (int j = 0; j < wide; ++j) std::fill_n(pixels_.begin() + static_cast<std::ptrdiff_t>((y * cell + j) * w + x * cell), wide, c);
            }
        const D2D1_SIZE_U size = D2D1::SizeU(static_cast<UINT32>(w), static_cast<UINT32>(h));
        if (q.bitmap) {
            const D2D1_SIZE_U has = q.bitmap->GetPixelSize();
            if (has.width != size.width || has.height != size.height) safeRelease(q.bitmap);
        }
        if (q.bitmap) {
            q.bitmap->CopyFromMemory(nullptr, pixels_.data(), static_cast<UINT32>(w) * 4);
        } else {
            const D2D1_BITMAP_PROPERTIES bp = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            if (FAILED(static_cast<ID2D1RenderTarget*>(a_.dc_)->CreateBitmap(size, pixels_.data(), static_cast<UINT32>(w) * 4, bp, &q.bitmap))) return void(q.bitmap = nullptr);
        }
        q.cell = cell, q.picture = s.changed, q.look = look, q.version = ++screenCount_;
    }
    const Point middle = pen.at(0.0f, 0.0f);
    a_.dc_->SetTransform(D2D1::Matrix3x2F::Rotation(90.0f * static_cast<float>(p.turn & 3)) * D2D1::Matrix3x2F::Translation(middle.x, middle.y) * *D2D1::Matrix3x2F::ReinterpretBaseType(&was));
    a_.image(q.bitmap, {x0 * kStep, y0 * kStep, x1 * kStep, y1 * kStep}, q.version, alpha);
    a_.dc_->SetTransform(was);
}

// The leads of a small board, the board, and its pins with their names.
void Lab::drawCard(const Pen& pen, const ckt::Part& p, int live, float alpha, bool tiny, uint32_t mask) {
    using ckt::Is;
    const ckt::Kind&     k     = p.kind();
    const ckt::Device*   d     = live >= 0 ? live_.device(live) : nullptr;
    const ckt::Listener* chip  = dynamic_cast<const ckt::Listener*>(d);
    const bool           hand  = ckt::isControl(p.is), on = chip ? chip->ready() : hand && d;
    auto                 paint = [&](uint32_t rgb, float strength = 1.0f) { return hex(rgb, strength * alpha); };
    const uint32_t       print = p.is == ckt::Is::Pendulum && theme::light ? 0x1F2328 : 0xFFFFFF;  // (its board is pale there)
    const Colour         white = paint(print, 0.92f), dim = paint(print, 0.5f), gold = paint(0xD0A85C);
    const uint32_t       bright = 0xFFC14D;
    const bool           wide   = p.is == ckt::Is::Lcd16;  // (sixteen pins side by side, with names of their own)
    const int            ground = k.pin(wide ? "VSS" : "GND");
    auto                 loose  = [&](size_t i) { return live < 0 || live_.nets().loose[static_cast<size_t>(live)][i]; };
    auto                 volts  = [&](size_t i) { return live < 0 ? 0.0 : live_.volts(live, static_cast<int>(i)) - (ground < 0 ? 0.0 : live_.volts(live, ground)); };
    // From here on a pin is high: half of what the board gets. (What hands work may have no supply; and not each of its pins knows only two levels.)
    double half = hand ? 1.5 : 0.5 * volts(wide ? 1 : 0);
    for (const char* plus : {"+", "VDD"})
        if (const int i = hand ? k.pin(plus) : -1; i >= 0 && !loose(static_cast<size_t>(i))) half = std::max(1.0, 0.5 * volts(static_cast<size_t>(i)));
    auto tellsLevel = [&](const std::string& name) {
        switch (p.is) {
            case Is::Joystick: return name == "SW";
            case Is::Uln2003: return name[0] == 'I';
            case Is::A4988: return name[0] != '1' && name[0] != '2';
            case Is::Lcd16: return name != "V0" && name != "A";
            default: return name != "VIN+" && name != "VIN-";
        }
    };
    for (size_t i = 0; i < k.pins.size(); ++i) {
        const float x = static_cast<float>(k.pins[i].x), y = static_cast<float>(k.pins[i].y);
        const bool  open = live >= 0 && loose(i);
        pen.line(x, y, std::clamp(x, k.x0, k.x1), std::clamp(y, k.y0, k.y1), open ? hex(theme::kFaint, 0.55f * alpha) : live < 0 && tiny ? hex(theme::kText, 0.6f * alpha) : pen.pin(static_cast<int>(i)),
                 open ? 1.3f : kLead);
    }
    pen.box(k.x0, k.y0, k.x1, k.y1, 5.0f, paint(mask), paint(theme::light ? 0x2A3138 : 0x5C6773, 0.9f), 1.2f);
    for (size_t i = 0; i < k.pins.size(); ++i) {
        const std::string name = k.pins[i].name;
        const float       px = static_cast<float>(k.pins[i].x), py = static_cast<float>(k.pins[i].y);
        const float       x = std::clamp(px, k.x0 + 0.5f, k.x1 - 0.5f), y = std::clamp(py, k.y0 + 0.5f, k.y1 - 0.5f);
        if (tiny) {
            pen.disc(x, y, 0.27f, gold);
            continue;
        }
        const bool out = (p.is == Is::Expander && i >= 5) || (p.is == Is::Servos16 && i >= 6);
        if (name == "GND" || name == "VSS" || name == "K") {
            pen.disc(x, y, 0.27f, paint(0x0A0C0F)), pen.ring(x, y, 0.27f, gold, kFine);
        } else if (name == "VCC" || name == "V+" || name == "+" || name == "+5V" || name == "VDD" || name == "VMOT") {
            const bool there = volts(i) > 1.5;
            pen.disc(x, y, 0.27f, paint(volts(i) > 4.0 ? 0xF0705E : 0xF2A65A, there ? 1.0f : 0.3f)), pen.ring(x, y, 0.27f, gold, kFine);
        } else if (out) {
            const double share = p.is == Is::Servos16 ? (d ? d->share(static_cast<int>(i)) : 0.0) : on && volts(i) > 1.4 ? 1.0 : 0.0;
            pen.disc(x, y, 0.27f, paint(0x0A0C0F));
            if (share > 0.0) pen.disc(x, y, 0.27f, paint(bright, static_cast<float>(0.35 + 0.65 * share)));
            pen.ring(x, y, 0.27f, on ? paint(bright, 0.85f) : gold, kFine);
        } else {
            pen.disc(x, y, 0.27f, paint(0x0A0C0F)), pen.ring(x, y, 0.27f, gold, kFine);
            if (on && !loose(i) && tellsLevel(name) && volts(i) > half) pen.disc(x, y, 0.12f, paint(0x9AD1FF));
        }
        const std::wstring word = pinWord(name);
        const Colour       tone = loose(i) && live >= 0 ? dim : white;
        if (wide) pen.label(word, x, y + 0.5f, 1, kFontPin, tone, true);
        else if (p.is == Is::Tft) pen.label(word, x, y + 0.72f, 0, kFontPin, tone);
        else if (py > k.y1) pen.label(word, x, y - 0.72f, 0, kFontPin, tone);
        else if (py < k.y0) name == "GND" ? pen.label(word, x - 0.42f, y, -1, kFontPin, tone) : pen.label(word, x + 0.42f, y, 1, kFontPin, tone);  // (they stand close)
        else pen.label(word, px < k.x0 ? x + 0.45f : x - 0.45f, y, px < k.x0 ? 1 : -1, kFontPin, tone);
    }
}

void Lab::drawModule(const Pen& pen, const ckt::Part& p, int live, float alpha, bool tiny) {
    using ckt::Is;
    const ckt::Kind&     k     = p.kind();
    CardLook             look  = lookOf(p.is);
    if (p.is == Is::SdCard && p.get("board") > 0.5) look.mask = p.get("board") < 1.5 ? 0x23282E : 0x7A1F2B;
    const ckt::Device*   d     = live >= 0 ? live_.device(live) : nullptr;
    const ckt::Listener* chip  = dynamic_cast<const ckt::Listener*>(d);
    const bool           on    = chip && chip->ready();
    auto                 paint = [&](uint32_t rgb, float strength = 1.0f) { return hex(rgb, strength * alpha); };
    const uint32_t       print = p.is == ckt::Is::Pendulum && theme::light ? 0x1F2328 : 0xFFFFFF;  // (its board is pale there)
    const Colour         white = paint(print, 0.92f), soft = paint(print, 0.62f), gold = paint(0xD0A85C);
    const uint32_t       bright = 0xFFC14D;
    auto                 loose  = [&](size_t i) { return live < 0 || live_.nets().loose[static_cast<size_t>(live)][i]; };
    auto                 right  = [&](const std::wstring& s, float y, const Colour& c, FontId f = kFontPin) { pen.label(s, k.x1 - 0.28f, y, -1, f, c); };
    drawCard(pen, p, live, alpha, tiny, look.mask);
    auto ic = [&](float x0, float y0, float x1, float y1, int legs) {  // a chip that lies on it, its legs at the left and at the right
        const float gap = (y1 - y0) / static_cast<float>(legs);
        for (int i = 0; i < legs && !tiny; ++i)
            for (int side = 0; side < 2; ++side) {
                const float y = y0 + gap * (static_cast<float>(i) + 0.5f), x = side ? x1 : x0;
                pen.line(x, y, x + (side ? 0.22f : -0.22f), y, paint(0xAEB6BF, 0.85f), 1.2f);
            }
        pen.box(x0, y0, x1, y1, 1.5f, paint(0x14171B), paint(0x000000, 0.5f), 1.0f);
        if (!tiny) pen.disc(x0 + 0.3f, y0 + 0.3f, 0.1f, paint(0xFFFFFF, 0.35f));
    };
    // Its light: green while it has power, and blue at the moment when a computer talks to it.
    if (!tiny) {
        bool heard = false;
        if (d) {
            Chatter& c = chatter_[p.id];
            if (d->answered() != c.told) c.until = d->answered() > 0.0 ? now_ + 0.09 : 0.0, c.told = d->answered();
            heard = on && now_ < c.until;
        }
        if (on) pen.light(look.lx, look.ly, 0.42f, heard ? 0x6FD3FF : 0x5BE37D, heard ? 1.0 : 0.45);
        pen.disc(look.lx, look.ly, 0.17f, heard ? paint(0xBDEBFF) : on ? paint(0x5BE37D) : paint(0x0A0C0F, 0.7f));
    }
    // Its name, its address, and what it says.
    std::wstring address, first, second;
    if (d && !tiny) {
        const int a = ckt::addressOf(d);
        if (a >= 0) address = fromUtf8(ckt::addressText(a));
        const std::wstring all = fromUtf8(d->words());
        first                  = all.substr(0, all.find(L'\n'));
        if (all.find(L'\n') != std::wstring::npos) second = all.substr(all.find(L'\n') + 1);
    }
    const bool   dead  = live >= 0 && !on;  // (a part that has no power says so)
    const Colour amber = paint(0xFFC14D, 0.95f);
    switch (p.is) {
        case Is::Oled: {
            const bool  low = p.get("size") > 0.5;
            const float h   = low ? 1.55f : 3.1f, middle = low ? -1.2f : -0.35f, top = middle - h, end = middle + h;
            pen.box(-6.65f, top - 0.32f, 6.65f, end + 0.32f, 2.0f, paint(kOledPaper), paint(0x2B333D), 1.0f);
            if (const ckt::Screen* s = d ? d->screen() : nullptr; s && !tiny) {
                drawScreen(pen, p, *s, -6.2f, top, 6.2f, end, alpha);
            } else if (tiny) {  // something as it might show it
                const uint32_t ink = kOledInks[p.get("colour") > 0.5 ? 1 : 0];
                pen.line(-5.2f, top + 1.0f, -0.6f, top + 1.0f, paint(ink), 5.0f);
                if (!low) pen.way({{-5.4f, 2.0f}, {-3.6f, 0.9f}, {-2.0f, 1.5f}, {0.2f, -0.4f}, {2.0f, 0.6f}, {5.2f, -1.4f}}, paint(ink, 0.95f), 3.2f);
            }
            if (tiny) break;
            if (dead) pen.label(L"no power", 0.0f, middle, 0, kFontPin, amber);
            pen.label(look.chip, -6.55f, 4.08f, 1, kFontPin, soft), pen.label(address, 6.55f, 4.08f, -1, kFontPin, white);
            break;
        }
        case Is::TextLcd:
        case Is::Lcd16: {
            // The bare one's glass is in the middle, below its pins; the other's pins are at the left.
            const bool         bare  = p.is == Is::Lcd16;
            const float        x     = bare ? 0.0f : 1.1f, y = bare ? 0.6f : 0.0f;
            const ckt::Screen* s     = d ? d->screen() : nullptr;
            const Glass        glass = glassOf(p.get("colour") > 0.5, litOf(!d ? (tiny ? 1.0 : 0.0) : bare ? live_.seenLight(live) : s->back));
            pen.box(x - 9.55f, y - (bare ? 3.55f : 3.75f), x + 9.55f, y + (bare ? 3.2f : 3.75f), 3.0f, paint(0x15181C), paint(0x000000, 0.6f), 1.2f);
            pen.box(x - 9.05f, y - (bare ? 3.0f : 3.1f), x + 9.05f, y + (bare ? 2.75f : 3.1f), 1.5f, paint(glass.window), paint(0x000000, 0.7f), 1.0f);
            if (s && !tiny) {
                const float w = static_cast<float>(s->w), h = static_cast<float>(s->h), dx = std::min(17.1f / w, 5.0f / h), dy = std::min(1.14f * dx, 5.4f / h);
                drawScreen(pen, p, *s, x - 0.5f * w * dx, y - 0.5f * h * dy, x + 0.5f * w * dx, y + 0.5f * h * dy, alpha);
            } else if (tiny) {
                const float left = x - 8.1f;
                for (int i = 0; i < 13; ++i)
                    if (i != 5) pen.box(left + 1.25f * static_cast<float>(i), y - 1.9f, left + 0.9f + 1.25f * static_cast<float>(i), y - 0.4f, 0.5f, paint(glass.dot, 0.9f), paint(glass.dot, 0.0f), 0.1f);
                for (int i = 0; i < 9; ++i) pen.box(left + 1.25f * static_cast<float>(i), y + 0.5f, left + 0.9f + 1.25f * static_cast<float>(i), y + 2.0f, 0.5f, paint(glass.dot, 0.9f), paint(glass.dot, 0.0f), 0.1f);
            }
            if (tiny) break;
            if (dead) pen.label(L"no power", x, y, 0, kFontPin, amber);
            pen.label(bare ? L"HD44780" : L"HD44780 + PCF8574", x - 9.4f, bare ? 4.25f : 4.17f, 1, kFontPin, soft);
            if (!bare) pen.label(address, 10.5f, 4.17f, -1, kFontPin, white);
            break;
        }
        case Is::Climate:
            pen.box(-0.4f, -3.35f, 1.4f, -1.75f, 1.5f, paint(0xC9CFD6), paint(0x7E8791), 1.0f), pen.disc(0.05f, -2.95f, 0.15f, paint(0x14171B));
            if (tiny) {  // a thermometer
                pen.line(1.5f, 0.0f, 1.5f, 2.2f, white, 4.5f), pen.disc(1.5f, 2.6f, 0.75f, white);
                break;
            }
            if (dead) right(L"no power", 0.4f, amber);
            else
                right(labValue(p.get("celsius"), ckt::kCelsius, 3, true), -0.75f, white), right(wfmt(L"%.0f %%", p.get("percent")), 0.35f, white), right(wfmt(L"%.0f hPa", p.get("hpa")), 1.45f, white);
            right(address, 2.55f, soft), right(look.chip, 3.4f, soft);
            break;
        case Is::Motion: {
            // Where up is for the sensor: as the instrument of an aeroplane shows it.
            const Point c = pen.at(1.45f, tiny ? 0.0f : -2.55f);
            const float r = (tiny ? 2.6f : 1.95f) * kStep, roll = static_cast<float>(p.get("roll") * kPi / 180.0), low = std::clamp(static_cast<float>(p.get("pitch")) / 60.0f, -0.98f, 0.98f);
            a_.disc(c, r, paint(0x4C9BE8));
            const float half = std::acos(low);  // the ground takes the rim from -half to half about straight down
            std::vector<Point>& pts = scratch_;
            pts.clear();
            for (int i = 0; i <= 28; ++i) {
                const float t = 0.5f * static_cast<float>(kPi) + roll - half + 2.0f * half * static_cast<float>(i) / 28.0f;
                pts.push_back({c.x + r * std::cos(t), c.y + r * std::sin(t)});
            }
            a_.polygon(pts.data(), static_cast<UINT32>(pts.size()), paint(0x8A5A2B), paint(0xFFFFFF, 0.9f), 1.1f);
            a_.circle(c, r, paint(0x14171B), 1.6f);
            for (float side : {-1.0f, 1.0f}) a_.line({c.x + side * 0.25f * r, c.y}, {c.x + side * 0.72f * r, c.y}, paint(0xFFE14D), 2.0f, a_.roundStroke_);
            a_.disc(c, 1.7f, paint(0xFFE14D));
            if (tiny) break;
            if (dead) right(L"no power", 0.9f, amber);
            else right(L"roll " + labValue(p.get("roll"), ckt::kDegree, 3, true), 0.35f, white), right(L"pitch " + labValue(p.get("pitch"), ckt::kDegree, 3, true), 1.45f, white);
            if (!dead && !first.empty()) right(first, 2.7f, amber);
            right(address, 4.55f, soft), right(look.chip, 5.4f, soft);
            break;
        }
        case Is::Lux: {
            const double lux = p.get("lux"), t = std::clamp((std::log10(std::max(lux, 0.1)) + 1.0) / 6.0, 0.0, 1.0);
            const float  x = 1.05f, y = tiny ? 0.0f : -2.3f, r = tiny ? 1.05f : 0.72f;
            const Colour sun = paint(blend(0x5B6B7C, 0xFFD84A, 0.1 + 1.1 * t));
            pen.light(x, y, 0.8f, 0xFFD84A, 1.2 * t);
            pen.disc(x, y, r, sun);
            for (int i = 0; i < 8; ++i) {
                const float a = static_cast<float>(i) * static_cast<float>(kPi) / 4.0f, from = r + 0.28f, to = r + 0.45f + 0.45f * static_cast<float>(t);
                pen.line(x + from * std::cos(a), y + from * std::sin(a), x + to * std::cos(a), y + to * std::sin(a), sun, 1.8f);
            }
            if (tiny) break;
            if (dead) right(L"no power", 1.0f, amber);
            else right(labValue(lux, "lx", 3, true), 0.6f, white);
            right(address, 3.4f, soft), right(look.chip, 4.3f, soft);
            break;
        }
        case Is::Clock: {
            const float x = tiny ? 0.6f : 1.35f, y = tiny ? 0.0f : -2.55f, r = tiny ? 2.6f : 2.0f;
            pen.disc(x, y, r, paint(0xC9CFD6)), pen.ring(x, y, r, paint(0x7E8791), 1.4f), pen.ring(x, y, 0.78f * r, paint(0x9AA3AD), 1.0f);
            if (tiny) {
                pen.way({{x, y - 1.6f}, {x, y}, {x + 1.1f, y + 0.6f}}, paint(0x23272E), 2.6f);
                break;
            }
            pen.label(L"+", x, y - 0.75f, 0, kFontPin, paint(0x3A424C)), pen.label(L"CR2032", x, y + 0.2f, 0, kFontPin, paint(0x3A424C));
            if (dead) right(L"no power", 1.15f, amber);
            else right(first, 1.0f, white, kFontSmall);
            right(second, 2.1f, soft), right(address, 4.55f, soft), right(look.chip, 5.4f, soft);
            break;
        }
        case Is::Volts16:
            ic(-0.55f, -2.2f, 1.35f, 1.0f, 5);
            if (tiny) break;
            if (dead) pen.label(L"no power", 0.4f, -4.4f, 0, kFontPin, amber);
            else pen.label(first, 0.4f, -4.9f, 0, kFontSmall, white), pen.label(second, 0.4f, -3.85f, 0, kFontPin, soft);
            pen.label(look.chip, 0.4f, 1.75f, 0, kFontPin, soft), right(address, 5.4f, soft);
            break;
        case Is::Power: {
            for (float y : {-1.0f, 1.0f}) pen.line(3.5f, 1.75f * y, 3.5f, y, gold, 3.0f);
            pen.box(3.05f, -1.0f, 3.95f, 1.0f, 1.0f, paint(0x14171B), paint(0xC9CFD6), 1.2f);  // the shunt
            if (tiny) {
                ic(-1.2f, -1.5f, 1.4f, 1.5f, 4);
                break;
            }
            if (dead) right(L"no power", -2.95f, amber);
            else pen.label(first + (second.empty() ? L"" : L"  ") + second, 2.95f, -3.25f, -1, kFontPin, white);
            pen.label(labValue(p.get("shunt"), ckt::kOhm, 3, true), 2.75f, 0.0f, -1, kFontPin, soft);
            right(std::wstring(look.chip) + (address.empty() ? L"" : L"  ") + address, 3.35f, soft);
            break;
        }
        case Is::Dac12: {
            const float full = tiny ? 0.55f : static_cast<float>(std::clamp((d ? d->seen(ckt::kLevel) : 0.0) / 4095.0, 0.0, 1.0));
            const float x0 = tiny ? -0.6f : -0.3f, x1 = 2.6f, y0 = tiny ? 1.6f : 1.5f, y1 = tiny ? 2.6f : 2.05f;
            pen.box(x0, y0, x1, y1, 1.0f, paint(0x0A0C0F), paint(0xFFFFFF, 0.5f), 1.0f);
            if (full > 0.01f && (on || tiny)) a_.fillRect(pen.boxAt(x0 + 0.06f, y0 + 0.08f, x0 + 0.06f + (x1 - x0 - 0.12f) * full, y1 - 0.08f), paint(bright));
            ic(-0.35f, -2.5f, 1.0f, -0.9f, 3);
            if (tiny) break;
            if (dead) right(L"no power", 2.65f, amber);
            else right(first, 2.65f, white);
            right(std::wstring(look.chip), -3.0f + 0.0f, soft), right(address, 3.45f, soft);
            break;
        }
        case Is::Expander:
            ic(-0.5f, -3.5f, 1.0f, 1.9f, 8);
            if (tiny) break;
            pen.label(L"PCF", 0.25f, -1.15f, 0, kFontPin, paint(0xC4CBD3)), pen.label(p.get("type") > 0.5 ? L"8574A" : L"8574", 0.25f, -0.35f, 0, kFontPin, paint(0xC4CBD3));
            if (dead) pen.label(L"no power", 0.6f, 4.35f, 0, kFontPin, amber);
            else pen.label(address, 0.25f, 2.75f, 0, kFontPin, soft);
            break;
        case Is::Servos16: {
            for (int i = 0; i < 16; ++i) {  // how much of the time each output is high
                const float  y = static_cast<float>(i - 8), full = tiny ? 0.15f + 0.05f * static_cast<float>(i % 7) : static_cast<float>(d ? d->share(6 + i) : 0.0);
                pen.box(0.15f, y - 0.2f, 2.0f, y + 0.2f, 1.0f, paint(0x0A0C0F, 0.75f), paint(0xFFFFFF, 0.16f), 0.8f);
                if (full > 0.0f) a_.fillRect(pen.boxAt(0.18f, y - 0.16f, 0.18f + std::max(0.07f, 1.79f * full), y + 0.16f), paint(bright));
            }
            ic(-1.5f, -2.6f, -0.35f, 2.0f, 9);
            if (tiny) break;
            pen.label(look.chip, -3.65f, -8.2f, 1, kFontPin, soft), pen.label(address, -3.65f, -7.2f, 1, kFontPin, soft);
            if (dead) pen.label(L"no power", -3.65f, 7.2f, 1, kFontPin, amber);
            else pen.label(first, -3.65f, 7.2f, 1, kFontPin, white);
            break;
        }
        case Is::Memory:
            ic(0.1f, -2.4f, 1.9f, 0.6f, 4);
            if (tiny) break;
            if (dead) right(L"no power", 1.5f, amber);
            right(address, 2.55f, soft), right(look.chip, 3.4f, soft);
            break;
        case Is::Pendulum: {
            bool used = false;  // (nobody misses its sensors if nothing leads to them)
            for (int i = 0; i < k.pin("M1+"); ++i) used = used || !loose(static_cast<size_t>(i));
            drawPendulum(pen, p, d, on || !used, alpha);
            break;
        }
        case Is::SdCard: drawMemoryCard(pen, p, d, on, alpha); break;
        default: drawKit(pen, p, d, on, alpha); break;
    }
}

// ---- What is said over the buses of a computer ----------------------------------------------------------------------------------------------
namespace {

// How a part is spoken to that has no address, and what it does if all is well.
struct Way {
    const wchar_t *name, *never, *now;
};
Way wayOf(ckt::Is is) {
    switch (is) {
        case ckt::Is::Gps: return {L"serial", L"silent", L"speaks"};
        case ckt::Is::Damp:
        case ckt::Is::Dallas: return {L"1 wire", L"not asked yet", L"answers"};
        case ckt::Is::Adc:
        case ckt::Is::SdCard:
        case ckt::Is::Pendulum: return {L"SPI", L"not asked yet", L"answers"};
        case ckt::Is::Digits4: return {L"2 wires", L"hears nothing yet", L"hears it"};
        case ckt::Is::Strip:
        case ckt::Is::Ring:
        case ckt::Is::Square: return {L"pulses", L"hears nothing yet", L"hears it"};
        default: return {L"SPI", L"hears nothing yet", L"hears it"};
    }
}

// What can be read stands there as it is, the rest as numbers.
std::wstring readable(const std::string& bytes, char bus) {
    std::wstring t;
    if (bus == 'U' && std::all_of(bytes.begin(), bytes.end(), [](char c) { return (c >= ' ' && c <= '~') || c == '\r' || c == '\n' || c == '\t'; })) {
        for (char c : bytes) t += c == '\n' ? L'\u21B5' : c == '\r' ? L'\0' : c == '\t' ? L' ' : static_cast<wchar_t>(c);
        t.erase(std::remove(t.begin(), t.end(), L'\0'), t.end());
        return t;
    }
    for (size_t i = 0; i < bytes.size() && i < 40; ++i) t += wfmt(i ? L" %02X" : L"%02X", static_cast<unsigned>(static_cast<unsigned char>(bytes[i])));
    return t;
}

}  // namespace

void Lab::drawBuses(const ckt::Part& p, int live, float& y) {
    const ckt::Computer* c = live >= 0 ? static_cast<const ckt::Live&>(live_).computer(live) : nullptr;
    if (!c) return;
    // The parts that its wires lead to and that it can talk to, by their addresses.
    struct Mate {
        int                  address, part;
        const ckt::Listener* chip;
    };
    std::vector<Mate>  mates;
    std::map<int, int> many;
    for (int i : live_.partners(live)) mates.push_back({ckt::addressOf(live_.device(i)), i, dynamic_cast<const ckt::Listener*>(live_.device(i))}), ++many[mates.back().address];
    std::stable_sort(mates.begin(), mates.end(), [](const Mate& a, const Mate& b) { return static_cast<unsigned>(a.address) < static_cast<unsigned>(b.address); });
    // Other computers on these wires that answer to an address, and this one itself if it does. (From 0x78 on nobody is called: there
    // the chip of an Uno answers as long as its program has not given it an address.)
    struct Called {
        int                      part;
        ckt::Computer::Attending as;
        bool                     itself;
    };
    std::vector<Called> called;
    for (const ckt::Live::Neighbour& n : live_.callees(live)) called.push_back({n.part, static_cast<const ckt::Live&>(live_).computer(n.part)->attending(n.port), false});
    for (int port = 0; port < 2; ++port) called.push_back({live, c->attending(port), true});
    called.erase(std::remove_if(called.begin(), called.end(), [](const Called& x) { return x.as.address < 0 || x.as.address >= 0x78; }), called.end());
    for (const Called& x : called) ++many[x.as.address];
    section(L"WHO IS THERE", y);
    for (const Mate& m : mates) {
        const ckt::Part&     q    = live_.sheet().parts[static_cast<size_t>(m.part)];
        const ckt::Device*   d    = live_.device(m.part);
        const Way            way  = m.address >= 0 ? Way{nullptr, L"not asked yet", L"answers"} : wayOf(q.is);
        const Id             id{wPart, q.id, 1};
        const double         since = live_.time() - d->answered();
        std::wstring         says  = way.never;
        uint32_t             tone  = theme::kMuted;
        if (d->burnt) says = L"destroyed", tone = theme::kBad;
        else if (!m.chip->ready()) says = L"no power", tone = theme::kWarn;
        else if (m.address >= 0 && many[m.address] > 1) says = L"the address is taken twice", tone = theme::kBad;
        else if (d->answered() > 0.0) says = way.now, tone = theme::kGood;
        hot(boxOf(sideX_ - 6.0f, y, sideW_ + 12.0f, 21.0f), id, [this, part = q.id] { picked_ = {part}, showPart(part); }).tip = fromUtf8(q.kind().name) + (since < 1e6 && d->answered() > 0.0 ? L": the last time was " + labValue(std::max(0.0, since), "s", 2) + L" ago." : L".");
        if (over(id)) round(boxOf(sideX_ - 6.0f, y, sideW_ + 12.0f, 21.0f), 4.0f, hex(theme::kInk, 0.05f));
        const float at = sideX_ + 50.0f, end = widthOf(says, kFontSmall);
        if (way.name) write(way.name, boxOf(sideX_, y, 60.0f, 21.0f), kFontSmall, hex(theme::kMuted));
        else write(fromUtf8(ckt::addressText(m.address)), boxOf(sideX_, y, 60.0f, 21.0f), kFontKey, hex(theme::kText));
        write(cut(fromUtf8(q.name + "  " + q.kind().name), sideW_ - 50.0f - end - 10.0f, kFontBody), boxOf(at, y, sideW_, 21.0f), kFontBody, hex(theme::kText));
        write(says, boxOf(sideX_, y, sideW_, 21.0f), kFontSmallRight, hex(tone));
        y += 21.0f;
    }
    for (const Called& x : called) {
        const ckt::Part& q = live_.sheet().parts[static_cast<size_t>(x.part)];
        const Id         id{wPart, q.id, 10 + static_cast<int>(&x - called.data())};
        std::wstring     says = x.itself ? L"not called yet" : L"not asked yet";
        uint32_t         tone = theme::kMuted;
        if (many[x.as.address] > 1) says = L"the address is taken twice", tone = theme::kBad;
        else if (!x.as.listens) says = L"does not listen", tone = theme::kWarn;
        else if (x.as.rests) says = L"sleeps", tone = theme::kWarn;
        else if (x.as.since >= 0.0) says = x.itself ? L"is called" : L"answers", tone = theme::kGood;
        hot(boxOf(sideX_ - 6.0f, y, sideW_ + 12.0f, 21.0f), id, [this, part = q.id] { picked_ = {part}, showPart(part); }).tip =
            (x.itself ? std::wstring(L"Its program answers to this address itself") : fromUtf8(q.kind().name) + L": its program answers to this address") +
            (x.as.since >= 0.0 ? L": the last time was " + labValue(std::max(0.0, live_.time() - x.as.since), "s", 2) + L" ago." : L".");
        if (over(id)) round(boxOf(sideX_ - 6.0f, y, sideW_ + 12.0f, 21.0f), 4.0f, hex(theme::kInk, 0.05f));
        write(fromUtf8(ckt::addressText(x.as.address)), boxOf(sideX_, y, 60.0f, 21.0f), kFontKey, hex(theme::kText));
        write(cut(x.itself ? std::wstring(L"this computer") : fromUtf8(q.name + "  " + q.kind().name), sideW_ - 50.0f - widthOf(says, kFontSmall) - 10.0f, kFontBody), boxOf(sideX_ + 50.0f, y, sideW_, 21.0f), kFontBody, hex(theme::kText));
        write(says, boxOf(sideX_, y, sideW_, 21.0f), kFontSmallRight, hex(tone));
        y += 21.0f;
    }
    if (mates.empty() && called.empty())
        y = paragraph(L"No display and no sensor hangs on its pins. The shelf has them in the groups Displays and Modules. Those with SCL and SDA can all share the same two pins.", sideX_, y, sideW_, kFontSmall, hex(theme::kFaint));
    y += 10.0f;

    // What was said lately. (While it goes on the list holds still for a moment each time, so that it can be read.)
    const std::deque<ckt::Spoken>& all = c->spoken();
    if (tick_ || saidFor_ != p.id || paused_) {
        saidFor_ = p.id;
        said_.assign(all.rbegin(), all.rbegin() + static_cast<std::ptrdiff_t>(std::min<size_t>(all.size(), 60)));
        const double span = all.size() > 1 ? std::max(live_.time(), all.back().at) - all.front().at : 0.0;
        saidRate_         = span > 0.0 ? static_cast<double>(all.size() - 1) / span : 0.0;
    }
    section(L"LAST SAID", y);
    if (said_.empty()) {
        y = paragraph(L"Nothing has been said over a bus yet. What the program sends and what it gets will stand here, byte by byte.", sideX_, y, sideW_, kFontSmall, hex(theme::kFaint));
        return;
    }
    if (saidRate_ > 0.0) write(steady({wReading, p.id, 40}, [&] { return wfmt(saidRate_ < 9.95 ? L"%.1f a second" : L"%.0f a second", saidRate_); }), {sideX_, y - 26.0f, sideX_ + sideW_, y - 8.0f}, kFontSmallRight, hex(theme::kFaint));
    // With whom, row by row. Their column is as wide as the longest of the names needs: "0x08 NANO1" more than "0x3C U1".
    struct Row { const ckt::Part* part; std::wstring who; };
    std::vector<Row>                                   rows;
    std::vector<std::pair<std::wstring, std::wstring>> names;  // a name, and as much of it as there is room for
    const float                                        nameRoom = 112.0f;
    float                                              widest = 58.0f;
    for (const ckt::Spoken& s : said_) {
        const Mate* with = nullptr;
        for (const Mate& m : mates)
            if (!with && (s.bus == 'I' ? m.address == s.address : m.chip == s.who)) with = &m;
        const ckt::Part* part = with ? &live_.sheet().parts[static_cast<size_t>(with->part)] : nullptr;
        std::wstring     who  = part ? fromUtf8(part->name) : L"";
        for (const Called& x : called)  // (another computer)
            if (s.bus == 'I' && !s.called && who.empty() && !x.itself && x.as.address == s.address) who = fromUtf8(live_.sheet().parts[static_cast<size_t>(x.part)].name);
        if (s.bus == 'I' && s.called) who = L"as " + fromUtf8(ckt::addressText(s.address));  // (somebody has called this one)
        else if (s.bus == 'I') who = fromUtf8(ckt::addressText(s.address)) + (who.empty() ? L"" : L" ") + who;
        else if (who.empty())  // (another computer, or nobody: which pin it was)
            for (const ckt::HeaderPin& q : ckt::boardOf(p.is).pins)
                if (q.gpio == s.pin && who.empty()) who = fromUtf8(q.name);
        auto known = std::find_if(names.begin(), names.end(), [&](const auto& n) { return n.first == who; });
        if (known == names.end()) {  // (measured once, not in every row)
            const float needs = widthOf(who, kFontSmall);
            widest            = std::max(widest, std::min(needs, nameRoom));
            names.emplace_back(who, needs > nameRoom ? cut(who, nameRoom, kFontSmall) : who);
            known = names.end() - 1;
        }
        rows.push_back({part, known->second});
    }
    const float arrowAt = sideX_ + 59.0f + widest, bytesAt = arrowAt + 15.0f;
    size_t      row     = 0;
    for (const ckt::Spoken& s : said_) {
        const ckt::Part*    part = rows[row].part;
        const std::wstring& who  = rows[row++].who;
        write(wfmt(L"%.4f", s.at), boxOf(sideX_ - 8.0f, y, 54.0f, 17.0f), kFontSmallRight, hex(theme::kFaint));
        write(who, boxOf(sideX_ + 54.0f, y, widest + 6.0f, 17.0f), kFontSmall, hex(theme::kMuted));
        const bool came = s.read != s.called;  // (who is called and read from sends)
        write(came ? L"\u2190" : L"\u2192", boxOf(arrowAt, y, 14.0f, 17.0f), kFontSmall, hex(came ? theme::kGood : theme::kAccent));
        const wchar_t*     end  = !s.end ? L"" : s.bus == 'O' || (s.bus == 'I' && s.end == 1) ? L"nobody answers" : s.bus != 'I' ? s.read ? L"broken" : L"nothing is connected" : s.end == 2 ? L"refused" : L"SCL is held down";
        const std::wstring size = s.size > 8 && s.end == 0 ? wfmt(L"%d bytes", static_cast<int>(s.size)) : L"";
        const float        room = sideX_ + sideW_ - bytesAt - (size.empty() ? 0.0f : widthOf(size, kFontSmall) + 8.0f) - (*end ? widthOf(end, kFontSmall) + 8.0f : 0.0f);
        if (s.bus == 'L') {  // the colours themselves: green, red, blue, and white with some
            const size_t each = part && part->get("type") > 0.5 ? 4 : 3;
            float        x    = bytesAt;
            for (size_t i = 0; i + each <= s.bytes.size() && x + 9.0f < bytesAt + room; i += each, x += 11.0f) {
                const auto     at   = [&](size_t k) { return static_cast<double>(static_cast<unsigned char>(s.bytes[i + k])); };
                const double   more = each > 3 ? at(3) : 0.0, most = std::max({at(0) + more, at(1) + more, at(2) + more, 1.0}), how = std::pow(std::min(1.0, most / 255.0), 0.45) / most;
                const uint32_t tint = static_cast<uint32_t>(std::lround(255.0 * how * (at(1) + more))) << 16 | static_cast<uint32_t>(std::lround(255.0 * how * (at(0) + more))) << 8 | static_cast<uint32_t>(std::lround(255.0 * how * (at(2) + more)));
                round(boxOf(x, y + 4.0f, 9.0f, 9.0f), 2.0f, hex(theme::kFaint, 0.6f)), round(boxOf(x + 0.75f, y + 4.75f, 7.5f, 7.5f), 1.5f, hex(tint));
            }
        } else if (s.end != 1 || s.bus != 'I') {
            write(cut(readable(s.bytes, s.bus), room, kFontSmall), boxOf(bytesAt, y, sideW_, 17.0f), kFontSmall, hex(theme::kText));
        }
        if (*end) write(end, boxOf(sideX_, y, sideW_, 17.0f), kFontSmallRight, hex(theme::kBad));
        else if (!size.empty()) write(size, boxOf(sideX_, y, sideW_, 17.0f), kFontSmallRight, hex(theme::kFaint));
        y += 17.0f;
    }
}

}  // namespace dpapp
