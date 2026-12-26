// =============================================================================
//  circuit/network.hpp  -  neural networks
// =============================================================================
//  A network is a list of layers. Each takes some tensors (numbers along several axes)
//  and makes others of them. The files in which people pass networks on can be read: .onnx
//  (what PyTorch and scikit-learn write, for example) and .tflite (what small boards run).
//
//    network_read.cpp    the two kinds of files
//    network.cpp         running one, what it needs in memory, and how long the real boards take
//    network_ops.cpp     layers that work on each number by itself, or only move numbers about
//    network_sums.cpp    layers that multiply and add up: matrices, convolutions, memory cells
//    network_hands.cpp   the loops that take nearly all of the time, shared by the PC's cores
//    network_lite.cpp    those of .tflite, with its numbers of 8 bits
//    network_python.cpp  what programs see of them: onnxruntime, tflite_runtime, microlite
//    network_stages.cpp  and what people see of them (minds.hpp)
//
//  The results are those of the real libraries: with 8 bits to the last bit, with floating-
//  point numbers but for their last digits (they are added up in another order).
//
//  A file may be damaged, or say things that make no sense. So nothing in it is trusted: a
//  layer looks at the shapes that it gets before it reads or writes, and says what is wrong.
// =============================================================================
#pragma once

#include "arrays.hpp"

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace ckt {

constexpr size_t widthOf(Number k) { return "\1\1\1\2\2\4\4\10\10\2\4\10\10\20"[static_cast<size_t>(k)]; }  // bytes of a number: sizeOf(), but quick
[[noreturn]] void oddKind(Number k);
void              fits(Number k, const Shape& s);  // throws if a tensor cannot be that large

struct Tensor {
    Number                         kind = Number::F32;
    Shape                        shape;
    std::shared_ptr<std::string> all;  // its bytes; nothing: there is no such tensor
    Tensor() = default;
    Tensor(Number k, Shape s);           // all of them 0
    explicit  operator bool() const { return all != nullptr; }
    long long count() const;
    size_t    axes() const { return shape.size(); }
    char*     at() const { return &(*all)[0]; }
    template <class T> T* as() const {
        if (sizeof(T) != widthOf(kind)) oddKind(kind);
        return reinterpret_cast<T*>(at());
    }
};

// Something that has gone wrong while a network was read or run.
struct NetworkFault {
    std::string text;
    int         code = 1;  // that of onnxruntime: 1 it failed, 2 an argument, 7 the file, 9 a layer that is not known here
};
using StopFlag = const std::atomic<bool>*;  // true: nobody needs the result any more

struct Port {  // a tensor as the model describes it
    std::string              name;
    Number                     kind = Number::F32;
    Shape                    shape;           // -1: left open
    std::vector<std::string> open;            // the names of those ("batch"), as long as shape or empty
    bool                     known = false;   // the model tells its shape
    bool                     words = false, table = false;  // these are texts (their places in Network::texts), or tables of a classifier (Labels)
    bool                     variable = false;  // it is kept from one run to the next
    std::vector<float>       scale;           // of whole numbers that stand for others: (x - zero) * scale
    std::vector<long long>   zero;            // one for all, or one for each step along 'axis'
    size_t                   axis = 0;
};

struct Work {  // what a layer has to do
    double sums  = 0.0;  // products of floating-point numbers that are added up
    double sums8 = 0.0;  // the same with 8 bits
    double steps = 0.0;  // numbers that are handled in other ways
    void   operator+=(const Work& w) { sums += w.sums, sums8 += w.sums8, steps += w.steps; }
};

struct Graph;
struct Attribute {
    double                   f = 0.0;
    long long                i = 0;
    std::string              s;
    std::vector<double>      floats;
    Shape                    ints;
    std::vector<std::string> words;
    Tensor                   tensor;
    bool                     texts = false;      // the tensor is one of texts
    std::shared_ptr<Graph>   graph;
};
using Attributes = std::map<std::string, Attribute>;

struct Pass;
using LayerFn = void (*)(Pass&);
struct Ready {  // what a layer has laid out once for all runs
    virtual ~Ready() = default;
};
struct Node {
    std::string      op, name, domain;
    std::vector<int> in, out;           // which tensors of the graph; -1: left out
    Attributes       with;
    LayerFn          fn   = nullptr;
    bool             lite = false;      // of a .tflite: the channels come last
    size_t           own  = 0;          // so many of 'in' are its own; the others are what the graphs within it borrow
    std::shared_ptr<const Ready> ready;
};
struct Graph {
    std::string         name, about;
    std::vector<Port>   ports;
    std::vector<Tensor> fixed;          // the weights: as many as ports, most of them empty
    std::vector<Node>   nodes;
    std::vector<int>    in, out, borrowed;
    std::vector<int>    spare;          // weights that can be given like inputs
    size_t              first = 0;      // of a graph within a layer: where among all that the layer borrows its own begin
    std::vector<int>    last;           // the layer after which a tensor is no longer needed
};

// What a layer gets when it is run.
struct Pass {
    const Node&         n;
    const Graph&        g;
    int                 set;            // the version of the operators that the model was made for
    std::vector<Tensor> in, out;
    Work                work;
    StopFlag            stop = nullptr;

    bool            has(size_t i) const { return i < in.size() && in[i]; }
    const Tensor&   at(size_t i) const;
    const Tensor&   at(size_t i, size_t least, size_t most = 99) const;  // it must have so many axes
    const Tensor&   of(size_t i, long long many) const;                  // and here so many numbers
    long long       first(size_t i) const;                               // the number that an input consists of, as a whole one
    void            need(bool ok, const char* text) const { if (!ok) wrong(text); }
    void            goOn() const { if (stop && *stop) throw NetworkFault{"it was stopped"}; }  // in long loops
    Tensor&         make(size_t i, Number k, Shape s);
    bool            wants(size_t i) const { return i < n.out.size() && n.out[i] >= 0; }
    const Attribute* find(const char* name) const;
    double          number(const char* name, double otherwise) const;
    long long       whole(const char* name, long long otherwise) const;
    Shape           wholes(const char* name, Shape otherwise = {}) const;
    std::string     word(const char* name, const char* otherwise) const;
    Shape           list(size_t i, const char* name) const;  // whole numbers that older models have as an attribute, and newer ones as an input
    const Port&     portIn(size_t i) const { return port(n.in, i); }
    const Port&     portOut(size_t i) const { return port(n.out, i); }
    [[noreturn]] void wrong(const std::string& text) const;

private:
    const Port& port(const std::vector<int>& of, size_t i) const {
        if (i >= of.size() || of[i] < 0) wrong("it has too few inputs or outputs");
        return g.ports[static_cast<size_t>(of[i])];
    }
};

struct Layer {  // for those who look at a network
    std::string op, name, shape;
    double      weights = 0.0;
    Work        work;                   // of one run
};
struct Run {  // a network is run once
    std::vector<std::pair<int, Tensor>> in;       // which tensors of the graph are given
    bool                                keeps = false;  // what comes out of every layer is of interest too
    std::shared_ptr<const std::vector<char>> only;      // or that of some: by the tensors of the graph
    StopFlag                            stop  = nullptr;
    // ---- What comes of it
    std::vector<Tensor>                 out;
    std::vector<Tensor>                 values;   // those that it keeps, by the tensors of the graph
    std::vector<Layer>                  layers;   // and what each layer had to do
    Work                                work;     // and all together
    size_t                              peak = 0; // the most bytes that its tensors took at the same time, without the weights
};
// Of a classifier's output that is a table for each sample: it leads from the label to its probability (ZipMap).
struct Labels {
    std::string              name;
    std::vector<long long>   numbers;
    std::vector<std::string> words;               // or texts
};
struct Signature {  // names that a .tflite gives to some of its tensors
    std::string                              key;
    std::vector<std::pair<std::string, int>> in, out;
};

class Network {
public:
    using Others = std::function<bool(const std::string& name, std::string& file)>;  // files beside it, with the weights of large ones
    static std::shared_ptr<Network> read(const std::string& file, const Others& others = nullptr);   // throws NetworkFault

    bool                     lite = false;
    int                      set  = 0, version = 0;   // of the operators, and of the file's form
    long long                number = 0;              // that its maker has given it
    std::string              producer, description, domain, madeBy;
    std::vector<std::pair<std::string, std::string>> notes;
    std::map<size_t, Labels> labels;                  // of some outputs
    std::vector<std::string> texts;                   // all that stand in it: a tensor of texts holds their numbers
    std::vector<Signature>   signatures;
    Graph                    graph;
    size_t                   bytes = 0;               // the size of the file

    using Memory = std::map<int, Tensor>;             // what is kept from one run to the next
    void                run(Run& r, Memory* memory = nullptr) const;
    std::vector<Tensor> run(const std::vector<Tensor>& in, Memory* memory = nullptr) const;
    std::vector<Layer>  layers() const;
    double              weights() const;              // how many numbers it has learned
    const Node*         unknown() const;              // the first layer that the lab does not know
    size_t              arena() const;                // bytes that TensorFlow Lite Micro needs for it on a small board, about
};

// How fast a real board does it. Where the numbers come from is told in network.cpp.
struct NetworkPace {
    double sum, sum8, step, layer;            // seconds
    double time(const Work& w, size_t layers) const { return w.sums * sum + w.sums8 * sum8 + w.steps * step + static_cast<double>(layers) * layer; }
};
NetworkPace networkPace(const std::string& board, bool lite);

LayerFn opNamed(const std::string& domain, const std::string& name);   // of an .onnx: in one of these files
LayerFn sumsNamed(const std::string& domain, const std::string& name);
LayerFn learnedNamed(const std::string& name);
std::shared_ptr<const Ready> readyFor(const Node& n);
LayerFn liteNamed(int code);                                            // of a .tflite
const char* liteName(int code);
void runGraph(const Graph& g, int set, std::vector<Tensor>& values, Work& work, StopFlag stop, Run* told = nullptr);

// ---- For those who write layers ------------------------------------------------------------------------------------------------------------
Tensor convert(const Tensor& t, Number k);
Shape  numbersOf(const Tensor& t);                                   // as whole numbers
void   copyParts(size_t size, char* to, const Shape& toSteps, const char* from, const Shape& fromSteps, const Shape& shape);
Tensor turnedTo(const Tensor& t, const std::vector<size_t>& order);  // its axes in another order
Shape  spreadTo(const Shape& own, const Shape& shape, size_t size);  // the steps with which a smaller tensor fills a larger one, if it can
size_t axisOf(const Pass& o, long long axis, size_t axes);
Tensor viewOf(const Tensor& t, Shape s);                             // the same numbers in another shape

// ---- In network_hands.cpp --------------------------------------------------------------------------------------------------------------------
// The cores of this PC share a loop: work(k) for every k < pieces, in any order. What comes of it must not depend on who does which. (While they
// work for another network, or for a loop around this one, the caller does all of it.)
void share(size_t pieces, const std::function<void(size_t)>& work);
void shareRows(size_t rows, double sums, const std::function<void(size_t, size_t)>& work);  // work(from, to), if so many products are worth it
// c[m][n] += a[m][k] * b[k][n]; the other: b[n][k] lies across.
void addProducts(size_t m, size_t k, size_t n, const float* a, size_t aStep, const float* b, size_t bStep, float* c, size_t cStep);
void addDots(size_t m, size_t k, size_t n, const float* a, size_t aStep, const float* b, size_t bStep, float* c, size_t cStep);
void addSmall(size_t m, size_t k, size_t n, const short* a, const short* b, int* c);        // b[n][k] across, whole numbers
// to[i] += by[0] * from[0][i * step] + by[1] * from[1][i * step] + ..., and with factors that are others for each i
void addRows(size_t n, size_t terms, const float* by, const float* const* from, size_t step, float* to);
void addRows(size_t n, size_t terms, const short* by, const short* const* from, size_t step, int* to);
void addBoth(size_t n, size_t terms, const float* const* a, const float* const* b, float* to);
void addBoth(size_t n, size_t terms, const short* const* a, const short* const* b, int* to);
void addScaled(size_t n, const float* from, float by, float plus, float* to);               // to = from * by + plus
void clip(size_t n, const float* from, float low, float high, float* to);                   // (a NaN stays one)
// Numbers of 8 bits (false: they are of another kind, and nothing is done): from / by or from * by, rounded, zero added, kept within the kind; and back
bool toCodes(size_t n, const float* from, float by, int zero, Number k, char* to);
bool toCodes(size_t n, const int* from, float by, int zero, Number k, char* to);
bool toReals(size_t n, const char* from, Number k, int zero, float by, float* to);          // (from - zero) * by
bool toShorts(size_t n, const char* from, Number k, int zero, short* to);                   // from - zero
void turn(size_t rows, size_t across, size_t size, const char* from, char* to);             // the rows of a matrix become the columns of another

struct Window {  // how a filter goes over a picture
    Shape kernel, stride, before, after, wide, out;  // wide: the dilations
};
constexpr long long kLongAxis = 1000000000;  // no axis is longer, and nothing that is said about one is larger
inline bool sensible(const Shape& s, long long least) {  // all of them between that and kLongAxis
    for (long long x : s)
        if (x < least || x > kLongAxis) return false;
    return true;
}

}  // namespace ckt
