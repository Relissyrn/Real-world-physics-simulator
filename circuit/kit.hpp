// =============================================================================
//  circuit/kit.hpp  -  what all small boards with a chip have in common
// =============================================================================
//  A supply that wakes the chip up, and destroys it if it is too high or the wrong
//  way round; a current that depends on what it does. modules.cpp builds on it what
//  hangs on an I²C bus, signals.cpp everything else.
// =============================================================================
#pragma once

#include "bus.hpp"
#include "devices.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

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
    Powered(const Part& p, double least, double most) : Vcc(p.kind().pin("VCC")), Gnd(p.kind().pin("GND")), least_(least), top_(most) { curved = true; }
    bool   follows() const override { return true; }
    bool   ready() const override { return awake_; }
    double least() const { return least_; }
    void   join(Hub& hub) override { hub_ = &hub, hub.all.push_back(this); }
    double heat() const override { return heat_; }
    double stored(const double* x) const override { return 0.5e-6 * (x[Vcc] - x[Gnd]) * (x[Vcc] - x[Gnd]); }
    double seen(Seen s) const override { return s == kLevel ? (awake_ ? 1.0 : 0.0) : 0.0; }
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

std::unique_ptr<Device> makeSignal(const Part& p);  // signals.cpp

}  // namespace ckt
