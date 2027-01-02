// =============================================================================
//  circuit/avr_ports.cpp  -  what works in the chip of an Uno beside its processor (see avr.hpp)
// =============================================================================
//  In the order of the data sheet: clock and sleep, watchdog, interrupts, ports,
//  timers, SPI, the serial port, I²C, the comparator and the converter; and the
//  EEPROM. The names are those that the data sheet and avr-libc give the registers.
//
//  Not there: the chip as a slave of SPI, the serial port as an SPI, timer 2 with a
//  clock crystal of its own, writing to the program memory, and an interrupt of the
//  comparator. Of I²C: two that call at the same moment (lost arbitration), and the
//  state of a bus error.
// =============================================================================
#include "avr.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ckt {

namespace {

enum Register : int {
    PINB = 0x23, DDRB, PORTB, PINC, DDRC, PORTC, PIND, DDRD, PORTD,
    TIFR0 = 0x35, TIFR1, TIFR2, PCIFR = 0x3b, EIFR, EIMSK, GPIOR0, EECR, EEDR, EEARL, EEARH, GTCCR, TCCR0A, TCCR0B, TCNT0, OCR0A, OCR0B,
    SPCR = 0x4c, SPSR, SPDR, ACSR = 0x50, SMCR = 0x53, MCUSR, MCUCR,
    WDTCSR = 0x60, CLKPR, PRR = 0x64, OSCCAL = 0x66, PCICR = 0x68, EICRA, PCMSK0 = 0x6b, PCMSK1, PCMSK2, TIMSK0, TIMSK1, TIMSK2,
    ADCL = 0x78, ADCH, ADCSRA, ADCSRB, ADMUX, TCCR1A = 0x80, TCCR1B, TCCR1C, TCNT1L = 0x84, TCNT1H, ICR1L, ICR1H, OCR1AL, OCR1AH, OCR1BL, OCR1BH,
    TCCR2A = 0xb0, TCCR2B, TCNT2, OCR2A, OCR2B, TWBR = 0xb8, TWSR, TWAR, TWDR, TWCR, TWAMR,
    UCSR0A = 0xc0, UCSR0B, UCSR0C, UBRR0L = 0xc4, UBRR0H, UDR0
};
constexpr double kHertz = 16e6;     // the crystal
constexpr double kTrust = 1.0;      // s: so long the short cut stays open after a conversation over the wires
constexpr double kBatch = 1e-3;     // s: so much of what goes out by SPI is handed over in one go
constexpr double kDark  = 2.8e-4;   // s: after such a pause a string of lights shows what it has got
constexpr int    kSync  = 2;        // cycles until the chip has noticed that a pin has changed
constexpr size_t kMostSaid = 200000;
constexpr double kNever_ = 1e300;

std::uint8_t byteOf(int v) { return static_cast<std::uint8_t>(v & 0xff); }

}  // namespace

// ---- The clock, sleep, and who wants the processor ---------------------------------------------------------------------------------
void Avr::start(double t) {
    ram_.fill(0);
    t0_ = t, tick_ = 1.0 / kHertz, now_ = c0_ = stop_ = 0;
    pc_ = 0, sp_ = lowest_ = kRam - 1, sreg_ = 0, blank_ = 0;
    ram_[UCSR0A] = 0x20, ram_[UCSR0C] = 6, ram_[TWSR] = 0xf8, ram_[TWDR] = 0xff, ram_[TWAR] = 0xfe, ram_[OSCCAL] = 0x9e;
    due_.fill(kIdle);
    for (size_t k = 0; k < 3; ++k) timers_[k] = Timer(), timers_[k].number = static_cast<int>(k), timers_[k].most = k == 1 ? 0xffff : 0xff, modes(timers_[k]);
    typedNext_ = 0, known_ = t, begun_ = true;
    twiAs_ = -1, twiCalls_ = 0, twiCalled_ = twiEars_ = false, twiAcks_ = true, twiSince_ = -1e300;
}

Avr::Cycle Avr::next() const {
    Cycle first = due_[0];
    for (size_t k = 1; k < kDues; ++k) first = std::min(first, due_[k]);
    return first;
}

bool Avr::happens() {
    size_t k = 0;
    for (size_t i = 1; i < kDues; ++i)
        if (due_[i] < due_[k]) k = i;
    const Cycle at = due_[k];
    switch (k) {
        case dTimer0: case dTimer1: case dTimer2: {
            Timer& t = timers_[k];
            go(t, at);
            again(t, at);
            return true;
        }
        case dSend: {
            out_ += static_cast<char>(sending_), ++outAll_;
            if (out_.size() > kMostSaid) out_.erase(0, out_.size() - kMostSaid / 2);
            sending_ = -1, due_[dSend] = kIdle;
            if (held_ >= 0) ram_[UCSR0A] |= 0x20, sends(std::exchange(held_, -1), at);
            else ram_[UCSR0A] |= 0x40, tells();
            return true;
        }
        case dHear: return hears(at);
        case dSpi: return spiGoes(at);
        case dFlush: return spiFlush(when(at)), true;
        case dShine: return shineEnds(at), true;
        case dAdc: return adcGoes(at);
        case dTwi: return twiGoes();
        case dEeprom: {
            std::string& all = eeprom();
            all[static_cast<size_t>(eepromTo_)] = static_cast<char>(eepromByte_);
            ram_[EECR] &= 0xfd, due_[dEeprom] = kIdle;
            return true;
        }
        case dDog: return dogBites(at), true;
        case dCall: return twiCame(at);
        default: return turned(at);
    }
}

void Avr::acted(double t) {
    seen_ = std::min(seen_, t), known_ = std::min(known_, t);
    if (watch_.empty()) return;
    for (; !turns_.empty() && turns_.back().t > t; turns_.pop_back())  // (what it has seen come after that need not come now)
        for (Eye& e : watch_)
            if (e.gpio == turns_.back().gpio) e.up = !e.up;
    for (Eye& e : watch_) e.upTo = std::min(e.upTo, t);
    turnsDue();
}

int Avr::asks() const {
    const auto& r = ram_;
    if (r[EIMSK] & 3)
        for (int k = 0; k < 2; ++k)
            if ((r[EIMSK] >> k & 1) && ((r[EICRA] >> 2 * k & 3) ? r[EIFR] >> k & 1 : !level_[static_cast<size_t>(2 + k)])) return 1 + k;
    if (const int p = r[PCIFR] & r[PCICR]) return p & 1 ? 3 : p & 2 ? 4 : 5;
    if ((r[WDTCSR] & 0xc0) == 0xc0) return 6;
    if (const int f = timers_[2].flags & r[TIMSK2]) return f & 2 ? 7 : f & 4 ? 8 : 9;
    if (const int f = timers_[1].flags & r[TIMSK1]) return f & 32 ? 10 : f & 2 ? 11 : f & 4 ? 12 : 13;
    if (const int f = timers_[0].flags & r[TIMSK0]) return f & 2 ? 14 : f & 4 ? 15 : 16;
    if (r[SPCR] & r[SPSR] & 0x80) return 17;
    if ((r[UCSR0B] & 0x80) && !got_.empty()) return 18;
    if (r[UCSR0B] & r[UCSR0A] & 0x20) return 19;
    if (r[UCSR0B] & r[UCSR0A] & 0x40) return 20;
    if ((r[ADCSRA] & 0x18) == 0x18) return 21;
    if ((r[EECR] & 0x0a) == 0x08) return 22;
    return (r[TWCR] & 0x81) == 0x81 ? 24 : -1;
}
void Avr::taken(int vector) {
    const auto flag = [&](size_t k, int bit) { go(timers_[k], now_), timers_[k].flags &= ~bit, plan(timers_[k]); };
    switch (vector) {
        case 1: case 2: ram_[EIFR] &= byteOf(~vector); break;
        case 3: case 4: case 5: ram_[PCIFR] &= byteOf(~(1 << (vector - 3))); break;
        case 6: ram_[WDTCSR] &= ram_[WDTCSR] & 8 ? 0x3f : 0x7f; break;  // (it bites the next time)
        case 7: return flag(2, 2);
        case 8: return flag(2, 4);
        case 9: return flag(2, 1);
        case 10: return flag(1, 32);
        case 11: return flag(1, 2);
        case 12: return flag(1, 4);
        case 13: return flag(1, 1);
        case 14: return flag(0, 2);
        case 15: return flag(0, 4);
        case 16: return flag(0, 1);
        case 17: ram_[SPSR] &= 0x7f; break;
        case 20: ram_[UCSR0A] &= 0xbf; break;
        case 21: ram_[ADCSRA] &= 0xef; break;
        default: break;
    }
}

void Avr::dozes() {
    const int how = ram_[SMCR] >> 1 & 7;
    sleeps_ = true, deep_ = how > 1;
    if (how == 1 && (ram_[ADCSRA] & 0xc0) == 0x80) adcStarts(now_);
    if (!deep_) return;
    for (Timer& t : timers_) go(t, now_);
    slept_ = now_;
    for (size_t k : {dTimer0, dTimer1, dSend, dHear, dAdc, dSpi}) due_[k] = kIdle;
    if (how != 3 && how != 7) due_[dTimer2] = kIdle;
}
void Avr::wakes() {
    sleeps_ = false;
    if (!deep_) return;
    const int how = ram_[SMCR] >> 1 & 7;
    if (how < 6) now_ += 16384;  // the crystal has to begin to swing again
    const Cycle gone = now_ - slept_;
    deep_ = false;
    reset_[0] += gone, timers_[0].upTo = timers_[1].upTo = now_;
    if (how == 3 || how == 7) go(timers_[2], now_);
    else reset_[1] += gone, timers_[2].upTo = now_;
    for (Timer& t : timers_) again(t, now_);
    if (sending_ >= 0) due_[dSend] = sendEnds_ += gone;
    adcBase_ += gone, adcEnds_ += gone;
    if (adcStage_ > 0) due_[dAdc] = now_ + 1;
    if (spi_ != Shift::Rest) spiFrom_ += gone, due_[dSpi] = now_ + 1;
    hearken(now_);
}

void Avr::clocks(int shift) {
    for (Timer& t : timers_) go(t, now_ + 1);
    const double was = tick_;
    t0_ = when(now_ + 1), c0_ = now_ + 1, tick_ = static_cast<double>(1 << std::min(shift, 8)) / kHertz;
    for (size_t k : {dEeprom, dDog})  // (these two have a clock of their own)
        if (due_[k] < kIdle && due_[k] > now_) due_[k] = now_ + 1 + static_cast<Cycle>(static_cast<double>(due_[k] - now_) * was / tick_);
    if (due_[dTwi] < kIdle) due_[dTwi] = after(twiAt_);
    for (Timer& t : timers_) again(t, now_ + 1);
    hearken(now_ + 1);
}

// ---- The watchdog ------------------------------------------------------------------------------------------------------------------
void Avr::dogSet() {
    const int v = ram_[WDTCSR], n = (v & 7) | (v >> 2 & 8);
    due_[dDog] = v & 0x48 ? dogFrom_ + cycles(0.016 * (1 << std::min(n, 9))) : kIdle;
}
void Avr::dogOut(int v) {
    const int was = ram_[WDTCSR];
    int       is  = (was & ~0x40) | (v & 0x40) | (v & 0x08);
    if (v & 0x80) is &= ~0x80;
    if ((v & 0x18) == 0x18) dogOpen_ = now_ + 5;
    else if (now_ <= dogOpen_) is = (is & 0xc0) | (v & 0x2f), dogOpen_ = 0;
    ram_[WDTCSR] = byteOf(is);
    if ((is ^ was) & 0x6f) dogFrom_ = now_, dogSet();
    kick();
}
void Avr::dogBites(Cycle at) {
    dogFrom_ = at;
    if (ram_[WDTCSR] & 0x40) {
        ram_[WDTCSR] |= 0x80;
        return dogSet();
    }
    const std::string why = "(the watchdog has restarted the board)\n";
    out_ += why, outAll_ += static_cast<long long>(why.size());
    pins.reboot(when(at));
    over_ = true;
}

// ---- Interrupts from pins ------------------------------------------------------------------------------------------------------------
// A pin of which every edge counts is looked at in each piece of the circuit as soon as that is known. What it did there gets through to
// the rest of the chip two cycles later, and further than that the chip does not go before it has seen the next piece.
void Avr::watches(Cycle at) {
    std::vector<Eye> now;
    const auto       add = [&](int g) {
        const auto same = [g](const Eye& e) { return e.gpio == g; };
        if (std::any_of(now.begin(), now.end(), same)) return;
        if (const auto was = std::find_if(watch_.begin(), watch_.end(), same); was != watch_.end() && was->wired == isWired(g)) return now.push_back(*was);
        now.push_back({g, when(at), isWired(g), false, true});
        level_[static_cast<size_t>(g)] = isWired(g) || pins.level(g, when(at));
    };
    for (int k = 0; k < 2; ++k)
        if ((ram_[EICRA] >> 2 * k & 3) || (ram_[EIMSK] >> k & 1)) add(2 + k);
    for (int port = 0; port < 3; ++port)
        for (int bit = 0; bit < (port == 2 ? 8 : 6); ++bit)
            if (ram_[static_cast<size_t>(PCMSK0 + port)] >> bit & 1) add(gpio(port, bit));
    for (int k = 0; k < 2; ++k)
        if (timers_[static_cast<size_t>(k)].outside) add(4 + k);
    if (((ram_[TIMSK1] & 32) || asked1_) && timers_[1].topIs != 2) add(8);
    watch_ = std::move(now);
    turns_.erase(std::remove_if(turns_.begin(), turns_.end(), [this](const Turn& t) { return std::none_of(watch_.begin(), watch_.end(), [&t](const Eye& e) { return e.gpio == t.gpio && e.wired; }); }), turns_.end());
    look();
    kick();
}
void Avr::look() {
    for (Eye& e : watch_) {
        if (!e.wired || e.upTo > seen_) continue;
        bool& known = level_[static_cast<size_t>(e.gpio)];
        if (!e.known) e.up = known = pins.level(e.gpio, e.upTo), e.known = true, kick();
        for (int k = 0; k < 4; ++k) {  // (in one piece it can go up and down)
            const double t = pins.level(e.gpio, e.upTo) != e.up ? e.upTo : pins.edge(e.gpio, !e.up, e.upTo, seen_);
            if (t > seen_) break;
            turns_.insert(std::upper_bound(turns_.begin(), turns_.end(), t, [](double x, const Turn& y) { return x < y.t; }), {e.gpio, t});
            e.up = !e.up, e.upTo = t;
        }
        e.upTo = seen_;
    }
    turnsDue();
}
void Avr::turnsDue() {
    double first = kNever_;
    for (const Eye& e : watch_)
        if (e.wired) first = std::min(first, e.upTo);
    eyes_ = first < kNever_;
    if (!turns_.empty()) first = turns_.front().t;
    due_[dPins] = first < kNever_ ? after(first) + kSync : kIdle;
}
bool Avr::turned(Cycle at) {
    if (turns_.empty()) return waits();
    const int g = turns_.front().gpio;
    turns_.pop_front();
    turnsDue();
    edges(g, !level_[static_cast<size_t>(g)], at);
    return true;
}
void Avr::edges(int g, bool up, Cycle at) {
    level_[static_cast<size_t>(g)] = up;
    if (g == 2 || g == 3) {
        const int how = ram_[EICRA] >> 2 * (g - 2) & 3;
        if (how == 1 || (how == 2 && !up) || (how == 3 && up)) ram_[EIFR] |= byteOf(1 << (g - 2));
    }
    const int port = g < 8 ? 2 : g < 14 ? 0 : 1, bit = g < 8 ? g : g < 14 ? g - 8 : g - 14;
    if (ram_[static_cast<size_t>(PCMSK0 + port)] >> bit & 1) ram_[PCIFR] |= byteOf(1 << port);
    if (g == 4 || g == 5) {
        Timer& t = timers_[static_cast<size_t>(g - 4)];
        if (t.outside == (up ? 1 : -1) && !stands(t)) t.upTo = at, ticks(t, 1), again(t, at);
    }
    if (g == 8 && timers_[1].topIs != 2 && up == ((ram_[TCCR1B] & 0x40) != 0)) {
        go(timers_[1], at);
        timers_[1].capture = timers_[1].at, timers_[1].flags |= 32;
    }
}

// ---- Ports ------------------------------------------------------------------------------------------------------------------------------
// What a pin does, by all that has a say in it. If that is something new the circuit is told.
void Avr::foot(int g, Cycle at) {
    const int  port = g < 8 ? 2 : g < 14 ? 0 : 1, bit = g < 8 ? g : g < 14 ? g - 8 : g - 14;
    const bool out_ward = (ram_[static_cast<size_t>(DDRB + 3 * port)] >> bit & 1) != 0, high = (ram_[static_cast<size_t>(PORTB + 3 * port)] >> bit & 1) != 0;
    const bool pull = high && !(ram_[MCUCR] & 0x10), spi = (ram_[SPCR] & 0x50) == 0x50;
    Foot       f;
    int        timer = -1, c = 0;
    for (int k = 0; k < 3; ++k)
        for (int i = 0; i < 2; ++i)
            if (kOut[k][i] == g) timer = k, c = i;
    f.how = 1, f.pull = pull;
    if ((g == 18 || g == 19) && (ram_[TWCR] & 4)) f.how = 3, f.high = g == 18 ? sda_ : scl_;
    else if (g == 1 && (ram_[UCSR0B] & 8)) f.how = 5, f.high = true, f.pull = false;
    else if (g == 0 && (ram_[UCSR0B] & 0x10)) f.how = 1;
    else if (spi && g == 12) f.how = 1;
    else if (spi && g == 13 && out_ward) f.how = 5, f.high = (ram_[SPCR] & 8) != 0, f.pull = false;
    else if (spi && g == 11 && out_ward) f.how = 5, f.high = mosi_, f.pull = false;
    else if (out_ward && timer >= 0 && joined(timers_[static_cast<size_t>(timer)], c)) f.pull = false, shape(timers_[static_cast<size_t>(timer)], c, f);
    else if (out_ward) f.how = 2, f.high = high, f.pull = false;
    Foot& was = feet_[static_cast<size_t>(g)];
    if (f.how == was.how && f.pull == was.pull) {
        if (f.how == 4 ? f.hertz == was.hertz && f.share == was.share && std::fabs(std::remainder((f.rises - was.rises) * f.hertz, 1.0)) < 1e-3 : f.how == 1 || f.high == was.high) return;
    }
    if (was.how == 0 && f.how == 1 && !f.pull) return;  // (nothing has been done to it so far)
    const double t = when(at);
    if (f.how == 2 && was.how == 2 && isWired(g) && shines(g, f.high, at)) return void(was = f);
    if (isWired(g) && spi_ == Shift::Rest) {  // (what has been sent so far comes first)
        if (spiBlock_) spiFlush(t);
        spiTells();
    }
    bool told = false;
    switch (f.how) {
        case 1: told = pins.input(g, f.pull ? PinHost::Up : PinHost::None, t); break;
        case 2: told = pins.output(g, f.high, t); break;
        case 3: told = pins.drain(g, !f.high, f.pull ? PinHost::Up : PinHost::None, t); break;
        case 4: told = pins.pulses(g, f.hertz, f.share, f.rises, t); break;
        default: told = pins.wave(g, f.high, was.how == 5 && was.high != f.high ? std::vector<double>{t} : std::vector<double>(), t);
    }
    was = f;
    if (isWired(g)) acted_ = std::max(acted_, t);
    if (told) acted(t);
    if (isWired(g)) return;
    for (const Eye& e : watch_)  // nobody else moves this one
        if (e.gpio == g)
            if (const bool up = pins.level(g, t); up != level_[static_cast<size_t>(g)]) return edges(g, up, at + kSync), kick();
}
void Avr::portOut(int a, int v) {
    const int port = (a - PINB) / 3;
    int       other = ram_[static_cast<size_t>(a)] ^ v;
    if (a == PORTB + 3 * port)
        for (const Shine& s : shines_)
            for (int bit = 0; bit < 8; ++bit)
                if (gpio(port, bit) == s.gpio && ((other & v) >> bit & 1) && !proves(s.gpio, when(now_ + 1))) return kick();
    ram_[static_cast<size_t>(a)] = byteOf(v);
    for (int bit = 0; bit < (port == 2 ? 8 : 6); ++bit)
        if (other >> bit & 1) foot(gpio(port, bit), now_ + 1);
}
int Avr::portIn(int port, int mask) {
    const double t = when(now_) - 0.5 * tick_;  // (what the pin was half a cycle ago has got through)
    if ((wired_[static_cast<size_t>(port)] & mask) && t > seen_) return waits(), kick(), 0;
    int v = 0;
    for (int bit = 0; bit < (port == 2 ? 8 : 6); ++bit)
        if ((mask >> bit & 1) && pins.level(gpio(port, bit), t)) v |= 1 << bit;
    return v;
}

// ---- What the processor reads and writes -------------------------------------------------------------------------------------------------
int Avr::in(int a) {
    std::uint8_t& r = ram_[static_cast<size_t>(a)];
    switch (a) {
        case PINB: case PINC: case PIND: return portIn((a - PINB) / 3, looked_);
        case TIFR0: case TIFR1: case TIFR2: case TCNT0: case OCR0A: case OCR0B: case TCNT1L: case TCNT1H: case ICR1L: case ICR1H:
        case OCR1AL: case OCR1AH: case OCR1BL: case OCR1BH: case TCNT2: case OCR2A: case OCR2B: return timerIn(a);
        case EECR:
            if (now_ > eepromOpen_) r &= 0xfb;
            return r;
        case SPSR: spiRead_ = spiRead_ || (r & 0x80); return r;
        case SPDR:
            if (std::exchange(spiRead_, false)) ram_[SPSR] &= 0x3f;
            return spiIn_;
        case ACSR: return comparator();
        case ADCL: adcLocked_ = !(ram_[ADMUX] & 0x20); return r;
        case ADCH: adcLocked_ = false; return r;
        case UCSR0A: return (r & 0x63) | (got_.empty() ? 0 : 0x80 | got_.front().status);
        case UDR0:
            if (!got_.empty()) heardLast_ = got_.front().byte, got_.pop_front(), kick();
            return heardLast_;
        default: return r;
    }
}
void Avr::bitOut(int a, int bit, bool on) {
    const int  m    = 1 << bit;
    const bool only = a == PINB || a == PINC || a == PIND || (a >= TIFR0 && a <= TIFR2) || a == PCIFR || a == EIFR;  // (what is written as 0 there does nothing)
    if (only) {
        if (on) out(a, m);
        return;
    }
    out(a, on ? ram_[static_cast<size_t>(a)] | m : ram_[static_cast<size_t>(a)] & ~m);
}
void Avr::out(int a, int v) {
    std::uint8_t& r   = ram_[static_cast<size_t>(a)];
    const Cycle   end = now_ + 1;
    switch (a) {
        case PINB: case PINC: case PIND: return portOut(a + 2, ram_[static_cast<size_t>(a + 2)] ^ v);
        case DDRB: case PORTB: case DDRC: case PORTC: case DDRD: case PORTD: return portOut(a, v);
        case TIFR0: case TIFR1: case TIFR2: case TIMSK0: case TIMSK1: case TIMSK2: case GTCCR: case TCCR0A: case TCCR0B: case TCNT0: case OCR0A: case OCR0B:
        case TCCR1A: case TCCR1B: case TCCR1C: case TCNT1L: case TCNT1H: case ICR1L: case ICR1H: case OCR1AL: case OCR1AH: case OCR1BL: case OCR1BH:
        case TCCR2A: case TCCR2B: case TCNT2: case OCR2A: case OCR2B: return timerOut(a, v);
        case PCIFR: case EIFR: r &= byteOf(~v); return kick();
        case EIMSK: case EICRA: case PCMSK0: case PCMSK1: case PCMSK2: r = byteOf(v); return watches(end);
        case PCICR: r = byteOf(v & 7); return kick();
        case EECR: return eepromOut(v);
        case EEARH: r = byteOf(v & 3); return;
        case SPCR:
            r = byteOf(v);
            if (!(v & 0x40)) spi_ = Shift::Rest, due_[dSpi] = kIdle, spiTells();
            for (int g : {13, 11, 12}) foot(g, end);
            return kick();
        case SPSR: r = byteOf((r & 0xc0) | (v & 1)); return;
        case SPDR: return spiOut(v);
        case ACSR: r = byteOf(v & 0xcf); return;
        case MCUCR:
            if ((r ^ v) & 0x10) {
                r = byteOf(v);
                for (int g = 0; g < 20; ++g) foot(g, end);
            }
            r = byteOf(v);
            return;
        case WDTCSR: return dogOut(v);
        case CLKPR:
            if (v == 0x80) clockOpen_ = now_ + 4;
            else if (now_ <= clockOpen_ && !(v & 0x80)) r = byteOf(v & 15), clocks(v & 15), kick();
            return;
        case PRR:
            for (Timer& t : timers_) go(t, end);
            r = byteOf(v);
            for (Timer& t : timers_) modes(t), again(t, end);
            return kick();
        case ADCSRA: case ADCSRB: case ADMUX: return adcOut(a, v);
        case ADCL: case ADCH: return;
        case TWBR: r = byteOf(v); return;
        case TWAR: r = byteOf(v); return twiAttend(when(end));
        case TWAMR: r = byteOf(v & 0xfe); return twiAttend(when(end));
        case TWSR: r = byteOf((r & 0xf8) | (v & 3)); return;
        case TWDR:
            if (ram_[TWCR] & 0x80) r = byteOf(v), ram_[TWCR] &= 0xf7;
            else ram_[TWCR] |= 8;  // (too early: it is not taken)
            return;
        case TWCR: return twiOut(v);
        case UCSR0A: case UCSR0B: case UCSR0C: case UBRR0L: case UBRR0H: case UDR0: return serialOut(a, v);
        default: r = byteOf(v);
    }
}

// ---- Timers -----------------------------------------------------------------------------------------------------------------------------
bool Avr::stands(const Timer& t) const {
    const int held = ram_[GTCCR];
    return (held & 0x80 && held & (t.number == 2 ? 2 : 1)) || (deep_ && (t.number != 2 || (ram_[SMCR] >> 1 & 7) % 4 != 3));
}
void Avr::modes(Timer& t) {
    struct Mode {
        Way      way;
        int      topIs;
        unsigned top;
    };
    static const Mode k8[8]   = {{Way::Count, 0, 0xff}, {Way::Phase, 0, 0xff}, {Way::Count, 1, 0}, {Way::Fast, 0, 0xff}, {Way::Count, 0, 0xff}, {Way::Phase, 1, 0}, {Way::Fast, 0, 0xff}, {Way::Fast, 1, 0}};
    static const Mode k16[16] = {{Way::Count, 0, 0xffff}, {Way::Phase, 0, 0xff}, {Way::Phase, 0, 0x1ff}, {Way::Phase, 0, 0x3ff}, {Way::Count, 1, 0}, {Way::Fast, 0, 0xff}, {Way::Fast, 0, 0x1ff}, {Way::Fast, 0, 0x3ff},
                                 {Way::Exact, 2, 0}, {Way::Exact, 1, 0}, {Way::Phase, 2, 0}, {Way::Phase, 1, 0}, {Way::Count, 2, 0}, {Way::Count, 0, 0xffff}, {Way::Fast, 2, 0}, {Way::Fast, 1, 0}};
    static const int  k01[8] = {-1, 0, 3, 6, 8, 10, -1, -1}, k2[8] = {-1, 0, 3, 5, 6, 7, 8, 10};
    const int  n = t.number, a = ram_[n == 0 ? TCCR0A : n == 1 ? TCCR1A : TCCR2A], b = ram_[n == 0 ? TCCR0B : n == 1 ? TCCR1B : TCCR2B], cs = b & 7;
    const bool off = (ram_[PRR] >> (n == 0 ? 5 : n == 1 ? 3 : 6) & 1) != 0;
    const Mode m   = n == 1 ? k16[(a & 3) | (b >> 1 & 12)] : k8[(a & 3) | (b >> 1 & 4)];
    t.outside = n < 2 && cs >= 6 && !off ? (cs == 7 ? 1 : -1) : 0;
    t.shift   = off ? -1 : n == 2 ? k2[cs] : k01[cs];
    t.com[0] = a >> 6 & 3, t.com[1] = a >> 4 & 3;
    t.way = m.way, t.topIs = m.topIs, t.fixed = m.top;
    if (t.way == Way::Count) t.use = t.later, t.newer = false;  // (nothing is held back then)
    if (t.one()) t.down = false;
}
void Avr::go(Timer& t, Cycle to) {
    if (to <= t.upTo) return;
    const Cycle from = std::exchange(t.upTo, to), r = reset_[t.number == 2];
    if (t.shift < 0 || stands(t)) return;
    if (const Cycle n = ((to - r) >> t.shift) - ((from - r) >> t.shift)) ticks(t, n);
}
// So many ticks go by. A flag is set at the tick with which the counter leaves the number that it stands for.
void Avr::ticks(Timer& t, Cycle n) {
    const int  had   = t.flags;
    const auto match = [&](int c, Cycle times) {
        t.flags |= 2 << c;
        if (t.com[c] == 1) t.level[c] = t.level[c] != (times % 2 != 0);
        else if (t.com[c]) t.level[c] = t.com[c] == 3;
    };
    const auto passed = [&](unsigned lo, unsigned hi) {
        for (int c = 0; c < 2; ++c)
            if (t.use[static_cast<size_t>(c)] >= lo && t.use[static_cast<size_t>(c)] <= hi && !t.blocks) match(c, 1);
        t.blocks = false;
    };
    const auto renew = [&] {
        if (t.newer) t.use = t.later, t.newer = false;
    };
    while (n > 0) {
        if (t.blocks && n > 1) {  // (only the first tick is meant)
            ticks(t, 1), --n;
            continue;
        }
        if (t.one()) {
            const unsigned top = t.top(), end = t.at > top ? t.most : top;
            const Cycle    whole = end - t.at + 1;
            if (n < whole) {
                passed(t.at, t.at + static_cast<unsigned>(n) - 1);
                t.at += static_cast<unsigned>(n);
                break;
            }
            passed(t.at, end);
            if (t.way == Way::Fast || end == t.most) t.flags |= 1;
            if (t.topIs == 2 && end == top) t.flags |= 32;
            n -= whole, t.at = 0;
            if (t.way == Way::Fast) renew();
            const unsigned round = t.top() + 1;
            if (n < round) continue;
            const Cycle rounds = n / round;  // all of them alike
            for (int c = 0; c < 2; ++c)
                if (t.use[static_cast<size_t>(c)] < round) match(c, rounds);
            if (t.way == Way::Fast || round - 1 == t.most) t.flags |= 1;
            if (t.topIs == 2) t.flags |= 32;
            n -= rounds * round;
            continue;
        }
        const unsigned top = std::max(1u, t.top());
        if (!t.down) {
            t.at = std::min(t.at, top);
            if (t.at == 0) {
                t.flags |= 1;
                if (t.way == Way::Exact && t.newer) {
                    passed(0, 0), renew(), t.at = 1, --n;
                    continue;
                }
            }
            const Cycle whole = top - t.at + 1, m = std::min(n, whole);
            passed(t.at, t.at + static_cast<unsigned>(m) - 1);
            t.at += static_cast<unsigned>(m), n -= m;
            if (m < whole) break;
            t.at = top - 1, t.down = t.at > 0;
            if (t.topIs == 2) t.flags |= 32;
            if (t.way == Way::Phase) renew();
        } else {
            const unsigned m = static_cast<unsigned>(std::min<Cycle>(n, t.at));
            passed(t.at - m + 1, t.at);
            t.at -= m, n -= m;
            if (t.at > 0) break;
            t.down = false;
            const unsigned round = 2 * top;
            if (t.newer || n < round) continue;
            const Cycle rounds = n / round;
            for (int c = 0; c < 2; ++c)
                if (const unsigned u = t.use[static_cast<size_t>(c)]; u <= top) match(c, u == 0 || u == top ? rounds : 2 * rounds);
            t.flags |= t.topIs == 2 ? 33 : 1;
            n -= rounds * round;
        }
    }
    if ((t.flags & ~had & adcWants(t)) && adcStage_ == 0) adcBase_ = t.upTo, adcStarts(t.upTo);
}
Avr::Cycle Avr::leaves(const Timer& t, unsigned v) const {
    if (t.one()) {
        const unsigned top = t.top(), end = t.at > top ? t.most : top;
        if (v >= t.at && v <= end) return v - t.at + 1;
        return v <= top && v < t.at ? static_cast<Cycle>(end - t.at) + 2 + v : kIdle;
    }
    const unsigned top = std::max(1u, t.top()), at = std::min(t.at, top);
    if (t.down && v <= t.at) return t.at - v + 1;  // (its top may have been lowered while it was above it)
    if (v > top) return kIdle;
    return t.down ? t.at + v + 1 : v >= at ? v - at + 1 : 2 * top - at - v + 1;
}
Avr::Cycle Avr::tickAfter(const Timer& t, Cycle n) const {
    const Cycle r = reset_[t.number == 2];
    return n >= kIdle ? kIdle : r + ((((t.upTo - r) >> t.shift) + n) << t.shift);
}
// When does something happen by itself that somebody would notice?
void Avr::plan(Timer& t) {
    Cycle& due = due_[static_cast<size_t>(t.number)];
    due        = kIdle;
    if (t.shift < 0 || stands(t)) return;
    const int      wanted = (ram_[static_cast<size_t>(TIMSK0 + t.number)] | adcWants(t)) & ~t.flags;
    const unsigned top    = t.top(), end = !t.one() ? std::max(1u, top) : t.at > top ? t.most : top;
    Cycle          first  = kIdle;
    const auto     at     = [&](unsigned v) { first = std::min(first, leaves(t, v)); };
    if (wanted & 2) at(t.use[0]);
    if (wanted & 4) at(t.use[1]);
    if (wanted & 1) {
        if (!t.one()) at(0);
        else if (t.way == Way::Fast || end == t.most) at(end);
    }
    if ((wanted & 32) && t.topIs == 2) at(end);
    for (int c = 0; c < 2; ++c) {
        const int      g   = kOut[t.number][c];
        const unsigned use = t.use[static_cast<size_t>(c)];
        if (!joined(t, c) || !(ram_[static_cast<size_t>(g < 8 ? DDRD : DDRB)] >> (g & 7) & 1)) continue;
        if (t.com[c] == 1 ? use > top : t.way == Way::Count && t.level[c] != (t.com[c] == 3)) at(use);  // (what changes again and again are pulses: shape())
    }
    if (t.blocks) first = 1;
    if (t.newer) at(t.way == Way::Exact ? 0 : end);
    if (first < kIdle) due = tickAfter(t, first);
}
bool Avr::joined(const Timer& t, int c) {
    if (t.com[c] == 0) return false;
    return t.way == Way::Count || t.com[c] != 1 || (c == 0 && (t.topIs == 1 || (t.way == Way::Fast && t.topIs == 2)));
}
// Pulses go on by themselves: where one of them rises, and how long they are, is all that the circuit has to know.
void Avr::shape(const Timer& t, int c, Foot& f) const {
    const unsigned top = t.one() ? t.top() : std::max(1u, t.top()), use = t.use[static_cast<size_t>(c)], now = t.one() || t.down ? t.at : std::min(t.at, top);
    const int      com = t.com[c];
    const bool     still = t.shift < 0 || stands(t);
    const double   tick = still ? 0.0 : tick_ * static_cast<double>(1 << t.shift);
    f.how = 2;
    if (com == 1 || t.way == Way::Count) {
        f.high = t.level[c];
        if (com != 1 || still || use > t.top()) return;  // (until the next match)
        const double each = t.one() ? (top + 1.0) * tick : 2.0 * top * tick;  // it changes once in this time
        f.how = 4, f.share = 0.5, f.hertz = 0.5 / each;
        f.rises = when(tickAfter(t, leaves(t, use))) + (t.level[c] ? each : 0.0);
        return;
    }
    const bool wrong = com == 3;  // the other way round
    if (use >= top || (use == 0 && !t.one())) {
        f.high = (use >= top) != wrong;
        return;
    }
    if (still) {
        f.high = (t.down ? now < use : now <= use) != wrong;
        return;
    }
    f.how = 4;
    const double share = t.one() ? (use + 1.0) / (top + 1.0) : static_cast<double>(use) / top;
    f.hertz = 1.0 / ((t.one() ? top + 1.0 : 2.0 * top) * tick), f.share = wrong ? 1.0 - share : share;
    Cycle n;
    if (t.one()) n = wrong ? leaves(t, use) : leaves(t, now > top ? t.most : top);
    else if (wrong) n = t.down ? now + use + 1 : now <= use ? use - now + 1 : 2 * top - now + use + 1;
    else n = !t.down ? 2 * top - now - use + 1 : now >= use ? now - use + 1 : now + 2 * top - use + 1;
    f.rises = when(tickAfter(t, n));
}
int Avr::timerIn(int a) {
    const int n = a >= TIFR0 && a <= TIFR2 ? a - TIFR0 : a >= TCCR2A ? 2 : a >= TCCR1A ? 1 : 0;
    Timer&    t = timers_[static_cast<size_t>(n)];
    go(t, now_);
    switch (a) {
        case TIFR1:
            if (!asked1_) asked1_ = true, watches(now_);
            return t.flags & 0x27;
        case TIFR0: case TIFR2: return t.flags & 7;
        case TCNT0: case TCNT2: return static_cast<int>(t.at);
        case TCNT1L: half_ = static_cast<int>(t.at >> 8); return static_cast<int>(t.at & 255);
        case ICR1L: half_ = static_cast<int>(t.capture >> 8); return static_cast<int>(t.capture & 255);
        case TCNT1H: case ICR1H: return half_;
        case OCR0A: case OCR2A: return static_cast<int>(t.later[0]);
        case OCR0B: case OCR2B: return static_cast<int>(t.later[1]);
        case OCR1AL: return static_cast<int>(t.later[0] & 255);
        case OCR1AH: return static_cast<int>(t.later[0] >> 8);
        case OCR1BL: return static_cast<int>(t.later[1] & 255);
        default: return static_cast<int>(t.later[1] >> 8);
    }
}
void Avr::timerOut(int a, int v) {
    const Cycle at = now_ + 1;
    if (a == GTCCR) {
        const int was = ram_[GTCCR];
        for (Timer& t : timers_) go(t, at);
        for (int k = 0; k < 2; ++k)
            if (((v | was) >> k & 1)) reset_[k] = at;
        ram_[GTCCR] = byteOf(v & 0x80 ? v & 0x83 : 0);
        for (Timer& t : timers_) again(t, at);
        return kick();
    }
    const int n = a >= TIFR0 && a <= TIFR2 ? a - TIFR0 : a >= TIMSK0 && a <= TIMSK2 ? a - TIMSK0 : a >= TCCR2A ? 2 : a >= TCCR1A ? 1 : 0;
    Timer&    t = timers_[static_cast<size_t>(n)];
    if (a == TCNT1H || a == ICR1H || a == OCR1AH || a == OCR1BH) return void(half_ = v);
    go(t, at);
    const auto compare = [&](size_t c, int x) {
        t.later[c] = static_cast<unsigned>(x);
        if (t.way == Way::Count) t.use[c] = t.later[c];
        else t.newer = t.later != t.use;
    };
    const auto force = [&](int bits) {  // as if it matched now
        for (int c = 0; c < 2; ++c)
            if ((bits >> (7 - c) & 1) && t.way == Way::Count && t.com[c]) t.level[c] = t.com[c] == 1 ? !t.level[c] : t.com[c] == 3;
    };
    switch (a) {
        case TIFR0: case TIFR1: case TIFR2: t.flags &= ~v; break;
        case TIMSK0: case TIMSK1: case TIMSK2:
            ram_[static_cast<size_t>(a)] = byteOf(v);
            if (n == 1) watches(at);
            break;
        case TCNT0: case TCNT2: t.at = static_cast<unsigned>(v), t.down = false, t.blocks = true; break;
        case TCNT1L: t.at = static_cast<unsigned>(half_ << 8 | v), t.down = false, t.blocks = true; break;
        case ICR1L: t.capture = static_cast<unsigned>(half_ << 8 | v); break;
        case OCR0A: case OCR2A: compare(0, v); break;
        case OCR0B: case OCR2B: compare(1, v); break;
        case OCR1AL: compare(0, half_ << 8 | v); break;
        case OCR1BL: compare(1, half_ << 8 | v); break;
        case TCCR1C: force(v); break;
        default: {
            const int outside = t.outside, topIs = t.topIs;
            const bool strobes = a == TCCR0B || a == TCCR2B;
            ram_[static_cast<size_t>(a)] = byteOf(strobes ? v & 0x0f : v);
            modes(t);
            if (strobes) force(v);
            if (t.outside != outside || t.topIs != topIs) watches(at);
        }
    }
    again(t, at);
    kick();
}

// ---- SPI --------------------------------------------------------------------------------------------------------------------------------
int Avr::spiBitCycles() const {
    static const int k[4] = {4, 16, 64, 128};
    return k[ram_[SPCR] & 3] / (ram_[SPSR] & 1 ? 2 : 1);
}
bool Avr::spiQuick() const {
    const double each = 8.0 * spiBitCycles() * tick_;
    return pins.quick(13, each) && pins.quick(11, each) && pins.quick(12, each);
}
int Avr::spiHeard(int b) const {  // what the others take it for
    if (!(ram_[SPCR] & 0x20)) return b;
    int r = 0;
    for (int i = 0; i < 8; ++i) r |= (b >> i & 1) << (7 - i);
    return r;
}
void Avr::spiOut(int byte) {
    if (std::exchange(spiRead_, false)) ram_[SPSR] &= 0x3f;
    if ((ram_[SPCR] & 0x50) != 0x50) return;  // (switched off, or a slave whom nobody calls)
    if (spi_ != Shift::Rest) return void(ram_[SPSR] |= 0x40);
    spiByte_ = byte, spiFrom_ = now_ + 1, spi_ = Shift::Asks, spiAsk_.reset();
    due_[dSpi] = spiFrom_;
    kick();
}
bool Avr::spiGoes(Cycle at) {
    const int    n     = spiBitCycles();
    const double begin = when(spiFrom_);
    const bool   late  = (ram_[SPCR] & 4) != 0, lowest = (ram_[SPCR] & 0x20) != 0, idle = (ram_[SPCR] & 8) != 0;
    if (spi_ == Shift::Asks) {
        const bool quick = spiQuick();
        const Hub* h     = pins.hub();
        // A pin has been moved since, perhaps a chip select: who is meant now? And what does he say next, if only what is known beforehand counts?
        const auto lost = [h](const Listener* x) { return !h->here(x) || !x->ready(); };  // (or has he lost his supply meanwhile?)
        if (quick && h && (spiKnown_ <= acted_ || (spiKnown_ < begin && ((spiUnsure_ && spiTaken_ >= spiOffer_.bytes.size()) || std::any_of(spiWho_.begin(), spiWho_.end(), lost))))) {
            if (!spiAsk_) {
                spiFlush(begin);
                spiAsk_ = std::make_shared<Block>();
                pins.when(begin, [b = spiAsk_, host = &pins] {
                    spiMeant(*host, *b);
                    if (b->who.size() == 1) b->offer = b->who.front()->offers();
                    b->done = true;
                });
                acted(begin);
            }
            if (!spiAsk_->done) return waits();
            if (isWired(12) && !looks(begin)) return false;
            spiWho_ = spiAsk_->who, spiBesides_ = spiAsk_->besides, spiDeaf_ = spiAsk_->deaf, spiReaches_ = spiAsk_->reaches, spiProven_ = !spiAsk_->failed, spiKnown_ = begin;
            spiOffer_ = spiAsk_->offer, spiTaken_ = 0, spiIdle_ = pins.level(12, begin);
            spiAsk_.reset();
        }
        const double each = n * tick_;
        const int    way  = ram_[SPCR] & 0x2c;
        if (quick && h && spiProven_) {
            // Only levels that have been seen to get through: a wire that leads nowhere looks like one over which only ones come.
            const bool certain = spiTaken_ < spiOffer_.bytes.size() && (spiTaken_ == 0 || spiOver_ < spiOffer_.until);
            const auto through = [&](int shown) {
                const bool hears = std::find(spiDeaf_.begin(), spiDeaf_.end(), 0) != spiDeaf_.end(), asks = isWired(12) && std::find(spiReaches_.begin(), spiReaches_.end(), 1) != spiReaches_.end();
                if (hears && (spiLevels(spiHeard(spiByte_)) & ~(shown >> 2)) != 0) return false;
                return !asks || (shown & 3) == 3 || (certain && (spiLevels(static_cast<unsigned char>(spiOffer_.bytes[spiTaken_])) & ~shown) == 0);
            };
            for (const Trust& l : spiTrusts_)
                if (l.who == spiWho_ && through(l.shown) && l.address == way && l.hub == h->id && l.each < 1.01 * each && begin <= l.until && std::all_of(l.who.begin(), l.who.end(), [h](const Listener* x) { return h->here(x) && x->ready() && x->atOnce(1); })) {
                    const double end     = begin + 8.0 * each;
                    const bool   replies = isWired(12) && std::find(spiReaches_.begin(), spiReaches_.end(), 1) != spiReaches_.end();
                    for (int g : {13, 11, 12}) pins.hurries(g, 8.0 * each, 8.0 * spiBitCycles() * tick_, begin, end);
                    due_[dSpi] = spiFrom_ + static_cast<Cycle>(8 * n);
                    if (replies && !certain) {  // what comes back is only known when it is there
                        spiFlush(begin);
                        spiReply_ = std::make_shared<Block>();
                        spiReply_->who = spiWho_, spiReply_->besides = spiBesides_, spiReply_->hub = h->id, spiReply_->deaf = spiDeaf_, spiReply_->reaches = spiReaches_;
                        pins.when(end, [b = spiReply_, byte = spiHeard(spiByte_), end, host = &pins] {
                            b->done = true;
                            if (const Hub* there = host->hub(); !there || there->id != b->hub) spiMeant(*host, *b);
                            for (Listener* x : b->besides) x->swaps(byte, end);
                            for (size_t q = 0; q < b->who.size(); ++q) {
                                Listener* const x    = b->who[q];
                                const int       back = x->swaps(b->deaf[q] == 1 ? spiOwn(*x) : byte, end);
                                if (b->reaches[q]) b->byte &= back;
                                x->told = end;
                            }
                            if (b->who.size() == 1) b->offer = b->who.front()->offers();
                        });
                        acted(end), spiOver_ = end;
                        return spi_ = Shift::Hears, true;
                    }
                    spiIn_ = replies ? spiHeard(static_cast<unsigned char>(spiOffer_.bytes[spiTaken_++])) : spiIdle_ ? 0xff : 0;
                    if (!spiOffer_.blind && spiByte_ != 0xff) spiTaken_ = spiOffer_.bytes.size();
                    spiOver_ = end;
                    if (!spiBlock_) {
                        spiBlock_ = std::make_shared<Block>();
                        spiBlock_->who = spiWho_, spiBlock_->besides = spiBesides_, spiBlock_->hub = h->id, spiBlock_->deaf = spiDeaf_, spiBlock_->reaches = spiReaches_;
                        due_[dFlush] = spiFrom_ + cycles(kBatch);
                    }
                    spiBlock_->bytes += static_cast<char>(spiHeard(spiByte_)), spiBlock_->times.push_back(end);
                    return spi_ = Shift::Knows, true;
                }
        }
        // Edge by edge: all of them are known beforehand.
        spiFlush(begin), spiOffer_ = {}, spiTaken_ = 0;
        std::vector<double> clock, data;
        const double        half = 0.5 * each;
        bool                level = mosi_;
        for (int i = 0; i < 8; ++i) {
            const bool b = (spiByte_ >> (lowest ? i : 7 - i) & 1) != 0;
            if (b != level) data.push_back(begin + (late ? 2 * i + 1 : 2 * i) * half), level = b;
            clock.push_back(begin + (2 * i + 1) * half), clock.push_back(begin + (2 * i + 2) * half);
        }
        bool told = false;
        if (feet_[13].how == 5) told = pins.wave(13, idle, clock, begin);
        if (feet_[11].how == 5 && !data.empty()) told = pins.wave(11, mosi_, data, begin) || told;
        mosi_ = level, feet_[11].high = level;
        if (told) acted(begin);
        spiIn_ = isWired(12) ? 0 : pins.level(12, begin) ? 0xff : 0;
        spi_ = Shift::Bits, spiBit_ = isWired(12) ? 0 : 8;
        due_[dSpi] = spiBit_ == 8 ? spiFrom_ + static_cast<Cycle>(8 * n) : spiFrom_ + static_cast<Cycle>(late ? n : n / 2);
        return true;
    }
    if (spi_ == Shift::Knows) return spiEnds(), true;
    if (spi_ == Shift::Hears) {
        if (!spiReply_->done) return waits();
        spiIn_ = spiHeard(spiReply_->byte), spiOffer_ = spiReply_->offer, spiTaken_ = 0;
        spiReply_.reset();
        return spiEnds(), true;
    }
    if (spiBit_ < 8) {  // both sides read
        const double t = when(at);
        if (!looks(t)) return false;
        if (pins.level(12, t)) spiIn_ |= 1 << (lowest ? spiBit_ : 7 - spiBit_);
        ++spiBit_;
        due_[dSpi] = spiFrom_ + static_cast<Cycle>(spiBit_ == 8 ? 8 * n : late ? (spiBit_ + 1) * n : spiBit_ * n + n / 2);
        return true;
    }
    // Have those who are meant understood the same?
    if (const Hub* h = pins.hub(); h && spiProven_ && spiQuick() && spiKnown_ > acted_) {
        if (!looks(when(at))) return false;
        const int    want = spiHeard(spiByte_), got = spiHeard(spiIn_), way = ram_[SPCR] & 0x2c;
        const double each = n * tick_;
        Trust*       l    = nullptr;
        for (Trust& x : spiTrusts_)
            if (x.who == spiWho_ && x.address == way) l = &x;
        const bool goesOn = l && l->hub == h->id && l->quickest < 1.01 * each;
        int        shown  = goesOn ? l->shown : 0;
        bool       same = true, asked = false;
        for (size_t q = 0; q < spiWho_.size() && same; ++q) {
            const Listener* const one  = spiWho_[q];
            const bool            back = isWired(12) && spiReaches_[q];
            int                   k    = 0;
            if (asked = asked || back; spiDeaf_[q] == 2) {
                shown |= back ? 2 : 0, same = !back || got == 0xff;
                continue;
            }
            for (auto i = h->notes.rbegin(); i != h->notes.rend() && i->at >= begin; ++i) {
                if (i->who != one) continue;
                if (++k > 1 || i->byte != (spiDeaf_[q] ? spiOwn(*one) : want) || (back && ((got ^ i->back) & i->driven) != 0)) same = false;
                shown |= (spiDeaf_[q] ? 0 : spiLevels(i->byte) << 2) | (back ? spiLevels(i->back, i->driven) : 0);
            }
            same = same && k == 1;
        }
        if (same) {
            if (!l) {
                if (spiTrusts_.size() > 15) spiTrusts_.erase(spiTrusts_.begin());
                spiTrusts_.emplace_back(), l = &spiTrusts_.back(), l->who = spiWho_, l->address = way;
            }
            if (!goesOn) l->quickest = each;
            l->hub = h->id, l->shown = shown, l->each = each, l->until = when(at) + kTrust;
            spiUnsure_ = asked && (shown & 3) != 3;
        }
    }
    return spiEnds(), true;
}
void Avr::spiEnds() {
    if (spiSaid_.empty()) spiSaidAt_ = when(spiFrom_);
    if (spiSaid_.size() < 4000) spiSaid_ += static_cast<char>(spiByte_), spiGot_ += static_cast<char>(spiIn_);
    spi_ = Shift::Rest, due_[dSpi] = kIdle;
    ram_[SPSR] |= 0x80;
}
// Who is meant by what goes out now: whose chip select is down.
void Avr::spiMeant(const PinHost& host, Block& b) {
    const auto &there = host.at(11), &from = host.from(12);
    b.who.clear(), b.besides.clear(), b.deaf.clear(), b.reaches.clear();
    for (Listener* l : host.at(13)) {
        const bool both = std::find(there.begin(), there.end(), l) != there.end();
        if (l->chosen()) b.who.push_back(l), b.deaf.push_back(l->numb() ? 2 : !both), b.reaches.push_back(std::find(from.begin(), from.end(), l) != from.end()), b.failed = b.failed || (!both && !l->numb() && l->atInput() < 0);
        else if (l->shifts() && both) b.besides.push_back(l);
    }
}
// Hands over what has been sent without its edges.
void Avr::spiFlush(double t) {
    due_[dFlush] = kIdle;
    if (!spiBlock_) return;
    pins.when(t, [b = std::move(spiBlock_), host = &pins] {
        if (const Hub* h = host->hub(); !h || h->id != b->hub) spiMeant(*host, *b);  // (the circuit has become another one meanwhile: whoever is there now)
        for (size_t k = 0; k < b->bytes.size(); ++k) {
            const int byte = static_cast<unsigned char>(b->bytes[k]);
            for (size_t q = 0; q < b->who.size(); ++q) b->who[q]->swaps(b->deaf[q] == 1 ? spiOwn(*b->who[q]) : byte, b->times[k]);
            for (Listener* l : b->besides) l->swaps(byte, b->times[k]);
        }
        for (Listener* l : b->who) l->told = b->times.back();
    });
    spiBlock_.reset();
    acted(t);
}
void Avr::spiTells() {
    if (spiSaid_.empty()) return;
    Spoken s{spiSaidAt_, 'S', 13, -1, false, 0, std::move(spiSaid_)};
    if (!spiWho_.empty()) s.who = spiWho_.front();
    pins.spoke(s);
    if (isWired(12)) s.read = true, s.bytes = std::move(spiGot_), s.size = 0, pins.spoke(s);
    spiSaid_.clear(), spiGot_.clear();
}

// ---- Strings of lights ------------------------------------------------------------------------------------------------------------------
// Each bit is a pulse, a long one or a short one, and 24 of them make a colour. When the string has understood a byte from its edges the
// next ones are read here, by the same rule, and handed over in one go. (hears() and the pauses: Lights in signals.cpp)
Avr::Shine* Avr::shine(int g) {
    for (Shine& s : shines_)
        if (s.gpio == g) return &s;
    return nullptr;
}
// Before a new byte begins: has the string understood those that went over the wire? false: the circuit is not that far.
bool Avr::proves(int g, double t) {
    Shine* s = shine(g);
    if (!s || s->bits || s->sent.empty() || t - s->fell > kDark || t <= s->until) return true;
    if (!looks(t)) return false;
    const Hub* h = pins.hub();
    if (!h || h->id != s->hub) return true;
    const bool same = std::all_of(s->who.begin(), s->who.end(), [&](const Listener* one) {
        size_t k = s->sent.size();
        for (auto n = h->notes.rbegin(); n != h->notes.rend() && n->at >= s->since; ++n)
            if (n->who == one && (k == 0 || static_cast<unsigned char>(s->sent[--k]) != n->byte)) return false;
        return k == 0;
    });
    if (same) s->until = t + kTrust;
    s->sent.clear(), s->since = t;
    return true;
}
bool Avr::shines(int g, bool high, Cycle at) {
    const double t = when(at);
    Shine*       s = shine(g);
    if (high) {
        const Hub*  h     = pins.hub();
        const auto& there = pins.at(g);
        const bool  fit   = h && !there.empty() && std::all_of(there.begin(), there.end(), [](const Listener* l) { return l->speaks() == 'L' && l->ready() && l->atOnce(1); }) && pins.quick(g, 1e-5);
        if (!fit) {
            if (s) shines_.erase(shines_.begin() + (s - shines_.data()));
            return false;
        }
        if (!s) shines_.emplace_back(), s = &shines_.back(), s->gpio = g;
        if (s->hub != h->id || s->who != there) *s = Shine(), s->gpio = g, s->hub = h->id, s->who = there;
        if (t - s->fell > kDark) {  // a new picture
            s->bits = s->byte = 0, s->began = s->since = t;
            s->sent.clear(), s->said.clear();
        }
        s->high = true, s->rose = t;
        if (s->bits == 0) s->hidden = t <= s->until;
        if (s->hidden) due_[dShine] = at + cycles(4e-6), kick();
        return s->hidden;
    }
    if (!s || !s->high) return false;
    s->high = false, s->fell = t;
    s->byte = (s->byte << 1 | (t - s->rose > 6e-7 ? 1 : 0)) & 255;
    if (++s->bits == 8) {
        s->bits = 0;
        if (s->said.size() < 4000) s->said += static_cast<char>(s->byte);
        (s->hidden ? s->bytes : s->sent) += static_cast<char>(s->byte);
        if (s->hidden) pins.hurries(g, 1e-5, 1e-5, t - 1e-5, t);
    }
    // (A pause of 0.3 ms would end the picture: so they must not come much later than they were sent.)
    if (s->hidden && s->bytes.size() >= 10) handsOver(*s, t);
    due_[dShine] = at + cycles(kDark), kick();
    if (s->hidden && !s->bytes.empty()) due_[dShine] = at + cycles(2e-5);
    return s->hidden;
}
void Avr::handsOver(Shine& s, double t) {
    if (s.bytes.empty()) return;
    pins.when(t, [who = s.who, id = s.hub, bytes = std::exchange(s.bytes, std::string()), host = &pins, t] {
        const Hub* h = host->hub();
        if (!h || h->id != id) return;
        for (Listener* l : who)
            if (!h->here(l)) return;
        for (char b : bytes)
            for (Listener* l : who) l->hears(static_cast<unsigned char>(b), t);
        for (Listener* l : who) l->told = t;
    });
    acted(t);
}
// For a while nothing has happened at such a pin.
void Avr::shineEnds(Cycle at) {
    const double t = when(at);
    due_[dShine]   = kIdle;
    for (Shine& s : shines_) {
        if (s.high && s.hidden) {  // so long is no pulse of theirs: it is something else after all
            s.hidden = false, s.until = -1.0, s.bits = s.byte = 0;
            handsOver(s, t);
            if (pins.output(s.gpio, true, t)) acted(t);
            continue;
        }
        handsOver(s, t);
        if (s.high || s.said.empty()) continue;
        if (t - s.fell < 0.99 * kDark) {
            due_[dShine] = std::min(due_[dShine], after(s.fell + kDark));
            continue;
        }
        Spoken what{s.began, 'L', s.gpio, -1, false, 0, std::exchange(s.said, std::string())};
        what.who = s.who.empty() ? nullptr : s.who.front();
        pins.spoke(std::move(what));
    }
}

// ---- The serial port ----------------------------------------------------------------------------------------------------------------------
double Avr::bitTime() const { return (ram_[UCSR0A] & 2 ? 8.0 : 16.0) * ((ram_[UBRR0H] & 15) * 256 + ram_[UBRR0L] + 1) * tick_; }
int    Avr::frame() const {
    const int c = ram_[UCSR0C], parity = c >> 4 & 3;
    return 5 + (c >> 1 & 3) + ((parity == 2 ? 2 : parity == 3 ? 1 : 0) << 4) + ((c & 8 ? 2 : 1) << 8);
}
Avr::Cycle Avr::frameCycles() const {
    const int n = frame();
    return static_cast<Cycle>((1 + (n & 15) + (n >> 4 & 3 ? 1 : 0) + (n >> 8)) * (ram_[UCSR0A] & 2 ? 8 : 16) * ((ram_[UBRR0H] & 15) * 256 + ram_[UBRR0L] + 1));
}
void Avr::serialOut(int a, int v) {
    std::uint8_t& r   = ram_[static_cast<size_t>(a)];
    const int     was = r;
    const Cycle   end = now_ + 1;
    switch (a) {
        case UCSR0A:
            r = byteOf((r & 0x60 & ~(v & 0x40)) | (v & 3));
            if ((was ^ v) & 2) hearken(end);
            break;
        case UCSR0B:
            r = byteOf(v);
            if ((was ^ v) & 0x18) {
                if (!(v & 0x10)) got_.clear();
                foot(0, end), foot(1, end);
                if ((was ^ v) & 0x10) hearken(end);
            }
            break;
        case UDR0:
            if (!(ram_[UCSR0B] & 8) || !(ram_[UCSR0A] & 0x20)) return;
            if (sending_ < 0) sends(v, end);
            else held_ = v, ram_[UCSR0A] &= 0xdf;
            break;
        default:
            r = byteOf(v);
            if (was != v && a != UBRR0H) hearken(end);
    }
    kick();
}
void Avr::sends(int byte, Cycle from) {
    sending_ = byte, sendEnds_ = from + frameCycles(), due_[dSend] = sendEnds_;
    if (!isWired(1)) return;
    std::vector<double> edges;
    const double        t = when(from);
    serialEdges(std::string(1, static_cast<char>(byte)), 1.0 / bitTime(), frame(), t, edges);
    if (pins.wave(1, true, edges, t)) acted(t);
    if (spoken_.empty()) spokenAt_ = t;
    spoken_ += static_cast<char>(byte);
    if (byte == '\n' || spoken_.size() >= 48) tells();
}
void Avr::tells() {
    if (!spoken_.empty()) pins.spoke({spokenAt_, 'U', 1, static_cast<int>(1.0 / bitTime() + 0.5), false, 0, std::move(spoken_)});
    spoken_.clear();
}
void Avr::hearken(Cycle at) {
    const int n = frame();
    Listening l;
    l.gpio = ram_[UCSR0B] & 0x10 ? 0 : -1, l.baud = 1.0 / bitTime(), l.bits = std::min(8, n & 15), l.parity = n >> 4 & 3;
    pins.hearken(0, l, when(at));
    hearsNext(at);
}
void Avr::hearsNext(Cycle at) {
    Cycle next = kIdle;
    if ((ram_[UCSR0B] & 0x10) && !deep_) {
        if (!typed_.empty()) next = std::max(at, typedNext_);
        if (isWired(0)) next = std::min(next, std::max(at, after(pins.soonest(0))));
    }
    due_[dHear] = next;
}
bool Avr::hears(Cycle at) {
    if (isWired(0)) {
        const double t = when(at);
        if (!looks(t)) return false;
        if (pins.listen(0, t, false) < t) return waits();
        if (Inbox* in = pins.heard(0))
            for (; !in->got.empty() && in->got.front().at <= t; in->got.pop_front()) receives(in->got.front().byte, in->got.front().broken);
    }
    if (!typed_.empty() && typedNext_ <= at) {
        receives(static_cast<unsigned char>(typed_[0]), false);
        typed_.erase(0, 1), typedNext_ = at + frameCycles();
    }
    hearsNext(at + 1);
    return true;
}
void Avr::receives(int byte, bool broken) {
    bool lost = false;
    if (got_.size() > 2) got_.pop_back(), lost = true;  // (two wait in it, and one more where the bits come in)
    got_.push_back({byte, (broken ? (frame() >> 4 & 3 ? 4 : 16) : 0) | (lost ? 8 : 0)});
}
void Avr::type(const std::string& text) {
    typed_ += text;
    hearsNext(now_);
}

// ---- I²C ------------------------------------------------------------------------------------------------------------------------------------
double Avr::twiBit() const { return (16.0 + 2.0 * ram_[TWBR] * (1 << 2 * (ram_[TWSR] & 3))) * tick_; }
void   Avr::twiLines(bool sda, bool scl, double t) {
    const bool a = sda != sda_, b = scl != scl_;
    sda_ = sda, scl_ = scl;
    const PinHost::Pull up = ram_[MCUCR] & 0x10 ? PinHost::None : PinHost::Up;
    for (int g : {18, 19}) {
        if (!(g == 18 ? a : b)) continue;
        Foot& f = feet_[static_cast<size_t>(g)];
        if (f.how != 3) continue;
        f.high = g == 18 ? sda : scl;
        if (pins.drain(g, !f.high, f.pull ? up : PinHost::None, t)) acted(t);
    }
}
bool Avr::twiQuick() const { return pins.quick(18, twiBit()) && pins.quick(19, twiBit()) && pins.hub(); }
void Avr::twiDone(int status) {
    ram_[TWSR] = byteOf((ram_[TWSR] & 3) | status), ram_[TWCR] |= 0x80;
    twi_ = Phase::Rest, twiJob_ = Job::None, due_[dTwi] = kIdle;
}
void Avr::twiOut(int v) {
    const int    was = ram_[TWCR];
    const Cycle  end = now_ + 1;
    const double t   = when(end);
    ram_[TWCR] = byteOf((v & 0x75) | (was & 8) | (v & 0x80 ? 0 : was & 0x80));
    kick();
    if (!(v & 4)) {  // switched off: it lets go of everything
        if (!(was & 4)) return;
        sda_ = scl_ = true, twiHeld_ = twiHidden_ = twiOwes_ = false, twi_ = Phase::Rest, twiJob_ = Job::None, due_[dTwi] = kIdle, twiBlock_.reset();
        twiAttend(t);
        return foot(18, end), foot(19, end);
    }
    if (!(was & 4)) foot(18, end), foot(19, end);
    twiAttend(t);
    twiAnswer(v, t);
    if (twi_ == Phase::Rest && ((v & 0x80) || !(was & 0x80))) twiJob(t);
}
// ---- ... as one that others call
// Whom the board's hardware listens for: TWAR, TWAMR, and whether it is switched on at all.
void Avr::twiAttend(double t) {
    const int as = ram_[TWCR] & 4 ? ram_[TWAR] >> 1 | (ram_[TWAMR] >> 1) << 8 | (ram_[TWAR] & 1) << 16 : -1;
    if (as == twiAs_) return;
    twiAs_ = as, twiCalls_ = 0, twiCalled_ = false, twiAcks_ = true, twiSince_ = t;
    const PinHost::Pull up = ram_[MCUCR] & 0x10 ? PinHost::None : PinHost::Up;
    if (pins.attends(0, 18, 19, as < 0 ? -1 : as & 0x7f, as < 0 ? 0 : as >> 8 & 0x7f, as >= 0 && (as >> 16) != 0, up, t)) acted(t);
    twiListens();
}
// The program has written TWCR. With TWINT it lets a report go that stood there: the hardware goes on, by TWEA and with the byte in
// TWDR. TWSTO at that moment does not send a STOP: the chip forgets that it was called. Without a report only TWEA counts.
void Avr::twiAnswer(int v, double t) {
    if (twiAs_ < 0) return;
    const bool acks = (v & 0x40) != 0;
    if (twiCalled_ && (v & 0x80)) {
        if (v & 0x10) twiAs_ = -1, twiAttend(t);
        twiCalled_ = false;
        if (acks != twiAcks_ || !(v & 0x10)) {
            if (pins.answers(0, acks, v & 0x10 ? -1 : ram_[TWDR], t)) acted(t);
        }
        twiAcks_ = acks;
        twiListens();
    } else if (acks != twiAcks_) {
        twiAcks_ = acks;
        if (pins.answers(0, acks, -1, t)) acted(t);
    }
}
// Is there anything to wait for? While somebody could call, the chip goes no further than it has seen the circuit. (Whether anybody
// could is known once the circuit has been seen beyond the moment at which the hardware began to listen.)
void Avr::twiListens() {
    twiEars_ = twiAs_ >= 0 && !twiCalled_ && (seen_ <= twiSince_ || pins.callable());
    if (!twiEars_) {
        due_[dCall] = kIdle;
        return;
    }
    const PinHost::Called* const e = pins.called(0);
    due_[dCall] = e && e->number != twiCalls_ ? std::max(now_, after(e->at) + kSync) : std::max(now_, after(seen_) + kSync);
}
// What the hardware reports gets into the registers, and stays there until the program has cleared TWINT: so long SCL is held down.
bool Avr::twiCame(Cycle) {
    const PinHost::Called* const e = pins.called(0);
    if (!e || e->number == twiCalls_) return waits();  // (nothing so far: it has to see more of the circuit first)
    twiCalls_ = e->number, twiCalled_ = true, twiEars_ = false, due_[dCall] = kIdle;
    ram_[TWSR] = byteOf((ram_[TWSR] & 3) | e->status);
    if ((e->status & 0xe0) == 0x80) ram_[TWDR] = byteOf(e->byte);  // (0x80, 0x88, 0x90, 0x98: a byte has come)
    ram_[TWCR] |= 0x80;
    kick();
    return true;
}
// What is it to do next?
void Avr::twiJob(double t) {
    const int c = ram_[TWCR];
    if (c & 0x10) {
        if (!twiHeld_) {
            ram_[TWCR] &= 0xef;
        } else {
            twiJob_ = Job::Stop;
            if (!twiHidden_) return twiPlan(Phase::Data, std::max(t, twiLow_ + 0.125 * twiBit()));
            twiHand(t, t + 0.5 * twiBit());
            twiAt_ = t + 0.5 * twiBit();
            return twiPlan(Phase::Handed, twiAt_);
        }
    }
    if (c & 0x20) {
        twiJob_ = Job::Start;
        if (!twiHeld_) return twiPlan(Phase::Free, std::max(t, twiFree_));
        twiCloses(t);
        if (twiHidden_ && !twiQuick()) twiHidden_ = false;
        if (!twiHidden_) return twiPlan(Phase::Data, std::max(t, twiLow_ + 0.125 * twiBit()));
        twiHand(t, t + twiBit());
        return twiPlan(Phase::Handed, t + twiBit());
    }
    if (!twiHeld_) return;
    twiJob_ = twiMode_ == 2 ? Job::Gets : Job::Sends;
    twiByte_ = twiJob_ == Job::Sends ? ram_[TWDR] : 0;
    twiByte(t);
}
bool Avr::twiWanted(int address, bool reads) const {
    const auto& there = pins.at(19);
    for (const Listener* x : pins.at(18))
        if (x->answers(address, reads) && std::find(there.begin(), there.end(), x) != there.end()) return true;
    return false;
}
Avr::Trust* Avr::twiWay(int address, bool reads, double now) {
    const Hub* h = pins.hub();
    Trust*     l = nullptr;
    for (Trust& x : twiTrusts_)
        if (x.address == address) l = &x;
    if (!l && h) {  // that nobody answers is known, too, if the wires as such are good
        if (twiWanted(address, reads)) return nullptr;
        for (Trust& x : twiTrusts_)
            if (x.address == -1) l = &x;
    }
    if (!l || !h || l->hub != h->id || l->each > 1.01 * twiBit() || now > l->until) return nullptr;
    return std::all_of(l->who.begin(), l->who.end(), [h](const Listener* x) { return h->here(x) && x->ready() && x->atOnce(1); }) ? l : nullptr;
}
// The next byte: over the wires, or handed over.
void Avr::twiByte(double t) {
    const double bit = twiBit();
    if (twiMode_ == 0) {
        twiAddress_ = twiByte_ >> 1, twiEnd_ = 0, twiSaid_.clear();
        if (twiHidden_) {
            Trust* l = twiQuick() ? twiWay(twiAddress_, (twiByte_ & 1) != 0, t) : nullptr;
            if (l) {
                twiWho_ = l->who;
                const double end = t + 9.0 * (bit + l->rise);
                return twiHand(t, end), twiPlan(Phase::Handed, end);
            }
            // The wires have not seen that it has begun: a START now, and then the address.
            twiHidden_ = false, twiOwes_ = true;
            return twiPlan(Phase::Data, t);
        }
        twiWho_.clear(), twiNotes_.clear(), twiProven_ = 0, twiWaited_ = 0.0, twiBits_ = 0;
    }
    if (!twiHidden_ && twiMode_ == 1 && twiProven_ > 1 && twiQuick()) twiTrust(twiAddress_, t);
    if (twiHidden_ || (twiMode_ == 1 && twiProven_ > 1 && twiQuick() && twiWay(twiAddress_, false, t))) {
        const Trust* l   = twiWay(twiAddress_, twiMode_ == 2, t);
        const double end = t + 9.0 * (bit + (l ? l->rise : 0.0));
        return twiHand(t, end), twiPlan(Phase::Handed, end);
    }
    twiBit_ = 7;
    twiPlan(Phase::Data, std::max(t, twiLow_ + 0.125 * bit));
}
void Avr::twiHand(double from, double to) {
    const auto b = std::make_shared<Block>();
    b->who = twiWho_, b->hub = pins.hub() ? pins.hub()->id : 0, b->byte = twiByte_;
    const int  mode  = twiJob_ == Job::Stop ? 4 : twiJob_ == Job::Start ? 3 : twiMode_;
    const bool reads = twiMode_ == 2 || (mode == 0 && (twiByte_ & 1));
    if (mode < 3)
        for (int g : {18, 19}) pins.hurries(g, to - from, twiBit(), from, to);
    pins.when(to, [b, mode, reads, from, to, address = twiAddress_, host = &pins] {
        const Hub* h = host->hub();
        b->done      = true;
        b->failed    = !h;
        if (b->failed) return;
        if (h->id != b->hub || std::any_of(b->who.begin(), b->who.end(), [h](const Listener* l) { return !h->here(l); })) {
            const auto& there = host->at(19);  // the circuit has become another one meanwhile: whoever is there now with this address
            b->who.clear();
            for (Listener* l : host->at(18))
                if (l->answers(address, reads) && std::find(there.begin(), there.end(), l) != there.end()) b->who.push_back(l);
        }
        int x = 0xff;
        for (Listener* l : b->who) {
            if (mode == 0) b->any = l->called(b->byte >> 1, (b->byte & 1) != 0, to) || b->any;
            else if (mode == 1) b->any = l->takes(b->byte, to) || b->any;
            else if (mode == 2) x &= l->gives(from);
            else l->ends(to), l->over();
            if (mode < 3) l->told = to;
        }
        if (mode == 2) b->byte = x;
    });
    acted(to);
    twiBlock_ = b;
}
// From when on is a wire up, which has been let go of?
bool Avr::rises(int g, double from, double& t) {
    if (from > seen_) return false;
    if (pins.level(g, from)) return t = from, true;
    t = pins.edge(g, true, from, seen_);
    return t <= seen_;
}
bool Avr::twiGoes() {
    const double t = twiAt_, bit = twiBit();
    switch (twi_) {
        case Phase::Free: {  // both wires have to be up
            double a = t, b = t;
            if (!looks(t)) return false;
            if (!rises(18, t, a) || !rises(19, a, b)) {
                if (!isWired(18) && !isWired(19)) return due_[dTwi] = kIdle, true;  // (without pull-ups they never are)
                if (seen_ <= t) return waits();
                return twiPlan(Phase::Free, seen_), true;
            }
            twiHidden_ = twiQuick() && std::any_of(twiTrusts_.begin(), twiTrusts_.end(), [&](const Trust& l) { return l.hub == pins.hub()->id && b <= l.until && l.each < 1.01 * bit; });
            return twiPlan(twiHidden_ ? Phase::First : Phase::Begin, twiHidden_ ? b + 0.5 * bit : b), true;
        }
        case Phase::Begin: twiLines(false, true, t); return twiPlan(Phase::First, t + 0.5 * bit), true;
        case Phase::First:
            twiLines(sda_, false, t);
            twiLow_ = t, twiBegun_ = t - 0.5 * bit, twiMode_ = 0;
            if (std::exchange(twiOwes_, false)) {
                twiHeld_ = true, twiJob_ = Job::Sends;
                return twiByte(t), true;
            }
            return twiDone(std::exchange(twiHeld_, true) ? 0x10 : 0x08), true;
        case Phase::Data: {
            const bool up = twiOwes_ || twiJob_ == Job::Start ? true : twiJob_ == Job::Stop ? false : twiBit_ < 0 ? twiJob_ == Job::Sends || !(ram_[TWCR] & 0x40) : twiJob_ == Job::Gets || (twiByte_ >> twiBit_ & 1);
            twiLines(up, false, t);
            return twiPlan(Phase::Let, std::max(t, twiLow_ + 0.5 * bit)), true;
        }
        case Phase::Let: twiLines(sda_, true, t); return twiLet_ = t, twiPlan(Phase::Rise, t), true;
        case Phase::Rise: {  // SCL has been let go of: a chip may still hold it down
            double up = t;
            if (!rises(19, t, up)) return seen_ <= t ? waits() : (twiPlan(Phase::Rise, seen_), true);
            twiWaited_ += up - twiLet_, ++twiBits_;
            if (twiOwes_ || twiJob_ == Job::Start) return twiPlan(Phase::Begin, up + 0.5 * bit), true;
            if (twiJob_ == Job::Stop) return twiPlan(Phase::Last, up + 0.5 * bit), true;
            twiLet_ = up;
            return twiPlan(Phase::Look, up + 0.25 * bit), true;
        }
        case Phase::Look: {
            const bool ours = twiJob_ == Job::Sends ? twiBit_ >= 0 && !(twiByte_ >> twiBit_ & 1) : twiBit_ < 0;  // (what it knows it need not look at)
            if (!ours) {
                if (!looks(t)) return false;
                const bool up = pins.level(18, t);
                if (twiJob_ == Job::Gets) twiByte_ = twiByte_ << 1 | (up ? 1 : 0);
                else if (twiBit_ < 0) twiEnd_ = up ? (twiMode_ == 0 ? 1 : 2) : 0;
                else if (!up) {  // somebody else pulls the wire down: the bus is theirs
                    twiHeld_ = false, twiLines(true, true, t), twiEnd_ = 3, twiFree_ = t + bit;
                    return twiCloses(t), twiDone(0x38), true;
                }
            }
            return twiPlan(Phase::Fall, twiLet_ + 0.5 * bit), true;
        }
        case Phase::Fall:
            twiLines(sda_, false, t);
            twiLow_ = t;
            if (--twiBit_ >= -1) return twiPlan(Phase::Data, t + 0.125 * bit), true;
            twiAgree(twiMode_ == 0 ? 0x200 | twiByte_ : twiMode_ == 1 ? twiByte_ : 0x100 | (twiByte_ & 0xff));
            return twiNext(t), true;
        case Phase::Last:
            twiLines(true, true, t);
            twiCloses(t);
            twiHeld_ = false, twiFree_ = t + 0.5 * bit;
            ram_[TWCR] &= 0xef, twi_ = Phase::Rest, twiJob_ = Job::None, due_[dTwi] = kIdle;
            if (ram_[TWCR] & 0x20) twiJob(t);
            return true;
        case Phase::Handed: {
            if (!twiBlock_ || !twiBlock_->done) return waits();
            const std::shared_ptr<Block> b = std::move(twiBlock_);
            twiBlock_.reset();
            twiLow_ = t, twiWho_ = b->who;
            if (twiJob_ == Job::Stop) {
                twiHidden_ = false;
                return twiPlan(Phase::Last, t + 0.5 * bit), true;
            }
            if (twiJob_ == Job::Start) return twiMode_ = 0, twiBegun_ = t, twiDone(0x10), true;
            if (b->failed) {  // the circuit has become another one meanwhile
                twiHeld_ = twiHidden_ = false, twiLines(true, true, t), twiEnd_ = 3, twiFree_ = t + bit;
                return twiCloses(t), twiDone(0x38), true;
            }
            twiByte_ = b->byte;
            if (twiJob_ == Job::Sends) twiEnd_ = b->any ? 0 : twiMode_ == 0 ? 1 : 2;
            return twiNext(t), true;
        }
        default: return due_[dTwi] = kIdle, true;
    }
}
// A byte is through: what has come of it?
void Avr::twiNext(double t) {
    (void)t;
    const bool good = twiEnd_ == 0, more = (ram_[TWCR] & 0x40) != 0;
    if (twiMode_ == 0) {
        const bool reads = (twiByte_ & 1) != 0;
        if (good) twiMode_ = reads ? 2 : 1;
        else twiMode_ = 1;
        return twiDone(reads ? (good ? 0x40 : 0x48) : good ? 0x18 : 0x20);
    }
    if (twiSaid_.size() < 4000) twiSaid_ += static_cast<char>(twiByte_ & 0xff);
    if (twiMode_ == 1) return twiDone(good ? 0x28 : 0x30);
    ram_[TWDR] = byteOf(twiByte_);
    twiDone(more ? 0x50 : 0x58);
}
void Avr::twiAgree(int note) {
    const Hub* h = pins.hub();
    if (!h) return;
    twiNotes_.push_back(note);
    if (note & 0x200) {
        const auto& there = pins.at(18);
        const auto& also  = pins.at(19);
        for (auto n = h->notes.rbegin(); n != h->notes.rend() && n->at >= twiBegun_; ++n)
            if (n->byte == note && std::find(twiWho_.begin(), twiWho_.end(), n->who) == twiWho_.end() && std::find(there.begin(), there.end(), n->who) != there.end() && std::find(also.begin(), also.end(), n->who) != also.end())
                twiWho_.push_back(n->who);
    }
    const auto differs = [&](const Listener* l) {
        size_t k = twiNotes_.size();
        for (auto n = h->notes.rbegin(); n != h->notes.rend() && n->at >= twiBegun_; ++n)
            if (n->who == l && (k == 0 || twiNotes_[--k] != n->byte)) return true;
        return k != 0;
    };
    twiWho_.erase(std::remove_if(twiWho_.begin(), twiWho_.end(), differs), twiWho_.end());
    twiProven_ = twiWho_.empty() ? 0 : twiProven_ + 1;
}
void Avr::twiTrust(int address, double now) {
    const Hub* h = pins.hub();
    if (!h) return;
    for (int a : {address, -1}) {
        Trust* l = nullptr;
        for (Trust& x : twiTrusts_)
            if (x.address == a) l = &x;
        if (!l) twiTrusts_.emplace_back(), l = &twiTrusts_.back();
        l->address = a, l->hub = h->id, l->until = now + kTrust, l->each = twiBit();
        l->rise = twiBits_ > 0 ? std::clamp(twiWaited_ / twiBits_, 0.0, 3.0 * twiBit()) : 0.0;
        if (a >= 0) l->who = twiWho_;
    }
}
// The conversation is over, or the next one begins.
void Avr::twiCloses(double t) {
    if (!twiHidden_ && twiProven_ > 0 && twiEnd_ < 3) twiTrust(twiAddress_, t);
    else if (!twiHidden_ && twiEnd_ == 1 && !twiWanted(twiAddress_, (twiByte_ & 1) != 0)) twiTrust(-1, t);  // (just as it should be)
    pins.spoke({twiBegun_, 'I', 18, twiAddress_, twiMode_ == 2, twiEnd_, std::move(twiSaid_)});
    twiSaid_.clear(), twiProven_ = 0;
}

// ---- The comparator and the converter -------------------------------------------------------------------------------------------------------
int Avr::comparator() {
    const int r = ram_[ACSR] & 0xdf;
    if (r & 0x80) return r;
    const double t = when(now_);
    if ((wired_[2] & 0xc0) && t > seen_) return waits(), kick(), 0;
    const int    mux  = (ram_[ADCSRB] & 0x40) && !(ram_[ADCSRA] & 0x80) ? ram_[ADMUX] & 7 : -1;
    const double plus = r & 0x40 ? 1.1 : pins.volts(6, t), minus = pins.volts(mux >= 0 ? 14 + mux : 7, t);
    return r | (plus > minus ? 0x20 : 0);
}
int Avr::adcWants(const Timer& t) const {
    if ((ram_[ADCSRA] & 0xa0) != 0xa0) return 0;
    const int by = ram_[ADCSRB] & 7;
    return t.number == 0 ? (by == 3 ? 2 : by == 4 ? 1 : 0) : t.number == 1 ? (by == 5 ? 4 : by == 6 ? 1 : by == 7 ? 32 : 0) : 0;
}
void Avr::adcOut(int a, int v) {
    std::uint8_t& r   = ram_[static_cast<size_t>(a)];
    const int     was = r;
    if (a != ADCSRA) {
        r = byteOf(v);
    } else {
        r = byteOf((v & 0xaf) | (v & 0x10 ? 0 : was & 0x10) | (adcStage_ > 0 ? 0x40 : 0));
        if (!(v & 0x80)) adcStage_ = 0, due_[dAdc] = kIdle, r &= 0xbf;
        else if (!(was & 0x80)) adcFirst_ = true, adcBase_ = now_ + 1;
        if ((v & 0xc0) == 0xc0 && adcStage_ == 0) adcStarts(now_ + 1);
    }
    for (size_t k : {0, 1}) plan(timers_[k]);
    kick();
}
void Avr::adcStarts(Cycle from) {
    static const int kDiv[8] = {2, 2, 4, 8, 16, 32, 64, 128};
    const Cycle      div = static_cast<Cycle>(kDiv[ram_[ADCSRA] & 7]), begins = adcBase_ + (from - adcBase_ + div - 1) / div * div;
    adcMux_ = ram_[ADMUX], adcStage_ = 1;
    due_[dAdc] = begins + (adcFirst_ ? 27 : 3) * div / 2, adcEnds_ = begins + (adcFirst_ ? 25 : 13) * div;
    adcFirst_  = false;
    ram_[ADCSRA] |= 0x40;
}
bool Avr::adcGoes(Cycle at) {
    if (adcStage_ == 1) {  // now it takes the voltage
        const double t = when(at);
        const int    n = adcMux_ & 15, g = 14 + n;
        const bool   pin = n < 8 && pins.canAdc(g);
        if (((pin && pins.wired(g)) || (adcMux_ & 0xc0) != 0x40 || n >= 8) && !looks(t)) return false;
        const double ref = (adcMux_ & 0xc0) == 0xc0 ? 1.1 : (adcMux_ & 0xc0) == 0 ? pins.reference(t) : pins.supply(t);
        const double v   = pin ? pins.volts(g, t) : n == 8 ? 0.314 : n == 14 ? 1.1 : 0.0;  // (channel 8 is a thermometer: 314 mV at 25 °C)
        adcValue_ = static_cast<int>(std::clamp(v / std::max(0.1, ref) * 1024.0 + 1e-9, 0.0, 1023.0));
        adcStage_ = 2, due_[dAdc] = std::max(at + 1, adcEnds_);
        return true;
    }
    if (!adcLocked_) {
        const int v = ram_[ADMUX] & 0x20 ? adcValue_ << 6 : adcValue_;
        ram_[ADCL] = byteOf(v), ram_[ADCH] = byteOf(v >> 8);
    }
    ram_[ADCSRA] |= 0x10;
    adcStage_ = 0, due_[dAdc] = kIdle;
    if ((ram_[ADCSRA] & 0x20) && !(ram_[ADCSRB] & 7)) adcStarts(at);
    else ram_[ADCSRA] &= 0xbf;
    return true;
}

// ---- The EEPROM ------------------------------------------------------------------------------------------------------------------------------
std::string& Avr::eeprom() {
    std::string& all = pins.stored();
    if (all.size() < 1024) all.resize(1024, '\xff');
    return all;
}
void Avr::eepromOut(int v) {
    const int  was  = ram_[EECR], a = (ram_[EEARH] * 256 + ram_[EEARL]) & 1023;
    const bool busy = (was & 2) != 0, open = (was & 4) != 0 && now_ <= eepromOpen_;
    ram_[EECR] = byteOf((busy ? (was & 0x30) | 2 : v & 0x30) | (v & 8) | (v & 4));
    if (v & 4) eepromOpen_ = std::max(eepromOpen_, open ? eepromOpen_ : now_ + 5);
    if ((v & 2) && !busy && open) {
        const int how = v >> 4 & 3, is = static_cast<unsigned char>(eeprom()[static_cast<size_t>(a)]);
        eepromTo_ = a, eepromByte_ = how == 1 ? 0xff : how == 2 ? is & ram_[EEDR] : ram_[EEDR];
        ram_[EECR] = byteOf((ram_[EECR] | 2) & 0xfb), eepromOpen_ = 0;
        due_[dEeprom] = now_ + cycles(how == 0 ? 3.4e-3 : 1.8e-3), halt_ += 2;
    } else if ((v & 1) && !busy) {
        ram_[EEDR] = static_cast<unsigned char>(eeprom()[static_cast<size_t>(a)]), halt_ += 4;
    }
    kick();
}

}  // namespace ckt
