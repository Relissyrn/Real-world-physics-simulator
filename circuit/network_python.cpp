// =============================================================================
//  circuit/network_python.cpp  -  networks for the programs
// =============================================================================
//  The module _networks, on which onnxruntime, tflite_runtime and microlite stand (all of
//  them in books_networks.cpp).
//
//  How much simulated time a network takes is what the real board would need, see
//  networkPace(). For this PC, a small one is worked out at once, a larger one on other
//  cores. The circuit goes on meanwhile, up to the moment at which the board would be ready:
//  that is known before, as a network takes as long as the last time if its inputs have the
//  same sizes. If this PC is not ready by then, the simulated time stands still
//  (Machine::busy), and the window goes on.
// =============================================================================
#include "minds.hpp"
#include "network_chore.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <set>

namespace ckt {
namespace {

// ---- What a program has of a network ------------------------------------------------------------------------------------------------------
struct Loaded : Gadget {
    std::shared_ptr<const Network> net;
    Network::Memory                memory;     // of its layers, from one run to the next
    std::map<int, Tensor>          given;      // the inputs of a .tflite, by their numbers
    std::map<int, Shape>           resized;
    bool                           ready = false, keeps = false;
    Run                            last;
    double                         effort = 0.0, size = 1.0;  // of its last run, and how many numbers went in; before that it is guessed
    double                         took = 0.0;     // s of this PC, for the last one on another core
    double                         lasts = 0.0;    // s of the board, for the last one, with inputs of these sizes and so many threads
    std::vector<Shape>             shapes;
    long long                      threads = 0;
    bool                           uneven = false;  // it depends on the numbers how long it takes
    double                         began = 0.0, due = 0.0;  // simulated time: of the one that is just over, and what the circuit has counted on
    std::vector<std::string>       strange;    // texts that it was given and does not know
    size_t                         room = 0;   // bytes that it takes
    std::shared_ptr<Mind>          mind;       // for the lab to look at
    Loaded() : Gadget(Thing::Network, "Network") {}
    size_t bytes() const override { return room; }
};
struct Slot : Gadget {  // a tensor, as microlite hands it out
    Value whose;
    bool  out = false;
    int   at  = 0;      // which of the inputs or outputs
    Slot() : Gadget(Thing::Tensor, "tensor") {}
    void empties() override { Gadget::empties(), whose = Value(); }
};
Loaded& netOf(const Call& c) { return *static_cast<Loaded*>(c.self.o); }

constexpr double kAtOnce = 1.5e6;  // so many sums this PC makes in a millisecond or so
double effortOf(const Work& w) { return w.sums + 0.7 * w.sums8 + 1.5 * w.steps; }
double guessed(const Network& n) {
    for (const Node& k : n.graph.nodes)
        if (k.op.find("onv") != std::string::npos || k.op.find("CONV") != std::string::npos || k.op == "Loop" || k.op == "Scan" || k.op.find("Resize") != std::string::npos || k.op.find("LSTM") != std::string::npos || k.op.find("GRU") != std::string::npos) return 1e9;
    return 3.0 * n.weights();
}

std::string boardOf(const Machine& m) {
    std::string s = m.pace.board;
    for (char& c : s) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    return s;
}
// So much of the time remains if several cores share the work. (The numbers of networkPace() are those of all four for onnxruntime, and of one
// for TensorFlow Lite.)
double shared(bool lite, long long threads) {
    static const double kTakes[] = {1.0, 0.62, 0.51, 0.45};
    const double        one = kTakes[std::clamp(threads, 1ll, 4ll) - 1];
    return lite ? one : one / kTakes[3];
}
double needs(const Call& c, const Loaded& l, const Work& w, long long threads) {
    const NetworkPace  p     = networkPace(boardOf(c.m), l.net->lite);
    const bool         small = c.m.language != Language::Python;
    return p.time(w, 0) * (small ? 1.0 : shared(l.net->lite, threads)) + p.layer * static_cast<double>(l.net->graph.nodes.size() + (l.net->lite ? 5 : 12));
}

// ---- What goes wrong ----------------------------------------------------------------------------------------------------------------------
Did fails(Call& c, int code, const std::string& text) {  // in the words of onnxruntime
    static const char* const kNames[][2] = {{"Fail", "FAIL"}, {"Fail", "FAIL"}, {"InvalidArgument", "INVALID_ARGUMENT"}, {"NoSuchFile", "NO_SUCHFILE"}, {"NoModel", "NO_MODEL"}, {"EngineError", "ENGINE_ERROR"},
                                            {"RuntimeException", "RUNTIME_EXCEPTION"}, {"InvalidProtobuf", "INVALID_PROTOBUF"}, {"ModelLoaded", "MODEL_LOADED"}, {"NotImplemented", "NOT_IMPLEMENTED"}, {"InvalidGraph", "INVALID_GRAPH"}};
    const int k = std::clamp(code, 1, 10);
    return c.raise((std::string("onnxruntime.capi.onnxruntime_pybind11_state.") + kNames[k][0]).c_str(), "[ONNXRuntimeError] : " + std::to_string(k) + " : " + kNames[k][1] + " : " + text);
}
const char* onnxName(Number k) {
    switch (k) {
        case Number::Bool: return "bool";
        case Number::I8: return "int8";
        case Number::U8: return "uint8";
        case Number::I16: return "int16";
        case Number::U16: return "uint16";
        case Number::I32: return "int32";
        case Number::U32: return "uint32";
        case Number::I64: return "int64";
        case Number::U64: return "uint64";
        case Number::F16: return "float16";
        case Number::F32: return "float";
        case Number::F64: return "double";
        case Number::C64: return "complex64";
        default: return "complex128";
    }
}
const char* liteWord(Number k) {  // as TensorFlow Lite names them
    switch (k) {
        case Number::Bool: return "BOOL";
        case Number::I8: return "INT8";
        case Number::U8: return "UINT8";
        case Number::I16: return "INT16";
        case Number::U16: return "UINT16";
        case Number::I32: return "INT32";
        case Number::U32: return "UINT32";
        case Number::I64: return "INT64";
        case Number::U64: return "UINT64";
        case Number::F16: return "FLOAT16";
        case Number::F32: return "FLOAT32";
        case Number::F64: return "FLOAT64";
        case Number::C64: return "COMPLEX64";
        default: return "COMPLEX128";
    }
}

// ---- Arrays and tensors -------------------------------------------------------------------------------------------------------------------
Tensor tensorOf(Machine& m, const Value& array) {  // a copy
    const Value  a = densely(m, array);
    const Array& x = arrayOf(a);
    Tensor       t(x.kind, x.shape);
    if (!t.all->empty()) std::memcpy(t.at(), x.at(), t.all->size());
    m.toil(t.all->size() / 4);
    return t;
}
Value looksAt(Machine& m, const Tensor& t) {  // an array on the same bytes
    if (t.axes() > kMostAxes) throw Trouble{"ValueError", "maximum supported dimension for an ndarray is " + std::to_string(kMostAxes) + " here, found " + std::to_string(t.axes())};
    Array* const a = m.make<Array>(t.kind, t.shape);
    a->steps = stepsOf(t.shape, sizeOf(t.kind)), a->all = t.all;
    return Value::of(static_cast<Object*>(a));
}
Value arrayFrom(Machine& m, Tensor t) {
    m.hold(t.all->size());
    if (t.all.use_count() > 1) t = copyOf(t);
    return looksAt(m, t);
}
Value listOf(Machine& m, const Shape& s) {
    std::vector<Value> r;
    for (long long n : s) r.push_back(Value::of(n));
    return m.list(std::move(r));
}
std::vector<Value> named(const Machine& m, const Value& v) {  // the names in a list or a tuple
    (void)m;
    return v.is(Sort::List) || v.is(Sort::Tuple) ? static_cast<List*>(v.o)->v : std::vector<Value>();
}

// ---- Reading one --------------------------------------------------------------------------------------------------------------------------
// read(a file's name, or its bytes): the network, or (code, what is wrong)
Did nRead(Call& c) {
    const Value* const from = c.get(0, "source");
    if (!from) return c.raise("TypeError", "a network is needed");
    std::string        name, bytes;
    const std::string* file = nullptr;
    const auto         no   = [&c](int code, const std::string& text) { return c.give(c.m.list({Value::of(code), c.m.str(text)}, Sort::Tuple)); };
    if (from->is(Sort::Str)) {
        name = static_cast<Str*>(from->o)->s;
        file = fileNamed(c.m, name);
        if (!file) return no(3, "");
    } else if (from->is(Sort::Bytes)) {
        file = &(bytes = static_cast<Bytes*>(from->o)->text());
    } else return c.raise("TypeError", "a network is read from a file or from bytes");
    const size_t          slash  = name.rfind('/');
    const std::string     folder = slash == std::string::npos ? "" : name.substr(0, slash + 1);
    const Network::Others others = [&](const std::string& other, std::string& to) {
        const std::string* const f = name.empty() ? nullptr : fileNamed(c.m, folder + other);
        return f && (to = *f, true);
    };
    std::shared_ptr<Network> net;
    c.m.hold(file->size());
    try {
        net = Network::read(*file, others);
    } catch (const NetworkFault& f) {
        return no(f.code, f.text);
    }
    if (const Node* const n = net->unknown()) return no(9, net->lite ? n->op : "Could not find an implementation for " + n->op + "(" + std::to_string(n->domain.empty() ? net->set : 1) + ") node with name '" + n->name + "'. (The lab does not know this layer.)");
    c.m.toil(file->size());
    if (net->lite && c.m.language != Language::Python) net->set = 1;  // (the sums of a microcontroller)
    Loaded* const l = c.m.make<Loaded>();
    l->room = c.m.language == Language::Python ? file->size() : 0;
    l->effort = guessed(*net), l->net = net;
    l->mind = std::make_shared<Mind>();
    l->mind->name = name.substr(folder.size()), l->mind->net = net, l->mind->pace = networkPace(boardOf(c.m), net->lite);
    auto& minds = c.m.minds;
    minds.erase(std::remove_if(minds.begin(), minds.end(), [](const std::weak_ptr<Mind>& k) { return k.expired(); }), minds.end());
    minds.push_back(l->mind);
    if (c.m.language == Language::Python) c.f.clock += networkPace(boardOf(c.m), true).layer * (net->lite ? 250.0 : 2500.0) + (name.empty() ? 0.0 : 1.5e-4 + 2e-8 * static_cast<double>(file->size())) + (net->lite ? 0.0 : 25.0 * networkPace(boardOf(c.m), false).step * static_cast<double>(file->size()));
    return c.give(Value::of(static_cast<Object*>(l)));
}
// (is it a .tflite, the version of its operators, that of the file, that of the model, who made it, what it is, its domain, name, what the graph is, notes, numbers learned, layers, bytes for a small board)
Did nAbout(Call& c) {
    const Network& n     = *netOf(c).net;
    Dict* const    notes = c.m.make<Dict>();
    const Value    held  = Value::of(static_cast<Object*>(notes));
    for (const auto& [k, v] : n.notes) c.m.store(*notes, c.m.str(k), c.m.str(v));
    return c.give(c.m.list({Value::of(n.lite), Value::of(n.set), Value::of(n.version), Value::of(n.number), c.m.str(n.producer), c.m.str(n.description), c.m.str(n.domain), c.m.str(n.graph.name), c.m.str(n.graph.about), held,
                            Value::of(static_cast<long long>(n.weights())), Value::of(static_cast<long long>(n.graph.nodes.size())), Value::of(static_cast<long long>(n.arena()))},
                           Sort::Tuple));
}
// ports(0 the inputs, 1 the outputs, 2 weights that can be given like inputs): [(name, type, shape)], in the words of onnxruntime
Did nPorts(Call& c) {
    const Network&          n     = *netOf(c).net;
    const long long         which = c.whole(0, "which", 0);
    const std::vector<int>& those = which == 1 ? n.graph.out : which == 2 ? n.graph.spare : n.graph.in;
    std::vector<Value>      all;
    for (size_t k = 0; k < those.size(); ++k) {
        const Port&        p = n.graph.ports[static_cast<size_t>(those[k])];
        std::string        name = p.name, type = std::string("tensor(") + (p.words ? "string" : onnxName(p.kind)) + ")";
        std::vector<Value> shape;
        for (size_t i = 0; i < p.shape.size(); ++i) shape.push_back(p.shape[i] >= 0 ? Value::of(p.shape[i]) : i < p.open.size() && !p.open[i].empty() ? c.m.str(p.open[i]) : Value::none());
        if (const auto l = n.labels.find(k); which == 1 && l != n.labels.end())
            type = std::string("seq(map(") + (l->second.words.empty() ? "int64" : "string") + ",tensor(float)))", shape.clear(), name = l->second.name;
        all.push_back(c.m.list({c.m.str(name), c.m.str(type), c.m.list(std::move(shape))}, Sort::Tuple));
    }
    return c.give(c.m.list(std::move(all)));
}

// ---- Running it ---------------------------------------------------------------------------------------------------------------------------
struct Errand {
    Chore  chore;
    double from, until;  // simulated time: the program does nothing before the end of that
    Errand(std::shared_ptr<const Network> n, Run r, Network::Memory m, double at, double lasts) : chore(std::move(n), std::move(r), std::move(m)), from(at), until(at + lasts) {}
};
// Works it out, here or on another core. Again: that is not done yet.
Did workOut(Call& c, Loaded& l, long long threads, const std::function<std::vector<std::pair<int, Tensor>>()>& inputs, NetworkFault& fault) {
    if (c.f.stage == 0) {
        Run r;
        r.in = inputs(), r.keeps = l.keeps || l.mind->watched;
        if (!l.keeps) r.only = l.mind->shown;
        double size = 1.0;
        bool   same = l.lasts > 0.0 && !l.uneven && threads == l.threads && r.in.size() == l.shapes.size();
        for (size_t k = 0; k < r.in.size(); ++k) size += static_cast<double>(r.in[k].second.count()), same = same && r.in[k].second.shape == l.shapes[k];
        const double effort = l.effort * std::max(1.0, size / l.size);
        l.size = size;
        if (effort < kAtOnce || c.m.inside()) {  // (a function that a built-in one has called cannot wait)
            l.began = l.due = c.f.clock;
            attempt(*l.net, r, l.memory, fault);
            return l.last = std::move(r), Did::Done;
        }
        Network::Memory own;
        for (const auto& [k, t] : l.memory) own[k] = copyOf(t);
        c.f.chore = std::make_shared<Errand>(l.net, std::move(r), std::move(own), c.f.clock, same ? l.lasts : 0.0);
        c.f.stage = 1;
    }
    Errand& e = *static_cast<Errand*>(c.f.chore.get());
    if (c.f.clock < e.until) return c.f.clock = e.until, Did::Again;  // (the circuit first)
    // It is waited for if it may be ready soon. If not, the other cores have more of this PC without somebody who waits.
    const double left = l.took - e.chore.since(), patience = std::max(0.0, c.m.patience);
    const auto   from = std::chrono::steady_clock::now();
    const bool   done = e.chore.done(left < patience ? patience : 0.0);
    c.m.patience -= std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count();
    if (!done) return c.m.busy = true, Did::Again;
    fault = e.chore.fault, l.last = std::move(e.chore.run), l.memory = std::move(e.chore.memory);
    l.took = e.chore.took, l.began = e.from, l.due = e.until;
    c.f.chore.reset(), c.f.stage = 0;
    return Did::Done;
}
void finished(Call& c, Loaded& l, long long threads) {
    l.effort = effortOf(l.last.work);
    l.lasts = needs(c, l, l.last.work, threads), l.threads = threads;
    l.shapes.clear();
    for (const auto& i : l.last.in) l.shapes.push_back(i.second.shape);
    const double end = l.began + l.lasts;
    if (end < l.due) l.uneven = true;  // (the circuit is further already: it does not count on it again)
    c.f.clock = std::max(c.f.clock, end);
    Mind& mind = *l.mind;
    mind.in = std::move(l.last.in), mind.at = c.f.clock, mind.takes = l.lasts, ++mind.runs;
    mind.values = l.last.values, mind.layers = l.last.layers;  // (nothing, if nobody looks)
    if (!l.keeps) l.last.values.clear(), l.last.layers.clear();
    l.last.in.clear(), l.last.stop = nullptr;
}

// Texts are lists for a program, and for a network the numbers under which they stand in it. Those that it does not know get numbers behind these.
bool wordsIn(Loaded& l, const Value& v, size_t deep, Shape& s, Shape& to) {
    if (v.is(Sort::Str)) {
        const std::string& w = static_cast<Str*>(v.o)->s;
        const auto         at = [&w](const std::vector<std::string>& all) { return static_cast<size_t>(std::find(all.begin(), all.end(), w) - all.begin()); };
        const size_t       n = l.net->texts.size(), k = at(l.net->texts), other = k < n ? 0 : at(l.strange);
        if (k == n && other == l.strange.size()) l.strange.push_back(w);
        return to.push_back(static_cast<long long>(k + other)), deep == s.size();
    }
    if (!v.is(Sort::List) || deep > 7) return false;
    const auto& all = static_cast<List*>(v.o)->v;
    const auto  n   = static_cast<long long>(all.size());
    if (deep == s.size() && to.empty()) s.push_back(n);
    if (deep >= s.size() || s[deep] != n) return false;
    return std::all_of(all.begin(), all.end(), [&](const Value& x) { return wordsIn(l, x, deep + 1, s, to); });
}
Value wordsOut(Machine& m, const Loaded& l, const Tensor& t, size_t deep, size_t& at) {
    if (deep == t.shape.size()) {
        const auto k = static_cast<size_t>(t.as<long long>()[at++]), n = l.net->texts.size();
        return m.str(k < n ? l.net->texts[k] : k - n < l.strange.size() ? l.strange[k - n] : "");
    }
    std::vector<Value> all;
    for (long long k = 0; k < t.shape[deep]; ++k) all.push_back(wordsOut(m, l, t, deep + 1, at));
    return m.list(std::move(all));
}
// run(names of outputs or None, {name: array}, threads): a list of arrays
Did nRun(Call& c) {
    Loaded&      l = netOf(c);
    const Graph& g = l.net->graph;
    if (c.n < 2 || !c.pos[1].is(Sort::Dict)) return c.raise("TypeError", "run() needs a dict with the inputs");
    const Dict&                         feed = *static_cast<Dict*>(c.pos[1].o);
    std::vector<size_t>                 wanted;
    std::vector<std::pair<int, Tensor>> in;
    if (c.f.stage == 0) {
        // The words and their order are those of onnxruntime.
        std::vector<Value> missing, there;
        const auto         nameOf = [](const Value& v) { return v.is(Sort::Str) ? static_cast<Str*>(v.o)->s : std::string(); };
        for (const auto& e : feed.v) there.push_back(e.first);
        for (int at : g.in) {
            const std::string& name = g.ports[static_cast<size_t>(at)].name;
            if (std::none_of(there.begin(), there.end(), [&](const Value& v) { return nameOf(v) == name; })) missing.push_back(c.m.str(name));
        }
        if (!missing.empty()) return c.raise("ValueError", "Required inputs (" + c.m.repr(c.m.list(missing)) + ") are missing from input feed (" + c.m.repr(c.m.list(there)) + ").");
        const auto place = [&](const std::string& name) {
            for (const std::vector<int>* those : {&g.in, &g.spare})
                for (int at : *those)
                    if (g.ports[static_cast<size_t>(at)].name == name) return at;
            return -1;
        };
        std::vector<Tensor> all;
        for (const auto& [key, v] : feed.v) {
            const std::string name = nameOf(key);
            const int         at   = place(name);
            Value             a    = v;
            if (v.is(Sort::List) && at >= 0 && g.ports[static_cast<size_t>(at)].words) {
                Shape s, numbers;
                if (!wordsIn(l, v, 0, s, numbers)) return c.raise("RuntimeError", "Input '" + name + "' needs a list of texts");
                Tensor t(Number::I64, s);
                if (!numbers.empty()) std::memcpy(t.at(), numbers.data(), numbers.size() * sizeof(long long));
                all.push_back(t);
                continue;
            }
            if (v.is(Sort::List)) {
                const Number to = at >= 0 ? g.ports[static_cast<size_t>(at)].kind : Number::F32;
                try {
                    a = asArray(c.m, v, &to);
                } catch (const Trouble&) {
                    return c.raise("RuntimeError", "Could not create tensor from given input list");
                }
            } else if (v.isNone()) return fails(c, 6, "Non-zero status code returned while running the first node. Status Message: Missing Input: " + name);
            else if (v.is(Sort::Str) || v.is(Sort::Tuple) || v.is(Sort::Dict)) return c.raise("RuntimeError", "Input must be a list of dictionaries or a single numpy array for input '" + name + "'.");
            else if (!v.is(Sort::Array) || arrayOf(v).single) return c.raise("RuntimeError", std::string("Unable to handle object of type <class '") + c.m.typeName(v) + "'>");
            all.push_back(tensorOf(c.m, a));
        }
        for (size_t k = 0; k < all.size(); ++k) {
            const std::string name = nameOf(feed.v[k].first);
            const int         at   = place(name);
            if (at < 0) return fails(c, 2, "Invalid input name: " + name);
            const Port&   p = g.ports[static_cast<size_t>(at)];
            const Tensor& t = all[k];
            if (t.kind != p.kind || (p.words && !feed.v[k].second.is(Sort::List))) return fails(c, 2, std::string("Unexpected input data type. Actual: (tensor(") + onnxName(t.kind) + ")) , expected: (tensor(" + (p.words ? "string" : onnxName(p.kind)) + "))");
            if (p.known && t.axes() != p.shape.size()) return fails(c, 2, "Invalid rank for input: " + name + " Got: " + std::to_string(t.axes()) + " Expected: " + std::to_string(p.shape.size()) + " Please fix either the inputs/outputs or the model.");
            std::string wrong;
            for (size_t i = 0; p.known && i < p.shape.size(); ++i)
                if (p.shape[i] >= 0 && p.shape[i] != t.shape[i]) wrong += " index: " + std::to_string(i) + " Got: " + std::to_string(t.shape[i]) + " Expected: " + std::to_string(p.shape[i]) + "\n";
            if (!wrong.empty()) return fails(c, 2, "Got invalid dimensions for input: " + name + " for the following indices\n" + wrong + " Please fix either the inputs/outputs or the model.");
            in.emplace_back(at, t);
        }
    }
    const auto called = [&](size_t k) {
        const auto t = l.net->labels.find(k);
        return t != l.net->labels.end() ? t->second.name : g.ports[static_cast<size_t>(g.out[k])].name;
    };
    for (const Value& v : named(c.m, c.pos[0])) {
        const std::string name = v.is(Sort::Str) ? static_cast<Str*>(v.o)->s : "";
        size_t            k    = 0;
        while (k < g.out.size() && called(k) != name) ++k;
        if (k == g.out.size()) return fails(c, 2, "Invalid output name:" + name);
        wanted.push_back(k);
    }
    if (wanted.empty())
        for (size_t k = 0; k < g.out.size(); ++k) wanted.push_back(k);
    NetworkFault fault{"", 0};
    const long long threads = c.whole(2, "threads", 4);
    if (workOut(c, l, threads, [&] { return std::move(in); }, fault) == Did::Again) return Did::Again;
    if (fault.code) return fails(c, fault.code, fault.text);
    std::vector<Value> r;
    for (size_t k : wanted) {
        const Tensor&  t = l.last.out[k];
        const auto     told = l.net->labels.find(k);
        if (told == l.net->labels.end()) {
            size_t at = 0;
            r.push_back(g.ports[static_cast<size_t>(g.out[k])].words ? wordsOut(c.m, l, t, 0, at) : arrayFrom(c.m, t));
            continue;
        }
        const Labels&      as = told->second;
        std::vector<Value> rows;
        const size_t       many = std::max(as.words.size(), as.numbers.size()), n = many ? static_cast<size_t>(t.count()) / many : 0;
        const Tensor       x = convert(t, Number::F32);
        for (size_t i = 0; i < n; ++i) {
            Dict* const d    = c.m.make<Dict>();
            const Value held = Value::of(static_cast<Object*>(d));
            for (size_t j = 0; j < many; ++j) c.m.store(*d, as.words.empty() ? Value::of(as.numbers[j]) : c.m.str(as.words[j]), Value::of(static_cast<double>(x.as<float>()[i * many + j])));
            rows.push_back(held);
        }
        r.push_back(c.m.list(std::move(rows)));
    }
    finished(c, l, threads);
    if (!l.keeps) l.last.out.clear();
    return c.give(c.m.list(std::move(r)));
}

// ---- TensorFlow Lite's way: tensors with numbers --------------------------------------------------------------------------------------------
Shape shapeNow(const Loaded& l, int at) {
    const auto  k = l.resized.find(at);
    const Port& p = l.net->graph.ports[static_cast<size_t>(at)];
    Shape       s = k == l.resized.end() ? p.shape : k->second;
    if (l.last.values.size() > static_cast<size_t>(at) && l.last.values[static_cast<size_t>(at)]) s = l.last.values[static_cast<size_t>(at)].shape;
    for (size_t o = 0; o < l.net->graph.out.size() && o < l.last.out.size(); ++o)
        if (l.net->graph.out[o] == at && l.last.out[o]) s = l.last.out[o].shape;
    for (long long& n : s) n = std::max(1ll, n);
    return s;
}
bool known(Call& c, const Loaded& l, long long at) {
    const size_t n = l.net->graph.ports.size();
    if (at >= 0 && at < static_cast<long long>(n)) return true;
    return c.raise("ValueError", "Invalid tensor index " + std::to_string(at) + " exceeds max tensor index " + std::to_string(n)), false;
}
// details(0 the inputs, 1 the outputs, 2 all): [(name, index, shape, shape as the model has it, kind, scales, zeros, axis)]
Did tDetails(Call& c) {
    Loaded&          l     = netOf(c);
    const Graph&     g     = l.net->graph;
    const long long  which = c.whole(0, "which", 0);
    std::vector<int> those = which == 1 ? g.out : g.in;
    if (which == 2) {
        those.clear();
        for (size_t k = 0; k < g.ports.size(); ++k) those.push_back(static_cast<int>(k));
    }
    std::vector<Value> all;
    for (int at : those) {
        const Port& p     = g.ports[static_cast<size_t>(at)];
        const Shape shape = shapeNow(l, at);
        Shape       open  = p.shape;
        for (size_t k = 0; k < open.size() && k < p.open.size(); ++k)
            if (!p.open[k].empty()) open[k] = -1;
        const Value scales = newArray(c.m, Number::F32, {static_cast<long long>(p.scale.size())}), zeros = newArray(c.m, Number::I32, {static_cast<long long>(p.zero.size())});
        for (size_t k = 0; k < p.scale.size(); ++k) {
            std::memcpy(arrayOf(scales).at() + 4 * k, &p.scale[k], 4);
            const int z = static_cast<int>(p.zero[k]);
            std::memcpy(arrayOf(zeros).at() + 4 * k, &z, 4);
        }
        all.push_back(c.m.list({c.m.str(p.name), Value::of(at), listOf(c.m, shape), listOf(c.m, open), c.m.str(nameOf(p.kind)), scales, zeros, Value::of(static_cast<long long>(p.axis))}, Sort::Tuple));
    }
    return c.give(c.m.list(std::move(all)));
}
Tensor nothing(const Port& p, const Shape& s) {  // the tensor before anything has been put into it
    return Tensor(p.kind, s);
}
Did tAllocate(Call& c) {
    Loaded& l = netOf(c);
    if (l.ready) return c.nothing();
    std::map<int, Tensor> fresh;
    for (int at : l.net->graph.in) {
        const Shape s = shapeNow(l, at);
        const auto  k = l.given.find(at);
        fresh[at] = k != l.given.end() && k->second.shape == s ? k->second : nothing(l.net->graph.ports[static_cast<size_t>(at)], s);
    }
    l.given = std::move(fresh);
    l.last  = Run();
    for (int at : l.net->graph.out) l.last.out.push_back(nothing(l.net->graph.ports[static_cast<size_t>(at)], shapeNow(l, at)));
    l.ready = true;
    c.f.clock += networkPace(boardOf(c.m), true).layer * 3.0 * static_cast<double>(l.net->graph.nodes.size() + 10);
    return c.nothing();
}
// An array that looks at the bytes of a tensor would look at the wrong ones after this: TensorFlow Lite refuses.
bool looked(const Loaded& l) {
    const auto held = [](const Tensor& t) { return t && t.all.use_count() > 1; };
    return std::any_of(l.given.begin(), l.given.end(), [&](const auto& k) { return held(k.second); }) || (!l.keeps && std::any_of(l.last.out.begin(), l.last.out.end(), held));
}
Did unsafe(Call& c) {
    return c.raise("RuntimeError", "There is at least 1 reference to internal data\n      in the interpreter in the form of a numpy array or slice. Be sure to\n      only hold the function returned from tensor() if you are using raw\n      data access.");
}
Did tResize(Call& c) {  // resize(index, shape, strict)
    Loaded&         l  = netOf(c);
    const long long at = c.whole(0, "index", 0);
    if (!known(c, l, at)) return Did::Raise;
    if (looked(l)) return unsafe(c);
    const Port& p = l.net->graph.ports[static_cast<size_t>(at)];
    const Shape s = shapeIn(c.m, neededIn(c, 1, "shape"));
    if (c.yes(2, "strict", false)) {
        for (size_t k = 0; k < std::max(s.size(), p.shape.size()); ++k) {
            const long long is = k < p.shape.size() ? p.shape[k] : -2, to = k < s.size() ? s[k] : -2;
            const bool      open = k < p.open.size() && !p.open[k].empty();
            if (is != to && (!open || to < 0)) return c.raise("RuntimeError", "Attempting to resize dimension " + std::to_string(k) + " of tensor " + std::to_string(at) + " with value " + std::to_string(is) + " to " + std::to_string(to) + ". ResizeInputTensorStrict only allows mutating unknown dimensions identified by -1.");
        }
    }
    l.resized[static_cast<int>(at)] = s, l.ready = false;
    return c.nothing();
}
Did tPut(Call& c) {  // put(index, value)
    Loaded&         l  = netOf(c);
    const long long at = c.whole(0, "index", 0);
    if (!known(c, l, at)) return Did::Raise;
    const int   k = static_cast<int>(at);
    const Port& p = l.net->graph.ports[static_cast<size_t>(at)];
    const Value v = asArray(c.m, neededIn(c, 1, "value"));
    if (arrayOf(v).kind != p.kind) return c.raise("ValueError", std::string("Cannot set tensor: Got value of type ") + liteWord(arrayOf(v).kind) + " but expected type " + liteWord(p.kind) + " for input " + std::to_string(at) + ", name: " + p.name + " ");
    const Shape &got = arrayOf(v).shape, should = shapeNow(l, k);
    if (got.size() != should.size()) return c.raise("ValueError", "Cannot set tensor: Dimension mismatch. Got " + std::to_string(got.size()) + " but expected " + std::to_string(should.size()) + " for input " + std::to_string(at) + ".");
    for (size_t i = 0; i < got.size(); ++i)
        if (got[i] != should[i]) return c.raise("ValueError", "Cannot set tensor: Dimension mismatch. Got " + std::to_string(got[i]) + " but expected " + std::to_string(should[i]) + " for dimension " + std::to_string(i) + " of input " + std::to_string(at) + ".");
    const auto to = l.given.find(k);
    if (!l.ready || to == l.given.end()) return c.raise("ValueError", "Cannot set tensor: Tensor is unallocated. Try calling allocate_tensors() first");
    const Value dense = densely(c.m, v);
    if (!to->second.all->empty()) std::memcpy(to->second.at(), arrayOf(dense).at(), to->second.all->size());
    c.m.toil(to->second.all->size());
    return c.nothing();
}
const Tensor* tensorAt(const Loaded& l, int at) {
    if (const auto k = l.given.find(at); k != l.given.end()) return &k->second;
    if (const auto k = l.memory.find(at); k != l.memory.end()) return &k->second;
    const Graph& g = l.net->graph;
    for (size_t o = 0; o < g.out.size() && o < l.last.out.size(); ++o)
        if (g.out[o] == at) return &l.last.out[o];
    if (g.fixed[static_cast<size_t>(at)]) return &g.fixed[static_cast<size_t>(at)];
    return static_cast<size_t>(at) < l.last.values.size() && l.last.values[static_cast<size_t>(at)] ? &l.last.values[static_cast<size_t>(at)] : nullptr;
}
template <bool view> Did tTake(Call& c) {  // take(index): a copy; look(index): the tensor itself
    Loaded&         l  = netOf(c);
    const long long at = c.whole(0, "index", 0);
    if (!known(c, l, at)) return Did::Raise;
    if (!l.ready) return c.raise("ValueError", "Tensor data is null. Run allocate_tensors() first");
    const Tensor* const t = tensorAt(l, static_cast<int>(at));
    if (!t || !*t) return c.raise("ValueError", "Tensor data is null. (The lab keeps what comes out of the layers in between only for an Interpreter with experimental_preserve_all_tensors=True.)");
    if constexpr (view)
        if (t->all.use_count() > 0 && !l.net->graph.fixed[static_cast<size_t>(at)]) return c.give(looksAt(c.m, *t));
    c.m.hold(t->all->size()), c.m.toil(t->all->size());
    return c.give(looksAt(c.m, copyOf(*t)));
}
Did tInvoke(Call& c) {  // invoke(threads)
    Loaded& l = netOf(c);
    if (!l.ready) return c.raise("RuntimeError", "Invoke called on model that is not ready.");
    if (c.f.stage == 0 && looked(l)) return unsafe(c);
    NetworkFault fault{"", 0};
    const auto   inputs = [&l] {
        std::vector<std::pair<int, Tensor>> in;
        for (const auto& [at, t] : l.given) in.emplace_back(at, copyOf(t));
        return in;
    };
    const long long threads = c.whole(0, "threads", 1);
    if (workOut(c, l, threads, inputs, fault) == Did::Again) return Did::Again;
    if (fault.code) {
        l.last.out.assign(l.net->graph.out.size(), Tensor());
        return c.raise("RuntimeError", fault.text);
    }
    finished(c, l, threads);
    for (Tensor& t : l.last.out)
        if (t && t.all.use_count() > 1) t = copyOf(t);
    return c.nothing();
}
Did tReset(Call& c) { return netOf(c).memory.clear(), c.nothing(); }
Did tKeeps(Call& c) { return netOf(c).keeps = c.yes(0, "keeps", true), c.nothing(); }
Did tSignatures(Call& c) {  // [(key, [(name, index)] of the inputs, the same of the outputs)]
    std::vector<Value> all;
    for (const Signature& s : netOf(c).net->signatures) {
        std::vector<Value> side[2];
        for (int k = 0; k < 2; ++k)
            for (const auto& [name, at] : k ? s.out : s.in) side[k].push_back(c.m.list({c.m.str(name), Value::of(at)}, Sort::Tuple));
        all.push_back(c.m.list({c.m.str(s.key), c.m.list(std::move(side[0])), c.m.list(std::move(side[1]))}, Sort::Tuple));
    }
    return c.give(c.m.list(std::move(all)));
}

// ---- microlite's way: number after number ---------------------------------------------------------------------------------------------------
// slot(0 an input, 1 an output, which)
Did mSlot(Call& c) {
    Loaded&                 l     = netOf(c);
    const bool              out   = c.whole(0, "out", 0) != 0;
    const long long         at    = c.whole(1, "which", 0);
    const std::vector<int>& those = out ? l.net->graph.out : l.net->graph.in;
    if (at < 0 || at >= static_cast<long long>(those.size())) return c.raise("ValueError", std::string("there is no ") + (out ? "output" : "input") + " tensor " + std::to_string(at));
    Slot* const s = c.m.make<Slot>();
    s->whose = c.self, s->out = out, s->at = static_cast<int>(at);
    return c.give(Value::of(static_cast<Object*>(s)));
}
struct Place {
    const Port* port;
    Tensor*     t;
};
Place placeOf(const Call& c, bool filled = true) {
    const Slot& s = *static_cast<Slot*>(c.self.o);
    Loaded&     l = *static_cast<Loaded*>(s.whose.o);
    const int   at = (s.out ? l.net->graph.out : l.net->graph.in)[static_cast<size_t>(s.at)];
    if (s.out && l.last.out.size() < l.net->graph.out.size()) l.last.out.resize(l.net->graph.out.size());
    const Place p{&l.net->graph.ports[static_cast<size_t>(at)], s.out ? &l.last.out[static_cast<size_t>(s.at)] : &l.given[at]};
    if (filled && !*p.t) throw Trouble{"RuntimeError", "there is nothing in this tensor: it has no memory yet, or the last run has failed"};
    return p;
}
bool within(Call& c, const Place& p, long long i) {
    if (i >= 0 && i < p.t->count()) return true;
    return c.raise("IndexError", "the tensor has " + std::to_string(p.t->count()) + " numbers, so there is no " + std::to_string(i)), false;
}
Did sGet(Call& c) {  // getValue(i)
    const Place     p = placeOf(c);
    const long long i = c.whole(0, "index", 0);
    if (!within(c, p, i)) return Did::Raise;
    const char* const from = p.t->at() + i * sizeOf(p.t->kind);
    if (isWhole(p.t->kind)) {
        Big x;
        return take(p.t->kind, from, 0, 1, &x), c.give(Value::of(x));
    }
    double x;
    return take(p.t->kind, from, 0, 1, &x), c.give(Value::of(x));
}
Did sSet(Call& c) {  // setValue(i, value)
    const Place     p = placeOf(c);
    const long long i = c.whole(0, "index", 0);
    if (!within(c, p, i)) return Did::Raise;
    if (c.n < 2 || !c.pos[1].number()) return c.raise("TypeError", "can't convert " + std::string(c.n < 2 ? "NoneType" : c.m.typeName(c.pos[1])) + " to float");
    char* const to = p.t->at() + i * sizeOf(p.t->kind);
    if (isWhole(p.t->kind)) {
        const Big x = c.whole(1, "value", 0);
        put(p.t->kind, to, 0, 1, &x);
    } else {
        const double x = c.num(1, "value", 0.0);
        put(p.t->kind, to, 0, 1, &x);
    }
    return c.give(c.self);
}
Did sKind(Call& c) {  // getType(anything)
    std::string s = liteWord(placeOf(c, false).port->kind);
    return c.give(c.m.str("kTfLite" + s.substr(0, 1) + [&] { for (size_t k = 1; k < s.size(); ++k) if (s[k] >= 'A' && s[k] <= 'Z') s[k] = static_cast<char>(s[k] + 32); return s.substr(1); }()));
}
Did sQuantize(Call& c) {  // quantizeFloatToInt8(x)
    const Port&  p = *placeOf(c, false).port;
    const double scale = p.scale.empty() ? 1.0 : static_cast<double>(p.scale[0]), x = c.num(0, "value", 0.0) / scale + (p.zero.empty() ? 0.0 : static_cast<double>(p.zero[0]));
    return c.give(Value::of(static_cast<int>(static_cast<signed char>(static_cast<long long>(std::clamp(x, -1e15, 1e15))))));
}
Did sReal(Call& c) {  // quantizeInt8ToFloat(i)
    const Port& p = *placeOf(c, false).port;
    return c.give(Value::of((c.num(0, "value", 0.0) - (p.zero.empty() ? 0.0 : static_cast<double>(p.zero[0]))) * (p.scale.empty() ? 1.0 : static_cast<double>(p.scale[0]))));
}
// For sketches: their arrays are lists. about(): (name, kind, shape, scale, zero); fill(list): into the tensor; pour(list): what is in it.
Did sAbout(Call& c) {
    const Place p = placeOf(c);
    return c.give(c.m.list({c.m.str(p.port->name), c.m.str(nameOf(p.port->kind)), listOf(c.m, p.t->shape), Value::of(p.port->scale.empty() ? 0.0 : static_cast<double>(p.port->scale[0])), Value::of(p.port->zero.empty() ? 0LL : p.port->zero[0])}, Sort::Tuple));
}
template <bool out> Did sWhole(Call& c) {
    const Place p = placeOf(c);
    if (c.n < 1 || !c.pos[0].is(Sort::List)) return c.raise("TypeError", "a list is needed");
    std::vector<Value>& v = static_cast<List*>(c.pos[0].o)->v;
    const Number        k = p.t->kind;
    const size_t        n = static_cast<size_t>(p.t->count()), size = static_cast<size_t>(sizeOf(k));
    if (v.size() < n) return c.raise("IndexError", "the tensor has " + std::to_string(n) + " numbers, and the array " + std::to_string(v.size()));
    c.m.toil(n * 8);
    for (size_t i = 0; i < n; ++i) {
        char* const at = p.t->at() + i * size;
        double      x;
        Big         w;
        const bool  whole = isWhole(k);
        if constexpr (out) {
            if (whole) take(k, at, 0, 1, &w), v[i] = Value::of(w);
            else take(k, at, 0, 1, &x), v[i] = Value::of(x);
        } else {
            if (whole) w = v[i].t == Value::tFloat ? static_cast<Big>(v[i].f) : v[i].i, put(k, at, 0, 1, &w);
            else x = v[i].real(), put(k, at, 0, 1, &x);
        }
    }
    return c.nothing();
}
Did mLayers(Call& c) {  // layers(): the names of all kinds of layers in it
    std::vector<Value>    all;
    std::set<std::string> seen;
    for (const Node& n : netOf(c).net->graph.nodes)
        if (seen.insert(n.op).second) all.push_back(c.m.str(n.op));
    return c.give(c.m.list(std::move(all)));
}
Did mReserve(Call& c) {  // reserve(bytes): the arena, which has to be large enough
    Loaded&         l    = netOf(c);
    const long long has  = c.whole(0, "bytes", 0), needs = static_cast<long long>(l.net->arena());
    if (has < needs) return c.give(Value::of(needs));
    c.m.hold(static_cast<size_t>(has), static_cast<size_t>(has));
    l.room = static_cast<size_t>(has);
    return c.nothing();
}

// What is wrong with a network must not go past the program: it gets an exception.
template <Did (*fn)(Call&)> Did safely(Call& c) {
    try {
        return fn(c);
    } catch (const NetworkFault& f) {
        throw Trouble{"RuntimeError", f.text};
    }
}
const struct {
    Thing       of;
    const char* name;
    NativeFn    fn;
} kMethods[] = {{Thing::Network, "about", safely<nAbout>}, {Thing::Network, "ports", safely<nPorts>}, {Thing::Network, "run", safely<nRun>},
                {Thing::Network, "details", safely<tDetails>}, {Thing::Network, "allocate", safely<tAllocate>}, {Thing::Network, "resize", safely<tResize>},
                {Thing::Network, "put", safely<tPut>}, {Thing::Network, "take", safely<tTake<false>>}, {Thing::Network, "look", safely<tTake<true>>},
                {Thing::Network, "invoke", safely<tInvoke>}, {Thing::Network, "reset", safely<tReset>}, {Thing::Network, "keeps", safely<tKeeps>},
                {Thing::Network, "signatures", safely<tSignatures>}, {Thing::Network, "slot", safely<mSlot>}, {Thing::Network, "reserve", safely<mReserve>},
                {Thing::Tensor, "getValue", safely<sGet>}, {Thing::Tensor, "setValue", safely<sSet>}, {Thing::Tensor, "getType", safely<sKind>},
                {Thing::Tensor, "quantizeFloatToInt8", safely<sQuantize>}, {Thing::Tensor, "quantizeInt8ToFloat", safely<sReal>}, {Thing::Tensor, "about", safely<sAbout>},
                {Thing::Tensor, "fill", safely<sWhole<false>>}, {Thing::Tensor, "pour", safely<sWhole<true>>}, {Thing::Network, "layers", safely<mLayers>}};
const std::vector<Entry> kEntries = {{"read", safely<nRead>, 0, 0}};

}  // namespace

const std::vector<Entry>& networkEntries() { return kEntries; }
NativeFn networkMethod(const Gadget& g, const std::string& name) {
    for (const auto& k : kMethods)
        if (k.of == g.thing && name == k.name) return k.fn;
    return nullptr;
}

}  // namespace ckt
