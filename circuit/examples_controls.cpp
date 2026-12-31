// =============================================================================
//  circuit/examples_controls.cpp  -  ready circuits with keys, knobs, a stick, a motion sensor and stepper motors
// =============================================================================
#include "examples.hpp"

namespace ckt {

namespace {

// ---- A keypad ----------------------------------------------------------------------------------------------------------------------
Sheet lock() {
    Draft d("Arduino: a lock with a code", "Sixteen keys need only eight wires, for each key joins one row with one column. Ninety times a second the program pulls one column after the other to ground for a moment "
                                           "and looks which row follows; in between they hang in the air. A servo moves the bolt.\n"
                                           "Try: press 2, 5, 8, 0 and then # with the mouse. * takes back what was typed. Hold the 1 down: on the scope row 1 goes to ground whenever column 1 does. Whoever is wrong three times has "
                                           "to wait.");
    d.put(Is::Uno, "UNO1", 10, 12).text = R"INO(// The code and then # open the lock; * takes back what was typed.
#include <Keypad.h>
#include <LiquidCrystal_I2C.h>
#include <Servo.h>

const char CODE[] = "2580";
const int SHUT = 0, OPEN = 90;                 // degrees of the servo that moves the bolt

char keys[4][4] = {{'1', '2', '3', 'A'},
                   {'4', '5', '6', 'B'},
                   {'7', '8', '9', 'C'},
                   {'*', '0', '#', 'D'}};
byte rows[] = {9, 8, 7, 6}, columns[] = {5, 4, 3, 2};
Keypad pad(makeKeymap(keys), rows, columns, 4, 4);
LiquidCrystal_I2C lcd(0x27, 16, 2);
Servo bolt;
String typed;
int wrong = 0;                                 // times, one after the other

void show(const char *first, const char *second) {
  lcd.clear();
  lcd.print(first);
  lcd.setCursor(0, 1);
  lcd.print(second);
}

void ask() {
  typed = "";
  show("The code, then #", "");
}

void check() {
  if (typed == CODE) {
    wrong = 0;
    show("Open", "for 4 seconds");
    bolt.write(OPEN);
    delay(4000);
    bolt.write(SHUT);
  } else if (++wrong < 3) {
    show("Wrong", "");
    delay(1000);
  } else {
    for (int s = 10; s > 0; s--) {             // whoever guesses has to wait
      show("Wrong: now wait", "");
      lcd.print(s);
      delay(1000);
    }
    wrong = 0;
  }
  ask();
}

void setup() {
  lcd.init();
  lcd.backlight();
  bolt.attach(11);
  bolt.write(SHUT);
  ask();
}

void loop() {
  char key = pad.getKey();                     // 0, unless one has just gone down
  if (key == '*') {
    ask();
  } else if (key == '#') {
    check();
  } else if (key && typed.length() < 16) {
    typed += key;
    lcd.print('*');
  }
}
)INO";
    d.put(Is::Keypad, "KP1", 34, 0), d.put(Is::TextLcd, "U1", -16, 17, 4), d.put(Is::Servo, "SV1", -10, 3, 4), d.put(Is::Supply, "V1", -4, 5, 0, {{"volts", 5}, {"amps", 2}});
    d.wire("UNO1.~9 30,10 KP1.R1"), d.wire("UNO1.8 31,11 KP1.R2"), d.wire("UNO1.7 32,13 KP1.R3"), d.wire("UNO1.~6 33,14 KP1.R4");
    d.wire("UNO1.~5 35,15 KP1.C1"), d.wire("UNO1.4 36,16 KP1.C2"), d.wire("UNO1.~3 37,17 KP1.C3"), d.wire("UNO1.2 38,18 KP1.C4");
    d.wire("UNO1.A4 U1.SDA"), d.wire("UNO1.A5 -1,19 -1,20 U1.SCL"), d.wire("UNO1.5V -2,9 -2,16 U1.VCC"), d.wire("U1.GND -3,14"), d.ground(-3, 14);
    d.wire("UNO1.~11 20,8 20,0 -6,0 -6,2 SV1.signal"), d.wire("SV1.+ V1.+"), d.wire("SV1.- -6,4 -6,7 V1.-"), d.ground(-4, 7), d.wire("UNO1.GND 1,10"), d.ground(1, 10);
    d.probe("column1", 24, 15), d.probe("row1", 24, 10);
    d.set("window", 0.05), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

// ---- A rotary encoder ----------------------------------------------------------------------------------------------------------------
Sheet knob() {
    Draft d("Pico: a knob without an end", "A rotary encoder has two contacts that open and close one after the other. Which of them comes first says which way the knob turns; it knows no place, so the program counts its "
                                           "clicks. D1 takes 0.7 V from the ring's supply: with 4.3 V its lights take the Pico's 3.3 V for a high level, with 5 V they need not.\n"
                                           "Try: drag the knob round with the mouse, and the lights go with it. Press its middle: now it sets their colour, and then their number. The scope shows how the contacts take turns.");
    d.put(Is::Pico, "PICO1", 10, 14).text = R"PY(# Turn the knob, and the lights turn with it. Press it, and it sets something else.
import time
from machine import Pin
from neopixel import NeoPixel
from rotary_irq_rp2 import RotaryIRQ

LIGHTS = 24
ring = NeoPixel(Pin(18), LIGHTS)
button = Pin(4, Pin.IN, Pin.PULL_UP)
knob = RotaryIRQ(2, 3, min_val=0, max_val=LIGHTS - 1, range_mode=RotaryIRQ.RANGE_WRAP, pull_up=True)

NAMES = "their place", "their colour", "how many there are"
values = [0, 14, 5]                    # one for each of these, from 0 to 23
which = 0

def colour(k, bright):                 # 0 to 23: from red over green and blue back to red
    part, more = k // 8, k % 8 * bright // 8
    three = [bright - more, more, 0]
    return tuple(three[-part:] + three[:-part])

def draw():
    place, hue, number = values
    for k in range(LIGHTS):
        ring[k] = colour(hue, 60) if (place - k) % LIGHTS <= number else (0, 0, 0)
    ring.write()

time.sleep_ms(20)                      # until C1 has its charge: before that the ring does not listen
draw()
while True:
    if knob.value() != values[which]:
        values[which] = knob.value()
        draw()
    if not button.value():             # it leads to ground
        which = (which + 1) % 3
        knob.set(value=values[which])
        print("The knob sets", NAMES[which])
        time.sleep_ms(20)              # until the contact has come to rest
        while not button.value():
            time.sleep_ms(10)
        time.sleep_ms(20)
    time.sleep_ms(5)
)PY";
    d.put(Is::Encoder, "EN1", -10, 9, 4), d.put(Is::Ring, "U1", 43, 14, 0, {{"size", 3}});
    d.put(Is::Diode, "D1", 24, 4, 0, {}, "1N4007"), d.put(Is::Electrolytic, "C1", 28, 6, 1, {{"farads", 470e-6}}), d.put(Is::Resistor, "R1", 26, 20, 0, {{"ohms", 330.0}});
    d.wire("EN1.CLK PICO1.GP2"), d.wire("EN1.DT PICO1.GP3"), d.wire("EN1.SW PICO1.GP4"), d.wire("EN1.GND 2,11");
    d.label("3V3", -4, 10), d.label("3V3", 18, 8);
    d.wire("PICO1.VBUS D1.A"), d.wire("D1.K C1.+"), d.wire("C1.+ 33,4 33,8 U1.VCC"), d.wire("U1.GND 28,10 C1.-"), d.ground(28, 10);
    d.wire("PICO1.GP18 R1.1"), d.wire("R1.2 U1.DIN"), d.wire("18,16 20,16"), d.ground(20, 16);
    d.probe("CLK", 0, 7), d.probe("DT", -2, 8);
    d.set("window", 1.0), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

// ---- A joystick -----------------------------------------------------------------------------------------------------------------------
Sheet stick() {
    Draft d("Arduino: a joystick turns a head", "Under the stick are two potentiometers, one for each direction: in the middle both give half of their supply. Two servos turn a head, one sideways and one up and down. The stick "
                                                "does not say where to but how fast, so the head stays where it is when the stick springs back.\n"
                                                "Try: drag the stick with the mouse. The small button below it presses it down: that brings both servos back to the middle. The servos have a supply of their own; a pin could not feed them.");
    d.put(Is::Nano, "NANO1", 10, 11).text = R"INO(// The stick says how fast the head turns; pressed, it brings it back to the middle.
#include <Servo.h>

Servo sideways, upwards;
float across = 90, up = 90;            // degrees: where the two are now

float pushed(int pin) {                // -1 to 1
  float x = (analogRead(pin) - 512) / 512.0;
  return fabs(x) < 0.05 ? 0 : x;       // no stick springs back to exactly the middle
}

void setup() {
  pinMode(A2, INPUT_PULLUP);           // the stick's button leads to ground
  sideways.attach(10);
  upwards.attach(9);
}

void loop() {
  if (digitalRead(A2) == LOW) across = up = 90;
  across = constrain(across + 3 * pushed(A0), 0, 180);  // 50 times a second: 150 degrees a second at most
  up = constrain(up + 3 * pushed(A1), 0, 180);
  sideways.write(across);
  upwards.write(up);
  delay(20);
}
)INO";
    d.put(Is::Joystick, "JS1", -14, 7, 4), d.put(Is::Servo, "SV1", 31, 3), d.put(Is::Servo, "SV2", 31, 11), d.put(Is::Supply, "V1", 25, 16, 0, {{"volts", 5}, {"amps", 3}});
    d.wire("JS1.VRx NANO1.A0"), d.wire("JS1.VRy NANO1.A1"), d.wire("JS1.SW NANO1.A2"), d.label("5V", -8, 6), d.wire("JS1.GND -4,5"), d.ground(-4, 5);
    d.label("5V", 2, 15, true), d.wire("NANO1.GND 1,17"), d.ground(1, 17);
    d.wire("NANO1.D10~ 22,6 22,2 SV1.signal"), d.wire("NANO1.D9~ 22,7 22,10 SV2.signal"), d.wire("V1.+ 25,11 SV2.+"), d.wire("25,11 25,3 SV1.+");
    d.wire("SV1.- 27,4"), d.ground(27, 4), d.wire("SV2.- 27,12"), d.ground(27, 12), d.ground(25, 18);
    d.probe("VRx", 0, 7), d.probe("VRy", -2, 8);
    d.set("window", 5.0), d.set("speed", 1.0);
    return d.done();
}

// ---- A motion sensor -----------------------------------------------------------------------------------------------------------------
constexpr const char* kVisitor = "b22 -300,470 -300,-440 300,-440 300,470\n"  // a door, and somebody in it
                                 "k34 0,-330 45,-318 78,-285 90,-240 78,-195 45,-162 0,-150 -45,-162 -78,-195 -90,-240 -78,-285 -45,-318 0,-330\n"
                                 "k40 0,-150 0,120\nk40 -170,40 -90,-20 0,-80 100,-30 150,60\nk40 -130,430 -80,280 0,120 90,270 100,430";

Sheet watch() {
    Draft d("Raspberry Pi: who was there?", "The sensor sees warmth that moves, up to seven metres away. Its output goes to 3.3 V and stays there for three seconds, which is all the program needs: it switches a light on, takes a "
                                            "picture, writes the time into it and keeps it.\n"
                                            "Try: hold the mouse on the sensor's white dome. Click the Raspberry Pi: the picture is in its window, and the files are among its files. Draw somebody else on the camera's sheet.");
    d.put(Is::Pi4, "PI1", 10, 12, 4).text = R"PY(# Nobody there: it waits. Somebody moves: it takes a picture.
import time
import cv2
from gpiozero import LED, MotionSensor
from picamera2 import Picamera2

camera = Picamera2()
camera.configure(camera.create_still_configuration({"size": (640, 480), "format": "RGB888"}))
camera.start()
sensor, light = MotionSensor(4), LED(17)
count = 0
print("Ready")

while True:
    sensor.wait_for_motion()
    light.on()
    count += 1
    picture = camera.capture_array()
    when = time.strftime("%H:%M:%S")
    cv2.putText(picture, when, (12, 465), cv2.FONT_HERSHEY_SIMPLEX, 1.0, (40, 40, 200), 2)
    cv2.imwrite(f"visitor{count}.jpg", picture)
    cv2.imshow("The last visitor", picture)
    cv2.waitKey(1)
    print(when, f"visitor{count}.jpg")
    sensor.wait_for_no_motion()
    light.off()
)PY";
    d.put(Is::Pir, "PIR1", 33, 5), d.put(Is::Resistor, "R1", 25, 11, 0, {{"ohms", 220.0}}), d.put(Is::Led, "D1", 32, 11, 0, {{"colour", 1}});
    d.put(Is::Camera, "CAM1", 34, 29).text = kVisitor;
    d.wire("PI1.GPIO4 PIR1.OUT"), d.wire("18,6 25,6 25,7 PIR1.GND"), d.ground(25, 7), d.label("5V", 29, 3, true), d.label("5V", 2, 2, true);
    d.wire("PI1.GPIO17 21,7 21,11 R1.1"), d.wire("R1.2 D1.A"), d.wire("D1.K 36,11"), d.ground(36, 11);
    d.wire("PI1.CAM 10,25 21,25 21,16 34,16 CAM1.CSI");
    d.probe("OUT", 21, 5);
    d.set("window", 10.0), d.set("speed", 1.0);
    return d.done();
}

// ---- Stepper motors --------------------------------------------------------------------------------------------------------------------
Sheet steps() {
    Draft d("Arduino: it counts its steps", "A small stepper motor goes where the knob points. Nothing tells the program where the shaft is; it only counts its steps, 2038 for a turn. The driver's four lights show which windings "
                                            "have current: 80 mA each, from a supply of their own.\n"
                                            "Try: turn the knob with Shift and the wheel. The scope shows how the four windings take turns. Click the motor and load its shaft with 60 mN m, in the panel at the right: it can no "
                                            "longer turn that and loses its steps, and from then on it points to the wrong place.");
    d.put(Is::Uno, "UNO1", 10, 12).text = R"INO(// The motor's pointer goes where the knob points.
#include <Stepper.h>

const int TURN = 2038;                    // steps: 32 of the rotor, behind a gear of 63.7 : 1
Stepper motor(TURN, 11, 9, 10, 8);        // IN1, IN3, IN2, IN4: windings that lie opposite stand side by side
int place = 0;

void setup() {
  motor.setSpeed(10);                     // turns a minute: a step every 3 ms
}

void loop() {
  int wanted = map(analogRead(A0), 0, 1023, 0, TURN * 3L / 4);
  if (abs(wanted - place) > 3) {          // a reading is never quite still
    int way = wanted > place ? 1 : -1;
    motor.step(way);
    place += way;
  } else {                                // there: without a current it stays cool, and the gear holds it
    delay(20);                            // (once it has swung to rest: before that it could slip)
    for (int pin = 8; pin <= 11; pin++) digitalWrite(pin, LOW);
  }
}
)INO";
    d.put(Is::Pot, "RV1", -4, 14, 5, {{"turn", 60}}), d.put(Is::Uln2003, "U1", 32, 11), d.put(Is::GearStepper, "M1", 50, 11), d.put(Is::Supply, "V1", 24, 18, 0, {{"volts", 5}, {"amps", 1}});
    d.wire("UNO1.5V -4,9 RV1.2"), d.wire("RV1.wiper UNO1.A0"), d.ground(-4, 16), d.wire("UNO1.GND 1,10"), d.ground(1, 10);
    d.wire("UNO1.~11 U1.IN1"), d.wire("UNO1.~10 U1.IN2"), d.wire("UNO1.~9 U1.IN3"), d.wire("UNO1.8 U1.IN4");
    d.wire("V1.+ 24,14 U1.VCC"), d.wire("U1.GND 22,13 22,20 V1.-"), d.ground(24, 20);
    d.wire("U1.OUT1 M1.blue"), d.wire("U1.OUT2 M1.pink"), d.wire("U1.OUT3 M1.yellow"), d.wire("U1.OUT4 M1.orange"), d.wire("U1.COM M1.red");
    d.probe("IN1", 20, 8), d.probe("IN2", 21, 9), d.probe("IN3", 22, 10), d.probe("IN4", 23, 11);
    d.set("window", 0.05), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

Sheet axis() {
    Draft d("ESP32: a machine's axis", "A motor as in a 3D printer. The driver holds the current in its two windings, whatever the supply gives, and divides each step into eight: so the current goes up and down almost like a sine, and "
                                       "the motor runs smoothly. The program speeds up, runs and slows down so that it can follow.\n"
                                       "Try: click the motor and load its shaft with 200 mN m, in the panel at the right. With 1 A it cannot turn that; it loses its steps, the panel counts them, and from then on it stands in the wrong "
                                       "place. A limit of 1.5 A at U1 is enough. Or take away the wire that leads to MS2: then each step is a half one, and the same program goes four times as far and as fast.");
    d.put(Is::Esp32, "ESP1", 10, 10, 0, {{"language", 1}}).text = R"INO(// It goes to and fro, and stands exactly where it should each time.
#include <AccelStepper.h>

const long TURN = 200 * 8;                        // steps: 200 a turn, and each in eight parts
AccelStepper axis(AccelStepper::DRIVER, 19, 18);  // the pins of STEP and DIR

void go(float turns) {
  unsigned long began = millis();
  axis.runToNewPosition(turns * TURN);            // comes back when it is there
  Serial.printf("%5.2f turns, after %lu ms\n", 1.0 * axis.currentPosition() / TURN, millis() - began);
  delay(300);
}

void setup() {
  Serial.begin(115200);
  axis.setMaxSpeed(1.0 * TURN);                   // steps a second: one turn
  axis.setAcceleration(4.0 * TURN);               // which it reaches after a quarter of a second
}

void loop() {
  go(1);
  go(0.5);
  go(-0.25);
  go(0);
}
)INO";
    d.put(Is::A4988, "U1", 34, 9), d.put(Is::Stepper, "M1", 52, 9, 0, {{"flywheel", 50}}).trace = kTraceAmps;
    d.put(Is::Electrolytic, "C1", 44, 0, 1, {{"farads", 100e-6}, {"volts", 35.0}, {"start", 12.0}}), d.put(Is::Supply, "V1", 50, 0, 0, {{"volts", 12}, {"amps", 2}});
    d.wire("ESP1.D19 23,8 23,11 U1.STEP"), d.wire("ESP1.D18 22,9 22,12 U1.DIR"), d.wire("U1.MS1 26,6 26,7 U1.MS2"), d.label("3V3", 26, 6, true), d.wire("U1.RESET 27,9 27,10 U1.SLEEP");
    d.wire("U1.VMOT 40,-2 C1.+"), d.wire("C1.+ V1.+"), d.wire("U1.GND 42,6 42,2 C1.-"), d.wire("C1.- V1.-"), d.ground(50, 2);
    d.wire("U1.2B M1.B-"), d.wire("U1.2A M1.B+"), d.wire("U1.1A M1.A+"), d.wire("U1.1B M1.A-"), d.label("3V3", 40, 11), d.wire("40,12 41,12"), d.ground(41, 12);
    d.label("3V3", 18, 17), d.wire("18,16 22,16"), d.ground(22, 16);
    d.set("window", 0.5), d.set("speed", 1.0);
    return d.done();
}

}  // namespace

const std::vector<Example>& controlExamples() {
    static const std::vector<Example> all = {
        {"lock", "Keys, knobs, stepper motors", "Arduino: a lock with a code", "Sixteen keys, a display, a servo for the bolt", lock},
        {"knob", "Keys, knobs, stepper motors", "Pico: a knob without an end", "Two contacts that take turns, and 24 lights", knob},
        {"stick", "Keys, knobs, stepper motors", "Arduino: a joystick turns a head", "Two potentiometers and two servos", stick},
        {"watch", "Keys, knobs, stepper motors", "Raspberry Pi: who was there?", "A motion sensor lets it take a picture", watch},
        {"steps", "Keys, knobs, stepper motors", "Arduino: it counts its steps", "A small stepper motor goes where a knob points", steps},
        {"axis", "Keys, knobs, stepper motors", "ESP32: a machine's axis", "A NEMA 17, in eighths of a step", axis},
    };
    return all;
}

}  // namespace ckt
