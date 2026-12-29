// =============================================================================
//  circuit/books_camera.cpp  -  the libraries for cameras
// =============================================================================
//  picamera2 and what it needs of libcamera, for a Raspberry Pi. The pictures come from
//  _camera (camera_python.cpp); what is here is how one asks for them.
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int           kPi = Book::Pi;
const std::vector<Book> kBooks = {
    {"libcamera.controls", kPi, R"py(
from enum import IntEnum
_kind = lambda name, words: IntEnum(name, words, start=0)
AfModeEnum = _kind("AfModeEnum", "Manual Auto Continuous")
AfRangeEnum = _kind("AfRangeEnum", "Normal Macro Full")
AfSpeedEnum = _kind("AfSpeedEnum", "Normal Fast")
AfMeteringEnum = _kind("AfMeteringEnum", "Auto Windows")
AfTriggerEnum = _kind("AfTriggerEnum", "Start Cancel")
AfPauseEnum = _kind("AfPauseEnum", "Immediate Deferred Resume")
AfStateEnum = _kind("AfStateEnum", "Idle Scanning Focused Failed")
AfPauseStateEnum = _kind("AfPauseStateEnum", "Running Pausing Paused")
AeMeteringModeEnum = _kind("AeMeteringModeEnum", "CentreWeighted Spot Matrix Custom")
AeConstraintModeEnum = _kind("AeConstraintModeEnum", "Normal Highlight Shadows Custom")
AeExposureModeEnum = _kind("AeExposureModeEnum", "Normal Short Long Custom")
AeFlickerModeEnum = _kind("AeFlickerModeEnum", "Off Manual Auto")
AeStateEnum = _kind("AeStateEnum", "Idle Searching Converged")
AwbModeEnum = _kind("AwbModeEnum", "Auto Incandescent Tungsten Fluorescent Indoor Daylight Cloudy Custom")
HdrModeEnum = _kind("HdrModeEnum", "Off MultiExposureUnmerged MultiExposure SingleExposure Night")
class draft:
    NoiseReductionModeEnum = _kind("NoiseReductionModeEnum", "Off Fast HighQuality Minimal ZSL")
)py", nullptr},
    {"libcamera", kPi, R"py(
import libcamera.controls as controls
__version__ = "0.5.2"
class Transform:
    def __init__(self, rotation=0, hflip=False, vflip=False, transpose=False):
        if rotation % 90:
            raise ValueError("Invalid rotation")
        h, v, t = {0: (0, 0, 0), 90: (1, 0, 1), 180: (1, 1, 0), 270: (0, 1, 1)}[rotation % 360]
        self.hflip, self.vflip, self.transpose = bool(h) != bool(hflip), bool(v) != bool(vflip), bool(t) != bool(transpose)
    def __eq__(self, other):
        return isinstance(other, Transform) and (self.hflip, self.vflip, self.transpose) == (other.hflip, other.vflip, other.transpose)
    def __repr__(self):
        names = ("identity", "hflip", "vflip", "hvflip", "transpose", "rot270", "rot90", "rot180transpose")
        return "<libcamera.Transform '%s'>" % names[self.hflip + 2 * self.vflip + 4 * self.transpose]
class ColorSpace:
    def __init__(self, name="sYCC"):
        self._name = name
    def __repr__(self):
        return "<libcamera.ColorSpace '%s'>" % self._name
    def __eq__(self, other):
        return isinstance(other, ColorSpace) and other._name == self._name
    Raw = staticmethod(lambda: ColorSpace("RAW"))
    Srgb = staticmethod(lambda: ColorSpace("sRGB"))
    Sycc = staticmethod(lambda: ColorSpace("sYCC"))
    Smpte170m = staticmethod(lambda: ColorSpace("SMPTE170M"))
    Rec709 = staticmethod(lambda: ColorSpace("Rec709"))
class Rectangle:
    def __init__(self, *a):
        if len(a) == 2 and isinstance(a[0], tuple):
            a = a[0] + a[1]
        self.x, self.y, self.width, self.height = (0, 0) + a if len(a) == 2 else a if len(a) == 4 else (0, 0, 0, 0)
    def to_tuple(self):
        return self.x, self.y, self.width, self.height
    def __repr__(self):
        return "libcamera.Rectangle(%d, %d, %d, %d)" % self.to_tuple()
class Size:
    def __init__(self, width=0, height=0):
        self.width, self.height = width, height
    def __repr__(self):
        return "libcamera.Size(%d, %d)" % (self.width, self.height)
)py", nullptr},
    {"picamera2.configuration", kPi, R"py(
from picamera2.controls import Controls
class Configuration:
    _ALLOWED_FIELDS, _FIELD_CLASS_MAP, _FORWARD_FIELDS = (), {}, {}
    def __init__(self, d={}):
        if isinstance(d, Configuration):
            d = d.make_dict()
        for k, v in d.items():
            setattr(self, k, v)
    def __setattr__(self, name, value):
        if name in self._ALLOWED_FIELDS:
            if name in self._FIELD_CLASS_MAP and value is not None:
                value = self._FIELD_CLASS_MAP[name](value)
            super().__setattr__(name, value)
        elif name in self._FORWARD_FIELDS:
            setattr(getattr(self, self._FORWARD_FIELDS[name]), name, value)
        else:
            raise RuntimeError(f"Invalid field '{name}'")
    def __getattr__(self, name):
        if name in self._FORWARD_FIELDS:
            return getattr(getattr(self, self._FORWARD_FIELDS[name]), name)
        raise AttributeError(f"'{type(self).__name__}' object has no attribute '{name}'")
    def update(self, update_dict):
        for k, v in update_dict.items():
            setattr(self, k, v)
    def make_dict(self):
        d = {}
        for k in self._ALLOWED_FIELDS:
            if hasattr(self, k):
                v = getattr(self, k)
                d[k] = v.make_dict() if isinstance(v, (Configuration, Controls)) else v
        return d
    def __repr__(self):
        return type(self).__name__ + "(" + repr(self.make_dict()) + ")"
class StreamConfiguration(Configuration):
    _ALLOWED_FIELDS = ("size", "format", "stride", "framesize", "preserve_ar")
    def align(self, optimal=True):
        step = (64 if self.format in ("YUV420", "YVU420") else 32) if optimal else 2
        self.size = (self.size[0] - self.size[0] % step, self.size[1] - self.size[1] % 2)
class SensorConfiguration(Configuration):
    _ALLOWED_FIELDS = ("output_size", "bit_depth")
class CameraConfiguration(Configuration):
    _ALLOWED_FIELDS = ("use_case", "transform", "colour_space", "buffer_count", "queue", "main", "lores", "raw", "controls", "sensor", "display", "encode")
    _FIELD_CLASS_MAP = {"main": StreamConfiguration, "lores": StreamConfiguration, "raw": StreamConfiguration, "sensor": SensorConfiguration}
    _FORWARD_FIELDS = {"size": "main", "format": "main"}
    def __init__(self, d={}, picam2=None):
        d = dict(d.make_dict() if isinstance(d, Configuration) else d)
        d["controls"] = Controls(picam2, controls=d.get("controls") or {})
        super().__init__(d)
    def enable_lores(self, onoff=True):
        self.lores = {"size": self.main.size, "format": "YUV420", "preserve_ar": False} if onoff else None
    def enable_raw(self, onoff=True):
        self.raw = {"size": self.main.size, "format": "SRGGB10_CSI2P"} if onoff else None
    def align(self, optimal=True):
        self.main.align(optimal)
        if self.lores is not None:
            self.lores.align(optimal)
)py", nullptr},
    {"picamera2.controls", kPi, R"py(
_known = ("AeConstraintMode", "AeEnable", "AeExposureMode", "AeFlickerMode", "AeFlickerPeriod", "AeMeteringMode", "AfMetering", "AfMode", "AfPause", "AfRange", "AfSpeed", "AfTrigger", "AfWindows",
          "AnalogueGain", "AwbEnable", "AwbMode", "Brightness", "ColourGains", "ColourTemperature", "Contrast", "ExposureTime", "ExposureValue", "FrameDurationLimits", "FrameRate", "HdrMode", "LensPosition",
          "NoiseReductionMode", "Saturation", "ScalerCrop", "ScalerCrops", "Sharpness", "StatsOutputEnable", "SyncFrames", "SyncMode")
class Controls:
    def __init__(self, picam2, controls={}):
        super().__setattr__("_picam2", picam2)
        super().__setattr__("_all", {})
        self.set_controls(controls)
    def __setattr__(self, name, value):
        if name not in _known:
            raise RuntimeError(f"Control {name} is not advertised by libcamera")
        self._all[name] = value
        if getattr(self._picam2, "controls", None) is self:
            self._picam2._heed({name: value})
    def __getattr__(self, name):
        if name in self._all:
            return self._all[name]
        raise AttributeError(f"'Controls' object has no attribute '{name}'")
    def set_controls(self, controls):
        controls = controls.make_dict() if isinstance(controls, Controls) else controls
        for name in controls:
            if name not in _known:
                raise RuntimeError(f"Control {name} is not advertised by libcamera")
        self._all.update(controls)
        if getattr(self._picam2, "controls", None) is self:
            self._picam2._heed(controls)
    def make_dict(self):
        return dict(self._all)
    def __enter__(self):
        return self
    def __exit__(self, *e):
        pass
    def __repr__(self):
        return "<Controls: " + repr(self._all) + ">"
)py", nullptr},
    {"picamera2.request", kPi, R"py(
import io, time
import numpy as np
from PIL import Image
_orders = {"BGR888": "RGB", "RGB888": "BGR", "XBGR8888": "RGBA", "XRGB8888": "BGRA", "YUV420": "YUV420"}
class CompletedRequest:
    def __init__(self, picam2, frame, config):
        self.picam2, self._frame, self.config, self.ref_count = picam2, frame, config, 1
        self._arrays, self._shared = {}, False
    def acquire(self):
        if self.ref_count == 0:
            raise RuntimeError("CompletedRequest: acquiring lock with ref_count 0")
        self.ref_count += 1
    def release(self):
        if self.ref_count == 0:
            raise RuntimeError("CompletedRequest: releasing with ref_count 0")
        self.ref_count -= 1
        if self.ref_count == 0 and not self._shared:
            self._arrays = {}
    def _array(self, name):
        if name not in self._arrays:
            of = self.config.get(name)
            if of is None:
                raise RuntimeError(f"Stream {repr(name)} is not defined")
            if name == "raw":
                raise RuntimeError("the lab's cameras give no raw pictures: only main and lores")
            w, h = of["size"]
            self._arrays[name] = self.picam2._film.picture(self._frame[0], w, h, _orders[of["format"]])
        return self._arrays[name]
    def make_array(self, name="main"):
        return self._array(name).copy()
    def make_buffer(self, name="main"):
        return self._array(name).reshape(-1).copy()
    def get_metadata(self):
        return self.picam2._metadata(self._frame)
    def make_image(self, name="main", width=None, height=None):
        a, kind = self._array(name), self.config[name]["format"]
        if kind == "YUV420":
            raise RuntimeError("Stream format YUV420 not supported for PIL images")
        im = Image.fromarray(a[:, :, :3] if kind in ("BGR888", "XBGR8888") else a[:, :, 2::-1])
        return im.resize((width or im.width, height or im.height)) if width or height else im
    def save(self, name, file_output, format=None, exif_data=None):
        if format is None and not isinstance(file_output, str):
            raise RuntimeError("Cannot determine format to save")
        if self.config[name]["format"] == "YUV420":
            raise RuntimeError("Stream format YUV420 not supported for PIL images")
        self.make_image(name).save(file_output, format=format, quality=self.picam2.options.get("quality", 90), compress_level=self.picam2.options.get("compress_level", 1))
class MappedArray:
    def __init__(self, request, stream, reshape=True, write=True):
        self._request, self._stream, self._reshape = request, stream, reshape
        self.array = None
    def __enter__(self):
        a = self._request._array(self._stream)
        self.array = a if self._reshape else a.reshape(-1)
        return self
    def __exit__(self, *e):
        self.array = None
)py", nullptr},
    {"picamera2.picamera2", kPi, R"py(
import _camera, sys, threading, time
from enum import Enum
from libcamera import ColorSpace, Transform, controls as _c
from picamera2.configuration import CameraConfiguration, Configuration
from picamera2.controls import Controls
from picamera2.request import CompletedRequest, MappedArray
_used = set()
class Preview(Enum):
    NULL = 0
    DRM = 1
    QT = 2
    QTGL = 3
_filters = {"imx708": ("RGGB", 0), "imx219": ("RGGB", 0), "ov5647": ("GBRG", 2)}
class _Captured:
    def __init__(self, request):
        self._request = request
    def __enter__(self):
        return self._request
    def __exit__(self, *e):
        self._request.release()
def _cameras():
    return [c for c in _camera.found() if c[5]]
class Picamera2:
    CRITICAL, ERROR, WARNING, INFO, DEBUG = 50, 40, 30, 20, 10
    @staticmethod
    def set_logging(level=30, output=None, msg=None):
        pass
    @staticmethod
    def global_camera_info():
        all = []
        for k, c in enumerate(_cameras()):
            all.append({"Model": c[0], "Location": 2, "Rotation": 180 if c[0] != "ov5647" else 0, "Id": "/base/soc/i2c0mux/i2c@%d/%s@%s" % (1 - k, c[0], {"imx708": "1a", "imx219": "10"}.get(c[0], "36")), "Num": k})
        return all
    @staticmethod
    def load_tuning_file(tuning_file, dir=None):
        return {"version": 2.0, "target": "bcm2835", "algorithms": []}
    @staticmethod
    def find_tuning_algo(tuning, name):
        return {}
    def __init__(self, camera_num=0, verbose_console=None, tuning=None, allocator=None):
        if isinstance(camera_num, dict):
            camera_num = camera_num["Num"]
        self.camera_idx = self.global_camera_info()[camera_num]["Num"]
        if self.camera_idx in _used:
            print("Camera __init__ sequence did not complete.", file=sys.stderr)
            raise RuntimeError("Camera __init__ sequence did not complete.")  # (it belongs to somebody: only close() gives it back)
        _used.add(self.camera_idx)
        time.sleep(0.2)
        self._about = about = _cameras()[self.camera_idx]
        self._film = _camera.stream([k for k, c in enumerate(_camera.found()) if c[5]][self.camera_idx])
        model, w, h, cell = about[0], about[2], about[3], about[4]
        order, number = _filters[model]
        self.sensor_format, self.sensor_resolution = "S" + order + "10_CSI2P", (w, h)
        self.sensor_modes = [{"format": "S" + order + "10_CSI2P", "unpacked": "S" + order + "10", "bit_depth": 10, "size": (m[0], m[1]), "fps": m[6], "crop_limits": m[2:6], "exposure_limits": (30, 60000000, None)} for m in about[11]]
        self.camera_properties = {"Model": model, "UnitCellSize": (cell, cell), "Location": 2, "Rotation": 180 if model != "ov5647" else 0, "ColorFilterArrangement": number, "PixelArraySize": (w, h),
                                  "PixelArrayActiveAreas": [(8, 8, w, h)], "ScalerCropMaximum": (0, 0, w, h), "SensorSensitivity": 1.0}
        self.camera_controls = {"AeEnable": (False, True, True), "AeConstraintMode": (0, 3, 0), "AeExposureMode": (0, 3, 0), "AeMeteringMode": (0, 3, 0), "AnalogueGain": (about[7], about[8], 1.0), "AwbEnable": (False, True, None),
                                "AwbMode": (0, 7, 0), "Brightness": (-1.0, 1.0, 0.0), "ColourGains": (0.0, 32.0, None), "Contrast": (0.0, 32.0, 1.0), "ExposureTime": (30, 60000000, 20000), "ExposureValue": (-8.0, 8.0, 0.0),
                                "FrameDurationLimits": (int(1e6 / about[11][0][6]), 120000000, 33333), "NoiseReductionMode": (0, 4, 0), "Saturation": (0.0, 32.0, 1.0), "ScalerCrop": ((0, 0, 64, 64), (0, 0, w, h), (0, 0, w, h)), "Sharpness": (0.0, 16.0, 1.0)}
        if about[6]:
            self.camera_controls.update({"AfMode": (0, 2, 0), "AfTrigger": (0, 1, 0), "LensPosition": (0.0, 15.0, 1.0), "AfRange": (0, 2, 0), "AfSpeed": (0, 1, 0)})
        self.options, self.camera_config, self.started, self.is_open = {}, None, False, True
        self._given, self._last, self._pre, self._post, self._title, self._overlay = -1, None, None, None, None, None
        self._window, self._encoders, self._pump, self._news, self._latest, self._manual = None, [], None, threading.Condition(), None, {}
        self.controls = Controls(self)
        self.preview_configuration = CameraConfiguration(self.create_preview_configuration(), self)
        self.still_configuration = CameraConfiguration(self.create_still_configuration(), self)
        self.video_configuration = CameraConfiguration(self.create_video_configuration(), self)

    # ---- What it is to give
    def _create(self, use_case, size, format, main, lores, raw, transform, colour_space, buffer_count, duration, noise, controls, display, encode, queue, sensor):
        def stream(start, updates):
            for key, value in updates.items():
                if key in ("bit_depth", "crop_limits", "exposure_limits", "fps", "unpacked"):
                    continue
                if key not in ("format", "size", "stride", "preserve_ar"):
                    raise ValueError(f"Bad key '{key}': valid stream configuration keys are ('format', 'size', 'stride', 'preserve_ar')")
                start[key] = value
            w, h = start["size"]
            start["size"] = (int(w) // 2 * 2, int(h) // 2 * 2)
            return start
        main = stream({"format": format, "size": size, "preserve_ar": True}, main)
        lores = None if lores is None else stream({"format": "YUV420", "size": main["size"], "preserve_ar": False}, lores)
        raw = None if raw is None else stream({"format": self.sensor_format, "size": main["size"]}, raw)
        all = {"NoiseReductionMode": noise, "FrameDurationLimits": duration}
        if "FrameRate" in controls:
            del all["FrameDurationLimits"]
        all.update(controls)
        return {"use_case": use_case, "transform": transform or Transform(), "colour_space": colour_space or ColorSpace.Sycc(), "buffer_count": buffer_count, "queue": queue, "main": main, "lores": lores, "raw": raw,
                "controls": all, "sensor": dict(sensor), "display": display, "encode": encode}
    def create_preview_configuration(self, main={}, lores=None, raw={}, transform=None, colour_space=None, buffer_count=4, controls={}, display="main", encode="main", queue=True, sensor={}, use_case="preview"):
        return self._create(use_case, (640, 480), "XBGR8888", main, lores, raw, transform, colour_space, buffer_count, (100, 83333), 3, controls, display, encode, queue, sensor)
    def create_still_configuration(self, main={}, lores=None, raw={}, transform=None, colour_space=None, buffer_count=1, controls={}, display=None, encode=None, queue=True, sensor={}, use_case="still"):
        return self._create(use_case, self.sensor_resolution, "BGR888", main, lores, raw, transform, colour_space, buffer_count, (100, 1000000000), 2, controls, display, encode, queue, sensor)
    def create_video_configuration(self, main={}, lores=None, raw={}, transform=None, colour_space=None, buffer_count=6, controls={}, display="main", encode="main", queue=True, sensor={}, use_case="video"):
        return self._create(use_case, (1280, 720), "XBGR8888", main, lores, raw, transform, colour_space or ColorSpace.Rec709(), buffer_count, (33333, 33333), 1, controls, display, encode, queue, sensor)
    def _named(self, config):
        if config is None:
            return self.create_preview_configuration()
        if isinstance(config, str):
            if config not in ("preview", "still", "video"):
                raise RuntimeError(f"Unrecognised camera configuration {config}")
            config = getattr(self, config + "_configuration")
        return config.make_dict() if isinstance(config, Configuration) else config
    def _best(self, w, h):
        def score(wanted, there):
            s = wanted - there
            if s < 0:
                s = -s / 8
            return 2 * s if s else 0
        all = [score(w, m["size"][0]) + score(h, m["size"][1]) + 1500 * score(w / h, m["size"][0] / m["size"][1]) for m in self.sensor_modes]
        return all.index(min(all))
    def configure(self, camera_config="preview"):
        if self.started:
            raise RuntimeError("Camera must be stopped before configuring")
        c = self._named(camera_config)
        for name in ("main", "lores"):
            of = c.get(name)
            if of is None:
                continue
            if of["format"] not in ("BGR888", "RGB888", "XBGR8888", "XRGB8888", "YUV420"):
                raise RuntimeError(f"Unrecognised format {of['format']}" if of["format"] not in ("YUYV", "YVYU", "UYVY", "VYUY", "YVU420", "R8") else f"the lab's cameras do not know the format {of['format']}")
            if of["size"][0] > 8192 or of["size"][1] > 8192 or min(of["size"]) < 16:
                raise RuntimeError(f"Requested stream size {of['size']} is not possible")
        if c.get("lores") and (c["lores"]["size"][0] > c["main"]["size"][0] or c["lores"]["size"][1] > c["main"]["size"][1]):
            raise RuntimeError("lores stream dimensions may not exceed main stream")
        time.sleep(0.03)
        wanted = (c.get("sensor") or {}).get("output_size") or (c.get("raw") or c["main"])["size"]
        self._mode = self._best(*wanted)
        x, y, wide, high = self.sensor_modes[self._mode]["crop_limits"]
        w, h = c["main"]["size"]
        if wide * h > high * w:
            x, wide = x + (wide - high * w // h) // 4 * 2, high * w // h // 2 * 2
        else:
            y, high = y + (high - wide * h // w) // 4 * 2, wide * h // w // 2 * 2
        self._crop = (x, y, wide, high)
        t = c.get("transform") or Transform()
        self.camera_config = c
        self.camera_ctrl_info = self.camera_controls
        self._film.wish("x", x, "y", y, "wide", wide, "high", high, "mirrored", t.hflip, "upsideDown", t.vflip)
        self._manual = {}
        self._heed(dict(c.get("controls") or {}))
    configure_ = configure
    def camera_configuration(self):
        return self.camera_config
    def stream_configuration(self, name="main"):
        return self.camera_config[name]
    def align_configuration(self, config, optimal=True):
        for name in ("main", "lores"):
            if config.get(name):
                step = (64 if config[name]["format"] == "YUV420" else 32) if optimal else 2
                config[name]["size"] = (config[name]["size"][0] // step * step, config[name]["size"][1] // 2 * 2)

    # ---- Controls
    def set_controls(self, controls):
        self.controls.set_controls(controls)
    def _heed(self, some):
        w = []
        for name, v in some.items():
            if name == "FrameRate":
                v = (int(1e6 / v), int(1e6 / v))
                name = "FrameDurationLimits"
            if name == "ExposureTime":
                w += ["exposure", v * 1e-6]
            elif name == "AnalogueGain":
                w += ["gain", v]
            elif name == "AeEnable":
                f = self._last
                w += ["exposure", 0, "gain", 0] if v or not f else ["exposure", some.get("ExposureTime", f[2] * 1e6) * 1e-6, "gain", some.get("AnalogueGain", f[3])]
            elif name == "ColourGains":
                w += ["red", v[0], "blue", v[1]]
            elif name == "AwbEnable":
                f = self._last
                w += ["red", 0, "blue", 0] if v or not f else ["red", some.get("ColourGains", f[6:8])[0], "blue", some.get("ColourGains", f[6:8])[1]]
            elif name == "FrameDurationLimits":
                w += ["shortest", v[0] * 1e-6, "longest", v[1] * 1e-6]
            elif name == "ScalerCrop":
                v = v.to_tuple() if hasattr(v, "to_tuple") else v
                w += ["x", v[0], "y", v[1], "wide", v[2], "high", v[3]]
            elif name in ("AfMode", "AfTrigger"):
                if not self._about[6]:
                    raise RuntimeError(f"Control {name} is not advertised by libcamera")
                w += ["focus", int(v)] if name == "AfMode" else ["seek", int(v) == 0]
            elif name in ("ExposureValue", "Brightness", "Contrast", "Saturation", "LensPosition", "AeExposureMode"):
                w += [{"ExposureValue": "steps", "Brightness": "bright", "Contrast": "contrast", "Saturation": "colours", "LensPosition": "lens", "AeExposureMode": "program"}[name], float(v)]
        if w:
            self._film.wish(*w)
    def _metadata(self, f):
        m = {"SensorTimestamp": f[1], "ScalerCrop": tuple(f[10:14]), "ExposureTime": round(f[2] * 1e6), "AnalogueGain": round(f[3], 6), "DigitalGain": round(f[4], 6), "FrameDuration": round(f[5] * 1e6),
             "AeLocked": f[14], "Lux": round(f[15], 2), "ColourGains": (round(f[6], 6), round(f[7], 6)), "ColourTemperature": 4500, "SensorTemperature": 32.0, "FocusFoM": 3000, "SensorBlackLevels": (4096, 4096, 4096, 4096)}
        if self._about[6]:
            m["LensPosition"], m["AfState"] = round(f[8], 4), f[9]
        return m
    def autofocus_cycle(self, wait=True, signal_function=None):
        self.set_controls({"AfMode": 1, "AfTrigger": 0})
        while self.capture_metadata()["AfState"] != 2:
            pass
        return True

    # ---- It runs
    def start(self, config=None, show_preview=False):
        if self.started:
            return
        if self.camera_config is None and config is None:
            config = "preview"
        if config is not None:
            self.configure(config)
        if show_preview:
            self.start_preview(show_preview)
        time.sleep(0.02)
        self._film.start(self._mode)
        self.started = True
        self._need()
    def stop(self):
        if self.started:
            self.started = False
            self._film.stop()
            if self._pump is not None and threading.current_thread() is not self._pump:
                with self._news:
                    self._news.notify_all()
                self._pump.join()
            self._pump = None
    def close(self):
        self.stop()
        self.stop_preview()
        if self.is_open:
            _used.discard(self.camera_idx)
        self.is_open = False
    def __enter__(self):
        return self
    def __exit__(self, *e):
        self.close()
    # A thread that looks at every picture: only if somebody wants that.
    def _need(self):
        if self.started and self._pump is None and (self._pre or self._post or self._window or self._encoders):
            self._pump = threading.Thread(target=self._pumps, daemon=True)
            self._pump.start()
    def _pumps(self):
        while self.started:
            try:
                f = self._film.next(self._given)
            except RuntimeError:
                if self.started:
                    raise
                break
            if not self.started:
                break
            r = CompletedRequest(self, f, self.camera_config)
            r._shared = True
            self._given, self._last = f[0], f
            if self._pre:
                self._pre(r)
            with self._news:
                self._latest = r
                self._news.notify_all()
            for e in list(self._encoders):
                e.encode(e.name or self.camera_config["encode"] or "main", r)
            if self._window:
                self._display(r)
            if self._post:
                self._post(r)
)py" R"py(    def _display(self, r):
        name = self.camera_config["display"] or "main"
        kind = self.camera_config[name]["format"]
        if kind == "YUV420":
            return
        a = r._array(name)
        title = self._window
        if self._title:
            m = r.get_metadata()
            title = " ".join(["%s %s" % (k, m.get(k, "INVALID")) for k in self._title])
        if self._overlay is not None and self._overlay.shape[:2] == a.shape[:2]:
            o, b = self._overlay, a.copy()
            much = o[:, :, 3:].astype("float32") / 255
            of = o[:, :, :3] if kind in ("BGR888", "XBGR8888") else o[:, :, 2::-1]
            b[:, :, :3] = (of * much + a[:, :, :3] * (1 - much)).astype("uint8")
            a = b
        if self._shown != title:
            _camera.hide(self._shown)
            self._shown = title
        _camera.show(title, a, kind in ("RGB888", "XRGB8888"))
    _shown = ""
    @property
    def pre_callback(self):
        return self._pre
    @pre_callback.setter
    def pre_callback(self, f):
        self._pre = f
        self._need()
    @property
    def post_callback(self):
        return self._post
    @post_callback.setter
    def post_callback(self, f):
        self._post = f
        self._need()
    @property
    def title_fields(self):
        return self._title
    @title_fields.setter
    def title_fields(self, all):
        self._title = all
    def start_preview(self, preview=None, **more):
        if preview is False or preview == Preview.NULL:
            return
        self._window = "QtGlPreview" if preview in (None, True, Preview.QTGL) else "QPicamera2" if preview == Preview.QT else "preview"
        self._need()
    def stop_preview(self):
        self._window = None
        _camera.hide(self._shown)
    def set_overlay(self, overlay):
        self._overlay = overlay

    # ---- Pictures
    def capture_request(self, wait=True, signal_function=None, flush=None):
        if not self.started:
            raise RuntimeError("Camera is not running: call start() first")
        since = time.monotonic_ns() if flush is True else flush or 0
        while True:
            if self._pump is None or threading.current_thread() is self._pump:
                f = self._film.next(self._given)
                self._given, self._last = f[0], f
                r = CompletedRequest(self, f, self.camera_config)
                if self._pre:
                    self._pre(r)
            else:
                with self._news:
                    while self.started and self._latest is None:
                        self._news.wait()
                    r, self._latest = self._latest, None
                if r is None:
                    raise RuntimeError("Camera has been stopped")
                r.acquire()
            if r._frame[1] >= since:
                return r
            r.release()
    def captured_request(self, wait=None, flush=None):
        return _Captured(self.capture_request(flush=flush))
    def _one(self, what, flush=None):
        r = self.capture_request(flush=flush)
        x = what(r)
        r.release()
        return x
    def capture_metadata(self, wait=True, signal_function=None):
        return self._one(lambda r: r.get_metadata())
    def capture_array(self, name="main", wait=None, signal_function=None):
        return self._one(lambda r: r.make_array(name) if r._shared or r._arrays else r._array(name))
    def capture_arrays(self, names=["main"], wait=None, signal_function=None):
        return self._one(lambda r: ([r.make_array(n) for n in names], r.get_metadata()))
    def capture_buffer(self, name="main", wait=None, signal_function=None):
        return self._one(lambda r: r.make_buffer(name))
    def capture_buffers(self, names=["main"], wait=None, signal_function=None):
        return self._one(lambda r: ([r.make_buffer(n) for n in names], r.get_metadata()))
    def capture_image(self, name="main", wait=None, signal_function=None):
        return self._one(lambda r: r.make_image(name))
    def capture_file(self, file_output, name="main", format=None, wait=None, signal_function=None, exif_data=None):
        return self._one(lambda r: (r.save(name, file_output, format=format), r.get_metadata())[1])
    def switch_mode(self, camera_config, wait=None, signal_function=None):
        self.stop()
        self.start(camera_config)
        return self.camera_config
    def _meanwhile(self, camera_config, what):
        before = self.camera_config
        self.switch_mode(camera_config)
        x = what()
        self.switch_mode(before)
        return x
    def switch_mode_and_capture_file(self, camera_config, file_output, name="main", format=None, wait=None, signal_function=None, delay=0, exif_data=None):
        return self._meanwhile(camera_config, lambda: self.capture_file(file_output, name, format))
    def switch_mode_and_capture_array(self, camera_config, name="main", wait=None, signal_function=None, delay=0):
        return self._meanwhile(camera_config, lambda: self.capture_array(name))
    def switch_mode_and_capture_image(self, camera_config, name="main", wait=None, signal_function=None, delay=0):
        return self._meanwhile(camera_config, lambda: self.capture_image(name))
    def switch_mode_and_capture_request(self, camera_config, wait=None, signal_function=None, delay=0):
        return self._meanwhile(camera_config, self.capture_request)
    def start_and_capture_files(self, name="image{:03d}.jpg", initial_delay=1, preview_mode="preview", capture_mode="still", num_files=1, delay=1, show_preview=True, exif_data=None):
        if self.started:
            self.stop()
        self.start(preview_mode if initial_delay else capture_mode, show_preview=show_preview)
        for i in range(num_files):
            time.sleep(delay if i else initial_delay)
            if initial_delay or i:
                self.switch_mode_and_capture_file(capture_mode, name.format(i))
            else:
                self.capture_file(name.format(i))
        self.stop()
    def start_and_capture_file(self, name="image.jpg", delay=1, preview_mode="preview", capture_mode="still", show_preview=True, exif_data=None):
        self.start_and_capture_files(name=name, initial_delay=delay, preview_mode=preview_mode, capture_mode=capture_mode, num_files=1, delay=0, show_preview=show_preview)

    # ---- Films
    def start_encoder(self, encoder, output=None, pts=None, quality=None, name=None):
        if output is not None:
            encoder.output = output
        if name is not None:
            encoder.name = name
        encoder.start(quality)
        self._encoders.append(encoder)
        self._need()
    def stop_encoder(self, encoders=None):
        for e in list(self._encoders) if encoders is None else encoders if isinstance(encoders, list) else [encoders]:
            self._encoders.remove(e)
            e.stop()
    def start_recording(self, encoder, output, pts=None, config=None, quality=None, name=None):
        if self.camera_config is None and config is None:
            config = "video"
        if config is not None:
            self.configure(config)
        self.start_encoder(encoder, output, pts=pts, quality=quality, name=name)
        self.start()
    def stop_recording(self):
        self.stop()
        self.stop_encoder()
    def start_and_record_video(self, output, encoder=None, config=None, quality=None, show_preview=False, duration=0, audio=False):
        from picamera2.encoders import H264Encoder
        self.configure(config or "video")
        if show_preview:
            self.start_preview(show_preview)
        self.start_recording(encoder or H264Encoder(), output, quality=quality)
        if duration:
            time.sleep(duration)
            self.stop_recording()
)py", nullptr},
    {"picamera2.outputs", kPi, R"py(
import builtins
class Output:
    def __init__(self, pts=None):
        self.recording = False
    def start(self):
        self.recording = True
    def stop(self):
        self.recording = False
    def outputframe(self, frame, keyframe=True, timestamp=None, packet=None, audio=False):
        pass
class FileOutput(Output):
    def __init__(self, file=None, pts=None, split=None):
        super().__init__(pts)
        self.fileoutput = file
    def start(self):
        self._own = isinstance(self.fileoutput, str)
        self._file = builtins.open(self.fileoutput, "wb") if self._own else self.fileoutput
        super().start()
    def stop(self):
        super().stop()
        if self._own:
            self._file.close()
    def outputframe(self, frame, keyframe=True, timestamp=None, packet=None, audio=False):
        if self.recording and self._file is not None:
            self._file.write(frame)
class FfmpegOutput(Output):
    def __init__(self, *a, **more):
        raise NotImplementedError("there is no ffmpeg on the lab's computers: FileOutput with a MJPEGEncoder writes a .mjpeg")
PyavOutput = CircularOutput = FfmpegOutput
)py", nullptr},
    {"picamera2.encoders", kPi, R"py(
import io
from enum import Enum
from picamera2.outputs import FileOutput, Output
class Quality(Enum):
    VERY_LOW = 0
    LOW = 1
    MEDIUM = 2
    HIGH = 3
    VERY_HIGH = 4
class Encoder:
    def __init__(self):
        self.output, self.name, self.running, self.frames_encoded = None, None, False, 0
    def start(self, quality=None):
        all = self.output if isinstance(self.output, list) else [self.output]
        self.output = [o if isinstance(o, Output) else FileOutput(o) for o in all]
        for o in self.output:
            o.start()
        self.running = True
    def stop(self):
        self.running = False
        for o in self.output:
            o.stop()
    def encode(self, stream, request):
        pass
class JpegEncoder(Encoder):
    def __init__(self, num_threads=4, q=None, colour_space=None, colour_subsampling="420"):
        super().__init__()
        self.q = q
    def start(self, quality=None):
        if self.q is None or quality is not None:
            self.q = {Quality.VERY_LOW: 25, Quality.LOW: 50, Quality.HIGH: 85, Quality.VERY_HIGH: 92}.get(quality, 75)
        super().start()
    def encode(self, stream, request):
        b = io.BytesIO()
        request.make_image(stream).save(b, format="JPEG", quality=self.q)
        for o in self.output:
            o.outputframe(b.getvalue(), True, request._frame[1] // 1000)
        self.frames_encoded += 1
class MJPEGEncoder(JpegEncoder):
    def __init__(self, bitrate=None):
        super().__init__()
class H264Encoder(Encoder):
    def __init__(self, *a, **more):
        raise NotImplementedError("the lab's Raspberry Pi has no H.264 encoder: use a MJPEGEncoder and write to a .mjpeg")
LibavH264Encoder = LibavMjpegEncoder = H264Encoder
)py", nullptr},
    {"picamera2", kPi, R"py(
from picamera2.picamera2 import Picamera2, Preview
from picamera2.request import CompletedRequest, MappedArray
from picamera2.configuration import CameraConfiguration, StreamConfiguration
from picamera2.controls import Controls
class Metadata:
    def __init__(self, metadata={}):
        self.__dict__.update(metadata)
    def make_dict(self):
        return dict(self.__dict__)
)py", nullptr},
};

}  // namespace

const std::vector<Book>& cameraBooks() { return kBooks; }

}  // namespace ckt
