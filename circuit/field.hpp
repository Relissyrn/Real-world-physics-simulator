// =============================================================================
//  circuit/field.hpp  -  electrodynamics of simple shapes, in closed form
// =============================================================================
//  From Maxwell's equations for steady and slowly changing currents: the field of
//  a straight piece of wire (Biot and Savart), the flux of one circle of wire
//  through another (Maxwell), the inductance of a coil (Lorenz and Nagaoka), and
//  how the current in a round wire keeps to its skin at high frequencies.
// =============================================================================
#pragma once

#include "device.hpp"

namespace ckt {

// The complete elliptic integrals K and E, by the arithmetic-geometric mean; m = k².
inline void elliptic(double m, double& K, double& E) {
    double a = 1.0, b = std::sqrt(1.0 - m), c2 = m, sum = 0.5 * m, power = 0.5;
    for (int i = 0; i < 40 && std::fabs(a - b) > 1e-16 * a; ++i) {
        const double an = 0.5 * (a + b), c = 0.5 * (a - b);
        b     = std::sqrt(a * b);
        a     = an;
        c2    = c * c;
        power *= 2.0;
        sum += power * c2;
    }
    K = kPi / (2.0 * a);
    E = K * (1.0 - sum);
}

// Two circles of wire on one axis: the flux of one ampere in the one through the other (H).
inline double circlesMutual(double r1, double r2, double distance) {
    const double s = r1 + r2, m = 4.0 * r1 * r2 / (s * s + distance * distance), k = std::sqrt(m);
    double       K, E;
    elliptic(m, K, E);
    return kMu0 * std::sqrt(r1 * r2) * ((2.0 / k - k) * K - 2.0 / k * E);
}

// A coil of one layer: turns, radius and length of the winding (H). Exact for a thin sheet of current.
inline double coilInductance(double turns, double radius, double length) {
    const double d = 2.0 * radius, w = std::sqrt(d * d + length * length), k = d / w, kc = length / w;
    double       K, E;
    elliptic(k * k, K, E);
    // Nagaoka's coefficient: 1 for a long coil.
    const double nagaoka = 4.0 / (3.0 * kPi * kc) * (kc * kc / (k * k) * (K - E) + E - k);
    return kMu0 * kPi * radius * radius * turns * turns / length * nagaoka;
}

// Two coils on one axis, 'gap' apart (H).
inline double coilsMutual(double turns1, double r1, double length1, double turns2, double r2, double length2, double gap) {
    double    sum = 0.0;
    const int n   = 8;
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j) sum += circlesMutual(r1, r2, gap + length1 * (i + 0.5) / n + length2 * (j + 0.5) / n);
    return turns1 * turns2 * sum / (n * n);
}

// A straight round wire in the open (H), its inside included.
inline double wireInductance(double length, double diameter) {
    return kMu0 / (2.0 * kPi) * length * std::max(0.2, std::log(4.0 * length / diameter) - 0.75);
}

// The impedance of a round wire for each metre of it, at w rad/s: at high frequencies its own field crowds the current
// into its skin. rho: ohm metres.
inline std::complex<double> wireImpedance(double w, double radius, double rho) {
    using Complex = std::complex<double>;
    const double dc = rho / (kPi * radius * radius);
    if (w <= 0.0) return dc;
    const double  depth = std::sqrt(2.0 * rho / (w * kMu0));
    const Complex k(1.0 / depth, -1.0 / depth), z = k * radius;
    if (std::abs(z) > 24.0) return k * rho / (2.0 * kPi * radius) * Complex(0.0, 1.0) + dc * 0.25;  // (only the skin; J0/J1 → j)
    // J0 and J1 by their power series.
    const Complex q = -0.25 * z * z;
    Complex       term = 1.0, j0 = 1.0, j1 = 1.0;  // j1: of 2 J1(z) / z
    for (int n = 1; n < 200; ++n) {
        term *= q / (static_cast<double>(n) * n);
        j0 += term;
        j1 += term / (n + 1.0);
        if (std::abs(term) < 1e-18 * std::abs(j0)) break;
    }
    return dc * j0 / j1;
}

// The field that a current of one ampere from (x0, y0) to (x1, y1) makes at (x, y), all in one plane (metres): it stands
// upright on the plane (T; positive towards whoever sees x to the right and y up). 'thick' is the wire's radius.
inline double segmentField(double x0, double y0, double x1, double y1, double x, double y, double thick) {
    const double dx = x1 - x0, dy = y1 - y0, l = std::hypot(dx, dy);
    if (l <= 0.0) return 0.0;
    const double ux = dx / l, uy = dy / l, rx = x - x0, ry = y - y0;
    const double along = rx * ux + ry * uy;
    double       off   = ux * ry - uy * rx;  // the distance from its line, positive to its left
    const double size  = std::max(std::fabs(off), thick);
    const double sum   = along / std::hypot(along, size) + (l - along) / std::hypot(l - along, size);
    double       b     = kMu0 / (4.0 * kPi * size) * sum;
    if (std::fabs(off) < thick) return b * off / thick;  // inside the wire it falls to zero at the middle
    return off < 0.0 ? -b : b;
}

// Resistivity (ohm metres) and how it rises with temperature (1/K): copper, aluminium, iron, silver.
struct Metal {
    double rho, alpha;
};
inline Metal metalOf(int i) {
    static const Metal kMetals[] = {{1.724e-8, 3.93e-3}, {2.65e-8, 4.29e-3}, {9.71e-8, 6.51e-3}, {1.59e-8, 3.8e-3}};
    return kMetals[std::clamp(i, 0, 3)];
}

}  // namespace ckt
