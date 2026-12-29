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

for n in ("BGR2RGB", "BGR2GRAY", "RGB2GRAY", "BGR2HSV", "RGB2HSV", "BGR2HSV_FULL", "RGB2HSV_FULL", "BGR2HLS", "RGB2HLS", "BGR2YCrCb", "RGB2YCrCb", "BGR2YUV", "RGB2YUV", "BGR2LAB", "RGB2LAB", "BGR2BGRA", "BGR2RGBA"):
    c = getattr(cv2, "COLOR_" + n)
    (near if "HLS" in n else out)("c_" + n, cv2.cvtColor(im, c))
    if "_FULL" not in n and "LAB" not in n:  # (it reckons those by a table)
        out("cf_" + n, cv2.cvtColor(f32, c))
for n, a in (("HSV", "HSV"), ("YCrCb", "YCrCb"), ("YUV", "YUV"), ("HLS", "HLS"), ("LAB", "LAB")):
    t = cv2.cvtColor(im, getattr(cv2, "COLOR_BGR2" + n)); tf = cv2.cvtColor(f32, getattr(cv2, "COLOR_BGR2" + n))
    for w in ("BGR", "RGB"):
        (near if n == "HSV" else out)("b_" + n + w, cv2.cvtColor(t, getattr(cv2, "COLOR_%s2%s" % (n, w))))
        n == "LAB" or out("bf_" + n + w, cv2.cvtColor(tf, getattr(cv2, "COLOR_%s2%s" % (n, w))))
out("g_bgr", cv2.cvtColor(grey, cv2.COLOR_GRAY2BGR)); out("g_bgra", cv2.cvtColor(grey, cv2.COLOR_GRAY2BGRA))
rgba = cv2.cvtColor(im, cv2.COLOR_BGR2BGRA)
out("a_g", cv2.cvtColor(rgba, cv2.COLOR_BGRA2GRAY)); out("a_b", cv2.cvtColor(rgba, cv2.COLOR_BGRA2BGR)); out("a_r", cv2.cvtColor(rgba, cv2.COLOR_BGRA2RGBA))
yuv = np.arange(48 * 48, dtype=np.int64).reshape(48, 48) * 37 % 251
yuv = yuv.astype(np.uint8)
for n in ("YUV2RGB_I420", "YUV2BGR_I420", "YUV2GRAY_I420"):
    out("y_" + n, cv2.cvtColor(yuv, getattr(cv2, "COLOR_" + n)))
for n in range(5):
    r, t = cv2.threshold(grey, 120, 200, n); print(r); out("t%d" % n, t)
    r, t = cv2.threshold(grey, 120.7, 200.6, n); print(r); out("tr%d" % n, t)
    r, t = cv2.threshold(g32, 0.4, 0.75, n); print(r); out("tf%d" % n, t)
    r, t = cv2.threshold(g16, 33, 500, n); print(r); out("ts%d" % n, t)
    for k in (8, 16):
        r, t = cv2.threshold(grey, 0, 255, n | k); print(r); out("t%d_%d" % (n, k), t)
out("rc", cv2.threshold(im, 100, 255, 0)[1])
out("in1", cv2.inRange(im, (30, 40, 50), (200, 210, 220))); out("in2", cv2.inRange(im, np.array([30, 40, 50]), np.array([200, 210, 220])))
out("in3", cv2.inRange(grey, 80, 160)); out("in4", cv2.inRange(g32, 0.3, 0.6)); out("in5", cv2.inRange(cv2.cvtColor(im, 40), (0, 50, 50), (20, 255, 255)))
table = np.array([(i / 255) ** 0.45 * 255 for i in range(256)]).astype(np.uint8)
out("lut", cv2.LUT(im, table)); out("lutg", cv2.LUT(grey, table))
for n in ("add", "subtract", "absdiff", "multiply", "divide", "bitwise_and", "bitwise_or", "bitwise_xor", "min", "max"):
    f = getattr(cv2, n)
    out("o_" + n, f(im, other)); out("og_" + n, f(grey, cv2.flip(grey, 0)))
    if n not in ("absdiff", "multiply", "divide", "min", "max"):
        out("om_" + n, f(im, other, mask=mask))
    if not n.startswith("bit"):
        out("of_" + n, f(f32, f32[::-1].copy())); out("os_" + n, f(g16, cv2.flip(g16, 1)))
for n in ("add", "subtract", "absdiff", "multiply", "divide"):
    f = getattr(cv2, n)
    out("k_" + n, f(grey, 50)); out("kf_" + n, f(grey, 1.7)); out("kt_" + n, f(im, (10, 20, 30, 0)))
    out("kb_" + n, f(50, grey))
out("scaled", cv2.multiply(im, other, scale=1 / 255)); out("scaled2", cv2.divide(im, other, scale=100)); out("scaled3", cv2.divide(255, grey))
out("not", cv2.bitwise_not(im)); out("notm", cv2.bitwise_not(im, mask=mask))
out("w1", cv2.addWeighted(im, 0.7, other, 0.3, 0)); out("w2", cv2.addWeighted(im, 1.5, other, -0.5, 13.4)); out("w3", cv2.addWeighted(f32, 0.7, f32[::-1].copy(), 0.3, 0.1)); out("w4", cv2.addWeighted(g16, 0.7, g16, 0.61, 3))
out("csa", cv2.convertScaleAbs(g16)); out("csa2", cv2.convertScaleAbs(im, alpha=1.5, beta=-60)); out("csa3", cv2.convertScaleAbs(g32, alpha=300, beta=-60))
for n in (cv2.NORM_INF, cv2.NORM_L1, cv2.NORM_L2, cv2.NORM_L2SQR):
    print(cv2.norm(im, n), cv2.norm(im, other, n), cv2.norm(grey, n, mask), cv2.norm(g16, n), round(cv2.norm(g32, n), 4))
print(cv2.norm(im), cv2.norm(im, other))
out("n1", cv2.normalize(grey, None, 0, 255, cv2.NORM_MINMAX)); out("n2", cv2.normalize(g16, None, 0, 255, cv2.NORM_MINMAX, cv2.CV_8U)); out("n3", cv2.normalize(g32, None, 1, 0, cv2.NORM_L2)); out("n4", cv2.normalize(grey, None, 0, 1, cv2.NORM_MINMAX, cv2.CV_32F)); out("n5", cv2.normalize(g32, None, 1, 0, cv2.NORM_L1)); out("n6", cv2.normalize(g32, None, 1, 0, cv2.NORM_INF))
