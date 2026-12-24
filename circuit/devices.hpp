// =============================================================================
//  circuit/devices.hpp  -  makes the simulated device of a part
// =============================================================================
#pragma once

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
// exp(x) and its slope; beyond e^60 it goes on as a straight line, so that nothing overflows on the way to a solution.
inline double steep(double x, double& slope) {
    if (x > 60.0) {
        slope = 1.1420073898156842e26;
        return slope * (1.0 + x - 60.0);
    }
    return slope = std::exp(x);
}
// ln(1 + e^x): zero to the left, x to the right, round in between.
inline double bend(double x, double& slope) {
    if (x > 35.0) {
        slope = 1.0;
        return x;
    }
    const double e = std::exp(x);
    slope          = e / (1.0 + e);
    return std::log1p(e);
}
// tanh and its slope.
inline double level(double x, double& slope) {
    const double t = std::tanh(x);
    slope          = 1.0 - t * t;
    return t;
}
// A diode as it matters around chips: conducts above 0.65 V, with a few ohms. No exponential: chips have dozens.
inline double clamp(double v, double siemens, double& g) {
    double       slope;
    const double i = siemens * 0.04 * bend((v - 0.65) / 0.04, slope);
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
// (A step down is harmless, and beyond e^60 the curve is straight.)
inline double stepUp(double v, double was, double nvt, double critical, bool& limited) {
    const double up = (v - was) / nvt;
    if (v <= critical || v <= 0.0 || up <= 2.0 || was > 60.0 * nvt) return v;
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
