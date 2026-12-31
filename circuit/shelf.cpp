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
    k.push_back({Is::TextLcd, "lcd", "Text display", "HD44780, two or four lines", "U", gDisplay, {{"VCC", -12, -1}, {"GND", -12, -3}, {"SCL", -12, 3}, {"SDA", -12, 1}}, -11.0f, -4.6f, 11.0f, 4.6f,
                 {{"size", "Size", "", 0.0, 1.0, 0.0, sChoice, true, "", "16 x 2|20 x 4"},
                  {"contrast", "Contrast", "%", 0.0, 100.0, 50.0, sLinear, true, "The little screw on its back. Too little and there is nothing to be read, too much and all places turn dark."},
                  {"colour", "Colour", "", 0.0, 1.0, 0.0, sChoice, true, "", "White on blue|Black on green"},
                  address("0x27|0x3F"), pullUps(4700.0)}, {},
                 "Knows its letters by itself. A second chip on its back, a PCF8574, needs just two wires instead of ten. It runs on 5 V, and so pulls the bus up to 5 V: more than the pins of a Raspberry Pi, a Pico or an ESP32 are made for. Libraries: LiquidCrystal_I2C (Arduino), RPLCD (Raspberry Pi), pico_i2c_lcd (MicroPython)."});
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
    {Is::Pot, "knob dial trimmer joystick"}, {Is::Switch, "toggle"}, {Is::Button, "key tactile"}, {Is::Changeover, "toggle spdt"}, {Is::Thermistor, "ntc sensor"},
    {Is::Photoresistor, "photoresistor brightness sensor"}, {Is::Fuse, "protection"}, {Is::Crystal, "quartz oscillator"}, {Is::Battery, "cell power source"}, {Is::Supply, "power source voltage"},
    {Is::Sine, "alternating signal mains voltage"}, {Is::Generator, "signal oscillator pwm"}, {Is::Solar, "photovoltaic pv cell"}, {Is::Diode, "rectifier"}, {Is::Led, "light diode"},
    {Is::Npn, "bipolar bjt"}, {Is::Pnp, "bipolar bjt"}, {Is::Nmos, "transistor fet"}, {Is::Pmos, "transistor fet"}, {Is::OpAmp, "operational amplifier"}, {Is::Timer, "ne555 oscillator"},
    {Is::Regulator, "ldo 7805"}, {Is::FlipFlop, "latch counter logic"}, {Is::Bridge, "h-bridge l298"}, {Is::Adc, "adc analog spi"}, {Is::Lamp, "bulb light"}, {Is::Motor, "fan"},
    {Is::Buzzer, "sound tone"}, {Is::Speaker, "sound tone"}, {Is::Ultrasonic, "sonar range sensor"}, {Is::Line, "cable coax"},
    {Is::Pi5, "linux python spi i2c wifi wi-fi"}, {Is::Pi4, "linux python spi i2c wifi wi-fi"}, {Is::PiZero, "linux python spi i2c wifi wi-fi"}, {Is::Pico, "rp2040 rp2350 micropython mcu"}, {Is::PicoW, "rp2040 rp2350 micropython mcu wifi wi-fi wlan network cyw43"}, {Is::Uno, "atmega328 mcu microcontroller"},
    {Is::Nano, "atmega328 mcu microcontroller"}, {Is::Esp32, "micropython mcu microcontroller wifi wi-fi wlan network"}, {Is::EspCam, "micropython mcu microcontroller ov2640 picture photo wifi wi-fi"}, {Is::Oled, "screen i2c"}, {Is::TextLcd, "lcd screen i2c 1602 2004"},
    {Is::Climate, "barometer hygrometer temperature i2c sensor"}, {Is::Motion, "gyroscope accelerometer imu mpu6050 i2c sensor"}, {Is::Lux, "brightness i2c sensor"},
    {Is::Clock, "rtc time date i2c"}, {Is::Volts16, "adc analog i2c"}, {Is::Power, "current voltage i2c sensor"}, {Is::Dac12, "dac analog i2c"}, {Is::Expander, "gpio port i2c"},
    {Is::Servos16, "pwm i2c"}, {Is::Memory, "eeprom i2c"}, {Is::Gps, "satellite position nmea serial uart sensor"}, {Is::Damp, "humidity temperature hygrometer sensor"},
    {Is::Dallas, "temperature 1-wire onewire sensor"}, {Is::Tft, "tft lcd screen spi"}, {Is::Matrix, "display screen spi"}, {Is::Banner, "display screen matrix spi"},
    {Is::Digits8, "7-segment 7 segment seven-segment display spi"}, {Is::Digits4, "7-segment 7 segment seven-segment display clock"}, {Is::Strip, "led neopixel rainbow"},
    {Is::Ring, "led neopixel rainbow"}, {Is::Square, "led neopixel rainbow matrix display"}, {Is::Pendulum, "robot arm balance swing encoder as5048a policy reinforcement learning"},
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
