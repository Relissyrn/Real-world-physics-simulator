// =============================================================================
//  circuit/gadgets.cpp  -  what the programs' libraries do with the pins
// =============================================================================
//  gpiozero and RPi.GPIO of the Raspberry Pi, MicroPython's machine, and
//  Arduino's functions. Nothing here is a short cut past the circuit: an LED is lit
//  by a current out of a pin, a button is a level at an input, an analogue value
//  comes over the four wires of an SPI bus, clock by clock.
//
//  A function that has to look at the circuit, or that takes several steps, says
//  Again and is called once more when the circuit has got there; Fiber::stage and
//  Fiber::since tell it where it was.
// =============================================================================
#include "buses.hpp"
#include "linux.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace ckt {
namespace {

constexpr double kLibrary = 2e-5;    // s that a call of gpiozero takes: it is written in Python itself
constexpr double kSound   = 343.26;  // m/s, as gpiozero reckons

const std::string& text(const Value& v) { return static_cast<Str*>(v.o)->s; }
bool         isText(const Value* v) { return v && v->is(Sort::Str); }
bool         given(const Value* v) { return v && !v->isNone() && !v->nothing(); }
bool         isCall(const Value* v) { return v && (v->is(Sort::Func) || v->is(Sort::Native) || v->is(Sort::Bound)); }
Gadget&      mine(const Call& c) { return *static_cast<Gadget*>(c.self.o); }
Gadget*      fresh(Call& c, Thing t, const char* name) {
    Gadget* g = c.m.make<Gadget>(t, name);
    c.out     = Value::of(static_cast<Object*>(g));
    return g;
}
std::string pinName(const Machine& m, int gpio) {
    return (m.language == Language::Python ? "GPIO" : m.language == Language::MicroPython ? "GP" : "pin ") + std::to_string(gpio);
}
void put(Machine& m, int gpio, bool high, double at) {
    if (gpio >= 0 && m.pins.output(gpio, high, at)) m.acted(at);
}
void listen(Machine& m, int gpio, PinHost::Pull pull, double at) {
    if (m.pins.input(gpio, pull, at)) m.acted(at);
}

// Sends bytes over an SPI bus and receives as many: clock, out (MOSI), in (MISO), select. Every edge is one on a real pin.
// The answer's bits are in f.bits when it is Done.
Did transfer(Machine& m, Fiber& f, const int* p, const std::vector<int>& bytes, double period) {
    const int bits  = 8 * static_cast<int>(bytes.size());
    auto      bitOf = [&](int k) { return k < bits && ((bytes[static_cast<size_t>(k / 8)] >> (7 - k % 8)) & 1); };
    if (f.stage == 0) {
        f.bits.clear();
        put(m, p[3], false, f.clock);
        put(m, p[1], bitOf(0), f.clock);
    } else if ((f.stage - 1) / 2 >= bits) {
        put(m, p[3], true, f.clock);
        f.stage = 0;
        return Did::Done;
    } else if (f.stage % 2 == 1) {  // the clock rises: both sides read
        if (m.pins.seen() < f.clock) return Did::Again;
        f.bits.push_back(m.pins.level(p[2], f.clock) ? 1 : 0);
        put(m, p[0], true, f.clock);
    } else {  // it falls: both sides put out their next bit
        put(m, p[0], false, f.clock);
        put(m, p[1], bitOf(f.stage / 2), f.clock);
    }
    f.clock += 0.5 * period;
    ++f.stage;
    return Did::Again;
}
int byteOf(const Fiber& f, int k) {
    int b = 0;
    for (int i = 0; i < 8; ++i) b = b << 1 | (8 * k + i < static_cast<int>(f.bits.size()) ? f.bits[static_cast<size_t>(8 * k + i)] : 0);
    return b;
}

// ---- gpiozero ---------------------------------------------------------------------------------------------------------------------
// 17, "GPIO17", "BCM17", "BOARD11" or "J8:11"; false: there is none, and the exception is on its way.
bool pinIn(Call& c, const Value* v, int& gpio) {
    gpio = -1;
    if (!given(v)) return c.raise("GPIOPinMissing", "a pin is missing"), false;
    std::string said = c.m.show(*v);
    if (v->whole()) gpio = static_cast<int>(v->i);
    else if (isText(v)) {
        std::string s = text(*v);
        bool        place = false;
        for (const char* k : {"BOARD", "J8:"})
            if (s.compare(0, std::strlen(k), k) == 0) s.erase(0, std::strlen(k)), place = true;
        for (const char* k : {"GPIO", "BCM", "GP"})
            if (s.compare(0, std::strlen(k), k) == 0) s.erase(0, std::strlen(k));
        const bool digits = !s.empty() && s.find_first_not_of("0123456789") == std::string::npos;
        gpio = digits ? (place ? c.m.pins.physical(std::atoi(s.c_str())) : std::atoi(s.c_str())) : c.m.pins.named(s);
    }
    if (gpio >= 0 && c.m.pins.exists(gpio)) return true;
    return c.raise("PinInvalidPin", said + " is not a GPIO pin of this computer"), false;
}
// Another program of the same computer has this pin: the system gives it to nobody else. (lgpio, which is below gpiozero and RPi.GPIO, says it so.)
bool taken(Call& c, int gpio) { return c.m.system && c.m.system->holder(gpio, &c.m) != 0 && (c.raise("lgpio.error", "'GPIO busy'"), true); }
bool claim(Call& c, int gpio, const char* name, bool shared = false) {
    for (const auto& [p, what] : c.m.claimed)
        if (p == gpio && !(shared && what == name)) return c.raise("GPIOPinInUse", "pin " + pinName(c.m, gpio) + " is already in use by the " + what), false;
    if (taken(c, gpio)) return false;
    c.m.claimed.emplace_back(gpio, name);
    return true;
}
void unclaim(Machine& m, Gadget& g, double at) {
    m.stopJobs(&g);
    for (int& p : g.pins) {
        if (p < 0) continue;
        const auto it = std::find_if(m.claimed.begin(), m.claimed.end(), [p](const auto& k) { return k.first == p; });
        if (it != m.claimed.end()) m.claimed.erase(it);
        if (std::none_of(m.claimed.begin(), m.claimed.end(), [p](const auto& k) { return k.first == p; })) {
            m.stopWatches(p);
            if (m.pins.release(p, at)) m.acted(at);
        }
        p = -1;
    }
}

// Outputs: num[0..2] are the values of up to three pins (0 to 1), num[4] the frequency; flag[0]: a high pin is "on",
// flag[1]: with PWM.
// The parts of a motor, forward_device, backward_device and enable_device, are devices of their own as soon as somebody asks for them.
Gadget* piece(const Gadget& g, int k) {
    if (g.thing != Thing::Motor || g.call[2].nothing()) return nullptr;
    return static_cast<Gadget*>(static_cast<List*>(g.call[2].o)->v[static_cast<size_t>(k)].o);
}
double turning(const Gadget& g, int k) { return piece(g, k) ? piece(g, k)->num[0] : g.num[k]; }  // one way, and the other way
void   set(Machine& m, Gadget& g, int k, double value, double at) {
    g.num[k] = value;
    if (Gadget* d = piece(g, k)) return set(m, *d, 0, value, at);
    if (g.pins[k] < 0) return;
    const double duty = g.flag[0] ? value : 1.0 - value;
    if (g.flag[1] ? m.pins.pwm(g.pins[k], g.num[4], duty, at) : m.pins.output(g.pins[k], duty > 0.5, at)) m.acted(at);
}
int  channels(const Gadget& g) { return g.thing == Thing::Rgb ? 3 : 1; }
void setAll(Machine& m, Gadget& g, double share, double at) {
    for (int k = 0; k < channels(g); ++k) set(m, g, k, share, at);
}
bool shareIn(Call& c, const Value* v, double& x) {
    if (!v || !v->number() || v->real() < 0.0 || v->real() > 1.0) return c.raise("OutputDeviceBadValue", "the value must be from 0 to 1"), false;
    x = v->real();
    return true;
}
Did zOutput(Call& c, Thing t, const char* name) {
    int gpio;
    if (!pinIn(c, c.get(0, "pin"), gpio) || !claim(c, gpio, name)) return Did::Raise;
    if (!c.m.pins.canOutput(gpio)) return c.raise("PinInvalidPin", pinName(c.m, gpio) + " cannot be an output");
    c.f.clock += kLibrary;
    Gadget* g  = fresh(c, t, name);
    g->pins[0] = gpio;
    g->flag[0] = c.yes(1, "active_high", true);
    g->flag[1] = t == Thing::Pwm;
    g->num[4]  = c.num(3, "frequency", 100.0);
    if (g->flag[1] && !(g->num[4] > 0.0)) return c.raise("ValueError", "the frequency must be above 0");
    set(c.m, *g, 0, std::clamp(c.num(2, "initial_value", 0.0), 0.0, 1.0), c.f.clock);
    return Did::Done;
}
Did zOn(Call& c) { return c.f.clock += kLibrary, c.m.stopJobs(&mine(c)), setAll(c.m, mine(c), 1.0, c.f.clock), c.nothing(); }
Did zOff(Call& c) { return c.f.clock += kLibrary, c.m.stopJobs(&mine(c)), setAll(c.m, mine(c), 0.0, c.f.clock), c.nothing(); }
Did zToggle(Call& c) {
    Gadget& g = mine(c);
    c.f.clock += kLibrary;
    c.m.stopJobs(&g);
    for (int k = 0; k < channels(g); ++k) set(c.m, g, k, 1.0 - g.num[k], c.f.clock);
    return c.nothing();
}
bool fed(const Gadget& g) { return g.thing == Thing::Output || g.thing == Thing::Pwm || g.thing == Thing::Rgb || g.thing == Thing::Motor || g.thing == Thing::Servo; }  // it can have a source
Did  zClose(Call& c) {
    if (fed(mine(c))) mine(c).call[0] = Value();
    for (int k = 0; k < 3 && piece(mine(c), k); ++k) piece(mine(c), k)->pins[0] = -1;
    return c.f.clock += kLibrary, unclaim(c.m, mine(c), c.f.clock), c.nothing();
}
Did zEnter(Call& c) { return c.give(c.self); }
// Three numbers from 0 to 1: what an RGBLED is to shine with. Without PWM each of them is 0 or 1.
bool colourIn(Call& c, const Value& v, bool pwm, double* rgb) {
    std::vector<Value> x;
    if (isText(&v)) return c.raise("ValueError", "a colour needs three values: (red, green, blue). One with a name: from colorzero import Color, then Color(\"" + text(v) + "\")"), false;
    if (!c.m.iterate(v, x)) return false;
    if (x.size() != 3) return c.raise("ValueError", "a colour needs three values: (red, green, blue)"), false;
    for (size_t k = 0; k < 3; ++k) {
        if (Value said; x[k].is(Sort::Instance) && c.m.asks(x[k], "__float__", {}, said)) x[k] = said;  // (colorzero's Red(0.5))
        if (!shareIn(c, &x[k], rgb[k])) return false;
        if (!pwm && rgb[k] > 0.0 && rgb[k] < 1.0) return c.raise("OutputDeviceBadValue", "without PWM (pwm=False) each part of a colour must be 0 or 1"), false;
    }
    return true;
}
// An LED that blinks or fades: how far it is on its way from off to on. An RGBLED goes from one colour to another: call[2].
void shine(Machine& m, Gadget& g, double share, double at) {
    if (g.thing != Thing::Rgb || g.call[2].nothing()) return setAll(m, g, share, at);
    const std::vector<Value>& two = static_cast<List*>(g.call[2].o)->v;
    for (size_t k = 0; k < 3; ++k) set(m, g, static_cast<int>(k), two[3 + k].real() + (two[k].real() - two[3 + k].real()) * share, at);
}
// blink and pulse go on in the background, unless background=False.
Did blink(Call& c, bool pulse) {
    Gadget& g = mine(c);
    if (c.f.stage == 0) {
        const bool three = g.thing == Thing::Rgb, faded = pulse || three || g.flag[1];
        int        next  = faded && !pulse ? 4 : 2;  // the first argument after the times
        Job        j;
        j.gadget = c.self;
        if (pulse) j.part[0] = c.num(0, "fade_in_time", 1.0), j.part[2] = c.num(1, "fade_out_time", 1.0);
        else {
            j.part[1] = c.num(0, "on_time", 1.0), j.part[3] = c.num(1, "off_time", 1.0);
            if (faded) j.part[0] = c.num(2, "fade_in_time", 0.0), j.part[2] = c.num(3, "fade_out_time", 0.0);
        }
        for (double p : j.part)
            if (!(p >= 0.0)) return c.raise("ValueError", "a time cannot be negative");
        if (three && !g.flag[1] && j.part[0] + j.part[2] > 0.0) return c.raise("ValueError", "without PWM (pwm=False) it cannot fade: fade_in_time and fade_out_time must be 0");
        if (j.part[0] + j.part[1] + j.part[2] + j.part[3] < 1e-4) return c.raise("ValueError", "it cannot blink that fast");
        if (three) {
            double             two[2][3] = {{1.0, 1.0, 1.0}, {0.0, 0.0, 0.0}};
            std::vector<Value> both;
            for (int k = 0; k < 2; ++k)
                if (const Value* v = c.get(next + k, k ? "off_color" : "on_color"); given(v) && !colourIn(c, *v, g.flag[1], two[k])) return Did::Raise;
            for (const auto& row : two)
                for (double x : row) both.push_back(Value::of(x));
            g.call[2] = c.m.list(both, Sort::Tuple);
            next += 2;
        }
        const Value* n = c.get(next, "n");
        c.f.clock += kLibrary;
        j.when = c.f.clock;
        j.left = given(n) ? static_cast<int>(n->real()) : -1;
        c.m.stopJobs(&g);
        if (j.left != 0) c.m.addJob(j);
        if (c.yes(next + 1, "background", true)) return c.nothing();
        c.f.stage = 1;
    }
    if (c.m.hasJob(&g)) return parks(c.f, kForever), Did::Again;
    c.f.stage = 0;
    return c.nothing();
}
Did zBlink(Call& c) { return blink(c, false); }
Did zPulse(Call& c) { return blink(c, true); }

Did zRgb(Call& c) {
    int                      gpio[3];
    static const char* const kNames[] = {"red", "green", "blue"};
    for (int k = 0; k < 3; ++k)
        if (!given(c.get(k, kNames[k]))) return c.raise("GPIOPinMissing", "an RGBLED needs three pins: red, green and blue");
    for (int k = 0; k < 3; ++k)
        if (!pinIn(c, c.get(k, kNames[k]), gpio[k]) || !claim(c, gpio[k], "RGBLED")) return Did::Raise;
    double       start[3] = {};
    const Value* v        = c.get(4, "initial_value");
    const bool   high = c.yes(3, "active_high", true), pwm = c.yes(5, "pwm", true);
    if (given(v) && !colourIn(c, *v, pwm, start)) return Did::Raise;
    c.f.clock += kLibrary;
    Gadget* g  = fresh(c, Thing::Rgb, "RGBLED");
    g->flag[0] = high, g->flag[1] = pwm, g->num[4] = 100.0;
    for (int k = 0; k < 3; ++k) g->pins[k] = gpio[k], set(c.m, *g, k, start[k], c.f.clock);
    return Did::Done;
}

// "A4", "C#5", 440 → Hz
bool toneIn(Call& c, const Value* v, double& hertz) {
    if (v && v->number()) return hertz = v->real(), true;
    if (isText(v) && text(*v).size() >= 2) {
        static const int   kHalf[] = {9, 11, 0, 2, 4, 5, 7};  // A B C D E F G: half tones above C
        const std::string& s       = text(*v);
        const int          sign    = s[1] == '#' || s[1] == 's' ? 1 : s[1] == 'b' ? -1 : 0;
        const std::string  octave  = s.substr(sign ? 2 : 1);
        if (s[0] >= 'A' && s[0] <= 'G' && octave.size() == 1 && octave[0] >= '0' && octave[0] <= '9') {
            const int midi = 12 * (octave[0] - '0' + 1) + kHalf[s[0] - 'A'] + sign;
            hertz          = 440.0 * std::pow(2.0, (midi - 69) / 12.0);
            return true;
        }
    }
    return c.raise("ValueError", "a tone is a frequency in Hz or a note like \"A4\""), false;
}
Did zTone(Call& c) {
    double h;
    return toneIn(c, c.get(0, "value"), h) ? c.give(Value::of(h)) : Did::Raise;
}
Did zTonal(Call& c) {
    int gpio;
    if (!pinIn(c, c.get(0, "pin"), gpio) || !claim(c, gpio, "TonalBuzzer")) return Did::Raise;
    c.f.clock += kLibrary;
    const double octaves = c.num(3, "octaves", 1.0);
    Gadget*      g       = fresh(c, Thing::Tonal, "TonalBuzzer");
    g->pins[0] = gpio, g->num[1] = std::max(1.0, octaves);
    put(c.m, gpio, false, c.f.clock);
    return Did::Done;
}
Did zPlay(Call& c) {
    Gadget& g = mine(c);
    double  h;
    c.f.clock += kLibrary;
    if (c.n > 0 && !given(&c.pos[0])) h = 0.0;
    else if (!toneIn(c, c.get(0, "tone"), h)) return Did::Raise;
    const double most = std::pow(2.0, g.num[1]) * 1.001;
    if (h != 0.0 && (h > 440.0 * most || h < 440.0 / most)) {
        char b[160];
        std::snprintf(b, sizeof b, "%.0f Hz is out of this buzzer's range, %.0f to %.0f Hz (octaves=2 gives it more)", h, 440.0 / most * 1.001, 440.0 * most / 1.001);
        return c.raise("ValueError", b);
    }
    g.num[0] = h;
    if (h > 0.0 ? c.m.pins.pwm(g.pins[0], h, 0.5, c.f.clock) : c.m.pins.output(g.pins[0], false, c.f.clock)) c.m.acted(c.f.clock);
    return c.nothing();
}
Did zHush(Call& c) { return c.f.clock += kLibrary, mine(c).num[0] = 0.0, put(c.m, mine(c).pins[0], false, c.f.clock), c.nothing(); }

// Inputs: flag[0]: the level that counts as active, flag[1]: hold_repeat, flag[2]: is held; num[0]: s without a second
// change, num[1]: s until it counts as held; call[0..2]: when it becomes active, inactive, held.
Did zInput(Call& c, Thing t, const char* name) {
    int gpio;
    if (!pinIn(c, c.get(0, "pin"), gpio) || !claim(c, gpio, name)) return Did::Raise;
    const bool   button = t == Thing::Button;
    const Value *up = c.get(1, "pull_up"), *active = c.get(2, "active_state");
    const bool   floats = up && up->isNone(), pulled = up ? c.m.truth(*up) : button;
    if (floats && !given(active)) return c.raise("PinInvalidState", "without a pull resistor (pull_up=None) active_state must be given");
    c.f.clock += kLibrary;
    const double bounce = c.num(button ? 3 : 3, "bounce_time", 0.0), hold = c.num(4, "hold_time", 1.0);
    const bool   high = floats ? c.m.truth(*active) : !pulled, repeat = c.yes(5, "hold_repeat", false);
    Gadget*      g    = fresh(c, Thing::Button, name);
    g->pins[0] = gpio, g->flag[0] = high, g->flag[1] = repeat, g->num[0] = bounce, g->num[1] = hold;
    listen(c.m, gpio, floats ? PinHost::None : pulled ? PinHost::Up : PinHost::Down, c.f.clock);
    return Did::Done;
}
template <bool Active>
Did zWait(Call& c) {
    const Gadget& g    = mine(c);
    const double  most = c.num(0, "timeout", kForever);
    if (c.f.stage == 0) c.f.stage = 1, c.f.since = c.f.clock;
    const int r = comes(c.m, c.f, g.pins[0], g.flag[0] == Active, c.f.since + most);
    if (r == 0) return Did::Again;
    c.f.stage = 0;
    c.f.clock += kLibrary;
    return c.give(Value::of(r > 0));
}
void watchButton(Machine& m, Gadget& g) {
    m.stopWatches(g.pins[0]);
    if (!given(&g.call[0]) && !given(&g.call[1]) && !given(&g.call[2])) return;
    Watch w;
    w.gpio = g.pins[0], w.rising = w.falling = true, w.quiet = g.num[0];
    w.owner = Value::of(static_cast<Object*>(&g));
    m.addWatch(w);
}

Did zMotor(Call& c) {
    int ahead, back, enable = -1;
    if (!pinIn(c, c.get(0, "forward"), ahead) || !pinIn(c, c.get(1, "backward"), back) || !claim(c, ahead, "Motor") || !claim(c, back, "Motor")) return Did::Raise;
    if (given(c.get(2, "enable")) && (!pinIn(c, c.get(2, "enable"), enable) || !claim(c, enable, "Motor"))) return Did::Raise;
    c.f.clock += kLibrary;
    const bool pwm = c.yes(3, "pwm", true);
    Gadget*    g   = fresh(c, Thing::Motor, "Motor");
    g->pins[0] = ahead, g->pins[1] = back, g->pins[2] = enable;
    g->flag[0] = true, g->flag[1] = pwm, g->num[4] = 100.0;
    set(c.m, *g, 0, 0.0, c.f.clock), set(c.m, *g, 1, 0.0, c.f.clock);
    put(c.m, enable, true, c.f.clock);
    return Did::Done;
}
void drive(Machine& m, Gadget& g, double speed, double at) {
    const int on = speed >= 0.0 ? 0 : 1;
    set(m, g, 1 - on, 0.0, at);
    set(m, g, on, std::fabs(speed), at);
}
template <int Way>
Did zDrive(Call& c) {
    double speed = 1.0;
    if (given(c.get(0, "speed")) && !shareIn(c, c.get(0, "speed"), speed)) return Did::Raise;
    c.f.clock += kLibrary;
    Gadget& g = mine(c);
    if (!g.flag[1]) speed = speed > 0.0 ? 1.0 : 0.0;
    drive(c.m, g, Way == 0 ? 0.0 : Way == 2 ? turning(g, 1) - turning(g, 0) : Way * speed, c.f.clock);
    return c.nothing();
}

// Servos: num[0]: -1 to 1 (NaN: no pulses), num[1], [2]: the pulse's length at both ends, num[3]: from pulse to pulse (s),
// num[4], [5]: the angles at both ends.
void turn(Machine& m, Gadget& g, double value, double at) {
    g.num[0] = value;
    const bool heard = std::isnan(value) ? m.pins.output(g.pins[0], false, at)
                                         : m.pins.pwm(g.pins[0], 1.0 / g.num[3], (g.num[1] + 0.5 * (value + 1.0) * (g.num[2] - g.num[1])) / g.num[3], at);
    if (heard) m.acted(at);
}
Did servo(Call& c, bool angular) {
    int         gpio;
    const char* name = angular ? "AngularServo" : "Servo";
    if (!pinIn(c, c.get(0, "pin"), gpio) || !claim(c, gpio, name)) return Did::Raise;
    const int    k     = angular ? 4 : 2;
    const double first = angular ? c.num(2, "min_angle", -90.0) : -1.0, last = angular ? c.num(3, "max_angle", 90.0) : 1.0;
    const Value* v     = c.get(1, angular ? "initial_angle" : "initial_value");
    const double least = c.num(k, "min_pulse_width", 1e-3), most = c.num(k + 1, "max_pulse_width", 2e-3), frame = c.num(k + 2, "frame_width", 20e-3);
    if (!(least < most) || !(most < frame)) return c.raise("ValueError", "min_pulse_width must be less than max_pulse_width, and that less than frame_width");
    const double at = v && v->isNone() ? std::nan("") : 2.0 * ((v && v->number() ? v->real() : 0.0) - first) / (last - first) - 1.0;
    if (at < -1.0 || at > 1.0) return c.raise("OutputDeviceBadValue", "the servo cannot turn there");
    c.f.clock += kLibrary;
    Gadget* g  = fresh(c, Thing::Servo, name);
    g->pins[0] = gpio, g->num[1] = least, g->num[2] = most, g->num[3] = frame, g->num[4] = first, g->num[5] = last;
    turn(c.m, *g, at, c.f.clock);
    return Did::Done;
}
template <int Where>
Did zTurn(Call& c) { return c.f.clock += kLibrary, turn(c.m, mine(c), Where == 9 ? std::nan("") : Where, c.f.clock), c.nothing(); }

// pins: clock, MOSI, MISO, select; num[0]: the channel, num[1]: volts at full scale, num[2]: ... of a pair
Did zAdc(Call& c, const char* name, int most) {
    int          p[4]   = {11, 10, 9, c.whole(-1, "device", 0) == 1 ? 7 : 8};
    const char*  own[4] = {"clock_pin", "mosi_pin", "miso_pin", "select_pin"};
    const double ch     = c.num(0, "channel", 0.0), volts = c.num(-1, "max_voltage", 3.3);
    if (ch < 0.0 || ch >= most) return c.raise("ValueError", "there is no channel " + std::to_string(static_cast<int>(ch)) + " (0 to " + std::to_string(most - 1) + ")");
    for (int k = 0; k < 4; ++k) {
        if (const Value* v = c.get(-1, own[k]))
            if (!pinIn(c, v, p[k])) return Did::Raise;
        if (!claim(c, p[k], "SPI bus", true)) return Did::Raise;
    }
    c.f.clock += kLibrary;
    Gadget* g = fresh(c, Thing::Adc, name);
    std::copy(p, p + 4, g->pins);
    g->num[0] = ch, g->num[1] = volts;
    g->flag[0] = c.yes(-1, "differential", false);
    put(c.m, p[0], false, c.f.clock), put(c.m, p[1], false, c.f.clock), put(c.m, p[3], true, c.f.clock);
    listen(c.m, p[2], PinHost::None, c.f.clock);
    return Did::Done;
}
Did measure(Machine& m, Fiber& f, Gadget& g, int& raw) {
    const std::vector<int> ask = {1, ((g.flag[0] ? 0 : 8) + static_cast<int>(g.num[0])) << 4, 0};
    const Did              d   = transfer(m, f, g.pins, ask, 2e-6);
    if (d == Did::Done) raw = (byteOf(f, 1) & 3) << 8 | byteOf(f, 2), f.clock += kLibrary;
    return d;
}

// pins: echo, trigger; num[0]: m at most, num[1]: threshold, num[2]: when it was last asked
Did zDistance(Call& c) {
    int echo, trigger;
    if (!pinIn(c, c.get(0, "echo"), echo) || !pinIn(c, c.get(1, "trigger"), trigger) || !claim(c, echo, "DistanceSensor") || !claim(c, trigger, "DistanceSensor")) return Did::Raise;
    c.f.clock += kLibrary;
    const double most = c.num(-1, "max_distance", 1.0), near = c.num(-1, "threshold_distance", 0.3);
    if (!(most > 0.0)) return c.raise("ValueError", "max_distance must be above 0");
    Gadget* g  = fresh(c, Thing::Distance, "DistanceSensor");
    g->pins[0] = echo, g->pins[1] = trigger, g->num[0] = most, g->num[1] = near, g->num[2] = c.f.clock;
    put(c.m, trigger, false, c.f.clock);
    listen(c.m, echo, PinHost::None, c.f.clock);
    return Did::Done;
}
Did echo(Machine& m, Fiber& f, Gadget& g, double& metres) {
    if (f.stage == 0) {  // not before the last one's echoes are gone; then 10 us of trigger
        if (!waits(m, f, g.num[2] + 0.06)) return Did::Again;
        g.num[2] = f.clock;
        put(m, g.pins[1], true, f.clock);
        f.clock += 1e-5, f.stage = 1;
        return Did::Again;
    }
    if (f.stage == 1) {
        put(m, g.pins[1], false, f.clock);
        f.clock += 1e-6, f.stage = 2, f.since = f.clock;
        return Did::Again;
    }
    const int r = comes(m, f, g.pins[0], f.stage == 2, f.since + 0.1);
    if (r == 0) return Did::Again;
    if (r > 0 && f.stage == 2) {
        f.stage = 3, f.since = f.clock;
        return Did::Again;
    }
    metres  = r < 0 ? g.num[0] : std::min(g.num[0], 0.5 * kSound * (f.clock - f.since));
    f.stage = 0;
    f.clock += kLibrary;
    return Did::Done;
}

// A capacitor is charged through the photoresistor: how long that takes tells how bright it is. num[0]: s at most
Did zLight(Call& c) {
    int gpio;
    if (!pinIn(c, c.get(0, "pin"), gpio) || !claim(c, gpio, "LightSensor")) return Did::Raise;
    const double most = c.num(2, "charge_time_limit", 0.01);
    Gadget*      g    = fresh(c, Thing::Input, "LightSensor");
    g->pins[0] = gpio, g->num[0] = std::max(1e-5, most);
    return Did::Done;
}
Did light(Machine& m, Fiber& f, Gadget& g, double& value) {
    if (f.stage == 0) {
        put(m, g.pins[0], false, f.clock);
        f.clock += g.num[0], f.stage = 1;
        return Did::Again;
    }
    if (f.stage == 1) {
        listen(m, g.pins[0], PinHost::None, f.clock);
        f.since = f.clock, f.clock += 1e-7, f.stage = 2;
        return Did::Again;
    }
    const int r = comes(m, f, g.pins[0], true, f.since + g.num[0]);
    if (r == 0) return Did::Again;
    value   = r < 0 ? 0.0 : std::clamp(1.0 - (f.clock - f.since) / g.num[0], 0.0, 1.0);
    f.stage = 0;
    return Did::Done;
}

const std::vector<Entry> kGpiozero = {
    {"LED", [](Call& c) { return zOutput(c, Thing::Output, "LED"); }, 0, 0},
    {"Buzzer", [](Call& c) { return zOutput(c, Thing::Output, "Buzzer"); }, 0, 0},
    {"OutputDevice", [](Call& c) { return zOutput(c, Thing::Output, "OutputDevice"); }, 0, 0},
    {"DigitalOutputDevice", [](Call& c) { return zOutput(c, Thing::Output, "DigitalOutputDevice"); }, 0, 0},
    {"PWMLED", [](Call& c) { return zOutput(c, Thing::Pwm, "PWMLED"); }, 0, 0},
    {"PWMOutputDevice", [](Call& c) { return zOutput(c, Thing::Pwm, "PWMOutputDevice"); }, 0, 0},
    {"RGBLED", zRgb, 0, 0},
    {"TonalBuzzer", zTonal, 0, 0},
    {"Tone", zTone, 0, 0},
    {"Button", [](Call& c) { return zInput(c, Thing::Button, "Button"); }, 0, 0},
    {"InputDevice", [](Call& c) { return zInput(c, Thing::Input, "InputDevice"); }, 0, 0},
    {"DigitalInputDevice", [](Call& c) { return zInput(c, Thing::Input, "DigitalInputDevice"); }, 0, 0},
    {"MotionSensor", [](Call& c) { return zInput(c, Thing::Input, "MotionSensor"); }, 0, 0},
    {"LineSensor", [](Call& c) { return zInput(c, Thing::Input, "LineSensor"); }, 0, 0},
    {"LightSensor", zLight, 0, 0},
    {"Motor", zMotor, 0, 0},
    {"Servo", [](Call& c) { return servo(c, false); }, 0, 0},
    {"AngularServo", [](Call& c) { return servo(c, true); }, 0, 0},
    {"MCP3008", [](Call& c) { return zAdc(c, "MCP3008", 8); }, 0, 0},
    {"MCP3004", [](Call& c) { return zAdc(c, "MCP3004", 4); }, 0, 0},
    {"DistanceSensor", zDistance, 0, 0}};

// ---- RPi.GPIO ------------------------------------------------------------------------------------------------------------------------------
enum { kBoard = 10, kBcm = 11, kOut = 0, kInput = 1, kPudOff = 20, kPudDown = 21, kPudUp = 22, kRising = 31, kFalling = 32, kBoth = 33 };

bool has(const std::vector<int>& v, int x) { return std::find(v.begin(), v.end(), x) != v.end(); }
void drop(std::vector<int>& v, int x) { v.erase(std::remove(v.begin(), v.end(), x), v.end()); }
// The GPIO numbers of a channel, or of a list of them.
bool channelsIn(Call& c, const Value* v, std::vector<int>& gpio) {
    if (c.m.numbering == 0) return c.raise("RuntimeError", "Please set pin numbering mode using GPIO.setmode(GPIO.BOARD) or GPIO.setmode(GPIO.BCM)"), false;
    std::vector<Value> all;
    if (!v) return c.raise("TypeError", "a channel is missing"), false;
    if (v->is(Sort::List) || v->is(Sort::Tuple)) all = static_cast<List*>(v->o)->v;
    else all.push_back(*v);
    for (const Value& x : all) {
        const int n = x.whole() ? static_cast<int>(x.i) : -1, p = c.m.numbering == 2 ? c.m.pins.physical(n) : n;
        if (p < 0 || !c.m.pins.exists(p))
            return c.raise("ValueError", "The channel sent is invalid on a Raspberry Pi: " + c.m.show(x) + (c.m.numbering == 2 ? " (these are places on the header: GPIO.BOARD)" : "")), false;
        gpio.push_back(p);
    }
    return true;
}
Did gSetmode(Call& c) {
    const long long how = c.whole(0, "mode", 0);
    if (how != kBcm && how != kBoard) return c.raise("ValueError", "An invalid mode was passed to setmode()");
    const int now = how == kBcm ? 1 : 2;
    if (c.m.numbering != 0 && c.m.numbering != now) return c.raise("ValueError", "A different mode has already been set!");
    c.m.numbering = now;
    c.f.clock += c.m.pace.pin;
    return c.nothing();
}
Did gSetup(Call& c) {
    std::vector<int> gpio;
    if (!channelsIn(c, c.get(0, "channel"), gpio)) return Did::Raise;
    const long long how = c.whole(1, "direction", -1), pull = c.whole(-1, "pull_up_down", kPudOff);
    const Value*    first = c.get(-1, "initial");
    if (how != kOut && how != kInput) return c.raise("ValueError", "An invalid direction was passed to setup(): it is GPIO.IN or GPIO.OUT");
    if (how == kOut && pull != kPudOff) return c.raise("ValueError", "pull_up_down parameter is not valid for outputs");
    if (how == kInput && first) return c.raise("ValueError", "initial parameter is not valid for inputs");
    for (int p : gpio)
        if (taken(c, p)) return Did::Raise;
    for (int p : gpio) {
        c.f.clock += c.m.pace.pin;
        drop(c.m.ins, p), drop(c.m.outs, p);
        (how == kOut ? c.m.outs : c.m.ins).push_back(p);
        if (how == kInput) listen(c.m, p, pull == kPudUp ? PinHost::Up : pull == kPudDown ? PinHost::Down : PinHost::None, c.f.clock);
        else put(c.m, p, first && c.m.truth(*first), c.f.clock);
    }
    return c.nothing();
}
Did gOutput(Call& c) {
    std::vector<int> gpio;
    if (!channelsIn(c, c.get(0, "channel"), gpio)) return Did::Raise;
    const Value* v = c.get(1, "value");
    if (!v) return c.raise("TypeError", "output() needs a channel and a value");
    std::vector<Value> each(gpio.size(), *v);
    if (v->is(Sort::List) || v->is(Sort::Tuple)) {
        each = static_cast<List*>(v->o)->v;
        if (each.size() != gpio.size()) return c.raise("RuntimeError", "Number of channels != number of values");
    }
    for (int p : gpio)
        if (!has(c.m.outs, p)) return c.raise("RuntimeError", "The GPIO channel has not been set up as an OUTPUT");
    c.f.clock += c.m.pace.pin;
    for (size_t k = 0; k < gpio.size(); ++k) put(c.m, gpio[k], c.m.truth(each[k]), c.f.clock);
    return c.nothing();
}
Did gInput(Call& c) {
    std::vector<int> gpio;
    if (!channelsIn(c, c.get(0, "channel"), gpio)) return Did::Raise;
    if (gpio.size() != 1 || (!has(c.m.ins, gpio[0]) && !has(c.m.outs, gpio[0]))) return c.raise("RuntimeError", "You must setup() the GPIO channel first");
    if (c.m.pins.seen() < c.f.clock) return Did::Again;
    const bool high = c.m.pins.level(gpio[0], c.f.clock);
    c.f.clock += c.m.pace.pin;
    return c.give(Value::of(high ? 1 : 0));
}
Did gCleanup(Call& c) {
    std::vector<int> gpio = c.m.ins;
    gpio.insert(gpio.end(), c.m.outs.begin(), c.m.outs.end());
    if (c.n > 0) {
        gpio.clear();
        if (!channelsIn(c, &c.pos[0], gpio)) return Did::Raise;
    }
    c.f.clock += c.m.pace.pin;
    for (int p : gpio) {
        c.m.stopWatches(p);
        drop(c.m.ins, p), drop(c.m.outs, p);
        if (c.m.pins.release(p, c.f.clock)) c.m.acted(c.f.clock);
    }
    if (c.n == 0) c.m.numbering = 0;
    return c.nothing();
}
Did gFunction(Call& c) {  // gpio_function(channel): what the pin is for at the moment
    std::vector<int> gpio;
    if (!channelsIn(c, c.get(0, "channel"), gpio)) return Did::Raise;
    if (gpio.size() != 1) return c.raise("ValueError", "gpio_function() takes one channel");
    const int     p    = gpio[0];
    int           mode = 0;
    PinHost::Pull pull = PinHost::None;
    bool          high = false;
    c.m.pins.setAs(p, mode, pull, high);
    if (mode == 2 || mode == 3) return c.give(Value::of(static_cast<int>(kOut)));
    if (mode != 1 && (p == 2 || p == 3)) return c.give(Value::of(42));    // GPIO.I2C
    if (mode != 1 && p >= 7 && p <= 11) return c.give(Value::of(41));     // GPIO.SPI
    if (mode != 1 && (p == 14 || p == 15)) return c.give(Value::of(40));  // GPIO.SERIAL
    return c.give(Value::of(static_cast<int>(kInput)));
}
Did gPwm(Call& c) {
    std::vector<int> gpio;
    if (!channelsIn(c, c.get(0, "channel"), gpio)) return Did::Raise;
    if (gpio.size() != 1 || !has(c.m.outs, gpio[0])) return c.raise("RuntimeError", "You must setup() the GPIO channel as an output first");
    const double hertz = c.num(1, "frequency", 0.0);
    if (!(hertz > 0.0)) return c.raise("ValueError", "frequency must be greater than 0.0");
    Gadget* g  = fresh(c, Thing::GpioPwm, "PWM");
    g->pins[0] = gpio[0], g->num[4] = hertz;
    return Did::Done;
}
void pwmNow(Call& c, Gadget& g) {
    c.f.clock += c.m.pace.pin;
    if (g.flag[0] && c.m.pins.pwm(g.pins[0], g.num[4], g.num[0] / 100.0, c.f.clock)) c.m.acted(c.f.clock);
}
Did gStart(Call& c) {
    const double duty = c.num(0, "dutycycle", -1.0);
    if (duty < 0.0 || duty > 100.0) return c.raise("ValueError", "dutycycle must have a value from 0.0 to 100.0");
    Gadget& g = mine(c);
    g.flag[0] = true, g.num[0] = duty;
    return pwmNow(c, g), c.nothing();
}
Did gDuty(Call& c) {
    const double duty = c.num(0, "dutycycle", -1.0);
    if (duty < 0.0 || duty > 100.0) return c.raise("ValueError", "dutycycle must have a value from 0.0 to 100.0");
    mine(c).num[0] = duty;
    return pwmNow(c, mine(c)), c.nothing();
}
Did gFrequency(Call& c) {
    const double hertz = c.num(0, "frequency", 0.0);
    if (!(hertz > 0.0)) return c.raise("ValueError", "frequency must be greater than 0.0");
    mine(c).num[4] = hertz;
    return pwmNow(c, mine(c)), c.nothing();
}
Did gStop(Call& c) {
    Gadget& g = mine(c);
    c.f.clock += c.m.pace.pin;
    if (g.flag[0]) put(c.m, g.pins[0], false, c.f.clock);
    g.flag[0] = false;
    return c.nothing();
}
bool edgeIn(Call& c, Watch& w) {
    std::vector<int> gpio;
    if (!channelsIn(c, c.get(0, "channel"), gpio)) return false;
    if (gpio.size() != 1 || !has(c.m.ins, gpio[0])) return c.raise("RuntimeError", "You must setup() the GPIO channel as an input first"), false;
    const long long edge = c.whole(1, "edge", 0);
    if (edge < kRising || edge > kBoth) return c.raise("ValueError", "The edge must be set to RISING, FALLING or BOTH"), false;
    w.gpio = gpio[0], w.rising = edge != kFalling, w.falling = edge != kRising;
    w.quiet = c.num(-1, "bouncetime", 0.0) * 1e-3;
    w.arg   = *c.get(0, "channel");
    return true;
}
Did gDetect(Call& c) {
    Watch w;
    if (!edgeIn(c, w)) return Did::Raise;
    for (const Watch& k : c.m.watches)
        if (k.gpio == w.gpio) return c.raise("RuntimeError", "Conflicting edge detection already enabled for this GPIO channel");
    const Value* fn = c.get(2, "callback");
    if (given(fn) && !isCall(fn)) return c.raise("TypeError", "Parameter must be callable: the name of a function, without brackets");
    if (given(fn)) w.call = *fn;
    c.f.clock += c.m.pace.pin;
    c.m.addWatch(w);
    return c.nothing();
}
Did gAddCallback(Call& c) {
    std::vector<int> gpio;
    const Value*     fn = c.get(1, "callback");
    if (!channelsIn(c, c.get(0, "gpio"), gpio)) return Did::Raise;
    for (Watch& w : c.m.watches) {
        if (w.gpio != gpio[0] || !isCall(fn)) continue;
        if (!given(&w.call)) w.call = *fn;
        else {
            Watch two = w;
            two.call  = *fn;
            c.m.addWatch(two);
        }
        return c.nothing();
    }
    return c.raise("RuntimeError", "Add event detection using add_event_detect first before adding a callback");
}
Did gRemove(Call& c) {
    std::vector<int> gpio;
    if (!channelsIn(c, c.get(0, "channel"), gpio)) return Did::Raise;
    for (int p : gpio) c.m.stopWatches(p);
    return c.nothing();
}
Did gDetected(Call& c) {
    std::vector<int> gpio;
    if (!channelsIn(c, c.get(0, "channel"), gpio)) return Did::Raise;
    c.f.clock += c.m.pace.pin;
    for (Watch& w : c.m.watches)
        if (w.gpio == gpio[0]) return c.give(Value::of(std::exchange(w.hits, 0) > 0));
    return c.give(Value::of(false));
}
Did gWait(Call& c) {
    Watch w;
    if (!edgeIn(c, w)) return Did::Raise;
    Fiber& f = c.f;
    if (f.stage == 0) f.stage = 1, f.since = f.clock;
    if (c.m.pins.seen() < f.clock) return Did::Again;
    const Value* limit = c.get(-1, "timeout");
    const double end   = given(limit) ? f.since + limit->real() * 1e-3 : kForever, to = std::max(f.clock, std::min({c.m.pins.seen(), c.m.limit, end}));
    double       t     = kForever;
    if (w.rising) t = std::min(t, c.m.pins.edge(w.gpio, true, f.clock, to));
    if (w.falling) t = std::min(t, c.m.pins.edge(w.gpio, false, f.clock, to));
    if (t <= to) f.clock = std::max(f.clock, t) + 5e-5;  // (the system wakes the program up)
    else f.clock = to;
    if (t > to && to < end) return Did::Again;
    f.stage = 0;
    return c.give(t <= to ? w.arg : Value::none());
}
const std::vector<Entry> kGpio = {
    {"setmode", gSetmode, 0, 0}, {"setup", gSetup, 0, 0}, {"output", gOutput, 0, 0}, {"input", gInput, 0, 0}, {"cleanup", gCleanup, 0, 0}, {"PWM", gPwm, 0, 0},
    {"gpio_function", gFunction, 0, 0}, {"SERIAL", nullptr, 40, 'i'}, {"SPI", nullptr, 41, 'i'}, {"I2C", nullptr, 42, 'i'}, {"HARD_PWM", nullptr, 43, 'i'}, {"UNKNOWN", nullptr, -1, 'i'},
    {"setwarnings", [](Call& c) { return c.nothing(); }, 0, 0},
    {"getmode", [](Call& c) { return c.give(c.m.numbering == 0 ? Value::none() : Value::of(c.m.numbering == 1 ? kBcm : kBoard)); }, 0, 0},
    {"add_event_detect", gDetect, 0, 0}, {"add_event_callback", gAddCallback, 0, 0}, {"remove_event_detect", gRemove, 0, 0}, {"event_detected", gDetected, 0, 0}, {"wait_for_edge", gWait, 0, 0},
    {"BCM", nullptr, kBcm, 'i'}, {"BOARD", nullptr, kBoard, 'i'}, {"OUT", nullptr, kOut, 'i'}, {"IN", nullptr, kInput, 'i'}, {"HIGH", nullptr, 1, 'i'}, {"LOW", nullptr, 0, 'i'},
    {"PUD_OFF", nullptr, kPudOff, 'i'}, {"PUD_DOWN", nullptr, kPudDown, 'i'}, {"PUD_UP", nullptr, kPudUp, 'i'}, {"RISING", nullptr, kRising, 'i'}, {"FALLING", nullptr, kFalling, 'i'},
    {"BOTH", nullptr, kBoth, 'i'}};

// ---- machine (MicroPython) ---------------------------------------------------------------------------------------------------------------------
// Pin: flag[0]: it is an output, flag[1]: the level that it puts out, flag[2]: it only pulls down (OPEN_DRAIN), pins[1]: its pull.
// A Signal is a Pin that flag[3] may turn round: on() is then low.
bool machinePin(Call& c, const Value* v, int& gpio) {
    if (v && v->is(Sort::Gadget) && static_cast<Gadget*>(v->o)->thing == Thing::Pin) return gpio = static_cast<Gadget*>(v->o)->pins[0], true;
    if (!pinIn(c, v, gpio)) return c.raise("ValueError", "invalid pin: " + (v ? c.m.show(*v) : "none")), false;
    return true;
}
void drain(Machine& m, const Gadget& g, double at) {
    if (m.pins.drain(g.pins[0], !g.flag[1], g.pins[1] == 1 ? PinHost::Up : g.pins[1] == 2 ? PinHost::Down : PinHost::None, at)) m.acted(at);
}
bool setPin(Call& c, Gadget& g, int first) {  // mode, pull, value
    const Value *mode = c.get(first, "mode"), *pull = c.get(first + 1, "pull"), *value = c.get(-1, "value");
    if (given(value)) g.flag[1] = c.m.truth(*value);
    if (!given(mode)) return true;
    c.f.clock += c.m.pace.pin;
    g.flag[0] = mode->real() == 1.0 || mode->real() == 2.0 || mode->real() == 7.0;
    g.flag[2] = g.flag[0] && mode->real() != 1.0;
    g.pins[1] = given(pull) ? static_cast<int>(pull->real()) : 0;
    if (g.flag[0] && !c.m.pins.canOutput(g.pins[0])) return c.raise("ValueError", pinName(c.m, g.pins[0]) + " is an input only"), false;
    if (g.flag[2]) drain(c.m, g, c.f.clock);
    else if (g.flag[0]) put(c.m, g.pins[0], g.flag[1], c.f.clock);
    else listen(c.m, g.pins[0], given(pull) ? (pull->real() == 1.0 ? PinHost::Up : pull->real() == 2.0 ? PinHost::Down : PinHost::None) : PinHost::None, c.f.clock);
    return true;
}
Did mPin(Call& c) {
    int gpio;
    if (!machinePin(c, c.get(0, "id"), gpio)) return Did::Raise;
    Gadget* g  = fresh(c, Thing::Pin, "Pin");
    g->pins[0] = gpio;
    return setPin(c, *g, 1) ? Did::Done : Did::Raise;
}
void pinTo(Call& c, bool high) {
    Gadget& g = mine(c);
    c.f.clock += c.m.pace.pin;
    g.flag[1] = high != g.flag[3];
    if (g.flag[2]) drain(c.m, g, c.f.clock);
    else if (g.flag[0]) put(c.m, g.pins[0], g.flag[1], c.f.clock);
}
Did mValue(Call& c) {
    Gadget& g = mine(c);
    if (c.n > 0) return pinTo(c, c.m.truth(c.pos[0])), c.nothing();
    if (c.m.pins.seen() < c.f.clock) return Did::Again;
    const bool high = c.m.pins.level(g.pins[0], c.f.clock) != g.flag[3];
    c.f.clock += c.m.pace.pin;
    return c.give(Value::of(high ? 1 : 0));
}
Did mSignal(Call& c) {
    const Value* v = c.get(0, "pin");
    int          gpio;
    if (!machinePin(c, v, gpio)) return Did::Raise;
    Gadget* g = fresh(c, Thing::Pin, "Signal");
    if (v->is(Sort::Gadget)) {
        const Gadget& of = *static_cast<Gadget*>(v->o);
        for (int k = 0; k < 3; ++k) g->flag[k] = of.flag[k];
        g->pins[1] = of.pins[1];
    }
    g->pins[0] = gpio, g->flag[3] = c.yes(-1, "invert", false);
    return v->is(Sort::Gadget) || setPin(c, *g, 1) ? Did::Done : Did::Raise;
}
Did mOn(Call& c) { return pinTo(c, true), c.nothing(); }
Did mOff(Call& c) { return pinTo(c, false), c.nothing(); }
Did mToggle(Call& c) { return pinTo(c, !mine(c).flag[1]), c.nothing(); }
Did mInit(Call& c) { return setPin(c, mine(c), 0) ? c.nothing() : Did::Raise; }
Did mIrq(Call& c) {
    Gadget&      g    = mine(c);
    const Value* fn   = c.get(0, "handler");
    const int    when = static_cast<int>(c.whole(1, "trigger", 12));
    c.f.clock += c.m.pace.pin;
    c.m.stopWatches(g.pins[0]);
    if (!given(fn)) return c.nothing();
    if (!isCall(fn)) return c.raise("TypeError", "handler must be a function, without brackets after its name");
    Watch w;
    w.gpio = g.pins[0], w.rising = (when & 8) != 0, w.falling = (when & 4) != 0, w.call = *fn, w.arg = c.self;
    c.m.addWatch(w);
    return c.nothing();
}
// PWM: num[0]: the share that it is high, num[4]: Hz
bool pwmPin(Call& c, Gadget& g) {
    if (!(g.num[4] > 0.0) || g.pins[0] < 0) return true;
    if (g.num[4] > 62.5e6 || g.num[4] < 1.0) return c.raise("ValueError", g.num[4] < 1.0 ? "freq too small" : "freq too large"), false;
    if (c.m.pins.pwm(g.pins[0], g.num[4], std::clamp(g.num[0], 0.0, 1.0), c.f.clock)) c.m.acted(c.f.clock);
    return true;
}
bool setPwm(Call& c, Gadget& g, int first) {
    g.num[4] = c.num(first, "freq", g.num[4]);
    if (given(c.get(-1, "duty_u16"))) g.num[0] = c.num(-1, "duty_u16", 0.0) / 65535.0;
    if (given(c.get(-1, "duty"))) g.num[0] = c.num(-1, "duty", 0.0) / 1023.0;
    if (given(c.get(-1, "duty_ns"))) g.num[0] = c.num(-1, "duty_ns", 0.0) * 1e-9 * g.num[4];
    c.f.clock += c.m.pace.pin;
    return pwmPin(c, g);
}
Did mPwm(Call& c) {
    int gpio;
    if (!machinePin(c, c.get(0, "dest"), gpio)) return Did::Raise;
    if (!c.m.pins.canPwm(gpio)) return c.raise("ValueError", pinName(c.m, gpio) + " cannot do PWM");
    Gadget* g  = fresh(c, Thing::PinPwm, "PWM");
    g->pins[0] = gpio;
    return setPwm(c, *g, 1) ? Did::Done : Did::Raise;
}
template <int Which>  // 0: Hz, 1: of 65535, 2: of 1023, 3: ns
Did mPwmSet(Call& c) {
    Gadget& g = mine(c);
    if (c.n == 0) {
        const double x = Which == 0 ? g.num[4] : Which == 1 ? g.num[0] * 65535.0 : Which == 2 ? g.num[0] * 1023.0 : g.num[4] > 0.0 ? g.num[0] / g.num[4] * 1e9 : 0.0;
        return c.give(Value::of(static_cast<long long>(x + 0.5)));
    }
    if (!c.pos[0].number()) return c.raise("TypeError", std::string("a number is needed, not ") + c.m.typeName(c.pos[0]));
    if constexpr (Which != 0) {
        if (c.pos[0].t == Value::tFloat) return c.raise("TypeError", "can't convert float to int");
    }
    const double x = c.pos[0].real();
    if constexpr (Which == 0) g.num[4] = x;
    else g.num[0] = Which == 1 ? x / 65535.0 : Which == 2 ? x / 1023.0 : x * 1e-9 * g.num[4];
    c.f.clock += c.m.pace.pin;
    return pwmPin(c, g) ? c.nothing() : Did::Raise;
}
Did mPwmEnd(Call& c) { return c.f.clock += c.m.pace.pin, put(c.m, mine(c).pins[0], false, c.f.clock), c.nothing(); }
Did mPwmInit(Call& c) { return setPwm(c, mine(c), 0) ? c.nothing() : Did::Raise; }

constexpr double kFull[] = {1.0 / 3.3, 1.34 / 3.3, 2.0 / 3.3, 1.0};  // an ESP32's converter with 0, 2.5, 6 and 11 dB of attenuation: its range
// ADC: num[0]: the share of the pins' voltage that is its full scale, num[1]: bits of read(); flag[0]: the thermometer in the chip
Did mAdc(Call& c) {
    const Value* v = c.get(0, "pin");
    int          gpio = -1;
    bool         inside = false;
    if (v && v->whole() && v->i < 5 && c.m.pins.exists(26) && !c.m.pins.canAdc(static_cast<int>(v->i))) inside = v->i == 4, gpio = inside ? 26 : 26 + static_cast<int>(v->i);  // Pico: 0 to 3 are channels
    else if (!machinePin(c, v, gpio)) return Did::Raise;
    if (!inside && !c.m.pins.canAdc(gpio)) return c.raise("ValueError", pinName(c.m, gpio) + " does not have ADC capabilities");
    c.f.clock += c.m.pace.pin;
    const Value* atten = c.get(-1, "atten");
    const bool   esp32 = c.m.pins.canDac(25);
    Gadget*      g     = fresh(c, Thing::PinAdc, "ADC");
    g->pins[0] = gpio, g->flag[0] = inside, g->num[1] = 12.0;
    g->num[0]  = esp32 ? kFull[given(atten) ? std::clamp(static_cast<int>(atten->real()), 0, 3) : 0] : 1.0;
    if (!inside) listen(c.m, gpio, PinHost::None, c.f.clock);
    return Did::Done;
}
Did sample(Call& c, double& share) {
    Gadget& g = mine(c);
    if (c.m.pins.seen() < c.f.clock) return Did::Again;
    share = g.flag[0] ? 0.706 / 3.3 : std::min(1.0, c.m.pins.share(g.pins[0], c.f.clock) / g.num[0]);  // (the chip is at 27 °C)
    c.f.clock += c.m.pace.adc;
    return Did::Done;
}
// What a converter's share of its range stands for. That of an ESP32 is not straight, and its makers' software knows how.
bool   onEsp(const Call& c) { return std::strcmp(c.m.pace.board, "ESP32") == 0; }
double trueVolts(const Call& c, double share) { return onEsp(c) ? 0.1 + share * (0.965 * c.m.pace.volts - 0.1) : share * c.m.pace.volts; }
template <int Which>  // 0: 16 bits, 1: its own bits, 2: µV
Did mRead(Call& c) {
    double    share;
    const Did d = sample(c, share);
    if (d != Did::Done) return d;
    const int raw = std::min(4095, static_cast<int>(share * 4096.0));
    if constexpr (Which == 0) return c.give(Value::of(raw << 4 | raw >> 8));
    if constexpr (Which == 1) return c.give(Value::of(raw >> (12 - static_cast<int>(mine(c).num[1]))));
    return c.give(Value::of(static_cast<long long>(1e6 * trueVolts(c, raw / 4096.0 * mine(c).num[0]))));
}
Did mAtten(Call& c) {
    mine(c).num[0] = kFull[std::clamp(static_cast<int>(c.whole(0, "atten", 0)), 0, 3)];
    return c.nothing();
}
Did mWidth(Call& c) { return mine(c).num[1] = static_cast<double>(std::clamp(c.whole(0, "bits", 12), 9ll, 12ll)), c.nothing(); }
Did mDac(Call& c) {
    int gpio;
    if (!machinePin(c, c.get(0, "pin"), gpio)) return Did::Raise;
    if (!c.m.pins.canDac(gpio)) return c.raise("ValueError", pinName(c.m, gpio) + " has no analogue output");
    fresh(c, Thing::PinDac, "DAC")->pins[0] = gpio;
    return Did::Done;
}
Did mDacWrite(Call& c) {
    c.f.clock += 1e-5;
    const long long v = c.whole(0, "value", -1);
    if (v < 0 || v > 255) return c.raise("ValueError", "the value must be from 0 to 255");
    if (c.m.pins.analog(mine(c).pins[0], static_cast<double>(v) / 255.0, c.f.clock)) c.m.acted(c.f.clock);
    return c.nothing();
}
bool startTimer(Call& c, const Value& self) {
    Gadget&      g  = *static_cast<Gadget*>(self.o);
    const Value *fn = c.get(-1, "callback"), *hz = c.get(-1, "freq"), *ms = c.get(-1, "period");
    if (!isCall(fn)) return true;  // (made now, started later)
    const double s = given(hz) ? 1.0 / hz->real() : given(ms) ? ms->real() * 1e-3 : 0.0;
    if (!(s >= 1e-5)) return c.raise("ValueError", "period (in ms) or freq (in Hz) is needed"), false;
    c.m.stopJobs(&g);
    g.call[0] = *fn;
    Job j;
    j.kind = Job::Timer, j.gadget = self, j.part[0] = s, j.when = c.f.clock + s;
    j.left = c.whole(-1, "mode", 1) == 0 ? 1 : -1;
    c.m.addJob(j);
    return true;
}
Did mTimer(Call& c) {
    fresh(c, Thing::Timer, "Timer");
    const Value self = c.out;
    return startTimer(c, self) ? Did::Done : Did::Raise;
}
Did mTimerInit(Call& c) { return startTimer(c, c.self) ? c.nothing() : Did::Raise; }
Did mTimerEnd(Call& c) { return c.m.stopJobs(&mine(c)), c.nothing(); }
// How long a pin stays at a level, in microseconds; 'none' if it does not come, 'cut' if it does not end.
Did pulse(Call& c, int gpio, bool high, double most, double& us, bool fromEdge) {
    Fiber& f = c.f;
    if (f.stage == 0) f.stage = 1, f.since = f.clock;
    if (f.stage == 1 && fromEdge) {  // Arduino: a pulse that is under way already does not count
        const int r = comes(c.m, f, gpio, !high, f.since + most);
        if (r == 0) return Did::Again;
        if (r < 0) return f.stage = 0, us = -2.0, Did::Done;
        f.stage = 2;
    }
    if (f.stage <= 2) {
        const int r = comes(c.m, f, gpio, high, f.since + most);
        if (r == 0) return Did::Again;
        if (r < 0) return f.stage = 0, us = -2.0, Did::Done;
        f.stage = 3, f.since = f.clock;
    }
    const int r = comes(c.m, f, gpio, !high, f.since + most);
    if (r == 0) return Did::Again;
    us      = r < 0 ? -1.0 : (f.clock - f.since) * 1e6;
    f.stage = 0;
    return Did::Done;
}
Did mPulse(Call& c) {
    int    gpio;
    double us;
    if (!machinePin(c, c.get(0, nullptr), gpio)) return Did::Raise;
    const Did d = pulse(c, gpio, c.whole(1, nullptr, 1) != 0, c.num(2, nullptr, 1e6) * 1e-6, us, false);
    return d == Did::Done ? c.give(Value::of(static_cast<long long>(us))) : d;
}
// ---- Starting anew
template <int Cause>
Did mReset(Call& c) { return c.m.reboot(c.f.clock, "(the board starts again)\n", Cause), c.nothing(); }
// A watchdog: whoever does not feed it in time is started anew. num[0]: s that it is patient.
void guard(Call& c, const Value& dog, double seconds) {
    Gadget& g = *static_cast<Gadget*>(dog.o);
    c.m.stopJobs(&g);
    g.num[0] = seconds;
    Job j;
    j.kind = Job::Dog, j.gadget = dog, j.when = c.f.clock + seconds;
    c.m.addJob(j);
}
Did mDog(Call& c) {
    const double ms = c.num(1, "timeout", 5000.0), most = c.m.pins.canDac(25) ? 1e7 : 8388.0;
    if (!(ms >= 1.0) || ms > most) return c.raise("ValueError", ms > most ? "timeout exceeds " + std::to_string(static_cast<int>(most)) : "timeout: how many milliseconds it waits");
    fresh(c, Thing::Dog, "WDT");
    return guard(c, c.out, 1e-3 * ms), Did::Done;
}
Did mFeed(Call& c) { return c.f.clock += c.m.pace.pin, guard(c, c.self, mine(c).num[0]), c.nothing(); }
// What interrupts call has to wait: disable_irq() says whether it had to before, and enable_irq() is given that.
Did mQuiet(Call& c) {
    const bool were = c.m.alone == 0;
    if (were) c.m.alone = c.f.number, c.m.aloneOn = c.f.on, c.m.aloneTimes = 1;
    return c.give(Value::of(were));
}
Did mLoud(Call& c) {
    if (c.n < 1) return c.raise("TypeError", "enable_irq() needs what disable_irq() has given back");
    if (c.yes(0, "state", true) && c.m.alone == c.f.number) c.m.unmask(c.f.clock);
    return c.nothing();
}

const std::vector<Entry> kMachine = {
    {"Pin", mPin, 0, 0}, {"Signal", mSignal, 0, 0}, {"PWM", mPwm, 0, 0}, {"ADC", mAdc, 0, 0}, {"DAC", mDac, 0, 0}, {"Timer", mTimer, 0, 0}, {"time_pulse_us", mPulse, 0, 0},
    {"disable_irq", mQuiet, 0, 0}, {"enable_irq", mLoud, 0, 0}, {"reset", mReset<3>, 0, 0}, {"soft_reset", mReset<0>, 0, 0}, {"WDT", mDog, 0, 0}, {"idle", [](Call& c) { return c.f.clock += 1e-5, c.nothing(); }, 0, 0}};

// ---- Threads, events, locks ---------------------------------------------------------------------------------------------------------------------------
Did hStart(Call& c) {  // flag[0]: a daemon, flag[1]: a Timer; num[0]: its delay
    Gadget&            g = mine(c);
    std::vector<Value> args;
    if (g.flag[2]) return c.raise("RuntimeError", "threads can only be started once");
    if (given(&g.call[1])) args = static_cast<List*>(g.call[1].o)->v;
    if (args.size() > static_cast<size_t>(kMostArguments)) return c.raise("TypeError", "too many arguments");
    Fiber* f = c.m.spawn(g.call[0], std::move(args), c.f.clock + 1e-4 + g.num[0]);
    if (!f) return c.raise("RuntimeError", "can't start new thread");
    g.flag[2] = true;
    c.f.clock += 1e-4;
    f->handle = c.self;
    f->daemon = g.flag[0] && !g.flag[1];
    return c.nothing();
}
Fiber* running(const Call& c) {
    for (const auto& f : c.m.fibers)
        if (!f->done && f->handle.is(Sort::Gadget) && f->handle.o == c.self.o) return f.get();
    return nullptr;
}
Did hJoin(Call& c) {
    if (running(c) && !parks(c.f, c.num(0, "timeout", kForever))) return Did::Again;
    c.f.stage = 0;
    return c.nothing();
}
Did hAlive(Call& c) { return c.give(Value::of(running(c) != nullptr)); }
Did hCancel(Call& c) {
    if (Fiber* f = running(c)) f->done = true, c.m.stir(c.f.clock);
    return c.nothing();
}
Did eSet(Call& c) { return mine(c).flag[0] = true, c.m.stir(c.f.clock), c.nothing(); }
Did eClear(Call& c) { return mine(c).flag[0] = false, c.nothing(); }
Did eIsSet(Call& c) { return c.give(Value::of(mine(c).flag[0])); }
Did eWait(Call& c) {
    if (!mine(c).flag[0] && !parks(c.f, c.num(0, "timeout", kForever))) return Did::Again;
    c.f.stage = 0;
    return c.give(Value::of(mine(c).flag[0]));
}
Did kAcquire(Call& c) {
    const double most = c.num(1, "timeout", -1.0);
    if (mine(c).flag[0] && c.yes(0, "blocking", true) && !parks(c.f, most < 0.0 ? kForever : most)) return Did::Again;
    c.f.stage = 0;
    if (mine(c).flag[0]) return c.give(Value::of(false));
    return mine(c).flag[0] = true, c.give(Value::of(true));
}
Did kRelease(Call& c) {
    if (!mine(c).flag[0]) return c.raise("RuntimeError", "release unlocked lock");
    return mine(c).flag[0] = false, c.m.stir(c.f.clock), c.nothing();
}

// ---- Arduino ---------------------------------------------------------------------------------------------------------------------------------------------
int aPin(const Call& c, int i) { return static_cast<int>(c.whole(i, nullptr, -1)); }
bool good(Call& c, int gpio) { return c.m.pins.exists(gpio) || (c.raise("ValueError", "this board has no pin " + std::to_string(gpio)), false); }
Did aMode(Call& c) {
    const int p = aPin(c, 0), how = aPin(c, 1);
    if (!good(c, p)) return Did::Raise;
    c.f.clock += c.m.pace.pin;
    drop(c.m.outs, p);
    if (how == 1) {
        if (!c.m.pins.canOutput(p)) return c.raise("ValueError", "pin " + std::to_string(p) + " is an input only");
        c.m.outs.push_back(p);
        put(c.m, p, has(c.m.ins, p), c.f.clock);  // (what was written before counts now)
    } else {
        if (c.m.pace.intBits == 16) {  // (in an AVR one bit is the pull-up of an input and the level of an output)
            drop(c.m.ins, p);
            if (how == 2) c.m.ins.push_back(p);
        }
        listen(c.m, p, how == 2 ? PinHost::Up : how == 3 ? PinHost::Down : PinHost::None, c.f.clock);
    }
    return c.nothing();
}
Did aWrite(Call& c) {
    const int  p    = aPin(c, 0);
    const bool high = c.whole(1, nullptr, 0) != 0;
    if (!good(c, p)) return Did::Raise;
    c.f.clock += c.m.pace.pin;
    drop(c.m.ins, p), drop(c.m.timed, p);
    if (high) c.m.ins.push_back(p);
    if (has(c.m.outs, p)) put(c.m, p, high, c.f.clock);
    else if (c.m.pace.intBits == 16) listen(c.m, p, high ? PinHost::Up : PinHost::None, c.f.clock);  // an AVR's input: this switches its pull-up resistor
    return c.nothing();
}
// An AVR's registers, 3 * port (B, C, D) + 0 PINx: what is at the pins, 1 DDRx: which are outputs, 2 PORTx: high or low, and the pull-ups of the
// inputs. One of them is read or written in two clock cycles, with all its eight pins at once.
int  inPort(int port, int bit) { return port == 2 ? bit : bit > 5 ? -1 : (port == 0 ? 8 : 14) + bit; }
bool wrote(const Call& c, int p) {  // the serial port drives the pins 0 and 1 while it is open
    const Value& serial = c.m.globals[static_cast<size_t>(c.m.name("Serial"))];
    return p < 2 && serial.is(Sort::Gadget) && static_cast<Gadget*>(serial.o)->flag[1];
}
Did aQuiet(Call& c);
Did aLoud(Call& c);
Did aPort(Call& c) {
    const int r = static_cast<int>(c.pos[0].i), which = r % 3;
    if (r == 9) return c.f.clock += 6.25e-8, c.give(Value::of(c.m.alone != 0 ? 0 : 0x80));  // SREG: may interrupts come?
    if (which == 0 && c.m.pins.seen() < c.f.clock) return Did::Again;
    int v = 0;
    for (int k = 0; k < 8; ++k)
        if (const int p = inPort(r / 3, k); p >= 0 && (which == 0 ? c.m.pins.level(p, c.f.clock) : has(which == 1 ? c.m.outs : c.m.ins, p))) v |= 1 << k;
    return c.f.clock += 6.25e-8, c.give(Value::of(v));
}
Did aSetPort(Call& c) {
    const int r = static_cast<int>(c.pos[0].i), which = r % 3, v = static_cast<int>(c.pos[1].i);
    if (r == 9) return v & 0x80 ? aLoud(c) : aQuiet(c);
    c.f.clock += 1.25e-7;
    for (int k = 0; k < 8; ++k) {
        const int p = inPort(r / 3, k);
        if (p < 0) continue;
        const bool on = v >> k & 1, out = has(c.m.outs, p), high = has(c.m.ins, p);
        const bool drives = which == 1 ? on : out, up = which == 2 ? on : which == 0 ? high != on : high;  // (writing a 1 into PINx turns the pin over)
        if (drives == out && up == high) continue;
        drop(c.m.outs, p), drop(c.m.ins, p);
        if (drives) c.m.outs.push_back(p);
        if (up) c.m.ins.push_back(p);
        if (wrote(c, p) || (drives && has(c.m.timed, p))) continue;
        if (drives) put(c.m, p, up, c.f.clock);
        else listen(c.m, p, up ? PinHost::Up : PinHost::None, c.f.clock);
    }
    return c.give(Value::of(v));
}
Did aRead(Call& c) {
    const int p = aPin(c, 0);
    if (!good(c, p)) return Did::Raise;
    if (c.m.pins.seen() < c.f.clock) return Did::Again;
    const bool high = c.m.pins.level(p, c.f.clock);
    c.f.clock += c.m.pace.pin;
    return c.give(Value::of(high ? 1 : 0));
}
template <bool MilliVolts>
Did aAnalogRead(Call& c) {
    int p = aPin(c, 0);
    if constexpr (MilliVolts)
        if (!onEsp(c)) return c.raise("NameError", "analogReadMilliVolts() is a word of the ESP32: here it is analogRead(pin) * 5000L / 1023");
    if (c.m.pace.intBits == 16 && p < 8) p += 14;  // analogRead(0) is A0
    if (!c.m.pins.exists(p) || !c.m.pins.canAdc(p)) return c.raise("ValueError", "pin " + std::to_string(p) + " cannot measure a voltage");
    if (c.m.pins.seen() < c.f.clock) return Did::Again;
    const int full = 1 << c.m.pace.adcBits;
    double    all  = 1.0;  // the converter's range, as a share of its usual one
    if (!c.m.ranges.empty()) {
        const auto one = c.m.ranges.find(p), every = c.m.ranges.find(-1);
        all = kFull[one != c.m.ranges.end() ? one->second : every != c.m.ranges.end() ? every->second : 3];
    }
    const double x   = c.m.reference == 3 ? c.m.pins.volts(p, c.f.clock) / 1.1 : c.m.pins.share(p, c.f.clock) / all;
    const int    raw = static_cast<int>(std::clamp(x * full, 0.0, full - 1.0));
    c.f.clock += c.m.pace.adc;
    if constexpr (MilliVolts) return c.give(Value::of(static_cast<int>(1e3 * trueVolts(c, raw / static_cast<double>(full) * all) + 0.5)));
    return c.give(Value::of(raw));
}
Did aReference(Call& c) {
    const long long k = c.whole(0, nullptr, 1);
    if (k != 1 && k != 3) return c.raise("NotImplementedError", "analogReference(EXTERNAL) takes the voltage at AREF, and this board has no such pin here: DEFAULT is its supply, INTERNAL its own 1.1 V");
    return c.m.reference = static_cast<int>(k), c.nothing();
}
Did aAttenuation(Call& c) {  // of all pins, or pin, attenuation
    const int k = static_cast<int>(c.whole(c.n - 1, nullptr, 3));
    if (k < 0 || k > 3) return c.raise("ValueError", "the attenuation is ADC_0db, ADC_2_5db, ADC_6db or ADC_11db");
    return c.m.ranges[c.n > 1 ? aPin(c, 0) : -1] = k, c.nothing();
}
Did aAnalogWrite(Call& c) {
    const int p = aPin(c, 0), full = c.m.pace.pwmRange ? c.m.pace.pwmRange : (1 << c.m.pace.pwmBits) - 1, v = static_cast<int>(std::clamp(c.whole(1, nullptr, 0), 0ll, static_cast<long long>(full)));
    if (!good(c, p)) return Did::Raise;
    c.f.clock += 2.0 * c.m.pace.pin;
    drop(c.m.outs, p), c.m.outs.push_back(p), drop(c.m.timed, p);
    if (c.m.pins.canDac(p)) {
        if (c.m.pins.analog(p, v / static_cast<double>(full), c.f.clock)) c.m.acted(c.f.clock);
    } else if (v == 0 || v == full || !c.m.pins.canPwm(p)) {
        put(c.m, p, v > full / 2, c.f.clock);
    } else if (c.m.pace.intBits == 16 && (p == 3 || p == 11) && infraredCounts(c.m)) {
        // (Its timer now runs for somebody who counts to 100 with it again and again. There these two outputs go low at the end, and nothing makes them high.)
        infraredTimer(c.m, p, p == 3 ? (v > 100 ? 0.0 : -1.0) : v < 100 ? 0.0 : 5e-7 * (v + 1));
        put(c.m, p, false, c.f.clock);
    } else {
        c.m.timed.push_back(p);
        if (c.m.pins.pwm(p, c.m.pace.pwmHertz > 0.0 ? c.m.pace.pwmHertz : c.m.pins.ownHertz(p), v / static_cast<double>(full), c.f.clock)) c.m.acted(c.f.clock);
    }
    return c.nothing();
}
Did aPwmRange(Call& c) {
    const long long n = c.whole(0, nullptr, 255);
    if (n < 3 || n > 65535) return c.raise("ValueError", "analogWriteRange(): what stands for \"all the time\", from 3 to 65535");
    return c.m.pace.pwmRange = static_cast<int>(n), c.nothing();
}
Did aPwmHertz(Call& c) { return c.m.pace.pwmHertz = std::clamp(c.num(c.n - 1, nullptr, 1000.0), 10.0, 1e7), c.nothing(); }  // Hz, or pin, Hz
Did aDacWrite(Call& c) {
    const int p = aPin(c, 0);
    if (!c.m.pins.canDac(p)) return c.raise("ValueError", "pin " + std::to_string(p) + " has no analogue output");
    c.f.clock += 1e-5;
    if (c.m.pins.analog(p, static_cast<double>(std::clamp(c.whole(1, nullptr, 0), 0ll, 255ll)) / 255.0, c.f.clock)) c.m.acted(c.f.clock);
    return c.nothing();
}
// An Uno's tone() sets up timer 2 for twice its frequency, and leaves it running slowly afterwards (0 Hz). Who else counts with it is told
// when it gets to 100: how often is that? 0: never.
double toneTick(double hertz) {
    if (hertz <= 0.0) return 1.02e-3;
    for (const double by : {1.0, 8.0, 32.0, 64.0, 128.0, 256.0, 1024.0})
        if (const double top = std::floor(16e6 / hertz / 2.0 / by) - 1.0; top < 256.0) return top < 100.0 ? 0.0 : (top + 1.0) * by / 16e6;
    return 0.0;
}
Did aTone(Call& c) {
    const int    p     = aPin(c, 0);
    const double hertz = c.num(1, nullptr, 0.0);
    if (!good(c, p)) return Did::Raise;
    c.f.clock += 2.0 * c.m.pace.pin;
    drop(c.m.outs, p), c.m.outs.push_back(p);
    if (hertz > 0.0 ? c.m.pins.pwm(p, hertz, 0.5, c.f.clock) : c.m.pins.output(p, false, c.f.clock)) c.m.acted(c.f.clock);
    if (c.m.pace.intBits == 16) infraredTimer(c.m, 1, toneTick(hertz));
    c.m.jobs.erase(std::remove_if(c.m.jobs.begin(), c.m.jobs.end(), [p](const Job& j) { return j.kind == Job::Silence && j.step == p; }), c.m.jobs.end());
    if (c.n > 2 && c.whole(2, nullptr, 0) > 0) {
        Job j;
        j.kind = Job::Silence, j.step = p, j.when = c.f.clock + c.num(2, nullptr, 0.0) * 1e-3;
        c.m.addJob(j);
    }
    return c.nothing();
}
Did aNoTone(Call& c) {
    if (c.m.pace.intBits == 16) infraredTimer(c.m, 1, toneTick(0.0));
    return c.f.clock += c.m.pace.pin, put(c.m, aPin(c, 0), false, c.f.clock), c.nothing();
}
Did aPulseIn(Call& c) {
    double us;
    if (!good(c, aPin(c, 0))) return Did::Raise;
    const Did d = pulse(c, aPin(c, 0), c.whole(1, nullptr, 1) != 0, c.num(2, nullptr, 1e6) * 1e-6, us, true);
    return d == Did::Done ? c.give(Value::of(static_cast<long long>(std::max(0.0, us)))) : d;
}
template <int Unit>
Did aDelay(Call& c) {
    const double n = static_cast<double>(std::max(0ll, c.whole(0, nullptr, 0)));
    if constexpr (Unit == 0) naps(c.f, c.m.pair ? tickAfter(c.m, c.f.clock, n) : c.f.clock + n * 1e-3);
    else c.f.clock += n * 1e-6;  // (it is busy with waiting)
    return c.nothing();
}
template <int Unit>
Did aNow(Call& c) {
    const double us = (c.f.clock - c.m.began) * 1e6;
    if constexpr (Unit == 0) return c.give(Value::of(static_cast<long long>(us * 1e-3)));
    else return c.give(Value::of(static_cast<long long>(c.m.pace.intBits == 16 ? std::floor(us / 4.0) * 4.0 : us)));  // (an Uno counts in steps of 4 us)
}
Did aRandom(Call& c) {
    const long long a = c.n > 1 ? c.whole(0, nullptr, 0) : 0, b = c.n > 1 ? c.whole(1, nullptr, 0) : c.whole(0, nullptr, 0);
    if (c.m.pace.intBits == 16) {  // the formula of an Uno's own library: without randomSeed() the numbers are the same every time
        if (c.n > 1 ? a >= b : b == 0) return c.give(Value::of(a));
        long long& x = c.m.park;
        if (x == 0) x = 123459876;
        x = 16807 * (x % 127773) - 2836 * (x / 127773);
        if (x < 0) x += 0x7FFFFFFF;
        return c.give(Value::of(a + x % (b - a)));
    }
    return c.give(Value::of(b <= a ? a : a + static_cast<long long>(c.m.random() * static_cast<double>(b - a))));
}
Did aRandomSeed(Call& c) {
    if (c.whole(0, nullptr, 0) != 0) c.m.park = static_cast<std::int32_t>(c.whole(0, nullptr, 0));
    return c.m.seed = 0x9E3779B97F4A7C15ull ^ (static_cast<std::uint64_t>(c.whole(0, nullptr, 0)) * 0xD1342543DE82EF95ull + 1u), c.nothing();
}
Did aToInterrupt(Call& c) {
    const int p = aPin(c, 0);
    return c.give(Value::of(c.m.pace.intBits != 16 ? p : p == 2 ? 0 : p == 3 ? 1 : -1));
}
Did aAttach(Call& c) {
    const int n = aPin(c, 0), how = aPin(c, 2), p = c.m.pace.intBits != 16 ? n : n == 0 ? 2 : n == 1 ? 3 : -1;
    if (p < 0 || !c.m.pins.exists(p)) return c.raise("ValueError", "this pin cannot interrupt a program (on an Uno only pins 2 and 3 can)");
    c.f.clock += c.m.pace.pin;
    c.m.stopWatches(p);
    Watch w;
    w.gpio = p, w.rising = how == 1 || how == 3, w.falling = how == 1 || how == 2, w.call = c.pos[1];
    c.m.addWatch(w);
    return c.nothing();
}
Did aDetach(Call& c) {
    const int n = aPin(c, 0);
    return c.m.stopWatches(c.m.pace.intBits != 16 ? n : n == 0 ? 2 : 3), c.nothing();
}
// The rand() of the C library: that of an AVR has 15 bits, that of the others 31.
Did aRand(Call& c) {
    std::uint64_t& x = c.m.luck;
    if (c.m.pace.intBits != 16) return x = x * 6364136223846793005ull + 1u, c.give(Value::of(static_cast<long long>(x >> 32 & 0x7FFFFFFF)));
    long long y = x ? static_cast<long long>(x) : 123459876;
    y = 16807 * (y % 127773) - 2836 * (y / 127773);
    if (y < 0) y += 0x7FFFFFFF;
    return x = static_cast<std::uint64_t>(y), c.give(Value::of(y % 32768));
}
Did aLuck(Call& c) { return c.m.luck = static_cast<std::uint64_t>(c.whole(0, nullptr, 1)) & 0xFFFFFFFFu, c.nothing(); }
Did aChance(Call& c) { return c.give(Value::of(static_cast<long long>(c.m.random() * 4294967296.0))); }  // esp_random()

// ESP32's PWM. The words of today: ledcAttach(pin, Hz, bits), ledcWrite(pin, duty). Those up to version 2, which most descriptions still have:
// ledcSetup(channel, Hz, bits), ledcAttachPin(pin, channel), ledcWrite(channel, duty): whoever uses the first two means channels.
using Beam = Machine::Beam;
Beam* beamOf(Call& c, int k) {
    const auto it = c.m.beams.find(c.m.channels ? k : 100 + k);
    if (it != c.m.beams.end()) return &it->second;
    return c.raise("ValueError", c.m.channels ? "channel " + std::to_string(k) + " is not set up: ledcSetup(channel, frequency, bits) and ledcAttachPin(pin, channel) come first"
                                              : "ledcAttach(pin, frequency, bits) must come first"), nullptr;
}
bool canBeam(Call& c, double hertz, long long bits) {
    if (hertz > 0.0 && bits >= 1 && bits <= 20 && hertz * std::pow(2.0, static_cast<double>(bits)) <= 8.0e7) return true;
    return c.raise("ValueError", "this chip counts to 2^bits with 80 MHz: " + std::to_string(static_cast<long long>(std::clamp(hertz, 0.0, 1e9))) + " Hz with " + std::to_string(bits) + " bits cannot be"), false;
}
void beam(Machine& m, const Beam& b, double at) {
    const long long full = 1ll << b.bits;
    for (int p : b.pins)
        if (m.pins.pwm(p, b.hertz, b.duty >= full || (b.duty == full - 1 && full > 2) ? 1.0 : static_cast<double>(b.duty) / static_cast<double>(full), at)) m.acted(at);  // (its highest value is all the time)
}
void beam(Call& c, const Beam& b) { beam(c.m, b, c.f.clock); }
bool free(Call& c, int p) {  // takes a pin from the channel that it had
    if (!good(c, p)) return false;
    if (!c.m.pins.canOutput(p)) return c.raise("ValueError", "pin " + std::to_string(p) + " is an input only"), false;
    for (auto& [k, b] : c.m.beams) drop(b.pins, p);
    return true;
}
Did aLedcSetup(Call& c) {
    const long long k = c.whole(0, nullptr, 0), bits = c.whole(2, nullptr, 8);
    const double    hertz = c.num(1, nullptr, 1000.0);
    if (k < 0 || k > 15) return c.raise("ValueError", "an ESP32 has the channels 0 to 15");
    if (!canBeam(c, hertz, bits)) return Did::Raise;
    c.m.channels = true, c.f.clock += c.m.pace.pin;
    for (const int one : {static_cast<int>(k), static_cast<int>(k ^ 1)}) {  // (0 and 1, 2 and 3 ... hang on the same timer)
        if (one != k && !c.m.beams.count(one)) continue;
        Beam& b = c.m.beams[one];
        b.hertz = hertz, b.bits = static_cast<int>(bits);
        beam(c, b);
    }
    return c.give(Value::of(hertz));
}
Did aLedcPin(Call& c) {  // pin, channel
    const int p = aPin(c, 0), k = aPin(c, 1);
    if (k < 0 || k > 15) return c.raise("ValueError", "an ESP32 has the channels 0 to 15");
    if (!free(c, p)) return Did::Raise;
    c.m.channels = true, c.f.clock += c.m.pace.pin;
    Beam& b = c.m.beams[k];  // (as it was, or will be set up)
    b.pins.push_back(p), beam(c, b);
    return c.nothing();
}
Did aLedcAttach(Call& c) {
    const int p = aPin(c, 0);
    if (!canBeam(c, c.num(1, nullptr, 1000.0), c.whole(2, nullptr, 8)) || !free(c, p)) return Did::Raise;
    c.f.clock += c.m.pace.pin;
    Beam& b = c.m.beams[100 + p];
    b.hertz = c.num(1, nullptr, 1000.0), b.bits = static_cast<int>(c.whole(2, nullptr, 8)), b.duty = 0, b.pins = {p};
    beam(c, b);
    return c.give(Value::of(1));
}
Did aLedcDetach(Call& c) {
    if (!free(c, aPin(c, 0))) return Did::Raise;
    return c.f.clock += c.m.pace.pin, put(c.m, aPin(c, 0), false, c.f.clock), c.give(Value::of(1));
}
Did aLedcWrite(Call& c) {
    Beam* b = beamOf(c, aPin(c, 0));
    if (!b) return Did::Raise;
    b->duty = c.whole(1, nullptr, 0), c.f.clock += c.m.pace.pin;
    return beam(c, *b), c.give(Value::of(1));
}
template <bool Hertz>
Did aLedcRead(Call& c) {
    const Beam* b = beamOf(c, aPin(c, 0));
    return !b ? Did::Raise : Hertz ? c.give(Value::of(b->duty > 0 ? static_cast<long long>(b->hertz) : 0)) : c.give(Value::of(b->duty));
}
Did aLedcHertz(Call& c) {  // ledcChangeFrequency(channel or pin, Hz, bits)
    Beam* b = beamOf(c, aPin(c, 0));
    if (!b || !canBeam(c, c.num(1, nullptr, 1000.0), c.whole(2, nullptr, 8))) return Did::Raise;
    b->hertz = c.num(1, nullptr, 1000.0), b->bits = static_cast<int>(c.whole(2, nullptr, 8)), c.f.clock += c.m.pace.pin;
    return beam(c, *b), c.give(Value::of(static_cast<long long>(b->hertz)));
}
Did sounds(Call& c, double hertz) {
    Beam* b = beamOf(c, aPin(c, 0));
    if (!b) return Did::Raise;
    c.f.clock += c.m.pace.pin;
    if (hertz > 0.0) b->hertz = hertz, b->bits = 10, b->duty = 512;
    else b->duty = 0;
    return beam(c, *b), c.give(Value::of(static_cast<long long>(hertz)));
}
Did aLedcTone(Call& c) { return sounds(c, c.num(1, nullptr, 0.0)); }
Did aLedcNote(Call& c) {  // channel or pin, note (0: C), octave
    static const double kNotes[] = {4186, 4435, 4699, 4978, 5274, 5588, 5920, 6272, 6645, 7040, 7459, 7902};
    const long long     note = c.whole(1, nullptr, 0), octave = c.whole(2, nullptr, 4);
    if (note < 0 || note > 11 || octave < 0 || octave > 8) return c.raise("ValueError", "there are the notes NOTE_C to NOTE_B, and the octaves 0 to 8");
    return sounds(c, std::floor(kNotes[note] / std::pow(2.0, static_cast<double>(8 - octave))));
}
template <int Bits>
Did aResolution(Call& c) { return c.m.pace.pwmRange = Bits == 0 ? c.m.pace.pwmRange : 0, (Bits == 0 ? c.m.pace.adcBits : c.m.pace.pwmBits) = static_cast<int>(std::clamp(c.whole(0, nullptr, 8), 1ll, 16ll)), c.nothing(); }
// AVR: wdt_enable(WDTO_2S), wdt_reset(), wdt_disable(); a timer of its own, 16 ms << n
Did aDogs(Call& c) {
    const Value dog = Value::of(static_cast<Object*>(c.m.make<Gadget>(Thing::Dog, "WDT")));
    c.m.globals[static_cast<size_t>(c.m.name(".dog"))] = dog;
    return guard(c, dog, 0.016 * static_cast<double>(1 << std::clamp(static_cast<int>(c.whole(0, nullptr, 7)), 0, 9))), c.nothing();
}
template <bool Feeds>
Did aDog(Call& c) {
    const Value dog = c.m.globals[static_cast<size_t>(c.m.name(".dog"))];
    if (!dog.is(Sort::Gadget) || !c.m.hasJob(static_cast<Gadget*>(dog.o))) return c.nothing();
    if (Feeds) guard(c, dog, static_cast<Gadget*>(dog.o)->num[0]);
    else c.m.stopJobs(static_cast<Gadget*>(dog.o));
    return c.nothing();
}

// Servo.h: num[1], [2]: the pulse at 0 and 180 degrees (us), num[0]: the pulse now
void aim(Call& c, Gadget& g) {
    if (g.pins[0] >= 0 && c.m.pins.pwm(g.pins[0], 50.0, g.num[0] / 20000.0, c.f.clock)) c.m.acted(c.f.clock);
}
Did vAttach(Call& c) {
    Gadget& g = mine(c);
    if (!good(c, aPin(c, 0))) return Did::Raise;
    c.f.clock += c.m.pace.pin;
    g.pins[0] = aPin(c, 0), g.num[1] = c.num(1, nullptr, 544.0), g.num[2] = c.num(2, nullptr, 2400.0);
    if (g.num[0] == 0.0) g.num[0] = 1500.0;
    return aim(c, g), c.give(Value::of(0));
}
Did vWrite(Call& c) {
    Gadget&      g = mine(c);
    const double x = c.num(0, nullptr, 0.0);
    c.f.clock += c.m.pace.pin;
    g.num[0] = std::floor(x >= 544.0 ? x : g.num[1] + std::clamp(x, 0.0, 180.0) / 180.0 * (g.num[2] - g.num[1]));
    return aim(c, g), c.nothing();
}
Did vMicros(Call& c) { return c.f.clock += c.m.pace.pin, mine(c).num[0] = c.num(0, nullptr, 1500.0), aim(c, mine(c)), c.nothing(); }
Did vRead(Call& c) {
    const Gadget& g = mine(c);
    return c.give(Value::of(static_cast<long long>((std::floor(g.num[0]) + 1.0 - g.num[1]) * 180.0 / std::max(1.0, g.num[2] - g.num[1]))));  // (as the real one reckons: 1500 us are 92)
}
Did vDetach(Call& c) {
    Gadget& g = mine(c);
    c.f.clock += c.m.pace.pin;
    put(c.m, g.pins[0], false, c.f.clock);
    g.pins[0] = -1;
    return c.nothing();
}

// Serial goes to the console of the computer that it is programmed from. On an Uno and an ESP32 the chip that makes USB of it
// hangs at two pins, and whatever is joined to them takes part too. num[0]: ms that a read waits for more, num[1]: how a byte is
// framed (serial.cpp); flag[1]: it has begun.
int usbPin(const Machine& m, bool out) {
    const bool esp = m.pins.canDac(25);
    return m.pace.intBits == 16 ? (out ? 1 : 0) : esp ? (out ? 1 : 3) : -1;
}
// 64 characters wait in the chip; whoever prints more has to wait until they are out.
Did say(Call& c, const std::string& s) {
    c.m.print(s);
    const double from = std::max(c.m.sent, c.f.clock);
    const bool   on   = mine(c).flag[1];
    c.m.sent          = sendsBytes(c.m, on ? usbPin(c.m, true) : -1, c.m.baud, on ? static_cast<int>(mine(c).num[1]) : 0x108, s, from, c.f.clock);
    const double one  = 10.0 / c.m.baud;
    c.f.clock = std::max(c.f.clock + 1e-6 * static_cast<double>(s.size()), c.m.sent - 64.0 * one);
    return c.give(Value::of(static_cast<long long>(s.size())));
}
// A number with decimals: step by step as Arduino's own Print does it, so that even its wrong last digits are the same.
// single: the board's double is a float.
std::string decimals(double x, int digits, bool single) {
    const auto as = [single](double v) { return single ? static_cast<double>(static_cast<float>(v)) : v; };
    if (std::isnan(x)) return "nan";
    if (std::isinf(x)) return "inf";
    if (std::fabs(x) > 4294967040.0) return "ovf";
    std::string s    = x < 0.0 ? "-" : "";
    double      half = 0.5;
    for (int i = 0; i < digits; ++i) half = as(half / 10.0);
    x                = as(std::fabs(x) + half);
    const auto whole = static_cast<unsigned long long>(x);
    double     rest  = as(x - as(static_cast<double>(whole)));
    s += std::to_string(whole);
    if (digits > 0) s += '.';
    for (int i = 0; i < digits; ++i) {
        rest             = as(rest * 10.0);
        const auto digit = static_cast<unsigned>(rest);
        s += std::to_string(digit);
        rest = as(rest - digit);
    }
    return s;
}
}  // namespace
// A whole number in any base: a negative one as its bits (of which it has so many), apart from base 10.
std::string inBase(long long v, long long base, int bits, bool capitals) {
    if (base < 2 || base > 36) base = 10;
    if (base == 10) return std::to_string(v);
    auto        u = static_cast<unsigned long long>(v);
    std::string s;
    if (bits < 64) u &= (1ull << bits) - 1;
    do s += (capitals ? "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ" : "0123456789abcdefghijklmnopqrstuvwxyz")[u % static_cast<unsigned long long>(base)];
    while ((u /= static_cast<unsigned long long>(base)) > 0);
    std::reverse(s.begin(), s.end());
    return s;
}
namespace {
std::string said(Call& c) {
    if (c.n < 1) return "";
    const Value& v = c.pos[0];
    if (v.t == Value::tFloat) return decimals(v.f, static_cast<int>(std::clamp(c.whole(1, nullptr, 2), 0ll, 20ll)), c.m.pace.intBits == 16);
    if (v.whole() && c.n > 1) return inBase(v.i, c.whole(1, nullptr, 10), 32, true);
    return v.t == Value::tBool ? std::string(v.i ? "1" : "0") : c.m.show(v);
}
}  // namespace
Did arduinoText(Call& c) { return c.give(c.m.str(said(c))); }
namespace {
Did yBegin(Call& c) {
    Machine& m = c.m;
    m.baud     = std::clamp(c.num(0, nullptr, 9600.0), 300.0, 4e6);
    if (m.pace.intBits == 16) {  // (its 16 MHz can only be divided by whole numbers: 115200 is 2 % too fast)
        const double n = m.baud == 57600.0 ? 0.0 : std::floor((16e6 / 4.0 / m.baud - 1.0) / 2.0);
        m.baud = n >= 1.0 && n <= 4095.0 ? 2e6 / (n + 1.0) : 1e6 / (std::floor((16e6 / 8.0 / m.baud - 1.0) / 2.0) + 1.0);
    }
    const int out = usbPin(m, true), in = usbPin(m, false), frame = static_cast<int>(c.whole(1, nullptr, 0x108));
    if (out < 0) return c.nothing();
    if (m.pins.output(out, true, c.f.clock)) m.acted(c.f.clock);
    if (m.pins.input(in, m.pace.intBits == 16 ? PinHost::None : PinHost::Up, c.f.clock)) m.acted(c.f.clock);
    Listening l;
    l.gpio = in, l.baud = m.baud, l.bits = std::clamp(frame & 15, 5, 8), l.parity = frame >> 4 & 3, l.room = m.pace.intBits == 16 ? 63 : 255;
    m.pins.hearken(0, l, c.f.clock);
    return mine(c).num[1] = frame, mine(c).flag[1] = true, c.nothing();
}
Did yEnd(Call& c) {
    Machine& m = c.m;
    c.f.clock  = std::max(c.f.clock, m.sent);
    if (!mine(c).flag[1]) return c.nothing();
    m.pins.hearken(0, Listening{}, c.f.clock);
    for (bool out : {true, false})
        if (m.pins.input(usbPin(m, out), PinHost::None, c.f.clock)) m.acted(c.f.clock);
    return mine(c).flag[1] = false, c.nothing();
}
// What has come in at its pin joins what was typed. False: it is not known yet.
bool known(const Call& c) { return !mine(c).flag[1] || c.m.pins.listen(0, c.f.clock, false) >= c.f.clock; }
bool fetch(Call& c) {
    if (!known(c)) return false;
    Inbox* in = mine(c).flag[1] ? c.m.pins.heard(0) : nullptr;
    for (; in && !in->got.empty() && in->got.front().at <= c.f.clock; in->got.pop_front()) c.m.typed += static_cast<char>(in->got.front().byte);
    return true;
}
// Waits until there are more than so many characters: 1 there are, 0 it has to be asked once more, -1 none has come in time.
int oneMore(Call& c, size_t than) {
    Machine& m = c.m;
    Fiber&   f = c.f;
    for (;;) {
        if (!fetch(c)) return 0;
        const int have = static_cast<int>(m.typed.size());
        if (f.stage != have + 1) f.stage = have + 1, f.since = f.clock;  // (each of them gets the whole time)
        if (m.typed.size() > than) return 1;
        const double end = f.since + 1e-3 * mine(c).num[0];
        if (f.clock >= end) return -1;
        const double to = std::min(m.limit, end), got = mine(c).flag[1] ? m.pins.listen(0, to, true) : to;
        if (got <= f.clock) return 0;
        f.clock = got;
    }
}
Did yPrint(Call& c) { return say(c, said(c)); }
Did yPrintln(Call& c) { return say(c, said(c) + "\r\n"); }
Did yWrite(Call& c) {
    std::string s;
    if (c.n > 1) {  // an array or a text, and how many of its bytes
        if (c.pos[0].is(Sort::List))
            for (const Value& v : static_cast<List*>(c.pos[0].o)->v) s += static_cast<char>(v.i);
        else if (c.pos[0].is(Sort::Bytes)) s = static_cast<Bytes*>(c.pos[0].o)->text();
        else s = c.m.show(c.pos[0]);
        const long long n = c.pos[1].i;
        if (n < 0 || n > static_cast<long long>(s.size())) return c.raise("IndexError", "write() with " + std::to_string(n) + " bytes, and there are " + std::to_string(s.size()) + " (a real one would send other memory)");
        s.resize(static_cast<size_t>(n));
    } else {
        s = c.n > 0 && c.pos[0].whole() ? std::string(1, static_cast<char>(c.pos[0].i)) : said(c);
    }
    return say(c, s);
}
Did yAvailable(Call& c) {
    if (c.f.stage == 0) c.f.stage = 1, c.f.clock += 1e-6;
    if (!known(c)) return Did::Again;
    c.f.stage = 0;
    return c.give(Value::of(static_cast<long long>(c.m.typed.size() + (mine(c).flag[1] ? cameIn(c.m, 0, c.f.clock) : 0))));
}
template <bool Take>  // read() and peek()
Did yNext(Call& c) {
    if (c.f.stage == 0) c.f.stage = 1, c.f.clock += 1e-6;
    if (!known(c)) return Did::Again;
    c.f.stage      = 0;
    std::string& s = c.m.typed;
    if (s.empty() && mine(c).flag[1] && cameIn(c.m, 0, c.f.clock) > 0) {
        std::deque<Heard>& all = c.m.pins.heard(0)->got;
        const int          b   = all.front().byte;
        if (Take) all.pop_front();
        return c.give(Value::of(b));
    }
    if (s.empty()) return c.give(Value::of(-1));
    const int b = static_cast<unsigned char>(s[0]);
    if (Take) s.erase(0, 1);
    return c.give(Value::of(b));
}
// Text up to a character, or all of it; a real one waits for a second in case that more comes.
Did taken(Call& c, const std::string& until) {
    std::string& s = c.m.typed;
    if (!fetch(c)) return Did::Again;
    for (;;) {
        const size_t at = until.empty() ? std::string::npos : s.find(until);
        const int    r  = at == std::string::npos ? oneMore(c, s.size()) : -1;
        if (r == 0) return Did::Again;
        if (r > 0) continue;
        c.f.stage = 0;
        const std::string t = s.substr(0, at);
        s.erase(0, at == std::string::npos ? at : at + until.size());
        return c.give(c.m.str(t));
    }
}
Did yReadString(Call& c) { return taken(c, ""); }
Did yFind(Call& c) {  // reads until these characters have come: did they?
    const Value* v = c.get(0, nullptr);
    if (!isText(v)) return c.raise("TypeError", "find() looks for a text");
    std::string&      s    = c.m.typed;
    const std::string want = text(*v);
    if (!fetch(c)) return Did::Again;
    for (;;) {
        const size_t at = s.find(want);
        const int    r  = at == std::string::npos ? oneMore(c, s.size()) : -1;
        if (r == 0) return Did::Again;
        if (r > 0) continue;
        c.f.stage = 0;
        s.erase(0, at == std::string::npos ? at : at + want.size());
        return c.give(Value::of(at != std::string::npos));
    }
}
Did yReadUntil(Call& c) {
    const Value* v = c.get(0, nullptr);
    return taken(c, isText(v) ? text(*v) : std::string(1, static_cast<char>(v ? v->i : '\n')));
}
template <bool Until>  // readBytesUntil(character, array, how many) and readBytes(array, how many)
Did yReadBytes(Call& c) {
    std::string& s = c.m.typed;
    if (c.pos[Until].o == nullptr || !c.pos[Until].is(Sort::List)) return c.raise("TypeError", "an array is needed, into which the characters are written");
    std::vector<Value>& to   = static_cast<List*>(c.pos[Until].o)->v;
    const long long     most = c.pos[Until + 1].i;
    if (most < 0 || most > static_cast<long long>(to.size())) return c.raise("IndexError", "up to " + std::to_string(most) + " characters for an array of " + std::to_string(to.size()) + " (a real one would write behind it)");
    const size_t room = static_cast<size_t>(most);
    if (!fetch(c)) return Did::Again;
    for (;;) {
        const size_t at = Until ? s.find(static_cast<char>(c.pos[0].i)) : std::string::npos;
        if (at == std::string::npos && s.size() < room) {
            const int r = oneMore(c, s.size());
            if (r == 0) return Did::Again;
            if (r > 0) continue;
        }
        c.f.stage = 0;
        const size_t n = std::min({s.size(), room, at});
        const bool plus = c.m.pace.intBits != 16 || (c.n > Until + 2 && c.pos[Until + 2].i);  // (an array of bytes)
        for (size_t i = 0; i < n; ++i) to[i] = Value::of(static_cast<int>(plus ? static_cast<unsigned char>(s[i]) : static_cast<signed char>(s[i])));
        s.erase(0, n + static_cast<size_t>(n == at && n < room));  // (the character itself goes too)
        return c.give(Value::of(static_cast<long long>(n)));
    }
}
template <bool Whole>
Did yParse(Call& c) {
    std::string& s = c.m.typed;
    if (!fetch(c)) return Did::Again;
    for (;;) {
        const size_t a = s.find_first_of("-0123456789");
        size_t       b = a == std::string::npos ? a : a + 1;
        while (b < s.size() && ((s[b] >= '0' && s[b] <= '9') || (!Whole && s[b] == '.'))) ++b;
        if (b >= s.size()) {  // (more digits may follow)
            const int r = oneMore(c, s.size());
            if (r == 0) return Did::Again;
            if (r > 0) continue;
        }
        c.f.stage = 0;
        const double x = a == std::string::npos ? 0.0 : std::atof(s.substr(a, b - a).c_str());
        s.erase(0, b);
        return c.give(Whole ? Value::of(static_cast<long long>(x)) : Value::of(x));
    }
}
Did yFlush(Call& c) { return c.f.clock = std::max(c.f.clock, c.m.sent), c.nothing(); }
Did yPrintf(Call& c) {  // (the ESP32 has it)
    std::string out;
    if (!formatC(c.m, text(c.pos[0]), std::vector<Value>(c.pos + 1, c.pos + c.n), out)) return Did::Raise;
    return say(c, out);
}
Did yPatience(Call& c) { return mine(c).num[0] = c.num(0, nullptr, 1000.0), c.nothing(); }
Did yHowLong(Call& c) { return c.give(Value::of(static_cast<long long>(mine(c).num[0]))); }
Did yRoom(Call& c) { return c.give(Value::of(c.m.pace.intBits == 16 ? 63 : 128)); }
Did aNothing(Call& c) { return c.nothing(); }
Did aQuiet(Call& c) {  // noInterrupts(): one that is being served comes to its end first
    if (c.f.priority >= kUrgent) return c.nothing();
    if (std::any_of(c.m.fibers.begin(), c.m.fibers.end(), [](const auto& g) { return g->priority >= kUrgent && g->begun && !g->done; })) return parks(c.f, kForever), Did::Again;
    c.f.stage = 0;
    return c.m.alone = c.f.number, c.m.aloneOn = c.f.on, c.m.aloneTimes = 1, c.nothing();
}
Did aLoud(Call& c) {  // interrupts()
    if (c.m.alone == c.f.number) c.m.unmask(c.f.clock);
    return c.nothing();
}
Did aGiveWay(Call& c) {  // yield(): other tasks that are as urgent may go first
    if (c.m.shares()) c.m.cores[c.f.on].since = -1e9, c.m.asksAnew();
    return c.nothing();
}

struct Named {
    const char* name;
    NativeFn    fn;
};
const Named kArduino[] = {
    {"pinMode", aMode}, {"digitalWrite", aWrite}, {"digitalRead", aRead}, {"analogRead", aAnalogRead<false>}, {"analogReadMilliVolts", aAnalogRead<true>}, {"analogWrite", aAnalogWrite}, {"dacWrite", aDacWrite}, {"tone", aTone},
    {"noTone", aNoTone}, {"pulseIn", aPulseIn}, {"delay", aDelay<0>}, {"delayMicroseconds", aDelay<1>}, {"millis", aNow<0>}, {"micros", aNow<1>}, {"random", aRandom},
    {"randomSeed", aRandomSeed}, {"digitalPinToInterrupt", aToInterrupt}, {"attachInterrupt", aAttach}, {"detachInterrupt", aDetach}, {"ledcAttach", aLedcAttach}, {"ledcWrite", aLedcWrite},
    {"ledcSetup", aLedcSetup}, {"ledcAttachPin", aLedcPin}, {"ledcDetach", aLedcDetach}, {"ledcDetachPin", aLedcDetach}, {"ledcRead", aLedcRead<false>}, {"ledcReadFreq", aLedcRead<true>},
    {"ledcChangeFrequency", aLedcHertz}, {"ledcWriteTone", aLedcTone}, {"ledcWriteNote", aLedcNote}, {"analogWriteFrequency", aPwmHertz}, {"analogWriteFreq", aPwmHertz}, {"analogWriteRange", aPwmRange},
    {"analogSetAttenuation", aAttenuation}, {"analogSetPinAttenuation", aAttenuation}, {"rand", aRand}, {"srand", aLuck}, {"esp_random", aChance}, {"PORT", aPort}, {"PORT=", aSetPort},
    {"wdt_enable", aDogs}, {"wdt_reset", aDog<true>}, {"wdt_disable", aDog<false>},
    {"analogReadResolution", aResolution<0>}, {"analogWriteResolution", aResolution<1>}, {"noInterrupts", aQuiet}, {"interrupts", aLoud}, {"yield", aGiveWay}, {"shiftOut", aShiftOut}, {"shiftIn", aShiftIn}, {"analogReference", aReference}};

// ---- Which method belongs to what ------------------------------------------------------------------------------------------------------------------------------
const struct {
    Thing       thing;
    const char* name;
    NativeFn    fn;
} kMethods[] = {
    {Thing::Output, "on", zOn}, {Thing::Output, "off", zOff}, {Thing::Output, "toggle", zToggle}, {Thing::Output, "blink", zBlink}, {Thing::Output, "beep", zBlink},
    {Thing::Pwm, "on", zOn}, {Thing::Pwm, "off", zOff}, {Thing::Pwm, "toggle", zToggle}, {Thing::Pwm, "blink", zBlink}, {Thing::Pwm, "pulse", zPulse},
    {Thing::Rgb, "on", zOn}, {Thing::Rgb, "off", zOff}, {Thing::Rgb, "toggle", zToggle}, {Thing::Rgb, "blink", zBlink}, {Thing::Rgb, "pulse", zPulse},
    {Thing::Tonal, "play", zPlay}, {Thing::Tonal, "stop", zHush},
    {Thing::Button, "wait_for_press", zWait<true>}, {Thing::Button, "wait_for_release", zWait<false>}, {Thing::Button, "wait_for_active", zWait<true>},
    {Thing::Button, "wait_for_inactive", zWait<false>}, {Thing::Button, "wait_for_motion", zWait<true>}, {Thing::Button, "wait_for_no_motion", zWait<false>},
    {Thing::Button, "wait_for_line", zWait<true>}, {Thing::Button, "wait_for_no_line", zWait<false>},
    {Thing::Motor, "forward", zDrive<1>}, {Thing::Motor, "backward", zDrive<-1>}, {Thing::Motor, "stop", zDrive<0>}, {Thing::Motor, "reverse", zDrive<2>},
    {Thing::Servo, "min", zTurn<-1>}, {Thing::Servo, "mid", zTurn<0>}, {Thing::Servo, "max", zTurn<1>}, {Thing::Servo, "detach", zTurn<9>},
    {Thing::GpioPwm, "start", gStart}, {Thing::GpioPwm, "stop", gStop}, {Thing::GpioPwm, "ChangeDutyCycle", gDuty}, {Thing::GpioPwm, "ChangeFrequency", gFrequency},
    {Thing::Pin, "value", mValue}, {Thing::Pin, "__call__", mValue}, {Thing::Pin, "on", mOn}, {Thing::Pin, "high", mOn}, {Thing::Pin, "off", mOff}, {Thing::Pin, "low", mOff},
    {Thing::Pin, "toggle", mToggle}, {Thing::Pin, "init", mInit}, {Thing::Pin, "irq", mIrq},
    {Thing::PinPwm, "freq", mPwmSet<0>}, {Thing::PinPwm, "duty_u16", mPwmSet<1>}, {Thing::PinPwm, "duty", mPwmSet<2>}, {Thing::PinPwm, "duty_ns", mPwmSet<3>}, {Thing::PinPwm, "deinit", mPwmEnd},
    {Thing::PinPwm, "init", mPwmInit},
    {Thing::PinAdc, "read_u16", mRead<0>}, {Thing::PinAdc, "read", mRead<1>}, {Thing::PinAdc, "read_uv", mRead<2>}, {Thing::PinAdc, "atten", mAtten}, {Thing::PinAdc, "width", mWidth},
    {Thing::PinDac, "write", mDacWrite}, {Thing::Dog, "feed", mFeed}, {Thing::Timer, "init", mTimerInit}, {Thing::Timer, "deinit", mTimerEnd},
    {Thing::Thread, "start", hStart}, {Thing::Thread, "join", hJoin}, {Thing::Thread, "is_alive", hAlive}, {Thing::Thread, "cancel", hCancel},
    {Thing::Event, "set", eSet}, {Thing::Event, "clear", eClear}, {Thing::Event, "is_set", eIsSet}, {Thing::Event, "wait", eWait},
    {Thing::Lock, "acquire", kAcquire}, {Thing::Lock, "release", kRelease}, {Thing::Lock, "locked", eIsSet}, {Thing::Lock, "__enter__", kAcquire}, {Thing::Lock, "__exit__", kRelease},
    {Thing::ArduinoServo, "attach", vAttach}, {Thing::ArduinoServo, "write", vWrite}, {Thing::ArduinoServo, "writeMicroseconds", vMicros}, {Thing::ArduinoServo, "read", vRead},
    {Thing::ArduinoServo, "detach", vDetach}, {Thing::ArduinoServo, "attached", [](Call& c) { return c.give(Value::of(mine(c).pins[0] >= 0 ? 1 : 0)); }},
    {Thing::Serial, "begin", yBegin}, {Thing::Serial, "print", yPrint}, {Thing::Serial, "println", yPrintln}, {Thing::Serial, "write", yWrite}, {Thing::Serial, "available", yAvailable},
    {Thing::Serial, "read", yNext<true>}, {Thing::Serial, "peek", yNext<false>}, {Thing::Serial, "readString", yReadString}, {Thing::Serial, "readStringUntil", yReadUntil}, {Thing::Serial, "readBytes", yReadBytes<false>}, {Thing::Serial, "readBytesUntil", yReadBytes<true>}, {Thing::Serial, "parseInt", yParse<true>},
    {Thing::Serial, "parseFloat", yParse<false>}, {Thing::Serial, "flush", yFlush}, {Thing::Serial, "printf", yPrintf}, {Thing::Serial, "setTimeout", yPatience}, {Thing::Serial, "end", yEnd},
    {Thing::Serial, "getTimeout", yHowLong}, {Thing::Serial, "find", yFind}, {Thing::Serial, "availableForWrite", yRoom}, {Thing::Serial, "setRxBufferSize", aNothing}, {Thing::Serial, "setDebugOutput", aNothing}, {Thing::Serial, "setTxBufferSize", aNothing}};

bool anyOf(const std::string& s, std::initializer_list<const char*> names) {
    return std::any_of(names.begin(), names.end(), [&s](const char* n) { return s == n; });
}

}  // namespace
// watch(pin, function, argument or None, how): attachInterruptArg()
Did espWatch(Call& c) {
    const int p = aPin(c, 0), how = aPin(c, 3);
    if (!c.m.pins.exists(p)) return c.raise("ValueError", "this board has no pin " + std::to_string(p));
    c.f.clock += c.m.pace.pin;
    c.m.stopWatches(p);
    Watch w;
    if (how < 1) return c.nothing();
    w.gpio = p, w.rising = how == 1 || how == 3, w.falling = how == 1 || how == 2, w.call = c.pos[1], w.arg = c.pos[2];
    return c.m.addWatch(w), c.nothing();
}
// guard(None or what it gave, s): a watchdog that has to hear of the program again before that; below 0: it sleeps
Did espGuard(Call& c) {
    const double seconds = c.num(1, nullptr, 5.0);
    const Value  dog     = c.pos[0].is(Sort::Gadget) ? c.pos[0] : Value::of(static_cast<Object*>(c.m.make<Gadget>(Thing::Dog, "WDT")));
    if (seconds < 0.0) return c.m.stopJobs(static_cast<Gadget*>(dog.o)), c.nothing();
    return guard(c, dog, seconds), c.give(dog);
}
// fade(pin or channel, from, to, ms, function or None, its argument or None): ledcFade()
Did espFade(Call& c) {
    const int k = aPin(c, 0);
    Beam*     b = beamOf(c, k);
    if (!b) return Did::Raise;
    const Value  gadget = Value::of(static_cast<Object*>(c.m.make<Gadget>(Thing::Post, "fade")));
    Gadget&      g      = *static_cast<Gadget*>(gadget.o);
    if (c.n > 4) g.call[0] = c.pos[4];
    if (c.n > 5) g.call[1] = c.pos[5];
    Job j;
    j.kind = Job::Fade, j.gadget = gadget, j.when = c.f.clock += c.m.pace.pin, j.step = c.m.channels ? k : 100 + k;
    j.part[0] = j.when, j.part[1] = 1e-3 * std::max(0.0, c.num(3, nullptr, 0.0)), j.part[2] = c.num(1, nullptr, 0.0), j.part[3] = c.num(2, nullptr, 0.0);
    b->duty = c.whole(1, nullptr, 0), beam(c, *b);
    return c.m.addJob(j), c.give(Value::of(1));
}

const std::vector<Entry>& gpiozeroEntries() { return kGpiozero; }
const std::vector<Entry>& gpioEntries() { return kGpio; }
const std::vector<Entry>& machineEntries() { return kMachine; }

NativeFn arduinoFunction(const std::string& name) {
    for (const Named& k : kArduino)
        if (name == k.name) return k.fn;
    return nullptr;
}
std::vector<std::string> gadgetNames() {
    std::vector<std::string> all;
    for (const auto& k : kMethods) all.push_back(k.name);
    return all;
}
NativeFn gadgetMethod(const Gadget& g, const std::string& name) {
    for (const auto& k : kMethods)
        if (k.thing == g.thing && name == k.name) return k.fn;
    if (g.thing <= Thing::Distance) {
        if (name == "close" || name == "__exit__") return zClose;
        if (name == "__enter__") return zEnter;
    }
    if (g.thing == Thing::Network || g.thing == Thing::Tensor) return networkMethod(g, name);
    if (g.thing == Thing::Film) return cameraMethod(name);
    if (g.thing == Thing::Hearing) return infraredMethod(name);
    if (g.thing == Thing::Target) return targetMethod(g, name);
    if (g.thing >= Thing::Card) return cardMethod(g, name);
    return g.thing == Thing::Canvas ? canvasMethod(name) : g.thing == Thing::File ? fileMethod(name) : portMethod(g, name);
}

// ---- What can be asked of them -------------------------------------------------------------------------------------------------------------------------------------
NativeFn gadgetCall(const Gadget& g) { return g.thing == Thing::Pin ? mValue : nullptr; }
Did      gadgetAttribute(Machine& m, Fiber& f, Gadget& g, const std::string& name, Value& out) {
    if (int k; m.language == Language::MicroPython && constantOf(g.name, name, k)) return out = Value::of(k), Did::Done;  // (pin.OUT)
    auto is = [&name](std::initializer_list<const char*> names) { return anyOf(name, names); };
    auto give = [&out](Value v) { return out = std::move(v), Did::Done; };
    auto oops = [&m](const char* cls, const std::string& s) { return m.thrown_ = m.exception(cls, s), Did::Raise; };
    if (is({"pin"}) && g.thing <= Thing::Servo) return give(m.str(pinName(m, g.pins[0])));
    if (g.thing == Thing::File && fileAttribute(m, g, name, out)) return Did::Done;
    if (g.thing == Thing::Target && targetAttribute(m, g, name, out)) return Did::Done;
    if (is({"closed"})) return give(Value::of(g.pins[0] < 0));
    if (is({"values"}) && g.thing <= Thing::Distance) {  // one after the other, without end (books_zero.cpp)
        const Value all = m.globals[static_cast<size_t>(m.name("_zero:_values"))];
        if (all.nothing()) return Did::Unknown;
        return m.callNow(f, all, {Value::of(static_cast<Object*>(&g))}, out) ? Did::Done : Did::Raise;
    }
    if (is({"source"}) && fed(g)) return give(g.call[0].nothing() ? Value::none() : g.call[0]);
    if (is({"source_delay"}) && fed(g)) return give(g.call[1].nothing() ? Value::of(0.01) : g.call[1]);
    if (g.thing <= Thing::Distance && g.pins[0] < 0 && gadgetMethod(g, name) == nullptr) return oops("RuntimeError", "this " + std::string(g.name) + " is closed");
    switch (g.thing) {
        case Thing::Output: case Thing::Pwm:
            if (is({"value"})) return give(g.thing == Thing::Pwm ? Value::of(g.num[0]) : Value::of(g.num[0] > 0.5 ? 1 : 0));
            if (is({"is_lit", "is_active"})) return give(Value::of(g.num[0] > 0.0));
            if (is({"active_high"})) return give(Value::of(g.flag[0]));
            if (is({"frequency"}) && g.thing == Thing::Pwm) return give(Value::of(g.num[4]));
            break;
        case Thing::Rgb: {
            const auto part = [&g](int k) { return g.flag[1] ? Value::of(g.num[k]) : Value::of(g.num[k] > 0.5 ? 1 : 0); };
            if (is({"value"})) return give(m.list({part(0), part(1), part(2)}, Sort::Tuple));
            if (is({"is_lit", "is_active"})) return give(Value::of(g.num[0] + g.num[1] + g.num[2] > 0.0));
            if (!is({"color", "red", "green", "blue"})) break;
            const Value make = m.globals[static_cast<size_t>(m.name("_zero:_colour"))];  // (these are colorzero's: books_zero.cpp)
            if (make.nothing()) break;
            return m.callNow(f, make, {Value::of(static_cast<Object*>(&g)), m.str(name)}, out) ? Did::Done : Did::Raise;
        }
        case Thing::Tonal:
            if (is({"is_active"})) return give(Value::of(g.num[0] > 0.0));
            if (is({"tone", "value"})) return give(g.num[0] > 0.0 ? Value::of(g.num[0]) : Value::none());
            break;
        case Thing::Button: {
            if (is({"when_pressed", "when_activated", "when_motion", "when_line"})) return give(g.call[0].nothing() ? Value::none() : g.call[0]);
            if (is({"when_released", "when_deactivated", "when_no_motion", "when_no_line"})) return give(g.call[1].nothing() ? Value::none() : g.call[1]);
            if (is({"when_held"})) return give(g.call[2].nothing() ? Value::none() : g.call[2]);
            if (is({"is_held"})) return give(Value::of(g.flag[2]));
            const bool whole = name == "value";
            if (!whole && !is({"is_pressed", "is_active", "motion_detected", "line_detected"})) break;
            if (m.pins.seen() < f.clock) return Did::Again;
            const bool active = m.pins.level(g.pins[0], f.clock) == g.flag[0];
            f.clock += kLibrary;
            return give(whole ? Value::of(active ? 1 : 0) : Value::of(active));
        }
        case Thing::Input: {  // LightSensor
            if (!is({"value", "light_detected"})) break;
            double    v;
            const Did d = light(m, f, g, v);
            return d == Did::Done ? give(name == "value" ? Value::of(v) : Value::of(v > 0.1)) : d;
        }
        case Thing::Motor:
            if (is({"value"})) return give(Value::of(turning(g, 0) - turning(g, 1)));
            if (is({"is_active"})) return give(Value::of(turning(g, 0) + turning(g, 1) > 0.0));
            if (is({"forward_device", "backward_device"}) || (is({"enable_device"}) && g.pins[2] >= 0)) {
                if (!piece(g, 0)) {
                    std::vector<Value> all;
                    for (int k = 0; k < 3; ++k) {
                        const bool wave = k < 2 && g.flag[1];
                        Gadget*    d    = m.make<Gadget>(wave ? Thing::Pwm : Thing::Output, wave ? "PWMOutputDevice" : "DigitalOutputDevice");
                        d->pins[0] = g.pins[k], d->num[0] = k < 2 ? g.num[k] : 1.0, d->num[4] = g.num[4], d->flag[0] = true, d->flag[1] = wave;
                        all.push_back(Value::of(static_cast<Object*>(d)));
                    }
                    g.call[2] = m.list(all, Sort::Tuple);
                }
                return give(Value::of(static_cast<Object*>(piece(g, name[0] == 'f' ? 0 : name[0] == 'b' ? 1 : 2))));
            }
            break;
        case Thing::Servo: {
            const bool off = std::isnan(g.num[0]);
            if (is({"value"})) return give(off ? Value::none() : Value::of(g.num[0]));
            if (is({"angle"})) return give(off ? Value::none() : Value::of(g.num[4] + 0.5 * (g.num[0] + 1.0) * (g.num[5] - g.num[4])));
            if (is({"pulse_width"})) return give(off ? Value::none() : Value::of(g.num[1] + 0.5 * (g.num[0] + 1.0) * (g.num[2] - g.num[1])));
            if (is({"is_active"})) return give(Value::of(!off));
            break;
        }
        case Thing::Adc: {
            if (is({"channel"})) return give(Value::of(static_cast<int>(g.num[0])));
            if (is({"max_voltage"})) return give(Value::of(g.num[1]));
            if (!is({"value", "raw_value", "voltage"})) break;
            int       raw = 0;
            const Did d   = measure(m, f, g, raw);
            if (d != Did::Done) return d;
            return give(name == "raw_value" ? Value::of(raw) : Value::of(raw / 1023.0 * (name == "voltage" ? g.num[1] : 1.0)));
        }
        case Thing::Distance: {
            if (is({"max_distance"})) return give(Value::of(g.num[0]));
            if (is({"threshold_distance"})) return give(Value::of(g.num[1]));
            if (!is({"distance", "value", "in_range"})) break;
            double    metres = 0.0;
            const Did d      = echo(m, f, g, metres);
            if (d != Did::Done) return d;
            return give(name == "distance" ? Value::of(metres) : name == "value" ? Value::of(metres / g.num[0]) : Value::of(metres <= g.num[1]));
        }
        case Thing::Thread:
            if (is({"daemon"})) return give(Value::of(g.flag[0]));
            break;
        default: break;
    }
    return Did::Unknown;
}

Did gadgetSet(Machine& m, Fiber& f, Gadget& g, const std::string& name, const Value& v) {
    auto is   = [&name](std::initializer_list<const char*> names) { return anyOf(name, names); };
    auto oops = [&m](const char* cls, const std::string& s) { return m.thrown_ = m.exception(cls, s), Did::Raise; };
    auto share = [&](double least, double& x) { return x = v.number() ? v.real() : std::nan(""), x >= least && x <= 1.0; };
    double x = 0.0;
    if (is({"source"}) && fed(g)) {
        const Value feed = m.globals[static_cast<size_t>(m.name("_zero:_feed"))];
        if (feed.nothing()) return Did::Unknown;
        g.call[0] = v;
        if (!v.isNone() && !m.spawn(feed, {Value::of(static_cast<Object*>(&g)), v}, f.clock)) return oops("RuntimeError", "can't start new thread");
        return Did::Done;
    }
    if (is({"source_delay"}) && fed(g) && v.number()) return g.call[1] = v, Did::Done;
    switch (g.thing) {
        case Thing::Output: case Thing::Pwm:
            if (is({"value"})) {
                if (!share(0.0, x)) return oops("OutputDeviceBadValue", "the value must be from 0 to 1");
                f.clock += kLibrary;
                m.stopJobs(&g);
                return set(m, g, 0, g.thing == Thing::Pwm ? x : x > 0.0 ? 1.0 : 0.0, f.clock), Did::Done;
            }
            if (is({"frequency"}) && g.thing == Thing::Pwm) {
                if (!v.number() || !(v.real() > 0.0)) return oops("ValueError", "the frequency must be above 0");
                f.clock += kLibrary;
                g.num[4] = v.real();
                return set(m, g, 0, g.num[0], f.clock), Did::Done;
            }
            break;
        case Thing::Rgb: {
            if (!is({"color", "value", "red", "green", "blue"})) break;
            const int one = name == "red" ? 0 : name == "green" ? 1 : name == "blue" ? 2 : -1;
            Call      c{m, f, nullptr, 0, nullptr, Value(), Value()};
            double    rgb[3];
            Value     all = v;
            if (one >= 0) {  // (the other two stay)
                std::vector<Value> three{Value::of(g.num[0]), Value::of(g.num[1]), Value::of(g.num[2])};
                three[static_cast<size_t>(one)] = v;
                all = m.list(three, Sort::Tuple);
            }
            if (!colourIn(c, all, g.flag[1], rgb)) return Did::Raise;
            f.clock += kLibrary;
            m.stopJobs(&g);
            for (int k = 0; k < 3; ++k) set(m, g, k, rgb[k], f.clock);
            return Did::Done;
        }
        case Thing::Button: {
            const int which = is({"when_pressed", "when_activated", "when_motion", "when_line"})                 ? 0
                              : is({"when_released", "when_deactivated", "when_no_motion", "when_no_line"}) ? 1
                              : is({"when_held"})                                                          ? 2
                                                                                                           : -1;
            if (which >= 0) {
                if (!v.isNone() && !isCall(&v)) return oops("TypeError", "a function is needed here, without brackets after its name");
                g.call[which] = v;
                return watchButton(m, g), Did::Done;
            }
            if (is({"hold_time"}) && v.number()) return g.num[1] = v.real(), Did::Done;
            if (is({"hold_repeat"})) return g.flag[1] = m.truth(v), Did::Done;
            break;
        }
        case Thing::Motor:
            if (is({"value"})) {
                if (!share(-1.0, x)) return oops("OutputDeviceBadValue", "a motor's value must be from -1 to 1");
                f.clock += kLibrary;
                return drive(m, g, x, f.clock), Did::Done;
            }
            break;
        case Thing::Servo: {
            if (!is({"value", "angle", "pulse_width"})) break;
            f.clock += kLibrary;
            if (v.isNone()) return turn(m, g, std::nan(""), f.clock), Did::Done;
            if (!v.number()) return oops("TypeError", "a number is needed");
            x = name == "value" ? v.real() : name == "angle" ? 2.0 * (v.real() - g.num[4]) / (g.num[5] - g.num[4]) - 1.0 : 2.0 * (v.real() - g.num[1]) / (g.num[2] - g.num[1]) - 1.0;
            if (!(x >= -1.0 - 1e-9 && x <= 1.0 + 1e-9)) return oops("OutputDeviceBadValue", "the servo cannot turn that far");
            return turn(m, g, x, f.clock), Did::Done;
        }
        case Thing::Thread:
            if (is({"daemon"})) return g.flag[0] = m.truth(v), Did::Done;
            break;
        default: break;
    }
    return Did::Unknown;
}

std::string gadgetText(const Gadget& g) {
    std::string s;
    if (g.thing == Thing::File) return std::string("<") + g.name + ">";
    for (int p : g.pins)
        if (p >= 0) s += (s.empty() ? " on pin " : ", ") + std::to_string(p);
    return std::string("<") + g.name + (g.pins[0] >= 0 ? s : "") + ">";
}
Value newGadget(Machine& m, const std::string& type) {
    Gadget* g = type == "Servo" ? m.make<Gadget>(Thing::ArduinoServo, "Servo") : m.make<Gadget>(Thing::Serial, "Serial");
    if (g->thing == Thing::Serial) g->num[0] = 1000.0;
    return Value::of(static_cast<Object*>(g));
}

// ---- In the background --------------------------------------------------------------------------------------------------------------------------------------------------
// A Button was pressed or let go.
void press(Machine& m, const Watch& w, double at) {
    Gadget&    g      = *static_cast<Gadget*>(w.owner.o);
    const bool high   = m.pins.level(w.gpio, std::nextafter(at, kForever)), active = high == g.flag[0];
    if (g.thing == Thing::Hearing) return infraredEdge(m, g, high, at);
    m.stopJobs(&g);
    g.flag[2] = false;
    if (active && given(&g.call[2])) {
        Job j;
        j.kind = Job::Held, j.gadget = w.owner, j.when = at + std::max(1e-3, g.num[1]);
        m.addJob(j);
    }
    const Value call = g.call[active ? 0 : 1];
    if (!given(&call)) return;
    std::vector<Value> args;
    if (m.takes(call) > 0) args.push_back(w.owner);
    m.serve(call, std::move(args), at + 1e-4);  // (one thread calls what all of them want)
}

double Machine::work(Job& j) {
    const Value gadget = j.gadget;  // (the list of jobs may change below)
    Gadget*     g      = gadget.is(Sort::Gadget) ? static_cast<Gadget*>(gadget.o) : nullptr;
    const double now   = j.when;
    switch (j.kind) {
        case Job::Silence:
            put(*this, j.step, false, now);
            if (pace.intBits == 16) infraredTimer(*this, 1, toneTick(0.0));
            return kForever;
        case Job::Timer: {
            std::vector<Value> args;
            if (takes(g->call[0]) != 0) args.push_back(gadget);
            const double next = j.left > 0 && --j.left == 0 ? kForever : now + j.part[0];
            serve(g->call[0], std::move(args), now);
            return next;
        }
        case Job::Held: {
            if (pins.seen() < now) return now - 1.0;  // look first
            if (pins.level(g->pins[0], now) != g->flag[0]) return kForever;
            g->flag[2] = true;
            std::vector<Value> args;
            if (takes(g->call[2]) > 0) args.push_back(gadget);
            const double next = g->flag[1] ? now + std::max(1e-3, g->num[1]) : kForever;
            spawn(g->call[2], std::move(args), now);
            return next;
        }
        case Job::Fade: {  // the processor has nothing to do with it
            const auto   it = beams.find(j.step);
            const double x  = std::min(1.0, (now - j.part[0] + 1e-7) / std::max(1e-6, j.part[1]));
            if (it == beams.end()) return kForever;
            it->second.duty = static_cast<long long>(std::floor(j.part[2] + (j.part[3] - j.part[2]) * x + 0.5));
            beam(*this, it->second, now);
            if (x < 1.0) return std::min(j.part[0] + j.part[1], now + std::max(5e-3, j.part[1] / std::max(1.0, std::fabs(j.part[3] - j.part[2]))));
            if (!g->call[0].isNone() && !g->call[0].nothing()) serve(g->call[0], g->call[1].nothing() ? std::vector<Value>() : std::vector<Value>{g->call[1]}, now);
            return kForever;
        }
        case Job::Over:
            if (pins.seen() < now) return now - 1.0;
            return infraredOver(*this, *g, now);
        case Job::Dog:
            reboot(now, "(nobody has fed the watchdog in time: the board starts again)\n", 6);
            return kForever;
        case Job::Blink: break;
    }
    // It fades in, stays on, fades out and stays off; the fades in 25 steps a second, as gpiozero does.
    while (true) {
        const double part = j.part[j.stage];
        if (j.stage % 2 == 0) {
            const int n = part > 0.0 ? std::max(1, static_cast<int>(part * 25.0 + 0.5)) : 0;
            if (j.step < n) {
                const double share = static_cast<double>(j.step++) / n;
                shine(*this, *g, j.stage == 0 ? share : 1.0 - share, now);
                return now + part / n;
            }
        } else if (j.step++ == 0) {
            shine(*this, *g, j.stage == 1 ? 1.0 : 0.0, now);
            if (part > 0.0) return now + part;
        }
        j.step  = 0;
        j.stage = (j.stage + 1) % 4;
        if (j.stage == 0 && j.left > 0 && --j.left == 0) return kForever;
    }
}

}  // namespace ckt
