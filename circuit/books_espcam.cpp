// =============================================================================
//  circuit/books_espcam.cpp  -  the ESP32-CAM's camera, for sketches and for MicroPython
// =============================================================================
//  Espressif's driver with its names, sizes, formats and settings (esp_camera.h), and the
//  two modules named camera that MicroPython knows for it. They stand on _camera
//  (camera_python.cpp), which fills the driver's buffers at the moments at which the real
//  one would.
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int           kHere = Book::Sketch, kMicro = Book::Micro;
const std::vector<Book> kBooks = {
    {"_espcam", kHere | kMicro, R"py(
import _camera as _c, _wires, time
SIZES = ((96, 96), (160, 120), (128, 128), (176, 144), (240, 176), (240, 240), (320, 240), (320, 320), (400, 296), (480, 320), (640, 480), (800, 600), (1024, 768), (1280, 720),
         (1280, 1024), (1600, 1200))
FORMATS = ("RGB565", "YUV422", None, "GREY", "JPEG", "RGB888", None, None, None, None)
BYTES = (2, 2, 1.5, 1, 0, 3, 1, 2, 2, 1)
STEPS = (-0.95, -0.25, 0, 0.21, 0.5)
WHITE = ((0, 0), (1.45, 1.29), (1.55, 1.22), (1.26, 1.57), (1.05, 1.79))
PINS = {"pwdn": 32, "reset": -1, "xclk": 0, "sda": 26, "scl": 27, "d7": 35, "d6": 34, "d5": 39, "d4": 36, "d3": 21, "d2": 19, "d1": 18, "d0": 5, "vsync": 25, "href": 23, "pclk": 22}
def log(kind, name, text): print("%s (%d) %s: %s" % (kind, time.ticks_ms(), name, text))
def quality(q):  # the sensor's 0 (best) to 63 as other programs count it, 1 to 100 (best)
    s = max(1, 4 * q)
    return int(5000 / s) if s >= 100 else int((200 - s) / 2)
class Status:  # what the sensor is set to
    def __init__(self):
        self.framesize, self.scale, self.binning, self.quality = 0, False, False, 12
        self.brightness = self.contrast = self.saturation = self.sharpness = self.denoise = self.special_effect = self.wb_mode = self.ae_level = 0
        self.awb = self.awb_gain = self.aec = self.agc = self.wpc = self.raw_gma = self.lenc = self.dcw = 1
        self.aec2 = self.agc_gain = self.gainceiling = self.bpc = self.hmirror = self.vflip = self.colorbar = 0
        self.aec_value = 168
class Driver:
    def __init__(self): self.film, self.dead, self.at = None, False, None
    def start(self, size, format, quality, count, latest, hertz, inside=False, pins=None):  # what was wrong: a number, 0: nothing
        if self.film is not None: return 0x103
        time.sleep(0.02)
        given = dict(PINS)
        given.update(pins or {})
        speaks = all([given[k] == PINS[k] for k in ("xclk", "sda", "scl")]) and given["pwdn"] in (32, -1)
        all_ = [k for k, c in enumerate(_c.found()) if c[0] == "ov2640"] if speaks else []
        if not all_:
            log("E", "camera", "Detected camera not supported.")
            log("E", "camera", "Camera probe failed with error 0x106(ESP_ERR_NOT_SUPPORTED)")
            return 0x106
        time.sleep(0.2)
        self.modes = _c.found()[all_[0]][11]
        if size >= len(SIZES):
            log("W", "camera", "The frame size exceeds the maximum for this sensor, it will be forced to the maximum possible value")
            size = len(SIZES) - 1
        w, h = SIZES[size]
        needs = w * h // 5 if format == 4 else int(w * h * BYTES[format])
        if FORMATS[format] is None or needs > 110000 and (inside or not _wires.extra()) or count * needs > (_wires.extra() if not inside else 230000):
            log("E", "cam_hal", "cam_dma_config(301): frame buffer malloc failed")
            log("E", "camera", "Camera config failed with error 0xffffffff")
            return -1
        self.film, self.count, self.latest, self.hertz, self.format = _c.stream(all_[0]), count, latest, hertz, format
        self.dead = any([given[k] != PINS[k] for k in given])  # nothing comes over the wrong wires
        self.set = Status()
        self.set.quality = quality
        self.size(size)
        return 0
    def size(self, size):
        self.set.framesize = size
        self.w, self.h = SIZES[size]
        k = 0 if size <= 8 else 1 if size <= 11 else 2
        self.film.stop()
        self.apply(k)
        self.film.start(k)
        self.film.pool(self.count, self.latest, self.w, self.h)
        self.at = k
    def apply(self, k=None):
        k, s = self.at if k is None else k, self.set
        rate = self.modes[k][6] * self.hertz / 20000000 / (1 if self.format == 4 else 4 if k == 0 else 8)
        wide = min(1600, 1200 * self.w / self.h)
        high = wide * self.h / self.w
        red, blue = (1.0, 1.0) if not s.awb else WHITE[s.wb_mode] if s.awb_gain else (0, 0)
        self.film.wish("shortest", 1 / rate, "longest", (2 if s.aec2 else 1) / rate, "exposure", 0 if s.aec else max(1, s.aec_value) / 1248 / rate, "gain", 0 if s.agc else s.agc_gain + 1,
                       "most", 2 << s.gainceiling, "steps", STEPS[s.ae_level + 2], "bright", 0.125 * s.brightness, "contrast", 1 + 0.125 * s.contrast, "colours", 1 + 0.22 * s.saturation,
                       "red", red, "blue", blue, "mirrored", s.hmirror, "upsideDown", s.vflip, "x", int((1600 - wide) / 2), "y", int((1200 - high) / 2), "wide", int(wide), "high", int(high))
    def get(self, seconds=4):  # the next picture: its number and the microseconds at which it began
        if self.dead:
            time.sleep(seconds)
            return None
        return self.film.get(seconds)
    def data(self, n, numbers, q=None):
        return self.film.data(n, FORMATS[self.format], quality(self.set.quality) if q is None else q, self.set.special_effect, self.set.colorbar, numbers)
    def back(self, n): self.film.back(n)
    def stop(self):
        if self.film is not None:
            self.film.stop()
            self.film = None
driver = Driver()
)py", nullptr},

    // ---- For sketches
    {"esp_err.h", kHere, R"py(
_names = {0: "ESP_OK", -1: "ESP_FAIL", 0x101: "ESP_ERR_NO_MEM", 0x102: "ESP_ERR_INVALID_ARG", 0x103: "ESP_ERR_INVALID_STATE", 0x104: "ESP_ERR_INVALID_SIZE", 0x105: "ESP_ERR_NOT_FOUND",
          0x106: "ESP_ERR_NOT_SUPPORTED", 0x107: "ESP_ERR_TIMEOUT", 0x20001: "ESP_ERR_CAMERA_NOT_DETECTED"}
def esp_err_to_name(e): return _names.get(e, "UNKNOWN ERROR")
def esp_error_check(e):
    if e: raise RuntimeError("ESP_ERROR_CHECK failed: esp_err_t 0x%x (%s): the board would start again" % (e & 0xffffffff, esp_err_to_name(e)))
)py", R"h(
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_NO_MEM 0x101
#define ESP_ERR_INVALID_ARG 0x102
#define ESP_ERR_INVALID_STATE 0x103
#define ESP_ERR_INVALID_SIZE 0x104
#define ESP_ERR_NOT_FOUND 0x105
#define ESP_ERR_NOT_SUPPORTED 0x106
#define ESP_ERR_TIMEOUT 0x107
#define ESP_ERROR_CHECK(x) esp_error_check(x)
const char* esp_err_to_name(esp_err_t code);
void esp_error_check(esp_err_t code);
)h"},
    {"esp_camera.h", kHere, R"py(
import _camera as _c, _wires, time
import _espcam as _d
_all = _d.driver
class timeval:
    def __init__(self, us): self.tv_sec, self.tv_usec = us // 1000000, us % 1000000
class camera_fb_t:
    def __init__(self, n, us):
        self._n, self.width, self.height, self.format, self.timestamp = n, _all.w, _all.h, _all.format, timeval(us)
        self.buf = _all.data(n, True)
        self.len = len(self.buf)
_known = ("d7", "d6", "d5", "d4", "d3", "d2", "d1", "d0", "vsync", "href", "pclk", "pwdn", "reset", "xclk")
def esp_camera_init(c):
    pins = {k: getattr(c, "pin_" + k) for k in _known}
    pins["sda"], pins["scl"] = c.pin_sccb_sda or c.pin_sscb_sda, c.pin_sccb_scl or c.pin_sscb_scl
    return _all.start(c.frame_size, c.pixel_format, min(63, max(0, c.jpeg_quality)), max(1, c.fb_count), c.grab_mode == 1, c.xclk_freq_hz or 20000000, c.fb_location == 1, pins)
def esp_camera_deinit():
    if _all.film is None: return 0x103
    _all.stop()
    return 0
def esp_camera_reconfigure(c):
    _all.stop()
    return esp_camera_init(c)
def esp_camera_fb_get():
    if _all.film is None: return None
    r = _all.get()
    if r is None:
        _d.log("W", "cam_hal", "Failed to get frame: timeout")
        return None
    return camera_fb_t(r[0], r[1])
def esp_camera_fb_return(fb):
    if fb is not None and _all.film is not None: _all.back(fb._n)
def esp_camera_return_all():
    if _all.film is not None: _all.size(_all.set.framesize)
def esp_camera_available_frames(): return _all.film is not None
def esp_camera_save_to_nvs(key): return 0
def esp_camera_load_from_nvs(key): return 0
class sensor_id_t: MIDH, MIDL, PID, VER = 0x7F, 0xA2, 0x26, 0x42
class sensor_t:
    def __init__(self):
        self.id, self.slv_addr, self.pixformat, self.xclk_freq_hz, self.status = sensor_id_t(), 0x30, _all.format, _all.hertz, _all.set
    def init_status(self, s): return 0
    def reset(self, s): return 0
    def set_pixformat(self, s, v): return 0 if v == _all.format else -1
    def set_framesize(self, s, v):
        if not 0 <= v < len(_d.SIZES): return -1
        _all.size(v)
        return 0
    def set_sharpness(self, s, v): return -1
    def set_denoise(self, s, v): return -1
    def set_quality(self, s, v):
        _all.set.quality = min(63, max(0, v))
        return 0
    def set_agc_gain(self, s, v): return self._to("agc_gain", min(30, max(0, v)))
    def set_aec_value(self, s, v): return self._to("aec_value", min(1200, max(0, v)))
    def get_reg(self, s, reg, mask): return 0
    def set_reg(self, s, reg, mask, value): return 0
    def set_pll(self, s, *more): return -1  # (the OV2640 has none that can be set)
    def set_xclk(self, s, timer, mhz):
        _all.hertz = 1000000 * mhz
        return self._to("scale", False)
    def set_res_raw(self, s, *more): return -1
    def _to(self, name, v):
        setattr(_all.set, name, v)
        _all.apply()
        return 0
def _sets(name, low, high): return lambda self, s, v: self._to(name, int(v)) if low <= v <= high else -1
for _name, _low, _high in (("contrast", -2, 2), ("brightness", -2, 2), ("saturation", -2, 2), ("gainceiling", 0, 6), ("colorbar", 0, 1), ("whitebal", 0, 1), ("gain_ctrl", 0, 1), ("exposure_ctrl", 0, 1),
                           ("hmirror", 0, 1), ("vflip", 0, 1), ("aec2", 0, 1), ("awb_gain", 0, 1), ("special_effect", 0, 6), ("wb_mode", 0, 4), ("ae_level", -2, 2), ("dcw", 0, 1), ("bpc", 0, 1),
                           ("wpc", 0, 1), ("raw_gma", 0, 1), ("lenc", 0, 1)):
    setattr(sensor_t, "set_" + _name, _sets({"whitebal": "awb", "gain_ctrl": "agc", "exposure_ctrl": "aec"}.get(_name, _name), _low, _high))
def esp_camera_sensor_get(): return None if _all.film is None else sensor_t()
# ---- From one form into another
def _turn(data, n, w, h, format, to, quality, out, out_len):
    r = _c.turn(data, n, w, h, _d.FORMATS[format], to, quality)
    if r is None: return False
    out[0], out_len[0] = r[2], len(r[2])
    return True
def fmt2jpg(src, n, w, h, format, quality, out, out_len): return _turn(src, n, w, h, format, "JPEG", quality, out, out_len)
def frame2jpg(fb, quality, out, out_len): return _turn(fb.buf, fb.len, fb.width, fb.height, fb.format, "JPEG", quality, out, out_len)
def fmt2bmp(src, n, w, h, format, out, out_len): return _turn(src, n, w, h, format, "BMP", 0, out, out_len)
def frame2bmp(fb, out, out_len): return _turn(fb.buf, fb.len, fb.width, fb.height, fb.format, "BMP", 0, out, out_len)
def _handed(data, n, w, h, format, quality, give, arg):  # the driver's encoder gives its bytes to a function of the sketch, piece by piece
    r = _c.turn(data, n, w, h, _d.FORMATS[format], "JPEG", quality)
    if r is None: return False
    b, k = r[2], 0
    while k < len(b):
        piece = b[k:k + 512]
        if give(arg, k, piece, len(piece)) != len(piece): return False
        k += len(piece)
    give(arg, k, None, 0)
    return True
def fmt2jpg_cb(src, n, w, h, format, quality, give, arg): return _handed(src, n, w, h, format, quality, give, arg)
def frame2jpg_cb(fb, quality, give, arg): return _handed(fb.buf, fb.len, fb.width, fb.height, fb.format, quality, give, arg)
def fmt2rgb888(src, n, format, to): return _c.turn(src, n, 0 if format == 4 else n // _d.BYTES[format], 1, _d.FORMATS[format], "RGB888", 0, to) is not None
def jpg2rgb565(src, n, to, scale):
    if scale: raise NotImplementedError("jpg2rgb565() with a smaller picture is not there: JPG_SCALE_NONE")
    r = _c.turn(src, n, 0, 0, "JPEG", "RGB565", 0, to)
    if r is None: return False
    k = r[2]
    to[0:k:2], to[1:k:2] = to[1:k:2], to[0:k:2]
    return True
)py", R"h(
#include <esp_err.h>
#include <time.h>
#define ESP_ERR_CAMERA_BASE 0x20000
#define ESP_ERR_CAMERA_NOT_DETECTED 0x20001
#define ESP_ERR_CAMERA_FAILED_TO_SET_FRAME_SIZE 0x20002
#define ESP_ERR_CAMERA_FAILED_TO_SET_OUT_FORMAT 0x20003
#define ESP_ERR_CAMERA_NOT_SUPPORTED 0x20004
#define OV9650_PID 0x96
#define OV7725_PID 0x77
#define OV2640_PID 0x26
#define OV3660_PID 0x3660
#define OV5640_PID 0x5640
#define OV7670_PID 0x76
#define NT99141_PID 0x1410
#define GC2145_PID 0x2145
#define GC032A_PID 0x232a
#define GC0308_PID 0x9b
#define JPG_SCALE_NONE 0
#define JPG_SCALE_2X 1
#define JPG_SCALE_4X 2
#define JPG_SCALE_8X 3
enum ledc_timer_t { LEDC_TIMER_0, LEDC_TIMER_1, LEDC_TIMER_2, LEDC_TIMER_3 };
enum ledc_channel_t { LEDC_CHANNEL_0, LEDC_CHANNEL_1, LEDC_CHANNEL_2, LEDC_CHANNEL_3, LEDC_CHANNEL_4, LEDC_CHANNEL_5, LEDC_CHANNEL_6, LEDC_CHANNEL_7 };
enum pixformat_t { PIXFORMAT_RGB565, PIXFORMAT_YUV422, PIXFORMAT_YUV420, PIXFORMAT_GRAYSCALE, PIXFORMAT_JPEG, PIXFORMAT_RGB888, PIXFORMAT_RAW, PIXFORMAT_RGB444, PIXFORMAT_RGB555 };
enum framesize_t { FRAMESIZE_96X96, FRAMESIZE_QQVGA, FRAMESIZE_128X128, FRAMESIZE_QCIF, FRAMESIZE_HQVGA, FRAMESIZE_240X240, FRAMESIZE_QVGA, FRAMESIZE_320X320, FRAMESIZE_CIF, FRAMESIZE_HVGA,
  FRAMESIZE_VGA, FRAMESIZE_SVGA, FRAMESIZE_XGA, FRAMESIZE_HD, FRAMESIZE_SXGA, FRAMESIZE_UXGA, FRAMESIZE_FHD, FRAMESIZE_P_HD, FRAMESIZE_P_3MP, FRAMESIZE_QXGA, FRAMESIZE_QHD, FRAMESIZE_WQXGA,
  FRAMESIZE_P_FHD, FRAMESIZE_QSXGA, FRAMESIZE_5MP, FRAMESIZE_INVALID };
enum gainceiling_t { GAINCEILING_2X, GAINCEILING_4X, GAINCEILING_8X, GAINCEILING_16X, GAINCEILING_32X, GAINCEILING_64X, GAINCEILING_128X };
enum camera_grab_mode_t { CAMERA_GRAB_WHEN_EMPTY, CAMERA_GRAB_LATEST };
enum camera_fb_location_t { CAMERA_FB_IN_PSRAM, CAMERA_FB_IN_DRAM };
struct camera_config_t {
  int pin_pwdn, pin_reset, pin_xclk, pin_sccb_sda, pin_sscb_sda, pin_sccb_scl, pin_sscb_scl;
  int pin_d7, pin_d6, pin_d5, pin_d4, pin_d3, pin_d2, pin_d1, pin_d0, pin_vsync, pin_href, pin_pclk;
  int xclk_freq_hz;
  ledc_timer_t ledc_timer;
  ledc_channel_t ledc_channel;
  pixformat_t pixel_format;
  framesize_t frame_size;
  int jpeg_quality;
  size_t fb_count;
  camera_fb_location_t fb_location;
  camera_grab_mode_t grab_mode;
  int sccb_i2c_port;
  size_t jpeg_buffer_size;
};
class camera_fb_t { public: uint8_t* buf; size_t len; size_t width; size_t height; pixformat_t format; timeval timestamp; };
class camera_status_t {
public:
  framesize_t framesize; bool scale; bool binning; uint8_t quality; int8_t brightness; int8_t contrast; int8_t saturation; int8_t sharpness; uint8_t denoise; uint8_t special_effect;
  uint8_t wb_mode; uint8_t awb; uint8_t awb_gain; uint8_t aec; uint8_t aec2; int8_t ae_level; uint16_t aec_value; uint8_t agc; uint8_t agc_gain; uint8_t gainceiling; uint8_t bpc; uint8_t wpc;
  uint8_t raw_gma; uint8_t lenc; uint8_t hmirror; uint8_t vflip; uint8_t dcw; uint8_t colorbar;
};
class sensor_id_t { public: uint8_t MIDH; uint8_t MIDL; uint16_t PID; uint8_t VER; };
class sensor_t {
public:
  sensor_id_t id; uint8_t slv_addr; pixformat_t pixformat; camera_status_t status; int xclk_freq_hz;
  int init_status(sensor_t* s); int reset(sensor_t* s); int set_pixformat(sensor_t* s, pixformat_t v); int set_framesize(sensor_t* s, framesize_t v); int set_contrast(sensor_t* s, int v);
  int set_brightness(sensor_t* s, int v); int set_saturation(sensor_t* s, int v); int set_sharpness(sensor_t* s, int v); int set_denoise(sensor_t* s, int v);
  int set_gainceiling(sensor_t* s, gainceiling_t v); int set_quality(sensor_t* s, int v); int set_colorbar(sensor_t* s, int v); int set_whitebal(sensor_t* s, int v);
  int set_gain_ctrl(sensor_t* s, int v); int set_exposure_ctrl(sensor_t* s, int v); int set_hmirror(sensor_t* s, int v); int set_vflip(sensor_t* s, int v); int set_aec2(sensor_t* s, int v);
  int set_awb_gain(sensor_t* s, int v); int set_agc_gain(sensor_t* s, int v); int set_aec_value(sensor_t* s, int v); int set_special_effect(sensor_t* s, int v); int set_wb_mode(sensor_t* s, int v);
  int set_ae_level(sensor_t* s, int v); int set_dcw(sensor_t* s, int v); int set_bpc(sensor_t* s, int v); int set_wpc(sensor_t* s, int v); int set_raw_gma(sensor_t* s, int v);
  int set_lenc(sensor_t* s, int v); int get_reg(sensor_t* s, int reg, int mask); int set_reg(sensor_t* s, int reg, int mask, int value); int set_xclk(sensor_t* s, int timer, int mhz);
  int set_pll(sensor_t* s, int bypass, int mul, int sys, int root, int pre, int seld5, int pclken, int pclk);
  int set_res_raw(sensor_t* s, int startX, int startY, int endX, int endY, int offsetX, int offsetY, int totalX, int totalY, int outputX, int outputY, bool scale, bool binning);
};
esp_err_t esp_camera_init(const camera_config_t* config);
esp_err_t esp_camera_deinit();
esp_err_t esp_camera_reconfigure(const camera_config_t* config);
camera_fb_t* esp_camera_fb_get();
void esp_camera_fb_return(camera_fb_t* fb);
void esp_camera_return_all();
bool esp_camera_available_frames();
sensor_t* esp_camera_sensor_get();
esp_err_t esp_camera_save_to_nvs(const char* key);
esp_err_t esp_camera_load_from_nvs(const char* key);
bool fmt2jpg(uint8_t* src, size_t src_len, uint16_t width, uint16_t height, pixformat_t format, uint8_t quality, uint8_t** out, size_t* out_len);
bool frame2jpg(camera_fb_t* fb, uint8_t quality, uint8_t** out, size_t* out_len);
typedef size_t (*jpg_out_cb)(void* arg, size_t index, const void* data, size_t len);
bool fmt2jpg_cb(uint8_t* src, size_t src_len, uint16_t width, uint16_t height, pixformat_t format, uint8_t quality, jpg_out_cb cb, void* arg);
bool frame2jpg_cb(camera_fb_t* fb, uint8_t quality, jpg_out_cb cb, void* arg);
bool fmt2bmp(uint8_t* src, size_t src_len, uint16_t width, uint16_t height, pixformat_t format, uint8_t** out, size_t* out_len);
bool frame2bmp(camera_fb_t* fb, uint8_t** out, size_t* out_len);
bool fmt2rgb888(const uint8_t* src, size_t src_len, pixformat_t format, uint8_t* rgb);
bool jpg2rgb565(const uint8_t* src, size_t src_len, uint8_t* out, int scale);
)h"},
    {"img_converters.h", kHere, "", "#include <esp_camera.h>\n"},
    {"sensor.h", kHere, "", "#include <esp_camera.h>\n"},
    {"fb_gfx.h", kHere, "", "#include <esp_camera.h>\n"},
    {"camera_pins.h", kHere, "", R"h(
#if defined(CAMERA_MODEL_WROVER_KIT) || defined(CAMERA_MODEL_ESP_EYE) || defined(CAMERA_MODEL_ESP32S3_EYE) || defined(CAMERA_MODEL_XIAO_ESP32S3) || defined(CAMERA_MODEL_M5STACK_PSRAM) || defined(CAMERA_MODEL_M5STACK_WIDE)
#error "The board of this circuit is an ESP32-CAM by AI-Thinker: #define CAMERA_MODEL_AI_THINKER"
#elif !defined(CAMERA_MODEL_AI_THINKER)
#error "Camera model not selected: #define CAMERA_MODEL_AI_THINKER"
#endif
#define PWDN_GPIO_NUM 32
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM 0
#define SIOD_GPIO_NUM 26
#define SIOC_GPIO_NUM 27
#define Y9_GPIO_NUM 35
#define Y8_GPIO_NUM 34
#define Y7_GPIO_NUM 39
#define Y6_GPIO_NUM 36
#define Y5_GPIO_NUM 21
#define Y4_GPIO_NUM 19
#define Y3_GPIO_NUM 18
#define Y2_GPIO_NUM 5
#define VSYNC_GPIO_NUM 25
#define HREF_GPIO_NUM 23
#define PCLK_GPIO_NUM 22
#define LED_GPIO_NUM 4
)h"},
    {"board_config.h", kHere, "", "#define CAMERA_MODEL_AI_THINKER\n#include <camera_pins.h>\n"},
    {"soc/soc.h", kHere, "", "#define WRITE_PERI_REG(reg, value)\n#define READ_PERI_REG(reg) 0\n"},
    {"soc/rtc_cntl_reg.h", kHere, "", "#define RTC_CNTL_BROWN_OUT_REG 0\n"},

    // ---- For MicroPython: first the module by C. Nadler, then the functions of the older one by M. Riva
    {"camera", kMicro, R"py(
import _wires
if not _wires.extra(): raise ImportError("no module named 'camera'")
import _espcam as _d
_all = _d.driver
class GainCeiling: X2, X4, X8, X16, X32, X64, X128 = 0, 1, 2, 3, 4, 5, 6
class GrabMode: WHEN_EMPTY, LATEST = 0, 1
class PixelFormat: RGB565, YUV422, YUV420, GRAYSCALE, JPEG, RGB888, RAW, RGB444, RGB555 = 0, 1, 2, 3, 4, 5, 6, 7, 8
class FrameSize:
    R96X96, QQVGA, R128x128, QCIF, HQVGA, R240X240, QVGA, R320X320, CIF, HVGA, VGA, SVGA, XGA, HD, SXGA, UXGA = range(16)
    FHD, P_HD, P_3MP, QXGA, QHD, WQXGA, P_FHD, QSXGA, R2592X1944 = range(16, 25)
def _mapped(q):
    if not 0 <= q <= 100: raise ValueError("jpeg quality must be in range 0-100")
    return 63 - q * 63 // 100
_plain = {"contrast": ("contrast", -2, 2), "brightness": ("brightness", -2, 2), "saturation": ("saturation", -2, 2), "gainceiling": ("gainceiling", 0, 6), "colorbar": ("colorbar", 0, 1), "whitebal": ("awb", 0, 1),
          "gain_ctrl": ("agc", 0, 1), "exposure_ctrl": ("aec", 0, 1), "hmirror": ("hmirror", 0, 1), "vflip": ("vflip", 0, 1), "aec2": ("aec2", 0, 1), "awb_gain": ("awb_gain", 0, 1), "agc_gain": ("agc_gain", 0, 30),
          "aec_value": ("aec_value", 0, 1200), "special_effect": ("special_effect", 0, 6), "wb_mode": ("wb_mode", 0, 4), "ae_level": ("ae_level", -2, 2), "dcw": ("dcw", 0, 1), "bpc": ("bpc", 0, 1), "wpc": ("wpc", 0, 1),
          "raw_gma": ("raw_gma", 0, 1), "lenc": ("lenc", 0, 1)}
_switches = ("colorbar", "whitebal", "gain_ctrl", "exposure_ctrl", "hmirror", "vflip", "aec2", "awb_gain", "dcw", "bpc", "wpc", "raw_gma", "lenc")
_only = None
class Camera:
    def __init__(self, *, data_pins=None, pclk_pin=22, vsync_pin=25, href_pin=23, sda_pin=26, scl_pin=27, xclk_pin=0, xclk_freq=20000000, powerdown_pin=32, reset_pin=-1, pixel_format=PixelFormat.RGB565,
                 frame_size=FrameSize.QQVGA, jpeg_quality=85, fb_count=1, grab_mode=GrabMode.WHEN_EMPTY, init=True, i2c=None, jpeg_buffer_size=0):
        global _only
        if _only is not None: _only.deinit()
        pins = [int(str(p)[4:-1]) if str(p)[:4] == "Pin(" else p for p in ((data_pins or [5, 18, 19, 21, 36, 39, 34, 35]) + [pclk_pin, vsync_pin, href_pin, xclk_pin, powerdown_pin, reset_pin, sda_pin, scl_pin])]
        if len(pins) != 16: raise ValueError("data_pins must have 8 elements")
        self._pins = dict(zip(("d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7", "pclk", "vsync", "href", "xclk", "pwdn", "reset", "sda", "scl"), pins))
        self._how = [frame_size, pixel_format, _mapped(jpeg_quality), fb_count, grab_mode == 1, xclk_freq * 1000000 if xclk_freq < 1000 else xclk_freq]
        self._has, self._on, _only = None, False, self
        if init: self.init()
    def init(self):
        if self._on: return
        size, format, quality, count, latest, hertz = self._how
        if _all.start(size, format, quality, count, latest, hertz, False, self._pins): raise OSError("Failed to capture initial frame. Construct a new object with appropriate configuration.")
        self._on = True
    def deinit(self):
        if self._on: _all.stop()
        self._on, self._has = False, None
    def reconfigure(self, frame_size=None, pixel_format=None, grab_mode=None, fb_count=None):
        self.deinit()
        for k, v in ((0, frame_size), (1, pixel_format), (3, fb_count), (4, None if grab_mode is None else grab_mode == 1)):
            if v is not None: self._how[k] = v
        self.init()
    def free_buffer(self):
        if self._has is not None: _all.back(self._has)
        self._has = None
    def frame_available(self): return self._on
    def capture(self):
        if not self._on: raise OSError("Camera not initialized")
        self.free_buffer()
        r = _all.get()
        if r is None: return None
        self._has = r[0]
        return memoryview(_all.data(r[0], False))
    async def acapture(self, timeout_ms=4000): return self.capture()
    def __enter__(self): return self
    def __exit__(self, *e): self.deinit()
    def __getattr__(self, name):
        s, set_ = _all.set, name[:4]
        if set_ == "set_": return lambda v: setattr(self, name[4:], v)
        if set_ == "get_": return lambda: getattr(self, name[4:])
        if name in _plain:
            v = getattr(s, _plain[name][0])
            return bool(v) if name in _switches else v
        if name == "quality": return round((63 - s.quality) * 100 / 63)
        if name == "frame_size": return s.framesize
        if name == "pixel_format": return self._how[1]
        if name == "grab_mode": return int(self._how[4])
        if name == "fb_count": return self._how[3]
        if name == "pixel_width": return _all.w
        if name == "pixel_height": return _all.h
        if name == "max_frame_size": return FrameSize.UXGA
        if name == "sensor_name": return "OV2640"
        if name == "supports_jpeg": return True
        if name in ("sharpness", "denoise"): return 0
        raise AttributeError("'Camera' object has no attribute '" + name + "'")
    def __setattr__(self, name, v):
        if name[0] == "_": return object.__setattr__(self, name, v)
        if name == "frame_size":
            _all.size(min(v, 15))
            self._how[0], self._has = v, None
        elif name == "quality": _all.set.quality = _mapped(v)
        elif name in _plain:
            field, low, high = _plain[name]
            if not low <= v <= high: raise ValueError("Invalid setting for " + name)
            setattr(_all.set, field, int(v))
            _all.apply()
        elif name in ("sharpness", "denoise"): raise ValueError("Invalid setting for " + name)
        else: raise AttributeError("read-only property")
)py" R"py(
RGB565, YUV422, GRAYSCALE, JPEG = 0, 1, 3, 4
DRAM, PSRAM = 1, 0
XCLK_10MHz, XCLK_20MHz = 10000000, 20000000
FRAME_96X96, FRAME_QQVGA, FRAME_QCIF, FRAME_HQVGA, FRAME_240X240, FRAME_QVGA, FRAME_CIF, FRAME_HVGA, FRAME_VGA, FRAME_SVGA, FRAME_XGA, FRAME_HD, FRAME_SXGA, FRAME_UXGA = 0, 1, 3, 4, 5, 6, 8, 9, 10, 11, 12, 13, 14, 15
FRAME_FHD, FRAME_P_HD, FRAME_P_3MP, FRAME_QXGA, FRAME_QHD, FRAME_WQXGA, FRAME_P_FHD, FRAME_QSXGA = 16, 17, 18, 19, 20, 21, 22, 23
WB_NONE, WB_SUNNY, WB_CLOUDY, WB_OFFICE, WB_HOME = 0, 1, 2, 3, 4
EFFECT_NONE, EFFECT_NEG, EFFECT_BW, EFFECT_RED, EFFECT_GREEN, EFFECT_BLUE, EFFECT_RETRO = 0, 1, 2, 3, 4, 5, 6
def init(id=0, *, format=JPEG, framesize=FRAME_VGA, quality=12, d0=5, d1=18, d2=19, d3=21, d4=36, d5=39, d6=34, d7=35, vsync=25, href=23, pclk=22, pwdn=32, reset=-1, xclk=0, siod=26, sioc=27,
         xclk_freq=XCLK_10MHz, fb_size=1, fb_location=DRAM):
    pins = {"d0": d0, "d1": d1, "d2": d2, "d3": d3, "d4": d4, "d5": d5, "d6": d6, "d7": d7, "vsync": vsync, "href": href, "pclk": pclk, "pwdn": pwdn, "reset": reset, "xclk": xclk, "sda": siod, "scl": sioc}
    if _all.film is not None: _all.stop()
    if _all.start(framesize, format, quality, fb_size, False, xclk_freq, fb_location == DRAM, pins): raise OSError("Camera Init Failed")
    return True
def deinit():
    _all.stop()
    return True
def capture():
    if _all.film is None: return False
    r = _all.get()
    if r is None:
        _d.log("E", "camera", "Camera capture Failed")
        return False
    b = _all.data(r[0], False)
    _all.back(r[0])
    return b
def _set(name, v):
    if _all.film is None: return False
    setattr(_all.set, name, v)
    _all.apply()
def framesize(v): _all.size(v)
def quality(v): _all.set.quality = v
def flip(v): _set("vflip", v)
def mirror(v): _set("hmirror", v)
def contrast(v): _set("contrast", v)
def saturation(v): _set("saturation", v)
def brightness(v): _set("brightness", v)
def speffect(v): _set("special_effect", v)
def whitebalance(v): _set("wb_mode", v)
)py", nullptr},
    {"acamera", kMicro, "from camera import Camera, GrabMode, PixelFormat, FrameSize, GainCeiling\n", nullptr}};

}  // namespace

const std::vector<Book>& espCamBooks() { return kBooks; }

}  // namespace ckt
