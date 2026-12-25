// =============================================================================
//  circuit/modules.hpp  -  displays, sensors and the like that computers talk to
// =============================================================================
#pragma once

#include "bus.hpp"
#include "devices.hpp"

namespace ckt {

constexpr long long kNoon = 1767268800;  // when every run begins: noon on 1 January 2026, in seconds since 1970

std::vector<Kind>       moduleKinds();                // in the order of Is
std::unique_ptr<Device> makeModule(const Part& p);
int                     addressOf(const Device* d);   // at which it answers on an I²C bus now, or -1
std::string             addressText(int address);     // "0x3C"
int                     settingFor(const Part& p, int address);  // the value of its field 'address' with which it would answer there, or -1
double                  leastVolts(const Device* d);  // the supply that a module needs at least; 0: this is none
int                     vitalPins(Is is);             // so many of a module's pins, the first ones, must be connected
void                    numberOf(const Part& p, unsigned char (&name)[8]);  // under which a DS18B20 answers: signals.cpp

// ---- How a BME280 turns what it measures into numbers, and a program turns them back: the maker's formulas, with constants
// that are burnt into each chip.
struct BoschTrim {
    int t1 = 27504, t2 = 26435, t3 = -1000;
    int p1 = 36477, p2 = -10685, p3 = 3024, p4 = 2855, p5 = 140, p6 = -7, p7 = 15500, p8 = -14600, p9 = 6000;
    int h1 = 75, h2 = 362, h3 = 0, h4 = 313, h5 = 50, h6 = 30;
    double fine(int raw) const;                      // the temperature as the two others need it
    double celsius(int raw) const { return fine(raw) / 5120.0; }
    double pressure(int raw, double fineT) const;  // Pa
    double percent(int raw, double fineT) const;
};

// Days since 1970 of a date, and back.
long long daysOf(int year, int month, int day);
void      dateOf(long long days, int& year, int& month, int& day);

}  // namespace ckt
