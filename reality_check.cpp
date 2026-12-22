// =============================================================================
//  reality_check.cpp  -  how close the simulator's default physics is to real
//                        pendulums, for pendulums of different sizes
// =============================================================================
//  Build:  build.bat, or  g++ -std=c++17 -O2 reality_check.cpp -o reality_check.exe
//  Run:    reality_check.exe      (5 to 25 s on a laptop on battery; exit code 0 = every part ran)
//
//  "Default" is what DoublePendulum.exe starts with: 1 kg steel balls on weightless
//  1 m rods, no air, no bearing friction, g = 9.81 m/s^2, RK4 with 0.5 ms steps.
//
//  Part 1 compares it with MEASURED pendulums, 0.17 m to 3.2 m long.
//  Parts 2 and 3 compare it with a REFERENCE MODEL of a real build: the engine's own
//  equations plus what the default leaves out. That is a calculation, not a measurement;
//  its air drag is the one that fits the measured pendulums of part 1.
//  Part 4 is the error of the integration itself.
//
//  Sources of the measurements
//    [Kater]   the seconds pendulum, London: 39.1386 in, g = 9.81158 m/s^2 (Wikipedia, "Kater's pendulum")
//    [Newton]  Principia, Book II, Section VI, General Scholium: globes on a 126 in thread
//    [Lee]     Lee & Ju 2020, arXiv:2002.03796: balls on two 0.5 m strings
//    [Kaheman] Kaheman et al. 2022, arXiv:2205.06231: a double pendulum recorded at 1 kHz (reference/)
// =============================================================================
#include "pendulum_physics.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <random>
#include <string>
#include <thread>
#include <vector>

using namespace dp;

namespace {

constexpr double kDeg  = kPi / 180.0;
constexpr double kInch = 0.0254;
constexpr double kAirViscosity = 1.48e-5;  // m^2/s, kinematic, 15 C

// ---- The reference model's numbers ----------------------------------------------------------
// Least squares on all 26 of Newton's counts gives this drag coefficient (0.640 +- 0.017), the thread's
// thickness and the hook's loss. Lee & Ju's balls fit with the same coefficient. It is higher than in a
// steady stream (0.47), probably because a ball swinging back meets its own wake, as cylinders swinging in
// water were seen to (arXiv:1901.01115).
constexpr double kPendulumDrag  = 0.64;
constexpr double kNewtonThread  = 0.80e-3;  // m
constexpr double kNewtonHook    = 3.25e-4;  // share of the amplitude lost per swing
constexpr double kLeeString     = 0.83e-3;  // m, each of two
constexpr double kLeeSupport    = 0.59e-3;  // 1/s, added to the damping rate
constexpr double kBearingMu     = 0.0015;   // deep-groove ball bearings: torque = mu * load * bore / 2
constexpr double kBoreShare     = 0.010;    // bore / arm length of the reference build (10 mm at 1 m)
constexpr double kRodShare      = 0.05;     // rod mass / ball mass of the reference build (4.9 mm thick at 1 m)

// Drag coefficient of a cylinder across a stream (White, Viscous Fluid Flow): thin, slow ones have more.
double cylinderDrag(double thickness, double speed) {
    return 1.0 + 10.0 * std::pow(std::max(speed * thickness / kAirViscosity, 1e-3), -2.0 / 3.0);
}

// Runs f(0) .. f(n-1) on all processors.
void inParallel(size_t n, const std::function<void(size_t)>& f) {
    std::atomic<size_t>      next{0};
    std::vector<std::thread> pool;
    const size_t workers = std::min<size_t>(n, std::max(1u, std::thread::hardware_concurrency()));
    for (size_t k = 0; k < workers; ++k)
        pool.emplace_back([&] {
            for (size_t i = next++; i < n; i = next++) f(i);
        });
    for (std::thread& t : pool) t.join();
}

double median(std::vector<double> v) {
    std::sort(v.begin(), v.end());
    const size_t n = v.size();
    return n == 0 ? 0.0 : 0.5 * (v[(n - 1) / 2] + v[n / 2]);
}

// ---- Losses the engine has no parameter for ------------------------------------------------------
// They go in through the engine's motor input, so the equations of motion stay the engine's own.
struct Losses {
    double dry[2]       = {0.0, 0.0};  // N m, constant friction torque in the pivot and in the joint
    double viscous[2]   = {0.0, 0.0};  // N m s, the same two bearings
    double quadratic[2] = {0.0, 0.0};  // N m s^2, on each arm
    bool   none() const {
        return dry[0] == 0.0 && dry[1] == 0.0 && viscous[0] == 0.0 && viscous[1] == 0.0 && quadratic[0] == 0.0 &&
               quadratic[1] == 0.0;
    }
};

State ratesWith(Model& model, const State& s, const Losses& q) {
    const double wj    = s.w2 - s.w1;
    const double joint = -q.dry[1] * std::tanh(wj / 0.05) - q.viscous[1] * wj;
    const double T1    = -q.dry[0] * std::tanh(s.w1 / 0.05) - q.viscous[0] * s.w1 -
                      q.quadratic[0] * std::fabs(s.w1) * s.w1 - joint;
    const double T2 = joint - q.quadratic[1] * std::fabs(s.w2) * s.w2;
    model.setDrive(Drive{T1 + T2, T2});  // the engine adds shoulder - elbow to arm 1 and elbow to arm 2
    return rates(model, s);
}

void stepWith(Model& model, State& s, double h, const Losses& q) {
    if (q.none()) {  // the simulator's own step
        step(model, s, h, Integrator::RK4);
        return;
    }
    const State a = ratesWith(model, s, q);
    const State b = ratesWith(model, s + a * (0.5 * h), q);
    const State c = ratesWith(model, s + b * (0.5 * h), q);
    const State d = ratesWith(model, s + c * h, q);
    s = s + (a + b * 2.0 + c * 2.0 + d) * (h / 6.0);
}

// ---- Set-ups -----------------------------------------------------------------------------------
// The default pendulum with other arm lengths and ball masses, sized as the simulator does it.
Params defaultPendulum(double length = 1.0, double ball = 1.0) {
    Params p;
    for (Arm& a : p.arm) a = Arm{length, ball, 0.0, 0.0, 0.0};
    applyRealMaterials(p);
    return p;
}

struct Build {
    Params params;
    Losses losses;
};

enum Effect : unsigned {
    kRodMass  = 1u,
    kBallAir  = 2u,
    kRodAir   = 4u,
    kBearings = 8u,
    kBuoyancy = 16u,
    kEveryEffect = 31u
};

// The same pendulum as somebody could build it, with the chosen real-world effects switched on.
Build realBuild(double length, double ball, double rodMass, double bore, unsigned effects) {
    Build b;
    b.params         = defaultPendulum(length, ball);
    Params&      p   = b.params;
    const double rod = (effects & kRodMass) ? rodMass : 0.0;
    for (Arm& a : p.arm) {
        a.rodMass     = rod;
        a.rodDiameter = (effects & (kRodAir | kRodMass)) ? aluminiumRodDiameter(rodMass, length) : 0.0;
    }
    if (effects & (kBallAir | kRodAir)) p.airDensity = kSeaLevelAirDensity;
    p.sphereDragCoef = (effects & kBallAir) ? kPendulumDrag : 0.0;
    p.rodDragCoef    = (effects & kRodAir) ? cylinderDrag(p.arm[0].rodDiameter, std::sqrt(p.gravity * length)) : 0.0;
    if (effects & kBearings) {
        const double joint = (ball + rod) * p.gravity;
        b.losses.dry[0]    = 0.5 * kBearingMu * bore * 2.0 * joint;
        b.losses.dry[1]    = 0.5 * kBearingMu * bore * joint;
    }
    // Buoyancy takes rho_air/rho_steel off the weight, and the air carried along adds half of that to
    // the inertia: together, to first order, gravity less 1.5 times the ratio.
    if (effects & kBuoyancy) p.gravity *= 1.0 - 1.5 * kSeaLevelAirDensity / kSteelDensity;
    return b;
}

double slowPeriod(const Params& p) { return normalModes(Model(p)).period(0); }

// Release number k: 90/90 degrees, then others within 1 degree of it. The motion is chaotic, so one release
// can be far from typical: results are taken over many.
State release(int k) {
    std::mt19937 rng(static_cast<unsigned>(2205 + k));
    auto         spread = [&] { return k ? (static_cast<double>(rng()) / 4294967295.0 * 2.0 - 1.0) * kDeg : 0.0; };
    const double a = spread(), b = spread();
    return State{kPi / 2 + a, kPi / 2 + b, 0.0, 0.0, 0.0};
}

// What becomes of a pendulum's energy, over 12 releases.
struct Fate {
    double left     = 0.0;  // mean share of the energy left after 60 s
    double lastFlip = 0.0;  // s, median: arm 2 no longer has the energy to go over the top (arm 1 hanging)
};
constexpr double kFlipLimit = 600.0;  // s
std::vector<Fate> fates(const std::vector<Build>& builds, bool flips) {
    constexpr size_t    kReleases = 12;
    std::vector<double> left(builds.size() * kReleases), flip(builds.size() * kReleases, kFlipLimit);
    inParallel(left.size(), [&](size_t j) {
        const Build& b = builds[j / kReleases];
        Model        model(b.params);
        State        s = release(static_cast<int>(j % kReleases));
        const double h  = 0.002 * std::sqrt(b.params.arm[0].length);  // equally fine at every size
        const double e0 = energy(model, s).total(), top = energy(model, State{0.0, kPi, 0.0, 0.0, 0.0}).total();
        bool measured = false, flipping = flips;
        for (double t = 0.0; (!measured || flipping) && t < kFlipLimit; t += h) {
            const double e = energy(model, s).total();
            if (!measured && t >= 60.0) {
                left[j]  = e / e0;
                measured = true;
            }
            if (flipping && e < top) {
                flip[j]  = t;
                flipping = false;
            }
            stepWith(model, s, h, b.losses);
        }
    });
    std::vector<Fate> out(builds.size());
    for (size_t i = 0; i < builds.size(); ++i) {
        const auto from = static_cast<std::ptrdiff_t>(i * kReleases), to = from + static_cast<std::ptrdiff_t>(kReleases);
        for (size_t k = 0; k < kReleases; ++k) out[i].left += left[i * kReleases + k] / static_cast<double>(kReleases);
        out[i].lastFlip = median(std::vector<double>(flip.begin() + from, flip.begin() + to));
    }
    return out;
}

// Two pendulums released alike, and how long they stay within 10 degrees of each other: the median of 21
// releases. `nudge` turns the second one's arm 1; `finer` divides its time step.
struct Pair {
    Build  a, b;
    double nudge = 0.0;
    int    finer = 1;
};
constexpr double kTogetherLimit = 60.0;  // s
std::vector<double> timesTogether(const std::vector<Pair>& pairs) {
    constexpr size_t    kReleases = 21;
    std::vector<double> times(pairs.size() * kReleases);
    inParallel(times.size(), [&](size_t j) {
        const Pair& q = pairs[j / kReleases];
        Model       A(q.a.params), B(q.b.params);
        State       x = release(static_cast<int>(j % kReleases)), y = x;
        y.th1 += q.nudge;
        const double h = 0.0005;  // the simulator's default step
        long         n = 0;
        for (; static_cast<double>(n) * h < kTogetherLimit && std::fabs(x.th1 - y.th1) < 10.0 * kDeg &&
               std::fabs(x.th2 - y.th2) < 10.0 * kDeg; ++n) {
            stepWith(A, x, h, q.a.losses);
            for (int i = 0; i < q.finer; ++i) stepWith(B, y, h / q.finer, q.b.losses);
        }
        times[j] = static_cast<double>(n) * h;
    });
    std::vector<double> out;
    for (size_t i = 0; i < pairs.size(); ++i) {
        const auto from = static_cast<std::ptrdiff_t>(i * kReleases), to = from + static_cast<std::ptrdiff_t>(kReleases);
        out.push_back(median(std::vector<double>(times.begin() + from, times.begin() + to)));
    }
    return out;
}

std::string seconds(double t, double limit) {
    char buf[32];
    if (t < 0.0 || t >= limit - 1e-9) std::snprintf(buf, sizeof buf, "> %.0f s", limit);
    else std::snprintf(buf, sizeof buf, t < 100.0 ? "%.1f s" : "%.0f s", t);
    return buf;
}

// The figures the summary at the end quotes.
struct Findings {
    double periodOff = 0.0;                    // %, the largest against a measured pendulum
    double realLeft = 0.0;                     // %, the real double pendulum's energy after 30 s
    double followed = 0.0, followedSwings = 0.0, fitted = 0.0;  // s, swings, s within 10 degrees of the real one
    double leftOut = 0.0;                      // %, energy a real build of the default has after 60 s
    double slidersLeft = 0.0, slidersTogether = 0.0;  // %, s: the simulator with that build's rods and air
    double leftMin = 0.0, leftMax = 0.0;       // %, the same over the sizes
    double swingsMin = 0.0, swingsMax = 0.0;   // swings within 10 degrees over the sizes
    double numerical = 0.0;                    // s, the soonest that the integration's own error shows
};

// ---- 1a. Swing time ---------------------------------------------------------------------------------
// Period of a small swing of the engine's own motion, from upward zero crossings of arm 1.
double simulatedPeriod(const Params& p, const State& s0, int periods) {
    Simulation sim(p);  // the default integrator and step
    sim.reset(s0);
    double first = -1.0, last = 0.0, prev = s0.th1;
    for (int n = -1; n < periods && sim.time() < 1000.0;) {
        const double t0 = sim.time();
        sim.step();
        const double cur = sim.state().th1;
        if (prev < 0.0 && cur >= 0.0) {
            last = t0 + sim.timeStep() * (-prev) / (cur - prev);
            if (++n == 0) first = last;
        }
        prev = cur;
    }
    return (last - first) / periods;
}

// An engine arm with a given length, mass, first moment S and moment of inertia J about its pivot.
Arm measuredArm(double L, double m, double S, double J) {
    Arm a;
    a.length  = L;
    a.rodMass = 2.0 * (m - S / L);
    a.bobMass = m - a.rodMass;
    const double extra = J - (a.rodMass * L * L / 3.0 + a.bobMass * L * L);
    a.rodDiameter = extra > 0.0 ? 2.0 * std::sqrt(4.0 * extra / a.rodMass) : 0.0;  // carries the rest of J
    return a;
}

// Kaheman et al.'s pendulum from its drawings: nothing here is fitted to its motion.
Params rigFromDrawings() {
    Params p;
    p.arm[0] = measuredArm(0.17272, 0.1199, 0.1199 * 0.08755, 0.001627);
    p.arm[1] = measuredArm(0.2286, 0.1183, 0.1183 * 0.1256, 0.002908);
    return p;
}

void swingTimes(Findings& found) {
    std::printf("\n  Swing time (one period of a small swing)       real        default   difference\n");
    auto row = [&](const char* name, double real, double sim) {
        const double off = 100.0 * (sim / real - 1.0);
        std::printf("    %-42s %.4f s   %.4f s   %+.2f %%\n", name, real, sim, off);
        found.periodOff = std::max(found.periodOff, std::fabs(off));
    };
    Params kater;
    kater.arm[0] = Arm{39.1386 * kInch, 1.0, 0.0, 0.0, 0.0};
    kater.arm[1] = Arm{0.5, 1e-12, 0.0, 0.0, 0.0};
    row("0.99 m, the seconds pendulum [Kater]", 2.0, simulatedPeriod(kater, State{1e-3, 1e-3, 0.0, 0.0, 0.0}, 5));
    // Measured over the 76 periods of the four full recordings in which arm 1 swung 3 to 6 degrees.
    const Params rig = rigFromDrawings();
    const double a = 4.5 * kDeg;
    const State  s{a, a * normalModes(Model(rig)).shape[0], 0.0, 0.0, 0.0};
    row("0.17 + 0.23 m double pendulum [Kaheman]", 1.0 / 0.9086, simulatedPeriod(rig, s, 10));
}

// ---- 1b. How fast a swing dies down ----------------------------------------------------------------
struct Bob {
    double length, mass, radius;
};

// The simulator with its air slider at sea level: swings until the amplitude is `share` of A0, and the
// damping rate of the speed at the bottom over `count` swings.
struct Decay {
    double swings = 0.0, rate = 0.0;
};
Decay simulatedDecay(const Bob& bob, double A0, double share, int count) {
    Params p;
    p.arm[0]     = Arm{bob.length, bob.mass, bob.radius, 0.0, 0.0};
    p.arm[1]     = Arm{0.5, 1e-12, 0.0, 0.0, 0.0};
    p.airDensity = kSeaLevelAirDensity;
    Simulation sim(p);
    sim.setTimeStep(0.002);  // these are slow, regular swings: 2 ms gives the same counts as 0.5 ms
    sim.reset(State{A0, A0, 0.0, 0.0, 0.0});
    Decay  d;
    double prevAmp = A0, st = 0, sv = 0, stt = 0, stv = 0;
    int    passes = 0;
    for (int n = 0; n < 20000;) {
        const State before = sim.state();
        sim.step();
        const State& s = sim.state();
        if (before.th1 * s.th1 < 0.0 && passes < count) {
            const double t = sim.time(), v = std::log(std::fabs(s.w1));
            st += t; sv += v; stt += t * t; stv += t * v;
            if (++passes == count) d.rate = -(count * stv - st * sv) / (count * stt - st * st);
        }
        if (before.w1 * s.w1 < 0.0) {  // a turning point
            ++n;
            const double amp = std::fabs(s.th1);
            if (d.swings == 0.0 && amp <= share * A0)
                d.swings = n - 1 + std::log(prevAmp / (share * A0)) / std::log(prevAmp / amp);
            prevAmp = amp;
        }
        if (d.swings > 0.0 && passes >= count) break;
    }
    return d;
}

// Energy that air takes from one swing (half a period) of amplitude A: the ball's drag with the reference
// coefficient, and that of its threads, whose drag coefficient depends on the speed (White's formula).
double swingLoss(const Bob& b, double A, double thread, int threads) {
    const int n = 64;
    double    loss = 0.0;
    for (int i = 0; i < n; ++i) {  // theta = A sin u, evenly spaced in u
        const double u  = kPi * ((i + 0.5) / n - 0.5);
        const double v  = std::sqrt(std::max(0.0, 2.0 * kEarthGravity * b.length * (std::cos(A * std::sin(u)) - std::cos(A))));
        const double dx = b.length * A * std::cos(u) * kPi / n;
        double force = 0.5 * kSeaLevelAirDensity * kPendulumDrag * kPi * b.radius * b.radius * v * v;
        for (int j = 0; j < n; ++j) {
            const double x = (j + 0.5) / n, w = x * v;  // at share x of the way down
            force += threads * 0.5 * kSeaLevelAirDensity * cylinderDrag(thread, w) * thread * w * w * x * b.length / n;
        }
        loss += force * dx;
    }
    return loss;
}

double referenceSwings(const Bob& b, double A0, double A1) {
    const int n = 32;
    double    swings = 0.0;
    for (int i = 0; i < n; ++i) {
        const double A = A1 + (A0 - A1) * (i + 0.5) / n;
        swings += (A0 - A1) / n /
                  (swingLoss(b, A, kNewtonThread, 1) / (b.mass * kEarthGravity * b.length * std::sin(A)) + kNewtonHook * A);
    }
    return swings;
}

double referenceRate(const Bob& b, double A0, int count) {
    const double T = kTwoPi * std::sqrt(b.length / kEarthGravity), scale = b.mass * kEarthGravity * b.length;
    double E = scale * (1.0 - std::cos(A0)), st = 0, sv = 0, stt = 0, stv = 0;
    for (int i = 0; i < count; ++i) {
        const double loss = swingLoss(b, std::acos(1.0 - E / scale), kLeeString, 2);
        const double t = (i + 0.5) * T / 2.0, v = 0.5 * std::log(E - 0.5 * loss);
        st += t; sv += v; stt += t * t; stv += t * v;
        E -= loss;
    }
    return -(count * stv - st * sv) / (count * stt - st * st) + kLeeSupport;
}

void dyingDown() {
    const double ounce = 0.028349523;
    const Bob wood{126.0 * kInch, (57.0 + 7.0 / 22.0) * ounce, 0.5 * 6.875 * kInch};
    const Bob lead{126.0 * kInch, 26.25 * ounce, 0.5 * 2.0 * kInch};
    struct Count {
        const Bob* bob;
        double     arc;             // inches along Newton's ruler, 121 in below the hook
        double     eighth, quarter; // swings to lose 1/8 and 1/4 of it
    };
    const std::vector<Count> counts = {
        {&wood, 2, 164, 374}, {&wood, 4, 121, 271},  {&wood, 8, 69, 162.5},     {&wood, 16, 35.5, 83.333},
        {&wood, 32, 18.5, 41.667}, {&wood, 64, 9.667, 22.667},
        {&lead, 1, 226, 510}, {&lead, 2, 228, 518}, {&lead, 4, 193, 420},       {&lead, 8, 140, 318},
        {&lead, 16, 90.5, 204}, {&lead, 32, 53, 121}, {&lead, 64, 30, 70}};
    const std::vector<size_t> shown = {1, 3, 5, 8, 10, 12};
    std::vector<double> simulated(shown.size());
    inParallel(shown.size(), [&](size_t i) {
        const Count& c = counts[shown[i]];
        simulated[i]   = simulatedDecay(*c.bob, c.arc / 121.0, 7.0 / 8.0, 1).swings;
    });
    std::printf("\n  Swings until a 3.2 m pendulum has lost 1/8 of its width [Newton]\n");
    std::printf("    ball                    released at     real   default   air slider on   reference model\n");
    for (size_t i = 0; i < shown.size(); ++i) {
        const Count& c = counts[shown[i]];
        const double A = c.arc / 121.0;
        std::printf("    %-23s %5.1f degrees   %5.0f     never   %13.0f   %15.0f\n",
                    c.bob == &wood ? "wood, 17.5 cm, 1.62 kg" : "lead, 5.1 cm, 0.74 kg", A / kDeg, c.eighth,
                    simulated[i], referenceSwings(*c.bob, A, 0.875 * A));
    }
    double sum = 0.0, worst = 0.0;
    for (const Count& c : counts) {
        const double A = c.arc / 121.0;
        for (double e : {std::log(referenceSwings(*c.bob, A, 0.875 * A) / c.eighth),
                         std::log(referenceSwings(*c.bob, A, 0.75 * A) / c.quarter)}) {
            sum += e * e;
            worst = std::max(worst, std::fabs(e));
        }
    }
    std::printf("    (reference model on all %zu of Newton's counts: typical error %.0f %%, worst %.0f %%)\n",
                2 * counts.size(), 100.0 * std::sqrt(sum / (2.0 * static_cast<double>(counts.size()))),
                100.0 * std::expm1(worst));

    const double radius[] = {5.75e-3, 9.35e-3, 12.05e-3, 15.0e-3, 18.0e-3};
    const double mass[]   = {6.36e-3, 8.33e-3, 12.35e-3, 16.28e-3, 23.48e-3};
    const double rate[]   = {0.0096, 0.0086, 0.0070, 0.0067, 0.0056};
    std::printf("\n  Speed lost per minute by a 0.5 m pendulum released at 11.5 degrees [Lee]\n");
    std::printf("    ball                                     real   default   air slider on   reference model\n");
    for (int i : {0, 2, 4}) {
        const Bob    b{0.5, mass[i], radius[i]};
        const double A = std::asin(0.1 / 0.5);
        auto percent = [](double perSecond) { return 100.0 * -std::expm1(-60.0 * perSecond); };
        std::printf("    %4.1f mm, %4.1f g                         %4.0f %%       0 %%   %11.0f %%   %13.0f %%\n",
                    2000.0 * radius[i], 1000.0 * mass[i], percent(rate[i]),
                    percent(simulatedDecay(b, A, 0.99, 100).rate), percent(referenceRate(b, A, 100)));
    }
}

// ---- 1c. A real double pendulum, moment by moment -----------------------------------------------------
struct Recording {
    std::vector<State> rows;  // every 20 ms
};
constexpr double kRowTime = 0.02;

bool loadRecordings(const std::string& programPath, std::vector<Recording>& runs) {
    const std::string name  = "reference/double_pendulum_17cm.csv";
    const size_t      slash = programPath.find_last_of("/\\");
    std::ifstream     in(name);
    if (!in && slash != std::string::npos) in.open(programPath.substr(0, slash + 1) + name);
    runs.assign(4, Recording{});
    std::string line;
    while (std::getline(in, line)) {
        double      v[6] = {};
        const char* at   = line.c_str();
        int         n    = 0;
        for (; n < 6; ++n) {
            char* end = nullptr;
            v[n]      = std::strtod(at, &end);
            if (end == at) break;
            at = *end == ',' ? end + 1 : end;
        }
        const int run = static_cast<int>(v[0]);
        if (n == 6 && run >= 1 && run <= 4) runs[static_cast<size_t>(run - 1)].rows.push_back(State{v[2], v[3], v[4], v[5], 0.0});
    }
    return std::all_of(runs.begin(), runs.end(), [](const Recording& r) { return r.rows.size() > 1000; });
}

// The rig with constants that its motion gives (least squares on 2 s stretches of two of the recordings):
// the arms' moments, and each bearing's and arm's losses. They are only ever tried on the other two. The
// loss terms describe the losses together: they trade off against each other (the joint's viscous one comes
// out negative), so none of them means much alone.
Build rigFitted(double M11, double M12, double J2, double G1, const Losses& losses) {
    const double g = 9.8083, m2 = 0.1183, S2 = m2 * 0.1256, L1 = M12 / S2;
    Build b;
    b.params.gravity = g;
    b.params.arm[0]  = measuredArm(L1, 0.1199, G1 / g - m2 * L1, M11 - m2 * L1 * L1);
    b.params.arm[1]  = measuredArm(0.2286, m2, S2, J2);
    b.losses         = losses;
    return b;
}

// Starts the model from the recorded state at every whole second and follows the recording: median time
// until an arm is 10 (and 30) degrees off. Recordings 1 and 2 may use another model than 3 and 4.
struct Follow {
    double ten = 0.0, thirty = 0.0;
    size_t starts = 0;
};
Follow follow(const std::vector<Recording>& runs, const Build& for12, const Build& for34) {
    struct Start {
        size_t run, row;
    };
    std::vector<Start> starts;
    for (size_t r = 0; r < runs.size(); ++r)
        for (size_t k = 0; k + 500 < runs[r].rows.size(); k += 50) starts.push_back({r, k});
    std::vector<double> ten(starts.size()), thirty(starts.size());
    inParallel(starts.size(), [&](size_t i) {
        const std::vector<State>& real = runs[starts[i].run].rows;
        const Build&              b    = starts[i].run < 2 ? for12 : for34;
        Model  model(b.params);
        State  s   = real[starts[i].row];
        size_t k   = starts[i].row + 1;
        double t10 = -1.0;
        for (; k < real.size(); ++k) {
            for (int j = 0; j < 40; ++j) stepWith(model, s, 0.0005, b.losses);
            const double off = std::max(std::fabs(s.th1 - real[k].th1), std::fabs(s.th2 - real[k].th2));
            const double t   = static_cast<double>(k - starts[i].row) * kRowTime;
            if (t10 < 0.0 && off > 10.0 * kDeg) t10 = t;
            if (off > 30.0 * kDeg) break;
        }
        thirty[i] = static_cast<double>(std::min(k, real.size() - 1) - starts[i].row) * kRowTime;
        ten[i]    = t10 < 0.0 ? thirty[i] : t10;
    });
    return {median(ten), median(thirty), starts.size()};
}

bool realDoublePendulum(const std::string& programPath, Findings& found) {
    std::vector<Recording> runs;
    if (!loadRecordings(programPath, runs)) {
        std::printf("\n  reference/double_pendulum_17cm.csv was not found, so the real double pendulum is left out.\n");
        return false;
    }
    std::printf("\n  A real double pendulum, 0.17 + 0.23 m, swinging freely: four recordings of 30 s [Kaheman]\n");
    const Build drawn{rigFromDrawings(), Losses{}};
    const Model model(drawn.params);
    std::printf("    energy left after                        10 s     20 s     30 s\n");
    double mean[3] = {0.0, 0.0, 0.0};
    for (const Recording& r : runs)
        for (int i = 0; i < 3; ++i)
            mean[i] += 25.0 * energy(model, r.rows[static_cast<size_t>(500 * (i + 1))]).total() / energy(model, r.rows[0]).total();
    std::printf("      real (mean of four)                  %4.0f %%   %4.0f %%   %4.0f %%\n", mean[0], mean[1], mean[2]);
    std::printf("      default                               100 %%    100 %%    100 %%\n");

    Build slider = drawn;
    slider.params.jointFriction = 0.00008;  // the best of 11 settings tried, from 0.01 to 0.4 mN m s
    Build pivot = drawn;
    pivot.losses.viscous[0] = 0.00045;  // the best of 11 settings tried, from 0.1 to 1 mN m s
    const Build from12 = rigFitted(0.0052335092, 0.0025719168, 0.0029126251, 0.30833063,
                                   Losses{{1.7800e-4, 3.1702e-4}, {3.1157e-4, -8.8422e-5}, {-1.0969e-5, 1.8093e-5}});
    const Build from34 = rigFitted(0.0052454766, 0.0025734301, 0.0029099216, 0.30875308,
                                   Losses{{1.9525e-4, 3.2715e-4}, {3.3834e-4, -8.9391e-5}, {-8.0390e-6, 1.4154e-5}});
    Build sizes12 = from12, sizes34 = from34;  // the fitted sizes alone
    sizes12.losses = sizes34.losses = Losses{};
    const Follow plain = follow(runs, drawn, drawn), fitted = follow(runs, from34, from12);
    std::printf("    started from the measured angles and speeds (%zu starts), it is off by   10 degrees      30 degrees\n", plain.starts);
    auto row = [](const char* name, const Follow& f) {
        std::printf("      %-61s after %4.1f s   after %4.1f s\n", name, f.ten, f.thirty);
    };
    row("default physics, with the rig's own sizes and masses", plain);
    row("the same with the friction slider at its best, 0.08 mN m s", follow(runs, slider, slider));
    row("the same with friction in the pivot only, at its best, 0.45", follow(runs, pivot, pivot));
    row("sizes fitted to the other two recordings, no losses", follow(runs, sizes34, sizes12));
    row("sizes and losses fitted to the other two recordings", fitted);
    found.realLeft       = mean[2];
    found.followed       = plain.ten;
    found.followedSwings = plain.ten / slowPeriod(drawn.params);
    found.fitted         = fitted.ten;
    return true;
}

// ---- 2. What the default leaves out -------------------------------------------------------------------
void whatIsLeftOut(Findings& found) {
    std::printf("\n2. What the default leaves out, one effect at a time (1 m arms, 1 kg balls; reference model)\n");
    std::printf("                                                       period of a    energy left   within 10 degrees\n");
    std::printf("   added to the default                                small swing    after 60 s    of the default for\n");
    struct Row {
        const char* name;
        unsigned    effects;
        double      gravity, nudge;
        int         finer;
    };
    const std::vector<Row> rows = {
        {"rods that weigh 5 % of a ball (4.9 mm aluminium)", kRodMass, kEarthGravity, 0.0, 1},
        {"air on the balls", kBallAir, kEarthGravity, 0.0, 1},
        {"air on rods of that thickness", kRodAir, kEarthGravity, 0.0, 1},
        {"friction of good ball bearings, 10 mm bore", kBearings, kEarthGravity, 0.0, 1},
        {"buoyancy, and the air carried along", kBuoyancy, kEarthGravity, 0.0, 1},
        {"all five together: a real build", kEveryEffect, kEarthGravity, 0.0, 1},
        {"for scale: gravity at the equator, 9.780 m/s^2", 0u, 9.780, 0.0, 1},
        {"for scale: arm 1 released 0.1 degrees off", 0u, kEarthGravity, 0.1 * kDeg, 1},
        {"for scale: time steps half as long", 0u, kEarthGravity, 0.0, 2}};
    const Build        plain{defaultPendulum(), Losses{}};
    std::vector<Build> builds;
    std::vector<Pair>  pairs;
    for (const Row& r : rows) {
        Build b = realBuild(1.0, 1.0, kRodShare, kBoreShare, r.effects);
        b.params.gravity *= r.gravity / kEarthGravity;
        builds.push_back(b);
        pairs.push_back(Pair{plain, b, r.nudge, r.finer});
    }
    const std::vector<Fate>   fate     = fates(builds, false);
    const std::vector<double> together = timesTogether(pairs);
    for (size_t i = 0; i < rows.size(); ++i) {
        std::printf("   %-52s %+6.3f %%       %5.1f %%       %s\n", rows[i].name,
                    100.0 * (slowPeriod(builds[i].params) / slowPeriod(plain.params) - 1.0), 100.0 * fate[i].left,
                    seconds(together[i], kTogetherLimit).c_str());
        if (rows[i].effects == kEveryEffect) found.leftOut = 100.0 * fate[i].left;
    }
    // The simulator as it is, with its rod and air sliders set to that build.
    Build sliders = plain;
    for (Arm& a : sliders.params.arm) a.rodMass = kRodShare;
    applyRealMaterials(sliders.params);
    sliders.params.airDensity = kSeaLevelAirDensity;
    found.slidersLeft     = 100.0 * fates({sliders}, false)[0].left;
    found.slidersTogether = timesTogether({Pair{sliders, realBuild(1.0, 1.0, kRodShare, kBoreShare, kEveryEffect)}})[0];
    std::printf("   With the simulator's own sliders at this build's values (rods 50 g, air 1.225 kg/m^3), %.1f %% is left after\n",
                found.slidersLeft);
    std::printf("   60 s, and it stays within 10 degrees of the real build for %.1f s.\n", found.slidersTogether);
}

// ---- 3. Different sizes ---------------------------------------------------------------------------------
const std::vector<double> kLengths = {0.1, 0.2, 0.5, 1.0, 2.0};  // m, the range of the simulator's sliders

void differentSizes(Findings& found) {
    std::printf("\n3. Different sizes: the default against a real build (reference model, all five effects)\n");
    found.leftMin = found.swingsMin = 1e9;
    for (int scaled = 0; scaled < 2; ++scaled) {
        std::printf("\n   %s\n", scaled ? "Scaled copies: every length in proportion, so half the size weighs an eighth"
                                        : "Only the arms' length changed: 1 kg balls, 4.9 mm rods, 10 mm bearings");
        std::printf("   arms    ball      small swing: default,    energy left after 60 s   arm 2 can go over    within 10 degrees\n");
        std::printf("                     off from a real build    default   real build     the top until        of each other for\n");
        std::vector<Build> builds;
        std::vector<Pair>  pairs;
        for (double L : kLengths) {
            const double ball = scaled ? L * L * L : 1.0;
            const double rod  = kRodShare * (scaled ? ball : L);  // the same 4.9 mm rod, or one in proportion
            const double bore = kBoreShare * (scaled ? L : 1.0);
            builds.push_back(realBuild(L, ball, rod, bore, kEveryEffect));
            pairs.push_back(Pair{Build{defaultPendulum(L, ball), Losses{}}, builds.back()});
        }
        const std::vector<Fate>   fate     = fates(builds, true);
        const std::vector<double> together = timesTogether(pairs);
        for (size_t i = 0; i < kLengths.size(); ++i) {
            const double ball = builds[i].params.arm[0].bobMass, period = slowPeriod(pairs[i].a.params);
            const double left = 100.0 * fate[i].left, swings = together[i] / period;
            char mass[24];
            if (ball < 0.9995) std::snprintf(mass, sizeof mass, "%.0f g", 1000.0 * ball);
            else std::snprintf(mass, sizeof mass, "%.0f kg", ball);
            std::printf("   %.1f m   %-7s   %.3f s   %+.2f %%         100 %%       %3.0f %%          %-16s     %s = %.1f swings\n",
                        kLengths[i], mass, period, 100.0 * (period / slowPeriod(builds[i].params) - 1.0), left,
                        seconds(fate[i].lastFlip, kFlipLimit).c_str(), seconds(together[i], kTogetherLimit).c_str(), swings);
            found.leftMin   = std::min(found.leftMin, left);
            found.leftMax   = std::max(found.leftMax, left);
            found.swingsMin = std::min(found.swingsMin, swings);
            found.swingsMax = std::max(found.swingsMax, swings);
        }
    }
}

// ---- 4. The integration's own error ------------------------------------------------------------------------
void numericalError(Findings& found) {
    std::printf("\n4. The integration's own error at the default settings (RK4, 0.5 ms; 1 kg balls)\n");
    std::printf("   arms    energy error over 60 s    within 10 degrees of a run with steps half as long for\n");
    std::vector<double> error(kLengths.size());
    std::vector<Pair>   pairs;
    for (double L : kLengths) {
        const Build b{defaultPendulum(L, 1.0), Losses{}};
        pairs.push_back(Pair{b, b, 0.0, 2});  // RK4: 16 times less error
    }
    inParallel(kLengths.size(), [&](size_t i) {
        Simulation sim(pairs[i].a.params);
        sim.reset(release(0));
        while (sim.time() < 60.0 && sim.step()) error[i] = std::max(error[i], std::fabs(sim.energyBalanceError()));
    });
    const std::vector<double> together = timesTogether(pairs);
    for (size_t i = 0; i < kLengths.size(); ++i)
        std::printf("   %.1f m   %.0e                     %s\n", kLengths[i], error[i],
                    seconds(together[i], kTogetherLimit).c_str());
    found.numerical = *std::min_element(together.begin(), together.end());
}

void summary(const Findings& f, bool complete) {
    std::printf("\nIn short\n");
    std::printf("   Swing time  right to %.1f %% at both sizes measured, 0.17 + 0.23 m and 0.99 m.\n", f.periodOff);
    if (complete) {
        std::printf("   Losses      none by default: it swings for ever. The real double pendulum had %.0f %% of its energy left\n", f.realLeft);
        std::printf("               after 30 s; a real build of the default would have about %.0f %% after a minute.\n", f.leftOut);
        std::printf("   Path        within 10 degrees of the real double pendulum for %.1f s (%.1f swings). With its losses and\n",
                    f.followed, f.followedSwings);
        std::printf("               sizes fitted, the same equations follow it for about %.0f s: they are right, the losses are missing.\n",
                    f.fitted);
    } else {
        std::printf("   Losses      none by default: it swings for ever. A real build would have about %.0f %% of its energy left\n", f.leftOut);
        std::printf("               after a minute.\n");
    }
    std::printf("   Size        from 0.1 to 2 m, a real build has %.0f to %.0f %% of its energy left after a minute, and the default\n",
                f.leftMin, f.leftMax);
    std::printf("               stays within 10 degrees of it for %.1f to %.1f swings.\n", f.swingsMin, f.swingsMax);
    std::printf("   Closer      with rods of 50 g and air at 1.225 kg/m^3 (its own sliders), it has %.0f %% left after a minute\n",
                f.slidersLeft);
    std::printf("               and stays within 10 degrees of the real build for %.1f s.\n", f.slidersTogether);
    std::printf("   Numerics    not the limit: their error takes %.0f s or more to show.\n", f.numerical);
}

}  // namespace

int main(int argc, char** argv) {
    std::printf("How close is the simulator's default physics to real pendulums?\n");
    std::printf("================================================================\n");
    std::printf("Default: 1 kg steel balls on weightless 1 m rods, no air, no friction, g = 9.81 m/s^2, RK4 at 0.5 ms.\n");
    std::printf("\n1. Against measured pendulums\n");
    Findings found;
    swingTimes(found);
    dyingDown();
    const bool complete = realDoublePendulum(argc > 0 ? argv[0] : "", found);
    whatIsLeftOut(found);
    differentSizes(found);
    numericalError(found);
    summary(found, complete);
    return complete ? 0 : 1;
}
