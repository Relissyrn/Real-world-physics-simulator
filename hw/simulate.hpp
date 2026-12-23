// =============================================================================
//  hw/simulate.hpp  -  runs the hardware on the bench, one time step at a time
// =============================================================================
//  makeRig() makes a Rig of a Bench; step() runs it for one time step of the
//  pendulum and gives the torques on its joints. For each joint it simulates
//
//    the motor     L di/dt = V - R i - Ke w and the torque Ke i, less friction and
//                  what the gears lose; its winding heats up, and its resistance
//                  with it
//    the gears     backlash and a little give, with the motor's inertia behind them
//    the driver    its resistance and voltage drop, its current limits and its heat;
//                  the steps of the PWM; its own current loop, if it has one
//    a stepper     its magnetic field, which pulls the rotor along, until it slips
//    the supply    a battery sags and empties, a mains supply has a limit
//    the computer  its loop's timing: what it works out counts only once it is done
//
//  The motor's speed at the end of each sub-step solves the balance of torques on
//  its rotor then (implicit Euler). That is one equation, increasing in the speed,
//  and is solved to rounding: friction really holds, and any stiffness is stable.
//  The same Rig and State always give the same run, the sensors' noise included.
// =============================================================================
#pragma once

#include "control.hpp"

namespace hw {

inline Rig makeRig(const Bench& b, const dp::Params& pendulum) {
    Rig r = compile(b, pendulum);
    tune(r);
    return r;
}

// ---- Batteries --------------------------------------------------------------------------------------------
// A cell's voltage with nothing drawn from it, at a charge from 0 to 1.
inline double cellVolts(int type, double charge) {
    static const double lithium[11] = {3.27, 3.69, 3.73, 3.77, 3.80, 3.84, 3.87, 3.95, 4.02, 4.11, 4.20};
    static const double nickel[11]  = {1.00, 1.17, 1.22, 1.24, 1.25, 1.26, 1.27, 1.28, 1.30, 1.33, 1.40};
    const double*       v = type == tLipo ? lithium : nickel;
    const double        x = std::clamp(charge, 0.0, 1.0) * 10.0;
    const int           i = std::min(static_cast<int>(x), 9);
    return v[i] + (v[i + 1] - v[i]) * (x - i);
}
inline double openVolts(const Supply& s, double used) {
    if (s.charge <= 0.0) return s.volts;
    return s.volts / (s.type == tLipo ? 3.7 : 1.2) * cellVolts(s.type, 1.0 - used / s.charge);
}

// ---- The motor and its gears ----------------------------------------------------------------------------------
// What feeds the motor: nothing, a voltage, a driver that controls the current, or a stepper's field.
struct Feed {
    enum Kind { Open, Voltage, Current, Field } kind = Open;
    double volts = 0.0;   // V: at the driver's output, or the most it has
    double amps  = 0.0;   // A: asked for ...
    double less  = 0.0, pace = 0.0;  // ... less this many for each rad/s above that speed, if the driver damps
    double pull  = 0.0;   // N m: a stepper's field, a full step away
    double at    = 0.0;   // rad: and where it points
};

// One sub-step: the motor's speed, angle and current; the torque of its gears on the joint, which will be at q and
// turns at w. drawn: the current the driver takes from the supply.
inline double turn(const Axis& a, AxisState& m, const Feed& f, double q, double w, double dt, double supplyVolts, double& drawn) {
    const double R = a.R * (1.0 + 0.00393 * (m.winding - kRoom)) + a.bridge, X = a.L / dt, Z = X + R;
    const double lost = f.kind == Feed::Field ? 0.0 : std::max(0.0, 1.0 - a.Kt / a.Ke);  // of the motor's torque, in the gears
    const double teeth = kStepperPoles * a.N;

    // The current for a speed v (never more for more speed), and its slope.
    auto current = [&](double v, double& slope) {
        slope = 0.0;
        if (f.kind == Feed::Open || f.kind == Feed::Field) return 0.0;
        const double emf = X * m.i - a.Ke * v;
        double       i;
        if (f.kind == Feed::Voltage) {
            const double u = emf + f.volts;
            i              = u > a.drop ? (u - a.drop) / Z : u < -a.drop ? (u + a.drop) / Z : 0.0;
            slope          = i != 0.0 ? -a.Ke / Z : 0.0;
        } else {
            const double most = (emf + f.volts) / Z, least = (emf - f.volts) / Z, asked = f.amps - f.less * (v - f.pace);
            i                 = std::clamp(asked, least, most);
            slope             = i != asked ? -a.Ke / Z : -f.less;
        }
        if (std::fabs(i) > a.peak) {
            i     = std::copysign(a.peak, i);
            slope = 0.0;
        }
        return i;
    };
    // The gears' torque on the joint: none within the play, then a spring and a damper that push but never pull.
    auto gears = [&](double v, double& slope) {
        const double x = m.phi + v * dt - q;
        if (a.gap <= 0.0) {
            slope = a.K * dt + a.D;
            return a.K * x + a.D * (v - w);
        }
        slope             = 0.0;
        const double deep = std::fabs(x) - a.gap;
        if (deep <= 0.0) return 0.0;
        const double side = x > 0.0 ? 1.0 : -1.0, soft = 0.1 * a.gap, closing = side * (v - w), k = std::min(1.0, deep / soft);
        const double push = a.K * deep + a.D * k * closing;
        if (push <= 0.0) return 0.0;
        slope = a.K * dt + a.D * k + (k < 1.0 ? a.D / soft * dt * closing : 0.0);
        return side * push;
    };
    // The balance of torques on the rotor at the speed v, turning the way `way` (0: held), without its constant friction.
    auto balance = [&](double v, double way, double& slope) {
        double       di, dg;
        const double i = current(v, di), g = gears(v, dg), phi = m.phi + v * dt;
        double       sum = a.J * (v - m.v) / dt - a.Ke * (i - way * lost * std::fabs(i)) + g;
        slope            = a.J / dt - a.Ke * di * (1.0 - way * lost * (i < 0.0 ? -1.0 : 1.0)) + dg;
        if (f.kind == Feed::Field) {
            sum += f.pull * std::sin(teeth * (phi - f.at));
            slope += f.pull * teeth * dt * std::cos(teeth * (phi - f.at));
        }
        if (phi > a.high || phi < a.low) {  // a servo's stop
            sum += a.K * (phi - (phi > a.high ? a.high : a.low));
            slope += a.K * dt;
        }
        return sum;
    };

    double       slope, v = 0.0;
    const double still = balance(0.0, 0.0, slope), at0 = current(0.0, slope);
    if (std::fabs(still) > a.friction + lost * a.Ke * std::fabs(at0)) {
        const double way = still < 0.0 ? 1.0 : -1.0;
        double       lo = 0.0, hi = 1e300, u = std::max(way * m.v, 0.0);
        for (int k = 0; k < 80; ++k) {
            const double e = way * balance(way * u, way, slope) + a.friction;
            (e > 0.0 ? hi : lo) = u;
            double next         = u - e / slope;
            if (!(next > lo && next < hi)) next = hi < 1e299 ? 0.5 * (lo + hi) : 2.0 * u + 1.0;
            const bool done = std::fabs(next - u) <= 1e-13 * (1.0 + u);
            u               = next;
            if (done) break;
        }
        v = way * u;
    }
    const double i = current(v, slope), torque = gears(v, slope);
    double       volts = 0.0;  // at the driver's output
    if (f.kind == Feed::Voltage) volts = f.volts;
    else if (f.kind == Feed::Current) volts = Z * i - X * m.i + a.Ke * v;
    drawn = supplyVolts > 0.0 ? volts * i / supplyVolts : 0.0;
    m.i   = i;
    m.v   = v;
    m.phi += v * dt;
    return torque;
}

// ---- One time step ------------------------------------------------------------------------------------------------
// Puts a joint's motor where the joint is, and the program with it.
inline void seat(const Axis& a, AxisState& m, double joint, double speed, double arm) {
    const double centre = a.limited() ? 0.5 * (a.low + a.high) : 0.0;
    m.turn              = a.limited() ? joint - centre - wrapped(joint - centre) : 0.0;
    const double q      = joint - m.turn;
    m.phi               = std::clamp(q, a.low, a.high);
    m.v                 = speed;
    m.i = m.sum = m.accel = m.fieldRate = m.swing = m.asked = m.damping = m.sentDamping = 0.0;
    m.field                               = m.phi;
    m.command = m.sent = m.pulse = a.control == kPosition ? m.phi : 0.0;
    m.seen                       = a.sense == kSenseArm ? arm : q;
    m.angle = m.ref = m.mid = q;
    m.speed                 = speed;
    m.refSpeed = m.midSpeed = m.refAccel = m.midAccel = 0.0;
    m.fresh                                           = false;
}

// After a change on the bench the run goes on with the rig as it is now. What is still there stays as warm and as full as
// it was; a new part is cold and fresh; a motor whose angle now counts another way is put where its joint is.
inline void carryOver(const Rig& was, const Rig& now, State& s) {
    const State old = s;
    for (int i = 0; i < kSupplies; ++i) {
        s.volts[i] = s.amps[i] = s.used[i] = 0.0;
        for (int k = 0; k < was.supplies && i < now.supplies; ++k) {
            if (was.supply[k].part != now.supply[i].part || was.supply[k].item != now.supply[i].item) continue;
            s.volts[i] = old.volts[k];
            s.amps[i]  = old.amps[k];
            s.used[i]  = std::min(old.used[k], now.supply[i].charge > 0.0 ? now.supply[i].charge : 0.0);
        }
    }
    for (int j = 0; j < 2; ++j) {
        const Axis &a = was.axis[j], &c = now.axis[j];
        AxisState&  m = s.a[j];
        if (a.part != c.part || a.item != c.item) {
            m = AxisState{};
            continue;
        }
        if (a.driver != c.driver || a.box != c.box) {
            m.load    = 0.0;
            m.tripped = false;
        }
        if (a.sense != c.sense || a.control != c.control || a.low != c.low || a.high != c.high) m.fresh = true;
    }
    if (was.computer != now.computer || was.computerItem != now.computerItem) {  // it starts the program
        s.on = s.sending = false;
        s.mode           = -1;
    }
}

// The torques of the motors on the joints for the step from t to t + kTimeStep, from the pendulum's state x at t.
inline dp::Drive step(const Rig& r, State& s, const dp::State& x, double t) {
    const double h = kTimeStep, dt = h / kSubsteps;
    const double joint[2] = {x.th1, x.th2 - x.th1}, speed[2] = {x.w1, x.w2 - x.w1}, arm[2] = {x.th1, x.th2};
    for (int j = 0; j < 2; ++j) {
        AxisState& m = s.a[j];
        if (m.fresh) {
            seat(r.axis[j], m, joint[j], speed[j], arm[j]);
            s.mode = -1;  // the program starts again from here
            s.next = s.schedule = t;
            s.last              = t - r.loop;
        }
        // The sensor's filter.
        const Axis&  a    = r.axis[j];
        const double real = a.sense == kSenseArm ? arm[j] : joint[j] - m.turn;
        m.seen            = a.lag > 0.0 ? m.seen + (real - m.seen) * (1.0 - std::exp(-h / a.lag)) : real;
    }
    for (int i = 0; i < r.supplies; ++i)
        if (s.volts[i] <= 0.0) s.volts[i] = openVolts(r.supply[i], s.used[i]);

    // ---- The computer: a round starts when its time comes, and its results count once it is through.
    if (r.computer < 0) {
        s.on = false;
    } else {
        if (r.computerSupply >= 0 && s.volts[r.computerSupply] < 0.92 * r.computerMin) {  // its voltage broke down: it starts again
            if (t >= s.bootUntil) ++s.boots;
            s.bootUntil = t + (r.system ? 12.0 : 1.2);
            s.on = s.sending = false;
            s.mode           = -1;
        }
        if (t + 0.5 * h >= s.bootUntil && t + 0.5 * h >= s.next) {
            controlRound(r, s, t, std::max(t - s.last, 0.5 * h));
            s.last    = t;
            s.apply   = t + r.busy;
            s.sending = true;
            s.schedule += r.loop;
            if (s.schedule < t) s.schedule = t + r.loop;
            const double late = r.jitter > 0.0 ? std::min(-std::log(1.0 - uniform(s.noise)) * r.jitter, 20.0 * r.jitter) : 0.0;
            s.next            = s.schedule + late;
        }
        if (s.sending && t + 0.5 * h >= s.apply) {
            s.sending = false;
            s.on      = r.program.mode != mOff;
            for (int j = 0; j < 2; ++j) {
                AxisState& m = s.a[j];
                m.command    = m.sent;
                m.damping    = m.sentDamping;
                m.pace       = m.sentPace;
                if (r.axis[j].type == tStepper) m.fieldRate = std::fabs(m.command - m.field) / std::max(r.loop, h);
            }
        }
    }

    // ---- The motors.
    double torque[2] = {}, draw[kSupplies] = {};
    for (int j = 0; j < 2; ++j) {
        const Axis& a = r.axis[j];
        AxisState&  m = s.a[j];
        if (!a.mounted) continue;
        const double full = a.supply >= 0 ? s.volts[a.supply] : 0.0;
        const bool   live = s.on && a.driven && !m.burnt && !m.tripped;
        Feed         feed;
        double       phase = 0.0;  // A: a stepper's, in each winding
        if (a.type == tHobby && live && t + 0.5 * h >= m.nextPulse) {
            m.pulse     = m.command;
            m.nextPulse = std::max(m.nextPulse, t - a.refresh) + a.refresh;
        }
        if (live && a.type == tStepper) {
            // The driver steps the field towards where it is to be; the current it gets into the windings falls with speed.
            const double left = m.command - m.field, go = m.fieldRate * h, was = m.field;
            m.field += std::clamp(left, -go, go);
            const double tick = 2.0 * kPi / (4.0 * kStepperPoles * a.N * a.micro);
            const double rate = std::fabs(m.field - was) / h, X = kStepperPoles * a.N * rate * a.L;
            phase     = std::min(std::min(a.own, std::min(a.steady, a.peak)),
                                 std::max(0.0, full - a.Ke * rate) / std::sqrt((a.R + a.bridge) * (a.R + a.bridge) + X * X));
            feed.kind = Feed::Field;
            feed.pull = std::sqrt(2.0) * a.Kt * phase;
            feed.at   = tick * std::round(m.field / tick);  // (in microsteps)
        } else if (live && a.control == kPosition) {  // a servo's own loop
            const double goal = a.type == tHobby ? m.pulse : m.command, q = joint[j] - m.turn;
            const double away = std::fabs(goal - q) > a.dead ? goal - q : 0.0;
            feed.kind         = Feed::Voltage;
            feed.volts        = std::clamp(a.servoP * away - a.servoD * m.v, -1.0, 1.0) * full;
        } else if (live && a.control == kVoltage) {
            feed.kind  = Feed::Voltage;
            feed.volts = m.command * full;
        } else if (live && a.control == kCurrent) {
            feed.kind  = Feed::Current;
            feed.volts = std::max(0.0, full - a.drop);
            feed.amps  = m.command;
            feed.less  = m.damping / a.Kt;
            feed.pace  = m.pace;
        }
        double sum = 0.0, drawn = 0.0, volts = 0.0;
        for (int k = 0; k < kSubsteps; ++k) {
            double one = 0.0;
            sum += turn(a, m, feed, joint[j] - m.turn + speed[j] * dt * (k + 1), speed[j], dt, full, one);
            drawn += one / kSubsteps;
        }
        torque[j]    = sum / kSubsteps;
        double heat  = m.i * m.i * a.R * (1.0 + 0.00393 * (m.winding - kRoom)), amps = m.i;
        if (a.type == tStepper) {
            amps  = phase;
            heat  = 2.0 * phase * phase * a.R * (1.0 + 0.00393 * (m.winding - kRoom));
            drawn = full > 0.0 ? (heat + 2.0 * phase * phase * a.bridge + std::max(0.0, torque[j] * m.v)) / full : 0.0;
            volts = full;
        } else {
            volts = m.i * (a.R + a.bridge) + a.Ke * m.v;
        }
        if (a.supply >= 0) draw[a.supply] += drawn;

        // Heat: the winding warms the housing, the housing the air; the driver's chip follows the square of its current.
        const double out = (m.winding - m.housing) / a.toHousing;
        m.winding += h / a.windingHeat * (heat - out);
        m.housing += h / a.housingHeat * (out - (m.housing - kRoom) / a.toAir);
        if (m.winding > a.hottest + 40.0) m.burnt = true;
        m.load += ((amps / a.steady) * (amps / a.steady) - m.load) * h / 5.0;
        if (m.load > 1.6) m.tripped = true;
        else if (m.load < 0.8) m.tripped = false;

        const double k = h / 0.01;
        m.torque += (torque[j] - m.torque) * k;
        m.volts += (volts - m.volts) * k;
        m.amps += (amps - m.amps) * k;
    }

    // ---- The supplies, each with a capacitor of 2 mF that smooths its voltage.
    if (r.computerSupply >= 0) draw[r.computerSupply] += r.computerWatts / std::max(1.0, s.volts[r.computerSupply]);
    for (int i = 0; i < r.supplies; ++i) {
        const Supply& p    = r.supply[i];
        const double  open = openVolts(p, s.used[i]), C = 0.002, ohms = std::max(p.ohms, 1e-3);
        double        v = (s.volts[i] + h / C * (open / ohms - draw[i])) / (1.0 + h / (C * ohms)), amps = (open - v) / ohms;
        if (p.charge <= 0.0) {
            if (amps > p.amps) v = std::max(0.05 * open, s.volts[i] + h / C * (p.amps - draw[i])), amps = p.amps;
            if (amps < 0.0) v = std::min(1.1 * open, s.volts[i] - h / C * draw[i]), amps = 0.0;  // (it takes nothing back)
        }
        s.volts[i] = v;
        s.amps[i] += (amps - s.amps[i]) * h / 0.01;
        s.used[i] += amps * h;
        s.joules += std::max(0.0, amps) * v * h;
    }
    return {torque[0], torque[1]};
}

}  // namespace hw
