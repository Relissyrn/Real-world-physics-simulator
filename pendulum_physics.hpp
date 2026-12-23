// =============================================================================
//  pendulum_physics.hpp  -  physics engine for a real-world double pendulum
// =============================================================================
//  Portable, header-only C++17. No dependencies beyond the standard library.
//
//  MODEL
//  Two rigid arms swing in a vertical plane. Arm 1 hangs from a fixed bearing
//  (the pivot), arm 2 hangs from a bearing at the end of arm 1 (the joint).
//  Each arm is a uniform solid rod with a solid ball ("bob") fixed to its end,
//  so every arm is a physical (compound) pendulum with a real mass
//  distribution and moment of inertia. With massless rods and zero-radius
//  balls the equations reduce exactly to the point-mass model of the original
//  prototype (sim1.cpp); physics_tests.cpp checks this.
//
//  Coordinates: theta1, theta2 = absolute arm angles measured from the
//  downward vertical, counter-clockwise positive (x to the right, y up).
//
//  Per arm i:
//      L_i  length, pivot to ball centre                      [m]
//      m_i  total mass (rod + ball)                           [kg]
//      S_i  first mass moment about the arm's own pivot       [kg m]   (= m_i * distance to its centre of mass)
//      J_i  moment of inertia about the arm's own pivot       [kg m^2]
//
//  Lagrange's equations, with d = theta1 - theta2:
//
//   [ J1 + m2 L1^2   L1 S2 cos d ] [theta1'']   [ -L1 S2 sin d w2^2 - (S1 + m2 L1) g sin theta1 ]   [Q1]
//   [ L1 S2 cos d    J2          ] [theta2''] = [ +L1 S2 sin d w1^2 -  S2 g sin theta2           ] + [Q2]
//
//  Q1, Q2 are the generalised torques of the dissipative forces:
//    * viscous friction in both bearings:  tau = -b * (relative angular velocity)
//    * quadratic air drag  F = -1/2 rho Cd A |v| v  on both balls, and per unit
//      length on both rods (component normal to the rod, "cross-flow")
//  The power they remove, P = -(Q1 w1 + Q2 w2) >= 0, is integrated together
//  with the motion, so  kinetic + potential + dissipated  is constant up to
//  the integrator's error: a built-in check of the simulation's accuracy.
//
//  Optional motors in the two bearings (a Drive, e.g. set by a controller)
//  add the generalised torques  Q1 += shoulder - elbow,  Q2 += elbow.
//  Simulation counts the work they do, so the balance becomes
//  kinetic + potential + dissipated - motor work = constant.
// =============================================================================
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace dp {

constexpr double kPi    = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;

// ---- Real-world constants -----------------------------------------------------
constexpr double kEarthGravity       = 9.81;    // m/s^2
constexpr double kSeaLevelAirDensity = 1.225;   // kg/m^3 (15 C, 101.325 kPa)
constexpr double kSteelDensity       = 7850.0;  // kg/m^3 (balls)
constexpr double kAluminiumDensity   = 2700.0;  // kg/m^3 (rods)
constexpr double kSphereDragCoef     = 0.47;    // smooth sphere,          Re ~ 1e3 .. 2e5
constexpr double kRodDragCoef        = 1.2;     // cylinder in cross-flow, Re ~ 1e3 .. 2e5

// Radius of a solid steel ball of the given mass [m].
inline double steelBallRadius(double mass) {
    return mass > 0.0 ? std::cbrt(3.0 * mass / (4.0 * kPi * kSteelDensity)) : 0.0;
}

// Diameter of a solid aluminium rod of the given mass and length [m].
inline double aluminiumRodDiameter(double mass, double length) {
    return (mass > 0.0 && length > 0.0) ? std::sqrt(4.0 * mass / (kPi * kAluminiumDensity * length)) : 0.0;
}

// ---- Parameters -----------------------------------------------------------------
struct Arm {
    double length      = 1.0;  // m   pivot -> ball centre
    double bobMass     = 1.0;  // kg  ball fixed at the end of the arm
    double bobRadius   = 0.0;  // m   0 = point mass
    double rodMass     = 0.0;  // kg  uniform rod from pivot to ball centre, 0 = massless
    double rodDiameter = 0.0;  // m   rod thickness (inertia and drag)
};

struct Params {
    Arm    arm[2];
    double gravity        = kEarthGravity;    // m/s^2
    double jointFriction  = 0.0;              // N m s/rad, viscous coefficient of each bearing
    double airDensity     = 0.0;              // kg/m^3, 0 = vacuum
    double sphereDragCoef = kSphereDragCoef;
    double rodDragCoef    = kRodDragCoef;
    double elbowMass      = 0.0;              // kg, carried at the elbow: a motor's body (hw/)
};

// Sizes every ball as solid steel and every rod as solid aluminium of the given mass.
inline void applyRealMaterials(Params& p) {
    for (Arm& a : p.arm) {
        a.bobRadius   = steelBallRadius(a.bobMass);
        a.rodDiameter = aluminiumRodDiameter(a.rodMass, a.length);
    }
}

// ---- Motors -------------------------------------------------------------------------
// Torques of motors in the two bearings. The shoulder motor sits in the pivot and turns
// arm 1 against the mount. The elbow motor sits in the joint and turns arm 2 against
// arm 1, which feels the reaction. Their generalised torques are
//     Q1 = shoulder - elbow,   Q2 = elbow
// and the power they put in is  shoulder * w1 + elbow * (w2 - w1).
struct Drive {
    double shoulder = 0.0;  // N m, on arm 1 from the mount (counter-clockwise +)
    double elbow    = 0.0;  // N m, on arm 2 from arm 1 (counter-clockwise +)
};

// ---- Mass properties --------------------------------------------------------------
struct ArmInertia {
    double L = 0.0;  // m       length
    double m = 0.0;  // kg      total mass
    double S = 0.0;  // kg m    first moment of mass about the arm's pivot
    double J = 0.0;  // kg m^2  moment of inertia about the arm's pivot
};

inline ArmInertia armInertia(const Arm& a) {
    const double L    = a.length;
    const double rodR = 0.5 * a.rodDiameter;
    ArmInertia r;
    r.L = L;
    r.m = a.rodMass + a.bobMass;
    r.S = a.rodMass * 0.5 * L + a.bobMass * L;
    // Solid cylinder about a transverse axis through one end: m (L^2/3 + R^2/4).
    // Solid sphere about an axis at distance L from its centre: m (L^2 + 2/5 R^2).
    r.J = a.rodMass * (L * L / 3.0 + rodR * rodR / 4.0)
        + a.bobMass * (L * L + 0.4 * a.bobRadius * a.bobRadius);
    return r;
}

class Model {
public:
    Model() { set(Params{}); }
    explicit Model(const Params& p) { set(p); }

    void set(const Params& p) {
        p_     = p;
        in_[0] = armInertia(p.arm[0]);
        in_[1] = armInertia(p.arm[1]);
        // What rides on the elbow is a point mass at the end of arm 1.
        const double L1 = p.arm[0].length;
        in_[0].m += p.elbowMass;
        in_[0].S += p.elbowMass * L1;
        in_[0].J += p.elbowMass * L1 * L1;
    }
    const Params&     params()       const { return p_; }
    const ArmInertia& inertia(int i) const { return in_[i]; }

    // Motor torques: an input, not a parameter; they stay until changed.
    void         setDrive(const Drive& d) { drive_ = d; }
    const Drive& drive() const { return drive_; }

private:
    Params     p_;
    ArmInertia in_[2];
    Drive      drive_;
};

// ---- State ----------------------------------------------------------------------
// Also used for time derivatives (d/dt of every field).
struct State {
    double th1        = 0.0;  // rad    angle of arm 1 from the downward vertical (CCW +)
    double th2        = 0.0;  // rad    angle of arm 2 from the downward vertical (CCW +)
    double w1         = 0.0;  // rad/s  angular velocity of arm 1
    double w2         = 0.0;  // rad/s  angular velocity of arm 2
    double dissipated = 0.0;  // J      energy removed by friction and drag
};

inline State operator+(const State& a, const State& b) {
    return {a.th1 + b.th1, a.th2 + b.th2, a.w1 + b.w1, a.w2 + b.w2, a.dissipated + b.dissipated};
}
inline State operator*(const State& a, double k) {
    return {a.th1 * k, a.th2 * k, a.w1 * k, a.w2 * k, a.dissipated * k};
}
inline bool isFinite(const State& s) {
    return std::isfinite(s.th1) && std::isfinite(s.th2) && std::isfinite(s.w1) &&
           std::isfinite(s.w2) && std::isfinite(s.dissipated);
}

// ---- Forces -----------------------------------------------------------------------
// Generalised torques [N m] of bearing friction and air drag.
inline void dissipativeTorques(const Model& model, const State& s, double& Q1, double& Q2) {
    const Params& p = model.params();
    Q1 = 0.0;
    Q2 = 0.0;

    // Viscous bearing friction. The joint torque acts on arm 2 and, as a
    // reaction, on arm 1.
    if (p.jointFriction > 0.0) {
        const double b        = p.jointFriction;
        const double tauJoint = -b * (s.w2 - s.w1);  // on arm 2
        Q1 += -b * s.w1 - tauJoint;
        Q2 += tauJoint;
    }

    if (p.airDensity <= 0.0) return;

    const double rho = p.airDensity;
    const double L1 = p.arm[0].length, L2 = p.arm[1].length;
    const double c1 = std::cos(s.th1), s1 = std::sin(s.th1);
    const double c2 = std::cos(s.th2), s2 = std::sin(s.th2);
    // n_i = (cos th_i, sin th_i) is the direction a point on arm i moves when th_i grows.

    // Ball 1 moves with velocity L1 w1 n1.
    if (p.arm[0].bobRadius > 0.0) {
        const double r = p.arm[0].bobRadius;
        const double k = 0.5 * rho * p.sphereDragCoef * kPi * r * r;
        const double v = L1 * s.w1;
        Q1 += -k * std::fabs(v) * v * L1;
    }
    // Ball 2 moves with velocity L1 w1 n1 + L2 w2 n2.
    if (p.arm[1].bobRadius > 0.0) {
        const double r     = p.arm[1].bobRadius;
        const double k     = 0.5 * rho * p.sphereDragCoef * kPi * r * r;
        const double vx    = L1 * s.w1 * c1 + L2 * s.w2 * c2;
        const double vy    = L1 * s.w1 * s1 + L2 * s.w2 * s2;
        const double speed = std::sqrt(vx * vx + vy * vy);
        const double fx = -k * speed * vx, fy = -k * speed * vy;
        Q1 += (fx * c1 + fy * s1) * L1;  // F . d(position)/d(th1)
        Q2 += (fx * c2 + fy * s2) * L2;  // F . d(position)/d(th2)
    }
    // Rod 1: a point at distance x from the pivot moves at x*w1, normal to the rod.
    // Integral of the drag torque  -1/2 rho Cd D |x w1| (x w1) x  over x = 0..L1:
    if (p.arm[0].rodDiameter > 0.0) {
        const double k = 0.5 * rho * p.rodDragCoef * p.arm[0].rodDiameter;
        Q1 += -k * std::fabs(s.w1) * s.w1 * (L1 * L1 * L1 * L1) / 4.0;
    }
    // Rod 2: a point at distance x from the joint has normal velocity
    //   u(x) = L1 w1 cos(th1 - th2) + x w2,
    // integrated along the rod with 8-point Gauss-Legendre quadrature.
    if (p.arm[1].rodDiameter > 0.0) {
        static const double xg[8] = {-0.9602898564975363, -0.7966664774136267, -0.5255324099163290,
                                     -0.1834346424956498,  0.1834346424956498,  0.5255324099163290,
                                      0.7966664774136267,  0.9602898564975363};
        static const double wg[8] = {0.1012285362903763, 0.2223810344533745, 0.3137066458778873,
                                     0.3626837833783620, 0.3626837833783620, 0.3137066458778873,
                                     0.2223810344533745, 0.1012285362903763};
        const double k  = 0.5 * rho * p.rodDragCoef * p.arm[1].rodDiameter;
        const double cd = std::cos(s.th1 - s.th2);
        const double u0 = L1 * s.w1 * cd;
        double q1 = 0.0, q2 = 0.0;
        for (int i = 0; i < 8; ++i) {
            const double x = 0.5 * L2 * (1.0 + xg[i]);
            const double u = u0 + x * s.w2;
            const double f = -k * std::fabs(u) * u * (0.5 * L2 * wg[i]);  // force on this slice, along n2
            q1 += f * L1 * cd;  // n2 . d(position)/d(th1) = L1 cos(th1 - th2)
            q2 += f * x;        // n2 . d(position)/d(th2) = x
        }
        Q1 += q1;
        Q2 += q2;
    }
}

// ---- Equations of motion -------------------------------------------------------------
// Time derivative of the state.
inline State rates(const Model& model, const State& s) {
    const Params&     p = model.params();
    const ArmInertia& A = model.inertia(0);
    const ArmInertia& B = model.inertia(1);
    const double      g = p.gravity;

    const double d  = s.th1 - s.th2;
    const double sd = std::sin(d), cd = std::cos(d);

    // Mass matrix.
    const double M11 = A.J + B.m * A.L * A.L;
    const double M12 = A.L * B.S * cd;
    const double M22 = B.J;

    double Q1, Q2;
    dissipativeTorques(model, s, Q1, Q2);
    const Drive& u  = model.drive();
    const double U1 = u.shoulder - u.elbow, U2 = u.elbow;  // motor torques, as generalised torques

    // Centripetal coupling, gravity, dissipative and motor torques.
    const double F1 = -A.L * B.S * sd * s.w2 * s.w2 - (A.S + B.m * A.L) * g * std::sin(s.th1) + Q1 + U1;
    const double F2 =  A.L * B.S * sd * s.w1 * s.w1 -  B.S * g * std::sin(s.th2)              + Q2 + U2;

    const double det = M11 * M22 - M12 * M12;  // > 0 for any arm that has mass
    State dot;
    dot.th1        = s.w1;
    dot.th2        = s.w2;
    dot.w1         = (M22 * F1 - M12 * F2) / det;
    dot.w2         = (M11 * F2 - M12 * F1) / det;
    dot.dissipated = -(Q1 * s.w1 + Q2 * s.w2);
    return dot;
}

// ---- Energy -------------------------------------------------------------------------
struct Energy {
    double kinetic   = 0.0;  // J
    double potential = 0.0;  // J, zero when both arms hang straight down
    double total() const { return kinetic + potential; }
};

inline Energy energy(const Model& model, const State& s) {
    const ArmInertia& A = model.inertia(0);
    const ArmInertia& B = model.inertia(1);
    const double      g = model.params().gravity;
    const double M11 = A.J + B.m * A.L * A.L;
    const double M12 = A.L * B.S * std::cos(s.th1 - s.th2);
    const double M22 = B.J;
    Energy e;
    e.kinetic   = 0.5 * M11 * s.w1 * s.w1 + M12 * s.w1 * s.w2 + 0.5 * M22 * s.w2 * s.w2;
    e.potential = (A.S + B.m * A.L) * g * (1.0 - std::cos(s.th1)) + B.S * g * (1.0 - std::cos(s.th2));
    return e;
}

// Potential energy with both arms horizontal: a natural scale for relative energy errors.
inline double energyScale(const Model& model) {
    const ArmInertia& A = model.inertia(0);
    const ArmInertia& B = model.inertia(1);
    const double e = (A.S + B.m * A.L + B.S) * std::fabs(model.params().gravity);
    return e > 1e-12 ? e : 1.0;
}

// ---- Kinematics ---------------------------------------------------------------------
struct Vec2 {
    double x = 0.0, y = 0.0;
};

struct Kinematics {
    Vec2 joint, tip;        // m    centres of ball 1 and ball 2 (pivot at the origin, y up)
    Vec2 jointVel, tipVel;  // m/s
};

inline Kinematics kinematics(const Model& model, const State& s) {
    const double L1 = model.params().arm[0].length, L2 = model.params().arm[1].length;
    const double s1 = std::sin(s.th1), c1 = std::cos(s.th1);
    const double s2 = std::sin(s.th2), c2 = std::cos(s.th2);
    Kinematics k;
    k.joint    = {L1 * s1, -L1 * c1};
    k.tip      = {k.joint.x + L2 * s2, k.joint.y - L2 * c2};
    k.jointVel = {L1 * s.w1 * c1, L1 * s.w1 * s1};
    k.tipVel   = {k.jointVel.x + L2 * s.w2 * c2, k.jointVel.y + L2 * s.w2 * s2};
    return k;
}

// ---- Small-oscillation normal modes ---------------------------------------------------
// Linearised about the hanging equilibrium:  M0 theta'' + K theta = 0.
struct NormalModes {
    double omega[2] = {0.0, 0.0};  // rad/s; [0] = slow (in phase), [1] = fast (opposite phase)
    double shape[2] = {0.0, 0.0};  // amplitude ratio theta2/theta1 of each mode
    double period(int i) const { return omega[i] > 0.0 ? kTwoPi / omega[i] : 0.0; }
};

inline NormalModes normalModes(const Model& model) {
    const ArmInertia& A = model.inertia(0);
    const ArmInertia& B = model.inertia(1);
    const double g   = model.params().gravity;
    const double M11 = A.J + B.m * A.L * A.L, M12 = A.L * B.S, M22 = B.J;
    const double k1  = (A.S + B.m * A.L) * g, k2 = B.S * g;
    // det(K - lambda M0) = 0   ->   a lambda^2 - b lambda + c = 0
    const double a = M11 * M22 - M12 * M12;
    const double b = k1 * M22 + k2 * M11;
    const double c = k1 * k2;
    NormalModes nm;
    if (a <= 0.0 || c <= 0.0 || M12 == 0.0) return nm;
    const double root       = std::sqrt(std::max(0.0, b * b - 4.0 * a * c));
    const double lambdaFast = (b + root) / (2.0 * a);
    const double lambdaSlow = c / (a * lambdaFast);  // product of the roots is c/a (no cancellation)
    const double lambda[2]  = {lambdaSlow, lambdaFast};
    for (int i = 0; i < 2; ++i) {
        nm.omega[i] = std::sqrt(lambda[i]);
        nm.shape[i] = (k1 - lambda[i] * M11) / (lambda[i] * M12);
    }
    return nm;
}

// ---- Integrators ---------------------------------------------------------------------
enum class Integrator {
    RK4,          // classic 4th-order Runge-Kutta (default, accurate)
    EulerCromer,  // semi-implicit (symplectic) Euler: the prototype's scheme, 1st order
    Euler         // explicit Euler: 1st order and unstable, for comparison only
};

inline const char* integratorName(Integrator m) {
    switch (m) {
    case Integrator::RK4:         return "RK4";
    case Integrator::EulerCromer: return "Euler-Cromer";
    case Integrator::Euler:       return "Euler";
    }
    return "?";
}

// Advances the state by one step of size h [s].
inline void step(const Model& model, State& s, double h, Integrator method) {
    switch (method) {
    case Integrator::RK4: {
        const State k1 = rates(model, s);
        const State k2 = rates(model, s + k1 * (0.5 * h));
        const State k3 = rates(model, s + k2 * (0.5 * h));
        const State k4 = rates(model, s + k3 * h);
        s = s + (k1 + k2 * 2.0 + k3 * 2.0 + k4) * (h / 6.0);
        break;
    }
    case Integrator::EulerCromer: {
        const State d = rates(model, s);
        s.w1  += d.w1 * h;
        s.w2  += d.w2 * h;
        s.th1 += s.w1 * h;
        s.th2 += s.w2 * h;
        s.dissipated += d.dissipated * h;
        break;
    }
    case Integrator::Euler:
        s = s + rates(model, s) * h;
        break;
    }
}

// ---- Simulation -------------------------------------------------------------------------
// A model plus its evolving state, a fixed-step clock and diagnostics.
class Simulation {
public:
    explicit Simulation(const Params& p = Params{}) : model_(p) { reset(State{}); }

    // Parameters may change at any time; the motion continues from the current state.
    void setParams(const Params& p) {
        model_.set(p);
        rebaseline();
    }
    const Params& params() const { return model_.params(); }
    const Model&  model()  const { return model_; }

    void setIntegrator(Integrator m) {
        method_ = m;
        rebaseline();
    }
    Integrator integrator() const { return method_; }

    void   setTimeStep(double h) { h_ = std::clamp(h, 1e-6, 0.05); }
    double timeStep() const { return h_; }

    // Motor torques, applied from the next step on.
    void         setDrive(const Drive& d) { model_.setDrive(d); }
    const Drive& drive() const { return model_.drive(); }

    // Starts a new run from s0: clock, counters and energy bookkeeping restart.
    void reset(const State& s0) {
        s_            = s0;
        s_.dissipated = 0.0;
        t_            = 0.0;
        work_         = 0.0;
        flips_[0] = flips_[1] = 0;
        syncTurns();
        diverged_ = false;
        rebaseline();
    }

    // Overwrites the state without restarting the clock (used while dragging an arm).
    void setState(const State& s) {
        s_ = s;
        syncTurns();
        diverged_ = false;
        rebaseline();
    }

    // Advances one fixed time step. Returns false if the integration blew up;
    // the state then stays at the last good value.
    bool step() {
        if (diverged_) return false;
        State next = s_;
        dp::step(model_, next, h_, method_);
        if (!isFinite(next) || std::fabs(next.w1) > kMaxRate || std::fabs(next.w2) > kMaxRate) {
            diverged_ = true;
            return false;
        }
        // The torques are constant during the step, so their work is exactly torque x angle turned.
        const Drive& u = model_.drive();
        work_ += u.shoulder * (next.th1 - s_.th1) + u.elbow * ((next.th2 - next.th1) - (s_.th2 - s_.th1));
        s_ = next;
        t_ += h_;
        countFlips();
        return true;
    }

    const State& state()         const { return s_; }
    double       time()          const { return t_; }
    bool         diverged()      const { return diverged_; }
    int          flips(int arm)  const { return flips_[arm]; }
    Energy       energy()        const { return dp::energy(model_, s_); }
    double       motorWork()     const { return work_; }  // J put in by the motors since the reset

    // (kinetic + potential + dissipated - motor work) minus its value at the last
    // baseline, relative to the system's energy scale. Physically this is exactly
    // zero, so anything else is numerical integration error.
    double energyBalanceError() const {
        const double now = energy().total() + s_.dissipated - work_;
        return (now - eRef_) / std::max(energyScale(model_), std::fabs(eRef_));
    }

private:
    static constexpr double kMaxRate = 1.0e4;  // rad/s: anything faster is a numerical blow-up

    // Index of the full turn an angle is in; it changes whenever the arm passes upright.
    static long long turnIndex(double th) { return static_cast<long long>(std::floor((th + kPi) / kTwoPi)); }

    void syncTurns() {
        turn_[0] = turnIndex(s_.th1);
        turn_[1] = turnIndex(s_.th2);
    }
    void countFlips() {
        const long long t1 = turnIndex(s_.th1), t2 = turnIndex(s_.th2);
        flips_[0] += static_cast<int>(std::llabs(t1 - turn_[0]));
        flips_[1] += static_cast<int>(std::llabs(t2 - turn_[1]));
        turn_[0] = t1;
        turn_[1] = t2;
    }
    void rebaseline() { eRef_ = energy().total() + s_.dissipated - work_; }

    Model      model_;
    State      s_;
    Integrator method_   = Integrator::RK4;
    double     h_        = 0.0005;  // s
    double     t_        = 0.0;     // s
    double     work_     = 0.0;     // J, done by the motors
    double     eRef_     = 0.0;     // J
    bool       diverged_ = false;
    int        flips_[2] = {0, 0};
    long long  turn_[2]  = {0, 0};
};

}  // namespace dp
