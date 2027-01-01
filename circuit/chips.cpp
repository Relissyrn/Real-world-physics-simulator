// =============================================================================
//  circuit/chips.cpp  -  op-amps, comparators, the 555, regulators, logic, motor
//                        drivers, servos and sensors
// =============================================================================
//  Chips are described from the outside: what their pins do, with the limits that
//  their data sheets give. An op-amp's or a regulator's output is a smooth curve.
//  Logic, comparators and timers are either on or off: the engine ends a step just
//  where an input crosses its threshold, and the output follows after the delay.
// =============================================================================
#include "bus.hpp"
#include "devices.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace ckt {

namespace {

// ---- Op-amps ----------------------------------------------------------------------------------------------------------
// Its own unknown y is the voltage that the inner stage asks of the output. It moves as fast as the difference of the inputs
// tells it (gain times bandwidth), at most at the slew rate, and stops at the supplies.
class OpAmp : public Device {
    enum { P, N, Out, Up, Down, Y };
public:
    OpAmp() { curved = true; }
    void set(const Part& p) override {
        wt_ = 2.0 * kPi * p.get("gbw"), slew_ = p.get("slew"), offset_ = p.get("offset"), gain_ = std::pow(10.0, p.get("gain") / 20.0);
        top_ = p.get("top"), bottom_ = p.get("bottom"), amps_ = p.get("amps"), ohms_ = p.get("ohms"), bias_ = p.get("bias");
        rin_ = p.get("rin"), draw_ = p.get("draw"), hiss_ = p.get("hiss");
        body_.set(80.0, 100.0, 1e-3, 0.3);
    }
    int     unknowns() const override { return 1; }
    Unknown unknown(int) const override { return {1e-6, true}; }
    void plan(Plan& p) override {
        in_ = p.pair(P, N), supply_ = p.pair(Up, Down);
        for (int k = 0; k < 6; ++k) y_[k] = p.slot(Y, k), o_[k] = p.slot(Out, k), u_[k] = p.slot(Up, k), d_[k] = p.slot(Down, k);
    }
    void load(Load& c) override {
        c.ohmic(in_, P, N, 1.0 / rin_);
        const double span = c.v(Up, Down);
        double       wake;
        const double on = awake(span, 0.9, 1.7, wake);
        // Its own current, and what its inputs take.
        double       slope;
        const double idle = draw_ * level(span, slope);
        c.current(Up, Down, idle), c.slope(supply_, draw_ * slope);
        c.f[P] += bias_ * on, c.f[N] += bias_ * on, c.f[Down] -= 2.0 * bias_ * on;
        c.g[d_[Up]] -= 2.0 * bias_ * wake, c.g[d_[Down]] += 2.0 * bias_ * wake;
        // The inner stage.
        const double y = c.x[c.row[Y]], most = slew_ / wt_, dv = c.v(P, N) + offset_;
        double       st;
        const double drive = most * level(dv / most, st), middle = 0.5 * (c.v(Up) + c.v(Down));
        c.f[Y] += (y - middle) / gain_ - drive;
        c.g[y_[Y]] += 1.0 / gain_, c.g[y_[Up]] -= 0.5 / gain_, c.g[y_[Down]] -= 0.5 / gain_, c.g[y_[P]] -= st, c.g[y_[N]] += st;
        c.q[Y] += y / wt_, c.c[y_[Y]] += 1.0 / wt_;
        const double w = 0.004, k = 20.0;
        double       over, under;
        const double high = bend((y - (c.v(Up) - top_)) / w, over), low = bend(((c.v(Down) + bottom_) - y) / w, under);
        c.f[Y] += k * w * (high - low);
        c.g[y_[Y]] += k * (over + under), c.g[y_[Up]] -= k * over, c.g[y_[Down]] -= k * under;
        // The output stage: pushes from V+ or pulls to V-, with a limit.
        const double e = (y - c.v(Out)) / (ohms_ * amps_), t = level(e, slope), i = amps_ * on * t, g = on * slope / ohms_;
        const double gs = amps_ * wake * t;
        c.f[Out] -= i, c.g[o_[Y]] -= g, c.g[o_[Out]] += g, c.g[o_[Up]] -= gs, c.g[o_[Down]] += gs;
        const int*   from = i >= 0.0 ? u_ : d_;
        c.f[i >= 0.0 ? Up : Down] += i;
        c.g[from[Y]] += g, c.g[from[Out]] -= g, c.g[from[Up]] += gs, c.g[from[Down]] -= gs;
        // Diodes keep the output between the supplies.
        double       gd;
        const double a = clamp(c.v(Out, Up), 0.1, gd);
        c.current(Out, Up, a), c.g[o_[Out]] += gd, c.g[o_[Up]] -= gd, c.g[u_[Out]] -= gd, c.g[u_[Up]] += gd;
        const double b = clamp(c.v(Down, Out), 0.1, gd);
        c.current(Down, Out, b), c.g[d_[Down]] += gd, c.g[d_[Out]] -= gd, c.g[o_[Down]] -= gd, c.g[o_[Out]] += gd;
    }
    bool accept(const View& v, const double* amps) override {
        heat_ = 0.0;
        for (int k = 0; k < 5; ++k) heat_ += v.v(k) * amps[k];
        body_.warm(std::max(0.0, heat_), v.t1 - v.t0);
        return false;
    }
    void noise(const double*, std::vector<Noise>& n) const override {
        n.push_back({Y, -1, hiss_ * hiss_});
        n.push_back({P, N, 4.0 * kBoltzmann * (ambient + kKelvin) / rin_});
        n.push_back({P, Down, 2.0 * kElectron * bias_});
        n.push_back({N, Down, 2.0 * kElectron * bias_});
    }
    double heat() const override { return heat_; }
    double celsius() const override { return ambient + body_.above(); }

private:
    double wt_ = 6e6, slew_ = 5e5, offset_ = 0.0, gain_ = 1e5, top_ = 1.5, bottom_ = 0.0, amps_ = 0.03, ohms_ = 75.0, bias_ = 0.0, rin_ = 1e6, draw_ = 1e-3, hiss_ = 0.0, heat_ = 0.0;
    Quad   in_, supply_;
    int    y_[6] = {}, o_[6] = {}, u_[6] = {}, d_[6] = {};
    Body   body_;
};

// ---- On or off -----------------------------------------------------------------------------------------------------------
// An output that changes some time after its reason: a pulse shorter than the delay does not get through.
struct Later {
    bool   now = false, next = false, waits = false;
    double when = 0.0;
    void ask(bool wanted, double t, double delay) {
        if (waits) {
            if (wanted == now) waits = false;
            return;
        }
        if (wanted != now) next = wanted, waits = true, when = t + delay;
    }
    bool take(double t) {
        if (!waits || t < when) return false;
        waits = false, now = next;
        return true;
    }
    double due() const { return waits ? when : kNever; }
};

constexpr double kWakes = 2e-6;  // s: what a chip needs to wake up when its supply comes

class Comparator : public Device {
    enum { P, N, Out, Up, Down };
public:
    Comparator() { curved = true; }
    void set(const Part& p) override {
        offset_ = p.get("offset"), delay_ = p.get("delay"), ohms_ = p.get("ohms"), amps_ = p.get("amps"), bias_ = p.get("bias"), draw_ = p.get("draw");
    }
    void plan(Plan& p) override { in_ = p.pair(P, N), out_ = p.pair(Out, Down), supply_ = p.pair(Up, Down), pd_ = p.pair(P, Down), nd_ = p.pair(N, Down), wakes_ = p.quad(Out, Down, Up, Down); }
    void load(Load& c) override {
        c.ohmic(in_, P, N, 1e-9), c.ohmic(pd_, P, Down, 1e-10), c.ohmic(nd_, N, Down, 1e-10);
        double       slope, wake;
        const double span = c.v(Up, Down), on = awake(span, 1.0, 2.0, wake);
        c.f[P] -= bias_ * on, c.f[N] -= bias_ * on, c.f[Down] += 2.0 * bias_ * on;
        const double idle = draw_ * level(span, slope);
        c.current(Up, Down, idle), c.slope(supply_, draw_ * slope);
        c.ohmic(out_, Out, Down, 1e-10);
        if (low_.now) {  // its transistor pulls, as far as the supply lets it
            const double i = pulls_.amps(c, c.v(Out, Down), ohms_, amps_, slope);
            c.current(Out, Down, on * i), c.slope(out_, on * slope), c.slope(wakes_, wake * i);
        }
    }
    double nextBreak(double) const override { return low_.due(); }
    double crossing(const View& v) override { return v.passes(P, N, -offset_, sees_); }
    bool   accept(const View& v, const double* amps) override {
        heat_ = 0.0;
        for (int k = 0; k < 5; ++k) heat_ += v.v(k) * amps[k];
        sees_ = v.v(P, N) < -offset_;
        low_.ask(sees_, v.t1, delay_);
        return low_.take(v.t1);
    }
    bool   settle(const View& v) override { return sees_ = v.v(P, N) < -offset_, low_.waits = false, std::exchange(low_.now, sees_) != sees_; }
    double heat() const override { return heat_; }
    double seen(Seen s) const override { return s == kLevel && !low_.now ? 1.0 : 0.0; }
    void   inherit(const Device& d) override { low_ = static_cast<const Comparator&>(d).low_, sees_ = static_cast<const Comparator&>(d).sees_; }

private:
    double offset_ = 0.0, delay_ = 1e-6, ohms_ = 50.0, amps_ = 0.016, bias_ = 0.0, draw_ = 4e-4, heat_ = 0.0;
    bool   sees_ = false;  // in+ is below in-
    Later  low_;
    Firm   pulls_;
    Quad   in_, out_, supply_, pd_, nd_, wakes_;
};

// Its own unknown is the lower tap of the divider; the upper one is the pin CTRL.
class Timer : public Device {
    enum { Gnd, Trig, Out, Reset, Ctrl, Thr, Dis, Vcc, Tap };
public:
    Timer() { curved = true; }
    void set(const Part& p) override {
        top_ = p.get("top"), ohms_ = p.get("ohms"), most_ = 2.0 * p.get("amps"), dis_ = p.get("dis"), divider_ = p.get("divider"), delay_ = p.get("delay"), draw_ = p.get("draw");
    }
    int     unknowns() const override { return 1; }
    Unknown unknown(int) const override { return {1e-6, true}; }
    void plan(Plan& p) override {
        a_ = p.pair(Vcc, Ctrl), b_ = p.pair(Ctrl, Tap), c_ = p.pair(Tap, Gnd), supply_ = p.pair(Vcc, Gnd), reset_ = p.pair(Reset, Vcc), trig_ = p.pair(Trig, Gnd), thr_ = p.pair(Thr, Gnd);
        dg_ = p.pair(Dis, Gnd), og_ = p.pair(Out, Gnd), ov_ = p.pair(Vcc, Out);
    }
    void load(Load& c) override {
        c.ohmic(a_, Vcc, Ctrl, 1.0 / divider_), c.ohmic(b_, Ctrl, Tap, 1.0 / divider_), c.ohmic(c_, Tap, Gnd, 1.0 / divider_);
        c.ohmic(reset_, Reset, Vcc, 1e-6), c.ohmic(trig_, Trig, Gnd, 1e-9), c.ohmic(thr_, Thr, Gnd, 1e-9);
        double       slope;
        const double span = c.v(Vcc, Gnd), idle = draw_ * level(span, slope);
        c.current(Vcc, Gnd, idle), c.slope(supply_, draw_ * slope);
        const bool on = power_.now;
        if (on && high_.now) {  // pushes from VCC, less what its transistors keep for themselves
            const double e = c.v(Vcc, Out) - top_;
            double       s;
            const double i = e > 0.0 || out_.was > 0.5 ? out_.amps(c, e, ohms_, most_, s) : (s = 1e-3 / ohms_, s * e);
            c.current(Vcc, Out, i), c.slope(ov_, s);
        } else if (on) {
            out_.pull(c, og_, Out, Gnd, ohms_, most_);
        } else {
            c.ohmic(og_, Out, Gnd, 1e-9);
        }
        if (on && !high_.now) empties_.pull(c, dg_, Dis, Gnd, dis_, 0.2);
        else c.ohmic(dg_, Dis, Gnd, 1e-10);
    }
    double nextBreak(double) const override { return std::min(high_.due(), power_.due()); }
    double crossing(const View& v) override {
        const double supply = power_.waits ? kNever : v.passes(Vcc, Gnd, power_.now ? 1.5 : 1.8, !power_.now);
        if (!power_.now) return supply;
        return std::min({v.passes(Trig, Tap, 0.0, low_), v.passes(Thr, Ctrl, 0.0, !over_), v.passes(Reset, Gnd, 0.7, reset2_), supply});
    }
    bool accept(const View& v, const double* amps) override {
        heat_ = 0.0;
        for (int k = 0; k < 8; ++k) heat_ += v.v(k) * amps[k];
        look(v);
        power_.ask(v.v(Vcc, Gnd) > (power_.now ? 1.5 : 1.8), v.t1, power_.now ? delay_ : kWakes);
        const bool other = power_.take(v.t1);
        high_.ask(want(), v.t1, delay_);
        const bool turns = high_.take(v.t1);
        jumped = other ? 0 : 1 + high_.now;
        return turns || other;
    }
    bool settle(const View& v) override {
        const bool was = high_.now, on = power_.now;
        look(v);
        power_.now = v.v(Vcc, Gnd) > (on ? 1.5 : 1.8), power_.waits = false;
        high_.now = want(), high_.waits = false;
        return high_.now != was || power_.now != on;
    }
    double heat() const override { return heat_; }
    double seen(Seen s) const override { return s == kLevel && power_.now && high_.now ? 1.0 : 0.0; }
    void   inherit(const Device& d) override {
        const Timer& o = static_cast<const Timer&>(d);
        high_ = o.high_, low_ = o.low_, over_ = o.over_, reset2_ = o.reset2_, power_ = o.power_;
    }

private:
    void look(const View& v) {
        low_ = v.v(Trig, Tap) < 0.0, over_ = v.v(Thr, Ctrl) > 0.0, reset2_ = v.v(Reset, Gnd) < 0.7;
    }
    bool want() const { return !power_.now || reset2_ ? false : low_ ? true : over_ ? false : high_.waits ? high_.next : high_.now; }
    double top_ = 1.4, ohms_ = 10.0, most_ = 0.2, dis_ = 15.0, divider_ = 5e3, delay_ = 1e-7, draw_ = 3e-3, heat_ = 0.0;
    bool   low_ = false, over_ = false, reset2_ = false;
    Later  high_, power_;
    Quad   a_, b_, c_, supply_, reset_, trig_, thr_, dg_, og_, ov_;
    Firm   out_, empties_;
};

// Every logic gate: its inputs are high or low, its output is a table. The supply is inside.
class Gate : public Device {
public:
    explicit Gate(const Part& p) : is_(p.is), inputs_(p.is == Is::Not || p.is == Is::Schmitt ? 1 : 2) {}
    bool grounded() const override { return true; }
    void set(const Part& p) override { volts_ = p.get("volts"), delay_ = p.get("delay"), ohms_ = p.get("ohms"), farads_ = p.get("farads"); }
    void plan(Plan& p) override {
        for (int k = 0; k <= inputs_; ++k) s_[k] = p.slot(k, k);
    }
    void load(Load& c) override {
        for (int k = 0; k < inputs_; ++k) {
            c.f[k] += 1e-9 * c.v(k), c.g[s_[k]] += 1e-9;
            c.q[k] += farads_ * c.v(k), c.c[s_[k]] += farads_;
        }
        c.f[inputs_] += (c.v(inputs_) - (out_.now ? c.source * volts_ : 0.0)) / ohms_, c.g[s_[inputs_]] += 1.0 / ohms_;
    }
    double nextBreak(double) const override { return out_.due(); }
    double crossing(const View& v) override {
        double t = kNever;
        for (int k = 0; k < inputs_; ++k) t = std::min(t, passes(v, k, threshold(k), !in_[k]));
        return t;
    }
    bool accept(const View& v, const double* amps) override {
        heat_ = std::fabs(amps[inputs_] * (v.v(inputs_) - (out_.now ? volts_ : 0.0)));
        for (int k = 0; k < inputs_; ++k) in_[k] = v.v(k) > threshold(k);
        out_.ask(table(), v.t1, delay_);
        const bool turns = out_.take(v.t1);
        jumped = 1 + out_.now;
        return turns;
    }
    bool settle(const View& v) override {
        for (int k = 0; k < inputs_; ++k) in_[k] = v.v(k) > threshold(k);
        const bool want = table(), was = out_.now;
        out_.now = want, out_.waits = false;
        return want != was;
    }
    double heat() const override { return heat_; }
    double seen(Seen s) const override { return s == kLevel && out_.now ? 1.0 : 0.0; }
    void   inherit(const Device& d) override {
        const Gate& o = static_cast<const Gate&>(d);
        out_ = o.out_, in_[0] = o.in_[0], in_[1] = o.in_[1];
    }

private:
    static double passes(const View& v, int k, double at, bool up) {  // against ground
        const double s = up ? 1.0 : -1.0, v0 = s * (v.x0[v.row[k]] - at), vm = s * (v.xm[v.row[k]] - at), v1 = s * (v.x1[v.row[k]] - at);
        if (v0 > 0.0) return v1 > 0.0 ? v.t0 : kNever;
        if (vm > 0.0) return v.t0 + (v.tm - v.t0) * v0 / (v0 - vm);
        if (v1 > 0.0) return v.tm + (v.t1 - v.tm) * vm / (vm - v1);
        return kNever;
    }
    double threshold(int k) const {
        const double wide = is_ == Is::Schmitt ? 0.1 : 0.01;  // of the supply: up at one level, down at a lower one
        return volts_ * (0.5 + (in_[k] ? -wide : wide));
    }
    bool table() const {
        const bool a = in_[0], b = in_[1];
        switch (is_) {
            case Is::And: return a && b;
            case Is::Or: return a || b;
            case Is::Nand: return !(a && b);
            case Is::Nor: return !(a || b);
            case Is::Xor: return a != b;
            default: return !a;
        }
    }
    Is     is_;
    int    inputs_, s_[3] = {};
    double volts_ = 5.0, delay_ = 1e-8, ohms_ = 50.0, farads_ = 0.0, heat_ = 0.0;
    bool   in_[2] = {};
    Later  out_;
};

class FlipFlop : public Device {
    enum { D, Clock, Q, NotQ, Set, Reset };
public:
    bool grounded() const override { return true; }
    void set(const Part& p) override { volts_ = p.get("volts"), delay_ = p.get("delay"), ohms_ = p.get("ohms"), farads_ = p.get("farads"); }
    void plan(Plan& p) override {
        for (int k = 0; k < 6; ++k) s_[k] = p.slot(k, k);
    }
    void load(Load& c) override {
        for (int k : {static_cast<int>(D), static_cast<int>(Clock), static_cast<int>(Set), static_cast<int>(Reset)}) {
            const double pull = k >= Set ? c.source * volts_ : 0.0;  // left open, /set and /reset are high
            c.f[k] += 1e-7 * (c.v(k) - pull), c.g[s_[k]] += 1e-7;
            c.q[k] += farads_ * c.v(k), c.c[s_[k]] += farads_;
        }
        c.f[Q] += (c.v(Q) - (q_.now ? c.source * volts_ : 0.0)) / ohms_, c.g[s_[Q]] += 1.0 / ohms_;
        c.f[NotQ] += (c.v(NotQ) - (q_.now ? 0.0 : c.source * volts_)) / ohms_, c.g[s_[NotQ]] += 1.0 / ohms_;
    }
    double nextBreak(double) const override { return q_.due(); }
    double crossing(const View& v) override {
        double t = kNever;
        for (int k : {static_cast<int>(Clock), static_cast<int>(Set), static_cast<int>(Reset)}) {
            const double at = threshold(k), s = in_[k] ? -1.0 : 1.0, v0 = s * (v.x0[v.row[k]] - at), v1 = s * (v.x1[v.row[k]] - at);
            if (v1 > 0.0) t = std::min(t, v0 > 0.0 ? v.t0 : v.t0 + (v.t1 - v.t0) * v0 / (v0 - v1));
        }
        return t;
    }
    bool accept(const View& v, const double*) override {
        const bool clock = in_[Clock], data = in_[D];  // D as it was before the edge
        for (int k = 0; k < 6; ++k) in_[k] = v.v(k) > threshold(k);
        bool want = q_.waits ? q_.next : q_.now;
        if (in_[Clock] && !clock) want = data;
        if (!in_[Reset]) want = false;
        if (!in_[Set]) want = true;
        q_.ask(want, v.t1, delay_);
        const bool turns = q_.take(v.t1);
        jumped = 1 + q_.now;
        return turns;
    }
    bool settle(const View& v) override {
        for (int k = 0; k < 6; ++k) in_[k] = v.v(k) > threshold(k);
        const bool was = q_.now;
        if (!in_[Reset]) q_.now = false;
        if (!in_[Set]) q_.now = true;
        return q_.now != was;
    }
    double seen(Seen s) const override { return s == kLevel && q_.now ? 1.0 : 0.0; }
    void   inherit(const Device& d) override {
        const FlipFlop& o = static_cast<const FlipFlop&>(d);
        q_ = o.q_;
        std::copy(o.in_, o.in_ + 6, in_);
    }

private:
    double threshold(int k) const { return volts_ * (in_[k] ? 0.48 : 0.52); }
    int    s_[6] = {};
    double volts_ = 5.0, delay_ = 1e-8, ohms_ = 50.0, farads_ = 0.0;
    bool   in_[6] = {};
    Later  q_;
};

// ---- Power -----------------------------------------------------------------------------------------------------------------
class Regulator : public Device {
    enum { In, Gnd, Out };
public:
    Regulator() { curved = true; }
    void set(const Part& p) override {
        volts_ = p.get("volts"), drop_ = p.get("drop"), amps_ = p.get("amps"), draw_ = p.get("draw"), ohms_ = p.get("ohms"), share_ = 0.01 * p.get("share");
        const double cool = p.get("rise"), inner = std::min(0.3 * cool, 5.0);
        body_.set(inner, cool - inner, 0.02 / inner, 60.0 / cool);
    }
    void plan(Plan& p) override {
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) s_[i][j] = p.slot(i, j);
        back_ = p.pair(Out, In), idle_ = p.pair(In, Gnd), under_ = p.pair(Gnd, Out);
    }
    void load(Load& c) override {
        // It regulates within some hundredths of a volt; outside of them its current does not depend on its output. A round
        // of Newton's method that would jump over this stretch has to stop at its beginning.
        const double head = c.v(In, Out), error = c.v(Gnd) + volts_ - c.v(Out), begins = 2e-4 * amps_ * ohms_;
        const bool   jumps = (was_ > 2.0 * begins && error < 0.0) || (was_ < 0.0 && error > 2.0 * begins);
        was_ = jumps ? begins : error;
        if (jumps) c.limited = true;
        const double want = was_ / ohms_;
        // What the pass transistor can carry with the voltage that is left over it: half of its limit or a little more at the
        // dropout. An npn transistor needs most of that voltage always, a pnp transistor less for less current.
        double       slope = 0.0, s;
        const double most = hot_ ? 0.0 : amps_ * awake(head, drop_ > 0.6 ? 0.7 * drop_ : 0.0, (drop_ > 0.6 ? 1.2 : 1.7) * drop_, slope);
        if (most > 1e-18 * amps_) {  // (no jump that would be felt anywhere)
            const double w = 2e-4 * amps_, a = w * bend(want / w, s), t = a / most;
            double       st;
            const double full = level(t, st), da = st * s / ohms_;                  // by the wanted current
            const double i = most * full + da * (error - was_);
            const double dm = (full - t * st) * amps_ * slope;                      // by the headroom
            // The base current of a pnp pass transistor is lost: it goes on to the middle pin.
            c.f[In] += (1.0 + share_) * i, c.f[Out] -= i, c.f[Gnd] -= share_ * i;
            const double by[3] = {dm, da, -da - dm};  // V(in), V(gnd), V(out)
            for (int j = 0; j < 3; ++j) c.g[s_[In][j]] += (1.0 + share_) * by[j], c.g[s_[Out][j]] -= by[j], c.g[s_[Gnd][j]] -= share_ * by[j];
        }
        const double idle = draw_ * level(c.v(In, Gnd) / 1.5, slope);
        c.current(In, Gnd, idle), c.slope(idle_, draw_ * slope / 1.5);
        double       g;
        const double back = clamp(c.v(Out, In), 5.0, g);  // backwards it is a diode
        c.current(Out, In, back), c.slope(back_, g);
        c.ohmic(back_, Out, In, 1e-9);
        // The resistors inside that measure its output, and the diode of its substrate, which lets the output not go below.
        c.ohmic(under_, Gnd, Out, 1e-6);
        const double below = clamp(c.v(Gnd, Out), 5.0, g);
        c.current(Gnd, Out, below), c.slope(under_, g);
    }
    bool accept(const View& v, const double* amps) override {
        heat_ = v.v(In) * amps[In] + v.v(Gnd) * amps[Gnd] + v.v(Out) * amps[Out];
        body_.warm(std::max(0.0, heat_), v.t1 - v.t0);
        const bool was = hot_;
        hot_ = celsius() > (hot_ ? 150.0 : 165.0);
        if (hot_ && !was) fault = "It switched itself off at 165 \xC2\xB0" "C: it has to turn " + showValue(heat_, "W", 2) + " into heat. It needs a heat sink or a smaller input voltage.";
        return hot_ != was;
    }
    double heat() const override { return heat_; }
    double celsius() const override { return ambient + body_.above(); }
    double seen(Seen s) const override { return s == kLevel && !hot_ ? 1.0 : 0.0; }
    void   inherit(const Device& d) override {
        const Regulator& o = static_cast<const Regulator&>(d);
        body_ = o.body_, hot_ = o.hot_, was_ = o.was_;
    }

private:
    double volts_ = 5.0, drop_ = 2.0, amps_ = 1.5, draw_ = 4e-3, share_ = 0.0, ohms_ = 0.015, heat_ = 0.0;
    double was_ = 0.0;  // V: where the last round was
    bool   hot_ = false;
    int    s_[3][3] = {};
    Quad   back_, idle_, under_;
    Body   body_;
};

// Two half bridges: each joins its output to VM or to GND.
class Bridge : public Device {
    enum { In1, In2, En, Out1, Out2, Vm, Gnd };
public:
    Bridge() { curved = true; }
    void set(const Part& p) override {
        drop_ = 0.5 * p.get("drop"), ohms_ = 0.5 * p.get("ohms"), amps_ = 2.0 * p.get("amps"), high_ = p.get("high"), draw_ = p.get("draw");
        const double cool = p.get("rise"), inner = std::min(0.4 * cool, 8.0);
        body_.set(inner, cool - inner, 0.05 / inner, 60.0 / cool);
    }
    void plan(Plan& p) override {
        for (int k = 0; k < 3; ++k) in_[k] = p.pair(k, Gnd);
        for (int k = 0; k < 2; ++k) up_[k] = p.pair(Vm, Out1 + k), down_[k] = p.pair(Out1 + k, Gnd);
        supply_ = p.pair(Vm, Gnd);
    }
    void load(Load& c) override {
        c.ohmic(in_[0], In1, Gnd, 1e-5), c.ohmic(in_[1], In2, Gnd, 1e-5);
        c.current(En, Gnd, 1e-5 * (c.v(En, Gnd) - 3.0 * c.source)), c.slope(in_[2], 1e-5);  // left open, it is enabled
        double       slope;
        const double idle = draw_ * level(c.v(Vm, Gnd), slope);
        c.current(Vm, Gnd, idle), c.slope(supply_, draw_ * slope);
        const bool on = power_.now && state_[En].now && !hot_;
        for (int k = 0; k < 2; ++k) {
            const int  out = Out1 + k;
            const bool high = state_[k].now;
            pass(c, up_[k], Vm, out, on && high, firm_[k]);
            pass(c, down_[k], out, Gnd, on && !high, firm_[2 + k]);
            // The diodes that catch the motor's current when nothing else carries it.
            double       g;
            const double a = clamp(c.v(out, Vm), 5.0, g);
            c.current(out, Vm, a), c.slope(up_[k], g);
            const double b = clamp(c.v(Gnd, out), 5.0, g);
            c.current(Gnd, out, b), c.slope(down_[k], g);
        }
    }
    double nextBreak(double) const override { return std::min({state_[0].due(), state_[1].due(), state_[2].due(), power_.due()}); }
    double slack() const override { return 2e-9; }  // (it takes 200 ns itself)
    double crossing(const View& v) override {
        double t = power_.waits ? kNever : v.passes(Vm, Gnd, power_.now ? 2.0 : 2.2, !power_.now);
        for (int k = 0; k < 3; ++k) t = std::min(t, v.passes(k, Gnd, high_ + (sees_[k] ? -0.15 : 0.15), !sees_[k]));
        return t;
    }
    bool accept(const View& v, const double* amps) override {
        heat_ = 0.0;
        for (int k = 0; k < 7; ++k) heat_ += v.v(k) * amps[k];
        body_.warm(std::max(0.0, heat_), v.t1 - v.t0);
        look(v);
        power_.ask(v.v(Vm, Gnd) > (power_.now ? 2.0 : 2.2), v.t1, power_.now ? 2e-7 : kWakes);
        bool changed = power_.take(v.t1);
        for (int k = 0; k < 3; ++k) {
            state_[k].ask(sees_[k], v.t1, 2e-7);
            if (state_[k].take(v.t1)) changed = true, jumped = 1 + 2 * k + state_[k].now;
        }
        const bool was = hot_;
        hot_ = celsius() > (hot_ ? 145.0 : 165.0);
        if (hot_ && !was) fault = "It switched itself off at 165 \xC2\xB0" "C: the motor draws more than it can carry for good.";
        return changed || hot_ != was;
    }
    bool settle(const View& v) override {
        look(v);
        const bool on = v.v(Vm, Gnd) > (power_.now ? 2.0 : 2.2);
        bool       changed = std::exchange(power_.now, on) != on;
        power_.waits = false;
        for (int k = 0; k < 3; ++k) changed = std::exchange(state_[k].now, sees_[k]) != sees_[k] || changed, state_[k].waits = false;
        return changed;
    }
    double heat() const override { return heat_; }
    double celsius() const override { return ambient + body_.above(); }
    double seen(Seen s) const override { return s == kLevel && power_.now && state_[En].now ? 1.0 : 0.0; }
    void   inherit(const Device& d) override {
        const Bridge& o = static_cast<const Bridge&>(d);
        for (int k = 0; k < 3; ++k) state_[k] = o.state_[k], sees_[k] = o.sees_[k];
        power_ = o.power_, hot_ = o.hot_, body_ = o.body_;
    }

private:
    void pass(Load& c, const Quad& s, int a, int b, bool on, Firm& firm) const {
        if (!on) {
            c.ohmic(s, a, b, 1e-9);
            return;
        }
        // A resistance with a limit to its current; a bipolar one also keeps a fixed voltage for itself.
        const double v = c.v(a, b);
        double       s1, s2;
        const double w = 0.05, u = drop_ > 0.0 ? w * (bend((v - drop_) / w, s1) - bend((-v - drop_) / w, s2)) : (s1 = 1.0, s2 = 0.0, v);
        double       siemens;
        const double i = firm.amps(c, u, ohms_, amps_, siemens);
        c.current(a, b, i), c.slope(s, siemens * (s1 + s2) + 1e-9);
        c.current(a, b, 1e-9 * v);
    }
    void look(const View& v) {
        for (int k = 0; k < 3; ++k) sees_[k] = v.v(k, Gnd) > high_ + (sees_[k] ? -0.15 : 0.15);
    }
    double drop_ = 0.0, ohms_ = 0.18, amps_ = 1.5, high_ = 1.4, draw_ = 2e-3, heat_ = 0.0;
    bool   hot_ = false, sees_[3] = {};
    Later  state_[3], power_;
    Quad   in_[3], up_[2], down_[2], supply_;
    Firm   firm_[4];
    Body   body_;
};

// ---- An A/D converter that talks SPI ------------------------------------------------------------------------------------------
// The MCP3008: after CS falls it waits for a start bit at DIN, takes the kind of measurement and the channel, samples, and
// shifts the ten bits out at DOUT with the falling edges of the clock.
class Converter : public Device, public Listener {
    enum { Vdd = 8, Ref, Agnd, Clk, Dout, Din, Cs, Dgnd };
public:
    Converter() { curved = true; }
    void set(const Part& p) override { offset_ = p.get("offset"); }
    void join(Hub& hub) override { hub_ = &hub, hub.all.push_back(this); }
    bool ready() const override { return awake_; }
    char speaks() const override { return 'S'; }
    bool chosen() const override { return select_; }
    bool replies() const override { return true; }
    bool answersAt(int pin) const override { return pin == Dout; }
    int  atInput() const override { return data_; }
    int  swaps(int byte, double t) override {  // eight clocks that end here
        const double each = (t - byteAt_) / 8.0;
        for (int k = 7; k >= 0; --k) rises((byte >> k & 1) != 0, t - (static_cast<double>(k) + 0.5) * each), falls();
        byteAt_ = t, turned_ = true;
        return back_;
    }
    void plan(Plan& p) override {
        for (int k = 0; k < 8; ++k) ch_[k] = p.pair(k, Agnd);
        ref_ = p.pair(Ref, Agnd), supply_ = p.pair(Vdd, Dgnd), grounds_ = p.pair(Agnd, Dgnd);
        clk_ = p.pair(Clk, Dgnd), din_ = p.pair(Din, Dgnd), cs_ = p.pair(Cs, Vdd), up_ = p.pair(Vdd, Dout), down_ = p.pair(Dout, Dgnd);
    }
    void load(Load& c) override {
        for (int k = 0; k < 8; ++k) c.ohmic(ch_[k], k, Agnd, 1e-9), c.charge(k, Agnd, 7e-12 * c.v(k, Agnd)), c.capacity(ch_[k], 7e-12);
        c.ohmic(ref_, Ref, Agnd, 1.0 / 25000.0), c.ohmic(grounds_, Agnd, Dgnd, 0.1);
        c.ohmic(clk_, Clk, Dgnd, 1e-9), c.ohmic(din_, Din, Dgnd, 1e-9), c.ohmic(cs_, Cs, Vdd, 1e-6);
        double       slope;
        const double idle = 4e-4 * level(c.v(Vdd, Dgnd), slope);
        c.current(Vdd, Dgnd, idle), c.slope(supply_, 4e-4 * slope);
        const bool on = drives_ && awake_;
        c.ohmic(up_, Vdd, Dout, on && bit_ ? 1.0 / 200.0 : 1e-9);
        c.ohmic(down_, Dout, Dgnd, on && !bit_ ? 1.0 / 200.0 : 1e-9);
    }
    double crossing(const View& v) override {
        const double half = 0.5 * std::max(1.0, v.v(Vdd, Dgnd));
        return std::min(v.passes(Clk, Dgnd, half + (clock_ ? -0.2 : 0.2), !clock_), v.passes(Cs, Dgnd, half + (select_ ? 0.2 : -0.2), select_));
    }
    bool accept(const View& v, const double* amps) override {
        const double vdd = v.v(Vdd, Dgnd), half = 0.5 * std::max(1.0, vdd);
        heat_ = 0.0;
        for (int k = 0; k <= Dgnd; ++k) heat_ += v.v(k) * amps[k];
        awake_ = vdd > 2.5;
        Past& now = past_[newest_ = (newest_ + 1) % kPast];
        for (int k = 0; k < 8; ++k) now.v[k] = v.v(k, Agnd);
        now.t = v.t1, now.ref = v.v(Ref, Agnd);
        const bool wasClock = clock_, wasSelect = select_, drove = drives_, had = bit_, turned = std::exchange(turned_, false);
        data_   = v.v(Din, Dgnd) > half;
        clock_  = v.v(Clk, Dgnd) > half + (clock_ ? -0.2 : 0.2);
        select_ = v.v(Cs, Dgnd) < half + (select_ ? 0.2 : -0.2);
        if (!select_ || !awake_) count_ = -1, drives_ = false, word_ = bits_ = 0;
        else if (!wasSelect) count_ = -1, word_ = bits_ = 0, byteAt_ = v.t1;
        if (select_ && awake_ && clock_ && !wasClock) {
            rises(data_, v.t1);
            if (bits_ % 8 == 0) {
                byteAt_ = v.t1;
                if (hub_) hub_->note(this, v.t1, in_, nullptr, back_, driven_);
            }
        }
        if (select_ && awake_ && !clock_ && wasClock) falls();
        return drives_ != drove || bit_ != had || turned;
    }
    double heat() const override { return heat_; }
    double seen(Seen s) const override { return s == kLevel ? value_ : 0.0; }
    double answered() const override { return told; }
    void   inherit(const Device& d) override {  // (somebody may change the circuit while it talks)
        const Converter& o = static_cast<const Converter&>(d);
        std::copy(o.past_, o.past_ + kPast, past_);
        newest_ = o.newest_, bits_ = o.bits_, in_ = o.in_, back_ = o.back_, driven_ = o.driven_, byteAt_ = o.byteAt_, turned_ = o.turned_, told = o.told;
        awake_ = o.awake_, clock_ = o.clock_, data_ = o.data_, select_ = o.select_, drives_ = o.drives_, bit_ = o.bit_, count_ = o.count_, word_ = o.word_, value_ = o.value_;
    }

private:
    // The clock rises: the computer looks at DOUT, and a bit goes in.
    void rises(bool in, double t) {
        ++bits_, in_ = (in_ << 1 | (in ? 1 : 0)) & 0xff;
        back_ = (back_ << 1 | (drives_ && bit_ ? 1 : 0)) & 0xff, driven_ = (driven_ << 1 | (drives_ ? 1 : 0)) & 0xff;
        if (count_ < 0) {
            if (in) count_ = 0;  // the start bit
        } else if (count_ < 4) {
            word_ = word_ * 2 + (in ? 1 : 0);
            if (++count_ == 4) sample(t);
        } else {
            ++count_;
        }
    }
    // It falls: the next bit is put out. A zero, then ten bits, the highest one first; and if the clock still goes on, all but the lowest one
    // in the other order, and zeros.
    void falls() {
        if (count_ < 5) return;
        const int out = count_ - 6;  // -1: the zero before the first bit
        drives_ = true;
        bit_    = out >= 0 && out < 19 && ((value_ >> std::abs(9 - out)) & 1);
    }
    // Over the wires that is just now. If the bytes were handed over it was a little earlier: between two moments that it remembers.
    void sample(double t) {
        told = t;
        const Past *b = &past_[newest_], *a = b;
        for (int k = 1; k < kPast && b->t > t; ++k) {
            a = &past_[(newest_ + kPast - k) % kPast];
            if (a->t <= t || a->t > b->t) break;
            b = a;
        }
        const double way = a->t < b->t ? std::clamp((t - a->t) / (b->t - a->t), 0.0, 1.0) : 1.0;
        const auto   at  = [&](int k) { return a->v[k] + (b->v[k] - a->v[k]) * way; };
        const int    ch  = word_ & 7;
        const double in = (word_ & 8) != 0 ? at(ch) : at(ch) - at(ch ^ 1), ref = std::max(0.05, a->ref + (b->ref - a->ref) * way);
        value_ = std::clamp(static_cast<int>(std::floor(in / ref * 1024.0 + offset_)), 0, 1023);
    }
    struct Past {
        double t = -1.0, ref = 0.0, v[8] = {};
    };
    static constexpr int kPast = 32;
    Past     past_[kPast];
    int      newest_ = 0, bits_ = 0, in_ = 0, back_ = 0, driven_ = 0;
    double   byteAt_ = 0.0;
    bool     turned_ = false;  // the short cut has changed what it does with DOUT
    Hub*     hub_    = nullptr;
    double   offset_ = 0.0, heat_ = 0.0;
    bool     awake_ = false, clock_ = false, data_ = false, select_ = false, drives_ = false, bit_ = false;
    int      count_ = -1, word_ = 0, value_ = 0;
    Quad     ch_[8], ref_, supply_, grounds_, clk_, din_, cs_, up_, down_;
};

// ---- Things with their own electronics ---------------------------------------------------------------------------------------
class Servo : public Device {
    enum { Signal, Plus, Minus };
public:
    Servo() { curved = true; }
    void set(const Part& p) override { load_ = p.get("load") * 1e-3, stall_ = p.get("stall"), torque_ = p.get("torque") * 1e-3, speed_ = p.get("speed") * kPi / 180.0; }
    void plan(Plan& p) override { s_ = p.pair(Signal, Minus), supply_ = p.pair(Plus, Minus); }
    void load(Load& c) override {
        c.ohmic(s_, Signal, Minus, 1e-5);
        double       slope;
        const double i = draw_ * level(c.v(Plus, Minus) / 1.0, slope);
        c.current(Plus, Minus, i), c.slope(supply_, draw_ * slope);
    }
    double longestStep() const override { return moves_ ? 2e-3 : kNever; }
    double slack() const override { return 1e-8; }  // (a servo turns by a thousandth of a degree)
    double crossing(const View& v) override { return v.passes(Signal, Minus, high_ ? 1.0 : 1.6, !high_); }
    bool   accept(const View& v, const double* amps) override {
        const double volts = v.v(Plus, Minus), dt = v.t1 - v.t0;
        heat_ = v.v(Signal, Minus) * amps[Signal] + volts * amps[Plus];
        const bool was = high_;
        high_ = v.v(Signal, Minus) > (high_ ? 1.0 : 1.6);
        if (high_ && !was) rose_ = v.t1;
        if (!high_ && was) {
            const double pulse = v.t1 - rose_;
            if (pulse > 4e-4 && pulse < 2.7e-3) target_ = std::clamp((pulse - 1.5e-3) / 1e-3, -1.0, 1.0) * kPi / 2.0, told_ = v.t1, knows_ = true;
        }
        // It holds its place as long as pulses come, and as long as it has the strength.
        const bool   on = volts > 3.0 && knows_ && v.t1 - told_ < 0.2;
        const double power = std::clamp(volts / 5.0, 0.0, 1.3), off = target_ - angle_;
        double       want = 0.004;
        const bool   moved = moves_;
        moves_ = on && std::fabs(off) > 0.01;
        if (on) {
            const double strength = torque_ * power, held = std::min(load_, strength);
            if (moves_ && load_ < strength) {
                const double w = speed_ * power * (1.0 - load_ / strength) * std::min(1.0, std::fabs(off) / 0.1), turn = std::min(std::fabs(off), w * dt);
                angle_ += off > 0.0 ? turn : -turn;
                want += stall_ * (0.15 + 0.85 * load_ / strength) * power;
            } else {
                want += stall_ * held / torque_;
            }
        }
        if (std::fabs(want - draw_) > 0.02 * stall_ || moved != moves_) {
            draw_ = want;
            return true;
        }
        return false;
    }
    double heat() const override { return heat_; }
    double seen(Seen s) const override { return s == kAngle ? angle_ : 0.0; }
    void   inherit(const Device& d) override {
        const Servo& o = static_cast<const Servo&>(d);
        angle_ = o.angle_, target_ = o.target_, told_ = o.told_, knows_ = o.knows_, draw_ = o.draw_, moves_ = o.moves_, high_ = o.high_, rose_ = o.rose_;
    }

private:
    double load_ = 0.0, stall_ = 0.65, torque_ = 0.18, speed_ = 9.6, draw_ = 0.004, angle_ = 0.0, target_ = 0.0, rose_ = 0.0, told_ = -1.0, heat_ = 0.0;
    bool   high_ = false, knows_ = false, moves_ = false;
    Quad   s_, supply_;
};

class Ultrasonic : public Device {
    enum { Vcc, Trig, Echo, Gnd };
public:
    Ultrasonic() { curved = true; }
    void set(const Part& p) override { back_ = 2.0 * p.get("metres") / (331.3 + 0.606 * p.get("celsius")); }
    void plan(Plan& p) override { supply_ = p.pair(Vcc, Gnd), trig_ = p.pair(Trig, Gnd), up_ = p.pair(Vcc, Echo), down_ = p.pair(Echo, Gnd); }
    void load(Load& c) override {
        c.ohmic(trig_, Trig, Gnd, 1e-5);
        double       slope;
        const double i = (phase_ == 1 ? 0.015 : 0.003) * level(c.v(Vcc, Gnd), slope);
        c.current(Vcc, Gnd, i), c.slope(supply_, (phase_ == 1 ? 0.015 : 0.003) * slope);
        c.ohmic(up_, Vcc, Echo, phase_ == 2 ? 1.0 / 300.0 : 1e-9);
        c.ohmic(down_, Echo, Gnd, phase_ == 2 ? 1e-9 : 1.0 / 300.0);
    }
    double nextBreak(double) const override { return phase_ > 0 ? due_ : kNever; }
    double slack() const override { return 1e-8; }  // (sound goes a hundredth of a millimetre)
    double crossing(const View& v) override { return v.passes(Trig, Gnd, high_ ? 1.0 : 1.8, !high_); }
    bool   accept(const View& v, const double* amps) override {
        const bool was = high_;
        heat_ = v.v(Vcc) * amps[Vcc] + v.v(Trig) * amps[Trig] + v.v(Echo) * amps[Echo] + v.v(Gnd) * amps[Gnd];
        high_ = v.v(Trig, Gnd) > (high_ ? 1.0 : 1.8);
        if (high_ && !was) rose_ = v.t1;
        if (!high_ && was && phase_ == 0 && v.t1 - rose_ > 9e-6 && v.v(Vcc, Gnd) > 4.0) {
            phase_ = 1, due_ = v.t1 + 2e-4;  // eight swings at 40 kHz
            return true;
        }
        if (phase_ > 0 && v.t1 >= due_) {
            phase_ = phase_ == 1 ? 2 : 0;
            due_   = v.t1 + std::min(back_, 0.038);
            return true;
        }
        return false;
    }
    double heat() const override { return heat_; }
    double seen(Seen s) const override { return s == kSound && phase_ == 1 ? 1.0 : s == kLevel && phase_ == 2 ? 1.0 : 0.0; }
    void   inherit(const Device& d) override {
        const Ultrasonic& o = static_cast<const Ultrasonic&>(d);
        high_ = o.high_, phase_ = o.phase_, rose_ = o.rose_, due_ = o.due_;
    }

private:
    double back_ = 3e-3, rose_ = 0.0, due_ = 0.0, heat_ = 0.0;
    bool   high_ = false;
    int    phase_ = 0;  // 0 waits, 1 sends its chirp, 2 listens
    Quad   supply_, trig_, up_, down_;
};

}  // namespace

std::unique_ptr<Device> makeChip(const Part& p) {
    std::unique_ptr<Device> d;
    switch (p.is) {
        case Is::OpAmp: d = std::make_unique<OpAmp>(); break;
        case Is::Comparator: d = std::make_unique<Comparator>(); break;
        case Is::Timer: d = std::make_unique<Timer>(); break;
        case Is::Regulator: d = std::make_unique<Regulator>(); break;
        case Is::Not: case Is::And: case Is::Or: case Is::Nand: case Is::Nor: case Is::Xor: case Is::Schmitt: d = std::make_unique<Gate>(p); break;
        case Is::FlipFlop: d = std::make_unique<FlipFlop>(); break;
        case Is::Bridge: d = std::make_unique<Bridge>(); break;
        case Is::Adc: d = std::make_unique<Converter>(); break;
        case Is::Servo: d = std::make_unique<Servo>(); break;
        case Is::Ultrasonic: d = std::make_unique<Ultrasonic>(); break;
        default: return nullptr;
    }
    d->set(p);
    return d;
}

}  // namespace ckt
