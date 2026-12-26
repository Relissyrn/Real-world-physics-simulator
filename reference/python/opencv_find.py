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

rng = np.random.default_rng(5)
binary = cv2.threshold(grey, 110, 255, 0)[1]
noise = (cv2.GaussianBlur(rng.integers(0, 256, (90, 130)).astype(np.uint8), (5, 5), 0) > 130).astype(np.uint8) * 255
for nm, b in (("b", binary), ("n", noise)):
    for k in (4, 8):
        n, l = cv2.connectedComponents(b, connectivity=k); print(n); out("cc%s%d" % (nm, k), l)
        n, l, s, m = cv2.connectedComponentsWithStats(b, connectivity=k); print(n, l.dtype, s.dtype, m.dtype); out("cs%s%d" % (nm, k), s); out("cm%s%d" % (nm, k), m); out("cw%s%d" % (nm, k), l)
p = cv2.findNonZero(binary); out("nz", p.reshape(-1, 2)); print(cv2.findNonZero(np.zeros((4, 4), np.uint8)))
for lo in (0, 4, 20):
    a = im.copy(); m = np.zeros((a.shape[0] + 2, a.shape[1] + 2), np.uint8); r = cv2.floodFill(a, m, (30, 40), (0, 0, 255), (lo,) * 3, (lo,) * 3); print(r[0], r[3]); out("ff%d" % lo, a); out("fm%d" % lo, m)
    a = grey.copy(); r = cv2.floodFill(a, None, (100, 60), 255, lo, lo, flags=8 | cv2.FLOODFILL_FIXED_RANGE); print(r[0], r[3]); out("fg%d" % lo, a)
page = np.full((240, 320), 255, np.uint8)
cv2.line(page, (20, 30), (300, 200), 0, 2); cv2.line(page, (40, 220), (280, 20), 0, 1); cv2.line(page, (10, 120), (310, 120), 0, 1); cv2.line(page, (160, 5), (160, 235), 0, 3); cv2.circle(page, (80, 170), 30, 0, 2); cv2.circle(page, (240, 70), 45, 0, 2); cv2.circle(page, (250, 180), 22, 0, -1)
edges = cv2.Canny(page, 50, 150); out("edges", edges)
for t in (60, 100, 150):
    l = cv2.HoughLines(edges, 1, np.pi / 180, t); print("lines", t, None if l is None else l.shape); out("hl%d" % t, l)
    l = cv2.HoughLinesP(edges, 1, np.pi / 180, t, minLineLength=40, maxLineGap=5); print("linesp", t, l is None); l is None or out("hp%d" % t, l.reshape(-1, 4))
print(cv2.HoughLines(np.zeros((9, 9), np.uint8), 1, 0.1, 5))
soft = cv2.GaussianBlur(page, (5, 5), 0)
for a in ((1, 40, 100, 30, 10, 60), (2, 30, 80, 25, 15, 50), (1, 20, 150, 40, 0, 0)):
    r = cv2.HoughCircles(soft, cv2.HOUGH_GRADIENT, a[0], a[1], param1=a[2], param2=a[3], minRadius=a[4], maxRadius=a[5]); print("circles", None if r is None else r.shape, None if r is None else r[0].round(1).tolist()[:8])
t = grey[30:52, 40:73]
for k in range(6):
    near("mt%d" % k, cv2.matchTemplate(grey, t, k)); near("mc%d" % k, cv2.matchTemplate(im, im[30:52, 40:73], k)); near("mf%d" % k, cv2.matchTemplate(g32, g32[30:52, 40:73].copy(), k))
    print("best", [x if isinstance(x, tuple) else round(x, 3) for x in cv2.minMaxLoc(cv2.matchTemplate(grey, t, k))])
big = grey[20:90, 30:120]
for k in range(6): near("mb%d" % k, cv2.matchTemplate(grey, big, k))
attempt("mt", lambda: cv2.matchTemplate(t, grey, 0)); attempt("hc", lambda: cv2.HoughCircles(im, 3, 1, 10)); attempt("hl", lambda: cv2.HoughLines(im, 1, 0.1, 5))
