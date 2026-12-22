// =============================================================================
//  drop_test.cpp  -  balls of different elastic force dropped on perfectly smooth
//                    asphalt, compared with measured bounces
// =============================================================================
//  Build:  build.bat, or  g++ -std=c++17 -O2 drop_test.cpp -o drop_test.exe
//  Run:    drop_test.exe      (about a second; exit code 0 = every part ran)
//
//  The model, the eight balls and the sources named in [brackets] are in ball_drop.hpp. The simulator's window
//  shows the same drops: key D.
// =============================================================================
#include "ball_drop.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace bounce;

namespace {

// ---- What the parts find, for the summary ------------------------------------------------------------------
struct Findings {
    double forceTypical = 0.0, forceWorst = 0.0;    // %, five balls
    double squashLeast = 1e9, squashMost = -1e9;    // %, how much too deep
    double tennisForce = 0.0, tennisContact = 0.0;  // %
    double football = 0.0;                          // %, its peak force
    double basketball = 0.0;                        // cm, typical error of the rebound
    double golf = 0.0, steel = 0.0;                 // cm from 1 m
    double limit = 0.0;                             // Pa, the ball modulus from which asphalt dents
    double air = 0.0;                               // cm, the most that the air takes from a 1 m drop
    double touch = 0.0;                             // ms, how long the steel ball touches the asphalt
};

double percentOff(double simulated, double real) { return 100.0 * (simulated / real - 1.0); }

double rootMean(const std::vector<double>& v) {
    double sum = 0.0;
    for (double x : v) sum += x * x;
    return v.empty() ? 0.0 : std::sqrt(sum / static_cast<double>(v.size()));
}

// ---- 1. The elastic force against measurements ---------------------------------------------------------------
void measuredForces(Findings& found) {
    std::printf("\n1. The elastic force against measurements, on hard plates\n");
    std::printf("\n  Five balls: speed, contact time and return speed are given, force and squash predicted [Cross 1]\n");
    std::printf("    ball                 speed   contact   returns   peak force: real  simulated    squash: real  simulated\n");
    struct Measured {
        const char* name;
        double      mass, diameter, before, after, contact, force, squash;
    };
    const Measured balls[] = {{"tennis ball, old", 0.0560, 0.0640, 2.95, 2.38, 5.75e-3, 84.0, 5.4e-3},
                              {"superball", 0.0374, 0.0431, 3.12, 2.33, 3.00e-3, 121.0, 3.18e-3},
                              {"golf ball", 0.0456, 0.0415, 1.47, 1.24, 0.94e-3, 222.0, 0.455e-3},
                              {"baseball", 0.1436, 0.0705, 1.25, 0.61, 2.20e-3, 282.0, 0.95e-3},
                              {"steel ball", 0.0666, 0.0254, 0.77, 0.65, 0.13e-3, 1458.0, 0.035e-3}};
    std::vector<double> off;
    for (const Measured& m : balls) {
        const double back = m.after / m.before;
        const Ball   ball = solid(m.name, m.mass, m.diameter, stiffnessFrom(m.contact, m.before, back, m.mass), back);
        const Touch  t    = Faller(ball, kRigid).hit(m.before);
        const double deeper = percentOff(t.squash, m.squash);
        off.push_back(percentOff(t.force, m.force));
        std::printf("    %-16s %4.2f m/s   %4.2f ms    %4.0f %%   %11.0f N %5.0f N %+4.0f %%   %9.3f mm %5.3f mm %+4.0f %%\n", m.name,
                    m.before, 1000.0 * m.contact, 100.0 * back, m.force, t.force, off.back(), 1000.0 * m.squash,
                    1000.0 * t.squash, deeper);
        found.forceWorst  = std::max(found.forceWorst, std::fabs(off.back()));
        found.squashLeast = std::min(found.squashLeast, deeper);
        found.squashMost  = std::max(found.squashMost, deeper);
    }
    found.forceTypical = rootMean(off);

    std::printf("\n  A new tennis ball: return speeds are given, and one stiffness, from the contact time at 7 m/s [Cross 2]\n");
    std::printf("    speed        peak force: real   simulated   contact: real   simulated\n");
    struct Point {
        double speed, force, contact;
        bool   shown;
    };
    const Point points[] = {{1.4, 51, 5.88, false}, {2.0, 66, 5.73, true},   {5.1, 194, 4.76, true},  {7.0, 280, 4.48, false},
                            {7.5, 301, 4.56, false}, {8.4, 355, 4.37, true}, {10.0, 446, 4.18, true}, {13.0, 595, 3.98, false},
                            {13.5, 564, 4.13, false}, {14.3, 669, 3.89, true}};
    std::vector<double> offForce, offContact;
    const Faller        tennis(newTennisBall(), kRigid);
    for (const Point& p : points) {
        const Touch t = tennis.hit(p.speed);
        offForce.push_back(percentOff(t.force, p.force));
        offContact.push_back(percentOff(1000.0 * t.contact, p.contact));
        if (p.shown)
            std::printf("    %4.1f m/s   %14.0f N   %7.0f N   %10.2f ms   %6.2f ms\n", p.speed, p.force, t.force, p.contact,
                        1000.0 * t.contact);
    }
    found.tennisForce   = rootMean(offForce);
    found.tennisContact = rootMean(offContact);
    std::printf("    (typical error at all %zu speeds from 1.4 m/s: force %.0f %%, contact time %.0f %%)\n", offForce.size(),
                found.tennisForce, found.tennisContact);

    const Ball  ball = football();
    const Touch slow = Faller(ball, kRigid).hit(6.04), fast = Faller(ball, kRigid).hit(19.4);
    found.football = percentOff(slow.force, 1011.0);
    std::printf("\n  A football at 0.80 bar: nothing here is fitted to it [Mills]          real   simulated\n");
    std::printf("    speed after falling 2 m                                      6.04 m/s    %5.2f m/s  (%.2f without air)\n",
                Faller(ball, kRigid).fallSpeed(2.0), Faller(ball, kRigid, 0.0).fallSpeed(2.0));
    std::printf("    peak force at that speed                                       1011 N    %5.0f N    %+.0f %%\n", slow.force,
                found.football);
    std::printf("    the force grows from 10 to 90 %% of it in                       2.8 ms    %5.1f ms\n", 1000.0 * slow.growth);
    std::printf("    peak force at 19.4 m/s                                         3694 N    %5.0f N    %+.0f %%\n", fast.force,
                percentOff(fast.force, 3693.6));
}

// ---- 2. One ball, different elastic force --------------------------------------------------------------------
void pumpedUp(Findings& found) {
    std::printf("\n2. One ball with a different elastic force: a basketball pumped up, dropped 2.05 m [Allen]\n");
    std::printf("    pressure               elastic force    rebound: real   simulated     peak force   contact\n");
    std::printf("                           at 1 cm squash   (level floor)  (smooth asphalt)\n");
    struct Point {
        double psi, back;  // back: the root of the measured rebound over the drop
        bool   shown;
    };
    const Point points[] = {{0, 0.407, true},     {1, 0.582, true},  {2, 0.674, true},      {3, 0.718, false},
                            {3.75, 0.727, false}, {4, 0.755, true},  {5, 0.768, false},     {6, 0.783, true},
                            {7, 0.806, false},    {8, 0.824, true},  {9, 0.836, false},     {9.75, 0.834, false},
                            {11, 0.856, true},    {11.75, 0.865, false}, {13, 0.869, true}};
    std::vector<double> off;
    for (const Point& p : points) {
        const Ball   ball = basketball(p.psi * kPsi);
        const Drop   d    = Faller(ball).drop(2.05);
        const double real = 205.0 * p.back * p.back;
        off.push_back(100.0 * d.rebound - real);
        if (p.shown)
            std::printf("    %4.1f psi (%.2f bar)   %10.0f N   %12.0f cm   %7.0f cm   %12.0f N   %5.1f ms\n", p.psi,
                        p.psi * kPsi / kBar, ball.stiffness * 0.01, real, 100.0 * d.rebound, d.first.force,
                        1000.0 * d.first.contact);
    }
    found.basketball = rootMean(off);
    std::printf("    (typical error at all %zu pressures: %.1f cm; the wall's two constants are fitted to these rebounds)\n",
                off.size(), found.basketball);
    std::printf("    With the same wall, a football at 0.80 bar dropped 2 m comes back to %.0f cm. FIFA's top class: 135 to 155 cm.\n",
                100.0 * Faller(football()).drop(2.0).rebound);
    std::printf("    The tennis ball of part 1 dropped 2.54 m comes back to %.0f cm. The rules of tennis: 135 to 147 cm.\n",
                100.0 * Faller(newTennisBall()).drop(2.54).rebound);
}

// ---- 3. Eight balls on smooth asphalt -----------------------------------------------------------------------
void onAsphalt(Findings& found) {
    std::printf("\n3. Eight balls dropped 1 m on perfectly smooth asphalt, the softest first\n");
    std::printf("    ball                 elastic force   peak force       squash    contact    rebound   without   bounces     still\n");
    std::printf("                         at 1 mm squash     (x weight)                                  air   over 1 mm   after\n");
    const std::vector<Ball> balls = eightBalls();
    std::vector<Drop>       drops;
    for (const Ball& b : balls) {
        const Drop   d = Faller(b).drop(1.0);
        const double vacuum = Faller(b, kAsphalt, 0.0).drop(1.0).rebound;
        drops.push_back(d);
        found.air = std::max(found.air, 100.0 * (vacuum - d.rebound));
        std::printf("    %-19s  %9.0f N   %7.0f N %7.0f   %5.2f mm   %5.2f ms   %4.0f cm   %4.0f cm   %6d   %6.1f s\n", b.name,
                    Contact(b, kAsphalt).pressing(0.001), d.first.force, d.first.force / (b.mass * kEarthGravity),
                    1000.0 * d.first.squash, 1000.0 * d.first.contact, 100.0 * d.rebound, 100.0 * vacuum, d.bounces, d.still);
    }
    std::printf("\n    Of the energy at the start, by the top of the first rebound\n");
    std::printf("    ball                 still there   lost in the ball   in the asphalt   in the air   contact patch    pressure\n");
    for (size_t i = 0; i < balls.size(); ++i) {
        const double all = balls[i].mass * kEarthGravity / 100.0;  // J in 1 % of a 1 m drop
        std::printf("    %-19s  %9.0f %%   %14.0f %%   %12.0f %%   %8.1f %%   %10.0f mm   %5.1f MPa\n", balls[i].name,
                    100.0 * drops[i].rebound, drops[i].first.inBall / all, drops[i].first.inGround / all, drops[i].inAir / all,
                    1000.0 * drops[i].first.patch, drops[i].first.pressure / 1e6);
    }
    found.golf  = 100.0 * drops[6].rebound;
    found.steel = 100.0 * drops[7].rebound;
    found.touch = 1000.0 * drops[7].first.contact;
    std::printf("\n    On real asphalt, from 1 m      dense    porous    usual range         smooth asphalt, simulated\n");
    std::printf("                                  [Tokyo]   [Tokyo]     [JSCE]\n");
    std::printf("    golf ball                       65 cm     61 cm     54 to 68 cm       %.0f cm\n", found.golf);
    std::printf("    steel ball, 25.4 mm              9 cm      6 cm      3 to 12 cm       %.0f cm (the yield pressure is fitted to it)\n",
                found.steel);
    std::printf("    The steel ball leaves a dent %.1f mm deep and %.1f mm wide.\n", 1000.0 * drops[7].first.dent,
                1000.0 * drops[7].first.patch);
}

// ---- 4. From soft rubber to steel -----------------------------------------------------------------------------
void harderAndHarder(Findings& found) {
    std::printf("\n4. Only the ball's stiffness changed: a golf ball's size, weight and restitution, dropped 1 m on the asphalt\n");
    std::printf("    elastic modulus                 peak force    contact    pressure on    rebound   lost in\n");
    std::printf("    of the ball                                              the asphalt              the asphalt\n");
    Ball ball = eightBalls()[6];
    struct Row {
        const char* like;
        double      modulus;
    };
    for (const Row& r : {Row{"0.001 GPa, soft rubber", 1e6}, Row{"0.01 GPa, hard rubber", 1e7}, Row{"0.1 GPa, a golf ball", 1e8},
                         Row{"1 GPa, soft plastic", 1e9}, Row{"3 GPa, hard plastic", 3e9}, Row{"10 GPa, brick", 1e10},
                         Row{"70 GPa, glass", 7e10}, Row{"200 GPa, steel", 2e11}}) {
        ball.stiffness = 4.0 / 3.0 * r.modulus * std::sqrt(ball.radius());
        const Drop d = Faller(ball).drop(1.0);
        std::printf("    %-28s  %8.0f N   %5.2f ms   %8.1f MPa   %5.0f cm   %6.0f %%\n", r.like, d.first.force,
                    1000.0 * d.first.contact, d.first.pressure / 1e6, 100.0 * d.rebound,
                    100.0 * d.first.inGround / (ball.mass * kEarthGravity));
    }
    auto dentsFrom = [&](double yield) {  // the ball's modulus from which a 1 m drop dents the asphalt
        double soft = 1e8, hard = 1e10;
        for (int i = 0; i < 40; ++i) {
            const double middle = std::sqrt(soft * hard);
            ball.stiffness      = 4.0 / 3.0 * middle * std::sqrt(ball.radius());
            (Faller(ball, Ground{kAsphalt.modulus, yield}).drop(1.0, 1).first.dent > 0.0 ? hard : soft) = middle;
        }
        return hard;
    };
    found.limit = dentsFrom(kAsphaltYield);
    std::printf("    Below %.1f GPa a stiffer ball only hits harder and shorter; from there on it dents the asphalt. (From %.1f or\n",
                found.limit / 1e9, dentsFrom(kYieldSoft) / 1e9);
    std::printf("    %.1f GPa on asphalt from which steel comes back to 3 or 12 cm, the ends of the usual range.)\n",
                dentsFrom(kYieldHard) / 1e9);
}

// ---- 5. The error of the calculation ------------------------------------------------------------------------------
void ownError() {
    std::printf("\n5. The calculation's own error\n");
    double contact = 0.0, squash = 0.0, fall = 0.0, halved = 0.0, balance = 0.0;
    int    fewest = 1000000, most = 0;
    const std::vector<Ball> balls = eightBalls();
    for (const Ball& b : balls) {
        // Without weight and air, a bounce on a rigid plate has a closed form.
        const double v = 4.4, n = b.exponent(), e = b.restitution(v);
        const double x = std::pow(0.5 * (n + 1.0) * b.mass * v * v / b.stiffness, 1.0 / (n + 1.0));
        const Touch  t = Faller(b, kRigid, 0.0, 0.0).hit(v);
        contact = std::max(contact, std::fabs(t.contact / (pressTime(n) * x / v * (1.0 + e)) - 1.0));
        squash  = std::max(squash, std::fabs(t.squash / x - 1.0));
        const Drop d = Faller(b).drop(1.0), f = Faller(b, kAsphalt, kSeaLevelAirDensity, kEarthGravity, 2.0).drop(1.0);
        fall    = std::max(fall, std::fabs(d.first.speed / Faller(b).fallSpeed(1.0) - 1.0));
        halved  = std::max(halved, std::fabs(d.rebound - f.rebound));
        balance = std::max(balance, std::fabs(d.balance));
        fewest  = std::min(fewest, d.first.steps);
        most    = std::max(most, d.first.steps);
    }
    std::printf("    worst of the eight balls: contact time %.0e, squash %.0e and speed of the fall %.0e off the exact ones;\n",
                contact, squash, fall);
    std::printf("    energy balance %.0e; steps half as long move the rebound by %.0e mm\n", balance, 1000.0 * halved);
    std::printf("    A contact takes %d to %d steps of its own. With the simulator's 0.5 ms steps the rebound would be\n",
                fewest, most);
    for (const Ball& b : balls) {
        double low = 1e9, high = 0.0;
        const Faller coarse(b, kAsphalt, kSeaLevelAirDensity, kEarthGravity, 1.0, true);
        for (int i = 0; i < 40; ++i) {  // it depends on where in a step the ball lands
            const double r = coarse.drop(1.0 + 0.0022 * i / 40.0, 1).rebound;
            low  = std::min(low, r);
            high = std::max(high, r);
        }
        std::printf("      %-19s %6.0f to %5.0f cm instead of %3.0f cm\n", b.name, 100.0 * low, 100.0 * high,
                    100.0 * Faller(b).drop(1.0, 1).rebound);
    }
}

void summary(const Findings& f) {
    std::printf("\nIn short\n");
    std::printf("   Elastic force    the peak force is %.0f %% off typically for five balls (%.0f %% at worst), %.0f %% for a tennis\n",
                f.forceTypical, f.forceWorst, f.tennisForce);
    std::printf("                    ball from 1.4 to 14 m/s and %.0f %% for a football. The squash of the five balls is %.0f\n",
                std::fabs(f.football), f.squashLeast);
    std::printf("                    to %.0f %% too deep.\n", f.squashMost);
    std::printf("   Rebound          %.1f cm off typically for a basketball at 15 pressures (its wall is fitted to them).\n",
                f.basketball);
    std::printf("                    A football with the same wall and a tennis ball come back to heights their rules allow.\n");
    std::printf("   Smooth asphalt   is a rigid floor to balls softer than about %.0f GPa (hard plastic): how much energy the ball\n",
                f.limit / 1e9);
    std::printf("                    gives back counts, not how stiff it is. A harder ball dents the asphalt: steel comes\n");
    std::printf("                    back to %.0f cm from 1 m (fitted to real asphalt).\n", f.steel);
    std::printf("   Real asphalt     sends a golf ball back to 61 to 65 cm from 1 m, not %.0f: probably because it is rough.\n",
                f.golf);
    std::printf("   Air              takes up to %.0f cm off the rebound from 1 m. The pendulum's default leaves it out.\n", f.air);
    std::printf("   Steps            the simulator's 0.5 ms are fine for the fall, but too long for the bounce of a hard ball:\n");
    std::printf("                    steel touches the asphalt for only %.1f ms.\n", f.touch);
}

}  // namespace

int main() {
    std::printf("Balls of different elastic force dropped on perfectly smooth asphalt\n");
    std::printf("====================================================================\n");
    std::printf("The elastic force is the one with which a squashed ball pushes back. The fall is the simulator's physics\n");
    std::printf("(g = 9.81 m/s^2, air 1.225 kg/m^3, drag coefficient 0.47, RK4); the bounce is a model of its own.\n");
    Findings found;
    measuredForces(found);
    pumpedUp(found);
    onAsphalt(found);
    harderAndHarder(found);
    ownError();
    summary(found);
    return 0;
}
