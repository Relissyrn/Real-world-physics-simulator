// =============================================================================
//  circuit_tests_letters.hpp  -  checks of the text display with sixteen pins: its
//                                chip, its glass, its wires, and its libraries
// =============================================================================
//  A part of circuit_tests.cpp, whose helpers it uses. The chip is held against its
//  data sheet (Hitachi HD44780U, ADE-207-272), the glass and the light against what
//  the makers of such displays promise (Winstar, Newhaven, Crystalfontz, Sunlike), and
//  the short cut for the wires against the same program without it.
// =============================================================================
#pragma once

#include "circuit/letters.hpp"

namespace {

// ---- The chip ---------------------------------------------------------------------------------------------------------------------------
// What somebody tells it, each byte so late that it has finished the one before. Open wires are high.
struct Taught {
    Letters c;
    double  t = 0.0;
    void half(int four) { c.write(false, four << 4 | 15, t), t += 5e-3; }
    void byte(bool letter, int b) {
        if (c.eight()) c.write(letter, b, t);
        else c.write(letter, (b & 0xf0) | 15, t), c.write(letter, (b << 4 & 0xf0) | 15, t + 1e-6);
        t += !letter && b > 0 && b < 4 ? 1.53e-3 : 3.8e-5;
    }
    void tell(std::initializer_list<int> all) {
        for (int b : all) byte(false, b);
    }
    void put(const std::string& s) {
        for (char q : s) byte(true, static_cast<unsigned char>(q));
    }
    int address() const { return c.shows(false, t) & 0x7f; }
    int read() {
        const int b = c.shows(true, t);
        return c.fetched(true, t), t += 3.8e-5, b;
    }
    std::string is(int columns = 16) const { return c.text(0, columns) + "|" + c.text(1, columns); }
    std::string dots(int line, int column) const {  // of one place, row by row in base 32
        int d[8];
        c.look(line, column, d);
        std::string s;
        for (int y : d) s += y < 0 ? '-' : "0123456789ABCDEFGHIJKLMNOPQRSTUV"[y];
        return s;
    }
};

void testLetterChip() {
    std::string bad;
    int         done = 0;
    auto        same = [&](const std::string& what, const std::string& got, const std::string& want) {
        ++done;
        if (got != want) bad += " " + what + ": '" + got + "' instead of '" + want + "';";
    };
    auto number = [&](const char* what, int got, int want) { same(what, std::to_string(got), std::to_string(want)); };
    // Three times 3 and then 2 over the upper wires: that brings it in step from wherever it was.
    for (int state = 0; state < 5; ++state) {
        Taught d;
        if (state > 0) d.half(2), d.tell({0x28, 0x0e});
        if (state > 1) d.put("old");
        if (state > 2) d.half(state == 3 ? 4 : 0);  // (half a byte is under way)
        for (int k : {3, 3, 3, 2}) d.half(k);
        d.tell({0x28, 0x0c, 0x01, 0x06}), d.put("in step");
        same("set up from state " + std::to_string(state), d.is(), "in step         |                ");
    }
    // Two lines of forty: what is too much begins anew. Reading gives the same, one after the other.
    std::string all;
    for (int k = 0; k < 80; ++k) all += static_cast<char>('a' + k % 26);
    {
        Taught d;
        d.tell({0x38, 0x0c, 0x06, 0x80}), d.put(all + "XY");
        same("80 letters", d.is(40), "XY" + all.substr(2, 38) + "|" + all.substr(40));
        d.tell({0xc0 | 38});
        std::string back;
        for (int k = 0; k < 4; ++k) back += static_cast<char>(d.read());
        same("read back", back, all.substr(78) + "XY");
        d.tell({0x80 | 0x27, 0x14}), number("to the right of 0x27", d.address(), 0x40), d.tell({0x10}), number("and back", d.address(), 0x27);
        d.tell({0x80, 0x10}), number("to the left of 0", d.address(), 0x67);
        // The glass is a window of it: it slides, and 0x02 brings it back.
        d.tell({0x18, 0x18, 0x18}), same("slides", d.is(), all.substr(3, 16) + "|" + all.substr(43, 16));
        d.tell({0x02}), same("is brought back", d.is(4), "XYcd|" + all.substr(40, 4));
        d.tell({0x1c}), same("slides to the other side", d.is(3), all.substr(39, 1) + "XY|" + all.substr(79) + all.substr(40, 2));
        // Four lines of twenty are the same two lines.
        d.tell({0x02}), same("four lines", d.c.text(2, 20) + d.c.text(3, 20), all.substr(20, 20) + all.substr(60));
        d.tell({0x01}), same("wiped", d.is(40), std::string(40, ' ') + "|" + std::string(40, ' '));
        d.tell({0x04, 0x80 | 2}), d.put("abcd"), same("to the left", d.is(40), "cba" + std::string(37, ' ') + "|" + std::string(39, ' ') + "d");
        d.tell({0x01, 0x05, 0x80 | 15}), d.put("ab"), same("the glass moves to the left, too", d.is(), std::string(16, ' ') + "|" + std::string(16, ' ')), number("its place", d.address(), 13);
        d.tell({0x01, 0x07, 0x80 | 16}), d.put("abc"), same("... and to the right", d.is(), std::string(13, ' ') + "abc|" + std::string(16, ' '));
        d.tell({0x08}), same("switched off", d.is(3), "   |   "), d.tell({0x0c}), same("and on", d.is().substr(13, 3), "abc");
    }
    {  // One line of eighty, and the lower one gets nothing.
        Taught d;
        d.tell({0x30, 0x0c, 0x06, 0x80}), d.put(all);
        same("one line", d.c.text(0, 80) + d.c.text(1, 3), all + "   "), number("its rows", d.c.rows(), 8), same("the other's dots", d.dots(1, 0), "--------");
        // Letters eleven rows high: what is below the eighth row is at the top of the lower line.
        d.tell({0x34, 0x40});
        for (int y = 0; y < 16; ++y) d.byte(true, 16 + y);
        d.tell({0x01}), d.put(std::string("\x00\x01\xF0", 3));
        number("rows of high ones", d.c.rows(), 11), same("a high one", d.dots(0, 0) + d.dots(1, 0), "GHIJKLMNOPQ-----"), same("its second code", d.dots(0, 1), d.dots(0, 0)), same("p", d.dots(0, 2) + d.dots(1, 2), "00MPHHUGGG0-----");
    }
    {  // Characters that programs draw, its cursor, and what blinks.
        Taught d;
        d.tell({0x38, 0x0c, 0x06, 0x40 | 8});
        for (int row : {4, 14, 31, 4, 4, 4, 4, 0}) d.byte(true, row);
        d.tell({0x80}), d.put("\x01\x09"), same("drawn", d.dots(0, 0) + d.dots(0, 1), "4EV444404EV44440"), same("how it is called", d.is(2), "##|  ");
        d.tell({0x0e, 0x80}), same("its cursor", d.dots(0, 0), "4EV4444V"), d.tell({0x0d});
        const double since = d.t - 3.8e-5;  // (its clock makes 270 kHz; the sheet says 409.6 ms for 250 kHz)
        d.c.blink(since + 0.4096 * 250.0 / 270.0 - 1e-3), same("before it blinks", d.dots(0, 0), "4EV44440");
        d.c.blink(since + 0.4096 * 250.0 / 270.0 + 1e-3), same("it blinks", d.dots(0, 0), "VVVVVVVV");
        d.c.blink(since + 2.0 * 0.4096 * 250.0 / 270.0 + 1e-3), same("and again", d.dots(0, 0), "4EV44440");
    }
    {  // It needs 37 us for a byte and 1.52 ms to wipe everything, and does not listen meanwhile. After its supply came it needs 10 ms.
        Taught d;
        d.tell({0x38, 0x0c, 0x06});
        d.c.write(true, 'a', d.t), d.c.write(true, 'b', d.t + 36.5e-6), d.c.write(true, 'c', d.t + 37.5e-6);
        same("too early", d.is(3), "ac |   "), number("how often", d.c.missed(), 1);
        d.t += 1e-4, d.c.write(false, 1, d.t);
        number("its flag", (d.c.shows(false, d.t + 1.51e-3) >> 7) + 2 * (d.c.shows(false, d.t + 1.53e-3) >> 7), 1);
        d.c.write(true, 'd', d.t + 1.51e-3), d.c.write(true, 'e', d.t + 1.53e-3), same("after wiping", d.is(3), "e  |   ");
        Letters late;
        late.wake(1.0), late.write(false, 0x38, 1.0099), late.write(false, 0x0c, 1.0101);
        number("before it was ready", late.early() * 10 + late.missed(), 10), number("and then", late.taken(), 1);
    }
    // Its 192 letters, dot by dot: the sum of the table in the sheet, read from a picture of that page.
    std::uint32_t sum = 2166136261u;
    for (int c = 0x20; c < 0x100; ++c)
        for (int y = 0; y < 10 && (c < 0x80 || c > 0x9f); ++y) sum = (sum ^ static_cast<std::uint32_t>(Letters::dotsOf(c, y))) * 16777619u;
    if (sum != 0xC19BCD04u) bad += say(" the letters' dots: 0x%08X;", static_cast<unsigned>(sum));
    same("names", std::string(Letters::nameOf(0xdf)) + Letters::nameOf(0xe4) + Letters::nameOf(0xf4) + Letters::nameOf(0x7e) + Letters::nameOf(0xb1), "\xC2\xB0\xC2\xB5\xCE\xA9\xE2\x86\x92\xEF\xBD\xB1");
    result(bad.empty(), "Text display: its chip does what the HD44780U's data sheet says", bad.empty() ? say("%d facts: instructions, places, times, and 192 letters dot by dot", done + 1) : bad.substr(1, 900));
}

// ---- The glass ----------------------------------------------------------------------------------------------------------------------------
void testLetterGlass() {
    std::string bad;
    // The chip gives n rows their turns. A dot in the row whose turn it is gets the whole voltage if it is on and three fifths if not,
    // and a fifth while it is the turn of others. What counts is the mean square: so a dot that is off is as dark as one that is on
    // at a lower voltage.
    double worst = 0.0;
    for (int rows : {8, 11, 16}) {
        double on = 0.0, rest = 0.0, idle = 0.0;
        for (int turn = 0; turn < rows; ++turn) on += turn ? 0.04 : 1.0, rest += turn ? 0.04 : 0.36, idle += 0.04;
        for (double volts : {3.5, 4.5, 5.0}) {
            double at[3], less[3];
            Pane::levels(volts * volts, 4.5, 25.0, rows, at);
            Pane::levels(volts * volts * rest / on, 4.5, 25.0, rows, less), worst = std::max(worst, std::fabs(less[1] - at[0]));
            Pane::levels(volts * volts * idle / on, 4.5, 25.0, rows, less), worst = std::max(worst, std::fabs(less[1] - at[2]));
        }
        // No drive can tell dots of 16 rows further apart (Alt and Pleshko, 1974).
        if (rows == 16 && off(std::sqrt(on / rest), std::sqrt((std::sqrt(16.0) + 1.0) / (std::sqrt(16.0) - 1.0))) > 1e-9) bad += " sixteen rows are not driven in the best way;";
    }
    if (worst > 1e-9) bad += say(" a dot gets another voltage than its chip gives it: %.2g;", worst);
    // At the voltage that its maker names one reads it well: the sheets promise three to ten times as much light from one kind of dot as from the other.
    double at[3];
    Pane::levels(4.5 * 4.5, 4.5, 25.0, 16, at);
    const double ratio = at[1] / at[0];
    if (at[1] < 0.9 || ratio < 3.0 || ratio > 10.0) bad += say(" at the right voltage: %.2f and %.2f;", at[0], at[1]);
    // In the cold it needs more, in the heat less: between Crystalfontz (4.2 V, 3.8 V, 3.6 V at -20, 25, 70 degrees) and Winstar (5.2, 3.7, 3.2).
    const double cold = Pane::bestAt(1.0, -20.0), heat = Pane::bestAt(1.0, 70.0);
    if (std::fabs(Pane::bestAt(3.7, 25.0) - 3.7) > 1e-9 || cold < 4.2 / 3.8 || cold > 5.2 / 3.7 || heat > 3.6 / 3.8 || heat < 3.2 / 3.7) bad += say(" in the cold %.3f, in the heat %.3f times the voltage;", cold, heat);
    // From a tenth to nine tenths of the way takes 150 to 200 ms in a room, by all sheets; the cold makes it much slower.
    auto takes = [&](double celsius, bool darker) {
        Taught d;
        Pane p;
        p.resize(16, 2), d.tell({0x38, 0x0c, 0x06});
        if (!darker) d.put("\xFF");
        const double v = Pane::bestAt(4.5, celsius);
        for (int k = 0; k < 2000; ++k) p.pass(&d.c, v * v, 4.5, celsius, kPicture);
        const double first = p.screen.dots[0];
        d.tell({0x80}), d.put(darker ? "\xFF" : " ");
        const double want = 255.0 * (darker ? at[1] : at[0]);
        double       from = -1.0;
        for (int k = 1; k < 100000; ++k) {
            p.pass(&d.c, v * v, 4.5, celsius, 1e-3);
            const double way = (p.screen.dots[0] - first) / (want - first);
            if (from < 0.0 && way >= 0.1) from = 1e-3 * k;
            if (way >= 0.9) return 1e-3 * k - from;
        }
        return 0.0;
    };
    const double rise = takes(25.0, true), fall = takes(25.0, false), slow = takes(0.0, true);
    if (rise < 0.15 || rise > 0.2 || fall < 0.15 || fall > 0.2 || slow < 3.0 * rise || slow > 5.0 * rise) bad += say(" it takes %.0f and %.0f ms, at 0 degrees %.0f ms;", 1e3 * rise, 1e3 * fall, 1e3 * slow);
    // As it comes out of its box: a row of blocks above, nothing below. And nothing at all while nobody has joined V0.
    Letters fresh;
    Pane    p;
    p.resize(16, 2);
    for (int k = 0; k < 200; ++k) p.pass(&fresh, 25.0, 4.5, 25.0, kPicture);
    const int above = static_cast<int>(p.screen.dots[0]), below = static_cast<int>(p.screen.dots[9 * static_cast<size_t>(p.screen.w)]);
    for (int k = 0; k < 200; ++k) p.pass(&fresh, 0.0, 4.5, 25.0, kPicture);
    if (above < 200 || below > 10 || p.screen.dots[0] != 0) bad += say(" before a program has set it up: %d above, %d below, %d without a voltage;", above, below, static_cast<int>(p.screen.dots[0]));
    result(bad.empty(), "Text display: the glass shows what the voltage at V0 allows",
           bad.empty() ? say("a dot that is on shows %.1f times as much as one that is off; %.0f ms, at 0 \xC2\xB0""C %.0f ms", ratio, 1e3 * rise, 1e3 * slow) : bad.substr(1));
}

// ---- Its pins --------------------------------------------------------------------------------------------------------------------------------
// VSS VDD V0 RS RW E D0 to D7 A K: nets 0 to 14, and K at ground.
std::vector<int> lcdNets() { return {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 0}; }

void testLetterPins() {
    std::string bad, told;
    {  // At rest, with RW low: its inputs pull up with 50 to 250 uA (125 typical), its own supply and the ladder for the glass take about 1.2 mA.
        Rig       r;
        const int u = r.part(Is::Lcd16, {}, lcdNets());
        r.volts(5.0, 1), r.volts(0.5, 2), r.volts(0.0, 4), r.volts(0.0, 5), r.volts(0.0, 6), r.resistor(1e7, 3, 0);
        r.build(1e-4), r.run(2e-3);
        const double pull = -r.i(u, 6), takes = r.i(u, 1), ladder = -r.i(u, 2);
        if (pull < 50e-6 || pull > 250e-6 || takes < 1.0e-3 || takes > 1.6e-3 || off(ladder, 4.5 / 11e3) > 1e-3 || r.v(3) < 4.5)
            bad += say(" at rest: an input gives %.0f uA, VDD takes %.2f mA, V0 gives %.0f uA, an open input has %.2f V;", 1e6 * pull, 1e3 * takes, 1e6 * ladder, r.v(3));
        if (std::fabs(r.power()) > 1e-8) bad += say(" the powers do not add up: %.2g W;", r.power());
        told = say("it takes %.1f mA", 1e3 * takes);
    }
    {  // Somebody reads from it: a low line stays below 0.4 V with 1.2 mA, a high one above 2.4 V with 0.2 mA.
        Rig       r;
        r.part(Is::Lcd16, {}, lcdNets());
        r.volts(5.0, 1), r.volts(0.5, 2), r.volts(5.0, 3), r.volts(5.0, 4), r.volts(5.0, 5);
        r.part(Is::CurrentSource, {{"amps", 1.2e-3}}, {6, 1}), r.part(Is::CurrentSource, {{"amps", 0.205e-3}}, {0, 11});  // into D0; out of D5
        r.build(1e-4), r.run(2e-3);
        if (r.v(6) > 0.4 || r.v(11) < 2.4 || r.v(7) > 0.1) bad += say(" what it says: a low line has %.2f V, a high one %.2f V;", r.v(6), r.v(11));  // (a blank: 0x20)
        if (std::fabs(r.power()) > 1e-8) bad += say(" and the powers do not add up: %.2g W;", r.power());
    }
    // Its light takes what the sheets say once it is warm, and at least half of it right after it was switched on.
    struct Light {
        const char* model;
        double      volts, usual;
    };
    for (const Light& q : {Light{"Winstar WH1602B", 3.5, 0.032}, {"Newhaven NHD-0216K1Z", 5.0, 0.032}, {"Sunlike SD1602H", 4.1, 0.04}, {"1602A, blue", 5.0, 0.019}}) {
        Rig       r;
        const int u = r.model(Is::Lcd16, q.model, lcdNets());
        r.volts(q.volts, 14);
        for (int k = 1; k < 14; ++k) r.resistor(1e6, k, 0);
        r.build(0.05), r.run(1e-5);
        const double first = r.i(u, 14);
        r.run(100.0);
        if (off(r.i(u, 14), q.usual) > 0.03 || first < 0.5 * q.usual || first > r.i(u, 14)) bad += say(" the light of %s at %.1f V: %.1f mA, later %.1f mA;", q.model, q.volts, 1e3 * first, 1e3 * r.i(u, 14));
    }
    // What is too much. An LED of 20 mA lives with twice as much, and burns out at several times as much; the display goes on.
    auto after = [&](double vdd, double v0, double light, double seconds, bool& dead, std::string& fault) {
        Rig       r;
        const int u = r.part(Is::Lcd16, {{"light", 0.0}}, lcdNets());
        r.volts(vdd, 1), r.volts(v0, 2), r.volts(light, 15), r.resistor(20.0, 15, 14), r.volts(0.0, 4), r.volts(0.0, 5);
        r.build(0.01), r.run(seconds);
        dead = r.e.device(u).burnt, fault = r.e.device(u).fault;
        return r.i(u, 14);
    };
    bool        dead = false;
    std::string fault;
    if (const double i = after(5.0, 0.5, 4.2, 100.0, dead, fault); dead || !fault.empty() || i < 0.03) bad += say(" %.0f mA through its light: ", 1e3 * i) + fault + ";";
    if (const double i = after(5.0, 0.5, 9.0, 100.0, dead, fault); dead || fault.find("Its light burnt out at") != 0 || std::fabs(i) > 1e-6) bad += say(" its light outlives too much, %.0f mA;", 1e3 * i);
    after(5.0, -7.5, 3.0, 1.0, dead, fault);
    if (dead) bad += " it does not bear 12.5 V for the glass;";
    after(5.0, -8.5, 3.0, 1.0, dead, fault);
    if (!dead || fault.find("between VDD and V0") == std::string::npos) bad += " it bears 13.5 V for the glass;";
    after(-5.0, 0.0, 3.0, 1.0, dead, fault);
    if (!dead || fault.find("wrong way round") == std::string::npos) bad += " it bears its supply the wrong way round;";
    // As little as the sheet allows: 2.2 V are high and 0.6 V are low. Three resistors make that of each of the computer's wires.
    for (const bool enough : {true, false}) {
        Wired h(Is::Uno, "#include <LiquidCrystal.h>\nLiquidCrystal lcd(12, 11, 5, 4, 3, 2);\nvoid setup() { lcd.begin(16, 2); lcd.print(\"just enough\"); }\nvoid loop() {}\n");
        h.r.part(Is::Lcd16, "U1").join("U1.VSS", "GND").join("U1.VDD", "V5").join("U1.V0", "GND").join("U1.RW", "GND");
        const char* const kPairs[6][2] = {{"RS", "12"}, {"E", "~11"}, {"D4", "~5"}, {"D5", "4"}, {"D6", "~3"}, {"D7", "2"}};
        const double      high = enough ? 2.25 : 1.3, low = enough ? 0.55 : 0.3, gain = (high - low) / 5.0, all = 1.0 / (470.0 * gain), up = all * low / 5.0;  // V; siemens
        for (const auto& q : kPairs) {
            const std::string n = q[0];
            auto              resistor = [&](const char* kind, double ohms, const std::string& a, const std::string& b) {
                const std::string name = "R" + n + kind;
                h.r.part(Is::Resistor, name.c_str(), {{"ohms", ohms}}).join(name + ".1", a).join(name + ".2", b);
            };
            h.r.join(std::string("PC1.") + q[1], "P" + n).join("U1." + n, "S" + n);
            resistor("a", 470.0, "P" + n, "S" + n), resistor("b", 1.0 / up, "V5", "S" + n), resistor("c", 1.0 / (all - up - 1.0 / 470.0), "S" + n, "GND");
        }
        h.begin(), h.go(0.15);
        const std::string words = h.l.device(placeOf(h.s, "U1"))->screen()->words;
        if ((words.find("just enough") == 0) != enough) bad += say(" with %.2f V for high it shows '", high) + words + "';" + h.bad;
    }
    result(bad.empty(), "Text display: voltages and currents at its pins, its light, and what destroys it", bad.empty() ? told + "; 2.2 V are high, 0.6 V are low" : bad.substr(1, 900));
}

// ---- Its wires --------------------------------------------------------------------------------------------------------------------------------
// A board with the bare display at some of its pins. wires: as Handled::with takes them.
struct Lettered : Handled {
    Lettered(Is is, const std::string& program, const std::string& wires, Draft::Values values = {}) : Handled(is, program) {
        with(Is::Lcd16, "U1", "VSS=GND VDD=V5 V0=GND A=V5 K=GND " + wires + (wires.find("RW=") == std::string::npos ? " RW=GND" : ""), values);
    }
    std::string shows() {
        std::string t = l.device(placeOf(s, "U1"))->screen()->words;
        std::replace(t.begin(), t.end(), '\n', '|');
        return t;
    }
    const Letters& chip() const { return dynamic_cast<const TextPanel*>(l.device(placeOf(s, "U1")))->chip(); }
    std::string    within() const {  // all that it holds: its 80 places with their dots, where it writes next, and how much it has been told
        const Letters& c = chip();
        std::string    t = say("%d, %d taken, %d not, ", c.shows(false, 1e9), c.taken(), c.missed() + c.early()) + c.text(0, 40) + "|" + c.text(1, 40) + "|";
        for (int k = 0; k < 80; ++k) {
            int d[8];
            c.look(k / 40, k % 40, d);
            for (int y : d) t += static_cast<char>(y < 0 ? '-' : '0' + y);
        }
        return t;
    }
};
const char* const kLcdUno = "RS=12 E=~11 D4=~5 D5=4 D6=~3 D7=2";
const char* const kLcdPi  = "RS=GPIO16 E=GPIO12 D4=GPIO25 D5=GPIO24 D6=GPIO23 D7=GPIO18";
const char* const kLcdPico = "RS=GP17 E=GP18 D4=GP19 D5=GP20 D6=GP21 D7=GP22";

// A program that does this and that with its display, and reads its own pins in between. Every other one also uses the wires in
// ways that no library does: as inputs, dimmed, and with strokes of its own.
std::string anyLetters(unsigned seed) {
    std::mt19937 rng(seed);
    auto         below = [&](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };
    const int    wires[] = {2, 3, 4, 5, 12, 11};
    std::string  s = "#include <LiquidCrystal.h>\nLiquidCrystal lcd(12, 11, 5, 4, 3, 2);\nbyte own[8] = {4, 14, 31, 4, 4, 21, 14, 4};\nvoid setup() {\n  Serial.begin(115200);\n  lcd.begin(16, 2);\n  pinMode(8, OUTPUT);\n";
    for (int k = 0; k < 40; ++k) {
        switch (below(seed & 1 ? 18 : 14)) {
            case 0: case 1: case 2: s += say("  lcd.print(\"%c%c%c\");\n", 'a' + below(26), 'A' + below(26), '0' + below(10)); break;
            case 3: case 4: s += say("  lcd.setCursor(%d, %d);\n", below(16), below(2)); break;
            case 5: s += below(2) ? "  lcd.scrollDisplayLeft();\n" : "  lcd.scrollDisplayRight();\n"; break;
            case 6: s += below(2) ? "  lcd.cursor();\n" : "  lcd.noCursor();\n"; break;
            case 7: s += below(2) ? "  lcd.rightToLeft();\n" : "  lcd.leftToRight();\n"; break;
            case 8: s += below(3) ? "  lcd.noAutoscroll();\n" : "  lcd.autoscroll();\n"; break;
            case 9: s += say("  lcd.createChar(%d, own); own[%d] = %d; lcd.setCursor(%d, 1); lcd.write(byte(%d));\n", k % 8, below(8), below(32), below(16), k % 8); break;
            case 10: s += say("  delay(%d);\n", 1 + below(4)); break;
            case 11: s += say("  delayMicroseconds(%d);\n", 10 + below(900)); break;
            case 12: s += "  for (int p = 2; p < 6; p++) Serial.print(digitalRead(p));\n  Serial.print(digitalRead(12));\n"; break;
            case 14: {
                const int p = wires[below(6)];
                s += say("  pinMode(%d, %s); delayMicroseconds(%d); Serial.print(digitalRead(%d));\n", p, below(2) ? "INPUT" : "INPUT_PULLUP", 1 + below(300), p);
                if (below(3)) s += "  lcd.print('~');\n";
                s += say("  digitalWrite(%d, LOW); pinMode(%d, OUTPUT);\n", p, p);
                break;
            }
            case 15: s += say("  analogWrite(%d, %d); delayMicroseconds(%d); digitalWrite(%d, %d);\n", below(2) ? 5 : 3, 20 + below(200), 500 + below(5000), below(2) ? 5 : 3, below(2)); break;
            case 16: s += say("  digitalWrite(12, %d); digitalWrite(%d, %d); digitalWrite(11, HIGH); delayMicroseconds(%d); digitalWrite(11, LOW); delayMicroseconds(%d);\n", below(2), wires[below(4)], below(2), 1 + below(50), 40 + below(200)); break;
            case 17: s += say("  for (byte p = 2; p < 6; p++) digitalWrite(p, %d);\n  delayMicroseconds(%d);\n", below(2), below(400)); break;
            default: s += below(6) ? say("  digitalWrite(8, %d);\n", below(2)) : std::string("  lcd.clear();\n"); break;
        }
    }
    return s + "  Serial.println(\" done\");\n}\nvoid loop() {}\n";
}

// The boards tell a display what a program sends, without each edge at the wires, as long as nobody can see a difference.
void testLetterStrokes(unsigned from, unsigned seeds) {
    std::string bad;
    long long   few = 0, many = 0;
    int         bytes = 0;
    for (unsigned seed = from; seed < from + seeds; ++seed) {
        std::string                shows[4], says[4], within[4];
        std::vector<std::uint32_t> dots[4];
        for (int way = 0; way < 4; ++way) {  // the short one; edge by edge; the short one while the circuit changes; with a probe at a wire
            Lettered h(Is::Uno, anyLetters(seed), kLcdUno);
            partOf(h.r.d.sheet, "PC1").put("buses", way == 1 ? 1.0 : 0.0);
            h.with(Is::Resistor, "R1", "1=8 2=GND", {{"ohms", 1000.0}});
            if (way == 3) h.probe("x", "U1.D6");
            h.begin(1.0);
            std::mt19937 rng(seed + 77);
            double       left = 0.3;
            while (way == 2 && left > 0.05) {
                const double dt = 1e-4 * (1 + static_cast<double>(rng() % 200));
                h.go(dt), left -= dt;
                if (rng() % 3) h.put("R1", "ohms", 500.0 + static_cast<double>(rng() % 1000));
                else if (h.s.part(partOf(h.s, "R1").id) >= 0) partOf(h.s, "R1").at.x += rng() % 2 ? 40 : -40, h.l.update(h.s);  // (it comes off, or goes back to its place)
            }
            h.go(left);
            const Screen* q = h.l.device(placeOf(h.s, "U1"))->screen();
            shows[way] = h.shows(), says[way] = h.said(), dots[way] = q->dots, within[way] = h.within();
            if (way == 1) bytes += h.chip().taken();
            if (way < 2) (way ? many : few) += h.l.engine()->steps();
            if (!(seed & 1) && h.chip().missed() + h.chip().early() > 0) bad += say(" program %u: %d bytes came while it was busy;", seed, h.chip().missed() + h.chip().early());
            bad += h.bad;
        }
        for (int way : {0, 2, 3}) {
            int apart = 0;  // of 255: the glass is worked out 84 times a second, and not at the same moments
            for (size_t k = 0; k < dots[1].size(); ++k) apart = std::max(apart, std::abs(static_cast<int>(dots[way][k]) - static_cast<int>(dots[1][k])));
            if (shows[way] != shows[1] || within[way] != within[1] || apart > 20) bad += say(" program %u, way %d: '", seed, way) + shows[way] + "' instead of '" + shows[1] + say("', dots %d apart;", apart);
            if (says[way] != says[1]) bad += say(" program %u, way %d: it reads '", seed, way) + says[way] + "' at its pins instead of '" + says[1] + "';";
        }
        if (says[1].find("done") == std::string::npos) bad += say(" program %u has not finished: ", seed) + says[1];
    }
    if (few * 2 > many) bad += say(" the short way takes %lld steps instead of %lld;", few, many);
    result(bad.empty(), "Text display: the short way over its wires ends as the long one does", bad.empty() ? say("%u programs, %d bytes; %lld steps instead of %lld", seeds, bytes, few, many) : bad.substr(1, 900));
}

// ---- Libraries --------------------------------------------------------------------------------------------------------------------------------
void testLetterLibraries() {
    std::string bad;
    int         done = 0;
    auto        ends = [&](const char* what, Lettered&& h, const std::string& want, const std::string& says = "", double seconds = 0.4) {
        h.begin(), h.go(seconds), ++done;
        if (h.shows() != want) bad += std::string(" ") + what + ": '" + h.shows() + "' instead of '" + want + "' " + h.said() + ";";
        if (!says.empty()) h.says(what, says);
        if (h.chip().missed()) bad += say(" %s: %d bytes came too fast;", what, h.chip().missed());
        bad += h.bad;
    };
    auto sketch = [](const std::string& body, const char* made = "LiquidCrystal lcd(12, 11, 5, 4, 3, 2);", const char* size = "16, 2") {
        return std::string("#include <LiquidCrystal.h>\n") + made + "\nbyte heart[8] = {0, 10, 31, 31, 14, 4, 0, 0};\nvoid setup() {\n  Serial.begin(115200);\n  lcd.begin(" + size + ");\n" + body + "}\nvoid loop() {}\n";
    };
    const std::string blank(16, ' ');
    // ---- LiquidCrystal.h
    ends("what it prints", {Is::Uno, sketch("  lcd.print(3.14159, 3); lcd.print(' '); lcd.print(255, HEX); lcd.write(0xDF); lcd.print(F(\" flash\"));\n  lcd.setCursor(2, 1); Serial.print(lcd.print(String(\"n=\") + 7)); lcd.print(-12L); lcd.print(true);\n"), kLcdUno},
         "3.142 FF\xC2\xB0 flash |  n=7-121       ", "3");
    ends("to and fro", {Is::Uno, sketch("  lcd.print(\"0123456789\"); for (int i = 0; i < 3; i++) lcd.scrollDisplayLeft();\n  lcd.scrollDisplayRight(); lcd.setCursor(9, 1); lcd.rightToLeft(); lcd.print(\"abc\"); lcd.leftToRight(); lcd.print('x');\n"), kLcdUno},
         "23456789        |    xcba        ");
    ends("the text moves", {Is::Uno, sketch("  lcd.setCursor(15, 0); lcd.autoscroll(); lcd.print(\"moves\"); lcd.noAutoscroll(); lcd.print('!');\n"), kLcdUno}, "          moves!|" + blank);
    ends("off and on", {Is::Uno, sketch("  lcd.print(\"x\"); lcd.noDisplay(); Serial.print(1); lcd.home(); lcd.print(\"yes\"); lcd.cursor(); lcd.blink(); lcd.noBlink(); lcd.noCursor(); lcd.display();\n"), kLcdUno}, "yes             |" + blank, "1");
    ends("a letter of its own", {Is::Uno, sketch("  lcd.createChar(3, heart); lcd.clear(); lcd.write(byte(3)); lcd.print(\" \\x03\");\n"), kLcdUno}, "# #             |" + blank);
    ends("eight wires", {Is::Uno, sketch("  lcd.print(\"eight\"); lcd.setCursor(0, 1); lcd.print(\"wires\");\n", "LiquidCrystal lcd(12, 11, 6, 7, 8, 9, 5, 4, 3, 2);"), std::string(kLcdUno) + " D0=~6 D1=7 D2=8 D3=~9"}, "eight           |wires           ");
    ends("with RW", {Is::Uno, sketch("  lcd.print(\"RW is low\");\n", "LiquidCrystal lcd(12, 10, 11, 5, 4, 3, 2);"), std::string(kLcdUno) + " RW=~10"}, "RW is low       |" + blank);
    ends("four lines", {Is::Uno, sketch("  for (int y = 0; y < 4; y++) { lcd.setCursor(y, y); lcd.print(\"line \"); lcd.print(y); }\n", "LiquidCrystal lcd(12, 11, 5, 4, 3, 2);", "20, 4"), kLcdUno, {{"size", 1.0}}},
         "line 0              | line 1             |  line 2            |   line 3           ");
    ends("on an ESP32", {Is::Esp32, sketch("  lcd.print(\"ESP32\");\n", "LiquidCrystal lcd(19, 23, 18, 17, 16, 15);"), "RS=D19 E=D23 D4=D18 D5=TX2 D6=RX2 D7=D15"}, "ESP32           |" + blank);
    ends("on a Pico", {Is::Pico, sketch("  lcd.print(\"Pico\");\n", "LiquidCrystal lcd(17, 18, 19, 20, 21, 22);"), kLcdPico}, "Pico            |" + blank);
    // ---- RPLCD
    const std::string plcd = "from RPi import GPIO\nfrom RPLCD.gpio import CharLCD\nimport time\nlcd = CharLCD(numbering_mode=GPIO.BCM, pin_rs=16, pin_e=12, pins_data=[25, 24, 23, 18], cols=16, rows=2";
    ends("RPLCD by places", {Is::Pi4, "from RPLCD.gpio import CharLCD\nfrom RPi import GPIO\nlcd = CharLCD(numbering_mode=GPIO.BOARD, pin_rs=36, pin_rw=37, pin_e=32, pins_data=[22, 18, 16, 12], cols=16, rows=2)\n"
                                      "lcd.write_string('Hello\\r\\n  World!')\nprint(lcd.cursor_pos, lcd.cursor_mode, lcd.display_enabled, lcd.lcd.cols)\n", std::string(kLcdPi) + " RW=GPIO26"},
         "Hello           |  World!        ", "(1, 8) hide True 16\n");
    ends("RPLCD and the ends of lines", {Is::Pi4, plcd + ", charmap='A00')\nlcd.write_string('1234567890123456\\n\\rabc 21.5\xC2\xB0""C')\nlcd.cursor_pos = (1, 13)\nlcd.write_string('end')\nprint(lcd.cursor_pos)\n"
                                                  "lcd.text_align_mode = 'right'\nlcd.cursor_pos = (0, 15)\nlcd.write_string('xyz')\nprint(lcd.cursor_pos)\n", kLcdPi},
         "1234567890123zyx|abc 21.5\xC2\xB0""C   end", "(0, 0)\n(0, 12)\n");
    ends("RPLCD's letters", {Is::Pi4, plcd + ")\nlcd.create_char(0, (0, 10, 31, 31, 14, 4, 0, 0))\nlcd.write_string('\\x00 21\xC2\xB0""C \xC3\xA4')\nlcd.shift_display(2)\nlcd.shift_display(-1)\nlcd.home()\nlcd.write_string('\\x00!')\n", kLcdPi},
         "#!21 C \xC2\xB5        |" + blank);  // (it takes the glass for one with European letters, as the real one does: no degree sign, and for the German one a Greek)
    ends("RPLCD's mistakes", {Is::Pi4, plcd + ")\nfor what in ('lcd.cursor_pos = (2, 0)', 'lcd.backlight_enabled = True', 'lcd.cursor_mode = 3', 'CharLCD(pin_rs=1)', 'CharLCD(numbering_mode=GPIO.BCM, pin_rs=16, pin_e=12, pins_data=[1, 2])'):\n"
                                       "    try:\n        exec(what)\n    except ValueError as e:\n        print(e)\n", kLcdPi},
         blank + "|" + blank, "Cursor position (2, 0) invalid on a 2x16 LCD.\nYou did not configure a GPIO pin for backlight control!\nCursor mode must be one of `hide`, `line` or `blink`.\n"
                             "Invalid GPIO numbering mode: None, must be either GPIO.BOARD or GPIO.BCM.\nThere should be exactly 4 or 8 data pins.\n");
    ends("RPLCD as older programs have it", {Is::Pi4, "from RPi import GPIO\nfrom RPLCD import CharLCD, cleared, cursor\nlcd = CharLCD(numbering_mode=GPIO.BCM, pin_rs=16, pin_e=12, pins_data=[25, 24, 23, 18], cols=16, rows=2)\nlcd.write_string('gone')\n"
                                                      "with cleared(lcd):\n    lcd.write_string('there')\nwith cursor(lcd, 1, 3):\n    lcd.write_string('here')\n", kLcdPi}, "there           |   here         ");
    // ---- Adafruit's two
    const std::string pins = "digitalio.DigitalInOut(board.D16), digitalio.DigitalInOut(board.D12), digitalio.DigitalInOut(board.D25), digitalio.DigitalInOut(board.D24), digitalio.DigitalInOut(board.D23), digitalio.DigitalInOut(board.D18), 16, 2";
    ends("adafruit_character_lcd", {Is::Pi5, "import board, digitalio\nimport adafruit_character_lcd.character_lcd as characterlcd\nlcd = characterlcd.Character_LCD_Mono(" + pins + ")\nlcd.message = 'Hello\\nCircuitPython'\nlcd.cursor_position(9, 0)\n"
                                             "lcd.column_align = True\nlcd.message = 'ab\\ncd'\nlcd.cursor = True\nlcd.create_char(1, [0, 10, 31, 31, 14, 4, 0, 0])\nlcd.cursor_position(99, 0)\nlcd.message = '\\x01'\nprint(lcd.cursor, lcd.blink, lcd.display, repr(lcd.message))\n"
                                             "try:\n    lcd.backlight = True\nexcept AttributeError:\n    print('no pin for its light')\n", kLcdPi},
         "Hello    ab    #|CircuitPycdon   ", "True False True '\\x01'\nno pin for its light\n", 0.6);
    {  // ... whose light is at a pin
        Lettered h(Is::Pi4, "import time, board, digitalio\nfrom adafruit_character_lcd.character_lcd import Character_LCD_Mono\nlcd = Character_LCD_Mono(" + pins + ", digitalio.DigitalInOut(board.D20))\ntime.sleep(0.3 - time.monotonic() % 0.3)\nlcd.backlight = False\nlcd.clear()\nlcd.message = 'dark'\n", kLcdPi);
        h.with(Is::Resistor, "R1", "1=GPIO20 2=GND").begin(), h.go(0.1);
        const int pin = placeOf(h.s, "R1");
        const double first = h.l.across(pin);
        h.go(0.7);
        if (h.shows() != "dark            |" + blank || first < 3.0 || h.l.across(pin) > 0.1) bad += say(" its light: %.2f V, then %.2f V, '", first, h.l.across(pin)) + h.shows() + "';" + h.said();
    }
    ends("Adafruit_CharLCD", {Is::PiZero, "import time\nimport Adafruit_CharLCD as LCD\nlcd = LCD.Adafruit_CharLCD(16, 12, 25, 24, 23, 18, 16, 2, 20, enable_pwm=True, invert_polarity=False, initial_backlight=0.25)\nlcd.message('Hello\\nworld!')\n"
                                          "lcd.set_cursor(10, 1)\nlcd.message('there')\nlcd.show_cursor(True)\nlcd.move_left()\nlcd.move_right()\nlcd.create_char(2, [1, 2, 4, 8, 16, 8, 4, 2])\nlcd.set_cursor(15, 0)\nlcd.message('\\x02')\n", std::string(kLcdPi) + ""},
         "Hello          #|world!    there ", "", 0.6);
    // ---- MicroPython
    const std::string micro = "from machine import Pin\nfrom gpio_lcd import GpioLcd\nlcd = GpioLcd(";
    ends("gpio_lcd", {Is::Pico, micro + "rs_pin=Pin(17), enable_pin=Pin(18), d4_pin=Pin(19), d5_pin=Pin(20), d6_pin=Pin(21), d7_pin=Pin(22), num_lines=2, num_columns=16)\nlcd.custom_char(1, bytearray([4, 14, 31, 4, 4, 4, 4, 0]))\nlcd.putstr('It works!\\nSecond ' + chr(1))\nlcd.move_to(3, 0)\nlcd.putstr('is')\n", kLcdPico},
         "It isrks!       |Second #        ");
    ends("its first four pins", {Is::Pico, micro + "Pin(17), Pin(18), Pin(19), Pin(20), Pin(21), Pin(22), backlight_pin=Pin(28))\nlcd.putstr('0123456789abcdefghij')\nprint(Pin(28).value())\nlcd.backlight_off()\nprint(Pin(28).value())\n", kLcdPico}, "0123456789abcdef|ghij            ", "1\n0\n");
    ends("with eight wires", {Is::Pico, micro + "Pin(17), Pin(18), Pin(2), Pin(3), Pin(4), Pin(5), Pin(19), Pin(20), Pin(21), Pin(22), Pin(16))\nlcd.putstr('eight wires')\nlcd.display_off()\nlcd.display_on()\n", std::string(kLcdPico) + " D0=GP2 D1=GP3 D2=GP4 D3=GP5 RW=GP16"},
         "eight wires     |" + blank);
    result(bad.empty(), "Text display: LiquidCrystal, RPLCD, two of Adafruit's, gpio_lcd", bad.empty() ? say("%d programs on six boards", done + 1) : bad.substr(1, 1200));
}

// ---- What goes wrong with it ------------------------------------------------------------------------------------------------------------------
void testLetterMistakes() {
    Mistakes          m;
    const std::string says = "#include <LiquidCrystal.h>\nLiquidCrystal lcd(12, 11, 5, 4, 3, 2);\nvoid setup() { lcd.begin(16, 2); lcd.print(\"seen\"); }\nvoid loop() {}\n";
    auto              shown = [](const Live& l) {
        const Device* d = l.device(placeOf(l.sheet(), "U1"));
        const auto    c = dynamic_cast<const TextPanel*>(d)->contrast();
        return d->screen()->words.find("seen") == 0 && c.on > 0.7 && c.off < 0.3;
    };
    // Everything right, but for the pins that are named here.
    auto sheet = [&](const std::string& wires, Draft::Values values = {{"glass", 4.9}}, const std::string& program = "", Is board = Is::Uno) {
        Handled h(board, program.empty() ? says : program);
        std::string all = wires;
        for (const char* q : {"VSS=GND", "VDD=V5", "V0=GND", "RW=GND", "A=V5", "K=GND", "RS=12", "E=~11", "D4=~5", "D5=4", "D6=~3", "D7=2"}) {
            const std::string pin = std::string(q).substr(0, std::string(q).find('='));
            if (all.find(pin + "=") == std::string::npos) all += std::string(" ") + q;
        }
        std::string joined;
        std::istringstream in(all);
        for (std::string one; in >> one;)
            if (one.back() != '=') joined += one + " ";  // ("RW=": it stays open)
        h.with(Is::Lcd16, "U1", joined, values);
        return h.r.done();
    };
    m.look("RW open", sheet("RW="), "RW of U1 hangs in the air", 0.5, true, shown);
    m.look("V0 open", sheet("V0=", {{"glass", 3.7}}), "V0 of U1 is not connected", 0.5, true, shown);
    m.look("V0 open at 3.3 V", sheet("V0= VDD=3V3", {{"glass", 3.7}}), "V0 of U1 is not connected", 0.5, true);
    m.look("E open", sheet("E="), "E of U1", 0.5, false);
    m.look("RS open", sheet("RS="), "RS of U1", 0.5, false);
    m.look("two data wires open", sheet("D5= D6="), "D5, D6 of U1 are not connected", 0.5, false);
    m.look("two of the lower four", sheet("D0=8 D1=~9"), "Only some of D0 to D3 of U1", 0.5, false);
    m.look("no light on blue", sheet("A= K="), "The light of U1 is not connected", 0.5, false);
    m.look("half a light", sheet("K="), "K of U1 is not connected", 0.5, false);
    m.look("two wires swapped", sheet("D4=4 D5=~5"), "The program takes other pins for U1 than its wires do", 1.2, false);
    m.look("a wire at another pin", sheet("E=~10"), "The program takes other pins for U1 than its wires do", 1.2, false);
    auto tells = [&](const char* name, const Sheet& s, const char* words) {  // which ones they are stands below
        Live l;
        l.window(0.5), l.update(s), l.run(0.8, kPatience);
        for (const Finding& f : review(l))
            if (f.why.find(words) != std::string::npos) return;
        m.bad += std::string(" ") + name + ": it is not said that " + words + ";";
        for (const Finding& f : review(l)) m.bad += " " + f.why;
    };
    tells("two wires swapped", sheet("D4=4 D5=~5"), "D4 leads to 4, the program uses ~5 for it. D5 leads to ~5, the program uses 4 for it.");
    tells("a wire at another pin", sheet("E=~10"), "E leads to ~10, the program uses ~11 for it.");
    m.look("RW at the supply", sheet("RW=V5"), "RW of U1 is high", 1.2, false);
    m.look("only 3.3 V", sheet("VDD=3V3"), "can hardly be seen: its glass has only 3.3 V", 0.5, false);
    m.look("too much for the glass", sheet("", {{"glass", 3.7}}), "but all of its dots: its glass has 5.0 V", 0.5, false);
    auto knob = [&](double turn, double glass) {
        Handled h(Is::Uno, says);
        h.with(Is::Lcd16, "U1", "VSS=GND VDD=V5 V0=V0 RW=GND A=V5 K=GND " + std::string(kLcdUno), {{"glass", glass}}).with(Is::Pot, "RV1", "1=GND wiper=V0 2=V5", {{"ohms", 1e4}, {"turn", turn}});
        return h.r.done();
    };
    for (double turn : {2.0, 60.0}) m.look(say("a knob at %.0f %%", turn).c_str(), knob(turn, 3.7), "its glass has", 0.5, true, shown);  // one makes all dots show, the other nothing
    // The glass needs more in the cold, and less in the heat. There a click sets what is best in that air, or the next to it that the supply gives.
    auto air   = [](Sheet s, double celsius) { return s.setOption("celsius", celsius), s; };
    auto screw = [&](double turn) {
        Handled h(Is::Uno, "#include <LiquidCrystal_I2C.h>\nLiquidCrystal_I2C lcd(0x27, 16, 2);\nvoid setup() { lcd.init(); lcd.backlight(); lcd.print(\"seen\"); }\nvoid loop() {}\n");
        h.with(Is::TextLcd, "U1", "VCC=V5 GND=GND SDA=A4 SCL=A5", {{"contrast", turn}});
        return h.r.done();
    };
    auto legible = [&](const Live& l) { return dynamic_cast<const TextPanel*>(l.device(placeOf(l.sheet(), "U1")))->contrast().on > 0.5; };
    m.look("a screw in the cold", air(screw(50.0), -20.0), "can hardly be seen: its glass has only 4.5 V", 1.0, true, legible);
    m.look("a screw in the heat", air(screw(100.0), 70.0), "but all of its dots: its glass has 5.0 V", 1.0, true, shown);
    m.look("a knob in the cold", air(knob(6.0, 4.5), -20.0), "can hardly be seen: its glass has only 4.5 V", 0.5, true, legible);
    m.look("a knob in the heat", air(knob(0.0, 4.5), 85.0), "but all of its dots: its glass has 5.0 V", 0.5, true, shown);
    m.look("the knob does not help", air(knob(6.0, 4.5), -40.0), "can hardly be seen: its glass has only 4.5 V", 0.5, false);
    tells("the knob does not help", air(knob(6.0, 4.5), -40.0), "V0 may be below ground, though: \xE2\x88\x92" "1.4 V there would do it.");
    {  // What it says there is true: with a battery whose plus is at ground.
        Handled h(Is::Uno, says);
        h.with(Is::Lcd16, "U1", "VSS=GND VDD=V5 V0=V0 RW=GND A=V5 K=GND " + std::string(kLcdUno), {{"glass", 4.5}}).with(Is::Battery, "BT1", "+=GND -=V0", {{"volts", 1.5}});
        Live l;
        l.window(0.5), l.update(air(h.r.done(), -40.0)), l.run(0.8, kPatience);
        if (!shown(l)) m.bad += " with a battery below ground its letters do not show at -40 degrees;";
        for (const Finding& f : review(l))
            if (f.level != Finding::Note) m.bad += " below ground: " + f.text + ";";
    }
    const std::string one = "#include <LiquidCrystal.h>\nLiquidCrystal lcd(12, 11, 5, 4, 3, 2);\nvoid setup() { lcd.print(\"seen\"); }\nvoid loop() {}\n";
    m.look("one line only", sheet("", {{"glass", 4.9}}, one), "The program drives only one line of U1", 0.5, false);
    const std::string fast = "const byte pins[] = {5, 4, 3, 2};\nvoid four(byte v) {\n  for (byte i = 0; i < 4; i++) digitalWrite(pins[i], v >> i & 1);\n  digitalWrite(11, HIGH);\n  digitalWrite(11, LOW);\n}\n"
                             "void tell(byte v, bool letter) {\n  digitalWrite(12, letter);\n  four(v >> 4);\n  four(v);\n}\nvoid setup() {\n  pinMode(12, OUTPUT);\n  pinMode(11, OUTPUT);\n  for (byte p : pins) pinMode(p, OUTPUT);\n"
                             "  delay(50);\n  four(3); delay(5); four(3); delay(5); four(3); delay(1); four(2); delay(1);\n  tell(0x28, 0); tell(0x0c, 0); tell(0x06, 0);\n  tell(1, 0);\n  for (char c : \"seen\") if (c) tell(c, 1);\n}\nvoid loop() {}\n";
    m.look("no wait after wiping", sheet("", {{"glass", 4.9}}, fast), "U1 was still busy when the next byte came", 0.5, false);
    m.look("nobody tells it anything", sheet("", {{"glass", 4.9}}, "void setup() { for (byte p : {12, 11, 5, 4, 3, 2}) pinMode(p, OUTPUT); }\nvoid loop() {}\n"), "Nothing has come to U1 yet", 1.2, false);
    {  // its supply comes from a pin, and the program begins at once
        std::string hasty = fast;
        hasty.replace(hasty.find("  delay(50);"), 12, "  pinMode(8, OUTPUT);\n  delay(50);\n  digitalWrite(8, HIGH);");
        for (size_t k; (k = hasty.find("delay(5); ")) != std::string::npos;) hasty.erase(k, 10);
        Handled h(Is::Uno, hasty);
        h.with(Is::Lcd16, "U1", "VSS=GND VDD=8 V0=GND RW=GND A=V5 K=GND " + std::string(kLcdUno), {{"glass", 4.9}});
        m.look("before it was ready", h.r.done(), "Everything came too early for U1", 1.2, false);
    }
    m.look("its 5 V at a Pico", sheet("RS=GP17 E=GP18 D4=GP19 D5=GP20 D6=GP21 D7=GP22 RW=GP16", {{"glass", 4.9}},
                                      "from machine import Pin\nfrom gpio_lcd import GpioLcd\nlcd = GpioLcd(Pin(17), Pin(18), Pin(19), Pin(20), Pin(21), Pin(22), rw_pin=Pin(16))\nlcd.putstr('seen')\n", Is::Pico),
           "U1 can answer PC1 with 5.0 V", 0.5, false);
    // Its light: a wire where the resistor was in the ready circuit, and a resistor that is too small.
    auto light = [&](double ohms, double own) {
        bool  whole = true;
        Sheet s     = opened(*exampleNamed("hello"), &whole);
        Spot  a, b;
        if (!whole || !s.pinAt("R1.1", a) || !s.pinAt("R1.2", b)) m.bad += " 'hello' has no R1 any more;";
        partOf(s, "LCD1").put("light", own);
        if (ohms > 0.0) return partOf(s, "R1").put("ohms", ohms), s;
        s.erase({partOf(s, "R1").id}), s.join({a, b}), s.tidy();
        return s;
    };
    m.look("a small resistor for its light", light(33.0, 0.0), "The light of LCD1 carries", 1.0, true);
    m.look("none at all", light(0.0, 0.0), "Its light burnt out at", 3.0, true);
    m.look("one that is too small", light(4.7, 0.0), "Its light burnt out at", 20.0, true);
    m.look("its light the wrong way round", sheet("A=GND K=V5"), "The light of U1 is the wrong way round", 0.5, false);
    m.look("no supply", sheet("VDD=GND"), "U1 does not run", 0.5, false);
    result(m.bad.empty(), "Text display: what goes wrong with it is found", m.bad.empty() ? say("%d mistakes, %d of them mended by a click", m.found, m.mended) : m.bad.substr(1, 1500));
}

// ---- Its ready circuits ------------------------------------------------------------------------------------------------------------------------
void testLetterCircuits() {
    std::string bad;
    int         done = 0;
    auto        words = [](Runner& r) {
        std::string t = r.l.device(r.at("LCD1"))->screen()->words;
        std::replace(t.begin(), t.end(), '\n', '|');
        t.resize(std::max<size_t>(t.size(), 33), ' ');  // (at the very beginning there is nothing)
        return t;
    };
    auto reads = [&](const char* key, const std::string& got, const std::string& want) {
        ++done;
        if (got != want) bad += std::string(" ") + key + ": '" + got + "' instead of '" + want + "';";
    };
    auto check = [&](const char* what, double got, double want, double within) {
        ++done;
        if (!(std::fabs(got - want) <= within)) bad += say(" %s %.4g instead of %.4g;", what, got, want);
    };
    {
        Runner r("hello");
        r.go(2.25), reads("hello", words(r), "hello, world!   |2 seconds       ");
        // The knob: what its two halves and the five resistors in the display make of 5 V.
        for (double turn : {6.0, 30.0, 0.0}) {
            r.put("RV1", "turn", turn), r.go(0.3);
            const double rail = r.l.volts(r.at("LCD1"), 1), low = std::max(1.0, 100.0 * turn), high = 1e4 - 100.0 * turn, v0 = rail * (1.0 / high + 1.0 / kLadder) / (1.0 / high + 1.0 / kLadder + 1.0 / low);
            check("V between VDD and V0:", dynamic_cast<const TextPanel*>(r.l.device(r.at("LCD1")))->contrast().volts, rail - v0, 0.02);
        }
    }
    {
        Runner r("typed");
        auto   light = [&] { return r.l.record.figures(traceOf(r.l, "V(light)"), r.l.time() - 0.04, r.l.time()).mean / 3.25; };
        r.go(1.0), reads("typed", words(r), "Type something! |                "), check("the light waits at", light(), 0.2, 0.02);
        r.l.computer(r.at("PI1"))->type("hello from here");
        std::string seen;
        for (int k = 0; k < 40 && seen.empty(); ++k) r.go(0.1), seen = words(r).substr(17, 15) == "hello from here" ? "all of it" : "";
        reads("typed", seen, "all of it"), check("and runs at", light(), 1.0, 0.02);
        r.go(5.0), reads("typed", words(r), "Type something! |                "), check("until it waits again at", light(), 0.2, 0.02);
    }
    {  // Somebody plays: he jumps whenever a cactus is two places away.
        Runner r("jump");
        auto   play = [&](double seconds, const std::function<bool(const std::string&)>& until) {
            for (double t = 0.0; t < seconds; t += 0.03) {
                const std::string t2 = words(r).substr(17);
                r.press("S1", t2[4] == '#'), r.go(0.03);
                if (until(words(r))) return true;
            }
            return false;
        };
        ++done;
        if (!play(25.0, [](const std::string& t) { return t.substr(14, 2) == " 5"; })) bad += " jump: he does not get over five cacti: '" + words(r) + "';";
        r.press("S1", false), r.go(5.0), reads("jump", words(r), "He fell! 5 cacti|S1: once more   ");
        r.press("S1", true), r.go(0.1), r.press("S1", false), r.go(0.5), reads("jump", words(r).substr(0, 16), "               0");
        if (!r.l.error().empty() || !r.l.events().empty()) bad += " jump: " + r.l.error() + (r.l.events().empty() ? "" : r.l.events()[0].text) + ";";
    }
    result(bad.empty(), "Text display: its three ready circuits", bad.empty() ? say("%d facts: a knob, a line that is typed, a game with five jumps", done) : bad.substr(1, 900));
}

}  // namespace
