import io
import zlib
import numpy as np
from PIL import Image, ImageChops, ImageColor, ImageDraw, ImageEnhance, ImageFilter, ImageOps, ImageStat

def out(name, im):
    print(name, im.mode, im.size, zlib.crc32(im.tobytes()))

yy, xx = np.mgrid[0:90, 0:120]  # a picture with slopes, edges and grain
im = np.stack([(2 * xx + yy) % 256, (2 * yy + 40 * ((xx // 17 + yy // 13) % 3)) % 256, ((xx - 60) ** 2 + (yy - 40) ** 2) // 14 % 256], 2) + (xx * 7919 + yy * 104729 + xx * yy * 31)[:, :, None] % 23
im = np.clip(im, 0, 255).astype(np.uint8)
im = Image.fromarray(im)
grey = im.convert("L")
out("grey", grey)
for m in ("1", "RGBA", "HSV", "YCbCr"):
    out("to" + m, im.convert(m))
    out("back" + m, im.convert(m).convert("RGB"))
    out("greyto" + m, grey.convert(m))
out("plain1", im.convert("1", dither=Image.Dither.NONE))
for f in range(6):
    out("small%d" % f, im.resize((57, 43), f))
    out("large%d" % f, im.resize((301, 199), f))
    out("one%d" % f, grey.resize((28, 28), f))
    out("box%d" % f, im.resize((60, 45), f, box=(10.5, 7.25, 110.75, 79)))
out("default", im.resize((64, 64)))
t = im.copy(); t.thumbnail((50, 50)); out("thumb", t)
t = im.copy(); t.thumbnail((20, 33)); out("thumb2", t)
out("reduce", im.reduce(3)); out("reduce2", im.reduce((2, 5)))
out("crop", im.crop((20, 10, 90, 70))); out("crop2", im.crop((-10, -5, 50, 300)))
for k in range(7):
    out("turn%d" % k, im.transpose(k))
for a in (30, 90, 123.4, 180, 270, -7):
    out("rotate%s" % a, im.rotate(a)); out("rotatee%s" % a, im.rotate(a, expand=True, fillcolor=(9, 200, 30)))
    out("rotateb%s" % a, im.rotate(a, resample=Image.BILINEAR)); out("rotatec%s" % a, im.rotate(a, resample=Image.BICUBIC, center=(10, 20), translate=(3, 4)))
for n in ("BLUR", "CONTOUR", "DETAIL", "EDGE_ENHANCE", "EDGE_ENHANCE_MORE", "EMBOSS", "FIND_EDGES", "SHARPEN", "SMOOTH", "SMOOTH_MORE"):
    out("f" + n, im.filter(getattr(ImageFilter, n)))
for r in (0.5, 1, 2, 3.7, 12):
    out("gauss%s" % r, im.filter(ImageFilter.GaussianBlur(r))); out("boxb%s" % r, im.filter(ImageFilter.BoxBlur(r)))
out("gaussxy", grey.filter(ImageFilter.GaussianBlur((1, 5))))
for n in (3, 5, 9):
    out("med%d" % n, im.filter(ImageFilter.MedianFilter(n))); out("min%d" % n, grey.filter(ImageFilter.MinFilter(n))); out("max%d" % n, grey.filter(ImageFilter.MaxFilter(n)))
out("rank", grey.filter(ImageFilter.RankFilter(5, 7)))
out("unsharp", im.filter(ImageFilter.UnsharpMask())); out("unsharp2", im.filter(ImageFilter.UnsharpMask(4, 80, 1)))
out("kernel", grey.filter(ImageFilter.Kernel((3, 3), [1, 2, 3, 4, 5, 6, 7, 8, 9])))
