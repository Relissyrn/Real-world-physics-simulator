// =============================================================================
//  circuit/curves.hpp  -  e^x, ln(1 + e^x) and tanh, quickly
// =============================================================================
//  Diodes, transistors and the outputs of chips are made of these three curves,
//  and the engine asks for them millions of times a second. Some compilers' own
//  versions take hundreds of cycles. These are exact to the last digit or two of a
//  double, are the same with every compiler, and fit into the loops that use them.
// =============================================================================
#pragma once

#include <cmath>
#include <emmintrin.h>

namespace ckt {

// Numbers below 2e-308 cost a processor a hundred times the work of others, and a voltage that dies away ends among them.
// While one of these exists they count as 0; programs, which may want them, ask for exact ones.
class Dust {
public:
    explicit Dust(bool exact = false) : was_(_mm_getcsr()) { _mm_setcsr(exact ? was_ & ~0x8040u : was_ | 0x8040u); }
    ~Dust() { _mm_setcsr(was_); }
    Dust(const Dust&) = delete;
    Dust& operator=(const Dust&) = delete;

private:
    unsigned was_;
};

// e^r - 1 for |r| <= ln(2) / 2: the series itself, added up in pairs (which the processor works out side by side).
inline double littleExp(double r) {
    const double r2 = r * r, r4 = r2 * r2;
    const double a = 1.0 / 6.0 + r * (1.0 / 24.0) + r2 * (1.0 / 120.0 + r * (1.0 / 720.0));
    const double b = 1.0 / 5040.0 + r * (1.0 / 40320.0) + r2 * (1.0 / 362880.0 + r * (1.0 / 3628800.0));
    const double c = 1.0 / 39916800.0 + r * (1.0 / 479001600.0);
    return r + r2 * (0.5 + r * (a + r4 * (b + r4 * c)));
}
inline double quickExp(double x) {
    if (!(x > -700.0)) return x != x ? x : 0.0;
    if (x > 700.0) return std::exp(x);
    // x = k ln(2) + r. In 'shifted' the lowest digits are k: they go straight into the exponent of a power of two.
    constexpr double kShift  = 6755399441055744.0;
    const double     shifted = x * 1.4426950408889634 + kShift, k = shifted - kShift;
    const double     r       = (x - k * 6.93145751953125e-1) - k * 1.42860682030941723212e-6;
    const __m128i    one     = _mm_castpd_si128(_mm_set_sd(1.0));
    const double     two     = _mm_cvtsd_f64(_mm_castsi128_pd(_mm_add_epi64(_mm_slli_epi64(_mm_castpd_si128(_mm_set_sd(shifted)), 52), one)));
    return two + two * littleExp(r);
}
// ln(1 + e^x), and its slope.
inline double bend(double x, double& slope) {
    if (x > 35.0) {
        slope = 1.0;
        return x;
    }
    const double e = quickExp(x);
    if (e < 1e-4) {  // (most of them: a diode that blocks)
        slope = e * (1.0 - e * (1.0 - e * (1.0 - e)));
        return e * (1.0 - e * (0.5 - e * (1.0 / 3.0 - 0.25 * e)));
    }
    const double y = 1.0 + e, inverse = 1.0 / y;
    slope             = e * inverse;
    const double lost = (e >= 1.0 ? 1.0 - (y - e) : e - (y - 1.0)) * inverse;  // (what the sum has rounded away)
    // y = 2^k m with m between 0.7 and 1.4; ln(m) = 2 artanh((m - 1) / (m + 1)).
    const __m128i bits = _mm_castpd_si128(_mm_set_sd(y));
    const int     high = _mm_cvtsi128_si32(_mm_srli_epi64(bits, 32)), k = ((high + 0x00095f64) >> 20) - 1023;
    const double  m    = _mm_cvtsd_f64(_mm_castsi128_pd(_mm_sub_epi64(bits, _mm_slli_epi64(_mm_cvtsi32_si128(k), 52))));
    const double  s = (m - 1.0) / (m + 1.0), z = s * s, z2 = z * z, z4 = z2 * z2;
    const double  a = 1.0 / 3.0 + z * (1.0 / 5.0) + z2 * (1.0 / 7.0 + z * (1.0 / 9.0));
    const double  b = 1.0 / 11.0 + z * (1.0 / 13.0) + z2 * (1.0 / 15.0 + z * (1.0 / 17.0));
    const double  c = 1.0 / 19.0 + z * (1.0 / 21.0);
    return k * 6.93147180369123816490e-1 + (2.0 * s + (2.0 * s * z * (a + z4 * (b + z4 * c)) + (k * 1.90821492927058770002e-10 + lost)));
}
// tanh(x), and its slope.
inline double level(double x, double& slope) {
    const double a = std::fabs(x);
    double       t = 1.0;
    if (a < 3e-3) {  // (an output that has next to nothing to do)
        const double x2 = x * x;
        t               = x * (1.0 - x2 * (1.0 / 3.0 - x2 * (2.0 / 15.0)));
        slope           = 1.0 - t * t;
        return t;
    }
    if (a < 0.17) {
        const double e = littleExp(2.0 * x);
        t              = e / (e + 2.0);
        slope          = 1.0 - t * t;
        return t;
    }
    if (a < 20.0) t = 1.0 - 2.0 / (1.0 + quickExp(2.0 * a));
    slope = 1.0 - t * t;
    return x > 0.0 ? t : -t;
}
// e^x and its slope; beyond 'most' it goes on as a straight line, so that nothing overflows on the way to a solution.
inline double steep(double x, double& slope, double most = 60.0) {
    if (x > most) {
        slope = quickExp(most);
        return slope * (1.0 + x - most);
    }
    return slope = quickExp(x);
}

}  // namespace ckt
