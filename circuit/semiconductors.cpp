// =============================================================================
//  circuit/semiconductors.cpp  -  diodes and transistors
// =============================================================================
//  Diode       Shockley's law with series resistance, breakdown, the charge of its
//              depletion layer and the charge under way through it.
//  RGB LED     Three of them that share a leg and a housing, each behind a contact that
//              gives way with the current (light.hpp).
//  Transistor  The model of Gummel and Poon: Ebers and Moll's two diodes, with the
//              gain that falls off at small and at large currents and the Early
//              effect; resistances and junction capacitances.
//  MOSFET      One formula from the leakage below the threshold to the square law
//              (after Enz, Krummenacher and Vittoz), with its gate's capacitances
//              and the body diode.
//  All of them warm up, and their curves move with the temperature.
// =============================================================================
#include "bus.hpp"
#include "devices.hpp"
#include "light.hpp"

#include <algorithm>
#include <cmath>

namespace ckt {

namespace {

// How a saturation current grows with temperature: with the gap of the semiconductor (eV).
double warmer(double celsius, double gap, double n, double power) {
    const double t = (celsius + kKelvin) / (25.0 + kKelvin);
    return std::pow(t, power / n) * std::exp(std::min(80.0, (t - 1.0) * gap / (n * thermalVolts(celsius))));
}

// A pn junction: its current and its charge.
struct Junction {
    double is = 1e-14, nvt = 0.0259, critical = 0.6;  // A, V, V
    double cj = 0.0, vj = 0.75, transit = 0.0;
    bool   diffused = false;                          // (see gradual)
    double was = 0.0;                                 // V: where the last round was
    double most = 60.0;                               // beyond e to this its curve is straight

    void shape(double current, double slope) {
        is = current, nvt = slope;
        critical = nvt * std::log(nvt / (std::sqrt(2.0) * is));
        most     = std::max(60.0, std::log(1e3 / is));  // (1000 A: a blue crystal at 20 mA is at e^55, and in the cold at e^75)
    }
    // With other values it goes on with the current, and so with the charge, that it had. The same voltage may be far too much for it: a
    // blue LED's 3.2 V, across a red one's crystal, are more amperes than there are in the world.
    double flowing() const {
        double slope;
        return is * (steep(was / nvt, slope, most) - 1.0);
    }
    void follow(double amps) {
        if (amps > 0.0) was = std::min(was, nvt * std::log1p(amps / is));
    }
    void   after(const Junction& o) { was = o.was, follow(o.flowing()); }
    double least() const { return std::max(0.0, was); }       // V: where it goes on
    bool   past(double v) const { return v > least() + nvt; }  // v is beyond that
    // Current and its slope at the voltage v, or at one nearer to the last if that is too far to go in one round.
    double at(double v, double& g, bool& limited) {
        was = stepUp(v, was, nvt, critical, limited, most);
        double       slope;
        const double e = steep(was / nvt, slope, most);
        g              = is * slope / nvt;
        return is * (e - 1.0) + g * (v - was);
    }
    double charge(double v, double i, double g, double& c) const {
        double       cd;
        const double q = diffused ? gradual(v, cj, vj, cd) : depletion(v, cj, vj, cd);
        c              = cd + transit * g;
        return q + transit * i;
    }
};
// What a junction lets through once it breaks down, seen from the other side: 'amps' at 'volts', and ten times as much every 60 mV.
struct Breakdown {
    double volts = 100.0, amps = 1e-4, was = -1e3;
    // Adds it between a and b, where the junction has 'v' in the direction that 'sign' gives it.
    void load(Load& c, const Quad& s, int a, int b, double sign, double v, double nvt) {
        if (!(v < -0.5 * volts || was > -0.5 * volts)) return;
        was = stepUp(-v - volts, was, nvt, nvt * std::log(nvt / (1.414 * amps)), c.limited);
        double       slope;
        const double e = steep(was / nvt, slope), g = amps * slope / nvt;
        c.current(a, b, -sign * (amps * e + g * (-v - volts - was)));
        c.slope(s, g);
    }
};

// ---- Diodes ------------------------------------------------------------------------------------------------------
class Diode : public Device {
    static constexpr int kInfrared = 6;  // as a colour

public:
    explicit Diode(const Part& p) : is_(p.is) { curved = true; }
    void set(const Part& p) override {
        const double vt = thermalVolts(25.0), flowed = j_.flowing();
        double       cool = p.get("rise");
        switch (is_) {
            case Is::Zener: {
                // In reverse: the curve goes through its voltage at the test current with its dynamic resistance there.
                // (That can take no more than a part of its voltage.)
                const double at = p.get("at"), r = std::min(p.get("ohms"), 0.5 * p.get("volts") / at);
                nz_ = std::min(1.0, 0.5 * r * at / vt);
                rs_ = std::max(0.05, r - nz_ * vt / at);
                back_.volts = p.get("volts") - at * rs_, back_.amps = at;
                isAt25_ = 1e-14, n_ = 1.0, gap_ = 1.11;
                j_.cj = p.get("cj"), j_.transit = 0.0;
                rated_ = p.get("heat");
                break;
            }
            case Is::Led: {
                // V/K: so much less for each degree more (Kingbright: WP7113SURDK, ND, YD, SGD, QBC/D, QWC/D and F3C).
                static const double kFalls[] = {1.9e-3, 1.9e-3, 2e-3, 2e-3, 3e-3, 3e-3, 1.2e-3};
                colour_ = std::clamp(static_cast<int>(p.get("colour")), 0, 6);
                amps_   = p.get("amps"), rs_ = ledOhms(p.get("volts"), amps_, p.get("rs"));
                n_      = 2.0;
                const double v = p.get("volts") - amps_ * rs_;  // of the junction alone
                isAt25_ = amps_ / (std::exp(v / (n_ * vt)) - 1.0);
                gap_    = v - 3.0 * vt + (25.0 + kKelvin) * kFalls[colour_];
                back_.volts = 5.0 * 1.3, back_.amps = 1e-5;
                j_.cj = 3e-11, j_.transit = 1e-8;
                rated_ = 3.0 * amps_ * p.get("volts");
                break;
            }
            default:
                isAt25_ = p.get("is"), n_ = p.get("n"), rs_ = p.get("rs"), gap_ = isAt25_ > 1e-7 ? 0.69 : 1.11;
                back_.volts = 1.1 * p.get("volts"), back_.amps = 1e-4;
                j_.cj = p.get("cj"), j_.transit = p.get("transit");
                amps_  = p.get("amps");
                rated_ = amps_ * 1.1;
        }
        const double inner = std::min(0.4 * cool, 60.0 / std::max(0.2, rated_));
        body_.set(inner, cool - inner, 0.02 / inner, 40.0 / cool);
        warm(), j_.follow(flowed);
    }
    bool fits(const Part& p) const override { return is_ != Is::Led || (p.get("colour") > 5.5) == (colour_ == kInfrared); }  // (only then it is among those that receivers see)
    void join(Hub& hub) override {
        if (is_ == Is::Led && colour_ == kInfrared) hub.lamps.push_back(this);
    }
    // (TSAL6200 and its like: 60 mW/sr at 100 mA)
    double beams(const double* x, const int* row) const override { return burnt ? 0.0 : 0.6 * std::max(0.0, (x[row[0]] - x[row[2]]) / std::max(1e-4, rs_)); }
    void suit(double* x) const override {
        if (!burnt && j_.past(x[2] - x[1])) x[2] = x[1] + j_.least();
    }
    int     unknowns() const override { return 1; }  // the voltage inside, behind the series resistance
    Unknown unknown(int) const override { return {1e-6, true}; }
    void plan(Plan& p) override { lead_ = p.pair(0, 2), inner_ = p.pair(2, 1); }
    void load(Load& c) override {
        if (burnt) {
            c.ohmic(lead_, 0, 2, 1.0), c.ohmic(inner_, 2, 1, 1e-10);
            return;
        }
        c.ohmic(lead_, 0, 2, 1.0 / std::max(1e-4, rs_));
        const double v = c.v(2, 1);
        double       g, cap;
        const double i = j_.at(v, g, c.limited), q = j_.charge(v, i, g, cap);
        c.current(2, 1, i);
        c.slope(inner_, g + 1e-12);
        c.current(2, 1, 1e-12 * v);
        c.charge(2, 1, q);
        c.capacity(inner_, cap);
        back_.load(c, inner_, 2, 1, 1.0, v, nz_ * vt_);
    }
    bool accept(const View& v, const double* amps) override {
        flows_ = amps[0];
        heat_  = v.v(0, 1) * flows_;
        // What goes into its charge comes out again: the heat of a slow average is right.
        body_.warm(std::max(0.0, heat_), v.t1 - v.t0);
        if (burnt) return false;
        const double most = is_ == Is::Led ? 170.0 : 260.0;
        if (celsius() > most) {
            burn(is_ == Is::Led ? "It burnt out at " + showValue(std::fabs(flows_), "A", 2) + ": it is made for " + showValue(amps_, "A", 2, true) + "."
                                : "It burnt out: " + showValue(heat_, "W", 2) + " made it hotter than " + showValue(most, kCelsius, 3) + ".");
            return true;
        }
        if (std::fabs(celsius() - at25_) > 0.005) warm();
        return false;
    }
    void   noise(const double*, std::vector<Noise>& n) const override {
        n.push_back({0, 2, 4.0 * kBoltzmann * (celsius() + kKelvin) / std::max(1e-4, rs_)});
        n.push_back({2, 1, 2.0 * kElectron * std::fabs(flows_)});  // shot noise
    }
    double heat() const override { return heat_; }
    double celsius() const override { return ambient + body_.above(); }
    double seen(Seen s) const override { return s == kGlow && is_ == Is::Led && !burnt ? std::max(0.0, flows_ / amps_) : 0.0; }
    void   inherit(const Device& d) override {
        const Diode& o = static_cast<const Diode&>(d);
        body_ = o.body_, back_.was = o.back_.was;
        warm(), j_.after(o.j_);
    }

private:
    void warm() {
        at25_ = celsius();
        vt_   = thermalVolts(at25_);
        j_.shape(isAt25_ * warmer(at25_, gap_, n_, 3.0), n_ * vt_);
    }
    Is       is_;
    Quad     lead_, inner_;
    Junction j_;
    Breakdown back_;
    double   isAt25_ = 1e-14, n_ = 1.0, rs_ = 0.5, gap_ = 1.11, nz_ = 1.0, amps_ = 0.3, rated_ = 0.5;
    double   vt_ = 0.0259, at25_ = 25.0, heat_ = 0.0, flows_ = 0.0;
    int      colour_ = 0;
    Body     body_;
};

// ---- Three LEDs in one housing ------------------------------------------------------------------------------------
// They share one leg, all their cathodes or all their anodes. Each warms up by itself and all of them warm the housing; one may burn
// out while the others shine on.
class RgbLed : public Device {
    enum { Com = 3, In = 4 };  // In: behind the contact of the red one; then the green and the blue one
public:
    RgbLed() { curved = true; }
    void set(const Part& p) override {
        static const char* const kVolts[3] = {"vr", "vg", "vb"};
        const double             vt        = thermalVolts(25.0);
        sign_ = p.get("common") > 0.5 ? -1.0 : 1.0, amps_ = p.get("amps"), ohms_ = p.get("board"), outer_ = p.get("rise");
        for (int k = 0; k < 3; ++k) {
            One&         o = one_[k];
            const double v = p.get(kVolts[k]) - contactVolts(kCrystals[k], 1.0), flowed = o.j.flowing();  // v: of the junction alone
            o.isAt25  = amps_ / (std::exp(v / (2.0 * vt)) - 1.0);
            o.gap     = v - 3.0 * vt + (25.0 + kKelvin) * kCrystals[k].falls;     // so that it falls with the temperature as it should
            o.j.cj    = kCrystals[k].farads, o.j.transit = 1e-8;
            o.back.volts = 5.0 * 1.3, o.back.amps = 1e-5;
            warm(k), o.j.follow(flowed);
        }
    }
    void suit(double* x) const override {
        for (int k = 0; k < 3; ++k)
            if (!one_[k].gone && one_[k].j.past(sign_ * (x[In + k] - x[Com]))) x[In + k] = x[Com] + sign_ * one_[k].j.least();
    }
    int     unknowns() const override { return 3; }
    Unknown unknown(int) const override { return {1e-6, true}; }
    void plan(Plan& p) override {
        for (int k = 0; k < 3; ++k) one_[k].contact = p.pair(k, In + k), one_[k].inner = p.pair(In + k, Com);
    }
    void load(Load& c) override {
        for (int k = 0; k < 3; ++k) {
            One&      o  = one_[k];
            const int in = In + k;
            if (o.gone) {
                c.ohmic(o.contact, k, in, 1.0), c.ohmic(o.inner, in, Com, 1e-10);
                continue;
            }
            c.current(k, in, through(k, c.v(k, in))), c.slope(o.contact, o.siemens);
            const double v = sign_ * c.v(in, Com);
            double       g, cap;
            const double i = o.j.at(v, g, c.limited), q = o.j.charge(v, i, g, cap);
            c.current(in, Com, sign_ * (i + 1e-12 * v)), c.slope(o.inner, g + 1e-12);
            c.charge(in, Com, sign_ * q), c.capacity(o.inner, cap);
            o.back.load(c, o.inner, in, Com, sign_, v, o.vt);
        }
    }
    bool accept(const View& v, const double* amps) override {
        const double dt = v.t1 - v.t0, soon = quickExp(-dt / 0.02);
        double       all = 0.0;
        heat_ = 0.0;
        for (int k = 0; k < 3; ++k) {
            One&         o    = one_[k];
            const double took = v.v(k, Com) * amps[k], own = std::max(0.0, took - ohms_ * amps[k] * amps[k]) * kCrystals[k].inner;
            o.flows = sign_ * amps[k], o.above = own + (o.above - own) * soon;
            heat_ += took, all += own / kCrystals[k].inner;
        }
        house_ = all * outer_ + (house_ - all * outer_) * quickExp(-dt / 30.0);
        bool news = false;
        for (int k = 0; k < 3; ++k) {
            One& o = one_[k];
            if (o.gone) continue;
            if (at(k) > 170.0) {
                o.gone = news = true;
                burn(std::string("Its ") + kCrystals[k].name + " crystal burnt out at " + showValue(std::fabs(o.flows), "A", 2) + ": it is made for " + showValue(amps_, "A", 2, true) + ".");
            } else if (std::fabs(at(k) - o.at25) > 0.005) {
                warm(k);
            }
        }
        return news;
    }
    void noise(const double*, std::vector<Noise>& n) const override {
        for (int k = 0; k < 3; ++k) {
            const One& o = one_[k];
            n.push_back({k, In + k, 4.0 * kBoltzmann * (at(k) + kKelvin) * (o.gone ? 1.0 : o.siemens)});
            n.push_back({In + k, Com, 2.0 * kElectron * std::fabs(o.flows)});
        }
    }
    double heat() const override { return heat_; }
    double celsius() const override { return std::max({at(0), at(1), at(2)}); }
    double seen(Seen s) const override {
        switch (s) {
            case kGlow: return std::max({light(0), light(1), light(2)});
            case kRed: case kGreen: case kBlue: return light(s - kRed);
            case kLost: return (one_[0].gone ? 1.0 : 0.0) + (one_[1].gone ? 2.0 : 0.0) + (one_[2].gone ? 4.0 : 0.0);
            default: return 0.0;
        }
    }
    bool coloured() const override { return true; }
    void inherit(const Device& d) override {
        const RgbLed& o = static_cast<const RgbLed&>(d);
        house_ = o.house_;
        for (int k = 0; k < 3; ++k) {
            one_[k].above = o.one_[k].above, one_[k].back.was = o.one_[k].back.was, one_[k].share = o.one_[k].share;
            warm(k), one_[k].j.after(o.one_[k].j);
        }
    }

private:
    struct One {
        Quad      contact, inner;
        Junction  j;
        Breakdown back;
        double    isAt25 = 1e-20, gap = 2.0, vt = 0.0259, at25 = 25.0, dims = 1.0;  // dims: what its temperature makes of its light
        double    share = 0.0, siemens = 1.0;  // of the contact: how many times the rated current the last round found, and its slope there
        double    flows = 0.0, above = 0.0;    // A; K above the housing
        bool      gone = false;
    };
    double at(int k) const { return ambient + house_ + one_[k].above; }
    double light(int k) const { return one_[k].gone ? 0.0 : std::max(0.0, one_[k].flows / amps_) * one_[k].dims; }
    void   warm(int k) {
        One&         o = one_[k];
        const double c = at(k);
        o.at25 = c, o.vt = thermalVolts(c);
        o.j.shape(o.isAt25 * warmer(c, o.gap, 2.0, 3.0), 2.0 * o.vt);
        o.dims = std::pow((c + kKelvin) / (25.0 + kKelvin), -kCrystals[k].fades);
    }
    // The current through a contact (and the resistor before it) at the voltage v. The equation is solved for the current: its curve
    // bends one way only, so that Newton's method, once it is below the answer, climbs up to it without ever passing it.
    double through(int k, double v) {
        const Crystal& c = kCrystals[k];
        One&           o = one_[k];
        const double   u = std::fabs(v), line = kWire + amps_ * ohms_, grow = c.deep / c.soft;
        double         x = o.share, slope = 1.0;
        for (int round = 0; round < 60; ++round) {
            // asinh(y), with the root that its slope needs anyway; where the logarithm would lose digits, its series.
            const double y = x * grow, z = y * y, root = std::sqrt(1.0 + z);
            const double bent = y < 0.03 ? y * (1.0 - z * (1.0 / 6.0 - z * (3.0 / 40.0 - z * (5.0 / 112.0)))) : std::log(y + root);
            slope             = c.deep / root + line;
            const double next = std::max(0.0, x - (c.soft * bent + line * x - u) / slope), moved = std::fabs(next - x);
            x = next;
            if (moved <= 1e-7 * x) break;  // (what is left is the square of that)
        }
        o.share = x, o.siemens = amps_ / slope;
        return v < 0.0 ? -amps_ * x : amps_ * x;
    }

    double sign_ = 1.0, amps_ = 0.02, ohms_ = 0.0, outer_ = 50.0;  // 1: the cathodes are joined, -1: the anodes; A, ohms on the board, K/W
    double house_ = 0.0, heat_ = 0.0;                              // K above the air, W
    One    one_[3];
};

// ---- Bipolar transistors ------------------------------------------------------------------------------------------
class Bipolar : public Device {
    enum { C, B, E, Bi, Ci, Ei };  // Bi, Ci, Ei: inside, behind the resistances
public:
    explicit Bipolar(const Part& p) : sign_(p.is == Is::Pnp ? -1.0 : 1.0) { curved = true; }
    void set(const Part& p) override {
        const double forth = be_.flowing(), back = bc_.flowing();
        beta25_ = p.get("beta"), is25_ = p.get("is"), leak25_ = p.get("leak"), ne_ = p.get("slope"), early_ = p.get("early"), knee_ = p.get("knee"), back_ = p.get("back");
        rb_ = std::max(0.01, p.get("rb")), rc_ = std::max(1e-3, p.get("rc")), re_ = std::max(1e-3, p.get("re"));
        be_.cj = p.get("cbe"), be_.transit = p.get("transit"), bc_.cj = p.get("cbc"), bc_.transit = p.get("recover");
        bc_.vj = 0.6, be_.diffused = bc_.diffused = true;
        volts_ = p.get("volts"), amps_ = p.get("amps"), zener_.volts = 1.25 * p.get("ebo"), zener_.amps = 1e-5;
        const double cool = p.get("rise"), inner = std::min(0.4 * cool, 125.0 / p.get("heat"));
        body_.set(inner, cool - inner, 0.02 / inner, 60.0 / cool);
        warm(), be_.follow(forth), bc_.follow(back);
    }
    void suit(double* x) const override {
        if (burnt) return;
        if (be_.past(sign_ * (x[Bi] - x[Ei]))) x[Bi] = x[Ei] + sign_ * be_.least();
        if (bc_.past(sign_ * (x[Bi] - x[Ci]))) x[Ci] = x[Bi] - sign_ * bc_.least();
    }
    int     unknowns() const override { return 3; }
    Unknown unknown(int) const override { return {1e-6, true}; }
    void plan(Plan& p) override {
        lb_ = p.pair(B, Bi), lc_ = p.pair(C, Ci), le_ = p.pair(E, Ei);
        be2_ = p.pair(Bi, Ei), bc2_ = p.pair(Bi, Ci), f_ = p.quad(Ci, Ei, Bi, Ei), r_ = p.quad(Ci, Ei, Bi, Ci), ce_ = p.pair(Ci, Ei);
    }
    void load(Load& c) override {
        if (burnt) {  // its three layers have melted into one
            c.ohmic(lb_, B, Bi, 1.0), c.ohmic(lc_, C, Ci, 1.0), c.ohmic(le_, E, Ei, 1.0), c.ohmic(ce_, Ci, Ei, 1.0), c.ohmic(be2_, Bi, Ei, 0.1);
            return;
        }
        c.ohmic(lb_, B, Bi, 1.0 / rb_), c.ohmic(lc_, C, Ci, 1.0 / rc_), c.ohmic(le_, E, Ei, 1.0 / re_);
        const double vbe = sign_ * c.v(Bi, Ei), vbc = sign_ * c.v(Bi, Ci);
        double       gbe, gbc, cbe, cbc;
        const double ibe = be_.at(vbe, gbe, c.limited), ibc = bc_.at(vbc, gbc, c.limited);
        // At the voltages that the two junctions have settled for (see Junction::at):
        const double ube = be_.was, ubc = bc_.was;
        const double i1 = ibe - gbe * (vbe - ube), i2 = ibc - gbc * (vbc - ubc);
        const double d = std::max(0.05, 1.0 - ubc / early_), q1 = 1.0 / d, dq1 = 1.0 - ubc / early_ > 0.05 ? q1 * q1 / early_ : 0.0;
        const double q2 = std::max(0.0, i1) / knee_, root = std::sqrt(1.0 + 4.0 * q2), qb = 0.5 * q1 * (1.0 + root);
        const double dqf = i1 > 0.0 ? q1 * gbe / (knee_ * root) : 0.0, dqr = 0.5 * dq1 * (1.0 + root);
        const double icc = (i1 - i2) / qb, gf = (gbe - icc * dqf) / qb, gr = (-gbc - icc * dqr) / qb;
        c.current(Ci, Ei, sign_ * (icc + gf * (vbe - ube) + gr * (vbc - ubc)));
        c.slope(f_, gf), c.slope(r_, gr);
        // The base's own share.
        double       slope, g = gbe / beta_;
        double       ib = i1 / beta_;
        if (leak_ > 0.0) {
            const double w = ne_ * vt_, e = steep(ube / w, slope);
            ib += leak_ * (e - 1.0), g += leak_ * slope / w;
        }
        c.current(Bi, Ei, sign_ * (ib + g * (vbe - ube) + 1e-12 * vbe));
        c.slope(be2_, g + 1e-12);
        c.current(Bi, Ci, sign_ * (i2 / back_ + gbc / back_ * (vbc - ubc) + 1e-12 * vbc));
        c.slope(bc2_, gbc / back_ + 1e-12);
        c.charge(Bi, Ei, sign_ * be_.charge(vbe, ibe, gbe, cbe));
        c.capacity(be2_, cbe);
        c.charge(Bi, Ci, sign_ * bc_.charge(vbc, ibc, gbc, cbc));
        c.capacity(bc2_, cbc);
        // Backwards the base breaks through a little above its rating, as a Zener diode does: 10 uA there.
        zener_.load(c, be2_, Bi, Ei, sign_, vbe, vt_);
        // Above its rating the collector breaks through.
        const double over = sign_ * c.v(Ci, Ei) - 1.25 * volts_;
        if (over > -20.0) {
            const double e = steep(std::min(over, 60.0), slope) * 1e-3;
            c.current(Ci, Ei, sign_ * e), c.slope(ce_, 1e-3 * slope);
        }
    }
    bool accept(const View& v, const double* amps) override {
        heat_ = v.v(C) * amps[C] + v.v(B) * amps[B] + v.v(E) * amps[E];
        ic_ = std::fabs(amps[C]), ib_ = std::fabs(amps[B]);
        if (burnt) return false;
        body_.warm(std::max(0.0, heat_), v.t1 - v.t0);
        if (celsius() > 230.0) {
            burn("It burnt out: " + showValue(heat_, "W", 2) + " made it hotter than 230 \xC2\xB0" "C inside.");
            return true;
        }
        if (std::fabs(celsius() - at25_) > 0.005) warm();
        return false;
    }
    void noise(const double*, std::vector<Noise>& n) const override {
        const double kt = 4.0 * kBoltzmann * (celsius() + kKelvin);
        n.push_back({B, Bi, kt / rb_});
        n.push_back({C, Ci, kt / rc_});
        n.push_back({Ci, Ei, 2.0 * kElectron * ic_});
        n.push_back({Bi, Ei, 2.0 * kElectron * ib_});
    }
    double heat() const override { return heat_; }
    double celsius() const override { return ambient + body_.above(); }
    void   inherit(const Device& d) override {
        const Bipolar& o = static_cast<const Bipolar&>(d);
        body_ = o.body_, zener_.was = o.zener_.was;
        warm(), be_.after(o.be_), bc_.after(o.bc_);
    }

private:
    void warm() {
        at25_ = celsius();
        vt_   = thermalVolts(at25_);
        const double t = (at25_ + kKelvin) / (25.0 + kKelvin), grow = warmer(at25_, 1.11, 1.0, 3.0);
        be_.shape(is25_ * grow, vt_), bc_.shape(is25_ * grow, vt_);
        beta_ = beta25_ * std::pow(t, 1.5);
        leak_ = leak25_ * std::pow(grow, 1.0 / ne_) / std::pow(t, 1.5);
    }
    double   sign_;
    Quad     lb_, lc_, le_, be2_, bc2_, f_, r_, ce_;
    Junction be_, bc_;
    Breakdown zener_;
    double   beta25_ = 100.0, is25_ = 1e-14, leak25_ = 0.0, ne_ = 1.5, early_ = 75.0, knee_ = 0.1, back_ = 1.0, rb_ = 10.0, rc_ = 1.0, re_ = 0.0;
    double   volts_ = 40.0, amps_ = 0.2, beta_ = 100.0, leak_ = 0.0, vt_ = 0.0259, at25_ = 25.0, heat_ = 0.0, ic_ = 0.0, ib_ = 0.0;
    Body     body_;
};

// ---- MOSFETs --------------------------------------------------------------------------------------------------------
class Mosfet : public Device {
    enum { D, G, S, Gi, Di };
public:
    explicit Mosfet(const Part& p) : sign_(p.is == Is::Pmos ? -1.0 : 1.0) { curved = true; }
    void set(const Part& p) override {
        threshold25_ = p.get("threshold"), gain25_ = p.get("gain"), ohms25_ = std::max(1e-5, p.get("ohms")), lambda_ = p.get("lambda");
        cgs_ = p.get("cgs"), cgd_ = p.get("cgd"), rg_ = std::max(0.01, p.get("rg")), volts_ = p.get("volts"), most_ = p.get("gate");
        const double flowed = diode_.flowing();
        body25_ = p.get("is");
        diode_.cj = p.get("cds"), diode_.transit = 3e-8;
        const double cool = p.get("rise"), inner = std::min(0.4 * cool, 125.0 / p.get("heat"));
        heat2_.set(inner, cool - inner, 0.02 / inner, 60.0 / cool);
        warm(), diode_.follow(flowed);
    }
    void suit(double* x) const override {
        if (!burnt && diode_.past(sign_ * (x[S] - x[Di]))) x[Di] = x[S] - sign_ * diode_.least();
    }
    int     unknowns() const override { return 2; }
    Unknown unknown(int) const override { return {1e-6, true}; }
    void plan(Plan& p) override {
        lg_ = p.pair(G, Gi), ld_ = p.pair(D, Di);
        g_ = p.quad(Di, S, Gi, S), d_ = p.pair(Di, S), gs_ = p.pair(Gi, S), gd_ = p.pair(Gi, Di);
    }
    void load(Load& c) override {
        if (burnt) {  // the gate's insulation is gone, and drain and source are welded together
            c.ohmic(lg_, G, Gi, 0.1), c.ohmic(ld_, D, Di, 1.0), c.ohmic(d_, Di, S, 10.0), c.ohmic(gs_, Gi, S, 0.1);
            return;
        }
        c.ohmic(lg_, G, Gi, 1.0 / rg_), c.ohmic(ld_, D, Di, 1.0 / ohms_);
        const double vgs = sign_ * c.v(Gi, S), vds = sign_ * c.v(Di, S);
        // The channel: 2 k UT² (F(ends at the source) - F(ends at the drain)), F(x) = ln²(1 + e^(x/2)).
        double       s1, s2;
        const double u = 1.0 / (2.0 * vt_), a = bend((vgs - threshold_) * u, s1), b = bend((vgs - threshold_ - vds) * u, s2);
        const double k = 2.0 * gain_ * vt_ * vt_, along = 1.0 + lambda_ * std::fabs(vds), dl = vds < 0.0 ? -lambda_ : lambda_;
        const double plain = k * (a * a - b * b), i = plain * along;
        const double gm = k * 2.0 * u * (a * s1 - b * s2) * along, gd = k * 2.0 * u * b * s2 * along + plain * dl;
        c.current(Di, S, sign_ * i);
        c.slope(g_, gm), c.slope(d_, gd + 1e-12);
        c.current(Di, S, 1e-12 * c.v(Di, S));
        // The body diode, from the source to the drain, and its breakdown.
        double       g, cap;
        const double id = diode_.at(-vds, g, c.limited);
        c.current(S, Di, sign_ * id), c.slope(d_, g);
        c.charge(S, Di, sign_ * diode_.charge(-vds, id, g, cap));
        c.capacity(d_, cap);
        const double w = 0.05, limit = 1.15 * volts_;
        if (vds > 0.7 * limit) {
            back_ = stepUp(vds - limit, back_, w, 0.2, c.limited);
            double       slope;
            const double e = steep(back_ / w, slope), gb = 1e-3 * slope / w;
            c.current(Di, S, sign_ * (1e-3 * e + gb * (vds - limit - back_)));
            c.slope(d_, gb);
        }
        // The gate's two capacitors. The one to the drain shrinks as the layer under it empties.
        c.charge(Gi, S, cgs_ * c.v(Gi, S)), c.capacity(gs_, cgs_);
        const double vdg = vds - vgs, least = 0.06 * cgd_, big = cgd_ - least, v1 = 3.0;
        double       q, cg;
        if (vdg <= 0.0) q = cgd_ * vdg, cg = cgd_;
        else {
            const double t = 1.0 / (1.0 + vdg / v1);
            q = least * vdg + big * vdg * t, cg = least + big * t * t;
        }
        c.charge(Di, Gi, sign_ * q), c.capacity(gd_, cg);
    }
    bool accept(const View& v, const double* amps) override {
        heat_ = v.v(D) * amps[D] + v.v(G) * amps[G] + v.v(S) * amps[S];
        flows_ = std::fabs(amps[D]);
        if (burnt) return false;
        heat2_.warm(std::max(0.0, heat_), v.t1 - v.t0);
        if (std::fabs(v.v(Gi, S)) > 2.0 * most_) {
            burn("Its gate was pierced: " + showValue(std::fabs(v.v(Gi, S)), "V") + " where " + showValue(most_, "V", 3, true) + " are allowed.");
            return true;
        }
        if (celsius() > 250.0) {
            burn("It burnt out: " + showValue(heat_, "W", 2) + " made it hotter than 250 \xC2\xB0" "C inside.");
            return true;
        }
        if (std::fabs(celsius() - at25_) > 0.005) warm();
        return false;
    }
    void noise(const double* x, std::vector<Noise>& n) const override {
        const double kt = 4.0 * kBoltzmann * (celsius() + kKelvin), over = std::max(0.0, sign_ * (x[Gi] - x[S]) - threshold_);
        n.push_back({G, Gi, kt / rg_});
        n.push_back({D, Di, kt / ohms_});
        n.push_back({Di, S, kt * 2.0 / 3.0 * gain_ * over});
    }
    double heat() const override { return heat_; }
    double celsius() const override { return ambient + heat2_.above(); }
    void   inherit(const Device& d) override {
        const Mosfet& o = static_cast<const Mosfet&>(d);
        heat2_ = o.heat2_, back_ = o.back_;
        warm(), diode_.after(o.diode_);
    }

private:
    void warm() {  // the threshold falls and the resistance rises
        at25_ = celsius();
        vt_   = thermalVolts(at25_);
        const double t = (at25_ + kKelvin) / (25.0 + kKelvin);
        threshold_ = threshold25_ - 0.002 * (at25_ - 25.0) * std::max(1.0, threshold25_ / 2.0);
        gain_ = gain25_ * std::pow(t, -1.5), ohms_ = ohms25_ * std::pow(t, 1.9);
        diode_.shape(body25_ * warmer(at25_, 1.11, 1.0, 3.0), vt_);
    }
    double   sign_;
    Quad     lg_, ld_, g_, d_, gs_, gd_;
    Junction diode_;
    double   threshold25_ = 2.0, gain25_ = 1.0, ohms25_ = 0.01, lambda_ = 0.0, cgs_ = 0.0, cgd_ = 0.0, rg_ = 1.0, volts_ = 60.0, most_ = 20.0, body25_ = 1e-12;
    double   threshold_ = 2.0, gain_ = 1.0, ohms_ = 0.01, vt_ = 0.0259, at25_ = 25.0, back_ = -10.0, heat_ = 0.0, flows_ = 0.0;
    Body     heat2_;
};

}  // namespace

std::unique_ptr<Device> makeSemiconductor(const Part& p) {
    std::unique_ptr<Device> d;
    switch (p.is) {
        case Is::Diode: case Is::Zener: case Is::Led: d = std::make_unique<Diode>(p); break;
        case Is::Rgb: d = std::make_unique<RgbLed>(); break;
        case Is::Npn: case Is::Pnp: d = std::make_unique<Bipolar>(p); break;
        case Is::Nmos: case Is::Pmos: d = std::make_unique<Mosfet>(p); break;
        default: return nullptr;
    }
    d->set(p);
    return d;
}

}  // namespace ckt
