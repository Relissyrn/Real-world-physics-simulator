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
//  Python: functions, classes, closures, exceptions, f-strings, lists, dicts,
//  comprehensions; the modules time, math, random, signal, threading, gpiozero,
//  RPi.GPIO and machine. C++: functions, arrays, String, all the integer types
//  with their real width (an int of an Uno overflows at 32767), Serial, Servo,
//  tone, interrupts. What is not supported is reported with its line.
// =============================================================================
#pragma once

#include <cstdint>
#include <deque>
#include <functional>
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
    virtual double share(int gpio, double at) = 0;            // of the converter's range, 0 to 1
    virtual double edge(int gpio, bool rising, double from, double to) = 0;  // when it next changes that way, or kNever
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
};

class Machine;  // the virtual machine (script.cpp)

class Program {
public:
    Program();
    ~Program();
    Program(const Program&) = delete;
    Program& operator=(const Program&) = delete;

    // Translates a program; false if it has a mistake.
    bool load(const std::string& text, Language language, PinHost& pins, const Pace& pace, ScriptError& error);
    void start(double t);
    // Goes on to 'until' at most; when it did something to a pin that the circuit has to know, or 1e300 if it did not.
    double run(double until);
    double clock() const;       // how far it has got; 1e300 when it is over
    void   interrupt();         // Ctrl+C
    void   type(const std::string& line);  // a line typed into its console
    bool   over() const;        // it has ended, by itself or by a mistake
    const ScriptError& mistake() const;    // what ended it, if something did
    int    line() const;        // which line it is at
    // What it has printed so far (the newest part of it), and how many characters it was in all.
    const std::string& printed() const;
    long long          printedInAll() const;
    // The program's own variables, to look at: name and value.
    std::vector<std::pair<std::string, std::string>> variables() const;

private:
    std::unique_ptr<Machine> m_;
};

// For the editor: what each byte of a line is. 'state' is handed on from line to line (a text or a comment may go on); it
// begins as 0.
enum class Ink { Plain, Word, Number, Text, Comment, Known };
void colourLine(const std::string& line, Language language, int& state, std::vector<Ink>& ink);

}  // namespace ckt
