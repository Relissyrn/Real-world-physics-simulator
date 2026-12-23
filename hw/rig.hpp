// =============================================================================
//  hw/rig.hpp  -  the bench in numbers: what its motors, drivers and computer do
// =============================================================================
//  compile() turns a Bench into a Rig: plain numbers the simulation (simulate.hpp)
//  and the computer's program (control.hpp) work with. For each joint an Axis, from
//  the power supply to the shaft, with everything counted at the output shaft: a
//  motor behind a gear ratio N turns with 1/N of its speed, N times its torque and
//  N^2 times its rotor's inertia.
//
//  The motor's constants come from the numbers on its data sheet:
//    R  = V / I_stall                    (or as given)
//    Kt = T_stall / (I_stall - I_0)      torque for each amp
//    Ke = (V - I_0 R) / w_0              volts for each rad/s
//    friction Kt I_0; and gears that lose the share 1 - Kt / Ke of the torque,
//    which is what makes Kt smaller than Ke (without losses the two are equal)
//
//  The control loop's time comes from what it does: reading the sensors over their
//  bus, the sums of the program at what they cost this processor, and telling the
//  drivers. It cannot run faster than that.
// =============================================================================
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "bench.hpp"

namespace hw {

using dp::kPi;
constexpr double kDeg          = kPi / 180.0;
constexpr double kRpm          = 2.0 * kPi / 60.0;  // rad/s
constexpr double kTimeStep     = 0.00025;           // s: the pendulum's step while hardware drives it
constexpr int    kSubsteps     = 2;                 // of the motors in each
constexpr double kRoom         = 25.0;              // deg C
constexpr int    kSupplies     = 4;                 // that a rig can use
constexpr double kStepperPoles = 50.0;              // pole pairs: 200 full steps a turn

// Where the computer has a joint's angle from.
enum Sense {
    kSenseNone,
    kSenseMotor,  // the encoder of the motor: on its side of the gears
    kSenseJoint,  // a sensor on the joint, or a servo's own on its output shaft
    kSenseArm     // an IMU on the arm: its angle from the vertical
};

struct Gains {
    double kp = 0.0, ki = 0.0, kd = 0.0;  // N m/rad, N m/(rad s), N m s/rad
};

struct Axis {
    bool    mounted = false;     // there is a motor or servo on the joint
    bool    powered = false;     // its electronics have a supply that suits them
    bool    driven  = false;     // ... and the computer tells them what to do
    int     part = -1, item = -1, driver = -1, box = -1, sensorPart = -1;  // ids on the bench (item, and the driver's box: in the catalogue)
    int     type = tNone, supply = -1;
    Control control = kNoControl;
    // the motor
    double  R = 1.0, L = 1e-3, Ke = 0.1, Kt = 0.1, friction = 0.0, J = 1e-6, N = 1.0;
    double  own = 1.0;                 // A: at the peak torque of its data sheet (a stepper: its rated current)
    double  toHousing = 1.0, toAir = 5.0, windingHeat = 5.0, housingHeat = 50.0, hottest = 100.0;  // K/W, J/K, deg C
    // the gears
    double  gap = 0.0;                 // rad: half the backlash
    double  K = 100.0, D = 0.1;        // N m/rad, N m s/rad: their give and its damping
    double  low = -1e9, high = 1e9;    // rad: a servo's stops
    // the driver, or the servo's electronics
    double  bridge = 0.0, drop = 0.0;  // ohm, V: lost in it
    double  peak = 1.0, steady = 1e9;  // A: the most it lets through; what it carries without end
    double  micro = 16.0;              // a stepper driver's microsteps
    double  dead = 0.0, refresh = 0.0; // rad; s between a hobby servo's pulses
    double  servoP = 0.0, servoD = 0.0;  // a servo's own loop: share of its voltage for each rad, and rad/s
    double  levels = 255.0;            // PWM steps of the computer
    bool    damps = false;             // it takes a damping along with the torque, and sees to that itself, at once
    // what the program may ask for
    double  torque = 0.0, speed = 0.0;  // N m, rad/s: the most
    // how the computer knows its angle
    int     sense = kSenseNone;
    double  count = 0.0;               // rad: a step of the reading (0: none)
    double  noise = 0.0, error = 0.0, lag = 0.0;  // rad, rad, s

    bool limited() const { return high < 1e8; }
    bool torqueLike() const { return driven && (control == kVoltage || control == kCurrent); }  // it can be asked for a torque
    bool placed() const { return driven && control == kPosition; }                              // it is told where to go
};

struct Supply {
    int    part = -1, item = -1, type = tMains;  // (item: in the catalogue)
    double volts = 0.0, ohms = 0.0, amps = 1.0, charge = 0.0;  // V, ohm, A, C (0: from the mains)
};

// What the program knows of the pendulum: M(theta) with the motors' rotors behind their gears, and gravity's torques.
struct Plant {
    double M11 = 1.0, M12 = 0.0, M22 = 1.0;  // kg m^2, of the arms alone (M12 times the cosine of their difference)
    double r1 = 0.0, r2 = 0.0;               // kg m^2: the rotors
    double G1 = 0.0, G2 = 0.0;               // N m: gravity turns an arm by -G sin(theta)
};

struct Rig {
    Axis    axis[2];
    Supply  supply[kSupplies];
    int     supplies = 0;
    int     computer = -1, computerItem = -1, computerSupply = -1;
    bool    system = false;                           // it runs Linux
    double  computerWatts = 0.0, computerMin = 0.0;
    double  wanted = 0.001, loop = 0.001, busy = 0.0, jitter = 0.0;  // s: a round as asked for, as it runs; its work; how late it may be
    double  reads = 0.0, sums = 0.0, writes = 0.0;                   // s: what the work is
    double  pulses = 0.0;                                            // the share of its time that counting encoder pulses takes
    Program program;
    Plant   plant;
    double  elbowMass = 0.0;                          // kg
    // from tune() (control.hpp)
    Gains   gain[2];
    double  bandwidth = 10.0;                         // rad/s: how quick the loop can be, for its delays
    double  push[2] = {};                             // rad/s^2: how the program speeds a joint up
    bool    canBalance = false;                       // upright: torques -K x, x = (angles from upright, speeds), while x'P x <= reach
    double  gain4[2][4] = {}, cost[4][4] = {}, reach = 0.0;
    double  lead[4] = {};                             // the same as how it speeds arm 1 up: rad/s^2 for each part of x

    bool runs(int joint) const { return axis[joint].driven; }
};

// ---- What changes while it runs -----------------------------------------------------------------------
struct AxisState {
    // the hardware
    double i = 0.0, phi = 0.0, v = 0.0;    // A; the motor's side of the gears: rad, rad/s
    double turn = 0.0;                     // rad: whole turns between the joint's angle and the servo's
    double winding = kRoom, housing = kRoom, load = 0.0;  // deg C; the driver's heat (1: at its continuous current)
    double command = 0.0, sent = 0.0;      // in force, and on its way: a share of the voltage, A, or rad
    double damping = 0.0, sentDamping = 0.0, pace = 0.0, sentPace = 0.0;  // with them: N m s/rad, about a speed (rad/s)
    double pulse = 0.0, nextPulse = 0.0;   // a hobby servo's last pulse (rad), and when the next one comes
    double field = 0.0, fieldRate = 0.0;   // where a stepper's field points (rad), and how fast it turns
    double seen = 0.0;                     // rad: behind the sensor's lag
    bool   tripped = false, burnt = false, fresh = true;  // fresh: it is put where the joint is at the next step
    // the program's
    double angle = 0.0, speed = 0.0, accel = 0.0;       // measured; how it should be speeding up, by the model
    double sum = 0.0;                                   // N m: the integral of the PID controller
    double mid = 0.0, midSpeed = 0.0, midAccel = 0.0;   // on its way to the target
    double ref = 0.0, refSpeed = 0.0, refAccel = 0.0;   // where it wants the joint now
    double swing = 0.0;                                 // rad: how far it swings by now
    double asked = 0.0;                                 // N m: the torque it last asked for
    bool   atLimit = false;                             // ... was more than the motor may give
    // to show, over the last hundredth of a second
    double torque = 0.0, volts = 0.0, amps = 0.0;       // on the joint; at the motor
};

struct State {
    AxisState a[2];
    double    volts[kSupplies] = {}, amps[kSupplies] = {}, used[kSupplies] = {};  // V, A, C
    bool      on = false, sending = false;  // the commands are in force; new ones are on their way
    double    schedule = 0.0, next = 0.0, last = 0.0, apply = 0.0;  // s: of the control loop's rounds
    double    began = 0.0, bootUntil = 0.0;  // s: when the program's mode began; the computer starts up until then
    double    beat = 0.0, still = 0.0, lift = 0.0;  // rad: of the motion it follows; s: the swing has stood still; J: to aim higher by
    double    joules = 0.0;                  // drawn from the supplies
    uint64_t  noise  = 0x9E3779B97F4A7C15ull;
    uint32_t  rounds = 0;
    int       mode = -1;                     // of the program, when it last ran (-1: it starts)
    int       phase = 0;                     // of the balance: 0 on the way up, 1 balancing
    int       way = 1;                       // which way it swings
    bool      raised = false;                // arm 1 is up, and arm 2 is to follow
    int       boots = 0, falls = 0;
};

inline double uniform(uint64_t& s) {  // splitmix64, 0 to 1
    s += 0x9E3779B97F4A7C15ull;
    uint64_t z = s;
    z          = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z          = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return static_cast<double>((z ^ (z >> 31)) >> 11) * 0x1.0p-53;
}
inline double gaussian(uint64_t& s) {  // of standard deviation 1
    const double a = uniform(s), b = uniform(s);
    return std::sqrt(-2.0 * std::log(1.0 - a)) * std::cos(2.0 * kPi * b);
}
inline double wrapped(double a) { return std::remainder(a, 2.0 * kPi); }

// ---- From the bench to numbers ---------------------------------------------------------------------------
constexpr double kNoDrop = 0.97;  // no gears lose less than this share of the torque

// The motor's constants, from its data sheet's numbers.
inline void motorConstants(Axis& a, const Part& p) {
    const double* v  = p.v;
    const double  kg = v[aMass] * 1e-3;
    a.type           = p.info().type;
    a.N              = std::max(1.0, v[aGear]);
    a.own            = v[aAmps];
    a.R              = fieldApplies(p.info(), aOhms) ? v[aOhms] : v[aVolts] / v[aAmps];
    a.L              = v[aHenry] * 1e-3;
    a.J              = v[aRotor] * 1e-7 * a.N * a.N;
    a.gap            = a.N > 1.0 ? 0.5 * v[aBacklash] * kDeg : 0.0;
    if (a.type == tStepper) {
        a.Kt = a.Ke = v[aTorque] / (std::sqrt(2.0) * v[aAmps]);  // of one phase; the holding torque is of both
        a.friction  = 0.03 * v[aTorque];                         // about its detent torque
        // (The rotor on the spring of its field: heavy enough for the time step.)
        const double dt = kTimeStep / kSubsteps;
        a.J             = std::max(a.J, 3.0 * kStepperPoles * a.N * v[aTorque] * dt * dt);
    } else {
        const double idle = std::min(v[aIdle], 0.5 * v[aAmps]);
        a.Kt              = v[aTorque] / (v[aAmps] - idle);
        a.Ke              = std::max(v[aVolts] - idle * a.R, 0.1 * v[aVolts]) / (v[aRpm] * kRpm);
        a.Ke              = std::max(a.Ke, a.Kt / kNoDrop);
        a.friction        = a.Kt * idle;
    }
    a.toHousing   = 0.25 * v[aCool];
    a.toAir       = 0.75 * v[aCool];
    a.windingHeat = 0.06 * kg * 385.0;  // copper: about a sixteenth of the motor
    a.housingHeat = 0.94 * kg * 460.0;  // steel
    a.hottest     = v[aHot];
}

// What the program works out each time round: operations and sines.
inline void workOf(const Program& p, bool oneMotor, double& sums, double& sines) {
    sums  = 30.0;  // the angles, the speeds and their filters
    sines = 0.0;
    if (p.mode == mHold) sums += 60.0;
    if (p.mode == mFollow) sums += 90.0, sines += 2.0;
    if (p.mode == mBalance) sums += oneMotor ? 160.0 : 120.0, sines += 4.0;
    if (p.model && (p.mode == mHold || p.mode == mFollow)) sums += 45.0, sines += 4.0;
}

inline Rig compile(const Bench& b, const dp::Params& pendulum) {
    Rig           r;
    const Part*   pc  = b.computer();
    const double* cpu = pc ? pc->v : nullptr;
    r.program         = b.program;
    if (!pc) r.program.mode = mOff;

    auto supplyOf = [&](int id) {  // the supply a part is wired to: its index in the rig, -1: none
        const Wire* w = b.into(id, iPower);
        const Part* s = w ? b.find(w->from) : nullptr;
        if (!s) return -1;
        for (int i = 0; i < r.supplies; ++i)
            if (r.supply[i].part == s->id) return i;
        if (r.supplies == kSupplies) return -1;
        r.supply[r.supplies] = {s->id, s->item, s->info().type, s->v[pVolts], s->v[pOhms] * 1e-3, s->v[pAmps], s->v[pCapacity] * 3.6};
        return r.supplies++;
    };
    auto suits = [&](int supply, const Item& consumer) { return supply >= 0 && supplySuits(*b.find(r.supply[supply].part), consumer); };

    for (int j = 0; j < 2; ++j) {
        Axis&       a = r.axis[j];
        const Part *m = b.actuator(j), *s = b.sensor(j);
        if (j == 1) r.elbowMass = (m ? m->v[aMass] * 1e-3 : 0.0) + (s ? 0.012 : 0.0);
        if (m) {
            const bool  servo = m->info().kind == kServo;
            const Wire* wire  = servo ? nullptr : b.into(m->id, iPhase);
            const Part* box   = servo ? m : wire ? b.find(wire->from) : nullptr;  // what the power and the computer are wired to
            a.mounted         = true;
            a.part            = m->id;
            a.item            = m->item;
            a.peak            = m->v[aAmps];
            motorConstants(a, *m);
            if (servo) {
                a.control = m->info().control;
                if (m->v[aRange] < 359.5) {
                    a.low  = (m->v[aCentre] - 0.5 * m->v[aRange]) * kDeg;
                    a.high = (m->v[aCentre] + 0.5 * m->v[aRange]) * kDeg;
                }
                if (a.type == tHobby) {
                    a.dead    = m->v[aDead] * kDeg;
                    a.refresh = 1.0 / m->v[aRefresh];
                }
                // Its own loop gives it full voltage for an error of 4 degrees, and damps it for an arm of its rotor's inertia.
                const double top = m->v[aRpm] * kRpm, lag = a.R * 2.0 * a.J / (a.Kt * a.Ke);
                a.servoP = 1.0 / (4.0 * kDeg);
                a.servoD = std::max(0.0, 1.4 * std::sqrt(a.servoP * top * lag) - 1.0) / top;
            } else if (box) {
                a.driver  = box->id;
                a.box     = box->item;
                a.control = box->info().control;
                a.bridge  = box->v[dOhms] * 1e-3;
                a.drop    = box->v[dDrop];
                a.steady  = box->v[dAmps];
                a.peak    = std::max(box->v[dPeak], a.steady);
                a.micro   = std::max(1.0, std::round(box->v[dMicro]));
            }
            if (box) {
                a.supply  = supplyOf(box->id);
                a.powered = suits(a.supply, box->info());
                a.driven  = a.powered && pc && b.into(box->id, iControl);
            }
            a.damps = a.type == tActuator || (!servo && box && box->info().type == tFoc);
            if (cpu) a.levels = std::pow(2.0, std::round(cpu[cPwm])) - 1.0;

            const double volts = a.supply >= 0 ? r.supply[a.supply].volts : m->v[aVolts];
            if (a.type == tStepper) {
                a.torque = m->v[aTorque] * std::min(1.0, std::min(a.steady, a.peak) / a.own);
                // It keeps half its torque up to about this speed, where its winding's inductance takes the voltage.
                a.speed = std::max(0.5, volts / (kStepperPoles * a.N * a.L * a.own * 1.5));
            } else {
                double amps = std::min(a.peak, std::max(0.0, volts - a.drop) / (a.R + a.bridge));
                if (a.type == tBrushless || a.type == tActuator) amps = std::min(amps, a.own);
                a.torque = std::max(1e-6, a.Kt * amps - a.friction);
                a.speed  = std::max(0.05, (volts - a.drop) / a.Ke);
            }
            if (r.program.protect && m->info().safe > 0.0) a.torque = std::min(a.torque, m->info().safe);
            a.torque *= std::clamp(r.program.g[gEffort] * 0.01, 0.01, 1.0);
        }
        // How the computer knows the joint's angle: from a sensor on it, or else from the motor's or servo's own encoder.
        if (s && pc && b.outOf(s->id, oSignal) && !(s->info().type == tPot && cpu[cAdc] < 1.0)) {
            a.sensorPart = s->id;
            a.sense      = s->info().type == tImu ? kSenseArm : kSenseJoint;
            a.count      = 2.0 * kPi / (s->info().type == tPot ? std::pow(2.0, std::round(cpu[cAdc])) : s->v[sCounts]);
            a.noise      = s->v[sNoise] * kDeg;
            a.error      = s->v[sError] * kDeg;
            a.lag        = s->v[sLag] * 1e-3;
        } else if (m && m->v[aCounts] > 0.0 && m->info().kind == kServo) {
            if (a.type != tHobby && a.driven) {  // (an actuator's is on the motor's own shaft)
                a.sense = a.type == tActuator ? kSenseMotor : kSenseJoint;
                a.count = 2.0 * kPi / (m->v[aCounts] * (a.type == tActuator ? a.N : 1.0));
            }
        } else if (m && m->v[aCounts] > 0.0 && pc && b.outOf(m->id, oSignal)) {
            a.sense = kSenseMotor;
            a.count = 2.0 * kPi / (m->v[aCounts] * a.N);
        }
    }

    // The computer, and the time its control loop takes.
    if (pc) {
        const double hz  = cpu[cClock] * 1e6;
        r.computer       = pc->id;
        r.computerItem   = pc->item;
        r.system         = pc->info().type == tLinux;
        r.jitter         = cpu[cJitter] * 1e-6;
        r.computerWatts  = cpu[cWatts];
        r.computerMin    = pc->info().vMin;
        r.computerSupply = supplyOf(pc->id);
        if (!suits(r.computerSupply, pc->info())) r.computerSupply = -1;  // (it runs from its USB lead instead)
        for (int j = 0; j < 2; ++j) {
            const Axis& a    = r.axis[j];
            const Part* s    = a.sensorPart >= 0 ? b.find(a.sensorPart) : nullptr;
            const Part* d    = a.driver >= 0 ? b.find(a.driver) : nullptr;
            const bool  wheel = s ? s->info().type == tQuadrature : a.sense == kSenseMotor && a.type != tActuator;
            if (wheel) {  // an encoder's pulses are counted: by hardware, or each one interrupts the program
                r.reads += 1e-6;
                const double each = r.system ? 12e-6 : 80.0 / hz;
                if (cpu[cCounters] < 0.5) r.pulses += each * 2.0 * kPi / a.count;  // (at one turn of the joint a second)
            } else if (s) {
                double us = s->v[sRead];
                if (s->info().type == tPot) us = cpu[cAdcTime];
                if (s->info().type == tImu || std::strcmp(s->info().key, "as5600") == 0) us *= 400.0 / cpu[cBus];
                r.reads += us * 1e-6 + (r.system ? 15e-6 : 0.0);  // (through the system, on Linux)
            }
            if (!a.driven) continue;
            if (a.type == tBus) r.writes += 420e-6;                      // a command and its answer at 1 Mbit/s
            else if (a.type == tActuator) r.writes += 260e-6;            // two CAN frames at 1 Mbit/s
            else if (d && d->info().type == tFoc) r.writes += 90e-6;     // CAN-FD at 5 Mbit/s
            else r.writes += r.system ? 15e-6 : 80.0 / hz;               // its own pins
        }
        double sums = 0.0, sines = 0.0;
        workOf(r.program, r.axis[0].torqueLike() != r.axis[1].torqueLike(), sums, sines);
        r.sums   = (sums * cpu[cFlop] + sines * cpu[cTrig] + 150.0) / hz + (r.system ? 10e-6 : 0.0);
        r.busy   = (r.reads + r.sums + r.writes) / (1.0 - std::min(r.pulses, 0.9));
        r.wanted = 1.0 / r.program.g[gRate];
        r.loop   = std::max(r.wanted, 1.05 * r.busy);
    }

    // The pendulum, as the program knows it.
    dp::Params q = pendulum;
    q.elbowMass  = r.elbowMass;
    const dp::Model      model(q);
    const dp::ArmInertia A = model.inertia(0), B = model.inertia(1);
    Plant&               p = r.plant;
    p.M11 = A.J + B.m * A.L * A.L;
    p.M12 = A.L * B.S;
    p.M22 = B.J;
    p.G1  = (A.S + B.m * A.L) * q.gravity;
    p.G2  = B.S * q.gravity;
    p.r1  = r.axis[0].mounted ? r.axis[0].J : 0.0;
    p.r2  = r.axis[1].mounted ? r.axis[1].J : 0.0;

    // The give of the gears: half a degree at the peak torque (a shaft: a tenth of that), but no stiffer than the time
    // step can follow with the least inertia the joint can have.
    double least[2] = {p.M11 - p.M12 * p.M12 / p.M22, 1e300};
    for (double c : {-1.0, 0.0, 1.0}) {
        const double m12 = p.M12 * c;
        least[1]         = std::min(least[1], (p.M11 * p.M22 - m12 * m12) / (p.M11 + p.M22 + 2.0 * m12));
    }
    for (int j = 0; j < 2; ++j) {
        Axis& a = r.axis[j];
        if (!a.mounted) continue;
        const double give = a.N > 1.0 ? 0.5 * kDeg : 0.05 * kDeg;
        a.K = std::min(b.find(a.part)->v[aTorque] / give, 0.08 * least[j] / (kTimeStep * kTimeStep));
        a.D = std::min(0.5 * std::sqrt(a.K * least[j]), 0.15 * least[j] / kTimeStep);
    }
    return r;
}

}  // namespace hw
