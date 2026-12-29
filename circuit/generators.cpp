// =============================================================================
//  circuit/generators.cpp  -  functions that give one value after the other
// =============================================================================
//  A function with a 'yield' in it, or an 'async def', does not run when it is
//  called: the call gives a Gen. Whoever asks that for its next value puts its
//  frame, its variables and its handlers back on the stack of the fiber, and a
//  'yield' takes them down again. So it can wait and use pins like everything else.
// =============================================================================
#include "machine.hpp"

#include <algorithm>
#include <set>

namespace ckt {

namespace {

Did asks(Call& c, Gen::How how, Value sent, Value error, Value otherwise) {
    c.m.wanted = {c.self, std::move(sent), std::move(error), std::move(otherwise), how};
    return Did::Run;
}
Did gNext(Call& c) { return asks(c, Gen::Next, Value::none(), Value(), Value()); }
Did gSend(Call& c) { return c.n < 1 ? c.raise("TypeError", "send() needs a value") : asks(c, Gen::Next, c.pos[0], Value(), Value()); }
Did gThrow(Call& c) {
    Value e = c.n > 0 ? c.pos[0] : Value();
    if (e.is(Sort::Class) && !c.m.callNow(c.f, Value(e), c.n > 1 && !c.pos[1].isNone() ? std::vector<Value>{c.pos[1]} : std::vector<Value>{}, e)) return Did::Raise;
    return e.is(Sort::Instance) ? asks(c, Gen::Next, Value::none(), e, Value()) : c.raise("TypeError", "throw() needs an exception");
}
Did gClose(Call& c) {
    Gen& g = *static_cast<Gen*>(c.self.o);
    if (g.state != Gen::Paused || g.handlers.empty()) {  // (nothing in it waits to be done at the end)
        if (g.state == Gen::Running) return c.raise("ValueError", "generator already executing");
        g.over();
        return c.nothing();
    }
    return asks(c, Gen::Close, Value::none(), c.m.exception("GeneratorExit", ""), Value());
}
Did gSelf(Call& c) { return c.give(c.self); }

}  // namespace

void Gen::over() {
    state = Over;
    kept.clear(), handlers.clear();
    frame.fn = Value(), extra = Value();
}

NativeFn genMethod(const std::string& name) {
    return name == "send" ? gSend : name == "throw" ? gThrow : name == "close" ? gClose : name == "__next__" ? gNext : name == "__iter__" || name == "__await__" ? gSelf : nullptr;
}
Did nextOf(Call& c) {  // next(generator) and next(generator, otherwise)
    c.self = c.pos[0];
    return asks(c, Gen::Next, Value::none(), Value(), c.n > 1 ? c.pos[1] : Value());
}

// The frames above so many are gone: generators among them will not go on.
void Machine::shrink(Fiber& f, size_t frames) {
    for (size_t k = frames; k < f.frames.size(); ++k)
        if (f.frames[k].gen.is(Sort::Gen)) {
            const Value held = f.frames[k].gen;
            static_cast<Gen*>(held.o)->over();
        }
    f.frames.resize(frames);
}

// It goes on: what it was sent is what its 'yield' gives, or the error is raised there.
Machine::Went Machine::resume(Fiber& f, const Value& gen, Value given, Gen::How how, int to, const Value* error) {
    const Value held = gen;
    Gen&        g    = *static_cast<Gen*>(held.o);
    if (g.state == Gen::Running) return fail(f, "ValueError", std::string(g.async ? "coroutine" : "generator") + " already executing");
    if (g.state == Gen::Over && g.async && how != Gen::Close) return fail(f, "RuntimeError", "cannot reuse already awaited coroutine");
    g.how = how, g.to = to;
    if (g.state == Gen::Over && !error) return ends(f, g, Value::none());
    if (g.state == Gen::Over || (g.state == Gen::Fresh && error)) {
        g.over();
        if (how != Gen::Close) return thrown_ = *error, passed(f);
        return ends(f, g, Value::none());
    }
    if (g.state == Gen::Fresh && !given.isNone()) return fail(f, "TypeError", std::string("can't send non-None value to a just-started ") + (g.async ? "coroutine" : "generator"));
    if (f.frames.size() >= 300) return fail(f, "RecursionError", "a function calls itself too deeply");
    Stack&     s     = f.stack;
    const bool fresh = g.state == Gen::Fresh;
    Frame      fr    = std::move(g.frame);
    fr.base = static_cast<int>(s.size()), fr.gen = held;
    for (Value& v : g.kept) s.push_back(std::move(v));
    g.kept.clear();
    const int at = static_cast<int>(f.frames.size());
    f.frames.push_back(std::move(fr));
    for (const Handler& h : g.handlers) f.handlers.push_back({at, h.pc, h.height + f.frames.back().base});
    g.handlers.clear();
    g.state = Gen::Running;
    if (error) {
        // If it waits for another one ('yield from', 'await'), that one gets the error.
        const Code& c  = program.code[static_cast<size_t>(f.frames.back().code)];
        const int   pc = f.frames.back().pc;
        if (pc >= 2 && c.ins[static_cast<size_t>(pc - 1)].op == oYield && c.ins[static_cast<size_t>(pc - 2)].op == oSend && s.back().is(Sort::Gen) && static_cast<Gen*>(s.back().o)->state != Gen::Over) {
            --f.frames.back().pc;
            const Value inner = s.back();
            return resume(f, inner, Value::none(), Gen::From, c.ins[static_cast<size_t>(pc - 2)].a, error);
        }
        thrown_ = *error;
        return passed(f);
    }
    if (!fresh) s.push_back(std::move(given));
    return Went::On;
}
Machine::Went Machine::runs(Fiber& f) {
    Wanted w = std::move(wanted);
    wanted   = Wanted();
    if (!w.gen.is(Sort::Gen)) return call(f, w.gen, w.sent.nothing() ? nullptr : &w.sent, 0, nullptr, 0);  // (getattr() for a property, eval())
    static_cast<Gen*>(w.gen.o)->extra = std::move(w.otherwise);
    return resume(f, w.gen, std::move(w.sent), w.how, 0, w.error.nothing() ? nullptr : &w.error);
}
// thrown_ goes to the nearest handler.
Machine::Went Machine::passed(Fiber& f) {
    Value e = std::move(thrown_);
    if (raise(f, e)) return Went::On;
    thrown_ = e;
    return Went::Lost;
}

// A 'yield' in the topmost frame: the frame goes into its generator, and the value on the stack to whoever has asked for it.
Machine::Went Machine::yields(Fiber& f) {
    Stack&      s    = f.stack;
    Value       v    = std::move(s.back());
    const Value held = f.frames.back().gen;
    Gen&        g    = *static_cast<Gen*>(held.o);
    s.pop_back();
    const int base = f.frames.back().base, at = static_cast<int>(f.frames.size()) - 1;
    g.kept.assign(std::make_move_iterator(s.begin() + base), std::make_move_iterator(s.end()));
    hold(g.kept.capacity() * sizeof(Value));
    s.resize(static_cast<size_t>(base));
    size_t first = f.handlers.size();
    while (first > 0 && f.handlers[first - 1].frame == at) --first;
    for (size_t k = first; k < f.handlers.size(); ++k) g.handlers.push_back({0, f.handlers[k].pc, f.handlers[k].height - base});
    f.handlers.resize(first);
    const int told = f.frames.back().told;
    g.frame      = std::move(f.frames.back());
    g.frame.gen  = Value();
    g.frame.told = -1;
    f.frames.pop_back();
    g.state = Gen::Paused;
    if (told >= 0) {  // a built-in function that goes over it has waited for this
        s.resize(static_cast<size_t>(told));
        return tells(f, std::move(v), 0), Went::On;
    }
    switch (g.how) {
        case Gen::All: {
            List& l = *static_cast<List*>(g.extra.o);
            grow(l, 1), l.v.push_back(std::move(v));
            return resume(f, held, Value::none(), Gen::All, g.to, nullptr);
        }
        case Gen::Close: return g.over(), fail(f, "RuntimeError", "generator ignored GeneratorExit");
        default: return s.push_back(std::move(v)), Went::On;
    }
}
// It has come to its end, with this result.
Machine::Went Machine::ends(Fiber& f, Gen& g, Value result) {
    Stack&         s     = f.stack;
    const Gen::How how   = g.how;
    const Value    extra = std::move(g.extra);
    g.over();
    switch (how) {
        case Gen::Loop: return s.pop_back(), f.frames.back().pc = g.to, Went::On;
        case Gen::From: return s.back() = std::move(result), f.frames.back().pc = g.to, Went::On;
        case Gen::Close: return s.push_back(Value::none()), Went::On;
        case Gen::All: return s[static_cast<size_t>(g.to)] = extra, Went::On;
        case Gen::Nested: return s.push_back(std::move(result)), Went::On;
        case Gen::Next: break;
    }
    if (!extra.nothing()) return s.push_back(extra), Went::On;  // next(g, otherwise)
    if (result.isNone()) blame("StopIteration", ""), static_cast<Instance*>(thrown_.o)->attrs.back().second = list({}, Sort::Tuple);
    else blame("StopIteration", result);
    static_cast<Instance*>(thrown_.o)->attrs.emplace_back(name("value"), std::move(result));
    return passed(f);
}

// All that it gives, for something that needs it at once: the generator at this place of the stack becomes a list, and then
// the instruction that wanted it comes once more.
Machine::Went Machine::gather(Fiber& f, size_t at) {
    const Value held = f.stack[at];
    static_cast<Gen*>(held.o)->extra = list({});
    --f.frames.back().pc;
    return resume(f, held, Value::none(), Gen::All, static_cast<int>(at), nullptr);
}
bool Machine::gathers(const std::string& fn) const {
    static const std::set<std::string> kAll = {"list", "tuple", "set", "dict", "sorted", "sum", "min", "max", "any", "all", "bytes", "bytearray", "reversed", "deque", "mean", "median", "stdev", "sample", "choice",
                                               "join", "extend", "update", "union", "intersection", "difference", "issubset", "issuperset", "writelines", "enumerate", "zip", "map", "filter"};
    return kAll.count(fn) > 0;
}

// Its next value for a built-in function that goes over it: it has to run up to there at once. False: it has come to its end.
bool Machine::pull(const Value& gen, Value& result) {
    if (!now_) return false;
    Fiber& f = *now_;
    if (const Notes::Note* const n = noted(f)) {
        if (n->how == 1) {
            thrown_ = n->v;
            throw Raised{};
        }
        return result = n->v, n->how == 0;
    }
    if (within_ >= kMostWithin) throw Trouble{"RecursionError", "a function calls itself too deeply"};
    const Value  held  = gen;
    const size_t floor = f.frames.size(), height = f.stack.size();
    Apart        apart(*this, f);
    if (since_ < 0.0) since_ = f.clock;
    Went w = resume(f, held, Value::none(), Gen::Nested, 0, nullptr);
    if (w == Went::On && f.frames.size() > floor) w = go(f, since_ + 1.0, floor);
    ++worked_;
    if (w == Went::On && f.frames.size() == floor) {
        result = std::move(f.stack.back());
        f.stack.resize(height);
        const bool more = static_cast<Gen*>(held.o)->state != Gen::Over;
        if (apart.plays) note(f, floor, result, more ? 0 : 2);
        return more;
    }
    if (w != Went::Lost && apart.plays && apart.tall <= height && f.frames.size() > floor) later(f, floor, apart);
    shrink(f, floor);
    f.stack.resize(height);
    if (w == Went::Lost) throw Raised{};
    throw Trouble{"RuntimeError", w == Went::Stop ? "a generator that is used here cannot wait or change a pin" : "a generator that is used here takes too long"};
}

}  // namespace ckt
