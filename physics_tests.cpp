// =============================================================================
//  physics_tests.cpp  -  checks pendulum_physics.hpp against analytic results
// =============================================================================
//  Build:  g++ -std=c++17 -O2 physics_tests.cpp -o physics_tests.exe
//  Run:    physics_tests.exe        (exit code 0 = all checks passed)
// =============================================================================
#include "pendulum_physics.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

using namespace dp;

namespace {

int gFailures = 0;

void result(bool ok, const char* name, const char* detail) {
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", name);
    if (detail && *detail) std::printf("         %s\n", detail);
    if (!ok) ++gFailures;
}

Params pointMasses(double m1, double m2, double L1, double L2, double g) {
    Params p;
    p.arm[0]  = Arm{L1, m1, 0.0, 0.0, 0.0};
    p.arm[1]  = Arm{L2, m2, 0.0, 0.0, 0.0};
    p.gravity = g;
    return p;
}

// "Bars" configuration: thick aluminium bars with small steel balls (compound pendulum).
Params compoundArms() {
    Params p;
    p.arm[0].length  = 0.6;
    p.arm[0].bobMass = 0.2;
    p.arm[0].rodMass = 1.0;
    p.arm[1].length  = 0.5;
    p.arm[1].bobMass = 0.1;
    p.arm[1].rodMass = 0.8;
    applyRealMaterials(p);
    return p;
}

// Accelerations exactly as written in the original prototype (sim1.cpp).
void prototypeAccelerations(double g, double m1, double m2, double L1, double L2, const State& s,
                            double& alpha1, double& alpha2) {
    const double delta = s.th1 - s.th2;
    const double sin_d = std::sin(delta);
    const double cos_d = std::cos(delta);
    const double denom = 2.0 * m1 + m2 - m2 * std::cos(2.0 * delta);
    const double num1  = -g * (2.0 * m1 + m2) * std::sin(s.th1) - m2 * g * std::sin(s.th1 - 2.0 * s.th2) -
                        2.0 * sin_d * m2 * (s.w2 * s.w2 * L2 + s.w1 * s.w1 * L1 * cos_d);
    alpha1 = num1 / (L1 * denom);
    const double num2 = 2.0 * sin_d *
                        (s.w1 * s.w1 * L1 * (m1 + m2) + g * (m1 + m2) * std::cos(s.th1) +
                         s.w2 * s.w2 * L2 * m2 * cos_d);
    alpha2 = num2 / (L2 * denom);
}

// Times at which theta1 crosses zero going upwards (linear interpolation inside a step).
std::vector<double> upwardZeroCrossings(Simulation& sim, double maxTime, size_t wanted) {
    std::vector<double> times;
    double prev = sim.state().th1;
    while (sim.time() < maxTime && times.size() < wanted) {
        const double t0 = sim.time();
        sim.step();
        const double cur = sim.state().th1;
        if (prev < 0.0 && cur >= 0.0) times.push_back(t0 + sim.timeStep() * (-prev) / (cur - prev));
        prev = cur;
    }
    return times;
}

// Complete elliptic integral of the first kind K(k), by the arithmetic-geometric mean.
double ellipticK(double k) {
    double a = 1.0, b = std::sqrt(1.0 - k * k);
    for (int i = 0; i < 60 && std::fabs(a - b) > 1e-16 * a; ++i) {
        const double an = 0.5 * (a + b);
        b = std::sqrt(a * b);
        a = an;
    }
    return kPi / (2.0 * a);
}

State run(const Params& p, Integrator m, double h, const State& s0, double duration) {
    Simulation sim(p);
    sim.setIntegrator(m);
    sim.setTimeStep(h);
    sim.reset(s0);
    const long n = std::lround(duration / h);
    for (long i = 0; i < n; ++i) sim.step();
    return sim.state();
}

// ---------------------------------------------------------------------------------
void testPointMassLimit() {
    std::mt19937_64 rng(12345);
    std::uniform_real_distribution<double> angle(-kPi, kPi), rate(-12.0, 12.0), mass(0.05, 5.0), len(0.1, 2.0);
    double worst = 0.0;
    const int n = 200000;
    for (int i = 0; i < n; ++i) {
        const double m1 = mass(rng), m2 = mass(rng), L1 = len(rng), L2 = len(rng), g = 9.81;
        const Model model(pointMasses(m1, m2, L1, L2, g));
        const State s{angle(rng), angle(rng), rate(rng), rate(rng), 0.0};
        const State d = rates(model, s);
        double a1, a2;
        prototypeAccelerations(g, m1, m2, L1, L2, s, a1, a2);
        const double err = std::max(std::fabs(d.w1 - a1), std::fabs(d.w2 - a2)) /
                           (1.0 + std::fabs(a1) + std::fabs(a2));
        worst = std::max(worst, err);
    }
    char buf[200];
    std::snprintf(buf, sizeof buf, "%d random states and parameters: max relative difference %.1e", n, worst);
    result(worst < 1e-10, "Point-mass limit reproduces the prototype's equations of motion", buf);
}

// Euler-Lagrange residual  d/dt(dT/dw) - dT/dth + dV/dth - Q, from finite differences of energy().
void testLagrangeConsistency() {
    std::mt19937_64 rng(777);
    std::uniform_real_distribution<double> angle(-kPi, kPi), rate(-6.0, 6.0);
    Params p = compoundArms();
    p.jointFriction = 0.05;
    p.airDensity    = kSeaLevelAirDensity;
    const Model model(p);
    auto T = [&](double a, double b, double u, double v) { return energy(model, State{a, b, u, v, 0}).kinetic; };
    auto V = [&](double a, double b) { return energy(model, State{a, b, 0, 0, 0}).potential; };
    // Momentum p_i = dT/dw_i (central difference, exact for T quadratic in w).
    auto momentum = [&](double a, double b, double u, double v, int i) {
        const double dw = 1e-3;
        return i == 0 ? (T(a, b, u + dw, v) - T(a, b, u - dw, v)) / (2 * dw)
                      : (T(a, b, u, v + dw) - T(a, b, u, v - dw)) / (2 * dw);
    };
    double worst = 0.0;
    for (int n = 0; n < 2000; ++n) {
        const State s{angle(rng), angle(rng), rate(rng), rate(rng), 0.0};
        const State d = rates(model, s);
        double Q1, Q2;
        dissipativeTorques(model, s, Q1, Q2);
        const double e = 1e-5, h = 1e-6;
        for (int i = 0; i < 2; ++i) {
            // d/dt p_i along the motion
            const double pPlus  = momentum(s.th1 + e * s.w1, s.th2 + e * s.w2, s.w1 + e * d.w1, s.w2 + e * d.w2, i);
            const double pMinus = momentum(s.th1 - e * s.w1, s.th2 - e * s.w2, s.w1 - e * d.w1, s.w2 - e * d.w2, i);
            const double dpdt   = (pPlus - pMinus) / (2 * e);
            const double dTdth  = i == 0 ? (T(s.th1 + h, s.th2, s.w1, s.w2) - T(s.th1 - h, s.th2, s.w1, s.w2)) / (2 * h)
                                         : (T(s.th1, s.th2 + h, s.w1, s.w2) - T(s.th1, s.th2 - h, s.w1, s.w2)) / (2 * h);
            const double dVdth  = i == 0 ? (V(s.th1 + h, s.th2) - V(s.th1 - h, s.th2)) / (2 * h)
                                         : (V(s.th1, s.th2 + h) - V(s.th1, s.th2 - h)) / (2 * h);
            const double Q        = i == 0 ? Q1 : Q2;
            const double residual = dpdt - dTdth + dVdth - Q;
            const double scale    = std::fabs(dpdt) + std::fabs(dTdth) + std::fabs(dVdth) + std::fabs(Q) + 1e-9;
            worst = std::max(worst, std::fabs(residual) / scale);
        }
    }
    char buf[200];
    std::snprintf(buf, sizeof buf, "rods + balls + friction + drag, 2000 random states: max residual %.1e", worst);
    result(worst < 1e-6, "Equations of motion satisfy Lagrange's equations for compound arms", buf);
}

void testNormalModes() {
    const double g = 9.81, L = 1.0;
    const Params p = pointMasses(1.0, 1.0, L, L, g);
    const NormalModes nm = normalModes(Model(p));
    const double theory[2] = {std::sqrt((2.0 - std::sqrt(2.0)) * g / L), std::sqrt((2.0 + std::sqrt(2.0)) * g / L)};
    const char* names[2] = {"Small-swing normal mode, slow (theta2 = +sqrt2 theta1)",
                            "Small-swing normal mode, fast (theta2 = -sqrt2 theta1)"};
    for (int i = 0; i < 2; ++i) {
        Simulation sim(p);
        sim.setTimeStep(1e-4);
        const double eps = 1e-3;
        sim.reset(State{eps, eps * nm.shape[i], 0.0, 0.0, 0.0});
        const std::vector<double> t = upwardZeroCrossings(sim, 60.0, 5);
        const double Tsim   = (t.back() - t.front()) / static_cast<double>(t.size() - 1);
        const double Tth    = kTwoPi / theory[i];
        const double errSim = std::fabs(Tsim - Tth) / Tth;
        const double errEig = std::fabs(nm.omega[i] - theory[i]) / theory[i];
        char buf[220];
        std::snprintf(buf, sizeof buf, "theory T = %.7f s, simulated T = %.7f s (rel. error %.1e)", Tth, Tsim, errSim);
        result(errSim < 1e-5 && errEig < 1e-12 && t.size() == 5, names[i], buf);
    }
}

void testLargeAmplitudePeriod() {
    // Compound pendulum (rod + ball) released from 90 degrees; arm 2 is made negligible.
    Params p;
    p.arm[0] = Arm{0.8, 1.2, 0.05, 0.4, 0.015};
    p.arm[1] = Arm{0.5, 1e-12, 0.0, 0.0, 0.0};
    p.gravity = 9.81;
    const ArmInertia A = armInertia(p.arm[0]);
    const double amp    = kPi / 2.0;
    const double Texact = 4.0 * std::sqrt(A.J / (A.S * p.gravity)) * ellipticK(std::sin(amp / 2.0));
    const double Tsmall = kTwoPi * std::sqrt(A.J / (A.S * p.gravity));
    Simulation sim(p);
    sim.setTimeStep(1e-4);
    sim.reset(State{amp, amp, 0.0, 0.0, 0.0});
    const std::vector<double> t = upwardZeroCrossings(sim, 30.0, 4);
    const double Tsim = (t.back() - t.front()) / static_cast<double>(t.size() - 1);
    const double err  = std::fabs(Tsim - Texact) / Texact;
    char buf[260];
    std::snprintf(buf, sizeof buf,
                  "exact (elliptic integral) T = %.7f s, simulated T = %.7f s (rel. error %.1e); "
                  "small-angle formula would give %.4f s",
                  Texact, Tsim, err, Tsmall);
    result(err < 1e-7, "Large-amplitude (90 deg) period of a compound pendulum", buf);
}

void testEnergyConservation() {
    struct Case {
        Integrator  method;
        double      h;
        const char* label;
        bool        isDefault;  // the simulator's default settings
    };
    const Case cases[] = {
        {Integrator::RK4,         0.0005, "RK4          h = 0.5 ms (simulator default)",      true},
        {Integrator::RK4,         0.001,  "RK4          h = 1.0 ms",                          false},
        {Integrator::EulerCromer, 0.001,  "Euler-Cromer h = 1.0 ms (the prototype's method)", false},
        {Integrator::Euler,       0.001,  "Euler        h = 1.0 ms",                          false},
    };
    struct Setup {
        const char* name;
        Params      params;
        State       s0;
    };
    const Setup setups[] = {
        {"prototype set-up, released from (90, 90) deg", pointMasses(1, 1, 1, 1, 9.81), State{kPi / 2, kPi / 2, 0, 0, 0}},
        {"compound bars, released from (135, 170) deg", compoundArms(), State{135 * kPi / 180, 170 * kPi / 180, 0, 0, 0}},
    };
    std::printf("         Worst relative energy error over 60 s of chaotic motion, no friction or air:\n");
    double rk4Worst = 0.0;
    for (const Setup& su : setups) {
        std::printf("           %s\n", su.name);
        for (const Case& c : cases) {
            Simulation sim(su.params);
            sim.setIntegrator(c.method);
            sim.setTimeStep(c.h);
            sim.reset(su.s0);
            const double E0    = sim.energy().total();
            double       worst = 0.0;
            const long   n     = std::lround(60.0 / c.h);
            for (long i = 0; i < n && sim.step(); ++i)
                worst = std::max(worst, std::fabs(sim.energy().total() - E0) / E0);
            if (sim.diverged())
                std::printf("             %-48s  blew up after %.2f s\n", c.label, sim.time());
            else
                std::printf("             %-48s  %.1e\n", c.label, worst);
            if (c.isDefault) rk4Worst = std::max(rk4Worst, sim.diverged() ? 1.0 : worst);
        }
    }
    char buf[160];
    std::snprintf(buf, sizeof buf, "RK4 at the default step: %.1e (limit 1e-6)", rk4Worst);
    result(rk4Worst < 1e-6, "Energy is conserved without friction and drag", buf);
}

void testReversibility() {
    // Run forward, flip the velocities, run back: a conservative system must retrace its path.
    const Params p  = pointMasses(1, 1, 1, 1, 9.81);
    const State  s0 = {kPi / 2, kPi / 2, 0, 0, 0};
    const double T  = 3.0;
    State mid = run(p, Integrator::RK4, 0.0005, s0, T);
    mid.w1 = -mid.w1;
    mid.w2 = -mid.w2;
    const State back = run(p, Integrator::RK4, 0.0005, mid, T);
    const double err = std::max(std::fabs(back.th1 - s0.th1), std::fabs(back.th2 - s0.th2));
    char buf[160];
    std::snprintf(buf, sizeof buf, "3 s forward + 3 s backward through chaotic motion: returned within %.1e rad", err);
    result(err < 1e-6, "Time reversibility", buf);
}

void testDissipation() {
    // Realistic lab rig: aluminium arms, steel balls, ball bearings, sea-level air.
    Params p;
    p.arm[0] = Arm{0.40, 0.15, 0, 0.12, 0};
    p.arm[1] = Arm{0.35, 0.10, 0, 0.10, 0};
    p.jointFriction = 0.0004;
    p.airDensity    = kSeaLevelAirDensity;
    applyRealMaterials(p);
    Simulation sim(p);
    sim.reset(State{120 * kPi / 180, 160 * kPi / 180, 0, 0, 0});
    const double E0 = sim.energy().total();
    double prev = E0, maxRise = 0.0, worstBalance = 0.0;
    const long n = std::lround(60.0 / sim.timeStep());
    for (long i = 0; i < n; ++i) {
        sim.step();
        const double E = sim.energy().total();
        maxRise      = std::max(maxRise, (E - prev) / E0);
        prev         = E;
        worstBalance = std::max(worstBalance, std::fabs(sim.energyBalanceError()));
    }
    const double lost = sim.state().dissipated / E0;
    char buf[260];
    std::snprintf(buf, sizeof buf,
                  "lab rig, 60 s: %.1f%% of the energy dissipated; mechanical energy never rose "
                  "(max step rise %.1e); energy-balance error %.1e",
                  100.0 * lost, maxRise, worstBalance);
    result(maxRise <= 1e-12 && worstBalance < 1e-8 && lost > 0.0, "Friction and air drag only ever remove energy", buf);
}

void testMotors() {
    // Statics: the torques that balance gravity hold the arms still at any angle.
    std::mt19937_64 rng(99);
    std::uniform_real_distribution<double> angle(-kPi, kPi), torque(-3.0, 3.0);
    Params p = compoundArms();
    p.jointFriction = 0.01;
    p.airDensity    = kSeaLevelAirDensity;
    Model model(p);
    const ArmInertia A = model.inertia(0), B = model.inertia(1);
    const double     g = p.gravity;
    double worstHold = 0.0;
    for (int i = 0; i < 1000; ++i) {
        const State s{angle(rng), angle(rng), 0.0, 0.0, 0.0};
        Drive d;
        d.elbow    = B.S * g * std::sin(s.th2);
        d.shoulder = (A.S + B.m * A.L) * g * std::sin(s.th1) + d.elbow;
        model.setDrive(d);
        const State r = rates(model, s);
        worstHold = std::max(worstHold, std::fabs(r.w1) + std::fabs(r.w2));
    }
    // Work-energy balance: kinetic + potential + dissipated - motor work stays constant under
    // random torques that change every 20 ms, with friction and drag.
    Simulation sim(p);
    sim.reset(State{0.3, -0.2, 0.0, 0.0, 0.0});
    double worstBalance = 0.0;
    const long n = std::lround(30.0 / sim.timeStep());
    for (long i = 0; i < n; ++i) {
        if (i % 40 == 0) sim.setDrive(Drive{torque(rng), torque(rng)});
        sim.step();
        worstBalance = std::max(worstBalance, std::fabs(sim.energyBalanceError()));
    }
    char buf[300];
    std::snprintf(buf, sizeof buf,
                  "holding torques balance gravity at 1000 random angles (max acceleration %.1e rad/s^2); 30 s of "
                  "random torques with friction and drag: motors put in %.2f J, energy-balance error %.1e",
                  worstHold, sim.motorWork(), worstBalance);
    result(worstHold < 1e-9 && worstBalance < 1e-8 && sim.motorWork() != 0.0, "Motor torques: statics and work-energy balance", buf);
}

void testConvergenceOrder() {
    const Params p  = pointMasses(1, 1, 1, 1, 9.81);
    const State  s0 = {kPi / 3, kPi / 4, 0, 0, 0};
    const double T  = 2.0;
    const State  ref = run(p, Integrator::RK4, 1e-5, s0, T);
    auto err = [&](const State& s) { return std::hypot(s.th1 - ref.th1, s.th2 - ref.th2); };
    const double r1 = err(run(p, Integrator::RK4, 0.02, s0, T));
    const double r2 = err(run(p, Integrator::RK4, 0.01, s0, T));
    const double r3 = err(run(p, Integrator::RK4, 0.005, s0, T));
    const double e1 = err(run(p, Integrator::EulerCromer, 0.004, s0, T));
    const double e2 = err(run(p, Integrator::EulerCromer, 0.002, s0, T));
    const double e3 = err(run(p, Integrator::EulerCromer, 0.001, s0, T));
    const double orderRK4 = 0.5 * (std::log2(r1 / r2) + std::log2(r2 / r3));
    const double orderEC  = 0.5 * (std::log2(e1 / e2) + std::log2(e2 / e3));
    char buf[200];
    std::snprintf(buf, sizeof buf, "measured order: RK4 %.2f (expected 4), Euler-Cromer %.2f (expected 1)", orderRK4, orderEC);
    result(std::fabs(orderRK4 - 4.0) < 0.3 && std::fabs(orderEC - 1.0) < 0.3, "Integrator convergence order", buf);
}

void reportChaos() {
    const Params p = pointMasses(1, 1, 1, 1, 9.81);
    Simulation a(p), b(p);
    a.reset(State{kPi / 2, kPi / 2, 0, 0, 0});
    b.reset(State{kPi / 2 + 1e-9, kPi / 2, 0, 0, 0});
    while (a.time() < 60.0 && std::fabs(a.state().th2 - b.state().th2) < 0.1) {
        a.step();
        b.step();
    }
    std::printf("  [INFO] Chaos: two prototype runs that start 1e-9 rad apart differ by 0.1 rad after %.1f s\n",
                a.time());
}

}  // namespace

int main() {
    std::printf("Double pendulum physics checks\n");
    std::printf("==============================\n");
    testPointMassLimit();
    testLagrangeConsistency();
    testNormalModes();
    testLargeAmplitudePeriod();
    testEnergyConservation();
    testReversibility();
    testDissipation();
    testMotors();
    testConvergenceOrder();
    reportChaos();
    std::printf("==============================\n");
    if (gFailures == 0) std::printf("All checks passed.\n");
    else std::printf("%d check(s) FAILED.\n", gFailures);
    return gFailures == 0 ? 0 : 1;
}
