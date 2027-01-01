// =============================================================================
//  circuit/examples_light.cpp  -  ready circuits with an RGB LED: by hand, with an Arduino, with a Raspberry Pi
// =============================================================================
#include "examples.hpp"

namespace ckt {

namespace {

// ---- By hand ---------------------------------------------------------------------------------------------------------------------------
Sheet mixer() {
    Draft d("Three knobs mix any colour", "Three LEDs in one housing, red, green and blue, with one leg in common. Each knob divides the 5 V and so decides how much current its colour gets. Light adds up in the eye: red and "
                                          "green make yellow, green and blue make turquoise.\n"
                                          "Try: turn the knobs (hold Shift and turn the wheel over them). Red begins to shine at 1.6 V, green and blue only at 2.2 V. Turn all three right up: that is a bluish white, for 18 mA of blue are "
                                          "too much. Turn its knob back to 90 %, and it is white.");
    const int         y[3]    = {3, 10, 17};
    const double      turn[3] = {100.0, 88.0, 0.0}, ohms[3] = {160.0, 100.0, 100.0};
    const char* const knob[3] = {"RV1", "RV2", "RV3"}, *const r[3] = {"R1", "R2", "R3"};
    for (int k : {2, 0, 1}) {  // (blue first: the scope's colours are blue, orange and green)
        d.put(Is::Pot, knob[k], 2, y[k], 5, {{"ohms", 1000.0}, {"turn", turn[k]}, {"watts", 0.5}}), d.ground(2, y[k] + 2);
        d.put(Is::Resistor, r[k], 9, y[k], 0, {{"ohms", ohms[k]}}).trace = kTraceAmps;
        d.wire(std::string(knob[k]) + ".wiper " + r[k] + ".1");
    }
    d.put(Is::Supply, "V1", -8, 10, 0, {{"volts", 5}, {"amps", 1}}), d.ground(-8, 12);
    d.put(Is::Rgb, "D1", 22, 10);
    d.wire("V1.+ RV2.2"), d.wire("-4,8 -4,1 RV1.2"), d.wire("-4,8 -4,15 RV3.2");
    d.wire("R1.2 15,3 15,8 D1.R"), d.wire("R2.2 D1.G"), d.wire("R3.2 15,17 15,12 D1.B"), d.wire("D1.COM 27,10 27,12"), d.ground(27, 12);
    d.set("window", 5.0), d.set("speed", 1.0);
    return d.done();
}

// ---- An Arduino ------------------------------------------------------------------------------------------------------------------------
Sheet rainbow() {
    Draft d("Arduino: a rainbow from one LED", "Three pins send pulses, 490 a second: the longer they are, the brighter their colour. The resistors are chosen so that all three together are white: blue needs less than half of "
                                               "the current that red and green get.\n"
                                               "Try: turn the knob to the left, and the rainbow goes slower; quite on the left it stands still. The scope shows the pulses change with the colour. Exchange R3 for 220 \xCE\xA9, write "
                                               "show(1, 1, 1) into loop(), and white turns bluish.");
    d.put(Is::Uno, "UNO1", 10, 12).text = R"INO(// Round the circle of colours: red, yellow, green, turquoise, blue, magenta, and red again.
const int RED = 11, GREEN = 10, BLUE = 9;      // three pins that can send pulses

void show(float red, float green, float blue) {  // each from 0 to 1
  analogWrite(RED, 255 * red * red);           // a quarter of the light looks half as bright
  analogWrite(GREEN, 255 * green * green);
  analogWrite(BLUE, 255 * blue * blue);
}

// How much of a colour there is at this place of the circle; once round it is 1 further.
float part(float place) {
  place -= floor(place);
  return constrain(abs(6 * place - 3) - 1, 0, 1);
}

void setup() {
  pinMode(RED, OUTPUT);
  pinMode(GREEN, OUTPUT);
  pinMode(BLUE, OUTPUT);
}

void loop() {
  static float place = 0;
  show(part(place), part(place + 2 / 3.0), part(place + 1 / 3.0));
  place += analogRead(A0) / 1023.0 / 100;      // 50 times a second: once round in 2 seconds at most
  if (place >= 1) place -= 1;
  delay(20);
}
)INO";
    d.put(Is::Pot, "RV1", -4, 14, 5, {{"turn", 40}}), d.ground(-4, 16), d.wire("UNO1.5V -4,9 RV1.2"), d.wire("RV1.wiper UNO1.A0"), d.wire("UNO1.GND 1,10"), d.ground(1, 10);
    d.put(Is::Resistor, "R1", 26, 4, 0, {{"ohms", 330}}), d.put(Is::Resistor, "R2", 26, 9, 0, {{"ohms", 220}}), d.put(Is::Resistor, "R3", 26, 14, 0, {{"ohms", 560}});
    d.put(Is::Rgb, "D1", 36, 9);
    d.wire("UNO1.~11 21,8 21,4 R1.1"), d.wire("UNO1.~10 R2.1"), d.wire("UNO1.~9 21,10 21,14 R3.1");
    d.wire("R1.2 30,4 30,7 D1.R"), d.wire("R2.2 D1.G"), d.wire("R3.2 30,14 30,11 D1.B"), d.wire("D1.COM 41,9 41,11"), d.ground(41, 11);
    d.probe("blue", 22, 14), d.probe("red", 22, 4), d.probe("green", 22, 9);  // (in the order of the scope's colours)
    d.set("window", 0.04), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

// ---- A Raspberry Pi --------------------------------------------------------------------------------------------------------------------
Sheet picker() {
    Draft d("Raspberry Pi: it picks a colour", "Here the common leg is the anode: it hangs on 3.3 V, and a pin lights its colour by going to ground, hence active_high=False. Green and blue take nearly 3 V of them, so their resistors "
                                               "are small. gpiozero sends the pulses, and colorzero knows what hue, saturation and brightness are.\n"
                                               "Try: drag the knob round with the mouse: two turns lead through all colours. Press its middle: now it sets how strong the colour is, and then how bright. The computer writes the "
                                               "colour down as web pages do.");
    d.put(Is::Pi4, "PI1", 10, 12).text = R"PY(# Turn the knob to pick a colour; press it, and it sets something else.
from signal import pause
from colorzero import Color
from gpiozero import RGBLED, Button, RotaryEncoder

led = RGBLED(red=18, green=23, blue=24, active_high=False)   # its common leg is at 3.3 V
knob = RotaryEncoder(17, 27, max_steps=0)                    # it may turn on and on
button = Button(22, bounce_time=0.05)                        # its contact bounces

names = ["hue", "saturation", "brightness"]
values = [0.0, 1.0, 1.0]                                     # each from 0 to 1
which = 0

def show():
    h, s, v = values
    led.color = Color(h=h, s=s, v=v)
    print(names[which], round(values[which], 3), led.color.html)

def turned():
    x = values[which] + knob.steps / 40                      # two turns lead once round the circle
    knob.steps = 0
    values[which] = x % 1 if which == 0 else min(max(x, 0), 1)
    show()

def pressed():
    global which
    which = (which + 1) % 3
    print("The knob sets the", names[which])

knob.when_rotated = turned
button.when_pressed = pressed
show()
pause()
)PY";
    d.put(Is::Encoder, "EN1", -10, 9, 4);
    d.put(Is::Resistor, "R1", 26, 4, 0, {{"ohms", 330}}), d.put(Is::Resistor, "R2", 26, 9, 0, {{"ohms", 56}}), d.put(Is::Resistor, "R3", 26, 14, 0, {{"ohms", 270}});
    d.put(Is::Rgb, "D1", 36, 9, 0, {}, "Milky, common anode");
    d.wire("EN1.CLK PI1.GPIO17"), d.wire("EN1.DT PI1.GPIO27"), d.wire("EN1.SW PI1.GPIO22"), d.wire("EN1.+ 2,10"), d.label("3V3", 2, 2, true);
    d.wire("EN1.GND -4,14 2,14"), d.ground(-4, 14);
    d.wire("PI1.GPIO18 21,7 21,4 R1.1"), d.wire("PI1.GPIO23 R2.1"), d.wire("PI1.GPIO24 21,10 21,14 R3.1");
    d.wire("R1.2 30,4 30,7 D1.R"), d.wire("R2.2 D1.G"), d.wire("R3.2 30,14 30,11 D1.B"), d.label("3V3", 39, 9);
    d.probe("blue", 22, 14), d.probe("red", 22, 4), d.probe("green", 22, 9);
    d.set("window", 0.05), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

}  // namespace

const std::vector<Example>& lightExamples() {
    static const std::vector<Example> all = {
        {"mixer", "Any colour from one LED", "Three knobs mix any colour", "Red, green and blue in one housing, by hand", mixer},
        {"rainbow", "Any colour from one LED", "Arduino: a rainbow from one LED", "Pulses that the eye takes for brightness", rainbow},
        {"picker", "Any colour from one LED", "Raspberry Pi: it picks a colour", "A knob without an end, and a common anode", picker},
    };
    return all;
}

}  // namespace ckt
