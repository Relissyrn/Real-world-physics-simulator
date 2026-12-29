// =============================================================================
//  circuit/examples_networks.cpp  -  ready circuits whose computers run neural networks
// =============================================================================
#include "boards.hpp"
#include "examples.hpp"
#include "models.hpp"

namespace ckt {

namespace {

// ---- The network that ppo_train.exe has trained, at a pendulum with real motors ------------------------------------------------
Sheet balance() {
    Draft d("Raspberry Pi: a network that balances", "The network that rl/ppo_train.exe has trained in the simulator, policy.onnx, runs here on a Raspberry Pi and has to do with real electronics: two motors "
                                                                    "with windings behind two bridges, 24 V that are switched on and off, and two magnetic sensors that tell the angles over SPI.\n"
                                                                    "500 times a second the program reads the sensors, works out how fast the arms turn, and sets both motors' voltages; 50 times a second the network says "
                                                                    "which torques it wants.\n"
                                                                    "Try: take a ball with the mouse and pull. The arms fall, and some seconds later it has swung them up again. A lower ball of 1.3 kg does not trouble it "
                                                                    "either; with 2 kg, or with 15 V at V1, the motors are too weak for what it has learnt.");
    Part& p = d.put(Is::Pi5, "PI1", 10, 13);
    p.text  = R"PY(# A neural network swings a double pendulum up and balances it.
import math, time
import numpy as np
import onnxruntime as ort
import spidev
from gpiozero import Motor

SUPPLY = 24.0                    # volts at the bridges
OHMS   = 0.42                    # of a motor and its bridge
KT     = 1.0                     # N m for each ampere, and volts for each rad/s
TORQUE = np.array([15.0, 10.0])  # N m: what the network means by 1

class Joint:
    """A motor behind an H-bridge, and an AS5048A that tells its angle."""
    def __init__(self, select, forward, backward):
        self.spi = spidev.SpiDev(0, select)
        self.spi.max_speed_hz, self.spi.mode = 4000000, 1
        self.motor = Motor(forward, backward)
        self.motor.forward_device.frequency = self.motor.backward_device.frequency = 1000
        self.read()
        self.angle, self.speed, self.torque = self.read(), 0.0, 0.0

    def read(self):
        a, b = self.spi.xfer2([0xFF, 0xFF])    # asks for the angle; what comes back is the one that was asked for last time
        return ((a & 0x3F) << 8 | b) * 2 * math.pi / 16384

    def step(self, dt):
        # The sensor's answer is from the last step. How far off it was then corrects the angle and the speed, and with them
        # the arm is followed to where it is by now.
        off = (self.read() - self.angle + math.pi) % (2 * math.pi) - math.pi
        self.speed += 0.09 * off / dt
        self.angle += 0.5 * off + self.speed * dt
        # A torque needs a current; the voltage for it has to overcome what the turning motor makes itself.
        volts = OHMS * self.torque / KT + KT * self.speed
        self.motor.value = max(-1.0, min(1.0, volts / SUPPLY))

network = ort.InferenceSession("policy.onnx")
shoulder, elbow = Joint(0, 12, 16), Joint(1, 20, 21)
start = last = time.perf_counter()
count, stood = 0, None

while True:
    time.sleep(max(0.0, start + 0.002 * count - time.perf_counter()))
    now = time.perf_counter()
    dt, last, count = max(1e-4, now - last), now, count + 1
    shoulder.step(dt), elbow.step(dt)
    if count % 10:
        continue
    a, wa = shoulder.angle, shoulder.speed     # of the upper arm, and of the lower one, against the vertical
    b, wb = a + elbow.angle, wa + elbow.speed
    seen = np.array([[math.cos(a), math.sin(a), math.cos(b), math.sin(b), wa, wb]], dtype=np.float32)
    wants = network.run(["action"], {"observation": seen})[0][0]
    shoulder.torque, elbow.torque = np.clip(wants, -1, 1) * TORQUE
    if math.cos(a) > -0.985 or math.cos(b) > -0.985:
        stood = None
    elif stood is None:
        stood = now
    if count % 500 == 0:
        print(f"{now - start:5.1f} s:", "swings" if stood is None else f"upright for {now - stood:.1f} s")
)PY";
    d.put(Is::Pendulum, "DP1", 60, 13);
    d.put(Is::Bridge, "U1", 53, 32, 3, {}, "BTS7960"), d.put(Is::Bridge, "U2", 67, 32, 3, {}, "BTS7960");
    d.put(Is::Supply, "V1", 36, 32, 0, {{"volts", 24.0}, {"amps", 40.0}}), d.put(Is::Electrolytic, "C1", 42, 32, 1, {{"farads", 4.7e-3}, {"volts", 35.0}, {"esr", 0.03}});
    // The motors, and 24 V for them
    d.wire("DP1.M1+ U1.OUT1"), d.wire("DP1.M1- U1.OUT2"), d.wire("DP1.M2+ U2.OUT1"), d.wire("DP1.M2- U2.OUT2");
    d.label("24V", 36, 30), d.label("24V", 49, 32, true), d.label("24V", 63, 32, true);
    d.wire("C1.+ 42,30 V1.+"), d.wire("C1.- 42,34 V1.-");
    d.ground(36, 34), d.ground(57, 32), d.ground(71, 32);
    // Four wires that say what the bridges do
    d.wire("PI1.GPIO12 26,18 26,41 51,41 U1.IN1"), d.wire("PI1.GPIO16 25,20 25,42 53,42 U1.IN2");
    d.wire("PI1.GPIO20 24,21 24,43 65,43 U2.IN1"), d.wire("PI1.GPIO21 23,22 23,44 67,44 U2.IN2");
    // The sensors
    d.wire("PI1.GPIO8 34,14 34,16 DP1.CS1"), d.wire("PI1.GPIO7 33,15 33,18 DP1.CS2");
    d.label("3V3", 2, 3, true), d.label("MOSI", 2, 12, true), d.label("MISO", 2, 13, true), d.label("SCK", 2, 14, true), d.ground(18, 5);
    d.label("3V3", 48, 4, true), d.label("SCK", 48, 9, true), d.label("MISO", 48, 11, true), d.label("MOSI", 48, 13, true), d.ground(48, 6);
    d.sheet.parts[static_cast<size_t>(d.sheet.named("DP1"))].trace = kTraceAmps;
    d.set("window", 2.0), d.set("speed", 1.0);
    return d.done();
}

// ---- A camera and a network that reads digits ------------------------------------------------------------------------------------
// The bytes of a network as Arduino sketches have them.
std::string asHeader(const std::string& bytes, const std::string& name) {
    static const char kHex[] = "0123456789abcdef";
    std::string       r = "// " + name + ".tflite, " + std::to_string(bytes.size()) + " bytes, as xxd -i writes them\nalignas(16) const unsigned char " + name + "_tflite[] = {";
    for (size_t k = 0; k < bytes.size(); ++k) {
        const auto b = static_cast<unsigned char>(bytes[k]);
        r += k % 16 ? ", 0x" : k ? ",\n  0x" : "\n  0x", r += kHex[b >> 4], r += kHex[b & 15];
    }
    return r + "\n};\nconst unsigned int " + name + "_tflite_len = " + std::to_string(bytes.size()) + ";\n";
}

constexpr const char* kThree = "k70 -190,-250 -120,-310 -10,-335 100,-305 160,-225 140,-130 60,-60 -50,-30\nk70 -50,-30 80,-10 170,60 190,160 140,260 30,325 -90,320 -190,260";

Sheet piDigits() {
    Draft d("Raspberry Pi: it reads what you write", "The camera looks at a sheet of paper. The program cuts out what is written there, makes 28 x 28 dots of it and gives them to a neural network: two layers that look for strokes, two that decide. It has 14,410 weights and has "
                                                     "learned from 74,000 digits (reference/networks/train.py).\n"
                                                     "Try: press Clear on the camera and write another digit on its sheet with the mouse. Click the Raspberry Pi and open Network: there you see what each layer makes of it. Put less light on the sheet (Light, at the camera), "
                                                     "or write something that is no digit.");
    Part& p = d.put(Is::Pi4, "PI1", 10, 12, 4);
    p.files.put("digits.tflite", modelNamed("digits.tflite"));
    p.text = R"PY(# A neural network reads the digit that is written before the camera.
import time
import cv2
import numpy as np
from luma.core.interface.serial import i2c
from luma.core.render import canvas
from luma.oled.device import ssd1306
from picamera2 import Picamera2
from PIL import ImageFont
from tflite_runtime.interpreter import Interpreter

network = Interpreter("digits.tflite")
network.allocate_tensors()
first, last = network.get_input_details()[0], network.get_output_details()[0]
step, zero = first["quantization"]             # it reckons with 8 bits: which of its numbers means 0, and how large a step is

camera = Picamera2()
camera.configure(camera.create_preview_configuration({"size": (320, 240), "format": "YUV420"}))
camera.start()
screen = ssd1306(i2c(port=1, address=0x3C))
large = ImageFont.load_default(58)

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
    picture = digit_in(camera.capture_array()[:240])       # the first 240 rows tell how light each dot is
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
    d.put(Is::Oled, "U1", 38, 12), d.put(Is::Camera, "CAM1", 10, 38).text = kThree;
    d.wire("PI1.CAM CAM1.CSI");
    d.wire("PI1.GPIO2 24,3 24,0 41,0 U1.SDA"), d.wire("PI1.GPIO3 26,4 26,1 39,1 U1.SCL");
    d.label("3V3", 18, 2), d.wire("U1.VCC 37,3"), d.label("3V3", 37, 3, true);
    d.wire("18,6 20,6"), d.ground(20, 6), d.wire("U1.GND 35,4 29,4"), d.ground(29, 4);
    d.probe("SCL", 26, 2), d.probe("SDA", 24, 1);
    d.set("window", 0.2), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

Sheet camDigits() {
    Draft d("ESP32-CAM: the same network on a chip", "The network of the Raspberry Pi's circuit on a much smaller board: digits.tflite lies in the sketch as an array of bytes, and TensorFlow Lite for Microcontrollers runs it in 16 kB of memory. "
                                                     "It gives the same answers, only later.\n"
                                                     "Try: press Clear on the camera and write another digit on its sheet with the mouse. Make the evening come (Light at the camera: 5 lx); then let the sketch switch on the white LED beside the camera: pinMode(4, OUTPUT); digitalWrite(4, HIGH);");
    Part& p = d.put(Is::EspCam, "ESP1", 10, 10, 4, {{"language", 1}});
    p.files.put("digits_model.h", asHeader(modelNamed("digits.tflite"), "digits"));
    p.text = R"INO(// The ESP32-CAM reads the digit that is written before its camera. The network is the Raspberry Pi's: the same file, as an array in digits_model.h.
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <TensorFlowLite_ESP32.h>
#include "tensorflow/lite/micro/micro_error_reporter.h"
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/schema/schema_generated.h"
#include "esp_camera.h"
#define CAMERA_MODEL_AI_THINKER
#include "camera_pins.h"
#include "digits_model.h"

Adafruit_SSD1306 screen(128, 64, &Wire, -1);
tflite::MicroInterpreter* network = nullptr;
constexpr int kArena = 16 * 1024;              // what the network needs while it runs, and some more
alignas(16) uint8_t arena[kArena];

void setup() {
  Serial.begin(115200);
  Wire.begin(14, 15);                          // SDA, SCL: two of the few pins that are free here
  screen.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  screen.setTextColor(SSD1306_WHITE);

  camera_config_t c;
  c.pin_pwdn = PWDN_GPIO_NUM;   c.pin_reset = RESET_GPIO_NUM;  c.pin_xclk = XCLK_GPIO_NUM;
  c.pin_sccb_sda = SIOD_GPIO_NUM;  c.pin_sccb_scl = SIOC_GPIO_NUM;
  c.pin_d0 = Y2_GPIO_NUM;  c.pin_d1 = Y3_GPIO_NUM;  c.pin_d2 = Y4_GPIO_NUM;  c.pin_d3 = Y5_GPIO_NUM;
  c.pin_d4 = Y6_GPIO_NUM;  c.pin_d5 = Y7_GPIO_NUM;  c.pin_d6 = Y8_GPIO_NUM;  c.pin_d7 = Y9_GPIO_NUM;
  c.pin_vsync = VSYNC_GPIO_NUM;  c.pin_href = HREF_GPIO_NUM;  c.pin_pclk = PCLK_GPIO_NUM;
  c.xclk_freq_hz = 20000000;  c.ledc_timer = LEDC_TIMER_0;  c.ledc_channel = LEDC_CHANNEL_0;
  c.pixel_format = PIXFORMAT_GRAYSCALE;        // one byte for each dot
  c.frame_size = FRAMESIZE_QQVGA;              // 160 x 120
  c.fb_count = 2;  c.fb_location = CAMERA_FB_IN_PSRAM;  c.grab_mode = CAMERA_GRAB_LATEST;
  if (esp_camera_init(&c) != ESP_OK) {
    Serial.println("No camera");
    while (true) delay(1000);
  }

  static tflite::MicroErrorReporter errors;
  static tflite::MicroMutableOpResolver<4> kinds;
  kinds.AddConv2D();
  kinds.AddMaxPool2D();
  kinds.AddFullyConnected();
  kinds.AddSoftmax();
  static tflite::MicroInterpreter interpreter(tflite::GetModel(digits_tflite), kinds, arena, kArena, &errors);
  network = &interpreter;
  if (network->AllocateTensors() != kTfLiteOk) {
    Serial.println("The arena is too small");
    while (true) delay(1000);
  }
  Serial.printf("The network takes %u of %d bytes\n", network->arena_used_bytes(), kArena);
}

// The ink, 20 dots high or wide, in the middle of 28 x 28 dots: so the network has seen digits while it learned.
bool look(const camera_fb_t* fb, TfLiteTensor* to) {
  const int W = fb->width, H = fb->height;
  int dark = 255, light = 0;
  for (size_t i = 0; i < fb->len; i++) {
    dark = min(dark, (int)fb->buf[i]);
    light = max(light, (int)fb->buf[i]);
  }
  if (light - dark < 60) return false;         // an empty sheet
  const int half = (dark + light) / 2;
  int left = W, right = -1, top = H, bottom = -1;
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++)
      if (fb->buf[y * W + x] < half) {
        left = min(left, x);  right = max(right, x);
        top = min(top, y);  bottom = max(bottom, y);
      }
  const float size = max(right - left, bottom - top) + 1;
  const float step = size / 20;                // so many dots of the picture for one of the network's
  const float x0 = (left + right + 1) / 2.0 - 14 * step, y0 = (top + bottom + 1) / 2.0 - 14 * step;
  for (int row = 0; row < 28; row++)
    for (int col = 0; col < 28; col++) {
      int ink = 0, all = 0;
      for (int y = y0 + row * step; y < y0 + (row + 1) * step; y++)
        for (int x = x0 + col * step; x < x0 + (col + 1) * step; x++) {
          all++;
          if (x >= left && x <= right && y >= top && y <= bottom && fb->buf[y * W + x] < half) ink++;
        }
      to->data.int8[row * 28 + col] = round(ink / (float)max(all, 1) / to->params.scale) + to->params.zero_point;
    }
  return true;
}

void loop() {
  camera_fb_t* fb = esp_camera_fb_get();
  const bool there = look(fb, network->input(0));
  esp_camera_fb_return(fb);

  screen.clearDisplay();
  int best = 0;
  unsigned long took = 0;
  if (there) {
    took = micros();
    network->Invoke();
    took = micros() - took;
    const int8_t* chances = network->output(0)->data.int8;   // -128: surely not, 127: surely
    for (int k = 0; k < 10; k++) {
      if (chances[k] > chances[best]) best = k;
      const int high = (chances[k] + 128) * 48 / 255;
      screen.fillRect(50 + 8 * k, 50 - high, 5, high + 1, SSD1306_WHITE);
      screen.setCursor(50 + 8 * k, 55);
      screen.print(k);
    }
    screen.setTextSize(7);
    screen.setCursor(2, 6);
    screen.print(best);
    screen.setTextSize(1);
    Serial.printf("%d: %d %% sure, after %.1f ms\n", best, (chances[best] + 128) * 100 / 255, took / 1000.0);
  }
  screen.display();
  delay(100);
}
)INO";
    d.put(Is::Oled, "U1", 38, 14, 4), d.put(Is::Camera, "CAM1", 10, 30, 0, {{"camera", 3}}).text = kThree;
    d.wire("ESP1.CAM CAM1.CSI");
    d.wire("ESP1.IO15 25,10 25,3 37,3 U1.SCL"), d.wire("ESP1.IO14 27,11 27,5 35,5 U1.SDA");
    d.label("3V3", 2, 6, true), d.wire("U1.VCC 39,5"), d.label("3V3", 39, 5);
    d.wire("ESP1.GND 20,7"), d.ground(20, 7), d.wire("U1.GND 41,6 47,6"), d.ground(47, 6);
    d.probe("SCL", 25, 8), d.probe("SDA", 27, 8);
    d.set("window", 0.2), d.set("speed", 1.0), d.set("apart", 1.0);
    return d.done();
}

// ---- A camera without a network ------------------------------------------------------------------------------------------------------
Sheet watching() {
    Draft d("Raspberry Pi: it watches the pendulum", "The camera takes 30 pictures a second of the pendulum. OpenCV finds the two balls by their colours, the program works out both angles from where they are, and the servo points at the lower ball. "
                                                     "The window shows what the program sees.\n"
                                                     "Try: pull a ball with the mouse and let it go. Make it dark (Light, at the camera): with 5 lx the pictures are full of noise and it still finds the balls, with 2 lx it has lost them. Let it take 10 pictures a second (FrameRate): then each one gets more light, but a quick ball becomes a smear.");
    d.put(Is::Pi4, "PI1", 10, 12).text = R"PY(# The camera watches a double pendulum: OpenCV finds its two balls by their colours, and a servo points at the lower one.
import math
import time
import cv2
import numpy as np
from gpiozero import AngularServo
from picamera2 import Picamera2

W, H = 480, 360
BALLS = {"upper": (12, (31, 118, 232)), "lower": (92, (174, 163, 18))}  # hue (OpenCV counts to 180), and blue, green, red to draw with
camera = Picamera2()
camera.configure(camera.create_video_configuration({"size": (W, H), "format": "RGB888"}, controls={"FrameRate": 30}))
camera.start()
servo = AngularServo(18, min_pulse_width=0.0005, max_pulse_width=0.0025)
round_ = cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (9, 9))
way = []
last = time.monotonic()

def find(hsv, hue):
    """The middle of the largest ball of this colour; the arms have it too, but they are thin and go away."""
    seen = cv2.inRange(hsv, (hue - 7, 120, 60), (hue + 7, 255, 255))
    seen = cv2.morphologyEx(seen, cv2.MORPH_OPEN, round_)
    shapes, _ = cv2.findContours(seen, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)
    if not shapes:
        return None
    (x, y), radius = cv2.minEnclosingCircle(max(shapes, key=cv2.contourArea))
    return x, y, radius

while True:
    picture = camera.capture_array()
    hsv = cv2.cvtColor(picture, cv2.COLOR_BGR2HSV)
    balls = {name: find(hsv, hue) for name, (hue, _) in BALLS.items()}
    if None not in balls.values():
        (ax, ay, _), (bx, by, _) = balls["upper"], balls["lower"]
        upper = math.degrees(math.atan2(ax - W / 2, ay - H / 2))    # the pendulum hangs in the middle of the picture
        lower = math.degrees(math.atan2(bx - ax, by - ay))
        servo.angle = max(-90, min(90, math.degrees(math.atan2(bx - W / 2, by - H / 2)) / 2))
        way = (way + [(int(bx), int(by))])[-100:]
        cv2.polylines(picture, [np.array(way)], False, BALLS["lower"][1], 1, cv2.LINE_AA)
        for name, (x, y, radius) in balls.items():
            cv2.circle(picture, (int(x), int(y)), int(radius) + 5, BALLS[name][1], 2, cv2.LINE_AA)
        cv2.putText(picture, f"{upper:4.0f} deg   {lower:4.0f} deg", (8, 24), cv2.FONT_HERSHEY_SIMPLEX, 0.6, (60, 60, 60), 1, cv2.LINE_AA)
    now = time.monotonic()
    cv2.putText(picture, f"{1 / max(1e-3, now - last):.0f} pictures a second", (8, H - 10), cv2.FONT_HERSHEY_SIMPLEX, 0.5, (60, 60, 60), 1, cv2.LINE_AA)
    last = now
    cv2.imshow("What it sees", picture)
    cv2.waitKey(1)
)PY";
    d.put(Is::Camera, "CAM1", 10, 38, 0, {{"scene", 2}}), d.put(Is::Pendulum, "DP1", 59, 36, 0, {{"from1", 75}, {"from2", 20}}), d.put(Is::Servo, "SV1", 36, 8);
    d.wire("PI1.CAM CAM1.CSI");
    d.wire("PI1.GPIO18 SV1.signal"), d.label("5V", 18, 2), d.wire("SV1.+ 28,8"), d.label("5V", 28, 8, true), d.wire("SV1.- 31,9 31,11"), d.ground(31, 11);
    d.wire("18,4 20,4"), d.ground(20, 4);
    d.sheet.parts[static_cast<size_t>(d.sheet.named("DP1"))].trace = kTraceVolts;
    d.set("window", 5.0), d.set("speed", 1.0);
    return d.done();
}

// ---- The first example of TensorFlow Lite for Microcontrollers ---------------------------------------------------------------------
Sheet learnedSine() {
    Draft d("ESP32: a sine from a neural network", "The hello world of neural networks on small computers. Nobody has told it the formula: from 1,000 examples it has found 321 weights that give nearly the same numbers.\n"
                                                          "Try: compare the two curves on the scope; the op-amp shows ten times the difference. The learned one is made of straight pieces, for its neurons can do nothing else. Click the ESP32 and open Network to see which of them are at work for which x.");
    Part& p = d.put(Is::Esp32, "ESP1", 10, 10, 4, {{"language", 1}});
    p.files.put("sine_model.h", asHeader(modelNamed("sine.tflite"), "sine"));
    p.text = R"INO(// The network says what the sine of x is. It has never seen the formula, only examples.
#include <ArduTFLite.h>
#include "sine_model.h"

alignas(16) byte arena[2000];                  // the memory in which the network runs

void setup() {
  Serial.begin(115200);
  if (!modelInit(sine_tflite, arena, sizeof(arena))) {
    Serial.println("The network does not start");
    while (true) delay(1000);
  }
}

void loop() {
  float x = TWO_PI * (millis() % 1000) / 1000; // once round in a second
  modelSetInput(x, 0);
  unsigned long took = micros();
  modelRunInference();
  took = micros() - took;
  float y = modelGetOutput(0);

  dacWrite(25, 128 + 100 * sin(x));            // as voltages: what is right,
  dacWrite(26, 128 + 100 * y);                 // and what it has learned
  Serial.printf("sin(%.2f) = %.3f, not %.3f (%lu us)\n", x, sin(x), y, took);
  delay(5);
}
)INO";
    d.put(Is::OpAmp, "U1", 40, 10, 0, {}, "TL072");
    d.put(Is::Resistor, "R1", 28, 9, 0, {{"ohms", 10e3}}), d.put(Is::Resistor, "R2", 40, 5, 0, {{"ohms", 100e3}});
    d.put(Is::Resistor, "R3", 28, 13, 0, {{"ohms", 10e3}}), d.put(Is::Resistor, "R4", 34, 16, 1, {{"ohms", 100e3}});
    d.wire("ESP1.D25 22,10 22,9 R1.1"), d.wire("R1.2 U1.in-"), d.wire("34,9 34,5 R2.1"), d.wire("R2.2 46,5 46,10 U1.out");
    d.wire("ESP1.D26 22,11 22,13 R3.1"), d.wire("R3.2 34,13 34,11 U1.in+"), d.wire("34,13 R4.1");
    d.put(Is::Supply, "V1", 54, 8, 0, {{"volts", 9.0}}), d.put(Is::Supply, "V2", 54, 14, 0, {{"volts", 9.0}});
    d.label("+9V", 40, 8), d.label("-9V", 40, 12), d.wire("V1.+ 54,5 56,5"), d.wire("V1.- V2.+"), d.wire("V2.- 54,17 56,17"), d.wire("54,11 52,11");
    d.label("+9V", 56, 5), d.label("-9V", 56, 17), d.ground(52, 11), d.ground(34, 18), d.wire("ESP1.GND 20,16"), d.ground(20, 16);
    d.probe("right", 24, 9), d.probe("learned", 24, 13), d.probe("error_x10", 46, 10);
    d.set("window", 2.0), d.set("speed", 1.0);
    return d.done();
}

}  // namespace

const std::vector<Example>& networkExamples() {
    static const std::vector<Example> all = {
        {"balance", "Cameras and neural networks", "Raspberry Pi: a network that balances", "policy.onnx, two motors, two angle sensors", balance, "policy.onnx"},
        {"digits", "Cameras and neural networks", "Raspberry Pi: it reads what you write", "A camera, a sheet of paper, 14,410 weights", piDigits},
        {"camdigits", "Cameras and neural networks", "ESP32-CAM: the same network on a chip", "TensorFlow Lite in 16 kB of memory", camDigits},
        {"watching", "Cameras and neural networks", "Raspberry Pi: it watches the pendulum", "30 pictures a second, OpenCV, a servo", watching},
        {"learned", "Cameras and neural networks", "ESP32: a sine from a neural network", "321 weights instead of a formula", learnedSine},
    };
    return all;
}

}  // namespace ckt
