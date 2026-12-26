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
b4 = Image.fromarray(np.dstack([np.asarray(im)[::-1, ::-1], (xx * 5 + yy) % 256]).astype(np.uint8))
b3 = b4.convert("RGB")
for f in (0.0, 0.3, 1.0, 1.7):
    out("bright%s" % f, ImageEnhance.Brightness(im).enhance(f)); out("contrast%s" % f, ImageEnhance.Contrast(im).enhance(f))
    out("colour%s" % f, ImageEnhance.Color(im).enhance(f)); out("sharp%s" % f, ImageEnhance.Sharpness(im).enhance(f))
out("blend", Image.blend(im, b3, 0.4)); out("blend2", Image.blend(im, b3, 1.5))
for n in ("difference", "multiply", "screen", "lighter", "darker", "add_modulo", "subtract_modulo"):
    out(n, getattr(ImageChops, n)(im, b3))
out("add", ImageChops.add(im, b3)); out("add2", ImageChops.add(im, b3, 2.0, 10)); out("sub", ImageChops.subtract(im, b3, 0.5, 3)); out("invert", ImageChops.invert(im))
out("ainvert", ImageOps.invert(im)); out("auto", ImageOps.autocontrast(im)); out("auto2", ImageOps.autocontrast(im, cutoff=5)); out("auto3", ImageOps.autocontrast(grey, cutoff=(2, 10), ignore=7))
out("equal", ImageOps.equalize(im)); out("equalg", ImageOps.equalize(grey)); out("post", ImageOps.posterize(im, 3)); out("solar", ImageOps.solarize(im, 100))
out("fit", ImageOps.fit(im, (50, 70))); out("fit2", ImageOps.fit(im, (90, 30), Image.BILINEAR, 0.05, (0.2, 0.8))); out("pad", ImageOps.pad(im, (80, 120), color="orange")); out("contain", ImageOps.contain(im, (33, 90)))
out("cover", ImageOps.cover(im, (33, 90))); out("expand", ImageOps.expand(im, (3, 9), "navy")); out("ocrop", ImageOps.crop(im, 7)); out("scale", ImageOps.scale(im, 0.37)); out("colorize", ImageOps.colorize(grey, "#203040", "yellow"))
out("mirror", ImageOps.mirror(im)); out("flip", ImageOps.flip(im))
mask = Image.new("L", im.size, 0); ImageDraw.Draw(mask).ellipse((20, 10, 100, 90), fill=200)
c = im.copy(); c.paste(b3, (0, 0), mask); out("paste", c)
c = im.copy(); c.paste((10, 250, 30), (15, 25, 60, 70)); out("paste2", c)
c = im.copy(); c.paste(b4, (-20, 30), b4); out("paste3", c)
c = im.copy(); c.paste("red", None, mask); out("paste4", c)
c = b4.copy(); c.alpha_composite(b4.resize((40, 40)), (20, 30)); out("over", c)
out("over2", Image.alpha_composite(b4, b4.transpose(0)))
out("comp", Image.composite(im, b3, mask))
out("r4", b4.resize((77, 31))); out("r4n", b4.resize((77, 31), 0)); out("r4rot", b4.rotate(20, Image.BILINEAR)); out("r4rotc", b4.rotate(20, Image.BICUBIC, True))
c = im.copy(); c.putalpha(mask); out("putalpha", c)
for k, x in enumerate(b4.split()): out("band%d" % k, x)
out("merge", Image.merge("RGB", im.split()[::-1]))
out("point", im.point(lambda v: v * 1.7 - 20)); out("pointl", grey.point(lambda v: 255 if v > 90 else 0, "1"))
print(grey.getextrema(), im.getextrema(), mask.getbbox(), Image.new("L", (5, 5)).getbbox(), im.getbands(), b4.getbands())
s = ImageStat.Stat(im)
print(s.count, s.sum, s.mean, s.stddev, s.extrema, s.median, s.rms, s.var)
print(im.histogram()[100:120], grey.histogram(mask.point(lambda v: 255 if v else 0, "1"))[90:99])
print(ImageColor.getrgb("#abc"), ImageColor.getrgb("#12345678"), ImageColor.getrgb("rgb(1, 2,3)"), ImageColor.getrgb("rgb(10%,20%,100%)"), ImageColor.getrgb("hsl(120, 50%, 40%)"), ImageColor.getrgb("hsv(200,30%,90%)"), ImageColor.getrgb("RebeccaPurple"), ImageColor.getcolor("tomato", "L"), ImageColor.getcolor("tomato", "RGBA"))
a = np.asarray(im)
print(a.shape, a.dtype, a[3, 4], a.mean(), a.flags.writeable)
a = np.array(grey)
print(a.shape, a.dtype, a[3, 4], a.sum(), a.flags.writeable)
print(np.asarray(grey.convert("1"))[5, :12], np.array(b4)[7, 7], np.array(im, dtype=np.float32)[1, 1] / 255)
x = np.zeros((20, 30, 3), np.uint8); x[5:10, 5:20] = (255, 128, 0)
out("fromarray", Image.fromarray(x)); out("fromarray2", Image.fromarray(x[:, :, 0])); out("fromarray3", Image.fromarray(x[::-1, ::2])); out("fromarray4", Image.fromarray(x[:, :, 0] > 0))
for bad in (lambda: Image.fromarray(np.zeros((3, 3, 3))), lambda: Image.fromarray(np.zeros((3, 3, 5), np.uint8)), lambda: Image.open("nothing.png"), lambda: im.save("a.xyz"), lambda: b4.save("a.jpg"), lambda: im.getpixel((500, 2)),
            lambda: Image.new("XYZ", (3, 3)), lambda: im.paste(b3, (0, 0, 5, 5)), lambda: Image.blend(im, grey, 0.5), lambda: ImageColor.getrgb("nocolour"), lambda: im.resize((0, 5)), lambda: im.crop((50, 5, 10, 10)), lambda: Image.open("main.txt")):
    try:
        print(bad())
    except Exception as e:
        print(type(e).__name__, str(e)[:120])
print(im.getpixel((5, 6)), grey.getpixel((5, 6)), b4.getpixel((-1, -1)))
c = im.copy(); c.putpixel((1, 2), (3, 4, 5)); c.load()[2, 2] = (7, 8, 9); print(c.getpixel((1, 2)), c.load()[2, 2], c == im, im == im.copy())
im.save("saved.jpg"); im.save("saved90.jpg", quality=90, subsampling=0); im.save("saved.ppm"); grey.save("g.jpg", "JPEG", quality=30)
print(Image.open("saved.jpg").size, Image.open("saved.jpg").format, Image.open("saved.ppm").mode)
print([zlib.crc32(open(name, "rb").read()) for name in ("saved.jpg", "saved90.jpg", "g.jpg", "saved.ppm")])  # each byte of the files
out("again", Image.open("saved.jpg"))
import io
f = io.BytesIO(); im.save(f, format="PNG"); f.seek(0); out("viapng", Image.open(f))
print(list(im.getdata())[:3], list(grey.getdata())[:5])
