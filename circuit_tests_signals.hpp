// =============================================================================
//  circuit_tests_signals.hpp  -  checks of the other ways that computers talk: serial
//                                ports, SPI, light strips, one wire; and of the
//                                displays and modules that hang there
// =============================================================================
//  A part of circuit_tests.cpp, whose helpers it uses. What goes over the wires is
//  read back from their voltages by decoders that know nothing of the simulator;
//  their times are held against the makers' data sheets. What a display shows is
//  read from its picture.
// =============================================================================
#pragma once

#include "circuit/font.hpp"
#include "circuit/modules.hpp"

namespace {

// ---- A computer with one of the new parts: every pin is led to by a label ---------------------------------------------------------------
// The labels: CLK, MOSI, MISO, CS, DC, RES for SPI; D, S and K are single wires (lights, a sensor, a clock); TXD and RXD the serial port.
enum Family { kPi, kPico, kUno, kEsp };
BusRig rigOf(Family f, const std::string& program, bool cpp = false) {
    static const char* const kPins[4][10] = {{"GPIO11", "GPIO10", "GPIO9", "GPIO8", "GPIO24", "GPIO25", "GPIO18", "GPIO4", "GPIO5", "GPIO14"},
                                             {"GP18", "GP19", "GP16", "GP17", "GP20", "GP21", "GP15", "GP22", "GP14", "GP8"},
                                             {"13", "~11", "12", "~10", "8", "~9", "~6", "2", "7", "~3"},
                                             {"D18", "D23", "D19", "D5", "D4", "D2", "D15", "D27", "D26", "TX2"}};
    static const char* const kNames[10] = {"CLK", "MOSI", "MISO", "CS", "DC", "RES", "D", "S", "K", "TXD"};
    static const Is          kBoards[4] = {Is::Pi4, Is::Pico, Is::Uno, Is::Esp32};
    BusRig                   r(kBoards[f], program, cpp);
    for (int k = 0; k < 10; ++k) r.join(std::string("PC1.") + kPins[f][k], kNames[k]);
    return r.join(f == kPi ? "PC1.GPIO15" : f == kPico ? "PC1.GP9" : f == kUno ? "PC1.4" : "PC1.RX2", "RXD");
}
BusRig& kit(BusRig& r, Is is, const char* name, Draft::Values values = {}, const char* supply = "") {
    const std::string n = std::string(name) + ".";
    const bool        lights = is == Is::Strip || is == Is::Ring || is == Is::Square, rows = is == Is::Matrix || is == Is::Banner || is == Is::Digits8;
    r.part(is, name, values).join(n + "VCC", *supply ? supply : lights || rows ? "V5" : "VDD").join(n + "GND", "GND");
    if (lights) return r.join(n + "DIN", "D");
    if (rows) return r.join(n + "DIN", "MOSI").join(n + "CLK", "CLK").join(n + "CS", "CS");
    if (is == Is::Digits4) return r.join(n + "DIO", "S").join(n + "CLK", "K");
    if (is == Is::Damp) return r.join(n + "DATA", "S");
    if (is == Is::Dallas) return r.join(n + "DQ", "S");
    if (is == Is::Gps) return r.join(n + "TX", "RXD").join(n + "RX", "TXD");
    return r.join(n + "SCK", "CLK").join(n + "MOSI", "MOSI").join(n + "CS", "CS").join(n + "DC", "DC").join(n + "RES", "RES").join(n + "BL", "VDD");
}

// ---- The voltages of wires as edges -----------------------------------------------------------------------------------------------------
struct Trail {  // of one wire
    struct Edge {
        double t;
        bool   up;
    };
    bool              begins = false;  // it was high
    std::vector<Edge> edges;
    bool              at(double t) const {
        bool high = begins;
        for (const Edge& e : edges) {
            if (e.t > t) break;
            high = e.up;
        }
        return high;
    }
};
// Runs the circuit, one step after the other, and notes when the nets of these labels cross 'half'.
std::vector<Trail> trailsOf(Live& l, const std::vector<std::string>& labels, double half, double seconds) {
    std::vector<int> nets;
    for (const std::string& name : labels) {
        int found = -1;
        for (size_t i = 0; i < l.sheet().parts.size(); ++i)
            if (l.sheet().parts[i].is == Is::Label && l.sheet().parts[i].text == name) found = l.nets().pins[i][0];
        nets.push_back(found);
    }
    const Dust          swept;
    std::vector<Trail>  all(nets.size());
    std::vector<double> was;
    for (size_t k = 0; k < nets.size(); ++k) was.push_back(l.net(nets[k])), all[k].begins = was[k] > half;
    double before = l.time();
    for (const double end = before + seconds; l.time() < end && l.engine()->step(end); before = l.time())
        for (size_t k = 0; k < nets.size(); ++k) {
            const double now = l.net(nets[k]);
            if ((now > half) != (was[k] > half)) all[k].edges.push_back({before + (l.time() - before) * (half - was[k]) / (now - was[k]), now > half});
            was[k] = now;
        }
    return all;
}
// Times that a data sheet gives limits for: the shortest and the longest that was seen.
struct Limits {
    std::string bad;
    std::map<std::string, std::pair<double, double>> seen;
    void see(const char* what, double s, double least, double most) {
        auto& [low, high] = seen.insert({what, {s, s}}).first->second;
        low = std::min(low, s), high = std::max(high, s);
        if ((s < least || s > most) && bad.size() < 400) bad += say(" %s %.3f us, not %.3f to %.3f;", what, s * 1e6, least * 1e6, most * 1e6);
    }
};

// A serial port: idle high, a start bit, the bits from the lowest on, perhaps a parity bit (1 odd, 2 even), stop bits.
std::string framesOf(const Trail& w, double baud, int bits, int parity, int stop, std::string& bad, double& each) {
    std::string  r;
    const double bit = 1.0 / baud;
    double       free = -1.0, first = 0.0, last = 0.0;
    int          between = 0;
    for (const Trail::Edge& e : w.edges) {
        if (e.up || e.t < free) continue;
        int byte = 0, ones = 0;
        for (int k = 0; k < bits; ++k)
            if (w.at(e.t + (1.5 + k) * bit)) byte |= 1 << k, ++ones;
        if (w.at(e.t + 0.5 * bit)) bad += " a start bit is high;";
        if (parity && w.at(e.t + (1.5 + bits) * bit) != (ones % 2 != parity % 2)) bad += " a parity bit is wrong;";
        for (int k = 0; k < stop; ++k)
            if (!w.at(e.t + (1.5 + bits + (parity ? 1 : 0) + k) * bit)) bad += " a stop bit is low;";
        free = e.t + (0.7 + bits + (parity ? 1 : 0) + stop) * bit, r += static_cast<char>(byte);
        if (byte == 0x55 && bits == 8) {  // it has an edge at every bit: the last one, up, is the ninth
            for (const Trail::Edge& f : w.edges)
                if (f.t > e.t && f.t < e.t + 9.4 * bit) last = f.t;
            first += last - e.t, between += parity ? 0 : 9;
        }
    }
    each = between ? first / between : 0.0;
    return r;
}
void testSerialWires() {
    struct Try {
        const char* name;
        Family      family;
        bool        cpp;
        double      baud, real;  // what is asked for, and what its clock can do
        int         bits, parity, stop;
        std::string program;
    };
    const std::string text = "UU Hello\\x00\\xff\\x80\\x7f\\n", want("UU Hello\x00\xff\x80\x7f\n", 13), plain = "UU Hello\n";
    const Try all[] = {{"Raspberry Pi", kPi, false, 115200.0, 115200.0, 8, 0, 1, "import serial\ns = serial.Serial('/dev/serial0', 115200)\ns.write(b'" + text + "')\n"},
                       {"Raspberry Pi, 7 bits, even", kPi, false, 9600.0, 9600.0, 7, 2, 1, "import serial\ns = serial.Serial('/dev/serial0', 9600, serial.SEVENBITS, serial.PARITY_EVEN)\ns.write(b'UU Hello\\n')\n"},
                       {"Pico", kPico, false, 9600.0, 9600.0, 8, 0, 1, "from machine import UART, Pin\nu = UART(1, 9600, tx=Pin(8), rx=Pin(9))\nu.write(b'" + text + "')\n"},
                       {"Pico, odd, two stop bits", kPico, false, 57600.0, 57600.0, 8, 1, 2, "from machine import UART, Pin\nu = UART(1, 57600, tx=Pin(8), rx=Pin(9), parity=1, stop=2)\nu.write(b'" + text + "')\n"},
                       {"ESP32", kEsp, true, 38400.0, 38400.0, 8, 0, 1, "void setup() { Serial2.begin(38400, SERIAL_8N1, 16, 17); Serial2.write((const uint8_t*)\"UU Hello\\0\\xff\\x80\\x7f\\n\", 13); }\nvoid loop() {}\n"},
                       {"Uno, by software", kUno, false, 9600.0, 9600.0, 8, 0, 1, "#include <SoftwareSerial.h>\nSoftwareSerial s(4, 3);\nvoid setup() { s.begin(9600); s.write((const uint8_t*)\"UU Hello\\0\\xff\\x80\\x7f\\n\", 13); }\nvoid loop() {}\n"}};
    std::string bad, told;
    double      worst = 0.0;
    for (const Try& t : all) {
        BusRig r = rigOf(t.family, t.program, t.cpp);
        Live   l;
        l.window(1e-3), l.update(r.done()), l.window(1e-3);
        const double             volts = t.family == kUno ? 5.0 : 3.3;
        const std::vector<Trail> w     = trailsOf(l, {"TXD"}, 0.5 * volts, 1e-3 + 14.0 * 12.0 / t.baud);
        std::string              wrong;
        double                   each = 0.0;
        const std::string        got  = framesOf(w[0], t.baud, t.bits, t.parity, t.stop, wrong, each);
        if (got != (t.bits == 7 ? plain : want)) wrong += say(" %d bytes arrive, '%s';", static_cast<int>(got.size()), got.substr(0, 8).c_str());
        if (each > 0.0) worst = std::max(worst, std::fabs(each * t.real - 1.0));
        if (!wrong.empty()) bad += std::string(" ") + t.name + ":" + wrong;
        told += (told.empty() ? "" : ", ") + std::string(t.name);
    }
    // The Uno's own port at 115200: its divider can only do 117647, and that is what comes out of a real one, too.
    BusRig r(Is::Uno, "void setup() { Serial.begin(115200); Serial.print(\"UUUU\"); }\nvoid loop() {}\n");
    r.join("PC1.1", "OUT").part(Is::Resistor, "R1", {{"ohms", 1e5}}).join("R1.1", "OUT").join("R1.2", "GND");
    Live l;
    l.window(1e-3), l.update(r.done()), l.window(1e-3);
    std::string  wrong;
    double       each = 0.0;
    const Trail  w    = trailsOf(l, {"OUT"}, 2.5, 2e-3)[0];
    if (framesOf(w, 115200.0, 8, 0, 1, wrong, each) != "UUUU" || !wrong.empty() || std::fabs(each * 117647.0 - 1.0) > 0.003) bad += say(" Uno: %.0f bits a second;%s", 1.0 / each, wrong.c_str());
    if (worst > 0.004) bad += say(" a bit is %.2f %% off;", worst * 100.0);
    result(bad.empty(), "What goes over the wire of a serial port", told + say(": start, data, parity and stop bits as they should be, the speed within %.2f %%; an Uno asked for 115200 gives %.0f, as a real one%s", worst * 100.0, 1.0 / each, bad.c_str()));
}

// SPI: a bit at every second edge of the clock while the chip select is low.
void testSpiWires() {
    std::string bad, told;
    double      quickest = 0.0;
    int         runs = 0;
    for (int family = 0; family < 4; ++family)
        for (int mode = 0; mode < 4; ++mode) {
            static const char* const kNames[4] = {"Raspberry Pi", "Pico", "Uno", "ESP32"};
            const int                high = mode >> 1, late = mode & 1;
            std::string              program;
            if (family == kPi) program = say("import spidev\ns = spidev.SpiDev()\ns.open(0, 0)\ns.max_speed_hz = 4000000\ns.mode = %d\nprint(bytes(s.xfer2([0x81, 0x3c, 0xf0, 0x55])).hex())\n", mode);
            else if (family == kUno)
                program = say("#include <SPI.h>\nvoid setup() {\n  Serial.begin(115200); pinMode(10, OUTPUT); digitalWrite(10, HIGH); SPI.begin();\n  SPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE%d)); digitalWrite(10, LOW);\n"
                              "  byte b[] = {0x81, 0x3c, 0xf0, 0x55}; SPI.transfer(b, 4);\n  digitalWrite(10, HIGH); SPI.endTransaction();\n  for (byte v : b) { if (v < 16) Serial.print('0'); Serial.print(v, HEX); }\n}\nvoid loop() {}\n", mode);
            else
                program = say("from machine import Pin, SPI\ncs = Pin(%d, Pin.OUT, value=1)\ns = SPI(%d, baudrate=4000000, polarity=%d, phase=%d, sck=Pin(18), mosi=Pin(%d), miso=Pin(%d))\nb = bytearray(4)\ncs(0)\ns.write_readinto(b'\\x81\\x3c\\xf0\\x55', b)\ncs(1)\nprint(b.hex())\n",
                              family == kPico ? 17 : 5, family == kPico ? 0 : 2, high, late, family == kPico ? 19 : 23, family == kPico ? 16 : 19);
            BusRig r = rigOf(static_cast<Family>(family), program);
            r.join(family == kPi ? "PC1.GPIO9" : family == kPico ? "PC1.GP16" : family == kUno ? "PC1.12" : "PC1.D19", "MOSI");  // what it sends comes back
            Live l;
            l.window(1e-4), l.update(r.done()), l.window(1e-4);
            std::vector<Trail> w;
            const double       volts = family == kUno ? 5.0 : 3.3;
            w = trailsOf(l, {"CLK", "MOSI", "CS"}, 0.5 * volts, 5e-3);
            // Every time that the chip select is low: what a chip hears that works in this mode.
            std::vector<int> bytes;
            std::string      wrong;
            double           low = -1.0, last = -1.0, period = 1.0;
            for (const Trail::Edge& e : w[2].edges)
                if (!e.up) low = e.t;
            int byte = 0, bits = 0;
            if (low < 0.0) wrong += " the chip select never goes low;";
            else if (w[0].at(low) != (high != 0)) wrong += " the clock rests at the wrong level;";
            for (const Trail::Edge& e : w[0].edges) {
                if (low < 0.0 || e.t < low || w[2].at(e.t) || e.up != ((high ^ late) == 0)) continue;
                byte = byte << 1 | (w[1].at(e.t) ? 1 : 0);
                // The data line has to be quiet around this edge.
                for (const Trail::Edge& d : w[1].edges)
                    if (std::fabs(d.t - e.t) < 0.2 / 4e6) wrong += " the data line changes beside the edge that counts;";
                if (last > 0.0) period = std::min(period, e.t - last);
                last = e.t;
                if (++bits % 8 == 0) bytes.push_back(byte), byte = 0;
            }
            if (bytes != std::vector<int>{0x81, 0x3c, 0xf0, 0x55}) wrong += say(" %d bytes, the first 0x%02X;", static_cast<int>(bytes.size()), bytes.empty() ? 0 : bytes[0]);
            if (1.0 / period > 4.05e6) wrong += say(" %.2f MHz;", 1e-6 / period);
            std::string printed = printedBy(l);
            for (char& c : printed) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (printed != "813cf055") wrong += " it reads back '" + printed + "';";
            if (!wrong.empty()) bad += say(" %s, mode %d:", kNames[family], mode) + wrong;
            quickest = std::max(quickest, 1.0 / period), ++runs;
        }
    result(bad.empty(), "What goes over the wires of SPI", say("four computers in all four modes, %d conversations: every bit is there at the edge that counts, and what comes back is what was sent; at most %.2f MHz, asked for 4%s", runs, quickest * 1e-6, bad.c_str()));
}

// A light strip: how long each pulse is says whether it is a 1. The limits are those of the WS2812B's data sheet.
void testLightWires() {
    struct Try {
        const char* name;
        Family      family;
        bool        cpp;
        std::string program;
    };
    const std::string neo = "#include <Adafruit_NeoPixel.h>\nAdafruit_NeoPixel p(3, %d, NEO_GRB + NEO_KHZ800);\nvoid setup() { p.begin(); p.setPixelColor(0, 0x12, 0x34, 0x56); p.setPixelColor(1, 255, 0, 127); p.setPixelColor(2, 0xA5C301); p.show(); }\nvoid loop() {}\n";
    const Try all[] = {{"Raspberry Pi", kPi, false, "import board, neopixel\np = neopixel.NeoPixel(board.D18, 3, auto_write=False)\np[0] = (0x12, 0x34, 0x56)\np[1] = (255, 0, 127)\np[2] = 0xA5C301\np.show()\n"},
                       {"Pico", kPico, false, "from machine import Pin\nfrom neopixel import NeoPixel\np = NeoPixel(Pin(15), 3)\np[0] = (0x12, 0x34, 0x56)\np[1] = (255, 0, 127)\np[2] = (0xA5, 0xC3, 0x01)\np.write()\n"},
                       {"Uno", kUno, false, say(neo.c_str(), 6)}, {"ESP32", kEsp, true, say(neo.c_str(), 15)}};
    std::string  bad;
    Limits       limits;
    for (const Try& t : all) {
        BusRig r = rigOf(t.family, t.program, t.cpp);
        kit(r, Is::Strip, "U1", {{"count", 3.0}});
        partOf(r.d.sheet, "PC1").put("buses", 1.0);  // edge by edge
        Live l;
        l.window(5e-3), l.update(r.done()), l.window(5e-3);
        const Trail w = trailsOf(l, {"D"}, t.family == kUno ? 2.5 : 1.65, 0.02)[0];
        std::string bytes;
        int         byte = 0, bits = 0;
        limits.bad.clear();
        for (size_t k = 0; k + 1 < w.edges.size(); ++k) {
            if (!w.edges[k].up) continue;
            const double high = w.edges[k + 1].t - w.edges[k].t, low = k + 2 < w.edges.size() ? w.edges[k + 2].t - w.edges[k + 1].t : 0.0;
            if (high > 2e-6) continue;  // (the pin was set up)
            const bool one = high > 0.6e-6;
            limits.see(one ? "T1H" : "T0H", high, one ? 0.65e-6 : 0.25e-6, one ? 0.95e-6 : 0.55e-6);
            byte = byte << 1 | (one ? 1 : 0), ++bits;
            if (bits % 8 == 0) bytes += static_cast<char>(byte & 255);
            if (low > 0.0 && low < 5e-6) limits.see(one ? "T1L" : "T0L", low, one ? 0.30e-6 : 0.70e-6, one ? 0.60e-6 : 1.00e-6);
        }
        const std::string want("\x34\x12\x56\x00\xff\x7f\xc3\xa5\x01", 9);  // green, red, blue
        std::string       wrong = limits.bad;
        if (bytes.substr(0, 9) != want) wrong += say(" %d bits, and other colours;", bits);
        const Screen* s = l.device(placeOf(l.sheet(), "U1"))->screen();
        if (!s || s->dots.size() != 3 || s->dots[0] != 0x123456 || s->dots[1] != 0xff007f || s->dots[2] != 0xa5c301) wrong += say(" the strip shows %06X;", s && !s->dots.empty() ? static_cast<unsigned>(s->dots[0]) : 0u);
        if (!wrong.empty()) bad += std::string(" ") + t.name + ":" + wrong;
    }
    auto us = [&](const char* what) { return say("%s %.2f to %.2f", what, limits.seen[what].first * 1e6, limits.seen[what].second * 1e6); };
    result(bad.empty(), "What goes over the wire of a light strip", "four computers send three colours: " + us("T0H") + ", " + us("T0L") + ", " + us("T1H") + ", " + us("T1L") + " us, all as the data sheet wants them" + bad);
}

// 1-Wire, as a DS18B20 speaks it: how long the wire is down says what is meant, whoever pulls.
void testOneWire() {
    struct Try {
        const char* name;
        Family      family;
        std::string program;
    };
    const Try all[] = {{"Raspberry Pi", kPi, "from w1thermsensor import W1ThermSensor\nprint(W1ThermSensor().get_temperature())\n"},
                       {"Pico", kPico, "from machine import Pin\nimport onewire, ds18x20, time\nd = ds18x20.DS18X20(onewire.OneWire(Pin(22)))\nr = d.scan()\nd.convert_temp()\ntime.sleep_ms(750)\nprint(d.read_temp(r[0]))\n"},
                       {"Uno", kUno, "#include <OneWire.h>\n#include <DallasTemperature.h>\nOneWire w(2);\nDallasTemperature d(&w);\nvoid setup() { Serial.begin(9600); d.begin(); d.requestTemperatures(); Serial.println(d.getTempCByIndex(0), 4); }\nvoid loop() {}\n"}};
    std::string bad, told;
    Limits      limits;
    for (const Try& t : all) {
        BusRig r = rigOf(t.family, t.program);
        kit(r, Is::Dallas, "U1", {{"celsius", -10.125}});
        Live l;
        l.window(0.02), l.update(r.done()), l.window(0.02);
        const Trail w = trailsOf(l, {"S"}, t.family == kUno ? 2.5 : 1.65, 1.6)[0];
        std::string wrong, got;
        limits.bad.clear();
        std::vector<int> heard;     // the bytes since the last reset
        int              byte = 0, bits = 0, resets = 0;
        double           resetEnd = -1.0;
        bool             answered = true, read = false;
        for (size_t k = 0; k + 1 < w.edges.size(); ++k) {
            if (w.edges[k].up) continue;
            const double low = w.edges[k + 1].t - w.edges[k].t;
            if (low > 400e-6) {
                limits.see("reset", low, 480e-6, 960e-6), ++resets;
                if (!answered) wrong += " nobody answers a reset;";
                resetEnd = w.edges[k + 1].t, answered = false, heard.clear(), byte = bits = 0;
                continue;
            }
            if (!answered) {
                limits.see("presence after", w.edges[k].t - resetEnd, 15e-6, 60e-6), limits.see("presence", low, 60e-6, 240e-6), answered = true;
                continue;
            }
            limits.see(low < 15e-6 ? "a one" : "a zero", low, low < 15e-6 ? 1e-6 : 20e-6, low < 15e-6 ? 15e-6 : 120e-6);
            if (k + 2 < w.edges.size() && !w.edges[k + 2].up) limits.see("a slot", w.edges[k + 2].t - w.edges[k].t, 60e-6, 1.0);
            byte |= (low < 15e-6 ? 1 : 0) << bits;
            if (++bits == 8) {
                heard.push_back(byte), byte = bits = 0;
                // The scratchpad: nine bytes after 0xBE, the last one their check sum.
                const auto from = std::find(heard.begin(), heard.end(), 0xbe);
                if (heard.end() - from == 10 && (heard[0] == 0xcc || heard[0] == 0x55)) {
                    int crc = 0;
                    for (int i = 1; i < 9; ++i) {
                        crc ^= from[i];
                        for (int j = 0; j < 8; ++j) crc = crc & 1 ? crc >> 1 ^ 0x8c : crc >> 1;
                    }
                    const double celsius = static_cast<std::int16_t>(from[1] | from[2] << 8) / 16.0;
                    if (crc != from[9]) wrong += " the check sum is wrong;";
                    if (std::fabs(celsius - (-10.125)) < 1e-9) read = true;
                }
            }
        }
        if (!read) wrong += " nobody reads the temperature;";
        const std::vector<double> n = numbersIn(printedBy(l));
        if (n.empty() || std::fabs(n.back() - (-10.125)) > 1e-3) wrong += " it prints '" + printedBy(l) + "';";
        wrong += limits.bad;
        if (!wrong.empty()) bad += std::string(" ") + t.name + ":" + wrong;
        told += say("%s%s (%d resets)", told.empty() ? "" : ", ", t.name, resets);
    }
    auto us = [&](const char* what) { return say("%s %.0f to %.0f", what, limits.seen[what].first * 1e6, limits.seen[what].second * 1e6); };
    result(bad.empty(), "What goes over a sensor's one wire", told + " read -10.125: " + us("reset") + ", " + us("presence") + ", " + us("a one") + ", " + us("a zero") + " us; the check sum is right" + bad);
}

// A DHT22: forty bits, each a dip of 50 us and a pause that says what it is. And a receiver for satellites, from its bytes alone.
void testSensorWires() {
    std::string bad;
    Limits      limits;
    {
        BusRig r = rigOf(kPico, "from machine import Pin\nimport dht, time\ntime.sleep(1.1)\nd = dht.DHT22(Pin(22))\nd.measure()\nprint(d.temperature(), d.humidity())\n");
        kit(r, Is::Damp, "U1", {{"celsius", -7.3}, {"percent", 64.2}});
        Live l;
        l.window(0.02), l.update(r.done()), l.window(0.02);
        const Trail w = trailsOf(l, {"S"}, 1.65, 1.2)[0];
        // The computer's call, then the greeting and the bits.
        size_t k = 0;
        while (k + 1 < w.edges.size() && (w.edges[k].up || w.edges[k + 1].t - w.edges[k].t < 0.5e-3)) ++k;
        std::vector<int> bytes(5);
        if (k + 85 > w.edges.size()) bad += say(" DHT22: only %d edges;", static_cast<int>(w.edges.size()));
        else {
            const auto span = [&](size_t i) { return w.edges[k + i + 1].t - w.edges[k + i].t; };
            limits.see("call", span(0), 0.8e-3, 20e-3), limits.see("answer after", span(1), 20e-6, 200e-6), limits.see("greeting", span(2), 75e-6, 85e-6), limits.see("greeting", span(3), 75e-6, 85e-6);
            for (size_t i = 0; i < 40; ++i) {
                const double high = span(5 + 2 * i);
                const bool   one  = high > 48e-6;
                limits.see("dip", span(4 + 2 * i), 48e-6, 55e-6), limits.see(one ? "a one" : "a zero", high, one ? 68e-6 : 22e-6, one ? 75e-6 : 30e-6);
                bytes[i / 8] = bytes[i / 8] << 1 | (one ? 1 : 0);
            }
            if (((bytes[0] + bytes[1] + bytes[2] + bytes[3]) & 255) != bytes[4]) bad += " DHT22: the check sum is wrong;";
            if (std::fabs((bytes[0] * 256 + bytes[1]) / 10.0 - 64.2) > 1e-9 || bytes[2] != 0x80 || std::fabs(bytes[3] / 10.0 - 7.3) > 1e-9) bad += say(" DHT22: it says %02X %02X %02X %02X;", bytes[0], bytes[1], bytes[2], bytes[3]);
        }
        bad += limits.bad;
        const std::vector<double> n = numbersIn(printedBy(l));
        if (n.size() != 2 || std::fabs(n[0] + 7.3) > 1e-4 || std::fabs(n[1] - 64.2) > 1e-4) bad += " DHT22: the program reads '" + printedBy(l) + "';";
    }
    {
        BusRig r = rigOf(kPico, "");
        kit(r, Is::Gps, "U1", {{"latitude", -33.856784}, {"longitude", 151.215297}, {"speed", 50.0}, {"course", 270.0}, {"search", 0.5}});
        Live l;
        l.window(5e-3), l.update(r.done()), l.window(5e-3);
        std::string       wrong;
        double            each = 0.0;
        const std::string all  = framesOf(trailsOf(l, {"RXD"}, 1.65, 3.7)[0], 9600.0, 8, 0, 1, wrong, each);
        int               lines = 0, good = 0;
        bool              here = false, quick = false;
        for (size_t at = 0, end; (end = all.find("\r\n", at)) != std::string::npos; at = end + 2) {
            const std::string line = all.substr(at, end - at);
            const size_t      star = line.rfind('*');
            int               sum  = 0;
            for (size_t i = 1; i < std::min(star, line.size()); ++i) sum ^= static_cast<unsigned char>(line[i]);
            ++lines, good += !line.empty() && line[0] == '$' && star != std::string::npos && line.substr(star + 1) == say("%02X", sum);
            // $GPRMC,time,A,ddmm.mmmmm,S,dddmm.mmmmm,E,knots,course,...
            std::vector<std::string> field(1);
            for (char c : line)
                if (c == ',') field.emplace_back();
                else field.back() += c;
            if (field.size() > 8 && field[0].substr(3) == "RMC" && field[2] == "A") {
                const double lat = std::atof(field[3].substr(0, 2).c_str()) + std::atof(field[3].substr(2).c_str()) / 60.0, lon = std::atof(field[5].substr(0, 3).c_str()) + std::atof(field[5].substr(3).c_str()) / 60.0;
                here  = field[4] == "S" && field[6] == "E" && std::fabs(lat - 33.856784) < 2e-4 && std::fabs(lon - 151.215297) < 6e-4;
                quick = std::fabs(std::atof(field[7].c_str()) - 50.0 / 1.852) < 0.5 && std::fabs(std::atof(field[8].c_str()) - 270.0) < 2.0;
            }
        }
        if (lines < 6 || good != lines || !here || !quick || !wrong.empty()) bad += say(" GPS: %d lines, %d of them right,%s%s%s", lines, good, here ? "" : " another place,", quick ? "" : " another speed,", wrong.c_str());
    }
    result(bad.empty(), "What a DHT22 and a satellite receiver say", bad.empty() ? "read from their wires alone: -7.3 \xC2\xB0" "C, 64.2 % and the check sum, every time within the data sheet's limits; the place, 50 km/h to the west, and every line's check sum" : bad.substr(1));
}

// ---- Eleven parts, three languages: what they show and measure ----------------------------------------------------------------------
struct KitTry {
    const char* name;
    Is          is;
    std::vector<std::pair<const char*, double>> set;
    double      seconds;
    std::string programs[3];  // Raspberry Pi, Pico, Uno
    std::function<std::string(const Live&, const std::vector<double>&, int)> well;  // what is wrong
};
const Screen& screenOf(const Live& l, const char* name = "U1") { return *l.device(placeOf(l.sheet(), name))->screen(); }
// How many dots of a picture are not as they should be, and where the first one is.
std::string differs(const Screen& s, const std::function<std::uint32_t(int, int)>& want, bool lit = false) {
    int wrong = 0, x = 0, y = 0;
    for (size_t k = 0; k < s.dots.size(); ++k) {
        const int i = static_cast<int>(k) % s.w, j = static_cast<int>(k) / s.w;
        if (lit ? (s.dots[k] > 0) == (want(i, j) > 0) : s.dots[k] == want(i, j)) continue;
        if (!wrong++) x = i, y = j;
    }
    return wrong ? say(" %d dots are wrong, the first at %d, %d: %X;", wrong, x, y, static_cast<unsigned>(s.dots[static_cast<size_t>(y * s.w + x)])) : std::string();
}
std::vector<KitTry> kitTries() {
    const std::string spi = "from machine import Pin, SPI\nimport time\nspi = SPI(0, baudrate=8000000, sck=Pin(18), mosi=Pin(19), miso=Pin(16))\ncs = Pin(17, Pin.OUT, value=1)\n";
    const std::string luma = "import time\nfrom luma.core.interface.serial import spi, noop\nfrom luma.core.render import canvas\nfrom luma.led_matrix.device import max7219\nserial = spi(port=0, device=0, gpio=noop())\n";
    const auto        rows = [](int x, int y) { return (x * y + 3 * x + y) % 5 < 2 ? 1u : 0u; };  // (a picture without any symmetry)
    const std::string lit = "(x * y + 3 * x + y) % 5 < 2";
    const auto        words = [](const char* want) {
        return [want](const Live& l, const std::vector<double>&, int) { return screenOf(l).words == want ? std::string() : " it shows '" + screenOf(l).words + "'"; };
    };
    const auto are = [](std::vector<std::pair<double, double>> want) {
        return [want](const Live&, const std::vector<double>& got, int) {
            std::string bad;
            for (size_t k = 0; k < want.size(); ++k)
                if (k >= got.size() || !(std::fabs(got[k] - want[k].first) <= want[k].second)) bad += say(" %.7g instead of %.7g", k < got.size() ? got[k] : NAN, want[k].first);
            return bad;
        };
    };
    // Eight lights or more in colours of their own: red rises, green falls, every third one is blue.
    const auto  hue   = [](int k, int of) { return static_cast<std::uint32_t>((k * 255 / of) << 16 | (200 - k * 200 / of) << 8 | (k % 3 == 0 ? 77 : 0)); };
    const auto  shine = [hue](int of) { return [hue, of](const Live& l, const std::vector<double>&, int) { return screenOf(l).dots.size() != static_cast<size_t>(of) ? std::string(" another number of lights") : differs(screenOf(l), [&](int x, int y) { return hue(y * 8 + x, of); }); }; };
    const auto  neo   = [](int of) {
        return std::array<std::string, 3>{say("import board, neopixel\np = neopixel.NeoPixel(board.D18, %d, auto_write=False)\nfor k in range(%d):\n    p[k] = (k * 255 // %d, 200 - k * 200 // %d, 77 if k %% 3 == 0 else 0)\np.show()\n", of, of, of, of),
                                          say("from machine import Pin\nfrom neopixel import NeoPixel\np = NeoPixel(Pin(15), %d)\nfor k in range(%d):\n    p[k] = (k * 255 // %d, 200 - k * 200 // %d, 77 if k %% 3 == 0 else 0)\np.write()\n", of, of, of, of),
                                          say("#include <Adafruit_NeoPixel.h>\nAdafruit_NeoPixel p(%d, 6, NEO_GRB + NEO_KHZ800);\nvoid setup() { p.begin(); for (int k = 0; k < %d; k++) p.setPixelColor(k, k * 255 / %d, 200 - k * 200L / %d, k %% 3 == 0 ? 77 : 0); p.show(); }\nvoid loop() {}\n", of, of, of, of)};
    };
    const std::array<std::string, 3> strip = neo(30), ring = neo(12), square = neo(64);
    const auto shines = [shine, hue](int of) {
        return [hue, of](const Live& l, const std::vector<double>&, int) {
            const Screen& s = screenOf(l);
            for (int k = 0; k < of; ++k)
                if (s.dots.size() != static_cast<size_t>(of) || s.dots[static_cast<size_t>(k)] != hue(k, of)) return say(" light %d of %d shows %06X instead of %06X", k, static_cast<int>(s.dots.size()), k < static_cast<int>(s.dots.size()) ? static_cast<unsigned>(s.dots[static_cast<size_t>(k)]) : 0u, static_cast<unsigned>(hue(k, of)));
            return std::string();
        };
    };
    return {
        {"8 x 8 LEDs", Is::Matrix, {}, 0.3,
         {luma + "d = max7219(serial)\nwith canvas(d) as draw:\n    for x in range(8):\n        for y in range(8):\n            if " + lit + ":\n                draw.point((x, y), fill='white')\ntime.sleep(1)\n",
          spi + "import max7219\nd = max7219.Matrix8x8(spi, cs, 1)\nd.fill(0)\nfor x in range(8):\n    for y in range(8):\n        d.pixel(x, y, " + lit + ")\nd.show()\n",
          "#include <LedControl.h>\nLedControl lc(11, 13, 10, 1);\nvoid setup() {\n  lc.shutdown(0, false); lc.setIntensity(0, 8); lc.clearDisplay(0);\n  for (int x = 0; x < 8; x++) for (int y = 0; y < 8; y++) lc.setLed(0, y, x, " + lit + ");\n}\nvoid loop() {}\n"},
         // (luma counts its columns as the chip its rows: on a square that hangs there unturned its picture lies on its side.)
         [rows](const Live& l, const std::vector<double>&, int family) { return differs(screenOf(l), [&](int x, int y) { return family == 0 ? rows(y, 7 - x) : rows(x, y); }, true); }},
        {"32 x 8 LEDs", Is::Banner, {}, 0.4,
         {luma + "d = max7219(serial, cascaded=4, block_orientation=-90, rotate=2)\nwith canvas(d) as draw:\n    for x in range(32):\n        for y in range(8):\n            if " + lit + ":\n                draw.point((x, y), fill='white')\ntime.sleep(1)\n",
          spi + "import max7219\nd = max7219.Matrix8x8(spi, cs, 4)\nd.fill(0)\nfor x in range(32):\n    for y in range(8):\n        d.pixel(x, y, " + lit + ")\nd.show()\n",
          "#include <MD_MAX72xx.h>\n#include <SPI.h>\nMD_MAX72XX mx(MD_MAX72XX::FC16_HW, 10, 4);\nvoid setup() { mx.begin(); mx.clear(); for (int x = 0; x < 32; x++) for (int y = 0; y < 8; y++) mx.setPoint(y, 31 - x, " + lit + "); }\nvoid loop() {}\n"},
         [rows](const Live& l, const std::vector<double>&, int) { return differs(screenOf(l), rows, true); }},
        {"8 digits", Is::Digits8, {}, 0.3,
         {luma + "from luma.core.virtual import sevensegment\ns = sevensegment(max7219(serial, cascaded=1))\ns.text = '-3.14 CoL'\ntime.sleep(1)\n",
          spi + "def put(r, v):\n    cs(0)\n    spi.write(bytes((r, v)))\n    cs(1)\nfor r, v in ((15, 0), (12, 1), (11, 7), (10, 5), (9, 0xf8)):\n    put(r, v)\nfor k, v in enumerate((0x0e, 0x1d, 0x4e, 15, 4, 1, 0x83, 10)):\n    put(k + 1, v)\n",  // digits 3 to 7 by the chip's own table
          "#include <LedControl.h>\nLedControl lc(11, 13, 10, 1);\nvoid setup() {\n  lc.shutdown(0, false); lc.setIntensity(0, 8); lc.clearDisplay(0);\n  lc.setChar(0, 7, '-', false); lc.setDigit(0, 6, 3, true); lc.setDigit(0, 5, 1, false); lc.setDigit(0, 4, 4, false);\n"
          "  lc.setRow(0, 2, 0x4e); lc.setRow(0, 1, 0x1d); lc.setRow(0, 0, 0x0e);\n}\nvoid loop() {}\n"},
         words("-3.14 CoL")},
        {"4 digits", Is::Digits4, {}, 0.3,
         {"import tm1637\nt = tm1637.TM1637(clk=5, dio=4)\nt.brightness(3)\nt.numbers(12, 59)\n", "import tm1637\nfrom machine import Pin\nt = tm1637.TM1637(clk=Pin(14), dio=Pin(22))\nt.numbers(12, 59)\n",
          "#include <TM1637Display.h>\nTM1637Display t(7, 2);\nvoid setup() { t.setBrightness(5); t.showNumberDecEx(1259, 0x40, true); }\nvoid loop() {}\n"},
         words("12:59")},
        {"colour display", Is::Tft, {}, 0.6,
         {"import board, digitalio\nfrom adafruit_rgb_display import color565\nfrom adafruit_rgb_display.st7735 import ST7735R\ndef pin(p): return digitalio.DigitalInOut(p)\n"
          "d = ST7735R(board.SPI(), dc=pin(board.D24), cs=pin(board.CE0), rst=pin(board.D25), baudrate=24000000, bgr=True)\nd.fill(color565(0, 0, 255))\nd.fill_rectangle(10, 20, 30, 12, color565(255, 0, 0))\n",
          "from machine import SPI, Pin\nfrom ST7735 import TFT\nt = TFT(SPI(0, baudrate=20000000, sck=Pin(18), mosi=Pin(19), miso=Pin(16)), 20, 21, 17)\nt.initr()\nt.rgb(True)\nt.fill(TFT.BLUE)\nt.fillrect((10, 20), (30, 12), TFT.RED)\n",
          "#include <Adafruit_GFX.h>\n#include <Adafruit_ST7735.h>\nAdafruit_ST7735 t(10, 8, 9);\nvoid setup() { t.initR(INITR_BLACKTAB); t.fillScreen(ST77XX_BLUE); t.fillRect(10, 20, 30, 12, ST77XX_RED); }\nvoid loop() {}\n"},
         // (Rotation 0 of the MicroPython driver has the pins at the bottom.)
         [](const Live& l, const std::vector<double>&, int family) {
             return differs(screenOf(l), [&](int x, int y) {
                 const int u = family == 1 ? 127 - x : x, v = family == 1 ? 159 - y : y;
                 return u >= 10 && u < 40 && v >= 20 && v < 32 ? 0xff0000u : 0x0000ffu;
             });
         }},
        {"light strip", Is::Strip, {{"count", 30.0}}, 0.1, {strip[0], strip[1], strip[2]}, shines(30)},
        {"light ring", Is::Ring, {}, 0.1, {ring[0], ring[1], ring[2]}, shines(12)},
        {"light square", Is::Square, {}, 0.1, {square[0], square[1], square[2]}, shines(64)},
        {"NEO-6M", Is::Gps, {{"latitude", 48.8583}, {"longitude", 2.2945}, {"altitude", 35.0}, {"search", 0.5}}, 3.2,
         {"import serial, pynmea2, time\nport = serial.Serial('/dev/serial0', 9600, timeout=1)\nwhile True:\n    line = port.readline().decode('ascii', errors='replace')\n    if line.startswith('$GPGGA'):\n        m = pynmea2.parse(line)\n        if m.gps_qual:\n"
          "            print(m.latitude, m.longitude, m.altitude, m.num_sats)\n            break\n",
          "from machine import UART, Pin\nfrom micropyGPS import MicropyGPS\nimport time\nu = UART(1, 9600, tx=Pin(8), rx=Pin(9))\ng = MicropyGPS(location_formatting='dd')\nwhile not (g.fix_stat and g.altitude and g.latitude[0]):\n    for b in u.read() or b'':\n        g.update(chr(b))\n    time.sleep_ms(20)\n"
          "print(g.latitude[0], g.longitude[0], g.altitude, g.satellites_in_use)\n",
          "#include <TinyGPS++.h>\n#include <SoftwareSerial.h>\nTinyGPSPlus g;\nSoftwareSerial s(4, 3);\nvoid setup() { Serial.begin(115200); s.begin(9600); }\nvoid loop() {\n  while (s.available()) g.encode(s.read());\n  static bool told = false;\n"
          "  if (!told && g.location.isValid() && g.altitude.isValid() && g.satellites.isValid()) { told = true; Serial.print(g.location.lat(), 6); Serial.print(' '); Serial.print(g.location.lng(), 6); Serial.print(' '); Serial.print(g.altitude.meters()); Serial.print(' '); Serial.println(g.satellites.value()); }\n}\n"},
         are({{48.8583, 1e-4}, {2.2945, 1.5e-4}, {35.0, 8.0}, {8.0, 4.0}})},  // (it is a few metres off, as a real one)
        {"DHT22", Is::Damp, {{"celsius", 23.4}, {"percent", 56.7}}, 2.6,
         {"import board, adafruit_dht, time\ntime.sleep(1.1)\nd = adafruit_dht.DHT22(board.D4)\nprint(d.temperature, d.humidity)\n", "from machine import Pin\nimport dht, time\ntime.sleep(1.1)\nd = dht.DHT22(Pin(22))\nd.measure()\nprint(d.temperature(), d.humidity())\n",
          "#include <DHT.h>\nDHT d(2, DHT22);\nvoid setup() { Serial.begin(9600); d.begin(); delay(1100); Serial.print(d.readTemperature()); Serial.print(' '); Serial.print(d.readHumidity()); }\nvoid loop() {}\n"},
         are({{23.4, 0.01}, {56.7, 0.01}})},
        {"DS18B20", Is::Dallas, {{"celsius", 37.5625}}, 2.0,
         {"from w1thermsensor import W1ThermSensor\nprint(W1ThermSensor().get_temperature())\n", "from machine import Pin\nimport onewire, ds18x20, time\nd = ds18x20.DS18X20(onewire.OneWire(Pin(22)))\nr = d.scan()\nd.convert_temp()\ntime.sleep_ms(750)\nprint(d.read_temp(r[0]))\n",
          "#include <OneWire.h>\n#include <DallasTemperature.h>\nOneWire w(2);\nDallasTemperature d(&w);\nvoid setup() { Serial.begin(9600); d.begin(); d.requestTemperatures(); Serial.println(d.getTempCByIndex(0), 4); }\nvoid loop() {}\n"},
         are({{37.5625, 0.001}})},
    };
}
Sheet kitSheet(const KitTry& t, int family) {
    BusRig r = rigOf(static_cast<Family>(family), t.programs[family]);
    kit(r, t.is, "U1", {}, t.is == Is::Strip || t.is == Is::Square ? "STRONG" : "");  // (they need more than a USB socket gives)
    r.part(Is::Supply, "V1", {{"volts", 5.0}, {"amps", 10.0}}).join("V1.+", "STRONG").join("V1.-", "GND");
    for (const auto& [key, v] : t.set)
        if (!partOf(r.d.sheet, "U1").put(key, v)) r.d.trouble += std::string(" no value ") + key;
    return r.done();
}
void testKits(int family) {
    std::string bad, names;
    for (const KitTry& t : kitTries()) {
        Live l;
        l.window(0.05), l.update(kitSheet(t, family)), l.run(t.seconds, kPatience);
        const std::string printed = printedBy(l), wrong = l.error().empty() ? t.well(l, numbersIn(printed), family) : " " + l.error();
        const bool        ends    = l.computer(placeOf(l.sheet(), "PC1"))->mistake().text.empty();
        if (!wrong.empty() || !ends) bad += std::string(" ") + t.name + ":" + wrong + " (it printed '" + printed.substr(0, 200) + "');";
        names += (names.empty() ? "" : ", ") + std::string(t.name);
    }
    result(bad.empty(), family == 0 ? "Displays, lights and sensors at a Raspberry Pi" : family == 1 ? "Displays, lights and sensors at a Pico" : "Displays, lights and sensors at an Arduino", bad.empty() ? names + ": every dot is right, every value read" : bad.substr(1));
}
// Blocks of bytes in one go, once the parts have shown that they understand: that must change nothing but the effort.
void testQuickKits() {
    std::string bad;
    long long   steps[2] = {};
    int         done = 0;
    double      worst = 0.0;
    static const char* const kFamilies[3] = {"Raspberry Pi", "Pico", "Uno"};
    for (const KitTry& t : kitTries()) {
        if (t.is == Is::Gps || t.is == Is::Damp || t.is == Is::Dallas || t.is == Is::Digits4) continue;  // (these always go edge by edge)
        for (int family = 0; family < 3; ++family) {
            Sheet        s = kitSheet(t, family);
            double       ends[2] = {};
            std::string& text = partOf(s, "PC1").text;
            // (To fill the colour display takes 40,000 bytes, and some of them say the same: one small picture instead.)
            for (const char* all : {"d.fill(color565(0, 0, 255))\n", "t.fill(TFT.BLUE)\n", " t.fillScreen(ST77XX_BLUE);"})
                if (t.is == Is::Tft && text.find(all) != std::string::npos) text.replace(text.find(all), std::string(all).size(), "");
            text += family < 2 ? "print('done')\n" : "";
            std::vector<std::uint32_t> shown;
            for (int slow : {0, 1}) {
                partOf(s, "PC1").put("buses", slow);
                Live l;
                l.window(0.05), l.update(s), l.window(0.05);
                const Program& p = l.computer(placeOf(s, "PC1"))->program();
                while (l.time() < t.seconds && !p.over() && l.error().empty()) l.run(0.01, kPatience);
                ends[slow] = p.over() ? p.clock() : l.time(), steps[slow] += l.engine()->steps();
                const std::string wrong = t.is == Is::Tft ? std::string() : t.well(l, numbersIn(printedBy(l)), family);
                if (!wrong.empty()) bad += std::string(" ") + t.name + (slow ? " edge by edge:" : " quickly:") + wrong + ";";
                if (slow && shown != screenOf(l).dots) bad += std::string(" ") + t.name + say(": two different pictures (%s);", kFamilies[family]);
                shown = screenOf(l).dots;
            }
            const double off = std::fabs(ends[0] / ends[1] - 1.0);
            if (off > 0.01) bad += std::string(" ") + t.name + say(" at a %s takes %.6f s, and %.6f s edge by edge;", kFamilies[family], ends[0], ends[1]);
            worst = std::max(worst, off), ++done;
        }
    }
    result(bad.empty() && 2 * steps[0] < steps[1], "Pictures and colours in one go", bad.empty() ? say("%d programs show the same as edge by edge, and take as long, within %.3f %%, with %lld steps instead of %lld", done, worst * 100.0, steps[0], steps[1]) : bad.substr(1));
}

// ---- Two computers over a serial line ------------------------------------------------------------------------------------------------
std::string saidBy(const Live& l, const char* name) {
    std::string s = l.computer(placeOf(l.sheet(), name))->program().printed();
    return s.substr(0, s.find("(the program has ended)"));
}
// A second computer beside the first, from its own USB socket. Its pins get labels: "TX=A RX=B".
void second(BusRig& r, Is board, const std::string& program, const std::string& pins, bool cpp = false) {
    r.part(board, "PC2");
    Part& p = partOf(r.d.sheet, "PC2");
    p.text  = program;
    if (cpp) p.put("language", 1.0);
    r.join("PC2.GND", "GND");
    for (size_t at = 0; at < pins.size();) {
        const size_t is = pins.find('=', at), end = std::min(pins.find(' ', at), pins.size());
        r.join("PC2." + pins.substr(at, is - at), pins.substr(is + 1, end - is - 1)), at = end + 1;
    }
}

// What the data sheets of three modules say in passing: libraries hardly ever come across it, programs of one's own may.
void testSheetsAside() {
    std::string bad;
    {   // The MCP4725: a command after the other in one message; what comes while it stores is lost; it stores that it was off, too.
        // The BH1750 takes one command a message: here the second one, to measure, gets lost.
        BusRig r(Is::Pico, std::string(kMicro) + "def dac():\n    print(' '.join('%02x' % b for b in i2c.readfrom(0x62, 5)), end=', ')\ndef lux():\n    b = i2c.readfrom(0x23, 2)\n    print(int((b[0] << 8 | b[1]) / 1.2 / 10 + 0.5), end=', ')\n"
                                                      "i2c.writeto(0x62, bytes([0x42, 0x40, 0x00, 0x40, 0xc0, 0x00]))\ndac()\n"
                                                      "i2c.writeto(0x62, bytes([0x64, 0x12, 0x30]))\ni2c.writeto(0x62, bytes([0x40, 0xff, 0xf0]))\ndac()\ntime.sleep_ms(60)\ndac()\n"
                                                      "i2c.writeto(0x62, bytes([0x0f, 0xff]))\ndac()\n"
                                                      "i2c.writeto(0x23, bytes([0x01, 0x10]))\ntime.sleep_ms(200)\nlux()\ni2c.writeto(0x23, bytes([0x10]))\ntime.sleep_ms(200)\nlux()\n");
        r.chip(Is::Dac12, "U1").chip(Is::Lux, "U2", {{"lux", 300.0}});
        Live l;
        l.window(0.02), l.update(r.done()), l.run(0.6, kPatience);
        const std::string want = "c0 c0 00 08 00, 44 12 30 41 23, c4 12 30 41 23, c0 ff f0 41 23, 0, 30,";
        if (printedBy(l) != want) bad += " a D/A converter and a light meter: '" + printedBy(l).substr(0, 160) + "' instead of '" + want + "';";
    }
    int pulses = 0;
    {   // The PCA9685's outputs change when the message ends, so that no pulse has half of a new number: 255 and 256 of 4096 differ in both bytes.
        // Each message begins shortly before a pulse, so that the second of them comes while it counts from 0 to 511.
        BusRig r(Is::Pico, std::string(kMicro) + "i2c.writeto(0x40, bytes([0xfe, 3]))\ni2c.writeto(0x40, bytes([0x00, 0x21]))\nout = Pin(14, Pin.IN)\nk = 0\nwhile True:\n    n = 255 + (k & 1)\n"
                                                      "    i2c.writeto(0x40, bytes([0x06, 0, 0, n & 255, n >> 8]))\n    k += 1\n"
                                                      "    while not out.value(): pass\n    while out.value(): pass\n    time.sleep_us(510 + 11 * (k % 7))\n");
        for (Part& p : r.d.sheet.parts)
            if (p.name == "PC1") p.put("buses", 1.0);  // edge by edge
        r.chip(Is::Servos16, "U1").join("U1.0", "OUT").join("U1.OE", "GND").join("PC1.GP14", "OUT");
        second(r, Is::Pico, "from machine import Pin, time_pulse_us\nimport time\np = Pin(15, Pin.IN)\ntime.sleep_ms(5)\ntime_pulse_us(p, 1)\nall = [time_pulse_us(p, 1, 5000) for k in range(60)]\nprint(len(all), min(all), max(all))\n", "GP15=OUT");
        Live l;
        l.window(0.02), l.update(r.done()), l.run(0.05, kPatience);
        const std::vector<double> n = numbersIn(saidBy(l, "PC2"));
        if (n.size() != 3 || n[0] != 60.0 || n[1] < 39.0 || n[2] > 42.0) bad += " a servo driver: '" + saidBy(l, "PC2").substr(0, 100) + "', and each pulse should last 41 us;";
        else pulses = static_cast<int>(n[0]);
    }
    result(bad.empty(), "What data sheets say in passing", bad.empty() ? say("a D/A converter's stored and lost commands, a light meter's one command a message, and %d pulses of a servo driver without half a number", pulses) : bad);
}
void testSerialTalks() {
    std::string bad;
    const std::string adds = "void loop() { if (%s.available()) { long a = %s.parseInt(), b = %s.parseInt(); %s.read(); %s.println(a + b); } }\n";
    auto sums = [&](const char* port) { return say(adds.c_str(), port, port, port, port, port); };
    // Questions from the one, answers from the other: every byte has to arrive, both ways.
    auto talk = [&](const char* name, BusRig& r, double seconds) {
        Live l;
        l.window(0.05), l.update(r.done()), l.run(seconds, kPatience);
        const std::string got = printedBy(l);
        if (got != "20 of 20") bad += std::string(" ") + name + ": '" + got.substr(0, 200) + "' " + l.computer(placeOf(l.sheet(), "PC2"))->mistake().text + ";";
        for (const Finding& f : review(l))
            if (f.level != Finding::Note) bad += std::string(" ") + name + ": " + f.text + ";";
    };
    {
        BusRig r = rigOf(kPico, "from machine import UART, Pin\nu = UART(1, 115200, tx=Pin(8), rx=Pin(9), timeout=200)\ngood = 0\nfor k in range(20):\n    u.write('%d %d\\n' % (k, k * 7))\n    r = u.readline()\n    good += r is not None and r.strip() == b'%d' % (k * 8)\nprint(good, 'of 20')\n");
        second(r, Is::Esp32, "void setup() { Serial2.begin(115200, SERIAL_8N1, 16, 17); Serial2.setTimeout(20); }\n" + sums("Serial2"), "TX2=RXD RX2=TXD", true);
        talk("Pico and ESP32", r, 1.0);
    }
    {
        // 5 V on the way to 3.3 V: two resistors divide it.
        BusRig r = rigOf(kPi, "import serial, time\ntime.sleep(0.3)\ns = serial.Serial('/dev/serial0', 38400, timeout=0.5)\ngood = 0\nfor k in range(20):\n    s.write(b'%d %d\\n' % (k, k * 7))\n    good += s.readline() == b'%d\\r\\n' % (k * 8)\nprint(good, 'of 20')\n");
        second(r, Is::Uno, "#include <SoftwareSerial.h>\nSoftwareSerial link(10, 11);\nvoid setup() { link.begin(38400); link.setTimeout(20); }\n" + sums("link"), "~10=TXD ~11=FIVE");
        r.part(Is::Resistor, "R1", {{"ohms", 1000.0}}).join("R1.1", "FIVE").join("R1.2", "RXD").part(Is::Resistor, "R2", {{"ohms", 2000.0}}).join("R2.1", "RXD").join("R2.2", "GND");
        talk("Raspberry Pi and Uno", r, 2.5);
    }
    // One speaks with a parity bit, the other expects none, and the other way round; two speeds: what comes is not what was sent.
    auto hears = [&](const char* how, const char* want, const char* warning, bool same) {
        BusRig r = rigOf(kPico, std::string("from machine import UART, Pin\nimport time\nu = UART(1, ") + how + ", tx=Pin(8), rx=Pin(9))\ntime.sleep(0.1)\nprint(u.read())\n");
        second(r, Is::Pico, "from machine import UART, Pin\nimport time\nu = UART(1, 9600, tx=Pin(8), rx=Pin(9))\ntime.sleep(0.02)\nu.write('Hello')\ntime.sleep(1)\n", "GP8=RXD GP9=TXD");
        Live l;
        l.window(0.05), l.update(r.done()), l.run(0.099, kPatience);  // (the program still listens)
        std::string told;
        for (const Finding& f : review(l))
            if (f.level != Finding::Note) told += f.text;
        l.run(0.05, kPatience);
        const std::string got = printedBy(l);
        if ((got == want) != same) bad += std::string(" ") + how + ": it hears " + got + ";";
        if (*warning ? told.find(warning) == std::string::npos : !told.empty()) bad += std::string(" ") + how + ": the list of mistakes says '" + told + "';";
    };
    hears("9600", "b'Hello'", "", true), hears("19200", "b'Hello'", "listens at GP9 with 19200 bits a second, and PC2 speaks with 9600", false), hears("9600, parity=0", "b'Hello'", "is broken", false);
    // What nobody fetches: an Uno keeps 63 bytes.
    {
        BusRig r = rigOf(kPico, "from machine import UART, Pin\nimport time\nu = UART(1, 115200, tx=Pin(8), rx=Pin(9))\ntime.sleep(0.02)\nfor k in range(4):\n    u.write(bytes(range(48, 98)))\n");
        second(r, Is::Uno, "void setup() { Serial.begin(115200); delay(150); int n = 0, last = 0; while (Serial.available()) { last = Serial.read(); n++; } Serial.print(n); Serial.print(' '); Serial.print(last); }\nvoid loop() {}\n", "0=TXD");
        Live l;
        l.window(0.05), l.update(r.done()), l.run(0.3, kPatience);
        if (saidBy(l, "PC2") != "63 60") bad += " an Uno that sleeps: '" + saidBy(l, "PC2") + "' instead of '63 60';";
    }
    result(bad.empty(), "Two computers over a serial line", bad.empty() ? "40 questions, 40 right answers, one line from 5 V to 3.3 V; another speed or a parity bit too many breaks it, and is found; of 200 bytes that nobody fetches an Uno keeps 63" : bad.substr(1));
}

// What a program hears when a sensor is not there, or goes away, and comes back.
void testKitFaults() {
    std::string bad;
    {
        BusRig r = rigOf(kPi, "import board, adafruit_dht, time\nd = adafruit_dht.DHT22(board.D4)\nfor k in range(3):\n    time.sleep(2.1 if k else 1.1)\n    try:\n        print(d.temperature)\n    except RuntimeError as e:\n        print(e)\n");
        r.part(Is::Damp, "U1", {{"celsius", 20.0}}).join("U1.VCC", "VDD").join("U1.GND", "GND").join("U1.DATA", "FAR").part(Is::Switch, "S1", {{"on", 1.0}}).join("S1.1", "FAR").join("S1.2", "S");
        Sheet s = r.done();
        Live  l;
        l.window(0.05), l.update(s), l.run(2.0, kPatience), partOf(s, "S1").put("on", 0.0), l.update(s), l.run(2.0, kPatience), partOf(s, "S1").put("on", 1.0), l.update(s), l.run(2.6, kPatience);
        if (printedBy(l) != "20.0\nDHT sensor not found, check wiring\n20.0") bad += " DHT22: '" + printedBy(l) + "';";
    }
    {
        BusRig r = rigOf(kUno, "#include <OneWire.h>\n#include <DallasTemperature.h>\nOneWire w(2);\nDallasTemperature d(&w);\nDeviceAddress a;\nvoid setup() { Serial.begin(9600); d.begin(); d.getAddress(a, 0); }\n"
                               "void loop() { d.requestTemperatures(); Serial.print(d.getTempC(a), 1); Serial.print(' '); }\n");
        kit(r, Is::Dallas, "U1", {{"celsius", 20.0}}, "PLUG").part(Is::Switch, "S1", {{"on", 1.0}}).join("S1.1", "VDD").join("S1.2", "PLUG").part(Is::Resistor, "R1", {{"ohms", 4700.0}}).join("R1.1", "S").join("R1.2", "VDD");
        partOf(r.d.sheet, "U1").put("pull", 0.0);
        Sheet s = r.done();
        Live  l;
        l.window(0.05), l.update(s), l.run(1.5, kPatience), partOf(s, "S1").put("on", 0.0), l.update(s), l.run(1.5, kPatience), partOf(s, "S1").put("on", 1.0), l.update(s), l.run(2.5, kPatience);
        const std::vector<double> n = numbersIn(printedBy(l));
        if (n.size() < 4 || n.front() != 20.0 || std::count(n.begin(), n.end(), -127.0) == 0 || n.back() != 20.0) bad += " DS18B20: '" + printedBy(l) + "';";
    }
    {
        // Lights keep their colours as long as they have power, and start dark.
        BusRig r = rigOf(kPico, "from machine import Pin\nfrom neopixel import NeoPixel\nimport time\np = NeoPixel(Pin(15), 12)\nb = Pin(14, Pin.IN, Pin.PULL_UP)\np.fill((9, 8, 7))\np.write()\ntime.sleep(0.3)\np.write()\ntime.sleep(5)\n");
        kit(r, Is::Ring, "U1", {}, "PLUG").part(Is::Switch, "S1", {{"on", 1.0}}).join("S1.1", "V5").join("S1.2", "PLUG").part(Is::Resistor, "R1", {{"ohms", 1000.0}}).join("R1.1", "PLUG").join("R1.2", "GND");
        Sheet s = r.done();
        Live  l;
        auto  look = [&](const char* when, std::uint32_t want) {
            const std::vector<std::uint32_t>& dots = l.device(placeOf(s, "U1"))->screen()->dots;
            if (dots.size() != 12 || !std::all_of(dots.begin(), dots.end(), [want](std::uint32_t c) { return c == want; })) bad += say(" lights %s: %06X;", when, dots.empty() ? 0u : static_cast<unsigned>(dots[0]));
        };
        l.window(0.05), l.update(s), l.run(0.1, kPatience), look("at first", 0x090807), partOf(s, "S1").put("on", 0.0), l.update(s), l.run(0.05, kPatience), look("without power", 0);
        partOf(s, "S1").put("on", 1.0), l.update(s), l.run(0.05, kPatience), look("with power again", 0), l.run(0.2, kPatience), look("told once more", 0x090807);
    }
    {
        BusRig r = rigOf(kPi, "import serial\ns = serial.Serial('/dev/serial0', 9600, timeout=0.2)\nprint(s.readline())\nfrom w1thermsensor import W1ThermSensor, NoSensorFoundError\ntry:\n    W1ThermSensor()\nexcept NoSensorFoundError as e:\n    print('none')\nimport spidev\ns = spidev.SpiDev()\ns.open(0, 0)\ns.max_speed_hz = 1000000\nprint(s.xfer2([1, 128, 0]))\n");
        Live   l;
        l.window(0.05), l.update(r.done()), l.run(6.0, kPatience);
        const std::string p = printedBy(l);
        if (p.find("b''\nnone\n[") != 0) bad += " nothing connected: '" + p + "';";
    }
    result(bad.empty(), "Sensors and lights that go away and come back", bad.empty() ? "a DHT22 and a DS18B20 that are unplugged: the errors of the real libraries, and afterwards right values again; lights start dark; empty wires say nothing" : bad.substr(1));
}

// Mistakes that people make with these parts.
void testKitMistakes() {
    Mistakes          m;
    const std::string white = "from machine import Pin\nfrom neopixel import NeoPixel\nimport time\np = NeoPixel(Pin(15), %d)\nwhile True:\n    p.fill((%d, %d, %d))\n    p.write()\n    time.sleep(0.01)\n    p.fill((0, 0, 0))\n    p.write()\n    time.sleep(0.01)\n";
    auto              colours = [&](int n, int v) { return say(white.c_str(), n, v, v, v); };
    const std::string damp = "from machine import Pin\nimport dht, time\nd = dht.DHT22(Pin(22))\nwhile True:\n    time.sleep(1.05)\n    try:\n        d.measure()\n    except OSError:\n        pass\n";
    {
        BusRig r = rigOf(kPico, colours(60, 255));
        kit(r, Is::Strip, "U1", {{"count", 60.0}});
        m.look("many lights at a USB socket", r.done(), "The supply of U1 has broken down", 0.2, false);
    }
    {
        BusRig r = rigOf(kPico, colours(12, 9));
        kit(r, Is::Ring, "U1");
        m.look("5 V lights, 3.3 V signals", r.done(), "U1 runs at 5", 0.05, false);
    }
    {
        BusRig r = rigOf(kPico, colours(12, 9));
        r.part(Is::Ring, "U1").join("U1.VCC", "V5").join("U1.GND", "GND").join("U1.DIN", "S").join("PC1.GP15", "ELSEWHERE");
        m.look("lights at another pin", r.done(), "sends colours at GP15, where nothing is connected", 0.05, false);
    }
    {
        BusRig r = rigOf(kPi, "import board, adafruit_dht, time\nd = adafruit_dht.DHT22(board.D4)\nwhile True:\n    time.sleep(1.1)\n    try:\n        d.measure()\n    except RuntimeError:\n        pass\n");
        kit(r, Is::Damp, "U1", {}, "V5");
        m.look("a sensor at 5 V", r.done(), "U1 lifts DATA to 5", 0.8, false);
    }
    {
        BusRig r = rigOf(kPico, damp);
        kit(r, Is::Damp, "U1", {{"pull", 0.0}});
        m.look("no pull-up", r.done(), "Nothing lifts DATA of U1", 0.8, true, [](const Live& l) { return partOf(const_cast<Sheet&>(l.sheet()), "U1").get("pull") > 1000.0; });
    }
    {
        BusRig r = rigOf(kPico, damp);
        r.part(Is::Damp, "U1").join("U1.VCC", "VDD").join("U1.GND", "GND").join("U1.DATA", "D");
        m.look("a sensor at another pin", r.done(), "asks at GP22, and nobody answers", 0.8, false);
    }
    {
        BusRig r = rigOf(kUno, "#include <DHT.h>\nDHT d(2, DHT22);\nvoid setup() { d.begin(); }\nvoid loop() { delay(1050); d.readTemperature(true, true); }\n");
        r.part(Is::Damp, "U1").join("U1.VCC", "GND").join("U1.GND", "GND").join("U1.DATA", "S");
        m.look("a sensor without a supply", r.done(), "U1 does not run", 0.8, false);
    }
    const std::string dots = "import max7219, time\nfrom machine import Pin, SPI\nd = max7219.Matrix8x8(SPI(0, sck=Pin(18), mosi=Pin(19), miso=Pin(16)), Pin(17), 1)\nwhile True:\n    d.show()\n    time.sleep(0.01)\n";
    {
        BusRig r = rigOf(kPico, dots);
        r.part(Is::Matrix, "U1").join("U1.VCC", "V5").join("U1.GND", "GND").join("U1.DIN", "MOSI").join("U1.CLK", "CLK").join("U1.CS", "DC");
        m.look("the wrong chip select", r.done(), "U1 is told something, and nothing comes of it", 0.05, false);
    }
    const std::string picture = "from machine import SPI, Pin\nfrom ST7735 import TFT\nimport time\nt = TFT(SPI(0, baudrate=20000000, sck=Pin(18), mosi=Pin(19), miso=Pin(16)), 20, 21, 17)\nt.initr()\nwhile True:\n    t.fillrect((10, 20), (30, 12), TFT.RED)\n    time.sleep(0.01)\n";
    for (int wrong : {0, 1}) {  // RES at ground; the light at ground
        BusRig r = rigOf(kPico, picture);
        r.part(Is::Tft, "U1").join("U1.VCC", "VDD").join("U1.GND", "GND").join("U1.SCK", "CLK").join("U1.MOSI", "MOSI").join("U1.CS", "CS").join("U1.DC", "DC").join("U1.RES", wrong ? "RES" : "GND").join("U1.BL", wrong ? "GND" : "VDD");
        m.look(wrong ? "a dark display" : "a display that sleeps", r.done(), "U1 is told something, and nothing comes of it", 0.4, false);
    }
    {
        BusRig r = rigOf(kPico, dots);
        r.part(Is::Matrix, "U1").join("U1.VCC", "V5").join("U1.GND", "GND").join("U1.DIN", "MOSI").join("U1.CLK", "DC").join("U1.CS", "CS").join("PC1.GP18", "ELSEWHERE");
        m.look("the clock elsewhere", r.done(), "its clock, GP18, leads nowhere", 0.05, false);
    }
    {
        BusRig r = rigOf(kPico, "from machine import UART, Pin\nimport time\nu = UART(1, 9600, tx=Pin(8), rx=Pin(9))\nwhile True:\n    u.write('hello')\n    time.sleep(0.01)\n");
        second(r, Is::Pico, "from machine import UART, Pin\nimport time\nu = UART(1, 9600, tx=Pin(8), rx=Pin(9))\nwhile True:\n    u.write('hello')\n    time.sleep(0.01)\n", "GP8=TXD GP9=RXD");
        m.look("TX to TX", r.done(), "PC1.GP8 and PC2.GP8 are joined, and both are outputs", 0.05, false);
    }
    {
        BusRig r = rigOf(kPico, "from machine import UART, Pin\nimport time\nu = UART(1, 9600, tx=Pin(8), rx=Pin(9))\nwhile True:\n    time.sleep(0.05)\n    u.read()\n");
        kit(r, Is::Gps, "U1", {{"baud", 2.0}});
        m.look("another speed", r.done(), "listens at GP9 with 9600 bits a second, and U1 speaks with 38400", 1.0, false);
    }
    {
        BusRig r = rigOf(kEsp, "void setup() { Serial2.begin(9600); }\nvoid loop() { Serial2.println(\"hello\"); delay(10); }\n", true);
        second(r, Is::Uno, "void setup() { Serial.begin(9600); }\nvoid loop() {}\n", "0=TXD 1=RXD");
        m.look("the ESP32's own pins", r.done(), "speaks at D25 with 9600 bits a second, and nothing is connected there", 0.05, false);
    }
    {
        BusRig r = rigOf(kPico, "from machine import UART, Pin\nimport time\nu = UART(1, 9600, tx=Pin(4), rx=Pin(5))\nwhile True:\n    time.sleep(0.05)\n    u.read()\n");
        kit(r, Is::Gps, "U1");
        m.look("nobody listens", r.done(), "U1 speaks to PC1.GP9, but the program does not listen there", 1.2, false);
    }
    {
        BusRig r = rigOf(kUno, "void setup() { Serial.begin(9600); pinMode(1, OUTPUT); }\nvoid loop() { digitalWrite(1, HIGH); Serial.println(1); delay(10); }\n");
        r.join("PC1.1", "OUT").part(Is::Resistor, "R1", {{"ohms", 330.0}}).join("R1.1", "OUT").join("R1.2", "LIT").part(Is::Led, "D1").join("D1.A", "LIT").join("D1.K", "GND");
        m.look("an LED at pin 1", r.done(), "belongs to Serial", 0.05, false);
    }
    // And what is right gives no warning.
    for (const KitTry& t : kitTries())
        for (int family = 0; family < 3; ++family) {
            Live l;
            l.window(0.05), l.update(kitSheet(t, family)), l.run(std::min(t.seconds, 1.4), kPatience);
            for (const Finding& f : review(l))
                if (f.level != Finding::Note) m.bad += std::string(" ") + t.name + " without a mistake: " + f.text + ";";
        }
    result(m.bad.empty(), "Mistakes with displays, lights and sensors are found", say("%d kinds found, %d of them mended; 33 circuits without a mistake get no warning%s", m.found, m.mended, m.bad.c_str()));
}

// The ready circuits with displays, lights and sensors: what they show against what is there.
void testKitExamples() {
    std::string bad;
    int         done = 0;
    auto        check = [&](const char* key, const char* what, double got, double want, double within) {
        ++done;
        if (!(std::fabs(got - want) <= within)) bad += say(" %s: %s %.6g instead of %.6g;", key, what, got, want);
    };
    auto last = [](const std::string& printed) {  // its last line
        const size_t end = printed.find_last_not_of('\n'), from = end == std::string::npos ? std::string::npos : printed.rfind('\n', end);
        return end == std::string::npos ? std::string() : printed.substr(from == std::string::npos ? 0 : from + 1, end - (from == std::string::npos ? 0 : from + 1) + 1);
    };
    {   // A rainbow of 24 colours: worked out here as the makers of the lights describe it, for every way it can be turned.
        Runner r("ring");
        const auto rainbow = [](int first, int k, int bright) {
            const int h = static_cast<int>((static_cast<long long>((first + k * 65536 / 24) & 0xffff) * 1530 + 32768) / 65536), up = h % 510 < 255 ? h % 510 : 510 - h % 510;
            const int six = h / 255 % 6, full = 255;
            const int c[3] = {six == 0 || six == 5 ? full : six == 1 || six == 4 ? up : 0, six == 1 || six == 2 ? full : six == 0 || six == 3 ? up : 0, six == 3 || six == 4 ? full : six == 2 || six == 5 ? up : 0};
            std::uint32_t all = 0;
            for (int v : c) all = all << 8 | static_cast<std::uint32_t>(static_cast<int>(std::pow(v / 255.0, 2.6) * 255.0 + 0.5) * (bright + 1) >> 8);
            return all;
        };
        r.go(1.7);
        const auto& dots = screenOf(r.l).dots;
        int         best = 99, turned = 0;
        for (int first = 0; first < 65536; first += 16) {
            int wrong = 0;
            for (int k = 0; k < 24; ++k) wrong += dots[static_cast<size_t>(k)] != rainbow(first, k, 2 + 613 * 88 / 1023) && dots[static_cast<size_t>(k)] != rainbow(first, k, 2 + 614 * 88 / 1023);
            if (wrong < best) best = wrong, turned = first;
        }
        check("ring", "lights with a wrong colour", best, 0, 0), check("ring", "ms since that picture", std::fmod(1700.0 * 16.0 - turned + 65536.0, 65536.0) / 16.0, 30.0, 30.0);
        // Darker by the knob: less current. The button: the comet, one light every 50 ms.
        const double full = r.l.amps(r.at("U1"), 0);
        r.put("RV1", "turn", 10.0), r.go(0.1);
        check("ring", "its current for the lights, darker by", (r.l.amps(r.at("U1"), 0) - 0.0192) / (full - 0.0192), 11.0 / 55.0, 0.03);
        r.put("RV1", "turn", 60.0), r.press("S1", true), r.go(0.1), r.press("S1", false), r.go(0.1);
        const auto head = [&] { return static_cast<int>(std::max_element(screenOf(r.l).dots.begin(), screenOf(r.l).dots.end()) - screenOf(r.l).dots.begin()); };
        const int  a    = head();
        r.go(0.5);
        check("ring", "lights that the comet has gone in half a second", (head() - a + 24) % 24, 10, 1);
        r.press("S1", true), r.go(0.1), r.press("S1", false), r.go(3.0);
        check("ring", "lights that the clock lights", static_cast<double>(std::count_if(screenOf(r.l).dots.begin(), screenOf(r.l).dots.end(), [](std::uint32_t c) { return c != 0; })), 2, 0);
    }
    {   // The running text, read at the banner's right end, column by column.
        static const char* const kText[7] = {
            ".###...#.....#####.....###..............#..#####....##...",
            "#...#.##.....#........#...#............##..#........##..#",
            "....#..#.....####.....#...............#.#..####........#.",
            "...#...#.........#....#..............#..#......#......#..",
            "..#....#.........#....#..............#####.....#.....#...",
            ".#.....#..##.#...#....#...#.............#..#...#....#..##",
            "#####.###.##..###......###..............#...###........##",
        };
        Runner                     r("banner");
        std::string                strip[7];
        std::vector<std::uint32_t> old, before;
        for (int k = 0; k < 2200; ++k, r.go(0.002)) {
            const Screen& s = screenOf(r.l);
            if (s.dots == before && s.dots != old) {
                old = s.dots;
                for (size_t y = 0; y < 7; ++y) strip[y] += old[y * 32 + 31] ? '#' : '.';
            }
            before = s.dots;
        }
        ++done;
        const size_t at = strip[0].find(kText[0]);
        for (int y = 0; y < 7; ++y)
            if (at == std::string::npos || strip[y].compare(at, std::strlen(kText[y]), kText[y]) != 0) bad += say(" banner: row %d of its text is '%s';", y, strip[y].c_str());
    }
    {   // Needle and number of the instrument. It lies on its side: its pins are to the left.
        Runner r("dial");
        auto   shows = [&](double volts) {
            const Screen& s = screenOf(r.l);
            Screen        cyan;
            cyan.w = 160, cyan.h = 128, cyan.dots.assign(160 * 128, 0);
            int needle = 0, near_ = 0;
            const double a = ckt::kPi * (1.0 + volts / 3.3);
            for (int y = 0; y < 128; ++y)
                for (int x = 0; x < 160; ++x) {
                    const std::uint32_t c = s.dots[static_cast<size_t>(x * 128 + 127 - y)];
                    cyan.dots[static_cast<size_t>(y * 160 + x)] = c == 0x00ffff ? 255 : 0;
                    if (c != 0xffff00) continue;
                    ++needle, near_ += std::fabs((x - 80) * std::sin(a) - (y - 72) * std::cos(a)) < 1.3;
                }
            check("dial", "V on the display", std::atof(readOff(cyan, 44, 82, 6, 2, 4).c_str()), volts, 0.012);
            check("dial", "dots of the needle", needle, 38.0 * std::max(std::fabs(std::cos(a)), std::fabs(std::sin(a))) + 1.0, 1.6), check("dial", "of them out of line", needle - near_, 0, 0);
        };
        r.go(1.2), shows(r.l.volts(r.at("RV1"), 2));
        r.put("RV1", "turn", 77.0), r.go(0.3), shows(r.l.volts(r.at("RV1"), 2));
    }
    {   // The warmest of three on the display; above 30 degrees the fan runs.
        Runner r("warmest");
        r.go(1.6);
        const std::string first = r.printed("PICO1");
        const auto        turns = [&] { return r.seen("M1", kSpeedRpm); };
        ++done;
        if (first.find("3 thermometers:") != 0 || last(first).find("24.0") == std::string::npos || screenOf(r.l, "U4").words != "24\xC2\xB0" "C") bad += " warmest: it says '" + last(first) + "' and shows '" + screenOf(r.l, "U4").words + "';";
        check("warmest", "rpm of the fan while it is cool", turns(), 0.0, 1.0);
        r.put("U3", "celsius", 34.6), r.go(2.5), ++done;
        if (last(r.printed("PICO1")).find("34.6") == std::string::npos || screenOf(r.l, "U4").words != "35\xC2\xB0" "C") bad += " warmest: later '" + last(r.printed("PICO1")) + "' and '" + screenOf(r.l, "U4").words + "';";
        if (!(turns() > 500.0)) bad += say(" warmest: the fan turns with %.0f rpm;", turns());
    }
    {   // On a straight way, a degree of latitude is 111.2 km long.
        Runner r("gps");
        r.go(4.7);
        const std::string words = last(r.printed("PI1"));
        const auto        n     = numbersIn(words);
        const double      speed = 42.0 / 3.6, seconds = n.size() > 2 ? n[2] : 0.0, north = speed * seconds * 0.5 / 111195.0, east = speed * seconds * std::sin(ckt::kPi / 3.0) / (111195.0 * std::cos(48.8584 * ckt::kPi / 180.0));
        if (n.size() < 6) bad += " gps: it prints '" + words + "';";
        else check("gps", "seconds after noon", seconds, 3.0, 1.0), check("gps", "degrees north", n[3], 48.8584 + north, 3e-5), check("gps", "degrees east", n[4], 2.2945 + east, 3e-5), check("gps", "km/h", n[5], 42.0, 0.15);
        check("gps", "km/h on the digits", std::atof(screenOf(r.l, "U2").words.c_str()), 42.0, 0.15);
    }
    {   // Question and answer between two computers.
        Runner     r("talk");
        const auto volts = [&] {
            const std::string p = last(r.printed("PI1"));
            return p.compare(0, 15, "The knob gives ") == 0 ? std::atof(p.c_str() + 15) : -1.0;
        };
        const auto knob = [&] { return 5.0 * r.l.volts(r.at("RV1"), 2) / r.l.volts(r.at("RV1"), 1); };
        r.go(0.8), check("talk", "V", volts(), knob(), 0.006), check("talk", "the Arduino's light", r.l.computer(r.at("UNO1"))->light(), 0.0, 0.0);
        r.put("RV1", "turn", 70.0), r.go(0.5), check("talk", "V", volts(), knob(), 0.006), check("talk", "the Arduino's light", r.l.computer(r.at("UNO1"))->light(), 1.0, 0.0);
    }
    result(bad.empty(), "Ready circuits with displays, lights and sensors show what is there", say("ring, banner, dial, warmest, gps, talk: %d values%s", done, bad.c_str()));
}

}  // namespace
