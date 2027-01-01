// =============================================================================
//  circuit/kit.hpp  -  what all small boards with a chip have in common
// =============================================================================
//  A supply that wakes the chip up, and destroys it if it is too high or the wrong
//  way round; a current that depends on what it does. modules.cpp builds on it what
//  hangs on an I²C bus; signals.cpp everything else, with a Kit's inputs and outputs.
// =============================================================================
#pragma once

#include "bus.hpp"
#include "devices.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace ckt {

// Random numbers that are the same in every run: what a sensor's last digits do.
struct Noisy {
    std::uint32_t x = 2463534242u;
    double        next() {  // about -1 to 1, mostly near 0
        double s = 0.0;
        for (int i = 0; i < 4; ++i) x ^= x << 13, x ^= x >> 17, x ^= x << 5, s += x / 4294967296.0;
        return s - 2.0;
    }
};

class Powered : public Device, public Listener {
public:
    // The supply below which it is not awake, and the one above which it does not live long.
    Powered(const Part& p, double least, double most)
        : Vcc(std::max(p.kind().pin("VCC"), p.kind().pin("VDD"))), Gnd(std::max(p.kind().pin("GND"), p.kind().pin("VSS"))), least_(least), top_(most) { curved = true; }
    bool   follows() const override { return true; }
    bool   ready() const override { return awake_; }
    double least() const { return least_; }
    void   join(Hub& hub) override { hub_ = &hub, hub.all.push_back(this); }
    double heat() const override { return heat_; }
    double stored(const double* x) const override { return 0.5e-6 * (x[Vcc] - x[Gnd]) * (x[Vcc] - x[Gnd]); }
    double seen(Seen s) const override { return s == kLevel ? (awake_ ? 1.0 : 0.0) : 0.0; }
    bool   resumes(const Device&) const override { return true; }
    void   inherit(const Device& d) override {
        const Powered& o = static_cast<const Powered&>(d);
        awake_ = o.awake_, burnt = o.burnt, fault = o.fault, strain_ = o.strain_, draw_ = o.draw_, volts_ = o.volts_, told = o.told, drops = o.drops;
    }

protected:
    virtual void   wakes(double t, bool on) = 0;  // its supply has come or gone
    virtual double draws() const = 0;             // A
    void           planSupply(Plan& p) { supply_ = p.pair(Vcc, Gnd); }
    void           loadSupply(Load& c) {
        double       slope;
        const double i = draw_ * level(c.v(Vcc, Gnd) / 0.8, slope);
        c.current(Vcc, Gnd, i), c.slope(supply_, draw_ * slope / 0.8);
        c.ohmic(supply_, Vcc, Gnd, 1e-7);
        c.charge(Vcc, Gnd, 1e-6 * c.v(Vcc, Gnd)), c.capacity(supply_, 1e-6);
    }
    // What a step has done to its supply. True: it has come, gone, or killed it.
    bool fed(const View& v, const double* amps) {
        const double vdd = v.v(Vcc, Gnd), dt = v.t1 - v.t0;
        volts_ = vdd, heat_ = 0.0;
        for (int k = 0; k < pins; ++k) heat_ += v.v(k) * amps[k];
        const bool on = !burnt && vdd > (awake_ ? least_ - 0.15 : least_), turned = on != awake_;
        if (turned) awake_ = on, drops += on || burnt ? 0 : 1, wakes(v.t1, on);
        // Too much voltage, or the wrong way round.
        const double over = vdd > top_ ? vdd / top_ : vdd < -0.8 ? 1.0 - vdd : 0.0;
        strain_ = over > 0.0 ? strain_ + dt / 0.05 * over * over : std::max(0.0, strain_ - dt);
        if (strain_ <= 1.0 || burnt) return turned;
        burn(vdd < 0.0 ? "It is destroyed: its supply is the wrong way round." : "It is destroyed: " + showValue(vdd, "V", 3) + " on its supply; it takes " + showValue(top_, "V", 2) + " at most.");
        awake_ = false, wakes(v.t1, false), draw_ = 1e-6;
        return true;
    }
    // After everything else: the current that it now needs. True: quite another one.
    bool hungry() {
        const double want = awake_ ? draws() : 1e-6, was = std::exchange(draw_, want);
        return std::fabs(want - was) > 5e-4;
    }

    int    Vcc, Gnd;
    double least_, top_, volts_ = 0.0, draw_ = 1e-6, heat_ = 0.0, strain_ = 0.0;
    bool   awake_ = false;
    Hub*   hub_ = nullptr;
    Quad   supply_;
};

// When it noticed that a signal has changed from low to high or back: with a little play in between.
inline double notices(const View& v, int pin, int ground, bool high, double rises, double falls) { return v.passes(pin, ground, high ? falls : rises, !high); }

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
                o.firm.pull(c, o.down, o.pin, Gnd, o.ohms, o.most);
            } else {
                double       siemens;
                const double i = o.firm.amps(c, c.v(o.pin, Gnd) - logic(), o.lifts > 0.0 ? o.lifts : o.ohms, o.lifts > 0.0 ? o.mostUp : o.most, siemens);
                c.current(o.pin, Vcc, i), c.slope(o.up, siemens);
            }
        }
        more(c);
    }
    double nextBreak(double) const override { return awake_ ? due() : kNever; }
    double slack() const override { return 2e-9; }  // (a bit on a fast bus lasts 50 ns and more)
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
    int digital(int pin) const override {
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
        double most = 0.03;                 // A: more does not flow
        double lifts = 0.0, mostUp = 0.03;  // Ω and A of one that pulls up more weakly than down; 0 Ω: it does not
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
    double logic() const { return std::clamp(volts_ - drop_, 1.0, rail_); }

    virtual void   changed(int input, bool nowHigh, double t) { (void)input, (void)nowHigh, (void)t; }
    virtual void   lives(const View&) {}
    virtual double due() const { return kNever; }
    virtual void   more(Load&) {}

    std::vector<In>  ins_;
    std::vector<Out> outs_;
    double           rail_, drop_ = 0.0;  // V that its regulator keeps for itself
    bool             jumps_ = false, passesOn_ = false;
};

std::unique_ptr<Device> makeSignal(const Part& p);    // signals.cpp
std::unique_ptr<Device> makePendulum(const Part& p);  // pendulum.cpp
std::unique_ptr<Device> makeControl(const Part& p);   // controls.cpp
std::unique_ptr<Device> makeStepper(const Part& p);   // steppers.cpp
std::unique_ptr<Device> makeRemote(const Part& p);    // remotes.cpp

}  // namespace ckt
