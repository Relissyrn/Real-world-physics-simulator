// =============================================================================
//  circuit/winding.hpp  -  the winding of a motor or a speaker
// =============================================================================
#pragma once

#include "device.hpp"

namespace ckt {

// An inductor, a coil given by its shape, or a long wire: its own unknown is its current.
// A winding on iron, with the current i at its terminals: resistance, inductance, and beside the inductance alone what the
// iron loses. (Its eddy currents quench the ringing that a coil would else keep up for ages when its circuit is opened.)
// In series with it there may be a voltage from motion, 'emf'.
struct Winding {
    double ohms = 1.0, henries = 1e-3, iron = 0.0, farads = 0.0;  // iron: S
    int    in = 0, out = 0, va = 0, vb = 0, ii = 0;
    Quad   across;
    void plan(Plan& p, int a, int b, int row) {
        in = p.slot(a, row), out = p.slot(b, row), va = p.slot(row, a), vb = p.slot(row, b), ii = p.slot(row, row), across = p.pair(a, b);
    }
    // The current that makes its field: what flows, less what the iron takes.
    double field(double u, double emf, double i) const { return i - iron * (u - emf - ohms * i); }
    double heat(double u, double emf, double i) const { return ohms * i * i + iron * (u - emf - ohms * i) * (u - emf - ohms * i); }
    double stored(double u, double emf, double i) const { return 0.5 * henries * field(u, emf, i) * field(u, emf, i) + 0.5 * farads * u * u; }
    // The equation of its row: u - r i - emf - d(flux)/dt = 0. How the emf changes is the caller's: see turns().
    void load(Load& c, int a, int b, int row, double r, double emf = 0.0) const {
        const double i = c.x[c.row[row]], u = c.v(a, b);
        c.current(a, b, i);
        c.g[in] += 1.0, c.g[out] -= 1.0;
        c.f[row] += u - r * i - emf;
        c.g[va] += 1.0, c.g[vb] -= 1.0, c.g[ii] -= r;
        c.q[row] -= henries * field(u, emf, i);
        c.c[ii] -= henries * (1.0 + iron * ohms), c.c[va] += henries * iron, c.c[vb] -= henries * iron;
        c.charge(a, b, farads * u), c.capacity(across, farads);
    }
    // Its emf is k times the unknown whose slot in its row this is.
    void turns(Load& c, int slot, double k) const { c.g[slot] -= k, c.c[slot] -= henries * iron * k; }
};

}  // namespace ckt
