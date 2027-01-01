// =============================================================================
//  circuit/review.hpp  -  looks a circuit over: what is wrong, why, and a remedy
// =============================================================================
//  review() knows the mistakes that people make most: an LED without a resistor,
//  a chip without a supply, a motor switched off without a diode beside it, 5 V on
//  a pin for 3.3 V. It looks at the drawing and at what the running circuit does.
//  mend() carries a remedy out: it finds room for the new part and wires it, and
//  makes sure that nothing else is connected otherwise than before.
// =============================================================================
#pragma once

#include "live.hpp"

namespace ckt {

struct Finding {
    enum Level { Note, Warning, Problem } level = Warning;
    enum Fix {
        None,
        Series,   // a resistor of 'value' into the wire at the pin
        Each,     // one into the wire at each of these pins; 'key': "R=150 G=100"
        Set,      // the value 'key' of the part 'other' (0: of this one)
        Beside,   // a diode from the pin 'pin' (its anode) to the pin 'pin2'
        Turn,     // the part the other way round
        Ground,   // a ground symbol at the pin
        Pull,     // a resistor of 'value' from the pin to 'pin2' of the same part
        Camera,   // a camera of the kind 'value' at the pin
        Ribbon,   // a wire from the pin to 'pin2' of the part 'other'
        Router,   // a Wi-Fi router somewhere near; 'key': the name of its network and the password
        Text,     // the program or the words of the part 'other' (0: of this one) become 'key'
        Replace   // only a new one for a burnt part: the sheet stays as it is
    };
    int         part = 0;   // its id; 0: this is about the whole circuit
    std::string text;       // what is wrong
    std::string why;        // what comes of it, and what helps
    std::string offer;      // what mend() would do; empty: nothing
    Fix         fix = None;
    int         pin = -1, pin2 = -1, other = 0, line = 0;  // line: of its program
    std::string key;
    double      value = 0.0;
    bool        renew = false;  // and the part needs replacing: Live::replace(part), once the sheet has been mended
};

std::vector<Finding> review(const Live& l);  // the worst first
bool                 mend(Sheet& s, const Finding& f, std::string& error);

}  // namespace ckt
