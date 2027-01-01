// =============================================================================
//  circuit/examples_infrared.cpp  -  ready circuits with a remote control, and with light that carries messages
// =============================================================================
#include "examples.hpp"

namespace ckt {

namespace {

// ---- An Arduino listens to a remote control ------------------------------------------------------------------------------------------------
Sheet lamp() {
    Draft d("Arduino: a lamp with a remote control", "Each key has a number of its own. The remote control sends it in flashes of infrared light, 32 bits in 67 thousandths of a second: short pauses are zeros, long ones are ones. "
                                                     "The receiver makes high and low of them, and the library IRremote makes a number of that again. Click the Arduino to read what came.\n"
                                                     "Try: hold a key down with the mouse. 1 to 9 choose a colour, + and \xE2\x88\x92 make it brighter and darker, >|| switches it. Put the remote control 20 m away, or hold the mouse on the receiver: "
                                                     "then a hand covers it. Another kind of remote control sends other numbers.");
    d.put(Is::Uno, "UNO1", 10, 12).text = R"INO(// A lamp that a remote control switches, dims and colours.
#include <IRremote.hpp>

const int RED = 10, GREEN = 9, BLUE = 6;       // not 3 and 11: the receiver needs the timer that makes their pulses

// What the keys send. Another remote control? Press each of them, and read its number below.
const int PLAY = 0x43, MINUS = 0x07, PLUS = 0x15;
const int DIGITS[] = {0x16, 0x0C, 0x18, 0x5E, 0x08, 0x1C, 0x5A, 0x42, 0x52, 0x4A};

const byte COLOURS[10][3] = {{255, 140, 50},   // 0: candlelight
                             {255, 0, 0}, {0, 255, 0}, {0, 0, 255},
                             {255, 200, 0}, {0, 255, 200}, {255, 0, 200},
                             {255, 70, 0}, {110, 0, 255}, {255, 255, 255}};
bool on = true;
int colour = 0, bright = 60;                   // one of the ten; percent

void show() {
  float light = on ? bright * bright / 10000.0 : 0;   // a quarter of the light looks half as bright
  analogWrite(RED, COLOURS[colour][0] * light);
  analogWrite(GREEN, COLOURS[colour][1] * light);
  analogWrite(BLUE, COLOURS[colour][2] * light);
}

void setup() {
  Serial.begin(115200);
  IrReceiver.begin(2, ENABLE_LED_FEEDBACK);    // the small LED on the board flickers along
  show();
}

void loop() {
  if (!IrReceiver.decode()) return;            // nothing has come
  IrReceiver.printIRResultShort(&Serial);
  int key = IrReceiver.decodedIRData.command;
  bool still = IrReceiver.decodedIRData.flags & IRDATA_FLAGS_IS_REPEAT;  // the key has not been let go
  IrReceiver.resume();                         // ready for the next one

  if (key == PLUS) bright = min(bright + 5, 100);
  if (key == MINUS) bright = max(bright - 5, 5);
  if (key == PLAY && !still) on = !on;
  for (int n = 0; n < 10; n++)
    if (key == DIGITS[n]) colour = n, on = true;
  show();
}
)INO";
    d.label("5V", 2, 9, true), d.wire("UNO1.GND 1,10"), d.ground(1, 10);
    d.put(Is::Resistor, "R1", 27, 5, 0, {{"ohms", 220}}), d.put(Is::Resistor, "R2", 27, 10, 0, {{"ohms", 150}}), d.put(Is::Resistor, "R3", 27, 14, 0, {{"ohms", 150}});
    d.put(Is::Rgb, "D1", 37, 10);
    d.wire("UNO1.~10 21,9 21,5 R1.1"), d.wire("UNO1.~9 R2.1"), d.wire("UNO1.~6 R3.1");
    d.wire("R1.2 31,5 31,8 D1.R"), d.wire("R2.2 D1.G"), d.wire("R3.2 31,14 31,12 D1.B"), d.wire("D1.COM 42,10 42,12"), d.ground(42, 12);
    d.put(Is::Infrared, "IR1", 33, 22), d.wire("UNO1.2 22,18 22,20 IR1.OUT"), d.wire("IR1.GND 25,22"), d.ground(25, 22), d.label("5V", 29, 24, true);
    d.put(Is::Remote, "RC1", 52, 14);
    d.probe("OUT", 24, 20);
    d.set("window", 0.5), d.set("speed", 1.0);
    return d.done();
}

// ---- Two computers that talk by light ------------------------------------------------------------------------------------------------------
Sheet messages() {
    Draft d("An Arduino tells an ESP32 by light", "No wire leads from one to the other. Every two seconds the small Arduino measures how warm it is, and its LED says so in the language of a remote control: infrared light that flickers "
                                                  "38,000 times a second, in flashes. A transistor gives the LED 100 mA; a pin alone could not. The ESP32 understands it with quite another library. "
                                                  "The lab follows every single flicker of the LED, so such a message takes it about a second.\n"
                                                  "Try: turn the wheel over the thermometer with Shift. Hold the mouse on the receiver: a hand covers it, and after 5 seconds the display says that nothing comes. Click the receiver and "
                                                  "put it 40 m away, or into the sun.");
    d.put(Is::Nano, "NANO1", 10, 12).text = R"INO(// Every two seconds it says by light how warm it is.
#include <DHT.h>
#include <IRremote.hpp>

DHT sensor(7, DHT22);

void setup() {
  sensor.begin();
  IrSender.begin(3);
}

void loop() {
  delay(2000);                                 // the sensor is slow
  float t = sensor.readTemperature();
  if (isnan(t)) return;
  IrSender.sendNEC(0x10, round(t) + 50, 0);    // to device 0x10; a command is a number from 0 to 255
}
)INO";
    d.label("5V", 2, 16, true), d.wire("NANO1.GND 1,18"), d.ground(1, 18);
    d.put(Is::Damp, "U1", 29, 5, 0, {{"celsius", 21.5}}), d.wire("NANO1.D7 21,10 21,5 U1.DATA"), d.label("5V", 25, 3, true), d.wire("U1.GND 23,7"), d.ground(23, 7);
    d.put(Is::Resistor, "R1", 24, 14, 0, {{"ohms", 470}}), d.put(Is::Npn, "Q1", 30, 14), d.wire("NANO1.D3~ R1.1"), d.wire("R1.2 Q1.B"), d.ground(31, 16);
    d.put(Is::Led, "D1", 34, 12, 4, {{"colour", 6}, {"volts", 1.35}, {"amps", 0.1}}), d.put(Is::Resistor, "R2", 39, 12, 0, {{"ohms", 33}, {"watts", 0.5}});
    d.wire("Q1.C D1.K"), d.wire("D1.A R2.1"), d.label("5V", 41, 12);
    d.put(Is::Esp32, "ESP1", 67, 12, 0, {{"language", 1}}).text = R"INO(// Shows what comes by light. If nothing comes for five seconds, it says so.
#include <IRrecv.h>
#include <IRutils.h>
#include <TM1637Display.h>

IRrecv receiver(27);
TM1637Display digits(22, 21);
decode_results heard;
unsigned long last;
const uint8_t DEGREE = 0x63, NOTHING[] = {0x40, 0x40, 0x40, 0x40};

void setup() {
  Serial.begin(115200);
  digits.setBrightness(5);
  digits.setSegments(NOTHING);
  receiver.enableIRIn();
}

void loop() {
  if (receiver.decode(&heard)) {
    Serial.println(resultToHumanReadableBasic(&heard));
    if (heard.decode_type == NEC && heard.address == 0x10) {
      digits.showNumberDec((int)heard.command - 50, false, 3, 0);
      digits.setSegments(&DEGREE, 1, 3);
      last = millis();
    }
    receiver.resume();
  }
  if (last && millis() - last > 5000) {
    digits.setSegments(NOTHING);
    last = 0;
  }
}
)INO";
    d.wire("ESP1.GND 57,18"), d.ground(57, 18), d.label("3V3", 75, 19);
    d.put(Is::Infrared, "IR1", 51, 14, 4, {{"metres", 5.0}}), d.wire("IR1.OUT 57,12 57,14 ESP1.D27"), d.wire("IR1.GND 56,14"), d.ground(56, 14), d.label("3V3", 55, 16);
    d.put(Is::Digits4, "U2", 87, 10), d.wire("ESP1.D22 77,6 77,7 U2.CLK"), d.wire("ESP1.D21 U2.DIO"), d.label("3V3", 79, 11, true), d.wire("U2.GND 78,13"), d.ground(78, 13);
    d.probe("light", 31, 12), d.probe("OUT", 57, 13);
    d.set("window", 0.2), d.set("speed", 1.0);
    return d.done();
}

// ---- A Raspberry Pi, whose system listens by itself --------------------------------------------------------------------------------------------
Sheet menu() {
    Draft d("Raspberry Pi: a menu for a remote control", "A Raspberry Pi needs no library for this. Its system itself listens, once a line in config.txt says at which pin; remote.toml tells it which number is which key. For programs the remote "
                                                         "control is then a keyboard, which they read with evdev. The three files are beside the program.\n"
                                                         "Try: the arrows up and down choose a line, left and right change it, and go on while they are held; OK switches the lamp. Write os.system(\"ir-keytable -t\") into the program to see "
                                                         "every message.");
    Part& p = d.put(Is::Pi4, "PI1", 10, 14);
    p.text = R"PY(# Up and down choose, left and right change, OK switches the lamp.
import os
from evdev import InputDevice, ecodes, list_devices
from gpiozero import AngularServo, PWMLED
from luma.core.interface.serial import i2c
from luma.core.render import canvas
from luma.oled.device import ssd1306

os.system("sudo ir-keytable -c -w remote.toml")   # which number is which key
devices = [InputDevice(path) for path in list_devices()]
remote = [d for d in devices if d.name == "gpio_ir_recv"][0]

lamp = PWMLED(12)
blind = AngularServo(21, min_angle=-90, max_angle=90, min_pulse_width=0.0005, max_pulse_width=0.0025)   # from one end to the other
screen = ssd1306(i2c(port=1, address=0x3C))
rows = [["Lamp", 60], ["Blind", 30]]              # each with its percent
here, on = 0, True

def show():
    lamp.value = (rows[0][1] / 100) ** 2 * on
    blind.angle = rows[1][1] * 1.8 - 90
    with canvas(screen) as draw:
        for n, (name, percent) in enumerate(rows):
            y = 5 + 30 * n
            if n == here:
                draw.polygon([(0, y + 2), (7, y + 6), (0, y + 10)], fill="white")
            text = "off" if n == 0 and not on else f"{percent} %"
            draw.text((12, y), f"{name}  {text}", fill="white")
            draw.rectangle((12, y + 13, 116, y + 20), outline="white")
            draw.rectangle((12, y + 13, 12 + 104 * percent // 100, y + 20), fill="white")

show()
for event in remote.read_loop():
    if event.type != ecodes.EV_KEY or event.value == 0:   # 1: pressed, 2: still down, 0: let go
        continue
    key = ecodes.KEY[event.code]
    print(key)
    if key in ("KEY_UP", "KEY_DOWN") and event.value == 1:
        here = 1 - here
    elif key == "KEY_LEFT":
        rows[here][1] = max(rows[here][1] - 5, 0)
    elif key == "KEY_RIGHT":
        rows[here][1] = min(rows[here][1] + 5, 100)
    elif key == "KEY_OK" and event.value == 1:
        on = not on
    show()
)PY";
    p.files.put("config.txt", "# What the Raspberry Pi reads when it starts (/boot/firmware/config.txt)\ndtparam=i2c_arm=on\ndtoverlay=gpio-ir,gpio_pin=18\n");
    p.files.put("remote.toml", R"TOML([[protocols]]
name = "small remote control"
protocol = "nec"

[protocols.scancodes]
0x18 = "KEY_UP"
0x52 = "KEY_DOWN"
0x08 = "KEY_LEFT"
0x5a = "KEY_RIGHT"
0x1c = "KEY_OK"
0x45 = "KEY_NUMERIC_1"
0x46 = "KEY_NUMERIC_2"
0x47 = "KEY_NUMERIC_3"
0x44 = "KEY_NUMERIC_4"
0x40 = "KEY_NUMERIC_5"
0x43 = "KEY_NUMERIC_6"
0x07 = "KEY_NUMERIC_7"
0x15 = "KEY_NUMERIC_8"
0x09 = "KEY_NUMERIC_9"
0x19 = "KEY_NUMERIC_0"
0x16 = "KEY_NUMERIC_STAR"
0x0d = "KEY_NUMERIC_POUND"
)TOML");
    d.put(Is::Oled, "U1", -13, 15), d.wire("PI1.GPIO2 -10,5 U1.SDA"), d.wire("PI1.GPIO3 -12,6 U1.SCL"), d.wire("PI1.3V3 -14,4 U1.VCC"), d.wire("U1.GND -16,8 -18,8"), d.ground(-18, 8);
    d.wire("PI1.GND 20,6"), d.ground(20, 6);
    d.put(Is::Infrared, "IR1", 31, 11), d.wire("PI1.GPIO18 IR1.OUT"), d.wire("IR1.GND 23,11"), d.ground(23, 11), d.label("3V3", 27, 13, true), d.label("3V3", 2, 12, true);
    d.put(Is::Resistor, "R1", 25, 19, 0, {{"ohms", 220}}), d.put(Is::Led, "D1", 32, 19, 0, {{"colour", 2}}), d.wire("PI1.GPIO12 R1.1"), d.wire("R1.2 D1.A"), d.wire("D1.K 36,19"), d.ground(36, 19);
    d.put(Is::Servo, "M1", 32, 24), d.wire("PI1.GPIO21 M1.signal"), d.label("5V", 29, 24, true), d.wire("M1.- 27,25"), d.ground(27, 25), d.label("5V", 18, 4);
    d.put(Is::Remote, "RC1", 48, 14, 0, {{"kind", 1}});
    d.probe("OUT", 22, 9);
    d.set("window", 1.0), d.set("speed", 1.0);
    return d.done();
}

}  // namespace

const std::vector<Example>& infraredExamples() {
    static const std::vector<Example> all = {
        {"irlamp", "Remote controls", "Arduino: a lamp with a remote control", "On and off, brighter, ten colours", lamp},
        {"irtalk", "Remote controls", "Arduino and ESP32: messages by light", "A thermometer without a wire", messages},
        {"irmenu", "Remote controls", "Raspberry Pi: a menu for a remote control", "A display, a lamp and a blind", menu},
    };
    return all;
}

}  // namespace ckt
