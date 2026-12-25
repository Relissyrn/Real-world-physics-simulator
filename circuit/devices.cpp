// =============================================================================
//  circuit/devices.cpp  -  resistors, capacitors, coils, switches, sources, motors, lines
// =============================================================================
#include "devices.hpp"
#include "field.hpp"
#include "modules.hpp"

#include <algorithm>
#include <cmath>
#include <deque>

namespace ckt {

namespace {

std::string watts(double w) { return showValue(w, "W", 2); }

// ---- Resistors --------------------------------------------------------------------------------------------------
class Resistor : public Device {
public:
    void set(const Part& p) override {
        ohms_   = std::max(1e-6, p.get("ohms"));
        rated_  = p.get("watts");
        tempco_ = p.get("tempco") * 1e-6;
        // At its rated power it gets 85 K hotter than the air.
        const double k = 85.0 / rated_, c = 0.05 * std::pow(rated_ / 0.25, 1.2);
        body_.set(0.3 * k, 0.7 * k, 0.2 * c, 0.8 * c);
    }
    void plan(Plan& p) override { s_ = p.pair(0, 1); }
    void load(Load& c) override { c.ohmic(s_, 0, 1, burnt ? 1e-10 : 1.0 / now()); }
    bool accept(const View& v, const double* amps) override {
        const double u = v.v(0, 1);
        heat_ = u * amps[0];
        if (burnt) return false;
        body_.warm(heat_, v.t1 - v.t0);
        if (celsius() > 350.0) {
            burn("It burnt out: " + watts(heat_) + " in a resistor for " + watts(rated_) + ".");
            return true;
        }
        return false;
    }
    void   noise(const double*, std::vector<Noise>& n) const override { n.push_back({0, 1, 4.0 * kBoltzmann * (celsius() + kKelvin) / now()}); }
    double heat() const override { return heat_; }
    double celsius() const override { return ambient + body_.above(); }
    double seen(Seen s) const override { return s == kResistance ? now() : 0.0; }
    void   inherit(const Device& d) override {
        const Resistor& o = static_cast<const Resistor&>(d);
        body_ = o.body_;
    }

private:
    double now() const { return ohms_ * std::max(0.05, 1.0 + tempco_ * (celsius() - 25.0)); }
    Quad   s_;
    double ohms_ = 1.0, rated_ = 0.25, tempco_ = 0.0, heat_ = 0.0;
    Body   body_;
};

// A resistor whose value is set by its surroundings: temperature, light.
class Sensor : public Device {
public:
    void set(const Part& p) override {
        if (p.is == Is::Thermistor) {
            r0_ = p.get("ohms"), beta_ = p.get("beta"), around_ = p.get("celsius");
            heats_ = true;
        } else {
            ohms_ = p.get("ohms") * std::pow(std::max(p.get("lux"), 1e-3) / 10.0, -p.get("gamma"));
        }
        body_.set(1.0, 130.0, 1e-3, 0.05);  // (a small bead: 7 mW warm it by one degree)
    }
    void   plan(Plan& p) override { s_ = p.pair(0, 1); }
    void   load(Load& c) override { c.ohmic(s_, 0, 1, 1.0 / now()); }
    bool   accept(const View& v, const double* amps) override {
        heat_ = v.v(0, 1) * amps[0];
        body_.warm(heat_, v.t1 - v.t0);
        return false;
    }
    void   noise(const double*, std::vector<Noise>& n) const override { n.push_back({0, 1, 4.0 * kBoltzmann * (celsius() + kKelvin) / now()}); }
    double heat() const override { return heat_; }
    double celsius() const override { return (heats_ ? around_ : ambient) + body_.above(); }
    double seen(Seen s) const override { return s == kResistance ? now() : 0.0; }
    void   inherit(const Device& d) override { body_ = static_cast<const Sensor&>(d).body_; }

private:
    double now() const { return heats_ ? std::max(1.0, r0_ * std::exp(beta_ * (1.0 / (celsius() + kKelvin) - 1.0 / (25.0 + kKelvin)))) : ohms_; }
    Quad   s_;
    double ohms_ = 1e4, r0_ = 1e4, beta_ = 3950.0, around_ = 25.0, heat_ = 0.0;
    bool   heats_ = false;
    Body   body_;
};

class Potentiometer : public Device {
public:
    void set(const Part& p) override {
        ohms_          = p.get("ohms");
        rated_         = p.get("watts");
        const double x = std::clamp(p.get("turn") / 100.0, 0.0, 1.0);
        share_         = p.get("law") > 0.5 ? (std::pow(100.0, x) - 1.0) / 99.0 : x;
        const double k = 85.0 / rated_;
        body_.set(0.3 * k, 0.7 * k, 0.02, 0.2);
    }
    void plan(Plan& p) override { a_ = p.pair(0, 2), b_ = p.pair(2, 1); }
    void load(Load& c) override {
        c.ohmic(a_, 0, 2, burnt ? 1e-10 : 1.0 / left());
        c.ohmic(b_, 2, 1, burnt ? 1e-10 : 1.0 / right());
    }
    bool accept(const View& v, const double*) override {
        if (burnt) return false;
        const double a = v.v(0, 2) * v.v(0, 2) / left(), b = v.v(2, 1) * v.v(2, 1) / right();
        heat_ = a + b;
        // What a short piece of the track can take is less than what the whole of it can.
        body_.warm(a / std::max(0.05, share_) + b / std::max(0.05, 1.0 - share_), v.t1 - v.t0);
        if (body_.above() > 330.0) {
            burn("Its track burnt through: " + watts(heat_) + " in a potentiometer for " + watts(rated_) + ".");
            return true;
        }
        return false;
    }
    void noise(const double*, std::vector<Noise>& n) const override {
        const double kt = 4.0 * kBoltzmann * (celsius() + kKelvin);
        n.push_back({0, 2, kt / left()});
        n.push_back({2, 1, kt / right()});
    }
    double heat() const override { return burnt ? 0.0 : heat_; }
    double celsius() const override { return ambient + body_.above(); }
    void   inherit(const Device& d) override { body_ = static_cast<const Potentiometer&>(d).body_; }

private:
    double left() const { return std::max(0.5, ohms_ * share_); }  // (the wiper touches with half an ohm)
    double right() const { return std::max(0.5, ohms_ * (1.0 - share_)); }
    Quad   a_, b_;
    double ohms_ = 1e4, rated_ = 0.2, share_ = 0.5, heat_ = 0.0;
    Body   body_;
};

// ---- Contacts --------------------------------------------------------------------------------------------------
// A switch, a push button (pressed: Part::text is not used; the lab sets it with "on"), an ammeter, a voltmeter.
class Contact : public Device {
public:
    void set(const Part& p) override {
        ohms_ = std::max(1e-6, p.get("ohms"));
        if (p.is == Is::Voltmeter || p.is == Is::Ammeter) {
            closed_ = true;
            return;
        }
        bounce_        = p.get("bounce");
        const bool now = p.is == Is::Button ? (p.pressed != (p.get("kind") > 0.5)) : p.get("on") > 0.5;
        if (now != closed_ && started_ && bounce_ > 0.0) flips_ = 2 * (3 + static_cast<int>(wild() * 4.0));  // comes to rest closed or open, after this many
        else flips_ = 0;
        closed_ = now;
    }
    void   plan(Plan& p) override { s_ = p.pair(0, 1); }
    void   load(Load& c) override { c.ohmic(s_, 0, 1, touches() ? 1.0 / ohms_ : 1e-12); }
    double nextBreak(double) const override { return flips_ > 0 ? next_ : kNever; }
    bool   accept(const View& v, const double* amps) override {
        heat_    = v.v(0, 1) * amps[0];
        started_ = true;
        if (flips_ <= 0) {
            next_ = 0.0;
            return false;
        }
        if (next_ <= 0.0) {  // it was just touched: how long each bounce takes, at random but the same in every run
            next_ = v.t1 + bounce_ * 0.1 * (0.3 + wild());
            return false;
        }
        if (v.t1 < next_) return false;
        --flips_;
        next_ = flips_ > 0 ? next_ + bounce_ * (flips_ % 2 ? 0.08 : 0.2) * (0.3 + 1.4 * wild()) : 0.0;
        return true;
    }
    void   noise(const double*, std::vector<Noise>& n) const override { if (touches()) n.push_back({0, 1, 4.0 * kBoltzmann * (ambient + kKelvin) / ohms_}); }
    double heat() const override { return heat_; }
    double seen(Seen s) const override { return s == kClosed && touches() ? 1.0 : 0.0; }
    void   inherit(const Device& d) override {
        const Contact& o = static_cast<const Contact&>(d);
        const bool     want = closed_;
        closed_ = o.closed_, flips_ = o.flips_, next_ = o.next_, seed_ = o.seed_, started_ = o.started_;
        if (want != closed_) closed_ = want, flips_ = 0;
    }

private:
    bool   touches() const { return closed_ != (flips_ % 2 == 1); }
    double wild() { return (seed_ = seed_ * 1103515245u + 12345u, ((seed_ >> 16) & 0x7fff) / 32768.0); }
    Quad     s_;
    double   ohms_ = 0.02, bounce_ = 0.0, next_ = 0.0, heat_ = 0.0;
    bool     closed_ = false, started_ = false;
    int      flips_ = 0;
    unsigned seed_ = 7;
};

class Changeover : public Device {
public:
    void set(const Part& p) override { ohms_ = std::max(1e-6, p.get("ohms")), lower_ = p.get("on") > 0.5; }
    void plan(Plan& p) override { a_ = p.pair(0, 1), b_ = p.pair(0, 2); }
    void load(Load& c) override {
        c.ohmic(a_, 0, 1, lower_ ? 1e-12 : 1.0 / ohms_);
        c.ohmic(b_, 0, 2, lower_ ? 1.0 / ohms_ : 1e-12);
    }
    bool   accept(const View& v, const double* amps) override { return heat_ = amps[0] * v.v(0) + amps[1] * v.v(1) + amps[2] * v.v(2), false; }
    double heat() const override { return heat_; }
    double seen(Seen s) const override { return s == kClosed && lower_ ? 1.0 : 0.0; }

private:
    Quad   a_, b_;
    double ohms_ = 0.02, heat_ = 0.0;
    bool   lower_ = false;
};

class Fuse : public Device {
public:
    void set(const Part& p) override {
        rated_ = p.get("amps"), tau_ = p.get("speed");
        ohms_  = 0.08 / rated_;
    }
    void plan(Plan& p) override { s_ = p.pair(0, 1); }
    void load(Load& c) override { c.ohmic(s_, 0, 1, burnt ? 1e-10 : 1.0 / ohms_); }
    bool accept(const View& v, const double* amps) override {
        heat_ = v.v(0, 1) * amps[0];
        if (burnt) return false;
        const double i = amps[0] / (1.45 * rated_), end = i * i;  // the wire's temperature: 1 is where it melts
        warm_ = end + (warm_ - end) * std::exp(-(v.t1 - v.t0) / tau_);
        if (warm_ >= 1.0) {
            burn("It melted at " + showValue(std::fabs(amps[0]), "A", 3) + ": it is made for " + showValue(rated_, "A", 3, true) + ".");
            return true;
        }
        return false;
    }
    double heat() const override { return heat_; }
    double celsius() const override { return ambient + 1000.0 * std::min(1.0, warm_); }
    void   inherit(const Device& d) override { warm_ = static_cast<const Fuse&>(d).warm_; }

private:
    Quad   s_;
    double rated_ = 1.0, tau_ = 0.1, ohms_ = 0.08, warm_ = 0.0, heat_ = 0.0;
};

// ---- Capacitors ---------------------------------------------------------------------------------------------------
// The capacitance proper stands between an inner node and the second terminal; the resistance and inductance of the leads
// come before it.
class Capacitor : public Device {
public:
    explicit Capacitor(const Part& p) : polar_(p.is == Is::Electrolytic), plates_(p.is == Is::Plates) {
        coil_ = !plates_ && p.get("esl") > 0.0;
        curved = polar_;
    }
    void set(const Part& p) override {
        start_ = p.get("start");
        if (plates_) {
            const double gap = p.get("gap");
            farads_ = kEps0 * p.get("er") * p.get("area") * 1e-4 / gap;
            rated_  = p.get("strength") * gap;
            esr_ = 1e-3, leak_ = 1e14;
        } else {
            farads_ = p.get("farads"), rated_ = p.get("volts"), leak_ = p.get("holds") / farads_;
            esr_ = std::max(1e-5, p.get("esr")), esl_ = p.get("esl");
        }
        body_.set(20.0, 40.0, 0.2, 1.0 + 4e3 * farads_);
        reverse_ = 0.1 * farads_ / 1e-4;
    }
    bool    fits(const Part& p) const override { return plates_ || coil_ == (p.get("esl") > 0.0); }
    int     unknowns() const override { return coil_ ? 2 : 1; }
    Unknown unknown(int k) const override { return k == 0 ? Unknown{1e-6, true} : Unknown{1e-8, true}; }
    void plan(Plan& p) override {
        inner_ = p.pair(2, 1);
        if (coil_) {
            in_ = p.slot(0, 3), out_ = p.slot(2, 3);
            va_ = p.slot(3, 0), vm_ = p.slot(3, 2), ii_ = p.slot(3, 3);
        } else {
            lead_ = p.pair(0, 2);
        }
    }
    void load(Load& c) override {
        const double v = c.v(2, 1);
        if (coil_) {
            const double i = c.x[c.row[3]];
            c.current(0, 2, i);
            c.g[in_] += 1.0, c.g[out_] -= 1.0;
            c.f[3] += c.v(0, 2) - esr_ * i;
            c.g[va_] += 1.0, c.g[vm_] -= 1.0, c.g[ii_] -= esr_;
            c.q[3] -= esl_ * i, c.c[ii_] -= esl_;
        } else {
            c.ohmic(lead_, 0, 2, 1.0 / esr_);
        }
        c.charge(2, 1, farads_ * v);
        c.capacity(inner_, farads_);
        c.ohmic(inner_, 2, 1, broken_ || spark_ ? 1.0 : 1.0 / leak_);
        if (polar_ && v < -0.8) {  // the wrong way round the oxide layer dissolves and conducts
            const double u = -v - 0.8;
            c.current(2, 1, -reverse_ * u * u);
            c.slope(inner_, 2.0 * reverse_ * u);
        }
    }
    void rest(double* x) const override { x[0] = x[2] = start_; }
    bool accept(const View& v, const double* amps) override {
        const double u = v.v(2, 1), i = amps[0];
        heat_ = esr_ * i * i + u * u / leak_ + (polar_ && u < -0.8 ? reverse_ * (-u - 0.8) * (-u - 0.8) * -u : 0.0);
        if (plates_) {  // a spark jumps over, and goes out when the charge is gone
            const bool was = spark_;
            if (!spark_ && std::fabs(u) > rated_) spark_ = true;
            else if (spark_ && std::fabs(u) < 0.02 * rated_) spark_ = false;
            return spark_ != was;
        }
        if (burnt) return false;
        body_.warm(heat_, v.t1 - v.t0);
        const double most = polar_ ? 1.6 * rated_ : 2.5 * rated_;
        if (std::fabs(u) > most) {
            broken_ = true;
            burn("Its insulation broke through at " + showValue(std::fabs(u), "V") + ": it is made for " + showValue(rated_, "V", 3, true) + ".");
            return true;
        }
        if (celsius() > 150.0) {
            burn(polar_ && u < -0.8 ? "It burst: it was connected the wrong way round." : "It burst: it got hotter than 150 \xC2\xB0" "C inside.");
            farads_ *= 1e-3, reverse_ = 0.0;
            return true;
        }
        return false;
    }
    void   noise(const double*, std::vector<Noise>& n) const override { n.push_back({0, 2, 4.0 * kBoltzmann * (celsius() + kKelvin) / esr_}); }
    double heat() const override { return heat_; }
    double stored(const double* x) const override {
        const double u = x[2] - x[1];
        return 0.5 * farads_ * u * u + (coil_ ? 0.5 * esl_ * x[3] * x[3] : 0.0);
    }
    double celsius() const override { return ambient + body_.above(); }
    double seen(Seen s) const override { return s == kCapacitance ? farads_ : s == kGlow && spark_ ? 1.0 : 0.0; }
    void   inherit(const Device& d) override {
        const Capacitor& o = static_cast<const Capacitor&>(d);
        body_ = o.body_, spark_ = o.spark_;
    }

private:
    bool   polar_, plates_, coil_ = false, broken_ = false, spark_ = false;
    double farads_ = 1e-7, rated_ = 50.0, start_ = 0.0, esr_ = 0.02, esl_ = 0.0, leak_ = 1e11, reverse_ = 0.0, heat_ = 0.0;
    Quad   inner_, lead_;
    int    in_ = 0, out_ = 0, va_ = 0, vm_ = 0, ii_ = 0;
    Body   body_;
};

// ---- Coils ----------------------------------------------------------------------------------------------------------
// The flux of a core that fills up: at 'full' amperes its inductance has dropped by half. Returns the flux; l its slope.
double coreFlux(double henries, double full, double i, double& l) {
    if (full <= 0.0) {
        l = henries;
        return henries * i;
    }
    const double air = 0.02 * henries, x = i / full;
    l = air + (henries - air) / (1.0 + x * x);
    return air * i + (henries - air) * full * std::atan(x);
}

// An inductor, a coil given by its shape, or a long wire: its own unknown is its current.
// A winding on iron, with the current i at its terminals: resistance, inductance, and beside the inductance alone what the
// iron loses. (Its eddy currents quench the ringing that a coil would else keep up for ages when its circuit is opened.)
// In series with it there may be a voltage from motion, 'emf'.
struct Winding {
    double ohms = 1.0, henries = 1e-3, iron = 0.0, farads = 0.0;  // iron: S
    int    in = 0, out = 0, va = 0, vb = 0, ii = 0;
    Quad   across;
    void plan(Plan& p, int a, int b, int row) {
        in = p.slot(a, row), out = p.slot(b, row), va = p.slot(row, a), vb = p.slot(row, b), ii = p.slot(row, row), across = p.pair(a, b);
    }
    // The current that makes its field: what flows, less what the iron takes.
    double field(double u, double emf, double i) const { return i - iron * (u - emf - ohms * i); }
    double heat(double u, double emf, double i) const { return ohms * i * i + iron * (u - emf - ohms * i) * (u - emf - ohms * i); }
    double stored(double u, double emf, double i) const { return 0.5 * henries * field(u, emf, i) * field(u, emf, i) + 0.5 * farads * u * u; }
    // The equation of its row: u - r i - emf - d(flux)/dt = 0. How the emf changes is the caller's: see turns().
    void load(Load& c, int a, int b, int row, double r, double emf = 0.0) const {
        const double i = c.x[c.row[row]], u = c.v(a, b);
        c.current(a, b, i);
        c.g[in] += 1.0, c.g[out] -= 1.0;
        c.f[row] += u - r * i - emf;
        c.g[va] += 1.0, c.g[vb] -= 1.0, c.g[ii] -= r;
        c.q[row] -= henries * field(u, emf, i);
        c.c[ii] -= henries * (1.0 + iron * ohms), c.c[va] += henries * iron, c.c[vb] -= henries * iron;
        c.charge(a, b, farads * u), c.capacity(across, farads);
    }
    // Its emf is k times the unknown whose slot in its row this is.
    void turns(Load& c, int slot, double k) const { c.g[slot] -= k, c.c[slot] -= henries * iron * k; }
};

class Inductor : public Device {
public:
    explicit Inductor(const Part& p) : is_(p.is) { curved = p.is == Is::Inductor && p.get("sat") > 0.0; }
    void set(const Part& p) override {
        switch (is_) {
            case Is::Coil: {
                const double r = 0.5 * p.get("diameter"), l = p.get("length"), n = p.get("turns");
                radius_  = 0.5 * p.get("wire");
                metres_  = n * std::hypot(2.0 * kPi * r, l / n);
                rho_     = metalOf(0).rho;
                henries_ = coilInductance(n, r, l) * p.get("core");
                ohms_    = metres_ * rho_ / (kPi * radius_ * radius_);
                break;
            }
            case Is::Wire:
                metres_  = p.get("metres");
                radius_  = 0.5 * p.get("diameter");
                rho_     = metalOf(static_cast<int>(p.get("metal"))).rho;
                henries_ = wireInductance(metres_, 2.0 * radius_);
                ohms_    = metres_ * rho_ / (kPi * radius_ * radius_);
                break;
            default:
                henries_ = p.get("henries"), ohms_ = std::max(1e-6, p.get("ohms"));
                full_ = p.get("sat"), start_ = p.get("start"), farads_ = p.get("farads");
                lost_ = p.get("core") > 0.0 ? 1.0 / p.get("core") : 0.0;
        }
    }
    bool    fits(const Part& p) const override { return is_ != Is::Inductor || curved == (p.get("sat") > 0.0); }
    int     unknowns() const override { return 1; }
    Unknown unknown(int) const override { return {1e-9, true}; }
    void plan(Plan& p) override {
        s_ = p.pair(0, 1);
        in_ = p.slot(0, 2), out_ = p.slot(1, 2), va_ = p.slot(2, 0), vb_ = p.slot(2, 1), ii_ = p.slot(2, 2);
    }
    void load(Load& c) override {
        const double i = c.x[c.row[2]];
        c.current(0, 1, i);
        c.g[in_] += 1.0, c.g[out_] -= 1.0;
        c.f[2] += c.v(0, 1) - ohms_ * i;
        c.g[va_] += 1.0, c.g[vb_] -= 1.0, c.g[ii_] -= ohms_;
        double l;
        c.q[2] -= coreFlux(henries_, full_, i, l);
        c.c[ii_] -= l;
        if (farads_ > 0.0) {
            c.charge(0, 1, farads_ * c.v(0, 1));
            c.capacity(s_, farads_);
        }
        if (lost_ > 0.0) c.ohmic(s_, 0, 1, lost_);
    }
    void rest(double* x) const override { x[2] = start_; }
    bool accept(const View& v, const double*) override {
        const double i = v.v(2), u = v.v(0, 1);
        heat_ = ohms_ * i * i + lost_ * u * u;
        coreFlux(henries_, full_, i, now_);
        return false;
    }
    void ac(AcLoad& c) override {
        if (is_ == Is::Inductor) return;
        // The current crowds into the skin of the wire.
        const std::complex<double> z = wireImpedance(c.w, radius_, rho_) * metres_, low(ohms_, c.w * kMu0 / (8.0 * kPi) * metres_);
        c.add(ii_, -(z - low));
    }
    void   noise(const double*, std::vector<Noise>& n) const override {
        n.push_back({2, -1, 4.0 * kBoltzmann * (ambient + kKelvin) * ohms_});
        if (lost_ > 0.0) n.push_back({0, 1, 4.0 * kBoltzmann * (ambient + kKelvin) * lost_});
    }
    double heat() const override { return heat_; }
    double stored(const double* x) const override {
        const double u = x[0] - x[1], i = x[2];
        double       energy = 0.5 * henries_ * i * i;
        if (full_ > 0.0) {  // the integral of i d(flux)
            const double air = 0.02 * henries_, y = i / full_;
            energy = 0.5 * air * i * i + 0.5 * (henries_ - air) * full_ * full_ * std::log1p(y * y);
        }
        return energy + 0.5 * farads_ * u * u;
    }
    double seen(Seen s) const override { return s == kInductance ? (now_ > 0.0 ? now_ : henries_) : s == kResistance ? ohms_ : 0.0; }

private:
    Is     is_;
    double henries_ = 1e-3, ohms_ = 1e-6, full_ = 0.0, start_ = 0.0, farads_ = 0.0, lost_ = 0.0, heat_ = 0.0, now_ = 0.0;
    double radius_ = 1e-4, metres_ = 1.0, rho_ = 1.7e-8;
    Quad   s_;
    int    in_ = 0, out_ = 0, va_ = 0, vb_ = 0, ii_ = 0;
};

// Two coils that share flux: a transformer, or two coils in the air. Its own unknowns are the two currents.
class Transformer : public Device {
public:
    explicit Transformer(const Part& p) : air_(p.is == Is::CoilPair) { curved = !air_ && p.get("sat") > 0.0; }
    void set(const Part& p) override {
        if (air_) {
            const double n1 = p.get("turns1"), n2 = p.get("turns2"), r1 = 0.5 * p.get("diameter1"), r2 = 0.5 * p.get("diameter2"), w = p.get("wire");
            const double a = kPi * 0.25 * w * w, len1 = n1 * w, len2 = n2 * w;
            const double l1 = coilInductance(n1, r1, len1), l2 = coilInductance(n2, r2, len2);
            const double m = std::min(coilsMutual(n1, r1, len1, n2, r2, len2, p.get("distance")), 0.999 * std::sqrt(l1 * l2));
            // The same as an ideal transformer with stray inductances.
            n_ = std::sqrt(l1 / l2);
            main_ = m * n_, stray1_ = l1 - m * n_, stray2_ = l2 - m / n_;
            r1_ = metalOf(0).rho * n1 * 2.0 * kPi * r1 / a, r2_ = metalOf(0).rho * n2 * 2.0 * kPi * r2 / a;
            k_ = m / std::sqrt(l1 * l2);
        } else {
            const double l = p.get("henries");
            n_ = p.get("ratio"), k_ = std::clamp(p.get("k"), 0.0, 1.0);
            main_ = k_ * l, stray1_ = (1.0 - k_) * l, stray2_ = stray1_ / (n_ * n_);
            r1_ = std::max(1e-6, p.get("ohms1")), r2_ = std::max(1e-6, p.get("ohms2")), full_ = p.get("sat");
        }
        // Each winding has a capacitance, and rings about ten times (without iron a hundred times) when it is left alone.
        farads_ = air_ ? 5e-12 : 1e-10;
        const double l1 = main_ + stray1_, l2 = l1 / (n_ * n_), rings = air_ ? 100.0 : 10.0;
        lost_[0] = std::sqrt(farads_ / l1) / rings, lost_[1] = std::sqrt(farads_ / l2) / rings;
    }
    bool    fits(const Part& p) const override { return air_ || curved == (p.get("sat") > 0.0); }
    int     unknowns() const override { return 2; }
    int     side(int pin) const override { return pin / 2; }
    Unknown unknown(int) const override { return {1e-9, true}; }
    void plan(Plan& p) override {
        for (int k = 0; k < 2; ++k) {
            const int a = 2 * k, b = a + 1, i = 4 + k;
            in_[k] = p.slot(a, i), out_[k] = p.slot(b, i), va_[k] = p.slot(i, a), vb_[k] = p.slot(i, b), across_[k] = p.pair(a, b);
            for (int j = 0; j < 2; ++j) ii_[k][j] = p.slot(i, 4 + j);
        }
    }
    void load(Load& c) override {
        const double i1 = c.x[c.row[4]], i2 = c.x[c.row[5]];
        c.current(0, 1, i1);
        c.current(2, 3, i2);
        double       l;
        const double flux = coreFlux(main_, full_, i1 + i2 / n_, l);
        c.f[4] += c.v(0, 1) - r1_ * i1;
        c.f[5] += c.v(2, 3) - r2_ * i2;
        c.q[4] -= stray1_ * i1 + flux;
        c.q[5] -= stray2_ * i2 + flux / n_;
        for (int k = 0; k < 2; ++k) c.g[in_[k]] += 1.0, c.g[out_[k]] -= 1.0, c.g[va_[k]] += 1.0, c.g[vb_[k]] -= 1.0;
        c.g[ii_[0][0]] -= r1_, c.g[ii_[1][1]] -= r2_;
        c.c[ii_[0][0]] -= stray1_ + l, c.c[ii_[0][1]] -= l / n_;
        c.c[ii_[1][0]] -= l / n_, c.c[ii_[1][1]] -= stray2_ + l / (n_ * n_);
        for (int k = 0; k < 2; ++k) {
            c.charge(2 * k, 2 * k + 1, farads_ * c.v(2 * k, 2 * k + 1)), c.capacity(across_[k], farads_);
            c.ohmic(across_[k], 2 * k, 2 * k + 1, lost_[k]);
        }
    }
    bool accept(const View& v, const double*) override {
        heat_ = r1_ * v.v(4) * v.v(4) + r2_ * v.v(5) * v.v(5) + lost_[0] * v.v(0, 1) * v.v(0, 1) + lost_[1] * v.v(2, 3) * v.v(2, 3);
        return false;
    }
    void noise(const double*, std::vector<Noise>& n) const override {
        n.push_back({4, -1, 4.0 * kBoltzmann * (ambient + kKelvin) * r1_});
        n.push_back({5, -1, 4.0 * kBoltzmann * (ambient + kKelvin) * r2_});
    }
    double heat() const override { return heat_; }
    double stored(const double* x) const override {
        const double i1 = x[4], i2 = x[5], im = i1 + i2 / n_;
        double       core = 0.5 * main_ * im * im;
        if (full_ > 0.0) {
            const double air = 0.02 * main_, y = im / full_;
            core = 0.5 * air * im * im + 0.5 * (main_ - air) * full_ * full_ * std::log1p(y * y);
        }
        return 0.5 * stray1_ * i1 * i1 + 0.5 * stray2_ * i2 * i2 + core + 0.5 * farads_ * ((x[0] - x[1]) * (x[0] - x[1]) + (x[2] - x[3]) * (x[2] - x[3]));
    }
    double seen(Seen s) const override { return s == kCoupling ? k_ : s == kInductance ? main_ + stray1_ : 0.0; }

private:
    bool   air_;
    double n_ = 1.0, k_ = 1.0, main_ = 1.0, stray1_ = 0.0, stray2_ = 0.0, r1_ = 1e-6, r2_ = 1e-6, full_ = 0.0, heat_ = 0.0, farads_ = 0.0, lost_[2] = {};
    int    in_[2] = {}, out_[2] = {}, va_[2] = {}, vb_[2] = {}, ii_[2][2] = {};
    Quad   across_[2];
};

// A quartz crystal: a coil, a capacitor and a resistor in series that stand for its bending, beside its plates.
class Crystal : public Device {
public:
    void set(const Part& p) override {
        const double w = 2.0 * kPi * p.get("hertz");
        c1_ = p.get("motional"), c0_ = p.get("farads");
        l1_ = 1.0 / (w * w * c1_), r1_ = w * l1_ / p.get("q");
        step_ = 1.0 / (24.0 * p.get("hertz"));
    }
    int     unknowns() const override { return 2; }  // the current of the bending, and the voltage of its capacitor
    Unknown unknown(int k) const override { return k == 0 ? Unknown{1e-12, true} : Unknown{1e-6, true}; }
    double  longestStep() const override { return step_; }
    void plan(Plan& p) override {
        s_ = p.pair(0, 1);
        in_ = p.slot(0, 2), out_ = p.slot(1, 2), va_ = p.slot(2, 0), vb_ = p.slot(2, 1), ii_ = p.slot(2, 2), iu_ = p.slot(2, 3), ui_ = p.slot(3, 2), uu_ = p.slot(3, 3);
    }
    void load(Load& c) override {
        const double i = c.x[c.row[2]], u = c.x[c.row[3]];
        c.current(0, 1, i);
        c.g[in_] += 1.0, c.g[out_] -= 1.0;
        c.f[2] += c.v(0, 1) - r1_ * i - u;
        c.g[va_] += 1.0, c.g[vb_] -= 1.0, c.g[ii_] -= r1_, c.g[iu_] -= 1.0;
        c.q[2] -= l1_ * i, c.c[ii_] -= l1_;
        c.f[3] -= i, c.g[ui_] -= 1.0;
        c.q[3] += c1_ * u, c.c[uu_] += c1_;
        c.charge(0, 1, c0_ * c.v(0, 1));
        c.capacity(s_, c0_);
        c.f[3] += 1e-18 * u, c.g[uu_] += 1e-18;
    }
    bool   accept(const View& v, const double*) override { return heat_ = r1_ * v.v(2) * v.v(2), false; }
    double heat() const override { return heat_; }
    double stored(const double* x) const override { return 0.5 * (l1_ * x[2] * x[2] + c1_ * x[3] * x[3] + c0_ * (x[0] - x[1]) * (x[0] - x[1])); }

private:
    double c0_ = 1e-12, c1_ = 1e-15, l1_ = 1.0, r1_ = 1.0, step_ = 1e-6, heat_ = 0.0;
    Quad   s_;
    int    in_ = 0, out_ = 0, va_ = 0, vb_ = 0, ii_ = 0, iu_ = 0, ui_ = 0, uu_ = 0;
};

// ---- Sources ------------------------------------------------------------------------------------------------------
// A voltage behind a resistance. Its own unknown is the current that flows into its plus end.
class Source : public Device {
public:
    int     unknowns() const override { return 1; }
    Unknown unknown(int) const override { return {1e-9, false}; }
    void plan(Plan& p) override { in_ = p.slot(0, 2), out_ = p.slot(1, 2), va_ = p.slot(2, 0), vb_ = p.slot(2, 1), ii_ = p.slot(2, 2); }
    void load(Load& c) override {
        const double i = c.x[c.row[2]];
        c.current(0, 1, i);
        c.g[in_] += 1.0, c.g[out_] -= 1.0;
        c.f[2] += c.v(0, 1) - c.source * volts(c) - ohms_ * i;
        c.g[va_] += 1.0, c.g[vb_] -= 1.0, c.g[ii_] -= ohms_;
    }
    bool drive(double* rhs) const override { return rhs[2] = 1.0, true; }
    bool accept(const View& v, const double*) override { return heat_ = ohms_ * v.v(2) * v.v(2), false; }
    void noise(const double*, std::vector<Noise>& n) const override { n.push_back({2, -1, 4.0 * kBoltzmann * (ambient + kKelvin) * ohms_}); }
    double heat() const override { return heat_; }

protected:
    virtual double volts(const Load& c) = 0;
    double ohms_ = 0.01, heat_ = 0.0;
    int    in_ = 0, out_ = 0, va_ = 0, vb_ = 0, ii_ = 0;
};

class Battery : public Source {
public:
    void set(const Part& p) override {
        full_ = p.get("volts"), inner_ = p.get("ohms"), coulombs_ = 3600.0 * p.get("amphours"), first_ = p.get("charge") / 100.0;
        if (!running_) charge_ = first_;
        ohms_ = inner_ * (1.0 + 0.8 * (1.0 - charge_));
    }
    bool accept(const View& v, const double* amps) override {
        running_ = true;
        Source::accept(v, amps);
        charge_ = std::clamp(charge_ + v.v(2) * (v.t1 - v.t0) / coulombs_, 0.0, 1.0);
        ohms_   = inner_ * (1.0 + 0.8 * (1.0 - charge_));
        return false;
    }
    double seen(Seen s) const override { return s == kCharge ? charge_ : 0.0; }
    void   inherit(const Device& d) override { charge_ = static_cast<const Battery&>(d).charge_, running_ = true; }

protected:
    // Falls slowly at first, and quickly when it is nearly empty.
    double volts(const Load&) override { return full_ * (1.0 - 0.15 * (1.0 - charge_) - 0.35 * std::exp(-25.0 * charge_)); }

private:
    double full_ = 9.0, inner_ = 1.0, coulombs_ = 1.0, charge_ = 1.0, first_ = 1.0;
    bool   running_ = false;
};

// A bench supply: above its current limit the voltage gives way.
class Supply : public Source {
public:
    Supply() { curved = true; }
    void set(const Part& p) override { volts_ = p.get("volts"), limit_ = p.get("amps"), ohms_ = p.get("ohms"); }
    void load(Load& c) override {
        Source::load(c);
        const double i = c.x[c.row[2]], w = 0.002 * limit_, steepness = 300.0 * (std::fabs(volts_) + 1.0) / limit_;
        double       over, under;
        c.f[2] += steepness * w * (bend((-i - limit_) / w, over) - bend((i - limit_) / w, under));
        c.g[ii_] -= steepness * (over + under);
        limits_ = over > 0.5 || under > 0.5;
    }
    double seen(Seen s) const override { return s == kLevel && limits_ ? 1.0 : 0.0; }

protected:
    double volts(const Load&) override { return volts_; }

private:
    double volts_ = 5.0, limit_ = 1.0;
    bool   limits_ = false;
};

class Sine : public Source {
public:
    void set(const Part& p) override {
        const double w = 2.0 * kPi * p.get("hertz");
        if (started_ && w != w_) phase_ = std::fmod(w_ * now_ + phase_ - w * now_, 2.0 * kPi);  // its frequency is turned: no jump
        else if (!started_) phase_ = p.get("phase") * kPi / 180.0;
        w_ = w, peak_ = p.get("volts"), offset_ = p.get("offset"), ohms_ = p.get("ohms");
    }
    double longestStep() const override { return 2.0 * kPi / (32.0 * w_); }
    bool   accept(const View& v, const double* amps) override { return now_ = v.t1, started_ = true, Source::accept(v, amps); }
    void   inherit(const Device& d) override {
        const Sine& o = static_cast<const Sine&>(d);
        now_ = o.now_, started_ = o.started_, phase_ = o.phase_;
        if (w_ != o.w_) phase_ = std::fmod(o.w_ * now_ + o.phase_ - w_ * now_, 2.0 * kPi);
    }

protected:
    double volts(const Load& c) override { return offset_ + (c.still ? 0.0 : peak_ * std::sin(w_ * c.t + phase_)); }

private:
    double peak_ = 5.0, w_ = 6283.0, offset_ = 0.0, phase_ = 0.0, now_ = 0.0;
    bool   started_ = false;
};

// Square, triangle, sawtooth and single pulses are made of straight pieces, each from one corner to the next.
class Generator : public Source {
public:
    void set(const Part& p) override {
        shape_ = static_cast<int>(p.get("shape"));
        low_ = p.get("low"), high_ = p.get("high"), ohms_ = p.get("ohms");
        duty_ = std::clamp(p.get("duty") / 100.0, 0.0, 1.0), rise_ = p.get("rise"), delay_ = p.get("delay");
        const double period = 1.0 / p.get("hertz");
        if (running_ && period != period_) {  // its frequency is turned: goes on from the same place in the period
            const double at = (now_ - zero_) / period_;
            zero_           = now_ - (at - std::floor(at)) * period;
            cycle_          = 0;
        }
        period_ = period;
        if (!running_) zero_ = delay_;
        place(now_);
    }
    double nextBreak(double t) const override { return shape_ == 3 ? (t < zero_ ? zero_ : kNever) : end_ > t ? end_ : kNever; }
    double longestStep() const override { return shape_ == 3 ? period_ / 32.0 : kNever; }
    void   rest(double*) const override {}
    bool   accept(const View& v, const double* amps) override {
        Source::accept(v, amps);
        now_ = v.t1;
        if (!running_) {
            running_ = true;
            place(now_);
            return true;
        }
        if (shape_ == 3 || now_ < end_) return false;
        advance();
        return true;
    }
    double seen(Seen s) const override { return s == kLevel && value(now_) > 0.5 * (low_ + high_) ? 1.0 : 0.0; }
    void   inherit(const Device& d) override {
        const Generator& o = static_cast<const Generator&>(d);
        running_ = o.running_, now_ = o.now_, zero_ = o.zero_;
        if (o.period_ != period_) {
            const double at = (now_ - zero_) / o.period_;
            zero_           = now_ - (at - std::floor(at)) * period_;
        }
        if (running_) place(now_);
    }

protected:
    double volts(const Load& c) override { return c.still ? (shape_ == 3 ? 0.5 * (low_ + high_) : low_) : value(c.t); }

private:
    // The corners of one period: when, and how high from there on (a jump has two corners at one time).
    int corners(double* t, double* v) const {
        const double edge = rise_ < finest ? 0.0 : std::min(rise_, 0.45 * period_);
        if (shape_ == 1) {
            t[0] = 0.0, v[0] = low_, t[1] = std::clamp(duty_, 0.001, 0.999) * period_, v[1] = high_;
            return 2;
        }
        if (shape_ == 2) {
            t[0] = 0.0, v[0] = low_, t[1] = period_ - edge, v[1] = high_;
            if (edge <= 0.0) return t[2] = period_, v[2] = low_, 3;
            return 2;
        }
        const double on = duty_ * period_;
        if (duty_ <= 0.0 || duty_ >= 1.0) {
            t[0] = 0.0, v[0] = duty_ >= 1.0 ? high_ : low_;
            return 1;
        }
        const double up = std::min(edge, on), down = std::min(edge, period_ - on);
        t[0] = 0.0, v[0] = low_, t[1] = up, v[1] = high_, t[2] = on, v[2] = high_, t[3] = on + down, v[3] = low_;
        return 4;
    }
    // Finds the piece that goes on from time t.
    void place(double t) {
        cycle_ = std::floor((t - zero_) / period_ + 1e-9);
        piece_ = -1;
        aim(t);
        for (int guard = 0; guard < 12 && end_ <= t; ++guard) advance();
    }
    void aim(double t) {
        if (t < zero_ - 1e-15 || cycle_ < 0) {
            cycle_ = -1, piece_ = -1;
            begin_ = t, end_ = zero_, from_ = to_ = low_;
            return;
        }
        piece_ = 0;
        fill();
    }
    void advance() {
        const double at = end_;
        for (int guard = 0; guard < 12; ++guard) {
            double t[5], v[5];
            const int n = corners(t, v);
            if (cycle_ < 0 || ++piece_ >= n) cycle_ += 1.0, piece_ = 0;
            fill();
            if (end_ > at + 1e-6 * period_ * 1e-6) return;
        }
    }
    void fill() {
        if (shape_ == 4 && cycle_ > 0) {  // a single pulse is over
            begin_ = zero_ + period_, end_ = kNever, from_ = to_ = low_;
            return;
        }
        double t[5], v[5];
        const int n = corners(t, v);
        piece_ = std::min(piece_, n - 1);
        const double start = zero_ + cycle_ * period_;
        begin_ = start + t[piece_], from_ = v[piece_];
        if (piece_ + 1 < n) end_ = start + t[piece_ + 1], to_ = v[piece_ + 1];
        else end_ = start + period_, to_ = shape_ == 1 || shape_ == 2 ? low_ : v[n - 1];
        if (n == 3 && piece_ == 2) end_ = begin_;  // (the jump at the end of a sawtooth)
        if (duty_ <= 0.0 || duty_ >= 1.0) to_ = from_;
    }
    double value(double t) const {
        if (shape_ == 3) return t < zero_ ? 0.5 * (low_ + high_) : 0.5 * (low_ + high_) + 0.5 * (high_ - low_) * std::sin(2.0 * kPi * (t - zero_) / period_);
        if (!(end_ > begin_) || end_ >= kNever) return to_;
        return from_ + (to_ - from_) * std::clamp((t - begin_) / (end_ - begin_), 0.0, 1.0);
    }
    int    shape_ = 0, piece_ = -1;
    double low_ = 0.0, high_ = 5.0, duty_ = 0.5, rise_ = 0.0, delay_ = 0.0, period_ = 1e-3;
    double zero_ = 0.0, cycle_ = -1.0, begin_ = 0.0, end_ = 0.0, from_ = 0.0, to_ = 0.0, now_ = 0.0;
    bool   running_ = false;
};

class CurrentSource : public Device {
public:
    CurrentSource() { curved = true; }
    void set(const Part& p) override { amps_ = p.get("amps"); }
    void plan(Plan& p) override { s_ = p.pair(0, 1); }
    void load(Load& c) override {
        // Constant up to 1 kV, where it gives up.
        const double v = c.v(0, 1), x = (v - 1000.0) / 5.0;
        double       slope;
        const double off = 0.5 * (1.0 + level(0.5 * x, slope)), i = c.source * amps_;
        c.current(0, 1, -i * (1.0 - off));
        c.slope(s_, i * slope * 0.05);
    }
    bool drive(double* rhs) const override { return rhs[0] = 1.0, rhs[1] = -1.0, true; }

private:
    Quad   s_;
    double amps_ = 0.01;
};

// A solar panel: a current set free by light, beside the diode that it is.
class Solar : public Device {
public:
    Solar() { curved = true; }
    void set(const Part& p) override {
        const double voc = p.get("volts"), isc = p.get("amps"), cells = std::max(1.0, std::round(voc / 0.6));
        nvt_     = 1.3 * cells * thermalVolts(25.0);
        is_      = isc / (std::exp(voc / nvt_) - 1.0);
        light_   = isc * p.get("light") / 1000.0;
        rs_      = 0.04 * voc / isc, shunt_ = isc / (60.0 * voc);
        critical_ = nvt_ * std::log(nvt_ / (std::sqrt(2.0) * is_));
    }
    int     unknowns() const override { return 1; }
    Unknown unknown(int) const override { return {1e-6, true}; }
    void plan(Plan& p) override { lead_ = p.pair(0, 2), inner_ = p.pair(2, 1); }
    void load(Load& c) override {
        c.ohmic(lead_, 0, 2, 1.0 / rs_);
        c.ohmic(inner_, 2, 1, shunt_);
        const double v = c.v(2, 1);
        double       slope;
        was_ = stepUp(v, was_, nvt_, critical_, c.limited);
        const double e = steep(was_ / nvt_, slope), g = is_ * slope / nvt_;
        c.current(2, 1, is_ * (e - 1.0) + g * (v - was_) - c.source * light_);
        c.slope(inner_, g);
    }
    bool accept(const View& v, const double* amps) override { return heat_ = amps[0] * v.v(0) + amps[1] * v.v(1), false; }

private:
    Quad   lead_, inner_;
    double nvt_ = 0.1, is_ = 1e-9, light_ = 0.1, rs_ = 0.1, shunt_ = 1e-3, critical_ = 1.0, was_ = 0.0, heat_ = 0.0;
};

// Ideal building blocks: an output that follows the voltage between the inputs exactly.
class Gain : public Device {
public:
    explicit Gain(const Part& p) : volts_(p.is == Is::VoltageGain) {}
    void set(const Part& p) override { gain_ = p.get(volts_ ? "gain" : "siemens"); }
    int  unknowns() const override { return volts_ ? 1 : 0; }
    int  side(int pin) const override { return std::min(pin, 2); }  // (no current flows at its inputs)
    void plan(Plan& p) override {
        if (volts_) {
            in_ = p.slot(2, 4), out_ = p.slot(3, 4);
            for (int k = 0; k < 4; ++k) v_[k] = p.slot(4, k);
        } else {
            s_ = p.quad(3, 2, 0, 1);
        }
    }
    void load(Load& c) override {
        const double u = c.v(0, 1);
        if (volts_) {
            c.current(2, 3, c.x[c.row[4]]);
            c.g[in_] += 1.0, c.g[out_] -= 1.0;
            c.f[4] += c.v(2, 3) - gain_ * u;
            c.g[v_[0]] -= gain_, c.g[v_[1]] += gain_, c.g[v_[2]] += 1.0, c.g[v_[3]] -= 1.0;
        } else {
            c.current(3, 2, gain_ * u);
            c.slope(s_, gain_);
        }
    }

private:
    bool   volts_;
    double gain_ = 1.0;
    int    in_ = 0, out_ = 0, v_[4] = {};
    Quad   s_;
};

// ---- Loads that move, glow and sound -----------------------------------------------------------------------------
// Tungsten: the hotter, the more it resists, and the more it radiates. Its own unknown is its temperature.
class Lamp : public Device {
public:
    Lamp() { curved = true; }
    void set(const Part& p) override {
        const double u = p.get("volts"), w = p.get("watts");
        cold_   = u * u / w / std::pow(kHot / kRoom, 1.2);
        sigma_  = w / (std::pow(kHot, 4) - std::pow(kRoom, 4));
        heatOf_ = p.get("warm") * 4.0 * w / kHot * 1.6;
    }
    int     unknowns() const override { return 1; }
    Unknown unknown(int) const override { return {1.0, true}; }
    void plan(Plan& p) override { s_ = p.pair(0, 1), at_ = p.slot(0, 2), bt_ = p.slot(1, 2), ta_ = p.slot(2, 0), tb_ = p.slot(2, 1), tt_ = p.slot(2, 2); }
    void load(Load& c) override {
        const double T = std::clamp(c.x[c.row[2]], 100.0, 8000.0), v = c.v(0, 1);
        const double r = cold_ * std::pow(T / kRoom, 1.2), g = burnt ? 1e-10 : 1.0 / r, dg = burnt ? 0.0 : -g * 1.2 / T;
        c.ohmic(s_, 0, 1, g);
        c.g[at_] += v * dg, c.g[bt_] -= v * dg;
        c.f[2] += sigma_ * (std::pow(T, 4) - std::pow(ambient + kKelvin, 4)) - v * v * g;
        c.g[ta_] -= 2.0 * v * g, c.g[tb_] += 2.0 * v * g, c.g[tt_] += 4.0 * sigma_ * T * T * T - v * v * dg;
        c.q[2] += heatOf_ * T, c.c[tt_] += heatOf_;
    }
    void rest(double* x) const override { x[2] = ambient + kKelvin; }
    bool accept(const View& v, const double* amps) override {
        kelvin_ = v.v(2), heat_ = v.v(0, 1) * amps[0];
        if (!burnt && kelvin_ > 3500.0) {
            burn("Its filament melted: " + showValue(std::fabs(v.v(0, 1)), "V") + " across it.");
            return true;
        }
        return false;
    }
    double heat() const override { return heat_; }
    double celsius() const override { return kelvin_ - kKelvin; }
    double seen(Seen s) const override {  // green light, after Planck
        return s == kGlow && !burnt ? std::exp(-26160.0 * (1.0 / std::max(300.0, kelvin_) - 1.0 / kHot)) : 0.0;
    }

private:
    static constexpr double kHot = 2700.0, kRoom = 298.15;
    double cold_ = 1.0, sigma_ = 1.0, heatOf_ = 1.0, kelvin_ = 298.15, heat_ = 0.0;
    Quad   s_;
    int    at_ = 0, bt_ = 0, ta_ = 0, tb_ = 0, tt_ = 0;
};

// Its own unknowns are its current and its speed.
class Motor : public Device {
public:
    Motor() { curved = true; }
    void set(const Part& p) override {
        const double u = p.get("volts"), stall = p.get("stall"), idle = std::min(p.get("idle"), 0.5 * stall), w = p.get("rpm") * 2.0 * kPi / 60.0;
        ohms_ = u / stall, ke_ = (u - idle * ohms_) / w;
        drag_ = ke_ * idle + p.get("load") * 1e-3;
        rotor_ = p.get("inertia") * 1e-7;
        coil_.ohms = ohms_, coil_.henries = p.get("henries"), coil_.iron = 0.01 / ohms_, coil_.farads = 1e-10;
        fast_ = 0.002 * w;
        const double size = u * stall / 9.0;  // (9 W held still: a toy motor)
        const double k = 18.0 * std::pow(size, -0.6);
        body_.set(0.4 * k, 0.6 * k, 30.0 / k, 250.0 / k);
    }
    int     unknowns() const override { return 2; }
    Unknown unknown(int k) const override { return k == 0 ? Unknown{1e-6, true} : Unknown{1e-3, true}; }
    void plan(Plan& p) override {
        coil_.plan(p, 0, 1, 2);
        iw_ = p.slot(2, 3), wi_ = p.slot(3, 2), ww_ = p.slot(3, 3);
    }
    void load(Load& c) override {
        const double i = c.x[c.row[2]], w = c.x[c.row[3]];
        coil_.load(c, 0, 1, 2, burnt ? 1e10 : ohms_, ke_ * w);
        coil_.turns(c, iw_, ke_);
        double slope;
        c.f[3] += drag_ * level(w / fast_, slope) - ke_ * i;
        c.g[wi_] -= ke_, c.g[ww_] += drag_ * slope / fast_;
        c.q[3] += rotor_ * w, c.c[ww_] += rotor_;
    }
    bool accept(const View& v, const double*) override {
        const double dt = v.t1 - v.t0, i = v.v(2);
        speed_ = v.v(3), angle_ = std::fmod(angle_ + speed_ * dt, 2.0 * kPi);
        heat_  = coil_.heat(v.v(0, 1), ke_ * speed_, i) + drag_ * std::fabs(speed_);
        if (burnt) return false;
        body_.warm(ohms_ * i * i, dt);
        if (celsius() > 200.0) {
            burn("Its winding burnt out at 200 \xC2\xB0" "C: it was held still or loaded too much for too long.");
            return true;
        }
        return false;
    }
    double heat() const override { return heat_; }
    double stored(const double* x) const override { return coil_.stored(x[0] - x[1], ke_ * x[3], x[2]) + 0.5 * rotor_ * x[3] * x[3]; }
    double celsius() const override { return ambient + body_.above(); }
    double seen(Seen s) const override { return s == kAngle ? angle_ : s == kSpeedRpm ? speed_ * 60.0 / (2.0 * kPi) : 0.0; }
    void   inherit(const Device& d) override { body_ = static_cast<const Motor&>(d).body_, angle_ = static_cast<const Motor&>(d).angle_; }

private:
    double ohms_ = 1.0, ke_ = 0.01, drag_ = 0.0, rotor_ = 1e-7, fast_ = 1.0, speed_ = 0.0, angle_ = 0.0, heat_ = 0.0;
    int    iw_ = 0, wi_ = 0, ww_ = 0;
    Winding coil_;
    Body    body_;
};

// Its own unknowns are its current, and the speed and place of its cone.
class Speaker : public Device {
public:
    void set(const Part& p) override {
        ohms_ = p.get("ohms"), bl_ = p.get("bl"), mass_ = p.get("grams") * 1e-3, rated_ = p.get("watts");
        coil_.ohms = ohms_, coil_.henries = p.get("henries"), coil_.iron = 0.05 / ohms_, coil_.farads = 1e-10;
        const double w = 2.0 * kPi * p.get("hertz");
        spring_ = mass_ * w * w, damp_ = mass_ * w / p.get("q");
        body_.set(100.0 / rated_, 50.0 / rated_, 0.2 * rated_, 10.0 * rated_);
    }
    int     unknowns() const override { return 3; }
    Unknown unknown(int k) const override { return k == 0 ? Unknown{1e-7, true} : k == 1 ? Unknown{1e-6, true} : Unknown{1e-8, true}; }
    void plan(Plan& p) override {
        coil_.plan(p, 0, 1, 2);
        iu_ = p.slot(2, 3);
        ui_ = p.slot(3, 2), uu_ = p.slot(3, 3), ux_ = p.slot(3, 4), xu_ = p.slot(4, 3), xx_ = p.slot(4, 4);
    }
    void load(Load& c) override {
        const double i = c.x[c.row[2]], u = c.x[c.row[3]], x = c.x[c.row[4]];
        coil_.load(c, 0, 1, 2, burnt ? 1e10 : ohms_, bl_ * u);
        coil_.turns(c, iu_, bl_);
        c.f[3] += damp_ * u + spring_ * x - bl_ * i;
        c.g[ui_] -= bl_, c.g[uu_] += damp_, c.g[ux_] += spring_;
        c.q[3] += mass_ * u, c.c[uu_] += mass_;
        c.f[4] -= u, c.g[xu_] -= 1.0;
        c.q[4] += x, c.c[xx_] += 1.0;
        c.f[4] += 1e-12 * x, c.g[xx_] += 1e-12;
    }
    bool accept(const View& v, const double*) override {
        const double i = v.v(2), dt = v.t1 - v.t0;
        place_ = v.v(4), heat_ = coil_.heat(v.v(0, 1), bl_ * v.v(3), i) + damp_ * v.v(3) * v.v(3);
        sound_ += (std::fabs(i) / std::sqrt(rated_ / ohms_) - sound_) * (1.0 - std::exp(-dt / 0.05));
        if (burnt) return false;
        body_.warm(ohms_ * i * i, dt);
        if (celsius() > 250.0) {
            burn("Its coil burnt out: " + watts(heat_) + " in a speaker for " + watts(rated_) + ".");
            return true;
        }
        return false;
    }
    double heat() const override { return heat_; }
    double stored(const double* x) const override { return coil_.stored(x[0] - x[1], bl_ * x[3], x[2]) + 0.5 * (mass_ * x[3] * x[3] + spring_ * x[4] * x[4]); }
    double celsius() const override { return ambient + body_.above(); }
    double seen(Seen s) const override { return s == kAngle ? place_ : s == kSound ? std::min(1.0, sound_) : 0.0; }

private:
    double ohms_ = 8.0, bl_ = 4.0, mass_ = 5e-3, spring_ = 1.0, damp_ = 1.0, rated_ = 5.0, heat_ = 0.0, place_ = 0.0, sound_ = 0.0;
    int    iu_ = 0, ui_ = 0, uu_ = 0, ux_ = 0, xu_ = 0, xx_ = 0;
    Winding coil_;
    Body    body_;
};

class Buzzer : public Device {
public:
    explicit Buzzer(const Part& p) : passive_(p.get("kind") > 0.5) { curved = !passive_; }
    void set(const Part& p) override { volts_ = p.get("volts"), amps_ = p.get("amps"), farads_ = p.get("farads"), tone_ = p.get("hertz"); }
    bool fits(const Part& p) const override { return passive_ == (p.get("kind") > 0.5); }
    void plan(Plan& p) override { s_ = p.pair(0, 1); }
    void load(Load& c) override {
        const double v = c.v(0, 1);
        if (passive_) {
            c.charge(0, 1, farads_ * v);
            c.capacity(s_, farads_);
            c.ohmic(s_, 0, 1, 1e-6);
            return;
        }
        // Its own oscillator starts at a third of its voltage; from there on it draws about the same current.
        double       slope, e;
        const double w = 0.05 * volts_, i = level(v / (0.6 * volts_), slope) * amps_, on = bend((v - 0.33 * volts_) / w, e);
        c.current(0, 1, 0.3 * i + 0.7 * amps_ / (0.67 * volts_) * w * on);
        c.slope(s_, 0.3 * amps_ * slope / (0.6 * volts_) + 0.7 * amps_ / (0.67 * volts_) * e);
    }
    bool accept(const View& v, const double* amps) override {
        const double u = v.v(0, 1), dt = v.t1 - v.t0;
        heat_ = passive_ ? 0.0 : u * amps[0];
        const double loud = passive_ ? std::min(1.0, std::fabs(amps[0]) / (2.0 * kPi * tone_ * farads_ * 3.0)) : u > 0.4 * volts_ ? std::min(1.0, u / volts_) : 0.0;
        sound_ += (loud - sound_) * (1.0 - std::exp(-dt / 0.02));
        return false;
    }
    double heat() const override { return heat_; }
    double stored(const double* x) const override { return passive_ ? 0.5 * farads_ * (x[0] - x[1]) * (x[0] - x[1]) : 0.0; }
    double seen(Seen s) const override { return s == kSound ? sound_ : 0.0; }

private:
    bool   passive_;
    double volts_ = 5.0, amps_ = 0.03, farads_ = 2e-8, tone_ = 2300.0, heat_ = 0.0, sound_ = 0.0;
    Quad   s_;
};

// A relay's own unknown is the current of its coil.
class Relay : public Device {
public:
    void set(const Part& p) override {
        coil_.ohms = p.get("ohms"), coil_.henries = p.get("henries"), coil_.iron = 1.0 / (80.0 * coil_.ohms), coil_.farads = 4e-11;
        contact_ = p.get("contact"), delay_ = p.get("delay");
        const double rated = p.get("volts") / coil_.ohms;
        pull_ = rated * p.get("in") / 100.0, drop_ = std::min(0.95 * pull_, rated * p.get("out") / 100.0);
        body_.set(20.0, 40.0, 2.0, 15.0);
    }
    int     unknowns() const override { return 1; }
    int     side(int pin) const override { return pin < 2 ? 0 : 1; }
    Unknown unknown(int) const override { return {1e-8, true}; }
    void plan(Plan& p) override {
        coil_.plan(p, 0, 1, 5);
        no_ = p.pair(2, 3), nc_ = p.pair(2, 4);
    }
    void load(Load& c) override {
        coil_.load(c, 0, 1, 5, coil_.ohms);
        c.ohmic(no_, 2, 3, at_ == 1 ? 1.0 / contact_ : 1e-12);
        c.ohmic(nc_, 2, 4, at_ == 0 ? 1.0 / contact_ : 1e-12);
    }
    double nextBreak(double) const override { return moving_ ? arrives_ : kNever; }
    bool   accept(const View& v, const double* amps) override {
        const double i = std::fabs(coil_.field(v.v(0, 1), 0.0, v.v(5)));  // (the field pulls, not the current)
        heat_ = coil_.heat(v.v(0, 1), 0.0, v.v(5)) + (at_ == 1 ? contact_ * amps[3] * amps[3] : contact_ * amps[4] * amps[4]);
        body_.warm(heat_, v.t1 - v.t0);
        const bool want = pulled_ ? i > drop_ : i > pull_;
        if (want != pulled_) {
            pulled_ = want, moving_ = true, arrives_ = v.t1 + delay_;
            const bool leaves = at_ >= 0;
            at_ = -1;  // on its way: neither contact is closed
            return leaves;
        }
        if (moving_ && v.t1 >= arrives_) {
            moving_ = false, at_ = pulled_ ? 1 : 0;
            return true;
        }
        return false;
    }
    bool settle(const View& v) override {
        const double i = std::fabs(v.v(5));
        const bool   want = pulled_ ? i > drop_ : i > pull_;
        const int    was  = at_;
        pulled_ = want, at_ = want ? 1 : 0, moving_ = false;
        return at_ != was;
    }
    double heat() const override { return heat_; }
    double stored(const double* x) const override { return coil_.stored(x[0] - x[1], 0.0, x[5]); }
    double celsius() const override { return ambient + body_.above(); }
    double seen(Seen s) const override { return s == kClosed ? (at_ < 0 ? 0.5 : at_) : 0.0; }
    void   inherit(const Device& d) override {
        const Relay& o = static_cast<const Relay&>(d);
        at_ = o.at_, pulled_ = o.pulled_, moving_ = o.moving_, arrives_ = o.arrives_, body_ = o.body_;
    }

private:
    double contact_ = 0.05, delay_ = 5e-3, pull_ = 0.05, drop_ = 0.01, arrives_ = 0.0, heat_ = 0.0;
    int    at_ = 0;  // 0 rests at NC, 1 closes NO, -1 on its way
    bool   pulled_ = false, moving_ = false;
    Quad    no_, nc_;
    Winding coil_;
    Body    body_;
};

// ---- Lines ------------------------------------------------------------------------------------------------------------
// The telegraph equations of a line without losses are solved by two waves, one each way. After Branin: what arrives at
// one end now is what left the other a transit time ago, V + Z I. The wire's resistance stands half at each end.
// Its own unknowns are the currents into its two ends.
class Line : public Device {
public:
    void set(const Part& p) override {
        z_ = p.get("ohms"), metres_ = p.get("metres"), loss_ = p.get("loss");
        speed_ = kLight * p.get("speed") / 100.0;
        const double time = metres_ / speed_, r = 0.5 * loss_ * metres_;
        if (time != time_) past_.clear();
        time_ = time, r_ = r;
    }
    int     unknowns() const override { return 2; }
    int     side(int pin) const override { return pin / 2; }
    Unknown unknown(int) const override { return {1e-9, false}; }
    void plan(Plan& p) override {
        for (int k = 0; k < 2; ++k) {
            const int a = 2 * k, i = 4 + k;
            in_[k] = p.slot(a, i), out_[k] = p.slot(a + 1, i);
            for (int j = 0; j < 4; ++j) v_[k][j] = p.slot(i, j);
            for (int j = 0; j < 2; ++j) i_[k][j] = p.slot(i, 4 + j);
        }
    }
    void load(Load& c) override {
        for (int k = 0; k < 2; ++k) {
            const int    a = 2 * k, o = 2 - a, other = 1 - k;
            const double i = c.x[c.row[4 + k]];
            c.current(a, a + 1, i);
            c.g[in_[k]] += 1.0, c.g[out_[k]] -= 1.0;
            double arrives;
            c.f[4 + k] += c.v(a, a + 1) - (z_ + r_) * i;
            c.g[v_[k][a]] += 1.0, c.g[v_[k][a + 1]] -= 1.0, c.g[i_[k][k]] -= z_ + r_;
            if (c.still) {  // at rest the wave from the other end has long arrived
                arrives = c.v(o, o + 1) + (z_ - r_) * c.x[c.row[4 + other]];
                c.g[v_[k][o]] -= 1.0, c.g[v_[k][o + 1]] += 1.0, c.g[i_[k][other]] -= z_ - r_;
            } else {
                arrives = left(other, c.t - time_);
            }
            c.f[4 + k] -= arrives;
        }
    }
    double longestStep() const override { return time_; }
    double nextBreak(double t) const override {
        for (double b : breaks_)
            if (b > t) return b;
        return kNever;
    }
    bool accept(const View& v, const double*) override {
        if (past_.empty()) past_.push_back({v.t0, {0.0, 0.0}});
        Moment m;
        m.t = v.t1;
        for (int k = 0; k < 2; ++k) m.wave[k] = v.v(2 * k, 2 * k + 1) + (z_ - r_) * v.v(4 + k);
        heat_ = r_ * (v.v(4) * v.v(4) + v.v(5) * v.v(5));
        // A jump at one end arrives at the other as a jump.
        const Moment& last = past_.back();
        double        jump = 0.0;
        for (int k = 0; k < 2; ++k) jump = std::max(jump, std::fabs(m.wave[k] - last.wave[k])), most_ = std::max(most_, std::fabs(m.wave[k]));
        if (v.t1 - v.t0 <= 1.01 * finest && jump > 1e-3 * most_) breaks_.push_back(v.t0 + time_);
        past_.push_back(m);
        while (past_.size() > 2 && past_[1].t < v.t1 - time_) past_.pop_front();
        bool now = false;
        while (!breaks_.empty() && breaks_.front() <= v.t1) breaks_.pop_front(), now = true;
        return now;
    }
    void ac(AcLoad& c) override {
        const std::complex<double> late = std::exp(std::complex<double>(0.0, -c.w * time_));
        for (int k = 0; k < 2; ++k) {
            // load() has put in the wave as if it needed no time.
            const int o = 2 - 2 * k, other = 1 - k;
            c.add(v_[k][o], 1.0 - late), c.add(v_[k][o + 1], late - 1.0), c.add(i_[k][other], (z_ - r_) * (1.0 - late));
        }
    }
    double heat() const override { return heat_; }
    // The energy under way: each wave carries V²/Z.
    double stored(const double*) const override {
        double sum = 0.0;
        for (size_t i = 1; i < past_.size(); ++i)
            for (int k = 0; k < 2; ++k) sum += (past_[i].t - past_[i - 1].t) * 0.125 / z_ * (past_[i].wave[k] * past_[i].wave[k] + past_[i - 1].wave[k] * past_[i - 1].wave[k]);
        return sum;
    }
    // The voltage along the line, 0 to 1 from its first end: the sum of the two waves (for the picture of it).
    double along(double x, double now) const { return 0.5 * (left(0, now - x * time_) + left(1, now - (1.0 - x) * time_)); }
    void   inherit(const Device& d) override {
        const Line& o = static_cast<const Line&>(d);
        if (o.time_ == time_) past_ = o.past_, breaks_ = o.breaks_, most_ = o.most_;
    }

private:
    struct Moment {
        double t;
        double wave[2];
    };
    double left(int k, double t) const {  // the wave that left end k at time t
        if (past_.empty() || t <= past_.front().t) return past_.empty() || t < past_.front().t ? 0.0 : past_.front().wave[k];
        size_t lo = 0, hi = past_.size() - 1;
        if (t >= past_[hi].t) return past_[hi].wave[k];
        while (hi - lo > 1) {
            const size_t mid = (lo + hi) / 2;
            (past_[mid].t <= t ? lo : hi) = mid;
        }
        const double s = (t - past_[lo].t) / (past_[hi].t - past_[lo].t);
        return past_[lo].wave[k] + s * (past_[hi].wave[k] - past_[lo].wave[k]);
    }
    double             z_ = 50.0, metres_ = 1.0, speed_ = 2e8, time_ = 0.0, loss_ = 0.0, r_ = 0.0, heat_ = 0.0, most_ = 1e-9;
    std::deque<Moment> past_;
    std::deque<double> breaks_;
    int                in_[2] = {}, out_[2] = {}, v_[2][4] = {}, i_[2][2] = {};
};

template <class D, class... A>
std::unique_ptr<Device> make(const Part& p, A&&... a) {
    std::unique_ptr<Device> d = std::make_unique<D>(std::forward<A>(a)...);
    d->set(p);
    return d;
}

}  // namespace

std::unique_ptr<Device> makePassive(const Part& p) {
    switch (p.is) {
        case Is::Resistor: return make<Resistor>(p);
        case Is::Thermistor: case Is::Photoresistor: return make<Sensor>(p);
        case Is::Pot: return make<Potentiometer>(p);
        case Is::Voltmeter: case Is::Ammeter: case Is::Switch: case Is::Button: return make<Contact>(p);
        case Is::Changeover: return make<Changeover>(p);
        case Is::Fuse: return make<Fuse>(p);
        case Is::Capacitor: case Is::Electrolytic: case Is::Plates: return make<Capacitor>(p, p);
        case Is::Inductor: case Is::Coil: case Is::Wire: return make<Inductor>(p, p);
        case Is::Transformer: case Is::CoilPair: return make<Transformer>(p, p);
        case Is::Crystal: return make<Crystal>(p);
        case Is::Battery: return make<Battery>(p);
        case Is::Supply: return make<Supply>(p);
        case Is::Sine: return make<Sine>(p);
        case Is::Generator: return make<Generator>(p);
        case Is::CurrentSource: return make<CurrentSource>(p);
        case Is::Solar: return make<Solar>(p);
        case Is::VoltageGain: case Is::CurrentGain: return make<Gain>(p, p);
        case Is::Lamp: return make<Lamp>(p);
        case Is::Motor: return make<Motor>(p);
        case Is::Speaker: return make<Speaker>(p);
        case Is::Buzzer: return make<Buzzer>(p, p);
        case Is::Relay: return make<Relay>(p);
        case Is::Line: return make<Line>(p);
        default: return nullptr;
    }
}

std::unique_ptr<Device> makeDevice(const Part& p) {
    std::unique_ptr<Device> d = makePassive(p);
    if (!d) d = makeSemiconductor(p);
    if (!d) d = makeChip(p);
    if (!d && isBoard(p.is)) d = makeBoard(p);
    if (!d) d = makeModule(p);
    if (d) d->part = p.id;
    return d;
}

}  // namespace ckt
