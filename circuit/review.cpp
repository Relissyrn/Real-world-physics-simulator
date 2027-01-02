// =============================================================================
//  circuit/review.cpp  -  looks a circuit over: what is wrong, why, and a remedy
// =============================================================================
#include "review.hpp"

#include "camera.hpp"
#include "cards.hpp"
#include "letters.hpp"
#include "modules.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <map>
#include <queue>
#include <set>
#include <sstream>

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
            if (is == Is::Ground || is == Is::Label || is == Is::Note || is == Is::Probe || is == Is::Router) continue;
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
                    most           = std::max(most, f == Foot::Five || f == Foot::Input ? 5.0 : f == Foot::Ground || f == Foot::Camera ? 0.0 : b.logic);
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
    // A resistor that nothing but this part shares a net with: it already limits this part's current. (At one of its pins, or at any.)
    int series(int i, int pin = -1) const {
        for (size_t k = 0; k < n.pins[static_cast<size_t>(i)].size(); ++k) {
            if (pin >= 0 && static_cast<int>(k) != pin) continue;
            const std::vector<Tap>& q = on(net(i, static_cast<int>(k)));
            if (q.size() != 2) continue;
            for (const Tap& t : q)
                if (t.part != i && part(t.part).is == Is::Resistor) return t.part;
        }
        return -1;
    }
    // Ground, or something that feeds the circuit, is at this net.
    bool feeds(int here) const {
        if (here == 0 && n.ground) return true;
        for (const Tap& t : on(here)) {
            const Part& p = part(t.part);
            const Foot  f = isBoard(p.is) ? boardOf(p.is).pins[static_cast<size_t>(t.pin)].foot : Foot::Gpio;
            if (isSource(p.is) || (p.is == Is::Regulator && t.pin == 2) || f == Foot::Ground || f == Foot::Five || f == Foot::Three || f == Foot::Input || f == Foot::Rail) return true;
        }
        return false;
    }
    // The nets that a signal gets to from one, itself and those behind resistors.
    std::vector<int> reach(int from) const {
        std::vector<int> all{from};
        for (size_t k = 0; k < all.size() && k < 40; ++k)
            for (const Tap& t : on(all[k])) {
                if (part(t.part).is != Is::Resistor || loose(t.part, 1 - t.pin)) continue;
                const int to = net(t.part, 1 - t.pin);
                if (!feeds(to) && std::find(all.begin(), all.end(), to) == all.end()) all.push_back(to);
            }
        return all;
    }
    // Which pin of a computer is this GPIO? -1: none that is connected.
    int pinOf(int board, int gpio) const {
        const std::vector<HeaderPin>& pins = boardOf(part(board).is).pins;
        for (size_t k = 0; k < pins.size(); ++k)
            if (pins[k].gpio == gpio && gpio >= 0) return loose(board, static_cast<int>(k)) ? -1 : static_cast<int>(k);
        return -1;
    }
    // Does a net lead, perhaps over a resistor, to a load that a computer's pin cannot feed?
    int heavy(int from) const {
        for (const Tap& t : on(from)) {
            const Is is = part(t.part).is;
            if (is == Is::Motor || is == Is::Relay || is == Is::Lamp || is == Is::Speaker || is == Is::Buzzer || is == Is::GearStepper || is == Is::Stepper) return t.part;
            if (is == Is::Pendulum && t.pin >= part(t.part).kind().pin("M1+")) return t.part;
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
const char* const kMotor1[2] = {"M1+", "M1-"};  // of the double pendulum
const char* const kMotor2[2] = {"M2+", "M2-"};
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
    auto wire = [&](std::initializer_list<const char*> pins, const char* why) {
        for (const char* pin : pins)
            if (open(pin)) w.add(Finding::Warning, p.id, std::string(pin) + " of " + n + " is not connected.", why);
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
        case Is::Rgb:
            wire({"COM"}, "All three colours share this leg: without it no current can flow.");
            if (open("R") && open("G") && open("B")) w.add(Finding::Note, p.id, "No colour of " + n + " is connected.", "No current can flow through it.");
            break;
        case Is::Bridge: supply({"VM", "GND"}); break;
        case Is::Adc: supply({"VDD", "VREF", "AGND", "DGND"}), input({"CLK", "DIN", "CS"}, "The computer cannot ask it."); break;
        case Is::Servo: supply({"+", "-"}); break;
        case Is::Ultrasonic: supply({"VCC", "GND"}); break;
        case Is::Oled: case Is::TextLcd: case Is::Climate: case Is::Motion: case Is::Lux: case Is::Clock: case Is::Volts16: case Is::Power: case Is::Dac12: case Is::Expander: case Is::Servos16: case Is::Memory:
            supply({"VCC", "GND"}), input({"SCL", "SDA"}, "Both lines of the bus have to lead to the computer: over them the two talk.");
            break;
        case Is::Lcd16: {
            supply({"VDD", "VSS"}), wire({"E"}, "Each time that it goes down, the display takes what lies at its other pins: without it nothing gets in.");
            input({"RS"}, "It tells letters from commands. Open, it is high, and every command becomes a letter.");
            std::string missing;
            int         lower = 0;
            for (const char* pin : {"D4", "D5", "D6", "D7"})
                if (open(pin)) missing += (missing.empty() ? "" : ", ") + std::string(pin);
            for (const char* pin : {"D0", "D1", "D2", "D3"}) lower += !open(pin);
            if (!missing.empty()) w.add(Finding::Warning, p.id, missing + " of " + n + (missing.size() > 2 ? " are" : " is") + " not connected.", "Every half byte comes over D4 to D7: an open line is always high.");
            else if (lower > 0 && lower < 4) w.add(Finding::Warning, p.id, "Only some of D0 to D3 of " + n + " are connected.", "With eight data lines it needs all of them, with four none of these.");
            if (open("RW")) {
                Finding& f = w.add(Finding::Problem, p.id, "RW of " + n + " hangs in the air.", "Open, it is high: then the display waits for somebody to read from it, and takes nothing in. Nearly every program only writes: RW belongs to ground.");
                f.fix = Finding::Ground, f.pin = p.kind().pin("RW"), f.offer = "Join RW to ground";
            }
            if (open("V0") && !open("VDD")) {
                const TextPanel* t     = dynamic_cast<const TextPanel*>(m.l.device(i));
                const double     best  = t ? t->contrast().best : p.get("glass");
                const double     volts = m.l.time() > 0.0 ? m.l.volts(i, p.kind().pin("VDD")) - m.l.volts(i, p.kind().pin("VSS")) : 5.0, more = volts - best;
                Finding&         f     = w.add(Finding::Warning, p.id, "V0 of " + n + " is not connected, so nothing can be seen on it.",
                                               "What lies between VDD and V0 makes its dots show: " + showValue(best, "V", 2) + " for this one. Usually a potentiometer of 10 k" + kOhmSign + " between VDD and ground sets V0; one resistor to ground does it, too.");
                if (more > 0.1 && !open("VSS")) f.fix = Finding::Pull, f.pin = p.kind().pin("V0"), f.pin2 = p.kind().pin("VSS"), f.value = nextE12(0.9 * more / best * kLadder), f.offer = "Put " + ohms(f.value) + " from V0 to VSS";
                else f.fix = Finding::Ground, f.pin = p.kind().pin("V0"), f.offer = "Join V0 to ground";
            }
            if (open("A") && open("K")) {
                if (p.get("colour") < 0.5) w.add(Finding::Note, p.id, "The light of " + n + " is not connected.", "White letters on blue are hardly to be read without the light behind them: A belongs to the plus, K to ground.");
            } else if (open("A") || open("K")) {
                w.add(Finding::Warning, p.id, std::string(open("A") ? "A" : "K") + " of " + n + " is not connected.", "The light behind the letters needs both, A and K.");
            }
            break;
        }
        case Is::Gps: supply({"VCC", "GND"}), wire({"TX"}, "There it says where it is: TX leads to RX of the computer."); break;
        case Is::Damp: supply({"VCC", "GND"}), wire({"DATA"}, "Over this one wire the computer asks, and it answers."); break;
        case Is::Dallas: supply({"VCC", "GND"}), wire({"DQ"}, "Over this one wire the computer asks, and it answers."); break;
        case Is::SdCard: supply({"VCC", "GND"}), input({"SCK", "MOSI", "CS"}, "It takes three signals to ask it for something."), wire({"MISO"}, "Over it the card answers, and its files come."); break;
        case Is::Tft: supply({"VCC", "GND"}), input({"SCK", "MOSI", "DC", "CS"}, "It takes four signals to write on it. (CS may lie at ground if the display is alone.)"); break;
        case Is::Matrix: case Is::Banner: case Is::Digits8: supply({"VCC", "GND"}), input({"DIN", "CS", "CLK"}, "It needs all three: the data, their clock, and CS, which says when they are complete."); break;
        case Is::Digits4: supply({"VCC", "GND"}), wire({"CLK", "DIO"}, "It needs both: the clock, and the data."); break;
        case Is::Strip: case Is::Ring: case Is::Square: supply({"VCC", "GND"}), input({"DIN"}, "That is where the colours come in. DOUT leads on to the next ones."); break;
        case Is::Keypad: {
            for (int k = 0; k < (p.get("kind") > 0.5 ? 7 : 8); ++k)
                if (m.loose(i, k)) w.add(Finding::Warning, p.id, std::string(p.kind().pins[static_cast<size_t>(k)].name) + " of " + n + " is not connected.", std::string("The keys of this ") + (k < 4 ? "row" : "column") + " are never noticed.");
            break;
        }
        case Is::Encoder:
            wire({"GND"}, "Its contacts close to ground: without it nothing ever changes.");
            if (open("CLK") != open("DT")) wire({"CLK", "DT"}, "Which of the two comes first tells the way: one alone only tells that it turns.");
            break;
        case Is::Joystick: wire({"+5V", "GND"}, "Its potentiometers divide the voltage between the two."); break;
        case Is::Pir: supply({"VCC", "GND"}), wire({"OUT"}, "There it says that somebody moves."); break;
        case Is::Infrared: supply({"VCC", "GND"}), wire({"OUT"}, "There it tells what it hears."); break;
        case Is::GearStepper: wire({"red"}, "The current of all four windings comes in there."), wire({"blue", "pink", "yellow", "orange"}, "Without one of its windings it only trembles."); break;
        case Is::Stepper:
            for (int k = 0; k < 4; k += 2)
                if (m.loose(i, k) != m.loose(i, k + 1)) w.add(Finding::Warning, p.id, std::string(p.kind().pins[static_cast<size_t>(m.loose(i, k) ? k : k + 1)].name) + " of " + n + " is not connected.", "No current can flow through this winding: with the other one alone it only trembles.");
            break;
        case Is::Uln2003:
            supply({"VCC", "GND"});
            for (int k = 0; k < 4; ++k)
                if (m.loose(i, k) && !m.loose(i, 6 + k)) w.add(Finding::Warning, p.id, "The input IN" + std::to_string(k + 1) + " of " + n + " is not connected.", "So OUT" + std::to_string(k + 1) + " never switches anything on.");
            break;
        case Is::A4988: {
            supply({"VMOT", "VDD"}), input({"STEP"}, "Each time it goes high, the motor goes one step on.");
            if (open("GND") && m.loose(i, 15)) supply({"GND"});
            const int reset = p.kind().pin("RESET"), sleep = p.kind().pin("SLEEP");
            if (m.loose(i, reset)) {
                Finding& f = w.add(Finding::Problem, p.id, "RESET of " + n + " hangs in the air.", "Nothing on this board lifts it, and as long as it is low the driver is off. SLEEP right beside it is lifted: joined to it, both are high.");
                f.fix = Finding::Ribbon, f.other = p.id, f.pin = reset, f.pin2 = sleep, f.value = -1.0, f.offer = "Join RESET to SLEEP";
            }
            break;
        }
        case Is::Pendulum: {
            const bool asks = !open("SCK") || !open("MISO") || !open("CS1") || !open("CS2");  // (it may also just swing, or be driven by nobody who looks)
            if (asks) supply({"VCC", "GND"}), input({"SCK", "MOSI", "CS1", "CS2"}, "The computer cannot ask its sensors for the angles."), wire({"MISO"}, "Over it the sensors tell the angles.");
            for (const char* const* q : {kMotor1, kMotor2})
                if (open(q[0]) != open(q[1])) w.add(Finding::Note, p.id, std::string("A motor of ") + n + " is connected at one end only: " + (open(q[0]) ? q[0] : q[1]) + " is free.", "No current can flow through it.");
            break;
        }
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
    // Is there more than cameras and their ribbons?
    const bool   wired = std::any_of(m.at.begin(), m.at.end(), [&](const std::vector<Tap>& q) { return q.size() > 1 && std::none_of(q.begin(), q.end(), [&](const Tap& t) { return m.part(t.part).is == Is::Camera; }); });
    const bool   films = !wired && std::any_of(s.parts.begin(), s.parts.end(), [](const Part& p) { return p.is == Is::Camera; });
    bool         power = false, any = false, seen = films;
    for (size_t k = 0; k < s.parts.size(); ++k) {
        const int   i = static_cast<int>(k);
        const Part& p = m.part(i);
        if (m.l.device(i)) any = true;
        if (isSource(p.is) || (isBoard(p.is) && p.get("usb") > 0.5) || isGate(p.is) || p.is == Is::FlipFlop) power = true;
        if (p.is == Is::Probe || p.is == Is::Voltmeter || p.is == Is::Ammeter || p.trace) seen = true;
        if (p.is == Is::Ground || p.is == Is::Label || p.is == Is::Note || p.is == Is::Probe || p.is == Is::Router) continue;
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
                else if (b.pins[q].foot != Foot::Camera) used = true;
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
        const int coils = p.is == Is::Relay || p.is == Is::Motor ? 1 : p.is == Is::Pendulum ? 2 : p.is == Is::GearStepper ? 4 : 0;
        for (int coil = 0; coil < coils; ++coil) {
            const int  first = p.is == Is::Pendulum ? p.kind().pin("M1+") + 2 * coil : 0;
            const bool gears = p.is == Is::GearStepper;
            const int  ends[2] = {gears ? 4 : first, gears ? coil : first + 1};
            if (m.loose(i, ends[0]) || m.loose(i, ends[1]) || m.net(i, ends[0]) == m.net(i, ends[1])) continue;
            for (int side = 0; side < 2; ++side) {
                int  by   = -1;
                bool low  = true;  // the transistor joins it to ground, not to the supply
                bool path = false;
                for (const Tap& t : m.on(m.net(i, ends[side]))) {
                    const Part& q = m.part(t.part);
                    if ((q.is == Is::Npn || q.is == Is::Nmos || q.is == Is::Pnp || q.is == Is::Pmos) && t.pin == 0) by = t.part, low = q.is == Is::Npn || q.is == Is::Nmos;
                    if ((q.is == Is::Diode || q.is == Is::Zener || q.is == Is::Capacitor) && t.part != i) path = true;
                }
                if (by < 0 || path) continue;
                Finding& f = w.add(Finding::Warning, p.id, m.part(by).name + " switches the coil of " + p.name + " without a diode beside it.",
                                   "When " + m.part(by).name + " opens, the current in the coil goes on and drives the voltage up until something breaks down. A diode lets it run out harmlessly.");
                f.fix = Finding::Beside, f.pin = ends[low ? side : 1 - side], f.pin2 = ends[low ? 1 - side : side], f.offer = "Put a diode beside " + p.name;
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
    if (any && power && !m.n.ground && m.n.zeroPart >= 0 && !films) {
        const Part& p = m.part(m.n.zeroPart);
        Finding&    f = w.add(Finding::Note, p.id, std::string("There is no ground symbol: ") + p.name + "." + p.kind().pins[static_cast<size_t>(m.n.zeroPin)].name + " counts as 0 V.", "All voltages are measured from there.");
        f.fix = Finding::Ground, f.pin = m.n.zeroPin, f.offer = "Put a ground symbol there";
    }
}

// ---- What the running circuit tells --------------------------------------------------------------------------------------
// Remedies for a part that has to bear too much. (pin: where an LED's current goes in, or that of one colour of three; or the light of a display.)
void limitLed(const Map& m, int i, Finding& f, int pin = 0) {
    static const char* const kThree[3] = {"vr", "vg", "vb"};
    const Part&              p         = m.part(i);
    const bool               three     = p.is == Is::Rgb, light = p.is == Is::Lcd16;
    const int                out       = three ? 3 : light ? p.kind().pin("K") : 1;
    const auto               needs     = [&](int k) {
        const double volts = std::max(m.behind(m.net(i, k), i), m.behind(m.net(i, out), i));
        return nextE12(std::max(10.0, (volts - p.get(three ? kThree[k] : "volts")) / ((light ? 0.9 : 0.7) * p.get("amps")) - (light ? p.get("light") : 0.0)));
    };
    std::string each;
    for (int k = 0; three && k < 3; ++k)
        if (!m.loose(i, k) && m.series(i, k) < 0) each += std::string(each.empty() ? "" : " ") + p.kind().pins[static_cast<size_t>(k)].name + "=" + std::to_string(std::lround(needs(k)));
    if (each.find(' ') != std::string::npos) {  // several colours have none
        f.fix = Finding::Each, f.key = each, f.offer = "Give each colour its resistor";
        return;
    }
    const double want = needs(pin);
    const int    r    = light ? std::max(m.series(i, pin), m.series(i, out)) : m.series(i, three ? pin : -1);
    if (r >= 0 && m.part(r).get("ohms") >= want) return;  // (it cannot have been that)
    if (r >= 0) f.fix = Finding::Set, f.other = m.part(r).id, f.key = "ohms", f.value = want, f.offer = "Make " + m.part(r).name + " " + ohms(want);
    else f.fix = Finding::Series, f.pin = pin, f.value = want, f.offer = "Put " + ohms(want) + (three || light ? " before its " + std::string(p.kind().pins[static_cast<size_t>(pin)].name) : " in series");
}
void largerResistor(double watts, Finding& f) {
    const double size = nextOf({0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 25.0, 50.0, 100.0}, 1.5 * watts);
    if (size > 0.0) f.fix = Finding::Set, f.key = "watts", f.value = size, f.offer = "Take one for " + showValue(size, "W", 3, true);
}
void strongerCapacitor(double volts, Finding& f) {
    const double size = nextOf({6.3, 10.0, 16.0, 25.0, 35.0, 50.0, 63.0, 100.0, 200.0, 400.0, 630.0, 1000.0, 2000.0}, 1.3 * volts);
    if (size > 0.0) f.fix = Finding::Set, f.key = "volts", f.value = size, f.offer = "Take one for " + showValue(size, "V", 3, true);
}

// An RGB LED that cannot do what it is for: one resistor serves all its colours, or its common leg is at the wrong end.
void threeColours(const Map& m, int i, Writer& w) {
    const Part& p     = m.part(i);
    const bool  anode = p.get("common") > 0.5;
    const int   r     = m.series(i, 3);
    int         bare  = 0;
    for (int k = 0; k < 3; ++k) bare += !m.loose(i, k) && m.series(i, k) < 0;
    if (r >= 0 && bare > 1 && p.get("board") <= 0.0)
        w.add(Finding::Warning, p.id, "One resistor, " + m.part(r).name + ", serves all three colours of " + p.name + ".",
              "Red takes about 2 V, green and blue more than 3 V. As soon as they are on together, red takes nearly all of the current and the others stay dark. Give each colour a resistor of its own.");
    // Where its common leg ends up, perhaps behind that resistor.
    const int end = r < 0 ? m.net(i, 3) : m.net(r, m.net(r, 0) == m.net(i, 3) ? 1 : 0);
    if (m.loose(i, 3) || !m.feeds(end) || m.l.time() <= 0.0 || (anode ? m.l.net(end) > 0.5 : m.l.net(end) < 1.5)) return;
    for (const Limit& q : m.l.limits(i))
        if (q.most > 0.01 * q.allowed) return;  // (it does shine)
    Finding& f = w.add(Finding::Problem, p.id, std::string("The common leg of ") + p.name + (anode ? " is the anode (+), and it is at ground" : " is the cathode (\xE2\x88\x92), and it is at +" + showValue(m.l.net(end), "V", 3, true)) + ": no colour can shine.",
                       anode ? "Current only flows from the common leg to the colours. Join it to the supply, or take the other sort." : "Current only flows from the colours to the common leg. Join it to ground, or take the other sort.");
    f.fix = Finding::Set, f.other = p.id, f.key = "common", f.value = anode ? 0.0 : 1.0, f.offer = std::string("Take one with a common ") + (anode ? "cathode" : "anode");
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
            const int  lost = p.is == Is::Rgb ? static_cast<int>(d->seen(kLost)) : 7;  // (of the three crystals of an RGB LED)
            Finding&   f = w.add(Finding::Problem, p.id, p.name + (lost == 7 ? " has burnt out. " : " is damaged. ") + d->fault, p.is == Is::Led || p.is == Is::Rgb ? "An LED does not limit its own current: a resistor in series does." : p.is == Is::Fuse ? "It did what it is for. Find what drew so much." : "Find the reason before you put in a new one.");
            f.fix = Finding::Replace, f.offer = "Put in a new one", f.renew = true;
            if (p.is == Is::Led) limitLed(m, i, f);
            else if (p.is == Is::Rgb) limitLed(m, i, f, lost & 1 ? 0 : lost & 2 ? 1 : 2);
            else if (turned) f.fix = Finding::Turn, f.offer = "Put in a new one, turned round";
            else if (p.is == Is::SdCard && p.get("board") > 1.5) f.fix = Finding::Set, f.key = "board", f.value = 1.0, f.offer = "A new one, on a board that takes 5 V";
            for (const Limit& q : l.limits(i)) {
                if (p.is == Is::Resistor && q.most > q.allowed) largerResistor(q.most, f);
                if ((p.is == Is::Capacitor || p.is == Is::Electrolytic) && !turned && q.most > q.allowed) strongerCapacitor(q.most, f);
            }
            continue;
        }
        if (!m.wired(i) && !isBoard(p.is)) continue;
        if (p.is == Is::Lcd16 && !d->fault.empty()) {  // only its light
            Finding& f = w.add(Finding::Problem, p.id, p.name + ": " + d->fault, "It is an LED and does not limit its own current: a resistor in series does. Some displays have one on their back, others do not.");
            f.fix = Finding::Replace, f.offer = "Put in a new one", f.renew = true;
            limitLed(m, i, f, p.kind().pin("A"));
        }
        if (p.is == Is::Rgb) threeColours(m, i, w);
        if (p.is == Is::Pendulum && d->celsius() > 0.7 * kMotorEnd)
            w.add(Finding::Warning, p.id, "A motor of " + p.name + " is at " + showValue(d->celsius(), kCelsius, 3) + ". At " + showValue(kMotorEnd, kCelsius, 3) + " it burns out.",
                  "Holding an arm that is not upright takes a current all the time, and all of it becomes heat in the winding.");
        for (const Limit& q : l.limits(i)) {
            const std::string what = q.what, now = showValue(what == "Voltage" ? q.most : q.mean, q.unit, 3), allowed = showValue(q.allowed, q.unit, 3, true);
            if (p.is == Is::Lcd16) {
                if (q.lasting > 1.3 * q.allowed && d->fault.empty())
                    limitLed(m, i, w.add(Finding::Problem, p.id, "The light of " + p.name + " carries " + now + ". It is made for " + allowed + ".", "It is an LED and does not limit its own current: a resistor in series does. Some displays have one on their back, others do not."), p.kind().pin("A"));
            } else if (p.is == Is::Led && q.lasting > 1.05 * q.allowed) {
                limitLed(m, i, w.add(Finding::Problem, p.id, p.name + " carries " + now + ". It is made for " + allowed + ".", "An LED does not limit its own current: a resistor in series does."));
            } else if (p.is == Is::Rgb && q.lasting > 1.05 * q.allowed) {
                limitLed(m, i, w.add(Finding::Problem, p.id, what + " of " + p.name + " carries " + now + ". It is made for " + allowed + ".", "An LED does not limit its own current: each colour needs a resistor."), what == "Red" ? 0 : what == "Green" ? 1 : 2);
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
        if (!isBoard(p.is) || (l.engine() && l.engine()->tooLarge())) continue;
        // ---- A computer
        const Board&    b = boardOf(p.is);
        const Computer& c = *l.computer(i);
        if (c.asks()) {
            w.add(Finding::Warning, p.id, p.name + " waits for you: its program is to run in your computer\xE2\x80\x99s own Python.", "It would have your rights there, so it does not start by itself. Look at the program, then press Run it.");
        } else if (!c.translated() || !c.mistake().text.empty()) {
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
        } else if (b.language == Language::Python && !isPico(b.is) && c.lowest() < 4.63) {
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
            } else if (l.pinLoad(i, pin) > 1.05 * b.pinAmps) {
                const int load = m.heavy(m.net(i, pin));
                Finding&  f    = w.add(Finding::Problem, p.id, name + " carries " + showValue(l.pinLoad(i, pin), "A", 3) + ". " + showValue(b.pinAmps, "A", 2) + " is what it may.",
                                       load >= 0 ? "A pin gives a signal, not power: let it switch a transistor, and that " + m.part(load).name + "." : "A resistor in series makes the current smaller.");
                f.pin = pin;
                const double want = nextE12(b.logic / (0.5 * b.pinAmps));
                if (load < 0) f.fix = Finding::Series, f.value = want, f.offer = "Put " + ohms(want) + " in series";
            }
        }
    }
}

// ---- What goes wrong on a bus ----------------------------------------------------------------------------------------------------
// An address that a computer calls in vain; not when it only looks who is there, one address after the other. -1: none.
int calledInVain(const Computer& c) {
    const std::deque<Spoken>& all = c.spoken();
    std::set<int>             known;
    for (const Spoken& s : all)
        if (s.bus == 'I' && s.end != 1) known.insert(s.address);
    for (size_t k = all.size(); k-- > 0;) {
        const Spoken& s = all[k];
        if (s.bus != 'I' || s.end != 1 || known.count(s.address)) continue;
        if (k + 1 < all.size() && all[k + 1].address == s.address + 1) continue;
        if (k > 0 && all[k - 1].address == s.address - 1) continue;
        return s.address;
    }
    return -1;
}

// The two pins of a module's supply.
struct Rails {
    int plus, minus;
    explicit Rails(const Part& p) : plus(p.kind().pin("VCC")), minus(p.kind().pin("GND")) {
        if (plus < 0) plus = p.kind().pin("VDD");
        if (minus < 0) minus = p.kind().pin("VSS");
    }
};
// A module that has a supply, and does not run all the same.
void asleep(const Map& m, int i, Writer& w) {
    const Part&       p = m.part(i);
    const Rails       r(p);
    const std::string plus = p.kind().pins[static_cast<size_t>(r.plus)].name, minus = p.kind().pins[static_cast<size_t>(r.minus)].name;
    const double      volts = m.l.volts(i, r.plus) - m.l.volts(i, r.minus);
    if (m.l.time() > 1e-3 && !m.loose(i, r.plus) && !m.loose(i, r.minus))
        w.add(Finding::Problem, p.id, p.name + " does not run: it has " + showValue(volts, "V", 3) + " between " + plus + " and " + minus + ".",
              volts < -0.5 ? "Its supply is the wrong way round. That destroys it in a moment." : "It needs " + showValue(leastVolts(m.l.device(i)), "V", 2) + " at least. Does " + plus + " lead to the supply, and " + minus + " to ground?");
}

void buses(const Map& m, Writer& w) {
    const Live& l = m.l;
    if (!l.error().empty() && l.time() <= 0.0) return;
    struct Member {
        int part, data, clock, address;  // SDA's net and SCL's; -1: it is not awake
    };
    std::vector<Member> all;
    std::set<int>       joined;
    auto boardAt = [&](const Tap& t) { return isBoard(m.part(t.part).is) && boardOf(m.part(t.part).is).pins[static_cast<size_t>(t.pin)].foot == Foot::Gpio; };
    auto pinOf   = [&](const Tap& t) -> const HeaderPin& { return boardOf(m.part(t.part).is).pins[static_cast<size_t>(t.pin)]; };
    for (size_t k = 0; k < m.s.parts.size(); ++k) {
        const int     i = static_cast<int>(k);
        const Part&   p = m.part(i);
        const Device* d = l.device(i);
        if (!onTwoWires(p.is) || !d || d->burnt) continue;
        const int data = p.kind().pin("SDA"), clock = p.kind().pin("SCL");
        if (m.loose(i, data) || m.loose(i, clock)) continue;
        const int sda = m.net(i, data), scl = m.net(i, clock);
        if (sda == scl) {
            if (joined.insert(sda).second) w.add(Finding::Problem, p.id, "SDA and SCL of " + p.name + " are joined.", "The bus is two wires: the clock on one, the data on the other. Look for a place where they touch.");
            continue;
        }
        const Listener* chip  = dynamic_cast<const Listener*>(d);
        const bool      awake = chip && chip->ready();
        all.push_back({i, sda, scl, awake ? addressOf(d) : -1});
        // Its supply, unless the computer has none either.
        bool dark = false;
        for (const Tap& t : m.on(sda))
            if (boardAt(t)) dark = dark || !l.computer(t.part)->on();
        if (!awake && !dark) asleep(m, i, w);
        // Is it at the pins where the computer has its bus?
        for (const Tap& t : m.on(sda)) {
            if (!boardAt(t)) continue;
            const Part&  c = m.part(t.part);
            const Board& b = boardOf(c.is);
            int          other = -1;  // the GPIO at the clock's wire
            for (const Tap& q : m.on(scl))
                if (q.part == t.part && boardAt(q)) other = pinOf(q).gpio;
            if (b.both) {
                // (An ESP32 can have its bus at any two pins; a Pico has SDA at even numbers and SCL at odd ones, but for buses made by a program.)
                if (isPico(b.is) && pinOf(t).gpio % 2 == 1 && other >= 0 && other % 2 == 0 && c.text.find("SoftI2C") == std::string::npos)
                    w.add(Finding::Problem, p.id, "SDA and SCL of " + p.name + " are swapped.", "On a Pico only an even GP can be SDA, and only an odd one SCL.");
                continue;
            }
            std::string right[2];
            for (const HeaderPin& h : b.pins)
                for (int side = 0; side < 2; ++side)
                    if (h.also == (side ? "SCL" : "SDA")) right[side] = h.name;
            const std::string where = c.name + " has its bus at " + right[0] + " (SDA) and " + right[1] + " (SCL).";
            if (pinOf(t).also == "SCL") w.add(Finding::Problem, p.id, "SDA and SCL of " + p.name + " are swapped.", where);
            else if (pinOf(t).also != "SDA") w.add(Finding::Problem, p.id, p.name + "." "SDA is at " + c.name + "." + pinOf(t).name + ", where no bus is.", where);
        }
    }
    // Computers that answer to an address themselves. (From 0x78 on nobody is called: there the chip of an Uno answers as long as its
    // program has not given it an address.)
    struct Answering {
        int                 part, data, clock, address;  // (the nets)
        Computer::Attending as;
    };
    std::vector<Answering> answering;
    for (size_t k = 0; k < m.s.parts.size(); ++k) {
        const int       i = static_cast<int>(k);
        const Computer* c = l.computer(i);
        for (int port = 0; c && c->on() && port < 2; ++port) {
            const Computer::Attending as = c->attending(port);
            if (as.address < 0 || as.address >= 0x78 || as.sda < 0 || as.scl < 0 || m.loose(i, as.sda) || m.loose(i, as.scl)) continue;
            answering.push_back({i, m.net(i, as.sda), m.net(i, as.scl), as.address, as});
        }
    }
    const auto freeFor = [&](const Part& one, const std::set<int>& taken, Finding& f) {  // another address that a module can be set to
        for (int address = 3; address < 0x78 && f.offer.empty(); ++address)
            if (const int k = taken.count(address) ? -1 : settingFor(one, address); k >= 0)
                f.fix = Finding::Set, f.other = one.id, f.key = "address", f.value = k, f.offer = "Let " + one.name + " answer at " + addressText(address);
    };
    for (const Answering& a : answering) {
        const Part&   p     = m.part(a.part);
        const Board&  b     = boardOf(p.is);
        const bool    sketch = languageOf(p) == Language::Arduino;
        std::set<int> taken;
        for (const Member& x : all)
            if (x.data == a.data && x.clock == a.clock) taken.insert(x.address);
        for (const Answering& x : answering)
            if (x.data == a.data && x.clock == a.clock) taken.insert(x.address);
        // ---- One address twice
        for (const Member& x : all) {
            if (x.address != a.address || x.data != a.data || x.clock != a.clock) continue;
            const Part& q = m.part(x.part);
            Finding&    f = w.add(Finding::Problem, p.id, p.name + " and " + q.name + " both answer at " + addressText(a.address) + ".",
                                  "When somebody calls, both talk at once, and what arrives is neither. The address of " + p.name + " stands in its program.");
            freeFor(q, taken, f);
            break;
        }
        for (const Answering& x : answering) {
            if (&x == &a) break;
            if (x.address != a.address || x.data != a.data || x.clock != a.clock || x.part == a.part) continue;
            w.add(Finding::Problem, p.id, m.part(x.part).name + " and " + p.name + " both answer at " + addressText(a.address) + ".",
                  "When somebody calls, both talk at once, and what arrives is neither. Their addresses stand in their programs: give one of them another.");
            break;
        }
        // ---- How it answers
        const bool stuck = a.as.holds >= 0.0 && l.time() - a.as.holds > 0.01;
        if (stuck) {
            w.add(Finding::Problem, p.id, p.name + " holds SCL down, and does not answer.",
                  !sketch ? "It has been called. Until its program fetches what has come, with readinto(), or hands its answer over, with write(), its hardware holds the clock, and nobody else can talk."
                  : (a.as.notes & PinHost::Unasked) ? "Somebody reads from it, and its program names no function for that with Wire.onRequest(). A Pico waits for the answer with the clock held down, and nobody else can talk meanwhile."
                  : "It has been called, and the function that Wire.onReceive() or Wire.onRequest() names has not come back. Nobody else can talk meanwhile. Does it wait for something?");
        } else if (!a.as.listens && l.time() - a.as.since > 0.02) {
            w.add(Finding::Problem, p.id, p.name + " no longer answers at " + addressText(a.address) + ".",
                  b.is == Is::Uno || b.is == Is::Nano ? "A message was longer than the 32 bytes that its Wire library keeps. After the 34th byte it stops listening, until its program calls Wire.begin() with its address again. Send long messages in pieces."
                                                      : "Its program has told its hardware not to acknowledge.");
        } else if (a.as.held > 1e-3) {
            w.add(Finding::Warning, p.id, p.name + " has held SCL down for " + showValue(a.as.held, "s", 2) + " before it answered.",
                  std::string("Whoever calls has to wait so long, and many give up: an ESP32 and a Pico after 50 ms. ") +
                      (sketch ? "Keep the functions that Wire.onReceive() and Wire.onRequest() name short: let loop() work the answer out, and only hand it over there. Serial.print() and delay() do not belong in them."
                              : "Let the program fetch what has come, and lay its answer ready, more often."));
        }
        if (a.as.notes & PinHost::Unread)
            w.add(Finding::Warning, p.id, p.name + " has thrown a message away: the one before it had not been read to its end.",
                  "Its Wire library keeps one message. The function that Wire.onReceive() names has to take every byte of it: while (Wire.available()) Wire.read();");
        if (a.as.notes & PinHost::Unheard)
            w.add(Finding::Warning, p.id, "A message came for " + p.name + ", and its program has no function for that.",
                  "Wire.onReceive(function) names one. It is given the number of bytes, and fetches them with Wire.read().");
        if ((a.as.notes & PinHost::Unasked) && !stuck)
            w.add(Finding::Warning, p.id, "Somebody reads from " + p.name + ", and its program has no function for that.",
                  std::string("Wire.onRequest(function) names one, and Wire.write() in it hands the answer over. Without it ") +
                      (isPico(b.is) ? "a Pico holds SCL down and waits: the bus is stuck." : "the answer is a single 0."));
        else if (a.as.notes & PinHost::Untimely)
            w.add(Finding::Warning, p.id, p.name + " wrote an answer when nobody had asked for one: it went nowhere.",
                  "On an Uno Wire.write() counts only in the function that Wire.onRequest() names, while somebody reads. Keep the value in a variable, and write it there.");
        if (a.as.notes & PinHost::Unready)
            w.add(Finding::Warning, p.id, "Somebody read from " + p.name + " before anything lay ready: every byte was 0xFF.",
                  "An ESP32 cannot hold the clock down to think. The function that Wire.onRequest() names runs after somebody has read, and what it writes is the answer of the next time. Wire.slaveWrite() in setup() lays the first one ready.");
        // ---- Two computers that stand different voltages
        for (int net : {a.data, a.clock}) {
            bool told = false;
            for (const Tap& t : m.on(net)) {
                if (told || t.part == a.part || !boardAt(t)) continue;
                const Part&  q = m.part(t.part);
                const Board& o = boardOf(q.is);
                double       clamp = 0.0;
                const bool   lower = o.logic < b.logic - 0.5;
                const double peak  = lower ? l.pinPeak(t.part, t.pin, clamp) : l.pinPeak(a.part, net == a.data ? a.as.sda : a.as.scl, clamp);
                if (std::fabs(o.logic - b.logic) < 0.5 || peak < std::min(o.logic, b.logic) + 0.3) continue;
                const Part &low = lower ? q : p, &high = lower ? p : q;
                w.add(Finding::Warning, low.id, "SDA and SCL rise to " + showValue(peak, "V", 2) + " at " + low.name + ", which is made for " + showValue(std::min(o.logic, b.logic), "V", 2) + ".",
                      "What lifts them leads to " + showValue(std::max(o.logic, b.logic), "V", 2) + ": the pull-ups inside " + high.name + ", which its program switches on when it begins the bus, and any resistors to its supply. "
                          "Resistors of 4.7 k" + kOhmSign + " from the lines to " + showValue(std::min(o.logic, b.logic), "V", 2) + " hold them there instead, and that still counts as high for " + high.name +
                          ". A level shifter between the two is the clean way.");
                told = true;
            }
            if (told) break;
        }
    }
    std::set<std::pair<int, int>> seen;
    for (const Member& a : all) {
        const Part& p = m.part(a.part);
        // ---- One address twice
        std::set<int> taken;
        for (const Member& b : all)
            if (b.data == a.data && b.clock == a.clock) taken.insert(b.address);
        for (const Answering& b : answering)
            if (b.data == a.data && b.clock == a.clock) taken.insert(b.address);
        for (const Member& b : all) {
            if (&b == &a) break;
            if (a.address < 0 || b.address != a.address || b.data != a.data || b.clock != a.clock) continue;
            const Part& q = m.part(b.part);
            Finding&    f = w.add(Finding::Problem, p.id, q.name + " and " + p.name + " both answer at " + addressText(a.address) + ".", "When the computer calls, both talk at once, and what arrives is neither.");
            for (const Part* one : {&p, &q}) {
                if (!f.offer.empty()) break;
                for (int address = 3; address < 0x78; ++address) {
                    const int k = taken.count(address) ? -1 : settingFor(*one, address);
                    if (k < 0) continue;
                    f.fix = Finding::Set, f.other = one->id, f.key = "address", f.value = k, f.offer = "Let " + one->name + " answer at " + addressText(address);
                    break;
                }
            }
            if (!f.offer.empty()) break;
            for (const Part* one : {&p, &q}) {
                if (one->is == Is::Motion && !taken.count(0x69)) f.why += " Join AD0 of " + one->name + " to its supply: it then answers at 0x69.";
                else if (one->is == Is::Lux && !taken.count(0x5c)) f.why += " Join ADDR of " + one->name + " to its supply: it then answers at 0x5C.";
                else if (one->is == Is::Volts16 && !taken.count(0x49)) f.why += " Join ADDR of " + one->name + " to its supply: it then answers at 0x49.";
                else continue;
                break;
            }
            break;
        }
        // ---- What lifts the lines
        if (!seen.insert({a.data, a.clock}).second) continue;
        int          computer = -1;
        const double none     = -1.0;
        double       logic    = none;
        for (const Tap& t : m.on(a.data))
            if (boardAt(t)) computer = t.part, logic = boardOf(m.part(t.part).is).logic;
        if (computer < 0) continue;
        auto lifted = [&](int net, int without) {
            for (const Tap& t : m.on(net)) {
                const Part& q = m.part(t.part);
                if (t.part == without) continue;
                if (isModule(q.is) ? onTwoWires(q.is) && q.get("pull") > 0.0 && !m.loose(t.part, q.kind().pin("VCC")) : isBoard(q.is) ? boardOf(q.is).fixed > 0.0 && (pinOf(t).gpio == 2 || pinOf(t).gpio == 3) : true) return true;
            }
            return false;
        };
        if (!lifted(a.data, -1) || !lifted(a.clock, -1)) {
            Finding&     f = w.add(Finding::Warning, p.id, "Only the weak pull-ups inside " + m.part(computer).name + " lift SDA and SCL.", "The chips can only pull the two lines down. What lifts them again are resistors to the supply, usually 4.7 k" + std::string(kOhmSign) + ". Weak ones are slow: a quick bus then makes mistakes.");
            const double usual = p.kind().fields[static_cast<size_t>(p.kind().field("pull"))].start;
            f.fix = Finding::Set, f.key = "pull", f.value = usual > 0.0 ? usual : 4700.0, f.offer = "Switch on the pull-ups of " + p.name;
        }
        for (const Member& b : all) {
            const Part& q = m.part(b.part);
            if (b.data != a.data || b.address < 0 || q.get("pull") <= 0.0) continue;
            const double volts = l.volts(b.part, q.kind().pin("VCC"));
            if (volts < logic + 0.5) continue;
            Finding& f = w.add(Finding::Warning, q.id, q.name + " lifts the bus towards " + showValue(volts, "V", 2) + ". " + m.part(computer).name + " is made for " + showValue(logic, "V", 2) + ".",
                               "So little current comes through its pull-ups that it often goes well, but the maker of the computer does not allow it.");
            if (lifted(b.data, b.part) && lifted(b.clock, b.part)) f.fix = Finding::Set, f.key = "pull", f.value = 0.0, f.offer = "Switch off the pull-ups of " + q.name;
            else f.why += " Pull-ups to " + showValue(logic, "V", 2) + " instead of these would do.";
        }
    }
    // ---- What the computers hear
    for (size_t k = 0; k < m.s.parts.size(); ++k) {
        const Computer* c = l.computer(static_cast<int>(k));
        if (!c || !c->on() || c->spoken().empty()) continue;
        const Part& p = m.part(static_cast<int>(k));
        const Spoken& last = c->spoken().back();
        if (last.bus == 'I' && last.end == 3) {
            std::string holder;  // another computer that was called, and keeps the clock down
            for (const Answering& a : answering)
                for (const Tap& t : m.on(a.clock))
                    if (t.part == static_cast<int>(k) && boardAt(t) && a.part != t.part && a.as.holds >= 0.0 && holder.empty()) holder = m.part(a.part).name;
            w.add(Finding::Problem, p.id, "The bus of " + p.name + " is stuck: a line stays low.",
                  holder.empty() ? "Something holds it down, or nothing lifts it: look for a short circuit, a module without a supply, and pull-ups." : holder + " holds SCL down: it has been called, and its program does not answer.");
            continue;
        }
        const int called = calledInVain(*c);
        if (called < 0) continue;
        const Part* could = nullptr;
        std::string there, silent, dozing;
        for (const Member& a : all) {
            bool here = false;
            for (const Tap& t : m.on(a.data)) here = here || (t.part == static_cast<int>(k) && boardAt(t));
            if (!here || a.address < 0) continue;
            const Part& q = m.part(a.part);
            there += (there.empty() ? "" : ", ") + q.name + " at " + addressText(a.address);
            if (settingFor(q, called) >= 0) could = &q;
        }
        for (const Answering& a : answering) {
            bool here = false;
            for (const Tap& t : m.on(a.data)) here = here || (t.part == static_cast<int>(k) && boardAt(t));
            if (!here || a.part == static_cast<int>(k)) continue;
            there += (there.empty() ? "" : ", ") + m.part(a.part).name + " at " + addressText(a.address);
            // The address is right, and it does not answer all the same.
            if (a.address == called && a.as.rests) dozing = m.part(a.part).name + " has this address, but it sleeps lightly at the moment: the clocks of its chip stand still, and it does not hear that it is called.";
        }
        // Another computer on the wire that answers to no address at all.
        int wire = -1;
        for (const Spoken& s : c->spoken())
            if (s.bus == 'I' && s.address == called && !s.called)
                for (size_t q = 0; q < boardOf(p.is).pins.size(); ++q)
                    if (boardOf(p.is).pins[q].gpio == s.pin && !m.loose(static_cast<int>(k), static_cast<int>(q))) wire = m.net(static_cast<int>(k), static_cast<int>(q));
        if (wire >= 0)
            for (const Tap& t : m.on(wire)) {
                const Computer* o = t.part != static_cast<int>(k) && boardAt(t) ? l.computer(t.part) : nullptr;
                if (o && o->on() && o->asleep() >= 0.0 && dozing.empty()) dozing = m.part(t.part).name + " is on the wire, but it is in a deep sleep: it hears nothing until it wakes, and begins its program anew then.";
                if (!o || !o->on() || o->asleep() >= 0.0 || !silent.empty()) continue;
                bool any = false;
                for (int port = 0; port < 2; ++port) any = any || o->attending(port).address >= 0;
                if (any && o->attending(0).address < 0x78) continue;
                const Part&       q     = m.part(t.part);
                const Language    tongue = languageOf(q);
                const std::string which = isPico(q.is) && pinOf(t).gpio / 2 % 2 == 1 ? "1" : "";  // (a Pico's second bus has pins of its own)
                silent = " " + q.name + " is on the wire, but its program answers to no address: " +
                         (tongue == Language::Arduino ? "Wire" + which + ".begin(" + addressText(called) + ") gives it one."
                          : tongue != Language::MicroPython ? "a Raspberry Pi only calls others."
                          : isPico(q.is) ? "machine.I2CTarget(" + (which.empty() ? "0" : which) + ", " + addressText(called) + ") gives it one."
                                         : "in the lab an ESP32 answers only as a sketch, with Wire.begin(" + addressText(called) + "). machine.I2CTarget is simulated on a Pico.");
            }
        Finding& f = w.add(Finding::Problem, p.id, p.name + " calls " + addressText(called) + ", and nobody answers.",
                           !dozing.empty() ? dozing
                           : there.empty() ? (silent.empty() ? "No module that runs is on its bus. Does SDA lead to SDA, SCL to SCL, and has the module its supply?" : silent.substr(1))
                                           : "On its bus there " + std::string(there.find(',') == std::string::npos ? "is " : "are ") + there + ". Has the program the right address?");
        if (could) f.fix = Finding::Set, f.other = could->id, f.key = "address", f.value = settingFor(*could, called), f.offer = "Let " + could->name + " answer at " + addressText(called);
    }
}

// ---- Cameras ------------------------------------------------------------------------------------------------------------------------
void cameras(const Map& m, Writer& w) {
    const auto plug = [&](int board) {  // the first of its connectors that is free; -1: none
        const std::vector<HeaderPin>& pins = boardOf(m.part(board).is).pins;
        for (size_t k = 0; k < pins.size(); ++k)
            if (pins[k].foot == Foot::Camera && m.loose(board, static_cast<int>(k))) return static_cast<int>(k);
        return -1;
    };
    const auto takes = [&](int part) {  // a computer that a camera can be connected to
        const Part& p = m.part(part);
        return isBoard(p.is) && std::any_of(boardOf(p.is).pins.begin(), boardOf(p.is).pins.end(), [](const HeaderPin& h) { return h.foot == Foot::Camera; });
    };
    const auto ofPi = [&](int board) { return boardOf(m.part(board).is).fixed > 0.0; };
    for (size_t k = 0; k < m.s.parts.size(); ++k) {
        const int   i = static_cast<int>(k);
        const Part& p = m.part(i);
        if (p.is != Is::Camera) {
            // A program that wants one.
            if (!takes(i) || (p.text.find("picamera2") == std::string::npos && p.text.find("esp_camera.h") == std::string::npos && p.text.find("import camera") == std::string::npos)) continue;
            const std::vector<HeaderPin>& pins = boardOf(p.is).pins;
            bool                          has  = false;
            for (size_t q = 0; q < pins.size(); ++q) has = has || (pins[q].foot == Foot::Camera && !m.loose(i, static_cast<int>(q)));
            if (has || plug(i) < 0) continue;
            Finding& f = w.add(Finding::Problem, p.id, "The program of " + p.name + " takes pictures, and no camera is connected.", ofPi(i) ? "Its ribbon belongs to the connector at the lower edge." : "It belongs to the connector at the edge.");
            int      free = -1;
            for (size_t q = 0; q < m.s.parts.size() && free < 0; ++q)
                if (m.part(static_cast<int>(q)).is == Is::Camera && m.loose(static_cast<int>(q), 0)) free = static_cast<int>(q);
            if (free >= 0) continue;  // (that one says where it belongs)
            f.fix = Finding::Camera, f.pin = plug(i), f.value = ofPi(i) ? 0.0 : 3.0, f.offer = "Connect one";
            continue;
        }
        const Retina& s = sensors()[static_cast<size_t>(std::clamp(static_cast<int>(p.get("camera")), 0, static_cast<int>(sensors().size()) - 1))];
        int           board = -1, twin = -1;
        bool          other = false;
        for (const Tap& t : m.on(m.net(i, 0))) {
            if (t.part == i) continue;
            const Part& q = m.part(t.part);
            if (isBoard(q.is) && boardOf(q.is).pins[static_cast<size_t>(t.pin)].foot == Foot::Camera) board = t.part;
            else if (q.is == Is::Camera) twin = t.part;
            else other = true;
        }
        if (m.loose(i, 0)) {
            int to = -1;  // where it could be
            for (size_t q = 0; q < m.s.parts.size() && to < 0; ++q)
                if (takes(static_cast<int>(q)) && plug(static_cast<int>(q)) >= 0) to = static_cast<int>(q);
            Finding& f = w.add(to < 0 ? Finding::Note : Finding::Warning, p.id, "The ribbon of " + p.name + " leads nowhere.",
                               to < 0 ? "It belongs to a computer with a connector for a camera: a Raspberry Pi 4 or 5, a Zero 2 W, or an ESP32-CAM." : "Drag a wire from CSI to " + m.part(to).name + "." + boardOf(m.part(to).is).pins[static_cast<size_t>(plug(to))].name + ".");
            if (to >= 0) f.fix = Finding::Ribbon, f.pin = 0, f.other = m.part(to).id, f.pin2 = plug(to), f.value = s.ribbon == ofPi(to) ? -1.0 : s.ribbon ? 3.0 : 0.0, f.offer = "Connect it to " + m.part(to).name;
        } else if (other) {
            w.add(Finding::Problem, p.id, "CSI of " + p.name + " is no pin like the others.", "It stands for a ribbon with many wires, and belongs to the connector CAM of a computer. A camera is supplied over it, too.");
        } else if (twin >= 0 && twin > i) {
            w.add(Finding::Problem, p.id, p.name + " and " + m.part(twin).name + " are at the same connector.", "Only one ribbon fits into it. A Raspberry Pi 5 has two.");
        }
        if (board >= 0 && s.ribbon != ofPi(board)) {
            Finding& f = w.add(Finding::Problem, p.id, std::string("The ") + s.name + " does not fit " + m.part(board).name + ".", s.ribbon ? "An ESP32-CAM has a camera of its own kind, the OV2640." : "The OV2640 belongs to an ESP32-CAM. For a Raspberry Pi there are the Camera Modules.");
            f.fix = Finding::Set, f.key = "camera", f.value = s.ribbon ? 3.0 : 0.0, f.offer = s.ribbon ? "Take an OV2640" : "Take a Camera Module 1";
        }
        const auto scene = std::lround(p.get("scene"));
        if (scene == 2 && std::none_of(m.s.parts.begin(), m.s.parts.end(), [](const Part& q) { return q.is == Is::Pendulum; }))
            w.add(Finding::Warning, p.id, p.name + " looks for a double pendulum, and there is none.", "Put one on the sheet, or something else before the camera.");
        if (scene == 1 && !p.files.find(kPictureFile)) w.add(Finding::Note, p.id, "There is no picture before " + p.name + " yet.", "Load one, or drop it on the camera.");
    }
}

// ---- Wi-Fi ------------------------------------------------------------------------------------------------------------------------------
std::string within(const std::string& s) { return "\xE2\x80\x9C" + s + "\xE2\x80\x9D"; }
// Writes something else between quotation marks into a program, wherever it stands there. False: it does not.
bool reword(std::string& text, const std::string& was, const std::string& now) {
    bool any = false;
    for (const char mark : {'"', '\''})
        for (size_t at = text.find(mark + was + mark); at != std::string::npos && !was.empty(); at = text.find(mark + was + mark, at + now.size() + 2)) text.replace(at + 1, was.size(), now), any = true;
    return any;
}
void radios(const Map& m, Writer& w) {
    const Live& l   = m.l;
    const Air&  air = l.air();
    const Part* router = nullptr;
    std::map<std::string, const Part*> names;
    for (const Part& p : m.s.parts) {
        if (p.is != Is::Router) continue;
        if (!router) router = &p;
        if (p.get("on") < 0.5) continue;
        const std::string name  = p.text.substr(0, p.text.find('\n'));
        const auto        first = names.insert({name, &p});
        if (first.second) continue;
        Finding& f = w.add(Finding::Warning, p.id, first.first->second->name + " and " + p.name + " both call their network " + within(name) + ".",
                           "A board joins the one it hears better, and does not reach the boards that are in the other.");
        Part     q = p;
        m.s.ownNetwork(q);
        f.fix = Finding::Text, f.key = q.text, f.offer = "Call the second one " + within(q.text.substr(0, q.text.find('\n')));
    }
    for (const Part& p : m.s.parts) {
        const Air::Station* const s = hasRadio(p.is) ? air.find(p.id) : nullptr;
        if (!s || !s->on) continue;
        const bool in = s->is.link == Air::Link::On;
        if (s->homely) {  // it joins any router by itself
            if (in || !s->talks) continue;
            Finding* f = nullptr;
            if (!router) {
                f = &w.add(Finding::Warning, p.id, "The program of " + p.name + " uses the network, and there is none.", "So it can only talk with itself. A Wi-Fi router connects it with the other boards; " + p.name + " joins it by itself.");
                f->fix = Finding::Router, f->offer = "Put a router there";
            } else if (router->get("on") > 0.5 && p.get("metres") > 1.0 && air.dbm(p.id, router->id) < kHearing) {
                f = &w.add(Finding::Problem, p.id, p.name + " is too far from " + router->name + ".", "It does not hear it any more.");
                f->fix = Finding::Set, f->key = "metres", f->value = 5.0, f->offer = "Bring it nearer";
            }
            continue;
        }
        if (!in && s->wish.on && s->vain != Air::Link::Off) {
            const std::string &name = s->wish.name, &word = s->wish.word;
            const Air::Station* far_ = nullptr;  // one that has such a network, but cannot be heard
            for (const auto& [id, q] : air.stations())
                if (id != p.id && q->on && q->cell == name && air.dbm(p.id, id) < kHearing) far_ = q.get();
            const size_t      line = router ? router->text.find('\n') : 0;
            const std::string cell = router ? router->text.substr(0, line) : "", key = router && line != std::string::npos ? router->text.substr(line + 1) : "";
            if (s->vain == Air::Link::WrongWord) {
                std::string text = p.text, right = key;
                for (const auto& [id, q] : air.stations())
                    if (q->on && q->cell == name) right = q->word;
                Finding& f = w.add(Finding::Problem, p.id, p.name + " has a wrong password for " + within(name) + ".", word.empty() ? "Its program gives none, and the network has one." : "Its program says " + within(word) + ".");
                if (reword(text, word, right)) f.fix = Finding::Text, f.key = text, f.offer = "Write " + within(right) + " there";
                else f.why += " The right one is " + within(right) + ".";
            } else if (router && router->get("on") < 0.5 && cell == name) {
                Finding& f = w.add(Finding::Problem, p.id, p.name + " looks for the network " + within(name) + ", and " + router->name + " is switched off.", "It joins the network as soon as that is on.");
                f.fix = Finding::Set, f.other = router->id, f.key = "on", f.value = 1.0, f.offer = "Switch it on";
            } else if (far_) {
                Finding& f = w.add(Finding::Problem, p.id, p.name + " is too far from " + far_->part + ".", "It does not hear the network " + within(name) + " any more.");
                f.fix = Finding::Set, f.key = "metres", f.value = 5.0, f.offer = "Bring it nearer";
            } else {
                Finding&    f    = w.add(Finding::Problem, p.id, p.name + " looks for the network " + within(name) + ", and there is none of that name.", router ? "The router " + router->name + " calls it " + within(cell) + "." : "A Wi-Fi router makes one.");
                std::string text = p.text;
                if (!router) f.fix = Finding::Router, f.key = name + "\n" + word, f.offer = "Put a router there";
                else if (reword(text, name, cell)) reword(text, word, key), f.fix = Finding::Text, f.key = text, f.offer = "Write " + within(cell) + " into the program";
                else if (air.guests(router->id).empty()) f.fix = Finding::Text, f.other = router->id, f.key = name + "\n" + word, f.offer = "Call it " + within(name);
            }
        }
        if (in)
            for (const int k : air.guests(s->is.cell))
                if (k > p.id && air.find(k)->is.ip == s->is.ip)
                    w.add(Finding::Problem, p.id, p.name + " and " + air.find(k)->part + " have the same address, " + addressText(s->is.ip) + ".", "Their programs insist on it. Every device needs one of its own.");
    }
    // What was called in vain lately, and not answered since.
    std::set<std::pair<int, int>> done;  // who called, and at which port (0: a name)
    const std::deque<Saying>&     all = air.said();
    for (size_t i = all.size(); i-- > 0 && all[i].at > l.time() - 12.0;) {
        const Saying& s   = all[i];
        const int     who = s.kind == 'X' ? s.to : s.from;  // (the router tells one that nobody has the name)
        if ((s.kind != 'C' && s.kind != 'R' && s.kind != 'X') || !done.insert({who, s.kind == 'X' ? 0 : s.port}).second || s.kind == 'C') continue;
        const Air::Station *const from = air.find(who), *const to = s.kind == 'R' && s.to ? air.find(s.to) : nullptr;
        if (!from || m.s.part(who) < 0 || from->is.link != Air::Link::On) continue;
        if (s.kind == 'X') {
            const bool  outside = s.bytes.find('.') != std::string::npos && (s.bytes.size() < 6 || s.bytes.compare(s.bytes.size() - 6, 6, ".local") != 0);
            std::string there;
            for (const int k : air.guests(from->is.cell))
                if (k != who && !air.find(k)->local.empty()) there += (there.empty() ? "" : ", ") + air.find(k)->local + ".local (" + air.find(k)->part + ")";
            w.add(Finding::Warning, who, from->part + " asks for " + within(s.bytes) + ", and nobody is called so.",
                  outside ? "There is no internet behind the lab's router: its boards only reach each other." : there.empty() ? "Nobody else in this network tells a name." : "There " + std::string(there.find(',') == std::string::npos ? "is " : "are ") + there + ".");
        } else if (!to) {
            const std::vector<int> others = air.guests(from->is.cell);
            if (std::any_of(others.begin(), others.end(), [&](int k) { return addressText(air.find(k)->is.ip) == s.bytes; })) continue;  // (it was not there yet)
            std::string there;
            for (const int k : others)
                if (k != who) there += (there.empty() ? "" : ", ") + air.find(k)->part + " has " + addressText(air.find(k)->is.ip);
            w.add(Finding::Warning, s.from, from->part + " calls " + s.bytes + ", and nobody has this address.", there.empty() ? "Nobody else is in this network." : there + ".");
        } else if (to->router && s.port == 1883) {
            Finding& f = w.add(Finding::Problem, s.from, from->part + " wants to talk MQTT, and " + to->part + " has no broker.", "A broker hands on the messages.");
            f.fix = Finding::Set, f.other = s.to, f.key = "broker", f.value = 1.0, f.offer = "Let " + to->part + " have one";
        } else if (!s.bytes.empty()) {
            w.add(Finding::Problem, s.to, to->part + " answers at port " + std::to_string(s.port) + " only to itself.", from->part + " calls there and is refused. The program of " + to->part + " has to listen at 0.0.0.0, not at 127.0.0.1. With Flask: app.run(host=\"0.0.0.0\").");
        } else {
            const std::vector<int> doors = air.listening(s.to);
            std::string            there;
            for (size_t k = 0; k < doors.size() && k < 5; ++k) there += (k ? ", " : "") + std::to_string(doors[k]);
            w.add(Finding::Warning, s.from, from->part + " calls " + to->part + " at port " + std::to_string(s.port) + ", and nobody answers there.",
                  there.empty() ? to->part + " answers at no port." : to->part + " answers at port " + there + ".");
        }
    }
}

// ---- And over the other wires: SPI, one wire, a string of lights, a serial port ------------------------------------------------------
// The modules that hang there.
// ---- Memory cards ----------------------------------------------------------------------------------------------------------------------
// Was this said to a memory card? The program has told with which pins it talks to one.
bool meantForCard(const Computer& c, const Spoken& s) {
    return std::any_of(c.cards().begin(), c.cards().end(), [&](const CardUse& u) { return u.clock == s.pin && (s.address < 0 || s.address == u.chip); });
}
// 'computer' talks to it, or is -1.
void memory(const Map& m, int i, int computer, Writer& w) {
    const Live& l = m.l;
    const Part& p = m.part(i);
    CardLook    look;
    if (!lookAtCard(l.device(i), look)) return;
    const Rails     r(p);
    const double    volts = l.volts(i, r.plus) - l.volts(i, r.minus);
    const Computer* c     = computer < 0 ? nullptr : l.computer(computer);
    if (c && !c->on()) return;
    if (!dynamic_cast<const Listener*>(l.device(i))->ready()) {
        if (p.get("board") > 0.5 || volts < 2.5 || volts > 3.8 || l.time() < 1e-3) return asleep(m, i, w);
        Finding& f = w.add(Finding::Problem, p.id, p.name + " does not run: it has " + showValue(volts, "V", 3) + " between VCC and GND.",
                           "There is a regulator on this board, and it takes 1.1 V for itself: " + showValue(volts - 1.1, "V", 2) + " are left for the card, which needs 2.7 V. Its VCC belongs at 5 V.");
        f.fix = Finding::Set, f.key = "board", f.value = 1.0, f.offer = "Take a board for 3.3 V";
        return;
    }
    // ---- The other chips at its MISO
    const int back = p.kind().pin("MISO");
    if (p.get("board") < 0.5 && !m.loose(i, back))
        for (const Tap& t : m.on(m.net(i, back))) {
            const Part&           q     = m.part(t.part);
            const Listener* const other = dynamic_cast<const Listener*>(l.device(t.part));
            if (t.part == i || !other || !other->replies() || isBoard(q.is) || (q.is == Is::SdCard && q.get("board") < 0.5 && t.part < i)) continue;
            Finding& f = w.add(Finding::Problem, p.id, p.name + " never lets go of MISO, so " + q.name + " cannot answer there.",
                               "On this cheap board the output that leads to MISO is always switched on, also while CS is high and somebody else is meant. It wants the SPI bus for itself. (Or one lifts pin 13 of its chip and joins that to CS.)");
            f.fix = Finding::Set, f.key = "board", f.value = 1.0, f.offer = "Take a board that lets go of it";
            break;
        }
    if (!c) return;
    // ---- What its program has to do with it
    static const char* const kWires[4] = {"SCK", "MOSI", "MISO", "CS"};
    const Board&             b = boardOf(m.part(computer).is);
    int                      leads[4];
    for (int k = 0; k < 4; ++k) {
        const int pin = p.kind().pin(kWires[k]);
        leads[k]      = -1;
        if (m.loose(i, pin)) continue;
        for (int net : m.reach(m.net(i, pin)))
            for (const Tap& t : m.on(net))
                if (t.part == computer && b.pins[static_cast<size_t>(t.pin)].gpio >= 0) leads[k] = b.pins[static_cast<size_t>(t.pin)].gpio;
    }
    std::vector<CardUse> uses = c->cards();
    bool                 told = false;  // somebody moves its clock
    for (const Spoken& s : c->spoken()) told = told || (s.bus == 'S' && s.pin == leads[0] && leads[0] >= 0);
    if (uses.empty() && told && runsCode(m.part(computer))) uses.push_back({13, 11, 12, -1, CardUse::Begins, {}, 0.0});  // (machine code says nothing, but there are only these pins)
    const CardUse* use  = nullptr;
    int            most = -1;
    for (const CardUse& u : uses) {
        const int is[4] = {u.clock, u.out, u.in, u.chip};
        int       fits  = 0;
        for (int k = 0; k < 4; ++k) fits += is[k] >= 0 && is[k] == leads[k];
        if (fits > most) most = fits, use = &u;
    }
    if (use && !look.awake && use->state != CardUse::Runs) {
        const int   is[4] = {use->clock, use->out, use->in, use->chip};
        std::string text;
        for (int k = 0; k < 4; ++k) {
            if (is[k] < 0 || is[k] == leads[k] || m.loose(i, p.kind().pin(kWires[k]))) continue;
            const int  at   = b.pinOf(is[k]);
            const auto name = [&](int pin) { return std::string(b.pins[static_cast<size_t>(pin)].name); };
            text += std::string(kWires[k]) + (leads[k] < 0 ? " does not lead to a pin of " + m.part(computer).name : " leads to " + name(b.pinOf(leads[k]))) + ", the program uses " + (at < 0 ? std::to_string(is[k]) : name(at)) + " for it. ";
        }
        if (!text.empty()) {
            const bool crossed = is[1] == leads[2] && is[2] == leads[1];
            w.add(Finding::Problem, p.id, "The program takes other pins for " + p.name + " than its wires do.", text + (crossed ? "These two are not crossed: MOSI leads to MOSI, and MISO to MISO." : "Change the wires, or the numbers in the program."));
            return;
        }
    }
    if (!look.in) {
        if (!told && (!use || use->state == CardUse::Begins)) return;
        Finding& f = w.add(Finding::Problem, p.id, "No card is in the slot of " + p.name + ".", "Its board by itself does not answer.");
        f.fix = Finding::Set, f.key = "card", f.value = 1.0, f.offer = "Put the card in";
        return;
    }
    const bool gaveUp = use && l.time() > use->since + 2.0;  // (most programs notice it and start the card once more: nobody has to be told that)
    if (gaveUp && use->state == CardUse::Failed && !look.awake)
        w.add(Finding::Problem, p.id, p.name + " has forgotten that the program had started it.", "A card that was taken out, changed or without its supply for a moment begins from scratch. The program has to start it once more, as after the reset button: SD.begin(), or a new SDCard().");
    if (gaveUp && use->state == CardUse::Lost)
        w.add(Finding::Problem, p.id, "A file that the program had open on " + p.name + " is lost.", "The card was taken out, changed or without its supply for a moment. This library starts it once more by itself as soon as a file is opened; but one that was open until then has to be closed and opened again.");
    if (!look.legible && look.awake && look.blocksRead > 0) {
        const bool new_ = p.get("format") < 0.5, large = cardBlocks(static_cast<int>(p.get("size"))) > 64u << 20;
        Finding&   f    = w.add(Finding::Problem, p.id, "The card in " + p.name + " has no file system that the program could read.",
                                new_ && large ? "Cards with more than 32 GB are sold with exFAT. The libraries of small boards only know FAT16 and FAT32: it has to be formatted anew (Windows itself refuses FAT32 for so much; other programs do it)." : "It is not formatted, or not with FAT16 or FAT32.");
        f.fix = Finding::Set, f.key = "format", f.value = large ? 1.0 : 0.0, f.offer = large ? "Format it with FAT32" : "Format it";
    }
    for (const CardUse& u : c->cards())
        if (!u.name.empty() && &u - c->cards().data() == use - uses.data())
            w.add(Finding::Problem, m.part(computer).id, std::string("SD.h cannot make a ") + (u.name.back() == '/' ? "folder" : "file") + " called \"" + u.name.substr(0, u.name.size() - (u.name.back() == '/')) + "\" on this board.",
                  "On an Uno and a Nano it only knows names of eight letters, a dot and three more: DATALOG.TXT. For any other " + std::string(u.name.back() == '/' ? "mkdir() gives false." : "open() gives nothing back."));
    for (const Unsaved& u : c->program().unsaved())
        if (l.time() > u.since + 4.0 || c->program().over())
            w.add(Finding::Warning, m.part(computer).id, "The card does not know of " + std::to_string(u.bytes) + " bytes that the program has written into " + u.name + ".",
                  "They, or the new length of the file, wait in the memory of the computer until the file is closed or flushed: close() or flush(). If it is switched off or the card taken out before that, they are lost.");
}
void modules(const Map& m, Writer& w) {
    const Live& l = m.l;
    for (size_t k = 0; k < m.s.parts.size(); ++k) {
        const int       i    = static_cast<int>(k);
        const Part&     p    = m.part(i);
        const Listener* chip = dynamic_cast<const Listener*>(l.device(i));
        if ((!isModule(p.is) && p.is != Is::Pir && p.is != Is::Infrared) || !chip || l.device(i)->burnt) continue;
        const int vcc = Rails(p).plus, gnd = Rails(p).minus;
        if (m.loose(i, vcc) || m.loose(i, gnd)) continue;
        int computer = -1;  // the one that talks to it
        for (size_t c = 0; c < m.s.parts.size() && computer < 0; ++c) {
            const std::vector<int>& mates = l.partners(static_cast<int>(c));
            if (std::find(mates.begin(), mates.end(), i) != mates.end()) computer = static_cast<int>(c);
        }
        const bool   lights = p.is == Is::Strip || p.is == Is::Ring || p.is == Is::Square;
        const double volts  = l.volts(i, vcc) - l.volts(i, gnd);
        CardLook   card;
        const bool starved = p.is == Is::SdCard && lookAtCard(l.device(i), card) && card.weak > 0.0;
        if (chip->drops > 1 || starved) {
            std::string why = starved ? "A card takes up to 100 mA while it writes. " : "", cure;
            if (lights && l.device(i)->screen()) {
                const int n = l.device(i)->screen()->w;
                why = "In white its " + std::to_string(n) + " lights need " + showValue(n * (p.get("type") > 0.5 ? 0.08 : 0.06), "A", 2) + ". ";
            }
            for (const Tap& t : m.on(m.net(i, vcc))) {
                if (!isBoard(m.part(t.part).is)) continue;
                const Board& b = boardOf(m.part(t.part).is);
                if (b.pins[static_cast<size_t>(t.pin)].foot == Foot::Three) why += "The 3.3 V pin of " + m.part(t.part).name + " gives " + showValue(b.second.amps, "A", 2) + ". ";
                else if (m.part(t.part).get("usb") > 0.5) why += "The USB cable of " + m.part(t.part).name + " gives " + showValue(b.usbAmps, "A", 2) + " for everything. ";
            }
            if (starved) cure = p.get("board") > 1.5 ? "It needs a regulator of its own, such as an AMS1117-3.3 at 5 V." : p.get("board") > 0.5 ? "This board takes 5 V as well: join its VCC to the 5 V pin." : "";
            w.add(Finding::Problem, p.id, starved ? "The supply of " + p.name + " breaks down as soon as the card has something to do: " + showValue(card.weak, "V", 2) + " are left of it."
                                                  : "The supply of " + p.name + " has broken down " + std::to_string(chip->drops) + " times.",
                  why + (!cure.empty() ? cure : "Something draws more than the supply gives: feed large loads from one of their own, with a common ground."));
            continue;
        }
        if (p.is == Is::SdCard) {
            memory(m, i, computer, w);
            continue;
        }
        if (onTwoWires(p.is)) continue;
        if (!chip->ready()) {
            if (computer < 0 || l.computer(computer)->on()) asleep(m, i, w);
            continue;
        }
        if (computer < 0) continue;
        if (p.is == Is::Gps && !m.loose(i, p.kind().pin("TX")) && l.time() > 1.5) {  // does anybody listen to it?
            std::string deaf;
            bool        heard = false;
            for (int here : m.reach(m.net(i, p.kind().pin("TX"))))
                for (const Tap& t : m.on(here)) {
                    const Computer* q = l.computer(t.part);
                    if (!q) continue;
                    const HeaderPin& h = boardOf(m.part(t.part).is).pins[static_cast<size_t>(t.pin)];
                    if (h.foot != Foot::Gpio || !q->on()) continue;
                    heard = heard || q->listens(h.gpio) || q->look(t.pin).mode != PinLook::Free;
                    if (deaf.empty()) deaf = m.part(t.part).name + "." + h.name;
                }
            if (!heard && !deaf.empty()) w.add(Finding::Warning, p.id, p.name + " speaks to " + deaf + ", but the program does not listen there.", "Its serial port has to be told this pin as its RX.");
        }
        const Part&  c     = m.part(computer);
        if (const std::string why = chip->puzzled(); !why.empty()) {
            const int clk = p.kind().pin(p.is == Is::Tft || p.is == Is::Pendulum ? "SCK" : "CLK");
            for (const Spoken& s : l.computer(computer)->spoken()) {
                const int pin = s.bus == 'S' ? m.pinOf(computer, s.pin) : -1;
                if (pin < 0 || clk < 0 || m.net(i, clk) != m.net(computer, pin)) continue;
                w.add(Finding::Warning, p.id, p.name + " is told something, and nothing comes of it.", why);
                break;
            }
        }
        const double logic = boardOf(c.is).logic;
        const bool   wants = lights || p.is == Is::Matrix || p.is == Is::Banner || p.is == Is::Digits8;
        if (wants && 0.7 * volts > logic + 0.05)
            w.add(Finding::Note, p.id, p.name + " runs at " + showValue(volts, "V", 2) + ", and " + c.name + " speaks with " + showValue(logic, "V", 2) + ".",
                  "That works here, and nearly always in reality. But its data sheet only promises it from " + showValue(0.7 * volts, "V", 2) + " on: a level shifter such as the 74AHCT125 in between makes it certain.");
        // ---- One wire, and what lifts it
        const char* const wire = p.is == Is::Damp ? "DATA" : p.is == Is::Dallas ? "DQ" : p.is == Is::Digits4 ? "DIO" : nullptr;
        if (!wire || m.loose(i, p.kind().pin(wire))) continue;
        const int  here = m.net(i, p.kind().pin(wire));
        const bool own  = p.is == Is::Digits4 || p.get("pull") > 0.0;
        if (own && volts > logic + 0.5) {
            w.add(Finding::Warning, p.id, p.name + " lifts " + wire + " to " + showValue(volts, "V", 2) + ". " + c.name + " is made for " + showValue(logic, "V", 2) + ".",
                  "So little current comes through its pull-up that it often goes well, but the maker of the computer does not allow it. It runs with " + showValue(logic, "V", 2) + " as well: connect its VCC there.");
        }
        bool lifted = own;
        for (const Tap& t : m.on(here)) {
            const Part& q = m.part(t.part);
            if (q.is == Is::Resistor) lifted = lifted || m.feeds(m.net(t.part, 1 - t.pin));
            else if (q.is == Is::Dallas || q.is == Is::Damp) lifted = lifted || q.get("pull") > 0.0;
            else if (isBoard(q.is) && boardOf(q.is).fixed > 0.0) lifted = lifted || boardOf(q.is).pins[static_cast<size_t>(t.pin)].gpio == 2 || boardOf(q.is).pins[static_cast<size_t>(t.pin)].gpio == 3;
        }
        if (lifted) continue;
        Finding&     f     = w.add(Finding::Warning, p.id, "Nothing lifts " + std::string(wire) + " of " + p.name + " but perhaps a weak pull-up inside " + c.name + ".",
                                   "The sensor and the computer can only pull the wire down. A resistor from it to the supply lifts it again: 4.7 k" + std::string(kOhmSign) + " is usual.");
        const double usual = p.kind().fields[static_cast<size_t>(p.kind().field("pull"))].start;
        f.fix = Finding::Set, f.key = "pull", f.value = usual, f.offer = "Switch on the pull-up of " + p.name;
    }
}

// ---- Text displays ---------------------------------------------------------------------------------------------------------------------
// The bare one stays empty for so many reasons that it gets a chapter of its own: nobody tells it anything, over other pins than
// its own, or too early; or it has everything, and the glass does not show it.
// Does the program name other pins than those that its wires lead to? 'c' is the computer.
bool otherPins(const Map& m, int i, int c, Writer& w) {
    static const char* const kWires[11] = {"D0", "D1", "D2", "D3", "D4", "D5", "D6", "D7", "RS", "E", "RW"};
    const Part&  p = m.part(i);
    const Board& b = boardOf(m.part(c).is);
    // The pin of the computer that a wire of the display leads to, or -1.
    int leads[11];
    for (int k = 0; k < 11; ++k) {
        const int pin = p.kind().pin(kWires[k]);
        leads[k]      = -1;
        if (m.loose(i, pin) || m.feeds(m.net(i, pin))) continue;
        for (int net : m.reach(m.net(i, pin)))
            for (const Tap& t : m.on(net))
                if (t.part == c && b.pins[static_cast<size_t>(t.pin)].gpio >= 0) leads[k] = b.pins[static_cast<size_t>(t.pin)].gpio;
    }
    const std::array<int, 11>* best = nullptr;  // (a program may have several displays: the one that fits most is meant)
    int                        most = 0;
    for (const std::array<int, 11>& q : m.l.computer(c)->displays()) {
        int fits = 0;
        for (int k = 0; k < 11; ++k) fits += q[static_cast<size_t>(k)] >= 0 && std::find(leads, leads + 11, q[static_cast<size_t>(k)]) != leads + 11;
        if (fits > most) most = fits, best = &q;
    }
    if (!best) return false;
    std::string text;
    int         wrong = 0;
    for (int k : {8, 9, 4, 5, 6, 7, 0, 1, 2, 3}) {
        const int says = (*best)[static_cast<size_t>(k)];
        if (says < 0 || says == leads[k] || ++wrong > 3) continue;
        const int  at   = b.pinOf(says);
        const auto name = [&](int pin) { return std::string(b.pins[static_cast<size_t>(pin)].name); };
        text += std::string(kWires[k]) + (leads[k] < 0 ? " does not lead to a pin of " + m.part(c).name : " leads to " + name(b.pinOf(leads[k]))) + ", the program uses " + (at < 0 ? std::to_string(says) : name(at)) + " for it. ";
    }
    if (!wrong) return false;
    w.add(Finding::Problem, p.id, "The program takes other pins for " + p.name + " than its wires do.", text + "Change the wires, or the numbers in the program.");
    return true;
}
void letters(const Map& m, Writer& w) {
    const Live& l = m.l;
    for (size_t k = 0; k < m.s.parts.size(); ++k) {
        const int        i = static_cast<int>(k);
        const Part&      p = m.part(i);
        const TextPanel* t = dynamic_cast<const TextPanel*>(l.device(i));
        if (!t || l.device(i)->burnt || !m.wired(i)) continue;
        const Letters&            chip  = t->chip();
        const TextPanel::Contrast c     = t->contrast();
        const Rails               r(p);
        const double              volts = l.volts(i, r.plus) - l.volts(i, r.minus);
        const bool                bare  = p.is == Is::Lcd16;
        if (bare && l.volts(i, p.kind().pin("K")) - l.volts(i, p.kind().pin("A")) > 1.0)
            w.add(Finding::Warning, p.id, "The light of " + p.name + " is the wrong way round.", "A belongs to the plus, K to ground: it is an LED, and the other way round no current flows.");
        if (!dynamic_cast<const Listener*>(l.device(i))->ready()) continue;  // (that has been said already)
        int computer = -1;
        for (size_t q = 0; q < m.s.parts.size() && computer < 0 && bare; ++q) {
            const std::vector<int>& mates = l.partners(static_cast<int>(q));
            if (std::find(mates.begin(), mates.end(), i) != mates.end() && l.computer(static_cast<int>(q))->on()) computer = static_cast<int>(q);
        }
        if (computer >= 0) {
            const Part& b  = m.part(computer);
            const int   rw = p.kind().pin("RW");
            const bool  waits = !m.loose(i, rw) && l.volts(i, rw) - l.volts(i, r.minus) > 0.33 * volts, fits = !otherPins(m, i, computer, w);
            if (!m.loose(i, rw) && !m.feeds(m.net(i, rw)) && volts > boardOf(b.is).logic + 0.5)
                w.add(Finding::Warning, p.id, p.name + " can answer " + b.name + " with " + showValue(volts, "V", 2) + ". " + b.name + " is made for " + showValue(boardOf(b.is).logic, "V", 2) + ".", "As soon as RW is high, D0 to D7 drive the pins of the computer. Nearly every program only writes: RW belongs to ground.");
            else if (waits && chip.taken() == 0)
                w.add(Finding::Problem, p.id, "RW of " + p.name + " is high: it waits for somebody to read from it, and takes nothing in.", "Nearly every program only writes: RW belongs to ground.");
            else if (fits && !waits && chip.taken() == 0 && l.time() > 1.0 && l.computer(computer)->mistake().text.empty())
                w.add(Finding::Warning, p.id, chip.early() ? "Everything came too early for " + p.name + "." : "Nothing has come to " + p.name + " yet.",
                      chip.early() ? "When its supply comes, it needs 10 ms to set itself up, and takes nothing in meanwhile: a program has to wait so long." : "It takes something in whenever E goes down, and that has not happened. Does the program use the pins that its wires lead to?");
            else if (fits && chip.taken() > 0 && !chip.on() && l.time() > 1.0)
                w.add(Finding::Note, p.id, "Something has come to " + p.name + ", but nobody has switched it on.", "Libraries do that when the display is set up: lcd.begin(16, 2) in a sketch. Are D4 to D7 in the same order on both sides?");
        }
        if (chip.missed() > 0) {
            const std::string n = std::to_string(chip.missed());
            w.add(Finding::Warning, p.id, chip.missed() == 1 ? "Once " + p.name + " was still busy when the next byte came." : n + " times " + p.name + " was still busy when the next byte came.",
                  "It does not take such a byte. Most things take it 37 \xC2\xB5s, and clearing it 1.5 ms: so long a program has to wait.");
        }
        if (!chip.on() || (bare && m.loose(i, p.kind().pin("V0")))) continue;
        if (!chip.two()) {
            w.add(Finding::Note, p.id, "The program drives only one line of " + p.name + ".", "It has to say how many there are: lcd.begin(16, 2) in a sketch. In the other ones nothing can be seen, and around the letters of the first one all the dots show.");
        } else if (c.on < 0.3 || c.off > 0.5) {
            const auto        reads = [&](double v) { const TextPanel::Contrast then = t->contrastAt(std::max(0.0, v)); return then.on >= 0.3 && then.off <= 0.5; };
            const bool        pale = c.on < 0.3, enough = !pale || reads(std::min(volts, c.best));  // (with V0 at ground its glass has the whole supply)
            const std::string now = showValue(c.volts, "V", 2), best = showValue(c.best, "V", 2), plus = p.kind().pins[static_cast<size_t>(r.plus)].name;
            std::string       why = "It is read best at " + best + (std::fabs(c.best - c.usual) > 0.15 ? " in this air. " : ". ");
            if (!enough && volts < 4.5) why += "That is more than its supply gives: connect " + plus + " to 5 V." + (bare ? " Its data pins understand 3.3 V all the same." : "");
            else if (!enough) why += "In such a cold that is more than its supply gives." + (bare ? " V0 may be below ground, though: " + showValue(volts - c.best, "V", 2) + " there would do it." : std::string(" The little screw on its back does not help then."));
            else why += !bare ? "The little screw on its back sets that." : std::string("It is what lies between VDD and V0: ") + (pale ? "V0 has to get closer to ground." : "V0 has to be higher.");
            Finding& f = w.add(Finding::Warning, p.id, (pale ? "The letters of " : "Not only the letters of ") + p.name + (pale ? " can hardly be seen: its glass has only " : " show, but all of its dots: its glass has ") + now + ".", why);
            if (!bare && enough) {
                f.fix = Finding::Set, f.key = "contrast", f.value = std::round(100.0 * screwFor(c.best / std::max(volts, 1.0)));
                f.offer = f.value == 50.0 ? "Turn the screw to the middle" : "Turn the screw to " + showValue(f.value, "%", 3, true);
            }
            for (const Tap& q : bare && enough ? m.on(m.net(i, p.kind().pin("V0"))) : std::vector<Tap>{}) {
                const Part& pot = m.part(q.part);
                if (pot.is != Is::Pot || q.pin != pot.kind().pin("wiper") || m.loose(q.part, 0) || m.loose(q.part, 1)) continue;
                // Where does its slider have to be? (The ladder inside the display pulls V0 up.)
                const double a = l.volts(q.part, 0) - l.volts(i, r.minus), z = l.volts(q.part, 1) - l.volts(i, r.minus), want = volts - c.best, whole = pot.get("ohms");
                auto         gives = [&](double turn) {
                    const double x = 1.0 / std::max(1.0, turn * whole), y = 1.0 / std::max(1.0, (1.0 - turn) * whole), up = 1.0 / kLadder;
                    return (a * x + z * y + volts * up) / (x + y + up);
                };
                double low = 0.0, high = 1.0;
                if ((gives(0.0) - want) * (gives(1.0) - want) > 0.0) low = high = std::fabs(gives(0.0) - want) < std::fabs(gives(1.0) - want) ? 0.0 : 1.0;  // (as close as it gets)
                for (int round = 0; round < 40 && low < high; ++round) {
                    const double half = 0.5 * (low + high);
                    ((gives(half) - want) * (gives(low) - want) > 0.0 ? low : high) = half;
                }
                if (!reads(volts - gives(high))) continue;
                f.fix = Finding::Set, f.other = pot.id, f.key = "turn", f.value = std::round(100.0 * high), f.offer = "Turn " + pot.name + " to " + showValue(f.value, "%", 3, true);
            }
        }
    }
}

// ---- Contacts that a hand closes, and motors that go step by step ---------------------------------------------------------------------
// What nothing holds while a contact is open: an input of a computer without a pull-up, and no resistor either.
void floating(const Map& m, Writer& w) {
    auto contact = [&](const Tap& t) {
        const Part& p = m.part(t.part);
        return p.is == Is::Button || (p.is == Is::Encoder && (t.pin == 2 || (t.pin < 2 && (p.get("pull") <= 0.0 || m.loose(t.part, 3))))) || (p.is == Is::Joystick && t.pin == 4);
    };
    // Is there a pull-up of the pin itself, a resistor to a supply, or something else that gives this net a voltage?
    auto held = [&](int here, bool& listens) {
        bool holds = false;
        for (const Tap& t : m.on(here)) {
            const Part& p = m.part(t.part);
            if (isBoard(p.is)) {
                const HeaderPin& h = boardOf(p.is).pins[static_cast<size_t>(t.pin)];
                const Computer*  c = m.l.computer(t.part);
                const PinLook    q = c->look(t.pin);
                if (h.foot != Foot::Gpio || !c->on() || (boardOf(p.is).fixed > 0.0 && (h.gpio == 2 || h.gpio == 3))) holds = true;
                else if (q.mode == PinLook::Input && q.pull == PinHost::None) listens = true;
                else if (q.mode != PinLook::Free) holds = true;
            } else if (p.is == Is::Resistor) {
                holds = holds || !m.loose(t.part, 1 - t.pin);
            } else if (!contact(t) && p.is != Is::Keypad && p.is != Is::Probe && p.is != Is::Label && p.is != Is::Voltmeter && p.is != Is::Capacitor && p.is != Is::Electrolytic) {
                holds = true;
            }
        }
        return holds;
    };
    for (size_t k = 0; k < m.s.parts.size(); ++k) {
        const int   i = static_cast<int>(k);
        const Part& p = m.part(i);
        if (p.is == Is::Keypad) {  // (one side of it is enough: the rows are read while the columns go down, or the other way round)
            bool lifted = false, both[2] = {true, true};
            for (int pin = 0; pin < 8; ++pin) {
                bool listens = false;
                if (m.loose(i, pin)) continue;
                const bool holds = held(m.net(i, pin), listens);
                both[pin / 4]    = both[pin / 4] && listens && !holds;
                for (const Tap& t : m.on(m.net(i, pin)))
                    lifted = lifted || (m.part(t.part).is == Is::Resistor && !m.loose(t.part, 1 - t.pin)) || (isBoard(m.part(t.part).is) && m.l.computer(t.part)->look(t.pin).pull != PinHost::None);
            }
            const bool rows = both[0] && !m.loose(i, 0), columns = both[1] && !m.loose(i, 4);
            if (!lifted && (rows || columns))
                w.add(Finding::Warning, p.id, std::string("Nothing lifts the ") + (rows ? "rows" : "columns") + " of " + p.name + " while no key is down.",
                      "The pins read high or low then, as chance has it. The computer has pull-ups inside: INPUT_PULLUP in a sketch, Pin.PULL_UP in MicroPython, GPIO.PUD_UP on a Raspberry Pi.");
            continue;
        }
        for (int pin = 0; pin < static_cast<int>(p.kind().pins.size()); ++pin) {
            if (!contact({i, pin}) || m.loose(i, pin)) continue;
            bool listens = false;
            if (held(m.net(i, pin), listens) || !listens) continue;
            bool up = true;  // it closes to ground: something has to lift the pin
            if (p.is == Is::Button) {
                const int other = m.net(i, 1 - pin);
                if (m.loose(i, 1 - pin) || !m.feeds(other)) continue;
                up = other == 0 && m.n.ground;
            }
            std::string at;
            for (const Tap& t : m.on(m.net(i, pin)))
                if (isBoard(m.part(t.part).is) && at.empty()) at = m.part(t.part).name + "." + boardOf(m.part(t.part).is).pins[static_cast<size_t>(t.pin)].name;
            w.add(Finding::Warning, p.id, "Nothing holds " + at + " while " + (p.is == Is::Button ? p.name : std::string(p.kind().pins[static_cast<size_t>(pin)].name) + " of " + p.name) + " is open.",
                  up ? "The pin reads high or low then, as chance has it. The computer has a pull-up inside: INPUT_PULLUP in a sketch, Pin.PULL_UP in MicroPython, GPIO.PUD_UP on a Raspberry Pi."
                     : "The pin reads high or low then, as chance has it. A resistor of 10 k" + std::string(kOhmSign) + " from it to ground makes it low.");
        }
    }
}

void controls(const Map& m, Writer& w) {
    const Live& l = m.l;
    if (!l.error().empty() && l.time() <= 0.0) return;
    floating(m, w);
    for (size_t k = 0; k < m.s.parts.size(); ++k) {
        const int     i = static_cast<int>(k);
        const Part&   p = m.part(i);
        const Device* d = l.device(i);
        if (!d || d->burnt || !isControl(p.is) || !m.wired(i)) continue;
        // ---- 5 V at a computer that is made for 3.3 V, and a stick at one that only tells high from low
        const int plus = p.is == Is::Joystick ? 1 : p.is == Is::Encoder && p.get("pull") > 0.0 ? 3 : -1;
        for (int pin = 0; plus >= 0 && !m.loose(i, plus) && pin < 5; ++pin) {
            if (pin == plus || m.loose(i, pin) || (p.is == Is::Encoder ? pin > 1 : pin < 2 || pin > 3)) continue;
            const double volts = l.volts(i, plus) - l.volts(i, p.kind().pin("GND"));
            bool         told  = false;
            for (const Tap& t : m.on(m.net(i, pin))) {
                const Part& c = m.part(t.part);
                if (!isBoard(c.is) || boardOf(c.is).pins[static_cast<size_t>(t.pin)].foot != Foot::Gpio) continue;
                const Board&      b    = boardOf(c.is);
                const std::string name = p.kind().pins[static_cast<size_t>(pin)].name, at = c.name + "." + b.pins[static_cast<size_t>(t.pin)].name, logic = showValue(b.logic, "V", 2), high = showValue(volts, "V", 2);
                if (p.is == Is::Joystick && b.language == Language::Python) {
                    w.add(Finding::Warning, p.id, name + " of " + p.name + " leads to " + at + ", which only tells high from low.", "A Raspberry Pi has no analog inputs. An A/D converter such as the MCP3008 or the ADS1115 in between measures the voltage.");
                    told = true;
                } else if (volts > b.logic + 0.5) {
                    w.add(Finding::Warning, p.id, p.name + (p.is == Is::Joystick ? " gives " + high + " when it is pushed to its end. " : " lifts CLK and DT to " + high + ". ") + c.name + " is made for " + logic + ".",
                          std::string("Connect its ") + p.kind().pins[static_cast<size_t>(plus)].name + " to " + logic + " instead: it needs no particular voltage.");
                    told = true;
                }
            }
            if (told) break;
        }
        // ---- Motors
        if (d->seen(kCharge) > 0.05 && (p.is == Is::GearStepper || p.is == Is::Stepper))
            w.add(Finding::Warning, p.id, p.name + " has lost " + std::to_string(std::lround(std::fabs(d->seen(kLevel)))) + " steps.",
                  p.get("load") > 0.35 * p.get("torque") ? "Its load is too heavy for it. Slower steps, more current or a larger motor may help."
                                                         : "The steps came too quickly for it. Begin slowly and speed up bit by bit, as AccelStepper does; more current or a higher voltage helps too. "
                                                           "And switch its current off only 20 ms after the last step: until then it swings.");
        if (p.is != Is::A4988) continue;
        if (!d->fault.empty()) w.add(Finding::Warning, p.id, p.name + ": " + d->fault, "Its current limit is the little screw on its board.");
        const int vmot = p.kind().pin("VMOT");
        if (m.loose(i, vmot)) continue;
        bool store = false;
        for (const Tap& t : m.on(m.net(i, vmot))) store = store || ((m.part(t.part).is == Is::Electrolytic || m.part(t.part).is == Is::Capacitor) && m.part(t.part).get("farads") > 4e-5);
        if (!store) w.add(Finding::Note, p.id, "No capacitor stands beside VMOT of " + p.name + ".", "A real board wants 100 \xC2\xB5" "F close to it: when it is switched on, long wires can swing up to more than the chip stands.");
        for (int pin = p.kind().pin("2B"); pin <= p.kind().pin("1B"); ++pin)
            for (const Tap& t : m.on(m.net(i, pin))) {
                const Part& q = m.part(t.part);
                if (m.loose(i, pin) || q.is != Is::Stepper || p.get("amps") < 1.45 * q.get("amps")) continue;
                Finding& f = w.add(Finding::Warning, p.id, p.name + " lets " + showValue(p.get("amps"), "A", 2, true) + " through " + q.name + ". It is made for " + showValue(q.get("amps"), "A", 2, true) + ".", "It becomes too hot in time.");
                f.fix = Finding::Set, f.key = "amps", f.value = q.get("amps"), f.offer = "Set the limit to " + showValue(q.get("amps"), "A", 2, true);
                pin = 100;
                break;
            }
    }
}

// Remote controls, infrared LEDs, and the receivers that hear them.
void rays(const Map& m, Writer& w) {
    const Live&      l = m.l;
    std::vector<int> ears, sources;
    for (size_t k = 0; k < m.s.parts.size(); ++k) {
        const Part& p = m.s.parts[k];
        if (p.is == Is::Infrared) ears.push_back(static_cast<int>(k));
        if (p.is == Is::Remote || (p.is == Is::Led && std::lround(p.get("colour")) == 6)) sources.push_back(static_cast<int>(k));
    }
    if (ears.empty() && !sources.empty() && m.part(sources[0]).is == Is::Remote)
        w.add(Finding::Note, m.part(sources[0]).id, "Nobody hears " + m.part(sources[0]).name + ": there is no infrared receiver here.", "It is among the modules on the shelf: OUT leads to a pin of a computer, VCC and GND to its supply.");
    if (sources.empty() && !ears.empty())
        w.add(Finding::Note, m.part(ears[0]).id, "Nothing here sends light to " + m.part(ears[0]).name + ".", "A remote control does, or an LED with the colour \"infrared\" that a program lets flicker.");
    // Who listens at a pin of his? (A program in machine code does not tell.)
    struct Ear {
        int         computer, pin;
        const Part* part;
    };
    std::vector<Ear> wired;
    for (int i : ears) {
        const int out = m.part(i).kind().pin("OUT");
        if (m.loose(i, out)) continue;
        for (int net : m.reach(m.net(i, out)))
            for (const Tap& t : m.on(net))
                if (isBoard(m.part(t.part).is) && boardOf(m.part(t.part).is).pins[static_cast<size_t>(t.pin)].foot == Foot::Gpio) wired.push_back({t.part, t.pin, &m.part(i)});
    }
    const auto named = [&](int board, int pin) { return m.part(board).name + "." + boardOf(m.part(board).is).pins[static_cast<size_t>(pin)].name; };
    for (int i : ears) {
        const Part&   p = m.part(i);
        const Device* d = l.device(i);
        if (!d || d->burnt || d->seen(kLevel) < 0.5) continue;
        // ---- 5 V at a computer that is made for 3.3 V
        const double volts = l.volts(i, Rails(p).plus) - l.volts(i, Rails(p).minus);
        for (const Ear& e : wired)
            if (const Part& c = m.part(e.computer); e.part == &p && volts > boardOf(c.is).logic + 0.5) {
                w.add(Finding::Warning, p.id, p.name + " lifts OUT to " + showValue(volts, "V", 2) + ". " + c.name + " is made for " + showValue(boardOf(c.is).logic, "V", 2) + ".",
                      "So little current comes through its 30 k" + std::string(kOhmSign) + " that it often goes well, but the maker of the computer does not allow it. It runs with " + showValue(boardOf(c.is).logic, "V", 2) + " as well: connect its VCC there.");
                break;
            }
        // ---- Light that it cannot use
        const Part*       from = sources.size() == 1 ? &m.part(sources[0]) : nullptr;
        const std::string what = from ? from->name : "An infrared LED", hertz = showValue(std::array<double, 6>{30e3, 33e3, 36e3, 38e3, 40e3, 56e3}[static_cast<size_t>(std::clamp(std::lround(p.get("carrier")), 0l, 5l))], "Hz", 2);
        if (d->seen(kGlow) > 0.5)
            w.add(Finding::Warning, p.id, what + " shines steadily, and " + p.name + " ignores that.",
                  "It hears only light that flickers, " + hertz + ", in flashes with pauses between them. A library does that (IrSender in an Arduino, ir_tx in MicroPython), or tone(pin, 38000) for a moment.");
        else if (d->seen(kDeaf) > 0.5)
            w.add(Finding::Warning, p.id, what + " never pauses, and so " + p.name + " ignores it, as it does with lamps.", "A flash may last some 70 periods, and a pause has to follow that is at least as long. Let the light come and go, as a remote control does.");
        else if (const double comes = d->seen(kFlicker); comes > 0.0)
            w.add(Finding::Warning, p.id, what + " flickers at " + showValue(comes, "Hz", 2) + ", and " + p.name + " hears only " + hertz + ".",
                  "What analogWrite() makes comes and goes 490 or 980 times a second, which is far too slow. A library sends flashes of the right frequency (IrSender in an Arduino, ir_tx in MicroPython), and tone(pin, 38000) does it for a test.");
        else if (const double share = d->seen(kFaint); share > 0.0) {
            std::string why;
            if (from && from->is == Is::Remote) why = from->name + " is " + showValue(from->get("metres"), "m", 2, true) + " away. It reaches 10 m in the dark, 4 m in daylight, and less if " + p.name + " is made for another frequency than that of its light. ";
            else why = "An LED gives more light with more current: a transistor can give it 100 mA. And its light has to flicker at the frequency that " + p.name + " is made for, " + hertz + ". ";
            w.add(Finding::Warning, p.id, "The light at " + p.name + " is too weak: " + std::to_string(std::max(1l, std::lround(100.0 * share))) + " % of what it needs.", why + "The less daylight falls on it, the weaker a light may be.");
        }
    }
    // ---- What the programs make of it
    for (size_t k = 0; k < m.s.parts.size(); ++k) {
        const int       i = static_cast<int>(k);
        const Part&     p = m.part(i);
        const Computer* c = l.computer(i);
        if (!c || !c->on() || c->program().over() || l.time() < 0.5) continue;
        const std::vector<RayUse> uses = c->program().rays();
        const bool                pi   = boardOf(p.is).language == Language::Python;
        const auto                ours = [&](int gpio) { return std::find_if(wired.begin(), wired.end(), [&](const Ear& e) { return e.computer == i && boardOf(p.is).pins[static_cast<size_t>(e.pin)].gpio == gpio; }); };
        const auto                mine = std::find_if(wired.begin(), wired.end(), [i](const Ear& e) { return e.computer == i; });
        if (uses.empty()) {
            if (mine == wired.end()) continue;
            const std::string& text = p.text;
            if (pi && (text.find("evdev") != std::string::npos || text.find("ir-keytable") != std::string::npos || text.find("ir-ctl") != std::string::npos))
                w.add(Finding::Warning, p.id, "The system of " + p.name + " does not know of " + mine->part->name + ".",
                      "It needs a file config.txt with the line dtoverlay=gpio-ir,gpio_pin=" + std::to_string(boardOf(p.is).pins[static_cast<size_t>(mine->pin)].gpio) + ". (\"+ File\" above the program makes one. A real one reads /boot/firmware/config.txt when it starts.)");
            continue;
        }
        for (const RayUse& u : uses) {
            if (ours(u.pin) == wired.end()) {
                if (mine == wired.end() || std::any_of(uses.begin(), uses.end(), [&](const RayUse& o) { return ours(o.pin) != wired.end(); })) continue;
                const std::vector<HeaderPin>& feet  = boardOf(p.is).pins;  // (nothing need be at that pin)
                const auto                    there = std::find_if(feet.begin(), feet.end(), [&](const HeaderPin& h) { return h.gpio == u.pin && u.pin >= 0; });
                const std::string             at    = there != feet.end() ? named(i, static_cast<int>(there - feet.begin())) : p.name + " pin " + std::to_string(u.pin);
                w.add(Finding::Warning, p.id, (pi ? "The system of " + p.name + " listens at GPIO" + std::to_string(u.pin) : "The program listens at " + at) + ", but OUT of " + mine->part->name + " leads to " + named(i, mine->pin) + ".",
                      pi ? "Change gpio_pin in config.txt, or the wire." : "Change the number in the program, or the wire.");
                continue;
            }
            if (u.taken)
                w.add(Finding::Warning, p.id, std::string(u.taken == 1 ? "tone()" : "analogWrite() at pin " + std::to_string(u.taken)) + " has taken the timer with which " + p.name + " measures the flashes.",
                      u.taken == 1 ? "An Uno has only one that both can use, timer 2. Call IrReceiver.restartTimer() when the tone is over." : "An Uno makes the pulses of its pins 3 and 11 with the same timer 2. Take 5, 6, 9 or 10 for them.");
            else if (u.waits >= 0.0 && l.time() - u.waits > 0.4 && u.lost > 10)
                w.add(Finding::Warning, p.id, u.read ? p.name + " has read one message, and hears no other since." : "Messages come, but the program of " + p.name + " does not fetch them.",
                      u.read ? "After each one the program has to call resume(): only then the library listens again." : "The library keeps one until decode() fetches it, and what comes meanwhile is lost. Does a delay() keep loop() from looking?");
            if (!u.refused.empty()) {
                std::string cure = "Take the class for it, from ir_rx.nec, ir_rx.sony or ir_rx.philips.";
                if (pi) cure = "Switch its language on: ir-keytable -p " + std::string(u.refused == "RC5" ? "rc-5" : u.refused.compare(0, 3, "RC6") == 0 ? "rc-6" : u.refused.compare(0, 4, "Sony") == 0 ? "sony" : "nec") + ", or a table of keys that names it.";
                else if (boardOf(p.is).language != Language::MicroPython || p.get("language") > 0.5) cure = "The program only asks for others. Leave out its #define DECODE_... lines, or add the one for this language.";
                w.add(Finding::Warning, p.id, "The last message was " + u.refused + ", which the program of " + p.name + " does not take.", cure);
            } else if (!u.nameless.empty() && p.text.find("KEY") != std::string::npos) {
                w.add(Finding::Note, p.id, p.name + " heard the key " + u.nameless + ", and no table says which one that is.",
                      "So programs that wait for keys get none. A line such as " + u.nameless + " = \"KEY_1\" in a file tells it, which ir-keytable -w loads.");
            }
        }
    }
}

// What the computers say, and what they hear.
void talks(const Map& m, Writer& w) {
    const Live& l = m.l;
    auto        named = [&](int board, int pin) { return m.part(board).name + "." + boardOf(m.part(board).is).pins[static_cast<size_t>(pin)].name; };
    auto        speed = [](double baud) { return std::to_string(static_cast<int>(baud + 0.5)); };
    // Who speaks on these nets over a serial port, besides 'not_'? And how quickly?
    struct Voice {
        int    part = -1, pin = -1;
        double baud = 0.0;
    };
    auto voice = [&](const std::vector<int>& nets, int not_) {
        for (int here : nets)
            for (const Tap& t : m.on(here)) {
                const Part& q = m.part(t.part);
                if (t.part == not_) continue;
                if (q.is == Is::Gps && t.pin == q.kind().pin("TX")) {
                    static const double kBauds[] = {9600.0, 4800.0, 38400.0, 115200.0};
                    return Voice{t.part, t.pin, kBauds[std::clamp(static_cast<int>(q.get("baud")), 0, 3)]};
                }
                const Computer* c = l.computer(t.part);
                if (!c || !c->on()) continue;
                const int gpio = boardOf(q.is).pins[static_cast<size_t>(t.pin)].gpio;
                for (auto s = c->spoken().rbegin(); s != c->spoken().rend() && gpio >= 0; ++s)
                    if (s->bus == 'U' && !s->read && s->pin == gpio) return Voice{t.part, t.pin, static_cast<double>(s->address)};
            }
        return Voice{};
    };
    // Two that both lift the same wire and pull it down.
    auto drives = [&](const Tap& t) {
        const Part&     q = m.part(t.part);
        const Computer* c = l.computer(t.part);
        if (q.is == Is::Gps) return t.pin == q.kind().pin("TX") && dynamic_cast<const Listener*>(l.device(t.part))->ready();
        if (!c || !c->on() || boardOf(q.is).pins[static_cast<size_t>(t.pin)].foot != Foot::Gpio) return false;
        const PinLook::Mode mode = c->look(t.pin).mode;
        return mode == PinLook::Output || mode == PinLook::Wave || mode == PinLook::Pwm;
    };
    for (size_t net = 0; net < m.at.size(); ++net) {
        const Tap* first = nullptr;
        for (const Tap& t : m.on(static_cast<int>(net))) {
            if (!drives(t)) continue;
            if (!first) { first = &t; continue; }
            const auto serial = [&](const Tap& x) { return !l.computer(x.part) || l.computer(x.part)->look(x.pin).mode == PinLook::Wave; };
            const auto called = [&](const Tap& x) { return l.computer(x.part) ? named(x.part, x.pin) : m.part(x.part).name + ".TX"; };
            w.add(Finding::Problem, m.part(first->part).id, called(*first) + " and " + called(t) + " are joined, and both are outputs.",
                  serial(*first) || serial(t) ? "TX of each side has to lead to RX of the other one." : "When one is high and the other low, a large current flows from one to the other.");
            break;
        }
    }
    for (size_t k = 0; k < m.s.parts.size(); ++k) {
        const int       i = static_cast<int>(k);
        const Part&     p = m.part(i);
        const Computer* c = l.computer(i);
        if (!c || !c->on()) continue;
        const Board&                  b = boardOf(p.is);
        std::set<std::pair<int, int>> known;  // only the last word at each pin counts
        std::vector<int>              cards;  // (memory() knows better what is wrong with these)
        for (int part : l.partners(i))
            if (m.part(part).is == Is::SdCard) cards.push_back(m.net(part, m.part(part).kind().pin("SCK")));
        for (size_t q = c->spoken().size(); q-- > 0;) {
            const Spoken& s = c->spoken()[q];
            // (Only ones are the clocks that a memory card wants to have while nobody is meant.)
            if (s.bus == 'S' && !s.read && !s.who && !s.end && std::all_of(s.bytes.begin(), s.bytes.end(), [](char x) { return x == '\xff'; })) continue;
            if (s.bus == 'I' || !known.insert({s.bus * 2 + (s.read ? 1 : 0), s.pin}).second) continue;
            const int   pin  = m.pinOf(i, s.pin);
            std::string name = "GPIO " + std::to_string(s.pin);
            for (const HeaderPin& h : b.pins)
                if (h.gpio == s.pin) name = h.name;
            if (s.bus == 'S' && !s.read && !s.who) {
                bool here = false;  // somebody could listen
                for (int part : l.partners(i)) {
                    const Listener* chip = dynamic_cast<const Listener*>(l.device(part));
                    const int       clk  = m.part(part).kind().pin(m.part(part).is == Is::Tft || m.part(part).is == Is::SdCard ? "SCK" : "CLK");
                    CardLook        look;  // (without a card, or without a supply, it is clear what is missing)
                    here = here || (pin >= 0 && chip && chip->speaks() == 'S' && chip->ready() && (!lookAtCard(l.device(part), look) || look.in) && clk >= 0 && m.net(part, clk) == m.net(i, pin));
                }
                std::string chosen;
                for (const HeaderPin& h : b.pins)
                    if (h.gpio == s.address && s.address >= 0) chosen = h.name;
                if (s.end || pin < 0) w.add(Finding::Problem, p.id, p.name + " speaks SPI, but its clock, " + name + ", leads nowhere.", "CLK (or SCK) of the module has to be there.");
                else if (here && !(meantForCard(*c, s) && std::find(cards.begin(), cards.end(), m.net(i, pin)) != cards.end())) w.add(Finding::Problem, p.id, p.name + " speaks SPI, and nobody listens: no chip select is low.", chosen.empty() ? "CS of the module has to be low while the program sends. Does it lead to the right pin?" : "The program chooses with " + chosen + ": CS of the module has to lead there.");
            } else if (s.bus == 'L' && (s.end || pin < 0)) {
                w.add(Finding::Problem, p.id, p.name + " sends colours at " + name + ", where nothing is connected.", "DIN of the lights has to lead there.");
            } else if (s.bus == 'O' && s.read && s.end) {
                w.add(Finding::Problem, p.id, p.name + " asks at " + name + ", and nobody answers.", pin < 0 ? "Nothing is connected there: DATA or DQ of the sensor has to lead to it." : "Has the sensor its supply? Does DATA or DQ lead to this pin, and has the program the right kind of sensor?");
            } else if (s.bus == 'U' && !s.read && pin < 0) {
                if (s.pin == b.usbOut) continue;
                const bool own = isEsp(p.is) && (s.pin == 25 || s.pin == 27);  // (as the makers of its software chose them)
                w.add(Finding::Problem, p.id, p.name + " speaks at " + name + " with " + speed(s.address) + " bits a second, and nothing is connected there.",
                      own ? "Without pins of its own, Serial2.begin() takes 25 (TX) and 4 (RX), and Serial1.begin() 27 and 26. Name yours: Serial2.begin(9600, SERIAL_8N1, 16, 17) with RX first." : "RX of the other side has to lead there.");
            } else if (s.bus == 'U' && pin >= 0) {
                const Voice v = voice(m.reach(m.net(i, pin)), i);
                if (s.read && v.part >= 0 && std::fabs(v.baud / std::max(1, s.address) - 1.0) > 0.03)
                    w.add(Finding::Problem, p.id, p.name + " listens at " + name + " with " + speed(s.address) + " bits a second, and " + m.part(v.part).name + " speaks with " + speed(v.baud) + ".", "What arrives is rubbish: both sides need the same speed.");
                else if (s.read && s.end) w.add(Finding::Warning, p.id, "What " + p.name + " hears at " + name + " is broken.", "Both sides need the same speed, the same number of bits, and a common ground.");
            }
        }
        // An Uno and a Nano have a single serial port, and it is also the way to the computer's screen.
        if (b.usbIn < 0 || p.text.find("Serial.") == std::string::npos) continue;
        for (int gpio : {0, 1}) {
            const int pin = m.pinOf(i, gpio);
            if (pin < 0) continue;
            int  other = -1;
            bool meant = false;
            for (int here : m.reach(m.net(i, pin)))
                for (const Tap& t : m.on(here)) {
                    if (t.part == i) continue;
                    if (isBoard(m.part(t.part).is) || m.part(t.part).is == Is::Gps) meant = true;
                    else if (other < 0 || m.part(other).is == Is::Resistor) other = t.part;
                }
            if (meant || other < 0) continue;
            w.add(Finding::Warning, p.id, named(i, pin) + " belongs to Serial, and " + m.part(other).name + " is there, too.", "What the program prints goes out at pin 1, and pin 0 listens. Take another pin, or do without Serial.");
            break;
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
bool room(const Sheet& s, const Part& p, int onWire, double names = 0.0) {  // names: and so much beside it for its name and value
    Rect a = s.box(p);
    for (const Pin& k : p.kind().pins) {
        const Spot at = p.place(k.x, k.y);
        a.take(at.x, at.y);
    }
    const double x = 0.9 + (p.turn & 1 ? names : 0.0), y = 0.9 + (p.turn & 1 ? 0.0 : names);
    const Rect   wide{a.x0 - x, a.y0 - y, a.x1 + x, a.y1 + y};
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
        for (size_t step = 0; step + 1 < 2 * pts.size() - 1; ++step) {  // along it twice: the second time without room for its name
            const size_t q = step % (pts.size() - 1);
            const Spot   a = pts[q], b = pts[q + 1];
            const int    far = std::abs(b.x - a.x) + std::abs(b.y - a.y), dx = (b.x > a.x) - (b.x < a.x), dy = (b.y > a.y) - (b.y < a.y);
            for (int g = 2; g + 2 <= far; ++g) {
                Part p = resistor(value);
                p.at   = {a.x + dx * g, a.y + dy * g};
                p.turn = dx > 0 ? 0 : dx < 0 ? 2 : dy > 0 ? 1 : 3;
                if (!room(s, p, w.id, step == q ? 1.0 : 0.0)) continue;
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

// A camera whose ribbon leads to this connector: below it if there is room, else somewhere near.
bool camera(Sheet& s, Spot at, double kind) {
    std::vector<int> ids;
    for (const Part& o : s.parts) ids.push_back(o.id);
    const std::vector<int> want  = groups(s, ids);
    int                    tried = 0;
    Part                   p     = makePart(Is::Camera);
    p.put("camera", kind);
    for (const Spot& c : around({at.x - p.kind().pins[0].x, at.y + 4 - p.kind().pins[0].y}, 45)) {
        p.at = c;
        if (!room(s, p, 0)) continue;
        if (++tried > 40) return false;
        Sheet t = s;
        t.add(p), t.tidy();
        if (!lead(t, p.pin(0), at) || groups(t, ids) != want) continue;
        s = std::move(t);
        return true;
    }
    return false;
}

// A Wi-Fi router beside this part: above it if there is room, else somewhere near.
bool router(Sheet& s, const Part& by, const std::string& words) {
    Part       p = makePart(Is::Router);
    if (!words.empty()) p.text = words;
    const Rect b = s.box(by);
    for (const Spot& c : around({static_cast<int>(std::lround(0.5 * (b.x0 + b.x1))), static_cast<int>(std::lround(b.y0)) - 8}, 60)) {
        p.at = c;
        if (!room(s, p, 0)) continue;
        s.add(p), s.tidy();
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
    cameras(m, w);
    buses(m, w);
    if (l.error().empty() || l.time() > 0.0) modules(m, w), letters(m, w), controls(m, w), rays(m, w), talks(m, w), radios(m, w);
    std::stable_sort(w.all.begin(), w.all.end(), [](const Finding& a, const Finding& b) { return a.level > b.level; });
    return std::move(w.all);
}

bool mend(Sheet& s, const Finding& f, std::string& error) {
    error.clear();
    const int i = s.part(f.part);
    if (i < 0) return error = "The part is no longer there.", false;
    Part&      p     = s.parts[static_cast<size_t>(i)];
    const auto count = static_cast<int>(p.kind().pins.size());
    if (f.pin >= count || (f.fix != Finding::Ribbon && f.pin2 >= count)) return error = "The part has changed.", false;  // a ribbon's second end is another part's
    bool done = false;
    switch (f.fix) {
        case Finding::Series: done = f.pin >= 0 && series(s, f.part, f.pin, f.value); break;
        case Finding::Each: {
            Sheet              t = s;
            std::istringstream all(f.key);
            done = !f.key.empty();
            for (std::string one; done && all >> one;) {
                const size_t eq = one.find('=');
                done            = eq != std::string::npos && series(t, f.part, p.kind().pin(one.substr(0, eq).c_str()), std::atof(one.c_str() + eq + 1));
            }
            if (done) s = std::move(t);
            break;
        }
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
        case Finding::Camera: done = f.pin >= 0 && camera(s, p.pin(f.pin), f.value); break;
        case Finding::Router: done = router(s, p, f.key); break;
        case Finding::Text: {
            const int o = f.other ? s.part(f.other) : i;
            done        = o >= 0;
            if (done) s.parts[static_cast<size_t>(o)].text = f.key;
            break;
        }
        case Finding::Ribbon: {
            const int o = s.part(f.other);
            done        = f.pin >= 0 && o >= 0 && f.pin2 >= 0 && f.pin2 < static_cast<int>(s.parts[static_cast<size_t>(o)].kind().pins.size()) && lead(s, p.pin(f.pin), s.parts[static_cast<size_t>(o)].pin(f.pin2));
            if (done && f.value >= 0.0) s.parts[static_cast<size_t>(i)].put("camera", f.value);  // (the kind that fits there)
            break;
        }
        default: error = "There is nothing to be done on the sheet."; return false;
    }
    if (!done) error = "There is no room for it beside " + s.parts[static_cast<size_t>(i)].name + ". Make some, then try again.";
    return done;
}

}  // namespace ckt
