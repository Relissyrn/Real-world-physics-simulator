// =============================================================================
//  circuit/examples_letters.cpp  -  ready circuits with a text display at sixteen pins
// =============================================================================
#include "examples.hpp"

namespace ckt {

namespace {

// ---- Arduino's own first lesson ----------------------------------------------------------------------------------------------------
Sheet hello() {
    Draft d("Arduino: hello, world!", "Six wires are enough for a display with 32 letters. Each letter comes in two halves over D4 to D7, and each time E goes down the display takes one. RS tells letters from commands. "
                                      "RW is at ground, because nobody reads from it.\n"
                                      "Try: turn RV1 (Shift and the wheel over it). It sets what lies between VDD and V0: with less than 4.5 V the letters get pale, with more all the other dots show, too. Take the ground away from "
                                      "RW, and look what the hints say. Arduino's own examples for LiquidCrystal run here as they are.");
    d.put(Is::Uno, "UNO1", 32, 10, 4).text = R"INO(// The wires are those of Arduino's own lessons.
#include <LiquidCrystal.h>

LiquidCrystal lcd(12, 11, 5, 4, 3, 2);  // RS, E, and D4 to D7

void setup() {
  lcd.begin(16, 2);                     // so many letters in a line, and so many lines
  lcd.print("hello, world!");
}

void loop() {
  lcd.setCursor(0, 1);                  // the first place of the second line
  lcd.print(millis() / 1000);
  lcd.print(" seconds");
  delay(100);
}
)INO";
    d.put(Is::Lcd16, "LCD1", 10, 25), d.put(Is::Pot, "RV1", -4, 11, 5, {{"ohms", 1e4}, {"turn", 6}}), d.put(Is::Resistor, "R1", 20, 17, 0, {{"ohms", 220}});
    d.wire("UNO1.12 5,5 LCD1.RS"), d.wire("UNO1.~11 7,6 LCD1.E"), d.wire("UNO1.~5 12,13 LCD1.D4"), d.wire("UNO1.4 13,14 LCD1.D5"), d.wire("UNO1.~3 14,15 LCD1.D6"), d.wire("UNO1.2 15,16 LCD1.D7");
    d.wire("RV1.wiper 4,11 LCD1.V0"), d.label("5V", -4, 9, true), d.ground(-4, 13), d.wire("LCD1.VDD 3,16 0,16"), d.label("5V", 0, 16, true), d.wire("LCD1.VSS -3,18"), d.ground(-3, 18), d.put(Is::Ground, "", 6, 18, 2);
    d.wire("LCD1.A 16,17 R1.1"), d.label("5V", 22, 17), d.wire("LCD1.K 23,18"), d.ground(23, 18);
    d.label("5V", 40, 7), d.wire("UNO1.GND 42,8"), d.ground(42, 8);
    d.probe("V0", 0, 11);
    d.set("window", 2.0), d.set("speed", 1.0);
    return d.done();
}

// ---- What somebody types --------------------------------------------------------------------------------------------------------------
Sheet typed() {
    Draft d("Raspberry Pi: type a line", "A Raspberry Pi has 3.3 V at its pins, the display 5 V. That works: its pins take everything above 2.2 V for high, and with RW at ground it never answers, for its 5 V would destroy "
                                           "the computer. Its light needs more than a pin gives: a transistor switches it, 100 times a second, and the share of the time sets how bright it is.\n"
                                           "Try: type something into the console of the computer, and press Enter. It runs along the second line. The pause between two steps is in the program: below 0.1 s the glass cannot follow.");
    d.put(Is::Pi4, "PI1", 40, 12, 4).text = R"PY(# What is typed into the console runs along the display.
from gpiozero import PWMLED
from RPi import GPIO
from RPLCD.gpio import CharLCD
from time import sleep

lcd = CharLCD(numbering_mode=GPIO.BCM, pin_rs=18, pin_e=23, pins_data=[24, 25, 8, 7], cols=16, rows=2)
light = PWMLED(12)
lcd.write_string("Type something!")

while True:
    light.value = 0.2                      # enough while it waits
    words = input("What shall it say? ")
    light.value = 1
    long = " " * 16 + words + " " * 16
    for k in range(len(long) - 15):        # what the line shows begins one letter later each time
        lcd.cursor_pos = (1, 0)
        lcd.write_string(long[k:k + 16])
        sleep(0.2)
)PY";
    d.put(Is::Lcd16, "LCD1", 8, 23), d.put(Is::Pot, "RV1", -6, 9, 5, {{"ohms", 1e4}, {"turn", 6}}), d.put(Is::Npn, "Q1", 22, 18, 4), d.put(Is::Resistor, "R1", 28, 17, 0, {{"ohms", 1000}});
    d.wire("PI1.GPIO18 3,7 LCD1.RS"), d.wire("PI1.GPIO23 5,9 LCD1.E"), d.wire("PI1.GPIO24 10,10 LCD1.D4"), d.wire("PI1.GPIO25 11,12 LCD1.D5"), d.wire("PI1.GPIO8 12,13 LCD1.D6"), d.wire("PI1.GPIO7 13,14 LCD1.D7");
    d.wire("RV1.wiper 2,9 LCD1.V0"), d.label("5V", -6, 7, true), d.ground(-6, 11), d.wire("LCD1.VDD 1,14 -2,14"), d.label("5V", -2, 14, true), d.wire("LCD1.VSS -5,16"), d.ground(-5, 16), d.put(Is::Ground, "", 4, 16, 2);
    d.wire("LCD1.A 14,15 17,15"), d.label("5V", 17, 15), d.wire("LCD1.K Q1.C"), d.ground(21, 20), d.wire("PI1.GPIO12 R1.2"), d.wire("R1.1 24,17 Q1.B");
    d.label("5V", 32, 2, true), d.wire("PI1.GND 30,4"), d.ground(30, 4);
    d.probe("light", 31, 17);
    d.set("window", 0.05), d.set("speed", 1.0);
    return d.done();
}

// ---- A game with characters of its own ------------------------------------------------------------------------------------------------
Sheet jump() {
    Draft d("Pico: a game on two lines", "A program can draw eight characters of its own for the display, five dots wide and eight high: here a runner and a cactus. The glass needs 0.15 s until a dot has changed: "
                                         "that is why the picture smears as soon as it gets fast.\n"
                                         "Try: hold S1 down with the mouse when a cactus is two or three places away from the runner. With each one that he jumps over it gets a little faster. At 0 \xC2\xB0""C (Air, below) the glass is much slower.");
    d.put(Is::Pico, "PICO1", 36, 12).text = R"PY(# Press the button, and the runner jumps.
from machine import Pin
from random import randint
from time import sleep_ms
from gpio_lcd import GpioLcd

lcd = GpioLcd(rs_pin=Pin(2), enable_pin=Pin(3), d4_pin=Pin(4), d5_pin=Pin(5), d6_pin=Pin(6), d7_pin=Pin(7),
              num_lines=2, num_columns=16)
button = Pin(15, Pin.IN, Pin.PULL_UP)          # it leads to ground

# Characters of its own: eight rows of five dots each
DRAWN = (0x0e, 0x0e, 0x04, 0x0f, 0x14, 0x04, 0x0a, 0x11), \
        (0x0e, 0x0e, 0x04, 0x0e, 0x15, 0x04, 0x06, 0x04), \
        (0x0e, 0x0e, 0x15, 0x0e, 0x04, 0x04, 0x1b, 0x00), \
        (0x04, 0x05, 0x15, 0x15, 0x17, 0x1c, 0x04, 0x04)
for k, rows in enumerate(DRAWN):
    lcd.custom_char(k, bytes(rows))
STEP, STRIDE, JUMP, CACTUS = (chr(k) for k in range(4))
PLACE = 2                                      # where he runs; the ground moves

def show(up, points, ground, runner):
    upper, lower = list("%16d" % points), ground[:]
    (upper if up else lower)[PLACE] = JUMP if up else runner
    lcd.move_to(0, 0)
    lcd.putstr("".join(upper))
    lcd.putstr("".join(lower))

def play():
    ground, next_one = [" "] * 16, 12          # steps until a cactus comes
    up = points = 0                            # up: so many steps he is still in the air
    runner = STEP
    while True:
        next_one -= 1
        ground = ground[1:] + [" " if next_one else CACTUS]
        if not next_one:
            next_one = randint(6, 11)
        if ground[PLACE] == CACTUS:
            if not up:
                return points
            points += 1
        runner = STRIDE if runner == STEP else STEP
        show(up, points, ground, runner)
        up = max(0, up - 1)
        for k in range(max(6, 22 - points)):   # so many hundredths of a second it looks at the button
            sleep_ms(10)
            if not button.value() and not up:
                up = 3

while True:
    points = play()
    lcd.move_to(0, 0)
    lcd.putstr("%-16s" % ("He fell! " + str(points) + (" cactus" if points == 1 else " cacti")))
    lcd.putstr("S1: once more   ")
    while button.value():
        sleep_ms(10)
    while not button.value():
        sleep_ms(10)
)PY";
    d.put(Is::Lcd16, "LCD1", 8, 21), d.put(Is::Pot, "RV1", -6, 7, 5, {{"ohms", 1e4}, {"turn", 6}}), d.put(Is::Resistor, "R1", 18, 13, 0, {{"ohms", 220}}), d.put(Is::Button, "S1", 24, 21, 2);
    d.wire("PICO1.GP2 3,5 LCD1.RS"), d.wire("PICO1.GP3 5,6 LCD1.E"), d.wire("PICO1.GP4 10,7 LCD1.D4"), d.wire("PICO1.GP5 11,8 LCD1.D5"), d.wire("PICO1.GP6 12,10 LCD1.D6"), d.wire("PICO1.GP7 13,11 LCD1.D7");
    d.wire("RV1.wiper 2,7 LCD1.V0"), d.label("5V", -6, 5, true), d.ground(-6, 9), d.wire("LCD1.VDD 1,12 -2,12"), d.label("5V", -2, 12, true), d.wire("LCD1.VSS -5,14"), d.ground(-5, 14), d.put(Is::Ground, "", 4, 14, 2);
    d.wire("LCD1.A 14,13 R1.1"), d.label("5V", 20, 13), d.wire("LCD1.K 21,14"), d.ground(21, 14);
    d.wire("PICO1.GP15 S1.1"), d.ground(22, 21), d.label("5V", 44, 2), d.wire("44,4 46,4"), d.ground(46, 4);
    d.probe("button", 27, 21);
    d.set("window", 5.0), d.set("speed", 1.0);
    return d.done();
}

}  // namespace

const std::vector<Example>& letterExamples() {
    static const std::vector<Example> all = {
        {"hello", "Letters on sixteen pins", "Arduino: hello, world!", "A text display, and a knob for its contrast", hello},
        {"typed", "Letters on sixteen pins", "Raspberry Pi: type a line", "It runs along the display; its light is dimmed", typed},
        {"jump", "Letters on sixteen pins", "Pico: a game on two lines", "Its runner and cacti are drawn dot by dot", jump},
    };
    return all;
}

}  // namespace ckt
