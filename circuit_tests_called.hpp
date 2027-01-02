// =============================================================================
//  circuit_tests_called.hpp  -  checks of computers that other computers call over
//                               I2C: the Arduinos, a Pico, an ESP32, MicroPython,
//                               the chip itself, and what people do wrong
// =============================================================================
//  A part of circuit_tests.cpp, whose helpers it uses. What a board does when it
//  is called is compared with its library: Wire of the Arduino IDE (32 bytes, one
//  message at a time, the clock held down while a function of the program runs),
//  Wire of arduino-pico and of arduino-esp32, and machine.I2CTarget of MicroPython,
//  whose own test says which events and which memory have to come out. What the
//  chip itself does is compared with the status codes for its four modes in the
//  data sheet of the ATmega328P, chapter "2-wire Serial Interface".
// =============================================================================
#pragma once

namespace {

// ---- Several computers on the two wires -----------------------------------------------------------------------------------------------------
// Each board gets its ground and its two pins of the bus. A sketch is told by "void setup()", machine code by the colon that its text
// begins with.
struct Party {
    Draft       d{"", ""};
    Sheet       s;
    Live        l;
    std::string bad;
    int         boards = 0;
    bool        begun  = false;

    Party& join(const std::string& pin, const char* net) {
        Spot at;
        if (!d.sheet.pinAt(pin, at)) d.trouble += " there is no pin " + pin;
        else if (std::string(net) == "GND") d.ground(at.x, at.y);
        else d.label(net, at.x, at.y);
        return *this;
    }
    Party& add(Is is, const char* name, const std::string& program, const char* sda = nullptr, const char* scl = nullptr) {
        const bool avr = is == Is::Uno || is == Is::Nano, esp = is == Is::Esp32, pi = is == Is::Pi4;
        Part&      p   = d.put(is, name, 80 * boards++, 0);
        p.text = program;
        if (!program.empty() && program[0] == ':') p.put("chip", 1.0);
        else if (program.find("void setup()") != std::string::npos && boardOf(is).both) p.put("language", 1.0);
        const std::string me = name;  // (from here on the part may lie somewhere else)
        return join(me + ".GND", "GND").join(me + "." + (sda ? sda : avr ? "A4" : esp ? "D21" : pi ? "GPIO2" : "GP4"), "SDA").join(me + "." + (scl ? scl : avr ? "A5" : esp ? "D22" : pi ? "GPIO3" : "GP5"), "SCL");
    }
    // Resistors from the two wires to a pin that supplies them.
    Party& lifted(const char* pin, double ohms = 4700.0) {
        d.put(Is::Resistor, "R1", 0, 90, 0, {{"ohms", ohms}}), d.put(Is::Resistor, "R2", 20, 90, 0, {{"ohms", ohms}});
        return join("R1.1", "SDA").join("R2.1", "SCL").join("R1.2", "UP").join("R2.2", "UP").join(pin, "UP");
    }
    Sheet drawn() {
        if (!d.trouble.empty()) bad += " drawn wrongly:" + d.trouble + ";";
        return d.done();
    }
    Party& go(double seconds) {
        if (!begun) s = drawn(), begun = true, l.window(0.05), l.update(s);
        for (const double end = l.time() + seconds; l.time() < end - 1e-9 && l.error().empty();) l.run(std::min(0.05, end - l.time()), kPatience);
        if (!l.error().empty()) bad += " " + l.error() + ";";
        return *this;
    }
    const Computer& pc(const char* name) { return *l.computer(placeOf(s, name)); }
    std::string     said(const char* name) {
        const Computer& c = pc(name);
        std::string     t = linesOf(c.program().printed());
        if (const ScriptError& e = c.mistake(); !e.text.empty()) t += say("(mistake in line %d: ", e.line) + e.text + ")\n";
        return t;
    }
    Party& says(const char* name, const std::string& want) {  // its program has to have printed just this
        if (const std::string x = differs(said(name), want); !x.empty()) bad += std::string(" ") + name + x;
        return *this;
    }
    std::string found() {  // what the review finds: each with its reason, one to a line
        std::string all;
        for (const Finding& f : review(l))
            if (f.text != "Nothing is on the scope.") all += f.text + " | " + f.why + "\n";
        return all;
    }
    Party& finds(const char* what) {
        if (const std::string all = found(); all.find(what) == std::string::npos) bad += std::string(" the review does not say '") + what + "' but '" + all.substr(0, 400) + "';";
        return *this;
    }
    Party& content() {  // it finds nothing
        if (const std::string all = found(); !all.empty()) bad += " the review says '" + all.substr(0, 400) + "';";
        return *this;
    }
    void tells(const char* title, const std::string& what) { result(bad.empty(), title, bad.empty() ? what : bad.substr(1, 900)); }
};

// What a computer has said over I2C, as the one that called or as the one that was called: "w30:6869 r30:0161 w31:!1 ", with ! before how
// it ended if that was not well.
std::string calledTalk(const Computer& c, bool called) {
    std::string t;
    for (const Spoken& x : c.spoken()) {
        if (x.bus != 'I' || x.called != called) continue;
        t += say("%c%02X:", x.read ? 'r' : 'w', static_cast<unsigned>(x.address));
        for (const char b : x.bytes) t += say("%02X", static_cast<unsigned>(static_cast<unsigned char>(b)));
        t += x.end ? say("!%d ", x.end) : std::string(" ");
    }
    return t;
}

// ---- Two Arduinos ----------------------------------------------------------------------------------------------------------------------------
// Writes "hi", reads 6 bytes and 3, writes "there" and reads 6 without a STOP between them, reads 20, and calls an address that
// nobody has.
const char* const kCalledAsks = R"cpp(#include <Wire.h>
void show(int n) {
  Serial.print(n); Serial.print(":");
  while (Wire.available()) { int b = Wire.read(); Serial.print(' '); if (b >= 32 && b < 127) Serial.print((char)b); else Serial.print(b); }
  Serial.println();
}
void setup() {
  Serial.begin(115200);
  Wire.begin();
  delay(20);
  Wire.beginTransmission(0x30); Wire.write("hi"); Serial.println(Wire.endTransmission());
  delay(5);
  show(Wire.requestFrom(0x30, 6));
  delay(5);
  show(Wire.requestFrom(0x30, 3));
  delay(5);
  Wire.beginTransmission(0x30); Wire.write("there"); Serial.println(Wire.endTransmission(false));
  show(Wire.requestFrom(0x30, 6));
  delay(5);
  show(Wire.requestFrom(0x30, 20));
  delay(5);
  Wire.beginTransmission(0x31); Serial.println(Wire.endTransmission());
}
void loop() {}
)cpp";
// Answers whoever reads with a count and "abcde", and says what has come.
const char* const kCalledEcho = R"cpp(#include <Wire.h>
volatile byte asked = 0, events = 0, len = 0;
char kept[40];
void receiveEvent(int n) {
  events++;
  len = 0;
  while (Wire.available() && len < 39) kept[len++] = Wire.read();
  kept[len] = 0;
}
void requestEvent() {
  asked++;
  Wire.write(asked);
  Wire.write("abcde");
}
void setup() {
  Serial.begin(115200);
#if defined(ESP32)
  Wire.begin((uint8_t)0x30);
#else
  Wire.begin(0x30);
#endif
  Wire.onReceive(receiveEvent);
  Wire.onRequest(requestEvent);
}
byte told = 0;
void loop() {
  if (events != told) {
    told = events;
    Serial.print("got "); Serial.print(len); Serial.print(": "); Serial.println(kept);
  }
}
)cpp";
// Messages of 5, 32, 33 and 34 bytes, then two of 5 again. An Uno's library keeps 32 bytes: longer ones go in pieces, with no STOP
// between them.
const char* const kCalledPieces = R"cpp(#include <Wire.h>
const byte sizes[] = {5, 32, 33, 34, 5, 5};
void setup() {
  Wire.begin();
  Serial.begin(9600);
  delay(10);
  for (byte k = 0; k < sizeof sizes; k++) {
    byte sent = 0, r = 0;
    for (byte from = 0; from < sizes[k]; from += 32) {
      Wire.beginTransmission(8);
      for (byte i = from; i < sizes[k] && i < from + 32; i++) sent += Wire.write('A' + (i % 26));
      r = Wire.endTransmission(from + 32 >= sizes[k]);
      if (r) break;
    }
    Serial.print(sizes[k]); Serial.print(" bytes: result "); Serial.print(r); Serial.print(", taken "); Serial.println(sent);
    delay(20);
  }
}
void loop() {}
)cpp";
// The same messages in one piece each, from a board whose library keeps more than 32 bytes.
const char* const kCalledWhole = R"cpp(#include <Wire.h>
const byte sizes[] = {5, 32, 33, 34, 5, 5};
void setup() {
  Wire.begin();
  Serial.begin(9600);
  delay(10);
  for (byte k = 0; k < sizeof sizes; k++) {
    Wire.beginTransmission(8);
    byte sent = 0;
    for (byte i = 0; i < sizes[k]; i++) sent += Wire.write('A' + (i % 26));
    byte r = Wire.endTransmission();
    Serial.print(sizes[k]); Serial.print(" bytes: result "); Serial.print(r); Serial.print(", taken "); Serial.println(sent);
    delay(20);
  }
}
void loop() {}
)cpp";
// Says of every message how long it was, and its first and last byte.
const char* const kCalledCounts = R"cpp(#include <Wire.h>
volatile int got = -1, events = 0;
volatile char first, last;
void receiveEvent(int n) {
  events++;
  got = n;
  first = n ? Wire.read() : '-';
  last = first;
  while (Wire.available()) last = Wire.read();
}
void setup() {
  Wire.begin(8);
  Wire.onReceive(receiveEvent);
  Serial.begin(9600);
}
void loop() {
  if (got >= 0) {
    noInterrupts();
    int n = got; char a = first, z = last; got = -1;
    interrupts();
    Serial.print("event "); Serial.print(events); Serial.print(": "); Serial.print(n); Serial.print(" bytes "); Serial.print(a); Serial.println(z);
  }
}
)cpp";
// Reads two bytes three times, and says how long each time took.
const char* const kCalledTimes = R"cpp(#include <Wire.h>
void setup() {
  Serial.begin(115200);
  Wire.begin();
  delay(20);
  for (int k = 0; k < 3; k++) {
    unsigned long t = micros();
    int n = Wire.requestFrom(0x30, 2);
    t = micros() - t;
    Serial.print(n);
    while (Wire.available()) Serial.print(' '), Serial.print(Wire.read());
    Serial.print(" us "), Serial.println(t);
    delay(10);
  }
}
void loop() {}
)cpp";
// A function for whoever reads: %s is what it does.
std::string calledAnswers(const char* does, const char* also = "") {
    return std::string("#include <Wire.h>\nvolatile int n;\nvoid wanted() { ") + does + " }\nvoid setup() {\n  Serial.begin(115200);\n  Wire.begin(0x30);\n  Wire.onRequest(wanted);\n}\nvoid loop() { " + also + " }\n";
}

void testCalledArduinos() {
    {
        // Of the 20 bytes that are read at the end the other one hands over six. Nobody drives the wire after them: the rest is 255.
        const char* const asks = "0\n6: 1 a b c d e\n3: 2 a b\n0\n6: 3 a b c d e\n20: 4 a b c d e 255 255 255 255 255 255 255 255 255 255 255 255 255 255\n2\n";
        struct Pair {
            Is          calls, answers;
            const char *supply, *name;
        };
        std::string bad;
        for (const Pair& x : {Pair{Is::Uno, Is::Uno, "PC1.5V", "two Unos"}, Pair{Is::Nano, Is::Nano, "PC1.5V", "two Nanos"}, Pair{Is::Esp32, Is::Uno, "PC1.3V3", "an ESP32 and an Uno"}}) {
            Party p;
            p.add(x.calls, "PC1", kCalledAsks).add(x.answers, "PC2", kCalledEcho).lifted(x.supply).go(0.1);
            p.says("PC1", asks).says("PC2", "got 2: hi\ngot 5: there\n").content();
            const Computer::Attending as = p.pc("PC2").attending(0);
            if (as.address != 0x30 || !as.listens || as.rests || as.since < 0.035 || as.since > 0.06 || as.held < 2e-6 || as.held > 1e-4 || as.holds >= 0.0 || as.notes)
                p.bad += say(" it is at 0x%02X, was last called at %.4f s, has held the clock for %.1f us;", static_cast<unsigned>(as.address), as.since, as.held * 1e6);
            const auto who = p.l.callees(placeOf(p.s, "PC1"));
            if (who.size() != 1 || who[0].part != placeOf(p.s, "PC2") || who[0].port != 0 || !p.l.callees(placeOf(p.s, "PC2")).empty()) p.bad += " who can call whom is not known;";
            // What each of them has said: the same bytes from both sides, but for what nobody has sent.
            const std::string one = calledTalk(p.pc("PC1"), false), other = calledTalk(p.pc("PC2"), true);
            if (one != "w30:6869 r30:016162636465 r30:026162 w30:7468657265 r30:036162636465 r30:046162636465FFFFFFFFFFFFFFFFFFFFFFFFFFFF w31:!1 ") p.bad += " the one that asks has said " + one + ";";
            if (other != "w30:6869 r30:016162636465 r30:026162 w30:7468657265 r30:036162636465 r30:046162636465 ") p.bad += " the one that answers has said " + other + ";";
            if (!p.bad.empty()) bad += std::string(" ") + x.name + ":" + p.bad;
        }
        result(bad.empty(), "An Arduino that has an address answers another one: its two functions, a message and an answer without a STOP between them",
               bad.empty() ? "two Unos, two Nanos, an ESP32 and an Uno: what is printed, what is listed as said, who can call whom" : bad.substr(1, 900));
    }
    {
        // Wire for the ATmega328P: twi_rxBuffer holds 32 bytes. The 33rd is still acknowledged and thrown away; with it the library
        // stops acknowledging, so the 34th is refused, and it answers nobody any more until Wire.begin() is called again.
        Party p, q;
        p.add(Is::Uno, "PC1", kCalledPieces).add(Is::Uno, "PC2", kCalledCounts).lifted("PC1.5V").go(0.25);
        p.says("PC1", "5 bytes: result 0, taken 5\n32 bytes: result 0, taken 32\n33 bytes: result 0, taken 33\n34 bytes: result 0, taken 34\n5 bytes: result 0, taken 5\n5 bytes: result 0, taken 5\n");
        // (Each piece is a message of its own to the one that is called: a new START ends the one before.)
        p.says("PC2", "event 1: 5 bytes AE\nevent 2: 32 bytes AF\nevent 3: 32 bytes AF\nevent 4: 1 bytes GG\nevent 5: 32 bytes AF\nevent 6: 2 bytes GH\nevent 7: 5 bytes AE\nevent 8: 5 bytes AE\n").content();
        q.add(Is::Esp32, "PC1", kCalledWhole).add(Is::Uno, "PC2", kCalledCounts).lifted("PC1.3V3").go(0.25);
        q.says("PC1", "5 bytes: result 0, taken 5\n32 bytes: result 0, taken 32\n33 bytes: result 0, taken 33\n34 bytes: result 3, taken 34\n5 bytes: result 2, taken 5\n5 bytes: result 2, taken 5\n");
        q.says("PC2", "event 1: 5 bytes AE\nevent 2: 32 bytes AF\nevent 3: 32 bytes AF\n").finds("PC2 no longer answers at 0x08.").finds("longer than the 32 bytes that its Wire library keeps");
        if (q.pc("PC2").attending(0).listens) q.bad += " it is said to listen still;";
        result(p.bad.empty() && q.bad.empty(), "An Arduino keeps 32 bytes of a message: longer ones arrive in pieces, and the 34th byte in one piece makes it deaf",
               p.bad.empty() && q.bad.empty() ? "5, 32, 33 and 34 bytes in pieces and whole; the review names the reason" : (p.bad + q.bad).substr(1, 900));
    }
    {
        // While the function of the program runs the clock is held down, and whoever reads waits. (delayMicroseconds() and not
        // delay(): in such a function an Uno's clock of milliseconds stands still.)
        Party quick, slow;
        quick.add(Is::Uno, "PC1", kCalledTimes).add(Is::Uno, "PC2", calledAnswers("")).lifted("PC1.5V").go(0.1);
        slow.add(Is::Uno, "PC1", kCalledTimes).add(Is::Uno, "PC2", calledAnswers("delayMicroseconds(5000); Wire.write(n++);")).lifted("PC1.5V").go(0.1);
        quick.says("PC1", "2 0 255 us *\n2 0 255 us *\n2 0 255 us *\n").content();  // (a function that writes nothing: the library sends one 0)
        slow.says("PC1", "2 0 255 us *\n2 1 255 us *\n2 2 255 us *\n").finds("PC2 has held SCL down for 5.0 ms before it answered.").finds("Keep the functions that Wire.onReceive() and Wire.onRequest() name short");
        const std::vector<double> a = numbersIn(quick.said("PC1")), b = numbersIn(slow.said("PC1"));
        const double              held = quick.pc("PC2").attending(0).held, longer = slow.pc("PC2").attending(0).held;
        std::string               bad  = quick.bad + slow.bad;
        // Two bytes and the address are 27 bits of 10 us. The real library holds the clock for 8.0 us around a function that does nothing.
        for (size_t k = 3; k < a.size() && k < b.size(); k += 4)
            if (a[k] < 290.0 || a[k] > 340.0 || b[k] < a[k] + 4990.0 || b[k] > a[k] + 5040.0) bad += say(" a read takes %.0f us, and %.0f us with the slow function;", a[k], b[k]);
        if (a.size() != 12 || b.size() != 12) bad += " not three reads each;";
        if (held < 5e-6 || held > 12e-6 || longer < held + 4.99e-3 || longer > held + 5.03e-3) bad += say(" the clock was held for %.2f us and for %.2f us;", held * 1e6, longer * 1e6);
        result(bad.empty(), "The one that is called holds the clock down while its function runs, and whoever reads waits so long",
               bad.empty() ? say("%.1f us for a function that does nothing, %.3f ms for one that takes 5 ms; a read of two bytes %.0f us and %.0f us", held * 1e6, longer * 1e3, a[3], b[3]) : bad.substr(1, 900));
    }
}

// ---- A Pico, an ESP32, a Raspberry Pi ----------------------------------------------------------------------------------------------------------
// Answers with 40 bytes in one go: more than a Pico's chip queues.
const char* const kCalledLong = R"cpp(#include <Wire.h>
volatile int calls = 0;
void requestEvent() {
  char text[41];
  for (int i = 0; i < 40; i++) text[i] = 'a' + i % 26;
  calls++;
  Wire.write((const uint8_t*)text, 40);
}
void setup() {
  Serial.begin(115200);
  Wire.begin(0x30);
  Wire.onRequest(requestEvent);
}
int told = 0;
void loop() {
  if (calls != told) { told = calls; Serial.print("asked "); Serial.println(told); }
}
)cpp";
const char* const kCalledFetches = R"cpp(#include <Wire.h>
void show(int n) {
  Serial.print(n); Serial.print(": ");
  while (Wire.available()) Serial.print((char)Wire.read());
  Serial.println();
}
void setup() {
  Serial.begin(115200);
  Wire.begin();
  delay(20);
  show(Wire.requestFrom(0x30, 40));
  delay(100);
  show(Wire.requestFrom(0x30, 10));
}
void loop() {}
)cpp";
// An ESP32 that is called: what it lays ready is read the next time. And it tries to call somebody itself.
const char* const kCalledEsp = R"cpp(#include <Wire.h>
volatile int asked = 0, got = 0;
void wanted() { Wire.print("n"); Wire.print(++asked); }
void came(int n) { got += n; while (Wire.available()) Wire.read(); }
void setup() {
  Serial.begin(115200);
  Serial.println(Wire.begin((uint8_t)0x30));
  Wire.onRequest(wanted);
  Wire.onReceive(came);
  Serial.println(Wire.slaveWrite((const uint8_t*)"first", 5));
  Wire.beginTransmission(0x31);
  Wire.write(1);
  Serial.println(Wire.endTransmission());
  Serial.println(Wire.requestFrom(0x31, 1));
}
void loop() {}
)cpp";
const char* const kCalledEspAsks = R"cpp(#include <Wire.h>
void show(int n) {
  Serial.print(n); Serial.print(":");
  while (Wire.available()) { int b = Wire.read(); Serial.print(' '); if (b >= 32 && b < 127) Serial.print((char)b); else Serial.print(b); }
  Serial.println();
}
void setup() {
  Serial.begin(115200);
  Wire.begin();
  delay(20);
  for (int k = 0; k < 4; k++) show(Wire.requestFrom(0x30, 5)), delay(5);
  Wire.beginTransmission(0x30); Wire.write("abc"); Serial.println(Wire.endTransmission());
}
void loop() {}
)cpp";
const char* const kCalledPi = R"py(from smbus2 import SMBus, i2c_msg
import time
bus = SMBus(1)
time.sleep(0.02)
bus.write_i2c_block_data(0x30, ord("h"), [ord("i")])
time.sleep(0.005)
print(bus.read_byte(0x30))
time.sleep(0.005)
print(bus.read_i2c_block_data(0x30, ord("t"), 6))
time.sleep(0.005)
r = i2c_msg.read(0x30, 6)
bus.i2c_rdwr(r)
print(list(r))
try:
    bus.read_byte(0x31)
except OSError as e:
    print("nobody at 0x31:", e.errno)
)py";
// Two boards with this program call each other. The one whose pin 2 is at ground begins; the other one answers each number with
// a message of its own.
const char* const kCalledBoth = R"cpp(#include <Wire.h>
bool first;
int me, you, n;
volatile int got = -1;
void came(int count) {
  got = Wire.read();
  while (Wire.available()) Wire.read();
}
void setup() {
  Serial.begin(115200);
  pinMode(2, INPUT_PULLUP);
  first = digitalRead(2) == LOW;
  me = first ? 0x10 : 0x11, you = first ? 0x11 : 0x10;
  Wire.begin(me);
  Wire.onReceive(came);
}
void loop() {
  if (first) {
    delay(20);
    if (n == 5) return;
    Wire.beginTransmission(you);
    Wire.write(n++);
    Serial.print(Wire.endTransmission());
    delay(5);
    Serial.print(' '), Serial.println(got);
  } else if (got >= 0) {
    int v = got;
    got = -1;
    Wire.beginTransmission(you);
    Wire.write(v * 2 + 1);
    Serial.println(Wire.endTransmission());
  }
}
)cpp";

void testCalledOthers() {
    {
        // arduino-pico: the chip asks for the next byte whenever its queue is empty, and the library calls the program's function
        // each time. So a read that is longer than one answer gets the next answers too, and 40 bytes go out although the queue holds 16.
        Party p, q;
        p.add(Is::Uno, "PC1", kCalledAsks).add(Is::Pico, "PC2", kCalledEcho).lifted("PC2.3V3").go(0.1);
        p.says("PC1", "0\n6: 1 a b c d e\n3: 2 a b\n0\n6: 3 a b c d e\n20: 4 a b c d e 5 a b c d e 6 a b c d e 7 a\n2\n").says("PC2", "got 2: hi\ngot 5: there\n").content();
        q.add(Is::Uno, "PC1", kCalledFetches).add(Is::Pico, "PC2", kCalledLong).lifted("PC2.3V3").go(0.2);
        q.says("PC1", "32: abcdefghijklmnopqrstuvwxyzabcdef\n10: abcdefghij\n").says("PC2", "asked 1\nasked 2\n").content();  // (an Uno reads 32 bytes at most)
        result(p.bad.empty() && q.bad.empty(), "A Pico that is called asks its function again whenever its queue is empty",
               p.bad.empty() && q.bad.empty() ? "a read of 20 bytes gets four answers of six; an answer of 40 bytes arrives" : (p.bad + q.bad).substr(1, 900));
    }
    {
        // arduino-esp32: its chip cannot hold the clock down. What lies ready goes out; the function that onRequest() names runs
        // afterwards, and what it writes is the answer of the next time. Who has an address calls nobody.
        Party p, q;
        p.add(Is::Pico, "PC1", kCalledEspAsks).add(Is::Esp32, "PC2", kCalledEsp).lifted("PC1.3V3").go(0.1);
        p.says("PC1", "5: f i r s t\n5: n 1 255 255 255\n5: n 2 255 255 255\n5: n 3 255 255 255\n0\n").says("PC2", "1\n5\n4\n0\n").content();
        q.add(Is::Pico, "PC1", kCalledAsks).add(Is::Esp32, "PC2", kCalledEcho).lifted("PC1.3V3").go(0.1);
        q.says("PC1", "0\n6: 255 255 255 255 255 255\n3: 1 a b\n0\n6: 2 a b c d e\n20: 3 a b c d e 255 255 255 255 255 255 255 255 255 255 255 255 255 255\n2\n").says("PC2", "got 2: hi\ngot 5: there\n");
        q.finds("Somebody read from PC2 before anything lay ready: every byte was 0xFF.").finds("Wire.slaveWrite() in setup() lays the first one ready");
        result(p.bad.empty() && q.bad.empty(), "An ESP32 that is called sends what lay ready, and its answers are one read behind",
               p.bad.empty() && q.bad.empty() ? "with slaveWrite() the first read is answered; without it it is 0xFF, and the review says why; it cannot call others meanwhile" : (p.bad + q.bad).substr(1, 900));
    }
    {
        // smbus2 on a Raspberry Pi: a byte, a block that begins with a command, a bare read, and nobody (errno 121, EREMOTEIO).
        Party p;
        p.add(Is::Pi4, "PC1", kCalledPi).add(Is::Uno, "PC2", kCalledEcho).go(0.3);
        p.says("PC1", "1\n[2, 97, 98, 99, 100, 101]\n[3, 97, 98, 99, 100, 101]\nnobody at 0x31: 121\n").says("PC2", "got 2: hi\ngot 1: t\n").content();
        p.tells("A Raspberry Pi calls an Arduino with smbus2, over its own pull-ups to 3.3 V", "a byte, a block, a bare read, and an address that nobody has");
    }
    {
        Party p;
        p.add(Is::Uno, "PC1", kCalledBoth).add(Is::Uno, "PC2", kCalledBoth).join("PC1.2", "GND").lifted("PC1.5V").go(0.2);
        p.says("PC1", "0 1\n0 3\n0 5\n0 7\n0 9\n").says("PC2", "0\n0\n0\n0\n0\n").content();
        const auto one = p.l.callees(placeOf(p.s, "PC1")), other = p.l.callees(placeOf(p.s, "PC2"));
        if (one.size() != 1 || other.size() != 1 || one[0].part != placeOf(p.s, "PC2") || other[0].part != placeOf(p.s, "PC1")) p.bad += " who can call whom is not known;";
        if (p.pc("PC1").attending(0).address != 0x10 || p.pc("PC2").attending(0).address != 0x11) p.bad += " their addresses are not known;";
        p.tells("Two Arduinos that both have an address call each other in turn", "five numbers there, five answers back, each as a message of its own");
    }
}

// ---- MicroPython ------------------------------------------------------------------------------------------------------------------------------
// The events and the memory are those of tests/extmod_hardware/machine_i2c_target.py in MicroPython, as its rp2 port gives them:
// there the chip says "one more" when the other side has said "no more", so a read of one byte asks the program twice.
const char* const kCalledEvents = R"py(from machine import I2CTarget, Pin
import time
events = [0] * 24
n = 0
buf = bytearray(1)
def handler(t):
    global n
    f = t.irq().flags()
    events[n] = f
    n += 1
    if f & I2CTarget.IRQ_READ_REQ:
        t.write(b"Y")
    if f & I2CTarget.IRQ_WRITE_REQ:
        t.readinto(buf)
        events[n] = chr(buf[0])
        n += 1
t = I2CTarget(0, 0x43, scl=Pin(5), sda=Pin(4))
print(t)
t.irq(handler, I2CTarget.IRQ_ADDR_MATCH_READ | I2CTarget.IRQ_ADDR_MATCH_WRITE | I2CTarget.IRQ_READ_REQ | I2CTarget.IRQ_WRITE_REQ | I2CTarget.IRQ_END_READ | I2CTarget.IRQ_END_WRITE, hard=True)
while True:
    time.sleep_ms(20)
    if n:
        print(events[:n])
        n = 0
)py";
const char* const kCalledEventsAsk = R"py(from machine import I2C, Pin
import time
i2c = I2C(0, scl=Pin(5), sda=Pin(4), freq=100000)
time.sleep_ms(30)
print(i2c.scan())
time.sleep_ms(50)
print(i2c.writeto(0x43, b"XYZ"))
time.sleep_ms(50)
print(i2c.readfrom(0x43, 1))
time.sleep_ms(50)
i2c.writeto(0x43, b"X", False)
print(i2c.readfrom(0x43, 1))
time.sleep_ms(50)
print("done")
)py";
const char* const kCalledMemory = R"py(from machine import I2CTarget, Pin
import time
mem = bytearray(b"01234567")
def handler(t):
    f = t.irq().flags()
    if f & I2CTarget.IRQ_END_READ:
        print("IRQ_END_READ", t.memaddr)
    if f & I2CTarget.IRQ_END_WRITE:
        print("IRQ_END_WRITE", t.memaddr)
t = I2CTarget(0, 0x43, mem=mem, scl=Pin(5), sda=Pin(4))
t.irq(handler)
last = bytes(mem)
while True:
    time.sleep_ms(10)
    if bytes(mem) != last:
        last = bytes(mem)
        print(mem)
)py";
const char* const kCalledMemoryAsk = R"py(from machine import I2C, Pin
import time
i2c = I2C(0, scl=Pin(5), sda=Pin(4), freq=100000)
A = 0x43
time.sleep_ms(30)
print(i2c.scan())
time.sleep_ms(30)
i2c.writeto_mem(A, 0, b"test")
time.sleep_ms(30)
i2c.writeto_mem(A, 6, b"test")
time.sleep_ms(30)
i2c.writeto_mem(A, 0, b"testTESTmore")
time.sleep_ms(30)
i2c.writeto_mem(A, 0, b"01234567")
time.sleep_ms(30)
print(i2c.readfrom_mem(A, 6, 4))
time.sleep_ms(30)
print(i2c.readfrom_mem(A, 0, 12))
time.sleep_ms(30)
i2c.writeto(A, b"\x02")
print(i2c.readfrom(A, 4))
time.sleep_ms(30)
print("done")
)py";
const char* const kCalledWrongly = R"py(from machine import I2CTarget, Pin
for what in ("I2CTarget(2, 0x43)", "I2CTarget(0)", "I2CTarget(0, 0x43, scl=Pin(4), sda=Pin(5))", "I2CTarget(0, 0x43, scl=Pin(7), sda=Pin(6))", "I2CTarget(0, 0x43, mem=b'abc')",
             "I2CTarget(0, 0x43, mem=bytearray(4), mem_addrsize=12)", "I2CTarget(1, 0x43)", "I2CTarget(0, 0x43, addrsize=10)", "I2CTarget(0, 0x43).irq(print, I2CTarget.IRQ_READ_REQ)",
             "I2CTarget(0, 0x43).irq(5)", "I2CTarget(0, 0x43).irq()", "I2CTarget(0, 0x43).irq().trigger()", "I2CTarget(0, 0x43).memaddr", "I2CTarget(0, 0x43).deinit()", "I2CTarget.IRQ_END_WRITE"):
    try:
        print(what, "->", eval(what))
    except Exception as e:
        print(what, "->", type(e).__name__, e)
)py";

void testCalledMicroPython() {
    {
        // 1 the address to be read from, 2 to be written to, 4 a byte is wanted, 8 a byte has come, 16 and 32 the end of each.
        Party p;
        p.add(Is::Pico, "PC1", kCalledEventsAsk).add(Is::Pico, "PC2", kCalledEvents).lifted("PC1.3V3").go(0.35);
        p.says("PC1", "[67]\n3\nb'Y'\nb'Y'\ndone\n");
        p.says("PC2", "I2CTarget(0, addr=67, scl=5, sda=4)\n[2, 32]\n[2, 8, 'X', 8, 'Y', 8, 'Z', 32]\n[1, 4, 4, 16]\n[2, 8, 'X', 32, 1, 4, 4, 16]\n").content();
        p.tells("machine.I2CTarget of MicroPython tells a program what happens on the bus, event by event", "a look who is there, a message, a read, and a read right after a message: the lists of MicroPython's own test");
    }
    {
        // With mem= it answers by itself: the first byte of a message is where to go on, and the memory goes round at its end.
        Party p;
        p.add(Is::Pico, "PC1", kCalledMemoryAsk).add(Is::Pico, "PC2", kCalledMemory).lifted("PC1.3V3").go(0.4);
        p.says("PC1", "[67]\nb'6701'\nb'012345670123'\nb'2345'\ndone\n");
        p.says("PC2", "IRQ_END_WRITE 0\nIRQ_END_WRITE 0\nbytearray(b'test4567')\nIRQ_END_WRITE 6\nbytearray(b'stst45te')\nIRQ_END_WRITE 0\nbytearray(b'moreTEST')\nIRQ_END_WRITE 0\nbytearray(b'01234567')\n"
                       "IRQ_END_READ 6\nIRQ_END_READ 0\nIRQ_END_READ 2\n").content();
        p.tells("machine.I2CTarget with mem= is a memory that others read and write, and that goes round at its end", "written at 0 and at 6, longer than it is, read over its end, and from where a message pointed");
    }
    {
        Party p, q;
        p.add(Is::Pico, "PC1", kCalledWrongly).go(0.1);
        p.says("PC1", "I2CTarget(2, 0x43) -> ValueError I2CTarget(2) doesn't exist\nI2CTarget(0) -> TypeError 'addr' argument required\nI2CTarget(0, 0x43, scl=Pin(4), sda=Pin(5)) -> ValueError bad SCL pin\n"
                      "I2CTarget(0, 0x43, scl=Pin(7), sda=Pin(6)) -> ValueError bad SCL pin\nI2CTarget(0, 0x43, mem=b'abc') -> TypeError object with buffer protocol required\n"
                      "I2CTarget(0, 0x43, mem=bytearray(4), mem_addrsize=12) -> ValueError mem_addrsize must be 0, 8, 16, 24 or 32\nI2CTarget(1, 0x43) -> I2CTarget(1, addr=67, scl=7, sda=6)\n"
                      "I2CTarget(0, 0x43, addrsize=10) -> ValueError addresses of 10 bits are not simulated: addrsize=7\nI2CTarget(0, 0x43).irq(print, I2CTarget.IRQ_READ_REQ) -> ValueError hard IRQ required\n"
                      "I2CTarget(0, 0x43).irq(5) -> TypeError handler must be a function, without brackets after its name\nI2CTarget(0, 0x43).irq() -> I2CTarget(0, addr=67, scl=5, sda=4)\n"
                      "I2CTarget(0, 0x43).irq().trigger() -> 48\nI2CTarget(0, 0x43).memaddr -> 0\nI2CTarget(0, 0x43).deinit() -> None\nI2CTarget.IRQ_END_WRITE -> 32\n");
        // An ESP32 answers in a way of its own in MicroPython, which is not simulated: it says so, and so does the review.
        q.add(Is::Pico, "PC1", kCalledEventsAsk).add(Is::Esp32, "PC2", "from machine import I2CTarget, Pin\nt = I2CTarget(0, 0x43)\n").lifted("PC1.3V3").go(0.15);
        if (q.said("PC2").find("(mistake in line 2: RuntimeError: machine.I2CTarget is simulated on a Pico only") == std::string::npos) q.bad += " the ESP32 says '" + q.said("PC2").substr(0, 200) + "';";
        q.says("PC1", "[]\nline 7: OSError: [Errno 5] EIO\n(mistake in line 7: OSError: [Errno 5] EIO)\n").finds("PC1 calls 0x43, and nobody answers.").finds("in the lab an ESP32 answers only as a sketch, with Wire.begin(0x43)");
        result(p.bad.empty() && q.bad.empty(), "machine.I2CTarget refuses what a Pico cannot do, and says on an ESP32 that it is not simulated there",
               p.bad.empty() && q.bad.empty() ? "pins of the other bus, a memory that cannot be written, addresses of 10 bits, a function that is none" : (p.bad + q.bad).substr(1, 900));
    }
}

// ---- The chip itself --------------------------------------------------------------------------------------------------------------------------
// reference/chip/called.cpp as the compiler of the Arduino IDE has made it. With pin 2 at ground the chip calls, otherwise it is called:
// at 0x2A, at 0x2B too (TWAMR), and with everybody (TWGCE). It keeps four bytes and refuses the fifth; '!' makes it forget that it was
// called (TWSTO), and after a message that begins with '#' it does not listen for 3 ms. Every status goes out of its serial port.
const char* const kCalledCode = R"_(:100000000C9434000C9434000C9434000C943400A0
:100010000C9434000C9434000C9434000C94340090
:100020000C9434000C9434000C9434000C94340080
:100030000C9434000C9434000C9434000C94340070
:100040000C9434000C9434000C9434000C94340060
:100050000C9434000C9434000C9434000C94340050
:100060000C9434000C94340011241FBECFEFD8E060
:10007000DEBFCDBF11E0A0E0B1E0E8E3F5E002C0F3
:1000800005900D92AE33B107D9F722E0AEE3B1E0AF
:1000900001C01D92A034B207E1F70E942801FFCFF2
:1000A000E0913E0180913F01E81771F08091C0001E
:1000B00085FF0AC081E08E0F80933E01F0E0E05C96
:1000C000FE4F80818093C6000895E0913F0191E04A
:1000D0009E0F90933F01F0E0E05CFE4F8083089517
:1000E000CF93C82FE82FF0E084E0F595E7958A9547
:1000F000E1F7EB5FFE4F80810E946500CF70EC2F2F
:10010000F0E0EB5FFE4F8081CF910C946500CF93C0
:10011000C82F80910001811103C080E20E94650018
:100120008C2F0E94700010920001CF9108958AE0F8
:100130000E94650081E08093000108950F931F9352
:10014000CF93DF93C0EDD7E004E110E00E945000B0
:10015000C8010197F1F72197C9F7DF91CF911F915E
:100160000F9108958091BC0087FD03C00E9450004C
:10017000F9CF8091B900887F08950F931F93CF9393
:10018000DF93C82FD62F0CEB10E084EAF8018083B0
:100190000E94B2000E948700CC0FCD2BC093BB0001
:1001A00084E8F80180830E94B200C82F0E94870073
:1001B0008C2FDF91CF911F910F91089584E9809347
:1001C000BC008091BC0084FF03C00E945000F9CFA6
:1001D0000C9497000F931F93CF93DF938B0160E0F4
:1001E0000E94BD00883181F4E80104E889918823E8
:1001F00059F08093BB000093BC000E94B200182FFE
:100200000E948700183291F3DF91CF911F910F91D7
:100210000895CF93DF93C62F61E00E94BD00803424
:10022000A1F4C15090F084E809F084EC8093BC0004
:100230000E94B200D091BB000E9487008DE30E9413
:1002400065008D2F0E947000ECCFDF91CF91089553
:10025000CF93DF9300D000D0CDB7DEB780E190E040
:100260009093C5008093C40082E08093C00096E024
:100270009093C20098E09093C10094E09BB9E0E9AC
:10028000F1E03197F1F74A9BB3C095E59093BA003E
:100290008093BD0084E48093BC0080910101909123
:1002A0000201A0910301B091040189839A83AB8379
:1002B000BC83F12C00E084E0A82E90EEC92E9EE2D3
:1002C000D92E24E4B22E0E9450008091BC0087FFFA
:1002D000FACF1091B900187FE090BB00103909F4F3
:1002E00057C0D8F4103709F440C030F41036E9F1A3
:1002F000812F0E9487000EC0103809F449C01838B9
:10030000B9F7812F0E9487008DE30E9465008E2D32
:100310000E9470000E94970065C0103A09F457C00F
:1003200018F4183971F3E4CF183A11F0183B01F7BB
:10033000812F0E948700E0E0183A09F0EF2DFF249A
:10034000F394FE0E81E090E08C0F9D1F8E0F911DA7
:10035000FC0180818093BB00F01609F446C094E054
:1003600080E0F91240C014E806C0812F0E94870087
:1003700080E014EC00E01093BC00882309F4A3CFC4
:10038000A092BC00C6010197F1F7B092BC009BCFD0
:10039000812F0E9487008DE30E9465008E2D0E94B0
:1003A0007000043040F4E1E0F0E0EC0FFD1FE00FDE
:1003B000F11DE0820F5F14E8043009F014EC81E2D3
:1003C000E81203C010610E94970080E0D4CF80EA59
:1003D0000E9487000E949700002321F081E099810C
:1003E000933209F080E014ECC6CFF02E80E0BBCF52
:1003F00088E48093B8000E949E0066E171E08AE282
:100400000E94EA000E94DE000E949E0062E08BE2F1
:100410000E9409010E94DE000E949E0063E08AE2C1
:100420000E9409010E94DE000E949E0065E08AE2AF
:100430000E9409010E94DE000E949E006AE171E0B4
:100440008BE20E94EA000E94DE000E949E0066E0AD
:100450008AE20E9409010E94DE000E949E0061E281
:1004600071E080E00E94EA000E94DE000E949E008F
:1004700064E271E080E00E94EA000E94DE000E94D7
:100480009E006AE271E08CE20E94EA000E94DE00B7
:1004900061E08CE20E9409010E94DE000E949E0041
:1004A0006CE271E08AE20E94EA000E94DE000E9493
:1004B0009E0061E371E08AE20E94EA000E94DE0091
:1004C0000E949E0064E371E08AE20E94EA000E94BA
:1004D000DE006AE271E08AE20E94EA000E94DE0029
:1004E0006AE271E080E00E94EA000E94DE000E9461
:1004F0009E006AE271E08AE20E94EA000E94DE0049
:100500000E949E0066E371E08BE20E94EA0061E0D7
:100510008BE20E9409010E94DE000E949E0008E317
:1005200011E0F80181918F01882319F00E94650084
:08053000F8CF0E945000FDCF3E
:10053800012D2D2D2D3031323334353637383941B0
:1005480042434445460061626300313233343536F4
:1005580000676F00313233343500780061216263FF
:0E056800006F6B0023007A00646F6E650A005E
:00000001FF
)_";
// Tries that chip out with the Wire library.
const char* const kCalledTries = R"cpp(#include <Wire.h>
void sends(int address, const char* text, bool stop = true) {
  Wire.beginTransmission(address);
  Wire.write(text);
  Serial.print(Wire.endTransmission(stop));
  Serial.print(stop ? '\n' : ' ');
}
void reads(int address, int n) {
  Serial.print(Wire.requestFrom(address, n));
  while (Wire.available()) Serial.print(' '), Serial.print(Wire.read(), HEX);
  Serial.println();
}
void setup() {
  Serial.begin(115200);
  Wire.begin();
  delay(12);
  sends(0x2a, "abc"), delay(12);
  reads(0x2b, 2), delay(12);
  reads(0x2a, 3), delay(12);
  reads(0x2a, 5), delay(12);
  sends(0x2b, "123456"), delay(12);
  reads(0x2a, 6), delay(12);
  sends(0x00, "go"), delay(12);
  sends(0x00, "12345"), delay(12);
  sends(0x2c, "x"), reads(0x2c, 1), delay(12);
  sends(0x2a, "a!bc"), delay(12);
  sends(0x2a, "ok"), delay(12);
  sends(0x2a, "#");
  sends(0x2a, "x"), sends(0x00, "x"), delay(12);
  sends(0x2a, "x"), delay(12);
  sends(0x2b, "z", false), reads(0x2b, 1);
  Serial.println("done");
}
void loop() {}
)cpp";

void testCalledChip() {
    // What the one that is called has to report, by the data sheet's tables for a slave that receives and one that transmits:
    // 60 its address has come to be written to, 70 the address of everybody; 80 and 90 a byte that it has acknowledged, 88 and 98
    // one that it has refused; A0 a STOP or a new START; A8 its address to be read from; B8 a byte is out and acknowledged,
    // C0 it was not acknowledged, C8 the last one was acknowledged all the same.
    const char* const called = "60 80=61 80=62 80=63 A0\nA8 B8 C0\nA8 B8 B8 C0\nA8 B8 B8 C8\n60 80=31 80=32 80=33 80=34 88=35\nA8 B8 B8 B8 C8\n70 90=67 90=6F A0\n70 90=31 90=32 90=33 90=34 98=35\n"
                               "60 80=61 80=21\n60 80=6F 80=6B A0\n60 80=23 A0\n60 80=78 A0\n60 80=7A A0\nA8 C0\n";
    {
        // And the one that calls, by the tables for a master: 08 a START is out, 10 a repeated one; 18 and 20 the address to write
        // was acknowledged or not, 28 and 30 a byte; 40 and 48 the address to read; 50 a byte has come and was acknowledged, 58 not.
        Party p;
        p.add(Is::Uno, "PC1", kCalledCode).add(Is::Uno, "PC2", kCalledCode).join("PC1.2", "GND").lifted("PC1.5V").go(0.4);
        p.says("PC1", "08 18 28 28 28\n08 40 50=61 58=62\n08 40 50=61 50=62 58=63\n08 40 50=61 50=62 50=63 50=FF 58=FF\n08 18 28 28 28 28 30\n08 40 50=31 50=32 50=33 50=34 50=FF 58=FF\n08 18 28 28\n"
                      "08 18 28 28 28 28 30\n08 20\n08 48\n08 18 28 28 30\n08 18 28 28\n08 18 28\n08 20\n08 20\n08 18 28\n08 18 28 10 40 58=7A\ndone\n");
        p.says("PC2", called);
        const Computer::Attending as = p.pc("PC2").attending(0);
        if (as.address != 0x2a || as.mask != 1 || !as.general) p.bad += say(" its address is said to be 0x%02X, with the mask %d;", static_cast<unsigned>(as.address), as.mask);
        p.tells("Machine code on two chips: one calls the other by the registers of its I2C, and every status is the data sheet's", "18 calls: two addresses, everybody, a refused byte, a forgotten call, a chip that does not listen");
    }
    {
        // The Wire library, interpreted, calls the chip: what it returns, and the same report of the chip.
        Party p;
        p.add(Is::Uno, "PC1", kCalledTries).add(Is::Uno, "PC2", kCalledCode).lifted("PC1.5V").go(0.4);
        p.says("PC1", "0\n2 61 62\n3 61 62 63\n5 61 62 63 FF FF\n3\n6 31 32 33 34 FF FF\n0\n3\n2\n0\n3\n0\n0\n2\n2\n0\n0 1 7A\ndone\n").says("PC2", called);
        p.tells("A sketch with Wire calls a chip that runs machine code: the chip reports the same as with a chip that calls", "what endTransmission() and requestFrom() return for each of the 18 calls");
    }
}

// ---- What people do wrong ---------------------------------------------------------------------------------------------------------------------
const char* const kCalledThree = R"cpp(#include <Wire.h>
void setup() {
  Serial.begin(115200);
  Wire.begin();
  delay(20);
  for (int k = 0; k < 3; k++) {
    Wire.beginTransmission(0x30);
    Wire.write("abc");
    Serial.println(Wire.endTransmission());
    delay(10);
  }
}
void loop() {}
)cpp";
// Takes only the first byte of each message.
const char* const kCalledFirst = R"cpp(#include <Wire.h>
void came(int n) {
  Serial.print(n), Serial.print(' '), Serial.println((char)Wire.read());
}
void setup() {
  Serial.begin(115200);
  Wire.begin(0x30);
  Wire.onReceive(came);
}
void loop() {}
)cpp";
const char* const kCalledBare = "#include <Wire.h>\nvoid setup() {\n  Serial.begin(115200);\n  Wire.begin(0x30);\n}\nvoid loop() {}\n";
// Calls one address again and again: %d is which.
std::string calledKnocks(int address) {
    return say("#include <Wire.h>\nvoid setup() {\n  Serial.begin(115200);\n  Wire.begin();\n}\nvoid loop() {\n  Wire.beginTransmission(%d);\n  Wire.write(7);\n  Serial.println(Wire.endTransmission());\n  delay(20);\n}\n", address);
}
// Takes what comes at an address.
std::string calledTakes(int address) {
    return say("#include <Wire.h>\nvolatile int got;\nvoid came(int n) { while (Wire.available()) got = Wire.read(); }\nvoid setup() {\n  Wire.begin(%d);\n  Wire.onReceive(came);\n}\nvoid loop() {}\n", address);
}
const char* const kCalledIdle = "import time\nwhile True:\n    time.sleep(1)\n";

void testCalledHints() {
    {
        std::string bad;
        const auto  over = [&](const char* what, Party& p) {
            if (!p.bad.empty()) bad += std::string(" ") + what + ":" + p.bad;
        };
        // One message is kept. What its function has not read to the end stands in the way of the next ones.
        Party unread;
        unread.add(Is::Uno, "PC1", kCalledThree).add(Is::Uno, "PC2", kCalledFirst).lifted("PC1.5V").go(0.1);
        unread.says("PC1", "0\n0\n0\n").says("PC2", "3 a\n").finds("PC2 has thrown a message away: the one before it had not been read to its end.").finds("while (Wire.available()) Wire.read();");
        over("a message not read to its end", unread);
        // No functions at all: a message is lost, and whoever reads gets one 0 (and then what nobody drives).
        Party bare;
        bare.add(Is::Uno, "PC1", kCalledAsks).add(Is::Uno, "PC2", kCalledBare).lifted("PC1.5V").go(0.1);
        bare.says("PC1", "0\n6: 0 255 255 255 255 255\n3: 0 255 255\n0\n6: 0 255 255 255 255 255\n20: 0 255 255 255 255 255 255 255 255 255 255 255 255 255 255 255 255 255 255 255\n2\n");
        bare.finds("A message came for PC2, and its program has no function for that.").finds("Somebody reads from PC2, and its program has no function for that.").finds("Without it the answer is a single 0.");
        over("no functions", bare);
        // An answer written in loop(): on an Uno it goes nowhere.
        Party early;
        early.add(Is::Uno, "PC1", kCalledTimes).add(Is::Uno, "PC2", calledAnswers("", "Wire.write(analogRead(A0) >> 2); delay(5);")).lifted("PC1.5V").go(0.1);
        early.says("PC1", "2 0 255 us *\n2 0 255 us *\n2 0 255 us *\n").finds("PC2 wrote an answer when nobody had asked for one: it went nowhere.").finds("Keep the value in a variable, and write it there.");
        over("an answer written too early", early);
        // A Pico without a function for whoever reads: it waits for the answer with the clock held down. The other Pico gives up
        // after 50 ms each time.
        Party stuck;
        stuck.add(Is::Pico, "PC1", kCalledTimes).add(Is::Pico, "PC2", kCalledBare).lifted("PC1.3V3").go(0.25);
        stuck.says("PC1", "0 us *\n0 us *\n0 us *\n").finds("PC2 holds SCL down, and does not answer.").finds("its program names no function for that with Wire.onRequest()");
        stuck.finds("The bus of PC1 is stuck: a line stays low.").finds("PC2 holds SCL down: it has been called, and its program does not answer.");
        for (const double us : numbersIn(stuck.said("PC1")))
            if (us != 0.0 && (us < 50000.0 || us > 50200.0)) stuck.bad += say(" it gives up after %.0f us;", us);
        if (stuck.pc("PC2").attending(0).holds < 0.0) stuck.bad += " it is not said to hold the clock;";
        over("a Pico that never answers", stuck);
        // MicroPython with a function that is told of every byte and fetches none: after a queue of bytes the clock stays down,
        // and the Pico that calls gives up (ETIMEDOUT is 110 in MicroPython's own numbering, which a Pico uses).
        Party deaf;
        deaf.add(Is::Pico, "PC1", "from machine import I2C, Pin\nimport time\ni2c = I2C(0, scl=Pin(5), sda=Pin(4), freq=100000)\ntime.sleep_ms(20)\ntry:\n    i2c.writeto(0x43, bytes(40))\nexcept OSError as e:\n    print(e)\n")
            .add(Is::Pico, "PC2", std::string("from machine import I2CTarget, Pin\ndef handler(t):\n    pass\nt = I2CTarget(0, 0x43, scl=Pin(5), sda=Pin(4))\nt.irq(handler, I2CTarget.IRQ_WRITE_REQ, hard=True)\n") + kCalledIdle)
            .lifted("PC1.3V3").go(0.2);
        deaf.says("PC1", "[Errno 110] ETIMEDOUT\n").finds("PC2 holds SCL down, and does not answer.").finds("Until its program fetches what has come, with readinto()");
        over("MicroPython that fetches nothing", deaf);
        result(bad.empty(), "What the program of the one that is called does wrong is found: a message not read, no functions, an answer too early, a clock held for good",
               bad.empty() ? "five programs, each with what the other side gets and with what the review says" : bad.substr(1, 900));
    }
    {
        // 5 V on the wires of a board that is made for 3.3 V: found from either side; resistors to 3.3 V instead are enough.
        Party up, down, well;
        up.add(Is::Uno, "PC1", kCalledAsks).add(Is::Pico, "PC2", kCalledEcho).lifted("PC1.5V").go(0.1);
        up.finds("SDA and SCL rise to 3.8 V at PC2, which is made for 3.3 V.").finds("the pull-ups inside PC1").finds("A level shifter between the two is the clean way.");
        down.add(Is::Pico, "PC1", kCalledAsks).add(Is::Uno, "PC2", kCalledEcho).lifted("PC2.5V").go(0.1);
        down.finds("SDA and SCL rise to 3.8 V at PC1, which is made for 3.3 V.").finds("the pull-ups inside PC2");
        well.add(Is::Pico, "PC1", kCalledAsks).add(Is::Uno, "PC2", kCalledEcho).lifted("PC1.3V3").go(0.1);
        well.says("PC2", "got 2: hi\ngot 5: there\n").content();
        const std::string bad = up.bad + down.bad + well.bad;
        result(bad.empty(), "A board for 3.3 V on wires that are lifted to 5 V is found, whichever of the two calls", bad.empty() ? "3.8 V at its pins with resistors to 5 V, nothing to say with resistors to 3.3 V" : bad.substr(1, 900));
    }
    {
        std::string bad;
        const auto  over = [&](const char* what, Party& p) {
            if (!p.bad.empty()) bad += std::string(" ") + what + ":" + p.bad;
        };
        // The wrong address: who else is there.
        Party wrong;
        wrong.add(Is::Uno, "PC1", calledKnocks(0x31)).add(Is::Uno, "PC2", calledTakes(0x30)).lifted("PC1.5V").go(0.1);
        wrong.says("PC1", "2\n2\n2\n2\n2\n").finds("PC1 calls 0x31, and nobody answers. | On its bus there is PC2 at 0x30. Has the program the right address?");
        over("the wrong address", wrong);
        // A board that has no address: how its language gives it one.
        struct Silent {
            Is          is;
            const char *program, *sda, *scl, *advice;
        };
        for (const Silent& x : {Silent{Is::Uno, "void setup() {}\nvoid loop() {}\n", nullptr, nullptr, "its program answers to no address: Wire.begin(0x31) gives it one."},
                                Silent{Is::Pico, "void setup() {}\nvoid loop() {}\n", "GP6", "GP7", "its program answers to no address: Wire1.begin(0x31) gives it one."},
                                Silent{Is::Pico, kCalledIdle, nullptr, nullptr, "its program answers to no address: machine.I2CTarget(0, 0x31) gives it one."},
                                Silent{Is::Esp32, kCalledIdle, nullptr, nullptr, "in the lab an ESP32 answers only as a sketch, with Wire.begin(0x31). machine.I2CTarget is simulated on a Pico."},
                                Silent{Is::Pi4, kCalledIdle, nullptr, nullptr, "its program answers to no address: a Raspberry Pi only calls others."}}) {
            Party p;
            p.add(Is::Pico, "PC1", calledKnocks(0x31)).add(x.is, "PC2", x.program, x.sda, x.scl).lifted("PC1.3V3").go(0.1);
            p.finds("PC1 calls 0x31, and nobody answers. | PC2 is on the wire, but").finds(x.advice);
            over(x.advice, p);
        }
        // One that sleeps: lightly, with its address still known; and deeply, with its program over.
        Party dozes, sleeps;
        dozes.add(Is::Pico, "PC1", calledKnocks(0x43)).add(Is::Pico, "PC2", "from machine import I2CTarget, Pin\nimport machine\nt = I2CTarget(0, 0x43, mem=bytearray(4), scl=Pin(5), sda=Pin(4))\nmachine.lightsleep(10000)\n")
            .lifted("PC1.3V3").go(0.1);
        dozes.says("PC1", "2\n2\n2\n2\n2\n").finds("PC1 calls 0x43, and nobody answers. | PC2 has this address, but it sleeps lightly at the moment");
        if (!dozes.pc("PC2").attending(0).rests || dozes.pc("PC2").attending(0).address != 0x43) dozes.bad += " it is not said to rest;";
        over("a light sleep", dozes);
        sleeps.add(Is::Pico, "PC1", calledKnocks(0x43))
            .add(Is::Esp32, "PC2", "#include <Wire.h>\nvoid setup() {\n  Wire.begin((uint8_t)0x43);\n  esp_sleep_enable_timer_wakeup(10000000);\n  esp_deep_sleep_start();\n}\nvoid loop() {}\n").lifted("PC1.3V3").go(0.1);
        sleeps.says("PC1", "2\n2\n2\n2\n2\n").finds("PC1 calls 0x43, and nobody answers. | PC2 is on the wire, but it is in a deep sleep");
        over("a deep sleep", sleeps);
        result(bad.empty(), "Why nobody answers a call: the wrong address, a board without one in each language, a board that sleeps",
               bad.empty() ? "eight circuits; each time the review names the other board and what would help" : bad.substr(1, 900));
    }
    {
        // One address twice. A module can be given another one, and the remedy does that; two programs have to be changed by hand.
        Mistakes m;
        Party    module, boards;
        module.add(Is::Uno, "PC1", calledKnocks(0x20)).add(Is::Uno, "PC2", calledTakes(0x20)).lifted("PC1.5V");
        module.d.put(Is::Expander, "U1", 40, 120);
        module.join("U1.VCC", "UP").join("U1.GND", "GND").join("U1.SDA", "SDA").join("U1.SCL", "SCL");
        m.look("a board and a module", module.drawn(), "PC2 and U1 both answer at 0x20.", 0.1, true);
        boards.add(Is::Uno, "PC1", calledKnocks(0x20)).add(Is::Uno, "PC2", calledTakes(0x20)).add(Is::Nano, "PC3", calledTakes(0x20)).lifted("PC1.5V");
        m.look("two boards", boards.drawn(), "PC2 and PC3 both answer at 0x20.", 0.1, false);
        const std::string bad = m.bad + module.bad + boards.bad;
        result(bad.empty() && m.found == 2 && m.mended == 1, "Two that answer at one address are found: a board and a module, and two boards",
               bad.empty() ? say("%d found, %d put right by giving the module another address", m.found, m.mended) : bad.substr(1, 900));
    }
}

// ---- Boards that stop answering, and begin again ----------------------------------------------------------------------------------------------
const char* const kCalledEnds = R"cpp(#include <Wire.h>
void wanted() { Wire.write(7); }
void setup() {
  Serial.begin(115200);
  Wire.begin(0x30);
  Wire.onRequest(wanted);
  delay(60);
  Wire.end();
  Serial.println("ended");
  delay(60);
  Wire.begin(0x30);
  Serial.println("again");
}
void loop() {}
)cpp";
// Reads one byte every 20 ms or so: how many came, and what it was.
const char* const kCalledLooks = R"cpp(#include <Wire.h>
void setup() {
  Serial.begin(115200);
  Wire.begin();
  delay(20);
}
void loop() {
  Serial.print(Wire.requestFrom(0x30, 1));
  Serial.print(' ');
  Serial.println(Wire.available() ? Wire.read() : -1);
  delay(20);
}
)cpp";
// Reads four bytes at given moments (ms): %s is the moments, and how.
std::string calledReadsAt(const char* moments, const char* how) {
    return std::string("from machine import I2C, Pin\nimport time\ni2c = I2C(0, scl=Pin(5), sda=Pin(4), freq=100000)\nfor at in (") + moments +
           "):\n    time.sleep_ms(at - time.ticks_ms())\n    try:\n        print(" + how + ")\n    except OSError:\n        print('nobody')\n";
}

void testCalledLife() {
    {
        std::string bad;
        // Wire.end() gives the address up, Wire.begin() takes it again; the same for a Pico.
        for (const Is is : {Is::Uno, Is::Pico}) {
            Party p;
            p.add(Is::Uno, "PC1", kCalledLooks).add(is, "PC2", kCalledEnds).lifted(is == Is::Pico ? "PC2.3V3" : "PC1.5V").go(0.175);
            p.says("PC1", "1 7\n1 7\n0 -1\n0 -1\n0 -1\n1 7\n1 7\n1 7\n").says("PC2", "ended\nagain\n").content();
            if (!p.bad.empty()) bad += std::string(is == Is::Pico ? " a Pico:" : " an Uno:") + p.bad;
        }
        // Another program for the one that is called, while the other one goes on asking: at most a call in between is lost, the new
        // program answers, and nothing is left hanging on the bus.
        for (const double when : {0.0707, 0.0711, 0.0713, 0.0717}) {  // (0.0711 s is in the middle of a read)
            Party p;
            p.add(Is::Uno, "PC1", kCalledLooks).add(Is::Uno, "PC2", calledAnswers("Wire.write(7);")).lifted("PC1.5V").go(when);
            partOf(p.s, "PC2").text = calledAnswers("Wire.write(9);");
            p.l.update(p.s), p.l.program(partOf(p.s, "PC2").id), p.go(0.2 - when);  // (as "Run it" does)
            const std::string said = p.said("PC1");
            int               sevens = 0, nines = 0, none = 0, other = 0;
            std::istringstream lines(said);
            for (std::string one; std::getline(lines, one);) ++(one == "1 7" ? sevens : one == "1 9" ? nines : one == "0 -1" || one == "1 255" ? none : other);
            if (sevens < 2 || nines < 4 || none > 2 || other || said.rfind("1 9\n") != said.size() - 4) p.bad += say(" %d times the old answer, %d times none, %d times the new one, %d others;", sevens, none, nines, other);
            p.content();
            if (!p.bad.empty()) bad += say(" a new program after %.4f s:", when) + p.bad;
        }
        result(bad.empty(), "A board that gives its address up, takes it again, or gets another program while it is called", bad.empty() ? "Wire.end() and Wire.begin() on an Uno and a Pico; a new program at four moments of a read" : bad.substr(1, 900));
    }
    {
        // A chip that sleeps does not hear its address: the clocks of a Pico and of an ESP32 stand still then. Afterwards it answers
        // again, the ESP32 with its program begun anew.
        Party light, deep;
        light.add(Is::Pico, "PC1", calledReadsAt("50, 200, 400", "i2c.readfrom_mem(0x43, 0, 4)"))
            .add(Is::Pico, "PC2", "from machine import I2CTarget, Pin\nimport machine, time\nt = I2CTarget(0, 0x43, mem=bytearray(b'abcd'), scl=Pin(5), sda=Pin(4))\ntime.sleep_ms(100)\nmachine.lightsleep(200)\n"
                                  "print('awake')\nwhile True:\n    time.sleep_ms(100)\n").lifted("PC1.3V3").go(0.25);
        if (!light.pc("PC2").attending(0).rests) light.bad += " after 0.25 s it is not said to rest;";
        light.go(0.2);
        if (light.pc("PC2").attending(0).rests) light.bad += " after 0.45 s it is said to rest still;";
        light.says("PC1", "b'abcd'\nnobody\nb'abcd'\n").says("PC2", "awake\n").content();
        deep.add(Is::Pico, "PC1", calledReadsAt("50, 200, 350, 500", "i2c.readfrom(0x43, 4)"))
            .add(Is::Esp32, "PC2", "#include <Wire.h>\nvoid setup() {\n  Wire.begin((uint8_t)0x43);\n  Wire.slaveWrite((const uint8_t*)\"abcd\", 4);\n  delay(100);\n  esp_sleep_enable_timer_wakeup(200000);\n"
                                   "  esp_deep_sleep_start();\n}\nvoid loop() {}\n").lifted("PC1.3V3").go(0.55);
        deep.says("PC1", "b'abcd'\nnobody\nb'abcd'\nnobody\n").content();
        const std::string bad = light.bad + deep.bad;
        result(bad.empty(), "A board that sleeps does not answer, and answers again when it is awake", bad.empty() ? "a Pico in a light sleep of 0.2 s; an ESP32 that sleeps deeply and begins anew" : bad.substr(1, 900));
    }
}

// ---- The ready circuits -----------------------------------------------------------------------------------------------------------------------
void testCalledCircuits() {
    std::string bad;
    int         done = 0;
    double      most = 0.0;
    const auto  goes = [&](Runner& r, double seconds) {  // (and how many steps of the engine that was for a second)
        const long long before = r.l.engine()->steps();
        r.go(seconds);
        most = std::max(most, static_cast<double>(r.l.engine()->steps() - before) / seconds);
    };
    const auto is = [&](const char* key, bool well, const std::string& what) {
        ++done;
        if (!well) bad += std::string(" ") + key + ": " + what + ";";
    };
    const auto last = [](const std::string& all) {  // the last complete line
        const std::string printed = linesOf(all);
        const size_t      end = printed.rfind('\n'), from = end == std::string::npos || end == 0 ? std::string::npos : printed.rfind('\n', end - 1);
        return end == std::string::npos ? std::string() : printed.substr(from == std::string::npos ? 0 : from + 1, end - (from == std::string::npos ? 0 : from + 1));
    };
    const auto light = [](Runner& r, const char* lamp) { return r.l.seenLight(r.at(lamp)); };  // (as an eye sees it: a pin that flickers dims it)
    const auto sober = [&](const char* key, Runner& r) {
        for (const Finding& f : review(r.l))
            if (f.level != Finding::Note) bad += std::string(" ") + key + ": the review says '" + f.text + "';";
    };
    {
        // The Uno sends a quarter of what it measures at its knob, and fetches how often the button of the Nano was pressed.
        Runner r("asks");
        r.l.persistence(0.03), goes(r, 1.0);
        is("asks", last(r.printed("UNO1")) == "pressed 0 times", "the Uno says '" + last(r.printed("UNO1")) + "'");
        const double dim = light(r, "D1");
        for (int k = 0; k < 2; ++k) r.press("S1", true), goes(r, 0.15), r.press("S1", false), goes(r, 0.15);
        is("asks", last(r.printed("UNO1")) == "pressed 2 times", "after two presses the Uno says '" + last(r.printed("UNO1")) + "'");
        r.put("RV1", "turn", 90.0), goes(r, 0.5);
        const std::string heard = calledTalk(*r.l.computer(r.at("NANO1")), true);
        const std::string lately = "w08:E6 r08:0002 ";  // (0.9 * 1023 / 4 = 230, and two presses)
        is("asks", heard.size() >= lately.size() && heard.compare(heard.size() - lately.size(), lately.size(), lately) == 0, "the Nano has heard " + heard.substr(heard.size() > 60 ? heard.size() - 60 : 0));
        is("asks", dim > 0.02 && light(r, "D1") > 2.5 * dim && light(r, "D1") < 3.5 * dim, say("the lamp shines with %.3f at 30 %% and %.3f at 90 %%", dim, light(r, "D1")));
        sober("asks", r);
    }
    {
        // The Raspberry Pi asks the Nano for two voltages: a thermistor (22 degrees, then 35) and a knob.
        Runner r("measures");
        goes(r, 1.2);
        is("measures", last(r.printed("PI1")) == "22.0 degrees, the knob at 39 %", "the Raspberry Pi says '" + last(r.printed("PI1")) + "'");
        is("measures", r.seen("D1", kGlow) < 0.01, "the alarm is on at 22 degrees");
        r.put("RT1", "celsius", 35.0), r.put("RV1", "turn", 80.0), goes(r, 1.2);
        is("measures", last(r.printed("PI1")) == "35.0 degrees, the knob at 80 %", "warm, the Raspberry Pi says '" + last(r.printed("PI1")) + "'");
        is("measures", r.seen("D1", kGlow) > 0.2, "the alarm is off at 35 degrees");
        sober("measures", r);
        // Without the wire for the data nobody answers, and the program says so.
        Spot at;
        if (!r.s.pinAt("NANO1.A4", at)) bad += " measures: no pin A4;";
        r.s.wires.erase(std::remove_if(r.s.wires.begin(), r.s.wires.end(), [&](const Wire& w) { return w.pts.front() == at || w.pts.back() == at; }), r.s.wires.end());
        r.l.update(r.s), goes(r, 1.5);
        is("measures", last(r.printed("PI1")) == "The Arduino does not answer", "without SDA the Raspberry Pi says '" + last(r.printed("PI1")) + "'");
    }
    {
        // The ESP32 reads the knob of the Pico out of its memory, and writes how bright the Pico's lamp shall be.
        Runner r("registers");
        r.l.persistence(0.03), goes(r, 1.3);
        is("registers", last(r.printed("ESP1")) == "1154 mV, 1 s since the Pico started", "the ESP32 says '" + last(r.printed("ESP1")) + "'");
        const double dim = light(r, "D1");
        r.put("RV1", "turn", 80.0), goes(r, 1.0);
        is("registers", last(r.printed("ESP1")) == "2640 mV, 2 s since the Pico started", "with the knob at 80 % the ESP32 says '" + last(r.printed("ESP1")) + "'");
        is("registers", dim > 0.02 && light(r, "D1") > 2.0 * dim && light(r, "D1") < 2.6 * dim, say("the lamp shines with %.3f at 35 %% and %.3f at 80 %%", dim, light(r, "D1")));
        sober("registers", r);
    }
    if (most > 25000.0) bad += say(" %.0f steps of the engine for a second;", most);
    result(bad.empty(), "The three ready circuits with computers that call each other do what their texts say",
           bad.empty() ? say("%d things as they should be; %.0f steps of the engine for a second at most", done, most) : bad.substr(1, 900));
}

}  // namespace
