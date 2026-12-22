// =============================================================================
//  rl/normalize.hpp  -  running observation normalisation (the skeleton's normalize.py)
// =============================================================================
//  Tracks the mean and variance of every observation seen so far, folding in
//  one batch at a time (Chan et al.'s parallel update, as gym's
//  RunningMeanStd), and maps observations to about zero mean, unit variance:
//      clip((x - mean) / sqrt(var + eps), -clip, +clip)
//  The statistics are part of the policy, so they are saved with the checkpoint.
// =============================================================================
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

#include "nn.hpp"

namespace rl {

class RunningNorm {
public:
    struct StateDict {
        double              count = 0.0;
        std::vector<double> mean, var;
        double              clip = 10.0;
    };

    explicit RunningNorm(int size = 0, double clip_at = 10.0)
        : mean_(static_cast<size_t>(size), 0.0), var_(static_cast<size_t>(size), 1.0), clip_(clip_at) {}

    int    dim() const { return static_cast<int>(mean_.size()); }
    double count() const { return count_; }
    double clip() const { return clip_; }
    static constexpr double epsilon() { return kEps; }
    const std::vector<double>& mean() const { return mean_; }
    const std::vector<double>& var() const { return var_; }

    // Python: update(batch) -> None. Folds a batch (one observation per row) into the statistics.
    void update(const Mat& batch) {
        if (batch.rows == 0) return;
        const size_t d = mean_.size();
        const double n = batch.rows;
        std::vector<double> bmean(d, 0.0), bvar(d, 0.0);
        for (int i = 0; i < batch.rows; ++i)
            for (size_t j = 0; j < d; ++j) bmean[j] += batch.row(i)[j];
        for (size_t j = 0; j < d; ++j) bmean[j] /= n;
        for (int i = 0; i < batch.rows; ++i)
            for (size_t j = 0; j < d; ++j) {
                const double e = batch.row(i)[j] - bmean[j];
                bvar[j] += e * e;
            }
        const double total = count_ + n;
        for (size_t j = 0; j < d; ++j) {
            const double delta = bmean[j] - mean_[j];
            const double m2    = var_[j] * count_ + bvar[j] + delta * delta * count_ * n / total;
            mean_[j] += delta * n / total;
            var_[j] = m2 / total;
        }
        count_ = total;
    }

    // Python: normalize(obs) -> normalised obs
    void normalize(const double* obs, double* out) const {
        for (size_t j = 0; j < mean_.size(); ++j)
            out[j] = std::clamp((obs[j] - mean_[j]) / std::sqrt(var_[j] + kEps), -clip_, clip_);
    }
    void normalize(const Mat& obs, Mat& out) const {
        out.resize(obs.rows, obs.cols);
        for (int i = 0; i < obs.rows; ++i) normalize(obs.row(i), out.row(i));
    }

    // Python: state_dict() / load_state_dict(), saved with the checkpoint.
    StateDict state_dict() const { return {count_, mean_, var_, clip_}; }
    void load_state_dict(const StateDict& s) {
        count_ = s.count;
        mean_  = s.mean;
        var_   = s.var;
        clip_  = s.clip;
    }

private:
    static constexpr double kEps = 1e-8;

    std::vector<double> mean_, var_;
    double              count_ = 1e-4;  // as gym: a tiny prior count keeps the first update well defined
    double              clip_  = 10.0;
};

}  // namespace rl
