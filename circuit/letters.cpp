// =============================================================================
//  circuit/letters.cpp  -  text displays: the chip that knows the letters, and the glass
// =============================================================================
#include "letters.hpp"

#include "font.hpp"
#include "kit.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace ckt {

namespace {

constexpr double kShort = 3.7e-5, kLong = 1.52e-3, kWakes = 0.01, kBlinks = 0.3792;  // s, with its clock of 270 kHz

// ---- The characters -----------------------------------------------------------------------------------------------------
// Up to 127 they are those of font.hpp but for seven. From 161 on each row of dots is a digit of base 32 here, from the top one
// down; 16 is the dot at the left. Those from 224 on are ten rows high: two rows of letters leave room for eight of them.
constexpr const char* kOther[][2] = {{"!", "4444004"}, {"7", "VH12444"}, {"[", "SGGGGGS"}, {"\\", "HAV4V44"}, {"w", "00HLLLA"}, {"~", "042V240"}, {"\x7f", "048V840"}};
constexpr const char* kKana =
    "00000000000SKS7444000000444S0000G84000CC000V1V12400V16480024CK4004VH1600V444V002V6AI008V9A8000E22V00U2U2U000LL16"
    "000V000V156448124CK444VHH1240V4444V2V26AI28V9999I4V4V4440F9H12C8FI22240V1111VAVAA2480O1P12S0V124AH8V9A8870HH912C"
    "0F9L32C2S4V4480LLL124E0V4448888CA8844V448G0E0000V0V1A4AG4V24EL42222248042HHHHGGVGGGF0V1112C08K21104V44LL40V11A42"
    "0E0E0E1048GHV1011A4AG0V8V88788V9A880E2222V0V1V11VE0V1124IIII24804KKLLM0GGHIKO0VHHHHV0VHH1240O0112S4I80000SKS0000";
constexpr const char* kTall =
    "009LIID000A0E1FHF00000EHUHUGGG00EGCHE00000HHHJTGGG00FKIHE0000069HHUGGG00FHHHF11E"
    "00744K800002Q200000020622222IC0K8K00000004EKLE400088S8S8F000E0MPHHH000A0EHHHE000"
    "00MPHHUGGG00DJHHF1110EHVHHE000000BLQ000000EHHAR000A0HHHHJD00VG848GV00000VAAAJ000"
    "V0HA4AH00000HHHHF11E01U4V4400000V8F9H00000VLVHH000040V0400000000000000VVVVVVVVVV";
// What they are called in Unicode, from 224 on. (160 to 223 are the katakana of half the width, in their order there.)
constexpr const char* kNames[32] = {"\xCE\xB1", "\xC3\xA4", "\xCE\xB2", "\xCE\xB5", "\xC2\xB5", "\xCF\x83", "\xCF\x81", "g", "\xE2\x88\x9A", "\xE2\x81\xBB\xC2\xB9", "j", "\xCB\xA3",
                                    "\xC2\xA2", "\xC2\xA3", "\xC3\xB1", "\xC3\xB6", "p", "q", "\xCE\xB8", "\xE2\x88\x9E", "\xCE\xA9", "\xC3\xBC", "\xCE\xA3", "\xCF\x80",
                                    "x\xCC\x84", "y", "\xE5\x8D\x83", "\xE4\xB8\x87", "\xE5\x86\x86", "\xC3\xB7", " ", "\xE2\x96\x88"};

int digit(char c) { return c <= '9' ? c - '0' : c - 'A' + 10; }

struct Rom {
    unsigned char dots[256][10] = {};
    std::string   name[256];
    Rom() {
        for (int c = 0; c < 256; ++c) name[c] = c < 16 ? "#" : " ";
        for (int c = 32; c < 128; ++c) {
            const unsigned char* columns = letterDots(c);
            for (int y = 0; y < 7 && c < 127; ++y)
                for (int x = 0; x < 5; ++x) dots[c][y] = static_cast<unsigned char>(dots[c][y] | ((columns[x] >> y) & 1) << (4 - x));
            name[c] = std::string(1, static_cast<char>(c));
        }
        for (const auto& o : kOther)
            for (int y = 0; y < 7; ++y) dots[static_cast<unsigned char>(o[0][0])][y] = static_cast<unsigned char>(digit(o[1][y]));
        name['\\'] = "\xC2\xA5", name['~'] = "\xE2\x86\x92", name[127] = "\xE2\x86\x90";
        for (int c = 0; c < 64; ++c)
            for (int y = 0; y < 7; ++y) dots[160 + c][y] = static_cast<unsigned char>(digit(kKana[c * 7 + y]));
        for (int c = 161; c < 224; ++c) {
            const int u = 0xFF61 + c - 161;
            name[c]     = {static_cast<char>(0xE0 | u >> 12), static_cast<char>(0x80 | ((u >> 6) & 63)), static_cast<char>(0x80 | (u & 63))};
        }
        name[0xDF] = "\xC2\xB0";  // (everybody takes it for a degree sign)
        for (int c = 0; c < 32; ++c) {
            for (int y = 0; y < 10; ++y) dots[224 + c][y] = static_cast<unsigned char>(digit(kTall[c * 10 + y]));
            name[224 + c] = kNames[c];
        }
    }
};
const Rom& rom() {
    static const Rom r;
    return r;
}

}  // namespace

int         Letters::dotsOf(int code, int row) { return row < 10 ? rom().dots[code & 255][row] : 0; }
const char* Letters::nameOf(int code) { return rom().name[code & 255].c_str(); }

// ---- HD44780 ------------------------------------------------------------------------------------------------------------
void Letters::wake(double t) {
    const int next = news_ + 1;
    at_ = shift_ = 0, half_ = -1, data_ = 0x20;
    eight_ = right_ = true, two_ = tall_ = on_ = cursor_ = blinks_ = shifts_ = custom_ = dark_ = false;
    std::memset(text_, ' ', sizeof text_);
    // (Its other memory wakes up with anything in it: who shows a character that no program has drawn sees that.)
    unsigned x = 2463534242u;
    for (unsigned char& b : own_) x ^= x << 13, x ^= x >> 17, x ^= x << 5, b = static_cast<unsigned char>(x & (x >> 9) & 31);
    // (With its supply there from the very beginning, it is ready at once: so long a real computer takes until its program starts,
    // an Uno 65 ms and a Raspberry Pi 20 s, and those in the lab do without that.)
    busy_ = ready_ = t < 1e-3 ? t : t + kWakes, flips_ = 0.0, news_ = next;
}
void Letters::write(bool letter, int lines, double t) {
    int byte = lines & 0xff;
    if (!eight_) {
        if (half_ < 0) return void(half_ = byte >> 4);
        byte  = half_ << 4 | byte >> 4;
        half_ = -1;
    }
    if (t < busy_) return void(++(t < ready_ ? early_ : missed_));  // it does not listen while it works
    obey(letter, byte, t);
}
int Letters::shows(bool letter, double t) const {
    const int byte = letter ? data_ : (t < busy_ ? 0x80 : 0) | at_;
    return (!eight_ && half_ >= 0 ? byte << 4 : byte) & 0xff;
}
void Letters::fetched(bool letter, double t) {
    if (!eight_) {
        if (half_ < 0) return void(half_ = 0);
        half_ = -1;
    }
    if (!letter) return;
    if (t < busy_) return void(++missed_);
    step(right_ ? 1 : -1);  // (and it has the next one ready; while it writes, it has not: the first one that is read after that is wrong)
    data_ = held(), busy_ = t + kShort, ++news_;
}
int Letters::cell(int address) const {
    const int k = two_ ? (address & 0x3f) + (address & 0x40 ? 40 : 0) : address;
    return two_ && (address & 0x3f) > 39 ? -1 : k < 80 ? k : -1;
}
int Letters::held() const {
    const int k = cell(at_);
    return custom_ ? own_[at_ & 63] : k < 0 ? 0x20 : text_[k];
}
void Letters::step(int by) {
    if (custom_) at_ = (at_ + by) & 63;
    else if (by > 0) at_ = two_ && at_ == 0x27 ? 0x40 : at_ == (two_ ? 0x67 : 0x4f) ? 0 : (at_ + 1) & 127;
    else at_ = two_ && at_ == 0x40 ? 0x27 : at_ == 0 ? (two_ ? 0x67 : 0x4f) : (at_ - 1) & 127;
}
void Letters::obey(bool letter, int b, double t) {
    busy_ = t + (!letter && b > 0 && b < 4 ? kLong : kShort);
    ++news_, ++taken_;
    if (letter) {
        data_ = b;
        if (custom_) own_[at_ & 63] = static_cast<unsigned char>(b);
        else if (const int k = cell(at_); k >= 0) text_[k] = static_cast<unsigned char>(b);
        step(right_ ? 1 : -1);
        if (shifts_ && !custom_) shift_ += right_ ? 1 : -1;
    } else if (b & 0x80) {
        at_ = b & 0x7f, custom_ = false, data_ = held();
    } else if (b & 0x40) {
        at_ = b & 0x3f, custom_ = true, data_ = held();
    } else if (b & 0x20) {
        eight_ = (b & 0x10) != 0, two_ = (b & 8) != 0, tall_ = !two_ && (b & 4) != 0;
    } else if (b & 0x10) {
        if (b & 8) shift_ += b & 4 ? -1 : 1;
        else step(b & 4 ? 1 : -1), data_ = held();
    } else if (b & 8) {
        on_ = (b & 4) != 0, cursor_ = (b & 2) != 0, blinks_ = (b & 1) != 0, flips_ = t + kBlinks, dark_ = false;
    } else if (b & 4) {
        right_ = (b & 2) != 0, shifts_ = (b & 1) != 0;
    } else if (b & 3) {  // to the start; and with nothing but bit 0: wipes everything, and writes to the right from now on
        if (!(b & 2)) std::memset(text_, ' ', sizeof text_), right_ = true;
        at_ = shift_ = 0, custom_ = false;
    }
    shift_ %= 80;
}
void Letters::blink(double t) {
    if (!on_ || !blinks_ || t < flips_) return;
    dark_ = !dark_, flips_ = std::max(flips_ + kBlinks, t), ++news_;
}
int Letters::place(int line, int column) const {
    const int ring = two_ ? 40 : 80;
    return ((column + (line > 1 ? 20 : 0) + shift_) % ring + ring) % ring + (two_ && (line & 1) ? 40 : 0);
}
void Letters::look(int line, int column, int (&dots)[8]) const {
    const int  k = place(line, column), c = text_[k], below = !two_ && (line & 1) ? 8 : 0;
    const bool here = !custom_ && cell(at_) == k;
    for (int y = 0; y < 8; ++y) {
        // The lower line has rows of its own; but with one line alone it only gets what is left of letters that are eleven rows high.
        const int row = y + below;
        int&      d   = dots[y];
        if (row >= (two_ ? 8 : rows())) {
            d = -1;
            continue;
        }
        d = !on_ ? 0 : c < 16 ? (tall_ ? own_[((c >> 1) & 3) * 16 + row] : own_[(c & 7) * 8 + row]) & 31 : dotsOf(c, row);
        if (on_ && here && ((cursor_ && row == (tall_ ? 10 : 7)) || (blinks_ && dark_))) d = 31;
    }
}
std::string Letters::text(int line, int columns) const {
    std::string s;
    for (int k = 0; k < columns; ++k) s += on_ && (two_ || !(line & 1)) ? nameOf(text_[place(line, k)]) : " ";
    return s;
}

// ---- The glass ----------------------------------------------------------------------------------------------------------
// Of n rows one after the other gets its turn. A dot that is on then has the whole voltage across it, one that is off three
// fifths of it, and both have a fifth of it while it is the turn of others; so the two differ less, the more rows there are.
// Its makers give the voltage at 25 °C, and roughly 1.25 times of it at -20 °C and 0.9 at 70 °C (Winstar WH1602B, Crystalfontz CFAH1602A).
double Pane::bestAt(double best, double celsius) { return best * (0.86 + 0.14 * std::exp(0.0216 * (25.0 - celsius))); }
void   Pane::levels(double squares, double best, double celsius, int rows, double (&dark)[3]) {
    constexpr double kMiddle = 0.27832;  // of the voltage: between what a dot gets that is on and one that is off, out of 16 rows
    const double     n = rows, v = std::sqrt(squares) / bestAt(best, celsius) / (5.0 * kMiddle);
    const double     rms[3] = {v * std::sqrt((n + 8.0) / n), v * std::sqrt((n + 24.0) / n), v};
    for (int k = 0; k < 3; ++k) dark[k] = 1.0 / (1.0 + std::exp((1.0 - rms[k]) / 0.056));
}
void Pane::resize(int columns, int lines) {
    if (columns == columns_ && lines == lines_) return;
    columns_ = columns, lines_ = lines, seen_ = -1, calm_ = false;
    screen.w = columns * 6 - 1, screen.h = lines * 9 - 1;
    const size_t all = static_cast<size_t>(screen.w) * static_cast<size_t>(screen.h);
    screen.dots.assign(all, 0), kind_.assign(all, 0), dark_.assign(all, 0.0f);
    screen.renew();
}
void Pane::sort(const Letters* chip) {
    const size_t wide = static_cast<size_t>(screen.w);
    screen.words.clear();
    for (int line = 0; line < lines_; ++line) {
        for (int column = 0; column < columns_; ++column) {
            int dots[8] = {};
            if (chip) chip->look(line, column, dots);
            for (int y = 0; y < 8; ++y) {
                const size_t from = (static_cast<size_t>(line) * 9 + static_cast<size_t>(y)) * wide + static_cast<size_t>(column) * 6;
                for (int x = 0; x < 5; ++x) kind_[from + static_cast<size_t>(x)] = static_cast<unsigned char>(dots[y] < 0 ? 2 : (dots[y] >> (4 - x)) & 1);
            }
        }
        screen.words += (line ? "\n" : "") + (chip ? chip->text(line, columns_) : std::string(static_cast<size_t>(columns_), ' '));
    }
}
void Pane::pass(const Letters* chip, double squares, double best, double celsius, double dt) {
    const int news = chip ? chip->news() : 0;
    if (std::exchange(seen_, news) != news) sort(chip), calm_ = false;
    double to[3] = {};
    if (chip) levels(squares, best, celsius, chip->rows(), to);
    for (int k = 0; k < 3; ++k)
        if (std::fabs(to[k] - last_[k]) > 2e-3) last_[k] = static_cast<float>(to[k]), calm_ = false;
    if (calm_) return;
    // A dot takes 0.17 s from a tenth to nine tenths of its way in a room, and four times as long in the cold.
    const float  more = static_cast<float>(1.0 - std::exp(-dt / (0.077 * std::exp(0.055 * (25.0 - celsius)))));
    const size_t wide = static_cast<size_t>(screen.w);
    bool         still = true, moved = false;
    for (size_t k = 0; k < dark_.size(); ++k) {
        if (k % wide % 6 == 5 || k / wide % 9 == 8) continue;  // (between two letters there is nothing)
        const float aim = last_[kind_[k]], off = aim - dark_[k];
        if (off == 0.0f) continue;
        if (std::fabs(off) < 2e-3f) dark_[k] = aim;
        else dark_[k] += more * off, still = false;
        const std::uint32_t shade = static_cast<std::uint32_t>(255.0f * dark_[k] + 0.5f);
        moved                     = moved || shade != screen.dots[k];
        screen.dots[k]            = shade;
    }
    calm_ = still;
    if (moved) screen.renew();
}

// ---- The bare display -----------------------------------------------------------------------------------------------------
namespace {

// LEDs one behind the other, and a resistor before them. The voltage follows from the current, v = i * ohms + soft * ln(1 + i / least);
// the other way round it takes the number w for which w + ln(w) is known: w = (i + least) * ohms / soft.
struct Lights {
    double ohms = 100.0, least = 1e-20, soft = 0.0517;
    double amps(double v, double& siemens) const {
        const double x = (v + least * ohms) / soft + std::log(least * ohms / soft);
        double       w = x < -2.0 ? quickExp(x) : x > 2.0 ? x - std::log(x) : 0.567 + 0.37 * x + 0.06 * x * x;
        for (int round = 0; round < 20; ++round) {
            const double off = x - w - (x < -2.0 && round == 0 ? x : std::log(w)), next = w * (1.0 + off / (1.0 + w)), moved = std::fabs(next - w);
            w = std::max(next, 0.2 * w);
            if (moved <= 1e-9 * w) break;  // (what is left is the square of that)
        }
        siemens = w / (1.0 + w) / ohms;
        return w * soft / ohms - least;
    }
};

class Lcd16 : public Kit, public TextPanel {
public:
    explicit Lcd16(const Part& p) : Kit(p, 2.7, 7.0), Vo(p.kind().pin("V0")), A(p.kind().pin("A")), K(p.kind().pin("K")) {
        // Its inputs are made for 5 V logic that is only sure to reach 2.4 V. (E comes first: when it falls, what counts is what the others were until then.)
        const double rises = 0.33, falls = 0.27, pull = 4e4;  // 125 µA at 5 V; E has none
        e_ = in(p, "E", rises, falls), rs_ = in(p, "RS", rises, falls, pull), rw_ = in(p, "RW", rises, falls, pull);
        for (int k = 0; k < 8; ++k) {
            const char name[3] = {'D', static_cast<char>('0' + k), '\0'};
            d_[k] = in(p, name, rises, falls, pull), o_[k] = out(p, name, 150.0);
            outs_.back().most = 8e-3, outs_.back().lifts = 4e3, outs_.back().mostUp = 1.5e-3;  // 0.4 V at 1.2 mA, and 2.4 V at 0.2 mA, at the least
        }
    }
    void set(const Part& p) override {
        pane_.resize(p.get("size") > 0.5 ? 20 : 16, p.get("size") > 0.5 ? 4 : 2);
        best_ = p.get("glass"), rated_ = p.get("amps"), board_ = p.get("light");
        // A yellow-green light is made of two LEDs in a row, a white one of one.
        volts25_        = p.get("volts");
        const int    row = volts25_ > 3.8 ? 2 : 1;
        const double own = 0.07 * volts25_ / rated_;
        light_.ohms = board_ + own, light_.soft = 2.0 * row * thermalVolts(25.0);
        least25_ = rated_ / (std::exp((volts25_ - rated_ * own) / light_.soft) - 1.0), own_ = own;
        const double most = 6.0 * rated_ * (volts25_ + 5.0 * rated_ * own), cool = 145.0 / most;  // K/W: six times its current is the end of it
        body_.set(0.4 * cool, 0.6 * cool, 0.01 / cool, 20.0 / cool);
        least25_ *= std::exp(-kCooler * cool * rated_ * volts25_ / light_.soft);  // (what its maker says holds once its own current has warmed it)
        warm();
    }
    void plan(Plan& p) override {
        Kit::plan(p);
        ladder_ = p.pair(Vcc, Vo), back_ = p.pair(A, K);
    }
    void more(Load& c) override {
        c.ohmic(ladder_, Vcc, Vo, 1.0 / kLadder);
        const double v = c.v(A, K);
        double       g = 1e-9;
        const double i = gone_ ? 1e-9 * v : light_.amps(v, g) + 1e-9 * v;
        c.current(A, K, i), c.slope(back_, g + 1e-9);
        c.charge(A, K, 1e-10 * v), c.capacity(back_, 1e-10);
    }
    // To the nanosecond it only matters when it begins or ends to drive its data lines. What it is told has no effect at its pins:
    // then it is enough to know the order of things, and every jump of a program is a step of its own.
    double crossing(const View& v) override {
        double t = kNever;
        for (int k : {e_, rw_, rs_}) {
            const In& i = ins_[static_cast<size_t>(k)];
            if (awake_ && (k == e_ ? high(rw_) : high(e_)) && (k != rs_ || high(rw_))) t = std::min(t, notices(v, i.pin, Gnd, i.high, i.rises * logic(), i.falls * logic()));
        }
        return t;
    }
    double nextBreak(double t) const override { return std::min(Kit::nextBreak(t), reads_ && chip_.busy() > t ? chip_.busy() : kNever); }
    bool   accept(const View& v, const double* amps) override {
        const double dt = v.t1 - v.t0, glass = std::max(0.0, v.v(Vcc, Vo));
        bool         jump = Kit::accept(v, amps);
        // The light behind it: an LED like any other.
        flows_ = v.v(A, K) > 0.0 ? amps[A] : 0.0;
        body_.warm(std::max(0.0, flows_ * (v.v(A, K) - flows_ * board_)), dt);
        if (!gone_ && ambient + body_.above() > 170.0) {
            gone_ = jump = true;
            fault        = "Its light burnt out at " + showValue(flows_, "A", 2) + ": it is made for " + showValue(rated_, "A", 2, true) + ".";
        } else if (std::fabs(ambient + body_.above() - at_) > 0.5) {
            warm();
        }
        // The glass, each time that the chip has driven all of its rows.
        squares_ += dt * glass * glass, since_ += dt;
        if (since_ >= kPicture) {
            chip_.blink(v.t1);
            glass_ = std::sqrt(squares_ / since_), air_ = ambient;
            pane_.pass(awake_ ? &chip_ : nullptr, squares_ / since_, best_, ambient, since_);
            squares_ = since_ = 0.0;
        }
        over_ = glass > 13.0 ? over_ + dt : 0.0;
        if (over_ > 0.05 && !burnt) burn("It is destroyed: " + showValue(glass, "V", 3) + " between VDD and V0; it takes 13 V at most."), awake_ = false, jump = true;
        return jump;
    }
    const Screen* screen() const override { return &pane_.screen; }
    const Letters& chip() const override { return chip_; }
    char speaks() const override { return 'T'; }
    int  lead(int pin) const override {
        for (int k = 0; k < 11; ++k)
            if (ins_[static_cast<size_t>(k < 8 ? d_[k] : k == 8 ? rs_ : k == 9 ? e_ : rw_)].pin == pin) return k;
        return -1;
    }
    void hears(int levels, double t) override {
        if (awake_) chip_.write((levels & 0x100) != 0, levels & 0xff, t), told = t;
    }
    double seen(Seen s) const override { return s == kGlow ? (gone_ ? 0.0 : flows_ / rated_) : Kit::seen(s); }
    void   inherit(const Device& d) override {
        Kit::inherit(d);
        const Lcd16& o = static_cast<const Lcd16&>(d);
        chip_ = o.chip_, reads_ = o.reads_, flows_ = o.flows_, squares_ = o.squares_, since_ = o.since_, over_ = o.over_, body_ = o.body_, gone_ = o.gone_, glass_ = o.glass_, air_ = o.air_;
        if (o.pane_.screen.w == pane_.screen.w) pane_ = o.pane_;
        warm();
    }

private:
    static constexpr double kCooler = 3.5e-3;  // V that its light needs more for each degree less
    void wakes(double t, bool on) override {
        starts_ = on;
        if (on) chip_.wake(t);
        else reads_ = false;
    }
    double draws() const override { return 8e-4; }
    void   changed(int input, bool nowHigh, double t) override {
        if (input == e_ && !nowHigh) {
            told = t;
            if (high(rw_)) {
                chip_.fetched(high(rs_), t);
            } else {
                chip_.write(high(rs_), lines(), t);
                if (hub_) hub_->note(this, t, lines() | (high(rs_) ? 0x100 : 0));
            }
        }
        if (input == e_ || input == rw_ || input == rs_) answer(t);
    }
    int lines() const {
        int byte = 0;
        for (int k = 0; k < 8; ++k) byte |= high(d_[k]) ? 1 << k : 0;
        return byte;
    }
    // While E and RW are high it drives its lines. (The busy flag goes down while one looks at it.)
    void answer(double t) {
        const bool drives = high(e_) && high(rw_);
        const int  byte   = drives ? chip_.shows(high(rs_), t) : 0;
        for (int k = 0; k < 8; ++k) put(o_[k], !drives || (k < 4 && !chip_.eight()) ? Open : (byte >> k) & 1 ? High : Low);
        reads_ = drives && !high(rs_) && t < chip_.busy();
    }
    void lives(const View& v) override {
        if (std::exchange(starts_, false) || (reads_ && v.t1 >= chip_.busy())) answer(v.t1);
    }
    void warm() { at_ = ambient + body_.above(), light_.least = least25_ * std::exp(std::min(kCooler * (at_ - 25.0) / light_.soft, 40.0)); }

    int     Vo, A, K, e_ = 0, rs_ = 0, rw_ = 0, d_[8] = {}, o_[8] = {};
    double  rated_ = 0.02, board_ = 100.0, own_ = 10.0, volts25_ = 3.1, least25_ = 1e-20, at_ = 25.0;
    Lights  light_;
    Body    body_;
    Letters chip_;
    Pane    pane_;
    bool    reads_ = false, starts_ = false, gone_ = false;         // somebody waits for its busy flag; it has just got its supply; its light is burnt out
    double  flows_ = 0.0, squares_ = 0.0, since_ = 0.0, over_ = 0.0;  // A through its light; V² s and s since the last picture; s with too much across the glass
    Quad    ladder_, back_;
};

}  // namespace

std::unique_ptr<Device> makeLetters(const Part& p) { return std::make_unique<Lcd16>(p); }

}  // namespace ckt
