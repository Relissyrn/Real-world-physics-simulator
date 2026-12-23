// =============================================================================
//  hw/bench.hpp  -  what is on the hardware bench: parts, wires and the program
// =============================================================================
//  A Bench is a document: the parts (from the catalogue, their numbers changed or
//  not), where they lie on the board, the wires between their ports, and the
//  program its computer runs. It can be written as text and read back.
//
//  The rules of the ports are here too, and what makes the bench quick to use:
//    connect    plugs a wire in where it fits, and says why where it does not
//    wireUp     connects a new part to what is there
//    swapPart   puts another part of its kind in a part's place, wires and all
//    complete   adds what is missing for the motors to run
//    tidy       lays the board out from the power supply to the pendulum
// =============================================================================
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "../pendulum_physics.hpp"
#include "parts.hpp"

namespace hw {

struct Part {
    int    id   = 0;
    int    item = 0;  // in kCatalogue
    double v[kMaxFields] = {};
    float  x = 0.0f, y = 0.0f;  // on the board: its card's top left corner

    const Item& info() const { return kCatalogue[item]; }
};

// ---- Ports and wires --------------------------------------------------------------------------
// A wire goes from an output to the input that fits it.
enum Port {
    oPower, iPower,        // a supply to a driver, a servo or the computer
    oControl, iControl,    // the computer to a driver or a servo
    oPhaseA, oPhaseB, iPhase,  // a driver's channels to a motor
    oShaft, iShoulder, iElbow,  // a motor, servo or sensor to one of the pendulum's joints
    oSignal, iSignal,      // an encoder or a sensor to the computer
    kPortCount
};
inline const char* portKey(int port) {
    static const char* const keys[kPortCount] = {"power", "power", "control", "control", "phase-a", "phase-b",
                                                 "phase", "shaft", "shoulder", "elbow", "signal", "signal"};
    return keys[port];
}
inline bool isOutput(int port) {
    return port == oPower || port == oControl || port == oPhaseA || port == oPhaseB || port == oShaft || port == oSignal;
}
inline bool mates(int out, int in) {
    switch (out) {
    case oPower:   return in == iPower;
    case oControl: return in == iControl;
    case oPhaseA:
    case oPhaseB:  return in == iPhase;
    case oShaft:   return in == iShoulder || in == iElbow;
    case oSignal:  return in == iSignal;
    default:       return false;
    }
}

struct Wire {
    int from = 0, out = 0;  // a part's id, and its output
    int to = 0, in = 0;
};
inline bool operator==(const Wire& a, const Wire& b) { return a.from == b.from && a.out == b.out && a.to == b.to && a.in == b.in; }

// ---- The program ------------------------------------------------------------------------------------
enum Mode { mOff, mHold, mBalance, mFollow, mManual, kModeCount };
inline const char* modeKey(int mode) {
    static const char* const keys[kModeCount] = {"off", "hold", "balance", "follow", "manual"};
    return keys[mode];
}

enum ProgramField {
    gTarget1, gTarget2, gSpeed, gSwing1, gSwing2, gBeat, gPhase, gManual1, gManual2, gEffort, gRate, gFilter,
    gKp1, gKi1, gKd1, gKp2, gKi2, gKd2, gFields
};
inline const Field kProgramFields[gFields] = {
    {"target1", "Arm 1 at", uDegree, -180.0, 180.0, false, true, "Where arm 1 is to be: 0 hangs down, 180 points up."},
    {"target2", "Arm 2 at", uDegree, -180.0, 180.0, false, true, "Where arm 2 is to be, from straight down, whatever arm 1 does."},
    {"speed", "Move at", uDegreePerSecond, 10.0, 1500.0, true, true, "How fast the program moves the target from one pose to the next. It speeds up and slows down gently."},
    {"swing1", "Arm 1 swings", uDegree, 0.0, 180.0, false, true, "To either side of its middle."},
    {"swing2", "Arm 2 swings", uDegree, 0.0, 180.0, false, true, "To either side of its middle."},
    {"beat", "Beat", uHertz, 0.05, 5.0, true, true, "Swings a second."},
    {"phase", "Arm 2 later by", uDegree, -180.0, 180.0, false, true, "Of a whole swing: 0 moves both together, 180 against each other."},
    {"manual1", "Shoulder", uPercent, -100.0, 100.0, false, true, "Of the voltage or the torque its motor can take, straight from this slider."},
    {"manual2", "Elbow", uPercent, -100.0, 100.0, false, true, "Of the voltage or the torque its motor can take, straight from this slider."},
    {"effort", "Strength", uPercent, 5.0, 100.0, false, true, "The share of the motors' torque the program may use."},
    {"rate", "Control loop", uHertz, 20.0, 4000.0, true, true,
     "How often the computer reads the sensors, does its sums and sets the motors. It may not manage as many as asked."},
    {"filter", "Speed filter", uHertz, 2.0, 1000.0, true, true,
     "The speeds are worked out from the angles, and smoothed by this. Lower is smoother but later; too late, and the arm shakes."},
    {"kp1", "Shoulder stiffness", uKp, 0.01, 5000.0, true, true, "Torque for each radian away from the target (Kp)."},
    {"ki1", "Shoulder integral", uKi, 0.0, 5000.0, false, true, "Torque that builds up for as long as it is away (Ki): it takes out a steady error."},
    {"kd1", "Shoulder damping", uKd, 0.0001, 500.0, true, true, "Torque against its speed (Kd): it stops the arm from swinging about the target."},
    {"kp2", "Elbow stiffness", uKp, 0.01, 5000.0, true, true, "Torque for each radian away from the target (Kp)."},
    {"ki2", "Elbow integral", uKi, 0.0, 5000.0, false, true, "Torque that builds up for as long as it is away (Ki): it takes out a steady error."},
    {"kd2", "Elbow damping", uKd, 0.0001, 500.0, true, true, "Torque against its speed (Kd): it stops the arm from swinging about the target."},
};

struct Program {
    int    mode     = mHold;
    bool   autoTune = true;   // the gains are worked out from the parts; false: as set below
    bool   model    = true;   // feed-forward: it knows the arms' masses, and carries their weight itself
    bool   protect  = true;   // it eases off before a winding gets too hot, and spares the gears
    double g[gFields] = {90, 90, 240, 40, 60, 0.5, 90, 0, 0, 100, 1000, 25, 20, 10, 1, 5, 2, 0.2};
};

// ---- The bench ------------------------------------------------------------------------------------------
constexpr float kCardW = 190.0f, kCardH = 66.0f;  // a part's card on the board
constexpr float kGrid  = 10.0f;

struct Bench {
    std::vector<Part> parts;  // [0] is the pendulum
    std::vector<Wire> wires;
    Program           program;
    int               nextId = 1;

    Bench() { parts.push_back(Part{}); }

    const Part* find(int id) const {
        for (const Part& p : parts)
            if (p.id == id) return &p;
        return nullptr;
    }
    Part* find(int id) { return const_cast<Part*>(static_cast<const Bench*>(this)->find(id)); }
    const Part* computer() const {
        for (const Part& p : parts)
            if (p.info().kind == kComputer) return &p;
        return nullptr;
    }
    // The wire in an input, or out of an output that takes one only; null: none.
    const Wire* into(int id, int in) const {
        for (const Wire& w : wires)
            if (w.to == id && w.in == in) return &w;
        return nullptr;
    }
    const Wire* outOf(int id, int out) const {
        for (const Wire& w : wires)
            if (w.from == id && w.out == out) return &w;
        return nullptr;
    }
    // The joint a part is on (0 the shoulder, 1 the elbow, -1 neither), and what is on a joint.
    int jointOf(int id) const {
        const Wire* w = outOf(id, oShaft);
        return w ? (w->in == iElbow ? 1 : 0) : -1;
    }
    const Part* onJoint(int joint, bool sensor) const {
        for (const Wire& w : wires)
            if (w.out == oShaft && w.in == (joint ? iElbow : iShoulder))
                if (const Part* p = find(w.from); p && (p->info().kind == kSensor) == sensor) return p;
        return nullptr;
    }
    const Part* actuator(int joint) const { return onJoint(joint, false); }
    const Part* sensor(int joint) const { return onJoint(joint, true); }
};

inline Part makePart(int item) {
    Part p;
    p.item = item;
    std::copy(kCatalogue[item].v, kCatalogue[item].v + kMaxFields, p.v);
    return p;
}

// The ports a part has, inputs first.
inline int portsOf(const Part& p, int out[6]) {
    int n = 0;
    switch (p.info().kind) {
    case kPendulum: out[n++] = iShoulder; out[n++] = iElbow; break;
    case kMotor:
        out[n++] = iPhase;
        if (p.v[aCounts] > 0.0) out[n++] = oSignal;
        out[n++] = oShaft;
        break;
    case kServo: out[n++] = iPower; out[n++] = iControl; out[n++] = oShaft; break;
    case kDriver:
        out[n++] = iPower;
        out[n++] = iControl;
        out[n++] = oPhaseA;
        if (p.v[dChannels] > 1.5) out[n++] = oPhaseB;
        break;
    case kComputer: out[n++] = iPower; out[n++] = iSignal; out[n++] = oControl; break;
    case kSensor:   out[n++] = oSignal; out[n++] = oShaft; break;
    case kPower:    out[n++] = oPower; break;
    default: break;
    }
    return n;
}
inline bool hasPort(const Part& p, int port) {
    int       ports[6];
    const int n = portsOf(p, ports);
    return std::find(ports, ports + n, port) != ports + n;
}

// ---- Wiring ---------------------------------------------------------------------------------------------
// The driver a motor needs.
inline bool driverSuits(const Item& driver, const Item& motor) {
    switch (motor.type) {
    case tBrushed:   return driver.type == tBridge || driver.type == tAmplifier;
    case tBrushless: return driver.type == tFoc || driver.type == tAmplifier;
    case tStepper:   return driver.type == tChopper;
    default:         return false;
    }
}
inline const char* driverNeeded(const Item& motor) {
    return motor.type == tStepper ? "A stepper motor needs a stepper driver, like the TMC2209"
         : motor.type == tBrushless ? "A brushless motor needs a brushless driver, like the moteus or the ESCON"
                                    : "A brushed motor needs an H-bridge, like the VNH5019 or the L298N";
}
// The voltage a supply may reach: a lithium battery is a sixth above its nominal voltage when full.
inline double fullVolts(const Part& supply) {
    const int type = supply.info().type;
    return supply.v[pVolts] * (type == tLipo ? 4.2 / 3.7 : type == tNimh ? 1.4 / 1.2 : 1.0);
}
inline bool supplySuits(const Part& supply, const Item& consumer) {
    return supply.v[pVolts] >= consumer.vMin && fullVolts(supply) <= consumer.vMax * 1.001;
}

inline void unplug(Bench& b, const Wire& w) {
    b.wires.erase(std::remove(b.wires.begin(), b.wires.end(), w), b.wires.end());
}

// Why a wire cannot go there (null: it can). The ends may be given either way round.
inline const char* refuses(const Bench& b, int a, int pa, int c, int pc) {
    if (a == c) return "A part cannot be wired to itself";
    if (!isOutput(pa)) {
        std::swap(a, c);
        std::swap(pa, pc);
    }
    const Part *from = b.find(a), *to = b.find(c);
    if (!from || !to || !hasPort(*from, pa) || !hasPort(*to, pc)) return "There is nothing to plug it into";
    if (!mates(pa, pc)) {
        switch (pa) {
        case oPower:   return "Power goes to a driver, a servo or a computer";
        case oControl: return "The computer controls drivers and servos, not motors directly";
        case oShaft:   return "A shaft goes to the shoulder or the elbow";
        case oSignal:  return "A sensor's signal goes to the computer";
        case oPhaseA:
        case oPhaseB:  return "A driver's channel goes to a motor";
        default:       return "These two do not fit";
        }
    }
    if (pc == iPhase && !driverSuits(from->info(), to->info())) return driverNeeded(to->info());
    return nullptr;
}

// Plugs a wire in. What was in its way is unplugged: an input takes one wire (the computer's signal
// input any number), a joint one motor and one sensor. Null: done; else why it does not fit.
inline const char* connect(Bench& b, int a, int pa, int c, int pc) {
    if (const char* why = refuses(b, a, pa, c, pc)) return why;
    if (!isOutput(pa)) {
        std::swap(a, c);
        std::swap(pa, pc);
    }
    const bool         sensor = b.find(a)->info().kind == kSensor;
    std::vector<Wire>& w      = b.wires;
    w.erase(std::remove_if(w.begin(), w.end(),
                           [&](const Wire& o) {
                               const bool sameIn  = o.to == c && o.in == pc, sameOut = o.from == a && o.out == pa;
                               if (sameIn && sameOut) return true;
                               if (sameOut && (pa == oPhaseA || pa == oPhaseB || pa == oShaft || pa == oSignal)) return true;
                               if (!sameIn || pc == iSignal) return false;
                               if (pc != iShoulder && pc != iElbow) return true;
                               const Part* p = b.find(o.from);
                               return p && (p->info().kind == kSensor) == sensor;
                           }),
            w.end());
    w.push_back({a, pa, c, pc});
    return nullptr;
}

// Unplugs the wires whose ports are gone (a part was swapped, or its channels changed).
inline void dropLooseWires(Bench& b) {
    std::vector<Wire>& w = b.wires;
    w.erase(std::remove_if(w.begin(), w.end(),
                           [&](const Wire& o) {
                               const Part *from = b.find(o.from), *to = b.find(o.to);
                               return !from || !to || !hasPort(*from, o.out) || !hasPort(*to, o.in) || !mates(o.out, o.in) ||
                                      (o.in == iPhase && !driverSuits(from->info(), to->info()));
                           }),
            w.end());
}

// How a servo with stops is mounted on a joint unless told otherwise, by the middle of its range: on the shoulder
// sideways, so that it can hang down and point up; on the elbow in line with arm 1.
inline double usualMiddle(int joint) { return joint == 1 ? 0.0 : 90.0; }

// Puts a motor, servo or sensor on a joint.
inline const char* mount(Bench& b, int id, int joint) {
    const bool  moved = b.jointOf(id) != joint;
    const char* why   = connect(b, id, oShaft, 0, joint ? iElbow : iShoulder);
    if (Part* p = b.find(id); p && !why && moved && p->info().kind == kServo && fieldApplies(p->info(), aCentre)) p->v[aCentre] = usualMiddle(joint);
    return why;
}

// Connects part `id` to what is there, where it has nothing yet: to `joint` if it is one that goes on a joint
// (-1: to one without a motor, or a sensor, if there is one).
inline void wireUp(Bench& b, int id, int joint = -1) {
    const Part* me = b.find(id);
    if (!me) return;
    const Item& it = me->info();
    const Part* pc = b.computer();
    auto freeOut = [&](const Part& driver) {
        return !b.outOf(driver.id, oPhaseA) ? int{oPhaseA} : hasPort(driver, oPhaseB) && !b.outOf(driver.id, oPhaseB) ? int{oPhaseB} : -1;
    };
    auto power = [&](const Part& consumer) {  // from a supply that suits it
        if (b.into(consumer.id, iPower)) return;
        for (const Part& s : b.parts)
            if (s.info().kind == kPower && supplySuits(s, consumer.info())) {
                connect(b, s.id, oPower, consumer.id, iPower);
                return;
            }
    };
    if (it.kind == kMotor || it.kind == kServo || it.kind == kSensor) {
        const bool sensor = it.kind == kSensor;
        if (joint < 0 && !b.outOf(id, oShaft)) joint = !b.onJoint(0, sensor) ? 0 : !b.onJoint(1, sensor) ? 1 : -1;
        if (joint >= 0) mount(b, id, joint);
        if (pc && hasPort(*me, oSignal) && !b.outOf(id, oSignal)) connect(b, id, oSignal, pc->id, iSignal);
    }
    if (it.kind == kMotor && !b.into(id, iPhase)) {
        for (const Part& d : b.parts)
            if (d.info().kind == kDriver && driverSuits(d.info(), it) && freeOut(d) >= 0) {
                connect(b, d.id, freeOut(d), id, iPhase);
                break;
            }
    }
    if (it.kind == kServo || it.kind == kDriver) {
        power(*me);
        if (pc && !b.into(id, iControl)) connect(b, pc->id, oControl, id, iControl);
    }
    if (it.kind == kDriver) {
        for (const Part& m : b.parts)
            if (m.info().kind == kMotor && !b.into(m.id, iPhase) && driverSuits(it, m.info()) && freeOut(*me) >= 0)
                connect(b, id, freeOut(*me), m.id, iPhase);
    }
    if (it.kind == kComputer) {
        for (const Part& p : b.parts) {
            const int k = p.info().kind;
            if ((k == kDriver || k == kServo) && !b.into(p.id, iControl)) connect(b, id, oControl, p.id, iControl);
            if (hasPort(p, oSignal) && !b.outOf(p.id, oSignal)) connect(b, p.id, oSignal, id, iSignal);
        }
    }
    if (it.kind == kPower) {
        for (const Part& p : b.parts)
            if (p.info().kind == kDriver || p.info().kind == kServo) power(p);
    }
}

// ---- Placing -----------------------------------------------------------------------------------------------
inline float snapped(float v) { return kGrid * std::round(v / kGrid); }
inline int   columnOf(int kind) {
    return kind == kPower || kind == kComputer ? 0 : kind == kDriver ? 1 : kind == kPendulum ? 3 : 2;
}
constexpr float kColumn = 250.0f, kRow = 80.0f;  // between cards laid out by tidy

inline bool overlaps(const Bench& b, float x, float y, int except) {
    for (const Part& p : b.parts)
        if (p.id != except && std::fabs(p.x - x) < kCardW + 8.0f && std::fabs(p.y - y) < kCardH + 4.0f) return true;
    return false;
}

// Lays the board out from left to right: power and computer, drivers, motors, the pendulum. What belongs to
// the shoulder is above what belongs to the elbow.
inline void tidy(Bench& b) {
    struct Place {
        int    id, column;
        double order;
    };
    std::vector<Place> places;
    for (const Part& p : b.parts) {
        const int kind  = p.info().kind;
        double    order = p.id;
        int       joint = -1;
        if (kind == kMotor || kind == kServo || kind == kSensor) joint = b.jointOf(p.id);
        if (kind == kDriver)
            for (int out : {int{oPhaseB}, int{oPhaseA}})
                if (const Wire* w = b.outOf(p.id, out)) joint = b.jointOf(w->to);
        if (joint >= 0) order = 1000.0 * joint + (kind == kSensor ? 500.0 : 0.0) + p.id - 2000.0;
        if (kind == kComputer) order = 1e4;  // under the supplies
        places.push_back({p.id, columnOf(kind), order});
    }
    std::stable_sort(places.begin(), places.end(), [](const Place& a, const Place& c) { return a.order < c.order; });
    int rows[4] = {};
    for (const Place& p : places) ++rows[p.column];
    const int most = *std::max_element(rows, rows + 4);
    int       at[4] = {};
    for (const Place& p : places) {  // each column centred on the tallest
        Part* q = b.find(p.id);
        q->x    = kColumn * static_cast<float>(p.column);
        q->y    = snapped(kRow * (0.5f * static_cast<float>(most - rows[p.column]) + static_cast<float>(at[p.column]++)));
    }
}

// Puts a new part on the board: at (x, y), or in its kind's column where there is room. Not wired yet. A bench
// has one computer: another takes its place.
inline int swapPart(Bench& b, int id, int item);
inline int addPart(Bench& b, int item, bool placed = false, float x = 0.0f, float y = 0.0f) {
    if (kCatalogue[item].kind == kPendulum) return 0;
    if (kCatalogue[item].kind == kComputer)
        if (const Part* old = b.computer()) return swapPart(b, old->id, item);
    Part p = makePart(item);
    p.id   = b.nextId++;
    if (!placed) {
        const int column = columnOf(kCatalogue[item].kind);
        float     top    = 1e9f;
        x                = kColumn * static_cast<float>(column);
        for (const Part& o : b.parts) {
            top = std::min(top, o.y);
            if (columnOf(o.info().kind) == column) x = o.x;
        }
        for (y = top; overlaps(b, x, y, -1); y += kGrid) {}
    }
    p.x = snapped(x);
    p.y = snapped(y);
    b.parts.push_back(p);
    return p.id;
}

inline void removePart(Bench& b, int id) {
    if (id == 0) return;  // (the pendulum stays)
    b.wires.erase(std::remove_if(b.wires.begin(), b.wires.end(), [id](const Wire& w) { return w.from == id || w.to == id; }), b.wires.end());
    b.parts.erase(std::remove_if(b.parts.begin(), b.parts.end(), [id](const Part& p) { return p.id == id; }), b.parts.end());
}

// Another part in a part's place: it keeps the wires that fit it, and is wired up for the rest.
inline int swapPart(Bench& b, int id, int item) {
    Part* p = b.find(id);
    if (!p || id == 0 || kCatalogue[item].kind == kPendulum) return id;
    Part fresh = makePart(item);
    fresh.id   = p->id;
    fresh.x    = p->x;
    fresh.y    = p->y;
    const int joint = b.jointOf(id);
    if (fresh.info().kind == kServo && fieldApplies(fresh.info(), aCentre))  // (one mounted another way round stays so)
        fresh.v[aCentre] = p->info().kind == kServo && fieldApplies(p->info(), aCentre) ? p->v[aCentre] : usualMiddle(joint);
    *p = fresh;
    dropLooseWires(b);
    // A supply that no longer suits is unplugged, for a better one if there is one.
    if (const Wire* w = b.into(id, iPower)) {
        const Part* s = b.find(w->from);
        if (s && p->info().kind != kComputer && !supplySuits(*s, p->info())) {
            for (const Part& o : b.parts)
                if (o.info().kind == kPower && supplySuits(o, p->info())) {
                    connect(b, o.id, oPower, id, iPower);
                    break;
                }
        }
    }
    wireUp(b, id, joint);
    return id;
}

// ---- What is missing ----------------------------------------------------------------------------------------
// The angle of a joint is known to the computer from a sensor on it, or from the encoder of its motor or servo.
inline bool angleKnown(const Bench& b, int joint) {
    const Part* s = b.sensor(joint);
    if (s && b.outOf(s->id, oSignal)) return true;
    const Part* m = b.actuator(joint);
    if (!m) return false;
    if (m->info().kind == kServo) return m->info().type != tHobby && b.into(m->id, iControl);
    return m->v[aCounts] > 0.0 && b.outOf(m->id, oSignal);
}

// The voltage a driver or servo is best fed with: what its motor is made for.
inline double voltsFor(const Bench& b, const Part& consumer) {
    if (consumer.info().kind != kDriver) return consumer.v[aVolts];
    const Wire* w = b.outOf(consumer.id, oPhaseA);
    if (!w) w = b.outOf(consumer.id, oPhaseB);
    const Part* m = w ? b.find(w->to) : nullptr;
    return !m ? 12.0 : m->info().type == tStepper ? 24.0 : m->v[aVolts];
}
// What it draws from its supply at the most, about: a stalled motor's current, or a brushless motor's losses and power.
inline double drawOf(const Bench& b, const Part& consumer, double volts) {
    double sum = 0.0;
    auto   of  = [&](const Part& m, double most) {
        const double* v = m.v;
        if (m.info().type == tStepper) return 2.0 * v[aAmps] * v[aAmps] * v[aOhms] / volts;
        const double ohms = fieldApplies(m.info(), aOhms) ? v[aOhms] : v[aVolts] / v[aAmps], amps = std::min({most, v[aAmps], volts / ohms});
        return std::min(amps, (amps * amps * ohms + v[aTorque] * amps / v[aAmps] * std::min(8.0, 0.05 * v[aRpm])) / volts);
    };
    if (consumer.info().kind == kServo) sum = of(consumer, 1e9);
    if (consumer.info().kind == kDriver)
        for (int port : {int{oPhaseA}, int{oPhaseB}})
            if (const Wire* w = b.outOf(consumer.id, port)) sum += of(*b.find(w->to), consumer.v[dPeak]);
    return sum;
}
// The supply in the catalogue for it (-1: none), one that gives `watts` if there is one.
inline int supplyFor(const Bench& b, const Part& consumer, double watts = 0.0) {
    const double volts = voltsFor(b, consumer);
    int          best  = -1;
    double       gap   = 1e9;
    for (const char* key : {"bec6", "lipo3", "psu12-5", "psu24", "psu48", "lipo2", "lipo6", "aa4"}) {
        const int    item = findItem(key);
        const Part   s    = makePart(item);
        const double off  = std::fabs(s.v[pVolts] - volts) + (s.v[pAmps] * s.v[pVolts] < watts ? 100.0 : 0.0);
        if (supplySuits(s, consumer.info()) && off < gap) {
            gap  = off;
            best = item;
        }
    }
    return best;
}

// Adds what the motors on the joints need to run, and wires it; how many parts it added.
inline int complete(Bench& b) {
    int  added = 0;
    auto add   = [&](const char* key, int joint = -1) {
        const int id = addPart(b, findItem(key));
        wireUp(b, id, joint);
        ++added;
        return id;
    };
    // (Copies of the ids: adding a part moves the others in memory.)
    std::vector<int> ids;
    for (const Part& p : b.parts) ids.push_back(p.id);
    if (!b.computer()) add("teensy");
    for (int id : ids) wireUp(b, id);
    for (int id : ids) {
        const Part m = *b.find(id);
        if (m.info().kind != kMotor || b.into(id, iPhase)) continue;
        const char* key = "vnh5019";
        if (m.info().type == tStepper) key = m.v[aAmps] <= 2.0 ? "tmc2209" : "tb6600";
        else if (m.info().type == tBrushless) key = "moteus";
        else if (m.v[aVolts] > 18.0) key = "escon-50-5";
        else if (m.v[aAmps] <= 2.4) key = "tb6612";
        add(key);
    }
    ids.clear();
    for (const Part& p : b.parts) ids.push_back(p.id);
    for (int id : ids) {  // a supply for what has none
        const Part p = *b.find(id);
        if ((p.info().kind != kDriver && p.info().kind != kServo) || b.into(id, iPower)) continue;
        double amps = 0.0;  // (strong enough for all that will be wired to it)
        for (const Part& o : b.parts)
            if ((o.info().kind == kDriver || o.info().kind == kServo) && !b.into(o.id, iPower) && std::fabs(voltsFor(b, o) - voltsFor(b, p)) < 1.0)
                amps += drawOf(b, o, voltsFor(b, p));
        if (const int item = supplyFor(b, p, amps * voltsFor(b, p) / 1.1); item >= 0) add(kCatalogue[item].key);
    }
    for (int joint = 0; joint < 2; ++joint) {  // an angle sensor where the computer cannot know the angle
        const Part* m = b.actuator(joint);
        const bool  needed = m ? m->info().type != tHobby && m->info().type != tStepper : b.actuator(1 - joint) != nullptr;
        if (needed && !angleKnown(b, joint) && !b.sensor(joint)) add("as5048a", joint);
    }
    return added;
}

// Puts a motor's gears in another ratio: its torque and speed follow.
inline void setPartValue(Part& p, int field, double value) {
    const int kind = p.info().kind;
    if ((kind == kMotor || kind == kServo) && field == aGear && p.v[aGear] > 0.0 && value > 0.0) {
        const double k = value / p.v[aGear];
        p.v[aTorque] *= k;
        p.v[aRpm] /= k;
    }
    p.v[field] = value;
}

// ---- As text ---------------------------------------------------------------------------------------------------
//   part = 3 pololu-37d-70 480 80 torque=2.1        id, which part, where; the numbers that were changed
//   wire = 2 phase-a 3 phase
//   program = hold auto=1 model=1 protect=1 rate=1000 ...
inline std::string toText(const Bench& b) {
    std::string out;
    char        t[160];
    auto        add = [&](const char* key, double value) {
        std::snprintf(t, sizeof t, " %s=%.10g", key, value);
        out += t;
    };
    for (const Part& p : b.parts) {
        std::snprintf(t, sizeof t, "part = %d %s %.0f %.0f", p.id, p.info().key, p.x, p.y);
        out += t;
        int          n = 0;
        const Field* f = fieldsOf(p.info().kind, n);
        for (int i = 0; i < n; ++i)
            if (p.v[i] != p.info().v[i]) add(f[i].key, p.v[i]);
        out += '\n';
    }
    for (const Wire& w : b.wires) {
        std::snprintf(t, sizeof t, "wire = %d %s %d %s\n", w.from, portKey(w.out), w.to, portKey(w.in));
        out += t;
    }
    out += std::string("program = ") + modeKey(b.program.mode);
    add("auto", b.program.autoTune);
    add("model", b.program.model);
    add("protect", b.program.protect);
    for (int i = 0; i < gFields; ++i) add(kProgramFields[i].key, b.program.g[i]);
    return out + '\n';
}

// Reads lines as toText writes them (others are passed over). False: there is no part in it. `trouble` says what
// could not be used.
inline bool fromText(const std::string& text, Bench& out, std::string& trouble) {
    Bench b;
    bool  any = false;
    trouble.clear();
    auto words = [](const std::string& s) {
        std::vector<std::string> w;
        std::string              one;
        for (char c : s + " ") {
            if (c == ' ' || c == '\t' || c == '\r') {
                if (!one.empty()) w.push_back(one);
                one.clear();
            } else {
                one += c;
            }
        }
        return w;
    };
    auto number = [](const std::string& s, double& v) {
        char* end = nullptr;
        v         = std::strtod(s.c_str(), &end);
        return end != s.c_str() && *end == 0 && std::isfinite(v);
    };
    auto portOf = [](const std::string& key, bool output) {
        for (int i = 0; i < kPortCount; ++i)
            if (isOutput(i) == output && key == portKey(i)) return i;
        return -1;
    };
    // The numbers of "key=value" words, each kept within its field's range.
    auto read = [&](const std::vector<std::string>& w, size_t from, const Field* f, int n, double* v) {
        for (size_t i = from; i < w.size(); ++i) {
            const size_t eq = w[i].find('=');
            double       x  = 0.0;
            if (eq == std::string::npos || !number(w[i].substr(eq + 1), x)) continue;
            for (int k = 0; k < n; ++k)
                if (w[i].compare(0, eq, f[k].key) == 0 && std::strlen(f[k].key) == eq) v[k] = std::clamp(x, f[k].lo, f[k].hi);
        }
    };
    for (size_t at = 0; at < text.size();) {
        const size_t      end  = std::min(text.find('\n', at), text.size());
        const std::string line = text.substr(at, end - at);
        at                     = end + 1;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::vector<std::string> key = words(line.substr(0, eq)), w = words(line.substr(eq + 1));
        if (key.size() != 1 || w.empty()) continue;
        if (key[0] == "part" && w.size() >= 2) {
            double    id = 0.0, x = 0.0, y = 0.0;
            const int item = findItem(w[1].c_str());
            if (item < 0) trouble = "There is no part called \"" + w[1].substr(0, 40) + "\" here";
            if (item < 0 || !number(w[0], id) || id < 0.0 || id > 1e6) continue;
            if (w.size() >= 4 && number(w[2], x)) number(w[3], y);
            Part p = makePart(item);
            p.id   = static_cast<int>(id);
            p.x    = static_cast<float>(std::clamp(x, -1e5, 1e5));
            p.y    = static_cast<float>(std::clamp(y, -1e5, 1e5));
            int          n = 0;
            const Field* f = fieldsOf(p.info().kind, n);
            read(w, 4, f, n, p.v);
            if (p.info().kind == kPendulum || p.id == 0) {
                if (p.info().kind != kPendulum) continue;
                b.parts[0].x = p.x;
                b.parts[0].y = p.y;
                continue;
            }
            if (b.find(p.id) || (p.info().kind == kComputer && b.computer())) continue;
            b.parts.push_back(p);
            b.nextId = std::max(b.nextId, p.id + 1);
            any      = true;
        } else if (key[0] == "wire" && w.size() == 4) {
            double    from = 0.0, to = 0.0;
            const int o = portOf(w[1], true), i = portOf(w[3], false);
            if (number(w[0], from) && number(w[2], to) && o >= 0 && i >= 0)
                connect(b, static_cast<int>(from), o, static_cast<int>(to), i);
        } else if (key[0] == "program") {
            for (int m = 0; m < kModeCount; ++m)
                if (w[0] == modeKey(m)) b.program.mode = m;
            const Field flags[3] = {{"auto", "", uNone, 0, 1, false, false, ""}, {"model", "", uNone, 0, 1, false, false, ""},
                                    {"protect", "", uNone, 0, 1, false, false, ""}};
            double on[3] = {1, 1, 1};
            read(w, 1, flags, 3, on);
            b.program.autoTune = on[0] != 0.0;
            b.program.model    = on[1] != 0.0;
            b.program.protect  = on[2] != 0.0;
            read(w, 1, kProgramFields, gFields, b.program.g);
        }
    }
    if (any) out = b;
    return any;
}

// ---- Rigs to start with --------------------------------------------------------------------------------------------
struct Starter {
    const char* name;
    const char* blurb;
    double      L1, L2, ball1, ball2, rod1, rod2;  // m, kg
    double      th1, th2;                          // degrees, at the start
    const char* parts[8];   // shoulder motor, elbow motor (null: none), then the rest
    int         mode;
    double      rate, target1, target2, speed;
};
inline const Starter kStarters[] = {
    {"Balancing act", "Two walking robot's joints swing the pendulum up and balance both arms on end",
     0.40, 0.35, 0.15, 0.10, 0.12, 0.10, 0, 0, {"ak60-6", "ak60-6", "psu24", "teensy"}, mBalance, 1000, 180, 180, 240},
    {"Workshop", "Hobby gearmotors with encoders, H-bridges and an Arduino Uno hold a pose",
     0.25, 0.20, 0.06, 0.04, 0.04, 0.03, 0, 0, {"pololu-37d-70", "pololu-25d-47", "lipo3", "uno", "vnh5019", "vnh5019"}, mHold, 400, 90, 150, 180},
    {"Servo arm", "Two hobby servos follow a motion: power and three wires each, and an Arduino Nano",
     0.14, 0.12, 0.02, 0.015, 0.02, 0.015, 0, 0, {"ds3218", "mg996r", "bec6", "nano"}, mFollow, 50, 90, 90, 240},
    {"Robot joints", "Research servos on a Raspberry Pi 5: drag the ring in the view, and the arm follows",
     0.30, 0.25, 0.10, 0.06, 0.08, 0.06, 0, 0, {"xm540", "xm430", "lipo3", "pi-5"}, mHold, 250, 120, 60, 180},
    {"Steppers", "Two stepper motors and an ESP32 trace a motion without any sensor",
     0.20, 0.18, 0.05, 0.03, 0.03, 0.03, 0, 0, {"nema17-geared", "nema17", "psu24", "esp32", "tmc2209", "tmc2209"}, mFollow, 1000, 0, 0, 240},
    {"One motor", "The hard one: a motor on the shoulder only, and the elbow swings free",
     0.40, 0.35, 0.15, 0.10, 0.12, 0.10, 0, 0, {"ak80-9", nullptr, "psu48", "jetson", "amt102"}, mBalance, 1000, 180, 180, 240},
};
constexpr int kStarterCount = static_cast<int>(sizeof(kStarters) / sizeof(kStarters[0]));

inline dp::Params starterPendulum(const Starter& s) {
    dp::Params p;
    p.arm[0].length  = s.L1;
    p.arm[1].length  = s.L2;
    p.arm[0].bobMass = s.ball1;
    p.arm[1].bobMass = s.ball2;
    p.arm[0].rodMass = s.rod1;
    p.arm[1].rodMass = s.rod2;
    p.jointFriction  = 0.0004;
    p.airDensity     = dp::kSeaLevelAirDensity;
    dp::applyRealMaterials(p);
    return p;
}

inline Bench starterBench(const Starter& s) {
    Bench b;
    for (int i = 0; i < 8; ++i) {
        if (!s.parts[i]) continue;
        const int  item   = findItem(s.parts[i]);
        const int  id     = addPart(b, item);
        const bool sensor = kCatalogue[item].kind == kSensor;
        wireUp(b, id, i < 2 ? i : sensor && !s.parts[1] ? 1 : -1);
    }
    b.program.mode        = s.mode;
    b.program.g[gRate]    = s.rate;
    b.program.g[gTarget1] = s.target1;
    b.program.g[gTarget2] = s.target2;
    b.program.g[gSpeed]   = s.speed;
    tidy(b);
    return b;
}

}  // namespace hw
