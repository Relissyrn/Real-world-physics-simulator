// =============================================================================
//  circuit/machine.cpp  -  the virtual machine that carries programs out
// =============================================================================
#include "machine.hpp"

#include "arrays.hpp"
#include "curves.hpp"
#include "runner.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#include <set>
#include <stdexcept>

namespace ckt {

// ---- Objects --------------------------------------------------------------------------------------------------------------
namespace {

constexpr std::uint64_t kMemory = 256u << 20, kMemoryOfOne = 192u << 20, kLeastMemory = 4u << 20;  // bytes: of all programs together, of each
constexpr size_t        kObject = 80, kName = 250;  // bytes: an object without what it holds; a name with all that belongs to it
constexpr int           kDeepest = 200;             // so deep lists in lists are followed
constexpr size_t        kLongestProgram = 200000;   // characters
thread_local int        machines = 0;               // of this thread: the simulator has one for all, its checks have circuits in many

}  // namespace

void Value::destroy(Object* o) { o->home->discard(o); }
// With an object goes what it holds, and what that holds, and so on: one after the other, not one within the other, as a program
// can put lists in lists deeper than the stack of this one reaches.
void Machine::discard(Object* o) {
    if (o->before) o->before->after = o->after;
    else all_ = o->after;
    if (o->after) o->after->before = o->before;
    --count_;
    o->after = bin_;
    bin_     = o;
    if (outer && o->sort == Sort::Gadget && static_cast<Gadget*>(o)->thing == Thing::Outer) outer->forgotten(*static_cast<Gadget*>(o));
    if (emptying_) return;
    emptying_ = true;
    while (bin_) {
        Object* x = bin_;
        bin_      = x->after;
        delete x;
    }
    emptying_ = false;
}

// What an object takes in the memory of a board with MicroPython: words of 32 bits, in blocks of 16 bytes.
static std::uint64_t thereOf(const Object& o) {
    const auto blocks = [](size_t bytes) { return static_cast<std::uint64_t>((bytes + 15) / 16 * 16); };
    const auto inside = [](const Value& v) { return v.t == Value::tFloat || (v.t == Value::tInt && (v.i > 0x3FFFFFFF || v.i < -0x40000000)) ? std::uint64_t{16} : std::uint64_t{0}; };
    std::uint64_t all = 0;
    switch (o.sort) {
        case Sort::Str: return 16 + blocks(static_cast<const Str&>(o).s.size() + 1);
        case Sort::Bytes: return 16 + (static_cast<const Bytes&>(o).kind == Bytes::View ? 0 : blocks(static_cast<const Bytes&>(o).size()));
        case Sort::List: case Sort::Tuple:
            for (const Value& v : static_cast<const List&>(o).v) all += inside(v);
            return all + 16 + blocks(4 * static_cast<const List&>(o).v.size());
        case Sort::Dict: case Sort::Set:
            for (const auto& [k, v] : static_cast<const Dict&>(o).v) all += inside(k) + inside(v);
            return all + 16 + blocks((o.sort == Sort::Dict ? 8 : 4) * static_cast<const Dict&>(o).v.size());
        case Sort::Instance:
            for (const auto& a : static_cast<const Instance&>(o).attrs) all += inside(a.second);
            return all + 16 + blocks(8 * static_cast<const Instance&>(o).attrs.size());
        case Sort::Class: return 64 + blocks(8 * static_cast<const Class&>(o).attrs.size());
        case Sort::Func: return 16 + blocks(4 * (static_cast<const Func&>(o).cells.size() + static_cast<const Func&>(o).defaults.size()));
        case Sort::Native: case Sort::Module: return 0;
        case Sort::Array: return 80 + blocks(static_cast<const Array&>(o).bytes());
        case Sort::Gen: return 32 + blocks(4 * static_cast<const Gen&>(o).kept.size());
        default: return 32;
    }
}
std::uint64_t Machine::held() const {
    std::uint64_t all = 0;
    if (single() && pace.heap > 0.0) {
        for (const Object* o = all_; o; o = o->after) all += thereOf(*o), worked_ += 64;
        for (const Code& c : program.code) all += 32 + c.ins.size() * 5 / 2;  // (the firmware's own libraries are in the flash memory; these are few)
        return all + 6000;                                                    // (what it holds before the first line)
    }
    for (const Object* o = all_; o; o = o->after) all += kObject + o->bytes(), worked_ += 64;
    for (const auto& f : fibers) all += sizeof(Fiber) + f->stack.capacity() * sizeof(Value) + f->frames.capacity() * sizeof(Frame) + f->handlers.capacity() * sizeof(Handler);
    return all + kName * names_.size();
}
void Machine::weigh(size_t more, size_t there) {
    const bool          board = single() && pace.heap > 0.0;
    const std::uint64_t has   = held();
    const std::uint64_t most  = board ? static_cast<std::uint64_t>(pace.heap) : std::clamp(kMemory / static_cast<std::uint64_t>(std::max(1, machines)), kLeastMemory, kMemoryOfOne);
    const bool          fits  = has + (board ? there : more) <= most;
    taken_   = fits ? more : 0;  // (it is about to be made)
    allowed_ = fits ? std::max(most - has, most / 4) : board ? 4096 : 65536;  // (the exception itself needs a little)
    if (fits) return;
    const std::string text = board ? "memory allocation failed, allocating " + std::to_string(there) + " bytes" : "the lists and texts of this program need more than " + std::to_string(most >> 20) + " MB";
    if (has > most + most / 2) throw Full{text};
    throw Trouble{"MemoryError", text};
}
void Machine::takeTime(Fiber& f, bool counts) {
    if (counts && worked_ >= 1024) f.clock += static_cast<double>(worked_) * std::max(5e-10, 2e-3 * pace.instruction);
    if (counts) f.clock += reckoned_;
    worked_ = 0, reckoned_ = sums_ = 0.0;
    if (within_ == 0) since_ = -1.0;
}

Machine::Machine(PinHost& p, const Pace& q, Language l) : pins(p), pace(q), language(l) { ++machines; }

Machine::~Machine() {
    --machines;
    // Objects may hold each other in circles: each is emptied first, while all are held, and then they go.
    fibers.clear();
    jobs.clear();
    watches.clear();
    globals.clear();
    builtins.clear();
    program = Compiled();
    thrown_ = lately = Value();
    wanted  = Wanted();
    signals.clear(), lastly.clear();
    std::vector<Object*> every;
    for (Object* o = all_; o; o = o->after) every.push_back(o), ++o->refs;
    for (Object* o : every) {
        switch (o->sort) {
            case Sort::List: case Sort::Tuple: static_cast<List*>(o)->v.clear(); break;
            case Sort::Dict: case Sort::Set: static_cast<Dict*>(o)->v.clear(), static_cast<Dict*>(o)->other = Value(); break;
            case Sort::Cell: static_cast<Cell*>(o)->v = Value(); break;
            case Sort::Func: static_cast<Func*>(o)->defaults.clear(), static_cast<Func*>(o)->cells.clear(); break;
            case Sort::Iter: static_cast<Iter*>(o)->over = Value(); break;
            case Sort::Gen: static_cast<Gen*>(o)->over(); break;
            case Sort::Class: static_cast<Class*>(o)->attrs.clear(), static_cast<Class*>(o)->base = Value(); break;
            case Sort::Instance: static_cast<Instance*>(o)->attrs.clear(), static_cast<Instance*>(o)->cls = Value(); break;
            case Sort::Bound: static_cast<Bound*>(o)->self = Value(), static_cast<Bound*>(o)->fn = Value(); break;
            case Sort::Special: static_cast<Special*>(o)->get = Value(), static_cast<Special*>(o)->set = Value(); break;
            case Sort::Gadget:
                for (Value& v : static_cast<Gadget*>(o)->call) v = Value();
                break;
            default: break;
        }
    }
    for (Object* o : every) delete o;
}

int Machine::name(const std::string& s) {
    const auto it = nameIds_.find(s);
    if (it != nameIds_.end()) return it->second;
    const int n = static_cast<int>(names_.size());
    hold(kName + s.size());
    names_.push_back(s);
    nameIds_[s] = n;
    globals.emplace_back();
    return n;
}

std::vector<std::string> Machine::namesIn(const std::string& space) const {
    std::vector<std::string> all;
    for (size_t i = 0; i < names_.size(); ++i)
        if (names_[i].size() > space.size() + 1 && names_[i][space.size()] == ':' && names_[i].compare(0, space.size(), space) == 0 && names_[i][space.size() + 1] != '_' && !globals[i].nothing())
            all.push_back(names_[i].substr(space.size() + 1));
    return all;
}

double Machine::random() {
    seed ^= seed << 13, seed ^= seed >> 7, seed ^= seed << 17;
    return static_cast<double>(seed >> 11) / 9007199254740992.0;
}

// ---- Text of values ------------------------------------------------------------------------------------------------------------
static bool isText(const Value& v) { return v.is(Sort::Str); }
static const std::string& textOf(const Value& v) { return static_cast<Str*>(v.o)->s; }

std::string floatText(double x, bool single) {
    if (std::isnan(x)) return "nan";
    if (std::isinf(x)) return x < 0.0 ? "-inf" : "inf";
    char b[40];
    int  digits = 1;
    for (; digits < 17; ++digits) {  // the shortest text that is this number
        std::snprintf(b, sizeof b, "%.*e", digits - 1, x);
        const double back = std::strtod(b, nullptr);
        if (back == x || (single && static_cast<float>(back) == static_cast<float>(x))) break;
    }
    std::snprintf(b, sizeof b, "%.*e", digits - 1, x);
    const int power = std::atoi(std::strchr(b, 'e') + 1);
    if (x == 0.0) return std::signbit(x) ? "-0.0" : "0.0";
    if (power < -4 || power >= 16) {
        std::string s(b, std::strchr(b, 'e'));
        std::snprintf(b, sizeof b, "e%c%02d", power < 0 ? '-' : '+', std::abs(power));
        return s + b;
    }
    std::snprintf(b, sizeof b, "%.*f", std::max(1, digits - 1 - power), std::strtod(b, nullptr));
    return b;
}

// What stands around the value that is being written: a list may hold itself.
namespace {
struct Around {
    std::vector<const Object*>& all;
    Around(std::vector<const Object*>& a, const Object* o) : all(a) { all.push_back(o); }
    ~Around() { all.pop_back(); }
    static bool holds(const std::vector<const Object*>& a, const Object* o) { return a.size() > 60 || std::find(a.begin(), a.end(), o) != a.end(); }
};
const char* again(const Value& v) { return v.is(Sort::Dict) ? "{...}" : v.is(Sort::Set) ? "set(...)" : v.is(Sort::Tuple) ? "(...)" : v.is(Sort::List) ? "[...]" : "..."; }
std::string opening(const Value& v) { return v.is(Sort::Dict) || v.is(Sort::Set) ? "{" : static_cast<List*>(v.o)->queue ? "deque([" : v.is(Sort::List) ? "[" : static_cast<List*>(v.o)->slice ? "slice(" : "("; }
std::string closing(const Value& v) {
    if (v.is(Sort::Dict) || v.is(Sort::Set)) return "}";
    const List& l = *static_cast<List*>(v.o);
    if (l.queue) return l.most >= 0 ? "], maxlen=" + std::to_string(l.most) + ")" : "])";
    return v.is(Sort::List) ? "]" : l.v.size() == 1 ? ",)" : ")";
}
}  // namespace
static const Bytes& rawOf(const Value& v) { return *static_cast<Bytes*>(v.o); }
static std::string  rawText(const Bytes& b) {  // b'\x01A'
    static const char* const kHex = "0123456789abcdef";
    const std::string        s    = b.text();
    const char               q    = s.find('\'') != std::string::npos && s.find('"') == std::string::npos ? '"' : '\'';
    std::string              r    = std::string("b") + q;
    for (char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if (c == '\n') r += "\\n";
        else if (c == '\t') r += "\\t";
        else if (c == '\r') r += "\\r";
        else if (c == '\\' || c == q) r += '\\', r += c;
        else if (u < 32 || u > 126) r += std::string("\\x") + kHex[u >> 4] + kHex[u & 15];
        else r += c;
    }
    return r + q;
}
// What an exception was given, ValueError("...").args; nothing if v is none.
Value Machine::given(const Value& v) const {
    if (v.is(Sort::Instance))
        for (const auto& [n, a] : static_cast<Instance*>(v.o)->attrs)
            if (a.is(Sort::Tuple) && names_[static_cast<size_t>(n)] == "args") return a;
    return Value();
}

std::string Machine::repr(const Value& v, size_t most) const {
    if (v.t > Value::tObject) return scalarText(v, true);
    if (v.is(Sort::Array)) return arrayText(*this, v, true);
    if (v.is(Sort::Dtype)) return dtypeText(*static_cast<Dtype*>(v.o), true);
    if (v.is(Sort::Str)) {
        const std::string& s = static_cast<Str*>(v.o)->s;
        const char         q = s.find('\'') != std::string::npos && s.find('"') == std::string::npos ? '"' : '\'';
        std::string        r(1, q);
        for (char c : s) {
            if (c == '\n') r += "\\n";
            else if (c == '\t') r += "\\t";
            else if (c == '\r') r += "\\r";
            else if (c == '\\' || c == q) r += '\\', r += c;
            else if (static_cast<unsigned char>(c) < 32 || c == 127) r += std::string("\\x") + "01234567"[c >> 4] + "0123456789abcdef"[c & 15];
            else r += c;
        }
        return r + q;
    }
    if (v.is(Sort::List) || v.is(Sort::Tuple)) {
        const List& l = *static_cast<List*>(v.o);
        if (Around::holds(around_, v.o)) return again(v);
        const Around in(around_, v.o);
        std::string  r = opening(v);
        for (size_t i = 0; i < l.v.size(); ++i) {
            if (r.size() > most) return r + "...";
            r += (i ? ", " : "") + repr(l.v[i], most);
        }
        return r + closing(v);
    }
    if (v.is(Sort::Dict)) {
        const Dict& d = *static_cast<Dict*>(v.o);
        if (Around::holds(around_, v.o)) return again(v);
        const Around in(around_, v.o);
        std::string  r = "{";
        for (size_t i = 0; i < d.v.size(); ++i) {
            if (r.size() > most) return r + "...";
            r += (i ? ", " : "") + repr(d.v[i].first, most) + ": " + repr(d.v[i].second, most);
        }
        return r + "}";
    }
    if (v.is(Sort::Set)) {
        const Dict& d = *static_cast<Dict*>(v.o);
        if (d.v.empty()) return "set()";
        if (Around::holds(around_, v.o)) return again(v);
        const Around in(around_, v.o);
        std::string  r = "{";
        for (size_t i = 0; i < d.v.size(); ++i) {
            if (r.size() > most) return r + "...";
            r += (i ? ", " : "") + repr(d.v[i].first, most);
        }
        return r + "}";
    }
    if (const Value a = given(v); !a.nothing()) {  // ValueError('...')
        if (Around::holds(around_, v.o)) return again(v);
        const Around in(around_, v.o);
        const List&  l = *static_cast<List*>(a.o);
        return typeName(v) + (l.v.size() == 1 ? "(" + repr(l.v[0], most) + ")" : repr(a, most));
    }
    return show(v);
}

// Is it an exception of this kind, or a special case of it?
bool Machine::isError(const Value& v, const char* cls) const {
    if (!v.is(Sort::Instance)) return false;
    for (const Value* c = &static_cast<Instance*>(v.o)->cls; c->is(Sort::Class); c = &static_cast<Class*>(c->o)->base)
        if (static_cast<Class*>(c->o)->name == cls) return true;
    return false;
}
std::string Machine::show(const Value& v) const {
    switch (v.t) {
        case Value::tNothing: return "(not set)";
        case Value::tNone: return "None";
        case Value::tBool: return v.i ? "True" : "False";
        case Value::tInt: return std::to_string(v.i);
        case Value::tFloat: return floatText(v.f, single());
        case Value::tWhole: case Value::tReal: return scalarText(v, false);
        default: break;
    }
    switch (v.o->sort) {
        case Sort::Str: return static_cast<Str*>(v.o)->s;
        case Sort::List: case Sort::Tuple: case Sort::Dict: case Sort::Set: return repr(v);
        case Sort::Bytes: {
            const std::string t = rawText(rawOf(v));
            return rawOf(v).kind == Bytes::Fixed ? t : rawOf(v).kind == Bytes::Array ? "bytearray(" + t + ")" : "<memoryview>";
        }
        case Sort::Func: return "<function " + program.code[static_cast<Func*>(v.o)->code].name + ">";
        case Sort::Native: {
            const char* n = static_cast<Native*>(v.o)->name;
            for (const char* type : {"int", "float", "str", "bool", "list", "tuple", "dict", "set", "bytes", "bytearray", "memoryview"})
                if (std::strcmp(n, type) == 0) return std::string("<class '") + n + "'>";
            if (std::strcmp(n, "Ellipsis") == 0) return n;
            if (std::strncmp(n, "numpy.", 6) == 0) return std::string("<class '") + n + "'>";
            return std::string("<built-in function ") + n + ">";
        }
        case Sort::Bound: return "<method>";
        case Sort::Range: {
            const Range& r = *static_cast<Range*>(v.o);
            return "range(" + std::to_string(r.from) + ", " + std::to_string(r.to) + (r.by != 1 ? ", " + std::to_string(r.by) : "") + ")";
        }
        case Sort::Class: return "<class '" + static_cast<Class*>(v.o)->name + "'>";
        case Sort::Instance: {
            const Value a = given(v);
            if (a.nothing()) return std::string("<") + typeName(v) + " object>";
            if (Around::holds(around_, v.o)) return again(v);
            const Around in(around_, v.o);  // an exception shows its message
            const List&  l = *static_cast<List*>(a.o);
            if (!l.v.empty() && l.v.size() <= 2 && l.v[0].whole() && isError(v, "OSError")) {  // [Errno 5] EIO
                const std::string n = "[Errno " + std::to_string(l.v[0].i) + "] ";
                static const std::pair<int, const char*> kNames[] = {{1, "EPERM"}, {2, "ENOENT"}, {5, "EIO"}, {9, "EBADF"}, {11, "EAGAIN"}, {12, "ENOMEM"}, {13, "EACCES"}, {16, "EBUSY"}, {17, "EEXIST"}, {19, "ENODEV"},
                                                                           {21, "EISDIR"}, {22, "EINVAL"}, {98, "EADDRINUSE"}, {103, "ECONNABORTED"}, {104, "ECONNRESET"}, {107, "ENOTCONN"}, {110, "ETIMEDOUT"},
                                                                           {111, "ECONNREFUSED"}, {113, "EHOSTUNREACH"}, {114, "EALREADY"}, {115, "EINPROGRESS"}, {116, "ETIMEDOUT"}};
                for (const auto& [k, name] : kNames)
                    if (l.v.size() == 1 && language == Language::MicroPython && k == l.v[0].i) return n + name;
                if (l.v.size() == 2) return n + show(l.v[1]);
            }
            return l.v.empty() ? "" : l.v.size() > 1 ? repr(a) : std::strcmp(typeName(v), "KeyError") == 0 ? repr(l.v[0]) : show(l.v[0]);
        }
        case Sort::Gadget: {
            const std::string own = portText(*this, *static_cast<Gadget*>(v.o));
            return own.empty() ? gadgetText(*static_cast<Gadget*>(v.o)) : own;
        }
        case Sort::Module: return "<module>";
        case Sort::Array: return arrayText(*this, v, false);
        case Sort::Dtype: return dtypeText(*static_cast<Dtype*>(v.o), false);
        case Sort::Gen: return std::string("<") + typeName(v) + " object>";
        default: return "<object>";
    }
}

const char* Machine::typeName(const Value& v) const {
    switch (v.t) {
        case Value::tNothing: case Value::tNone: return "NoneType";
        case Value::tBool: return "bool";
        case Value::tInt: return "int";
        case Value::tFloat: return "float";
        case Value::tWhole: case Value::tReal: return scalarName(v.kind);
        default: break;
    }
    switch (v.o->sort) {
        case Sort::Str: return "str";
        case Sort::List: return static_cast<List*>(v.o)->queue ? "collections.deque" : "list";
        case Sort::Tuple: return static_cast<List*>(v.o)->slice ? "slice" : "tuple";
        case Sort::Dict: return "dict";
        case Sort::Set: return "set";
        case Sort::Bytes: return rawOf(v).kind == Bytes::Fixed ? "bytes" : rawOf(v).kind == Bytes::Array ? "bytearray" : "memoryview";
        case Sort::Func: return "function";
        case Sort::Native: return isEllipsis(v) ? "ellipsis" : "builtin_function_or_method";
        case Sort::Array: return arrayOf(v).plain ? "complex" : single() ? "ndarray" : arrayOf(v).single ? scalarName(arrayOf(v).kind) : "numpy.ndarray";
        case Sort::Dtype: return "numpy.dtype";
        case Sort::Bound: return "method";
        case Sort::Range: return "range";
        case Sort::Class: return "type";
        case Sort::Instance: return static_cast<Class*>(static_cast<Instance*>(v.o)->cls.o)->name.c_str();
        case Sort::Module: return "module";
        case Sort::Gen: return static_cast<Gen*>(v.o)->async ? "coroutine" : "generator";
        case Sort::Gadget: return static_cast<Gadget*>(v.o)->name;
        case Sort::Special: return static_cast<Special*>(v.o)->kind == Special::Property ? "property" : static_cast<Special*>(v.o)->kind == Special::Static ? "staticmethod" : "classmethod";
        default: return "object";
    }
}

// ---- What a program's own classes have to say ------------------------------------------------------------------------------------------
const Value* Machine::own(const Value& of, const char* name) const {
    if (!of.is(Sort::Instance)) return nullptr;
    const auto it = nameIds_.find(name);
    if (it == nameIds_.end()) return nullptr;
    for (const Value* c = &static_cast<Instance*>(of.o)->cls; c->is(Sort::Class); c = &static_cast<Class*>(c->o)->base)
        for (const auto& [k, v] : static_cast<Class*>(c->o)->attrs)
            if (k == it->second && v.is(Sort::Func)) return &v;
    return nullptr;
}
bool Machine::asks(const Value& of, const char* name, std::vector<Value> args, Value& result) const {
    const Value* fn = own(of, name);
    if (!fn || !now_) return false;
    args.insert(args.begin(), of);
    if (!const_cast<Machine*>(this)->callNow(*now_, Value(*fn), std::move(args), result)) throw Raised{};
    return true;
}
const Special* Machine::special(const Value& of, int nameId) const {
    if (!of.is(Sort::Instance)) return nullptr;
    for (const Value* c = &static_cast<Instance*>(of.o)->cls; c->is(Sort::Class); c = &static_cast<Class*>(c->o)->base)
        for (const auto& [k, v] : static_cast<Class*>(c->o)->attrs)
            if (k == nameId) return v.is(Sort::Special) ? static_cast<Special*>(v.o) : nullptr;
    return nullptr;
}

bool Machine::truth(const Value& v) const {
    switch (v.t) {
        case Value::tNothing: case Value::tNone: return false;
        case Value::tBool: case Value::tInt: case Value::tWhole: return v.i != 0;
        case Value::tFloat: case Value::tReal: return v.f != 0.0;
        default: break;
    }
    Value     said;
    long long n;
    if (v.is(Sort::Array)) return arrayTruth(arrayOf(v));
    if (asks(v, "__bool__", {}, said)) return truth(said);
    return length(v, n) ? n > 0 : true;
}

bool Machine::length(const Value& v, long long& n) const {
    if (v.t != Value::tObject) return false;
    switch (v.o->sort) {
        case Sort::Str: {  // characters, not bytes
            const Str& t = *static_cast<Str*>(v.o);
            if (t.letters < 0) {
                toil(t.s.size());
                t.letters = std::count_if(t.s.begin(), t.s.end(), [](char c) { return (c & 0xC0) != 0x80; });
            }
            return n = t.letters, true;
        }
        case Sort::List: case Sort::Tuple: return n = static_cast<long long>(static_cast<List*>(v.o)->v.size()), true;
        case Sort::Dict: case Sort::Set: return n = static_cast<long long>(static_cast<Dict*>(v.o)->v.size()), true;
        case Sort::Bytes: return n = static_cast<long long>(rawOf(v).size()), true;
        case Sort::Range: return n = static_cast<Range*>(v.o)->count(), true;
        case Sort::Array:
            if (arrayOf(v).shape.empty()) {
                if (arrayOf(v).single) return false;
                throw Trouble{"TypeError", "len() of unsized object"};
            }
            return n = arrayOf(v).shape[0], true;
        case Sort::Instance: {
            Value said;
            return asks(v, "__len__", {}, said) && said.whole() ? (n = said.i, true) : false;
        }
        default: return false;
    }
}

bool Machine::equal(const Value& a, const Value& b, int depth) const {
    if (a.number() && b.number()) return a.whole() && b.whole() ? a.i == b.i : a.real() == b.real();
    if (a.is(Sort::Instance) || b.is(Sort::Instance)) {
        Value said;
        if (asks(a, "__eq__", {b}, said) || asks(b, "__eq__", {a}, said)) return truth(said);
    }
    if (a.is(Sort::Dtype) || b.is(Sort::Dtype)) {
        Number x, y;
        return kindIn(a, x) && kindIn(b, y) && x == y;
    }
    if ((a.is(Sort::Array) || b.is(Sort::Array)) && !(a.t == b.t && a.o == b.o)) {
        const auto fits = [](const Value& v) { return v.number() || v.is(Sort::Array) || v.is(Sort::List) || v.is(Sort::Tuple); };
        return fits(a) && fits(b) && truth(joinArrays(*const_cast<Machine*>(this), kEqual, a, b));
    }
    if (a.t != b.t) return false;
    if (a.t != Value::tObject) return true;
    if (a.o == b.o) return true;
    if (a.o->sort != b.o->sort) return false;
    if (depth > kDeepest) throw Trouble{"RecursionError", "maximum recursion depth exceeded in comparison"};
    switch (a.o->sort) {
        case Sort::Str: {
            const std::string &x = static_cast<Str*>(a.o)->s, &y = static_cast<Str*>(b.o)->s;
            if (x.size() != y.size()) return false;
            toil(x.size());
            return x == y;
        }
        case Sort::List: case Sort::Tuple: {
            const List &x = *static_cast<List*>(a.o), &y = *static_cast<List*>(b.o);
            if (x.v.size() != y.v.size()) return false;
            for (size_t i = 0; i < x.v.size(); ++i) {
                toil(sizeof(Value));
                if (!equal(x.v[i], y.v[i], depth + 1)) return false;
            }
            return true;
        }
        case Sort::Dict: {
            const Dict &x = *static_cast<Dict*>(a.o), &y = *static_cast<Dict*>(b.o);
            if (x.v.size() != y.v.size()) return false;
            for (const auto& [k, v] : x.v) {
                toil(sizeof(Value));
                const int at = find(y, k);
                if (at < 0 || !equal(v, y.v[static_cast<size_t>(at)].second, depth + 1)) return false;
            }
            return true;
        }
        case Sort::Set: {
            const Dict &x = *static_cast<Dict*>(a.o), &y = *static_cast<Dict*>(b.o);
            return x.v.size() == y.v.size() && std::all_of(x.v.begin(), x.v.end(), [&](const auto& k) { return toil(sizeof(Value)), find(y, k.first) >= 0; });
        }
        case Sort::Bytes: {
            const Bytes &x = rawOf(a), &y = rawOf(b);
            toil(std::min(x.size(), y.size()));
            return x.size() == y.size() && std::memcmp(x.data(), y.data(), x.size()) == 0;
        }
        case Sort::Native: return static_cast<Native*>(a.o)->fn == static_cast<Native*>(b.o)->fn;
        case Sort::Module: return static_cast<Module*>(a.o)->id == static_cast<Module*>(b.o)->id;
        default: return false;
    }
}

// ---- Dicts ------------------------------------------------------------------------------------------------------------------------
// What is equal has the same hash: 1, 1.0 and True are one key.
size_t Machine::hash(const Value& v, int depth) const {
    auto mixed = [](std::uint64_t h) {
        h ^= h >> 33, h *= 0xFF51AFD7ED558CCDull, h ^= h >> 33, h *= 0xC4CEB9FE1A85EC53ull, h ^= h >> 33;
        return static_cast<size_t>(h);
    };
    if (v.number()) {
        const double  x = v.real() + 0.0;  // (this makes 0.0 of -0.0)
        std::uint64_t bits;
        std::memcpy(&bits, &x, sizeof bits);
        return mixed(bits);
    }
    if (v.t != Value::tObject) return 1;
    switch (v.o->sort) {
        case Sort::Str: {
            const std::string& s = static_cast<Str*>(v.o)->s;
            toil(s.size());
            return std::hash<std::string>()(s);
        }
        case Sort::Tuple: {
            if (depth > kDeepest) throw Trouble{"RecursionError", "maximum recursion depth exceeded"};
            std::uint64_t h = 7;
            for (const Value& x : static_cast<List*>(v.o)->v) toil(sizeof(Value)), h = 31 * h + hash(x, depth + 1);
            return mixed(h);
        }
        case Sort::Bytes:
            if (rawOf(v).kind == Bytes::Fixed) return toil(rawOf(v).size()), std::hash<std::string>()(rawOf(v).text());
            throw Trouble{"TypeError", std::string("unhashable type: '") + typeName(v) + "'"};
        case Sort::List: case Sort::Dict: case Sort::Set: throw Trouble{"TypeError", std::string("unhashable type: '") + typeName(v) + "'"};
        case Sort::Native: return mixed(reinterpret_cast<std::uintptr_t>(static_cast<Native*>(v.o)->fn));
        case Sort::Instance: {
            Value said;
            if (asks(v, "__hash__", {}, said)) return said.whole() ? mixed(static_cast<std::uint64_t>(said.i)) : throw Trouble{"TypeError", "__hash__ method should return an integer"};
            if (own(v, "__eq__")) throw Trouble{"TypeError", std::string("unhashable type: '") + typeName(v) + "'"};
            return mixed(reinterpret_cast<std::uintptr_t>(v.o));
        }
        default: return mixed(reinterpret_cast<std::uintptr_t>(v.o));
    }
}
int Machine::find(const Dict& d, const Value& key) const {
    const size_t n = d.v.size();
    if (n <= 8) {
        if (key.t == Value::tObject && !key.is(Sort::Str)) hash(key);  // (throws if it cannot be a key)
        for (size_t i = 0; i < n; ++i)
            if (equal(d.v[i].first, key)) return static_cast<int>(i);
        return -1;
    }
    std::vector<int>& p = d.places;
    if (p.empty()) {
        size_t size = 32;
        while (size < 3 * n) size *= 2;
        p.assign(size, 0);
        toil(size * sizeof(int) + n * 32);
        for (size_t i = 0; i < n; ++i) {
            size_t at = hash(d.v[i].first) & (size - 1);
            while (p[at]) at = (at + 1) & (size - 1);
            p[at] = static_cast<int>(i) + 1;
        }
    }
    for (size_t at = hash(key) & (p.size() - 1); p[at]; at = (at + 1) & (p.size() - 1))
        if (equal(d.v[static_cast<size_t>(p[at]) - 1].first, key)) return p[at] - 1;
    return -1;
}
void Machine::store(Dict& d, const Value& key, const Value& v) {
    const int i = find(d, key);
    if (i >= 0) {
        d.v[static_cast<size_t>(i)].second = v;
        return;
    }
    if (d.v.size() >= kLongestList) throw Trouble{"MemoryError", "the dict gets too large"};
    hold(sizeof(d.v[0]) + 12, 8);
    d.v.emplace_back(key, v);
    std::vector<int>& p = d.places;
    if (p.empty()) return;
    if (2 * d.v.size() > p.size()) return p.clear();  // (a larger one is made when somebody looks for something)
    size_t at = hash(key) & (p.size() - 1);
    while (p[at]) at = (at + 1) & (p.size() - 1);
    p[at] = static_cast<int>(d.v.size());
}
void Machine::remove(Dict& d, int at) {
    std::vector<int>& p = d.places;
    if (!p.empty()) {
        const size_t mask = p.size() - 1;
        auto         home = [&](size_t i) { return hash(d.v[static_cast<size_t>(p[i]) - 1].first) & mask; };
        size_t       gap  = hash(d.v[static_cast<size_t>(at)].first) & mask;
        while (p[gap] != at + 1) gap = (gap + 1) & mask;
        // Those behind it that had to go on because of it come back, until nobody is left who could.
        for (size_t i = (gap + 1) & mask; p[i]; i = (i + 1) & mask) {
            if (((i - home(i)) & mask) < ((i - gap) & mask)) continue;  // (its own place lies behind the gap)
            p[gap] = p[i];
            gap    = i;
        }
        p[gap] = 0;
        if (at + 1 < static_cast<int>(d.v.size())) {
            toil(p.size());
            for (int& x : p) x -= x > at + 1;
        }
    }
    toil(4 * (d.v.size() - static_cast<size_t>(at)));
    d.v.erase(d.v.begin() + at);
}

size_t Machine::search(const std::string& in, const std::string& what, size_t from) const {
    if (what.empty()) return in.find(what, from);
    for (size_t at = from; what.size() <= in.size() && at <= in.size() - what.size(); ++at) {
        const size_t next = in.find(what[0], at);
        toil((next == std::string::npos ? in.size() : next) - at);
        if (next == std::string::npos || next > in.size() - what.size()) break;
        at = next;
        size_t same = 1;
        while (same < what.size() && in[at + same] == what[same]) ++same;
        if (same == what.size()) return at;
        toil(same);
    }
    return std::string::npos;
}

// Python's format specifications: [[fill]align][sign][#][0][width][,][.precision][type].
std::string utf8(unsigned long u) {
    auto        byte = [](unsigned long b) { return static_cast<char>(b); };
    std::string s;
    if (u < 0x80) s += byte(u);
    else if (u < 0x800) s += byte(0xC0 | (u >> 6)), s += byte(0x80 | (u & 63));
    else if (u < 0x10000) s += byte(0xE0 | (u >> 12)), s += byte(0x80 | ((u >> 6) & 63)), s += byte(0x80 | (u & 63));
    else s += byte(0xF0 | (u >> 18)), s += byte(0x80 | ((u >> 12) & 63)), s += byte(0x80 | ((u >> 6) & 63)), s += byte(0x80 | (u & 63));
    return s;
}

// ---- Values in a chosen form -------------------------------------------------------------------------------------------------------
namespace {
struct Form {  // [[fill]align][sign][#][0][width][, or _][.precision][type]
    std::string fill = " ";
    char        align = 0, sign = 0, group = 0, type = 0;
    bool        hash = false, zeros = false;  // zeros: a negative zero loses its sign
    int         width = 0, precision = -1;
};
constexpr int kWidest = 1000000;

int letters(const std::string& s) {
    return static_cast<int>(std::count_if(s.begin(), s.end(), [](char c) { return (c & 0xC0) != 0x80; }));
}
void shorten(std::string& s, int most) {  // (characters, not bytes)
    for (size_t k = 0; most >= 0 && k < s.size(); ++k)
        if ((s[k] & 0xC0) != 0x80 && most-- == 0) s.resize(k);
}
// Puts what is to be written into its width; with '=' the filling stands behind the head (the sign).
std::string placed(const std::string& head, const std::string& body, const Form& k, char usual) {
    const char  align = k.align ? k.align : usual;
    const int   pad = std::max(0, k.width - letters(head) - letters(body)), left = align == '>' ? pad : align == '^' ? pad / 2 : 0;
    std::string s;
    auto        fill = [&](int n) { for (int i = 0; i < n; ++i) s += k.fill; };
    fill(left);
    s += head;
    if (align == '=') fill(pad);
    s += body;
    if (align != '=') fill(pad - left);
    return s;
}
std::string digitsOf(unsigned long long n, unsigned base, bool capitals, int least = 1) {
    std::string s;
    while (n > 0 || static_cast<int>(s.size()) < least) s += (capitals ? "0123456789ABCDEF" : "0123456789abcdef")[n % base], n /= base;
    std::reverse(s.begin(), s.end());
    return s;
}
// 1234567 as 1,234,567; zeros in front make it so wide.
std::string grouped(const std::string& digits, char with, int each, int least) {
    std::string r;
    int         left = static_cast<int>(digits.size());
    for (bool first = true;; first = false) {
        if (!first) r += with, --least;
        const int take = std::min(each, std::max({left, least, 1}));
        for (int i = 0; i < take; ++i) r += left > 0 ? digits[static_cast<size_t>(--left)] : '0';
        least -= take;
        if (left <= 0 && least <= 0) break;
    }
    std::reverse(r.begin(), r.end());
    return r;
}
// A number that is not negative, by the rules of C's printf.
std::string decimal(double x, char type, int precision, bool hash) {
    if (!std::isfinite(x)) return type == 'E' || type == 'F' || type == 'G' ? std::isnan(x) ? "NAN" : "INF" : std::isnan(x) ? "nan" : "inf";
    const auto write = [&](char* to, size_t size) {
        switch (type) {
            case 'e': return std::snprintf(to, size, hash ? "%#.*e" : "%.*e", precision, x);
            case 'E': return std::snprintf(to, size, hash ? "%#.*E" : "%.*E", precision, x);
            case 'g': return std::snprintf(to, size, hash ? "%#.*g" : "%.*g", precision, x);
            case 'G': return std::snprintf(to, size, hash ? "%#.*G" : "%.*G", precision, x);
            case 'F': return std::snprintf(to, size, hash ? "%#.*F" : "%.*F", precision, x);
            default: return std::snprintf(to, size, hash ? "%#.*f" : "%.*f", precision, x);
        }
    };
    char      b[400];
    const int n = write(b, sizeof b);
    if (n < static_cast<int>(sizeof b)) return std::string(b, static_cast<size_t>(std::max(0, n)));
    std::string s(static_cast<size_t>(n) + 1, '\0');
    write(&s[0], s.size());
    s.pop_back();
    return s;
}
// With a precision but no type Python writes a number as with 'g', but always with a '.' or an 'e' in it.
std::string general(double x, int precision) {
    const int   p = std::max(1, precision);
    std::string s = decimal(x, 'e', p - 1, false);
    if (!std::isfinite(x)) return s;
    const size_t e     = s.find('e');
    const int    power = std::atoi(s.c_str() + e + 1);
    const bool   broad = power < -4 || power >= p - 1;
    std::string  tail  = broad ? s.substr(e) : "";
    s                  = broad ? s.substr(0, e) : decimal(x, 'f', p - 1 - power, false);
    if (s.find('.') != std::string::npos) {
        while (s.back() == '0') s.pop_back();
        if (s.back() == '.') s.pop_back();
    }
    return s + (broad ? tail : s.find('.') == std::string::npos ? ".0" : "");
}
}  // namespace

bool Machine::format(const Value& v, const std::string& spec, std::string& text) {
    if (spec.empty()) return text = v.t == Value::tReal ? show(Value::of(v.f)) : v.is(Sort::Array) && arrayOf(v).single ? longText(arrayOf(v)) : show(v), true;  // (f"{np.float32(0.1)}": 0.10000000149011612)
    toil(spec.size());
    if (Value said; v.is(Sort::Instance) && asks(v, "__format__", {str(spec)}, said)) return isText(said) ? (text = textOf(said), true) : blame("TypeError", "__format__ must return a str");
    if (v.is(Sort::Array) && arrayOf(v).single) {  // a complex number: both of its parts, one after the other
        Pair        x;
        std::string first, second;
        take(arrayOf(v).kind, arrayOf(v).at(), 0, 1, &x);
        if (!format(Value::of(x.real()), spec, first) || !format(Value::of(x.imag()), spec[0] == '+' ? spec : "+" + spec, second)) return false;
        return text = first + second + "j", true;
    }
    if (!isText(v) && !v.number()) return blame("TypeError", std::string("unsupported format string passed to ") + typeName(v) + ".__format__");
    const auto bad = [this](const std::string& why) { return blame("ValueError", why); };
    const auto at  = [&spec](size_t n) { return n < spec.size() ? spec[n] : '\0'; };
    const auto aligns = [](char c) { return c == '<' || c == '>' || c == '^' || c == '='; };
    Form       k;
    size_t     i = 0, second = 1;
    while (second < spec.size() && (spec[second] & 0xC0) == 0x80) ++second;  // (one character may be several bytes)
    const bool filled = aligns(at(second));
    if (filled) k.fill = spec.substr(0, second), k.align = at(second), i = second + 1;
    else if (aligns(at(0))) k.align = at(i++);
    if (at(i) == '+' || at(i) == '-' || at(i) == ' ') k.sign = at(i++);
    if (at(i) == 'z') k.zeros = true, ++i;
    if (at(i) == '#') k.hash = true, ++i;
    if (!filled && at(i) == '0') {
        ++i, k.fill = "0";
        if (!k.align && !isText(v)) k.align = '=';
    }
    const auto count = [&](int& n) {
        const size_t from = i;
        for (n = 0; at(i) >= '0' && at(i) <= '9'; ++i) n = std::min(kWidest + 1, n * 10 + (at(i) - '0'));
        return i > from;
    };
    count(k.width);
    if (at(i) == ',' || at(i) == '_') {
        k.group = at(i++);
        if ((at(i) == ',' || at(i) == '_') && at(i) != k.group) return bad("Cannot specify both ',' and '_'.");
    }
    if (at(i) == '.') {
        ++i;
        if (!count(k.precision)) return bad("Format specifier missing precision");
    }
    if (k.width > kWidest || k.precision > kWidest) return bad("Too many decimal digits in format string");
    if (spec.size() > i + 1) return bad("Invalid format specifier '" + spec + "' for object of type '" + typeName(v) + "'");
    k.type = at(i);
    const auto among   = [&k](const char* all) { return k.type && std::strchr(all, k.type); };
    const auto unknown = [&] { return bad(std::string("Unknown format code '") + k.type + "' for object of type '" + typeName(v) + "'"); };
    if (k.group && k.type && !among("defgEG%F") && !(k.group == '_' && among("boxX"))) return bad(std::string("Cannot specify '") + k.group + "' with '" + k.type + "'.");
    if (isText(v)) {
        if (k.type && k.type != 's') return unknown();
        if (k.sign) return bad(k.sign == ' ' ? "Space not allowed in string format specifier" : "Sign not allowed in string format specifier");
        if (k.zeros) return bad("Negative zero coercion (z) not allowed in string format specifier");
        if (k.hash) return bad("Alternate form (#) not allowed in string format specifier");
        if (k.align == '=') return bad("'=' alignment not allowed in string format specifier");
        std::string s = textOf(v);
        shorten(s, k.precision);
        toil(static_cast<size_t>(k.width) + s.size());
        return text = placed("", s, k, '<'), true;
    }
    const bool  minus = v.whole() ? v.i < 0 : std::signbit(v.f) && !std::isnan(v.f);
    std::string head = minus ? "-" : k.sign == '+' || k.sign == ' ' ? std::string(1, k.sign) : "", digits, rest;
    int         each = 3;
    if (v.whole() && (!k.type || among("bcdoxXn"))) {
        if (k.precision >= 0) return bad("Precision not allowed in integer format specifier");
        if (k.zeros) return bad("Negative zero coercion (z) not allowed in integer format specifier");
        if (k.type == 'c') {
            if (k.sign) return bad("Sign not allowed with integer format specifier 'c'");
            if (k.hash) return bad("Alternate form (#) not allowed with integer format specifier 'c'");
            if (minus || v.i > 0x10FFFF) return blame("OverflowError", "%c arg not in range(0x110000)");
            return text = placed("", utf8(static_cast<unsigned long>(v.i)), k, '>'), true;
        }
        const unsigned base = k.type == 'b' ? 2u : k.type == 'o' ? 8u : k.type == 'x' || k.type == 'X' ? 16u : 10u;
        if (k.hash && base != 10) head += '0', head += k.type;
        digits = digitsOf(minus ? 0ull - static_cast<unsigned long long>(v.i) : static_cast<unsigned long long>(v.i), base, k.type == 'X');
        each   = base == 10 ? 3 : 4;
    } else {
        if (k.type && !among("eEfFgGn%")) return unknown();
        const double x = std::fabs(kept(v.real()));
        if (k.type == '%') digits = decimal(kept(x * 100.0), 'f', k.precision < 0 ? 6 : k.precision, k.hash) + "%";
        else if (k.type) digits = decimal(x, k.type == 'n' ? 'g' : k.type, k.precision < 0 ? 6 : k.precision, k.hash);
        else digits = k.precision < 0 ? floatText(x, single()) : general(x, k.precision);
        if (k.zeros && minus && std::isfinite(x) && digits.substr(0, digits.find_first_of("eE")).find_first_of("123456789") == std::string::npos) head = k.sign == '+' || k.sign == ' ' ? std::string(1, k.sign) : "";
        const size_t n = std::min(digits.size(), digits.find_first_not_of("0123456789"));
        rest = digits.substr(n), digits.resize(n);
    }
    if (k.group && !digits.empty()) digits = grouped(digits, k.group, each, k.fill == "0" && k.align == '=' ? k.width - static_cast<int>(head.size() + rest.size()) : 0);
    toil(static_cast<size_t>(k.width) + digits.size());
    return text = placed(head, digits + rest, k, '>'), true;
}

bool Machine::whole(double x, long long& n) {
    if (language == Language::Arduino && !(std::fabs(x) < 9.2e18)) return n = std::isnan(x) ? 0ll : x < 0.0 ? -2147483648ll : 2147483647ll, true;  // (in a library of C++)
    if (std::isnan(x)) return blame("ValueError", "cannot convert float NaN to integer");
    if (std::isinf(x)) return blame("OverflowError", "cannot convert float infinity to integer");
    if (x >= 9223372036854775808.0 || x < -9223372036854775808.0) return blame("OverflowError", "whole numbers end at 9.2e18 here");
    return n = static_cast<long long>(x), true;
}

// "%d V" % x: the older way, with rules of its own.
bool Machine::percent(Fiber* f, const std::string& how, const Value& with, Value& result, const Bytes* raw) {
    std::vector<Value> args;
    if (with.is(Sort::Tuple)) args = static_cast<List*>(with.o)->v;
    else args.push_back(with);
    const auto  at = [&how](size_t n) { return n < how.size() ? how[n] : '\0'; };
    std::string r;
    size_t      used = 0;
    for (size_t i = 0; i < how.size(); ++i) {
        if (how[i] != '%') {
            r += how[i];
            continue;
        }
        if (at(++i) == '%') {
            r += '%';
            continue;
        }
        if (at(i) == '(') {  // %(name)d
            if (!with.is(Sort::Dict)) return blame("TypeError", "format requires a mapping");
            const size_t end = how.find(')', i);
            if (end == std::string::npos) return blame("ValueError", "incomplete format key");
            Value x;
            if (!item(with, str(how.substr(i + 1, end - i - 1)), x)) return false;
            args.assign(1, x), used = 0, i = end + 1;
        }
        Form k;
        bool left = false, zero = false, more = true;
        for (; more; i += more ? 1 : 0) {
            switch (at(i)) {
                case '-': left = true; break;
                case '+': k.sign = '+'; break;
                case ' ': k.sign = k.sign ? k.sign : ' '; break;
                case '#': k.hash = true; break;
                case '0': zero = true; break;
                default: more = false;
            }
        }
        const auto count = [&](int& n) {  // digits, or a * for the next value
            n = 0;
            if (at(i) != '*') {
                for (; at(i) >= '0' && at(i) <= '9'; ++i) n = std::min(kWidest + 1, n * 10 + (at(i) - '0'));
                return n <= kWidest || blame("ValueError", "width too big");
            }
            ++i;
            if (used >= args.size()) return blame("TypeError", "not enough arguments for format string");
            if (!args[used].whole()) return blame("TypeError", "* wants int");
            n = static_cast<int>(std::clamp<long long>(args[used++].i, -kWidest, kWidest));
            return true;
        };
        if (!count(k.width)) return false;
        if (k.width < 0) left = true, k.width = -k.width;
        if (at(i) == '.' && (++i, !count(k.precision))) return false;
        if (k.precision < -1) k.precision = 0;
        if (at(i) == 'h' || at(i) == 'l' || at(i) == 'L') ++i;
        if (i >= how.size()) return blame("ValueError", "incomplete format");
        const char        type = how[i];
        const std::string named(1, type);
        if (used >= args.size()) return blame("TypeError", "not enough arguments for format string");
        const Value x = args[used++];
        std::string head, body;
        bool        number = false, minus = false;
        switch (type) {
            case 'b':
                if (!raw) return blame("ValueError", "unsupported format character 'b' (0x62) at index " + std::to_string(i));
                [[fallthrough]];
            case 's': case 'r': case 'a':
                if (raw && (type == 's' || type == 'b')) {
                    if (x.is(Sort::Bytes)) body = rawOf(x).text();
                    else if (language != Language::MicroPython) return blame("TypeError", std::string("%b requires a bytes-like object, or an object that implements __bytes__, not '") + typeName(x) + "'");
                    else body = show(x);
                } else if (!f) body = type == 's' ? show(x) : repr(x);
                else if (!words(*f, x, body, type != 's')) return false;
                shorten(body, k.precision);
                break;
            case 'c': {
                long long n = 0;
                if (raw && x.is(Sort::Bytes) && rawOf(x).size() == 1) body = rawOf(x).text();
                else if (raw && x.whole() && x.i >= 0 && x.i < 256) body = std::string(1, static_cast<char>(x.i));
                else if (raw) return blame(x.whole() ? "OverflowError" : "TypeError", x.whole() ? "%c arg not in range(256)" : "%c requires an integer in range(256) or a single byte");
                else if (isText(x) && length(x, n) && n == 1) body = textOf(x);
                else if (!x.whole()) return blame("TypeError", "%c requires int or char");
                else if (x.i < 0 || x.i > 0x10FFFF) return blame("OverflowError", "%c arg not in range(0x110000)");
                else body = utf8(static_cast<unsigned long>(x.i));
                break;
            }
            case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': {
                const bool ten = type == 'd' || type == 'i' || type == 'u';
                if (!x.number() || (!ten && !x.whole())) return blame("TypeError", "%" + named + (ten ? " format: a real number is required, not " : " format: an integer is required, not ") + typeName(x));
                long long n = x.i;
                if (!x.whole() && !whole(x.f, n)) return false;
                minus = n < 0, number = true;
                if (k.hash && !ten) head = "0" + named;
                body = digitsOf(minus ? 0ull - static_cast<unsigned long long>(n) : static_cast<unsigned long long>(n), ten ? 10u : type == 'o' ? 8u : 16u, type == 'X', std::max(1, k.precision));
                break;
            }
            case 'e': case 'E': case 'f': case 'F': case 'g': case 'G':
                if (!x.number()) return blame("TypeError", std::string("must be real number, not ") + typeName(x));
                number = true;
                body   = decimal(std::fabs(kept(x.real())), type, k.precision < 0 ? 6 : k.precision, k.hash);
                minus  = x.whole() ? x.i < 0 : std::signbit(x.f) && !std::isnan(x.f);
                break;
            default: {
                char code[24];
                std::snprintf(code, sizeof code, "0x%x", static_cast<unsigned>(static_cast<unsigned char>(type)));
                return blame("ValueError", "unsupported format character '" + named + "' (" + code + ") at index " + std::to_string(i));
            }
        }
        if (number) head = (minus ? "-" : k.sign ? std::string(1, k.sign) : "") + head;
        if (zero && number && !left) k.fill = "0", k.align = '=';
        r += placed(head, body, k, left ? '<' : '>');
        toil(static_cast<size_t>(k.width) + body.size());
        if (r.size() > kLongestText) return blame("MemoryError", "the text gets too long");
    }
    if (used < args.size() && !with.is(Sort::Dict) && !with.is(Sort::List)) return blame("TypeError", std::string("not all arguments converted during ") + (raw ? "bytes" : "string") + " formatting");
    return result = raw ? data(std::move(r), raw->kind == Bytes::Array ? Bytes::Array : Bytes::Fixed) : str(std::move(r)), true;
}

// sprintf() on a board: C's rules, which are not Python's (a negative number with %x, for one).
bool Slot::broken() const { return type && std::strchr("fFeEgG", type); }
bool Slot::next(const std::string& how, size_t& i, std::string& plain) {
    const auto at = [&how](size_t n) { return n < how.size() ? how[n] : '\0'; };
    plain.clear();
    while (i < how.size() && how[i] != '%') plain += how[i++];
    if (i >= how.size()) return false;
    const size_t from = i++;
    *this = Slot();
    for (bool more = true; more; i += more ? 1 : 0) {
        switch (at(i)) {
            case '-': left = true; break;
            case '+': plus = true; break;
            case ' ': space = true; break;
            case '#': hash = true; break;
            case '0': zero = true; break;
            default: more = false;
        }
    }
    const auto count = [&](int& n) {
        if (at(i) == '*') n = -2, ++i;
        else
            for (n = 0; at(i) >= '0' && at(i) <= '9'; ++i) n = std::min(10000, n * 10 + (at(i) - '0'));
    };
    count(width);
    if (at(i) == '.') ++i, count(precision);
    for (;; ++i) {
        if (at(i) == 'h') --size;
        else if (at(i) == 'l') ++size;
        else if (at(i) == 'j') size = 2;
        else if (at(i) != 'z' && at(i) != 't') break;
    }
    type = at(i);
    if (type) ++i;
    while ((at(i) & 0xC0) == 0x80) ++i;  // (a character may be several bytes)
    written = how.substr(from, i - from);
    return true;
}
std::string Slot::against(char of, int bits, int intBits) const {
    const std::string me = "sprintf(): " + written;
    if (!std::strchr("diuxXocsfFeEgG", type)) return "sprintf() has no " + written;
    if (intBits == 16 && (size > 1 || width == -2 || precision == -2)) return std::string("an Uno's sprintf() has no ") + (size > 1 ? "ll" : "*") + ", it would stop at " + written;
    if (type == 's') return of == 's' ? "" : me + " needs a text, and this is a number: " + (of == 'f' ? "%f" : "%d");
    if (of == 's') return me + " needs a number, and this is a text: %s";
    if (broken() && of == 'i') return me + " needs a number with decimals, and this one is whole: %d, or (float)value";
    if (!broken() && of == 'f') return me + " needs a whole number, and this one has decimals: (int)value, or " + (intBits == 16 ? "dtostrf()" : "%f");
    const int given = std::max(bits, intBits), taken = type == 'c' || size < 1 ? intBits : size > 1 ? 64 : 32;
    if (broken() || bits == 0 || given == taken) return "";
    return me + " does not suit " + (given == 64 ? "a long long: " : given == intBits ? "an int: " : "a long: ") + (type == 'c' ? "(char)value" : std::string(given == 64 ? "%ll" : given == intBits ? "%" : "%l") + type);
}
bool formatC(Machine& m, const std::string& how, const std::vector<Value>& values, std::string& out) {
    const bool  uno  = m.pace.intBits == 16;
    size_t      used = 0, i = 0;
    std::string plain;
    Slot        s;
    out.clear();
    for (;;) {
        const bool any = s.next(how, i, plain);
        out += plain;
        if (!any || !s.type) return true;
        if (s.type == '%') {
            out += '%';
            continue;
        }
        const Value* v    = nullptr;
        const auto   take = [&] {
            if (used >= values.size()) return m.blame("TypeError", "sprintf(): there is no value for " + s.written + " (a real one writes whatever stands in the memory)");
            return v = &values[used++], true;
        };
        for (int* n : {&s.width, &s.precision}) {
            if (*n != -2 || uno) continue;
            if (!take()) return false;
            if (!v->whole()) return m.blame("TypeError", "sprintf(): the * of " + s.written + " needs a whole number");
            *n = static_cast<int>(std::clamp<long long>(v->i, n == &s.width ? -10000 : -1, 10000));
        }
        if (!take()) return false;
        const Value&      x  = *v;
        const std::string no = s.against(isText(x) ? 's' : x.t == Value::tFloat ? 'f' : 'i', 0, m.pace.intBits);
        if (!no.empty()) return m.blame("TypeError", no);
        Form        k;
        std::string head, body;
        bool        zero = s.zero && !s.left && s.width >= 0;
        k.width = std::abs(s.width);
        const std::string sign = s.plus ? "+" : s.space ? " " : "";
        if (s.type == 's') {
            body = textOf(x);
            if (s.precision >= 0) body.resize(std::min(body.size(), static_cast<size_t>(s.precision)));
            zero = false;
        } else if (s.type == 'c') {
            body = std::string(1, static_cast<char>(x.i));
            zero = false;
        } else if (s.broken()) {
            body = uno ? "?" : decimal(std::fabs(x.f), s.type, s.precision < 0 ? 6 : s.precision, s.hash);  // (an Uno's cannot do it, and writes a ?)
            head = uno ? "" : std::signbit(x.f) ? "-" : sign;
            zero = zero && !uno && std::isfinite(x.f);
        } else {
            const int  bits = s.size > 1 ? 64 : s.size == 1 ? 32 : uno ? 16 : s.size == -1 ? 16 : s.size < -1 ? 8 : 32;
            const bool ten  = s.type == 'd' || s.type == 'i', hex = s.type == 'x' || s.type == 'X';
            const auto all  = bits < 64 ? (1ull << bits) - 1 : ~0ull;
            auto       n    = static_cast<unsigned long long>(x.i) & all;
            const bool minus = ten && (n >> (bits - 1) & 1);
            if (minus) n = (0ull - n) & all;
            head = minus ? "-" : ten ? sign : s.hash && hex && n ? std::string("0") + s.type : "";
            body = digitsOf(n, ten || s.type == 'u' ? 10u : hex ? 16u : 8u, s.type == 'X', s.precision < 0 ? 1 : s.precision);
            if (s.hash && s.type == 'o' && (body.empty() || body[0] != '0')) body = "0" + body;
            zero = zero && s.precision < 0;
        }
        if (zero) k.fill = "0", k.align = '=';
        out += placed(head, body, k, s.left || s.width < 0 ? '<' : '>');
        m.toil(static_cast<size_t>(k.width) + body.size());
        if (out.size() > kLongestText) return m.blame("MemoryError", "the text gets too long");
    }
}

// ---- Going through things -----------------------------------------------------------------------------------------------------
// The text's character that begins at byte i, and where the next one begins.
static std::string character(const std::string& s, size_t& i) {
    const size_t from = i++;
    while (i < s.size() && (s[i] & 0xC0) == 0x80) ++i;
    return s.substr(from, i - from);
}

// Those of an Enum.
bool Machine::hasMembers(const Value& cls, Value& all) const {
    const auto it = nameIds_.find("__members__");
    if (it == nameIds_.end() || !cls.is(Sort::Class)) return false;
    for (const auto& [k, v] : static_cast<Class*>(cls.o)->attrs)
        if (k == it->second && v.is(Sort::Dict)) return all = v, true;
    return false;
}
bool Machine::iterator(const Value& of, Value& result) {
    const auto overOne = [this](const Value& what) {
        Iter* const it = make<Iter>();
        const Value held = Value::of(static_cast<Object*>(it));
        it->over = what;
        return held;
    };
    if (of.t == Value::tObject) {
        switch (of.o->sort) {
            case Sort::Iter: return result = of, true;
            case Sort::Gadget:
                if (static_cast<Gadget*>(of.o)->thing != Thing::File) break;
                return result = overOne(of), true;
            case Sort::Class:
                if (Value all; hasMembers(of, all)) {
                    std::vector<Value> v;
                    for (const auto& x : static_cast<Dict*>(all.o)->v)  // (one with two names counts once)
                        if (std::none_of(v.begin(), v.end(), [&](const Value& o) { return o.o == x.second.o; })) v.push_back(x.second);
                    return iterator(list(std::move(v)), result);
                }
                break;
            case Sort::Gen:
                if (static_cast<Gen*>(of.o)->async) break;
                return result = overOne(of), true;
            case Sort::Str: case Sort::List: case Sort::Tuple: case Sort::Dict: case Sort::Range: case Sort::Set: case Sort::Bytes: return result = overOne(of), true;
            case Sort::Array:
                if (arrayOf(of).shape.empty()) return blame("TypeError", "iteration over a 0-d array");
                return result = overOne(of), true;
            case Sort::Instance: {
                Value through;
                if (own(of, "__next__") && !own(of, "__iter__")) through = of;
                else if (!asks(of, "__iter__", {}, through)) break;
                if (through.is(Sort::Iter)) return result = through, true;
                if (through.is(Sort::Gen)) return iterator(Value(through), result);
                if (!own(through, "__next__")) return blame("TypeError", std::string("iter() returned non-iterator of type '") + typeName(through) + "'");
                return result = overOne(through), true;
            }
            default: break;
        }
    }
    return blame("TypeError", std::string("'") + typeName(of) + "' object is not iterable");
}

bool Machine::next(Iter& it, Value& result) {
    Object* o = it.over.o;
    switch (o->sort) {
        case Sort::List: case Sort::Tuple: {
            const List& l = *static_cast<List*>(o);
            if (it.at >= static_cast<long long>(l.v.size())) return false;
            result = l.v[static_cast<size_t>(it.at++)];
            return true;
        }
        case Sort::Range: {
            const Range& r = *static_cast<Range*>(o);
            if (it.at >= r.count()) return false;
            result = Value::of(r.from + r.by * it.at++);
            return true;
        }
        case Sort::Bytes: {
            const Bytes& b = *static_cast<Bytes*>(o);
            if (it.at >= static_cast<long long>(b.size())) return false;
            result = Value::of(static_cast<int>(static_cast<unsigned char>(b.data()[it.at++])));
            return true;
        }
        case Sort::Array:
            if (it.at >= static_cast<Array*>(o)->shape[0]) return false;
            result = arrayItem(*this, it.over, Value::of(it.at++));
            return true;
        case Sort::Dict: case Sort::Set: {
            const Dict& d = *static_cast<Dict*>(o);
            if (it.at >= static_cast<long long>(d.v.size())) return false;
            result = d.v[static_cast<size_t>(it.at++)].first;
            return true;
        }
        case Sort::Str: {
            const std::string& s = static_cast<Str*>(o)->s;
            size_t             i = static_cast<size_t>(it.at);
            if (i >= s.size()) return false;
            result = str(character(s, i));
            it.at  = static_cast<long long>(i);
            return true;
        }
        case Sort::Gadget: return fileLine(*this, *static_cast<Gadget*>(o), result);
        case Sort::Gen: return pull(it.over, result);
        case Sort::Instance: {
            const Value* fn = own(it.over, "__next__");
            if (!fn || !now_) return false;
            if (callNow(*now_, Value(*fn), {it.over}, result)) return true;
            Value end;
            builtin(*this, name("StopIteration"), end);
            if (!thrown_.is(Sort::Instance) || !subclass(static_cast<Instance*>(thrown_.o)->cls, end)) throw Raised{};
            return thrown_ = Value(), false;
        }
        default: return false;
    }
}

bool Machine::iterate(const Value& v, std::vector<Value>& items) {
    Value it;
    if (!iterator(v, it)) return false;
    Value x;
    while (next(*static_cast<Iter*>(it.o), x)) {
        items.push_back(x);
        if (items.size() > kLongestList) return blame("MemoryError", "too many elements");
    }
    toil(items.size() * sizeof(Value));
    return true;
}

// ---- Exceptions ------------------------------------------------------------------------------------------------------------------
Value Machine::exception(const char* cls, const std::string& text) {
    Instance*   e = make<Instance>();
    const Value held = Value::of(static_cast<Object*>(e));
    Value       c;
    if (!builtin(*this, name(cls), c) || !c.is(Sort::Class)) builtin(*this, name("Exception"), c);
    e->cls = c;
    e->attrs.emplace_back(name("args"), list({str(text)}, Sort::Tuple));
    return held;
}
bool Machine::blame(const char* cls, const std::string& text) {
    thrown_ = exception(cls, text);
    return false;
}
bool Machine::blame(const char* cls, const Value& what) {
    thrown_ = exception(cls, "");
    static_cast<Instance*>(thrown_.o)->attrs.back().second = list({what}, Sort::Tuple);
    return false;
}
bool Machine::subclass(const Value& cls, const Value& of) const {
    for (const Value* c = &cls; c->is(Sort::Class); c = &static_cast<Class*>(c->o)->base)
        if (c->o == of.o) return true;
    return false;
}
// Goes to the nearest 'except' or 'finally' of this fiber.
bool Machine::raise(Fiber& f, Value& e) {
    if (Instance* const x = e.is(Sort::Instance) ? static_cast<Instance*>(e.o) : nullptr; x && x->line == 0 && !f.frames.empty()) x->line = f.line, x->code = f.frames.back().code;
    for (size_t k = f.frames.size(), to = f.handlers.empty() ? floor_ : std::max(floor_, static_cast<size_t>(f.handlers.back().frame) + 1); k > to; --k) {  // it leaves these
        if (!f.frames[k - 1].gen.is(Sort::Gen)) continue;
        const Gen& g = *static_cast<Gen*>(f.frames[k - 1].gen.o);
        if (g.how == Gen::Close && isError(e, "GeneratorExit")) {  // that is what close() wants
            const size_t base = static_cast<size_t>(f.frames[k - 1].base);
            shrink(f, k - 1), f.stack.resize(base), f.stack.push_back(Value::none());
            return true;
        }
        if (!isError(e, "StopIteration")) continue;
        e = exception("RuntimeError", std::string(g.async ? "coroutine" : "generator") + " raised StopIteration");
        shrink(f, k - 1);
        return raise(f, e);
    }
    if (f.handlers.empty()) return false;
    const Handler h = f.handlers.back();
    f.handlers.pop_back();
    lately = e;
    shrink(f, static_cast<size_t>(h.frame) + 1);
    f.stack.resize(static_cast<size_t>(h.height));
    f.stack.push_back(e);
    f.frames.back().pc = h.pc;
    return true;
}
Machine::Went Machine::fail(Fiber& f, const char* cls, const std::string& text) {
    blame(cls, text);
    Value e = std::move(thrown_);
    if (raise(f, e)) return Went::On;
    thrown_ = e;
    return Went::Lost;
}

void Machine::die(int line, const std::string& text) {
    const size_t colon = language == Language::Arduino ? text.find(": ") : std::string::npos;  // C++ has no names for such mistakes
    mistake.text       = colon == std::string::npos ? text : text.substr(colon + 2);
    if (language == Language::Arduino) {  // (and the words of the libraries, which are Python here, would say nothing)
        const auto ends = [&](const char* s) { return mistake.text.size() >= std::strlen(s) && mistake.text.compare(mistake.text.size() - std::strlen(s), std::string::npos, s) == 0; };
        if (ends(" index out of range") || mistake.text == "index out of range") mistake.text = "an array is shorter than this function of the library needs (a real board would go on in the memory behind it)";
        if (mistake.text == "byte must be in range(0, 256)") mistake.text = "one of these numbers does not fit into a byte (0 to 255)";
    }
    over               = true;
    print(placeOf(line) + ": " + mistake.text + "\n");
    mistake            = told(line, mistake.text);
}
const std::string* Machine::ownModule(std::string name, std::string* file) const {
    std::replace(name.begin(), name.end(), '.', '/');
    for (const char* end : {"/__init__.py", ".py"})
        if (const std::string* const text = files.find(name + end)) {
            if (file) *file = name + end;
            return text;
        }
    return nullptr;
}
bool Machine::ownFolder(std::string name) const {
    std::replace(name.begin(), name.end(), '.', '/');
    name += '/';
    const auto of = [](const std::string& s) { return s.size() > 3 && s.compare(s.size() - 3, 3, ".py") == 0; };
    return std::any_of(files.all().begin(), files.all().end(), [&](const auto& f) { return f.first.compare(0, name.size(), name) == 0 && of(f.first); });
}

// ---- Arithmetic --------------------------------------------------------------------------------------------------------------------

// x // y and x % y. (Both come from the exact remainder: 1 // 0.1 is 9.0, as 0.1 is a little more than a tenth.)
static double divided(double x, double y, double& rest) {
    rest     = std::fmod(x, y);
    double n = (x - rest) / y;
    if (rest == 0.0) rest = std::copysign(0.0, y);
    else if ((rest < 0.0) != (y < 0.0)) rest += y, n -= 1.0;  // Python rounds down
    if (n == 0.0) return std::copysign(0.0, x / y);
    const double down = std::floor(n);
    return n - down > 0.5 ? down + 1.0 : down;
}

bool Machine::binary(int op, const Value& a, const Value& b, Value& result) {
    static const char* const kSigns[] = {"+", "-", "*", "/", "//", "%", "** or pow()", "&", "|", "^", "<<", ">>"};
    if (a.t >= Value::tObject || b.t >= Value::tObject) {
        const auto row  = [](const Value& v) { return v.is(Sort::List) || v.is(Sort::Tuple); };
        const auto fits = [&row](const Value& v) { return v.number() || v.is(Sort::Array) || row(v); };
        // (A list times np.int64(2) is the list twice.)
        if ((ofArrays(a) || ofArrays(b)) && fits(a) && fits(b) && !(op == kMul && ((row(a) && b.t == Value::tWhole) || (row(b) && a.t == Value::tWhole)))) return result = op == kAt ? multiplied(*this, a, b) : joinArrays(*this, op, a, b), true;
    }
    if (op == kAt) return blame("TypeError", std::string("unsupported operand type(s) for @: '") + typeName(a) + "' and '" + typeName(b) + "'");
    if (a.whole() && b.whole()) {
        const long long x = a.i, y = b.i;
        auto            wide = [&](double r) { return std::fabs(r) < 9.2e18 || blame("OverflowError", "whole numbers end at 9.2e18 here"); };
        switch (op) {
            case kAdd: {
                const long long r = static_cast<long long>(static_cast<unsigned long long>(x) + static_cast<unsigned long long>(y));
                return ((x ^ r) & (y ^ r)) < 0 ? wide(1e19) : (result = Value::of(r), true);  // (its sign is wrong: it did not fit)
            }
            case kSub: {
                const long long r = static_cast<long long>(static_cast<unsigned long long>(x) - static_cast<unsigned long long>(y));
                return ((x ^ y) & (x ^ r)) < 0 ? wide(1e19) : (result = Value::of(r), true);
            }
            case kMul: {
                const long long r     = static_cast<long long>(static_cast<unsigned long long>(x) * static_cast<unsigned long long>(y));
                const double    about = static_cast<double>(x) * static_cast<double>(y);
                return std::fabs(about) > 9.3e18 || (std::fabs(about) > 9.2e18 && (r < 0) != (about < 0.0)) ? wide(1e19) : (result = Value::of(r), true);
            }
            case kDiv: return y == 0 && language != Language::Arduino ? blame("ZeroDivisionError", "division by zero") : (result = Value::of(kept(kept(static_cast<double>(x)) / kept(static_cast<double>(y)))), true);
            case kFloor: case kMod: {
                if (y == 0) return blame("ZeroDivisionError", op == kFloor ? "integer division or modulo by zero" : "integer modulo by zero");
                long long q = x / y, r = x % y;
                if (r != 0 && (r < 0) != (y < 0)) --q, r += y;  // Python rounds down
                return result = Value::of(op == kFloor ? q : r), true;
            }
            case kPow: {
                if (y < 0) return x == 0 ? blame("ZeroDivisionError", "0.0 cannot be raised to a negative power") : (result = Value::of(kept(std::pow(static_cast<double>(x), static_cast<double>(y)))), true);
                if (!wide(std::pow(static_cast<double>(x), static_cast<double>(y)))) return false;
                long long r = 1, base = x;
                for (long long n = y; n > 0; n >>= 1) {
                    if (n & 1) r *= base;
                    if (n > 1) base *= base;
                }
                return result = Value::of(r), true;
            }
            case kAnd: return result = a.t == Value::tBool && b.t == Value::tBool ? Value::of((x & y) != 0) : Value::of(x & y), true;
            case kOr: return result = a.t == Value::tBool && b.t == Value::tBool ? Value::of((x | y) != 0) : Value::of(x | y), true;
            case kXor: return result = a.t == Value::tBool && b.t == Value::tBool ? Value::of((x ^ y) != 0) : Value::of(x ^ y), true;
            case kShl:
                if (y < 0) return blame("ValueError", "negative shift count");
                if (y > 62 || !wide(std::ldexp(static_cast<double>(x), static_cast<int>(y)))) return y > 62 && x != 0 ? blame("OverflowError", "whole numbers end at 9.2e18 here") : x == 0 && (result = Value::of(0), true);
                return result = Value::of(static_cast<long long>(static_cast<unsigned long long>(x) << y)), true;
            case kShr:
                if (y < 0) return blame("ValueError", "negative shift count");
                return result = Value::of(y > 62 ? (x < 0 ? -1ll : 0ll) : x >> y), true;
            default: break;
        }
    } else if (a.number() && b.number()) {
        const double x = kept(a.real()), y = kept(b.real());
        switch (op) {
            case kAdd: return result = Value::of(kept(x + y)), true;
            case kSub: return result = Value::of(kept(x - y)), true;
            case kMul: return result = Value::of(kept(x * y)), true;
            case kDiv: return y == 0.0 && language != Language::Arduino ? blame("ZeroDivisionError", "float division by zero") : (result = Value::of(kept(x / y)), true);  // (C++: infinity)
            case kFloor: case kMod: {
                if (y == 0.0) return blame("ZeroDivisionError", op == kFloor ? "float floor division by zero" : "float modulo");
                double       rest;
                const double n = divided(x, y, rest);
                return result = Value::of(kept(op == kFloor ? n : rest)), true;
            }
            case kPow: {
                const double r = std::pow(x, y);
                if (std::isnan(r) && !std::isnan(x) && !std::isnan(y)) return blame("ValueError", "a negative number to a broken power is not a real number");
                return result = Value::of(kept(r)), true;
            }
            default: break;
        }
    } else if (isText(a) && op == kAdd && isText(b)) {
        if (textOf(a).size() + textOf(b).size() > kLongestText) return blame("MemoryError", "the text gets too long");
        return result = str(textOf(a) + textOf(b)), true;
    } else if (a.is(Sort::Bytes) && b.is(Sort::Bytes) && op == kAdd) {
        if (rawOf(a).size() + rawOf(b).size() > kLongestData) return blame("MemoryError", "these are too many bytes");
        return result = data(rawOf(a).text() + rawOf(b).text(), rawOf(a).kind == Bytes::Array ? Bytes::Array : Bytes::Fixed), true;
    } else if ((a.is(Sort::Set) && b.is(Sort::Set) && (op == kOr || op == kAnd || op == kSub || op == kXor)) || (a.is(Sort::Dict) && b.is(Sort::Dict) && op == kOr)) {
        return result = joined(op, a, b), true;
    } else if (op == kMul && ((a.t == Value::tObject && b.whole()) || (b.t == Value::tObject && a.whole()))) {
        const Value&    of = a.t == Value::tObject ? a : b;
        const long long n  = std::max(0ll, a.t == Value::tObject ? b.i : a.i);
        if (isText(of)) {
            if (static_cast<double>(n) * static_cast<double>(textOf(of).size()) > 1e7) return blame("MemoryError", "the text gets too long");
            std::string s;
            for (long long i = 0; i < n; ++i) s += textOf(of);
            return result = str(s), true;
        }
        if (of.is(Sort::Bytes)) {
            if (static_cast<double>(n) * static_cast<double>(rawOf(of).size()) > 1e7) return blame("MemoryError", "these are too many bytes");
            std::string s;
            for (long long i = 0; i < n; ++i) s.append(rawOf(of).data(), rawOf(of).size());
            return result = data(std::move(s), rawOf(of).kind == Bytes::Array ? Bytes::Array : Bytes::Fixed), true;
        }
        if (of.is(Sort::List) || of.is(Sort::Tuple)) {
            const std::vector<Value>& v = static_cast<List*>(of.o)->v;
            if (static_cast<double>(n) * static_cast<double>(v.size()) > 2e6) return blame("MemoryError", "the list gets too long");
            std::vector<Value> all;
            for (long long i = 0; i < n; ++i) all.insert(all.end(), v.begin(), v.end());
            return result = list(std::move(all), of.o->sort), true;
        }
    } else if (op == kAdd && a.t == Value::tObject && b.t == Value::tObject && a.o->sort == b.o->sort && (a.is(Sort::List) || a.is(Sort::Tuple))) {
        const auto &one = static_cast<List*>(a.o)->v, &more = static_cast<List*>(b.o)->v;
        if (one.size() + more.size() > kLongestList) return blame("MemoryError", "the list gets too long");
        std::vector<Value> all;
        all.reserve(one.size() + more.size());
        all.insert(all.end(), one.begin(), one.end());
        all.insert(all.end(), more.begin(), more.end());
        return result = list(std::move(all), a.o->sort), true;
    } else if (isText(a) && op == kMod) {
        return percent(nullptr, textOf(a), b, result);
    } else if (a.is(Sort::Bytes) && op == kMod) {
        return percent(nullptr, rawOf(a).text(), b, result, &rawOf(a));
    }
    // (In the words of the real Python, as somebody may look them up.)
    const auto row = [](const Value& v) { return v.is(Sort::Str) || v.is(Sort::List) || v.is(Sort::Tuple); };
    if (op == kAdd && a.is(Sort::Bytes)) return blame("TypeError", std::string("can't concat ") + typeName(b) + " to " + typeName(a));
    if (op == kAdd && row(a)) return blame("TypeError", std::string("can only concatenate ") + typeName(a) + " (not \"" + typeName(b) + "\") to " + typeName(a));
    if (op == kMul && (row(a) || row(b))) return blame("TypeError", std::string("can't multiply sequence by non-int of type '") + typeName(row(a) ? b : a) + "'");
    return blame("TypeError", std::string("unsupported operand type(s) for ") + kSigns[op] + ": '" + typeName(a) + "' and '" + typeName(b) + "'");
}
Value Machine::joined(int op, const Value& a, const Value& b) {
    const Dict &x = *static_cast<Dict*>(a.o), &y = *static_cast<Dict*>(b.o);
    Dict*       d    = make<Dict>(a.o->sort);
    const Value held = Value::of(static_cast<Object*>(d));
    for (const auto& [k, v] : x.v) {
        toil(sizeof(Value));
        if (op == kOr || (find(y, k) >= 0) == (op == kAnd)) store(*d, k, v);
    }
    if (op == kOr || op == kXor)
        for (const auto& [k, v] : y.v) {
            toil(sizeof(Value));
            if (op == kOr || find(x, k) < 0) store(*d, k, v);
        }
    return held;
}

bool Machine::compare(int op, const Value& a, const Value& b, bool& result) {
    if ((a.is(Sort::Array) || b.is(Sort::Array)) && !a.is(Sort::Instance) && !b.is(Sort::Instance)) {
        Value said;
        return compared(op, a, b, said) && (result = truth(said), true);
    }
    if (op == kEqual) return result = equal(a, b), true;
    if (a.is(Sort::Instance) || b.is(Sort::Instance)) {
        static const char* const kThis[] = {"__lt__", "__le__", "__gt__", "__ge__"}, *const kThat[] = {"__gt__", "__ge__", "__lt__", "__le__"};
        Value said;
        if (op == kNotEqual ? asks(a, "__ne__", {b}, said) : asks(a, kThis[op - kLess], {b}, said) || asks(b, kThat[op - kLess], {a}, said)) return result = truth(said), true;
    }
    if (op == kNotEqual) return result = !equal(a, b), true;
    int order = 0;  // -1, 0, 1; 2: neither
    if (a.whole() && b.whole()) order = a.i < b.i ? -1 : a.i > b.i;
    else if (a.number() && b.number()) order = a.real() < b.real() ? -1 : a.real() > b.real() ? 1 : a.real() == b.real() ? 0 : 2;
    else if (isText(a) && isText(b)) toil(std::min(textOf(a).size(), textOf(b).size())), order = textOf(a).compare(textOf(b)), order = order < 0 ? -1 : order > 0;
    else if (a.t == Value::tObject && b.t == Value::tObject && a.o->sort == b.o->sort && (a.is(Sort::List) || a.is(Sort::Tuple))) {
        const auto &x = static_cast<List*>(a.o)->v, &y = static_cast<List*>(b.o)->v;
        for (size_t i = 0; i < std::min(x.size(), y.size()); ++i) {
            toil(sizeof(Value));
            if (!equal(x[i], y[i])) return compare(op, x[i], y[i], result);
        }
        order = x.size() < y.size() ? -1 : x.size() > y.size();
    } else if (a.is(Sort::Bytes) && b.is(Sort::Bytes)) {
        order = rawOf(a).text().compare(rawOf(b).text()), order = order < 0 ? -1 : order > 0;
    } else if (a.is(Sort::Set) && b.is(Sort::Set)) {  // is it a part of the other?
        const auto part = [this](const Value& p, const Value& q) {
            const auto& all = static_cast<Dict*>(p.o)->v;
            return std::all_of(all.begin(), all.end(), [&](const auto& k) { return toil(sizeof(Value)), find(*static_cast<Dict*>(q.o), k.first) >= 0; });
        };
        const bool less = part(a, b), more = part(b, a);
        order = less && more ? 0 : less ? -1 : more ? 1 : 2;
    } else {
        static const char* const kSigns[] = {"<", "<=", ">", ">="};
        return blame("TypeError", std::string("'") + kSigns[op - kLess] + "' not supported between instances of '" + typeName(a) + "' and '" + typeName(b) + "'");
    }
    result = op == kLess ? order == -1 : op == kLessEqual ? order == -1 || order == 0 : op == kGreater ? order == 1 : order == 1 || order == 0;
    return true;
}

// ---- Parts of things --------------------------------------------------------------------------------------------------------------
static bool place(long long& i, size_t n) {  // -1 is the last one
    if (i < 0) i += static_cast<long long>(n);
    return i >= 0 && i < static_cast<long long>(n);
}
static std::vector<std::string> characters(const std::string& s) {
    std::vector<std::string> v;
    for (size_t i = 0; i < s.size();) v.push_back(character(s, i));
    return v;
}

// What stands in the brackets of x[1:5] is a value of its own, where a class of the program is asked for it.
static const std::vector<Value>* sliceIn(const Value& at) { return at.is(Sort::Tuple) && static_cast<List*>(at.o)->slice ? &static_cast<List*>(at.o)->v : nullptr; }

bool Machine::item(const Value& of, const Value& at, Value& result) {
    if (of.is(Sort::Array)) return result = arrayItem(*this, of, at), true;
    if (const auto* q = sliceIn(at)) {
        const Value held = at;
        return slice(of, (*q)[0], (*q)[1], (*q)[2], result);
    }
    if (Value all; of.is(Sort::Class) && hasMembers(of, all)) return item(all, at, result);
    if (of.is(Sort::Dict)) {
        Dict&     d = *static_cast<Dict*>(of.o);
        const int i = find(d, at);
        if (i >= 0) return result = d.v[static_cast<size_t>(i)].second, true;
        if (d.other.nothing() || !now_) return blame("KeyError", at);
        const Value held = of, key = at, fn = d.other;
        Value       x;
        if (!callNow(*now_, fn, {}, x)) return false;
        return store(d, key, x), result = std::move(x), true;
    }
    if (of.is(Sort::Bytes)) {
        long long i = at.i;
        if (!at.whole()) return blame("TypeError", (rawOf(of).kind == Bytes::Fixed ? std::string("byte") : std::string(typeName(of))) + " indices must be integers or slices, not " + typeName(at));
        if (!place(i, rawOf(of).size())) return blame("IndexError", rawOf(of).kind == Bytes::Array ? "bytearray index out of range" : "index out of range");
        return result = Value::of(static_cast<int>(static_cast<unsigned char>(rawOf(of).data()[i]))), true;
    }
    if (of.is(Sort::List) || of.is(Sort::Tuple) || of.is(Sort::Str) || of.is(Sort::Range)) {
        if (!at.whole()) return blame("TypeError", std::string(typeName(of)) + " indices must be integers or slices, not " + typeName(at));
        long long i = at.i;
        if (of.is(Sort::Range)) {
            const Range& r = *static_cast<Range*>(of.o);
            if (!place(i, static_cast<size_t>(r.count()))) return blame("IndexError", "range object index out of range");
            return result = Value::of(r.from + i * r.by), true;
        }
        if (of.is(Sort::Str)) {
            long long n = 0;
            length(of, n);
            if (!place(i, static_cast<size_t>(n))) return blame("IndexError", "string index out of range");
            const std::string& s = textOf(of);
            if (static_cast<size_t>(n) == s.size()) return result = str(std::string(1, s[static_cast<size_t>(i)])), true;
            toil(s.size());
            size_t from = 0;
            for (; i > 0; --i) character(s, from);
            return result = str(character(s, from)), true;
        }
        const std::vector<Value>& v = static_cast<List*>(of.o)->v;
        if (!place(i, v.size())) return blame("IndexError", std::string(typeName(of)) + " index out of range");
        return result = v[static_cast<size_t>(i)], true;
    }
    if (of.t > Value::tObject && at.is(Sort::Tuple) && static_cast<List*>(at.o)->v.empty()) return result = of, true;  // np.int64(5)[()]
    return blame("TypeError", std::string("'") + typeName(of) + "' object is not subscriptable");
}
bool Machine::setItem(const Value& of, const Value& at, const Value& to) {
    if (of.is(Sort::Array)) return arraySet(*this, of, at, to), true;
    if (const auto* q = sliceIn(at)) {
        const Value held = at;
        return setSlice(of, (*q)[0], (*q)[1], (*q)[2], to);
    }
    if (of.is(Sort::Dict)) {
        store(*static_cast<Dict*>(of.o), at, to);
        return true;
    }
    if (of.is(Sort::List)) {
        if (!at.whole()) return blame("TypeError", std::string("list indices must be integers or slices, not ") + typeName(at));
        std::vector<Value>& v = static_cast<List*>(of.o)->v;
        long long           i = at.i;
        if (!place(i, v.size())) return blame("IndexError", "list assignment index out of range");
        v[static_cast<size_t>(i)] = to;
        return true;
    }
    if (of.is(Sort::Bytes) && rawOf(of).open) {
        long long i = at.i;
        if (!at.whole()) return blame("TypeError", std::string(typeName(of)) + " indices must be integers or slices, not " + typeName(at));
        if (!to.whole()) return blame("TypeError", std::string("'") + typeName(to) + "' object cannot be interpreted as an integer");
        if (!place(i, rawOf(of).size())) return blame("IndexError", std::string(typeName(of)) + " index out of range");
        if ((to.i < 0 || to.i > 255) && language == Language::Python) return blame("ValueError", "byte must be in range(0, 256)");
        rawOf(of).data()[i] = static_cast<char>(to.i & 255);  // (MicroPython takes the lowest eight bits)
        return true;
    }
    return blame("TypeError", std::string("'") + typeName(of) + "' object does not support item assignment");
}
// from:to:step as a value of its own.
Value Machine::cutOf(const Value& lo, const Value& hi, const Value& by) {
    const Value v = list({lo, hi, by}, Sort::Tuple);
    return static_cast<List*>(v.o)->slice = true, v;
}
// What a < b gives: yes or no, or of arrays an array of these.
bool Machine::compared(int op, const Value& a, const Value& b, Value& result) {
    if ((ofArrays(a) || ofArrays(b)) && !a.is(Sort::Instance) && !b.is(Sort::Instance)) {
        const auto fits = [](const Value& v) { return v.number() || v.is(Sort::Array) || v.is(Sort::List) || v.is(Sort::Tuple); };
        if (fits(a) && fits(b)) return result = joinArrays(*this, op, a, b), true;
        const Value& one = a.is(Sort::Array) ? a : b;
        if (one.is(Sort::Array)) {
            if (op == kEqual || op == kNotEqual) {  // (none of them is a text)
                const Value all = newArray(*this, Number::Bool, arrayOf(one).shape);
                if (op == kNotEqual) std::fill(arrayOf(all).all->begin(), arrayOf(all).all->end(), '\1');
                return result = settled(*this, all), true;
            }
            return blame("TypeError", std::string("'") + (op == kLess ? "<" : op == kLessEqual ? "<=" : op == kGreater ? ">" : ">=") + "' not supported between instances of '" + typeName(a) + "' and '" + typeName(b) + "'");
        }
    }
    bool r = false;
    if (!compare(op, a, b, r)) return false;
    return result = Value::of(r), true;
}
// Where a slice of a row of n begins, where it ends (without that place), and the steps.
bool Machine::cut(long long n, const Value& lo, const Value& hi, const Value& by, long long& from, long long& to, long long& step) {
    for (const Value* v : {&lo, &hi, &by})
        if (!v->isNone() && !v->whole()) return blame("TypeError", "slice indices must be integers");
    step = by.isNone() ? 1 : by.i;
    if (step == 0) return blame("ValueError", "slice step cannot be zero");
    auto end = [&](const Value& v, long long otherwise) {
        if (v.isNone()) return otherwise;
        const long long i = v.i < 0 ? v.i + n : v.i;
        return step > 0 ? std::clamp(i, 0ll, n) : std::clamp(i, -1ll, n - 1);
    };
    from = end(lo, step > 0 ? 0 : n - 1), to = end(hi, step > 0 ? n : -1);
    return true;
}
bool Machine::setSlice(const Value& of, const Value& lo, const Value& hi, const Value& by, const Value& what) {
    long long  n = 0, from, to, step;
    const bool raw = of.is(Sort::Bytes) && rawOf(of).open;
    if (of.is(Sort::Array)) return arraySet(*this, of, cutOf(lo, hi, by), what), true;
    if (!raw && !(of.is(Sort::List) && !static_cast<List*>(of.o)->queue)) return blame("TypeError", std::string("'") + typeName(of) + "' object does not support item assignment");
    std::vector<Value> v;
    std::string        s;  // the same, if it is bytes that are wanted and there
    const bool         ready = raw && (what.is(Sort::Bytes) || what.is(Sort::Array));
    if (ready) s = what.is(Sort::Bytes) ? rawOf(what).text() : rawOfArray(what);
    if (!length(of, n) || !cut(n, lo, hi, by, from, to, step) || (!ready && !iterate(what, v))) return false;
    if (step == 1) to = std::max(from, to);
    const long long room = step > 0 ? (to > from ? (to - from + step - 1) / step : 0) : (from > to ? (from - to - step - 1) / -step : 0), many = static_cast<long long>(ready ? s.size() : v.size());
    if (step != 1 && many != room && !(many == 0 && step > 0)) return blame("ValueError", "attempt to assign sequence of size " + std::to_string(many) + " to extended slice of size " + std::to_string(room));
    toil((ready ? 1 : 4) * static_cast<size_t>(n + many));
    if (raw) {
        for (const Value& x : v) {
            if (!x.whole()) return blame("TypeError", std::string("'") + typeName(x) + "' object cannot be interpreted as an integer");
            if (x.i < 0 || x.i > 255) return blame("ValueError", "byte must be in range(0, 256)");
            s += static_cast<char>(x.i);
        }
        const Bytes& b = rawOf(of);
        if (b.kind == Bytes::View && many != room) return blame("ValueError", "memoryview assignment: lvalue and rvalue have different structures");
        if (many == room && step == 1) {
            std::copy(s.begin(), s.end(), b.data() + from);
        } else if (many == room) {
            for (size_t k = 0; k < s.size(); ++k) b.data()[from + static_cast<long long>(k) * step] = s[k];
        } else if (step == 1) {
            hold(s.size());
            b.all->replace(static_cast<size_t>(from), static_cast<size_t>(to - from), s);
        } else {
            for (long long k = room; k-- > 0;) b.all->erase(static_cast<size_t>(from + k * step), 1);
        }
        return true;
    }
    List&               l = *static_cast<List*>(of.o);
    std::vector<Value>& a = l.v;
    if (many == room) {
        for (size_t k = 0; k < v.size(); ++k) a[static_cast<size_t>(from + static_cast<long long>(k) * step)] = std::move(v[k]);
    } else if (step == 1) {
        grow(l, v.size());
        a.erase(a.begin() + static_cast<std::ptrdiff_t>(from), a.begin() + static_cast<std::ptrdiff_t>(to));
        a.insert(a.begin() + static_cast<std::ptrdiff_t>(from), std::make_move_iterator(v.begin()), std::make_move_iterator(v.end()));
    } else {
        for (long long k = room; k-- > 0;) a.erase(a.begin() + static_cast<std::ptrdiff_t>(from + k * step));
    }
    return true;
}
bool Machine::slice(const Value& of, const Value& lo, const Value& hi, const Value& by, Value& result) {
    long long n, from, to, step;
    if (of.is(Sort::Array)) return result = arrayItem(*this, of, cutOf(lo, hi, by)), true;
    if (!(of.is(Sort::Str) || of.is(Sort::List) || of.is(Sort::Tuple) || of.is(Sort::Bytes)) || !length(of, n)) return blame("TypeError", std::string("'") + typeName(of) + "' object cannot be sliced");
    if (!cut(n, lo, hi, by, from, to, step)) return false;
    if (of.is(Sort::Bytes)) {
        const Bytes& b = rawOf(of);
        if (b.kind == Bytes::View && step == 1) return result = Value::of(static_cast<Object*>(make<Bytes>(b, static_cast<size_t>(from), static_cast<size_t>(std::max(0ll, to - from))))), true;
        std::string s;
        for (long long i = from; step > 0 ? i < to : i > to; i += step) s += b.data()[i];
        return result = data(std::move(s), b.kind == Bytes::Array ? Bytes::Array : Bytes::Fixed), true;
    }
    if (of.is(Sort::Str)) {
        const std::string& t = textOf(of);
        std::string        s;
        if (static_cast<size_t>(n) == t.size()) {  // each character is one byte
            if (step == 1) return result = str(from < to ? t.substr(static_cast<size_t>(from), static_cast<size_t>(to - from)) : ""), true;
            for (long long i = from; step > 0 ? i < to : i > to; i += step) s += t[static_cast<size_t>(i)];
            return result = str(std::move(s)), true;
        }
        toil(40 * t.size());
        const std::vector<std::string> c = characters(t);
        for (long long i = from; step > 0 ? i < to : i > to; i += step) s += c[static_cast<size_t>(i)];
        return result = str(std::move(s)), true;
    }
    const std::vector<Value>& v = static_cast<List*>(of.o)->v;
    std::vector<Value>        some;
    for (long long i = from; step > 0 ? i < to : i > to; i += step) some.push_back(v[static_cast<size_t>(i)]);
    return result = list(std::move(some), of.o->sort), true;
}
bool Machine::contains(const Value& of, const Value& what, bool& result) {
    if (of.is(Sort::Str)) {
        if (!isText(what)) return blame("TypeError", std::string("'in <string>' requires string as left operand, not ") + typeName(what));
        return result = search(textOf(of), textOf(what)) != std::string::npos, true;
    }
    if (of.is(Sort::Bytes)) {
        if (what.whole() && (what.i < 0 || what.i > 255)) return blame("ValueError", "byte must be in range(0, 256)");
        if (!what.whole() && !what.is(Sort::Bytes)) return blame("TypeError", std::string("a bytes-like object is required, not '") + typeName(what) + "'");
        return result = search(rawOf(of).text(), what.whole() ? std::string(1, static_cast<char>(what.i)) : rawOf(what).text()) != std::string::npos, true;
    }
    if (of.is(Sort::Range) && what.whole()) {
        const Range& r = *static_cast<Range*>(of.o);
        const long long d = what.i - r.from;
        return result = d % r.by == 0 && d / r.by >= 0 && d / r.by < r.count(), true;
    }
    if (of.is(Sort::Dict) || of.is(Sort::Set)) return result = find(*static_cast<Dict*>(of.o), what) >= 0, true;
    Value it, x;
    if (of.is(Sort::Array)) {
        const Value  same = asArray(*this, joinArrays(*this, kEqual, of, what)), all = densely(*this, same);
        const Array& a    = arrayOf(all);
        return result = std::memchr(a.at(), 1, static_cast<size_t>(a.count())) != nullptr, true;
    }
    if (asks(of, "__contains__", {what}, x)) return result = truth(x), true;
    if (!iterator(of, it)) return blame("TypeError", std::string("argument of type '") + typeName(of) + "' is not iterable");
    result = false;
    while (!result && next(*static_cast<Iter*>(it.o), x)) toil(sizeof(Value)), result = equal(x, what);
    return true;
}

// What a class without a __setattr__ of its own does: for super().__setattr__(name, value).
static Did plainlySet(Call& c) {
    const bool bare = c.self.nothing();
    if (c.n != (bare ? 3 : 2) || !c.pos[bare ? 1 : 0].is(Sort::Str)) return c.raise("TypeError", "__setattr__() needs a name and a value");
    const Value of = bare ? c.pos[0] : c.self;
    Did         did;
    if (!c.m.setAttribute(c.f, of, c.m.name(static_cast<Str*>(c.pos[bare ? 1 : 0].o)->s), c.pos[bare ? 2 : 1], did)) return Did::Raise;
    return c.nothing();
}
// What __init__() of the classes does that are built in: an exception keeps what it is given.
static Did initialised(Call& c) {
    auto& attrs = static_cast<Instance*>(c.self.o)->attrs;
    Value base;
    builtin(c.m, c.m.name("BaseException"), base);
    if (!c.m.subclass(static_cast<Instance*>(c.self.o)->cls, base)) return c.n ? c.raise("TypeError", "object.__init__() takes exactly one argument (the instance to initialize)") : c.nothing();
    const int   args = c.m.name("args");
    const Value all  = c.m.list(std::vector<Value>(c.pos, c.pos + c.n), Sort::Tuple);
    for (auto& [k, v] : attrs)
        if (k == args) return v = all, c.nothing();
    attrs.emplace_back(args, all);
    return c.nothing();
}

template <bool Set>
static Did accessor(Call& c) {  // @x.setter: the same property, with one more function
    const Special* was = static_cast<Special*>(c.self.o);
    Special*       p   = c.m.make<Special>(Special::Property);
    const Value    held = Value::of(static_cast<Object*>(p));
    p->get = was->get, p->set = was->set;
    if (c.n != 1) return c.raise("TypeError", "a function is needed here");
    (Set ? p->set : p->get) = c.pos[0];
    return c.give(held);
}

bool Machine::attribute(const Value& of, int nameId, Value& result) {
    const std::string  n = names_[static_cast<size_t>(nameId)];  // (a copy: what follows may make new names)
    if ((ofArrays(of) || of.is(Sort::Dtype)) && arrayAttribute(*this, of, n, result)) return true;
    if (of.t == Value::tObject) {
        switch (of.o->sort) {
            case Sort::Module:
                if (moduleAttribute(*this, *static_cast<Module*>(of.o), n, result)) return true;
                if (Value own; now_ && n != "__getattr__" && n[0] != '_' && moduleAttribute(*this, *static_cast<Module*>(of.o), "__getattr__", own) && own.is(Sort::Func)) return callNow(*now_, own, {str(n)}, result);
                break;
            case Sort::Native:
                if (nativeAttribute(*this, *static_cast<Native*>(of.o), n, result)) return true;
                break;
            case Sort::Instance: case Sort::Class: {
                if (of.is(Sort::Instance))
                    for (const auto& [k, v] : static_cast<Instance*>(of.o)->attrs)
                        if (k == nameId) return result = v, true;
                const Value* c = of.is(Sort::Instance) ? &static_cast<Instance*>(of.o)->cls : &of;
                for (; c->is(Sort::Class); c = &static_cast<Class*>(c->o)->base) {
                    for (const auto& [k, v] : static_cast<Class*>(c->o)->attrs) {
                        if (k != nameId) continue;
                        const Special* sp = v.is(Sort::Special) ? static_cast<Special*>(v.o) : nullptr;
                        if (sp && sp->kind == Special::Static) return result = sp->get, true;
                        if (sp && sp->kind == Special::Property && of.is(Sort::Instance)) {
                            const Value get = sp->get;
                            return now_ && callNow(*now_, get, {of}, result);
                        }
                        if ((of.is(Sort::Instance) && v.is(Sort::Func)) || (sp && sp->kind == Special::Whole)) {
                            const Value held = v;
                            Bound*      b    = make<Bound>();
                            b->self = !sp ? of : of.is(Sort::Class) ? of : static_cast<Instance*>(of.o)->cls, b->fn = sp ? static_cast<Special*>(held.o)->get : held;
                            return result = Value::of(static_cast<Object*>(b)), true;
                        }
                        return result = v, true;
                    }
                }
                if (n == "__name__" && of.is(Sort::Class)) return result = str(static_cast<Class*>(of.o)->name.substr(static_cast<Class*>(of.o)->name.rfind('.') + 1)), true;  // (struct.error)
                if (n == "__class__" && of.is(Sort::Instance)) return result = static_cast<Instance*>(of.o)->cls, true;
                if ((n == "errno" || n == "strerror") && isError(of, "OSError")) {
                    const Value a = given(of);
                    const auto& v = static_cast<List*>(a.o)->v;
                    return result = n == "errno" ? (!v.empty() && v[0].whole() ? v[0] : Value::none()) : v.size() > 1 ? v[1] : Value::none(), true;
                }
                if (n == "__init__") {
                    Native* f = make<Native>(initialised, "__init__");
                    f->of     = Sort::Instance;
                    return result = Value::of(static_cast<Object*>(f)), true;
                }
                if (n == "__setattr__") {
                    Native* f = make<Native>(plainlySet, "__setattr__");
                    f->of     = Sort::Instance;
                    return result = Value::of(static_cast<Object*>(f)), true;
                }
                if (n == "__dict__") {
                    Dict* const d    = make<Dict>();
                    const Value held = Value::of(static_cast<Object*>(d));
                    for (const auto& [k, v] : of.is(Sort::Instance) ? static_cast<Instance*>(of.o)->attrs : static_cast<Class*>(of.o)->attrs) store(*d, str(names_[static_cast<size_t>(k)]), v);
                    return result = held, true;
                }
                if (const Value* fn = own(of, "__getattr__"); fn && now_) return callNow(*now_, Value(*fn), {of, str(n)}, result);
                break;
            }
            case Sort::Func:
                if (n == "__name__") {
                    const std::string& s = program.code[static_cast<size_t>(static_cast<Func*>(of.o)->code)].name;
                    return result = str(s.substr(s.rfind('.') + 1)), true;  // (that of a method is there with its class)
                }
                break;
            case Sort::Special:
                if (n == "setter" || n == "getter") {
                    Bound*      b    = make<Bound>();
                    const Value held = Value::of(static_cast<Object*>(b));
                    b->self = of, b->fn = Value::of(static_cast<Object*>(make<Native>(n == "setter" ? accessor<true> : accessor<false>, "accessor")));
                    return result = held, true;
                }
                break;
            default: break;
        }
        if (of.is(Sort::Tuple) && n.compare(0, 3, "tm_") == 0) {  // time.localtime().tm_hour
            static const char* const  kParts[] = {"tm_year", "tm_mon", "tm_mday", "tm_hour", "tm_min", "tm_sec", "tm_wday", "tm_yday", "tm_isdst"};
            const std::vector<Value>& v = static_cast<List*>(of.o)->v;
            for (size_t i = 0; i < 9 && v.size() == 9; ++i)
                if (n == kParts[i]) return result = v[i], true;
        }
        if (const auto* q = sliceIn(of); q && (n == "start" || n == "stop" || n == "step")) return result = (*q)[n == "start" ? 0 : n == "stop" ? 1 : 2], true;
    }
    if (NativeFn fn = methodOf(of, n)) {
        Native* f = make<Native>(fn, "method");
        Bound*  b = make<Bound>();
        b->self = of, b->fn = Value::of(static_cast<Object*>(f));
        return result = Value::of(static_cast<Object*>(b)), true;
    }
    if (Value name; language == Language::Python && of.is(Sort::Module) && moduleAttribute(*this, *static_cast<Module*>(of.o), "__name__", name)) return blame("AttributeError", "module '" + show(name) + "' has no attribute '" + n + "'");
    return blame("AttributeError", std::string("'") + typeName(of) + "' object has no attribute '" + n + "'");
}
// The same, for what a library may have to measure first.
static const char* const kNowhere = "this pointer leads nowhere (nullptr): a real board would crash";
Did Machine::attributeOf(Fiber& f, const Value& of, int nameId, Value& result) {
    if (of.is(Sort::Gadget)) {
        const Did d = gadgetAttribute(*this, f, *static_cast<Gadget*>(of.o), names_[nameId], result);
        if (d != Did::Unknown) return d;
    }
    if (language == Language::Arduino && of.t == Value::tNone) return blame("TypeError", kNowhere), Did::Raise;
    if (language == Language::Arduino && of.is(Sort::List) && !static_cast<List*>(of.o)->v.empty()) return attributeOf(f, Value(static_cast<List*>(of.o)->v[0]), nameId, result);  // a pointer to several objects
    return attribute(of, nameId, result) ? Did::Done : Did::Raise;
}
bool Machine::setAttribute(Fiber& f, const Value& of, int nameId, const Value& to, Did& did) {
    did = Did::Done;
    if (of.is(Sort::Array) && arraySetAttribute(*this, of, names_[static_cast<size_t>(nameId)], to)) return true;
    if (of.is(Sort::Instance) || of.is(Sort::Class)) {
        auto& attrs = of.is(Sort::Instance) ? static_cast<Instance*>(of.o)->attrs : static_cast<Class*>(of.o)->attrs;
        for (auto& [k, v] : attrs)
            if (k == nameId) return v = to, true;
        attrs.emplace_back(nameId, to);
        return true;
    }
    if (of.is(Sort::Gadget)) {
        did = gadgetSet(*this, f, *static_cast<Gadget*>(of.o), names_[nameId], to);
        if (did != Did::Unknown) return did != Did::Raise;
    }
    if (of.is(Sort::Module) && moduleSet(*this, *static_cast<Module*>(of.o), names_[nameId], to)) return true;
    if (language == Language::Arduino && of.t == Value::tNone) return blame("TypeError", kNowhere);
    if (language == Language::Arduino && of.is(Sort::List) && !static_cast<List*>(of.o)->v.empty()) return setAttribute(f, Value(static_cast<List*>(of.o)->v[0]), nameId, to, did);
    return blame("AttributeError", std::string("'") + typeName(of) + "' object has no attribute '" + names_[nameId] + "' that can be set");
}

// ---- Calls -----------------------------------------------------------------------------------------------------------------------------
const Value* Call::get(int i, const char* what) const {
    if (i >= 0 && i < n) return &pos[i];
    if (names && what)
        for (size_t k = 0; k < names->size(); ++k)
            if (m.nameOf((*names)[k]) == what) return &pos[n + static_cast<int>(k)];
    return nullptr;
}
double Call::num(int i, const char* what, double otherwise) const {
    const Value* v = get(i, what);
    return v && v->number() ? v->real() : otherwise;
}
long long Call::whole(int i, const char* what, long long otherwise) const {
    const Value* v = get(i, what);
    return v && v->number() ? (v->broken() ? static_cast<long long>(v->f) : v->i) : otherwise;
}
bool Call::yes(int i, const char* what, bool otherwise) const {
    const Value* v = get(i, what);
    return v ? m.truth(*v) : otherwise;
}
Did Call::raise(const char* cls, const std::string& text) {
    m.thrown_ = m.exception(cls, text);
    return Did::Raise;
}

// Calls what is under its arguments on the stack ('drop' things below them go too).
Machine::Went Machine::call(Fiber& f, const Value& callee, const Value* self, int argc, const std::vector<int>* names, int drop) {
    const int      named  = names ? static_cast<int>(names->size()) : 0;
    const NativeFn direct = callee.is(Sort::Gadget) ? gadgetCall(*static_cast<Gadget*>(callee.o)) : nullptr;
    if (callee.is(Sort::Native) || direct) {
        std::vector<Value>& s = f.stack;
        const Value held = callee;
        Value*      with = s.data() + s.size() - argc - named;
        if (argc == 2 && !direct && std::strcmp(static_cast<Native*>(held.o)->name, "iter") == 0) {  // iter(function, end)
            const Value lazy = globals[static_cast<size_t>(name("_lazy:_calls"))];
            if (lazy.is(Sort::Func)) return enter(f, lazy, nullptr, argc, names, drop, false);
        }
        for (int i = 0; i < argc && !direct; ++i) {  // a generator for a function that needs all it gives
            if (!with[i].is(Sort::Gen)) continue;
            const std::string what = static_cast<Native*>(held.o)->name;
            if (what == "enumerate" || what == "zip" || what == "map" || what == "filter") {
                const Value lazy = globals[static_cast<size_t>(name("_lazy:" + what))];
                if (lazy.is(Sort::Func)) return enter(f, lazy, nullptr, argc, names, drop, false);
            }
            if (gathers(what) && !self) return gather(f, static_cast<size_t>(with + i - s.data()));
        }
        const Sort  of   = direct ? Sort::Native : static_cast<Native*>(held.o)->of;
        const bool  mine = of != Sort::Native && !self;
        if (mine && (argc == 0 || !with->is(of))) {
            const std::string what = argc == 0 ? "this method needs an argument" : std::string("this method does not apply to a '") + typeName(*with) + "' object";
            s.resize(s.size() - static_cast<size_t>(argc + named + drop));
            return fail(f, "TypeError", what);
        }
        Call c{*this, f, with + mine, argc - mine, names, direct ? held : mine ? *with : self ? *self : Value(), Value()};
        const Did   d    = direct ? direct(c) : static_cast<Native*>(held.o)->fn(c);
        if (d == Did::Again) return Went::Stop;
        s.resize(s.size() - static_cast<size_t>(argc + named + drop));
        if (d == Did::Run) return runs(f);
        if (d == Did::Raise) {
            Value e = std::move(thrown_);
            if (raise(f, e)) return Went::On;
            thrown_ = e;
            return Went::Lost;
        }
        keep(c.out);
        s.push_back(std::move(c.out));
        return Went::On;
    }
    if (callee.is(Sort::Func)) return enter(f, callee, self, argc, names, drop, false);
    if (callee.is(Sort::Bound)) {
        const Value held = callee, me = static_cast<Bound*>(held.o)->self, fn = static_cast<Bound*>(held.o)->fn;
        return call(f, fn, &me, argc, names, drop);
    }
    if (callee.is(Sort::Class)) {
        Instance*   x    = make<Instance>();
        const Value held = Value::of(static_cast<Object*>(x)), cls = callee;
        x->cls           = cls;
        const int   init = name("__init__");
        // An exception keeps what it was given, whatever its __init__ does with it.
        std::vector<Value>& s = f.stack;
        Value               base;
        builtin(*this, name("BaseException"), base);
        const bool keeps = subclass(x->cls, base);
        if (keeps) x->attrs.emplace_back(name("args"), list(std::vector<Value>(s.end() - argc - named, s.end() - named), Sort::Tuple));
        const int finds = name("__call_class__");  // (of an Enum: Colour(1) looks for one of its members)
        for (const Value* c = &x->cls; c->is(Sort::Class); c = &static_cast<Class*>(c->o)->base)
            for (const auto& [k, v] : static_cast<Class*>(c->o)->attrs)
                if ((k == init || k == finds) && v.is(Sort::Func)) {
                    const Value fn = v;
                    return enter(f, fn, k == init ? &held : &cls, argc, names, drop, k == init);
                }
        if (!keeps && argc + named > 0) return s.resize(s.size() - static_cast<size_t>(argc + named + drop)), fail(f, "TypeError", static_cast<Class*>(cls.o)->name + "() takes no arguments");
        s.resize(s.size() - static_cast<size_t>(argc + named + drop));
        s.push_back(held);
        return Went::On;
    }
    if (const Value* fn = own(callee, "__call__")) {
        const Value held = callee, to = *fn;
        return enter(f, to, &held, argc, names, drop, false);
    }
    const std::string what = typeName(callee);
    f.stack.resize(f.stack.size() - static_cast<size_t>(argc + named + drop));
    return fail(f, "TypeError", language == Language::Arduino ? kNowhere : "'" + what + "' object is not callable");
}

// A function of the program: its arguments become its first locals.
Machine::Went Machine::enter(Fiber& f, const Value& fn, const Value* self, int argc, const std::vector<int>* names, int drop, bool makes) {
    std::vector<Value>& s    = f.stack;
    const Value         held = fn;
    const Func&         g    = *static_cast<Func*>(held.o);
    const Code&         code = program.code[static_cast<size_t>(g.code)];
    const int           named = names ? static_cast<int>(names->size()) : 0;
    std::vector<Value>  args;
    args.reserve(static_cast<size_t>(code.locals));
    if (self) args.push_back(*self);
    for (size_t i = s.size() - static_cast<size_t>(argc + named); i < s.size() - static_cast<size_t>(named); ++i) args.push_back(std::move(s[i]));
    std::vector<Value> byName(std::make_move_iterator(s.end() - named), std::make_move_iterator(s.end()));
    s.resize(s.size() - static_cast<size_t>(argc + named + drop));
    const int   given = static_cast<int>(args.size()), takes = code.params;
    std::string wrong;
    Value       rest;
    if (given > takes) {
        if (code.rest) rest = list(std::vector<Value>(args.begin() + takes, args.end()), Sort::Tuple), args.resize(static_cast<size_t>(takes));
        else {
            const int least = takes - static_cast<int>(g.defaults.size()) + code.only;
            wrong = code.name + "() takes " + (least < takes ? "from " + std::to_string(least) + " to " : "") + std::to_string(takes) + " positional argument" + (takes == 1 ? "" : "s") + " but " +
                    std::to_string(given) + (given == 1 ? " was given" : " were given");
        }
    } else if (code.rest) {
        rest = list({}, Sort::Tuple);
    }
    if (wrong.empty()) {
        const int own = static_cast<int>(g.defaults.size()) - code.only, after = takes + (code.rest ? 1 : 0);  // (those that only have a name stand behind *args)
        args.resize(static_cast<size_t>(code.locals));
        Value more;
        if (code.more) more = Value::of(static_cast<Object*>(make<Dict>()));
        for (int k = 0; k < named && wrong.empty(); ++k) {
            int at = -1;
            for (int i = 0; i < takes + code.only; ++i)
                if (code.paramNames[static_cast<size_t>(i)] == (*names)[static_cast<size_t>(k)]) at = i < takes ? i : i - takes + after;
            if (at < 0 && code.more) store(*static_cast<Dict*>(more.o), str(names_[static_cast<size_t>((*names)[static_cast<size_t>(k)])]), byName[static_cast<size_t>(k)]);
            else if (at < 0) wrong = code.name + "() got an unexpected keyword argument '" + names_[static_cast<size_t>((*names)[static_cast<size_t>(k)])] + "'";
            else if (!args[static_cast<size_t>(at)].nothing()) wrong = code.name + "() got multiple values for argument '" + names_[static_cast<size_t>((*names)[static_cast<size_t>(k)])] + "'";
            else args[static_cast<size_t>(at)] = std::move(byName[static_cast<size_t>(k)]);
        }
        for (int i = 0; i < takes && wrong.empty(); ++i) {
            if (!args[static_cast<size_t>(i)].nothing()) continue;
            const int d = i - (takes - own);
            if (d >= 0) args[static_cast<size_t>(i)] = g.defaults[static_cast<size_t>(d)];
            else wrong = code.name + "() missing 1 required positional argument: '" + names_[static_cast<size_t>(code.paramNames[static_cast<size_t>(i)])] + "'";
        }
        for (int i = 0; i < code.only && wrong.empty(); ++i) {
            Value& a = args[static_cast<size_t>(after + i)];
            if (a.nothing()) a = g.defaults[static_cast<size_t>(own + i)];
            if (a.nothing()) wrong = code.name + "() missing 1 required keyword-only argument: '" + names_[static_cast<size_t>(code.paramNames[static_cast<size_t>(takes + i)])] + "'";
        }
        if (code.rest) args[static_cast<size_t>(takes)] = rest;
        if (code.more) args[static_cast<size_t>(after + code.only)] = more;
    }
    if (!wrong.empty()) return fail(f, "TypeError", wrong);
    if (f.frames.size() >= 300) return fail(f, "RecursionError", "a function calls itself too deeply");
    for (int b : code.boxed) {
        Cell* c = make<Cell>();
        c->v    = std::move(args[static_cast<size_t>(b)]);
        args[static_cast<size_t>(b)] = Value::of(static_cast<Object*>(c));
    }
    for (size_t i = 0; i < g.cells.size(); ++i) args[static_cast<size_t>(code.firstFree) + i] = g.cells[i];
    if (code.gives) {  // it does not run yet
        Gen* const  made = make<Gen>();
        const Value it   = Value::of(static_cast<Object*>(made));
        made->frame.code = g.code, made->frame.fn = held, made->async = code.gives == 2;
        made->kept       = std::move(args);
        return s.push_back(it), Went::On;
    }
    Frame fr;
    fr.code = g.code, fr.base = static_cast<int>(s.size()), fr.fn = held, fr.makes = makes;
    if (makes) {  // __init__ gives nothing; the new object is what the call gives
        s.push_back(*self);
        ++fr.base;
    }
    for (Value& v : args) s.push_back(std::move(v));
    f.frames.push_back(std::move(fr));
    return Went::On;
}

// Runs a function of the program at once, up to its end.
Value Machine::toldOf(const Value& cls) {
    const int k = name("__init_subclass__");
    for (const Value* c = &static_cast<Class*>(cls.o)->base; c->is(Sort::Class); c = &static_cast<Class*>(c->o)->base)
        for (const auto& a : static_cast<Class*>(c->o)->attrs)
            if (a.first == k) return a.second.is(Sort::Special) ? static_cast<Special*>(a.second.o)->get : a.second;
    return Value();
}
bool Machine::callNow(Fiber& f, const Value& fn, std::vector<Value> args, Value& result) {
    if (within_ >= kMostWithin) return blame("RecursionError", "a function calls itself too deeply");
    const size_t floor = f.frames.size(), height = f.stack.size();
    struct Apart {  // the handlers around the call must not catch what happens in it: the caller hands it on
        Machine&             m;
        Fiber&               f;
        std::vector<Handler> around;
        size_t               floor;
        Apart(Machine& a, Fiber& b) : m(a), f(b), floor(a.floor_) { ++m.within_, around.swap(f.handlers), m.floor_ = f.frames.size(); }
        ~Apart() { --m.within_, around.swap(f.handlers), m.floor_ = floor; }
    } apart(*this, f);
    for (Value& v : args) f.stack.push_back(std::move(v));
    const Value held = fn;
    if (since_ < 0.0) since_ = f.clock;
    const double before = f.clock;
    Went         w      = call(f, held, nullptr, static_cast<int>(args.size()), nullptr, 0);
    if (w == Went::On && f.frames.size() > floor) w = go(f, since_ + 1.0, floor);  // (a second for all that one instruction calls)
    ++worked_;                                                                     // (so that takeTime() sees the end of the instruction)
    if (w == Went::On && f.frames.size() == floor) {
        result = std::move(f.stack.back());
        f.stack.resize(height);
        return true;
    }
    shrink(f, floor);
    f.stack.resize(height);
    if (w == Went::Lost) return false;
    if (w == Went::Stop) f.clock = before, f.stage = 0, f.parked = -1.0;
    return blame("RuntimeError", w == Went::Stop ? "a function that is called from here cannot wait or change a pin" : "a function that is called from here takes too long");
}
// Whether there is something of the program's own in it that may have words for itself.
bool Machine::ownWords(const Value& v, int depth) const {
    toil(sizeof(Value));
    if (v.is(Sort::Instance)) return true;
    if (depth > 60) return false;
    if (v.is(Sort::List) || v.is(Sort::Tuple)) return std::any_of(static_cast<List*>(v.o)->v.begin(), static_cast<List*>(v.o)->v.end(), [&](const Value& x) { return ownWords(x, depth + 1); });
    if (v.is(Sort::Dict) || v.is(Sort::Set)) return std::any_of(static_cast<Dict*>(v.o)->v.begin(), static_cast<Dict*>(v.o)->v.end(), [&](const auto& x) { return ownWords(x.first, depth + 1) || ownWords(x.second, depth + 1); });
    return false;
}
bool Machine::words(Fiber& f, Value v, std::string& text, bool quoted) {
    if (!v.is(Sort::Instance) && ownWords(v)) {  // [thing, thing]: every one by its own words
        if (Around::holds(around_, v.o)) return text = again(v), true;
        const Around in(around_, v.o);
        const bool   table = v.is(Sort::Dict) || v.is(Sort::Set), keys = v.is(Sort::Set);
        const auto   size  = [&] { return table ? static_cast<Dict*>(v.o)->v.size() : static_cast<List*>(v.o)->v.size(); };
        std::string  s = opening(v), one;
        for (size_t i = 0; i < size(); ++i) {
            if (s.size() > kLongestText) return blame("MemoryError", "the text gets too long");
            if (i > 0) s += ", ";
            if (table) {
                if (!words(f, static_cast<Dict*>(v.o)->v[i].first, one, true)) return false;
                s += one;
                if (keys) continue;
                s += ": ";
                if (i >= size()) break;  // (the program's own function may have changed it)
            }
            if (!words(f, table ? static_cast<Dict*>(v.o)->v[i].second : static_cast<List*>(v.o)->v[i], one, true)) return false;
            s += one;
        }
        return text = s + closing(v), true;
    }
    if (v.is(Sort::Instance)) {
        for (const char* how : {"__str__", "__repr__"}) {
            if (quoted && how[2] == 's') continue;
            for (const Value* c = &static_cast<Instance*>(v.o)->cls; c->is(Sort::Class); c = &static_cast<Class*>(c->o)->base) {
                for (const auto& [k, fn] : static_cast<Class*>(c->o)->attrs) {
                    if (names_[static_cast<size_t>(k)] != how || !fn.is(Sort::Func)) continue;
                    Value said;
                    if (!callNow(f, Value(fn), {v}, said)) return false;
                    if (!said.is(Sort::Str)) return blame("TypeError", std::string(how) + " returned non-string (type " + typeName(said) + ")");
                    text = textOf(said);
                    return true;
                }
            }
        }
        if (const Value a = given(v); !a.nothing() && ownWords(a)) {  // an exception with such a thing in it
            if (Around::holds(around_, v.o)) return text = again(v), true;
            const Around in(around_, v.o);
            const Value  one = static_cast<List*>(a.o)->v.size() == 1 ? static_cast<List*>(a.o)->v[0] : Value();
            if (!quoted) return words(f, one.nothing() ? a : one, text, one.nothing() || std::strcmp(typeName(v), "KeyError") == 0);
            if (!words(f, one.nothing() ? a : one, text, true)) return false;
            return text = typeName(v) + (one.nothing() ? text : "(" + text + ")"), true;
        }
    }
    text = quoted ? repr(v) : show(v);
    return true;
}
int Machine::takes(const Value& fn) const {
    const bool   method = fn.is(Sort::Bound);
    const Value& g      = method ? static_cast<Bound*>(fn.o)->fn : fn;
    if (method && static_cast<Bound*>(fn.o)->self.is(Sort::Gadget))
        if (const Gadget& o = *static_cast<Gadget*>(static_cast<Bound*>(fn.o)->self.o); o.thing == Thing::Outer) return o.pins[0];
    if (!g.is(Sort::Func)) return -1;
    const Func& x = *static_cast<Func*>(g.o);
    const Code& c = program.code[static_cast<size_t>(x.code)];
    return c.params - (static_cast<int>(x.defaults.size()) - c.only) - (method ? 1 : 0);
}

// ---- C++'s numbers ------------------------------------------------------------------------------------------------------------------------
static long long wrap(long long v, int type) {
    switch (type) {
        case cBool: return v != 0;
        case cSChar: case cI8: return static_cast<std::int8_t>(v);
        case cUChar: case cU8: return static_cast<std::uint8_t>(v);
        case cI16: return static_cast<std::int16_t>(v);
        case cU16: return static_cast<std::uint16_t>(v);
        case cI32: return static_cast<std::int32_t>(v);
        case cU32: return static_cast<std::uint32_t>(v);
        default: return v;
    }
}
Value castTo(const Value& v, int type, bool from64) {
    if (type == cF32 || type == cF64) {
        const double x = v.t == Value::tFloat ? v.f : from64 ? static_cast<double>(static_cast<unsigned long long>(v.i)) : static_cast<double>(v.i);
        return Value::of(type == cF32 ? static_cast<double>(static_cast<float>(x)) : x);
    }
    if (v.t == Value::tFloat) {
        if (type == cBool) return Value::of(v.f != 0.0 ? 1 : 0);
        // (What is too large ends at the edge, as the chips have it; the standard leaves it open.)
        const bool   wide = type == cI64 || type == cU64;
        const double x    = std::isnan(v.f) ? 0.0 : std::clamp(v.f, wide ? -9.2e18 : -2147483648.0, type == cU64 ? 1.8446744073709549e19 : wide ? 9.2e18 : type == cU32 ? 4294967295.0 : 2147483647.0);
        return Value::of(x > 9.2e18 ? static_cast<long long>(static_cast<unsigned long long>(x)) : wrap(static_cast<long long>(x), type));
    }
    return Value::of(wrap(v.i, type));
}
Value seenAs(const Value& v, int type) {
    const bool broken = type == cF32 || type == cF64;
    if (broken == (v.t == Value::tFloat)) return broken ? v : castTo(v, type);
    double    d = v.real();
    float     f = static_cast<float>(d);
    long long i = v.i;
    auto      k = static_cast<unsigned>(i);
    if (type == cF64) return std::memcpy(&d, &i, 8), Value::of(d);
    if (type == cF32) return std::memcpy(&f, &k, 4), Value::of(static_cast<double>(f));
    if (type == cI64 || type == cU64) return std::memcpy(&i, &d, 8), Value::of(i);
    return std::memcpy(&k, &f, 4), castTo(Value::of(static_cast<long long>(k)), type);
}
bool arithmetic(int op, int type, Value& a, const Value& b) {
    if (type == cF32 || type == cF64) {
        const double x = a.f, y = b.f, r = op == kAdd ? x + y : op == kSub ? x - y : op == kMul ? x * y : x / y;
        a.f = type == cF32 ? static_cast<double>(static_cast<float>(r)) : r;
        return true;
    }
    const long long x = a.i, y = b.i;
    const auto      ux = static_cast<unsigned long long>(x), uy = static_cast<unsigned long long>(y);
    long long       r = 0;
    if ((op == kDiv || op == kMod) && y == 0) return false;
    switch (op) {
        case kAdd: r = static_cast<long long>(ux + uy); break;
        case kSub: r = static_cast<long long>(ux - uy); break;
        case kMul: r = static_cast<long long>(ux * uy); break;
        case kDiv: r = type == cU64 ? static_cast<long long>(ux / uy) : y == -1 ? static_cast<long long>(0ull - ux) : x / y; break;
        case kMod: r = type == cU64 ? static_cast<long long>(ux % uy) : y == -1 ? 0 : x % y; break;
        case kAnd: r = x & y; break;
        case kOr: r = x | y; break;
        case kXor: r = x ^ y; break;
        case kShl: r = y < 0 || y > 63 ? 0 : static_cast<long long>(ux << y); break;
        case kShr: r = y < 0 || y > 63 ? 0 : type == cU64 ? static_cast<long long>(ux >> y) : x >> y; break;
        default: break;
    }
    a.i = wrap(r, type);
    return true;
}

// ---- The instructions ------------------------------------------------------------------------------------------------------------------------
Machine::Went Machine::go(Fiber& f, double until, size_t floor) {
    for (;;) {
        Trouble t{nullptr, ""};
        try {
            return steps(f, until, floor);
        } catch (const Trouble& what) {
            t = what;
        } catch (const Raised&) {
            Value e = std::move(thrown_);
            takeTime(f);
            if (!raise(f, e)) return thrown_ = e, Went::Lost;
            if (act_ < kForever) return Went::Stop;
            continue;
        } catch (const std::bad_alloc&) {
            t = {"MemoryError", "there is no memory left"};
        } catch (const std::length_error&) {
            t = {"MemoryError", "this gets too long"};
        }
        takeTime(f);
        if (fail(f, t.cls, t.text) == Went::Lost) return Went::Lost;
        if (act_ < kForever) return Went::Stop;
    }
}
Machine::Went Machine::steps(Fiber& f, double until, size_t floor) {
    std::vector<Value>& s = f.stack;
    now_ = &f;
    // Calls a method of the program's own: its arguments are on the stack, and so many things below them go too.
    auto method = [&](const Value& of, const Value& fn, int args, int drop, bool silent = false) {
        const Value self = of, held = fn;
        const size_t was = f.frames.size();
        const Went   w   = enter(f, held, &self, args, nullptr, drop, false);
        if (w == Went::On && silent && f.frames.size() > was) f.frames.back().makes = true;
        else if (w == Went::On && silent && s.back().is(Sort::Gen)) s.pop_back();
        return w;
    };
    while (f.clock < until && f.frames.size() > floor) {
        Frame*       fr   = &f.frames.back();
        const Code*  code = &program.code[static_cast<size_t>(fr->code)];
        const Ins&   in   = code->ins[static_cast<size_t>(fr->pc)];
        const int    here = fr->pc++;
        if (code->lines[static_cast<size_t>(here)] > 0) f.line = code->lines[static_cast<size_t>(here)];  // (a library's have none: the line that uses it counts)
        if (f.main) lineNow = f.line;
        f.clock += pace.instruction;
        Went went = Went::On;
        auto thrown = [&] {  // thrown_ is on its way
            Value e = std::move(thrown_);
            if (raise(f, e)) return Went::On;
            thrown_ = e;
            return Went::Lost;
        };
        switch (in.op) {
            case oConst: s.push_back(program.consts[static_cast<size_t>(in.a)]); break;
            case oLocal: {
                const Value& v = s[static_cast<size_t>(fr->base + in.a)];
                if (v.nothing() && in.b) s.push_back(Value::of(0));  // (C++: it is only lent to a function, which will give it one)
                else if (v.nothing()) went = fail(f, "UnboundLocalError", "a local variable is used before it is given a value");
                else s.push_back(Value(v));
                break;
            }
            case oSetLocal: s[static_cast<size_t>(fr->base + in.a)] = std::move(s.back()), s.pop_back(); break;
            case oGlobal: {
                Value v = globals[static_cast<size_t>(in.a)];
                if (v.nothing() && !builtin(*this, in.a, v)) {
                    static const std::set<std::string> kMissing = {"aiter", "anext", "breakpoint", "compile", "complex", "frozenset", "help",
                                                                   "locals", "__import__"};
                    const std::string what = names_[static_cast<size_t>(in.a)].substr(names_[static_cast<size_t>(in.a)].rfind(':') + 1);
                    went = fail(f, "NameError", "name '" + what + "' is not defined" + (language != Language::Arduino && kMissing.count(what) ? " on this simulated computer" : ""));
                } else s.push_back(std::move(v));
                break;
            }
            case oSetGlobal: globals[static_cast<size_t>(in.a)] = std::move(s.back()), s.pop_back(); break;
            case oDelGlobal: {  // (b: 1 a local variable, 2 one that inner functions share)
                Value& v = in.b == 0 ? globals[static_cast<size_t>(in.a)] : in.b == 1 ? s[static_cast<size_t>(fr->base + in.a)] : static_cast<Cell*>(s[static_cast<size_t>(fr->base + in.a)].o)->v;
                if (v.nothing()) went = fail(f, in.b ? "UnboundLocalError" : "NameError", in.b ? "a local variable is deleted before it is given a value" : "name '" + names_[static_cast<size_t>(in.a)].substr(names_[static_cast<size_t>(in.a)].rfind(':') + 1) + "' is not defined");
                else v = Value();
                break;
            }
            case oCell: {
                const Value& v = static_cast<Cell*>(s[static_cast<size_t>(fr->base + in.a)].o)->v;
                if (v.nothing()) went = fail(f, "NameError", "a variable is used before it is given a value");
                else s.push_back(Value(v));
                break;
            }
            case oSetCell: static_cast<Cell*>(s[static_cast<size_t>(fr->base + in.a)].o)->v = std::move(s.back()), s.pop_back(); break;
            case oPop: s.pop_back(); break;
            case oDup: s.push_back(Value(s.back())); break;
            case oDup2: s.push_back(Value(s[s.size() - 2])), s.push_back(Value(s[s.size() - 2])); break;
            case oSwap: std::swap(s[s.size() - 1], s[s.size() - 2]); break;
            case oRot3: std::rotate(s.end() - 3, s.end() - 1, s.end()); break;  // the top goes under the two below it
            case oAttr: {
                Value     v;
                if (const Special* p = special(s.back(), in.a); p && p->kind == Special::Property) {
                    const Value of = s.back();
                    went = method(of, p->get, 0, 1);
                    break;
                }
                const Did d = attributeOf(f, s.back(), in.a, v);
                if (d == Did::Again) went = Went::Stop;
                else if (d == Did::Done) keep(v), s.back() = std::move(v);
                else if (in.b) went = fail(f, "ImportError", "cannot import name '" + names_[static_cast<size_t>(in.a)] + "'");  // from x import y
                else went = thrown();
                break;
            }
            case oSuper: {  // class, self
                const Value self = s.back(), cls = s[s.size() - 2], base = static_cast<Class*>(cls.o)->base;
                s.pop_back();
                Value v;
                // (A class without a base has at least the __init__ and the __setattr__ that everything has.)
                const std::string& what = names_[static_cast<size_t>(in.a)];
                if (!base.is(Sort::Class) && (what == "__init__" || what == "__setattr__")) {
                    v = Value::of(static_cast<Object*>(what == "__init__" ? make<Native>(initialised, "__init__") : make<Native>(plainlySet, "__setattr__")));
                } else if (!attribute(base, in.a, v)) {
                    went = thrown();
                    break;
                }
                if (v.is(Sort::Func) || v.is(Sort::Native)) {
                    Bound* b = make<Bound>();
                    b->self = self, b->fn = v;
                    v = Value::of(static_cast<Object*>(b));
                }
                s.back() = std::move(v);
                break;
            }
            case oSetAttr: {  // value, object
                Did        did;
                if (const Special* p = special(s.back(), in.a); p && p->kind == Special::Property) {
                    const Value of = s.back(), set = p->set;
                    s.pop_back();
                    if (set.is(Sort::Func)) went = method(of, set, 1, 0, true);
                    else s.pop_back(), went = fail(f, "AttributeError", "property '" + names_[static_cast<size_t>(in.a)] + "' of '" + typeName(of) + "' object has no setter");
                    break;
                }
                if (sets && s.back().is(Sort::Instance))
                    if (const Value* fn = own(s.back(), "__setattr__")) {
                        const Value of = s.back(), to = s[s.size() - 2];
                        s.resize(s.size() - 2);
                        s.push_back(str(names_[static_cast<size_t>(in.a)])), s.push_back(to);
                        went = method(of, *fn, 2, 0, true);
                        break;
                    }
                const bool ok = setAttribute(f, s.back(), in.a, s[s.size() - 2], did);
                if (!ok) went = thrown();
                else if (did == Did::Again) went = Went::Stop;
                else s.resize(s.size() - 2);
                break;
            }
            case oItem: {
                Value v;
                if (const Value* fn = own(s[s.size() - 2], "__getitem__")) {
                    went = method(s[s.size() - 2], *fn, 1, 1);
                    break;
                }
                if (!item(s[s.size() - 2], s.back(), v)) went = thrown();
                else s.pop_back(), s.back() = std::move(v);
                break;
            }
            case oSetItem:  // value, object, index
                if (const Value* fn = own(s[s.size() - 2], "__setitem__")) {
                    const Value of = s[s.size() - 2], to = *fn;
                    std::swap(s[s.size() - 3], s[s.size() - 1]);  // index, object, value
                    s[s.size() - 2] = std::move(s.back()), s.pop_back();
                    went = method(of, to, 2, 0, true);
                } else if (!setItem(s[s.size() - 2], s.back(), s[s.size() - 3])) went = thrown();
                else s.resize(s.size() - 3);
                break;
            case oDelItem: {
                const Value at = s.back(), of = s[s.size() - 2];
                if (const Value* fn = own(of, "__delitem__")) {
                    went = method(of, *fn, 1, 1, true);
                    break;
                }
                s.resize(s.size() - 2);
                if (of.is(Sort::Dict)) {
                    Dict&     d = *static_cast<Dict*>(of.o);
                    const int i = find(d, at);
                    if (i < 0) blame("KeyError", at), went = thrown();
                    else remove(d, i);
                } else if (of.is(Sort::List) && at.whole()) {
                    auto&     v = static_cast<List*>(of.o)->v;
                    long long i = at.i;
                    if (!place(i, v.size())) went = fail(f, "IndexError", "list assignment index out of range");
                    else toil(4 * v.size()), v.erase(v.begin() + static_cast<std::ptrdiff_t>(i));
                } else if (of.is(Sort::Bytes) && rawOf(of).kind == Bytes::Array && at.whole()) {
                    long long i = at.i;
                    if (!place(i, rawOf(of).size())) went = fail(f, "IndexError", "bytearray index out of range");
                    else toil(rawOf(of).size()), rawOf(of).all->erase(static_cast<size_t>(i), 1);
                } else {
                    went = fail(f, "TypeError", std::string("'") + typeName(of) + "' object does not support item deletion");
                }
                break;
            }
            case oSlice: {
                Value v;
                if (const Value* fn = own(s[s.size() - 4], "__getitem__")) {
                    v = list({s[s.size() - 3], s[s.size() - 2], s.back()}, Sort::Tuple);
                    static_cast<List*>(v.o)->slice = true;
                    s.resize(s.size() - 2), s.back() = std::move(v);
                    went = method(s[s.size() - 2], *fn, 1, 1);
                    break;
                }
                if (!slice(s[s.size() - 4], s[s.size() - 3], s[s.size() - 2], s.back(), v)) went = thrown();
                else s.resize(s.size() - 3), s.back() = std::move(v);
                break;
            }
            case oSetSlice:  // value, object, from, to, step
                if (const Value* fn = own(s[s.size() - 4], "__setitem__")) {
                    const Value of = s[s.size() - 4], to = *fn;
                    Value       at = list({s[s.size() - 3], s[s.size() - 2], s.back()}, Sort::Tuple);
                    static_cast<List*>(at.o)->slice = true;
                    s[s.size() - 4] = std::move(s[s.size() - 5]), s[s.size() - 5] = std::move(at);  // slice, value
                    s.resize(s.size() - 3);
                    went = method(of, to, 2, 0, true);
                    break;
                }
                if (!setSlice(s[s.size() - 4], s[s.size() - 3], s[s.size() - 2], s.back(), s[s.size() - 5])) went = thrown();
                else s.resize(s.size() - 5);
                break;
            case oBinary: {
                Value v;
                const Value &a = s[s.size() - 2], &b = s.back();
                if (b.is(Sort::Gen) && in.n && in.x == kAdd && a.is(Sort::List)) {
                    went = gather(f, s.size() - 1);
                    break;
                }
                if (a.is(Sort::Instance) || b.is(Sort::Instance)) {
                    static const char* const kNames[] = {"add__", "sub__", "mul__", "truediv__", "floordiv__", "mod__", "pow__", "and__", "or__", "xor__", "lshift__", "rshift__"};
                    const std::string        n        = in.x == kAt ? "matmul__" : kNames[in.x];
                    const Value*             fn       = in.n ? own(a, ("__i" + n).c_str()) : nullptr;
                    if (!fn) fn = own(a, ("__" + n).c_str());
                    if (fn) {
                        went = method(a, *fn, 1, 1);
                        break;
                    }
                    if ((fn = own(b, ("__r" + n).c_str())) != nullptr) {
                        const Value to = *fn;
                        std::swap(s[s.size() - 2], s[s.size() - 1]);
                        went = method(s[s.size() - 2], to, 1, 1);
                        break;
                    }
                }
                if (in.n && a.is(Sort::Array) && in.x != kAt && (b.number() || b.is(Sort::Array) || b.is(Sort::List) || b.is(Sort::Tuple))) {  // an array is changed itself
                    const Value of = a, with = b;
                    joinArrays(*this, in.x, of, with, &of);
                    s.pop_back();
                    break;
                }
                // A list grows in place with +=.
                if (in.n && in.x == kAdd && a.is(Sort::List)) {
                    std::vector<Value> more;
                    if (!iterate(b, more)) {
                        went = thrown();
                        break;
                    }
                    auto& l = static_cast<List*>(a.o)->v;
                    grow(*static_cast<List*>(a.o), more.size());
                    l.insert(l.end(), more.begin(), more.end());
                    s.pop_back();
                    break;
                }
                if (in.n && in.x == kAdd && a.is(Sort::Bytes) && b.is(Sort::Bytes) && rawOf(a).kind == Bytes::Array) {
                    if (rawOf(a).size() + rawOf(b).size() > kLongestData) {
                        went = fail(f, "MemoryError", "these are too many bytes");
                        break;
                    }
                    hold(rawOf(b).size());
                    rawOf(a).all->append(rawOf(b).text());
                    s.pop_back();
                    break;
                }
                if (in.n && in.x == kOr && (a.is(Sort::Set) || a.is(Sort::Dict)) && b.t == Value::tObject && b.o->sort == a.o->sort) {
                    const auto more = static_cast<Dict*>(b.o)->v;
                    for (const auto& [k, x] : more) toil(sizeof(Value)), store(*static_cast<Dict*>(a.o), k, x);
                    s.pop_back();
                    break;
                }
                if (in.x == kMod && isText(a)) {  // "%s" % x: x may have words of its own for itself
                    const Value how = a, with = b;
                    if (!percent(&f, textOf(how), with, v)) went = thrown();
                    else s.pop_back(), s.back() = std::move(v);
                    break;
                }
                if (!binary(in.x, a, b, v)) went = thrown();
                else s.pop_back(), s.back() = std::move(v);
                break;
            }
            case oCompare: {
                Value r;
                if (!compared(in.x, s[s.size() - 2], s.back(), r)) went = thrown();
                else s.pop_back(), s.back() = std::move(r);
                break;
            }
            case oIn: case oNotIn: {
                bool r = false;
                if (s.back().is(Sort::Gen)) {
                    went = gather(f, s.size() - 1);
                    break;
                }
                if (!contains(s.back(), s[s.size() - 2], r)) went = thrown();
                else s.pop_back(), s.back() = Value::of(r == (in.op == oIn));
                break;
            }
            case oIs: case oIsNot: {
                const Value &a = s[s.size() - 2], &b = s.back();
                // (Of a function that is built in, and of a module, there can be several objects here.)
                const bool   same = a.t == b.t && (a.t == Value::tNone || (a.t == Value::tObject && !a.is(Sort::Native) && !a.is(Sort::Module) ? a.o == b.o : equal(a, b)));
                s.pop_back(), s.back() = Value::of(same == (in.op == oIs));
                break;
            }
            case oNot: s.back() = Value::of(!truth(s.back())); break;
            case oNegate: case oPlus: {
                Value& v = s.back();
                if (const Value* fn = own(v, in.op == oNegate ? "__neg__" : "__pos__")) {
                    went = method(v, *fn, 0, 1);
                    break;
                }
                if (ofArrays(v)) v = turned(*this, in.op == oNegate ? kSub : kAdd, Value(v));
                else if (!v.number()) went = fail(f, "TypeError", std::string("bad operand type for unary -: '") + typeName(v) + "'");
                else if (v.t == Value::tFloat) v = Value::of(in.op == oNegate ? -v.f : v.f);
                else v = Value::of(in.op == oNegate ? -v.i : v.i);
                break;
            }
            case oInvert:
                if (const Value* fn = own(s.back(), "__invert__")) {
                    went = method(s.back(), *fn, 0, 1);
                    break;
                }
                if (ofArrays(s.back())) s.back() = turned(*this, kXor, Value(s.back()));
                else if (!s.back().whole()) went = fail(f, "TypeError", std::string("bad operand type for unary ~: '") + typeName(s.back()) + "'");
                else s.back() = Value::of(~s.back().i);
                break;
            case oJump: fr->pc = in.a; break;
            case oIfFalse: if (!truth(s.back())) fr->pc = in.a; s.pop_back(); break;
            case oIfTrue: if (truth(s.back())) fr->pc = in.a; s.pop_back(); break;
            case oIfFalseKeep: if (!truth(s.back())) fr->pc = in.a; else s.pop_back(); break;
            case oIfTrueKeep: if (truth(s.back())) fr->pc = in.a; else s.pop_back(); break;
            case oIter: {
                Value it;
                if (s.back().is(Sort::Gen) && !static_cast<Gen*>(s.back().o)->async) break;  // (it is one)
                if (!iterator(s.back(), it)) went = thrown();
                else s.back() = std::move(it);
                break;
            }
            case oNext: {
                Value x;
                if (s.back().is(Sort::Gen) || (s.back().is(Sort::Iter) && static_cast<Iter*>(s.back().o)->over.is(Sort::Gen))) {
                    const Value g = s.back().is(Sort::Gen) ? s.back() : static_cast<Iter*>(s.back().o)->over;
                    went = resume(f, g, Value::none(), Gen::Loop, in.a, nullptr);
                    break;
                }
                if (next(*static_cast<Iter*>(s.back().o), x)) s.push_back(std::move(x));
                else s.pop_back(), fr->pc = in.a;
                break;
            }
            case oCall: {
                const std::vector<int>* names = in.b >= 0 ? &program.keywords[static_cast<size_t>(in.b)] : nullptr;
                const size_t            under = s.size() - static_cast<size_t>(in.a) - (names ? names->size() : 0) - 1;
                const Value             callee = s[under];
                went = call(f, callee, nullptr, in.a, names, 1);
                break;
            }
            case oCallAttr: {
                const std::vector<int>* names = in.n ? &program.keywords[in.n - 1u] : nullptr;
                const size_t            under = s.size() - static_cast<size_t>(in.a) - (names ? names->size() : 0) - 1;
                const Value             of    = s[under];
                Value                   callee;
                NativeFn                fn = nullptr;
                if (of.t == Value::tObject && of.o->sort != Sort::Instance && of.o->sort != Sort::Module && of.o->sort != Sort::Class) fn = methodOf(of, names_[static_cast<size_t>(in.b)]);
                else if (of.t > Value::tObject) fn = arrayMethod(names_[static_cast<size_t>(in.b)]);
                if (fn) {
                    int gen = 0;  // (one that is given to a method that needs all of it)
                    while (gen < in.a && !s[under + 1 + static_cast<size_t>(gen)].is(Sort::Gen)) ++gen;
                    if (gen < in.a && gathers(names_[static_cast<size_t>(in.b)])) {
                        went = gather(f, under + 1 + static_cast<size_t>(gen));
                        break;
                    }
                    Call c{*this, f, s.data() + under + 1, in.a, names, of, Value()};
                    const Did d = fn(c);
                    if (d == Did::Again) went = Went::Stop;
                    else {
                        s.resize(under);
                        if (d == Did::Raise) went = thrown();
                        else if (d == Did::Run) went = runs(f);
                        else keep(c.out), s.push_back(std::move(c.out));
                    }
                } else {
                    const Did d = attributeOf(f, of, in.b, callee);
                    if (d == Did::Again) went = Went::Stop;
                    else if (d == Did::Done) went = call(f, callee, nullptr, in.a, names, 1);
                    else s.resize(under), went = thrown();
                }
                break;
            }
            case oCallList: {  // what is called, a list of its arguments, those with a name, and dicts with more of these (a)
                std::vector<int>         names = in.b >= 0 ? program.keywords[static_cast<size_t>(in.b)] : std::vector<int>();
                const size_t             dicts = static_cast<size_t>(in.a), at = s.size() - dicts - names.size() - 1;
                const std::vector<Value> with(s.begin() + static_cast<std::ptrdiff_t>(at), s.end());
                const Value              callee = s[at - 1];
                const std::vector<Value> v      = static_cast<List*>(with[0].o)->v;
                std::vector<Value>       named(with.begin() + 1, with.end() - static_cast<std::ptrdiff_t>(dicts));
                bool                     fine = true;
                for (size_t k = with.size() - dicts; k < with.size() && fine; ++k) {
                    if (!with[k].is(Sort::Dict)) {
                        fine = false, went = fail(f, "TypeError", std::string("argument after ** must be a mapping, not ") + typeName(with[k]));
                        break;
                    }
                    for (const auto& [key, x] : static_cast<Dict*>(with[k].o)->v) {
                        const int id = isText(key) ? name(textOf(key)) : -1;
                        if (id < 0 || std::find(names.begin(), names.end(), id) != names.end()) {
                            fine = false, went = fail(f, "TypeError", id < 0 ? "keywords must be strings" : "got multiple values for keyword argument '" + textOf(key) + "'");
                            break;
                        }
                        names.push_back(id), named.push_back(x);
                    }
                }
                if (!fine) break;
                s.resize(at);
                s.insert(s.end(), v.begin(), v.end());
                s.insert(s.end(), named.begin(), named.end());
                went = call(f, callee, nullptr, static_cast<int>(v.size()), names.empty() ? nullptr : &names, 1);
                if (went == Went::Stop) s.resize(at), s.insert(s.end(), with.begin(), with.end());  // (once more, later)
                break;
            }
            case oReturn: {
                Value       v     = std::move(s.back());
                const bool  makes = fr->makes;
                const Value gen   = std::move(fr->gen);
                s.resize(static_cast<size_t>(fr->base));
                f.frames.pop_back();
                while (!f.handlers.empty() && f.handlers.back().frame >= static_cast<int>(f.frames.size())) f.handlers.pop_back();
                if (gen.is(Sort::Gen)) {
                    went = ends(f, *static_cast<Gen*>(gen.o), std::move(v));
                    break;
                }
                if (!makes) s.push_back(std::move(v));  // (the new object is on the stack already)
                break;
            }
            case oList: case oTuple: {
                std::vector<Value> v(std::make_move_iterator(s.end() - in.a), std::make_move_iterator(s.end()));
                s.resize(s.size() - static_cast<size_t>(in.a));
                s.push_back(list(std::move(v), in.op == oList ? Sort::List : Sort::Tuple));
                if (in.x) static_cast<List*>(s.back().o)->slice = true;  // from:to:step beside other indices
                break;
            }
            case oDict: {
                Dict*       d    = make<Dict>();
                const Value held = Value::of(static_cast<Object*>(d));
                for (size_t i = s.size() - 2u * static_cast<size_t>(in.a); i < s.size() && went == Went::On; i += 2)
                    if (!setItem(held, s[i], s[i + 1])) went = thrown();
                if (went != Went::On) break;
                s.resize(s.size() - 2u * static_cast<size_t>(in.a));
                s.push_back(held);
                break;
            }
            case oSet: {  // of the topmost values, or of the list there if a is below 0
                Dict*              d    = make<Dict>(Sort::Set);
                const Value        held = Value::of(static_cast<Object*>(d));
                std::vector<Value> v;
                if (in.a < 0) v = static_cast<List*>(s.back().o)->v;
                else v.assign(s.end() - in.a, s.end());
                for (const Value& x : v) toil(sizeof(Value)), store(*d, x, Value::none());
                s.resize(s.size() - (in.a < 0 ? 1u : static_cast<size_t>(in.a)));
                s.push_back(held);
                break;
            }
            case oMerge: {  // {**a, ...}: what is in the topmost dict goes into the one below it
                if (!s.back().is(Sort::Dict)) {
                    went = fail(f, "TypeError", std::string("'") + typeName(s.back()) + "' object is not a mapping");
                    break;
                }
                const Value from = s.back();
                s.pop_back();
                for (const auto& [k, x] : static_cast<Dict*>(from.o)->v) toil(sizeof(Value)), store(*static_cast<Dict*>(s.back().o), k, x);
                break;
            }
            case oUnpack: {
                std::vector<Value> v;
                if (s.back().is(Sort::Gen)) {
                    went = gather(f, s.size() - 1);
                    break;
                }
                if (!iterate(s.back(), v)) {
                    went = thrown();
                    break;
                }
                s.pop_back();
                if (in.b && static_cast<int>(v.size()) >= in.a - 1) {  // first, *rest = ...
                    const auto         from = v.begin() + (in.b - 1), to = from + (static_cast<std::ptrdiff_t>(v.size()) - (in.a - 1));
                    std::vector<Value> middle(from, to);
                    v.erase(from, to);
                    v.insert(v.begin() + (in.b - 1), list(std::move(middle)));
                } else if (in.b) {
                    went = fail(f, "ValueError", "not enough values to unpack (expected at least " + std::to_string(in.a - 1) + ", got " + std::to_string(v.size()) + ")");
                    break;
                }
                if (static_cast<int>(v.size()) != in.a) {
                    went = fail(f, "ValueError", static_cast<int>(v.size()) < in.a ? "not enough values to unpack (expected " + std::to_string(in.a) + ", got " + std::to_string(v.size()) + ")"
                                                                                  : "too many values to unpack (expected " + std::to_string(in.a) + ")");
                    break;
                }
                for (size_t i = v.size(); i-- > 0;) s.push_back(std::move(v[i]));  // the first one on top
                break;
            }
            case oAppend: {  // the list or dict that a comprehension fills stands a below the newest value
                const Value to = s[s.size() - 1 - static_cast<size_t>(in.a)];
                if (in.x == 1) {
                    if (!setItem(to, s[s.size() - 2], s.back())) went = thrown();
                    else s.resize(s.size() - 2);
                } else {
                    grow(*static_cast<List*>(to.o), 1);
                    static_cast<List*>(to.o)->v.push_back(std::move(s.back()));
                    s.pop_back();
                }
                break;
            }
            case oFormat: {  // value, specification; x: 1 !r, 2 !s
                Value       v = s[s.size() - 2];
                std::string text;
                if (in.x == 0 && textOf(s.back()).empty() && ofArrays(v)) {
                    format(v, "", text);  // (np.float32(0.1) with all of its figures)
                } else if (in.x > 0 || textOf(s.back()).empty()) {
                    if (!words(f, v, text, in.x == 1)) {
                        went = thrown();
                        break;
                    }
                    if (!textOf(s.back()).empty()) v = str(text);
                }
                if (!textOf(s.back()).empty() && !format(v, std::string(textOf(s.back())), text)) went = thrown();
                else s.pop_back(), s.back() = str(std::move(text));
                break;
            }
            case oJoin: {
                std::string text;
                for (size_t i = s.size() - static_cast<size_t>(in.a); i < s.size(); ++i) text += textOf(s[i]);
                s.resize(s.size() - static_cast<size_t>(in.a));
                s.push_back(str(std::move(text)));
                break;
            }
            case oFunc: {
                Func* g = make<Func>(in.a);
                g->defaults.assign(std::make_move_iterator(s.end() - in.b), std::make_move_iterator(s.end()));
                s.resize(s.size() - static_cast<size_t>(in.b));
                for (int cell : program.code[static_cast<size_t>(in.a)].free) g->cells.push_back(s[static_cast<size_t>(fr->base + cell)]);
                s.push_back(Value::of(static_cast<Object*>(g)));
                break;
            }
            case oClass: {  // its base is on the stack
                Class* c = make<Class>();
                const Value held = Value::of(static_cast<Object*>(c));
                c->name  = names_[static_cast<size_t>(in.a)];
                if (s.back().is(Sort::Class)) c->base = s.back();
                else if (!s.back().isNone()) {
                    went = fail(f, "TypeError", "a class can only be made from another class");
                    break;
                }
                s.back() = held;
                break;
            }
            case oTry: f.handlers.push_back({static_cast<int>(f.frames.size()) - 1, in.a, static_cast<int>(s.size())}); break;
            case oEndTry: f.handlers.pop_back(); break;
            case oRaise: {
                Value e = std::move(s.back());
                s.pop_back();
                if (e.is(Sort::Class)) {
                    Instance* x = make<Instance>();
                    const Value held = Value::of(static_cast<Object*>(x));
                    x->cls = e;
                    x->attrs.emplace_back(name("args"), list({}, Sort::Tuple));
                    e = held;
                }
                if (!e.is(Sort::Instance)) {
                    went = fail(f, "TypeError", "exceptions must derive from BaseException");
                    break;
                }
                thrown_ = e;
                went    = thrown();
                break;
            }
            case oMatch: {  // the exception, what is waited for → the exception, does it fit
                const Value of = s.back();
                s.pop_back();
                const Value& cls = static_cast<Instance*>(s.back().o)->cls;
                bool         fits = false;
                if (of.is(Sort::Tuple))
                    for (const Value& c : static_cast<List*>(of.o)->v) fits = fits || subclass(cls, c);
                else fits = subclass(cls, of);
                s.push_back(Value::of(fits));
                break;
            }
            case oImport: {
                Value v;
                if (const auto b = books.find(in.a); b != books.end() && !b->second.begun) {  // its text runs first, and then this once more
                    b->second.begun = true;
                    --fr->pc;
                    Frame n;
                    n.code = b->second.code, n.base = static_cast<int>(s.size()), n.makes = true;
                    f.frames.push_back(std::move(n));
                    break;
                }
                if (!moduleNamed(*this, names_[static_cast<size_t>(in.a)], v)) went = fail(f, "ModuleNotFoundError", "No module named '" + names_[static_cast<size_t>(in.a)] + "'" + moduleHint(*this, names_[static_cast<size_t>(in.a)]));
                else s.push_back(std::move(v));
                break;
            }
            case oImportAll: {
                std::vector<std::string> all;
                moduleNames(*this, *static_cast<Module*>(s.back().o), all);
                const std::string space = names_[static_cast<size_t>(in.a)];  // (of the library that wants them; "": the program itself)
                if (Value said; attribute(s.back(), name("__all__"), said) && (said.is(Sort::List) || said.is(Sort::Tuple))) {  // (it says itself what that is)
                    all.clear();
                    for (const Value& v : static_cast<List*>(said.o)->v)
                        if (isText(v)) all.push_back(textOf(v));
                }
                for (const std::string& n : all)
                    if (Value v; attribute(s.back(), name(n), v)) globals[static_cast<size_t>(name(space.empty() ? n : space + ":" + n))] = v;
                break;
            }
            case oYield: went = yields(f); break;
            case oMade: {  // a class that is made from another one: that one may want to know
                const Value of = s.back(), fn = toldOf(of);
                if (fn.is(Sort::Func)) went = method(of, fn, 0, 1);
                break;
            }
            case oSend: {  // 'yield from' and 'await': what it goes through, and what that is sent
                Value x = std::move(s.back());
                s.pop_back();
                if (s.back().is(Sort::Gen)) {
                    const Value g = s.back();
                    went = resume(f, g, std::move(x), Gen::From, in.a, nullptr);
                } else if (s.back().is(Sort::Iter) && next(*static_cast<Iter*>(s.back().o), x)) s.push_back(std::move(x));
                else s.back() = Value::none(), fr->pc = in.a;
                break;
            }
            case oAwait: {
                if (s.back().is(Sort::Gen)) break;
                Value through;
                if (s.back().is(Sort::Instance) && own(s.back(), "__await__")) {
                    const Value of = s.back(), fn = *own(of, "__await__");
                    went = method(of, fn, 0, 1);  // (what that gives is a generator)
                    break;
                }
                if (s.back().is(Sort::Instance) && asks(s.back(), "__iter__", {}, through)) {
                    if (!through.is(Sort::Gen) && !iterator(Value(through), through)) went = thrown();
                    else s.back() = std::move(through);
                    break;
                }
                went = fail(f, "TypeError", std::string("object ") + typeName(s.back()) + " can't be used in 'await' expression");
                break;
            }
            // ---- C++
            case oNative: went = call(f, program.consts[static_cast<size_t>(in.a)], nullptr, in.b, nullptr, 0); break;
            case oCast: s.back() = in.b ? seenAs(s.back(), in.x) : castTo(s.back(), in.x, in.a != 0); break;
            case oArith: {
                const Value b = std::move(s.back());
                s.pop_back();
                if (!arithmetic(in.x, in.n, s.back(), b)) went = fail(f, "ZeroDivisionError", "division by zero");  // (a real one gives nonsense, or resets)
                break;
            }
            case oOrder: {
                const Value b = std::move(s.back());
                s.pop_back();
                Value&     a = s.back();
                int        order;
                if (isText(a) && isText(b)) order = textOf(a).compare(textOf(b));
                else if (a.t == Value::tFloat || b.t == Value::tFloat) order = a.real() < b.real() ? -1 : a.real() > b.real() ? 1 : a.real() == b.real() ? 0 : 9;
                else if (in.n == cU64) order = static_cast<unsigned long long>(a.i) < static_cast<unsigned long long>(b.i) ? -1 : a.i != b.i;
                else order = a.i < b.i ? -1 : a.i > b.i;
                const bool r = order == 9 ? in.x == kNotEqual
                               : in.x == kLess ? order < 0 : in.x == kLessEqual ? order <= 0 : in.x == kGreater ? order > 0 : in.x == kGreaterEqual ? order >= 0 : in.x == kEqual ? order == 0 : order != 0;
                a = Value::of(r ? 1 : 0);
                break;
            }
            case oTruth: s.back() = Value::of(truth(s.back()) ? 1 : 0); break;
            case oCallFn: {
                const Code& g = program.code[static_cast<size_t>(in.a)];
                if (f.frames.size() >= 200) {
                    went = fail(f, "RecursionError", "functions call each other too deeply: the memory is full");
                    break;
                }
                Frame n;
                n.code = in.a, n.base = static_cast<int>(s.size()) - g.params;
                s.resize(static_cast<size_t>(n.base + g.locals));
                f.frames.push_back(std::move(n));
                break;
            }
            case oElement: case oSetElement: {  // [value,] array, index
                const long long i  = s.back().i;
                List*           l  = static_cast<List*>(s[s.size() - 2].o);
                if (s[s.size() - 2].is(Sort::Bytes)) {  // those of a library
                    Value v;
                    const bool ok = in.op == oElement ? item(s[s.size() - 2], s.back(), v) : setItem(s[s.size() - 2], s.back(), Value::of(s[s.size() - 3].i & 255));
                    if (!ok) went = thrown();
                    else if (s.pop_back(), in.op == oElement) s.back() = std::move(v);
                    else s.pop_back();
                    break;
                }
                if (in.op == oElement && i == 0 && (s[s.size() - 2].is(Sort::Instance) || s[s.size() - 2].is(Sort::Gadget))) {  // a pointer to a single object
                    s.pop_back();
                    break;
                }
                if (!s[s.size() - 2].is(Sort::List) && !s[s.size() - 2].is(Sort::Str)) {
                    went = fail(f, "TypeError", "there is no array: this pointer leads nowhere (a real board would crash)");
                    break;
                }
                if (s[s.size() - 2].is(Sort::Str)) {  // a character of a String
                    const std::string& t = textOf(s[s.size() - 2]);
                    const long long    c = i >= 0 && i < static_cast<long long>(t.size()) ? t[static_cast<size_t>(i)] : 0;
                    s.pop_back(), s.back() = Value::of(c);
                    break;
                }
                if (i < 0 || i >= static_cast<long long>(l->v.size())) {
                    went = fail(f, "IndexError", "element " + std::to_string(i) + " of an array that has " + std::to_string(l->v.size()) + " (a real one would read or overwrite other memory)");
                    break;
                }
                if (in.op == oElement) {
                    Value v = l->v[static_cast<size_t>(i)];
                    s.pop_back(), s.back() = std::move(v);
                } else {
                    l->v[static_cast<size_t>(i)] = s[s.size() - 3];
                    s.resize(s.size() - 2);  // the value stays: an assignment has a value
                }
                break;
            }
            case oArray: {  // a: its length; the first b values are on the stack; x: what the others are
                std::vector<Value> v(std::make_move_iterator(s.end() - in.b), std::make_move_iterator(s.end()));
                s.resize(s.size() - static_cast<size_t>(in.b));
                v.resize(static_cast<size_t>(in.a));
                for (Value& x : v)
                    if (x.nothing()) x = in.x == cString ? str("") : in.x == cF32 || in.x == cF64 ? Value::of(0.0) : in.x >= cThing ? Value::none() : Value::of(0);
                const Value l = list(std::move(v));
                static_cast<List*>(l.o)->fixed = true;
                s.push_back(l);
                break;
            }
            case oRot4: std::rotate(s.end() - 4, s.end() - 1, s.end()); break;  // the top goes under the three below it
            case oRoll4: std::rotate(s.end() - 4, s.end() - 3, s.end()); break;  // the fourth from the top comes up
            case oIsSet: s.push_back(Value::of(globals[static_cast<size_t>(in.a)].nothing() ? 0 : 1)); break;
            case oForget: s[static_cast<size_t>(fr->base + in.a)] = Value(); break;
        }
        if (worked_ > 0) takeTime(f, went != Went::Stop);  // (one that is called once more goes through all of it again: that counts once)
        if (went == Went::Lost) return went;
        if (went == Went::Stop) {  // once more, later
            --f.frames.back().pc;
            return went;
        }
        if (act_ < kForever || (joined_ && floor == 0)) return Went::Stop;  // the circuit has to catch up first, or somebody else's turn may come before
    }
    return Went::On;
}

// ---- Side by side ---------------------------------------------------------------------------------------------------------------------------
Fiber* Machine::spawn(const Value& fn, std::vector<Value> args, double at) {
    if (fibers.size() >= kMostFibers) return nullptr;
    auto f    = std::make_unique<Fiber>();
    f->clock  = at;
    f->number = ++count_of_fibers_;
    Frame fr;
    fr.code = calls_ + static_cast<int>(args.size());  // (a tiny program that calls what is on the stack)
    f->frames.push_back(std::move(fr));
    f->stack.push_back(fn);
    for (Value& v : args) f->stack.push_back(std::move(v));
    fibers.push_back(std::move(f));
    joined_ = true;
    return fibers.back().get();
}

void Machine::print(const std::string& s) {
    printed += static_cast<long long>(s.size());
    out += s;
    if (out.size() > 60000) out.erase(0, out.find('\n', 20000) == std::string::npos ? 20000 : out.find('\n', 20000) + 1);
}

void Machine::start(double t) {
    fibers.clear(), jobs.clear(), watches.clear();
    for (Value& v : globals) v = Value();
    for (auto& b : books) b.second.begun = false;
    buses.reset();
    claimed.clear(), ins.clear(), outs.clear();
    typed.clear();
    numbering = 0;
    mistake   = {};
    over = stop_ = false;
    act_  = kForever;
    began = scanned_ = sent = t + pace.boot;
    seed  = 0x9E3779B97F4A7C15ull;
    park  = 1, luck = 1;
    timed.clear(), beams.clear(), ranges.clear(), channels = false, reference = 1;
    signals.clear(), lastly.clear(), count_of_fibers_ = 1;
    if (calls_ < 0) {  // what a new fiber begins with: "call this with n arguments"
        calls_ = static_cast<int>(program.code.size());
        for (int n = 0; n <= kMostArguments; ++n) {
            Code c;
            c.name  = "a call";
            c.ins   = {{oCall, 0, 0, n, -1}, {oReturn, 0, 0, 0, 0}};
            c.lines = {0, 0};
            program.code.push_back(std::move(c));
        }
    }
    auto f   = std::make_unique<Fiber>();
    f->clock = began;
    f->main  = true;
    f->stack.resize(static_cast<size_t>(program.code[0].locals));
    f->frames.emplace_back();
    fibers.push_back(std::move(f));
}

double Machine::clock() const {
    if (over) return kForever;
    double t = kForever;
    for (const auto& f : fibers)
        if (!f->done && !f->idle) t = std::min(t, f->clock);
    for (const Job& j : jobs) t = std::min(t, j.when);
    if (!watches.empty()) t = std::min(t, scanned_);
    return t;
}

// The main program has ended.
// The main program or another thread has come to its end. The whole ends when neither is left, but for those that do not count.
void Machine::finish(Fiber& f) {
    f.done = true;
    if (!f.main) stir(f.clock);  // (join)
    Fiber* const main = f.main ? &f : fibers.empty() || !fibers.front()->main ? nullptr : fibers.front().get();
    if (!f.main && (language == Language::Arduino || f.daemon || !main || !main->done)) return;
    bool others = false;
    for (const auto& g : fibers) others = others || (!g->done && !g->daemon);
    if (others) return;
    if (!lastly.empty()) {  // (atexit)
        main->clock = std::max(main->clock, f.clock);
        main->done = false, main->stage = 0, main->bits.clear(), main->chat.reset(), main->chore.reset();
        main->frames.clear(), main->handlers.clear(), main->stack.clear();
        main->frames.emplace_back().code = calls_;
        main->stack.push_back(std::move(lastly.back().first));
        lastly.pop_back();
        return;
    }
    if (language == Language::Python) {
        over = true;
        bool heard = false;
        for (const auto& [p, what] : claimed) heard = pins.release(p, f.clock) || heard;
        if (heard) acted(f.clock);
        if (!claimed.empty()) print("(the program has ended: gpiozero lets go of its pins)\n");
        else if (mistake.text.empty()) print("(the program has ended)\n");
    } else if (watches.empty() && jobs.empty()) {
        over = true;  // MicroPython: the pins stay as they are
        if (mistake.text.empty()) print("(the program has ended)\n");
    }
}

void Machine::leave(double at) {
    for (auto& f : fibers) f->done = !f->main;
    fibers.front()->clock = at;
    jobs.clear(), watches.clear();
    finish(*fibers.front());
}

double Machine::nextEdge(Watch& w, double from, double to) {
    from = std::max(from, w.last + w.quiet);
    double t = kForever;
    if (w.rising) t = std::min(t, pins.edge(w.gpio, true, from, to));
    if (w.falling) t = std::min(t, pins.edge(w.gpio, false, from, to));
    return t;
}

double Machine::run(double until) {
    const Dust exact(true);
    act_ = kForever;
    try {
        goOn(until);
    } catch (const Full& what) {
        kill("MemoryError: " + what.text);
    } catch (const Trouble& what) {
        kill(std::string(what.cls) + ": " + what.text);
    } catch (const std::bad_alloc&) {
        kill("MemoryError: there is no memory left");
    }
    return act_;
}
void Machine::reboot(double at, const std::string& why) {
    print(why);
    pins.reboot(at);
    acted(at);
    over = true;
}
// Ends the program, whatever it is doing, and takes back what it holds.
void Machine::kill(const std::string& why) {
    thrown_ = Value();
    for (Value& v : globals) v = Value();
    jobs.clear(), watches.clear(), lastly.clear();
    die(lineNow, why);
    const auto main = std::find_if(fibers.begin(), fibers.end(), [](const std::unique_ptr<Fiber>& f) { return f->main; });
    if (main != fibers.end()) {
        std::unique_ptr<Fiber> last = std::move(*main);
        fibers.clear();
        finish(*last);
    }
    over = true;
}
// Whatever the program wants to be done at a signal runs beside it, as a thread of its own, while the main one waits.
bool Machine::heard(int signal, double at) {
    const auto k = signals.find(signal);
    if (k == signals.end() || (k->second.whole() && k->second.i != 1)) return false;
    if (k->second.whole()) return true;  // (it does not want to hear of it)
    Fiber& main = *fibers.front();
    if (main.idle) return true;          // (one after the other)
    Fiber* const f = spawn(k->second, {Value::of(signal), Value::none()}, at);
    if (!f) return false;
    f->signal  = true;
    main.idle  = !main.done;
    main.clock = std::min(main.clock, at);  // (signal.pause() waits for this; what waits for something else will look again)
    return true;
}
void Machine::goOn(double until) {
    // An exception that nobody has caught ends this thread, and if it is the main one the program.
    const auto lost = [this](Fiber& f, const Value& e) {
        const int   line = e.is(Sort::Instance) && static_cast<Instance*>(e.o)->line > 0 ? static_cast<Instance*>(e.o)->line : f.line;
        std::string text;
        if (!words(f, e, text)) text = "<exception str() failed>", thrown_ = Value();
        const std::string what = std::string(typeName(e)) + (text.empty() ? "" : ": " + text);
        const bool        ends = std::strcmp(typeName(e), "SystemExit") == 0;
        if (f.main) {
            jobs.clear(), watches.clear();
            if (ends && !text.empty() && text != "None" && !given(e).nothing() && !static_cast<List*>(given(e).o)->v.empty() && !static_cast<List*>(given(e).o)->v[0].whole()) print(text + "\n");  // sys.exit("words")
            if (!ends) die(line, what);
            finish(f);
            over = f.done;
        } else {
            if (!ends) print(placeOf(line) + ": " + (language == Language::Arduino && !text.empty() ? text : what) + "\n");  // (a thread that ends in this way does not end the program)
            finish(f);
        }
    };
    // Changes that something waits for can only be seen once the circuit has got there.
    const bool sees = pins.seen() >= until;
    if (!watches.empty() && !sees) until = std::min(until, scanned_);
    limit = until;
    while (!over && act_ >= kForever) {
        if (stop_) {  // Ctrl+C
            stop_ = false;
            if (!outer && heard(2, std::max(scanned_, until))) continue;
            for (auto& f : fibers) {
                if (!f->main || f->done) continue;
                f->stage = 0, f->bits.clear(), f->chat.reset(), f->chore.reset(), f->parked = -1.0;
                f->clock = std::min(f->clock, std::max(scanned_, until));
                Value stopped = exception("KeyboardInterrupt", "");
                if (language != Language::Arduino && raise(*f, stopped)) continue;
                print(language == Language::Arduino ? "(stopped)\n" : "KeyboardInterrupt\n");
                jobs.clear(), watches.clear();
                finish(*f);
                over = f->done;
                break;
            }
            continue;
        }
        // What comes next: a program, something in the background, or a change at a pin?
        Fiber* f     = nullptr;
        Job*   job   = nullptr;
        double least = until, other = until;
        for (auto& g : fibers) {
            if (g->done || g->idle) continue;
            if (g->clock < least) other = least, least = g->clock, f = g.get();
            else other = std::min(other, g->clock);
        }
        for (Job& j : jobs) {
            if (j.when < least) other = least, least = j.when, job = &j, f = nullptr;
            else other = std::min(other, j.when);
        }
        if (sees && !watches.empty() && scanned_ < until) {
            // Look no further than the next one to do something: it might stop watching.
            const double to = std::max(scanned_, std::min(least, until));
            Watch*       w  = nullptr;
            double       at = kForever;
            for (Watch& x : watches) {
                const double t = nextEdge(x, scanned_, to);
                if (t < at) at = t, w = &x;
            }
            if (w && at <= to) {
                scanned_ = std::nextafter(at, kForever);
                w->last  = at;
                ++w->hits;
                const Watch seen = *w;  // (what it calls may change the list)
                if (seen.owner.is(Sort::Gadget)) press(*this, seen, at);
                else if (!seen.call.isNone() && !seen.call.nothing()) spawn(seen.call, seen.arg.nothing() ? std::vector<Value>() : std::vector<Value>{seen.arg}, at + 4.0 * pace.pin);
                continue;
            }
            scanned_ = to;
        }
        if (job) {
            const int    id = job->id;
            const double t  = work(*job);
            if (t < least) break;  // it has to look at the circuit first
            for (size_t i = 0; i < jobs.size(); ++i) {  // (the list may have changed)
                if (jobs[i].id != id) continue;
                if (t >= kForever) jobs.erase(jobs.begin() + static_cast<std::ptrdiff_t>(i)), stir(least);
                else jobs[i].when = t;
                break;
            }
            continue;
        }
        if (!f) break;
        if (watches.empty()) scanned_ = std::max(scanned_, f->clock);
        const double before = f->clock;
        joined_             = false;
        f->parked           = -1.0;
        const Went   w      = go(*f, std::min(other + 2e-6, until));
        if (f->outer && (w == Went::Lost || f->frames.empty())) {  // (outside the program goes on from here: when it comes back is not known)
            f->idle = true;
            outer->answered(*f, w != Went::Lost);
            fibers.erase(std::remove_if(fibers.begin(), fibers.end(), [](const std::unique_ptr<Fiber>& g) { return g->done && !g->main; }), fibers.end());
            return;
        }
        if (f->signal && (w == Went::Lost || f->frames.empty())) {  // the main one goes on, or gets the exception
            Fiber& main = *fibers.front();
            f->done     = true;
            main.idle   = false;
            main.clock  = std::max(main.clock, f->clock), main.parked = -1.0;
            if (w == Went::Lost) {
                Value e = std::move(thrown_);
                main.stage = 0, main.bits.clear(), main.chat.reset(), main.chore.reset();
                if (!main.done && !raise(main, e)) lost(main, e);
            }
        } else if (w == Went::Lost) {
            lost(*f, Value(std::move(thrown_)));
        } else if (f->frames.empty()) {
            finish(*f);
        } else if (w == Went::Stop && act_ >= kForever && !joined_ && f->clock <= before + pace.instruction * 1.5) {
            f->clock = std::max(before, std::min(f->sure, f->clock));
            break;  // it has to look at the circuit first
        }
        if (joined_ && !watches.empty() && !sees) break;  // (what they wait for can only be seen once the circuit has got there)
        // Those that are done go.
        fibers.erase(std::remove_if(fibers.begin(), fibers.end(), [](const std::unique_ptr<Fiber>& g) { return g->done && !g->main; }), fibers.end());
        bool alive = !jobs.empty() || !watches.empty();
        for (const auto& g : fibers) alive = alive || !g->done;
        if (!alive && !outer) over = true;
    }
}

void Machine::stir(double at) {
    for (auto& g : fibers)
        if (g->parked >= 0.0) g->clock = std::max(g->parked, at), g->parked = -1.0, joined_ = true;
}
bool parks(Fiber& f, double most) {
    if (f.stage == 0) f.stage = 1, f.since = f.clock;
    if (f.clock >= f.since + most) return true;
    f.parked = f.clock, f.clock = f.since + most;
    return false;
}

// Waiting, for a built-in function that is called again and again until its time has come.
bool waits(Machine& m, Fiber& f, double until) {
    if (f.clock >= until) return true;
    f.clock = std::max(f.clock, std::min(until, m.limit));
    return f.clock >= until;
}

int Machine::addJob(const Job& j) {
    joined_ = true;
    jobs.push_back(j);
    return jobs.back().id = ++numbers_;
}
bool Machine::hasJob(const Gadget* g) const {
    return std::any_of(jobs.begin(), jobs.end(), [g](const Job& j) { return j.gadget.o == g; });
}
void Machine::stopJobs(const Gadget* g) {
    jobs.erase(std::remove_if(jobs.begin(), jobs.end(), [g](const Job& j) { return j.gadget.o == g; }), jobs.end());
}
int Machine::addWatch(const Watch& w) {
    joined_ = true;
    watches.push_back(w);
    return watches.back().id = ++numbers_;
}
void Machine::stopWatches(int gpio) {
    watches.erase(std::remove_if(watches.begin(), watches.end(), [gpio](const Watch& w) { return gpio < 0 || w.gpio == gpio; }), watches.end());
}

// ---- What the others see ----------------------------------------------------------------------------------------------------------------------
std::vector<std::shared_ptr<Mind>> Machine::mindsNow() const {
    std::vector<std::shared_ptr<Mind>> all;
    for (const std::weak_ptr<Mind>& k : minds)
        if (std::shared_ptr<Mind> s = k.lock()) all.push_back(std::move(s));
    return all;
}
namespace {
class Script : public Runner {  // a program that this machine runs
public:
    Script(PinHost& pins, const Pace& pace, Language language) : m(pins, pace, language) {}
    Machine m;
    void   start(double t) override { m.start(t); }
    double run(double until) override { return m.busy = false, m.run(until); }
    double clock() const override { return m.clock(); }
    void   begins(double budget) override { m.patience = kShare * budget; }
    bool   behind() const override { return m.busy; }
    bool   halts() const override { return m.busy; }
    void   interrupt() override { m.interrupt(); }
    void   type(const std::string& text) override { m.typed += text; }
    bool   ended() const override { return m.over; }
    int    at() const override { return m.lineNow < Machine::kFile ? m.lineNow : 0; }
    const ScriptError& wrong() const override { return m.mistake; }
    const std::string& said() const override { return m.out; }
    long long          saidInAll() const override { return m.printed; }
    Windows*           windows() override { return &m.windows; }
    std::vector<std::shared_ptr<Mind>> minds() const override { return m.mindsNow(); }
    void               goesOn(const std::string& was, long long inAll) override { m.out = was, m.printed = inAll; }
    std::vector<std::pair<std::string, std::string>> knows() const override {
        std::vector<std::pair<std::string, std::string>> all;
        for (size_t i = 0; i < m.globals.size(); ++i) {
            const Value& v = m.globals[i];
            if (v.nothing() || v.is(Sort::Func) || v.is(Sort::Module) || v.is(Sort::Class) || v.is(Sort::Native) || m.nameOf(static_cast<int>(i)).find_first_of(".:") != std::string::npos) continue;
            std::string s = v.is(Sort::Str) && textOf(v).size() > 200 ? "'" + textOf(v).substr(0, 200) : m.repr(v, 100);
            if (s.size() > 60) {
                size_t n = 57;
                while (n > 0 && (s[n] & 0xC0) == 0x80) --n;  // (not in the middle of a character)
                s = s.substr(0, n) + "...";
            }
            all.emplace_back(m.nameOf(static_cast<int>(i)), s);
        }
        return all;
    }
};
}  // namespace

Program::Program()  = default;
Program::~Program() = default;

bool Program::load(const std::string& text, Language language, PinHost& pins, const Pace& pace, ScriptError& error, const Files& files, const std::shared_ptr<Disk>& disk) {
    if (language == Language::Arduino && looksLikeHex(text)) {
        if (pace.board != std::string("UNO") && pace.board != std::string("NANO")) return error = {1, "machine code runs only on the Uno and the Nano here"}, false;
        auto chip = makeAvr(text, pins, error);
        if (!chip) return false;
        r_ = std::move(chip);
        return true;
    }
    if (text.size() > kLongestProgram) return error = {1, "this program is too long: more than " + std::to_string(kLongestProgram / 1000) + " thousand characters"}, false;
    auto made = std::make_unique<Script>(pins, pace, language);
    Machine& m = made->m;
    m.files    = files;
    if (language != Language::Arduino && !files.find("main.py")) m.files.put("main.py", text);  // (a program can read itself)
    if (disk) m.disk = disk;
    try {
        if (!(language == Language::Arduino ? compileSketch(text, m, error) : compilePython(text, m, error))) return false;
    } catch (const Trouble& what) {
        return error = {1, what.text}, false;
    } catch (const Full& what) {
        return error = {1, what.text}, false;
    }
    for (Value& v : m.program.consts) m.keep(v);
    r_ = std::move(made);
    return true;
}
void   Program::start(double t) { if (r_) r_->start(t); }
double Program::run(double until) { return r_ ? r_->run(until) : kForever; }
double Program::clock() const { return r_ ? r_->clock() : kForever; }
bool   Program::ahead() const { return r_ && r_->ahead(); }
void   Program::set(std::unique_ptr<Runner> r) { r_ = std::move(r); }
void   Program::begins(double budget) { if (r_) r_->begins(budget); }
bool   Program::waits() const { return r_ && r_->behind(); }
bool   Program::halts() const { return r_ && r_->halts(); }
void   Program::interrupt() { if (r_) r_->interrupt(); }
void   Program::type(const std::string& line) { if (r_) r_->type(line + "\n"); }
bool   Program::over() const { return !r_ || r_->ended(); }
int    Program::line() const { return r_ ? r_->at() : 0; }
const ScriptError& Program::mistake() const {
    static const ScriptError kNone;
    return r_ ? r_->wrong() : kNone;
}
const std::string& Program::printed() const {
    static const std::string kNone;
    return r_ ? r_->said() : kNone;
}
std::u32string Program::screen() const {
    const std::string&          all = printed();
    std::vector<std::u32string> lines(1);
    size_t                      row = 0, at = 0;
    const auto                  to  = [&](size_t r) { row = r; while (lines.size() <= row) lines.emplace_back(); };
    for (size_t i = 0; i < all.size();) {
        const auto b = static_cast<unsigned char>(all[i++]);
        if (b == '\n') to(row + 1), at = 0;
        else if (b == '\r') at = 0;
        else if (b == '\b') at -= at > 0;
        else if (b == 27 && i < all.size() && all[i] == '[') {  // Esc [ numbers letter
            size_t e = i + 1;
            while (e < all.size() && (all[e] < '@' || all[e] > '~')) ++e;
            if (e >= all.size()) break;  // (the rest is still to come)
            const std::string how = all.substr(i + 1, e - i - 1);
            const size_t      n   = static_cast<size_t>(std::clamp(std::atoi(how.c_str()), 1, 1000));
            const char        k   = all[e];
            i = e + 1;
            if (k == 'J' && (how == "2" || how == "3")) lines.assign(1, std::u32string()), row = at = 0;
            else if (k == 'K' && how == "2") lines[row].clear();
            else if (k == 'K' && at < lines[row].size()) lines[row].resize(at);
            else if (k == 'A') row -= std::min(row, n);
            else if (k == 'B') to(row + n);
            else if (k == 'C') at += n;
            else if (k == 'D') at -= std::min(at, n);
            else if (k == 'H' && (how.empty() || how == "1;1")) row = at = 0;
        } else if (b >= 32 || b == '\t') {
            char32_t u = b;
            if (b >= 0xC0) {
                int more = b >= 0xF0 ? 3 : b >= 0xE0 ? 2 : 1;
                u = b & (0x3F >> more);
                for (; more > 0 && i < all.size() && (static_cast<unsigned char>(all[i]) & 0xC0) == 0x80; --more) u = u << 6 | (static_cast<unsigned char>(all[i++]) & 0x3F);
            }
            std::u32string& line = lines[row];
            const size_t    end  = b == '\t' ? (at / 8 + 1) * 8 : at + 1;
            if (line.size() < end) line.resize(end, U' ');
            if (b != '\t') line[at] = u;
            at = end;
        }
    }
    std::u32string r;
    for (size_t k = 0; k < lines.size(); ++k) r += (k ? U"\n" : U"") + lines[k];
    return r;
}
long long Program::printedInAll() const { return r_ ? r_->saidInAll() : 0; }
void      Program::goesOn(const std::string& said, long long inAll) {
    if (r_) r_->goesOn(said, inAll);
}
Windows* Program::windows() const { return r_ ? r_->windows() : nullptr; }
std::vector<std::shared_ptr<Mind>> Program::minds() const { return r_ ? r_->minds() : std::vector<std::shared_ptr<Mind>>(); }
std::vector<std::pair<std::string, std::string>> Program::variables() const { return r_ ? r_->knows() : std::vector<std::pair<std::string, std::string>>(); }

}  // namespace ckt
