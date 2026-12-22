// =============================================================================
//  rl/export.hpp  -  a trained policy in portable files: ONNX and JSON
// =============================================================================
//  ppo_train export writes two files for a checkpoint:
//
//    <name>.onnx  The policy as an ONNX model (opset 13, float32) for any ONNX
//                 runtime. In: "observation" [N, 6], as the environment gives
//                 it; the normaliser is part of the graph. Out: "action"
//                 [N, motors] in [-1, 1] (the most likely action, which the
//                 trained policy runs), "value" [N, 1] (the critic) and
//                 "action_mean" [N, motors] (before clipping). The tensors are
//                 named as in a PyTorch ActorCritic (actor_mean.0.weight, ...),
//                 and the metadata says what the numbers mean.
//    <name>.json  Everything, in plain text: every parameter by its PyTorch
//                 name (weights [out][in], as torch.nn.Linear), the
//                 normaliser's statistics, the motors and their torque limits,
//                 the LQR of a handover policy (gain, cost matrix, region), the
//                 training configuration, and worked examples: states with the
//                 outputs computed here, to check a reimplementation against.
//                 Numbers are written so that they read back exactly.
//
//  The ONNX file is encoded by hand below (protocol buffers, the few message
//  types ONNX needs); no libraries. check_export.py checks both files with
//  NumPy, onnxruntime and PyTorch.
// =============================================================================
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "checkpoint.hpp"
#include "lqr.hpp"

namespace rl {

// ---- Protocol buffers: the wire format, as much as an ONNX model needs ----------------------
namespace pb {

class Message {
public:
    const std::string& bytes() const { return b_; }
    Message& varint_field(int field, uint64_t v) {
        key(field, 0);
        varint(v);
        return *this;
    }
    Message& bytes_field(int field, const std::string& s) {
        key(field, 2);
        varint(s.size());
        b_ += s;
        return *this;
    }
    Message& message_field(int field, const Message& m) { return bytes_field(field, m.b_); }

private:
    std::string b_;
    void key(int field, int wire) { varint(static_cast<uint64_t>(field) << 3 | static_cast<uint64_t>(wire)); }
    void varint(uint64_t v) {
        while (v >= 0x80) {
            b_ += static_cast<char>((v & 0x7F) | 0x80);
            v >>= 7;
        }
        b_ += static_cast<char>(v);
    }
};

// Little-endian bytes of float32 values (ONNX raw_data).
inline std::string float_bytes(const std::vector<float>& values) {
    std::string raw;
    raw.reserve(values.size() * 4);
    for (const float f : values) {
        uint32_t u;
        std::memcpy(&u, &f, 4);
        for (int i = 0; i < 4; ++i) raw += static_cast<char>((u >> (8 * i)) & 0xFF);
    }
    return raw;
}

}  // namespace pb

// ---- ONNX messages (field numbers from onnx/onnx.proto) ---------------------------------------
namespace onnx {

constexpr int kFloat     = 1;   // TensorProto.DataType.FLOAT
constexpr int kAttrInt   = 2;   // AttributeProto.AttributeType.INT
constexpr int kIrVersion = 7;   // the first IR version for opset 13
constexpr int kOpset     = 13;

// TensorProto: dims 1, data_type 2, name 8, raw_data 9.
inline pb::Message tensor(const std::string& name, const std::vector<int64_t>& dims, const std::vector<float>& data) {
    pb::Message t;
    for (const int64_t d : dims) t.varint_field(1, static_cast<uint64_t>(d));
    t.varint_field(2, kFloat).bytes_field(8, name).bytes_field(9, pb::float_bytes(data));
    return t;
}

// ValueInfoProto (name 1, type 2) of a float tensor; a dimension of -1 is the batch, "N".
inline pb::Message value_info(const std::string& name, const std::vector<int64_t>& dims) {
    pb::Message shape;  // TensorShapeProto: dim 1 (dim_value 1, dim_param 2)
    for (const int64_t d : dims) {
        pb::Message dim;
        if (d < 0) dim.bytes_field(2, "N");
        else dim.varint_field(1, static_cast<uint64_t>(d));
        shape.message_field(1, dim);
    }
    pb::Message tensor_type;  // TypeProto.Tensor: elem_type 1, shape 2
    tensor_type.varint_field(1, kFloat).message_field(2, shape);
    pb::Message type;  // TypeProto: tensor_type 1
    type.message_field(1, tensor_type);
    pb::Message info;
    info.bytes_field(1, name).message_field(2, type);
    return info;
}

// NodeProto: input 1, output 2, name 3, op_type 4, attribute 5 (AttributeProto: name 1, i 3, type 20).
inline pb::Message node(const std::string& op, const std::vector<std::string>& inputs, const std::string& output,
                        const std::string& name, const char* int_attr = nullptr, int64_t value = 0) {
    pb::Message n;
    for (const std::string& in : inputs) n.bytes_field(1, in);
    n.bytes_field(2, output).bytes_field(3, name).bytes_field(4, op);
    if (int_attr) {
        pb::Message a;
        a.bytes_field(1, int_attr).varint_field(3, static_cast<uint64_t>(value)).varint_field(20, kAttrInt);
        n.message_field(5, a);
    }
    return n;
}

}  // namespace onnx

// ---- JSON writing -------------------------------------------------------------------------------
namespace json {

// The shortest decimal form that reads back as exactly v; null for inf and nan, which JSON lacks.
inline std::string number(double v) {
    if (!std::isfinite(v)) return "null";
    char buf[40];
    for (int digits = 15; digits <= 17; ++digits) {
        std::snprintf(buf, sizeof buf, "%.*g", digits, v);
        if (std::strtod(buf, nullptr) == v) break;
    }
    return buf;
}

inline std::string string(const std::string& s) {
    std::string out = "\"";
    for (const char ch : s) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += ch;
        } else if (c == '\n') {
            out += "\\n";
        } else if (c == '\t') {
            out += "\\t";
        } else if (c < 0x20) {
            char buf[8];
            std::snprintf(buf, sizeof buf, "\\u%04x", c);
            out += buf;
        } else {
            out += ch;
        }
    }
    return out + "\"";
}

inline std::string array(const std::vector<double>& v) {
    std::string out = "[";
    for (size_t i = 0; i < v.size(); ++i) out += (i ? ", " : "") + number(v[i]);
    return out + "]";
}

inline std::string strings(const std::vector<std::string>& v) {
    std::string out = "[";
    for (size_t i = 0; i < v.size(); ++i) out += (i ? ", " : "") + string(v[i]);
    return out + "]";
}

// Objects and arrays over several lines, indented by two spaces a level.
class Writer {
public:
    // An object or array, as a member (key) or as an element of an array (no key).
    Writer& open_object(const std::string& key = "") { return open(key, '{', '}'); }
    Writer& open_array(const std::string& key = "") { return open(key, '[', ']'); }
    Writer& close() {
        const Level level = levels_.back();
        levels_.pop_back();
        if (level.filled) out_ += "\n" + std::string(2 * levels_.size(), ' ');
        out_ += level.closing;
        return *this;
    }
    // A member or element that is already JSON text.
    Writer& value(const std::string& key, const std::string& json_text) {
        item(key);
        out_ += json_text;
        return *this;
    }
    Writer& text(const std::string& key, const std::string& s) { return value(key, string(s)); }
    Writer& num(const std::string& key, double v) { return value(key, number(v)); }
    // A matrix, one row a line.
    Writer& matrix(const std::string& key, const std::vector<std::vector<double>>& rows) {
        open_array(key);
        for (const auto& r : rows) value("", array(r));
        return close();
    }
    std::string str() const { return out_ + "\n"; }

private:
    struct Level {
        char closing;
        bool filled;
    };
    std::string        out_;
    std::vector<Level> levels_;

    Writer& open(const std::string& key, char opening, char closing) {
        item(key);
        out_ += opening;
        levels_.push_back({closing, false});
        return *this;
    }
    void item(const std::string& key) {
        if (!levels_.empty()) {
            if (levels_.back().filled) out_ += ",";
            levels_.back().filled = true;
            out_ += "\n" + std::string(2 * levels_.size(), ' ');
        }
        if (!key.empty()) out_ += string(key) + ": ";
    }
};

}  // namespace json

// ---- The policy, as the exported files describe it -----------------------------------------------
namespace exported {

// PyTorch's name for layer l of an MLP: nn.Sequential(Linear, Tanh, Linear, Tanh, Linear).
inline std::string layer_name(const char* net, size_t l) { return std::string(net) + "." + std::to_string(2 * l); }

// A layer's weights as torch.nn.Linear keeps them: [out][in].
inline std::vector<std::vector<double>> weight_rows(const ActorCritic& ac, const Layer& ly) {
    std::vector<std::vector<double>> w(static_cast<size_t>(ly.out), std::vector<double>(static_cast<size_t>(ly.in)));
    for (int o = 0; o < ly.out; ++o)
        for (int i = 0; i < ly.in; ++i)
            w[static_cast<size_t>(o)][static_cast<size_t>(i)] = ac.params[ly.w + static_cast<size_t>(i) * static_cast<size_t>(ly.out) + static_cast<size_t>(o)];
    return w;
}

inline std::vector<double> bias(const ActorCritic& ac, const Layer& ly) {
    const auto first = ac.params.begin() + static_cast<std::ptrdiff_t>(ly.b);
    return std::vector<double>(first, first + ly.out);
}

inline std::string layers_text(const Mlp& net) {
    std::string s;
    for (size_t l = 0; l < net.layers.size(); ++l) {
        s += (l ? ", " : "") + std::string("Linear(") + std::to_string(net.layers[l].in) + ", " + std::to_string(net.layers[l].out) + ")";
        if (l + 1 < net.layers.size()) s += ", Tanh";
    }
    return s;
}

inline std::vector<std::string> motor_names(const EnvConfig& e) {
    switch (e.actuation) {
    case Actuation::Shoulder: return {"shoulder"};
    case Actuation::Elbow: return {"elbow"};
    default: return {"shoulder", "elbow"};
    }
}

inline std::vector<double> torque_limits(const EnvConfig& e) {
    switch (e.actuation) {
    case Actuation::Shoulder: return {e.torque1};
    case Actuation::Elbow: return {e.torque2};
    default: return {e.torque1, e.torque2};
    }
}

inline std::string join(const std::vector<std::string>& v, const char* sep) {
    std::string s;
    for (size_t i = 0; i < v.size(); ++i) s += (i ? sep : "") + v[i];
    return s;
}

inline std::string numbers_text(const std::vector<double>& v) {
    std::vector<std::string> s;
    for (const double x : v) s.push_back(json::number(x));
    return join(s, ", ");
}

constexpr const char* kObservation =
    "cos th1, sin th1, cos th2, sin th2, w1, w2: th1 and th2 are the angles of arm 1 and arm 2 from hanging "
    "straight down, counterclockwise positive, each measured from the vertical (not arm 2 relative to arm 1); "
    "w1 and w2 are their angular velocities in rad/s";
constexpr const char* kMotors =
    "shoulder: a torque on arm 1 from the fixed base; elbow: a torque on arm 2 from arm 1, which feels the "
    "opposite torque; counterclockwise positive";

// The policy's outputs for one state, computed as the environment and the simulator do.
struct Example {
    dp::State           state;
    double              obs[kObsDim];
    std::vector<double> action_mean, action;
    double              value = 0.0;
};

inline Example example(const Checkpoint& ck, const dp::State& s) {
    Example                ex;
    ActorCritic::Workspace ws;
    Mat                    obs(1, kObsDim), nobs, mean;
    std::vector<double>    value;
    ex.state = s;
    observe(s, ex.obs);
    std::copy(ex.obs, ex.obs + kObsDim, obs.row(0));
    ck.obs_norm.normalize(obs, nobs);
    ck.agent.act(nobs, mean, ws);
    ck.agent.get_value(nobs, value, ws);
    double clipped[ActorCritic::kMaxActions] = {};
    clip_action(ck.cfg.env, mean.row(0), clipped);
    ex.action_mean.assign(mean.row(0), mean.row(0) + ck.agent.act_dim());
    ex.action.assign(clipped, clipped + ck.agent.act_dim());
    ex.value = value[0];
    return ex;
}

// Hanging, upright, and random states, the same for every export.
inline std::vector<dp::State> example_states() {
    std::vector<dp::State> states(2);
    states[1].th1 = states[1].th2 = dp::kPi;
    Rng rng(0xE4407u);
    for (int i = 0; i < 6; ++i) {
        dp::State s;
        s.th1 = rng.uniform(-dp::kPi, dp::kPi);
        s.th2 = rng.uniform(-dp::kPi, dp::kPi);
        s.w1  = rng.uniform(-4.0, 4.0);
        s.w2  = rng.uniform(-4.0, 4.0);
        states.push_back(s);
    }
    return states;
}

}  // namespace exported

// ---- The two files ------------------------------------------------------------------------------

// The ONNX model (see the top of this file). source: the checkpoint's file name, for the metadata.
inline std::string policy_onnx(const Checkpoint& ck, const std::string& source) {
    const ActorCritic& ac  = ck.agent;
    const EnvConfig&   e   = ck.cfg.env;
    const int          obs = ac.obs_dim(), act = ac.act_dim();
    pb::Message        graph;
    std::vector<pb::Message> inits;

    // The normaliser: clip((observation - mean) / sqrt(var + eps), -clip, clip).
    std::vector<float> mean(static_cast<size_t>(obs)), sd(static_cast<size_t>(obs));
    for (size_t j = 0; j < mean.size(); ++j) {
        mean[j] = static_cast<float>(ck.obs_norm.mean()[j]);
        sd[j]   = static_cast<float>(std::sqrt(ck.obs_norm.var()[j] + RunningNorm::epsilon()));
    }
    inits.push_back(onnx::tensor("obs_norm.mean", {obs}, mean));
    inits.push_back(onnx::tensor("obs_norm.std", {obs}, sd));
    inits.push_back(onnx::tensor("obs_norm.low", {}, {static_cast<float>(-ck.obs_norm.clip())}));
    inits.push_back(onnx::tensor("obs_norm.high", {}, {static_cast<float>(ck.obs_norm.clip())}));
    graph.message_field(1, onnx::node("Sub", {"observation", "obs_norm.mean"}, "obs_centered", "normalize.sub"));
    graph.message_field(1, onnx::node("Div", {"obs_centered", "obs_norm.std"}, "obs_scaled", "normalize.div"));
    graph.message_field(1, onnx::node("Clip", {"obs_scaled", "obs_norm.low", "obs_norm.high"}, "obs_normalized", "normalize.clip"));

    // Linear layers as Gemm (weights [out][in], transB = 1), tanh between them.
    auto mlp = [&](const Mlp& net, const char* prefix, const std::string& output) {
        std::string x = "obs_normalized";
        for (size_t l = 0; l < net.layers.size(); ++l) {
            const Layer&       ly   = net.layers[l];
            const std::string  name = exported::layer_name(prefix, l);
            std::vector<float> w, b;
            for (const auto& row : exported::weight_rows(ac, ly))
                for (const double v : row) w.push_back(static_cast<float>(v));
            for (const double v : exported::bias(ac, ly)) b.push_back(static_cast<float>(v));
            inits.push_back(onnx::tensor(name + ".weight", {ly.out, ly.in}, w));
            inits.push_back(onnx::tensor(name + ".bias", {ly.out}, b));
            const bool        last = l + 1 == net.layers.size();
            const std::string y    = last ? output : name;
            graph.message_field(1, onnx::node("Gemm", {x, name + ".weight", name + ".bias"}, y, name, "transB", 1));
            if (!last) {  // the Tanh after it is layer 2l + 1 of the nn.Sequential
                x = std::string(prefix) + "." + std::to_string(2 * l + 1);
                graph.message_field(1, onnx::node("Tanh", {y}, x, x));
            }
        }
    };
    mlp(ac.actor_net(), "actor_mean", "action_mean");
    inits.push_back(onnx::tensor("action.low", {}, {-1.0f}));
    inits.push_back(onnx::tensor("action.high", {}, {1.0f}));
    graph.message_field(1, onnx::node("Clip", {"action_mean", "action.low", "action.high"}, "action", "action.clip"));
    mlp(ac.critic_net(), "critic", "value");

    graph.bytes_field(2, "double_pendulum_policy");
    for (const pb::Message& t : inits) graph.message_field(5, t);
    graph.bytes_field(10, "PPO policy for the double pendulum: observation -> action (one value per motor in [-1, 1]), "
                          "value and action_mean. The metadata says what the numbers mean.");
    graph.message_field(11, onnx::value_info("observation", {-1, obs}));
    graph.message_field(12, onnx::value_info("action", {-1, act}));
    graph.message_field(12, onnx::value_info("value", {-1, 1}));
    graph.message_field(12, onnx::value_info("action_mean", {-1, act}));

    // What the numbers mean, as metadata (ModelProto.metadata_props: key 1, value 2).
    std::vector<std::pair<std::string, std::string>> meta = {
        {"observation", exported::kObservation},
        {"action", "one value per motor in [-1, 1]; the motor torque is action x torque_limit [N m], held for control_dt"},
        {"motors", exported::join(exported::motor_names(e), ", ") + " (" + exported::kMotors + ")"},
        {"torque_limits", exported::numbers_text(exported::torque_limits(e))},
        {"control_dt", json::number(e.control_dt)},
        {"log_std", exported::numbers_text(std::vector<double>(ac.log_std(), ac.log_std() + act))},
        {"source", source},
        {"training_steps", std::to_string(ck.info.global_step)},
        {"lqr_handover", e.lqr_handover ? "true: near the top an LQR controller takes over, which is not in this graph; "
                                          "the .json file has its gain and the rule"
                                        : "false"},
        {"config", config_to_text(ck.cfg)},
    };
    pb::Message model;
    model.varint_field(1, onnx::kIrVersion);
    model.bytes_field(2, "ppo_train").bytes_field(3, "1").varint_field(5, 1);
    model.bytes_field(6, "Double pendulum swing-up and balance, trained with PPO (written from scratch in C++). From " + source + ".");
    model.message_field(7, graph);
    pb::Message opset;
    opset.bytes_field(1, "").varint_field(2, onnx::kOpset);
    model.message_field(8, opset);
    for (const auto& kv : meta) {
        pb::Message entry;
        entry.bytes_field(1, kv.first).bytes_field(2, kv.second);
        model.message_field(14, entry);
    }
    return model.bytes();
}

// The JSON file (see the top of this file).
inline std::string policy_json(const Checkpoint& ck, const std::string& source) {
    const ActorCritic& ac = ck.agent;
    const EnvConfig&   e  = ck.cfg.env;
    const int          act = ac.act_dim();
    json::Writer       w;
    w.open_object();
    w.text("format", "double pendulum PPO policy, exported by ppo_train");
    w.num("format_version", 1);
    w.text("source", source);

    w.open_object("training");
    w.num("steps", static_cast<double>(ck.info.global_step));
    w.num("updates", ck.info.update);
    w.num("seconds", ck.info.wall_seconds);
    w.value("eval_success_rate", ck.info.eval_success_rate >= 0.0 ? json::number(ck.info.eval_success_rate) : "null");
    w.value("eval_time_to_success", ck.info.eval_time_to_success >= 0.0 ? json::number(ck.info.eval_time_to_success) : "null");
    w.num("eval_return", ck.info.eval_return);
    w.text("note", "eval_*: the evaluation that picked this policy during training (eval-episodes starts from hanging)");
    w.close();

    w.open_object("observation");
    w.num("size", kObsDim);
    w.value("names", json::strings({"cos th1", "sin th1", "cos th2", "sin th2", "w1", "w2"}));
    w.text("meaning", exported::kObservation);
    w.close();

    w.open_object("normalizer");
    w.text("formula", "clip((observation - mean) / sqrt(var + epsilon), -clip, clip)");
    w.value("mean", json::array(ck.obs_norm.mean()));
    w.value("var", json::array(ck.obs_norm.var()));
    w.num("count", ck.obs_norm.count());
    w.num("epsilon", RunningNorm::epsilon());
    w.num("clip", ck.obs_norm.clip());
    w.close();

    w.open_object("network");
    w.text("actor_mean", exported::layers_text(ac.actor_net()));
    w.text("critic", exported::layers_text(ac.critic_net()));
    w.text("actor_logstd", "log standard deviation of the Gaussian policy, shape [1, motors]");
    w.value("hidden", json::array(std::vector<double>(ac.hidden().begin(), ac.hidden().end())));
    w.text("weights", "as torch.nn.Linear: weight [out][in], y = x weight^T + bias");
    w.text("pytorch", "the parameters load into an ActorCritic(nn.Module) with nn.Sequential members actor_mean and critic "
                      "and an nn.Parameter actor_logstd: model.load_state_dict({k: torch.tensor(v) for k, v in parameters.items()})");
    w.close();

    w.open_object("parameters");
    auto layers = [&](const Mlp& net, const char* prefix) {
        for (size_t l = 0; l < net.layers.size(); ++l) {
            const std::string name = exported::layer_name(prefix, l);
            w.matrix(name + ".weight", exported::weight_rows(ac, net.layers[l]));
            w.value(name + ".bias", json::array(exported::bias(ac, net.layers[l])));
        }
    };
    layers(ac.actor_net(), "actor_mean");
    w.matrix("actor_logstd", {std::vector<double>(ac.log_std(), ac.log_std() + act)});
    layers(ac.critic_net(), "critic");
    w.close();

    w.open_object("action");
    w.num("size", act);
    w.value("motors", json::strings(exported::motor_names(e)));
    w.value("torque_limits", json::array(exported::torque_limits(e)));
    w.num("control_dt", e.control_dt);
    w.text("formula", "action = clip(actor_mean(normalized observation), -1, 1); torque = action x torque_limit [N m], "
                      "held for control_dt");
    w.text("motors_meaning", exported::kMotors);
    w.close();

    std::shared_ptr<const Balancer> lqr;
    if (!e.lqr_handover) {
        w.value("lqr", "null");
    } else {
        lqr = Balancer::for_task(e);
        w.open_object("lqr");
        w.value("handover", "true");
        if (!lqr->ok()) {
            w.value("designed", "false");
            w.text("note", "no LQR controller could be designed for this pendulum: the network acts alone");
        } else {
            w.value("designed", "true");
            w.text("rule", lqr->lookahead_seconds() > 0.0 ? "look-ahead" : "region");
            w.num("lookahead_seconds", lqr->lookahead_seconds());
            w.text("state", "x = (e1, e2, w1, w2): e = angle of an arm from upright, remainder(th - pi, 2 pi), in [-pi, pi]");
            w.text("action", "clip(-K x, -1, 1), one value per motor, scaled like the policy's action");
            std::vector<std::vector<double>> K, P;
            for (int i = 0; i < lqr->act_dim(); ++i) K.emplace_back(lqr->K()[static_cast<size_t>(i)].begin(), lqr->K()[static_cast<size_t>(i)].end());
            for (const auto& row : lqr->P()) P.emplace_back(row.begin(), row.end());
            w.matrix("K", K);
            w.matrix("P", P);
            w.text("cost", "V(x) = x^T P x");
            w.num("region_threshold", lqr->threshold());
            w.num("hold_factor", Balancer::kHold);
            w.text("region_rule", "the LQR takes over when V <= region_threshold, and keeps the motors while V <= hold_factor x region_threshold");
            w.text("lookahead_rule",
                   "the LQR takes over where the LQR alone, simulated from the current state for lookahead_seconds "
                   "with the pendulum's physics, brings V below region_threshold / 1000 before an arm falls more than "
                   "90 deg from upright or turns faster than max-speed; it keeps the motors while V stays at most the "
                   "highest V of that simulation, and beyond that looks again");
            w.text("note", "the ONNX model holds only the network. The LQR's action and its region rule are the few lines above; the look-ahead rule also simulates the pendulum, whose parameters are in config");
        }
        w.close();
    }

    w.open_array("examples");
    for (const dp::State& s : exported::example_states()) {
        const exported::Example ex = exported::example(ck, s);
        w.open_object();
        w.value("state", json::array({s.th1, s.th2, s.w1, s.w2}));
        w.value("observation", json::array(std::vector<double>(ex.obs, ex.obs + kObsDim)));
        w.value("action", json::array(ex.action));
        w.value("action_mean", json::array(ex.action_mean));
        w.num("value", ex.value);
        if (lqr && lqr->ok()) {
            double u[kMaxAct] = {};
            lqr->act(s, u);
            w.num("lqr_cost", lqr->cost(s));
            w.value("lqr_action", json::array(std::vector<double>(u, u + lqr->act_dim())));
        }
        w.close();
    }
    w.close();

    w.open_object("config");
    for (const Option& o : config_options()) {
        const std::string v = o.get(ck.cfg);
        char*             end = nullptr;
        const double      d   = std::strtod(v.c_str(), &end);
        if (v == "true" || v == "false") w.value(o.name, v);
        else if (!v.empty() && end && *end == '\0' && std::isfinite(d)) w.num(o.name, d);
        else w.text(o.name, v);
    }
    w.close();
    w.close();
    return w.str();
}

struct ExportedFiles {
    std::string onnx_path, json_path;
    size_t      onnx_bytes = 0, json_bytes = 0;
};

// Writes <base>.onnx and <base>.json. source: the checkpoint's file name, for the files' records.
inline bool export_policy(const Checkpoint& ck, const std::string& source, const std::string& base, ExportedFiles& files,
                          std::string& error) {
    const std::string onnx_bytes = policy_onnx(ck, source), json_text = policy_json(ck, source);
    files.onnx_path              = base + ".onnx";
    files.json_path              = base + ".json";
    auto write = [&](const std::string& path, const std::string& bytes) {
        std::FILE* f = detail::open_file(path, "wb");  // as the checkpoints: no MSVC deprecation warning
        if (!f) {
            error = "cannot write " + path;
            return false;
        }
        const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
        if (std::fclose(f) != 0 || !ok) {
            error = "cannot write " + path;
            return false;
        }
        return true;
    };
    if (!write(files.onnx_path, onnx_bytes) || !write(files.json_path, json_text)) return false;
    files.onnx_bytes = onnx_bytes.size();
    files.json_bytes = json_text.size();
    return true;
}

}  // namespace rl
