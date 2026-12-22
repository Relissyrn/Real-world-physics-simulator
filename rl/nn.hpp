// =============================================================================
//  rl/nn.hpp  -  numerical building blocks for PPO, written from scratch
// =============================================================================
//  Portable, header-only C++17, standard library only.
//
//  * Rng       xoshiro256** with its own uniform and normal samplers, so a
//              seed gives the same numbers with every compiler and library
//  * Mat       row-major matrix of doubles, one sample per row
//  * Mlp       Linear -> tanh -> ... -> Linear, with a batched forward pass
//              and back-propagation written out by hand
//  * orthogonal_init, Adam, clip_grad_norm: the same maths as
//              torch.nn.init.orthogonal_, torch.optim.Adam and
//              torch.nn.utils.clip_grad_norm_
//
//  A model keeps all of its parameters in one flat vector and its layers
//  record where their weights are, so the optimiser, gradient clipping and
//  checkpoints each work on a single array.
// =============================================================================
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace rl {

constexpr double kPi     = 3.14159265358979323846;
constexpr double kLog2Pi = 1.83787706640934548356;  // log(2 pi)

// ---- Random numbers -----------------------------------------------------------------
class Rng {
public:
    explicit Rng(uint64_t seed = 0) { reseed(seed); }

    void reseed(uint64_t seed) {
        uint64_t x = seed;
        for (uint64_t& word : s_) word = splitmix64(x);
        has_spare_ = false;
    }

    uint64_t next_u64() {
        const uint64_t result = rotl(s_[1] * 5u, 7) * 9u;
        const uint64_t t      = s_[1] << 17;
        s_[2] ^= s_[0];
        s_[3] ^= s_[1];
        s_[1] ^= s_[2];
        s_[0] ^= s_[3];
        s_[2] ^= t;
        s_[3] = rotl(s_[3], 45);
        return result;
    }

    // Uniform in [0, 1), 53 random bits.
    double uniform() { return static_cast<double>(next_u64() >> 11) * (1.0 / 9007199254740992.0); }
    double uniform(double lo, double hi) { return lo + (hi - lo) * uniform(); }

    // Uniform integer in [0, n), n > 0, without modulo bias.
    uint64_t below(uint64_t n) {
        const uint64_t reject = (0 - n) % n;  // 2^64 mod n: the values below it would be over-represented
        for (;;) {
            const uint64_t r = next_u64();
            if (r >= reject) return r % n;
        }
    }

    // Standard normal (Box-Muller; the second value of each pair is kept for the next call).
    double normal() {
        if (has_spare_) {
            has_spare_ = false;
            return spare_;
        }
        double u = uniform();
        while (u <= 0.0) u = uniform();
        const double r = std::sqrt(-2.0 * std::log(u));
        const double a = 2.0 * kPi * uniform();
        spare_     = r * std::sin(a);
        has_spare_ = true;
        return r * std::cos(a);
    }

    // Fisher-Yates shuffle.
    template <class T>
    void shuffle(std::vector<T>& v) {
        for (size_t i = v.size(); i > 1; --i) std::swap(v[i - 1], v[static_cast<size_t>(below(i))]);
    }

private:
    static uint64_t splitmix64(uint64_t& x) {
        uint64_t z = (x += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    static uint64_t rotl(uint64_t x, int k) { return (x << k) | (x >> (64 - k)); }

    uint64_t s_[4]      = {};
    double   spare_     = 0.0;
    bool     has_spare_ = false;
};

// An independent seed for stream `stream` of a run seeded with `seed`.
inline uint64_t mix_seed(uint64_t seed, uint64_t stream) {
    uint64_t z = seed + 0x9E3779B97F4A7C15ull * (stream + 1);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

// ---- Matrices -------------------------------------------------------------------------
// Row-major matrix of doubles; a batch has one sample per row.
struct Mat {
    int                 rows = 0, cols = 0;
    std::vector<double> data;

    Mat() = default;
    Mat(int r, int c) { resize(r, c); }

    // Existing values are kept only as raw storage: callers overwrite what they use.
    void resize(int r, int c) {
        rows = r;
        cols = c;
        data.resize(static_cast<size_t>(r) * static_cast<size_t>(c));
    }
    void          fill(double v) { std::fill(data.begin(), data.end(), v); }
    double*       row(int i) { return data.data() + static_cast<size_t>(i) * static_cast<size_t>(cols); }
    const double* row(int i) const { return data.data() + static_cast<size_t>(i) * static_cast<size_t>(cols); }
    double&       operator()(int i, int j) { return row(i)[j]; }
    double        operator()(int i, int j) const { return row(i)[j]; }
};

// ---- Multilayer perceptron -----------------------------------------------------------------
// Linear -> tanh -> ... -> Linear, with no activation after the last layer. The weights and
// biases live in a flat parameter vector owned by the model; each layer records where.
struct Layer {
    int    in = 0, out = 0;
    size_t w = 0;  // offset of the in x out weights: w + k * out + j multiplies input k into output j
    size_t b = 0;  // offset of the out biases
};

struct Mlp {
    std::vector<Layer> layers;

    // A network with layer sizes {inputs, hidden..., outputs}, whose parameters start at
    // offset `size` of the model's parameter vector; `size` is advanced past them.
    static Mlp make(const std::vector<int>& sizes, size_t& size) {
        Mlp net;
        for (size_t l = 0; l + 1 < sizes.size(); ++l) {
            Layer ly;
            ly.in  = sizes[l];
            ly.out = sizes[l + 1];
            ly.w   = size;
            size += static_cast<size_t>(ly.in) * static_cast<size_t>(ly.out);
            ly.b = size;
            size += static_cast<size_t>(ly.out);
            net.layers.push_back(ly);
        }
        return net;
    }
    int in_dim() const { return layers.front().in; }
    int out_dim() const { return layers.back().out; }
};

// The activations of one network for one batch, kept for back-propagation.
struct MlpCache {
    std::vector<Mat> act;   // act[0]: the input; act[l + 1]: the output of layer l (after tanh on hidden layers)
    std::vector<Mat> grad;  // scratch: gradient of the loss with respect to act[l]
};

// Forward pass of a batch (one sample per row of x). The output is cache.act.back().
inline void mlp_forward(const Mlp& net, const double* params, const Mat& x, MlpCache& cache) {
    const size_t n_layers = net.layers.size();
    cache.act.resize(n_layers + 1);
    cache.act[0] = x;
    for (size_t l = 0; l < n_layers; ++l) {
        const Layer&  ly     = net.layers[l];
        const Mat&    in     = cache.act[l];
        Mat&          out    = cache.act[l + 1];
        const double* w      = params + ly.w;
        const double* b      = params + ly.b;
        const bool    hidden = l + 1 < n_layers;
        out.resize(in.rows, ly.out);
        for (int i = 0; i < in.rows; ++i) {
            const double* xi = in.row(i);
            double*       yi = out.row(i);
            for (int j = 0; j < ly.out; ++j) yi[j] = b[j];
            for (int k = 0; k < ly.in; ++k) {
                const double  xk = xi[k];
                const double* wk = w + static_cast<size_t>(k) * static_cast<size_t>(ly.out);
                for (int j = 0; j < ly.out; ++j) yi[j] += xk * wk[j];
            }
            if (hidden)
                for (int j = 0; j < ly.out; ++j) yi[j] = std::tanh(yi[j]);
        }
    }
}

// Back-propagation through the batch of the last mlp_forward() on `cache`. d_out is the
// gradient of a loss with respect to the network's outputs (one row per sample); the
// gradient with respect to every parameter is added to grad, laid out like the parameters.
inline void mlp_backward(const Mlp& net, const double* params, MlpCache& cache, const Mat& d_out, double* grad) {
    const size_t n_layers = net.layers.size();
    cache.grad.resize(n_layers + 1);
    cache.grad[n_layers] = d_out;
    for (size_t l = n_layers; l-- > 0;) {
        const Layer& ly = net.layers[l];
        const Mat&   x  = cache.act[l];
        const Mat&   y  = cache.act[l + 1];
        Mat&         dy = cache.grad[l + 1];  // made the gradient at the layer's pre-activation
        if (l + 1 < n_layers)                 // through tanh: tanh'(z) = 1 - tanh(z)^2
            for (size_t i = 0; i < dy.data.size(); ++i) dy.data[i] *= 1.0 - y.data[i] * y.data[i];
        const double* w       = params + ly.w;
        double*       gw      = grad + ly.w;
        double*       gb      = grad + ly.b;
        const bool    need_dx = l > 0;  // nothing needs the gradient with respect to the network's input
        Mat&          dx      = cache.grad[l];
        if (need_dx) dx.resize(x.rows, ly.in);
        for (int i = 0; i < x.rows; ++i) {
            const double* xi  = x.row(i);
            const double* dzi = dy.row(i);
            for (int j = 0; j < ly.out; ++j) gb[j] += dzi[j];
            for (int k = 0; k < ly.in; ++k) {
                const double xk  = xi[k];
                double*      gwk = gw + static_cast<size_t>(k) * static_cast<size_t>(ly.out);
                for (int j = 0; j < ly.out; ++j) gwk[j] += xk * dzi[j];
            }
            if (need_dx) {
                double* dxi = dx.row(i);
                for (int k = 0; k < ly.in; ++k) {
                    const double* wk = w + static_cast<size_t>(k) * static_cast<size_t>(ly.out);
                    double        s  = 0.0;
                    for (int j = 0; j < ly.out; ++j) s += wk[j] * dzi[j];
                    dxi[k] = s;
                }
            }
        }
    }
}

// Fills the in x out weights of a layer with a random (semi-)orthogonal matrix times gain, as
// torch.nn.init.orthogonal_ does: Gram-Schmidt on a Gaussian matrix gives a Haar-distributed Q.
inline void orthogonal_init(double* w, int in, int out, double gain, Rng& rng) {
    const int           n = std::max(in, out), m = std::min(in, out);
    const size_t        len = static_cast<size_t>(n);
    std::vector<double> q(len * static_cast<size_t>(m));  // m columns of length n
    for (double& v : q) v = rng.normal();
    for (int c = 0; c < m; ++c) {
        double* qc = &q[static_cast<size_t>(c) * len];
        for (int pass = 0; pass < 2; ++pass) {  // a second pass restores full orthogonality
            for (int p = 0; p < c; ++p) {
                const double* qp  = &q[static_cast<size_t>(p) * len];
                double        dot = 0.0;
                for (int r = 0; r < n; ++r) dot += qp[r] * qc[r];
                for (int r = 0; r < n; ++r) qc[r] -= dot * qp[r];
            }
        }
        double norm = 0.0;
        for (int r = 0; r < n; ++r) norm += qc[r] * qc[r];
        norm = std::sqrt(norm);
        for (int r = 0; r < n; ++r) qc[r] /= norm;
    }
    // torch's weight is out x in; ours is stored transposed: w[k * out + j] = weight[j][k].
    for (int k = 0; k < in; ++k) {
        for (int j = 0; j < out; ++j) {
            const double v = out >= in ? q[static_cast<size_t>(k) * len + static_cast<size_t>(j)]   // Q is out x in
                                       : q[static_cast<size_t>(j) * len + static_cast<size_t>(k)];  // Q is in x out
            w[static_cast<size_t>(k) * static_cast<size_t>(out) + static_cast<size_t>(j)] = gain * v;
        }
    }
}

// ---- Optimisation ---------------------------------------------------------------------------
// Adam, step for step as torch.optim.Adam without weight decay.
struct Adam {
    double              lr    = 3e-4;
    double              beta1 = 0.9;
    double              beta2 = 0.999;
    double              eps   = 1e-5;  // PPO implementations use 1e-5 rather than torch's default 1e-8
    int64_t             t     = 0;     // steps taken
    std::vector<double> m, v;          // running averages of the gradient and of its square

    void reset(size_t n) {
        t = 0;
        m.assign(n, 0.0);
        v.assign(n, 0.0);
    }

    void step(std::vector<double>& params, const std::vector<double>& grad) {
        if (m.size() != params.size()) reset(params.size());
        ++t;
        const double bc1       = 1.0 - std::pow(beta1, static_cast<double>(t));
        const double bc2       = 1.0 - std::pow(beta2, static_cast<double>(t));
        const double step_size = lr / bc1;
        const double bc2_sqrt  = std::sqrt(bc2);
        for (size_t i = 0; i < params.size(); ++i) {
            const double g = grad[i];
            m[i] = beta1 * m[i] + (1.0 - beta1) * g;
            v[i] = beta2 * v[i] + (1.0 - beta2) * g * g;
            params[i] -= step_size * m[i] / (std::sqrt(v[i]) / bc2_sqrt + eps);
        }
    }
};

// Scales the gradient so that its Euclidean norm is at most max_norm (as
// torch.nn.utils.clip_grad_norm_). Returns the norm before clipping.
inline double clip_grad_norm(std::vector<double>& grad, double max_norm) {
    double sq = 0.0;
    for (double g : grad) sq += g * g;
    const double norm = std::sqrt(sq);
    if (max_norm > 0.0) {
        const double coef = max_norm / (norm + 1e-6);
        if (coef < 1.0)
            for (double& g : grad) g *= coef;
    }
    return norm;
}

}  // namespace rl
