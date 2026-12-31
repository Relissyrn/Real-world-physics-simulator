// =============================================================================
//  circuit/examples_wifi.cpp  -  ready circuits whose boards talk through the air
// =============================================================================
//  A web page that comes from a board, messages through a broker, a remote control
//  from radio to radio, an eye that another computer looks through, a control panel,
//  and a clock that asks for the time.
// =============================================================================
#include "examples.hpp"
#include "models.hpp"

namespace ckt {

namespace {

constexpr const char* kLab = "Lab\n12345678";  // the network that all of them use

Sheet webPage() {
    Draft d("ESP32: a web page of its own", "The ESP32 is a web server. It joins the router's network, and whoever asks at its address gets the page that lies in its sketch; the page then asks once a second how warm it is, and tells the board when its button is pressed.\n"
                                           "Try: click the ESP32, open Wi-Fi there and press \"Open its page in the browser\": your own browser gets the page from this board. Press the lamp's button on the page. Make it warmer at the purple sensor (Shift and the wheel over it) and watch the curve. "
                                           "In the board's Wi-Fi tab you can read every question and every answer.");
    d.put(Is::Router, "NET1", 0, -9).text = kLab;
    d.put(Is::Esp32, "ESP1", 0, 12, 0, {{"language", 1}}).text = R"INO(// A web page that comes from the ESP32 itself: it shows what the sensor feels, and switches the lamp.
#include <WiFi.h>
#include <WebServer.h>
#include <DHT.h>

const char* NETWORK  = "Lab";
const char* PASSWORD = "12345678";
const int   LAMP = 23, SENSOR = 4;

WebServer server(80);
DHT       dht(SENSOR, DHT22);
bool      lit = false;
float     celsius = NAN, humidity = NAN;

const char PAGE[] PROGMEM = R"html(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><title>ESP32</title>
<style>
*{box-sizing:border-box}
body{margin:0;min-height:100vh;display:grid;place-items:center;background:#0f1720;color:#e8eef4;font:16px system-ui,sans-serif}
main{width:min(26rem,92vw);padding:1.6rem;border-radius:1rem;background:#1a2532}
h1{margin:0 0 1rem;font-size:1rem;font-weight:600;color:#8fa3b8}
b{font-size:3.2rem;font-weight:600}
svg{width:100%;height:7rem;margin:1rem 0;background:#121b26;border-radius:.5rem}
polyline{fill:none;stroke:#ffb454;stroke-width:2;vector-effect:non-scaling-stroke}
button{width:100%;padding:.9rem;border:0;border-radius:.6rem;font:600 1rem system-ui;background:#2c3c4f;color:#e8eef4;cursor:pointer}
button.on{background:#ffd34d;color:#3a2c00}
</style></head><body><main>
<h1>ESP32, served by itself</h1>
<div><b id="t">&ndash;</b> &deg;C &nbsp; <span id="h">&ndash;</span> % humidity</div>
<svg viewBox="0 0 100 40" preserveAspectRatio="none"><polyline id="c"/></svg>
<button id="l">Lamp</button>
</main><script>
const at = id => document.getElementById(id), seen = [];
function show(s) {
  at("l").textContent = s.lit ? "Lamp: on" : "Lamp: off";
  at("l").className = s.lit ? "on" : "";
  if (s.t == null) return;
  at("t").textContent = s.t.toFixed(1);
  at("h").textContent = s.h.toFixed(0);
  seen.push(s.t); if (seen.length > 60) seen.shift();
  const lo = Math.min(...seen) - 1, hi = Math.max(...seen) + 1;
  at("c").setAttribute("points", seen.map((v, i) => `${i * 100 / 59},${40 - 40 * (v - lo) / (hi - lo)}`).join(" "));
}
const ask = (path, how) => fetch(path, how).then(r => r.json()).then(show).catch(() => {});
at("l").onclick = () => ask("/lamp", {method: "POST"});
setInterval(() => ask("/state"), 1000);
ask("/state");
</script></body></html>)html";

String number(float x) { return isnan(x) ? "null" : String(x, 1); }
void tell() {
  server.send(200, "application/json", "{\"t\":" + number(celsius) + ",\"h\":" + number(humidity) + ",\"lit\":" + (lit ? "true" : "false") + "}");
}

void setup() {
  Serial.begin(115200);
  pinMode(LAMP, OUTPUT);
  dht.begin();
  celsius = dht.readTemperature();
  humidity = dht.readHumidity();
  WiFi.begin(NETWORK, PASSWORD);
  while (WiFi.status() != WL_CONNECTED) {
    delay(200);
    Serial.print(".");
  }
  Serial.println("\nOpen http://" + WiFi.localIP().toString());
  server.on("/", []() { server.send_P(200, "text/html", PAGE); });
  server.on("/state", tell);
  server.on("/lamp", HTTP_POST, []() {
    lit = !lit;
    digitalWrite(LAMP, lit);
    Serial.println(lit ? "The lamp is on" : "The lamp is off");
    tell();
  });
  server.begin();
}

void loop() {
  server.handleClient();
  static unsigned long last = 0;
  if (millis() - last > 2000) {
    last = millis();
    celsius = dht.readTemperature();
    humidity = dht.readHumidity();
  }
}
)INO";
    d.put(Is::Damp, "U1", 22, 15), d.wire("ESP1.D4 U1.DATA"), d.wire("ESP1.3V3 12,19 12,13 U1.VCC"), d.wire("U1.GND 15,17"), d.ground(15, 17);
    d.put(Is::Resistor, "R1", 18, 5, 0, {{"ohms", 220}}), d.put(Is::Led, "D1", 24, 5, 0, {}, "Yellow, 5 mm");
    d.wire("ESP1.D23 R1.1"), d.wire("R1.2 D1.A"), d.wire("D1.K 28,5"), d.ground(28, 5), d.wire("ESP1.GND -10,18"), d.ground(-10, 18);
    d.probe("lamp", 12, 5), d.probe("DATA", 14, 15);
    d.set("window", 5.0), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

Sheet messages() {
    Draft d("Three boards talk over MQTT", "None of the three knows the others. The Pico W measures how warm the room is and tells it to the router's broker, under the topic room/temperature. Whoever has asked for that topic hears it: the Raspberry Pi, which decides whether to heat, and the ESP32, which shows it "
                                          "and switches the heater (the red LED). One program is MicroPython, one Python, one C++.\n"
                                          "Try: make the room colder at the purple sensor, to less than 20.7 degrees (Shift and the wheel over it), and watch how the news goes around. Click the router: there stands every message. Switch the router off for a while and on again: all three find back by themselves.");
    d.put(Is::Router, "NET1", 12, -3).text = kLab;
    d.put(Is::PiZero, "PI1", -20, 0).text = R"PY(# The Raspberry Pi decides: it hears how warm the room is, and says whether to heat.
import paho.mqtt.client as mqtt

WANTED = 21.0
heating = None

def connected(client, userdata, flags, reason, properties):
    print("Connected with the broker:", reason)
    client.subscribe("room/temperature")

def heard(client, userdata, message):
    global heating
    celsius = float(message.payload)
    cold = celsius < WANTED + (0.3 if heating else -0.3)    # so it does not switch on and off all the time
    if cold != heating:
        heating = cold
        client.publish("heater", "on" if heating else "off", retain=True)
        print(f"{celsius:.1f} degrees: heater", "on" if heating else "off")

client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
client.on_connect, client.on_message = connected, heard
client.connect("192.168.1.1", keepalive=10)                 # so often it asks whether the broker is still there
client.loop_forever()                                       # it also connects again when the network was away
)PY";
    d.put(Is::PicoW, "PICO1", -20, 26, 4).text = R"PY(# The Pico W measures the room, and tells everybody who wants to know.
import network, time
from machine import Pin, I2C
from bme280 import BME280
from umqtt.simple import MQTTClient

wlan = network.WLAN(network.STA_IF)
wlan.active(True)
sensor = BME280(i2c=I2C(0, sda=Pin(20), scl=Pin(21)))
led = Pin("LED", Pin.OUT)
broker = MQTTClient("pico", "192.168.1.1")     # the router passes messages on

def join():
    while not wlan.isconnected():
        wlan.connect("Lab", "12345678")
        for _ in range(50):
            if wlan.isconnected():
                break
            time.sleep(0.1)
    print("In the network as", wlan.ifconfig()[0])
    broker.connect()

while True:
    if not wlan.isconnected():                 # at the beginning, and when the network was away
        join()
    celsius, _, damp = sensor.values           # "21.40C", "1013.20hPa", "45.00%"
    broker.publish("room/temperature", celsius[:-1], retain=True)
    broker.publish("room/humidity", damp[:-1], retain=True)
    led.toggle()
    time.sleep(2)
)PY";
    d.put(Is::Climate, "U1", -42, 29, 4, {{"celsius", 21.4}});
    d.wire("PICO1.3V3 -33,20 -33,26 U1.VCC"), d.wire("PICO1.GP21 -31,29 -31,30 U1.SCL"), d.wire("PICO1.GP20 -30,30 -30,32 U1.SDA"), d.wire("U1.GND -36,28"), d.ground(-36, 28), d.wire("PICO1.GND -10,18"), d.ground(-10, 18);
    d.put(Is::Esp32, "ESP1", 12, 26, 0, {{"language", 1}}).text = R"INO(// The ESP32 shows what the others say, and switches the heater when it is told to.
#include <WiFi.h>
#include <PubSubClient.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

const int HEATER = 23;

Adafruit_SSD1306 screen(128, 64, &Wire, -1);
WiFiClient   wifi;
PubSubClient mqtt(wifi);
float celsius = NAN, damp = NAN;
bool  heating = false;

void show() {
  screen.clearDisplay();
  screen.setCursor(4, 6);
  screen.setTextSize(3);
  if (isnan(celsius)) screen.print("--.-");
  else screen.print(celsius, 1);
  screen.setTextSize(2);
  screen.print(" C");
  screen.setTextSize(1);
  screen.setCursor(4, 38);
  if (!isnan(damp)) screen.printf("Humidity %.0f %%", damp);
  screen.setCursor(4, 52);
  screen.print(heating ? "Heater on" : "Heater off");
  screen.display();
}

void heard(char* topic, byte* payload, unsigned int length) {
  String text;
  for (unsigned int i = 0; i < length; i++) text += (char)payload[i];
  if (strcmp(topic, "room/temperature") == 0) celsius = text.toFloat();
  if (strcmp(topic, "room/humidity") == 0) damp = text.toFloat();
  if (strcmp(topic, "heater") == 0) {
    heating = text == "on";
    digitalWrite(HEATER, heating);
  }
  show();
}

void setup() {
  Serial.begin(115200);
  pinMode(HEATER, OUTPUT);
  screen.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  screen.setTextColor(SSD1306_WHITE);
  show();
  WiFi.begin("Lab", "12345678");
  mqtt.setServer("192.168.1.1", 1883);
  mqtt.setCallback(heard);
}

void loop() {
  if (!mqtt.connected()) {
    if (WiFi.status() == WL_CONNECTED && mqtt.connect("esp32")) {
      Serial.println("Connected with the broker");
      mqtt.subscribe("room/#");
      mqtt.subscribe("heater");
    } else {
      delay(500);
    }
  }
  mqtt.loop();
}
)INO";
    d.put(Is::Oled, "U2", 36, 30, 4), d.wire("ESP1.D22 35,20 U2.SCL"), d.wire("ESP1.D21 33,23 U2.SDA");
    d.wire("U2.VCC 37,21"), d.label("3V3", 37, 21), d.wire("U2.GND 39,23 43,23"), d.ground(43, 23), d.wire("ESP1.3V3 23,33"), d.label("3V3", 23, 33), d.wire("ESP1.GND 2,32"), d.ground(2, 32);
    d.put(Is::Resistor, "R1", 28, 15, 0, {{"ohms", 220}}), d.put(Is::Led, "D1", 34, 15);
    d.wire("ESP1.D23 23,19 23,15 R1.1"), d.wire("R1.2 D1.A"), d.wire("D1.K 38,15"), d.ground(38, 15);
    d.probe("heater", 25, 15), d.probe("SCL", 27, 20), d.probe("SDA", 25, 23);
    d.set("window", 5.0), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

Sheet remote() {
    Draft d("ESP32: a remote control", "Two boards and no network at all: with ESP-NOW one radio calls the other by its number. Thirty times a second the left one sends how far its knob is turned and whether its button is down, four bytes each time, and the servo on the right follows.\n"
                                      "Try: turn the knob RV1 (Shift and the wheel). Hold the button S1 down: the lamp on the right shines. Move the right board away: click it, open Board and turn the metres up. At 200 m its voice becomes thin, at 260 m it is lost; the servo goes back to the middle, and the light on the left "
                                      "board, which says that a message has arrived, goes out.");
    d.put(Is::Esp32, "ESP1", 0, 10, 0, {{"language", 1}}).text = R"INO(// The remote control: how far the knob is turned goes from radio to radio, 30 times a second. No router is needed (ESP-NOW).
#include <WiFi.h>
#include <esp_now.h>

const int KNOB = 34, BUTTON = 27, LED = 2;
uint8_t other[] = {0x24, 0x6F, 0x28, 0x00, 0x00, 0x8E};   // the number of the other one's radio: its tab Wi-Fi tells it

struct Message { int16_t angle; bool pressed; };          // both sketches have to agree on this

void sent(const wifi_tx_info_t*, esp_now_send_status_t status) {
  digitalWrite(LED, status == ESP_NOW_SEND_SUCCESS);      // lit: the other one has got it
}

void setup() {
  Serial.begin(115200);
  pinMode(LED, OUTPUT);
  pinMode(BUTTON, INPUT_PULLUP);
  WiFi.mode(WIFI_STA);
  esp_now_init();
  esp_now_register_send_cb(sent);
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, other, 6);
  esp_now_add_peer(&peer);
}

void loop() {
  Message m;
  m.angle = map(analogRead(KNOB), 0, 4095, 0, 180);
  m.pressed = digitalRead(BUTTON) == LOW;
  esp_now_send(other, (const uint8_t*)&m, sizeof(m));
  delay(33);
}
)INO";
    d.put(Is::Pot, "RV1", -18, 6, 5, {{"turn", 70}}), d.wire("RV1.wiper ESP1.D34"), d.wire("RV1.2 -18,3"), d.wire("RV1.1 -21,8");
    d.put(Is::Button, "S1", -18, 12), d.wire("S1.2 ESP1.D27"), d.wire("S1.1 -22,12"), d.ground(-22, 12);
    d.wire("ESP1.GND -10,16"), d.ground(-10, 16);
    d.put(Is::Esp32, "ESP2", 34, 10, 0, {{"language", 1}}).text = R"INO(// The other end: a servo follows the knob. When nothing comes any more, it goes to the middle.
#include <WiFi.h>
#include <esp_now.h>
#include <ESP32Servo.h>

const int LAMP = 23, SERVO = 18;
struct Message { int16_t angle; bool pressed; };

Servo servo;
volatile unsigned long last = 0;
Message now = {90, false};

void got(const esp_now_recv_info_t* from, const uint8_t* data, int length) {
  if (length != sizeof(Message)) return;
  memcpy(&now, data, sizeof(now));
  if (last == 0) Serial.printf("I hear %02x:%02x, with %d dBm\n", from->src_addr[4], from->src_addr[5], from->rx_ctrl->rssi);
  last = millis();
}

void setup() {
  Serial.begin(115200);
  pinMode(LAMP, OUTPUT);
  servo.attach(SERVO, 500, 2500);
  WiFi.mode(WIFI_STA);
  esp_now_init();
  esp_now_register_recv_cb(got);
}

void loop() {
  if (last && millis() - last > 500) {
    Serial.println("Nothing more to hear");
    now = {90, false};
    last = 0;
  }
  servo.write(now.angle);
  digitalWrite(LAMP, now.pressed);
  delay(20);
}
)INO";
    d.put(Is::Servo, "M1", 56, 10), d.wire("ESP2.D18 M1.signal"), d.wire("M1.+ 50,10"), d.label("5V", 50, 10, true), d.wire("M1.- 51,11"), d.ground(51, 11);
    d.wire("ESP2.VIN 24,17"), d.label("5V", 24, 17, true), d.wire("42,16 44,16"), d.ground(44, 16);
    d.put(Is::Resistor, "R1", 48, 3, 0, {{"ohms", 220}}), d.put(Is::Led, "D1", 54, 3, 0, {}, "Yellow, 5 mm");
    d.wire("ESP2.D23 R1.1"), d.wire("R1.2 D1.A"), d.wire("D1.K 58,3"), d.ground(58, 3);
    d.label("3V3", -18, 3), d.ground(-21, 8), d.wire("ESP1.3V3 10,17"), d.label("3V3", 10, 17);
    d.probe("knob", -12, 6), d.probe("servo", 46, 9);
    d.set("window", 0.1), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

constexpr const char* kThree = "k70 -190,-250 -120,-310 -10,-335 100,-305 160,-225 140,-130 60,-60 -50,-30\nk70 -50,-30 80,-10 170,60 190,160 140,260 30,325 -90,320 -190,260";

Sheet eye() {
    Draft d("An eye for another computer", "The small ESP32-CAM only looks: whoever asks for /picture.jpg gets the picture of that moment. The Raspberry Pi has no camera, but a network that reads digits. It asks for one picture after the other, over the air, and says what it sees.\n"
                                          "Try: press Clear on the camera and write another digit on its sheet with the mouse. Click the ESP32-CAM, open Wi-Fi and press \"Open its page in the browser\": there you see what it sees, moving, while the Raspberry Pi goes on reading. Put the ESP32-CAM 100 m away from the router "
                                          "(Board, metres) and look how the pictures become slow.");
    d.put(Is::Router, "NET1", 36, -3).text = kLab;
    d.put(Is::EspCam, "ESP1", 0, 5, 0, {{"language", 1}}).text = R"INO(// The ESP32-CAM is an eye for everybody in its network: one picture at /picture.jpg, moving ones at port 81.
#include <WiFi.h>
#include <esp_camera.h>
#include <esp_http_server.h>
#define CAMERA_MODEL_AI_THINKER
#include "camera_pins.h"

const char PAGE[] = "<!doctype html><title>ESP32-CAM</title><style>body{margin:0;min-height:100vh;display:grid;place-items:center;background:#111}"
                    "img{width:min(96vw,128vh)}</style><img id=p><script>p.src=location.protocol+'//'+location.hostname+':81/stream'</script>";

esp_err_t page(httpd_req_t* r) {
  return httpd_resp_send(r, PAGE, HTTPD_RESP_USE_STRLEN);
}

esp_err_t picture(httpd_req_t* r) {
  camera_fb_t* fb = esp_camera_fb_get();
  if (!fb) return httpd_resp_send_500(r);
  httpd_resp_set_type(r, "image/jpeg");
  esp_err_t e = httpd_resp_send(r, (const char*)fb->buf, fb->len);
  esp_camera_fb_return(fb);
  return e;
}

// One picture after the other in an answer that never ends: browsers show it as a film
esp_err_t stream(httpd_req_t* r) {
  httpd_resp_set_type(r, "multipart/x-mixed-replace;boundary=next");
  esp_err_t e = ESP_OK;
  while (e == ESP_OK) {
    camera_fb_t* fb = esp_camera_fb_get();
    if (!fb) return ESP_FAIL;
    char head[80];
    int n = snprintf(head, sizeof(head), "\r\n--next\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n", fb->len);
    e = httpd_resp_send_chunk(r, head, n);
    if (e == ESP_OK) e = httpd_resp_send_chunk(r, (const char*)fb->buf, fb->len);
    esp_camera_fb_return(fb);
  }
  return e;
}

void serve(int port, int control, const char* path, esp_err_t (*what)(httpd_req_t*), const char* path2 = nullptr, esp_err_t (*what2)(httpd_req_t*) = nullptr) {
  httpd_handle_t server = nullptr;
  httpd_config_t c = HTTPD_DEFAULT_CONFIG();
  c.server_port = port;
  c.ctrl_port = control;
  if (httpd_start(&server, &c) != ESP_OK) return;
  httpd_uri_t one = {.uri = path, .method = HTTP_GET, .handler = what, .user_ctx = nullptr};
  httpd_register_uri_handler(server, &one);
  if (!path2) return;
  httpd_uri_t two = {.uri = path2, .method = HTTP_GET, .handler = what2, .user_ctx = nullptr};
  httpd_register_uri_handler(server, &two);
}

void setup() {
  Serial.begin(115200);
  camera_config_t c = {};
  c.pin_pwdn = PWDN_GPIO_NUM;   c.pin_reset = RESET_GPIO_NUM;  c.pin_xclk = XCLK_GPIO_NUM;
  c.pin_sccb_sda = SIOD_GPIO_NUM;  c.pin_sccb_scl = SIOC_GPIO_NUM;
  c.pin_d0 = Y2_GPIO_NUM;  c.pin_d1 = Y3_GPIO_NUM;  c.pin_d2 = Y4_GPIO_NUM;  c.pin_d3 = Y5_GPIO_NUM;
  c.pin_d4 = Y6_GPIO_NUM;  c.pin_d5 = Y7_GPIO_NUM;  c.pin_d6 = Y8_GPIO_NUM;  c.pin_d7 = Y9_GPIO_NUM;
  c.pin_vsync = VSYNC_GPIO_NUM;  c.pin_href = HREF_GPIO_NUM;  c.pin_pclk = PCLK_GPIO_NUM;
  c.xclk_freq_hz = 20000000;  c.ledc_timer = LEDC_TIMER_0;  c.ledc_channel = LEDC_CHANNEL_0;
  c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = FRAMESIZE_QVGA;                      // 320 x 240
  c.jpeg_quality = 12;
  c.fb_count = 2;  c.fb_location = CAMERA_FB_IN_PSRAM;  c.grab_mode = CAMERA_GRAB_LATEST;
  if (esp_camera_init(&c) != ESP_OK) {
    Serial.println("No camera");
    return;
  }
  WiFi.begin("Lab", "12345678");
  while (WiFi.status() != WL_CONNECTED) delay(200);
  Serial.println("http://" + WiFi.localIP().toString());
  serve(80, 32768, "/", page, "/picture.jpg", picture);
  serve(81, 32769, "/stream", stream);
}

void loop() { delay(1000); }
)INO";
    d.put(Is::Camera, "CAM1", 0, 23, 0, {{"camera", 3}}).text = kThree;
    d.wire("ESP1.CAM CAM1.CSI"), d.wire("ESP1.GND -10,2"), d.ground(-10, 2);
    Part& p = d.put(Is::Pi5, "PI1", 36, 20, 4);
    p.files.put("digits.tflite", modelNamed("digits.tflite"));
    p.text = R"PY(# The Raspberry Pi has no camera. It asks the ESP32-CAM for pictures, and a neural network reads the digit on them.
import time
import cv2
import numpy as np
import requests
from luma.core.interface.serial import i2c
from luma.core.render import canvas
from luma.oled.device import ssd1306
from PIL import ImageFont
from tflite_runtime.interpreter import Interpreter

network = Interpreter("digits.tflite")
network.allocate_tensors()
first, last = network.get_input_details()[0], network.get_output_details()[0]
step, zero = first["quantization"]             # it reckons with 8 bits: which of its numbers means 0, and how large a step is

eye = requests.Session()                      # one conversation for all pictures: it is quicker than a call for each
screen = ssd1306(i2c(port=1, address=0x3C))
large = ImageFont.load_default(58)

def look():
    """The newest picture of the ESP32-CAM: how light each dot is. It comes as a JPEG file."""
    jpeg = eye.get("http://192.168.1.141/picture.jpg", timeout=5).content
    return cv2.imdecode(np.frombuffer(jpeg, np.uint8), cv2.IMREAD_GRAYSCALE)

def digit_in(grey):
    """The ink, 20 dots high or wide, in the middle of 28 x 28 dots: so the network has seen digits while it learned."""
    grey = cv2.medianBlur(grey, 5)
    if int(grey.max()) - int(grey.min()) < 60:
        return None                            # an empty sheet
    ink = cv2.threshold(grey, 0, 255, cv2.THRESH_BINARY_INV | cv2.THRESH_OTSU)[1]
    x, y, w, h = cv2.boundingRect(ink)
    size = max(w, h)
    to = max(1, round(20 * w / size)), max(1, round(20 * h / size))
    picture = np.zeros((28, 28), np.float32)
    left, top = (28 - to[0]) // 2, (28 - to[1]) // 2
    picture[top:top + to[1], left:left + to[0]] = cv2.resize(ink[y:y + h, x:x + w], to, interpolation=cv2.INTER_AREA) / 255
    return picture

said = None
while True:
    try:
        picture = digit_in(look())
    except requests.RequestException:          # it is not there yet, or not any more
        print("The ESP32-CAM does not answer")
        time.sleep(1)
        continue
    chances = np.zeros(10)
    if picture is not None:
        network.set_tensor(first["index"], np.round(picture / step + zero).astype(np.int8).reshape(first["shape"]))
        start = time.perf_counter()
        network.invoke()
        took = time.perf_counter() - start
        chances = (network.get_tensor(last["index"])[0].astype(int) + 128) / 256
    best = int(chances.argmax()) if chances.max() > 0.5 else None
    with canvas(screen) as draw:
        draw.text((6, -4), "?" if best is None else str(best), font=large, fill="white")
        for k, p in enumerate(chances):
            draw.text((50 + 8 * k, 53), str(k), fill="white")
            draw.rectangle((50 + 8 * k, 50 - 48 * p, 54 + 8 * k, 50), fill="white")
    if best != said:
        said = best
        print("Nothing that I know" if best is None else f"{best}: {100 * chances[best]:.0f} % sure, after {1000 * took:.2f} ms")
)PY";
    d.put(Is::Oled, "U1", 64, 20), d.wire("PI1.GPIO2 50,11 50,8 67,8 U1.SDA"), d.wire("PI1.GPIO3 52,12 52,9 65,9 U1.SCL");
    d.label("3V3", 44, 10), d.wire("U1.VCC 63,11"), d.label("3V3", 63, 11, true), d.wire("U1.GND 61,12 55,12"), d.ground(55, 12), d.wire("44,14 46,14"), d.ground(46, 14);
    d.probe("SCL", 52, 10), d.probe("SDA", 50, 9);
    d.set("window", 0.5), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

Sheet panel() {
    Draft d("Raspberry Pi: a control panel", "The Raspberry Pi serves a page with two sliders, made with Flask in twenty lines and a page of its own. Whoever opens it moves the servo and the light. A Pico W with a knob does the same without a page: it sends the Raspberry Pi what the page would send.\n"
                                             "Try: click the Raspberry Pi, open Wi-Fi and press \"Open its page in the browser\". Push the sliders there and watch the servo here. Then turn the knob RV1 (Shift and the wheel): the page follows. The scope shows what the pins do: the servo is told by the length of a pulse, the light by how long it is on.");
    d.put(Is::Router, "NET1", -17, -7).text = kLab;
    d.put(Is::Pi4, "PI1", 0, 12).text = R"PY(# A control panel: whoever is in the network can open it in a browser, and move the arm and the light there.
from flask import Flask, jsonify, request
from gpiozero import AngularServo, PWMLED

lamp = PWMLED(18)
arm = AngularServo(12, min_angle=-90, max_angle=90, min_pulse_width=0.0005, max_pulse_width=0.0025)
arm.angle = 0

app = Flask(__name__)

PAGE = """<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><title>Raspberry Pi</title>
<style>
*{box-sizing:border-box}
body{margin:0;min-height:100vh;display:grid;place-items:center;background:#101418;color:#e6ebf0;font:16px system-ui,sans-serif}
main{width:min(28rem,92vw);padding:1.6rem;border-radius:1rem;background:#1b2229}
h1{margin:0 0 1.2rem;font-size:1rem;font-weight:600;color:#93a1b0}
label{display:flex;justify-content:space-between;margin-top:1.2rem}
input{width:100%;margin:.6rem 0 0;accent-color:#4ea1ff}
svg{display:block;width:100%;height:9rem}
</style></head><body><main>
<h1>Raspberry Pi, served by Flask</h1>
<svg viewBox="-100 -84 200 92"><path d="M-70 0A70 70 0 0 1 70 0" fill="none" stroke="#33404d" stroke-width="6"/>
<circle id="glow" r="16" fill="#ffd34d" opacity="0"/><line id="hand" y2="-64" stroke="#4ea1ff" stroke-width="6" stroke-linecap="round"/></svg>
<label>Arm <b id="armText"></b></label><input id="arm" type="range" min="-90" max="90">
<label>Light <b id="lampText"></b></label><input id="lamp" type="range" min="0" max="100">
</main><script>
const at = id => document.getElementById(id);
let held = null;                                     // the slider in the hand: it must not jump back
function show(s) {
  for (const k of ["arm", "lamp"]) if (held !== k) at(k).value = s[k];
  at("armText").textContent = s.arm + "\\u00b0";
  at("lampText").textContent = s.lamp + " %";
  at("hand").setAttribute("transform", `rotate(${s.arm})`);
  at("glow").setAttribute("opacity", s.lamp / 100);
}
const ask = body => fetch("/state", body && {method: "POST", headers: {"Content-Type": "application/json"}, body: JSON.stringify(body)})
  .then(r => r.json()).then(show).catch(() => {});
for (const k of ["arm", "lamp"]) {
  at(k).onpointerdown = () => held = k;
  at(k).onpointerup = () => held = null;
  at(k).oninput = () => ask({[k]: +at(k).value});
}
setInterval(ask, 500);
ask();
</script></body></html>"""

@app.get("/")
def page():
    return PAGE

@app.route("/state", methods=["GET", "POST"])
def state():
    if request.method == "POST":
        wish = request.get_json()
        if "arm" in wish:
            arm.angle = max(-90, min(90, float(wish["arm"])))
        if "lamp" in wish:
            lamp.value = max(0, min(100, float(wish["lamp"]))) / 100
    return jsonify(arm=round(arm.angle), lamp=round(100 * lamp.value))

app.run(host="0.0.0.0", port=5000)                   # 0.0.0.0: for everybody in the network, not only for itself
)PY";
    d.put(Is::Resistor, "R1", 16, 7, 0, {{"ohms", 100}}), d.put(Is::Led, "D1", 22, 7, 0, {}, "Yellow, 5 mm");
    d.wire("PI1.GPIO18 R1.1"), d.wire("R1.2 D1.A"), d.wire("D1.K 26,7"), d.ground(26, 7);
    d.put(Is::Servo, "M1", 24, 18), d.wire("PI1.GPIO12 M1.signal"), d.wire("M1.+ 18,18"), d.label("5V", 18, 18, true), d.wire("M1.- 19,19"), d.ground(19, 19);
    d.wire("PI1.5V 10,2"), d.label("5V", 10, 2), d.wire("PI1.GND 11,4"), d.ground(11, 4);
    d.put(Is::PicoW, "PICO1", -34, 12, 4).text = R"PY(# A Pico W with a knob: it asks the Raspberry Pi's panel for the arm, as a browser does.
import network, time, urequests
from machine import ADC

wlan = network.WLAN(network.STA_IF)
wlan.active(True)
wlan.connect("Lab", "12345678")
while not wlan.isconnected():
    time.sleep(0.2)

knob = ADC(26)
last = None
while True:
    angle = round(knob.read_u16() / 65535 * 180 - 90)
    if last is None or abs(angle - last) > 2:        # only when somebody has turned it
        try:
            answer = urequests.post("http://192.168.1.101:5000/state", json={"arm": angle})
            print(angle, "->", answer.json())
            answer.close()
            last = angle
        except OSError as mistake:                   # the panel may not be there yet
            print(mistake)
            time.sleep(1)
    time.sleep(0.05)
)PY";
    d.put(Is::Pot, "RV1", -52, 11, 5), d.wire("RV1.wiper PICO1.GP26"), d.wire("RV1.2 -52,8"), d.wire("RV1.1 -52,14"), d.label("3V3", -52, 8), d.ground(-52, 14);
    d.wire("PICO1.3V3 -44,6"), d.label("3V3", -44, 6, true), d.wire("PICO1.GND -24,4"), d.ground(-24, 4);
    d.probe("light", 12, 7), d.probe("arm", 14, 17);
    d.set("window", 0.1), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

Sheet timeKeeper() {
    Draft d("ESP32: a clock that sets itself", "Nobody has to set this clock. When it is switched on it asks a time server (NTP) in the network, and the ESP32 goes on counting from there. The program names the zone it is in, with the rules for summer time.\n"
                                               "Try: click the ESP32 and open Program: what it prints stands below. Change the zone: \"EST5EDT,M3.2.0,M11.1.0\" is New York, \"JST-9\" is Tokyo, and press Run. Click the router and switch it off before you start the program again: without a network there are only dashes. "
                                               "In the lab it is always noon in Greenwich on 1 January 2026 when the circuit begins.");
    d.put(Is::Router, "NET1", 10, -7).text = kLab;
    d.put(Is::Esp32, "ESP1", 0, 12, 0, {{"language", 1}}).text = R"INO(// A clock that sets itself: the time comes over the network.
#include <WiFi.h>
#include <TM1637Display.h>
#include <time.h>

TM1637Display digits(22, 21);                      // CLK, DIO

void setup() {
  Serial.begin(115200);
  digits.setBrightness(5);
  WiFi.begin("Lab", "12345678");
  // The zone of Berlin: an hour ahead of Greenwich, from the last Sunday in March to the last one in October two
  configTzTime("CET-1CEST,M3.5.0,M10.5.0/3", "pool.ntp.org");
}

void loop() {
  static bool told = false;
  struct tm now;
  if (getLocalTime(&now, 200)) {
    if (!told) Serial.println(&now, "It is %H:%M:%S on %A, %d %B %Y");
    told = true;
    digits.showNumberDecEx(100 * now.tm_hour + now.tm_min, now.tm_sec % 2 ? 0x40 : 0, true);  // 0x40: the colon
  } else {
    const uint8_t dashes[] = {SEG_G, SEG_G, SEG_G, SEG_G};
    digits.setSegments(dashes);
  }
  delay(100);
}
)INO";
    d.put(Is::Digits4, "U1", 26, 10), d.wire("ESP1.D22 12,6 12,7 U1.CLK"), d.wire("ESP1.D21 U1.DIO"), d.wire("ESP1.3V3 14,19 14,11 U1.VCC"), d.wire("U1.GND 16,13"), d.ground(16, 13);
    d.wire("ESP1.GND -10,18"), d.ground(-10, 18);
    d.probe("CLK", 14, 7), d.probe("DIO", 11, 9);
    d.set("window", 1.0), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

}  // namespace

const std::vector<Example>& wifiExamples() {
    static const std::vector<Example> all = {
        {"web", "Wi-Fi", "ESP32: a web page of its own", "Your browser opens it, a lamp obeys it", webPage},
        {"mqtt", "Wi-Fi", "Three boards talk over MQTT", "Pico W, Raspberry Pi, ESP32: a thermostat", messages},
        {"eye", "Wi-Fi", "An eye for another computer", "An ESP32-CAM sees, a Raspberry Pi reads", eye},
        {"panel", "Wi-Fi", "Raspberry Pi: a control panel", "Flask, two sliders, a servo, a light", panel},
        {"remote", "Wi-Fi", "ESP32: a remote control", "ESP-NOW: from radio to radio, no router", remote},
        {"time", "Wi-Fi", "ESP32: a clock that sets itself", "It asks a time server", timeKeeper},
    };
    return all;
}

}  // namespace ckt
