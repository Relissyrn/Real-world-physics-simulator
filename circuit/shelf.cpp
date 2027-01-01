// =============================================================================
//  circuit/shelf.cpp  -  the displays, sensors and other modules in the catalogue
// =============================================================================
#include "modules.hpp"

#include <algorithm>

namespace ckt {

namespace {

constexpr const char* kPerSecond = "\xC2\xB0/s";

Field pullUps(double ohms) {
    return {"pull", "Pull-ups on its board", kOhm, 0.0, 1e6, ohms, sLogZero, false, "From SDA and SCL to its supply. Those of several boards on one bus are side by side. None: then the bus needs others, such as a computer's own weak ones."};
}
Field pullUp(double ohms, const char* about) { return {"pull", "Pull-up on its board", kOhm, 0.0, 1e6, ohms, sLogZero, false, about}; }
Field colour(const char* choices) { return {"colour", "Colour", "", 0.0, 3.0, 0.0, sChoice, true, "Of its light.", choices}; }
Field address(const char* choices, double start = 0.0) { return {"address", "Address", "", 0.0, 7.0, start, sChoice, false, "Under which it answers on the bus: set by a jumper on its board.", choices}; }

// Pins one below the other: at x, from y on, 'step' apart.
void column(std::vector<Pin>& pins, std::initializer_list<const char*> names, int x, int y, int step) {
    for (const char* n : names) pins.push_back({n, x, y}), y += step;
}

// What hands work, what notices people, and what goes step by step.
void controlKinds(std::vector<Kind>& k) {
    const Field bounce = {"bounce", "Bounce", "s", 0.0, 0.02, 2e-3, sLogZero, false, "For so long a contact opens and closes again each time it is worked. Libraries wait until that is over."};
    k.push_back({Is::Keypad, "keypad", "Keypad", "keys in 4 rows and 4 columns", "KP", gModule,
                 {{"R1", -4, 6}, {"R2", -3, 6}, {"R3", -2, 6}, {"R4", -1, 6}, {"C1", 1, 6}, {"C2", 2, 6}, {"C3", 3, 6}, {"C4", 4, 6}}, -5.3f, -5.6f, 5.3f, 5.0f,
                 {{"kind", "Keys", "", 0.0, 1.0, 0.0, sChoice, true, "The narrow one has no A to D, and nothing at C4.", "4 x 4|4 x 3"},
                  {"held", "Held down", "", 0.0, 16.0, 0.0, sChoice, true, "A key that stays down, beside the one that the mouse holds: to try two at once.", "None|1|2|3|A|4|5|6|B|7|8|9|C|*|0|#|D"},
                  {"ohms", "Contact resistance", kOhm, 1.0, 1000.0, 100.0, sLog, false, "Of a key that is pressed, for its contact is carbon on a foil. A maker says less than 100 \xCE\xA9."}, bounce}, {},
                 "Nothing but contacts: a key joins its row with its column. A program finds it by pulling one column after the other low and looking which row follows; the rows need pull-ups, such as those inside the pins. "
                 "Hold a key with the mouse. Libraries: Keypad.h (Arduino), pad4pi or adafruit_matrixkeypad (Raspberry Pi)."});
    k.push_back({Is::Encoder, "encoder", "Rotary encoder", "KY-040: turns without end, and clicks", "EN", gModule, {{"CLK", -6, -2}, {"DT", -6, -1}, {"SW", -6, 0}, {"+", -6, 1}, {"GND", -6, 2}}, -5.0f, -3.6f, 4.4f, 3.6f,
                 {{"turned", "Turned by", "clicks", -1000.0, 1000.0, 0.0, sWhole, true, "20 clicks are one turn; clockwise is up. Drag its knob round, or turn the wheel over it with Shift."},
                  {"pull", "Pull-ups on its board", kOhm, 0.0, 1e6, 1e4, sLogZero, false, "From + to CLK and to DT. SW has none."},
                  {"bounce", "Bounce", "s", 0.0, 5e-3, 5e-4, sLogZero, false, "For so long each contact flutters when it opens or closes."}}, {},
                 "Two contacts to ground that close one after the other: which one is first tells the way. Clockwise it is CLK. At each click both are open again, and high. Hold the middle of its knob to press SW, which needs the pull-up of the pin that it leads to. "
                 "Libraries: Encoder.h, RotaryEncoder.h, ESP32Encoder.h (Arduino), gpiozero.RotaryEncoder (Raspberry Pi), rotary_irq_esp and rotary_irq_rp2 (MicroPython)."});
    k.push_back({Is::Joystick, "joystick", "Joystick", "KY-023: two potentiometers and a button", "JS", gModule, {{"GND", -6, -2}, {"+5V", -6, -1}, {"VRx", -6, 0}, {"VRy", -6, 1}, {"SW", -6, 2}}, -5.0f, -3.8f, 4.6f, 3.8f,
                 {{"x", "To the right", "%", -100.0, 100.0, 0.0, sLinear, true, "Where it is held; 0 is its middle. Drag the stick with the mouse: let go, it springs back to here."},
                  {"y", "Up", "%", -100.0, 100.0, 0.0, sLinear, true, "VRy goes up when it goes up."},
                  {"centre", "Off its middle", "%", -10.0, 10.0, 1.5, sLinear, false, "No real one rests exactly in the middle. Programs leave out a small zone around it."},
                  {"ohms", "Potentiometers", kOhm, 1e3, 1e5, 1e4, sLog, false, "Each of the two, from +5V to GND."}, bounce}, {},
                 "At rest both outputs give about half of the voltage at +5V: join that pin to 3.3 V if the computer's pins take no more. The button of the stick joins SW to GND; it needs the pull-up of the pin that it leads to. "
                 "A Raspberry Pi has no analog inputs: it reads the stick through an A/D converter such as the MCP3008."});
    k.push_back({Is::Pir, "pir", "Motion sensor", "HC-SR501: notices people", "PIR", gModule, {{"VCC", -4, -2}, {"OUT", -4, 0}, {"GND", -4, 2}}, -3.0f, -3.2f, 4.2f, 3.2f,
                 {{"moves", "Before it", "", 0.0, 1.0, 0.0, sChoice, true, "Or hold the mouse on its dome: then somebody moves there.", "Nobody|Somebody moves"},
                  {"delay", "Stays high for", "s", 0.3, 300.0, 3.0, sLog, true, "One of the two little screws. The other one, how far it sees, makes no difference here."},
                  {"jumper", "Jumper", "", 0.0, 1.0, 1.0, sChoice, true, "With H each movement makes the pulse longer; with L it ends after its time, whatever happens.", "L: one pulse|H: prolonged"},
                  {"warm", "Gets used to the room", "s", 0.0, 60.0, 2.0, sLinear, false, "After it was switched on it sees nothing for a while. A real one takes up to a minute."}}, {},
                 "Feels the warmth of a body behind the lenses of its dome, but only if it moves. Then OUT goes to 3.3 V: that suits all boards. It needs 5 V or more itself. After each pulse it is blind for 2.5 s. "
                 "On a Raspberry Pi gpiozero.MotionSensor waits for it; elsewhere a program just reads the pin."});
    k.push_back({Is::Remote, "remote", "Remote control", "infrared, with keys to press", "RC", gModule, {}, -4.0f, -7.2f, 4.0f, 7.2f,
                 {{"kind", "Which one", "", 0.0, 5.0, 0.0, sChoice, true, "The first two come with many sets of parts; the others speak as those of televisions do.", "21 keys, NEC|17 keys, NEC|TV, Samsung|TV, Sony|TV, Philips RC5|TV, Philips RC6"},
                  {"address", "Address", "", 0.0, 255.0, 0.0, sWhole, true, "The device that it speaks to. 0: the usual one, which is 7 for Samsung, 1 for Sony, and 0 for the others."},
                  {"metres", "Distance", "m", 0.05, 50.0, 2.0, sLog, true, "From it to every infrared receiver of this circuit. It reaches 10 m in the dark and 4 m in daylight."},
                  {"held", "Held down", "", 0.0, 21.0, 0.0, sWhole, true, "A key that stays down without the mouse, counted from the top left. 0: none."}}, {},
                 "Hold one of its keys with the mouse. It is joined to nothing: its light reaches every infrared receiver. An LED in it flickers some 38,000 times a second, in flashes whose lengths and pauses say which device is meant and which key it was. "
                 "While the key stays down it says so about nine times a second."});
    k.push_back({Is::Infrared, "irreceiver", "Infrared receiver", "TSOP382, VS1838B: for remote controls", "IR", gModule, {{"OUT", -4, -2}, {"GND", -4, 0}, {"VCC", -4, 2}}, -3.0f, -3.2f, 3.4f, 3.2f,
                 {{"carrier", "Made for", "", 0.0, 5.0, 3.0, sChoice, true, "Light that flickers so many times a second. Philips 36 kHz, most others 38 kHz, Sony 40 kHz: one of 38 kHz hears them all, those not quite as far.", "30 kHz|33 kHz|36 kHz|38 kHz|40 kHz|56 kHz"},
                  {"metres", "Distance of LEDs", "m", 0.01, 50.0, 1.0, sLog, true, "From it to every infrared LED of this circuit. A remote control has a distance of its own."},
                  {"lux", "Daylight on it", "lx", 0.0, 1e5, 300.0, sLogZero, true, "The brighter it is, the stronger a signal has to be: a room has some hundred lx, a place in the sun 50,000."},
                  {"covered", "Before it", "", 0.0, 1.0, 0.0, sChoice, true, "Or hold the mouse on it: then a hand covers it.", "Nothing|A hand"}}, {},
                 "OUT is high, held up by 30 k\xCE\xA9, and goes low while infrared light flickers at its frequency: it tells each flash and each pause of a remote control, but not the flickering itself. It works with 2.5 to 5.5 V. "
                 "A light that shines without flickering, or that flickers without a pause, is a lamp for it, and ignored. Libraries: IRremote.h, IRremoteESP8266.h (Arduino), ir_rx (MicroPython), evdev (Raspberry Pi)."});
    k.push_back({Is::GearStepper, "28byj48", "Geared stepper", "28BYJ-48: small, 5 V, 2038 steps a turn", "M", gLoad, {{"blue", -6, -2}, {"pink", -6, -1}, {"yellow", -6, 0}, {"orange", -6, 1}, {"red", -6, 2}}, -4.6f, -3.7f, 3.7f, 3.7f,
                 {{"load", "Load torque", "mN m", 0.0, 200.0, 0.0, sLogZero, true, "What its shaft has to turn against. With Shift, the wheel over the motor loads it."},
                  {"volts", "Rated voltage", "V", 1.0, 24.0, 5.0, sLog, false, "The torque is given for it."},
                  {"ohms", "Resistance", kOhm, 5.0, 1000.0, 50.0, sLog, false, "Of each of its four windings, from the red wire to one of the others."},
                  {"henries", "Inductance", "H", 1e-3, 1.0, 0.03, sLog, false, "Of each winding. The two of a pair share their iron: when one is switched off, the other one feels it."},
                  {"torque", "Holding torque", "mN m", 5.0, 500.0, 90.0, sLog, false, "Of the shaft, with two windings on."},
                  {"gear", "Gear", ": 1", 1.0, 100.0, 63.68395, sLog, false, "31/10 x 26/9 x 22/11 x 32/9. It is sold as 64 : 1."}}, {},
                 "Its rotor makes 32 steps a turn, and a gear behind it 2038 for one turn of the shaft; programs often count 2048. Red goes to 5 V, a driver such as the ULN2003 board pulls the other four to ground in turn: blue, pink, yellow, orange turns it clockwise. "
                 "If the steps come too quickly or the load is too heavy, it loses some, hums and stands. Libraries: Stepper.h, AccelStepper.h (Arduino), RpiMotorLib (Raspberry Pi)."});
    k.push_back({Is::Uln2003, "uln2003", "Driver ULN2003", "board with 4 switches, for the 28BYJ-48", "U", gLoad,
                 {{"IN1", -6, -3}, {"IN2", -6, -2}, {"IN3", -6, -1}, {"IN4", -6, 0}, {"GND", -6, 2}, {"VCC", -6, 3}, {"OUT1", 6, -2}, {"OUT2", 6, -1}, {"OUT3", 6, 0}, {"OUT4", 6, 1}, {"COM", 6, 2}}, -5.0f, -4.0f, 5.0f, 4.0f,
                 {{"drop", "Voltage it keeps", "V", 0.1, 1.5, 0.75, sLinear, false, "Of each channel that is on: two transistors, one behind the other."},
                  {"ohms", "Resistance", kOhm, 0.1, 10.0, 1.2, sLog, false, "Of each channel, on top of that."}}, {},
                 "High at IN1 joins OUT1 to ground, and so on: a pin gives 1 mA, the motor gets its 80 mA from VCC. The four outputs and COM stand as the motor's plug does: join them straight across. "
                 "Lights show which channels are on, and diodes to COM catch the kick of a winding that is switched off. Each channel carries 0.5 A."});
    k.push_back({Is::Stepper, "stepper", "Stepper motor", "NEMA 17: two windings, 200 steps a turn", "M", gLoad, {{"B-", -6, -2}, {"B+", -6, -1}, {"A+", -6, 0}, {"A-", -6, 1}}, -4.4f, -4.4f, 4.4f, 4.4f,
                 {{"load", "Load torque", "mN m", 0.0, 2000.0, 0.0, sLogZero, true, "What its shaft has to turn against. With Shift, the wheel over the motor loads it."},
                  {"flywheel", "Load inertia", "g cm\xC2\xB2", 0.0, 1e4, 0.0, sLogZero, true, "Of what is fixed to its shaft: the more of it, the slower it has to start."},
                  {"amps", "Rated current", "A", 0.05, 5.0, 1.7, sLog, false, "Of each winding."},
                  {"torque", "Holding torque", "mN m", 10.0, 5000.0, 400.0, sLog, false, "With the rated current in both windings."},
                  {"ohms", "Resistance", kOhm, 0.1, 200.0, 1.5, sLog, false, "Of each winding."},
                  {"henries", "Inductance", "H", 1e-4, 0.5, 2.8e-3, sLog, false, "Of each winding. It limits how quickly the current can change, and so the speed."},
                  {"inertia", "Rotor's inertia", "g cm\xC2\xB2", 1.0, 1000.0, 54.0, sLog, false, ""},
                  {"detent", "Detent torque", "mN m", 0.0, 200.0, 22.0, sLogZero, false, "What holds it without any current: its magnets like some places better than others."},
                  {"step", "Step", "", 0.0, 1.0, 0.0, sChoice, false, "A full one.", "1.8\xC2\xB0: 200 a turn|0.9\xC2\xB0: 400 a turn"}},
                 {{"17HS4401, 1.7 A", "0.4 N m; for a driver that holds the current", {{"amps", 1.7}, {"torque", 400.0}, {"ohms", 1.5}, {"henries", 2.8e-3}, {"inertia", 54.0}, {"detent", 22.0}}},
                  {"17HS13-0404S, 0.4 A", "0.26 N m; 30 \xCE\xA9, so it also runs on 12 V with two H-bridges", {{"amps", 0.4}, {"torque", 260.0}, {"ohms", 30.0}, {"henries", 0.037}, {"inertia", 34.0}, {"detent", 16.0}}}},
                 "A rotor with 50 pairs of poles between two windings: they pull it towards a place that goes round with their currents. Its torque comes from how far it is behind. If it falls back by more than two steps it is lost, and jumps to a place four steps away. "
                 "Most of these need a driver that holds their current, such as the A4988. Libraries: AccelStepper.h, Stepper.h (Arduino), RpiMotorLib (Raspberry Pi)."});
    k.push_back({Is::A4988, "a4988", "Driver A4988", "STEP and DIR, down to 1/16 steps", "U", gLoad,
                 {{"ENABLE", -6, -4}, {"MS1", -6, -3}, {"MS2", -6, -2}, {"MS3", -6, -1}, {"RESET", -6, 0}, {"SLEEP", -6, 1}, {"STEP", -6, 2}, {"DIR", -6, 3},
                  {"VMOT", 6, -4}, {"GND", 6, -3}, {"2B", 6, -2}, {"2A", 6, -1}, {"1A", 6, 0}, {"1B", 6, 1}, {"VDD", 6, 2}, {"GND", 6, 3}}, -5.0f, -5.0f, 5.0f, 4.0f,
                 {{"amps", "Current limit", "A", 0.05, 2.5, 1.0, sLog, true, "The little screw on its board: the most that a winding gets. In full steps each of the two gets 71 % of it."},
                  {"sink", "Heat sink", "", 0.0, 1.0, 0.0, sChoice, true, "Without one it carries about 1 A for good. At 165 \xC2\xB0" "C it switches itself off.", "None|A small one"},
                  {"ohms", "Resistance", kOhm, 0.05, 2.0, 0.32, sLog, false, "Of each of its eight transistors, cold."}}, {},
                 "Each time STEP goes high the motor goes one step on, and DIR tells the way. MS1, MS2 and MS3 divide the steps: none 1, MS1 1/2, MS2 1/4, both 1/8, all three 1/16. RESET hangs loose on this board: join it to SLEEP. "
                 "VDD is 3.3 or 5 V, as the computer's pins; VMOT 8 to 35 V, with a capacitor of 100 \xC2\xB5" "F close by. It holds the currents by switching VMOT on and off some 30,000 times a second: here the outputs have the voltage that this makes on average. "
                 "Libraries: AccelStepper.h (Arduino), RpiMotorLib (Raspberry Pi)."});
}

}  // namespace

std::vector<Kind> moduleKinds() {
    std::vector<Kind> k;
    auto pinsOf = [](int x, int y, int step, std::initializer_list<const char*> names) {
        std::vector<Pin> p;
        column(p, names, x, y, step);
        return p;
    };
    // ---- Displays
    k.push_back({Is::Oled, "oled", "OLED display", "SSD1306, 128 x 64 dots", "U", gDisplay, {{"VCC", -1, -6}, {"GND", -3, -6}, {"SCL", 1, -6}, {"SDA", 3, -6}}, -7.0f, -5.0f, 7.0f, 4.6f,
                 {{"colour", "Colour", "", 0.0, 2.0, 0.0, sChoice, true, "Of its light. The two-coloured ones have a yellow strip at the top.", "White|Blue|Yellow and blue"},
                  {"size", "Size", "", 0.0, 1.0, 0.0, sChoice, true, "", "128 x 64|128 x 32"},
                  address("0x3C|0x3D"), pullUps(4700.0)}, {},
                 "Each dot lights by itself. It has a memory of a kilobyte for them, which a program fills over the bus; before that it shows whatever happens to be in there. Libraries: ssd1306 (MicroPython), Adafruit_SSD1306 (Arduino), luma.oled or adafruit_ssd1306 (Raspberry Pi)."});
    k.push_back({Is::TextLcd, "lcd", "Text display", "1602 or 2004, on two wires", "U", gDisplay, {{"VCC", -12, -1}, {"GND", -12, -3}, {"SCL", -12, 3}, {"SDA", -12, 1}}, -11.0f, -4.6f, 11.0f, 4.6f,
                 {{"size", "Size", "", 0.0, 1.0, 0.0, sChoice, true, "", "16 x 2|20 x 4"},
                  {"contrast", "Contrast", "%", 0.0, 100.0, 50.0, sLinear, true, "The little screw on its back. Too little and there is nothing to be read, too much and all of its dots show."},
                  {"colour", "Colour", "", 0.0, 1.0, 0.0, sChoice, true, "", "White on blue|Black on green"},
                  address("0x27|0x3F"), pullUps(4700.0)}, {},
                 "Knows its letters by itself. Its chip is an HD44780. A second one on its back, a PCF8574, needs just two wires instead of ten. It runs on 5 V, and so pulls the bus up to 5 V: more than the pins of a Raspberry Pi, a Pico or an ESP32 are made for. Libraries: LiquidCrystal_I2C (Arduino), RPLCD (Raspberry Pi), pico_i2c_lcd (MicroPython)."});
    std::vector<Pin> sixteen;
    for (const char* n : {"VSS", "VDD", "V0", "RS", "RW", "E", "D0", "D1", "D2", "D3", "D4", "D5", "D6", "D7", "A", "K"}) sixteen.push_back({n, static_cast<int>(sixteen.size()) - 8, -7});
    const auto sheets = [](double colour, double glass, double light, double volts, double amps) {
        return std::vector<std::pair<const char*, double>>{{"size", 0.0}, {"colour", colour}, {"glass", glass}, {"light", light}, {"volts", volts}, {"amps", amps}};
    };
    k.push_back({Is::Lcd16, "lcd16", "Text display, 16 pins", "LCD 1602A or 2004A: HD44780", "U", gDisplay, sixteen, -11.0f, -6.0f, 11.0f, 5.0f,
                 {{"size", "Size", "", 0.0, 1.0, 0.0, sChoice, true, "", "16 x 2|20 x 4"},
                  {"colour", "Colour", "", 0.0, 1.0, 0.0, sChoice, true, "", "White on blue|Black on green"},
                  {"glass", "Glass made for", "V", 3.0, 5.0, 4.5, sLinear, false, "The voltage between VDD and V0 at which one reads it best, at 25 \xC2\xB0" "C. In the cold it needs more, in the heat less."},
                  {"light", "Resistor of its light", kOhm, 0.0, 1000.0, 100.0, sLogZero, true, "On its board, before A. Without one the light needs a resistor of yours: it is an LED."},
                  {"volts", "Light's voltage", "V", 1.8, 6.0, 3.1, sLinear, false, "Between A and K at its usual current, without the resistor."},
                  {"amps", "Light's current", "A", 1e-3, 0.3, 0.02, sLog, false, "At which it is as bright as its maker wants it. At several times as much it burns out."}},
                 {{"1602A, blue", "100 \xCE\xA9 for its light", sheets(0.0, 4.5, 100.0, 3.1, 0.02)},
                  {"Winstar WH1602B", "blue; no resistor", sheets(0.0, 3.7, 0.0, 3.5, 0.032)},
                  {"Newhaven NHD-0216K1Z", "blue; 47 \xCE\xA9", sheets(0.0, 3.7, 47.0, 3.5, 0.032)},
                  {"Sunlike SD1602H", "green; no resistor", sheets(1.0, 4.5, 0.0, 4.1, 0.04)}},
                 "The display alone, without a second chip on its back. RS tells letters from commands, and the moment E goes down it takes what is at its data pins: eight bits at once, or two times four if only D4 to D7 are connected. RW belongs at ground unless a program reads from it. "
                 "V0 sets the contrast: give it the slider of a potentiometer between 5 V and ground. A and K are the light behind the glass. Libraries: LiquidCrystal (Arduino), RPLCD or adafruit_character_lcd (Raspberry Pi), gpio_lcd (MicroPython)."});
    // ---- Sensors
    k.push_back({Is::Climate, "climate", "Climate", "BME280: warmth, humidity, air pressure", "U", gModule, pinsOf(-4, -3, 2, {"VCC", "GND", "SCL", "SDA"}), -3.0f, -4.0f, 3.0f, 4.0f,
                 {{"celsius", "Temperature", kCelsius, -40.0, 85.0, 21.5, sLinear, true, "Where the sensor is. With Shift, the wheel over the part changes it."},
                  {"percent", "Humidity", "%", 0.0, 100.0, 45.0, sLinear, true, "Of the air: of what it could hold at this temperature."},
                  {"hpa", "Air pressure", "hPa", 300.0, 1100.0, 1013.2, sLinear, true, "It falls by about 1 hPa for every 8 metres upwards."},
                  address("0x76|0x77"), pullUps(10000.0)}, {},
                 "It sleeps until it is told to measure. What it gives are raw numbers: with the constants that are burnt into each chip, a program turns them into degrees, percent and hectopascals. Libraries: Adafruit_BME280 (Arduino), adafruit_bme280 or bme280 (Raspberry Pi), bme280 (MicroPython)."});
    k.push_back({Is::Motion, "motion", "Motion", "MPU-6050: tilt and turning", "U", gModule, pinsOf(-5, -5, 2, {"VCC", "GND", "SCL", "SDA", "AD0", "INT"}), -4.0f, -6.0f, 4.0f, 6.0f,
                 {{"roll", "Tilted sideways", kDegree, -180.0, 180.0, 0.0, sLinear, true, "About its x axis. With Shift, the wheel over the part tilts it."},
                  {"pitch", "Tilted forwards", kDegree, -90.0, 90.0, 0.0, sLinear, true, "About its y axis."},
                  {"wx", "Turning about x", kPerSecond, -2000.0, 2000.0, 0.0, sLinear, false, "What its gyroscope feels."}, {"wy", "Turning about y", kPerSecond, -2000.0, 2000.0, 0.0, sLinear, false, "What its gyroscope feels."},
                  {"wz", "Turning about z", kPerSecond, -2000.0, 2000.0, 0.0, sLinear, false, "What its gyroscope feels."},
                  {"celsius", "Temperature", kCelsius, -40.0, 85.0, 25.0, sLinear, false, "Of the chip."}, pullUps(4700.0)}, {},
                 "Feels where down is, and how fast it is turned. It wakes up asleep: a program has to put a 0 into its register 0x6B first. With AD0 at 3.3 V its address is 0x69 instead of 0x68. Its Digital Motion Processor is not simulated. Libraries: MPU6050 or Adafruit_MPU6050 (Arduino), mpu6050 (Raspberry Pi and MicroPython)."});
    k.push_back({Is::Lux, "lux", "Light sensor", "BH1750: brightness in lux", "U", gModule, pinsOf(-4, -4, 2, {"VCC", "GND", "SCL", "SDA", "ADDR"}), -3.0f, -5.0f, 3.0f, 5.0f,
                 {{"lux", "Brightness", "lx", 0.1, 1e5, 300.0, sLog, true, "0.3 lx is a full moon, 300 lx a room, 10,000 lx a cloudy day. With Shift, the wheel over the part changes it."}, pullUps(4700.0)}, {},
                 "Measures light as the eye sees it, in 0.12 s. With ADDR at its supply its address is 0x5C instead of 0x23. Libraries: BH1750 (Arduino, MicroPython), adafruit_bh1750 (Raspberry Pi)."});
    k.push_back({Is::Clock, "clock", "Clock", "DS3231, with a battery of its own", "U", gModule, {{"VCC", -5, 3}, {"GND", -5, 5}, {"SCL", -5, -1}, {"SDA", -5, 1}, {"SQW", -5, -3}, {"32K", -5, -5}}, -4.0f, -6.0f, 4.0f, 6.0f,
                 {{"lost", "Its battery", "", 0.0, 1.0, 0.0, sChoice, true, "While the battery is good the clock goes on without a supply. It is then set to the lab's time: every run begins at noon on 1 January 2026.", "Good|Was empty"},
                  {"celsius", "Temperature", kCelsius, -40.0, 85.0, 21.5, sLinear, false, "It measures it to keep its crystal in time, and tells it to who asks."},
                  {"ppm", "Goes wrong by", "ppm", -20.0, 20.0, 0.0, sLinear, false, "Millionths: 2 are one second in six days."}, pullUps(4700.0)}, {},
                 "Keeps the time to a minute a year. SQW can beat once a second. Its two alarms are not simulated. Libraries: RTClib (Arduino), adafruit_ds3231 (Raspberry Pi), ds3231 (MicroPython)."});
    {
        std::vector<Pin> p = pinsOf(-5, -5, 2, {"VCC", "GND", "SCL", "SDA", "ADDR", "ALRT"});
        column(p, {"A0", "A1", "A2", "A3"}, 5, -3, 2);
        k.push_back({Is::Volts16, "volts16", "A/D, 16 bits", "ADS1115: a converter with 4 inputs", "U", gModule, p, -4.0f, -6.0f, 4.0f, 6.0f, {pullUps(10000.0)}, {},
                     "Measures voltages far more finely than a computer's own converter, between an input and ground or between two inputs, up to 860 times a second. ADDR sets its address: at GND 0x48, at VCC 0x49, at SDA 0x4A, at SCL 0x4B. ALRT is not simulated. Libraries: Adafruit_ADS1X15 (Arduino), adafruit_ads1x15 (Raspberry Pi), ads1x15 (MicroPython)."});
    }
    {
        std::vector<Pin> p = pinsOf(-5, -3, 2, {"VCC", "GND", "SCL", "SDA"});
        column(p, {"VIN+", "VIN-"}, 5, -2, 4);
        k.push_back({Is::Power, "power", "Power meter", "INA219: volts, amps and watts", "U", gModule, p, -4.0f, -4.0f, 4.0f, 4.0f,
                     {{"shunt", "Its shunt", kOhm, 0.001, 1.0, 0.1, sLog, false, "The current flows through this resistor, and the chip measures what is left of the voltage. 0.1 ohms are good for 3.2 A."}, address("0x40|0x41|0x44|0x45"), pullUps(10000.0)}, {},
                     "The current to be measured goes in at VIN+ and out at VIN-, on the plus side of a load, at up to 26 V. Libraries: Adafruit_INA219 (Arduino), ina219 (Raspberry Pi, MicroPython)."});
    }
    // ---- Outputs
    {
        std::vector<Pin> p = pinsOf(-4, -3, 2, {"VCC", "GND", "SCL", "SDA"});
        p.push_back({"OUT", 4, 0});
        k.push_back({Is::Dac12, "dac12", "D/A, 12 bits", "MCP4725: numbers become volts", "U", gModule, p, -3.0f, -4.0f, 3.0f, 4.0f, {address("0x60|0x61|0x62|0x63", 2.0), pullUps(4700.0)}, {},
                     "Makes a voltage out of a number: 0 to 4095 parts of its supply. What is written into its memory comes back when it is switched on. Libraries: Adafruit_MCP4725 (Arduino), adafruit_mcp4725 (Raspberry Pi), mcp4725 (MicroPython)."});
    }
    {
        std::vector<Pin> p = pinsOf(-4, -4, 2, {"VCC", "GND", "SCL", "SDA", "INT"});
        column(p, {"P0", "P1", "P2", "P3", "P4", "P5", "P6", "P7"}, 4, -4, 1);
        k.push_back({Is::Expander, "expander", "8 more pins", "PCF8574 or PCF8574A", "U", gModule, p, -3.0f, -5.0f, 3.0f, 5.0f,
                     {address("+ 0|+ 1|+ 2|+ 3|+ 4|+ 5|+ 6|+ 7"), {"type", "Type", "", 0.0, 1.0, 0.0, sChoice, false, "They differ only in where their addresses begin: at 0x20 and at 0x38.", "PCF8574|PCF8574A"}, pullUps(4700.0)}, {},
                     "Pins for a computer that has too few of them. They pull down well, but up only with a tenth of a milliamp: an LED belongs between the supply and the pin. That way each of them can also be an input. INT goes down when an input has changed. Libraries: PCF8574 (Arduino, MicroPython)."});
    }
    {
        std::vector<Pin> p = pinsOf(-5, -5, 2, {"VCC", "GND", "SCL", "SDA", "OE", "V+"});
        column(p, {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15"}, 5, -8, 1);
        k.push_back({Is::Servos16, "servos16", "Servo driver", "PCA9685, 16 outputs", "U", gModule, p, -4.0f, -9.0f, 4.0f, 8.0f, {address("0x40|0x41|0x42|0x43"), pullUps(10000.0)}, {},
                     "Sixteen pulses at once, all by itself: a computer only says how long they are. V+ is the servos' own supply; it only passes through this board. Libraries: Adafruit_PWMServoDriver (Arduino), adafruit_servokit or adafruit_pca9685 (Raspberry Pi), pca9685 (MicroPython)."});
    }
    k.push_back({Is::Memory, "memory", "Memory", "AT24C256, 32 kB", "U", gModule, pinsOf(-4, -3, 2, {"VCC", "GND", "SCL", "SDA"}), -3.0f, -4.0f, 3.0f, 4.0f,
                 {address("0x50|0x51|0x52|0x53|0x54|0x55|0x56|0x57"), pullUps(4700.0)}, {},
                 "Keeps its contents without a supply, as long as the circuit stays open here. Two bytes say where, then up to 64 may follow for one page. While it writes, for some 4 ms, it does not answer."});
    // ---- On other wires than an I²C bus: a serial port, one wire for everything, or a clock and data (signals.cpp)
    k.push_back({Is::Gps, "gps", "GPS receiver", "NEO-6M: where it is, and the time", "U", gModule, {{"VCC", -5, -3}, {"GND", -5, 3}, {"TX", -5, 1}, {"RX", -5, -1}}, -4.0f, -5.0f, 6.0f, 5.0f,
                 {{"latitude", "Latitude", kDegree, -90.0, 90.0, 48.85837, sLinear, true, "North is positive. At first it stands at the foot of the Eiffel Tower."},
                  {"longitude", "Longitude", kDegree, -180.0, 180.0, 2.294481, sLinear, true, "East is positive."},
                  {"speed", "It moves with", "km/h", 0.0, 1000.0, 0.0, sLogZero, true, "Its place then changes as the simulation runs."},
                  {"course", "Towards", kDegree, 0.0, 360.0, 90.0, sLinear, true, "0 is north, 90 east."},
                  {"altitude", "Altitude", "m", -400.0, 9000.0, 35.0, sLinear, false, "Above the sea."},
                  {"satellites", "Satellites", "", 0.0, 12.0, 8.0, sWhole, true, "That it can hear. With fewer than 3 it does not know where it is; the fewer, the less exact it is."},
                  {"search", "Finds them after", "s", 0.5, 120.0, 2.0, sLog, false, "A real one needs a second if it was on a moment ago, and half a minute if it knows nothing."},
                  {"baud", "Bits per second", "", 0.0, 3.0, 0.0, sChoice, false, "Of its serial port. The program has to use the same.", "9600|4800|38400|115200"}}, {},
                 "Once a second it says over its serial port where it is, how fast, and what time it is, as lines of text: $GPRMC,120001.00,A,4851.50223,N ... Its TX leads to the computer's RX. It takes 3.3 V and 5 V; its TX has 3.3 V. What is sent to it is not simulated. Libraries: TinyGPS++ (Arduino), pynmea2 (Raspberry Pi), micropyGPS (MicroPython)."});
    k.push_back({Is::Damp, "dht", "Warmth, damp", "DHT22 or DHT11: one wire", "U", gModule, {{"VCC", -4, -2}, {"GND", -4, 2}, {"DATA", -4, 0}}, -3.0f, -4.0f, 3.0f, 4.0f,
                 {{"celsius", "Temperature", kCelsius, -40.0, 80.0, 21.5, sLinear, true, "With Shift, the wheel over the part changes it. (A DHT11 only knows 0 to 50.)"},
                  {"percent", "Humidity", "%", 0.0, 100.0, 45.0, sLinear, true, "Of the air: of what it could hold at this temperature."},
                  {"type", "Type", "", 0.0, 1.0, 0.0, sChoice, true, "The blue DHT11 is older and coarser: whole percents, and it has to be asked for 18 ms.", "DHT22|DHT11"}, pullUp(10000.0, "From DATA to its supply.")}, {},
                 "Warmth and humidity over a single wire: the computer pulls it down for a moment, then 40 dips follow, and how long the pause between two of them is says whether the bit is 0 or 1. It measures at most every 2 seconds (DHT11: every second), and always tells what it measured the time before. Libraries: DHT (Arduino), adafruit_dht (Raspberry Pi), dht (MicroPython)."});
    k.push_back({Is::Dallas, "ds18b20", "Thermometer", "DS18B20: many on one wire", "U", gModule, {{"VCC", -3, -2}, {"GND", -3, 2}, {"DQ", -3, 0}}, -2.0f, -3.0f, 4.0f, 3.0f,
                 {{"celsius", "Temperature", kCelsius, -55.0, 125.0, 21.5, sLinear, true, "With Shift, the wheel over the part changes it."}, pullUp(4700.0, "From DQ to its supply. A bare sensor has none: then the wire needs one of 4.7 k\xCE\xA9.")}, {},
                 "Dallas' 1-Wire bus: any number of these thermometers on the same wire, each with a number of its own that is burnt into it. Measuring takes some 0.65 s for all of its 12 bits; before the first time it says 85 degrees. It needs its supply here. Libraries: OneWire and DallasTemperature (Arduino), w1thermsensor (Raspberry Pi), onewire and ds18x20 (MicroPython)."});
    k.push_back({Is::Tft, "tft", "Colour display", "ST7735, 128 x 160 dots", "U", gDisplay, {{"VCC", -5, -12}, {"GND", -7, -12}, {"SCK", -3, -12}, {"MOSI", -1, -12}, {"DC", 3, -12}, {"CS", 5, -12}, {"RES", 1, -12}, {"BL", 7, -12}}, -8.0f, -11.0f, 8.0f, 10.6f,
                 {{"tab", "Tab", "", 0.0, 1.0, 0.0, sChoice, true, "The colour of the tab on its foil. Those with a green one are wired differently inside: with the wrong setting the picture is shifted by two dots, and red and blue are swapped.", "Black|Green"}}, {},
                 "65,536 colours behind glass, over SPI: a clock, one wire for the data, DC tells commands from dots. Without a program that sets it up it is white. BL switches the light behind it, and may be left open. It takes 3.3 V and 5 V. Libraries: Adafruit_ST7735 (Arduino), luma.lcd or adafruit_rgb_display (Raspberry Pi), ST7735 (MicroPython)."});
    const char* const kRow = "A chip lights eight rows one after the other, so quickly that nobody sees it. DOUT leads to DIN of the next one: a row of them needs just three pins. It wants 5 V. Libraries: LedControl (Arduino), luma.led_matrix (Raspberry Pi), max7219 (MicroPython).";
    const char* const kBanner = "Four LED squares in a row; the one that DIN leads to is the right one. If your text stands on its head, turn the banner by half a turn, or say rotate=2 to luma.led_matrix. It wants 5 V. Libraries: MD_Parola and MD_MAX72xx (Arduino), luma.led_matrix (Raspberry Pi), max7219 (MicroPython).";
    k.push_back({Is::Matrix, "matrix", "LED square", "MAX7219, 8 x 8", "U", gDisplay, {{"VCC", -6, -4}, {"GND", -6, -2}, {"DIN", -6, 0}, {"CS", -6, 2}, {"CLK", -6, 4}, {"DOUT", 9, 0}}, -5.0f, -5.0f, 8.0f, 5.0f, {colour("Red|Green|Blue|White")}, {}, kRow});
    k.push_back({Is::Banner, "banner", "LED banner", "4 x MAX7219, 32 x 8", "U", gDisplay, {{"VCC", -18, -4}, {"GND", -18, -2}, {"DIN", -18, 0}, {"CS", -18, 2}, {"CLK", -18, 4}, {"DOUT", 18, 0}}, -17.0f, -5.0f, 17.0f, 5.0f, {colour("Red|Green|Blue|White")}, {}, kBanner});
    k.push_back({Is::Digits8, "digits8", "8 digits", "MAX7219, seven segments", "U", gDisplay, {{"VCC", -15, -4}, {"GND", -15, -2}, {"DIN", -15, 0}, {"CS", -15, 2}, {"CLK", -15, 4}, {"DOUT", 15, 0}}, -14.0f, -5.0f, 14.0f, 5.0f, {colour("Red|Green|Blue|White")}, {}, kRow});
    k.push_back({Is::Digits4, "digits4", "4 digits", "TM1637, two wires", "U", gDisplay, {{"VCC", -8, 1}, {"GND", -8, 3}, {"CLK", -8, -3}, {"DIO", -8, -1}}, -7.0f, -4.0f, 7.0f, 4.0f, {colour("Red|Green|Blue|White")}, {},
                 "For a clock or a number. Its two wires look like I" "Â²" "C, but it has no address: it needs two pins of its own. The two dots in the middle belong to the second digit. Libraries: TM1637Display (Arduino), tm1637 (Raspberry Pi, MicroPython)."});
    const Field       kinds{"type", "Type", "", 0.0, 1.0, 0.0, sChoice, false, "The SK6812 has a fourth, white light, and takes 32 bits instead of 24.", "WS2812B|SK6812, with white"};
    const char* const kPixels = "Each LED has a chip in it that takes its colour, 24 bits, from what comes in at DIN, and hands the rest on to the next one: a bit is a pulse of 0.4 or 0.8 millionths of a second. A square counts them row by row, from the top left. All of them in white draw 60 mA each: more than a computer's 5 V pin can give to a long row. Libraries: Adafruit_NeoPixel (Arduino), neopixel (Raspberry Pi, MicroPython).";
    k.push_back({Is::Strip, "strip", "Light strip", "WS2812B: each its own colour", "U", gDisplay, {{"VCC", -14, -2}, {"GND", -14, 2}, {"DIN", -14, 0}, {"DOUT", 14, 0}}, -13.0f, -3.0f, 13.0f, 3.0f,
                 {{"count", "LEDs", "", 1.0, 60.0, 10.0, sWhole, true, "How many there are."}, kinds}, {}, kPixels});
    k.push_back({Is::Ring, "ring", "Light ring", "WS2812B in a circle", "U", gDisplay, {{"VCC", -8, -6}, {"GND", -8, -4}, {"DIN", -8, 6}, {"DOUT", 8, 6}}, -7.0f, -7.0f, 7.0f, 7.0f,
                 {{"size", "LEDs", "", 0.0, 3.0, 1.0, sChoice, true, "The first one is at the top; they are counted clockwise.", "8|12|16|24"}, kinds}, {}, kPixels});
    k.push_back({Is::Square, "square", "Light square", "WS2812B, 8 x 8", "U", gDisplay, {{"VCC", -9, -2}, {"GND", -9, 2}, {"DIN", -9, 0}, {"DOUT", 9, 0}}, -8.0f, -7.0f, 8.0f, 7.0f, {kinds}, {}, kPixels});
    k.push_back({Is::SdCard, "sdcard", "microSD card", "for files, over SPI", "U", gModule, {{"VCC", -8, -3}, {"GND", -8, -5}, {"MISO", -8, -1}, {"MOSI", -8, 1}, {"SCK", -8, 3}, {"CS", -8, 5}}, -7.0f, -6.0f, 8.0f, 6.0f,
                 {{"size", "Card", "", 0.0, 5.0, 2.0, sChoice, true, "How much it holds. Up to 2 GB a card counts in bytes, above that in blocks of 512; libraries ask which one they have before them.", "1 GB|2 GB|8 GB|16 GB|32 GB|64 GB"},
                  {"board", "Board", "", 0.0, 2.0, 0.0, sChoice, true,
                   "The cheap one needs 5 V: with 3.3 V too little is left for the card behind its regulator. And it never lets go of MISO, so that no other chip can answer there. The second one takes both voltages and lets go. The third one is nothing but contacts: 3.3 V at all of them.",
                   "5 V, with a regulator|3.3 V or 5 V|3.3 V, only contacts"},
                  {"format", "Formatted", "", 0.0, 2.0, 0.0, sChoice, false, "As it is sold: FAT16 up to 2 GB, FAT32 up to 32 GB, exFAT above that, which the boards here cannot read.", "As it is sold|With FAT32|Not at all"},
                  {"card", "In its slot", "", 0.0, 1.0, 1.0, sChoice, false, "A click on the card takes it out and puts it in again.", "No|Yes"},
                  {"reads", "Finds a block in", "s", 2e-5, 0.01, 3e-4, sLog, false, "If it lies somewhere else than the last one. The next one comes in a sixth of that."},
                  {"writes", "Writes a block in", "s", 1e-4, 0.1, 3e-3, sLog, false, "So long it is busy afterwards. Several in a row go faster."},
                  {"pause", "Longest pause", "s", 0.0, 0.5, 0.12, sLogZero, false, "About every 250 blocks it tidies up in its memory, and the program has to wait."}}, {},
                 "Files for a small board: what it measures, pictures, settings, the pages of a web server. Put some on it in the panel beside the sheet, and look at what the program has written. It talks SPI, at no more than 400 kHz until it is awake, then at up to 25 MHz. "
                 "While it writes it draws 90 mA. Libraries: SD (Arduino), sdcard (MicroPython)."});
    // ---- Something to be moved (pendulum.cpp)
    k.push_back({Is::Pendulum, "pendulum", "Double pendulum", "two motors, two angle sensors", "DP", gLoad,
                 {{"VCC", -12, -9}, {"GND", -12, -7}, {"SCK", -12, -4}, {"MISO", -12, -2}, {"MOSI", -12, 0}, {"CS1", -12, 3}, {"CS2", -12, 5}, {"M1+", -8, 12}, {"M1-", -6, 12}, {"M2+", 6, 12}, {"M2-", 8, 12}},
                 -11.0f, -11.0f, 11.0f, 11.0f,
                 {{"length1", "Upper arm", "m", 0.05, 2.0, 1.0, sLog, true, "From the stand to the first ball."},
                  {"length2", "Lower arm", "m", 0.05, 2.0, 1.0, sLog, true, "From the first ball to the second one."},
                  {"ball1", "Upper ball", "kg", 1e-3, 10.0, 1.0, sLog, true, "Of steel."},
                  {"ball2", "Lower ball", "kg", 1e-3, 10.0, 1.0, sLog, true, "Of steel."},
                  {"rod1", "Upper rod", "kg", 0.0, 5.0, 0.0, sLogZero, false, "Of aluminium, as thick as its weight makes it."},
                  {"rod2", "Lower rod", "kg", 0.0, 5.0, 0.0, sLogZero, false, "Of aluminium, as thick as its weight makes it."},
                  {"friction", "Bearings", "N m s", 0.0, 1.0, 0.01, sLogZero, false, "Their friction: so much torque for each rad/s."},
                  {"dry", "Gears", "N m", 0.0, 5.0, 0.05, sLogZero, false, "The torque that it takes to turn a motor at all."},
                  {"torque", "Torque per ampere", "N m/A", 1e-3, 10.0, 1.0, sLog, true, "Of each motor with its gears, at the arm. It also makes so many volts for each rad/s that it turns."},
                  {"ohms", "Motor's resistance", kOhm, 0.05, 100.0, 0.4, sLog, true, "Of its winding."},
                  {"henries", "Motor's inductance", "H", 1e-5, 0.1, 1e-3, sLog, false, "Of its winding: it smooths the current of a PWM signal."},
                  {"from1", "Upper arm at first", kDegree, -180.0, 180.0, 0.0, sLinear, false, "When it is switched on: 0 is hanging down, 180 upright."},
                  {"from2", "Lower arm at first", kDegree, -180.0, 180.0, 0.0, sLinear, false, "When it is switched on: 0 is hanging down, 180 upright."}},
                 {{"1 m, 1 kg", "as in the simulator", {{"length1", 1.0}, {"length2", 1.0}, {"ball1", 1.0}, {"ball2", 1.0}, {"friction", 0.01}, {"dry", 0.05}, {"torque", 1.0}, {"ohms", 0.4}, {"henries", 1e-3}}},
                  {"20 cm, 100 g", "for a desk", {{"length1", 0.2}, {"length2", 0.2}, {"ball1", 0.1}, {"ball2", 0.1}, {"friction", 1e-4}, {"dry", 1e-3}, {"torque", 0.1}, {"ohms", 2.0}, {"henries", 1e-3}}}},
                 "The simulator's double pendulum, with a motor in each bearing. While the circuit runs you can take a ball with the mouse and pull. Two AS5048A sensors tell the angles over SPI (mode 1, 16 bits, up to 10 MHz): 0xFFFF asks, the next "
                 "word brings 14 bits; CS1 measures the upper arm against the stand, CS2 the lower arm against the upper one, both counterclockwise from hanging down. A motor pushes its arm counterclockwise when + is above -. The motors need drivers "
                 "for up to 15 A and a supply of 24 V."});
    controlKinds(k);
    // ---- Something that sees (camera.cpp)
    k.push_back({Is::Camera, "camera", "Camera", "sees a drawing, a picture, a pendulum", "CAM", gModule, {{"CSI", 0, -11}}, -11.0f, -10.0f, 11.0f, 9.0f,
                 {{"scene", "Before it", "", 0.0, 3.0, 0.0, sChoice, true, "What it sees. On the sheet you draw with the mouse, also while a program runs.", "A sheet to draw on|A picture|The double pendulum|A colour chart"},
                  {"camera", "Camera", "", 0.0, 3.0, 0.0, sChoice, true,
                   "The first three are for a Raspberry Pi: 5, 8 and 12 million dots; the third one has to focus. The OV2640 belongs to an ESP32-CAM. For pictures of 640 x 480 the Modules 2 and 3 use only the middle of what they "
                   "see, as the real ones do; the first one uses all of it.",
                   "Camera Module 1|Camera Module 2|Camera Module 3|OV2640"},
                  {"pen", "Pen", "", 0.0, 4.0, 0.0, sChoice, true, "To draw on the sheet.", "Black|Red|Green|Blue|Rubber"},
                  {"width", "Its width", "%", 0.5, 20.0, 6.0, sLog, true, "Of the sheet's height."},
                  {"lux", "Light", "lx", 0.1, 1e5, 300.0, sLog, true, "That falls on what is before it: 300 lx in a bright room, 50 in the evening, 10,000 in the open. With little light the exposure becomes long, and the picture noisy."},
                  {"distance", "Distance", "m", 0.05, 20.0, 0.4, sLog, false, "To what is before it. The Camera Module 3 is only sharp at the distance that it is focused on."},
                  {"shade", "Shade", "%", 0.0, 90.0, 0.0, sLinear, false, "So much less light than at the upper left falls on the lower right corner."}},
                 {},
                 "Its ribbon leads to CAM of a Raspberry Pi. Programs there use picamera2 and cv2 (OpenCV); on an ESP32-CAM, esp_camera.h. What the signals on the ribbon do is not simulated: the pictures come when they would "
                 "come, exposed and noisy as they would be. A frame shows which part of all that the camera sees the program gets."});
    // ---- Something that they talk through (air.cpp)
    k.push_back({Is::Router, "router", "Wi-Fi router", "a network for the boards with Wi-Fi", "NET", gComputer, {}, -7.0f, -5.0f, 7.0f, 5.0f,
                 {{"on", "Power", "", 0.0, 1.0, 1.0, sChoice, true, "Without it the boards lose their network, and join it again when it comes back.", "Off|On"},
                  {"broker", "MQTT broker", "", 0.0, 1.0, 1.0, sChoice, true,
                   "It hands on the messages of MQTT: at port 1883 of the router, and under the names of the public ones, such as broker.hivemq.com and test.mosquitto.org.", "No|Yes"},
                  {"lan", "Network", "", 0.0, 254.0, 1.0, sWhole, false, "The third number of the addresses: with 1 they are 192.168.1.1 for the router, 192.168.1.101 for PI1, 192.168.1.121 for PICO1 and 192.168.1.141 for ESP1."}},
                 {},
                 "It needs no wires. Raspberry Pis join its network by themselves; the program of an ESP32 or a Pico W has to know its name and its password. The boards find each other by address or by name (raspberrypi.local), "
                 "and talk over TCP, UDP, HTTP and MQTT. The router also tells them the time (NTP). Nothing of all that leaves the lab: there is no internet behind it."});
    return k;
}

// ---- Looking for a part --------------------------------------------------------------------------------------------------------------------------------------
namespace {

// What else people call them.
const struct {
    Is          is;
    const char* words;
} kAlso[] = {
    {Is::Ground, "gnd earth minus"}, {Is::Label, "name signal"}, {Is::Probe, "oscilloscope scope measure"}, {Is::Voltmeter, "multimeter measure"}, {Is::Ammeter, "multimeter measure ampere"},
    {Is::Note, "text comment"}, {Is::Resistor, "ohm pull-up pull-down"}, {Is::Capacitor, "condenser farad"}, {Is::Electrolytic, "capacitor condenser buffer"}, {Is::Inductor, "coil choke henry"},
    {Is::Pot, "knob dial trimmer"}, {Is::Switch, "toggle"}, {Is::Button, "key tactile"}, {Is::Changeover, "toggle spdt"}, {Is::Thermistor, "ntc sensor"},
    {Is::Photoresistor, "photoresistor brightness sensor"}, {Is::Fuse, "protection"}, {Is::Crystal, "quartz oscillator"}, {Is::Battery, "cell power source"}, {Is::Supply, "power source voltage"},
    {Is::Sine, "alternating signal mains voltage"}, {Is::Generator, "signal oscillator pwm"}, {Is::Solar, "photovoltaic pv cell"}, {Is::Diode, "rectifier"}, {Is::Led, "light diode"},
    {Is::Rgb, "light diode rgb tricolour tricolor multicolour multicolor colour color full-colour ky016 common cathode anode"},
    {Is::Npn, "bipolar bjt"}, {Is::Pnp, "bipolar bjt"}, {Is::Nmos, "transistor fet"}, {Is::Pmos, "transistor fet"}, {Is::OpAmp, "operational amplifier"}, {Is::Timer, "ne555 oscillator"},
    {Is::Regulator, "ldo 7805"}, {Is::FlipFlop, "latch counter logic"}, {Is::Bridge, "h-bridge l298"}, {Is::Adc, "adc analog spi"}, {Is::Lamp, "bulb light"}, {Is::Motor, "fan"},
    {Is::Buzzer, "sound tone"}, {Is::Speaker, "sound tone"}, {Is::Ultrasonic, "sonar range sensor"}, {Is::Line, "cable coax"},
    {Is::Pi5, "linux python spi i2c wifi wi-fi"}, {Is::Pi4, "linux python spi i2c wifi wi-fi"}, {Is::PiZero, "linux python spi i2c wifi wi-fi"}, {Is::Pico, "rp2040 rp2350 micropython mcu"}, {Is::PicoW, "rp2040 rp2350 micropython mcu wifi wi-fi wlan network cyw43"}, {Is::Uno, "atmega328 mcu microcontroller"},
    {Is::Nano, "atmega328 mcu microcontroller"}, {Is::Esp32, "micropython mcu microcontroller wifi wi-fi wlan network"}, {Is::EspCam, "micropython mcu microcontroller ov2640 picture photo wifi wi-fi"}, {Is::Oled, "screen i2c"}, {Is::TextLcd, "lcd screen i2c 1602 2004 16x2 20x4 hd44780 pcf8574"},
    {Is::Lcd16, "lcd screen parallel 1602 2004 16x2 20x4 hd44780 liquidcrystal"},
    {Is::Climate, "barometer hygrometer temperature i2c sensor"}, {Is::Motion, "gyroscope accelerometer imu mpu6050 i2c sensor"}, {Is::Lux, "brightness i2c sensor"},
    {Is::Clock, "rtc time date i2c"}, {Is::Volts16, "adc analog i2c"}, {Is::Power, "current voltage i2c sensor"}, {Is::Dac12, "dac analog i2c"}, {Is::Expander, "gpio port i2c"},
    {Is::Servos16, "pwm i2c"}, {Is::Memory, "eeprom i2c"}, {Is::Gps, "satellite position nmea serial uart sensor"}, {Is::Damp, "humidity temperature hygrometer sensor"},
    {Is::Dallas, "temperature 1-wire onewire sensor"}, {Is::Tft, "tft lcd screen spi"}, {Is::Matrix, "display screen spi"}, {Is::Banner, "display screen matrix spi"},
    {Is::Digits8, "7-segment 7 segment seven-segment display spi"}, {Is::Digits4, "7-segment 7 segment seven-segment display clock"}, {Is::Strip, "led neopixel rainbow"},
    {Is::Ring, "led neopixel rainbow"}, {Is::Square, "led neopixel rainbow matrix display"}, {Is::SdCard, "sd card memory flash storage file data logger logging fat32 fat16 spi tf card reader"}, {Is::Pendulum, "robot arm balance swing encoder as5048a policy reinforcement learning"},
    {Is::Keypad, "buttons keyboard matrix membrane 4x4 4x3"}, {Is::Encoder, "knob dial quadrature ky040 ky-040"}, {Is::Joystick, "thumbstick stick gamepad analog ky023 ky-023"},
    {Is::Pir, "pir hcsr501 hc-sr501 movement presence infrared alarm sensor"}, {Is::Remote, "ir infrared nec sony samsung rc5 rc6 tv television keys"}, {Is::Infrared, "ir tsop38238 tsop4838 vs1838b hx1838 ky-022 ky022 38 khz remote control"}, {Is::GearStepper, "step motor byj48 28byj-48 uln2003"}, {Is::Uln2003, "darlington step motor 28byj-48"},
    {Is::Stepper, "step motor bipolar nema17 17hs4401"}, {Is::A4988, "step motor stepstick microstep pololu cnc"},
    {Is::Camera, "picture photo image opencv cv2 picamera2 vision webcam eye ov5647 imx219 imx708 ov2640 csi"},
    {Is::Router, "wlan network internet access point ssid mqtt ntp tcp udp http lan"},
};
std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return s;
}
// How well it fits: 0 best, -1 not at all.
int fits(const Kind& k, const std::string& want) {
    auto has = [&](const char* where) { return lower(where).find(want) != std::string::npos; };
    if (const size_t at = lower(k.name).find(want); at != std::string::npos) return at == 0 ? 0 : 1;
    if (has(k.brief)) return 2;
    for (const Model& m : k.models)
        if (has(m.name)) return 3;
    for (const auto& a : kAlso)
        if (a.is == k.is && (" " + std::string(a.words)).find(" " + want) != std::string::npos) return 3;
    return want.size() > 2 && has(k.about) ? 4 : -1;
}

}  // namespace

std::vector<Is> findKinds(const std::string& words) {
    std::vector<std::string> each;
    std::string              all;
    for (size_t i = 0; i < words.size();) {
        const size_t end = std::min(words.find(' ', i), words.size());
        if (end > i) each.push_back(lower(words.substr(i, end - i))), all += (all.empty() ? "" : " ") + each.back();
        i = end + 1;
    }
    std::vector<std::pair<int, Is>> found;
    for (int i = 0; i < kKinds && !each.empty(); ++i) {
        const Kind& k    = kindOf(static_cast<Is>(i));
        int         rank = fits(k, all);
        if (rank < 0 && each.size() > 1) {  // one word here, one there
            rank = 5;
            for (const std::string& w : each) {
                const int r = fits(k, w);
                rank        = r < 0 || rank < 0 ? -1 : rank + r;
            }
        }
        if (rank >= 0) found.push_back({rank, k.is});
    }
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<Is> out;
    for (const auto& f : found) out.push_back(f.second);
    return out;
}

}  // namespace ckt
