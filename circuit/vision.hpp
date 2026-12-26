// =============================================================================
//  circuit/vision.hpp  -  pictures as OpenCV sees them
// =============================================================================
//  A part of OpenCV for the lab's Python: the functions that programs with a camera use
//  most. Each one is worked out as OpenCV does it, with its fixed points and its ways of
//  rounding, so that a program finds the same edges, contours and colours as it would on
//  a real Raspberry Pi.
//
//  vision_colours.cpp  colours, thresholds, arithmetic, histograms
//  vision_filters.cpp  stretching, turning, blurring, edges, shapes that grow and shrink
//  vision_shapes.cpp   contours and what one measures on them, lines, circles, templates
//  vision_drawing.cpp  lines, circles, polygons and letters
//  books_vision.cpp    Python's side: the module cv2
// =============================================================================
#pragma once

#include "arrays.hpp"

#include <emmintrin.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

namespace ckt {
namespace vision {

using U8  = unsigned char;
using S16 = std::int16_t;

struct Mat {  // rows and columns of dots, each of which is one number or several; they lie one behind the other
    Value held;
    Number  kind = Number::U8;
    int   h = 0, w = 0, c = 1;
    bool  empty() const { return h == 0 || w == 0; }
    size_t row() const { return static_cast<size_t>(w) * static_cast<size_t>(c); }  // how many numbers it has
    size_t count() const { return static_cast<size_t>(h) * row(); }
    template <class T> T* at(int y = 0) const { return reinterpret_cast<T*>(arrayOf(held).at()) + static_cast<size_t>(y) * row(); }
};
Mat    matIn(Call& c, int i, const char* name, const char* where);  // 'where': the function that wants it, for OpenCV's words if there is none
Mat    newMat(Machine& m, int h, int w, int c, Number k);
Mat    asKind(Machine& m, const Mat& a, Number k);                     // each number becomes the closest one that there is
bool   given(Call& c, int i, const char* name);
double numberIn(Call& c, int i, const char* name, double otherwise);
int    wholeIn(Call& c, int i, const char* name, int otherwise);
std::array<double, 4> scalarIn(Call& c, int i, const char* name, std::array<double, 4> otherwise);
bool   pairIn(Call& c, int i, const char* name, double& a, double& b);
Did    give(Call& c, Mat r, double sums, int dst = -1);              // dst: at which place an array can be given that gets the numbers
Value  settle(Call& c, Mat r, int dst);                              // the same, but the value is only made
Value  tuple(Machine& m, std::vector<Value> all);
[[noreturn]] void fault(const std::string& what, const char* where);        // cv2.error
[[noreturn]] void assertion(const std::string& what, const char* where);    // "(-215:Assertion failed) ..."

// ---- Numbers -------------------------------------------------------------------------------------------------------------------------------
inline int rounded(double v) { return _mm_cvtsd_si32(_mm_set_sd(v)); }  // halves to the even one
inline int rounded(float v) { return _mm_cvtss_si32(_mm_set_ss(v)); }
template <class T> inline T fit(int v) {
    if constexpr (std::is_same_v<T, U8>) return static_cast<U8>(static_cast<unsigned>(v) <= 255u ? v : v > 0 ? 255 : 0);
    else if constexpr (std::is_integral_v<T> && sizeof(T) < 4) return static_cast<T>(std::clamp(v, static_cast<int>(std::numeric_limits<T>::min()), static_cast<int>(std::numeric_limits<T>::max())));
    else return static_cast<T>(v);
}
template <class T> inline T fit(double v) {
    if constexpr (std::is_integral_v<T>) return v >= 2147483647.0 ? fit<T>(2147483647) : v <= -2147483648.0 ? fit<T>(-2147483647 - 1) : fit<T>(rounded(v));
    else return static_cast<T>(v);
}
template <class T> inline T fit(float v) {
    if constexpr (std::is_integral_v<T>) return v >= 2147483520.0f ? fit<T>(2147483647) : v <= -2147483648.0f ? fit<T>(-2147483647 - 1) : fit<T>(rounded(v));
    else return static_cast<T>(v);
}
// f(a number of that kind); false: OpenCV has no pictures of these.
template <class F> bool withKind(Number k, F&& f) {
    switch (k) {
        case Number::U8: return f(U8{}), true;
        case Number::I8: return f(static_cast<signed char>(0)), true;
        case Number::U16: return f(std::uint16_t{}), true;
        case Number::I16: return f(S16{}), true;
        case Number::I32: return f(std::int32_t{}), true;
        case Number::F32: return f(0.0f), true;
        case Number::F64: return f(0.0), true;
        default: return false;
    }
}
bool depthOf(int depth, Number& k);  // CV_8U ... as a kind; false: -1, or there is none

// ---- Beyond the rim ----------------------------------------------------------------------------------------------------------------------------
enum Border { Constant, Replicate, Reflect, Wrap, Reflect101 };
int beyond(int p, int n, int border);  // which dot of n stands for the one at p; -1: none

// ---- Used by more than one of the files -----------------------------------------------------------------------------------------------------------
Mat  toGrey(Machine& m, const Mat& a, bool redFirst);
Mat  sobel(Machine& m, const Mat& grey, int dx, int dy, int size, Number to, double scale, double delta, int border);  // size -1: Scharr's
Mat  canny(Machine& m, const Mat& dx, const Mat& dy, double low, double high, bool exact);
Mat  bell(Machine& m, const Mat& a, int kw, int kh, double sx, double sy, int border);  // GaussianBlur
struct Dot {
    double x, y;
};
std::vector<Dot> dotsIn(Call& c, int i, const char* name, const char* where);  // of a contour, whatever its shape: (n, 1, 2), (n, 2)

struct Function {
    const char* name;
    NativeFn    fn;
};
const std::vector<Function>& colourFunctions();
const std::vector<Function>& filterFunctions();
const std::vector<Function>& shapeFunctions();
const std::vector<Function>& drawingFunctions();

}  // namespace vision
}  // namespace ckt
