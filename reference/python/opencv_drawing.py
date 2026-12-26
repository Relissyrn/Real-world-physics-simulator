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

def page(): return np.full((130, 170, 3), 40, np.uint8)
rng = np.random.default_rng(9)
ends = [((10, 10), (150, 90)), ((150, 100), (12, 20)), ((20, 100), (25, 5)), ((-30, 50), (200, 70)), ((80, 60), (80, 60)), ((5, 5), (5, 120)), ((5, 5), (160, 5)), ((300, 300), (400, 10)), ((100, -20), (60, 200))]
for t in (1, 2, 3, 5, 8, 15):
    for k in (4, 8, 16):
        a = page()
        for i, (p, q) in enumerate(ends[:3] + ends[4:7] if t > 1 else ends): cv2.line(a, p, q, (20 * i, 255 - 20 * i, 100 + i), t, k)
        out("ln%d_%d" % (t, k), a)
a = page(); cv2.line(a, (81, 90), (1000, 700), (9, 9, 200), 3, 16, 3); cv2.line(a, (400, 90), (700, 1000), (9, 200, 20), 2, 8, 3); out("shift", a)
for t in (1, 3, -1):
    a = page(); cv2.rectangle(a, (10, 12), (60, 50), (255, 9, 9), t); cv2.rectangle(a, (150, 100), (90, 70), (9, 255, 9), t); cv2.rectangle(a, (10, 60, 40, 60), (9, 9, 255), t); cv2.rectangle(a, (100, 10), (140, 40), (200, 200, 9), t, 16); out("re%d" % t, a)
    for k in (16,) if t == 1 else (8, 16, 4):  # (thin ones: OpenCV 5 draws them in another way than 4)
        a = page()
        for i, (x, y, r) in enumerate(((30, 30, 20), (90, 60, 41), (150, 110, 30), (10, 120, 1), (120, 20, 0), (60, 100, 7), (165, 5, 60))): cv2.circle(a, (x, y), r, (30 * i, 255 - 30 * i, 90), t, k)
        out("ci%d_%d" % (t, k), a)
        a = page()
        for i, (c, ax, an, s, e) in enumerate((((40, 40), (30, 12), 0, 0, 360), ((100, 60), (50, 20), 33, 0, 360), ((60, 90), (25, 25), 0, 30, 200), ((130, 100), (30, 18), -40, 300, 90), ((90, 20), (12, 40), 90, 0, 45))): cv2.ellipse(a, c, ax, an, s, e, (30 * i, 255 - 30 * i, 90), t, k)
        out("el%d_%d" % (t, k), a)
a = page(); cv2.ellipse(a, ((80.5, 60.25), (100.5, 40.75), 25.0), (9, 200, 90), 2); cv2.ellipse(a, ((80.5, 60.25), (60, 30), 100.0), (200, 20, 90), -1); out("box", a)
poly = [np.array([[20, 20], [100, 10], [150, 70], [60, 60], [90, 120], [15, 100]]), np.array([[40, 40], [60, 45], [45, 80]])]
for t in (1, 4):
    for k in (8, 16):
        a = page(); cv2.polylines(a, poly, True, (9, 200, 255), t, k); cv2.polylines(a, [poly[0].reshape(-1, 1, 2) + 7], False, (200, 20, 25), t, k); out("pl%d_%d" % (t, k), a)
for k in (8, 16, 4):
    a = page(); cv2.fillPoly(a, poly, (9, 200, 255), k); out("fp%d" % k, a); a = page(); cv2.fillPoly(a, [poly[1]], (9, 100, 255), k, 0, (50, 20)); cv2.fillConvexPoly(a, poly[1], (90, 200, 25), k); cv2.fillConvexPoly(a, np.array([[-20, 100], [80, 60], [200, 90], [100, 200]]), (90, 20, 250), k); out("fc%d" % k, a)
for i in range(6):
    a = page(); pts = rng.integers(-20, 190, (7, 2)); cv2.fillPoly(a, [pts], (9, 200, 255)); out("rp%d" % i, a); a = page(); cv2.fillPoly(a, [pts], (9, 200, 255), 16); out("ra%d" % i, a); h = cv2.convexHull(pts.astype(np.int32)); a = page(); cv2.fillConvexPoly(a, h, (9, 200, 255), 16); out("rh%d" % i, a)
binary = cv2.threshold(grey, 110, 255, 0)[1]; c, h = cv2.findContours(binary, cv2.RETR_TREE, 2)
for t in (1, 2, -1):
    a = im.copy(); cv2.drawContours(a, c, -1, (0, 255, 0), t); out("dc%d" % t, a); a = im.copy(); cv2.drawContours(a, c, 3, (0, 255, 0), t, 8); cv2.drawContours(a, [max(c, key=cv2.contourArea)], 0, (0, 0, 255), t, 16); near("dd%d" % t, a)
    a = im.copy(); cv2.drawContours(a, c, 0, (255, 0, 0), t, 8, h, 1); out("de%d" % t, a); a = im.copy(); cv2.drawContours(a, c, -1, (255, 0, 0), t, 8, h, 0); out("df%d" % t, a)
a = page()
for k in range(7): cv2.drawMarker(a, (20 + 20 * k, 30 + 9 * k), (255, 255, 9), k, 18, 1); cv2.drawMarker(a, (20 + 20 * k, 70), (25, 255, 9), k, 13, 2, 16)
near("mk", a); a = page(); cv2.arrowedLine(a, (10, 10), (120, 80), (255, 9, 9), 2); cv2.arrowedLine(a, (150, 100), (60, 110), (9, 9, 255), 1, 16, 0, 0.3); out("ar", a)
g = np.zeros((60, 80), np.float32); cv2.circle(g, (30, 30), 12, 0.75, -1); cv2.line(g, (0, 0), (79, 59), 2.5, 3); out("fl", g); g = np.zeros((60, 80), np.int16); cv2.circle(g, (30, 30), 12, -300, 2); out("sh", g)
a = page(); r = cv2.rectangle(a, (1, 2), (3, 4), (1, 2, 3)); print(r is a); b = np.zeros((40, 50, 3), np.uint8); v = b[5:30, 10:45]; cv2.circle(v, (10, 10), 8, (1, 2, 3), -1); out("view", b)
attempt("c1", lambda: cv2.circle(a, (1.5, 2), 3, 255)); attempt("c2", lambda: cv2.circle(a, (1, 2), 3.5, 255)); attempt("c3", lambda: cv2.circle(a, (1, 2), -3, 255)); attempt("l1", lambda: cv2.line(a, (1, 2), (3,), 255)); attempt("l2", lambda: cv2.line(a, (1, 2), (3, 4), 255, 0)); attempt("r1", lambda: cv2.rectangle(a, (1, 2), (3, 4))); attempt("p1", lambda: cv2.polylines(a, [np.array([[1.5, 2], [3, 4]])], True, 255))
cv2.circle(a, (int(np.int64(50)), np.int64(20)), np.int32(5), (0, 0, 255), -1); cv2.circle(a, tuple(np.array([90, 20])), 5, (0, 0, 255), -1); cv2.circle(a, np.array([120, 20]), 5, (0.0, 0, 255.0), -1); out("np", a)
