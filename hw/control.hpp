// =============================================================================
//  hw/control.hpp  -  the program on the bench's computer
// =============================================================================
//  tune() works out the program's gains from the parts; controlRound() is one
//  round of its control loop: read the sensors, plan, work out a torque (or, for a
//  servo or a stepper motor, a position) for each joint, and send it to the drivers.
//  It knows only what a real program would: the readings of its sensors, the data
//  sheets of its motors, and the masses and lengths of the arms.
//
//  Hold a pose and Follow a motion move a target along a smooth path and keep the
//  joints on it with a PID controller each. With the model switched on they add the
//  torque the motion needs by itself (the arms' weight and inertia), so that the
//  PID controllers only correct what is left.
//
//  Swing up & balance, with a motor on each joint that takes torques: arm 2 is held
//  in line with arm 1, and arm 1 pushed the way it swings until it has the energy
//  to stand upright. Close to that a linear-quadratic regulator (LQR) takes over,
//  designed for the arms, the motors' own inertia and the loop's delays. With one
//  motor, on the shoulder, arm 1 is raised and moved to and fro until arm 2, which
//  swings from it, stands up too. Servos and steppers that take only positions
//  simply raise the arms.
// =============================================================================
#pragma once

#include <array>

#include "rig.hpp"

namespace hw {

// ---- 4 x 4 matrices ----------------------------------------------------------------------------------
using Mat4 = std::array<std::array<double, 4>, 4>;

inline Mat4 identity(double d = 1.0) {
    Mat4 m{};
    for (int i = 0; i < 4; ++i) m[i][i] = d;
    return m;
}
inline Mat4 times(const Mat4& a, const Mat4& b) {
    Mat4 m{};
    for (int i = 0; i < 4; ++i)
        for (int k = 0; k < 4; ++k)
            for (int j = 0; j < 4; ++j) m[i][j] += a[i][k] * b[k][j];
    return m;
}
inline Mat4 plus(const Mat4& a, const Mat4& b) {
    Mat4 m = a;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) m[i][j] += b[i][j];
    return m;
}
inline Mat4 transposed(const Mat4& a) {
    Mat4 m{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) m[i][j] = a[j][i];
    return m;
}
// The inverse, by elimination with the largest pivot in the column.
inline Mat4 inverse(Mat4 a) {
    Mat4 m = identity();
    for (int c = 0; c < 4; ++c) {
        int best = c;
        for (int i = c + 1; i < 4; ++i)
            if (std::fabs(a[i][c]) > std::fabs(a[best][c])) best = i;
        std::swap(a[c], a[best]);
        std::swap(m[c], m[best]);
        const double d = 1.0 / a[c][c];
        for (int j = 0; j < 4; ++j) a[c][j] *= d, m[c][j] *= d;
        for (int i = 0; i < 4; ++i) {
            if (i == c) continue;
            const double k = a[i][c];
            for (int j = 0; j < 4; ++j) a[i][j] -= k * a[c][j], m[i][j] -= k * m[c][j];
        }
    }
    return m;
}

// ---- The torques a motion needs ------------------------------------------------------------------------
struct Arms {
    double t1 = 0.0, t2 = 0.0, w1 = 0.0, w2 = 0.0;  // from straight down, and their speeds
};

// The motors' torques that speed the joints up by a1 and a2 (rad/s^2; joint 2 is arm 2 against arm 1), for the
// joints the program drives; the others move as they must.
inline void torquesFor(const Plant& p, const Arms& x, double a1, double a2, const bool driven[2], double out[2]) {
    const double c = p.M12 * std::cos(x.t1 - x.t2), d = p.M12 * std::sin(x.t1 - x.t2);
    const double h1 = d * x.w2 * x.w2 + p.G1 * std::sin(x.t1), h2 = -d * x.w1 * x.w1 + p.G2 * std::sin(x.t2);
    if (!driven[1]) a2 = -(h2 + (c + p.M22) * a1) / (p.M22 + p.r2);
    else if (!driven[0]) a1 = -((c + p.M22) * a2 + h1 + h2) / (p.M11 + 2.0 * c + p.M22 + p.r1);
    const double both = c * a1 + p.M22 * (a1 + a2) + h2;  // on arm 2
    out[0]            = driven[0] ? p.M11 * a1 + c * (a1 + a2) + h1 + both + p.r1 * a1 : 0.0;
    out[1]            = driven[1] ? both + p.r2 * a2 : 0.0;
}

// The other way round: how the motors' torques speed the joints up.
inline void motionFrom(const Plant& p, const Arms& x, const double u[2], double a[2]) {
    const double c = p.M12 * std::cos(x.t1 - x.t2), d = p.M12 * std::sin(x.t1 - x.t2);
    const double m11 = p.M11 + p.r1 + p.r2, m12 = c - p.r2, m22 = p.M22 + p.r2, det = m11 * m22 - m12 * m12;
    const double f1 = u[0] - u[1] - d * x.w2 * x.w2 - p.G1 * std::sin(x.t1), f2 = u[1] + d * x.w1 * x.w1 - p.G2 * std::sin(x.t2);
    a[0]            = (m22 * f1 - m12 * f2) / det;
    a[1]            = (m11 * f2 - m12 * f1) / det - a[0];
}

// ---- Tuning ------------------------------------------------------------------------------------------------
// The balance: the torques u = -K x that bring both arms upright with the least sum of the squares of x and u. The
// pendulum is linearised there and stepped by 4 ms; the Riccati equation is solved by doubling.
inline void tuneBalance(Rig& r) {
    r.canBalance   = false;
    const Plant& p = r.plant;
    const bool   on[2] = {r.axis[0].torqueLike(), r.axis[1].torqueLike()};
    if (!on[0] && !on[1]) return;
    const double M11 = p.M11 + p.r1 + p.r2, M12 = p.M12 - p.r2, M22 = p.M22 + p.r2, det = M11 * M22 - M12 * M12;
    if (!(det > 0.0)) return;
    const double i11 = M22 / det, i12 = -M12 / det, i22 = M11 / det;  // the mass matrix, inverted
    Mat4         A{};
    A[0][2] = A[1][3] = 1.0;
    A[2]              = {i11 * p.G1, i12 * p.G2, 0.0, 0.0};
    A[3]              = {i12 * p.G1, i22 * p.G2, 0.0, 0.0};
    const double B[4][2] = {{0, 0}, {0, 0}, {i11, i12 - i11}, {i12, i22 - i12}};

    // One step: F = exp(A T), and the integral of it times B for torques held during the step.
    const double T    = 0.004;
    Mat4         term = identity(), F = identity(), held = identity(T);
    for (int n = 1; n < 14; ++n) {
        term = times(term, A);
        for (auto& row : term)
            for (double& v : row) v *= T / n;
        F = plus(F, term);
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j) held[i][j] += term[i][j] * T / (n + 1);
    }
    double H[4][2] = {};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 2; ++j)
            for (int k = 0; k < 4; ++k) H[i][j] += held[i][k] * B[k][j];

    // The torques' weight is raised until the motion is no quicker than the loop's delays allow.
    double weight = 1.0;
    for (int attempt = 0; attempt < 12; ++attempt, weight *= 2.0) {
        double R[2];
        for (int m = 0; m < 2; ++m) {
            // (With one motor it is to move the arm gently, however strong it is: some 60 rad/s^2 at the most.)
            const double most = on[0] && on[1] ? r.axis[m].torque : std::min(r.axis[m].torque, 60.0 / std::fabs(B[2 + m][m]));
            R[m]              = weight / (most * most + 1e-12);
        }
        Mat4 G{}, P{}, X = F;
        for (int i = 0; i < 4; ++i) {
            P[i][i] = i < 2 ? 100.0 : 1.0;
            for (int j = 0; j < 4; ++j)
                for (int m = 0; m < 2; ++m)
                    if (on[m]) G[i][j] += H[i][m] * H[j][m] / R[m];
        }
        for (int k = 0; k < 40; ++k) {
            const Mat4 W = inverse(plus(identity(), times(G, P)));  // (I + G P)^-1
            const Mat4 XW = times(X, W), Xt = transposed(X);
            const Mat4 dP = times(Xt, times(P, times(W, X)));
            G             = plus(G, times(XW, times(G, Xt)));
            X             = times(XW, X);
            P             = plus(P, dP);
            double change = 0.0, size = 0.0;
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j) {
                    change = std::max(change, std::fabs(dP[i][j]));
                    size   = std::max(size, std::fabs(P[i][j]));
                }
            if (!std::isfinite(size) || size > 1e15) return;  // it cannot be balanced
            if (change <= 1e-12 * size) break;
        }
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < i; ++j) P[i][j] = P[j][i] = 0.5 * (P[i][j] + P[j][i]);

        // K = (R + H'P H)^-1 H'P F, over the motors there are.
        double S[2][2] = {}, W[2][4] = {}, K[2][4] = {};
        for (int m = 0; m < 2; ++m) {
            for (int i = 0; i < 4; ++i)
                for (int k = 0; k < 4; ++k) {
                    for (int n = 0; n < 2; ++n)
                        if (on[m] && on[n]) S[m][n] += H[i][m] * P[i][k] * H[k][n];
                    if (on[m])
                        for (int j = 0; j < 4; ++j) W[m][j] += H[i][m] * P[i][k] * F[k][j];
                }
            S[m][m] += on[m] ? R[m] : 1.0;
        }
        const double sd = S[0][0] * S[1][1] - S[0][1] * S[1][0];
        for (int j = 0; j < 4; ++j) {
            K[0][j] = (S[1][1] * W[0][j] - S[0][1] * W[1][j]) / sd;
            K[1][j] = (S[0][0] * W[1][j] - S[1][0] * W[0][j]) / sd;
        }

        // How fast it damps the speeds: the larger eigenvalue of B Kd.
        double D[2][2] = {};
        for (int i = 0; i < 2; ++i)
            for (int j = 0; j < 2; ++j)
                for (int m = 0; m < 2; ++m)
                    if (on[m]) D[i][j] += B[2 + i][m] * K[m][2 + j];
        const double half = 0.5 * (D[0][0] + D[1][1]), root = half * half - (D[0][0] * D[1][1] - D[0][1] * D[1][0]);
        // (With one motor its two halves work against each other, and what counts is their sum; twice as fast as the arms
        // fall is enough there, and leaves it calm.)
        const bool   both    = on[0] && on[1];
        const double fastest = !both ? 2.0 * half : root > 0.0 ? std::fabs(half) + std::sqrt(root) : std::sqrt(half * half - root);
        const double enough  = both ? r.bandwidth : std::min(r.bandwidth, 6.0 * std::sqrt(p.G2 / p.M22));

        // It takes over where it would ask no motor for more than 1.6 times what it can give: x'P x <= reach. With one
        // motor that is not the limit, but how far arm 1 has to go to get under arm 2: as if that leant by 15 degrees.
        const Mat4 Pi = inverse(P);
        r.reach       = 1e300;
        for (int m = 0; m < 2; ++m) {
            double q = 0.0;
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j) q += K[m][i] * Pi[i][j] * K[m][j];
            const double most = 1.6 * r.axis[m].torque;
            if (on[m] && q > 0.0) r.reach = std::min(r.reach, most * most / q);
            for (int j = 0; j < 4; ++j) r.gain4[m][j] = on[m] ? K[m][j] : 0.0;
        }
        if (!both) r.reach = std::min(r.reach, P[1][1] * 0.26 * 0.26);
        for (int i = 0; i < 4; ++i) {
            for (int j = 0; j < 4; ++j) r.cost[i][j] = P[i][j];
            r.lead[i] = A[2][i] - (on[0] ? B[2][0] * K[0][i] : 0.0) - (on[1] ? B[2][1] * K[1][i] : 0.0);
        }
        r.canBalance = std::isfinite(r.reach);
        if (fastest <= enough) break;
    }
}

// The loop's delays - half a round, its work, the sensors, the speeds' filter (a quarter of it, if the model foresees
// the rest) - set how quick it can be; the arms' inertia then gives the torques for it.
inline void tune(Rig& r) {
    const double* g   = r.program.g;
    const double  lag = 0.5 * r.loop + r.busy + 0.5 * r.jitter + std::max(r.axis[0].lag, r.axis[1].lag) +
                       (r.program.model ? 0.25 : 1.0) / (2.0 * kPi * g[gFilter]);
    r.bandwidth       = 0.35 / lag;
    const Plant& p    = r.plant;
    const double inertia[2] = {p.M11 + 2.0 * p.M12 + p.M22 + p.r1, p.M22 + p.r2};  // the arms in line, turned by each joint
    const double weight[2]  = {std::fabs(p.G1 + p.G2), std::fabs(p.G2)};
    for (int j = 0; j < 2; ++j) {
        const Axis&  a    = r.axis[j];
        const double most = std::max(a.torque, 1e-6), top = g[gSpeed] * kDeg;
        // (The give of the gears limits it too.)
        const double w = std::min({r.bandwidth / 2.2, 22.0, std::sqrt(8.0 * most / inertia[j]), 0.2 * std::sqrt(a.K / inertia[j]) + 4.0});
        r.push[j]      = std::clamp((0.8 * most - weight[j]) / inertia[j], 0.15 * most / inertia[j], top / 0.12);
        const int at   = j ? gKp2 : gKp1;
        if (r.program.autoTune) r.gain[j] = {inertia[j] * w * w, inertia[j] * w * w * w / 8.0, 1.8 * inertia[j] * w};
        else r.gain[j] = {g[at], g[at + 1], g[at + 2]};
    }
    if (r.program.mode == mBalance) tuneBalance(r);
}

// ---- One round of the loop ------------------------------------------------------------------------------------
// Moves `at` to `goal`, no faster than `top`, speeding up and slowing down by no more than `push`.
inline void glide(double& at, double& speed, double& accel, double goal, double top, double push, double dt) {
    const double k = 9.0, away = goal - at, soft = push / (k * k), d = std::fabs(away);
    const double want   = std::copysign(std::min(top, d > soft ? std::sqrt(2.0 * push * (d - 0.5 * soft)) : k * d), away);
    const double change = std::clamp(want - speed, -push * dt, push * dt);
    accel               = change / dt;
    speed += change;
    at += speed * dt;
}

// A joint's target as the angle it can go to: within a servo's range, else the nearest way round.
inline double goalFor(const Axis& a, double from, double target) {
    if (!a.limited()) return from + wrapped(target - from);
    const double centre = 0.5 * (a.low + a.high);
    return std::clamp(centre + wrapped(target - centre), a.low, a.high);
}

// The plan and the commands, from the angles and speeds x as measured.
inline void planRound(const Rig& r, State& s, const Arms& x, double t, double dt) {
    const Program& p         = r.program;
    const double*  g         = p.g;
    const bool     driven[2] = {r.axis[0].driven, r.axis[1].driven};
    if (p.mode == mOff) {
        for (AxisState& m : s.a) {
            m.ref = m.mid = m.angle;
            m.refSpeed = m.midSpeed = 0.0;
        }
        return;
    }

    // ---- What a joint's motor is told: a torque, as the share of the voltage or the current that makes it, or a place.
    auto limit = [&](int j) {  // N m; less when the winding or the driver gets too hot
        const Axis&      a = r.axis[j];
        const AxisState& m = s.a[j];
        if (!p.protect) return a.torque;
        const double cool = std::clamp((a.hottest - m.winding) / (0.2 * (a.hottest - kRoom)), 0.0, 1.0);
        const double chip = std::clamp((1.5 - m.load) / 0.4, 0.05, 1.0);
        return a.torque * std::min(cool, chip);
    };
    // `want` less `damping` times the joint's speed over `pace`; `turning`: the speed to take the motor's friction from.
    auto torque = [&](int j, double want, double damping, double pace, double turning) {
        const Axis& a = r.axis[j];
        AxisState&  m = s.a[j];
        if (!a.torqueLike()) return;
        const double most = limit(j);
        m.sentDamping     = a.damps ? damping : 0.0;
        m.sentPace        = pace;
        if (!a.damps) want -= damping * (m.speed - pace);
        m.atLimit         = std::fabs(want) > 1.001 * most;
        m.asked = want = std::clamp(want, -most, most);
        // The motor's own friction is added, the way it turns, or at rest the way it is to.
        const double moves = std::clamp(turning / 0.2, -1.0, 1.0);
        if (p.model) want += a.friction * (moves + (1.0 - std::fabs(moves)) * std::clamp(want / (0.5 * a.friction + 1e-9), -1.0, 1.0));
        const double amps = std::clamp(want / a.Kt, -a.peak, a.peak);
        if (a.control == kCurrent) {
            m.sent = amps;
        } else {
            const double volts = amps * (a.R + a.bridge) + a.Ke * m.speed + std::copysign(a.drop, amps);
            m.sent = std::round(std::clamp(volts / r.supply[a.supply].volts, -1.0, 1.0) * a.levels) / a.levels;
        }
    };
    auto place = [&](int j) {
        const Axis& a = r.axis[j];
        if (a.placed()) s.a[j].sent = std::clamp(s.a[j].ref, a.low, a.high);
    };

    if (p.mode == mManual) {
        for (int j = 0; j < 2; ++j) {
            const Axis&  a = r.axis[j];
            AxisState&   m = s.a[j];
            const double k = g[gManual1 + j] * 0.01;
            if (a.type == tStepper) {  // turns at up to a turn a second
                m.refSpeed = k * 2.0 * kPi;
                m.ref += m.refSpeed * dt;
            } else if (a.placed()) {  // to either side of its middle
                const double reach = a.limited() ? 0.5 * (a.high - a.low) : kPi, centre = a.limited() ? 0.5 * (a.low + a.high) : 0.0;
                glide(m.ref, m.refSpeed, m.refAccel, centre + k * reach, g[gSpeed] * kDeg, r.push[j], dt);
            } else {
                m.ref      = m.angle;
                m.refSpeed = 0.0;
                if (a.control == kVoltage) m.sent = std::round(k * a.levels) / a.levels;
                else if (a.control == kCurrent) m.sent = k * std::min(a.peak, (a.torque + a.friction) / a.Kt);
            }
            m.mid      = m.ref;
            m.midSpeed = m.refSpeed;
            place(j);
        }
        return;
    }

    // ---- Swing up and balance, with motors that take torques.
    const bool two = r.axis[0].torqueLike() && r.axis[1].torqueLike();
    const bool one = r.axis[0].torqueLike() && !r.axis[1].driven;
    if (p.mode == mBalance && r.canBalance && (two || one)) {
        const Plant& q    = r.plant;
        const double e[4] = {wrapped(x.t1 - kPi), wrapped(x.t2 - kPi), x.w1, x.w2};
        double       cost = 0.0;
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j) cost += e[i] * r.cost[i][j] * e[j];
        // Both arms in line, as one pendulum: with this inertia, weight and rate of falling from upright.
        const double J = q.M11 + 2.0 * q.M12 + q.M22 + q.r1, G = q.G1 + q.G2, fall = std::sqrt(G / J), hold = limit(0) / G;
        const bool   inLine = two && std::fabs(e[0] - e[1]) < 0.2 && std::fabs(x.w2 - x.w1) < 1.5 && std::fabs(e[0]) < 0.5;
        if (s.phase == 0 && (cost <= r.reach || (inLine && std::fabs(e[0] + x.w1 / fall) < 0.6 * hold))) {
            s.phase = 1;
            s.lift = s.still = 0.0;
            s.began          = t;
        } else if (s.phase == 1) {
            // It has fallen; or it leans, held by a motor that has nothing left to raise it with.
            const bool leans = (s.a[0].atLimit || s.a[1].atLimit) && std::fabs(x.w1) + std::fabs(x.w2) < 0.1;
            s.still          = leans ? s.still + dt : 0.0;
            if (std::fabs(e[0]) > 0.9 || std::fabs(e[1]) > 0.9 || s.still > 0.5) {
                s.phase  = 0;
                s.raised = false;
                if (t - s.began > 1.0) ++s.falls;
                s.began = t;
                s.still = 0.0;
            }
        }
        double u[2];
        if (one) {
            // Arm 2 is balanced by how arm 1 speeds up. On the way up arm 1 is raised first; then it moves to and fro about
            // upright so as to push arm 2 the way it swings, until that has the energy to stand up.
            AxisState& m  = s.a[0];
            double     a1 = 0.0;
            if (s.phase == 1) {
                for (int i = 0; i < 4; ++i) a1 += r.lead[i] * e[i];
            } else {
                const double have = 0.5 * q.M22 * x.w2 * x.w2 + q.G2 * (1.0 - std::cos(x.t2)), need = 2.0 * q.G2;
                const double beat = std::sqrt(q.G2 / q.M22), c = std::cos(x.t1 - x.t2);
                const int    way  = x.w2 > 0.0 ? 1 : -1;
                if (std::fabs(e[0]) < 0.2 && std::fabs(x.w1) < 1.0) s.raised = true;
                if (std::fabs(e[0]) > 0.8) s.raised = false;
                if (way != s.way && have > 1.6 * q.G2) s.lift = std::min(s.lift + 0.6 * std::max(0.0, need - have), 0.4 * q.G2);
                if (std::fabs(e[1]) < 0.3) s.lift = std::max(0.0, s.lift - 8.0 * dt * std::max(0.0, have - need));
                s.way          = way;
                const double k = s.raised ? 0.45 * beat : 5.0;
                a1             = std::clamp(-k * k * e[0], -r.push[0], r.push[0]) - 1.6 * k * m.refSpeed;
                if (s.raised) a1 -= 0.3 * beat * beat * std::clamp(5.0 * (need + s.lift - have) / need, -1.0, 1.0) * std::tanh(4.0 * x.w2 * c / beat);
            }
            // The model gives the torque for that; what is missing, the motor's own speed loop makes up, which friction and
            // the gears' play do not upset.
            m.refSpeed += a1 * dt + (x.w1 - m.refSpeed) * std::min(1.0, 4.0 * dt);
            m.ref = m.mid = m.angle;
            m.midSpeed    = m.refSpeed;
            torquesFor(q, x, a1, 0.0, driven, u);
            torque(0, u[0], q.M11 * std::min(120.0, 0.5 * r.bandwidth), m.refSpeed, m.refSpeed);
            return;
        }
        for (AxisState& m : s.a) {
            m.ref = m.mid = m.angle;
            m.refSpeed = m.midSpeed = 0.0;
        }
        if (s.phase == 1) {
            for (int j = 0; j < 2; ++j) {
                // (Its own joint's speed apart: the driver may see to that.)
                const double* k = r.gain4[j];
                const double  own = j ? k[3] : k[2] + k[3], other = j ? k[2] + k[3] : k[3];
                torque(j, -k[0] * e[0] - k[1] * e[1] - other * s.a[1 - j].speed, own, 0.0, 0.0);
            }
            return;
        }
        // It is to pass the top at a speed the balance can catch.
        const double slow = std::max(0.5 * r.reach / (r.cost[2][2] + 2.0 * r.cost[2][3] + r.cost[3][3]), 0.1 * hold * hold * G / J);
        const double need = 2.0 * G + std::clamp(0.5 * J * slow, 0.003 * G, 0.2 * G);
        const double have = 0.5 * J * x.w1 * x.w1 + G * (1.0 - std::cos(x.t1));
        if (std::fabs(x.w1) > 0.15) {
            const int way = x.w1 > 0.0 ? 1 : -1;
            // A swing that ends a little short of the top, for all the friction it met: aim higher the next time.
            if (way != s.way && have > 1.7 * G) s.lift = std::min(s.lift + 0.7 * std::max(0.0, need - have), 0.3 * G);
            s.way   = way;
            s.still = 0.0;
        } else if ((s.still += dt) > 0.4) {  // it hangs where the motor cannot lift it: back the other way
            s.way   = -s.way;
            s.still = 0.0;
        }
        if (std::fabs(e[0]) < 0.3) s.lift = std::max(0.0, s.lift - 8.0 * dt * std::max(0.0, have - need));  // too fast: lower
        const double most = limit(0) * std::min(1.0, (t - s.began) / 0.1), gain = r.gain[0].kd / std::sqrt(4.0 * G * J);
        const double push = s.way * std::clamp(gain * (need + s.lift - have), -most, most);
        torque(0, push, 0.0, 0.0, x.w1);
        // Arm 2 in line: the torque it needs to go along with arm 1, and what corrects it.
        const double a1 = (push - G * std::sin(x.t1)) / J;
        const bool   all[2] = {true, true};
        torquesFor(q, x, a1, 0.0, all, u);
        const Gains& k = r.gain[1];
        torque(1, u[1] - k.kp * wrapped(s.a[1].angle), k.kd, 0.0, 0.0);
        return;
    }

    // ---- Hold a pose, or follow a motion about it.
    const bool   up        = p.mode == mBalance;  // (motors that only take positions raise the arms)
    const double target[2] = {up ? kPi : g[gTarget1] * kDeg, up ? kPi : g[gTarget2] * kDeg};
    const double omega     = 2.0 * kPi * g[gBeat];
    s.beat                 = std::fmod(s.beat + omega * dt, 2.0 * kPi);
    double farthest = 0.0;
    for (int j = 0; j < 2; ++j) {
        const Axis&  a    = r.axis[j];
        AxisState&   m    = s.a[j];
        const double goal = goalFor(a, m.mid, j ? target[1] - target[0] : target[0]);
        if (!a.mounted) {
            m.ref = m.mid = m.angle;
            m.refSpeed = m.midSpeed = 0.0;
            continue;
        }
        glide(m.mid, m.midSpeed, m.midAccel, goal, std::min(g[gSpeed] * kDeg, 0.85 * a.speed), r.push[j], dt);
        farthest = std::max(farthest, std::fabs(m.mid - goal));
        const double wide = p.mode == mFollow ? g[gSwing1 + j] * kDeg : 0.0;
        m.swing += (wide - m.swing) * (1.0 - std::exp(-dt / 0.3));
    }
    if (up) s.phase = farthest < 0.02 ? 1 : 0;
    // Arm 1 swings by sin(beat), arm 2 by its own sine, later; the elbow makes the difference.
    const double late = s.beat - g[gPhase] * kDeg;
    const double s1 = s.a[0].swing * std::sin(s.beat), c1 = s.a[0].swing * std::cos(s.beat) * omega;
    const double s2 = s.a[1].swing * std::sin(late), c2 = s.a[1].swing * std::cos(late) * omega;
    const double move[2] = {s1, r.axis[0].mounted ? s2 - s1 : s2}, fast[2] = {c1, r.axis[0].mounted ? c2 - c1 : c2};
    const double curve[2] = {-s1 * omega * omega, -move[1] * omega * omega};
    for (int j = 0; j < 2; ++j) {
        AxisState& m = s.a[j];
        if (!r.axis[j].mounted) continue;
        m.ref      = m.mid + move[j];
        m.refSpeed = m.midSpeed + fast[j];
        m.refAccel = m.midAccel + curve[j];
        place(j);
    }
    double u[2] = {};
    if (p.model) torquesFor(r.plant, x, s.a[0].refAccel, s.a[1].refAccel, driven, u);
    for (int j = 0; j < 2; ++j) {
        AxisState& m = s.a[j];
        if (!r.axis[j].torqueLike()) continue;
        if (r.axis[j].sense == kSenseNone) {  // it cannot close the loop without the angle
            torque(j, 0.0, 0.0, 0.0, 0.0);
            continue;
        }
        const Gains& k    = r.gain[j];
        const double away = m.ref - m.angle, want = u[j] + k.kp * away + m.sum;
        torque(j, want, k.kd, m.refSpeed, m.refSpeed);
        if (!m.atLimit || want * away < 0.0) m.sum += k.ki * away * dt;  // (it does not build up while the motor gives all it can)
        const double most = r.axis[j].torque;
        m.sum             = std::clamp(m.sum, -most, most);
    }
}

inline void controlRound(const Rig& r, State& s, double t, double dt) {
    const Program& p = r.program;
    const double*  g = p.g;
    ++s.rounds;

    // ---- Read the sensors. The speeds are the angles' differences, smoothed; with the model, about the speeds that the
    // motors' torques should have given since.
    const double smooth = 1.0 - std::exp(-2.0 * kPi * g[gFilter] * dt);
    for (int j = 0; j < 2; ++j) {
        const Axis& a = r.axis[j];
        AxisState&  m = s.a[j];
        if (a.sense == kSenseNone) {  // it can only take the joint to be where it was sent (without a motor: hanging down)
            m.angle = a.mounted ? m.ref : j ? -s.a[0].angle : 0.0;
            m.speed = a.mounted ? m.refSpeed : j ? -s.a[0].speed : 0.0;
            continue;
        }
        double v = a.sense == kSenseMotor ? m.phi : m.seen;
        if (a.error > 0.0) v += a.error * std::sin(v + 0.9 + 2.0 * j);
        if (a.noise > 0.0) v += a.noise * gaussian(s.noise);
        if (a.count > 0.0) v = a.count * std::floor(v / a.count + 0.5);
        if (a.sense == kSenseArm && j == 1) v -= s.a[0].angle;
        m.speed += m.accel * dt;
        m.speed += smooth * ((v - m.angle) / dt - m.speed);
        m.angle = v;
    }
    const Arms x{s.a[0].angle, s.a[0].angle + s.a[1].angle, s.a[0].speed, s.a[0].speed + s.a[1].speed};

    // ---- A new program starts from where the joints are.
    if (s.mode != p.mode) {
        s.mode  = p.mode;
        s.began = t;
        s.phase  = 0;
        s.raised = false;
        s.beat = s.still = s.lift = 0.0;
        for (AxisState& m : s.a) {
            m.mid = m.ref = m.angle;
            m.midSpeed = m.refSpeed = m.speed;
            m.midAccel = m.refAccel = m.sum = m.swing = 0.0;
        }
    }
    for (AxisState& m : s.a) {
        m.asked   = 0.0;
        m.atLimit = false;
    }
    planRound(r, s, x, t, dt);
    double       a[2];
    const double u[2] = {s.a[0].asked, s.a[1].asked};
    if (p.model) motionFrom(r.plant, x, u, a);
    for (int j = 0; j < 2; ++j) s.a[j].accel = !p.model || r.axis[j].placed() ? 0.0 : a[j];
}

}  // namespace hw
