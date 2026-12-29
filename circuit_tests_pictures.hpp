// =============================================================================
//  circuit_tests_pictures.hpp  -  checks of numpy, Pillow and OpenCV as the lab
//                                 has them, and of cameras on the simulated computers
// =============================================================================
//  A part of circuit_tests.cpp, whose helpers it uses.
// =============================================================================
#pragma once

namespace {

// ---- The libraries against the real ones ---------------------------------------------------------------------------------------------------
// The programs in reference/python have run in a real Python; what they printed there lies beside them. In the lab they have to print the same:
// words and whole numbers exactly, others within one part in 5,000 (the real ones reckon some of them with other steps than the lab does), and
// the sums of pictures that are "nearly" the same within one in 1,000: a dot may be one step darker or brighter there, as from one OpenCV to the next.
std::string linesOf(std::string text) {  // (Git may have made two characters of each line's end)
    text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
    return text;
}
std::string unlike(const std::string& got, const std::string& want, int& lines) {
    std::istringstream a(got), b(want);
    std::string        bad, x, y;
    int                wrong = 0;
    const auto         next  = [&a](std::string& line) {  // (OpenCV's warnings go another way in a real Python)
        bool more = static_cast<bool>(std::getline(a, line));
        while (more && (line.rfind("[ WARN:", 0) == 0 || line.rfind("[ERROR:", 0) == 0)) {
            const bool error = line[2] == 'R';
            more = static_cast<bool>(std::getline(a, line));
            if (error && more && line.empty()) more = static_cast<bool>(std::getline(a, line));
        }
        return more;
    };
    for (lines = 0; std::getline(b, y); ++lines) {
        if (!next(x)) return bad + say(" it ends after %d lines;", lines);
        if (x == y) continue;
        const bool   near = y.find(" nearly ") != std::string::npos;
        const double off = near ? 1e-3 : 2e-4;
        size_t       i = 0, j = 0;
        bool         same = true;
        while (same && i < x.size() && j < y.size()) {
            const auto digit = [](const std::string& s, size_t k) { return k < s.size() && s[k] >= '0' && s[k] <= '9'; };
            const auto begins = [&](const std::string& s, size_t k) { return (digit(s, k) || ((s[k] == '-' || s[k] == '.') && digit(s, k + 1))) && (k == 0 || std::strchr(" ,([=:-", s[k - 1])); };
            if (begins(x, i) && begins(y, j)) {
                char *      p = nullptr, *q = nullptr;
                const double u = std::strtod(x.c_str() + i, &p), v = std::strtod(y.c_str() + j, &q);
                const std::string s = x.substr(i, static_cast<size_t>(p - x.c_str()) - i), t = y.substr(j, static_cast<size_t>(q - y.c_str()) - j);
                same = s == t || ((near || s.find('.') != std::string::npos || t.find('.') != std::string::npos || t.find('e') != std::string::npos) && std::fabs(u - v) <= off * std::fabs(v) + 1e-6);
                i = static_cast<size_t>(p - x.c_str()), j = static_cast<size_t>(q - y.c_str());
            } else if (x[i] == '-' && digit(x, i + 1) && std::strtod(x.c_str() + i, nullptr) == 0.0 && digit(y, j)) ++i;  // (-0.0)
            else if (y[j] == '-' && digit(y, j + 1) && std::strtod(y.c_str() + j, nullptr) == 0.0 && digit(x, i)) ++j;
            else same = x[i++] == y[j++];
        }
        if ((!same || i != x.size() || j != y.size()) && ++wrong <= 6) bad += say(" line %d: '", lines + 1) + x.substr(0, 150) + "' instead of '" + y.substr(0, 150) + "';";
    }
    if (next(x) && x.find("(the program has ended") != 0) bad += " it goes on with '" + x + "';";
    return wrong > 6 ? bad + say(" %d lines in all;", wrong) : bad;
}
void testLibraries(const char* what, const char* title, std::initializer_list<const char*> programs) {
    std::string bad;
    int         done = 0, all = 0;
    for (const char* name : programs) {
        const std::string path = std::string("reference/python/") + name, text = linesOf(wholeFile((path + ".py").c_str())), want = linesOf(wholeFile((path + ".txt").c_str()));
        if (text.empty() || want.empty()) return result(true, title, "reference/python is not here: left out");
        const Ran ran = runsWith({name, Language::Python, {{"main.py", text.c_str()}}, ""}, 300.0, nullptr, "PI5");
        int       lines = 0;
        if (const std::string d = unlike(ran.printed, want, lines); !d.empty() || !ran.mistake.empty()) bad += std::string(" ") + name + ":" + d + " " + ran.mistake + ";";
        ++done, all += lines;
    }
    result(bad.empty(), title, bad.empty() ? say("%d programs print %d lines as with the real %s", done, all, what) : bad);
}
void testNumpy() { testLibraries("numpy 2.4.2", "numpy", {"packing", "numpy_make", "numpy_math", "numpy_shape", "numpy_print", "numpy_linear", "numpy_random", "numpy_more"}); }
void testLanguage() {
    testLibraries("Python 3.11", "Python's own language", {"language_methods", "language_operators", "language_classes", "language_names", "language_later", "language_waiting", "language_sets", "language_calls", "library_more", "library_sums"});
}
void testPillow() { testLibraries("Pillow 12.2.0", "Pillow", {"pillow", "pillow_more"}); }
void testOpenCv(int part) {
    if (part == 0) testLibraries("OpenCV", "OpenCV: colours, sizes, arrays", {"opencv_colours", "opencv_arrays", "opencv_sizes"});
    if (part == 1) testLibraries("OpenCV", "OpenCV: filters, morphology", {"opencv_filters", "opencv_shapes"});
    if (part == 2) testLibraries("OpenCV", "OpenCV: contours, what is where, drawing", {"opencv_contours", "opencv_find", "opencv_drawing"});
}

// ---- Computers with cameras ------------------------------------------------------------------------------------------------------------------
struct Filming {  // a computer, and a camera before a sheet of paper
    Draft d{"", ""};
    Live  l;
    Filming(Is board, const std::string& program, bool sketch = false, bool camera = true) {
        d.put(board, "PI1", 0, 0).text = program;
        if (sketch && boardOf(board).both) computer().put("language", 1.0);
        if (!camera) return;
        d.put(Is::Camera, "CAM1", 0, 40).put("camera", board == Is::EspCam ? 3.0 : 0.0);
        d.wire(board == Is::Pi5 ? "PI1.CAM0 CAM1.CSI" : "PI1.CAM CAM1.CSI");
    }
    Part&           computer() { return partOf(d.sheet, "PI1"); }
    Part&           camera(const char* name = "CAM1") { return partOf(d.sheet, name); }
    const Computer& is() { return *l.computer(placeOf(d.sheet, "PI1")); }
    void            go(double seconds, const char* until = nullptr) {  // until its program is over or has said this, at most that long
        l.update(d.sheet);
        for (const double end = l.time() + seconds; l.time() < end - 1e-9 && l.error().empty() && !is().program().over();) {
            l.run(std::min(0.05, end - l.time()), kPatience);
            if (until && is().program().printed().find(until) != std::string::npos) break;
        }
    }
    std::string said() {
        std::string t = is().program().printed();
        t.erase(std::remove(t.begin(), t.end(), '\r'), t.end());
        if (const ScriptError& e = is().mistake(); !e.text.empty()) t += say("(mistake in line %d: ", e.line) + e.text + ")\n";
        return t + l.error() + (d.trouble.empty() ? "" : "(drawn badly: " + d.trouble + ")");
    }
    const std::string* file(const char* name) {
        const auto& all = is().disk().written;
        const auto  k   = all.find(name);
        return k == all.end() ? nullptr : k->second.get();
    }
};
// The numbers of a line that begins with this word.
std::vector<double> after(const std::string& text, const std::string& word) {
    std::vector<double> all;
    size_t              at = text.rfind("\n" + word + " ");
    at                     = at != std::string::npos ? at + 1 : text.compare(0, word.size() + 1, word + " ") == 0 ? 0 : text.size();
    const size_t end = std::min(text.find('\n', at), text.size());
    for (size_t i = at + word.size(); i < end;) {
        char*        to = nullptr;
        const double v  = std::strtod(text.c_str() + i, &to);
        if (to == text.c_str() + i) ++i;
        else all.push_back(v), i = static_cast<size_t>(to - text.c_str());
    }
    return all;
}
// What a check expects of numbers that a program has printed.
struct Wanted {
    std::string text, bad;
    void        look(const char* word, std::initializer_list<std::pair<double, double>> all) {  // each: from, to
        const std::vector<double> got  = after(text, word);
        bool                      good = got.size() == all.size();
        size_t                    k    = 0;
        for (const auto& [low, high] : all) good = good && got[k] >= low && got[k] <= high, k += k + 1 < got.size();
        if (good) return;
        bad += std::string(" ") + word + ":";
        for (const double v : got) bad += say(" %.6g", v);
        bad += ";";
    }
    void has(const char* line) {
        if (("\n" + text).find("\n" + std::string(line) + "\n") == std::string::npos) bad += std::string(" no \"") + line + "\";";
    }
};
constexpr const char* kBarAndDot = "k200 -900,0 900,0\nr150 300,-300 310,-300";  // a black bar over a fifth of the sheet's height, and a red dot

const char* const kPiCamera = R"_(from picamera2 import Picamera2
import cv2, os, time
import numpy as np
cam = Picamera2()
print(cam.camera_properties["Model"], cam.sensor_resolution, len(cam.sensor_modes))
cam.configure(cam.create_preview_configuration(main={"format": "RGB888", "size": (640, 480)}, lores={"size": (320, 240), "format": "YUV420"}, controls={"FrameRate": 30}))
cam.start()
time.sleep(1)

def bar(a):  # from which row to which it is black, and how light the paper and the ink are
    grey = cv2.cvtColor(a, cv2.COLOR_BGR2GRAY)
    h, w = grey.shape
    rows = np.flatnonzero(grey[:, w // 2] < 100)
    return rows[0] / h, rows[-1] / h, int(grey[h // 8, w // 2]), int(grey[h // 2, w // 2])

a = cam.capture_array()
print("array", *a.shape, *bar(a))
print("dot", *a[96, 466])
print("lores", *cam.capture_array("lores").shape)
times = [cam.capture_metadata()["SensorTimestamp"] for k in range(9)]
print("every", np.diff(times).mean() / 1e6, "ms")
m = cam.capture_metadata()
print("bright", m["ExposureTime"], m["AnalogueGain"], m["Lux"])
cam.capture_file("a.jpg")
b = cv2.imread("a.jpg")
print("file", *b.shape, *bar(b), np.abs(b.astype(int) - a).mean())
cam.set_controls({"ExposureTime": m["ExposureTime"] // 4, "AnalogueGain": 1.0})
time.sleep(0.4)
print("quarter", cam.capture_metadata()["ExposureTime"] / m["ExposureTime"], *bar(cam.capture_array()))
cam.set_controls({"AeEnable": True})
time.sleep(0.4)
m = cam.switch_mode_and_capture_file(cam.create_still_configuration(), "big.jpg")
c = cv2.imread("big.jpg")
print("big", *c.shape, *bar(c))
cam.stop()
cam.configure(cam.create_preview_configuration(main={"format": "BGR888", "size": (640, 480)}))
cam.start()
time.sleep(0.5)
print("tod", *cam.capture_array()[96, 466])
cam.close()
)_";
const char* const kPiWindow = R"_(from picamera2 import Picamera2
import cv2
cam = Picamera2()
cam.configure(cam.create_preview_configuration(main={"format": "RGB888", "size": (640, 480)}))
cam.start()
while True:
    a = cam.capture_array()
    cv2.imshow("Camera", a)
    cv2.imshow("Edges", cv2.Canny(a, 80, 160))
    k = cv2.waitKey(1)
    if k == ord("e"):
        cv2.destroyWindow("Edges")
        break
print("key", k)
while cv2.waitKey(100) != ord("q"):
    pass
cv2.destroyAllWindows()
print("closed")
)_";
const char* const kPiSliders = R"_(import cv2
import numpy as np
for what in (lambda: cv2.createTrackbar("a", "w", 0, 5, print), lambda: cv2.createTrackbar("a", "w", 0, 5, None), lambda: cv2.namedWindow("w"), lambda: cv2.getTrackbarPos("a", "v"), lambda: cv2.setMouseCallback("v", print)):
    try:
        print(what())
    except (cv2.error, TypeError) as e:
        print(type(e).__name__, "NULL" in str(e), "callable" in str(e))
cv2.createTrackbar("Low", "w", 40, 179, lambda x: print("low", x))
cv2.createTrackbar("Low", "nowhere", 1, 2, print)
print(cv2.getTrackbarPos("Low", "w"), cv2.getTrackbarPos("High", "w"))
cv2.setTrackbarPos("Low", "w", 500)
cv2.setTrackbarMax("Low", "w", 100)
cv2.setTrackbarMin("Low", "w", 10)
cv2.setTrackbarPos("Low", "w", 0)
cv2.imshow("w", np.zeros((50, 100), np.uint8))
cv2.setMouseCallback("w", lambda *a: print("mouse", *a), [1, 2])
cv2.setWindowTitle("w", "Another")
while cv2.waitKey(50) < 0:
    pass
print("now", cv2.getTrackbarPos("Low", "w"))
)_";
const char* const kPiModel = R"_(from picamera2 import Picamera2
import time
cam = Picamera2()
cam.start()
while True:
    print(cam.camera_properties["Model"], cam.capture_array().shape)
    time.sleep(0.3)
)_";
const char* const kPiTwo = R"_(from picamera2 import Picamera2
print([c["Model"] for c in Picamera2.global_camera_info()])
a, b = Picamera2(0), Picamera2(1)
a.start()
b.start()
for i in range(20):
    x, y = a.capture_array(), b.capture_array()
print("both", x[..., :3].mean(), y[..., :3].mean())
for n in (2, 0):
    try:
        Picamera2(n)
    except (IndexError, RuntimeError) as e:
        print(type(e).__name__)
)_";
void testPiCamera() {
    Wanted      w;
    std::string told;
    {
        Filming f(Is::Pi4, kPiCamera);
        f.camera().text = kBarAndDot;
        f.go(20.0);
        w.text = f.said();
        w.has("ov5647 (2592, 1944) 4");
        // Its bar goes from 0.4 to 0.6 of the height; and of its 1944 rows the sensor leaves out the last 24 for so small a picture: all lies 3 of the 480 rows lower.
        w.look("array", {{480, 480}, {640, 640}, {3, 3}, {0.402, 0.41}, {0.602, 0.61}, {170, 215}, {5, 45}});
        w.look("dot", {{0, 90}, {0, 90}, {150, 255}});  // ("RGB888" lies in the memory with blue first)
        w.look("tod", {{150, 255}, {0, 90}, {0, 90}});
        w.look("lores", {{360, 360}, {320, 320}});
        w.look("every", {{33.3, 33.4}});
        w.look("bright", {{2000, 33333}, {1.0, 4.0}, {240, 360}});  // (300 lx fall on the sheet)
        w.look("file", {{480, 480}, {640, 640}, {3, 3}, {0.402, 0.41}, {0.602, 0.61}, {170, 215}, {5, 45}, {0.2, 6.0}});
        w.look("quarter", {{0.24, 0.26}, {0.0, 0.0}, {0.99, 1.0}, {40, 99}, {0, 30}});  // (now all of it is darker than 100)
        w.look("big", {{1944, 1944}, {2592, 2592}, {3, 3}, {0.398, 0.402}, {0.598, 0.602}, {165, 215}, {5, 45}});
        Picture     p;
        std::string why;
        const std::string* big = f.file("big.jpg");
        if (!big || !readPicture(*big, p, why, false) || p.w != 2592 || p.h != 1944) w.bad += " big.jpg is no picture of 2592 x 1944: " + why + ";";
        else told = say("a photo of %d x %d in %d kB; ", p.w, p.h, static_cast<int>(big->size() / 1000));
        if (!w.bad.empty()) w.bad += " \"" + w.text + "\"";
    }
    {   // Windows, and keys that are pressed in them
        Filming f(Is::Pi5, kPiWindow);
        f.go(1.5);
        const auto open = [&] {
            std::string s;
            if (const Windows* all = f.is().program().windows())
                for (const Shown& one : all->all()) s += one.title + say(" %dx%d;", one.is->w, one.is->h);
            return s;
        };
        const std::string before = open();
        if (Windows* all = f.is().program().windows()) all->press('e');
        f.go(0.5);
        const std::string then = open();
        if (Windows* all = f.is().program().windows()) all->press('q');
        f.go(0.5);
        w.text = f.said();
        w.has("key 101"), w.has("closed");
        if (before != "Camera 640x480;Edges 640x480;" || then != "Camera 640x480;" || !open().empty()) w.bad += " the windows: " + before + " / " + then + " / " + open() + " " + w.text;
    }
    {   // Sliders in them, and what the mouse does there
        Filming f(Is::Pi4, kPiSliders);
        f.go(0.5);
        if (Windows* all = f.is().program().windows()) {
            if (all->all().size() != 1 || all->all()[0].says != "Another" || all->all()[0].sliders.size() != 1) w.bad += " the window with the slider;";
            for (const int to : {12, 13}) all->slides("w", "Low", to);  // (of a movement only the last place counts)
            for (const Touch& t : {Touch{"w", "", 0, 5, 6, 0}, {"w", "", 0, 7, 8, 0}, {"w", "", 1, 7, 8, 1}, {"nowhere", "", 1, 7, 8, 1}}) all->touches(t);
            all->press(27);
        }
        f.go(0.5);
        w.text = f.said();
        const char* const kWant = "error True False\nTypeError False True\nNone\nerror True False\nerror True False\n40 -1\nlow 179\nlow 100\nlow 10\nlow 13\nmouse 0 7 8 0 [1, 2]\nmouse 1 7 8 1 [1, 2]\nnow 13\n";
        if (w.text.compare(0, std::strlen(kWant), kWant) != 0) w.bad += " sliders and the mouse: " + w.text;
    }
    {   // Another camera at the same connector: its program begins again
        Filming f(Is::Pi4, kPiModel);
        f.go(1.2);
        f.camera().put("camera", 1.0), f.go(1.5);
        w.text = f.said();
        w.has("imx219 (480, 640, 4)");
        if (w.text.find("ov5647") != std::string::npos) w.bad += " the old camera is still there: " + w.text;
        f.d.sheet.wires.clear(), f.go(4.0);
        w.text = f.said();
        if (w.text.find("timed out") == std::string::npos) w.bad += " without its ribbon: " + w.text;
        // And none at all
        Filming g(Is::Pi4, kPiModel, false, false);
        g.go(1.0), w.text = g.said();
        if (w.text.find("IndexError") == std::string::npos && w.text.find("list index out of range") == std::string::npos) w.bad += " without a camera: " + w.text;
    }
    {   // Two of them on a Raspberry Pi 5, one of them in the dark
        Filming f(Is::Pi5, kPiTwo);
        f.d.put(Is::Camera, "CAM2", 40, 40).put("camera", 2.0), f.d.wire("PI1.CAM1 CAM2.CSI");
        f.camera("CAM2").put("lux", 0.3), f.camera("CAM1").text.clear(), f.camera("CAM2").text.clear();
        f.go(8.0);
        w.text = f.said();
        w.has("['ov5647', 'imx708']"), w.has("IndexError"), w.has("RuntimeError");
        w.look("both", {{150, 215}, {0, 90}});
    }
    result(w.bad.empty(), "A Raspberry Pi's camera, and windows for its pictures", w.bad.empty() ? told + "30 pictures a second, exposure, formats, files, two cameras, another one in its place" : w.bad);
}

const char* const kEspStream = R"_(#include "esp_camera.h"
#define CAMERA_MODEL_AI_THINKER
#include "camera_pins.h"

bool beginCamera(pixformat_t format, framesize_t size, int buffers) {
  camera_config_t config = {};
  config.ledc_channel = LEDC_CHANNEL_0;  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;  config.pin_d1 = Y3_GPIO_NUM;  config.pin_d2 = Y4_GPIO_NUM;  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;  config.pin_d5 = Y7_GPIO_NUM;  config.pin_d6 = Y8_GPIO_NUM;  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;  config.pin_pclk = PCLK_GPIO_NUM;  config.pin_vsync = VSYNC_GPIO_NUM;  config.pin_href = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;  config.pin_sccb_scl = SIOC_GPIO_NUM;  config.pin_pwdn = PWDN_GPIO_NUM;  config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = format;
  config.frame_size = size;
  config.jpeg_quality = 10;
  config.fb_count = buffers;
  config.grab_mode = buffers > 1 ? CAMERA_GRAB_LATEST : CAMERA_GRAB_WHEN_EMPTY;
  config.fb_location = CAMERA_FB_IN_PSRAM;
  esp_err_t error = esp_camera_init(&config);
  if (error != ESP_OK) Serial.printf("error 0x%x %s\n", error, esp_err_to_name(error));
  return error == ESP_OK;
}
unsigned long begun(camera_fb_t* fb) { return fb->timestamp.tv_sec * 1000 + fb->timestamp.tv_usec / 1000; }

void setup() {
  Serial.begin(115200);
  pinMode(4, OUTPUT);
  // A stream of JPEGs: two buffers, and always the newest picture
  if (!beginCamera(PIXFORMAT_JPEG, FRAMESIZE_QVGA, 2)) return;
  unsigned long first = 0, last = 0;
  bool whole = true;
  for (int k = 0; k < 11; k++) {
    camera_fb_t* fb = esp_camera_fb_get();
    last = begun(fb);
    if (k == 0) first = last;
    whole = whole && fb->buf[0] == 0xFF && fb->buf[1] == 0xD8 && fb->buf[fb->len - 1] == 0xD9;
    if (k == 10) Serial.printf("stream %u x %u, every %lu ms, whole: %d\n", fb->width, fb->height, (last - first) / 10, whole);
    esp_camera_fb_return(fb);
  }
  delay(700);
  camera_fb_t* fb = esp_camera_fb_get();
  Serial.printf("newest: %lu ms old\n", millis() - begun(fb));
  esp_camera_fb_return(fb);
  sensor_t* s = esp_camera_sensor_get();
  Serial.printf("sensor 0x%x, %d\n", s->id.PID, s->set_framesize(s, FRAMESIZE_UXGA));
  esp_camera_deinit();
  // One buffer: what lies in it was taken when the last one was given back
  if (!beginCamera(PIXFORMAT_GRAYSCALE, FRAMESIZE_96X96, 1)) return;
  esp_camera_fb_return(esp_camera_fb_get());
  delay(700);
  fb = esp_camera_fb_get();
  Serial.printf("only: %lu ms old\n", millis() - begun(fb));
  uint8_t* out = NULL;
  size_t n = 0;
  bool ok = frame2jpg(fb, 80, &out, &n);
  Serial.printf("frame2jpg: %d, %d, %02x %02x\n", ok, n > 500, out[0], out[1]);
  free(out);
  esp_camera_fb_return(fb);
  // Its light
  for (int on = 0; on < 2; on++) {
    digitalWrite(4, on);
    delay(400);
    esp_camera_fb_return(esp_camera_fb_get());
    fb = esp_camera_fb_get();
    long sum = 0;
    for (size_t i = 0; i < fb->len; i++) sum += fb->buf[i];
    Serial.printf("%s %ld\n", on ? "lit" : "dark", sum / (long)fb->len);
    esp_camera_fb_return(fb);
  }
  // A picture that is never given back: there is no other one
  fb = esp_camera_fb_get();
  unsigned long t = millis();
  camera_fb_t* more = esp_camera_fb_get();
  Serial.printf("no more: %d after %lu ms\n", more == NULL, millis() - t);
}
void loop() {}
)_";
const char* const kEspCard = R"_(// A photo on the memory card, and its number in the flash
#include "esp_camera.h"
#include "FS.h"
#include "SD_MMC.h"
#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"
#include <EEPROM.h>
#include <Preferences.h>
#define CAMERA_MODEL_AI_THINKER
#include "camera_pins.h"
int pictureNumber = 0;
Preferences prefs;
void setup() {
  WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0);
  Serial.begin(115200);
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0; config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM; config.pin_d1 = Y3_GPIO_NUM; config.pin_d2 = Y4_GPIO_NUM; config.pin_d3 = Y5_GPIO_NUM; config.pin_d4 = Y6_GPIO_NUM; config.pin_d5 = Y7_GPIO_NUM; config.pin_d6 = Y8_GPIO_NUM; config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM; config.pin_pclk = PCLK_GPIO_NUM; config.pin_vsync = VSYNC_GPIO_NUM; config.pin_href = HREF_GPIO_NUM; config.pin_sscb_sda = SIOD_GPIO_NUM; config.pin_sscb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM; config.pin_reset = RESET_GPIO_NUM; config.xclk_freq_hz = 20000000; config.pixel_format = PIXFORMAT_JPEG;
  config.frame_size = psramFound() ? FRAMESIZE_UXGA : FRAMESIZE_SVGA; config.jpeg_quality = 10; config.fb_count = psramFound() ? 2 : 1;
  if (esp_camera_init(&config) != ESP_OK) { Serial.println("no camera"); return; }
  if (!SD_MMC.begin()) { Serial.println("SD Card Mount Failed"); return; }
  if (SD_MMC.cardType() == CARD_NONE) { Serial.println("No SD Card attached"); return; }
  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) { Serial.println("Camera capture failed"); return; }
  EEPROM.begin(1);
  pictureNumber = EEPROM.read(0) + 1;
  String path = "/picture" + String(pictureNumber) + ".jpg";
  fs::FS &fs = SD_MMC;
  File file = fs.open(path.c_str(), FILE_WRITE);
  if (!file) Serial.println("Failed to open file in writing mode");
  else {
    file.write(fb->buf, fb->len);
    EEPROM.write(0, pictureNumber);
    EEPROM.commit();
  }
  file.close();
  esp_camera_fb_return(fb);
  prefs.begin("app", false);
  unsigned int counter = prefs.getUInt("counter", 0);
  counter++;
  prefs.putUInt("counter", counter);
  prefs.putString("name", "lab"); prefs.putFloat("gain", 1.25);
  Serial.printf("%s, %u: %s %.2f %d %d\n", path.c_str(), counter, prefs.getString("name", "?").c_str(), prefs.getFloat("gain", 0), prefs.getInt("nothing", -5), prefs.isKey("none"));
  prefs.end();
  if (counter < 3) ESP.restart();
}
void loop() {}
)_";
const char* const kEspMicro = R"_(import os, machine, esp32, time
from camera import Camera, FrameSize, GrabMode, PixelFormat
cam = Camera(frame_size=FrameSize.VGA, pixel_format=PixelFormat.JPEG, fb_count=2, grab_mode=GrabMode.LATEST)
print(cam.get_sensor_name() if hasattr(cam, "get_sensor_name") else cam.sensor_name, cam.pixel_width, cam.pixel_height)
os.mount(machine.SDCard(), "/sd")
for k in range(3):
    with open("/sd/image%d.jpg" % k, "wb") as f:
        f.write(cam.capture())
print(os.listdir("/sd"))
cam.reconfigure(frame_size=FrameSize.R96X96, pixel_format=PixelFormat.GRAYSCALE)
img = cam.capture()
print("grey", len(img), max(img), min(img))
cam.deinit()
nvs = esp32.NVS("lab")
try:
    n = nvs.get_i32("count") + 1
except OSError:
    n = 1
nvs.set_i32("count", n)
nvs.commit()
print("started", n)
if n < 3:
    machine.reset()
)_";
void testEspCamera() {
    Wanted w;
    int    kilo = 0;
    {
        Filming f(Is::EspCam, kEspStream, true);
        f.camera().text = kBarAndDot, f.camera().put("lux", 10.0);
        f.go(9.0, "no more: ");
        w.text = f.said();
        w.look("stream", {{320, 320}, {240, 240}, {19, 21}, {1, 1}});  // (the OV2640 gives 50 small pictures a second)
        w.look("newest:", {{15, 60}});
        w.look("sensor", {{0x26, 0x26}, {0, 0}});
        w.look("only:", {{690, 760}});
        w.has("frame2jpg: 1, 1, ff d8");
        const std::vector<double> dark = after(w.text, "dark"), lit = after(w.text, "lit");
        if (dark.size() != 1 || lit.size() != 1 || lit[0] < 1.5 * dark[0]) w.bad += " its light does not help;";
        w.look("no more:", {{1, 1}, {3900, 4100}});
        if (!w.bad.empty()) w.bad += " \"" + w.text + "\"";
    }
    for (const bool micro : {false, true}) {  // Three times on and off: what is in the flash and on the card stays
        Filming f(Is::EspCam, micro ? kEspMicro : kEspCard, !micro);
        f.camera().text = kBarAndDot;
        f.go(25.0, micro ? "started 3" : ", 3: ");
        const std::string text = f.said();
        w.text                 = text;
        for (int k = 0; k < 3; ++k) {
            const std::string  name = micro ? say("sd/image%d.jpg", k) : say("sd/picture%d.jpg", k ? k : 256);  // (a byte of the flash in which nothing was ever written: 255)
            const std::string* file = f.file(name.c_str());
            Picture            p;
            std::string        why;
            if (!file || !readPicture(*file, p, why, false) || p.w != (micro ? 640 : 1600)) {
                w.bad += " " + name + " is no picture: " + why + " \"" + text + "\"";
                break;
            }
            // The bar lies in the middle of it.
            const auto light = [&](int y) { return p.row(y)[p.w / 2 * 3 + 1]; };
            if (light(p.h / 2) > 80 || light(p.h / 5) < 110) w.bad += " " + name + say(" shows something else: %d %d;", light(p.h / 2), light(p.h / 5));
            kilo = std::max(kilo, static_cast<int>(file->size() / 1000));
        }
        if (micro) w.has("started 3"), w.has("['image0.jpg', 'image1.jpg', 'image2.jpg']"), w.has("OV2640 640 480"), w.look("grey", {{9216, 9216}, {110, 255}, {0, 60}});
        else w.has("/picture2.jpg, 3: lab 1.25 -5 0");
    }
    result(w.bad.empty(), "An ESP32-CAM takes pictures and keeps them on its card", w.bad.empty() ? say("a stream, one buffer and two, its light, JPEGs of up to %d kB, in C++ and in MicroPython", kilo) : w.bad);
}

// ---- What sketches do with memory and files ----------------------------------------------------------------------------------------------------
const char* const kMemorySketch = R"_(struct Blob { int x, y; float weight; };
struct Holder { char* words; int n; };
int16_t* samples = nullptr;
float* window;
char* line;
Holder h;
void fill(uint8_t* to, size_t n, uint8_t with) { for (size_t i = 0; i < n; i++) to[i] = with; }
void show(const char* what) { Serial.println(what); }
void setup() {
  Serial.begin(115200);
  samples = (int16_t*)calloc(8, sizeof(int16_t));
  samples[2] = -300;
  for (int i = 0; i < 8; i++) Serial.printf("%d ", samples[i]);
  Serial.println();
  window = static_cast<float*>(malloc(4 * sizeof(float)));
  for (int i = 0; i < 4; i++) window[i] = i / 4.0;
  Serial.println(window[3], 3);
  uint8_t* big = (uint8_t*)heap_caps_malloc(320 * 240, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (big == NULL) { Serial.println("no memory"); return; }
  fill(big, 320 * 240, 7);
  Serial.println(big[320 * 240 - 1]);
  heap_caps_free(big);
  Blob* many = (Blob*)malloc(5 * sizeof(Blob));
  many[4].y = 9; many[4].weight = 0.5;
  Serial.printf("%d %.1f\n", many[4].y, many[4].weight);
  free(many);
  Serial.println(malloc(8000000) ? "yes" : "NULL");
  uint8_t raw[8] = {1, 0, 2, 0, 0xff, 0xff, 0, 0x80};
  const int16_t* w = (const int16_t*)raw;
  Serial.printf("%d %d %d %d\n", w[0], w[1], w[2], w[3]);
  uint8_t four[4];
  float pi = 3.14159;
  memcpy(four, &pi, 4);
  Serial.printf("%02x %02x %02x %02x\n", four[0], four[1], four[2], four[3]);
  Serial.printf("%d %d %d\n", ESP.getPsramSize(), ESP.getFreePsram() > 3000000, psramFound());
  line = (char*)malloc(32);
  snprintf(line, 32, "%d-%s", 5, "five");
  line[0] = '6';
  show(line);
  Serial.println(strlen(line));
  free(line);
  line = NULL;
  Serial.println(line == NULL);
  h.words = new char[16];
  strcpy(h.words, "held");
  strcat(h.words, " fast");
  Serial.println(String(h.words) + "!");
  delete[] h.words;
}
void loop() {}
)_";
const char* const kFilesSketch = R"_(#include "FS.h"
#include <LittleFS.h>
enum class Way { Up, Down };
Way way = Way::Down;
int next() { static int k = 4; return --k; }
void listDir(fs::FS &fs, const char *dirname, uint8_t levels) {
  File root = fs.open(dirname);
  if (!root) { Serial.println("- failed to open directory"); return; }
  if (!root.isDirectory()) { Serial.println(" - not a directory"); return; }
  File file = root.openNextFile();
  while (file) {
    if (file.isDirectory()) {
      Serial.printf("  DIR : %s\n", file.name());
      if (levels) listDir(fs, file.path(), levels - 1);
    } else Serial.printf("  FILE: %s  SIZE: %d\n", file.name(), file.size());
    file = root.openNextFile();
  }
}
void setup() {
  Serial.begin(115200);
  if (!LittleFS.begin(true)) { Serial.println("LittleFS Mount Failed"); return; }
  Serial.println(LittleFS.mkdir("/mydir") ? "made" : "mkdir failed");
  if (File f = LittleFS.open("/mydir/hello2.txt", FILE_WRITE)) { f.print("Hello2"); f.close(); }
  else Serial.println("cannot write");
  if (File f = LittleFS.open("/none/x.txt", FILE_WRITE)) Serial.println("wrong"); else Serial.println(f ? "?" : "no such folder");
  listDir(LittleFS, "/", 1);
  Serial.println(LittleFS.rmdir("/mydir") ? "wrong" : "not empty");
  Serial.println(LittleFS.remove("/mydir/hello2.txt") && LittleFS.rmdir("/mydir") ? "gone" : "still there");
  File f = LittleFS.open("/hello.txt", "w"); f.print("Hello "); f.close();
  f = LittleFS.open("/hello.txt", FILE_APPEND); f.print("World!\r\n"); f.close();
  Serial.println(LittleFS.rename("/hello.txt", "/foo.txt"));
  f = LittleFS.open("/foo.txt");
  while (f.available()) Serial.write(f.read());
  f.close();
  Serial.println(LittleFS.exists("/hello.txt"));
  static uint8_t buf[512];
  f = LittleFS.open("/big.bin", FILE_WRITE);
  for (int i = 0; i < 128; i++) { buf[0] = i; f.write(buf, 512); }
  f.close();
  f = LittleFS.open("/big.bin");
  f.seek(127 * 512);
  Serial.printf("%d %d %d\n", f.size(), f.read(), f.position());
  f.close();
  Serial.printf("%d of %d\n", LittleFS.usedBytes(), LittleFS.totalBytes());
  f = LittleFS.open("/set.csv", "w"); f.println("12,3.5"); f.printf("%d,%.2f\n", 7, 0.25); f.close();
  f = LittleFS.open("/set.csv", "r");
  while (f.available()) {
    int a = f.parseInt(); f.read();
    float b = f.parseFloat();
    String rest = f.readStringUntil('\n');
    Serial.printf("%d / %.2f / %d\n", a, b, rest.length());
  }
  f.close();
  // What is declared in a condition
  if (int n = next()) Serial.println(n); else Serial.println("zero");
  while (int k = next()) { int m = k * 2; Serial.println(m); if (k == 2) continue; }
  if (Way::Down == way) Serial.println("down");
  if (const char* t = "text") Serial.println(t);
  if (auto v = 2.5) Serial.println(v);
}
void loop() {}
)_";
void testSketchMemory() {
    std::string bad;
    {
        Filming f(Is::EspCam, kMemorySketch, true, false);
        f.go(2.0, "fast!");
        if (const std::string d = apart(f.said(), "0 0 -300 0 0 0 0 0 \n0.750\n7\n9 0.5\nNULL\n1 2 -1 -32768\nd0 0f 49 40\n4192123 1 1\n6-five\n6\n1\nheld fast!\n"); !d.empty()) bad += " memory:" + d;
    }
    {
        Filming f(Is::Esp32, kFilesSketch, true, false);
        f.go(6.0, "2.50");
        if (const std::string d = apart(f.said(), "made\nno such folder\n  DIR : mydir\n  FILE: hello2.txt  SIZE: 6\nnot empty\ngone\n1\nHello World!\n0\n65536 127 65025\n69632 of 1441792\n12 / 3.50 / 1\n7 / 0.25 / 0\n3\n4\n2\ndown\ntext\n2.50\n"); !d.empty())
            bad += " files:" + d;
        const std::string* csv = f.file("set.csv");
        if (!csv || *csv != "12,3.5\r\n7,0.25\n") bad += " set.csv is not as it was written;";
    }
    result(bad.empty(), "Sketches allot memory, and keep files in the flash", bad.empty() ? "malloc of all kinds, casts, text of one's own; LittleFS with folders, 64 kB, numbers read from a file" : bad);
}

// ---- Networks in sketches and in MicroPython ------------------------------------------------------------------------------------------------------
std::string asHeader(const std::string& name, const std::string& bytes) {
    std::string s = "const unsigned char " + name + "[] = {";
    for (size_t k = 0; k < bytes.size(); ++k) s += (k % 16 ? "" : "\n ") + say(" 0x%02x,", static_cast<unsigned>(static_cast<unsigned char>(bytes[k])));
    return s + "\n};\nconst int " + name + "_len = " + std::to_string(bytes.size()) + ";\n";
}
const char* const kResolverSketch = R"_(#include <TensorFlowLite_ESP32.h>
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/schema/schema_generated.h"
#include "sine_model.h"
using namespace tflite;
uint8_t arena[3 * 1024];
void setup() {
  Serial.begin(115200);
  const Model* model = GetModel(sine_model);
  Serial.println(model->version() == TFLITE_SCHEMA_VERSION);
  static MicroMutableOpResolver<4> wrong;
  wrong.AddConv2D();
  static MicroInterpreter one(model, wrong, arena, sizeof(arena));
  Serial.println(one.AllocateTensors() == kTfLiteOk ? "wrong" : "without FULLY_CONNECTED it does not work");
  static MicroMutableOpResolver<1> right;
  right.AddFullyConnected();
  static MicroInterpreter two(model, right, arena, 300);
  Serial.println(two.AllocateTensors() == kTfLiteOk ? "wrong" : "nor with too small an arena");
  static MicroInterpreter interpreter(model, right, arena, sizeof(arena));
  if (interpreter.AllocateTensors() != kTfLiteOk) { Serial.println("no"); return; }
  TfLiteTensor* in = interpreter.input(0);
  TfLiteTensor* out = interpreter.output(0);
  Serial.printf("%s %d %d\n", TfLiteTypeGetName(in->type), in->dims->size, in->bytes);
  float worst = 0;
  for (int k = 0; k < 63; k++) {
    in->data.f[0] = k * 0.1f;
    if (interpreter.Invoke() != kTfLiteOk) return;
    worst = max(worst, fabsf(out->data.f[0] - sinf(k * 0.1f)));
  }
  Serial.printf("worst %.4f\n", worst);
}
void loop() {}
)_";
const char* const kArduinoSketch = R"_(#include <ArduTFLite.h>
#include "sine_model.h"
constexpr int kTensorArenaSize = 3000;
alignas(16) byte tensorArena[kTensorArenaSize];
void setup() {
  Serial.begin(115200);
  if (!modelInit(sine_model, tensorArena, kTensorArenaSize)) { Serial.println("no model"); while (true); }
  float worst = 0;
  for (int k = 0; k < 63; k++) {
    modelSetInput(k * 0.1f, 0);
    if (!modelRunInference()) return;
    worst = max(worst, abs(modelGetOutput(0) - sin(k * 0.1f)));
  }
  Serial.print("worst "); Serial.println(worst, 4);
}
void loop() {}
)_";
const char* const kEloquentSketch = R"_(#include <EloquentTinyML.h>
#include "sine_model.h"
#define NUMBER_OF_INPUTS 1
#define NUMBER_OF_OUTPUTS 1
#define TENSOR_ARENA_SIZE 3*1024
Eloquent::TinyML::TfLite<NUMBER_OF_INPUTS, NUMBER_OF_OUTPUTS, TENSOR_ARENA_SIZE> ml;
void setup() {
  Serial.begin(115200);
  ml.begin(sine_model);
  float worst = 0;
  for (int k = 0; k < 63; k++) {
    float input[1] = { k * 0.1f };
    float predicted = ml.predict(input);
    worst = max(worst, fabsf(predicted - sinf(k * 0.1f)));
  }
  Serial.printf("worst %.4f\n", worst);
}
void loop() {}
)_";
const char* const kMicroNetwork = R"_(import microlite, math
x = y = 0.0
def before(it):
    it.getInputTensor(0).setValue(0, x)
def after(it):
    global y
    y = it.getOutputTensor(0).getValue(0)
with open("sine.tflite", "rb") as f:
    it = microlite.interpreter(f.read(), 3000, before, after)
worst = 0.0
for k in range(63):
    x = k * 0.1
    it.invoke()
    worst = max(worst, abs(y - math.sin(x)))
print("worst %.4f" % worst)
)_";
// While another core works a network out, the circuit goes on up to the moment at which the board is ready. The program must not notice anything:
// neither in its results, nor in the times, nor in what its other thread does meanwhile.
const char* const kBeside = R"py(import threading, time
import numpy as np, onnxruntime, RPi.GPIO as GPIO

def number(n):
    return bytes([n & 127 | 128]) + number(n >> 7) if n > 127 else bytes([n])
def part(k, data):
    return bytes([8 * k + 2]) + number(len(data)) + data
def port(k, name, kind, *shape):
    return part(k, part(1, name) + part(2, part(1, bytes([8, kind]) + part(2, b"".join(part(1, b"\x08" + number(n)) for n in shape)))))
def node(op, takes, gives, more=b""):
    return part(1, b"".join(part(1, i) for i in takes) + b"".join(part(2, o) for o in gives) + part(4, op) + more)
def session(graph):  # a network in the bytes of an .onnx
    return onnxruntime.InferenceSession(b"\x08\x08" + part(7, graph + part(2, b"g")) + part(8, b"\x10\x0d"))

n = 256
names = [b"x"] + [b"a%d" % k for k in range(5)] + [b"y"]
even = session(b"".join(node(b"MatMul", [names[k], b"x"], [names[k + 1]]) for k in range(6)) + port(11, b"x", 1, n, n) + port(12, b"y", 1, n, n))
body = (node(b"Identity", [b"on"], [b"more"]) + node(b"MatMul", [b"v", b"x"], [b"w"]) + part(2, b"b") + port(11, b"k", 7) + port(11, b"on", 9) + port(11, b"v", 1, n, n)
        + port(12, b"more", 9) + port(12, b"w", 1, n, n))
uneven = session(node(b"Loop", [b"many", b"", b"x"], [b"y"], part(5, part(1, b"body") + part(6, body) + b"\xa0\x01\x05")) + port(11, b"many", 7) + port(11, b"x", 1, n, n)
                 + port(12, b"y", 1, n, n))
x = np.eye(n, dtype=np.float32)[np.random.default_rng(1).permutation(n)]

GPIO.setmode(GPIO.BCM)
GPIO.setup(17, GPIO.OUT)
beats = []
def beat():
    while not over:
        GPIO.output(17, len(beats) % 2)
        beats.append(time.monotonic())
        time.sleep(0.0005)
over = False
threading.Thread(target=beat).start()

def run(name, net, feed, power):
    begin = time.monotonic()
    y = net.run(None, feed)[0]
    end = time.monotonic()
    lines.append(f"{name} {begin:.7f} {end:.7f} {int(np.array_equal(y, np.linalg.matrix_power(x, power)))}")
lines = []
for k in range(5):
    run("even", even, {"x": x}, 7)
for many in 6, 6, 3, 3, 6, 3:
    run("uneven", uneven, {"many": np.array(many), "x": x}, many + 1)
over = True
apart = np.diff(beats)
print("\n".join(lines))
print(f"beats {len(beats)} {apart.min():.7f} {apart.max():.7f}")
)py";
void testMeanwhile() {
    Filming f(Is::Pi5, kBeside, false, false);
    Spot    at;
    if (f.d.sheet.pinAt("PI1.GPIO17", at)) f.d.probe("beat", at.x, at.y);
    f.l.update(f.d.sheet);
    // In pictures so short that this PC is hardly ever ready at once.
    std::vector<double> stood;  // when the circuit had to wait for it
    const int           pin = f.computer().kind().pin("GPIO17"), pi = placeOf(f.d.sheet, "PI1");
    int                 edges = 0;
    bool                was   = false;
    const auto          from  = std::chrono::steady_clock::now();
    while (f.l.error().empty() && !f.is().program().over() && f.l.time() < 5.0 && std::chrono::steady_clock::now() - from < std::chrono::seconds(60)) {
        f.l.run(1e-4, 2e-4);
        if (f.is().program().waits()) stood.push_back(f.l.time());
        const bool high = f.l.volts(pi, pin) > 1.65;
        edges += high != was, was = high;
    }
    const std::string                said = f.said();
    std::string                      bad;
    std::vector<std::array<double, 2>> evenOnes, unevenOnes;
    std::istringstream               lines(said);
    double                           beats = 0.0, least = 0.0, most = 0.0;
    for (std::string line; std::getline(lines, line);) {
        std::istringstream words(line);
        std::string        name;
        double             begin = 0.0, end = 0.0;
        int                right = 0;
        if (line.compare(0, 6, "beats ") == 0) {
            words >> name >> beats >> least >> most;
            continue;
        }
        words >> name >> begin >> end >> right;
        if (name != "even" && name != "uneven") continue;
        if (right != 1) bad += " \"" + line + "\";";
        (name == "even" ? evenOnes : unevenOnes).push_back({begin, end});
    }
    if (evenOnes.size() != 5 || unevenOnes.size() != 6) return result(false, "The circuit goes on beside a network", said);
    const auto   takes = [](const std::array<double, 2>& r) { return r[1] - r[0]; };
    const double one = takes(evenOnes[1]), full = takes(unevenOnes[1]), half = takes(unevenOnes[3]);
    for (size_t k = 1; k < 5; ++k)
        if (std::fabs(takes(evenOnes[k]) - one) > 1e-6) bad += say(" a run takes %.4f ms instead of %.4f;", 1e3 * takes(evenOnes[k]), 1e3 * one);
    // The third one has half as much to do as the lab had counted on. From then on it does not count on this network any more.
    const double should[] = {full, full, full, half, full, half};
    for (size_t k = 1; k < 6; ++k)
        if (std::fabs(takes(unevenOnes[k]) - should[k]) > 1e-6) bad += say(" run %zu of the uneven one takes %.4f ms instead of %.4f;", k + 1, 1e3 * takes(unevenOnes[k]), 1e3 * should[k]);
    if (half > 0.6 * full || half < 0.4 * full) bad += say(" half the work takes %.4f ms instead of half of %.4f;", 1e3 * half, 1e3 * full);
    if (most - least > 1e-5 || std::fabs(edges - beats) > 2.0) bad += say(" the other thread's beats are %.4f to %.4f ms apart, and %d of %.0f are to be seen at the pin;", 1e3 * least, 1e3 * most, edges, beats);
    int         early = 0;
    std::string where;
    for (const double t : stood)
        for (size_t k = 1; k < 5; ++k)
            if (t > evenOnes[k][0] - 1e-5 && t < evenOnes[k][0] + 0.8 * one && ++early < 8) where += say(" %.4f ms (%.4f to %.4f)", 1e3 * t, 1e3 * evenOnes[k][0], 1e3 * evenOnes[k][1]);
    if (early) bad += say(" the circuit stood still %d times while it could have gone on: at", early) + where + ";";
    result(bad.empty(), "The circuit goes on beside a network", bad.empty() ? say("runs of %.2f ms while a pin blinks: always as long, the right results, %d even beats; this PC was not ready in time %zu times", 1e3 * one, edges, stood.size()) : bad);
}
void testSketchNetworks() {
    Wanted            w;
    const std::string model = modelNamed("sine.tflite"), header = asHeader("sine_model", model);
    std::string       told;
    const auto        tries = [&](const char* name, Is board, const char* program, bool sketch) {
        Filming f(board, program, sketch, false);
        if (sketch) f.computer().files.put("sine_model.h", header);
        else f.computer().files.put("sine.tflite", model);
        f.go(5.0, "worst 0.");
        w.text                          = f.said();
        const std::vector<double> worst = after(w.text, "worst");
        if (worst.size() != 1 || worst[0] > 0.05 || worst[0] <= 0.0) w.bad += std::string(" ") + name + ": " + w.text + ";";
        else told += std::string(told.empty() ? "" : ", ") + name + say(" %.4f", worst[0]);
    };
    tries("TensorFlow Lite Micro", Is::Esp32, kResolverSketch, true);
    w.has("1"), w.has("without FULLY_CONNECTED it does not work"), w.has("nor with too small an arena"), w.has("FLOAT32 2 4");
    tries("ArduTFLite", Is::Pico, kArduinoSketch, true);
    tries("EloquentTinyML", Is::EspCam, kEloquentSketch, true);
    tries("microlite", Is::Esp32, kMicroNetwork, false);
    result(w.bad.empty(), "Networks in sketches and in MicroPython", w.bad.empty() ? "the learned sine is off by at most: " + told : w.bad);
}

}  // namespace
