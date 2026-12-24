// =============================================================================
//  circuit/analysis.hpp  -  what a laboratory measures besides the scope's picture
// =============================================================================
//    bode()      how the traces follow a source at every frequency: size and phase
//    sweep()     the traces at rest while one value is turned from end to end: the
//                characteristic of a diode, the gain of a divider, a thermometer
//    noise()     what the warmth of resistors and the grains of the currents add up
//                to at a trace, and which parts they come from
//    spectrum()  which frequencies are in what the scope shows
//  The first three run on a circuit of their own, settled, beside the live one.
// =============================================================================
#pragma once

#include "live.hpp"

namespace ckt {

struct Curve {
    int                 place = 0;  // of the trace (its colour)
    std::string         name;
    const char*         unit = "";
    std::vector<double> y, y2;      // y2: bode(): the phase in degrees
};
struct Chart {
    std::string         error;      // why there is nothing to show
    std::string         label;      // of the x axis: "R1, Resistance"
    const char*         unit = "Hz";
    bool                log = true; // the x axis
    std::vector<double> x;
    std::vector<Curve>  curves;
};

// 'source': the id of the part that gives the signal, 0: the first that can. y in dB, relative to the source.
Chart bode(const Sheet& s, int source, double from, double to, int points);
// The part that bode() takes when none is asked for, or 0.
int   signalOf(const Sheet& s);

// Turns the value 'field' of the part 'id'; id 0: the temperature of the air.
Chart sweep(const Sheet& s, int id, int field, double from, double to, bool log, int points);

// Noise at the trace that shows the voltage of the part 'id', or, with id 0, at the one that has the most of it: V/√Hz
// against the frequency.
struct Share {
    int    part = 0;    // its id
    double part2 = 0.0; // of the squared noise, 0 to 1
};
Chart noise(const Sheet& s, int id, double from, double to, int points, double& total, std::vector<Share>& shares);  // total: V RMS over that band

// Amplitudes of what the record holds from t0 to t1 (the peak of a sine).
Chart spectrum(const Record& r, const std::vector<Channel>& channels, double t0, double t1);
// The strongest frequency of a curve from spectrum(), its amplitude, and the share of its harmonics (distortion).
bool  strongest(const Chart& c, size_t curve, double& hertz, double& amplitude, double& distortion);

}  // namespace ckt
