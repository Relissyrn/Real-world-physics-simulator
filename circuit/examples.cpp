// =============================================================================
//  circuit/examples.cpp  -  ready circuits to start from
// =============================================================================
//  Each is drawn part by part and wire by wire. Its words say what there is to see
//  and what to try. circuit_tests.cpp runs every one of them and checks the number
//  that a book would give for it.
// =============================================================================
#include "examples.hpp"
#include "field.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace ckt {

// ---- Drawing -----------------------------------------------------------------------------------------------------
Part& Draft::put(Is is, const char* name, int x, int y, int turn, Values values, const char* model) {
    Part p = makePart(is, {x, y});
    p.name = name, p.turn = turn & 3, p.flip = turn >= 4;
    if (model && !applyModel(p, model)) trouble += std::string(name) + ": no model " + model + "; ";
    for (const auto& [key, value] : values)
        if (!p.put(key, value)) trouble += std::string(name) + ": no value " + key + "; ";
    if (*name && sheet.named(name) >= 0) trouble += std::string("two parts are called ") + name + "; ";
    return sheet.parts[static_cast<size_t>(sheet.add(std::move(p)))];
}
void Draft::label(const char* text, int x, int y, bool left) { put(Is::Label, "", x, y, left ? 4 : 0).text = text; }

void Draft::wire(const std::string& way) {
    std::istringstream in(way);
    std::string        word;
    std::vector<Spot>  pts;
    while (in >> word) {
        Spot at;
        if (!readSpot(word, at) && !sheet.pinAt(word, at)) trouble += "no pin " + word + "; ";
        if (!pts.empty() && pts.back().x != at.x && pts.back().y != at.y) trouble += "slanted before " + word + "; ";
        pts.push_back(at);
    }
    sheet.join(pts);
}
Sheet Draft::done() {
    sheet.tidy();
    if (!trouble.empty()) sheet.setOption("trouble", 1.0), sheet.about += "\n(" + trouble + ")";
    return std::move(sheet);
}

namespace {

// Two batteries as a supply with a plus, a minus and a middle, on labels.
void twoSupplies(Draft& d, int x, int y, double volts, const char* plus, const char* minus) {
    const std::string number = std::to_string(static_cast<int>(volts));
    d.put(Is::Supply, "V8", x, y, 0, {{"volts", volts}, {"amps", 5.0}});
    d.put(Is::Supply, "V9", x, y + 4, 0, {{"volts", volts}, {"amps", 5.0}});
    d.label(plus, x, y - 2), d.label(minus, x, y + 6);
    d.wire("V8.- " + std::to_string(x - 2) + "," + std::to_string(y + 2));
    d.ground(x - 2, y + 2);
}

// ---- First steps ---------------------------------------------------------------------------------------------------
Sheet led() {
    Draft d("An LED and its resistor", "The LED keeps about 1.9 V for itself; what is left of the battery's 9 V drops at the resistor and sets the current: (9 V - 1.9 V) / 390 \xCE\xA9 = 18 mA.\n"
                                       "Try: click the switch. Turn the resistor down to 10 \xCE\xA9 and watch the LED die.");
    d.put(Is::Battery, "BT1", 0, 6);
    d.put(Is::Switch, "S1", 4, 2, 0, {{"on", 1}});
    d.put(Is::Resistor, "R1", 10, 2, 0, {{"ohms", 390}});
    d.put(Is::Led, "D1", 15, 6, 1).trace = kTraceAmps | kTraceVolts;
    d.wire("BT1.+ 0,2 S1.1"), d.wire("S1.2 R1.1"), d.wire("R1.2 15,2 D1.A"), d.wire("D1.K 15,10 0,10 BT1.-");
    d.ground(0, 10);
    d.set("window", 5.0), d.set("speed", 1.0);
    return d.done();
}

Sheet divider() {
    Draft d("A voltage divider", "The wiper takes a share of the 9 V. It is a source with a resistance of its own, 2.5 k\xCE\xA9 in the middle: a load pulls its voltage down.\n"
                                 "Try: turn the potentiometer (Shift and the wheel over it), then close the switch.");
    d.put(Is::Battery, "BT1", 0, 6);
    d.put(Is::Pot, "RV1", 8, 6, 1);
    d.put(Is::Switch, "S1", 15, 8, 1);
    d.put(Is::Resistor, "R1", 15, 12, 1, {{"ohms", 1000}});
    d.put(Is::Voltmeter, "VM1", 20, 8);
    d.wire("BT1.+ 0,2 8,2 RV1.1"), d.wire("RV1.wiper VM1.+"), d.wire("RV1.2 8,14"), d.wire("BT1.- 0,14 20,14 VM1.-");
    d.ground(0, 14);
    d.set("window", 5.0), d.set("speed", 1.0);
    return d.done();
}

Sheet lowPass() {
    Draft d("An RC low-pass", "The capacitor charges through the resistor: after R C = 0.1 ms it is 63 % there. Slow waves pass, fast ones do not: at 1 / (2 \xCF\x80 R C) = 1.6 kHz a sine is down to 71 %.\n"
                              "Try: make C1 ten times larger. Look at the frequency response below.");
    d.put(Is::Generator, "V1", 0, 6, 0, {{"hertz", 1000}, {"ohms", 1}});
    d.put(Is::Resistor, "R1", 6, 2, 0, {{"ohms", 1000}});
    d.put(Is::Capacitor, "C1", 12, 6, 1, {{"farads", 1e-7}});
    d.probe("in", 2, 2), d.probe("out", 12, 2);
    d.wire("V1.+ 0,2 R1.1"), d.wire("R1.2 12,2 C1.1"), d.wire("C1.2 12,10 0,10 V1.-");
    d.ground(0, 10);
    d.set("window", 4e-3), d.set("speed", 2e-3);
    return d.done();
}

Sheet relay() {
    Draft d("A transistor switches a relay", "A few milliamperes into the base switch the 70 mA of the coil, and the relay the lamp of another circuit. When the transistor lets go, the coil's current flows on through D1.\n"
                                             "Try: hold the button down. Then delete D1 and look at the transistor's voltage as you let go.");
    d.put(Is::Supply, "V1", 0, 8);
    d.put(Is::Button, "S1", 5, 5, 1);
    d.put(Is::Resistor, "R1", 9, 10, 0, {{"ohms", 1000}});
    d.put(Is::Npn, "Q1", 14, 10, 0, {}, "2N2222A").trace = kTraceVolts;
    d.put(Is::Relay, "K1", 18, 5).trace = kTraceAmps;
    d.put(Is::Diode, "D1", 12, 5, 3, {}, "1N4007");
    d.put(Is::Lamp, "LA1", 25, 3).trace = kTraceAmps;
    d.put(Is::Battery, "BT2", 30, 8, 0, {}, "Car battery");
    d.wire("V1.+ 0,2 15,2 K1.A1"), d.wire("5,2 S1.1"), d.wire("S1.2 5,10 R1.1"), d.wire("R1.2 Q1.B"), d.wire("12,2 D1.K"), d.wire("D1.A K1.A2"), d.wire("K1.A2 Q1.C");
    d.wire("Q1.E 15,14 0,14 V1.-"), d.wire("K1.NO LA1.1"), d.wire("LA1.2 30,3 BT2.+"), d.wire("BT2.- 30,12 20,12 K1.COM");
    d.ground(0, 14);
    d.set("window", 0.1), d.set("speed", 0.05);
    return d.done();
}

// ---- Waves ---------------------------------------------------------------------------------------------------------------
Sheet resonance() {
    Draft d("Resonance", "At 5.03 kHz the coil and the capacitor cancel each other and only 15 \xCE\xA9 are left: one volt makes 21 V at the capacitor. Their energy swings to and fro.\n"
                         "Try: turn the frequency of V1, or the resistor. The response below shows the peak.");
    d.put(Is::Sine, "V1", 0, 6, 0, {{"volts", 1}, {"hertz", 5033}});
    d.put(Is::Resistor, "R1", 5, 2, 0, {{"ohms", 10}});
    d.put(Is::Inductor, "L1", 11, 2, 0, {{"henries", 0.01}, {"ohms", 5}});
    d.put(Is::Capacitor, "C1", 16, 6, 1, {{"farads", 1e-7}, {"volts", 100}});
    d.probe("in", 1, 2), d.probe("out", 16, 2);
    d.wire("V1.+ 0,2 R1.1"), d.wire("R1.2 L1.1"), d.wire("L1.2 16,2 C1.1"), d.wire("C1.2 16,10 0,10 V1.-");
    d.ground(0, 10);
    d.set("window", 5e-3), d.set("speed", 2e-3), d.set("tab", 2), d.set("from", 500), d.set("to", 5e4);
    return d.done();
}

Sheet wireless() {
    // Both sides are tuned to what the coils' shape gives them.
    const double l = coilInductance(20.0, 0.025, 20.0 * 5e-4), c = 1e-8, f = 1.0 / (2.0 * kPi * std::sqrt(l * c));
    Draft        d("Power through the air", "Two coils of 20 turns, 2 cm apart, not connected at all. The field of the first goes through the second (Faraday's law) and makes a voltage there. Both are tuned to the same frequency with a capacitor.\n"
                                            "Try: select the coils and pull their distance. A Qi charger works like this.");
    d.put(Is::Sine, "V1", 0, 6, 0, {{"volts", 10}, {"hertz", std::round(f)}, {"ohms", 0.2}}).trace = kTraceAmps;
    d.put(Is::Capacitor, "C1", 5, 2, 0, {{"farads", c}, {"volts", 1000}});
    d.put(Is::CoilPair, "TR1", 11, 6);
    d.put(Is::Capacitor, "C2", 17, 2, 0, {{"farads", c}, {"volts", 1000}});
    d.put(Is::Resistor, "R1", 22, 6, 1, {{"ohms", 10}, {"watts", 25}}, "25 W aluminium case").trace = kTraceVolts;
    d.wire("V1.+ 0,2 C1.1"), d.wire("C1.2 9,2 TR1.1a"), d.wire("TR1.1b 9,10 0,10 V1.-"), d.wire("TR1.2a 13,2 C2.1"), d.wire("C2.2 22,2 R1.1"), d.wire("R1.2 22,10 13,10 TR1.2b");
    d.ground(0, 10);
    d.set("window", 4e-5), d.set("speed", 1e-5), d.set("from", 5e4), d.set("to", 2e6);
    return d.done();
}

Sheet echoes() {
    Draft d("Echoes in a cable", "A pulse of 5 V runs down 20 m of coaxial cable at two thirds of the speed of light. At the open end it is thrown back, 101 ns after it set out, and returns at the start.\n"
                                 "Try: make R1 50 \xCE\xA9, as much as the cable: no echo. Make it 1 \xCE\xA9: the echo is upside down.");
    d.put(Is::Generator, "V1", 0, 6, 0, {{"low", 0}, {"high", 10}, {"hertz", 1e6}, {"duty", 4}, {"rise", 2e-9}, {"ohms", 50}});
    d.put(Is::Line, "TL1", 9, 4, 0, {{"metres", 20}}, "RG-58, 50 \xCE\xA9").put("metres", 20);
    d.put(Is::Resistor, "R1", 17, 6, 1, {{"ohms", 1e6}});
    d.probe("start", 3, 3), d.probe("end", 14, 3);
    d.wire("V1.+ 0,3 TL1.a"), d.wire("TL1.b 17,3 R1.1"), d.wire("V1.- 0,9 17,9 R1.2"), d.wire("TL1.a0 6,9"), d.wire("TL1.b0 12,9");
    d.ground(0, 9);
    d.set("window", 1e-6), d.set("speed", 2.5e-7), d.set("from", 1e5), d.set("to", 1e8);
    return d.done();
}

// ---- Power ------------------------------------------------------------------------------------------------------------------
Sheet mains() {
    Draft d("A power supply", "From the mains to 5 V: a transformer, four diodes that turn every half-wave the same way, a capacitor that fills the gaps, a regulator that removes the ripple.\n"
                              "Try: make C1 smaller until the regulator runs out of voltage. Take away its heat sink (62 K/W) and it switches itself off.");
    d.put(Is::Sine, "V1", 0, 8, 0, {}, "Mains 230 V, 50 Hz");
    d.put(Is::Fuse, "F1", 4, 4, 0, {{"amps", 0.5}});
    d.put(Is::Transformer, "TR1", 10, 8, 0, {}, "Mains 230 V to 12 V, 10 VA");
    d.put(Is::Diode, "D1", 18, 4, 3, {}, "1N4007"), d.put(Is::Diode, "D2", 18, 13, 3, {}, "1N4007"), d.put(Is::Diode, "D3", 23, 4, 3, {}, "1N4007"), d.put(Is::Diode, "D4", 23, 13, 3, {}, "1N4007");
    d.put(Is::Electrolytic, "C1", 28, 8, 1, {{"farads", 2.2e-3}, {"volts", 35}});
    d.put(Is::Regulator, "U1", 34, 2, 0, {{"rise", 10}}, "7805").put("rise", 10);
    d.put(Is::Capacitor, "C2", 40, 8, 1, {{"farads", 1e-7}});
    d.put(Is::Resistor, "R1", 45, 8, 1, {{"ohms", 10}, {"watts", 25}}, "25 W aluminium case");
    d.probe("raw", 27, 2), d.probe("out", 42, 2);
    d.wire("V1.+ 0,4 F1.1"), d.wire("F1.2 8,4 TR1.1a"), d.wire("V1.- 0,12 8,12 TR1.1b");
    d.wire("TR1.2a 14,6 14,7 18,7"), d.wire("TR1.2b 14,10 14,9 23,9");
    d.wire("D1.A D2.K"), d.wire("D3.A D4.K"), d.wire("D1.K U1.in"), d.wire("28,2 C1.+"), d.wire("C1.- 28,15"), d.wire("D2.A 45,15 R1.2");
    d.wire("U1.gnd 34,15"), d.wire("U1.out 45,2 R1.1"), d.wire("40,2 C2.1"), d.wire("C2.2 40,15");
    d.ground(34, 15);
    d.set("window", 0.1), d.set("speed", 0.05);
    return d.done();
}

Sheet buck() {
    Draft d("A step-down converter", "The transistor lets the 12 V through for 4.5 of every 10 microseconds. The coil keeps its current flowing in between, through the diode, and the capacitor smooths it: 5 V, with little lost as heat.\n"
                                     "Try: turn the duty of V2. Compare what V1 gives with what R1 takes.");
    d.put(Is::Supply, "V1", 0, 8, 0, {{"volts", 12}, {"amps", 5}});
    d.put(Is::Pmos, "Q1", 8, 3, 5, {{"rise", 20}}, "IRF9540N").put("rise", 20);
    d.put(Is::Generator, "V2", 8, 10, 0, {{"low", 0}, {"high", 12}, {"hertz", 1e5}, {"duty", 55}, {"rise", 5e-8}, {"ohms", 5}});
    d.put(Is::Diode, "D1", 13, 8, 3, {}, "1N5819");
    d.put(Is::Inductor, "L1", 16, 2, 0, {{"start", 0.9}}, "Power inductor 100 \xC2\xB5H").trace = kTraceAmps;
    d.put(Is::Electrolytic, "C1", 21, 8, 1, {{"farads", 1e-4}, {"start", 4.9}}, "Low ESR, 25 V").put("start", 4.9);
    d.put(Is::Resistor, "R1", 26, 8, 1, {{"ohms", 5}}, "25 W aluminium case").put("ohms", 5);
    d.sheet.parts[static_cast<size_t>(d.sheet.named("L1"))].put("start", 0.9), d.sheet.parts[static_cast<size_t>(d.sheet.named("C1"))].put("farads", 1e-4);
    d.probe("switch", 13, 2), d.probe("out", 24, 2);
    d.wire("V1.+ 0,2 Q1.S"), d.wire("Q1.G V2.+"), d.wire("Q1.D L1.1"), d.wire("13,2 D1.K"), d.wire("D1.A 13,14"), d.wire("L1.2 26,2 R1.1"), d.wire("21,2 C1.+"), d.wire("C1.- 21,14"), d.wire("V2.- 8,14"), d.wire("V1.- 0,14 26,14 R1.2");
    d.ground(0, 14);
    d.set("window", 5e-5), d.set("speed", 1e-5), d.set("from", 100), d.set("to", 1e5);
    return d.done();
}

Sheet garden() {
    Draft d("A solar garden light", "By day the panel fills the supercapacitor through D1; D3 stops it at 5.1 V. The panel's voltage also keeps the transistor shut. When the sun goes, the base is pulled down and the LED comes on.\n"
                                    "Try: turn the light on the panel down to nothing, and up again.");
    d.put(Is::Solar, "PV1", 0, 8, 0, {}, "6 V, 1 W").put("light", 600);
    d.put(Is::Diode, "D1", 7, 2, 0, {}, "1N5819");
    d.put(Is::Resistor, "R1", 5, 9, 1, {{"ohms", 4700}}), d.put(Is::Resistor, "R2", 9, 4, 0, {{"ohms", 4700}});
    d.put(Is::Electrolytic, "C1", 12, 9, 1, {}, "Supercapacitor, 5.5 V").put("start", 3.6);
    d.put(Is::Zener, "D3", 16, 9, 3, {}, "1N4733A");
    d.put(Is::Pnp, "Q1", 22, 6, 6, {}, "2N3906");
    d.put(Is::Resistor, "R3", 23, 10, 1, {{"ohms", 100}});
    d.put(Is::Led, "D2", 23, 14, 1, {}, "White, 5 mm").trace = kTraceAmps;
    d.probe("store", 14, 2);
    d.wire("PV1.+ 0,2 D1.A"), d.wire("D1.K 23,2 Q1.E"), d.wire("12,2 C1.+"), d.wire("16,2 D3.K"), d.wire("5,2 R1.1"), d.wire("5,4 R2.1"), d.wire("R2.2 18,4 18,6 Q1.B"), d.wire("Q1.C R3.1"), d.wire("R3.2 D2.A"), d.wire("D2.K 23,17");
    d.wire("C1.- 12,17"), d.wire("D3.A 16,17"), d.wire("R1.2 5,17"), d.wire("PV1.- 0,17 23,17");
    d.ground(0, 17);
    d.set("window", 20.0), d.set("speed", 1.0);
    return d.done();
}

// ---- Transistors and amplifiers -------------------------------------------------------------------------------------------------
Sheet amplifier() {
    Draft d("One transistor amplifies", "R1 and R2 hold the base at 2 V, so that about 1.4 mA flow. The signal wiggles this current, and R3 (with R6 beside it) turns it into a voltage: about 4270 / 119 = 36 times the input, upside down. The 119 \xCE\xA9 are R4 and the transistor's own 19.\n"
                                        "Try: turn R4 down to 1 \xCE\xA9: far more gain, but a bent sine. The spectrum shows the overtones.");
    d.put(Is::Supply, "V1", 0, 12, 0, {{"volts", 12}});
    d.put(Is::Sine, "V2", 4, 15, 0, {{"volts", 0.05}, {"hertz", 1000}});
    d.put(Is::Electrolytic, "C1", 7, 11, 2, {{"farads", 1e-5}});
    d.put(Is::Resistor, "R1", 10, 6, 1, {{"ohms", 47e3}}), d.put(Is::Resistor, "R2", 10, 16, 1, {{"ohms", 10e3}});
    d.put(Is::Npn, "Q1", 15, 11, 0, {}, "2N3904");
    d.put(Is::Resistor, "R3", 16, 5, 1, {{"ohms", 4700}}), d.put(Is::Resistor, "R4", 16, 15, 1, {{"ohms", 100}}), d.put(Is::Resistor, "R5", 16, 19, 1, {{"ohms", 910}});
    d.put(Is::Electrolytic, "C3", 21, 19, 1, {{"farads", 1e-4}});
    d.put(Is::Electrolytic, "C2", 21, 8, 0, {{"farads", 1e-5}});
    d.put(Is::Resistor, "R6", 26, 12, 1, {{"ohms", 47e3}});
    d.probe("in", 4, 11), d.probe("out", 26, 8);
    d.wire("V1.+ 0,2 16,2 R3.1"), d.wire("10,2 R1.1"), d.wire("R1.2 10,11"), d.wire("10,11 R2.1"), d.wire("V2.+ 4,11 C1.-"), d.wire("C1.+ 10,11"), d.wire("10,11 Q1.B"), d.wire("R3.2 Q1.C"), d.wire("16,8 C2.+"), d.wire("C2.- 26,8 R6.1");
    d.wire("R4.2 C3.+"), d.wire("R5.2 16,22"), d.wire("C3.- 21,22"), d.wire("R2.2 10,22"), d.wire("V2.- 4,22"), d.wire("V1.- 0,22 26,22 R6.2");
    d.ground(0, 22);
    d.set("window", 4e-3), d.set("speed", 2e-3), d.set("settled", 1), d.set("from", 1), d.set("to", 1e7);
    return d.done();
}

Sheet pushPull() {
    Draft d("A power amplifier", "An op-amp cannot drive a loudspeaker; two transistors lend it their strength, one for each half-wave. Neither conducts below 0.6 V, so the sine has a kink where they hand over.\n"
                                 "Try: click the switch: the feedback now looks behind the transistors, and the op-amp irons the kink out. Compare the distortion in the spectrum.");
    d.put(Is::Sine, "V3", 2, 15, 0, {{"volts", 0.4}, {"hertz", 1000}});
    d.put(Is::OpAmp, "U1", 14, 12, 0, {}, "NE5532");
    d.put(Is::Npn, "Q1", 22, 9, 0, {}, "TIP31C").put("rise", 8);
    d.put(Is::Pnp, "Q2", 22, 15, 6, {}, "TIP32C").put("rise", 8);
    d.put(Is::Speaker, "LS1", 30, 13);
    d.put(Is::Resistor, "R1", 8, 11, 0, {{"ohms", 1000}}), d.put(Is::Resistor, "R2", 16, 2, 0, {{"ohms", 10e3}});
    d.put(Is::Changeover, "S1", 21, 2, 0, {{"on", 1}});
    d.probe("in", 3, 13), d.probe("out", 25, 12);
    d.label("+12V", 14, 10), d.label("-12V", 14, 14), d.label("+12V", 23, 7), d.label("-12V", 23, 17);
    d.wire("V3.+ U1.in+"), d.wire("R1.2 U1.in-"), d.wire("R1.1 5,11"), d.wire("11,11 11,2 R2.1"), d.wire("R2.2 S1.common"), d.wire("S1.b 23,4 18,4 18,12"), d.wire("S1.a 28,1 LS1.+");
    d.wire("U1.out 19,12 19,9 Q1.B"), d.wire("19,12 19,15 Q2.B"), d.wire("Q1.E Q2.E"), d.wire("23,12 LS1.+");
    d.ground(2, 17), d.ground(5, 11), d.ground(28, 14);
    twoSupplies(d, 38, 8, 12.0, "+12V", "-12V");
    d.set("window", 2e-3), d.set("speed", 1e-3), d.set("from", 10), d.set("to", 1e6);
    return d.done();
}

Sheet opAmp() {
    Draft d("An op-amp amplifier", "The op-amp turns its output until both inputs agree: that takes 1 + R2 / R1 = 11 times the input, whatever the op-amp's own gain is.\n"
                                   "Try: raise the frequency to 100 kHz: an LM358 is not fast enough. The response below shows its limit, 0.7 MHz / 11 = 64 kHz.");
    d.put(Is::Sine, "V1", 3, 11, 0, {{"volts", 0.3}, {"hertz", 1000}});
    d.put(Is::OpAmp, "U1", 12, 8, 0, {}, "LM358");
    d.put(Is::Resistor, "R1", 4, 3, 0, {{"ohms", 1000}}), d.put(Is::Resistor, "R2", 12, 3, 0, {{"ohms", 10e3}}), d.put(Is::Resistor, "R3", 21, 11, 1, {{"ohms", 10e3}});
    d.probe("in", 5, 9), d.probe("out", 19, 8);
    d.label("+9V", 12, 6), d.label("-9V", 12, 10);
    d.wire("V1.+ U1.in+"), d.wire("U1.in- 8,7 8,3"), d.wire("R1.2 R2.1"), d.wire("R1.1 1,3"), d.wire("R2.2 17,3 17,8"), d.wire("U1.out 21,8 R3.1");
    d.ground(1, 3), d.ground(3, 13), d.ground(21, 13);
    twoSupplies(d, 29, 6, 9.0, "+9V", "-9V");
    d.set("window", 4e-3), d.set("speed", 2e-3), d.set("from", 100), d.set("to", 1e7), d.set("tab", 2);
    return d.done();
}

Sheet tracer() {
    Draft d("The curves of a transistor", "The base gets 20 \xC2\xB5""A, and the collector's voltage is turned from 0 to 10 V below. From 0.2 V on the collector carries its 160 times as much, almost whatever the voltage: a source of current.\n"
                                          "Try: give I1 other currents. Sweep the temperature instead.");
    d.put(Is::CurrentSource, "I1", 4, 10, 0, {{"amps", 2e-5}});
    d.put(Is::Npn, "Q1", 10, 8, 0, {}, "2N3904");
    d.put(Is::Ammeter, "AM1", 14, 4, 2);
    d.put(Is::Supply, "V1", 18, 8, 0, {{"volts", 5}});
    d.wire("I1.out Q1.B"), d.wire("Q1.C 11,4 AM1.2"), d.wire("AM1.1 18,4 V1.+"), d.wire("Q1.E 11,13"), d.wire("I1.in 4,13 18,13 V1.-");
    d.ground(11, 13);
    d.set("window", 1.0), d.set("speed", 1.0), d.set("tab", 3), d.set("low", 0), d.set("high", 10);
    d.sheet.setOption("sweep", "V1.volts");
    return d.done();
}

// ---- Oscillators ---------------------------------------------------------------------------------------------------------------------
Sheet flipFlop() {
    Draft d("Two transistors take turns", "Whichever transistor conducts keeps the other one shut through its capacitor, until that has charged over 47 k\xCE\xA9, a little less than 0.69 R C = 0.32 s. Then they change places.\n"
                                          "Try: make one capacitor smaller: one LED flashes shorter.");
    d.put(Is::Battery, "BT1", 2, 10, 0, {}, "4 AA cells");
    d.put(Is::Resistor, "R1", 7, 4, 1, {{"ohms", 470}}), d.put(Is::Resistor, "R4", 21, 4, 1, {{"ohms", 470}});
    d.put(Is::Led, "D1", 7, 8, 1), d.put(Is::Led, "D2", 21, 8, 1, {}, "Green, 5 mm");
    d.put(Is::Resistor, "R2", 10, 6, 1, {{"ohms", 47e3}}), d.put(Is::Resistor, "R3", 18, 6, 1, {{"ohms", 43e3}});
    d.put(Is::Electrolytic, "C1", 13, 10, 0, {{"farads", 1e-5}}), d.put(Is::Electrolytic, "C2", 13, 12, 2, {{"farads", 1e-5}});
    d.put(Is::Npn, "Q1", 8, 14, 4, {}, "2N3904"), d.put(Is::Npn, "Q2", 20, 14, 0, {}, "2N3904");
    d.probe("left", 7, 11, true), d.probe("base", 16, 14);
    d.wire("BT1.+ 2,2 21,2"), d.wire("10,2 R2.1"), d.wire("18,2 R3.1"), d.wire("D1.K Q1.C"), d.wire("D2.K Q2.C"), d.wire("D1.K C1.+"), d.wire("C1.- 16,10 16,14 Q2.B"), d.wire("Q2.C C2.+"), d.wire("C2.- 10,12 Q1.B"), d.wire("R2.2 10,12"),
        d.wire("R3.2 18,14"), d.wire("Q1.E 7,18"), d.wire("Q2.E 21,18 2,18 BT1.-");
    d.ground(2, 18);
    d.set("window", 3.0), d.set("speed", 1.0);
    return d.done();
}

Sheet wien() {
    Draft d("A sine from nothing", "Around 1.6 kHz the two R C pairs hand a third of the output back in step. With a gain above 3 the smallest disturbance grows into a sine; the diodes lower the gain as it does, so that it stays one.\n"
                                   "Try: restart it and watch it grow. Without the diodes the op-amp cuts it off.");
    d.put(Is::OpAmp, "U1", 14, 8, 0, {}, "TL072");
    d.put(Is::Capacitor, "C1", 16, 13, 2, {{"farads", 1e-8}}), d.put(Is::Resistor, "R3", 12, 13, 2, {{"ohms", 10e3}});
    d.put(Is::Resistor, "R4", 9, 16, 1, {{"ohms", 10e3}}), d.put(Is::Capacitor, "C2", 6, 16, 1, {{"farads", 1e-8}});
    d.put(Is::Resistor, "R1", 7, 3, 0, {{"ohms", 10e3}}), d.put(Is::Resistor, "R2", 13, 3, 0, {{"ohms", 15e3}}), d.put(Is::Resistor, "R5", 19, 3, 0, {{"ohms", 10e3}});
    d.put(Is::Diode, "D1", 19, 0), d.put(Is::Diode, "D2", 19, -4, 2);
    d.probe("out", 21, 8);
    d.label("+9V", 14, 6), d.label("-9V", 14, 10);
    d.wire("U1.out 21,8 21,-4 D2.A"), d.wire("R5.2 21,3"), d.wire("D1.K 21,0"), d.wire("D2.K 17,-4 17,3 R5.1"), d.wire("D1.A 17,0"), d.wire("R2.2 R5.1"), d.wire("R1.2 R2.1"), d.wire("10,3 10,7 U1.in-"), d.wire("R1.1 4,3");
    d.wire("19,8 19,13 C1.1"), d.wire("R3.2 9,13 9,9 U1.in+"), d.wire("9,13 R4.1"), d.wire("9,13 6,13 C2.1"), d.wire("C2.2 R4.2");
    d.ground(4, 3), d.ground(9, 18);
    twoSupplies(d, 29, 6, 9.0, "+9V", "-9V");
    d.set("window", 0.02), d.set("speed", 4e-3), d.set("from", 100), d.set("to", 1e5);
    return d.done();
}

Sheet chua() {
    Draft d("Chaos: Chua's circuit", "Two op-amps make a resistance that is negative: it feeds the coil and the capacitors instead of damping them. The voltages circle one point, jump to another and back, and never repeat: chaos, as in the double pendulum.\n"
                                     "Try: turn R7 down from 2 k\xCE\xA9: first a dot, below 1.9 a loop, at 1.82 one that closes only after two turns, from 1.76 on the double scroll.");
    d.put(Is::Inductor, "L1", 2, 10, 1, {{"henries", 0.018}, {"ohms", 12}});
    d.put(Is::Capacitor, "C2", 6, 10, 1, {{"farads", 1e-7}, {"start", 0.1}}), d.put(Is::Capacitor, "C1", 14, 10, 1, {{"farads", 1e-8}});
    d.put(Is::Resistor, "R7", 10, 6, 0, {{"ohms", 1650}});
    d.put(Is::OpAmp, "U1", 22, 8, 0, {}, "TL072"), d.put(Is::OpAmp, "U2", 36, 8, 0, {}, "TL072");
    d.put(Is::Resistor, "R1", 22, 12, 0, {{"ohms", 220}}), d.put(Is::Resistor, "R2", 22, 4, 0, {{"ohms", 220}}), d.put(Is::Resistor, "R3", 15, 2, 0, {{"ohms", 2200}});
    d.put(Is::Resistor, "R4", 36, 12, 0, {{"ohms", 22e3}}), d.put(Is::Resistor, "R5", 36, 4, 0, {{"ohms", 22e3}}), d.put(Is::Resistor, "R6", 29, 2, 0, {{"ohms", 3300}});
    d.probe("v1", 14, 6), d.probe("v2", 6, 6);
    d.label("+9V", 22, 6), d.label("-9V", 22, 10), d.label("+9V", 36, 6), d.label("-9V", 36, 10);
    d.wire("L1.1 2,6 R7.1"), d.wire("6,6 C2.1"), d.wire("R7.2 16,6 16,9 U1.in+"), d.wire("14,6 C1.1"), d.wire("L1.2 2,13 14,13 C1.2"), d.wire("C2.2 6,13");
    d.wire("U1.out 26,8 26,4 R2.2"), d.wire("26,8 26,12 R1.2"), d.wire("R1.1 18,12 18,9"), d.wire("R2.1 18,4 18,7 U1.in-"), d.wire("R3.2 18,2 18,4"), d.wire("R3.1 12,2");
    d.wire("16,9 16,15 32,15 32,9 U2.in+"), d.wire("U2.out 40,8 40,4 R5.2"), d.wire("40,8 40,12 R4.2"), d.wire("R4.1 32,12"), d.wire("R5.1 32,4 32,7 U2.in-"), d.wire("R6.2 32,2 32,4");
    d.ground(12, 2), d.ground(6, 13), d.ground(27, 2);
    twoSupplies(d, 47, 6, 9.0, "+9V", "-9V");
    d.set("window", 0.02), d.set("speed", 4e-3), d.set("xy", 1);
    return d.done();
}

Sheet timer() {
    Draft d("A blinker with a 555", "C1 charges through R1 and R2 up to two thirds of the supply, then empties through R2 down to one third: 0.69 (R1 + 2 R2) C1 = 1.0 s.\n"
                                    "Try: turn R2. Hold RESET at ground with a wire.");
    d.put(Is::Battery, "BT1", 0, 10);
    d.put(Is::Resistor, "R1", 6, 5, 1, {{"ohms", 10e3}}), d.put(Is::Resistor, "R2", 6, 11, 1, {{"ohms", 68e3}});
    d.put(Is::Electrolytic, "C1", 6, 17, 1, {{"farads", 1e-5}}), d.put(Is::Capacitor, "C2", 20, 15, 1, {{"farads", 1e-8}});
    d.put(Is::Timer, "U1", 14, 10);
    d.put(Is::Resistor, "R3", 23, 10, 0, {{"ohms", 390}});
    d.put(Is::Led, "D1", 27, 14, 1);
    d.probe("cap", 7, 14), d.probe("out", 19, 10);
    d.wire("BT1.+ 0,2 15,2 U1.RESET"), d.wire("13,2 U1.VCC"), d.wire("6,2 R1.1"), d.wire("R1.2 R2.1"), d.wire("6,8 U1.DIS"), d.wire("R2.2 C1.+"), d.wire("6,14 8,14 8,10 U1.THR"), d.wire("8,12 U1.TRIG"), d.wire("U1.CTRL 20,12 C2.1");
    d.wire("U1.OUT R3.1"), d.wire("R3.2 27,10 D1.A"), d.wire("D1.K 27,20 0,20 BT1.-"), d.wire("C1.- 6,20"), d.wire("U1.GND 14,20"), d.wire("C2.2 20,20");
    d.ground(0, 20);
    d.set("window", 4.0), d.set("speed", 1.0);
    return d.done();
}

Sheet counter() {
    Draft d("A binary counter", "Each flip-flop turns over at every second pulse of the one before: the LEDs count in binary, 1, 2 and 4.\n"
                                "Try: raise the clock to 1 kHz and look at the scope: each output has half the frequency of the last.");
    d.put(Is::Generator, "V1", 0, 11, 0, {{"hertz", 2}});
    for (int k = 0; k < 3; ++k) {
        const int         x = 10 + 16 * k;
        const std::string n = std::to_string(k + 1), u = "U" + n;
        auto              at = [&](int dx, int y) { return std::to_string(x + dx) + "," + std::to_string(y); };
        d.put(Is::FlipFlop, u.c_str(), x, 8);
        d.put(Is::Resistor, ("R" + n).c_str(), x + 7, 4, 3, {{"ohms", 330}});
        d.put(Is::Led, ("D" + n).c_str(), x + 10, 2).trace = 0;
        d.probe(("Q" + n).c_str(), x + 5, 7, true);
        d.wire(u + "./Q " + at(4, 9) + " " + at(4, 13) + " " + at(-4, 13) + " " + at(-4, 7) + " " + u + ".D");
        d.wire(u + ".Q " + at(7, 7) + " R" + n + ".1"), d.wire("R" + n + ".2 D" + n + ".A"), d.wire("D" + n + ".K " + at(13, 2));
        d.ground(x + 13, 2);
        if (k) d.wire("U" + std::to_string(k) + "./Q " + u + ".clock");
    }
    d.wire("V1.+ U1.clock");
    d.ground(0, 13);
    d.set("window", 8.0), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

// ---- Computers --------------------------------------------------------------------------------------------------------------------------
Sheet piBlink() {
    Draft d("Raspberry Pi: an LED and a button", "GPIO18 lights the LED through 330 \xCE\xA9: 3.3 V less the LED's 1.8 V leave 4 mA. GPIO23 is held high by a resistor inside the computer; the button pulls it to ground.\n"
                                                 "Try: hold the button down. Click the computer to change its program, then press Run.");
    d.put(Is::Pi5, "PI1", 10, 12).text = R"PY(from gpiozero import LED, Button
from time import sleep

led = LED(18)
button = Button(23)   # to ground; the pull-up is inside

while True:
    led.toggle()
    print("on" if led.is_lit else "off")
    sleep(0.1 if button.is_pressed else 0.5)
)PY";
    d.put(Is::Resistor, "R1", 23, 7, 0, {{"ohms", 330}});
    d.put(Is::Led, "D1", 28, 11, 1).trace = kTraceAmps;
    d.put(Is::Button, "S1", 22, 13, 1);
    d.wire("PI1.GPIO18 R1.1"), d.wire("R1.2 28,7 D1.A"), d.wire("PI1.GPIO23 22,9 S1.1"), d.wire("2,6 0,6");
    d.ground(0, 6), d.ground(28, 13), d.ground(22, 15);
    d.probe("pin", 20, 7);
    d.set("window", 4.0), d.set("speed", 1.0);
    return d.done();
}

Sheet piThermometer() {
    Draft d("Raspberry Pi: a thermometer", "A Raspberry Pi has no analogue inputs. The MCP3008 measures for it and sends ten bits over four wires (SPI). The thermistor and R1 divide 3.3 V according to the temperature.\n"
                                           "Try: warm the thermistor above 30 \xC2\xB0""C. Let the scope show 100 \xC2\xB5s, slow the time down to 100 \xC2\xB5s a second and start again: the clock and the ten bits of the answer pass by.");
    d.put(Is::Pi4, "PI1", 10, 12).text = R"PY(from gpiozero import MCP3008, LED
from math import log
from time import sleep

adc = MCP3008(channel=0)
alarm = LED(16)

while True:
    u = adc.value               # 0 to 1: a share of 3.3 V
    r = 10000 * (1 / u - 1)     # ohms of the thermistor
    t = 1 / (1 / 298.15 + log(r / 10000) / 3950) - 273.15
    print(f"{t:.1f} degrees")
    alarm.value = t > 30
    sleep(0.5)
)PY";
    d.put(Is::Adc, "U1", 30, 8);
    d.put(Is::Thermistor, "RT1", 22, 2, 1), d.put(Is::Resistor, "R1", 22, 6, 1, {{"ohms", 10e3}});
    d.put(Is::Resistor, "R2", 23, 19, 0, {{"ohms", 330}}), d.put(Is::Led, "D1", 28, 23, 1);
    d.label("3V3", 2, 2, true), d.label("GND", 2, 6, true), d.label("MOSI", 2, 11, true), d.label("MISO", 2, 12, true), d.label("CLK", 2, 13, true), d.label("CS", 18, 13);
    d.label("3V3", 34, 4), d.label("3V3", 34, 5), d.label("GND", 34, 6), d.label("CLK", 39, 7), d.label("MISO", 39, 8), d.label("MOSI", 34, 9), d.label("CS", 34, 10), d.label("GND", 34, 11), d.label("3V3", 22, 0);
    d.wire("22,4 U1.CH0"), d.wire("PI1.GPIO16 R2.1"), d.wire("R2.2 28,19 D1.A");
    d.wire("U1.CLK 39,7"), d.wire("U1.DOUT 39,8");
    d.ground(22, 8), d.ground(28, 25);
    d.probe("sensor", 24, 4), d.probe("clock", 37, 7), d.put(Is::Probe, "data", 37, 8, 1);
    d.set("window", 5.0), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

Sheet nightLight() {
    Draft d("Arduino: a night light", "The light sensor and R1 divide 5 V; the Arduino measures the middle with ten bits. The darker it is, the longer the pulses on pin 9 are, 490 a second: the eye sees a dimmed LED.\n"
                                      "Try: make it dark (Shift and the wheel over the light sensor). Look at the pulses with a shorter window.");
    d.put(Is::Uno, "UNO1", 10, 12).text = R"INO(// The darker it gets, the brighter the LED.
const int LED = 9;

void setup() {
  pinMode(LED, OUTPUT);
  Serial.begin(9600);
}

void loop() {
  int light = analogRead(A0);          // 0 to 1023
  int level = map(light, 200, 900, 255, 0);
  level = constrain(level, 0, 255);
  analogWrite(LED, level);
  Serial.println(light);
  delay(100);
}
)INO";
    d.put(Is::Photoresistor, "RL1", -3, 11, 1, {{"lux", 100}}), d.put(Is::Resistor, "R1", -3, 16, 1, {{"ohms", 10e3}});
    d.put(Is::Resistor, "R2", 23, 10, 0, {{"ohms", 330}}), d.put(Is::Led, "D1", 28, 14, 1).trace = kTraceAmps;
    d.wire("RL1.1 UNO1.5V"), d.wire("RL1.2 R1.1"), d.wire("-3,14 UNO1.A0"), d.wire("2,10 0,10"), d.wire("UNO1.~9 R2.1"), d.wire("R2.2 28,10 D1.A");
    d.ground(0, 10), d.ground(-3, 18), d.ground(28, 16);
    d.probe("A0", -1, 14);
    d.set("window", 0.02), d.set("speed", 0.02);
    return d.done();
}

Sheet motorSpeed() {
    Draft d("Arduino: the speed of a motor", "The pin gives 20 mA, the motor wants 1.5 A: the MOSFET switches it for the Arduino. D1 carries the motor's current on in the pauses. The knob sets how long the pulses are.\n"
                                             "Try: turn the knob. Load the motor. Take D1 away and see what the MOSFET has to bear.");
    d.put(Is::Uno, "UNO1", 10, 12).text = R"INO(void setup() {
  pinMode(9, OUTPUT);
}

void loop() {
  int knob = analogRead(A0);      // 0 to 1023
  analogWrite(9, knob / 4);       // 0 to 255
  delay(20);
}
)INO";
    d.put(Is::Pot, "RV1", -4, 13, 5, {{"turn", 60}});
    d.put(Is::Resistor, "R1", 22, 10, 0, {{"ohms", 150}}), d.put(Is::Resistor, "R2", 25, 13, 1, {{"ohms", 10e3}});
    d.put(Is::Nmos, "Q1", 28, 10, 0, {}, "IRLZ44N");
    d.put(Is::Motor, "M1", 29, 5, 1).trace = kTraceAmps;
    d.put(Is::Diode, "D1", 36, 5, 3, {}, "1N5819");
    d.put(Is::Battery, "BT1", 41, 7, 0, {}, "4 AA cells");
    d.wire("UNO1.~9 R1.1"), d.wire("R1.2 Q1.G"), d.wire("25,10 R2.1"), d.wire("Q1.D M1.-"), d.wire("M1.- D1.A"), d.wire("M1.+ 41,3 BT1.+");
    d.wire("2,10 1,10"), d.wire("UNO1.5V -4,9 RV1.2"), d.wire("RV1.wiper 0,13 0,14 UNO1.A0");
    d.ground(1, 10), d.ground(-4, 15), d.ground(25, 15), d.ground(29, 12), d.ground(41, 9);
    d.probe("drain", 32, 7);
    d.set("window", 0.02), d.set("speed", 0.02);
    return d.done();
}

Sheet motorBridge() {
    Draft d("Arduino: forwards and backwards", "Four transistors in the driver connect the motor either way round. The Arduino only says which: IN1 high, IN2 low is forwards; both high brakes.\n"
                                               "Try: replace a digitalWrite on pin 10 by analogWrite(10, 128): half the speed.");
    d.put(Is::Uno, "UNO1", 8, 12).text = R"INO(const int IN1 = 10, IN2 = 9;

void turn(bool a, bool b) {
  digitalWrite(IN1, a);
  digitalWrite(IN2, b);
}

void setup() {
  pinMode(IN1, OUTPUT);
  pinMode(IN2, OUTPUT);
  Serial.begin(9600);
}

void loop() {
  Serial.println("forwards");
  turn(HIGH, LOW);  delay(1000);
  turn(HIGH, HIGH); delay(300);    // brake
  Serial.println("backwards");
  turn(LOW, HIGH);  delay(1000);
  turn(HIGH, HIGH); delay(300);
}
)INO";
    d.put(Is::Bridge, "U1", 26, 11);
    d.put(Is::Motor, "M1", 35, 11, 1).trace = kTraceAmps | kTraceVolts;
    d.put(Is::Battery, "BT1", 41, 8, 0, {}, "4 AA cells");
    d.wire("UNO1.~10 U1.IN1"), d.wire("UNO1.~9 19,10 19,11 U1.IN2"), d.wire("UNO1.5V -2,9 -2,24 20,24 20,13 U1.EN");
    d.wire("U1.OUT1 33,10 33,9 M1.+"), d.wire("U1.OUT2 33,12 33,13 M1.-"), d.wire("U1.VM 26,4 41,4 BT1.+"), d.wire("0,11 -1,11");
    d.ground(-1, 11), d.ground(26, 15), d.ground(41, 10);
    d.set("window", 4.0), d.set("speed", 1.0);
    return d.done();
}

Sheet picoServo() {
    Draft d("Pico: a servo follows a knob", "A servo wants a pulse every 20 ms: 0.5 ms long means one end, 2.5 ms the other. The Pico measures the knob and sets the length. Its 5 V come from the USB plug.\n"
                                            "Try: turn the knob. Put a load on the servo and watch its current.");
    d.put(Is::Pico, "PICO1", 10, 12).text = R"PY(from machine import ADC, PWM, Pin
from time import sleep_ms

knob = ADC(26)
servo = PWM(Pin(21))
servo.freq(50)                       # a pulse every 20 ms

while True:
    turn = knob.read_u16() / 65535   # 0 to 1
    servo.duty_ns(int(500_000 + turn * 2_000_000))
    sleep_ms(20)
)PY";
    d.put(Is::Pot, "RV1", 21, 11, 3, {{"turn", 70}});
    d.put(Is::Servo, "SV1", 33, 19);
    d.wire("PICO1.3V3 21,6 RV1.2"), d.wire("RV1.wiper PICO1.GP26"), d.wire("PICO1.GP21 22,15 22,18 SV1.signal"), d.wire("PICO1.VBUS 28,2 28,19 SV1.+"), d.wire("SV1.- 29,20"), d.wire("18,4 20,4");
    d.ground(21, 13), d.ground(29, 20), d.ground(20, 4);
    d.probe("pulse", 25, 18);
    d.set("window", 0.1), d.set("speed", 0.1);
    return d.done();
}

Sheet distance() {
    Draft d("ESP32: how far away is it?", "The sensor sends out a chirp and holds ECHO high until it hears it again: 5.8 ms for a metre. ECHO is a 5 V signal, and the ESP32 stands 3.3 V: R1 and R2 divide it.\n"
                                          "Try: move the obstacle (Shift and the wheel over the sensor): the LED blinks faster when it is near. Watch one echo: show 20 ms at a fiftieth of the speed.");
    Part& esp = d.put(Is::Esp32, "ESP1", 10, 10, 0, {{"language", 1}});
    esp.text  = R"INO(const int TRIG = 21, ECHO = 18, LED = 23;

void setup() {
  pinMode(TRIG, OUTPUT);
  pinMode(ECHO, INPUT);
  pinMode(LED, OUTPUT);
  Serial.begin(115200);
}

float distance() {                      // in centimetres
  digitalWrite(TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG, LOW);
  unsigned long us = pulseIn(ECHO, HIGH, 30000);
  return us * 0.0343 / 2;
}

void loop() {
  float cm = distance();
  Serial.print(cm, 1);
  Serial.println(" cm");
  digitalWrite(LED, HIGH);
  delay(30);
  digitalWrite(LED, LOW);
  delay(constrain((int)(cm * 10), 50, 1000));
}
)INO";
    d.put(Is::Ultrasonic, "US1", 32, 8);
    d.put(Is::Resistor, "R1", 24, 12, 1, {{"ohms", 1000}}), d.put(Is::Resistor, "R2", 24, 17, 1, {{"ohms", 2000}});
    d.put(Is::Resistor, "R3", 22, 1, 0, {{"ohms", 220}}), d.put(Is::Led, "D1", 27, 1);
    d.label("5V", 2, 17, true), d.label("5V", 27, 6, true);
    d.wire("27,6 US1.VCC"), d.wire("ESP1.D21 US1.TRIG"), d.wire("US1.ECHO 24,9 R1.1"), d.wire("R1.2 R2.1"), d.wire("24,14 20,14 20,9 ESP1.D18"), d.wire("ESP1.D23 19,3 19,1 R3.1"), d.wire("R3.2 D1.A"), d.wire("D1.K 31,1");
    d.ground(29, 10), d.ground(24, 19), d.ground(31, 1), d.ground(18, 16);
    d.probe("echo", 22, 14), d.probe("trig", 23, 7);
    d.set("window", 1.0), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

}  // namespace

const std::vector<Example>& examples() {
    static const std::vector<Example> all = {
        {"led", "First steps", "An LED and its resistor", "Ohm's law, and why an LED needs a resistor", led},
        {"divider", "First steps", "A voltage divider", "A potentiometer, a voltmeter and a load", divider},
        {"lowpass", "First steps", "An RC low-pass", "Charging, time constant, corner frequency", lowPass},
        {"relay", "First steps", "A transistor switches a relay", "A small current rules a large one", relay},
        {"resonance", "Waves and fields", "Resonance", "A coil and a capacitor: 1 V makes 21 V", resonance},
        {"wireless", "Waves and fields", "Power through the air", "Two coupled coils, computed from their shape", wireless},
        {"echoes", "Waves and fields", "Echoes in a cable", "A pulse at two thirds of the speed of light", echoes},
        {"mains", "Power", "A power supply", "230 V mains to 5 V: transformer, bridge, regulator", mains},
        {"buck", "Power", "A step-down converter", "12 V to 5 V with a coil and a fast switch", buck},
        {"garden", "Power", "A solar garden light", "Charges by day, shines by night", garden},
        {"amplifier", "Amplifiers", "One transistor amplifies", "The common-emitter stage, 35 times", amplifier},
        {"opamp", "Amplifiers", "An op-amp amplifier", "Feedback sets the gain; its limits in frequency", opAmp},
        {"pushpull", "Amplifiers", "A power amplifier", "Drives a loudspeaker; distortion and its cure", pushPull},
        {"tracer", "Amplifiers", "The curves of a transistor", "Collector current against voltage", tracer},
        {"multivibrator", "Oscillators", "Two transistors take turns", "The classic blinker with two LEDs", flipFlop},
        {"timer", "Oscillators", "A blinker with a 555", "The famous timer chip", timer},
        {"wien", "Oscillators", "A sine from nothing", "The Wien bridge, held by two diodes", wien},
        {"counter", "Oscillators", "A binary counter", "Three flip-flops count to seven", counter},
        {"chua", "Oscillators", "Chaos: Chua's circuit", "The double scroll of a chaotic circuit", chua},
        {"pi", "Computers", "Raspberry Pi: an LED and a button", "The first program with gpiozero", piBlink},
        {"thermometer", "Computers", "Raspberry Pi: a thermometer", "An A/D converter over SPI, and a thermistor", piThermometer},
        {"nightlight", "Computers", "Arduino: a night light", "Measures light, dims an LED with pulses", nightLight},
        {"motor", "Computers", "Arduino: the speed of a motor", "A MOSFET, a flyback diode, a knob", motorSpeed},
        {"bridge", "Computers", "Arduino: forwards and backwards", "A motor driver with four transistors", motorBridge},
        {"servo", "Computers", "Pico: a servo follows a knob", "MicroPython, pulses of 0.5 to 2.5 ms", picoServo},
        {"distance", "Computers", "ESP32: how far away is it?", "An ultrasonic sensor and a level divider", distance},
    };
    return all;
}
const Example* exampleNamed(const std::string& key) {
    for (const Example& e : examples())
        if (key == e.key) return &e;
    return nullptr;
}

}  // namespace ckt
