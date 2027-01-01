// =============================================================================
//  circuit/examples_cards.cpp  -  ready circuits with files on a memory card
// =============================================================================
//  A logbook that an Arduino writes, pictures that a Pico shows, and a card that is a
//  web site: an ESP32 hands out what lies on it, and takes what browsers send.
// =============================================================================
#include "examples.hpp"
#include "pictures.hpp"

#include <algorithm>
#include <cmath>

namespace ckt {

namespace {

// ---- Pictures for the cards, worked out dot by dot ---------------------------------------------------------------------------------------
struct Tint {
    double r = 0.0, g = 0.0, b = 0.0;
    Tint   operator*(double k) const { return {r * k, g * k, b * k}; }
    Tint   operator+(Tint o) const { return {r + o.r, g + o.g, b + o.b}; }
};
Tint between(Tint a, Tint b, double k) { return a * (1.0 - k) + b * k; }

template <class Fn> Picture drawn(int w, int h, const Fn& tint) {  // tint(x, y): the colour of a dot, 0 to 1
    Picture        p(w, h, 3);
    unsigned char* to = p.dots.data();
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const Tint c = tint(x, y);
            for (double v : {c.r, c.g, c.b}) *to++ = static_cast<unsigned char>(std::clamp(v, 0.0, 1.0) * 255.0 + 0.5);
        }
    return p;
}

// Mountains, one behind the other, before the sun goes down
Picture evening(int w, int h) {
    std::vector<double> tops;  // of each range, column by column. The next one is always nearer, and darker.
    for (int k = 0; k < 5; ++k)
        for (int x = 0; x < w; ++x) {
            const double u = static_cast<double>(x) / w, s = 2.1 * k;
            tops.push_back(0.56 + 0.095 * k - 0.055 * std::sin(3.1 * u + s) - 0.030 * std::sin(8.3 * u + 1.7 * s) - 0.011 * std::sin(23.0 * u + 2.9 * s) - 0.005 * std::sin(61.0 * u + s));
        }
    return drawn(w, h, [&](int x, int y) {
        const double v = static_cast<double>(y) / h;
        for (int k = 4; k >= 0; --k)
            if (const double top = tops[static_cast<size_t>(k) * static_cast<size_t>(w) + static_cast<size_t>(x)]; v > top)
                return between({0.60, 0.33, 0.42}, {0.03, 0.04, 0.10}, 0.25 * k) + Tint{0.20, 0.13, 0.12} * std::max(0.0, 0.5 - 4.0 * (v - top));
        const double far = std::hypot((static_cast<double>(x) / w - 0.66) * w / h, v - 0.44);
        if (far < 0.085) return Tint{1.0, 0.93, 0.70};
        return between({0.10, 0.11, 0.30}, {0.98, 0.56, 0.30}, std::pow(std::min(1.0, v / 0.62), 1.4)) + Tint{1.0, 0.75, 0.35} * (0.35 * std::exp(-9.0 * far));
    });
}

// Each dot from the middle of four, so that edges look smooth
template <class Fn> Picture drawnFinely(int w, int h, const Fn& tint) {  // tint(x, y): at any place
    return drawn(w, h, [&](int x, int y) { return (tint(x + 0.25, y + 0.25) + tint(x + 0.75, y + 0.25) + tint(x + 0.25, y + 0.75) + tint(x + 0.75, y + 0.75)) * 0.25; });
}

// One of Julia's sets: how many steps does a point need until it is far away?
Picture julia(int w, int h) {
    return drawnFinely(w, h, [w, h](double x, double y) {
        double p = 2.9 * (x - 0.5 * w) / w, q = 2.9 * (0.5 * h - y) / w, r = p * p, s = q * q;
        int    n = 0;
        for (; n < 300 && r + s < 256.0; ++n) q = 2.0 * p * q + 0.6, p = r - s - 0.4, r = p * p, s = q * q;
        if (n == 300) return Tint{0.02, 0.02, 0.06};
        const double k = 1.1 * std::sqrt(n + 2.0 - std::log2(std::log2(r + s)));
        return Tint{0.5 + 0.5 * std::sin(k + 3.6), 0.5 + 0.5 * std::sin(k + 4.3), 0.5 + 0.5 * std::sin(k + 5.2)};
    });
}

// Three balls over a board of squares. They mirror each other: each dot is a ray of light, followed backwards.
struct Place {
    double x = 0.0, y = 0.0, z = 0.0;
    Place  operator+(Place o) const { return {x + o.x, y + o.y, z + o.z}; }
    Place  operator-(Place o) const { return {x - o.x, y - o.y, z - o.z}; }
    Place  operator*(double k) const { return {x * k, y * k, z * k}; }
    double in(Place o) const { return x * o.x + y * o.y + z * o.z; }
    Place  one() const { return *this * (1.0 / std::sqrt(in(*this))); }
};
struct Ball {
    Place  at;
    double size;
    Tint   tint;
};
constexpr Ball kBalls[] = {{{0.0, 1.0, 5.2}, 1.0, {0.90, 0.22, 0.20}}, {{-1.25, 0.55, 3.9}, 0.55, {0.20, 0.55, 0.90}}, {{1.15, 0.45, 3.7}, 0.45, {0.95, 0.75, 0.20}}};

double meets(Place from, Place to, const Ball& b) {  // how far away the ray meets the ball (0: it does not)
    const Place  o = from - b.at;
    const double m = o.in(to), c = o.in(o) - b.size * b.size, d = m * m - c;
    return d <= 0.0 || -m - std::sqrt(d) < 1e-6 ? 0.0 : -m - std::sqrt(d);
}
Tint seenAlong(Place from, Place to, int deep) {
    const Ball* ball = nullptr;
    double      far = to.y < -1e-6 ? -from.y / to.y : 1e9;  // (the floor)
    for (const Ball& b : kBalls)
        if (const double t = meets(from, to, b); t > 0.0 && t < far) far = t, ball = &b;
    if (far > 60.0) return between({0.72, 0.82, 0.95}, {0.16, 0.30, 0.62}, std::min(1.0, 1.6 * std::max(0.0, to.y)));
    const Place sun = Place{-0.5, 0.9, -0.6}.one(), at = from + to * far, up = ball ? (at - ball->at).one() : Place{0.0, 1.0, 0.0}, out = at + up * 1e-5;
    bool        shade = false;
    for (const Ball& b : kBalls) shade = shade || meets(out, sun, b) > 0.0;
    const bool   dark  = (static_cast<int>(std::floor(at.x)) + static_cast<int>(std::floor(at.z))) % 2 != 0;
    const Tint   own   = ball ? ball->tint : between(dark ? Tint{0.16, 0.18, 0.22} : Tint{0.92, 0.92, 0.88}, {0.62, 0.72, 0.84}, std::min(1.0, far / 40.0));
    const double light = shade ? 0.0 : std::max(0.0, up.in(sun)), shine = shade || !ball ? 0.0 : std::pow(std::max(0.0, (sun - to).one().in(up)), 60.0);
    Tint         c     = own * (0.25 + 0.75 * light);
    if (deep > 0) c = between(c, seenAlong(out, (to - up * (2.0 * to.in(up))).one(), deep - 1), ball ? 0.30 : 0.12);
    return c + Tint{1.0, 1.0, 1.0} * (0.7 * shine);
}
Picture balls(int w, int h) {
    return drawnFinely(w, h, [w, h](double x, double y) { return seenAlong({0.0, 1.5, -0.6}, Place{(x - 0.5 * w) / w, (0.44 * h - y) / w, 1.25}.one(), 2); });
}

// ---- A logbook -----------------------------------------------------------------------------------------------------------------------------
Sheet logbook() {
    Draft d("Arduino: a logbook on a card", "Once a second the Arduino asks the clock what time it is and the sensor how warm and how damp the air is, and writes a line into the file log.csv. The card takes 512 bytes at a time over SPI: "
                                            "until so many are there, or until the program closes the file, the last ones are in the Arduino's memory alone.\n"
                                            "Try: click U1 and then LOG.CSV: there you see it grow. Save as\xE2\x80\xA6 copies it to your computer, where a spreadsheet opens it. Click the card in the drawing: it comes out, and "
                                            "the sketch says so. Put it in again, and the book goes on. Make it warmer at U3 (Shift and the wheel over it).");
    d.put(Is::Uno, "UNO1", 0, 12).text = R"INO(// A logbook: once a second a line with the time, the temperature and the humidity.
#include <SPI.h>
#include <SD.h>
#include <RTClib.h>
#include <DHT.h>

const int SELECT = 10, SENSOR = 2, LAMP = 4;
RTC_DS3231 rtc;
DHT        dht(SENSOR, DHT22);
bool       ready = false;                // whether the card has been started

void setup() {
  Serial.begin(9600);
  pinMode(LAMP, OUTPUT);
  rtc.begin();
  dht.begin();
}

void loop() {
  static uint32_t last = 0;
  DateTime now = rtc.now();
  if (now.unixtime() == last) return;    // the next second has not begun yet
  last = now.unixtime();
  float celsius = dht.readTemperature(), humidity = dht.readHumidity();

  digitalWrite(LAMP, HIGH);              // as long as it shines the card should stay in
  if (!ready) ready = SD.begin(SELECT);
  File book = SD.open("log.csv", FILE_WRITE);      // it goes on at the end of the file
  if (book) {
    if (book.size() == 0) book.println("time,celsius,humidity");
    char when[] = "YYYY-MM-DD hh:mm:ss";
    book.print(now.toString(when));
    book.print(',');
    book.print(celsius, 1);
    book.print(',');
    book.println(humidity, 1);
    Serial.print(book.size());
    Serial.println(" bytes");
    book.close();                        // only now all of it is on the card
  } else {
    Serial.println("No card!");
    ready = false;                       // the next one has to be started first
  }
  digitalWrite(LAMP, LOW);
}
)INO";
    d.put(Is::SdCard, "U1", 32, 8), d.put(Is::Clock, "U2", -26, 19, 2), d.put(Is::Damp, "U3", 28, 22);
    d.wire("UNO1.12 U1.MISO"), d.wire("UNO1.~11 20,8 20,9 U1.MOSI"), d.wire("UNO1.13 14,6 14,11 U1.SCK"), d.wire("UNO1.~10 12,9 12,13 U1.CS");
    d.wire("U1.VCC 21,5"), d.label("5V", 21, 5, true), d.put(Is::Ground, "", 24, 3, 2);
    d.wire("UNO1.A4 U2.SDA"), d.wire("UNO1.A5 -14,19 -14,20 U2.SCL"), d.wire("U2.VCC -18,16"), d.label("5V", -18, 16), d.wire("U2.GND -18,14"), d.put(Is::Ground, "", -18, 14, 2);
    d.wire("UNO1.2 10,18 10,22 U3.DATA"), d.wire("U3.VCC 21,20"), d.label("5V", 21, 20, true), d.wire("U3.GND 22,24"), d.ground(22, 24);
    d.put(Is::Resistor, "R1", 14, 16, 0, {{"ohms", 330}}), d.put(Is::Led, "D1", 18, 16, 0, {}, "Yellow, 5 mm"), d.wire("UNO1.4 R1.1"), d.ground(20, 16);
    d.label("5V", -8, 9, true), d.wire("UNO1.GND -10,10"), d.ground(-10, 10);
    d.probe("CS", 16, 13), d.probe("lamp", 10, 16);
    d.set("window", 5.0), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

// ---- Pictures ------------------------------------------------------------------------------------------------------------------------------
Sheet slides() {
    Draft d("Pico: pictures from a card", "Three pictures lie on the card as files, and the display shows one after the other. Both hang on the same three wires: each listens only as long as its own wire CS is low. The program reads a picture "
                                          "row by row, for the Pico has no room for a large one, and the lowest row of a .bmp file comes first.\n"
                                          "Try: press S1 for the next one. Click U2 and look at the files. Drop a picture of your own on the card, from a folder of your computer: a .bmp with 24 bits, as Paint saves it, "
                                          "however large. Take the card out with a click on it.");
    d.put(Is::Pico, "PICO1", 0, 12).text = R"PY(# Every picture on the card, one after the other.
import os, struct
import sdcard
from machine import Pin, SPI
from time import sleep_ms
from ST7735 import TFT

spi = SPI(0, baudrate=10_000_000, sck=Pin(18), mosi=Pin(19), miso=Pin(16))
tft = TFT(spi, 20, 21, 22)                    # DC, RES and CS of the display
button = Pin(15, Pin.IN, Pin.PULL_UP)
tft.initr()
tft.rotation(3)                               # it lies on its side
tft.fill(TFT.BLACK)
WIDE, HIGH = tft.size()

def show(path):
    with open(path, "rb") as f:
        start, _, wide, high, _, bits = struct.unpack("<IIiiHH", f.read(30)[10:])
        if bits != 24:
            return print("  it has", bits, "bits for a dot and not 24")
        step = max(wide / WIDE, high / HIGH)              # the whole picture, as large as it fits
        w, h = int(wide / step), int(high / step)
        left, low = (WIDE - w) // 2, (HIGH + h) // 2 - 1
        row, line = bytearray((3 * wide + 3) // 4 * 4), bytearray(2 * w)
        places = [3 * int(x * step) for x in range(w)]
        for y in range(h):
            f.seek(start + len(row) * int(y * step))
            f.readinto(row)
            k = 0
            for x in places:                              # blue, green, red become 5, 6 and 5 bits
                green = row[x + 1]
                line[k] = row[x + 2] & 0xf8 | green >> 5
                line[k + 1] = green << 3 & 0xe0 | row[x] >> 3
                k += 2
            tft.image(left, low - y, left + w - 1, low - y, line)

while True:
    try:
        if "sd" in os.listdir("/"):
            os.umount("/sd")
        os.mount(sdcard.SDCard(spi, Pin(17), baudrate=10_000_000), "/sd")
        while True:
            for name in sorted(os.listdir("/sd")):
                if name.lower().endswith(".bmp"):
                    print(name)
                    tft.fill(TFT.BLACK)
                    show("/sd/" + name)
                    for k in range(40):                   # four seconds, or until somebody presses
                        sleep_ms(100)
                        if not button.value():
                            break
    except OSError as e:
        print("The card does not answer:", e)
        sleep_ms(500)
)PY";
    d.put(Is::Tft, "U1", 34, 0, 3);
    Part& card = d.put(Is::SdCard, "U2", 30, 22, 0, {{"board", 2}});
    card.files.put("balls.bmp", bmpOf(balls(160, 128))), card.files.put("evening.bmp", bmpOf(evening(160, 128))), card.files.put("julia.bmp", bmpOf(julia(160, 128)));
    d.wire("PICO1.GP16 U2.MISO"), d.wire("PICO1.GP17 10,20 10,27 U2.CS"), d.wire("PICO1.GP18 12,18 12,25 U2.SCK"), d.wire("PICO1.GP19 14,17 14,23 U2.MOSI");
    d.wire("12,18 12,3 U1.SCK"), d.wire("14,17 14,1 U1.MOSI"), d.wire("PICO1.GP20 16,16 16,-3 U1.DC"), d.wire("PICO1.GP21 18,15 18,-1 U1.RES"), d.wire("PICO1.GP22 10,13 10,-5 U1.CS");
    d.wire("PICO1.3V3 20,6 20,5 U1.VCC"), d.wire("20,5 20,-7 U1.BL"), d.wire("20,6 20,19 U2.VCC"), d.ground(22, 7), d.put(Is::Ground, "", 22, 17, 2);
    d.put(Is::Button, "S1", -14, 21, 2), d.wire("PICO1.GP15 S1.1"), d.ground(-16, 21), d.wire("-8,4 -10,4"), d.ground(-10, 4);
    d.probe("card", 16, 27), d.probe("display", 14, -5);
    d.set("window", 5.0), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

// ---- A web site ----------------------------------------------------------------------------------------------------------------------------
Sheet site() {
    Draft d("ESP32: a web site on a card", "The ESP32 hands out the files on its card to every browser in the network: the page that shows them lies there, too, in the folder site. What a browser sends, it writes on the card.\n"
                                           "Try: click the ESP32, open Wi-Fi there, and press \"Open its page in the browser\". Look at the picture there, and send a file of your own: then click U1, and find it on the card. Open "
                                           "site/index.html there, change a word, and load the page again in your browser.");
    d.put(Is::Router, "NET1", 30, -6).text = "Lab\n12345678";
    d.put(Is::Esp32, "ESP1", 0, 12, 0, {{"language", 1}}).text = R"INO(// A web site whose pages and pictures lie on a memory card.
#include <WiFi.h>
#include <WebServer.h>
#include <SPI.h>
#include <SD.h>

WebServer server(80);
File      coming;                            // what a browser is sending

// Every file in a folder and in those within it: {"path":"/hello.txt","size":12},...
void list(File folder, String& out) {
  for (File f = folder.openNextFile(); f; f = folder.openNextFile()) {
    if (f.isDirectory()) {
      list(f, out);
    } else {
      if (out.length() > 1) out += ",";
      out += "{\"path\":\"" + String(f.path()) + "\",\"size\":" + String(f.size()) + "}";
    }
  }
}

void takeFile() {                            // it comes in pieces, and this is called for each
  HTTPUpload& part = server.upload();
  if (part.status == UPLOAD_FILE_START) coming = SD.open("/" + part.filename, FILE_WRITE);
  else if (part.status == UPLOAD_FILE_WRITE) coming.write(part.buf, part.currentSize);
  else {
    Serial.printf("%s: %u bytes\n", part.filename.c_str(), part.totalSize);
    coming.close();
  }
}

void setup() {
  Serial.begin(115200);
  if (!SD.begin(5)) Serial.println("There is no card");      // CS is at pin 5
  WiFi.begin("Lab", "12345678");
  while (WiFi.status() != WL_CONNECTED) delay(100);
  server.on("/files", HTTP_GET, []() {
    String all = "[";
    list(SD.open("/"), all);
    server.send(200, "application/json", all + "]");
  });
  server.on("/files", HTTP_POST, []() { server.send(200, "text/plain", "It is on the card"); }, takeFile);
  server.serveStatic("/card/", SD, "/");                     // everything that lies on it
  server.serveStatic("/", SD, "/site/");                     // and its folder "site" is what one gets first
  server.begin();
  Serial.println("Open http://" + WiFi.localIP().toString());
}

void loop() {
  server.handleClient();
}
)INO";
    Part& card = d.put(Is::SdCard, "U1", 30, 12, 0, {{"board", 1}});
    card.files.put("evening.png", pngOf(evening(480, 320)));
    card.files.put("notes/hello.txt", "These words lie on a memory card.\n");
    card.files.put("site/index.html", R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>On the card</title>
<link rel="stylesheet" href="style.css">
</head>
<body>
<main>
<h1>This page lies on a memory card</h1>
<p>An ESP32 reads it from there for you. These files are there, too:</p>
<ul id="files"></ul>
<label>Put a file of yours on it <input type="file" id="mine"></label>
<p id="says"></p>
<img id="look" alt="">
</main>
<script>
const at = id => document.getElementById(id);

async function list() {
  const files = await (await fetch("/files")).json();
  at("files").replaceChildren(...files.map(f => {
    const row = document.createElement("li"), link = document.createElement("a");
    link.textContent = f.path.slice(1);
    link.href = "/card" + encodeURI(f.path);
    if (/\.(bmp|png|jpe?g|gif|svg)$/i.test(f.path))
      link.onclick = e => { e.preventDefault(); at("look").src = link.href; };   // a picture is shown right here
    row.append(link, ` ${f.size.toLocaleString("en")} bytes`);
    return row;
  }));
}

at("mine").onchange = async e => {
  const form = new FormData(), file = e.target.files[0];
  form.append("file", file);
  at("says").textContent = `Sending ${file.name} ...`;
  at("says").textContent = await (await fetch("/files", {method: "POST", body: form})).text();
  list();
};
list();
</script>
</body>
</html>
)HTML");
    card.files.put("site/style.css", R"CSS(* { box-sizing: border-box }
body { margin: 0; min-height: 100vh; display: grid; place-items: center; background: #0f1720; color: #e8eef4; font: 16px/1.5 system-ui, sans-serif }
main { width: min(34rem, 92vw); margin: 2rem 0; padding: 1.8rem; border-radius: 1rem; background: #1a2532 }
h1 { margin: 0; font-size: 1.4rem }
ul { padding: 0; list-style: none; color: #8fa3b8 }
li { padding: .35rem 0; border-top: 1px solid #2c3c4f }
a { color: #ffb454 }
label { color: #8fa3b8 }
input { display: block; margin-top: .4rem; color: #e8eef4 }
img { width: 100%; border-radius: .6rem }
)CSS");
    d.wire("ESP1.D19 16,10 16,11 U1.MISO"), d.wire("ESP1.D23 18,5 18,13 U1.MOSI"), d.wire("ESP1.D18 14,11 14,15 U1.SCK"), d.wire("ESP1.D5 12,12 12,17 U1.CS");
    d.wire("ESP1.3V3 20,19 20,9 U1.VCC"), d.put(Is::Ground, "", 22, 7, 2), d.wire("8,18 10,18"), d.ground(10, 18);
    d.probe("CS", 16, 17);
    d.set("window", 5.0), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

}  // namespace

const std::vector<Example>& cardExamples() {
    static const std::vector<Example> all = {
        {"logbook", "Files on a memory card", "Arduino: a logbook on a card", "Time, warmth and humidity, once a second", logbook},
        {"slides", "Files on a memory card", "Pico: pictures from a card", "Any .bmp that you put on it, on a display", slides},
        {"site", "Files on a memory card", "ESP32: a web site on a card", "Your browser reads its files, and sends some", site},
    };
    return all;
}

}  // namespace ckt
