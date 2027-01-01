// =============================================================================
//  circuit/device.hpp  -  what every simulated part has to tell the engine
// =============================================================================
//  A device has terminals, each on a net, and may have unknowns of its own (the
//  current of a coil, the voltage inside a diode, the speed of a motor). For the
//  voltages and unknowns that it is given it says
//
//    f   the current that flows into it at each terminal, and how far each of its
//        own equations is from being true,
//    q   the charge that it holds at each terminal (a coil: its flux), whose rate
//        of change adds to f,
//    g   how f changes with each of them, and c how q does.
//
//  The engine adds up f and dq/dt over all devices. At every net the sum is zero:
//  Kirchhoff's current law. One description serves everything: the operating point
//  (dq/dt = 0), the run in time, and the response to small signals (g + jwc).
//
//  Inside a device, terminals are numbered 0, 1, 2 ... and its own unknowns follow.
// =============================================================================
#pragma once

#include "curves.hpp"
#include "matrix.hpp"

#include <memory>
#include <string>
#include <vector>

namespace ckt {

// ---- Constants of nature (SI, 2018) ------------------------------------------------------------------------
constexpr double kPi       = 3.14159265358979323846;
constexpr double kBoltzmann = 1.380649e-23;       // J/K
constexpr double kElectron = 1.602176634e-19;     // C
constexpr double kMu0      = 1.25663706212e-6;    // H/m
constexpr double kEps0     = 8.8541878128e-12;    // F/m
constexpr double kLight    = 299792458.0;         // m/s
constexpr double kKelvin   = 273.15;              // 0 °C
constexpr double kNever    = 1e300;               // s

inline double thermalVolts(double celsius) { return kBoltzmann * (celsius + kKelvin) / kElectron; }

struct Part;
struct Screen;  // bus.hpp
class Hub;

// The four places in the matrix of a current from a to b that depends on the voltage from c to d.
struct Quad {
    int ac = 0, ad = 0, bc = 0, bd = 0;
};

// Where a device reserves its places in the matrix.
class Plan {
public:
    Plan(Lu<double>& m, const int* row) : m_(m), row_(row) {}
    int  slot(int equation, int unknown) { return m_.slot(row_[equation], row_[unknown]); }
    Quad quad(int a, int b, int c, int d) { return {slot(a, c), slot(a, d), slot(b, c), slot(b, d)}; }
    Quad pair(int a, int b) { return quad(a, b, a, b); }

private:
    Lu<double>& m_;
    const int*  row_;
};

// What a device is given, and where it writes its answers.
struct Load {
    const double* x   = nullptr;  // every unknown of the circuit; x[0] = 0 is ground
    const int*    row = nullptr;  // the device's own
    double*       f   = nullptr;  // by terminal
    double*       q   = nullptr;
    double*       g   = nullptr;  // by slot
    double*       c   = nullptr;
    double        t       = 0.0;  // s
    double        source  = 1.0;  // share of their full strength at which the sources stand (less while a point is looked for)
    bool          still   = false;  // an operating point: nothing changes with time
    bool          limited = false;  // set by a device that took a smaller step than it was given

    double v(int a) const { return x[row[a]]; }
    double v(int a, int b) const { return x[row[a]] - x[row[b]]; }
    void   current(int a, int b, double amps) { f[a] += amps, f[b] -= amps; }
    void   charge(int a, int b, double coulombs) { q[a] += coulombs, q[b] -= coulombs; }
    void   slope(const Quad& s, double siemens) { g[s.ac] += siemens, g[s.ad] -= siemens, g[s.bc] -= siemens, g[s.bd] += siemens; }
    void   capacity(const Quad& s, double farads) { c[s.ac] += farads, c[s.ad] -= farads, c[s.bc] -= farads, c[s.bd] += farads; }
    // A plain conductance from a to b.
    void   ohmic(const Quad& s, int a, int b, double siemens) { current(a, b, siemens * v(a, b)), slope(s, siemens); }
};

// The current of an output that carries no more than so much: most * tanh(v / (ohms * most)). Out where that is flat, a round of
// Newton's method takes far too long a step, lands beyond the other end, and so on, to and fro. So a step that would jump across
// the middle stops there: from the middle none is too long. But so far out the diodes of an input at the other end have joined in:
// with them it does not land in the middle, and it has to be sent there a second time.
struct Firm {
    double was = 0.0;
    bool   sent = false;
    double amps(Load& c, double v, double ohms, double most, double& siemens) {
        const double x = v / (ohms * most);
        const bool   across = was * x < 0.0 && std::max(std::fabs(was), std::fabs(x)) > 0.5;
        if (across || (sent && std::fabs(x) > 0.5)) {
            was = 0.0, sent = across, siemens = 1.0 / ohms, c.limited = true;
            return v / ohms;
        }
        was = x, sent = false;
        double       slope;
        const double i = most * level(x, slope);
        siemens        = slope / ohms;
        return i;
    }
    // From a to b, with s for its slope.
    void pull(Load& c, const Quad& s, int a, int b, double ohms, double most) {
        double       siemens;
        const double i = amps(c, c.v(a, b), ohms, most, siemens);
        c.current(a, b, i), c.slope(s, siemens);
    }
};

// One accepted step: the unknowns at its start, in between and at its end.
struct View {
    double        t0 = 0.0, tm = 0.0, t1 = 0.0;
    const double *x0 = nullptr, *xm = nullptr, *x1 = nullptr;
    const int*    row = nullptr;  // the device's own
    double at(int a, double t) const {
        const int r = row[a];
        if (t <= t0) return x0[r];
        if (t >= t1) return x1[r];
        if (t < tm) return x0[r] + (xm[r] - x0[r]) * (t - t0) / (tm - t0);
        return xm[r] + (x1[r] - xm[r]) * (t - tm) / (t1 - tm);
    }
    double v(int a) const { return x1[row[a]]; }
    double v(int a, int b) const { return x1[row[a]] - x1[row[b]]; }
    // When the voltage from b to a first passes a level in this step (upwards or downwards); kNever if it does not.
    double passes(int a, int b, double level, bool up) const {
        const int    i = row[a], j = row[b];
        const double s  = up ? 1.0 : -1.0;
        const double v0 = s * (x0[i] - x0[j] - level), vm = s * (xm[i] - xm[j] - level), v1 = s * (x1[i] - x1[j] - level);
        if (v0 > 0.0) return v1 > 0.0 ? t0 : kNever;
        if (vm > 0.0) return t0 + (tm - t0) * v0 / (v0 - vm);
        if (v1 > 0.0) return tm + (t1 - tm) * vm / (vm - v1);
        return kNever;
    }
};

// The response to small signals at one frequency, for what cannot be said with g and c.
struct AcLoad {
    double                             w   = 0.0;      // rad/s
    const int*                         row = nullptr;
    std::vector<std::complex<double>>* y   = nullptr;  // by slot
    void slope(const Quad& s, std::complex<double> a) { (*y)[s.ac] += a, (*y)[s.ad] -= a, (*y)[s.bc] -= a, (*y)[s.bd] += a; }
    void add(int slot, std::complex<double> a) { (*y)[slot] += a; }
};

// A current that a part makes by itself, at random: its density (A²/Hz) from one of its terminals to another (b < 0: into
// that one alone, for an equation of the device's own).
struct Noise {
    int    a, b;
    double density;
};

// An unknown of a device's own: how exact it has to be, and whether its error counts when the step is chosen.
struct Unknown {
    double least;
    bool   steers;
};

// What can be seen of a part while it runs.
enum Seen {
    kGlow,      // light: 1 is its normal brightness; of an infrared receiver: an LED shines on it, and does not flicker
    kAngle,     // rad: of a motor's shaft or a servo's arm
    kClosed,    // 1: its contact is closed
    kSound,     // loudness, 0 to 1
    kSpeedRpm,  // of a motor
    kInductance, kResistance, kCapacitance, kCoupling,  // of a part that follows from its shape, or whose value changes
    kLevel,     // a chip's output: 0, 1; a computer: 1 while it is on
    kCharge,    // of a battery: 0 to 1
    kAngle2, kSpeed1, kSpeed2, kTorque1, kTorque2, kUpright,  // of a double pendulum: rad (both arms from hanging straight down), rad/s, N m; s: since when it stands on its head
    kRed, kGreen, kBlue,  // light of an RGB LED, each 1 at its rated current
    kLost,      // which of its three crystals have burnt out: 1 red, 2 green, 4 blue, added up
    kFaint,     // of an infrared receiver: light has come lately that was no stronger than this part of what it needs (0: none has)
    kDeaf,      // 1: it ignores a light that never pauses
    kFlicker    // Hz: so often the light of an LED comes and goes on it, strong enough, but that is not what it listens for (0: else)
};

// How hot a part gets: the small inside, where the heat is made, and the case that the air cools.
class Body {
public:
    // K/W from the inside to the case and from there to the air; J/K that each of them holds.
    void set(double inner, double outer, double innerHeat, double outerHeat) { r1_ = inner, r2_ = outer, c1_ = innerHeat, c2_ = outerHeat; }
    void reset() { above1_ = above2_ = 0.0; }
    void warm(double watts, double seconds) {
        above1_ = watts * r1_ + (above1_ - watts * r1_) * quickExp(-seconds / (r1_ * c1_));
        above2_ = watts * r2_ + (above2_ - watts * r2_) * quickExp(-seconds / (r2_ * c2_));
    }
    double above() const { return above1_ + above2_; }  // K above the air: the inside
    double caseAbove() const { return above2_; }

private:
    double r1_ = 1.0, r2_ = 1.0, c1_ = 1.0, c2_ = 1.0, above1_ = 0.0, above2_ = 0.0;
};

class Device {
public:
    Device() = default;
    virtual ~Device() = default;
    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;

    int         part    = -1;     // which part of the sheet it is
    int         pins    = 0;      // terminals
    int         base    = 0;      // where the engine keeps its terminals and unknowns
    bool        curved  = false;  // f or q is not a straight line: Newton's method needs more than one round
    double      ambient = 25.0;   // °C: the air around it
    double      finest  = 0.0;    // s: changes quicker than this are jumps (set by the engine)
    int         jumped  = 0;      // what made it jump last, 1 to 127, such as a pin and which way: for each the engine remembers how it went; 0: it does not say
    bool        burnt   = false;
    std::string fault;            // what became of it, in words

    virtual void    set(const Part& p) = 0;                   // takes over the part's values
    virtual bool    fits(const Part&) const { return true; }  // false: with these values it needs other unknowns, and is made anew
    virtual int     unknowns() const { return 0; }            // how many of its own
    virtual int     side(int) const { return 0; }             // which of its terminals are joined: each winding is a side of its own
    virtual bool    grounded() const { return false; }        // it refers to ground without a terminal for it
    virtual bool    anchors() const { return false; }         // its own ground leads nowhere: what hangs on it is best measured from there
    virtual void    anchor(bool) {}                           // that is how it is measured
    virtual Unknown unknown(int) const { return {1e-9, false}; }
    virtual void    suit(double*) const {}                    // it has other values: brings its unknowns to where they suit them (its terminals' voltages, then its unknowns)
    virtual void    plan(Plan& p) = 0;
    virtual void    load(Load& c) = 0;
    virtual void    rest(double*) const {}                    // its voltages and unknowns as it is switched on
    virtual bool    follows() const { return false; }         // its terminals then have the voltages that the others give them
    virtual double  nextBreak(double) const { return kNever; }  // when it will next jump by itself
    virtual double  longestStep() const { return kNever; }
    virtual double  crossing(const View&) { return kNever; }  // when it noticed something in this step that makes it jump
    virtual double  slack() const { return 1e-10; }           // s: so much later it may hear of that (a gate passes it on within 10 ns: that is exact)
    // How exactly the voltage of this terminal has to be known. 0: as any other. 1: it only tells high from low. 2: a driver and its
    // motor share it, and what counts there is the current.
    virtual int     digital(int pin) const { return (void)pin, 0; }
    virtual bool    accept(const View&, const double*) { return false; }  // the step counts (its currents); true: it jumps now
    virtual bool    settle(const View&) { return false; }     // at rest: takes the state that suits the voltages; true: it was another
    virtual void    ac(AcLoad&) {}
    virtual void    noise(const double*, std::vector<Noise>&) const {}
    virtual bool    drive(double*) const { return false; }    // a source: what one volt or amp of it adds to its equations
    virtual double  heat() const { return 0.0; }              // W: what it turns into heat, light and work now
    virtual double  stored(const double*) const { return 0.0; }  // J: in its fields and moving masses, at these unknowns
    virtual double  celsius() const { return ambient; }       // its hottest place
    virtual double  seen(Seen) const { return 0.0; }
    virtual bool    coloured() const { return false; }        // its light has a colour that changes: see kRed
    virtual void    inherit(const Device&) {}                 // the circuit was changed: goes on from where the old one was
    virtual bool    resumes(const Device& was) const { return !was.burnt; }  // false: this is a new one instead, cold and without a charge
    virtual void    hold(int what, double x, double y) { (void)what, (void)x, (void)y; }  // a hand pulls something of it towards this place (its own steps of the grid); 0: lets go
    virtual void    join(Hub&) {}                             // where it meets those that it talks to over a bus
    virtual void    wired(const std::vector<char>&) {}        // which of its terminals a wire leads to
    virtual const Screen* screen() const { return nullptr; }  // what it shows, if it is a display
    virtual std::string words() const { return {}; }          // what else there is to say of it now
    virtual double  share(int pin) const { return (void)pin, 0.0; }  // of an output that pulses: how much of the time it is high
    virtual double  answered() const { return -1.0; }         // s: when a computer last had an answer from it over a bus
    virtual double  beams(const double* x, const int* row) const { return (void)x, (void)row, 0.0; }  // W/sr: the infrared light that it sends out at these voltages (x[row[0]]: of its first terminal)

protected:
    void burn(const std::string& what) {
        burnt = true;
        fault = what;
    }
};

}  // namespace ckt
