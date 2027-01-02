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
    Draft d("Raspberry Pi: an LED, a button", "GPIO18 lights the LED through 330 \xCE\xA9: 3.3 V less the LED's 1.8 V leave 4 mA. GPIO23 is held high by a resistor inside the computer; the button pulls it to ground.\n"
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

// A Raspberry Pi as a real one comes up: with Linux, a service of its own, a table for cron and a prompt.
Sheet piLinux() {
    Draft d("Raspberry Pi: Linux at the prompt", "This Raspberry Pi comes up as a real one does: with Linux and its prompt. A service of its own lets the first LED beat, cron writes a line every minute, "
                                                    "and the console waits for what you type.\n"
                                                    "Try: click into the console and type  systemctl status heartbeat  or  pinctrl set 27 op dh  or  bash watch.sh  and hold the button (Ctrl+C ends it). "
                                                    "python3 main.py  starts the program; sudo systemctl stop heartbeat, ls -l, cat minutes.log, top, sudo reboot: it answers as Raspberry Pi OS does.");
    Part& p = d.put(Is::Pi4, "PI1", 24, 12, 0, {{"prompt", 1.0}});
    p.text  = R"PY(# This Raspberry Pi starts with its prompt. Type: python3 main.py
from gpiozero import LED, Button
from signal import pause

led = LED(27)
button = Button(22)    # to ground; the pull-up is inside

button.when_pressed = led.on
button.when_released = led.off
print("Hold the button: the second LED lights. Ctrl+C ends this.")
pause()
)PY";
    p.files.put("heartbeat.py", R"PY(# systemd starts this when the Raspberry Pi has come up: see /etc/systemd/system/heartbeat.service
from gpiozero import LED
from time import sleep

led = LED(17)
beats = 0
while True:
    for pause in (0.1, 0.1, 0.1, 0.7):    # two short flashes, then a rest
        led.toggle()
        sleep(pause)
    beats += 1
    if beats % 10 == 0:
        print(beats, "beats", flush=True)  # what a service prints goes into the journal: journalctl -u heartbeat
)PY");
    p.files.put("watch.sh", R"SH(#!/bin/bash
# Says every second how the Raspberry Pi is. Start it with: bash watch.sh (Ctrl+C ends it)
trap 'echo; echo "watched for $SECONDS s"; exit' INT
pinctrl set 22 ip pu    # the button goes to ground: the pin is pulled up inside
while true; do
    temp=$(vcgencmd measure_temp | cut -d= -f2)
    if pinctrl get 22 | grep -q ' lo '; then button=down; else button=up; fi
    echo "$(date +%T)  $temp  load $(cut -d' ' -f1 /proc/loadavg)  button $button"
    sleep 1
done
)SH");
    p.files.put("/etc/systemd/system/heartbeat.service", "[Unit]\nDescription=A heartbeat on GPIO17\n\n[Service]\nExecStart=/usr/bin/python3 /home/pi/heartbeat.py\nRestart=on-failure\nUser=pi\n\n"
                                                         "[Install]\nWantedBy=multi-user.target\n");
    p.files.put("/etc/systemd/system/multi-user.target.wants/heartbeat.service", "/etc/systemd/system/heartbeat.service\n");  // (sudo systemctl enable heartbeat)
    p.files.put("/var/spool/cron/crontabs/pi", "# m h  dom mon dow   command\n* * * * * date >> /home/pi/minutes.log\n");    // (crontab -e)
    d.put(Is::Resistor, "R1", 10, 7, 0, {{"ohms", 330}}), d.put(Is::Led, "D1", 6, 11, 1).trace = kTraceAmps;
    d.put(Is::Resistor, "R2", 11, 10, 0, {{"ohms", 330}}), d.put(Is::Led, "D2", 9, 14, 1, {{"colour", 1}});
    d.put(Is::Button, "S1", 13, 15, 1);
    d.wire("PI1.GPIO17 R1.2"), d.wire("R1.1 6,7 D1.A"), d.wire("PI1.GPIO27 14,8 14,10 R2.2"), d.wire("R2.1 D2.A"), d.wire("PI1.GPIO22 15,9 15,13 S1.1"), d.wire("32,4 34,4");
    d.ground(6, 13), d.ground(9, 16), d.ground(13, 17), d.ground(34, 4);
    d.probe("beat", 15, 7);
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
    Draft d("Arduino: forwards and back", "Four transistors in the driver connect the motor either way round. The Arduino only says which: IN1 high, IN2 low is forwards; both high brakes.\n"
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

// ---- Computers with displays, sensors and other modules ----------------------------------------------------------------
Sheet weather() {
    Draft d("Pico: a weather station", "Two wires carry it all: over SDA and SCL the Pico asks the sensor for its raw numbers, turns them into degrees, percent and hectopascals, and sends the display its picture, dot by dot. Each chip has an address of its own.\n"
                                       "Try: turn the temperature (Shift and the wheel over the purple sensor) and watch the curve. Click the Pico and look under Buses at what is being said. To see the single bits, let the scope show 0.2 ms at a thousandth of the speed.");
    d.put(Is::Pico, "PICO1", 10, 12).text = R"PY(# Temperature, humidity and air pressure on a small display.
from machine import Pin, I2C
from time import sleep
from bme280_float import BME280
from ssd1306 import SSD1306_I2C

i2c = I2C(0, sda=Pin(20), scl=Pin(21), freq=400_000)
print("On the bus:", [hex(a) for a in i2c.scan()])

sensor = BME280(i2c=i2c)
screen = SSD1306_I2C(128, 64, i2c)
curve = []                               # the latest temperatures

while True:
    t, p, h = sensor.read_compensated_data()
    curve = (curve + [t])[-128:]
    low = min(curve) - 0.5
    high = max(curve) + 0.5
    screen.fill(0)
    screen.text("%.1f C" % t, 0, 0)
    screen.text("%3.0f %%" % h, 88, 0)
    screen.text("%.0f hPa" % (p / 100), 0, 12)
    for x, v in enumerate(curve):
        screen.pixel(x, int(63 - 38 * (v - low) / (high - low)), 1)
    screen.show()
    sleep(0.05)
)PY";
    d.put(Is::Oled, "U1", 36, 9), d.put(Is::Climate, "U2", 36, 21, 0, {{"celsius", 21.5}});
    d.wire("PICO1.3V3 22,6 22,1 35,1 U1.VCC"), d.wire("22,6 22,18 U2.VCC");
    d.wire("PICO1.GP21 24,15 24,0 37,0 U1.SCL"), d.wire("24,15 24,22 U2.SCL");
    d.wire("PICO1.GP20 26,16 26,-1 39,-1 U1.SDA"), d.wire("26,16 26,24 U2.SDA");
    d.wire("U1.GND 33,2 31,2"), d.wire("U2.GND 30,20"), d.wire("2,4 1,4");
    d.ground(31, 2), d.ground(30, 20), d.ground(1, 4);
    d.probe("SCL", 24, 12), d.probe("SDA", 26, 9);
    d.set("window", 1.0), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

Sheet wallClock() {
    Draft d("Arduino: a clock", "The clock chip has a crystal and a battery of its own: it knows the time even when the Arduino was off. The display makes the letters by itself; the program only tells it which.\n"
                                "Try: turn the screw for the contrast (Shift and the wheel over the display). Pick the clock and let its battery have been empty: the program then sets it to the time at which it was compiled.");
    d.put(Is::Uno, "UNO1", 10, 12, 4).text = R"INO(#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <RTClib.h>

LiquidCrystal_I2C lcd(0x27, 16, 2);
RTC_DS3231 rtc;
const char* const DAYS[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

void setup() {
  lcd.init();
  lcd.backlight();
  if (!rtc.begin()) {
    lcd.print("No clock found");
    while (true) delay(10);
  }
  if (rtc.lostPower()) rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
}

void loop() {
  DateTime now = rtc.now();
  char line[17];
  snprintf(line, sizeof line, "%02d:%02d:%02d  ", now.hour(), now.minute(), now.second());
  lcd.setCursor(0, 0);
  lcd.print(line);
  lcd.print(rtc.getTemperature(), 1);
  lcd.print(" C");
  snprintf(line, sizeof line, "%s %02d.%02d.%04d", DAYS[now.dayOfTheWeek()], now.day(), now.month(), now.year());
  lcd.setCursor(0, 1);
  lcd.print(line);
  delay(200);
}
)INO";
    d.put(Is::TextLcd, "U1", 36, 8), d.put(Is::Clock, "U2", 32, 22);
    d.wire("UNO1.5V 20,9 20,7 U1.VCC"), d.wire("20,9 20,25 U2.VCC");
    d.wire("UNO1.A4 22,18 22,9 U1.SDA"), d.wire("22,18 22,23 U2.SDA");
    d.wire("UNO1.A5 23,19 23,11 U1.SCL"), d.wire("23,19 23,21 U2.SCL");
    d.wire("U1.GND 23,5"), d.wire("U2.GND 26,27"), d.wire("2,5 1,5");
    d.ground(23, 5), d.ground(26, 27), d.ground(1, 5);
    d.probe("SDA", 22, 14);
    d.set("window", 2.0), d.set("speed", 1.0);
    return d.done();
}

Sheet powerMeter() {
    Draft d("ESP32: how much does it draw?", "All current to the lamp and the motor flows through a tenth of an ohm in the sensor. From the few millivolts that are left there the chip works out amps, and with the voltage behind it watts.\n"
                                             "Try: click the switch and watch the current as the motor starts. Brake the motor (Shift and the wheel over it): it draws more, not less.");
    Part& esp = d.put(Is::Esp32, "ESP1", 10, 10, 0, {{"language", 1}});
    esp.text  = R"INO(#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Adafruit_INA219.h>

Adafruit_SSD1306 screen(128, 64, &Wire, -1);
Adafruit_INA219 meter;
float energy = 0;                              // watt-seconds
unsigned long last = 0;

void setup() {
  Serial.begin(115200);
  if (!screen.begin(SSD1306_SWITCHCAPVCC, 0x3C) || !meter.begin()) {
    Serial.println("A module does not answer");
    while (true) delay(10);
  }
  screen.setTextColor(SSD1306_WHITE);
}

void line(int y, float value, int digits, const char* unit) {
  screen.setCursor(4, y);
  screen.print(value, digits);
  screen.print(" ");
  screen.print(unit);
}

void loop() {
  float volts = meter.getBusVoltage_V();
  float amps = meter.getCurrent_mA() / 1000;
  unsigned long now = millis();
  energy += volts * amps * (now - last) / 1000.0;
  last = now;
  screen.clearDisplay();
  screen.setTextSize(2);
  line(0, volts, 2, "V");
  line(18, amps, 3, "A");
  line(36, volts * amps, 2, "W");
  screen.setTextSize(1);
  line(56, energy, 1, "J so far");
  screen.display();
  Serial.println(amps, 3);
  delay(50);
}
)INO";
    d.put(Is::Oled, "U1", 36, 9, 0, {{"colour", 1}}), d.put(Is::Power, "U2", 30, 23);
    d.wire("ESP1.3V3 20,17 20,1 35,1 U1.VCC"), d.wire("20,17 20,20 U2.VCC");
    d.wire("ESP1.D22 22,4 22,0 37,0 U1.SCL"), d.wire("22,4 22,24 U2.SCL");
    d.wire("ESP1.D21 23,7 23,-1 39,-1 U1.SDA"), d.wire("23,7 23,26 U2.SDA");
    d.wire("U1.GND 33,2 31,2"), d.wire("U2.GND 24,22"), d.wire("ESP1.GND 19,16 19,18");
    d.ground(31, 2), d.ground(24, 22), d.ground(19, 18);
    d.put(Is::Supply, "V1", 52, 22, 0, {{"volts", 12}, {"amps", 5}});
    d.put(Is::Lamp, "LA1", 40, 29, 1, {}, "Car lamp 12 V, 5 W");
    d.put(Is::Switch, "S1", 45, 25), d.put(Is::Motor, "M1", 48, 29, 1, {}, "Fan motor 12 V").trace = kTraceAmps;
    d.wire("U2.VIN+ 37,21 37,18 52,18 V1.+"), d.wire("U2.VIN- 43,25 S1.1"), d.wire("40,25 40,27 LA1.1"), d.wire("S1.2 48,25 48,27 M1.+");
    d.ground(40, 31), d.ground(48, 31), d.ground(52, 24);
    d.set("window", 2.0), d.set("speed", 1.0);
    return d.done();
}

Sheet level() {
    Draft d("Raspberry Pi: it keeps itself level", "The sensor feels where down is, the program works out by how much it is tilted, and two servos lean against it. The servo board makes the pulses all by itself, so that the Raspberry Pi only has to say how long they are to be.\n"
                                                   "Try: tilt the sensor (Shift and the wheel over it) and watch the two arms. The servos have a supply of their own: join V+ to the 5 V of the Raspberry Pi instead, and see what it says.");
    d.put(Is::Pi4, "PI1", 10, 14, 4).text = R"PY(import math
import time
from mpu6050 import mpu6050
from adafruit_servokit import ServoKit

sensor = mpu6050(0x68)
kit = ServoKit(channels=16)
for k in (0, 1):                         # these servos turn from 0.5 ms (0 degrees) to 2.5 ms (180)
    kit.servo[k].set_pulse_width_range(500, 2500)

def limited(angle):
    return max(0, min(180, angle))

while True:
    a = sensor.get_accel_data()          # m/s2 along three axes: at rest, 9.81 upwards
    roll = math.degrees(math.atan2(a["y"], a["z"]))
    pitch = math.degrees(math.atan2(-a["x"], math.hypot(a["y"], a["z"])))
    kit.servo[0].angle = limited(90 - roll)
    kit.servo[1].angle = limited(90 - pitch)
    print(f"roll {roll:6.1f}   pitch {pitch:6.1f}")
    time.sleep(0.05)
)PY";
    d.put(Is::Motion, "U1", 32, 9, 0, {{"roll", 25}, {"pitch", -15}}), d.put(Is::Servos16, "U2", 32, 27);
    d.wire("PI1.3V3 27,4"), d.wire("25,4 25,22 U2.VCC");
    d.wire("PI1.GPIO3 21,6 21,8 U1.SCL"), d.wire("21,8 21,26 U2.SCL");
    d.wire("PI1.GPIO2 23,5 23,10 U1.SDA"), d.wire("23,10 23,28 U2.SDA");
    d.wire("U1.GND 26,6"), d.wire("U2.GND 26,24"), d.wire("18,8 19,8");
    d.ground(26, 6), d.ground(26, 24), d.ground(19, 8);
    d.put(Is::Servo, "SV1", 48, 19), d.put(Is::Servo, "SV2", 48, 27);
    d.put(Is::Supply, "V1", 43, 36, 0, {{"volts", 5}, {"amps", 3}});
    d.wire("U2.0 40,19 40,18 SV1.signal"), d.wire("U2.1 39,20 39,26 SV2.signal");
    d.wire("V1.+ 43,27 SV2.+"), d.wire("43,27 43,19 SV1.+"), d.wire("43,34 38,34 38,37 25,37 25,32 U2.V+");
    d.ground(45, 20), d.ground(45, 28), d.ground(43, 38);
    d.probe("roll", 42, 18), d.probe("pitch", 41, 26);
    d.set("window", 0.1), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

Sheet runningLight() {
    Draft d("Arduino: eight LEDs on two wires", "The Nano sends one byte at a time, and the chip sets its eight pins to it: bit by bit. It pulls down well but up only weakly, so that each LED hangs between 5 V and its pin: a 0 lights it.\n"
                                                "Try: change what the program shows, for example to a number that counts up. Give the chip another address and look under Buses at what comes of it.");
    d.put(Is::Nano, "NANO1", 10, 11, 4).text = R"INO(#include <Wire.h>

const byte CHIP = 0x20;                // its address on the bus

void show(byte lights) {               // a 1 means: this LED shines
  Wire.beginTransmission(CHIP);
  Wire.write(~lights);                 // the pins pull down: a 0 lights an LED
  Wire.endTransmission();
}

void setup() {
  Wire.begin();
}

void loop() {
  for (int i = 0; i < 8; i++) {
    show(1 << i);
    delay(70);
  }
  for (int i = 6; i > 0; i--) {
    show(1 << i);
    delay(70);
  }
}
)INO";
    d.put(Is::Expander, "U1", 30, 12);
    d.wire("NANO1.5V 24,15 24,8 U1.VCC"), d.wire("NANO1.A5 U1.SCL"), d.wire("NANO1.A4 23,11 23,14 U1.SDA");
    d.wire("U1.GND 25,10"), d.wire("NANO1.GND 19,17");
    d.ground(25, 10), d.ground(19, 17);
    static const int kColumn[8] = {35, 36, 37, 38, 38, 37, 36, 35};
    static const int kColours[8] = {0, 1, 2, 3, 4, 3, 2, 1};
    static const double kVolts[8] = {1.9, 2.0, 2.0, 2.1, 3.0, 2.1, 2.0, 2.0};
    for (int k = 0; k < 8; ++k) {
        const int         row = 4 * k - 3;
        const std::string n = std::to_string(k + 1), y = std::to_string(row), c = std::to_string(kColumn[k]);
        d.put(Is::Led, ("D" + n).c_str(), 43, row, 2, {{"colour", kColours[k]}, {"volts", kVolts[k]}});
        d.put(Is::Resistor, ("R" + n).c_str(), 48, row, 0, {{"ohms", 470}});
        d.wire("U1.P" + std::to_string(k) + " " + c + "," + std::to_string(8 + k) + " " + c + "," + y + " D" + n + ".K");
        d.wire("D" + n + ".A R" + n + ".1");
        if (k) d.wire("52," + std::to_string(row - 4) + " 52," + y);
        d.wire("R" + n + ".2 52," + y);
    }
    d.wire("52,-3 52,-5"), d.label("5V", 52, -5), d.wire("24,8 24,5"), d.label("5V", 24, 5);
    d.probe("SDA", 23, 13), d.probe("P0", 35, 2);
    d.set("window", 1.0), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

Sheet numbersToVolts() {
    Draft d("Raspberry Pi: volts from numbers", "A Raspberry Pi has no analogue pins at all. One chip makes a voltage out of each number that it is sent: a sine in steps. R1 and C1 round the steps off, and a second chip measures the result with 16 bits.\n"
                                                     "Try: look at the steps with a scope that shows 10 ms. Make C1 ten times as large: the steps vanish, but the sine becomes smaller too. Once in every period it pauses: that is how long the program measures and prints.");
    d.put(Is::PiZero, "PI1", 10, 14, 4).text = R"PY(import math
import time
import board
import adafruit_mcp4725
import adafruit_ads1x15.ads1115 as ADS
from adafruit_ads1x15.analog_in import AnalogIn

i2c = board.I2C()
dac = adafruit_mcp4725.MCP4725(i2c, address=0x62)
adc = ADS.ADS1115(i2c, data_rate=860)
back = AnalogIn(adc, ADS.P0)

N = 64                                   # so many numbers for one period
sine = [int(2048 + 1800 * math.sin(2 * math.pi * k / N)) for k in range(N)]

while True:
    for value in sine:
        dac.raw_value = value            # 0 to 4095: 0 V to 3.3 V
    print(f"measured {back.voltage:.4f} V")
)PY";
    d.put(Is::Dac12, "U1", 32, 8), d.put(Is::Volts16, "U2", 34, 26);
    d.wire("PI1.3V3 26,4 26,5 U1.VCC"), d.wire("26,5 26,21 U2.VCC");
    d.wire("PI1.GPIO3 22,6 22,9 U1.SCL"), d.wire("22,9 22,25 U2.SCL");
    d.wire("PI1.GPIO2 24,5 24,11 U1.SDA"), d.wire("24,11 24,27 U2.SDA");
    d.wire("U1.GND 27,7"), d.wire("U2.GND 28,23"), d.wire("18,8 19,8");
    d.ground(27, 7), d.ground(28, 23), d.ground(19, 8);
    d.put(Is::Resistor, "R1", 40, 8, 0, {{"ohms", 1000}}), d.put(Is::Capacitor, "C1", 44, 10, 1, {{"farads", 1e-6}});
    d.wire("U1.OUT R1.1"), d.wire("R1.2 44,8 C1.1"), d.wire("44,8 48,8 48,23 U2.A0"), d.ground(44, 12);
    d.probe("steps", 37, 8), d.probe("smooth", 46, 8);
    d.set("window", 0.1), d.set("speed", 0.1);
    return d.done();
}

// ---- Lights, displays, sensors, and two computers that talk ------------------------------------------------------------------------------------
Sheet lightRing() {
    Draft d("Arduino: a ring of light", "Three wires, 24 lights, each with a colour of its own: a chip in every light takes its 24 bits from what comes by and hands on the rest. R1 keeps sharp edges away from the first of them, C1 helps out when they all light up at once.\n"
                                        "Try: turn the knob for the brightness, and press the button for the next pattern; the scope shows what the ring draws. Then let the scope show the bits: short pulses are zeros, long ones are ones.");
    d.put(Is::Uno, "UNO1", 10, 12).text = R"INO(// 24 lights in a ring. The knob sets how bright they are, the button chooses the next pattern.
#include <Adafruit_NeoPixel.h>

const int LIGHTS = 24;
Adafruit_NeoPixel ring(LIGHTS, 6, NEO_GRB + NEO_KHZ800);
int pattern = 0;

void setup() {
  pinMode(2, INPUT_PULLUP);
  ring.begin();
}

void rainbow() {                         // once round in four seconds
  ring.rainbow(millis() * 16);
}
void comet() {                           // a head, and a tail that fades
  int head = millis() / 50 % LIGHTS;
  for (int k = 0; k < LIGHTS; k++) {
    int behind = (head - k + LIGHTS) % LIGHTS;
    ring.setPixelColor(k, ring.Color(255 >> behind, 120 >> behind, 30 >> behind));
  }
}
void clockFace() {                       // seconds in blue, minutes in green, a mark at the top
  unsigned long s = millis() / 1000;
  ring.clear();
  ring.setPixelColor(0, ring.Color(90, 0, 0));
  ring.setPixelColor(s / 60 % 60 * LIGHTS / 60, ring.Color(0, 200, 0));
  ring.setPixelColor(s % 60 * LIGHTS / 60, ring.Color(0, 60, 255));
}

void loop() {
  if (digitalRead(2) == LOW) {           // the button leads to ground
    pattern = (pattern + 1) % 3;
    while (digitalRead(2) == LOW) delay(10);
    delay(10);
  }
  ring.setBrightness(map(analogRead(A0), 0, 1023, 2, 90));
  if (pattern == 0) rainbow();
  else if (pattern == 1) comet();
  else clockFace();
  ring.show();
  delay(20);
}
)INO";
    d.put(Is::Ring, "U1", 38, 12, 0, {{"size", 3}}).trace = kTraceAmps;
    d.put(Is::Resistor, "R1", 25, 18, 0, {{"ohms", 330.0}});
    d.put(Is::Electrolytic, "C1", 26, 9, 1, {{"farads", 470e-6}, {"start", 5.0}});
    d.put(Is::Pot, "RV1", -4, 14, 5, {{"turn", 60}});
    d.put(Is::Button, "S1", 22, 22);
    d.wire("UNO1.5V 0,9 0,1 26,1 26,6 U1.VCC"), d.wire("26,6 C1.+"), d.wire("0,9 -4,9 RV1.2"), d.wire("RV1.wiper UNO1.A0");
    d.wire("UNO1.~6 20,14 20,18 R1.1"), d.wire("R1.2 U1.DIN");
    d.wire("UNO1.2 19,18 19,22 S1.1");
    d.wire("U1.GND 28,8 28,11 C1.-"), d.ground(26, 11), d.ground(-4, 16), d.wire("S1.2 24,23"), d.ground(24, 23), d.wire("UNO1.GND 1,10"), d.ground(1, 10);
    d.probe("DIN", 29, 18);
    d.set("window", 0.5), d.set("speed", 1.0);
    return d.done();
}
Sheet serialLine() {
    Draft d("Raspberry Pi and Arduino: two that talk", "The Raspberry Pi has no analog inputs, the Arduino has six. So it asks for a measurement over a serial line: TX of each side leads to RX of the other. The Arduino speaks with 5 V, and the Raspberry Pi stands 3.3 V: R1 and R2 divide it.\n"
                                                       "Try: turn the knob and read the number at the Raspberry Pi; above 2.5 V it switches the Arduino's light on. The scope shows question and answer, five times slower than they are: each byte has a start bit, eight of data and a stop bit, 104 us each. Set another speed at one side and see what arrives.");
    d.put(Is::Pi4, "PI1", 10, 14).text = R"PY(# The Raspberry Pi asks, the Arduino measures.
import serial
from time import sleep

uno = serial.Serial("/dev/serial0", 9600, timeout=1)
sleep(0.1)                       # the Arduino needs a moment to start

def ask(words):
    uno.write((words + "\n").encode())
    return uno.readline().decode(errors="replace").strip()

while True:
    answer = ask("read 0")
    if answer.isdigit():
        volts = int(answer) * 5 / 1023
        print(f"The knob gives {volts:.2f} V")
        ask("led 1" if volts > 2.5 else "led 0")
    else:
        print("No answer, but:", repr(answer))
    sleep(0.1)
)PY";
    d.put(Is::Uno, "UNO1", 46, 14, 4).text = R"INO(// Does what comes over the line: "read 0" answers with what A0 measures, "led 1" switches the light on.
#include <SoftwareSerial.h>

SoftwareSerial line(11, 10);     // RX, TX

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  line.begin(9600);
}

void loop() {
  if (!line.available()) return;
  String words = line.readStringUntil('\n');
  int n = words.substring(words.indexOf(' ') + 1).toInt();
  if (words.startsWith("read")) {
    line.println(analogRead(A0 + n));
  } else if (words.startsWith("led")) {
    digitalWrite(LED_BUILTIN, n);
    line.println("ok");
  } else {
    line.println("?");
  }
}
)INO";
    d.put(Is::Resistor, "R1", 30, 18, 0, {{"ohms", 1000.0}}), d.put(Is::Resistor, "R2", 24, 21, 1, {{"ohms", 2000.0}});
    d.put(Is::Pot, "RV1", 60, 16, 3, {{"turn", 40}});
    d.wire("PI1.GPIO14 30,7 30,10 UNO1.~11"), d.wire("UNO1.~10 34,11 34,18 R1.2"), d.wire("PI1.GPIO15 21,8 21,18 24,18 R1.1"), d.wire("24,18 R2.1");
    d.wire("UNO1.5V 60,11 RV1.2"), d.wire("RV1.wiper UNO1.A0");
    d.ground(24, 23), d.ground(60, 18), d.wire("18,13 19,13"), d.ground(19, 13);
    d.wire("UNO1.GND 55,12"), d.ground(55, 12);
    d.probe("TX", 26, 7), d.probe("RX", 21, 13);
    d.set("window", 0.02), d.set("speed", 0.2), d.set("apart", 1.0);
    return d.done();
}
Sheet warmest() {
    Draft d("Pico: three thermometers on one wire", "All three sensors hang on a single wire, which R1 lifts and everybody pulls down. Each has a number of its own from the factory: the Pico first asks who is there, then calls them one by one. The display shows the warmest, and above 30 \xC2\xB0" "C the fan starts.\n"
                                                    "Try: warm one of them up (Shift and the wheel over it). Look at the wire on the scope with a window of 2 ms: a long dip calls everybody, short ones are bits.");
    d.put(Is::Pico, "PICO1", 10, 12).text = R"PY(# The warmest of three thermometers on one wire, and a fan against the heat.
from machine import Pin
from time import sleep_ms
import onewire, ds18x20, tm1637

wire = ds18x20.DS18X20(onewire.OneWire(Pin(22)))
show = tm1637.TM1637(clk=Pin(15), dio=Pin(14))
fan = Pin(16, Pin.OUT)

sensors = wire.scan()
print(len(sensors), "thermometers:")
for s in sensors:
    print("  ", s.hex())

while True:
    wire.convert_temp()                  # all of them measure at the same time
    sleep_ms(750)
    warm = [wire.read_temp(s) for s in sensors]
    print("  ".join(["%5.1f" % t for t in warm]))
    show.temperature(round(max(warm)))
    fan.value(max(warm) > 30)
)PY";
    d.put(Is::Dallas, "U1", 31, 8, 0, {{"celsius", 19.5}, {"pull", 0.0}}), d.put(Is::Dallas, "U2", 31, 15, 0, {{"celsius", 24.0}, {"pull", 0.0}}), d.put(Is::Dallas, "U3", 31, 22, 0, {{"celsius", 21.0}, {"pull", 0.0}});
    d.put(Is::Resistor, "R1", 23, 4, 0, {{"ohms", 4700.0}});
    d.put(Is::Digits4, "U4", 12, 30);
    d.put(Is::Nmos, "Q1", 42, 24, 0, {}, "IRLZ44N"), d.put(Is::Motor, "M1", 43, 18, 1), d.put(Is::Diode, "D1", 47, 18, 3, {}, "1N4007"), d.put(Is::Battery, "BT1", 52, 18, 0, {}, "4 AA cells");
    d.wire("PICO1.3V3 21,6 21,20 U3.VCC"), d.wire("21,6 21,4 R1.1"), d.wire("21,6 U1.VCC"), d.wire("21,13 U2.VCC"), d.wire("21,20 21,25 -1,25 -1,31 U4.VCC");
    d.wire("R1.2 25,8 U1.DQ"), d.wire("25,8 25,15 U2.DQ"), d.wire("25,15 25,22 U3.DQ"), d.wire("PICO1.GP22 20,13 20,11 25,11");
    d.wire("PICO1.GP14 0,20 0,29 U4.DIO"), d.wire("PICO1.GP15 1,21 1,27 U4.CLK");
    d.wire("PICO1.GP16 23,21 23,27 36,27 36,24 Q1.G");
    d.wire("BT1.+ 52,14 43,14 M1.+"), d.wire("47,14 D1.K"), d.wire("M1.- Q1.D"), d.wire("43,21 47,21 D1.A");
    for (const auto& [x, y] : {std::pair<int, int>{28, 10}, {28, 17}, {28, 24}, {4, 33}, {43, 26}, {52, 20}}) d.ground(x, y);
    d.wire("18,14 19,14"), d.ground(19, 14);
    d.probe("wire", 25, 18);
    d.set("window", 0.05), d.set("speed", 1.0);
    return d.done();
}
Sheet dial() {
    Draft d("ESP32: an instrument on a display", "A needle, a number and a curve, drawn on 160 x 128 coloured dots. The display takes its commands over SPI: SCK beats time, MOSI carries the bits, DC says whether they are a command or a picture. The ESP32 only draws what has changed; CS is low while it speaks.\n"
                                                 "Try: turn the knob, and look under Buses at what is sent. Let the scope show the bits.");
    d.put(Is::Esp32, "ESP1", 10, 12, 0, {{"language", 1.0}}).text = R"INO(// A voltmeter with a needle, a number and the last seconds as a curve.
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>

Adafruit_ST7735 tft(5, 21, 22);          // CS, DC, reset; SPI itself is at 18 (clock) and 23 (data)
int old = 0, x = 0;

void needle(int mv, uint16_t colour) {
  float a = PI + PI * mv / 3300;
  tft.drawLine(80 + 12 * cos(a), 72 + 12 * sin(a), 80 + 50 * cos(a), 72 + 50 * sin(a), colour);
}

void setup() {
  Serial.begin(115200);
  tft.initR(INITR_BLACKTAB);
  tft.setRotation(1);                    // lying on its side, pins to the left
  tft.fillScreen(ST77XX_BLACK);
  for (int k = 0; k <= 33; k++) {        // the scale: a mark every 0.1 V
    float a = PI + PI * k / 33;
    int from = k % 5 == 0 ? 53 : 57;
    tft.drawLine(80 + from * cos(a), 72 + from * sin(a), 80 + 62 * cos(a), 72 + 62 * sin(a), k > 25 ? ST77XX_RED : ST77XX_WHITE);
  }
  tft.fillCircle(80, 72, 5, ST77XX_WHITE);
}

void loop() {
  int mv = analogReadMilliVolts(34);
  if (abs(mv - old) > 6) {
    needle(old, ST77XX_BLACK);
    needle(mv, ST77XX_YELLOW);
    tft.setTextSize(2);
    tft.setTextColor(ST77XX_CYAN, ST77XX_BLACK);
    tft.setCursor(44, 82);
    tft.print(mv / 1000.0, 2);
    tft.print(" V");
    Serial.println(mv);
    old = mv;
  }
  tft.drawFastVLine(x, 100, 28, ST77XX_BLACK);
  tft.drawPixel(x, 127 - mv / 120, ST77XX_GREEN);
  x = (x + 1) % 160;
  delay(30);
}
)INO";
    d.put(Is::Tft, "U1", 38, 12, 3);
    d.put(Is::Pot, "RV1", -4, 10, 5, {{"turn", 40}});
    d.wire("ESP1.D22 23,6 23,11 U1.RES"), d.wire("ESP1.D21 U1.DC"), d.wire("ESP1.D5 21,12 21,7 U1.CS"), d.wire("ESP1.D23 25,5 25,13 U1.MOSI"), d.wire("ESP1.D18 20,11 20,15 U1.SCK");
    d.wire("ESP1.3V3 22,19 22,17 U1.VCC"), d.wire("22,19 22,23 -8,23 -8,8 RV1.2"), d.wire("18,18 24,18 24,19 U1.GND"), d.wire("RV1.wiper 0,10 0,8 ESP1.D34");
    d.ground(24, 19), d.ground(-4, 12);
    d.probe("knob", 0, 9), d.probe("MOSI", 25, 13);
    d.set("window", 1.0), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}
Sheet speedometer() {
    Draft d("Raspberry Pi: where am I, how fast?", "The receiver listens to the satellites and tells once a second, in lines of plain text, where it is and how fast it moves. The Raspberry Pi reads them over its serial port and shows the speed on eight digits, over SPI.\n"
                                                   "Try: change the speed or the course of the receiver, and see the place move. Look under Buses at the lines that it sends: each ends with a check sum. Double-click the Raspberry Pi for the program.");
    d.put(Is::Pi4, "PI1", 10, 14).text = R"PY(# Position and speed from a GPS receiver.
import serial, pynmea2
from luma.core.interface.serial import spi, noop
from luma.core.virtual import sevensegment
from luma.led_matrix.device import max7219

digits = sevensegment(max7219(spi(port=0, device=0, gpio=noop())))
digits.text = "--------"
port = serial.Serial("/dev/serial0", 9600, timeout=1)
print("looking for satellites ...")

while True:
    line = port.readline().decode("ascii", errors="replace")
    if not line.startswith("$GPRMC"):
        continue
    m = pynmea2.parse(line)
    if m.status == "A":                  # it knows where it is
        kmh = m.spd_over_grnd * 1.852    # it speaks of knots
        digits.text = f"{kmh:9.1f}"
        print(f"{m.timestamp}  {m.latitude:.5f}, {m.longitude:.5f}  {kmh:.1f} km/h")
)PY";
    d.put(Is::Gps, "U1", 33, 10, 0, {{"latitude", 48.8584}, {"longitude", 2.2945}, {"speed", 42.0}, {"course", 60.0}, {"search", 1.0}});
    d.put(Is::Digits8, "U2", 24, 33);
    d.wire("18,4 26,4 26,7 U1.VCC"), d.wire("PI1.GPIO14 24,7 24,9 U1.RX"), d.wire("PI1.GPIO15 22,8 22,11 U1.TX");
    d.wire("PI1.GPIO10 -2,13 -2,33 U2.DIN"), d.wire("PI1.GPIO11 -4,15 -4,37 U2.CLK"), d.wire("PI1.GPIO8 20,15 20,26 0,26 0,35 U2.CS"), d.wire("21,4 21,27 7,27 7,29 U2.VCC");
    d.wire("U1.GND 27,13"), d.ground(28, 13), d.ground(9, 31), d.wire("18,13 19,13"), d.ground(19, 13);
    d.probe("TX", 25, 11);
    d.set("window", 2.0), d.set("speed", 1.0);
    return d.done();
}
Sheet runningText() {
    Draft d("Arduino: a running text", "Four LED squares of 64 dots each make a banner: behind every square is a chip that lights its rows one after the other, and hands on what is not for it. The DHT22 beside it measures warmth and damp, and says so over a single wire.\n"
                                       "Try: change the temperature of the sensor; the next text has it. Pull the sensor's wire off and see what the text says then.");
    d.put(Is::Uno, "UNO1", 10, 12).text = R"INO(// Warmth and damp as running text.
#include <MD_Parola.h>
#include <MD_MAX72xx.h>
#include <SPI.h>
#include <DHT.h>

MD_Parola banner(MD_MAX72XX::FC16_HW, 10, 4);  // chip select, four squares; the rest are the pins of SPI
DHT sensor(2, DHT22);
char words[40] = "Hello!";

void measure() {
  float t = sensor.readTemperature(), h = sensor.readHumidity();
  if (isnan(t) || isnan(h)) {
    strcpy(words, "no sensor?");
  } else {
    char warm[8], damp[8];                     // (an Arduino's sprintf knows no %f)
    dtostrf(t, 1, 1, warm);
    dtostrf(h, 1, 0, damp);
    sprintf(words, "%s C   %s %%", warm, damp);
  }
}

void setup() {
  banner.begin();
  sensor.begin();
  banner.displayScroll(words, PA_LEFT, PA_SCROLL_LEFT, 30);
}

void loop() {
  if (banner.displayAnimate()) {               // it has run through
    measure();
    banner.displayReset();
  }
}
)INO";
    d.put(Is::Banner, "U1", 44, 8), d.put(Is::Damp, "U2", 32, 20, 0, {{"celsius", 21.5}, {"percent", 45.0}});
    d.wire("UNO1.~11 U1.DIN"), d.wire("UNO1.~10 21,9 21,10 U1.CS"), d.wire("UNO1.13 23,6 23,12 U1.CLK");
    d.wire("UNO1.5V 0,9 0,1 24,1 24,4 U1.VCC"), d.wire("0,9 0,23 25,23 25,18 U2.VCC"), d.wire("UNO1.2 22,18 22,20 U2.DATA");
    d.ground(26, 6), d.ground(28, 22), d.wire("UNO1.GND 1,10"), d.ground(1, 10);
    d.probe("DATA", 22, 19);
    d.set("window", 0.01), d.set("speed", 1.0);
    return d.done();
}

}  // namespace

const std::vector<Example>& examples() {
    static std::vector<Example> all = {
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
        {"pi", "Computers", "Raspberry Pi: an LED, a button", "The first program with gpiozero", piBlink},
        {"thermometer", "Computers", "Raspberry Pi: a thermometer", "An A/D converter over SPI, and a thermistor", piThermometer},
        {"linux", "Computers", "Raspberry Pi: Linux at the prompt", "A service, cron, a shell script: the commands of Raspberry Pi OS", piLinux},
        {"nightlight", "Computers", "Arduino: a night light", "Measures light, dims an LED with pulses", nightLight},
        {"motor", "Computers", "Arduino: the speed of a motor", "A MOSFET, a flyback diode, a knob", motorSpeed},
        {"bridge", "Computers", "Arduino: forwards and back", "A motor driver with four transistors", motorBridge},
        {"servo", "Computers", "Pico: a servo follows a knob", "MicroPython, pulses of 0.5 to 2.5 ms", picoServo},
        {"distance", "Computers", "ESP32: how far away is it?", "An ultrasonic sensor and a level divider", distance},
        {"weather", "Computers with modules", "Pico: a weather station", "A climate sensor and a display on one bus", weather},
        {"clock", "Computers with modules", "Arduino: a clock", "A clock chip and a display for letters", wallClock},
        {"meter", "Computers with modules", "ESP32: how much does it draw?", "Volts, amps, watts, and a motor that starts", powerMeter},
        {"level", "Computers with modules", "Raspberry Pi: it keeps itself level", "A motion sensor and two servos", level},
        {"lights", "Computers with modules", "Arduino: eight LEDs on two wires", "One byte at a time, bit by bit", runningLight},
        {"numbers", "Computers with modules", "Raspberry Pi: volts from numbers", "A sine in steps, smoothed and measured", numbersToVolts},
        {"ring", "Lights, displays, talks", "Arduino: a ring of light", "24 lights on one wire, a knob, a button", lightRing},
        {"banner", "Lights, displays, talks", "Arduino: a running text", "Warmth and damp on 256 LEDs", runningText},
        {"dial", "Lights, displays, talks", "ESP32: an instrument", "A needle on a colour display", dial},
        {"warmest", "Lights, displays, talks", "Pico: three thermometers", "On one wire; a display, and a fan", warmest},
        {"gps", "Lights, displays, talks", "Raspberry Pi: where am I?", "A receiver for satellites, and eight digits", speedometer},
        {"talk", "Lights, displays, talks", "Raspberry Pi and Arduino", "Two computers on a serial line", serialLine},
    };
    static const bool whole = [] {
        for (const auto* more : {&letterExamples(), &cardExamples(), &lightExamples(), &controlExamples(), &infraredExamples(), &calledExamples(), &softwareExamples(), &networkExamples(), &wifiExamples()}) all.insert(all.end(), more->begin(), more->end());
        return true;
    }();
    return static_cast<void>(whole), all;
}
const Example* exampleNamed(const std::string& key) {
    for (const Example& e : examples())
        if (key == e.key) return &e;
    return nullptr;
}

}  // namespace ckt
