// =============================================================================
//  circuit/modules.cpp  -  displays, sensors and the like on small boards
// =============================================================================
//  Each of them is described twice. At its pins it is a part like any other: it
//  draws a current, pulls lines up, pulls SDA down through a transistor. Inside it
//  is the chip's logic after its data sheet, register by register: a program that
//  sets the wrong bit gets here what it would get on a table.
//
//  What a chip remembers is its State. It goes on when the circuit is changed.
// =============================================================================
#include "modules.hpp"

#include "font.hpp"
#include "kit.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

namespace ckt {

double BoschTrim::fine(int raw) const {
    const double a = (raw / 16384.0 - t1 / 1024.0) * t2, b = raw / 131072.0 - t1 / 8192.0;
    return a + b * b * t3;
}
double BoschTrim::pressure(int raw, double fineT) const {
    double a = fineT / 2.0 - 64000.0, b = a * a * p6 / 32768.0;
    b += a * p5 * 2.0;
    b = b / 4.0 + p4 * 65536.0;
    a = (p3 * a * a / 524288.0 + p2 * a) / 524288.0;
    a = (1.0 + a / 32768.0) * p1;
    if (a == 0.0) return 0.0;
    double p = (1048576.0 - raw - b / 4096.0) * 6250.0 / a;
    return p + (p9 * p * p / 2147483648.0 + p * p8 / 32768.0 + p7) / 16.0;
}
double BoschTrim::percent(int raw, double fineT) const {
    double h = fineT - 76800.0;
    h = (raw - (h4 * 64.0 + h5 / 16384.0 * h)) * (h2 / 65536.0 * (1.0 + h6 / 67108864.0 * h * (1.0 + h3 / 67108864.0 * h)));
    return std::clamp(h * (1.0 - h1 * h / 524288.0), 0.0, 100.0);
}

long long daysOf(int y, int m, int d) {
    y -= m <= 2;
    const int       era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const long long doe = yoe * 365ll + yoe / 4 - yoe / 100 + doy;
    return era * 146097ll + doe - 719468;
}
void dateOf(long long z, int& y, int& m, int& d) {
    z += 719468;
    const long long era = (z >= 0 ? z : z - 146096) / 146097;
    const int       doe = static_cast<int>(z - era * 146097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9;
    y = static_cast<int>(yoe + era * 400) + (m <= 2);
}

namespace {

// ---- What all modules on an I²C bus have in common ----------------------------------------------------------------------------
constexpr double kHolds = 3e-7;  // s from SCL's fall to the answer: so long a chip has to hold what was on SDA (UM10204, table 10)

class Gear : public Powered {
public:
    Gear(const Part& p, double least, double most) : Powered(p, least, most), Scl(p.kind().pin("SCL")), Sda(p.kind().pin("SDA")) {}
    void set(const Part& p) override {
        const double more = p.kind().field("address") < 0 ? 0.0 : p.get("address");
        pull_ = p.get("pull"), address_ = first(p) + static_cast<int>(more);
    }
    void plan(Plan& p) override {
        planSupply(p);
        clockUp_ = p.pair(Scl, Vcc), clockDown_ = p.pair(Scl, Gnd), dataUp_ = p.pair(Sda, Vcc), dataDown_ = p.pair(Sda, Gnd);
    }
    void load(Load& c) override {
        loadSupply(c);
        if (pull_ > 0.0) c.ohmic(clockUp_, Scl, Vcc, 1.0 / pull_), c.ohmic(dataUp_, Sda, Vcc, 1.0 / pull_);
        // Its inputs, and the wires that lead to them.
        c.ohmic(clockDown_, Scl, Gnd, 1e-8), c.charge(Scl, Gnd, 1.5e-11 * c.v(Scl, Gnd)), c.capacity(clockDown_, 1.5e-11);
        c.ohmic(dataDown_, Sda, Gnd, 1e-8), c.charge(Sda, Gnd, 1.5e-11 * c.v(Sda, Gnd)), c.capacity(dataDown_, 1.5e-11);
        if (holds_) pulls_.pull(c, dataDown_, Sda, Gnd, 60.0, 0.025);
        more(c);
    }
    double nextBreak(double) const override { return awake_ ? std::min(due(), turns_) : kNever; }
    double slack() const override { return 2e-9; }
    double crossing(const View& v) override {
        if (!awake_) return kNever;
        const double vdd = std::max(1.0, v.v(Vcc, Gnd));
        return std::min({v.passes(Scl, Gnd, (port_.clock() ? 0.4 : 0.6) * vdd, !port_.clock()), v.passes(Sda, Gnd, (port_.data() ? 0.4 : 0.6) * vdd, !port_.data()), notices(v)});
    }
    bool accept(const View& v, const double* amps) override {
        bool jump = fed(v, amps);
        if (jump) silent();
        if (port_.pulls() || std::exchange(talked_, false)) spoke_ = v.t1;
        if (awake_) {
            const double all = std::max(1.0, volts_);
            const bool   clock = v.v(Scl, Gnd) > (port_.clock() ? 0.4 : 0.6) * all, data = v.v(Sda, Gnd) > (port_.data() ? 0.4 : 0.6) * all;
            if (clock != port_.clock() || data != port_.data()) {
                // (Should both have changed at once: SDA must not seem to move while SCL is high.)
                if (clock != port_.clock() && data != port_.data()) port_.sees(false, clock ? data : port_.data(), v.t1, *this, hub_);
                port_.sees(clock, data, v.t1, *this, hub_);
                // What it says appears a moment after SCL has gone down: everybody shall have noticed that first.
                if (port_.pulls() == holds_) turns_ = kNever;
                else if (turns_ >= kNever) turns_ = v.t1 + kHolds;
            }
            if (v.t1 >= turns_) holds_ = port_.pulls(), turns_ = kNever, jump = true;
            jump = lives(v) || jump;
        }
        return hungry() || jump;
    }
    char        speaks() const override { return 'I'; }
    void        over() override { silent(), talked_ = true; }
    double      answered() const override { return spoke_; }
    bool        answers(int address, bool) const override { return address == address_; }
    int         digital(int pin) const override { return pin == Scl || pin == Sda; }
    void        inherit(const Device& d) override {
        Powered::inherit(d);
        const Gear& o = static_cast<const Gear&>(d);
        port_ = o.port_, holds_ = o.holds_, turns_ = o.turns_, spoke_ = o.spoke_;
    }

protected:
    virtual int    first(const Part&) const { return 0; }        // the lowest of its addresses
    virtual void   more(Load&) {}
    virtual double due() const { return kNever; }
    virtual double notices(const View&) { return kNever; }
    virtual bool   lives(const View&) { return false; }          // the step counts; true: its load changes at once
    void           silent() { port_.reset(), holds_ = false, turns_ = kNever; }
    // An input that is read by its voltage: what a jumper sets.
    bool high(const View& v, int pin) const { return v.v(pin, Gnd) > 0.5 * std::max(1.0, volts_); }

    int     Scl, Sda, address_ = 0;
    double  pull_ = 0.0, spoke_ = -1.0;
    bool    talked_ = false, holds_ = false;                     // the last one: it holds SDA down
    double  turns_ = kNever;                                     // when that will change
    TwoWire port_;
    Quad    clockUp_, clockDown_, dataUp_, dataDown_;
    Firm    pulls_;
};
template <class State>
class Chip : public Gear {
public:
    using Gear::Gear;
    void inherit(const Device& d) override { Gear::inherit(d), s_ = static_cast<const Chip&>(d).s_; }

protected:
    State s_;
};
// Many chips are a row of registers: the first byte that is written says where to begin, and it counts up by itself.
struct Row {
    int  at = 0;
    bool fresh = true;  // the next byte is the register's number
};
// A number of 16 bits leaves as two bytes. Both belong to the same number, even if there is a new one in between.
struct Pair {
    int  held = 0;
    bool second = false;
    int  next(int n) {
        if (second) return second = false, held & 0xff;
        return held = n, second = true, (n >> 8) & 0xff;
    }
};

// ---- SSD1306: 128 x 64 dots that light by themselves --------------------------------------------------------------------------------
struct OledState {
    unsigned char    ram[1024] = {};
    std::vector<int> command;
    bool             fresh = true, only = false, data = false;  // the next byte is a control byte; one byte follows it; the bytes are a picture
    int              mode = 2, column = 0, page = 0, c0 = 0, c1 = 127, p0 = 0, p1 = 7, start = 0, offset = 0, mux = 63, contrast = 0x7f;
    bool             on = false, pump = false, all = false, inverted = false, mirrored = false, upward = false;
    Screen           screen;
    bool             stale = true;
    int              lit = 0;
};
class Oled : public Chip<OledState> {
public:
    explicit Oled(const Part& p) : Chip(p, 2.2, 6.0) { s_.screen.w = 128, s_.screen.h = 64, s_.screen.dots.assign(128 * 64, 0); }
    void set(const Part& p) override {
        Gear::set(p);
        rows_ = p.get("size") > 0.5 ? 32 : 64;
        if (s_.screen.h != rows_) s_.screen.h = rows_, s_.screen.dots.assign(static_cast<size_t>(128 * rows_), 0), s_.stale = true;
        draw();
    }
    int  first(const Part&) const override { return 0x3c; }
    // (A command of two bytes may come in two conversations: it waits for the second one.)
    bool called(int address, bool, double) override { return s_.fresh = true, address == address_; }
    bool takes(int byte, double) override {
        if (s_.fresh) {
            s_.only = (byte & 0x80) != 0, s_.data = (byte & 0x40) != 0, s_.fresh = false;
            return true;
        }
        if (s_.data) dots(byte);
        else command(byte);
        if (s_.only) s_.fresh = true;
        return true;
    }
    int gives(double) override { return s_.on ? 0x00 : 0x40; }
    const Screen* screen() const override {
        const_cast<Oled*>(this)->draw();
        return &s_.screen;
    }
    double seen(Seen s) const override { return s == kGlow ? (shines() ? 1.0 : 0.0) : Gear::seen(s); }

private:
    bool shines() const { return awake_ && s_.on && s_.pump; }
    void wakes(double, bool on) override {
        const Screen was = s_.screen;
        s_ = OledState{}, s_.screen = was;
        Noisy n;
        for (unsigned char& b : s_.ram) n.next(), b = on ? static_cast<unsigned char>(n.x & (n.x >> 8) & 0xff) : 0;  // (its memory wakes up with anything in it)
        recount();
    }
    double draws() const override { return !shines() ? 1.2e-3 : 4e-3 + 2.6e-2 * (s_.all ? 1.0 : (s_.inverted ? 8192 - s_.lit : s_.lit) / 8192.0) * (s_.contrast + 32) / 239.0; }
    void   recount() {
        s_.lit = 0;
        for (unsigned char b : s_.ram)
            for (int k = b; k; k &= k - 1) ++s_.lit;
    }
    void dots(int byte) {
        unsigned char& at = s_.ram[(s_.page & 7) * 128 + (s_.column & 127)];
        for (int k = at; k; k &= k - 1) --s_.lit;
        for (int k = byte; k; k &= k - 1) ++s_.lit;
        at = static_cast<unsigned char>(byte), s_.stale = true;
        if (s_.mode == 2) {
            s_.column = (s_.column + 1) & 127;
        } else if (s_.mode == 0) {
            if (++s_.column > s_.c1) s_.column = s_.c0, s_.page = s_.page >= s_.p1 ? s_.p0 : s_.page + 1;
        } else if (++s_.page > s_.p1) {
            s_.page = s_.p0, s_.column = s_.column >= s_.c1 ? s_.c0 : s_.column + 1;
        }
    }
    void command(int byte) {
        s_.command.push_back(byte);
        const std::vector<int>& k = s_.command;
        const int c = k[0];
        const size_t takes = c == 0x20 || c == 0x81 || c == 0x8d || c == 0xa8 || c == 0xd3 || c == 0xd5 || c == 0xd9 || c == 0xda || c == 0xdb ? 2 : c == 0x21 || c == 0x22 || c == 0xa3 ? 3 : c == 0x26 || c == 0x27 ? 7 : c == 0x29 || c == 0x2a ? 6 : 1;
        if (k.size() < takes) return;
        if (c < 0x10) s_.column = (s_.column & 0x70) | c;
        else if (c < 0x20) s_.column = (s_.column & 0x0f) | (c & 7) << 4;
        else if (c == 0x20) s_.mode = std::min(2, k[1] & 3);
        else if (c == 0x21) s_.c0 = k[1] & 127, s_.c1 = k[2] & 127, s_.column = s_.c0;
        else if (c == 0x22) s_.p0 = k[1] & 7, s_.p1 = k[2] & 7, s_.page = s_.p0;
        else if (c >= 0x40 && c < 0x80) s_.start = c & 63;
        else if (c == 0x81) s_.contrast = k[1];
        else if (c == 0x8d) s_.pump = (k[1] & 4) != 0;
        else if (c == 0xa0 || c == 0xa1) s_.mirrored = c == 0xa1;
        else if (c == 0xa4 || c == 0xa5) s_.all = c == 0xa5;
        else if (c == 0xa6 || c == 0xa7) s_.inverted = c == 0xa7;
        else if (c == 0xa8) s_.mux = std::max(15, k[1] & 63);
        else if (c == 0xae || c == 0xaf) s_.on = c == 0xaf;
        else if (c >= 0xb0 && c < 0xb8) s_.page = c & 7;
        else if (c == 0xc0 || c == 0xc8) s_.upward = c == 0xc8;
        else if (c == 0xd3) s_.offset = k[1] & 63;
        s_.command.clear(), s_.stale = true;
    }
    void draw() {
        const int glow = shines() ? 70 + 185 * s_.contrast / 255 : 0;
        if (!s_.stale && glow == s_.screen.back) return;
        s_.stale = false, s_.screen.back = glow;
        for (int y = 0; y < rows_; ++y)
            for (int x = 0; x < 128; ++x) {
                // (Upright is what all libraries set up: segments mirrored, rows scanned upwards.)
                const int row = ((s_.upward ? y : s_.mux - y) + s_.start + s_.offset) & 63, column = s_.mirrored ? x : 127 - x;
                bool lit = ((s_.ram[(row >> 3) * 128 + column] >> (row & 7)) & 1) != 0;
                lit = s_.all || lit != s_.inverted;
                s_.screen.dots[static_cast<size_t>(y * 128 + x)] = lit && y <= s_.mux ? static_cast<std::uint32_t>(glow) : 0u;
            }
        s_.screen.renew();
    }
    int rows_ = 64;
};

// ---- HD44780: letters behind glass, here with a PCF8574 on its back that makes eight outputs of two wires ------------------------------------
struct LettersState {
    unsigned char text[128] = {}, own[64] = {};
    int           at = 0, latch = 0xff, half = -1, shift = 0;
    bool          eight = true, two = false, on = false, cursor = false, blinks = false, right = true, shifts = false, custom = false;
    double        busy = 0.0, flips = 0.0;
    bool          dark = false;  // of what blinks
    Screen        screen;
};
class TextLcd : public Chip<LettersState> {
public:
    explicit TextLcd(const Part& p) : Chip(p, 3.6, 6.5) {}
    void set(const Part& p) override {
        Gear::set(p);
        address_  = p.get("address") > 0.5 ? 0x3f : 0x27;
        columns_  = p.get("size") > 0.5 ? 20 : 16, lines_ = columns_ == 20 ? 4 : 2;
        contrast_ = p.get("contrast") / 100.0;
        s_.screen.w = columns_ * 6 - 1, s_.screen.h = lines_ * 9 - 1;
        s_.screen.dots.assign(static_cast<size_t>(s_.screen.w * s_.screen.h), 0);
        draw();
    }
    bool called(int address, bool, double) override { return address == address_; }
    bool takes(int byte, double t) override {
        const bool falls = (s_.latch & 4) != 0 && (byte & 4) == 0;
        if (falls && (s_.latch & 2) == 0) strobe((s_.latch & 1) != 0, s_.latch >> 4, t);
        s_.latch = byte;
        s_.screen.back = (byte & 8) != 0 ? 1.0 : 0.0;
        return true;
    }
    int           gives(double) override { return s_.latch; }
    const Screen* screen() const override { return &s_.screen; }
    double        seen(Seen s) const override { return s == kGlow ? s_.screen.back : Gear::seen(s); }

private:
    void wakes(double t, bool on) override {
        const Screen was = s_.screen;
        s_ = LettersState{}, s_.screen = was;
        std::memset(s_.text, ' ', sizeof s_.text);
        s_.busy = t + 0.01, s_.screen.back = on ? 1.0 : 0.0;
        draw();
    }
    double draws() const override { return 2e-3 + (s_.screen.back > 0.5 ? 0.02 : 0.0); }
    double due() const override { return s_.on && s_.blinks ? s_.flips : kNever; }
    bool   lives(const View& v) override {
        if (s_.on && s_.blinks && v.t1 >= s_.flips) s_.dark = !s_.dark, s_.flips = v.t1 + 0.4, draw();
        return false;
    }
    void strobe(bool letter, int nibble, double t) {
        if (s_.eight) return obey(letter, nibble << 4, t);  // (its four other data pins are not connected)
        if (s_.half < 0) return void(s_.half = nibble);
        const int byte = s_.half << 4 | nibble;
        s_.half = -1;
        obey(letter, byte, t);
    }
    void obey(bool letter, int b, double t) {
        if (t < s_.busy) return;  // it does not listen while it works
        s_.busy = t + (!letter && b < 4 ? 1.52e-3 : 3.7e-5);
        if (letter) {
            if (s_.custom) s_.own[s_.at & 63] = static_cast<unsigned char>(b), s_.at = (s_.at + 1) & 63;
            else {
                s_.text[s_.at & 127] = static_cast<unsigned char>(b);
                step(s_.right ? 1 : -1);
                if (s_.shifts) s_.shift += s_.right ? 1 : -1;
            }
        } else if (b & 0x80) s_.at = b & 0x7f, s_.custom = false;
        else if (b & 0x40) s_.at = b & 0x3f, s_.custom = true;
        else if (b & 0x20) s_.eight = (b & 0x10) != 0, s_.two = (b & 8) != 0, s_.half = -1;
        else if (b & 0x10) (b & 8) ? void(s_.shift += (b & 4) ? -1 : 1) : step((b & 4) ? 1 : -1);
        else if (b & 8) s_.on = (b & 4) != 0, s_.cursor = (b & 2) != 0, s_.blinks = (b & 1) != 0, s_.flips = t + 0.4, s_.dark = false;
        else if (b & 4) s_.right = (b & 2) != 0, s_.shifts = (b & 1) != 0;
        else if (b & 2) s_.at = 0, s_.shift = 0, s_.custom = false;
        else if (b & 1) std::memset(s_.text, ' ', sizeof s_.text), s_.at = 0, s_.shift = 0, s_.right = true, s_.custom = false;
        draw();
    }
    void step(int by) {  // two rows of 40 places: 0 to 39 and 64 to 103
        int n = (s_.at & 0x40 ? 40 : 0) + (s_.at & 0x3f) + by;
        n     = (n % 80 + 80) % 80;
        s_.at = n < 40 ? n : n - 40 + 0x40;
    }
    void draw() {
        Screen& p = s_.screen;
        p.words.clear();
        for (int row = 0; row < lines_; ++row) {
            for (int k = 0; k < columns_; ++k) {
                const int  place = ((k + (row >= 2 ? 20 : 0) + s_.shift) % 40 + 40) % 40 + (row & 1 ? 0x40 : 0), c = s_.text[place];
                const bool here = s_.on && !s_.custom && place == s_.at;
                p.words += s_.on ? (c < 16 ? '#' : c < 32 || c > 126 ? (c == 0xdf ? '*' : '#') : static_cast<char>(c)) : ' ';
                for (int y = 0; y < 8; ++y)
                    for (int x = 0; x < 5; ++x) {
                        bool dot = false;
                        if (s_.on) {
                            if (c < 16) dot = ((s_.own[(c & 7) * 8 + y] >> (4 - x)) & 1) != 0;
                            else dot = ((letterDots(c == 0xdf ? 0xb0 : c == 0xe4 ? 0xb5 : c == 0xf4 ? 0x3a9 : c == 0x7e ? 0x2192 : c == 0x7f ? 0x2190 : c == 0xff ? 0x2588 : c)[x] >> y) & 1) != 0;
                            if (here && s_.cursor && y == 7) dot = true;
                            if (here && s_.blinks && s_.dark) dot = true;
                        }
                        // With too little contrast the letters fade; with too much, all dots darken.
                        const double dark = std::clamp(dot ? 2.2 * contrast_ : (contrast_ - 0.72) * 2.5, 0.0, 1.0);
                        p.dots[static_cast<size_t>((row * 9 + y) * p.w + k * 6 + x)] = static_cast<std::uint32_t>(255.0 * dark);
                    }
            }
            if (row + 1 < lines_) p.words += '\n';
        }
        p.renew();
    }
    int    columns_ = 16, lines_ = 2;
    double contrast_ = 0.5;
};

// ---- BME280: temperature, humidity and the pressure of the air -------------------------------------------------------------------------------
struct ClimateState {
    Row           row;
    unsigned char set[4] = {};  // F2 humidity, F4 mode, F5 filter; F2 only counts from the next F4 on
    int           humidity = 0;
    int           t = 0x80000, p = 0x80000, h = 0x8000;
    int           shown[3] = {0x80000, 0x80000, 0x8000};  // the same three as they are read: they stand still while that goes on
    double        done = kNever;
    bool          measures = false;
    Noisy         noise;
};
class Climate : public Chip<ClimateState> {
public:
    explicit Climate(const Part& p) : Chip(p, 1.8, 6.0) {}
    void set(const Part& p) override { Gear::set(p), celsius_ = p.get("celsius"), percent_ = p.get("percent"), pascal_ = 100.0 * p.get("hpa"); }
    int  first(const Part&) const override { return 0x76; }
    bool called(int address, bool reads, double) override { return s_.row.fresh = !reads, address == address_; }
    bool takes(int byte, double t) override {
        if (s_.row.fresh) return s_.row.at = byte, s_.row.fresh = false, true;
        write(s_.row.at, byte, t);
        s_.row.fresh = true;  // (pairs of a register and its value: it does not count up)
        return true;
    }
    int gives(double) override { return read(s_.row.at++ & 0xff); }

private:
    void wakes(double, bool) override { s_ = ClimateState{}; }
    double draws() const override { return s_.measures ? 7e-4 : 1.2e-5; }
    double due() const override { return s_.done; }
    double takes() const {  // s: a measurement
        auto more = [](int code) { return code == 0 ? 0.0 : 2e-3 * (1 << (std::min(code, 5) - 1)); };
        const int m = s_.set[1];
        return 1e-3 + more(m >> 5) + (((m >> 2) & 7) ? more((m >> 2) & 7) + 5e-4 : 0.0) + (s_.humidity ? more(s_.humidity) + 5e-4 : 0.0);
    }
    double rests() const {
        static const double kRest[] = {5e-4, 0.0625, 0.125, 0.25, 0.5, 1.0, 0.01, 0.02};
        return kRest[s_.set[2] >> 5];
    }
    void write(int r, int b, double t) {
        if (r == 0xe0 && b == 0xb6) return void(s_ = ClimateState{});
        if (r == 0xf2) s_.set[0] = static_cast<unsigned char>(b & 7);
        if (r == 0xf5) s_.set[2] = static_cast<unsigned char>(b);
        if (r != 0xf4) return;
        s_.set[1] = static_cast<unsigned char>(b), s_.humidity = s_.set[0];
        s_.measures = (b & 3) != 0;
        s_.done     = s_.measures ? t + takes() : kNever;
    }
    bool lives(const View& v) override {
        if (v.t1 >= s_.done) {
            if (s_.measures) {
                measure();
                if ((s_.set[1] & 3) == 3) s_.measures = false, s_.done = v.t1 + rests();
                else s_.measures = false, s_.done = kNever, s_.set[1] = static_cast<unsigned char>(s_.set[1] & 0xfc);
            } else {
                s_.measures = true, s_.done = v.t1 + takes();
            }
        }
        if (!port_.read()) s_.shown[0] = s_.t, s_.shown[1] = s_.p, s_.shown[2] = s_.h;
        return false;
    }
    // The number for which a formula gives a value.
    template <class F>
    static int number(double want, int most, bool falls, F formula) {
        int a = 0, b = most;
        while (a < b) {
            const int m = (a + b) / 2;
            if ((formula(m) < want) != falls) a = m + 1;
            else b = m;
        }
        return a;
    }
    void measure() {
        const int m = s_.set[1];
        auto calmer = [](int code) { return 1.0 / std::sqrt(static_cast<double>(1 << (std::min(code, 5) - 1))); };
        if (m >> 5) s_.t = number(std::clamp(celsius_, -40.0, 85.0) + 0.008 * s_.noise.next() * calmer(m >> 5), 0xfffff, false, [&](int n) { return trim_.celsius(n); });
        else s_.t = 0x80000;
        const double fine = trim_.fine(s_.t);
        if ((m >> 2) & 7) s_.p = number(pascal_ + 5.0 * s_.noise.next() * calmer((m >> 2) & 7), 0xfffff, true, [&](int n) { return trim_.pressure(n, fine); });
        else s_.p = 0x80000;
        if (s_.humidity) s_.h = number(std::clamp(percent_ + 0.1 * s_.noise.next() * calmer(s_.humidity), 0.0, 99.99), 0xffff, false, [&](int n) { return trim_.percent(n, fine); });
        else s_.h = 0x8000;
    }
    int read(int r) const {
        const BoschTrim& k = trim_;
        const int        row[12] = {k.t1, k.t2, k.t3, k.p1, k.p2, k.p3, k.p4, k.p5, k.p6, k.p7, k.p8, k.p9};
        if (r >= 0x88 && r < 0xa0) return (row[(r - 0x88) / 2] >> (r % 2 ? 8 : 0)) & 0xff;
        switch (r) {
            case 0xa1: return k.h1;
            case 0xd0: return 0x60;
            case 0xe1: return k.h2 & 0xff;
            case 0xe2: return (k.h2 >> 8) & 0xff;
            case 0xe3: return k.h3;
            case 0xe4: return (k.h4 >> 4) & 0xff;
            case 0xe5: return (k.h4 & 15) | (k.h5 & 15) << 4;
            case 0xe6: return (k.h5 >> 4) & 0xff;
            case 0xe7: return k.h6 & 0xff;
            case 0xf2: return s_.set[0];
            case 0xf3: return s_.measures ? 8 : 0;
            case 0xf4: return s_.set[1];
            case 0xf5: return s_.set[2];
            case 0xf7: return s_.shown[1] >> 12;
            case 0xf8: return (s_.shown[1] >> 4) & 0xff;
            case 0xf9: return (s_.shown[1] << 4) & 0xf0;
            case 0xfa: return s_.shown[0] >> 12;
            case 0xfb: return (s_.shown[0] >> 4) & 0xff;
            case 0xfc: return (s_.shown[0] << 4) & 0xf0;
            case 0xfd: return s_.shown[2] >> 8;
            case 0xfe: return s_.shown[2] & 0xff;
            default: return 0;
        }
    }
    BoschTrim trim_;
    double    celsius_ = 21.0, percent_ = 45.0, pascal_ = 101325.0;
};

// ---- MPU-6050: which way is down, and how fast it turns -----------------------------------------------------------------------------------------
struct MotionState {
    Row           row;
    unsigned char r[128] = {}, latest[14] = {};  // the last measurement goes into its registers when nobody is reading them
    double        next = kNever, low = kNever;
    bool          pulse = false, fresh = false;
    Noisy         noise;
    MotionState() { r[0x6b] = 0x40, r[0x75] = 0x68; }
};
class Motion : public Chip<MotionState> {
    enum { Ad0 = 4, Int };
public:
    explicit Motion(const Part& p) : Chip(p, 2.3, 6.0) {}
    void set(const Part& p) override {
        Gear::set(p);
        const double a = p.get("roll") * kPi / 180.0, b = p.get("pitch") * kPi / 180.0;
        g_[0] = -std::sin(b), g_[1] = std::sin(a) * std::cos(b), g_[2] = std::cos(a) * std::cos(b);
        w_[0] = p.get("wx"), w_[1] = p.get("wy"), w_[2] = p.get("wz"), celsius_ = p.get("celsius");
    }
    void plan(Plan& p) override { Gear::plan(p), ad0_ = p.pair(Ad0, Gnd), up_ = p.pair(Int, Vcc), down_ = p.pair(Int, Gnd); }
    bool answers(int address, bool) const override { return address == (other_ ? 0x69 : 0x68); }
    bool called(int address, bool reads, double) override { return s_.row.fresh = !reads, answers(address, reads); }
    bool takes(int byte, double t) override {
        if (s_.row.fresh) return s_.row.at = byte & 127, s_.row.fresh = false, true;
        const int r = s_.row.at++ & 127;
        if (r == 0x6b && (byte & 0x80)) return s_.next = kNever, s_ = MotionState{}, true;
        if ((r >= 0x3b && r <= 0x48) || r == 0x75 || r == 0x3a) return true;  // (can only be read)
        s_.r[r] = static_cast<unsigned char>(byte);
        if (r == 0x6b || r == 0x19 || r == 0x1a) s_.next = asleep() ? kNever : t + period();
        return true;
    }
    int gives(double) override {
        const int r = s_.row.at++ & 127, b = s_.r[r];
        if (r == 0x3a) s_.r[r] = 0;
        return b;
    }

private:
    std::string words() const override { return awake_ && asleep() ? "asleep" : ""; }  // (that is how it wakes up: every program has to know)
    bool   asleep() const { return (s_.r[0x6b] & 0x40) != 0; }
    double period() const { return (1.0 + s_.r[0x19]) / ((s_.r[0x1a] & 7) == 0 || (s_.r[0x1a] & 7) == 7 ? 8000.0 : 1000.0); }
    void   wakes(double, bool) override { s_ = MotionState{}; }
    double draws() const override { return asleep() ? 3e-5 : 3.9e-3; }
    // (Nobody can tell whether a value is a tenth of a millisecond old: without the interrupt it is measured when it is read.)
    double due() const override { return (s_.r[0x38] & 1) ? std::min(s_.next, s_.low) : kNever; }
    void   more(Load& c) override {
        c.ohmic(ad0_, Ad0, Gnd, 1.0 / 4700.0);
        c.ohmic(up_, Int, Vcc, s_.pulse ? 1.0 / 100.0 : 1e-9), c.ohmic(down_, Int, Gnd, s_.pulse ? 1e-9 : 1.0 / 100.0);
    }
    bool lives(const View& v) override {
        other_ = high(v, Ad0);
        const bool was = s_.pulse;
        if (v.t1 >= s_.low) s_.pulse = false, s_.low = kNever;
        if (v.t1 >= s_.next && !asleep()) {
            measure();
            s_.next += period() * std::floor(1.0 + (v.t1 - s_.next) / period());
            s_.r[0x3a] |= 1;
            if (s_.r[0x38] & 1) s_.pulse = true, s_.low = v.t1 + 5e-5;
        }
        if (s_.fresh && !port_.read()) std::memcpy(s_.r + 0x3b, s_.latest, sizeof s_.latest), s_.fresh = false;
        return was != s_.pulse;
    }
    void put(int r, double x) {
        const int n = static_cast<int>(std::lround(std::clamp(x, -32768.0, 32767.0)));
        s_.latest[r - 0x3b] = static_cast<unsigned char>((n >> 8) & 0xff), s_.latest[r - 0x3a] = static_cast<unsigned char>(n & 0xff), s_.fresh = true;
    }
    void measure() {
        const double a = 16384.0 / (1 << ((s_.r[0x1c] >> 3) & 3)), w = 131.0 / (1 << ((s_.r[0x1b] >> 3) & 3));
        for (int k = 0; k < 3; ++k) {
            put(0x3b + 2 * k, a * (g_[k] + 0.004 * s_.noise.next()));
            put(0x43 + 2 * k, w * (w_[k] + 0.08 * s_.noise.next()));
        }
        put(0x41, (celsius_ - 36.53) * 340.0 + 3.0 * s_.noise.next());
    }
    double g_[3] = {0.0, 0.0, 1.0}, w_[3] = {}, celsius_ = 25.0;
    bool   other_ = false;
    Quad   ad0_, up_, down_;
};

// ---- BH1750: how bright it is -----------------------------------------------------------------------------------------------------------------------
struct LuxState {
    int    mode = 0, time = 69, raw = 0;
    bool   on = false, heard = false;
    Pair   pair;
    double done = kNever;
    Noisy  noise;
};
class Lux : public Chip<LuxState> {
    enum { Addr = 4 };
public:
    explicit Lux(const Part& p) : Chip(p, 2.4, 6.0) {}
    void set(const Part& p) override { Gear::set(p), lux_ = p.get("lux"); }
    void plan(Plan& p) override { Gear::plan(p), addr_ = p.pair(Addr, Gnd); }
    bool answers(int address, bool) const override { return address == (other_ ? 0x5c : 0x23); }
    bool called(int address, bool reads, double) override { return s_.pair.second = s_.heard = false, answers(address, reads); }
    bool takes(int b, double t) override {
        if (std::exchange(s_.heard, true)) return true;  // (one command a message)
        if (b == 0x00) s_.on = false, s_.done = kNever;
        else if (b == 0x01) s_.on = true;
        else if (b == 0x07) s_.raw = s_.on ? 0 : s_.raw;
        else if ((b & 0xf8) == 0x40) s_.time = (s_.time & 31) | (b & 7) << 5;
        else if ((b & 0xe0) == 0x60) s_.time = (s_.time & 0xe0) | (b & 31);
        else if (((b & 0xf0) == 0x10 || (b & 0xf0) == 0x20) && (b & 15) < 4 && (b & 15) != 2) s_.on = true, s_.mode = b, s_.done = t + lasts();
        return true;
    }
    int gives(double) override { return s_.pair.next(s_.raw); }

private:
    double lasts() const { return ((s_.mode & 3) == 3 ? 0.016 : 0.12) * s_.time / 69.0; }
    void   wakes(double, bool) override { s_ = LuxState{}; }
    double draws() const override { return s_.on ? 1.2e-4 : 1e-6; }
    double due() const override { return s_.done; }
    void   more(Load& c) override { c.ohmic(addr_, Addr, Gnd, 1e-5); }
    bool   lives(const View& v) override {
        other_ = high(v, Addr);
        if (v.t1 < s_.done) return false;
        const int    how = s_.mode & 3;
        const double n   = lux_ * (1.0 + 0.004 * s_.noise.next()) * 1.2 * s_.time / 69.0 * (how == 1 ? 2.0 : 1.0);
        s_.raw = static_cast<int>(std::clamp(n, 0.0, 65535.0));
        if (how == 3) s_.raw &= ~3;  // (steps of 4 lx)
        if ((s_.mode & 0x20) != 0) s_.on = false, s_.done = kNever;
        else s_.done = v.t1 + lasts();
        return false;
    }
    double lux_ = 300.0;
    bool   other_ = false;
    Quad   addr_;
};

// ---- DS3231: a clock with a battery of its own ---------------------------------------------------------------------------------------------------------
struct ClockState {
    Row           row;
    unsigned char r[19] = {};
    long long     from = 0;      // the time that it showed ...
    double        at = 0.0;      // ... then
    int           week = 4;      // ... and the day of the week, which it only counts on
    bool          begun = false, half = false;
};
class Clock : public Chip<ClockState> {
    enum { Sqw = 4, K32 };
public:
    explicit Clock(const Part& p) : Chip(p, 2.2, 6.0) {}
    void set(const Part& p) override { Gear::set(p), celsius_ = p.get("celsius"), lost_ = p.get("lost") > 0.5, ppm_ = p.get("ppm"); }
    void plan(Plan& p) override { Gear::plan(p), sqw_ = p.pair(Sqw, Gnd), sqwUp_ = p.pair(Sqw, Vcc), k32_ = p.pair(K32, Gnd); }
    int  first(const Part&) const override { return 0x68; }
    bool called(int address, bool reads, double t) override {
        s_.row.fresh = !reads;
        if (address != address_) return false;
        tell(t);
        return true;
    }
    bool takes(int byte, double t) override {
        if (s_.row.fresh) return s_.row.at = byte % 19, s_.row.fresh = false, true;
        const int r = s_.row.at;
        s_.row.at = (r + 1) % 19;
        if (r == 0x0f) s_.r[r] = static_cast<unsigned char>((s_.r[r] & 0x87 & byte) | (byte & 8));  // (its flags can only be put out)
        else if (r != 0x11 && r != 0x12) s_.r[r] = static_cast<unsigned char>(byte);
        if (r < 7) hear(t);
        return true;
    }
    int gives(double) override {
        const int r = s_.row.at;
        s_.row.at = (r + 1) % 19;
        return s_.r[r];
    }

private:
    static int bcd(int n) { return n / 10 << 4 | n % 10; }
    static int num(int b) { return (b >> 4) * 10 + (b & 15); }
    long long  now(double t) const { return s_.from + static_cast<long long>(std::floor((t - s_.at) * (1.0 + 1e-6 * ppm_) + 1e-9)); }
    void       tell(double t) {  // the time into its registers
        const long long n = now(t), day = n / 86400;
        const int       s = static_cast<int>(n % 86400);
        int             y, m, d;
        dateOf(day, y, m, d);
        s_.r[0] = static_cast<unsigned char>(bcd(s % 60)), s_.r[1] = static_cast<unsigned char>(bcd(s / 60 % 60));
        const int hour = s / 3600;
        s_.r[2] = static_cast<unsigned char>((s_.r[2] & 0x40) ? 0x40 | (hour >= 12 ? 0x20 : 0) | bcd(hour % 12 == 0 ? 12 : hour % 12) : bcd(hour));
        const long long later = day - s_.from / 86400;
        s_.r[3] = static_cast<unsigned char>(later == 0 ? s_.week : (s_.week + 6 + later) % 7 + 1), s_.r[4] = static_cast<unsigned char>(bcd(d));
        s_.r[5] = static_cast<unsigned char>(bcd(m) | (y >= 2100 ? 0x80 : 0)), s_.r[6] = static_cast<unsigned char>(bcd(y % 100));
        const int quarter = static_cast<int>(std::lround(celsius_ * 4.0));
        s_.r[0x11] = static_cast<unsigned char>((quarter >> 2) & 0xff), s_.r[0x12] = static_cast<unsigned char>((quarter & 3) << 6);
    }
    void hear(double t) {  // and out of them
        const int h = s_.r[2], hour = (h & 0x40) ? num(h & 31) % 12 + ((h & 0x20) ? 12 : 0) : num(h & 63);
        s_.from = daysOf(2000 + num(s_.r[6]), std::clamp(num(s_.r[5] & 31), 1, 12), std::clamp(num(s_.r[4] & 63), 1, 31)) * 86400 + hour * 3600ll + num(s_.r[1] & 127) * 60ll + num(s_.r[0] & 127);
        s_.at   = t, s_.week = s_.r[3] & 7;
    }
    void wakes(double t, bool on) override {
        if (!on || s_.begun) return;
        s_.begun = true, s_.week = lost_ ? 1 : 4;  // (1 January 2026 is a Thursday)
        s_.r[0x0e] = 0x1c, s_.r[0x0f] = lost_ ? 0x88 : 0x08;
        s_.from  = lost_ ? daysOf(2000, 1, 1) * 86400 : kNoon + static_cast<long long>(t);
        s_.at    = lost_ ? t : std::floor(t);
    }
    double draws() const override { return 1.1e-4; }
    bool   ticks() const { return (s_.r[0x0e] & 0x1c) == 0; }  // a square wave of 1 Hz
    double phase(double t) const { return (t - s_.at) * (1.0 + 1e-6 * ppm_); }
    double due() const override { return ticks() ? s_.at + (std::floor(2.0 * phase(now_) + 1e-6) + 1.0) / 2.0 / (1.0 + 1e-6 * ppm_) : kNever; }
    bool   lives(const View& v) override {
        now_ = v.t1;
        const double p   = phase(v.t1) + 5e-7;
        const bool   low = ticks() && p - std::floor(p) < 0.5, was = s_.half;
        s_.half = low;
        return low != was;
    }
    std::string words() const override {  // "12:00:05", and under it the date
        if (!s_.begun) return {};
        static const char* const kMonth[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        const long long          n = now(now_);
        const int                s = static_cast<int>(n % 86400);
        int                      y, m, d;
        dateOf(n / 86400, y, m, d);
        char t[48];
        std::snprintf(t, sizeof t, "%02d:%02d:%02d\n%d %s %d", s / 3600, s / 60 % 60, s % 60, d, kMonth[(m - 1) % 12], y);
        return t;
    }
    void more(Load& c) override {
        c.ohmic(sqwUp_, Sqw, Vcc, 1.0 / 4700.0), c.ohmic(k32_, K32, Gnd, 1e-8);
        if (s_.half) half_.pull(c, sqw_, Sqw, Gnd, 60.0, 0.01);
    }
    double celsius_ = 25.0, ppm_ = 0.0, now_ = 0.0;
    bool   lost_ = false;
    Quad   sqw_, sqwUp_, k32_;
    Firm   half_;
};

// ---- ADS1115: four analogue inputs with 16 bits --------------------------------------------------------------------------------------------------------------
struct VoltsState {
    Row    row;
    int    r[4] = {0, 0x8583, 0x8000, 0x7fff}, high = 0;
    bool   second = false, works = false, any = false;  // any: it has measured something
    Pair   pair;
    double from = 0.0, done = kNever, sum = 0.0, seconds = 0.0;  // the voltage that it measures, over the time that this takes
    Noisy  noise;
};
class Volts16 : public Chip<VoltsState> {
    enum { Addr = 4, Alert, A0, A1, A2, A3 };
public:
    explicit Volts16(const Part& p) : Chip(p, 2.0, 5.8) {}
    void plan(Plan& p) override {
        Gear::plan(p), addr_ = p.pair(Addr, Gnd), alert_ = p.pair(Alert, Gnd);
        for (int k = 0; k < 4; ++k) in_[k] = p.pair(A0 + k, Gnd), over_[k] = p.pair(A0 + k, Vcc);
    }
    bool answers(int address, bool) const override { return address == 0x48 + other_; }
    bool called(int address, bool reads, double) override { return s_.row.fresh = !reads, s_.second = s_.pair.second = false, answers(address, reads); }
    bool takes(int byte, double t) override {
        if (s_.row.fresh) return s_.row.at = byte & 3, s_.row.fresh = false, true;
        if (!s_.second) return s_.high = byte, s_.second = true, true;
        s_.second = false;
        const int n = s_.high << 8 | byte;
        if (s_.row.at == 0) return true;
        s_.r[s_.row.at] = n;
        if (s_.row.at == 1) {
            const bool goes = (n & 0x100) == 0;
            if (goes || (n & 0x8000)) begin(t);
            else s_.works = false, s_.done = kNever;
        }
        return true;
    }
    int gives(double) override {
        const int n = s_.row.at == 1 ? (s_.r[1] & 0x7fff) | (s_.works && (s_.r[1] & 0x100) ? 0 : 0x8000) : s_.r[s_.row.at];
        return s_.pair.next(n);
    }
    double seen(Seen s) const override { return s == kLevel ? static_cast<std::int16_t>(s_.r[0]) : 0.0; }
    std::string words() const override {  // the latest one: "3.297 V\nA0"
        static const char* const kOf[] = {"A0 \xE2\x88\x92 A1", "A0 \xE2\x88\x92 A3", "A1 \xE2\x88\x92 A3", "A2 \xE2\x88\x92 A3", "A0", "A1", "A2", "A3"};
        if (!awake_ || !s_.any) return {};
        return showValue(static_cast<std::int16_t>(s_.r[0]) * range() / 32768.0, "V", 4) + "\n" + kOf[(s_.r[1] >> 12) & 7];
    }

private:
    double lasts() const {
        static const double kRate[] = {8, 16, 32, 64, 128, 250, 475, 860};
        return 1.0 / kRate[(s_.r[1] >> 5) & 7];
    }
    double range() const {
        static const double kRange[] = {6.144, 4.096, 2.048, 1.024, 0.512, 0.256, 0.256, 0.256};
        return kRange[(s_.r[1] >> 9) & 7];
    }
    void   begin(double t) { s_.works = true, s_.from = t, s_.done = t + lasts(), s_.sum = s_.seconds = 0.0; }
    void   wakes(double, bool) override { s_ = VoltsState{}; }
    double draws() const override { return s_.works ? 1.5e-4 : 1e-6; }
    double due() const override { return s_.done; }
    double measured(const View& v) const {
        static const int kFrom[] = {A0, A0, A1, A2, A0, A1, A2, A3}, kTo[] = {A1, A3, A3, A3, Gnd, Gnd, Gnd, Gnd};
        const int m = (s_.r[1] >> 12) & 7, a = kFrom[m], b = kTo[m];
        return 0.5 * (v.x0[v.row[a]] - v.x0[v.row[b]] + v.x1[v.row[a]] - v.x1[v.row[b]]);
    }
    bool lives(const View& v) override {
        const double vdd = std::max(1.0, volts_), a = v.v(Addr, Gnd);
        // Its ADDR pin leads to ground, to the supply, to SDA or to SCL: the two last are high when nobody talks.
        if (port_.clock() && port_.data()) other_ = a < 0.3 * vdd ? 0 : other_ == 0 || other_ == 1 ? 1 : other_;
        else if (a < 0.3 * vdd && other_ != 0) other_ = !port_.data() && port_.clock() ? 2 : port_.data() && !port_.clock() ? 3 : other_;
        else if (a > 0.6 * vdd && other_ > 1 && ((other_ == 2 && !port_.data()) || (other_ == 3 && !port_.clock()))) other_ = 1;
        if (!s_.works) return false;
        const double dt = v.t1 - std::max(v.t0, s_.from);
        if (dt > 0.0) s_.sum += measured(v) * dt, s_.seconds += dt;
        if (v.t1 < s_.done) return false;
        const double x = s_.seconds > 0.0 ? s_.sum / s_.seconds : measured(v);
        s_.r[0] = static_cast<int>(std::lround(std::clamp(x / range() * 32768.0 + 0.6 * s_.noise.next(), -32768.0, 32767.0))) & 0xffff, s_.any = true;
        if (s_.r[1] & 0x100) s_.works = false, s_.done = kNever;
        else begin(v.t1);
        return false;
    }
    void more(Load& c) override {
        c.ohmic(addr_, Addr, Gnd, 1e-6), c.ohmic(alert_, Alert, Gnd, 1e-8);
        for (int k = 0; k < 4; ++k) {
            c.ohmic(in_[k], A0 + k, Gnd, 1.0 / 1e7);
            c.charge(A0 + k, Gnd, 1e-11 * c.v(A0 + k, Gnd)), c.capacity(in_[k], 1e-11);
            double       g;
            const double up = clamp(c.v(A0 + k, Vcc), 0.05, g);
            c.current(A0 + k, Vcc, up), c.slope(over_[k], g);
            const double down = clamp(c.v(Gnd, A0 + k), 0.05, g);
            c.current(Gnd, A0 + k, down), c.slope(in_[k], g);
        }
    }
    int  other_ = 0;
    Quad addr_, alert_, in_[4], over_[4];
};

// ---- INA219: how much current goes through it, and at which voltage ---------------------------------------------------------------------------------------------------
struct PowerState {
    Row    row;
    int    r[6] = {0x399f, 0, 0, 0, 0, 0}, high = 0;
    bool   second = false, fresh = false;
    Pair   pair;
    double from = 0.0, done = 0.0, shunt = 0.0, bus = 0.0, seconds = 0.0;
    Noisy  noise;
};
class Power : public Chip<PowerState> {
    enum { Plus = 4, Minus };
public:
    explicit Power(const Part& p) : Chip(p, 2.8, 6.0) {}
    void set(const Part& p) override {
        Gear::set(p), siemens_ = 1.0 / p.get("shunt");
        static const int kPlace[] = {0x40, 0x41, 0x44, 0x45};
        address_ = kPlace[std::clamp(static_cast<int>(p.get("address")), 0, 3)];
        body_.set(20.0, 60.0, 0.02, 0.6);
    }
    void plan(Plan& p) override { Gear::plan(p), shunt_ = p.pair(Plus, Minus), high_ = p.pair(Minus, Gnd); }
    bool called(int address, bool reads, double) override { return s_.row.fresh = !reads, s_.second = s_.pair.second = false, address == address_; }
    bool takes(int byte, double t) override {
        if (s_.row.fresh) return s_.row.at = std::min(byte, 5), s_.row.fresh = false, true;
        if (!s_.second) return s_.high = byte, s_.second = true, true;
        s_.second = false;
        const int n = s_.high << 8 | byte, r = s_.row.at;
        if (r == 0 && (n & 0x8000)) return s_ = PowerState{}, begin(t), true;
        if (r == 0) s_.r[0] = n, begin(t);
        if (r == 5) s_.r[5] = n & 0xfffe, work();
        return true;
    }
    int gives(double) override {
        const int n = s_.r[s_.row.at];
        if (s_.row.at == 3) s_.fresh = false;
        return s_.pair.next(n);
    }
    double seen(Seen s) const override { return s == kLevel ? static_cast<std::int16_t>(s_.r[1]) * 1e-5 * siemens_ : 0.0; }
    std::string words() const override { return awake_ ? showValue(seen(kLevel), "A", 3) + "\n" + showValue((s_.r[2] >> 3) * 0.004, "V", 3) : std::string(); }
    double celsius() const override { return ambient + body_.above(); }

private:
    static double lasts(int code) { return code & 8 ? 5.32e-4 * (1 << (code & 7)) : code == 0 || code == 4 ? 8.4e-5 : code == 1 || code == 5 ? 1.48e-4 : code == 2 || code == 6 ? 2.76e-4 : 5.32e-4; }
    void begin(double t) { s_.from = t, s_.shunt = s_.bus = s_.seconds = 0.0, s_.done = (s_.r[0] & 3) == 0 || (s_.r[0] & 7) == 4 ? kNever : t + lasts((s_.r[0] >> 3) & 15) + lasts((s_.r[0] >> 7) & 15); }
    void wakes(double t, bool) override {
        s_ = PowerState{}, begin(t);
        // What has power from the beginning has measured long since: a computer takes its time to start.
        if (t < 1e-3) s_.from = t + 5e-6, s_.done = t + 1e-5;
    }
    double draws() const override { return (s_.r[0] & 7) == 0 ? 6e-6 : 7e-4; }
    // The two registers that it works out from the two that it measures, with the number that the program has given it.
    void work() {
        const int  n = static_cast<std::int16_t>(s_.r[1]), b = s_.r[2] >> 3;
        const long i = static_cast<long>(n) * s_.r[5] / 4096, w = std::labs(i) * b / 5000;
        s_.r[4] = static_cast<int>(i & 0xffff), s_.r[3] = static_cast<int>(w & 0xffff);
        s_.r[2] = (s_.r[2] & 0xfffe) | (std::labs(i) > 32767 || w > 65535 ? 1 : 0);
    }
    // (It measures by itself all the time; what counts is the latest when it is read. So no step has to end for it.)
    bool lives(const View& v) override {
        const double dt = v.t1 - std::max(v.t0, s_.from);
        body_.warm(siemens_ * v.v(Plus, Minus) * v.v(Plus, Minus), v.t1 - v.t0);
        if (dt > 0.0 && s_.done < kNever) {
            s_.shunt += 0.5 * dt * (v.x0[v.row[Plus]] - v.x0[v.row[Minus]] + v.v(Plus, Minus));
            s_.bus += 0.5 * dt * (v.x0[v.row[Minus]] - v.x0[v.row[Gnd]] + v.v(Minus, Gnd)), s_.seconds += dt;
        }
        if (v.t1 < s_.done || s_.seconds <= 0.0) return false;
        const double most = 0.04 * (1 << ((s_.r[0] >> 11) & 3)), bus = (s_.r[0] & 0x2000) ? 32.0 : 16.0;
        const int    n = static_cast<int>(std::lround(std::clamp(s_.shunt / s_.seconds, -most, most) / 1e-5 + 0.5 * s_.noise.next()));
        const int    b = static_cast<int>(std::clamp(s_.bus / s_.seconds, 0.0, bus) / 0.004 + 0.5);
        s_.r[1] = n & 0xffff, s_.r[2] = (b << 3 | 2) & 0xffff, work();
        begin(v.t1);
        return false;
    }
    void more(Load& c) override { c.ohmic(shunt_, Plus, Minus, siemens_), c.ohmic(high_, Minus, Gnd, 1.0 / 3.2e5); }
    double siemens_ = 10.0;
    Body   body_;
    Quad   shunt_, high_;
};

// ---- MCP4725: an analogue output with 12 bits ------------------------------------------------------------------------------------------------------------------------------
struct DacState {
    int    code = 0x800, kept = 0x800, off = 0, keptOff = 0, count = 0, how = 0, high = 0, at = 0;
    double busy = 0.0;
};
class Dac12 : public Chip<DacState> {
    enum { Out = 4 };
public:
    explicit Dac12(const Part& p) : Chip(p, 2.5, 6.0) {}
    void plan(Plan& p) override { Gear::plan(p), up_ = p.pair(Out, Vcc), down_ = p.pair(Out, Gnd), by_ = p.quad(Out, Gnd, Vcc, Gnd); }
    int  first(const Part&) const override { return 0x60; }
    bool called(int address, bool, double) override { return s_.count = s_.at = 0, address == address_; }
    bool atOnce(size_t bytes) const override { return bytes <= 3; }  // one voltage at a time
    bool takes(int b, double t) override {
        if (t < s_.busy) return true;  // (while it stores, it pays no attention)
        if (s_.count == 0) {
            s_.how = b >> 5, s_.high = b;
            s_.count = 1;
        } else if (s_.how < 2) {  // two bytes at a time: the quick way
            s_.code = (s_.high & 15) << 8 | b, s_.off = (s_.high >> 4) & 3, s_.count = 0;
        } else if (s_.count == 1) {
            s_.high = (s_.high >> 1 & 3) << 8 | b, s_.count = 2;
        } else {
            s_.code = (s_.high & 0xff) << 4 | b >> 4, s_.off = s_.high >> 8, s_.count = 0;
            if (s_.how == 3) s_.kept = s_.code, s_.keptOff = s_.off, s_.busy = t + 0.025;
        }
        return true;
    }
    int gives(double t) override {
        const int n = s_.at++ % 5;
        return n == 0 ? (t < s_.busy ? 0x40 : 0xc0) | s_.off << 1 : n == 1 ? s_.code >> 4 : n == 2 ? (s_.code & 15) << 4 : n == 3 ? s_.keptOff << 5 | s_.kept >> 8 : s_.kept & 0xff;
    }
    double seen(Seen s) const override { return s == kLevel ? s_.code : 0.0; }
    std::string words() const override { return !awake_ ? std::string() : s_.off ? "off" : std::to_string(s_.code); }

private:
    void   wakes(double, bool on) override {
        const int kept = s_.kept, off = s_.keptOff;
        s_ = DacState{}, s_.kept = s_.code = kept, s_.keptOff = s_.off = off, on_ = on;
    }
    double draws() const override { return s_.off ? 1e-7 : 2.1e-4; }
    bool   lives(const View&) override {
        const int now = s_.off ? -s_.off : s_.code;
        return std::exchange(told_, now) != now;
    }
    void more(Load& c) override {
        if (!on_ || s_.off) return c.ohmic(down_, Out, Gnd, !on_ ? 1e-7 : s_.off == 1 ? 1e-3 : s_.off == 2 ? 1e-5 : 2e-6);
        // Its share of the supply, behind an ohm; no more than 15 mA.
        const double share = s_.code / 4096.0, e = share * c.v(Vcc, Gnd) - c.v(Out, Gnd);
        double       g;
        const double i = drives_.amps(c, e, 1.0, 0.015, g);
        c.f[Out] -= i, c.f[i > 0.0 ? Vcc : Gnd] += i;
        c.g[by_.ac] -= g * share, c.g[by_.ad] += g * share, c.g[down_.ac] += g, c.g[down_.ad] -= g;
        if (i > 0.0) c.g[supply_.ac] += g * share, c.g[supply_.ad] += g * (1.0 - share), c.g[up_.bc] -= g;
        else c.g[supply_.bc] += g * share, c.g[supply_.bd] += g * (1.0 - share), c.g[down_.bc] -= g;
    }
    bool on_ = false;
    int  told_ = 0;
    Firm drives_;
    Quad up_, down_, by_;
};

// ---- PCF8574: eight more pins --------------------------------------------------------------------------------------------------------------------------------------------------
struct ExpanderState {
    int  out = 0xff, seen = 0xff, asked = 0xff;
    bool calls = false;
};
class Expander : public Chip<ExpanderState> {
    enum { Int = 4, P0 };
public:
    explicit Expander(const Part& p) : Chip(p, 2.3, 6.5) {}
    void plan(Plan& p) override {
        Gear::plan(p), int_ = p.pair(Int, Gnd);
        for (int k = 0; k < 8; ++k) up_[k] = p.pair(P0 + k, Vcc), down_[k] = p.pair(P0 + k, Gnd);
    }
    int  first(const Part& p) const override { return p.get("type") > 0.5 ? 0x38 : 0x20; }
    bool atOnce(size_t bytes) const override { return bytes <= 1; }  // each one changes its pins
    bool called(int address, bool, double) override { return address == address_; }
    bool takes(int byte, double) override { return s_.out = byte, s_.asked = s_.seen, s_.calls = false, true; }
    int  gives(double) override { return s_.asked = s_.seen, s_.calls = false, s_.seen; }
    double seen(Seen s) const override { return s == kLevel ? s_.seen : 0.0; }

private:
    void   wakes(double, bool) override { s_ = ExpanderState{}; }
    double draws() const override { return 4e-5; }
    double notices(const View& v) override {
        double t = kNever;
        for (int k = 0; k < 8; ++k) t = std::min(t, v.passes(P0 + k, Gnd, ((s_.seen >> k) & 1 ? 0.4 : 0.6) * std::max(1.0, volts_), ((s_.seen >> k) & 1) == 0));
        return t;
    }
    bool lives(const View& v) override {
        const int  was  = s_.out;
        const bool said = s_.calls;
        s_.seen = 0;
        for (int k = 0; k < 8; ++k)
            if (v.v(P0 + k, Gnd) > 0.5 * std::max(1.0, volts_)) s_.seen |= 1 << k;
        if (s_.seen != s_.asked) s_.calls = true;
        if (s_.seen == s_.asked) s_.calls = false;
        return std::exchange(told_, was) != was || said != s_.calls;
    }
    void more(Load& c) override {
        c.ohmic(int_, Int, Gnd, 1e-8);
        if (s_.calls) calls_.pull(c, int_, Int, Gnd, 60.0, 0.01);
        for (int k = 0; k < 8; ++k) {
            const int p = P0 + k;
            c.ohmic(down_[k], p, Gnd, 1e-8), c.charge(p, Gnd, 8e-12 * c.v(p, Gnd)), c.capacity(down_[k], 8e-12);
            if (!awake_ || ((s_.out >> k) & 1)) {  // high: only a tenth of a milliamp holds it up, so that it can be an input too
                pins_[k].pull(c, up_[k], Vcc, p, 3000.0, 1e-4);
            } else {
                pins_[k].pull(c, down_[k], p, Gnd, 25.0, 0.05);
            }
        }
    }
    int  told_ = 0xff;
    Firm calls_, pins_[8];
    Quad int_, up_[8], down_[8];
};

// ---- PCA9685: sixteen pulses, for servos or LEDs ---------------------------------------------------------------------------------------------------------------------------------------
struct PulsesState {
    Row           row;
    unsigned char r[256] = {}, next[64] = {}, now[64] = {};  // registers 06 to 45 as they are to come, and as the outputs follow them
    double        from = 0.0;          // where its periods begin
    int           counts = 0, high = 0;  // which outputs have their pulse now, and which are high
    PulsesState() {
        r[0] = 0x11, r[1] = 0x04, r[2] = 0xe2, r[3] = 0xe4, r[4] = 0xe8, r[5] = 0xe0, r[0xfe] = 0x1e;
        for (int k = 0; k < 16; ++k) r[9 + 4 * k] = next[3 + 4 * k] = now[3 + 4 * k] = 0x10;
    }
};
class Servos16 : public Chip<PulsesState> {
    enum { Oe = 4, Vplus, O0 };
public:
    explicit Servos16(const Part& p) : Chip(p, 2.3, 6.0) {}
    void plan(Plan& p) override {
        Gear::plan(p), oe_ = p.pair(Oe, Gnd), plus_ = p.pair(Vplus, Gnd);
        for (int k = 0; k < 16; ++k) up_[k] = p.pair(O0 + k, Vcc), down_[k] = p.pair(O0 + k, Gnd);
    }
    int  first(const Part&) const override { return 0x40; }
    bool answers(int address, bool reads) const override { return address == address_ || (address == 0x70 && (s_.r[0] & 1) && !reads); }
    bool called(int address, bool reads, double) override { return s_.row.fresh = !reads, answers(address, reads); }
    bool atOnce(size_t bytes) const override { return bytes <= 64; }  // (its outputs change)
    bool takes(int byte, double t) override {
        if (s_.row.fresh) return s_.row.at = byte, s_.row.fresh = false, true;
        const int r = s_.row.at;
        if (s_.r[0] & 0x20) s_.row.at = r == 0x45 ? 0 : (r + 1) & 0xff;
        if (r >= 0xfa && r <= 0xfd) {
            for (int k = 0; k < 16; ++k) s_.r[6 + 4 * k + r - 0xfa] = static_cast<unsigned char>(byte);
            if (r == 0xfd && (s_.r[1] & 8)) carry();
        } else if (r >= 0x06 && r <= 0x45) {
            s_.r[r] = static_cast<unsigned char>(byte);
            if ((r & 3) == 1 && (s_.r[1] & 8)) carry();
        } else if (r == 0xfe) {
            if (s_.r[0] & 0x10) s_.r[r] = static_cast<unsigned char>(std::max(3, byte));  // (only while it sleeps)
        } else if (r == 0) {
            if ((s_.r[0] & 0x10) && !(byte & 0x10)) s_.from = t;
            s_.r[0] = static_cast<unsigned char>(byte & 0x7f);
        } else {
            s_.r[r] = static_cast<unsigned char>(byte);
        }
        changed_ = true;
        return true;
    }
    // New numbers count when the message ends, all at once, or with every fourth byte if bit 3 of MODE2 says so. An output takes them at the
    // end of its low time, if it has one: no pulse has half a number, and none is cut short.
    void ends(double) override { carry(); }
    int  gives(double) override {
        const int r = s_.row.at;
        if (s_.r[0] & 0x20) s_.row.at = r == 0x45 ? 0 : (r + 1) & 0xff;
        return s_.r[r];
    }
    double share(int pin) const override {
        const int k = pin - O0;
        if (k < 0 || k > 15 || !awake_ || shut_) return 0.0;
        const int    a = on(k), b = off(k);
        const double x = (b & 4096) || (s_.r[0] & 0x10) ? 0.0 : (a & 4096) ? 1.0 : ((b - a) & 4095) / 4096.0;
        return (s_.r[1] & 0x10) ? 1.0 - x : x;
    }
    std::string words() const override { return !awake_ ? std::string() : (s_.r[0] & 0x10) ? "asleep" : showValue(1.0 / period(), "Hz", 3); }

private:
    double period() const { return 4096.0 * (s_.r[0xfe] + 1) / 25e6; }
    int    on(int k) const { return s_.now[4 * k] | (s_.now[1 + 4 * k] & 31) << 8; }
    int    off(int k) const { return s_.now[2 + 4 * k] | (s_.now[3 + 4 * k] & 31) << 8; }
    bool   rests(int k) const { return ((on(k) | off(k)) & 4096) || on(k) == off(k) || (s_.r[0] & 0x10); }
    void   carry() {
        std::memcpy(s_.next, s_.r + 6, sizeof s_.next);
        for (int k = 0; k < 16; ++k)
            if (rests(k)) std::memcpy(s_.now + 4 * k, s_.next + 4 * k, 4);
        changed_ = true;
    }
    void   wakes(double, bool) override { s_ = PulsesState{}, changed_ = true; }
    double draws() const override { return 6e-3; }
    bool   highAt(int k, double count) const {
        const int a = on(k), b = off(k);
        if ((b & 4096) || (s_.r[0] & 0x10)) return false;
        if (a & 4096) return true;
        return a <= b ? count >= a && count < b : count >= a || count < b;
    }
    double due() const override {
        if (s_.r[0] & 0x10) return kNever;
        const double p = period(), n = std::floor((now_ - s_.from) / p + 1e-9), at = (now_ - s_.from) / p - n;
        double       t = kNever;
        for (int k = 0; k < 16; ++k) {
            if (((on(k) | off(k)) & 4096) || on(k) == off(k)) continue;
            for (int c : {on(k), off(k)}) t = std::min(t, s_.from + (n + (c / 4096.0 > at + 1e-7 ? 0.0 : 1.0) + c / 4096.0) * p);
        }
        return t;
    }
    bool lives(const View& v) override {
        now_ = v.t1;
        const double x = (v.t1 - s_.from) / period(), count = (x - std::floor(x + 1e-9)) * 4096.0 + 4e-4;
        const int    was = s_.high;
        const bool   shut = high(v, Oe), wasShut = std::exchange(shut_, shut);
        const int    before = std::exchange(s_.counts, 0);
        for (int k = 0; k < 16; ++k) {
            bool h = highAt(k, count);
            if (h && !((before >> k) & 1) && std::memcmp(s_.now + 4 * k, s_.next + 4 * k, 4) != 0) std::memcpy(s_.now + 4 * k, s_.next + 4 * k, 4), h = highAt(k, count);
            if (h) s_.counts |= 1 << k;
        }
        s_.high = (s_.r[1] & 0x10) ? s_.counts ^ 0xffff : s_.counts;
        if (shut) s_.high = 0;
        return std::exchange(changed_, false) || s_.high != was || shut != wasShut;
    }
    void more(Load& c) override {
        c.ohmic(oe_, Oe, Gnd, 1e-4), c.ohmic(plus_, Vplus, Gnd, 1e-6), c.charge(Vplus, Gnd, 4.7e-4 * c.v(Vplus, Gnd)), c.capacity(plus_, 4.7e-4);
        for (int k = 0; k < 16; ++k) {
            const int  p = O0 + k;
            const bool h = awake_ && ((s_.high >> k) & 1);
            c.ohmic(up_[k], p, Vcc, h ? 1.0 / 260.0 : 1e-9);  // (220 ohms are on the board)
            c.ohmic(down_[k], p, Gnd, awake_ && !h ? 1.0 / 235.0 : 1e-9);
        }
    }
    double now_ = 0.0;
    bool   changed_ = false, shut_ = false;
    Quad   oe_, plus_, up_[16], down_[16];
};

// ---- AT24C256: 32 kilobytes that stay when the power goes -------------------------------------------------------------------------------------------------------------------------------------
struct MemoryState {
    std::vector<unsigned char> bytes = std::vector<unsigned char>(32768, 0xff);
    int                        at = 0, count = 0;
    std::vector<int>           page;  // what has come in and is not yet written
    double                     busy = -1.0;
};
class Memory : public Chip<MemoryState> {
public:
    explicit Memory(const Part& p) : Chip(p, 1.8, 6.0) {}
    int  first(const Part&) const override { return 0x50; }
    bool called(int address, bool reads, double t) override {
        if (address != address_ || t < s_.busy) return false;  // (it does not answer while it writes)
        if (!reads) s_.count = 0, s_.page.clear();
        return true;
    }
    bool takes(int byte, double) override {
        if (s_.count < 2) s_.at = s_.count++ == 0 ? byte << 8 & 0x7f00 : s_.at | byte;
        else s_.page.push_back(byte);
        return true;
    }
    int gives(double) override {
        const int b = s_.bytes[static_cast<size_t>(s_.at & 0x7fff)];
        s_.at = (s_.at + 1) & 0x7fff;
        return b;
    }
    void ends(double t) override {
        if (s_.page.empty()) return;
        for (int b : s_.page) s_.bytes[static_cast<size_t>(s_.at & 0x7fff)] = static_cast<unsigned char>(b), s_.at = (s_.at & ~63) | ((s_.at + 1) & 63);  // (within a page of 64)
        s_.page.clear();
        s_.busy = t + 0.004;
    }

private:
    void   wakes(double, bool) override { s_.busy = -1.0, s_.page.clear(), s_.count = s_.at = 0; }
    double draws() const override { return 1e-3; }
};

}  // namespace

int addressOf(const Device* d) {
    const Listener* l = dynamic_cast<const Listener*>(d);
    for (int a = 3; l && a < 0x78; ++a)
        if (l->answers(a, false)) return a;
    return -1;
}
std::string addressText(int address) {
    char t[8];
    std::snprintf(t, sizeof t, "0x%02X", address & 0x7f);
    return t;
}

int settingFor(const Part& p, int address) {
    const int f = onTwoWires(p.is) ? p.kind().field("address") : -1;
    if (f < 0) return -1;
    const std::string choices = p.kind().fields[static_cast<size_t>(f)].choices;
    Part              q       = p;
    for (int k = 0; k <= static_cast<int>(std::count(choices.begin(), choices.end(), '|')); ++k) {
        q.put("address", k);
        const std::unique_ptr<Device> d = makeModule(q);
        d->set(q);
        if (addressOf(d.get()) == address) return k;
    }
    return -1;
}
double leastVolts(const Device* d) {
    const Powered* g = dynamic_cast<const Powered*>(d);
    return g ? g->least() : 0.0;
}

// So many of a module's pins, the first ones, must be connected.
static int vitalPins(Is is) {
    switch (is) {
        case Is::Gps: case Is::Damp: case Is::Dallas: case Is::Strip: case Is::Ring: case Is::Square: return 3;
        case Is::Matrix: case Is::Banner: case Is::Digits8: return 5;
        case Is::Tft: return 6;
        case Is::Pendulum: return 11;
        default: return 4;
    }
}
bool spare(const Part& p, int pin) {
    const std::string name = p.kind().pins[static_cast<size_t>(pin)].name;
    switch (p.is) {
        case Is::Keypad: return p.get("kind") > 0.5 && name == "C4";
        case Is::Encoder: return name == "SW" || name == "+";
        case Is::Joystick: return name != "GND" && name != "+5V";
        case Is::A4988: return name == "ENABLE" || name.compare(0, 2, "MS") == 0 || pin == 15;
        case Is::Pir: case Is::GearStepper: case Is::Uln2003: case Is::Stepper: return false;
        default: return isModule(p.is) && pin >= vitalPins(p.is);
    }
}

std::unique_ptr<Device> makeModule(const Part& p) {
    switch (p.is) {
        case Is::Oled: return std::make_unique<Oled>(p);
        case Is::TextLcd: return std::make_unique<TextLcd>(p);
        case Is::Climate: return std::make_unique<Climate>(p);
        case Is::Motion: return std::make_unique<Motion>(p);
        case Is::Lux: return std::make_unique<Lux>(p);
        case Is::Clock: return std::make_unique<Clock>(p);
        case Is::Volts16: return std::make_unique<Volts16>(p);
        case Is::Power: return std::make_unique<Power>(p);
        case Is::Dac12: return std::make_unique<Dac12>(p);
        case Is::Expander: return std::make_unique<Expander>(p);
        case Is::Servos16: return std::make_unique<Servos16>(p);
        case Is::Memory: return std::make_unique<Memory>(p);
        default: return makeSignal(p);
    }
}

}  // namespace ckt
