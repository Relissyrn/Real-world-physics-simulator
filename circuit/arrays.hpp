// =============================================================================
//  circuit/arrays.hpp  -  arrays of numbers, as numpy and ulab have them
// =============================================================================
//  An array is a row of bytes, a kind of number, and how many of them there are
//  along each axis. Several arrays can look at the same bytes: a[1:3], a.T and
//  a.reshape(2, 2) are such looks, and what is written into one shows in the others.
//
//  arrays.cpp has what the machine itself needs: arithmetic, indices, and how they are
//  written. numpy.cpp has the functions. Networks (network.hpp) take them and give them.
// =============================================================================
#pragma once

#include "machine.hpp"

#include <array>
#include <complex>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace ckt {

constexpr size_t kMostAxes = 8;
constexpr size_t kBlock    = 256;  // so many numbers are worked on at a time

using Shape = std::vector<long long>;
using Big   = long long;             // every kind of number is worked on as one of these three
using Pair  = std::complex<double>;

struct Array : Object {
    Number                         kind;
    Shape                        shape, steps;   // along each axis: how many there are, and how many bytes lie between two of them
    std::shared_ptr<std::string> all;            // the bytes; others may look at them too
    long long                    from   = 0;     // where in them the first number lies
    bool                         open   = true;  // it can be changed
    bool                         single = false; // it is given out as a number (a complex one, which a Value cannot hold)
    bool                         plain  = false; // and that one is Python's own: 2 + 3j
    Array(Number k, Shape s) : Object(Sort::Array), kind(k), shape(std::move(s)) {}
    size_t    bytes() const override { return all ? all->capacity() / static_cast<size_t>(std::max(1l, all.use_count())) : 0; }
    long long count() const {
        long long n = 1;
        for (long long s : shape) n *= s;
        return n;
    }
    char*     at() const { return &(*all)[0] + from; }
    long long along(size_t axis) const { return shape[axis]; }
};
struct Dtype : Object {  // what a.dtype gives (np.float32 itself is a function that makes such numbers)
    Number kind;
    explicit Dtype(Number k) : Object(Sort::Dtype), kind(k) {}
};

// ---- Kinds of numbers ------------------------------------------------------------------------------------------------------------
int         sizeOf(Number k);
const char* nameOf(Number k);                                // "float32"
const char* scalarName(Number k);                            // "numpy.float32"
inline bool isWhole(Number k) { return k <= Number::U64; }
inline bool isReal(Number k) { return k >= Number::F16 && k <= Number::F64; }
inline bool isPair(Number k) { return k >= Number::C64; }
Number        joined(Number a, Number b);                        // the least that both fit into
bool        kindNamed(const std::string& name, Number& k);   // "float32", "f4", "<u2", "B"
bool        kindIn(const Value& v, Number& k);               // np.float32, a.dtype, "float32", float
double      ofHalf(unsigned bits);
unsigned    toHalf(double x);

// So many numbers, one every 'step' bytes, are taken out of an array, or put into one.
void take(Number k, const char* from, long long step, size_t n, Big* to);
void take(Number k, const char* from, long long step, size_t n, double* to);
void take(Number k, const char* from, long long step, size_t n, Pair* to);
void put(Number k, char* to, long long step, size_t n, const Big* from);
void put(Number k, char* to, long long step, size_t n, const double* from);
void put(Number k, char* to, long long step, size_t n, const Pair* from);

// ---- Going over them ---------------------------------------------------------------------------------------------------------------
std::string shapeText(const Shape& s);                     // "(2, 3)"
std::string closeText(const Shape& s);                     // "(2,3)", as numpy's words about spreading have it
Shape       stepsOf(const Shape& s, int size);             // of numbers that lie one behind the other
bool        dense(const Array& a);                         // they do
Shape       spread(const Shape& a, const Shape& b);        // the shape that two arrays have together
Shape       stepsFor(const Array& a, const Shape& s);      // so that 'a' fills a larger shape

// Goes over arrays of one shape side by side, a row of up to kBlock numbers at a time: f(places, steps, how many).
template <size_t N, class F>
void goOver(const Shape& shape, const std::array<Shape, N>& steps, std::array<char*, N> at, F&& f) {
    // Axes with one element are left out, and those that lie within each other everywhere are one.
    Shape                n;
    std::array<Shape, N> s;
    for (size_t k = 0; k < shape.size(); ++k) {
        if (shape[k] == 0) return;
        if (shape[k] == 1) continue;
        bool within = !n.empty();
        for (size_t j = 0; j < N && within; ++j) within = s[j].back() == steps[j][k] * shape[k];
        if (within) n.back() *= shape[k];
        else n.push_back(shape[k]);
        for (size_t j = 0; j < N; ++j)
            if (within) s[j].back() = steps[j][k];
            else s[j].push_back(steps[j][k]);
    }
    if (n.empty()) {
        n.push_back(1);
        for (Shape& x : s) x.push_back(0);
    }
    const size_t             last = n.size() - 1;
    Shape                    i(n.size(), 0);
    std::array<long long, N> step{};
    for (size_t j = 0; j < N; ++j) step[j] = s[j][last];
    for (;;) {
        std::array<char*, N> here = at;
        for (long long done = 0; done < n[last];) {
            const size_t some = static_cast<size_t>(std::min(static_cast<long long>(kBlock), n[last] - done));
            f(here, step, some);
            done += static_cast<long long>(some);
            if (done < n[last])
                for (size_t j = 0; j < N; ++j) here[j] += step[j] * static_cast<long long>(some);
        }
        size_t k = last;
        for (; k > 0; --k) {
            if (++i[k - 1] < n[k - 1]) {
                for (size_t j = 0; j < N; ++j) at[j] += s[j][k - 1];
                break;
            }
            for (size_t j = 0; j < N; ++j) at[j] -= s[j][k - 1] * (n[k - 1] - 1);
            i[k - 1] = 0;
        }
        if (k == 0) return;
    }
}

// ---- Making them -------------------------------------------------------------------------------------------------------------------
// (What goes wrong is thrown, as Trouble.)
inline Array& arrayOf(const Value& v) { return *static_cast<Array*>(v.o); }
Value newArray(Machine& m, Number k, Shape shape);                            // all of them 0
Value lookAt(Machine& m, const Array& a, Shape shape, Shape steps, long long from);  // the same bytes in another way
Value asArray(Machine& m, const Value& v, const Number* as = nullptr);        // of a number, a list, bytes ...; an array of that kind is given back itself
Value recast(Machine& m, const Array& a, Number k);                           // a copy, whose numbers lie one behind the other
Value densely(Machine& m, const Value& a, const Number* as = nullptr);        // itself, if they already do
Value reshaped(Machine& m, const Value& a, Shape shape);                    // one -1 stands for what is left
Value numberAt(Machine& m, Number k, const char* at);                         // np.float32(0.5); with ulab a number of Python
Value settled(Machine& m, const Value& a);                                  // without any axes: the number that it holds
Value complexOf(Machine& m, double real, double imaginary);                 // Python's 2 + 3j
void  copyInto(Machine& m, const Array& to, const Value& what);             // spread over all of it
Number  usual(const Machine& m, bool whole);                                  // int64 and float64; with ulab float32

// ---- Working with them -----------------------------------------------------------------------------------------------------------
// The operators of Python (kAdd ...), and what only numpy has.
enum { kMax = kAt + 1, kMin, kFMax, kFMin, kAtan2, kHypot, kCopySign, kFMod, kLogAddExp, kBoth, kEither, kOneOf, kHeaviside, kJoins };
inline bool ofArrays(const Value& v) { return v.t > Value::tObject || v.is(Sort::Array); }  // it works as numpy's things do
inline bool isPlain(const Value& v) { return v.is(Sort::Array) && arrayOf(v).plain; }         // a complex number of Python's own
Value       joinArrays(Machine& m, int op, const Value& a, const Value& b, const Value* into = nullptr);  // into: a += b
Value       multiplied(Machine& m, const Value& a, const Value& b);         // a @ b
Value       turned(Machine& m, int op, const Value& a);                     // -a (kSub), +a (kAdd), ~a (kXor), abs(a) (kMax)
Value       arrayItem(Machine& m, const Value& of, const Value& at);
void        arraySet(Machine& m, const Value& of, const Value& at, const Value& to);
bool        arrayTruth(const Array& a);
std::vector<Value> placesIn(Machine& m, const Array& mask);                 // where it is not 0: for each axis the indices
Number        kindOfBoth(Machine& m, const Value& a, const Value& b);         // into which both go
bool        isEllipsis(const Value& v);
std::string arrayText(const Machine& m, const Value& a, bool quoted, const Writing* how = nullptr);  // quoted: as repr() has it
std::string longText(const Array& a);                      // a complex number with all of its figures
std::string scalarText(const Value& v, bool quoted);
std::string dtypeText(const Dtype& d, bool quoted);

// ---- numpy.cpp: the functions and methods ------------------------------------------------------------------------------------------
Value       roundArray(Machine& m, const Value& a, int digits);
NativeFn    arrayMethod(const std::string& name);
void        arrayMethodNames(std::vector<std::string>& names);
bool        arrayAttribute(Machine& m, const Value& of, const std::string& name, Value& out);        // a.shape
bool        arraySetAttribute(Machine& m, const Value& of, const std::string& name, const Value& to);
NativeFn    partOfFunction(NativeFn of, const std::string& name);                                    // np.maximum.reduce
bool        isArrayType(const std::string& type, const Value& v);                                    // isinstance(x, np.integer)
const std::vector<Entry>& arrayEntries(bool ofUlab);                                                 // what the modules have
bool        arrayModule(Machine& m, const std::string& name, Value& out);                            // np.newaxis, np.float32
void        arrayModuleNames(std::vector<std::string>& names);
const std::vector<Entry>& algebraEntries();                                                          // algebra.cpp
void productsAt(const std::vector<double>& a, int h, int w, const std::vector<double>& t, int th, int tw, std::vector<double>& out);  // the sums of the products of a small picture at each place in a large one
Did         slideRows(Call& c);                                                                      // for np.convolve
Did         toComplex(Call& c);                                                                      // complex(2, 3)

// The arguments of such functions.
bool                isGiven(const Value* v);                                                         // and not None
const Value&        neededIn(const Call& c, int i, const char* name);
Value               arrayIn(Call& c, int i, const char* name);
Number                kindIn(Call& c, int i, const char* name, Number otherwise);
long long           wholeIn(const Machine& m, const Value& v);
Shape               shapeIn(Machine& m, const Value& v);
size_t              axisIn(long long axis, size_t axes);
std::vector<size_t> axesIn(Call& c, int i, const char* name, size_t axes);
Did                 finish(Call& c, const Value& result);                                            // out=, where=

}  // namespace ckt
