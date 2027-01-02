// =============================================================================
//  circuit/machine.hpp  -  the inside of the virtual machine (see script.hpp)
// =============================================================================
#pragma once

#include "runner.hpp"
#include "script.hpp"
#include "windows.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <map>
#include <memory>
#include <new>

namespace ckt {

constexpr double kForever       = 1e300;
constexpr int    kMostArguments = 8;    // of a function that is started side by side with the program
constexpr size_t kMostFibers    = 200;  // that run side by side: a real computer has an end to them too
constexpr double kShare         = 0.8;  // of the time that the lab may take: so long it waits at most for what another core works out
constexpr size_t kLongestText   = 10000000, kLongestList = 2000000, kLongestData = 80000000;  // (data: a photo, as it is)

// An instruction that cannot be carried out to its end throws this; the program gets it as an exception of its own.
struct Trouble {
    const char* cls;
    std::string text;
};
// And this if its memory is full and catching MemoryError has not helped: the program ends.
struct Full {
    std::string text;
};
// And this if a function of the program that was called on the way has raised an exception: Machine::thrown_ is it.
struct Raised {};

// ---- Values ---------------------------------------------------------------------------------------------------------
enum class Sort : unsigned char { Str, List, Tuple, Dict, Func, Native, Bound, Cell, Range, Iter, Class, Instance, Gadget, Module, Bytes, Set, Special, Gen, Array, Dtype, Look };
// The kinds of numbers that arrays hold (arrays.hpp), in the order of numpy.
enum class Number : unsigned char { Bool, I8, U8, I16, U16, I32, U32, I64, U64, F16, F32, F64, C64, C128 };

class Machine;
class System;  // linux.hpp

struct Object {
    Sort     sort;
    int      refs = 0;
    Object * before = nullptr, *after = nullptr;  // all objects of a machine are in one list
    Machine* home   = nullptr;
    explicit Object(Sort s) : sort(s) {}
    virtual ~Object() = default;
    virtual size_t bytes() const { return 0; }  // that it holds beside itself
    virtual void   empties() {}                 // lets go of all values that it holds, for the end of the machine: name every one of them there
    Object(const Object&) = delete;
    Object& operator=(const Object&) = delete;
};

class Value {
public:
    // tNothing: not set yet; tWhole, tReal: a number that remembers its kind, as those of numpy do: np.float32(0.5)
    enum Type : unsigned char { tNothing, tNone, tBool, tInt, tFloat, tObject, tWhole, tReal };
    Value() : t(tNothing), kind(Number::Bool), i(0) {}
    Value(const Value& v) : t(v.t), kind(v.kind), i(v.i) { if (t == tObject) ++o->refs; }
    Value(Value&& v) noexcept : t(v.t), kind(v.kind), i(v.i) { v.t = tNothing; }
    ~Value() { drop(); }
    Value& operator=(const Value& v) {
        if (v.t == tObject) ++v.o->refs;
        drop();
        t = v.t, kind = v.kind, i = v.i;
        return *this;
    }
    Value& operator=(Value&& v) noexcept {
        if (this != &v) drop(), t = v.t, kind = v.kind, i = v.i, v.t = tNothing;
        return *this;
    }
    static Value none() { return make(tNone, 0); }
    static Value of(bool b) { return make(tBool, b ? 1 : 0); }
    static Value of(long long n) { return make(tInt, n); }
    static Value of(int n) { return make(tInt, n); }
    static Value of(double x) {
        Value v;
        v.t = tFloat, v.f = x;
        return v;
    }
    static Value of(Number k, long long n) {
        Value v = make(tWhole, n);
        return v.kind = k, v;
    }
    static Value of(Number k, double x) {
        Value v;
        v.t = tReal, v.kind = k, v.f = x;
        return v;
    }
    static Value of(Object* p) {
        Value v;
        v.t = tObject, v.i = 0, v.o = p, ++p->refs;
        return v;
    }
    bool nothing() const { return t == tNothing; }
    bool isNone() const { return t == tNone; }
    bool number() const { return t >= tBool && t != tObject; }
    bool whole() const { return t == tBool || t == tInt || t == tWhole; }
    bool broken() const { return t == tFloat || t == tReal; }  // it has a point
    bool is(Sort s) const { return t == tObject && o->sort == s; }
    double real() const { return broken() ? f : t == tWhole && kind == Number::U64 ? static_cast<double>(static_cast<unsigned long long>(i)) : static_cast<double>(i); }

    Type t;
    Number kind;  // of tWhole and tReal
    union {
        long long i;
        double    f;
        Object*   o;
    };

private:
    static Value make(Type type, long long n) {
        Value v;
        v.t = type, v.i = n;
        return v;
    }
    void drop() {
        if (t == tObject && --o->refs == 0) destroy(o);
        t = tNothing;
    }
    static void destroy(Object* o);
};

struct Str : Object {
    const std::string s;
    mutable long long letters = -1;  // how many characters that is, once somebody has asked
    explicit Str(std::string x) : Object(Sort::Str), s(std::move(x)) {}
    size_t bytes() const override { return s.capacity(); }
};
struct List;
// (uint8_t*)&settings: an array that is another view of something. It has elements of its own; look() brings them up to date, wrote() passes on what has
// been written into them. i: which one it is about, -1: all.
struct Mirror {
    virtual ~Mirror() = default;
    virtual void look(List& l, long long i)  = 0;
    virtual void wrote(List& l, long long i) = 0;
};
struct List : Object {  // a list, a tuple, or a C++ array
    std::vector<Value> v;
    bool               fixed = false;  // an array: its length stays
    bool               queue = false;  // a deque: it can also be used from its left end,
    long long          most  = -1;     // and holds at most so many
    bool               slice = false;  // a tuple that is a slice: from, to, step
    signed char        cells = 0;      // an array to which a void* leads: the type of its elements (CType in sketch.cpp)
    std::unique_ptr<Mirror> mirror;    // of what it is a view
    explicit List(Sort s = Sort::List) : Object(s) {}
    size_t bytes() const override { return v.capacity() * sizeof(Value); }
    void empties() override { v.clear(), mirror.reset(); }
};
// Numbers from 0 to 255 in a row: bytes, which stay as they are, a bytearray, or a memoryview, a look at a part of one of these.
struct Bytes : Object {
    enum Kind : unsigned char { Fixed, Array, View };
    Kind                         kind;
    std::shared_ptr<std::string> all;
    size_t                       from = 0, most = 0;  // of a view
    bool                         open;                // it can be changed
    Bytes(std::string x, Kind k) : Object(Sort::Bytes), kind(k), all(std::make_shared<std::string>(std::move(x))), open(k == Array) {}
    Bytes(const Bytes& of, size_t a, size_t n) : Object(Sort::Bytes), kind(View), all(of.all), from(of.from + a), most(n), open(of.open) {}
    size_t      size() const { return kind != View ? all->size() : std::min(most, all->size() - std::min(from, all->size())); }
    char*       data() const { return &(*all)[0] + std::min(from, all->size()); }
    std::string text() const { return std::string(data(), size()); }
    size_t      bytes() const override { return kind == View ? 0 : all->capacity(); }
};
struct Dict : Object {  // a dict, or a set: that has only keys
    std::vector<std::pair<Value, Value>> v;       // in the order in which they came
    mutable std::vector<int>             places;  // where a key is in v, plus one, at a place that its hash leads to; empty: not made yet
    Value                                other;   // of a defaultdict: what makes the value of a key that is not there yet
    Value                                whose;   // whose __dict__ it is: what is put into it becomes an attribute of that one
    bool                                 frozen = false;  // a frozenset: it stays as it is, so it can be a key itself
    explicit Dict(Sort s = Sort::Dict) : Object(s) {}
    size_t bytes() const override { return v.capacity() * sizeof(v[0]) + places.capacity() * sizeof(int); }
    void empties() override { v.clear(), other = whose = Value(); }
};
struct Look : Object {  // d.keys(), d.values(), d.items(): they go with the dict
    enum What { Keys, Values, Pairs };
    Value dict;
    What  what;
    Look(Value of, What w) : Object(Sort::Look), dict(std::move(of)), what(w) {}
    const std::vector<std::pair<Value, Value>>& all() const { return static_cast<const Dict*>(dict.o)->v; }
    void empties() override { dict = Value(); }
};
struct Cell : Object {
    Value v;
    Cell() : Object(Sort::Cell) {}
    void empties() override { v = Value(); }
};
struct Func : Object {
    int                                code;
    std::vector<Value>                 defaults, cells;
    std::vector<std::pair<int, Value>> attrs;  // that the program has given it: f.calls = 0
    explicit Func(int c) : Object(Sort::Func), code(c) {}
    size_t bytes() const override { return (defaults.capacity() + cells.capacity()) * sizeof(Value) + attrs.capacity() * sizeof(attrs[0]); }
    void empties() override { defaults.clear(), cells.clear(), attrs.clear(); }
};
struct Range : Object {
    long long from, to, by;
    Range(long long a, long long b, long long c) : Object(Sort::Range), from(a), to(b), by(c) {}
    long long count() const { return by > 0 ? (to > from ? (to - from + by - 1) / by : 0) : (from > to ? (from - to - by - 1) / -by : 0); }
};
struct Iter : Object {
    Value     over;
    long long at   = 0;
    long long tall = -1;  // how much a dict or a set held when it began: that must not change meanwhile
    Iter() : Object(Sort::Iter) {}
    void empties() override { over = Value(); }
};
struct Class : Object {
    std::string                        name;
    Value                              base;  // the (first) class that it is made from
    std::vector<Value>                 bases;  // all of them, as they were given
    std::vector<Value>                 line;   // all that it inherits from, in the order in which names are looked for there
    std::vector<std::pair<int, Value>> attrs;
    int                                code = -1;  // in which code it was made; -1: it is built in
    Value                              hints;      // x: int = 5 in it: {"x": "int"} until somebody asks for its __annotations__, then {"x": int}
    bool                               hinted = false;
    Class() : Object(Sort::Class) {}
    size_t bytes() const override { return attrs.capacity() * sizeof(attrs[0]) + line.capacity() * sizeof(Value); }
    void empties() override { attrs.clear(), line.clear(), bases.clear(), base = hints = Value(); }
};
void heir(Class& c, const Value& base);                          // c is made from this one class (or from none)
bool heir(Class& c, const std::vector<Value>& bases);            // or from these; false: there is no order that fits them all
// for (Class* c : lineOf(cls)): a class, and what it inherits from
struct Lineage {
    Class* first;
    struct At {
        Class* first;
        size_t k;
        Class* operator*() const { return k ? static_cast<Class*>(first->line[k - 1].o) : first; }
        void   operator++() { ++k; }
        bool   operator!=(const At& b) const { return k < b.k; }
    };
    At begin() const { return {first, 0}; }
    At end() const { return {first, first ? first->line.size() + 1 : 0}; }
};
inline Lineage lineOf(const Value& cls) { return {cls.is(Sort::Class) ? static_cast<Class*>(cls.o) : nullptr}; }
struct Instance : Object {
    Value                              cls;
    std::vector<std::pair<int, Value>> attrs;
    int                                line = 0, code = -1;  // of an exception: where it was raised first
    Instance() : Object(Sort::Instance) {}
    size_t bytes() const override { return attrs.capacity() * sizeof(attrs[0]); }
    void empties() override { attrs.clear(), cls = Value(); }
};

struct Special : Object {  // what a class has beside its functions: a property, or one that is not given the object that it is called for
    enum Kind { Property, Static, Whole } kind;  // Whole: it is given the class (classmethod)
    Value get, set, drop;
    explicit Special(Kind k) : Object(Sort::Special), kind(k) {}
    void empties() override { get = set = drop = Value(); }
};

struct Fiber;
class Chat;   // buses.hpp
class Buses;

// ---- Built-in functions -------------------------------------------------------------------------------------------------
// Again: it cannot go on yet, and the same call is made once more later; Unknown: there is no such thing; Run: a generator has
// to go on for it (Machine::wanted).
enum class Did { Done, Again, Raise, Unknown, Run };

struct Call {
    Machine&                m;
    Fiber&                  f;
    Value*                  pos;             // the arguments
    int                     n;
    const std::vector<int>* names = nullptr; // those given by name come after them
    Value                   self;
    Value                   out;

    const Value* get(int i, const char* name) const;
    bool         has(int i, const char* name) const { return get(i, name) != nullptr; }
    double       num(int i, const char* name, double otherwise) const;
    long long    whole(int i, const char* name, long long otherwise) const;
    bool         yes(int i, const char* name, bool otherwise) const;
    Did          give(Value v) { return out = std::move(v), Did::Done; }
    Did          nothing() { return out = Value::none(), Did::Done; }
    Did          raise(const char* cls, const std::string& text);
};
using NativeFn = Did (*)(Call&);

struct Native : Object {
    NativeFn    fn;
    const char* name;
    Sort        of = Sort::Native;  // str.upper and the like: its first argument has to be one of these, and is what it works on
    bool        counts = false;     // int.bit_length: that has to be a number
    Native(NativeFn f, const char* n) : Object(Sort::Native), fn(f), name(n) {}
};
struct Bound : Object {  // a method, together with whose it is
    Value self, fn;
    Bound() : Object(Sort::Bound) {}
    void empties() override { self = fn = Value(); }
};

// An LED, a button, a motor ... of a library: which pins it has, and what it needs to remember.
enum class Thing {
    Output, Pwm, Rgb, Tonal, Button, Input, Motor, Servo, Adc, Distance,  // gpiozero
    GpioPwm,                                                              // RPi.GPIO
    Pin, PinPwm, PinAdc, PinDac, Timer,                                   // machine
    I2c, Uart, Spi,                                                       // ports.cpp, serial.cpp, spi.cpp
    Canvas,                                                               // canvas.cpp
    ArduinoServo, Serial, Thread, Event, Lock, Dog,
    File,                                                                 // filing.cpp
    Pattern,                                                              // patterns.cpp
    Outer,                                                                // a function of a program that runs outside (outside.cpp)
    Network, Tensor,                                                      // network_python.cpp
    Post,                                                                 // tasks.cpp
    Film,                                                                 // camera_python.cpp
    Line,                                                                 // air_python.cpp
    Hearing,                                                              // infrared_python.cpp
    Target,                                                               // targets.cpp
    Card, Drive, Far                                                      // card_python.cpp
};
struct Gadget : Object {
    Thing       thing;
    const char* name;                       // LED, Button ...
    int         pins[5] = {-1, -1, -1, -1, -1};
    double      num[6]  = {};
    bool        flag[4] = {};
    Value       call[3];
    Gadget(Thing t, const char* n) : Object(Sort::Gadget), thing(t), name(n) {}
    void empties() override { for (Value& v : call) v = Value(); }
};
struct OpenFile : Gadget {  // filing.cpp
    std::string                        path, mode, plain;  // plain: the name that it lies under
    std::shared_ptr<const std::string> put;  // one that was put there: a program only reads it
    std::shared_ptr<std::string>       own;  // or one that it has written, or one in memory
    size_t                             at    = 0;
    bool                               open  = true, binary = false, reads = false, writes = false, adds = false, named = false;
    explicit OpenFile(const char* n) : Gadget(Thing::File, n) {}
    const std::string&                 text() const { return own ? *own : *put; }
};
struct Writing {  // how numpy writes arrays (np.set_printoptions)
    int         precision = 8, threshold = 1000, edge = 3, width = 75;
    bool        suppress = false;
    std::string between  = " ";
};
struct Module : Object {
    int         id;
    std::string name;  // of a library that is written in Python itself
    explicit Module(int i, std::string n = "") : Object(Sort::Module), id(i), name(std::move(n)) {}
};

// ---- Code ---------------------------------------------------------------------------------------------------------------------
enum Op : unsigned char {
    oConst, oLocal, oSetLocal, oGlobal, oSetGlobal, oCell, oSetCell, oDelGlobal,
    oPop, oDup, oDup2, oSwap, oRot3,
    oAttr, oSetAttr, oItem, oSetItem, oDelItem, oSlice, oSetSlice, oSuper,
    oBinary, oCompare, oIn, oNotIn, oIs, oIsNot, oNot, oNegate, oInvert, oPlus,
    oJump, oIfFalse, oIfTrue, oIfFalseKeep, oIfTrueKeep,
    oIter, oNext, oCall, oCallAttr, oCallList, oReturn,
    oList, oTuple, oDict, oSet, oMerge, oUnpack, oAppend, oFormat, oJoin,
    oFunc, oClass,
    oTry, oEndTry, oRaise, oMatch, oImport, oImportAll,
    oYield, oSend, oAwait, oMade,
    // C++
    oCast, oArith, oOrder, oTruth, oNative, oCallFn, oElement, oSetElement, oArray, oRot4, oRoll4, oIsSet, oForget
};

struct Ins {
    Op            op;
    unsigned char x;  // a small number: which operator, which type
    unsigned short n;
    int           a;
    int           b;
};

struct Code {
    std::string              name;
    std::vector<Ins>         ins;
    std::vector<int>         lines;
    int                      params = 0, locals = 0;
    bool                     rest   = false;       // one more parameter takes all further arguments (*args)
    int                      only   = 0;           // then come so many that can only be given by name
    bool                     more   = false;       // and one that takes all other names (**more)
    std::vector<int>         paramNames;           // without those of *args and **more
    std::vector<int>         boxed;                // which locals are shared with an inner function
    std::vector<int>         free;                 // which locals of the outer function it shares ...
    int                      firstFree = 0;        // ... and from where on they are its own
    signed char              gives  = 0;           // 1: it has a 'yield', and a call makes a generator; 2: an 'async def'
    Value                    doc;                  // the text at its beginning that explains it
    std::vector<int>         rests;                // the names of *args and **more
    Value                    hints;                // def f(x: int) -> str: {"x": "int", "return": "str"}, or nothing
};

// The numbers of C++.
// (char is a type of its own: signed on an Uno, unsigned on the others, and written as a letter.)
enum CType : unsigned char { cVoid, cBool, cSChar, cUChar, cI8, cU8, cI16, cU16, cI32, cU32, cI64, cU64, cF32, cF64, cString, cChars, cServo, cSerial, cArray, cThing, cCall };

struct Compiled {
    std::vector<Code>             code;       // the first one is the program itself
    std::vector<Value>            consts;
    std::vector<std::vector<int>> keywords;   // names of arguments
};

// ---- The machine -----------------------------------------------------------------------------------------------------------------
// What an instruction has been told by the functions that it has called from within: a print() that asks an object for its
// words, a sorted() with a key. If one of them has to wait for the circuit the instruction is given up. The function goes on
// like any other, and when it is over the instruction begins again and finds here what it knows already.
struct Notes {
    struct Note {
        Value v;
        int   how;  // 0: this is what it has given; 1: what it has raised; 2: a generator has come to its end
    };
    std::vector<Note>                            all;
    size_t                                       next = 0;
    std::vector<std::pair<Value, long long>>     iters;  // iterators that others have too, and where they stood before
    std::vector<Value>                           lent;   // what it has given them to fill
};
struct Frame {
    int   code = 0, pc = 0;
    int   base = 0;          // where its locals begin on the stack
    Value fn;                // for its cells
    bool  makes = false;     // an __init__, the setter of a property, a library that is read: what it returns is dropped
    int   told  = -1;        // >= 0: it was called from within an instruction of the frame below, when the stack was so high
    int   asks  = 0;         // an operator asks it: 1 what it gives is the result, unless that is NotImplemented; 2 the operator makes the result of it
    Value gen;               // whose frame it is, if it is that of a generator
    std::unique_ptr<Notes> notes;  // of the instruction that it is at
};
struct Handler {
    int frame, pc, height;
};
// A function that gives one value after the other, or an 'async def' that is under way (generators.cpp).
struct Gen : Object {
    enum State : unsigned char { Fresh, Paused, Running, Over } state = Fresh;
    // Who has asked for the next value: a 'for', a 'yield from' or 'await', next() or send(), close(), something that needs all
    // of them, a built-in function that goes over it.
    enum How : unsigned char { Loop, From, Next, Close, All, Nested } how = Next;
    bool                 async = false;
    int                  to    = 0;   // where to go on at the end; All: what place of the stack gets the list
    Frame                frame;
    std::vector<Value>   kept;        // its variables and whatever else it had on the stack
    std::vector<Handler> handlers;
    Value                extra;       // All: the list; Next: what next() gives at the end
    Gen() : Object(Sort::Gen) {}
    void   over();
    size_t bytes() const override { return kept.capacity() * sizeof(Value) + handlers.capacity() * sizeof(Handler) + sizeof(Gen) - sizeof(Object); }
    void empties() override { over(), frame = Frame(); }
};
// The values that a program works with just now. Built-in functions look at their arguments right there. When one of them calls a
// function of the program, and the stack has to become larger for it, the old place stays as it is until forget() is called.
class Stack {
public:
    Stack() = default;
    Stack(const Stack&) = delete;
    Stack& operator=(const Stack&) = delete;
    ~Stack() { forget(), leave({all_, top_, end_}); }
    Stack& operator=(std::vector<Value> v) {
        clear(), insert(top_, std::make_move_iterator(v.begin()), std::make_move_iterator(v.end()));
        return *this;
    }
    size_t       size() const { return static_cast<size_t>(top_ - all_); }
    size_t       capacity() const { return static_cast<size_t>(end_ - all_); }
    bool         empty() const { return top_ == all_; }
    Value*       data() { return all_; }
    Value*       begin() { return all_; }
    Value*       end() { return top_; }
    Value&       back() { return top_[-1]; }
    Value&       operator[](size_t i) { return all_[i]; }
    void push_back(Value&& v) {
        if (top_ == end_) return push(std::move(v));
        new (top_) Value(std::move(v)), ++top_;
    }
    void push_back(const Value& v) {
        if (top_ == end_) return push(Value(v));
        new (top_) Value(v), ++top_;
    }
    void pop_back() { (--top_)->~Value(); }
    void clear() { resize(0); }
    void resize(size_t n) {
        while (size() > n) pop_back();
        if (n > capacity()) larger(n);
        while (size() < n) new (top_) Value(), ++top_;
    }
    template <class It>
    void insert(Value* at, It from, It to) {  // (none of them lies on it)
        const size_t before = static_cast<size_t>(at - all_), was = size();
        if (const size_t n = was + static_cast<size_t>(std::distance(from, to)); n > capacity()) larger(n);
        for (; from != to; ++from) new (top_) Value(*from), ++top_;
        std::rotate(all_ + before, all_ + was, top_);
    }
    int  watched = 0;  // so many built-in functions look at it, and wait for a function of the program
    void forget() {
        if (!old_.empty()) forgets();
    }

private:
    struct Place {
        Value *all, *top, *end;
    };
    void push(Value v) {
        larger(size() + 1);
        new (top_) Value(std::move(v)), ++top_;
    }
    void        larger(size_t least);
    void        forgets();
    static void leave(const Place& p);
    Value *            all_ = nullptr, *top_ = nullptr, *end_ = nullptr;
    std::vector<Place> old_;
};

struct Fiber {
    double               clock = 0.0;
    Stack                stack;
    std::vector<Frame>   frames;
    std::vector<Handler> handlers;
    bool                 main = false, done = false, daemon = true;
    bool                 signal = false;   // it runs what the program does at a signal; the main one stands still meanwhile
    bool                 pausing = false;  // it waits in signal.pause(): the next signal ends that
    int                  number = 1;
    double               parked = -1.0;    // since when it waits for something that another one has to do; its clock is the latest that it goes on; -1: it does not
    int                  line  = 0;
    // An ESP32's tasks (tasks.cpp): on which of its two cores it may run (2: whichever is free), and does; how urgent it is, also if it lends
    // that from somebody who waits for it; when it was given its core; from when to when it has nothing to do; whether it has run at all.
    int                  core  = 2, on = 1, priority = 10, own = 10;
    long long            turn  = 0;
    double               napFrom = -1.0, napTo = -1.0;  // s
    // What the processor does for it is counted while it is its turn (Machine::thought): from this reading of its clock on it still has to be
    // (below 0: it is not its turn), so much has been, and here its present instruction began. What it sleeps or waits is no work.
    double               workFrom = -1.0, worked = 0.0, stepAt = 0.0;  // s
    bool                 stalled = false;    // the instruction at which its last turn ended waits for something, an edge, a byte or an answer: it is not at work
    bool                 begun = false;
    Value                handle;           // its Thread, if it is one
    // A function that takes several goes (it waits for something, or talks to a chip) keeps its place here.
    int                  stage = 0;
    double               since = 0.0;
    // The last change at a pin that it waited for and has used: its clock must not fall back behind it.
    double               sure  = -1.0;     // s
    int                  sureGpio = -1;
    bool                 sureHigh = false;
    long long            spot = 0, rest = 0;  // where in an array strchr(), strtok() and their like have found something, and where strtok() goes on
    std::vector<int>     bits;
    std::shared_ptr<Chat> chat;            // what it has just asked chips, and what they have answered
    std::shared_ptr<void> chore;           // what another core of this PC works out for it
    // It does what a thread outside the lab asks for, one thing after the other. Idle: it has nothing to do at the moment.
    bool                 outer = false, idle = false;
};
// Somebody outside for whom a machine works (outside.cpp).
class Outer {
public:
    virtual ~Outer() = default;
    virtual void answered(Fiber& f, bool fine) = 0;  // this is done: its result is on the stack, or in thrown_
    virtual void forgotten(Gadget& g) = 0;           // nothing in the lab holds this function of its any more
};
// Something that happens by itself: a blinking LED, a timer, a button that is held.
struct Job {
    enum Kind { Blink, Timer, Silence, Held, Dog, Fade, Over } kind = Blink;
    int    id      = 0;
    double when    = 0.0;
    Value  gadget;
    double part[4] = {};     // Blink: s that it takes to fade in, stays on, fades out, stays off; Timer, Dog: its period; Fade: when it began, s that it takes, from, to
    int    left    = -1;     // how many times; -1: for ever
    int    stage   = 0, step = 0;
};
// A program wants to know of every change at a pin.
struct Watch {
    int    id = 0, gpio = -1;
    bool   rising = false, falling = false;
    double quiet = 0.0;          // s after a change in which others do not count
    double last  = -1e300, since = -1e300;  // its latest change; when somebody began to watch
    Value  call, arg;            // the function (or nothing: it only counts), and what it is given
    Value  owner;                // the Button that it belongs to, if any
    int    hits  = 0;
};

class Machine {
public:
    Machine(PinHost& p, const Pace& q, Language l);
    ~Machine();
    PinHost&  pins;
    Pace      pace;
    Language  language;
    Compiled  program;

    // ---- Names
    int                name(const std::string& s);
    const std::string& nameOf(int n) const { return names_[n]; }
    std::vector<Value> globals;  // by name
    struct Tail {  // f(&data[4]) in C++: the function has the rest of an array as one of its own, and this says of which and from where on
        const Object* own;
        Value         of;
        long long     at;
    };
    std::vector<Tail> tails;

    // ---- Objects
    template <class T, class... A>
    T* make(A&&... a) {
        hold(sizeof(T) + 16, 16);
        T* o     = new T(std::forward<A>(a)...);
        o->home  = this;
        o->after = all_;
        if (all_) all_->before = o;
        all_ = o;
        ++count_;
        return o;
    }
    void  discard(Object* o);
    Value str(std::string s) {
        if (s.size() > kLongestText) throw Trouble{"MemoryError", "the text gets too long"};
        hold(s.capacity());
        return Value::of(static_cast<Object*>(make<Str>(std::move(s))));
    }
    Value list(std::vector<Value> v, Sort s = Sort::List) {
        if (v.size() > kLongestList) throw Trouble{"MemoryError", "the list gets too long"};
        hold(v.capacity() * sizeof(Value), v.size() * 4);
        List* l = make<List>(s);
        l->v    = std::move(v);
        return Value::of(static_cast<Object*>(l));
    }
    Value data(std::string s, Bytes::Kind k = Bytes::Fixed) {
        if (s.size() > kLongestData) throw Trouble{"MemoryError", "these are too many bytes"};
        hold(s.capacity());
        return Value::of(static_cast<Object*>(make<Bytes>(std::move(s), k)));
    }
    long long objects() const { return count_; }
    // Makes room for more elements of a list.
    void grow(const List& l, size_t by) {
        if (l.v.size() + by > kLongestList) throw Trouble{"MemoryError", "the list gets too long"};
        hold(by * sizeof(Value), by * 4);
    }

    // ---- What it costs
    // So many more bytes are held from now on. Not all of what is made stays: how much the program really holds is looked up
    // whenever much has been made since the last time. Throws if it is more than one program may hold. 'there': so many of them it
    // would be on a small board, where a value takes 4 bytes.
    void hold(size_t bytes, size_t there = 0) {
        worked_ += bytes;
        if ((taken_ += bytes) > allowed_) weigh(bytes, there ? there : bytes);
    }
    // An instruction goes through so many bytes: that takes its time, and it cannot go on for ever.
    void toil(size_t bytes) const {
        if ((worked_ += bytes) > 1500000000u) throw Trouble{"RuntimeError", "this takes too long"};
    }
    // A library makes so many sums and products of numbers with a point in a row; before that it has to look at what it was given.
    void reckon(double sums) const {
        if ((sums_ += sums) > 2e9) throw Trouble{"RuntimeError", "this takes too long"};
        reckoned_ += sums * pace.figure + 12.0 * pace.instruction, ++worked_;
    }

    // ---- Running
    void   start(double t);
    double run(double until);
    double clock() const;
    bool   atWork(double before) const;                                 // is one of its threads computing before this time: not asleep, and not at an instruction that waits?
    void   interrupt() { stop_ = true; }
    bool   heard(int signal, double at);                                // false: the program has nothing of its own for it
    void   acted(double at) { act_ = at < act_ ? at : act_; }
    Fiber* spawn(const Value& fn, std::vector<Value> args, double at);  // null: there are too many already
    // Calls a function of the program from within a built-in one, and waits for its result; false: an exception.
    bool   callNow(Fiber& f, const Value& fn, std::vector<Value> args, Value& result);
    std::vector<Value>& lends(Fiber& f);                          // what this instruction gives such functions to fill: it is kept until it is over
    Value  toldOf(const Value& cls);  // the __init_subclass__ of what this class is made from, or nothing
    int    takes(const Value& fn) const;                          // how many arguments a function must be given; -1: unknown
    void   print(const std::string& s);
    void   warn(const std::string& s);                            // the same for what it says of mistakes (stderr)
    bool   raise(Fiber& f, Value& e);                             // false: nobody caught it (and e is what it has become on its way)
    Value  exception(const char* cls, const std::string& text);
    void   die(int line, const std::string& text);
    struct Wanted {  // what a built-in function that answers with Did::Run needs
        Value    gen, sent, error, otherwise;
        Gen::How how = Gen::Next;
    } wanted;
    Value lately;                 // the exception that somebody has caught last
    const Special* special(const Value& of, int name) const;      // that the class of an object has under this name: a property ...
    static constexpr const char* kAbroad = " number";  // what an exception from outside the lab carries (outside.cpp): under which number it is kept there,
    static constexpr const char* kTold   = " told";    // and its traceback
    const std::string* outsideWords(const Value& e) const;   // this one; null: it has none
    std::string trace(const Value& e) const;
    // A program under the lab's Linux shows an exception that nobody has caught as Python does: with the way that led to it.
    bool                             traced = false;
    std::string                      listing, listedAs;  // its own text, for the lines that are shown then, and its file as Python names it
    std::vector<std::pair<int, int>> trail;              // (function, line) from the program down to where the exception was raised that trailOf is
    const Object*                    trailOf = nullptr;
    void                             tracks(const Fiber& f, const Object* of);
    std::string                      wayTo(const Value& e, int line) const;
    std::string                      way_;               // (what die() is to show instead of its own short line)
    bool   pull(const Value& gen, Value& out);                    // the next value of a generator, at once; false: it was the end
    bool   blame(const char* cls, const std::string& text);       // sets thrown_; returns false
    bool   blame(const char* cls, const Value& what);

    // ---- What values are
    std::string repr(const Value& v, size_t most = 1000000) const;  // (what is longer ends with ...)
    std::string show(const Value& v) const;                       // str()
    // str() and repr() too, but with the words that the program's own classes have for themselves; false: an exception.
    bool        words(Fiber& f, Value v, std::string& text, bool quoted = false);
    bool        truth(const Value& v) const;
    bool        equal(const Value& a, const Value& b, int depth = 0) const;
    size_t      hash(const Value& v, int depth = 0) const;         // throws if it cannot be a key
    int         find(const Dict& d, const Value& key) const;       // where it is in d.v, or -1
    void        store(Dict& d, const Value& key, const Value& v);
    void        remove(Dict& d, int at);
    size_t      search(const std::string& in, const std::string& what, size_t from = 0) const;  // as std::string::find()
    std::string rawOfArray(const Value& v);                        // an array's numbers as they lie in the memory
    const char* typeName(const Value& v) const;
    bool        format(const Value& v, const std::string& spec, std::string& text);  // false: an exception
    bool        percent(Fiber* f, const std::string& how, const Value& with, Value& result, const Bytes* raw = nullptr);  // "%d V" % x; raw: b"%d V" % x
    bool        whole(double x, long long& n);                     // what int(x) makes of it; false: it has no such number
    int         among(const Value& of, const Value& what) const;   // where it is in a dict, a set or a look at a dict, or -1
    Value       counted(const Value& v) const;                     // the whole number that an object of the program's own stands for: its __index__()
    bool        setItem(const Value& of, const Value& at, const Value& to);
    bool        dropItem(const Value& of, const Value& at);
    bool        dropAttribute(const Value& of, int name);
    bool        contains(const Value& of, const Value& what, bool& result);
    bool        isError(const Value& v, const char* cls) const;
    Value       given(const Value& v) const;                       // what an exception was given; nothing: it is none
    Value       kind(const std::string& name);                     // the type of this name, of something that is built in
    Value       kindOf(const Value& v);                            // type(v)
    std::string moduleOf(int code) const;                          // __main__, or the library that this code belongs to
    Value       hinted(const Value& all, const std::string& space);   // {"x": "int"}: {"x": int}, as the names in it are known there
    std::string wholeName(const Class& c) const;                   // __main__.Outer.Inner
    std::uint64_t address(const Object* o) const;                  // where it seems to lie
    bool        item(const Value& of, const Value& at, Value& result);
    bool        length(const Value& v, long long& n) const;
    bool        iterate(const Value& v, std::vector<Value>& out);  // all that it goes through
    bool cut(long long n, const Value& lo, const Value& hi, const Value& by, long long& from, long long& to, long long& step);  // a slice of a row of n
    bool        subclass(const Value& cls, const Value& of) const;
    bool        attribute(const Value& of, int name, Value& out);
    bool        setAttribute(Fiber& f, const Value& of, int name, const Value& to, Did& did);
    Did         attributeOf(Fiber& f, const Value& of, int name, Value& result);  // with the program's own @property
    bool        next(Iter& it, Value& out);
    bool        iterator(const Value& of, Value& out);
    bool        hasMembers(const Value& cls, Value& all) const;
    // A method of the program's own with a special name, such as __len__; null: the thing has none.
    const Value* own(const Value& of, const char* name) const;
    // Calls it at once; false: there is none. Throws Raised if it ends with an exception.
    bool         asks(const Value& of, const char* name, std::vector<Value> args, Value& result) const;
    bool        compare(int op, const Value& a, const Value& b, bool& result);     // false: thrown_ says why
    bool        compared(int op, const Value& a, const Value& b, Value& result);   // the same for a program: of arrays it is an array
    Value       cutOf(const Value& lo, const Value& hi, const Value& by);          // from:to:step
    bool        binary(int op, const Value& a, const Value& b, Value& result, bool asked = false);  // asked: their own __add__() and the like do not know

    // ---- In the background
    int  addJob(const Job& j);
    bool hasJob(const Gadget* g) const;
    void stopJobs(const Gadget* g);
    void stir(double at);  // something has changed that threads may wait for
    double present() const;  // what time it is for the one that runs at the moment
    bool   ending = false;   // its objects go because it goes itself, or begins anew
    int  addWatch(const Watch& w);
    void stopWatches(int gpio);  // all of them: -1

    // ---- An ESP32's two cores, and its interrupts (tasks.cpp)
    struct Core {
        double busy = 0.0, idle = 0.0;  // s: until when somebody has worked on it; since when it has not been idle
        double since = 0.0;             // when the one that runs was given it
        int    runs  = 0;               // the number of that one
    };
    Core      cores[2];
    long long turns = 0;
    bool      pair  = false;            // its tasks share two cores
    bool      shared = false;           // whoever runs takes the others' time: also an Uno's one core, which an interrupt keeps busy
    double    megahertz = 240.0, usual = 240.0;  // of the processor now, and as it begins
    int       alone = 0, aloneOn = 1, aloneTimes = 0;  // the task that must not be disturbed now
    int       calling[2] = {0, 0};      // on each core: the function that an interrupt has called and that has not come to its end. The next one waits for that
    bool      shares() const { return shared && fibers.size() > 1; }
    int       coreOf(const Fiber& f) const;
    bool      sooner(const Fiber& g, const Fiber& f) const;
    double    runsUntil(Fiber& f, double until);
    void      hasRun(const Fiber& f);
    bool      masked(const Fiber& g) const;
    void      unmask(double at);
    Fiber*    fiber(int number) const;
    void      asksAnew() { joined_ = true; }        // somebody else may have to go on first
    bool      serve(const Value& fn, std::vector<Value> args, double at);
    // The same for what the computer's own hardware wants of the program: none of these is dropped, the hardware itself waits. 'then': a
    // built-in function that is called with 'whom' as soon as fn has come to its end (fn may then have two arguments at most). goesOn:
    // it is a part of the interrupt that is at work now: there is no new way in, and nothing gets between the two.
    Fiber*    urgent(const Value& fn, std::vector<Value> args, double at, const Value* then = nullptr, const Value* whom = nullptr, bool goesOn = false);

    std::vector<std::unique_ptr<Fiber>> fibers;
    std::vector<Job>                    jobs;
    std::vector<Watch>                  watches;
    std::vector<Value>                  ports;        // where others call this computer over I²C (targets.cpp)
    bool                                watching() const { return !watches.empty() || (!ports.empty() && pins.callable()); }  // it must not get ahead of the circuit
    std::string                         out;
    long long                           printed = 0;
    std::string                         typed;        // what was typed into the console and is not read yet
    // ---- As one of several programs of a Raspberry Pi (linux.hpp). Without a system around it, it is the only one.
    System*                             system    = nullptr;
    int                                 pid       = 0;      // its number there
    std::function<void(const std::string&, bool)> outlet;   // where what it prints goes instead of its own console (true: what it says of mistakes)
    bool                                typedOver = false;  // nothing more will come for it to read
    bool                                typedEnd  = false;  // Ctrl+D at its terminal: what it reads next ends there, and after that it can go on reading
    bool                                tacit     = false;  // it does not say that it has ended: whoever has started it knows
    bool                                asRoot    = false;  // it was started with sudo: it may change what belongs to the system
    int                                 keptBack  = 022;    // the rights that a file or folder which it makes is not given (umask)
    std::vector<int>                    sockets;            // the ends of conversations over the network that it holds (see Line in air_python.cpp)
    bool                                sealed    = false;  // a part of the system itself: its libraries are the lab's own, never a file of the board with the same name
    int                                 status    = 0;      // what it has ended with, as a shell counts: 0 is well
    std::string                         title;              // the file that it was read from, if that is not the computer's own program
    std::vector<std::string>            started;            // what it was started with (sys.argv); empty: main.py alone
    double                              left() const { return left_; }  // s: when it last stopped
    void                                ends(double at, int with);      // from outside, at once: a signal that it has no answer to
    ScriptError                         mistake;
    bool                                over    = false;
    double                              began   = 0.0;
    void                                dates(double epoch);  // its clock
    double                              epoch   = 0.0;  // s since 1970 at the lab's time 0, as this computer's clock has it
    double                              dawn() const;   // from when on its language counts seconds: 1970, or 2000 in MicroPython on an ESP32
    double                              limit   = 0.0;  // how far the present run goes at most
    double                              thought = 0.0;  // s that the processor has been busy with it since it began: what its threads have computed, not what they slept or waited
    bool                                busy    = false;  // another core works something out for it: the simulated time stands still
    double                              patience = 0.0;   // s that may be waited for that at once: kShare of what the lab may take
    bool                                inside() const { return within_ > 0; }  // in a function that a built-in one has called, which cannot wait
    int                                 lineNow = 0;
    std::map<int, Value>                signals;       // what the program wants to happen at a signal: a function; 0 the usual, 1 nothing
    std::vector<std::pair<Value, Value>> lastly;       // what it wants to be called at its end, each with the function that it was registered by
    std::map<std::pair<bool, std::string>, int> texts; // the code of what eval() (true) and exec() were given
    bool                                sets = false;  // a class of its has a __setattr__ of its own
    bool                                gets = false;  // or a __get__, __set__ or __delete__: what it makes stands for attributes of others
    bool                                news = false;  // or a __new__
    bool                                slots = false;  // or __slots__
    Value                               abstract;      // abc.ABC: a class that comes from it, and still has abstract methods, cannot be called
    Value                               screens[2];     // what the program has put in the place of sys.stdout and sys.stderr
    std::map<std::string, Value>        kinds;         // the types that type() has given, by their names
    std::uint64_t                       held() const;  // bytes that its objects take: with MicroPython as many as they would there
    // The files beside the program. Those that are parts of it count their lines from kFile, 2 kFile and so on.
    static constexpr int                kFile = 1000000;
    Files                               files;
    std::vector<std::string>            sources;        // the names of these parts
    int                                 source(const std::string& name) { return sources.push_back(name), kFile * static_cast<int>(sources.size()); }
    std::string                         placeOf(int line) const { return line < kFile ? "line " + std::to_string(line) : sources[static_cast<size_t>(line / kFile - 1)] + ", line " + std::to_string(line % kFile); }
    ScriptError                         told(int line, const std::string& text) const { return line < kFile ? ScriptError{line, text} : ScriptError{0, placeOf(line) + ": " + text}; }
    std::shared_ptr<Disk>               disk = std::make_shared<Disk>();  // what the program has written
    std::vector<std::string>            mounts;         // folders that are another card: "sd" (books_cards.cpp)
    std::string                         where;          // the folder in which the program is at work, if it has changed that
    std::vector<Unsaved>                unsaved;        // files there that have been written to, and neither closed nor flushed since
    const std::string*                  ownModule(std::string name, std::string* file = nullptr) const;  // helper.py or helper/__init__.py for "helper", or nullptr
    bool                                ownFolder(std::string name) const;  // one with modules in it
    std::string                         home() const { return language == Language::MicroPython ? "" : "/home/pi/"; }  // where they lie
    std::vector<std::pair<int, std::string>> claimed;  // pins that gpiozero uses, and for what: it lets go of them at the end
    int                                 numbering = 0;  // RPi.GPIO: 0 not chosen yet, 1 BCM, 2 BOARD
    std::vector<int>                    ins, outs;      // the pins that RPi.GPIO was told of
    double                              baud = 9600.0, sent = 0.0;  // Serial: its speed, and when all that was printed is out
    std::unordered_map<int, Value>      builtins;       // those that were used, by name
    struct Shelved {
        int  code  = 0;
        bool begun = false;                             // it has been read, or is being read
    };
    std::unordered_map<int, Shelved>    books;          // libraries in Python that the program uses, by the names that it imports
    std::vector<std::string>            namesIn(const std::string& space) const;  // what such a library has
    std::uint64_t                       seed = 0x9E3779B97F4A7C15ull;
    double                              random();       // 0 to 1
    // MicroPython's numbers with decimals have 32 bits on these boards, those of a Raspberry Pi 64.
    bool   single() const { return language == Language::MicroPython; }
    double kept(double x) const { return single() ? static_cast<double>(static_cast<float>(x)) : x; }
    void   keep(Value& v) const {
        if (v.t == Value::tFloat && single()) v.f = kept(v.f);
    }
    long long                           park = 1;       // where the random() of an Uno stands
    std::uint64_t                       luck = 1;       // and rand()
    std::vector<int>                    timed;          // pins of a sketch that a timer drives (analogWrite)
    Windows                             windows;        // what it shows
    std::vector<std::weak_ptr<Mind>>    minds;          // its neural networks
    std::vector<std::shared_ptr<Mind>>  mindsNow() const;  // those that are still there
    struct Beam {                                       // a channel of an ESP32's PWM
        double           hertz = 1000.0;
        int              bits  = 8;
        long long        duty  = 0;
        std::vector<int> pins;
    };
    std::map<int, Beam>                 beams;          // by channel; those that have none are 100 + the pin
    bool                                channels = false;  // ledcWrite() is given a channel, not a pin
    std::map<int, int>                  ranges;         // the attenuation of an ESP32's converter by pin; -1: of all the others
    int                                 reference = 1;  // of an Uno's converter: 1 the supply, 3 its own 1.1 V
    void                                reboot(double at, const std::string& why, int cause = 3);  // the program ends, and the board starts anew (PinHost::Origin)
    void                                slumber(double at, const PinHost::Slumber& s);             // or sleeps first
    struct Keep {
        int   id;                                       // a variable that keeps its value then (RTC_DATA_ATTR)
        Value how;                                      // and how it lies in the memory (sketch.cpp)
    };
    std::vector<Keep>                   remains;
    Outer*                              outer = nullptr;  // the program itself runs outside, and this machine only serves it
    void                                leave(double at);  // that program has ended
    std::shared_ptr<Buses>              buses;          // what is known of the wires to chips
    Writing                             writing;        // how it writes arrays

private:
    enum class Went { On, Stop, Lost };                           // Stop: it cannot go on for now; Lost: an exception nobody caught
    void   weigh(size_t more, size_t there);
    void   takeTime(Fiber& f, bool counts = true);                 // for what the last instruction had to go through
    void   kill(const std::string& why);
    void   goOn(double until);
    Went   go(Fiber& f, double until, size_t floor = 0);
    Went   steps(Fiber& f, double until, size_t floor);
    Went   call(Fiber& f, const Value& callee, const Value* self, int argc, const std::vector<int>* names, int drop);
    Went   enter(Fiber& f, const Value& fn, const Value* self, int argc, const std::vector<int>* names, int drop, bool makes);
    Went   fail(Fiber& f, const char* cls, const std::string& text);
    Went   passed(Fiber& f);
    Went   resume(Fiber& f, const Value& gen, Value sent, Gen::How how, int to, const Value* error);
    Went   runs(Fiber& f);                                         // what wanted asks for
    Went   yields(Fiber& f);
    Went   ends(Fiber& f, Gen& g, Value result);
    Went   gather(Fiber& f, size_t at);
    bool   listed_ = false;  // the arguments of this call have been taken out of a list: f(*args)
    bool   gathers(const std::string& fn) const;
    void   shrink(Fiber& f, size_t frames);
    struct Apart;                                                   // a function of the program runs within an instruction
    struct Later { size_t at; };                                    // thrown: the instruction of this frame begins again when that function is over
    const Notes::Note* noted(Fiber& f);                             // what this instruction has been told by the function that it calls now
    void   note(Fiber& f, size_t frame, const Value& v, int how);
    void   tells(Fiber& f, Value v, int how);                       // a function that had to wait is over: the instruction that has called it begins again
    void   later(Fiber& f, size_t floor, Apart& apart);
    void   tidy(Fiber& f);
    static void forgets(Frame& fr);
    bool   incomparable(int op, const Value& a, const Value& b);
    bool   following(Iter& it, Value& result);
    struct Asking {                                                 // a function that an operator can ask
        Value fn;
        bool  turned = false, inverts = false;                      // it belongs to the second one of the two; it tells the opposite
    };
    size_t askings(int op, bool inPlace, const Value& a, const Value& b, Asking (&all)[3]) const;
    bool   decided(int op, const Value& a, const Value& b, Value& said) const;  // by the program's own classes; false: none of them knows
    const Value* standing(const Value& of, int name) const;         // what a class has under this name, if that has a __get__ or __set__ of its own
    bool   ownWords(const Value& v, int depth = 0) const;
    bool   slice(const Value& of, const Value& lo, const Value& hi, const Value& by, Value& result);
    bool   setSlice(const Value& of, const Value& lo, const Value& hi, const Value& by, const Value& to);
    Value  joined(int op, const Value& a, const Value& b);         // of two sets or dicts
    void   finish(Fiber& f);
    double work(Job& j);                                           // (gadgets.cpp) when it goes on; before j.when: it has to look first
    double nextEdge(Watch& w, double from, double to);

public:
    Value                                thrown_;                  // the exception on its way

private:
    std::vector<std::string>             names_;
    std::unordered_map<std::string, int> nameIds_;
    Object*                              all_ = nullptr;
    long long                            count_ = 0;
    double                               act_ = kForever;
    bool                                 joined_ = false;  // something has just begun to run beside the program: who comes next has to be found anew
    bool                                 stop_ = false;
    int                                  numbers_ = 0;             // of jobs and watches
    int                                  count_of_fibers_ = 1;     // so many threads have been begun
    int                                  calls_   = -1;            // the code that calls something with no argument
    double                               scanned_ = 0.0;           // edges up to here have been seen
    mutable std::vector<const Object*>   around_;                   // the lists around what is being written just now
    int                                  within_  = 0;             // so many built-in functions wait for one of the program's
    static constexpr int                 kMostWithin = 40;           // functions of the program in built-in ones, in functions of the program ...
    size_t                               floor_   = 0;             // the frames below this one wait for the last of them
    Fiber*                               now_     = nullptr;       // whose instruction it is
    double                               left_    = 0.0;           // when the last one stopped
    bool                                 playing_ = false;         // an instruction is being done
    size_t                               tall_    = 0;             // how high the stack was when it began
    size_t                               noted_   = 0;             // 1 + the frame that has notes of it; 0: none
    double                               since_   = -1.0;          // when the present instruction called the first of them; -1: it has not
    std::uint64_t                        taken_ = 0, allowed_ = 0; // bytes made since they were weighed, and that may be made until the next time
    mutable std::uint64_t                worked_ = 0;              // bytes that the present instruction has gone through
    mutable double                       reckoned_ = 0.0, sums_ = 0.0;  // s: what it has reckoned took so long; and how many sums that were
    Object*                              bin_ = nullptr;           // objects that are about to go
    bool                                 emptying_ = false;
};

// The handlers around the call must not catch what happens in it: the instruction hands it on.
struct Machine::Apart {
    Machine&             m;
    Fiber&               f;
    std::vector<Handler> around;
    size_t               floor, tall, frame;
    bool                 plays;  // an instruction of this fiber calls it: it could begin again
    Apart(Machine& a, Fiber& b) : m(a), f(b), floor(a.floor_), tall(a.tall_), frame(b.frames.size()), plays(a.playing_ && !b.frames.empty()) {
        ++m.within_, ++f.stack.watched, around.swap(f.handlers), m.floor_ = frame, m.noted_ = 0;
    }
    ~Apart() { --m.within_, --f.stack.watched, around.swap(f.handlers), m.floor_ = floor, m.tall_ = tall, m.noted_ = plays ? frame : 0; }
    void stays() {  // what it has begun to handle goes on behind the others
        around.insert(around.end(), f.handlers.begin(), f.handlers.end());
    }
    Apart(const Apart&) = delete;
    Apart& operator=(const Apart&) = delete;
};

// ---- The compilers (python.cpp, sketch.cpp) and the libraries (library.cpp)
bool compilePython(const std::string& text, Machine& m, ScriptError& error);
bool compileSketch(const std::string& text, Machine& m, ScriptError& error);
int  compileImport(const std::string& name, Machine& m, ScriptError& error);  // the code that imports a module, or -1
int  compileAsk(const std::string& module, const std::string& function, int with, Machine& m, ScriptError& error);  // the code that calls one of a library's
int  compileMore(const std::string& text, bool value, Machine& m, ScriptError& error, const std::string& space = "");  // the code of what eval() or exec() is given, or -1
bool        builtin(Machine& m, int name, Value& out);                      // print, len, digitalWrite ...
bool        moduleNamed(Machine& m, const std::string& name, Value& out);
std::string moduleHint(const Machine& m, const std::string& name);           // why there is none
bool        moduleAttribute(Machine& m, const Module& mod, const std::string& name, Value& out);
bool        moduleSet(Machine& m, const Module& mod, const std::string& name, const Value& to);
void        moduleNames(const Machine& m, const Module& mod, std::vector<std::string>& names);
bool        nativeAttribute(Machine& m, const Native& n, const std::string& name, Value& out);  // Pin.OUT
bool        constantOf(const char* type, const std::string& name, int& number);
NativeFn    methodOf(const Value& v, const std::string& name);
void        methodNames(const Value& v, std::vector<std::string>& names);
// A library that is written in Python itself (books.cpp). It runs in the machine like the program that uses it, and talks to
// the circuit over the same wires. Its variables are its own: their names begin with its name and a colon.
struct Book {
    enum { Pi = 1, Micro = 2, Sketch = 4 };
    const char* name;      // under which it is imported; for a sketch that of the header, such as "BH1750.h"
    int         where;     // on which computers there is one: a sum of these
    const char* text;
    const char* header;    // what a sketch sees of it
};
const std::vector<Book>& chipBooks();   // books_chips.cpp: what the others are built on
const std::vector<Book>& piBooks();     // books_pi.cpp
const std::vector<Book>& microBooks();  // books_micro.cpp
const std::vector<Book>& drawBooks();   // books_draw.cpp
const std::vector<Book>& pilBooks();    // books_pil.cpp
const std::vector<Book>& visionBooks(); // books_vision.cpp
const std::vector<Book>& arduinoBooks();  // books_sketch.cpp
const std::vector<Book>& serialBooks();   // books_serial.cpp
const std::vector<Book>& signalBooks();   // books_signals.cpp
const std::vector<Book>& wireBooks();     // books_wires.cpp
const std::vector<Book>& boardBooks();    // books_board.cpp
const std::vector<Book>& controlBooks();  // books_controls.cpp
const std::vector<Book>& letterBooks();   // books_letters.cpp
const std::vector<Book>& cardBooks();     // books_cards.cpp
const std::vector<Book>& infraredBooks(); // books_infrared.cpp
const std::vector<Book>& remoteBooks();   // books_remotes.cpp
const std::vector<Book>& colourBooks();   // books_colour.cpp
const std::vector<Book>& taskBooks();     // books_tasks.cpp
const std::vector<Book>& espBooks();      // books_esp.cpp
const std::vector<Book>& standardBooks(); // books_standard.cpp
const std::vector<Book>& zeroBooks();     // books_zero.cpp
const std::vector<Book>& moreBooks();     // books_more.cpp
const std::vector<Book>& numpyBooks();    // books_numpy.cpp
const std::vector<Book>& networkBooks();  // books_networks.cpp
const std::vector<Book>& cameraBooks();   // books_camera.cpp
const std::vector<Book>& espCamBooks();   // books_espcam.cpp
const std::vector<Book>& fileBooks();     // books_files.cpp
const std::vector<Book>& netBooks();      // books_net.cpp
const std::vector<Book>& webBooks();      // books_web.cpp
const std::vector<Book>& siteBooks();     // books_sites.cpp
const std::vector<Book>& talkBooks();     // books_talk.cpp
const std::vector<Book>& typesBooks();    // books_types.cpp
const std::vector<Book>& wifiBooks();     // books_wifi.cpp
const std::vector<Book>& pageBooks();     // books_wifi_web.cpp
const std::vector<Book>& dataBooks();     // books_wifi_data.cpp
const std::vector<Book>& linuxBooks();    // books_linux.cpp
const std::vector<Book>& toolBooks();     // books_tools.cpp
const std::vector<const Book*>& sketchBooks();  // all that have a header
const Book* bookNamed(const std::string& name, Language l);
bool        packageNamed(const std::string& name, Language l);  // it only holds others: "luma" of luma.core.render
const Book* halfOf(const std::string& module, Language l);      // of a module such as os: some of it is native, and the rest the book "_os"
std::string nativeModule(const std::string& name, Language l);  // the usual name of one that is built in (os for uos); "": there is none
bool        compileBook(const Book& b, Machine& m, ScriptError& error);     // with those that it uses itself
constexpr int kBook = 1000;  // Module::id of one
NativeFn    genMethod(const std::string& name);  // generators.cpp
Did         nextOf(Call& c);
// gadgets.cpp: what has to do with pins
struct Entry {
    const char* name;
    NativeFn    fn;        // a function, or null: a number
    double      number;
    char        kind;      // 'i' whole, 'd' not whole, 'b' yes or no
};
const std::vector<Entry>& gpiozeroEntries();
const std::vector<Entry>& gpioEntries();
const std::vector<Entry>& machineEntries();
// extras.cpp, patterns.cpp
const std::vector<Entry>& moreFunctions();
NativeFn    moreMethod(const Value& v, const std::string& name);
NativeFn    moreOfType(const Native& of, const std::string& name);           // str.maketrans, dict.fromkeys
const std::vector<Entry>& moreMethods();
const std::vector<Entry>& signalEntries();
const std::vector<Entry>& microEntries();
const std::vector<Entry>& gcEntries();
const std::vector<Entry>& patternEntries();
Did         ownNumber(Call& c);                                              // that of the thread that asks
NativeFn    arduinoFunction(const std::string& name);
NativeFn    gadgetMethod(const Gadget& g, const std::string& name);
std::vector<std::string> gadgetNames();                                      // of all these methods
NativeFn    gadgetCall(const Gadget& g);                                     // what pin() does; null: it cannot be called
Did         gadgetAttribute(Machine& m, Fiber& f, Gadget& g, const std::string& name, Value& out);
Did         gadgetSet(Machine& m, Fiber& f, Gadget& g, const std::string& name, const Value& v);
Value       newGadget(Machine& m, const std::string& type);                  // C++: Servo, Serial
Did         arduinoText(Call& c);                                            // a value as Arduino's print() writes it (value, base or decimals)
std::string gadgetText(const Gadget& g);
// ports.cpp: I²C, SPI and serial ports
const std::vector<Entry>& wiresEntries();                                    // _wires, which only the libraries know
const std::vector<Entry>& machinePorts();                                    // machine.I2C ...
NativeFn    portMethod(const Gadget& g, const std::string& name);
std::string portText(const Machine& m, const Gadget& g);                     // "": it has no words of its own
// filing.cpp: files, os, io, json
const std::vector<Entry>& osEntries();
const std::vector<Entry>& osPathEntries();
const std::vector<Entry>& ioEntries();
const std::vector<Entry>& jsonEntries();
const std::vector<Entry>& coreEntries();                                     // helpers.cpp: _core
Did                       importNamed(Call& c);                              // importlib.import_module("x"), __import__("x")
Did         fileOpen(Call& c);
const std::string* fileNamed(const Machine& m, const std::string& path);     // what is in this file; null: there is none
std::string plainPath(const Machine& m, const std::string& path);            // the same name for the same file, without a / before it
std::string lineOf(const std::string& text, int n);                          // line n of a text (the first is 1), without the blanks round it
NativeFn    fileMethod(const std::string& name);
bool        fileAttribute(Machine& m, const Gadget& g, const std::string& name, Value& out);
bool        fileLine(Machine& m, Gadget& g, Value& out);               // the next one; false: there is none
bool        isFile(const Value* v);
bool        filePrint(Call& c, const Value& to, const std::string& s);       // false: an exception
bool        specialFile(const Machine& m, const std::string& path, std::string& text);  // what Linux tells of a Raspberry Pi
// serial.cpp. A frame: how many bits of data, + 16 with odd parity, 32 with even, + 256 for each stop bit.
double      sendsBytes(Machine& m, int gpio, double baud, int frame, const std::string& s, double from, double now);  // when all are out
size_t      cameIn(Machine& m, int port, double now);                        // so many bytes wait at this port
Did         wUart(Call& c);
Did         mUart(Call& c);
NativeFn    uartMethod(const std::string& name);
std::string uartText(const Machine& m, const Gadget& g);
// spi.cpp: SPI, and what goes over a single wire
Did         wSpi(Call& c);
Did         mSpi(Call& c);
Did         mSoftSpi(Call& c);
NativeFn    spiMethod(const std::string& name);
std::string spiText(const Machine& m, const Gadget& g);
Did         wLights(Call& c);
Did         mBitstream(Call& c);
Did         wDips(Call& c);
Did         wReset(Call& c);
Did         wTell(Call& c);
Did         wHear(Call& c);
Did         wDrain(Call& c);
Did         aShiftOut(Call& c);
Did         aShiftIn(Call& c);
// network_python.cpp: _networks
const std::vector<Entry>& networkEntries();
NativeFn    networkMethod(const Gadget& g, const std::string& name);
// pillow.cpp: _pillow
const std::vector<Entry>& pillowEntries();
const std::vector<Entry>& visionEntries();
// camera_python.cpp: _camera
const std::vector<Entry>& cameraEntries();
NativeFn    cameraMethod(const std::string& name);
// air_python.cpp: _net
const std::vector<Entry>& netEntries();
const std::vector<Entry>& taskEntries();
// card_python.cpp: _card
const std::vector<Entry>& cardEntries();
NativeFn    cardMethod(const Gadget& g, const std::string& name);
// targets.cpp: a computer that others call over I²C
bool        pinNamed(Call& c, const Value* v, int& gpio, const char* wrong); // ports.cpp: 5, "GP5", Pin(5); false: there is none, and that is said
Did         wTarget(Call& c);                                               // _wires.target
Did         mTarget(Call& c);                                               // machine.I2CTarget
NativeFn    targetMethod(const Gadget& g, const std::string& name);
bool        targetAttribute(Machine& m, Gadget& g, const std::string& name, Value& out);
std::string targetText(const Gadget& g);
bool        attend(Machine& m);                                             // what its hardware has to report; true: something was done about it
// infrared_python.cpp: _ir
const std::vector<Entry>& infraredEntries();
NativeFn    infraredMethod(const std::string& name);
void        infraredEdge(Machine& m, Gadget& g, bool high, double at);      // the pin of a Hearing has changed
double      infraredOver(Machine& m, Gadget& g, double now);                // is its message over? Gives when to look again
void        infraredTimer(Machine& m, int by, double tick);                 // an Uno's tone() (1) or PWM (its pin) works with the timer that counts for it
bool        infraredCounts(const Machine& m);                               // does it count for one of them?
std::vector<RayUse> infraredUses(const Machine& m);
const std::vector<Entry>& espEntries();
Did                       espWatch(Call& c);  // gadgets.cpp
Did                       espFade(Call& c);
Did                       espGuard(Call& c);
void                      keepAll(Machine& m);  // sketch.cpp: what these variables are now goes into PinHost::origin()
// canvas.cpp: pictures
const std::vector<Entry>& drawEntries();                                     // _draw, which only the libraries know
NativeFn    canvasMethod(const std::string& name);
Did         osError(Call& c, int number);                                    // raises the error with this number of the system's
Did         systemError(Call& c, const char* name);                          // or with this name: "ECONNRESET"
int         errorNumber(const Machine& m, const std::string& name);          // on this computer; 0: there is none with that name
const char* errorName(const Machine& m, int number);                         // null: it has none
void        errorCodes(Machine& m, Dict& all);  // number: name
void        press(Machine& m, const Watch& w, double at);                    // a Button's change was seen
Value       number(double x, char kind);
// bytes.cpp: rows of bytes, and what makes them of numbers and texts
NativeFn    bytesMethod(const Value& v, const std::string& name);            // also of numbers: n.to_bytes()
bool        numberPart(const Value& v, const std::string& name, Value& out);  // (3).real, (3).numerator
NativeFn    bytesFunction(const Native& of, const std::string& name);        // int.from_bytes, bytes.fromhex
const std::vector<Entry>& structEntries();
const std::vector<Entry>& hexEntries();
template <int Kind>
Did         toBytes(Call& c);                                                // bytes(), bytearray(), memoryview()
std::string decoded(const std::string& raw, const std::string& how, bool strict, std::string& wrong);
// The bytes in bytes, a bytearray, a list of numbers or a text; false: there are none in it, and an exception says so.
bool        bytesIn(Call& c, const Value& v, std::string& raw, const char* what);
// A function that waits: goes on to 'until' (or as far as it may now) and is called again; true: the time has come.
bool        waits(Machine& m, Fiber& f, double until);
// And one that waits for what another thread does: it is called again when there is news. True: so many seconds are over.
bool        parks(Fiber& f, double most);
void        naps(Fiber& f, double until);                           // it does nothing until then, and an ESP32's core is free for others
void        idled(Fiber& f, double step);                           // its present instruction, which takes so long, has to wait: what its clock did within it was no work
double      tickAfter(const Machine& m, double t, double ticks);  // FreeRTOS: so many ticks later
constexpr int kUrgent = 100;                                          // the priority of an interrupt: more than any task's

// Python's operators.
enum Operator { kAdd, kSub, kMul, kDiv, kFloor, kMod, kPow, kAnd, kOr, kXor, kShl, kShr, kLess, kLessEqual, kGreater, kGreaterEqual, kEqual, kNotEqual, kAt };  // kAt: a @ b, of matrices

bool        isUndecided(const Value& v);                                                      // (special.cpp) NotImplemented
bool        isType(const Value& v);                                                           // int, str, a class ...
bool        unionOf(Machine& m, const Value& a, const Value& b, Value& result);               // int | None: for isinstance()
bool        fitsAbstract(Machine& m, const Value& v, const Class& k);                         // k: collections.abc.Iterable and the like
bool        specialAttribute(Machine& m, const Value& of, const std::string& name, Value& out);  // [1, 2].__len__
std::string floatText(double x, bool single = false);  // as Python writes it (single: as a number of 32 bits, like MicroPython)
std::string utf8(unsigned long u);  // the character with this number

// C++'s numbers: a value as another type, and a op b in a type (false: division by zero).
Value castTo(const Value& v, int type, bool from64 = false);  // from64: v is an unsigned long long, which may be above what v.i holds
Value seenAs(const Value& v, int type);                       // the same bytes as something else: *(uint32_t*)&x
bool  arithmetic(int op, int type, Value& a, const Value& b);
// What stands behind a % in the text of sprintf(), such as %-8.3f or %05ld.
struct Slot {
    bool        left = false, plus = false, space = false, hash = false, zero = false;
    int         width = 0, precision = -1;  // -2: the next value says it (*)
    int         size = 0;                   // hh -2, h -1, l 1, ll 2
    char        type = 0;                   // '%' of %%; 0: the text ends before it
    std::string written;
    bool        next(const std::string& how, size_t& at, std::string& plain);  // the next one, and the text before it; false: only text is left
    bool        broken() const;             // it writes decimals
    // Why it does not suit such a value ("": it does). of: 's' a text, 'f' one with decimals, 'i' a whole one of so many bits (0: unknown).
    std::string against(char of, int bits, int intBits) const;
};
bool  formatC(Machine& m, const std::string& how, const std::vector<Value>& values, std::string& out);  // sprintf(); false: an exception
std::string inBase(long long v, long long base, int bits, bool capitals);

// ---- The runner of a program that this machine carries out. A Raspberry Pi has more than one around it (linux.cpp).
class Script : public Runner {
public:
    Script(PinHost& pins, const Pace& pace, Language language) : m(pins, pace, language) {}
    Machine m;
    virtual const Machine& shown() const { return m; }  // the one whose lines and variables are looked at
    void   start(double t) override { m.start(t); }
    double run(double until) override { return m.busy = false, m.run(until); }
    double clock() const override { return m.clock(); }
    void   begins(double budget) override { m.patience = kShare * budget; }
    bool   behind() const override { return m.busy; }
    bool   halts() const override { return m.busy; }
    void   stir(double at) override { m.stir(at); }
    void   interrupt() override { m.interrupt(); }
    void   type(const std::string& text) override { m.typed += text; }
    bool   ended() const override { return m.over; }
    int    at() const override { return shown().lineNow < Machine::kFile ? shown().lineNow : 0; }
    const ScriptError& wrong() const override { return shown().mistake; }
    const std::string& said() const override { return m.out; }
    long long          saidInAll() const override { return m.printed; }
    Windows*           windows() override { return &const_cast<Machine&>(shown()).windows; }
    std::vector<std::shared_ptr<Mind>> minds() const override { return shown().mindsNow(); }
    std::vector<Unsaved> unsaved() const override { return shown().unsaved; }
    std::vector<RayUse>  rays() const override { return infraredUses(shown()); }
    void               goesOn(const std::string& was, long long inAll) override { m.out = was, m.printed = inAll; }
    void               keeps() override { if (!m.over) keepAll(m); }
    std::vector<std::pair<std::string, std::string>> knows() const override;
};
std::unique_ptr<Script> makePi(PinHost& pins, const Pace& pace);  // linux.cpp

}  // namespace ckt
