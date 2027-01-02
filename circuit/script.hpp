// =============================================================================
//  circuit/script.hpp  -  runs the programs of the mini-computers
// =============================================================================
//  A program is written in Python (for a Raspberry Pi), in MicroPython (Pico,
//  ESP32) or in Arduino's C++. It is translated into simple instructions, and a
//  virtual machine carries them out one by one. Every instruction takes its time
//  on the computer that it runs on, so that the program and the circuit go on side
//  by side: a pin changes at the moment at which its line is reached, and an input
//  is read as the circuit is just then. The machine can stop between any two
//  instructions, while a program sleeps, waits for a button or has to wait until
//  the circuit has caught up.
//
//  Python: functions, classes, closures, exceptions, f-strings, lists, dicts, sets,
//  comprehensions; the modules time, math, random, struct, signal, threading,
//  gpiozero, RPi.GPIO and machine. C++: functions, classes, pointers, arrays,
//  String, all the integer types with their real width (an int of an Uno overflows
//  at 32767), Serial, Servo, tone, interrupts, the port registers of an Uno, the
//  tasks and timers of an ESP32. The libraries of the usual sensors, displays and
//  modules are programs too (books*.cpp). What is not supported is reported with
//  its line.
// =============================================================================
#pragma once

#include "files.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ckt {

enum class Language { Python, MicroPython, Arduino };

struct ScriptError {
    int         line = 0;
    std::string text;
};

class Hub;       // bus.hpp
class Listener;
class Camera;    // camera.hpp
class Air;       // air.hpp
class Windows;   // windows.hpp
struct Mind;     // minds.hpp
struct Heard {   // a byte that came in at a serial port
    double at     = 0.0;
    int    byte   = 0;
    bool   broken = false;  // it had no end where there should have been one: another speed, or noise
};

struct Listening {        // how a serial port listens
    int    gpio   = -1;   // -1: not at all
    double baud   = 9600.0;
    int    bits   = 8;
    int    parity = 0;    // 0 none, 1 odd, 2 even
    size_t room   = 256;  // so many bytes wait until the program fetches them; what comes then is lost
};
struct Inbox {
    std::deque<Heard> got;
    bool              lost = false;
};

struct Spoken {  // a conversation over a bus, for whoever wants to see them listed
    double      at;
    char        bus;             // 'I' I²C, 'S' SPI, 'U' a serial port, 'L' a string of lights, 'O' one wire
    int         pin;             // SDA, or the one that the data go out of
    int         address;         // of a serial port: its speed; of SPI: the pin of the chip select, or -1
    bool        read;
    int         end;             // 0: fine, 1: nobody answered, 2: a byte was refused, 3: the bus was stuck; of a serial port, 1: broken
    std::string bytes;           // the first ones
    size_t      size = 0;        // how many there were
    const Listener* who = nullptr;  // whom it was with, if that is known: only to be compared, it may be gone
    bool        called = false;  // it was this computer that another one called: 'read' then says that it was read from
};

struct CardUse {  // what a library says about a memory card: over which pins it talks to it, and what has come of it
    // It wakes it up; it works; nobody has answered; it knows no files there; it has worked, and now something goes wrong; what was open is lost
    enum State { Begins, Runs, Silent, Unreadable, Failed, Lost };
    int         clock = -1, out = -1, in = -1, chip = -1;
    State       state = Begins;
    std::string name;         // one that this library cannot take: it knows eight letters and three
    double      since = 0.0;  // s: when it became so
};
struct Unsaved {  // what a program has written into a file on a card, and the card does not know of yet
    std::string name;
    size_t      bytes = 0;
    double      since = 0.0;
};

struct RayUse {  // a receiver of a remote control's light, as the library knows it that listens to it
    int    pin   = -1;
    int    taken = 0;     // something else works with the timer that it counts with: 1 tone(), 3 or 11 the PWM of this pin of an Uno
    int    lost  = 0;     // so many flashes came while the last message was waiting
    bool   read  = false; // the program has fetched that one
    double waits = -1.0;  // s: since when it waits until the program lets go of it, or -1
    std::string refused;  // the language of the last message, if the program only takes others
    std::string nameless; // a Raspberry Pi: the key that came last, if no table says what it is called
};

// The pins as the machine sees them. Times are seconds of the circuit's time; what changes a pin says so (true) if the
// circuit has to know: the program then waits until the circuit has got there.
class PinHost {
public:
    enum Pull { None, Up, Down };
    virtual ~PinHost() = default;
    virtual bool   exists(int gpio) const = 0;
    virtual int    named(const std::string& name) const = 0;  // "LED", "A0": its number, or -1
    virtual int    physical(int pin) const = 0;               // the GPIO at a place of the header, or -1
    virtual bool   canPwm(int gpio) const = 0;
    virtual bool   canAdc(int gpio) const = 0;
    virtual bool   canDac(int gpio) const = 0;
    virtual bool   canOutput(int gpio) const = 0;
    virtual double ownHertz(int gpio) const = 0;              // of the PWM that analogWrite starts
    virtual bool   input(int gpio, Pull pull, double at) = 0;
    virtual bool   output(int gpio, bool high, double at) = 0;
    virtual bool   pwm(int gpio, double hertz, double duty, double at) = 0;
    virtual bool   analog(int gpio, double share, double at) = 0;
    virtual bool   release(int gpio, double at) = 0;          // back to an input without a pull
    virtual double seen() const = 0;                          // up to which time the circuit can be looked at now
    virtual bool   level(int gpio, double at) = 0;
    // What a pin is set to, for a tool that shows it: 0 as the computer started it, 1 an input, 2 an output, 3 pulses, 4 a voltage,
    // 5 it pulls down or lets go, 6 a signal of its own; its pull, and what it drives. False: the board cannot tell.
    virtual bool   setAs(int gpio, int& mode, Pull& pull, bool& high) const { return (void)gpio, (void)mode, (void)pull, (void)high, false; }
    virtual bool   pulsed(int gpio, double& duty) const { return (void)gpio, (void)duty, false; }  // it puts out pulses: the share of the time that it is high
    virtual double share(int gpio, double at) = 0;            // of the converter's range, 0 to 1
    virtual double volts(int gpio, double at) { return 5.0 * share(gpio, at); }  // to its ground
    virtual double edge(int gpio, bool rising, double from, double to) = 0;  // when it next changes that way, or kNever
    // ---- For buses
    // An open drain: it pulls the pin to ground, or lets go of it, and a pull-up makes it high.
    virtual bool   drain(int gpio, bool low, Pull pull, double at) { return low ? output(gpio, false, at) : input(gpio, pull, at); }
    // A signal that is known beforehand: at each of these times the pin changes. What was to come before goes on first.
    virtual bool   wave(int gpio, bool first, const std::vector<double>& edges, double at) { return output(gpio, (edges.size() % 2 != 0) != first, at); }
    virtual void   later(double at, double now, std::function<void()> what) { (void)at, (void)now, what(); }  // when the circuit has got there
    virtual Hub*   hub() { return nullptr; }                                  // where it meets the parts that it talks to
    virtual const std::vector<Listener*>& at(int gpio) const {                // which of them its wires lead to from this pin
        static const std::vector<Listener*> none;
        return (void)gpio, none;
    }
    virtual const std::vector<Listener*>& from(int gpio) const {              // and whose answers come in here: at() leaves them out
        static const std::vector<Listener*> none;
        return (void)gpio, none;
    }
    // Nobody would miss single edges at this pin that are so close together: no probe looks at them, and nothing hangs on the
    // wire but parts that belong to a bus.
    virtual bool   quick(int gpio, double seconds) const { return (void)gpio, (void)seconds, false; }
    // And now bytes do go by at this pin without their edges, each in so many seconds, from 'at' until 'ends'; quick() was asked
    // about 'fine' seconds.
    virtual void   hurries(int gpio, double seconds, double fine, double at, double ends) { (void)gpio, (void)seconds, (void)fine, (void)at, (void)ends; }
    // Serial ports (0 to 3): from now on the port keeps what comes in at a pin, byte by byte.
    virtual void   hearken(int port, const Listening& how, double at) { (void)port, (void)how, (void)at; }
    // It listens on up to 'to', or 'next': until one more byte has come. Gives the time that it has got to: less than 'to' if
    // the circuit is not that far.
    virtual double listen(int port, double to, bool next) { return (void)port, (void)next, to; }
    virtual Inbox* heard(int port) { return (void)port, nullptr; }
    virtual bool   wired(int gpio) const { return (void)gpio, false; }        // something is connected to this pin
    virtual void   spoke(Spoken what) { (void)what; }
    // A library says which pins it takes for the wires of a text display, as Listener::lead counts them; -1: none.
    virtual void   displays(const std::array<int, 11>& wires) { (void)wires; }
    virtual void   cards(const CardUse& use) { (void)use; }
    // The computer starts anew, as after its reset button.
    virtual void   reboot(double at) { (void)at; }
    // Why the program runs, and what a small board still knows after a restart, as long as it has electricity.
    struct Origin {
        int                                cause = 1;    // 1: it has just got electricity, 3: it has started itself anew (0: only its program), 6: its watchdog, 8: a deep sleep is over,
                                                         // 9: its supply was too weak for a moment  (as esp_reset_reason() has it)
        double                             when  = 0.0;  // s of the circuit's time at which a computer with a system went down to start anew (cause 3)
        int                                woke  = 0;    // what has ended that: 2 one pin, 3 one of several pins, 4 the time  (as esp_sleep_get_wakeup_cause() has it)
        std::uint64_t                      pins  = 0;    // which of these
        std::map<std::string, std::string> kept;         // what RTC_DATA_ATTR stands before, and the like
        bool                               timed = false;
        double                             epoch = 0.0;  // its clock, as soon as it runs (timed)
        std::uint64_t                      frozen = 0;   // pins that stay as they are, whatever the program does, until it lets go of them
    };
    Origin&        origin() { return origin_; }
    // Deep sleep: only a clock goes on, and a few pins are watched. Then the board starts anew.
    struct Slumber {
        double        until   = 1e300;       // s: when it wakes by itself
        int           pin     = -1;          // it wakes when this one is high (or low);
        bool          high    = false;
        std::uint64_t several = 0;           // or when one of these is high, or all of them are low
        bool          any     = false;
        std::uint64_t up = 0, down = 0;      // pins that are pulled up or down meanwhile
    };
    virtual void   slumbers(double at, const Slumber& s) { (void)s, reboot(at); }
    virtual void   freeze(int gpio, bool on, double at) { (void)gpio, (void)on, (void)at; }
    virtual void   needs(double share, double at) { (void)share, (void)at; }  // of its usual current: a slower processor, a light sleep (0)
    // ---- Being called over I²C. The computer has hardware of its own for that, as the chip of an Uno has (its TWI): told which address
    // is its own, it watches the two wires by itself. It acknowledges its address and the bytes that come, and puts out what is
    // read from it. After each of these steps it says what has happened, and holds SCL down until the program has told it how to go
    // on: so nothing is lost, however slow the program is. There are two of them, 0 and 1.
    struct Called {
        double at     = 0.0;  // s
        // As the status register of the chip has it. It was called to be written to: 0x60 (0x70: with address 0, as everybody); a byte has
        // come and was acknowledged: 0x80 (0x90), or was not: 0x88 (0x98); that is over: 0xA0, with a STOP (byte 1) or a new START (0). It was called
        // to be read from: 0xA8; a byte has gone out and was acknowledged: 0xB8, or was not: 0xC0; the one that it had called its last
        // has gone out, and more are wanted: 0xC8.
        int    status = 0;
        int    byte   = 0;    // the one that has come
        int    number = 0;    // each has another one
    };
    // From now on, at these two pins. mask: the bits of the address that do not count; general: address 0 is meant for it, too.
    // An address below 0: no longer.
    virtual bool attends(int port, int sda, int scl, int address, int mask, bool general, Pull pull, double at) {
        return (void)port, (void)sda, (void)scl, (void)address, (void)mask, (void)general, (void)pull, (void)at, false;
    }
    virtual const Called* called(int port) const { return (void)port, nullptr; }  // what waits for the program; null: nothing does
    // The program's answer: it may go on. acks: it is to acknowledge the next byte, or its address when it is called again; byte: the
    // next one that goes out, if it is being read from. A byte below 0: only what it acknowledges changes; what waits goes on waiting.
    virtual bool answers(int port, bool acks, int byte, double at) { return (void)port, (void)acks, (void)byte, (void)at, false; }
    // Could anybody call it now: does it attend, and is another computer on both of its wires? (Its program must not get ahead then.)
    virtual bool callable() const { return false; }
    // What a library has noticed about the program that answers, for whoever looks for mistakes.
    enum Remark {
        Unread    = 1,   // a message was thrown away, because the one before it had not been read to its end
        Untimely  = 2,   // an answer was written when nobody had asked: it went nowhere
        Unready   = 4,   // somebody read, and nothing lay ready
        Unasked   = 8,   // somebody read, and the program has no function for that
        Unheard   = 16   // a message came, and the program has no function for that
    };
    virtual void remarks(int port, int what) { (void)port, (void)what; }
    // ---- For a chip that carries out machine code (avr.cpp)
    // Pulses: one of them rises at a certain moment.
    virtual bool   pulses(int gpio, double hertz, double duty, double rises, double at) { return (void)rises, pwm(gpio, hertz, duty, at); }
    // As later(). But the chip goes on meanwhile, and only the circuit stops there.
    virtual void   when(double at, std::function<void()> what) { (void)at, what(); }
    virtual double soonest(int port) const { return (void)port, 1e300; }      // before that no further byte can be complete at a serial port
    virtual double supply(double at) { return (void)at, 5.0; }                // V: of the pins
    virtual double reference(double at) { return supply(at); }                // V: at the pin AREF
    // What the computer still knows after a restart (an EEPROM): empty until something is written there.
    virtual std::string& stored() { return stored_; }
    // ---- Cameras: the first, the second ... that is connected; null: there is none. (Only for the moment: ask again each time.)
    virtual Camera* camera(int which) { return (void)which, nullptr; }
    virtual void    streams(double amps, double at) { (void)amps, (void)at; }  // they need so much current from now on
    // ---- The network around it (air.hpp), and as whom the computer is known there. Null: it has no radio.
    virtual Air* air() { return nullptr; }
    virtual int  station() const { return 0; }
    // Carries out the next thing that comes for it through the air up to t, which may wake somebody; false: nothing does.
    virtual bool arrives(double t) { return (void)t, false; }
    virtual bool surely(double t) { return (void)t, true; }  // is it known already whether anything comes up to t?

private:
    Origin      origin_;
    std::string stored_;
};

// How quick the computer is.
struct Pace {
    double instruction = 2.5e-7;  // s
    double pin         = 1e-6;    // s: to change or read a pin
    double adc         = 1e-4;    // s: a measurement
    int    intBits     = 32;      // of C++'s int
    int    pwmBits     = 8;       // of analogWrite
    int    adcBits     = 10;      // of analogRead
    double volts       = 5.0;     // of the pins and the converter
    double boot        = 0.0;     // s: from power to the program's first line
    const char* board  = "UNO";   // as Arduino's own words for boards end: ARDUINO_AVR_UNO
    int    pwmRange    = 0;       // what stands for "all the time" in analogWrite, if a sketch has said so
    double pwmHertz    = 0.0;     // and how fast it goes on and off; 0: the pin's own way
    double heap        = 0.0;     // bytes that the objects of a MicroPython program can have; 0: as many as they like
    double figure      = 1e-9;    // s: a sum or a product of two numbers with a point, one of many in a row (numpy, ulab)
    double extra       = 0.0;     // bytes of a second memory, a chip of its own: an ESP32-CAM's PSRAM
    bool   prompt      = false;   // a Raspberry Pi does not start its program by itself: it waits at the prompt of its terminal
    int    screenWide  = 80;      // the columns and lines that a Raspberry Pi's terminal shows, until whoever draws it says otherwise
    int    screenHigh  = 24;
};

class Runner;  // runner.hpp

class Program {
public:
    Program();
    ~Program();
    Program(const Program&) = delete;
    Program& operator=(const Program&) = delete;

    // Translates a program; false if it has a mistake. Instead of a sketch it may be the machine code that a compiler has made
    // of one: the text of a .hex file.
    // The files that lie beside it are its other parts (table.h, helper.py), and what it reads.
    bool load(const std::string& text, Language language, PinHost& pins, const Pace& pace, ScriptError& error, const Files& files = Files(), const std::shared_ptr<Disk>& disk = nullptr);
    void start(double t);
    // Goes on to 'until' at most; when it did something to a pin that the circuit has to know, or 1e300 if it did not.
    double run(double until);
    double clock() const;       // how far it has got; 1e300 when it is over
    bool   ahead() const;       // it goes on while what it has done waits until the circuit has got there
    void   set(std::unique_ptr<Runner> r);  // one that somebody else has made: outside.hpp
    void   begins(double budget);  // the lab goes on, and may take so many seconds for it
    bool   waits() const;       // it runs outside the lab, and has not come further than clock() yet
    bool   halts() const;      // something is worked out for it: the circuit has to wait for it right at clock()
    void   stir(double at);     // something has come that it may wait for
    void   interrupt();         // Ctrl+C
    void   type(const std::string& line);  // a line typed into its console
    void   end();               // Ctrl+D there: whoever reads is told that this was all (a Raspberry Pi)
    void   suspend();           // Ctrl+Z there: the program at the keys is stopped, and the shell is back (a Raspberry Pi)
    void   window(int charsAcross, int linesDown);  // how much its terminal shows: ls, top and the like lay out what they say for it (a Raspberry Pi)
    bool   over() const;        // it has ended, by itself or by a mistake
    const ScriptError& mistake() const;    // what ended it, if something did
    int    line() const;        // which line it is at
    // What it has printed so far (the newest part of it), and how many characters it was in all.
    const std::string& printed() const;
    long long          printedInAll() const;
    std::u32string     screen() const;  // what a terminal shows of it: '\r' goes back to the beginning of a line, some codes clear it
    void               keeps();
    void               goesOn(const std::string& said, long long inAll);  // what its forerunner printed stays in the console
    Windows*           windows() const;      // the pictures that it shows; null: it cannot
    std::vector<std::shared_ptr<Mind>> minds() const;  // the neural networks that it has loaded
    std::vector<Unsaved>               unsaved() const;
    std::vector<RayUse>                rays() const;
    // The program's own variables, to look at: name and value.
    std::vector<std::pair<std::string, std::string>> variables() const;

private:
    std::unique_ptr<Runner> r_;
};

// The names under which a program can import (or include) the libraries that are written here.
std::vector<std::string> librariesFor(Language language);  // for parts: the names of their modules

// For the editor: what each byte of a line is. 'state' is handed on from line to line (a text or a comment may go on); it
// begins as 0.
enum class Ink { Plain, Word, Number, Text, Comment, Known };
void colourLine(const std::string& line, Language language, int& state, std::vector<Ink>& ink);
std::vector<std::string> importsOf(const std::string& program);  // the modules that a program in Python names: "a.b" of "from a.b import c"

}  // namespace ckt
