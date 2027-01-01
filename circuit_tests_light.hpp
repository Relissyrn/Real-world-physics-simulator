// =============================================================================
//  circuit_tests_light.hpp  -  checks of the RGB LED: its three crystals, what an
//                              eye makes of their light, and its libraries
// =============================================================================
//  A part of circuit_tests.cpp, whose helpers it uses. The crystals are held against
//  the curves and the coefficients in the makers' data sheets, their currents against
//  Kirchhoff's laws solved by halving, and the colours against the spectra, weighed
//  with the eye's sensitivities.
// =============================================================================
#pragma once

#include "circuit/light.hpp"

namespace {

const char* const kItsVolts[3] = {"vr", "vg", "vb"};
const char* const kItsLight[3] = {"lr", "lg", "lb"};

// ---- The three crystals -----------------------------------------------------------------------------------------------------------------
// The voltage from a colour's leg to the common one while 'amps' flow through it, or for a common anode the other way round.
double crystalVolts(const Part& p, int colour, double amps, double celsius = 25.0) {
    Rig r;
    r.ambient        = celsius;
    const bool anode = p.get("common") > 0.5;
    std::vector<int> at = {2, 3, 4, 0};
    at[static_cast<size_t>(colour)] = 1;
    r.add(p, at);
    r.part(Is::CurrentSource, {{"amps", amps}}, anode ? std::vector<int>{0, 1} : std::vector<int>{1, 0});
    r.nets = 4, r.rest();
    return anode ? -r.v(1) : r.v(1);
}

void testCrystals() {
    std::string bad;
    double      worst = 0.0, curve[3] = {};
    for (const Model& m : kindOf(Is::Rgb).models) {
        Part p = Rig::make(Is::Rgb, {}, m.name);
        for (int k = 0; k < 3; ++k) worst = std::max(worst, std::fabs(crystalVolts(p, k, 0.02) - p.get(kItsVolts[k]) - 0.02 * p.get("board")));
    }
    if (worst > 1e-6) bad += say(" a voltage at the rated current is %.3g V off;", worst);
    // Read off the diagrams of the WP154A4SUREQBFZGC.
    struct Point {
        int    colour;
        double ma, volts;
    };
    const Part kingbright = Rig::make(Is::Rgb, {}, "WP154A4SUREQBFZGC");
    for (const Point& q : {Point{0, 1, 1.70}, {0, 4, 1.79}, {0, 20, 1.90}, {0, 29, 1.94}, {1, 1, 2.64}, {1, 4, 2.90}, {1, 9, 3.09}, {1, 20, 3.28}, {1, 29, 3.365}, {2, 1, 2.52}, {2, 4, 2.74}, {2, 9, 2.96}, {2, 20, 3.28}, {2, 29, 3.48}})
        curve[q.colour] = std::max(curve[q.colour], std::fabs(crystalVolts(kingbright, q.colour, 1e-3 * q.ma) - q.volts));
    if (curve[0] > 0.02 || curve[1] > 0.04 || curve[2] > 0.04) bad += " a curve is not the maker's;";
    // Warmer: 2, 3 and 3 mV less for each degree at 20 mA, from the coldest to the hottest air.
    std::string slopes;
    const Part  anode = Rig::make(Is::Rgb, {}, "WP154A4SEJ3VBDZGW/CA");
    for (int k = 0; k < 3; ++k) {
        const double slope = 1e3 * (crystalVolts(anode, k, 0.02, 85.0) - crystalVolts(anode, k, 0.02, -40.0)) / 125.0;
        slopes += say(k ? ", %.2f" : "%.2f", slope);
        if (std::fabs(slope + (k ? 3.0 : 2.0)) > 0.1) bad += say(" %s: %.2f mV/K;", kCrystals[k].name, slope);
    }
    // The wrong way round: at 5 V less than 10 uA, as the sheets promise; a little further on it breaks down.
    Rig back;
    back.part(Is::Rgb, {}, {0, 0, 0, 1}), back.volts(5.0, 1);
    back.rest();
    const double leaks = -back.i(0, 3) / 3.0, seven = [&] {
        Rig r;
        r.part(Is::Rgb, {}, {0, 0, 0, 1}), r.volts(7.0, 2), r.resistor(1000.0, 2, 1);
        r.rest();
        return r.v(1);
    }();
    if (!(std::fabs(leaks) < 1e-5) || std::fabs(seven - 6.57) > 0.1) bad += say(" reversed: %.3g A at 5 V, %.3g V behind 1 k at 7 V;", leaks, seven);
    result(bad.empty(), "RGB LED: the voltages, curves and coefficients of the makers' sheets",
           bad.empty() ? say("off the maker's curves by %.0f, %.0f and %.0f mV at most; ", 1e3 * curve[0], 1e3 * curve[1], 1e3 * curve[2]) + slopes + " mV/K" : bad.substr(1));
}

// The current of a crystal behind a resistor, by halving: what a junction (n = 2), a contact and a resistor take has to add up to the supply.
double behindResistor(const Part& p, int colour, double volts, double ohms) {
    const double vt = thermalVolts(25.0), rated = p.get("amps"), v = p.get(kItsVolts[colour]) - contactVolts(kCrystals[colour], 1.0), is = rated / (std::exp(v / (2.0 * vt)) - 1.0);
    double       lo = 0.0, hi = volts / ohms;
    for (int k = 0; k < 200; ++k) {
        const double i = 0.5 * (lo + hi);
        (2.0 * vt * std::log(i / is + 1.0) + contactVolts(kCrystals[colour], i / rated) + i * ohms > volts ? hi : lo) = i;
    }
    return lo;
}

void testThreeTogether() {
    std::string bad, told;
    double      worst = 0.0;
    const double kOhms[3] = {270.0, 180.0, 390.0};
    Part p[2] = {Rig::make(Is::Rgb, {}), Rig::make(Is::Rgb, {{"common", 1.0}})};
    // Each colour behind its own resistor; a common anode is the same, mirrored.
    double amps[2][3];
    for (int anode = 0; anode < 2; ++anode) {
        Rig       r;
        const int led = r.add(p[anode], {1, 2, 3, 0});
        r.volts(anode ? -5.0 : 5.0, 4);
        for (int k = 0; k < 3; ++k) r.resistor(kOhms[k], 4, 1 + k);
        r.rest();
        for (int k = 0; k < 3; ++k) amps[anode][k] = r.i(led, k), worst = std::max(worst, off(std::fabs(amps[anode][k]), behindResistor(p[0], k, 5.0, kOhms[k])));
        const double left = r.i(led, 0) + r.i(led, 1) + r.i(led, 2) + r.i(led, 3);
        if (std::fabs(r.power()) > 1e-8 || std::fabs(left) > 1e-9) bad += say(" powers (%.1g W) or currents (%.1g A) do not add up;", r.power(), left);
    }
    for (int k = 0; k < 3; ++k)
        if (off(amps[1][k], -amps[0][k]) > 1e-9) bad += " a common anode is not the mirror image;";
    if (worst > 1e-6) bad += say(" currents are %.2g off;", worst);
    // One resistor for all three: red keeps the voltage so low that the others stay dark.
    Rig       one;
    const int led = one.add(p[0], {1, 1, 1, 2});
    one.volts(5.0, 1), one.resistor(100.0, 2, 0);
    one.rest();
    const double red = one.i(led, 0) / -one.i(led, 3);
    if (!(red > 0.99)) bad += say(" behind one resistor red takes only %.1f %%;", 100.0 * red);
    // Warm: each crystal by what it takes itself, all of them by the housing.
    Rig       hot;
    const int lamp = hot.add(p[0], {1, 2, 3, 0});
    for (int k = 0; k < 3; ++k) hot.part(Is::CurrentSource, {{"amps", 0.02}}, {1 + k, 0});
    hot.build(1.0);
    const bool ran = hot.run(400.0);
    double     watts = 0.0, most = 0.0;
    for (int k = 0; k < 3; ++k) watts += 0.02 * hot.v(1 + k);
    for (int k = 0; k < 3; ++k) most = std::max(most, 25.0 + 50.0 * watts + kCrystals[k].inner * 0.02 * hot.v(1 + k));
    if (!ran || std::fabs(hot.e.device(lamp).celsius() - most) > 0.1) bad += say(" it is %.1f degrees instead of %.1f;", hot.e.device(lamp).celsius(), most);
    const double green = hot.e.device(lamp).seen(kGreen), want = std::pow((most + 273.15) / 298.15, -1.25);
    if (std::fabs(green - want) > 1e-3) bad += say(" warm it gives %.3f of its light instead of %.3f;", green, want);
    // Too much for red: its crystal dies, the others shine on, and nobody has to wait for that.
    Rig       dies;
    const int burns = dies.add(p[0], {1, 2, 3, 0});
    dies.part(Is::CurrentSource, {{"amps", 0.5}}, {4, 0}), dies.resistor(1e5, 4, 0), dies.resistor(1e-3, 4, 1);
    for (int k = 1; k < 3; ++k) dies.part(Is::CurrentSource, {{"amps", 0.01}}, {1 + k, 0});
    dies.build(1e-2);
    double       when = -1.0;
    const Device& d   = dies.e.device(burns);
    const bool   goes = dies.run(5.0, [&] { if (when < 0.0 && d.seen(kLost) > 0.0) when = dies.e.time(); });
    if (!goes || d.seen(kLost) != 1.0 || d.seen(kRed) != 0.0 || std::fabs(d.seen(kBlue) - 0.5) > 0.03 || !d.burnt || d.fault.find("red crystal burnt out at 500 mA") == std::string::npos || dies.i(burns, 0) > 1e-6)
        bad += say(" half an ampere through red: lost %.0f, blue %.2f, ", d.seen(kLost), d.seen(kBlue)) + d.fault + ";";
    result(bad.empty(), "RGB LED: three currents, one leg; each crystal warms, and dies, by itself",
           bad.empty() ? say("%.1f, %.1f and %.1f mA as worked out; red takes %.2f %% behind one resistor; %.1f \xC2\xB0" "C after a while; red dies after %.2f s at 0.5 A", 1e3 * amps[0][0], 1e3 * amps[0][1], 1e3 * amps[0][2], 100.0 * red, most, when)
                       : bad.substr(1));
}

// ---- The eye ------------------------------------------------------------------------------------------------------------------------------
// The sensitivities of its receptors (CIE 1931) as sums of bell curves, after Wyman, Sloan and Shirley (2013); nm.
void receptors(double nm, double (&xyz)[3]) {
    auto bell = [nm](double high, double at, double left, double right) {
        const double t = (nm - at) * (nm < at ? left : right);
        return high * std::exp(-0.5 * t * t);
    };
    xyz[0] = bell(0.362, 442.0, 0.0624, 0.0374) + bell(1.056, 599.8, 0.0264, 0.0323) + bell(-0.065, 501.1, 0.0490, 0.0382);
    xyz[1] = bell(0.821, 568.8, 0.0213, 0.0247) + bell(0.286, 530.9, 0.0613, 0.0322);
    xyz[2] = bell(1.217, 437.0, 0.0845, 0.0278) + bell(0.681, 459.0, 0.0385, 0.0725);
}

void testColours() {
    std::string bad, told;
    // One candela of each as a screen's light, straight from the spectra.
    const double kPeak[3] = {632.0, 518.0, 466.0}, kWide[3] = {20.0, 32.0, 23.0}, kScreen[3][3] = {{3.2406, -1.5372, -0.4986}, {-0.9689, 1.8758, 0.0415}, {0.0557, -0.2040, 1.0570}};
    double       light[3][3] = {};
    for (int c = 0; c < 3; ++c) {
        double sum[3] = {}, xyz[3];
        for (double nm = 380.0; nm < 780.5; nm += 1.0) {
            const double t = (nm - kPeak[c]) / kWide[c], s = std::exp(-4.0 * std::log(2.0) * t * t);
            receptors(nm, xyz);
            for (int i = 0; i < 3; ++i) sum[i] += s * xyz[i];
        }
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) light[c][i] += kScreen[i][j] * sum[j] / sum[1];
    }
    // Any mix has to come out as the spectra have it.
    double      worst = 0.0;
    unsigned    seed = 7;
    const auto  any  = [&seed] { return seed = seed * 1103515245u + 12345u, (seed >> 16 & 32767) / 32767.0; };
    for (int n = 0; n < 2000; ++n) {
        const double cd[3] = {3.0 * any() * any(), 6.0 * any() * any(), 1.2 * any() * any()};
        double       c[3] = {};
        for (int i = 0; i < 3; ++i) {
            for (int k = 0; k < 3; ++k) c[i] += light[k][i] * cd[k];
            c[i] = std::max(0.0, c[i]);
        }
        const double most = std::max({c[0], c[1], c[2], 1e-12});
        const Mix    m    = mixOf(cd[0], cd[1], cd[2]);
        worst = std::max({worst, std::fabs(m.red - c[0] / most), std::fabs(m.green - c[1] / most), std::fabs(m.blue - c[2] / most), std::fabs(m.candela - cd[0] - cd[1] - cd[2])});
    }
    if (worst > 2e-3) bad += say(" a mix is %.3g off the spectra;", worst);
    // What people call them: the currents as shares of 20 mA through the LED that a new one is.
    const struct {
        double      r, g, b;
        const char* name;
    } kSaid[] = {{1, 0, 0, "red"}, {0, 1, 0, "green"}, {0, 0, 1, "blue"}, {1, 1, 0, "yellow"}, {1, 0.6, 0, "amber"}, {1, 0.35, 0, "orange"}, {0.5, 1, 0, "yellowish green"}, {0, 1, 0.45, "turquoise"}, {0, 1, 0.15, "bluish green"},
                 {0, 0.5, 1, "light blue"}, {0.1, 0, 1, "blue"}, {0.35, 0, 1, "violet"}, {0.8, 0, 1, "purple"}, {1.3, 0, 1, "magenta"}, {1, 0, 0.25, "pink"}, {1, 0.98, 0.45, "white"}, {1, 1, 1, "bluish white"}, {1, 0.75, 0.25, "warm white"}, {0, 0, 0, "dark"}};
    const Part p = makePart(Is::Rgb);
    for (const auto& q : kSaid) {
        const Mix m = mixOf(q.r * p.get("lr"), q.g * p.get("lg"), q.b * p.get("lb"));
        if (m.name != q.name) bad += say(" %.2f %.2f %.2f is called \"%s\" instead of \"%s\" (%.2f %.2f %.2f);", q.r, q.g, q.b, m.name.c_str(), q.name, m.red, m.green, m.blue);
    }
    result(bad.empty(), "RGB LED: mixes of its light as the eye sees them", bad.empty() ? say("2000 mixes within %.1g of their spectra; %d have the names that people give them", worst, static_cast<int>(std::size(kSaid))) : bad.substr(1, 900));
}

// An RGB LED at three pins of a board, each with a resistor.
void threeWires(Wired& w, const char* red, const char* green, const char* blue, bool anode = false) {
    const char* const at[3] = {red, green, blue}, *const leg[3] = {"R", "G", "B"};
    w.r.part(Is::Rgb, "D1").join("D1.COM", anode ? "VDD" : "GND");
    applyModel(partOf(w.r.d.sheet, "D1"), anode ? "Milky, common anode" : "Milky, common cathode");
    for (int k = 0; k < 3; ++k) {
        const std::string n = say("R%d", k + 1), pin = say("P%d", k), its = say("L%d", k);
        w.r.part(Is::Resistor, n.c_str(), {{"ohms", 220.0}}).join(std::string("PC1.") + at[k], pin).join(n + ".1", pin).join(n + ".2", its).join(std::string("D1.") + leg[k], its);
    }
}

// PWM at the pins of an Uno: what flows in one picture after the other, and what the limits say of it, are means.
void testItsMeans() {
    std::string bad;
    const int   kDuty[3] = {255, 128, 26};
    for (const char* model : {"Milky, common cathode", "Milky, common anode"}) {
        const bool  anode = std::string(model).find("anode") != std::string::npos;
        std::string program = "void setup() {\n";
        for (int k = 0; k < 3; ++k) program += say("  analogWrite(%d, %d);\n", 9 + k, anode ? 255 - kDuty[k] : kDuty[k]);
        Wired w(Is::Uno, program + "}\nvoid loop() { delay(1000); }\n");
        w.r.part(Is::Rgb, "D1").join("D1.COM", anode ? "V5" : "GND");
        applyModel(partOf(w.r.d.sheet, "D1"), model);
        for (int k = 0; k < 3; ++k) {
            const std::string n = say("R%d", k + 1);
            w.r.part(Is::Resistor, n.c_str(), {{"ohms", 220.0}}).join(say("PC1.~%d", 9 + k), say("P%d", k)).join(n + ".1", say("P%d", k)).join(n + ".2", say("L%d", k)).join(std::string("D1.") + "RGB"[k], say("L%d", k));
        }
        w.begin(0.05), w.go(0.6);
        const int led = placeOf(w.s, "D1");
        double    full[3];
        for (int k = 0; k < 3; ++k) {
            full[k] = 0.0;
            for (int n = 0; n < 400; ++n) w.l.run(1e-5, kPatience), full[k] = std::max(full[k], w.l.device(led)->seen(static_cast<Seen>(kRed + k)));
        }
        const int pictures = 41;  // (as many whole periods of 490 Hz as fit)
        w.l.run(pictures / 490.196, kPatience);
        const std::vector<Limit> q = w.l.limits(led);
        double                   sum = 0.0;
        for (int k = 0; k < 3; ++k) {
            const double share = kDuty[k] / 255.0, now = w.l.seenColour(led, k);
            if (std::fabs(now / full[k] - share) > 0.01) w.bad += say(" %s: the eye sees %.3f of %s instead of %.3f;", model, now / full[k], kCrystals[k].name, share);
            if (q.size() != 3 || !q[static_cast<size_t>(k)].slow || std::fabs(q[static_cast<size_t>(k)].mean / (0.02 * full[k]) - share) > 0.03) w.bad += say(" %s: its limit is not about the mean;", model);
            sum += std::fabs(w.l.seenAmps(led, k));
        }
        if (std::fabs(w.l.seenAmps(led, 3)) < 0.999 * sum || std::fabs(w.l.seenAmps(led, 3)) > 1.001 * sum) w.bad += " the common leg does not carry the sum;";
        if (w.l.through(led) < 0.0) w.bad += " its current counts the wrong way;";
        bad += w.bad;
    }
    // gpiozero sends 100 pulses a second. The mean over one picture of 60 a second jumps, and those of a slow computer take in less than a pulse; but an eye
    // goes on seeing for a moment what has gone, and has steady light. Also while somebody turns a knob.
    Wired w(Is::Pi4, "from gpiozero import RGBLED\nfrom signal import pause\nled = RGBLED(17, 27, 22)\nled.color = (1, 0.5, 0.25)\npause()\n");
    threeWires(w, "GPIO17", "GPIO27", "GPIO22");
    w.begin(0.05), w.go(0.8);
    const struct {
        double persists, picture;
        bool   turned;
        double least, most;  // how far it may jump from its mean
    } kLooks[] = {{0.0, 1.0 / 60.0, false, 0.1, 0.3}, {0.03, 1.0 / 60.0, false, 0.0, 0.04}, {0.03, 1.0 / 60.0, true, 0.0, 0.04}, {0.03, 0.002, false, 0.0, 0.01}};
    std::string told;
    for (const auto& k : kLooks) {
        double low = 1e9, high = 0.0;
        w.l.persistence(k.persists);
        for (double t = 0.0; t < 0.6; t += k.picture) {
            if (k.turned) w.put("R2", "ohms", 220.0 + 0.1 * t);
            w.l.run(k.picture, kPatience);
            if (const double seen = w.l.seenColour(placeOf(w.s, "D1"), 1); t > 0.35) low = std::min(low, seen), high = std::max(high, seen);
        }
        const double jumps = (high - low) / (high + low);
        if (!(jumps >= k.least && jumps <= k.most)) bad += say(" pictures of %.3f s, persistence %.2f s%s: the light jumps by %.3f of its mean;", k.picture, k.persists, k.turned ? ", a knob turned" : "", jumps);
        told += say("%s%.1f", told.empty() ? "" : ", ", 100.0 * jumps);
    }
    bad += w.bad;
    result(bad.empty(), "RGB LED with PWM: the eye and the limits go by the means", bad.empty() ? "a share of 1, 0.5 and 0.1 of each colour's light, for a common cathode and a common anode; 100 pulses a second: in pictures of 1/60 s it jumps by " + told.substr(0, told.find(',')) + " %, for an eye by " + told.substr(told.find(',') + 2) + " %" : bad.substr(1, 900));
}

// Under the other instruments: a sweep follows each colour's curve; what comes of a small signal, and the noise, go by the slope of that curve.
void testItsInstruments() {
    std::string  bad;
    double       curve = 0.0, small = 0.0, hiss = 0.0;
    const Part   p     = Rig::make(Is::Rgb, {});
    const double ohms  = 150.0, kt = 1.380649e-23 * 298.15, vt = thermalVolts(25.0), rated = p.get("amps");
    for (int k = 0; k < 3; ++k) {
        Draft      d("", "");
        const auto join = [&d](const std::string& pin, const char* net) {
            Spot at;
            d.sheet.pinAt(pin, at);
            if (*net) d.label(net, at.x, at.y);
            else d.ground(at.x, at.y);
        };
        d.put(Is::Sine, "V1", 0, 4, 0, {{"volts", 1.0}, {"offset", 4.0}, {"ohms", 1e-3}}), d.put(Is::Resistor, "R1", 12, 4, 0, {{"ohms", ohms - 1e-3}}), d.put(Is::Rgb, "D1", 24, 4), d.put(Is::Probe, "leg", 36, 4);
        join("V1.+", "IN"), join("V1.-", ""), join("R1.1", "IN"), join("R1.2", "LEG"), join(std::string("D1.") + "RGB"[k], "LEG"), join("D1.COM", ""), join(std::string("leg.") + kindOf(Is::Probe).pins[0].name, "LEG");
        Sheet s = d.done(), t = s;
        partOf(t, "leg").trace = 0, partOf(t, "R1").trace = kTraceAmps;
        const Chart a = sweep(t, partOf(t, "V1").id, partOf(t, "V1").kind().field("offset"), 1.0, 6.0, false, 21);
        if (!a.error.empty() || a.curves.size() != 1) bad += " sweep: " + a.error + ";";
        else
            for (size_t i = 0; i < a.x.size(); ++i) curve = std::max(curve, std::fabs(a.curves[0].y[i] - behindResistor(p, k, a.x[i], ohms)) / rated);
        // At 4 V: the slopes of the junction and of the contact behind it.
        const double i = behindResistor(p, k, 4.0, ohms), is = rated / (std::exp((p.get(kItsVolts[k]) - contactVolts(kCrystals[k], 1.0)) / (2.0 * vt)) - 1.0), x = i / rated;
        const double inner = 2.0 * vt / (i + is), contact = (contactVolts(kCrystals[k], x + 1e-4) - contactVolts(kCrystals[k], x - 1e-4)) / (2e-4 * rated), all = ohms + inner + contact;
        const Chart  b = bode(s, partOf(s, "V1").id, 10.0, 1000.0, 3);
        if (!b.error.empty() || b.curves.size() != 1) bad += " response: " + b.error + ";";
        else small = std::max(small, std::fabs(b.curves[0].y[0] - 20.0 * std::log10((inner + contact) / all)));
        double             total = 0.0;
        std::vector<Share> shares;
        const Chart        n    = noise(s, partOf(s, "leg").id, 10.0, 1000.0, 3, total, shares);
        const double       want = std::hypot(std::sqrt(4.0 * kt * ohms) * (inner + contact), ohms * std::sqrt(4.0 * kt * contact + 2.0 * 1.602176634e-19 * i * inner * inner)) / all;
        if (!n.error.empty() || n.curves.empty()) bad += " noise: " + n.error + ";";
        else hiss = std::max(hiss, std::fabs(n.curves[0].y[0] / want - 1.0));
    }
    if (curve > 1e-3) bad += say(" a sweep is %.2g of the rated current off;", curve);
    if (small > 0.01) bad += say(" the response to a small signal is %.2g dB off;", small);
    if (hiss > 0.01) bad += say(" the noise is %.2g off;", hiss);
    result(bad.empty(), "RGB LED: sweep, response and noise", bad.empty() ? say("within %.1g of the rated current, %.1g dB and %.1g %% of what its curve says", curve, small, 100.0 * hiss) : bad.substr(1, 900));
}

// As a netlist: the three junctions, contacts and resistors, read back and worked out, have the voltages that the part has.
void testItsNetlist() {
    std::string bad;
    double      worst = 0.0;
    for (const Model& m : kindOf(Is::Rgb).models) {
        Sheet s;
        Part  p = makePart(Is::Rgb);
        applyModel(p, m.name);
        s.add(p);
        std::istringstream            in(spiceOf(s));
        std::map<std::string, double> ohms, is, n;
        int                           diodes = 0;
        for (std::string line; std::getline(in, line);) {
            std::istringstream words(line);
            std::string        first, a, b, value;
            words >> first >> a >> b;
            if (first[0] == 'R') words >> value, ohms[first.substr(first.rfind('_') + 1)] = std::atof(value.c_str());
            if (first[0] == 'D') ++diodes;
            if (first == ".model") {
                auto after = [&line](const char* key) { return std::atof(line.c_str() + line.find(key) + std::strlen(key)); };
                is[a] = after(" IS="), n[a] = after("N=");
                if (line.find("(IS=") != std::string::npos) is[a] = after("(IS=");
            }
        }
        std::string base = m.name;
        for (char& c : base)
            if (!std::isalnum(static_cast<unsigned char>(c))) c = '_';
        if (diodes != 9 || ohms.size() != 3) bad += say(" %s: %d diodes and %d resistors;", m.name, diodes, static_cast<int>(ohms.size()));
        for (int k = 0; k < 3; ++k) {
            const std::string model = base + "_" + kCrystals[k].name;
            const double      u = n[model] * 0.025693 * std::log(0.02 / is[model] + 1.0), contact = n[model + "_contact"] * 0.025693 * std::asinh(0.02 / (2.0 * is[model + "_contact"]));
            worst = std::max(worst, std::fabs(u + contact + 0.02 * ohms[std::to_string(k + 1)] - p.get(kItsVolts[k]) - 0.02 * p.get("board")));
        }
    }
    result(bad.empty() && worst < 2e-3, "RGB LED as a netlist for SPICE", bad.empty() ? say("nine diodes and three resistors give each colour its voltage within %.2g mV", 1e3 * worst) : bad.substr(1, 600));
}

// ---- Its libraries ----------------------------------------------------------------------------------------------------------------------
// What the eye sees of each colour, as a share of what there is while the pin is on all the time. It sees the mean over what is run at once: here a
// fifth of a second, or as many whole pulses of an Uno.
struct Shares {
    double full[3] = {1.0, 1.0, 1.0}, look = 0.2;
    void   measure(Wired& w) {
        w.go(look);
        for (int k = 0; k < 3; ++k) full[k] = w.l.seenColour(placeOf(w.s, "D1"), k);
    }
    void are(Wired& w, const char* when, double red, double green, double blue) const {
        const double want[3] = {red, green, blue};
        w.go(look);
        for (int k = 0; k < 3; ++k) {
            const double got = w.l.seenColour(placeOf(w.s, "D1"), k) / full[k];
            if (!(std::fabs(got - want[k]) < 0.015)) w.bad += say(" %s: %.3f of %s instead of %.3f;", when, got, kCrystals[k].name, want[k]);
        }
    }
};

// colorzero: what its documentation shows for each call.
const char* const kColorzero = R"py(from colorzero import *
from colorzero import Color as c
right = 0
def show(got, want):
    global right
    got = got if isinstance(got, str) else repr(got)
    if got == want: right += 1
    else: print("got", got, "instead of", want)
show(c("red"), "<Color html='#ff0000' rgb=(1, 0, 0)>")
show(c("#00f"), "<Color html='#0000ff' rgb=(0, 0, 1)>")
show(c("red") + c("blue"), "<Color html='#ff00ff' rgb=(1, 0, 1)>")
show(c("magenta") - c("red"), "<Color html='#0000ff' rgb=(0, 0, 1)>")
show(c("#ff00ff") + c("#ff0000"), "<Color html='#ff00ff' rgb=(1, 0, 1)>")
show(c("red") - Red(0.5), "<Color html='#800000' rgb=(0.5, 0, 0)>")
show(c("green") + c("grey").red, "<Color html='#808000' rgb=(0.501961, 0.501961, 0)>")
show(c.from_hls(0.5, 0.5, 1.0) * Lightness(0.8), "<Color html='#00cccc' rgb=(0, 0.8, 0.8)>")
show((c(1, 0, 0) + Hue(deg=180)).hls, "HLS(h=0.5, l=0.5, s=1.0)")
show(c("red") * Luma(0.5), "<Color html='#d90000' rgb=(0.8505, 0, 0)>")
show(c(0.9, 0.9, 0.6) + Saturation(0.1), "<Color html='#ecec93' rgb=(0.925, 0.925, 0.575)>")
show(c("red") - Saturation(1), "<Color html='#808080' rgb=(0.5, 0.5, 0.5)>")
show(Lightness(0.9) * c("wheat"), "<Color html='#f0ce8e' rgb=(0.94145, 0.806785, 0.555021)>")
show(c(y=0.4, u=-0.05, v=0.615), "<Color html='#ff104c' rgb=(1, 0.0626644, 0.298394)>")
show(c.from_rgb565(31200), "<Color html='#7b3d00' rgb=(0.483871, 0.238095, 0)>")
show(c.from_rgb565(31200).rgb565, "31200")
show(c.from_rgb_bytes(0, 0, 255).yuv, "YUV(y=0.114, u=0.436, v=-0.10001426533523537)")
show(c.from_rgb_bytes(0x80, 0x80, 0) - Lightness(0.2), "<Color html='#1a1a00' rgb=(0.101961, 0.101961, 0)>")
show(c.from_string("green").hue, "Hue(deg=120.0)")
show(c("#ff80ff").rgb_bytes, "RGB(r=255, g=128, b=255)")
show("%.4f %.4f %.4f" % tuple(c(0.5, 0.25, 0).lab), "34.3765 23.8908 44.6920")
show(c("red").difference(c("#900")), "0.4")
show("%.10f" % c("red").difference(c("#900"), "cie1976"), "40.1706308714")
show("%.10f" % c("red").difference(c("#900"), "ciede2000"), "21.0781462893")
show(c("red").difference(c("blue")), "1.4142135623730951")
show(f"{c('red'):css} {c('red'):html}", "rgb(255, 0, 0) #ff0000")
show(f"{c('red')}{c('green'):16m}{c('#4477bb'):b16m}", "\x1b[1;31m\x1b[38;2;0;128;0m\x1b[48;2;68;119;187m")
g = list(c("red").gradient(c("green")))
show("%d %s %s" % (len(g), g[0].html, g[-1].html), "10 #ff0000 #008000")
for w in ("c('reddish')", "c('#12')", "c(1, 2)", "c(x=1)", "c(1, 2, 300)", "c()"):
    try: print(w, eval(w))
    except ValueError: right += 1
for x in ("red", "#123456", "wheat", "white", "#010101", "black"):
    k = c(x)
    for kind in ("rgb", "hls", "hsv", "yiq", "yuv", "cmy", "cmyk", "xyz", "lab", "luv"):
        back = getattr(c, "from_" + kind)(*getattr(k, kind))
        if k.difference(back) < 2e-6: right += 1
        else: print(x, kind, back)
print(right, "of 94")
)py";

void testColourLibraries() {
    std::string bad;
    {
        Wired w(Is::Pi4, kColorzero);
        w.begin(), w.go(1.0), w.says("colorzero", "94 of 94"), bad += w.bad;
    }
    for (const bool anode : {false, true}) {
        Wired w(Is::Pi4, std::string("from gpiozero import RGBLED, GPIOPinMissing, OutputDeviceBadValue\nfrom colorzero import Color, Hue\nfrom time import sleep\nled = RGBLED(17, 27, 22") + (anode ? ", active_high=False)" : ")") + R"py(
led.on(); sleep(1)
led.color = Color('orange'); print(led.color.html, led.red, led.is_lit); sleep(1)
led.color += Hue(deg=120); print(led.color, "%.3f %.3f %.3f" % led.value); sleep(1)
led.toggle(); sleep(1)
led.blue = 0; led.green = 0.2; print("%.3f %.3f %.3f" % led.value); sleep(1)
led.pulse(fade_in_time=0.5, fade_out_time=0.5, on_color=(1, 0, 1), off_color=(0, 0.5, 0), n=1, background=False)
print(led.value, led.is_lit)
led.blink(0.5, 0.5, on_color=(0, 0, 1), off_color=(1, 0, 0)); sleep(1.4)
for what in ("RGBLED(5, 6)", "led.red = 1.2", "led.color = (1, 0)"):
    try: exec(what)
    except (GPIOPinMissing, OutputDeviceBadValue, ValueError) as e: print(type(e).__name__)
sleep(10)
)py");
        threeWires(w, "GPIO17", "GPIO27", "GPIO22", anode);
        Shares is;
        w.begin(), w.go(0.7), is.measure(w);
        w.go(0.8), is.are(w, "orange", 1.0, 0.647, 0.0);
        w.go(0.8), is.are(w, "orange, 120 degrees on", 0.0, 1.0, 0.647);
        w.go(0.8), is.are(w, "its complement", 1.0, 0.0, 0.353);
        w.go(0.8), is.are(w, "part by part", 1.0, 0.2, 0.0);
        w.go(1.2);  // the fading takes 1 s; then it blinks: blue for half a second, red, blue
        is.are(w, "blinking", 0.0, 0.0, 1.0), w.go(0.3), is.are(w, "blinking on", 1.0, 0.0, 0.0), w.go(0.8);
        w.says("gpiozero", "#ffa500 Red(1) True\n#00ffa5 0.000 1.000 0.647\n1.000 0.200 0.000\n(0.0, 0.5, 0.0) True\nGPIOPinMissing\nOutputDeviceBadValue\nValueError"), bad += w.bad;
    }
    {   // gpiozero's recipe with three knobs: here three fixed voltages
        Wired w(Is::Pi4, "from gpiozero import RGBLED, MCP3008\nfrom gpiozero.tools import zip_values\nfrom signal import pause\nled = RGBLED(red=17, green=27, blue=22)\nred_pot = MCP3008(channel=0)\n"
                         "green_pot = MCP3008(channel=1)\nblue_pot = MCP3008(channel=2)\nled.source = zip_values(red_pot, green_pot, blue_pot)\npause()\n");
        threeWires(w, "GPIO17", "GPIO27", "GPIO22");
        w.r.part(Is::Adc, "U1").join("U1.VDD", "VDD").join("U1.VREF", "VDD").join("U1.AGND", "GND").join("U1.DGND", "GND");
        for (const auto& [chip, pin] : {std::pair<const char*, const char*>{"CLK", "GPIO11"}, {"DOUT", "GPIO9"}, {"DIN", "GPIO10"}, {"CS", "GPIO8"}}) w.r.join(std::string("U1.") + chip, chip).join(std::string("PC1.") + pin, chip);
        for (int k = 0; k < 3; ++k) {
            const std::string knob = say("RV%d", k + 1), net = say("W%d", k);
            w.r.part(Is::Pot, knob.c_str(), {{"turn", 100.0}}).join(knob + ".1", "GND").join(knob + ".2", "VDD").join(knob + ".wiper", net).join(say("U1.CH%d", k), net);
        }
        Shares is;
        w.begin(), w.go(1.5), is.measure(w);
        w.put("RV1", "turn", 75.0), w.put("RV2", "turn", 25.0), w.put("RV3", "turn", 0.0), w.go(1.5), is.are(w, "three knobs", 0.75, 0.25, 0.0), bad += w.bad;
    }
    {
        Wired w(Is::Pi4, R"py(import time
import board
import adafruit_rgbled
from rainbowio import colorwheel
led = adafruit_rgbled.RGBLED(board.D17, board.D27, board.D22, invert_pwm=True)
led.color = (255, 255, 255)
time.sleep(1)
led.color = (255, 128, 64); print(led.color)
time.sleep(1)
led.color = 0x004080; print(hex(led.color))
time.sleep(1)
print([hex(colorwheel(i)) for i in range(0, 255, 50)])
for bad in (0x1000000, (1, 2, 300), (0.5, 0, 0), "red"):
    try: led.color = bad
    except (ValueError, TypeError) as e: print(type(e).__name__)
led.deinit()
time.sleep(5)
)py");
        threeWires(w, "GPIO17", "GPIO27", "GPIO22", true);
        Shares is;
        w.begin(), w.go(0.7), is.measure(w), w.go(0.8), is.are(w, "adafruit_rgbled", 1.0, 0.502, 0.251), w.go(0.8), is.are(w, "adafruit_rgbled, a number", 0.0, 0.251, 0.502), w.go(0.8), is.are(w, "let go", 0.0, 0.0, 0.0);
        w.says("adafruit_rgbled", "(255, 128, 64)\n0x4080\n['0xff0000', '0x699600', '0xd22d', '0x3cc3', '0x5a00a5', '0xf0000f']\nValueError\nValueError\nValueError\nTypeError"), bad += w.bad;
    }
    {
        Wired w(Is::Pico, R"py(from picozero import RGBLED
from time import sleep, ticks_ms, ticks_diff
rgb = RGBLED(red=2, green=1, blue=0)
rgb.on(); print(rgb.color); sleep(1)
rgb.color = (255, 165, 0); print(rgb.color, rgb.red, rgb.is_lit); sleep(1)
rgb.invert(); print(rgb.color, "%.3f %.3f %.3f" % rgb.value); sleep(1)
t = ticks_ms()
rgb.blink(on_times=(0.2, 0.05), colors=((1, 0, 1), (0, 0, 0)), wait=True, n=3)
print(round(ticks_diff(ticks_ms(), t) / 10), rgb.color)
t = ticks_ms()
rgb.pulse(fade_times=(0.2, 0.1), colors=((1, 0, 1), (0, 0, 0)), wait=True, n=2)
print(ticks_diff(ticks_ms(), t) // 100, rgb.color)
rgb.cycle(fade_times=1, colors=((1, 0, 0), (0, 0, 1))); sleep(2)
rgb.value = (0, 0.5, 0); print(rgb.color); sleep(5)
)py");
        threeWires(w, "GP2", "GP1", "GP0");
        Shares is;
        w.begin(), w.go(0.7), is.measure(w), w.go(0.8), is.are(w, "picozero", 1.0, 0.647, 0.0), w.go(0.8), is.are(w, "picozero, turned round", 0.0, 0.353, 1.0), w.go(4.0), is.are(w, "picozero, set", 0.0, 0.502, 0.0);
        w.says("picozero", "(255, 255, 255)\n(255, 165, 0) 255 True\n(0, 90, 255) 0.000 0.353 1.000\n75 (0, 0, 0)\n5 (0, 0, 0)\n(0, 128, 0)"), bad += w.bad;
    }
    // A pin that its program has let go of is an input without a pull: what hangs on 3.3 V goes dark.
    for (const auto& [which, program] : {std::pair<const char*, const char*>{"gpiozero, closed", "from gpiozero import RGBLED\nfrom time import sleep\nled = RGBLED(17, 27, 22, active_high=False, initial_value=(1, 1, 1))\nsleep(1.5)\nled.close()\nsleep(9)\n"},
                                         {"gpiozero, at the end", "from gpiozero import RGBLED\nfrom time import sleep\nled = RGBLED(17, 27, 22, active_high=False, initial_value=(1, 1, 1))\nsleep(1.5)\n"},
                                         {"RPi.GPIO", "import RPi.GPIO as GPIO\nfrom time import sleep\nsleep(0.4)\nGPIO.setmode(GPIO.BCM)\nGPIO.setup((17, 27, 22), GPIO.OUT, initial=GPIO.LOW)\nsleep(1.5)\nGPIO.cleanup()\nsleep(9)\n"}}) {
        Wired w(Is::Pi4, program);
        threeWires(w, "GPIO17", "GPIO27", "GPIO22", true);
        w.begin(), w.go(1.3), w.go(0.1);
        const int    led = placeOf(w.s, "D1");
        const double lit = w.l.seenColour(led, 0);
        w.go(2.0), w.go(0.1);
        const double dark = std::max({w.l.seenColour(led, 0), w.l.seenColour(led, 1), w.l.seenColour(led, 2)});
        if (!(lit > 0.1 && dark < 1e-5)) bad += say(" %s: it shines with %.3g and then with %.3g;", which, lit, dark);
        bad += w.bad;
    }
    for (const bool anode : {false, true}) {
        Wired w(Is::Uno, std::string("#include <RGBLed.h>\nRGBLed led(11, 10, 9, RGBLed::COMMON_") + (anode ? "ANODE" : "CATHODE") + R"cpp();
int amber[3] = {255, 82, 0};
void setup() {
  Serial.begin(115200);
  led.setColor(RGBLed::WHITE);
  delay(500);
  led.setColor(amber);
  delay(500);
  led.brightness(RGBLed::CYAN, 20);
  delay(500);
  unsigned long t = millis();
  led.flash(RGBLed::GREEN, 50);
  led.flash(255, 0, 255, 10, 20);
  led.fadeIn(RGBLed::BLUE, 5, 100);
  led.fadeOut(255, 255, 0, 10, 100);
  led.crossFade(RGBLed::RED, RGBLed::BLUE, 20, 200);
  Serial.print((millis() - t) / 10);
  led.off();
}
void loop() {}
)cpp");
        threeWires(w, "~11", "~10", "~9", anode);
        Shares is;
        is.look = 50 / 490.196;
        w.begin(), w.go(0.35), is.measure(w), w.go(0.4), is.are(w, "RGBLed.h", 1.0, 82 / 255.0, 0.0), w.go(0.4), is.are(w, "RGBLed.h, a fifth", 0.0, 0.2, 0.2), w.go(0.7), is.are(w, "RGBLed.h, off", 0.0, 0.0, 0.0);
        w.says("RGBLed.h", "53"), bad += w.bad;
    }
    // f(*x) takes what is in x, whatever it would say to being added to a list.
    Wired w(Is::Pi4, "class Three:\n    def __iter__(self): return iter((1, 2, 3))\n    def __radd__(self, other): return 'added'\ndef f(*all): return all\nt = Three()\nprint(f(*t), f(0, *t, 4), [*t, 5], [0] + t)\n");
    w.begin(), w.go(0.5), w.says("a star", "(1, 2, 3) (0, 1, 2, 3, 4) [1, 2, 3, 5] added"), bad += w.bad;
    result(bad.empty(), "RGB LEDs with five libraries: what the eye sees, and what they say", bad.empty() ? "colorzero (94 examples of its documentation), gpiozero, adafruit_rgbled, picozero, RGBLed.h; both common legs" : bad.substr(1, 900));
}

// ---- Mistakes with it -------------------------------------------------------------------------------------------------------------------
void testColourMistakes() {
    Mistakes m;
    // 5 V, and an RGB LED whose colours lead there through these resistors (0: a wire, less: nothing), and COM through the last one to ground. Turned:
    // the other way round.
    auto lamp = [](const char* model, std::array<double, 4> ohms, bool turned = false) {
        Draft             d("", "");
        const int         y[4]   = {-6, 0, 6, 0};
        const char* const way[4] = {"14,-6 14,-2 D1.R", "D1.G", "14,6 14,2 D1.B", "D1.COM"};
        d.put(Is::Supply, "V1", 0, 0, 0, {{"volts", 5.0}, {"amps", 2.0}}), d.label("VCC", 0, -2), d.ground(0, 2);
        d.put(Is::Rgb, "D1", 20, 0, 0, {}, model);
        for (int k = 0; k < 4; ++k) {
            const double r    = ohms[static_cast<size_t>(k)];
            const int    from = k < 3 ? 8 : 32;
            if (r < 0.0) continue;
            if ((k == 3) != turned) d.ground(from, y[k]);
            else d.label("VCC", from, y[k], k < 3);
            const std::string n = say("R%d", k + 1);
            if (r > 0.0) d.put(Is::Resistor, n.c_str(), k < 3 ? 10 : 30, y[k], k < 3 ? 0 : 2, {{"ohms", r}}), d.wire(n + ".2 " + way[k]);
            else d.wire(say("%d,%d ", from, y[k]) + way[k]);
        }
        return d.done();
    };
    const char* const cathode = "Milky, common cathode", *const anode = "Milky, common anode";
    auto lights = [](const Live& l) {
        double least = 1e9;
        for (const Limit& q : l.limits(placeOf(l.sheet(), "D1"))) least = std::min(least, q.most / q.allowed);
        return least > 0.2 && least < 1.0;
    };
    m.look("a loose common leg", lamp(cathode, {150.0, 100.0, 100.0, -1.0}), "COM of D1 is not connected", 0.05, false);
    m.look("nothing at the colours", lamp(cathode, {-1.0, -1.0, -1.0, 0.0}), "No colour of D1 is connected", 0.05, false);
    m.look("one resistor for all", lamp(cathode, {0.0, 0.0, 0.0, 100.0}), "One resistor, R4, serves all three colours of D1", 0.05, false);
    m.look("the anode at ground", lamp(anode, {150.0, 100.0, 100.0, 0.0}), "The common leg of D1 is the anode (+), and it is at ground", 0.05, true, lights);
    m.look("the cathode at 5 V", lamp(cathode, {150.0, 100.0, 100.0, 0.0}, true), "The common leg of D1 is the cathode (\xE2\x88\x92), and it is at +5 V", 0.05, true, lights);
    m.look("no resistor for red", lamp(cathode, {0.0, 100.0, 100.0, 0.0}), "D1 is damaged. Its red crystal burnt out", 0.05, true);
    m.look("no resistor at all", lamp(anode, {0.0, 0.0, 0.0, 0.0}, true), "D1 has burnt out", 0.05, true, lights);
    m.look("two without one", lamp(cathode, {0.0, 0.0, 100.0, 0.0}), "D1 is damaged", 0.05, true, lights);
    m.look("too much for green", lamp(cathode, {150.0, 47.0, 100.0, 0.0}), "Green of D1 carries", 0.3, true);
    // What is right is not found fault with.
    for (const bool turned : {false, true}) {
        Live l;
        l.window(0.05), l.update(lamp(turned ? anode : cathode, {150.0, 100.0, -1.0, 0.0}, turned)), l.run(0.1, kPatience);
        for (const Finding& f : review(l))
            if (f.level != Finding::Note) m.bad += " a good circuit: " + f.text + ";";
        if (!l.error().empty()) m.bad += " a good circuit: " + l.error() + ";";
    }
    // What it says flows is what the panel shows, and what flows, even while the scope's window is still filling.
    Live early;
    early.window(1.0), early.update(lamp(cathode, {150.0, 47.0, 100.0, 0.0})), early.run(1.0, kPatience);
    const int    led  = placeOf(early.sheet(), "D1");
    const double mean = early.limits(led)[1].mean, now = early.amps(led, 1);
    std::string  said;
    for (const Finding& f : review(early))
        if (f.text.find("Green of D1 carries") == 0) said = f.text;
    if (said.find("Green of D1 carries " + showValue(mean, "A", 3) + ".") != 0 || off(mean, now) > 0.02) m.bad += say(" %.1f mA flow, %.1f mA on average: ", 1e3 * now, 1e3 * mean) + said + ";";
    result(m.bad.empty(), "Mistakes with an RGB LED are found", m.bad.empty() ? say("%d of them; %d remedies help", m.found, m.mended) : m.bad.substr(1, 900));
}

// ---- The ready circuits with it ---------------------------------------------------------------------------------------------------------
void testColourCircuits() {
    std::string bad;
    int         done  = 0;
    auto        check = [&](const char* key, const char* what, double got, double want, double within) {
        ++done;
        if (!(std::fabs(got - want) <= within)) bad += say(" %s: %s %.5g instead of %.5g;", key, what, got, want);
    };
    auto reads = [&](const char* key, const std::string& got, const std::string& want) {
        ++done;
        if (got != want) bad += std::string(" ") + key + ": '" + got + "' instead of '" + want + "';";
    };
    auto mix  = [](Runner& r) {
        const int   d = r.at("D1");
        const Part& p = partOf(r.s, "D1");
        return mixOf(r.l.seenColour(d, 0) * p.get("lr"), r.l.seenColour(d, 1) * p.get("lg"), r.l.seenColour(d, 2) * p.get("lb"));
    };
    auto over = [&](Runner& r) {
        if (!r.l.error().empty() || !r.l.events().empty()) bad += " " + r.s.title + ": " + r.l.error() + (r.l.events().empty() ? "" : r.l.events()[0].text) + ";";
        for (const Finding& f : review(r.l)) bad += " " + r.s.title + ": " + f.text + ";";
    };
    {
        Runner r("mixer");
        auto   knobs = [&](double red, double green, double blue) { r.put("RV1", "turn", red), r.put("RV2", "turn", green), r.put("RV3", "turn", blue), r.go(0.5); };
        r.go(0.5), reads("mixer", mix(r).name, "orange");
        knobs(100.0, 100.0, 0.0), reads("mixer", mix(r).name, "yellow");
        knobs(100.0, 0.0, 100.0), reads("mixer", mix(r).name, "magenta");
        knobs(0.0, 100.0, 88.0), reads("mixer", mix(r).name, "turquoise");
        knobs(32.0, 44.0, 44.0);  // 1.6 and 2.2 V: each has just begun to shine
        for (const char* name : {"R1", "R2", "R3"}) check("mixer", "a thousandth", 1e3 * r.l.through(r.at(name)), 0.02, 0.015);
        knobs(100.0, 100.0, 100.0), reads("mixer", mix(r).name, "bluish white");
        for (const auto& [name, want] : {std::pair<const char*, double>{"R1", 18.8}, {"R2", 18.5}, {"R3", 18.5}}) check("mixer", name, 1e3 * r.l.through(r.at(name)), want, 0.2);
        knobs(100.0, 100.0, 90.0), reads("mixer", mix(r).name, "white"), over(r);
    }
    {
        Runner r("rainbow");
        // Once round: the colours follow each other as in the sketch's first line.
        std::vector<std::string> names;
        for (int k = 0; k < 130; ++k) {
            r.go(20 / 490.196);
            const Mix now = mix(r);
            if (names.empty() || names.back() != now.name) names.push_back(now.name);
        }
        std::string all;
        for (const std::string& n : names) all += (all.empty() ? "" : ", ") + n;
        reads("rainbow", all, "red, orange red, orange, amber, yellow, yellowish green, green, bluish green, turquoise, light blue, blue, violet, purple, magenta, pink, red");
        // It has to run as fast as the real one: each of the 1471 edges in a second may take a few steps only.
        check("rainbow", "thousands of steps a second", 1e-3 * static_cast<double>(r.l.engine()->steps()) / r.l.time(), 20.0, 3.0);
        over(r);
    }
    {
        Runner r("picker");
        r.go(0.6), reads("picker", r.printed("PI1"), "hue 0.0 #ff0000\n"), reads("picker", mix(r).name, "red");
        // Forty clicks are the whole circle. After each press of its middle the knob sets something else.
        auto last = [&r] {
            const std::string told = r.printed("PI1");
            const size_t      end  = told.size() < 2 ? std::string::npos : told.rfind('\n', told.size() - 2);
            return told.substr(end == std::string::npos ? 0 : end + 1);
        };
        auto turned  = [&](double to, const char* want) { r.put("EN1", "turned", to), r.go(1.2), r.go(0.3), reads("picker", last(), want); };
        auto pressed = [&](const char* want) { r.press("EN1", true), r.go(0.2), r.press("EN1", false), r.go(0.2), reads("picker", last(), want); };
        turned(10.0, "hue 0.25 #80ff00\n"), reads("picker", mix(r).name, "yellowish green");
        turned(-15.0, "hue 0.625 #0040ff\n"), reads("picker", mix(r).name, "light blue");  // (round past 0; a quarter of the green's light is more than a quarter on a screen)
        pressed("The knob sets the saturation\n"), turned(-35.0, "saturation 0.5 #809fff\n"), reads("picker", mix(r).name, "bluish white");
        const Mix strong = mix(r);
        pressed("The knob sets the brightness\n"), turned(-55.0, "brightness 0.5 #40507f\n");  // (twenty times 1/40 less is a little less than a half, in a real Python too)
        const Mix weak = mix(r);
        check("picker", "light at half the brightness", weak.candela / strong.candela, 0.5, 0.01), reads("picker", weak.name, strong.name);
        turned(-95.0, "brightness 0 #000000\n"), check("picker", "light when it is dark", mix(r).candela, 0.0, 1e-3);
        pressed("The knob sets the hue\n"), over(r);
    }
    result(bad.empty(), "The ready circuits with an RGB LED", bad.empty() ? say("%d values: three knobs, a rainbow, a colour picker", done) : bad.substr(1, 1500));
}

}  // namespace
