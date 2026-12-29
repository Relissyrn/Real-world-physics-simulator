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

for k in (1, 2, 3, 4, 5, 7, 15, 31):
    out("bl%d" % k, cv2.blur(im, (k, k))); out("blg%d" % k, cv2.blur(grey, (k, 3))); out("blf%d" % k, cv2.blur(g32, (k, k))); out("bls%d" % k, cv2.blur(g16, (k, k)))
out("bx", cv2.boxFilter(im, -1, (5, 5), normalize=False)); out("bx2", cv2.boxFilter(grey, cv2.CV_32F, (3, 5), normalize=False)); out("bx3", cv2.boxFilter(im, -1, (3, 3), borderType=cv2.BORDER_CONSTANT))
for k in (1, 3, 5, 7, 9, 15, 31):
    out("ga%d" % k, cv2.GaussianBlur(im, (k, k), 0)); out("gag%d" % k, cv2.GaussianBlur(grey, (k, 3), 0)); out("gaf%d" % k, cv2.GaussianBlur(g32, (k, k), 0)); near("gas%d" % k, cv2.GaussianBlur(g16, (k, k), 0))
for s in (0.5, 0.8, 1, 1.4, 2, 5):
    out("gs%s" % s, cv2.GaussianBlur(im, (0, 0), s)); out("gsf%s" % s, cv2.GaussianBlur(g32, (0, 0), s)); out("gsk%s" % s, cv2.GaussianBlur(grey, (5, 9), s, sigmaY=s / 2, borderType=cv2.BORDER_REPLICATE))
    out("gk%s" % s, cv2.getGaussianKernel(9, s)); out("gk0%s" % s, cv2.getGaussianKernel(2 * int(s * 3) + 1, 0, cv2.CV_32F))
for k in (3, 5, 7, 9, 15):
    out("me%d" % k, cv2.medianBlur(im, k)); out("meg%d" % k, cv2.medianBlur(grey, k))
out("mef", cv2.medianBlur(g32, 3)); out("mef5", cv2.medianBlur(g32, 5)); out("mes", cv2.medianBlur(g16, 3))
near("bi", cv2.bilateralFilter(im, 9, 75, 75)); out("bif", cv2.bilateralFilter(g32, 5, 0.3, 10)); near("bi0", cv2.bilateralFilter(im, 0, 30, 3))
k3 = np.array([[0, -1, 0], [-1, 5, -1], [0, -1, 0]]); k5 = np.arange(25, dtype=np.float32).reshape(5, 5) / 300; k13 = np.ones((13, 13), np.float32) / 169
for n, k in (("3", k3), ("5", k5), ("13", k13), ("32", np.float32([[1, 2, 0.5], [0.1, -3, 0.2]]))):
    near("fi" + n, cv2.filter2D(im, -1, k)); out("fig" + n, cv2.filter2D(grey, cv2.CV_32F, k)); out("fif" + n, cv2.filter2D(g32, -1, k)); near("fis" + n, cv2.filter2D(grey, cv2.CV_16S, k, delta=3, borderType=cv2.BORDER_REFLECT))
out("fia", cv2.filter2D(im, -1, k3, anchor=(0, 0)))
near("sep", cv2.sepFilter2D(im, -1, np.float32([1, 2, 1]) / 4, np.float32([1, 4, 6, 4, 1]) / 16)); out("sep2", cv2.sepFilter2D(grey, cv2.CV_32F, np.float32([1, 0, -1]), np.float32([1, 2, 1])))
for k in (1, 3, 5, 7):
    for d, t in (("s", cv2.CV_16S), ("f", cv2.CV_32F), ("d", cv2.CV_64F)):
        out("so%s%d" % (d, k), cv2.Sobel(grey, t, 1, 0, ksize=k)); out("sy%s%d" % (d, k), cv2.Sobel(grey, t, 0, 1, ksize=k)); out("la%s%d" % (d, k), cv2.Laplacian(grey, t, ksize=k))
    if k > 1:
        out("sxy%d" % k, cv2.Sobel(grey, cv2.CV_32F, 1, 1, ksize=k)); out("s2%d" % k, cv2.Sobel(grey, cv2.CV_32F, 2, 0, ksize=k))
    out("s8%d" % k, cv2.Sobel(im, -1, 1, 0, ksize=k)); out("l8%d" % k, cv2.Laplacian(im, -1, ksize=k))
    out("sf%d" % k, cv2.Sobel(g32, -1, 1, 0, ksize=k, scale=0.5, delta=0.1))
out("sc", cv2.Scharr(grey, cv2.CV_16S, 1, 0)); out("scf", cv2.Scharr(grey, cv2.CV_32F, 0, 1)); out("scs", cv2.Sobel(grey, cv2.CV_16S, 1, 0, ksize=-1))
for a, b in ((50, 150), (100, 200), (30, 60), (200, 100)):
    out("ca%d" % a, cv2.Canny(grey, a, b)); out("cc%d" % a, cv2.Canny(im, a, b)); out("cl%d" % a, cv2.Canny(grey, a, b, L2gradient=True)); out("c5%d" % a, cv2.Canny(grey, a * 10, b * 10, apertureSize=5)); out("c7%d" % a, cv2.Canny(grey, a * 100, b * 100, apertureSize=7, L2gradient=True))
out("cad", cv2.Canny(cv2.Sobel(grey, cv2.CV_16S, 1, 0), cv2.Sobel(grey, cv2.CV_16S, 0, 1), 50, 150))
attempt("ga", lambda: cv2.GaussianBlur(im, (4, 4), 0)); attempt("me", lambda: cv2.medianBlur(im, 4)); attempt("so", lambda: cv2.Sobel(grey, 5, 1, 0, ksize=4)); attempt("bl", lambda: cv2.blur(im, (0, 3)))
