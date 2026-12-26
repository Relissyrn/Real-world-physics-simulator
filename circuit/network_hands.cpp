// =============================================================================
//  circuit/network_hands.cpp  -  the loops in which nearly all of a network's time goes
// =============================================================================
//  They work on several numbers at a time, and the cores of this PC share them. Each core
//  takes whole rows, so that what comes out is the same to the last bit, whoever did which.
// =============================================================================
#include "network.hpp"

#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <exception>
#include <limits>
#include <mutex>
#include <thread>
#include <utility>

#include <emmintrin.h>

namespace ckt {
namespace {

// ---- Many hands ---------------------------------------------------------------------------------------------------------------------------------
class Hands {  // threads that sleep until there is something to share
public:
    ~Hands() {
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            over_ = true;
        }
        wake_.notify_all();
        for (std::thread& t : all_) t.join();
    }
    bool share(size_t pieces, const std::function<void(size_t)>& work) {  // false: they work for somebody else
        std::unique_lock<std::mutex> lock(mutex_);
        if (work_) return false;
        try {
            while (all_.size() + 1 < many) all_.emplace_back([this] { help(); });
        } catch (const std::exception&) {}  // (then there are fewer of them)
        work_ = &work, pieces_ = pieces, next_ = done_ = 0;
        wake_.notify_all();
        take(lock);
        ready_.wait(lock, [this] { return done_ == pieces_; });
        work_ = nullptr, pieces_ = next_ = done_ = 0;
        const std::exception_ptr fault = std::exchange(fault_, nullptr);
        lock.unlock();
        if (fault) std::rethrow_exception(fault);
        return true;
    }
    const size_t many = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 8u);  // with the one who asks. (Two of those that Windows counts are one core, mostly.)

private:
    void take(std::unique_lock<std::mutex>& lock) {  // one piece after the other, until none is left
        while (next_ < pieces_) {
            const size_t       k = next_++;
            const auto&        work = *work_;
            std::exception_ptr fault;
            lock.unlock();
            try {
                work(k);
            } catch (...) {
                fault = std::current_exception();
            }
            lock.lock();
            if (fault && !fault_) fault_ = fault, done_ += pieces_ - next_, next_ = pieces_;  // (nobody needs the rest)
            if (++done_ == pieces_) ready_.notify_all();
        }
    }
    void help() {
        std::unique_lock<std::mutex> lock(mutex_);
        for (;;) {
            wake_.wait(lock, [this] { return over_ || next_ < pieces_; });
            if (over_) return;
            take(lock);
        }
    }
    std::mutex                         mutex_;
    std::condition_variable            wake_, ready_;
    std::vector<std::thread>           all_;
    const std::function<void(size_t)>* work_ = nullptr;
    size_t                             pieces_ = 0, next_ = 0, done_ = 0;
    std::exception_ptr                 fault_;
    bool                               over_ = false;
};
Hands& hands() {
    static Hands all;
    return all;
}

}  // namespace

void share(size_t pieces, const std::function<void(size_t)>& work) {
    if (pieces > 1 && hands().many > 1 && hands().share(pieces, work)) return;
    for (size_t k = 0; k < pieces; ++k) work(k);
}
void shareRows(size_t rows, double sums, const std::function<void(size_t, size_t)>& work) {
    constexpr double kWorth = 2.5e5;  // so many multiplications take longer than to wake somebody up: 0.04 ms
    const double     most   = hands().many > 1 ? std::min({sums / kWorth, 4.0 * static_cast<double>(hands().many), static_cast<double>(rows)}) : 1.0;
    if (most < 2.0) return rows > 0 ? work(0, rows) : void();
    const size_t pieces = static_cast<size_t>(most);
    const auto   cut    = [=](size_t k) { return static_cast<size_t>(static_cast<unsigned long long>(rows) * k / pieces); };
    share(pieces, [&](size_t k) { work(cut(k), cut(k + 1)); });
}

// ---- Products -----------------------------------------------------------------------------------------------------------------------------------
namespace {

// Four rows of b are added to a row of c at a time; what does not fit into the processor's memory is cut into pieces.
void products(size_t m, size_t k, size_t n, const float* a, size_t aStep, const float* b, size_t bStep, float* c, size_t cStep) {
    constexpr size_t kWide = 1024, kDeep = 64;
    for (size_t n0 = 0; n0 < n; n0 += kWide) {
        const size_t some = std::min(kWide, n - n0);
        for (size_t k0 = 0; k0 < k; k0 += kDeep) {
            const size_t end = std::min(k, k0 + kDeep);
            for (size_t i = 0; i < m; ++i) {
                const float* const x = a + i * aStep;
                float* const       r = c + i * cStep + n0;
                size_t             p = k0;
                for (; p + 4 <= end; p += 4) {
                    const float *const b0 = b + p * bStep + n0, *const b1 = b0 + bStep, *const b2 = b1 + bStep, *const b3 = b2 + bStep;
                    const __m128 x0 = _mm_set1_ps(x[p]), x1 = _mm_set1_ps(x[p + 1]), x2 = _mm_set1_ps(x[p + 2]), x3 = _mm_set1_ps(x[p + 3]);
                    size_t       j = 0;
                    for (; j + 4 <= some; j += 4) {
                        const __m128 s = _mm_add_ps(_mm_add_ps(_mm_mul_ps(x0, _mm_loadu_ps(b0 + j)), _mm_mul_ps(x1, _mm_loadu_ps(b1 + j))), _mm_add_ps(_mm_mul_ps(x2, _mm_loadu_ps(b2 + j)), _mm_mul_ps(x3, _mm_loadu_ps(b3 + j))));
                        _mm_storeu_ps(r + j, _mm_add_ps(_mm_loadu_ps(r + j), s));
                    }
                    for (; j < some; ++j) r[j] += (x[p] * b0[j] + x[p + 1] * b1[j]) + (x[p + 2] * b2[j] + x[p + 3] * b3[j]);  // (in the same order: it does not matter where a piece ends)
                }
                for (; p < end; ++p) {
                    const float* const y  = b + p * bStep + n0;
                    const __m128       x0 = _mm_set1_ps(x[p]);
                    size_t             j  = 0;
                    for (; j + 4 <= some; j += 4) _mm_storeu_ps(r + j, _mm_add_ps(_mm_loadu_ps(r + j), _mm_mul_ps(x0, _mm_loadu_ps(y + j))));
                    for (; j < some; ++j) r[j] += x[p] * y[j];
                }
            }
        }
    }
}
float sumOf(__m128 x) {
    const __m128 y = _mm_add_ps(x, _mm_movehl_ps(x, x));
    return _mm_cvtss_f32(_mm_add_ss(y, _mm_shuffle_ps(y, y, 1)));
}
double times(size_t m, size_t k, size_t n) { return static_cast<double>(m) * static_cast<double>(k) * static_cast<double>(n); }

}  // namespace

void addProducts(size_t m, size_t k, size_t n, const float* a, size_t aStep, const float* b, size_t bStep, float* c, size_t cStep) {
    if (m >= 8 || n < 512) return shareRows(m, times(m, k, n), [&](size_t i, size_t to) { products(to - i, k, n, a + i * aStep, aStep, b, bStep, c + i * cStep, cStep); });
    shareRows((n + 63) / 64, times(m, k, n), [&](size_t j, size_t to) { products(m, k, std::min(n, to * 64) - j * 64, a, aStep, b + j * 64, bStep, c + j * 64, cStep); });
}
void addDots(size_t m, size_t k, size_t n, const float* a, size_t aStep, const float* b, size_t bStep, float* c, size_t cStep) {
    const auto dots = [&](size_t i0, size_t i1, size_t j0, size_t j1) {
        for (size_t i = i0; i < i1; ++i) {
            const float* const x = a + i * aStep;
            size_t             j = j0;
            for (; j + 4 <= j1; j += 4) {  // four at a time
                const float *const y0 = b + j * bStep, *const y1 = y0 + bStep, *const y2 = y1 + bStep, *const y3 = y2 + bStep;
                __m128             s0 = _mm_setzero_ps(), s1 = s0, s2 = s0, s3 = s0;
                size_t             p = 0;
                for (; p + 4 <= k; p += 4) {
                    const __m128 v = _mm_loadu_ps(x + p);
                    s0 = _mm_add_ps(s0, _mm_mul_ps(v, _mm_loadu_ps(y0 + p))), s1 = _mm_add_ps(s1, _mm_mul_ps(v, _mm_loadu_ps(y1 + p)));
                    s2 = _mm_add_ps(s2, _mm_mul_ps(v, _mm_loadu_ps(y2 + p))), s3 = _mm_add_ps(s3, _mm_mul_ps(v, _mm_loadu_ps(y3 + p)));
                }
                _MM_TRANSPOSE4_PS(s0, s1, s2, s3);
                s0 = _mm_add_ps(_mm_add_ps(s0, s1), _mm_add_ps(s2, s3));
                for (; p < k; ++p) s0 = _mm_add_ps(s0, _mm_mul_ps(_mm_set1_ps(x[p]), _mm_setr_ps(y0[p], y1[p], y2[p], y3[p])));
                float* const to = c + i * cStep + j;
                _mm_storeu_ps(to, _mm_add_ps(_mm_loadu_ps(to), s0));
            }
            for (; j < j1; ++j) {
                const float* const y = b + j * bStep;
                __m128             s0 = _mm_setzero_ps(), s1 = s0, s2 = s0, s3 = s0;
                size_t             p = 0;
                for (; p + 16 <= k; p += 16) {
                    s0 = _mm_add_ps(s0, _mm_mul_ps(_mm_loadu_ps(x + p), _mm_loadu_ps(y + p))), s1 = _mm_add_ps(s1, _mm_mul_ps(_mm_loadu_ps(x + p + 4), _mm_loadu_ps(y + p + 4)));
                    s2 = _mm_add_ps(s2, _mm_mul_ps(_mm_loadu_ps(x + p + 8), _mm_loadu_ps(y + p + 8))), s3 = _mm_add_ps(s3, _mm_mul_ps(_mm_loadu_ps(x + p + 12), _mm_loadu_ps(y + p + 12)));
                }
                float s = sumOf(_mm_add_ps(_mm_add_ps(s0, s1), _mm_add_ps(s2, s3)));
                for (; p < k; ++p) s += x[p] * y[p];
                c[i * cStep + j] += s;
            }
        }
    };
    if (m >= 8 || n < 64) return shareRows(m, times(m, k, n), [&](size_t i, size_t to) { dots(i, to, 0, n); });
    shareRows((n + 3) / 4, times(m, k, n), [&](size_t j, size_t to) { dots(0, m, j * 4, std::min(n, to * 4)); });  // (in fours, whoever does them)
}
void addSmall(size_t m, size_t k, size_t n, const short* a, const short* b, int* c) {
    const auto eight = [](const short* p) { return _mm_loadu_si128(reinterpret_cast<const __m128i*>(p)); };
    const auto dots  = [&](size_t i0, size_t i1, size_t j0, size_t j1) {
        for (size_t i = i0; i < i1; ++i) {
            const short* const x = a + i * k;
            size_t             j = j0;
            for (; j + 4 <= j1; j += 4) {
                const short *const y0 = b + j * k, *const y1 = y0 + k, *const y2 = y1 + k, *const y3 = y2 + k;
                __m128i            s0 = _mm_setzero_si128(), s1 = s0, s2 = s0, s3 = s0;
                size_t             p = 0;
                for (; p + 8 <= k; p += 8) {
                    const __m128i v = eight(x + p);
                    s0 = _mm_add_epi32(s0, _mm_madd_epi16(v, eight(y0 + p))), s1 = _mm_add_epi32(s1, _mm_madd_epi16(v, eight(y1 + p)));
                    s2 = _mm_add_epi32(s2, _mm_madd_epi16(v, eight(y2 + p))), s3 = _mm_add_epi32(s3, _mm_madd_epi16(v, eight(y3 + p)));
                }
                const __m128i u = _mm_add_epi32(_mm_unpacklo_epi32(s0, s1), _mm_unpackhi_epi32(s0, s1)), v = _mm_add_epi32(_mm_unpacklo_epi32(s2, s3), _mm_unpackhi_epi32(s2, s3));
                __m128i       all = _mm_add_epi32(_mm_unpacklo_epi64(u, v), _mm_unpackhi_epi64(u, v));
                int* const    to = c + i * n + j;
                for (; p < k; ++p) all = _mm_add_epi32(all, _mm_setr_epi32(x[p] * y0[p], x[p] * y1[p], x[p] * y2[p], x[p] * y3[p]));
                _mm_storeu_si128(reinterpret_cast<__m128i*>(to), _mm_add_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(to)), all));
            }
            for (; j < j1; ++j) {
                const short* const y = b + j * k;
                __m128i            s = _mm_setzero_si128();
                size_t             p = 0;
                for (; p + 8 <= k; p += 8) s = _mm_add_epi32(s, _mm_madd_epi16(eight(x + p), eight(y + p)));
                alignas(16) int four[4];
                _mm_store_si128(reinterpret_cast<__m128i*>(four), s);
                int sum = four[0] + four[1] + four[2] + four[3];
                for (; p < k; ++p) sum += x[p] * y[p];
                c[i * n + j] += sum;
            }
        }
    };
    if (m >= 8 || n < 64) return shareRows(m, times(m, k, n), [&](size_t i, size_t to) { dots(i, to, 0, n); });
    shareRows(n, times(m, k, n), [&](size_t j, size_t to) { dots(0, m, j, to); });
}

// ---- A filter for each channel --------------------------------------------------------------------------------------------------------------------
namespace {

template <size_t step> __m128 four(const float* p) {  // every number, or every second one
    if constexpr (step == 1) return _mm_loadu_ps(p);
    else return _mm_shuffle_ps(_mm_loadu_ps(p), _mm_loadu_ps(p + 4), _MM_SHUFFLE(2, 0, 2, 0));
}
template <size_t step> void rows(size_t n, size_t terms, const float* by, const float* const* from, float* to) {
    const size_t last = step == 1 ? n : n > 0 ? n - 1 : 0;  // (every second one: that reads one number more than it needs)
    size_t       t = 0;
    for (; t + 3 <= terms; t += 3) {
        const float *const a = from[t], *const b = from[t + 1], *const c = from[t + 2];
        const __m128       x = _mm_set1_ps(by[t]), y = _mm_set1_ps(by[t + 1]), z = _mm_set1_ps(by[t + 2]);
        size_t             i = 0;
        for (; i + 4 <= last; i += 4) {
            const __m128 s = _mm_add_ps(_mm_loadu_ps(to + i), _mm_mul_ps(x, four<step>(a + i * step)));
            _mm_storeu_ps(to + i, _mm_add_ps(s, _mm_add_ps(_mm_mul_ps(y, four<step>(b + i * step)), _mm_mul_ps(z, four<step>(c + i * step)))));
        }
        for (; i < n; ++i) to[i] = (to[i] + by[t] * a[i * step]) + (by[t + 1] * b[i * step] + by[t + 2] * c[i * step]);
    }
    for (; t < terms; ++t) {
        const float* const a = from[t];
        const __m128       x = _mm_set1_ps(by[t]);
        size_t             i = 0;
        for (; i + 4 <= last; i += 4) _mm_storeu_ps(to + i, _mm_add_ps(_mm_loadu_ps(to + i), _mm_mul_ps(x, four<step>(a + i * step))));
        for (; i < n; ++i) to[i] += by[t] * a[i * step];
    }
}

}  // namespace

void addRows(size_t n, size_t terms, const float* by, const float* const* from, size_t step, float* to) {
    if (step == 1) return rows<1>(n, terms, by, from, to);
    if (step == 2) return rows<2>(n, terms, by, from, to);
    for (size_t t = 0; t < terms; ++t)
        for (size_t i = 0; i < n; ++i) to[i] += by[t] * from[t][i * step];
}
void addRows(size_t n, size_t terms, const short* by, const short* const* from, size_t step, int* to) {
    constexpr size_t kLine = 256;
    if (step > 1) {  // those that are needed are fetched first
        short line[2][kLine];
        for (size_t i = 0; i < n; i += kLine)
            for (size_t t = 0; t < terms; t += 2) {
                const size_t       some = std::min(kLine, n - i), few = std::min<size_t>(2, terms - t);
                const short* const both[2] = {line[0], line[1]};
                for (size_t k = 0; k < few; ++k)
                    for (size_t j = 0; j < some; ++j) line[k][j] = from[t + k][(i + j) * step];
                addRows(some, few, by + t, both, 1, to + i);
            }
        return;
    }
    for (size_t t = 0; t < terms; t += 2) {
        const bool         two = t + 1 < terms;
        const short *const a = from[t], *const b = two ? from[t + 1] : a;
        const int          x = by[t], y = two ? by[t + 1] : 0;
        const __m128i      both = _mm_unpacklo_epi16(_mm_set1_epi16(by[t]), _mm_set1_epi16(static_cast<short>(y)));
        size_t             i = 0;
        for (; i + 8 <= n; i += 8) {
            const __m128i p = _mm_loadu_si128(reinterpret_cast<const __m128i*>(a + i)), q = _mm_loadu_si128(reinterpret_cast<const __m128i*>(b + i));
            __m128i* const r = reinterpret_cast<__m128i*>(to + i);
            _mm_storeu_si128(r, _mm_add_epi32(_mm_loadu_si128(r), _mm_madd_epi16(_mm_unpacklo_epi16(p, q), both)));
            _mm_storeu_si128(r + 1, _mm_add_epi32(_mm_loadu_si128(r + 1), _mm_madd_epi16(_mm_unpackhi_epi16(p, q), both)));
        }
        for (; i < n; ++i) to[i] += x * a[i] + y * b[i];
    }
}
void addBoth(size_t n, size_t terms, const float* const* a, const float* const* b, float* to) {
    for (size_t t = 0; t < terms; t += 3) {
        const size_t few = std::min<size_t>(3, terms - t);
        size_t       i = 0;
        for (; i + 4 <= n; i += 4) {
            const auto by = [&](size_t k) { return _mm_mul_ps(_mm_loadu_ps(a[t + k] + i), _mm_loadu_ps(b[t + k] + i)); };
            __m128     s = _mm_add_ps(_mm_loadu_ps(to + i), by(0));
            if (few == 3) s = _mm_add_ps(s, _mm_add_ps(by(1), by(2)));
            else if (few == 2) s = _mm_add_ps(s, by(1));
            _mm_storeu_ps(to + i, s);
        }
        for (; i < n; ++i) {
            const auto by = [&](size_t k) { return a[t + k][i] * b[t + k][i]; };
            to[i] = (to[i] + by(0)) + (few == 3 ? by(1) + by(2) : few == 2 ? by(1) : 0.0f);
        }
    }
}
void addBoth(size_t n, size_t terms, const short* const* a, const short* const* b, int* to) {
    const __m128i none = _mm_setzero_si128();
    for (size_t t = 0; t < terms; t += 2) {
        const bool two = t + 1 < terms;
        size_t     i = 0;
        for (; i + 8 <= n; i += 8) {
            const auto     at = [i](const short* p) { return _mm_loadu_si128(reinterpret_cast<const __m128i*>(p + i)); };
            const __m128i  p = at(a[t]), q = two ? at(a[t + 1]) : none, u = at(b[t]), v = two ? at(b[t + 1]) : none;
            __m128i* const r = reinterpret_cast<__m128i*>(to + i);
            _mm_storeu_si128(r, _mm_add_epi32(_mm_loadu_si128(r), _mm_madd_epi16(_mm_unpacklo_epi16(p, q), _mm_unpacklo_epi16(u, v))));
            _mm_storeu_si128(r + 1, _mm_add_epi32(_mm_loadu_si128(r + 1), _mm_madd_epi16(_mm_unpackhi_epi16(p, q), _mm_unpackhi_epi16(u, v))));
        }
        for (; i < n; ++i) to[i] += a[t][i] * b[t][i] + (two ? a[t + 1][i] * b[t + 1][i] : 0);
    }
}

// ---- Number by number ----------------------------------------------------------------------------------------------------------------------------
void clip(size_t n, const float* from, float low, float high, float* to) {
    const __m128 l = _mm_set1_ps(low), h = _mm_set1_ps(high);
    size_t       i = 0;
    for (; i + 4 <= n; i += 4) _mm_storeu_ps(to + i, _mm_min_ps(h, _mm_max_ps(l, _mm_loadu_ps(from + i))));  // (in this order a NaN stays one)
    for (; i < n; ++i) _mm_store_ss(to + i, _mm_min_ss(h, _mm_max_ss(l, _mm_load_ss(from + i))));
}
void addScaled(size_t n, const float* from, float by, float plus, float* to) {
    const __m128 x = _mm_set1_ps(by), y = _mm_set1_ps(plus);
    size_t       i = 0;
    for (; i + 4 <= n; i += 4) _mm_storeu_ps(to + i, _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(from + i), x), y));
    for (; i < n; ++i) to[i] = from[i] * by + plus;
}
namespace {

// Rounded (halves go to the even neighbour), 'zero' added, and kept within the kind: x(i) has four numbers from i on.
template <class T, class F, class G> void coded(size_t n, int zero, T* to, F fours, G one) {
    constexpr int kLow = std::numeric_limits<T>::min(), kHigh = std::numeric_limits<T>::max();
    const __m128  low = _mm_set1_ps(static_cast<float>(kLow - zero)), high = _mm_set1_ps(static_cast<float>(kHigh - zero));
    const __m128i more = _mm_set1_epi32(zero);
    const auto    whole = [&](size_t i) { return _mm_add_epi32(_mm_cvtps_epi32(_mm_min_ps(_mm_max_ps(fours(i), low), high)), more); };
    size_t        i = 0;
    for (; i + 16 <= n; i += 16) {
        const __m128i a = _mm_packs_epi32(whole(i), whole(i + 4)), b = _mm_packs_epi32(whole(i + 8), whole(i + 12));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(to + i), kLow < 0 ? _mm_packs_epi16(a, b) : _mm_packus_epi16(a, b));
    }
    for (; i < n; ++i) to[i] = static_cast<T>(_mm_cvtss_si32(_mm_min_ss(_mm_max_ss(_mm_set_ss(one(i)), low), high)) + zero);
}

}  // namespace

bool toCodes(size_t n, const float* from, float by, int zero, Number k, char* to) {
    const __m128 d = _mm_set1_ps(by);
    const auto   fours = [&](size_t i) { return _mm_div_ps(_mm_loadu_ps(from + i), d); };
    const auto   one = [&](size_t i) { return from[i] / by; };
    if (k == Number::I8) return coded(n, zero, reinterpret_cast<signed char*>(to), fours, one), true;
    if (k == Number::U8) return coded(n, zero, reinterpret_cast<unsigned char*>(to), fours, one), true;
    return false;
}
bool toCodes(size_t n, const int* from, float by, int zero, Number k, char* to) {
    const __m128 f = _mm_set1_ps(by);
    const auto   fours = [&](size_t i) { return _mm_mul_ps(_mm_cvtepi32_ps(_mm_loadu_si128(reinterpret_cast<const __m128i*>(from + i))), f); };
    const auto   one = [&](size_t i) { return static_cast<float>(from[i]) * by; };
    if (k == Number::I8) return coded(n, zero, reinterpret_cast<signed char*>(to), fours, one), true;
    if (k == Number::U8) return coded(n, zero, reinterpret_cast<unsigned char*>(to), fours, one), true;
    return false;
}
bool toReals(size_t n, const char* from, Number k, int zero, float by, float* to) {
    const auto all = [&](const auto* p) {
        for (size_t i = 0; i < n; ++i) to[i] = static_cast<float>(static_cast<int>(p[i]) - zero) * by;
        return true;
    };
    return k == Number::I8 ? all(reinterpret_cast<const signed char*>(from)) : k == Number::U8 && all(reinterpret_cast<const unsigned char*>(from));
}
bool toShorts(size_t n, const char* from, Number k, int zero, short* to) {
    const auto all = [&](const auto* p) {
        for (size_t i = 0; i < n; ++i) to[i] = static_cast<short>(static_cast<int>(p[i]) - zero);
        return true;
    };
    return k == Number::I8 ? all(reinterpret_cast<const signed char*>(from)) : k == Number::U8 && all(reinterpret_cast<const unsigned char*>(from));
}

// ---- Rows become columns ---------------------------------------------------------------------------------------------------------------------------
namespace {

template <class T> void turned(size_t rows, size_t across, const char* from, char* to) {
    constexpr size_t kEach = 16;  // squares that fit into the processor's nearest memory
    const T* const   a = reinterpret_cast<const T*>(from);
    T* const         b = reinterpret_cast<T*>(to);
    shareRows((across + kEach - 1) / kEach, static_cast<double>(rows) * static_cast<double>(across) * 4.0, [&](size_t j0, size_t j1) {
        for (size_t j = j0 * kEach; j < std::min(across, j1 * kEach); j += kEach)
            for (size_t i = 0; i < rows; i += kEach)
                for (size_t v = j; v < std::min(across, j + kEach); ++v)
                    for (size_t u = i; u < std::min(rows, i + kEach); ++u) b[v * rows + u] = a[u * across + v];
    });
}

}  // namespace

void turn(size_t rows, size_t across, size_t size, const char* from, char* to) {
    if (size == 1) return turned<std::uint8_t>(rows, across, from, to);
    if (size == 2) return turned<std::uint16_t>(rows, across, from, to);
    if (size == 4) return turned<std::uint32_t>(rows, across, from, to);
    if (size == 8) return turned<std::uint64_t>(rows, across, from, to);
    shareRows(across, static_cast<double>(rows) * static_cast<double>(across) * static_cast<double>(size), [&](size_t v0, size_t v1) {
        for (size_t v = v0; v < v1; ++v)
            for (size_t u = 0; u < rows; ++u) std::memcpy(to + (v * rows + u) * size, from + (u * across + v) * size, size);
    });
}

}  // namespace ckt
