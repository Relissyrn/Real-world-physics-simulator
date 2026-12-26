// =============================================================================
//  circuit/network.cpp  -  running a neural network
// =============================================================================
//  The layers are run one after the other, and a tensor that no later one needs is given
//  back at once. Each layer counts what it had to do. From that comes the time that a real
//  board would have needed: see networkPace() at the end.
// =============================================================================
#include "network.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace ckt {
namespace {

constexpr double kMostBytes = 5e8;  // that a tensor may have
constexpr size_t kMostHeld  = 1000000000;  // bytes that all of them may have at the same time
constexpr size_t kManyAxes  = 32;   // and more of them nobody needs

std::string shapeOf(const Shape& s) {
    std::string r = "{";
    for (size_t k = 0; k < s.size(); ++k) r += (k ? "," : "") + std::to_string(s[k]);
    return r + "}";
}
template <class A, class B> bool cast(const char* from, char* to, size_t n) {
    const A* const a = reinterpret_cast<const A*>(from);
    B* const       b = reinterpret_cast<B*>(to);
    for (size_t i = 0; i < n; ++i) b[i] = static_cast<B>(a[i]);
    return true;
}
bool straight(Number a, Number b, const char* from, char* to, size_t n) {  // what is needed most: without going through larger numbers
    using I8 = signed char;
    using U8 = unsigned char;
    if (a == Number::I32) return b == Number::I8 ? cast<int, I8>(from, to, n) : b == Number::U8 ? cast<int, U8>(from, to, n) : b == Number::F32 && cast<int, float>(from, to, n);
    if (a == Number::I8) return b == Number::I32 ? cast<I8, int>(from, to, n) : b == Number::F32 && cast<I8, float>(from, to, n);
    if (a == Number::U8) return b == Number::I32 ? cast<U8, int>(from, to, n) : b == Number::F32 && cast<U8, float>(from, to, n);
    if (a == Number::F32) return b == Number::F64 && cast<float, double>(from, to, n);
    return a == Number::F64 && b == Number::F32 && cast<double, float>(from, to, n);
}

}  // namespace

// ---- Tensors ----------------------------------------------------------------------------------------------------------------------------------
void oddKind(Number k) { throw NetworkFault{std::string("Unexpected input data type. Actual: (tensor(") + nameOf(k) + "))"}; }
// (An axis of 0 counts as 1: the others must have a sensible length all the same, since loops go over them.)
void fits(Number k, const Shape& s) {
    double many = static_cast<double>(widthOf(k));
    if (s.size() > kManyAxes) throw NetworkFault{"a tensor would have " + std::to_string(s.size()) + " axes"};
    for (long long n : s) {
        if (n < 0) throw NetworkFault{"a tensor would have a negative size: " + shapeOf(s)};
        many *= static_cast<double>(std::max(1ll, n));
    }
    if (many > kMostBytes) throw NetworkFault{"a tensor " + shapeOf(s) + " needs more memory than there is"};
}
Tensor::Tensor(Number k, Shape s) : kind(k), shape(std::move(s)) {
    fits(kind, shape);
    all = std::make_shared<std::string>(static_cast<size_t>(count()) * widthOf(kind), '\0');
}
long long Tensor::count() const {
    long long n = 1;
    for (long long k : shape) n *= k;
    return n;
}
Tensor convert(const Tensor& t, Number k) {
    if (t.kind == k) return t;
    Tensor       r(k, t.shape);
    const size_t n = static_cast<size_t>(t.count()), from = static_cast<size_t>(sizeOf(t.kind)), to = static_cast<size_t>(sizeOf(k));
    share(n / 65536 + 1, [&](size_t piece) { for (size_t i = piece * 65536; i < std::min(n, (piece + 1) * 65536); i += kBlock) {
        const size_t some = std::min(kBlock, n - i);
        const char*  a    = t.at() + i * from;
        char*        b    = r.at() + i * to;
        if (straight(t.kind, k, a, b, some)) continue;
        if (isPair(t.kind) || isPair(k)) {
            Pair x[kBlock];
            take(t.kind, a, static_cast<long long>(from), some, x), put(k, b, static_cast<long long>(to), some, x);
        } else if (isWhole(t.kind) && isWhole(k)) {
            Big x[kBlock];
            take(t.kind, a, static_cast<long long>(from), some, x), put(k, b, static_cast<long long>(to), some, x);
        } else if (isWhole(k)) {  // cut off, and what does not fit wraps round, as whole numbers of 64 bits do
            double x[kBlock];
            Big    y[kBlock];
            take(t.kind, a, static_cast<long long>(from), some, x);
            for (size_t j = 0; j < some; ++j) y[j] = k == Number::Bool ? x[j] != 0.0 : std::isfinite(x[j]) && std::fabs(x[j]) < 9.2e18 ? static_cast<Big>(x[j]) : std::numeric_limits<Big>::min();
            put(k, b, static_cast<long long>(to), some, y);
        } else {
            double x[kBlock];
            take(t.kind, a, static_cast<long long>(from), some, x), put(k, b, static_cast<long long>(to), some, x);
        }
    } });
    return r;
}
Shape numbersOf(const Tensor& t) {
    const Tensor w = convert(t, Number::I64);
    const Big*   p = w.as<Big>();
    return Shape(p, p + w.count());
}
Tensor viewOf(const Tensor& t, Shape s) {
    Tensor r = t;
    fits(t.kind, s), r.shape = std::move(s);
    if (r.count() != t.count()) throw NetworkFault{"numbers in the shape " + shapeOf(t.shape) + " cannot be seen as " + shapeOf(r.shape)};
    return r;
}
void copyParts(size_t size, char* to, const Shape& toSteps, const char* from, const Shape& fromSteps, const Shape& shape) {
    goOver<2>(shape, {toSteps, fromSteps}, {to, const_cast<char*>(from)}, [size](const std::array<char*, 2>& at, const std::array<long long, 2>& step, size_t n) {
        const long long own = static_cast<long long>(size);
        if (step[0] == own && step[1] == own) return void(std::memcpy(at[0], at[1], n * size));
        char*       a = at[0];
        const char* b = at[1];
        if (size == 4)
            for (size_t i = 0; i < n; ++i, a += step[0], b += step[1]) std::memcpy(a, b, 4);
        else
            for (size_t i = 0; i < n; ++i, a += step[0], b += step[1]) std::memcpy(a, b, size);
    });
}
Tensor turnedTo(const Tensor& t, const std::vector<size_t>& order) {
    Shape             s, from;
    const Shape       own = stepsOf(t.shape, sizeOf(t.kind));
    std::vector<bool> had(t.axes(), false);
    if (order.size() != t.axes()) throw NetworkFault{"an order of " + std::to_string(order.size()) + " axes does not fit the shape " + shapeOf(t.shape)};
    for (size_t k : order) {
        if (k >= t.axes() || had[k]) throw NetworkFault{"the order of the axes names one of them twice"};
        had[k] = true, s.push_back(t.shape[k]), from.push_back(own[k]);
    }
    Tensor r(t.kind, s);
    // Axes in front stay where they are mostly, and some behind move as one piece. If two groups between them change places, a matrix is turned.
    const size_t n = order.size();
    size_t       front = 0, back = n;
    while (front < n && order[front] == front) ++front;
    while (back > front && order[back - 1] == back - 1) --back;
    const size_t cut = front < back ? order[front] - front : 0;
    bool         two = cut > 0;
    for (size_t k = front; k < back && two; ++k) two = order[k] == front + (k - front + cut) % (back - front);
    if (!two) return copyParts(static_cast<size_t>(sizeOf(t.kind)), r.at(), stepsOf(s, sizeOf(t.kind)), t.at(), from, s), r;
    const auto   lengths = [&t](size_t k, size_t to) {
        size_t many = 1;
        for (; k < to; ++k) many *= static_cast<size_t>(t.shape[k]);
        return many;
    };
    const size_t rows = lengths(front, front + cut), across = lengths(front + cut, back), size = static_cast<size_t>(sizeOf(t.kind)) * lengths(back, n), one = rows * across * size;
    if (r.count() > 0) shareRows(lengths(0, front), 4.0 * static_cast<double>(r.count()), [&](size_t k, size_t to) { for (; k < to; ++k) turn(rows, across, size, t.at() + k * one, r.at() + k * one); });
    return r;
}
Shape spreadTo(const Shape& own, const Shape& shape, size_t size) {
    Shape        r(shape.size(), 0);
    const Shape  steps = stepsOf(own, static_cast<int>(size));
    const size_t front = shape.size() - std::min(shape.size(), own.size());
    for (size_t k = 0; k < own.size(); ++k) {
        if (own.size() > shape.size() || (own[k] != 1 && own[k] != shape[front + k])) throw NetworkFault{"the shape " + shapeOf(own) + " cannot be spread over " + shapeOf(shape)};
        if (own[k] != 1) r[front + k] = steps[k];
    }
    return r;
}

// ---- What a layer gets ------------------------------------------------------------------------------------------------------------------------
void Pass::wrong(const std::string& text) const { throw NetworkFault{"Non-zero status code returned while running " + n.op + " node. Name:'" + n.name + "' Status Message: " + text}; }
const Tensor& Pass::at(size_t i) const {
    if (!has(i)) wrong("its input " + std::to_string(i) + " is missing");
    return in[i];
}
const Tensor& Pass::at(size_t i, size_t least, size_t most) const {
    const Tensor& t = at(i);
    if (t.axes() < least || t.axes() > most) wrong("Invalid rank for input " + std::to_string(i) + ": it has the shape " + shapeOf(t.shape));
    return t;
}
const Tensor& Pass::of(size_t i, long long many) const {
    const Tensor& t = at(i);
    if (t.count() != many) wrong("its input " + std::to_string(i) + " has " + std::to_string(t.count()) + " numbers instead of " + std::to_string(many));
    return t;
}
long long Pass::first(size_t i) const {
    const Tensor& t = at(i);
    if (t.count() < 1) wrong("its input " + std::to_string(i) + " is empty");
    double x = 0.0;
    Big    r = 0;
    if (isWhole(t.kind)) take(t.kind, t.at(), 0, 1, &r);
    else take(t.kind, t.at(), 0, 1, &x), r = std::fabs(x) < 9e18 ? static_cast<Big>(x) : 0;
    return r;
}
Tensor& Pass::make(size_t i, Number k, Shape s) {
    if (out.size() <= i) out.resize(i + 1);
    return out[i] = Tensor(k, std::move(s));
}
const Attribute* Pass::find(const char* name) const {
    const auto a = n.with.find(name);
    return a == n.with.end() ? nullptr : &a->second;
}
double Pass::number(const char* name, double otherwise) const {
    const Attribute* const a = find(name);
    return a ? a->f : otherwise;
}
long long Pass::whole(const char* name, long long otherwise) const {
    const Attribute* const a = find(name);
    return a ? a->i : otherwise;
}
Shape Pass::wholes(const char* name, Shape otherwise) const {
    const Attribute* const a = find(name);
    return a ? a->ints : otherwise;
}
std::string Pass::word(const char* name, const char* otherwise) const {
    const Attribute* const a = find(name);
    return a ? a->s : otherwise;
}
Shape Pass::list(size_t i, const char* name) const { return has(i) ? numbersOf(in[i]) : wholes(name); }
size_t axisOf(const Pass& o, long long axis, size_t axes) {
    const long long n = static_cast<long long>(axes);
    if (axis < -n || axis >= n) o.wrong("axis " + std::to_string(axis) + " is not in valid range [-" + std::to_string(n) + "," + std::to_string(n - 1) + "]");
    return static_cast<size_t>(axis < 0 ? axis + n : axis);
}

// ---- Running ----------------------------------------------------------------------------------------------------------------------------------
static std::string unknownText(const Node& n) {
    return (n.lite ? "Didn't find op for builtin opcode '" + n.op + "'" : "Could not find an implementation for " + n.op + "(" + n.domain + ") node with name '" + n.name + "'") + ": the lab does not know this layer";
}
void runGraph(const Graph& g, int set, std::vector<Tensor>& values, Work& work, StopFlag stop, Run* told) {
    size_t     held = 0, kept = 0;
    const auto size = [](const Tensor& t) { return t ? t.all->size() : 0; };
    for (size_t k = 0; k < g.nodes.size(); ++k) {
        const Node& n = g.nodes[k];
        if (!n.fn) throw NetworkFault{unknownText(n), 9};
        if (stop && *stop) throw NetworkFault{"it was stopped"};
        Pass o{n, g, set, {}, {}, {}, stop};
        o.in.reserve(n.in.size());
        for (int at : n.in) o.in.push_back(at < 0 ? Tensor() : values[static_cast<size_t>(at)]);
        o.out.resize(n.out.size());
        n.fn(o);
        size_t most = held;
        for (size_t i = 0; i < n.out.size() && i < o.out.size(); ++i) {
            if (n.out[i] < 0) continue;
            most += size(o.out[i]);
            values[static_cast<size_t>(n.out[i])] = std::move(o.out[i]);
        }
        if (most > kMostHeld) throw NetworkFault{"its tensors need more memory than there is"};
        work += o.work;
        if (told) told->peak = std::max(told->peak, most);
        if (told && told->keeps) {
            Layer l;
            l.op = n.op, l.name = n.name, l.work = o.work;
            if (!n.out.empty() && n.out[0] >= 0) l.shape = shapeText(values[static_cast<size_t>(n.out[0])].shape);
            for (int at : n.out) {
                if (at < 0 || (told->only && !(*told->only)[static_cast<size_t>(at)])) continue;
                const Tensor& t = values[static_cast<size_t>(at)];
                if (kept + size(t) <= kMostHeld) told->values[static_cast<size_t>(at)] = t, kept += size(t);
            }
            told->layers.push_back(l);
        }
        held = most;
        o.in.clear();
        const auto done = [&](int at) {
            if (at < 0 || g.last[static_cast<size_t>(at)] > static_cast<int>(k) || g.fixed[static_cast<size_t>(at)]) return;
            Tensor& t = values[static_cast<size_t>(at)];
            held -= std::min(held, size(t)), t = Tensor();
        };
        for (int at : n.in) done(at);
        for (int at : n.out) done(at);
    }
}

void Network::run(Run& r, Memory* memory) const {
    std::vector<Tensor> values = graph.fixed;
    for (const auto& [at, t] : r.in) values[static_cast<size_t>(at)] = t;
    r.out.clear(), r.layers.clear(), r.values.clear(), r.work = Work(), r.peak = 0;
    for (size_t k = 0; k < graph.ports.size(); ++k) {
        const Port& p = graph.ports[k];
        if (!p.variable) continue;
        Tensor kept;
        if (memory) kept = (*memory)[static_cast<int>(k)];
        if (!kept) {
            kept = Tensor(p.kind, p.shape);
            if (isWhole(p.kind) && !p.zero.empty() && p.zero[0] != 0)  // (its nothing is not 0)
                for (long long i = 0; i < kept.count(); ++i) put(p.kind, kept.at() + i * sizeOf(p.kind), 0, 1, &p.zero[0]);
            if (memory) (*memory)[static_cast<int>(k)] = kept;
        }
        values[k] = kept;
    }
    if (r.keeps) r.values = values;
    for (size_t k = 0; k < r.values.size() && r.only; ++k)
        if (!(*r.only)[k]) r.values[k] = Tensor();
    runGraph(graph, set, values, r.work, r.stop, &r);
    for (int at : graph.out) {
        r.out.push_back(values[static_cast<size_t>(at)]);
        if (!r.out.back()) throw NetworkFault{"nothing has become of its output '" + graph.ports[static_cast<size_t>(at)].name + "'"};
    }
}
std::vector<Tensor> Network::run(const std::vector<Tensor>& in, Memory* memory) const {
    Run r;
    for (size_t k = 0; k < graph.in.size() && k < in.size(); ++k) r.in.emplace_back(graph.in[k], in[k]);
    run(r, memory);
    return std::move(r.out);
}
static const Node* unknownIn(const Graph& g) {
    for (const Node& n : g.nodes) {
        if (!n.fn) return &n;
        for (const auto& a : n.with)
            if (const Node* const u = a.second.graph ? unknownIn(*a.second.graph) : nullptr) return u;
    }
    return nullptr;
}
const Node* Network::unknown() const { return unknownIn(graph); }

// Tensors that are not needed at the same time can lie at the same place: the largest is given one first, and each of the others the lowest
// that is free as long as it is needed. (So TensorFlow Lite Micro does it.) What it writes down for itself comes at the end.
size_t Network::arena() const {
    struct Need {
        size_t size = 0, at = 0;
        int    from = 0, to = 0;
    };
    std::vector<Need> all;
    std::vector<int>  made(graph.ports.size(), -1);
    size_t            written = 900, kept = 0;
    for (size_t k = 0; k < graph.nodes.size(); ++k)
        for (int at : graph.nodes[k].out)
            if (at >= 0) made[static_cast<size_t>(at)] = static_cast<int>(k);
    for (size_t k = 0; k < graph.ports.size(); ++k) {
        const Port& p    = graph.ports[k];
        double      size = sizeOf(p.kind);
        for (long long n : p.shape) size *= static_cast<double>(std::max(1ll, n));
        const size_t full = static_cast<size_t>(std::min(size, 1e9) + 15.0) / 16 * 16;
        written += 12 + (graph.fixed[k] && p.scale.size() > 1 ? 8 * p.scale.size() : 0);
        if (graph.fixed[k]) continue;
        if (p.variable) kept += full;
        else if (made[k] >= 0 || std::find(graph.in.begin(), graph.in.end(), static_cast<int>(k)) != graph.in.end()) all.push_back({full, 0, std::max(0, made[k]), std::max(graph.last[k], made[k])});
    }
    written += 110 * graph.nodes.size();
    std::stable_sort(all.begin(), all.end(), [](const Need& a, const Need& b) { return a.size > b.size; });
    if (all.size() > 3000) all.resize(3000);
    size_t            top = 0;
    std::vector<Need> there;
    for (Need& n : all) {
        std::vector<Need> with;
        for (const Need& o : there)
            if (o.from <= n.to && n.from <= o.to) with.push_back(o);
        std::sort(with.begin(), with.end(), [](const Need& a, const Need& b) { return a.at < b.at; });
        for (const Need& o : with) {
            if (n.at + n.size <= o.at) break;
            n.at = std::max(n.at, o.at + o.size);
        }
        top = std::max(top, n.at + n.size);
        there.push_back(n);
    }
    return top + kept + written;
}
double Network::weights() const {
    double n = 0.0;
    for (const Tensor& t : graph.fixed)
        if (t) n += static_cast<double>(t.count());
    for (const Node& k : graph.nodes)
        if (k.op == "Constant")
            for (const auto& a : k.with)
                if (a.second.tensor) n += static_cast<double>(a.second.tensor.count());
    return n;
}
std::vector<Layer> Network::layers() const {
    std::vector<Layer> r;
    for (const Node& n : graph.nodes) {
        Layer l;
        l.op = n.op, l.name = n.name;
        for (int at : n.in)
            if (at >= 0 && graph.fixed[static_cast<size_t>(at)]) l.weights += static_cast<double>(graph.fixed[static_cast<size_t>(at)].count());
        if (!n.out.empty() && n.out[0] >= 0 && graph.ports[static_cast<size_t>(n.out[0])].known) l.shape = shapeText(graph.ports[static_cast<size_t>(n.out[0])].shape);
        r.push_back(l);
    }
    return r;
}

// ---- How long the real boards take ------------------------------------------------------------------------------------------------------------
// Measured by others, for networks for pictures (MobileNet), divided by their products:
//  - ESP32: 4084 ms for the 7.2 million products of 'person detection' with the plain layers of TensorFlow Lite Micro, 380 ms with those of Espressif
//    (github.com/espressif/esp-tflite-micro)
//  - Pico: 824 ms with one core for the same (raspberrypi.com, "TensorFlow Lite for Microcontrollers"); floating-point numbers are made of whole ones there
//  - Raspberry Pi 5, 4, Zero 2 W: 20.3, 124 and 394 ms with one core for the 569 million of MobileNet v1, with 8 bits 14.4, 84.8 and 287 ms
//    (github.com/Tencent/ncnn, benchmark); with all four cores, as onnxruntime works, about half of that
// The rest (steps: a number that is compared, moved or put through a curve; layer: what comes with each of them) is estimated.
NetworkPace networkPace(const std::string& board, bool lite) {
    static const NetworkPace kPi5{2.8e-11, 1.6e-11, 2.5e-10, 1.2e-6}, kPi5Lite{4.0e-11, 2.5e-11, 3.0e-10, 6e-7}, kPi4{1.1e-10, 6.5e-11, 7e-10, 3e-6}, kPi4Lite{2.0e-10, 1.4e-10, 9e-10, 1.5e-6},
        kZero{3.2e-10, 2.0e-10, 2.4e-9, 9e-6}, kZeroLite{6.5e-10, 4.7e-10, 3e-9, 4.5e-6}, kEsp{1.6e-7, 5.2e-8, 1.2e-7, 1.0e-5}, kPico{9.5e-7, 1.14e-7, 2.4e-7, 1.6e-5}, kUno{1.7e-5, 1.4e-6, 6e-6, 5e-5};
    if (board == "pi5") return lite ? kPi5Lite : kPi5;
    if (board == "pi4") return lite ? kPi4Lite : kPi4;
    if (board == "pizero") return lite ? kZeroLite : kZero;
    return board == "esp32" ? kEsp : board == "pico" ? kPico : kUno;
}

}  // namespace ckt
