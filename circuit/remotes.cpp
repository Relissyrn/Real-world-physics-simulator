// =============================================================================
//  circuit/remotes.cpp  -  a remote control, and the receiver that hears it
// =============================================================================
//  Here light goes from one part to another: from a remote control, or from every
//  infrared LED of the circuit, to every receiver. An LED's light follows its current
//  from step to step of the engine. So it makes no difference what lets it flicker: a
//  library, a program's own loop, a timer 555. If it is the wrong frequency, too weak,
//  or never pauses, the receiver hears nothing, as a real one.
//
//  Such a receiver is a photodiode, a filter that lets its one frequency through, a
//  gain that follows the signal, and a counter: some cycles in a row have to come
//  before its output goes down, and some have to be missing before it goes up again.
//
//  Where the numbers come from: the sheet of the TSOP382 (Vishay 81733): filter 0.1 f0
//  wide, 0.15 mW/m² in the dark and more in daylight (its figure 6), answer after 7 to
//  15 cycles, pauses of 4 times their length after flashes of more than 70 cycles, 30 kΩ
//  at its output. It does not say after which time a beam without pauses is no longer
//  heard: that is an estimate, as is how quickly the gain comes back.
// =============================================================================
#include "infrared.hpp"
#include "kit.hpp"

#include <complex>
#include <cstdio>

namespace ckt {

namespace {

using Wave = std::complex<double>;

constexpr double kSoon = 1e-6;  // s: a hand came between two steps; so soon the next one ends

std::string hex(long long x) {
    char t[24];
    std::snprintf(t, sizeof t, x < 256 ? "0x%02llX" : "0x%04llX", static_cast<unsigned long long>(x));
    return t;
}
std::string milli(double x) {
    char t[24];
    std::snprintf(t, sizeof t, "%.2g", 1e3 * x);
    return t;
}
std::string rate(double hertz) {  // "980 Hz", "56 kHz"
    char b[32];
    if (hertz < 9999.5) std::snprintf(b, sizeof b, "%.0f Hz", hertz);
    else std::snprintf(b, sizeof b, "%.0f kHz", 1e-3 * hertz);
    return b;
}
std::string saidIn(const Flash& f) { return std::string(tongueName(f.tongue)) + ", address " + hex(f.address) + ", command " + hex(f.command); }

// ---- A remote control --------------------------------------------------------------------------------------------------------------------
class RemoteControl : public Device {
    static constexpr double kPower = 0.02;  // W/sr: its LED gets 100 mA and more, but only a third of the time

public:
    void set(const Part& p) override {
        kind_ = static_cast<int>(std::lround(p.get("kind"))), address_ = static_cast<int>(std::lround(p.get("address"))), stuck_ = static_cast<int>(std::lround(p.get("held")));
        const double metres = p.get("metres");
        light_ = kPower / (metres * metres);
    }
    void   plan(Plan&) override {}
    void   load(Load&) override {}
    double nextBreak(double t) const override { return now_ < due_ ? due_ : wanted() ? t + kSoon : kNever; }
    bool   accept(const View& v, const double*) override {
        const double t = now_ = v.t1;
        if (t < due_ - 1e-9) return false;
        const RemoteKind& k    = remoteKind(kind_);
        const int         want = key_ && count_ < (k.tongue == Tongue::Sony ? 3 : 1) ? key_ : wanted();  // (Sony's say everything three times at least)
        if (want == 0) return key_ = 0, false;
        const bool again = want == key_;
        if (!again) toggle_ = !toggle_, count_ = 0;
        key_ = want, ++count_;
        said_.tongue = k.tongue, said_.address = address_ > 0 ? address_ : k.address, said_.command = k.keys[static_cast<size_t>(want - 1)].command, said_.flags = toggle_ ? Flash::Toggle : 0;
        edges_.clear();
        double at = t + kSoon;
        for (double us : flashesOf(said_, again)) edges_.push_back(at), at += 1e-6 * us;
        edges_.push_back(at);
        due_ = t + 1e-3 * tonguePeriod(k.tongue);
        return false;
    }
    void   hold(int what, double, double) override { finger_ = what; }
    double seen(Seen s) const override {  // kLevel: which key is down, a bit for each
        const int k = wanted();
        return s == kLevel ? (k ? std::ldexp(1.0, k - 1) : 0.0) : s == kGlow ? (!edges_.empty() && now_ < edges_.back() ? 1.0 : 0.0) : s == kClosed && k ? 1.0 : 0.0;
    }
    std::string words() const override {
        if (said_.tongue == Tongue::Unknown) return "hold one of its keys with the mouse";
        const RemoteKind& k = remoteKind(kind_);
        for (const RemoteKey& q : k.keys)
            if (q.command == said_.command && k.tongue == said_.tongue) return (key_ ? "sends " : "sent ") + std::string(q.label) + ": " + saidIn(said_);
        return saidIn(said_);
    }
    void inherit(const Device& d) override {
        const RemoteControl& o = static_cast<const RemoteControl&>(d);
        edges_ = o.edges_, said_ = o.said_, now_ = o.now_, due_ = o.due_, finger_ = o.finger_, key_ = o.key_, count_ = o.count_, toggle_ = o.toggle_;
    }
    void join(Hub& hub) override { hub.remotes.push_back(this); }

    // ---- For the receivers
    const std::vector<double>& edges() const { return edges_; }  // s: when it began to flicker, stopped, began ...
    double light() const { return light_; }                      // W/m² at the receivers
    double kilohertz() const { return tongueKilohertz(said_.tongue); }

private:
    int wanted() const {
        const int k = finger_ ? finger_ : stuck_;
        return k <= static_cast<int>(remoteKind(kind_).keys.size()) ? k : 0;
    }
    int                 kind_ = 0, address_ = 0, stuck_ = 0, finger_ = 0, key_ = 0, count_ = 0;
    bool                toggle_ = false;
    double              light_ = 0.0, now_ = 0.0, due_ = 0.0;  // due: when it says the next thing, if the key is still down
    std::vector<double> edges_;
    Flash               said_;
};

// ---- A receiver ------------------------------------------------------------------------------------------------------------------------------
class Receiver : public Kit {
    static constexpr double kQ = 10.0, kCycles = 8.0;        // how sharp its filter is; so many cycles in a row count
    static constexpr double kLong = 70.0, kTires = 900.0;    // cycles: longer flashes need pauses, or after a while it no longer listens
    static constexpr double kForgets = 0.05;                 // s: in which its gain comes back

    struct State {
        double            at = 0.0;              // s: until then it has listened
        Wave              beam{};                // how the filter rings with the light of the LEDs,
        std::vector<Wave> remotes;               // and with that of each remote control: that turns with the frequency by which it is off
        double            loud2 = 0.0, peak = 0.0;  // W/m²: how strong it all is, squared; and how strong it was lately
        double            count = 0.0, flash = 0.0, tired = 0.0;  // cycles
        bool              low = false, deaf = false;
    };

public:
    explicit Receiver(const Part& p) : Kit(p, 2.5, 6.0) {
        out(p, "OUT", 150.0);
        outs_[0].most = 5e-3, outs_[0].lifts = 3e4, outs_[0].mostUp = 1e-3;
    }
    void set(const Part& p) override {
        static constexpr double kHertz[] = {30e3, 33e3, 36e3, 38e3, 40e3, 56e3};
        hertz_  = kHertz[std::clamp(static_cast<int>(std::lround(p.get("carrier"))), 0, 5)], covered_ = p.get("covered") > 0.5;
        const double metres = p.get("metres"), w0 = 2.0 * kPi * hertz_;
        far_ = 1.0 / (metres * metres), fades_ = 0.5 * w0 / kQ, turns_ = std::sqrt(w0 * w0 - fades_ * fades_), tick_ = 0.25 / hertz_;
        // What it needs, by the daylight that falls into it (W/m² here, figure 6).
        static constexpr double kSun[]   = {0.01, 0.13, 0.3, 1.0, 1.8, 2.5, 3.5, 4.7, 6.0, 8.0, 10.0, 15.0, 20.0, 27.0, 36.0, 47.0, 55.0, 70.0, 90.0};
        static constexpr double kNeeds[] = {0.15, 0.19, 0.25, 0.31, 0.33, 0.37, 0.45, 0.53, 0.63, 0.77, 0.92, 1.2, 1.35, 1.6, 1.93, 2.45, 2.85, 3.35, 4.0};
        const double sun = std::clamp(p.get("lux") / 820.0, kSun[0], kSun[18]);
        size_t       k   = 1;
        while (k < 18 && sun > kSun[k]) ++k;
        const double x = std::log(sun / kSun[k - 1]) / std::log(kSun[k] / kSun[k - 1]);
        // (The sheet gives it for light that is on half of the time. Then 2/pi of its peak is at the filter's frequency.)
        needs_ = 2.0 / kPi * 1e-3 * kNeeds[k - 1] * std::pow(kNeeds[k] / kNeeds[k - 1], x), sun_ = sun;
    }
    bool   talks() const override { return false; }
    double crossing(const View& v) override {
        if (!awake_) return kNever;
        trial_ = now_, from_ = v.t0, to_ = v.t1;
        return listen(v, trial_);
    }
    void   hold(int what, double, double) override { hand_ = what != 0; }
    double seen(Seen s) const override {
        switch (s) {
            case kClosed: return awake_ && now_.low ? 1.0 : 0.0;
            case kFaint: return awake_ ? faint_ / needs_ : 0.0;
            case kDeaf: return awake_ && now_.deaf ? 1.0 : 0.0;
            case kGlow: return awake_ && shines_ > 0.1 ? 1.0 : 0.0;
            case kFlicker: return awake_ ? other_ : 0.0;
            default: return Kit::seen(s);
        }
    }
    std::string words() const override {
        if (!awake_) return {};
        if (hand_ || covered_) return "no light gets in";
        if (now_.deaf) return "ignores a light that never pauses";
        if (other_ > 0.0) return "ignores light that flickers at " + rate(other_);
        if (faint_ > 0.0) return "too weak: " + milli(faint_) + ", here it needs " + milli(needs_) + " mW/m\xC2\xB2";
        return heard_;
    }
    void inherit(const Device& d) override {
        Kit::inherit(d);
        const Receiver& o = static_cast<const Receiver&>(d);
        now_ = o.now_, edges_ = o.edges_, ended_ = o.ended_, last_ = o.last_, heard_ = o.heard_, hand_ = o.hand_, faint_ = o.faint_, faintAt_ = o.faintAt_, strongAt_ = o.strongAt_;
        weakFrom_ = o.weakFrom_, bright_ = o.bright_, rose_ = o.rose_, gap_ = o.gap_, span_ = o.span_, comes_ = o.comes_, other_ = o.other_, lit_ = o.lit_;
    }

protected:
    void wakes(double t, bool on) override {
        now_ = State(), now_.at = t, from_ = to_ = -1.0, edges_.clear(), faint_ = 0.0, weakFrom_ = -1.0;
        bright_ = comes_ = other_ = 0.0, rose_ = -1.0, gap_ = 1.0, span_ = t, lit_ = false;
        put(0, on ? High : Open);
    }
    double draws() const override { return 3.5e-4 + 2e-6 * std::min(sun_, 50.0); }
    void   lives(const View& v) override {
        const bool was = now_.low;
        if (from_ == v.t0 && to_ == v.t1) std::swap(now_, trial_);
        else if (v.t0 >= now_.at - 1e-12 || now_.at == 0.0) listen(v, now_);
        from_ = to_ = -1.0;
        const double a = std::sqrt(now_.loud2);
        // Light that is there but too weak: for ten periods at least, as in a flash. (A lamp that is switched on or off makes it ring
        // for a moment as well, and that is nothing that anybody sent. Nor is what is left of a strong flash.)
        const bool weak = !now_.low && a > 0.1 * needs_ && a < needs_ && v.t1 > strongAt_ + 0.2;
        if (!weak) weakFrom_ = -1.0;
        else if (weakFrom_ < 0.0) weakFrom_ = v.t1;
        if (now_.low) faint_ = 0.0, strongAt_ = v.t1;
        else if (weak && v.t1 > weakFrom_ + 10.0 / hertz_ && a >= faint_) faint_ = a, faintAt_ = v.t1;
        else if (v.t1 > faintAt_ + 1.0) faint_ = 0.0;
        const double here   = others().lamps.empty() ? 0.0 : lamps(v.x1, v.row - base);
        const bool   steady = now_.loud2 < 0.01 * needs_ * needs_ && here > 3.0 * needs_;
        shines_ = steady ? shines_ + v.t1 - v.t0 : 0.0;
        // How often the light of the LEDs comes and goes: the shortest time from one coming to the next, in each tenth of a second.
        // If it is strong, and nothing is heard, a wrong frequency is the reason.
        bright_ = std::max(here, bright_ * std::exp(-(v.t1 - v.t0) / 0.02));
        const bool lit = here > 0.5 * bright_ && here > 3.0 * needs_;
        if (lit && !lit_) {
            if (rose_ >= 0.0) gap_ = std::min(gap_, v.t1 - rose_);
            rose_ = v.t1;
        }
        lit_ = lit;
        if (v.t1 >= span_ + 0.1) comes_ = gap_ < 0.1 ? 1.0 / gap_ : 0.0, gap_ = 1.0, span_ = v.t1;
        other_ = comes_ > 0.0 && v.t1 > strongAt_ + 0.2 && std::fabs(comes_ - hertz_) > 0.1 * hertz_ ? comes_ : 0.0;
        if (now_.low != was) {
            put(0, now_.low ? Low : High);
            if (edges_.size() < 600) edges_.push_back(v.t1);
        }
        if (!edges_.empty() && !now_.low && v.t1 > edges_.back() + 8e-3) writes();
    }

private:
    // The LEDs and the remote controls of this circuit. (An engine that is put together by hand may not have told it of any.)
    const Hub& others() const {
        static const Hub none;
        return hub_ ? *hub_ : none;
    }
    // The light of the LEDs at its window (W/m²), at one of the ends of a step.
    double lamps(const double* x, const int* rows) const {
        double w = 0.0;
        for (const Device* d : others().lamps) w += d->beams(x, rows + d->base);
        return hand_ || covered_ ? 0.0 : far_ * w;
    }
    // Listens from one end of a step to the other. Gives when its output changes first.
    double listen(const View& v, State& s) const {
        const int* const rows = v.row - base;
        const double     e0 = lamps(v.x0, rows), em = lamps(v.xm, rows), e1 = lamps(v.x1, rows);
        bool             news = std::fabs(em - e0) > 1e-7 || std::fabs(e1 - em) > 1e-7 || s.loud2 > 0.0 || s.count > 0.0;
        s.remotes.resize(others().remotes.size());
        for (const Device* d : others().remotes) {
            const std::vector<double>& e = static_cast<const RemoteControl*>(d)->edges();
            news = news || (!e.empty() && e.back() > v.t0 && e.front() < v.t1);
        }
        if (!news) return kNever;
        const auto rests = [&s](double seconds, double cycles) { s.peak *= std::exp(-seconds / kForgets), s.tired = std::max(0.0, s.tired - 0.25 * cycles); };
        if (v.t0 > s.at) rests(v.t0 - s.at, (v.t0 - s.at) * hertz_);
        if (s.tired < 0.5 * kTires) s.deaf = false;
        const Wave root(-fades_, turns_);
        double     when = kNever;
        for (double t = v.t0; t < v.t1;) {
            double to = std::min(v.t1, t + tick_);
            if (t < v.tm && to > v.tm) to = v.tm;
            for (const Device* d : others().remotes) {
                const std::vector<double>& e    = static_cast<const RemoteControl*>(d)->edges();
                const auto                 next = std::upper_bound(e.begin(), e.end(), t);
                if (next != e.end() && *next < to) to = *next;
            }
            const double h = to - t, slope = t < v.tm ? (em - e0) / (v.tm - v.t0) : (e1 - em) / (v.t1 - v.tm);
            const Wave   turn = std::exp(root * h);
            s.beam            = s.beam * turn + 2.0 * fades_ * slope * (turn - 1.0) / root;
            double loud2      = std::norm(s.beam) / (turns_ * turns_);
            for (size_t k = 0; k < others().remotes.size(); ++k) {
                const RemoteControl&       r  = static_cast<const RemoteControl&>(*others().remotes[k]);
                const std::vector<double>& e  = r.edges();
                const bool                 on = !(hand_ || covered_) && (std::upper_bound(e.begin(), e.end(), t) - e.begin()) % 2 == 1;
                // It flickers a third of the time: 0.55 of its peak is at its frequency.
                const double x = 1e3 * r.kilohertz() / hertz_, off = fades_ * kQ * (x - 1.0 / x);
                const Wave   pole(-fades_, off), goal = on ? fades_ * 0.5513 * r.light() / -pole : Wave();
                s.remotes[k]   = goal + (s.remotes[k] - goal) * std::exp(pole * h);
                loud2 += std::norm(s.remotes[k]);
            }
            // So strong it has to be: no weaker than the sheet says, and than two fifths of what came before.
            const double need = std::max(needs_, 0.4 * s.peak), need2 = need * need;
            const bool   was = s.loud2 > need2, is = loud2 > need2;
            const double till = was == is ? h : h * (need2 - s.loud2) / (loud2 - s.loud2);
            counts(s, was, t, till, when);
            if (was != is) counts(s, is, t + till, h - till, when);
            s.peak  = std::max(s.peak * (1.0 - std::min(1.0, h / kForgets)), std::sqrt(loud2));
            s.loud2 = loud2 < 1e-6 * needs_ * needs_ ? 0.0 : loud2;
            if (s.loud2 == 0.0 && slope == 0.0) s.beam = Wave();
            t = to;
        }
        s.at = v.t1;
        return when;
    }
    void counts(State& s, bool on, double from, double seconds, double& when) const {
        const double cycles = seconds * hertz_, before = s.count;
        if (on) {
            s.flash += cycles;
            if (s.flash > kLong) s.tired = std::min(kTires, s.tired + std::min(cycles, s.flash - kLong));
            if (s.tired >= kTires) s.deaf = true;
        } else {
            s.flash = 0.0, s.tired = std::max(0.0, s.tired - 0.25 * cycles);
            if (s.tired < 0.5 * kTires) s.deaf = false;
        }
        const bool up = on && !s.deaf;
        s.count       = std::clamp(before + (up ? cycles : -cycles), 0.0, kCycles);
        if (up != s.low && s.count == (up ? kCycles : 0.0)) s.low = up, when = std::min(when, from + (up ? kCycles - before : before) / hertz_);
    }
    // What it has heard, for whoever looks at it.
    void writes() {
        std::vector<int> ticks{static_cast<int>(std::min(1e6, (edges_.front() - ended_) / 5e-5))};
        for (size_t k = 1; k < edges_.size(); ++k) ticks.push_back(static_cast<int>(std::lround((edges_[k] - edges_[k - 1]) / 5e-5)));
        Flash f;
        if (understood(ticks, last_, f)) {
            heard_ = "heard " + saidIn(f) + (f.flags & Flash::Again ? ", held down" : "");
            last_  = f;
        } else {
            const size_t n = edges_.size() / 2;
            heard_ = "heard " + std::to_string(n) + (n == 1 ? " flash" : " flashes") + " of no language it knows";
        }
        ended_ = edges_.back(), edges_.clear();
    }

    double hertz_ = 38e3, far_ = 1.0, fades_ = 1.0, turns_ = 1.0, tick_ = 1.0, needs_ = 1e-4, sun_ = 0.0;
    bool   covered_ = false, hand_ = false;
    State  now_, trial_;
    double from_ = -1.0, to_ = -1.0;            // the step that trial_ is the end of
    double ended_ = -1e3, faint_ = 0.0, faintAt_ = -1e3, strongAt_ = -1e3;
    double weakFrom_ = -1.0;                    // s: since then there is light that is too weak; -1: there is none
    double bright_ = 0.0, rose_ = -1.0;            // the light of the LEDs: how strong it was lately (W/m²), and when it came the last time
    double gap_ = 1.0, span_ = 0.0;             // s: the shortest time between two comings since span_
    double comes_ = 0.0, other_ = 0.0;          // Hz: how often it comes; and that, if it is the reason why nothing is heard
    bool   lit_ = false;
    double shines_ = 0.0;                       // s: for so long an LED has shone on it without flickering
    std::vector<double> edges_;                 // s: when its output fell, rose, fell ... in this message
    Flash               last_;
    std::string         heard_ = "has heard nothing yet";
};

}  // namespace

std::unique_ptr<Device> makeRemote(const Part& p) {
    if (p.is == Is::Infrared) {
        std::unique_ptr<Device> d = std::make_unique<Receiver>(p);
        d->set(p);
        return d;
    }
    std::unique_ptr<Device> d = std::make_unique<RemoteControl>();
    d->set(p);
    return d;
}

}  // namespace ckt
