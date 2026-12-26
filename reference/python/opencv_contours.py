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
shapes = np.zeros((160, 220), np.uint8)
cv2.rectangle(shapes, (10, 10), (60, 50), 255, -1); cv2.rectangle(shapes, (20, 20), (40, 40), 0, -1); cv2.rectangle(shapes, (26, 26), (32, 34), 255, -1); cv2.circle(shapes, (110, 40), 25, 255, -1); cv2.circle(shapes, (112, 44), 9, 0, -1)
cv2.fillPoly(shapes, [np.array([[20, 80], [90, 70], [70, 140], [45, 100], [15, 150]])], 255); cv2.ellipse(shapes, (160, 100), (40, 15), 30, 0, 360, 255, -1); cv2.line(shapes, (100, 150), (210, 140), 255, 3); shapes[5, 200] = 255; shapes[0, 100:120] = 255; shapes[60:70, 219] = 255
noise = (cv2.GaussianBlur(rng.integers(0, 256, (90, 130)).astype(np.uint8), (5, 5), 0) > 130).astype(np.uint8) * 255
for nm, b in (("b", binary), ("s", shapes), ("n", noise)):
    out("in_" + nm, b)
    for mode in range(4):
        for how in (1, 2):
            c, h = cv2.findContours(b, mode, how)
            print(nm, mode, how, len(c), type(c).__name__, None if h is None else (h.shape, h.dtype), c[0].dtype, c[0].shape)
            out("ct_%s%d%d_i32" % (nm, mode, how), np.concatenate([k.reshape(-1, 2) for k in c])); out("cl_%s%d%d" % (nm, mode, how), np.array([len(k) for k in c], np.int32)); out("ch_%s%d%d" % (nm, mode, how), h)
print(cv2.findContours(np.zeros((5, 5), np.uint8), 0, 2))
c, h = cv2.findContours(shapes, cv2.RETR_LIST, cv2.CHAIN_APPROX_NONE)
c2, h = cv2.findContours(noise, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)
def r(x, n=3):
    if isinstance(x, (tuple, list)): return [r(k, n) for k in x]
    if isinstance(x, np.ndarray): return np.round(x.astype(float), n).tolist()
    return round(float(x), n) if isinstance(x, (float, np.floating)) else x
for k in list(c)[::2] + sorted(c2, key=len)[-5:]:
    print("area", cv2.contourArea(k), cv2.contourArea(k, True), r(cv2.arcLength(k, True)), r(cv2.arcLength(k, False)), cv2.boundingRect(k), cv2.isContourConvex(k))
    print("circle", r(cv2.minEnclosingCircle(k), 2)); h1 = cv2.convexHull(k); h2 = cv2.convexHull(k, returnPoints=False); h3 = cv2.convexHull(k, clockwise=True); out("hull", h1); out("hull numbers", h2); out("hull the other way", h3)
    m = cv2.moments(k); print("moments", {a: float("%.6g" % b) for a, b in m.items()}); print("hu", ["%.5g" % x for x in cv2.HuMoments(m).ravel()])
    if len(k) > 3:
        try: d = cv2.convexityDefects(k, h2); print("defects", d is None); d is None or out("defects", d.reshape(-1, 4))
        except cv2.error as e: print("defects error")
    (x, y), (a, b), turned = cv2.minAreaRect(k); print("rect", r((x, y, a * b, max(a, b)), 2))
    if len(k) >= 5 and cv2.contourArea(k) > 5: print("ellipse", r(cv2.fitEllipse(k), 1))
    print("line", r(cv2.fitLine(k, cv2.DIST_L2, 0, 0.01, 0.01).ravel(), 3))
    for e in (0.5, 1, 2, 5): out("approx %s" % e, cv2.approxPolyDP(k, e, True))
    print("inside", [cv2.pointPolygonTest(k, (x, y), False) for x, y in ((30, 30), (110, 40), (60, 100), (12.5, 11.5))], [r(cv2.pointPolygonTest(k, (x, y), True)) for x, y in ((30, 30), (110, 40), (60, 100), (12.5, 11.5))])
m = cv2.moments(shapes); print({a: float("%.9g" % b) for a, b in m.items()}); m = cv2.moments(binary, True); print({a: float("%.9g" % b) for a, b in m.items()})
for i in (1, 2, 3): print("match", ["%.6f" % cv2.matchShapes(c[0], k, i, 0) for k in c[1:6]])
pf = np.array([[1.5, 2.5], [10.25, 3], [8, 12.5], [2, 9]], np.float32); print("float", cv2.contourArea(pf), r(cv2.arcLength(pf, True)), cv2.boundingRect(pf), r(cv2.minAreaRect(pf)[0], 2), r(cv2.convexHull(pf)), r(cv2.minEnclosingCircle(pf), 2))
