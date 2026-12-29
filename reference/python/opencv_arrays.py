import zlib
import cv2
import numpy as np

def out(name, a):  # whole numbers must be the same to the last one; of others a few sums tell enough
    a = np.asarray(a)
    if a.dtype.kind == "f":
        b = a.astype(np.float64)
        print(name, a.dtype, a.shape, "%.6g %.6g %.6g %.6g" % (b.sum(), b.min(), b.max(), (b.ravel() * (np.arange(b.size) % 7)).sum()))
    else:
        print(name, a.dtype, a.shape, zlib.crc32(np.ascontiguousarray(a).tobytes()))

def near(name, a):  # it may be one step off here and there
    a = np.asarray(a)
    b = a.astype(np.float64)
    print(name, "nearly", a.dtype, a.shape, "%.6g %.6g" % (b.sum(), (b.ravel() * (np.arange(b.size) % 7)).sum()))

def attempt(name, f):
    try:
        r = f()
    except cv2.error as e:
        t = str(e)
        print(name, "cv2.error", t[t.index("error: ("):][:170].split(" in function")[0].strip())
        return None
    except Exception as e:
        print(name, type(e).__name__, str(e)[:100])
        return None
    return r

yy, xx = np.mgrid[0:90, 0:128]  # a picture with slopes, edges and grain (OpenCV reckons the last dots of rows that are no multiple of 32 in another way)
im = np.stack([(2 * xx + yy) % 256, (2 * yy + 40 * ((xx // 17 + yy // 13) % 3)) % 256, ((xx - 64) ** 2 + (yy - 40) ** 2) // 14 % 256], 2) + (xx * 7919 + yy * 104729 + xx * yy * 31)[:, :, None] % 23
im = np.clip(im, 0, 255).astype(np.uint8)
other = cv2.flip(im, 1)
grey = cv2.cvtColor(im, cv2.COLOR_BGR2GRAY)
f32 = im.astype(np.float32) / 255
g32 = grey.astype(np.float32) / 255
g16 = (grey.astype(np.int16) - 100) * 7
mask = np.zeros(grey.shape, np.uint8); mask[10:60, 15:90] = 255; mask[30:40, 40:50] = 0

b, g, r = cv2.split(im)
out("b", b); out("merged", cv2.merge([r, g, b])); out("merged2", cv2.merge((b, g, r, grey)))
for k in (-1, 0, 1):
    out("flip%d" % k, cv2.flip(im, k)); out("flipg%d" % k, cv2.flip(g16, k))
for k in range(3):
    out("rot%d" % k, cv2.rotate(im, k)); out("rotg%d" % k, cv2.rotate(g32, k))
out("tr", cv2.transpose(im)); out("trg", cv2.transpose(grey))
for k in (0, 1, 2, 3, 4):
    out("mb%d" % k, cv2.copyMakeBorder(im, 3, 5, 7, 2, k, value=(9, 99, 199))); out("mbg%d" % k, cv2.copyMakeBorder(g16, 3, 5, 7, 2, k, value=9))
out("hc", cv2.hconcat([im, other])); out("vc", cv2.vconcat([grey, grey[:20], grey]))
print(cv2.mean(im), cv2.mean(im, mask), cv2.mean(grey), cv2.mean(g16))
m, s = cv2.meanStdDev(im); print(m.shape, m.ravel().round(9), s.ravel().round(9)); m, s = cv2.meanStdDev(grey, mask=mask); print(m, s)
print(cv2.sumElems(im), cv2.sumElems(grey), cv2.countNonZero(mask), cv2.countNonZero(grey - 100))
print(cv2.minMaxLoc(grey), cv2.minMaxLoc(g16), cv2.minMaxLoc(grey, mask), cv2.minMaxLoc(g32))
out("eq", cv2.equalizeHist(grey)); out("eqd", cv2.equalizeHist((grey // 5 + 90).astype(np.uint8)))
for c in range(3):
    out("h%d" % c, cv2.calcHist([im], [c], None, [256], [0, 256]).ravel()); out("hm%d" % c, cv2.calcHist([im], [c], mask, [37], [10, 200]).ravel())
hsv = cv2.cvtColor(im, cv2.COLOR_BGR2HSV)
h1 = cv2.calcHist([hsv], [0, 1], None, [30, 32], [0, 180, 0, 256]); h2 = cv2.calcHist([hsv], [0, 1], mask, [30, 32], [0, 180, 0, 256])
out("h2d", h1); out("h2dm", h2)
for k in range(6):
    print("%.9g" % cv2.compareHist(h1, h2, k))
for k in range(4):
    out("red%d" % k, cv2.reduce(grey, 0, k, dtype=cv2.CV_32S if k < 2 else -1)); out("redr%d" % k, cv2.reduce(grey, 1, k, dtype=cv2.CV_32F if k < 2 else -1))
for k in range(6):
    out("cmp%d" % k, cv2.compare(grey, cv2.flip(grey, 1), k)); out("cmpk%d" % k, cv2.compare(grey, 100, k)); out("cmpf%d" % k, cv2.compare(g32, 0.5, k))
x = cv2.Sobel(g32, cv2.CV_32F, 1, 0); y = cv2.Sobel(g32, cv2.CV_32F, 0, 1)
out("mag", cv2.magnitude(x, y)); m, a = cv2.cartToPolar(x + 0.003, y + 0.002); out("cpm", m); out("cpa", a); m, a = cv2.cartToPolar(x + 0.003, y + 0.002, angleInDegrees=True); out("cpad", a)
a = np.zeros((40, 50, 3), np.uint8); b = cv2.add(im[:40, :50], a, dst=a); print(b is a, a.sum())
attempt("add", lambda: cv2.add(im, grey)); attempt("add2", lambda: cv2.add(im, im[:10]))
attempt("cvt", lambda: cv2.cvtColor(None, 6)); attempt("rot", lambda: cv2.rotate(im, 7)); attempt("eq", lambda: cv2.equalizeHist(im))
attempt("merge", lambda: cv2.merge([grey, grey[:5]])); attempt("nz", lambda: cv2.countNonZero(im)); attempt("thr", lambda: cv2.threshold(im, 0, 255, 8)[0]); attempt("hc", lambda: cv2.hconcat([im, im[:4]]))
attempt("show", lambda: cv2.imshow("a", None)); attempt("write", lambda: cv2.imwrite("a.abc", im)); print(cv2.imread("nothing.png"))
for e in (".jpg", ".png", ".bmp", ".ppm"):
    ok, data = cv2.imencode(e, im); print(ok, data.dtype, data.ndim); back = cv2.imdecode(data, cv2.IMREAD_COLOR); out("enc" + e[1:], back); out("encg" + e[1:], cv2.imdecode(data, cv2.IMREAD_GRAYSCALE))
    cv2.imwrite("file" + e, im); out("fr" + e[1:], cv2.imread("file" + e)); out("fu" + e[1:], cv2.imread("file" + e, cv2.IMREAD_UNCHANGED))
    print(cv2.imwrite("grey" + e, grey))
    if e != ".ppm": out("gr" + e[1:], cv2.imread("grey" + e)); out("gu" + e[1:], cv2.imread("grey" + e, -1)); out("gg" + e[1:], cv2.imread("grey" + e, 0))
cv2.imwrite("q30.jpg", im, [cv2.IMWRITE_JPEG_QUALITY, 30]); out("q30", cv2.imread("q30.jpg"))
for k in (2, 4, 7, 11):
    out("map%d" % k, cv2.applyColorMap(grey, k))
for k in (0, 1, 3, 5, 6, 8, 10):
    out("map%d" % k, cv2.applyColorMap(grey, k))
