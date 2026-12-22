// =============================================================================
//  ball_drop.hpp  -  balls of different elastic force falling on smooth asphalt
// =============================================================================
//  Portable, header-only C++17. drop_test.cpp compares it with measured bounces, and the simulator's
//  window shows it (key D, app/drop.cpp).
//
//  The fall is the engine's (pendulum_physics.hpp): its gravity, air density, drag coefficient of a ball, and RK4
//  with 0.5 ms steps. The pendulum's balls hang on rods and never touch anything, so the bounce is a model of its own.
//
//  The bounce. A ball pressed x deep pushes back with the elastic force F = K x^n:
//    n = 3/2  solid balls and thick-walled ones (Hertz); K comes from the measured contact time
//    n = 1    inflated balls: pressure times contact patch, so K = 2 pi R (pressure + wall)
//  On the way out the force is lower, so that the ball gets back only its measured share of the energy. For an
//  inflated ball that share is (pressure + wall on the way out) / (pressure + wall on the way in) [Allen].
//
//  The asphalt is a flat, level, smooth plane, so the balls bounce straight up. It is squeezed too, by its
//  measured stiffness, and where the pressure under a ball reaches its yield pressure it dents and keeps the
//  energy (Thornton 1997, J. Appl. Mech. 64, 383). Every bounce meets fresh asphalt.
//
//  Sources of the measurements, here and in drop_test.cpp
//    [Cross 1]  Cross 1999, Am. J. Phys. 67, 222: speeds, contact times, forces and squash of balls on a brass rod
//               (peak force and squash read off its Fig. 2)
//    [Cross 2]  Cross 1999, Sports Engineering 2, 23: a tennis ball at 1.4 to 14.3 m/s (read off Figs. 9 and 10);
//               it also quotes the rule for a tennis ball's rebound
//    [Cross 3]  Cross 2010, The Physics Teacher 48, 450: a golf ball on polished granite
//    [Mills]    Mills et al. 2022, Sports Engineering 25, 24: a football on a force platform
//    [Allen]    Allen & Allen 2022, arXiv:2202.03034: a basketball at 15 pressures
//    [FIFA]     Testing Manual, FIFA Quality Programme for Footballs, 2018: test 3, on metal, at 0.80 bar
//    [WSF]      World Squash Federation, Specifications for squash balls, 2013
//    [Gudmarsson] Gudmarsson et al. 2012, J. Acoust. Soc. Am. 132, 2304: stiffness of asphalt, 0.5 to 12 kHz
//    [Tokyo]    Tokyo Metropolitan Government, new technology no. 2021006, Fig. 3: golf and steel balls dropped 1 m
//               on asphalt paving (read off the bars)
//    [JSCE]     Higuchi et al. 2010, JSCE annual meeting V-038, Fig. 3: the usual range of the same test on asphalt
// =============================================================================
#pragma once

#include "pendulum_physics.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

namespace bounce {

using dp::kEarthGravity;
using dp::kPi;
using dp::kSeaLevelAirDensity;
using dp::kSphereDragCoef;

constexpr double kPsi         = 6894.757;  // Pa
constexpr double kBar         = 1.0e5;     // Pa
constexpr double kDefaultStep = 0.0005;    // s, the simulator's

// ---- Constants that are fitted, and to what ---------------------------------------------------------
// The wall of an inflated ball acts like extra pressure: this much on the way in, and this much on the way
// out. Least squares on the 15 rebounds of one basketball [Allen], with the engine's air drag in the fall and
// the floor taken as rigid: the paper does not say what it was made of.
constexpr double kWallIn  = 3.80 * kPsi;
constexpr double kWallOut = 0.73 * kPsi;
// Makes a one-inch steel ball dropped 1 m come back to 9 cm, as on dense asphalt [Tokyo].
constexpr double kAsphaltYield = 164.0e6;                     // Pa
constexpr double kYieldSoft = 68.0e6, kYieldHard = 206.0e6;  // the same for 3 cm and 12 cm, the usual range [JSCE]

// ---- Balls and ground ---------------------------------------------------------------------------------
struct Ball {
    const char* name      = "";
    double      mass      = 0.0;    // kg
    double      diameter  = 0.0;    // m
    bool        linear    = false;  // the force grows in proportion to the squash: n = 1, otherwise n = 3/2
    double      stiffness = 0.0;    // K on a rigid plate, N/m^n
    double      back      = 0.0;    // restitution on a rigid plate: speed after / speed before, at low speed
    double      fade      = 0.0;    // how much lower that is for every m/s

    double exponent() const { return linear ? 1.0 : 1.5; }
    double radius() const { return 0.5 * diameter; }
    double restitution(double speed) const { return std::max(0.0, back - fade * speed); }
};

struct Ground {
    double modulus;  // E / (1 - nu^2), Pa
    double yield;    // the contact pressure at which it dents, Pa
};
constexpr double    kNever = std::numeric_limits<double>::infinity();
inline const Ground kRigid{kNever, kNever};
inline const Ground kAsphalt{18.0e9 / (1.0 - 0.3 * 0.3), kAsphaltYield};  // 20 C, at 2 kHz [Gudmarsson]

// The time to the deepest point is this times (deepest squash / speed): the integral of du / sqrt(1 - u^(n+1)).
inline double pressTime(double n) { return n > 1.25 ? 1.47164 : 0.5 * kPi; }

// The stiffness that keeps a ball on a rigid plate for the measured contact time.
inline double stiffnessFrom(double contact, double speed, double back, double mass) {
    const double squash = speed * contact / (pressTime(1.5) * (1.0 + back));
    return 1.25 * mass * speed * speed / std::pow(squash, 2.5);
}

inline Ball solid(const char* name, double mass, double diameter, double stiffness, double back, double fade = 0.0) {
    return Ball{name, mass, diameter, false, stiffness, back, fade};
}
inline Ball inflated(const char* name, double mass, double diameter, double pressure) {
    return Ball{name, mass, diameter, true, kPi * diameter * (pressure + kWallIn),
                std::sqrt((pressure + kWallOut) / (pressure + kWallIn)), 0.0};
}
inline Ball basketball(double pressure) { return inflated("basketball", 0.600, 0.760 / kPi, pressure); }
inline Ball football() { return inflated("football, 0.80 bar", 0.434, 0.690 / kPi, 0.80 * kBar); }
inline Ball newTennisBall() {  // the stiffness is from its contact time at 7 m/s alone
    const double back = 0.852, fade = 0.0137;  // a line through its return speeds at 5.1 to 14.3 m/s [Cross 2]
    return solid("tennis ball", 0.0565, 0.0650, stiffnessFrom(4.48e-3, 7.0, back - 7.0 * fade, 0.0565), back, fade);
}

// Eight balls, the softest first.
inline std::vector<Ball> eightBalls() {
    const double steel = 210.0e9 / (1.0 - 0.3 * 0.3);
    return {
        // The rules: 3.2 N/mm between two plates, so twice that on one; at least 12 % back from 2.54 m [WSF].
        Ball{"squash ball, cold", 0.0240, 0.0400, true, 6400.0, 0.36, 0.0},
        newTennisBall(),
        solid("superball, worn", 0.0374, 0.0431, stiffnessFrom(3.00e-3, 3.12, 0.747, 0.0374), 0.747),
        basketball(8.0 * kPsi),
        football(),
        solid("baseball", 0.1436, 0.0705, stiffnessFrom(2.20e-3, 1.25, 0.488, 0.1436), 0.488),
        // The stiffness is from [Cross 1], the restitution from granite at about 4 m/s [Cross 3].
        solid("golf ball", 0.0456, 0.0415, stiffnessFrom(0.94e-3, 1.47, 1.24 / 1.47, 0.0456), 0.87),
        // Steel's own modulus. It loses next to nothing itself: the asphalt does.
        solid("steel ball", 0.0666, 0.0254, 4.0 / 3.0 * steel * std::sqrt(0.0127), 1.0)};
}

// ---- The elastic force during one touch of the ground ----------------------------------------------------
class Contact {
public:
    Contact(const Ball& ball, const Ground& ground)
        : n_(ball.exponent()), k_(ball.stiffness), radius_(ball.radius()) {
        if (ball.linear) return;  // presses far too gently to move the ground
        const double own = 0.75 * ball.stiffness / std::sqrt(radius_);
        modulus_         = 1.0 / (1.0 / own + 1.0 / ground.modulus);  // ball and ground squeeze each other
        k_               = 4.0 / 3.0 * modulus_ * std::sqrt(radius_);
        yield_           = ground.yield;
        const double r   = kPi * yield_ / modulus_;
        yieldAt_         = 0.25 * r * r * radius_;
    }

    double pressing(double x) const {  // the way in, x deep
        if (x <= 0.0) return 0.0;
        if (x <= yieldAt_) return k_ * std::pow(x, n_);
        return k_ * std::pow(yieldAt_, n_) + kPi * yield_ * radius_ * (x - yieldAt_);
    }

    void turn(double x, double back) {  // the deepest point: the way out follows from it
        deepest_ = x;
        peak_    = pressing(x);
        double elastic = x, in = peak_ * x / (n_ + 1.0);
        patch2_ = (n_ > 1.25 ? 1.0 : 2.0) * radius_ * x;
        if (x > yieldAt_) {
            const double atYield = pressing(yieldAt_), beyond = x - yieldAt_;
            patch2_ = (peak_ + 0.5 * atYield) / (kPi * yield_);
            elastic = 0.75 * peak_ / (modulus_ * std::sqrt(patch2_));  // Hertz, for the patch it has now
            in      = atYield * yieldAt_ / (n_ + 1.0) + 0.5 * (atYield + peak_) * beyond;
        }
        springs_   = back * back * elastic;
        dent_      = x - elastic;
        inGround   = in - peak_ * elastic / (n_ + 1.0);
        inBall     = peak_ * (elastic - springs_) / (n_ + 1.0);
    }

    double releasing(double x) const {  // the way out
        return x <= leavesAt() ? 0.0 : peak_ * std::pow((x - leavesAt()) / springs_, n_);
    }

    double leavesAt() const { return deepest_ - springs_; }
    double deepest() const { return deepest_; }
    double peak() const { return peak_; }
    double dent() const { return dent_; }
    double patch() const { return 2.0 * std::sqrt(patch2_); }  // its diameter, m
    double spring() const { return k_; }
    double pressure() const {  // the highest under the ball, Pa
        return deepest_ > yieldAt_ ? yield_ : (n_ > 1.25 ? 1.5 : 1.0) * peak_ / (kPi * patch2_);
    }

    double inBall = 0.0, inGround = 0.0;  // energy lost, J

private:
    double n_, k_, radius_, modulus_ = 0.0, yield_ = kNever, yieldAt_ = kNever;
    double deepest_ = 0.0, peak_ = 0.0, springs_ = 0.0, dent_ = 0.0, patch2_ = 0.0;
};

// ---- Fall and bounce ----------------------------------------------------------------------------------------
struct Motion {
    double z = 0.0;    // height of the lowest point of the round ball, m (negative: squashed that deep)
    double v = 0.0;    // m/s, up
    double air = 0.0;  // energy given to the air so far, J per kg
};

struct Touch {
    double speed = 0.0, force = 0.0, squash = 0.0, pressure = 0.0, dent = 0.0, patch = 0.0;
    double contact = 0.0, growth = 0.0;  // s; growth: the force from 10 to 90 % of its peak
    double inBall = 0.0, inGround = 0.0;  // J
    int    steps = 0;
    Motion after;
};

// A bounce, from the landing to the top of the rebound.
struct Bounce {
    double lands = 0.0, leaves = 0.0, tops = 0.0;  // s since the release
    double rebound = 0.0;                          // m
    double air = 0.0;                              // energy given to the air by then, J per kg
    Touch  touch;
};

struct Drop {
    Touch  first;
    double rebound = 0.0;  // m
    double inAir   = 0.0;  // J, up to the top of the first rebound
    double balance = 0.0;  // energy that is unaccounted for by then, as a share of the start
    int    bounces = 0;    // that rise above 1 mm
    double still   = 0.0;  // s, until they no longer do
};

// A drop as it goes on, to look at any moment of it.
struct Moment {
    double t = 0.0, z = 0.0, v = 0.0, force = 0.0;  // s, m, m/s and N: as in Motion, and the elastic force
};

struct Flight {
    Drop                drop;
    std::vector<Moment> path;     // in order of time, from the release until it lies still
    std::vector<Bounce> bounces;  // the last of them no longer sends it above 1 mm

    double end() const { return path.empty() ? 0.0 : path.back().t; }

    // At time t: between two moments kept, a cubic through their heights and speeds.
    Moment at(double t) const {
        if (path.empty()) return {};
        if (t <= path.front().t) return path.front();
        if (t >= path.back().t) return {t, 0.0, 0.0, 0.0};
        const auto after = std::upper_bound(path.begin(), path.end(), t, [](double x, const Moment& m) { return x < m.t; });
        const Moment &a = *(after - 1), &b = *after;
        const double h = b.t - a.t, u = (t - a.t) / h, w = 1.0 - u;
        Moment m;
        m.t     = t;
        m.z     = w * w * (1.0 + 2.0 * u) * a.z + u * u * (1.0 + 2.0 * w) * b.z + h * u * w * (w * a.v - u * b.v);
        m.v     = 6.0 * u * w * (b.z - a.z) / h + w * (1.0 - 3.0 * u) * a.v + u * (1.0 - 3.0 * w) * b.v;
        m.force = w * a.force + u * b.force;
        return m;
    }
};

class Faller {
public:
    // 'coarse' takes the simulator's steps during the contact too, without looking inside a step.
    explicit Faller(const Ball& ball, const Ground& ground = kAsphalt, double air = kSeaLevelAirDensity,
                    double gravity = kEarthGravity, double finer = 1.0, bool coarse = false)
        : ball_(ball), ground_(ground), gravity_(gravity), finer_(finer), coarse_(coarse),
          drag_(0.5 * air * kSphereDragCoef * kPi * ball.radius() * ball.radius() / ball.mass) {}

    // One touch of the ground, from the motion with which the ball reaches it. 'watch' is told every step: the time
    // since it landed, the motion, the elastic force, and whether that is the landing, the deepest point or the end.
    template <class Watch>
    Touch touch(const Motion& start, Watch watch) const {
        Contact      contact(ball_, ground_);
        const double n = ball_.exponent(), speed = -start.v;
        // Steps of 1/100 of the time it would take to go as deep as an elastic ball does.
        const double deep = std::pow(0.5 * (n + 1.0) * ball_.mass * speed * speed / contact.spring(), 1.0 / (n + 1.0));
        const double h    = coarse_ ? kDefaultStep : 0.01 * deep / speed / finer_;
        Touch  t;
        Motion s     = start;
        double clock = 0.0;
        std::vector<double> times = {0.0}, forces = {0.0};
        auto in  = [&](double z) { return contact.pressing(-z); };
        auto out = [&](double z) { return contact.releasing(-z); };
        watch(clock, s, 0.0, true);
        while (s.v < 0.0) {
            clock += advance(s, h, in, [](const Motion& m) { return m.v >= 0.0; });
            times.push_back(clock);
            forces.push_back(contact.pressing(-s.z));
            watch(clock, s, forces.back(), s.v >= 0.0);
        }
        contact.turn(std::max(-s.z, 0.0), ball_.restitution(speed));
        t.steps = static_cast<int>(times.size()) - 1;
        for (; -s.z > contact.leavesAt(); ++t.steps) {
            clock += advance(s, h, out, [&](const Motion& m) { return -m.z <= contact.leavesAt(); });
            watch(clock, s, contact.releasing(-s.z), -s.z <= contact.leavesAt());
        }
        auto reached = [&](double share) {
            size_t i = 1;
            while (i + 1 < forces.size() && forces[i] < share * contact.peak()) ++i;
            const double part = (share * contact.peak() - forces[i - 1]) / (forces[i] - forces[i - 1]);
            return times[i - 1] + part * (times[i] - times[i - 1]);
        };
        t.growth   = reached(0.9) - reached(0.1);
        t.speed    = speed;
        t.force    = contact.peak();
        t.squash   = contact.deepest();
        t.pressure = contact.pressure();
        t.dent     = contact.dent();
        t.patch    = contact.patch();
        t.contact  = clock;
        t.inBall   = contact.inBall;
        t.inGround = contact.inGround;
        t.after    = s;
        return t;
    }
    Touch touch(const Motion& start) const { return touch(start, unwatched); }
    Touch hit(double speed) const { return touch(Motion{0.0, -speed, 0.0}); }

    // What comes of a drop, following that many bounces at most.
    Drop drop(double height, int most = 1000) const {
        Drop d;
        int  followed = 0;
        follow(height, unwatched, [&](const Bounce& b) { return count(d, height, b) && ++followed < most; });
        return d;
    }

    // The same drop as it goes on, until the ball lies still (as in Drop: it no longer rises above 1 mm).
    Flight flight(double height, int most = 1000) const {
        Flight f;
        int    skipped = 0;
        auto   keep    = [&](double t, const Motion& s, double force, bool end) {
            if (!end && ++skipped < (force > 0.0 ? 4 : 16)) return;  // Flight::at fills in the steps between
            skipped = 0;
            if (f.path.empty() || t > f.path.back().t) f.path.push_back({t, s.z, s.v, force});
        };
        follow(height, keep, [&](const Bounce& b) {
            f.bounces.push_back(b);
            return count(f.drop, height, b) && static_cast<int>(f.bounces.size()) < most;
        });
        while (f.path.back().t > f.bounces.back().leaves) f.path.pop_back();
        return f;
    }

    double fallSpeed(double height) const {  // the closed form
        if (drag_ <= 0.0) return std::sqrt(2.0 * gravity_ * height);
        return std::sqrt(gravity_ / drag_ * -std::expm1(-2.0 * drag_ * height));
    }

private:
    static double none(double) { return 0.0; }
    static void   unwatched(double, const Motion&, double, bool) {}

    // Lets the ball fall from rest. 'watch' is told every step, as in touch but with the time since the release, and
    // 'bounced' every bounce: it says whether to go on.
    template <class Watch, class Bounced>
    void follow(double height, Watch watch, Bounced bounced) const {
        Motion s{height, 0.0, 0.0};
        double clock = 0.0;
        watch(clock, s, 0.0, true);
        for (;;) {
            while (s.z > 0.0) {
                clock += advance(s, kDefaultStep, none, [](const Motion& m) { return m.z <= 0.0; });
                watch(clock, s, 0.0, s.z <= 0.0);
            }
            Bounce b;
            b.lands = clock;
            b.touch = touch(s, [&](double t, const Motion& m, double force, bool end) { watch(b.lands + t, m, force, end); });
            clock += b.touch.contact;
            s        = b.touch.after;
            b.leaves = clock;
            while (s.v > 0.0) {
                clock += advance(s, kDefaultStep, none, [](const Motion& m) { return m.v <= 0.0; });
                watch(clock, s, 0.0, s.v <= 0.0);
            }
            b.tops    = clock;
            b.rebound = s.z;
            b.air     = s.air;
            if (!bounced(b)) return;
        }
    }

    // Adds a bounce to what comes of the drop. False once the ball no longer rises above 1 mm.
    bool count(Drop& d, double height, const Bounce& b) const {
        if (d.first.steps == 0) {
            d.first   = b.touch;
            d.rebound = std::max(b.rebound, 0.0);
            d.inAir   = ball_.mass * b.air;
            d.balance = (ball_.mass * gravity_ * (height - b.rebound) - d.inAir - b.touch.inBall - b.touch.inGround) /
                        (ball_.mass * gravity_ * height);
        }
        if (b.rebound < 0.001) {
            d.still = b.leaves;
            return false;
        }
        ++d.bounces;
        return true;
    }

    template <class Force>
    Motion moved(const Motion& s, double h, Force force) const {  // one RK4 step
        auto rate = [&](const Motion& m) {
            const double drag = drag_ * std::fabs(m.v) * m.v;
            return Motion{m.v, force(m.z) / ball_.mass - gravity_ - drag, drag * m.v};
        };
        auto plus = [](const Motion& a, const Motion& b, double k) {
            return Motion{a.z + k * b.z, a.v + k * b.v, a.air + k * b.air};
        };
        const Motion a = rate(s), b = rate(plus(s, a, 0.5 * h)), c = rate(plus(s, b, 0.5 * h)), d = rate(plus(s, c, h));
        return plus(plus(plus(plus(s, a, h / 6.0), b, h / 3.0), c, h / 3.0), d, h / 6.0);
    }

    // Moves one step on, or only as far as the moment inside it when 'over' becomes true. Returns the time taken.
    template <class Force, class Over>
    double advance(Motion& s, double h, Force force, Over over) const {
        const Motion whole = moved(s, h, force);
        double       time  = h;
        if (over(whole) && !coarse_) {
            double before = 0.0;
            for (int i = 0; i < 48; ++i) {
                const double middle = 0.5 * (before + time);
                (over(moved(s, middle, force)) ? time : before) = middle;
            }
            s = moved(s, time, force);
        } else {
            s = whole;
        }
        return time;
    }

    Ball   ball_;
    Ground ground_;
    double gravity_, finer_;
    bool   coarse_;
    double drag_;
};

}  // namespace bounce
