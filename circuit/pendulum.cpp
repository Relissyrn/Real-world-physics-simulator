// =============================================================================
//  circuit/pendulum.cpp  -  a double pendulum with two motors and two angle sensors
// =============================================================================
//  The same pendulum as in the simulator (pendulum_physics.hpp), here as something
//  that a computer has to move with real electronics. Each motor has its winding,
//  with resistance and inductance: its current makes the torque, and the turning
//  arm makes a voltage against it. The angles are read from two AS5048A, magnetic
//  sensors that answer over SPI in words of 16 bits: the upper one measures the
//  upper arm against the stand, the lower one the lower arm against the upper one.
//
//  The arms go on in steps of their own, a fraction of a millisecond long, with the
//  mean current of that time. They are slow beside a motor's current: between two
//  steps their speed is taken to change evenly.
// =============================================================================
#include "../pendulum_physics.hpp"
#include "kit.hpp"
#include "winding.hpp"

#include <cstdio>

namespace ckt {

namespace {

class Pendulum : public Kit {
public:
    explicit Pendulum(const Part& p) : Kit(p, 2.9, 5.7), motor_(p.kind().pin("M1+")) {
        sck_ = in(p, "SCK"), mosi_ = in(p, "MOSI"), cs_[0] = in(p, "CS1", 0.6, 0.4, 1e5), cs_[1] = in(p, "CS2", 0.6, 0.4, 1e5), miso_ = out(p, "MISO", 60.0);
        s_.th1 = p.get("from1") * kDegree, s_.th2 = p.get("from2") * kDegree;
    }
    void set(const Part& p) override {
        dp::Params m;
        for (int k = 0; k < 2; ++k) {
            m.arm[k].length  = p.get(k ? "length2" : "length1");
            m.arm[k].bobMass = p.get(k ? "ball2" : "ball1");
            m.arm[k].rodMass = p.get(k ? "rod2" : "rod1");
        }
        m.jointFriction = p.get("friction"), m.airDensity = dp::kSeaLevelAirDensity;
        dp::applyRealMaterials(m);
        model_.set(m);
        turns_ = p.get("torque"), dry_ = p.get("dry"), ohms_ = p.get("ohms");
        for (Winding& w : coil_) w.ohms = ohms_, w.henries = p.get("henries"), w.iron = 0.002 / ohms_, w.farads = 1e-9;
        for (Body& b : body_) b.set(0.5, 1.0, 60.0, 900.0);  // (a motor of a kilogram or so)
    }
    int     unknowns() const override { return 2; }
    Unknown unknown(int) const override { return {1e-5, true}; }
    int     side(int pin) const override { return pin < motor_ ? 0 : 1 + (pin - motor_) / 2; }
    void    plan(Plan& p) override {
        Kit::plan(p);
        for (int k = 0; k < 2; ++k) coil_[k].plan(p, motor_ + 2 * k, motor_ + 2 * k + 1, pins + k);
    }
    double longestStep() const override { return 1e-3; }
    bool   accept(const View& v, const double* amps) override {
        const bool jump = Kit::accept(v, amps);
        if (now_ < 0.0) now_ = v.t0;
        double lost = 0.0;
        for (int k = 0; k < 2; ++k) {
            const int    r = v.row[pins + k], a = motor_ + 2 * k;
            const double i = v.x1[r], u = v.v(a, a + 1);
            charge_[k] += 0.5 * ((v.x0[r] + v.xm[r]) * (v.tm - v.t0) + (v.xm[r] + i) * (v.t1 - v.tm));
            const double copper = coil_[k].heat(u, turns_ * speed(k, v.t1), i);
            body_[k].warm(copper, v.t1 - v.t0);
            lost += copper - u * i, amps_[k] = i;
        }
        if (v.t1 - now_ >= kBeat) swing(v.t1);
        heat_ += lost + rubs_;  // (what the motors turn into heat instead of what they are given)
        for (int k = 0; k < 2 && !burnt; ++k)
            if (ambient + body_[k].above() > kMotorEnd) {
                burn(std::string("The motor ") + (k ? "between its arms" : "at its stand") + " burnt out at 180 \xC2\xB0" "C: it had to hold too much for too long.");
                for (Winding& w : coil_) w.ohms = 1e10;
                return true;
            }
        return jump;
    }
    double stored(const double* x) const override {
        double all = Kit::stored(x) + dp::energy(model_, s_).total();
        for (int k = 0; k < 2; ++k) all += coil_[k].stored(x[motor_ + 2 * k] - x[motor_ + 2 * k + 1], turns_ * speed(k, now_), x[pins + k]);
        return all;
    }
    double celsius() const override { return ambient + std::max(body_[0].above(), body_[1].above()); }
    double seen(Seen s) const override {
        switch (s) {
            case kAngle: return s_.th1;
            case kAngle2: return s_.th2;
            case kSpeed1: return s_.w1;
            case kSpeed2: return s_.w2;
            case kTorque1: return turns_ * amps_[0];
            case kTorque2: return turns_ * amps_[1];
            case kUpright: return stood_ < 0.0 ? 0.0 : now_ - stood_;
            default: return Kit::seen(s);
        }
    }
    void hold(int what, double x, double y) override {
        const double step = (model_.params().arm[0].length + model_.params().arm[1].length) / kReach;
        hand_ = std::clamp(what, 0, 2), handX_ = x * step, handY_ = -y * step;
    }
    void inherit(const Device& d) override {
        Kit::inherit(d);
        const Pendulum& o = static_cast<const Pendulum&>(d);
        s_ = o.s_, gain1_ = o.gain1_, gain2_ = o.gain2_, now_ = o.now_, stood_ = o.stood_, noise_ = o.noise_;
        for (int k = 0; k < 2; ++k) body_[k] = o.body_[k], eye_[k] = o.eye_[k], charge_[k] = o.charge_[k];
    }

    // ---- What a computer hears from it
    char   speaks() const override { return 'S'; }
    bool   chosen() const override { return !high(cs_[0]) || !high(cs_[1]); }
    bool   replies() const override { return true; }
    bool   answersAt(int pin) const override { return pin == outs_[static_cast<size_t>(miso_)].pin; }
    int    atInput() const override { return high(mosi_); }
    int    swaps(int byte, double t) override {  // eight clocks that end here
        (void)t;
        Eye&      e    = eye();
        const int back = e.word >> 8 & 0xff;
        e.word = (e.word << 8 | byte) & 0xffff, e.bits += 8;
        return back;
    }
    std::string puzzled() const override {
        return eye_[0].wrong + eye_[1].wrong > 3 ? "It gets words that it cannot make sense of: it wants SPI in mode 1, and 16 bits while a chip select is low, the first of them for even parity." : "";
    }

private:
    static constexpr double kDegree = 0.017453292519943295, kBeat = 2e-4;
    void   wakes(double, bool) override { eye_[0] = eye_[1] = Eye{}, put(miso_, Open); }
    double draws() const override { return 0.03; }
    void   more(Load& c) override {
        for (int k = 0; k < 2; ++k) coil_[k].load(c, motor_ + 2 * k, motor_ + 2 * k + 1, pins + k, coil_[k].ohms, turns_ * speed(k, c.t));
    }

    // ---- The arms
    // How fast a motor turns, at a moment not far from the last step of the arms.
    double speed(int motor, double t) const {
        const double dt = now_ < 0.0 ? 0.0 : std::clamp(t - now_, 0.0, 2e-3), w1 = s_.w1 + gain1_ * dt;
        return motor ? s_.w2 + gain2_ * dt - w1 : w1;
    }
    void swing(double to) {
        const double h = to - now_;
        double       flat, push[2] = {};
        const double turn1 = s_.w1, turn2 = s_.w2 - s_.w1, rub1 = dry_ * level(turn1 / 0.05, flat), rub2 = dry_ * level(turn2 / 0.05, flat);
        if (hand_) {  // a spring from the ball to the hand, about as stiff as an arm
            const dp::Kinematics k    = dp::kinematics(model_, s_);
            const dp::Vec2 &     at   = hand_ == 1 ? k.joint : k.tip, &goes = hand_ == 1 ? k.jointVel : k.tipVel;
            const double         mass = model_.inertia(0).m + model_.inertia(1).m, w = 12.0 / std::sqrt(model_.params().arm[0].length);
            double               fx = mass * w * (w * (handX_ - at.x) - 1.2 * goes.x), fy = mass * w * (w * (handY_ - at.y) - 1.2 * goes.y);
            const double         size = std::hypot(fx, fy), most = 6.0 * mass * dp::kEarthGravity;
            if (size > most) fx *= most / size, fy *= most / size;
            push[0] = model_.params().arm[0].length * (fx * std::cos(s_.th1) + fy * std::sin(s_.th1));
            push[1] = hand_ == 2 ? model_.params().arm[1].length * (fx * std::cos(s_.th2) + fy * std::sin(s_.th2)) : 0.0;
        }
        model_.setDrive({turns_ * charge_[0] / h - rub1 + push[0] + push[1], turns_ * charge_[1] / h - rub2 + push[1]});
        const dp::State was = s_;
        dp::step(model_, s_, h, dp::Integrator::RK4);
        if (!dp::isFinite(s_)) s_ = was, s_.w1 = s_.w2 = 0.0;
        gain1_ = (s_.w1 - was.w1) / h, gain2_ = (s_.w2 - was.w2) / h;
        rubs_ = rub1 * turn1 + rub2 * turn2 + (s_.dissipated - was.dissipated) / h - push[0] * turn1 - push[1] * was.w2;  // (what the hand does counts as heat that comes back)
        charge_[0] = charge_[1] = 0.0, now_ = to;
        const bool up = std::cos(s_.th1) < -0.985 && std::cos(s_.th2) < -0.985;  // 10 degrees
        stood_ = !up ? -1.0 : stood_ < 0.0 ? to : stood_;
    }

    // ---- The two AS5048A
    struct Eye {
        int  word = 0, bits = 0;            // its shift register, and how many have gone through it since its chip select went down
        int  errors = 0, wrong = 0, zero = 0, writes = -1;
        bool flag = false;
    };
    Eye& eye() { return eye_[high(cs_[0]) ? 1 : 0]; }
    void changed(int input, bool up, double t) override {
        for (int k = 0; k < 2; ++k) {
            if (input != cs_[k]) continue;
            Eye& e = eye_[k];
            if (up && e.bits) obey(e, k, t);  // what is in its register when the chip select rises counts
            e.bits = 0;
            put(miso_, Open);
        }
        if (input != sck_ || !chosen()) return;
        Eye& e = eye();
        if (up) {  // the next bit comes out as the clock rises (mode 1) ...
            put(miso_, (e.word >> 15 & 1) ? High : Low);
            back_ = (back_ << 1 | (e.word >> 15 & 1)) & 0xff;
        } else {   // ... and one goes in as it falls
            e.word = (e.word << 1 | (high(mosi_) ? 1 : 0)) & 0xffff;
            if (++e.bits % 8 == 0 && hub_) hub_->note(this, t, e.word & 0xff, nullptr, back_, 0xff);
        }
    }
    static bool odd(int word) {
        for (int k = 8; k; k >>= 1) word ^= word >> k;
        return (word & 1) != 0;
    }
    void obey(Eye& e, int which, double t) {
        const int word = e.word, address = word & 0x3fff;
        int       data = 0;
        const int bad  = e.bits % 16 ? 1 : odd(word) ? 4 : 0;
        e.wrong        = bad ? e.wrong + 1 : 0;
        if (bad) {
            e.errors |= bad, e.flag = true, e.writes = -1;
        } else if (e.writes >= 0) {  // the second word of a write: what it is to become
            if (e.writes == 0x16) e.zero = (e.zero & 0x3f) | (word & 0xff) << 6;
            if (e.writes == 0x17) e.zero = (e.zero & 0x3fc0) | (word & 0x3f);
            data = word & 0x3fff, e.writes = -1;
        } else if (word & 0x4000) {
            switch (address) {
                case 0x0000: case 0x0003: break;
                case 0x0001: data = std::exchange(e.errors, 0), e.flag = false; break;
                case 0x0016: data = e.zero >> 6; break;
                case 0x0017: data = e.zero & 0x3f; break;
                case 0x3ffd: data = 0x100 | 128; break;  // it has started, and its magnet is as strong as it should be
                case 0x3ffe: data = 5200; break;
                case 0x3fff: data = angle(e, which, t), told = t; break;
                default: e.errors |= 2, e.flag = true; break;
            }
        } else if (address) {
            e.writes = address;
        }
        e.word = data | (e.flag ? 0x4000 : 0);
        if (odd(e.word)) e.word |= 0x8000;
    }
    int angle(const Eye& e, int which, double t) {
        const double dt = now_ < 0.0 ? 0.0 : std::clamp(t - now_, -2e-3, 2e-3), a = which ? s_.th2 - s_.th1 + (s_.w2 - s_.w1) * dt : s_.th1 + s_.w1 * dt;
        return (static_cast<int>(std::floor(a / (2.0 * kPi) * 16384.0 + 2.0 * noise_.next())) - e.zero) & 0x3fff;
    }

    int       motor_, sck_ = 0, mosi_ = 0, miso_ = 0, cs_[2] = {}, back_ = 0, hand_ = 0;
    dp::Model model_;
    dp::State s_;
    double    gain1_ = 0.0, gain2_ = 0.0, now_ = -1.0, stood_ = -1.0, charge_[2] = {}, amps_[2] = {}, handX_ = 0.0, handY_ = 0.0;
    double    turns_ = 1.0, dry_ = 0.0, ohms_ = 1.0, rubs_ = 0.0;  // turns_: N m for each ampere, and volts for each rad/s
    Winding   coil_[2];
    Body      body_[2];
    Eye       eye_[2];
    Noisy     noise_;
};

}  // namespace

std::unique_ptr<Device> makePendulum(const Part& p) { return std::make_unique<Pendulum>(p); }

}  // namespace ckt
