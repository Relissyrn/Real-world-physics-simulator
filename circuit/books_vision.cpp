// =============================================================================
//  circuit/books_vision.cpp  -  the library cv2 (OpenCV)
// =============================================================================
//  Its constants, files, windows and networks. What works on whole pictures is in the
//  module _vision (vision_*.cpp); here is only what Python can do as fast.
// =============================================================================
#include "machine.hpp"

namespace ckt {

const std::vector<Book>& visionBooks() {
    static const std::vector<Book> kAll = {
        {"_cv_constants", Book::Pi, R"py(
COLOR_BGR2BGRA, COLOR_RGB2RGBA, COLOR_BGRA2BGR, COLOR_RGBA2RGB, COLOR_BGR2RGBA, COLOR_RGB2BGRA, COLOR_RGBA2BGR, COLOR_BGRA2RGB, COLOR_BGR2RGB = 0, 0, 1, 1, 2, 2, 3, 3, 4
COLOR_RGB2BGR, COLOR_BGRA2RGBA, COLOR_RGBA2BGRA, COLOR_BGR2GRAY, COLOR_RGB2GRAY, COLOR_GRAY2BGR, COLOR_GRAY2RGB, COLOR_GRAY2BGRA, COLOR_GRAY2RGBA = 4, 5, 5, 6, 7, 8, 8, 9, 9
COLOR_BGRA2GRAY, COLOR_RGBA2GRAY, COLOR_BGR2YCrCb, COLOR_BGR2YCR_CB, COLOR_RGB2YCrCb, COLOR_RGB2YCR_CB, COLOR_YCrCb2BGR, COLOR_YCR_CB2BGR = 10, 11, 36, 36, 37, 37, 38, 38
COLOR_YCrCb2RGB, COLOR_YCR_CB2RGB, COLOR_BGR2HSV, COLOR_RGB2HSV, COLOR_BGR2Lab, COLOR_BGR2LAB, COLOR_RGB2Lab, COLOR_RGB2LAB, COLOR_BGR2HLS = 39, 39, 40, 41, 44, 44, 45, 45, 52
COLOR_RGB2HLS, COLOR_HSV2BGR, COLOR_HSV2RGB, COLOR_Lab2BGR, COLOR_LAB2BGR, COLOR_Lab2RGB, COLOR_LAB2RGB, COLOR_HLS2BGR, COLOR_HLS2RGB = 53, 54, 55, 56, 56, 57, 57, 60, 61
COLOR_BGR2HSV_FULL, COLOR_RGB2HSV_FULL, COLOR_HSV2BGR_FULL, COLOR_HSV2RGB_FULL, COLOR_BGR2YUV, COLOR_RGB2YUV, COLOR_YUV2BGR, COLOR_YUV2RGB = 66, 67, 70, 71, 82, 83, 84, 85
COLOR_YUV2RGB_IYUV, COLOR_YUV2RGB_I420, COLOR_YUV2BGR_IYUV, COLOR_YUV2BGR_I420, COLOR_YUV2GRAY_420, COLOR_YUV2GRAY_I420 = 100, 100, 101, 101, 106, 106
THRESH_BINARY, THRESH_BINARY_INV, THRESH_TRUNC, THRESH_TOZERO, THRESH_TOZERO_INV, THRESH_MASK, THRESH_OTSU, THRESH_TRIANGLE = 0, 1, 2, 3, 4, 7, 8, 16
ADAPTIVE_THRESH_MEAN_C, ADAPTIVE_THRESH_GAUSSIAN_C = 0, 1
MORPH_ERODE, MORPH_DILATE, MORPH_OPEN, MORPH_CLOSE, MORPH_GRADIENT, MORPH_TOPHAT, MORPH_BLACKHAT, MORPH_RECT, MORPH_CROSS, MORPH_ELLIPSE = 0, 1, 2, 3, 4, 5, 6, 0, 1, 2
RETR_EXTERNAL, RETR_LIST, RETR_CCOMP, RETR_TREE, RETR_FLOODFILL = 0, 1, 2, 3, 4
CHAIN_APPROX_NONE, CHAIN_APPROX_SIMPLE, CHAIN_APPROX_TC89_L1, CHAIN_APPROX_TC89_KCOS = 1, 2, 3, 4
CONTOURS_MATCH_I1, CONTOURS_MATCH_I2, CONTOURS_MATCH_I3 = 1, 2, 3
FONT_HERSHEY_SIMPLEX, FONT_HERSHEY_PLAIN, FONT_HERSHEY_DUPLEX, FONT_HERSHEY_COMPLEX, FONT_HERSHEY_TRIPLEX, FONT_HERSHEY_COMPLEX_SMALL = 0, 1, 2, 3, 4, 5
FONT_HERSHEY_SCRIPT_SIMPLEX, FONT_HERSHEY_SCRIPT_COMPLEX, FONT_ITALIC = 6, 7, 16
LINE_4, LINE_8, LINE_AA = 4, 8, 16
MARKER_CROSS, MARKER_TILTED_CROSS, MARKER_STAR, MARKER_DIAMOND, MARKER_SQUARE, MARKER_TRIANGLE_UP, MARKER_TRIANGLE_DOWN = 0, 1, 2, 3, 4, 5, 6
INTER_NEAREST, INTER_LINEAR, INTER_CUBIC, INTER_AREA, INTER_LANCZOS4, INTER_LINEAR_EXACT, INTER_NEAREST_EXACT, INTER_MAX = 0, 1, 2, 3, 4, 5, 6, 7
WARP_FILL_OUTLIERS, WARP_INVERSE_MAP = 8, 16
BORDER_CONSTANT, BORDER_REPLICATE, BORDER_REFLECT, BORDER_WRAP, BORDER_REFLECT_101, BORDER_REFLECT101, BORDER_TRANSPARENT, BORDER_DEFAULT = 0, 1, 2, 3, 4, 4, 5, 4
BORDER_ISOLATED = 16
ROTATE_90_CLOCKWISE, ROTATE_180, ROTATE_90_COUNTERCLOCKWISE = 0, 1, 2
IMREAD_UNCHANGED, IMREAD_GRAYSCALE, IMREAD_COLOR, IMREAD_COLOR_BGR, IMREAD_COLOR_RGB, IMREAD_ANYDEPTH, IMREAD_ANYCOLOR, IMREAD_REDUCED_GRAYSCALE_2 = -1, 0, 1, 1, 256, 2, 4, 16
IMREAD_REDUCED_COLOR_2, IMREAD_REDUCED_GRAYSCALE_4, IMREAD_REDUCED_COLOR_4, IMREAD_REDUCED_GRAYSCALE_8, IMREAD_REDUCED_COLOR_8 = 17, 32, 33, 64, 65
IMREAD_IGNORE_ORIENTATION = 128
IMWRITE_JPEG_QUALITY, IMWRITE_JPEG_PROGRESSIVE, IMWRITE_JPEG_OPTIMIZE, IMWRITE_JPEG_SAMPLING_FACTOR, IMWRITE_JPEG_SAMPLING_FACTOR_420 = 1, 2, 3, 7, 2232593
IMWRITE_JPEG_SAMPLING_FACTOR_444, IMWRITE_PNG_COMPRESSION, IMWRITE_PNG_STRATEGY, IMWRITE_PXM_BINARY, IMWRITE_WEBP_QUALITY = 1118481, 16, 17, 32, 64
NORM_INF, NORM_L1, NORM_L2, NORM_L2SQR, NORM_HAMMING, NORM_HAMMING2, NORM_RELATIVE, NORM_MINMAX = 1, 2, 4, 5, 6, 7, 8, 32
TM_SQDIFF, TM_SQDIFF_NORMED, TM_CCORR, TM_CCORR_NORMED, TM_CCOEFF, TM_CCOEFF_NORMED = 0, 1, 2, 3, 4, 5
HOUGH_STANDARD, HOUGH_PROBABILISTIC, HOUGH_MULTI_SCALE, HOUGH_GRADIENT, HOUGH_GRADIENT_ALT = 0, 1, 2, 3, 4
HISTCMP_CORREL, HISTCMP_CHISQR, HISTCMP_INTERSECT, HISTCMP_BHATTACHARYYA, HISTCMP_HELLINGER, HISTCMP_CHISQR_ALT, HISTCMP_KL_DIV = 0, 1, 2, 3, 3, 4, 5
CC_STAT_LEFT, CC_STAT_TOP, CC_STAT_WIDTH, CC_STAT_HEIGHT, CC_STAT_AREA = 0, 1, 2, 3, 4
DIST_L1, DIST_L2, DIST_C, DIST_MASK_3, DIST_MASK_5, DIST_MASK_PRECISE = 1, 2, 3, 3, 5, 0
CMP_EQ, CMP_GT, CMP_GE, CMP_LT, CMP_LE, CMP_NE = 0, 1, 2, 3, 4, 5
REDUCE_SUM, REDUCE_AVG, REDUCE_MAX, REDUCE_MIN = 0, 1, 2, 3
FLOODFILL_FIXED_RANGE, FLOODFILL_MASK_ONLY = 65536, 131072
WINDOW_NORMAL, WINDOW_AUTOSIZE, WINDOW_OPENGL, WINDOW_FULLSCREEN, WINDOW_FREERATIO, WINDOW_KEEPRATIO, WINDOW_GUI_EXPANDED, WINDOW_GUI_NORMAL = 0, 1, 4096, 1, 256, 0, 0, 16
WND_PROP_FULLSCREEN, WND_PROP_AUTOSIZE, WND_PROP_ASPECT_RATIO, WND_PROP_OPENGL, WND_PROP_VISIBLE, WND_PROP_TOPMOST = 0, 1, 2, 3, 4, 5
EVENT_MOUSEMOVE, EVENT_LBUTTONDOWN, EVENT_RBUTTONDOWN, EVENT_MBUTTONDOWN, EVENT_LBUTTONUP, EVENT_RBUTTONUP, EVENT_MBUTTONUP, EVENT_LBUTTONDBLCLK = 0, 1, 2, 3, 4, 5, 6, 7
EVENT_RBUTTONDBLCLK, EVENT_MBUTTONDBLCLK, EVENT_MOUSEWHEEL, EVENT_MOUSEHWHEEL = 8, 9, 10, 11
EVENT_FLAG_LBUTTON, EVENT_FLAG_RBUTTON, EVENT_FLAG_MBUTTON, EVENT_FLAG_CTRLKEY, EVENT_FLAG_SHIFTKEY, EVENT_FLAG_ALTKEY = 1, 2, 4, 8, 16, 32
CAP_ANY, CAP_V4L, CAP_V4L2, CAP_GSTREAMER, CAP_FFMPEG, CAP_DSHOW = 0, 200, 200, 1800, 1900, 700
CAP_PROP_POS_MSEC, CAP_PROP_POS_FRAMES, CAP_PROP_FRAME_WIDTH, CAP_PROP_FRAME_HEIGHT, CAP_PROP_FPS, CAP_PROP_FOURCC, CAP_PROP_FRAME_COUNT = 0, 1, 3, 4, 5, 6, 7
CAP_PROP_BRIGHTNESS, CAP_PROP_CONTRAST, CAP_PROP_SATURATION, CAP_PROP_GAIN, CAP_PROP_EXPOSURE, CAP_PROP_CONVERT_RGB, CAP_PROP_BUFFERSIZE = 10, 11, 12, 14, 15, 16, 38
CAP_PROP_AUTOFOCUS, CAP_PROP_AUTO_EXPOSURE = 39, 21
TERM_CRITERIA_COUNT, TERM_CRITERIA_MAX_ITER, TERM_CRITERIA_EPS = 1, 1, 2
DECOMP_LU, DECOMP_SVD = 0, 1
COLORMAP_AUTUMN, COLORMAP_BONE, COLORMAP_JET, COLORMAP_WINTER, COLORMAP_RAINBOW, COLORMAP_OCEAN, COLORMAP_SUMMER, COLORMAP_SPRING, COLORMAP_COOL = 0, 1, 2, 3, 4, 5, 6, 7, 8
COLORMAP_HSV, COLORMAP_PINK, COLORMAP_HOT, COLORMAP_PARULA, COLORMAP_MAGMA, COLORMAP_INFERNO, COLORMAP_PLASMA, COLORMAP_VIRIDIS = 9, 10, 11, 12, 13, 14, 15, 16
COLORMAP_CIVIDIS, COLORMAP_TWILIGHT, COLORMAP_TWILIGHT_SHIFTED, COLORMAP_TURBO, COLORMAP_DEEPGREEN = 17, 18, 19, 20, 21
CV_8U, CV_8S, CV_16U, CV_16S, CV_32S, CV_32F, CV_64F, CV_16F = 0, 1, 2, 3, 4, 5, 6, 7
)py", nullptr},
        {"cv2", Book::Pi, R"py(
import _vision, _vision as _v, _camera, time as _time, sys as _sys, os as _os, numpy as _np
from _cv_constants import *
from _vision import *
del fault, mixtures, sums, components, greyOfFile  # (what only this file needs)
from builtins import min as _min, max as _max
__version__ = "4.12.0"
error = _vision.error
FILLED = -1
Error = error
def CV_MAKETYPE(depth, cn): return depth + ((cn - 1) << 3)
CV_8UC1, CV_8UC2, CV_8UC3, CV_8UC4 = 0, 8, 16, 24
CV_16SC1, CV_16SC2, CV_16SC3, CV_16UC1, CV_16UC3 = 3, 11, 19, 2, 18
CV_32SC1, CV_32SC2, CV_32FC1, CV_32FC2, CV_32FC3, CV_32FC4 = 4, 12, 5, 13, 21, 29
CV_64FC1, CV_64FC2, CV_64FC3 = 6, 14, 22
del _vision

# ---- Files --------------------------------------------------------------------
_writers = {".jpg": "JPEG", ".jpeg": "JPEG", ".jpe": "JPEG", ".png": "PNG", ".bmp": "BMP", ".dib": "BMP", ".ppm": "PPM", ".pgm": "PPM", ".pnm": "PPM", ".pbm": "PPM"}
def _warn(text):
    print("[ WARN:0@%.3f] global %s" % (_time.monotonic(), text), file=_sys.stderr)
def _read(data, flags):
    grey = flags != IMREAD_UNCHANGED and not flags & IMREAD_COLOR and not flags & IMREAD_COLOR_RGB and not flags & IMREAD_ANYCOLOR
    r = _camera.decode(data, grey and bytes(data[:2]) == b"\xff\xd8", flags != IMREAD_UNCHANGED and not flags & IMREAD_IGNORE_ORIENTATION, not flags & IMREAD_COLOR_RGB or flags == IMREAD_UNCHANGED)
    if isinstance(r, str):
        return None
    a = r[4]
    if flags == IMREAD_UNCHANGED or flags & IMREAD_ANYCOLOR and a.ndim == 2:
        return a
    if grey:
        a = _v.greyOfFile(a, r[0] == "PNG")
    elif a.ndim == 2:
        a = cvtColor(a, COLOR_GRAY2BGR)
    elif a.shape[2] == 4:
        a = cvtColor(a, COLOR_BGRA2BGR)
    for bit, by in ((16, 2), (32, 4), (64, 8)):
        if flags & bit and flags > 0:
            a = resize(a, (_max(1, a.shape[1] // by), _max(1, a.shape[0] // by)), interpolation=INTER_AREA)
    return a
def imread(filename, flags=IMREAD_COLOR):
    filename = _os.fspath(filename)
    try:
        with open(filename, "rb") as f:
            data = f.read()
    except OSError:
        _warn("loadsave.cpp:268 findDecoder imread_('%s'): can't open/read file: check file path/integrity" % filename)
        return None
    return _read(data, flags)
def imdecode(buf, flags):
    if isinstance(buf, (bytes, bytearray)):
        buf = _np.frombuffer(buf, _np.uint8)
    if buf.size == 0:
        _v.fault("error: (-215:Assertion failed) !buf.empty()", "imdecode_")
    return _read(buf.reshape(-1), flags)
def _pack(ext, img, params, where):
    kind = _writers.get(ext.lower())
    if kind is None:
        _v.fault("error: (-2:Unspecified error) could not find %s for the specified extension" % ("a writer" if where == "imwrite_" else "encoder"), where)
    if img is None or img.size == 0:
        _v.fault("error: (-215:Assertion failed) !_img.empty()", where[:-1])
    if img.dtype != _np.uint8:
        img = _np.clip(_np.rint(img), 0, 255).astype(_np.uint8)
    if img.ndim == 3 and img.shape[2] == 1:
        img = img[:, :, 0]
    if img.ndim == 3 and img.shape[2] == 2:
        _v.fault("error: (-215:Assertion failed) image.channels() == 1 || image.channels() == 3 || image.channels() == 4", where)
    if img.ndim == 3 and img.shape[2] == 4 and kind == "JPEG":
        img = img[:, :, :3]
    if ext.lower() == ".pgm" and img.ndim == 3 or ext.lower() == ".ppm" and (img.ndim == 2 or img.shape[2] == 4):
        _v.fault("error: (-5:Bad argument) Portable bitmap(%s) expects %s image" % (ext.lower(), "gray" if ext.lower() == ".pgm" else "BGR"), "write")
    quality, fine = 95, False
    params = list(params or [])
    for k, x in zip(params[0::2], params[1::2]):
        if k == IMWRITE_JPEG_QUALITY:
            quality = _min(100, _max(0, int(x)))
        elif k == IMWRITE_JPEG_SAMPLING_FACTOR:
            fine = x == IMWRITE_JPEG_SAMPLING_FACTOR_444
    return _camera.encode(kind, img, 0, 0, 0, True, quality, fine)
def imwrite(filename, img, params=None):
    filename = _os.fspath(filename)
    name = filename.rpartition("/")[2]
    try:
        data = _pack("." + name.rpartition(".")[2] if "." in name else "", img, params, "imwrite_")
    except error as e:
        if "Portable" not in str(e):
            raise
        print("[ERROR:0@%.3f] global loadsave.cpp:1157 imwrite_ imwrite_('%s'): can't write data: %s" % (_time.monotonic(), filename, e), file=_sys.stderr)
        return False
    try:
        with open(filename, "wb") as f:
            f.write(data)
    except OSError:
        return False
    return True
def imencode(ext, img, params=None):
    return True, _np.frombuffer(_pack(ext if ext[:1] == "." else "", img, params, "imencode"), _np.uint8).copy()
def haveImageReader(filename): return imread(filename, IMREAD_UNCHANGED) is not None
def haveImageWriter(filename): return "." + filename.rpartition(".")[2].lower() in _writers

# ---- Windows ------------------------------------------------------------------
_sliding, _listening = {}, {}
def imshow(winname, mat):
    if mat is None or mat.size == 0:
        _v.fault("error: (-215:Assertion failed) size.width>0 && size.height>0", "imshow")
    if mat.dtype == _np.bool_:
        raise error("OpenCV(4.12.0) :-1: error: (-5:Bad argument) in function 'imshow'\n> Overload resolution failed:\n>  - mat data type = bool is not supported\n")
    if mat.dtype != _np.uint8:
        mat = convertScaleAbs(mat, alpha=1 / 256 if mat.dtype == _np.uint16 else 255) if mat.dtype in (_np.uint16, _np.float32, _np.float64) else _np.clip(mat, 0, 255).astype(_np.uint8)
    _camera.show(winname, mat, True)
def waitKeyEx(delay=0):
    until = _time.monotonic() + delay / 1000
    while True:
        k = _camera.key(_max(1e-6, until - _time.monotonic()) if delay > 0 else 0)
        if type(k) is int:
            return k
        title, slider, what, x, y, flags = k  # somebody has moved a slider, or the mouse
        if slider:
            _sliding[title, slider](x)
        else:
            f, param = _listening[title]
            f(what, x, y, flags, param)
def waitKey(delay=0):
    k = waitKeyEx(delay)
    return k if k < 0 else k & 0xFF
def pollKey(): return waitKey(1)
def namedWindow(winname, flags=WINDOW_AUTOSIZE): _camera.open(winname)
def destroyWindow(winname):
    if not _camera.hide(winname):
        _v.fault("error: (-27:Null pointer) NULL guiReceiver (please create a window)", "destroyWindow")
def destroyAllWindows(): _camera.hide()
def moveWindow(winname, x, y): pass
def resizeWindow(winname, width, height=None): pass
def startWindowThread(): return 1
def setWindowTitle(winname, title):
    if _camera.shown(winname):
        _camera.open(winname, title)
def setWindowProperty(winname, prop_id, prop_value): pass
def getWindowProperty(winname, prop_id):
    return (1.0 if prop_id in (WND_PROP_VISIBLE, WND_PROP_AUTOSIZE) else 0.0) if _camera.shown(winname) else -1.0
def createTrackbar(trackbarName, windowName, value, count, onChange):
    if not callable(onChange):
        raise TypeError("on_change must be callable")
    if not _camera.shown():
        _v.fault("error: (-27:Null pointer) NULL guiReceiver (please create a window)", "cvCreateTrackbar2")
    if count <= 0:
        _v.fault("error: (-27:Null pointer) Max value of the slider must be bigger than 0", "addSlider2")
    if _camera.shown(windowName):
        _sliding[windowName, trackbarName] = onChange
        _camera.slider(windowName, trackbarName, int(value), 0, int(count), True)
def _slider(name, window):
    if not _camera.shown(window):
        _v.fault("error: (-27:Null pointer) NULL window handler", "icvFindTrackBarByName")
    return _camera.slider(window, name)
def getTrackbarPos(trackbarname, winname):
    s = _slider(trackbarname, winname)
    return s[0] if s else -1
def setTrackbarPos(trackbarname, winname, pos): _slid(trackbarname, winname, pos, None, None)
def setTrackbarMax(trackbarname, winname, maxval): _slid(trackbarname, winname, None, None, maxval)
def setTrackbarMin(trackbarname, winname, minval): _slid(trackbarname, winname, None, minval, None)
def _slid(name, window, at, least, most):
    s = _slider(name, window)
    if s:
        now = _camera.slider(window, name, *[int(old if new is None else new) for old, new in zip(s, (at, least, most))], True)
        if now[0] != s[0]:
            _sliding[window, name](now[0])
def setMouseCallback(windowName, onMouse, param=None):
    if not callable(onMouse):
        raise TypeError("on_mouse must be callable")
    if not _camera.shown(windowName):
        _v.fault("error: (-27:Null pointer) NULL window handler", "cvSetMouseCallback")
    _listening[windowName] = onMouse, param
    _camera.open(windowName, None, True)
def getMouseWheelDelta(flags): return flags >> 16

# ---- Cameras and films --------------------------------------------------------
_told = []
class VideoCapture:
    def __init__(self, source=0, apiPreference=0, params=None):
        if not _told:
            _told.append(1)
            print("(cv2.VideoCapture finds no camera here: on a Raspberry Pi the camera at the ribbon cable speaks through libcamera. Take its pictures with picamera2.)" if isinstance(source, int) else "(The lab's cv2 plays no films.)")
    def isOpened(self): return False
    def open(self, source=0, apiPreference=0): return False
    def read(self, image=None): return False, None
    def grab(self): return False
    def retrieve(self, image=None, flag=0): return False, None
    def release(self): pass
    def get(self, propId): return 0.0
    def set(self, propId, value): return False
    def getBackendName(self): return ""
def VideoWriter_fourcc(c1, c2, c3, c4): return ord(c1) | ord(c2) << 8 | ord(c3) << 16 | ord(c4) << 24
)py" R"py(
# ---- Measuring ------------------------------------------------------------------
def moments(array, binaryImage=False):
    m00, m10, m01, m20, m11, m02, m30, m21, m12, m03 = _v.sums(array, binaryImage)
    r = {"m00": m00, "m10": m10, "m01": m01, "m20": m20, "m11": m11, "m02": m02, "m30": m30, "m21": m21, "m12": m12, "m03": m03}
    by = 1 / m00 if abs(m00) > 2.220446049250313e-16 else 0.0
    x, y = m10 * by, m01 * by
    a, b, c = m20 - m10 * x, m11 - m10 * y, m02 - m01 * y
    r["mu20"], r["mu11"], r["mu02"] = a, b, c
    r["mu30"] = m30 - x * (3 * a + x * m10)
    r["mu21"] = m21 - x * (2 * b + x * m01) - y * a
    r["mu12"] = m12 - y * (2 * b + y * m10) - x * c
    r["mu03"] = m03 - y * (3 * c + y * m01)
    s2 = by * by
    s3 = s2 * abs(by) ** 0.5
    for k in ("20", "11", "02", "30", "21", "12", "03"):
        r["nu" + k] = r["mu" + k] * (s2 if int(k[0]) + int(k[1]) == 2 else s3)
    return r
def HuMoments(m, hu=None):
    n20, n11, n02, n30, n21, n12, n03 = [m["nu" + k] for k in ("20", "11", "02", "30", "21", "12", "03")]
    t0, t1 = n30 + n12, n21 + n03
    q0, q1 = t0 * t0, t1 * t1
    n4, s, d = 4 * n11, n20 + n02, n20 - n02
    h = [s, d * d + n4 * n11, 0, q0 + q1, 0, d * (q0 - q1) + n4 * t0 * t1, 0]
    t0, t1 = t0 * (q0 - 3 * q1), t1 * (3 * q0 - q1)
    q0, q1 = n30 - 3 * n12, 3 * n21 - n03
    h[2], h[4], h[6] = q0 * q0 + q1 * q1, q0 * t0 + q1 * t1, q1 * t0 - q0 * t1
    return _np.array(h, dtype=_np.float64).reshape(7, 1)
def matchShapes(contour1, contour2, method, parameter):
    a, b = HuMoments(moments(contour1)).ravel(), HuMoments(moments(contour2)).ravel()
    r, one, two = 0.0, False, False
    for x, y in zip(a, b):
        p, q = abs(x), abs(y)
        one, two = one or p > 0, two or q > 0
        if p > 1e-5 and q > 1e-5:
            p, q = [_np.log10(k) * (1 if s > 0 else -1) for k, s in ((p, x), (q, y))]
            if method == 1:
                r += abs(1 / q - 1 / p)
            elif method == 2:
                r += abs(q - p)
            else:
                r = _max(r, abs((p - q) / p))
    return float(r) if one == two else 1.7976931348623157e308
def connectedComponents(image, labels=None, connectivity=8, ltype=CV_32S):
    n, a = _v.components(image, connectivity)
    return n, a.astype(_np.uint16) if ltype == CV_16U else a
def connectedComponentsWithStats(image, labels=None, stats=None, centroids=None, connectivity=8, ltype=CV_32S):
    n, a, s, m = _v.components(image, connectivity, True)
    return n, a.astype(_np.uint16) if ltype == CV_16U else a, s, m
def accumulateWeighted(src, dst, alpha, mask=None):
    if dst.dtype not in (_np.float32, _np.float64) or dst.shape != src.shape:
        _v.fault("error: (-215:Assertion failed) ddepth == CV_32F || ddepth == CV_64F", "accumulateWeighted")
    if mask is None:
        dst[...] = dst * (1 - alpha) + src * alpha
    else:
        on = mask != 0
        dst[on] = dst[on] * (1 - alpha) + src[on] * alpha
    return dst
def accumulate(src, dst, mask=None):
    dst[...] += src if mask is None else src * (mask != 0)
    return dst
# The colour maps as a picture: a row for each (without PARULA, which is number 12).
_rows = ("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")
_maps = []
def applyColorMap(src, colormap, dst=None):
    if isinstance(colormap, int):
        if not 0 <= colormap <= 21:
            _v.fault("error: (-5:Bad argument) Unknown colormap id; use one of COLORMAP_*", "applyColorMap")
        if colormap == 12:
            raise NotImplementedError("the lab's own cv2 has all the colour maps but PARULA")
        if not _maps:
            from base64 import b64decode
            _maps.append(_camera.decode(b64decode(_rows), False, False, True)[4])
        colormap = _maps[0][colormap - (colormap > 12)].reshape(256, 1, 3)
    if src.ndim == 3 and src.shape[2] == 3:
        src = cvtColor(src, COLOR_BGR2GRAY)
    return LUT(cvtColor(src, COLOR_GRAY2BGR), colormap)

# ---- What moves -----------------------------------------------------------------
class BackgroundSubtractorMOG2:
    def __init__(self, history=500, varThreshold=16, detectShadows=True):
        self._history, self._threshold, self._shadows, self._n, self._shape = history, varThreshold, detectShadows, 0, None
        self._ratio, self._tau, self._fresh, self._most, self._least, self._start = 0.9, 0.5, 9.0, 75.0, 4.0, 15.0
    def apply(self, image, fgmask=None, learningRate=-1):
        if self._shape != image.shape or learningRate >= 1:
            h, w = image.shape[:2]
            e = 1 if image.ndim == 2 else image.shape[2]
            self._shape, self._n = image.shape, 0
            self._w, self._v = _np.zeros((h, w, 5), _np.float32), _np.zeros((h, w, 5), _np.float32)
            self._m, self._u = _np.zeros((h, w, 5 * e), _np.float32), _np.zeros((h, w), _np.uint8)
        self._n += 1
        rate = learningRate if learningRate >= 0 and self._n > 1 else 1 / _min(2 * self._n, self._history)
        return _v.mixtures(image, self._w, self._v, self._m, self._u, rate, self._threshold, self._shadows, self._ratio, self._tau, self._fresh, self._most, self._least, self._start)
    def getBackgroundImage(self, backgroundImage=None):
        h, w = self._shape[:2]
        e = self._m.shape[2] // 5
        a, sum, on = _np.zeros((h, w, e), _np.float32), _np.zeros((h, w, 1), _np.float32), _np.ones((h, w, 1), _np.float32)
        for k in range(5):
            by = self._w[:, :, k:k + 1] * on * (self._u[:, :, None] > k)
            a, sum = a + by * self._m[:, :, k * e:k * e + e], sum + by
            on = on * (sum <= self._ratio)
        a = _np.clip(_np.rint(a / _np.maximum(sum, 1e-9)), 0, 255).astype(_np.uint8)
        return a if e > 1 else a.reshape(h, w)
    def getHistory(self): return self._history
    def setHistory(self, history): self._history = history
    def getVarThreshold(self): return self._threshold
    def setVarThreshold(self, varThreshold): self._threshold = varThreshold
    def getDetectShadows(self): return self._shadows
    def setDetectShadows(self, detectShadows): self._shadows = detectShadows
def createBackgroundSubtractorMOG2(history=500, varThreshold=16, detectShadows=True): return BackgroundSubtractorMOG2(history, varThreshold, detectShadows)

# ---- This and that ----------------------------------------------------------------
def getTickCount(): return _time.monotonic_ns()
def getTickFrequency(): return 1e9
class TickMeter:
    def __init__(self): self.reset()
    def reset(self): self._sum, self._n, self._from = 0, 0, 0
    def start(self): self._from = getTickCount()
    def stop(self):
        self._sum += getTickCount() - self._from
        self._n += 1
    def getTimeSec(self): return self._sum / 1e9
    def getTimeMilli(self): return self._sum / 1e6
    def getTimeMicro(self): return self._sum / 1e3
    def getCounter(self): return self._n
    def getFPS(self): return self._n / self.getTimeSec() if self._sum else 0.0
def getVersionString(): return __version__
def getVersionMajor(): return 4
def getVersionMinor(): return 12
def getBuildInformation(): return "\nGeneral configuration for OpenCV 4.12.0 (the lab's own part of it) =====\n"
def setUseOptimized(onoff): pass
def useOptimized(): return True
def setNumThreads(nthreads): dnn._threads[0] = 1 if nthreads == 0 else 4 if nthreads < 0 else _min(int(nthreads), 4)
def getNumThreads(): return dnn._threads[0]
def getNumberOfCPUs(): return 4
def setRNGSeed(seed): pass
def polarToCart(magnitude, angle, x=None, y=None, angleInDegrees=False):
    a = _np.deg2rad(angle) if angleInDegrees else angle
    m = 1 if magnitude is None else magnitude
    return (m * _np.cos(a)).astype(angle.dtype), (m * _np.sin(a)).astype(angle.dtype)
def phase(x, y, angle=None, angleInDegrees=False): return cartToPolar(x, y, angleInDegrees=angleInDegrees)[1]
def sqrt(src, dst=None): return _np.sqrt(src)
def exp(src, dst=None): return _np.exp(src)
def log(src, dst=None): return _np.log(_np.abs(src))
def hasNonZero(src): return countNonZero(src) > 0
def extractChannel(src, coi, dst=None): return src[:, :, coi].copy()
def insertChannel(src, dst, coi):
    dst[:, :, coi] = src
    return dst
def repeat(src, ny, nx, dst=None): return _np.tile(src, (ny, nx) + (1,) * (_np.ndim(src) - 2))
def copyTo(src, mask, dst=None):
    if dst is None:
        dst = _np.zeros_like(src)
    if mask is None:
        dst[:] = src
    else:
        dst[mask != 0] = src[mask != 0]
    return dst
# What OpenCV has and the lab has not: said as soon as a program asks for it.
_others = """CascadeClassifier QRCodeDetector QRCodeEncoder VideoWriter aruco barcode face legacy ximgproc xfeatures2d ml detail fisheye flann cuda ocl UMat
AKAZE_create BRISK_create KAZE_create MSER_create ORB ORB_create SIFT_create FastFeatureDetector_create AgastFeatureDetector_create GFTTDetector_create SimpleBlobDetector
SimpleBlobDetector_create SimpleBlobDetector_Params BFMatcher BFMatcher_create DescriptorMatcher_create FlannBasedMatcher KeyPoint DMatch drawKeypoints drawMatches drawMatchesKnn
goodFeaturesToTrack cornerHarris cornerMinEigenVal cornerEigenValsAndVecs cornerSubPix preCornerDetect findChessboardCorners findChessboardCornersSB drawChessboardCorners
findCirclesGrid calcOpticalFlowPyrLK calcOpticalFlowFarneback buildOpticalFlowPyramid DISOpticalFlow_create SparsePyrLKOpticalFlow_create FarnebackOpticalFlow_create
findHomography findFundamentalMat findEssentialMat recoverPose estimateAffine2D estimateAffinePartial2D estimateAffine3D findTransformECC computeECC decomposeHomographyMat
solvePnP solvePnPRansac solvePnPGeneric projectPoints Rodrigues calibrateCamera stereoCalibrate stereoRectify initUndistortRectifyMap undistort undistortPoints
getOptimalNewCameraMatrix drawFrameAxes triangulatePoints reprojectImageTo3D StereoBM_create StereoSGBM_create kmeans PCACompute PCAProject SVDecomp grabCut watershed inpaint
pyrMeanShiftFiltering meanShift CamShift calcBackProject KalmanFilter TrackerMIL_create TrackerGOTURN_create TrackerNano_create TrackerVit_create TrackerKCF_create
TrackerCSRT_create createCLAHE createBackgroundSubtractorKNN createLineSegmentDetector createGeneralizedHoughBallard createStitcher Stitcher_create Subdiv2D
fastNlMeansDenoising fastNlMeansDenoisingColored edgePreservingFilter detailEnhance stylization pencilSketch seamlessClone createMergeMertens createTonemap warpPolar linearPolar
logPolar phaseCorrelate createHanningWindow dft idft dct idct mulSpectrums getOptimalDFTSize getGaborKernel getDerivKernels getRectSubPix mixChannels ellipse2Poly clipLine
rotatedRectangleIntersection intersectConvexConvex minEnclosingTriangle fitEllipseAMS fitEllipseDirect integral2 integral3 blendLinear spatialGradient sqrBoxFilter stackBlur
FaceDetectorYN FaceDetectorYN_create FaceRecognizerSF_create FileStorage imreadmulti imwritemulti selectROI selectROIs createButton Sobel3D eigen solve invert
gemm mulTransposed calcCovarMatrix Mahalanobis solvePoly solveCubic sort sortIdx randn randu randShuffle setIdentity""".split()
def __getattr__(name):
    if name in _others:
        raise NotImplementedError("the lab's own cv2 has no %s. If your computer's Python has OpenCV: choose \"Real Python\" above the program, and that one runs it" % name)
    raise AttributeError("module 'cv2' has no attribute '%s'" % name)
import cv2.dnn as dnn
)py", nullptr},
        // Networks: those in .onnx files, with the lab's own engine.
        {"cv2.dnn", Book::Pi, R"py(
import _networks as _n, _vision as _v, numpy as _np
_threads = [4]
DNN_BACKEND_DEFAULT, DNN_BACKEND_HALIDE, DNN_BACKEND_INFERENCE_ENGINE, DNN_BACKEND_OPENCV, DNN_BACKEND_VKCOM, DNN_BACKEND_CUDA = 0, 1, 2, 3, 4, 5
DNN_TARGET_CPU, DNN_TARGET_OPENCL, DNN_TARGET_OPENCL_FP16, DNN_TARGET_MYRIAD, DNN_TARGET_CUDA = 0, 1, 2, 3, 6
def blobFromImages(images, scalefactor=1.0, size=None, mean=None, swapRB=False, crop=False, ddepth=5):
    all = []
    m = tuple(mean or ()) if not isinstance(mean, (int, float)) else (mean,)
    for a in images:
        if size and tuple(size) != (0, 0) and (a.shape[1], a.shape[0]) != tuple(size):
            w, h = size
            if crop:
                by = max(w / a.shape[1], h / a.shape[0])
                a = _v.resize(a, None, fx=by, fy=by, interpolation=1 if by >= 1 else 1)
                x, y = int(0.5 * (a.shape[1] - w)), int(0.5 * (a.shape[0] - h))
                a = a[y:y + h, x:x + w]
            else:
                a = _v.resize(a, (w, h), interpolation=1)
        a = a.astype(_np.float32) if ddepth == 5 else a
        if a.ndim == 2:
            a = a[:, :, None]
        if swapRB and a.shape[2] > 2:
            a = _np.concatenate((a[:, :, 2:3], a[:, :, 1:2], a[:, :, 0:1], a[:, :, 3:]), 2)
        if any(m):
            a = a - _np.array((m + (0.0,) * 4)[:a.shape[2]], _np.float32)
        if scalefactor != 1:
            a = a * _np.array(scalefactor, _np.float32)
        all.append(a.transpose(2, 0, 1))
    return _np.stack(all).astype(_np.float32 if ddepth == 5 else _np.uint8)
def blobFromImage(image, scalefactor=1.0, size=None, mean=None, swapRB=False, crop=False, ddepth=5):
    return blobFromImages([image], scalefactor, size, mean, swapRB, crop, ddepth)
class Net:
    def __init__(self, source):
        n = _n.read(source)
        if isinstance(n, tuple) or n.about()[0]:
            if isinstance(source, str) and isinstance(n, tuple) and n[0] == 3:
                _v.fault("error: (-5:Bad argument) Can't read ONNX file: %s" % source, "ONNXImporter")
            _v.fault("error: (-2:Unspecified error) " + (n[1] if isinstance(n, tuple) else "this is no ONNX file"), "readNetFromONNX")
        self._n, self._feed, self._got = n, {}, None
        self._in, self._out = [p[0] for p in n.ports(0)], [p[0] for p in n.ports(1)]
    def empty(self): return False
    def setInput(self, blob, name="", scalefactor=1.0, mean=None):
        if scalefactor != 1.0:
            blob = (blob * scalefactor).astype(_np.float32)
        self._feed[name or self._in[0]] = blob
    def forward(self, outputName=None):
        want = [self._out[0]] if outputName is None else [outputName] if isinstance(outputName, str) else list(outputName)
        r = self._n.run(want, self._feed, _threads[0])
        return r[0] if outputName is None or isinstance(outputName, str) else tuple(r)
    def getUnconnectedOutLayersNames(self): return tuple(self._out)
    def getUnconnectedOutLayers(self): return _np.arange(1, len(self._out) + 1, dtype=_np.int32)
    def getLayerNames(self): return tuple(self._out)
    def setPreferableBackend(self, backendId): pass
    def setPreferableTarget(self, targetId): pass
def readNetFromONNX(onnxFile):
    return Net(bytes(onnxFile) if not isinstance(onnxFile, (str, bytes)) else onnxFile)
def readNet(model, config="", framework=""):
    if not str(model).endswith(".onnx") and not str(config).endswith(".onnx"):
        raise NotImplementedError("the lab's own cv2.dnn reads .onnx files; for .tflite files there is tflite_runtime")
    return readNetFromONNX(model if str(model).endswith(".onnx") else config)
readNetFromCaffe = readNetFromTensorflow = readNetFromDarknet = readNetFromTFLite = readNetFromTorch = readNet
def NMSBoxes(bboxes, scores, score_threshold, nms_threshold, eta=1.0, top_k=0):
    boxes = [tuple(float(x) for x in b) for b in bboxes]
    order = sorted((k for k in range(len(boxes)) if scores[k] > score_threshold), key=lambda k: -scores[k])
    if top_k > 0:
        order = order[:top_k]
    kept, limit = [], nms_threshold
    for k in order:
        x, y, w, h = boxes[k]
        fits = True
        for o in kept:
            u, v, a, b = boxes[o]
            both = max(0.0, min(x + w, u + a) - max(x, u)) * max(0.0, min(y + h, v + b) - max(y, v))
            all = w * h + a * b - both
            if both and both / all > limit:
                fits = False
                break
        if fits:
            kept.append(k)
            if eta < 1 and limit > 0.5:
                limit *= eta
    return _np.array(kept, _np.int32) if kept else ()
)py", nullptr},
        {"cv2.data", Book::Pi, R"py(
haarcascades = "/usr/share/opencv4/haarcascades/"
)py", nullptr}};
    return kAll;
}

}  // namespace ckt
