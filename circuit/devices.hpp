// =============================================================================
//  circuit/devices.hpp  -  makes the simulated device of a part
// =============================================================================
#pragma once

#include "curves.hpp"
#include "device.hpp"
#include "parts.hpp"

namespace ckt {

// Null for parts that only join nets or only show something: grounds, labels, notes, probes.
std::unique_ptr<Device> makeDevice(const Part& p);

// The files that they are in.
std::unique_ptr<Device> makePassive(const Part& p);        // devices.cpp: resistors ... sources ... motors, lines
std::unique_ptr<Device> makeSemiconductor(const Part& p);  // semiconductors.cpp
std::unique_ptr<Device> makeChip(const Part& p);           // chips.cpp
std::unique_ptr<Device> makeBoard(const Part& p);          // boards.cpp

// ---- Curves that several devices are made of -------------------------------------------------------------------------
// (bend(), level() and steep() are in curves.hpp.)
// A diode as it matters around chips: conducts above 0.65 V, with a few ohms. No exponential: chips have dozens.
inline double clamp(double v, double siemens, double& g) {
    const double x = (v - 0.65) / 0.04;
    if (x < -10.0) {  // the foot of the curve, where most of them are most of the time: (1 + y / 8)^8 instead of e^y is as smooth, and ends
        const double y = 1.0 + 0.125 * (x + 10.0);
        if (y <= 0.0) return g = 0.0;
        const double y2 = y * y, y7 = y2 * y2 * y2 * y;
        g = siemens * 4.5398e-5 * y7;
        return 0.04 * y * g;
    }
    double       slope;
    const double i = siemens * 0.04 * bend(x, slope);
    g              = siemens * slope;
    return i;
}
// How far a chip is awake: 0 below v0, 1 above v1, smooth in between.
inline double awake(double v, double v0, double v1, double& slope) {
    const double x = (v - v0) / (v1 - v0);
    if (x <= 0.0) return slope = 0.0, 0.0;
    if (x >= 1.0) return slope = 0.0, 1.0;
    slope = 6.0 * x * (1.0 - x) / (v1 - v0);
    return x * x * (3.0 - 2.0 * x);
}
// A step of Newton's method up a diode's curve is made shorter, much as SPICE does: the curve is far steeper there than here.
// (A step down is harmless, and beyond e to 'most' the curve is straight.)
inline double stepUp(double v, double was, double nvt, double critical, bool& limited, double most = 60.0) {
    const double up = (v - was) / nvt;
    if (v <= critical || v <= 0.0 || up <= 2.0 || was > most * nvt) return v;
    limited = true;
    return was > 0.0 ? was + nvt * (2.0 + std::log(up - 1.0)) : nvt * std::log(v / nvt);
}

// The charge in a junction's depletion layer, and its capacitance (cj at 0 V, vj built in). It falls with the root of the
// voltage where the doping changes at once; where it changes gradually, as in a diffused transistor, with the cube root.
inline double depletion(double v, double cj, double vj, double& c) {
    if (v < 0.5 * vj) {
        const double s = std::sqrt(1.0 - v / vj);
        c              = cj / s;
        return 2.0 * cj * vj * (1.0 - s);
    }
    const double s = std::sqrt(0.5), c0 = cj / s, rise = 0.5 * c0 / (0.5 * vj), d = v - 0.5 * vj;
    c = c0 + rise * d;
    return 2.0 * cj * vj * (1.0 - s) + d * (c0 + 0.5 * rise * d);
}
inline double gradual(double v, double cj, double vj, double& c) {
    if (v < 0.5 * vj) {
        const double r = std::cbrt(1.0 - v / vj);
        c              = cj / r;
        return 1.5 * cj * vj * (1.0 - r * r);
    }
    const double r = std::cbrt(0.5), c0 = cj / r, rise = c0 / (1.5 * vj), d = v - 0.5 * vj;
    c = c0 + rise * d;
    return 1.5 * cj * vj * (1.0 - r * r) + d * (c0 + 0.5 * rise * d);
}

}  // namespace ckt
