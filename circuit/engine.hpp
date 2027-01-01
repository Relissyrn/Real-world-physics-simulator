// =============================================================================
//  circuit/engine.hpp  -  runs a circuit: Kirchhoff's laws, solved step by step
// =============================================================================
//  The unknowns x are the voltage of every net and what the devices add to them.
//  They obey
//
//      f(x, t) + d/dt q(x) = 0          (see device.hpp)
//
//  one equation for each net (the currents that leave it add up to zero) and for
//  each unknown of a device. Engine solves them
//
//    in time   with TR-BDF2: a trapezoidal step to t + 0.586 h, then a backward
//              difference over all three points. It is of second order, damps what
//              is faster than its step instead of letting it ring, and keeps the
//              charge exactly. Its error is measured at every step and sets the
//              next one's length. Where something jumps (a switch, the edge of a
//              pulse) a step ends exactly there and a tiny implicit Euler step,
//              which needs no past, starts the next stretch. What is left of the race
//              after it is over long before the next step's end, however short that is:
//              it does not make the first steps any shorter.
//    at rest   the operating point, f(x) = 0,
//    in small  signals: (g + jwc) x = what the source adds, at every frequency.
//
//  The equations are not straight lines where there are diodes and transistors:
//  Newton's method solves them. If it does not get there from where it is, small
//  conductances to ground, which are then taken away again, lead it there.
//
//  Every net leaks a little to ground and has a stray capacitance of 0.1 pF, as in
//  the air; at 8 kV a spark jumps off it. A part of the circuit that is joined to
//  ground nowhere (behind a transformer, say) floats: the lowest of its nets counts
//  as its zero, or the ground inside a computer whose GND leads nowhere.
// =============================================================================
#pragma once

#include "device.hpp"

#include <algorithm>
#include <complex>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace ckt {

struct Accuracy {
    double relative = 1e-4;   // error of a step, compared with the largest value so far
    double volts    = 1e-6;   // and besides, of a voltage
    double longest  = 1e-3;   // s: no step longer than this
    // s: changes quicker than this are passed over, not followed. (But what a chip notices, and when, is found as exactly as it
    // matters to it whatever the steps are: Device::slack().) With 400 of the longest steps in a picture it is a 400,000th of that,
    // or 0.1 us where that is less; but in the longest pictures, where even this would be many steps, a 4,000,000th.
    double finest() const { return std::max(1e-4 * longest, std::min(1e-3 * longest, 1e-7)); }
};

class Engine {
public:
    // ---- Building
    void clear();
    // Adds a device with its terminals on these nets; 0 is ground.
    int  add(std::unique_ptr<Device> device, const std::vector<int>& nets);
    bool build(int nets);          // the nets are 1 ... nets; false: tooLarge()

    // ---- Running
    Accuracy accuracy;
    // Switches the circuit on at time t. The devices start from what rest() says, or, where it is given, from the
    // unknowns in 'from' (by device, as local() returned them; empty: from rest).
    bool start(double t, const std::vector<std::vector<double>>& from = {});
    bool step(double until);       // one step, ending no later than 'until' (s); but at least a picosecond long
    void jump() { jump_ = true; }  // something was changed from outside: a switch, a value
    void refresh();                // after a device has taken over new values: its voltages and currents stay
    void ease(const std::vector<int>& nets);  // by net: how exact its voltage has to be, see Device::digital()
    bool rest();                   // finds the operating point instead: everything settled

    // ---- What it found
    double             time() const { return t_; }
    double             lastStep() const { return h_; }
    int                nets() const { return nets_; }
    int                unknowns() const { return n_; }
    // More than this and every change of the circuit would take many seconds. The engine then only keeps the voltages that it
    // was given, for the one that comes after it, and error() says why it does not run.
    static constexpr int kMostUnknowns = 50000;
    bool               tooLarge() const { return n_ > kMostUnknowns; }
    bool               tooDense() const { return lu_.dense(); }  // nearly every net touches every other one: the same, found out later
    double             volts(int net) const { return x_[net]; }
    double             amps(int device, int terminal) const { return amps_[devices_[device]->base + terminal]; }  // flowing in
    double             watts(int device) const;                                                                     // taken in
    const double*      amps(int device) const { return amps_.data() + devices_[device]->base; }
    std::vector<double> local(int device) const;  // a device's voltages and unknowns
    double             unknown(int device, int k) const { return x_[rows_[devices_[device]->base + devices_[device]->pins + k]]; }
    int                count() const { return static_cast<int>(devices_.size()); }
    Device&            device(int i) { return *devices_[i]; }
    const Device&      device(int i) const { return *devices_[i]; }
    int                net(int device, int terminal) const { return rows_[devices_[device]->base + terminal]; }
    const std::string& error() const { return error_; }
    int                errorNet() const { return errorNet_; }       // the net that the error is about, or 0
    int                errorDevice() const { return errorDevice_; }  // or the device, or -1
    bool               endless() const { return endless_ && !error_.empty(); }  // the error: something feeds itself more and more
    double             airWatts() const;                              // what goes into the strays and leaks of the nets
    double             residual() const;                             // A: what Kirchhoff's current law is off by, at worst
    int                spark() { return std::exchange(spark_, 0); }  // the net that a spark has jumped off since the last call, or 0
    long long          steps() const { return steps_; }
    long long          rounds() const { return rounds_; }            // of Newton's method

    // ---- Small signals around the present point (after rest() or a step)
    // Every unknown's amplitude and phase when the source 'device' gives one volt (or amp) at w rad/s.
    bool response(int device, double w, std::vector<std::complex<double>>& x);
    // And the current that flows into a terminal then (0 for one at ground: that has no equation).
    std::complex<double> response(int device, int terminal, double w, const std::vector<std::complex<double>>& x);
    // The noise voltage between two nets at w rad/s, in V²/Hz; 'shares' gets what each device adds to it.
    bool noise(int netA, int netB, double w, double& density, std::vector<double>* shares = nullptr);

    // What a program or a chip decides during a step is found here (see boards.hpp): it returns when it wants to act.
    struct Agent {
        virtual ~Agent() = default;
        // Goes on to 'until' at most. Returns when it stopped to act on the circuit, or kNever. With an empty view (no x0)
        // nothing can be looked at yet: it then goes on only as far as it can without.
        virtual double run(const View& v, double until) = 0;
        virtual double clock() const = 0;  // how far it has got (s)
        // It computes outside the lab, and has not said yet what it does after clock(): the circuit cannot go on further.
        virtual bool   waits() const { return false; }
    };
    void addAgent(Agent* a, int device) { agents_.push_back({a, device}); }

private:
    struct Acting {
        Agent* agent;
        int    device;
    };
    void load(const std::vector<double>& x, double t, bool still);
    void sum(double a, double shunt);  // what each equation is off by, into r_; how large its terms are, into size_
    bool balanced();                   // the first is small beside the second
    bool newton(double a, double t, bool still, int most, double shunt);
    bool solve(double a, double t, bool still, int most);
    void recall();
    bool euler(double h, const std::vector<double>* change);  // change: about so much is to be expected; or null
    bool trBdf2(double h);
    double errorOf(double h);
    double lastingError(double h);     // of that, what is not over by the end of the step; right after errorOf()
    double worst() const;              // the error in r_, by what is allowed
    bool matrixAt(double w);
    void fail(const std::string& what);
    void forgive();                    // no error any more, if it was one that can go away
    View view(double t1, double tm, const std::vector<double>& xm, const std::vector<double>& x1) const;

    std::vector<std::unique_ptr<Device>> devices_;
    std::vector<int>                     rows_;     // of each device's terminals and unknowns, one after another; then each net's own
    std::vector<int>                     owner_;    // of each unknown beyond the nets
    std::vector<double>                  least_;    // of each unknown: its absolute tolerance
    std::vector<double>                  ease_;     // and how many times as large as usual the relative one is
    std::vector<char>                    steers_;
    std::vector<int>                     diagonal_;  // slot of each net's own entry
    std::vector<Acting>                  agents_;
    std::vector<double>                  leak_;      // S: from each net to ground
    int                                  nets_ = 0, n_ = 0, locals_ = 0;
    int                                  air_ = 0;  // where the nets' own entries begin in rows_
    bool                                 curved_ = false;

    Lu<double>                lu_;
    Lu<std::complex<double>>  acLu_;
    std::vector<double>       g_, c_, j_, airG_, airC_;  // by slot; the last two: what the air adds to each net
    std::vector<double>       x_, xm_, x1_, xBefore_, r_, rest_, size_, blur_, peak_;  // by unknown
    // By terminal: the currents and charges at the start, in the middle and at the end of a step. (They are kept apart
    // for each terminal: what a big capacitor holds at both its ends then cancels exactly, and drowns nothing.)
    std::vector<double>       f0_, q0_, fm_, qm_, f1_, q1_, star_, amps_;
    double                    t_ = 0.0, h_ = 0.0, next_ = 0.0;
    double                    source_ = 1.0;
    bool                      jump_ = true, limited_ = false, soft_ = false, endless_ = false;  // soft_: the steps grow again from a very short one
    int                       since_ = 0;  // steps since the last jump
    int                       run_ = -1;   // of them so many in a row, from the first, were too abrupt for the trapezoidal rule; -1: that is over
    // What is known of the jumps that each pin of each device makes: the edges of one pin are all alike.
    struct Habit {
        double closest = 0.0;  // s: how short the first step has to be, for a chip that notices it; 0: not known
        int    shy     = 0;    // for so many of them no leap: a chip has noticed something after the first step as well
        int    rough   = 0;    // so many steps after it were too abrupt for the trapezoidal rule, the last time
        std::vector<double> change[2];  // of all unknowns, the last time: in the first step, and in the leap after it
    };
    std::vector<Habit>        habits_;      // 128 for each device, and one for what else there is
    size_t                    jumper_ = 0;  // whose jump it was
    bool                      leap_ = false;  // the next step tries to skip what nobody may notice
    std::string               error_;
    int                       errorNet_ = 0, errorDevice_ = -1, spark_ = 0;
    long long                 steps_ = 0, rounds_ = 0;
};

}  // namespace ckt
