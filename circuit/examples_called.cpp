// =============================================================================
//  circuit/examples_called.cpp  -  ready circuits with computers that call each other over I²C
// =============================================================================
#include "examples.hpp"

namespace ckt {

namespace {

// ---- One Arduino asks, another answers ------------------------------------------------------------------------------------------------------
Sheet askAndAnswer() {
    Draft d("Two Arduinos: one asks, one answers", "Over the two wires SDA and SCL a computer can call another one by an address, as it calls a display or a sensor. The Uno asks: ten times a second it sends how bright the lamp "
                                                   "shall be, and fetches how often the button was pressed. The Nano answers at address 8. Its library calls one function of the program when a message has come, and another "
                                                   "when somebody wants an answer; the Uno waits meanwhile, with the clock held down. R1 and R2 lift the two wires: chips only ever pull them down.\n"
                                                   "Try: turn the knob (Shift and the wheel), and hold the button down with the mouse. Click one of the two and open Buses: there is what it has said and heard. "
                                                   "Let the scope show 1 ms and slow the time down to 1 ms a second: the address, the bytes and their acknowledgements pass by. "
                                                   "Give the Nano another address, or put delayMicroseconds(5000); into its function wanted(), and read what the lab thinks of that.");
    d.put(Is::Uno, "UNO1", 10, 12, 4).text = R"INO(// The one that asks. Ten times a second it tells the other Arduino how bright its lamp
// shall be, and asks how often its button was pressed.
#include <Wire.h>

const int OTHER = 8;                           // the address that the other one has chosen

void setup() {
  Serial.begin(115200);
  Wire.begin();                                // without an address: this one only calls
}

void loop() {
  Wire.beginTransmission(OTHER);
  Wire.write(analogRead(A0) / 4);              // one byte: 0 to 255
  byte result = Wire.endTransmission();        // 0: it has taken it

  if (result == 0 && Wire.requestFrom(OTHER, 2) == 2) {
    int presses = Wire.read() << 8 | Wire.read();
    Serial.print("pressed ");
    Serial.print(presses);
    Serial.println(" times");
  } else {
    Serial.println("nobody answers");
  }
  delay(100);
}
)INO";
    d.put(Is::Nano, "NANO1", 44, 18).text = R"INO(// The one that answers, at address 8. The library calls came() when a message is complete,
// and wanted() when somebody asks for an answer. Both come in the middle of whatever loop()
// is doing, and the other Arduino waits meanwhile: they have to be short.
#include <Wire.h>

const int LAMP = 9, BUTTON = 2;
volatile byte bright;                          // volatile: it changes behind the back of loop()
volatile int presses;

void came(int count) {                         // so many bytes have come
  while (Wire.available()) bright = Wire.read();
}

void wanted() {                                // the answer: two bytes, the high one first
  byte answer[] = {highByte(presses), lowByte(presses)};
  Wire.write(answer, 2);
}

void setup() {
  pinMode(BUTTON, INPUT_PULLUP);
  Wire.begin(8);                               // with an address: others can call this one
  Wire.onReceive(came);
  Wire.onRequest(wanted);
}

void loop() {
  static bool was;
  analogWrite(LAMP, bright);
  bool down = digitalRead(BUTTON) == LOW;
  if (down && !was) {
    noInterrupts();                            // an int is two bytes: nobody shall ask between them
    presses++;
    interrupts();
  }
  was = down;
  delay(10);                                   // a button bounces for a few milliseconds
}
)INO";
    d.put(Is::Pot, "RV1", 23, 11, 3, {{"turn", 30}});
    d.wire("UNO1.5V RV1.2"), d.wire("RV1.wiper 21,14 UNO1.A0"), d.ground(23, 13), d.wire("18,10 19,10"), d.ground(19, 10);
    d.put(Is::Resistor, "R1", 26, 14, 1, {{"ohms", 4700}}), d.put(Is::Resistor, "R2", 30, 14, 1, {{"ohms", 4700}});
    d.wire("RV1.2 26,9 R1.1"), d.wire("26,9 30,9 R2.1"), d.wire("R1.2 26,18"), d.wire("R2.2 30,19");
    d.wire("UNO1.A4 NANO1.A4"), d.wire("UNO1.A5 NANO1.A5"), d.wire("36,24 35,24"), d.ground(35, 24);
    d.put(Is::Resistor, "R3", 56, 14, 0, {{"ohms", 330}}), d.put(Is::Led, "D1", 62, 14, 0, {{"colour", 3}});
    d.wire("NANO1.D9~ R3.1"), d.wire("R3.2 D1.A"), d.wire("D1.K 66,14"), d.ground(66, 14);
    d.put(Is::Button, "S1", 56, 21), d.wire("NANO1.D2 S1.1"), d.wire("S1.2 60,21"), d.ground(60, 21);
    d.probe("SDA", 33, 18), d.probe("SCL", 22, 19, true);
    d.set("window", 1.0), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

// ---- An Arduino measures for a Raspberry Pi ---------------------------------------------------------------------------------------------------
Sheet measuresFor() {
    Draft d("Raspberry Pi: an Arduino measures for it", "A Raspberry Pi has no analogue inputs, an Arduino Nano has eight. So the Nano measures for it, as a chip made for that would: the Raspberry Pi first sends the number of an input, "
                                                        "then it fetches two bytes. The Nano is made for 5 V and the Raspberry Pi for 3.3 V. That goes well here, because the Raspberry Pi's own resistors lift the two wires to 3.3 V, "
                                                        "which still counts as high for the Nano; the weak pull-ups that the Nano switches on raise them by less than a tenth of a volt.\n"
                                                        "Try: warm the thermistor above 30 \xC2\xB0""C (Shift and the wheel), and turn the knob. Take one of the two wires away: the Raspberry Pi notices that nobody answers. "
                                                        "Click the Nano and open Buses to read what came and what it answered.");
    d.put(Is::Pi4, "PI1", 10, 18, 4).text = R"PY(# A Raspberry Pi has no analogue inputs. An Arduino measures for it,
# and hands a number over when it is asked.
from smbus2 import SMBus
from gpiozero import LED
from math import log
from time import sleep

ARDUINO = 0x12                   # the address that its program has chosen
alarm = LED(17)

with SMBus(1) as bus:
    while True:
        try:
            warmth = bus.read_word_data(ARDUINO, 0)   # what its first input measures: 0 to 1023
            knob = bus.read_word_data(ARDUINO, 1)     # ... and its second
        except OSError:
            print("The Arduino does not answer")
            sleep(1)
            continue
        share = min(max(warmth, 1), 1022) / 1023      # of 5 V
        r = 10000 * (1 / share - 1)                   # ohms of the thermistor
        t = 1 / (1 / 298.15 + log(r / 10000) / 3950) - 273.15
        print(f"{t:.1f} degrees, the knob at {knob * 100 // 1023} %")
        alarm.value = t > 30
        sleep(0.5)
)PY";
    d.put(Is::Nano, "NANO1", 52, 9).text = R"INO(// Measures two voltages again and again. The Raspberry Pi first says which one it wants,
// then it fetches it: two bytes, the low one first.
#include <Wire.h>

const int INPUTS[] = {A0, A7};
int measured[2];                               // 0 to 1023
volatile byte wants;                           // which one: the Raspberry Pi says so first

void came(int count) {                         // a message is complete
  wants = Wire.read();
}

void wanted() {                                // it asks for the answer, and waits for it
  int value = wants < 2 ? measured[wants] : 0;
  Wire.write(lowByte(value));
  Wire.write(highByte(value));
}

void setup() {
  Wire.begin(0x12);                            // with an address: others can call this one
  Wire.onReceive(came);
  Wire.onRequest(wanted);
}

void loop() {
  for (int i = 0; i < 2; i++) {
    int value = analogRead(INPUTS[i]);
    noInterrupts();                            // an int is two bytes: nobody shall ask between them
    measured[i] = value;
    interrupts();
  }
  delay(20);
}
)INO";
    d.wire("PI1.GPIO2 NANO1.A4"), d.wire("PI1.GPIO3 NANO1.A5"), d.wire("18,20 19,20"), d.ground(19, 20);
    d.put(Is::Thermistor, "RT1", 38, 3, 1, {{"celsius", 22.0}}), d.put(Is::Resistor, "R1", 36, 5, 0, {{"ohms", 10e3}});
    d.label("5V", 38, 1), d.wire("RT1.2 NANO1.A0"), d.ground(34, 5);
    d.put(Is::Pot, "RV1", 37, 16, 0, {{"turn", 40}});
    d.wire("RV1.wiper 37,12 NANO1.A7"), d.label("5V", 39, 16), d.ground(35, 16), d.label("5V", 44, 13, true), d.wire("NANO1.GND 43,15 43,17"), d.ground(43, 17);
    d.put(Is::Resistor, "R2", 22, 13, 0, {{"ohms", 330}}), d.put(Is::Led, "D1", 28, 13);
    d.wire("PI1.GPIO17 R2.1"), d.wire("R2.2 D1.A"), d.wire("D1.K 32,13"), d.ground(32, 13);
    d.probe("SDA", 30, 9), d.probe("SCL", 24, 10, true);
    d.set("window", 2.0), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

// ---- A Pico that others read like a memory -------------------------------------------------------------------------------------------------
Sheet registers() {
    Draft d("ESP32 and Pico: a memory to read", "MicroPython can make a Pico look like a memory chip: machine.I2CTarget with mem= answers by itself, also while the program sleeps. Whoever calls sends the number of a byte, "
                                                "and reads or writes from there on. The Pico keeps the voltage of its knob in the bytes 0 and 1 and the seconds since its start in 2 to 5; byte 6 says how bright its lamp "
                                                "shall be. The ESP32 reads the knob and writes the lamp: so the lamp follows the knob by way of another computer.\n"
                                                "Try: turn the knob (Shift and the wheel). Click the Pico and open Buses to see what the ESP32 reads and writes. Change the address 0x41 in one of the two programs only.");
    d.put(Is::Pico, "PICO1", 18, 16, 4).text = R"PY(# A Pico that others read like a memory chip. MicroPython answers by itself:
# the program only keeps the eight bytes up to date.
from machine import Pin, ADC, PWM, I2CTarget
import struct, time

memory = bytearray(8)    # 0, 1: the knob in millivolts; 2 to 5: seconds since the start; 6: the lamp
port = I2CTarget(0, 0x41, mem=memory, scl=Pin(5), sda=Pin(4))
knob = ADC(26)
lamp = PWM(Pin(15), freq=200)
started = time.ticks_ms()

while True:
    millivolts = knob.read_u16() * 3300 // 65535
    seconds = time.ticks_diff(time.ticks_ms(), started) // 1000
    struct.pack_into("<HI", memory, 0, millivolts, seconds)
    lamp.duty_u16(memory[6] * 257)
    time.sleep_ms(20)
)PY";
    d.put(Is::Esp32, "ESP1", 50, 14, 4).text = R"PY(# Reads the Pico like a memory chip: the bytes 0 and 1 are its knob, byte 6 is its lamp.
from machine import Pin, I2C
import struct, time

PICO = 0x41
i2c = I2C(0, scl=Pin(22), sda=Pin(21), freq=100000)

while True:
    try:
        millivolts, seconds = struct.unpack("<HI", i2c.readfrom_mem(PICO, 0, 6))
        i2c.writeto_mem(PICO, 6, bytes([millivolts * 255 // 3300]))   # its lamp follows its knob
        print(millivolts, "mV,", seconds, "s since the Pico started")
    except OSError:
        print("The Pico does not answer")
    time.sleep(0.25)
)PY";
    d.put(Is::Pot, "RV1", 6, 15, 5, {{"turn", 35}});
    d.wire("RV1.wiper PICO1.GP26"), d.label("3V3", 6, 13, true), d.ground(6, 17), d.label("3V3", 10, 10, true);
    d.put(Is::Resistor, "R1", 27, 6, 1, {{"ohms", 4700}}), d.put(Is::Resistor, "R2", 32, 5, 1, {{"ohms", 4700}});
    d.wire("PICO1.GP4 ESP1.D21"), d.wire("PICO1.GP5 28,12 28,8 ESP1.D22"), d.wire("R1.2 27,11"), d.wire("R2.2 32,8"), d.wire("R1.1 27,3 R2.1"), d.label("3V3", 27, 3, true);
    d.wire("26,13 27,13"), d.ground(27, 13), d.wire("42,20 41,20"), d.ground(41, 20);
    d.put(Is::Resistor, "R3", 30, 25, 0, {{"ohms", 330}}), d.put(Is::Led, "D1", 36, 25, 0, {{"colour", 2}});
    d.wire("PICO1.GP15 R3.1"), d.wire("R3.2 D1.A"), d.wire("D1.K 40,25"), d.ground(40, 25);
    d.probe("SDA", 38, 11), d.probe("SCL", 38, 8);
    d.set("window", 1.0), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

}  // namespace

const std::vector<Example>& calledExamples() {
    static const std::vector<Example> all = {
        {"asks", "Computer to computer", "Two Arduinos: one asks, one answers", "Two wires, an address, two functions", askAndAnswer},
        {"measures", "Computer to computer", "Raspberry Pi: an Arduino measures for it", "Analogue inputs for a computer that has none", measuresFor},
        {"registers", "Computer to computer", "ESP32 and Pico: a memory to read", "MicroPython answers by itself", registers},
    };
    return all;
}

}  // namespace ckt
