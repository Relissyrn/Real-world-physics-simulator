// =============================================================================
//  circuit/parts.hpp  -  the parts of the circuit lab and what can be set on them
// =============================================================================
//  A Kind is a sort of part (a resistor, a transistor, a Raspberry Pi): its pins,
//  its values and the real components that it can stand for, each with numbers
//  from its data sheet or its maker's SPICE model. A Part is one of them on the
//  sheet. Places are counted in steps of the grid; one step is 2.54 mm, the
//  distance of the pins of a real chip. x goes to the right and y down.
// =============================================================================
#pragma once

#include "files.hpp"
#include "units.hpp"

#include <string>
#include <utility>
#include <vector>

namespace ckt {

enum class Is {
    Ground, Label, Note, Probe, Voltmeter, Ammeter,
    Resistor, Capacitor, Electrolytic, Inductor, Pot, Switch, Button, Changeover, Transformer, Thermistor, Photoresistor, Fuse, Crystal,
    Battery, Supply, Sine, Generator, CurrentSource, Solar, VoltageGain, CurrentGain,
    Diode, Zener, Led, Rgb,
    Npn, Pnp, Nmos, Pmos,
    OpAmp, Comparator, Timer, Regulator, Not, And, Or, Nand, Nor, Xor, Schmitt, FlipFlop, Bridge, Adc,
    Lamp, Motor, Servo, Relay, Buzzer, Speaker, Ultrasonic,
    Coil, CoilPair, Plates, Wire, Line,
    Pi5, Pi4, PiZero, Pico, PicoW, Uno, Nano, Esp32, EspCam,
    Oled, TextLcd, Climate, Motion, Lux, Clock, Volts16, Power, Dac12, Expander, Servos16, Memory,  // on an I²C bus
    Lcd16, Gps, Damp, Dallas, Tft, Matrix, Banner, Digits8, Digits4, Strip, Ring, Square, SdCard, Pendulum,  // on other wires
    Keypad, Encoder, Joystick, Pir, Remote, Infrared, GearStepper, Uln2003, Stepper, A4988,         // for hands, for people who walk past, for light that says something, for steps
    Camera,                                                                                         // on a ribbon
    Router,                                                                                         // on nothing at all
    kCount
};
constexpr int kKinds = static_cast<int>(Is::kCount);

enum Group { gWiring, gBasic, gSource, gDiode, gTransistor, gChip, gComputer, gDisplay, gModule, gLoad, gField, kGroups };
extern const char* const kGroupNames[kGroups];

enum Scale {
    sLinear, sLog,
    sLogZero,   // a logarithmic slider whose left end is zero: none at all
    sWhole,     // whole numbers
    sChoice     // one of the names in 'choices', counted from 0
};

struct Field {
    const char* key;      // in files
    const char* label;
    const char* unit;
    double      lo, hi, start;
    Scale       scale;
    bool        main;     // shown at once; the others under "All values"
    const char* about;
    const char* choices = nullptr;  // "Red|Green|Blue"
};

struct Model {
    const char* name;
    const char* about;
    std::vector<std::pair<const char*, double>> values;
};

struct Pin {
    const char* name;
    int         x, y;
};

struct Kind {
    Is                 is;
    const char*        key;      // in files
    const char*        name;
    const char*        brief;
    const char*        letter;   // R1, C1, ...
    Group              group;
    std::vector<Pin>   pins;
    float              x0, y0, x1, y1;  // its body, for the mouse and the wires' way around it
    std::vector<Field> fields;
    std::vector<Model> models;   // the first one is what a new part is
    const char*        about;
    int                field(const char* wanted) const;
    int                pin(const char* wanted) const;
};

const Kind& kindOf(Is is);
const Kind* kindNamed(const std::string& key);
// The kinds that somebody may mean who looks for these words, the closest first: by their names, by those of the components, by what they do.
std::vector<Is> findKinds(const std::string& words);

struct Spot {
    int  x = 0, y = 0;
    bool operator==(const Spot& o) const { return x == o.x && y == o.y; }
    bool operator!=(const Spot& o) const { return !(*this == o); }
    bool operator<(const Spot& o) const { return y != o.y ? y < o.y : x < o.x; }
};

// What the scope draws of a part.
enum Trace { kTraceVolts = 1, kTraceAmps = 2, kTraceWatts = 4 };

struct Part {
    int                 id = 0;
    Is                  is = Is::Resistor;
    std::string         name;       // R1
    Spot                at;
    int                 turn = 0;   // quarter turns to the right
    bool                flip = false;  // mirrored left to right before it is turned
    std::vector<double> v;          // the values, in the order of the kind's fields
    std::string         model;      // the component that it stands for; empty: set by hand
    std::string         text;       // a label's or note's words, a computer's program, a router's name and password
    Files               files;      // what else is on a computer
    int                 trace = 0;  // what the scope draws of it
    bool                pressed = false;  // a push button: held down now

    const Kind& kind() const { return kindOf(is); }
    double      get(const char* key) const;
    bool        put(const char* key, double value);
    Spot        pin(int i) const;           // where it is on the sheet
    Spot        place(int x, int y) const;  // from the part's own coordinates
};

Part makePart(Is is, Spot at = {});
bool applyModel(Part& p, const std::string& name);  // the values of a real component
bool isBoard(Is is);
inline bool isEsp(Is is) { return is == Is::Esp32 || is == Is::EspCam; }
inline bool isPico(Is is) { return is == Is::Pico || is == Is::PicoW; }
bool isModule(Is is);  // a display, a sensor or the like that a computer talks to
bool onTwoWires(Is is);  // such a one on an I²C bus
bool isControl(Is is);   // from the keypad to the stepper motors and their drivers
constexpr double kReach = 9.5;                      // a double pendulum: both its arms together, in steps of the grid
constexpr double kMotorEnd = 180.0;                 // °C: there its motors burn out
double nearestE24(double value);                    // the closest value that resistors are sold with
double stepE24(double value, int by);               // so many of those values further on

}  // namespace ckt
