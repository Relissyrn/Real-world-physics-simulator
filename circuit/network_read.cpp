// =============================================================================
//  circuit/network_read.cpp  -  files of neural networks: .onnx and .tflite
// =============================================================================
//  An .onnx is a tree of numbered fields (protobuf); a .tflite is one of tables that point
//  to each other (flatbuffers). Neither of them is trusted: every place is checked before it
//  is read, whatever the file says.
// =============================================================================
#include "network.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <set>

namespace ckt {
namespace {

using Bits = unsigned long long;
[[noreturn]] void damaged(const std::string& what) { throw NetworkFault{what, 7}; }
[[noreturn]] void foreign(const std::string& what) { throw NetworkFault{what, 1}; }  // the file is in order, but the lab cannot use it

// ---- protobuf ---------------------------------------------------------------------------------------------------------------------------------
struct Part2 {  // a piece of the file
    const char *at = nullptr, *end = nullptr;
    size_t      size() const { return static_cast<size_t>(end - at); }
    std::string text() const { return std::string(at, end); }
};
struct Field {
    int   number = 0, type = 0;
    Bits  n = 0;       // types 0, 1 and 5
    Part2 part;        // type 2
    double real() const {
        if (type == 5) {
            float               f;
            const std::uint32_t b = static_cast<std::uint32_t>(n);
            return std::memcpy(&f, &b, 4), f;
        }
        double d;
        return std::memcpy(&d, &n, 8), d;
    }
};
Bits varint(Part2& p) {
    Bits r = 0;
    for (int by = 0; by < 70; by += 7) {
        if (p.at >= p.end) damaged("the file ends in the middle of a number");
        const unsigned char c = static_cast<unsigned char>(*p.at++);
        if (by < 64) r |= static_cast<Bits>(c & 0x7F) << by;
        if (!(c & 0x80)) return r;
    }
    damaged("a number is too long");
}
Bits plainBits(Part2& p, size_t size) {
    if (p.size() < size) damaged("the file ends in the middle of a number");
    Bits r = 0;
    std::memcpy(&r, p.at, size);
    return p.at += size, r;
}
bool next(Part2& p, Field& f) {
    if (p.at >= p.end) return false;
    const Bits key = varint(p);
    f.number = static_cast<int>(key >> 3), f.type = static_cast<int>(key & 7);
    if (f.number <= 0) damaged("Protobuf parsing failed.");
    switch (f.type) {
        case 0: f.n = varint(p); break;
        case 1: f.n = plainBits(p, 8); break;
        case 5: f.n = plainBits(p, 4); break;
        case 2: {
            const Bits size = varint(p);
            if (size > p.size()) damaged("Protobuf parsing failed.");
            f.part = {p.at, p.at + size}, p.at += size;
            break;
        }
        default: damaged("Protobuf parsing failed.");
    }
    return true;
}
// Repeated numbers come one by one, or many in one field.
template <class F> void eachWhole(const Field& f, F&& add) {
    if (f.type != 2) return add(static_cast<long long>(f.n));
    for (Part2 p = f.part; p.at < p.end;) add(static_cast<long long>(varint(p)));
}
template <class F> void eachReal(const Field& f, bool wide, F&& add) {
    if (f.type != 2) return add(f.real());
    for (Part2 p = f.part; p.at < p.end;) {
        Field x;
        x.type = wide ? 1 : 5, x.n = plainBits(p, wide ? 8 : 4), add(x.real());
    }
}

// The numbers with which .onnx names the kinds.
bool kindOnnx(long long n, Number& k) {
    static const std::pair<int, Number> kAll[] = {{1, Number::F32}, {2, Number::U8}, {3, Number::I8}, {4, Number::U16}, {5, Number::I16}, {6, Number::I32}, {7, Number::I64}, {9, Number::Bool},
                                                {10, Number::F16}, {11, Number::F64}, {12, Number::U32}, {13, Number::U64}, {14, Number::C64}, {15, Number::C128}};
    for (const auto& a : kAll)
        if (a.first == n) return k = a.second, true;
    return false;
}
std::string kindWords(long long n) {
    static const char* const kNames[] = {"", "", "", "", "", "", "", "", "texts", "", "", "", "", "", "", "", "numbers of 16 bits (bfloat16)"};
    return n >= 0 && n < 17 && *kNames[n] ? kNames[n] : "this kind of numbers (" + std::to_string(n) + ")";
}

struct OnnxReader {
    const Network::Others&           others;
    size_t                           room = size_t{1} << 30;  // bytes that weights may take
    std::vector<std::string>         texts   = {};
    std::map<std::string, long long> numbers = {};            // of the texts

    long long numberOf(const std::string& text) {
        const auto [k, fresh] = numbers.emplace(text, static_cast<long long>(texts.size()));
        if (fresh) texts.push_back(text);
        return k->second;
    }
    Tensor tensor(Part2 p, std::string* name = nullptr, bool* words = nullptr) {
        Shape              s;
        long long          type = 0, place = 0;
        Part2              raw;
        bool               hasRaw = false;
        std::vector<Field> given;
        std::string        file, offset, length;
        for (Field f; next(p, f);) switch (f.number) {
                case 1: eachWhole(f, [&](long long n) { s.push_back(n); }); break;
                case 2: type = static_cast<long long>(f.n); break;
                case 4: case 5: case 7: case 10: case 11: given.push_back(f); break;
                case 6: given.push_back(f); break;
                case 8: if (name) *name = f.part.text(); break;
                case 9: raw = f.part, hasRaw = true; break;
                case 13: {
                    std::string key, value;
                    for (Field e; next(f.part, e);) (e.number == 1 ? key : value) = e.part.text();
                    (key == "location" ? file : key == "offset" ? offset : length) = key == "location" || key == "offset" || key == "length" ? value : length;
                    break;
                }
                case 14: place = static_cast<long long>(f.n); break;
                default: break;
            }
        Number k = type == 8 ? Number::I64 : Number::F32;
        if (type != 8 && !kindOnnx(type, k)) foreign("a tensor holds " + kindWords(type) + ", which the lab does not know");
        if (words) *words = type == 8;
        double many = 1.0;
        for (long long n : s) {
            if (n < 0) damaged("a tensor has a negative size");
            many *= static_cast<double>(n);
        }
        const double bytes = many * sizeOf(k);
        if (bytes > static_cast<double>(room)) foreign("its weights need more memory than the lab gives (1 GB)");
        room -= static_cast<size_t>(bytes);
        Tensor       t(k, s);
        const size_t size = static_cast<size_t>(sizeOf(k)), n = static_cast<size_t>(t.count());
        std::string  beside;
        if (place == 1) {
            if (!others || !others(file, beside)) foreign("its weights are in another file, which is not here: " + file);
            const size_t from = offset.empty() ? 0 : static_cast<size_t>(std::strtoull(offset.c_str(), nullptr, 10));
            if (from > beside.size() || beside.size() - from < n * size) damaged("the file with its weights is too short: " + file);
            raw = {beside.data() + from, beside.data() + from + n * size}, hasRaw = true;
        }
        if (hasRaw) {
            if (raw.size() != n * size) damaged("a tensor has " + std::to_string(raw.size()) + " bytes instead of " + std::to_string(n * size));
            if (n) std::memcpy(t.at(), raw.at, raw.size());
            return t;
        }
        size_t     i   = 0;
        const auto add = [&](auto x) {
            if (i >= n * (isPair(k) ? 2 : 1)) damaged("a tensor has more numbers than places");
            const Number one = k == Number::C64 ? Number::F32 : k == Number::C128 ? Number::F64 : k;
            put(one, t.at() + i++ * static_cast<size_t>(sizeOf(one)), 0, 1, &x);
        };
        for (const Field& f : given) {
            if ((f.number == 6) != (type == 8)) damaged("a tensor has numbers of another kind than it says");
            if (f.number == 6) add(static_cast<Big>(numberOf(f.part.text())));
            else if (f.number == 4) eachReal(f, false, add);
            else if (f.number == 10) eachReal(f, true, add);
            else if (k == Number::F16) eachWhole(f, [&](long long x) { add(ofHalf(static_cast<unsigned>(x) & 0xFFFFu)); });  // (its bits stand there as whole numbers)
            else eachWhole(f, [&](long long x) { add(static_cast<Big>(f.number == 5 ? static_cast<int>(x) : x)); });
        }
        if (i != n * (isPair(k) ? 2 : 1)) damaged("a tensor has fewer numbers than places");
        return t;
    }

    // What the model says about one of its tensors. What a classifier gives may also be tables: they come from its labels.
    Port port(Part2 p, bool given = false) {
        Port r;
        for (Field f; next(p, f);) {
            if (f.number == 1) r.name = f.part.text();
            if (f.number != 2) continue;
            for (Field type; next(f.part, type);) {
                if (type.number == 6) continue;
                if (type.number == 4 && given) {
                    r.table = true;
                    continue;
                }
                if (type.number != 1) foreign("'" + r.name + "' is not a tensor but a list or a table, which the lab does not know");
                for (Field t; next(type.part, t);) {
                    if (t.number == 1 && t.n == 8) r.words = true, r.kind = Number::I64;
                    else if (t.number == 1 && !kindOnnx(static_cast<long long>(t.n), r.kind)) foreign("'" + r.name + "' holds " + kindWords(static_cast<long long>(t.n)) + ", which the lab does not know");
                    if (t.number != 2) continue;
                    r.known = true;
                    for (Field d; next(t.part, d);) {
                        if (d.number != 1) continue;
                        long long   n = -1;
                        std::string open;
                        for (Field e; next(d.part, e);) {
                            if (e.number == 1) n = static_cast<long long>(e.n);
                            if (e.number == 2) open = e.part.text();
                        }
                        r.shape.push_back(n >= 0 ? n : -1), r.open.push_back(open);
                    }
                }
            }
        }
        return r;
    }

    using Names = std::map<std::string, int>;
    struct Scope {
        Graph*       g;
        Names        names;
        const Scope* outer;
        std::vector<std::string>* borrowed;  // what a graph within takes from the one around it
    };
    static int placeOf(Scope& s, const std::string& name) {
        const auto known = s.names.find(name);
        if (known != s.names.end()) return known->second;
        const int at = static_cast<int>(s.g->ports.size());
        Port      p;
        p.name = name;
        s.g->ports.push_back(p), s.g->fixed.emplace_back(), s.names[name] = at;
        return at;
    }
    int taken(Scope& s, const std::string& name) {  // by a layer
        if (name.empty()) return -1;
        if (s.names.count(name) || !s.outer) {
            if (!s.names.count(name)) throw NetworkFault{"Invalid model. Node input '" + name + "' is not a graph input, initializer, or output of a previous node.", 2};
            return s.names[name];
        }
        const int at = placeOf(s, name);
        s.g->borrowed.push_back(at), s.borrowed->push_back(name);
        return at;
    }
    std::shared_ptr<Graph> graph(Part2 p, const Scope* outer, std::vector<std::string>* borrowed, int deep = 0) {
        if (deep > 8) damaged("its graphs lie too deep within each other");
        const auto r = std::make_shared<Graph>();
        Scope      s{r.get(), {}, outer, borrowed};
        if (borrowed) r->first = borrowed->size();
        std::vector<Part2> nodes, outs, told;
        for (Field f; next(p, f);) switch (f.number) {
                case 1: nodes.push_back(f.part); break;
                case 2: r->name = f.part.text(); break;
                case 10: r->about = f.part.text(); break;
                case 5: {
                    std::string name;
                    bool        words = false;
                    Tensor      t     = tensor(f.part, &name, &words);
                    const int   at    = placeOf(s, name);
                    Port&       q     = r->ports[static_cast<size_t>(at)];
                    q.kind = t.kind, q.shape = t.shape, q.known = true, q.words = words;
                    r->fixed[static_cast<size_t>(at)] = std::move(t);
                    break;
                }
                case 11: {
                    const Port q  = port(f.part);
                    const int  at = placeOf(s, q.name);
                    if (!r->fixed[static_cast<size_t>(at)]) r->ports[static_cast<size_t>(at)] = q;
                    r->in.push_back(at);
                    break;
                }
                case 12: outs.push_back(f.part); break;
                case 13: told.push_back(f.part); break;
                case 15: foreign("weights that leave out their zeros (sparse ones) cannot be read here");
                default: break;
            }
        // (Older files have the weights among the inputs too.)
        for (int at : r->in)
            if (r->fixed[static_cast<size_t>(at)]) r->spare.push_back(at);
        r->in.erase(std::remove_if(r->in.begin(), r->in.end(), [&](int at) { return static_cast<bool>(r->fixed[static_cast<size_t>(at)]); }), r->in.end());
        r->nodes.reserve(nodes.size());
        for (const Part2& n : nodes) r->nodes.push_back(node(n, s, deep)), follow(*r, r->nodes.back());
        for (const Part2& o : outs) {
            const Port q  = port(o, !outer);
            int        at = s.names.count(q.name) ? s.names[q.name] : outer ? taken(s, q.name) : -1;
            if (at < 0) damaged("no layer gives its output '" + q.name + "'");
            Port& is = r->ports[static_cast<size_t>(at)];
            if (q.words != is.words && !q.table && std::all_of(r->nodes.begin(), r->nodes.end(), [](const Node& n) { return n.fn || n.op == "ZipMap"; })) damaged("its output '" + q.name + "' is not of the kind that it says");
            if (!r->fixed[static_cast<size_t>(at)]) is = q;
            r->out.push_back(at);
        }
        for (const Part2& t : told) {
            const Port q = port(t, true);
            if (const auto known = s.names.find(q.name); known != s.names.end() && !r->ports[static_cast<size_t>(known->second)].known && r->ports[static_cast<size_t>(known->second)].words == q.words) r->ports[static_cast<size_t>(known->second)] = q;
        }
        return r;
    }
    // Which tensors are texts. As these are kept as numbers, a layer can deal with them only if it moves them about or looks for equal ones.
    void follow(Graph& g, Node& n) {
        static const std::set<std::string> kMove = {"Identity", "Reshape", "Squeeze", "Unsqueeze", "Flatten", "Transpose", "Gather", "GatherElements", "GatherND", "Slice", "Concat", "Split", "Expand", "Tile", "ArrayFeatureExtractor"},
                                           kLook = {"Equal", "OneHotEncoder", "LabelEncoder", "CategoryMapper", "Shape", "Size"};
        const auto words = [&](size_t k) { return k < n.in.size() && n.in[k] >= 0 && g.ports[static_cast<size_t>(n.in[k])].words; };
        const auto has   = [&](const char* name) { return n.with.count(name) != 0; };
        bool       some = false, out = false;
        for (size_t k = 0; k < n.in.size(); ++k) some = some || words(k);
        if (n.op == "ZipMap" || !n.fn) return;
        if (n.op == "Cast") {
            const auto to = n.with.find("to");
            out           = to != n.with.end() && to->second.i == 8;
            if (out != some) foreign(out ? "it makes texts of numbers, which the lab does not know" : "it makes numbers of texts, which the lab does not know");
            if (out) n.fn = opNamed("", "Identity");
        } else if (n.op == "Constant" && (has("value_string") || has("value_strings"))) {
            Attribute x = n.with[has("value_string") ? "value_string" : "value_strings"];
            x.i = numberOf(x.s), out = true;
            n.with = {{has("value_string") ? "value_int" : "value_ints", x}};
        } else if (n.op == "Constant") out = has("value") && n.with["value"].texts;
        else if (n.op == "LabelEncoder") out = has("values_strings") || (has("classes_strings") && !some);
        else if (n.op == "CategoryMapper") out = !some;
        else if (n.op == "Where") out = words(1);
        else if (kMove.count(n.op)) out = words(0);
        else if (some && !kLook.count(n.op)) foreign("its layer " + n.op + " works on texts, which the lab does not know");
        if (out && (n.op == "LabelEncoder" || n.op == "CategoryMapper")) {  // (what stands for all others)
            Attribute& x = n.with["default_string"];
            x.i          = numberOf(x.s.empty() ? "_Unused" : x.s);
        }
        const bool sorts = has("classlabels_strings") && !n.with["classlabels_strings"].words.empty();
        for (size_t k = 0; k < n.out.size(); ++k)
            if (n.out[k] >= 0) g.ports[static_cast<size_t>(n.out[k])].words = out || (sorts && k == 0);
    }
    Node node(Part2 p, Scope& s, int deep) {
        Node                     n;
        std::vector<std::string> outs, borrowed;
        std::vector<Part2>       with;
        for (Field f; next(p, f);) switch (f.number) {
                case 1: n.in.push_back(taken(s, f.part.text())); break;
                case 2: outs.push_back(f.part.text()); break;
                case 3: n.name = f.part.text(); break;
                case 4: n.op = f.part.text(); break;
                case 5: with.push_back(f.part); break;
                case 7: n.domain = f.part.text(); break;
                default: break;
            }
        if (n.domain == "ai.onnx") n.domain.clear();
        for (Part2 a : with) {
            Attribute          x;
            std::string        name;
            std::vector<Part2> graphs;
            for (Field f; next(a, f);) switch (f.number) {
                    case 1: name = f.part.text(); break;
                    case 2: x.f = f.real(); break;
                    case 3: x.i = static_cast<long long>(f.n); break;
                    case 4: x.s = f.part.text(); break;
                    case 5: x.tensor = tensor(f.part, nullptr, &x.texts); break;
                    case 6: graphs.push_back(f.part); break;
                    case 7: eachReal(f, false, [&](double v) { x.floats.push_back(v); }); break;
                    case 8: eachWhole(f, [&](long long v) { x.ints.push_back(v); }); break;
                    case 9: x.words.push_back(f.part.text()); break;
                    default: break;
                }
            if (name.size() > 7 && name.compare(name.size() - 7, 7, "strings") == 0)
                for (const std::string& w : x.words) x.ints.push_back(numberOf(w));
            if (!graphs.empty()) x.graph = graph(graphs[0], &s, &borrowed, deep + 1);
            n.with[name] = std::move(x);
        }
        n.own = n.in.size();
        for (const std::string& name : borrowed) n.in.push_back(taken(s, name));
        for (const std::string& o : outs) n.out.push_back(o.empty() ? -1 : placeOf(s, o));
        n.fn    = opNamed(n.domain, n.op);
        n.ready = readyFor(n);
        return n;
    }

    // scikit-learn's classifiers end with a ZipMap, which makes tables of their rows.
    static void label(Network& r) {
        Graph& g = r.graph;
        for (size_t k = 0; k < g.out.size(); ++k) {
            const std::string name = g.ports[static_cast<size_t>(g.out[k])].name;
            const auto        n    = std::find_if(g.nodes.begin(), g.nodes.end(), [&](const Node& x) { return x.op == "ZipMap" && !x.out.empty() && x.out[0] == g.out[k] && !x.in.empty() && x.in[0] >= 0; });
            if (n == g.nodes.end()) {
                if (g.ports[static_cast<size_t>(g.out[k])].table) foreign("its output '" + name + "' is a list or a table, which the lab does not know");
                continue;
            }
            Labels l;
            l.name = name;
            for (const char* what : {"classlabels_int64s", "classlabels_ints"})
                if (const auto a = n->with.find(what); a != n->with.end()) l.numbers = a->second.ints;
            if (const auto a = n->with.find("classlabels_strings"); a != n->with.end()) l.words = a->second.words;
            g.out[k]    = n->in[0];
            r.labels[k] = l;
        }
        g.nodes.erase(std::remove_if(g.nodes.begin(), g.nodes.end(), [](const Node& n) { return n.op == "ZipMap"; }), g.nodes.end());
    }

    std::shared_ptr<Network> read(const std::string& file) {
        const auto r = std::make_shared<Network>();
        Part2      p{file.data(), file.data() + file.size()}, body;
        bool       some = false;
        for (Field f; next(p, f);) switch (f.number) {
                case 1: r->version = static_cast<int>(f.n); break;
                case 2: r->producer = f.part.text(); break;
                case 3: r->madeBy = f.part.text(); break;
                case 4: r->domain = f.part.text(); break;
                case 5: r->number = static_cast<long long>(f.n); break;
                case 6: r->description = f.part.text(); break;
                case 7: body = f.part, some = true; break;
                case 8: {
                    std::string domain;
                    int         set = 0;
                    for (Field e; next(f.part, e);)
                        if (e.number == 1) domain = e.part.text();
                        else if (e.number == 2) set = static_cast<int>(e.n);
                    if (domain.empty() || domain == "ai.onnx") r->set = set;
                    break;
                }
                case 14: {
                    std::string key, value;
                    for (Field e; next(f.part, e);) (e.number == 1 ? key : value) = e.part.text();
                    r->notes.emplace_back(key, value);
                    break;
                }
                case 25: foreign("it has functions of its own, which the lab does not know");
                default: break;
            }
        if (!some) throw NetworkFault{"No graph was found in the protobuf.", 2};
        if (r->set == 0) r->set = 1;
        r->graph = std::move(*graph(body, nullptr, nullptr));
        label(*r);
        r->texts = std::move(texts);
        return r;
    }
};

// ---- flatbuffers ------------------------------------------------------------------------------------------------------------------------------
struct Table {
    const std::string* all = nullptr;
    size_t             at  = 0;
    explicit operator bool() const { return all != nullptr; }
    template <class T> static T get(const std::string& s, size_t at) {
        if (at > s.size() || s.size() - at < sizeof(T)) damaged("the file is damaged: a place lies behind its end");
        T x;
        return std::memcpy(&x, s.data() + at, sizeof(T)), x;
    }
    size_t field(int i) const {  // where it is; 0: it is not there
        if (!all) return 0;
        const long long    back  = get<int>(*all, at);
        const long long    table = static_cast<long long>(at) - back;
        if (table < 0) damaged("the file is damaged");
        const size_t       v     = static_cast<size_t>(table), slot = 4 + 2 * static_cast<size_t>(i);
        const unsigned     size  = get<unsigned short>(*all, v);
        const unsigned     off   = slot + 2 <= size ? get<unsigned short>(*all, v + slot) : 0u;
        return off ? at + off : 0;
    }
    template <class T> T value(int i, T otherwise) const {
        const size_t f = field(i);
        return f ? get<T>(*all, f) : otherwise;
    }
    static size_t follow(const std::string& s, size_t f) { return f + get<unsigned>(s, f); }
    Table table(int i) const {
        const size_t f = field(i);
        return f ? Table{all, follow(*all, f)} : Table{};
    }
    size_t vector(int i, size_t& n, size_t size) const {  // where the first one lies
        const size_t f = field(i);
        n              = 0;
        if (!f) return 0;
        const size_t v = follow(*all, f);
        n              = get<unsigned>(*all, v);
        if ((all->size() - v - 4) / size < n) damaged("the file is damaged: a list goes on behind its end");
        return v + 4;
    }
    std::string text(int i) const {
        size_t       n;
        const size_t v = vector(i, n, 1);
        return v ? all->substr(v, n) : "";
    }
    template <class T> std::vector<T> list(int i) const {
        size_t         n;
        const size_t   v = vector(i, n, sizeof(T));
        std::vector<T> r(n);
        if (n) std::memcpy(r.data(), all->data() + v, n * sizeof(T));
        return r;
    }
    std::vector<Table> tables(int i) const {
        size_t             n;
        const size_t       v = vector(i, n, 4);
        std::vector<Table> r;
        for (size_t k = 0; k < n; ++k) r.push_back({all, follow(*all, v + 4 * k)});
        return r;
    }
};

bool kindLite(int n, Number& k) {
    static const std::pair<int, Number> kAll[] = {{0, Number::F32}, {1, Number::F16}, {2, Number::I32}, {3, Number::U8}, {4, Number::I64}, {6, Number::Bool}, {7, Number::I16}, {8, Number::C64}, {9, Number::I8}, {10, Number::F64}, {12, Number::U64}, {15, Number::U32}, {16, Number::U16}};
    for (const auto& a : kAll)
        if (a.first == n) return k = a.second, true;
    return false;
}

// The options of a layer lie in a table of their own; these are the ones that matter, by the number of that table.
struct Option {
    int         table, field;
    const char* name;
    char        type;  // i: 4 bytes, b: 1 byte, f: a number with a point, v: a list, y: a byte that is 1 if it is not there
};
constexpr Option kOptions[] = {
    {1, 0, "padding", 'b'}, {1, 1, "stride_w", 'i'}, {1, 2, "stride_h", 'i'}, {1, 3, "activation", 'b'}, {1, 4, "dilation_w", 'i'}, {1, 5, "dilation_h", 'i'},
    {2, 0, "padding", 'b'}, {2, 1, "stride_w", 'i'}, {2, 2, "stride_h", 'i'}, {2, 3, "multiplier", 'i'}, {2, 4, "activation", 'b'}, {2, 5, "dilation_w", 'i'}, {2, 6, "dilation_h", 'i'},
    {5, 0, "padding", 'b'}, {5, 1, "stride_w", 'i'}, {5, 2, "stride_h", 'i'}, {5, 3, "filter_w", 'i'}, {5, 4, "filter_h", 'i'}, {5, 5, "activation", 'b'},
    {6, 0, "rank", 'i'}, {6, 1, "activation", 'b'}, {8, 0, "activation", 'b'}, {8, 1, "weights_format", 'b'}, {8, 2, "keep_dims", 'b'}, {9, 0, "beta", 'f'}, {10, 0, "axis", 'i'}, {10, 1, "activation", 'b'},
    {11, 0, "activation", 'b'}, {12, 0, "activation", 'b'}, {15, 2, "align_corners", 'b'}, {15, 3, "half_pixel", 'b'}, {17, 0, "shape", 'v'}, {21, 0, "activation", 'b'}, {23, 0, "axis", 'i'}, {23, 1, "batch_dims", 'i'},
    {27, 0, "keep_dims", 'b'}, {28, 0, "activation", 'b'}, {29, 0, "activation", 'b'}, {30, 0, "axes", 'v'}, {32, 0, "begin_mask", 'i'}, {32, 1, "end_mask", 'i'}, {32, 2, "ellipsis_mask", 'i'}, {32, 3, "new_mask", 'i'}, {32, 4, "shrink_mask", 'i'},
    {35, 0, "num", 'i'}, {37, 1, "to", 'b'}, {40, 0, "to", 'b'}, {49, 0, "padding", 'b'}, {49, 1, "stride_w", 'i'}, {49, 2, "stride_h", 'i'}, {49, 3, "activation", 'b'}, {59, 1, "axis", 'i'}, {64, 1, "axis", 'i'},
    {71, 0, "activation", 'b'}, {71, 1, "cell_clip", 'f'}, {71, 2, "proj_clip", 'f'}, {71, 3, "time_major", 'b'}, {74, 0, "align_corners", 'b'}, {74, 1, "half_pixel", 'b'}, {75, 0, "alpha", 'f'}, {77, 0, "mode", 'b'},
    {79, 0, "num", 'i'}, {101, 0, "adj_x", 'b'}, {101, 1, "adj_y", 'b'}, {116, 0, "approximate", 'b'}, {19, 0, "block", 'i'}, {94, 0, "block", 'i'}, {55, 0, "to", 'b'}, {57, 0, "to", 'b'}, {102, 0, "exclusive", 'b'}, {102, 1, "reverse", 'b'}};

std::shared_ptr<Network> readLite(const std::string& file) {
    const auto r = std::make_shared<Network>();
    r->lite      = true;
    const Table model{&file, Table::get<unsigned>(file, 0)};
    r->version     = static_cast<int>(model.value<unsigned>(0, 0));
    r->description = model.text(3);
    r->producer    = "TensorFlow Lite";
    struct Code {
        int         is;
        std::string own;
    };
    std::vector<Code> codes;
    for (const Table& t : model.tables(1)) codes.push_back({std::max(static_cast<int>(t.value<signed char>(0, 0)), t.value<int>(3, 0)), t.text(1)});
    const std::vector<Table> buffers = model.tables(4), graphs = model.tables(2);
    for (const Table& note : model.tables(6)) r->notes.emplace_back(note.text(0), "");
    if (graphs.empty()) damaged("there is no network in the file");
    const Table& g = graphs[0];
    Graph&       to = r->graph;
    to.name = g.text(4);
    for (const Table& t : g.tables(0)) {
        Port p;
        const int type = t.value<signed char>(1, 0);
        p.name = t.text(3), p.known = true, p.variable = t.value<unsigned char>(5, 0) != 0;
        if (!kindLite(type, p.kind)) foreign("the tensor '" + p.name + "' holds a kind of numbers that the lab does not know (" + std::to_string(type) + ")");
        for (int n : t.list<int>(0)) p.shape.push_back(n);
        if (const std::vector<int> open = t.list<int>(7); open.size() == p.shape.size())
            for (size_t k = 0; k < open.size(); ++k)
                if (open[k] < 0) p.open.resize(open.size()), p.open[k] = "?";
        if (const Table q = t.table(4)) {
            p.scale = q.list<float>(2), p.zero = q.list<long long>(3);
            p.axis = static_cast<size_t>(std::max(0, q.value<int>(6, 0)));
            p.zero.resize(p.scale.size(), 0);
        }
        Tensor         fixed;
        const unsigned buffer = t.value<unsigned>(2, 0);
        if (buffer > 0 && buffer < buffers.size()) {
            size_t       n    = 0;
            const size_t from = buffers[buffer].vector(0, n, 1);
            if (n > 0) {
                double many = sizeOf(p.kind);
                for (long long k : p.shape) many *= static_cast<double>(k);
                if (many != static_cast<double>(n)) damaged("the weights '" + p.name + "' have " + std::to_string(n) + " bytes instead of " + std::to_string(static_cast<long long>(many)));
                fixed = Tensor(p.kind, p.shape);
                std::memcpy(fixed.at(), file.data() + from, n);
            } else if (buffers[buffer].value<unsigned long long>(1, 0) > 1) {
                foreign("its weights lie behind the end of the tables: such large files cannot be read here");
            }
        }
        to.ports.push_back(std::move(p)), to.fixed.push_back(std::move(fixed));
    }
    const auto within = [&](int at) {
        if (at < -1 || at >= static_cast<int>(to.ports.size())) damaged("the file is damaged: there is no tensor " + std::to_string(at));
        return at;
    };
    if (to.ports.empty()) damaged("there is no network in the file");
    for (int at : g.list<int>(1)) to.in.push_back(std::max(0, within(at)));
    for (int at : g.list<int>(2)) to.out.push_back(std::max(0, within(at)));
    for (const Table& t : model.tables(7)) {
        Signature s;
        s.key = t.text(2);
        if (t.value<unsigned>(4, 0) != 0) continue;  // (of another network in the file)
        for (int which = 0; which < 2; ++which)
            for (const Table& one : t.tables(which)) (which ? s.out : s.in).emplace_back(one.text(0), std::max(0, within(static_cast<int>(std::min(one.value<unsigned>(1, 0), 0x7FFFFFFFu)))));
        r->signatures.push_back(std::move(s));
    }
    for (const Table& o : g.tables(3)) {
        const unsigned code = o.value<unsigned>(0, 0);
        if (code >= codes.size()) damaged("the file is damaged: there is no operator " + std::to_string(code));
        Node n;
        n.lite = true;
        n.op   = codes[code].is == 32 ? codes[code].own : liteName(codes[code].is);
        n.fn   = codes[code].is == 32 ? nullptr : liteNamed(codes[code].is);
        if (n.op.empty()) n.op = "operator " + std::to_string(codes[code].is);
        for (int at : o.list<int>(1)) n.in.push_back(within(at));
        for (int at : o.list<int>(2)) n.out.push_back(within(at));
        n.own = n.in.size();
        const int options = o.value<unsigned char>(3, 0);
        if (const Table t = o.table(4))
            for (const Option& k : kOptions) {
                if (k.table != options) continue;
                Attribute a;
                if (k.type == 'f') a.f = t.value<float>(k.field, 0.0f);
                else if (k.type == 'v') for (int x : t.list<int>(k.field)) a.ints.push_back(x);
                else if (k.type == 'b') a.i = t.value<signed char>(k.field, 0);
                else a.i = t.value<int>(k.field, std::strncmp(k.name, "dilation", 8) == 0 ? 1 : 0);
                n.with[k.name] = a;
            }
        to.nodes.push_back(std::move(n));
    }
    return r;
}

// After which layer nobody needs a tensor any more.
void finish(Graph& g) {
    g.last.assign(g.ports.size(), -1);
    for (size_t k = 0; k < g.nodes.size(); ++k)
        for (int at : g.nodes[k].in)
            if (at >= 0) g.last[static_cast<size_t>(at)] = static_cast<int>(k);
    for (int at : g.out) g.last[static_cast<size_t>(at)] = static_cast<int>(g.nodes.size());
    for (Node& n : g.nodes)
        for (auto& a : n.with)
            if (a.second.graph) finish(*a.second.graph);
}

}  // namespace

std::shared_ptr<Network> Network::read(const std::string& file, const Others& others) {
    std::shared_ptr<Network> r;
    if (file.size() >= 8 && file.compare(4, 4, "TFL3") == 0) r = readLite(file);
    else {
        OnnxReader reader{others};
        r = reader.read(file);
    }
    r->bytes = file.size();
    finish(r->graph);
    return r;
}

}  // namespace ckt
