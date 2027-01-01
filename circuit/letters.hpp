// =============================================================================
//  circuit/letters.hpp  -  text displays: the chip that knows the letters, and the glass
// =============================================================================
//  Letters is the controller that nearly all of them have, or a copy of it:
//  Hitachi's HD44780U, with its memories, its instructions, the time that each of
//  them takes, and the 240 characters of its ROM A00 (Latin, katakana, some Greek),
//  after its data sheet ADE-207-272.
//
//  Pane is the glass before it. Liquid crystals turn with the voltage across them,
//  whichever way round it is, and take a moment for it. What voltage a dot gets
//  depends on how many rows the chip drives in turn, and on what lies between VDD
//  and V0. So a display that no program has set up yet shows a row of dark blocks,
//  and one whose V0 is left open shows nothing at all.
//
//  Two parts are made of them: the one with a second chip on its back, which needs
//  two wires only (modules.cpp), and the bare one with its sixteen pins (letters.cpp).
// =============================================================================
#pragma once

#include "bus.hpp"
#include "device.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace ckt {

class Letters {
public:
    Letters() { wake(-1.0); }
    void   wake(double t);                           // its supply has come: it sets itself up, which takes 10 ms
    // ---- Its bus. 'lines' is what there is on D7 to D0; when it was told to use four wires, only D7 to D4 count.
    void   write(bool letter, int lines, double t);  // E falls while RW is low; letter: RS is high
    int    shows(bool letter, double t) const;       // E and RW are high: what it puts on its lines
    void   fetched(bool letter, double t);           // E falls after that
    bool   eight() const { return eight_; }          // it uses eight wires
    double busy() const { return busy_; }            // s: until then it does not listen
    int    missed() const { return missed_; }        // so many bytes came while it did not
    int    early() const { return early_; }          // and so many right after its supply, while it was setting itself up
    int    taken() const { return taken_; }          // and so many that it did listen to
    // ---- What is to be seen
    void   blink(double t);                          // what blinks changes when its time has come
    int    news() const { return news_; }            // another number whenever something else is to be seen
    int    rows() const { return two_ ? 16 : tall_ ? 11 : 8; }  // of dots, that it drives one after the other
    bool   on() const { return on_; }
    bool   two() const { return two_; }
    // The eight rows of dots at a place on the glass: five bits each, 16 is the left one; -1: a row that it does not drive.
    void   look(int line, int column, int (&dots)[8]) const;
    std::string text(int line, int columns) const;   // in UTF-8; '#': a character that a program has drawn

    static int         dotsOf(int code, int row);    // of a character of its ROM; rows 0 to 9
    static const char* nameOf(int code);             // the same as text

private:
    void obey(bool letter, int byte, double t);
    void step(int by);                               // to the next place, or the one before
    int  cell(int address) const;                    // where that is in the memory of 80 letters; -1: nowhere
    int  place(int line, int column) const;          // what this place on the glass shows
    int  held() const;                               // what the address counter points at
    unsigned char text_[80], own_[64];               // the letters, and the dots of eight characters that programs draw
    int           at_ = 0, half_ = -1, shift_ = 0, data_ = 0x20;  // half_: the upper half of a byte that is under way; data_: what is read next
    bool          eight_ = true, two_ = false, tall_ = false, on_ = false, cursor_ = false, blinks_ = false, right_ = true, shifts_ = false, custom_ = false;
    bool          dark_ = false;                     // what blinks is a block now
    double        busy_ = 0.0, flips_ = 0.0, ready_ = 0.0;
    int           news_ = 0, missed_ = 0, taken_ = 0, early_ = 0;
};

class Pane {
public:
    void resize(int columns, int lines);
    // dt seconds have gone by. squares: the mean square of the voltage between VDD and V0 in that time (V²); best: the voltage at
    // which one reads it best, at 25 °C. chip: null while that has no supply.
    void pass(const Letters* chip, double squares, double best, double celsius, double dt);
    // How dark dots of three kinds are in the end: one that is off, one that is on, one in a row that is not driven.
    static void   levels(double squares, double best, double celsius, int rows, double (&dark)[3]);
    static double bestAt(double best, double celsius);  // V: the same voltage in this air
    Screen screen;

private:
    void  sort(const Letters* chip);                 // which dot is of which kind
    int   columns_ = 0, lines_ = 0, seen_ = -1;
    bool  calm_ = false;                             // all dots are as they will stay
    float last_[3] = {};
    std::vector<unsigned char> kind_;                // of each dot
    std::vector<float>         dark_;                // 0 to 1
};
constexpr double kPicture = 11.85e-3;                // s: so long the chip takes to drive all rows once
constexpr double kLadder  = 1.1e4;                   // ohms from VDD to V0: five resistors, whose taps are the voltages for rows and columns
// The little screw on the back of a display with two wires, by how much of its way it is turned: so much of the supply it leaves for
// the glass (three fifths, nine tenths in the middle, all of it); and how far it has to be turned for that.
inline double screwGives(double turned) { return 1.0 - 0.4 * (1.0 - turned) * (1.0 - turned); }
inline double screwFor(double share) { return 1.0 - std::sqrt(std::clamp(2.5 * (1.0 - share), 0.0, 1.0)); }

// What there is to say about a part that is made of the two.
class TextPanel {
public:
    virtual ~TextPanel() = default;
    virtual const Letters& chip() const = 0;
    struct Contrast {
        double volts = 0.0, best = 0.0;              // between VDD and V0, and where it would be read best in this air
        double off = 0.0, on = 0.0;                  // how dark a dot gets that is off, and one that is on
        double usual = 0.0;                          // V: where it is read best at 25 °C
    };
    Contrast contrast() const { return contrastAt(glass_); }
    Contrast contrastAt(double volts) const {        // what another voltage would make of it
        double dark[3];
        Pane::levels(volts * volts, best_, air_, chip().rows(), dark);
        return {volts, Pane::bestAt(best_, air_), dark[0], dark[1], best_};
    }

protected:
    double glass_ = 0.0, best_ = 4.5, air_ = 25.0;   // V (on average over the last picture), V at 25 degrees, degrees Celsius
};

std::unique_ptr<Device> makeLetters(const Part& p);  // the bare display

}  // namespace ckt
