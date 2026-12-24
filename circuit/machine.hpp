// =============================================================================
//  circuit/machine.hpp  -  the inside of the virtual machine (see script.hpp)
// =============================================================================
#pragma once

#include "script.hpp"

#include <cmath>
#include <cstring>

namespace ckt {

constexpr double kForever       = 1e300;
constexpr int    kMostArguments = 8;    // of a function that is started side by side with the program
constexpr size_t kMostFibers    = 200;  // that run side by side: a real computer has an end to them too
constexpr size_t kLongestText   = 10000000, kLongestList = 2000000;

// An instruction that cannot be carried out to its end throws this; the program gets it as an exception of its own.
struct Trouble {
    const char* cls;
    std::string text;
};
// And this if its memory is full and catching MemoryError has not helped: the program ends.
struct Full {
    std::string text;
};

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
    virtual size_t bytes() const { return 0; }  // that it holds beside itself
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
    const std::string s;
    mutable long long letters = -1;  // how many characters that is, once somebody has asked
    explicit Str(std::string x) : Object(Sort::Str), s(std::move(x)) {}
    size_t bytes() const override { return s.capacity(); }
};
struct List : Object {  // a list, a tuple, or a C++ array
    std::vector<Value> v;
    bool               fixed = false;  // an array: its length stays
    bool               queue = false;  // a deque: it can also be used from its left end,
    long long          most  = -1;     // and holds at most so many
    explicit List(Sort s = Sort::List) : Object(s) {}
    size_t bytes() const override { return v.capacity() * sizeof(Value); }
};
struct Dict : Object {
    std::vector<std::pair<Value, Value>> v;       // in the order in which they came
    mutable std::vector<int>             places;  // where a key is in v, plus one, at a place that its hash leads to; empty: not made yet
    Dict() : Object(Sort::Dict) {}
    size_t bytes() const override { return v.capacity() * sizeof(v[0]) + places.capacity() * sizeof(int); }
};
struct Cell : Object {
    Value v;
    Cell() : Object(Sort::Cell) {}
};
struct Func : Object {
    int                code;
    std::vector<Value> defaults, cells;
    explicit Func(int c) : Object(Sort::Func), code(c) {}
    size_t bytes() const override { return (defaults.capacity() + cells.capacity()) * sizeof(Value); }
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
    size_t bytes() const override { return attrs.capacity() * sizeof(attrs[0]); }
};
struct Instance : Object {
    Value                              cls;
    std::vector<std::pair<int, Value>> attrs;
    Instance() : Object(Sort::Instance) {}
    size_t bytes() const override { return attrs.capacity() * sizeof(attrs[0]); }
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
    Sort        of = Sort::Native;  // str.upper and the like: its first argument has to be one of these, and is what it works on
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
// (char is a type of its own: signed on an Uno, unsigned on the others, and written as a letter.)
enum CType : unsigned char { cVoid, cBool, cSChar, cUChar, cI8, cU8, cI16, cU16, cI32, cU32, cI64, cU64, cF32, cF64, cString, cChars, cServo, cSerial, cArray };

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
        hold(sizeof(T) + 16);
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
        hold(v.capacity() * sizeof(Value));
        List* l = make<List>(s);
        l->v    = std::move(v);
        return Value::of(static_cast<Object*>(l));
    }
    long long objects() const { return count_; }
    // Makes room for more elements of a list.
    void grow(const List& l, size_t by) {
        if (l.v.size() + by > kLongestList) throw Trouble{"MemoryError", "the list gets too long"};
        hold(by * sizeof(Value));
    }

    // ---- What it costs
    // So many more bytes are held from now on. Not all of what is made stays: how much the program really holds is looked up
    // whenever much has been made since the last time. Throws if it is more than one program may hold.
    void hold(size_t bytes) {
        worked_ += bytes;
        if ((taken_ += bytes) > allowed_) weigh(bytes);
    }
    // An instruction goes through so many bytes: that takes its time, and it cannot go on for ever.
    void toil(size_t bytes) const {
        if ((worked_ += bytes) > 1500000000u) throw Trouble{"RuntimeError", "this takes too long"};
    }

    // ---- Running
    void   start(double t);
    double run(double until);
    double clock() const;
    void   interrupt() { stop_ = true; }
    void   acted(double at) { act_ = at < act_ ? at : act_; }
    Fiber* spawn(const Value& fn, std::vector<Value> args, double at);  // null: there are too many already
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
    const char* typeName(const Value& v) const;
    bool        format(const Value& v, const std::string& spec, std::string& text);  // false: an exception
    bool        percent(Fiber* f, const std::string& how, const Value& with, Value& result);  // "%d V" % x
    bool        whole(double x, long long& n);                     // what int(x) makes of it; false: it has no such number
    bool        item(const Value& of, const Value& at, Value& result);
    bool        length(const Value& v, long long& n) const;
    bool        iterate(const Value& v, std::vector<Value>& out);  // all that it goes through
    bool        subclass(const Value& cls, const Value& of) const;
    bool        attribute(const Value& of, int name, Value& out);
    bool        setAttribute(Fiber& f, const Value& of, int name, const Value& to, Did& did);
    Did         attributeOf(Fiber& f, const Value& of, int name, Value& result);  // with the program's own @property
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
    // MicroPython's numbers with decimals have 32 bits on these boards, those of a Raspberry Pi 64.
    bool   single() const { return language == Language::MicroPython; }
    double kept(double x) const { return single() ? static_cast<double>(static_cast<float>(x)) : x; }
    void   keep(Value& v) const {
        if (v.t == Value::tFloat && single()) v.f = kept(v.f);
    }
    long long                           park = 1;       // where the random() of an Uno stands

private:
    enum class Went { On, Stop, Lost };                           // Stop: it cannot go on for now; Lost: an exception nobody caught
    void   weigh(size_t more);
    void   takeTime(Fiber& f);                                     // for what the last instruction had to go through
    void   kill(const std::string& why);
    void   goOn(double until);
    Went   go(Fiber& f, double until, size_t floor = 0);
    Went   steps(Fiber& f, double until, size_t floor);
    Went   call(Fiber& f, const Value& callee, const Value* self, int argc, const std::vector<int>* names, int drop);
    Went   enter(Fiber& f, const Value& fn, const Value* self, int argc, const std::vector<int>* names, int drop, bool makes);
    Went   fail(Fiber& f, const char* cls, const std::string& text);
    bool   ownWords(const Value& v, int depth = 0) const;
    Value  given(const Value& v) const;
    bool   setItem(const Value& of, const Value& at, const Value& to);
    bool   slice(const Value& of, const Value& lo, const Value& hi, const Value& by, Value& result);
    bool   contains(const Value& of, const Value& what, bool& result);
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
    mutable std::vector<const Object*>   around_;                   // the lists around what is being written just now
    int                                  within_  = 0;             // so many built-in functions wait for one of the program's
    double                               since_   = -1.0;          // when the present instruction called the first of them; -1: it has not
    std::uint64_t                        taken_ = 0, allowed_ = 0; // bytes made since they were weighed, and that may be made until the next time
    mutable std::uint64_t                worked_ = 0;              // bytes that the present instruction has gone through
    Object*                              bin_ = nullptr;           // objects that are about to go
    bool                                 emptying_ = false;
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

std::string floatText(double x, bool single = false);  // as Python writes it (single: as a number of 32 bits, like MicroPython)
std::string utf8(unsigned long u);  // the character with this number

// C++'s numbers: a value as another type, and a op b in a type (false: division by zero).
Value castTo(const Value& v, int type, bool from64 = false);  // from64: v is an unsigned long long, which may be above what v.i holds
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

}  // namespace ckt
