// =============================================================================
//  circuit/helpers.cpp  -  what the libraries that are written in Python need from below
// =============================================================================
//  The module _core, which the books alone use: looking into classes,
//  the rows of a CSV file, the text of an exception.
// =============================================================================
#include "linux.hpp"
#include "machine.hpp"

#include <algorithm>

namespace ckt {

namespace {

Did needs(Call& c, const std::string& what) { return c.raise("TypeError", what); }

std::vector<std::pair<int, Value>>* attrsOf(const Value& v) {
    return v.is(Sort::Instance) ? &static_cast<Instance*>(v.o)->attrs : v.is(Sort::Class) ? &static_cast<Class*>(v.o)->attrs : nullptr;
}
Did xKind(Call& c) { return c.give(c.m.str(c.n > 0 && c.pos[0].is(Sort::Gen) ? c.m.typeName(c.pos[0]) : "")); }
Did xCoroutine(Call& c) {  // from now on its calls give coroutines
    if (c.n < 1 || !c.pos[0].is(Sort::Func)) return needs(c, "a function is needed");
    c.m.program.code[static_cast<size_t>(static_cast<Func*>(c.pos[0].o)->code)].gives = 2;
    return c.give(c.pos[0]);
}
// clock(): s since 1970 as this computer's clock has it; clock(s): sets it
Did xClock(Call& c) {
    if (c.n > 0) c.m.dates(c.num(0, nullptr, 0.0) - c.f.clock);
    return c.give(Value::of(c.m.epoch + c.f.clock));
}
Did xBoard(Call& c) { return c.give(c.m.str(c.m.pace.board)); }
}  // namespace
Did importNamed(Call& c) {  // imports the one with this name: importlib.import_module("x"), __import__("x")
    if (c.n < 1 || !c.pos[0].is(Sort::Str)) return c.raise("TypeError", "the name of a module is needed");
    const std::string                  name = static_cast<Str*>(c.pos[0].o)->s;
    const std::pair<bool, std::string> key{false, "\1" + name};
    auto known = c.m.texts.find(key);
    if (known == c.m.texts.end()) {
        ScriptError error;
        const int   code = compileImport(name, c.m, error);
        if (code < 0) return c.raise("ImportError", error.text);
        known = c.m.texts.emplace(key, code).first;
    }
    c.m.wanted.gen = Value::of(static_cast<Object*>(c.m.make<Func>(known->second)));
    return Did::Run;
}
namespace {
Did xSeed(Call& c) {  // another state for random; the one that it had
    const long long was = static_cast<long long>(c.m.seed);
    if (c.n > 0 && c.pos[0].whole()) c.m.seed = static_cast<std::uint64_t>(c.pos[0].i);
    return c.give(Value::of(was));
}
Did xTyped(Call& c) {  // (how many letters at most, -1: a line; whether to wait for them; whether the terminal shows them): what was typed, or None
    const long long most     = c.whole(0, nullptr, -1);
    const bool      terminal = !c.m.system || c.m.system->feed(c.m);  // (what is typed there shows; what comes through a pipe does not)
    size_t          end      = most < 0 ? c.m.typed.find('\n') : std::min(static_cast<size_t>(most), c.m.typed.size());
    if (end == std::string::npos || (most > 0 && end == 0)) {
        if (c.m.typedOver || c.m.typedEnd) {  // the rest, and then nothing: it is at its end (after Ctrl+D at a terminal: for this once)
            c.m.typedEnd = false;
            const std::string rest = c.m.typed;
            c.m.typed.clear();
            return c.give(c.m.str(rest));
        }
        if (!c.yes(1, nullptr, true)) return c.nothing();
        if (c.m.system) return c.m.system->park(c.f), Did::Again;  // (whoever gives it a line wakes it)
        return waits(c.m, c.f, kForever), Did::Again;
    }
    const std::string s = c.m.typed.substr(0, most < 0 ? end + 1 : end);
    c.m.typed.erase(0, s.size());
    if (!c.yes(2, nullptr, true)) {  // (a password, or a key for a program that fills the screen)
    } else if (c.m.system && terminal) c.m.system->echo(s);
    else if (!c.m.system) c.m.print(s);
    return c.give(c.m.str(s));
}
Did xWaiting(Call& c) {
    if (c.m.system) c.m.system->feed(c.m);
    return c.give(Value::of(static_cast<long long>(c.m.typed.size())));
}
Did xArgv(Call& c) {  // what the program was started with
    std::vector<Value> all;
    for (const std::string& s : c.m.started) all.push_back(c.m.str(s));
    if (all.empty()) all.push_back(c.m.str("main.py"));
    return c.give(c.m.list(std::move(all)));
}
Did xPid(Call& c) { return c.give(Value::of(c.m.pid ? c.m.pid : 1289)); }
Did xEnviron(Call& c) {  // what the program was given by whoever started it: "NAME=value"
    std::vector<Value>        all;
    const System::Task* const me = c.m.system ? c.m.system->of(c.m) : nullptr;
    if (me && !me->env.empty()) {
        for (const auto& e : me->env) all.push_back(c.m.str(e.first + "=" + e.second));
    } else {
        for (const char* const e : {"HOME=/home/pi", "USER=pi", "LOGNAME=pi", "SHELL=/bin/bash", "LANG=en_GB.UTF-8", "PWD=/home/pi", "TERM=linux",
                                    "PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin:/usr/local/games:/usr/games"})
            all.push_back(c.m.str(e));
    }
    return c.give(c.m.list(std::move(all)));
}
Did xRoot(Call& c) { return c.give(Value::of(c.m.asRoot)); }  // it was started with sudo
Did xEnded(Call& c) { return c.give(Value::of(c.m.typedOver && c.m.typed.empty())); }  // nothing more comes to read
Did xBig(Call& c) { return c.give(Value::of(c.m.language == Language::Python)); }
Did xListed(Call& c) { return c.give(c.m.str(c.m.traced ? c.m.listedAs : std::string())); }  // where the program lies, if the lab's Linux has started it
Did xTakes(Call& c) { return c.give(Value::of(c.n > 0 && c.m.takes(c.pos[0]) > 0)); }  // a function that must be given something
Did xLine(Call& c) { return c.give(Value::of(c.f.line % Machine::kFile)); }
Did xTrace(Call& c) { return c.give(c.m.str(c.m.trace(c.m.lately))); }
Did xLost(Call& c) {  // a task has ended with an exception, and nobody has asked for it
    if (c.n < 2) return needs(c, "a name and an exception are needed");
    const bool big = c.m.language == Language::Python;
    c.m.print((big ? "Task exception was never retrieved\nfuture: <Task finished name=" + c.m.repr(c.pos[0]) + " exception=" + c.m.repr(c.pos[1]) + ">\n" : std::string("Task exception wasn't retrieved\nfuture: <Task>\n")) +
              c.m.trace(c.pos[1]));
    return c.nothing();
}
Did xAttrs(Call& c) {
    const auto* const from = c.n > 0 ? attrsOf(c.pos[0]) : nullptr;
    if (!from) return needs(c, "an object or a class is needed");
    std::vector<Value> all;
    for (const auto& [k, v] : std::vector<std::pair<int, Value>>(*from)) all.push_back(c.m.list({c.m.str(c.m.nameOf(k)), v}, Sort::Tuple));
    return c.give(c.m.list(std::move(all)));
}
Did xBases(Call& c) {
    std::vector<Value> all;
    if (c.n > 0)
        for (Class* k : lineOf(c.pos[0])) all.push_back(Value::of(static_cast<Object*>(k)));
    return c.give(c.m.list(std::move(all)));
}
Did xPut(Call& c) {  // past every __setattr__
    auto* const to = c.n > 2 && c.pos[1].is(Sort::Str) ? attrsOf(c.pos[0]) : nullptr;
    if (!to) return needs(c, "an object, a name and a value are needed");
    const int  k  = c.m.name(static_cast<Str*>(c.pos[1].o)->s);
    const auto it = std::find_if(to->begin(), to->end(), [k](const auto& a) { return a.first == k; });
    if (it != to->end()) it->second = c.pos[2];
    else to->emplace_back(k, c.pos[2]);
    return c.nothing();
}
Did xDrop(Call& c) {
    auto* const from = c.n > 1 && c.pos[1].is(Sort::Str) ? attrsOf(c.pos[0]) : nullptr;
    if (!from) return needs(c, "an object and a name are needed");
    const int k = c.m.name(static_cast<Str*>(c.pos[1].o)->s);
    from->erase(std::remove_if(from->begin(), from->end(), [k](const auto& a) { return a.first == k; }), from->end());
    return c.nothing();
}
Did xBound(Call& c) {  // a function that is given a certain object first
    if (c.n < 2) return needs(c, "a function and an object are needed");
    Bound* const b = c.m.make<Bound>();
    c.out          = Value::of(static_cast<Object*>(b));
    b->fn = c.pos[0], b->self = c.pos[1];
    return Did::Done;
}
// Of a function: it has still to be written by a class that is made from this one. Of a class: abc.ABC, where that counts.
Did xAbstract(Call& c) {
    if (c.n < 1) return needs(c, "a function is needed");
    if (c.pos[0].is(Sort::Class)) return c.m.abstract = c.pos[0], c.give(c.pos[0]);
    const Value to = c.pos[0].is(Sort::Special) ? static_cast<Special*>(c.pos[0].o)->get : c.pos[0];
    if (to.is(Sort::Func)) {
        auto& attrs = static_cast<Func*>(to.o)->attrs;
        attrs.emplace_back(c.m.name("__isabstractmethod__"), Value());
        attrs.back().second = Value::of(true);
    }
    return c.give(c.pos[0]);
}
Did xType(Call& c) { return c.n < 1 || !c.pos[0].is(Sort::Str) ? needs(c, "the name of a type is needed") : c.give(c.m.kind(static_cast<Str*>(c.pos[0].o)->s)); }
Did xBare(Call& c) {  // an object without its __init__
    if (c.n < 1 || !c.pos[0].is(Sort::Class)) return needs(c, "a class is needed");
    Instance* const x = c.m.make<Instance>();
    x->cls            = c.pos[0];
    return c.give(Value::of(static_cast<Object*>(x)));
}
Did xTwin(Call& c) {
    if (c.n < 1 || !c.pos[0].is(Sort::Instance)) return c.give(c.n > 0 ? c.pos[0] : Value::none());
    Instance* const x = c.m.make<Instance>();
    c.out             = Value::of(static_cast<Object*>(x));
    x->cls = static_cast<Instance*>(c.pos[0].o)->cls, x->attrs = static_cast<Instance*>(c.pos[0].o)->attrs;
    return Did::Done;
}
Did xNamed(Call& c) {
    if (c.n < 2 || !c.pos[0].is(Sort::Class) || !c.pos[1].is(Sort::Str)) return needs(c, "a class and a name are needed");
    static_cast<Class*>(c.pos[0].o)->name = static_cast<Str*>(c.pos[1].o)->s;
    return c.give(c.pos[0]);
}
Did xNameOf(Call& c) {  // of a function or a class; "" if it has none
    const Value* v = c.n > 0 ? &c.pos[0] : nullptr;
    if (v && v->is(Sort::Bound)) v = &static_cast<Bound*>(v->o)->fn;
    if (v && v->is(Sort::Class)) return c.give(c.m.str(static_cast<Class*>(v->o)->name));
    if (v && v->is(Sort::Native)) return c.give(c.m.str(static_cast<Native*>(v->o)->name));
    if (!v || !v->is(Sort::Func)) return c.give(c.m.str(""));
    const std::string& s = c.m.program.code[static_cast<size_t>(static_cast<Func*>(v->o)->code)].name;
    return c.give(c.m.str(s.substr(s.rfind('.') + 1)));
}
Did xAtEnd(Call& c) {  // (what to call, or None: no longer; the function that it stands for)
    if (c.n < 2) return needs(c, "a function is needed");
    auto& all = c.m.lastly;
    if (c.pos[0].isNone()) all.erase(std::remove_if(all.begin(), all.end(), [&c](const auto& k) { return c.m.equal(k.second, c.pos[1]); }), all.end());
    else all.emplace_back(c.pos[0], c.pos[1]);
    return c.nothing();
}
Did xIsFunction(Call& c) { return c.give(Value::of(c.n > 0 && (c.pos[0].is(Sort::Func) || c.pos[0].is(Sort::Native) || c.pos[0].is(Sort::Special) || c.pos[0].is(Sort::Class)))); }

// ---- Rows of a CSV file
char letterOf(const Call& c, int k) { return c.n > k && c.pos[k].is(Sort::Str) && !static_cast<Str*>(c.pos[k].o)->s.empty() ? static_cast<Str*>(c.pos[k].o)->s[0] : '\0'; }
Did xSplit(Call& c) {  // (line, delimiter, quote, whether blanks after a delimiter do not count); None: a quote is still open
    if (c.n < 3 || !c.pos[0].is(Sort::Str)) return needs(c, "iterator should return strings, not " + std::string(c.n > 0 ? c.m.typeName(c.pos[0]) : "nothing") + " (the file should be opened in text mode)");
    const std::string& s     = static_cast<Str*>(c.pos[0].o)->s;
    const char         comma = letterOf(c, 1), quote = letterOf(c, 2);
    const bool         skip  = c.n > 3 && c.m.truth(c.pos[3]);
    std::vector<Value> row;
    std::string        x;
    bool               open = false, begun = false, any = false;
    c.m.toil(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        const char k = s[i];
        if (open) {
            if (k != quote) x += k;
            else if (i + 1 < s.size() && s[i + 1] == quote) x += k, ++i;
            else open = false;
            continue;
        }
        if (k == '\n' || k == '\r') break;
        any = true;
        if (k == comma) row.push_back(c.m.str(x)), x.clear(), begun = false;
        else if (quote && k == quote && !begun) open = begun = true;
        else if (!(skip && k == ' ' && !begun)) x += k, begun = true;
    }
    if (open) return c.nothing();
    if (any) row.push_back(c.m.str(x));
    return c.give(c.m.list(std::move(row)));
}
Did xJoin(Call& c) {  // (row, delimiter, quote, which of them get quotes: 0 those that need them, 1 all, 2 all that are no numbers, 3 none)
    std::vector<Value> row;
    if (c.n < 4 || !c.m.iterate(c.pos[0], row)) return c.n < 4 ? needs(c, "a row is needed") : Did::Raise;
    const char      comma = letterOf(c, 1), quote = letterOf(c, 2);
    const long long how   = c.pos[3].i;
    std::string     s, one;
    for (size_t k = 0; k < row.size(); ++k) {
        if (k > 0) s += comma;
        one.clear();
        if (!row[k].isNone() && !c.m.words(c.f, row[k], one)) return Did::Raise;
        const bool needed = one.find_first_of(std::string{comma, quote, '\r', '\n'}) != std::string::npos || (one.empty() && row.size() == 1);
        if (!quote || how == 3 || !(how == 1 || needed || (how == 2 && !row[k].number()))) {
            s += one;
            continue;
        }
        s += quote;
        for (char x : one) s += x == quote ? std::string(2, quote) : std::string(1, x);
        s += quote;
    }
    return c.give(c.m.str(s));
}

// chars(bytes, room=0): the char array in which a sketch finds such a text: its numbers, a 0 at the end, and so many free places.
Did xChars(Call& c) {
    std::string s;
    if (!bytesIn(c, c.pos[0], s, "bytes")) return Did::Raise;
    const long long room = std::clamp(c.whole(1, nullptr, 0), 0ll, 100000ll);
    std::vector<Value> all;
    all.reserve(s.size() + 1 + static_cast<size_t>(room));
    for (const char k : s) all.push_back(Value::of(static_cast<int>(static_cast<signed char>(k))));
    all.resize(s.size() + 1 + static_cast<size_t>(room), Value::of(0));
    c.m.toil(s.size());
    const Value v = c.m.list(std::move(all));
    static_cast<List*>(v.o)->fixed = true;
    return c.give(v);
}

// _core.hints(cls): the names that this class itself says the types of.
Did xHints(Call& c) {
    std::vector<Value> all;
    if (c.n == 1 && c.pos[0].is(Sort::Class) && static_cast<Class*>(c.pos[0].o)->hints.is(Sort::Dict))
        for (const auto& x : static_cast<Dict*>(static_cast<Class*>(c.pos[0].o)->hints.o)->v) all.push_back(x.first);
    return c.give(c.m.list(std::move(all), Sort::Tuple));
}
const std::vector<Entry> kCore = {{"kind", xKind, 0, 0}, {"hints", xHints, 0, 0}, {"chars", xChars, 0, 0}, {"coroutine", xCoroutine, 0, 0}, {"big", xBig, 0, 0}, {"line", xLine, 0, 0}, {"trace", xTrace, 0, 0}, {"lost", xLost, 0, 0}, {"attrs", xAttrs, 0, 0},
                                  {"bases", xBases, 0, 0}, {"put", xPut, 0, 0}, {"drop", xDrop, 0, 0}, {"bare", xBare, 0, 0}, {"bound", xBound, 0, 0}, {"abstract", xAbstract, 0, 0}, {"type", xType, 0, 0}, {"twin", xTwin, 0, 0}, {"named", xNamed, 0, 0}, {"isfunction", xIsFunction, 0, 0},
                                  {"split", xSplit, 0, 0}, {"join", xJoin, 0, 0}, {"takes", xTakes, 0, 0}, {"nameof", xNameOf, 0, 0}, {"atend", xAtEnd, 0, 0}, {"board", xBoard, 0, 0},
                                  {"seed", xSeed, 0, 0}, {"module", importNamed, 0, 0}, {"typed", xTyped, 0, 0}, {"waiting", xWaiting, 0, 0}, {"clock", xClock, 0, 0}, {"argv", xArgv, 0, 0}, {"pid", xPid, 0, 0}, {"environ", xEnviron, 0, 0}, {"root", xRoot, 0, 0},
                                  {"ended", xEnded, 0, 0}, {"listed", xListed, 0, 0}};

}  // namespace

const std::vector<Entry>& coreEntries() { return kCore; }

const std::string* Machine::outsideWords(const Value& e) const {
    if (outer && e.is(Sort::Instance))
        for (const auto& [n, v] : static_cast<Instance*>(e.o)->attrs)
            if (v.is(Sort::Str) && nameOf(n) == kTold) return &static_cast<Str*>(v.o)->s;
    return nullptr;
}

// An exception as Python shows it, with the place where it was raised.
std::string Machine::trace(const Value& e) const {
    if (!e.is(Sort::Instance)) return "NoneType: None\n";
    if (const std::string* const s = outsideWords(e)) return *s;
    std::string s;
    if (const Instance& x = *static_cast<Instance*>(e.o); x.line > 0) {
        const std::string in = x.code >= 0 && x.code < static_cast<int>(program.code.size()) ? program.code[static_cast<size_t>(x.code)].name : "";
        const int         of = x.line / kFile;
        s = "Traceback (most recent call last):\n  File \"" + (of > 0 && of <= static_cast<int>(sources.size()) ? sources[static_cast<size_t>(of - 1)] : std::string("main.py")) + "\", line " + std::to_string(x.line % kFile) +
            ", in " + (in.empty() || in == "the program" ? "<module>" : in.substr(in.rfind('.') + 1)) + "\n";
    }
    const std::string text = show(e);
    return s + typeName(e) + (text.empty() ? "" : ": " + text) + "\n";
}

// The way to an exception that is raised for the first time: every function that is under way, with the line that it is at.
// (A library's functions have no lines: the line that uses them stands for them.)
void Machine::tracks(const Fiber& f, const Object* of) {
    trailOf = of, trail.clear();
    for (const Frame& fr : f.frames) {
        const Code& code = program.code[static_cast<size_t>(fr.code)];
        if (const int at = fr.pc > 0 && fr.pc <= static_cast<int>(code.lines.size()) ? code.lines[static_cast<size_t>(fr.pc) - 1] : 0; at > 0) trail.emplace_back(fr.code, at);
    }
}
// The same as Python shows it for a program that the exception ends, without the marks under the place in each line:
// Python leaves them out too when it does not know the columns.
std::string Machine::wayTo(const Value& e, int line) const {
    std::vector<std::pair<int, int>> steps;
    if (e.o && e.o == trailOf) steps = trail;
    if (steps.empty()) steps.emplace_back(e.is(Sort::Instance) ? static_cast<Instance*>(e.o)->code : -1, line);
    std::string s = "Traceback (most recent call last):\n";
    for (const auto& [code, at] : steps) {
        const int         of   = at / kFile;
        const std::string file = of > 0 && of <= static_cast<int>(sources.size()) ? sources[static_cast<size_t>(of) - 1] : std::string();
        std::string       in   = code >= 0 && code < static_cast<int>(program.code.size()) ? program.code[static_cast<size_t>(code)].name : std::string();
        std::string       stem = file.substr(file.rfind('/') == std::string::npos ? 0 : file.rfind('/') + 1);
        if (stem.size() > 3 && stem.compare(stem.size() - 3, 3, ".py") == 0) stem.erase(stem.size() - 3);
        if (in.empty() || in == "the program" || (!file.empty() && in == stem)) in = "<module>";
        s += "  File \"" + (file.empty() ? listedAs : file[0] == '/' || file[0] == '<' ? file : "/home/pi/" + file) + "\", line " + std::to_string(at % kFile) + ", in " + in.substr(in.rfind('.') + 1) + "\n";
        const std::string* const text = file.empty() ? &listing : fileNamed(*this, file[0] == '/' ? file : "/home/pi/" + file);  // (wherever the program works now)
        if (const std::string row = text ? lineOf(*text, at % kFile) : std::string(); !row.empty()) s += "    " + row + "\n";
    }
    return s;
}
std::string lineOf(const std::string& text, int n) {
    size_t from = 0;
    for (int k = 1; k < n && from != std::string::npos; ++k) from = text.find('\n', from) == std::string::npos ? std::string::npos : text.find('\n', from) + 1;
    if (from == std::string::npos || from >= text.size()) return std::string();
    std::string row = text.substr(from, text.find('\n', from) == std::string::npos ? std::string::npos : text.find('\n', from) - from);
    row.erase(0, row.find_first_not_of(" \t") == std::string::npos ? row.size() : row.find_first_not_of(" \t"));
    while (!row.empty() && (row.back() == ' ' || row.back() == '\t' || row.back() == '\r')) row.pop_back();
    return row;
}

}  // namespace ckt
