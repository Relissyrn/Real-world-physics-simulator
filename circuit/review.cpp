// =============================================================================
//  circuit/review.cpp  -  looks a circuit over: what is wrong, why, and a remedy
// =============================================================================
#include "review.hpp"

#include <algorithm>
#include <cmath>
#include <queue>

namespace ckt {

namespace {

const char* const kOhmSign = "\xCE\xA9";

// The next of the values that resistors are sold with everywhere (E12), upwards.
double nextE12(double ohms) {
    static const double kRow[] = {1.0, 1.2, 1.5, 1.8, 2.2, 2.7, 3.3, 3.9, 4.7, 5.6, 6.8, 8.2, 10.0};
    const double        ten    = std::pow(10.0, std::floor(std::log10(ohms)));
    for (double r : kRow)
        if (r * ten >= ohms * 0.995) return r * ten;
    return 10.0 * ten;
}
double nextOf(std::initializer_list<double> sizes, double least) {
    for (double s : sizes)
        if (s >= least) return s;
    return 0.0;
}
bool isSource(Is is) { return is == Is::Battery || is == Is::Supply || is == Is::Sine || is == Is::Generator || is == Is::Solar || is == Is::CurrentSource; }
bool isGate(Is is) { return is >= Is::Not && is <= Is::Schmitt; }

// The circuit as a net of nets: which part has which pins on a net.
struct Tap {
    int part, pin;
};
struct Map {
    const Live&                   l;
    const Sheet&                  s;
    const Nets&                   n;
    std::vector<std::vector<Tap>> at;  // by net

    explicit Map(const Live& live) : l(live), s(live.sheet()), n(live.nets()), at(static_cast<size_t>(live.nets().count) + 1) {
        for (size_t i = 0; i < s.parts.size(); ++i) {
            const Is is = s.parts[i].is;
            if (is == Is::Ground || is == Is::Label || is == Is::Note || is == Is::Probe) continue;
            for (size_t k = 0; k < n.pins[i].size(); ++k)
                if (!n.loose[i][k]) at[static_cast<size_t>(n.pins[i][k])].push_back({static_cast<int>(i), static_cast<int>(k)});
        }
    }
    const Part& part(int i) const { return s.parts[static_cast<size_t>(i)]; }
    int         net(int i, int pin) const { return n.pins[static_cast<size_t>(i)][static_cast<size_t>(pin)]; }
    // Is a pin alone? Also one is at whose wire nothing else hangs, or whose label is nowhere else.
    bool        loose(int i, int pin) const {
        const int here = net(i, pin);
        return n.loose[static_cast<size_t>(i)][static_cast<size_t>(pin)] || (on(here).size() < 2 && !(here == 0 && n.ground));
    }
    bool        wired(int i) const {
        for (size_t k = 0; k < n.pins[static_cast<size_t>(i)].size(); ++k)
            if (!loose(i, static_cast<int>(k))) return true;
        return false;
    }
    const std::vector<Tap>& on(int net) const { return at[static_cast<size_t>(net)]; }

    // The highest voltage that stands behind a net, looking through what a current passes in series; 0: nothing found.
    double behind(int from, int without) const {
        std::vector<char> been(at.size());
        std::queue<int>   next;
        double            most = 0.0;
        next.push(from), been[static_cast<size_t>(from)] = 1;
        while (!next.empty()) {
            const int here = next.front();
            next.pop();
            for (const Tap& t : on(here)) {
                const Part& p = part(t.part);
                if (t.part == without) continue;
                if (isBoard(p.is)) {
                    const Board& b = boardOf(p.is);
                    const Foot   f = b.pins[static_cast<size_t>(t.pin)].foot;
                    most           = std::max(most, f == Foot::Five || f == Foot::Input ? 5.0 : f == Foot::Ground ? 0.0 : b.logic);
                } else if (p.is == Is::Battery || p.is == Is::Supply || p.is == Is::Sine || p.is == Is::Solar) {
                    most = std::max(most, p.get("volts"));
                } else if (p.is == Is::Generator) {
                    most = std::max({most, std::fabs(p.get("high")), std::fabs(p.get("low"))});
                } else if (p.is == Is::Regulator && t.pin == 2) {
                    most = std::max(most, p.get("volts"));
                } else if ((p.is == Is::Timer && t.pin == 2) || ((isGate(p.is) || p.is == Is::FlipFlop) && t.pin >= 2)) {
                    most = std::max(most, p.is == Is::Timer ? 9.0 : p.get("volts"));
                } else if (p.kind().pins.size() == 2 || p.is == Is::Npn || p.is == Is::Pnp || p.is == Is::Nmos || p.is == Is::Pmos) {
                    for (size_t k = 0; k < p.kind().pins.size(); ++k) {
                        if (loose(t.part, static_cast<int>(k))) continue;
                        const int to = net(t.part, static_cast<int>(k));
                        if (!been[static_cast<size_t>(to)]) been[static_cast<size_t>(to)] = 1, next.push(to);
                    }
                }
            }
        }
        return most;
    }
    // A resistor that nothing but this part shares a net with: it already limits this part's current.
    int series(int i) const {
        for (size_t k = 0; k < n.pins[static_cast<size_t>(i)].size(); ++k) {
            const std::vector<Tap>& q = on(net(i, static_cast<int>(k)));
            if (q.size() != 2) continue;
            for (const Tap& t : q)
                if (t.part != i && part(t.part).is == Is::Resistor) return t.part;
        }
        return -1;
    }
    // Does a net lead, perhaps over a resistor, to a load that a computer's pin cannot feed?
    int heavy(int from) const {
        for (const Tap& t : on(from)) {
            const Is is = part(t.part).is;
            if (is == Is::Motor || is == Is::Relay || is == Is::Lamp || is == Is::Speaker || is == Is::Buzzer) return t.part;
        }
        return -1;
    }
};

struct Writer {
    std::vector<Finding> all;
    Finding&             add(Finding::Level level, int part, std::string text, std::string why) {
        Finding f;
        f.level = level, f.part = part, f.text = std::move(text), f.why = std::move(why);
        all.push_back(std::move(f));
        return all.back();
    }
};
std::string ohms(double v) { return showValue(v, kOhmSign, 3, true); }

// ---- What the drawing alone tells ------------------------------------------------------------------------------------
void openPins(const Map& m, int i, Writer& w) {
    const Part&        p = m.part(i);
    const std::string& n = p.name;
    if (!m.wired(i) || isBoard(p.is)) return;
    auto open   = [&](const char* pin) { return p.kind().pin(pin) >= 0 && m.loose(i, p.kind().pin(pin)); };
    auto supply = [&](std::initializer_list<const char*> pins) {
        std::string missing;
        for (const char* pin : pins)
            if (open(pin)) missing += (missing.empty() ? "" : " and ") + std::string(pin);
        if (!missing.empty()) w.add(Finding::Problem, p.id, n + " has no supply: " + missing + (missing.find(" and ") != std::string::npos ? " are" : " is") + " not connected.", "Without it the chip does nothing.");
    };
    auto input = [&](std::initializer_list<const char*> pins, const char* why) {
        for (const char* pin : pins)
            if (open(pin)) w.add(Finding::Warning, p.id, "The input " + std::string(pin) + " of " + n + " is not connected.", why);
    };
    auto pull = [&](const char* pin, const char* to, const char* text, const char* why) {
        if (!open(pin)) return;
        Finding& f = w.add(Finding::Warning, p.id, std::string(text) + " of " + n + " is not connected.", why);
        if (!open(to)) f.fix = Finding::Pull, f.pin = p.kind().pin(pin), f.pin2 = p.kind().pin(to), f.value = 10e3, f.offer = std::string("Put 10 k") + kOhmSign + " from " + pin + " to " + to;
    };
    switch (p.is) {
        case Is::Npn: case Is::Pnp: pull("B", "E", "The base", "Nothing decides whether it conducts."); break;
        case Is::Nmos: case Is::Pmos: pull("G", "S", "The gate", "It keeps whatever charge it catches, and the transistor may stay half open and burn."); break;
        case Is::OpAmp: case Is::Comparator: supply({"V+", "V-"}), input({"in+", "in-"}, "Its output then goes to one end, as chance has it."); break;
        case Is::Timer: supply({"VCC", "GND"}), input({"TRIG", "THR"}, "The timer waits for it for ever."); break;
        case Is::Regulator: supply({"in", "gnd"}); break;
        case Is::Bridge: supply({"VM", "GND"}); break;
        case Is::Adc: supply({"VDD", "VREF", "AGND", "DGND"}), input({"CLK", "DIN", "CS"}, "The computer cannot ask it."); break;
        case Is::Servo: supply({"+", "-"}); break;
        case Is::Ultrasonic: supply({"VCC", "GND"}); break;
        default:
            if (isGate(p.is) || p.is == Is::FlipFlop) {
                for (size_t k = 0; k < p.kind().pins.size(); ++k) {
                    const std::string pin = p.kind().pins[k].name;
                    if ((pin == "a" || pin == "b" || pin == "D" || pin == "clock") && m.loose(i, static_cast<int>(k)))
                        w.add(Finding::Warning, p.id, "The input " + pin + " of " + n + " is not connected.", "An open input of a CMOS chip picks up anything: connect it to ground or to the supply.");
                }
            } else if (p.kind().pins.size() == 2 && m.loose(i, 0) != m.loose(i, 1)) {
                w.add(Finding::Note, p.id, n + " is connected at one end only.", "No current can flow through it.");
            }
    }
}

void drawing(const Map& m, Writer& w) {
    const Sheet& s = m.s;
    bool         power = false, any = false, seen = false;
    for (size_t k = 0; k < s.parts.size(); ++k) {
        const int   i = static_cast<int>(k);
        const Part& p = m.part(i);
        if (m.l.device(i)) any = true;
        if (isSource(p.is) || (isBoard(p.is) && p.get("usb") > 0.5) || isGate(p.is) || p.is == Is::FlipFlop) power = true;
        if (p.is == Is::Probe || p.is == Is::Voltmeter || p.is == Is::Ammeter || p.trace) seen = true;
        if (p.is == Is::Ground || p.is == Is::Label || p.is == Is::Note || p.is == Is::Probe) continue;
        openPins(m, i, w);
        const bool two = p.kind().pins.size() == 2 && !m.loose(i, 0) && !m.loose(i, 1);
        if (two && m.net(i, 0) == m.net(i, 1) && p.is != Is::Wire) {
            if (isSource(p.is) && p.is != Is::CurrentSource) w.add(Finding::Problem, p.id, p.name + " is short-circuited: both its pins are on the same net.", "Its whole current flows through the wire, and everything else gets nothing.");
            else w.add(Finding::Note, p.id, p.name + " does nothing: both its pins are on the same net.", "A wire leads around it.");
        }
        if (isBoard(p.is)) {
            const Board& b = boardOf(p.is);
            bool         used = false, ground = false;
            for (size_t q = 0; q < b.pins.size(); ++q) {
                if (m.loose(i, static_cast<int>(q))) continue;
                if (b.pins[q].foot == Foot::Ground) ground = true;
                else used = true;
            }
            if (used && !ground) {
                int pin = -1;
                for (size_t q = 0; q < b.pins.size(); ++q)
                    if (b.pins[q].foot == Foot::Ground && pin < 0) pin = static_cast<int>(q);
                Finding& f = w.add(Finding::Problem, p.id, "No ground of " + p.name + " is connected.", "A current needs a way back: what is connected to its pins must have the same 0 V as the computer.");
                f.fix = Finding::Ground, f.pin = pin, f.offer = "Put a ground symbol at its GND";
            }
        }
        // A coil that a transistor switches, and no way out for its current.
        if ((p.is == Is::Relay || p.is == Is::Motor) && !m.loose(i, 0) && !m.loose(i, 1) && m.net(i, 0) != m.net(i, 1)) {
            for (int side = 0; side < 2; ++side) {
                int  by   = -1;
                bool low  = true;  // the transistor joins it to ground, not to the supply
                bool path = false;
                for (const Tap& t : m.on(m.net(i, side))) {
                    const Part& q = m.part(t.part);
                    if ((q.is == Is::Npn || q.is == Is::Nmos || q.is == Is::Pnp || q.is == Is::Pmos) && t.pin == 0) by = t.part, low = q.is == Is::Npn || q.is == Is::Nmos;
                    if ((q.is == Is::Diode || q.is == Is::Zener || q.is == Is::Capacitor) && t.part != i) path = true;
                }
                if (by < 0 || path) continue;
                Finding& f = w.add(Finding::Warning, p.id, m.part(by).name + " switches the coil of " + p.name + " without a diode beside it.",
                                   "When " + m.part(by).name + " opens, the current in the coil goes on and drives the voltage up until something breaks down. A diode lets it run out harmlessly.");
                f.fix = Finding::Beside, f.pin = low ? side : 1 - side, f.pin2 = low ? 1 - side : side, f.offer = "Put a diode beside " + p.name;
                break;
            }
        }
    }
    // Two outputs on one net.
    for (const std::vector<Tap>& q : m.at) {
        int first = -1;
        for (const Tap& t : q) {
            const Part& p   = m.part(t.part);
            const bool  out = (p.is == Is::OpAmp && t.pin == 2) || (p.is == Is::Timer && t.pin == p.kind().pin("OUT")) || (isGate(p.is) && t.pin == static_cast<int>(p.kind().pins.size()) - 1) || (p.is == Is::FlipFlop && (t.pin == 2 || t.pin == 3))
                          || (p.is == Is::Bridge && (t.pin == p.kind().pin("OUT1") || t.pin == p.kind().pin("OUT2")));
            if (!out) continue;
            if (first < 0) first = t.part;
            else {
                w.add(Finding::Problem, p.id, "The outputs of " + m.part(first).name + (first == t.part ? "" : " and " + p.name) + " are joined.", "When one is high and the other low they fight each other, and a large current flows.");
                break;
            }
        }
    }
    if (any && !power) w.add(Finding::Note, 0, "Nothing gives power here.", "Add a battery, a supply or a computer with its USB cable.");
    if (any && power && !seen) w.add(Finding::Note, 0, "Nothing is on the scope.", "Put a probe on a wire, or switch on the trace of a part.");
    if (any && power && !m.n.ground && m.n.zeroPart >= 0) {
        const Part& p = m.part(m.n.zeroPart);
        Finding&    f = w.add(Finding::Note, p.id, std::string("There is no ground symbol: ") + p.name + "." + p.kind().pins[static_cast<size_t>(m.n.zeroPin)].name + " counts as 0 V.", "All voltages are measured from there.");
        f.fix = Finding::Ground, f.pin = m.n.zeroPin, f.offer = "Put a ground symbol there";
    }
}

// ---- What the running circuit tells --------------------------------------------------------------------------------------
// Remedies for a part that has to bear too much.
void limitLed(const Map& m, int i, Finding& f) {
    const Part&  p     = m.part(i);
    const double volts = std::max(m.behind(m.net(i, 0), i), m.behind(m.net(i, 1), i)), want = nextE12(std::max(10.0, (volts - p.get("volts")) / (0.7 * p.get("amps"))));
    const int    r     = m.series(i);
    if (r >= 0 && m.part(r).get("ohms") >= want) return;  // (it cannot have been that)
    if (r >= 0) f.fix = Finding::Set, f.other = m.part(r).id, f.key = "ohms", f.value = want, f.offer = "Make " + m.part(r).name + " " + ohms(want);
    else f.fix = Finding::Series, f.pin = 0, f.value = want, f.offer = "Put " + ohms(want) + " in series";
}
void largerResistor(double watts, Finding& f) {
    const double size = nextOf({0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 25.0, 50.0, 100.0}, 1.5 * watts);
    if (size > 0.0) f.fix = Finding::Set, f.key = "watts", f.value = size, f.offer = "Take one for " + showValue(size, "W", 3, true);
}
void strongerCapacitor(double volts, Finding& f) {
    const double size = nextOf({6.3, 10.0, 16.0, 25.0, 35.0, 50.0, 63.0, 100.0, 200.0, 400.0, 630.0, 1000.0, 2000.0}, 1.3 * volts);
    if (size > 0.0) f.fix = Finding::Set, f.key = "volts", f.value = size, f.offer = "Take one for " + showValue(size, "V", 3, true);
}

void running(const Map& m, Writer& w) {
    const Live& l     = m.l;
    const bool  never = !l.error().empty() && l.time() <= 0.0;  // nothing has been worked out: all voltages are 0
    if (!l.error().empty()) {
        const int   i    = l.errorPart() ? m.s.part(l.errorPart()) : -1;
        std::string text = i >= 0 ? m.part(i).name + ": " : l.errorNet() > 0 && l.errorNet() <= m.n.count ? "At " + m.n.names[static_cast<size_t>(l.errorNet())] + ": " : "";
        const bool ends = !l.engine() || !l.engine()->endless(), large = l.engine() && (l.engine()->tooLarge() || l.engine()->tooDense());
        w.add(Finding::Problem, l.errorPart(), text + l.error(), large ? "Draw only a part of it, or put sources where the rest was."
                                                               : ends ? "Look for parts that contradict each other here, such as two sources in parallel."
                                                                      : "An ideal amplifier feeds itself: it knows no supply that would stop it. An op-amp stops at its supplies.");
    }
    for (size_t k = 0; k < m.s.parts.size(); ++k) {
        const int     i = static_cast<int>(k);
        const Part&   p = m.part(i);
        const Device* d = l.device(i);
        if (!d) continue;
        if (d->burnt) {
            const bool turned = d->fault.find("wrong way round") != std::string::npos;
            Finding&   f = w.add(Finding::Problem, p.id, p.name + " has burnt out. " + d->fault, p.is == Is::Led ? "An LED does not limit its own current: a resistor in series does." : p.is == Is::Fuse ? "It did what it is for. Find what drew so much." : "Find the reason before you put in a new one.");
            f.fix = Finding::Replace, f.offer = "Put in a new one", f.renew = true;
            if (p.is == Is::Led) limitLed(m, i, f);
            else if (turned) f.fix = Finding::Turn, f.offer = "Put in a new one, turned round";
            for (const Limit& q : l.limits(i)) {
                if (p.is == Is::Resistor && q.most > q.allowed) largerResistor(q.most, f);
                if ((p.is == Is::Capacitor || p.is == Is::Electrolytic) && !turned && q.most > q.allowed) strongerCapacitor(q.most, f);
            }
            continue;
        }
        if (!m.wired(i) && !isBoard(p.is)) continue;
        for (const Limit& q : l.limits(i)) {
            const std::string what = q.what, now = showValue(what == "Voltage" ? q.most : q.lasting, q.unit, 3), allowed = showValue(q.allowed, q.unit, 3, true);
            if (p.is == Is::Led && q.lasting > 1.05 * q.allowed) {
                limitLed(m, i, w.add(Finding::Problem, p.id, p.name + " carries " + now + ". It is made for " + allowed + ".", "An LED does not limit its own current: a resistor in series does."));
            } else if (p.is == Is::Resistor && q.most > 1.02 * q.allowed) {
                largerResistor(q.most, w.add(Finding::Warning, p.id, p.name + " has to turn " + showValue(q.most, "W", 3) + " into heat. It is made for " + allowed + ".", "It gets too hot. A larger one stays cool."));
            } else if ((p.is == Is::Capacitor || p.is == Is::Electrolytic) && q.most > q.allowed) {
                strongerCapacitor(q.most, w.add(Finding::Problem, p.id, p.name + " had " + now + " across it. It is made for " + allowed + ".", "Above its rated voltage it breaks through sooner or later."));
            } else if (p.is == Is::Supply && what == "Current" && q.lasting > 0.99 * q.allowed) {
                w.add(Finding::Warning, p.id, p.name + " is at its limit of " + allowed + ": only " + showValue(std::fabs(l.across(i)), "V", 3) + " are left of its " + showValue(p.get("volts"), "V", 3, true) + ".", "The circuit wants more than it gives. Raise the limit, or look for a short circuit.");
            } else if (p.is == Is::Inductor && q.most > 1.05 * q.allowed) {
                w.add(Finding::Warning, p.id, "The core of " + p.name + " is full: " + showValue(q.most, "A", 3) + " flowed, it holds " + allowed + ".", "Beyond that the coil resists the current far less, and the current shoots up.");
            } else if ((p.is == Is::Npn || p.is == Is::Pnp || p.is == Is::Nmos || p.is == Is::Pmos) && what == "Voltage" && q.most > q.allowed) {
                w.add(Finding::Problem, p.id, p.name + " had " + now + " across it. It stands " + allowed + ".", "Above that it breaks down. With a coil in the circuit, a diode beside the coil helps.");
            } else if (what == "Gate" && q.most > q.allowed) {
                w.add(Finding::Problem, p.id, "The gate of " + p.name + " got " + showValue(q.most, "V", 3) + ". It stands " + allowed + ".", "Its glass layer breaks through, and the transistor is gone.");
            } else if (what == "Base, in reverse" && q.most > q.allowed) {
                w.add(Finding::Warning, p.id, "The base of " + p.name + " was " + showValue(q.most, "V", 3) + (p.is == Is::Npn ? " below" : " above") + " its emitter. It stands " + allowed + ".",
                      "There it conducts backwards, as a Zener diode does. That upsets the circuit, and the gain suffers for good. A diode in series with the base or the emitter keeps it away.");
            } else if (what == "Heat" && q.most > 1.02 * q.allowed && p.is != Is::Resistor) {
                std::string why = "Without a heat sink it gets too hot.";
                if (p.is == Is::Nmos && l.volts(i, 1) - l.volts(i, 2) < p.get("threshold") + 2.0 && l.across(i) > 0.2) why = "Its gate gets too little to open it fully. A type for logic levels conducts well at 3.3 V, and stays cool.";
                w.add(Finding::Warning, p.id, p.name + " turns " + showValue(q.most, "W", 3) + " into heat. It is made for " + allowed + ".", why);
            } else if (what == "Current" && p.is != Is::Led && p.is != Is::Supply && p.is != Is::Inductor && p.is != Is::Fuse && q.lasting > 1.02 * q.allowed) {
                w.add(Finding::Problem, p.id, p.name + " carries " + now + ". It is made for " + allowed + ".", "Take a stronger one, or make the current smaller.");
            } else if (what == "Contact" && q.now > 1.02 * q.allowed) {
                w.add(Finding::Problem, p.id, "The contact of " + p.name + " carries " + now + ". It is made for " + allowed + ".", "The contacts weld together.");
            }
        }
        if (p.is == Is::Electrolytic && l.means(i).volts < -0.3) {
            Finding& f = w.add(Finding::Problem, p.id, p.name + " is the wrong way round: it has " + showValue(l.means(i).volts, "V", 3) + " from + to \xE2\x88\x92.", "Its insulating layer dissolves; it gets hot and bursts.");
            f.fix = Finding::Turn, f.offer = "Turn it round";
        }
        if (!isBoard(p.is)) continue;
        // ---- A computer
        const Board&    b = boardOf(p.is);
        const Computer& c = *l.computer(i);
        if (!c.translated() || !c.mistake().text.empty()) {
            const ScriptError e = c.mistake();
            Finding&          f = w.add(Finding::Problem, p.id, "The program of " + p.name + " has a mistake" + (e.line > 0 ? " in line " + std::to_string(e.line) : std::string()) + ": " + e.text, "It stopped there.");
            f.line = e.line;
        }
        if (never) continue;
        const int five = [&] {
            for (size_t q = 0; q < b.pins.size(); ++q)
                if (b.pins[q].foot == Foot::Five) return static_cast<int>(q);
            return 0;
        }();
        const double rail = l.volts(i, five) - l.volts(i, bottomOf(p));
        if (!c.on()) {
            if (p.get("usb") < 0.5) w.add(Finding::Problem, p.id, p.name + " has no power.", "Its USB cable is not in, and its supply pin gets too little. Connect 5 V, or switch the cable on.");
            else w.add(Finding::Problem, p.id, p.name + " is off: its 5 V pin has only " + showValue(rail, "V", 3) + ".", "Something draws more than its USB cable gives. Feed large loads from a supply of their own.");
        } else if (c.restarts() > 0) {
            w.add(Finding::Warning, p.id, p.name + " has restarted " + (c.restarts() == 1 ? std::string("once") : std::to_string(c.restarts()) + " times") + ": its supply broke down.", "Motors and servos draw far more when they start. Feed them from a supply of their own, with a common ground.");
        } else if (b.language == Language::Python && b.is != Is::Pico && c.lowest() < 4.63) {
            w.add(Finding::Warning, p.id, p.name + " had only " + showValue(c.lowest(), "V", 3) + " on its 5 V pin.", "Below 4.63 V a Raspberry Pi warns and slows down. Feed large loads from a supply of their own.");
        }
        for (size_t q = 0; q < b.pins.size(); ++q) {
            const int pin = static_cast<int>(q);
            if (b.pins[q].foot != Foot::Gpio || m.loose(i, pin)) continue;
            const std::string name = p.name + "." + b.pins[q].name;
            double            clamp = 0.0;
            const double      peak = l.pinPeak(i, pin, clamp);
            if (c.look(pin).dead) {
                Finding& f = w.add(Finding::Problem, p.id, "The pin " + name + " is destroyed.", d->fault.empty() ? "Find the reason before you put in a new computer." : d->fault);
                f.pin = pin, f.fix = Finding::Replace, f.renew = true, f.offer = "Take a new " + std::string(b.name);
                if (peak > b.logic + 0.45) f.fix = Finding::Series, f.value = 10e3, f.offer = "Put " + ohms(10e3) + " in series and take a new " + b.name;
            } else if (peak > b.logic + 0.45 && clamp > 5e-4) {
                Finding& f = w.add(Finding::Problem, p.id, name + " got " + showValue(peak, "V", 3) + ". It stands " + showValue(b.logic, "V", 2) + ".", "The current through its protection diode destroys the pin in time. A resistor keeps it small; two divide the voltage.");
                f.fix = Finding::Series, f.pin = pin, f.value = 10e3, f.offer = "Put " + ohms(10e3) + " in series";
            } else if (std::fabs(l.amps(i, pin)) > 1.05 * b.pinAmps) {
                const int load = m.heavy(m.net(i, pin));
                Finding&  f    = w.add(Finding::Problem, p.id, name + " carries " + showValue(std::fabs(l.amps(i, pin)), "A", 3) + ". " + showValue(b.pinAmps, "A", 2) + " is what it may.",
                                       load >= 0 ? "A pin gives a signal, not power: let it switch a transistor, and that " + m.part(load).name + "." : "A resistor in series makes the current smaller.");
                f.pin = pin;
                const double want = nextE12(b.logic / (0.5 * b.pinAmps));
                if (load < 0) f.fix = Finding::Series, f.value = want, f.offer = "Put " + ohms(want) + " in series";
            }
        }
    }
}

// ---- Remedies ----------------------------------------------------------------------------------------------------------------
// Which pins of these parts are connected with each other: for each pin, the first one of its net.
std::vector<int> groups(const Sheet& s, const std::vector<int>& ids) {
    const Nets         n = s.nets();
    std::vector<int>   r, first(static_cast<size_t>(n.count) + 1, -1);
    for (int id : ids) {
        const int i = s.part(id);
        if (i < 0) continue;
        for (int net : n.pins[static_cast<size_t>(i)]) {
            int& f = first[static_cast<size_t>(net)];
            if (f < 0) f = static_cast<int>(r.size());
            r.push_back(f);
        }
    }
    return r;
}
// The same after pin 'k' has been taken out of its net.
std::vector<int> parted(std::vector<int> g, int k) {
    const int was = g[static_cast<size_t>(k)];
    int       heir = -1;
    for (int j = 0; j < static_cast<int>(g.size()); ++j) {
        if (j == k || g[static_cast<size_t>(j)] != was) continue;
        if (heir < 0) heir = j;
        g[static_cast<size_t>(j)] = heir;
    }
    g[static_cast<size_t>(k)] = k;
    return g;
}
// Is there room for a part here, with a step of air around it?
bool room(const Sheet& s, const Part& p, int onWire) {
    Rect a = s.box(p);
    for (const Pin& k : p.kind().pins) {
        const Spot at = p.place(k.x, k.y);
        a.take(at.x, at.y);
    }
    const Rect wide{a.x0 - 0.9, a.y0 - 0.9, a.x1 + 0.9, a.y1 + 0.9};
    for (const Part& o : s.parts) {
        if (s.box(o).meets(wide)) return false;
        for (size_t k = 0; k < o.kind().pins.size(); ++k) {
            const Spot at = o.pin(static_cast<int>(k));
            if (a.holds(at.x, at.y, onWire ? 0.0 : 0.9)) {
                bool own = false;
                for (size_t q = 0; q < p.kind().pins.size(); ++q) own = own || p.pin(static_cast<int>(q)) == at;
                if (!own || !onWire) return false;
            }
        }
    }
    for (const Wire& w : s.wires) {
        if (w.id == onWire) continue;
        for (size_t k = 0; k + 1 < w.pts.size(); ++k) {
            const Rect line{std::min<double>(w.pts[k].x, w.pts[k + 1].x), std::min<double>(w.pts[k].y, w.pts[k + 1].y), std::max<double>(w.pts[k].x, w.pts[k + 1].x), std::max<double>(w.pts[k].y, w.pts[k + 1].y)};
            const Rect body{a.x0 + 0.1, a.y0 + 0.1, a.x1 - 0.1, a.y1 - 0.1};
            if (line.meets(onWire ? body : Rect{a.x0 - 0.4, a.y0 - 0.4, a.x1 + 0.4, a.y1 + 0.4})) return false;
        }
    }
    return true;
}
// The free places around a spot, the nearest first.
std::vector<Spot> around(Spot c, int far) {
    std::vector<Spot> all;
    for (int y = -far; y <= far; ++y)
        for (int x = -far; x <= far; ++x) all.push_back({c.x + x, c.y + y});
    std::sort(all.begin(), all.end(), [&](const Spot& a, const Spot& b) {
        const int da = (a.x - c.x) * (a.x - c.x) + (a.y - c.y) * (a.y - c.y), db = (b.x - c.x) * (b.x - c.x) + (b.y - c.y) * (b.y - c.y);
        return da != db ? da < db : a < b;
    });
    return all;
}
bool lead(Sheet& s, Spot a, Spot b) {
    const std::vector<Spot> way = Router(s).path(a, b);
    if (way.size() < 2 && a != b) return false;
    s.join(way), s.tidy();
    return true;
}
Part resistor(double value) {
    Part p = makePart(Is::Resistor);
    p.put("ohms", value);
    return p;
}

// A resistor into the wire at a pin: on a straight stretch of it if there is one, else beside the pin.
bool series(Sheet& s, int id, int pin, double value) {
    const int i = s.part(id);
    if (i < 0) return false;
    const Spot             at = s.parts[static_cast<size_t>(i)].pin(pin);
    std::vector<int>       ids;
    int                    k = pin;
    for (const Part& p : s.parts) ids.push_back(p.id);
    for (int j = 0; j < i; ++j) k += static_cast<int>(s.parts[static_cast<size_t>(j)].kind().pins.size());
    const std::vector<int> want = parted(groups(s, ids), k);
    std::vector<int>       here;
    for (const Wire& w : s.wires)
        if (w.pts.front() == at || w.pts.back() == at) here.push_back(w.id);
    if (here.empty()) return false;
    if (here.size() == 1) {
        const Wire        w   = s.wires[static_cast<size_t>(s.wire(here[0]))];
        std::vector<Spot> pts = w.pts;
        if (pts.front() != at) std::reverse(pts.begin(), pts.end());
        for (size_t q = 0; q + 1 < pts.size(); ++q) {
            const Spot a = pts[q], b = pts[q + 1];
            const int  far = std::abs(b.x - a.x) + std::abs(b.y - a.y), dx = (b.x > a.x) - (b.x < a.x), dy = (b.y > a.y) - (b.y < a.y);
            for (int g = 2; g + 2 <= far; ++g) {
                Part p = resistor(value);
                p.at   = {a.x + dx * g, a.y + dy * g};
                p.turn = dx > 0 ? 0 : dx < 0 ? 2 : dy > 0 ? 1 : 3;
                if (!room(s, p, w.id)) continue;
                Sheet     t = s;
                const int n = t.parts[static_cast<size_t>(t.add(p))].id;
                t.tidy();
                if (!t.insert(n)) continue;
                t.tidy();
                if (groups(t, ids) != want) continue;
                s = std::move(t);
                return true;
            }
        }
    }
    // Beside the pin: its wires then end at the resistor.
    int tried = 0;
    for (const Spot& c : around(at, 9))
        for (int turn = 0; turn < 4; ++turn) {
            Part p = resistor(value);
            p.at = c, p.turn = turn;
            const Spot a = p.pin(0), b = p.pin(1);
            if (std::abs(a.x - at.x) + std::abs(a.y - at.y) >= std::abs(b.x - at.x) + std::abs(b.y - at.y)) continue;
            Sheet                          t = s;
            std::vector<Spot>              ends;
            for (int w : here) {
                const Wire& e = t.wires[static_cast<size_t>(t.wire(w))];
                ends.push_back(e.pts.front() == at ? e.pts.back() : e.pts.front());
            }
            t.erase(std::set<int>(here.begin(), here.end()));
            if (!room(t, p, 0)) continue;
            if (++tried > 24) return false;
            t.add(p), t.tidy();
            bool ok = lead(t, at, a);
            for (const Spot& e : ends) ok = ok && lead(t, b, e);
            if (!ok || groups(t, ids) != want) continue;
            s = std::move(t);
            return true;
        }
    return false;
}
// A part with two pins between two spots, beside them; nothing else is to change.
bool beside(Sheet& s, Part p, Spot first, Spot second) {
    std::vector<int> ids;
    for (const Part& o : s.parts) ids.push_back(o.id);
    const std::vector<int> want  = groups(s, ids);
    const Spot             mid{(first.x + second.x) / 2, (first.y + second.y) / 2};
    int                    tried = 0;
    // Along the line from one to the other, if it is straight.
    const int along = std::abs(second.x - first.x) >= std::abs(second.y - first.y) ? (second.x >= first.x ? 0 : 2) : (second.y >= first.y ? 1 : 3);
    for (int turn : {along, (along + 1) & 3, (along + 3) & 3})
        for (const Spot& c : around(mid, 10)) {
            p.at = c, p.turn = turn;
            if (!room(s, p, 0)) continue;
            if (++tried > 40) return false;
            Sheet t = s;
            t.add(p), t.tidy();
            if (!lead(t, p.pin(0), first) || !lead(t, p.pin(1), second) || groups(t, ids) != want) continue;
            s = std::move(t);
            return true;
        }
    return false;
}
bool ground(Sheet& s, Spot at) {
    // Below the pin if nothing is in the way, else a little beside it.
    std::vector<int> ids;
    for (const Part& o : s.parts)
        if (o.is != Is::Ground) ids.push_back(o.id);
    const Nets n = s.nets();
    for (const Spot& c : around(at, 6)) {
        Part p = makePart(Is::Ground, c);
        Rect a = s.box(p);
        bool free = true;
        for (const Part& o : s.parts) free = free && !s.box(o).meets(a);
        for (const Wire& w : s.wires)
            for (size_t k = 0; k + 1 < w.pts.size() && free; ++k) {
                const Rect line{std::min<double>(w.pts[k].x, w.pts[k + 1].x), std::min<double>(w.pts[k].y, w.pts[k + 1].y), std::max<double>(w.pts[k].x, w.pts[k + 1].x), std::max<double>(w.pts[k].y, w.pts[k + 1].y)};
                free = !line.meets(Rect{a.x0, a.y0 + 0.3, a.x1, a.y1}) && (c == at || !line.holds(c.x, c.y));
            }
        for (const Part& o : s.parts)
            for (size_t k = 0; k < o.kind().pins.size() && free && c != at; ++k) free = o.pin(static_cast<int>(k)) != c;
        if (!free) continue;
        Sheet t = s;
        t.add(p), t.tidy();
        if (c != at && !lead(t, c, at)) continue;
        // What was apart stays apart, but for the ground.
        const std::vector<int> was = groups(s, ids), now = groups(t, ids);
        if (n.ground ? t.nets().count + 1 < n.count : was != now) continue;
        s = std::move(t);
        return true;
    }
    return false;
}

}  // namespace

std::vector<Finding> review(const Live& l) {
    Writer w;
    if (l.sheet().parts.empty()) return {};
    const Map m(l);
    running(m, w);
    drawing(m, w);
    std::stable_sort(w.all.begin(), w.all.end(), [](const Finding& a, const Finding& b) { return a.level > b.level; });
    return std::move(w.all);
}

bool mend(Sheet& s, const Finding& f, std::string& error) {
    error.clear();
    const int i = s.part(f.part);
    if (i < 0) return error = "The part is no longer there.", false;
    Part&      p     = s.parts[static_cast<size_t>(i)];
    const auto count = static_cast<int>(p.kind().pins.size());
    if (f.pin >= count || f.pin2 >= count) return error = "The part has changed.", false;
    bool done = false;
    switch (f.fix) {
        case Finding::Series: done = f.pin >= 0 && series(s, f.part, f.pin, f.value); break;
        case Finding::Set: {
            const int o = f.other ? s.part(f.other) : i;
            done        = o >= 0 && s.parts[static_cast<size_t>(o)].put(f.key.c_str(), f.value);
            if (done) s.parts[static_cast<size_t>(o)].model.clear();
            break;
        }
        case Finding::Beside: {
            Part d = makePart(Is::Diode);
            applyModel(d, "1N4007");
            done = f.pin >= 0 && f.pin2 >= 0 && beside(s, d, p.pin(f.pin), p.pin(f.pin2));
            break;
        }
        case Finding::Pull: done = f.pin >= 0 && f.pin2 >= 0 && beside(s, resistor(f.value), p.pin(f.pin), p.pin(f.pin2)); break;
        case Finding::Turn: p.turn = (p.turn + 2) & 3, s.tidy(), done = true; break;
        case Finding::Ground: done = f.pin >= 0 && ground(s, p.pin(f.pin)); break;
        default: error = "There is nothing to be done on the sheet."; return false;
    }
    if (!done) error = "There is no room for it beside " + s.parts[static_cast<size_t>(i)].name + ". Make some, then try again.";
    return done;
}

}  // namespace ckt
