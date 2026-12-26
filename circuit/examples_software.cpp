// =============================================================================
//  circuit/examples_software.cpp  -  ready circuits whose boards run real software
// =============================================================================
#include "boards.hpp"
#include "examples.hpp"

namespace ckt {

namespace {

// ---- An Arduino Uno with machine code -------------------------------------------------------------------------------------------------------
// What a compiler (avr-gcc 7.3) has made of the sketch below, with a beginning written for the lab in place of the usual one. After
// the first ';': its size, its variables, and which address belongs to which line.
const char* const kSineCode = R"HEX(;m 590 264
;v wave 0x108 u1 256
;v phase 0x104 u4 1
;v step 0x100 u4 1
;l 0x8a 8
;l 0xa8 9
;l 0xe0 10
;l 0x104 11
;l 0x122 13
;l 0x12a 14
;l 0x13a 16
;l 0x140 17
;l 0x168 18
;l 0x18c 15
;l 0x192 20
;l 0x196 21
;l 0x19c 22
;l 0x1a2 23
;l 0x1a6 24
;l 0x1ac 25
;l 0x1b2 26
;l 0x1b4 28
;l 0x1be 29
;l 0x1c6 30
;l 0x1ce 31
;l 0x1d0 30
;l 0x1dc 32
;l 0x1fa 0
:100000000C9434000C9434000C9434000C943400A0
:100010000C9434000C9434000C9434000C94340090
:100020000C9434000C9445000C9434000C9434006F
:100030000C9434000C9434000C9434000C94340070
:100040000C9434000C9434000C9434000C94340060
:100050000C9434000C9434000C9434000C94340050
:100060000C9434000C94340011241FBECFEFD8E060
:10007000DEBFCDBF22E0A0E0B1E001C01D92A830FC
:10008000B207E1F70E949100FFCF1F920F920FB6C7
:100090000F9211244F935F936F937F938F939F934E
:1000A000AF93BF93EF93FF934091000150910101F3
:1000B000609102017091030180910401909105010A
:1000C000A0910601B0910701840F951FA61FB71FCD
:1000D0008093040190930501A0930601B09307015A
:1000E0008091040190910501A0910601B091070152
:1000F0008B2F9927AA27BB27885F9E4FFC01808101
:100100008093B400FF91EF91BF91AF919F918F9138
:100110007F916F915F914F910F900FBE0F901F9045
:100120001895E8E0F1E0C8E0D2E0812C912C58E786
:10013000A52EB12CC12CD12C760180E88E0D819397
:100140005527B7FC5A954B2D3A2D292DA8E4B6E03A
:100150000E940D01672F782F892F992787FD9A9587
:10016000C60ED71EE81EF91E5527F7FC5A954F2DCF
:100170003E2D2D2D0E940D01672F782F892F992755
:1001800087FD9A95861A970AA80AB90ACE17DF073B
:10019000A1F688E08AB983E28093B00081E0809381
:1001A000B1008093700080E480937C0087E88093A6
:1001B0007A00789480917A00806480937A008091AC
:1001C0007A0086FDFCCF2091780030917900F89478
:1001D00050E040E02E5C3F4F4F4F5F4F6CEB71E3C0
:1001E00084E090E00E94FD006093000170930101A3
:1001F0008093020190930301DCCFDB018F939F93E7
:100200000E940D01BF91AF91A29F800D911DA39FF0
:10021000900DB29F900D112408950E941801A59F82
:10022000900DB49F900DA49F800D911D11240895F1
:10023000A29FB001B39FC001A39F700D811D112427
:0E024000911DB29F700D811D1124911D089516
:00000001FF
)HEX";

Sheet sineWave() {
    Draft d("Arduino: a sine from machine code", "The same instructions run here as in a real Uno, each in its number of clock cycles, 16 million of them a second: the machine code that a compiler has made of this sketch. Timer 2 sends 62 500 pulses a second, and an interrupt "
                                                 "sets the length of each. R1, C1, R2 and C2 leave only their mean: a sine.\n"
                                                 "Try: turn the knob: 200 Hz to 4.3 kHz. Take C1 and C2 away and look closely at the pulses. Change the sketch and press Run it: the compiler of the Arduino IDE makes new code of it, if the IDE is on this computer.");
    Part& p = d.put(Is::Uno, "UNO1", 10, 12);
    p.text  = R"INO(// A sine wave from a digital pin, as machine code for the processor itself.
// Timer 2 makes 62500 pulses a second; its interrupt says how long the next one is.
#include <avr/interrupt.h>

unsigned char wave[256];              // one turn of the sine
volatile unsigned long phase, step;   // 2^32 is one turn

ISR(TIMER2_OVF_vect) {
  phase += step;
  OCR2B = wave[phase >> 24];          // pin 3
}

int main() {
  long x = 0, y = 120L << 16;         // a point that goes round in 256 steps
  for (int i = 0; i < 256; i++) {
    wave[i] = 128 + (x >> 16);
    x += ((y >> 8) * 1608) >> 8;
    y -= ((x >> 8) * 1608) >> 8;
  }
  DDRD   = 1 << 3;
  TCCR2A = 1 << COM2B1 | 1 << WGM21 | 1 << WGM20;   // fast PWM
  TCCR2B = 1 << CS20;                               // 16 MHz / 256
  TIMSK2 = 1 << TOIE2;
  ADMUX  = 1 << REFS0;                              // the knob at A0
  ADCSRA = 1 << ADEN | 7;
  sei();
  while (true) {
    ADCSRA |= 1 << ADSC;
    while (ADCSRA & 1 << ADSC) {}
    unsigned long hertz = 200 + 4UL * ADC;
    cli();
    step = hertz * 68719;             // 2^32 / 62500
    sei();
  }
}
)INO";
    p.put("chip", 1.0);
    p.files.put(kCodeFile, codeHead(p.is, p.text, p.files) + kSineCode);
    d.put(Is::Pot, "RV1", -4, 13, 5, {{"turn", 20}});
    d.wire("UNO1.5V -4,9 RV1.2"), d.wire("RV1.wiper 0,13 0,14 UNO1.A0"), d.wire("2,10 1,10");
    d.put(Is::Resistor, "R1", 24, 17, 0, {{"ohms", 1000}}), d.put(Is::Capacitor, "C1", 28, 19, 1, {{"farads", 1e-8}});
    d.put(Is::Resistor, "R2", 32, 17, 0, {{"ohms", 10e3}}), d.put(Is::Capacitor, "C2", 36, 19, 1, {{"farads", 1e-9}});
    d.wire("UNO1.~3 R1.1"), d.wire("R1.2 28,17 C1.1"), d.wire("28,17 R2.1"), d.wire("R2.2 36,17 C2.1"), d.wire("36,17 40,17");
    d.ground(1, 10), d.ground(-4, 15), d.ground(28, 21), d.ground(36, 21);
    d.probe("pin", 21, 17), d.probe("sine", 38, 17);
    d.set("window", 0.002), d.set("speed", 0.002), d.set("apart", 1.0);
    return d.done();
}

// ---- A Raspberry Pi with this computer's Python -----------------------------------------------------------------------------------------------
Sheet tones() {
    Draft d("Raspberry Pi: which tones are these?", "This program does not run in the lab's own Python but in the one of your computer, with its numpy, and only the pins and buses are the lab's. Two sources in series give two tones at once. "
                                                    "The program measures 512 times, 5000 a second, and a Fourier transform finds the tones again.\n"
                                                    "Try: click V2 and change its frequency. Above 2500 Hz the display shows a tone that is not there: 5000 measurements a second are too few for it.");
    Part& p = d.put(Is::Pi5, "PI1", 10, 12);
    p.text  = R"PY(# Which tones are these? This program needs Python and numpy on this computer.
import time
import numpy as np
import spidev
from luma.core.interface.serial import i2c
from luma.core.render import canvas
from luma.oled.device import ssd1306

N, RATE = 512, 5000                      # so many measurements, so many a second
spi = spidev.SpiDev()
spi.open(0, 0)
spi.max_speed_hz = 1_000_000
screen = ssd1306(i2c(port=1, address=0x3C))

def listen():                            # volts, from the MCP3008
    volts = np.empty(N)
    start = time.perf_counter()
    for k in range(N):
        while time.perf_counter() < start + k / RATE:
            pass
        a, b, c = spi.xfer2([1, 0x80, 0])
        volts[k] = ((b & 3) << 8 | c) * 3.3 / 1024
    return volts

def tones(volts):                        # the spectrum, and where its peaks are
    size = np.abs(np.fft.rfft((volts - volts.mean()) * np.hanning(N))) * 4 / N
    found = []
    for k in range(2, len(size) - 2):
        if size[k] > 0.05 and size[k] == size[k - 2:k + 3].max():
            a, b, c = np.log(size[k - 1:k + 2])
            found.append((k + (a - c) / (a - 2 * b + c) / 2) * RATE / N)
    return size, found

while True:
    size, found = tones(listen())
    text = " + ".join(f"{f:.0f}" for f in found) + " Hz"
    print(text)
    with canvas(screen) as draw:
        draw.text((0, 0), text, fill="white")
        for x in range(128):
            high = size[2 * x:2 * x + 2].max()
            draw.line((x, 63, x, 63 - min(48, 80 * high)), fill="white")
)PY";
    p.put("chip", 1.0);
    d.put(Is::Adc, "U1", 32, 8), d.put(Is::Oled, "U2", 50, 9);
    d.put(Is::Sine, "V1", 23, 14, 0, {{"volts", 0.7}, {"hertz", 440}, {"offset", 1.65}}), d.put(Is::Sine, "V2", 23, 8, 0, {{"volts", 0.4}, {"hertz", 1000}});
    d.wire("V2.+ 23,4 U1.CH0"), d.wire("V1.+ V2.-"), d.ground(23, 16);
    d.label("3V3", 2, 2, true), d.label("SDA", 2, 3, true), d.label("SCL", 2, 4, true), d.label("GND", 2, 6, true), d.label("MOSI", 2, 11, true), d.label("MISO", 2, 12, true), d.label("CLK", 2, 13, true), d.label("CS", 18, 13);
    d.label("3V3", 36, 4), d.label("3V3", 36, 5), d.label("GND", 36, 6), d.label("CLK", 36, 7), d.label("MISO", 36, 8), d.label("MOSI", 36, 9), d.label("CS", 36, 10), d.label("GND", 36, 11);
    d.wire("U2.VCC 49,1 47,1"), d.wire("U2.GND 47,2 45,2"), d.wire("U2.SCL 51,1 54,1"), d.wire("U2.SDA 53,2 54,2");
    d.label("3V3", 47, 1, true), d.label("GND", 45, 2, true), d.label("SCL", 54, 1), d.label("SDA", 54, 2);
    d.probe("tones", 25, 4);
    d.set("window", 0.01), d.set("speed", 0.2);
    return d.done();
}

}  // namespace

const std::vector<Example>& softwareExamples() {
    static const std::vector<Example> all = {
        {"sine", "Real software", "Arduino: a sine from machine code", "The processor's own instructions, at 16 MHz", sineWave},
        {"tones", "Real software", "Raspberry Pi: which tones are these?", "Your computer's Python and numpy find them", tones},
    };
    return all;
}

}  // namespace ckt
