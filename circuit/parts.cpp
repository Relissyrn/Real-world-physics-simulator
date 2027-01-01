// =============================================================================
//  circuit/parts.cpp  -  the catalogue of the circuit lab (see parts.hpp)
// =============================================================================
//  Where the numbers come from: the makers' data sheets. circuit_tests.cpp ("makers") measures the parts the way these
//  sheets do and compares the results with their limits and typical values.
//    diodes        Vishay 1N4148, 1N4007, 1N5408, UF4007, 1N5819, BAT85S, BZX55, 1N4728A to 1N4761A
//    RGB LEDs      Young Sun YSL-R596CR4G3B5W (SparkFun COM-09264), YSL-R596CR3G4B5C and YSL-R596AR3G4B5C; Adafruit 302;
//                  Kingbright WP154A4SUREQBFZGC and WP154A4SEJ3VBDZGW/CA (see light.hpp)
//    transistors   Fairchild's SPICE models (2N3904, 2N3906, 2N2222A) and Philips' (BC547B, BC557B), changed where they do
//                  not agree with the data sheets: onsemi 2N3906, PZT2222A, BC547B, BC557B, BD139, BD140, TIP31C, TIP32C,
//                  2N7000; National 2N3904; Diodes Inc. BS250P
//    MOSFETs       threshold, gain and series resistance fitted to the on-resistances of Infineon's IRLZ44N, IRF540N and
//                  IRF9540N, and Alpha & Omega's AO3400A and AO3401A; their capacitances likewise
//    chips         Texas Instruments LM358, TL072, NE5532, LM741, LM393, NE555, TLC555, uA7805, uA7812, LM317, LP2950, LM1117
//                  (for the AMS1117), DRV8833, L293D, SN74HC04, SN74HC14, SN74LVC1G04, CD4011B; Microchip MCP6002, MCP3008;
//                  STMicroelectronics L298; Toshiba TB6612FNG
//    motors, relay, servos   Mabuchi FA-130RA-2270, Songle SRD, TowerPro SG90 and MG996R
//    cables        RG-58, RG-59, category 5
//  What a maker does not publish is set to a value that is typical of such a part, and can be changed like the rest.
// =============================================================================
#include "parts.hpp"
#include "boards.hpp"
#include "modules.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ckt {

const char* const kGroupNames[kGroups] = {"Wiring", "Basics", "Sources", "Diodes", "Transistors", "Chips", "Computers", "Displays", "Modules", "Loads", "Fields"};

namespace {

const std::vector<Pin> kAcross = {{"1", -2, 0}, {"2", 2, 0}};    // a part with two ends
const std::vector<Pin> kUpright = {{"+", 0, -2}, {"-", 0, 2}};   // a source: plus at the top

std::vector<Field> transistorFields(double amps, double volts, double watts) {
    return {
        {"beta", "Current gain, at most", "", 5.0, 2000.0, 300.0, sLog, true, "How many times the base's current flows through the collector. It is less at small currents, and at large ones."},
        {"amps", "Current, at most", "A", 0.01, 50.0, amps, sLog, true, "The rating. It is not simulated: the check of the circuit warns above it."},
        {"volts", "Voltage C\xE2\x80\x93" "E, at most", "V", 5.0, 1000.0, volts, sLog, true, "Above it the transistor breaks through."},
        {"ebo", "Voltage E\xE2\x80\x93" "B, at most", "V", 1.0, 100.0, 5.0, sLog, false, "The base against the emitter, the wrong way round. A little above it this junction conducts backwards, as a Zener diode does."},
        {"rise", "Cooling", "K/W", 1.0, 500.0, 200.0, sLog, true, "How much hotter than the air it gets for each watt. A heat sink makes this smaller."},
        {"is", "Saturation current", "A", 1e-18, 1e-8, 1e-14, sLog, false, "Sets the voltage at the base: smaller, and it takes more."},
        {"early", "Early voltage", "V", 5.0, 500.0, 75.0, sLog, false, "The collector current still grows a little with its voltage: this is where the lines meet."},
        {"knee", "High-current knee", "A", 1e-3, 50.0, 0.07, sLog, false, "Above this current the gain drops."},
        {"leak", "Base leakage", "A", 0.0, 1e-9, 0.0, sLogZero, false, "Takes gain away at small currents."},
        {"slope", "Its emission coefficient", "", 1.0, 3.0, 1.5, sLinear, false, "How steeply the base leakage rises with the voltage."},
        {"back", "Gain when reversed", "", 0.05, 100.0, 1.0, sLog, false, "The gain with collector and emitter changed over."},
        {"rb", "Base resistance", kOhm, 0.0, 200.0, 10.0, sLogZero, false, "In series with the base, inside."},
        {"rc", "Collector resistance", kOhm, 0.0, 20.0, 1.0, sLogZero, false, "In series with the collector, inside."},
        {"re", "Emitter resistance", kOhm, 0.0, 5.0, 0.0, sLogZero, false, "In series with the emitter, inside."},
        {"cbe", "B\xE2\x80\x93" "E capacitance", "F", 0.0, 1e-8, 4.5e-12, sLogZero, false, "Of the junction, at 0 V."},
        {"cbc", "B\xE2\x80\x93" "C capacitance", "F", 0.0, 1e-8, 3.6e-12, sLogZero, false, "Of the junction, at 0 V. An amplifier multiplies it by its gain (Miller)."},
        {"transit", "Transit time", "s", 0.0, 1e-5, 3e-10, sLogZero, false, "How long the charge takes through the base: sets the highest frequency."},
        {"recover", "Storage time", "s", 0.0, 1e-4, 2.4e-7, sLogZero, false, "How long a saturated transistor takes to let go."},
        {"heat", "Rated power", "W", 0.05, 300.0, watts, sLog, false, "The rating, for the check of the circuit."},
    };
}

std::vector<Field> mosfetFields(double threshold) {
    return {
        {"threshold", "Gate threshold", "V", 0.3, 8.0, threshold, sLinear, true, "The voltage between gate and source at which it begins to conduct."},
        {"gain", "Gain factor", "A/V\xC2\xB2", 1e-3, 500.0, 10.0, sLog, true, "Current = gain / 2 \xC3\x97 (gate voltage above the threshold) squared."},
        {"ohms", "Series resistance", kOhm, 1e-4, 50.0, 0.015, sLog, true, "What is left of its resistance when the gate is driven hard."},
        {"amps", "Current, at most", "A", 0.01, 300.0, 30.0, sLog, true, "The rating. It is not simulated: the check of the circuit warns above it."},
        {"volts", "Voltage D\xE2\x80\x93S, at most", "V", 5.0, 1500.0, 55.0, sLog, true, "Above it the body diode breaks through (avalanche)."},
        {"rise", "Cooling", "K/W", 0.5, 500.0, 62.0, sLog, true, "How much hotter than the air it gets for each watt. A heat sink makes this smaller."},
        {"gate", "Gate voltage, at most", "V", 5.0, 40.0, 16.0, sLinear, false, "Above it the thin insulation of the gate is destroyed."},
        {"lambda", "Channel shortening", "1/V", 0.0, 0.2, 0.01, sLogZero, false, "The current still grows by this share for each volt at the drain."},
        {"cgs", "G\xE2\x80\x93S capacitance", "F", 0.0, 1e-7, 1.5e-9, sLogZero, false, "Has to be charged to switch it on."},
        {"cgd", "G\xE2\x80\x93" "D capacitance", "F", 0.0, 1e-7, 1e-9, sLogZero, false, "At 0 V. It shrinks as the drain's voltage rises, and holds the gate still while it switches (Miller plateau)."},
        {"cds", "D\xE2\x80\x93S capacitance", "F", 0.0, 1e-7, 6e-10, sLogZero, false, "Of the body diode, at 0 V."},
        {"rg", "Gate resistance", kOhm, 0.0, 100.0, 2.0, sLogZero, false, "In series with the gate, inside."},
        {"is", "Body diode's leakage", "A", 1e-16, 1e-8, 1e-11, sLog, false, "The diode from source to drain that every MOSFET has inside."},
        {"heat", "Rated power", "W", 0.05, 500.0, 60.0, sLog, false, "The rating, for the check of the circuit."},
    };
}

std::vector<Field> gateFields() {
    return {
        {"volts", "Supply", "V", 1.8, 15.0, 5.0, sLinear, true, "What the gate runs on. Its supply is inside: no pins for it."},
        {"delay", "Delay", "s", 5e-10, 1e-5, 9e-9, sLog, true, "From the inputs to the output."},
        {"ohms", "Output resistance", kOhm, 5.0, 2000.0, 50.0, sLog, true, "Of the transistor that pulls the output up or down."},
        {"farads", "Input capacitance", "F", 0.0, 1e-10, 3.5e-12, sLogZero, false, "Of each input."},
    };
}
const std::vector<Model> kGateModels = {
    {"74HC", "CMOS logic, 2 to 6 V", {{"volts", 5.0}, {"delay", 9e-9}, {"ohms", 50.0}, {"farads", 3.5e-12}}},
    {"74LVC", "fast 3.3 V logic", {{"volts", 3.3}, {"delay", 2.5e-9}, {"ohms", 18.0}, {"farads", 4e-12}}},
    {"CD4000", "slow CMOS logic, 3 to 15 V", {{"volts", 12.0}, {"delay", 5.5e-8}, {"ohms", 200.0}, {"farads", 5e-12}}},
};

std::vector<Kind> makeCatalogue() {
    std::vector<Kind> k;
    // ---- Wiring ------------------------------------------------------------------------------------------------
    k.push_back({Is::Ground, "ground", "Ground", "0 V", "GND", gWiring, {{"0 V", 0, 0}}, -0.9f, -0.1f, 0.9f, 1.4f, {}, {},
                 "The point that all voltages are measured from. Everything with this sign is connected. A circuit needs one."});
    k.push_back({Is::Label, "label", "Net label", "joins by name", "N", gWiring, {{"", 0, 0}}, 0.0f, -0.5f, 3.0f, 0.5f, {}, {},
                 "All labels with the same name are connected, with no wire drawn: +5V, OUT, CLOCK."});
    k.push_back({Is::Probe, "probe", "Probe", "to the scope", "P", gWiring, {{"", 0, 0}}, -0.4f, -2.2f, 1.6f, 0.1f, {}, {},
                 "Shows the voltage of a wire, against ground, on the scope. It draws no current."});
    k.push_back({Is::Voltmeter, "voltmeter", "Voltmeter", "10 M\xCE\xA9 input", "VM", gWiring, kUpright, -1.0f, -1.0f, 1.0f, 1.0f,
                 {{"ohms", "Input resistance", kOhm, 1e4, 1e12, 1e7, sLog, true, "A real one draws a little current. A digital multimeter has 10 M\xCE\xA9."}}, {},
                 "Measures between any two points, and loads them only with its input resistance."});
    k.push_back({Is::Ammeter, "ammeter", "Ammeter", "in the current's way", "AM", gWiring, kAcross, -1.0f, -1.0f, 1.0f, 1.0f,
                 {{"ohms", "Shunt", kOhm, 1e-4, 100.0, 0.01, sLog, true, "It measures the current by the voltage over this small resistor."}}, {},
                 "Measures the current through it. Put into a wire, never across a source: that is a short circuit."});
    k.push_back({Is::Note, "note", "Note", "words on the sheet", "T", gWiring, {}, 0.0f, -0.7f, 6.0f, 0.7f, {}, {}, "Words on the sheet. It has no effect."});

    // ---- Basics ------------------------------------------------------------------------------------------------
    k.push_back({Is::Resistor, "resistor", "Resistor", "Ohm's law", "R", gBasic, kAcross, -1.3f, -0.55f, 1.3f, 0.55f,
                 {{"ohms", "Resistance", kOhm, 0.1, 1e7, 1000.0, sLog, true, "U = R \xC3\x97 I. The slider stops at the values that are sold (E24); type any other."},
                  {"watts", "Rated power", "W", 0.05, 50.0, 0.25, sLog, true, "What it can turn into heat for good, up to 70 \xC2\xB0" "C around it. With much more it burns."},
                  {"tol", "Tolerance", "%", 0.0, 20.0, 5.0, sLinear, false, "How far a real one may be off. Used when the circuit is run with real tolerances."},
                  {"tempco", "Temperature coefficient", "ppm/K", -2000.0, 5000.0, -300.0, sLinear, false, "How much its resistance changes as it warms up."}},
                 {{"1/4 W carbon film", "the common one, 5 %", {{"watts", 0.25}, {"tol", 5.0}, {"tempco", -300.0}}},
                  {"1/4 W metal film", "1 %, steady when warm", {{"watts", 0.25}, {"tol", 1.0}, {"tempco", 50.0}}},
                  {"1 W metal oxide", "5 %", {{"watts", 1.0}, {"tol", 5.0}, {"tempco", 200.0}}},
                  {"5 W wirewound", "in cement", {{"watts", 5.0}, {"tol", 5.0}, {"tempco", 100.0}}},
                  {"25 W aluminium case", "for a heat sink", {{"watts", 25.0}, {"tol", 1.0}, {"tempco", 50.0}}}},
                 "Lets through a current in proportion to the voltage (Ohm) and turns U \xC3\x97 I into heat (Joule)."});
    k.push_back({Is::Capacitor, "capacitor", "Capacitor", "ceramic or film", "C", gBasic, kAcross, -0.6f, -0.95f, 0.6f, 0.95f,
                 {{"farads", "Capacitance", "F", 1e-12, 1e-3, 1e-7, sLog, true, "Q = C \xC3\x97 U: the charge that it holds for each volt."},
                  {"volts", "Rated voltage", "V", 4.0, 2000.0, 50.0, sLog, true, "Above it the insulation can break through."},
                  {"start", "Charged at the start", "V", -400.0, 400.0, 0.0, sLinear, false, "Its voltage as the circuit is switched on, its left end against the right."},
                  {"esr", "Series resistance", kOhm, 0.0, 100.0, 0.02, sLogZero, false, "Of its leads and plates: it warms the capacitor and limits the rush of current."},
                  {"esl", "Series inductance", "H", 0.0, 1e-6, 0.0, sLogZero, false, "Of its leads: above its own resonance a capacitor is a coil."},
                  {"holds", "Self-discharge time", "s", 1.0, 1e7, 2000.0, sLog, false, "After this time it has lost 63 % of its charge by itself: its insulation resistance times its capacitance. Data sheets give it so (in \xCE\xA9 F)."},
                  {"tol", "Tolerance", "%", 0.0, 80.0, 10.0, sLinear, false, "How far a real one may be off. Used when the circuit is run with real tolerances."}},
                 {{"Ceramic X7R", "50 V, 10 %", {{"volts", 50.0}, {"esr", 0.02}, {"esl", 0.0}, {"holds", 2000.0}, {"tol", 10.0}}},
                  {"Ceramic X7R with its leads", "with 1 nH: resonates", {{"volts", 50.0}, {"esr", 0.02}, {"esl", 1e-9}, {"holds", 2000.0}, {"tol", 10.0}}},
                  {"Ceramic C0G", "small and exact, 5 %", {{"volts", 100.0}, {"esr", 0.05}, {"esl", 0.0}, {"holds", 1e4}, {"tol", 5.0}}},
                  {"Film", "250 V, 5 %", {{"volts", 250.0}, {"esr", 0.01}, {"esl", 0.0}, {"holds", 5e4}, {"tol", 5.0}}}},
                 "Holds charge in the electric field between two plates. Its current is the rate at which its voltage changes: I = C dU/dt."});
    k.push_back({Is::Electrolytic, "electrolytic", "Electrolytic", "large, with a + end", "C", gBasic, {{"+", -2, 0}, {"-", 2, 0}}, -0.7f, -0.95f, 0.6f, 0.95f,
                 {{"farads", "Capacitance", "F", 1e-7, 10.0, 1e-4, sLog, true, "Q = C \xC3\x97 U: the charge that it holds for each volt."},
                  {"volts", "Rated voltage", "V", 2.5, 500.0, 25.0, sLog, true, "Above it the thin oxide layer breaks through."},
                  {"start", "Charged at the start", "V", 0.0, 400.0, 0.0, sLinear, false, "Its voltage as the circuit is switched on."},
                  {"esr", "Series resistance", kOhm, 0.0, 100.0, 0.3, sLogZero, false, "Of its electrolyte: a ripple current warms it up there."},
                  {"esl", "Series inductance", "H", 0.0, 1e-6, 0.0, sLogZero, false, "Of its leads and foil."},
                  {"holds", "Self-discharge time", "s", 1.0, 1e7, 300.0, sLog, false, "After this time it has lost 63 % of its charge through its own oxide layer. Data sheets allow a leak of 0.01 C U for each second, which is 100 s; most do better."},
                  {"tol", "Tolerance", "%", 0.0, 80.0, 20.0, sLinear, false, "How far a real one may be off. Used when the circuit is run with real tolerances."}},
                 {{"Aluminium, 25 V", "0.3 \xCE\xA9 in series", {{"volts", 25.0}, {"esr", 0.3}, {"holds", 300.0}, {"tol", 20.0}}},
                  {"Low ESR, 25 V", "for switching supplies", {{"volts", 25.0}, {"esr", 0.03}, {"holds", 300.0}, {"tol", 20.0}}},
                  {"Aluminium, 400 V", "for mains rectifiers", {{"volts", 400.0}, {"esr", 1.0}, {"holds", 300.0}, {"tol", 20.0}}},
                  {"Tantalum, 16 V", "small", {{"volts", 16.0}, {"esr", 0.5}, {"holds", 500.0}, {"tol", 10.0}}},
                  {"Supercapacitor, 5.5 V", "of about a farad", {{"farads", 1.0}, {"volts", 5.5}, {"esr", 20.0}, {"holds", 5e5}, {"tol", 30.0}}}},
                 "A capacitor whose insulation is an oxide layer: thin, so it holds much. The other way around the layer dissolves: it conducts, gets hot and bursts."});
    k.push_back({Is::Inductor, "inductor", "Inductor", "a coil on a core", "L", gBasic, kAcross, -1.4f, -0.6f, 1.4f, 0.5f,
                 {{"henries", "Inductance", "H", 1e-8, 100.0, 1e-3, sLog, true, "U = L dI/dt: the voltage that it takes to change its current."},
                  {"ohms", "Wire resistance", kOhm, 0.0, 1e4, 0.5, sLogZero, true, "Of its copper."},
                  {"sat", "Saturation current", "A", 0.0, 100.0, 0.0, sLogZero, true, "Where its core is full and its inductance has dropped to half. 0: an ideal core."},
                  {"start", "Current at the start", "A", -100.0, 100.0, 0.0, sLinear, false, "As the circuit is switched on, from the left to the right."},
                  {"farads", "Winding capacitance", "F", 0.0, 1e-8, 0.0, sLogZero, false, "Between its turns: above its own resonance a coil is a capacitor."},
                  {"core", "Core losses, as a resistor", kOhm, 0.0, 1e9, 1e6, sLogZero, false, "In parallel with the coil. They end the ringing after a transistor has switched it off. 0: none."},
                  {"tol", "Tolerance", "%", 0.0, 50.0, 10.0, sLinear, false, "How far a real one may be off. Used when the circuit is run with real tolerances."}},
                 {{"Any coil", "with an ideal core", {{"sat", 0.0}}},
                  {"Power inductor 10 \xC2\xB5H", "3 A, shielded", {{"henries", 1e-5}, {"ohms", 0.03}, {"sat", 3.5}, {"farads", 5e-12}, {"core", 2e4}, {"tol", 20.0}}},
                  {"Power inductor 100 \xC2\xB5H", "1.2 A, shielded", {{"henries", 1e-4}, {"ohms", 0.18}, {"sat", 1.5}, {"farads", 2e-11}, {"core", 3e4}, {"tol", 20.0}}},
                  {"Choke 1 mH", "0.3 A", {{"henries", 1e-3}, {"ohms", 2.0}, {"sat", 0.4}, {"farads", 3e-11}, {"core", 1e5}, {"tol", 10.0}}},
                  {"Mains choke 100 mH", "on an iron core", {{"henries", 0.1}, {"ohms", 5.0}, {"sat", 1.0}, {"farads", 1e-10}, {"core", 2e5}, {"tol", 10.0}}}},
                 "Holds energy in the magnetic field of its current, and does not let the current jump (Faraday, Lenz)."});
    k.push_back({Is::Pot, "potentiometer", "Potentiometer", "a resistor with a tap", "RV", gBasic, {{"1", -2, 0}, {"2", 2, 0}, {"wiper", 0, -2}}, -1.3f, -1.0f, 1.3f, 0.55f,
                 {{"turn", "Position", "%", 0.0, 100.0, 50.0, sLinear, true, "Where the wiper is, from the left end. With Shift, the wheel over the part turns it."},
                  {"ohms", "Resistance, end to end", kOhm, 10.0, 1e7, 1e4, sLog, true, "Of the whole track."},
                  {"law", "Track", "", 0.0, 1.0, 0.0, sChoice, false, "Logarithmic ones are for volume controls.", "Linear|Logarithmic"},
                  {"watts", "Rated power", "W", 0.05, 5.0, 0.2, sLog, false, "Of the whole track."}}, {},
                 "A voltage divider with a knob, or an adjustable resistor when one end is left open."});
    k.push_back({Is::Switch, "switch", "Switch", "click it to switch", "S", gBasic, kAcross, -1.3f, -1.0f, 1.3f, 0.4f,
                 {{"on", "Switch", "", 0.0, 1.0, 0.0, sChoice, true, "Click the switch on the sheet to flip it, also while the circuit runs.", "Open|Closed"},
                  {"ohms", "Contact resistance", kOhm, 1e-3, 100.0, 0.02, sLog, false, "When it is closed."},
                  {"bounce", "Bounce", "s", 0.0, 0.02, 0.0, sLogZero, false, "Real contacts bounce for some milliseconds before they rest: a computer counts several presses."}}, {},
                 "Opens and closes the circuit."});
    k.push_back({Is::Button, "button", "Push button", "hold it with the mouse", "S", gBasic, kAcross, -1.3f, -1.1f, 1.3f, 0.4f,
                 {{"ohms", "Contact resistance", kOhm, 1e-3, 100.0, 0.05, sLog, false, "When it is pressed."},
                  {"kind", "At rest", "", 0.0, 1.0, 0.0, sChoice, true, "What it is when nobody presses it.", "Open|Closed"},
                  {"bounce", "Bounce", "s", 0.0, 0.02, 0.0, sLogZero, true, "Real contacts bounce for some milliseconds before they rest: a computer counts several presses."}}, {},
                 "Conducts while it is pressed. Hold it down with the mouse while the circuit runs."});
    k.push_back({Is::Changeover, "changeover", "Changeover switch", "one or the other", "S", gBasic, {{"common", -2, 0}, {"a", 2, -1}, {"b", 2, 1}}, -1.3f, -1.3f, 1.3f, 1.3f,
                 {{"on", "Position", "", 0.0, 1.0, 0.0, sChoice, true, "Click the switch on the sheet to flip it.", "Upper|Lower"},
                  {"ohms", "Contact resistance", kOhm, 1e-3, 100.0, 0.02, sLog, false, "When it is closed."}}, {},
                 "Connects its left end to the upper or the lower one."});
    k.push_back({Is::Transformer, "transformer", "Transformer", "two coils, one core", "TR", gBasic, {{"1a", -2, -2}, {"1b", -2, 2}, {"2a", 2, -2}, {"2b", 2, 2}}, -1.5f, -2.0f, 1.5f, 2.0f,
                 {{"ratio", "Turns ratio, 1 : 2", ": 1", 0.01, 200.0, 10.0, sLog, true, "Turns on the left for each turn on the right: 10 makes a tenth of the voltage."},
                  {"henries", "Primary inductance", "H", 1e-6, 1000.0, 10.0, sLog, true, "Of the left coil with the right one open. It draws the magnetising current."},
                  {"k", "Coupling", "", 0.0, 1.0, 0.998, sLinear, true, "The share of the one coil's flux that goes through the other as well."},
                  {"ohms1", "Primary resistance", kOhm, 0.0, 1e4, 10.0, sLogZero, false, "Of the left coil's wire."},
                  {"ohms2", "Secondary resistance", kOhm, 0.0, 1e4, 0.1, sLogZero, false, "Of the right coil's wire."},
                  {"sat", "Saturation current", "A", 0.0, 100.0, 0.0, sLogZero, false, "Magnetising current in the left coil at which the iron is full. 0: an ideal core."}},
                 {{"Any transformer", "ideal iron", {{"sat", 0.0}}},
                  {"Mains 230 V to 12 V, 10 VA", "for a power supply", {{"ratio", 17.0}, {"henries", 30.0}, {"k", 0.997}, {"ohms1", 250.0}, {"ohms2", 1.2}, {"sat", 0.06}}},
                  {"Mains 120 V to 12 V, 10 VA", "for a power supply", {{"ratio", 8.9}, {"henries", 8.0}, {"k", 0.997}, {"ohms1", 70.0}, {"ohms2", 1.2}, {"sat", 0.12}}},
                  {"Pulse transformer 1 : 1", "on a ferrite ring", {{"ratio", 1.0}, {"henries", 1e-3}, {"k", 0.995}, {"ohms1", 0.2}, {"ohms2", 0.2}, {"sat", 0.0}}}},
                 "The changing field of the one coil makes a voltage in the other (Faraday). It passes no direct current."});
    k.push_back({Is::Thermistor, "thermistor", "Thermistor", "measures temperature", "RT", gBasic, kAcross, -1.3f, -0.9f, 1.3f, 0.9f,
                 {{"celsius", "Temperature around it", kCelsius, -40.0, 150.0, 25.0, sLinear, true, "With Shift, the wheel over the part changes it, also while the circuit runs."},
                  {"ohms", "Resistance at 25 \xC2\xB0" "C", kOhm, 100.0, 1e6, 1e4, sLog, true, "The usual one has 10 k\xCE\xA9."},
                  {"beta", "Beta", "K", 2000.0, 5000.0, 3950.0, sLinear, false, "How steeply the resistance falls: R = R25 exp(B (1/T - 1/T25))."}}, {},
                 "A resistor that conducts better the warmer it is (NTC)."});
    k.push_back({Is::Photoresistor, "photoresistor", "Light sensor", "LDR, GL5528", "RL", gBasic, kAcross, -1.3f, -0.9f, 1.3f, 0.9f,
                 {{"lux", "Light", "lx", 0.1, 1e5, 300.0, sLog, true, "Night 0.1, a room 300, an overcast day 10 000 lux. With Shift, the wheel over the part changes it."},
                  {"ohms", "Resistance at 10 lx", kOhm, 1e3, 1e6, 15000.0, sLog, false, "In dim light."},
                  {"gamma", "Gamma", "", 0.3, 1.2, 0.7, sLinear, false, "How steeply the resistance falls with the light."}}, {},
                 "A resistor that conducts better the more light falls on it."});
    k.push_back({Is::Fuse, "fuse", "Fuse", "melts when overloaded", "F", gBasic, kAcross, -1.3f, -0.45f, 1.3f, 0.45f,
                 {{"amps", "Rated current", "A", 0.02, 50.0, 1.0, sLog, true, "It carries this for good, and melts at about half as much again."},
                  {"speed", "Time constant", "s", 1e-3, 20.0, 0.1, sLog, true, "A fast one 0.1 s, a slow one some seconds: it lets short rushes pass."}}, {},
                 "A thin wire that melts before anything worse happens."});
    k.push_back({Is::Crystal, "crystal", "Crystal", "swings at one frequency", "Q", gBasic, kAcross, -0.8f, -0.9f, 0.8f, 0.9f,
                 {{"hertz", "Frequency", "Hz", 1e4, 1e8, 32768.0, sLog, true, "Of its own oscillation (series resonance)."},
                  {"q", "Quality", "", 1e3, 1e6, 5e4, sLog, false, "How many swings, about, until they have died away."},
                  {"motional", "Motional capacitance", "F", 1e-16, 1e-12, 3e-15, sLog, false, "How strongly the crystal's bending couples to the plates."},
                  {"farads", "Plate capacitance", "F", 1e-13, 1e-10, 1.5e-12, sLog, false, "Between the plates and its case."}},
                 {{"32.768 kHz watch crystal", "", {{"hertz", 32768.0}, {"q", 5e4}, {"motional", 3e-15}, {"farads", 1.5e-12}}},
                  {"8 MHz", "for a microcontroller", {{"hertz", 8e6}, {"q", 5e4}, {"motional", 2e-14}, {"farads", 5e-12}}},
                  {"16 MHz", "for a microcontroller", {{"hertz", 1.6e7}, {"q", 5e4}, {"motional", 2e-14}, {"farads", 5e-12}}}},
                 "Quartz that bends under a voltage and makes one when bent (piezoelectric): a resonator far sharper than a coil and a capacitor."});

    // ---- Sources -----------------------------------------------------------------------------------------------
    k.push_back({Is::Battery, "battery", "Battery", "runs down as it is used", "BT", gSource, kUpright, -1.1f, -1.0f, 1.1f, 1.0f,
                 {{"volts", "Voltage, full", "V", 1.0, 400.0, 9.0, sLog, true, "With nothing connected. It falls as the battery empties."},
                  {"ohms", "Internal resistance", kOhm, 1e-3, 100.0, 1.7, sLog, true, "Why the voltage drops under load, and why a short circuit has a limit."},
                  {"amphours", "Capacity", "Ah", 1e-3, 200.0, 0.55, sLog, true, "How long it lasts: 1 Ah is one ampere for an hour."},
                  {"charge", "Charged", "%", 0.0, 100.0, 100.0, sLinear, false, "As the circuit is switched on."}},
                 {{"9 V block, alkaline", "550 mAh", {{"volts", 9.0}, {"ohms", 1.7}, {"amphours", 0.55}}},
                  {"AA cell, alkaline", "1.5 V, 2.5 Ah", {{"volts", 1.5}, {"ohms", 0.15}, {"amphours", 2.5}}},
                  {"2 AA cells", "3 V", {{"volts", 3.0}, {"ohms", 0.3}, {"amphours", 2.5}}},
                  {"4 AA cells", "6 V", {{"volts", 6.0}, {"ohms", 0.6}, {"amphours", 2.5}}},
                  {"Coin cell CR2032", "3 V, 225 mAh", {{"volts", 3.0}, {"ohms", 15.0}, {"amphours", 0.225}}},
                  {"Lithium cell 18650", "3.7 V, 3 Ah", {{"volts", 3.7}, {"ohms", 0.04}, {"amphours", 3.0}}},
                  {"Lithium pack, 2 cells", "7.4 V, 2.2 Ah", {{"volts", 7.4}, {"ohms", 0.02}, {"amphours", 2.2}}},
                  {"Car battery", "12 V, 50 Ah", {{"volts", 12.6}, {"ohms", 0.006}, {"amphours", 50.0}}}},
                 "A chemical source: a voltage behind an internal resistance."});
    k.push_back({Is::Supply, "supply", "Bench supply", "voltage and current limit", "V", gSource, kUpright, -1.1f, -1.1f, 1.1f, 1.1f,
                 {{"volts", "Voltage", "V", -60.0, 60.0, 5.0, sLinear, true, "What it holds, as long as the current stays below its limit."},
                  {"amps", "Current limit", "A", 1e-3, 100.0, 1.0, sLog, true, "At this current it lets the voltage drop instead: what a careful person sets first."},
                  {"ohms", "Internal resistance", kOhm, 1e-3, 100.0, 0.01, sLog, false, "How far its voltage gives way under load."}}, {},
                 "A direct voltage that holds until its current limit is reached."});
    k.push_back({Is::Sine, "sine", "AC source", "a sine wave", "V", gSource, kUpright, -1.1f, -1.1f, 1.1f, 1.1f,
                 {{"volts", "Amplitude", "V", 1e-3, 1000.0, 5.0, sLog, true, "From the middle to the peak. The effective value (RMS) is 0.707 of it."},
                  {"hertz", "Frequency", "Hz", 0.1, 1e8, 1000.0, sLog, true, ""},
                  {"offset", "Offset", "V", -50.0, 50.0, 0.0, sLinear, false, "A direct voltage added to it."},
                  {"phase", "Phase", kDegree, -180.0, 180.0, 0.0, sLinear, false, "Where in its swing it starts."},
                  {"ohms", "Internal resistance", kOhm, 1e-3, 1e4, 0.01, sLog, false, "A signal generator has 50 \xCE\xA9."}},
                 {{"Signal, 1 kHz", "5 V", {{"volts", 5.0}, {"hertz", 1000.0}, {"ohms", 0.01}}},
                  {"Mains 230 V, 50 Hz", "Dangerous in reality.", {{"volts", 325.27}, {"hertz", 50.0}, {"ohms", 0.4}}},
                  {"Mains 120 V, 60 Hz", "Dangerous in reality.", {{"volts", 169.7}, {"hertz", 60.0}, {"ohms", 0.2}}},
                  {"Radio, 100 MHz", "1 V from 50 \xCE\xA9", {{"volts", 1.0}, {"hertz", 1e8}, {"ohms", 50.0}}}},
                 "An alternating voltage. The frequency sweep uses it as its input."});
    k.push_back({Is::Generator, "generator", "Function generator", "square, triangle, pulse", "V", gSource, kUpright, -1.1f, -1.1f, 1.1f, 1.1f,
                 {{"shape", "Shape", "", 0.0, 4.0, 0.0, sChoice, true, "", "Square|Triangle|Sawtooth|Sine|One pulse"},
                  {"low", "Low", "V", -50.0, 50.0, 0.0, sLinear, true, "The lower voltage."},
                  {"high", "High", "V", -50.0, 50.0, 5.0, sLinear, true, "The upper voltage."},
                  {"hertz", "Frequency", "Hz", 0.01, 1e8, 1000.0, sLog, true, "Times a second. One pulse lasts for the high part of this."},
                  {"duty", "High for", "%", 0.0, 100.0, 50.0, sLinear, true, "The share of each period at the upper voltage."},
                  {"rise", "Rise time", "s", 0.0, 1e-3, 1e-8, sLogZero, false, "How long an edge takes."},
                  {"delay", "Starts after", "s", 0.0, 1.0, 0.0, sLogZero, false, "Low until then."},
                  {"ohms", "Internal resistance", kOhm, 1e-3, 1e4, 50.0, sLog, false, "Real ones have 50 \xCE\xA9."}}, {},
                 "Any of the usual test signals."});
    k.push_back({Is::CurrentSource, "currentsource", "Current source", "whatever the voltage", "I", gSource, {{"out", 0, -2}, {"in", 0, 2}}, -1.1f, -1.1f, 1.1f, 1.1f,
                 {{"amps", "Current", "A", 1e-9, 100.0, 1e-2, sLog, true, "Out of its upper end."}}, {},
                 "Pushes the same current through whatever is connected. Left open, its voltage rises without end: it stops at 1 kV."});
    k.push_back({Is::Solar, "solar", "Solar panel", "light into current", "PV", gSource, kUpright, -1.2f, -1.2f, 1.2f, 1.2f,
                 {{"light", "Light", "W/m\xC2\xB2", 0.0, 1200.0, 1000.0, sLinear, true, "Full sun is 1000, an overcast day 100. With Shift, the wheel over the part changes it."},
                  {"volts", "Open-circuit voltage", "V", 0.4, 100.0, 7.0, sLog, true, "In full sun, with nothing connected."},
                  {"amps", "Short-circuit current", "A", 1e-3, 20.0, 0.18, sLog, true, "In full sun."}},
                 {{"6 V, 1 W", "small, for experiments", {{"volts", 7.0}, {"amps", 0.18}}},
                  {"12 V, 20 W", "", {{"volts", 21.6}, {"amps", 1.2}}},
                  {"One silicon cell", "", {{"volts", 0.62}, {"amps", 3.0}}}},
                 "A large diode: light sets charges free in it. It gives the most power a little before its voltage collapses."});
    k.push_back({Is::VoltageGain, "vcvs", "Ideal amplifier", "voltage in, voltage out", "E", gSource, {{"in+", -2, -1}, {"in-", -2, 1}, {"out+", 2, -1}, {"out-", 2, 1}}, -1.3f, -1.5f, 1.3f, 1.5f,
                 {{"gain", "Gain", "", -1e6, 1e6, 10.0, sLinear, true, "Output voltage for each volt between the inputs."}}, {},
                 "Its output is its input voltage times the gain, exactly: a building block, not a real part."});
    k.push_back({Is::CurrentGain, "vccs", "Ideal transconductor", "voltage in, current out", "G", gSource, {{"in+", -2, -1}, {"in-", -2, 1}, {"out+", 2, -1}, {"out-", 2, 1}}, -1.3f, -1.5f, 1.3f, 1.5f,
                 {{"siemens", "Transconductance", "S", -100.0, 100.0, 1e-3, sLinear, true, "Current out of the upper right pin for each volt between the inputs."}}, {},
                 "Its output current is its input voltage times the transconductance, exactly: a building block, not a real part."});

    // ---- Diodes ------------------------------------------------------------------------------------------------
    k.push_back({Is::Diode, "diode", "Diode", "one way only", "D", gDiode, {{"A", -2, 0}, {"K", 2, 0}}, -0.9f, -0.8f, 0.9f, 0.8f,
                 {{"amps", "Current, at most", "A", 0.01, 100.0, 0.3, sLog, true, "The rating. It is not simulated: the check of the circuit warns above it."},
                  {"volts", "Reverse voltage, at most", "V", 10.0, 2000.0, 100.0, sLog, true, "Above it the diode breaks through."},
                  {"is", "Saturation current", "A", 1e-18, 1e-3, 2.52e-9, sLog, false, "I = Is (exp(U / n UT) - 1), after Shockley: what flows in reverse."},
                  {"n", "Emission coefficient", "", 1.0, 5.0, 1.752, sLinear, false, "How far its curve is from the ideal one."},
                  {"rs", "Series resistance", kOhm, 0.0, 50.0, 0.568, sLogZero, false, "Of the silicon and the leads."},
                  {"cj", "Junction capacitance", "F", 0.0, 1e-8, 4e-12, sLogZero, false, "At 0 V. It shrinks in reverse."},
                  {"transit", "Transit time", "s", 0.0, 1e-4, 7e-9, sLogZero, false, "How long the charge in the junction takes to clear: it conducts backwards for a moment as it is reversed."},
                  {"rise", "Cooling", "K/W", 1.0, 1000.0, 350.0, sLog, false, "How much hotter than the air it gets for each watt."}},
                 {{"1N4148", "fast signal diode, 0.3 A", {{"amps", 0.3}, {"volts", 100.0}, {"is", 2.52e-9}, {"n", 1.752}, {"rs", 0.568}, {"cj", 4e-12}, {"transit", 7e-9}, {"rise", 350.0}}},
                  {"1N4007", "rectifier, 1 A, 1000 V", {{"amps", 1.0}, {"volts", 1000.0}, {"is", 7.03e-9}, {"n", 1.808}, {"rs", 0.0342}, {"cj", 3.8e-11}, {"transit", 5e-6}, {"rise", 50.0}}},
                  {"1N5408", "rectifier, 3 A, 1000 V", {{"amps", 3.0}, {"volts", 1000.0}, {"is", 6.3e-8}, {"n", 1.93}, {"rs", 0.014}, {"cj", 7.5e-11}, {"transit", 4.3e-6}, {"rise", 20.0}}},
                  {"UF4007", "fast rectifier, 1 A, 1000 V", {{"amps", 1.0}, {"volts", 1000.0}, {"is", 1.9e-8}, {"n", 2.5}, {"rs", 0.06}, {"cj", 4.3e-11}, {"transit", 1.1e-7}, {"rise", 60.0}}},
                  {"1N5819", "Schottky, 1 A, 40 V: 0.4 V", {{"amps", 1.0}, {"volts", 40.0}, {"is", 3.17e-5}, {"n", 1.373}, {"rs", 0.051}, {"cj", 2.8e-10}, {"transit", 0.0}, {"rise", 50.0}}},
                  {"BAT85", "small Schottky, 0.2 A", {{"amps", 0.2}, {"volts", 30.0}, {"is", 2.12e-7}, {"n", 1.02}, {"rs", 2.33}, {"cj", 1.2e-11}, {"transit", 0.0}, {"rise", 350.0}}}},
                 "Conducts from A to K once its voltage reaches about 0.6 V, and hardly at all the other way."});
    k.push_back({Is::Zener, "zener", "Zener diode", "holds a voltage", "DZ", gDiode, {{"A", -2, 0}, {"K", 2, 0}}, -0.9f, -0.9f, 0.9f, 0.9f,
                 {{"volts", "Zener voltage", "V", 2.4, 200.0, 5.1, sLog, true, "At its test current, in reverse."},
                  {"ohms", "Dynamic resistance", kOhm, 0.5, 200.0, 5.0, sLog, true, "How much the voltage rises with the current."},
                  {"at", "Test current", "A", 1e-4, 1.0, 5e-3, sLog, false, "Its voltage and its resistance are given for this current."},
                  {"heat", "Rated power", "W", 0.1, 50.0, 0.5, sLog, false, "The rating, for the check of the circuit."},
                  {"cj", "Junction capacitance", "F", 0.0, 1e-8, 1e-10, sLogZero, false, "At 0 V."},
                  {"rise", "Cooling", "K/W", 1.0, 1000.0, 300.0, sLog, false, "How much hotter than the air it gets for each watt."}},
                 {{"BZX55C3V3", "3.3 V, 0.5 W", {{"volts", 3.3}, {"ohms", 60.0}, {"at", 5e-3}, {"heat", 0.5}, {"rise", 300.0}}},
                  {"BZX55C5V1", "5.1 V, 0.5 W", {{"volts", 5.1}, {"ohms", 25.0}, {"at", 5e-3}, {"heat", 0.5}, {"rise", 300.0}}},
                  {"BZX55C9V1", "9.1 V, 0.5 W", {{"volts", 9.1}, {"ohms", 8.0}, {"at", 5e-3}, {"heat", 0.5}, {"rise", 300.0}}},
                  {"BZX55C12", "12 V, 0.5 W", {{"volts", 12.0}, {"ohms", 12.0}, {"at", 5e-3}, {"heat", 0.5}, {"rise", 300.0}}},
                  {"1N4733A", "5.1 V, 1 W", {{"volts", 5.1}, {"ohms", 6.0}, {"at", 0.049}, {"heat", 1.0}, {"rise", 110.0}}},
                  {"1N4742A", "12 V, 1 W", {{"volts", 12.0}, {"ohms", 8.0}, {"at", 0.021}, {"heat", 1.0}, {"rise", 110.0}}}},
                 "Breaks through at a set voltage in reverse, and is meant to: with a resistor before it, it holds that voltage."});
    k.push_back({Is::Led, "led", "LED", "needs a resistor", "D", gDiode, {{"A", -2, 0}, {"K", 2, 0}}, -0.9f, -1.5f, 1.3f, 0.8f,
                 {{"colour", "Colour", "", 0.0, 6.0, 0.0, sChoice, true, "The voltage goes with the colour: a blue photon needs more energy than a red one.", "Red|Orange|Yellow|Green|Blue|White|Infrared"},
                  {"volts", "Forward voltage", "V", 1.0, 4.0, 1.9, sLinear, true, "At its rated current."},
                  {"amps", "Rated current", "A", 1e-3, 1.0, 0.02, sLog, true, "For full brightness. At several times as much it burns out."},
                  {"rs", "Series resistance", kOhm, 0.1, 50.0, 4.0, sLog, false, "Of the crystal and its leads."},
                  {"rise", "Cooling", "K/W", 1.0, 1000.0, 300.0, sLog, false, "How much hotter than the air it gets for each watt."}},
                 {{"Red, 5 mm", "1.9 V, 20 mA", {{"colour", 0.0}, {"volts", 1.9}, {"amps", 0.02}, {"rs", 4.0}, {"rise", 300.0}}},
                  {"Orange, 5 mm", "2.0 V, 20 mA", {{"colour", 1.0}, {"volts", 2.0}, {"amps", 0.02}, {"rs", 4.0}, {"rise", 300.0}}},
                  {"Yellow, 5 mm", "2.1 V, 20 mA", {{"colour", 2.0}, {"volts", 2.1}, {"amps", 0.02}, {"rs", 5.0}, {"rise", 300.0}}},
                  {"Green, 5 mm", "2.2 V, 20 mA", {{"colour", 3.0}, {"volts", 2.2}, {"amps", 0.02}, {"rs", 6.0}, {"rise", 300.0}}},
                  {"Blue, 5 mm", "3.2 V, 20 mA", {{"colour", 4.0}, {"volts", 3.2}, {"amps", 0.02}, {"rs", 8.0}, {"rise", 300.0}}},
                  {"White, 5 mm", "3.2 V, 20 mA", {{"colour", 5.0}, {"volts", 3.2}, {"amps", 0.02}, {"rs", 8.0}, {"rise", 300.0}}},
                  {"Infrared, 940 nm", "1.2 V, 50 mA", {{"colour", 6.0}, {"volts", 1.2}, {"amps", 0.05}, {"rs", 1.5}, {"rise", 300.0}}}},
                 "Glows as current flows through it. It takes its voltage and no more: without a resistor the current has no limit."});
    // Its models differ in little but the voltages and the light of their three crystals.
    auto three = [](double anode, double clear, double vr, double vg, double vb, double lr, double lg, double lb, double board = 0.0) {
        return std::vector<std::pair<const char*, double>>{{"common", anode}, {"lens", clear}, {"amps", 0.02}, {"vr", vr}, {"vg", vg}, {"vb", vb}, {"lr", lr}, {"lg", lg}, {"lb", lb}, {"board", board}, {"rise", 50.0}};
    };
    k.push_back({Is::Rgb, "rgbled", "RGB LED", "mixes any colour", "D", gDiode, {{"R", -3, -2}, {"G", -3, 0}, {"B", -3, 2}, {"COM", 3, 0}}, -1.8f, -3.5f, 2.4f, 2.9f,
                 {{"common", "Common leg", "", 0.0, 1.0, 0.0, sChoice, true, "All three colours share it. A cathode goes to ground, and a colour lights when its leg is high. An anode goes to the supply, and a colour lights when its leg is pulled low.",
                   "Cathode (\xE2\x88\x92)|Anode (+)"},
                  {"lens", "Housing", "", 0.0, 1.0, 0.0, sChoice, true, "A milky one mixes the colours. Through a clear one you see three dots of light: they mix only on what they shine at.", "Milky|Clear"},
                  {"amps", "Rated current", "A", 1e-3, 1.0, 0.02, sLog, true, "Of each colour, for full brightness. At several times as much its crystal burns out."},
                  {"vr", "Red: forward voltage", "V", 1.0, 4.0, 2.0, sLinear, false, "At its rated current."},
                  {"vg", "Green: forward voltage", "V", 1.0, 4.0, 3.2, sLinear, false, "At its rated current."},
                  {"vb", "Blue: forward voltage", "V", 1.0, 4.0, 3.2, sLinear, false, "At its rated current."},
                  {"lr", "Red: light", "cd", 1e-3, 100.0, 2.8, sLog, false, "Straight ahead, at its rated current. White needs about 29 % of it from red, 65 % from green and 6 % from blue."},
                  {"lg", "Green: light", "cd", 1e-3, 100.0, 6.5, sLog, false, "Straight ahead, at its rated current."},
                  {"lb", "Blue: light", "cd", 1e-3, 100.0, 1.2, sLog, false, "Straight ahead, at its rated current. The eye sees blue badly: a few candelas are a lot."},
                  {"board", "Resistors on its board", kOhm, 0.0, 1e4, 0.0, sLogZero, false, "One for each colour, as modules have them. 0: there are none, and you have to add them."},
                  {"rise", "Cooling", "K/W", 1.0, 1000.0, 50.0, sLog, false, "How much hotter than the air its housing gets for each watt. The crystals are hotter still: by 120 K/W the red one, 270 the green one, 170 the blue one."}},
                 {{"Milky, common cathode", "YSL-R596CR4G3B5W, 20 mA", three(0, 0, 2.0, 3.2, 3.2, 2.8, 6.5, 1.2)},
                  {"Milky, common anode", "like Adafruit\xE2\x80\x99s 302, 20 mA", three(1, 0, 2.1, 3.2, 3.2, 3.0, 5.0, 0.9)},
                  {"Clear, common cathode", "YSL-R596CR3G4B5C, 20 mA", three(0, 1, 2.0, 3.2, 3.2, 0.8, 4.0, 0.9)},
                  {"Clear, common anode", "YSL-R596AR3G4B5C, 20 mA", three(1, 1, 2.0, 3.2, 3.2, 0.8, 4.0, 0.9)},
                  {"WP154A4SUREQBFZGC", "Kingbright, clear, cathode", three(0, 1, 1.9, 3.3, 3.3, 1.3, 1.7, 1.1)},
                  {"WP154A4SEJ3VBDZGW/CA", "Kingbright, milky, anode", three(1, 0, 2.2, 3.3, 3.3, 2.7, 1.5, 0.4)},
                  {"KY-016", "module, with 150 \xCE\xA9 for each", three(0, 1, 2.0, 3.2, 3.2, 0.8, 4.0, 0.9, 150.0)}},
                 "Three LEDs in one housing; they share one leg. Each colour needs a resistor of its own: red takes 2 V, green and blue more than 3 V, so behind one resistor for all red would take nearly the whole current. "
                 "Different currents, or PWM, mix every colour. On a real one the longest leg is the common one; how the others are ordered differs from maker to maker."});

    // ---- Transistors -------------------------------------------------------------------------------------------
    const std::vector<Pin> bjt = {{"C", 1, -2}, {"B", -2, 0}, {"E", 1, 2}}, fet = {{"D", 1, -2}, {"G", -2, 0}, {"S", 1, 2}};
    k.push_back({Is::Npn, "npn", "NPN transistor", "current amplifier", "Q", gTransistor, bjt, -1.0f, -1.35f, 1.45f, 1.35f, transistorFields(0.2, 40.0, 0.625),
                 {{"2N3904", "small, 0.2 A, 40 V", {{"beta", 416.4}, {"amps", 0.2}, {"volts", 40.0}, {"ebo", 6.0}, {"rise", 200.0}, {"is", 6.734e-15}, {"early", 74.03}, {"knee", 0.06678}, {"leak", 6.734e-15}, {"slope", 1.259},
                             {"back", 0.7371}, {"rb", 10.0}, {"rc", 1.0}, {"re", 0.0}, {"cbe", 4.493e-12}, {"cbc", 3.638e-12}, {"transit", 3.012e-10}, {"recover", 2.395e-7}, {"heat", 0.625}}},
                  {"BC547B", "small, 0.1 A, 45 V", {{"beta", 345.0}, {"amps", 0.1}, {"volts", 45.0}, {"ebo", 6.0}, {"rise", 200.0}, {"is", 2.39e-14}, {"early", 63.2}, {"knee", 0.1}, {"leak", 7.4e-14}, {"slope", 1.5},
                             {"back", 7.946}, {"rb", 1.0}, {"rc", 0.85}, {"re", 0.4683}, {"cbe", 1.358e-11}, {"cbc", 3.728e-12}, {"transit", 4.391e-10}, {"recover", 5e-8}, {"heat", 0.625}}},
                  {"2N2222A", "0.6 A, 40 V", {{"beta", 255.9}, {"amps", 0.6}, {"volts", 40.0}, {"ebo", 6.0}, {"rise", 200.0}, {"is", 1.434e-14}, {"early", 74.03}, {"knee", 0.2847}, {"leak", 1.434e-14}, {"slope", 1.307},
                             {"back", 6.092}, {"rb", 10.0}, {"rc", 1.0}, {"re", 0.0}, {"cbe", 2.2e-11}, {"cbc", 7.306e-12}, {"transit", 4.111e-10}, {"recover", 4.691e-8}, {"heat", 0.625}}},
                  {"BD139", "1.5 A, 80 V", {{"beta", 160.0}, {"amps", 1.5}, {"volts", 80.0}, {"ebo", 5.0}, {"rise", 100.0}, {"is", 2.4e-13}, {"early", 98.5}, {"knee", 1.7}, {"leak", 2.9e-14}, {"slope", 1.4},
                             {"back", 8.3}, {"rb", 5.0}, {"rc", 0.12}, {"re", 0.12}, {"cbe", 1.2e-10}, {"cbc", 4e-11}, {"transit", 6.5e-10}, {"recover", 5e-7}, {"heat", 12.5}}},
                  {"TIP31C", "3 A, 100 V", {{"beta", 100.0}, {"amps", 3.0}, {"volts", 100.0}, {"ebo", 5.0}, {"rise", 62.0}, {"is", 2.0e-12}, {"early", 150.0}, {"knee", 2.2}, {"leak", 8e-12}, {"slope", 1.6},
                             {"back", 5.0}, {"rb", 1.5}, {"rc", 0.08}, {"re", 0.04}, {"cbe", 3e-10}, {"cbc", 1.2e-10}, {"transit", 2.8e-8}, {"recover", 1e-6}, {"heat", 40.0}}}},
                 "A small current into the base lets a current some hundred times as large flow from collector to emitter."});
    k.push_back({Is::Pnp, "pnp", "PNP transistor", "the other way round", "Q", gTransistor, bjt, -1.0f, -1.35f, 1.45f, 1.35f, transistorFields(0.2, 40.0, 0.625),
                 {{"2N3906", "small, 0.2 A, 40 V", {{"beta", 180.7}, {"amps", 0.2}, {"volts", 40.0}, {"ebo", 5.0}, {"rise", 200.0}, {"is", 1.41e-15}, {"early", 18.7}, {"knee", 0.08}, {"leak", 0.0}, {"slope", 1.5},
                             {"back", 4.977}, {"rb", 10.0}, {"rc", 2.5}, {"re", 0.0}, {"cbe", 8.063e-12}, {"cbc", 8e-12}, {"transit", 4e-10}, {"recover", 3.342e-8}, {"heat", 0.625}}},
                  {"BC557B", "small, 0.1 A, 45 V", {{"beta", 334.0}, {"amps", 0.1}, {"volts", 45.0}, {"ebo", 5.0}, {"rise", 200.0}, {"is", 3.83e-14}, {"early", 21.11}, {"knee", 0.0804}, {"leak", 5.2e-14}, {"slope", 1.41},
                             {"back", 14.84}, {"rb", 1.0}, {"rc", 0.5713}, {"re", 0.6202}, {"cbe", 1.23e-11}, {"cbc", 1.08e-11}, {"transit", 4.3e-10}, {"recover", 1e-7}, {"heat", 0.625}}},
                  {"BD140", "1.5 A, 80 V", {{"beta", 160.0}, {"amps", 1.5}, {"volts", 80.0}, {"ebo", 5.0}, {"rise", 100.0}, {"is", 2.9e-13}, {"early", 60.0}, {"knee", 1.1}, {"leak", 5e-14}, {"slope", 1.4},
                             {"back", 7.9}, {"rb", 5.0}, {"rc", 0.12}, {"re", 0.12}, {"cbe", 1.2e-10}, {"cbc", 5e-11}, {"transit", 6.5e-10}, {"recover", 5e-7}, {"heat", 12.5}}},
                  {"TIP32C", "3 A, 100 V", {{"beta", 100.0}, {"amps", 3.0}, {"volts", 100.0}, {"ebo", 5.0}, {"rise", 62.0}, {"is", 2.0e-12}, {"early", 100.0}, {"knee", 2.0}, {"leak", 8e-12}, {"slope", 1.6},
                             {"back", 5.0}, {"rb", 1.5}, {"rc", 0.08}, {"re", 0.04}, {"cbe", 3e-10}, {"cbc", 1.6e-10}, {"transit", 2.8e-8}, {"recover", 1e-6}, {"heat", 40.0}}}},
                 "Like an NPN with every current turned round: the emitter is at plus, and it conducts as current is drawn out of its base."});
    k.push_back({Is::Nmos, "nmos", "N-channel MOSFET", "switched by a voltage", "Q", gTransistor, fet, -1.0f, -1.35f, 1.45f, 1.35f, mosfetFields(2.0),
                 {{"IRLZ44N", "47 A, 55 V; opens at 3 V", {{"threshold", 1.6}, {"gain", 60.0}, {"ohms", 0.017}, {"amps", 47.0}, {"volts", 55.0}, {"rise", 62.0}, {"gate", 16.0}, {"lambda", 0.004}, {"cgs", 1.55e-9},
                              {"cgd", 2.1e-9}, {"cds", 1.45e-9}, {"rg", 2.0}, {"is", 2e-11}, {"heat", 110.0}}},
                  {"2N7000", "0.2 A, 60 V", {{"threshold", 2.1}, {"gain", 0.31}, {"ohms", 0.9}, {"amps", 0.2}, {"volts", 60.0}, {"rise", 312.0}, {"gate", 20.0}, {"lambda", 0.01}, {"cgs", 1.6e-11},
                              {"cgd", 5.6e-11}, {"cds", 4.1e-11}, {"rg", 50.0}, {"is", 1e-13}, {"heat", 0.4}}},
                  {"AO3400A", "5.7 A, 30 V; opens at 2.5 V", {{"threshold", 1.05}, {"gain", 50.0}, {"ohms", 0.014}, {"amps", 5.7}, {"volts", 30.0}, {"rise", 90.0}, {"gate", 12.0}, {"lambda", 0.005}, {"cgs", 5.8e-10},
                              {"cgd", 5.8e-10}, {"cds", 1.15e-10}, {"rg", 3.0}, {"is", 1e-11}, {"heat", 1.4}}},
                  {"IRF540N", "33 A, 100 V; needs 10 V", {{"threshold", 3.1}, {"gain", 14.0}, {"ohms", 0.032}, {"amps", 33.0}, {"volts", 100.0}, {"rise", 62.0}, {"gate", 20.0}, {"lambda", 0.004}, {"cgs", 1.92e-9},
                              {"cgd", 5.6e-10}, {"cds", 1.23e-9}, {"rg", 2.0}, {"is", 2e-11}, {"heat", 130.0}}}},
                 "A voltage at the gate lets current flow from drain to source. The gate itself draws none, except to charge it."});
    k.push_back({Is::Pmos, "pmos", "P-channel MOSFET", "switches the plus side", "Q", gTransistor, fet, -1.0f, -1.35f, 1.45f, 1.35f, mosfetFields(2.0),
                 {{"AO3401A", "4 A, 30 V; opens at 2.5 V", {{"threshold", 0.9}, {"gain", 26.0}, {"ohms", 0.037}, {"amps", 4.0}, {"volts", 30.0}, {"rise", 90.0}, {"gate", 12.0}, {"lambda", 0.005}, {"cgs", 5.9e-10},
                              {"cgd", 6.4e-10}, {"cds", 1.15e-10}, {"rg", 7.8}, {"is", 1e-11}, {"heat", 1.4}}},
                  {"IRF9540N", "23 A, 100 V; needs 10 V", {{"threshold", 3.0}, {"gain", 6.0}, {"ohms", 0.075}, {"amps", 23.0}, {"volts", 100.0}, {"rise", 62.0}, {"gate", 20.0}, {"lambda", 0.005}, {"cgs", 1.06e-9},
                              {"cgd", 3.4e-9}, {"cds", 9.4e-10}, {"rg", 3.0}, {"is", 2e-11}, {"heat", 140.0}}},
                  {"BS250", "0.23 A, 45 V", {{"threshold", 2.3}, {"gain", 0.06}, {"ohms", 5.0}, {"amps", 0.23}, {"volts", 45.0}, {"rise", 178.0}, {"gate", 20.0}, {"lambda", 0.01}, {"cgs", 5e-11},
                              {"cgd", 3e-11}, {"cds", 4e-11}, {"rg", 50.0}, {"is", 1e-13}, {"heat", 0.7}}}},
                 "Like an N-channel one with every voltage turned round: its source is at plus, and it conducts as the gate is pulled down."});

    // ---- Chips --------------------------------------------------------------------------------------------------
    k.push_back({Is::OpAmp, "opamp", "Op-amp", "amplifies a difference", "U", gChip, {{"in+", -3, 1}, {"in-", -3, -1}, {"out", 3, 0}, {"V+", 0, -2}, {"V-", 0, 2}}, -2.0f, -1.7f, 2.2f, 1.7f,
                 {{"gbw", "Gain \xC3\x97 bandwidth", "Hz", 1e4, 1e9, 1e6, sLog, true, "At this frequency its gain has fallen to 1. An amplifier of ten times reaches a tenth of it."},
                  {"slew", "Slew rate", "V/s", 1e4, 1e10, 5e5, sLog, true, "The fastest its output can move: large quick signals turn into triangles."},
                  {"offset", "Offset", "V", -0.02, 0.02, 1e-3, sLinear, true, "It behaves as if this were in series with an input."},
                  {"gain", "Open-loop gain", "dB", 40.0, 160.0, 100.0, sLinear, false, "At direct voltage: 100 dB is 100 000."},
                  {"top", "Stays below V+ by", "V", 0.0, 5.0, 1.5, sLinear, false, "How near its output comes to the upper supply. A rail-to-rail one reaches it."},
                  {"bottom", "Stays above V- by", "V", 0.0, 5.0, 0.02, sLinear, false, "How near its output comes to the lower supply."},
                  {"amps", "Output current, at most", "A", 1e-3, 5.0, 0.03, sLog, false, "It limits itself to this."},
                  {"ohms", "Output resistance", kOhm, 0.1, 1000.0, 75.0, sLog, false, "Before feedback makes it small."},
                  {"bias", "Input current", "A", 0.0, 1e-5, 4.5e-8, sLogZero, false, "Flows into each input: over a large resistor it makes an offset."},
                  {"rin", "Input resistance", kOhm, 1e4, 1e13, 2e6, sLog, false, "Between the inputs."},
                  {"draw", "Own current", "A", 1e-7, 0.05, 5e-4, sLog, false, "What it takes from its supply for itself."},
                  {"hiss", "Input noise", "V/\xE2\x88\x9AHz", 0.0, 1e-6, 4e-8, sLogZero, false, "Its own noise, as if it came from an input."}},
                 {{"LM358", "3 to 32 V, reaches V-", {{"gbw", 7e5}, {"slew", 3e5}, {"offset", 3e-3}, {"gain", 100.0}, {"top", 1.5}, {"bottom", 0.005}, {"amps", 0.04}, {"ohms", 75.0}, {"bias", 2e-8}, {"rin", 2e6}, {"draw", 3.5e-4}, {"hiss", 4e-8}}},
                  {"MCP6002", "1.8 to 6 V, rail to rail", {{"gbw", 1e6}, {"slew", 6e5}, {"offset", 1e-3}, {"gain", 112.0}, {"top", 0.01}, {"bottom", 0.01}, {"amps", 0.023}, {"ohms", 50.0}, {"bias", 1e-12}, {"rin", 1e13}, {"draw", 1e-4}, {"hiss", 2.8e-8}}},
                  {"TL072", "\xC2\xB1" "15 V, for audio", {{"gbw", 3e6}, {"slew", 2e7}, {"offset", 3e-3}, {"gain", 106.0}, {"top", 1.5}, {"bottom", 1.5}, {"amps", 0.03}, {"ohms", 100.0}, {"bias", 6.5e-11}, {"rin", 1e12}, {"draw", 1.4e-3}, {"hiss", 1.8e-8}}},
                  {"NE5532", "quiet, for audio", {{"gbw", 1.2e7}, {"slew", 5e6}, {"offset", 5e-4}, {"gain", 100.0}, {"top", 1.5}, {"bottom", 1.5}, {"amps", 0.038}, {"ohms", 25.0}, {"bias", 2e-7}, {"rin", 3e5}, {"draw", 3e-3}, {"hiss", 5e-9}}},
                  {"LM741", "\xC2\xB1" "15 V, the old one", {{"gbw", 1e6}, {"slew", 5e5}, {"offset", 1e-3}, {"gain", 106.0}, {"top", 0.9}, {"bottom", 1.0}, {"amps", 0.025}, {"ohms", 75.0}, {"bias", 8e-8}, {"rin", 2e6}, {"draw", 1.7e-3}, {"hiss", 2.3e-8}}},
                  {"Ideal", "nearly without faults", {{"gbw", 1e9}, {"slew", 1e10}, {"offset", 0.0}, {"gain", 140.0}, {"top", 0.0}, {"bottom", 0.0}, {"amps", 5.0}, {"ohms", 0.1}, {"bias", 0.0}, {"rin", 1e13}, {"draw", 1e-7}, {"hiss", 0.0}}}},
                 "Amplifies the voltage between its inputs a hundred thousand times. With feedback from its output it does whatever makes the two inputs equal."});
    k.push_back({Is::Comparator, "comparator", "Comparator", "LM393, open collector", "U", gChip, {{"in+", -3, 1}, {"in-", -3, -1}, {"out", 3, 0}, {"V+", 0, -2}, {"V-", 0, 2}}, -2.0f, -1.7f, 2.2f, 1.7f,
                 {{"offset", "Offset", "V", -0.02, 0.02, 1e-3, sLinear, true, "It switches this much away from equal inputs."},
                  {"delay", "Delay", "s", 1e-9, 1e-4, 1.3e-6, sLog, true, "From the inputs to the output."},
                  {"ohms", "Output resistance", kOhm, 1.0, 1000.0, 38.0, sLog, false, "Of its output transistor when it pulls down."},
                  {"amps", "Output current, at most", "A", 1e-3, 1.0, 0.016, sLog, false, "More than this it cannot pull down."},
                  {"bias", "Input current", "A", 0.0, 1e-5, 2.5e-8, sLogZero, false, "Out of each input."},
                  {"draw", "Own current", "A", 1e-7, 0.05, 4e-4, sLog, false, "What it takes from its supply for itself."}}, {},
                 "Pulls its output down to V- when in- is above in+, and lets go of it otherwise: it needs a resistor to plus."});
    k.push_back({Is::Timer, "timer", "Timer 555", "blinks, delays, tones", "U", gChip,
                 {{"GND", 0, 4}, {"TRIG", -4, 2}, {"OUT", 4, 0}, {"RESET", 1, -4}, {"CTRL", 4, 2}, {"THR", -4, 0}, {"DIS", -4, -2}, {"VCC", -1, -4}}, -3.0f, -3.0f, 3.0f, 3.0f,
                 {{"top", "Output below VCC by", "V", 0.0, 3.0, 1.0, sLinear, true, "The bipolar one cannot reach its supply."},
                  {"ohms", "Output resistance", kOhm, 1.0, 1000.0, 7.5, sLog, true, ""},
                  {"amps", "Output current, at most", "A", 1e-3, 1.0, 0.2, sLog, false, "What it is made for. Into a short circuit it gives twice as much."},
                  {"dis", "Discharge transistor", kOhm, 1.0, 1000.0, 15.0, sLog, false, "Its resistance when it is on."},
                  {"divider", "Divider resistors", kOhm, 1e3, 1e6, 5000.0, sLog, false, "Three of them set the thresholds at one and two thirds of the supply."},
                  {"delay", "Delay", "s", 1e-9, 1e-5, 1e-7, sLog, false, "From a threshold to the output."},
                  {"draw", "Own current", "A", 1e-6, 0.05, 3e-3, sLog, false, "What it takes from its supply for itself."}},
                 {{"NE555", "bipolar, 200 mA", {{"top", 1.0}, {"ohms", 7.5}, {"amps", 0.2}, {"dis", 15.0}, {"divider", 5000.0}, {"delay", 1e-7}, {"draw", 3e-3}}},
                  {"TLC555", "CMOS, rail to rail", {{"top", 0.0}, {"ohms", 30.0}, {"amps", 0.06}, {"dis", 10.0}, {"divider", 100000.0}, {"delay", 1e-7}, {"draw", 1.8e-4}}}},
                 "Goes high as TRIG falls below a third of the supply, and low as THR rises above two thirds; DIS then pulls to ground."});
    k.push_back({Is::Regulator, "regulator", "Voltage regulator", "a steady voltage", "U", gChip, {{"in", -3, 0}, {"gnd", 0, 2}, {"out", 3, 0}}, -2.0f, -1.0f, 2.0f, 1.2f,
                 {{"volts", "Output voltage", "V", 1.0, 40.0, 5.0, sLinear, true, "Against its middle pin."},
                  {"drop", "Dropout", "V", 0.05, 4.0, 2.0, sLinear, true, "How much more it needs at its input."},
                  {"amps", "Current, at most", "A", 0.01, 10.0, 2.2, sLog, true, "It limits itself to this, and switches off when it gets too hot."},
                  {"rise", "Cooling", "K/W", 1.0, 500.0, 54.0, sLog, true, "How much hotter than the air it gets for each watt. A heat sink makes this smaller."},
                  {"draw", "Own current", "A", 1e-6, 0.05, 4.2e-3, sLog, false, "Flows out of its middle pin."},
                  {"share", "Plus a share of its load", "%", 0.0, 20.0, 0.0, sLinear, false, "A type that gets by on little voltage has a pnp transistor inside. Its base current is lost: it flows out of the middle pin as well."},
                  {"ohms", "Output resistance", kOhm, 1e-4, 1.0, 0.017, sLog, false, "How far its voltage gives way under load."}},
                 {{"7805", "5 V, 1.5 A", {{"volts", 5.0}, {"drop", 2.0}, {"amps", 2.2}, {"rise", 54.0}, {"draw", 4.2e-3}, {"ohms", 0.017}}},
                  {"7812", "12 V, 1.5 A", {{"volts", 12.0}, {"drop", 2.0}, {"amps", 2.2}, {"rise", 54.0}, {"draw", 4.3e-3}, {"ohms", 0.018}}},
                  {"AMS1117-3.3", "3.3 V, 1 A", {{"volts", 3.3}, {"drop", 1.2}, {"amps", 1.2}, {"rise", 62.0}, {"draw", 5e-3}, {"ohms", 0.01}}},
                  {"LM317", "set by two resistors, 1.5 A", {{"volts", 1.25}, {"drop", 1.8}, {"amps", 2.2}, {"rise", 62.0}, {"draw", 5e-5}, {"ohms", 0.01}}},
                  {"LP2950-5.0", "5 V, 0.1 A, thrifty", {{"volts", 5.0}, {"drop", 0.38}, {"amps", 0.16}, {"rise", 160.0}, {"draw", 6.2e-5}, {"share", 7.9}, {"ohms", 0.1}}}},
                 "Makes a steady voltage from a higher one and turns the difference into heat."});
    struct Gate {
        Is          is;
        const char *key, *name, *brief, *about;
        bool        two;
    };
    for (const Gate& g : {Gate{Is::Not, "not", "NOT gate", "turns it round", "High when its input is low.", false},
                          Gate{Is::And, "and", "AND gate", "both", "High when both inputs are.", true},
                          Gate{Is::Or, "or", "OR gate", "one or both", "High when at least one input is.", true},
                          Gate{Is::Nand, "nand", "NAND gate", "not both", "Low when both inputs are high. Every other gate can be made of these.", true},
                          Gate{Is::Nor, "nor", "NOR gate", "neither", "High when neither input is.", true},
                          Gate{Is::Xor, "xor", "XOR gate", "one of the two", "High when the inputs differ.", true},
                          Gate{Is::Schmitt, "schmitt", "Schmitt trigger", "clean edges, turned round", "A NOT gate with two thresholds: it makes clean edges of slow or noisy signals, and with a resistor and a capacitor an oscillator.", false}})
        k.push_back({g.is, g.key, g.name, g.brief, "U", gChip, g.two ? std::vector<Pin>{{"a", -3, -1}, {"b", -3, 1}, {"out", 3, 0}} : std::vector<Pin>{{"a", -2, 0}, {"out", 2, 0}},
                     g.two ? -1.6f : -1.1f, g.two ? -1.5f : -1.0f, g.two ? 1.9f : 1.3f, g.two ? 1.5f : 1.0f, gateFields(), kGateModels, g.about});
    k.push_back({Is::FlipFlop, "flipflop", "D flip-flop", "remembers one bit", "U", gChip, {{"D", -3, -1}, {"clock", -3, 1}, {"Q", 3, -1}, {"/Q", 3, 1}, {"/set", 0, -3}, {"/reset", 0, 3}}, -2.0f, -2.0f, 2.0f, 2.0f, gateFields(), kGateModels,
                 "Takes over D at each rising edge of the clock and holds it. With /Q back at D it halves a frequency. /set and /reset act when low; left open they do nothing."});
    k.push_back({Is::Bridge, "bridge", "Motor driver", "forwards and backwards", "U", gChip,
                 {{"IN1", -4, -2}, {"IN2", -4, 0}, {"EN", -4, 2}, {"OUT1", 4, -1}, {"OUT2", 4, 1}, {"VM", 0, -4}, {"GND", 0, 4}}, -3.0f, -3.0f, 3.0f, 3.0f,
                 {{"drop", "Voltage lost", "V", 0.0, 4.0, 0.0, sLinear, true, "In its transistors, both ways together. Old bipolar drivers lose more than 2 V."},
                  {"ohms", "On-resistance", kOhm, 0.01, 10.0, 0.36, sLog, true, "Of its transistors, both ways together."},
                  {"amps", "Current, at most", "A", 0.05, 50.0, 1.5, sLog, true, "What it is made for. At twice as much it limits itself."},
                  {"rise", "Cooling", "K/W", 1.0, 200.0, 40.0, sLog, false, "How much hotter than the air it gets for each watt."},
                  {"high", "Input threshold", "V", 0.5, 3.0, 1.4, sLinear, false, "Above it an input is high."},
                  {"draw", "Own current", "A", 1e-6, 0.1, 1.7e-3, sLog, false, "What it takes from its supply for itself."}},
                 {{"DRV8833", "3 to 10.8 V, 1.5 A", {{"drop", 0.0}, {"ohms", 0.36}, {"amps", 1.5}, {"rise", 40.0}, {"draw", 1.7e-3}}},
                  {"L298N", "to 46 V, 2 A, loses 2.5 V", {{"drop", 1.4}, {"ohms", 1.15}, {"amps", 2.0}, {"rise", 35.0}, {"draw", 0.036}}},
                  {"L293D", "to 36 V, 0.6 A, loses 2.6 V", {{"drop", 2.2}, {"ohms", 0.7}, {"amps", 0.6}, {"rise", 36.0}, {"draw", 0.02}}},
                  {"TB6612FNG", "to 15 V, 1.2 A", {{"drop", 0.0}, {"ohms", 0.5}, {"amps", 1.2}, {"rise", 92.0}, {"draw", 1.5e-3}}},
                  {"BTS7960", "to 27 V, 43 A, with a heat sink", {{"drop", 0.0}, {"ohms", 0.016}, {"amps", 43.0}, {"rise", 3.0}, {"draw", 4e-3}}}},
                 "An H-bridge: each input switches one end of the motor to plus or to ground. A PWM signal at EN sets the speed. A computer's pins cannot drive a motor themselves."});
    k.push_back({Is::Adc, "adc", "A/D converter", "MCP3008, 8 inputs", "U", gChip,
                 {{"CH0", -4, -4}, {"CH1", -4, -3}, {"CH2", -4, -2}, {"CH3", -4, -1}, {"CH4", -4, 0}, {"CH5", -4, 1}, {"CH6", -4, 2}, {"CH7", -4, 3},
                  {"VDD", 4, -4}, {"VREF", 4, -3}, {"AGND", 4, -2}, {"CLK", 4, -1}, {"DOUT", 4, 0}, {"DIN", 4, 1}, {"CS", 4, 2}, {"DGND", 4, 3}}, -3.0f, -4.7f, 3.0f, 3.7f,
                 {{"offset", "Offset error", "", -3.0, 3.0, 0.0, sLinear, false, "In steps of the converter."}}, {},
                 "Measures voltages for computers that cannot, like the Raspberry Pi: 10 bits, read over SPI. Its bits really travel over the wires: look at them with the scope."});

    // ---- Loads ---------------------------------------------------------------------------------------------------
    k.push_back({Is::Lamp, "lamp", "Lamp", "a glowing wire", "LA", gLoad, kAcross, -1.0f, -1.0f, 1.0f, 1.0f,
                 {{"volts", "Rated voltage", "V", 1.0, 400.0, 12.0, sLog, true, "For normal brightness, at 2700 K."},
                  {"watts", "Rated power", "W", 0.05, 1000.0, 5.0, sLog, true, "At its rated voltage."},
                  {"warm", "Time to warm up", "s", 1e-3, 1.0, 0.05, sLog, false, "Of the filament."}},
                 {{"Car lamp 12 V, 5 W", "", {{"volts", 12.0}, {"watts", 5.0}, {"warm", 0.05}}},
                  {"Torch bulb 3.5 V, 0.3 A", "", {{"volts", 3.5}, {"watts", 1.05}, {"warm", 0.03}}},
                  {"Headlamp 12 V, 55 W", "", {{"volts", 12.0}, {"watts", 55.0}, {"warm", 0.15}}},
                  {"Bulb 230 V, 60 W", "", {{"volts", 230.0}, {"watts", 60.0}, {"warm", 0.12}}}},
                 "Tungsten that gives off its heat as radiation (Stefan and Boltzmann). Cold, it has a tenth of its hot resistance: it draws ten times the current as it is switched on."});
    k.push_back({Is::Motor, "motor", "DC motor", "turns, and generates", "M", gLoad, {{"+", -2, 0}, {"-", 2, 0}}, -1.1f, -1.1f, 1.1f, 1.1f,
                 {{"volts", "Rated voltage", "V", 0.5, 60.0, 6.0, sLog, true, "The voltage that the other numbers are given for."},
                  {"rpm", "No-load speed", "rpm", 50.0, 30000.0, 9600.0, sLog, true, "With nothing to turn."},
                  {"stall", "Stall current", "A", 0.05, 200.0, 1.5, sLog, true, "Held still. It also draws this for a moment as it starts."},
                  {"load", "Load torque", "mN m", 0.0, 1000.0, 0.0, sLogZero, true, "What it has to turn against. With Shift, the wheel over the motor loads it."},
                  {"idle", "No-load current", "A", 1e-3, 5.0, 0.15, sLog, false, "What its own friction takes."},
                  {"inertia", "Inertia", "g cm\xC2\xB2", 0.05, 5000.0, 2.0, sLog, false, "Of the rotor and what is fixed to it: how long it takes to speed up."},
                  {"henries", "Inductance", "H", 1e-6, 0.1, 5e-4, sLog, false, "Of its winding: the kick as it is switched off."}},
                 {{"Toy gear motor 6 V", "yellow, for small robots", {{"volts", 6.0}, {"rpm", 9600.0}, {"stall", 1.5}, {"idle", 0.15}, {"inertia", 2.0}, {"henries", 5e-4}}},
                  {"Mabuchi FA-130, 1.5 V", "toy motor", {{"volts", 1.5}, {"rpm", 9100.0}, {"stall", 2.2}, {"idle", 0.2}, {"inertia", 0.6}, {"henries", 1.5e-4}}},
                  {"Fan motor 12 V", "with its fan", {{"volts", 12.0}, {"rpm", 3000.0}, {"stall", 1.0}, {"idle", 0.12}, {"inertia", 60.0}, {"henries", 3e-3}}},
                  {"Drill motor 12 V", "550 size", {{"volts", 12.0}, {"rpm", 15000.0}, {"stall", 45.0}, {"idle", 1.2}, {"inertia", 80.0}, {"henries", 1e-4}}}},
                 "Its current pushes the rotor round (Lorentz), and the turning rotor makes a voltage against it (Faraday)."});
    k.push_back({Is::Servo, "servo", "Servo", "goes to an angle", "SV", gLoad, {{"signal", -3, -1}, {"+", -3, 0}, {"-", -3, 1}}, -2.0f, -1.6f, 2.4f, 1.6f,
                 {{"load", "Load torque", "mN m", 0.0, 500.0, 0.0, sLogZero, true, "What it has to hold and turn against."},
                  {"stall", "Stall current", "A", 0.05, 5.0, 0.65, sLog, false, "The most that it draws, at 5 V."},
                  {"torque", "Stall torque", "mN m", 20.0, 3000.0, 176.0, sLog, false, "The most that it holds, at 5 V."},
                  {"speed", "Speed", "\xC2\xB0/s", 50.0, 1000.0, 600.0, sLinear, false, "At 5 V with no load."}},
                 {{"SG90", "9 g, 0.18 N m", {{"stall", 0.65}, {"torque", 176.0}, {"speed", 600.0}}},
                  {"MG996R", "metal gears, 0.95 N m", {{"stall", 2.1}, {"torque", 950.0}, {"speed", 360.0}}}},
                 "A motor with gears that goes to the angle it is told by the length of a pulse: 0.5 ms is one end, 2.5 ms the other, about 50 times a second."});
    k.push_back({Is::Relay, "relay", "Relay", "a switch worked by a coil", "K", gLoad, {{"A1", -3, -2}, {"A2", -3, 2}, {"COM", 2, 2}, {"NO", 3, -2}, {"NC", 1, -2}}, -3.0f, -1.6f, 3.2f, 1.6f,
                 {{"volts", "Coil voltage", "V", 3.0, 230.0, 5.0, sLog, true, "Rated. It pulls in at three quarters of it."},
                  {"ohms", "Coil resistance", kOhm, 10.0, 1e5, 70.0, sLog, true, ""},
                  {"henries", "Coil inductance", "H", 1e-3, 100.0, 0.12, sLog, false, "The kick as it is switched off: hundreds of volts, unless a diode catches it."},
                  {"in", "Pulls in at", "%", 20.0, 100.0, 70.0, sLinear, false, "Of the rated current."},
                  {"out", "Lets go at", "%", 1.0, 60.0, 15.0, sLinear, false, "Of the rated current."},
                  {"delay", "Time to move", "s", 1e-4, 0.1, 5e-3, sLog, false, "Of its contact."},
                  {"contact", "Contact resistance", kOhm, 1e-3, 10.0, 0.05, sLog, false, ""},
                  {"amps", "Contact rating", "A", 0.1, 100.0, 10.0, sLog, false, "The rating, for the check of the circuit."}},
                 {{"5 V, 10 A (SRD-05VDC)", "72 mA in its coil", {{"volts", 5.0}, {"ohms", 70.0}, {"henries", 0.12}}},
                  {"12 V, 10 A (SRD-12VDC)", "30 mA in its coil", {{"volts", 12.0}, {"ohms", 400.0}, {"henries", 0.6}}}},
                 "The magnetic field of its coil pulls a contact over. Coil and contact are not connected: a small voltage switches a large one."});
    k.push_back({Is::Buzzer, "buzzer", "Buzzer", "beeps", "BZ", gLoad, {{"+", -2, 0}, {"-", 2, 0}}, -1.1f, -1.1f, 1.1f, 1.1f,
                 {{"kind", "Kind", "", 0.0, 1.0, 0.0, sChoice, true, "An active one beeps by itself; a passive one needs a tone.", "Active, beeps on DC|Passive, a piezo disc"},
                  {"volts", "Rated voltage", "V", 1.5, 24.0, 5.0, sLog, true, "Of the active one."},
                  {"amps", "Current", "A", 1e-3, 0.1, 0.03, sLog, false, "Of the active one."},
                  {"hertz", "Tone", "Hz", 100.0, 10000.0, 2300.0, sLog, false, "Of the active one; a passive one is loudest here."},
                  {"farads", "Capacitance", "F", 1e-9, 1e-7, 2e-8, sLog, false, "Of the passive one: a piezo disc is a capacitor that bends."}}, {},
                 "Makes itself heard."});
    k.push_back({Is::Speaker, "speaker", "Loudspeaker", "a coil in a magnet", "LS", gLoad, {{"+", -2, -1}, {"-", -2, 1}}, -1.0f, -1.9f, 1.6f, 1.9f,
                 {{"ohms", "Coil resistance", kOhm, 2.0, 100.0, 7.2, sLog, true, "An 8 \xCE\xA9 speaker has about 7."},
                  {"henries", "Coil inductance", "H", 1e-6, 1e-2, 4e-4, sLog, false, ""},
                  {"bl", "Force factor", "N/A", 0.5, 30.0, 4.0, sLog, false, "Field \xC3\x97 length of the wire in it: newtons for each ampere (Lorentz)."},
                  {"grams", "Moving mass", "g", 0.1, 200.0, 5.0, sLog, false, "Cone and coil."},
                  {"hertz", "Resonance", "Hz", 20.0, 2000.0, 110.0, sLog, false, "Of the cone on its suspension: its impedance has a peak there."},
                  {"q", "Mechanical quality", "", 0.5, 20.0, 4.0, sLog, false, "How freely the cone swings on."},
                  {"watts", "Rated power", "W", 0.1, 500.0, 5.0, sLog, false, "The rating, for the check of the circuit."}}, {},
                 "The current in a coil between the poles of a magnet pushes a cone (Lorentz); the moving coil makes a voltage in turn (Faraday)."});
    k.push_back({Is::Ultrasonic, "ultrasonic", "Distance sensor", "HC-SR04, by echo", "US", gLoad, {{"VCC", -3, -2}, {"TRIG", -3, -1}, {"ECHO", -3, 1}, {"GND", -3, 2}}, -2.0f, -2.5f, 2.4f, 2.5f,
                 {{"metres", "Distance", "m", 0.02, 4.0, 0.5, sLinear, true, "To what is in front of it. With Shift, the wheel over the part moves it."},
                  {"celsius", "Air", kCelsius, -20.0, 50.0, 20.0, sLinear, false, "Sound travels at 331.3 + 0.606 T metres a second."}}, {},
                 "After a pulse of 10 \xC2\xB5s at TRIG it sends a chirp and keeps ECHO high until it has come back: 58 \xC2\xB5s for each centimetre. It runs on 5 V and so does its ECHO: too much for a Raspberry Pi's pin."});

    // ---- Fields: parts that follow from their shape ----------------------------------------------------------------
    k.push_back({Is::Coil, "coil", "Coil from its shape", "turns, size, wire, core", "L", gField, kAcross, -1.5f, -0.7f, 1.5f, 0.6f,
                 {{"turns", "Turns", "", 1.0, 5000.0, 100.0, sWhole, true, "The inductance grows with the square of it."},
                  {"diameter", "Diameter", "m", 1e-3, 0.5, 0.02, sLog, true, "Of the winding."},
                  {"length", "Length", "m", 1e-3, 1.0, 0.05, sLog, true, "Of the winding."},
                  {"wire", "Wire", "m", 5e-5, 5e-3, 4e-4, sLog, true, "Its copper's diameter."},
                  {"core", "Core", "", 1.0, 2000.0, 1.0, sLog, true, "How many times it strengthens the field: 1 for air, about 20 to 200 for a ferrite rod, as its ends are open."}}, {},
                 "Its inductance follows from its shape (Nagaoka), its resistance from the length of its copper; at high frequencies the current keeps to the skin of the wire."});
    k.push_back({Is::CoilPair, "coilpair", "Two coils in the air", "coupled over a distance", "TR", gField, {{"1a", -2, -2}, {"1b", -2, 2}, {"2a", 2, -2}, {"2b", 2, 2}}, -1.6f, -2.0f, 1.6f, 2.0f,
                 {{"distance", "Distance", "m", 1e-3, 1.0, 0.02, sLog, true, "Between the two coils, on one axis. With Shift, the wheel over the part moves them."},
                  {"turns1", "Turns, left", "", 1.0, 1000.0, 20.0, sWhole, true, ""},
                  {"turns2", "Turns, right", "", 1.0, 1000.0, 20.0, sWhole, true, ""},
                  {"diameter1", "Diameter, left", "m", 5e-3, 1.0, 0.05, sLog, true, ""},
                  {"diameter2", "Diameter, right", "m", 5e-3, 1.0, 0.05, sLog, true, ""},
                  {"wire", "Wire", "m", 5e-5, 5e-3, 5e-4, sLog, false, "Its copper's diameter."}}, {},
                 "Wireless power: how much of the one coil's flux reaches the other follows from their sizes and distance (Maxwell's formula for two circles)."});
    k.push_back({Is::Plates, "plates", "Plate capacitor", "area, gap, insulator", "C", gField, kAcross, -0.6f, -1.1f, 0.6f, 1.1f,
                 {{"area", "Area", "cm\xC2\xB2", 0.01, 1e5, 100.0, sLog, true, "Of each plate."},
                  {"gap", "Gap", "m", 1e-7, 0.05, 1e-3, sLog, true, "Between the plates."},
                  {"er", "Insulator", "", 1.0, 5000.0, 1.0, sLog, true, "Relative permittivity: air 1, paper 3, glass 7, water 80, ceramic up to thousands."},
                  {"strength", "Breaks through at", "V/m", 1e6, 1e9, 3e6, sLog, false, "Air: 3 million volts a metre. Then a spark jumps over."},
                  {"start", "Charged at the start", "V", -1000.0, 1000.0, 0.0, sLinear, false, ""}}, {},
                 "C = \xCE\xB5 A / d. The field between the plates is U / d, the same everywhere (Gauss)."});
    k.push_back({Is::Wire, "wire", "Long wire", "with its own R and L", "W", gField, kAcross, -1.4f, -0.35f, 1.4f, 0.35f,
                 {{"metres", "Length", "m", 1e-3, 1e5, 10.0, sLog, true, ""},
                  {"diameter", "Diameter", "m", 5e-5, 0.02, 6.4e-4, sLog, true, "0.64 mm is AWG 22, the wire on breadboards."},
                  {"metal", "Metal", "", 0.0, 3.0, 0.0, sChoice, true, "Copper 1.72, aluminium 2.65, iron 9.7, silver 1.59 \xCE\xBC\xCE\xA9 cm.", "Copper|Aluminium|Iron|Silver"}}, {},
                 "R = \xCF\x81 l / A, and an inductance of about 1 \xC2\xB5H a metre: thin long wires lose voltage, and slow down pulses."});
    k.push_back({Is::Line, "line", "Transmission line", "waves that travel", "TL", gField, {{"a", -3, -1}, {"a0", -3, 1}, {"b", 3, -1}, {"b0", 3, 1}}, -2.2f, -1.4f, 2.2f, 1.4f,
                 {{"metres", "Length", "m", 0.01, 1e5, 10.0, sLog, true, "The wave takes 5 ns for each metre."},
                  {"ohms", "Wave impedance", kOhm, 10.0, 600.0, 50.0, sLinear, true, "\xE2\x88\x9A(L/C): what the wave sees. A line that ends in just this resistance reflects nothing."},
                  {"speed", "Speed", "%", 20.0, 100.0, 66.0, sLinear, true, "Of the speed of light."},
                  {"loss", "Resistance of the wire", "\xCE\xA9/m", 0.0, 10.0, 0.0, sLogZero, false, "For each metre, there and back: it weakens the wave."}},
                 {{"RG-58, 50 \xCE\xA9", "coaxial cable", {{"ohms", 50.0}, {"speed", 66.0}, {"loss", 0.053}}},
                  {"RG-59, 75 \xCE\xA9", "television cable", {{"ohms", 75.0}, {"speed", 66.0}, {"loss", 0.17}}},
                  {"Network cable, 100 \xCE\xA9", "category 5", {{"ohms", 100.0}, {"speed", 64.0}, {"loss", 0.19}}},
                  {"Without losses, 50 \xCE\xA9", "", {{"ohms", 50.0}, {"speed", 100.0}, {"loss", 0.0}}}},
                 "Voltage and current travel along it as a wave (the telegraph equations) and are reflected where its impedance ends."});

    // ---- Computers -------------------------------------------------------------------------------------------------
    for (const Board& b : boards()) k.push_back(boardKind(b));
    for (Kind& m : moduleKinds()) k.push_back(std::move(m));
    // In the order of the numbers of the kinds.
    std::sort(k.begin(), k.end(), [](const Kind& a, const Kind& b) { return a.is < b.is; });
    return k;
}

const std::vector<Kind>& catalogue() {
    static const std::vector<Kind> all = makeCatalogue();
    return all;
}

}  // namespace

int Kind::field(const char* wanted) const {
    for (size_t i = 0; i < fields.size(); ++i)
        if (std::strcmp(fields[i].key, wanted) == 0) return static_cast<int>(i);
    return -1;
}
int Kind::pin(const char* wanted) const {
    for (size_t i = 0; i < pins.size(); ++i)
        if (std::strcmp(pins[i].name, wanted) == 0) return static_cast<int>(i);
    return -1;
}

const Kind& kindOf(Is is) { return catalogue()[static_cast<size_t>(is)]; }
const Kind* kindNamed(const std::string& key) {
    for (const Kind& k : catalogue())
        if (key == k.key) return &k;
    return nullptr;
}
bool isBoard(Is is) { return is >= Is::Pi5 && is <= Is::EspCam; }
bool isModule(Is is) { return is >= Is::Oled && is <= Is::Pendulum; }
bool onTwoWires(Is is) { return is >= Is::Oled && is <= Is::Memory; }
bool isControl(Is is) { return is >= Is::Keypad && is <= Is::A4988; }

double Part::get(const char* key) const {
    const int i = kind().field(key);
    return i >= 0 && i < static_cast<int>(v.size()) ? v[i] : std::numeric_limits<double>::quiet_NaN();
}
bool Part::put(const char* key, double value) {
    const int i = kind().field(key);
    if (i < 0 || i >= static_cast<int>(v.size())) return false;
    v[i] = value;
    return true;
}

Spot Part::place(int x, int y) const {
    if (flip) x = -x;
    for (int i = 0; i < (turn & 3); ++i) {  // a quarter to the right: (x, y) → (-y, x), with y down
        const int was = x;
        x             = -y;
        y             = was;
    }
    return {at.x + x, at.y + y};
}
Spot Part::pin(int i) const {
    const Pin& p = kind().pins[static_cast<size_t>(i)];
    return place(p.x, p.y);
}

Part makePart(Is is, Spot at) {
    Part p;
    p.is = is;
    p.at = at;
    const Kind& k = p.kind();
    for (const Field& f : k.fields) p.v.push_back(f.start);
    if (!k.models.empty()) applyModel(p, k.models[0].name);
    if (is == Is::Label) p.text = "NET";
    if (is == Is::Note) p.text = "Note";
    if (is == Is::Probe || is == Is::Voltmeter) p.trace = kTraceVolts;
    if (is == Is::Ammeter) p.trace = kTraceAmps;
    if (isBoard(is)) p.text = boardOf(is).starter;
    if (is == Is::Router) p.text = "Lab\n12345678";
    return p;
}

bool applyModel(Part& p, const std::string& name) {
    for (const Model& m : p.kind().models) {
        if (name != m.name) continue;
        for (const auto& [key, value] : m.values) p.put(key, value);
        p.model = name;
        return true;
    }
    return false;
}

// The values of the series E24 in a row: number 0 is 1, number 24 is 10, number -1 is 0.91.
static double e24(int number) {
    static const double kE24[] = {1.0, 1.1, 1.2, 1.3, 1.5, 1.6, 1.8, 2.0, 2.2, 2.4, 2.7, 3.0, 3.3, 3.6, 3.9, 4.3, 4.7, 5.1, 5.6, 6.2, 6.8, 7.5, 8.2, 9.1};
    const int           decade = number >= 0 ? number / 24 : -((23 - number) / 24);
    char                b[32];  // (47 times 100 is not quite 4700)
    std::snprintf(b, sizeof b, "%.1fe%d", kE24[number - 24 * decade], decade);
    return std::atof(b);
}

double stepE24(double value, int by) {
    if (!(value > 0.0) || !std::isfinite(value)) return value;
    const int about = static_cast<int>(std::lround(24.0 * std::log10(value)));  // (the series is even to within one of its steps)
    int       best  = about;
    for (int k = about - 1; k <= about + 1; ++k)
        if (std::fabs(std::log(e24(k) / value)) < std::fabs(std::log(e24(best) / value))) best = k;
    if (by > 0 && e24(best) > value * (1.0 + 1e-9)) --by;  // from between two of them the first step leads to the next
    if (by < 0 && e24(best) < value * (1.0 - 1e-9)) ++by;
    return e24(best + by);
}

double nearestE24(double value) { return stepE24(value, 0); }

}  // namespace ckt
