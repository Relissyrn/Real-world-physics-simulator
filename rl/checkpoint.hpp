// =============================================================================
//  rl/checkpoint.hpp  -  saving and loading a trained policy
// =============================================================================
//  A checkpoint holds everything needed to run the policy again: the full
//  configuration (so the task, the pendulum and the motors are known), the
//  network's parameters, the observation normaliser's statistics and a few
//  facts about the training run.
//
//  Layout (little-endian):
//      "DPPPO-CK"  magic
//      u32         version (1)
//      u32 + text  configuration, "name = value" lines (rl/config.hpp)
//      u32 obs_dim, u32 act_dim, u32 layers, u32 width[layers]
//      u64 count + f64[count]  parameters (ActorCritic::params)
//      f64 count, f64 clip, u32 dim, f64 mean[dim], f64 var[dim]   normaliser
//      i64 global_step, i32 update, f64 wall_seconds, f64 eval_success_rate,
//      f64 eval_time_to_success, f64 eval_return
//      u64         FNV-1a hash of everything before it
//
//  save_checkpoint() writes a temporary file and then replaces the target, so a
//  reader (the simulator reloads the policy while training runs) never sees a
//  half-written file; the hash catches any that slips through.
// =============================================================================
#pragma once

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>
#ifdef _MSC_VER
#include <share.h>  // _SH_DENYNO
#endif

#include "config.hpp"
#include "env.hpp"
#include "networks.hpp"
#include "normalize.hpp"

namespace rl {

struct TrainingInfo {
    long long global_step          = 0;     // environment steps trained
    int       update               = 0;     // PPO updates done
    double    wall_seconds         = 0.0;   // training time
    double    eval_success_rate    = -1.0;  // of the evaluation that picked this policy; -1 = none
    double    eval_time_to_success = -1.0;  // s; -1 = no successful episode
    double    eval_return          = 0.0;
};

struct Checkpoint {
    Config       cfg;
    ActorCritic  agent;
    RunningNorm  obs_norm;
    TrainingInfo info;
};

namespace detail {

// std::fopen, without MSVC's deprecation warning. Other programs may read the file meanwhile
// (fopen_s would lock it, keeping the log out of a spreadsheet while training runs).
inline std::FILE* open_file(const std::string& path, const char* mode) {
#ifdef _MSC_VER
    return _fsopen(path.c_str(), mode, _SH_DENYNO);
#else
    return std::fopen(path.c_str(), mode);
#endif
}

constexpr char     kMagic[8]          = {'D', 'P', 'P', 'P', 'O', '-', 'C', 'K'};
constexpr uint32_t kCheckpointVersion = 1;

inline uint64_t fnv1a(const char* p, size_t n) {
    uint64_t h = 0xCBF29CE484222325ull;
    for (size_t i = 0; i < n; ++i) {
        h ^= static_cast<unsigned char>(p[i]);
        h *= 0x100000001B3ull;
    }
    return h;
}

class Writer {
public:
    template <class T>
    void put(const T& v) {
        static_assert(std::is_trivially_copyable<T>::value, "raw values only");
        bytes.append(reinterpret_cast<const char*>(&v), sizeof v);
    }
    void put_doubles(const std::vector<double>& v) {
        if (!v.empty()) bytes.append(reinterpret_cast<const char*>(v.data()), v.size() * sizeof(double));
    }
    std::string bytes;
};

class Reader {
public:
    Reader(const char* p, size_t n) : p_(p), n_(n) {}
    template <class T>
    bool get(T& v) {
        if (n_ - pos_ < sizeof v) return false;
        std::memcpy(&v, p_ + pos_, sizeof v);
        pos_ += sizeof v;
        return true;
    }
    bool get_doubles(std::vector<double>& v, uint64_t count) {
        if (count > (n_ - pos_) / sizeof(double)) return false;
        v.resize(static_cast<size_t>(count));
        if (count) std::memcpy(v.data(), p_ + pos_, static_cast<size_t>(count) * sizeof(double));
        pos_ += static_cast<size_t>(count) * sizeof(double);
        return true;
    }
    bool get_text(std::string& s, uint32_t len) {
        if (len > n_ - pos_) return false;
        s.assign(p_ + pos_, len);
        pos_ += len;
        return true;
    }

private:
    const char* p_;
    size_t      n_, pos_ = 0;
};

inline bool read_file(const std::string& path, std::string& bytes) {
    std::FILE* f = open_file(path, "rb");
    if (!f) return false;
    bytes.clear();
    char   buf[65536];
    size_t got;
    while ((got = std::fread(buf, 1, sizeof buf, f)) > 0) bytes.append(buf, got);
    const bool ok = !std::ferror(f);
    std::fclose(f);
    return ok;
}

// Replaces `to` by `from`; retries for a while, because on Windows a file that another
// program is reading at that moment cannot be replaced.
inline bool replace_file(const std::string& from, const std::string& to) {
    for (int attempt = 0; attempt < 50; ++attempt) {
        std::remove(to.c_str());
        if (std::rename(from.c_str(), to.c_str()) == 0) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return false;
}

}  // namespace detail

inline std::string checkpoint_bytes(const Checkpoint& ck) {
    detail::Writer w;
    w.bytes.append(detail::kMagic, sizeof detail::kMagic);
    w.put(detail::kCheckpointVersion);
    const std::string text = config_to_text(ck.cfg);
    w.put(static_cast<uint32_t>(text.size()));
    w.bytes += text;

    w.put(static_cast<uint32_t>(ck.agent.obs_dim()));
    w.put(static_cast<uint32_t>(ck.agent.act_dim()));
    w.put(static_cast<uint32_t>(ck.agent.hidden().size()));
    for (int width : ck.agent.hidden()) w.put(static_cast<uint32_t>(width));
    w.put(static_cast<uint64_t>(ck.agent.params.size()));
    w.put_doubles(ck.agent.params);

    const RunningNorm::StateDict norm = ck.obs_norm.state_dict();
    w.put(norm.count);
    w.put(norm.clip);
    w.put(static_cast<uint32_t>(norm.mean.size()));
    w.put_doubles(norm.mean);
    w.put_doubles(norm.var);

    w.put(static_cast<int64_t>(ck.info.global_step));
    w.put(static_cast<int32_t>(ck.info.update));
    w.put(ck.info.wall_seconds);
    w.put(ck.info.eval_success_rate);
    w.put(ck.info.eval_time_to_success);
    w.put(ck.info.eval_return);
    w.put(detail::fnv1a(w.bytes.data(), w.bytes.size()));
    return w.bytes;
}

inline bool checkpoint_from_bytes(const char* data, size_t size, Checkpoint& ck, std::string& error) {
    auto fail = [&](const char* why) {
        error = why;
        return false;
    };
    if (size < sizeof detail::kMagic + 12 || std::memcmp(data, detail::kMagic, sizeof detail::kMagic) != 0)
        return fail("not a policy checkpoint");
    uint64_t stored;
    std::memcpy(&stored, data + size - 8, 8);
    if (stored != detail::fnv1a(data, size - 8)) return fail("the checkpoint is damaged or incomplete");

    detail::Reader r(data + sizeof detail::kMagic, size - sizeof detail::kMagic - 8);
    uint32_t version, text_len;
    if (!r.get(version) || version != detail::kCheckpointVersion) return fail("unsupported checkpoint version");
    std::string text;
    if (!r.get(text_len) || !r.get_text(text, text_len)) return fail("truncated configuration");
    Config cfg;
    if (!config_from_text(text, cfg, error)) return false;

    uint32_t obs_dim, act_dim, layers;
    if (!r.get(obs_dim) || !r.get(act_dim) || !r.get(layers) || layers > 16) return fail("bad network shape");
    std::vector<int> hidden;
    for (uint32_t i = 0; i < layers; ++i) {
        uint32_t width;
        if (!r.get(width) || width < 1 || width > 4096) return fail("bad network shape");
        hidden.push_back(static_cast<int>(width));
    }
    if (obs_dim != static_cast<uint32_t>(kObsDim) || act_dim != static_cast<uint32_t>(cfg.env.act_dim()))
        return fail("the network does not fit the task");
    ActorCritic agent = ActorCritic::with_layout(static_cast<int>(obs_dim), static_cast<int>(act_dim), hidden);
    uint64_t    count;
    if (!r.get(count) || count != agent.params.size() || !r.get_doubles(agent.params, count)) return fail("bad parameters");

    RunningNorm::StateDict norm;
    uint32_t               dim;
    if (!r.get(norm.count) || !r.get(norm.clip) || !r.get(dim) || dim != obs_dim || !r.get_doubles(norm.mean, dim) ||
        !r.get_doubles(norm.var, dim))
        return fail("bad normaliser");

    TrainingInfo info;
    int64_t      step;
    int32_t      update;
    if (!r.get(step) || !r.get(update) || !r.get(info.wall_seconds) || !r.get(info.eval_success_rate) ||
        !r.get(info.eval_time_to_success) || !r.get(info.eval_return))
        return fail("bad training record");
    info.global_step = step;
    info.update      = update;

    ck.cfg   = cfg;
    ck.agent = agent;
    ck.obs_norm.load_state_dict(norm);
    ck.info = info;
    return true;
}

inline bool save_checkpoint(const std::string& path, const Checkpoint& ck, std::string& error) {
    const std::string bytes = checkpoint_bytes(ck);
    const std::string tmp   = path + ".tmp";
    std::FILE*        f     = detail::open_file(tmp, "wb");
    if (!f) {
        error = "cannot write " + tmp;
        return false;
    }
    const bool written = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    const bool closed  = std::fclose(f) == 0;
    if (!written || !closed) {
        std::remove(tmp.c_str());
        error = "cannot write " + tmp;
        return false;
    }
    if (!detail::replace_file(tmp, path)) {
        error = "cannot replace " + path + " (is it open in another program?)";
        return false;
    }
    return true;
}

inline bool load_checkpoint(const std::string& path, Checkpoint& ck, std::string& error) {
    std::string bytes;
    if (!detail::read_file(path, bytes)) {
        error = "cannot read " + path;
        return false;
    }
    return checkpoint_from_bytes(bytes.data(), bytes.size(), ck, error);
}

}  // namespace rl
