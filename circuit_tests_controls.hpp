// =============================================================================
//  circuit_tests_controls.hpp  -  checks of what hands work, of the motion sensor,
//                                 and of the stepper motors with their drivers
// =============================================================================
//  A part of circuit_tests.cpp, whose helpers it uses. What the parts do is held
//  against the data sheets of the 28BYJ-48, the ULN2003A, the A4988, the 17HS4401,
//  the KY-040 and the HC-SR501. What the libraries do is seen from the parts, not
//  only from what their programs print. And what is destroyed, a driver or a whole
//  computer, does not hold up the rest.
// =============================================================================
#pragma once

namespace {

// ---- By hand -----------------------------------------------------------------------------------------------------------------------------
// Each key joins its row with its column and nothing else, whether a finger holds it or it is set to stay down.
void testKeypad() {
    std::string bad;
    double      ohms = 0.0, longest = 0.0;
    int         most = 0, right = 0;
    for (int kind = 0; kind < 2; ++kind)
        for (int key = 1; key <= 16; ++key)
            for (bool finger : {true, false}) {
                Rig r;
                for (int row = 0; row < 4; ++row) r.volts(1.0 + row, 1 + row);
                const int pad = r.part(Is::Keypad, {{"kind", kind}}, {1, 2, 3, 4, 5, 6, 7, 8});
                for (int column = 0; column < 4; ++column) r.resistor(1e4, 5 + column, 0);
                r.build(1e-3);
                const int  row = (key - 1) / 4, column = (key - 1) % 4;
                const bool there = kind == 0 || column < 3;
                auto       work  = [&](bool down) {
                    Part p = r.parts[static_cast<size_t>(pad)];
                    p.put("held", down && !finger ? key : 0.0);
                    r.e.device(pad).set(p);
                    if (finger) r.e.device(pad).hold(down ? key : 0, 0.0, 0.0);
                };
                auto shows = [&](bool down) {
                    bool ok = true;
                    for (int k = 0; k < 4; ++k) {
                        const double want = down && there && k == column ? (1.0 + row) * 1e4 / 10100.0 : 0.0;
                        ok                = ok && std::fabs(r.v(5 + k) - want) < 1e-5;
                    }
                    return ok && (r.e.device(pad).seen(kLevel) == (down && there ? std::ldexp(1.0, key - 1) : 0.0));
                };
                bool ok = r.run(5e-3) && shows(false);
                for (bool down : {true, false}) {
                    const double begun = r.e.time();
                    double       first = -1.0, last = -1.0;
                    int          changes = 0;
                    bool         was     = r.v(5 + column) > 0.5 * (1 + row);
                    work(down);
                    ok = ok && r.run(begun + 0.02, [&] {
                        const bool now = r.v(5 + column) > 0.5 * (1 + row);
                        if (now == was) return;
                        was = now, last = r.e.time(), ++changes;
                        if (first < 0.0) first = last;
                    });
                    ok = ok && shows(down) && (changes % 2 == 1) == there && (there || changes == 0);
                    if (there) most = std::max(most, changes), longest = std::max(longest, last - first);
                    if (there && down) ohms = (r.v(1 + row) - r.v(5 + column)) / r.i(pad, row);
                }
                if (ok) ++right;
                else bad += say(" key %d of the %s one, %s;", key, kind ? "narrow" : "wide", finger ? "by a finger" : "held down");
            }
    result(bad.empty() && right == 64 && off(ohms, 100.0) < 1e-6 && most >= 3 && most <= 7 && longest > 2e-4 && longest < 3e-3, "Keypad: each key joins its row with its column",
           say("%d tries, %.4g %s when closed; it flutters up to %d times within %.1f ms", right, ohms, kOhm, most, 1e3 * longest) + bad.substr(0, 300));
}

// Two contacts read with a table of their four states, as programs do. It does not mind that they flutter.
struct Quarters {
    int  sum = 0, wrong = 0, changes = 0;
    char first = 0;  // which contact closed first
    void sees(bool clk, bool dt) {
        static constexpr int kTurn[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
        const int            now       = (clk ? 2 : 0) + (dt ? 1 : 0);
        if (now == last_) return;
        if (!first) first = clk ? 'D' : 'C';
        ++changes, sum += kTurn[last_ * 4 + now], wrong += (last_ ^ now) == 3;
        last_ = now;
    }

private:
    int last_ = 3;
};

void testKnob() {
    std::string bad;
    Rig         r;
    r.volts(3.3, 4);
    const int  knob = r.part(Is::Encoder, {}, {1, 2, 3, 4, 0});
    r.resistor(1e4, 4, 3);
    r.build(1e-3);
    Part p    = r.parts[static_cast<size_t>(knob)];
    bool ok   = r.run(5e-3);
    auto highs = [&] { return std::fabs(r.v(1) - 3.3) < 1e-4 && std::fabs(r.v(2) - 3.3) < 1e-4; };
    if (!ok || !highs() || std::fabs(r.v(3) - 3.3) > 1e-4) bad += " its outputs are not high at rest;";
    int changes = 0, at = 0;
    for (int goal : {1, 7, 5, -3, 40, 0}) {
        Quarters q;
        double   low = 1.0;
        p.put("turned", goal), r.e.device(knob).set(p);
        ok = ok && r.run(r.e.time() + 1.5, [&] { q.sees(r.v(1) > 1.65, r.v(2) > 1.65), low = std::min({low, r.v(1), r.v(2)}); });
        const char first = goal > at ? 'C' : 'D';
        if (q.sum != 4 * (goal - at) || q.wrong || q.first != first || !highs()) bad += say(" from %d to %d: %d quarters, %c first, %d jumps;", at, goal, q.sum, q.first, q.wrong);
        if (off(low, 3.3 * 0.5 / 10000.5) > 0.01) bad += say(" low is %.3g V;", low);
        if (std::fabs(r.e.device(knob).seen(kAngle) - goal * 2.0 * ckt::kPi / 20.0) > 1e-9) bad += " its angle is wrong;";
        changes += q.changes, at = goal;
    }
    for (bool down : {true, false}) {
        p.pressed = down, r.e.device(knob).set(p);
        ok = ok && r.run(r.e.time() + 0.02);
        if ((r.v(3) < 0.1) != down || !highs()) bad += down ? " SW does not close;" : " SW does not open;";
    }
    // Without the pull-ups of the board nothing lifts the outputs.
    p.put("pull", 0.0), r.e.device(knob).set(p);
    r.resistor(1e7, 1, 0);
    r.e.build(r.nets), r.e.start(0.0);
    ok = ok && r.run(1e-3);
    if (r.v(1) > 0.1) bad += " without pull-ups it is high all the same;";
    result(ok && bad.empty() && changes > 4 * 92, "Rotary encoder: CLK first is clockwise, four changes to a click", say("92 clicks, %d changes with all the flutter, no way lost", changes) + bad.substr(0, 300));
}

void testStick() {
    std::string bad;
    Rig         r;
    r.volts(5.0, 1);
    const int stick = r.part(Is::Joystick, {{"centre", 2.0}}, {0, 1, 2, 3, 4});
    r.resistor(1e4, 1, 4);
    r.build(1e-3);
    Part p  = r.parts[static_cast<size_t>(stick)];
    auto is = [&](const char* what, double x, double y, double within = 2e-3) {
        if (std::fabs(r.v(2) - x) > within || std::fabs(r.v(3) - y) > within) bad += say(" %s: %.3f and %.3f V instead of %.3f and %.3f;", what, r.v(2), r.v(3), x, y);
    };
    bool ok = r.run(1e-3);
    is("at rest", 5.0 * 0.51, 5.0 * 0.494);
    const double rest = r.i(stick, 1);
    r.e.device(stick).hold(1, 1.0, 0.0);
    ok = ok && r.run(r.e.time() + 0.005);
    const double soon = r.v(2);  // it takes its time
    ok = ok && r.run(r.e.time() + 0.1);
    is("to the right", 5.0, 5.0 * 0.494);
    r.e.device(stick).hold(1, -3.0, 4.0);  // further than it goes: 3 to 4 to 5
    ok = ok && r.run(r.e.time() + 0.1);
    is("up on the left", 5.0 * (0.51 - 0.3), 5.0 * (0.494 + 0.4));
    r.e.device(stick).hold(0, 0.0, 0.0);
    double back = -1.0;
    const double begun = r.e.time();
    ok = ok && r.run(begun + 0.1, [&] { if (back < 0.0 && std::fabs(r.v(2) - 2.55) < 0.05) back = r.e.time() - begun; });
    is("let go", 5.0 * 0.51, 5.0 * 0.494);
    p.put("x", -100.0), p.put("y", 40.0), p.pressed = true, r.e.device(stick).set(p);
    ok = ok && r.run(r.e.time() + 0.1);
    is("held there", 5.0 * 0.01, 5.0 * 0.694);
    if (r.v(4) > 0.1) bad += " its button does not close;";
    p.pressed = false, r.e.device(stick).set(p);
    ok = ok && r.run(r.e.time() + 0.02);
    if (r.v(4) < 4.9) bad += " its button does not open;";
    result(ok && bad.empty() && off(rest, 1e-3) < 1e-3 && soon > 3.0 && soon < 4.9 && back > 0.01 && back < 0.06, "Joystick: two voltages, and it springs back",
           say("%.3g mA at 5 V; back in the middle after %.0f ms", 1e3 * rest, 1e3 * back) + bad);
}

// It has to get used to the room, stays high for its time, longer with the jumper at H, and is blind for 2.5 s after that.
void testMotionSensor() {
    std::string bad;
    double      high = 0.0, loaded = 0.0, idle = 0.0;
    for (int jumper = 0; jumper < 2; ++jumper) {
        Rig r;
        r.volts(5.0, 1);
        const int pir  = r.part(Is::Pir, {{"delay", 1.0}, {"jumper", jumper}}, {1, 2, 0});
        const int load = r.part(Is::Switch, {{"on", 0.0}}, {2, 3});
        r.resistor(1e4, 3, 0);
        r.build(2e-3);
        std::vector<double> edges;
        bool                was = false, ok = true;
        auto                until = [&](double t, bool moves) {
            r.e.device(pir).hold(moves, 0.0, 0.0);
            ok = ok && r.run(t, [&] {
                const bool now = r.v(2) > 1.65;
                if (now != was) edges.push_back(r.e.time());
                was = now;
            });
        };
        until(0.5, false), idle = r.i(pir, 0);
        until(1.0, false), until(1.5, true), until(3.0, false), until(3.1, true), until(5.0, false), until(5.5, true), until(7.0, false), until(7.5, true);
        high = r.v(2);
        Part on = r.parts[static_cast<size_t>(load)];
        on.put("on", 1.0), r.e.device(load).set(on);
        until(7.6, true), loaded = r.v(2);
        until(12.0, true), until(16.0, false);
        const std::vector<double> want = jumper ? std::vector<double>{3.0, 4.1, 7.0, 13.0} : std::vector<double>{3.0, 4.0, 7.0, 8.0, 10.5, 11.5};
        bool same = ok && edges.size() == want.size();
        for (size_t k = 0; same && k < want.size(); ++k) same = std::fabs(edges[k] - want[k]) < 0.02;
        if (!same) {
            bad += say(" with the jumper at %c it changes at", jumper ? 'H' : 'L');
            for (double t : edges) bad += say(" %.2f", t);
            bad += " s;";
        }
    }
    result(bad.empty() && off(high, 3.3) < 1e-3 && off(loaded, 3.3 / 1.1) < 1e-3 && off(idle, 65e-6) < 0.02, "Motion sensor: warming up, both jumpers, blind for 2.5 s",
           say("%.2f V, %.2f V at 10 k%s; %.0f %sA at rest", high, loaded, kOhm, 1e6 * idle, "\xC2\xB5") + bad);
}

// ---- Motors that go step by step -----------------------------------------------------------------------------------------------------------
// Outputs of a computer: what pattern(n) says after n moves. They follow at a rate that may grow from 'from' to 'to' within 'ramp' seconds.
class Steps : public Device {
public:
    std::function<unsigned(long)> pattern;
    double from = 100.0, to = 100.0, ramp = 0.0, begins = 0.05, next = 0.05;  // per second, s
    long   moved = 0, most = 1000000000;
    explicit Steps(int outs) : outs_(outs), at_(static_cast<size_t>(outs)) {}
    void set(const Part&) override {}
    void plan(Plan& p) override {
        for (int k = 0; k < outs_; ++k) at_[static_cast<size_t>(k)] = p.pair(k, outs_);
    }
    void load(Load& c) override {
        const unsigned now = pattern(moved);
        for (int k = 0; k < outs_; ++k) {
            const double g = 1.0 / 30.0;
            c.current(k, outs_, g * (c.v(k, outs_) - (now >> k & 1 ? 5.0 : 0.0))), c.slope(at_[static_cast<size_t>(k)], g);
        }
    }
    double nextBreak(double) const override { return moved < most ? next : kNever; }
    bool   accept(const View& v, const double*) override {
        if (moved >= most || v.t1 < next) return false;
        ++moved;
        next += 1.0 / (ramp > 0.0 ? from + (to - from) * std::min(1.0, (next - begins) / ramp) : to);
        return true;
    }

private:
    int               outs_;
    std::vector<Quad> at_;
};

enum Going { kOne, kTwo, kHalves };  // windings of the small motor: one at a time, two, or by turns one and two
const char* const kGoings[] = {"one winding", "two windings", "half steps"};
constexpr double  kGeared = 32.0 * (31.0 / 10.0) * (26.0 / 9.0) * (22.0 / 11.0) * (32.0 / 9.0);  // full steps for a turn of its shaft

// A motor, its driver and what makes the steps. Net 0 is ground; the motor's windings lie at 21 to 24, its supply at 20.
struct StepBench {
    Rig    r;
    Steps* gives = nullptr;
    int    motor = -1, driver = -1;
    double unit = 1.0, rests = 0.0;  // full steps in a turn of the shaft; where it rests before the first of them
    bool   ran = true;

    void steps(int outs, double from, double to, double ramp, std::vector<int> at) {
        std::unique_ptr<Steps> d = std::make_unique<Steps>(outs);
        gives = d.get(), gives->from = from, gives->to = to, gives->ramp = ramp;
        r.parts.push_back(makePart(Is::Ground));
        r.e.add(std::move(d), at);
    }
    // 'from' and 'to': full steps a second.
    static StepBench small(Going how, double from, double to, double ramp = 0.0, double load = 0.0) {
        StepBench b;
        const double each = how == kHalves ? 2.0 : 1.0;
        b.steps(4, each * from, each * to, ramp, {1, 2, 3, 4, 0});
        b.gives->pattern = [how](long n) {
            static constexpr unsigned kWave[4] = {1, 2, 4, 8}, kFull[4] = {3, 6, 12, 9}, kHalf[8] = {1, 3, 2, 6, 4, 12, 8, 9};
            return how == kOne ? kWave[n & 3] : how == kTwo ? kFull[n & 3] : kHalf[n & 7];
        };
        b.r.part(Is::Supply, {{"volts", 5.0}, {"amps", 2.0}}, {20, 0});
        b.driver = b.r.part(Is::Uln2003, {}, {1, 2, 3, 4, 0, 20, 21, 22, 23, 24, 25});
        b.motor  = b.r.part(Is::GearStepper, {{"load", load}}, {21, 22, 23, 24, 25});
        b.unit   = kGeared;
        return b;
    }
    // 'divide': 1, 2, 4, 8 or 16.
    static StepBench large(int divide, double from, double to, double ramp = 0.0, const Values& motor = {}, double limit = 1.0, const char* model = "17HS4401, 1.7 A") {
        StepBench      b;
        const unsigned mode = divide == 16 ? 7u : divide == 8 ? 3u : divide == 4 ? 2u : divide == 2 ? 1u : 0u;
        b.steps(5, 2.0 * divide * from, 2.0 * divide * to, ramp, {1, 2, 3, 4, 5, 0});
        b.gives->pattern = [mode](long n) { return static_cast<unsigned>(n & 1) | 2u | mode << 2; };  // STEP, DIR, MS1, MS2, MS3
        b.r.part(Is::Supply, {{"volts", 12.0}, {"amps", 5.0}}, {20, 0});
        b.r.part(Is::Supply, {{"volts", 5.0}}, {6, 0});
        b.driver = b.r.part(Is::A4988, {{"amps", limit}}, {0, 3, 4, 5, 7, 7, 1, 2, 20, 0, 21, 22, 23, 24, 6, 0});
        b.motor  = b.r.model(Is::Stepper, model, {21, 22, 23, 24}, motor);
        b.unit   = 200.0;
        return b;
    }
    void build(double longest = 1e-3) {
        r.build(longest);
        ran = r.run(0.049), rests = r.e.device(motor).seen(kAngle2);
    }
    void   go(double until) { ran = ran && r.run(until); }
    double turned() { return (r.e.device(motor).seen(kAngle2) - rests) / (2.0 * ckt::kPi) * unit; }  // in full steps
    double lost() { return r.e.device(motor).seen(kLevel); }
};

void testSmallStepper() {
    std::string bad;
    // A quarter of a turn: its gear makes 2037.9 steps a turn, not the 2048 on its box.
    StepBench quarter = StepBench::small(kTwo, 500.0, 500.0);
    quarter.gives->most = 510;
    quarter.build(), quarter.go(1.2);
    const double degrees = quarter.turned() * 360.0 / kGeared;
    if (!quarter.ran || quarter.lost() != 0.0 || std::fabs(degrees - 510.0 * 360.0 / kGeared) > 0.03) bad += say(" 510 steps make %.2f degrees instead of %.2f;", degrees, 510.0 * 360.0 / kGeared);
    // What it takes: 5 V, less what the driver keeps, at 50 ohms.
    const double amps = quarter.r.i(quarter.motor, 4) / 2.0;
    if (off(amps, (5.0 - 0.75) / 51.4) > 0.02) bad += say(" a winding takes %.3g A;", amps);
    // How quickly it can go, and what it can carry.
    struct Try {
        Going  how;
        double from, to, ramp, load;  // full steps a second, s, mN m
        bool   goes;
    };
    int       right = 0;
    const Try tries[] = {
        {kHalves, 300, 300, 0, 0, true},      // the data sheet: more than 600 half steps a second, from standing
        {kHalves, 100, 500, 0.4, 0, true},    // ... and more than 1000 once it goes
        {kTwo, 500, 500, 0, 0, true}, {kTwo, 100, 700, 1.0, 0, true},
        {kTwo, 900, 900, 0, 0, false}, {kTwo, 100, 1500, 0.6, 0, false},
        {kHalves, 60, 60, 0, 34.3, true},     // the data sheet: more than 34.3 mN m at 120 half steps a second
        {kTwo, 100, 100, 0, 35, true}, {kTwo, 100, 100, 0, 90, false}, {kHalves, 60, 60, 0, 90, false},
    };
    for (const Try& t : tries) {
        StepBench b = StepBench::small(t.how, t.from, t.to, t.ramp, t.load);
        b.build(), b.go(0.45 + (t.ramp > 0.0 ? t.ramp : 0.0));
        const double each = t.how == kHalves ? 0.5 : 1.0, meant = each * static_cast<double>(b.gives->moved);
        const bool   went = b.ran && std::fabs(b.turned() - meant) < 2.5 && b.lost() == 0.0;
        // What it has lost and what it has turned make up what it was told.
        if (b.ran && std::fabs(b.turned() + b.lost() - meant) > 6.0) bad += say(" %.0f told, %.1f turned, %.0f lost;", meant, b.turned(), b.lost());
        if (went == t.goes) ++right;
        else bad += say(" %s, %.0f to %.0f a second, %.0f mN m: %.0f of %.0f steps;", kGoings[t.how], t.from, t.to, t.load, b.turned(), meant);
    }
    result(bad.empty() && right == static_cast<int>(std::size(tries)), "28BYJ-48: 2038 steps a turn, its rates and its torque",
           say("510 steps are %.2f degrees; %.0f mA in a winding; %d of %d rates and loads as the data sheet has them", degrees, 1e3 * amps, right, static_cast<int>(std::size(tries))) + bad.substr(0, 400));
}

// The ULN2003's typical values: what it keeps at 100, 200 and 350 mA, what its input takes, and how its diodes catch a coil.
void testDarlingtons() {
    std::string bad;
    const struct { double amps, volts; } kKeeps[] = {{0.1, 0.9}, {0.2, 1.0}, {0.35, 1.2}};
    double      most = 0.0, input = 0.0;
    for (const auto& k : kKeeps) {
        Rig r;
        r.volts(3.85, 1), r.volts(12.0, 6);
        const int u = r.part(Is::Uln2003, {}, {1, 0, 0, 0, 0, 5, 2, 3, 4, 7, 5});
        r.volts(5.0, 5);
        r.part(Is::CurrentSource, {{"amps", k.amps}}, {2, 6});
        r.build(1e-4);
        if (!r.run(1e-3)) bad += " it does not run;";
        most = std::max(most, off(r.v(2), k.volts)), input = r.i(u, 0);
        if (off(r.v(2), k.volts) > 0.06) bad += say(" %.3f V at %.0f mA instead of %.2f;", r.v(2), 1e3 * k.amps, k.volts);
    }
    if (off(input, 0.93e-3) > 0.05) bad += say(" its input takes %.3g mA;", 1e3 * input);
    // Its diode at 350 mA: 1.7 V. The output is off.
    Rig d;
    d.volts(5.0, 5), d.volts(12.0, 6);
    d.part(Is::Uln2003, {}, {0, 0, 0, 0, 0, 5, 2, 3, 4, 7, 5});
    d.part(Is::CurrentSource, {{"amps", 0.35}}, {2, 6});
    d.build(1e-4);
    const bool   ran   = d.run(1e-3);
    const double catches = d.v(2) - 5.0;
    if (!ran || off(catches, 1.7) > 0.03) bad += say(" its diode keeps %.2f V;", catches);
    // A coil that it switches off: the voltage goes no higher than that. And 1 A is too much for one channel.
    Rig c;
    c.volts(5.0, 5);
    c.part(Is::Generator, {{"shape", 0.0}, {"hertz", 50.0}, {"low", 0.0}, {"high", 5.0}}, {1, 0});
    c.part(Is::Uln2003, {}, {1, 0, 0, 0, 0, 5, 2, 3, 4, 7, 5});
    c.coil(0.05, 5, 2, 30.0);
    c.build(1e-4);
    double peak = 0.0;
    if (!c.run(0.1, [&] { peak = std::max(peak, c.v(2)); })) bad += " with a coil it does not run;";
    if (peak < 5.7 || peak > 6.6) bad += say(" a coil drives it up to %.2f V;", peak);
    Rig h;
    h.volts(5.0, 5), h.volts(5.0, 1);
    const int hot = h.part(Is::Uln2003, {}, {1, 0, 0, 0, 0, 5, 2, 3, 4, 7, 5});
    h.resistor(3.0, 5, 2);
    h.build(1e-3);
    const bool burns = h.run(1.0) && h.e.device(hot).burnt;
    if (!burns) bad += " it stands an ampere;";
    result(bad.empty(), "ULN2003: what it keeps, what it takes, how it catches a coil", say("within %.0f %% of the data sheet; %.2f mA at its input; a coil comes to %.2f V", 100.0 * most, 1e3 * input, peak) + bad);
}

// The A4988's table: the current of each winding in the 64 places of an electrical turn, in percent of its limit.
double shareAt(int place) {  // of the first winding; the second one is a quarter behind
    static constexpr double kTable[17] = {100.0, 99.52, 98.08, 95.69, 92.39, 88.19, 83.15, 77.30, 70.71, 63.44, 55.56, 47.14, 38.27, 29.03, 19.51, 9.80, 0.0};
    const int               p          = ((place % 64) + 64) % 64;
    return p <= 16 ? kTable[p] : p <= 32 ? -kTable[32 - p] : p <= 48 ? -kTable[p - 32] : kTable[64 - p];
}
struct ChopRig {
    Rig r;
    int chip = 0;
    enum { Enable = 1, Ms1, Ms2, Ms3, Reset, Step, Dir };  // nets with a source each; SLEEP: 8, 20: the motor's supply
    int source[9] = {};
    ChopRig(double limit, double ohms = 1.5, double sink = 0.0) {
        for (int k = Enable; k <= Dir + 1; ++k) source[k] = r.volts(k == Reset || k == Dir + 1 || k == Dir ? 3.3 : 0.0, k);
        r.volts(3.3, 9), r.volts(12.0, 20);
        chip = r.part(Is::A4988, {{"amps", limit}, {"sink", sink}}, {Enable, Ms1, Ms2, Ms3, Reset, 8, Step, Dir, 20, 0, 24, 23, 21, 22, 9, 0});
        r.coil(2.8e-3, 21, 22, ohms), r.coil(2.8e-3, 23, 24, ohms);
        r.build(1e-3);
    }
    void put(int net, bool high) {
        Part p = r.parts[static_cast<size_t>(source[net])];
        p.put("volts", high ? 3.3 : 0.0), r.e.device(source[net]).set(p);
    }
    bool   go(double seconds) { return r.run(r.e.time() + seconds); }
    bool   step(double wait) { return put(Step, true), go(5e-6) && (put(Step, false), go(wait)); }
    double amps(int winding) { return -r.i(chip, winding ? 11 : 12); }
    double fed() { return r.i(chip, 8); }
};
void testChopper() {
    std::string bad;
    double      worst = 0.0;
    int         places = 0;
    // Every place, in every size of step, in both directions. It begins at 45 degrees.
    for (int size : {1, 2, 4, 8, 16})
        for (bool forwards : {true, false}) {
            ChopRig c(1.0);
            c.put(ChopRig::Ms1, size == 2 || size >= 8), c.put(ChopRig::Ms2, size >= 4), c.put(ChopRig::Ms3, size == 16), c.put(ChopRig::Dir, forwards);
            bool ok = c.go(3e-3);
            int  at = 8;
            for (int n = 0; ok && n <= 4 * size; ++n) {
                for (int w = 0; w < 2; ++w) {
                    const double want = shareAt(at - 16 * w) / 100.0, is = c.amps(w);
                    worst = std::max(worst, std::fabs(is - want));
                    if (std::fabs(is - want) > 8e-3 && bad.size() < 200) bad += say(" 1/%d at place %d: %.3f A instead of %.3f;", size, at, is, want);
                }
                ++places, at += (forwards ? 16 : -16) / size;
                ok = c.step(1.5e-3);
            }
            if (!ok) bad += say(" 1/%d does not run: ", size) + c.r.e.error();
        }
    // What it takes from the supply is what becomes heat, not what goes round in the windings.
    ChopRig      c(1.0);
    bool         ok     = c.go(5e-3);
    const double fed    = c.fed(), i = 0.7071, want = 2.0 * i * i * (1.5 + 2.0 * 0.32) / 12.0 + 4e-3;
    if (off(fed, want) > 0.03) bad += say(" it takes %.3f A instead of %.3f;", fed, want);
    // ENABLE high: no current, but it goes on counting. RESET low: back to its first place. SLEEP: a millisecond to wake up.
    auto quiet = [&] { return std::fabs(c.amps(0)) + std::fabs(c.amps(1)) < 1e-3; };
    auto at    = [&](int place) { return std::fabs(c.amps(0) - shareAt(place) / 100.0) + std::fabs(c.amps(1) - shareAt(place - 16) / 100.0) < 0.015; };
    c.put(ChopRig::Enable, true), ok = ok && c.go(8e-3);
    if (!quiet()) bad += " ENABLE does not switch it off;";
    ok = ok && c.step(1e-3), c.put(ChopRig::Enable, false), ok = ok && c.go(4e-3);
    if (!at(24)) bad += " with ENABLE high it did not count;";
    c.put(ChopRig::Reset, false), ok = ok && c.go(8e-3);
    if (!quiet()) bad += " RESET does not switch it off;";
    ok = ok && c.step(1e-3), c.put(ChopRig::Reset, true), ok = ok && c.go(4e-3);
    if (!at(8)) bad += " after RESET it is not in its first place;";
    c.put(8, false), ok = ok && c.go(8e-3);
    if (!quiet()) bad += " SLEEP does not switch it off;";
    c.put(8, true), ok = ok && c.go(9e-4);
    const bool early = quiet();
    ok = ok && c.go(4e-3);
    if (!early || !at(8)) bad += " it does not wake up as it should;";
    // Too hot: 2 A through each winding, and no heat sink.
    ChopRig hot(2.0);
    hot.r.e.accuracy.longest = 0.02;
    double off165 = 0.0, celsius = 0.0;
    ok = ok && hot.r.run(60.0, [&] {
        celsius = std::max(celsius, hot.r.e.device(hot.chip).celsius());
        if (off165 <= 0.0 && std::fabs(hot.amps(0)) < 0.1 && hot.r.e.time() > 1.0) off165 = hot.r.e.time();
    });
    if (!(off165 > 10.0 && off165 < 200.0 && celsius < 167.0) || hot.r.e.device(hot.chip).burnt) bad += say(" too hot: off after %.0f s, up to %.0f degrees;", off165, celsius);
    result(ok && bad.empty() && places == 258, "A4988: the currents of its table, and all its inputs",
           say("%d places within %.1f mA; %.3f A from 12 V for %.2f A in each winding; at 2 A it switches off after %.0f s", places, 1e3 * worst, fed, i, off165) + bad.substr(0, 400));
}

void testLargeStepper() {
    std::string bad;
    // 50 full steps are a quarter of a turn, however they are divided.
    for (int divide : {1, 2, 4, 8, 16}) {
        StepBench b   = StepBench::large(divide, 200.0, 200.0);
        b.gives->most = 2 * 50 * divide;
        b.build(), b.go(0.36);
        const double degrees = b.turned() * 1.8;
        if (!b.ran || b.lost() != 0.0 || std::fabs(degrees - 90.0) > 0.12) bad += say(" 50 steps by 1/%d: %.2f degrees;", divide, degrees);
    }
    // How it swings into its place: a mass at a spring, the torque that grows with the angle. (A quarter of a step, so it nearly is one.)
    StepBench swing   = StepBench::large(4, 200.0, 200.0, 0.0, {{"detent", 0.0}});
    swing.gives->most = 1;
    swing.build(2e-5), swing.go(0.051);
    std::vector<double> tops;
    double       before = 0.0, last = swing.turned();
    swing.ran = swing.ran && swing.r.run(0.09, [&] {
        const double now = swing.turned();
        if (before > 0.0 && now < last) tops.push_back(swing.r.e.time());
        before = now > last ? 1.0 : 0.0, last = now;
    });
    const double held = 0.4 / 1.7 / std::sqrt(2.0), hertz = tops.size() > 2 ? 2.0 / (tops[2] - tops[0]) : 0.0, want = std::sqrt(held * 50.0 / 54e-7) / (2.0 * ckt::kPi);
    if (!swing.ran || off(hertz, want) > 0.06) bad += say(" it swings at %.0f Hz instead of %.0f;", hertz, want);
    // Rates and loads. With a limit of 1 A it holds 166 mN m.
    struct Try {
        int    divide;
        double from, to, ramp, load;  // full steps a second, s, mN m
        bool   goes;
    };
    const Try tries[] = {{1, 200, 200, 0, 0, true},   {1, 500, 500, 0, 0, true},  {1, 2500, 2500, 0, 0, false}, {2, 100, 2000, 0.6, 0, true},
                         {2, 200, 200, 0, 100, true}, {2, 200, 200, 0, 170, false}, {16, 200, 200, 0, 90, true}};
    int       right = 0;
    for (const Try& t : tries) {
        StepBench b = StepBench::large(t.divide, t.from, t.to, t.ramp, {{"load", t.load}});
        b.build(), b.go(0.3 + 1.2 * t.ramp);
        const double meant = static_cast<double>((b.gives->moved + 1) / 2) / t.divide;
        const bool   went  = b.ran && std::fabs(b.turned() - meant) < 2.5 && b.lost() == 0.0;
        if (went == t.goes) ++right;
        else bad += say(" 1/%d, %.0f to %.0f a second, %.0f mN m: %.0f of %.0f steps;", t.divide, t.from, t.to, t.load, b.turned(), meant);
    }
    result(bad.empty() && right == static_cast<int>(std::size(tries)), "NEMA 17: its steps, how it swings, what it can carry",
           say("50 steps are 90 degrees in all five sizes; it swings at %.0f Hz (a mass at a spring: %.0f); %d of %d rates and loads", hertz, want, right, static_cast<int>(std::size(tries))) + bad.substr(0, 400));
}

// While they turn, what each part takes in is its heat or in its fields and its moving mass.
void testSteppersEnergy() {
    std::string bad;
    double      worst = 0.0;
    for (int kind = 0; kind < 4; ++kind) {
        StepBench b = kind == 0 ? StepBench::small(kTwo, 100.0, 600.0, 0.3, 20.0) : kind == 1 ? StepBench::small(kHalves, 200.0, 200.0) : kind == 2 ? StepBench::large(1, 200.0, 200.0, 0.0, {{"load", 40.0}}) : StepBench::large(2, 200.0, 1500.0, 0.3);
        b.build();
        const int           n = b.r.e.count();
        std::vector<double> in(static_cast<size_t>(n)), out(in), i0(in), o0(in), held(in);
        double              all = 0.0, sums = 0.0;
        auto                stored = [&](int k) { return b.r.e.device(k).stored(b.r.e.local(k).data()); };
        for (int k = 0; k < n; ++k) held[static_cast<size_t>(k)] = stored(k);
        b.ran = b.r.run(0.4, [&] {
            const double h = b.r.e.lastStep();
            for (int k = 0; k < n; ++k) {
                const size_t j = static_cast<size_t>(k);
                const double i = b.r.e.watts(k), o = b.r.e.device(k).heat();
                in[j] += 0.5 * h * (i + i0[j]), out[j] += 0.5 * h * (o + o0[j]), i0[j] = i, o0[j] = o;
                all += 0.5 * h * std::fabs(i);
            }
            sums = std::max(sums, std::fabs(b.r.power()));
        });
        for (int k : {b.motor, b.driver}) {
            const size_t j   = static_cast<size_t>(k);
            const double off = std::fabs(in[j] - out[j] - stored(k) + held[j]) / all;
            worst            = std::max(worst, off);
            if (off > 6e-3) bad += say(" case %d, %s: %.2g %% are missing;", kind, k == b.motor ? "the motor" : "the driver", 100.0 * off);
        }
        if (!b.ran || sums > 1e-3) bad += say(" case %d: the powers add up to %.2g W;", kind, sums);
    }
    result(bad.empty(), "The motors' energy: from the supply into heat and moving mass", say("within %.2g %% over four runs", 100.0 * worst) + bad);
}

// ---- Libraries ------------------------------------------------------------------------------------------------------------------------------
// A program at a keypad, a knob or a motor. What is done with them comes from outside, and what the motor does is seen from its shaft.
struct Handled : Wired {
    Handled(Is is, const std::string& program) : Wired(is, program) {}
    // Pins of a part, each at a pin of the computer or at a net: "R1=9 R2=8 GND=GND".
    Handled& with(Is is, const char* name, const std::string& pins, Draft::Values values = {}) {
        r.part(is, name, values);
        std::istringstream all(pins);
        for (std::string one; all >> one;) {
            const size_t      eq = one.find('=');
            const std::string net = one.substr(eq + 1);
            r.join(std::string(name) + "." + one.substr(0, eq), net);
            Spot at;
            if (net != "GND" && net != "VDD" && net != "V5" && r.d.sheet.pinAt("PC1." + net, at) && joined.insert(net).second) r.join("PC1." + net, net);
        }
        return *this;
    }
    Handled& smallMotor(const char* in1, const char* in2, const char* in3, const char* in4) {
        with(Is::Supply, "V1", "+=V9 -=GND", {{"volts", 5.0}, {"amps", 2.0}});
        with(Is::Uln2003, "U1", say("IN1=%s IN2=%s IN3=%s IN4=%s GND=GND VCC=V9 OUT1=O1 OUT2=O2 OUT3=O3 OUT4=O4 COM=CM", in1, in2, in3, in4));
        return with(Is::GearStepper, "M1", "blue=O1 pink=O2 yellow=O3 orange=O4 red=CM");
    }
    Handled& largeMotor(const char* n, const std::string& step, const std::string& dir, const std::string& more = "") {
        const std::string k = n;
        if (k == "1") with(Is::Supply, "V1", "+=VM -=GND", {{"volts", 12.0}, {"amps", 3.0}});
        with(Is::A4988, ("U" + k).c_str(), "STEP=" + step + " DIR=" + dir + " RESET=RS" + k + " SLEEP=RS" + k + " VDD=VDD VMOT=VM GND=GND 1A=AP" + k + " 1B=AM" + k + " 2A=BP" + k + " 2B=BM" + k + " " + more);
        return with(Is::Stepper, ("M" + k).c_str(), "A+=AP" + k + " A-=AM" + k + " B+=BP" + k + " B-=BM" + k);
    }
    void   key(int k) { l.hold(partOf(s, "KP1").id, k, 0.0, 0.0); }
    void   turn(int clicks) { put("EN1", "turned", clicks); }
    double steps(const char* motor, double turn = 200.0) { return l.device(placeOf(s, motor))->seen(kAngle2) / (2.0 * ckt::kPi) * turn; }
    double lost(const char* motor) { return l.device(placeOf(s, motor))->seen(kLevel); }
    std::set<std::string> joined;
};

const char* const kPadUno = "R1=~9 R2=8 R3=7 R4=~6 C1=~5 C2=4 C3=~3 C4=2";
const char* const kPadPi  = "R1=GPIO5 R2=GPIO6 R3=GPIO13 R4=GPIO19 C1=GPIO12 C2=GPIO16 C3=GPIO20 C4=GPIO21";

void testKeypadLibraries() {
    std::string bad;
    {
        Handled h(Is::Uno, R"cpp(#include <Keypad.h>
const byte ROWS = 4, COLS = 4;
char keys[ROWS][COLS] = { {'1','2','3','A'}, {'4','5','6','B'}, {'7','8','9','C'}, {'*','0','#','D'} };
byte rowPins[ROWS] = {9, 8, 7, 6}, colPins[COLS] = {5, 4, 3, 2};
Keypad keypad = Keypad(makeKeymap(keys), rowPins, colPins, ROWS, COLS);
void setup() { Serial.begin(115200); }
void loop() { char key = keypad.getKey(); if (key != NO_KEY) Serial.print(key); }
)cpp");
        h.with(Is::Keypad, "KP1", kPadUno).begin();
        h.go(0.1);
        for (int k = 1; k <= 16; ++k) h.key(k), h.go(0.05), h.key(0), h.go(0.05);
        h.says("Keypad.h", "123A456B789C*0#D"), bad += h.bad;
    }
    {
        Handled h(Is::Uno, R"cpp(#include <Keypad.h>
char keys[4][3] = { {'1','2','3'}, {'4','5','6'}, {'7','8','9'}, {'*','0','#'} };
byte rowPins[4] = {9, 8, 7, 6}, colPins[3] = {5, 4, 3};
Keypad kpd(makeKeymap(keys), rowPins, colPins, 4, 3);
void setup() { Serial.begin(115200); kpd.setHoldTime(300); }
void loop() {
  if (!kpd.getKeys()) return;
  for (int i = 0; i < LIST_MAX; i++) {
    if (!kpd.key[i].stateChanged) continue;
    const char* what = "idle";
    switch (kpd.key[i].kstate) {
      case PRESSED: what = "pressed"; break;
      case HOLD: what = "held"; break;
      case RELEASED: what = "released"; break;
      case IDLE: break;
    }
    Serial.print(kpd.key[i].kchar); Serial.print(' '); Serial.print(kpd.key[i].kcode); Serial.print(' '); Serial.println(what);
  }
}
)cpp");
        h.with(Is::Keypad, "KP1", "R1=~9 R2=8 R3=7 R4=~6 C1=~5 C2=4 C3=~3", {{"kind", 1.0}}).begin();
        h.go(0.05), h.key(1), h.go(0.1), h.put("KP1", "held", 15.0), h.go(0.45), h.key(0), h.go(0.1), h.put("KP1", "held", 0.0), h.go(0.1);
        h.says("two keys at once", "1 0 pressed\n# 11 pressed\n1 0 held\n# 11 held\n1 0 released\n1 0 idle\n# 11 released\n# 11 idle\n"), bad += h.bad;
    }
    {
        Handled h(Is::Pi4, "from pad4pi import rpi_gpio\nimport time\nkeys = [[1, 2, 3, 'A'], [4, 5, 6, 'B'], [7, 8, 9, 'C'], ['*', 0, '#', 'D']]\n"
                           "pad = rpi_gpio.KeypadFactory().create_keypad(keypad=keys, row_pins=[5, 6, 13, 19], col_pins=[12, 16, 20, 21])\npad.registerKeyPressHandler(lambda key: print(key, end=' '))\nprint('ready')\nwhile True:\n    time.sleep(1)\n");
        h.with(Is::Keypad, "KP1", kPadPi).begin();
        h.go(0.5);
        for (int k : {1, 4, 7, 13, 14, 16}) h.key(k), h.go(0.4), h.key(0), h.go(0.2);
        h.says("pad4pi", "ready\n1 A 6 * 0 D"), bad += h.bad;
    }
    {
        Handled h(Is::Pi4, "import time, digitalio, board, adafruit_matrixkeypad\ncols = [digitalio.DigitalInOut(x) for x in (board.D12, board.D16, board.D20, board.D21)]\n"
                           "rows = [digitalio.DigitalInOut(x) for x in (board.D5, board.D6, board.D13, board.D19)]\nkeys = ((1, 2, 3, 'A'), (4, 5, 6, 'B'), (7, 8, 9, 'C'), ('*', 0, '#', 'D'))\n"
                           "pad = adafruit_matrixkeypad.Matrix_Keypad(rows, cols, keys)\nold = None\nwhile True:\n    now = pad.pressed_keys\n    if now != old: print(now)\n    old = now\n    time.sleep(0.05)\n");
        h.with(Is::Keypad, "KP1", kPadPi).begin();
        h.go(0.4), h.key(4), h.go(0.3), h.put("KP1", "held", 1.0), h.go(0.3), h.key(0), h.go(0.3);
        h.says("adafruit_matrixkeypad", "[]\n['A']\n[1, 'A']\n[1]"), bad += h.bad;
    }
    result(bad.empty(), "Keypads read by four libraries", bad.empty() ? "Keypad.h key by key and two at once, pad4pi, adafruit_matrixkeypad" : bad.substr(1, 600));
}

void testKnobLibraries() {
    std::string bad;
    // Three clicks to the right, five to the left; what each prints is what the real one would with CLK and DT at these pins.
    auto uno = [&](const char* name, const std::string& program, const char* want, const char* clk = "2", const char* dt = "~3") {
        Handled h(Is::Uno, program);
        h.with(Is::Encoder, "EN1", say("CLK=%s DT=%s +=VDD GND=GND", clk, dt)).begin();
        h.go(0.05), h.turn(3), h.go(0.6), h.turn(-2), h.go(0.8);
        h.says(name, want), bad += h.bad;
    };
    // (While a contact flutters it counts to and fro: only where it comes to rest says something.)
    const std::string pjrc = "#include <Encoder.h>\nEncoder knob(%s);\nlong old = 0, told = 0;\nunsigned long since = 0;\nvoid setup() { Serial.begin(115200); }\nvoid loop() {\n  long now = knob.read();\n"
                             "  if (now != old) old = now, since = millis();\n  if (old != told && millis() - since > 100) { told = old; Serial.print(told); Serial.print(' '); }\n}\n";
    uno("Encoder.h with interrupts", say(pjrc.c_str(), "3, 2"), "12 -8");
    uno("Encoder.h without", say(pjrc.c_str(), "6, 5"), "12 -8", "~5", "~6");
    uno("RotaryEncoder.h", R"cpp(#include <RotaryEncoder.h>
RotaryEncoder encoder(2, 3, RotaryEncoder::LatchMode::FOUR3);
void setup() { Serial.begin(115200); }
void loop() {
  static int pos = 0;
  encoder.tick();
  int now = encoder.getPosition();
  if (now != pos) { Serial.print(now); Serial.print((int)encoder.getDirection() > 0 ? "+ " : "- "); pos = now; }
}
)cpp",
        "-1- -2- -3- -2+ -1+ 0+ 1+ 2+");
    {
        Handled h(Is::Esp32, R"cpp(#include <ESP32Encoder.h>
ESP32Encoder encoder;
void setup() {
  Serial.begin(115200);
  ESP32Encoder::useInternalWeakPullResistors = puType::up;
  encoder.attachHalfQuad(26, 25);
  encoder.setCount(0);
}
void loop() { static long old = 0; long n = encoder.getCount() / 2; if (n != old) { Serial.print(n); Serial.print(' '); old = n; } delay(1); }
)cpp");
        h.with(Is::Encoder, "EN1", "CLK=D25 DT=D26 GND=GND", {{"pull", 0.0}}).begin();  // (the pins' own pull-ups are enough)
        h.go(0.05), h.turn(3), h.go(0.6), h.turn(-2), h.go(0.8);
        h.says("ESP32Encoder.h", "1 2 3 2 1 0 -1 -2"), bad += h.bad;
    }
    {
        Handled h(Is::Pi4, "from gpiozero import RotaryEncoder, Button\nfrom signal import pause\nrotor = RotaryEncoder(17, 18, max_steps=3)\nbutton = Button(27, bounce_time=0.02)\n"
                           "rotor.when_rotated_clockwise = lambda: print('right', rotor.steps, round(rotor.value, 2))\nrotor.when_rotated_counter_clockwise = lambda: print('left', rotor.steps, round(rotor.value, 2))\n"
                           "button.when_pressed = lambda: print('pressed')\nprint('ready')\npause()\n");
        h.with(Is::Encoder, "EN1", "CLK=GPIO17 DT=GPIO18 SW=GPIO27 +=VDD GND=GND").begin();
        h.go(0.5), h.turn(4), h.go(0.8), h.turn(3), h.go(0.4), h.press("EN1", true), h.go(0.2), h.press("EN1", false), h.go(0.2);
        h.says("gpiozero", "ready\nright 1 0.33\nright 2 0.67\nright 3 1.0\nright 3 1.0\nleft 2 0.67\npressed"), bad += h.bad;
    }
    for (bool pico : {false, true}) {
        const std::string chip = pico ? "rp2" : "esp";
        Handled h(pico ? Is::Pico : Is::Esp32, "import time\nfrom rotary_irq_" + chip + " import RotaryIRQ\nr = RotaryIRQ(pin_num_clk=14, pin_num_dt=15, min_val=0, max_val=2, range_mode=RotaryIRQ." + (pico ? "RANGE_BOUNDED" : "RANGE_WRAP") +
                                                   ", pull_up=True)\nold = r.value()\nwhile True:\n    new = r.value()\n    if new != old: print(new, end=' ')\n    old = new\n    time.sleep_ms(3)\n");
        h.with(Is::Encoder, "EN1", pico ? "CLK=GP14 DT=GP15 +=VDD GND=GND" : "CLK=D14 DT=D15 +=VDD GND=GND").begin();
        h.go(0.3), h.turn(3), h.go(0.7), h.turn(-1), h.go(0.8);
        h.says(("rotary_irq_" + chip).c_str(), pico ? "1 2 1 0" : "1 2 0 2 1 0 2"), bad += h.bad;
    }
    result(bad.empty(), "Knobs read by six libraries", bad.empty() ? "Encoder.h, RotaryEncoder.h, ESP32Encoder.h, gpiozero, rotary_irq_esp, rotary_irq_rp2: every click, the right way, in spite of the flutter" : bad.substr(1, 600));
}

void testStepperLibraries() {
    std::string bad;
    {   // The pins as in the IDE's own examples for this motor: IN1, IN3, IN2, IN4.
        Handled h(Is::Uno, "#include <Stepper.h>\nStepper motor(2048, 8, 10, 9, 11);\nvoid setup() {\n  Serial.begin(115200);\n  motor.setSpeed(12);\n  motor.step(256);\n  Serial.println(millis());\n  delay(100);\n  motor.step(-128);\n  Serial.println(\"back\");\n}\nvoid loop() {}\n");
        h.smallMotor("8", "~9", "~10", "~11").begin();
        h.go(0.7);
        h.is("Stepper.h, there", h.steps("M1", kGeared), 256.0, 1.0, "steps");
        h.go(0.5);
        h.is("Stepper.h, back", h.steps("M1", kGeared), 128.0, 1.0, "steps"), h.is("Stepper.h, lost", h.lost("M1"), 0.0, 0.0);
        const std::vector<double> t = numbersIn(h.said());
        h.is("Stepper.h, its time", t.empty() ? 0.0 : t[0], 256.0 * 60e3 / 2048.0 / 12.0, 5.0, "ms");
        bad += h.bad;
    }
    {
        Handled h(Is::Uno, R"cpp(#include <AccelStepper.h>
AccelStepper motor(AccelStepper::HALF4WIRE, 8, 10, 9, 11);
void setup() { Serial.begin(115200); motor.setMaxSpeed(800); motor.setAcceleration(1600); motor.moveTo(600); }
void loop() {
  motor.run();
  if (motor.distanceToGo() == 0) { Serial.println(millis()); delay(300); motor.moveTo(motor.currentPosition() ? 0 : 600); }
}
)cpp");
        h.smallMotor("8", "~9", "~10", "~11").begin();
        h.go(1.4);
        const std::vector<double> t = numbersIn(h.said());
        // It speeds up for 0.5 s, 200 half steps far, goes on, and slows down as it began: 600 / 800 + 800 / 1600 s.
        h.is("AccelStepper, its time", t.empty() ? 0.0 : t[0], 1250.0, 60.0, "ms"), h.is("AccelStepper, there", h.steps("M1", kGeared), 300.0, 3.0, "steps");
        h.go(1.6);
        h.is("AccelStepper, back", h.steps("M1", kGeared), 0.0, 3.0, "steps"), h.is("AccelStepper, lost", h.lost("M1"), 0.0, 0.0);
        bad += h.bad;
    }
    {
        Handled h(Is::Esp32, R"cpp(#include <AccelStepper.h>
#include <MultiStepper.h>
AccelStepper one(AccelStepper::DRIVER, 26, 27), two(1, 32, 33);
MultiStepper both;
void setup() {
  Serial.begin(115200);
  one.setMaxSpeed(500), two.setMaxSpeed(500);
  both.addStepper(one), both.addStepper(two);
  long to[2] = {300, 100};
  both.moveTo(to);
  both.runSpeedToPosition();  // both arrive at once
  Serial.println(millis());
  one.setAcceleration(4000), one.setMaxSpeed(1500);
  one.runToNewPosition(-100);
  Serial.println(one.currentPosition());
}
void loop() {}
)cpp");
        h.largeMotor("1", "D26", "D27").largeMotor("2", "D32", "D33").begin();
        h.go(0.63);
        h.is("MultiStepper, the first", h.steps("M1"), 300.0, 2.0, "steps"), h.is("MultiStepper, the second", h.steps("M2"), 100.0, 2.0, "steps");
        h.go(0.75);
        h.is("a driver, back", h.steps("M1"), -100.0, 1.0, "steps"), h.is("a driver, lost", std::fabs(h.lost("M1")) + std::fabs(h.lost("M2")), 0.0, 0.0), h.is("the second waits", h.steps("M2"), 100.0, 0.5, "steps");
        h.says("MultiStepper", "6*\n-100"), bad += h.bad;
    }
    {
        Handled h(Is::Pi4, "from RpiMotorLib import RpiMotorLib\nmotor = RpiMotorLib.BYJMotor('motor', '28BYJ')\nmotor.motor_run([18, 23, 24, 25], .002, 16, False, False, 'half', .01)\nprint('there')\nmotor.motor_run([18, 23, 24, 25], .003, 8, True, False, 'full', .01)\nprint('back')\n");
        h.smallMotor("GPIO18", "GPIO23", "GPIO24", "GPIO25").begin();
        h.go(1.0);
        h.is("RpiMotorLib, a 28BYJ-48", h.steps("M1", kGeared), 32.0, 1.5, "steps");  // (sixteen times four full steps there, half as far back)
        h.says("RpiMotorLib", "there\nback"), bad += h.bad;
    }
    {
        Handled h(Is::Pi4, "from RpiMotorLib import RpiMotorLib\nmotor = RpiMotorLib.A4988Nema(20, 21, (14, 15, 18), 'A4988')\nmotor.motor_go(True, 'Full', 50, .002, False, .01)\nprint('there')\nmotor.motor_go(False, '1/8', 160, .0005, False, .01)\nprint('back')\n");
        h.largeMotor("1", "GPIO21", "GPIO20", "MS1=GPIO14 MS2=GPIO15 MS3=GPIO18").begin();
        h.go(1.0);
        h.is("RpiMotorLib, an A4988", std::fabs(h.steps("M1")), 30.0, 1.0, "steps"), h.is("RpiMotorLib, lost", h.lost("M1"), 0.0, 0.0);
        h.says("RpiMotorLib", "there\nback"), bad += h.bad;
    }
    result(bad.empty(), "Motors turned by five libraries", bad.empty() ? "Stepper.h, AccelStepper.h, MultiStepper.h, RpiMotorLib with both motors: as far as they say, in the time they say, without losing a step" : bad.substr(1, 700));
}

// A program that waits for somebody, on a Raspberry Pi, and one that reads a stick on an Uno.
void testHandsAndPrograms() {
    std::string bad;
    {
        Handled h(Is::Pi4, "from gpiozero import MotionSensor\nimport time\npir = MotionSensor(4)\nstart = time.time()\nfor n in range(2):\n    pir.wait_for_motion()\n    print('motion', round(time.time() - start, 1))\n    pir.wait_for_no_motion()\n    print('quiet', round(time.time() - start, 1))\n");
        h.with(Is::Pir, "PIR1", "VCC=V5 GND=GND OUT=GPIO4", {{"delay", 0.5}, {"warm", 0.5}}).begin();
        const int  pir  = placeOf(h.s, "PIR1");
        const auto walk = [&](double from, double until) { h.go(from - h.l.time()), h.l.hold(h.s.parts[static_cast<size_t>(pir)].id, 1, 0.0, 0.0), h.go(until - h.l.time()), h.l.hold(h.s.parts[static_cast<size_t>(pir)].id, 0, 0.0, 0.0); };
        walk(1.0, 1.1), walk(5.0, 6.0), h.go(1.0);
        const std::vector<double> t = numbersIn(h.said());
        const double              began = t.empty() ? 0.0 : 1.0 - t[0];
        for (size_t k = 0; k < 4; ++k) h.is("MotionSensor", k < t.size() ? t[k] : 0.0, std::array<double, 4>{1.0, 1.6, 5.0, 6.5}[k] - began, 0.11, "s");
        bad += h.bad;
    }
    {
        Handled h(Is::Uno, "void setup() { Serial.begin(115200); pinMode(8, INPUT_PULLUP); }\nvoid loop() { Serial.print(analogRead(A0)); Serial.print(' '); Serial.print(analogRead(A1)); Serial.print(' '); Serial.println(digitalRead(8)); delay(200); }\n");
        h.with(Is::Joystick, "JS1", "GND=GND +5V=VDD VRx=A0 VRy=A1 SW=8").begin();
        const int id = partOf(h.s, "JS1").id;
        h.go(0.1), h.l.hold(id, 1, 1.0, 0.0), h.go(0.2), h.l.hold(id, 1, 0.0, -1.0), h.go(0.2), h.l.hold(id, 0, 0.0, 0.0), h.press("JS1", true), h.go(0.2);
        const std::vector<double> got = numbersIn(h.said()), want = {519, 507, 1, 1023, 507, 1, 519, 0, 1, 519, 507, 0};
        for (size_t k = 0; k < want.size(); ++k) h.is("joystick", k < got.size() ? got[k] : -1.0, want[k], want[k] == 0.0 ? 1.0 : 4.0);
        bad += h.bad;
    }
    result(bad.empty(), "A motion sensor on a Raspberry Pi, a joystick on an Uno", bad.empty() ? "what the programs print is what was done" : bad.substr(1, 600));
}

// ---- The ready circuits with them, worked as their texts say -------------------------------------------------------------------------------------
void testControlCircuits() {
    std::string bad;
    int         done = 0;
    double      most = 0.0;  // steps of the engine for a second: what is too many cannot be watched in real time
    auto        check = [&](const char* key, const char* what, double got, double want, double within) {
        ++done;
        if (!(std::fabs(got - want) <= within)) bad += say(" %s: %s %.5g instead of %.5g;", key, what, got, want);
    };
    auto reads = [&](const char* key, const std::string& got, const std::string& want) {
        ++done;
        if (got != want) bad += std::string(" ") + key + ": '" + got + "' instead of '" + want + "';";
    };
    auto holds = [](Runner& r, const char* part, int what, double x = 0.0, double y = 0.0) { r.l.hold(partOf(r.s, part).id, what, x, y); };
    auto turned = [](Runner& r, const char* part) { return r.seen(part, kAngle) * 180.0 / ckt::kPi; };  // degrees
    auto over   = [&](Runner& r) {
        most = std::max(most, static_cast<double>(r.l.engine()->steps()) / r.l.time());
        if (!r.l.error().empty() || !r.l.events().empty()) bad += " " + r.s.title + ": " + r.l.error() + (r.l.events().empty() ? "" : r.l.events()[0].text) + ";";
    };
    {
        Runner            r("lock");
        const std::string keys = "123A456B789C*0#D";
        auto              strikes = [&](const char* which) {
            for (const char* k = which; *k; ++k) holds(r, "KP1", 1 + static_cast<int>(keys.find(*k))), r.go(0.06), holds(r, "KP1", 0), r.go(0.06);
        };
        auto shows = [&](const char* first, const char* second) {
            std::string a = first, b = second;
            a.resize(16, ' '), b.resize(16, ' ');
            reads("lock", r.l.device(r.at("U1"))->screen()->words, a + "\n" + b);
        };
        r.go(0.6);
        const double shut = turned(r, "SV1");
        strikes("12*2580"), shows("The code, then #", "****");
        strikes("#"), r.go(0.6), shows("Open", "for 4 seconds"), check("lock", "the bolt's degrees", turned(r, "SV1") - shut, 83.5, 2.0);  // (Servo.h: 90 degrees are 928 microseconds)
        r.go(4.0), shows("The code, then #", ""), check("lock", "shut again", turned(r, "SV1"), shut, 0.5);
        for (int k = 0; k < 2; ++k) strikes("7#"), shows("Wrong", ""), r.go(1.2);
        strikes("7#"), shows("Wrong: now wait", "10"), r.go(9.5), shows("Wrong: now wait", "1"), r.go(1.0), shows("The code, then #", "");
        // Row 1 follows column 1 while the 1 is down, and no other one.
        holds(r, "KP1", 1), r.go(0.2);
        check("lock", "row 1 at its lowest", r.of("V(row1)").low, 0.0, 0.2), check("lock", "times a second", r.of("V(row1)").hertz, r.of("V(column1)").hertz, 2.0);
        holds(r, "KP1", 2), r.go(0.2), check("lock", "row 1 falls with column 2", r.of("V(row1)").low, 0.0, 0.2);
        holds(r, "KP1", 5), r.go(0.2), check("lock", "row 1 with a key of row 2", r.of("V(row1)").low, 5.0, 0.1), over(r);
    }
    {
        Runner r("knob");
        auto   lit = [&](const char* when, int place, int number, std::uint32_t colour) {
            const std::vector<std::uint32_t>& dots  = screenOf(r.l).dots;
            int                               wrong = dots.size() == 24 ? 0 : 24;
            for (int k = 0; k < 24 && !wrong; ++k) wrong += dots[static_cast<size_t>(k)] != ((place - k + 24) % 24 <= number ? colour : 0u);
            check("knob", when, wrong, 0.0, 0.0);
        };
        r.go(0.5), lit("wrong lights at first", 0, 5, 0x000f2d);
        r.put("EN1", "turned", 7.0), r.go(0.3), lit("wrong lights after 7 clicks", 7, 5, 0x000f2d);
        r.put("EN1", "turned", -1.0), r.go(0.3), lit("wrong lights a click before the start", 23, 5, 0x000f2d);
        r.press("EN1", true), r.go(0.2), r.press("EN1", false), r.go(0.1), r.put("EN1", "turned", 2.0), r.go(0.3), lit("wrong lights in another colour", 23, 5, 0x070035);
        r.press("EN1", true), r.go(0.2), r.press("EN1", false), r.go(0.1), r.put("EN1", "turned", 5.0), r.go(0.3), lit("wrong lights, more of them", 23, 8, 0x070035);
        reads("knob", r.printed("PICO1"), "The knob sets their colour\nThe knob sets how many there are\n"), over(r);
    }
    {
        Runner r("stick");
        r.go(0.5);
        const double a = turned(r, "SV1"), b = turned(r, "SV2");
        holds(r, "JS1", 1, 0.6, 0.0), r.go(0.5), holds(r, "JS1", 0), r.go(0.5);
        const double there = turned(r, "SV1");  // 24.6 times a loop: 3 * 0.615 degrees, and 0.928 of the servo's for each
        check("stick", "degrees in half a second", there - a, 42.0, 2.5), check("stick", "the other servo", turned(r, "SV2"), b, 0.1);
        r.go(1.0), check("stick", "it stays", turned(r, "SV1"), there, 0.1);
        holds(r, "JS1", 1, 0.0, -1.0), r.go(1.5), holds(r, "JS1", 0), r.go(0.2), check("stick", "to its end", turned(r, "SV2") - b, -83.5, 2.5);
        r.press("JS1", true), r.go(0.3), r.press("JS1", false), r.go(0.5), check("stick", "back in the middle", turned(r, "SV1"), a, 1.5), check("stick", "and the other", turned(r, "SV2"), b, 1.5), over(r);
    }
    {
        Runner r("watch");
        r.go(3.0), reads("watch", r.printed("PI1"), "Ready\n"), check("watch", "mA of the light", 1e3 * r.l.through(r.at("D1")), 0.0, 1e-3);
        holds(r, "PIR1", 1), r.go(0.5), holds(r, "PIR1", 0), r.go(0.5);
        const Computer& pi = *r.l.computer(r.at("PI1"));
        reads("watch", r.printed("PI1"), "Ready\n12:00:03 visitor1.jpg\n"), check("watch", "mA of the light", 1e3 * r.l.through(r.at("D1")), 6.0, 1.5);
        const Windows* const all  = pi.program().windows();
        const bool           open = all && all->all().size() == 1 && all->all()[0].title == "The last visitor" && all->all()[0].is && all->all()[0].is->w == 640;
        check("watch", "windows with the picture", open, 1.0, 0.0);
        r.go(3.5), check("watch", "mA when all is quiet", 1e3 * r.l.through(r.at("D1")), 0.0, 1e-3), over(r);
    }
    {
        Runner       r("steps");
        const double turn = 32.0 * 63.68395;
        auto         place = [&] { return r.seen("M1", kAngle2) / (2.0 * ckt::kPi) * turn; };                        // steps
        auto         meant = [](double knob) { return knob * 15.28; };  // from per cent: it stops as soon as no more than 3 steps are missing, and a reading may be one off
        r.go(3.0), check("steps", "steps", place(), meant(60.0) - 3.0, 2.5), check("steps", "lost", r.seen("M1", kLevel), 0.0, 0.0);
        r.put("RV1", "turn", 20.0), r.go(2.5), check("steps", "steps back", place(), meant(20.0) + 3.0, 2.5), check("steps", "lost on the way back", r.seen("M1", kLevel), 0.0, 0.0);
        r.put("M1", "load", 60.0), r.put("RV1", "turn", 40.0), r.go(0.5), r.put("M1", "load", 0.0), r.go(1.5);
        const double lost = r.seen("M1", kLevel);
        check("steps", "lost under 60 mN m", lost, 0.5 * 10.0 / 60.0 * 2038.0, 12.0), check("steps", "steps in the end", place(), meant(40.0) - 3.0 - lost, 2.5), over(r);
    }
    {
        // The knob in jerks, as a hand turns it with the wheel: on, back, and often before the motor is there. Without a load it keeps up.
        Runner       r("steps");
        std::mt19937 dice(4);
        auto         pick = [&](int from, int to) { return from + static_cast<int>(dice() % static_cast<unsigned>(to - from + 1)); };
        double       knob = 20.0;
        r.put("RV1", "turn", knob), r.go(1.2);
        for (int jerk = 0; jerk < 25; ++jerk) {
            const int ticks = pick(1, 14), frames = pick(1, 5);
            double    way   = pick(0, 1) ? 1.0 : -1.0;
            if (knob + way * ticks > 95.0 || knob + way * ticks < 5.0) way = -way;
            for (int k = 0; k < ticks; ++k) r.put("RV1", "turn", knob += way), r.go(frames / 60.0);
            r.go(pick(1, 30) / 60.0);
        }
        check("steps", "lost while the knob jerks", r.seen("M1", kLevel), 0.0, 0.0);
    }
    {
        for (const double load : {0.0, 200.0})
            for (const double amps : {1.0, 1.5}) {
                if (load == 0.0 && amps > 1.0) continue;
                Runner r("axis");
                r.put("M1", "load", load), r.put("U1", "amps", amps), r.go(1.5);
                const double first = turned(r, "M1") + 360.0 * std::floor(r.seen("M1", kAngle2) / (2.0 * ckt::kPi) + 1e-4), lost = r.seen("M1", kLevel);
                r.go(1.0);
                const double second = r.seen("M1", kAngle2) * 180.0 / ckt::kPi;
                if (load > 0.0 && amps < 1.2) check("axis", "steps lost at 1 A", lost, 200.0, 0.0), check("axis", "degrees at 1 A", first, 0.9, 1.0);
                else check("axis", "steps lost", lost, 0.0, 0.0), check("axis", "degrees after one turn", first, 360.9, 0.5), check("axis", "degrees after half of it back", second, 180.9, 0.5);
                over(r);
            }
        // Without the wire to MS2 each step is a half one.
        Runner r("axis");
        Spot   at;
        if (!r.s.pinAt("U1.MS2", at)) bad += " axis: no MS2;";
        r.s.wires.erase(std::remove_if(r.s.wires.begin(), r.s.wires.end(), [&](const Wire& w) { return w.pts.front() == at || w.pts.back() == at; }), r.s.wires.end());
        r.l.update(r.s), r.go(1.5), check("axis", "degrees in half steps", r.seen("M1", kAngle2) * 180.0 / ckt::kPi, 4.0 * 360.0 + 0.9, 0.5), check("axis", "half steps lost", r.seen("M1", kLevel), 0.0, 0.0), over(r);
    }
    if (most > 25000.0) bad += say(" %.0f steps of the engine for a second;", most);
    result(bad.empty(), "The six ready circuits do what their texts say", bad.empty() ? say("%d values as they should be; %.0f steps of the engine for a second at most", done, most) : bad.substr(1, 900));
}

// ---- Typical mistakes -------------------------------------------------------------------------------------------------------------------------
void testControlMistakes() {
    Mistakes          m;
    const std::string knob = "void setup() { pinMode(2, INPUT%s); pinMode(3, INPUT%s); }\nvoid loop() { digitalRead(2); digitalRead(3); delay(1); }\n";
    auto              asks = [&](const char* how) { return say(knob.c_str(), how, how); };
    {
        Handled h(Is::Uno, asks(""));
        h.with(Is::Encoder, "EN1", "SW=2 GND=GND CLK=X DT=Y +=VDD");
        m.look("a button without a pull-up", h.r.done(), "Nothing holds PC1.2 while SW of EN1 is open", 0.05, false);
    }
    {
        Handled h(Is::Uno, asks(""));
        h.with(Is::Button, "S1", "1=2 2=GND");
        m.look("the same with a push button", h.r.done(), "Nothing holds PC1.2 while S1 is open", 0.05, false);
    }
    {
        Handled h(Is::Uno, asks(""));
        h.with(Is::Encoder, "EN1", "CLK=2 DT=~3 GND=GND SW=X");
        m.look("an encoder whose + is loose", h.r.done(), "Nothing holds PC1.2 while CLK of EN1 is open", 0.05, false);
    }
    {
        Handled h(Is::Uno, asks(""));
        h.with(Is::Encoder, "EN1", "CLK=2 GND=GND +=VDD");
        m.look("half an encoder", h.r.done(), "DT of EN1 is not connected", 0.05, false);
    }
    {
        Handled h(Is::Uno, "void setup() { for (int p = 6; p < 10; p++) pinMode(p, INPUT); for (int p = 2; p < 6; p++) { pinMode(p, OUTPUT); digitalWrite(p, HIGH); } }\nvoid loop() { digitalRead(6); delay(1); }\n");
        h.with(Is::Keypad, "KP1", kPadUno);
        m.look("a keypad without pull-ups", h.r.done(), "Nothing lifts the rows of KP1", 0.05, false);
    }
    {
        Handled h(Is::Esp32, "from machine import Pin, ADC\nimport time\na = ADC(Pin(34))\nwhile True:\n    a.read()\n    time.sleep(0.01)\n");
        h.with(Is::Joystick, "JS1", "+5V=V5 GND=GND VRx=D34");
        m.look("a joystick at 5 V", h.r.done(), "JS1 gives 4.7 V", 0.05, false);
    }
    {
        Handled h(Is::Pi4, "import time\nwhile True: time.sleep(0.1)\n");
        h.with(Is::Joystick, "JS1", "+5V=VDD GND=GND VRx=GPIO17");
        m.look("a joystick at a Raspberry Pi", h.r.done(), "VRx of JS1 leads to PC1.GPIO17, which only tells high from low", 0.05, false);
    }
    {
        Handled h(Is::Uno, "void setup() { pinMode(8, OUTPUT); digitalWrite(8, HIGH); }\nvoid loop() { delay(1); }\n");
        h.with(Is::GearStepper, "M1", "blue=8 red=GND");
        m.look("a motor at a pin", h.r.done(), "PC1.8 carries", 0.1, false);
    }
    const std::string runs = "void setup() { pinMode(3, OUTPUT); }\nvoid loop() { digitalWrite(3, HIGH); delay(2); digitalWrite(3, LOW); delay(2); }\n";
    auto              driver = [&](const std::string& program, const char* reset, const char* more = "", Draft::Values values = {}, Draft::Values motor = {}) {
        Handled h(Is::Uno, program);
        h.with(Is::Supply, "V1", "+=VM -=GND", {{"volts", 12.0}, {"amps", 3.0}}).with(Is::Stepper, "M1", "A+=AP A-=AM B+=BP B-=BM", motor);
        h.with(Is::A4988, "U1", std::string("STEP=~3 DIR=GND VDD=VDD VMOT=VM GND=GND 1A=AP 1B=AM 2A=BP 2B=BM ") + reset + more, values);
        return h.r.done();
    };
    m.look("RESET in the air", driver(runs, ""), "RESET of U1 hangs in the air", 0.05, true, [](const Live& l) { return std::fabs(l.amps(placeOf(l.sheet(), "U1"), 12)) > 0.5; });
    m.look("no capacitor", driver(runs, "RESET=RS SLEEP=RS"), "No capacitor stands beside VMOT", 0.05, false);
    m.look("too large a limit", driver(runs, "RESET=RS SLEEP=RS", "", {{"amps", 1.8}, {"sink", 1.0}}, {{"amps", 0.4}, {"ohms", 30.0}}), "U1 lets 1.8 A through M1", 0.05, true, [](const Live& l) { return partOf(const_cast<Sheet&>(l.sheet()), "U1").get("amps") == 0.4; });
    m.look("steps that come too quickly", driver("void setup() { pinMode(3, OUTPUT); }\nvoid loop() { digitalWrite(3, HIGH); delayMicroseconds(100); digitalWrite(3, LOW); delayMicroseconds(100); }\n", "RESET=RS SLEEP=RS"), "M1 has lost", 0.4, false);
    result(m.bad.empty(), "Mistakes with controls and motors are found", say("%d kinds found, %d of them mended%s", m.found, m.mended, m.bad.c_str()));
}

// ---- What is destroyed, held in reset, or gets too little -----------------------------------------------------------------------------------
// The rest of the circuit goes on as quickly as before. (A part that finds in every step that something has happened, and then does nothing about it, would
// make the engine creep; and so would one that wakes up and falls asleep again a billion times a second.)
void testDestroyed() {
    std::string bad;
    long long   most  = 0;
    int         tries = 0;
    const auto  look  = [&](const std::string& what, Handled& h, const char* dead) {
        h.begin(0.01);
        for (double until = 0.01; until < 0.075; until += 0.01) {
            const long long from = h.l.engine()->steps();
            while (h.l.time() < until - 1e-9 && h.l.engine()->steps() < from + 20000) h.l.run(2e-5, kPatience);
            most = std::max(most, h.l.engine()->steps() - from);
            if (h.l.time() > until - 1e-6) continue;
            bad += " " + what + ": time stands still;";
            break;
        }
        std::string burnt;
        for (size_t k = 0; k < h.s.parts.size(); ++k)
            if (const Device* d = h.l.device(static_cast<int>(k)); d && d->burnt) burnt += h.s.parts[k].name;
        if (burnt != dead) bad += " " + what + ": destroyed is \"" + burnt + "\";";
        ++tries;
    };
    const std::string idles = "void setup() {}\nvoid loop() { delay(1); }\n", sleeps = "import time\nwhile True:\n    time.sleep(0.001)\n";
    for (const Is is : {Is::Uno, Is::Nano, Is::Pi5, Is::Pi4, Is::PiZero, Is::Pico, Is::Esp32}) {
        const std::string& program = is == Is::Uno || is == Is::Nano ? idles : sleeps;
        const std::string  name    = boardOf(is).name;
        Handled            five(is, program);
        five.r.join("PC1.3V3", "V5"), look(name + ", 5 V at its 3.3 V pin", five, is == Is::Uno || is == Is::Nano ? "" : "PC1");  // (these two do not live on it)
        if (is == Is::Esp32) continue;  // (its regulator stands 9 V)
        Handled nine(is, program);
        nine.with(Is::Supply, "V1", "+=V5 -=GND", {{"volts", 9.0}, {"amps", 3.0}}), look(name + ", 9 V at its 5 V pin", nine, "PC1");
    }
    for (const auto& [motor, logic] : {std::pair{12.0, 7.0}, {45.0, 5.0}}) {
        Handled h(Is::Uno, idles);
        h.with(Is::Supply, "V1", "+=VM -=GND", {{"volts", motor}, {"amps", 3.0}}).with(Is::Supply, "V2", "+=VL -=GND", {{"volts", logic}, {"amps", 1.0}});
        h.with(Is::A4988, "U1", "STEP=~3 DIR=GND VDD=VL VMOT=VM GND=GND RESET=RS SLEEP=RS"), look(say("A4988 at %.0f and %.0f V", motor, logic), h, "U1");
    }
    // Held in reset by one of its two pins, while the other one stands at 5 V.
    Handled    h(Is::Nano, idles);
    const Part nano = partOf(h.r.d.sheet, "PC1");  // (a copy: the labels make the sheet's list longer)
    bool       held = false;
    for (size_t k = 0; k < nano.kind().pins.size(); ++k) {
        const Spot at = nano.pin(static_cast<int>(k));
        if (std::string(nano.kind().pins[k].name) == "RST") h.r.d.label(std::exchange(held, true) ? "RB" : "RA", at.x, at.y);
    }
    h.with(Is::Resistor, "R1", "1=RA 2=GND", {{"ohms", 10.0}}).with(Is::Resistor, "R2", "1=RB 2=V5", {{"ohms", 10000.0}}), look("a Nano held at one RST pin", h, "");
    // A driver whose VDD somebody forgot: only what comes in through SLEEP feeds it, and that is not enough to be awake.
    Handled trickle(Is::Uno, idles);
    trickle.with(Is::Supply, "V1", "+=VM -=GND", {{"volts", 12.0}, {"amps", 3.0}}).with(Is::A4988, "U1", "STEP=~3 DIR=GND VMOT=VM GND=GND RESET=V5 SLEEP=V5"), look("an A4988 without VDD", trickle, "");
    result(bad.empty() && most < 5000, "Destroyed, held in reset or hardly fed: the rest goes on as quickly as before", say("%d boards and drivers; at most %lld steps for 10 ms", tries, most) + bad.substr(0, 700));
}

}  // namespace
