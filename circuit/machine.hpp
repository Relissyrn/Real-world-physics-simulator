// =============================================================================
//  circuit/machine.hpp  -  the inside of the virtual machine (see script.hpp)
// =============================================================================
#pragma once

#include "script.hpp"

#include <cmath>
#include <cstring>

namespace ckt {

constexpr double kForever       = 1e300;
constexpr int    kMostArguments = 8;  // of a function that is started side by side with the program

// ---- Values ---------------------------------------------------------------------------------------------------------
enum class Sort : unsigned char { Str, List, Tuple, Dict, Func, Native, Bound, Cell, Range, Iter, Class, Instance, Gadget, Module };

class Machine;

struct Object {
    Sort     sort;
    int      refs = 0;
    Object * before = nullptr, *after = nullptr;  // all objects of a machine are in one list
    Machine* home   = nullptr;
    explicit Object(Sort s) : sort(s) {}
    virtual ~Object() = default;
    Object(const Object&) = delete;
    Object& operator=(const Object&) = delete;
};

class Value {
public:
    enum Type : unsigned char { tNothing, tNone, tBool, tInt, tFloat, tObject };  // tNothing: not set yet
    Value() : t(tNothing), i(0) {}
    Value(const Value& v) : t(v.t), i(v.i) { if (t == tObject) ++o->refs; }
    Value(Value&& v) noexcept : t(v.t), i(v.i) { v.t = tNothing; }
    ~Value() { drop(); }
    Value& operator=(const Value& v) {
        if (v.t == tObject) ++v.o->refs;
        drop();
        t = v.t, i = v.i;
        return *this;
    }
    Value& operator=(Value&& v) noexcept {
        if (this != &v) drop(), t = v.t, i = v.i, v.t = tNothing;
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
    static Value of(Object* p) {
        Value v;
        v.t = tObject, v.i = 0, v.o = p, ++p->refs;
        return v;
    }
    bool nothing() const { return t == tNothing; }
    bool isNone() const { return t == tNone; }
    bool number() const { return t == tBool || t == tInt || t == tFloat; }
    bool whole() const { return t == tBool || t == tInt; }
    bool is(Sort s) const { return t == tObject && o->sort == s; }
    double real() const { return t == tFloat ? f : static_cast<double>(i); }

    Type t;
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
    std::string s;
    explicit Str(std::string x) : Object(Sort::Str), s(std::move(x)) {}
};
struct List : Object {  // a list, a tuple, or a C++ array
    std::vector<Value> v;
    bool               fixed = false;  // an array: its length stays
    bool               queue = false;  // a deque: it can also be used from its left end,
    long long          most  = -1;     // and holds at most so many
    explicit List(Sort s = Sort::List) : Object(s) {}
};
struct Dict : Object {
    std::vector<std::pair<Value, Value>> v;
    Dict() : Object(Sort::Dict) {}
};
struct Cell : Object {
    Value v;
    Cell() : Object(Sort::Cell) {}
};
struct Func : Object {
    int                code;
    std::vector<Value> defaults, cells;
    explicit Func(int c) : Object(Sort::Func), code(c) {}
};
struct Range : Object {
    long long from, to, by;
    Range(long long a, long long b, long long c) : Object(Sort::Range), from(a), to(b), by(c) {}
    long long count() const { return by > 0 ? (to > from ? (to - from + by - 1) / by : 0) : (from > to ? (from - to - by - 1) / -by : 0); }
};
struct Iter : Object {
    Value     over;
    long long at = 0;
    Iter() : Object(Sort::Iter) {}
};
struct Class : Object {
    std::string                        name;
    Value                              base;
    std::vector<std::pair<int, Value>> attrs;
    Class() : Object(Sort::Class) {}
};
struct Instance : Object {
    Value                              cls;
    std::vector<std::pair<int, Value>> attrs;
    Instance() : Object(Sort::Instance) {}
};

struct Fiber;

// ---- Built-in functions -------------------------------------------------------------------------------------------------
// Again: it cannot go on yet, and the same call is made once more later; Unknown: there is no such thing.
enum class Did { Done, Again, Raise, Unknown };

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
    Native(NativeFn f, const char* n) : Object(Sort::Native), fn(f), name(n) {}
};
struct Bound : Object {  // a method, together with whose it is
    Value self, fn;
    Bound() : Object(Sort::Bound) {}
};

// An LED, a button, a motor ... of a library: which pins it has, and what it needs to remember.
enum class Thing {
    Output, Pwm, Rgb, Tonal, Button, Input, Motor, Servo, Adc, Distance,  // gpiozero
    GpioPwm,                                                              // RPi.GPIO
    Pin, PinPwm, PinAdc, PinDac, Timer,                                   // machine
    Spi,                                                                  // spidev
    ArduinoServo, Serial, Thread, Event, Lock
};
struct Gadget : Object {
    Thing       thing;
    const char* name;                       // LED, Button ...
    int         pins[5] = {-1, -1, -1, -1, -1};
    double      num[6]  = {};
    bool        flag[4] = {};
    Value       call[3];
    Gadget(Thing t, const char* n) : Object(Sort::Gadget), thing(t), name(n) {}
};
struct Module : Object {
    int id;
    explicit Module(int i) : Object(Sort::Module), id(i) {}
};

// ---- Code ---------------------------------------------------------------------------------------------------------------------
enum Op : unsigned char {
    oConst, oLocal, oSetLocal, oGlobal, oSetGlobal, oCell, oSetCell, oDelGlobal,
    oPop, oDup, oDup2, oSwap, oRot3,
    oAttr, oSetAttr, oItem, oSetItem, oDelItem, oSlice, oSuper,
    oBinary, oCompare, oIn, oNotIn, oIs, oIsNot, oNot, oNegate, oInvert, oPlus,
    oJump, oIfFalse, oIfTrue, oIfFalseKeep, oIfTrueKeep,
    oIter, oNext, oCall, oCallAttr, oCallList, oReturn,
    oList, oTuple, oDict, oUnpack, oAppend, oFormat, oJoin,
    oFunc, oClass,
    oTry, oEndTry, oRaise, oMatch, oImport, oImportAll,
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
    std::vector<int>         paramNames;
    std::vector<int>         boxed;                // which locals are shared with an inner function
    std::vector<int>         free;                 // which locals of the outer function it shares ...
    int                      firstFree = 0;        // ... and from where on they are its own
};

// The numbers of C++.
enum CType : unsigned char { cVoid, cBool, cI8, cU8, cI16, cU16, cI32, cU32, cI64, cU64, cF32, cF64, cString, cChars, cServo, cSerial, cArray };

struct Compiled {
    std::vector<Code>             code;       // the first one is the program itself
    std::vector<Value>            consts;
    std::vector<std::vector<int>> keywords;   // names of arguments
};

// ---- The machine -----------------------------------------------------------------------------------------------------------------
struct Frame {
    int   code = 0, pc = 0;
    int   base = 0;          // where its locals begin on the stack
    Value fn;                // for its cells
    bool  makes = false;     // an __init__: what it returns is dropped
};
struct Handler {
    int frame, pc, height;
};
struct Fiber {
    double               clock = 0.0;
    std::vector<Value>   stack;
    std::vector<Frame>   frames;
    std::vector<Handler> handlers;
    bool                 main = false, done = false, daemon = true;
    int                  line  = 0;
    Value                handle;           // its Thread, if it is one
    // A function that takes several goes (it waits for something, or talks to a chip) keeps its place here.
    int                  stage = 0;
    double               since = 0.0;
    std::vector<int>     bits;
};
// Something that happens by itself: a blinking LED, a timer, a button that is held.
struct Job {
    enum Kind { Blink, Timer, Silence, Held } kind = Blink;
    int    id      = 0;
    double when    = 0.0;
    Value  gadget;
    double part[4] = {};     // Blink: s that it takes to fade in, stays on, fades out, stays off; Timer: its period
    int    left    = -1;     // how many times; -1: for ever
    int    stage   = 0, step = 0;
};
// A program wants to know of every change at a pin.
struct Watch {
    int    id = 0, gpio = -1;
    bool   rising = false, falling = false;
    double quiet = 0.0;          // s after a change in which others do not count
    double last  = -1e300;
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

    // ---- Objects
    template <class T, class... A>
    T* make(A&&... a) {
        T* o     = new T(std::forward<A>(a)...);
        o->home  = this;
        o->after = all_;
        if (all_) all_->before = o;
        all_ = o;
        ++count_;
        return o;
    }
    void  forget(Object* o);
    Value str(std::string s) { return Value::of(static_cast<Object*>(make<Str>(std::move(s)))); }
    Value list(std::vector<Value> v, Sort s = Sort::List) {
        List* l = make<List>(s);
        l->v    = std::move(v);
        return Value::of(static_cast<Object*>(l));
    }
    long long objects() const { return count_; }

    // ---- Running
    void   start(double t);
    double run(double until);
    double clock() const;
    void   interrupt() { stop_ = true; }
    void   acted(double at) { act_ = at < act_ ? at : act_; }
    Fiber* spawn(const Value& fn, std::vector<Value> args, double at);
    // Calls a function of the program from within a built-in one, and waits for its result; false: an exception.
    bool   callNow(Fiber& f, const Value& fn, std::vector<Value> args, Value& result);
    int    takes(const Value& fn) const;                          // how many arguments a function must be given; -1: unknown
    void   print(const std::string& s);
    bool   raise(Fiber& f, const Value& e);                       // false: nobody caught it
    Value  exception(const char* cls, const std::string& text);
    void   die(int line, const std::string& text);
    bool   blame(const char* cls, const std::string& text);       // sets thrown_; returns false
    bool   blame(const char* cls, const Value& what);

    // ---- What values are
    std::string repr(const Value& v, int depth = 0) const;
    std::string show(const Value& v) const;                       // str()
    bool        words(Fiber& f, Value v, std::string& text);       // str() too, with the program's own __str__; false: an exception
    bool        truth(const Value& v) const;
    bool        equal(const Value& a, const Value& b) const;
    const char* typeName(const Value& v) const;
    std::string format(const Value& v, const std::string& spec, bool& ok) const;
    bool        length(const Value& v, long long& n) const;
    bool        iterate(const Value& v, std::vector<Value>& out);  // all that it goes through
    bool        subclass(const Value& cls, const Value& of) const;
    bool        attribute(const Value& of, int name, Value& out);
    bool        next(Iter& it, Value& out);
    bool        iterator(const Value& of, Value& out);
    bool        compare(int op, const Value& a, const Value& b, bool& result);     // false: thrown_ says why
    bool        binary(int op, const Value& a, const Value& b, Value& result);

    // ---- In the background
    int  addJob(const Job& j);
    bool hasJob(const Gadget* g) const;
    void stopJobs(const Gadget* g);
    int  addWatch(const Watch& w);
    void stopWatches(int gpio);  // all of them: -1

    std::vector<std::unique_ptr<Fiber>> fibers;
    std::vector<Job>                    jobs;
    std::vector<Watch>                  watches;
    std::string                         out;
    long long                           printed = 0;
    std::string                         typed;        // what was typed into the console and is not read yet
    ScriptError                         mistake;
    bool                                over    = false;
    double                              began   = 0.0;
    double                              limit   = 0.0;  // how far the present run goes at most
    int                                 lineNow = 0;
    std::vector<std::pair<int, std::string>> claimed;  // pins that gpiozero uses, and for what: it lets go of them at the end
    int                                 numbering = 0;  // RPi.GPIO: 0 not chosen yet, 1 BCM, 2 BOARD
    std::vector<int>                    ins, outs;      // the pins that RPi.GPIO was told of
    double                              baud = 9600.0, sent = 0.0;  // Serial: its speed, and when all that was printed is out
    std::unordered_map<int, Value>      builtins;       // those that were used, by name
    std::uint64_t                       seed = 0x9E3779B97F4A7C15ull;
    double                              random();       // 0 to 1

private:
    enum class Went { On, Stop, Lost };                           // Stop: it cannot go on for now; Lost: an exception nobody caught
    Went   go(Fiber& f, double until, size_t floor = 0);
    Went   call(Fiber& f, const Value& callee, const Value* self, int argc, const std::vector<int>* names, int drop);
    Went   enter(Fiber& f, const Value& fn, const Value* self, int argc, const std::vector<int>* names, int drop, bool makes);
    Went   fail(Fiber& f, const char* cls, const std::string& text);
    bool   item(const Value& of, const Value& at, Value& result);
    bool   setItem(const Value& of, const Value& at, const Value& to);
    bool   slice(const Value& of, const Value& lo, const Value& hi, const Value& by, Value& result);
    bool   contains(const Value& of, const Value& what, bool& result);
    bool   setAttribute(Fiber& f, const Value& of, int name, const Value& to, Did& did);
    Did    attributeOf(Fiber& f, const Value& of, int name, Value& result);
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
    bool                                 stop_ = false;
    int                                  numbers_ = 0;             // of jobs and watches
    int                                  calls_   = -1;            // the code that calls something with no argument
    double                               scanned_ = 0.0;           // edges up to here have been seen
};

// ---- The compilers (python.cpp, sketch.cpp) and the libraries (library.cpp)
bool compilePython(const std::string& text, Machine& m, ScriptError& error);
bool compileSketch(const std::string& text, Machine& m, ScriptError& error);
bool        builtin(Machine& m, int name, Value& out);                      // print, len, digitalWrite ...
bool        moduleNamed(Machine& m, const std::string& name, Value& out);
std::string moduleHint(const Machine& m, const std::string& name);           // why there is none
bool        moduleAttribute(Machine& m, const Module& mod, const std::string& name, Value& out);
void        moduleNames(const Module& mod, std::vector<std::string>& names);
bool        nativeAttribute(Machine& m, const Native& n, const std::string& name, Value& out);  // Pin.OUT
NativeFn    methodOf(const Value& v, const std::string& name);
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
const std::vector<Entry>& spidevEntries();
NativeFn    arduinoFunction(const std::string& name);
NativeFn    gadgetMethod(const Gadget& g, const std::string& name);
Did         gadgetAttribute(Machine& m, Fiber& f, Gadget& g, const std::string& name, Value& out);
Did         gadgetSet(Machine& m, Fiber& f, Gadget& g, const std::string& name, const Value& v);
Value       newGadget(Machine& m, const std::string& type);                  // C++: Servo, Serial
std::string gadgetText(const Gadget& g);
void        press(Machine& m, const Watch& w, double at);                    // a Button's change was seen
Value       number(double x, char kind);
// A function that waits: goes on to 'until' (or as far as it may now) and is called again; true: the time has come.
bool        waits(Machine& m, Fiber& f, double until);

// Python's operators.
enum Operator { kAdd, kSub, kMul, kDiv, kFloor, kMod, kPow, kAnd, kOr, kXor, kShl, kShr, kLess, kLessEqual, kGreater, kGreaterEqual, kEqual, kNotEqual };

std::string floatText(double x);   // as Python writes it

// C++'s numbers: a value as another type, and a op b in a type (false: division by zero).
Value castTo(const Value& v, int type);
bool  arithmetic(int op, int type, Value& a, const Value& b);
// What printf makes of it; false: thrown_ says why not.
bool  formatC(Machine& m, std::string how, std::vector<Value> values, std::string& out);

}  // namespace ckt
