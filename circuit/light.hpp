// =============================================================================
//  circuit/light.hpp  -  the three crystals of an RGB LED, and what an eye makes
//                        of their light
// =============================================================================
#pragma once

#include <algorithm>
#include <string>

namespace ckt {

// The resistance inside an ordinary LED takes no more than half of its voltage: the 4 ohms of a small one, in one for 1 A, would need 4 V.
inline double ledOhms(double volts, double amps, double ohms) { return std::min(ohms, 0.5 * volts / amps); }

// What a maker shows only as curves: Kingbright's WP154A4SUREQBFZGC (voltages, capacitances) and WP154A4SEJ3VBDZGW/CA
// (temperatures). At x times its rated current a crystal's voltage is that of a junction (n = 2) and
//     soft * asinh(x * deep / soft) + kWire * x
// for its contact, a barrier that gives way the more current flows, and for its hair-thin wire. So it is exact to 20 mV from 1 to
// 30 mA. With a plain resistance instead, green would be 40 mV off there, and green and blue some tenths of a volt at 0.1 mA.
struct Crystal {
    const char* name;
    double      soft, deep;  // V
    double      falls;       // V/K: so much less at its rated current for each degree more
    double      farads;      // at 0 V
    double      inner;       // K/W to the housing
    double      fades;       // its light goes with the absolute temperature to the power of minus this
};
constexpr Crystal kCrystals[3] = {{"red", 0.05, 0.005, 2e-3, 4.5e-11, 120.0, 1.4}, {"green", 0.17, 2.1, 3e-3, 4.5e-11, 270.0, 1.25}, {"blue", 0.36, 1.04, 3e-3, 1e-10, 170.0, 0.64}};
constexpr double  kWire        = 0.04;  // V at the rated current: 2 ohms at 20 mA
double            contactVolts(const Crystal& c, double x);

// The colour that the three give together.
struct Mix {
    double      red = 0.0, green = 0.0, blue = 0.0;  // the same colour on a screen: shares of its own three lights, the largest is 1 (all 0: dark)
    double      candela = 0.0;
    std::string name;                                // "bluish white"
};
Mix mixOf(double red, double green, double blue);    // cd of each

}  // namespace ckt
