// =============================================================================
//  circuit/books_colour.cpp  -  libraries for RGB LEDs, and for colours
// =============================================================================
//  For a Raspberry Pi: colorzero, whose Color gpiozero's RGBLED takes and gives,
//  and adafruit_rgbled. For a Pico: the RGBLED of picozero, which blinks and fades
//  through as many colours as one likes. For sketches: RGBLed.h. All of it is
//  written anew, after what their documentation says.
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

const std::vector<Book> kBooks = {
    // ---- Raspberry Pi: colours, in all the ways to write them, and sums with them
    {"colorzero", Book::Pi, R"py(
from collections import namedtuple
from math import atan2, cos, degrees, exp, pi, radians, sin, sqrt
import colorsys
from PIL.ImageColor import colormap as _names

RGB = namedtuple("RGB", "r g b")
HLS = namedtuple("HLS", "h l s")
HSV = namedtuple("HSV", "h s v")
YIQ = namedtuple("YIQ", "y i q")
YUV = namedtuple("YUV", "y u v")
CMY = namedtuple("CMY", "c m y")
CMYK = namedtuple("CMYK", "c m y k")
XYZ = namedtuple("XYZ", "x y z")
Lab = namedtuple("Lab", "l a b")
Luv = namedtuple("Luv", "l u v")

def _cut(x):
    return max(0.0, min(1.0, float(x)))
def linear(steps):
    for i in range(steps):
        yield i / (steps - 1) if steps > 1 else 0.0
def ease_in(steps):
    for t in linear(steps):
        yield t * t
def ease_out(steps):
    for t in linear(steps):
        yield t * (2 - t)
def ease_in_out(steps):
    for t in linear(steps):
        yield 2 * t * t if t < 0.5 else 1 - 2 * (1 - t) * (1 - t)

# ---- One property of a colour: a number that knows what it is of
class _Part:
    def __init__(self, x=0):
        self._x = float(x)
    def __float__(self): return self._x
    def __int__(self): return int(self._x)
    def __bool__(self): return self._x != 0
    def __hash__(self): return hash(self._x)
    def __round__(self, n=None): return round(self._x, n)
    def __format__(self, how): return format(self._x, how)
    def __eq__(self, o): return self._x == (o._x if isinstance(o, _Part) else o)
    def __lt__(self, o): return self._x < float(o)
    def __le__(self, o): return self._x <= float(o)
    def __gt__(self, o): return self._x > float(o)
    def __ge__(self, o): return self._x >= float(o)
    def __neg__(self): return -self._x
    def __abs__(self): return abs(self._x)
    def __add__(self, o): return o + self if isinstance(o, Color) else self._x + float(o)
    def __radd__(self, o): return float(o) + self._x
    def __sub__(self, o): return self._x - float(o)
    def __rsub__(self, o): return float(o) - self._x
    def __mul__(self, o): return o * self if isinstance(o, Color) else self._x * float(o)
    def __rmul__(self, o): return float(o) * self._x
    def __truediv__(self, o): return self._x / float(o)
    def __rtruediv__(self, o): return float(o) / self._x
    def __pow__(self, o): return self._x ** float(o)
    def __mod__(self, o): return self._x % float(o)
    def __repr__(self): return "%s(%g)" % (type(self).__name__, self._x)
class Red(_Part): pass
class Green(_Part): pass
class Blue(_Part): pass
class Saturation(_Part): pass
class Lightness(_Part): pass
class Luma(_Part): pass
class Hue(_Part):
    def __init__(self, n=None, deg=None, rad=None):
        if n is None:
            n = deg / 360 if deg is not None else rad / (2 * pi) if rad is not None else 0
        self._x = float(n) % 1.0
    @property
    def deg(self): return self._x * 360
    @property
    def rad(self): return self._x * 2 * pi
    def __repr__(self): return "Hue(deg=%s)" % round(self.deg, 10)

# ---- From one way to write a colour to another
def _to_linear(c): return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4
def _from_linear(c): return 12.92 * c if c <= 0.0031308 else 1.055 * c ** (1 / 2.4) - 0.055
_WHITE = 0.95047, 1.0, 1.08883
def _xyz(r, g, b):
    r, g, b = _to_linear(r), _to_linear(g), _to_linear(b)
    return 0.4124564 * r + 0.3575761 * g + 0.1804375 * b, 0.2126729 * r + 0.7151522 * g + 0.072175 * b, 0.0193339 * r + 0.119192 * g + 0.9503041 * b
def _lightness(y): return 116 * y ** (1 / 3) - 16 if y > 216 / 24389 else y * 24389 / 27
def _yuv(r, g, b):
    y = 0.299 * r + 0.587 * g + 0.114 * b
    return y, (b - y) / (1 - 0.114) * 0.436, (r - y) / (1 - 0.299) * 0.615
def _hex(s):
    c = _names.get(s.strip().lower(), s)
    h = c[1:] if c[:1] == "#" else ""
    if len(h) == 3:
        h = "".join([x * 2 for x in h])
    if len(h) != 6 or h.strip("0123456789abcdefABCDEF"):
        raise ValueError("%r is not a color: it takes the name of one, '#rgb' or '#rrggbb'" % s)
    return tuple([int(h[k:k + 2], 16) / 255 for k in (0, 2, 4)])
_LONG = {"red": "r", "green": "g", "blue": "b", "hue": "h", "lightness": "l", "saturation": "s", "value": "v", "cyan": "c", "magenta": "m", "yellow": "y", "black": "k"}

def _sixteen(k):  # those of an old terminal: eight, and the same again brighter
    return [0.75 if k == 7 else 0.5] * 3 if k in (7, 8) else [(k >> i & 1) * (1.0 if k > 7 else 0.5) for i in (0, 1, 2)]

class Color(namedtuple("Color", "r g b")):
    repr_style = "default"
    def __init__(self, *args, **kwargs):
        args = tuple(args[0]) if len(args) == 1 and not isinstance(args[0], (str, int)) else args
        if kwargs and not args:
            names = {_LONG.get(k, k): v for k, v in kwargs.items()}
            kind = {"bgr": "rgb", "uvy": "yuv", "iqy": "yiq", "hls": "hls", "hsv": "hsv", "xyz": "xyz", "abl": "lab", "luv": "luv", "cmy": "cmy", "ckmy": "cmyk"}.get("".join(sorted(names)))
            if kind and len(names) == len(kwargs):
                row = tuple([float(names[k]) for k in kind])
                if kind == "yuv" and not (0 <= row[0] <= 1 and abs(row[1]) <= 0.436 and abs(row[2]) <= 0.615):
                    kind = "yuv_bytes"
                if kind == "rgb" and max(row) > 1:
                    kind = "rgb_bytes"
                return super().__init__(*getattr(type(self), "from_" + kind)(*row))
        elif len(args) == 1 and not kwargs:
            n = args[0]
            return super().__init__(*(_hex(n) if isinstance(n, str) else ((n & 255) / 255, (n >> 8 & 255) / 255, (n >> 16 & 255) / 255)))
        elif len(args) == 3 and not kwargs and min(args) >= 0 and max(args) <= 255:
            return super().__init__(*[float(x) / (1 if max(args) <= 1 else 255) for x in args])
        raise ValueError("a Color takes a name, '#rrggbb', three numbers from 0 to 1 (or from 0 to 255), or names like h=, s=, v=")
    @classmethod
    def from_string(cls, s): return cls(*_hex(s))
    @classmethod
    def from_rgb(cls, r, g, b): return cls(_cut(r), _cut(g), _cut(b))
    @classmethod
    def from_rgb_bytes(cls, r, g, b): return cls(r / 255, g / 255, b / 255)
    @classmethod
    def from_rgb24(cls, n): return cls(n)
    @classmethod
    def from_rgb565(cls, n): return cls((n >> 11 & 31) / 31, (n >> 5 & 63) / 63, (n & 31) / 31)
    @classmethod
    def from_hls(cls, h, l, s): return cls.from_rgb(*colorsys.hls_to_rgb(h, l, s))
    @classmethod
    def from_hsv(cls, h, s, v): return cls.from_rgb(*colorsys.hsv_to_rgb(h, s, v))
    @classmethod
    def from_yiq(cls, y, i, q): return cls.from_rgb(*colorsys.yiq_to_rgb(y, i, q))
    @classmethod
    def from_cmy(cls, c, m, y): return cls.from_rgb(1 - c, 1 - m, 1 - y)
    @classmethod
    def from_cmyk(cls, c, m, y, k): return cls.from_rgb((1 - c) * (1 - k), (1 - m) * (1 - k), (1 - y) * (1 - k))
    @classmethod
    def from_yuv(cls, y, u, v):
        r, b = y + v * 0.701 / 0.615, y + u * 0.886 / 0.436
        return cls.from_rgb(r, (y - 0.299 * r - 0.114 * b) / 0.587, b)
    @classmethod
    def from_yuv_bytes(cls, y, u, v): return cls.from_yuv((y - 16) / 219, (u - 128) * 0.872 / 224, (v - 128) * 1.23 / 224)
    @classmethod
    def from_xyz(cls, x, y, z):
        return cls.from_rgb(*[_from_linear(c) for c in (3.2404542 * x - 1.5371385 * y - 0.4985314 * z, -0.969266 * x + 1.8760108 * y + 0.041556 * z, 0.0556434 * x - 0.2040259 * y + 1.0572252 * z)])
    @classmethod
    def from_lab(cls, l, a, b):
        y = (l + 16) / 116
        return cls.from_xyz(*[w * (t ** 3 if t > 6 / 29 else (t - 4 / 29) * 108 / 841) for w, t in zip(_WHITE, (y + a / 500, y, y - b / 200))])
    @classmethod
    def from_luv(cls, l, u, v):
        if l <= 0:
            return cls(0, 0, 0)
        x, y, z = _WHITE
        u, v = u / (13 * l) + 4 * x / (x + 15 * y + 3 * z), v / (13 * l) + 9 * y / (x + 15 * y + 3 * z)
        y = ((l + 16) / 116) ** 3 if l > 8 else l * 27 / 24389
        return cls.from_xyz(y * 9 * u / (4 * v), y, y * (12 - 3 * u - 20 * v) / (4 * v))

    rgb = property(lambda self: RGB(*self))
    rgb_bytes = property(lambda self: RGB(*[round(x * 255) for x in self]))
    rgb565 = property(lambda self: round(self.r * 31) << 11 | round(self.g * 63) << 5 | round(self.b * 31))
    html = property(lambda self: "#%02x%02x%02x" % tuple(self.rgb_bytes))
    hls = property(lambda self: HLS(*colorsys.rgb_to_hls(*self)))
    hsv = property(lambda self: HSV(*colorsys.rgb_to_hsv(*self)))
    yiq = property(lambda self: YIQ(*colorsys.rgb_to_yiq(*self)))
    yuv = property(lambda self: YUV(*_yuv(*self)))
    cmy = property(lambda self: CMY(*[1 - x for x in self]))
    xyz = property(lambda self: XYZ(*_xyz(*self)))
    red = property(lambda self: Red(self.r))
    green = property(lambda self: Green(self.g))
    blue = property(lambda self: Blue(self.b))
    hue = property(lambda self: Hue(self.hls.h))
    lightness = property(lambda self: Lightness(self.hls.l))
    saturation = property(lambda self: Saturation(self.hls.s))
    luma = property(lambda self: Luma(self.yuv.y))
    @property
    def yuv_bytes(self):
        y, u, v = self.yuv
        return YUV(round(16 + 219 * y), round(128 + 224 * u / 0.872), round(128 + 224 * v / 1.23))
    @property
    def cmyk(self):
        k = 1 - max(self)
        return CMYK(*[(1 - x - k) / (1 - k) if k < 1 else 0.0 for x in self], k)
    @property
    def lab(self):
        x, y, z = [(_lightness(c / w) + 16) / 116 for c, w in zip(self.xyz, _WHITE)]
        return Lab(116 * y - 16, 500 * (x - y), 200 * (y - z))
    @property
    def luv(self):
        x, y, z = self.xyz
        l, d = _lightness(y), x + 15 * y + 3 * z
        if d == 0:
            return Luv(0.0, 0.0, 0.0)
        a, b, c = _WHITE
        e = a + 15 * b + 3 * c
        return Luv(l, 13 * l * (4 * x / d - 4 * a / e), 13 * l * (9 * y / d - 9 * b / e))

    def _with(self, o, do):
        if isinstance(o, Color):
            return Color.from_rgb(*[do(a, b) for a, b in zip(self, o)])
        r, g, b = self
        if isinstance(o, Red):
            return Color.from_rgb(do(r, float(o)), g, b)
        if isinstance(o, Green):
            return Color.from_rgb(r, do(g, float(o)), b)
        if isinstance(o, Blue):
            return Color.from_rgb(r, g, do(b, float(o)))
        if isinstance(o, Luma):
            y, u, v = self.yuv
            return Color.from_yuv(_cut(do(y, float(o))), u, v)
        if not isinstance(o, _Part):
            raise TypeError("a Color goes together with another Color, or with Red, Green, Blue, Hue, Saturation, Lightness or Luma, not with %s" % type(o).__name__)
        h, l, s = self.hls
        if isinstance(o, Hue):
            return Color.from_hls(do(h, float(o)) % 1.0, l, s)
        if isinstance(o, Lightness):
            return Color.from_hls(h, _cut(do(l, float(o))), s)
        return Color.from_hls(h, l, _cut(do(s, float(o))))
    def __add__(self, o): return self._with(o, lambda a, b: a + b)
    def __sub__(self, o): return self._with(o, lambda a, b: a - b)
    def __mul__(self, o): return self._with(o, lambda a, b: a * b)
    __radd__ = __add__
    __rmul__ = __mul__
    def __str__(self): return self.html
    def __repr__(self):
        rgb = "(%g, %g, %g)" % tuple(self)
        return {"html": "Color('%s')" % self.html, "rgb": "Color" + rgb}.get(self.repr_style, "<Color html='%s' rgb=%s>" % (self.html, rgb))
    def __format__(self, how):
        r, g, b = self.rgb_bytes
        if how in ("html", "css", "cssrgb"):
            return self.html if how == "html" else "rgb(%d, %d, %d)" % (r, g, b)
        if how == "csshsl":
            h, l, s = self.hls
            return "hsl(%gdeg, %g%%, %g%%)" % (h * 360, s * 100, l * 100)
        if how == "0":
            return "\x1b[0m"
        back = how[:1] == "b"
        kind = how[1:] if how[:1] in ("f", "b") else how
        if kind == "16m":
            return "\x1b[%d;2;%d;%d;%dm" % (48 if back else 38, r, g, b)
        if kind == "256":
            return "\x1b[%d;5;%dm" % (48 if back else 38, 16 + 36 * round(self.r * 5) + 6 * round(self.g * 5) + round(self.b * 5))
        if kind in ("", "8"):  # the one of the sixteen that is nearest
            k = min(range(16), key=lambda k: self.difference(_sixteen(k)))
            return "\x1b[%s%dm" % ("1;" if k > 7 else "", (40 if back else 30) + k % 8)
        raise ValueError("Invalid format specifier '%s' for a Color" % how)
    def difference(self, other, method="euclid"):
        if method == "euclid":
            return sqrt(sum([(a - b) ** 2 for a, b in zip(self, other)]))
        l1, a1, b1 = self.lab
        l2, a2, b2 = other.lab
        c1, c2 = sqrt(a1 * a1 + b1 * b1), sqrt(a2 * a2 + b2 * b2)
        if method == "cie1976":
            return sqrt((l1 - l2) ** 2 + (a1 - a2) ** 2 + (b1 - b2) ** 2)
        if method in ("cie1994g", "cie1994t"):
            kl, k1, k2 = (1, 0.045, 0.015) if method[-1] == "g" else (2, 0.048, 0.014)
            dh = max(0.0, (a1 - a2) ** 2 + (b1 - b2) ** 2 - (c1 - c2) ** 2)
            return sqrt(((l1 - l2) / kl) ** 2 + ((c1 - c2) / (1 + k1 * c1)) ** 2 + dh / (1 + k2 * c1) ** 2)
        if method != "ciede2000":
            raise ValueError("invalid method: %s" % method)
        m7 = ((c1 + c2) / 2) ** 7
        grow = 1.5 - 0.5 * sqrt(m7 / (m7 + 25 ** 7))
        a1, a2 = a1 * grow, a2 * grow
        c1, c2 = sqrt(a1 * a1 + b1 * b1), sqrt(a2 * a2 + b2 * b2)
        h1, h2 = degrees(atan2(b1, a1)) % 360, degrees(atan2(b2, a2)) % 360
        dh = h2 - h1 if c1 * c2 else 0
        dh += 360 if dh < -180 else -360 if dh > 180 else 0
        h = h1 + dh / 2 if c1 * c2 else h1 + h2
        l, c = (l1 + l2) / 2, (c1 + c2) / 2
        t = 1 - 0.17 * cos(radians(h - 30)) + 0.24 * cos(radians(2 * h)) + 0.32 * cos(radians(3 * h + 6)) - 0.2 * cos(radians(4 * h - 63))
        sl, sc, sh = 1 + 0.015 * (l - 50) ** 2 / sqrt(20 + (l - 50) ** 2), 1 + 0.045 * c, 1 + 0.015 * c * t
        turn = -sin(radians(60 * exp(-(((h % 360) - 275) / 25) ** 2))) * 2 * sqrt(c ** 7 / (c ** 7 + 25 ** 7))
        x, y, z = (l2 - l1) / sl, (c2 - c1) / sc, 2 * sqrt(c1 * c2) * sin(radians(dh / 2)) / sh
        return sqrt(x * x + y * y + z * z + turn * y * z)
    def gradient(self, other, steps=10, easing=linear):
        if steps < 2:
            raise ValueError("steps must be 2 or larger")
        for t in easing(steps):
            yield Color(*[_cut(a + (b - a) * t) for a, b in zip(self, other)])
)py", nullptr},
    {"adafruit_rgbled", Book::Pi, R"py(
import pwmio
class RGBLED:
    def __init__(self, red_pin, green_pin, blue_pin, invert_pwm=False):
        self._invert = invert_pwm
        self._out = [p if hasattr(p, "duty_cycle") else pwmio.PWMOut(p) for p in (red_pin, green_pin, blue_pin)]
        self.color = (0, 0, 0)
    @property
    def color(self):
        return self._color
    @color.setter
    def color(self, value):
        if isinstance(value, int):
            if value < 0 or value > 0xFFFFFF:
                raise ValueError("a color that is a number has 24 bits: 0xRRGGBB")
            rgb = value >> 16, value >> 8 & 255, value & 255
        elif isinstance(value, tuple):
            if len(value) != 3 or not all([isinstance(x, int) and 0 <= x <= 255 for x in value]):
                raise ValueError("a color that is a tuple has three whole numbers from 0 to 255")
            rgb = value
        else:
            raise TypeError("a color is a tuple or a number, not " + type(value).__name__)
        for led, x in zip(self._out, rgb):
            led.duty_cycle = 257 * (255 - x if self._invert else x)
        self._color = value
    def deinit(self):
        self.color = (0, 0, 0)
        for led in self._out:
            led.deinit()
    def __enter__(self):
        return self
    def __exit__(self, *e):
        self.deinit()
)py", nullptr},
    // ---- Pico: the part of picozero that is not as in gpiozero (moduleAttribute())
    {"_gpiozero", Book::Micro, R"py(
from machine import Pin, PWM, Timer
from time import sleep as _sleep
class RGBLED:
    def __init__(self, red=None, green=None, blue=None, active_high=True, initial_value=(0, 0, 0), pwm=True):
        if red is None or green is None or blue is None:
            raise ValueError("an RGBLED needs three pins: red, green and blue")
        self.pins, self.active_high, self._pwm = (red, green, blue), active_high, pwm
        self._timer, self._kept, self._frames = Timer(-1), (1, 1, 1), None
        rest = 0 if active_high else 1
        self._leds = [PWM(Pin(p), freq=100, duty_u16=65535 * rest) if pwm else Pin(p, Pin.OUT, value=rest) for p in self.pins]
        self._now = (0, 0, 0)
        self.value = initial_value
    def _write(self, v):
        self._now = tuple(v)
        for led, x in zip(self._leds, v):
            x = x if self.active_high else 1 - x
            led.duty_u16(int(65535 * x + 0.5)) if self._pwm else led.value(1 if x > 0.5 else 0)
    @property
    def value(self):
        return self._now
    @value.setter
    def value(self, v):
        v = tuple(v)
        if len(v) != 3 or min(v) < 0 or max(v) > 1:
            raise ValueError("value must be three numbers from 0 to 1")
        self._timer.deinit()
        self._write(v if self._pwm else [int(x > 0) for x in v])
    @property
    def color(self):
        return tuple([int(255 * x + 0.5) for x in self._now])
    @color.setter
    def color(self, v):
        self.value = tuple([x / 255 for x in v])
    colour = color
    def _part(k):
        def get(self):
            return self.color[k]
        def put(self, x):
            v = list(self._now)
            v[k] = x / 255
            self.value = v
        return property(get, put)
    red, green, blue = _part(0), _part(1), _part(2)
    @property
    def is_active(self):
        return self._now != (0, 0, 0)
    is_lit = is_active
    def on(self):
        self.value = (1, 1, 1)
    def off(self):
        self.value = (0, 0, 0)
    def invert(self):
        self.value = tuple([1 - x for x in self._now])
    def toggle(self):
        if self.is_active:
            self._kept = self._now
            self.off()
        else:
            self.value = self._kept
    def blink(self, on_times=1, fade_times=0, colors=((1, 0, 0), (0, 1, 0), (0, 0, 1)), n=None, wait=False, fps=25):
        stay, fade = [x if isinstance(x, (tuple, list)) else (x,) * len(colors) for x in (on_times, fade_times)]
        if max(fade) > 0 and not self._pwm:
            raise ValueError("fade_times must be 0 if pwm is False")
        if sum(stay) + sum(fade) <= 0:
            raise ValueError("on_times and fade_times cannot all be 0")
        self._timer.deinit()
        self._frames = self._film(stay, fade, colors, n, fps)
        if not wait:
            return self._next()
        for v, s in self._frames:
            self._write(v)
            _sleep(s)
        self.off()
    def _film(self, stay, fade, colors, n, fps):  # one picture after the other, and for how long
        while n is None or n > 0:
            for k, a in enumerate(colors):
                if stay[k] > 0:
                    yield a, stay[k]
                b, steps = colors[(k + 1) % len(colors)], int(fps * fade[k])
                for i in range(steps):
                    yield tuple([x + (y - x) * i / steps for x, y in zip(a, b)]), 1 / fps
            n = None if n is None else n - 1
    def _next(self, t=None):
        got = next(self._frames, None)
        if got is None:
            return self.off()
        self._write(got[0])
        self._timer.init(mode=Timer.ONE_SHOT, period=max(1, int(1000 * got[1] + 0.5)), callback=self._next)
    def pulse(self, fade_times=1, colors=((0, 0, 0), (1, 0, 0), (0, 0, 0), (0, 1, 0), (0, 0, 0), (0, 0, 1)), n=None, wait=False, fps=25):
        self.blink(0, fade_times, colors, n, wait, fps)
    def cycle(self, fade_times=1, colors=((1, 0, 0), (0, 1, 0), (0, 0, 1)), n=None, wait=False, fps=25):
        self.blink(0, fade_times, colors, n, wait, fps)
    def close(self):
        self.off()
        for p in self.pins:
            Pin(p, Pin.IN)
)py", nullptr},
    // ---- Arduino
    {"RGBLed.h", Book::Sketch, "", R"h(
struct RGBLed {  // (written for sketches as they are: it calls analogWrite() and delay() itself)
  enum { COMMON_CATHODE, COMMON_ANODE };
  static int RED[3], GREEN[3], BLUE[3], MAGENTA[3], CYAN[3], YELLOW[3], WHITE[3];
  RGBLed(int red, int green, int blue, bool common) : _red(red), _green(green), _blue(blue), _common(common) {
    pinMode(red, OUTPUT);
    pinMode(green, OUTPUT);
    pinMode(blue, OUTPUT);
    off();
  }
  void off() { _show(0, 0, 0); }
  void setColor(int rgb[3]) { _show(rgb[0], rgb[1], rgb[2]); }
  void setColor(int red, int green, int blue) { _show(red, green, blue); }
  void brightness(int percent) {
    _percent = constrain(percent, 0, 100);
    _show(_r, _g, _b);
  }
  void brightness(int rgb[3], int percent) { brightness(rgb[0], rgb[1], rgb[2], percent); }
  void brightness(int red, int green, int blue, int percent) {
    _r = red, _g = green, _b = blue;
    brightness(percent);
  }
  void flash(int rgb[3], int interval) { flash(rgb[0], rgb[1], rgb[2], interval, interval); }
  void flash(int rgb[3], int on, int interval) { flash(rgb[0], rgb[1], rgb[2], on, interval); }
  void flash(int red, int green, int blue, int interval) { flash(red, green, blue, interval, interval); }
  void flash(int red, int green, int blue, int on, int interval) {
    _show(red, green, blue);
    delay(on);
    off();
    delay(interval);
  }
  void fadeIn(int rgb[3], int steps, int duration) { crossFade(0, 0, 0, rgb[0], rgb[1], rgb[2], steps, duration); }
  void fadeIn(int red, int green, int blue, int steps, int duration) { crossFade(0, 0, 0, red, green, blue, steps, duration); }
  void fadeOut(int rgb[3], int steps, int duration) { crossFade(rgb[0], rgb[1], rgb[2], 0, 0, 0, steps, duration); }
  void fadeOut(int red, int green, int blue, int steps, int duration) { crossFade(red, green, blue, 0, 0, 0, steps, duration); }
  void crossFade(int from[3], int to[3], int steps, int duration) { crossFade(from[0], from[1], from[2], to[0], to[1], to[2], steps, duration); }
  void crossFade(int r1, int g1, int b1, int r2, int g2, int b2, int steps, int duration) {
    steps = max(steps, 1);
    for (int i = 0; i <= steps; i++) {
      _show(_between(r1, r2, i, steps), _between(g1, g2, i, steps), _between(b1, b2, i, steps));
      if (i < steps) delay(duration / steps);
    }
  }
  void gradient(int from[3], int to[3], int step) { gradient(from[0], from[1], from[2], to[0], to[1], to[2], step); }
  void gradient(int r1, int g1, int b1, int r2, int g2, int b2, int step) {
    step = constrain(step, 0, 255);
    _show(_between(r1, r2, step, 255), _between(g1, g2, step, 255), _between(b1, b2, step, 255));
  }
  int  _red, _green, _blue, _common, _percent = 100, _r = 0, _g = 0, _b = 0;
  int  _between(long a, long b, long i, long n) { return a + (b - a) * i / n; }
  void _pin(int pin, long value) {
    value = constrain(value, 0, 255) * _percent / 100;
    analogWrite(pin, _common == COMMON_ANODE ? 255 - value : value);
  }
  void _show(int red, int green, int blue) {
    _r = red, _g = green, _b = blue;
    _pin(_red, red);
    _pin(_green, green);
    _pin(_blue, blue);
  }
};
int RGBLed::RED[3] = {255, 0, 0};
int RGBLed::GREEN[3] = {0, 255, 0};
int RGBLed::BLUE[3] = {0, 0, 255};
int RGBLed::MAGENTA[3] = {255, 0, 255};
int RGBLed::CYAN[3] = {0, 255, 255};
int RGBLed::YELLOW[3] = {255, 255, 0};
int RGBLed::WHITE[3] = {255, 255, 255};
)h"}};

}  // namespace

const std::vector<Book>& colourBooks() { return kBooks; }

}  // namespace ckt
