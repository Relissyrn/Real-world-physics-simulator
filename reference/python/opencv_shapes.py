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

binary = cv2.threshold(grey, 110, 255, 0)[1]
for n in (0, 1, 2):
    for k in ((3, 3), (5, 5), (7, 3), (1, 9), (4, 4), (15, 15), (2, 5)):
        e = cv2.getStructuringElement(n, k); out("el%d_%d_%d" % ((n,) + k), e)
        out("er%d_%d_%d" % ((n,) + k), cv2.erode(im, e)); out("di%d_%d_%d" % ((n,) + k), cv2.dilate(grey, e)); out("db%d_%d_%d" % ((n,) + k), cv2.dilate(binary, e, iterations=3))
for o in range(7):
    out("mo%d" % o, cv2.morphologyEx(im, o, np.ones((5, 5), np.uint8))); out("mi%d" % o, cv2.morphologyEx(binary, o, cv2.getStructuringElement(2, (5, 5)), iterations=2)); out("mf%d" % o, cv2.morphologyEx(g32, o, np.ones((3, 3), np.uint8))); out("ms%d" % o, cv2.morphologyEx(g16, o, np.ones((3, 3), np.uint8)))
out("ern", cv2.erode(grey, None)); out("ern2", cv2.dilate(grey, None, iterations=4)); out("era", cv2.erode(grey, np.ones((3, 3), np.uint8), anchor=(0, 0), borderType=cv2.BORDER_REPLICATE))
odd = np.array([[1, 0, 0], [0, 1, 1], [0, 0, 1]], np.uint8); out("odd", cv2.dilate(grey, odd)); out("odd2", cv2.erode(grey, odd, iterations=2))
for m in (0, 1):
    for t in (0, 1):
        for b in (3, 11, 25):
            out("ad%d%d%d" % (m, t, b), cv2.adaptiveThreshold(grey, 255, m, t, b, 2)); out("adc%d%d%d" % (m, t, b), cv2.adaptiveThreshold(grey, 200, m, t, b, -3.6))
p = im
for k in range(4):
    p = cv2.pyrDown(p); out("pd%d" % k, p)
out("pu", cv2.pyrUp(p)); out("pu2", cv2.pyrUp(im)); out("pdg", cv2.pyrDown(grey)); out("pdf", cv2.pyrDown(g32)); out("puf", cv2.pyrUp(g32)); out("pds", cv2.pyrDown(g16)); out("pug", cv2.pyrUp(grey))
out("in", cv2.integral(grey)); out("inc", cv2.integral(im)); out("inf", cv2.integral(g32))
for d in (1, 2, 3):
    for k in (3, 5, 0):
        out("dt%d%d" % (d, k), cv2.distanceTransform(binary, d, k))
one = np.full((41, 61), 255, np.uint8); one[20, 30] = 0; out("dto", cv2.distanceTransform(one, 2, 5)); out("dto3", cv2.distanceTransform(one, 2, 3)); out("dtop", cv2.distanceTransform(one, 2, 0))
attempt("dt", lambda: cv2.distanceTransform(im, 2, 5)); attempt("ad", lambda: cv2.adaptiveThreshold(grey, 255, 0, 0, 4, 2)); attempt("mo", lambda: cv2.morphologyEx(im, 9, np.ones((5, 5), np.uint8)))
# what moves
s = cv2.createBackgroundSubtractorMOG2(history=20, varThreshold=16, detectShadows=True); s1 = cv2.createBackgroundSubtractorMOG2(detectShadows=False)
for k in range(12):
    p = im.copy(); p = cv2.add(p, (k % 3, 0, k % 2, 0)); p[20:40, 5 + 8 * k:25 + 8 * k] = (30, 200, 90); p[60:70, 10:60] = (p[60:70, 10:60] * 0.7).astype(np.uint8)
    out("mv%d" % k, s.apply(p)); out("mg%d" % k, s1.apply(cv2.cvtColor(p, 6))); out("ml%d" % k, s1.apply(cv2.cvtColor(p, 6), learningRate=0.05) if k == 5 else np.zeros(1))
out("back", s.getBackgroundImage())
acc = np.zeros(grey.shape, np.float32)
for k in range(5):
    cv2.accumulateWeighted(cv2.flip(grey, k % 3 - 1), acc, 0.3)
out("acc", acc)
