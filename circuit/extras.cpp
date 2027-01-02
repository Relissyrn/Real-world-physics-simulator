// =============================================================================
//  circuit/extras.cpp  -  built-in functions that programs need less often
// =============================================================================
//  Looking into things (dir, vars, globals), texts that are programs (eval, exec),
//  some methods of texts, dicts and sets, signals, and what MicroPython's module
//  micropython has.
// =============================================================================
#include "machine.hpp"

#include <algorithm>
#include <set>

namespace ckt {

namespace {

Did                needs(Call& c, const std::string& what) { return c.raise("TypeError", what); }
bool               isText(const Value* v) { return v && v->is(Sort::Str); }
const std::string& text(const Value& v) { return static_cast<Str*>(v.o)->s; }

// ---- Looking into things -----------------------------------------------------------------------------------------------------------------
Did xDir(Call& c) {
    if (Value said; c.n == 1 && c.pos[0].is(Sort::Instance) && c.m.asks(c.pos[0], "__dir__", {}, said)) {
        std::vector<std::pair<std::string, Value>> names;
        std::vector<Value>                         v;
        if (!c.m.iterate(said, v)) return Did::Raise;
        for (const Value& x : v)
            if (isText(&x)) names.emplace_back(text(x), x);
        std::sort(names.begin(), names.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
        v.clear();
        for (const auto& x : names) v.push_back(x.second);
        return c.give(c.m.list(std::move(v)));
    }
    std::set<std::string> all;
    const auto            attrs = [&](const std::vector<std::pair<int, Value>>& from) {
        for (const auto& [k, v] : from) all.insert(c.m.nameOf(k));
    };
    if (c.n == 0) {
        for (size_t i = 0; i < c.m.globals.size(); ++i)
            if (const std::string& n = c.m.nameOf(static_cast<int>(i)); !c.m.globals[i].nothing() && n.find_first_of(":.") == std::string::npos) all.insert(n);
    } else if (c.pos[0].is(Sort::Module)) {
        std::vector<std::string> names;
        moduleNames(c.m, *static_cast<Module*>(c.pos[0].o), names);
        all.insert(names.begin(), names.end());
    } else {
        if (c.pos[0].is(Sort::Instance)) attrs(static_cast<Instance*>(c.pos[0].o)->attrs);
        if (c.pos[0].is(Sort::Func)) attrs(static_cast<Func*>(c.pos[0].o)->attrs);
        for (const Class* k : lineOf(c.pos[0].is(Sort::Instance) ? static_cast<Instance*>(c.pos[0].o)->cls : c.pos[0])) attrs(k->attrs);
        std::vector<std::string> names;
        methodNames(c.pos[0], names);
        all.insert(names.begin(), names.end());
    }
    std::vector<Value> v;
    for (const std::string& n : all) v.push_back(c.m.str(n));
    return c.give(c.m.list(std::move(v)));
}
Did asDict(Call& c, const std::vector<std::pair<int, Value>>& from) {
    Dict* const d    = c.m.make<Dict>();
    const Value held = Value::of(static_cast<Object*>(d));
    for (const auto& [k, v] : from) c.m.store(*d, c.m.str(c.m.nameOf(k)), v);
    return c.give(held);
}
Did xGlobals(Call& c) {
    std::vector<std::pair<int, Value>> all;
    for (size_t i = 0; i < c.m.globals.size(); ++i)
        if (!c.m.globals[i].nothing() && c.m.nameOf(static_cast<int>(i)).find_first_of(":.") == std::string::npos) all.emplace_back(static_cast<int>(i), c.m.globals[i]);
    all.emplace_back(c.m.name("__name__"), c.m.str("__main__"));
    return asDict(c, all);
}
Did xVars(Call& c) {
    if (c.n == 0) return xGlobals(c);
    if (Value said; c.pos[0].is(Sort::Instance) || c.pos[0].is(Sort::Func)) return c.m.attribute(c.pos[0], c.m.name("__dict__"), said) ? c.give(said) : Did::Raise;
    if (c.pos[0].is(Sort::Class)) return asDict(c, static_cast<Class*>(c.pos[0].o)->attrs);
    if (c.pos[0].is(Sort::Module)) {
        std::vector<std::string> names;
        moduleNames(c.m, *static_cast<Module*>(c.pos[0].o), names);
        std::vector<std::pair<int, Value>> all;
        for (const std::string& n : names)
            if (Value v; c.m.attribute(c.pos[0], c.m.name(n), v)) all.emplace_back(c.m.name(n), v);
        return asDict(c, all);
    }
    return needs(c, "vars() argument must have __dict__ attribute");
}
Did xDelattr(Call& c) {
    if (c.n != 2 || !isText(&c.pos[1])) return needs(c, "delattr() needs a thing and a name");
    if (Value said; c.pos[0].is(Sort::Instance) && c.m.asks(c.pos[0], "__delattr__", {c.pos[1]}, said)) return c.nothing();
    return c.m.dropAttribute(c.pos[0], c.m.name(text(c.pos[1]))) ? c.nothing() : Did::Raise;
}
Did xIsSubclass(Call& c) {
    if (c.n != 2 || !isType(c.pos[0])) return needs(c, "issubclass() arg 1 must be a class");
    const std::vector<Value> all = c.pos[1].is(Sort::Tuple) ? static_cast<List*>(c.pos[1].o)->v : std::vector<Value>{c.pos[1]};
    const char* const        own = c.pos[0].is(Sort::Native) ? static_cast<Native*>(c.pos[0].o)->name : "";
    return c.give(Value::of(std::any_of(all.begin(), all.end(), [&](const Value& v) {
        if (v.is(Sort::Class) && static_cast<Class*>(v.o)->name == "object") return true;
        if (v.is(Sort::Native) && *own) return std::strcmp(own, static_cast<Native*>(v.o)->name) == 0 || (std::strcmp(own, "bool") == 0 && std::strcmp(static_cast<Native*>(v.o)->name, "int") == 0);
        return v.is(Sort::Class) && c.pos[0].is(Sort::Class) && c.m.subclass(c.pos[0], v);
    })));
}
Did xAscii(Call& c) {
    std::string s, r;
    if (c.n != 1) return needs(c, "ascii() needs one value");
    if (!c.m.words(c.f, c.pos[0], s, true)) return Did::Raise;
    for (size_t i = 0; i < s.size();) {
        const int b = static_cast<unsigned char>(s[i]);
        int       n = b < 0xC0 ? 0 : b < 0xE0 ? 1 : b < 0xF0 ? 2 : 3, u = n == 0 ? b : n == 1 ? b & 31 : n == 2 ? b & 15 : b & 7;
        for (++i; n > 0 && i < s.size(); --n, ++i) u = u << 6 | (s[i] & 63);
        if (u < 128) {
            r += static_cast<char>(u);
            continue;
        }
        static const char kHex[] = "0123456789abcdef";
        const int         digits = u < 256 ? 2 : u < 65536 ? 4 : 8;
        r += digits == 2 ? "\\x" : digits == 4 ? "\\u" : "\\U";
        for (int k = digits - 1; k >= 0; --k) r += kHex[u >> (4 * k) & 15];
    }
    return c.give(c.m.str(r));
}

// ---- Texts that are programs ----------------------------------------------------------------------------------------------------------------
template <bool Result>
Did xRun(Call& c) {
    if (c.n < 1 || !isText(&c.pos[0])) return needs(c, Result ? "eval() needs a text" : "exec() needs a text");
    if (c.n > 1 && !c.pos[1].isNone()) return c.raise("NotImplementedError", "the lab's own Python has no eval() and exec() with names of their own");
    std::string s = text(c.pos[0]);
    if (Result) s.erase(0, std::min(s.find_first_not_of(" \t\n"), s.size()));
    auto known = c.m.texts.find({Result, s});
    if (known == c.m.texts.end()) {
        ScriptError error;
        const int   code = compileMore(s, Result, c.m, error);
        if (code < 0) return c.raise("SyntaxError", error.text);
        if (c.m.texts.size() > (c.m.title == "<stdin>" ? 20000u : 500u)) return c.raise("MemoryError", "too many different texts were given to eval() and exec()");
        known = c.m.texts.emplace(std::pair<bool, std::string>(Result, s), code).first;
    }
    c.m.toil(300 * s.size());
    c.m.wanted.gen = Value::of(static_cast<Object*>(c.m.make<Func>(known->second)));
    return Did::Run;
}

// ---- Methods -----------------------------------------------------------------------------------------------------------------------------------
Did sExpandTabs(Call& c) {
    const long long by = c.whole(0, "tabsize", 8);
    std::string     r;
    long long       at = 0;
    for (const char k : text(c.self)) {
        if (k == '\t') {
            for (long long n = by > 0 ? by - at % by : 0; n > 0; --n) r += ' ', ++at;
            continue;
        }
        r += k;
        if (k == '\n' || k == '\r') at = 0;
        else if ((k & 0xC0) != 0x80) ++at;
    }
    return c.give(c.m.str(r));
}
template <int What>  // 0: isascii, 1: isdecimal, 2: isidentifier, 3: isprintable, 4: istitle
Did sIsMore(Call& c) {
    const std::string& s  = text(c.self);
    bool               ok = What == 0 || What == 3 || !s.empty(), word = false, any = false;
    for (size_t i = 0; i < s.size(); ++i) {
        const auto k     = static_cast<unsigned char>(s[i]);
        const bool digit = k >= '0' && k <= '9', upper = k >= 'A' && k <= 'Z', lower = k >= 'a' && k <= 'z';
        switch (What) {
            case 0: ok = ok && k < 128; break;
            case 1: ok = ok && digit; break;
            case 2: ok = ok && (upper || lower || k == '_' || k >= 128 || (digit && i > 0)); break;
            case 3: ok = ok && k >= 32 && k != 127; break;
            default: ok = ok && (!upper || !word) && (!lower || word), word = upper || lower, any = any || word;
        }
    }
    return c.give(Value::of(ok && (What != 4 || any)));
}
// The next letter of a text; 'at' moves on.
int letterAt(const std::string& s, size_t& at) {
    const int b = static_cast<unsigned char>(s[at]);
    int       n = b < 0xC0 ? 0 : b < 0xE0 ? 1 : b < 0xF0 ? 2 : 3, u = n == 0 ? b : n == 1 ? b & 31 : n == 2 ? b & 15 : b & 7;
    for (++at; n > 0 && at < s.size(); --n, ++at) u = u << 6 | (s[at] & 63);
    return u;
}
Did sTranslate(Call& c) {
    if (c.n != 1 || !c.pos[0].is(Sort::Dict)) return needs(c, "translate() needs what str.maketrans() gives");
    const Dict&        d = *static_cast<Dict*>(c.pos[0].o);
    const std::string& s = text(c.self);
    std::string        r;
    c.m.toil(4 * s.size());
    for (size_t at = 0; at < s.size();) {
        const size_t from = at;
        const int    u    = letterAt(s, at);
        const int    is   = c.m.find(d, Value::of(u));
        const Value* to   = is < 0 ? nullptr : &d.v[static_cast<size_t>(is)].second;
        if (!to) r.append(s, from, at - from);
        else if (isText(to)) r += text(*to);
        else if (to->whole()) r += utf8(static_cast<unsigned long>(to->i));
    }
    return c.give(c.m.str(r));
}
Did sMakeTrans(Call& c) {
    Dict* const d = c.m.make<Dict>();
    const Value held = Value::of(static_cast<Object*>(d));
    if (c.n == 1 && c.pos[0].is(Sort::Dict)) {
        for (const auto& [k, v] : static_cast<Dict*>(c.pos[0].o)->v) {
            size_t at = 0;
            c.m.store(*d, isText(&k) && !text(k).empty() ? Value::of(letterAt(text(k), at)) : k, v);
        }
        return c.give(held);
    }
    if (c.n < 2 || !isText(&c.pos[0]) || !isText(&c.pos[1])) return needs(c, "maketrans() needs a dict, or two texts of the same length");
    size_t a = 0, b = 0;
    while (a < text(c.pos[0]).size() && b < text(c.pos[1]).size()) {
        const int k = letterAt(text(c.pos[0]), a);
        c.m.store(*d, Value::of(k), Value::of(letterAt(text(c.pos[1]), b)));
    }
    if (a < text(c.pos[0]).size() || b < text(c.pos[1]).size()) return c.raise("ValueError", "the first two maketrans arguments must have equal length");
    if (c.n > 2 && isText(&c.pos[2]))
        for (size_t at = 0; at < text(c.pos[2]).size();) {
            const int k = letterAt(text(c.pos[2]), at);
            c.m.store(*d, Value::of(k), Value::none());
        }
    return c.give(held);
}
Did dFromKeys(Call& c) {
    std::vector<Value> all;
    if (c.n < 1 || !c.m.iterate(c.pos[0], all)) return c.n < 1 ? needs(c, "fromkeys() needs keys") : Did::Raise;
    Dict* const d    = c.m.make<Dict>();
    const Value held = Value::of(static_cast<Object*>(d));
    for (const Value& k : all) c.m.store(*d, k, c.n > 1 ? c.pos[1] : Value::none());
    return c.give(held);
}
Did dPopItem(Call& c) {
    Dict& d = *static_cast<Dict*>(c.self.o);
    if (d.v.empty()) return c.raise("KeyError", "popitem(): dictionary is empty");
    const Value k = d.v.back().first, v = d.v.back().second;
    c.m.remove(d, static_cast<int>(d.v.size()) - 1);
    return c.give(c.m.list({k, v}, Sort::Tuple));
}

// ---- Signals, and the end of a program ---------------------------------------------------------------------------------------------------------
Did gSignal(Call& c) {
    if (c.n < 2 || !c.pos[0].whole()) return needs(c, "signal() needs a number and a function");
    const Value was = c.m.signals[static_cast<int>(c.pos[0].i)];
    c.m.signals[static_cast<int>(c.pos[0].i)] = c.pos[1];
    return c.give(was.nothing() ? Value::of(0) : was);
}
Did gGetSignal(Call& c) {
    const Value was = c.m.signals[static_cast<int>(c.whole(0, nullptr, 0))];
    return c.give(was.nothing() ? Value::of(0) : was);
}
Did gInterrupted(Call& c) { return c.raise("KeyboardInterrupt", ""); }
Did gEnd(Call& c) { return c.raise("SystemExit", ""); }
Did gRaise(Call& c) {  // raise_signal()
    const int   which = static_cast<int>(c.whole(0, nullptr, 0));
    const Value was   = c.m.signals[which];
    if (was.nothing() || (was.whole() && was.i != 1)) c.m.signals[which] = Value::of(static_cast<Object*>(which == 2 ? c.m.make<Native>(gInterrupted, "default_int_handler") : c.m.make<Native>(gEnd, "end")));
    c.m.heard(which, c.f.clock + 2.0 * c.m.pace.instruction);
    c.m.signals[which] = was;
    return c.nothing();
}
Did gPause(Call& c) { return c.f.pausing = true, naps(c.f, 1e290), c.nothing(); }  // for ever, or until a signal (it sleeps: the processor has nothing to do for it)

// ---- micropython, gc -----------------------------------------------------------------------------------------------------------------------------
Did uSame(Call& c) { return c.n > 0 ? c.give(c.pos[0]) : needs(c, "a value or a function is needed"); }
Did uNothing(Call& c) { return c.nothing(); }
Did uSchedule(Call& c) {
    if (c.n != 2) return needs(c, "schedule() needs a function and what it is given");
    return c.m.serve(c.pos[0], {c.pos[1]}, c.f.clock + 10.0 * c.m.pace.instruction) ? c.nothing() : c.raise("RuntimeError", "schedule queue full");
}
Did uMemInfo(Call& c) {
    const long long all = static_cast<long long>(c.m.pace.heap), used = std::min<long long>(all, static_cast<long long>(c.m.held()));
    c.m.print("stack: 556 out of 7936\nGC: total: " + std::to_string(all) + ", used: " + std::to_string(used) + ", free: " + std::to_string(all - used) + "\n");
    return c.nothing();
}
template <bool Free>
Did uMemory(Call& c) {
    const long long all = static_cast<long long>(c.m.pace.heap), used = std::min<long long>(all, static_cast<long long>(c.m.held()));
    return c.give(Value::of(Free ? all - used : used));
}

const std::vector<Entry> kFunctions = {{"dir", xDir, 0, 0}, {"vars", xVars, 0, 0}, {"globals", xGlobals, 0, 0}, {"delattr", xDelattr, 0, 0}, {"issubclass", xIsSubclass, 0, 0}, {"ascii", xAscii, 0, 0},
                                       {"eval", xRun<true>, 0, 0}, {"exec", xRun<false>, 0, 0}, {"__import__", importNamed, 0, 0}};
const std::vector<Entry> kText      = {{"expandtabs", sExpandTabs, 0, 0}, {"isascii", sIsMore<0>, 0, 0}, {"isdecimal", sIsMore<1>, 0, 0}, {"isidentifier", sIsMore<2>, 0, 0}, {"isprintable", sIsMore<3>, 0, 0},
                                       {"istitle", sIsMore<4>, 0, 0}, {"translate", sTranslate, 0, 0}};
const std::vector<Entry> kSignal    = {{"signal", gSignal, 0, 0}, {"getsignal", gGetSignal, 0, 0}, {"pause", gPause, 0, 0}, {"raise_signal", gRaise, 0, 0}, {"default_int_handler", gInterrupted, 0, 0},
                                       {"SIGHUP", nullptr, 1, 'i'}, {"SIGINT", nullptr, 2, 'i'}, {"SIGQUIT", nullptr, 3, 'i'}, {"SIGKILL", nullptr, 9, 'i'}, {"SIGUSR1", nullptr, 10, 'i'},
                                       {"SIGUSR2", nullptr, 12, 'i'}, {"SIGPIPE", nullptr, 13, 'i'}, {"SIGALRM", nullptr, 14, 'i'}, {"SIGTERM", nullptr, 15, 'i'}, {"SIGCHLD", nullptr, 17, 'i'},
                                       {"SIGCONT", nullptr, 18, 'i'}, {"SIGSTOP", nullptr, 19, 'i'}, {"SIGTSTP", nullptr, 20, 'i'}, {"SIGWINCH", nullptr, 28, 'i'}, {"SIG_DFL", nullptr, 0, 'i'},
                                       {"SIG_IGN", nullptr, 1, 'i'}};
const std::vector<Entry> kMicro     = {{"const", uSame, 0, 0}, {"native", uSame, 0, 0}, {"viper", uSame, 0, 0}, {"schedule", uSchedule, 0, 0}, {"alloc_emergency_exception_buf", uNothing, 0, 0},
                                       {"opt_level", uNothing, 0, 0}, {"mem_info", uMemInfo, 0, 0}, {"heap_lock", uNothing, 0, 0}, {"heap_unlock", uNothing, 0, 0}, {"kbd_intr", uNothing, 0, 0}};
const std::vector<Entry> kGc        = {{"collect", uNothing, 0, 0}, {"enable", uNothing, 0, 0}, {"disable", uNothing, 0, 0}, {"threshold", uNothing, 0, 0}, {"mem_free", uMemory<true>, 0, 0},
                                       {"mem_alloc", uMemory<false>, 0, 0}};

NativeFn among(const std::vector<Entry>& all, const std::string& name) {
    for (const Entry& e : all)
        if (name == e.name) return e.fn;
    return nullptr;
}

}  // namespace

const std::vector<Entry>& moreFunctions() { return kFunctions; }
const std::vector<Entry>& moreMethods() { return kText; }
NativeFn moreMethod(const Value& v, const std::string& name) {
    if (v.is(Sort::Str)) return among(kText, name);
    return v.is(Sort::Dict) && name == "popitem" ? dPopItem : nullptr;
}
Did bMakeTrans(Call& c) {  // bytes.maketrans(b"ab", b"xy"): what becomes of each of the 256
    std::string from, to, all;
    if (c.n != 2 || !bytesIn(c, c.pos[0], from, "maketrans()") || !bytesIn(c, c.pos[1], to, "maketrans()")) return c.n != 2 ? needs(c, "maketrans() needs two rows of bytes") : Did::Raise;
    if (from.size() != to.size()) return c.raise("ValueError", "maketrans arguments must have same length");
    for (int k = 0; k < 256; ++k) all += static_cast<char>(k);
    for (size_t i = 0; i < from.size(); ++i) all[static_cast<unsigned char>(from[i])] = to[i];
    return c.give(c.m.data(all));
}
NativeFn moreOfType(const Native& of, const std::string& name) {
    if (name == "maketrans" && std::strncmp(of.name, "byte", 4) == 0) return bMakeTrans;
    return std::strcmp(of.name, "str") == 0 && name == "maketrans" ? sMakeTrans : std::strcmp(of.name, "dict") == 0 && name == "fromkeys" ? dFromKeys : nullptr;
}
Did                       ownNumber(Call& c) { return c.give(Value::of(c.f.number)); }
const std::vector<Entry>& signalEntries() { return kSignal; }
const std::vector<Entry>& microEntries() { return kMicro; }
const std::vector<Entry>& gcEntries() { return kGc; }

}  // namespace ckt
