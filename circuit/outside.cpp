// =============================================================================
//  circuit/outside.cpp  -  a program that runs outside the lab (see outside.hpp)
// =============================================================================
//  Messages are values as Python itself writes them (its module marshal, version 2).
//  What that has no way for is a tuple that begins with "...": then comes a number
//  that says what it is.
//
//  From outside:  (what, strand, time, cycles, line, more ...)
//  An answer:     (strand, it went well, time, plain, value, [(which argument, what is in it now) ...] or None)
//  An event:      (what, more ...)
//
//  A strand is a thread outside, or a call of one of the program's functions that the
//  lab has made; each has a fiber of the machine.
// =============================================================================
#include "air.hpp"
#include "arrays.hpp"
#include "machine.hpp"
#include "minds.hpp"
#include "outside.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace ckt {

namespace {

enum Said { sHello, sCall, sGet, sSet, sImport, sHelp, sPrint, sBegin, sLives, sEnd, sWait, sWake, sDone, sOver, sGone, sKnows, sStopped, sNets };
enum Event { eCall, eStop, eForget, eLook, eNets };
// What stands after "..."
enum Mark { kThing, kFunction, kBuffer, kList, kMethod, kFault, kArray, kKind };

constexpr double kIdle  = 3e-3;    // s outside: a thread that has not computed for so long waits for something else
constexpr double kAhead = 0.05;    // s: while it waits for something of this computer's, a second here is a second in the circuit; so much may be missing
constexpr double kBirth = 60.0;    // s outside: that a Python may take until it says something (its first start on a busy computer can take half a minute)
constexpr int    kDeep  = 60;
constexpr std::uint64_t kSpare = 1000000;  // cycles: what it takes a thread to hand over a message does not count, and is not known exactly

struct Broken {};  // a message that makes no sense

// ---- Writing -------------------------------------------------------------------------------------------------------------
void put32(std::string& to, long long n) {
    for (int k = 0; k < 4; ++k) to += static_cast<char>((n >> (8 * k)) & 255);
}
void putInt(std::string& to, long long n) {
    if (n >= -2147483647 && n <= 2147483647) return to += 'i', put32(to, n);
    std::uint64_t      x = n < 0 ? 0 - static_cast<std::uint64_t>(n) : static_cast<std::uint64_t>(n);
    std::string        digits;
    int                count = 0;
    for (; x; x >>= 15, ++count) digits += static_cast<char>(x & 255), digits += static_cast<char>((x >> 8) & 127);
    to += 'l', put32(to, n < 0 ? -count : count), to += digits;
}
void putReal(std::string& to, double x) {
    char b[8];
    std::memcpy(b, &x, 8);
    to += 'g', to.append(b, 8);
}
// (A text that is not UTF-8 would not get through.)
std::string proper(const std::string& s) {
    std::string r;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        const size_t        n = c < 0x80 ? 1 : c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
        bool                good = n > 0 && i + n <= s.size();
        for (size_t k = 1; good && k < n; ++k) good = (static_cast<unsigned char>(s[i + k]) & 0xC0) == 0x80;
        const unsigned char d = good && n > 1 ? static_cast<unsigned char>(s[i + 1]) : 0;
        if (good && ((c == 0xE0 && d < 0xA0) || (c == 0xF0 && d < 0x90) || (c == 0xF4 && d > 0x8F))) good = false;
        if (good) r.append(s, i, n), i += n;
        else r += '?', ++i;
    }
    return r;
}
void putText(std::string& to, const std::string& s) {
    const std::string t = proper(s);
    to += 'u', put32(to, static_cast<long long>(t.size())), to += t;
}
void putBytes(std::string& to, const std::string& s) { to += 's', put32(to, static_cast<long long>(s.size())), to += s; }
void putTuple(std::string& to, int n) { to += '(', put32(to, n); }
void putMark(std::string& to, Mark what, int more) { putTuple(to, more + 2), to += '.', putInt(to, what); }

// ---- What the machine keeps for the program outside ------------------------------------------------------------------------------
struct Held {
    Value     v;
    long long sent = 0;  // so many times it was named to the program
};
struct Item {  // something that a thread wants
    int                what = 0;
    double             at   = 0.0;
    int                line = 0;
    bool               asks = false;  // it waits for the answer
    bool               stops = false; // which is that somebody has pressed Stop
    std::vector<Value> with;
    std::vector<std::pair<Value, std::string>> lent;  // what it may change, and how that was before
};
struct Strand {
    long long     id     = 0;
    long long     thread = 0;        // the system's number of it; 0: not known yet
    Fiber*        fiber  = nullptr;
    bool          runs   = true;     // outside. If not, it waits for an answer
    bool          idle   = false;    // it runs, but does not compute: it waits for something that the lab knows nothing of
    bool          woken  = false;    // another thread has let it go on
    double        known  = 0.0;      // the circuit's time when it was last heard of ...
    std::uint64_t cycles = 0;        // ... and what it had computed up to then
    std::uint64_t seen   = 0, last = 0;
    std::uint64_t extra  = 0, all  = 0;  // cycles of threads that it waits for; those of the whole process when it last moved
    double        moved  = 0.0;      // the time outside when it was last seen to compute
    std::deque<Item> items;
    std::string   answer;            // that it gets when the circuit has got to
    double        due    = kForever; // this time
};
struct CallOut {  // of a function of the program
    Fiber* by   = nullptr;
    bool   done = false, fine = false;
    Value  result;
};

const char* const kHelp = R"(
from time import sleep as _sleep
from signal import pause as _pause
def _item(o, k):
    return o[k]
def _put(o, k, v):
    o[k] = v
def _cut(o, k):
    del o[k]
def _has(o, k):
    return k in o
def _same(a, b):
    return a == b
_ops = {"add": lambda a, b: a + b, "sub": lambda a, b: a - b, "mul": lambda a, b: a * b, "truediv": lambda a, b: a / b, "floordiv": lambda a, b: a // b,
        "mod": lambda a, b: a % b, "pow": lambda a, b: a ** b, "matmul": lambda a, b: a @ b, "and": lambda a, b: a & b, "or": lambda a, b: a | b,
        "xor": lambda a, b: a ^ b, "lshift": lambda a, b: a << b, "rshift": lambda a, b: a >> b, "lt": lambda a, b: a < b, "le": lambda a, b: a <= b,
        "gt": lambda a, b: a > b, "ge": lambda a, b: a >= b, "eq": lambda a, b: a == b, "ne": lambda a, b: a != b,
        "neg": lambda a, b: -a, "invert": lambda a, b: ~a, "abs": lambda a, b: abs(a)}
def _op(name, a, b):
    return _ops[name](a, b)
def _dots():
    return ...
def _fill(o, a):
    o.array[...] = a
class _Row:
    def __init__(self, more):
        self.more = more
    def __iter__(self):
        return self
    def __next__(self):
        r = self.more()
        if r is None:
            raise StopIteration
        return r[0]
class _Far:
    def __init__(self, write):
        self.write = write
    def flush(self):
        pass
def _enter(o):
    return o.__enter__()
def _leave(o):
    return o.__exit__(None, None, None)
def _read(path, mode):
    with open(path, mode) as f:
        return f.read()
def _list(path):
    import os
    return os.listdir(path)
def _there(path, what):
    import os.path
    return (os.path.exists, os.path.isfile, os.path.isdir)[what](path)
def _glob(pattern):
    import glob
    return glob.glob(pattern)
def _shell(line, shell):
    import _shell
    return _shell.run(line, shell)
)";

class Outside : public Runner, public Outer {
public:
    Machine m;  // (the first one here: it goes after all the values below)
    Outside(std::string text, Files files, PinHost& pins, const Pace& pace, const Abode& like, Outdoors& doors, int part)
        : m(pins, paced(pace, like), Language::Python), text_(std::move(text)), files_(std::move(files)), like_(like), doors_(doors), part_(part) {
        ScriptError none;
        compilePython(kHelp, m, none);
        m.outer = this;
        m.files = files_, m.disk->room = 64000000;  // (what the lab's libraries write goes into the program's folder: see letters())
    }
    ~Outside() override {
        link_.reset();
        m.outer = nullptr;
    }

    // ---- For the computer
    void start(double t) override {
        link_.reset();
        strands_.clear(), held_.clear(), free_.clear(), places_.clear(), calls_.clear(), functions_.clear(), knows_.clear(), nets_.clear();
        m.disk->written.clear(), m.windows.hide();
        lent_ = 0, numbers_ = 0, slow_ = 0.0, held_up_ = ended_ = stopping_ = answers_ = arrays_ = last_ = false;
        m.start(t);
        Fiber& f = *m.fibers.front();
        f.outer = true;
        m.run(m.began + 1.0);  // (that only makes the functions above)
        f.idle = true, f.clock = m.began, f.stack.clear();
        m.globals[static_cast<size_t>(m.name("_names"))] = Value::of(static_cast<Object*>(m.make<Native>(names, "names")));
        m.globals[static_cast<size_t>(m.name("_last"))]  = Value::of(static_cast<Object*>(m.make<Native>(lasts, "last")));
        settled_ = m.began;
        Strand s;
        s.fiber = &f, s.known = m.began;
        strands_.push_back(std::move(s));
        link_ = doors_.open(part_, text_, files_, like_);
        if (!link_) return m.die(0, "this computer's Python could not be started");
        born_ = link_->now();
        strands_.front().moved = born_;
    }
    void   begins(double budget) override { patience_ = std::min(0.4 * budget, 4e-3), m.patience = kShare * budget; }
    double run(double until) override {
        held_up_ = m.busy = false;
        if (m.over || !link_) return kForever;
        try {
            return goOn(until);
        } catch (const Trouble& t) {
            m.die(0, t.text);
        } catch (const Full& t) {
            m.die(0, t.text);
        } catch (const Broken&) {
            m.die(0, "its Python has said something that makes no sense");
        } catch (const std::bad_alloc&) {
            m.die(0, "MemoryError: there is no memory left");
        }
        link_.reset();
        return kForever;
    }
    double clock() const override { return m.over || !link_ ? kForever : std::min({m.clock(), due(), horizon()}); }
    bool   behind() const override { return held_up_ || m.busy; }
    bool   halts() const override { return held_up_ || m.busy; }  // (a pin that it changes then must not change later in the circuit)
    void   interrupt() override {
        if (m.over || !link_) return;
        Strand& s = strands_.front();
        if (!s.runs && !ended_) {  // the lab is just doing something for it, or it sleeps
            if (s.items.size() > 1) return void(s.items.back().stops = true);  // (what it has said before comes first)
            Fiber& f = *s.fiber;
            f.bits.clear(), f.chat.reset(), f.chore.reset();
            f.stage = 0, f.parked = -1.0;
            if (Value stopped = m.exception("KeyboardInterrupt", ""); !answers_ && !f.idle && !f.handlers.empty() && m.raise(f, stopped))  // a server of the lab's closes its door and comes back
                return void(f.clock = std::min(f.clock, std::max(settled_, s.known)));
            f.frames.clear(), f.stack.clear(), f.handlers.clear();
            f.idle  = true;
            f.clock = std::max(settled_, s.known);
            if (s.items.empty()) s.items.push_back({sHelp, f.clock, 0, true, false, {}, {}});
            m.thrown_ = m.exception("KeyboardInterrupt", "");
            answered(f, false);
        } else {
            std::string e;
            putTuple(e, 1), putInt(e, eStop);
            link_->send(e, true);
            stopping_ = true;
        }
    }
    void type(const std::string& text) override { m.typed += text; }
    void stir(double at) override { m.stir(at); }
    bool ended() const override { return m.over; }
    int  at() const override { return line_; }
    const ScriptError& wrong() const override { return m.mistake; }
    const std::string& said() const override { return m.out; }
    long long          saidInAll() const override { return m.printed; }
    Windows*           windows() override { return &m.windows; }
    std::vector<std::shared_ptr<Mind>> minds() const override {
        netted_ = true;
        std::vector<std::shared_ptr<Mind>> all = m.mindsNow();
        for (const auto& [number, mind] : nets_) all.push_back(mind);
        return all;
    }
    void               goesOn(const std::string& was, long long inAll) override { m.out = was, m.printed = inAll; }
    std::vector<std::pair<std::string, std::string>> knows() const override {
        looked_ = true;
        return knows_;
    }

    // ---- For the machine
    void answered(Fiber& f, bool fine) override {
        const auto at = std::find_if(strands_.begin(), strands_.end(), [&f](const Strand& s) { return s.fiber == &f; });
        if (at == strands_.end() || at->items.empty()) return;
        Strand&    s = *at;
        const Item i = std::move(s.items.front());
        s.items.pop_front();
        const Value result = fine ? (f.stack.empty() ? Value::none() : f.stack.back()) : std::move(m.thrown_);
        f.stack.clear(), f.frames.clear(), f.handlers.clear();
        m.thrown_ = Value();
        if (i.asks) {
            std::string value, a;
            bool        plain = true;
            try {
                fine ? write(value, result, plain, 0, i.what == sGet && !i.with.empty() ? &i.with[0] : nullptr) : fault(value, result, plain);
            } catch (const Trouble& t) {
                value.clear(), plain = false, fine = false;
                fault(value, m.exception(t.cls, t.text), plain);
            }
            const std::string files = letters();
            putTuple(a, files.empty() ? 6 : 7), putInt(a, s.id), a += fine ? 'T' : 'F', putReal(a, f.clock), a += plain ? 'T' : 'F', a += value;
            std::string changes;
            int         many = 0;
            for (size_t k = 0; k < i.lent.size(); ++k) {
                std::string now;
                bool        flat = true;
                contents(now, i.lent[k].first, flat);
                if (now != i.lent[k].second && flat) ++many, putTuple(changes, 2), putInt(changes, static_cast<long long>(k)), changes += now;
            }
            if (many) a += '[', put32(a, many), a += changes;
            else a += 'N';
            a += files;
            s.answer = std::move(a), s.due = f.clock;
            // With nobody else there that could do something before, it need not wait until the circuit has got there. (But
            // somebody may press Stop while it sleeps.)
            if (strands_.size() == 1 && lent_ == 0 && f.clock < settled_ + 0.05) hand(s);
        } else if (i.what == sEnd || i.what == sDone) {
            f.done = true;  // (the machine forgets it)
            strands_.erase(at);
            return;
        }
        if (!s.items.empty()) begin(s);
    }
    void forgotten(Gadget& g) override {
        --lent_;
        if (!link_) return;
        std::string e;
        putTuple(e, 2), putInt(e, eForget), putInt(e, static_cast<long long>(g.num[0]));
        link_->send(e, true);
    }
    // The lab calls a function of the program.
    Did call(Call& c) {
        Fiber& f = c.f;
        if (f.stage == 0) {
            const long long id = --numbers_;
            Fiber* const    g  = m.spawn(Value::none(), {}, f.clock);
            if (!g) return c.raise("RuntimeError", "can't start another thread: there are too many");
            g->frames.clear(), g->stack.clear(), g->outer = g->idle = true;
            g->number = f.number, g->handle = f.handle;  // (it is the same thread: what is kept for each of them has to be found)
            Strand s;
            s.id = id, s.fiber = g, s.known = f.clock, s.moved = link_->now();
            strands_.push_back(std::move(s));
            calls_[id].by = &f;
            std::string e, with;
            bool        plain = true;
            with += '(', put32(with, c.n);
            for (int k = 0; k < c.n; ++k) write(with, c.pos[k], plain, 0);
            if (c.names && !c.names->empty()) {
                with += '{';
                for (size_t k = 0; k < c.names->size(); ++k) putText(with, m.nameOf((*c.names)[k])), write(with, c.pos[static_cast<size_t>(c.n) + k], plain, 0);
                with += '0';
            } else {
                with += 'N';
            }
            putTuple(e, 7), putInt(e, eCall), putInt(e, id), putReal(e, f.clock), putInt(e, static_cast<long long>(static_cast<Gadget*>(c.self.o)->num[0])), e += plain ? 'T' : 'F', e += with;
            link_->send(e, true);
            f.bits = {static_cast<int>(id)}, f.stage = 1;
        }
        const auto it = calls_.find(f.bits.empty() ? 0 : f.bits[0]);
        if (it == calls_.end()) return f.stage = 0, c.nothing();
        if (!it->second.done) return ckt::waits(m, f, kForever), Did::Again;
        const CallOut r = it->second;
        calls_.erase(it);
        f.stage = 0, f.bits.clear();
        if (r.fine) return c.give(r.result);
        m.thrown_ = r.result;
        return Did::Raise;
    }
    // A thread waits for another one, for so many seconds at most.
    Did rest(Call& c) {
        Strand* s = strandOf(c.f);
        if (!s) return c.nothing();
        const double most = c.n > 0 && c.pos[0].number() ? c.pos[0].real() : kForever;
        if (c.f.stage == 0) c.f.stage = 1, c.f.since = c.f.clock;
        if (!s->woken && !ckt::waits(m, c.f, c.f.since + most)) return Did::Again;
        c.f.stage = 0;
        return c.give(Value::of(std::exchange(s->woken, false)));
    }
    Did wake(Call& c) {
        for (Strand& s : strands_) {
            if (c.n < 1 || !c.pos[0].whole() || s.id != c.pos[0].i) continue;
            s.woken = true;
            if (!s.fiber->idle && s.fiber->stage == 1) s.fiber->clock = std::max(s.fiber->since, c.f.clock);
        }
        return c.nothing();
    }
    Did starts(Call& c) {  // one more thread
        Fiber* const g = m.spawn(Value::none(), {}, c.f.clock);
        if (!g) return c.raise("RuntimeError", "can't start new thread");
        g->frames.clear(), g->stack.clear(), g->outer = g->idle = true;
        for (Strand& s : strands_) {
            if (s.id != c.pos[0].i) continue;
            s.fiber = g;
            if (!s.items.empty()) begin(s);
        }
        return c.nothing();
    }
    Did done(Call& c) {  // a function that the lab has called: number, whether it went well, what it gave
        const auto it = calls_.find(c.pos[0].i);
        if (it == calls_.end()) return c.nothing();
        CallOut& r = it->second;
        r.done = true, r.fine = m.truth(c.pos[1]);
        r.result = r.fine ? c.pos[2] : raised(c.pos[2]);
        for (const auto& f : m.fibers)
            if (f.get() == r.by && !f->done && f->stage == 1) f->clock = std::max(c.f.clock, 0.0);
        return c.nothing();
    }
    // What such a function has raised: (its class, or it itself if it was the lab's; what it was given; its number outside; how Python there
    // shows it). The last two it keeps, under names that no program can write.
    Value raised(const Value& told) {
        const List* const l = told.is(Sort::Tuple) ? static_cast<List*>(told.o) : nullptr;
        if (!l || l->v.size() != 4 || !l->v[1].is(Sort::Tuple) || !l->v[2].whole() || !l->v[3].is(Sort::Str)) throw Broken{};
        Value e = l->v[0];
        if (!e.is(Sort::Instance)) {
            const Value cls = l->v[0];
            e = m.exception(cls.is(Sort::Str) ? static_cast<Str*>(cls.o)->s.c_str() : "Exception", "");
            if (cls.is(Sort::Class)) static_cast<Instance*>(e.o)->cls = cls;
            for (auto& [n, a] : static_cast<Instance*>(e.o)->attrs)
                if (m.nameOf(n) == "args") a = l->v[1];
        }
        auto& all = static_cast<Instance*>(e.o)->attrs;
        for (const auto& [name, v] : {std::pair<const char*, Value>(Machine::kAbroad, l->v[2]), std::pair<const char*, Value>(Machine::kTold, l->v[3])}) {
            const int  id = m.name(name);
            const auto at = std::find_if(all.begin(), all.end(), [id](const auto& a) { return a.first == id; });
            if (at != all.end()) at->second = v;
            else all.emplace_back(id, v);
        }
        return e;
    }
    Did over(Call& c) {  // file, line, what was wrong; or nothing
        const int         line = static_cast<int>(c.whole(1, nullptr, 0));
        const std::string file = c.pos[0].is(Sort::Str) ? static_cast<Str*>(c.pos[0].o)->s : "", what = c.pos[2].is(Sort::Str) ? static_cast<Str*>(c.pos[2].o)->s : "";
        if (!what.empty()) m.mistake = file.empty() ? ScriptError{line, what} : ScriptError{0, file + ", line " + std::to_string(line) + ": " + what};
        ended_ = true;
        return c.nothing();
    }

private:
    static Pace paced(Pace p, const Abode& like) { return p.instruction = like.call / 11.0, p; }
    double due() const {
        double t = kForever;
        for (const Strand& s : strands_) t = std::min(t, s.due);
        return t;
    }
    // ---- How far the circuit may go: nothing can come from a thread that runs outside before the time that it has computed so long.
    double reach(const Strand& s) const {
        if (!s.runs) return kForever;
        if (s.idle) return s.known + std::min(2.0 * (now_ - s.moved), now_ - s.moved + kAhead);
        if (s.thread == 0 || slow_ <= 0.0) return s.known;
        const std::uint64_t used = (s.seen > s.cycles ? s.seen - s.cycles : 0) + s.extra;
        return s.known + (used > kSpare ? static_cast<double>(used - kSpare) * slow_ : 0.0);
    }
    double horizon() const {
        double t = kForever;
        for (const Strand& s : strands_) t = std::min(t, reach(s));
        return t;
    }
    void look() {  // (before the messages are fetched: what comes later was said later)
        const double now  = now_ = link_->now();
        const auto   many = std::count_if(strands_.begin(), strands_.end(), [](const Strand& s) { return s.runs && s.thread != 0; });
        for (Strand& s : strands_) {
            if (!s.runs || s.thread == 0) continue;
            s.last = s.seen;
            s.seen = std::max(s.seen, link_->spent(s.thread));
            if (s.seen != s.last) {
                if (s.idle) s.known = std::max(s.known, settled_), s.cycles = s.last, s.extra = 0;  // (what it waited for came just now)
                s.moved = now, s.idle = false, s.all = 0;
            } else if (now - s.moved > 0.3 * kIdle && many == 1) {
                // Do others compute for it? A package may have threads that the lab knows nothing of: as many as there are cores.
                const std::uint64_t all = link_->spent(0);
                if (s.all != 0 && all > s.all + kSpare) s.extra += (all - s.all) / static_cast<unsigned>(std::max(1, like_.cores)), s.moved = now, s.all = 0;
                else if (s.all == 0) s.all = all;
            }
            if (now - s.moved > kIdle && !s.idle) {
                if (!link_->rests(s.thread)) {  // (other programs keep this computer busy)
                    s.moved = now - 0.5 * kIdle;
                    continue;
                }
                s.known = std::max(reach(s), settled_), s.cycles = s.seen, s.extra = 0;
                s.idle  = true;
            }
        }
    }

    // ---- Going on
    // The machine has got so far. But a thread that waits for the network goes on as soon as something comes: that may be before.
    void settle(double t) {
        const bool waits = std::any_of(m.fibers.begin(), m.fibers.end(), [](const auto& f) { return !f->done && !f->idle && f->parked >= 0.0; });
        settled_ = std::max(settled_, waits && !m.pins.surely(t) ? std::min(t, m.pins.seen()) : t);
    }
    double goOn(double until) {
        const double hair = 2.0 * m.pace.instruction;  // (a thread that waits may stay so far before the end of its run: the machine counts no instruction twice)
        for (;;) {
            look();
            fetch();
            if (m.over || !link_) return kForever;
            const double known = horizon(), next = due(), to = std::min({until, known, next});
            if (m.clock() < to - hair) {
                const double act = m.run(to);
                if (m.over) return link_.reset(), kForever;
                if (ended_) return finish(), kForever;
                settle(std::min({to, m.clock(), due(), horizon()}));
                if (act < kForever) return act;
                if (m.clock() < to - hair && due() >= to && horizon() >= to) return kForever;  // it has to look at the circuit first
                if (m.clock() < to - hair || due() < next || horizon() < known) continue;    // (somebody has got an answer)
            } else {
                settle(to);
            }
            if (next <= to) {
                for (Strand& s : strands_)
                    if (s.due <= to) hand(s);
                continue;
            }
            if (known >= until) return kForever;
            // Now it is the program's turn. A moment is enough for most of what it does.
            if (patience_ <= 0.0) return held_up_ = true, known;
            const double from = link_->now();
            link_->wait(std::min(patience_, 2e-4));
            patience_ -= link_->now() - from;
        }
    }
    void hand(Strand& s) {
        s.runs = true, s.idle = false;
        s.known = s.due, s.due = kForever;
        s.cycles = s.seen = std::max(s.seen, s.thread ? link_->spent(s.thread) : 0);
        s.moved  = link_->now(), s.extra = s.all = 0;
        link_->send(s.answer, false);
        s.answer.clear();
    }
    void finish() {
        const double t = m.fibers.front()->clock;
        if (const std::string s = link_->loose(); !s.empty()) m.print(s);
        link_.reset();
        m.leave(t);
        m.over = true;
    }

    // ---- What comes in
    void fetch() {
        std::string message;
        while (link_->next(message)) take(message);
        if (const std::string s = link_->loose(); !s.empty()) m.print(s);
        if (looked_ && slow_ > 0.0 && link_->now() - asked_ > 0.25) {
            std::string e;
            putTuple(e, 1), putInt(e, eLook);
            link_->send(e, true);
            asked_ = link_->now(), looked_ = false;
        }
        const bool watched = std::any_of(nets_.begin(), nets_.end(), [](const auto& n) { return n.second->watched; });
        if (netted_ && slow_ > 0.0 && link_->now() - nettedAt_ > (watched ? pause_ : 0.3)) {
            std::string e;
            putTuple(e, 2), putInt(e, eNets), e += watched ? 'T' : 'F';
            link_->send(e, true);
            nettedAt_ = link_->now(), netted_ = false;
        }
        if (!link_->gone()) {
            if (slow_ <= 0.0 && link_->now() - born_ > kBirth) m.die(0, "this computer's Python does not answer"), link_.reset();
            return;
        }
        const bool said = std::any_of(strands_.begin(), strands_.end(), [](const Strand& s) { return !s.items.empty(); });
        if (said) return;  // (that comes first)
        m.print("(its Python has ended without a word)\n");
        m.mistake = {0, "its Python has ended without a word"};
        m.over    = true;
        link_.reset();
    }
    void take(const std::string& message) {
        Reader r{*this, message, 0, {}};
        if (r.byte() != '(') throw Broken{};
        const long long n = r.count();
        if (n < 5) throw Broken{};
        const int       what = static_cast<int>(r.value(0).i);
        const long long id   = r.value(0).i;
        const double    at   = r.value(0).real();
        const Value     used = r.value(0);
        const int       line = static_cast<int>(r.value(0).i);
        Item            i;
        for (long long k = 5; k < n; ++k) i.with.push_back(r.value(0));
        i.what = what, i.line = line, i.lent = std::move(r.lent);
        const auto need = [&](size_t many) { if (i.with.size() < many) throw Broken{}; };
        if (line > 0 && id == 0) line_ = line;
        if (what == sGone) {  // so many times it was told of these, and now it holds them no longer
            need(1);
            if (!i.with[0].is(Sort::List)) throw Broken{};
            for (const Value& p : static_cast<List*>(i.with[0].o)->v)
                if (p.is(Sort::Tuple) && static_cast<List*>(p.o)->v.size() == 2) drop(static_cast<List*>(p.o)->v[0].i, static_cast<List*>(p.o)->v[1].i);
            return;
        }
        if (what == sKnows) {
            need(1);
            if (!i.with[0].is(Sort::List)) throw Broken{};
            knows_.clear();
            for (const Value& p : static_cast<List*>(i.with[0].o)->v)
                if (p.is(Sort::Tuple) && static_cast<List*>(p.o)->v.size() == 2 && static_cast<List*>(p.o)->v[0].is(Sort::Str) && static_cast<List*>(p.o)->v[1].is(Sort::Str))
                    knows_.emplace_back(static_cast<Str*>(static_cast<List*>(p.o)->v[0].o)->s, static_cast<Str*>(static_cast<List*>(p.o)->v[1].o)->s);
            return;
        }
        if (what == sStopped) return void(i.with.empty() ? stopping_ = false : answers_ = m.truth(i.with[0]));
        if (what == sNets) return need(2), networks(i.with[0], i.with[1]);
        Strand* s = nullptr;
        for (Strand& t : strands_)
            if (t.id == id) s = &t;
        if (!s) return;  // (of a call that is over)
        const std::uint64_t cycles = used.t == Value::tFloat ? static_cast<std::uint64_t>(std::max(0.0, used.f)) : static_cast<std::uint64_t>(std::max(0ll, used.i));
        if (what == sHello) {  // its version, its cycles for a call of a small function, the number of its first thread, whether it has numpy
            need(4);
            arrays_   = m.truth(i.with[3]);
            slow_     = like_.call / std::max(1.0, i.with[1].real());
            s->thread = i.with[2].i;
            i.with    = {};
        } else if (what == sLives) {
            need(1);
            s->thread = i.with[0].i, s->cycles = s->seen = cycles, s->extra = s->all = 0, s->moved = link_->now();
            s->known  = std::max(s->known, at);
            return;
        } else if (what == sBegin) {
            need(1);
            Strand t;
            t.id = i.with[0].i, t.known = std::max(at, settled_), t.moved = link_->now();
            for (const Strand& u : strands_)
                if (u.id == t.id) throw Broken{};
            strands_.push_back(std::move(t));
            for (Strand& u : strands_)  // (they may have moved)
                if (u.id == id) s = &u;
        }
        static const bool kAsks[] = {true, true, true, true, true, true, false, false, false, false, true, false, false, false, false, false, false};
        if (what < 0 || what > sKnows) throw Broken{};
        i.at      = std::max({at, settled_, s->known});
        i.asks    = kAsks[what];
        s->known  = i.at;
        s->cycles = std::max(s->cycles, cycles), s->seen = std::max(s->seen, cycles), s->extra = s->all = 0, s->moved = link_->now();
        s->idle   = false;
        if (i.asks || what == sEnd || what == sDone || what == sOver) s->runs = false;
        s->items.push_back(std::move(i));
        if (s->items.size() == 1) begin(*s);
        if (stopping_ && id == 0 && !s->runs && what != sOver) stopping_ = false, interrupt();  // (it had just asked for something when it was to stop)
    }
    // Neural networks that a runtime outside computes: (number, file, its bytes or None, runs, when the last one was over, how long it took,
    // [(input, kind, shape, bytes) ...] or None), and the numbers of those that are gone.
    void networks(const Value& all, const Value& gone) {
        const auto row = [](const Value& v, size_t least) -> const std::vector<Value>& {
            if ((!v.is(Sort::List) && !v.is(Sort::Tuple)) || static_cast<List*>(v.o)->v.size() < least) throw Broken{};
            return static_cast<List*>(v.o)->v;
        };
        const auto text = [](const Value& v) -> const std::string& {
            if (!v.is(Sort::Str)) throw Broken{};
            return static_cast<Str*>(v.o)->s;
        };
        for (const Value& n : row(gone, 0)) nets_.erase(n.i);
        size_t size = 0;
        for (const Value& one : row(all, 0)) {
            const std::vector<Value>& v = row(one, 7);
            if (v[2].is(Sort::Bytes)) {
                auto mind = std::make_shared<Mind>();
                try {
                    mind->net = Network::read(static_cast<Bytes*>(v[2].o)->text(), [](const std::string&, std::string&) { return false; });
                    mind->name = text(v[1]), mind->apart = true, mind->pace = networkPace(m.pace.board, mind->net->lite);
                    nets_[v[0].i] = mind;
                } catch (const NetworkFault&) {}  // (then there is nothing to show)
            }
            const auto it = nets_.find(v[0].i);
            if (it == nets_.end()) continue;
            Mind& mind = *it->second;
            mind.runs = v[3].i, mind.at = v[4].real(), mind.takes = v[5].real();
            if (v[6].isNone()) continue;
            const Graph& g = mind.net->graph;
            mind.in.clear();
            for (const Value& input : row(v[6], 0)) {
                const std::vector<Value>& x = row(input, 4);
                Number                    k = Number::F32;
                Shape                     shape;
                if (!kindNamed(text(x[1]), k) || !x[3].is(Sort::Bytes)) throw Broken{};
                const std::string bytes = static_cast<Bytes*>(x[3].o)->text();
                size_t            needs = static_cast<size_t>(sizeOf(k));
                for (const Value& d : row(x[2], 0)) {
                    if (d.t != Value::tInt || d.i < 0 || d.i > 100000000 || (d.i > 0 && needs > bytes.size() / static_cast<size_t>(d.i))) throw Broken{};
                    needs *= static_cast<size_t>(d.i), shape.push_back(d.i);
                }
                if (needs != bytes.size()) throw Broken{};
                int port = mind.in.size() < g.in.size() ? g.in[mind.in.size()] : -1;
                for (const std::vector<int>* those : {&g.in, &g.spare})
                    for (const int at : *those)
                        if (g.ports[static_cast<size_t>(at)].name == text(x[0])) port = at;
                if (port < 0 || shape.size() > 32) continue;
                Tensor t(k, shape);
                if (needs) std::memcpy(t.at(), bytes.data(), needs);
                const Number to = g.ports[static_cast<size_t>(port)].kind;
                mind.in.emplace_back(port, k == to ? t : convert(t, to));
                size += needs;
            }
        }
        pause_ = 0.045 + 5e-8 * static_cast<double>(size);  // (large pictures not so often)
    }
    // The next thing that a thread wants becomes a tiny program of the machine.
    void begin(Strand& s) {
        if (!s.fiber) return;  // (starts() has not come to it yet: it begins there)
        Item&              i = s.items.front();
        Fiber&             f = *s.fiber;
        std::vector<Value> t;
        int                code = 0;
        const auto         need = [&](size_t many) { if (i.with.size() < many) throw Broken{}; };
        const auto         text = [&](size_t k) -> const std::string& {
            if (!i.with[k].is(Sort::Str)) throw Broken{};
            return static_cast<Str*>(i.with[k].o)->s;
        };
        const auto run = [&](const Value& fn, std::vector<Value> args) {
            code = little(cCall, 0);
            t    = {fn, m.list(std::move(args)), Value::of(static_cast<Object*>(m.make<Dict>()))};
        };
        const auto native = [&](NativeFn fn) { run(Value::of(static_cast<Object*>(m.make<Native>(fn, "outside"))), i.with); };
        try {
            if (i.stops) throw Trouble{"KeyboardInterrupt", ""};
            switch (i.what) {
                case sHello: {
                    std::vector<Value> names;
                    for (const std::string& n : librariesFor(Language::Python)) names.push_back(m.str(n));
                    for (const char* n : {"gpiozero", "RPi", "RPi.GPIO"}) names.push_back(m.str(n));
                    native(greets);
                    static_cast<List*>(t[1].o)->v = {Value::of(slow_), m.list(std::move(names)), Value::of(inside())};
                    break;
                }
                case sCall:
                    need(4);
                    if (!i.with[2].is(Sort::Tuple) && !i.with[2].is(Sort::List)) throw Broken{};
                    if (i.with[1].isNone()) code = little(cCall, 0), t = {i.with[0], i.with[2], i.with[3]};
                    else code = little(cMethod, m.name(text(1))), t = {i.with[2], i.with[3], i.with[0]};
                    if (t[i.with[1].isNone() ? 2 : 1].isNone()) t[i.with[1].isNone() ? 2 : 1] = Value::of(static_cast<Object*>(m.make<Dict>()));
                    break;
                case sGet: need(2), code = little(cGet, m.name(text(1))), t = {i.with[0]}; break;
                case sSet: need(3), code = little(cSet, m.name(text(1))), t = {i.with[2], i.with[0]}; break;
                case sImport: {
                    need(1);
                    ScriptError wrong;
                    const auto  known = imports_.find(text(0));
                    code = known != imports_.end() ? known->second : compileImport(text(0), m, wrong);
                    if (code < 0) throw Trouble{"ImportError", wrong.text};
                    imports_[text(0)] = code;
                    break;
                }
                case sHelp: {
                    need(2);
                    Value fn = m.globals[static_cast<size_t>(m.name(text(0)))];
                    if (fn.nothing() && !builtin(m, m.name(text(0)), fn)) throw Trouble{"NameError", "there is no " + text(0)};
                    if (!i.with[1].is(Sort::Tuple) && !i.with[1].is(Sort::List)) throw Broken{};
                    run(fn, static_cast<List*>(i.with[1].o)->v);
                    break;
                }
                case sPrint: {
                    need(1);
                    Value fn;
                    builtin(m, m.name("print"), fn);
                    run(fn, i.with);
                    m.store(*static_cast<Dict*>(t[2].o), m.str("end"), m.str(""));
                    break;
                }
                case sBegin: native(starts_); break;
                case sEnd: native(nothing_); break;
                case sWait: native(rest_); break;
                case sWake: native(wake_); break;
                case sDone: need(3), native(done_); break;
                case sOver: need(3), native(over_); break;
                default: throw Broken{};
            }
        } catch (const Trouble& what) {
            run(Value::of(static_cast<Object*>(m.make<Native>(raises, "outside"))), {m.str(what.cls), m.str(what.text)});
        }
        f.clock = std::max(f.clock < kForever ? f.clock : 0.0, i.at);
        f.idle = false, f.stage = 0, f.sure = -1.0, f.sureGpio = -1;
        f.bits.clear(), f.chat.reset(), f.chore.reset(), f.handlers.clear();
        f.line  = i.line;
        f.stack = std::move(t);
        f.frames.clear(), f.frames.emplace_back();
        f.frames.back().code = code;
    }
    enum Small { cCall, cMethod, cGet, cSet };
    int little(Small kind, int name) {
        const auto [it, fresh] = codes_.insert({{kind, name}, 0});
        if (!fresh) return it->second;
        Code c;
        c.name = "outside";
        switch (kind) {
            case cCall: c.ins = {{oCallList, 0, 0, 1, -1}}; break;
            case cMethod: c.ins = {{oAttr, 0, 0, name, 0}, {oRot3, 0, 0, 0, 0}, {oCallList, 0, 0, 1, -1}}; break;
            case cGet: c.ins = {{oAttr, 0, 0, name, 0}}; break;
            case cSet:
                m.program.consts.push_back(Value::none());
                c.ins = {{oSetAttr, 0, 0, name, 0}, {oConst, 0, 0, static_cast<int>(m.program.consts.size()) - 1, 0}};
                break;
        }
        c.ins.push_back({oReturn, 0, 0, 0, 0});
        c.lines.assign(c.ins.size(), 0);
        m.program.code.push_back(std::move(c));
        return it->second = static_cast<int>(m.program.code.size()) - 1;
    }
    static Outside& of(Call& c) { return *static_cast<Outside*>(c.m.outer); }
    static Did      calls(Call& c) { return of(c).call(c); }
    static Did      rest_(Call& c) { return of(c).rest(c); }
    static Did      wake_(Call& c) { return of(c).wake(c); }
    static Did      starts_(Call& c) { return of(c).starts(c); }
    static Did      done_(Call& c) { return of(c).done(c); }
    static Did      over_(Call& c) { return of(c).over(c); }
    static Did      nothing_(Call& c) { return c.nothing(); }
    static Did      names(Call& c) {  // what a module has
        std::vector<std::string> all;
        std::vector<Value>       v;
        if (c.n > 0 && c.pos[0].is(Sort::Module)) moduleNames(c.m, *static_cast<Module*>(c.pos[0].o), all);
        for (const std::string& s : all) v.push_back(c.m.str(s));
        return c.give(c.m.list(std::move(v)));
    }
    static Did      greets(Call& c) { return c.give(c.m.list({c.pos[0], c.pos[1], c.pos[2]})); }
    bool inside() const {  // is it in the lab's network? Then it is not in this computer's
        const Air* const air = m.pins.air();
        return air && std::any_of(air->stations().begin(), air->stations().end(), [](const auto& s) { return s.second->router; });
    }
    static Did      lasts(Call& c) { return of(c).last_ = true, c.nothing(); }  // the program is over: whatever is still open is written now
    static Did      raises(Call& c) { return c.raise(static_cast<Str*>(c.pos[0].o)->s.c_str(), static_cast<Str*>(c.pos[1].o)->s); }
    Strand*         strandOf(const Fiber& f) {
        for (Strand& s : strands_)
            if (s.fiber == &f) return &s;
        return nullptr;
    }

    // ---- Things of the lab that the program outside knows by a number
    long long keep(const Value& v) {
        const auto [it, fresh] = places_.insert({v.o, 0});
        if (fresh) {
            if (free_.empty()) free_.push_back(static_cast<long long>(held_.size())), held_.emplace_back();
            it->second = free_.back();
            free_.pop_back();
            held_[static_cast<size_t>(it->second)] = {v, 0};
        }
        ++held_[static_cast<size_t>(it->second)].sent;
        return it->second;
    }
    void drop(long long id, long long times) {
        if (id < 0 || id >= static_cast<long long>(held_.size()) || held_[static_cast<size_t>(id)].v.t != Value::tObject) return;
        Held& h = held_[static_cast<size_t>(id)];
        if ((h.sent -= times) > 0) return;
        const Value v = std::move(h.v);
        places_.erase(v.o), free_.push_back(id);
    }

    // What the lab's libraries have written (a photo, say): it belongs into the folder where the program works.
    std::string letters() {
        std::string all;
        for (auto k = m.disk->written.begin(); k != m.disk->written.end();) {
            if (k->second.use_count() > 1 && !last_) {  // (somebody is still writing it)
                ++k;
                continue;
            }
            putText(all, k->first), putBytes(all, *k->second);
            k = m.disk->written.erase(k);
        }
        return all.empty() ? all : '{' + all + '0';
    }

    // ---- Values out
    void write(std::string& to, const Value& v, bool& plain, int deep, const Value* asked = nullptr) {
        if (deep > kDeep) throw Trouble{"RecursionError", "this goes too deep to be handed over"};
        switch (v.t) {
            case Value::tNothing: case Value::tNone: to += 'N'; return;
            case Value::tBool: to += v.i ? 'T' : 'F'; return;
            case Value::tInt: putInt(to, v.i); return;
            case Value::tFloat: putReal(to, v.f); return;
            case Value::tWhole: putInt(to, v.i); return;  // (numbers of numpy)
            case Value::tReal: putReal(to, v.f); return;
            default: break;
        }
        switch (v.o->sort) {
            case Sort::Str: putText(to, static_cast<Str*>(v.o)->s); return;
            case Sort::List: case Sort::Tuple: {
                const std::vector<Value>& all = static_cast<List*>(v.o)->v;
                if (static_cast<List*>(v.o)->slice) break;
                to += v.is(Sort::Tuple) ? '(' : '[', put32(to, static_cast<long long>(all.size()));
                for (const Value& x : all) write(to, x, plain, deep + 1);
                return;
            }
            case Sort::Dict:
                to += '{';
                for (const auto& [k, x] : static_cast<Dict*>(v.o)->v) write(to, k, plain, deep + 1), write(to, x, plain, deep + 1);
                to += '0';
                return;
            case Sort::Look: {  // d.keys(): a list of them
                std::vector<Value> all;
                if (!m.iterate(v, all)) break;
                to += '[', put32(to, static_cast<long long>(all.size()));
                for (const Value& x : all) write(to, x, plain, deep + 1);
                return;
            }
            case Sort::Set:
                to += static_cast<Dict*>(v.o)->frozen ? '>' : '<', put32(to, static_cast<long long>(static_cast<Dict*>(v.o)->v.size()));
                for (const auto& e : static_cast<Dict*>(v.o)->v) write(to, e.first, plain, deep + 1);
                return;
            case Sort::Bytes: {
                const Bytes& b = *static_cast<Bytes*>(v.o);
                if (b.kind == Bytes::Fixed) return putBytes(to, b.text());
                plain = false;
                return putMark(to, kBuffer, 1), putBytes(to, b.text());
            }
            case Sort::Array:
                if (arrayOf(v).plain) {  // a complex number
                    Pair x;
                    ckt::take(arrayOf(v).kind, arrayOf(v).at(), 0, 1, &x);
                    to += 'y';
                    for (const double part : {x.real(), x.imag()}) {
                        char b[8];
                        std::memcpy(b, &part, 8);
                        to.append(b, 8);
                    }
                    return;
                }
                if (!arrays_) break;  // (its Python has no numpy: it can only be told of it)
                plain = false;
                return array(to, v);
            case Sort::Native: case Sort::Dtype:
                if (Number k = Number::U8; arrays_ && kindIn(v, k) && (v.is(Sort::Dtype) || std::strchr(static_cast<Native*>(v.o)->name, '.'))) {  // np.uint8
                    plain = false;
                    return putMark(to, kKind, 2), putText(to, nameOf(k)), void(to += v.is(Sort::Dtype) ? 'T' : 'F');
                }
                break;
            case Sort::Bound:
                if (asked && asked->t == Value::tObject && static_cast<Bound*>(v.o)->self.t == Value::tObject && static_cast<Bound*>(v.o)->self.o == asked->o) {
                    plain = false;  // (a method: it can be called by its name)
                    return putMark(to, kMethod, 0);
                }
                if (const Value& self = static_cast<Bound*>(v.o)->self; self.is(Sort::Gadget) && static_cast<Gadget*>(self.o)->thing == Thing::Outer) {
                    plain = false;
                    return putMark(to, kFunction, 1), putInt(to, static_cast<long long>(static_cast<Gadget*>(self.o)->num[0]));
                }
                break;
            default: break;
        }
        plain = false;
        thing(to, v);
    }
    void array(std::string& to, const Value& v) {  // (..., kArray, the kind of its numbers, its shape, its bytes)
        const Value  whole = densely(m, v);
        const Array& a     = arrayOf(whole);
        putMark(to, kArray, 3), putText(to, nameOf(a.kind)), putTuple(to, static_cast<int>(a.shape.size()));
        for (const long long n : a.shape) putInt(to, n);
        numbers(to, a);
    }
    static void numbers(std::string& to, const Array& a) {
        const size_t size = static_cast<size_t>(a.count()) * static_cast<size_t>(sizeOf(a.kind));
        to += 's', put32(to, static_cast<long long>(size));
        if (size > 0) to.append(a.at(), size);
    }
    // (..., kThing, its number, its sort, its name, its class or None)
    void thing(std::string& to, const Value& v) {
        const char* sort = "object";
        std::string name = m.typeName(v);
        switch (v.o->sort) {
            case Sort::Class: sort = "class", name = static_cast<Class*>(v.o)->name; break;
            case Sort::Native: sort = "function", name = static_cast<Native*>(v.o)->name; break;
            case Sort::Func: case Sort::Bound: sort = "function"; break;
            case Sort::Gadget: name = static_cast<Gadget*>(v.o)->name; break;
            case Sort::Module: sort = "module", name = static_cast<Module*>(v.o)->name; break;
            default: break;
        }
        putMark(to, kThing, 4), putInt(to, keep(v)), putText(to, sort), putText(to, name);
        const Value cls = v.is(Sort::Instance) ? static_cast<Instance*>(v.o)->cls : v.is(Sort::Class) ? static_cast<Class*>(v.o)->base : Value();
        if (cls.is(Sort::Class)) kin(to, cls);
        else to += 'N';
    }
    void kin(std::string& to, const Value& cls) {  // a class: one of Python's own by its name
        Value known;
        if (builtin(m, m.name(static_cast<Class*>(cls.o)->name), known) && known.t == Value::tObject && known.o == cls.o) putText(to, static_cast<Class*>(cls.o)->name);
        else thing(to, cls);
    }
    void fault(std::string& to, const Value& e, bool& plain) {  // (..., kFault, its class, what it was given, it itself if its class is the lab's, its number if it is from outside)
        plain = false;
        putMark(to, kFault, 4);
        if (!e.is(Sort::Instance)) return putText(to, "RuntimeError"), putTuple(to, 0), void(to += "NN");
        const Value& cls = static_cast<Instance*>(e.o)->cls;
        kin(to, cls);
        Value given = m.list({}, Sort::Tuple), number;
        for (const auto& [n, a] : static_cast<Instance*>(e.o)->attrs)
            if (a.is(Sort::Tuple) && m.nameOf(n) == "args") given = a;
            else if (m.nameOf(n) == Machine::kAbroad) number = a;
        std::string with;
        write(with, given, plain, 1);
        to += with;
        Value known;
        if (!number.nothing() || (builtin(m, m.name(static_cast<Class*>(cls.o)->name), known) && known.t == Value::tObject && known.o == cls.o)) to += 'N';
        else thing(to, e);
        write(to, number, plain, 1);
    }
    void contents(std::string& to, const Value& v, bool& plain) {
        if (v.is(Sort::Bytes)) putBytes(to, static_cast<Bytes*>(v.o)->text());
        else if (v.is(Sort::Array)) numbers(to, arrayOf(densely(m, v)));
        else write(to, v, plain, 1);
    }

    // ---- Values in
    struct Reader {
        Outside&           o;
        const std::string& s;
        size_t             at;
        std::vector<std::pair<Value, std::string>> lent;
        char byte() {
            if (at >= s.size()) throw Broken{};
            return s[at++];
        }
        long long count() {
            std::uint32_t n = 0;
            for (int k = 0; k < 4; ++k) n |= static_cast<std::uint32_t>(static_cast<unsigned char>(byte())) << (8 * k);
            return static_cast<std::int32_t>(n);
        }
        std::string chunk() {
            const long long n = count();
            if (n < 0 || static_cast<size_t>(n) > s.size() - at) throw Broken{};
            at += static_cast<size_t>(n);
            return s.substr(at - static_cast<size_t>(n), static_cast<size_t>(n));
        }
        std::vector<Value> row(int deep) {
            const long long n = count();
            if (n < 0 || static_cast<size_t>(n) > s.size() - at) throw Broken{};  // (each takes a byte at least)
            std::vector<Value> v;
            v.reserve(static_cast<size_t>(n));
            for (long long k = 0; k < n; ++k) v.push_back(value(deep + 1));
            return v;
        }
        Value value(int deep) {
            if (deep > kDeep) throw Broken{};
            Machine&   lab = o.m;
            const char c   = byte();
            switch (c) {
                case 'N': return Value::none();
                case 'T': return Value::of(true);
                case 'F': return Value::of(false);
                case 'i': return Value::of(count());
                case 'g': {
                    double x;
                    if (s.size() - at < 8) throw Broken{};
                    std::memcpy(&x, s.data() + at, 8);
                    at += 8;
                    return Value::of(x);
                }
                case 'y': {  // a complex number
                    double x[2];
                    if (s.size() - at < 16) throw Broken{};
                    std::memcpy(x, s.data() + at, 16);
                    at += 16;
                    return complexOf(lab, x[0], x[1]);
                }
                case 'l': {
                    const long long n = count(), size = n < 0 ? -n : n;
                    std::uint64_t   x = 0;
                    if (static_cast<size_t>(size) * 2 > s.size() - at) throw Broken{};
                    bool wide = false;
                    for (long long k = 0; k < size; ++k) {
                        const std::uint64_t low = static_cast<unsigned char>(byte()), d = low | static_cast<std::uint64_t>(static_cast<unsigned char>(byte())) << 8;
                        if (k < 4) x |= d << (15 * k);
                        else if (k == 4 && d < 8) x |= d << 60;
                        else wide = wide || d != 0;
                    }
                    if (wide) return Value::of(n < 0 ? -std::pow(2.0, 15.0 * static_cast<double>(size)) : std::pow(2.0, 15.0 * static_cast<double>(size)));  // (more than the lab's whole numbers hold)
                    return Value::of(n < 0 ? static_cast<long long>(0 - x) : static_cast<long long>(x));
                }
                case 's': return lab.data(chunk());
                case 'u': return lab.str(proper(chunk()));
                case '[': return lab.list(row(deep));
                case '<': case '>': {
                    Dict* const d    = lab.make<Dict>(Sort::Set);
                    const Value held = Value::of(static_cast<Object*>(d));
                    d->frozen        = c == '>';
                    for (const Value& v : row(deep)) lab.store(*d, v, Value::none());
                    return held;
                }
                case '{': {
                    Dict* const d    = lab.make<Dict>();
                    const Value held = Value::of(static_cast<Object*>(d));
                    while (at < s.size() && s[at] != '0') {
                        const Value k = value(deep + 1);
                        lab.store(*d, k, value(deep + 1));
                    }
                    byte();
                    return held;
                }
                case '(':
                    if (at + 5 <= s.size() && s[at + 4] == '.') return marked(deep);
                    return lab.list(row(deep), Sort::Tuple);
                default: throw Broken{};
            }
        }
        Value marked(int deep) {
            Machine&        lab = o.m;
            const long long n   = count();
            byte();
            if (n < 3) throw Broken{};
            const Value what = value(deep + 1);
            switch (what.i) {
                case kThing: {
                    const Value id = value(deep + 1);
                    if (id.t != Value::tInt || id.i < 0 || id.i >= static_cast<long long>(o.held_.size()) || o.held_[static_cast<size_t>(id.i)].v.nothing()) throw Broken{};
                    return o.held_[static_cast<size_t>(id.i)].v;
                }
                case kFunction: {  // its number, how many arguments it takes, its name
                    if (n < 5) throw Broken{};
                    const Value id = value(deep + 1), takes = value(deep + 1), called = value(deep + 1);
                    if (const auto it = o.functions_.find(id.i); it != o.functions_.end()) return it->second;
                    Gadget* const g    = lab.make<Gadget>(Thing::Outer, "function");
                    const Value   held = Value::of(static_cast<Object*>(g));
                    g->num[0] = static_cast<double>(id.i), g->pins[0] = static_cast<int>(takes.i), g->call[0] = called;
                    ++o.lent_;
                    Bound* const b   = lab.make<Bound>();
                    const Value  all = Value::of(static_cast<Object*>(b));
                    b->self = held, b->fn = Value::of(static_cast<Object*>(lab.make<Native>(calls, "function")));
                    return all;
                }
                case kBuffer: {
                    if (byte() != 's') throw Broken{};
                    const Value b = lab.data(chunk(), Bytes::Array);
                    std::string was;
                    bool        flat = true;
                    o.contents(was, b, flat);
                    lent.emplace_back(b, std::move(was));
                    return b;
                }
                case kList: {
                    if (byte() != '[') throw Broken{};
                    const Value l = lab.list(row(deep));
                    std::string was;
                    bool        flat = true;
                    o.contents(was, l, flat);
                    lent.emplace_back(l, std::move(was));
                    return l;
                }
                case kArray: {
                    if (n < 5) throw Broken{};
                    const Value name = value(deep + 1), shape = value(deep + 1);
                    Number      k    = Number::U8;
                    if (!name.is(Sort::Str) || !kindNamed(static_cast<Str*>(name.o)->s, k) || !shape.is(Sort::Tuple) || byte() != 's') throw Broken{};
                    const long long size = count();
                    long long       most = size < 0 || static_cast<size_t>(size) > s.size() - at ? -1 : size;
                    Shape           all;
                    for (const Value& x : static_cast<List*>(shape.o)->v) {
                        if (x.t != Value::tInt || x.i < 0 || x.i > 1000000000) most = -1;
                        all.push_back(x.i);
                    }
                    long long needs = sizeOf(k);
                    for (const long long x : all) needs = needs > most ? most + 1 : needs * x;
                    if (std::find(all.begin(), all.end(), 0) != all.end()) needs = 0;
                    if (needs != most) throw Broken{};
                    const Value a = newArray(lab, k, all);
                    if (size > 0) std::memcpy(arrayOf(a).at(), s.data() + at, static_cast<size_t>(size));
                    at += static_cast<size_t>(size);
                    std::string was;
                    numbers(was, arrayOf(a));
                    lent.emplace_back(a, std::move(was));
                    return a;
                }
                case kKind: {
                    const Value name = value(deep + 1), dtype = value(deep + 1);
                    Number      k    = Number::U8;
                    Value       out;
                    if (!name.is(Sort::Str) || !kindNamed(static_cast<Str*>(name.o)->s, k)) throw Broken{};
                    if (lab.truth(dtype)) return Value::of(static_cast<Object*>(lab.make<Dtype>(k)));
                    if (!arrayModule(lab, nameOf(k), out)) throw Broken{};
                    return out;
                }
                default: throw Broken{};
            }
        }
    };

    const std::string text_;
    const Files       files_;
    const Abode       like_;
    Outdoors&         doors_;
    const int         part_;
    std::unique_ptr<Link> link_;
    std::deque<Strand>    strands_;      // the first one is the program's first thread
    std::vector<Held>     held_;
    std::vector<long long> free_;
    std::map<const Object*, long long>  places_;
    std::map<long long, CallOut>        calls_;
    std::map<long long, Value>          functions_;
    std::map<std::pair<int, int>, int>  codes_;
    std::map<std::string, int>          imports_;
    std::vector<std::pair<std::string, std::string>> knows_;
    std::map<long long, std::shared_ptr<Mind>> nets_;  // networks that are computed outside
    mutable bool looked_ = false;        // somebody wants to see its variables
    mutable bool netted_ = false;        // or its networks
    double       nettedAt_ = 0.0, pause_ = 0.045;
    double       asked_  = 0.0, born_ = 0.0, now_ = 0.0;  // times outside
    double       slow_   = 0.0;          // s of the circuit's time for a cycle; 0: it has not said anything yet
    double       settled_ = 0.0;         // the machine has got so far: nothing can happen before that any more
    double       patience_ = 4e-3;       // s outside that the lab may still wait for it in this picture
    long long    numbers_ = 0;
    int          lent_   = 0;            // functions of the program that the lab holds
    int          line_   = 0;
    bool         held_up_ = false, ended_ = false, stopping_ = false, answers_ = false;  // answers_: the program has a function of its own for Ctrl+C
    bool         arrays_  = false;       // its Python has numpy: arrays are handed over as they are
    bool         last_    = false;       // it is over: nobody writes files any more
};

}  // namespace

std::unique_ptr<Runner> makeOutside(const std::string& text, const Files& files, PinHost& pins, const Pace& pace, const Abode& like, Outdoors& doors, int part) {
    return std::make_unique<Outside>(text, files, pins, pace, like, doors, part);
}

}  // namespace ckt
