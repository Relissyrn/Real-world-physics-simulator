// =============================================================================
//  circuit/semiconductors.cpp  -  diodes and transistors
// =============================================================================
//  Diode       Shockley's law with series resistance, breakdown, the charge of its
//              depletion layer and the charge under way through it.
//  Transistor  The model of Gummel and Poon: Ebers and Moll's two diodes, with the
//              gain that falls off at small and at large currents and the Early
//              effect; resistances and junction capacitances.
//  MOSFET      One formula from the leakage below the threshold to the square law
//              (after Enz, Krummenacher and Vittoz), with its gate's capacitances
//              and the body diode.
//  All of them warm up, and their curves move with the temperature.
// =============================================================================
#include "devices.hpp"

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

    void shape(double current, double slope) {
        is = current, nvt = slope;
        critical = nvt * std::log(nvt / (std::sqrt(2.0) * is));
    }
    // Current and its slope at the voltage v, or at one nearer to the last if that is too far to go in one round.
    double at(double v, double& g, bool& limited) {
        was = stepUp(v, was, nvt, critical, limited);
        double       slope;
        const double e = steep(was / nvt, slope);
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

// ---- Diodes ------------------------------------------------------------------------------------------------------
class Diode : public Device {
public:
    explicit Diode(const Part& p) : is_(p.is) { curved = true; }
    void set(const Part& p) override {
        const double vt = thermalVolts(25.0);
        double       cool = p.get("rise");
        switch (is_) {
            case Is::Zener: {
                // In reverse: the curve goes through its voltage at the test current with its dynamic resistance there.
                const double r = p.get("ohms");
                at_ = p.get("at");
                nz_ = std::min(1.0, 0.5 * r * at_ / vt);
                rs_ = std::max(0.05, r - nz_ * vt / at_);
                breaks_ = p.get("volts") - at_ * rs_;
                isAt25_ = 1e-14, n_ = 1.0, gap_ = 1.11;
                j_.cj = p.get("cj"), j_.transit = 0.0;
                rated_ = p.get("heat");
                break;
            }
            case Is::Led: {
                static const double kGap[] = {1.95, 2.05, 2.15, 2.25, 2.75, 2.75, 1.35};
                colour_ = std::clamp(static_cast<int>(p.get("colour")), 0, 6);
                amps_   = p.get("amps"), rs_ = p.get("rs"), gap_ = kGap[colour_];
                n_      = 2.0;
                isAt25_ = amps_ / (std::exp((p.get("volts") - amps_ * rs_) / (n_ * vt)) - 1.0);
                breaks_ = 5.0 * 1.3, at_ = 1e-5;
                j_.cj = 3e-11, j_.transit = 1e-8;
                rated_ = 3.0 * amps_ * p.get("volts");
                break;
            }
            default:
                isAt25_ = p.get("is"), n_ = p.get("n"), rs_ = p.get("rs"), gap_ = isAt25_ > 1e-7 ? 0.69 : 1.11;
                breaks_ = 1.1 * p.get("volts"), at_ = 1e-4;
                j_.cj = p.get("cj"), j_.transit = p.get("transit");
                amps_  = p.get("amps");
                rated_ = amps_ * 1.1;
        }
        const double inner = std::min(0.4 * cool, 60.0 / std::max(0.2, rated_));
        body_.set(inner, cool - inner, 0.02 / inner, 40.0 / cool);
        warm();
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
        if (v < -0.5 * breaks_ || back_ > -0.5 * breaks_) {  // the breakdown, seen from the other side
            const double w = nz_ * vt_;
            back_ = stepUp(-v - breaks_, back_, w, w * std::log(w / (1.414 * at_)), c.limited);
            double       slope;
            const double e = steep(back_ / w, slope), gb = at_ * slope / w;
            c.current(2, 1, -(at_ * e + gb * (-v - breaks_ - back_)));
            c.slope(inner_, gb);
        }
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
        body_ = o.body_, j_.was = o.j_.was, back_ = o.back_;
        warm();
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
    double   isAt25_ = 1e-14, n_ = 1.0, rs_ = 0.5, gap_ = 1.11, breaks_ = 100.0, at_ = 1e-4, nz_ = 1.0, amps_ = 0.3, rated_ = 0.5;
    double   vt_ = 0.0259, at25_ = 25.0, back_ = -1e3, heat_ = 0.0, flows_ = 0.0;
    int      colour_ = 0;
    Body     body_;
};

// ---- Bipolar transistors ------------------------------------------------------------------------------------------
class Bipolar : public Device {
    enum { C, B, E, Bi, Ci, Ei };  // Bi, Ci, Ei: inside, behind the resistances
public:
    explicit Bipolar(const Part& p) : sign_(p.is == Is::Pnp ? -1.0 : 1.0) { curved = true; }
    void set(const Part& p) override {
        beta25_ = p.get("beta"), is25_ = p.get("is"), leak25_ = p.get("leak"), ne_ = p.get("slope"), early_ = p.get("early"), knee_ = p.get("knee"), back_ = p.get("back");
        rb_ = std::max(0.01, p.get("rb")), rc_ = std::max(1e-3, p.get("rc")), re_ = std::max(1e-3, p.get("re"));
        be_.cj = p.get("cbe"), be_.transit = p.get("transit"), bc_.cj = p.get("cbc"), bc_.transit = p.get("recover");
        bc_.vj = 0.6, be_.diffused = bc_.diffused = true;
        volts_ = p.get("volts"), amps_ = p.get("amps"), breaks_ = 1.25 * p.get("ebo");
        const double cool = p.get("rise"), inner = std::min(0.4 * cool, 125.0 / p.get("heat"));
        body_.set(inner, cool - inner, 0.02 / inner, 60.0 / cool);
        warm();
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
        if (vbe < -0.5 * breaks_ || zener_ > -0.5 * breaks_) {
            zener_ = stepUp(-vbe - breaks_, zener_, vt_, vt_ * std::log(vt_ / (1.414 * 1e-5)), c.limited);
            const double e = 1e-5 * steep(zener_ / vt_, slope), gz = 1e-5 * slope / vt_;
            c.current(Bi, Ei, -sign_ * (e + gz * (-vbe - breaks_ - zener_)));
            c.slope(be2_, gz);
        }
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
        body_ = o.body_, be_.was = o.be_.was, bc_.was = o.bc_.was, zener_ = o.zener_;
        warm();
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
    double   beta25_ = 100.0, is25_ = 1e-14, leak25_ = 0.0, ne_ = 1.5, early_ = 75.0, knee_ = 0.1, back_ = 1.0, rb_ = 10.0, rc_ = 1.0, re_ = 0.0;
    double   volts_ = 40.0, amps_ = 0.2, breaks_ = 7.5, zener_ = -1e3, beta_ = 100.0, leak_ = 0.0, vt_ = 0.0259, at25_ = 25.0, heat_ = 0.0, ic_ = 0.0, ib_ = 0.0;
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
        body25_ = p.get("is");
        diode_.cj = p.get("cds"), diode_.transit = 3e-8;
        const double cool = p.get("rise"), inner = std::min(0.4 * cool, 125.0 / p.get("heat"));
        heat2_.set(inner, cool - inner, 0.02 / inner, 60.0 / cool);
        warm();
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
        heat2_ = o.heat2_, diode_.was = o.diode_.was, back_ = o.back_;
        warm();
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
        case Is::Npn: case Is::Pnp: d = std::make_unique<Bipolar>(p); break;
        case Is::Nmos: case Is::Pmos: d = std::make_unique<Mosfet>(p); break;
        default: return nullptr;
    }
    d->set(p);
    return d;
}

}  // namespace ckt
