// =============================================================================
//  circuit/spice.cpp  -  a sheet as a netlist for SPICE (ngspice, LTspice)
// =============================================================================
//  Each part becomes the elements that SPICE has for it, with the numbers of its
//  model: a diode's IS, N and RS, a transistor's Gummel-Poon parameters, a motor
//  as the capacitor that its flywheel is to the current. What SPICE has nothing
//  for (computers, a 555, a servo) is written as a comment.
// =============================================================================
#include "boards.hpp"
#include "field.hpp"
#include "light.hpp"
#include "sheet.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <sstream>

namespace ckt {

namespace {

std::string plain(const std::string& s) {  // a name that every SPICE takes
    std::string r;
    for (char c : s) r += (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ? c : c == '+' ? 'p' : '_';
    return r.empty() ? "x" : r;
}
std::string num(double v) {
    char b[40];
    std::snprintf(b, sizeof b, "%.6g", v);
    return b;
}

class Netlist {
public:
    explicit Netlist(const Sheet& s) : sheet_(s), nets_(s.nets()) {}
    std::string write() {
        out_ << "* " << (sheet_.title.empty() ? "A circuit" : sheet_.title) << "\n* Written by the circuit lab of the double pendulum simulator\n";
        for (size_t i = 0; i < sheet_.parts.size(); ++i) part(sheet_.parts[i], nets_.pins[i]);
        for (const auto& [name, line] : models_) out_ << line << '\n';
        const double window = sheet_.option("window", 0.02);
        out_ << ".tran " << num(window / 1000.0) << ' ' << num(window) << "\n.end\n";
        return out_.str();
    }

private:
    const Sheet&                       sheet_;
    const Nets                         nets_;
    std::ostringstream                 out_;
    std::map<std::string, std::string> models_;
    std::string                        name_;  // of the part at hand

    std::string net(int n) const { return n == 0 ? "0" : n < 0 ? "0" : plain(nets_.names[static_cast<size_t>(n)]); }
    std::string own(int k) const { return name_ + "_" + std::to_string(k); }  // a net inside the part
    void        two(char letter, const std::string& a, const std::string& b, const std::string& what, int k = 0) {
        out_ << letter << name_ << (k ? "_" + std::to_string(k) : std::string()) << ' ' << a << ' ' << b << ' ' << what << '\n';
    }
    void r(const std::string& a, const std::string& b, double ohms, int k = 0) { two('R', a, b, num(std::max(1e-6, ohms)), k); }
    // A source behind its own resistance.
    void source(const std::string& a, const std::string& b, const std::string& what, double ohms) {
        two('V', own(1), b, what);
        r(own(1), a, ohms);
    }
    std::string model(const Part& p, const std::string& line, const char* tail = "") {  // one for each component, not for each part
        const std::string m = plain(p.model.empty() ? p.name : p.model) + tail;
        models_[m]          = ".model " + m + ' ' + line;
        return m;
    }

    void part(const Part& p, const std::vector<int>& at) {
        name_ = plain(p.name);
        std::vector<std::string> n;
        for (int k : at) n.push_back(net(k));
        auto v = [&](const char* key) { return p.get(key); };
        const double volt = 0.025693;  // kT/q at 25 °C
        switch (p.is) {
            case Is::Ground: case Is::Label: case Is::Note: case Is::Probe: case Is::Router: break;
            case Is::Voltmeter: r(n[0], n[1], v("ohms")); break;
            case Is::Ammeter: r(n[0], n[1], v("ohms")); break;
            case Is::Resistor: two('R', n[0], n[1], num(v("ohms")) + " tc1=" + num(v("tempco") * 1e-6)); break;
            case Is::Capacitor: case Is::Electrolytic:
                r(n[0], own(1), v("esr"));
                two('C', own(1), n[1], num(v("farads")) + (v("start") != 0.0 ? " ic=" + num(v("start")) : ""));
                break;
            case Is::Inductor:
                r(n[0], own(1), v("ohms"));
                two('L', own(1), n[1], num(v("henries")) + (v("start") != 0.0 ? " ic=" + num(v("start")) : ""));
                break;
            case Is::Pot: {
                const double x = v("turn") / 100.0, share = v("law") > 0.5 ? (std::pow(100.0, x) - 1.0) / 99.0 : x;
                r(n[0], n[2], std::max(0.5, share * v("ohms")), 1), r(n[2], n[1], std::max(0.5, (1.0 - share) * v("ohms")), 2);
                break;
            }
            case Is::Switch: r(n[0], n[1], v("on") > 0.5 ? v("ohms") : 1e12); break;
            case Is::Button: r(n[0], n[1], v("kind") > 0.5 ? v("ohms") : 1e12); break;
            case Is::Changeover: r(n[0], n[1], v("on") > 0.5 ? 1e12 : v("ohms"), 1), r(n[0], n[2], v("on") > 0.5 ? v("ohms") : 1e12, 2); break;
            case Is::Transformer:
                r(n[0], own(1), v("ohms1"), 1), two('L', own(1), n[1], num(v("henries")), 1);
                r(n[2], own(2), v("ohms2"), 2), two('L', own(2), n[3], num(v("henries") / (v("ratio") * v("ratio"))), 2);
                out_ << 'K' << name_ << " L" << name_ << "_1 L" << name_ << "_2 " << num(std::min(0.99999, v("k"))) << '\n';
                break;
            case Is::CoilPair: {
                const double w = v("wire"), r1 = 0.5 * v("diameter1"), r2 = 0.5 * v("diameter2"), n1 = v("turns1"), n2 = v("turns2");
                const double l1 = coilInductance(n1, r1, n1 * w), l2 = coilInductance(n2, r2, n2 * w), m = coilsMutual(n1, r1, n1 * w, n2, r2, n2 * w, v("distance"));
                two('L', n[0], n[1], num(l1), 1), two('L', n[2], n[3], num(l2), 2);
                out_ << 'K' << name_ << " L" << name_ << "_1 L" << name_ << "_2 " << num(m / std::sqrt(l1 * l2)) << '\n';
                break;
            }
            case Is::Thermistor: r(n[0], n[1], v("ohms") * std::exp(v("beta") * (1.0 / (v("celsius") + kKelvin) - 1.0 / 298.15))); break;
            case Is::Photoresistor: r(n[0], n[1], v("ohms") * std::pow(std::max(1e-3, v("lux")) / 10.0, -v("gamma"))); break;
            case Is::Fuse: r(n[0], n[1], 0.08 / v("amps")); break;
            case Is::Crystal: {
                const double w = 2.0 * kPi * v("hertz"), c = v("motional"), l = 1.0 / (w * w * c);
                r(n[0], own(1), w * l / v("q")), two('L', own(1), own(2), num(l)), two('C', own(2), n[1], num(c)), two('C', n[0], n[1], num(v("farads")), 1);
                break;
            }
            case Is::Battery: source(n[0], n[1], "DC " + num(v("volts")), v("ohms")); break;
            case Is::Supply: source(n[0], n[1], "DC " + num(v("volts")), v("ohms")); break;
            case Is::Sine: source(n[0], n[1], "SIN(" + num(v("offset")) + ' ' + num(v("volts")) + ' ' + num(v("hertz")) + " 0 0 " + num(v("phase")) + ") AC 1", v("ohms")); break;
            case Is::Generator: {
                const double low = v("low"), high = v("high"), t = 1.0 / v("hertz"), rise = std::max(1e-12, v("rise")), duty = v("duty") / 100.0;
                std::string  what;
                switch (static_cast<int>(v("shape"))) {
                    case 0: what = "PULSE(" + num(low) + ' ' + num(high) + ' ' + num(v("delay")) + ' ' + num(rise) + ' ' + num(rise) + ' ' + num(duty * t - rise) + ' ' + num(t) + ')'; break;
                    case 1: what = "PULSE(" + num(low) + ' ' + num(high) + ' ' + num(v("delay")) + ' ' + num(0.5 * t) + ' ' + num(0.5 * t) + " 1p " + num(t) + ')'; break;
                    case 2: what = "PULSE(" + num(low) + ' ' + num(high) + ' ' + num(v("delay")) + ' ' + num(t - 2.0 * rise) + ' ' + num(rise) + " 1p " + num(t) + ')'; break;
                    case 3: what = "SIN(" + num(0.5 * (low + high)) + ' ' + num(0.5 * (high - low)) + ' ' + num(v("hertz")) + ' ' + num(v("delay")) + ')'; break;
                    default: what = "PULSE(" + num(low) + ' ' + num(high) + ' ' + num(v("delay")) + ' ' + num(rise) + ' ' + num(rise) + ' ' + num(duty * t - rise) + ')'; break;
                }
                source(n[0], n[1], what + " AC 1", v("ohms"));
                break;
            }
            case Is::CurrentSource: two('I', n[1], n[0], "DC " + num(v("amps"))); break;  // (SPICE's current flows from the first to the second, inside)
            case Is::Solar: {
                const double amps = v("amps") * v("light") / 1000.0, cells = std::max(1.0, std::round(v("volts") / 0.6)), nvt = 1.3 * volt * cells;
                two('I', n[1], n[0], "DC " + num(amps));
                two('D', n[0], n[1], model(p, "D(IS=" + num(v("amps") / (std::exp(v("volts") / nvt) - 1.0)) + " N=" + num(1.3 * cells) + ")"));
                break;
            }
            case Is::VoltageGain: out_ << 'E' << name_ << ' ' << n[2] << ' ' << n[3] << ' ' << n[0] << ' ' << n[1] << ' ' << num(v("gain")) << '\n'; break;
            case Is::CurrentGain: out_ << 'G' << name_ << ' ' << n[3] << ' ' << n[2] << ' ' << n[0] << ' ' << n[1] << ' ' << num(v("siemens")) << '\n'; break;
            case Is::Diode:
                two('D', n[0], n[1], model(p, "D(IS=" + num(v("is")) + " N=" + num(v("n")) + " RS=" + num(v("rs")) + " CJO=" + num(v("cj")) + " TT=" + num(v("transit")) + " BV=" + num(1.1 * v("volts")) + ")"));
                break;
            case Is::Zener: two('D', n[0], n[1], model(p, "D(IS=1e-14 RS=" + num(0.2 * v("ohms")) + " CJO=" + num(v("cj")) + " BV=" + num(v("volts")) + " IBV=" + num(v("at")) + ")")); break;
            case Is::Led: {
                const double ohms = ledOhms(v("volts"), v("amps"), v("rs"));
                two('D', n[0], n[1], model(p, "D(N=2 RS=" + num(ohms) + " IS=" + num(v("amps") / (std::exp((v("volts") - v("amps") * ohms) / (2.0 * volt)) - 1.0)) + ")"));
                break;
            }
            case Is::Rgb:  // for each colour its junction, before it its contact (one diode for each way), and a resistance
                for (int k = 0; k < 3; ++k) {
                    static const char* const kTails[3][3] = {{"vr", "_red", "_red_contact"}, {"vg", "_green", "_green_contact"}, {"vb", "_blue", "_blue_contact"}};
                    const Crystal&           c = kCrystals[k];
                    const std::string        from = own(2 * k + 1), to = own(2 * k + 2), &com = n[3];
                    const bool               anode = v("common") > 0.5;
                    const std::string        m = model(p, "D(IS=" + num(v("amps") * c.soft / (2.0 * c.deep)) + " N=" + num(c.soft / volt) + ")", kTails[k][2]);
                    r(n[static_cast<size_t>(k)], from, kWire / v("amps") + v("board"), k + 1);
                    two('D', from, to, m, 3 * k + 1), two('D', to, from, m, 3 * k + 2);
                    two('D', anode ? com : to, anode ? to : com, model(p, "D(N=2 IS=" + num(v("amps") / (std::exp((v(kTails[k][0]) - contactVolts(c, 1.0)) / (2.0 * volt)) - 1.0)) + " CJO=" + num(c.farads) + " TT=1e-08 BV=6.5 IBV=1e-05)", kTails[k][1]), 3 * k + 3);
                }
                break;
            case Is::Npn: case Is::Pnp:
                out_ << 'Q' << name_ << ' ' << n[0] << ' ' << n[1] << ' ' << n[2] << ' '
                     << model(p, std::string(p.is == Is::Npn ? "NPN" : "PNP") + "(IS=" + num(v("is")) + " BF=" + num(v("beta")) + " VAF=" + num(v("early")) + " IKF=" + num(v("knee")) + " ISE=" + num(v("leak")) + " NE="
                                     + num(v("slope")) + " BR=" + num(v("back")) + " RB=" + num(v("rb")) + " RC=" + num(v("rc")) + " RE=" + num(v("re")) + " CJE=" + num(v("cbe")) + " CJC=" + num(v("cbc")) + " TF="
                                     + num(v("transit")) + " TR=" + num(v("recover")) + ")")
                     << '\n';
                break;
            case Is::Nmos: case Is::Pmos: {
                const double s = p.is == Is::Nmos ? 1.0 : -1.0;
                out_ << 'M' << name_ << ' ' << n[0] << ' ' << n[1] << ' ' << n[2] << ' ' << n[2] << ' '
                     << model(p, std::string(p.is == Is::Nmos ? "NMOS" : "PMOS") + "(LEVEL=1 VTO=" + num(s * v("threshold")) + " KP=" + num(v("gain")) + " LAMBDA=" + num(v("lambda")) + " RD=" + num(v("ohms")) + " CGSO="
                                     + num(v("cgs")) + " CGDO=" + num(v("cgd")) + " CBD=" + num(v("cds")) + " IS=" + num(v("is")) + ")")
                     << " W=1 L=1\n";
                break;
            }
            case Is::OpAmp: {
                const double gain = std::pow(10.0, v("gain") / 20.0);
                r(n[0], n[1], v("rin"), 1);
                out_ << 'E' << name_ << ' ' << own(1) << " 0 " << n[0] << ' ' << n[1] << ' ' << num(gain) << '\n';
                r(own(1), own(2), 1000.0, 2), two('C', own(2), "0", num(gain / (2.0 * kPi * 1000.0 * v("gbw"))));
                two('B', own(3), "0", "V=min(max(V(" + own(2) + "),V(" + n[4] + ")+" + num(v("bottom")) + "),V(" + n[3] + ")-" + num(v("top")) + ")");
                r(own(3), n[2], v("ohms"), 3);
                break;
            }
            case Is::Comparator:  // an open collector: a switch to V-
                out_ << 'S' << name_ << ' ' << n[2] << ' ' << n[4] << ' ' << n[1] << ' ' << n[0] << ' ' << model(p, "SW(RON=" + num(v("ohms")) + " ROFF=1e9 VT=0 VH=1m)") << '\n';
                break;
            case Is::Not: case Is::Schmitt: case Is::And: case Is::Or: case Is::Nand: case Is::Nor: case Is::Xor: {
                const std::string half = num(0.5 * v("volts")), a = "u(V(" + n[0] + ")-" + half + ")", b = n.size() > 2 ? "u(V(" + n[1] + ")-" + half + ")" : "0";
                const std::string both = a + "*" + b, any = "(1-(1-" + a + ")*(1-" + b + "))";
                const std::string f    = p.is == Is::And ? both : p.is == Is::Nand ? "(1-" + both + ")" : p.is == Is::Or ? any : p.is == Is::Nor ? "(1-" + any + ")" : p.is == Is::Xor ? "(" + any + "-" + both + ")" : "(1-" + a + ")";
                two('B', own(1), "0", "V=" + num(v("volts")) + "*" + f);
                r(own(1), n.back(), v("ohms"));
                break;
            }
            case Is::Regulator:
                two('B', own(1), n[1], "V=max(0,min(" + num(v("volts")) + ",V(" + n[0] + "," + n[1] + ")-" + num(v("drop")) + "))");
                r(own(1), n[2], v("ohms"));
                out_ << "* " << p.name << ": the current that the regulator takes from its input is not in this netlist\n";
                break;
            case Is::Lamp:
                r(n[0], n[1], v("volts") * v("volts") / v("watts"));
                out_ << "* " << p.name << ": a lamp, as hot as at its rated voltage\n";
                break;
            case Is::Motor: {  // its flywheel is a capacitor of J/k², the torque of its load a current
                const double ohms = v("volts") / v("stall"), k = (v("volts") - v("idle") * ohms) / (v("rpm") * 2.0 * kPi / 60.0);
                r(n[0], own(1), ohms), two('L', own(1), own(2), num(v("henries"))), two('C', own(2), n[1], num(v("inertia") * 1e-7 / (k * k)));
                two('I', own(2), n[1], "DC " + num(v("idle") + v("load") * 1e-3 / k));
                break;
            }
            case Is::Pendulum:  // only its two motors, held fast
                for (int k = 0; k < 2; ++k) {
                    const size_t a = static_cast<size_t>(p.kind().pin("M1+") + 2 * k);
                    const int    b = k + 1;
                    r(n[a], own(b), v("ohms"), b), two('L', own(b), n[a + 1], num(v("henries")), b);
                }
                out_ << "* " << p.name << ": a double pendulum; here only the windings of its two motors, as if somebody held its arms\n";
                break;
            case Is::Keypad: {
                const int held = static_cast<int>(std::lround(v("held"))) - 1;
                if (held >= 0) r(n[static_cast<size_t>(held / 4)], n[static_cast<size_t>(4 + held % 4)], v("ohms"));
                out_ << "* " << p.name << ": a keypad" << (held >= 0 ? "; one key is down" : "; all its keys are up") << '\n';
                break;
            }
            case Is::Encoder:
                if (v("pull") > 0.0) r(n[3], n[0], v("pull"), 1), r(n[3], n[1], v("pull"), 2);
                out_ << "* " << p.name << ": a rotary encoder; its contacts stay open in this netlist\n";
                break;
            case Is::Joystick:
                for (int k = 0; k < 2; ++k) {
                    const double share = std::clamp(0.5 + 0.005 * (v(k ? "y" : "x") + v("centre")), 0.0, 1.0);
                    r(n[1], n[static_cast<size_t>(2 + k)], std::max(1.0, (1.0 - share) * v("ohms")), 2 * k + 1), r(n[static_cast<size_t>(2 + k)], n[0], std::max(1.0, share * v("ohms")), 2 * k + 2);
                }
                break;
            case Is::Stepper:
                r(n[2], own(1), v("ohms"), 1), two('L', own(1), n[3], num(v("henries")), 1), r(n[1], own(2), v("ohms"), 2), two('L', own(2), n[0], num(v("henries")), 2);
                out_ << "* " << p.name << ": a stepper motor; here only its two windings, as if somebody held its shaft\n";
                break;
            case Is::GearStepper:  // (the second half of each pair is wound the other way round)
                for (int k = 0; k < 4; ++k) {
                    r(n[4], own(k + 1), v("ohms"), k + 1);
                    if (k < 2) two('L', own(k + 1), n[static_cast<size_t>(k)], num(v("henries")), k + 1);
                    else two('L', n[static_cast<size_t>(k)], own(k + 1), num(v("henries")), k + 1);
                }
                for (int k = 1; k < 3; ++k) out_ << 'K' << name_ << '_' << k << " L" << name_ << '_' << k << " L" << name_ << '_' << k + 2 << " 0.9\n";
                out_ << "* " << p.name << ": a stepper motor; here only its four windings, as if somebody held its shaft\n";
                break;
            case Is::Uln2003:
                for (int k = 0; k < 4; ++k) {
                    two('V', own(k + 1), n[4], "DC " + num(v("drop")), k + 1);
                    out_ << 'S' << name_ << '_' << k + 1 << ' ' << n[static_cast<size_t>(6 + k)] << ' ' << own(k + 1) << ' ' << n[static_cast<size_t>(k)] << ' ' << n[4] << ' '
                         << model(p, "SW(RON=" + num(v("ohms")) + " ROFF=1e8 VT=2 VH=0.2)") << '\n';
                }
                break;
            case Is::Speaker: {  // the cone is a resonant circuit behind the coil
                const double k = v("bl"), m = v("grams") * 1e-3, w = 2.0 * kPi * v("hertz"), damp = m * w / v("q");
                r(n[0], own(1), v("ohms"), 1), two('L', own(1), own(2), num(v("henries")), 1);
                two('C', own(2), n[1], num(m / (k * k))), two('L', own(2), n[1], num(k * k / (m * w * w)), 2), r(own(2), n[1], k * k / damp, 2);
                break;
            }
            case Is::Relay:
                r(n[0], own(1), v("ohms")), two('L', own(1), n[1], num(v("henries")));
                r(n[2], n[3], 1e12, 1), r(n[2], n[4], v("contact"), 2);
                out_ << "* " << p.name << ": a relay; its contacts stay at rest in this netlist\n";
                break;
            case Is::Line: out_ << 'T' << name_ << ' ' << n[0] << ' ' << n[1] << ' ' << n[2] << ' ' << n[3] << " Z0=" << num(v("ohms")) << " TD=" << num(v("metres") / (kLight * v("speed") / 100.0)) << '\n'; break;
            case Is::Plates: two('C', n[0], n[1], num(kEps0 * v("er") * v("area") * 1e-4 / v("gap"))); break;
            case Is::Coil: {
                const double radius = 0.5 * v("diameter"), wire = 0.5 * v("wire");
                r(n[0], own(1), metalOf(0).rho * v("turns") * 2.0 * kPi * radius / (kPi * wire * wire));
                two('L', own(1), n[1], num(coilInductance(v("turns"), radius, v("length")) * v("core")));
                break;
            }
            case Is::Wire: {
                const double wire = 0.5 * v("diameter");
                r(n[0], own(1), metalOf(static_cast<int>(v("metal"))).rho * v("metres") / (kPi * wire * wire)), two('L', own(1), n[1], num(wireInductance(v("metres"), v("diameter"))));
                break;
            }
            default:
                out_ << "* " << p.name << ": " << p.kind().name << " (SPICE has no element for it); its pins are at";
                for (size_t k = 0; k < n.size(); ++k)
                    if (!nets_.loose[static_cast<size_t>(&p - sheet_.parts.data())][k]) out_ << ' ' << (p.kind().pins[k].name) << '=' << n[k];
                out_ << '\n';
        }
    }
};

}  // namespace

std::string spiceOf(const Sheet& s) { return Netlist(s).write(); }

}  // namespace ckt
