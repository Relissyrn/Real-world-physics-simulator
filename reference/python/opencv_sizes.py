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

h, w = grey.shape
for i in (0, 1, 2, 3, 4):
    for n, s in (("a", (57, 43)), ("b", (301, 199)), ("c", (w // 2, h // 2)), ("d", (w * 2, h * 2)), ("e", (200, 31)), ("f", (w, h // 3))):
        how = near if i == 2 else out
        how("r%d%s" % (i, n), cv2.resize(im, s, interpolation=i)); how("rg%d%s" % (i, n), cv2.resize(grey, s, interpolation=i))
        out("rf%d%s" % (i, n), cv2.resize(g32, s, interpolation=i)); near("rs%d%s" % (i, n), cv2.resize(g16, s, interpolation=i))
    how("rx%d" % i, cv2.resize(im, None, fx=0.37, fy=0.61, interpolation=i)); how("ry%d" % i, cv2.resize(im, (0, 0), fx=2.3, fy=1.9, interpolation=i))
M = cv2.getRotationMatrix2D((w / 2, h / 2), 33, 1.2); print(M.round(12).tolist())
M2 = np.float32([[1, 0, 25.5], [0, 1, -13.25]])
A = cv2.getAffineTransform(np.float32([[0, 0], [100, 0], [0, 80]]), np.float32([[10, 12], [90, 20], [15, 95]])); print(A.round(12).tolist())
P = cv2.getPerspectiveTransform(np.float32([[0, 0], [100, 0], [100, 80], [0, 80]]), np.float32([[10, 12], [90, 20], [105, 75], [5, 95]])); print(P.round(10).tolist())
print(cv2.invertAffineTransform(M).round(12).tolist())
for n, m in (("M", M), ("M2", M2), ("A", A)):
    for i in (1, 2, 4):
        how = out if i == 1 else near
        how("wa%s%d" % (n, i), cv2.warpAffine(im, m, (w, h), flags=i)); how("wag%s%d" % (n, i), cv2.warpAffine(grey, m, (w + 20, h - 10), flags=i, borderMode=cv2.BORDER_REPLICATE)); how("waf%s%d" % (n, i), cv2.warpAffine(g32, m, (w, h), flags=i | cv2.WARP_INVERSE_MAP, borderValue=0.5))
for i in (1, 2, 4):
    how = out if i == 1 else near
    near("wp%d" % i, cv2.warpPerspective(im, P, (w, h), flags=i)); how("wpg%d" % i, cv2.warpPerspective(grey, P, (w, h), flags=i | cv2.WARP_INVERSE_MAP, borderMode=cv2.BORDER_REFLECT, borderValue=7)); how("wpf%d" % i, cv2.warpPerspective(g32, P, (w, h), flags=i))
yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
mx = xx + 5 * np.sin(yy / 9); my = yy + 4 * np.cos(xx / 7)
mx = mx.astype(np.float32); my = my.astype(np.float32)
for i in (1, 2, 4):
    how = out if i == 1 else near
    how("rm%d" % i, cv2.remap(im, mx, my, i)); how("rmg%d" % i, cv2.remap(grey, mx, my, i, borderMode=cv2.BORDER_REFLECT_101))
pts = np.float32([[[1, 2]], [[50, 60]], [[99, 3]]])
print(cv2.perspectiveTransform(pts, P).round(4).tolist(), cv2.transform(pts, M).round(4).tolist())
near("tf", cv2.transform(im, np.float32([[0.27, 0.53, 0.13], [0.35, 0.69, 0.17], [0.39, 0.77, 0.19]])))
attempt("rs", lambda: cv2.resize(im, (0, 0))); attempt("rs2", lambda: cv2.resize(None, (5, 5))); attempt("wa", lambda: cv2.warpAffine(im, P, (5, 5)))
