// =============================================================================
//  circuit/boards.cpp  -  the mini-computers (see boards.hpp)
// =============================================================================
//  Where the numbers come from (circuit_tests.cpp, "makers", holds the pins against these sheets):
//    Raspberry Pi   the header, what its pins may carry, their pulls and thresholds, what a bare board draws and the
//                   supplies: "Raspberry Pi hardware" at raspberrypi.com
//    Pico           the RP2040's data sheet; the header: the Pico's
//    Arduino        the ATmega328P's data sheet, the circuit diagrams of Uno R3 and Nano
//    ESP32          Espressif's data sheet and ESP-IDF; the header: the 30-pin DevKit
//  The resistance of an output and the point at which an input changes are typical values between the limits there.
// =============================================================================
#include "boards.hpp"
#include "camera.hpp"
#include "runner.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace ckt {

namespace {

// ---- The table -----------------------------------------------------------------------------------------------------------
// "3V3 GPIO2/SDA=2 - GND": a column of the header from top to bottom; "-" is a gap, "=2" says which GPIO it is.
void column(Board& b, const char* spec, int x, int y, int number, int count) {
    std::istringstream s(spec);
    std::string        w;
    for (; s >> w; ++y) {
        if (w == "-") continue;
        HeaderPin p;
        p.x = x, p.y = y, p.number = number;
        number += count;
        const size_t eq = w.find('=');
        if (eq != std::string::npos) p.gpio = std::atoi(w.c_str() + eq + 1), w.resize(eq);
        const size_t slash = w.find('/');
        if (slash != std::string::npos) p.also = w.substr(slash + 1), w.resize(slash);
        p.name = w;
        static const std::pair<const char*, Foot> kFeet[] = {
            {"GND", Foot::Ground}, {"AGND", Foot::Ground}, {"5V", Foot::Five}, {"VSYS", Foot::Five}, {"3V3", Foot::Three}, {"VIN", Foot::Input}, {"VBUS", Foot::Input},
            {"CAM", Foot::Camera}, {"CAM0", Foot::Camera}, {"CAM1", Foot::Camera},
            {"RESET", Foot::Reset}, {"RST", Foot::Reset}, {"RUN", Foot::Reset}, {"EN", Foot::Reset}, {"3V3_EN", Foot::Enable}, {"AREF", Foot::Reference}, {"VREF", Foot::Reference}, {"IOREF", Foot::Rail}};
        for (const auto& f : kFeet)
            if (w == f.first) p.foot = f.second;
        b.pins.push_back(p);
    }
}

const char* const kPiBlink = R"(# An LED on GPIO 17 (pin 11), and 220 ohms from it to GND
from gpiozero import LED
from signal import pause

led = LED(17)
led.blink(on_time=0.5, off_time=0.5)

print("The LED blinks. Ctrl+C ends the program.")
pause()
)";
const char* const kPicoBlink = R"(# The LED on the board is on GP25
from machine import Pin
from time import sleep

led = Pin("LED", Pin.OUT)

while True:
    led.toggle()
    print("LED:", led.value())
    sleep(0.5)
)";
const char* const kArduinoBlink = R"(// The LED on the board
void setup() {
  Serial.begin(115200);
  pinMode(LED_BUILTIN, OUTPUT);
}

void loop() {
  digitalWrite(LED_BUILTIN, HIGH);
  Serial.println("on");
  delay(500);
  digitalWrite(LED_BUILTIN, LOW);
  Serial.println("off");
  delay(500);
}
)";
const char* const kEspBlink = R"(# The LED on the board is on GPIO 2
from machine import Pin
from time import sleep

led = Pin(2, Pin.OUT)

while True:
    led.value(not led.value())
    print("LED:", led.value())
    sleep(0.5)
)";

const char* const kCamBlink = R"(# The red LED on the back is on GPIO 33. It lights when that pin is low.
from machine import Pin
from time import sleep

led = Pin(33, Pin.OUT, value=1)

while True:
    led.value(not led.value())
    print("LED:", "off" if led.value() else "on")
    sleep(0.5)
)";
const char* const kCamSketch = R"(// The red LED on the back is on GPIO 33. It lights when that pin is low.
const int led = 33;

void setup() {
  Serial.begin(115200);
  pinMode(led, OUTPUT);
}

void loop() {
  digitalWrite(led, LOW);
  Serial.println("on");
  delay(500);
  digitalWrite(led, HIGH);
  Serial.println("off");
  delay(500);
}
)";

Board raspberry(Is is, const char* key, const char* name, const char* brief, const char* about) {
    Board b;
    b.is = is, b.key = key, b.name = name, b.brief = brief, b.about = about, b.letter = "PI";
    b.language = Language::Python;
    b.starter  = kPiBlink;
    column(b, "3V3 GPIO2/SDA=2 GPIO3/SCL=3 GPIO4=4 GND GPIO17=17 GPIO27=27 GPIO22=22 3V3 GPIO10/MOSI=10 GPIO9/MISO=9 GPIO11/SCLK=11 GND GPIO0=0 GPIO5=5 GPIO6=6 GPIO13=13 GPIO19=19 GPIO26=26 GND", -8, -10, 1, 2);
    column(b, "5V 5V GND GPIO14/TXD=14 GPIO15/RXD=15 GPIO18=18 GND GPIO23=23 GPIO24=24 GND GPIO25=25 GPIO8/CE0=8 GPIO7/CE1=7 GPIO1=1 GND GPIO12=12 GND GPIO16=16 GPIO20=20 GPIO21=21", 8, -10, 2, 2);
    std::sort(b.pins.begin(), b.pins.end(), [](const HeaderPin& p, const HeaderPin& q) { return p.number < q.number; });
    if (is == Is::Pi5) column(b, "CAM0", -2, 11, 0, 0), column(b, "CAM1", 2, 11, 0, 0);
    else column(b, "CAM", 0, 11, 0, 0);
    b.fixed = 1800.0, b.pullsUp = 8, b.pullsDown = 27;
    b.usbVolts = 5.1, b.usbAmps = 3.0, b.usbOhms = 0.06, b.draws = 0.6;
    b.brown  = 2.9;
    b.second = {3.3, 0.6, 0.04, 3.9, 4.2, true};
    b.pace   = {2.5e-7, 2e-6, 1e-4, 32, 8, 10, 3.3, 0.0};
    b.pace.figure = 1.2e-9;
    b.room = 64000000;  // (as much of its SD card as this program can spare)
    b.real = {1.95e-7, 4, 4e9};
    b.radio.maker = 0xDCA632, b.radio.voice = {12e6, 5e-4, 131072, 0.0, 3.0, false, 1000, 1000, 0.0};
    return b;
}

std::vector<Board> makeBoards() {
    std::vector<Board> all;
    const char* const  kHeader = "Its 40 pins are where they are on the real one: pin 1 is at the top left. The pins work with 3.3 V: 5 V at one of them destroys it. Each may carry 16 mA, all of them together 50 mA: enough "
                             "for LEDs, not for motors, which need a transistor. Programs are written in Python, with gpiozero or RPi.GPIO. It has no converter for analog voltages: an MCP3008 adds one.";
    {
        Board b = raspberry(Is::Pi5, "pi5", "Raspberry Pi 5", "40 pins, 3.3 V, Python", kHeader);
        b.usbAmps = 5.0, b.draws = 0.8, b.real = {8.5e-8, 4, 8e9}, b.pace.figure = 4e-10;
        b.radio.maker = 0x2CCF67, b.radio.voice.rate = 25e6, b.radio.voice.delay = 4e-4;
        all.push_back(b);
    }
    all.push_back(raspberry(Is::Pi4, "pi4", "Raspberry Pi 4", "40 pins, 3.3 V, Python", kHeader));
    {
        Board b = raspberry(Is::PiZero, "pizero", "Raspberry Pi Zero 2 W", "40 pins, 3.3 V, Python, small", kHeader);
        b.usbAmps = 2.0, b.draws = 0.35, b.rises = 1.4, b.falls = 1.1, b.pace.instruction = 5e-7, b.real = {6e-7, 4, 5e8}, b.pace.figure = 3e-9;
        b.radio.maker = 0xB827EB, b.radio.voice.rate = 4.5e6, b.radio.voice.delay = 8e-4;
        all.push_back(b);
    }
    {
        Board b;
        b.is = Is::Pico, b.key = "pico", b.name = "Raspberry Pi Pico", b.brief = "RP2040, 3.3 V, MicroPython or C++", b.letter = "PICO";
        b.about    = "A microcontroller: its program starts at once when it gets power. Three of its pins (GP26 to GP28) measure voltages from 0 to 3.3 V with 12 bits, and every pin can make a PWM signal. VSYS takes 1.8 to 5.5 V, so "
                     "that it runs from batteries. 5 V at a pin destroy it.";
        b.language = Language::MicroPython, b.both = true, b.starter = kPicoBlink, b.other = kArduinoBlink, b.room = 1400000;
        column(b, "GP0/TX=0 GP1/RX=1 GND GP2=2 GP3=3 GP4/SDA=4 GP5/SCL=5 GND GP6=6 GP7=7 GP8=8 GP9=9 GND GP10=10 GP11=11 GP12=12 GP13=13 GND GP14=14 GP15=15", -8, -10, 1, 1);
        column(b, "VBUS VSYS GND 3V3_EN 3V3 VREF GP28/A2=28 AGND GP27/A1=27 GP26/A0=26 RUN GP22=22 GND GP21=21 GP20=20 GP19/MOSI=19 GP18/SCK=18 GND GP17/CS=17 GP16/MISO=16", 8, -10, 40, -1);
        std::sort(b.pins.begin(), b.pins.end(), [](const HeaderPin& p, const HeaderPin& q) { return p.number < q.number; });
        b.inside = {25}, b.led = 25, b.adc = {26, 27, 28};
        b.ohms = 45.0, b.pull = 60e3, b.pullsDown = 28, b.pinAmps = 0.012, b.pinMost = 0.025, b.allAmps = 0.050;
        b.usbAmps = 0.5, b.draws = 0.025, b.brown = 2.6;
        b.first  = {0.0, 0.0, 0.0, 0.0, 0.0, false};  // (a Schottky diode from VBUS to VSYS)
        b.second = {3.3, 0.6, 0.06, 1.6, 1.8, true};
        b.hertz  = 1000.0;
        b.pace   = {1e-6, 1.5e-6, 5e-6, 32, 16, 16, 3.3, 0.0};
        b.pace.heap = 233e3, b.pace.figure = 7e-7;  // (numbers with a point are reckoned by a program there: 70 cycles)
        all.push_back(b);
        // The same board with a chip for Wi-Fi. Its LED hangs on that chip and has no number, only a name.
        b.is = Is::PicoW, b.key = "picow", b.name = "Raspberry Pi Pico W", b.brief = "a Pico with Wi-Fi, MicroPython or C++";
        b.about = "A Pico with Wi-Fi: its program joins the network of a Wi-Fi router with the module network, or WiFi.h in C++. Its LED hangs on the Wi-Fi chip: it is Pin(\"LED\") or LED_BUILTIN, not GP25. Three of its pins (GP26 to "
                  "GP28) measure voltages from 0 to 3.3 V with 12 bits, and every pin can make a PWM signal. VSYS takes 1.8 to 5.5 V. 5 V at a pin destroy it.";
        b.inside = {25, 63}, b.led = 63, b.pace.heap = 190e3;
        b.radio.maker = 0x28CDC1, b.radio.voice = {6e5, 1.5e-3, 11680, 2.6, 3.0, true, 8, 8, 0.2}, b.radio.hears = 0.04, b.radio.sends = 0.2;
        all.push_back(b);
    }
    {
        Board b;
        b.is = Is::Uno, b.key = "uno", b.name = "Arduino Uno", b.brief = "ATmega328P, 5 V, Arduino C++", b.letter = "UNO";
        b.about    = "The best known of them. Its pins work with 5 V and carry 20 mA (40 mA is the end). A0 to A5 measure 0 to 5 V with 10 bits; the pins with a ~ can make a PWM signal. VIN takes 7 to 12 V. Programs are written in "
                     "Arduino's C++; an int has 16 bits and overflows at 32767.";
        b.language = Language::Arduino, b.starter = kArduinoBlink;
        column(b, "- - IOREF RESET 3V3 5V GND GND VIN - A0=14 A1=15 A2=16 A3=17 A4/SDA=18 A5/SCL=19", -8, -8, 0, 0);
        column(b, "AREF GND 13/SCK=13 12/MISO=12 ~11/MOSI=11 ~10/CS=10 ~9=9 8=8 - 7=7 ~6=6 ~5=5 4=4 ~3=3 2=2 1/TX=1 0/RX=0", 8, -8, 0, 0);
        b.led = 13, b.usbIn = 0, b.usbOut = 1, b.pwm = {3, 5, 6, 9, 10, 11}, b.adc = {14, 15, 16, 17, 18, 19};
        b.logic = 5.0, b.rises = 2.7, b.falls = 2.2, b.ohms = 25.0, b.pull = 35e3, b.pinAmps = 0.020, b.pinMost = 0.040, b.allAmps = 0.200;
        b.usbAmps = 0.5, b.draws = 0.045, b.brown = 2.7;
        b.most3  = 5.5;  // (nothing but a regulator is there: an LP2985 stands at its output what it has at its input)
        b.first  = {5.0, 0.8, 0.1, 0.0, 1.8, false};
        b.second = {3.3, 0.15, 0.3, 0.0, 0.3, false};
        b.hertz  = 490.0;
        b.pace   = {3e-7, 4e-6, 1.12e-4, 16, 8, 10, 5.0, 0.0};
        all.push_back(b);
        b.is = Is::Nano, b.key = "nano", b.name = "Arduino Nano", b.brief = "The Uno's chip, small, for breadboards", b.letter = "NANO";
        b.about = "The same chip as the Uno's on a board that fits a breadboard, with two more analog inputs (A6 and A7, which can do nothing else).";
        b.pins.clear();
        column(b, "D13/SCK=13 3V3 AREF A0=14 A1=15 A2=16 A3=17 A4/SDA=18 A5/SCL=19 A6=20 A7=21 5V RST GND VIN", -8, -7, 0, 0);
        column(b, "D12/MISO=12 D11~/MOSI=11 D10~/CS=10 D9~=9 D8=8 D7=7 D6~=6 D5~=5 D4=4 D3~=3 D2=2 GND RST D0/RX=0 D1/TX=1", 8, -7, 0, 0);
        b.adc.push_back(20), b.adc.push_back(21), b.inputs = {20, 21};
        b.draws = 0.019, b.second.amps = 0.05;
        all.push_back(b);
    }
    {
        Board b;
        b.is = Is::Esp32, b.key = "esp32", b.name = "ESP32 DevKit", b.brief = "240 MHz, 3.3 V, MicroPython or C++", b.letter = "ESP";
        b.about    = "Quick, with many analog inputs (12 bits, not quite straight: below 0.1 V they read 0) and two real analog outputs, D25 and D26. The pins work with 3.3 V. VP, VN, D34 and D35 can only be inputs, without pull-ups. "
                     "It has Wi-Fi: with a Wi-Fi router on the sheet it can serve web pages and talk to other boards.";
        b.language = Language::MicroPython, b.both = true, b.starter = kEspBlink, b.other = kArduinoBlink, b.room = 2000000;
        column(b, "EN VP=36 VN=39 D34=34 D35=35 D32=32 D33=33 D25/DAC=25 D26/DAC=26 D27=27 D14=14 D12=12 D13=13 GND VIN", -8, -7, 0, 0);
        column(b, "D23/MOSI=23 D22/SCL=22 TX0=1 RX0=3 D21/SDA=21 D19/MISO=19 D18/SCK=18 D5/CS=5 TX2=17 RX2=16 D4=4 D2=2 D15=15 GND 3V3", 8, -7, 0, 0);
        for (HeaderPin& p : b.pins)
            if (p.name == "VIN") p.foot = Foot::Five;  // (it lies behind the diode of the USB socket)
        b.led = 2, b.usbOut = 1, b.adc = {36, 39, 34, 35, 32, 33, 25, 26, 27, 14, 12, 13, 4, 2, 15}, b.dac = {25, 26}, b.inputs = {34, 35, 36, 39};
        b.rises = 1.9, b.falls = 1.4, b.ohms = 20.0, b.pull = 45e3, b.pinAmps = 0.020, b.pinMost = 0.040, b.allAmps = 1.200;
        b.usbAmps = 0.5, b.usbVolts = 4.7, b.draws = 0.06, b.asleep = 0.009, b.brown = 2.43, b.most5 = 12.5;
        b.second = {3.3, 0.8, 0.05, 0.0, 1.15, false};
        b.hertz  = 1000.0;
        b.pace   = {6e-7, 8e-7, 6e-5, 32, 16, 12, 3.3, 0.0};
        b.pace.heap = 160e3, b.pace.figure = 1e-7;
        b.radio.maker = 0x246F28, b.radio.voice = {1.2e6, 1.2e-3, 5744, 1.8, 3.0, true, 6, 16, 0.05}, b.radio.hears = 0.05, b.radio.sends = 0.13;
        all.push_back(b);
        // The same chip on a small board with a connector for a camera, 4 MB of memory more, and a white LED that is bright enough for pictures.
        b.is = Is::EspCam, b.key = "esp32cam", b.name = "ESP32-CAM", b.brief = "ESP32 with a connector for a camera", b.letter = "ESP";
        b.about = "An ESP32 with 4 MB of memory more and a connector for a small camera (OV2640), which programs use with esp_camera.h or MicroPython's camera module. GPIO 4 also switches its white flash light, GPIO 33 the red "
                  "LED on its back (it lights when the pin is low). While the camera runs, IO0 carries its clock; IO16 belongs to the memory. The real one has no USB socket: here it sits on its programmer board, which has one.";
        b.starter = kCamBlink, b.other = kCamSketch, b.room = 32000000;  // (most of it on its memory card)
        b.pins.clear();
        column(b, "5V GND IO12=12 IO13=13 IO15=15 IO14=14 IO2=2 IO4=4", -8, -4, 0, 0);
        column(b, "3V3 IO16=16 IO0=0 GND VCC U0R/RX=3 U0T/TX=1 GND", 8, -4, 0, 0);
        column(b, "CAM", 0, 5, 0, 0);
        for (HeaderPin& p : b.pins)
            if (p.name == "VCC") p.foot = Foot::Three;  // (a bridge of solder on the board chooses: 3.3 V, as it is sold)
        b.inside = {33}, b.led = 33, b.sinks = true, b.flash = 4, b.flashAmps = 0.13, b.adc = {12, 13, 14, 15, 2, 4, 0}, b.dac = {}, b.inputs = {};
        b.draws = 0.08, b.asleep = 0.006, b.pace.extra = 4192123.0, b.pace.heap = 4.1e6;
        all.push_back(b);
    }
    return all;
}

bool has(const std::vector<int>& v, int g) { return std::find(v.begin(), v.end(), g) != v.end(); }

// ---- What stays when the circuit around it is changed: the program and what it has set -------------------------------------------
struct Line {  // a GPIO
    PinLook::Mode mode = PinLook::Free;
    PinHost::Pull pull = PinHost::None;
    bool          high = false;                             // what it drives now
    double        hertz = 0.0, duty = 0.0, from = 0.0, due = kNever;  // PWM: where its periods begin, its next edge
    bool          set   = false;                            // 'from' is given: else a pulse begins when they are switched on
    double        share = 0.0;                              // DAC
    bool          asked = false;                            // its voltage was looked at
    std::shared_ptr<std::deque<double>> wave;               // the edges that are to come
    bool          state = false;                            // what the input sees
    bool          dead  = false;
    double        hurt  = 0.0;                              // how far it is from dying: 1
    bool          held  = false;                            // the board's own hardware pulls it down, whatever the program does with it (Target)
    // What the circuit feels of it. (A new duty cycle is nothing yet: only the next edge is.)
    std::pair<int, double> drives() const {
        if (dead) return {0, 0.0};
        if (held) return {1, 0.0};
        switch (mode) {
            case PinLook::Output: case PinLook::Pwm: case PinLook::Wave: return {high ? 2 : 1, 0.0};
            case PinLook::Analog: return {3, share};
            case PinLook::Drain: if (!high) return {1, 0.0}; break;
            default: break;
        }
        return {pull == PinHost::Up ? 4 : pull == PinHost::Down ? 5 : 0, 0.0};
    }
};

// The receiver of a serial port: it looks at the wire in the middle of each bit.
struct Ear : public Listener {
    Listening   how;
    Inbox       in;
    double      upTo = 0.0, start = 0.0;  // it has listened up to here; the byte that is coming in began there
    int         bit = -1, byte = 0, ones = 0;
    bool        high = true;             // the wire, when it last looked
    Hub*        hub = nullptr;
    bool        on  = false;
    std::string words;                   // what has come in since it was last listed
    double      since = 0.0, last = 0.0;
    bool        broken = false;
    bool ready() const override { return on && how.gpio >= 0; }
    void hears(int b, double t) override {
        if (words.empty()) since = t;
        words += static_cast<char>(b), last = t, broken = broken || (b & 0x100) != 0;
        if (in.got.size() >= how.room) return void(in.lost = true);
        in.got.push_back({t, b & 0xff, (b & 0x100) != 0});
    }
    // Listens on up to 'end', or 'next': until one more byte is complete.
    template <class Falls, class Level>
    void follow(double end, bool next, Falls falls, Level level) {
        const int stop = 1 + how.bits + (how.parity ? 1 : 0);
        while (upTo < end) {
            if (bit < 0) {
                // (The step may have been calculated once more since it last looked, and the wire falls a little earlier now.)
                const double t = high && !level(upTo) ? upTo : falls(upTo, end);
                if (t > end) return void((high = level(end), upTo = end));
                bit = 0, byte = 0, ones = 0, start = t;
            }
            const double t = start + (bit + 0.5) / how.baud;
            if (t > end) return void(upTo = end);
            upTo = std::max(upTo, t), high = level(upTo);
            if (bit == 0 && high) {  // only a spike
                bit = -1;
                continue;
            }
            if (bit >= 1 && bit < stop && high) ++ones, byte |= bit <= how.bits ? 1 << (bit - 1) : 0;
            if (bit++ < stop) continue;
            const int b = byte | (high && (how.parity == 0 || ones % 2 == how.parity % 2) ? 0 : 0x100);
            bit = -1;
            hears(b, t);
            if (hub) hub->note(this, t, b);
            if (next) return;
        }
    }
    // A line, or what came without a pause, is one entry in the list of what was said.
    bool heard(double now, Spoken& s) {
        if (words.empty() || (words.back() != '\n' && words.size() < 48 && now < last + 2e-3 + 20.0 / how.baud)) return false;
        s = {since, 'U', how.gpio, static_cast<int>(how.baud + 0.5), true, broken ? 2 : 0, std::move(words)};
        words.clear(), broken = false;
        return true;
    }
    void quiet() {
        how.gpio = -1, bit = -1, in = Inbox(), words.clear(), broken = false;
    }
};

// The wires of a text display at a board's pins. Its chip looks at the others whenever E goes down, and at no other time, and
// nobody else is there to see what they do meanwhile. So once it has understood exactly what a program puts out, with every wire up
// and down, the edges that follow stay on the board: the chip hears what lay at its pins each time that E went down, and when, and
// the wires catch up with the program every 20 ms. After a second, after every change of the circuit, and as long as a probe looks
// at one of the wires, the edges are real ones again.
struct Panel {
    enum { kRs = 8, kE = 9, kRw = 10, kWires = 11 };
    static constexpr double kTrust = 1.0, kBlock = 0.02;  // s
    struct Stroke {  // of E
        double   at;
        unsigned levels;  // of D0 to D7 and RS
    };
    Listener* who = nullptr;
    int       wire[kWires] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};  // the GPIO at each: -1 none
    unsigned  used = 0;                   // which of D0 to D7 and RS hang at a GPIO
    unsigned  now  = 0;                   // the levels that the program has put out last
    unsigned  up = 0, down = 0, beside = 0;  // those that have been understood so far; and what the chip sees at the wires that are not used
    double    until = -1.0;               // s: so long that holds
    int       hub   = 0, block = 0;
    bool      hides = false;              // the edges stay here just now
    std::vector<Stroke> sent, kept;       // over the wires, but it is not yet known how they were understood; and not over the wires
    bool high(int w) const { return (now >> w & 1) != 0; }
};

// The board's own hardware for being called over I²C (PinHost::attends): the logic behind SDA and SCL of a chip such as an Uno's, in what
// its data sheet calls the slave modes. It acknowledges by itself, at once, and whenever it has something to report it holds SCL down
// until the program has answered. How it counts: each byte is eight bits that are read while SCL is up, and a ninth with which the
// receiver acknowledges; who puts a bit on SDA does so after SCL has gone down.
struct Target {
    static constexpr double kHolds = 3e-7;    // s from SCL's fall until SDA follows: everybody shall have noticed that first (UM10204, table 10)
    static constexpr double kSettles = 2.5e-7;  // s that a bit lies on SDA before SCL is let go (the same table)
    int    sda = -1, scl = -1;                // the GPIOs; -1: it is off
    int    address = 0, mask = 0;             // its own, and the bits of that which do not count
    bool   general = false;                   // what is sent to everybody, to address 0, is meant for it too
    bool   acks    = true;                    // it acknowledges its address, and the next byte
    bool   clock = true, data = true;         // the wires as it last saw them
    enum { Idle, Address, Takes, Gives } state = Idle;
    int    count = 0, byte = 0, out = 0xff;   // the bits of this byte so far, what they are, and the byte that goes out
    bool   reads = false, all = false;        // it is read from; it was called as everybody
    bool   meant = false;                     // it has been called, and that is not over
    bool   acked = false, more = false, last = false;  // it has acknowledged this byte; the other side has; no byte comes after this one
    bool   pulls = false, down = false;       // SDA: what it wants, and what it does (that follows a moment later)
    bool   holds = false;                     // SCL is held down
    double turns = kNever;                    // when SDA follows
    bool   waits = false;                     // what has happened waits for the program
    bool   gone  = false;                     // the program has begun anew since: what waits is no longer meant for it
    PinHost::Called news;
    int    as = 0;                            // the address that it was called with
    double begun = 0.0, since = -1.0;         // when that was, this time and the last time
    std::string said;                         // what has come or gone since
    double heldAt = 0.0, longest = 0.0;       // since when SCL is held down; the longest time that it ever was
    int    notes = 0;                         // PinHost::Remark
};

class Brain : public PinHost {
public:
    explicit Brain(const Board& b) : board(b) {
        for (int g = 0; g < 64; ++g) lines[g].pull = usual(g), lead[g] = -1;
    }
    const Board& board;
    Program      program;
    ScriptError  bad;          // a mistake that keeps it from starting
    bool         good = false;
    bool         waits = false;  // it is still to be translated: ready() does it
    std::string  text;
    Files        files;         // what else lies on the computer
    bool         chip     = false;  // machine code is to run, not the text; on a Raspberry Pi: it is to run outside the lab
    std::shared_ptr<Disk> disk = std::make_shared<Disk>();
    Outdoors*    doors    = nullptr;
    int          part     = 0;      // whose it is
    bool         asks     = false;  // somebody has to allow it first
    Language     language = Language::Python;
    double       rate     = 0.0;
    Line         lines[64];
    Line         meant[64];    // what the program wants of those that are held (Origin::frozen)
    int          foot[64];     // the terminal of a GPIO that something is connected to, or -1
    int          ground = 0, rail = 0;  // the terminals of the ground and of the logic's supply
    int          aref = -1;             // that of AREF, if something is connected to it
    View         view;         // what can be looked at now; x0 == nullptr: nothing
    struct Act {
        double at;
        int    gpio;           // -1: only that the step ends here
        Line   line;
    };
    std::vector<Act> acts;     // what the program has done, but the circuit has not heard of
    struct Due {
        double                at;
        std::function<void()> what;
    };
    std::vector<Due> dues;     // what happens by itself, in the order of time
    std::deque<Spoken> said;   // over buses
    Ear              ears[4];  // serial ports
    Hub*             meets = nullptr;
    double           looks[64]  = {};
    char             lonely[64] = {};
    std::vector<Listener*> there[64], give[64];  // (at give their answers come in)
    struct Hurry {
        double seconds = 0.0, fine = 0.0, at = 0.0, ends = 0.0;
    };
    Hurry            hurry[64];       // the last bytes that have gone by without their edges
    Panel            panel;
    Target           targets[2];      // where others call it over I²C
    double           past = 0.0;      // s: so far the circuit has got
    int              lead[64];        // which of its wires a GPIO is, or -1
    std::vector<std::array<int, 11>> shows_;  // what the program takes for the wires of text displays
    std::vector<CardUse>             cards_;  // and for those of memory cards
    bool             always = false;  // every edge over a bus is to be a real one
    bool             prompt = false;  // a Raspberry Pi that waits at the prompt of its terminal instead of starting its program
    int              screenWide = 80, screenHigh = 24;  // the columns and lines of its console, as whoever draws it has said
    bool             anew   = false;  // the program wants the computer to start again
    std::vector<Camera*> cameras;     // at its connectors
    std::string      kinds;           // which ones they were when there were any
    bool             asked = false;   // the program has looked for them
    double           films  = 0.0;    // A: that they need now
    double           wants  = 1.0;    // the share of its usual current that the processor needs
    bool             asleep = false;  // deeply: the program is over, and begins anew as soon as something wakes it
    Slumber          slumber;
    Air*             around = nullptr;  // the network, if it has a radio
    const Air::Station* known = nullptr;  // as whom it is known there
    int              sending = 0;     // its radio is
    bool             ended = false;   // the network has been told that the program is over

    // A program is translated only when its board gets power, or when somebody asks for it: whenever a circuit is
    // changed, its boards are made anew, and most of these take over the program that is running.
    void read(const std::string& words, Language l, double instruction) {
        text = words, language = l, rate = instruction;
        restart();
    }
    void restart() { waits = true, good = asks = asked = false, bad = {}; }
    void ready() {
        if (!waits) return;
        waits            = false;
        Pace pace        = board.pace;
        pace.instruction = rate, pace.prompt = prompt;
        pace.screenWide = screenWide, pace.screenHigh = screenHigh;
        pace.board       = board.is == Is::Nano ? "NANO" : isEsp(board.is) ? "ESP32" : isPico(board.is) ? "PICO" : board.is == Is::Pi5 ? "PI5" : board.is == Is::Pi4 ? "PI4" : board.is == Is::PiZero ? "PIZERO" : "UNO";
        if (language == Language::Arduino && board.language != Language::Arduino) pace.instruction *= 0.05, pace.pin *= 0.2, pace.pwmBits = 8, pace.adcBits = isEsp(board.is) ? 12 : 10;  // (C++ is quicker)
        if (chip && board.fixed > 0.0) {
            bad  = {0, "its program is to run in a real Python, and that only the lab itself can start"};
            good = doors && doors->may(text, files, bad.text), asks = doors && !good && bad.text.empty();
            if (good) program.set(makeOutside(text, files, *this, pace, board.real, *doors, part));
        } else if (!chip || looksLikeHex(text)) good = program.load(text, language, *this, pace, bad, files, disk);
        else if (const std::string* code = codeOf(board.is, text, files)) good = program.load(*code, language, *this, pace, bad);
        else good = false, bad = {0, "it has no machine code yet: a compiler has to translate its sketch first"};
        if (good) bad = {};
        if (good || !chip) asks = false;
    }
    void quiet() {  // the pins as they are without a program
        if (panel.hides) catchUp(kNever);
        acts.clear(), dues.clear(), said.clear(), shows_.clear(), cards_.clear(), anew = asleep = false, films = 0.0, wants = 1.0;
        for (Ear& e : ears) e.quiet();
        for (Target& t : targets) t = Target();
        for (int g = 0; g < 64; ++g) {
            if (origin().frozen >> g & 1) continue;
            Line fresh;
            fresh.pull = usual(g), fresh.dead = lines[g].dead, fresh.hurt = lines[g].hurt, fresh.state = lines[g].state;
            lines[g] = fresh;
        }
    }
    void put(const Line& to, int g, double t) {
        Line&       l    = lines[g];
        const bool  same = l.mode == PinLook::Pwm && to.mode == PinLook::Pwm && l.hertz == to.hertz;
        const Line  was  = l;
        l                = to;
        l.state = was.state, l.dead = was.dead, l.hurt = was.hurt, l.held = was.held;
        if (l.mode == PinLook::Wave) {
            if (was.mode == PinLook::Wave) l.high = was.high;
            return beat(l, t);
        }
        if (l.mode != PinLook::Pwm) return;
        if (!l.set) l.from = same ? was.from : t;  // a new share of the time does not begin a new period
        beat(l, t);
    }
    static void beat(Line& l, double t) {  // is it high now, and when does it change?
        if (l.mode == PinLook::Wave) {
            for (; !l.wave->empty() && l.wave->front() <= t; l.wave->pop_front()) l.high = !l.high;
            l.due = l.wave->empty() ? kNever : l.wave->front();
            return;
        }
        if (l.duty <= 0.0 || l.duty >= 1.0) {
            l.high = l.duty >= 1.0, l.due = kNever;
            return;
        }
        const double n = std::floor((t - l.from) * l.hertz + 1e-7), falls = l.from + (n + l.duty) / l.hertz;
        l.high         = t < falls - 1e-7 * l.duty / l.hertz;
        l.due          = l.high ? falls : l.from + (n + 1.0) / l.hertz;
    }

    // ---- What the program sees and does
    bool exists(int g) const override { return g >= 0 && g < 64 && (board.pinOf(g) >= 0 || has(board.inside, g)); }
    static bool beyond(int g) { return g < 0 || g > 63; }  // (the libraries ask before they use a pin; if one does not, nothing happens)
    int  named(const std::string& s) const override {
        if (s == "LED") return board.led;
        for (const char* k : {"GPIO", "BCM", "GP", "BOARD", "J8:", "D"}) {
            const size_t n = std::strlen(k);
            if (s.compare(0, n, k) != 0 || s.size() == n || s.find_first_not_of("0123456789", n) != std::string::npos) continue;
            const int number = std::atoi(s.c_str() + n), g = k[0] == 'B' && k[1] == 'O' ? physical(number) : k[0] == 'J' ? physical(number) : number;
            return exists(g) ? g : -1;
        }
        for (const HeaderPin& p : board.pins)
            if (p.gpio >= 0 && (p.name == s || p.also == s)) return p.gpio;
        return -1;
    }
    int physical(int pin) const override {
        for (const HeaderPin& p : board.pins)
            if (p.number == pin && pin > 0) return p.gpio;
        return -1;
    }
    bool   canOutput(int g) const override { return !has(board.inputs, g); }
    bool   canPwm(int g) const override { return canOutput(g) && (board.pwm.empty() || has(board.pwm, g)); }
    bool   canAdc(int g) const override { return has(board.adc, g); }
    bool   canDac(int g) const override { return has(board.dac, g); }
    double ownHertz(int g) const override { return board.logic > 4.0 && (g == 5 || g == 6) ? 980.0 : board.hertz; }
    bool   input(int g, Pull pull, double at) override {
        if (beyond(g)) return false;
        Line l = latest(g);
        if (l.mode == PinLook::Input && l.pull == pull) return false;
        l      = Line();
        l.mode = PinLook::Input, l.pull = has(board.inputs, g) ? None : pull;
        return act(g, l, at);
    }
    bool output(int g, bool high, double at) override {
        if (beyond(g)) return false;
        const int w = lead[g];
        if (w >= 0 && panel.hides && panel.high(w) == high) return false;
        Line l = latest(g);
        if ((w < 0 || !panel.hides) && l.mode == PinLook::Output && l.high == high) return false;
        l      = Line();
        l.mode = PinLook::Output, l.high = high;
        if (w < 0) return act(g, l, at);
        const int block = panel.block;
        return keeps(w, high, at) ? panel.block != block : act(g, l, at);
    }
    bool pwm(int g, double hertz, double duty, double at) override {
        if (beyond(g)) return false;
        Line l = latest(g);
        if (l.mode == PinLook::Pwm && l.hertz == hertz && l.duty == duty) return false;
        l      = Line();
        l.mode = PinLook::Pwm, l.hertz = std::clamp(hertz, 1e-3, 1e8), l.duty = std::clamp(duty, 0.0, 1.0);
        return act(g, l, at);
    }
    bool pulses(int g, double hertz, double duty, double rises, double at) override {
        if (beyond(g)) return false;
        Line l;
        l.mode = PinLook::Pwm, l.hertz = std::clamp(hertz, 1e-3, 1e8), l.duty = std::clamp(duty, 0.0, 1.0), l.from = rises, l.set = true;
        return act(g, l, at);
    }
    bool analog(int g, double level, double at) override {
        if (beyond(g)) return false;
        Line l = latest(g);
        if (l.mode == PinLook::Analog && l.share == level) return false;
        l      = Line();
        l.mode = PinLook::Analog, l.share = std::clamp(level, 0.0, 1.0);
        return act(g, l, at);
    }
    bool pulsed(int g, double& duty) const override {
        if (beyond(g) || !exists(g)) return false;
        const Line l = latest(g);
        return l.mode == PinLook::Pwm && (duty = l.duty, true);
    }
    bool setAs(int g, int& mode, Pull& pull, bool& high) const override {
        if (beyond(g) || !exists(g)) return false;
        const Line l = latest(g);
        mode = static_cast<int>(l.mode), pull = l.pull, high = l.high;
        return true;
    }
    bool release(int g, double at) override {
        if (beyond(g)) return false;
        Line l = latest(g);
        if (l.mode == PinLook::Free) return false;
        return act(g, Line(), at);  // (RPi.GPIO and gpiozero switch the pull off as well, whatever it was at the start)
    }
    bool drain(int g, bool low, Pull pull, double at) override {
        if (beyond(g)) return false;
        Line l = latest(g);
        if (l.mode == PinLook::Drain && l.high == !low && l.pull == pull) return false;
        l      = Line();
        l.mode = PinLook::Drain, l.high = !low, l.pull = pull;
        return act(g, l, at);
    }
    bool wave(int g, bool first, const std::vector<double>& edges, double at) override {
        if (beyond(g)) return false;
        Line l = latest(g);
        if (l.mode != PinLook::Wave) l = Line(), l.mode = PinLook::Wave, l.high = first, l.wave = std::make_shared<std::deque<double>>();
        l.wave->insert(l.wave->end(), edges.begin(), edges.end());
        return act(g, l, at);
    }
    void later(double at, double now, std::function<void()> what) override {
        expect(at, std::move(what));
        acts.push_back({now, -1, Line()});
    }
    void when(double at, std::function<void()> what) override {
        expect(at, std::move(what));
        queue({at, -1, Line()});
    }
    // ---- Being called over I²C
    bool attends(int port, int sda, int scl, int address, int mask, bool general, Pull pull, double at) override {
        if (port < 0 || port > 1 || (address >= 0 && (beyond(sda) || beyond(scl) || sda == scl))) return false;
        for (int g : {sda, scl})  // (a pin that somebody drives like this already is left as it is)
            if (address >= 0 && latest(g).mode != PinLook::Drain) drain(g, false, pull, at);
        targets[port].gone = true;
        when(at, [this, port, sda, scl, address, mask, general] {
            Target&      t = targets[port];
            const Target old = t;
            for (int g : {t.sda, t.scl})
                if (g >= 0) lines[g].held = false;
            t = Target();
            t.news.number = old.news.number;  // (the reports go on being counted: a new one is told from an old one by that)
            if (address < 0) return;
            t.sda = sda, t.scl = scl, t.address = address & 0x7f, t.mask = mask & 0x7f, t.general = general;
            t.clock = wireUp(scl), t.data = wireUp(sda);
            if (old.sda == sda && old.scl == scl) t.since = old.since, t.longest = old.longest, t.notes = old.notes;
        });
        return true;
    }
    const Called* called(int port) const override {
        return port >= 0 && port < 2 && targets[port].waits && !targets[port].gone ? &targets[port].news : nullptr;
    }
    bool answers(int port, bool acks, int byte, double at) override {
        if (port < 0 || port > 1) return false;
        when(at, [this, port, acks, byte, at] {
            Target& t = targets[port];
            if (t.sda < 0) return;
            t.acks = acks;
            if (byte < 0 || !std::exchange(t.waits, false)) return;
            if (t.meant && t.state == Target::Gives && t.count == 0) {
                // The next byte that is read from it: its first bit lies on SDA at once, and SCL is let go a moment later.
                t.out = byte & 0xff, t.last = !acks, t.pulls = (t.out & 0x80) == 0;
                lines[t.sda].held = t.down = t.pulls;
                if (t.said.size() < 4000) t.said += static_cast<char>(t.out);
                if (t.holds) expect(at + Target::kSettles, [this, port, at] { lets(targets[port], at + Target::kSettles); });
            } else {
                lets(t, at);
            }
        });
        return true;
    }
    // Another computer is on both of its wires. (Chips that are only ever called, and nothing else on the wires: nobody has to listen.)
    bool reached(const Target& t) const { return t.sda >= 0 && foot[t.sda] >= 0 && foot[t.scl] >= 0 && !lonely[t.sda] && !lonely[t.scl]; }
    bool callable() const override {
        return std::any_of(std::begin(targets), std::end(targets), [this](const Target& t) { return reached(t); });
    }
    // What a pin of it sees: the wire; a pin that nothing is connected to is up.
    bool wireUp(int g) const { return foot[g] < 0 || lines[g].state; }
    void lets(Target& t, double at) {
        if (t.scl < 0 || t.waits) return;
        if (t.holds) t.longest = std::max(t.longest, at - t.heldAt);
        lines[t.scl].held = t.holds = false;
    }
    void remarks(int port, int what) override {
        if (port >= 0 && port < 2 && targets[port].sda >= 0) targets[port].notes |= what;
    }
    // The two wires as they are now; true: it does something else with SCL than before.
    bool hears(int port, bool clock, bool data, double at) {
        Target&    t        = targets[port];
        const bool wasClock = t.clock, wasData = t.data, held = t.holds;
        t.clock = clock, t.data = data;
        const auto tell = [&](int status, int byte) { t.news = {at, status, byte, t.news.number + 1}, t.waits = true; };
        const auto over = [&](int end) {  // it is let go: what was said goes into the list
            const size_t size = t.said.size();
            spoke({t.begun, 'I', t.sda, t.as, t.reads, end, std::move(t.said), size, nullptr, true});
            t.said.clear(), t.meant = false;
        };
        if (clock && wasClock) {  // SDA moves while SCL is up: a START, or a STOP
            if (data == wasData) return false;
            if (t.meant && t.state == Target::Takes) tell(0xa0, data ? 1 : 0);
            if (t.meant) over(0);
            t.state = data ? Target::Idle : Target::Address, t.count = t.byte = 0, t.pulls = false;
        } else if (clock) {       // SCL rises: a bit counts
            if (t.state == Target::Address || t.state == Target::Takes) t.byte = t.count < 8 ? t.byte << 1 | (data ? 1 : 0) : t.byte;
            else if (t.state == Target::Gives && t.count == 8) t.more = !data;
            if (t.state != Target::Idle) ++t.count;
        } else if (wasClock) {    // it falls: the next bit may be put out
            if (t.state == Target::Address && t.count == 8) {
                t.as = t.byte >> 1, t.reads = (t.byte & 1) != 0, t.all = t.general && t.as == 0 && !t.reads;
                // (A chip that sleeps lightly hears nothing: the clocks of an ESP32 and of a Pico stand still then.)
                if (t.acks && wants > 0.0 && (t.all || ((t.as ^ t.address) & ~t.mask & 0x7f) == 0)) t.pulls = true;
                else t.state = Target::Idle, t.count = 0;
            } else if (t.state == Target::Address && t.count == 9) {
                t.state = t.reads ? Target::Gives : Target::Takes, t.meant = true, t.pulls = false, t.count = t.byte = 0;
                t.begun = t.since = at, t.said.clear();
                tell(t.reads ? 0xa8 : t.all ? 0x70 : 0x60, 0);
            } else if (t.state == Target::Takes && t.count == 8) {
                t.acked = t.pulls = t.acks;
            } else if (t.state == Target::Takes && t.count == 9) {
                tell((t.all ? 0x90 : 0x80) | (t.acked ? 0 : 8), t.byte);
                if (t.acked && t.said.size() < 4000) t.said += static_cast<char>(t.byte);
                if (!t.acked) over(2), t.state = Target::Idle;
                t.pulls = false, t.count = t.byte = 0;
            } else if (t.state == Target::Gives && t.count == 9) {
                tell(!t.more ? 0xc0 : t.last ? 0xc8 : 0xb8, 0);
                if (!t.more || t.last) over(0), t.state = Target::Idle;
                t.count = 0;
            } else if (t.state == Target::Gives) {
                t.pulls = t.count < 8 && (t.out >> (7 - t.count) & 1) == 0;
            }
        }
        if (t.waits && !clock) {
            if (!t.holds) t.heldAt = at;
            lines[t.scl].held = t.holds = true;
        }
        if (t.pulls != t.down && t.turns >= kNever) {
            t.turns = at + Target::kHolds;
            expect(t.turns, [this, port] {
                Target& x = targets[port];
                x.turns   = kNever;
                if (x.sda >= 0) lines[x.sda].held = x.down = x.pulls;
            });
        }
        return t.holds != held;
    }
    double soonest(int port) const override {
        const Ear& e = ears[port & 3];
        if (!e.ready() || beyond(e.how.gpio) || foot[e.how.gpio] < 0) return kNever;
        return (e.bit < 0 ? e.upTo : e.start) + (e.how.bits + (e.how.parity ? 1 : 0) + 1.5) / e.how.baud;
    }
    double supply(double at) override { return view.x0 ? view.at(rail, at) - view.at(ground, at) : board.logic; }
    double reference(double at) override { return view.x0 && aref >= 0 ? view.at(aref, at) - view.at(ground, at) : supply(at); }
    void reboot(double at) override {
        later(at, at, [this] { anew = true; });
    }
    void slumbers(double at, const Slumber& s) override {
        later(at, at, [this, s] {
            quiet(), asleep = true, slumber = s;
            for (int g = 0; g < 64; ++g)
                if ((s.up | s.down) & ~origin().frozen & 1ull << g) lines[g].pull = s.up >> g & 1 ? Up : Down;
            if (s.until < kNever) expect(s.until, [this] { wake(4, 0); });
        });
    }
    void needs(double share, double at) override {
        later(at, at, [this, share] { wants = share; });
    }
    void freeze(int g, bool on, double at) override {
        if (beyond(g)) return;
        if (panel.hides) shows(at);
        later(at, at, [this, g, on, at] {
            if (on) origin().frozen |= 1ull << g, meant[g] = lines[g];
            else if (origin().frozen >> g & 1) origin().frozen &= ~(1ull << g), put(meant[g], g, at);
        });
    }
    void wake(int what, std::uint64_t which) { anew = true, asleep = false, origin().cause = 8, origin().woke = what, origin().pins = which; }
    // Does a pin wake it? high: what is at a GPIO now
    template <class High>
    void feels(High high) {
        if (slumber.pin >= 0 && high(slumber.pin) == slumber.high) return wake(2, 1ull << slumber.pin);
        std::uint64_t is = 0;
        for (int g = 0; g < 64; ++g)
            if (slumber.several >> g & 1 && high(g)) is |= 1ull << g;
        if (slumber.several && (slumber.any ? is != 0 : is == 0)) wake(3, slumber.any ? is : slumber.several);
    }
    Air*    air() override { return around; }
    int     station() const override { return part; }
    bool    arrives(double t) override { return around && around->soonest() <= t && around->next(part, t); }
    bool    surely(double t) override { return !around || around->reach(part, t); }
    double  waves() const { return !known || !known->tunes ? 0.0 : board.radio.hears + (sending > 0 ? board.radio.sends : 0.0); }  // A
    // Its program is over, and with it all that it had to say to others; all: the computer is off or begins anew, and its radio with it.
    void    hush(double t, bool all) {
        sending = 0, ended = true;
        if (around) around->quiet(part, t, all);
    }
    void    begins(double t, bool all) {
        hush(t, all), ended = false;
        if (around) around->power(part, t);
    }
    Camera* camera(int which) override { return asked = true, which >= 0 && which < static_cast<int>(cameras.size()) ? cameras[static_cast<size_t>(which)] : nullptr; }
    void    streams(double amps, double at) override {
        later(at, at, [this, amps] { films = amps; });
    }
    Hub* hub() override { return meets; }
    bool wired(int g) const override { return g >= 0 && g < 64 && foot[g] >= 0; }
    void spoke(Spoken what) override {
        if (what.bus != 'I' && !beyond(what.pin) && foot[what.pin] < 0) {  // nobody hears it
            if (what.bus == 'U' && what.pin == board.usbOut) return;          // (but what a program prints is not worth a line)
            what.end = 1;
        }
        what.size = what.bytes.size();
        if (what.bytes.size() > 64) what.bytes.resize(64);
        if (what.bus != 'I')
            for (const Listener* l : at(what.pin))
                if (!what.who && (what.bus != 'S' || (l->speaks() == 'S' && l->chosen()))) what.who = l;
        auto after = said.end();
        while (after != said.begin() && std::prev(after)->at > what.at) --after;
        said.insert(after, std::move(what));
        if (said.size() > 500) said.pop_front();
    }
    void displays(const std::array<int, 11>& wires) override {
        if (std::find(shows_.begin(), shows_.end(), wires) == shows_.end() && shows_.size() < 16) shows_.push_back(wires);
    }
    void cards(const CardUse& u) override {
        for (CardUse& k : cards_) {
            if (k.clock != u.clock || k.out != u.out || k.in != u.in || k.chip != u.chip) continue;
            if (std::exchange(k.state, u.state) != u.state) k.since = u.since;
            if (!u.name.empty()) k.name = u.name;
            return;
        }
        if (cards_.size() < 16) cards_.push_back(u);
    }
    const std::vector<Listener*>& at(int g) const override { return beyond(g) ? there[0] : there[g]; }
    const std::vector<Listener*>& from(int g) const override { return beyond(g) ? give[0] : give[g]; }
    // (With 3000 bytes across a scope's picture nobody can tell one from the next.)
    static constexpr double kEnough = 3000.0;  // so many of them on the scope are too many to be seen
    bool quick(int g, double seconds) const override { return !always && !beyond(g) && (foot[g] < 0 || (lonely[g] && (looks[g] <= 0.0 || looks[g] > kEnough * seconds))); }
    void hurries(int g, double seconds, double fine, double at, double ends) override {
        if (!beyond(g)) hurry[g] = {seconds, fine, at, ends};
    }
    void hearken(int port, const Listening& how, double at) override {
        Ear& e = ears[port & 3];
        e.how = how, e.how.baud = std::clamp(how.baud, 50.0, 5e6), e.bit = -1, e.upTo = at, e.high = true;
    }
    double listen(int port, double to, bool next) override {
        Ear&      e = ears[port & 3];
        const int g = e.how.gpio;
        if (!e.ready() || beyond(g) || foot[g] < 0) return to;  // (nothing can come in)
        const double end = std::min(to, seen());
        if (end > e.upTo) e.follow(end, next, [&](double from, double by) { return edge(g, false, from, by); }, [&](double t) { return level(g, t); });
        if (Spoken s; e.heard(e.upTo, s)) spoke(std::move(s));
        return std::min(to, e.upTo);
    }
    Inbox* heard(int port) override { return &ears[port & 3].in; }
    double seen() const override { return !view.x0 ? -kNever : acts.empty() ? view.t1 : std::min(view.t1, acts.front().at); }
    bool   level(int g, double at) override {
        if (beyond(g)) return false;
        if (foot[g] < 0) return alone(lines[g], at);
        if (panel.hides && lead[g] >= 0) return panel.high(lead[g]);
        const bool s = lines[g].state, half = turns(g, s, view.t0, view.tm) <= at ? !s : s;
        return turns(g, half, view.tm, view.t1) <= at ? !half : half;  // (so that it agrees with edge() to the last bit)
    }
    double volts(int g, double at) override {
        if (g >= 0 && g < 64) lines[g].asked = true;
        return beyond(g) ? 0.0 : foot[g] >= 0 ? across(g, at) : alone(lines[g], at) ? board.logic : 0.0;
    }
    double share(int g, double at) override {
        if (beyond(g)) return 0.0;
        if (foot[g] < 0) return alone(lines[g], at) ? 1.0 : 0.0;
        const double all = std::max(0.5, view.at(rail, at) - view.at(ground, at)), v = across(g, at);
        if (isEsp(board.is)) return std::clamp((v - 0.1) / (0.965 * all - 0.1), 0.0, 1.0);  // blind at both ends
        return std::clamp(v / all, 0.0, 1.0);
    }
    double edge(int g, bool rising, double from, double to) override {
        if (beyond(g) || foot[g] < 0 || !view.x0) return kNever;
        bool   s = lines[g].state;
        double a = view.t0;
        for (double b : {view.tm, view.t1}) {
            const double t = turns(g, s, a, b);
            if (t < kNever) {
                s = !s;
                if (s == rising && t >= from && t <= to) return t;
            }
            a = b;
        }
        return kNever;
    }
    // When the state of a pin changes between two moments of the step in view, or kNever.
    double turns(int g, bool s, double a, double b) const {
        const double va = across(g, a), vb = across(g, b);
        if (follow(s, vb) == s) return kNever;
        return std::fabs(vb - va) < 1e-12 ? a : std::clamp(a + (b - a) * ((s ? board.falls : board.rises) - va) / (vb - va), a, b);
    }
    bool follow(bool s, double v) const { return s ? v >= board.falls : v > board.rises; }

    // ---- The wires of a text display
    // Who hangs at which pin now. True: the pins had to catch up with the program.
    bool faces(const std::vector<int>& leads) {
        const bool late = panel.hides;
        if (late) catchUp(-1.0);
        Panel p;
        p.kept = std::move(panel.kept), p.beside = panel.beside, p.block = panel.block;
        for (int g = 0; g < 64; ++g) {
            const int k = board.pinOf(g), w = k >= 0 && static_cast<size_t>(k) < leads.size() && there[g].size() == 1 ? leads[static_cast<size_t>(k)] : -1;
            lead[g]     = -1;
            if (w < 0 || p.wire[w] >= 0 || (p.who && p.who != there[g].front())) continue;
            p.who = there[g].front(), p.wire[w] = g, lead[g] = w;
            if (w <= Panel::kRs) p.used |= 1u << w;
            if (const Line l = latest(g); l.mode == PinLook::Output && l.high) p.now |= 1u << w;
        }
        panel = std::move(p);
        tells();
        return late;
    }
    // What its chip has to know of what stayed here.
    void tells() {
        for (const Panel::Stroke& s : panel.kept)
            if (panel.who) panel.who->hears(static_cast<int>(s.levels | panel.beside), s.at);
        panel.kept.clear();
    }
    // The pins take on the levels that they have for the program: between two steps, when nothing is under way any more. 't' is
    // when: at kNever they are to change anyway, and below 0 the chip will be told later.
    void catchUp(double t) {
        panel.hides = false;
        for (int w = 0; w < Panel::kWires; ++w)
            if (const int g = panel.wire[w]; g >= 0 && t < kNever) lines[g].high = panel.high(w);
        if (t >= 0.0) tells();
    }
    // The same while the program goes on: then it is an act like any other.
    void shows(double at) {
        panel.hides = false;
        for (int w = 0; w < Panel::kWires; ++w) {
            const int g = panel.wire[w];
            if (g < 0) continue;
            Line l = latest(g);
            if (l.high != panel.high(w)) l.high = !l.high, queue({at, g, l});
        }
        later(at, at, [this] { tells(); });
    }
    // Nobody would see an edge at its wires, and it understands them all.
    bool sure(double at) {
        const Panel& p = panel;
        if (!p.who || always || !meets || meets->id != p.hub || at > p.until || (p.up & p.down) != p.used || p.high(Panel::kRw) || !meets->here(p.who) || !p.who->ready()) return false;
        for (int g : p.wire)
            if (g >= 0 && (!lonely[g] || looks[g] > 0.0 || lines[g].dead || (origin().frozen >> g & 1) || latest(g).mode != PinLook::Output)) return false;
        return true;
    }
    // Has it understood what has gone over the wires?
    void learns() {
        Panel&       p    = panel;
        const double by   = past - 1e-6;  // (what has only just happened is still on its way)
        size_t       ripe = 0;
        while (ripe < p.sent.size() && p.sent[ripe].at < by) ++ripe;
        if (ripe == 0 || !meets) return;
        if (p.hub != meets->id) p.hub = meets->id, p.up = p.down = 0;
        const double after = ripe < p.sent.size() ? p.sent[ripe].at : kNever;
        const auto   first = p.sent.begin();
        size_t       k     = ripe;
        bool         same  = true;
        for (auto n = meets->notes.rbegin(); same && n != meets->notes.rend() && n->at >= first->at; ++n) {
            if (n->who != p.who || n->at >= after) continue;
            const unsigned levels = static_cast<unsigned>(n->byte);
            same = k > 0 && ((levels ^ p.sent[--k].levels) & p.used) == 0 && (!(p.up | p.down) || (levels & ~p.used) == p.beside);
            if (same) p.up |= levels & p.used, p.down |= ~levels & p.used, p.beside = levels & ~p.used;
        }
        if (same && k == 0) p.until = past + Panel::kTrust;
        else p.up = p.down = 0, p.until = -1.0;
        p.sent.erase(first, first + static_cast<std::ptrdiff_t>(ripe));
    }
    // An edge at one of its wires. True: the circuit need not know of it.
    bool keeps(int w, bool high, double at) {
        Panel&     p   = panel;
        const bool was = p.high(Panel::kE);
        if (!p.sent.empty()) learns();
        if (was) {  // (a pulse of E ends as it has begun)
        } else if (p.hides && !sure(at)) {
            shows(at);
        } else if (!p.hides && sure(at)) {
            p.hides = true;
            later(at + Panel::kBlock, at, [this, at, n = ++p.block] {
                if (panel.hides && panel.block == n) catchUp(at + Panel::kBlock);
            });
        }
        p.now = high ? p.now | 1u << w : p.now & ~(1u << w);
        if (w == Panel::kE && was && !high) (p.hides ? p.kept : p.sent).push_back({at, p.now & p.used});
        return p.hides;
    }

    void expect(double at, std::function<void()> what) {
        auto after = dues.begin();
        while (after != dues.end() && after->at <= at) ++after;
        dues.insert(after, {at, std::move(what)});
    }

private:
    Pull usual(int g) const { return g <= board.pullsUp ? Up : g <= board.pullsDown ? Down : None; }
    Line latest(int g) const {
        for (size_t i = acts.size(); i-- > 0;)
            if (acts[i].gpio == g) return acts[i].line;
        return lines[g];
    }
    bool act(int g, const Line& l, double at) {
        if (panel.hides && lead[g] >= 0) shows(at);
        if (foot[g] < 0 && g != board.led && g != board.flash) return put(l, g, at), false;  // nothing is connected: nobody else has to know
        queue({at, g, l});
        return true;
    }
    void queue(Act a) {
        auto after = acts.end();
        while (after != acts.begin() && std::prev(after)->at > a.at) --after;
        acts.insert(after, std::move(a));
    }
    bool alone(const Line& l, double t) const {  // a pin that nothing is connected to
        if (l.mode == PinLook::Pwm) {
            Line now = l;
            beat(now, t);
            return now.high;
        }
        if (l.mode == PinLook::Wave) {
            Line now = l;
            now.wave = std::make_shared<std::deque<double>>(*l.wave);
            beat(now, t);
            return now.high;
        }
        if (l.held) return false;
        return l.mode == PinLook::Output ? l.high : l.mode == PinLook::Drain ? l.high && l.pull == Up : l.mode == PinLook::Analog ? l.share * board.logic > board.rises : l.pull == Up;
    }
    double across(int g, double at) const { return view.at(foot[g], at) - view.at(ground, at); }
};

// ---- The device -----------------------------------------------------------------------------------------------------------------------
class Mini : public Computer {
public:
    explicit Mini(const Part& p) : b_(boardOf(p.is)), brain_(std::make_shared<Brain>(b_)), used_(b_.pins.size(), 1) { curved = true; }

    void set(const Part& p) override {
        usb_   = p.get("usb") > 0.5 ? p.get("volts") : 0.0;
        draws_ = p.get("draws"), ohms_ = p.get("ohms"), boot_ = p.get("boot");
        brain_->always = every_ = p.get("buses") > 0.5;
        const Language l    = languageOf(p);
        const double   rate = 1.0 / p.get("rate");
        const bool     chip = runsCode(p) || runsOutside(p), prompt = p.get("prompt") > 0.5;
        if (p.text == brain_->text && l == brain_->language && rate == brain_->rate && brain_->rate > 0.0 && chip == brain_->chip && prompt == brain_->prompt && p.files == brain_->files) return;
        // What was put there again is newer than what a program made of it.
        for (const auto& [name, bytes] : p.files.all())
            if (const std::string* const was = brain_->files.find(name); !was || *was != *bytes) brain_->disk->written.erase(name), brain_->disk->gone.erase(name);
        brain_->disk->room = b_.room;
        brain_->files      = p.files, brain_->chip = chip, brain_->prompt = prompt;
        brain_->read(p.text, l, rate);
        brain_->quiet();
        fresh_ = true;
    }
    int  side(int pin) const override { return used_[static_cast<size_t>(pin)] && b_.pins[static_cast<size_t>(pin)].foot != Foot::Camera ? 0 : pin + 1; }  // (a pin without a wire is joined to nothing)
    void wired(const std::vector<char>& which) override {
        used_ = which;
        used_.resize(b_.pins.size(), 0);
    }
    bool anchors() const override {
        for (size_t k = 0; k < b_.pins.size(); ++k)
            if (used_[k] && b_.pins[k].foot == Foot::Ground) return false;
        return true;
    }
    void anchor(bool here) override { anchored_ = here; }
    int     unknowns() const override { return 4; }  // the voltages of its ground, its input, its 5 V and its 3.3 V rail
    Unknown unknown(int) const override { return {1e-5, true}; }
    void    plan(Plan& p) override {
        G = pins, In = pins + 1, Five = pins + 2, Three = pins + 3;
        const int rails[4] = {G, In, Five, Three};
        logic_             = b_.logic > 4.0 ? Five : Three;
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j) s_[i][j] = p.slot(rails[i], rails[j]);
        feet_.clear();
        std::fill(brain_->foot, brain_->foot + 64, -1);
        brain_->ground = G, brain_->rail = logic_, brain_->aref = -1;
        for (int k = 0; k < pins; ++k) {
            const HeaderPin& h = b_.pins[static_cast<size_t>(k)];
            if (!used_[static_cast<size_t>(k)] || h.foot == Foot::Camera) continue;
            if (h.foot == Foot::Reference) brain_->aref = k;
            Leg              f;
            f.pin = k, f.gpio = h.gpio, f.foot = h.foot;
            switch (h.foot) {
                case Foot::Ground: f.up = p.pair(k, G); break;
                case Foot::Five: case Foot::Enable: f.up = p.pair(k, Five); break;
                case Foot::Three: f.up = p.pair(k, Three); break;
                case Foot::Input: f.up = p.pair(k, In); break;
                default: f.up = p.pair(k, logic_), f.down = p.pair(k, G);
            }
            if (h.gpio >= 0) brain_->foot[h.gpio] = k;
            feet_.push_back(f);
        }
    }
    void rest(double* x) const override {
        const double five = usb_, three = usb_ > 0.0 ? b_.second.volts : 0.0, logic = b_.logic > 4.0 ? five : three;
        for (int k = 0; k < pins; ++k) {
            const HeaderPin& h = b_.pins[static_cast<size_t>(k)];
            x[k] = h.foot == Foot::Five || h.foot == Foot::Enable ? five : h.foot == Foot::Three ? three : h.foot == Foot::Reset || h.foot == Foot::Reference || h.foot == Foot::Rail ? logic : 0.0;
            if (h.gpio >= 0 && brain_->lines[h.gpio].pull == PinHost::Up) x[k] = logic;
        }
        x[pins] = 0.0, x[pins + 1] = isPico(b_.is) ? five : 0.0, x[pins + 2] = five, x[pins + 3] = three;
    }

    void load(Load& c) override {
        // The board floats, but for what little leaks through its power supply, and for that supply's capacitor to earth.
        const double earth = usb_ > 0.0 ? 1e-9 : 1e-10, leak = anchored_ ? 1.0 : 1e-9;
        c.f[G] += leak * c.v(G), c.g[s_[0][0]] += leak;
        c.q[G] += earth * c.v(G), c.c[s_[0][0]] += earth;
        const bool pico = isPico(b_.is);
        // USB: 5 V behind the cable's resistance; no current flows back into it, and no more than it can give.
        const int socket = pico ? 1 : 2;
        if (usb_ > 0.0) regulated(c, {usb_ * c.source, b_.usbAmps, b_.usbOhms, 0.0, 0.0, false}, -1, socket);
        c.ohmic(quad(1, 0), In, G, pico ? 1e-6 : 1e-3);
        if (pico) {  // the Schottky diode from VBUS to VSYS
            double       g;
            const double i = 4.0 * 0.03 * bend((c.v(In, Five) - 0.3) / 0.03, g);
            c.current(In, Five, i), c.slope(quad(1, 2), 4.0 * g);
        } else if (b_.first.volts > 0.0) {
            regulated(c, b_.first, 1, 2);
        }
        if (enabled_) regulated(c, b_.second, 2, 3);
        double g;
        for (int r : {2, 3}) {
            // What it needs itself: an Uno from 5 V, a Raspberry Pi most of it from 5 V, the others from 3.3 V.
            const double some = b_.logic > 4.0 ? (r == 2 ? 1.0 : 0.0) : b_.fixed > 0.0 ? (r == 2 ? 0.75 : 0.3) : r == 2 ? 0.0 : 1.0, own = some * (brain_->asleep ? std::min(b_.asleep, draws_) : draws_ - (1.0 - brain_->wants) * std::max(0.0, draws_ - b_.asleep)) + (r == 3 ? brain_->films + brain_->waves() + flash() * b_.flashAmps : 0.0);
            c.current(G + r, G, own * level(c.v(G + r, G) / 1.5, g)), c.slope(quad(r, 0), own * g / 1.5);
            const double farads = r == 2 ? (b_.fixed > 0.0 ? 2.2e-4 : 4.7e-5) : 2.2e-5;
            c.charge(G + r, G, farads * c.v(G + r, G)), c.capacity(quad(r, 0), farads);
            const double back = clamp(c.v(G, G + r), 5.0, g);  // the wrong way round it is a diode
            c.current(G, G + r, back), c.slope(quad(r, 0), g);
        }
        for (const Leg& f : feet_) {
            const int k = f.pin;
            switch (f.foot) {
                case Foot::Ground: c.ohmic(f.up, k, G, 50.0); continue;
                case Foot::Five: c.ohmic(f.up, k, Five, 50.0); continue;
                case Foot::Three: c.ohmic(f.up, k, Three, 50.0); continue;
                case Foot::Input: c.ohmic(f.up, k, In, 50.0); continue;
                case Foot::Enable: c.ohmic(f.up, k, Five, 1e-5); continue;
                case Foot::Rail: c.ohmic(f.up, k, logic_, 50.0); continue;
                case Foot::Reference: c.ohmic(f.up, k, logic_, 0.005); continue;
                case Foot::Reset: c.ohmic(f.up, k, logic_, 1e-4); break;
                default: break;
            }
            c.ohmic(f.down, k, G, 1e-9);
            c.charge(k, G, 5e-12 * c.v(k, G)), c.capacity(f.down, 5e-12);
            if (f.gpio < 0) continue;
            const Line& l = brain_->lines[f.gpio];
            if (l.dead) continue;
            if (const double above = clamp(c.v(k, logic_), 0.1, g); g > 0.0) c.current(k, logic_, above), c.slope(f.up, g);
            if (const double below = clamp(c.v(G, k), 0.1, g); g > 0.0) c.current(G, k, below), c.slope(f.down, g);
            if (b_.fixed > 0.0 && (f.gpio == 2 || f.gpio == 3)) c.ohmic(f.up, k, logic_, 1.0 / b_.fixed);
            if (f.gpio == b_.usbIn) c.ohmic(f.up, k, logic_, 1e-3);
            const bool sinks = l.held || (l.mode == PinLook::Drain && !l.high), up = l.high && !sinks;
            switch (sinks ? PinLook::Output : l.mode) {
                case PinLook::Output: case PinLook::Pwm: case PinLook::Wave: {
                    // A transistor: a resistance as long as the current is small; more than its size allows does not flow.
                    const double most = 3.5 * b_.pinMost, r = ohms_;
                    const int    to = up ? logic_ : G;
                    double       st;
                    const double i = most * level(c.v(k, to) / (r * most), st);
                    c.current(k, to, i), c.slope(up ? f.up : f.down, st / r);
                    break;
                }
                case PinLook::Analog: {
                    const double i = (c.v(k, G) - l.share * c.v(logic_, G)) / 100.0, a = l.share / 100.0;
                    c.current(k, G, i), c.slope(f.down, 0.01);
                    // (that it follows the supply)
                    c.g[f.up.ad] -= a, c.g[f.down.ad] += a;
                    c.g[s_[0][logic_ - G]] += a, c.g[s_[0][0]] -= a;
                    break;
                }
                default:
                    if (l.pull == PinHost::Up) c.ohmic(f.up, k, logic_, 1.0 / b_.pull);
                    if (l.pull == PinHost::Down) c.ohmic(f.down, k, G, 1.0 / b_.pull);
            }
        }
    }

    // ---- Its life
    double nextBreak(double) const override {
        double t = kNever;
        for (const Leg& f : feet_)
            if (f.gpio >= 0) t = std::min(t, brain_->lines[f.gpio].due);
        return brain_->dues.empty() ? t : std::min(t, brain_->dues.front().at);
    }
    double longestStep() const override { return on_ && brain_->around ? brain_->around->longest() : kNever; }
    double slack() const override { return 1e-8; }
    double crossing(const View& v) override {
        double t = v.passes(logic_, G, on_ ? b_.brown : b_.brown + 0.15, !on_), reset = held_ ? v.t0 : kNever;
        for (const Leg& f : feet_) {
            if (f.foot == Foot::Enable) t = std::min(t, v.passes(f.pin, G, enabled_ ? 0.9 : 1.5, !enabled_));
            if (f.foot != Foot::Reset) continue;
            // (A Nano has two such pins: each of them holds it, and only both let it go.)
            reset = held_ ? std::max(reset, v.passes(f.pin, G, 1.5, true)) : std::min(reset, v.passes(f.pin, G, 0.9, false));
        }
        // Where others call it over I²C it must not miss an edge.
        for (const Target& p : brain_->targets) {
            if (!on_ || !brain_->reached(p)) continue;
            for (int g : {p.scl, p.sda})
                if (const int k = brain_->foot[g]; k >= 0) t = std::min(t, v.passes(k, G, brain_->lines[g].state ? b_.falls : b_.rises, !brain_->lines[g].state));
        }
        return std::min(t, reset);
    }
    bool accept(const View& v, const double* amps) override {
        Brain&     m    = *brain_;
        bool       jump = false;
        const auto dt   = v.t1 - v.t0;
        m.past          = v.t1;
        // What the program did up to now, and the edges of the PWM signals.
        jumped      = 0;
        size_t done = 0;
        for (; done < m.acts.size() && m.acts[done].at <= v.t1 + 1e-12; ++done) {
            const int g = m.acts[done].gpio;
            if (g < 0) continue;
            const auto was = m.lines[g].drives();
            if (m.origin().frozen >> g & 1) {
                m.meant[g] = m.acts[done].line;
                continue;
            }
            m.put(m.acts[done].line, g, v.t1);
            if (m.foot[g] >= 0 && m.lines[g].drives() != was) jump = true, jumped = 2 * g + 1 + m.lines[g].high;
        }
        m.acts.erase(m.acts.begin(), m.acts.begin() + static_cast<std::ptrdiff_t>(done));
        const double near = std::max(1e-13, 1e-15 * v.t1);
        while (!m.dues.empty() && m.dues.front().at <= v.t1 + near) {
            const std::function<void()> what = std::move(m.dues.front().what);
            m.dues.erase(m.dues.begin());
            what(), jump = true;
        }
        m.view = v;
        for (int k = 0; k < 4; ++k) m.listen(k, v.t1, false);
        m.view = View{};
        if (m.asleep) {
            if (m.around && !m.ended) m.hush(v.t1, true);
            m.feels([&](int g) { return m.foot[g] >= 0 ? v.v(m.foot[g], G) > (m.lines[g].state ? b_.falls : b_.rises) : m.lines[g].pull == PinHost::Up; });
        }
        if (m.anew) {
            const std::string said = m.program.printed();
            const long long   all  = m.program.printedInAll();
            m.restart(), m.ready(), m.quiet(), m.program.goesOn(said, all);
            m.begins(v.t1, true);
            m.program.start(v.t1 + boot_);
            jump = true;
        }
        for (const Leg& f : feet_) {
            if (f.gpio < 0) continue;
            Line& l = m.lines[f.gpio];
            if (l.due <= v.t1 + near) Brain::beat(l, v.t1 + near), jump = true, jumped = 2 * f.gpio + 1 + l.high;
        }
        for (Camera* c : m.cameras) c->flash = flash();
        // The supply and the reset pin.
        const double logic = v.v(logic_, G), five = v.v(Five, G);
        bool         held = false, enabled = true;
        double       usb = 0.0, sum = 0.0;
        for (const Leg& f : feet_) {
            if (f.foot == Foot::Reset) held = held || v.v(f.pin, G) < (held_ ? 1.5 : 0.9);
            if (f.foot == Foot::Enable) enabled = v.v(f.pin, G) > (enabled_ ? 0.9 : 1.5);
        }
        if (enabled != enabled_) enabled_ = enabled, jump = true;
        if (usb_ > 0.0) usb = given(v.v(isPico(b_.is) ? In : Five, G)) * usb_;
        const bool power = !burnt && logic > (on_ ? b_.brown : b_.brown + 0.15);
        if (on_ && (!power || (held && !held_))) {
            if (!power) ++fell_;
            if (!power) m.program.keeps();
            if (power) m.origin() = {};
            else m.origin().cause = 9, m.origin().woke = 0, m.origin().frozen = 0;
            m.quiet(), m.hush(v.t1, true);
            jump = true;
        }
        if (!power && m.origin().cause == 9 && logic < 1.0) m.origin() = {};  // (the memory that stays in a sleep forgets, too)
        if (power && !held && (!on_ || held_ || fresh_)) {
            const bool        weak = !fresh_ && m.origin().cause == 9;  // (who watches its serial port has seen what it printed before)
            const std::string said = weak ? m.program.printed() : std::string();
            const long long   all  = weak ? m.program.printedInAll() : 0;
            if (!fresh_) m.restart();
            m.ready();
            if (weak) m.program.goesOn(said, all);
            m.begins(v.t1, !on_ || held_ || b_.fixed <= 0.0);  // (a Raspberry Pi stays in its network while its programs come and go)
            m.program.start(v.t1 + boot_);
            fresh_ = false;
        }
        if (power && !on_) lowest_ = five;
        on_ = power, held_ = held;
        for (Ear& e : m.ears) e.on = on_;
        if (on_) lowest_ = std::min(lowest_, five);
        // What the inputs see, and how the pins fare.
        for (const Leg& f : feet_) {
            const double volts = v.v(f.pin, G), i = amps[f.pin];
            sum += v.v(f.pin) * i;
            if (f.gpio < 0) continue;
            Line& l = m.lines[f.gpio];
            l.state = m.follow(m.follow(l.state, v.xm[v.row[f.pin]] - v.xm[v.row[G]]), volts);
            if (l.dead) continue;
            // Above twice its limit it lives a second or so, and shorter the more flows; the protection diodes take less.
            const bool   forced = volts > logic + 0.4 || volts < -0.4;
            const double limit = forced ? 0.02 : 2.0 * b_.pinMost, x = std::fabs(i) / limit;
            l.hurt = std::clamp(l.hurt + dt * (x > 1.0 ? x * x / (forced ? 0.05 : 1.0) : -0.2), 0.0, 1.0);
            if (l.hurt < 1.0) continue;
            l.dead = true, jump = true;
            const std::string& name = b_.pins[static_cast<size_t>(f.pin)].name;
            fault = forced ? "The pin " + name + " is destroyed: " + showValue(volts, "V", 2) + " drove " + showValue(std::fabs(i), "A", 2) + " through its protection diode. Its pins work with " + showValue(b_.logic, "V", 2) + "."
                           : "The pin " + name + " is destroyed: " + showValue(std::fabs(i), "A", 2) + " flowed through it; " + showValue(b_.pinAmps, "A", 2) + " is what it may carry.";
        }
        heat_ = usb + sum;
        // Its hardware for being called over I²C looks at the two wires.
        for (int k = 0; k < 2 && on_; ++k) {
            Target& p = m.targets[k];
            if (!m.reached(p)) continue;
            const bool clock = m.wireUp(p.scl), data = m.wireUp(p.sda);
            if (clock == p.clock && data == p.data) continue;
            // (Should both have changed at once: SDA must not seem to move while SCL is up.)
            if (clock != p.clock && data != p.data) jump = m.hears(k, false, clock ? data : p.data, v.t1) || jump;
            jump = m.hears(k, clock, data, v.t1) || jump;
        }
        // A supply that is too high: a little too much takes 20 ms, twice what it survives a quarter of that.
        const double three = v.v(Three, G), over = std::max(five / b_.most5, three / b_.most3);
        strain_ = over > 1.0 ? strain_ + dt / 0.02 * over * over : std::max(0.0, strain_ - dt);
        if (strain_ > 1.0 && !burnt) {
            burn(three > b_.most3 ? "The computer is destroyed: " + showValue(three, "V", 2) + " on its 3.3 V supply." : "The computer is destroyed: " + showValue(five, "V", 3) + " on its 5 V supply.");
            m.quiet(), m.hush(v.t1, true);
            for (Line& l : m.lines) l.dead = true;
            on_ = false, jump = true;
        }
        return jump;
    }
    double heat() const override { return heat_; }
    double seen(Seen s) const override { return s == kLevel ? (on_ ? 1.0 : 0.0) : s == kGlow ? light() : 0.0; }
    double lit(int gpio, bool sinks) const {
        if (gpio < 0 || !on_) return 0.0;
        const Line&  l = brain_->lines[gpio];
        const double x = l.mode == PinLook::Pwm ? l.duty : l.mode == PinLook::Analog ? l.share : l.mode == PinLook::Output && l.high ? 1.0 : 0.0;
        return !sinks ? x : l.mode == PinLook::Pwm || l.mode == PinLook::Output || l.mode == PinLook::Analog ? 1.0 - x : 0.0;
    }
    double light() const override { return lit(b_.led, b_.sinks); }
    double flash() const override { return lit(b_.flash, false); }
    bool resumes(const Device&) const override { return true; }
    void inherit(const Device& d) override {
        const Mini& o = static_cast<const Mini&>(d);
        if (&o.b_ != &b_) return;
        const bool same = o.brain_->text == brain_->text && o.brain_->language == brain_->language && o.brain_->rate == brain_->rate && o.brain_->chip == brain_->chip && o.brain_->files == brain_->files;
        burnt = o.burnt, fault = o.fault, enabled_ = o.enabled_, fell_ = o.fell_, lowest_ = o.lowest_, strain_ = o.strain_;
        for (int g = 0; g < 64; ++g) brain_->lines[g].dead = o.brain_->lines[g].dead, brain_->lines[g].hurt = o.brain_->lines[g].hurt;
        if (!same) return;
        int foot[64];
        std::copy(brain_->foot, brain_->foot + 64, foot);
        const int ground = brain_->ground, rail = brain_->rail, aref = brain_->aref;
        Hub* const meets = brain_->meets;
        leave();
        brain_ = o.brain_;  // the program goes on
        brain_->panel.who = nullptr;  // (until somebody has looked at the wires)
        std::copy(foot, foot + 64, brain_->foot);
        brain_->ground = ground, brain_->rail = rail, brain_->aref = aref, brain_->always = every_;
        if (meets) join(*meets);
        for (const Brain::Act& a : brain_->acts)
            if (a.gpio >= 0) brain_->put(a.line, a.gpio, a.at);  // (what was under way is carried out)
        brain_->acts.clear();
        on_ = o.on_, held_ = o.held_, fresh_ = o.fresh_;
    }

    void join(Hub& hub) override {
        brain_->meets = &hub;
        for (Ear& e : brain_->ears) e.hub = &hub, hub.all.push_back(&e);
    }
    bool watched(const std::vector<double>& looks, const std::vector<char>& lonely, const std::vector<int>& leads, const std::vector<std::vector<Listener*>>& there, const std::vector<std::vector<Listener*>>& from) override {
        for (size_t k = 0; k < b_.pins.size() && k < looks.size(); ++k)
            if (const int g = b_.pins[k].gpio; g >= 0) brain_->looks[g] = looks[k], brain_->lonely[g] = lonely[k], brain_->there[g] = there[k], brain_->give[g] = from[k];
        return brain_->faces(leads);
    }

    bool sees(const std::vector<Camera*>& cameras) override {
        std::string kinds;
        for (const Camera* c : cameras) kinds += c->sensor().key, kinds += ' ';
        brain_->cameras = cameras;
        if (kinds.empty() || kinds == brain_->kinds) return false;
        brain_->kinds = kinds;
        return brain_->asked && (again(), true);
    }

    void tunes(Air& air, double t) override {
        Brain& m = *brain_;
        m.part = part, m.around = nullptr, m.known = nullptr;
        if (!b_.radio.maker) return;
        Air::Station& s = air.station(part);
        m.around = &air, m.known = &s;
        s.clock = [this] { return clock(); };
        s.wakes = [&m](double at) { m.program.stir(at); };
        s.sends = [&m](double from, double until) { m.expect(from, [&m] { ++m.sending; }), m.expect(until, [&m] { m.sending -= m.sending > 0; }); };
        if (on_ && !s.on) air.power(part, t);
    }

    // ---- The program goes on
    double run(const View& v, double until) override {
        Brain& m = *brain_;
        if (!on_ || !m.good) return kNever;
        if (!m.acts.empty() && !m.program.ahead()) return m.acts.front().at;
        m.view = v;
        m.program.run(until);
        m.view = View{};
        if (!m.ended && m.program.over()) {
            m.hush(until, false);
            for (int k = 0; k < 2; ++k)  // (and nobody is left who could answer a call)
                if (m.targets[k].sda >= 0) m.attends(k, -1, -1, -1, 0, false, PinHost::None, until);
        }
        return !m.acts.empty() ? m.acts.front().at : m.program.halts() ? m.program.clock() : kNever;
    }
    double clock() const override { return on_ && brain_->good ? brain_->program.clock() : kNever; }
    bool   waits() const override { return on_ && brain_->good && brain_->acts.empty() && brain_->program.waits(); }

    // ---- For the lab
    const Program&     program() const override { return brain_->ready(), brain_->program; }
    void               type(const std::string& line) override { brain_->ready(), brain_->program.type(line); }
    void               end() override { brain_->ready(), brain_->program.end(); }
    void               suspend() override { brain_->ready(), brain_->program.suspend(); }
    void               window(int charsAcross, int linesDown) override {  // (a program that is made later begins with this size)
        brain_->screenWide = charsAcross, brain_->screenHigh = linesDown, brain_->program.window(charsAcross, linesDown);
    }
    void               interrupt() override { brain_->ready(), brain_->program.interrupt(); }
    void               begins(double budget) override { brain_->ready(), brain_->program.begins(budget); }
    void               leads(Outdoors* doors) override {
        if (brain_->doors == doors) return;
        brain_->doors = doors, brain_->part = part;
        if (brain_->chip && b_.fixed > 0.0) brain_->restart();
    }
    void               again() override { brain_->restart(), brain_->origin() = {}, brain_->quiet(), fresh_ = true; }
    double             asleep() const override { return brain_->asleep ? brain_->slumber.until : -1.0; }
    const ScriptError& mistake() const override { return brain_->ready(), brain_->good ? brain_->program.mistake() : brain_->bad; }
    bool               translated() const override { return brain_->ready(), brain_->good; }
    bool               asks() const override { return brain_->ready(), !brain_->good && brain_->asks; }
    const Disk&        disk() const override { return *brain_->disk; }
    bool               on() const override { return on_; }
    int                restarts() const override { return fell_; }
    double             lowest() const override { return lowest_; }
    const std::deque<Spoken>& spoken() const override { return brain_->said; }
    const std::vector<std::array<int, 11>>& displays() const override { return brain_->shows_; }
    const std::vector<CardUse>& cards() const override { return brain_->cards_; }
    Attending          attending(int port) const override {
        const Target& t = brain_->targets[port & 1];
        Attending     a;
        if (t.sda < 0 || !on_) return a;
        a.address = t.address, a.mask = t.mask, a.general = t.general, a.sda = brain_->foot[t.sda], a.scl = brain_->foot[t.scl];
        a.since = t.since, a.listens = t.acks, a.held = t.longest, a.notes = t.notes, a.holds = t.holds ? t.heldAt : -1.0;
        a.rests = brain_->wants <= 0.0;
        return a;
    }
    Unseen             hidden(int pin, double now) const override {
        const int g = b_.pins[static_cast<size_t>(pin)].gpio;
        if (g < 0 || brain_->looks[g] <= 0.0 || !brain_->quick(g, brain_->hurry[g].fine) || now <= brain_->hurry[g].at - 1.0 || now >= brain_->hurry[g].at + 3.0) return {};
        return {brain_->hurry[g].seconds, Brain::kEnough * brain_->hurry[g].fine};
    }
    double             blind(int pin, double now) const override {
        const int g = b_.pins[static_cast<size_t>(pin)].gpio;
        if (g < 0 || brain_->looks[g] <= 0.0 || brain_->quick(g, brain_->hurry[g].fine)) return 0.0;
        return now >= brain_->hurry[g].at && now < brain_->hurry[g].ends ? brain_->hurry[g].ends - now : 0.0;
    }
    bool               listens(int gpio) const override {
        return gpio >= 0 && std::any_of(std::begin(brain_->ears), std::end(brain_->ears), [gpio](const Ear& e) { return e.how.gpio == gpio; });
    }
    PinLook            look(int pin) const override {
        PinLook          p;
        const HeaderPin& h = b_.pins[static_cast<size_t>(pin)];
        if (h.gpio < 0) return p;
        const Line& l = brain_->lines[h.gpio];
        p.mode = l.mode == PinLook::Free && l.asked ? PinLook::Input : l.mode, p.pull = l.pull, p.duty = l.duty, p.hertz = l.hertz, p.dead = l.dead;
        p.high = l.mode == PinLook::Output || l.mode == PinLook::Pwm || l.mode == PinLook::Wave ? l.high : l.mode == PinLook::Analog ? l.share > 0.5 : brain_->foot[h.gpio] >= 0 ? l.state : l.pull == PinHost::Up;
        return p;
    }

private:
    void leave() {
        if (!brain_->meets) return;
        auto& all = brain_->meets->all;
        for (const Ear& e : brain_->ears) all.erase(std::remove(all.begin(), all.end(), static_cast<const Listener*>(&e)), all.end());
    }
    struct Leg {  // a pin that something is connected to
        int  pin = 0, gpio = -1;
        Foot foot = Foot::Gpio;
        Quad up, down;
    };
    Quad quad(int i, int j) const { return {s_[i][i], s_[i][j], s_[j][i], s_[j][j]}; }
    double given(double v) const {  // A: what the USB cable carries at this voltage
        double       s1, s2;
        const double w = 2e-4 * b_.usbAmps, a = w * bend((usb_ - v) / b_.usbOhms / w, s1);
        return b_.usbAmps * level(a / b_.usbAmps, s2);
    }
    // A regulator from one rail to another (from -1: from outside); rails are counted G, In, 5 V, 3.3 V.
    void regulated(Load& c, const Regulated& r, int from, int to) {
        const int in = G + from, out = G + to, against = r.switching ? G : out;
        double    s0 = 0.0, s1, s2;
        const double most = from < 0 ? r.amps : r.amps * awake(c.v(in, against), r.from, r.full, s0);
        if (most < 1e-9 * r.amps) return;
        const double w = 2e-4 * r.amps, a = w * bend((r.volts - c.v(out, G)) / r.ohms / w, s1), t = a / most, full = level(t, s2), i = most * full;
        const double da = s2 * s1 / r.ohms, dm = (full - t * s2) * r.amps * s0;
        double       by[4] = {da, 0.0, 0.0, 0.0};  // how the current changes with each rail
        by[to] -= da;
        if (from >= 0) by[from] += dm, by[against - G] -= dm;
        c.f[out] -= i;
        for (int j = 0; j < 4; ++j) c.g[s_[to][j]] -= by[j];
        if (from < 0) {
            c.f[G] += i;
            for (int j = 0; j < 4; ++j) c.g[s_[0][j]] += by[j];
        } else if (!r.switching) {
            c.f[in] += i;
            for (int j = 0; j < 4; ++j) c.g[s_[from][j]] += by[j];
        } else {  // it turns volts into amps: what goes in is what comes out, and an eighth more
            const double vi = std::max(1.0, c.v(in, G)), k = c.v(out, G) / (0.87 * vi), ii = i * k;
            const double dOut = i / (0.87 * vi), dIn = c.v(in, G) > 1.0 ? -ii / vi : 0.0;
            double       bi[4];
            for (int j = 0; j < 4; ++j) bi[j] = by[j] * k;
            bi[to] += dOut, bi[from] += dIn, bi[0] -= dOut + dIn;
            c.f[in] += ii, c.f[G] += i - ii;
            for (int j = 0; j < 4; ++j) c.g[s_[from][j]] += bi[j], c.g[s_[0][j]] += by[j] - bi[j];
        }
    }

    const Board&           b_;
    std::shared_ptr<Brain> brain_;
    std::vector<char>      used_;
    std::vector<Leg>       feet_;
    int                    G = 0, In = 1, Five = 2, Three = 3, logic_ = 3;
    int                    s_[4][4] = {};
    double                 usb_ = 5.0, draws_ = 0.05, ohms_ = 40.0, boot_ = 0.0, heat_ = 0.0, strain_ = 0.0, lowest_ = 5.0;
    bool                   on_ = false, held_ = false, enabled_ = true, fresh_ = true, every_ = false, anchored_ = false;
    int                    fell_ = 0;
};

}  // namespace

int Board::pinOf(int gpio) const {
    for (size_t i = 0; i < pins.size(); ++i)
        if (pins[i].gpio == gpio && gpio >= 0) return static_cast<int>(i);
    return -1;
}
int Board::pinNamed(const std::string& s) const {
    for (size_t i = 0; i < pins.size(); ++i)
        if (pins[i].name == s) return static_cast<int>(i);
    return -1;
}

const std::vector<Board>& boards() {
    static const std::vector<Board> all = makeBoards();
    return all;
}
const Board& boardOf(Is is) { return boards()[static_cast<size_t>(static_cast<int>(is) - static_cast<int>(Is::Pi5))]; }
bool         hasRadio(Is is) { return isBoard(is) && boardOf(is).radio.maker != 0; }
int          placeInNetwork(const Part& p) {
    const std::string letter = p.kind().letter;
    if (!hasRadio(p.is) || p.name.compare(0, letter.size(), letter) != 0 || p.name.size() > letter.size() + 2) return 0;
    int n = 0;
    for (size_t k = letter.size(); k < p.name.size(); ++k) n = p.name[k] >= '0' && p.name[k] <= '9' ? 10 * n + (p.name[k] - '0') : 100;
    return n < 1 || n > 19 ? 0 : (isPico(p.is) ? 120 : isEsp(p.is) ? 140 : 100) + n;
}

const char* const kCodeFile = "machine code";
bool              runsOutside(const Part& p) { return (p.is == Is::Pi5 || p.is == Is::Pi4 || p.is == Is::PiZero) && p.get("chip") > 0.5; }
bool              runsCode(const Part& p) { return (p.is == Is::Uno || p.is == Is::Nano) && p.get("chip") > 0.5; }
bool              isSource(const std::string& name) {
    const size_t dot = name.rfind('.');
    if (dot == std::string::npos || dot == 0 || name.size() > 80) return false;
    for (char c : name)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.')) return false;
    for (const char* e : {".h", ".hpp", ".c", ".cpp", ".ino"})
        if (name.compare(dot, std::string::npos, e) == 0) return true;
    return false;
}
std::string codeHead(Is board, const std::string& sketch, const Files& files) {
    std::uint64_t h    = 14695981039346656037ull;
    const auto    take = [&h](const std::string& s) {
        for (char c : s) h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
        h = (h ^ 256u) * 1099511628211ull;
    };
    take(sketch);
    for (const auto& [name, bytes] : files.all())
        if (isSource(name)) take(name), take(*bytes);
    char b[60];
    std::snprintf(b, sizeof b, ";of %s %08x%08x\n", boardOf(board).key, static_cast<unsigned>(h >> 32), static_cast<unsigned>(h & 0xffffffffu));
    return b;
}
const std::string* codeOf(Is board, const std::string& sketch, const Files& files) {
    const std::string *code = files.find(kCodeFile), head = codeHead(board, sketch, files);
    return code && code->compare(0, head.size(), head) == 0 ? code : nullptr;
}
bool lacksCode(const Part& p) { return runsCode(p) && !looksLikeHex(p.text) && !codeOf(p.is, p.text, p.files); }
bool sameProgram(const std::string& a, const Files& with, const std::string& b, const Files& and_) {
    if (a != b) return false;
    Files x = with, y = and_;
    x.erase(kCodeFile), y.erase(kCodeFile);
    return x == y;
}

Language languageOf(const Part& p) {
    const Board& b = boardOf(p.is);
    return b.both && p.get("language") > 0.5 ? Language::Arduino : b.language;
}

Kind boardKind(const Board& b) {
    Kind k;
    k.is = b.is, k.key = b.key, k.name = b.name, k.brief = b.brief, k.letter = b.letter, k.group = gComputer, k.about = b.about;
    int top = 0, bottom = 0;
    for (const HeaderPin& p : b.pins) {
        k.pins.push_back({p.name.c_str(), p.x, p.y});
        if (p.foot != Foot::Camera) top = std::min(top, p.y), bottom = std::max(bottom, p.y);
    }
    k.x0 = -b.half, k.x1 = b.half, k.y0 = static_cast<float>(top) - 1.5f, k.y1 = static_cast<float>(bottom) + 1.0f;
    k.fields = {{"usb", "Power", "", 0.0, 1.0, 1.0, sChoice, true, "Where it gets its power from. Without the cable it needs a supply at its 5 V, VIN or VSYS pin.", "Only from the circuit|USB cable"}};
    if (b.both) k.fields.push_back({"language", "Language", "", 0.0, 1.0, 0.0, sChoice, true, "What its program is written in.", "MicroPython|Arduino C++"});
    if (b.is == Is::Uno || b.is == Is::Nano)
        k.fields.push_back({"chip", "Its sketch is", "", 0.0, 1.0, 0.0, sChoice, true, "The lab can read the sketch itself: that starts at once, and it knows the usual libraries. Or the Arduino IDE\xe2\x80\x99s own compiler makes machine code of it, which the simulated ATmega328P carries out, instruction by instruction: that is what a real board does, with every library that you have installed.", "Interpreted|Machine code"});
    if (b.fixed > 0.0)
        k.fields.push_back({"chip", "Its program runs in", "", 0.0, 1.0, 0.0, sChoice, true, "The lab has a Python of its own: it starts at once, knows the usual modules for sensors and displays, and takes every instruction together with the circuit. Or the program runs in the real Python of your computer, with every package that is installed there (NumPy, OpenCV, PyTorch ...); its pins, buses and sensors are still those of this circuit. What it computes counts as long as this Raspberry Pi would need for it, estimated from the speed of your processor.", "Lab\xe2\x80\x99s Python|Real Python"});
    if (b.fixed > 0.0)
        k.fields.push_back({"prompt", "It starts with", "", 0.0, 1.0, 0.0, sChoice, true, "A Raspberry Pi runs Linux. Usually the lab starts your program at once, as if you had typed python3 main.py, and the "
                            "terminal is yours when it has ended or when you stop it. Or it starts nothing: you get the prompt, start the program yourself, also in the background with an & behind it, "
                            "or let the system start it, as a service or with cron.", "Its program|The prompt"});
    k.fields.push_back({"volts", "USB voltage", "V", 3.0, 6.0, b.usbVolts, sLinear, false, "What arrives at the board, without a load."});
    k.fields.push_back({"draws", "Needs for itself", "A", 1e-3, 3.0, b.draws, sLog, false, "Without anything connected to its pins."});
    k.fields.push_back({"ohms", "Resistance of an output", kOhm, 5.0, 500.0, b.ohms, sLog, false, "Of the transistor that joins the pin to its supply or to ground."});
    k.fields.push_back({"boot", "Time to start", "s", 1e-3, 60.0, 0.0, sLogZero, false, "From power to the first line of the program. A real Raspberry Pi takes about 20 s."});
    k.fields.push_back({"buses", "Buses", "", 0.0, 1.0, 0.0, sChoice, false, "I\xc2\xb2" "C, SPI, serial ports and the wires of text displays are simulated edge by edge. Quick: once a conversation has gone over the wires that way, and both sides have understood each other, what follows is handed over in one go: it takes just as long, but your computer has far less to do. While a probe looks closely at a wire, every edge is a real one anyway.", "Quick|Edge by edge"});
    if (b.radio.maker) k.fields.push_back({"metres", "Distance to the router", "m", 0.1, 1000.0, 3.0, sLog, false, "The farther it is away the weaker is the Wi-Fi: beyond 100 m it gets slow, and beyond 250 m it is gone."});
    k.fields.push_back({"rate", "Instructions per second", "", 1e5, 5e7, 1.0 / b.pace.instruction, sLog, false, "How quickly the program runs. More of them need more of your computer's time."});
    return k;
}

std::unique_ptr<Device> makeBoard(const Part& p) {
    auto d = std::make_unique<Mini>(p);
    d->set(p);
    return d;
}

}  // namespace ckt
