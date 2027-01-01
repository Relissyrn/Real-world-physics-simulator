// =============================================================================
//  circuit_tests_boards.hpp  -  checks of what the boards themselves can do: the
//                               port registers of an Uno, the ways to dim, timers,
//                               second cores, watchdogs, a start from anew, and
//                               whether all libraries get on with each other
// =============================================================================
//  A part of circuit_tests.cpp, whose helpers it uses (rigOf and trailsOf are in
//  circuit_tests_signals.hpp). Times and voltages are measured at the pins.
// =============================================================================
#pragma once

namespace {

// How often a wire goes up in a second, and for which part of the time it is high: from its last whole periods.
struct Beat {
    double hertz = 0.0, high = 0.0;
};
Beat beatOf(const Trail& w) {
    std::vector<double> ups;
    for (const Trail::Edge& e : w.edges)
        if (e.up) ups.push_back(e.t);
    if (ups.size() < 3) return {0.0, w.at(1e9) ? 1.0 : 0.0};
    const size_t from = ups.size() > 12 ? ups.size() - 11 : 1;  // (the first one may be cut off)
    double       high = 0.0;
    for (size_t k = 0; k + 1 < w.edges.size(); ++k)
        if (w.edges[k].up && w.edges[k].t >= ups[from] && w.edges[k].t < ups.back()) high += w.edges[k + 1].t - w.edges[k].t;
    return {static_cast<double>(ups.size() - 1 - from) / (ups.back() - ups[from]), high / (ups.back() - ups[from])};
}
struct Told {
    std::string text, mistake;
    int         line = 0;
};
Told toldBy(Family f, const std::string& program, bool cpp, double seconds) {  // a program on a board alone
    BusRig r = rigOf(f, program, cpp);
    Live   l;
    l.window(0.02), l.update(r.done()), l.run(seconds, kPatience);
    const Computer* c = l.computer(placeOf(l.sheet(), "PC1"));
    return {saidBy(l, "PC1"), c->mistake().text, c->mistake().line};
}

// PORTB, DDRB, PINB: eight pins at once, in one or two clock cycles.
void testPorts() {
    std::string bad;
    {
        // Two pins of one port go to and fro, first by its register, then with digitalWrite().
        BusRig r(Is::Uno, "void setup() {\n  DDRB |= _BV(PB0) | (1 << PB5);\n  delay(1);\n  for (byte k = 0; k < 10; k++) { PORTB ^= 0x21; }\n  delay(1);\n  for (byte k = 0; k < 10; k++) { digitalWrite(8, k & 1); digitalWrite(13, k & 1); }\n"
                          "  delay(1);\n  PINB = 0x21;\n}\nvoid loop() {}\n");
        r.join("PC1.8", "B0").join("PC1.13", "B5");
        Live l;
        l.window(1e-4), l.update(r.done()), l.window(1e-4);
        const auto w = trailsOf(l, {"B0", "B5"}, 2.5, 4e-3);
        if (w[0].edges.size() != 20 || w[1].edges.size() != 20) bad += say(" %d and %d edges instead of 20;", static_cast<int>(w[0].edges.size()), static_cast<int>(w[1].edges.size()));
        else {
            double most = 0.0, least = 1.0;
            for (size_t k = 0; k < 10; ++k) most = std::max(most, std::fabs(w[0].edges[k].t - w[1].edges[k].t));
            for (size_t k = 10; k < 19; ++k) least = std::min(least, w[1].edges[k].t - w[0].edges[k].t);
            const double each = (w[0].edges[9].t - w[0].edges[0].t) / 9.0, plain = (w[0].edges[18].t - w[0].edges[10].t) / 8.0;
            if (most > 3e-8) bad += say(" the two pins of PORTB are %.0f ns apart;", most * 1e9);
            if (least < 3e-6) bad += say(" digitalWrite() is only %.2f us later at the second pin;", least * 1e6);
            if (each > 0.5 * plain) bad += say(" a round with PORTB takes %.2f us, one with digitalWrite() %.2f us;", each * 1e6, plain * 1e6);
        }
    }
    {
        // Pin 8 leads to pin 7, a register to the other one; pin 2 has a pull-up as soon as its bit in PORTD is set; pin 3 stays without.
        BusRig r(Is::Uno, "void setup() {\n  Serial.begin(115200);\n  DDRB = B111111;\n  PORTB = B000001; delayMicroseconds(10); Serial.print(PIND >> 7);\n  PORTB &= ~1; delayMicroseconds(10); Serial.print(PIND >> 7);\n"
                          "  PINB = 1; delayMicroseconds(10); Serial.print(bitRead(PIND, PD7)); Serial.print(' '); Serial.print(PORTB, BIN); Serial.print(' '); Serial.print(DDRB, HEX);\n  bitClear(PORTB, 0); bitToggle(PORTB, PB4);\n"
                          "  PORTB++; Serial.print(' '); Serial.print(PORTB, BIN);\n  DDRD &= ~(1 << DDD2); PORTD |= 1 << PORTD2;\n  Serial.print(' '); Serial.print(PORTD >> 2 & 3); Serial.print(DDRD >> 2 & 3); delay(1); Serial.print(' '); Serial.print(PIND >> 2 & 1);\n"
                          "  pinMode(9, INPUT_PULLUP); Serial.print(' '); Serial.print(DDRB >> 1 & 1); Serial.print(PORTB >> 1 & 1); pinMode(9, INPUT); Serial.print(PORTB >> 1 & 1);\n  DDRC = 0; PORTC = 1; delay(1); Serial.print(PINC & 1);\n}\nvoid loop() {}\n");
        r.join("PC1.8", "LOOP").join("PC1.7", "LOOP").join("PC1.2", "UP").part(Is::Resistor, "R1", {{"ohms", 1e5}}).join("R1.1", "UP").join("R1.2", "GND").join("PC1.~3", "FREE").part(Is::Resistor, "R2", {{"ohms", 1e5}}).join("R2.1", "FREE").join("R2.2", "GND");
        Live l;
        l.window(0.02), l.update(r.done()), l.run(0.05, kPatience);
        if (printedBy(l) != "101 1 3F 10001 10 1 0101") bad += " registers: '" + printedBy(l) + "';";
        const double up = l.volts(placeOf(l.sheet(), "R1"), 0), none = l.volts(placeOf(l.sheet(), "R2"), 0);
        if (!(up > 3.0 && up < 4.6) || std::fabs(none) > 0.05) bad += say(" the pull-up holds 100 kOhm at %.2f V, the pin beside it %.2f V;", up, none);
    }
    result(bad.empty(), "The registers of an Uno's ports", bad.empty() ? "PORTB changes its pins at the same moment, digitalWrite() one after the other; PIN, DDR and PORT read, set, toggle and pull up as the data sheet says" : bad.substr(1));
}

// What analogWrite(), the ESP32's LEDC in its old and new words, and TimerOne make at the pin.
void testDimming() {
    struct Try {
        const char* name;
        Family      family;
        const char* pin;
        double      hertz, high;
        const char* program;
    };
    static const Try kAll[] = {
        {"ledcSetup", kEsp, "D", 5000.0, 0.25, "void setup() { ledcSetup(2, 5000, 10); ledcAttachPin(15, 2); ledcWrite(2, 256); }"},
        {"ledcAttachPin first", kEsp, "D", 1000.0, 0.75, "void setup() { ledcAttachPin(15, 4); ledcSetup(4, 1000, 8); ledcWrite(4, 192); }"},
        {"two channels of one timer", kEsp, "D", 2000.0, 0.5, "void setup() { ledcSetup(0, 5000, 8); ledcAttachPin(15, 0); ledcSetup(1, 2000, 8); ledcWrite(0, 128); }"},
        {"ledcAttach", kEsp, "D", 1000.0, 0.125, "void setup() { ledcAttach(15, 1000, 12); ledcWrite(15, 512); }"},
        {"ledcWriteTone", kEsp, "D", 440.0, 0.5, "void setup() { ledcAttach(15, 1000, 8); ledcWriteTone(15, 440); }"},
        {"ledcWriteNote", kEsp, "D", 440.0, 0.5, "void setup() { ledcAttach(15, 1000, 8); ledcWriteNote(15, NOTE_A, 4); }"},
        {"ledcChangeFrequency", kEsp, "D", 800.0, 0.5, "void setup() { ledcAttach(15, 1000, 8); ledcWrite(15, 128); ledcChangeFrequency(15, 800, 8); }"},
        {"ESP32's analogWrite", kEsp, "D", 3000.0, 0.2, "void setup() { analogWriteFrequency(3000); analogWrite(15, 51); }"},
        {"Pico's analogWrite", kPico, "D", 2000.0, 0.3, "void setup() { analogWriteFreq(2000); analogWriteRange(1000); analogWrite(15, 300); }"},
        {"Uno's analogWrite", kUno, "MOSI", 490.2, 0.2, "void setup() { analogWrite(11, 51); }"},
        {"TimerOne", kUno, "CS", 1000.0, 0.25, "#include <TimerOne.h>\nvoid setup() { Timer1.initialize(1000); Timer1.pwm(10, 256); }"}};
    std::string bad;
    double      worst = 0.0;
    for (const Try& t : kAll) {
        BusRig r = rigOf(t.family, std::string(t.program) + "\nvoid loop() {}\n", true);
        Live   l;
        l.window(2e-3), l.update(r.done()), l.window(2e-3);
        const Beat b = beatOf(trailsOf(l, {t.pin}, t.family == kUno ? 2.5 : 1.65, 0.03)[0]);
        const double off = std::max(std::fabs(b.hertz / t.hertz - 1.0), std::fabs(b.high - t.high));
        worst = std::max(worst, off);
        if (off > 0.004) bad += say(" %s: %.1f Hz, high for %.4f of the time, not %.1f Hz and %.4f;", t.name, b.hertz, b.high, t.hertz, t.high);
    }
    // The highest value is no longer dimmed, and 0 is off.
    for (const char* duty : {"0", "255"}) {
        BusRig r = rigOf(kEsp, std::string("void setup() { ledcSetup(0, 5000, 8); ledcAttachPin(15, 0); ledcWrite(0, ") + duty + "); }\nvoid loop() {}\n", true);
        Live   l;
        l.window(2e-3), l.update(r.done()), l.run(0.01, kPatience);
        const size_t edges = trailsOf(l, {"D"}, 1.65, 2e-3)[0].edges.size();
        if (edges) bad += std::string(" ledcWrite(0, ") + duty + say(") still has %d edges;", static_cast<int>(edges));
    }
    result(bad.empty(), "Ways to dim: how fast, and for how long it is on", bad.empty() ? say("%d of them: LEDC by channel and by pin, tones, analogWrite() with another speed and range, TimerOne; the furthest %.2f %% off", static_cast<int>(sizeof kAll / sizeof *kAll), worst * 100.0) : bad.substr(1));
}

// Tasks, second cores and timers go on beside loop().
void testBeside() {
    std::string bad;
    auto says = [&](const char* name, Family f, const std::string& program, bool cpp, double seconds, const std::string& want) {
        const Told t = toldBy(f, program, cpp, seconds);
        std::string got;
        for (char k : t.text) got += k == '\r' ? "" : std::string(1, k);
        if (got != want || !t.mistake.empty()) bad += std::string(" ") + name + ": '" + got.substr(0, 160) + "' " + t.mistake + ";";
    };
    says("tasks", kEsp, "struct Plan { int times; const char* name; };\nPlan plan = {2, \"red\"};\nint n = 7;\nTaskHandle_t h;\n"
                        "void counts(void* p) { Plan* q = (Plan*) p; for (int i = 0; i < q->times; i++) { Serial.printf(\"%s %d core %d\\n\", q->name, i, xPortGetCoreID()); vTaskDelay(pdMS_TO_TICKS(20)); } vTaskDelete(NULL); }\n"
                        "void adds(void* p) { *((int*) p) += 1; Serial.println(*(int*) p); vTaskDelete(NULL); }\nvoid itself(void* p) { Serial.println((int) p); vTaskDelete(NULL); }\nvoid none(void* p) { Serial.println(p == NULL); vTaskDelete(NULL); }\n"
                        "void setup() { Serial.begin(115200); Serial.println(xPortGetCoreID()); xTaskCreatePinnedToCore(counts, \"a\", 2048, &plan, 1, &h, 0); delay(5); xTaskCreate(adds, \"b\", 2048, (void*) &n, 1, NULL); delay(5);\n"
                        "  xTaskCreate(itself, \"c\", 2048, (void*) 42, 1, NULL); delay(2); xTaskCreate(none, \"d\", 2048, NULL, 1, NULL); delay(50); Serial.println(n); }\nvoid loop() { Serial.println(\"loop\"); vTaskDelete(NULL); }\n",
         true, 0.15, "1\nred 0 core 0\n8\n42\n1\nred 1 core 0\n8\nloop\n");
    for (const bool old : {true, false})
        says(old ? "a hardware timer, old words" : "a hardware timer, new words", kEsp,
             std::string("hw_timer_t* t = NULL;\nvolatile int n = 0;\nportMUX_TYPE m = portMUX_INITIALIZER_UNLOCKED;\nvoid IRAM_ATTR on() { portENTER_CRITICAL_ISR(&m); n++; portEXIT_CRITICAL_ISR(&m); }\nvoid setup() { Serial.begin(115200); ") +
                 (old ? "t = timerBegin(0, 80, true); timerAttachInterrupt(t, &on, true); timerAlarmWrite(t, 2500, true); timerAlarmEnable(t);" : "t = timerBegin(1000000); timerAttachInterrupt(t, &on); timerAlarm(t, 2500, true, 0);") +
                 " delay(26); Serial.println(n); timerEnd(t); delay(26); Serial.println(n); }\nvoid loop() {}\n",
             true, 0.08, "10\n10\n");
    says("Ticker", kEsp, "#include <Ticker.h>\nTicker a, b;\nint n = 0, m = 0;\nvoid one() { n++; }\nvoid two() { m++; }\nvoid setup() { Serial.begin(115200); a.attach(0.01, one); b.once_ms(5, two); delay(55); a.detach(); delay(50); Serial.println(n * 100 + m); }\nvoid loop() {}\n", true, 0.15, "501\n");
    says("TimerOne and MsTimer2", kUno, "#include <TimerOne.h>\n#include <MsTimer2.h>\nvolatile int a = 0, b = 0;\nvoid one() { a++; }\nvoid two() { b++; }\nvoid setup() { Serial.begin(9600); Timer1.initialize(2000); Timer1.attachInterrupt(one); MsTimer2::set(10, two); MsTimer2::start(); delay(101);\n"
                                        "  Timer1.detachInterrupt(); MsTimer2::stop(); delay(50); Serial.print(a); Serial.print(' '); Serial.print(b); }\nvoid loop() {}\n", true, 0.2, "50 10");
    says("the Pico's second core", kPico, "volatile int n = 0;\nvoid setup() { Serial.begin(115200); }\nvoid loop() { delay(100); Serial.print(n); Serial.print(' '); }\nvoid setup1() { n = 100; }\nvoid loop1() { delay(9); n++; }\n", true, 0.255, "111 122 ");
    says("threads of MicroPython", kPico, "import _thread, time\nn = [0]\ndef other():\n    while n[0] < 5:\n        time.sleep(0.01)\n        n[0] += 1\n_thread.start_new_thread(other, ())\ntime.sleep(0.035)\nprint(n[0])\ntime.sleep(0.05)\nprint(n[0])\n", false, 0.12, "3\n5\n");
    result(bad.empty(), "What goes on beside the program", bad.empty() ? "tasks with their parameter and their core, hardware timers in both ways of writing them, Ticker, TimerOne, MsTimer2, the second core of a Pico" : bad.substr(1));
}

// A start from anew: on purpose, or because nobody has fed the watchdog. The pins let go, the variables are as they were at first, what was printed stays.
void testAnew() {
    struct Try {
        const char* name;
        Family      family;
        bool        cpp;
        double      first, last;  // s after its beginning that the board starts again: no sooner, no later
        const char* program;      // it raises the pin of the label D
    };
    static const Try kAll[] = {
        {"ESP.restart()", kEsp, true, 0.0290, 0.0301, "int n = 0;\nvoid setup() { Serial.begin(115200); pinMode(15, OUTPUT); digitalWrite(15, HIGH); n++; Serial.println(n); delay(30); ESP.restart(); }\nvoid loop() {}\n"},
        {"rp2040.reboot()", kPico, true, 0.0300, 0.0301, "int n = 0;\nvoid setup() { Serial.begin(115200); pinMode(15, OUTPUT); digitalWrite(15, HIGH); n++; Serial.println(n); delay(30); rp2040.reboot(); }\nvoid loop() {}\n"},
        {"machine.reset()", kPico, false, 0.0300, 0.0301, "from machine import Pin, reset\nimport time\nPin(15, Pin.OUT).value(1)\nprint(1)\ntime.sleep(0.03)\nreset()\n"},
        {"the Uno's watchdog", kUno, true, 0.0520, 0.0530, "#include <avr/wdt.h>\nint n = 0;\nvoid setup() { Serial.begin(115200); pinMode(6, OUTPUT); digitalWrite(6, HIGH); n++; Serial.println(n); wdt_enable(WDTO_30MS); delay(20); wdt_reset(); }\nvoid loop() {}\n"},
        {"machine.WDT", kPico, false, 0.0500, 0.0510, "from machine import Pin, WDT\nimport time\nPin(15, Pin.OUT).value(1)\nprint(1)\nw = WDT(timeout=30)\ntime.sleep(0.02)\nw.feed()\ntime.sleep(9)\n"}};
    std::string bad;
    for (const Try& t : kAll) {
        BusRig r = rigOf(t.family, t.program, t.cpp);
        r.part(Is::Resistor, "R1", {{"ohms", 1e4}}).join("R1.1", "D").join("R1.2", "GND");
        Live l;
        l.window(0.05), l.update(r.done());
        const Trail  w     = trailsOf(l, {"D"}, 1.6, t.family == kUno ? 1.8 : 0.2)[0];
        const double after = w.edges.size() > 1 ? w.edges[1].t - w.edges[0].t : 0.0;
        std::string  said  = saidBy(l, "PC1");
        said.erase(std::remove(said.begin(), said.end(), '\r'), said.end());
        const size_t at = said.find("starts again)\n");
        if (w.edges.size() < 3 || after < t.first || after > t.last) bad += say(" %s: %d edges, the first time it is high for %.4f s;", t.name, static_cast<int>(w.edges.size()), after);
        else if (said.compare(0, 2, "1\n") != 0 || at == std::string::npos || said.compare(at + 14, 2, "1\n") != 0) bad += std::string(" ") + t.name + ": it prints '" + said.substr(0, 120) + "';";
    }
    {   // A watchdog that is fed, or switched off, does nothing.
        const Told a = toldBy(kUno, "#include <avr/wdt.h>\nvoid setup() { Serial.begin(115200); wdt_enable(WDTO_30MS); for (int k = 0; k < 10; k++) { delay(20); wdt_reset(); } wdt_disable(); delay(200); Serial.print(\"calm\"); }\nvoid loop() {}\n", true, 0.45);
        if (a.text != "calm") bad += " a watchdog that is fed: '" + a.text + "' " + a.mistake + ";";
    }
    result(bad.empty(), "Boards that start again", bad.empty() ? "ESP.restart(), rp2040.reboot(), machine.reset() and the watchdogs of the Uno and the Pico: at the right moment, with free pins and fresh variables" : bad.substr(1));
}

// Boards with nothing at their GND: their pins are measured from their own ground, and without a common one no current flows between two.
void testAlone() {
    struct Try {
        Is          is;
        const char *up, *down;  // two of its pins
        const char* program;
        double      volts;
    };
    static const Try kAll[] = {{Is::Uno, "13", "12", "void setup() { pinMode(13, OUTPUT); pinMode(12, OUTPUT); digitalWrite(13, HIGH); }\nvoid loop() {}\n", 5.0},
                               {Is::Nano, "D13", "D12", "void setup() { pinMode(13, OUTPUT); pinMode(12, OUTPUT); digitalWrite(13, HIGH); }\nvoid loop() {}\n", 5.0},
                               {Is::Esp32, "D18", "D19", "from machine import Pin\nPin(18, Pin.OUT).value(1)\nPin(19, Pin.OUT).value(0)\n", 3.3},
                               {Is::Pico, "GP15", "GP14", "from machine import Pin\nPin(15, Pin.OUT).value(1)\nPin(14, Pin.OUT).value(0)\n", 3.3},
                               {Is::Pi4, "GPIO17", "GPIO27", "from gpiozero import LED\na, b = LED(17), LED(27)\na.on()\ninput()\n", 3.3}};
    std::string bad;
    for (const Try& t : kAll) {
        Part p = makePart(t.is);
        p.name = "PC1", p.text = t.program;
        const int up = p.kind().pin(t.up), down = p.kind().pin(t.down);
        for (const bool beside : {false, true}) {  // alone on the sheet; beside a circuit with a ground of its own
            Sheet s;
            s.add(p), s.add(makePart(Is::Probe, p.pin(up))), s.add(makePart(Is::Probe, p.pin(down)));
            if (beside) s.add(makePart(Is::Battery, {60, 0})), s.add(makePart(Is::Ground, s.parts.back().pin(1)));
            Live l;
            l.update(s), l.run(t.is == Is::Pi4 ? 0.3 : 0.02, kPatience);
            const double high = l.volts(0, up), low = l.volts(0, down);
            if (std::fabs(high - t.volts) > 0.05 * t.volts || std::fabs(low) > 0.01) bad += say(" %s%s: %.3f V and %.3f V;", p.kind().key, beside ? " beside another circuit" : "", high, low);
        }
        Sheet     s;  // a resistor from pin to pin, and nothing else
        const int one = s.add(p), ohms = s.add(makePart(Is::Resistor, {40, 0}));
        s.join({p.pin(up), s.parts[static_cast<size_t>(ohms)].pin(0)}), s.join({p.pin(down), s.parts[static_cast<size_t>(ohms)].pin(1)});
        Live l;
        l.update(s), l.run(t.is == Is::Pi4 ? 0.3 : 0.02, kPatience);
        const double amps = l.through(ohms), want = t.volts / 1000.0;
        if (std::fabs(std::fabs(amps) - want) > 0.1 * want || std::fabs(l.volts(one, down)) > 0.3) bad += say(" %s: %.2f mA from pin to pin, one of them at %.3f V;", p.kind().key, amps * 1e3, l.volts(one, down));
    }
    {   // One Uno holds the wire high, the other one low.
        Part a = makePart(Is::Uno), b = makePart(Is::Uno, {60, 0});
        a.name = "PC1", a.text = "void setup() { pinMode(13, OUTPUT); digitalWrite(13, HIGH); }\nvoid loop() {}\n";
        b.name = "PC2", b.text = "void setup() { pinMode(13, OUTPUT); }\nvoid loop() {}\n";
        const int k = a.kind().pin("13");
        for (const bool common : {false, true}) {
            Sheet s;
            s.add(a), s.add(b), s.join({a.pin(k), b.pin(k)});
            if (common) s.join({a.pin(a.kind().pin("GND")), b.pin(b.kind().pin("GND"))});
            Live l;
            l.update(s), l.run(0.02, kPatience);
            const double amps = std::fabs(l.amps(0, k));
            if (common ? amps < 0.03 : amps > 1e-6) bad += say(" two boards %s: %.6f A;", common ? "with a common ground" : "without a common ground", amps);
        }
    }
    result(bad.empty(), "Boards with nothing at their GND", bad.empty() ? "five boards alone, beside another circuit and with a resistor from pin to pin are measured from their own ground; two that share only a signal wire have no way back for its current" : bad.substr(1));
}

// The numbers of rand(), the converter's other ranges, and words that belong to another board.
void testBoardWords() {
    std::string bad;
    auto says = [&](const char* name, Family f, const std::string& setup, const std::string& want) {
        const Told t = toldBy(f, "void setup() { Serial.begin(115200); " + setup + " }\nvoid loop() {}\n", true, 0.3);
        if (t.text != want || !t.mistake.empty()) bad += std::string(" ") + name + ": '" + t.text.substr(0, 120) + "' " + t.mistake + ";";
    };
    // The 10,000th number of this generator is 1043618065 (Park and Miller, 1988): 22801 in 15 bits. The others' library is newlib.
    says("the Uno's rand()", kUno, "Serial.print(rand()); for (int k = 0; k < 9998; k++) rand(); Serial.print(' '); Serial.print(rand());", "16807 22801");
    says("the ESP32's rand()", kEsp, "for (int k = 0; k < 5; k++) { Serial.print(rand()); Serial.print(' '); } srand(1); Serial.print(rand());", "1481765933 1085377743 1270216262 1191391529 812669700 1481765933");
    says("how much fits, on an Uno", kUno, "Serial.print(INT_MAX); Serial.print(' '); Serial.print(UINT_MAX); Serial.print(' '); Serial.print(LONG_MIN); Serial.print(' '); Serial.print(RAND_MAX); Serial.print(' '); Serial.print(sizeof(INT_MAX)); Serial.print(INT16_MIN);", "32767 65535 -2147483648 32767 2-32768");
    says("how much fits, on an ESP32", kEsp, "Serial.print(INT_MAX); Serial.print(' '); Serial.print(UINT_MAX); Serial.print(' '); Serial.print(RAND_MAX); Serial.print(' '); Serial.print(sizeof(LONG_MAX)); Serial.print(ESP.getFreeHeap() > 200000);", "2147483647 4294967295 2147483647 41");
    {   // 0.55 V against 1.1 V of its own, against its supply, and against the ESP32's ranges
        struct Range {
            const char* name;
            Family      family;
            double      ohms, want, off;
            const char* before;
        };
        static const Range kRanges[] = {{"DEFAULT", kUno, 11.0, 1024.0 / 11.0, 1.5, "delay(5);"}, {"INTERNAL", kUno, 11.0, 1024.0 * 5.0 / 11.0 / 1.1, 2.5, "analogReference(INTERNAL);"}, {"INTERNAL with too much", kUno, 2.0, 1023.0, 0.5, "analogReference(INTERNAL);"},
                                        {"ADC_11db", kEsp, 6.0, 550.0, 3.0, "delay(5);"}, {"ADC_0db", kEsp, 6.0, 550.0, 3.0, "analogSetAttenuation(ADC_0db);"}, {"ADC_6db", kEsp, 6.0, 550.0, 3.0, "analogSetPinAttenuation(34, ADC_6db);"},
                                        {"ADC_0db with too much", kEsp, 2.0, 1035.0, 12.0, "analogSetAttenuation(ADC_0db);"}};
        for (const Range& t : kRanges) {
            const char* read = t.family == kUno ? "analogRead(A0)" : "analogReadMilliVolts(34)";
            BusRig      r(t.family == kUno ? Is::Uno : Is::Esp32, std::string("void setup() { Serial.begin(115200); ") + t.before + " delay(5); Serial.print(" + read + "); }\nvoid loop() {}\n", true);
            r.part(Is::Resistor, "R1", {{"ohms", 100.0 * (t.ohms - 1.0)}}).join("R1.1", "VDD").join("R1.2", "HALF").part(Is::Resistor, "R2", {{"ohms", 100.0}}).join("R2.1", "HALF").join("R2.2", "GND").join(t.family == kUno ? "PC1.A0" : "PC1.D34", "HALF");
            Live l;
            l.window(0.02), l.update(r.done()), l.run(0.03, kPatience);
            const double got = std::atof(printedBy(l).c_str());
            if (printedBy(l).empty() || std::fabs(got - t.want) > t.off) bad += say(" %s: %s instead of %.0f;", t.name, printedBy(l).c_str(), t.want);
        }
    }
    struct Wrong {
        Family      family;
        const char *line, *words;
    };
    static const Wrong kWrong[] = {{kUno, "ledcAttach(9, 1000, 8);", "a word of the ESP32, and this is an Arduino Uno: analogWrite"}, {kUno, "analogReadResolution(12);", "the ESP32 and the Pico"}, {kPico, "wdt_enable(WDTO_1S);", "the Arduino Uno and Nano"},
                                   {kUno, "TCCR1A = 0;", "a register of the timers"}, {kUno, "ADMUX = 0;", "that is not simulated"}, {kUno, "float x = log2(8);", "log(x) / log(2)"}, {kEsp, "PORTB = 1;", "is not known here"},
                                   {kEsp, "ledcWrite(3, 5);", "ledcAttach(pin, frequency, bits) must come first"}, {kEsp, "ledcSetup(0, 40000, 14);", "cannot be"}, {kEsp, "touchRead(4);", "not simulated"}, {kUno, "analogReference(EXTERNAL);", "no such pin"}};
    for (const Wrong& w : kWrong) {
        const Told t = toldBy(w.family, std::string("void setup() {\n") + w.line + "\n}\nvoid loop() {}\n", true, 0.05);
        if (t.mistake.find(w.words) == std::string::npos || t.line != 2) bad += std::string(" ") + w.line + say(": line %d, '", t.line) + t.mistake + "';";
    }
    result(bad.empty(), "Numbers and words of each board", bad.empty() ? "rand() gives the numbers of the real libraries, INT_MAX and its like fit the board, seven ranges of the converters, and eleven words that do not belong there are explained" : bad.substr(1));
}

// No library minds another one: not the one before it, not the one after it, and not the serial ports, for which a sketch
// needs no header at all.
void testSideBySide() {
    struct Try {
        const char* name;
        int         bits;  // of C++'s int; 0: MicroPython or Python
        Language    language;
        double      extra = 0.0;  // an ESP32-CAM has this much memory besides
        bool        radio = true;
    };
    struct OnAir : NoPins {  // a board with a radio
        Air around;
        OnAir() { around.station(1).on = true; }
        Air* air() override { return &around; }
        int  station() const override { return 1; }
        bool arrives(double t) override { return around.next(1, t); }
        bool surely(double t) override { return around.reach(1, t); }
    };
    static const Try kAll[] = {{"UNO", 16, Language::Arduino, 0.0, false}, {"ESP32", 32, Language::Arduino}, {"PICO", 32, Language::Arduino}, {"PICO", 32, Language::Arduino, 0.0, false}, {"PICO", 0, Language::MicroPython}, {"PICO", 0, Language::MicroPython, 0.0, false}, {"ESP32", 0, Language::MicroPython}, {"PI4", 0, Language::Python},
                              {"ESP32", 32, Language::Arduino, 4192123.0}, {"ESP32", 0, Language::MicroPython, 4192123.0}};
    const auto elsewhere = [](const std::string& said) {  // made for one kind of board, and it says so
        for (const char* k : {"TensorFlow Lite needs", " is made for the ", " belongs to the ", "this board has no ", "there is no memory card", "which only the ESP32-CAM has", "no module named 'camera'", "no module named 'esp", "no module named 'rp2'", "needs a radio, and this board has no radio"})
            if (said.find(k) != std::string::npos) return true;
        return false;
    };
    const auto withoutRadio = [](const std::string& said) {  // MicroPython of a board without one has none of these
        for (const char* k : {"socket", "ssl", "tls", "network", "requests", "ntptime", "umqtt", "espnow", "rp2"})
            if (said.find("no module named '") != std::string::npos && said.find(k) != std::string::npos) return true;
        return false;
    };
    std::string bad;
    int         programs = 0;
    size_t      most[3]  = {};  // libraries, of each language
    for (const Try& t : kAll) {
        const auto says = [&](const std::string& text) {  // the mistake in it
            NoPins      none;
            OnAir       some;
            NoPins&     pins = t.radio ? some : none;
            Program     p;
            ScriptError e;
            Pace        pace;
            pace.board = t.name, pace.intBits = t.bits ? t.bits : 32, pace.instruction = 1e-7, pace.volts = t.bits == 16 ? 5.0 : 3.3, pace.extra = t.extra;
            ++programs;
            if (!p.load(text, t.language, pins, pace, e)) return e.text;
            p.start(0.0);
            for (int k = 1; k <= 300 && !p.over() && p.printed().find("ok") == std::string::npos; ++k) {
                pins.t1 = 1e-3 * k;
                for (int guard = 0; p.clock() < pins.t1 && guard < 1000; ++guard) p.run(pins.t1);
            }
            return !p.mistake().text.empty() ? p.mistake().text : p.printed().find("ok") == std::string::npos ? std::string("it does not get through") : std::string();
        };
        const auto wrong = [&](const std::string& of, const std::string& said) {
            if (said.find("has an HTTP_GET of its own") != std::string::npos) return;  // (the real ones go together only in the other order, too)
            if (!said.empty() && bad.size() < 600) bad += std::string(" ") + t.name + ", " + of + ": " + said + ";";
        };
        std::vector<std::string> all;
        for (const std::string& n : librariesFor(t.language)) {
            const std::string said = says(t.bits ? "#define CAMERA_MODEL_AI_THINKER\n#include <" + n + ">\nvoid setup() { Serial.begin(9600); Serial.println(\"ok\"); }\nvoid loop() {}\n" : "import " + n + "\nprint('ok')\n");
            if (said.empty()) all.push_back(n);
            else if (!elsewhere(said) && (t.radio || !withoutRadio(said))) wrong(n, "it is of no use alone: " + said);
        }
        size_t& top = most[t.bits ? 0 : t.language == Language::MicroPython ? 1 : 2];
        top         = std::max(top, all.size());
        if (!t.bits) {  // all of them in one program, from the first to the last and back
            std::string there, back;
            for (const std::string& n : all) there += "import " + n + "\nfrom " + n + " import *\n", back = "import " + n + "\nfrom " + n + " import *\n" + back;
            wrong("all together", says(there + "print('ok')\n")), wrong("all together, the last one first", says(back + "print('ok')\n"));
            continue;
        }
        const std::string body = std::string("HardwareSerial* port = &Serial;\nvoid to(Stream& s) { s.println(\"ok\"); }\nvoid setup() { Serial.begin(9600); ") + (t.bits == 16 ? "" : "Serial2.begin(9600); ") + "to(*port); }\nvoid loop() {}\n";
        for (size_t k = 0; k < all.size(); ++k) {
            const std::string &a = all[k], &b = all[(k + 1) % all.size()];
            if (a.compare(0, 7, "MPU6050") == 0 && b.compare(0, 7, "MPU6050") == 0) continue;  // (each has a class MPU6050: one of them is all that a sketch can have)
            wrong(a + " and " + b, says("#define CAMERA_MODEL_AI_THINKER\n#include <" + a + ">\n#include <" + b + ">\n" + body));
            wrong(b + " and " + a, says("#define CAMERA_MODEL_AI_THINKER\n#include <" + b + ">\n#include <" + a + ">\n" + body));
        }
    }
    result(bad.empty(), "Libraries side by side", bad.empty() ? say("%d for sketches, %d of MicroPython, %d of Python, in %d programs: with their neighbours, with serial ports, all together", static_cast<int>(most[0]), static_cast<int>(most[1]), static_cast<int>(most[2]), programs) : bad);
}

}  // namespace
