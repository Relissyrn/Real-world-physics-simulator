// =============================================================================
//  circuit/boards.hpp  -  the mini-computers: Raspberry Pi, Pico, Arduino, ESP32
// =============================================================================
//  A computer is a part like any other: it has pins, and at each of them flows a
//  current. An output is a transistor with its resistance and its limits, an input
//  has a threshold with a hysteresis, a pull-up, a capacitance and two protection
//  diodes. The supply is simulated too: the USB cable, the regulators, the rails
//  with their capacitors. A motor that pulls the 5 V rail down restarts the
//  computer, as it does in reality, and 5 V at a pin of a Raspberry Pi destroys it.
//
//  What it does with its pins its program says (see script.hpp), which runs step
//  by step with the circuit.
// =============================================================================
#pragma once

#include "air.hpp"
#include "bus.hpp"
#include "devices.hpp"
#include "outside.hpp"
#include "engine.hpp"
#include "script.hpp"

namespace ckt {

enum class Foot { Gpio, Ground, Five, Three, Input, Reset, Enable, Reference, Rail, Camera };  // what a pin of the header is (Camera: the connector for its ribbon)

struct HeaderPin {
    std::string name, also;     // GPIO2, SDA
    Foot        foot = Foot::Gpio;
    int         gpio = -1;
    int         number = 0;     // as it is counted on the board; 0: it is not
    int         x = 0, y = 0;
};

struct Regulated {              // a regulator on the board
    double volts = 0.0, amps = 0.0, ohms = 0.05;
    double from = 0.0, full = 1.0;  // V between its input and its output (switching: ground) at which it begins and is quite there
    bool   switching = false;
};

struct Radio {                  // its Wi-Fi
    std::uint64_t maker = 0;    // the first half of its address; 0: it has none
    Voice         voice;
    double        hears = 0.0, sends = 0.0;  // A: that it takes while it is on, and while it sends besides
};

struct Board {
    Is                     is = Is::Pi5;
    const char*            key = "";
    const char*            name = "";
    const char*            brief = "";
    const char*            letter = "";
    const char*            about = "";
    Language               language = Language::Python;
    bool                   both = false;        // MicroPython or Arduino's C++
    size_t                 room = 0;            // bytes for files
    std::string            starter, other;      // the program of a new one, in the first and in the other language
    std::vector<HeaderPin> pins;
    std::vector<int>       inside;              // GPIOs that lead only to something on the board
    std::vector<int>       pwm, adc, dac;       // empty pwm: all of them can
    std::vector<int>       inputs;              // these can only be inputs
    int                    led = -1;            // the GPIO of the LED on the board
    bool                   sinks = false;       // which lights when the pin is low
    int                    flash = -1;          // the GPIO of a bright white LED that lights what a camera sees
    double                 flashAmps = 0.0;     // which that needs
    double                 logic = 3.3;         // V: a high output
    double                 rises = 1.6, falls = 1.2;  // V: where an input changes
    double                 ohms = 40.0;         // of an output
    double                 pull = 50e3;         // Ω of the pull-ups and pull-downs
    double                 fixed = 0.0;         // Ω of the pull-ups that are soldered to GPIO 2 and 3; 0: none
    int                    usbIn = -1;          // the GPIO that the USB chip speaks to: 1 kΩ away from it is an output that rests at the logic's voltage
    int                    usbOut = -1;         // and the one where a sketch's Serial also goes out
    int                    pullsUp = -1, pullsDown = -1;  // when nothing has set them: GPIOs up to pullsUp are pulled up, those up to pullsDown down
    double                 pinAmps = 0.016;     // A: what a pin may carry
    double                 pinMost = 0.030;     // A: above it does not live long
    double                 allAmps = 0.050;     // A: all pins together
    double                 usbVolts = 5.0, usbAmps = 0.5, usbOhms = 0.2;
    double                 draws = 0.05;        // A: for itself
    double                 asleep = 0.0;        // A: in a deep sleep: hardly anything for the chip, but the lamp and the regulator on the board go on
    double                 most5 = 6.5, most3 = 4.2;  // V on the 5 V and on the 3.3 V rail that it survives
    double                 brown = 2.7;         // V of the logic's rail below which it goes out
    Regulated              first, second;       // VIN to 5 V, 5 V to 3.3 V
    double                 hertz = 490.0;       // of analogWrite
    Pace                   pace;                // with the first language; Arduino's C++ on a Pico: see boards.cpp
    Abode                  real;                // how quick the real one is, for a program that runs outside the lab
    Radio                  radio;
    float                  half = 7.0f;         // steps from its middle to its edge
    int                    pinOf(int gpio) const;     // the terminal, or -1
    int                    pinNamed(const std::string& s) const;
};

const std::vector<Board>& boards();
Kind                      boardKind(const Board& b);
const Board&              boardOf(Is is);
bool                      hasRadio(Is is);
// The last number of the address that a router gives to a computer: 101 to PI1, 121 to PICO1, 141 to ESP1. 0: the next free one, for it has another name.
int                       placeInNetwork(const Part& p);

// What a pin is doing, for the picture.
struct PinLook {
    enum Mode { Free, Input, Output, Pwm, Analog, Drain, Wave } mode = Free;  // Drain: it pulls down or lets go; Wave: a signal of its own, such as a serial port's
    PinHost::Pull pull = PinHost::None;
    bool          high = false;
    double        duty = 0.0, hertz = 0.0;
    bool          dead = false;
};

struct Unseen {
    double each = 0.0;  // s: how long each of these bytes took. 0: there were none
    double most = 0.0;  // s: when the scope shows no more than that, every edge is a real one
};
class Computer : public Device, public Engine::Agent {
public:
    // Which of its pins something is connected to: the others are left out of the equations. Before Engine::build().
    void                       wired(const std::vector<char>& pins) override = 0;
    virtual const Program&     program() const = 0;
    virtual void               type(const std::string& line) = 0;  // into its console
    virtual void               end() = 0;                          // Ctrl+D there
    virtual void               suspend() = 0;                      // Ctrl+Z there
    virtual void               window(int charsAcross, int linesDown) = 0;  // so much its console shows (a Raspberry Pi's programs can ask)
    virtual void               interrupt() = 0;                    // Ctrl+C
    virtual void               begins(double budget) = 0;          // the lab goes on, and may take so many seconds for it
    virtual void               leads(Outdoors* doors) = 0;         // where programs run outside the lab. Before Device::set(); null: they do not
    virtual void               again() = 0;                        // starts the program anew
    virtual const ScriptError& mistake() const = 0;                // in the program, or what ended it
    virtual bool               translated() const = 0;             // false: the program has a mistake and cannot run
    virtual const Disk&        disk() const = 0;                   // what its program has written
    virtual bool               asks() const = 0;                   // it is to run outside the lab, and waits until somebody allows that
    virtual bool               on() const = 0;
    virtual double             asleep() const = 0;                 // until when it is in a deep sleep (s), kNever: until a pin wakes it; below 0: it is awake
    virtual int                restarts() const = 0;               // because its supply broke down
    virtual double             lowest() const = 0;                 // V: the smallest voltage of its 5 V rail so far, once it was on
    virtual PinLook            look(int pin) const = 0;
    virtual bool               listens(int gpio) const = 0;  // a serial port of the program does, at this pin
    virtual double             light() const = 0;                  // of the LED on the board, 0 to 1
    virtual double             flash() const = 0;                  // and of the bright one beside its camera
    // By pin: how much time a scope shows that looks at its wire (0: none does), and whether nothing hangs there but parts
    // that belong to a bus; which wire of a text display it is (Listener::lead; -2: several); which of these parts are there, and which have
    // the output for their answers there (Listener::answersAt).
    // True: its pins have changed.
    virtual bool               watched(const std::vector<double>& looks, const std::vector<char>& lonely, const std::vector<int>& leads, const std::vector<std::vector<Listener*>>& there, const std::vector<std::vector<Listener*>>& from) = 0;
    // The cameras at its connectors. A computer looks for them when it starts: a program that has done so starts again if there is another one now (true).
    virtual bool               sees(const std::vector<Camera*>& cameras) = 0;
    virtual void               tunes(Air& air, double t) = 0;      // the network around it, when it has taken over what the old one was doing
    // A scope looks at this pin's wire, but bytes have just gone by without their edges.
    virtual Unseen             hidden(int pin, double now) const = 0;
    // It looks so closely that it is to see every edge, but a message is still on its way without them: for how long (s). 0: no.
    virtual double             blind(int pin, double now) const = 0;
    virtual const std::deque<Spoken>& spoken() const = 0;          // the newest conversations over its buses
    virtual const std::vector<std::array<int, 11>>& displays() const = 0;  // the GPIOs that its program takes for the wires of text displays (Listener::lead)
    virtual const std::vector<CardUse>& cards() const = 0;         // what its libraries have said about memory cards
    // Its hardware for being called over I²C (PinHost::attends), the first one and the second: at which address it answers now, and at
    // which pins. An address below 0: it does not.
    struct Attending {
        int  address = -1, mask = 0;
        bool general = false;
        int  sda = -1, scl = -1;      // its terminals, or -1
        double since = -1.0;          // s: when it was last called
        bool   listens = true;        // it acknowledges its address
        bool   rests   = false;       // its chip sleeps lightly: its clocks stand still, and it does not hear its address
        double held = 0.0;            // s: the longest time for which it has held SCL down to think
        double holds = -1.0;          // s: since when it holds SCL down now; below 0: it does not
        int    notes = 0;             // PinHost::Remark
    };
    virtual Attending attending(int port) const = 0;
};
inline Computer* computerOf(Device* d) { return dynamic_cast<Computer*>(d); }
inline const Computer* computerOf(const Device* d) { return dynamic_cast<const Computer*>(d); }

// The language that a part's program is written in.
Language languageOf(const Part& p);

// Its program is to run in this computer's own Python.
bool runsOutside(const Part& p);

// ---- Machine code: what a compiler has made of the sketch of an Uno or a Nano lies there as a file of this name
extern const char* const kCodeFile;
bool               runsCode(const Part& p);              // it is to be run, and not the sketch itself
bool               isSource(const std::string& name);    // of a file that the compiler takes along: "table.h"
std::string        codeHead(Is board, const std::string& sketch, const Files& files);  // its first line: what it was made of
const std::string* codeOf(Is board, const std::string& sketch, const Files& files);    // it, if it was made of just that, or nullptr
bool               lacksCode(const Part& p);             // it is to be run, but a compiler has to translate the sketch first
bool               sameProgram(const std::string& a, const Files& with, const std::string& b, const Files& and_);  // (whatever a compiler has made of it)

}  // namespace ckt
