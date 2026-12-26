// =============================================================================
//  circuit/books_draw.cpp  -  libraries that draw, and a few of Python's own
// =============================================================================
//  framebuf and adafruit_ssd1306, PIL with luma's canvas, the pins of digitalio, and
//  datetime: all of them short, and written anew. The drawing itself is in canvas.cpp.
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int kPi = Book::Pi;

const std::vector<Book> kBooks = {
    {"framebuf", Book::Micro | Book::Pi | Book::Sketch, R"py(
import _draw
MONO_VLSB, RGB565, GS4_HMSB, MONO_HLSB, MONO_HMSB, GS2_HMSB, GS8 = 0, 1, 2, 3, 4, 5, 6
MVLSB = 0
class FrameBuffer:
    def __init__(self, buffer, width, height, format=0, stride=None):
        self._c = _draw.canvas(buffer, width, height, format, width if stride is None else stride)
    def pixel(self, *a): return self._c.pixel(*a)
    def fill(self, c): self._c.fill(c)
    def hline(self, x, y, w, c): self._c.hline(x, y, w, c)
    def vline(self, x, y, h, c): self._c.vline(x, y, h, c)
    def line(self, x1, y1, x2, y2, c): self._c.line(x1, y1, x2, y2, c)
    def rect(self, x, y, w, h, c, f=False): self._c.rect(x, y, w, h, c, f)
    def fill_rect(self, x, y, w, h, c): self._c.fill_rect(x, y, w, h, c)
    def ellipse(self, x, y, xr, yr, c, f=False, m=15): self._c.ellipse(x, y, xr, yr, c, f, m)
    def poly(self, x, y, coords, c, f=False): self._c.poly(x, y, coords, c, f)
    def text(self, s, x, y, c=1): self._c.text(s, x, y, c)
    def scroll(self, xstep, ystep): self._c.scroll(xstep, ystep)
    def blit(self, fbuf, x, y, key=-1, palette=None):
        self._c.blit(fbuf._c, x, y, key, palette._c if palette else None)
def FrameBuffer1(buffer, width, height, stride=None):
    return FrameBuffer(buffer, width, height, 0, stride)
)py", nullptr},
    {"adafruit_framebuf", kPi, R"py(
import framebuf
from framebuf import MONO_VLSB, RGB565, GS4_HMSB, MONO_HLSB, MONO_HMSB, GS8, MVLSB
class FrameBuffer(framebuf.FrameBuffer):
    def __init__(self, buf, width, height, buf_format=0, stride=None):
        self.width, self.height, self.buf, self._turn = width, height, buf, 0
        super().__init__(buf, width, height, buf_format, stride)
    @property
    def rotation(self): return self._turn
    @rotation.setter
    def rotation(self, val):
        if val not in (0, 1, 2, 3):
            raise RuntimeError("Bad rotation setting")
        self._turn = val
        self._c.turn(val)
    def hline(self, x, y, width, color): self._c.hline(x, y, width, color)
    def circle(self, center_x, center_y, radius, color): self._c.ellipse(center_x, center_y, radius, radius, color)
    def text(self, string, x, y, color, *, font_name="font5x8.bin", size=1): self._c.letters(string, x, y, color, -1, size)
    def image(self, img):
        if img.mode != "1":
            raise ValueError("Image must be in mode 1.")
        if img.size != self._c.size():
            raise ValueError("Image must be same dimensions as display ({0}x{1}).".format(*self._c.size()))
        self._c.take(img._c)
)py", nullptr},
    {"adafruit_ssd1306", kPi, R"py(
import adafruit_framebuf as framebuf
from _ssd1306 import start
from adafruit_bus_device.i2c_device import found
class SSD1306_I2C(framebuf.FrameBuffer):
    def __init__(self, width, height, i2c, *, addr=0x3c, external_vcc=False, reset=None, page_addressing=False):
        found(i2c, addr)
        self.i2c, self.addr, self.external_vcc, self.pages = i2c, addr, external_vcc, height // 8
        self.buffer = bytearray(self.pages * width)
        super().__init__(self.buffer, width, height)
        self._on = False
        self.poweron()
        self.init_display()
    def write_cmd(self, cmd): self.i2c._w._put(self.addr, bytes((0x80, cmd)))
    def init_display(self):
        for c in start(self.width, self.height, self.external_vcc):
            self.write_cmd(c)
        self.fill(0)
        self.show()
    @property
    def power(self): return self._on
    def poweroff(self):
        self.write_cmd(0xae)
        self._on = False
    def poweron(self):
        self.write_cmd(0xaf)
        self._on = True
    def contrast(self, contrast):
        self.write_cmd(0x81)
        self.write_cmd(contrast)
    def invert(self, invert): self.write_cmd(0xa6 | bool(invert))
    def rotate(self, rotate):
        self.write_cmd(0xc0 | bool(rotate) << 3)
        self.write_cmd(0xa0 | bool(rotate))
    def show(self):
        a = (128 - self.width) // 2
        for c in (0x21, a, a + self.width - 1, 0x22, 0, self.pages - 1):
            self.write_cmd(c)
        self.i2c._w._put(self.addr, b"@" + self.buffer)
)py", nullptr},

    // ---- PIL: pictures
    {"PIL.ImageColor", kPi, R"py(
colormap = {"black": 0, "white": 0xffffff, "red": 0xff0000, "green": 0x008000, "lime": 0x00ff00, "blue": 0x0000ff, "yellow": 0xffff00, "cyan": 0x00ffff, "aqua": 0x00ffff, "magenta": 0xff00ff,
            "fuchsia": 0xff00ff, "orange": 0xffa500, "purple": 0x800080, "pink": 0xffc0cb, "brown": 0xa52a2a, "gray": 0x808080, "grey": 0x808080, "silver": 0xc0c0c0, "navy": 0x000080,
            "teal": 0x008080, "olive": 0x808000, "maroon": 0x800000, "gold": 0xffd700, "violet": 0xee82ee, "indigo": 0x4b0082, "turquoise": 0x40e0d0, "darkgreen": 0x006400, "skyblue": 0x87ceeb}
def getrgb(color):
    n = colormap.get(color.lower())
    if n is None:
        if color[0:1] != "#" or len(color) not in (4, 7):
            raise ValueError(f"unknown color specifier: {repr(color)}")
        n = int(color[1:], 16) if len(color) == 7 else int(color[1] * 2 + color[2] * 2 + color[3] * 2, 16)
    return n >> 16, n >> 8 & 255, n & 255
def ink(mode, color):
    if isinstance(color, str):
        color = getrgb(color)
    if isinstance(color, (tuple, list)):
        r, g, b = color[0:3] if len(color) > 2 else (color[0],) * 3
        if mode == "RGB":
            return r << 16 | g << 8 | b
        n = (299 * r + 587 * g + 114 * b) // 1000
        return n if mode == "L" else 255 if n > 127 else 0
    if mode == "RGB":
        return (color & 255) << 16 | color & 0xff00 | color >> 16 & 255
    return color if mode == "L" else 255 if color else 0
)py", nullptr},
    {"PIL.Image", kPi, R"py(
import _draw
from PIL.ImageColor import ink
NEAREST, LANCZOS, BILINEAR, BICUBIC, ANTIALIAS = 0, 1, 2, 3, 1
FLIP_LEFT_RIGHT, FLIP_TOP_BOTTOM, ROTATE_90, ROTATE_180, ROTATE_270 = 0, 1, 2, 3, 4
class Resampling:
    NEAREST, LANCZOS, BILINEAR, BICUBIC = 0, 1, 2, 3
class Transpose:
    FLIP_LEFT_RIGHT, FLIP_TOP_BOTTOM, ROTATE_90, ROTATE_180, ROTATE_270 = 0, 1, 2, 3, 4
class Image:
    def __init__(self, mode, size, data=None):
        if mode == "RGBA":
            mode = "RGB"
        if mode not in ("1", "L", "RGB"):
            raise ValueError("unrecognized image mode")
        self.mode = mode
        self.size = (int(size[0]), int(size[1]))
        self.width, self.height = self.size
        self._b = bytearray(self.width * self.height * (3 if mode == "RGB" else 1)) if data is None else data
        self._c = _draw.canvas(self._b, self.width, self.height, 7 if mode == "RGB" else 6)
    def _out(self, n): return (n >> 16, n >> 8 & 255, n & 255) if self.mode == "RGB" else n
    def getpixel(self, xy): return self._out(self._c.pixel(xy[0], xy[1]))
    def putpixel(self, xy, value): self._c.pixel(xy[0], xy[1], ink(self.mode, value))
    def load(self): return _Dots(self)
    def tobytes(self):
        if self.mode != "1":
            return bytes(self._b)
        b = bytearray((self.width + 7) // 8 * self.height)
        _draw.canvas(b, self.width, self.height, 3, (self.width + 7) // 8 * 8).take(self._c, 1, 1)
        return bytes(b)
    def getdata(self): return [self.getpixel((x, y)) for y in range(self.height) for x in range(self.width)]
    def copy(self): return Image(self.mode, self.size, bytearray(self._b))
    def convert(self, mode, **more):
        im = Image(mode, self.size)
        how = 0
        if self.mode == "RGB" and im.mode != "RGB":
            how = 3
        elif im.mode == "RGB" and self.mode != "RGB":
            how = 2
        im._c.take(self._c, how)
        if im.mode == "1" and self.mode != "1":
            one = Image("1", self.size)
            one._c.take(im._c, 1)
            return one
        return im
    def resize(self, size, resample=None, **more):
        im = Image(self.mode, size)
        im._c.take(self._c)
        return im
    def thumbnail(self, size, resample=None):
        k = min(size[0] / self.width, size[1] / self.height, 1)
        im = self.resize((max(1, round(self.width * k)), max(1, round(self.height * k))))
        self.__init__(im.mode, im.size, im._b)
    def crop(self, box):
        im = Image(self.mode, (box[2] - box[0], box[3] - box[1]))
        im._c.blit(self._c, -box[0], -box[1])
        return im
    def paste(self, im, box=None, mask=None):
        x, y = (0, 0) if box is None else (box[0], box[1])
        if not isinstance(im, Image):
            w, h = (self.width, self.height) if box is None else (box[2] - x, box[3] - y)
            self._c.fill_rect(x, y, w, h, ink(self.mode, im))
            return
        if im.mode != self.mode:
            im = im.convert(self.mode)
        self._c.blit(im._c, x, y, -1, None, mask._c if mask else None)
    def transpose(self, method):
        side = method in (2, 4)
        im = Image(self.mode, (self.height, self.width) if side else self.size)
        self._c.turn((0, 2, 1, 2, 3)[method])
        im._c.take(self._c, 0, 0, method < 2)
        self._c.turn(0)
        return im
    def rotate(self, angle, resample=0, expand=False, **more):
        q = angle % 360
        if q % 90 == 0 and (expand or q == 180 or self.width == self.height):
            return self.copy() if q == 0 else self.transpose((ROTATE_90, ROTATE_180, ROTATE_270)[int(q // 90) - 1])
        im = Image(self.mode, self.size)
        im._c.spin(self._c, angle)
        return im
    def show(self): pass
    def save(self, fp, format=None, **more): raise OSError(30, "Read-only file system: '%s'" % fp)
    def close(self): pass
    def __enter__(self): return self
    def __exit__(self, *e): pass
class _Dots:
    def __init__(self, im): self._im = im
    def __getitem__(self, xy): return self._im.getpixel(xy)
    def __setitem__(self, xy, v): self._im.putpixel(xy, v)
def new(mode, size, color=0):
    im = Image(mode, size)
    if color != 0:
        im._c.fill(ink(im.mode, color))
    return im
def frombytes(mode, size, data):
    im = Image(mode, size)
    if mode == "1":
        im._c.take(_draw.canvas(bytearray(data), size[0], size[1], 3, (size[0] + 7) // 8 * 8), 1, 1)
    else:
        im._b[:] = data
    return im
def open(fp, mode="r"):
    raise FileNotFoundError(2, "No such file or directory: '%s'" % fp)
)py", nullptr},
    {"PIL.ImageFont", kPi, R"py(
import _draw
_c = _draw.canvas(bytearray(1), 1, 1, 6)
class FreeTypeFont:
    def __init__(self, font=None, size=10, *more):
        self.path = font
        self.size = size
    def getlength(self, text, *a, **k): return max([_c.width(t, self.size) for t in text.split("\n")])
    def getbbox(self, text, *a, **k): return 0, self.size // 5, self.getlength(text), self.size
    def getsize(self, text, *a, **k): return self.getlength(text), self.size
    def getmetrics(self): return round(self.size * 0.93), round(self.size * 0.24)
    def getname(self): return "Lab", "Regular"
class ImageFont:
    size = 10
    def getlength(self, text, *a, **k): return max([6 * len(t) for t in text.split("\n")])
    def getbbox(self, text, *a, **k): return 0, 0, self.getlength(text), 11
    def getsize(self, text, *a, **k): return self.getlength(text), 11
    def getmetrics(self): return 9, 2
def load_default(size=None): return ImageFont() if size is None else FreeTypeFont(None, size)
def truetype(font=None, size=10, index=0, encoding="", layout_engine=None):
    if size <= 0:
        raise ValueError("font size must be greater than 0")
    return FreeTypeFont(font, size)
)py", nullptr},
    {"PIL.ImageDraw", kPi, R"py(
from PIL.ImageColor import ink
from PIL import ImageFont
def _flat(xy):
    r = []
    for p in xy:
        if isinstance(p, (tuple, list)):
            r.extend(p)
        else:
            r.append(p)
    return [int(v) for v in r]
class ImageDraw:
    def __init__(self, im, mode=None):
        self.im = im
        self.mode = im.mode
        self.font = None
        self._c = im._c
        self._soft = im.mode != "1"
    def _ink(self, fill, otherwise="white"):
        if fill is None:
            fill = otherwise
        return None if fill is None else ink(self.mode, fill)
    def point(self, xy, fill=None):
        v = _flat(xy)
        for k in range(0, len(v) - 1, 2):
            self._c.pixel(v[k], v[k + 1], self._ink(fill))
    def line(self, xy, fill=None, width=1, joint=None):
        v = _flat(xy)
        for k in range(0, len(v) - 3, 2):
            self._c.line(v[k], v[k + 1], v[k + 2], v[k + 3], self._ink(fill), max(1, width))
    def _colours(self, fill, outline, width):
        if fill is None and outline is None:
            outline = "white"
        return self._ink(fill, None), self._ink(outline, None) if width else None
    def rectangle(self, xy, fill=None, outline=None, width=1):
        x0, y0, x1, y1 = _flat(xy)
        if x1 < x0:
            raise ValueError("x1 must be greater than or equal to x0")
        if y1 < y0:
            raise ValueError("y1 must be greater than or equal to y0")
        f, o = self._colours(fill, outline, width)
        w, h = x1 - x0 + 1, y1 - y0 + 1
        if f is not None:
            self._c.fill_rect(x0, y0, w, h, f)
        if o is not None:
            a, b = y0 + width, y1 - width
            if b < a:
                a, b = b + 2, a
            for y in (y0, y1 - width + 1):
                self._c.fill_rect(x0, y, w, width, o)
            for x in (x0, x1 - width + 1):
                self._c.fill_rect(x, a, width, b - a + 1, o)
    def rounded_rectangle(self, xy, radius=0, fill=None, outline=None, width=1, *, corners=None):
        x0, y0, x1, y1 = _flat(xy)
        w, h = x1 - x0, y1 - y0
        there = corners or (True, True, True, True)
        d = int(radius * 2)
        if all(there):  # (corners that nearly meet are joined)
            wide = d >= w - width
            if wide:
                d = w
            high = d >= h - width
            if high:
                d = h
            if wide and high:
                return self.ellipse(xy, fill, outline, width)
        if d <= 0 or not any(there):
            return self.rectangle(xy, fill, outline, width)
        r = d // 2 + 1
        a, b, c, e = [r if k else 0 for k in there]
        f, o = self._colours(fill, outline, width)
        for ink, thick in ((f, 0), (o, width)):
            if ink is None:
                continue
            for k, x, y, turn in ((a, x0, y0, 180), (b, x1 - d, y0, 270), (c, x1 - d, y1 - d, 0), (e, x0, y1 - d, 90)):
                if k:
                    self._c.oval(x, y, x + d, y + d, ink, thick, 1, turn, turn + 90)
            if thick:
                self._c.fill_rect(x0 + a, y0, w + 1 - a - b, thick, ink)
                self._c.fill_rect(x0 + e, y1 - thick + 1, w + 1 - e - c, thick, ink)
            else:
                self._c.fill_rect(x0 + r, y0, w + 1 - 2 * r, h + 1, ink)
            self._c.fill_rect(x0, y0 + a, thick or r, h + 1 - a - e, ink)
            self._c.fill_rect(x1 + 1 - (thick or r), y0 + b, thick or r, h + 1 - b - c, ink)
    def _oval(self, xy, colour, width, part=0, start=0, end=0):
        x0, y0, x1, y1 = _flat(xy)
        if x1 < x0:
            raise ValueError("x1 must be greater than or equal to x0")
        if y1 < y0:
            raise ValueError("y1 must be greater than or equal to y0")
        self._c.oval(x0, y0, x1, y1, colour, width, part, start, end)
    def ellipse(self, xy, fill=None, outline=None, width=1):
        f, o = self._colours(fill, outline, width)
        if f is not None:
            self._oval(xy, f, 0)
        if o is not None:
            self._oval(xy, o, width)
    def circle(self, xy, radius, fill=None, outline=None, width=1): self.ellipse((xy[0] - radius, xy[1] - radius, xy[0] + radius, xy[1] + radius), fill, outline, width)
    def polygon(self, xy, fill=None, outline=None, width=1):
        v = _flat(xy)
        f, o = self._colours(fill, outline, width)
        if f is not None:
            self._c.poly(0, 0, v, f, True, 1)
        if o is None:
            return
        if width == 1:
            return self._c.poly(0, 0, v, o, False)
        # A wide rim grows inwards only: what lies beyond the edge is cut off.
        from PIL import Image
        there = Image.new("1", self.im.size)
        there._c.poly(0, 0, v, 1, True, 1)
        rim = Image.new(self.im.mode, self.im.size)
        rim._c.blit(self._c, 0, 0)
        v = v + v[:2]
        for k in range(0, len(v) - 3, 2):
            rim._c.line(v[k], v[k + 1], v[k + 2], v[k + 3], o, width * 2 - 1)
        self._c.blit(rim._c, 0, 0, -1, None, there._c)
    def arc(self, xy, start, end, fill=None, width=1):
        if width:
            self._oval(xy, self._ink(fill), width, 1, start, end)
    def chord(self, xy, start, end, fill=None, outline=None, width=1):
        if end - start >= 360:
            return self.ellipse(xy, fill, outline, width)
        f, o = self._colours(fill, outline, width)
        if f is not None:
            self._oval(xy, f, 0, 2, start, end)
        if o is not None:
            self._oval(xy, o, width, 3, start, end)
            self._oval(xy, o, width, 2, start, end)
    def pieslice(self, xy, start, end, fill=None, outline=None, width=1):
        if end - start >= 360:
            return self.ellipse(xy, fill, outline, width)
        f, o = self._colours(fill, outline, width)
        if f is not None:
            self._oval(xy, f, 0, 1, start, end)
        if o is not None:
            self._oval(xy, o, width, 4, start, start)
            self._oval(xy, o, width, 4, end, end)
            x0, y0, x1, y1 = _flat(xy)
            x, y = (x0 + x1 - width + 1) // 2, (y0 + y1 - width + 1) // 2
            self._c.oval(x, y, x + width - 1, y + width - 1, o, 0)
            self._oval(xy, o, width, 1, start, end)
    def _font(self, font): return font or self.font or ImageFont.load_default()
    def text(self, xy, text, fill=None, font=None, anchor=None, spacing=4, align="left", **more):
        font = self._font(font)
        c = self._ink(fill)
        rows = str(text).split("\n")
        wide = max([font.getlength(r) for r in rows])
        plain = isinstance(font, ImageFont.ImageFont)
        high = 11 if plain else font.size + spacing
        x, y = xy
        if anchor:
            x -= {"l": 0, "m": wide / 2, "r": wide}[anchor[0]]
            y -= {"a": 0, "t": font.size / 5, "m": font.size * 0.57, "s": font.size * 0.93, "b": font.size, "d": font.size * 1.17}[anchor[1]]
        for r in rows:
            at = x + {"left": 0, "center": (wide - font.getlength(r)) / 2, "right": wide - font.getlength(r)}[align]
            if plain:
                self._c.letters(r, round(at), round(y) + 2, c)
            else:
                self._c.script(r, at, y, c, font.size, self._soft)
            y += high
    multiline_text = text
    def textlength(self, text, font=None, **more): return self._font(font).getlength(text)
    def textbbox(self, xy, text, font=None, anchor=None, spacing=4, align="left", **more):
        f = self._font(font)
        n = str(text).count("\n")
        x0, y0, x1, y1 = f.getbbox(str(text))
        w = 0 if not anchor else {"l": 0, "m": x1 / 2, "r": x1}[anchor[0]]
        h = 0 if not anchor else {"a": 0, "t": y0, "m": f.size * 0.57, "s": f.size * 0.93, "b": f.size, "d": f.size * 1.17}[anchor[1]]
        return xy[0] - w, xy[1] + y0 - h, xy[0] + x1 - w, xy[1] + y1 - h + n * (f.size + spacing)
    multiline_textbbox = textbbox
    def textsize(self, text, font=None, spacing=4, **more):
        f = self._font(font)
        return round(f.getlength(text)), (f.size + 1 if f.size == 10 else f.size) + text.count("\n") * (f.size + spacing)
def Draw(im, mode=None): return ImageDraw(im, mode)
)py", nullptr},
    {"PIL", kPi, "__version__ = '10.4.0'\n", nullptr},

    // ---- luma: displays that one draws on with PIL
    {"luma.core.error", kPi, "class Error(Exception): pass\nclass DeviceNotFoundError(Error): pass\nclass DeviceAddressError(Error): pass\nclass DeviceDisplayModeError(Error): pass\nclass UnsupportedPlatform(Error): pass\n", nullptr},
    {"luma.core.interface.serial", kPi, R"py(
import smbus2
import luma.core.error
class i2c:
    def __init__(self, bus=None, port=1, address=0x3c):
        self._bus = smbus2.SMBus(port) if bus is None else bus
        try:
            self._addr = address if isinstance(address, int) else int(str(address), 0)
        except ValueError:
            raise luma.core.error.DeviceAddressError(f"I2C device address invalid: {address}")
    def _send(self, all):
        try:
            self._bus._w._put(self._addr, all)
        except OSError as e:
            if e.errno in (5, 19, 121):
                raise luma.core.error.DeviceNotFoundError("I2C device not found on address: 0x{0:02X}".format(self._addr))
            raise
    def command(self, *cmd): self._send(b"\x00" + bytes(cmd))
    def data(self, data): self._send(b"@" + bytes(data))
    def cleanup(self): pass
class noop: pass
class spi:
    def __init__(self, spi=None, gpio=None, port=0, device=0, bus_speed_hz=8000000, transfer_size=4096, gpio_DC=24, gpio_RST=25, spi_mode=None, reset_hold_time=0, reset_release_time=0, cs_high=False, **kwargs):
        import spidev, time, _wires
        assert bus_speed_hz in [mhz * 1000000 for mhz in (0.5, 1, 2, 4, 8, 16, 20, 24, 28, 32, 36, 40, 44, 48, 50, 52)], "bus_speed_hz: 500 kHz, 1, 2, 4, 8, 16, 20 ... 52 MHz"
        self._spi = spi or spidev.SpiDev()
        if spi is None:
            try:
                self._spi.open(port, device)
            except FileNotFoundError:
                raise luma.core.error.DeviceNotFoundError("SPI device not found")
        self._spi.max_speed_hz = int(bus_speed_hz)
        if spi_mode:
            self._spi.mode = spi_mode
        self._out = _wires.output
        self._DC, self._RST = (None, None) if isinstance(gpio, noop) else (gpio_DC, gpio_RST)
        if self._DC is not None:
            self._out(self._DC, 0)
        if self._RST is not None:
            self._out(self._RST, 0)
            time.sleep(reset_hold_time)
            self._out(self._RST, 1)
            time.sleep(reset_release_time)
    def _w(self): return self._spi._w
    def _say(self, level, all):
        if self._DC is not None:
            self._out(self._DC, level)
        self._w()._send(bytes(all))
    def command(self, *cmd): self._say(0, cmd)
    def data(self, data): self._say(1, data)
    def cleanup(self): self._spi.close()
)py", nullptr},
    {"luma.core.interface", kPi, "", nullptr},
    {"luma.core.render", kPi, R"py(
from PIL import Image, ImageDraw
class canvas:
    def __init__(self, device, background=None, dither=False):
        self.device = device
        self.image = Image.new("RGB" if dither else device.mode, device.size) if background is None else background.copy()
    def __enter__(self):
        self.draw = ImageDraw.Draw(self.image)
        return self.draw
    def __exit__(self, kind, value, trace):
        if kind is None:
            self.device.display(self.image)
        return False
)py", nullptr},
    {"luma.core.device", kPi, R"py(
class device:
    persist = False
    def _begin(self, width, height, rotate, mode):
        self._turn = rotate & 3
        self._size = (width, height)
        self.width, self.height = (height, width) if rotate & 1 else (width, height)
        self.size = (self.width, self.height)
        self.bounding_box = (0, 0, self.width - 1, self.height - 1)
        self.mode = mode
        self.rotate = rotate
    def clear(self):
        from PIL import Image
        self.display(Image.new(self.mode, self.size))
    def cleanup(self): pass
)py", nullptr},
    {"luma.oled.device", kPi, R"py(
import _draw
from luma.core.device import device
from _ssd1306 import start
class ssd1306(device):
    def __init__(self, serial_interface=None, width=128, height=64, rotate=0, **kwargs):
        if (width, height) not in ((128, 64), (128, 32), (96, 16), (64, 48), (64, 32)):
            import luma.core.error
            raise luma.core.error.DeviceDisplayModeError(f"Unsupported display mode: {width} x {height}")
        self._serial_interface = serial_interface
        self._begin(width, height, rotate, "1")
        self._b = bytearray(width * height // 8)
        self._c = _draw.canvas(self._b, width, height, 0)
        self._c.turn(rotate)
        self.command(*start(width, height)[0:-1])
        self.contrast(0xcf)
        self.clear()
        self.show()
    def command(self, *cmd): self._serial_interface.command(*cmd)
    def data(self, data): self._serial_interface.data(data)
    def display(self, image):
        assert image.mode == self.mode, "Image must be in mode %s" % self.mode
        assert image.size == self.size, "Image must be of the display's size"
        self._c.take(image._c)
        a = (128 - self._size[0]) // 2
        self.command(0x21, a, a + self._size[0] - 1, 0x22, 0, self._size[1] // 8 - 1)
        self.data(self._b)
    def show(self): self.command(0xaf)
    def hide(self): self.command(0xae)
    def contrast(self, level):
        assert 0 <= level <= 255
        self.command(0x81, level)
)py", nullptr},

    // ---- Pins, as on CircuitPython boards
    {"digitalio", kPi, R"py(
import _wires
class DriveMode:
    PUSH_PULL, OPEN_DRAIN = 0, 1
class Direction:
    INPUT, OUTPUT = 0, 1
class Pull:
    UP, DOWN = 1, 2
class DigitalInOut:
    def __init__(self, pin):
        self._id = pin if isinstance(pin, int) else pin.id
        self.switch_to_input()
    def switch_to_output(self, value=False, drive_mode=0):
        self._dir = 1
        self._open = drive_mode
        self.value = value
    def switch_to_input(self, pull=None):
        self._dir = 0
        self._pull = pull
        _wires.input(self._id, pull or 0)
    @property
    def direction(self): return self._dir
    @direction.setter
    def direction(self, value):
        if value == 1:
            self.switch_to_output()
        elif value == 0:
            self.switch_to_input()
        else:
            raise AttributeError("Not a Direction")
    @property
    def value(self): return _wires.level(self._id) == 1
    @value.setter
    def value(self, val):
        if self._dir != 1:
            raise AttributeError("Not an output")
        if self._open and val:
            _wires.input(self._id, 0)
        else:
            _wires.output(self._id, bool(val))
    @property
    def pull(self):
        if self._dir:
            raise AttributeError("Not an input")
        return self._pull
    @pull.setter
    def pull(self, pul): self.switch_to_input(pul)
    @property
    def drive_mode(self): return self._open
    def deinit(self): pass
    def __enter__(self): return self
    def __exit__(self, *e): pass
)py", nullptr},
    {"pwmio", kPi, R"py(
import _wires
class PWMOut:
    def __init__(self, pin, *, duty_cycle=0, frequency=500, variable_frequency=False):
        self._id, self._hz, self._duty = pin.id, frequency, duty_cycle
        _wires.pwm(self._id, self._hz, self._duty / 65535)
    @property
    def duty_cycle(self): return self._duty
    @duty_cycle.setter
    def duty_cycle(self, value):
        if not 0 <= value <= 0xffff:
            raise ValueError("Duty cycle must be between 0 and 65535")
        self._duty = value
        _wires.pwm(self._id, self._hz, value / 65535)
    @property
    def frequency(self): return self._hz
    @frequency.setter
    def frequency(self, value):
        self._hz = value
        _wires.pwm(self._id, value, self._duty / 65535)
    def deinit(self): _wires.pwm(self._id, self._hz, 0)
)py", nullptr},

    // ---- Python's datetime
    {"datetime", kPi, R"py(
import time as _time
def _days(y, m, d):
    y -= m <= 2
    return y * 365 + y // 4 - y // 100 + y // 400 + (153 * (m - 3 if m > 2 else m + 9) + 2) // 5 + d - 1
def _date(n):
    e = n // 146097
    n -= e * 146097
    y = (n - n // 1460 + n // 36524 - n // 146096) // 365
    n -= 365 * y + y // 4 - y // 100
    m = (5 * n + 2) // 153
    d = n - (153 * m + 2) // 5 + 1
    m = m + 3 if m < 10 else m - 9
    return y + e * 400 + (m <= 2), m, d
_ZERO = _days(1970, 1, 1)
class timedelta:
    def __init__(self, days=0, seconds=0, microseconds=0, milliseconds=0, minutes=0, hours=0, weeks=0):
        us = round((((weeks * 7 + days) * 24 + hours) * 60 + minutes) * 60000000 + seconds * 1000000 + milliseconds * 1000 + microseconds)
        self._us = us
        self.days = us // 86400000000
        self.seconds = us // 1000000 % 86400
        self.microseconds = us % 1000000
    def total_seconds(self): return self._us / 1000000
    def __add__(self, o): return timedelta(microseconds=self._us + o._us) if isinstance(o, timedelta) else o + self
    def __sub__(self, o): return timedelta(microseconds=self._us - o._us)
    def __mul__(self, k): return timedelta(microseconds=self._us * k)
    __rmul__ = __mul__
    def __truediv__(self, k): return self._us / k._us if isinstance(k, timedelta) else timedelta(microseconds=self._us / k)
    def __neg__(self): return timedelta(microseconds=-self._us)
    def __eq__(self, o): return isinstance(o, timedelta) and self._us == o._us
    def __lt__(self, o): return self._us < o._us
    def __le__(self, o): return self._us <= o._us
    def __gt__(self, o): return self._us > o._us
    def __ge__(self, o): return self._us >= o._us
    def __bool__(self): return self._us != 0
    def __str__(self):
        s = "%d:%02d:%02d" % (self.seconds // 3600, self.seconds // 60 % 60, self.seconds % 60)
        if self.microseconds:
            s += ".%06d" % self.microseconds
        return s if self.days == 0 else "%d day%s, %s" % (self.days, "" if abs(self.days) == 1 else "s", s)
    def __repr__(self): return "datetime.timedelta(days=%d, seconds=%d, microseconds=%d)" % (self.days, self.seconds, self.microseconds)
class tzinfo:
    pass
class timezone(tzinfo):
    def __init__(self, offset, name=None): self._o, self._n = offset, name
    def utcoffset(self, dt): return self._o
    def dst(self, dt): return None
    def _text(self):
        s = abs(self._o._us) // 1000000
        return ("-" if self._o._us < 0 else "+") + "%02d:%02d" % (s // 3600, s // 60 % 60)
    def tzname(self, dt): return self._n or ("UTC" + self._text() if self._o else "UTC")
    def __str__(self): return self.tzname(None)
    def __repr__(self): return "datetime.timezone(" + repr(self._o) + ")" if self._o else "datetime.timezone.utc"
    def __eq__(self, o): return isinstance(o, timezone) and self._o == o._o
    def __hash__(self): return hash(self._o._us)
timezone.utc = UTC = timezone(timedelta(0))
MINYEAR, MAXYEAR = 1, 9999
class date:
    def __init__(self, year, month, day):
        if not 1 <= month <= 12:
            raise ValueError("month must be in 1..12")
        if not 1 <= day <= 31 or _date(_days(year, month, day)) != (year, month, day):
            raise ValueError("day is out of range for month")
        self.year, self.month, self.day = year, month, day
    @classmethod
    def today(cls):
        t = _time.localtime()
        return cls(t[0], t[1], t[2])
    @classmethod
    def fromordinal(cls, n): return cls(*_date(n + 305))
    def toordinal(self): return _days(self.year, self.month, self.day) - 305
    def weekday(self): return (_days(self.year, self.month, self.day) + 2) % 7
    def isoweekday(self): return self.weekday() + 1
    def _key(self): return (self.year, self.month, self.day)
    def timetuple(self):
        k = self._key() + (0, 0, 0)
        return _time.struct_time(k[0:6] + (self.weekday(), _days(self.year, self.month, self.day) - _days(self.year, 1, 1) + 1, -1))
    def strftime(self, format):
        z = getattr(self, "tzinfo", None)
        format = format.replace("%z", z._text().replace(":", "") if z else "").replace("%Z", z.tzname(self) if z else "")
        return _time.strftime(format.replace("%f", "%06d" % getattr(self, "microsecond", 0)), self.timetuple())
    def __format__(self, how): return self.strftime(how) if how else str(self)
    def isoformat(self): return "%04d-%02d-%02d" % (self.year, self.month, self.day)
    @classmethod
    def fromisoformat(cls, s):
        if len(s) != 10 or s[4] != "-" or s[7] != "-":
            raise ValueError("Invalid isoformat string: " + repr(s))
        return cls(int(s[:4]), int(s[5:7]), int(s[8:]))
    def isocalendar(self):
        t = self.toordinal() - self.weekday() + 3
        y = date.fromordinal(t).year
        return y, (t - date(y, 1, 1).toordinal()) // 7 + 1, self.isoweekday()
    def ctime(self): return _time.strftime("%a %b ", self.timetuple()) + "%2d " % self.day + _time.strftime("%H:%M:%S %Y", self.timetuple())
    def __str__(self): return self.isoformat()
    def __repr__(self): return "datetime.date(%d, %d, %d)" % self._key()
    def __eq__(self, o): return isinstance(o, date) and self._key() == o._key()
    def __lt__(self, o): return self._key() < o._key()
    def __le__(self, o): return self._key() <= o._key()
    def __gt__(self, o): return self._key() > o._key()
    def __ge__(self, o): return self._key() >= o._key()
    def __hash__(self): return hash(self._key())
    def __add__(self, o): return date.fromordinal(self.toordinal() + o.days)
    def __sub__(self, o): return date.fromordinal(self.toordinal() - o.days) if isinstance(o, timedelta) else timedelta(self.toordinal() - o.toordinal())
class time:
    def __init__(self, hour=0, minute=0, second=0, microsecond=0): self.hour, self.minute, self.second, self.microsecond = hour, minute, second, microsecond
    def _key(self): return (self.hour, self.minute, self.second, self.microsecond)
    def isoformat(self): return "%02d:%02d:%02d" % self._key()[0:3] + (".%06d" % self.microsecond if self.microsecond else "")
    def strftime(self, format): return _time.strftime(format.replace("%f", "%06d" % self.microsecond), _time.struct_time((1900, 1, 1) + self._key()[0:3] + (0, 1, -1)))
    def __format__(self, how): return self.strftime(how) if how else str(self)
    def __str__(self): return self.isoformat()
    def __repr__(self): return "datetime.time(" + ", ".join([str(x) for x in self._key()[0:4 if self.microsecond else 3 if self.second else 2]]) + ")"
    def __eq__(self, o): return isinstance(o, time) and self._key() == o._key()
    def __lt__(self, o): return self._key() < o._key()
    def __le__(self, o): return self._key() <= o._key()
    def __gt__(self, o): return self._key() > o._key()
    def __ge__(self, o): return self._key() >= o._key()
class datetime(date):
    def __init__(self, year, month, day, hour=0, minute=0, second=0, microsecond=0, tzinfo=None):
        super().__init__(year, month, day)
        if not (0 <= hour < 24 and 0 <= minute < 60 and 0 <= second < 60):
            raise ValueError("hour must be in 0..23" if not 0 <= hour < 24 else "minute must be in 0..59" if not 0 <= minute < 60 else "second must be in 0..59")
        self.hour, self.minute, self.second, self.microsecond, self.tzinfo = hour, minute, second, microsecond, tzinfo
    @classmethod
    def now(cls, tz=None):
        t, n = _time.localtime(), _time.time()
        d = cls(t[0], t[1], t[2], t[3], t[4], t[5], int(n % 1 * 1000000), UTC if tz else None)
        return d.astimezone(tz) if tz else d
    @classmethod
    def today(cls): return cls.now()
    @classmethod
    def utcnow(cls): return cls.now()
    @classmethod
    def fromtimestamp(cls, n, tz=None):
        d = cls(1970, 1, 1, tzinfo=UTC if tz else None) + timedelta(microseconds=round(n * 1000000))
        return d.astimezone(tz) if tz else d
    @classmethod
    def utcfromtimestamp(cls, n): return cls.fromtimestamp(n)
    @classmethod
    def fromisoformat(cls, s):
        d, t, z = s[:10], s[11:], None
        if t[-1:] == "Z":
            t, z = t[:-1], UTC
        for sign in "+-":
            if sign in t:
                t, _, o = t.partition(sign)
                o = timedelta(hours=int(o[:2]), minutes=int(o[-2:]) if len(o) > 2 else 0)
                z = timezone(o if sign == "+" else -o)
        d = date.fromisoformat(d)
        p = t.partition(".")
        hms = [int(x) for x in p[0].split(":")] if t else []
        return cls(d.year, d.month, d.day, *(hms + [0, 0, 0])[:3], int((p[2] + "000000")[:6]), z)
    def utcoffset(self): return self.tzinfo.utcoffset(self) if self.tzinfo else None
    def tzname(self): return self.tzinfo.tzname(self) if self.tzinfo else None
    def astimezone(self, tz=None):
        tz = tz or UTC
        return (self - (self.utcoffset() or timedelta(0)) + tz.utcoffset(self)).replace(tzinfo=tz)
    @classmethod
    def combine(cls, d, t): return cls(d.year, d.month, d.day, t.hour, t.minute, t.second, t.microsecond)
    @classmethod
    def strptime(cls, text, format):
        v, k, i = {"Y": 1900, "m": 1, "d": 1, "H": 0, "M": 0, "S": 0, "f": 0}, 0, 0
        most = {"m": 12, "d": 31, "H": 23, "M": 59, "S": 61}
        while i < len(format):
            if format[i] == "%":
                c, n = format[i + 1], ""
                while k < len(text) and text[k].isdigit() and len(n) < (4 if c == "Y" else 6 if c == "f" else 2) and int(n + text[k]) <= most.get(c, 999999):
                    n += text[k]
                    k += 1
                if c != "y" and c not in v or not n or c == "Y" and len(n) < 4 or c in "md" and int(n) == 0:
                    raise ValueError(f"time data {text!r} does not match format {format!r}")
                if c == "y":
                    v["Y"] = int(n) + (2000 if int(n) < 69 else 1900)
                else:
                    v[c] = int(n) * (10 ** (6 - len(n)) if c == "f" else 1)
                i += 2
            elif k < len(text) and text[k] == format[i]:
                i, k = i + 1, k + 1
            else:
                raise ValueError(f"time data {text!r} does not match format {format!r}")
        if k < len(text):
            raise ValueError("unconverted data remains: " + text[k:])
        return cls(v["Y"], v["m"], v["d"], v["H"], v["M"], v["S"], v["f"])
    def _key(self): return (self.year, self.month, self.day, self.hour, self.minute, self.second, self.microsecond)
    def _us(self): return ((_days(self.year, self.month, self.day) * 24 + self.hour) * 60 + self.minute) * 60000000 + self.second * 1000000 + self.microsecond
    def timetuple(self): return _time.struct_time(self._key()[0:6] + (self.weekday(), _days(self.year, self.month, self.day) - _days(self.year, 1, 1) + 1, -1))
    def timestamp(self): return (self._us() - (self.tzinfo.utcoffset(self)._us if self.tzinfo else 0)) / 1000000 - _ZERO * 86400
    def date(self): return date(self.year, self.month, self.day)
    def time(self): return time(self.hour, self.minute, self.second, self.microsecond)
    def replace(self, **k):
        v = dict(zip(("year", "month", "day", "hour", "minute", "second", "microsecond"), self._key()), tzinfo=self.tzinfo)
        v.update(k)
        return datetime(**v)
    def isoformat(self, sep="T", timespec="auto"):
        t = "%02d:%02d:%02d" % self._key()[3:6]
        t = t[:5] if timespec == "minutes" else t + ".%03d" % (self.microsecond // 1000) if timespec == "milliseconds" else t + (".%06d" % self.microsecond if self.microsecond and timespec != "seconds" else "")
        return "%04d-%02d-%02d" % self._key()[0:3] + sep + t + (self.tzinfo._text() if self.tzinfo else "")
    def __str__(self): return self.isoformat(" ")
    def __repr__(self): return "datetime.datetime(" + ", ".join([str(x) for x in self._key()[0:7 if self.microsecond else 6 if self.second else 5]]) + (", tzinfo=" + repr(self.tzinfo) if self.tzinfo else "") + ")"
    def __add__(self, o):
        us = self._us() + o._us
        n, s = us // 86400000000, us // 1000000 % 86400
        return datetime(*_date(n), s // 3600, s // 60 % 60, s % 60, us % 1000000, self.tzinfo)
    def __sub__(self, o):
        if isinstance(o, timedelta):
            return self + -o
        if (self.tzinfo is None) != (o.tzinfo is None):
            raise TypeError("can't subtract offset-naive and offset-aware datetimes")
        return timedelta(microseconds=self._us() - o._us() - (self.utcoffset()._us - o.utcoffset()._us if self.tzinfo else 0))
)py", nullptr},
};

}  // namespace

const std::vector<Book>& drawBooks() { return kBooks; }

}  // namespace ckt
