// =============================================================================
//  circuit/books_pil.cpp  -  PIL, with which programs in Python make and change pictures
// =============================================================================
//  Drawing is done by canvas.cpp, whatever goes through a whole picture by pillow.cpp, and
//  files are read and written by pictures.cpp. A picture's dots lie in a bytearray, _b, with
//  _n bytes for each of them.
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int           kPi = Book::Pi;
const std::vector<Book> kBooks = {
    {"PIL", kPi, "__version__ = '11.1.0'\nclass UnidentifiedImageError(OSError): pass\n", nullptr},
    {"PIL.ImageColor", kPi, R"py(
_all = """
aliceblue f0f8ff antiquewhite faebd7 aqua 00ffff aquamarine 7fffd4 azure f0ffff beige f5f5dc bisque ffe4c4 black 000000 blanchedalmond ffebcd
blue 0000ff blueviolet 8a2be2 brown a52a2a burlywood deb887 cadetblue 5f9ea0 chartreuse 7fff00 chocolate d2691e coral ff7f50 cornflowerblue 6495ed
cornsilk fff8dc crimson dc143c cyan 00ffff darkblue 00008b darkcyan 008b8b darkgoldenrod b8860b darkgray a9a9a9 darkgreen 006400 darkgrey a9a9a9
darkkhaki bdb76b darkmagenta 8b008b darkolivegreen 556b2f darkorange ff8c00 darkorchid 9932cc darkred 8b0000 darksalmon e9967a darkseagreen 8fbc8f
darkslateblue 483d8b darkslategray 2f4f4f darkslategrey 2f4f4f darkturquoise 00ced1 darkviolet 9400d3 deeppink ff1493 deepskyblue 00bfff dimgray 696969
dimgrey 696969 dodgerblue 1e90ff firebrick b22222 floralwhite fffaf0 forestgreen 228b22 fuchsia ff00ff gainsboro dcdcdc ghostwhite f8f8ff gold ffd700
goldenrod daa520 gray 808080 green 008000 greenyellow adff2f grey 808080 honeydew f0fff0 hotpink ff69b4 indianred cd5c5c indigo 4b0082 ivory fffff0
khaki f0e68c lavender e6e6fa lavenderblush fff0f5 lawngreen 7cfc00 lemonchiffon fffacd lightblue add8e6 lightcoral f08080 lightcyan e0ffff
lightgoldenrodyellow fafad2 lightgray d3d3d3 lightgreen 90ee90 lightgrey d3d3d3 lightpink ffb6c1 lightsalmon ffa07a lightseagreen 20b2aa
lightskyblue 87cefa lightslategray 778899 lightslategrey 778899 lightsteelblue b0c4de lightyellow ffffe0 lime 00ff00 limegreen 32cd32 linen faf0e6
magenta ff00ff maroon 800000 mediumaquamarine 66cdaa mediumblue 0000cd mediumorchid ba55d3 mediumpurple 9370db mediumseagreen 3cb371
mediumslateblue 7b68ee mediumspringgreen 00fa9a mediumturquoise 48d1cc mediumvioletred c71585 midnightblue 191970 mintcream f5fffa mistyrose ffe4e1
moccasin ffe4b5 navajowhite ffdead navy 000080 oldlace fdf5e6 olive 808000 olivedrab 6b8e23 orange ffa500 orangered ff4500 orchid da70d6
palegoldenrod eee8aa palegreen 98fb98 paleturquoise afeeee palevioletred db7093 papayawhip ffefd5 peachpuff ffdab9 peru cd853f pink ffc0cb plum dda0dd
powderblue b0e0e6 purple 800080 rebeccapurple 663399 red ff0000 rosybrown bc8f8f royalblue 4169e1 saddlebrown 8b4513 salmon fa8072 sandybrown f4a460
seagreen 2e8b57 seashell fff5ee sienna a0522d silver c0c0c0 skyblue 87ceeb slateblue 6a5acd slategray 708090 slategrey 708090 snow fffafa
springgreen 00ff7f steelblue 4682b4 tan d2b48c teal 008080 thistle d8bfd8 tomato ff6347 turquoise 40e0d0 violet ee82ee wheat f5deb3 white ffffff
whitesmoke f5f5f5 yellow ffff00 yellowgreen 9acd32
"""
colormap = {}
def _names():
    a = _all.split()
    for k in range(0, len(a), 2):
        colormap[a[k]] = "#" + a[k + 1]
_names()
def _wrong(color): return ValueError(f"unknown color specifier: {repr(color)}")
def getrgb(color):
    if len(color) > 100:
        raise ValueError("color specifier is too long")
    c = color.lower().strip()
    c = colormap.get(c, c)
    if isinstance(c, tuple):
        return c
    if c[0:1] == "#":
        h = c[1:]
        if len(h) in (3, 4):
            h = "".join([x * 2 for x in h])
        if len(h) not in (6, 8) or h.strip("0123456789abcdef"):
            raise _wrong(color)
        return tuple([int(h[k:k + 2], 16) for k in range(0, len(h), 2)])
    kind, _, rest = c.partition("(")
    if kind in ("rgb", "rgba", "hsl", "hsv", "hsb") and rest[-1:] == ")":
        v = [x.strip() for x in rest[:-1].split(",")]
        try:
            if kind == "rgba" and len(v) == 4:
                return tuple([int(x) for x in v])
            if kind == "rgb" and len(v) == 3:
                return tuple([int(int(x[:-1]) * 255 / 100.0 + 0.5) if x[-1] == "%" else int(x) for x in v])
            if len(v) == 3:
                h, s, x = float(v[0]) / 360.0 % 1.0, float(v[1].rstrip("%")) / 100.0, float(v[2].rstrip("%")) / 100.0
                if kind == "hsl":
                    top = x + s * min(x, 1 - x)
                    s, x = 2 * (1 - x / top) if top else 0, top
                def part(n):
                    k = (n + h * 6) % 6
                    return int((x - x * s * max(0, min(k, 4 - k, 1))) * 255 + 0.5)
                return part(5), part(3), part(1)
        except ValueError:
            pass
    raise _wrong(color)
def getcolor(color, mode):
    c = getrgb(color)
    a = c[3] if len(c) > 3 else 255
    if mode == "HSV":
        import _pillow
        return tuple(_pillow.space(bytes(c[:3]), 1, 1, 3, 0))
    if mode in ("1", "L"):
        return (c[0] * 19595 + c[1] * 38470 + c[2] * 7471 + 0x8000) >> 16
    return c[:3] + (a,) if mode[-1] == "A" else c[:3]
# What a canvas wants to have for it: the bytes of a dot as one number.
def ink(mode, color):
    if isinstance(color, str):
        color = getcolor(color, mode)
    if isinstance(color, (tuple, list)):
        if mode in ("1", "L"):
            if len(color) != 1:
                raise TypeError("color must be int or single-element tuple")
            color = color[0]
        elif len(color) not in ((3, 4) if mode != "HSV" else (3,)):
            raise TypeError("color must be int, or tuple of one, three or four elements")
        else:
            r, g, b = [max(0, min(255, int(v))) for v in color[:3]]
            return (max(0, min(255, int(color[3]))) if len(color) > 3 else 255) << 24 | r << 16 | g << 8 | b if mode == "RGBA" else r << 16 | g << 8 | b
    color = int(color)
    if mode in ("1", "L"):
        return max(0, min(255, color)) if mode == "L" else 255 if color else 0
    n = (color & 255) << 16 | color & 0xff00 | color >> 16 & 255
    return n | (color >> 24 & 255) << 24 if mode == "RGBA" else n
)py", nullptr},
    {"PIL.Image", kPi, R"py(
import builtins, math, os
import _camera, _draw
import _pillow as _p
from enum import IntEnum
from PIL import UnidentifiedImageError
from PIL.ImageColor import ink
class Resampling(IntEnum):
    NEAREST, BOX, BILINEAR, HAMMING, BICUBIC, LANCZOS = 0, 4, 2, 5, 3, 1
class Transpose(IntEnum):
    FLIP_LEFT_RIGHT, FLIP_TOP_BOTTOM, ROTATE_90, ROTATE_180, ROTATE_270, TRANSPOSE, TRANSVERSE = 0, 1, 2, 3, 4, 5, 6
class Transform(IntEnum):
    AFFINE, EXTENT, PERSPECTIVE, QUAD, MESH = 0, 1, 2, 3, 4
class Dither(IntEnum):
    NONE, ORDERED, RASTERIZE, FLOYDSTEINBERG = 0, 1, 2, 3
NEAREST, BOX, BILINEAR, HAMMING, BICUBIC, LANCZOS, ANTIALIAS = Resampling.NEAREST, Resampling.BOX, Resampling.BILINEAR, Resampling.HAMMING, Resampling.BICUBIC, Resampling.LANCZOS, Resampling.LANCZOS
FLIP_LEFT_RIGHT, FLIP_TOP_BOTTOM, ROTATE_90, ROTATE_180, ROTATE_270, TRANSPOSE, TRANSVERSE = [Transpose(k) for k in range(7)]
AFFINE, EXTENT, NONE, FLOYDSTEINBERG = Transform.AFFINE, Transform.EXTENT, Dither.NONE, Dither.FLOYDSTEINBERG
MAX_IMAGE_PIXELS = 89478485
_each = {"1": 1, "L": 1, "RGB": 3, "RGBA": 4, "HSV": 3, "YCbCr": 3}
_forms = {1: 6, 3: 7, 4: 9}
_kinds = {".jpg": "JPEG", ".jpeg": "JPEG", ".jpe": "JPEG", ".jfif": "JPEG", ".png": "PNG", ".bmp": "BMP", ".dib": "BMP", ".ppm": "PPM", ".pgm": "PPM", ".pbm": "PPM", ".pnm": "PPM"}
_qualities = {"web_low": 75, "web_medium": 75, "web_high": 75, "web_very_high": 75, "web_maximum": 75, "low": 75, "medium": 75, "high": 75, "maximum": 75}
def _mode(mode):
    if mode not in _each:
        raise ValueError("unrecognized image mode" if mode not in ("P", "I", "F", "LA", "CMYK", "LAB", "PA", "I;16") else f"the lab's PIL has no mode {mode}: only 1, L, RGB, RGBA, HSV and YCbCr")
    return _each[mode]
class Image:
    format = None
    filename = ""
    readonly = 0
    def __init__(self, mode, size, data=None):
        n = _mode(mode)
        self.mode, self.info = mode, {}
        self.size = (int(size[0]), int(size[1]))
        self.width, self.height = self.size
        if self.width < 0 or self.height < 0:
            raise ValueError("Width and height must be >= 0")
        self._n = n
        self._b = bytearray(self.width * self.height * n) if data is None else data
        self._made = None
    # Its canvas is made when something is drawn on it.
    @property
    def _c(self):
        if self._made is None:
            self._made = _draw.canvas(self._b, self.width, self.height, _forms[self._n])
        return self._made
    def _new(self, data, size=None, mode=None):
        im = Image(mode or self.mode, size or self.size, data)
        im.info = dict(self.info)
        return im
    def _out(self, n):
        if self._n == 1:
            return n
        return (n >> 16 & 255, n >> 8 & 255, n & 255, n >> 24 & 255)[:self._n]
    def __repr__(self): return "<PIL.Image.Image image mode=%s size=%dx%d at 0x%X>" % (self.mode, self.width, self.height, id(self))
    def __eq__(self, other): return isinstance(other, Image) and self.mode == other.mode and self.size == other.size and self._b == other._b
    def __array__(self, dtype=None, copy=None):
        import numpy as np
        a = np.frombuffer(bytes(self._b), np.uint8)
        a = a.reshape(self.height, self.width) if self._n == 1 else a.reshape(self.height, self.width, self._n)
        return a != 0 if self.mode == "1" else a
    def getbands(self): return {"RGB": ("R", "G", "B"), "RGBA": ("R", "G", "B", "A"), "HSV": ("H", "S", "V"), "YCbCr": ("Y", "Cb", "Cr")}.get(self.mode, (self.mode,))
    def _at(self, xy):
        x, y = xy
        x, y = x + self.width if x < 0 else x, y + self.height if y < 0 else y
        if not (0 <= x < self.width and 0 <= y < self.height):
            raise IndexError("image index out of range")
        return x, y
    def getpixel(self, xy):
        x, y = self._at(xy)
        return self._out(self._c.pixel(x, y))
    def putpixel(self, xy, value):
        x, y = self._at(xy)
        self._c.pixel(x, y, ink(self.mode, value))
    def load(self): return _Dots(self)
    def verify(self): pass
    def tobytes(self, encoder_name="raw", *args):
        if self.mode != "1":
            return bytes(self._b)
        b = bytearray((self.width + 7) // 8 * self.height)
        if b:
            _draw.canvas(b, self.width, self.height, 3, (self.width + 7) // 8 * 8).take(self._c, 1, 1)
        return bytes(b)
    def frombytes(self, data, decoder_name="raw", *args): self._b[:] = frombytes(self.mode, self.size, data)._b
    def getdata(self, band=None):
        if band is not None:
            return list(self.getchannel(band)._b)
        if self._n == 1:
            return list(self._b)
        b, n = self._b, self._n
        return [tuple(b[k:k + n]) for k in range(0, len(b), n)]
    def putdata(self, data, scale=1.0, offset=0.0):
        k = 0
        for v in data:
            if self._n == 1:
                self._b[k] = max(0, min(255, int(v * scale + offset)))
            else:
                self._b[k:k + self._n] = bytes(tuple(v) + (255,) if len(v) < self._n else v)
            k += self._n
    def copy(self): return self._new(bytearray(self._b))
    def convert(self, mode=None, matrix=None, dither=None, palette=0, colors=256):
        if mode is None or mode == self.mode:
            return self.copy()
        _mode(mode)
        w, h, n, b, was = self.width, self.height, self._n, self._b, self.mode
        if was in ("HSV", "YCbCr"):
            return self._new(_p.space(b, w, h, 3, 1 if was == "HSV" else 3), None, "RGB").convert(mode, matrix, dither)
        if mode == "YCbCr" and n == 1:
            middle = bytes([128]) * (w * h)
            return self._new(_p.join(w, h, [bytes(b), middle, middle]), None, mode)
        if mode in ("HSV", "YCbCr"):
            return self._new(_p.space(self.convert("RGB")._b, w, h, 3, 0 if mode == "HSV" else 2), None, mode)
        if mode == "1":
            if dither is None or dither == 3:
                return self._new(_p.dither(b, w, h, n), None, mode)
            return self._new(_p.dither(b, w, h, n, 0), None, mode)
        if mode == "L":
            return self._new(bytearray(b) if n == 1 else _p.grey(b, w, h, n), None, mode)
        return self._new(_p.bands(b, w, h, n, ([0, 0, 0] if n == 1 else [0, 1, 2]) + ([-1] if mode == "RGBA" else [])), None, mode)
    def resize(self, size, resample=None, box=None, reducing_gap=None):
        if resample is None:
            resample = 3
        elif resample not in (0, 1, 2, 3, 4, 5):
            raise ValueError(f"Unknown resampling filter ({resample}). Use Image.Resampling.NEAREST (0), Image.Resampling.LANCZOS (1), Image.Resampling.BILINEAR (2), Image.Resampling.BICUBIC (3), Image.Resampling.BOX (4) or Image.Resampling.HAMMING (5)")
        if reducing_gap is not None and reducing_gap < 1.0:
            raise ValueError("reducing_gap must be 1.0 or greater")
        size, all = (int(size[0]), int(size[1])), (0, 0, self.width, self.height)
        box = all if box is None else tuple(box)
        if size == self.size and box == all:
            return self.copy()
        if self.mode == "1":
            resample = 0
        if reducing_gap is not None and resample != 0 and box == all:
            fx, fy = [int(self.size[k] / size[k] / reducing_gap) or 1 for k in (0, 1)]
            if fx > 1 or fy > 1:
                return self.reduce((fx, fy)).resize(size, resample, (0, 0, self.width / fx, self.height / fy))
        return self._new(_p.resize(self._b, self.width, self.height, self._n, size[0], size[1], int(resample), *box), size)
    def reduce(self, factor, box=None):
        fx, fy = factor if isinstance(factor, (tuple, list)) else (factor, factor)
        im = self if box is None else self.crop(box)
        return im._new(_p.reduce(im._b, im.width, im.height, im._n, fx, fy), ((im.width + fx - 1) // fx, (im.height + fy - 1) // fy))
    def thumbnail(self, size, resample=3, reducing_gap=2.0):
        x, y = math.floor(size[0]), math.floor(size[1])
        if x >= self.width and y >= self.height:
            return
        def close(number, key): return max(min(math.floor(number), math.ceil(number), key=key), 1)
        a = self.width / self.height
        if x / y >= a:
            x = close(y * a, lambda n: abs(a - n / y))
        else:
            y = close(x / a, lambda n: 0 if n == 0 else abs(a - x / n))
        im = self.resize((x, y), resample, None, reducing_gap)
        self.size, self._b, self._made = im.size, im._b, None
        self.width, self.height = im.size
    def crop(self, box=None):
        if box is None:
            return self.copy()
        x0, y0, x1, y1 = [int(round(v)) for v in box]
        if x1 < x0:
            raise ValueError("Coordinate 'right' is less than 'left'")
        if y1 < y0:
            raise ValueError("Coordinate 'lower' is less than 'upper'")
        im = self._new(None, (x1 - x0, y1 - y0))
        _p.paste(im._b, im.width, im.height, self._n, self._b, self.width, self.height, -x0, -y0)
        return im
    def paste(self, im, box=None, mask=None):
        if isinstance(box, Image):
            box, mask = None, box
        box = (0, 0) if box is None else tuple([int(v) for v in box])
        from_picture = isinstance(im, Image)
        if len(box) == 2:
            of = im if from_picture else mask
            if of is None:
                w, h = self.width - box[0], self.height - box[1]
                if box != (0, 0):
                    raise ValueError("cannot determine region size; use 4-item box")
            else:
                w, h = of.size
        else:
            w, h = box[2] - box[0], box[3] - box[1]
        if (from_picture and im.size != (w, h)) or (mask is not None and mask.size != (w, h)):
            raise ValueError("images do not match")
        if mask is not None and mask.mode not in ("1", "L", "RGBA"):
            raise ValueError("bad transparency mask")
        if from_picture:
            b = im._b if im.mode == self.mode else im.convert(self.mode)._b
        else:
            n = ink(self.mode, im)
            b = bytes((n,) if self._n == 1 else (n >> 16 & 255, n >> 8 & 255, n & 255, n >> 24)[:self._n])
        _p.paste(self._b, self.width, self.height, self._n, b, w, h, box[0], box[1], None if mask is None else mask._b, 1 if mask is None else mask._n)
    def alpha_composite(self, im, dest=(0, 0), source=(0, 0)):
        part = im.crop(tuple(source) + (im.size if len(source) == 2 else ()))
        box = tuple(dest) + (dest[0] + part.width, dest[1] + part.height)
        self.paste(alpha_composite(self.crop(box), part), box)
    def putalpha(self, alpha):
        if self.mode != "RGBA":
            im = self.convert("RGBA")
            self.mode, self._n, self._b, self._made = "RGBA", 4, im._b, None
        a = alpha.convert("L")._b if isinstance(alpha, Image) else bytes([alpha]) * (self.width * self.height)
        self._b[:] = _p.join(self.width, self.height, [self.getchannel(k)._b for k in range(3)] + [a])
    def split(self): return tuple([self.getchannel(k) for k in range(self._n)])
    def getchannel(self, channel):
        if isinstance(channel, str):
            if channel not in self.getbands():
                raise ValueError(f'The image has no channel "{channel}"')
            channel = self.getbands().index(channel)
        return self.copy() if self._n == 1 else self._new(_p.bands(self._b, self.width, self.height, self._n, [channel]), None, "L")
    def point(self, lut, mode=None):
        if callable(lut):
            lut = [lut(k) for k in range(256)] * self._n
        lut = [int(round(v)) if isinstance(v, float) else int(v) for v in lut]
        if mode == "1":
            lut = [255 if v else 0 for v in lut]
        return self._new(_p.table(self._b, self.width, self.height, self._n, lut), None, mode)
    def transpose(self, method):
        method = int(method)
        side = method in (2, 4, 5, 6)
        im = self._new(None, (self.height, self.width) if side else self.size)
        if im._b:
            self._c.turn((0, 2, 1, 2, 3, 3, 1)[method])
            im._c.take(self._c, 0, 0, method in (0, 1, 5, 6))
            self._c.turn(0)
        return im
    def rotate(self, angle, resample=0, expand=0, center=None, translate=None, fillcolor=None):
        angle = angle % 360.0
        if not (center or translate):
            if angle == 0:
                return self.copy()
            if angle == 180:
                return self.transpose(3)
            if angle in (90, 270) and (expand or self.width == self.height):
                return self.transpose(2 if angle == 90 else 4)
        w, h = self.size
        move, middle, a = translate or (0, 0), center or (w / 2, h / 2), -math.radians(angle)
        m = [round(math.cos(a), 15), round(math.sin(a), 15), 0.0, round(-math.sin(a), 15), round(math.cos(a), 15), 0.0]
        def through(x, y): return m[0] * x + m[1] * y + m[2], m[3] * x + m[4] * y + m[5]
        m[2], m[5] = through(-middle[0] - move[0], -middle[1] - move[1])
        m[2] += middle[0]
        m[5] += middle[1]
        if expand:
            c = [through(x, y) for x, y in ((0, 0), (w, 0), (w, h), (0, h))]
            xs, ys = [p[0] for p in c], [p[1] for p in c]
            wide, high = math.ceil(max(xs)) - math.floor(min(xs)), math.ceil(max(ys)) - math.floor(min(ys))
            m[2], m[5] = through(-(wide - w) / 2.0, -(high - h) / 2.0)
            w, h = wide, high
        return self.transform((w, h), 0, m, resample, fillcolor=fillcolor)
    def transform(self, size, method, data=None, resample=0, fill=1, fillcolor=None):
        if method == 1:
            x0, y0, x1, y1 = data
            data = ((x1 - x0) / size[0], 0, x0, 0, (y1 - y0) / size[1], y0)
        elif method != 0:
            raise ValueError("the lab's PIL knows the transforms AFFINE and EXTENT")
        n = 0 if fillcolor is None else ink(self.mode, fillcolor)
        b = bytes((n,) if self._n == 1 else (n >> 16 & 255, n >> 8 & 255, n & 255, n >> 24)[:self._n])
        return self._new(_p.affine(self._b, self.width, self.height, self._n, size[0], size[1], data, 0 if self.mode == "1" else int(resample), b), size)
    def filter(self, filter):
        f = filter() if isinstance(filter, type) else filter
        if not hasattr(f, "filter"):
            raise TypeError("filter argument should be ImageFilter.Filter instance or class")
        return self._new(f.filter(self))
    def histogram(self, mask=None, extrema=None): return _p.histogram(self._b, self.width, self.height, self._n, None if mask is None else mask._b)
    def getbbox(self, *, alpha_only=True): return _p.bounds(self._b, self.width, self.height, self._n) if alpha_only or self._n < 4 else self.convert("RGB").getbbox()
    def getextrema(self):
        all = []
        h = self.histogram()
        for k in range(self._n):
            there = [v for v in range(256) if h[256 * k + v]]
            all.append((there[0], there[-1]))
        return all[0] if self._n == 1 else tuple(all)
    def getcolors(self, maxcolors=256):
        many = {}
        for v in self.getdata():
            many[v] = many.get(v, 0) + 1
            if len(many) > maxcolors:
                return None
        return [(many[v], v) for v in sorted(many)]
    def show(self, title=None, **more): _camera.show(title or "PIL", self._b if self.mode not in ("HSV", "YCbCr") else self.convert("RGB")._b, False, self.width, self.height, self._n)
)py" R"py(    def save(self, fp, format=None, **params):
        name = os.fspath(fp) if isinstance(fp, str) or hasattr(fp, "__fspath__") else ""
        if format is None:
            ext = os.path.splitext(name or getattr(fp, "name", ""))[1].lower()
            if ext not in _kinds:
                raise ValueError(f"unknown file extension: {ext}")
            format = _kinds[ext]
        format = format.upper()
        if format not in _kinds.values():
            raise KeyError(format)
        if format in ("JPEG", "BMP", "PPM") and self.mode in (("RGBA", "HSV") if format == "JPEG" else ("HSV", "YCbCr")):
            raise OSError(f"cannot write mode {self.mode} as {format}")
        q, fine = params.get("quality", 75), params.get("subsampling") in (0, "4:4:4")
        im = self.convert("RGB") if self.mode in ("HSV", "YCbCr") else self
        data = _camera.encode(format, im._b, im.width, im.height, im._n, False, _qualities.get(q, 75) if isinstance(q, str) else 75 if q <= 0 else q, fine)
        if name:
            with builtins.open(name, "wb") as f:
                f.write(data)
        else:
            fp.write(data)
    def seek(self, frame):
        if frame != 0:
            raise EOFError("no more images in file")
    def tell(self): return 0
    def close(self): pass
    def __enter__(self): return self
    def __exit__(self, *e): pass
class _Dots:
    def __init__(self, im): self._im = im
    def __getitem__(self, xy): return self._im.getpixel(xy)
    def __setitem__(self, xy, v): self._im.putpixel(xy, v)
def new(mode, size, color=0):
    im = Image(mode, size)
    if color is not None and color != 0 and im._b:
        im._c.fill(ink(mode, color))
    return im
def frombytes(mode, size, data, decoder_name="raw", *args):
    im = Image(mode, size)
    w, h = im.size
    if mode == "1":
        if len(data) < (w + 7) // 8 * h:
            raise ValueError("not enough image data")
        im._c.take(_draw.canvas(bytearray(data), w, h, 3, (w + 7) // 8 * 8), 1, 1)
    elif len(data) != len(im._b):
        raise ValueError("not enough image data" if len(data) < len(im._b) else "cannot decode image data")
    else:
        im._b[:] = data
    return im
def frombuffer(mode, size, data, decoder_name="raw", *args): return frombytes(mode, size, data)
def fromarray(obj, mode=None):
    import numpy as np
    a = np.asarray(obj)
    kind = (1, 1) + a.shape[2:], a.dtype.str
    if a.dtype == np.uint8 and a.ndim in (2, 3) and kind[0][2:] in ((), (3,), (4,)):
        return frombytes(mode or ("L" if a.ndim == 2 else "RGB" if a.shape[2] == 3 else "RGBA"), (a.shape[1], a.shape[0]), a.tobytes())
    if a.dtype == bool and a.ndim == 2:
        return Image("1", (a.shape[1], a.shape[0]), bytearray((a * np.uint8(255)).tobytes()))
    if a.ndim == 2 and kind[1][1:] in ("i4", "f4", "f8", "i2", "u2"):
        raise TypeError(f"the lab's PIL has no pictures of {a.dtype}: only of uint8, as a.astype(np.uint8) gives them")
    raise TypeError("Cannot handle this data type: %s, %s" % kind)
def open(fp, mode="r", formats=None):
    if mode != "r":
        raise ValueError(f"bad mode {repr(mode)}")
    name = ""
    if hasattr(fp, "read"):
        data = fp.read()
    else:
        name = os.fspath(fp)
        with builtins.open(name, "rb") as f:
            data = f.read()
    r = _camera.decode(data)
    if isinstance(r, str):
        if _camera.kind(data):
            raise OSError(r)
        raise UnidentifiedImageError("cannot identify image file %r" % (name or fp))
    kind, w, h, n, a = r
    im = Image({1: "L", 3: "RGB", 4: "RGBA"}[n], (w, h), bytearray(a.tobytes()))
    im.format, im.filename = kind, name
    return im
def merge(mode, bands):
    if len(bands) != _mode(mode):
        raise ValueError("wrong number of bands")
    for b in bands:
        if b.size != bands[0].size:
            raise ValueError("size mismatch")
        if b._n != 1:
            raise ValueError("mode mismatch")
    return Image(mode, bands[0].size, bytearray(bands[0]._b) if len(bands) == 1 else _p.join(bands[0].width, bands[0].height, [b._b for b in bands]))
def _two(a, b, how, much=0, more=0):
    if a.mode != b.mode or (how == 0 and a.size != b.size):
        raise ValueError("images do not match")
    if a.size != b.size:
        w, h = min(a.width, b.width), min(a.height, b.height)
        a, b = a.crop((0, 0, w, h)), b.crop((0, 0, w, h))
    return Image(a.mode, a.size, _p.mix(a._b, b._b, a.width, a.height, a._n, how, much, more))
def blend(im1, im2, alpha): return _two(im1, im2, 0, alpha)
def composite(image1, image2, mask):
    im = image2.copy()
    im.paste(image1, None, mask)
    return im
def alpha_composite(im1, im2):
    if im1.mode != "RGBA" or im2.mode != "RGBA":
        raise ValueError("image has wrong mode")
    if im1.size != im2.size:
        raise ValueError("images do not match")
    return Image("RGBA", im1.size, _p.over(im1._b, im2._b, im1.width, im1.height))
def eval(image, *args): return image.point(args[0])
def isImageType(t): return isinstance(t, Image)
def init(): return 1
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
    {"PIL.ImageFilter", kPi, R"py(
import _pillow as _p
class Filter: pass
class MultibandFilter(Filter): pass
class Kernel(MultibandFilter):
    name = "Kernel"
    def __init__(self, size, kernel, scale=None, offset=0):
        scale = sum(kernel) if scale is None else scale
        if size[0] * size[1] != len(kernel):
            raise ValueError("not enough coefficients in kernel")
        self.filterargs = size, scale, offset, kernel
    def filter(self, im):
        size, scale, offset, kernel = self.filterargs
        if size not in ((3, 3), (5, 5)):
            raise ValueError("bad kernel size")
        return _p.kernel(im._b, im.width, im.height, im._n, size[0], kernel, scale, offset)
class BuiltinFilter(Kernel):
    def __init__(self): pass
class RankFilter(Filter):
    name = "Rank"
    def __init__(self, size, rank): self.size, self.rank = size, rank
    def filter(self, im): return _p.rank(im._b, im.width, im.height, im._n, self.size, self.rank)
class MedianFilter(RankFilter):
    name = "Median"
    def __init__(self, size=3): self.size, self.rank = size, size * size // 2
class MinFilter(RankFilter):
    name = "Min"
    def __init__(self, size=3): self.size, self.rank = size, 0
class MaxFilter(RankFilter):
    name = "Max"
    def __init__(self, size=3): self.size, self.rank = size, size * size - 1
class BoxBlur(MultibandFilter):
    name = "BoxBlur"
    _bell = False
    def __init__(self, radius):
        x, y = radius if isinstance(radius, (tuple, list)) else (radius, radius)
        if x < 0 or y < 0:
            raise ValueError("radius must be >= 0")
        self.radius = radius
    def filter(self, im):
        x, y = self.radius if isinstance(self.radius, (tuple, list)) else (self.radius, self.radius)
        return _p.blur(im._b, im.width, im.height, im._n, x, y, self._bell)
class GaussianBlur(BoxBlur):
    name = "GaussianBlur"
    _bell = True
    def __init__(self, radius=2): self.radius = radius
class UnsharpMask(MultibandFilter):
    name = "UnsharpMask"
    def __init__(self, radius=2, percent=150, threshold=3): self.radius, self.percent, self.threshold = radius, percent, threshold
    def filter(self, im):
        soft = _p.blur(im._b, im.width, im.height, im._n, self.radius, self.radius, True)
        return _p.sharpen(im._b, soft, im.width, im.height, im._n, self.percent, self.threshold)
def _ready(name, size, scale, offset, kernel): return type(name.replace(" ", "_").replace("-", "_").upper(), (BuiltinFilter,), {"name": name, "filterargs": ((size, size), scale, offset, kernel)})
BLUR = _ready("Blur", 5, 16, 0, (1, 1, 1, 1, 1, 1, 0, 0, 0, 1, 1, 0, 0, 0, 1, 1, 0, 0, 0, 1, 1, 1, 1, 1, 1))
CONTOUR = _ready("Contour", 3, 1, 255, (-1, -1, -1, -1, 8, -1, -1, -1, -1))
DETAIL = _ready("Detail", 3, 6, 0, (0, -1, 0, -1, 10, -1, 0, -1, 0))
EDGE_ENHANCE = _ready("Edge-enhance", 3, 2, 0, (-1, -1, -1, -1, 10, -1, -1, -1, -1))
EDGE_ENHANCE_MORE = _ready("Edge-enhance More", 3, 1, 0, (-1, -1, -1, -1, 9, -1, -1, -1, -1))
EMBOSS = _ready("Emboss", 3, 1, 128, (-1, 0, 0, 0, 1, 0, 0, 0, 0))
FIND_EDGES = _ready("Find Edges", 3, 1, 0, (-1, -1, -1, -1, 8, -1, -1, -1, -1))
SHARPEN = _ready("Sharpen", 3, 16, 0, (-2, -2, -2, -2, 32, -2, -2, -2, -2))
SMOOTH = _ready("Smooth", 3, 13, 0, (1, 1, 1, 1, 5, 1, 1, 1, 1))
SMOOTH_MORE = _ready("Smooth More", 5, 100, 0, (1, 1, 1, 1, 1, 1, 5, 5, 5, 1, 1, 5, 44, 5, 1, 1, 5, 5, 5, 1, 1, 1, 1, 1, 1))
)py", nullptr},
    {"PIL.ImageOps", kPi, R"py(
import math
from PIL import Image
def grayscale(image): return image.convert("L")
def invert(image): return image.convert("L").point([255 - k for k in range(256)]).convert("1") if image.mode == "1" else image.point([255 - k for k in range(256)] * image._n)
def flip(image): return image.transpose(1)
def mirror(image): return image.transpose(0)
def exif_transpose(image, *, in_place=False): return None if in_place else image.copy()
def posterize(image, bits): return image.point([k & ~(2 ** (8 - bits) - 1) for k in range(256)] * image._n)
def solarize(image, threshold=128): return image.point([k if k < threshold else 255 - k for k in range(256)] * image._n)
def crop(image, border=0):
    a, b, c, d = _border(border)
    return image.crop((a, b, image.width - c, image.height - d))
def _border(border):
    if isinstance(border, (tuple, list)):
        return tuple(border) if len(border) == 4 else tuple(border) * 2
    return (border,) * 4
def expand(image, border=0, fill=0):
    a, b, c, d = _border(border)
    out = Image.new(image.mode, (a + image.width + c, b + image.height + d), fill)
    out.paste(image, (a, b))
    return out
def _cut(cutoff): return cutoff if isinstance(cutoff, (tuple, list)) else (cutoff, cutoff)
def autocontrast(image, cutoff=0, ignore=None, mask=None, preserve_tone=False):
    all, lut = image.convert("L").histogram(mask) if preserve_tone else image.histogram(mask), []
    for layer in range(0, len(all), 256):
        h = all[layer:layer + 256]
        if ignore is not None:
            for k in ignore if isinstance(ignore, (tuple, list)) else (ignore,):
                h[k] = 0
        if cutoff:
            n = sum(h)
            low, high = _cut(cutoff)
            for order, cut in ((range(256), int(n * low // 100)), (range(255, -1, -1), int(n * high // 100))):
                for k in order:
                    if cut > h[k]:
                        cut -= h[k]
                        h[k] = 0
                    else:
                        h[k] -= cut
                        cut = 0
                    if cut <= 0:
                        break
        there = [k for k in range(256) if h[k]]
        lo, hi = (there[0], there[-1]) if there else (255, 0)
        if hi <= lo:
            lut += list(range(256))
        else:
            scale = 255.0 / (hi - lo)
            lut += [max(0, min(255, int(k * scale - lo * scale))) for k in range(256)]
    return image.point(lut * image._n if len(lut) < 256 * image._n else lut)
def equalize(image, mask=None):
    all, lut = image.histogram(mask), []
    for b in range(0, len(all), 256):
        h = [n for n in all[b:b + 256] if n]
        step = (sum(h) - h[-1]) // 255 if len(h) > 1 else 0
        if not step:
            lut += list(range(256))
        else:
            n = step // 2
            for k in range(256):
                lut.append(n // step)
                n += all[k + b]
    return image.point([min(255, v) for v in lut])
def colorize(image, black, white, mid=None, blackpoint=0, whitepoint=255, midpoint=127):
    from PIL.ImageColor import getrgb
    a, b = [getrgb(c) if isinstance(c, str) else c for c in (black, white)]
    n = whitepoint - blackpoint
    bands = []
    for k in range(3):
        bands.append(image.point([a[k]] * blackpoint + [a[k] + i * (b[k] - a[k]) // n for i in range(n)] + [b[k]] * (256 - whitepoint)))
    return Image.merge("RGB", bands)
def scale(image, factor, resample=3):
    if factor <= 0:
        raise ValueError("the factor must be greater than 0")
    return image.copy() if factor == 1 else image.resize((round(factor * image.width), round(factor * image.height)), resample)
def contain(image, size, method=3):
    a, b = image.width / image.height, size[0] / size[1]
    if a != b:
        if a > b:
            size = size[0], round(image.height / image.width * size[0]) or size[1]
        else:
            size = round(image.width / image.height * size[1]) or size[0], size[1]
    return image.resize(size, method)
def cover(image, size, method=3):
    a, b = image.width / image.height, size[0] / size[1]
    if a != b:
        if a < b:
            size = size[0], round(image.height / image.width * size[0]) or size[1]
        else:
            size = round(image.width / image.height * size[1]) or size[0], size[1]
    return image.resize(size, method)
def pad(image, size, method=3, color=None, centering=(0.5, 0.5)):
    im = contain(image, size, method)
    if im.size == tuple(size):
        return im
    out = Image.new(image.mode, size, color or 0)
    if im.width != size[0]:
        out.paste(im, (round((size[0] - im.width) * max(0, min(centering[0], 1))), 0))
    else:
        out.paste(im, (0, round((size[1] - im.height) * max(0, min(centering[1], 1)))))
    return out
def fit(image, size, method=3, bleed=0.0, centering=(0.5, 0.5)):
    cx, cy = [c if 0.0 <= c <= 1.0 else 0.5 for c in centering]
    if not 0.0 <= bleed < 0.5:
        bleed = 0.0
    bx, by = bleed * image.width, bleed * image.height
    w, h = image.width - bx * 2, image.height - by * 2
    was, now = w / h, size[0] / size[1]
    if was == now:
        cw, ch = w, h
    elif was >= now:
        cw, ch = now * h, h
    else:
        cw, ch = w, w / now
    x, y = bx + (w - cw) * cx, by + (h - ch) * cy
    return image.resize(size, method, (x, y, x + cw, y + ch))
)py", nullptr},
    {"PIL.ImageEnhance", kPi, R"py(
from PIL import Image, ImageFilter
class _Enhance:
    def enhance(self, factor): return Image.blend(self.degenerate, self.image, factor)
class Color(_Enhance):
    def __init__(self, image): self.image, self.degenerate = image, image.convert("L").convert(image.mode)
class Contrast(_Enhance):
    def __init__(self, image):
        h = image.convert("L").histogram()
        n = sum(h)
        mean = int(sum([k * h[k] for k in range(256)]) / n + 0.5) if n else 0
        self.image, self.degenerate = image, Image.new("L", image.size, mean).convert(image.mode)
class Brightness(_Enhance):
    def __init__(self, image): self.image, self.degenerate = image, Image.new(image.mode, image.size, 0)
class Sharpness(_Enhance):
    def __init__(self, image): self.image, self.degenerate = image, image.filter(ImageFilter.SMOOTH)
)py", nullptr},
    {"PIL.ImageChops", kPi, R"py(
from PIL import Image
from PIL.Image import _two
def difference(image1, image2): return _two(image1, image2, 1)
def add(image1, image2, scale=1.0, offset=0): return _two(image1, image2, 2, scale, offset)
def subtract(image1, image2, scale=1.0, offset=0): return _two(image1, image2, 3, scale, offset)
def multiply(image1, image2): return _two(image1, image2, 4)
def screen(image1, image2): return _two(image1, image2, 5)
def lighter(image1, image2): return _two(image1, image2, 6)
def darker(image1, image2): return _two(image1, image2, 7)
def add_modulo(image1, image2): return _two(image1, image2, 8)
def subtract_modulo(image1, image2): return _two(image1, image2, 9)
def invert(image): return image.point([255 - k for k in range(256)] * image._n)
def constant(image, value): return Image.new("L", image.size, value)
def duplicate(image): return image.copy()
def blend(image1, image2, alpha): return Image.blend(image1, image2, alpha)
def composite(image1, image2, mask): return Image.composite(image1, image2, mask)
def logical_and(image1, image2): return _two(image1, image2, 7)
def logical_or(image1, image2): return _two(image1, image2, 6)
def logical_xor(image1, image2): return _two(image1, image2, 1)
)py", nullptr},
    {"PIL.ImageStat", kPi, R"py(
import math
from PIL import Image
class Stat:
    def __init__(self, image_or_list, mask=None):
        self.h = image_or_list.histogram(mask) if isinstance(image_or_list, Image.Image) else image_or_list
        h, self.bands = self.h, list(range(len(self.h) // 256))
        self.count = [sum(h[256 * b:256 * b + 256]) for b in self.bands]
        self.sum = [float(sum([k * h[256 * b + k] for k in range(256)])) for b in self.bands]
        self.sum2 = [float(sum([k * k * h[256 * b + k] for k in range(256)])) for b in self.bands]
        self.mean = [self.sum[b] / self.count[b] if self.count[b] else 0 for b in self.bands]
        self.rms = [math.sqrt(self.sum2[b] / self.count[b]) if self.count[b] else 0 for b in self.bands]
        self.var = [(self.sum2[b] - self.sum[b] ** 2.0 / self.count[b]) / self.count[b] if self.count[b] else 0 for b in self.bands]
        self.stddev = [math.sqrt(v) for v in self.var]
        self.extrema = [(min([k for k in range(256) if h[256 * b + k]] or [255]), max([k for k in range(256) if h[256 * b + k]] or [0])) for b in self.bands]
    @property
    def median(self):
        all = []
        for b in self.bands:
            s, half = 0, self.count[b] // 2
            for k in range(256):
                s += self.h[256 * b + k]
                if s > half:
                    break
            all.append(k)
        return all
)py", nullptr},
};

}  // namespace

const std::vector<Book>& pilBooks() { return kBooks; }

}  // namespace ckt
