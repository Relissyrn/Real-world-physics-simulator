// =============================================================================
//  circuit/network_curves.hpp  -  e to the power of x and what follows from it, two numbers at a time
// =============================================================================
//  Sigmoid, Tanh, Softmax and their like make millions of powers of e. Here a polynomial
//  makes them, in double precision, right within a hundred thousand millionth of
//  themselves: as numbers of 32 bits they are then the exact ones, rounded.
// =============================================================================
#pragma once

#include <algorithm>
#include <cstddef>

#include <emmintrin.h>

namespace ckt {

inline __m128d both(double x) { return _mm_set1_pd(x); }
inline __m128d minus(__m128d x) { return _mm_xor_pd(x, both(-0.0)); }
template <size_t n> __m128d polynomial(const double (&c)[n], __m128d x) {  // c[0] + c[1] x + c[2] x^2 ...
    __m128d y = both(c[n - 1]);
    for (size_t k = n - 1; k-- > 0;) y = _mm_add_pd(_mm_mul_pd(y, x), both(c[k]));
    return y;
}

struct Power {  // e^x = two * (1 + less)
    __m128d two, less;
    __m128d whole() const { return _mm_mul_pd(two, _mm_add_pd(both(1.0), less)); }
    __m128d minusOne() const { return _mm_add_pd(_mm_mul_pd(two, less), _mm_sub_pd(two, both(1.0))); }  // (exact also where x is small)
};
inline Power powerOf(__m128d x) {
    static constexpr double kTaylor[] = {1.0, 1.0 / 2, 1.0 / 6, 1.0 / 24, 1.0 / 120, 1.0 / 720, 1.0 / 5040, 1.0 / 40320, 1.0 / 362880};
    x = _mm_min_pd(both(300.0), _mm_max_pd(both(-300.0), x));  // (more is nothing or infinite with 32 bits; a NaN stays one)
    const __m128i n = _mm_cvtpd_epi32(_mm_mul_pd(x, both(1.4426950408889634)));  // x = n ln 2 + r, with r up to half of ln 2
    const __m128d k = _mm_cvtepi32_pd(n), r = _mm_sub_pd(_mm_sub_pd(x, _mm_mul_pd(k, both(6.93147180369123816490e-01))), _mm_mul_pd(k, both(1.90821492927058770002e-10)));
    return {_mm_castsi128_pd(_mm_slli_epi64(_mm_unpacklo_epi32(_mm_add_epi32(n, _mm_set1_epi32(1023)), _mm_setzero_si128()), 52)), _mm_mul_pd(polynomial(kTaylor, r), r)};
}

inline __m128d expOf(__m128d x) { return powerOf(x).whole(); }
inline __m128d sigmoidOf(__m128d x) { return _mm_div_pd(both(1.0), _mm_add_pd(both(1.0), expOf(minus(x)))); }
inline __m128d tanhOf(__m128d x) {
    const __m128d q = powerOf(_mm_add_pd(x, x)).minusOne();
    return _mm_div_pd(q, _mm_add_pd(q, both(2.0)));
}
inline __m128d erfOf(__m128d x) {  // (polynomials fitted with 40 digits: x P(x^2) up to 1, and 1 - e^(-x^2) Q(x) above, within 2e-9)
    static constexpr double kP[] = {1.1283791670954941, -0.3761263890281473, 0.11283791658711287, -0.026866169067246166, 0.0052239672789680044, -0.0008547936199744419, 0.00012046303003522342, -1.4795443584114054e-05, 1.5308568831806374e-06, -1.0473984422057802e-07};
    static constexpr double kQ[] = {0.9950197925736041, -1.0962381101388314, 0.9055177574993617, -0.5834396811815032, 0.2928357134563143, -0.11276813453014052, 0.03262932195042617, -0.006907416305409615, 0.001030571061637821, -0.00010208711634519871, 6.002159545105916e-06, -1.580444829814052e-07};
    const __m128d a = _mm_min_pd(both(6.0), _mm_andnot_pd(both(-0.0), x)), s = _mm_mul_pd(a, a), low = _mm_cmplt_pd(a, both(1.0));
    const __m128d y = _mm_or_pd(_mm_and_pd(low, _mm_mul_pd(a, polynomial(kP, s))), _mm_andnot_pd(low, _mm_sub_pd(both(1.0), _mm_mul_pd(expOf(minus(s)), polynomial(kQ, a)))));
    return _mm_or_pd(y, _mm_and_pd(x, both(-0.0)));
}

// y = f(x) for numbers of 32 bits, four at a time. Those that are left at the end go the same way: what comes out does not depend on a number's place.
// (x and y may be the same.)
template <class F> void inPairs(const float* x, float* y, size_t n, F f) {
    const auto four = [&f](const float* from, float* to) {
        const __m128 v = _mm_loadu_ps(from);
        _mm_storeu_ps(to, _mm_movelh_ps(_mm_cvtpd_ps(f(_mm_cvtps_pd(v))), _mm_cvtpd_ps(f(_mm_cvtps_pd(_mm_movehl_ps(v, v))))));
    };
    size_t i = 0;
    for (; i + 4 <= n; i += 4) four(x + i, y + i);
    if (i == n) return;
    float rest[4] = {};
    std::copy(x + i, x + n, rest);
    four(rest, rest);
    std::copy(rest, rest + (n - i), y + i);
}

}  // namespace ckt
