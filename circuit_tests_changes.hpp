// =============================================================================
//  circuit_tests_changes.hpp  -  checks of circuits that somebody changes while
//                                their programs talk to chips
// =============================================================================
//  A part of circuit_tests.cpp, whose helpers it uses. Most of what goes over a bus
//  takes a short way in the lab, and after every change it has to be proven anew that
//  the wires are good for it. Whatever is under way at that moment must neither get
//  lost nor arrive twice: on a table nobody notices either when a resistor is put in
//  somewhere else.
// =============================================================================
#pragma once

#include <random>

namespace {

// reference/chip/clock.cpp: it reads a clock over I²C and a converter over SPI by the registers of its chip, and says which readings went wrong.
const char* const kClockCode = R"_(:100000000C9434000C9434000C9434000C943400A0
:100010000C9434000C9434000C9434000C94340090
:100020000C9434000C9434000C9434000C94340080
:100030000C9434000C9434000C9434000C94340070
:100040000C9434000C9434000C9434000C94340060
:100050000C9434000C9434000C9434000C94340050
:100060000C9434000C94340011241FBECFEFD8E060
:10007000DEBFCDBF21E0A0E0B1E001C01D92A730FE
:10008000B207E1F70E948B00FFCF9091C00095FF6F
:10009000FCCF8093C6000895CF92DF92EF92FF923B
:1000A0000F931F93CF93DF936C0105E010E0C0E145
:1000B000D7E28AE0E82EF12CCC16DD0618F4C13028
:1000C000D10559F4C601BE010E944901CB01B70117
:1000D0000E944901805D0E944500CE01B7010E9447
:1000E0004901EB010150110939F780E2DF91CF910D
:1000F0001F910F91FF90EF90DF90CF900C944500EF
:1001000084688093BC008091BC0087FFFCCF809105
:10011000B900887F089580E190E09093C5008093B6
:10012000C40082E08093C00086E08093C20088E033
:100130008093C10088E48093B8002A9A84B18C62CD
:1001400084B981E58CBDEE24E394F12C20ED922E50
:1001500031ED832ED4E9BB24B39440E8A42E54E6B9
:10016000C52ED12C80E20E948000C82F883009F073
:1001700049C09092BB0080E00E948000C82F883167
:1001800009F040C01092BB0080E00E948000C82FA0
:100190008832C1F580E20E948000C82F803191F53D
:1001A0008092BB0080E00E948000C82F803451F50F
:1001B00000E011E0712C26E080E4721201C080E0C2
:1001C0000E948000C82F90E0E6E07E1699F080350E
:1001D0009105C1F48091BB00F80181938F01739464
:1001E000EACFC701B6010E944901892B09F04DC031
:1001F0008EE249C08835910529F48091BB00F80151
:100200008083C0E0D093BC008091BC0084FDFCCF13
:100210002A98BEBC0DB407FEFDCF8EB5AEBC0DB4A2
:1002200007FEFDCF0EB510E0102F0027002713703A
:100230001EBC0DB407FEFDCF8EB5082B2A9AC11146
:100240000DC080910201823149F48091060186320D
:1002500029F4C8018E5F9140049718F2C7010E94EB
:100260004C008C2F90E00E944C008091020190E0A5
:100270000E944C008091060190E00E944C00C80151
:100280000E944C008AE00E944500FFEFEF1AFF0A2F
:1002900069CFAA1BBB1B51E107C0AA1FBB1FA61732
:1002A000B70710F0A61BB70B881F991F5A95A9F71F
:0A02B00080959095BC01CD010895E2
:00000001FF
)_";

// What a program has on its wires, and what it says if something goes wrong there: everything but dots.
struct Talker {
    const char* name;
    Is          board;
    const char* wires;    // "part pin=... pin=...; part ..."
    const char* program;
    double      begins;   // s: then the changes begin,
    double      pace;     // and come so often
    const char* bus;      // here hangs a resistor that changes, too
};
const Talker kTalkers[] = {
    {"a clock over I\xC2\xB2" "C", Is::Uno, "clock VCC=V5 GND=GND SDA=A4 SCL=A5", R"cpp(#include <RTClib.h>
RTC_DS3231 rtc;
int n = 0;
void setup() { Serial.begin(115200); rtc.begin(); }
void loop() {
  DateTime now = rtc.now();
  if (now.year() != 2026 || now.month() != 1 || now.day() != 1 || now.hour() != 12) Serial.print(now.year()), Serial.print('!');
  else if (++n % 20 == 0) Serial.print('.');
}
)cpp", 0.05, 0.02, "A4"},
    {"a clock at a Pico", Is::Pico, "clock VCC=3V3 GND=GND SDA=GP4 SCL=GP5", R"py(from machine import Pin, I2C
i2c = I2C(0, sda=Pin(4), scl=Pin(5), freq=400000)
n = 0
while True:
    try: b = i2c.readfrom_mem(0x68, 0, 7)
    except OSError as e: b = [e] * 7
    n += 1
    if b[2] != 0x12 or b[4] != 1 or b[6] != 0x26: print(b[2], b[4], b[6])
    elif n % 20 == 0: print(".", end="")
)py", 0.05, 0.02, "GP4"},
    {"an A/D converter over SPI", Is::Uno, "adc VDD=V5 VREF=V5 AGND=GND DGND=GND CLK=13 DOUT=12 DIN=~11 CS=~10 CH0=HALF", R"cpp(#include <SPI.h>
int n = 0;
void setup() { Serial.begin(115200); pinMode(10, OUTPUT); digitalWrite(10, HIGH); SPI.begin(); }
void loop() {
  digitalWrite(10, LOW);
  byte b[3] = {1, 0x80, 0};
  SPI.transfer(b, 3);
  digitalWrite(10, HIGH);
  int v = (b[1] & 3) << 8 | b[2];
  if (v < 510 || v > 513) Serial.print(v), Serial.print('!');
  else if (++n % 50 == 0) Serial.print('.');
}
)cpp", 0.05, 0.02, "12"},
    {"machine code with both", Is::Uno, "clock VCC=V5 GND=GND SDA=A4 SCL=A5; adc VDD=V5 VREF=V5 AGND=GND DGND=GND CLK=13 DOUT=12 DIN=~11 CS=~10 CH0=HALF", kClockCode, 0.05, 0.02, "A4"},
    {"a thermometer on one wire", Is::Uno, "ds18b20 VCC=V5 GND=GND DQ=2", R"cpp(#include <OneWire.h>
OneWire ds(2);
int n = 0;
void setup() { Serial.begin(115200); }
void loop() {
  byte b[9];
  bool there = ds.reset();
  ds.write(0xCC), ds.write(0xBE), ds.read_bytes(b, 9);
  if (!there || OneWire::crc8(b, 8) != b[8] || b[5] != 0xff) Serial.print(there), Serial.print(b[5]), Serial.print('!');
  else if (++n % 5 == 0) Serial.print('.');
}
)cpp", 0.05, 0.02, "2"},
    {"a sensor for damp air", Is::Uno, "dht VCC=V5 GND=GND DATA=2", R"cpp(#include <DHT.h>
DHT dht(2, DHT22);
void setup() { Serial.begin(115200); dht.begin(); delay(2000); }
void loop() {
  if (!dht.read(true)) Serial.print("!");
  else Serial.print('.');
  delay(2000);
}
)cpp", 2.0, 0.0006, "2"},
    {"a serial port", Is::Esp32, "gps VCC=3V3 GND=GND TX=RX2 RX=TX2", R"cpp(#include <TinyGPSPlus.h>
TinyGPSPlus gps;
unsigned long bad = 0, n = 0;
void setup() { Serial.begin(115200); Serial2.begin(9600, SERIAL_8N1, 16, 17); }
void loop() {
  while (Serial2.available()) gps.encode(Serial2.read());
  if (gps.failedChecksum() != bad) bad = gps.failedChecksum(), Serial.print('!');
  if (gps.passedChecksum() != n) n = gps.passedChecksum(), Serial.print('.');
}
)cpp", 1.05, 0.006, "RX2"},
    {"a string of lights", Is::Uno, "strip VCC=V5 GND=GND DIN=~6", R"cpp(#include <Adafruit_NeoPixel.h>
Adafruit_NeoPixel lights(8, 6, NEO_GRB + NEO_KHZ800);
void setup() { lights.begin(); }
void loop() {
  for (int i = 0; i < 8; i++) lights.setPixelColor(i, 30 * i, 255 - 30 * i, 7 * i);
  lights.show();
}
)cpp", 0.05, 0.02, "~6"},
    {"a colour display", Is::Uno, "tft VCC=VDD GND=GND SCK=13 MOSI=~11 CS=~10 DC=8 RES=~9 BL=VDD", R"cpp(#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
Adafruit_ST7735 tft(10, 8, 9);
uint16_t dots[256];
void setup() {
  tft.initR(INITR_BLACKTAB);
  for (int i = 0; i < 256; i++) dots[i] = i * 251;
}
void loop() { tft.drawRGBBitmap(20, 30, dots, 16, 16); }
)cpp", 1.2, 0.02, "13"},
    {"a text display", Is::Uno, "lcd16 VSS=GND VDD=V5 V0=GND RW=GND A=V5 K=GND RS=12 E=~11 D4=~5 D5=4 D6=~3 D7=2", R"cpp(#include <LiquidCrystal.h>
LiquidCrystal lcd(12, 11, 5, 4, 3, 2);
void setup() { lcd.begin(16, 2); }
void loop() { lcd.setCursor(0, 0); lcd.print("Hello, world! 42"); lcd.setCursor(0, 1); lcd.print("abcdefghijklmnop"); }
)cpp", 0.1, 0.02, "4"},
};
void testChangedMeanwhile(int first, int last) {
    std::string bad, told;
    int         changes = 0;
    for (int k = first; k < last; ++k) {
        const Talker& t = kTalkers[k];
        Handled       h(t.board, t.program);
        if (t.program == kClockCode) partOf(h.r.d.sheet, "PC1").put("chip", 1.0);
        std::istringstream all(t.wires);
        int                u = 0;
        for (std::string one; std::getline(all, one, ';');) {
            std::istringstream part(one);
            std::string        kind, pins;
            part >> kind, std::getline(part, pins);
            Is is = Is::kCount;
            for (int q = 0; q < ckt::kKinds; ++q)
                if (kind == ckt::kindOf(static_cast<Is>(q)).key) is = static_cast<Is>(q);
            h.with(is, say("U%d", ++u).c_str(), pins);
        }
        const auto seen = [&] { return h.l.device(placeOf(h.s, "U1"))->screen(); };
        h.with(Is::Resistor, "R1", std::string("1=VDD 2=") + t.bus, {{"ohms", 22000.0}}).with(Is::Resistor, "R2", "1=V5 2=HALF", {{"ohms", 1000.0}}).with(Is::Resistor, "R3", "1=HALF 2=GND", {{"ohms", 1000.0}});
        h.with(Is::Resistor, "R4", "1=V5 2=GND", {{"ohms", 1000.0}}).begin(0.2);
        h.go(t.begins);
        const size_t               dots = h.said().size();
        std::mt19937               dice(5);
        std::vector<std::uint32_t> was;
        std::string                words;
        const auto                 dotsNow = [&] { return seen()->words.empty() ? seen()->dots : std::vector<std::uint32_t>(1); };  // (those of a text display fade slowly)
        if (const auto* s = seen()) was = dotsNow(), words = s->words;
        for (int c = 0; c < 48 && h.bad.empty(); ++c, ++changes) {
            h.go(t.pace * (0.2 + 1e-3 * (dice() % 800)));
            switch (c % 4) {
                case 0: h.s.add(makePart(Is::Resistor, {80, 80})), h.l.update(h.s); break;       // the whole circuit is made anew
                case 1: h.put("R1", "ohms", 20000.0 + 10.0 * c); break;                            // at the bus itself
                case 2: h.s.erase({h.s.parts.back().id}), h.l.update(h.s); break;
                default: h.put("R4", "ohms", 1000.0 + c); break;
            }
            if (was.empty()) continue;
            h.go(0.002);
            if (dotsNow() != was || seen()->words != words) h.bad += say(" it shows something else after change %d: '", c + 1) + seen()->words + "';";
        }
        h.go(std::max(0.01, 2.0 * t.pace));
        const std::string said = h.said();
        if (said.find_first_not_of(".\n") != std::string::npos) h.bad += " it says " + said.substr(0, 300) + ";";
        if (was.empty() && said.size() <= dots + (t.pace < 0.001 ? 0 : 1)) h.bad += " it has not read anything meanwhile;";
        if (!was.empty() && std::set<std::uint32_t>(was.begin(), was.end()).size() < 3 && words.find("world") == std::string::npos) h.bad += " it shows nothing;";
        if (!h.bad.empty()) bad += std::string(" ") + t.name + ":" + h.bad;
        else told += std::string(told.empty() ? "" : ", ") + t.name;
    }
    result(bad.empty(), "Somebody changes the circuit while its program talks", bad.empty() ? say("%d times; nothing of it gets lost or comes twice: ", changes) + told : bad);
}

}  // namespace
