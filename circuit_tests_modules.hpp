// =============================================================================
//  circuit_tests_modules.hpp  -  checks of the buses that computers talk over,
//                                and of the modules that hang on them
// =============================================================================
//  A part of circuit_tests.cpp, whose helpers it uses. What goes over the wires is
//  read back from their voltages by a decoder that knows nothing of the simulator;
//  its times are held against the bus's specification (NXP UM10204), and what the
//  programs print against the values that the sensors were set to.
// =============================================================================
#pragma once

#include "circuit/font.hpp"
#include "circuit/modules.hpp"

namespace {

// A computer with modules on its bus. Labels join everything.
struct BusRig {
    Draft       d{"", ""};
    std::string data, clock, rail;
    int         y = -60;

    BusRig(Is board, const std::string& program, bool cpp = false) {
        Part& p = d.put(board, "PC1", 0, 0);
        p.text  = program;
        if (cpp) p.put("language", 1.0);
        const bool uno = board == Is::Uno || board == Is::Nano, pico = board == Is::Pico, esp = board == Is::Esp32;
        data  = uno ? "A4" : pico ? "GP4" : esp ? "D21" : "GPIO2";
        clock = uno ? "A5" : pico ? "GP5" : esp ? "D22" : "GPIO3";
        rail  = uno ? "5V" : "3V3";
        join("PC1." + rail, "VDD").join("PC1.GND", "GND").join("PC1." + data, "SDA").join("PC1." + clock, "SCL");
        join(pico ? "PC1.VBUS" : esp ? "PC1.VIN" : "PC1.5V", "V5");
    }
    BusRig& join(const std::string& pin, const std::string& net) {
        Spot at;
        if (!d.sheet.pinAt(pin, at)) d.trouble += " there is no pin " + pin;
        else if (net == "GND") d.ground(at.x, at.y);
        else d.label(net.c_str(), at.x, at.y);
        return *this;
    }
    BusRig& part(Is is, const char* name, Draft::Values values = {}) {
        d.put(is, name, 60, y, 0, values), y += 30;
        return *this;
    }
    BusRig& chip(Is is, const char* name, Draft::Values values = {}, const char* supply = "VDD") {
        const std::string n = name;
        return part(is, name, values).join(n + ".VCC", supply).join(n + ".GND", "GND").join(n + ".SDA", "SDA").join(n + ".SCL", "SCL");
    }
    Sheet done() {
        if (!d.trouble.empty()) result(false, "A circuit with a bus is drawn wrongly", d.trouble);
        return d.done();
    }
};

const char* const kMicro = "from machine import Pin, I2C\nimport time\ni2c = I2C(0, sda=Pin(4), scl=Pin(5), freq=400000)\n";
const char* const kPiBus = "import time, board\ni2c = board.I2C()\n";
// Of a sketch only what differs: what it includes and what it does once.
std::string sketchOf(const std::string& head, const std::string& body) {
    return "#include <Wire.h>\n" + head + "\nvoid show(double v) { Serial.print(v, 4); Serial.print(' '); }\nvoid setup() {\n  Serial.begin(115200);\n  Wire.begin();\n" + body + "\n}\nvoid loop() {}\n";
}
std::vector<double> numbersIn(const std::string& s) {
    std::vector<double> all;
    for (const char* p = s.c_str(); *p;) {
        const bool digit = std::isdigit(static_cast<unsigned char>(*p)) || (*p == '-' && std::isdigit(static_cast<unsigned char>(p[1])));
        if (digit && (p == s.c_str() || !std::isalnum(static_cast<unsigned char>(p[-1])))) {
            char* end = nullptr;
            all.push_back(std::strtod(p, &end)), p = end;
        } else {
            ++p;
        }
    }
    return all;
}
std::string printedBy(const Live& l) {
    const Computer* c = l.computer(placeOf(l.sheet(), "PC1"));
    std::string     s = c->program().printed();
    s                 = s.substr(0, s.find("(the program has ended)"));
    while (!s.empty() && (s.back() == '\n' || s.back() == ' ')) s.pop_back();
    return s + (c->mistake().text.empty() ? std::string() : say(" line %d: ", c->mistake().line) + c->mistake().text);
}

// ---- A logic analyser ------------------------------------------------------------------------------------------------------------
// It is given the voltages of the two wires and nothing else, and says what was said: S start, P stop, bytes in hex, each with a +
// if it was acknowledged, else with a -. And it keeps the shortest of each of the times that the specification limits.
struct Analyser {
    struct Point {
        double t, data, clock;  // s, V
    };
    std::string text;
    double      low = 1.0, high = 1.0, period = 1.0, startHold = 1.0, startSetup = 1.0, dataSetup = 1.0, stopSetup = 1.0, idle = 1.0, rise = 0.0;  // s

    Analyser(const std::vector<Point>& p, double volts) {
        struct Pass {
            double t;
            bool   clock, up, top;  // it passes 70 % of the supply, not 30 %
        };
        std::vector<Pass> all;
        for (size_t k = 0; k + 1 < p.size(); ++k)
            for (bool clock : {false, true})
                for (bool top : {false, true}) {
                    const double at = (top ? 0.7 : 0.3) * volts, a = clock ? p[k].clock : p[k].data, b = clock ? p[k + 1].clock : p[k + 1].data;
                    if ((a < at) != (b < at)) all.push_back({p[k].t + (p[k + 1].t - p[k].t) * (at - a) / (b - a), clock, b > a, top});
                }
        std::stable_sort(all.begin(), all.end(), [](const Pass& a, const Pass& b) { return a.t < b.t; });
        const double none  = -1.0;
        bool         c = true, d = true, begun = false, first = false;
        double       upAt = none, downAt = none, lastUp = none, changed = none, started = none, stopped = none, foot = none;
        std::vector<int> bits;
        auto             least = [none](double& of, double from, double to) {
            if (from > none) of = std::min(of, to - from);
        };
        for (const Pass& e : all) {
            if (e.clock && e.up && !e.top) {
                least(low, downAt, e.t), foot = e.t;
                if (begun) least(dataSetup, changed, e.t);
                changed = none;
            } else if (e.clock && e.up) {
                c = true, upAt = e.t, rise = std::max(rise, foot > none ? e.t - foot : 0.0);
                if (begun) least(period, lastUp, e.t), lastUp = e.t, bits.push_back(d);
            } else if (e.clock && e.top) {
                least(high, upAt, e.t);
                if (first) least(startHold, started, e.t), first = false;
            } else if (e.clock) {
                c = false, downAt = e.t, upAt = none;
                if (bits.size() == 9) {
                    int byte = 0;
                    for (int k = 0; k < 8; ++k) byte = 2 * byte + bits[static_cast<size_t>(k)];
                    text += say("%02X%c ", byte, bits[8] ? '-' : '+'), bits.clear();
                }
            } else if (e.up ? e.top : !e.top) {  // the data line has arrived
                d = e.up;
                if (!c) changed = e.t;
                else if (d) stopped = e.t;
                else started = e.t, first = true;
            } else if (c && !e.up) {  // it begins to fall while the clock is high
                if (begun) least(startSetup, upAt, e.t);
                else least(idle, stopped, e.t);
                text += "S ", begun = true, lastUp = none, bits.clear();
            } else if (c && e.up) {
                least(stopSetup, upAt, e.t), text += "P ", begun = false, lastUp = none, bits.clear();
            }
        }
        while (!text.empty() && text.back() == ' ') text.pop_back();
    }
};

// The voltages of the two wires while something goes on there, every 40 ns.
std::vector<Analyser::Point> wiresOf(Sheet s, double seconds, double& volts) {
    partOf(s, "PC1").put("buses", 1.0);
    auto start = [&](Live& l) { l.window(1e-3), l.update(s), l.window(1e-3); };
    const int pc = placeOf(s, "PC1");
    int       data = -1, clock = -1, rail = -1;
    {
        const std::vector<Pin>& pins = s.parts[static_cast<size_t>(pc)].kind().pins;
        for (size_t k = 0; k < pins.size(); ++k)
            for (const char* name : {"GP4", "D21", "GPIO2", "A4"})
                if (std::string(pins[k].name) == name) data = static_cast<int>(k);
        for (size_t k = 0; k < pins.size(); ++k)
            for (const char* name : {"GP5", "D22", "GPIO3", "A5"})
                if (std::string(pins[k].name) == name) clock = static_cast<int>(k);
        const Is is = s.parts[static_cast<size_t>(pc)].is;
        rail        = s.parts[static_cast<size_t>(pc)].kind().pin(is == Is::Uno || is == Is::Nano ? "5V" : "3V3");
    }
    // First with a coarse look, to find out when.
    std::vector<std::pair<double, double>> busy;
    Live                                   a;
    start(a);
    while (a.time() < seconds && a.error().empty()) {
        a.run(3e-6, kPatience);
        volts = a.volts(pc, rail);
        if (a.volts(pc, data) > 0.7 * volts && a.volts(pc, clock) > 0.7 * volts) continue;
        const double end = a.time() + 3e-5;  // (between two looks a clock may have gone down and up again: it goes on for a while)
        if (busy.empty() || a.time() > busy.back().second + 1e-5) busy.push_back({a.time() - 1e-5, end});
        else busy.back().second = end;
    }
    std::vector<Analyser::Point> all;
    Live                         b;
    start(b);
    for (const auto& [from, to] : busy) {
        if (from > b.time()) b.run(from - b.time(), kPatience);
        while (b.time() < to && b.error().empty()) b.run(4e-8, kPatience), all.push_back({b.time(), b.volts(pc, data), b.volts(pc, clock)});
    }
    return all;
}

// Four computers write two bytes into a memory and read them back. What the wires carried, and how quick it was.
void testWires() {
    struct Try {
        const char* name;
        Is          board;
        bool        cpp;
        double      hertz;
        std::string program;
    };
    const std::string cpp = "  Wire.beginTransmission(0x50); Wire.write(0x00); Wire.write(0x10); Wire.write(0x5A); Wire.write(0xC3);\n  Wire.endTransmission();\n  delay(12);\n"
                            "  Wire.beginTransmission(0x50); Wire.write(0x00); Wire.write(0x10); Wire.endTransmission(false);\n  Wire.requestFrom(0x50, 2);\n  show(Wire.read()); show(Wire.read());";
    const Try all[] = {{"Pico", Is::Pico, false, 4e5, std::string(kMicro) + "i2c.writeto(0x50, bytes([0x00, 0x10, 0x5A, 0xC3]))\ntime.sleep_ms(12)\nprint(*i2c.readfrom_mem(0x50, 0x0010, 2, addrsize=16))\n"},
                       {"Raspberry Pi", Is::Pi4, false, 1e5,
                        "import time\nfrom smbus2 import SMBus, i2c_msg\nb = SMBus(1)\nb.write_i2c_block_data(0x50, 0x00, [0x10, 0x5A, 0xC3])\ntime.sleep(0.012)\nr = i2c_msg.read(0x50, 2)\n"
                        "b.i2c_rdwr(i2c_msg.write(0x50, [0x00, 0x10]), r)\nprint(*list(r))\n"},
                       {"Uno", Is::Uno, false, 1e5, sketchOf("", cpp)},
                       {"ESP32", Is::Esp32, true, 4e5, sketchOf("", "  Wire.setClock(400000);\n" + cpp)}};
    std::string bad, told;
    const std::string want = "S A0+ 00+ 10+ 5A+ C3+ P S A0+ 00+ 10+ S A1+ 5A+ C3- P";
    for (const Try& t : all) {
        BusRig r(t.board, t.program, t.cpp);
        r.chip(Is::Memory, "U1");
        Sheet  s     = r.done();
        double volts = 0.0;
        // Until the program has done its work.
        Live l;
        partOf(s, "PC1").put("buses", 1.0), l.window(1e-3), l.update(s), l.window(1e-3);
        while (l.time() < 0.6 && numbersIn(printedBy(l)).size() < 2) l.run(1e-3, kPatience);
        const std::vector<double> n = numbersIn(printedBy(l));
        if (n.size() != 2 || n[0] != 0x5a || n[1] != 0xc3) bad += say(" %s read '%s';", t.name, printedBy(l).c_str());
        const std::vector<Analyser::Point> seen = wiresOf(s, l.time() + 1e-3, volts);
        const Analyser                     a(seen, volts);
        if (a.text != want) bad += say(" %s: the wires say %s;", t.name, a.text.c_str());
        // UM10204, table 10: standard mode, up to 100 kHz, and fast mode, up to 400 kHz.
        const bool fast = t.hertz > 1.5e5;
        auto       holds = [&](const char* what, double got, double limit) {
            if (got < limit - 3e-8) bad += say(" %s: %s %.2f us, the least is %.2f;", t.name, what, got * 1e6, limit * 1e6);
        };
        holds("clock period", a.period, 1.0 / t.hertz), holds("clock low", a.low, fast ? 1.3e-6 : 4.7e-6), holds("clock high", a.high, fast ? 0.6e-6 : 4.0e-6), holds("start hold", a.startHold, fast ? 0.6e-6 : 4.0e-6);
        holds("repeated start set-up", a.startSetup, fast ? 0.6e-6 : 4.7e-6), holds("data set-up", a.dataSetup, fast ? 0.1e-6 : 0.25e-6), holds("stop set-up", a.stopSetup, fast ? 0.6e-6 : 4.0e-6), holds("bus free", a.idle, fast ? 1.3e-6 : 4.7e-6);
        if (a.rise > (fast ? 0.3e-6 : 1.0e-6)) bad += say(" %s: it takes %.2f us to rise;", t.name, a.rise * 1e6);
        told += say("%s %.0f kHz, ", t.name, 1e-3 / a.period);
    }
    // The lines rise as resistors charge what hangs on them: from 30 to 70 % in ln(7/3) R C.
    double error = 0.0;
    for (double farads : {47e-12, 100e-12, 220e-12}) {
        BusRig r(Is::Pico, std::string(kMicro) + "i2c.writeto(0x50, b'')\n");
        r.chip(Is::Memory, "U1", {{"pull", 2200.0}}).part(Is::Capacitor, "C1", {{"farads", farads}, {"esr", 0.0}}).join("C1.1", "SCL").join("C1.2", "GND");
        double                             volts = 0.0;
        const std::vector<Analyser::Point> seen  = wiresOf(r.done(), 2e-3, volts);
        const Analyser                     a(seen, volts);
        const double   ohms = 1.0 / (1.0 / 2200.0 + 1.0 / 50e3), want2 = std::log(7.0 / 3.0) * ohms * (farads + 15e-12 + 5e-12);
        error = std::max(error, std::fabs(a.rise / want2 - 1.0));
    }
    if (error > 0.04) bad += say(" the lines rise %.1f %% off;", error * 100.0);
    result(bad.empty(), "What goes over the wires of a bus", say("%sthe same 13 bytes and marks from all; the times keep to the specification; the lines rise as R and C say, within %.1f %%%s", told.c_str(), error * 100.0, bad.c_str()));
}

// ---- Twelve modules, three languages --------------------------------------------------------------------------------------------------
struct ModuleTry {
    const char* name;
    Is          is;
    std::function<void(BusRig&)> rest;  // what is joined to it besides the bus
    std::vector<std::pair<const char*, double>> set;
    double      seconds;
    std::string programs[3];            // Raspberry Pi, Pico, Uno
    std::function<std::string(const Live&, const std::vector<double>&)> well;  // what is wrong
};
std::vector<ModuleTry> moduleTries() {
    auto are = [](std::vector<std::pair<double, double>> want) {
        return [want](const Live&, const std::vector<double>& got) {
            std::string bad;
            for (size_t k = 0; k < want.size(); ++k)
                if (k >= got.size() || !(std::fabs(got[k] - want[k].first) <= want[k].second)) bad += say(" %.5g instead of %.5g", k < got.size() ? got[k] : NAN, want[k].first);
            return bad;
        };
    };
    const std::string pi = kPiBus, micro = kMicro;
    const double      g = 9.80665, roll = 30.0 * kPi / 180.0, pitch = 10.0 * kPi / 180.0;
    const auto        plain = [](BusRig&) {};
    return {
        {"BME280", Is::Climate, plain, {{"celsius", 23.4}, {"percent", 56.0}, {"hpa", 987.0}}, 0.4,
         {pi + "from adafruit_bme280 import basic as adafruit_bme280\ns = adafruit_bme280.Adafruit_BME280_I2C(i2c, address=0x76)\nprint(s.temperature, s.relative_humidity, s.pressure)\n",
          micro + "from bme280_float import BME280\nt, p, h = BME280(i2c=i2c).read_compensated_data()\nprint(t, h, p / 100)\n",
          sketchOf("#include <Adafruit_BME280.h>\nAdafruit_BME280 bme;", "  bme.begin(0x76); show(bme.readTemperature()); show(bme.readHumidity()); show(bme.readPressure() / 100);")},
         are({{23.4, 0.15}, {56.0, 0.6}, {987.0, 0.4}})},
        {"MPU-6050", Is::Motion, plain, {{"roll", 30.0}, {"pitch", 10.0}, {"wz", 90.0}}, 0.6,
         {pi + "from adafruit_mpu6050 import MPU6050\ns = MPU6050(i2c)\ntime.sleep(0.05)\nprint(*s.acceleration, *s.gyro)\n",
          micro + "from imu import MPU6050\ns = MPU6050(i2c)\ntime.sleep(0.05)\nprint(*[9.80665 * v for v in s.accel.xyz], *[0.01745329 * v for v in s.gyro.xyz])\n",
          sketchOf("#include <Adafruit_MPU6050.h>\nAdafruit_MPU6050 mpu;", "  mpu.begin(); delay(50);\n  sensors_event_t a, r, t;\n  mpu.getEvent(&a, &r, &t);\n  show(a.acceleration.x); show(a.acceleration.y); show(a.acceleration.z); show(r.gyro.x); show(r.gyro.y); show(r.gyro.z);")},
         are({{-g * std::sin(pitch), 0.15}, {g * std::cos(pitch) * std::sin(roll), 0.15}, {g * std::cos(pitch) * std::cos(roll), 0.15}, {0.0, 0.01}, {0.0, 0.01}, {0.5 * kPi, 0.01}})},
        {"BH1750", Is::Lux, plain, {{"lux", 432.0}}, 0.6,
         {pi + "import adafruit_bh1750\nprint(adafruit_bh1750.BH1750(i2c).lux)\n", micro + "from bh1750 import BH1750\nprint(BH1750(i2c).luminance(BH1750.ONCE_HIRES_1))\n",
          sketchOf("#include <BH1750.h>\nBH1750 light;", "  light.begin(); delay(200); show(light.readLightLevel());")},
         are({{432.0, 3.0}})},
        {"DS3231", Is::Clock, plain, {}, 2.0,  // (into a leap day)
         {pi + "import adafruit_ds3231\nr = adafruit_ds3231.DS3231(i2c)\nr.datetime = time.struct_time((2028, 2, 28, 23, 59, 59, 0, -1, -1))\ntime.sleep(1.5)\nt = r.datetime\nprint(t.tm_year, t.tm_mon, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec)\n",
          micro + "from ds3231 import DS3231\nd = DS3231(i2c)\nd.datetime((2028, 2, 28, 0, 23, 59, 59, 0))\ntime.sleep(1.5)\nt = d.datetime()\nprint(t[0], t[1], t[2], t[4], t[5], t[6])\n",
          sketchOf("#include <RTClib.h>\nRTC_DS3231 rtc;", "  rtc.begin(); rtc.adjust(DateTime(2028, 2, 28, 23, 59, 59)); delay(1500);\n  DateTime n = rtc.now();\n  show(n.year()); show(n.month()); show(n.day()); show(n.hour()); show(n.minute()); show(n.second());")},
         are({{2028.0, 0.0}, {2.0, 0.0}, {29.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}})},
        {"ADS1115", Is::Volts16, [](BusRig& r) { r.part(Is::Supply, "V1", {{"volts", 1.234}}).join("V1.+", "IN").join("V1.-", "GND").join("U1.A0", "IN"); }, {}, 0.4,
         {pi + "import adafruit_ads1x15.ads1115 as ADS\nfrom adafruit_ads1x15.analog_in import AnalogIn\nprint(AnalogIn(ADS.ADS1115(i2c), ADS.P0).voltage)\n",
          micro + "from ads1x15 import ADS1115\na = ADS1115(i2c, address=0x48, gain=1)\nprint(a.raw_to_v(a.read(rate=4, channel1=0)))\n",
          sketchOf("#include <Adafruit_ADS1X15.h>\nAdafruit_ADS1115 ads;", "  ads.begin(); ads.setGain(GAIN_ONE); show(ads.computeVolts(ads.readADC_SingleEnded(0)));")},
         are({{1.234, 3e-4}})},
        {"INA219", Is::Power,
         [](BusRig& r) { r.part(Is::Supply, "V1", {{"volts", 5.0}}).join("V1.+", "IN").join("V1.-", "GND").join("U1.VIN+", "IN").join("U1.VIN-", "OUT").part(Is::Resistor, "R1", {{"ohms", 10.0}, {"watts", 5.0}}).join("R1.1", "OUT").join("R1.2", "GND"); }, {}, 0.4,
         {pi + "from adafruit_ina219 import INA219\ns = INA219(i2c)\nprint(s.bus_voltage, s.current / 1000)\n", micro + "from ina219 import INA219\ns = INA219(0.1, i2c)\ns.configure()\nprint(s.voltage(), s.current() / 1000)\n",
          sketchOf("#include <Adafruit_INA219.h>\nAdafruit_INA219 meter;", "  meter.begin(); show(meter.getBusVoltage_V()); show(meter.getCurrent_mA() / 1000);")},
         are({{5.0 * 10.0 / 10.11, 0.009}, {5.0 / 10.11, 0.0015}})},
        {"MCP4725", Is::Dac12, [](BusRig& r) { r.part(Is::Resistor, "R1", {{"ohms", 10e3}}).join("R1.1", "OUT").join("R1.2", "GND").join("U1.OUT", "OUT"); }, {}, 0.3,
         {pi + "import adafruit_mcp4725\nadafruit_mcp4725.MCP4725(i2c, address=0x62).raw_value = 3000\n", micro + "from mcp4725 import MCP4725\nMCP4725(i2c, 0x62).write(3000)\n",
          sketchOf("#include <Adafruit_MCP4725.h>\nAdafruit_MCP4725 dac;", "  dac.begin(0x62); dac.setVoltage(3000, false);")},
         [](const Live& l, const std::vector<double>&) {
             const int    u = placeOf(l.sheet(), "U1");
             const double out = l.volts(u, 4), want = l.volts(u, 0) * 3000.0 / 4096.0;
             return std::fabs(out - want) < 0.003 ? std::string() : say(" %.4f V at its output instead of %.4f", out, want);
         }},
        {"PCF8574", Is::Expander, [](BusRig& r) { r.join("U1.P0", "A").join("U1.P4", "A").join("U1.P1", "B").join("U1.P5", "B"); }, {}, 0.3,
         {pi + "from smbus2 import SMBus\nb = SMBus(1)\nb.write_byte(0x20, 0xFE)\nprint(b.read_byte(0x20))\n", micro + "from pcf8574 import PCF8574\np = PCF8574(i2c, 0x20)\np.port = 0xFE\nprint(p.port)\n",
          sketchOf("", "  Wire.beginTransmission(0x20); Wire.write(0xFE); Wire.endTransmission(); Wire.requestFrom(0x20, 1); show(Wire.read());")},
         are({{0xEE, 0.0}})},
        {"PCA9685", Is::Servos16, [](BusRig& r) { r.join("U1.3", "OUT").part(Is::Probe, "PULSE").join("PULSE.", "OUT"); }, {}, 0.5,
         {pi + "from adafruit_servokit import ServoKit\nkit = ServoKit(channels=16)\nkit.servo[3].angle = 90\n", micro + "from pca9685 import PCA9685\np = PCA9685(i2c)\np.freq(50)\np.duty(3, 307)\n",
          sketchOf("#include <Adafruit_PWMServoDriver.h>\nAdafruit_PWMServoDriver pwm;", "  pwm.begin(); pwm.setPWMFreq(50); pwm.setPWM(3, 0, 307);")},
         [](const Live& l, const std::vector<double>&) {
             const Record::Figures f     = figuresOf(l, "V(OUT)", 0.2);
             const double          pulse = f.high > 0.0 && f.hertz > 0.0 ? f.mean / f.high / f.hertz : 0.0;
             return std::fabs(f.hertz - 50.0) < 1.0 && std::fabs(pulse - 1.5e-3) < 3e-5 ? std::string() : say(" pulses of %.4f ms at %.2f Hz", pulse * 1e3, f.hertz);
         }},
        {"AT24C256", Is::Memory, plain, {}, 0.3,
         {pi + "from smbus2 import SMBus\nb = SMBus(1)\nb.write_i2c_block_data(0x50, 0x01, [0x23, 11, 22, 33, 44])\ntime.sleep(0.01)\nb.write_byte_data(0x50, 0x01, 0x23)\nprint(*[b.read_byte(0x50) for _ in range(4)])\n",
          micro + "i2c.writeto_mem(0x50, 0x0123, bytes([11, 22, 33, 44]), addrsize=16)\ntime.sleep_ms(10)\nprint(*i2c.readfrom_mem(0x50, 0x0123, 4, addrsize=16))\n",
          sketchOf("", "  Wire.beginTransmission(0x50); Wire.write(1); Wire.write(0x23);\n  for (byte v = 11; v < 50; v += 11) Wire.write(v);\n  Wire.endTransmission(); delay(10);\n"
                       "  Wire.beginTransmission(0x50); Wire.write(1); Wire.write(0x23); Wire.endTransmission();\n  Wire.requestFrom(0x50, 4);\n  while (Wire.available()) show(Wire.read());")},
         are({{11.0, 0.0}, {22.0, 0.0}, {33.0, 0.0}, {44.0, 0.0}})},
        {"SSD1306", Is::Oled, plain, {}, 0.6,
         {pi + "import adafruit_ssd1306\no = adafruit_ssd1306.SSD1306_I2C(128, 64, i2c)\no.fill(0)\no.fill_rect(10, 20, 30, 12, 1)\no.show()\n",
          micro + "from ssd1306 import SSD1306_I2C\no = SSD1306_I2C(128, 64, i2c)\no.fill(0)\no.fill_rect(10, 20, 30, 12, 1)\no.show()\n",
          sketchOf("#include <Adafruit_GFX.h>\n#include <Adafruit_SSD1306.h>\nAdafruit_SSD1306 o(128, 64, &Wire, -1);", "  o.begin(SSD1306_SWITCHCAPVCC, 0x3C); o.clearDisplay(); o.fillRect(10, 20, 30, 12, SSD1306_WHITE); o.display();")},
         [](const Live& l, const std::vector<double>&) {
             const Screen* s     = l.device(placeOf(l.sheet(), "U1"))->screen();
             int           wrong = 0;
             for (size_t k = 0; s && k < s->dots.size(); ++k) {
                 const int  x = static_cast<int>(k) % s->w, y = static_cast<int>(k) / s->w;
                 wrong += (s->dots[k] > 0) != (x >= 10 && x < 40 && y >= 20 && y < 32);
             }
             return s && s->dots.size() == 128 * 64 && !wrong ? std::string() : say(" %d dots are wrong", wrong);
         }},
        {"HD44780", Is::TextLcd, plain, {}, 0.6,
         {"from RPLCD.i2c import CharLCD\nl = CharLCD('PCF8574', 0x27)\nl.write_string('Temp: 21.5')\nl.cursor_pos = (1, 4)\nl.write_string('ok')\n",
          micro + "from pico_i2c_lcd import I2cLcd\nl = I2cLcd(i2c, 0x27, 2, 16)\nl.putstr('Temp: 21.5')\nl.move_to(4, 1)\nl.putstr('ok')\n",
          sketchOf("#include <LiquidCrystal_I2C.h>\nLiquidCrystal_I2C l(0x27, 16, 2);", "  l.init(); l.backlight(); l.print(\"Temp: 21.5\"); l.setCursor(4, 1); l.print(\"ok\");")},
         [](const Live& l, const std::vector<double>&) {
             const Screen* s = l.device(placeOf(l.sheet(), "U1"))->screen();
             return s && s->words == "Temp: 21.5      \n    ok          " ? std::string() : " it shows '" + (s ? s->words : std::string()) + "'";
         }},
    };
}
Sheet moduleSheet(const ModuleTry& t, int family) {
    static const Is kBoards[3] = {Is::Pi4, Is::Pico, Is::Uno};
    BusRig          r(kBoards[family], t.programs[family]);
    r.chip(t.is, "U1", {}, t.is == Is::TextLcd ? "V5" : "VDD");
    for (const auto& [key, v] : t.set)
        if (!partOf(r.d.sheet, "U1").put(key, v)) r.d.trouble += std::string(" no value ") + key;
    t.rest(r);
    return r.done();
}
void testModules(int family) {
    static const char* const kFamilies[3] = {"a Raspberry Pi in Python", "a Pico in MicroPython", "an Arduino Uno in C++"};
    std::string bad, names;
    for (const ModuleTry& t : moduleTries()) {
        Live l;
        l.window(0.2), l.update(moduleSheet(t, family)), l.run(t.seconds, kPatience);
        const std::string printed = printedBy(l), wrong = l.error().empty() ? t.well(l, numbersIn(printed)) : " " + l.error();
        const bool        ends    = l.computer(placeOf(l.sheet(), "PC1"))->mistake().text.empty();
        if (!wrong.empty() || !ends) bad += std::string(" ") + t.name + ":" + wrong + " (it printed '" + printed.substr(0, 200) + "');";
        names += (names.empty() ? "" : ", ") + std::string(t.name);
    }
    result(bad.empty(), family == 0 ? "Twelve modules at a Raspberry Pi" : family == 1 ? "Twelve modules at a Pico" : "Twelve modules at an Arduino", (bad.empty() ? names + ": what they measure and show is what " + kFamilies[family] + " reads and says" : bad.substr(1)));
}

// A conversation that has gone over the wires once may be repeated in one go. That must change nothing but the effort.
void testQuickBuses() {
    std::string bad;
    long long   steps[2] = {};
    int         done = 0;
    double      worst = 0.0;
    for (const ModuleTry& t : moduleTries()) {
        if (t.is == Is::Clock || t.is == Is::Servos16) continue;  // (long, and with nothing to print)
        const int   family = done % 3;
        Sheet       s      = moduleSheet(t, family);
        std::string said[2];
        double      ends[2] = {};
        for (int slow : {0, 1}) {
            partOf(s, "PC1").put("buses", slow);
            partOf(s, "PC1").text = t.programs[family];
            Live l;
            l.window(0.2), l.update(s), l.window(0.2);
            const Program& p = l.computer(placeOf(s, "PC1"))->program();
            // (What it says, and when it is done with it; a sketch goes on for ever, in an empty loop.)
            while (l.time() < t.seconds && !p.over() && l.error().empty()) {
                l.run(0.01, kPatience);
                if (said[slow] != printedBy(l)) said[slow] = printedBy(l), ends[slow] = l.time();
            }
            if (p.over()) ends[slow] = p.clock();
            steps[slow] += l.engine()->steps();
            const std::string wrong = t.well(l, numbersIn(said[slow]));
            if (!wrong.empty()) bad += std::string(" ") + t.name + (slow ? " edge by edge:" : " quickly:") + wrong + ";";
        }
        if (family < 2) worst = std::max(worst, std::fabs(ends[0] / ends[1] - 1.0));
        ++done;
    }
    if (worst > 0.01) bad += say(" it takes %.2f %% longer or shorter;", worst * 100.0);
    result(bad.empty() && steps[0] < steps[1], "Repeated conversations in one go", bad.empty() ? say("%d programs give the same as edge by edge, and take as long, within %.2f %%, with %lld steps instead of %lld", done, worst * 100.0, steps[0], steps[1]) : bad.substr(1));
}

// The very first thing said is long, and thousands of bytes are asked for at once.
void testLongTalks() {
    const char* const kLong = "i2c.writeto(80, bytes([0, 0]) + bytes(range(64)))\ntime.sleep_ms(6)\ni2c.writeto(80, bytes([0, 0]))\nt = time.ticks_us()\nb = i2c.readfrom(80, 3000)\n"
                              "print(time.ticks_us() - t, len(b), sum(b), b[0], b[63], b[64], b[2999], bytes(b[:64]) == bytes(range(64)))\n";
    std::string bad;
    double      took[2] = {};
    for (int slow : {0, 1}) {
        BusRig r(Is::Pico, std::string(kMicro) + kLong);
        Sheet  s = r.chip(Is::Memory, "U1").done();
        partOf(s, "PC1").put("buses", slow);
        Live l;
        l.window(0.2), l.update(s), l.window(0.2);
        for (int k = 0; k < 40 && !l.computer(placeOf(s, "PC1"))->program().over(); ++k) l.run(0.01, kPatience);
        const std::string said = printedBy(l);
        took[slow]             = said.empty() ? 0.0 : std::strtod(said.c_str(), nullptr);
        if (said.find(" 3000 750696 0 63 255 255 True") == std::string::npos) bad += std::string(slow ? " edge by edge: " : " in one go: ") + said;
    }
    // Nine bits for each byte and for the address, at 400 kHz.
    const double least = 3001.0 * 9.0 / 0.4;
    if (took[0] < least || took[0] > 1.1 * least || std::fabs(took[0] / took[1] - 1.0) > 0.01) bad += say(" it takes %.0f and %.0f us", took[0], took[1]);
    result(bad.empty(), "Long conversations, the first one too", bad.empty() ? say("3000 bytes from a memory in %.1f ms, or %.1f ms edge by edge; the bits alone take %.1f", took[0] / 1000.0, took[1] / 1000.0, least / 1000.0) : bad.substr(1));
}

// Nobody there, a wire that comes off, a short circuit: the programs hear of it as on a real computer, and it passes.
void testBusFaults() {
    std::string bad;
    auto        prints = [&](const char* name, Is board, const std::string& program, const char* want) {
        BusRig r(board, program);
        r.chip(Is::Expander, "U1");
        Live l;
        l.window(0.05), l.update(r.done()), l.run(0.3, kPatience);
        const std::string got = printedBy(l);
        if (got != want) bad += std::string(" ") + name + ": '" + got + "' instead of '" + want + "';";
    };
    prints("smbus2", Is::Pi4, "from smbus2 import SMBus\nb = SMBus(1)\ntry:\n    b.read_byte_data(0x40, 0)\nexcept OSError as e:\n    print(e.errno, e)\n", "121 [Errno 121] Remote I/O error");
    prints("Blinka", Is::Pi4, std::string(kPiBus) + "from adafruit_bme280 import basic\ntry:\n    basic.Adafruit_BME280_I2C(i2c)\nexcept ValueError as e:\n    print(e)\n", "No I2C device at address: 0x77");
    prints("MicroPython", Is::Pico, std::string(kMicro) + "try:\n    i2c.readfrom(0x40, 1)\nexcept OSError as e:\n    print(e)\nprint(i2c.scan())\n", "[Errno 5] EIO\n[32]");
    prints("Wire", Is::Uno, sketchOf("", "  Wire.beginTransmission(0x40); Serial.print(Wire.endTransmission()); Serial.print(Wire.requestFrom(0x40, 1)); Serial.print(Wire.read());\n  Wire.beginTransmission(0x20); Serial.print(Wire.endTransmission());"), "20-10");
    // Two switches: one in the data line, one from it to ground.
    BusRig r(Is::Pico, std::string(kMicro) + "p = Pin(15, Pin.IN)\nwhile True:\n    try:\n        print(*i2c.readfrom(0x20, 1))\n    except OSError as e:\n        print(-e.errno)\n    time.sleep_ms(5)\n");
    r.part(Is::Expander, "U1").join("U1.VCC", "VDD").join("U1.GND", "GND").join("U1.SCL", "SCL").join("U1.SDA", "FAR");
    r.part(Is::Switch, "S1", {{"on", 1.0}}).join("S1.1", "SDA").join("S1.2", "FAR").part(Is::Switch, "S2").join("S2.1", "SDA").join("S2.2", "GND");
    Sheet s = r.done();
    Live  l;
    l.window(0.05), l.update(s);
    std::string heard;
    auto        phase = [&](const char* part, double on) {
        partOf(s, part).put("on", on), l.update(s), l.run(0.08, kPatience);  // (the first moments still belong to what was before)
        const size_t was = numbersIn(printedBy(l)).size();
        l.run(0.05, kPatience);
        const std::vector<double> n = numbersIn(printedBy(l));
        heard += say(" %.0f", n.size() > was ? n.back() : NAN);
    };
    phase("S1", 1.0), phase("S1", 0.0), phase("S1", 1.0), phase("S2", 1.0), phase("S2", 0.0);
    if (heard != " 255 -5 255 -5 255") bad += " a line comes off, and a short circuit:" + heard + ";";
    result(bad.empty(), "Faults of a bus", bad.empty() ? "a call that nobody answers, a line that comes off, a short circuit: the errors of the real libraries, and afterwards it works again" : bad.substr(1));
}

// The circuit becomes another one amid a conversation. What was handed over to a chip in one go then goes over the wires once more,
// and exactly as many bytes come back.
void testChangesAmid() {
    BusRig r(Is::Pi4, "import spidev\ns = spidev.SpiDev()\ns.open(0, 0)\ns.max_speed_hz = 1000000\nsay = [1, 128] + [0] * 40\nfirst, n = s.xfer2(say), 0\nprint(len(first), (first[1] & 3) << 8 | first[2], first[3], first[4], sum(first[5:]))\n"
                      "while True:\n    a = s.xfer2(say)\n    n += 1\n    if a != first:\n        print(-1, len(a))\n    if n % 100 == 0:\n        print(n)\n");
    r.part(Is::Adc, "U1").join("U1.VDD", "VDD").join("U1.VREF", "VDD").join("U1.AGND", "GND").join("U1.DGND", "GND").join("U1.CH0", "VDD");
    r.join("U1.CLK", "SCK").join("U1.DIN", "MOSI").join("U1.DOUT", "MISO").join("U1.CS", "CS").join("PC1.GPIO11", "SCK").join("PC1.GPIO10", "MOSI").join("PC1.GPIO9", "MISO").join("PC1.GPIO8", "CS");
    r.part(Is::Resistor, "R1").join("R1.1", "VDD").join("R1.2", "GND");
    Sheet with = r.done(), without = with;
    without.parts.erase(without.parts.begin() + without.named("R1"));
    Live l;
    l.window(0.02), l.update(with), l.run(0.02, kPatience);
    for (int k = 0; k < 150; ++k) l.update(k % 2 ? with : without), l.run(4e-4 + 7e-6 * k, kPatience);
    const std::string         said = printedBy(l);
    const std::vector<double> n    = numbersIn(said);
    const bool                fine = said.compare(0, 19, "42 1023 255 128 0\n1") == 0 && n.back() >= 100.0 && *std::min_element(n.begin(), n.end()) >= 0.0;
    result(fine, "A change of the circuit amid a conversation", fine ? say("150 changes during %.0f conversations: every byte is there, once", n.back()) : said.substr(0, 300) + l.error());
}

// Ctrl+C comes in the middle of a conversation, and the program goes on: the next conversation has to be understood as well.
void testStopAmid() {
    BusRig r(Is::Pico, std::string(kMicro) + "n = 0\nwhile True:\n    try:\n        while True:\n            i2c.readfrom_mem(0x68, 0x3b, 6)\n            n += 1\n"
                                             "    except KeyboardInterrupt:\n        print(i2c.readfrom_mem(0x68, 0x75, 1)[0], n > 0)\n");
    r.chip(Is::Motion, "U1");
    Live l;
    l.window(0.02), l.update(r.done()), l.run(0.02, kPatience);
    const int times = 40;
    for (int k = 0; k < times; ++k) {
        if (Computer* const c = l.computer(placeOf(l.sheet(), "PC1"))) c->interrupt();
        l.run(0.004 + 3.7e-5 * k, kPatience);  // (each time at another moment of a conversation)
    }
    const std::string said = printedBy(l);
    int               good = 0;
    for (size_t k = said.find("104 True"); k != std::string::npos; k = said.find("104 True", k + 1)) ++good;
    const bool fine = good == times && said.size() == static_cast<size_t>(times) * 9 - 1;
    result(fine, "Ctrl+C amid a conversation, and the program goes on", fine ? say("%d times, at other moments of it: the next conversation is answered each time", times) : said.substr(0, 300) + l.error());
}

// The formulas of the BME280 with the numbers of its maker's example (BMP280 data sheet, 3.12).
void testBosch() {
    const BoschTrim b;
    const double    celsius = b.celsius(519888), pascals = b.pressure(415148, b.fine(519888));
    result(std::fabs(celsius - 25.08) < 0.005 && std::fabs(pascals - 100653.27) < 0.05, "A sensor's numbers become degrees and pascals", say("%.4f \xC2\xB0" "C and %.2f Pa, as in the maker's example (25.08, 100653.27)", celsius, pascals));
}

// Mistakes that people make with a bus.
void testBusMistakes() {
    Mistakes          m;
    const std::string calls = std::string(kMicro) + "while True:\n    try:\n        i2c.readfrom(0x%02x, 1)\n    except OSError:\n        pass\n    time.sleep_ms(5)\n";
    auto              calling = [&](int address) { return say(calls.c_str(), address); };
    auto              pico    = [&](int address) { return BusRig(Is::Pico, calling(address)); };
    m.look("two of one address", pico(0x20).chip(Is::Expander, "U1").chip(Is::Expander, "U2").done(), "both answer at 0x20", 0.05, true, [](const Live& l) { return addressOf(l.device(placeOf(l.sheet(), "U2"))) == 0x21 || addressOf(l.device(placeOf(l.sheet(), "U1"))) == 0x21; });
    m.look("a clock and a motion sensor", pico(0x68).chip(Is::Motion, "U1").chip(Is::Clock, "U2").done(), "both answer at 0x68", 0.05, false);
    m.look("nobody answers", pico(0x3d).chip(Is::Oled, "U1").done(), "calls 0x3D, and nobody answers", 0.05, true, [](const Live& l) { return addressOf(l.device(placeOf(l.sheet(), "U1"))) == 0x3d; });
    m.look("no pull-ups", pico(0x20).chip(Is::Expander, "U1", {{"pull", 0.0}}).done(), "Only the weak pull-ups", 0.05, true, [](const Live& l) { return partOf(const_cast<Sheet&>(l.sheet()), "U1").get("pull") > 1000.0; });
    m.look("pull-ups to 5 V", pico(0x20).chip(Is::Expander, "U1").chip(Is::TextLcd, "U2", {}, "V5").done(), "U2 lifts the bus", 0.05, true);
    {
        BusRig r = pico(0x20);
        r.part(Is::Expander, "U1").join("U1.VCC", "GND").join("U1.GND", "GND").join("U1.SDA", "SDA").join("U1.SCL", "SCL");
        m.look("no supply", r.done(), "U1 does not run", 0.05, false);
    }
    {
        BusRig r(Is::Pi4, "import board\ni2c = board.I2C()\nprint(i2c.scan())\n");
        r.part(Is::Expander, "U1").join("U1.VCC", "VDD").join("U1.GND", "GND").join("U1.SDA", "SCL").join("U1.SCL", "SDA");
        m.look("swapped lines", r.done(), "SDA and SCL of U1 are swapped", 0.05, false);
    }
    {
        BusRig r(Is::Uno, sketchOf("", "  Wire.beginTransmission(0x20); Wire.endTransmission();"));
        r.part(Is::Expander, "U1").join("U1.VCC", "VDD").join("U1.GND", "GND").join("U1.SDA", "X").join("U1.SCL", "Y").join("PC1.A2", "X").join("PC1.A3", "Y");
        m.look("the wrong pins", r.done(), "where no bus is", 0.05, false);
    }
    {
        BusRig r = pico(0x20);
        r.chip(Is::Expander, "U1").part(Is::Switch, "S1", {{"on", 1.0}}).join("S1.1", "SDA").join("S1.2", "SCL");
        m.look("lines that touch", r.done(), "is stuck", 0.05, false);
    }
    {
        BusRig r = pico(0x20);
        r.part(Is::Expander, "U1").join("U1.VCC", "VDD").join("U1.GND", "GND").join("U1.SDA", "SDA").join("U1.SCL", "SDA");
        m.look("one line for both", r.done(), "SDA and SCL of U1 are joined", 0.05, false);
    }
    {
        BusRig r = pico(0x20);
        r.part(Is::Expander, "U1").join("U1.VCC", "VDD").join("U1.GND", "GND").join("U1.SDA", "SDA");
        m.look("an open clock", r.done(), "The input SCL of U1", 0.05, false);
    }
    // What is right gives no warning: also while it looks who is there.
    BusRig r(Is::Pico, std::string(kMicro) + "while True:\n    i2c.scan()\n    time.sleep_ms(5)\n");
    r.chip(Is::Climate, "U1").chip(Is::Oled, "U2").chip(Is::Motion, "U3");
    Live l;
    l.window(0.05), l.update(r.done()), l.run(0.3, kPatience);
    for (const Finding& f : review(l))
        if (f.level != Finding::Note) m.bad += " without a mistake: " + f.text + ";";
    result(m.bad.empty(), "Mistakes with a bus are found", say("%d kinds found, %d of them mended%s", m.found, m.mended, m.bad.c_str()));
}

// What is written on a display of dots, read from its picture alone: letters in cells 'cell' dots wide, each dot so many times as large.
std::string readOff(const Screen& s, int x, int y, int cell, int large, int count) {
    std::string r;
    for (int n = 0; n < count; ++n) {
        char found = '?';
        for (int ch = 32; ch < 127 && found == '?'; ++ch) {
            bool same = true;
            for (int i = 0; i < 5 && same; ++i)
                for (int j = 0; j < 8 && same; ++j) {
                    const int  u = x + (n * cell + i) * large + large / 2, v = y + j * large + large / 2;
                    const bool lit = u < s.w && v < s.h && s.dots[static_cast<size_t>(v * s.w + u)] > 40;
                    same = lit == (((letterDots(ch)[i] >> j) & 1) != 0);
                }
            if (same) found = static_cast<char>(ch);
        }
        r += found;
    }
    while (!r.empty() && r.back() == ' ') r.pop_back();
    return r;
}
// The ready circuits with modules: what they show against what is there.
void testModuleExamples() {
    std::string bad;
    int         done = 0;
    auto        check = [&](const char* key, const char* what, double got, double want, double within) {
        ++done;
        if (!(std::fabs(got - want) <= within)) bad += say(" %s: %s %.6g instead of %.6g;", key, what, got, want);
    };
    auto reads = [&](const char* key, const std::string& got, const std::string& want) {
        ++done;
        if (got != want) bad += std::string(" ") + key + ": '" + got + "' instead of '" + want + "';";
    };
    {
        Runner        r("weather");
        const Screen* s = nullptr;
        auto          shows = [&](const char* t, const char* p, const char* h) {
            s = r.l.device(r.at("U1"))->screen();
            reads("weather", readOff(*s, 0, 0, 8, 1, 7), t), reads("weather", readOff(*s, 88, 0, 8, 1, 5), p), reads("weather", readOff(*s, 0, 12, 8, 1, 9), h);
        };
        r.go(0.8), shows("21.5 C", " 45 %", "1013 hPa");
        r.put("U2", "celsius", -8.0), r.put("U2", "percent", 81.0), r.put("U2", "hpa", 987.0), r.go(0.4), shows("-8.0 C", " 81 %", "987 hPa");
        if (r.printed("PICO1").find("['0x3c', '0x76']") == std::string::npos) bad += " weather: it finds " + r.printed("PICO1") + ";";
    }
    {
        Runner r("clock");
        auto   time = [&] {
            const std::string w = r.l.device(r.at("U1"))->screen()->words;
            const size_t      k = w.find(':');
            if (w.find("01.01.2026") == std::string::npos || k == std::string::npos || k < 2) return bad += " clock: it shows '" + w + "';", -1.0;
            return 3600.0 * std::atof(w.substr(k - 2, 2).c_str()) + 60.0 * std::atof(w.substr(k + 1, 2).c_str()) + std::atof(w.substr(k + 4, 2).c_str());
        };
        r.go(2.5);
        const double a = time();
        r.go(4.0);
        check("clock", "seconds after noon", a, 43202.0, 0.0), check("clock", "seconds in four", time() - a, 4.0, 0.0);
    }
    {
        Runner r("meter");
        auto   both = [&](const char* what) {
            const std::string p = r.printed("ESP1");
            const Screen*     s = r.l.device(r.at("U1"))->screen();
            const double      amps = r.l.through(r.at("LA1")) + r.l.through(r.at("M1")), volts = r.l.across(r.at("LA1"));
            check("meter", what, std::atof(p.substr(p.rfind('\n', p.size() - 2) + 1).c_str()), amps, 0.003 + 0.01 * amps);
            check("meter", "volts on the display", std::atof(readOff(*s, 4, 0, 6, 2, 7).c_str()), volts, 0.03), check("meter", "amps on the display", std::atof(readOff(*s, 4, 18, 6, 2, 7).c_str()), amps, 0.003 + 0.01 * amps);
        };
        r.go(2.0), both("amps with the lamp");
        const double alone = r.l.through(r.at("LA1"));
        r.put("S1", "on", 1.0), r.go(3.0), both("amps with both");
        if (!(r.l.through(r.at("M1")) > 0.01 * alone)) bad += " meter: the motor draws nothing;";
    }
    {
        Runner r("level");
        r.go(2.5);
        const double a = r.seen("SV1", kAngle) * 180.0 / kPi, b = r.seen("SV2", kAngle) * 180.0 / kPi;
        check("level", "degrees between the arms", b - a, 40.0, 1.5);
        r.put("U1", "roll", -40.0), r.put("U1", "pitch", 30.0), r.go(2.5);
        check("level", "degrees of the first arm", r.seen("SV1", kAngle) * 180.0 / kPi - a, 65.0, 1.5), check("level", "of the second", r.seen("SV2", kAngle) * 180.0 / kPi - b, -45.0, 1.5);
    }
    {
        Runner r("lights");
        r.go(0.035);
        for (int k = 0; k < 28; ++k, r.go(0.07)) {
            int on = 0, which = -1;
            for (int n = 1; n <= 8; ++n)
                if (r.l.through(r.at(("D" + std::to_string(n)).c_str())) > 1e-3) ++on, which = n;
            const int want = k % 14 < 8 ? k % 14 + 1 : 15 - k % 14;
            if (on != 1 || which != want) bad += say(" lights: %d shine, the last of them D%d instead of D%d;", on, which, want);
            ++done;
        }
    }
    {
        Runner r("numbers");
        r.go(0.12);
        const double vdd = r.l.volts(r.at("U1"), 0);
        const Record::Figures steps = r.of("V(steps)", 0.06), smooth = r.of("V(smooth)", 0.06);
        check("numbers", "V at the top", steps.high, vdd * 3848.0 / 4096.0, 0.01), check("numbers", "V at the bottom", steps.low, vdd * 248.0 / 4096.0, 0.01);
        // R1 and C1 let a sine through with 1/sqrt(1 + (2 pi f R C)^2) of its height.
        const double w = 2.0 * kPi * smooth.hertz * 1e-3;
        check("numbers", "V from top to bottom behind R1", smooth.high - smooth.low, (steps.high - steps.low) / std::sqrt(1.0 + w * w), 0.06);
        const std::string p = r.printed("PI1");
        const double      v = std::atof(p.substr(p.rfind("measured") + 8).c_str());
        if (!(v > smooth.low && v < smooth.high)) bad += say(" numbers: it measures %.3f V;", v);
    }
    result(bad.empty(), "Ready circuits with modules show what is there", say("weather, clock, meter, level, lights, numbers: %d values, those on the displays read from their pictures%s", done, bad.c_str()));
}

}  // namespace
