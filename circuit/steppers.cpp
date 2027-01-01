// =============================================================================
//  circuit/steppers.cpp  -  stepper motors, and the boards that drive them
// =============================================================================
//  A rotor of magnets between windings. Each winding pulls it towards a place of its
//  own, with a torque that goes as the sine of how far away that is; the turning
//  rotor makes voltages in the windings in return. Nothing here counts steps. The
//  rotor has a mass: it swings into each new place, and if the next step comes too
//  early, or the load is too heavy, it falls out of step as it does on a table.
//
//  Angles are electrical ones where nothing else is said: one turn of them are four
//  full steps, and the rotor has as many of them in one turn as it has pairs of poles.
//
//  Where the numbers come from: the data sheets of the 28BYJ-48 (Kiatronics), the
//  ULN2003A (Texas Instruments) and the A4988 (Allegro; its board: Pololu), and what
//  shops tell of the 17HS4401 and the 17HS13-0404S. What they do not say is estimated:
//  the small motor's inductance and inertia, and how strongly magnets alone hold.
// =============================================================================
#include "kit.hpp"

#include <cstdio>

namespace ckt {

namespace {

// A diode that takes 'drop' volts for itself, and then the resistance 1/siemens.
double diode(double volts, double drop, double siemens, double& slope) {
    constexpr double kKnee = 0.05;
    double           s;
    const double     i = siemens * kKnee * bend((volts - drop) / kKnee, s);
    slope              = siemens * s;
    return i;
}

std::string written(const char* format, double x) {
    char t[64];
    std::snprintf(t, sizeof t, format, x);
    return t;
}

// ---- The motors ---------------------------------------------------------------------------------------------------------------------------
// The small one has four windings that end in one red wire: two pairs, each on the same iron but wound against each other. The
// large one has two. Their own unknowns are the current of each winding, and the speed of the rotor.
class Stepper : public Device {
    enum { kCommon = 4 };

public:
    explicit Stepper(const Part& p) : small_(p.is == Is::GearStepper), many_(small_ ? 4 : 2) { curved = true; }
    void set(const Part& p) override {
        ohms_ = p.get("ohms"), henries_ = p.get("henries"), iron_ = 0.01 / ohms_;
        if (small_) {
            pairs_ = 8.0, gear_ = p.get("gear");
            // Two windings at once pull with the square root of two; the gear's teeth keep a third for themselves.
            const double held = p.get("torque") * 1e-3 / (gear_ * kTeeth);
            pull_ = held / (std::sqrt(2.0) * p.get("volts") / ohms_);
            rest_ = 0.12 * held, rotor_ = 3e-8, thick_ = 1.5e-7, creep_ = 1.0;
            dry_  = 0.08 * held + p.get("load") * 1e-3 / (gear_ * kTeeth);
            body_.set(15.0, 30.0, 4.0, 14.0);
        } else {
            pairs_ = p.get("step") > 0.5 ? 100.0 : 50.0, gear_ = 1.0;
            pull_  = p.get("torque") * 1e-3 / (std::sqrt(2.0) * p.get("amps"));
            rest_  = p.get("detent") * 1e-3, rotor_ = (p.get("inertia") + p.get("flywheel")) * 1e-7, thick_ = 0.25 * std::sqrt(p.get("torque") * 1e-3 * 1e-7 * p.get("inertia")), creep_ = 0.1;
            dry_   = 0.012 * p.get("torque") * 1e-3 + p.get("load") * 1e-3;
            body_.set(1.5, 5.0, 60.0, 80.0);
        }
        rated_ = small_ ? p.get("volts") / ohms_ : p.get("amps");
    }
    int     unknowns() const override { return many_ + 1; }
    int     side(int pin) const override { return small_ ? 0 : pin / 2; }
    Unknown unknown(int k) const override { return k < many_ ? Unknown{1e-3 * rated_, true} : Unknown{small_ ? 0.2 : 0.05, true}; }
    int     digital(int pin) const override { return pin != kCommon ? 2 : 0; }
    void    plan(Plan& p) override {
        const int w = pins + many_;
        for (int j = 0; j < many_; ++j) {
            Coil&     q = coil_[j];
            const int i = pins + j, m = pins + mate(j);
            q.a = small_ ? kCommon : j == 0 ? 2 : 1, q.b = small_ ? j : j == 0 ? 3 : 0;
            q.ai = p.slot(q.a, i), q.bi = p.slot(q.b, i), q.ia = p.slot(i, q.a), q.ib = p.slot(i, q.b), q.ii = p.slot(i, i), q.iw = p.slot(i, w), q.wi = p.slot(w, i);
            if (small_) q.ma = p.slot(m, q.a), q.mb = p.slot(m, q.b), q.mi = p.slot(m, i), q.mw = p.slot(m, w);
            q.across = p.pair(q.a, q.b);
        }
        ww_ = p.slot(w, w);
    }
    void load(Load& c) override {
        const int    row = pins + many_;
        const double w = c.x[c.row[row]], turn = 0.5 * pairs_ * (c.still ? 0.0 : std::max(0.0, c.t - now_)), phi = phase_ + turn * (speed_ + w);
        const double sine = std::sin(phi), cosine = std::cos(phi), r = burnt ? 1e10 : ohms_, own = 1.0 + iron_ * ohms_;
        double       torque = 0.0, stiff = 0.0;
        for (int j = 0; j < many_; ++j) {
            const Coil&  q = coil_[j];
            const int    k = pins + j;
            const double i = c.x[c.row[k]], u = c.v(q.a, q.b), s = away(j, sine, cosine), t = away(j, cosine, -sine);
            const double emf = -pull_ * s * w, bends = -pull_ * (s + w * t * turn);  // and how it changes with the speed
            const double field = i - iron_ * (u - emf - ohms_ * i);
            c.current(q.a, q.b, i), c.g[q.ai] += 1.0, c.g[q.bi] -= 1.0;
            c.f[k] += u - r * i - emf;
            c.g[q.ia] += 1.0, c.g[q.ib] -= 1.0, c.g[q.ii] -= r, c.g[q.iw] -= bends;
            c.q[k] -= henries_ * field;
            c.c[q.ii] -= henries_ * own, c.c[q.ia] += henries_ * iron_, c.c[q.ib] -= henries_ * iron_, c.c[q.iw] -= henries_ * iron_ * bends;
            if (small_) {  // the other half of its pair feels its field, the other way round
                const double both = kShared * henries_;
                c.q[pins + mate(j)] += both * field;
                c.c[q.mi] += both * own, c.c[q.ma] -= both * iron_, c.c[q.mb] += both * iron_, c.c[q.mw] += both * iron_ * bends;
            }
            c.charge(q.a, q.b, kFarads * u), c.capacity(q.across, kFarads);
            torque -= pull_ * s * i, stiff += pull_ * t * i;
            if (!c.still) c.g[q.wi] += pull_ * s;
        }
        if (c.still) {  // a rotor that has just been switched on, or that stands
            c.f[row] += w, c.g[ww_] += 1.0;
            return;
        }
        double       slope;
        const double rub = dry_ * level(w / creep_, slope);
        c.f[row] += thick_ * w + rub + rest_ * std::sin(4.0 * phi) - torque;
        c.g[ww_] += thick_ + dry_ * slope / creep_ + (4.0 * rest_ * std::cos(4.0 * phi) + stiff) * turn;
        c.q[row] += rotor_ * w, c.c[ww_] += rotor_;
    }
    // (Before every step the engine asks this, with the time at which the step begins.)
    double nextBreak(double t) const override { return now_ = t, kNever; }
    double longestStep() const override { return std::fabs(speed_) * pairs_ > 1.0 ? 0.3 / (std::fabs(speed_) * pairs_) : kNever; }
    bool   accept(const View& v, const double*) override {
        const double dt = v.t1 - v.t0, w = v.v(pins + many_);
        phase_ += 0.5 * pairs_ * (speed_ + w) * dt;
        const double whole = std::round(phase_ / (2.0 * kPi));
        phase_ -= 2.0 * kPi * whole, turns_ += static_cast<long>(whole);
        speed_ = w, now_ = v.t1;
        const double sine = std::sin(phase_), cosine = std::cos(phase_);
        double       copper = 0.0, x = 0.0, y = 0.0;
        heat_ = w * (thick_ * w + dry_ * std::tanh(w / creep_));
        torque_ = 0.0;
        for (int j = 0; j < many_; ++j) {
            const Coil&  q = coil_[j];
            const double i = v.v(pins + j), s = away(j, sine, cosine), lost = v.v(q.a, q.b) + pull_ * s * w - ohms_ * i;
            copper += ohms_ * i * i, heat_ += iron_ * lost * lost, torque_ -= pull_ * s * i;
            (j % 2 ? y : x) += j < 2 ? i : -i;
        }
        heat_ += copper;
        follow(x, y, dt);
        if (burnt) return false;
        body_.warm(copper, dt);
        if (celsius() > 160.0) {
            burn("Its windings burnt out at 160 \xC2\xB0" "C: too much current for too long.");
            return true;
        }
        return false;
    }
    double heat() const override { return heat_; }
    double stored(const double* x) const override {
        const double w = x[pins + many_], sine = std::sin(phase_), cosine = std::cos(phase_);
        double       field[4] = {}, sum = 0.5 * rotor_ * w * w + rest_ / (4.0 * pairs_) * (1.0 - std::cos(4.0 * phase_));
        for (int j = 0; j < many_; ++j) {
            const double u = x[coil_[j].a] - x[coil_[j].b], i = x[pins + j];
            field[j] = i - iron_ * (u + pull_ * away(j, sine, cosine) * w - ohms_ * i);
            sum += 0.5 * henries_ * field[j] * field[j] + 0.5 * kFarads * u * u;
        }
        return small_ ? sum - kShared * henries_ * (field[0] * field[2] + field[1] * field[3]) : sum;
    }
    double celsius() const override { return ambient + body_.above(); }
    double seen(Seen s) const override {
        const double shaft = pairs_ * gear_;
        switch (s) {
            case kAngle: return std::fmod(whole() / shaft, 2.0 * kPi);
            case kAngle2: return whole() / shaft;           // however often it has gone round
            case kSpeedRpm: return speed_ / gear_ * 60.0 / (2.0 * kPi);
            case kTorque1: return torque_ * (small_ ? gear_ * kTeeth : 1.0);
            case kLevel: return 4.0 * static_cast<double>(slips_);  // the steps that it has lost; less than 0: it went further than it should
            case kCharge: return recent_;                           // 1 as it loses some, and then less and less: a tenth after 12 s
            default: return 0.0;
        }
    }
    std::string words() const override {
        const double degrees = whole() / (pairs_ * gear_) * 180.0 / kPi, full = std::trunc(degrees / 360.0);
        std::string  s = written("%.1f\xC2\xB0", degrees - 360.0 * full);
        if (full != 0.0) s = written(std::fabs(full) == 1.0 ? "%.0f turn, " : "%.0f turns, ", full) + s;
        if (slips_ != 0) s += "\n" + std::to_string(4 * std::labs(slips_)) + " steps lost";
        return s;
    }
    bool resumes(const Device&) const override { return true; }
    void inherit(const Device& d) override {
        const Stepper& o = static_cast<const Stepper&>(d);
        phase_ = o.phase_, turns_ = o.turns_, speed_ = o.speed_, now_ = o.now_, body_ = o.body_, burnt = o.burnt, fault = o.fault;
        meant_ = o.meant_, last_ = o.last_, slips_ = o.slips_, led_ = o.led_, quiet_ = o.quiet_, recent_ = o.recent_;
    }

private:
    struct Coil {
        int  a = 0, b = 0;  // its current flows in here, and out there
        int  ai = 0, bi = 0, ia = 0, ib = 0, ii = 0, iw = 0, wi = 0, ma = 0, mb = 0, mi = 0, mw = 0;
        Quad across;
    };
    static constexpr double kTeeth = 0.67, kShared = 0.9, kFarads = 5e-11;
    int    mate(int j) const { return small_ ? j ^ 2 : j; }
    double whole() const { return 2.0 * kPi * static_cast<double>(turns_) + phase_; }
    // The sine of the angle that the rotor is past the place where winding j wants it: each stands a quarter further on.
    static double away(int j, double sine, double cosine) { return j == 0 ? sine : j == 1 ? -cosine : j == 2 ? -sine : cosine; }
    // Where the currents want the rotor, turn after turn. If it is a whole one behind, four steps are lost. (At high speed the
    // currents become small and pass close by the middle: only when there is none for a while do they lead nowhere.)
    void follow(double x, double y, double dt) {
        if (std::hypot(x, y) < 0.03 * rated_) {
            quiet_ += dt;
            led_ = led_ && quiet_ < 0.05;
            return;
        }
        quiet_ = 0.0;
        const double at = std::atan2(y, x);
        if (led_) meant_ += std::remainder(at - last_, 2.0 * kPi);
        else meant_ = whole() + std::remainder(at - phase_, 2.0 * kPi) + 2.0 * kPi * static_cast<double>(slips_);
        led_ = true, last_ = at;
        const double behind = (meant_ - whole()) / (2.0 * kPi) - static_cast<double>(slips_);
        recent_ *= std::max(0.0, 1.0 - dt / 5.0);
        if (std::fabs(behind) > 0.75) slips_ += std::lround(behind), recent_ = 1.0;
    }

    const bool small_;
    const int  many_;
    double     ohms_ = 50.0, henries_ = 0.03, iron_ = 2e-4;                       // of each winding
    double     pairs_ = 8.0, gear_ = 1.0, pull_ = 0.01, rated_ = 0.1;             // N m/A, A
    double     rotor_ = 4e-8, dry_ = 0.0, thick_ = 0.0, rest_ = 0.0, creep_ = 1.0;  // kg m²; N m, N m s, N m: friction, and what holds it without a current; rad/s
    double     phase_ = 0.0, speed_ = 0.0, torque_ = 0.0, heat_ = 0.0;            // rad, rad/s of the rotor, N m, W
    long       turns_ = 0, slips_ = 0;                                            // electrical turns
    double     meant_ = 0.0, last_ = 0.0, quiet_ = 0.0, recent_ = 0.0;
    bool       led_ = false;
    mutable double now_ = 0.0;  // s: when phase_ and speed_ were
    Coil       coil_[4];
    int        ww_ = 0;
    Body       body_;
};

// ---- ULN2003: each input switches its output to ground -------------------------------------------------------------------------------------
// Two transistors, one driving the other, in each of its channels, a diode that catches what a winding does when it is switched
// off, and on this board a light for each channel.
class Darlingtons : public Device {
    enum { In = 0, Gnd = 4, Vcc = 5, Out = 6, Com = 10 };
    static constexpr double kBase = 1.71, kInput = 2700.0, kGain = 1000.0, kKnee = 0.06;

public:
    Darlingtons() { curved = true; }
    void set(const Part& p) override {
        drop_ = p.get("drop"), ohms_ = p.get("ohms");
        body_.set(20.0, 60.0, 0.05, 1.2);
    }
    void plan(Plan& p) override {
        for (int k = 0; k < 4; ++k) in_[k] = p.pair(In + k, Gnd), out_[k] = p.pair(Out + k, Gnd), by_[k] = p.quad(Out + k, Gnd, In + k, Gnd), lamp_[k] = p.pair(Vcc, Out + k), clamp_[k] = p.pair(Out + k, Com);
        jumper_ = p.pair(Vcc, Com), supply_ = p.pair(Vcc, Gnd);
    }
    void load(Load& c) override {
        c.ohmic(jumper_, Vcc, Com, 20.0), c.ohmic(supply_, Vcc, Gnd, 1e-7);
        for (int k = 0; k < 4; ++k) {
            const int in = In + k, out = Out + k;
            double    g, s;
            // The base: its resistors, and from about 1.7 V on the current that switches the output.
            const double drive = diode(c.v(in, Gnd), kBase, 1.0 / kInput, g);
            c.ohmic(in_[k], in, Gnd, 1.0 / 12900.0);
            c.current(in, Gnd, drive * (1.0 - kInput / 12900.0)), c.slope(in_[k], g * (1.0 - kInput / 12900.0));
            // The collector carries no more than a thousand times that, and keeps 0.75 V for itself.
            const double most = burnt ? 1e-7 : kGain * drive + 1e-7, over = kKnee * bend((c.v(out, Gnd) - drop_) / kKnee, s);
            double       siemens;
            const double i = firm_[k].amps(c, over, ohms_, most, siemens), x = over / (ohms_ * most), flat = i / most;
            c.current(out, Gnd, i), c.slope(out_[k], siemens * s);
            if (!burnt) c.slope(by_[k], (flat - x * siemens * ohms_) * kGain * g);
            c.ohmic(out_[k], out, Gnd, 1e-8);
            c.charge(out, Gnd, 2e-11 * c.v(out, Gnd)), c.capacity(out_[k], 2e-11);
            // Its light, and the diodes to the supply and from ground.
            const double shines = diode(c.v(Vcc, out), 1.9, 1e-3, g);
            c.current(Vcc, out, shines), c.slope(lamp_[k], g);
            const double up = diode(c.v(out, Com), 0.75, 1.0 / 2.7, g);
            c.current(out, Com, up), c.slope(clamp_[k], g);
            const double from = diode(c.v(Gnd, out), 0.7, 1.0, g);
            c.current(Gnd, out, from), c.slope(out_[k], g);
        }
    }
    bool accept(const View& v, const double* amps) override {
        const double dt = v.t1 - v.t0, soft = 1.0 - quickExp(-dt / 0.02);
        double       own = 0.0, worst = 0.0;
        heat_ = 0.0;
        for (int k = 0; k < pins; ++k) heat_ += v.v(k) * amps[k];
        for (int k = 0; k < 4; ++k) {
            double       g;
            const double lamp = diode(v.v(Vcc, Out + k), 1.9, 1e-3, g);
            shine_[k] += (lamp / 2.3e-3 - shine_[k]) * soft;
            own += v.v(Vcc, Out + k) * lamp, worst = std::max(worst, std::fabs(amps[Out + k]));
        }
        if (burnt) return false;
        body_.warm(std::max(0.0, heat_ - own), dt);
        strain_ = worst > 0.6 ? strain_ + dt * (worst / 0.6) * (worst / 0.6) / 0.05 : std::max(0.0, strain_ - dt);
        if (strain_ < 1.0 && celsius() < 160.0) return false;
        burn(strain_ < 1.0 ? "The ULN2003 burnt out at 160 \xC2\xB0" "C." : "A channel of the ULN2003 burnt out: " + showValue(worst, "A", 3) + " through it; it takes 0.5 A.");
        return true;
    }
    double heat() const override { return heat_; }
    double stored(const double* x) const override {
        double sum = 0.0;
        for (int k = 0; k < 4; ++k) sum += 1e-11 * (x[Out + k] - x[Gnd]) * (x[Out + k] - x[Gnd]);
        return sum;
    }
    double celsius() const override { return ambient + body_.above(); }
    int    digital(int pin) const override { return pin < Gnd ? 1 : pin >= Out && pin < Com ? 2 : 0; }
    double share(int pin) const override { return pin >= Out && pin < Com ? std::clamp(shine_[pin - Out], 0.0, 1.0) : 0.0; }
    bool   resumes(const Device&) const override { return true; }
    void   inherit(const Device& d) override {
        const Darlingtons& o = static_cast<const Darlingtons&>(d);
        body_ = o.body_, strain_ = o.strain_, burnt = o.burnt, fault = o.fault;
        for (int k = 0; k < 4; ++k) shine_[k] = o.shine_[k];
    }

private:
    double drop_ = 0.75, ohms_ = 1.2, heat_ = 0.0, strain_ = 0.0, shine_[4] = {};
    Quad   in_[4], out_[4], by_[4], lamp_[4], clamp_[4], jumper_, supply_;
    Firm   firm_[4];
    Body   body_;
};

// ---- A4988: STEP and DIR ---------------------------------------------------------------------------------------------------------------------
// It keeps the current of each winding at what the place in its table says, by switching the motor's supply on and off some
// 30,000 times a second. Here an output has at every moment the voltage that this makes on average: exact for the currents, the
// heat and the energy, but the ripple itself is not to be seen. Where the table goes up, a current that is too large only runs
// round through the winding (slow decay: no voltage at all). Where it goes down, the supply works against it for a third of the
// time (mixed decay).
class Chopper : public Device {
    enum { Enable, Ms1, Ms2, Ms3, Reset, Sleep, Step, Dir, Vmot, Gnd, B2, A2, A1, B1, Vdd, Ground, kInputs = 8 };
    static constexpr double kMixed = 0.25;  // of the supply, against a current that shall fall

public:
    Chopper() { curved = true; }
    void set(const Part& p) override {
        limit_ = p.get("amps"), ohms_ = p.get("ohms");
        const double cool = p.get("sink") > 0.5 ? 40.0 : 80.0;
        body_.set(8.0, cool - 8.0, 0.02, 40.0 / cool);
    }
    int     unknowns() const override { return 2; }
    Unknown unknown(int) const override { return {1e-4, false}; }
    void    plan(Plan& p) override {
        for (int k = 0; k < kInputs; ++k) down_[k] = p.pair(k, Gnd), up_[k] = p.pair(k, Vdd);
        logic_ = p.pair(Vdd, Gnd), supply_ = p.pair(Vmot, Gnd), grounds_ = p.pair(Gnd, Ground);
        for (int k = 0; k < 2; ++k) {
            const int at[5] = {k ? A2 : A1, k ? B2 : B1, Vmot, Gnd, pins + k};
            for (int i = 0; i < 5; ++i)
                for (int j = 0; j < 5; ++j) full_[k][i][j] = p.slot(at[i], at[j]);
        }
    }
    void load(Load& c) override {
        c.ohmic(grounds_, Gnd, Ground, 100.0);
        for (int k = 0; k < kInputs; ++k) {  // what the board pulls where: RESET it leaves alone
            c.ohmic(down_[k], k, Gnd, k == Ms2 ? 2e-5 : k <= Ms3 ? 1e-5 : k == Reset ? 1e-7 : 1e-8);
            if (k == Sleep) c.ohmic(up_[k], k, Vdd, 1e-5);
            c.charge(k, Gnd, 1e-11 * c.v(k, Gnd)), c.capacity(down_[k], 1e-11);
        }
        double       slope;
        const double idle = awake_ && sees_[Sleep] ? 4e-3 : 2e-5, quiet = idle * level(c.v(Vdd, Gnd) / 0.5, slope);
        c.current(Vdd, Gnd, quiet), c.slope(logic_, idle * slope / 0.5);
        c.charge(Vdd, Gnd, 1e-7 * c.v(Vdd, Gnd)), c.capacity(logic_, 1e-7);
        const double more = idle * level(c.v(Vmot, Gnd) / 2.0, slope);
        c.current(Vmot, Gnd, more), c.slope(supply_, idle * slope / 2.0);
        c.charge(Vmot, Gnd, 1e-7 * c.v(Vmot, Gnd)), c.capacity(supply_, 1e-7);
        for (int k = 0; k < 2; ++k) {
            const auto&  s = full_[k];
            const int    a = k ? A2 : A1, b = k ? B2 : B1, row = pins + k;
            c.f[a] += 1e-9 * c.v(a, Gnd), c.f[Gnd] -= 1e-9 * c.v(a, Gnd), c.g[s[0][0]] += 1e-9, c.g[s[0][3]] -= 1e-9, c.g[s[3][0]] -= 1e-9, c.g[s[3][3]] += 1e-9;
            c.f[b] += 1e-9 * c.v(b, Gnd), c.f[Gnd] -= 1e-9 * c.v(b, Gnd), c.g[s[1][1]] += 1e-9, c.g[s[1][3]] -= 1e-9, c.g[s[3][1]] -= 1e-9, c.g[s[3][3]] += 1e-9;
            if (on_) half(c, k, a, b, row);
            else c.f[row] += c.x[c.row[row]], c.g[s[4][4]] += 1.0;
            for (int n = 0; n < 2; ++n) {  // the diodes that are part of its transistors
                const int    pin = n ? b : a;
                double       g;
                const double up = diode(c.v(pin, Vmot), 0.75, 4.0, g);
                c.f[pin] += up, c.f[Vmot] -= up, c.g[s[n][n]] += g, c.g[s[n][2]] -= g, c.g[s[2][n]] -= g, c.g[s[2][2]] += g;
                const double from = diode(c.v(Gnd, pin), 0.75, 4.0, g);
                c.f[Gnd] += from, c.f[pin] -= from, c.g[s[3][3]] += g, c.g[s[3][n]] -= g, c.g[s[n][3]] -= g, c.g[s[n][n]] += g;
            }
        }
    }
    double nextBreak(double t) const override { return wakes_ > t ? wakes_ : kNever; }
    double slack() const override { return 5e-9; }
    double crossing(const View& v) override {
        double       t = std::min(v.passes(Vdd, Gnd, awake_ ? 2.71 : 2.8, !awake_), v.passes(Vmot, Gnd, driven_ ? 7.0 : 7.5, !driven_));
        const double h = std::clamp(v.v(Vdd, Gnd), 1.0, 5.5);
        for (int k = 0; k < kInputs && awake_; ++k) t = std::min(t, v.passes(k, Gnd, (sees_[k] ? 0.4 : 0.6) * h, !sees_[k]));
        return t;
    }
    bool accept(const View& v, const double* amps) override {
        const double dt = v.t1 - v.t0;
        heat_ = 0.0;
        for (int k = 0; k < pins; ++k) heat_ += v.v(k) * amps[k];
        flows_[0] = 0.5 * (amps[B1] - amps[A1]), flows_[1] = 0.5 * (amps[B2] - amps[A2]);
        if (burnt) return false;
        body_.warm(std::max(0.0, heat_), dt);
        const double least = std::min(v.v(Vdd, Gnd), v.v(Vmot, Gnd)), over = std::max({v.v(Vdd, Gnd) / 6.0, v.v(Vmot, Gnd) / 36.0, least < -0.8 ? 1.0 - least : 0.0});
        strain_ = over > 1.0 ? strain_ + dt / 0.02 * over * over : std::max(0.0, strain_ - dt);
        if (strain_ > 1.0) {
            burn(least < -0.8 ? "It is destroyed: a supply is the wrong way round."
                 : v.v(Vmot, Gnd) > 36.0 ? "It is destroyed: " + showValue(v.v(Vmot, Gnd), "V", 3) + " at VMOT; it takes 35 V at most."
                                         : "It is destroyed: " + showValue(v.v(Vdd, Gnd), "V", 3) + " at VDD; it takes 5.5 V at most.");
            awake_ = on_ = false;
            return true;
        }
        const bool was = on_, before = sees_[Step];
        look(v);
        if (awake_ && sees_[Reset] && sees_[Sleep] && sees_[Step] && !before) advance();
        double most = 0.0;
        for (int k = B2; k <= B1; ++k) most = std::max(most, std::fabs(amps[k]));
        if (on_ && most > 4.5) shorted_ = true, fault = "It switched itself off: " + showValue(most, "A", 2) + " at one of its outputs. SLEEP low for a moment, or its supply off and on again, wakes it up.";
        if (!sees_[Sleep] || !awake_) shorted_ = false;
        const bool warm = std::exchange(hot_, celsius() > (hot_ ? 150.0 : 165.0));
        if (!hot_ && !shorted_) fault.clear();
        if (hot_ && !warm) fault = "It switched itself off at 165 \xC2\xB0" "C. It goes on when it has cooled down: a lower current limit or a heat sink keeps it on.";
        decide(v.t1);
        const int  n     = place_;
        const bool jumps = std::exchange(shown_, n) != n;
        on_ = may_;
        if (jumps || was != on_) aim();
        return jumps || was != on_;
    }
    bool settle(const View& v) override {
        const bool was = on_, up = awake_;
        look(v), wakes_ = 0.0, decide(v.t1);
        on_ = may_, shown_ = place_;
        aim();
        return was != on_ || up != awake_;
    }
    int    digital(int pin) const override { return pin < kInputs ? 1 : pin >= B2 && pin <= B1 ? 2 : 0; }
    double heat() const override { return heat_; }
    double stored(const double* x) const override {
        double sum = 0.5e-7 * ((x[Vmot] - x[Gnd]) * (x[Vmot] - x[Gnd]) + (x[Vdd] - x[Gnd]) * (x[Vdd] - x[Gnd]));
        for (int k = 0; k < kInputs; ++k) sum += 5e-12 * (x[k] - x[Gnd]) * (x[k] - x[Gnd]);
        return sum;
    }
    double celsius() const override { return ambient + body_.above(); }
    double seen(Seen s) const override { return s == kLevel ? (on_ ? 1.0 : 0.0) : s == kAngle ? place_ * kPi / 32.0 : 0.0; }
    std::string words() const override {
        static const char* const kNames[] = {"full steps", "half steps", "1/4 steps", "1/8 steps", "1/16 steps"};
        const std::string        mode = kNames[mode_];
        if (burnt) return {};
        if (!awake_) return "no power at VDD";
        if (!sees_[Sleep]) return mode + "\nasleep: SLEEP is low";
        if (!sees_[Reset]) return mode + "\noff: RESET is low";
        if (!driven_) return mode + "\noff: VMOT needs 8 V";
        if (hot_) return mode + "\noff: too hot";
        if (shorted_) return mode + "\noff: too much current";
        if (sees_[Enable]) return mode + "\noff: ENABLE is high";
        return mode + "\n" + showValue(flows_[0], "A", 2) + ", " + showValue(flows_[1], "A", 2);
    }
    bool resumes(const Device&) const override { return true; }
    void inherit(const Device& d) override {
        const Chopper& o = static_cast<const Chopper&>(d);
        for (int k = 0; k < kInputs; ++k) sees_[k] = o.sees_[k];
        for (int k = 0; k < 2; ++k) flows_[k] = o.flows_[k], wants_[k] = o.wants_[k], falls_[k] = o.falls_[k];
        place_ = o.place_, shown_ = o.shown_, mode_ = o.mode_, wakes_ = o.wakes_, body_ = o.body_, strain_ = o.strain_, burnt = o.burnt, fault = o.fault;
        awake_ = o.awake_, driven_ = o.driven_, on_ = o.on_, may_ = o.may_, hot_ = o.hot_, shorted_ = o.shorted_;
        aim();
    }

private:
    // A winding between two outputs. Of the two, one stands at ground while the other takes its share of the supply. As long as
    // that share is between its two ends, the current is the one that is wanted; at an end the share stays, and the current is
    // whatever it becomes. The unknown of its own goes along this corner: neither of the two ever jumps.
    void half(Load& c, int k, int a, int b, int row) {
        constexpr double kKnee = 0.01;
        const auto&      s     = full_[k];
        const double     vm = c.v(Vmot, Gnd), g = 1.0 / (ohms_ * (1.0 + 5e-3 * std::max(0.0, body_.above()))), along = c.x[c.row[row]];
        const double     none = 1e-6 * limit_, most = wants_[k] > none ? 1.0 : falls_[k], least = wants_[k] < -none ? -1.0 : -falls_[k];
        double           up, low;
        const double     over = kKnee * bend((along - most) / kKnee, up), under = kKnee * bend((least - along) / kKnee, low);
        const double     d = along - over + under, both = std::sqrt(d * d + 4e-4), moves = 1.0 - up - low;
        const double     share[2] = {0.5 * (both + d), 0.5 * (both - d)}, bends[2] = {0.5 * (d / both + 1.0) * moves, 0.5 * (d / both - 1.0) * moves};
        const int        pin[2] = {a, b};
        c.f[row] += limit_ * (over - under + 1e-3 * along) - wants_[k], c.g[s[4][4]] += limit_ * (up + low + 1e-3);
        for (int n = 0; n < 2; ++n) {
            const double i = g * (vm * share[n] - c.v(pin[n], Gnd)), byPin = -g, bySupply = g * share[n], byGround = g * (1.0 - share[n]), byOwn = g * vm * bends[n];
            // Out of the pin; of that from the supply, and the rest from ground.
            const double goes[4] = {-1.0, share[n], 1.0 - share[n], n ? -0.5 : 0.5};  // of i in the rows of the pin, the supply, ground and its own
            const int    rows[4] = {n, 2, 3, 4};
            const int    at[4]   = {pin[n], Vmot, Gnd, row};
            for (int r = 0; r < 4; ++r) {
                c.f[at[r]] += goes[r] * i;
                c.g[s[rows[r]][n]] += goes[r] * byPin, c.g[s[rows[r]][2]] += goes[r] * bySupply, c.g[s[rows[r]][3]] += goes[r] * byGround, c.g[s[rows[r]][4]] += goes[r] * byOwn;
            }
            c.g[s[2][4]] += bends[n] * i, c.g[s[3][4]] -= bends[n] * i;
        }
    }
    void look(const View& v) {
        const double vdd = v.v(Vdd, Gnd), h = std::clamp(vdd, 1.0, 5.5);
        awake_ = vdd > (awake_ ? 2.71 : 2.8), driven_ = v.v(Vmot, Gnd) > (driven_ ? 7.0 : 7.5);
        const bool slept = !awake_ || !sees_[Sleep];
        for (int k = 0; k < kInputs; ++k) sees_[k] = awake_ && v.v(k, Gnd) > (sees_[k] ? 0.4 : 0.6) * h;
        if (slept && sees_[Sleep]) wakes_ = v.t1 + 1e-3;  // (the pump that opens its upper transistors needs a moment)
        if (!awake_ || !sees_[Reset]) place_ = 8;         // home: both windings alike
        mode_ = !sees_[Ms1] && !sees_[Ms2] ? 0 : !sees_[Ms2] ? 1 : !sees_[Ms1] ? 2 : sees_[Ms3] ? 4 : 3;
    }
    void decide(double t) { may_ = awake_ && driven_ && sees_[Sleep] && sees_[Reset] && !sees_[Enable] && !hot_ && !shorted_ && t >= wakes_ - 1e-12; }
    // To the next place that there is with steps of this size.
    void advance() {
        const int size = 16 >> mode_, from = mode_ == 0 ? 8 : 0, n = place_ - from;
        if (sees_[Dir]) place_ = (n >= 0 ? n / size * size : -((-n + size - 1) / size) * size) + size + from;
        else place_ = (n > 0 ? (n + size - 1) / size * size : -(-n / size) * size) - size + from;
        place_ = (place_ % 64 + 64) % 64;
    }
    // The currents that belong to the place, and how each of them may fall.
    void aim() {
        for (int k = 0; k < 2; ++k) {
            const double now = limit_ * (k ? std::sin(place_ * kPi / 32.0) : std::cos(place_ * kPi / 32.0)), was = std::exchange(wants_[k], now);
            const double more = std::fabs(now) - std::fabs(was);
            if (std::fabs(now) < 1e-6 * limit_ || more < -1e-6 * limit_) falls_[k] = kMixed;
            else if (more > 1e-6 * limit_) falls_[k] = 0.0;
        }
    }

    double limit_ = 1.0, ohms_ = 0.32, heat_ = 0.0, strain_ = 0.0, wakes_ = 0.0, flows_[2] = {}, wants_[2] = {0.7, 0.7}, falls_[2] = {};
    int    place_ = 8, shown_ = 8, mode_ = 0;  // 64 places in the table: 16 to a full step
    bool   sees_[kInputs] = {}, awake_ = false, driven_ = false, on_ = false, may_ = false, hot_ = false, shorted_ = false;
    Quad   down_[kInputs], up_[kInputs], logic_, supply_, grounds_;
    int    full_[2][5][5] = {};
    Body   body_;
};

}  // namespace

std::unique_ptr<Device> makeStepper(const Part& p) {
    std::unique_ptr<Device> d;
    if (p.is == Is::GearStepper || p.is == Is::Stepper) d = std::make_unique<Stepper>(p);
    else if (p.is == Is::Uln2003) d = std::make_unique<Darlingtons>();
    else if (p.is == Is::A4988) d = std::make_unique<Chopper>();
    if (d) d->set(p);
    return d;
}

}  // namespace ckt
