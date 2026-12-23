// =============================================================================
//  hw/review.hpp  -  looks over the bench: what is wrong with it, and how to fix it
// =============================================================================
//  review() lists what keeps the hardware from doing what the program asks of it,
//  the worst first: parts that are missing or do not fit each other, motors too weak
//  or too hot, drivers and supplies that cannot give the current, a computer that is
//  too slow, a servo that does not reach. Most findings come with a Fix that
//  applyFix() carries out.
//
//  ability() gives the figures of a joint's motor next to what the arms need of it.
// =============================================================================
#pragma once

#include "simulate.hpp"

namespace hw {

struct Ability {
    double need = 0.0;     // N m, to hold both arms level
    double peak = 0.0;     // N m, for a moment, with this driver and supply
    double steady = 0.0;   // N m, for ever: the winding stays below its limit
    double speed = 0.0;    // rad/s, with nothing to move, at this supply's voltage
    double amps = 0.0;     // A, to hold the arms level
    double seconds = 0.0;  // how long it holds them level before its winding is too hot (0: not at all, 1e9: for ever)
    double rotor = 0.0;    // its rotor's inertia behind the gears, as a multiple of the arms'
};

inline Ability ability(const Rig& r, int joint) {
    const Axis&  a = r.axis[joint];
    const Plant& p = r.plant;
    Ability      f;
    f.need = joint ? std::fabs(p.G2) : std::fabs(p.G1 + p.G2);
    if (!a.mounted) return f;
    const double volts = a.supply >= 0 ? r.supply[a.supply].volts : 0.0;
    const double rise = a.hottest - kRoom, hot = a.R * (1.0 + 0.00393 * rise), cool = a.toHousing + a.toAir;
    f.rotor = a.J / (joint ? p.M22 : p.M11 + 2.0 * p.M12 + p.M22);
    f.speed = a.speed;
    if (a.type == tStepper) {
        // It has its rated current all the time: its data sheet's, or what the driver gives.
        const double amps = std::min(a.own, a.steady);
        f.peak            = a.Kt * std::sqrt(2.0) * amps;
        f.steady          = 2.0 * amps * amps * hot * cool <= rise ? f.peak : f.peak * std::sqrt(rise / (2.0 * amps * amps * hot * cool));
        f.amps            = amps;
        f.seconds         = f.need <= f.peak ? 1e9 : 0.0;
        return f;
    }
    double most = std::min(a.peak, std::max(0.0, volts - a.drop) / (a.R + a.bridge));
    if (a.type == tBrushless || a.type == tActuator) most = std::min(most, a.own);
    const double lasting = std::min({most, a.steady, std::sqrt(rise / (hot * cool))});
    f.peak               = std::max(0.0, a.Kt * most - a.friction);
    f.steady             = std::max(0.0, a.Kt * lasting - a.friction);
    f.amps               = (f.need + a.friction) / a.Kt;
    if (f.need <= f.steady) f.seconds = 1e9;
    else if (f.need <= f.peak) {
        double winding = kRoom, housing = kRoom;
        while (winding < a.hottest && f.seconds < 3600.0) {
            const double dt  = std::min(0.5, 0.2 * a.windingHeat * a.toHousing);
            const double out = (winding - housing) / a.toHousing;
            winding += dt / a.windingHeat * (f.amps * f.amps * a.R * (1.0 + 0.00393 * (winding - kRoom)) - out);
            housing += dt / a.housingHeat * (out - (housing - kRoom) / a.toAir);
            f.seconds += dt;
        }
    }
    return f;
}

// ---- Findings ------------------------------------------------------------------------------------------------
enum Level { kFine, kNote, kWarning, kProblem };

struct Fix {
    enum Kind { None, Complete, Swap, Supply, Set, Protect, Rewire } kind = None;
    int         part = -1, item = -1, field = -1;  // what it changes: a part, for this item; or a number of the program
    double      value = 0.0;
    std::string label;  // on its button
};
struct Finding {
    int         level = kFine;
    int         part  = -1;  // on the bench (-1: none in particular)
    std::string text;
    Fix         fix;
};

template <typename... A>
std::string say(const char* format, A... a) {
    char t[400];
    std::snprintf(t, sizeof t, format, a...);
    return t;
}

// The lightest motor or servo that turns a joint with this torque, and gives it all the time: of the same sort if
// there is one, else at least a motor for a motor.
inline int strongerPart(const Part& now, double torque) {
    int    best = -1;
    double cost = 1e9;
    for (int i = 0; i < kItemCount; ++i) {
        const Item& it = kCatalogue[i];
        if ((it.kind != kMotor && it.kind != kServo) || i == now.item) continue;
        Axis a;
        motorConstants(a, makePart(i));
        const double hot  = a.R * (1.0 + 0.00393 * (a.hottest - kRoom));
        const double last = a.type == tStepper ? it.v[aTorque] : a.Kt * std::sqrt((a.hottest - kRoom) / (hot * (a.toHousing + a.toAir))) - a.friction;
        const double most = it.safe > 0.0 ? std::min(it.safe, it.v[aTorque]) : it.v[aTorque];
        if (most < (a.type == tStepper ? 1.6 : 1.3) * torque || last < 1.05 * torque) continue;
        const double c = it.v[aMass] + (it.type == now.info().type ? 0.0 : it.kind == now.info().kind ? 600.0 : 1200.0);
        if (c < cost) cost = c, best = i;
    }
    return best;
}

// The lightest servo without stops that is no weaker than this one.
inline int freePart(const Part& now) {
    int best = -1;
    for (int i = 0; i < kItemCount; ++i) {
        const Item& it = kCatalogue[i];
        if (it.kind == kServo && it.v[aRange] >= 360.0 && it.v[aTorque] >= std::min(0.9 * now.v[aTorque], 20.0) &&
            (best < 0 || it.v[aMass] < kCatalogue[best].v[aMass]))
            best = i;
    }
    return best;
}

inline std::vector<Finding> review(const Bench& b, const Rig& r) {
    std::vector<Finding> out;
    auto add = [&](int level, int part, std::string text, Fix fix = {}) { out.push_back({level, part, std::move(text), std::move(fix)}); };
    const double* g = b.program.g;
    const int     mode = b.program.mode;
    const char*   joints[2] = {"shoulder", "elbow"};
    const Part*   pc = b.computer();
    const bool    any = r.axis[0].mounted || r.axis[1].mounted;
    const Fix     missing{Fix::Complete, -1, -1, -1, 0.0, "Add what is missing"};
    auto swap = [&](int part, int item) {
        return item < 0 ? Fix{} : Fix{Fix::Swap, part, item, -1, 0.0, std::string("Use the ") + kCatalogue[item].name};
    };
    if (!any) {
        add(kNote, -1, "Drag a motor or a servo from the shelf onto a joint of the pendulum.");
        return out;
    }
    if (!pc) add(kProblem, -1, "There is no computer to run the program.", missing);

    double peakAmps[kSupplies] = {};
    for (int j = 0; j < 2; ++j) {
        const Axis& a = r.axis[j];
        const Part* m = b.actuator(j);
        const Part* s = b.sensor(j);
        if (s && pc && s->info().type == tPot && pc->v[cAdc] < 1.0)
            add(kProblem, s->id, say("The %s has no analog inputs: it cannot read a potentiometer.", pc->info().name),
                swap(s->id, findItem("as5048a")));
        else if (s && pc && !b.outOf(s->id, oSignal))
            add(kProblem, s->id, say("The %s on the %s is not wired to the computer.", s->info().name, joints[j]),
                {Fix::Rewire, s->id, -1, -1, 0.0, "Wire it"});
        if (!m) {
            if (mode != mOff && mode != mManual && a.sense == kSenseNone && r.axis[1 - j].torqueLike())
                add(kProblem, -1, say("Nothing tells the computer where arm %d is: the %s has no motor and no sensor.", j + 1, joints[j]), missing);
            continue;
        }
        const char*   name = m->info().name;
        const Ability f    = ability(r, j);
        const Part*   box  = m->info().kind == kServo ? m : a.driver >= 0 ? b.find(a.driver) : nullptr;
        if (!box) {
            add(kProblem, m->id, say("%s.", driverNeeded(m->info())), missing);
            continue;
        }
        if (a.supply < 0) {
            add(kProblem, box->id, say("The %s has no power supply.", box->info().name), missing);
        } else if (!a.powered) {
            const Part* p = b.find(r.supply[a.supply].part);
            const int   item = supplyFor(b, *box);
            add(kProblem, box->id,
                say("The %s runs on %.3g to %.3g V; the %s gives %.3g V.", box->info().name, box->info().vMin, box->info().vMax, p->info().name,
                    fullVolts(*p)),
                item < 0 ? Fix{} : Fix{Fix::Supply, box->id, item, -1, 0.0, std::string("Add a ") + kCatalogue[item].name});
        }
        if (pc && a.powered && !a.driven)
            add(kProblem, box->id, say("The %s is not wired to the computer.", box->info().name), {Fix::Rewire, box->id, -1, -1, 0.0, "Wire it"});
        if (!a.driven) continue;

        if (a.torqueLike() && a.sense == kSenseNone && mode != mOff && mode != mManual)
            add(kProblem, m->id, say("Nothing tells the computer where the %s is: it cannot hold it.", joints[j]), missing);
        if (j == 0 || r.axis[0].driver != a.driver || a.driver < 0) peakAmps[a.supply] += drawOf(b, *box, r.supply[a.supply].volts);

        // ---- Strong enough? The arms held level need the most.
        const bool raises = mode == mHold || mode == mFollow || a.placed();
        if (raises && mode != mOff && mode != mManual) {
            if (f.peak < f.need) {
                add(kProblem, m->id, say("Holding the arms level takes %.3g N m at the %s; the %s gives %.3g.", f.need, joints[j], name, f.peak),
                    swap(m->id, strongerPart(*m, f.need)));
            } else if (f.seconds < 1800.0) {
                add(kWarning, m->id,
                    say("Holding the arms level, the %s is too hot after %.0f s: it needs %.3g N m, and can give %.3g all the time.", name,
                        f.seconds, f.need, f.steady),
                    swap(m->id, strongerPart(*m, f.need)));
            } else if (a.type == tStepper && f.peak < 1.6 * f.need) {
                add(kWarning, m->id,
                    say("The %s has %.0f%% to spare for holding the arms level: a knock, and it loses steps.", name, 100.0 * (f.peak / f.need - 1.0)),
                    swap(m->id, strongerPart(*m, f.need)));
            }
        } else if (mode == mBalance && r.axis[1 - j].torqueLike() && j == 0 && f.peak < f.need) {
            add(kNote, m->id, say("The %s cannot lift the arms outright (%.3g N m): the program swings them up.", name, f.need));
        }
        if (b.program.protect == false && m->info().safe > 0.0 && f.peak > m->info().safe)
            add(kWarning, m->id, say("At its strongest, %.3g N m, the %s breaks its own gears, which carry %.3g.", f.peak, name, m->info().safe),
                {Fix::Protect, -1, -1, -1, 0.0, "Spare the parts"});

        // ---- The driver's current.
        if (box != m) {
            const double wants = a.type == tStepper ? a.own : std::min(m->v[aAmps], r.supply[a.supply].volts / a.R);
            const char*  other = a.type == tStepper     ? (a.own <= 2.0 ? "tmc2209" : "tb6600")
                                 : a.type == tBrushless ? "odrive-s1"
                                 : wants <= 12.5        ? "vnh5019"
                                                        : "bts7960";
            const int    item  = findItem(other);
            const double use   = m->info().safe > 0.0 ? std::min(m->info().safe, m->v[aTorque]) : m->v[aTorque];
            if (a.type == tStepper ? a.steady < 0.9 * a.own : a.peak < 0.8 * wants && f.peak < 0.8 * use)
                add(kWarning, box->id,
                    say("The %s gives %.3g A, and the %s could use %.3g: it is weaker than it might be.", box->info().name,
                        a.type == tStepper ? a.steady : a.peak, name, wants),
                    item == box->item ? Fix{} : swap(box->id, item));
            else if (a.type != tStepper && raises && f.amps > a.steady && f.peak >= f.need)
                add(kWarning, box->id, say("Holding the arms level takes %.3g A; the %s overheats above %.3g.", f.amps, box->info().name, a.steady),
                    item == box->item ? Fix{} : swap(box->id, item));
        }

        // ---- Its reach and speed.
        const double target = j ? wrapped((g[gTarget2] - g[gTarget1]) * kDeg) : wrapped(g[gTarget1] * kDeg);
        const double want   = mode == mBalance ? (j ? 0.0 : kPi) : target;
        // How far the motion swings the joint: the elbow by the difference of the arms' two sines.
        const double s1 = r.axis[0].mounted ? g[gSwing1] : 0.0, s2 = g[gSwing2];
        const double apart = std::sqrt(std::max(0.0, s1 * s1 + s2 * s2 - 2.0 * s1 * s2 * std::cos(g[gPhase] * kDeg)));
        const double wide  = mode != mFollow ? 0.0 : kDeg * (j ? apart : s1);
        if (a.limited() && (mode == mHold || mode == mFollow || mode == mBalance)) {
            const double centre = 0.5 * (a.low + a.high), half = 0.5 * (a.high - a.low), off = wrapped(want - centre);
            if (std::fabs(off) + wide > half + 0.01) {
                const double farthest = want + std::copysign(wide, off);
                Fix          fix{Fix::Set, m->id, -1, aCentre, std::clamp(std::round(want / kDeg / 15.0) * 15.0, -180.0, 180.0), "Mount it round"};
                if (wide > half - 0.13) fix = swap(m->id, freePart(*m));  // (its range is too small, however it is mounted)
                add(kWarning, m->id,
                    say("The %s turns from %.0f to %.0f degrees: the %s cannot go to %.0f.", name, a.low / kDeg, a.high / kDeg, joints[j],
                        farthest / kDeg),
                    fix);
            }
        }
        if (mode == mFollow) {
            const double fast = 2.0 * kPi * g[gBeat] * wide;
            if (fast > a.speed)
                add(kWarning, m->id,
                    say("The motion takes the %s to %.0f degrees a second; the %s manages %.0f.", joints[j], fast / kDeg, name, a.speed / kDeg),
                    {Fix::Set, -1, -1, gBeat, std::max(0.05, std::floor(g[gBeat] * a.speed / fast * 8.0) / 10.0), "Slow the beat"});
        }
        if (f.rotor > 3.0 && a.torqueLike())
            add(kNote, m->id,
                say("Behind %.0f:1 gears the %s's rotor feels %.0f times as heavy as the arms: hard to push by hand.", a.N, name, f.rotor));
        if (j == 1 && m->v[aMass] * 1e-3 * 9.81 * 0.3 > 0.5 * r.plant.G1 && r.axis[0].mounted && ability(r, 0).peak < 1.5 * ability(r, 0).need)
            add(kNote, m->id, say("The %s weighs %.0f g, and the shoulder has to carry it.", name, m->v[aMass]));
    }

    // ---- The supplies.
    for (int i = 0; i < r.supplies; ++i) {
        const Part* p = b.find(r.supply[i].part);
        if (peakAmps[i] <= 1.1 * r.supply[i].amps) continue;
        int best = -1;
        for (int k = 0; k < kItemCount; ++k)
            if (kCatalogue[k].kind == kPower && std::fabs(kCatalogue[k].v[pVolts] - p->v[pVolts]) < 1.5 && kCatalogue[k].v[pAmps] >= peakAmps[i] &&
                (best < 0 || kCatalogue[k].v[pAmps] < kCatalogue[best].v[pAmps]))
                best = k;
        add(kWarning, p->id,
            say("At full strength the motors draw %.3g A; the %s gives %.3g, and then its voltage breaks down.", peakAmps[i], p->info().name,
                r.supply[i].amps),
            swap(p->id, best));
    }

    // ---- The computer, and the program on it.
    if (pc) {
        if (r.loop > 1.02 * r.wanted && mode != mOff) {
            const double can = 1.0 / r.loop, step = can > 1000.0 ? 100.0 : can > 100.0 ? 10.0 : 1.0;
            add(kWarning, pc->id,
                say("The loop is to run %.0f times a second; the %s manages %.0f. One round takes it %.3g ms.", g[gRate], pc->info().name, can,
                    1e3 * r.busy),
                {Fix::Set, -1, -1, gRate, std::max(20.0, std::floor(can / step) * step), "Slow it down"});
        }
        if (r.pulses > 0.25)
            add(kWarning, pc->id,
                say("The %s counts the encoder's pulses one by one: at a turn a second that takes %.0f%% of its time.", pc->info().name,
                    100.0 * std::min(r.pulses, 1.0)),
                swap(pc->id, findItem("nucleo")));
        int same = 0, last = -1;
        for (int j = 0; j < 2; ++j)
            if (const Part* s = b.sensor(j); s && std::strcmp(s->info().key, "as5600") == 0) ++same, last = s->id;
        if (same == 2 && (std::strcmp(pc->info().key, "uno") == 0 || std::strcmp(pc->info().key, "nano") == 0))
            add(kWarning, last, say("Two AS5600 have the same address, and an %s has one I2C bus: it cannot tell them apart.", pc->info().name),
                swap(last, findItem("as5048a")));
    }
    if (mode == mBalance && pc) {
        const Axis &a = r.axis[0], &c = r.axis[1];
        if (a.placed() || c.placed()) {
            add(kNote, -1, "Servos and stepper motors take positions, not torques: they raise the arms instead of swinging them up.");
        } else if (!a.driven && c.driven) {
            add(kProblem, -1, "With a motor on the elbow only, the program cannot swing the arms up: the shoulder needs one.",
                {Fix::Complete, 0, findItem("ak60-6"), -1, 0.0, "Add an AK60-6"});
        } else if (a.driven && !c.driven && ability(r, 0).peak < 1.15 * std::fabs(r.plant.G1 + r.plant.G2)) {
            add(kProblem, a.part,
                say("Alone, the shoulder's motor has to raise the arms by itself: %.3g N m. It gives %.3g.", ability(r, 0).need, ability(r, 0).peak),
                swap(a.part, strongerPart(*b.find(a.part), ability(r, 0).need)));
        }
        const double falls = std::sqrt(std::fabs(r.plant.G2) / (r.plant.M22 + r.plant.r2));
        if ((a.torqueLike() || c.torqueLike()) && r.bandwidth < 2.5 * falls)
            add(kProblem, pc->id, say("The arms fall faster than the program can react: it is %.0f ms late.", 350.0 / r.bandwidth),
                {Fix::Set, -1, -1, gRate, 1000.0, "Run it faster"});
    }
    std::stable_sort(out.begin(), out.end(), [](const Finding& x, const Finding& y) { return x.level > y.level; });
    if (out.empty() || out.front().level == kNote) add(kFine, -1, "Everything fits together.");
    return out;
}

// Carries out a fix. False: there was nothing to do.
inline bool applyFix(Bench& b, const Fix& f) {
    switch (f.kind) {
    case Fix::Complete:
        if (f.item >= 0) wireUp(b, addPart(b, f.item), f.part);  // (a motor for that joint first)
        complete(b);
        return true;
    case Fix::Swap: {
        if (!b.find(f.part)) return false;
        const Wire* w      = b.into(f.part, iPhase);
        const int   driver = w ? w->from : -1;
        swapPart(b, f.part, f.item);
        // A driver that drove only that motor, and does not suit the new one, goes.
        if (driver >= 0 && !b.outOf(driver, oPhaseA) && !b.outOf(driver, oPhaseB)) removePart(b, driver);
        complete(b);
        return true;
    }
    case Fix::Supply: {
        if (const Wire* w = b.into(f.part, iPower)) unplug(b, Wire(*w));
        wireUp(b, f.part);  // from another supply on the bench, if one suits it
        if (!b.into(f.part, iPower)) wireUp(b, addPart(b, f.item));
        return true;
    }
    case Fix::Rewire:
        wireUp(b, f.part);
        return true;
    case Fix::Set:
        if (f.part < 0) b.program.g[f.field] = f.value;
        else if (Part* p = b.find(f.part)) setPartValue(*p, f.field, f.value);
        return true;
    case Fix::Protect: b.program.protect = true; return true;
    default:           return false;
    }
}

}  // namespace hw
