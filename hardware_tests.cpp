// =============================================================================
//  hardware_tests.cpp  -  checks the simulated hardware (hw/) against data sheets,
//                         closed forms and the laws of physics
// =============================================================================
//  Build:  g++ -std=c++17 -O2 hardware_tests.cpp -o hardware_tests.exe
//  Run:    hardware_tests.exe       (a few seconds, on all processors; exit code 0 = all checks passed)
// =============================================================================
#include "hw/review.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <future>
#include <random>
#include <set>
#include <string>
#include <vector>

using namespace hw;

namespace {

// The checks do not depend on each other and run at the same time, each on a thread of its own: what they have to say
// is printed in order at the end. (Each thread has only a pointer of its own, not a string: g++ on Windows can free a
// thread's variables before it destroys them, and a string would then crash as its thread ends. That is GCC bug 80816.)
std::atomic<int>          gFailures{0};
thread_local std::string* tReport = nullptr;

void result(bool ok, const char* name, const std::string& detail) {
    *tReport += std::string("  [") + (ok ? "PASS" : "FAIL") + "] " + name + '\n';
    if (!detail.empty()) *tReport += "         " + detail + '\n';
    if (!ok) ++gFailures;
}

// A bench driving its pendulum.
struct Run {
    Bench          bench;
    dp::Params     params;
    Rig            rig;
    State          state;
    dp::Simulation sim;

    Run(const Bench& b, dp::Params p, double th1 = 0.0, double th2 = 0.0) : bench(b), params(p), rig(makeRig(b, p)) {
        params.elbowMass = rig.elbowMass;
        sim              = dp::Simulation(params);
        sim.setTimeStep(kTimeStep);
        dp::State s;
        s.th1 = th1;
        s.th2 = th2;
        sim.reset(s);
    }
    bool step() {
        sim.setDrive(hw::step(rig, state, sim.state(), sim.time()));
        return sim.step();
    }
    bool go(double seconds) {
        for (long long n = std::llround(seconds / kTimeStep); n > 0; --n)
            if (!step()) return false;
        return true;
    }
    double upright(int arm) const { return std::fabs(wrapped((arm ? sim.state().th2 : sim.state().th1) - kPi)); }
    // How far the arms are from where the program wants them now (rad).
    double off(int arm) const {
        const double want = arm ? state.a[0].ref + state.a[1].ref : state.a[0].ref, is = arm ? sim.state().th2 : sim.state().th1;
        return std::fabs(wrapped(is - want));
    }
};

Run starter(int i, double effort = 100.0) {
    Bench b             = starterBench(kStarters[i]);
    b.program.g[gEffort] = effort;
    return Run(b, starterPendulum(kStarters[i]), kStarters[i].th1 * kDeg, kStarters[i].th2 * kDeg);
}

// ---- 1. The data sheets ---------------------------------------------------------------------------------------
// Each motor on a test stand: held still at its rated voltage it gives the data sheet's torque and draws its current;
// free, it turns at the no-load speed; in between on the line that joins the two. (The brushless ones have a driver
// that limits their current: that is what they are held still at.)
void testDataSheets() {
    double      worst[4] = {};
    std::string where[4];
    int         motors = 0;
    for (int i = 0; i < kItemCount; ++i) {
        const Item& it = kCatalogue[i];
        if ((it.kind != kMotor && it.kind != kServo) || it.type == tStepper) continue;
        ++motors;
        const bool brushless = it.type == tBrushless || it.type == tActuator;
        Axis       a;
        motorConstants(a, makePart(i));
        a.peak = 1e9;
        Feed full, limited;
        full.kind     = Feed::Voltage;
        limited.kind  = Feed::Current;
        full.volts    = limited.volts = it.v[aVolts];
        limited.amps  = it.v[aAmps];
        const double dt = kTimeStep / kSubsteps, top = it.v[aRpm] * kRpm;
        // The shaft turned at a speed w from outside: the torque it gives when it is fed more and more, up to all it
        // takes (slowly: thrown against the stand it would jam there, held by its own friction).
        auto at = [&](const Feed& f, double w, double& amps) {
            a.K = 1e5 * it.v[aTorque];
            a.D = 10.0 * it.v[aTorque];
            AxisState m;
            m.v          = w;
            double drawn = 0.0, torque = 0.0, q = 0.0;
            for (int n = 0; n < 16000; ++n) {
                Feed         some  = f;
                const double share = std::min(1.0, n / 12000.0);
                (f.kind == Feed::Voltage ? some.volts : some.amps) *= share;
                q += w * dt;
                torque    = turn(a, m, some, q, w, dt, f.volts, drawn);
                m.winding = m.housing = kRoom;
            }
            amps = m.i;
            return torque;
        };
        auto note = [&](int k, double is, double want) {
            const double off = std::fabs(is / want - 1.0);
            if (off > worst[k]) worst[k] = off, where[k] = it.name;
        };
        double amps = 0.0;
        note(0, at(brushless ? limited : full, 0.0, amps), it.v[aTorque]);
        note(1, amps, it.v[aAmps]);
        if (!brushless) note(2, at(full, 0.5 * top, amps), 0.5 * it.v[aTorque]);
        a.K = a.D = 0.0;  // nothing on the shaft
        AxisState free;
        double    drawn = 0.0;
        for (int n = 0; n < 40000; ++n) {
            turn(a, free, full, free.phi, free.v, dt, full.volts, drawn);
            free.winding = kRoom;
        }
        note(3, free.v, top);
    }
    result(worst[0] < 0.002 && worst[1] < 0.002, "Stalled motors give the data sheet's torque and current",
           say("%d motors and servos; torque within %.2f %%, current within %.2f %%", motors, 100 * worst[0], 100 * worst[1]));
    result(worst[2] < 0.05 && worst[3] < 0.05, "Turning motors keep to the line from stall to no-load speed",
           say("half the torque at half the speed within %.1f %% (%s), no-load speed within %.1f %% (%s)", 100 * worst[2], where[2].c_str(),
               100 * worst[3], where[3].c_str()));
}

void testCatalogue() {
    std::set<std::string> keys;
    std::string           bad;
    for (int i = 0; i < kItemCount; ++i) {
        const Item& it = kCatalogue[i];
        if (!keys.insert(it.key).second) bad += std::string(" twice: ") + it.key;
        int          n = 0;
        const Field* f = fieldsOf(it.kind, n);
        for (int k = 0; k < n; ++k)
            if (fieldApplies(it, k) && !(it.v[k] >= f[k].lo && it.v[k] <= f[k].hi)) bad += say(" %s: %s %g", it.key, f[k].key, it.v[k]);
        if (findItem(it.key) != i) bad += std::string(" lost: ") + it.key;
    }
    result(bad.empty(), "Every part of the catalogue lies within its sliders' ranges", bad.empty() ? say("%d parts", kItemCount) : bad);
}

// ---- 2. Physics --------------------------------------------------------------------------------------------------
// The energy a motor takes from its driver goes into the arms, heat, friction and the gears' losses, and what is stored.
void testEnergy() {
    Bench b = starterBench(kStarters[1]);
    b.program.mode          = mManual;
    b.program.g[gManual1]   = 45.0;
    b.program.g[gManual2]   = -30.0;
    Run    run(b, starterPendulum(kStarters[1]));
    double in = 0.0, out = 0.0, heat = 0.0, lost = 0.0;
    run.state.a[0].winding = run.state.a[1].winding = kRoom;
    // The motors' own steps, taken here as hw::step takes them, but with the books kept.
    const double dt = kTimeStep / kSubsteps;
    AxisState    m[2];
    auto stored = [&] {
        double e = 0.0;
        for (int j = 0; j < 2; ++j) {
            const Axis& a = run.rig.axis[j];
            e += 0.5 * a.J * m[j].v * m[j].v + 0.5 * a.L * m[j].i * m[j].i;
        }
        return e;
    };
    for (int n = 0; n < 24000; ++n) {
        const dp::State x        = run.sim.state();
        const double    joint[2] = {x.th1, x.th2 - x.th1}, speed[2] = {x.w1, x.w2 - x.w1};
        double          torque[2] = {};
        for (int j = 0; j < 2; ++j) {
            const Axis& a = run.rig.axis[j];
            Feed        f;
            f.kind  = Feed::Voltage;
            f.volts = 12.0 * std::sin(n * kTimeStep * (j ? 2.0 : 3.0)) * (j ? -0.4 : 0.8);
            for (int k = 0; k < kSubsteps; ++k) {
                double       drawn = 0.0;
                const double was = m[j].v;
                const double t   = turn(a, m[j], f, joint[j] + speed[j] * dt * (k + 1), speed[j], dt, 12.0, drawn);
                torque[j] += t / kSubsteps;
                in += f.volts * m[j].i * dt;
                heat += m[j].i * m[j].i * (a.R + a.bridge) * dt;
                lost += (a.friction + (1.0 - a.Kt / a.Ke) * a.Ke * std::fabs(m[j].i)) * std::fabs(m[j].v) * dt;
                lost += 0.5 * a.J * (m[j].v - was) * (m[j].v - was);  // (implicit Euler's own loss)
                lost += t * (m[j].v - speed[j]) * dt;                  // (the gears' damping)
                out += t * speed[j] * dt;
            }
        }
        run.sim.setDrive({torque[0], torque[1]});
        run.sim.step();
    }
    const double off = (in - out - heat - lost - stored()) / in;
    result(std::fabs(off) < 0.001 && out > 0.02 * in, "Energy: what the motors take is work, heat, friction and losses",
           say("%.1f J in: %.1f J to the arms, %.1f J heat, %.1f J friction and gears; %.2f %% unaccounted for", in, out, heat, lost, 100.0 * off));
}

// A motor that is switched off holds the arm by its friction alone, and lets it go at its breakaway torque.
void testFriction() {
    Bench b;
    wireUp(b, addPart(b, findItem("pololu-37d-70")), 0);
    b.program.mode = mOff;
    dp::Params p   = starterPendulum(kStarters[1]);
    const Rig  r   = makeRig(b, p);
    const double hold = r.axis[0].friction;
    double fall[2], creep[2];
    for (int k = 0; k < 2; ++k) {
        const double at = std::asin(hold * (k ? 1.3 : 0.8) / r.plant.G1);
        Run          run(b, p, at, 0.0);
        run.go(3.0);
        const double before = run.state.a[0].phi;
        run.go(6.0);
        fall[k]  = std::fabs(run.sim.state().th1 - at) / kDeg;
        creep[k] = std::fabs(run.state.a[0].phi - before) / kDeg;
    }
    result(fall[0] < 2.5 && creep[0] == 0.0 && fall[1] > 4.0, "Friction holds an arm up to its limit, and not beyond",
           say("%.3g N m of friction. Gravity's torque at 80 %% of that: the arm drops %.2f deg through the gears' play, ", hold, fall[0]) +
               say("and then the motor stays put (%.0e deg in 6 s); at 130 %% it falls by %.1f deg", creep[0], fall[1]));
}

// The arm is free to move within the gears' play and is pushed back outside it.
void testBacklash() {
    const Bench  b = starterBench(kStarters[1]);
    const Rig    r = makeRig(b, starterPendulum(kStarters[1]));
    const Axis&  a = r.axis[0];
    AxisState    m;
    Feed         off;
    double       drawn = 0.0, inside = 0.0;
    const double dt = kTimeStep / kSubsteps;
    for (double x = -0.99; x < 1.0; x += 0.09) inside = std::max(inside, std::fabs(turn(a, m, off, x * a.gap, 0.0, dt, 0.0, drawn)));
    const double beyond = turn(a, m, off, a.gap + 0.1 * a.friction / a.K, 0.0, dt, 0.0, drawn);
    result(inside == 0.0 && std::fabs(beyond + 0.1 * a.friction) < 1e-6 * a.friction,
           "Backlash: no torque within the play, the gears' spring beyond it",
           say("%.2f deg of play; %.4f N m where the spring gives %.4f", 2.0 * a.gap / kDeg, -beyond, 0.1 * a.friction));
}

// A stepper follows its field up to its holding torque; beyond that it slips by whole electrical turns (4 full steps).
void testStepper() {
    Bench b;
    wireUp(b, addPart(b, findItem("nema17")), 0);
    complete(b);
    b.program.mode = mHold;
    b.program.g[gTarget1] = 90.0;
    b.program.g[gTarget2] = 90.0;
    double held[2], least = 1e9;
    int    slips = 0;
    for (int k = 0; k < 2; ++k) {
        dp::Params p = starterPendulum(kStarters[4]);
        p.arm[1].bobMass = p.arm[1].rodMass = 0.001;  // (nearly one arm)
        p.arm[0].rodMass = 0.001;
        dp::applyRealMaterials(p);
        const double G = 0.59 * (k ? 1.15 : 0.8);  // N m, of the holding torque
        p.arm[0].bobMass = G / (dp::kEarthGravity * p.arm[0].length) - 0.0025;
        dp::applyRealMaterials(p);
        Run run(b, p);
        run.go(6.0);
        held[k] = run.sim.state().th1 / kDeg;
        const double turns = (run.state.a[0].field - run.state.a[0].phi) * kStepperPoles / (2.0 * kPi);
        if (k) slips = static_cast<int>(std::lround(std::fabs(turns)));
        else least = std::fabs(run.state.a[0].field - run.state.a[0].phi) / kDeg;
    }
    result(std::fabs(held[0] - 90.0) < 1.8 && least < 1.8 && slips >= 1, "Stepper motor: follows its field, or loses steps when overloaded",
           say("0.59 N m: a load of 80 %% is held at %.1f deg, %.2f deg behind the field; 115 %% slips by %d x 4 steps", held[0], least, slips));
}

// A hobby servo covers 60 degrees in about the time its data sheet gives (that is without the run-up), and its stops
// stop it.
void testServo() {
    std::string text;
    bool        ok = true;
    for (const char* key : {"sg90", "mg996r", "ds3218"}) {
        Bench b;
        wireUp(b, addPart(b, findItem(key)), 0);
        complete(b);
        b.program.mode = mManual;
        dp::Params p   = starterPendulum(kStarters[2]);
        p.gravity      = 1e-9;
        for (dp::Arm& a : p.arm) a.bobMass = a.rodMass = 1e-4;  // next to nothing to move
        dp::applyRealMaterials(p);
        Run run(b, p, 60 * kDeg, 60 * kDeg);
        run.rig.program.g[gManual1] = 100.0 * (60.0 - 90.0) / (0.5 * b.actuator(0)->v[aRange]);
        run.go(0.5);
        const double from = run.sim.time();
        run.rig.program.g[gManual1] *= -1.0;  // a jump to 120 degrees
        run.state.a[0].ref = 120 * kDeg;
        double passed = 0.0;
        while (passed == 0.0 && run.sim.time() < 2.0 && run.step())
            if (run.sim.state().th1 > 117 * kDeg) passed = run.sim.time() - from;
        const double sheet = 10.0 / b.actuator(0)->v[aRpm];
        ok &= passed > 0.9 * sheet && passed < 2.0 * sheet;
        // Full right, and pushed on by half its torque.
        run.rig.program.g[gManual1] = 100.0;
        run.state.a[0].ref          = run.rig.axis[0].high;
        run.go(1.0);
        const double end = run.sim.state().th1 / kDeg, stop = run.rig.axis[0].high / kDeg;
        ok &= std::fabs(end - stop) < 1.5;
        text += say("%s%s: 60 deg in %.2f s (data sheet %.2f), stop at %.0f: %.1f", text.empty() ? "" : "; ", b.actuator(0)->info().name, passed,
                    sheet, stop, end);
    }
    result(ok, "Hobby servos: about as quick as their data sheets say, and they stop at their ends", text);
}

// ---- 3. Heat and power ----------------------------------------------------------------------------------------------
void testHeat() {
    Bench b = starterBench(kStarters[1]);
    b.program.mode = mManual;
    b.program.protect = false;
    b.program.g[gManual1] = 25.0;
    dp::Params p = starterPendulum(kStarters[1]);
    for (dp::Arm& a : p.arm) a.bobMass = 1.0, a.rodMass = 1.0;  // too heavy to lift: the motor stalls
    dp::applyRealMaterials(p);
    Run run(b, p);
    run.rig.axis[0].windingHeat *= 0.01;  // (a hundred times quicker, to the same end)
    run.rig.axis[0].housingHeat *= 0.01;
    run.go(40.0);
    const Axis&  a = run.rig.axis[0];
    const double i = run.state.a[0].i, k = i * i * a.R * (a.toHousing + a.toAir), T = kRoom + k / (1.0 - 0.00393 * k);
    result(std::fabs(run.state.a[0].winding - T) < 0.5, "A stalled motor's winding settles where its heat flows off as fast as it comes",
           say("%.2f A in %.2f ohm: %.1f deg C; the closed form gives %.1f", i, a.R, run.state.a[0].winding, T));

    // At full voltage it burns out, unless the program eases off.
    double hottest[2];
    bool   burnt[2];
    for (int spare = 0; spare < 2; ++spare) {
        Bench c = starterBench(kStarters[1]);
        c.program.protect = spare == 1;
        c.program.mode    = mHold;
        Run hot(c, p);
        hot.rig.axis[0].windingHeat *= 0.02;
        hot.rig.axis[0].housingHeat *= 0.02;
        hottest[spare] = 0.0;
        for (int n = 0; n < 60; ++n) {
            hot.go(0.25);
            hottest[spare] = std::max(hottest[spare], hot.state.a[0].winding);
        }
        burnt[spare] = hot.state.a[0].burnt;
    }
    result(burnt[0] && !burnt[1] && hottest[1] < run.rig.axis[0].hottest + 3.0, "An overloaded motor burns out, or is spared by the program",
           say("without the protection it reaches %.0f deg C; with it %.0f, where %.0f is allowed", hottest[0], hottest[1], run.rig.axis[0].hottest));
}

void testPower() {
    // A battery sags by its resistance and gives what is drawn; a mains supply collapses at its limit.
    double volts[2], amps[2], open[2], used = 0.0;
    for (int mains = 0; mains < 2; ++mains) {
        Bench b = starterBench(kStarters[1]);
        for (const Part& p : b.parts)
            if (p.info().kind == kPower) {
                swapPart(b, p.id, findItem(mains ? "psu12-5" : "lipo3"));
                break;
            }
        b.program.mode = mManual;
        b.program.protect = false;
        b.program.g[gManual1] = b.program.g[gManual2] = 100.0;
        dp::Params p = starterPendulum(kStarters[1]);
        for (dp::Arm& a : p.arm) a.bobMass = 2.0;
        dp::applyRealMaterials(p);
        Run run(b, p);
        run.go(0.6);
        volts[mains] = run.state.volts[0];
        amps[mains]  = run.state.amps[0];
        open[mains]  = openVolts(run.rig.supply[0], run.state.used[0]);
        if (!mains) used = run.state.used[0];
    }
    result(std::fabs(open[0] - amps[0] * 0.025 - volts[0]) < 0.02 && open[0] > 12.4, "A battery's voltage sags with the current",
           say("full: %.2f V; giving %.1f A: %.2f V; %.2f C used in 0.6 s", open[0], amps[0], volts[0], used));
    result(amps[1] < 5.05 && volts[1] < 9.0, "An overloaded mains supply gives its largest current and lets the voltage go",
           say("two stalled motors on a 5 A adapter: %.2f A at %.1f V instead of 12", amps[1], volts[1]));
}

// ---- 4. The computer --------------------------------------------------------------------------------------------------
void testLoop() {
    // It runs as often as asked, or as often as it can; its commands count once it is through.
    Bench b = starterBench(kStarters[1]);
    b.program.g[gRate] = 1000.0;
    std::string text;
    bool        ok = true;
    for (const char* key : {"uno", "teensy"}) {
        for (const Part& p : b.parts)
            if (p.info().kind == kComputer) {
                swapPart(b, p.id, findItem(key));
                break;
            }
        Run run(b, starterPendulum(kStarters[1]));
        run.go(2.0);
        const double rate = run.state.rounds / 2.0, can = 1.0 / run.rig.loop;
        ok &= std::fabs(rate / can - 1.0) < 0.02;
        text += say("%s%s: %.0f rounds a second (work: %.3f ms)", text.empty() ? "" : "; ", kCatalogue[findItem(key)].name, rate, 1e3 * run.rig.busy);
        if (std::strcmp(key, "uno") == 0) ok &= rate < 900.0;
        else ok &= std::fabs(rate - 1000.0) < 10.0;
    }
    result(ok, "The control loop runs as often as the computer manages", "asked for 1000 a second: " + text);
}

void testSensors() {
    // The program's angle is the real one, to the sensor's accuracy.
    std::string text;
    bool        ok = true;
    for (const char* key : {"as5600", "as5048a", "amt102", "e6b2", "pot"}) {
        Bench b;
        wireUp(b, addPart(b, findItem(key)), 0);
        wireUp(b, addPart(b, findItem("teensy")));
        b.program.mode = mOff;
        Run    run(b, starterPendulum(kStarters[0]), 1.0, 1.0);
        double sum = 0.0;
        int    n = 0;
        for (int k = 0; k < 400; ++k) {
            run.go(0.01);
            const double off = run.state.a[0].angle - run.sim.state().th1;
            sum += off * off;
            ++n;
        }
        const Item&  it = kCatalogue[findItem(key)];
        const double rms = std::sqrt(sum / n) / kDeg, count = 360.0 / it.v[sCounts];
        // (the non-linearity's sine, the noise, a step's rounding; the lag and a millisecond's age at some 200 deg/s)
        const double most = std::sqrt(0.5 * it.v[sError] * it.v[sError] + it.v[sNoise] * it.v[sNoise] + count * count / 12.0) +
                            0.25 * (it.v[sLag] + 0.6);
        ok &= rms < 1.3 * most;
        text += say("%s%s %.2f", text.empty() ? "" : ", ", it.name, rms);
    }
    result(ok, "The sensors read the angle as well as they should", "typically off by (deg): " + text);
}

// ---- 5. Runs ------------------------------------------------------------------------------------------------------------
void testRepeatable() {
    bool same = true;
    for (int i = 0; i < kStarterCount; ++i) {
        Run a = starter(i), b = starter(i);
        a.go(1.3);
        Run c = a;  // continued from a copy
        a.go(0.7);
        c.go(0.7);
        b.go(2.0);
        auto equal = [](const Run& x, const Run& y) {
            const dp::State &p = x.sim.state(), &q = y.sim.state();
            return std::memcmp(&p, &q, sizeof p) == 0 && x.state.noise == y.state.noise && x.state.a[0].i == y.state.a[0].i &&
                   x.state.a[1].phi == y.state.a[1].phi;
        };
        same &= equal(a, b) && equal(a, c);
    }
    result(same, "The same bench always runs the same way, also from a copy", say("%d rigs, 2 s each, to the last bit", kStarterCount));
}

// The bench is changed while it runs: the run goes on, and only what is new is cold, fresh or starts again.
void testChanges() {
    const dp::Params p = starterPendulum(kStarters[1]);
    Run              a = starter(1), b = starter(1);
    a.go(3.0);
    b.go(1.5);
    const Rig same = makeRig(b.bench, p);
    carryOver(b.rig, same, b.state);
    b.rig = same;
    b.go(1.5);
    const dp::State &x = a.sim.state(), &y = b.sim.state();
    const bool       unmoved = x.th1 == y.th1 && x.th2 == y.th2 && x.w1 == y.w1 && x.w2 == y.w2 && a.state.a[0].winding == b.state.a[0].winding;

    // Another motor on the elbow, and another battery, in the middle of the run.
    Bench bench = b.bench;
    for (const Part& q : b.bench.parts)
        if (q.info().kind == kPower) swapPart(bench, q.id, findItem("bench-psu"));
    swapPart(bench, bench.actuator(1)->id, findItem("pololu-37d-30"));
    const Rig    now  = makeRig(bench, p);
    const double warm = b.state.a[0].winding, used = b.state.used[0];
    b.bench = bench;
    carryOver(b.rig, now, b.state);
    b.rig              = now;
    b.params.elbowMass = now.elbowMass;
    b.sim.setParams(b.params);
    const bool fresh = b.state.a[0].winding == warm && warm > kRoom + 1.0 && !b.state.a[0].fresh && b.state.a[1].winding == kRoom &&
                       b.state.a[1].fresh &&
                       used > 0.0 && b.state.used[0] == 0.0;
    b.go(4.0);
    const double off = std::max(b.off(0), b.off(1)) / kDeg;
    result(unmoved && fresh && off < 4.0, "The bench can be changed while it runs",
           say("after another motor and another supply the arms are within %.1f degrees again", off));
}

void testHolding() {
    std::string text;
    bool        ok = true;
    for (int i : {1, 3}) {
        Run run = starter(i);
        run.go(4.0);
        const double off = std::max(run.off(0), run.off(1)) / kDeg, still = std::fabs(run.sim.state().w1) + std::fabs(run.sim.state().w2);
        ok &= off < 2.5 && still < 0.1;
        text += say("%s%s %.2f deg off", text.empty() ? "" : ", ", kStarters[i].name, off);
    }
    result(ok, "Hold a pose: the arms come to rest where they should", text);

    text.clear();
    ok = true;
    for (int i : {2, 4}) {
        Run    run = starter(i);
        double most = 0.0;
        run.go(2.0);
        for (int n = 0; n < 400; ++n) {
            run.go(0.01);
            most = std::max({most, run.off(0), run.off(1)});
        }
        ok &= most / kDeg < (i == 2 ? 16.0 : 2.0) && (i == 4 || most / kDeg > 1.0);
        text += say("%s%s within %.1f deg", text.empty() ? "" : ", ", kStarters[i].name, most / kDeg);
    }
    result(ok, "Follow a motion: steppers keep to it, hobby servos lag behind", text);
}

void testBalancing(int rig) {
    std::string text;
    bool        ok = true;
    for (double effort : {100.0, 40.0, 20.0}) {
        Run    run = starter(rig, effort);
        double up  = -1.0;
        for (int n = 0; n < 200 && up < 0.0; ++n) {
            run.go(0.1);
            if (run.state.phase == 1 && run.upright(0) < 0.05 && run.upright(1) < 0.05) up = run.sim.time();
        }
        double most = 0.0;
        for (int n = 0; n < 100; ++n) {
            run.go(0.1);
            most = std::max({most, run.upright(0), run.upright(1)});
        }
        ok &= up > 0.0 && most < 0.1;
        text += say("%s%.0f %%: up after %.1f s", text.empty() ? "" : ", ", effort, up);
    }
    result(ok, rig ? "One motor: swings both arms up and balances them" : "Two motors: swing both arms up and balance them",
           "at " + text + "; then 10 s within 6 deg");
}

void testAnyStart(int rig) {
    std::mt19937                           random(7 + static_cast<unsigned>(rig));
    std::uniform_real_distribution<double> angle(-kPi, kPi), speed(-4.0, 4.0);
    int                                    caught = 0;
    double                                 longest = 0.0;
    for (int n = 0; n < 8; ++n) {
        Run       run = starter(rig);
        dp::State s;
        s.th1 = angle(random);
        s.th2 = angle(random);
        s.w1  = speed(random);
        s.w2  = speed(random);
        run.sim.reset(s);
        double up = 0.0;
        while (up == 0.0 && run.sim.time() < 25.0) {
            run.go(0.25);
            if (run.state.phase == 1 && run.sim.time() - run.state.began > 1.5) up = run.state.began;
        }
        caught += up > 0.0;
        longest = std::max(longest, up);
    }
    result(caught == 8, rig ? "One motor gets them up from any start" : "Two motors get them up from any start",
           say("%d of 8 random starts; the longest took %.1f s", caught, longest));
}

// ---- 6. The bench --------------------------------------------------------------------------------------------------------
void testText() {
    bool ok = true;
    for (const Starter& s : kStarters) {
        Bench b = starterBench(s);
        setPartValue(b.parts[1], aMass, 123.456);
        b.program.g[gKp1] = 12.5;
        b.program.protect = false;
        const std::string text = toText(b);
        Bench             c;
        std::string       trouble;
        ok &= fromText("name = x\r\n" + text + "\nnot a line\n", c, trouble) && trouble.empty() && toText(c) == text;
    }
    Bench       c;
    std::string trouble;
    const bool  odd = fromText("part = 4 warp-drive 0 0\npart = 5 uno 1e9 nan clock=1e99\npart = 5 nano\nwire = 5 control 5 power\n"
                               "wire = 9 shaft 0 elbow\nprogram = dance rate=-3",
                               c, trouble);
    result(ok && odd && !trouble.empty() && c.parts.size() == 2 && c.wires.empty() && c.program.g[gRate] == 20.0 && c.parts[1].v[cClock] == 3000.0,
           "A bench written as text reads back the same; nonsense does no harm", trouble);
}

void testBuilding() {
    // Any motor or servo, dropped on a joint and completed, runs.
    int         tried = 0;
    std::string bad;
    for (int i = 0; i < kItemCount; ++i) {
        if (kCatalogue[i].kind != kMotor && kCatalogue[i].kind != kServo) continue;
        for (int joint = 0; joint < 2; ++joint) {
            Bench b;
            wireUp(b, addPart(b, i), joint);
            complete(b);
            tidy(b);
            const Rig r = makeRig(b, starterPendulum(kStarters[1]));
            ++tried;
            if (!r.axis[joint].driven || r.axis[1 - joint].mounted) bad += std::string(" ") + kCatalogue[i].key;
            if (r.axis[joint].torqueLike() && r.axis[joint].sense == kSenseNone) bad += std::string(" blind:") + kCatalogue[i].key;
            for (size_t p = 0; p < b.parts.size(); ++p)
                for (size_t q = 0; q < p; ++q)
                    if (std::fabs(b.parts[p].x - b.parts[q].x) < kCardW && std::fabs(b.parts[p].y - b.parts[q].y) < kCardH) bad += " overlap";
        }
    }
    result(bad.empty(), "Any motor becomes a working rig when it is completed", bad.empty() ? say("%d rigs", tried) : bad);

    // Wires go only where they fit, and swapping a part keeps those that still do.
    Bench       b     = starterBench(kStarters[1]);
    const Part  motor = *b.actuator(0);
    const Wire  phase = *b.into(motor.id, iPhase);
    const int   pc    = b.computer()->id;
    const bool  refused = connect(b, pc, oControl, motor.id, iPhase) && connect(b, motor.id, oShaft, pc, iSignal) &&
                          connect(b, motor.id, oShaft, motor.id, iPhase);
    const size_t wires = b.wires.size();
    swapPart(b, motor.id, findItem("pololu-37d-131"));
    const bool kept = b.wires.size() == wires && b.into(motor.id, iPhase) && *b.into(motor.id, iPhase) == phase && b.jointOf(motor.id) == 0;
    swapPart(b, motor.id, findItem("nema17"));  // (an H-bridge cannot drive a stepper)
    const bool unplugged = !b.into(motor.id, iPhase) && b.jointOf(motor.id) == 0;
    removePart(b, motor.id);
    bool loose = false;
    for (const Wire& w : b.wires) loose |= w.from == motor.id || w.to == motor.id;
    result(refused && kept && unplugged && !loose && addPart(b, findItem("pico")) == pc,
           "Wires fit only where they belong; swapping a part keeps them", "");
}

void testReview() {
    // The rigs to start with have nothing wrong; each fault is found, and its fix clears it.
    bool fine = true;
    for (const Starter& s : kStarters) {
        const Bench b = starterBench(s);
        for (const Finding& f : review(b, makeRig(b, starterPendulum(s))))
            if (f.level >= kWarning) fine = false;
    }
    result(fine, "The review has nothing against the rigs to start with", "");

    struct Fault {
        const char* what;
        int         rig;
        void (*make)(Bench&);
    };
    static const auto drop = [](Bench& b, int kind) {
        for (const Part& p : b.parts)
            if (p.info().kind == kind) {
                removePart(b, p.id);
                return;
            }
    };
    static const auto swap = [](Bench& b, int kind, const char* key) {
        for (const Part& p : b.parts)
            if (p.info().kind == kind) {
                swapPart(b, p.id, findItem(key));
                return;
            }
    };
    const Fault faults[] = {
        {"no power", 0, [](Bench& b) { drop(b, kPower); }},
        {"no computer", 3, [](Bench& b) { drop(b, kComputer); }},
        {"no driver", 1, [](Bench& b) { drop(b, kDriver); }},
        {"24 V on hobby servos", 2, [](Bench& b) { for (Part& p : b.parts) if (p.info().kind == kPower) p.v[pVolts] = 24.0; }},
        {"weak motor", 1, [](Bench& b) { swap(b, kMotor, "pololu-25d-47"); }},
        {"weak stepper", 4, [](Bench& b) { swap(b, kMotor, "nema17"); }},
        {"small driver", 1, [](Bench& b) { swap(b, kDriver, "tb6612"); }},
        {"weak supply", 1, [](Bench& b) { swap(b, kPower, "psu12-5"); }},
        {"slow computer", 1, [](Bench& b) { b.program.g[gRate] = 4000.0; }},
        {"blind elbow", 5, [](Bench& b) { drop(b, kSensor); }},
        {"servo out of reach", 2, [](Bench& b) { b.program.mode = mHold; b.program.g[gTarget1] = -90.0; }},
        {"servo mounted sideways", 2, [](Bench& b) { b.parts[2].v[aCentre] = 90.0; }},
        {"too wide for a servo", 2, [](Bench& b) { b.program.g[gSwing2] = 130.0; }},
        {"too fast", 3, [](Bench& b) { b.program.mode = mFollow; b.program.g[gBeat] = 4.0; }},
        {"no wire to the computer", 3, [](Bench& b) { const Wire w = *b.into(b.actuator(1)->id, iControl); unplug(b, w); }},
        {"motor on the elbow only", 0, [](Bench& b) { removePart(b, b.actuator(0)->id); }},
        {"gears not spared", 1, [](Bench& b) { swap(b, kMotor, "pololu-37d-131"); b.program.protect = false; }},
        {"reacts too late", 0, [](Bench& b) { b.program.g[gRate] = 20.0; }},
    };
    std::string bad;
    int         found = 0;
    for (const Fault& f : faults) {
        const dp::Params p = starterPendulum(kStarters[f.rig]);
        Bench            b = starterBench(kStarters[f.rig]);
        f.make(b);
        int rounds = 0;
        for (; rounds < 6; ++rounds) {
            const std::vector<Finding> list = review(b, makeRig(b, p));
            if (list.empty() || list.front().level < kWarning) break;
            if (list.front().fix.kind == Fix::None || !applyFix(b, list.front().fix)) rounds = 99;
        }
        if (rounds == 0 || rounds > 5) bad += say(" %s (%d)", f.what, rounds);
        else ++found;
    }
    result(bad.empty(), "Every fault is found, and pressing its fix clears it", bad.empty() ? say("%d faults", found) : "not:" + bad);

    // Benches thrown together at random never upset it, and its fixes leave a rig that runs.
    std::mt19937 random(11);
    int          ran = 0, stuck = 0;
    for (int n = 0; n < 150; ++n) {
        Bench b;
        for (int k = static_cast<int>(random() % 9); k >= 0; --k) {
            const int id = addPart(b, 1 + static_cast<int>(random() % (kItemCount - 1)));
            if (random() % 3) wireUp(b, id, static_cast<int>(random() % 3) - 1);
        }
        b.program.mode = static_cast<int>(random() % kModeCount);
        const dp::Params p = starterPendulum(kStarters[random() % kStarterCount]);
        for (int k = 0; k < 12; ++k) {
            const std::vector<Finding> list = review(b, makeRig(b, p));
            if (list.front().level < kProblem) break;
            if (list.front().fix.kind == Fix::None || k == 11) {
                ++stuck;
                break;
            }
            applyFix(b, list.front().fix);
        }
        Run run(b, p, 0.4, 0.2);
        ran += run.go(0.25) && dp::isFinite(run.sim.state());
    }
    result(ran == 150 && stuck <= 4, "Benches thrown together at random run, and can be fixed",
           say("150 benches; %d with a problem that no button solves", stuck));
}

void reportSpeed() {
    Run        run   = starter(0);
    const auto begin = std::chrono::steady_clock::now();
    run.go(8.0);
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    std::printf("  [INFO] Speed: %.0f times real time (two motors, %.0f steps a second)\n", 8.0 / wall, 1.0 / kTimeStep);
}

}  // namespace

int main() {
    std::printf("Hardware checks\n");
    std::printf("==============================\n");
    std::vector<std::future<std::string>> checks;
    auto run = [&](auto check) {
        checks.push_back(std::async(std::launch::async, [check] {
            std::string report;
            tReport = &report;
            check();
            return report;
        }));
    };
    run(testCatalogue);
    run(testDataSheets);
    run(testEnergy);
    run(testFriction);
    run(testBacklash);
    run(testStepper);
    run(testServo);
    run(testHeat);
    run(testPower);
    run(testLoop);
    run(testSensors);
    run(testRepeatable);
    run(testChanges);
    run(testHolding);
    for (int rig : {0, 5}) {
        run([rig] { testBalancing(rig); });
        run([rig] { testAnyStart(rig); });
    }
    run(testText);
    run(testBuilding);
    run(testReview);
    for (std::future<std::string>& c : checks) {
        std::printf("%s", c.get().c_str());
        std::fflush(stdout);  // (if a later check crashes, the log still shows how far it got)
    }
    reportSpeed();
    std::printf("==============================\n");
    if (gFailures == 0) std::printf("All checks passed.\n");
    else std::printf("%d check(s) FAILED.\n", gFailures.load());
    return gFailures == 0 ? 0 : 1;
}
