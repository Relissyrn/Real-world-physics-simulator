// =============================================================================
//  hw/parts.hpp  -  the parts of the hardware bench: motors, servos, computers...
// =============================================================================
//  A catalogue of real parts to drive the double pendulum with, and what can be
//  changed on each. A part's numbers are those its maker or seller publishes:
//
//    Pololu 25D and 37D gearmotors    pololu.com product pages (12 V)
//    maxon RE 30 + GP 32, EC 45 flat  maxongroup.com product pages (24 V)
//    Dynamixel AX, XL, XM             ROBOTIS e-manual specification tables (12 V)
//    Feetech STS3215                  Waveshare's and DFRobot's specifications (12 V)
//    CubeMars AK60-6, AK80-9          cubemars.com product pages (24 V, 48 V)
//    TowerPro SG90, MG996R            their data sheets
//    drivers, sensors                 the chips' data sheets
//
//  What is not published is set to a value typical of a part of that size, and
//  can be changed like the rest: the rotor inertia, inductance and cooling of the
//  small gearmotors and servos, the backlash where no maker gives it, the DS3218's
//  stall current (from its power), the stepper motors' rotor inertia, and what a
//  sum costs each computer.
// =============================================================================
#pragma once

#include <cstdint>
#include <cstring>

namespace hw {

enum Kind { kPendulum, kMotor, kServo, kDriver, kComputer, kSensor, kPower, kKindCount };

enum Type {
    tNone,
    tBrushed, tBrushless, tStepper,     // motors: they need a driver
    tHobby, tBus, tActuator,            // servos: motor, gears, sensor and electronics in one
    tBridge, tAmplifier, tFoc, tChopper,  // drivers: H-bridge, servo amplifier, brushless, stepper
    tBoard, tLinux,                     // computers: a microcontroller board, or one that runs Linux
    tMagnetic, tQuadrature, tPot, tImu,  // sensors
    tMains, tLipo, tNimh                // power
};

// What a driver's or servo's electronics take from the computer.
enum Control { kNoControl, kVoltage, kCurrent, kPosition };

// ---- What can be changed on a part ------------------------------------------------------------
enum Unit {
    uNone, uVolt, uAmp, uOhm, uMilliohm, uMillihenry, uNewtonMetre, uRpm, uRatio, uDegree, uGram, uGramCm2, uCounts, uKelvinPerWatt,
    uCelsius, uHertz, uKilohertz, uMegahertz, uMicrosecond, uMillisecond, uBits, uCycles, uWatt, uMilliampHour, uPercent, uDegreePerSecond,
    uKp, uKi, uKd, uInteger
};

struct Field {
    const char* key;    // in files
    const char* label;
    Unit        unit;
    double      lo, hi;
    bool        log;     // the slider's scale
    bool        main;    // shown at once; the others under "All parameters"
    const char* about;
};

// A motor's or servo's, at its output shaft (after the gears) unless said otherwise.
enum ActuatorField {
    aTorque, aRpm, aVolts, aAmps, aGear, aMass, aIdle, aBacklash, aRotor, aOhms, aHenry, aCounts, aCool, aHot, aRange, aCentre, aDead,
    aRefresh, aFields
};
enum DriverField { dAmps, dPeak, dOhms, dDrop, dPwm, dChannels, dMicro, dFields };
enum ComputerField { cClock, cFlop, cTrig, cPwm, cAdc, cAdcTime, cBus, cJitter, cWatts, cCounters, cFields };
enum SensorField { sCounts, sNoise, sError, sLag, sRead, sFields };
enum PowerField { pVolts, pAmps, pOhms, pCapacity, pFields };
constexpr int kMaxFields = aFields;

inline const Field kActuatorFields[aFields] = {
    {"torque", "Peak torque", uNewtonMetre, 0.02, 60.0, true, true,
     "The most it turns the arm with: a brushed motor's or a servo's when held still (stalled), a stepper's holding torque."},
    {"speed", "No-load speed", uRpm, 5.0, 12000.0, true, true, "How fast it turns with nothing to move, at its rated voltage."},
    {"volts", "Rated voltage", uVolt, 1.0, 60.0, true, true, "The voltage the other numbers are given for."},
    {"amps", "Peak current", uAmp, 0.1, 100.0, true, true, "What makes the peak torque (a brushed motor's stall current). The driver and the supply must give it."},
    {"gear", "Gear ratio", uRatio, 1.0, 500.0, true, true,
     "Turns of the motor for one turn of the arm. More makes it stronger and slower: the torque and speed above follow."},
    {"mass", "Mass", uGram, 5.0, 3000.0, true, true, "The elbow's motor rides on arm 1, which the shoulder's motor has to carry."},
    {"idle", "No-load current", uAmp, 0.01, 5.0, true, false, "What friction in the motor and its gears takes."},
    {"backlash", "Backlash", uDegree, 0.0, 6.0, false, false, "Play between the gears: the arm is free to move this much before a tooth pushes it."},
    {"rotor", "Rotor inertia", uGramCm2, 0.01, 3000.0, true, false,
     "Of the motor alone. The arm feels it times the square of the gear ratio: often more than its own inertia."},
    {"ohms", "Winding resistance", uOhm, 0.02, 50.0, true, false, "Of the winding, cold. Current through it makes heat."},
    {"henry", "Winding inductance", uMillihenry, 0.01, 20.0, true, false, "How slowly the current follows the voltage."},
    {"counts", "Encoder", uCounts, 0.0, 65536.0, false, false,
     "Counts a turn: of the motor's own shaft for a motor, of the output for a servo. 0: it has none."},
    {"cool", "Heating", uKelvinPerWatt, 0.5, 80.0, true, false, "How much hotter the winding gets for each watt lost in it, after a while."},
    {"hot", "Hottest winding", uCelsius, 50.0, 180.0, false, false, "Above this the winding's insulation fails."},
    {"range", "Range", uDegree, 60.0, 360.0, false, false, "How far its shaft turns, from stop to stop. 360: without end."},
    {"centre", "Middle at", uDegree, -180.0, 180.0, false, true, "The joint's angle in the middle of the servo's range: how it is mounted. 0 hangs down."},
    {"dead", "Dead band", uDegree, 0.0, 3.0, false, false, "The servo leaves an error smaller than this alone."},
    {"refresh", "Pulses", uHertz, 20.0, 400.0, true, false, "How often it is told where to go."},
};
inline const Field kDriverFields[dFields] = {
    {"amps", "Lasting current", uAmp, 0.2, 80.0, true, true, "What each channel carries without end. Above it the chip heats up and in the end shuts down."},
    {"peak", "Peak current", uAmp, 0.3, 150.0, true, true, "The driver allows no more, even for a moment."},
    {"ohms", "On-resistance", uMilliohm, 1.0, 3000.0, true, true, "Of its transistors: voltage and heat lost on the way to the motor."},
    {"drop", "Voltage drop", uVolt, 0.0, 3.0, false, true, "Lost at any current: old bipolar chips like the L298 have one."},
    {"pwm", "PWM frequency", uKilohertz, 1.0, 100.0, true, false, "How often it switches."},
    {"channels", "Channels", uInteger, 1.0, 2.0, false, false, "How many motors it drives."},
    {"micro", "Microsteps", uInteger, 1.0, 256.0, true, false, "Steps it makes of one full step."},
};
inline const Field kComputerFields[cFields] = {
    {"clock", "Clock", uMegahertz, 8.0, 3000.0, true, true, "Of one core, on which the control loop runs."},
    {"flop", "Cycles for a sum", uCycles, 0.5, 200.0, true, false, "For one operation with floating-point numbers. Without the hardware for it, about a hundred."},
    {"trig", "Cycles for a sine", uCycles, 20.0, 4000.0, true, false, "The balance and the gravity compensation take several each time round."},
    {"pwm", "PWM resolution", uBits, 6.0, 16.0, false, false, "How finely it sets a motor's voltage."},
    {"adc", "Analog input", uBits, 0.0, 16.0, false, false, "Its resolution. 0: it has none, and cannot read a potentiometer."},
    {"adctime", "Analog reading", uMicrosecond, 0.2, 200.0, true, false, "The time one takes."},
    {"bus", "I2C bus", uKilohertz, 100.0, 1000.0, true, false, "How fast it talks to sensors like the AS5600 and the MPU-6050."},
    {"jitter", "Jitter", uMicrosecond, 0.0, 1000.0, false, true, "How late its loop may start: Linux has other things to do as well."},
    {"watts", "Power", uWatt, 0.05, 25.0, true, false, "What it takes from the supply."},
    {"counters", "Encoder counters", uInteger, 0.0, 1.0, false, false, "1: it counts an encoder's pulses in hardware. 0: every pulse interrupts it."},
};
inline const Field kSensorFields[sFields] = {
    {"counts", "Resolution", uCounts, 64.0, 65536.0, true, true, "Steps a turn. The speed is worked out from their differences, so coarse steps make it noisy."},
    {"noise", "Noise", uDegree, 0.0, 1.0, false, true, "Its readings scatter by this (one standard deviation)."},
    {"error", "Non-linearity", uDegree, 0.0, 5.0, false, true, "The largest steady error round a turn, as from a magnet a little off centre."},
    {"lag", "Lag", uMillisecond, 0.0, 20.0, false, true, "How long its filter takes to follow."},
    {"read", "Reading", uMicrosecond, 0.5, 1000.0, true, false, "The time the computer spends on one reading (at 400 kHz if it is on the I2C bus)."},
};
inline const Field kPowerFields[pFields] = {
    {"volts", "Voltage", uVolt, 3.0, 60.0, true, true, "A battery's is its nominal one: full, it gives more, and less as it empties."},
    {"amps", "Largest current", uAmp, 0.5, 200.0, true, true, "Above it a mains supply lets its voltage collapse; a battery is damaged."},
    {"ohms", "Internal resistance", uMilliohm, 1.0, 1000.0, true, true, "Its voltage sags by this much for each amp drawn."},
    {"capacity", "Capacity", uMilliampHour, 0.0, 10000.0, false, true, "What a full battery holds. 0: from the mains, without end."},
};

inline const Field* fieldsOf(int kind, int& count) {
    switch (kind) {
    case kMotor:
    case kServo:    count = aFields; return kActuatorFields;
    case kDriver:   count = dFields; return kDriverFields;
    case kComputer: count = cFields; return kComputerFields;
    case kSensor:   count = sFields; return kSensorFields;
    case kPower:    count = pFields; return kPowerFields;
    default:        count = 0; return nullptr;
    }
}

// ---- The catalogue --------------------------------------------------------------------------------
struct Item {
    int         kind, type;
    const char* key;    // in files
    const char* name;
    const char* brief;  // under the name on the shelf
    const char* about;
    double      vMin, vMax;  // V: what it runs on (0, 0: nothing to say)
    Control     control;     // what a driver's or servo's electronics take
    double      safe;        // N m: what the gearbox carries for a moment (0: as much as the motor gives)
    float       size[3];     // mm: a round motor's diameter and length (the third 0); else width, height and depth
    uint32_t    color;       // of its body, sRGB
    double      v[kMaxFields];
};

constexpr double kKgCm = 0.0980665;  // N m: the unit hobby parts give their torque in

// A motor's or servo's numbers, in the order of ActuatorField:
//   torque, rpm, V, A, gear, g, idle A, backlash, rotor g cm2, ohm (0: V / A), mH, counts, K/W, max C, range, middle, dead band, pulses
inline const Item kCatalogue[] = {
    {kPendulum, tNone, "pendulum", "The pendulum", "two arms", "The double pendulum the parts are mounted on: its arms, balls and bearings.",
     0, 0, kNoControl, 0, {0, 0, 0}, 0x9AA4B0, {}},

    // ---- Motors, which need a driver ----
    {kMotor, tBrushed, "pololu-25d-47", "Pololu 25D 47:1", "brushed gearmotor, 101 g",
     "A light brushed motor with steel spur gears and an encoder: small enough to ride on the elbow.",
     3, 14, kNoControl, 8 * kKgCm, {25, 67, 0}, 0xA7ADB5, {15 * kKgCm, 220, 12, 5.0, 47, 101, 0.30, 1.5, 6, 0, 1.2, 48, 15, 100, 360, 0, 0, 0}},
    {kMotor, tBrushed, "pololu-37d-30", "Pololu 37D 30:1", "brushed gearmotor, 200 g",
     "The hobby robot's classic: a brushed motor with metal gears and a 64-count encoder. Quick, but not strong.",
     3, 14, kNoControl, 25 * kKgCm, {37, 68, 0}, 0xA7ADB5, {14 * kKgCm, 330, 12, 5.5, 30, 200, 0.20, 1.5, 12, 0, 1.5, 64, 10, 100, 360, 0, 0, 0}},
    {kMotor, tBrushed, "pololu-37d-70", "Pololu 37D 70:1", "brushed gearmotor, 205 g",
     "The same motor with more gears: twice the torque at half the speed.",
     3, 14, kNoControl, 25 * kKgCm, {37, 70, 0}, 0xA7ADB5, {27 * kKgCm, 150, 12, 5.5, 70, 205, 0.20, 1.5, 12, 0, 1.5, 64, 10, 100, 360, 0, 0, 0}},
    {kMotor, tBrushed, "pololu-37d-131", "Pololu 37D 131:1", "brushed gearmotor, 210 g",
     "The strongest of them: it could break its own gears, which carry 2.5 N m for a moment and 1 N m all the time.",
     3, 14, kNoControl, 25 * kKgCm, {37, 72.5f, 0}, 0xA7ADB5, {45 * kKgCm, 76, 12, 5.5, 131.25, 210, 0.20, 1.5, 12, 0, 1.5, 64, 10, 100, 360, 0, 0, 0}},
    {kMotor, tBrushed, "maxon-re30-gp32", "maxon RE 30 + GP 32", "60 W precision motor, 33:1",
     "An industrial brushed motor with a planetary gearhead and a 500-line encoder, as in surgical robots and on Mars.",
     3, 30, kNoControl, 3.4, {32, 105, 0}, 0xC9CDD2, {0.999 * 33 * 0.75, 9100.0 / 33, 24, 39.8, 33, 450, 0.18, 0.8, 34.8, 0.603, 0.119, 2000, 7.7, 125, 360, 0, 0, 0}},
    {kMotor, tBrushless, "maxon-ec45", "maxon EC 45 flat 70 W", "brushless, direct drive",
     "A flat brushless motor straight on the joint: no gears, no play, and little torque. It cannot hold an arm up for long.",
     8, 48, kNoControl, 0, {45, 27, 0}, 0xC9CDD2, {1.46, 6110, 24, 39.5, 1, 141, 0.234, 0, 181, 0.608, 0.463, 4096, 8, 125, 360, 0, 0, 0}},
    {kMotor, tStepper, "nema17", "NEMA 17 stepper", "0.59 N m, direct drive",
     "A stepper motor (17HS19-2004S1): it goes where it is told without a sensor, until the load is too much and it loses steps.",
     3, 48, kNoControl, 0, {42, 42, 48}, 0x3A3F47, {0.59, 1000, 2.8, 2.0, 1, 390, 0.05, 0, 82, 1.4, 3.0, 0, 6, 130, 360, 0, 0, 0}},
    {kMotor, tStepper, "nema17-geared", "NEMA 17 with 5:1 gears", "2 N m geared stepper",
     "A NEMA 17 stepper with a planetary gearbox: five times the torque and the resolution, a fifth of the speed.",
     3, 48, kNoControl, 3.0, {42, 42, 81}, 0x3A3F47, {2.0, 250, 2.8, 1.68, 5.18, 570, 0.05, 1.0, 82, 1.65, 3.2, 0, 6, 130, 360, 0, 0, 0}},
    {kMotor, tStepper, "nema23", "NEMA 23 stepper", "1.26 N m, direct drive",
     "A larger stepper motor (23HS22-2804S), as in small milling machines. Heavy: better on the shoulder than on the elbow.",
     3, 50, kNoControl, 0, {57, 57, 56}, 0x3A3F47, {1.26, 800, 2.5, 2.8, 1, 700, 0.05, 0, 300, 0.9, 2.5, 0, 4, 130, 360, 0, 0, 0}},

    // ---- Servos: only power and a signal ----
    {kServo, tHobby, "sg90", "TowerPro SG90", "9 g micro servo",
     "The 9 gram servo of every starter kit. Plastic gears, half a turn: for a very small pendulum.",
     4.5, 6.2, kPosition, 0, {23, 22, 12}, 0x2F6FD0, {1.8 * kKgCm, 100, 4.8, 0.65, 250, 9, 0.10, 1.2, 0.05, 0, 0.3, 1024, 60, 85, 180, 90, 1.0, 50}},
    {kServo, tHobby, "mg996r", "TowerPro MG996R", "11 kg cm hobby servo",
     "The standard metal-gear hobby servo: told an angle 50 times a second, it goes there by itself. It tells nothing back.",
     4.8, 7.2, kPosition, 0, {41, 43, 20}, 0x25282D, {11 * kKgCm, 71.4, 6, 2.5, 270, 55, 0.20, 1.0, 1.0, 0, 0.6, 1024, 25, 85, 180, 90, 0.5, 50}},
    {kServo, tHobby, "ds3218", "DS3218 20 kg", "hobby servo, 270 degrees",
     "A stronger digital hobby servo with three quarters of a turn: enough to hang down and to point up.",
     4.8, 6.8, kPosition, 0, {40, 40.5f, 20}, 0xB9412F, {21.5 * kKgCm, 71.4, 6.8, 3.6, 270, 60, 0.20, 0.8, 1.0, 0, 0.5, 4096, 22, 85, 270, 90, 0.4, 50}},
    {kServo, tBus, "sts3215", "Feetech STS3215", "30 kg cm bus servo",
     "A serial bus servo with a magnetic encoder, 345:1, as in the SO-101 robot arm. It reports its angle, and takes a voltage too.",
     6, 12.6, kVoltage, 0, {45.2f, 35, 24.7f}, 0x25282D, {30 * kKgCm, 45, 12, 2.7, 345, 55, 0.19, 0.5, 0.8, 0, 0.6, 4096, 25, 75, 360, 0, 0.1, 400}},
    {kServo, tBus, "ax-12a", "Dynamixel AX-12A", "1.5 N m robot servo",
     "ROBOTIS's servo for walking robots: it takes an angle within 300 degrees and reports where it is.",
     9, 12.6, kPosition, 0, {32, 50, 40}, 0x1F2226, {1.5, 59, 12, 1.5, 254, 54.6, 0.10, 0.5, 0.5, 0, 0.8, 1229, 25, 75, 300, 90, 0.3, 400}},
    {kServo, tBus, "xl430", "Dynamixel XL430-W250", "1.5 N m robot servo",
     "A small robot servo with a 4096-step encoder that turns without end. Its voltage can be set directly.",
     6.5, 12.6, kVoltage, 0, {28.5f, 46.5f, 34}, 0x1F2226, {1.5, 61, 12, 1.4, 258.5, 57.2, 0.10, 0.3, 0.5, 0, 0.8, 4096, 25, 75, 360, 0, 0.1, 400}},
    {kServo, tBus, "xm430", "Dynamixel XM430-W350", "4.1 N m robot servo",
     "A research arm's servo: it controls its current, so the computer can ask it for a torque.",
     10, 14.8, kCurrent, 0, {28.5f, 46.5f, 34}, 0x1F2226, {4.1, 46, 12, 2.3, 353.5, 82, 0.10, 0.25, 0.3, 0, 0.6, 4096, 20, 80, 360, 0, 0.1, 400}},
    {kServo, tBus, "xm540", "Dynamixel XM540-W270", "10.6 N m robot servo",
     "The large one of the family, for the shoulder of a robot arm.",
     10, 14.8, kCurrent, 0, {33.5f, 58.5f, 44}, 0x1F2226, {10.6, 30, 12, 4.4, 272.5, 165, 0.15, 0.25, 2.0, 0, 0.5, 4096, 12, 80, 360, 0, 0.1, 400}},
    {kServo, tActuator, "ak60-6", "CubeMars AK60-6", "9 N m, 6:1 actuator",
     "A walking robot's joint: a brushless motor, few gears and its own driver. Quick, strong, and easy to push back.",
     18, 28, kCurrent, 0, {79, 39.5f, 0}, 0x33373D, {9.0, 560, 24, 22.7, 6, 368, 0.5, 0.55, 243.5, 0.202, 0.138, 16384, 3.0, 100, 360, 0, 0, 400}},
    {kServo, tActuator, "ak80-9", "CubeMars AK80-9", "22 N m, 9:1 actuator",
     "Its larger brother (V3, 48 V), as in the legs of four-legged robots.",
     24, 52, kCurrent, 0, {98, 38.5f, 0}, 0x33373D, {22.0, 570, 48, 28.0, 9, 490, 0.65, 0.25, 1118, 0.160, 0.116, 65536, 2.5, 100, 360, 0, 0, 400}},

    // ---- Drivers: continuous A, peak A, mohm, V dropped, PWM kHz, channels, microsteps ----
    {kDriver, tBridge, "tb6612", "TB6612FNG", "2 x 1.2 A H-bridge", "A small efficient driver for two little motors. A stalled 37D asks four times what it can carry.",
     4.5, 13.5, kVoltage, 0, {20, 3, 20}, 0x8E2430, {1.2, 3.2, 500, 0, 100, 2, 0}},
    {kDriver, tBridge, "l298n", "L298N module", "2 x 2 A H-bridge", "The red module everyone starts with. Its bipolar transistors swallow 2 to 3 volts of the motor's supply.",
     5, 35, kVoltage, 0, {43, 27, 43}, 0xB0262E, {2.0, 3.0, 1400, 0.4, 25, 2, 0}},
    {kDriver, tBridge, "vnh5019", "Pololu VNH5019", "12 A H-bridge", "A strong driver for one motor: 12 A all the time, 30 A for a moment.",
     5.5, 24, kVoltage, 0, {38, 5, 28}, 0x23603A, {12, 30, 36, 0, 20, 1, 0}},
    {kDriver, tBridge, "bts7960", "BTS7960 (IBT-2)", "43 A H-bridge", "Two big half-bridges under a heat sink: far more than these motors need.",
     6, 27, kVoltage, 0, {50, 43, 50}, 0x2E4B8F, {15, 43, 16, 0, 25, 1, 0}},
    {kDriver, tAmplifier, "escon-50-5", "maxon ESCON 50/5", "5 A servo amplifier", "Controls the current of a brushed or brushless motor 53,600 times a second: the computer asks for a torque.",
     10, 50, kCurrent, 0, {75, 28, 115}, 0x3C4148, {5, 15, 60, 0, 53.6, 1, 0}},
    {kDriver, tFoc, "moteus", "mjbots moteus r4", "100 A brushless driver", "Field-oriented control for brushless motors at up to 30 kHz, on a board of 14 grams.",
     10, 44, kCurrent, 0, {46, 8, 53}, 0x1E1E22, {12, 100, 10, 0, 30, 1, 0}},
    {kDriver, tFoc, "odrive-s1", "ODrive S1", "80 A brushless driver", "A brushless driver for heavier motors.",
     12, 50, kCurrent, 0, {66, 14, 50}, 0x20242A, {40, 80, 5, 0, 24, 1, 0}},
    {kDriver, tChopper, "a4988", "A4988", "1 A stepper driver", "The stepper driver of early 3D printers. Without a heat sink it carries 1 A.",
     8, 35, kPosition, 0, {15, 10, 20}, 0xB0262E, {1.0, 2.0, 640, 0, 30, 1, 16}},
    {kDriver, tChopper, "drv8825", "DRV8825", "1.5 A stepper driver", "Takes up to 45 V: more voltage keeps a stepper's torque up at speed.",
     8.2, 45, kPosition, 0, {15, 10, 20}, 0x5A2A7A, {1.5, 2.2, 400, 0, 30, 1, 32}},
    {kDriver, tChopper, "tmc2209", "TMC2209", "2 A silent stepper driver", "Smooth and quiet: it fills in 256 microsteps between the full ones.",
     4.75, 29, kPosition, 0, {15, 10, 20}, 0x1E1E22, {2.0, 2.8, 340, 0, 35, 1, 256}},
    {kDriver, tChopper, "tb6600", "TB6600 module", "4 A stepper driver", "For the larger steppers of small milling machines, in a box with a heat sink.",
     9, 42, kPosition, 0, {56, 33, 96}, 0x2B2F36, {4.0, 4.5, 400, 0, 30, 1, 32}},

    // ---- Computers: MHz, cycles for a sum, for a sine, PWM bits, ADC bits, ADC us, I2C kHz, jitter us, W, counters ----
    {kComputer, tBoard, "uno", "Arduino Uno R3", "16 MHz, 8 bits", "Eight bits and no hardware for decimal numbers: it does a balance loop a few hundred times a second.",
     6, 20, kNoControl, 0, {68.6f, 12, 53.4f}, 0x00818A, {16, 130, 1800, 8, 10, 112, 400, 2, 0.25, 0}},
    {kComputer, tBoard, "nano", "Arduino Nano", "16 MHz, 8 bits", "The Uno's processor on a board of 45 mm.",
     6, 20, kNoControl, 0, {45, 8, 18}, 0x00818A, {16, 130, 1800, 8, 10, 112, 400, 2, 0.15, 0}},
    {kComputer, tBoard, "pico", "Raspberry Pi Pico", "133 MHz", "Quick, but it works decimal numbers out in software; its programmable pins count encoders.",
     1.8, 5.5, kNoControl, 0, {51, 5, 21}, 0x1F7A3D, {133, 75, 650, 12, 12, 2, 400, 1, 0.15, 1}},
    {kComputer, tBoard, "esp32", "ESP32 DevKitC", "240 MHz, Wi-Fi", "Two quick cores with floating point, and Wi-Fi, which now and then gets in the loop's way.",
     5, 12, kNoControl, 0, {55, 8, 28}, 0x24272C, {240, 5, 300, 12, 12, 40, 400, 10, 0.8, 1}},
    {kComputer, tBoard, "nucleo", "STM32 Nucleo-F446RE", "180 MHz, for motor control", "A microcontroller made for motors: timers that count encoders and drive bridges by themselves.",
     7, 12, kNoControl, 0, {70, 10, 82.5f}, 0xE8EAED, {180, 3, 120, 13, 12, 1, 1000, 0.2, 0.4, 1}},
    {kComputer, tBoard, "teensy", "Teensy 4.1", "600 MHz", "The quickest of the small boards: a balance loop takes it a few microseconds.",
     3.6, 5.5, kNoControl, 0, {61, 5, 18}, 0x1F6B3A, {600, 1.5, 60, 12, 10, 2, 1000, 0.1, 0.5, 1}},
    {kComputer, tLinux, "pi-zero-2", "Raspberry Pi Zero 2 W", "4 x 1 GHz, Linux", "A whole Linux computer of 65 mm. No analog inputs, and its loop is late now and then.",
     5, 5.2, kNoControl, 0, {65, 5, 30}, 0x1F7A3D, {1000, 1.5, 60, 11, 0, 0.2, 400, 120, 1.5, 0}},
    {kComputer, tLinux, "pi-5", "Raspberry Pi 5", "4 x 2.4 GHz, Linux", "A desktop computer of a credit card's size: any amount of arithmetic, if not always on time.",
     5, 5.2, kNoControl, 0, {85, 17, 56}, 0x1F7A3D, {2400, 1, 40, 11, 0, 0.2, 400, 60, 5, 0}},
    {kComputer, tLinux, "jetson", "Jetson Orin Nano", "6 x 1.7 GHz + GPU, Linux", "For robots that see: far more than two motors need, and as late now and then as any Linux.",
     9, 20, kNoControl, 0, {100, 35, 79}, 0x2B2F36, {1700, 1, 40, 11, 0, 0.2, 400, 60, 10, 0}},

    // ---- Sensors: counts a turn, noise, non-linearity (degrees), lag (ms), reading (us) ----
    {kSensor, tMagnetic, "as5600", "AS5600", "12-bit magnetic, I2C", "Looks at a magnet on the shaft. Cheap and without wear; the magnet's centring sets its error.",
     3, 5.5, kNoControl, 0, {23, 4, 23}, 0x2C3E8F, {4096, 0.04, 1.0, 0.3, 120}},
    {kSensor, tMagnetic, "as5048a", "AS5048A", "14-bit magnetic, SPI", "Four times as fine, and read in microseconds.",
     3, 5.5, kNoControl, 0, {28, 4, 22}, 0x2C3E8F, {16384, 0.06, 0.8, 0.1, 8}},
    {kSensor, tQuadrature, "amt102", "CUI AMT102-V", "8192-count encoder", "A capacitive encoder: exact, without noise, and it only needs counting.",
     3.6, 5.5, kNoControl, 0, {30, 17, 35}, 0x24272C, {8192, 0, 0.25, 0, 1}},
    {kSensor, tQuadrature, "e6b2", "Omron E6B2-CWZ6C", "1000-line optical encoder", "The industrial kind: a slotted disc and light, 4000 counts a turn.",
     5, 24, kNoControl, 0, {40, 39, 0}, 0x24272C, {4000, 0, 0.05, 0, 1}},
    {kSensor, tPot, "pot", "Potentiometer 10k", "analog, a few cents", "A resistor with a wiper. The computer's analog input sets how finely it is read, and it is noisy.",
     3, 5.5, kNoControl, 0, {17, 20, 0}, 0x9AA4B0, {4096, 0.12, 1.5, 0.1, 5}},
    {kSensor, tImu, "mpu6050", "MPU-6050", "gyroscope + accelerometer", "Glued to the arm, it feels which way is down. Slow to follow, and shaken by every knock.",
     3, 5.5, kNoControl, 0, {20, 3, 16}, 0x2C3E8F, {16384, 0.15, 0.8, 5, 400}},

    // ---- Power: V, A, mohm, mAh ----
    {kPower, tNimh, "aa4", "4 x AA NiMH", "4.8 V, 2000 mAh", "Four rechargeable cells in a holder: enough for a small servo or two.",
     0, 0, kNoControl, 0, {58, 16, 62}, 0x2A6B45, {4.8, 6, 200, 2000}},
    {kPower, tMains, "bec6", "6 V 8 A supply", "for hobby servos", "A mains adapter or a UBEC, as model aeroplanes use for their servos.",
     0, 0, kNoControl, 0, {54, 30, 100}, 0x24272C, {6.0, 8, 30, 0}},
    {kPower, tLipo, "lipo2", "LiPo 2S 2200 mAh", "7.4 V battery", "Two lithium cells: 8.4 V when full.",
     0, 0, kNoControl, 0, {34, 16, 105}, 0x7A5A12, {7.4, 77, 18, 2200}},
    {kPower, tMains, "psu12-5", "12 V 5 A adapter", "from the mains", "A laptop-style adapter. Two stalled gearmotors ask for twice its current, and its voltage collapses.",
     0, 0, kNoControl, 0, {54, 32, 115}, 0x24272C, {12, 5, 40, 0}},
    {kPower, tLipo, "lipo3", "LiPo 3S 2200 mAh", "11.1 V battery, 35C", "Three lithium cells: 12.6 V when full, and all the current one could want.",
     0, 0, kNoControl, 0, {34, 24, 105}, 0x7A5A12, {11.1, 77, 25, 2200}},
    {kPower, tMains, "psu24", "24 V 14.6 A supply", "350 W, from the mains", "A switching supply in a metal cage, as in 3D printers and small machines.",
     0, 0, kNoControl, 0, {115, 30, 215}, 0xB8BDC4, {24, 14.6, 10, 0}},
    {kPower, tLipo, "lipo6", "LiPo 6S 5000 mAh", "22.2 V battery", "Six lithium cells, as in large drones: 25.2 V when full.",
     0, 0, kNoControl, 0, {50, 50, 155}, 0x7A5A12, {22.2, 200, 18, 5000}},
    {kPower, tMains, "psu48", "48 V 12.5 A supply", "600 W, from the mains", "For the larger actuators.",
     0, 0, kNoControl, 0, {127, 64, 247}, 0xB8BDC4, {48, 12.5, 20, 0}},
    {kPower, tMains, "bench-psu", "Laboratory supply", "0 to 30 V, 10 A", "Turn its voltage up and down while the pendulum runs, and see who minds.",
     0, 0, kNoControl, 0, {160, 160, 260}, 0xD7DADE, {12, 10, 5, 0}},
};
constexpr int kItemCount = static_cast<int>(sizeof(kCatalogue) / sizeof(kCatalogue[0]));

inline int findItem(const char* key) {
    for (int i = 0; i < kItemCount; ++i)
        if (std::strcmp(kCatalogue[i].key, key) == 0) return i;
    return -1;
}

inline const char* kindName(int kind) {
    static const char* const names[kKindCount] = {"Pendulum", "Motors", "Servos", "Drivers", "Computers", "Sensors", "Power"};
    return names[kind];
}

// Whether a field says anything about a part of this type (a stepper has no no-load speed, ...).
inline bool fieldApplies(const Item& item, int field) {
    if (item.kind == kMotor || item.kind == kServo) {
        const bool servo = item.kind == kServo, hobby = item.type == tHobby;
        switch (field) {
        case aRpm:
        case aIdle:     return item.type != tStepper;
        case aVolts:    return item.type != tStepper;
        case aOhms:     return item.type != tBrushed && item.type != tHobby && item.type != tBus;  // (theirs: volts / amps)
        case aCounts:   return item.type != tStepper && !hobby;
        case aBacklash: return item.v[aGear] > 1.0;
        case aGear:     return item.v[aGear] > 1.0 || !servo;
        case aRange:
        case aCentre:   return servo && item.v[aRange] < 360.0;
        case aDead:
        case aRefresh:  return hobby;
        default:        return true;
        }
    }
    if (item.kind == kDriver) {
        if (field == dMicro) return item.type == tChopper;
        if (field == dDrop) return item.type == tBridge;
        return field != dChannels;
    }
    return true;
}

}  // namespace hw
