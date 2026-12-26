// =============================================================================
//  circuit/network_stages.cpp  -  a neural network as people draw it
// =============================================================================
//  In a file a layer is often taken to pieces: the product with the weights, the addition
//  of the bias, the curve, a change of the shape. For the picture that the lab shows they
//  belong together. A new stage begins where numbers are weighed, where pictures become
//  smaller or larger, and where several ways meet. What only prepares shapes is left out.
// =============================================================================
#include "minds.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace ckt {
namespace {

using Names = std::set<std::string>;

const std::map<std::string, const char*>& curves() {
    static const std::map<std::string, const char*> kAll = {
        {"Relu", "ReLU"}, {"RELU", "ReLU"}, {"RELU6", "ReLU6"}, {"RELU_N1_TO_1", "ReLU1"}, {"LeakyRelu", "leaky ReLU"}, {"LEAKY_RELU", "leaky ReLU"}, {"QLinearLeakyRelu", "leaky ReLU"}, {"PRelu", "PReLU"}, {"PRELU", "PReLU"},
        {"Elu", "ELU"}, {"ELU", "ELU"}, {"Selu", "SELU"}, {"Celu", "CELU"}, {"Gelu", "GELU"}, {"GELU", "GELU"}, {"Sigmoid", "sigmoid"}, {"LOGISTIC", "sigmoid"}, {"QLinearSigmoid", "sigmoid"}, {"HardSigmoid", "hard sigmoid"},
        {"Erf", "GELU"}, {"HardSwish", "hard swish"}, {"HARD_SWISH", "hard swish"}, {"Swish", "swish"}, {"Mish", "Mish"}, {"Tanh", "tanh"}, {"TANH", "tanh"}, {"Softplus", "softplus"}, {"Softsign", "softsign"}, {"Softmax", "softmax"},
        {"SOFTMAX", "softmax"}, {"QLinearSoftmax", "softmax"}, {"LogSoftmax", "log softmax"}, {"LOG_SOFTMAX", "log softmax"}, {"Hardmax", "hardmax"}, {"ThresholdedRelu", "ReLU"}};
    return kAll;
}
const Names kDense = {"Gemm", "MatMul", "FusedGemm", "FusedMatMul", "QGemm", "QLinearMatMul", "MatMulInteger", "MatMulIntegerToFloat", "DynamicQuantizeMatMul", "LinearClassifier", "LinearRegressor", "FULLY_CONNECTED", "BATCH_MATMUL"};
const Names kConv  = {"Conv", "FusedConv", "ConvInteger", "QLinearConv", "ConvTranspose", "CONV_2D", "DEPTHWISE_CONV_2D", "TRANSPOSE_CONV", "CONV_3D"};
const Names kPool  = {"MaxPool", "AveragePool", "LpPool", "GlobalMaxPool", "GlobalAveragePool", "GlobalLpPool", "QLinearAveragePool", "QLinearGlobalAveragePool", "ReduceMean", "ReduceMax", "MAX_POOL_2D", "AVERAGE_POOL_2D", "MEAN", "REDUCE_MAX"};
const Names kMemory = {"LSTM", "GRU", "RNN", "DynamicQuantizeLSTM", "UNIDIRECTIONAL_SEQUENCE_LSTM", "UNIDIRECTIONAL_SEQUENCE_RNN", "BIDIRECTIONAL_SEQUENCE_LSTM", "BIDIRECTIONAL_SEQUENCE_RNN", "SVDF"};
const Names kOwn   = {"Resize", "Upsample", "RESIZE_BILINEAR", "RESIZE_NEAREST_NEIGHBOR", "DepthToSpace", "DEPTH_TO_SPACE", "TreeEnsembleClassifier", "TreeEnsembleRegressor", "TreeEnsemble", "SVMClassifier", "SVMRegressor", "Loop", "Scan", "If"};
// These only give the numbers another shape, or write them down in another way.
const Names kSame  = {"Reshape", "Flatten", "Squeeze", "Unsqueeze", "Identity", "Dropout", "Cast", "CastLike", "QuantizeLinear", "DequantizeLinear", "DynamicQuantizeLinear", "RESHAPE", "SQUEEZE", "EXPAND_DIMS", "QUANTIZE", "DEQUANTIZE", "CAST"};
// These put them into another order, or there are more or fewer of them afterwards.
const Names kMoves = {"Transpose", "TRANSPOSE", "Pad", "PAD", "PADV2", "MIRROR_PAD", "Slice", "SLICE", "STRIDED_SLICE", "Gather", "GATHER", "GatherND", "GATHER_ND", "GatherElements", "Split", "SPLIT", "SPLIT_V", "Expand", "BROADCAST_TO", "Tile", "TILE",
                      "ReduceSum", "ReduceMin", "ReduceProd", "ReduceL1", "ReduceL2", "ReduceLogSum", "ReduceLogSumExp", "ReduceSumSquare", "SUM", "REDUCE_MIN", "REDUCE_PROD", "SpaceToDepth", "SPACE_TO_DEPTH", "PACK", "UNPACK", "REVERSE_V2", "OneHot",
                      "ONE_HOT", "SPACE_TO_BATCH_ND", "BATCH_TO_SPACE_ND", "CenterCropPad", "Compress", "Scatter", "ScatterElements", "ScatterND"};
// And these only read something out of them.
const Names kReads = {"ArgMax", "ArgMin", "ARG_MAX", "ARG_MIN", "TopK", "TOPK_V2", "ArrayFeatureExtractor", "LabelEncoder", "Binarizer", "NonZero", "Equal", "Less", "LessOrEqual", "Greater", "GreaterOrEqual", "Not", "And", "Or", "LESS", "GREATER", "EQUAL"};

// Before anything else many networks bring what comes in to numbers around 0.
const Names kEven  = {"Sub", "Div", "Mul", "Add", "Clip", "SUB", "DIV", "MUL", "ADD", "BatchNormalization", "InstanceNormalization", "LayerNormalization", "MeanVarianceNormalization", "LpNormalization", "Normalizer", "Scaler", "L2_NORMALIZATION"};

bool in(const Names& all, const std::string& s) { return all.count(s) != 0; }

long long product(long long a, long long b) { return static_cast<long long>(std::clamp(static_cast<double>(a) * static_cast<double>(b), 0.0, 1e15)); }  // of sizes that a file may have wrong

std::string times(const Shape& s) {
    std::string r;
    for (long long n : s) r += (r.empty() ? "" : "\xC3\x97") + std::to_string(n);
    return r;
}

class Drawer {
public:
    explicit Drawer(const Network& n) : net_(n), g_(n.graph), at_(g_.ports.size(), -1), order_(g_.ports.size(), -1), same_(g_.ports.size(), -1), maps_(g_.ports.size(), -1), batch_(g_.ports.size(), -1), made_(g_.ports.size(), -1), plain_(g_.ports.size(), 0) {}

    std::vector<Stage> draw() {
        for (size_t k = 0; k < plain_.size(); ++k) plain_[k] = g_.fixed[k] || g_.ports[k].variable;
        for (int i : g_.in) input(i);
        for (size_t k = 0; k < g_.nodes.size(); ++k) node(static_cast<int>(k));
        for (Stage& s : all_) {
            s.units = std::clamp(s.units, 0ll, 1000000000000ll);  // (whatever a damaged file says)
            if (s.from.size() != 1 || s.enters < 0 || (s.what != Stage::Dense && !s.each)) continue;
            const std::vector<Stage::View>& v = all_[static_cast<size_t>(s.from[0])].views;
            s.direct = !v.empty() && order_[static_cast<size_t>(s.enters)] == order_[static_cast<size_t>(v[0].at)];
        }
        for (int o : g_.out)
            if (at_[static_cast<size_t>(o)] >= 0) all_[static_cast<size_t>(at_[static_cast<size_t>(o)])].result = true;
        return std::move(all_);
    }

private:
    const Network&     net_;
    const Graph&       g_;
    std::vector<Stage> all_;
    std::vector<int>   now_;            // of each stage: which numbers it shows
    std::vector<int>   at_;             // of each tensor: the stage that it comes out of; -1: it is no part of the picture
    std::vector<int>   order_, same_;   // two tensors with the same number have the same order, or are the same but for their shape
    std::vector<int>   maps_;           // which of its axes counts the pictures, if it has four of them
    std::vector<int>   batch_;          // and which the samples
    std::vector<int>   made_;           // the layer that it comes from
    std::vector<char>  plain_;          // weights, and what is made of nothing else: shapes, for example
    int                count_ = 0;

    int add(Stage s) {
        all_.push_back(std::move(s)), now_.push_back(-1);
        return static_cast<int>(all_.size()) - 1;
    }
    void show(int stage, int tensor, int maps, bool more = false) {
        Stage::View v;
        v.at = tensor, v.maps = maps, v.batch = batch_[static_cast<size_t>(tensor)];
        Stage& s = all_[static_cast<size_t>(stage)];
        if (!more) s.views.clear();
        s.views.push_back(v);
        now_[static_cast<size_t>(stage)] = same_[static_cast<size_t>(tensor)];
    }
    int usual() const { return net_.lite ? 3 : 1; }
    void input(int i) {
        const auto  t = static_cast<size_t>(i);
        const Port& p = g_.ports[t];
        if (plain_[t]) return;
        Stage s;
        s.what = Stage::Input, s.name = p.name.substr(0, 200);
        maps_[t] = usual();
        if (p.shape.size() == 4 && !net_.lite && p.shape[1] > 4 && p.shape[3] >= 1 && p.shape[3] <= 4) maps_[t] = 3;  // (made by TensorFlow)
        if (p.known && !p.shape.empty()) {
            s.units = p.shape.size() == 4 ? p.shape[static_cast<size_t>(maps_[t])] : 1;
            for (size_t k = 1; p.shape.size() != 4 && k < p.shape.size(); ++k) s.units = product(s.units, p.shape[k]);
            s.units = std::max(0ll, s.units);
        }
        order_[t] = same_[t] = count_++, batch_[t] = 0;
        at_[t]    = add(std::move(s));
        show(at_[t], i, maps_[t]);
    }
    // The weights that stand for a tensor, if there are any: itself, or what it was made of.
    int fixed(int i) const {
        if (i < 0) return -1;
        if (g_.fixed[static_cast<size_t>(i)]) return i;
        const int k = made_[static_cast<size_t>(i)];
        if (k < 0) return -1;
        const Node& n = g_.nodes[static_cast<size_t>(k)];
        return (n.op == "DequantizeLinear" || n.op == "Identity" || n.op == "Cast" || n.op == "DEQUANTIZE") && !n.in.empty() && n.in[0] >= 0 && g_.fixed[static_cast<size_t>(n.in[0])] ? n.in[0] : -1;
    }
    // The scale and the zero of such weights.
    void meaning(const Node& n, Stage& s) const {
        const auto in = [this](const Node& k, size_t i) { return i < k.in.size() && k.in[i] >= 0 && g_.fixed[static_cast<size_t>(k.in[i])] ? k.in[i] : -1; };
        if (n.op == "QGemm" || n.op == "QLinearMatMul") s.scales = in(n, 4), s.zeros = in(n, 5);
        else if (n.op == "MatMulInteger") s.zeros = in(n, 3);
        else if (n.op == "MatMulIntegerToFloat") s.scales = in(n, 3), s.zeros = in(n, 5);
        else if (n.op == "DynamicQuantizeMatMul") s.scales = in(n, 2), s.zeros = in(n, 3);
        for (int i : n.in)
            if (i >= 0 && fixed(i) == s.weights && i != s.weights)
                if (const Node& k = g_.nodes[static_cast<size_t>(made_[static_cast<size_t>(i)])]; k.op == "DequantizeLinear") s.scales = in(k, 1), s.zeros = in(k, 2);
    }
    // What such an input holds: weights, or a constant that is written down in a step of its own.
    const Tensor* constant(const Node& n, size_t i) const {
        if (i >= n.in.size() || n.in[i] < 0) return nullptr;
        if (const int f = fixed(n.in[i]); f >= 0) return &g_.fixed[static_cast<size_t>(f)];
        const int k = made_[static_cast<size_t>(n.in[i])];
        if (k < 0 || g_.nodes[static_cast<size_t>(k)].op != "Constant") return nullptr;
        for (const auto& a : g_.nodes[static_cast<size_t>(k)].with)
            if (a.second.tensor) return &a.second.tensor;
        return nullptr;
    }
    double one(const Node& n, size_t i) const {  // a single number that is fixed; NaN: there is none
        const Tensor* const t = constant(n, i);
        double              x = std::nan("");
        if (t && t->count() == 1) take(t->kind, t->at(), 0, 1, &x);
        return x;
    }
    Shape several(const Node& n, const char* name, size_t i) const {  // whole numbers: of an attribute, or of an input
        if (const auto a = n.with.find(name); a != n.with.end()) return a->second.ints;
        const Tensor* const t = constant(n, i);
        return t ? numbersOf(*t) : Shape();
    }
    static long long whole(const Node& n, const char* name, long long otherwise) {
        const auto a = n.with.find(name);
        return a == n.with.end() ? otherwise : a->second.i;
    }
    double learned(const Node& n) const {
        double sum = 0.0;
        for (size_t i = 0; i < n.in.size(); ++i)
            if (const Tensor* const t = constant(n, i); t && t->kind != Number::I64) sum += static_cast<double>(t->count());
        return n.op == "Clip" || n.op.find("Quantize") != std::string::npos ? 0.0 : sum;
    }
    // The size of a filter, and how far it moves each time.
    std::string filter(const Node& n, int weights) const {
        Shape k, step;
        if (const auto a = n.with.find("kernel_shape"); a != n.with.end()) k = a->second.ints;
        if (const auto a = n.with.find("strides"); a != n.with.end()) step = a->second.ints;
        if (n.lite) {
            if (weights >= 0 && g_.fixed[static_cast<size_t>(weights)].axes() == 4) k = {g_.fixed[static_cast<size_t>(weights)].shape[1], g_.fixed[static_cast<size_t>(weights)].shape[2]};
            else k = {whole(n, "filter_h", 1), whole(n, "filter_w", 1)};
            step = {whole(n, "stride_h", 1), whole(n, "stride_w", 1)};
        } else if (k.empty() && weights >= 0) {
            const Shape& s = g_.fixed[static_cast<size_t>(weights)].shape;
            if (s.size() > 2) k.assign(s.begin() + 2, s.end());
        }
        std::string r = times(k);
        if (std::any_of(step.begin(), step.end(), [](long long x) { return x > 1; }) && step != k) r += ", step " + (step.size() > 1 && step[0] == step[1] ? std::to_string(step[0]) : times(step));
        return r;
    }
    void name(const Node& n, Stage& s, int weights) const {
        const Shape w = weights >= 0 ? g_.fixed[static_cast<size_t>(weights)].shape : Shape();
        if (in(kDense, n.op)) {
            s.name = "Dense";
        } else if (in(kConv, n.op)) {
            const bool back = n.op == "ConvTranspose" || n.op == "TRANSPOSE_CONV", deep = n.op == "DEPTHWISE_CONV_2D" || (whole(n, "group", 1) > 1 && w.size() > 1 && w[1] == 1);
            s.name = (back ? "Transposed conv " : deep ? "Depthwise conv " : "Conv ") + filter(n, weights);
            if (w.size() > (n.lite ? 3u : 2u)) s.units = n.lite ? (n.op == "DEPTHWISE_CONV_2D" ? w[3] : w[0]) : back ? product(w[1], whole(n, "group", 1)) : w[0];
        } else if (in(kPool, n.op)) {
            const bool most = n.op.find("ax") != std::string::npos || n.op.find("MAX") != std::string::npos, all = n.op.find("Global") != std::string::npos || n.op.find("Reduce") != std::string::npos || n.op == "MEAN" || n.op == "REDUCE_MAX";
            s.name = all ? (most ? "Largest of each picture" : "Mean of each picture") : (most ? "Max pool " : "Mean pool ") + filter(n, -1);
        } else if (in(kMemory, n.op)) {
            s.name = n.op.find("LSTM") != std::string::npos ? "LSTM" : n.op.find("GRU") != std::string::npos ? "GRU" : n.op == "SVDF" ? "SVDF" : "RNN";
            if (whole(n, "hidden_size", 0) > 0) s.units = whole(n, "hidden_size", 0);
        } else if (n.op.find("Tree") != std::string::npos) {
            std::set<long long> trees;
            if (const auto a = n.with.find("nodes_treeids"); a != n.with.end()) trees.insert(a->second.ints.begin(), a->second.ints.end());
            s.name = trees.size() > 1 ? std::to_string(trees.size()) + " decision trees" : "Decision tree";
        } else if (n.op.compare(0, 3, "SVM") == 0) {
            s.name = "Support vectors";
        } else if (n.op == "Resize" || n.op == "Upsample" || n.op.compare(0, 6, "RESIZE") == 0) {
            s.name = "Resize";
        } else if (n.op == "Add" || n.op == "ADD" || n.op == "Sum" || n.op == "QLinearAdd" || n.op == "ADD_N") {
            s.name = "Sum";
        } else if (n.op == "Concat" || n.op == "CONCATENATION" || n.op == "QLinearConcat") {
            s.name = "Side by side";
        } else if (n.op == "Mul" || n.op == "MUL" || n.op == "QLinearMul") {
            s.name = "Product";
        } else if (n.op == "Gather" || n.op == "GATHER") {
            s.name = "Embedding";
        } else {
            s.name = n.op.substr(0, 60);
        }
    }
    static const char* fused(const Node& n) {
        switch (n.lite ? whole(n, "activation", 0) : 0) {
            case 1: return "ReLU";
            case 2: return "ReLU1";
            case 3: return "ReLU6";
            case 4: return "tanh";
            default: return "";
        }
    }
    void node(int k) {
        const Node& n = g_.nodes[static_cast<size_t>(k)];
        for (int o : n.out)
            if (o >= 0) made_[static_cast<size_t>(o)] = k;
        std::vector<int> real, from;  // what comes from the inputs, and from which stages
        for (int i : n.in) {
            if (i < 0 || plain_[static_cast<size_t>(i)]) continue;
            const int s = at_[static_cast<size_t>(i)];
            if (s < 0) continue;  // (no layer before this one gives it)
            real.push_back(i);
            if (std::find(from.begin(), from.end(), s) == from.end()) from.push_back(s);
        }
        const bool tells = n.op == "Shape" || n.op == "Size" || n.op == "SHAPE" || n.op == "RANK";
        if (real.empty() || tells) {
            for (int o : n.out)
                if (o >= 0) plain_[static_cast<size_t>(o)] = 1;
            return;
        }
        if (n.op == "DynamicQuantizeLinear")  // (what its whole numbers stand for is no number of the network)
            for (size_t i = 1; i < n.out.size(); ++i)
                if (n.out[i] >= 0) plain_[static_cast<size_t>(n.out[i])] = 1;
        const int  first = n.out.empty() ? -1 : n.out[0];
        const bool looksUp = (n.op == "Gather" || n.op == "GATHER") && !n.in.empty() && plain_[static_cast<size_t>(std::max(0, n.in[0]))];
        // What comes in is shown as it is: where it is changed for the first time, a stage begins too.
        const bool raw     = all_[static_cast<size_t>(from[0])].what == Stage::Input && !in(kSame, n.op) && !in(kMoves, n.op) && !in(kReads, n.op);
        const bool begins  = raw || from.size() > 1 || in(kDense, n.op) || in(kConv, n.op) || in(kPool, n.op) || in(kMemory, n.op) || in(kOwn, n.op) || looksUp;
        if (begins && !in(kReads, n.op)) {
            Stage s;
            s.from = from;
            for (int f : from) s.rank = std::max(s.rank, all_[static_cast<size_t>(f)].rank + 1);
            s.nodes.push_back(k), s.learned = learned(n), s.curve = fused(n);
            int weights = -1;
            for (size_t i = n.in.size(); i-- > 0;)
                if (const int f = fixed(n.in[i]); f >= 0 && g_.fixed[static_cast<size_t>(f)].axes() >= 2) weights = f;
            name(n, s, weights);
            s.what = in(kDense, n.op) ? Stage::Dense : in(kConv, n.op) || in(kPool, n.op) ? Stage::Pictures : in(kMemory, n.op) ? Stage::Memory : Stage::Other;
            if (s.what == Stage::Dense && real.size() > 1) s.name = "Matrix product", s.what = Stage::Other;
            const bool small = raw && s.what == Stage::Other && from.size() == 1 && !in(kOwn, n.op) && !looksUp;
            if (small && in(kEven, n.op)) s.name = "Normalise";
            if (const auto c = curves().find(n.op); small && c != curves().end()) s.name = c->second;
            s.enters = real.size() == 1 ? real[0] : -1, s.each = small;
            if (small && all_[static_cast<size_t>(from[0])].units > 0) s.units = all_[static_cast<size_t>(from[0])].units;
            if (s.what == Stage::Dense && weights >= 0 && g_.fixed[static_cast<size_t>(weights)].axes() == 2) {
                const Shape& w = g_.fixed[static_cast<size_t>(weights)].shape;
                s.weights = weights, s.across = n.op == "FULLY_CONNECTED" || (n.op.find("Gemm") != std::string::npos && whole(n, "transB", 0) != 0);
                s.units   = s.across ? w[0] : w[1];
                meaning(n, s);
            }
            // Of several outputs the first is the one that counts, but of a classifier the second: how likely each class is.
            const bool sorts = n.op.size() > 10 && n.op.compare(n.op.size() - 10, 10, "Classifier") == 0 && n.out.size() > 1 && n.out[1] >= 0;
            const int  counts = sorts ? n.out[1] : first;
            const int  at   = add(std::move(s));
            const bool four = maps_[static_cast<size_t>(real[0])] == 3 && !n.lite && !in(kConv, n.op) && !in(kPool, n.op);
            for (int o : n.out) {
                if (o < 0) continue;
                const auto t = static_cast<size_t>(o);
                at_[t] = at, same_[t] = count_++, order_[t] = small ? order_[static_cast<size_t>(real[0])] : count_++, maps_[t] = in(kMemory, n.op) ? -1 : small ? maps_[static_cast<size_t>(real[0])] : four ? 3 : usual();
                batch_[t] = !in(kMemory, n.op) ? batch_[static_cast<size_t>(real[0])] : n.lite || whole(n, "layout", 0) != 0 ? 0 : 2;
            }
            if (counts >= 0) {
                show(at, counts, maps_[static_cast<size_t>(counts)]);
                Stage& made = all_[static_cast<size_t>(at)];
                if (made.units == 0) made.units = known(counts);
                scales(n, made.views[0]);
            }
            return;
        }
        // A small step: it belongs to the stage before it.
        const int   at     = from[0], i = real[0];
        const auto  t      = static_cast<size_t>(i);
        Stage&      s      = all_[static_cast<size_t>(at)];
        const bool  same   = in(kSame, n.op), moves = in(kMoves, n.op), reads = in(kReads, n.op), current = same_[t] == now_[static_cast<size_t>(at)];
        s.nodes.push_back(k), s.learned += learned(n);
        for (int o : n.out) {
            if (o < 0) continue;
            const auto to = static_cast<size_t>(o);
            at_[to]    = at;
            maps_[to]  = maps_[t], batch_[to] = batchAfter(n, batch_[t]);
            order_[to] = moves || reads ? count_++ : order_[t];
            same_[to]  = same ? same_[t] : count_++;
        }
        if (first < 0) return;
        if (n.op == "Transpose" || n.op == "TRANSPOSE") {
            const Shape by = several(n, "perm", 1);
            for (size_t a = 0; a < by.size() && by.size() == 4; ++a)
                if (by[a] == maps_[t]) maps_[static_cast<size_t>(first)] = static_cast<int>(a);
            for (size_t a = 0; a < by.size(); ++a)
                if (by[a] == batch_[t]) batch_[static_cast<size_t>(first)] = static_cast<int>(a);
        } else if ((n.op == "Reshape" || n.op == "Unsqueeze") && !n.lite) {
            maps_[static_cast<size_t>(first)] = usual();
        }
        if (reads || !current) return;
        if (const auto c = curves().find(n.op); c != curves().end() && s.curve.empty()) s.curve = c->second;
        if (s.name == "Matrix product" && s.curve == "softmax") s.name = "Attention";
        if (n.op == "Clip") {
            const auto   least = n.with.find("min"), most = n.with.find("max");
            const double a = least != n.with.end() ? least->second.f : one(n, 1), b = most != n.with.end() ? most->second.f : one(n, 2);
            if (s.curve.empty()) s.curve = a == 0.0 && b == 6.0 ? "ReLU6" : a == 0.0 && !(b < 1e30) ? "ReLU" : "clipped";
        }
        const bool whole = n.op == "QuantizeLinear" || n.op == "DynamicQuantizeLinear" || n.op == "Cast" || n.op == "CAST";  // (numbers that do not tell what they stand for)
        if (same && !whole) show(at, first, maps_[static_cast<size_t>(first)], true);
        else if (!same && s.what != Stage::Input) show(at, first, maps_[static_cast<size_t>(first)]);
        if (moves && s.what != Stage::Input) s.units = known(first);
    }
    // Where the axis of the samples is after a step that changes the shape.
    int batchAfter(const Node& n, int b) const {
        if (b < 0 || in(kReads, n.op)) return -1;
        if (n.op == "Reshape" || n.op == "RESHAPE" || n.op == "Flatten") return b == 0 ? 0 : -1;
        const bool less = n.op == "Squeeze" || n.op == "SQUEEZE", more = n.op == "Unsqueeze" || n.op == "EXPAND_DIMS";
        if (!less && !more) return b;
        Shape axes = several(n, "axes", 1);
        if (axes.empty()) return -1;
        std::sort(axes.begin(), axes.end());
        int to = b;
        for (long long a : axes) {
            if (a < 0) return -1;
            if (more ? a <= to : a < b) to += more ? 1 : -1;
        }
        return to;
    }
    long long known(int tensor) const {
        const Port& p = g_.ports[static_cast<size_t>(tensor)];
        if (!p.known || p.shape.size() < 2) return 0;
        long long n = 1;
        if (p.shape.size() == 4) n = p.shape[static_cast<size_t>(std::max(0, maps_[static_cast<size_t>(tensor)]))];
        else
            for (size_t k = 1; k < p.shape.size(); ++k) n = product(n, p.shape[k]);
        return std::max(0ll, n);
    }
    // Some layers of an .onnx tell with what their whole numbers are to be multiplied.
    void scales(const Node& n, Stage::View& v) const {
        const size_t at = n.op == "QLinearConv" || n.op == "QLinearMatMul" || n.op == "QLinearAdd" || n.op == "QLinearMul" ? 6 : n.op == "QLinearGlobalAveragePool" || n.op == "QLinearAveragePool" ? 3 : 0;
        if (!at) return;
        const double scale = one(n, at), zero = one(n, at + 1);
        if (scale > 0.0) v.scale = scale, v.zero = zero == zero ? zero : 0.0;
    }
};

}  // namespace

std::vector<Stage> stagesOf(const Network& n) { return Drawer(n).draw(); }

std::vector<float> weightsOf(const Network& n, const Stage& s) {
    if (s.weights < 0) return {};
    const Tensor& t = n.graph.fixed[static_cast<size_t>(s.weights)];
    if (!t || t.axes() != 2) return {};
    const auto          out = static_cast<size_t>(t.shape[s.across ? 0 : 1]), in = static_cast<size_t>(t.shape[s.across ? 1 : 0]);
    std::vector<double> scale, zero, x(in);
    const auto          list = [&n](int at, std::vector<double>& to) {
        if (at < 0) return;
        const Tensor& f = n.graph.fixed[static_cast<size_t>(at)];
        to.resize(static_cast<size_t>(f.count()));
        take(f.kind, f.at(), sizeOf(f.kind), to.size(), to.data());
    };
    const Port& p = n.graph.ports[static_cast<size_t>(s.weights)];
    scale.assign(p.scale.begin(), p.scale.end());
    for (const long long z : p.zero) zero.push_back(static_cast<double>(z));
    list(s.scales, scale), list(s.zeros, zero);
    const auto         of = [](const std::vector<double>& all, size_t k, double otherwise) { return all.empty() ? otherwise : all[k < all.size() ? k : 0]; };
    std::vector<float> r(out * in);
    const long long    size = sizeOf(t.kind), row = s.across ? static_cast<long long>(in) * size : size, step = s.across ? size : static_cast<long long>(out) * size;
    for (size_t k = 0; k < out; ++k) {
        take(t.kind, t.at() + static_cast<long long>(k) * row, step, in, x.data());
        const double by = of(scale, k, 1.0), from = of(zero, k, 0.0);
        for (size_t i = 0; i < in; ++i) r[k * in + i] = static_cast<float>((x[i] - from) * by);
    }
    return r;
}
void numbersAt(const Network& n, const Stage::View& v, const Tensor& t, long long from, long long step, size_t many, double* to) {
    const long long size = sizeOf(t.kind);
    take(t.kind, t.at() + from * size, step * size, many, to);
    const Port&  p     = n.graph.ports[static_cast<size_t>(v.at)];
    const double scale = v.scale > 0.0 ? v.scale : p.scale.empty() ? 1.0 : static_cast<double>(p.scale[0]), zero = v.scale > 0.0 ? v.zero : p.zero.empty() ? 0.0 : static_cast<double>(p.zero[0]);
    if (scale == 1.0 && zero == 0.0) return;
    for (size_t i = 0; i < many; ++i) to[i] = (to[i] - zero) * scale;
}

void Mind::look() {
    watched = true;
    if (shown || !net) return;
    stages             = stagesOf(*net);
    const auto needed  = std::make_shared<std::vector<char>>(net->graph.ports.size(), '\0');
    for (const Stage& s : stages)
        for (const Stage::View& v : s.views) (*needed)[static_cast<size_t>(v.at)] = 1;
    for (const Stage& s : stages)
        if (s.direct) (*needed)[static_cast<size_t>(s.enters)] = 1;
    shown = needed;
}

}  // namespace ckt
