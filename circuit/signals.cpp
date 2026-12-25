// =============================================================================
//  circuit/signals.cpp  -  modules that are not on an I²C bus
// =============================================================================
//  A GPS receiver that speaks over a serial port; displays that take in their bits
//  with a clock, as SPI does; lights and sensors that have only one wire for their
//  data, where the length of a pulse says what it means. Like the chips of
//  modules.cpp each sees nothing but the voltages at its pins, and follows its data
//  sheet from there: too short a pulse, a clock the wrong way round or a wrong
//  command have the effect here that they have on a table.
//
//  Where the numbers come from: u-blox (NEO-6), Maxim (MAX7219, DS18B20), Titan
//  Micro (TM1637), Sitronix (ST7735S), WorldSemi (WS2812B), Aosong (DHT22, DHT11).
// =============================================================================
#include "kit.hpp"
#include "modules.hpp"

#include <array>
#include <cstdio>
#include <deque>

namespace ckt {

namespace {

// ---- What they have in common: inputs that tell high from low, and outputs --------------------------------------------------------
class Kit : public Powered {
public:
    // rail: the voltage that its logic works with, if the board makes one of its own.
    Kit(const Part& p, double least, double most, double rail = 1e3) : Powered(p, least, most), rail_(rail) {}
    void   set(const Part&) override {}
    double answered() const override { return told; }
    void   plan(Plan& p) override {
        planSupply(p);
        for (In& i : ins_) i.up = p.pair(i.pin, Vcc), i.down = p.pair(i.pin, Gnd);
        for (Out& o : outs_) o.up = p.quad(o.pin, Vcc, o.pin, Gnd), o.down = p.pair(o.pin, Gnd);
    }
    void load(Load& c) override {
        loadSupply(c);
        for (const In& i : ins_) {
            if (i.pull > 0.0) c.ohmic(i.up, i.pin, Vcc, 1.0 / i.pull);
            c.ohmic(i.down, i.pin, Gnd, 1e-8), c.charge(i.pin, Gnd, i.farads * c.v(i.pin, Gnd)), c.capacity(i.down, i.farads);
        }
        for (Out& o : outs_) {
            if (!awake_ || o.now == Open) {
                c.ohmic(o.down, o.pin, Gnd, 1e-9);
            } else if (o.now == Low) {
                o.firm.pull(c, o.down, o.pin, Gnd, o.ohms, 0.03);
            } else {
                double       siemens;
                const double i = o.firm.amps(c, c.v(o.pin, Gnd) - logic(), o.ohms, 0.03, siemens);
                c.current(o.pin, Vcc, i), c.slope(o.up, siemens);
            }
        }
        more(c);
    }
    double nextBreak(double) const override { return awake_ ? due() : kNever; }
    double crossing(const View& v) override {
        double t = kNever;
        for (const In& i : ins_)
            if (awake_) t = std::min(t, notices(v, i.pin, Gnd, i.high, i.rises * logic(), i.falls * logic()));
        return t;
    }
    bool accept(const View& v, const double* amps) override {
        const bool turned = fed(v, amps);
        if (awake_) {
            for (size_t k = 0; k < ins_.size(); ++k) {
                In&        i   = ins_[k];
                const bool now = v.v(i.pin, Gnd) > (turned ? 0.5 : i.high ? i.falls : i.rises) * logic();
                if (std::exchange(i.high, now) != now && !turned) changed(static_cast<int>(k), now, v.t1);
            }
            lives(v);
        }
        const bool jump = std::exchange(jumps_, false);
        return hungry() || jump || turned;
    }
    bool digital(int pin) const override {
        return std::any_of(ins_.begin(), ins_.end(), [pin](const In& i) { return i.pin == pin; }) || std::any_of(outs_.begin(), outs_.end(), [pin](const Out& o) { return o.pin == pin; });
    }
    bool atOnce(size_t) const override { return !passesOn_; }
    void wired(const std::vector<char>& used) override {
        passesOn_ = false;
        for (const Out& o : outs_) passesOn_ = passesOn_ || (o.onward && used[static_cast<size_t>(o.pin)]);
    }
    void inherit(const Device& d) override {
        Powered::inherit(d);
        const Kit& o = static_cast<const Kit&>(d);
        for (size_t k = 0; k < ins_.size(); ++k) ins_[k].high = o.ins_[k].high;
        for (size_t k = 0; k < outs_.size(); ++k) outs_[k].now = o.outs_[k].now;
    }

protected:
    enum State { Open, Low, High };
    struct In {
        int    pin;
        double rises, falls;  // where it changes, in parts of its logic's voltage
        double pull;          // Ω from it to the supply; 0: none
        double farads;
        bool   high = true;
        Quad   up{}, down{};
    };
    struct Out {
        int    pin;
        double ohms;
        bool   onward;        // it hands on what the module does not need itself
        State  now = Open;
        Quad   up{}, down{};
        Firm   firm{};
    };
    int in(const Part& p, const char* name, double rises = 0.6, double falls = 0.4, double pull = 0.0, double farads = 1.5e-11) {
        ins_.push_back({p.kind().pin(name), rises, falls, pull, farads});
        return static_cast<int>(ins_.size()) - 1;
    }
    int out(const Part& p, const char* name, double ohms = 60.0, bool onward = false) {
        outs_.push_back({p.kind().pin(name), ohms, onward});
        return static_cast<int>(outs_.size()) - 1;
    }
    bool   high(int input) const { return ins_[static_cast<size_t>(input)].high; }
    void   put(int output, State s) {
        State& now = outs_[static_cast<size_t>(output)].now;
        jumps_     = jumps_ || now != s;
        now        = s;
    }
    double logic() const { return std::clamp(volts_, 1.0, rail_); }

    virtual void   changed(int input, bool nowHigh, double t) { (void)input, (void)nowHigh, (void)t; }
    virtual void   lives(const View&) {}
    virtual double due() const { return kNever; }
    virtual void   more(Load&) {}

    std::vector<In>  ins_;
    std::vector<Out> outs_;
    double           rail_;
    bool             jumps_ = false, passesOn_ = false;
};
template <class State_>
class Signal : public Kit {
public:
    using Kit::Kit;
    void inherit(const Device& d) override { Kit::inherit(d), s_ = static_cast<const Signal&>(d).s_; }

protected:
    State_ s_;
};

std::string printed(const char* format, double x) {
    char t[64];
    std::snprintf(t, sizeof t, format, x);
    return t;
}

// ---- NEO-6M: where it is, and the time, once a second as text -----------------------------------------------------------------------
struct GpsState {
    Noisy              noise;
    double             since = 0.0, next = 0.0;           // when it was switched on; when it speaks again
    double             east = 0.0, north = 0.0;           // m from the place where it began
    double             wrong[3] = {};                     // m: how far off it is just now
    std::deque<double> edges;
    int                used = 0;                          // satellites; 0: it does not know yet where it is
};
class Gps : public Signal<GpsState> {
public:
    explicit Gps(const Part& p) : Signal(p, 2.7, 6.0, 3.3), tx_(out(p, "TX", 50.0)) { in(p, "RX"); }
    void set(const Part& p) override {
        static const double kBauds[] = {9600.0, 4800.0, 38400.0, 115200.0};
        lat_ = p.get("latitude"), lon_ = p.get("longitude"), up_ = p.get("altitude"), speed_ = p.get("speed") / 3.6, course_ = p.get("course") * kPi / 180.0;
        there_ = static_cast<int>(p.get("satellites")), search_ = p.get("search"), baud_ = kBauds[std::clamp(static_cast<int>(p.get("baud")), 0, 3)];
    }
    std::string words() const override {
        if (!awake_ || s_.used == 0) return {};  // (it looks for satellites)
        return printed("%.5f, ", lat()) + printed("%.5f, ", lon()) + std::to_string(s_.used) + " satellites";
    }

private:
    double lat() const { return std::clamp(lat_ + (s_.north + s_.wrong[1]) / 111320.0, -90.0, 90.0); }
    double lon() const {
        const double x = lon_ + (s_.east + s_.wrong[0]) / (111320.0 * std::max(0.01, std::cos(lat_ * kPi / 180.0)));
        return x - 360.0 * std::floor((x + 180.0) / 360.0);
    }
    void   wakes(double t, bool) override { s_ = GpsState{}, s_.since = t, s_.next = std::floor(t + 0.5) + 1.05, put(tx_, High); }
    double draws() const override { return s_.used ? 0.039 : 0.047; }
    double due() const override { return s_.edges.empty() ? s_.next : std::min(s_.next, s_.edges.front()); }
    void   lives(const View& v) override {
        s_.east += speed_ * std::sin(course_) * (v.t1 - v.t0), s_.north += speed_ * std::cos(course_) * (v.t1 - v.t0);
        turns(v.t1);
        if (v.t1 + 1e-12 < s_.next) return;
        const double heard = v.t1 - s_.since;
        s_.used            = heard >= search_ && there_ >= 3 ? there_ : 0;
        for (double& w : s_.wrong) w = 0.96 * w + 0.28 * s_.noise.next() * 1.7 * hdop();
        std::vector<double> edges;
        serialEdges(tells(std::floor(v.t1), heard > 0.5 * search_ && there_ > 0), baud_, 0x108, v.t1, edges);
        if (s_.edges.empty()) s_.edges.assign(edges.begin(), edges.end()), told = v.t1;  // (at 4800 baud a second may be too short for all of it)
        s_.next = std::floor(v.t1) + 1.05;
        turns(v.t1);  // (the first of them is due at once: nobody would wake it for what is not to come any more)
    }
    void turns(double t) {
        for (; !s_.edges.empty() && s_.edges.front() <= t + 1e-13; s_.edges.pop_front()) put(tx_, outs_[static_cast<size_t>(tx_)].now == High ? Low : High);
    }
    double      hdop() const { return 0.7 + 3.2 / (std::max(3, there_) - 2.2); }
    std::string tells(double t, bool time) {
        const bool        fix = s_.used > 0;
        const long long   now = kNoon + static_cast<long long>(t), day = now / 86400, s = now % 86400;
        int               y, m, d;
        dateOf(day, y, m, d);
        char              b[128];
        std::snprintf(b, sizeof b, "%02d%02d%02d.00", static_cast<int>(s / 3600), static_cast<int>(s / 60 % 60), static_cast<int>(s % 60));
        const std::string clock = time ? b : "", kinds = fix ? "A" : "N";
        std::snprintf(b, sizeof b, "%02d%02d%02d", d, m, y % 100);
        const std::string date = time ? b : "";
        // 4851.50223,N,00217.66886,E
        auto angle = [&](double x, int digits, const char* way) {
            const long long k = std::llround(std::fabs(x) * 6e6);  // in hundred thousandths of a minute
            std::snprintf(b, sizeof b, "%0*d%02d.%05d,%c", digits, static_cast<int>(k / 6000000), static_cast<int>(k / 100000 % 60), static_cast<int>(k % 100000), way[x < 0.0]);
            return std::string(b);
        };
        const std::string place = fix ? angle(lat(), 2, "NS") + "," + angle(lon(), 3, "EW") : ",,,";
        const double      quick = std::fabs(speed_) + 0.012 + 0.01 * s_.noise.next(), way = course_ * 180.0 / kPi;
        const std::string course = fix && quick > 0.3 ? printed("%.2f", way < 0.0 ? way + 360.0 : way) : "";
        const std::string knots = fix ? printed("%.3f", std::fabs(quick) * 3600.0 / 1852.0) : "";
        std::string       all;
        auto say = [&all](const std::string& body) {
            int sum = 0;
            for (char c : body) sum ^= static_cast<unsigned char>(c);
            char tail[8];
            std::snprintf(tail, sizeof tail, "*%02X\r\n", sum);
            all += "$" + body + tail;
        };
        say("GPRMC," + clock + "," + (fix ? "A" : "V") + "," + place + "," + knots + "," + course + "," + date + ",,," + kinds);
        say("GPVTG," + course + (fix ? ",T,,M," + knots + ",N," + printed("%.3f", std::fabs(quick) * 3.6) + ",K," : ",,,,,,,,") + kinds);
        std::snprintf(b, sizeof b, "%02d,", s_.used);
        say("GPGGA," + clock + "," + place + "," + (fix ? "1," : "0,") + b + (fix ? printed("%.2f,", hdop()) + printed("%.1f", up_ + 1.6 * s_.wrong[2]) + ",M,47.0,M,," : "99.99,,,,,,"));
        static const int kNames[] = {2, 5, 7, 8, 13, 15, 18, 20, 24, 27, 29, 30, 9, 11};
        std::string      which;
        for (int k = 0; k < 12; ++k) {
            if (k < s_.used) std::snprintf(b, sizeof b, "%02d,", kNames[k]);
            which += k < s_.used ? b : ",";
        }
        say("GPGSA,A," + std::string(fix ? s_.used > 3 ? "3," : "2," : "1,") + which + (fix ? printed("%.2f,", 1.7 * hdop()) + printed("%.2f,", hdop()) + printed("%.2f", 1.37 * hdop()) : "99.99,99.99,99.99"));
        const int seen = there_ ? std::min(14, there_ + 2) : 0, parts = std::max(1, (seen + 3) / 4);
        for (int k = 0; k < parts; ++k) {
            std::snprintf(b, sizeof b, "GPGSV,%d,%d,%02d", parts, k + 1, seen);
            std::string line = b;
            for (int i = 4 * k; i < std::min(seen, 4 * k + 4); ++i) {
                std::snprintf(b, sizeof b, ",%02d,%02d,%03d,%02d", kNames[i], 12 + i * 37 % 74, (i * 83 + 20) % 360, 22 + i * 13 % 24);
                line += b;
            }
            say(line);
        }
        say("GPGLL," + place + "," + clock + "," + (fix ? "A" : "V") + "," + kinds);
        return all;
    }
    int    tx_, there_ = 8;
    double lat_ = 0.0, lon_ = 0.0, up_ = 0.0, speed_ = 0.0, course_ = 0.0, search_ = 2.0, baud_ = 9600.0;
};

// ---- Digits of seven segments ------------------------------------------------------------------------------------------------------------
// a is the one at the top, b to f follow clockwise, g is in the middle, then the dot: bits 0 to 7.
std::string digitOf(int segments) {
    static const char* const kSigns  = "0123456789AbCdEFHLPUnortyJqcu- _=";
    static const int         kBits[] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f, 0x77, 0x7c, 0x39, 0x5e, 0x79, 0x71, 0x76, 0x38, 0x73, 0x3e, 0x54, 0x5c, 0x50, 0x78, 0x6e, 0x1e, 0x67, 0x58, 0x1c, 0x40, 0x00, 0x08, 0x48};
    for (int k = 0; kSigns[k]; ++k)
        if (kBits[k] == (segments & 0x7f)) return std::string(1, kSigns[k]);
    return (segments & 0x7f) == 0x63 ? "\xC2\xB0" : "?";  // (the degree sign)
}

// ---- MAX7219: 64 LEDs, as a square or as eight digits. Several in a row pass on what they do not keep. -----------------------------------------
struct MatrixState {
    std::vector<int> shift;                          // of each chip: 16 bits
    std::vector<std::array<unsigned char, 16>> r;    // its registers
    int              bits = 0, byte = 0;             // since its chip select went down
    Screen           screen;
    bool             stale = true;
};
class Matrix : public Signal<MatrixState> {
public:
    explicit Matrix(const Part& p) : Signal(p, 3.8, 6.0), chips_(p.is == Is::Banner ? 4 : 1), digits_(p.is == Is::Digits8) {
        // (The data sheet promises 1 from 3.5 V on; what is sold changes at about half its supply.)
        cs_ = in(p, "CS", 0.5, 0.35), din_ = in(p, "DIN", 0.5, 0.35), clk_ = in(p, "CLK", 0.5, 0.35), dout_ = out(p, "DOUT", 80.0, true);
        clear();
    }
    char speaks() const override { return 'S'; }
    bool chosen() const override { return !high(cs_); }
    bool shifts() const override { return awake_; }  // (what is in its register when CS rises counts)
    int  swaps(int byte, double) override {
        for (int k = 7; k >= 0; --k) push((byte >> k & 1) != 0);
        s_.bits += 8;
        return 0xff;
    }
    std::string puzzled() const override {
        return !high(cs_) && s_.bits > 16 * (chips_ + 8) ? "CS stays low, and what comes in only counts when it rises. It has to lead to the pin that the program names." : "";
    }
    const Screen* screen() const override { return const_cast<Matrix*>(this)->draw(), &s_.screen; }
    double        seen(Seen s) const override { return s == kGlow ? (awake_ && (s_.r[0][12] & 1) ? 1.0 : 0.0) : Kit::seen(s); }

private:
    void clear() {
        const Screen was = s_.screen;
        s_               = MatrixState{};
        s_.screen        = was;
        s_.shift.assign(static_cast<size_t>(chips_), 0), s_.r.assign(static_cast<size_t>(chips_), {});
        s_.screen.w = digits_ ? 8 : 8 * chips_, s_.screen.h = digits_ ? 1 : 8;
        s_.screen.dots.assign(static_cast<size_t>(s_.screen.w * s_.screen.h), 0);
    }
    void   wakes(double, bool) override { clear(), put(dout_, Low); }
    double draws() const override {
        double all = 0.0;
        for (const auto& r : s_.r) {
            if (!(r[12] & 1) && !(r[15] & 1)) {
                all += 1.5e-4;
                continue;
            }
            int lit = 0;
            for (int d = 0; d < 8; ++d)
                if ((r[15] & 1) || d <= (r[11] & 7))
                    for (int s = segments(r, d); s; s &= s - 1) ++lit;
            all += 8e-3 + 0.32 * ((r[15] & 1) ? 31.0 / 32.0 : (2 * (r[10] & 15) + 1) / 32.0) * lit / 64.0;
        }
        return all;
    }
    // What the chip makes of one of its eight registers for digits: bit 7 is the dot, then a to g.
    static int segments(const std::array<unsigned char, 16>& r, int d) {
        static const int kFont[] = {0x7e, 0x30, 0x6d, 0x79, 0x33, 0x5b, 0x5f, 0x70, 0x7f, 0x7b, 0x01, 0x4f, 0x37, 0x0e, 0x67, 0x00};
        const int        x = r[static_cast<size_t>(d + 1)];
        return (r[15] & 1) ? 0xff : (r[9] >> d & 1) ? kFont[x & 15] | (x & 0x80) : x;
    }
    void push(bool bit) {
        for (size_t k = s_.shift.size(); k-- > 1;) s_.shift[k] = (s_.shift[k] << 1 | (s_.shift[k - 1] >> 15 & 1)) & 0xffff;
        s_.shift[0] = (s_.shift[0] << 1 | (bit ? 1 : 0)) & 0xffff;
    }
    void changed(int input, bool up, double t) override {
        if (input == clk_ && up) {
            const bool bit = high(din_);
            push(bit);
            s_.byte = (s_.byte << 1 | (bit ? 1 : 0)) & 0xff;
            if (++s_.bits % 8 == 0 && hub_ && !high(cs_)) hub_->note(this, t, s_.byte);
        } else if (input == clk_) {
            put(dout_, (s_.shift.back() >> 15 & 1) ? High : Low);
        } else if (input == cs_ && up) {
            for (size_t k = 0; k < s_.shift.size(); ++k) s_.r[k][static_cast<size_t>(s_.shift[k] >> 8 & 15)] = static_cast<unsigned char>(s_.shift[k] & 255);
            s_.stale = true;
        } else if (input == cs_) {
            s_.bits = s_.byte = 0;
        }
    }
    void draw() {
        if (!s_.stale) return;
        s_.stale = false;
        Screen& p = s_.screen;
        p.words.clear(), p.back = 0.0;
        for (int k = 0; k < chips_; ++k) {
            const auto& r    = s_.r[static_cast<size_t>(k)];
            const bool  test = (r[15] & 1) != 0, on = awake_ && (test || (r[12] & 1));
            const int   glow = on ? 165 + 90 * (test ? 15 : r[10] & 15) / 15 : 0;
            p.back = std::max(p.back, glow / 255.0);
            for (int d = 0; d < 8; ++d) {
                const int bits = on && (test || d <= (r[11] & 7)) ? segments(r, d) : 0;
                if (digits_) {  // (in the order of the others: a is bit 0, the dot bit 7)
                    int s = bits & 0x80;
                    for (int q = 0; q < 7; ++q) s |= (bits >> (6 - q) & 1) << q;
                    p.dots[static_cast<size_t>(7 - d)] = static_cast<std::uint32_t>(s);
                    continue;
                }
                // The first chip behind DIN is the one on the right; the highest bit is its left column.
                for (int x = 0; x < 8; ++x) p.dots[static_cast<size_t>(d * p.w + (chips_ - 1 - k) * 8 + x)] = (bits >> (7 - x) & 1) ? static_cast<std::uint32_t>(glow) : 0u;
            }
        }
        if (digits_)
            for (std::uint32_t s : p.dots) p.words += digitOf(static_cast<int>(s)), p.words += (s & 0x80) ? "." : "";
        p.renew();
    }
    int  chips_, cs_ = 0, din_ = 0, clk_ = 0, dout_ = 0;
    bool digits_;
};

// ---- TM1637: four digits. Two wires that look like I²C, but no address, and the lowest bit comes first. ---------------------------------------------------
struct DigitsState {
    int    count = 0, byte = 0, at = 0, control = 0;
    bool   busy = false, first = true, pulls = false, stays = false;  // the address does not count up by itself
    int    ram[6] = {};
    Screen screen;
};
class Digits4 : public Signal<DigitsState> {
public:
    explicit Digits4(const Part& p) : Signal(p, 3.0, 6.0) {
        clk_ = in(p, "CLK", 0.6, 0.35, 1e4, 1e-10), dio_ = in(p, "DIO", 0.6, 0.35, 1e4, 1e-10), pull_ = out(p, "DIO");
        s_.screen.w = 4, s_.screen.h = 1, s_.screen.dots.assign(4, 0);
    }
    const Screen* screen() const override { return &s_.screen; }
    double        seen(Seen s) const override { return s == kGlow ? (awake_ && (s_.control & 8) ? 1.0 : 0.0) : Kit::seen(s); }

private:
    void wakes(double, bool) override {
        const Screen was = s_.screen;
        s_ = DigitsState{}, s_.screen = was;
        put(pull_, Open), draw();
    }
    double draws() const override {
        int lit = 0;
        for (int k = 0; k < 4 && (s_.control & 8); ++k)
            for (int s = s_.ram[k]; s; s &= s - 1) ++lit;
        return 1e-3 + 2.5e-3 * lit * duty();
    }
    double duty() const {
        static const double kDuty[] = {1.0, 2.0, 4.0, 10.0, 11.0, 12.0, 13.0, 14.0};
        return kDuty[s_.control & 7] / 16.0;
    }
    void changed(int input, bool up, double t) override {
        if (input == dio_) {
            if (!high(clk_) || s_.pulls) return;
            s_.busy = !up, s_.first = true, s_.count = s_.byte = 0;  // it falls while the clock is high: a beginning; it rises: an end
            return;
        }
        if (!s_.busy) return;
        if (up) {
            if (s_.count < 8) s_.byte |= (high(dio_) ? 1 : 0) << s_.count;
            ++s_.count;
        } else if (s_.count == 8) {
            take(s_.byte), put(pull_, Low), s_.pulls = true;
            if (hub_) hub_->note(this, t, s_.byte);
        } else if (s_.count >= 9) {
            put(pull_, Open), s_.pulls = false, s_.count = s_.byte = 0;
        }
    }
    void take(int b) {
        if (!std::exchange(s_.first, false)) {
            if (s_.at < 6) s_.ram[s_.at] = b;
            if (!s_.stays) ++s_.at;
        } else if ((b & 0xc0) == 0x40) {
            s_.stays = (b & 4) != 0;
        } else if ((b & 0xc0) == 0xc0) {
            s_.at = b & 15;  // (from 6 on there is nothing)
        } else if ((b & 0xc0) == 0x80) {
            s_.control = b & 15;
        }
        draw();
    }
    void draw() {
        Screen& p = s_.screen;
        p.back    = awake_ && (s_.control & 8) ? 0.45 + 0.55 * duty() / 0.875 : 0.0;
        p.words.clear();
        for (int k = 0; k < 4; ++k) {
            const int s = p.back > 0.0 ? s_.ram[k] : 0;
            p.dots[static_cast<size_t>(k)] = static_cast<std::uint32_t>(s);
            p.words += digitOf(s);
            if (k == 1 && (s & 0x80)) p.words += ':';
        }
        p.renew();
    }
    int clk_ = 0, dio_ = 0, pull_ = 0;
};

// ---- ST7735: 128 x 160 dots in 65,536 colours --------------------------------------------------------------------------------------------------------
struct TftState {
    std::vector<std::uint32_t> ram;
    FourWire         port;
    int              command = 0, parts = 0;         // what the data that come now belong to, and how many there were
    int              x0 = 0, x1 = 0, y0 = 0, y1 = 0, x = 0, y = 0, held = 0, format = 6, turned = 0;
    bool             awake = false, on = false, inverted = false;
    double           busy = 0.0;
    Screen           screen;
    bool             stale = true;
};
class Tft : public Signal<TftState> {
public:
    explicit Tft(const Part& p) : Signal(p, 2.8, 6.0) {
        cs_ = in(p, "CS", 0.55, 0.35, 1e5), dc_ = in(p, "DC", 0.55, 0.35), din_ = in(p, "MOSI", 0.55, 0.35), res_ = in(p, "RES", 0.55, 0.35, 1e4), light_ = in(p, "BL", 0.55, 0.35, 1e4), clk_ = in(p, "SCK", 0.55, 0.35);
        rail_ = 3.3;
        s_.screen.w = 128, s_.screen.h = 160, s_.screen.colour = true, s_.screen.dots.assign(128 * 160, 0);
        wakes(0.0, false);
    }
    void set(const Part& p) override {
        const bool was = std::exchange(green_, p.get("tab") > 0.5);
        if (was != green_ || s_.ram.empty()) scramble(), s_.stale = true;
    }
    char speaks() const override { return 'S'; }
    bool chosen() const override { return !high(cs_); }
    int  swaps(int byte, double t) override {
        if (t < s_.busy || !high(res_)) return 0xff;
        high(dc_) ? data(byte) : obey(byte, t);
        return 0xff;
    }
    std::string puzzled() const override {
        if (!high(res_)) return "RES is low, and so it stays asleep. It has to be high, or to lead to the pin that the program names.";
        return s_.awake && s_.on && !high(light_) ? "Its light is off, and so nobody sees the picture: BL has to be high." : "";
    }
    const Screen* screen() const override { return const_cast<Tft*>(this)->draw(), &s_.screen; }
    double        seen(Seen s) const override { return s == kGlow ? (awake_ && high(light_) ? 1.0 : 0.0) : Kit::seen(s); }

private:
    int  wide() const { return green_ ? 132 : 128; }
    int  tall() const { return green_ ? 162 : 160; }
    void scramble() {  // (what is in its memory before a program has written there)
        Noisy n;
        s_.ram.assign(static_cast<size_t>(wide() * tall()), 0);
        for (std::uint32_t& d : s_.ram) n.next(), d = n.x & 0xffffff;
    }
    void wakes(double t, bool) override { scramble(), reset(t), s_.port.reset(); }
    void reset(double t) {
        s_.command = s_.parts = 0, s_.x0 = s_.y0 = s_.x = s_.y = 0, s_.x1 = wide() - 1, s_.y1 = tall() - 1;
        s_.format = 6, s_.turned = 0, s_.awake = s_.on = s_.inverted = false, s_.busy = t + 5e-3, s_.stale = true;
    }
    double draws() const override { return (s_.awake ? 2.5e-3 : 2e-5) + (high(light_) ? 0.028 : 0.0); }
    void   changed(int input, bool, double t) override {
        if (input == res_) {
            if (high(res_)) reset(t);
            else s_.busy = kNever, s_.on = s_.awake = false, s_.stale = true;  // (as long as it is held)
        } else if (input == cs_ || input == clk_) {
            s_.port.sees(high(clk_), high(din_), !high(cs_), t, *this, hub_);
        }
    }
    void obey(int c, double t) {
        s_.command = c, s_.parts = 0, s_.held = 0;
        if (c == 0x01) reset(t);
        else if (c == 0x10 || c == 0x11) s_.awake = c == 0x11;
        else if (c == 0x20 || c == 0x21) s_.inverted = c == 0x21;
        else if (c == 0x28 || c == 0x29) s_.on = c == 0x29;
        else if (c == 0x2c) s_.x = s_.x0, s_.y = s_.y0;
        s_.stale = true;
    }
    void data(int b) {
        const int k = s_.parts++;
        if (s_.command == 0x2c) return dots(b, k);
        if (s_.command == 0x2a && k < 4) (k < 2 ? s_.x0 : s_.x1) = ((k & 1 ? (k < 2 ? s_.x0 : s_.x1) : 0) << 8 | b) & 0xffff;
        if (s_.command == 0x2b && k < 4) (k < 2 ? s_.y0 : s_.y1) = ((k & 1 ? (k < 2 ? s_.y0 : s_.y1) : 0) << 8 | b) & 0xffff;
        if (s_.command == 0x36 && k == 0) s_.turned = b;
        if (s_.command == 0x3a && k == 0) s_.format = b & 7;
    }
    void dots(int b, int k) {
        auto widen = [](int v, int bits) { return static_cast<std::uint32_t>(v * 255 / ((1 << bits) - 1)); };
        if (s_.format == 6) {
            s_.held = s_.held << 8 | b;
            if (k % 3 == 2) dot(widen(s_.held >> 18 & 63, 6) << 16 | widen(s_.held >> 10 & 63, 6) << 8 | widen(s_.held >> 2 & 63, 6)), s_.held = 0;
        } else if (s_.format == 3) {
            s_.held = s_.held << 8 | b;
            if (k % 3 != 2) return;
            for (int q : {s_.held >> 12, s_.held & 0xfff}) dot(widen(q >> 8 & 15, 4) << 16 | widen(q >> 4 & 15, 4) << 8 | widen(q & 15, 4));
            s_.held = 0;
        } else {
            s_.held = s_.held << 8 | b;
            if (k & 1) dot(widen(s_.held >> 11 & 31, 5) << 16 | widen(s_.held >> 5 & 63, 6) << 8 | widen(s_.held & 31, 5)), s_.held = 0;
        }
    }
    void dot(std::uint32_t c) {
        int x = s_.x, y = s_.y;
        if (s_.turned & 0x20) std::swap(x, y);
        if (s_.turned & 0x40) x = wide() - 1 - x;
        if (s_.turned & 0x80) y = tall() - 1 - y;
        // (Red and blue are swapped on the glass of those with a green tab; the program has to say so.)
        if (((s_.turned & 8) != 0) != green_) c = (c & 0xff) << 16 | (c & 0xff00) | c >> 16;
        if (x >= 0 && y >= 0 && x < wide() && y < tall()) s_.ram[static_cast<size_t>(y * wide() + x)] = c;
        if (++s_.x > s_.x1) {
            s_.x = s_.x0;
            if (++s_.y > s_.y1) s_.y = s_.y0;
        }
        s_.stale = true;
    }
    void draw() {
        if (!std::exchange(s_.stale, false)) return;
        const bool on = awake_ && s_.awake && s_.on;
        const int  left = green_ ? 2 : 0, top = green_ ? 1 : 0;
        for (int y = 0; y < 160; ++y)
            for (int x = 0; x < 128; ++x) {
                const std::uint32_t c = s_.ram[static_cast<size_t>((tall() - 1 - top - y) * wide() + wide() - 1 - left - x)];
                s_.screen.dots[static_cast<size_t>(y * 128 + x)] = !on ? 0xe4e8ec : s_.inverted ? ~c & 0xffffff : c;  // (without a picture it lets all of the light through)
            }
        s_.screen.renew();
    }
    int  cs_ = 0, dc_ = 0, din_ = 0, res_ = 0, light_ = 0, clk_ = 0;
    bool green_ = false;
};

// ---- WS2812B: LEDs in a row that each take their colour from what comes by, and hand on the rest ----------------------------------------------------------------
struct LightsState {
    std::vector<unsigned char> got, shown;
    int                        bits = 0, byte = 0;
    double                     rose = 0.0, latch = kNever;
    std::deque<double>         edges;           // of what goes on to the next ones
    Screen                     screen;
    double                     share = 0.0;     // of all channels: how bright they are
};
class Lights : public Signal<LightsState> {
public:
    explicit Lights(const Part& p) : Signal(p, 3.5, 6.0), dout_(out(p, "DOUT", 60.0, true)) { in(p, "DIN", 0.55, 0.42), s_.screen.colour = true, s_.screen.h = 1; }
    void set(const Part& p) override {
        static const int kRings[] = {8, 12, 16, 24};
        count_ = p.is == Is::Ring ? kRings[std::clamp(static_cast<int>(p.get("size")), 0, 3)] : p.is == Is::Square ? 64 : std::clamp(static_cast<int>(p.get("count")), 1, 60);
        white_ = p.get("type") > 0.5;
        const size_t need = static_cast<size_t>(count_ * each());
        if (s_.shown.size() == need) return;
        s_.shown.assign(need, 0), s_.got.clear();
        s_.screen.w = count_, s_.screen.dots.assign(static_cast<size_t>(count_), 0);
        show();
    }
    char speaks() const override { return 'L'; }
    void hears(int byte, double t) override {
        if (s_.got.size() < s_.shown.size()) s_.got.push_back(static_cast<unsigned char>(byte));
        s_.latch = t + kLatch, s_.bits = s_.byte = 0;
    }
    const Screen* screen() const override { return &s_.screen; }
    double        seen(Seen s) const override { return s == kGlow ? std::sqrt(s_.share) : Kit::seen(s); }

private:
    static constexpr double kLatch = 2.8e-4, kLong = 6e-7;  // s: a pause that ends the picture; a pulse that is longer is a one
    int    each() const { return white_ ? 4 : 3; }
    void   wakes(double, bool) override {
        s_.got.clear(), s_.edges.clear(), s_.bits = s_.byte = 0, s_.latch = kNever;
        std::fill(s_.shown.begin(), s_.shown.end(), static_cast<unsigned char>(0));
        put(dout_, Low), show();
    }
    double draws() const override { return count_ * 8e-4 + 0.02 * s_.share * static_cast<double>(s_.shown.size()); }
    double due() const override { return s_.edges.empty() ? s_.latch : std::min(s_.latch, s_.edges.front()); }
    void   changed(int, bool up, double t) override {
        const bool on = passesOn_ && s_.got.size() == s_.shown.size();
        if (up) {
            s_.rose = t, s_.latch = kNever;
            if (on) s_.edges.push_back(t + 3e-7);
            return;
        }
        const bool one = t - s_.rose > kLong;
        s_.latch       = t + kLatch;
        if (on) {  // (it leaves as a fresh pulse, however worn the one was that came in)
            if (s_.edges.size() % 2 == (outs_[static_cast<size_t>(dout_)].now == High ? 0u : 1u)) s_.edges.push_back(std::max(t, s_.rose + 3e-7 + (one ? 7e-7 : 3.5e-7)));
            return;
        }
        if (s_.got.size() == s_.shown.size()) return;
        s_.byte = s_.byte << 1 | (one ? 1 : 0);
        if (++s_.bits < 8) return;
        s_.got.push_back(static_cast<unsigned char>(s_.byte));
        if (hub_) hub_->note(this, t, s_.byte);
        s_.bits = s_.byte = 0;
    }
    void lives(const View& v) override {
        for (; !s_.edges.empty() && s_.edges.front() <= v.t1 + 1e-13; s_.edges.pop_front()) put(dout_, outs_[static_cast<size_t>(dout_)].now == High ? Low : High);
        if (v.t1 + 1e-12 < s_.latch) return;
        // Only those that have got all of their bytes change.
        const size_t whole = s_.got.size() / static_cast<size_t>(each()) * static_cast<size_t>(each());
        std::copy(s_.got.begin(), s_.got.begin() + static_cast<std::ptrdiff_t>(whole), s_.shown.begin());
        s_.got.clear(), s_.latch = kNever, s_.bits = s_.byte = 0;
        show();
    }
    void show() {
        double sum = 0.0;
        for (int k = 0; k < count_; ++k) {
            const unsigned char* c = &s_.shown[static_cast<size_t>(k * each())];  // green, red, blue, white
            const int            w = white_ ? c[3] : 0;
            sum += c[0] + c[1] + c[2] + w;
            s_.screen.dots[static_cast<size_t>(k)] = static_cast<std::uint32_t>(std::min(255, c[1] + w) << 16 | std::min(255, c[0] + w) << 8 | std::min(255, c[2] + w * 4 / 5));
        }
        s_.share = s_.shown.empty() ? 0.0 : sum / 255.0 / static_cast<double>(s_.shown.size());
        s_.screen.renew();
    }
    int  dout_, count_ = 8;
    bool white_ = false;
};

// ---- DHT22 and DHT11: warmth and humidity over one wire. The length of the pause between two dips is the bit. ------------------------------------------------------
struct DampState {
    double             since = 0.0, fell = kNever, measured = -10.0;
    int                celsius = 0, percent = 0;   // in tenths: what it measured last
    std::deque<double> edges;
    Noisy              noise;
};
class Damp : public Signal<DampState> {
public:
    explicit Damp(const Part& p) : Signal(p, 3.0, 6.0) { data_ = in(p, "DATA", 0.6, 0.35, 0.0, 3e-11), pull_ = out(p, "DATA", 40.0); }
    void set(const Part& p) override {
        celsius_ = p.get("celsius"), percent_ = p.get("percent"), small_ = p.get("type") > 0.5;
        ins_[0].pull = p.get("pull");
    }
    std::string words() const override { return awake_ && s_.measured >= 0.0 ? printed("%.1f \xC2\xB0" "C, ", s_.celsius / 10.0) + printed(small_ ? "%.0f %%" : "%.1f %%", s_.percent / 10.0) : std::string(); }

private:
    void wakes(double t, bool on) override {
        s_ = DampState{}, s_.since = t, put(pull_, Open);
        if (on && t < 0.01) s_.since = -2.0, measure(t);  // (what has its supply when the run begins has had it for a while)
    }
    double draws() const override { return s_.edges.empty() ? 6e-5 : 1.5e-3; }
    double due() const override { return s_.measured < 0.0 ? s_.since + 0.9 : s_.edges.empty() ? kNever : s_.edges.front(); }
    void   lives(const View& v) override {
        for (; !s_.edges.empty() && s_.edges.front() <= v.t1 + 1e-13; s_.edges.pop_front()) put(pull_, outs_[0].now == Low ? Open : Low);
        if (s_.measured < 0.0 && v.t1 >= s_.since + 0.9) measure(v.t1);
    }
    void measure(double t) {
        const double c = std::clamp(celsius_, small_ ? 0.0 : -40.0, small_ ? 50.0 : 80.0), h = std::clamp(percent_, small_ ? 20.0 : 0.0, small_ ? 90.0 : 99.9);
        s_.measured = t;
        s_.celsius  = static_cast<int>(std::lround(10.0 * (c + 0.03 * s_.noise.next())));
        s_.percent  = small_ ? 10 * static_cast<int>(std::lround(h)) : static_cast<int>(std::lround(10.0 * std::clamp(h + 0.05 * s_.noise.next(), 0.0, 99.9)));
    }
    void changed(int, bool up, double t) override {
        if (!s_.edges.empty()) return;  // (that was itself)
        if (!up) return void(s_.fell = t);
        const double low = t - std::exchange(s_.fell, kNever);
        if (low < (small_ ? 1e-2 : 8e-4) || t < s_.since + 1.0) return;
        // It answers with what it measured when it was last asked, and measures again if that was long enough ago.
        told = t;
        const int c = std::abs(s_.celsius), h = s_.percent;
        int       b[5] = {h >> 8, h & 255, (c >> 8 & 127) | (s_.celsius < 0 ? 128 : 0), c & 255, 0};
        if (small_) b[0] = h / 10, b[1] = 0, b[2] = c / 10, b[3] = c % 10;
        b[4] = (b[0] + b[1] + b[2] + b[3]) & 255;
        double at = t + 3e-5;
        for (double s : {8e-5, 8e-5, 0.0}) s_.edges.push_back(at), at += s;
        for (int k = 0; k < 40; ++k) {
            at += 5e-5, s_.edges.push_back(at);
            at += (b[k / 8] >> (7 - k % 8) & 1) ? 7e-5 : 2.6e-5, s_.edges.push_back(at);
        }
        s_.edges.push_back(at + 5e-5);
        if (t - s_.measured >= (small_ ? 1.0 : 2.0)) measure(t);
    }
    int    data_ = 0, pull_ = 0;
    double celsius_ = 21.5, percent_ = 45.0;
    bool   small_ = false;
};

// ---- DS18B20: a thermometer on Dallas' 1-Wire bus. Each has a number of its own, and dozens may hang on one wire. ------------------------------------------------------------
int crcOf(const unsigned char* b, int n) {
    int crc = 0;
    for (int k = 0; k < n; ++k)
        for (int i = 0, x = b[k]; i < 8; ++i, x >>= 1) crc = (crc ^ x) & 1 ? (crc >> 1) ^ 0x8c : crc >> 1;
    return crc;
}
struct DallasState {
    enum Mode { Sleeps, Name, Match, Search, Order, Tells, Learns, Busy } mode = Sleeps;
    int              count = 0, byte = 0;
    std::vector<int> bits;                                          // what it still has to say
    unsigned char    pad[8] = {0x50, 0x05, 0x4b, 0x46, 0x7f, 0xff, 0x0c, 0x10}, kept[3] = {0x4b, 0x46, 0x7f};  // 85 degrees, until it has measured
    double           fell = kNever, sample = kNever, release = kNever, done = kNever, answer = kNever;
    bool             measures = false, holds = false;
};
class Dallas : public Signal<DallasState> {
public:
    explicit Dallas(const Part& p) : Signal(p, 2.8, 6.0) { dq_ = in(p, "DQ", 0.55, 0.3, 0.0, 2.5e-11), pull_ = out(p, "DQ", 25.0); }
    void set(const Part& p) override {
        celsius_ = p.get("celsius");
        if (ins_[0].pull != p.get("pull")) ins_[0].pull = p.get("pull");
        numberOf(p, name_);
    }
    std::string words() const override {
        char t[40];
        std::snprintf(t, sizeof t, "28-%02x%02x%02x%02x%02x%02x", name_[6], name_[5], name_[4], name_[3], name_[2], name_[1]);
        return t;
    }

private:
    using S = DallasState;
    void wakes(double, bool) override {
        const unsigned char kept[3] = {s_.kept[0], s_.kept[1], s_.kept[2]};
        s_ = DallasState{};
        for (int k = 0; k < 3; ++k) s_.kept[k] = s_.pad[2 + k] = kept[k];
        put(pull_, Open);
    }
    double draws() const override { return s_.measures ? 1e-3 : 1e-6; }
    double due() const override { return std::min({s_.sample, s_.release, s_.done, s_.answer}); }
    double lasts() const { return 0.09375 * (1 << (s_.pad[4] >> 5 & 3)) * 0.85; }  // s: by how many bits it is to be; most are quicker than the sheet's 0.75 s
    void   lives(const View& v) override {
        const double t = v.t1 + 1e-12;
        if (t >= s_.answer) put(pull_, Low), told = v.t1, s_.holds = true, s_.answer = kNever, s_.release = v.t1 + 1.2e-4;
        if (t >= s_.release) put(pull_, Open), s_.release = kNever;
        if (t >= s_.sample) s_.sample = kNever, bit(high(dq_), v.t1);
        if (t < s_.done) return;
        // A sixteenth of a degree at 12 bits; with fewer, the last ones are left out.
        const int raw = static_cast<int>(std::lround(std::clamp(celsius_, -55.0, 125.0) * 16.0)) & ~((1 << (3 - (s_.pad[4] >> 5 & 3))) - 1);
        s_.pad[0] = static_cast<unsigned char>(raw & 255), s_.pad[1] = static_cast<unsigned char>(raw >> 8 & 255);
        s_.done = kNever, s_.measures = false;
    }
    void changed(int, bool up, double t) override {
        if (up) {
            s_.holds = false;
            if (t - s_.fell > 4.2e-4 && s_.answer >= kNever) {  // a reset: whoever is there pulls down once
                s_.mode = S::Name, s_.count = s_.byte = 0, s_.bits.clear(), s_.sample = s_.release = kNever, s_.answer = t + 3e-5;
            }
            return;
        }
        s_.fell = t;
        if (s_.holds || s_.mode == S::Sleeps) return;
        const bool asks = s_.mode == S::Busy || !s_.bits.empty();
        if (!asks) return void(s_.sample = t + 3e-5);  // the computer writes: 30 us later the wire has the bit
        int one = 1;
        if (s_.mode == S::Busy) one = s_.measures ? 0 : 1;
        else one = s_.bits.front(), s_.bits.erase(s_.bits.begin());
        if (!one) put(pull_, Low), s_.release = t + 3e-5;
        if (s_.mode == S::Tells && s_.bits.empty()) s_.mode = s_.count < 0 ? S::Order : S::Sleeps, s_.count = s_.byte = 0;
    }
    int  named(int k) const { return name_[k / 8] >> (k % 8) & 1; }
    void tells(const unsigned char* b, int n) {
        for (int k = 0; k < 8 * n; ++k) s_.bits.push_back(b[k / 8] >> (k % 8) & 1);
        s_.mode = S::Tells;
    }
    void bit(bool one, double t) {  // written by the computer, the lowest first
        if (s_.mode == S::Match || s_.mode == S::Search) {
            if (static_cast<int>(one) != named(s_.count)) return void(s_.mode = S::Sleeps);  // it means another one
            if (++s_.count == 64) s_.mode = S::Order, s_.count = s_.byte = 0;
            else if (s_.mode == S::Search) s_.bits = {named(s_.count), 1 - named(s_.count)};
            return;
        }
        s_.byte |= (one ? 1 : 0) << (s_.count & 7);
        if (++s_.count % 8) return;
        const int b = std::exchange(s_.byte, 0);
        if (hub_) hub_->note(this, t, b);
        if (s_.mode == S::Learns) {
            s_.pad[1 + s_.count / 8] = static_cast<unsigned char>(s_.count == 24 ? (b & 0x60) | 0x1f : b);
            if (s_.count == 24) s_.mode = S::Sleeps;
            return;
        }
        s_.count = 0;
        if (s_.mode == S::Name) {
            const int  now  = static_cast<signed char>(static_cast<unsigned char>(s_.pad[1] << 4 | s_.pad[0] >> 4));
            const bool warn = now >= static_cast<signed char>(s_.pad[2]) || now <= static_cast<signed char>(s_.pad[3]);
            if (b == 0x33) tells(name_, 8), s_.count = -1;
            else if (b == 0x55) s_.mode = S::Match;
            else if (b == 0xf0 || (b == 0xec && warn)) s_.mode = S::Search, s_.bits = {named(0), 1 - named(0)};
            else s_.mode = b == 0xcc ? S::Order : S::Sleeps;
            return;
        }
        if (s_.mode != S::Order) return;
        s_.mode = S::Sleeps;
        if (b == 0x44) {
            s_.mode = S::Busy, s_.measures = true, s_.done = t + lasts();
        } else if (b == 0xbe) {
            unsigned char all[9];
            std::copy(s_.pad, s_.pad + 8, all);
            all[8] = static_cast<unsigned char>(crcOf(all, 8));
            tells(all, 9);
        } else if (b == 0x4e) {
            s_.mode = S::Learns;
        } else if (b == 0x48) {
            for (int k = 0; k < 3; ++k) s_.kept[k] = s_.pad[2 + k];
        } else if (b == 0xb8) {
            for (int k = 0; k < 3; ++k) s_.pad[2 + k] = s_.kept[k];
        } else if (b == 0xb4) {
            s_.bits = {1}, s_.mode = S::Tells;
        }
    }
    int           dq_ = 0, pull_ = 0;
    double        celsius_ = 21.5;
    unsigned char name_[8] = {};
};

}  // namespace

// The number that is burnt into a DS18B20: no two are alike. Here it follows from the part's name, so that it stays the same.
void numberOf(const Part& p, unsigned char (&name)[8]) {
    std::uint32_t x = 2166136261u;
    for (char c : p.name) x = (x ^ static_cast<unsigned char>(c)) * 16777619u;
    name[0] = 0x28;
    for (int k = 1; k < 6; ++k) x ^= x << 13, x ^= x >> 17, x ^= x << 5, name[k] = static_cast<unsigned char>(x >> 11 & 255);
    name[6] = 0x03, name[7] = static_cast<unsigned char>(crcOf(name, 7));
}

std::unique_ptr<Device> makeSignal(const Part& p) {
    switch (p.is) {
        case Is::Gps: return std::make_unique<Gps>(p);
        case Is::Matrix: case Is::Banner: case Is::Digits8: return std::make_unique<Matrix>(p);
        case Is::Digits4: return std::make_unique<Digits4>(p);
        case Is::Tft: return std::make_unique<Tft>(p);
        case Is::Strip: case Is::Ring: case Is::Square: return std::make_unique<Lights>(p);
        case Is::Damp: return std::make_unique<Damp>(p);
        case Is::Dallas: return std::make_unique<Dallas>(p);
        default: return nullptr;
    }
}

}  // namespace ckt
