// =============================================================================
//  circuit/tasks.cpp  -  FreeRTOS: the tasks of an ESP32 and how they wait for each other
// =============================================================================
//  An ESP32 has two cores, and on each of them one task runs at a time: of those that have
//  something to do the most urgent one, and equally urgent ones take turns, 1 ms each. In the
//  lab every task is a Fiber with a clock of its own; whoever wants to go on while his core is
//  busy waits until it is free (Machine::goOn asks the functions here). A task that sleeps, or
//  waits for something, leaves its core to the others. An Uno has no tasks, but interrupts, which
//  take loop()'s time in the same way.
//
//  And what tasks tell each other with: queues, semaphores and mutexes (a semaphore is a
//  queue whose items are nothing), groups of bits, and the note that each task can be sent.
//  Whoever has to wait for one of them is parked until something changes, and looks again.
// =============================================================================
#include "machine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ckt {

namespace {

constexpr double kTick = 1e-3;  // s

long long tickAt(const Machine& m, double t) { return static_cast<long long>(std::floor((t - m.began) / kTick + 1e-6)); }

}  // namespace

// ---- Two cores -------------------------------------------------------------------------------------------------------------------------------------
int Machine::coreOf(const Fiber& f) const { return f.core < 2 ? f.core : cores[0].busy <= cores[1].busy ? 0 : 1; }
// Two that could go on at the same moment: is it g's turn and not f's?
bool Machine::sooner(const Fiber& g, const Fiber& f) const {
    const int c = coreOf(g);
    if (c != coreOf(f)) return false;
    if (g.priority != f.priority) return g.priority > f.priority;
    const Core& k = cores[c];
    if ((k.runs == g.number || k.runs == f.number) && tickAt(*this, k.since) == tickAt(*this, g.clock)) return k.runs == g.number;
    return g.turn < f.turn;
}
// This one goes on. Until when may it, before somebody else has to be asked?
double Machine::runsUntil(Fiber& f, double until) {
    const int c = f.on = coreOf(f);
    Core&     k = cores[c];
    if (f.clock > k.busy + 1e-9 || f.priority == 0) k.idle = f.clock;
    const long long tick = tickAt(*this, f.clock);
    if (k.runs != f.number || tickAt(*this, k.since) != tick) k.runs = f.number, k.since = f.clock, f.turn = ++turns;
    const double ends = began + static_cast<double>(tick + 1) * kTick;
    double       most = until;
    for (const auto& g : fibers) {
        if (g.get() == &f || g->done || g->idle || masked(*g)) continue;
        if (coreOf(*g) != c || g->priority > f.priority) most = std::min(most, g->clock + 2e-6);
        else if (g->priority == f.priority) most = std::min(most, std::max(g->clock, ends));
    }
    for (const Job& j : jobs) most = std::min(most, j.when + 2e-6);
    return most;
}
// It has gone on: so long its core was busy. An ESP32's first core has a watchdog that wants to see it idle now and then.
void Machine::hasRun(const Fiber& f) {
    Core& k = cores[f.on];
    k.busy  = std::max(k.busy, f.clock <= f.napTo + 1e-6 ? f.napFrom : f.clock);
    if (f.priority >= kUrgent && f.frames.empty()) k.busy += pace.intBits == 16 ? 2e-6 : 1e-6;  // (and the way out of an interrupt)
    if (pair && f.on == 0 && k.busy - k.idle > 5.0 && !over)
        reboot(f.clock, "(the watchdog of core 0: a task has kept that core busy for 5 s without a pause, such as vTaskDelay(1). The board starts again)\n", 6);
}
// An interrupt has to wait until the one before it has come to its end, and while somebody does not want to be disturbed on its core. In MicroPython the
// program itself stands still while a function is at work that an interrupt has called, also if that one sleeps.
bool Machine::masked(const Fiber& g) const {
    const bool itself = g.main && language == Language::MicroPython;
    if (!itself && (g.priority < kUrgent || g.begun)) return false;
    const int by = calling[pair ? coreOf(g) : 0];
    return (by != 0 && by != g.number) || (!itself && alone != 0 && alone != g.number && (!pair || coreOf(g) == aloneOn));
}
void Machine::unmask(double at) {
    for (const auto& g : fibers)
        if (masked(*g)) g->clock = std::max(g->clock, at), joined_ = true;  // (they come at once)
    alone = aloneTimes = 0;
    stir(at);
}
Fiber* Machine::fiber(int number) const {
    for (const auto& g : fibers)
        if (g->number == number && !g->done) return g.get();
    return nullptr;
}
// It does nothing until then, and its core is free.
void naps(Fiber& f, double until) {
    if (f.clock > f.napTo + 1e-6) f.napFrom = f.clock;
    if (f.workFrom >= 0.0) f.worked += std::max(0.0, f.clock - f.workFrom);  // (what it has computed up to here is work, what it sleeps is not)
    f.napTo = f.clock = std::max(f.clock, until);
    if (f.workFrom >= 0.0) f.workFrom = f.clock;
}
// The instruction that it is at has to wait, and will be tried once more: whatever its clock has gone on within it was waiting, for a time, a pin
// or a bus, and the processor was free meanwhile.
// (One that has only got ahead of the circuit, and has to let it catch up before it looks at a pin, has not moved its clock: that one is at work.)
void idled(Fiber& f, double step) {
    f.stalled = f.clock > f.stepAt + 1.5 * step;
    if (f.workFrom < 0.0) return;
    f.worked += std::max(0.0, f.stepAt - f.workFrom), f.workFrom = f.clock;
}
// FreeRTOS counts in ticks, and wakes a task at one of them: with delay(10) in it a loop comes round every 10 ms, however long the rest takes.
double tickAfter(const Machine& m, double t, double ticks) { return ticks < 0.5 ? t : m.began + (static_cast<double>(tickAt(m, t)) + std::floor(ticks + 0.5)) * kTick; }

namespace {

Did fStart(Call& c) {  // a function, its arguments, on which core (2: whichever is free), how urgent: the number of the task, or 0
    std::vector<Value> args;
    if (c.n < 2 || !c.m.iterate(c.pos[1], args)) return c.n < 2 ? c.raise("TypeError", "a function and its arguments are needed") : Did::Raise;
    Fiber* const f = c.m.spawn(Value(c.pos[0]), std::move(args), c.f.clock + 40.0 * c.m.pace.instruction);  // (so long its handle needs to get into its variable)
    if (!f) return c.give(Value::of(0));
    f->core = static_cast<int>(std::clamp(c.whole(2, nullptr, 2), 0ll, 2ll)), f->priority = f->own = static_cast<int>(std::clamp(c.whole(3, nullptr, 1), 0ll, 24ll));
    return c.give(Value::of(f->number));
}
enum { kState, kEnds, kStops, kGoes, kUrgency, kUrge, kWhere, kHowMany };
Did fTask(Call& c) {  // the number of a task, what is wanted of it, a value
    Machine&     m    = c.m;
    const int    what = static_cast<int>(c.whole(1, nullptr, 0));
    Fiber* const f    = m.fiber(static_cast<int>(c.whole(0, nullptr, 0)));
    if (what == kHowMany) return c.give(Value::of(static_cast<long long>(std::count_if(m.fibers.begin(), m.fibers.end(), [](const auto& g) { return !g->done && g->priority < kUrgent; }))));
    if (what == kState) return c.give(Value::of(!f ? 4 : f->idle ? 3 : f == &c.f ? 0 : f->parked >= 0.0 || f->clock > c.f.clock + 1e-5 ? 2 : 1));  // running, ready, waiting, halted, gone
    if (!f) return c.give(Value::of(-1));
    if (what == kEnds) {
        f->done = true, c.f.stage = 0;
        for (int& by : m.calling) by = by == f->number ? 0 : by;
        if (f == &c.f) return Did::Again;
        m.stir(c.f.clock);
    } else if (what == kStops) {
        if (f == &c.f && f->stage == 1) return f->stage = 0, c.give(Value::of(1));  // (it goes on)
        f->idle = true, naps(*f, f->clock);
        if (f == &c.f) return f->stage = 1, m.asksAnew(), Did::Again;
    } else if (what == kGoes) {
        if (!f->idle) return c.give(Value::of(0));
        f->idle = false, f->clock = std::max(f->clock, c.f.clock), f->napTo = std::max(f->napTo, f->clock);
        m.asksAnew();
    } else if (what == kUrge) {
        f->own = static_cast<int>(std::clamp(c.whole(2, nullptr, 1), 0ll, 24ll)), f->priority = f->own;
        m.asksAnew();
    } else if (what == kUrgency) return c.give(Value::of(f->own));
    else if (what == kWhere) return c.give(Value::of(f->on));
    return c.give(Value::of(1));
}
Did fNap(Call& c) { return naps(c.f, tickAfter(c.m, c.f.clock, c.num(0, nullptr, 0.0))), c.nothing(); }  // so many ticks
Did fYield(Call& c) {  // others that are as urgent may go first
    c.m.cores[c.f.on].since = -1e9;
    return c.m.asksAnew(), c.nothing();
}
// Nobody else goes on in such a part of the program, and no interrupt comes in between.
Did fEnter(Call& c) {
    Machine& m = c.m;
    const bool served = c.f.priority < kUrgent && std::any_of(m.fibers.begin(), m.fibers.end(), [&](const auto& g) { return g->priority >= kUrgent && g->begun && !g->done && (!m.pair || m.coreOf(*g) == c.f.on); });
    if ((m.alone != 0 && m.alone != c.f.number) || served) return parks(c.f, kForever), Did::Again;  // (an interrupt that is being served comes to its end first)
    c.f.stage = 0;
    m.alone = c.f.number, m.aloneOn = c.f.on, ++m.aloneTimes;
    return c.nothing();
}
Did fLeave(Call& c) {
    if (c.m.alone == c.f.number && --c.m.aloneTimes <= 0) c.m.unmask(c.f.clock);
    return c.nothing();
}

// ---- What they tell each other with ----------------------------------------------------------------------------------------------------------------
double patience(const Call& c, int i) {  // s; below 0: for ever
    const double s = c.num(i, nullptr, 0.0);
    return s < 0.0 ? kForever : s;
}
Gadget* postOf(Call& c) {
    if (c.n > 0 && c.pos[0].is(Sort::Gadget) && static_cast<Gadget*>(c.pos[0].o)->thing == Thing::Post) return static_cast<Gadget*>(c.pos[0].o);
    return c.raise("RuntimeError", "this queue, semaphore or group has not been created"), nullptr;
}
std::vector<Value>& itemsOf(Gadget& g) { return static_cast<List*>(g.call[0].o)->v; }
// flag[0]: a mutex, flag[1]: which its holder may take once more; num[0]: how many items it holds at most, num[1]: the task that has the mutex, num[2]: how often
Did fQueue(Call& c) {  // how many it holds, how many are in it now, 1: a mutex, 2: one that can be taken several times
    Gadget* const g = c.m.make<Gadget>(Thing::Post, "Queue");
    c.out           = Value::of(static_cast<Object*>(g));
    g->num[0]       = static_cast<double>(std::clamp(c.whole(0, nullptr, 1), 1ll, 1000000ll));
    g->call[0]      = c.m.list(std::vector<Value>(static_cast<size_t>(std::clamp(c.whole(1, nullptr, 0), 0ll, 100000ll)), Value::none()));
    g->flag[0] = c.whole(2, nullptr, 0) > 0, g->flag[1] = c.whole(2, nullptr, 0) > 1;
    return Did::Done;
}
Did fPut(Call& c) {  // queue, item, s that it may take, 1: before the others, 2: instead of them. Is it in?
    Gadget* const g = postOf(c);
    if (!g) return Did::Raise;
    const long long how = c.whole(3, nullptr, 0);
    if (g->flag[0]) {
        if (static_cast<int>(g->num[1]) == 0) return c.give(Value::of(false));
        if (static_cast<int>(g->num[1]) != c.f.number) return c.raise("RuntimeError", "only the task that has taken a mutex can give it back: between two tasks, or from an interrupt, it has to be a semaphore (xSemaphoreCreateBinary)");
        if (--g->num[2] > 0.0) return c.give(Value::of(true));
        g->num[1] = g->num[2] = 0.0, c.f.priority = c.f.own;
    }
    std::vector<Value>& all = itemsOf(*g);
    if (how != 2 && static_cast<double>(all.size()) >= g->num[0]) {
        if (!parks(c.f, patience(c, 2))) return Did::Again;
        return c.f.stage = 0, c.give(Value::of(false));
    }
    c.f.stage = 0;
    if (how == 2) all.clear();
    c.m.hold(sizeof(Value));
    all.insert(how == 1 ? all.begin() : all.end(), c.n > 1 ? c.pos[1] : Value::none());
    return c.m.stir(c.f.clock), c.give(Value::of(true));
}
Did fTake(Call& c) {  // queue, a list that gets the item or None, s that it may take, is it to stay in the queue? Was there one?
    Gadget* const g = postOf(c);
    if (!g) return Did::Raise;
    if (g->flag[1] && static_cast<int>(g->num[1]) == c.f.number) return ++g->num[2], c.give(Value::of(true));
    std::vector<Value>& all = itemsOf(*g);
    if (all.empty()) {
        Fiber* const h = g->flag[0] ? c.m.fiber(static_cast<int>(g->num[1])) : nullptr;  // whoever has the mutex becomes as urgent as those who want it
        const bool   up = parks(c.f, patience(c, 2));
        if (h && h != &c.f) h->priority = up ? h->own : std::max(h->priority, c.f.priority);
        if (!up) return Did::Again;
        return c.f.stage = 0, c.give(Value::of(false));
    }
    c.f.stage = 0;
    if (c.n > 1 && c.pos[1].is(Sort::List)) static_cast<List*>(c.pos[1].o)->v.push_back(all.front());
    if (c.yes(3, nullptr, false)) return c.give(Value::of(true));
    all.erase(all.begin());
    if (g->flag[0]) g->num[1] = c.f.number, g->num[2] = 1.0;
    return c.m.stir(c.f.clock), c.give(Value::of(true));
}
Did fCount(Call& c) {  // how many are in it, and how many it holds
    Gadget* const g = postOf(c);
    return !g ? Did::Raise : c.give(c.m.list({Value::of(static_cast<long long>(itemsOf(*g).size())), Value::of(static_cast<long long>(g->num[0])), Value::of(static_cast<long long>(g->num[1]))}, Sort::Tuple));
}
Did fEmpty(Call& c) {
    Gadget* const g = postOf(c);
    if (!g) return Did::Raise;
    return itemsOf(*g).clear(), c.m.stir(c.f.clock), c.nothing();
}
// ---- Bits. num[0]: those that are set; call[0]: who waits for which, [task, bits, all of them?, are they cleared then?, what they were when it had them]
bool met(long long is, long long wanted, bool all) { return all ? (is & wanted) == wanted : (is & wanted) != 0; }
Did fGroup(Call& c) {
    Gadget* const g = c.m.make<Gadget>(Thing::Post, "EventGroup");
    c.out           = Value::of(static_cast<Object*>(g));
    g->call[0]      = c.m.list({});
    return Did::Done;
}
Did fBits(Call& c) {  // group, bits to set, bits to clear: what they are then
    Gadget* const g = postOf(c);
    if (!g) return Did::Raise;
    long long is = static_cast<long long>(g->num[0]), gone = 0;
    is = (is & ~c.whole(2, nullptr, 0)) | (c.whole(1, nullptr, 0) & 0xffffffff);
    auto& all = itemsOf(*g);
    all.erase(std::remove_if(all.begin(), all.end(), [&](const Value& v) { return !c.m.fiber(static_cast<int>(static_cast<List*>(v.o)->v[0].i)); }), all.end());
    for (const Value& v : all) {  // (each of them sees what is set now, whatever the others clear)
        auto& w = static_cast<List*>(v.o)->v;
        if (w[4].i >= 0 || !met(is, w[1].i, w[2].i != 0)) continue;
        w[4] = Value::of(is);
        if (w[3].i) gone |= w[1].i;
    }
    g->num[0] = static_cast<double>(is & ~gone);
    return c.m.stir(c.f.clock), c.give(Value::of(is));
}
Did fAwait(Call& c) {  // group, bits, are they to be cleared then?, all of them or one?, s that it may take: what is set
    Gadget* const g = postOf(c);
    if (!g) return Did::Raise;
    auto&           all    = itemsOf(*g);
    const long long is     = static_cast<long long>(g->num[0]), wanted = c.whole(1, nullptr, 0);
    const bool      clears = c.yes(2, nullptr, false), every = c.yes(3, nullptr, false);
    const auto      mine   = std::find_if(all.begin(), all.end(), [&](const Value& v) { return static_cast<List*>(v.o)->v[0].i == c.f.number; });
    if (c.f.stage == 0) {
        if (mine != all.end()) all.erase(mine);
        if (met(is, wanted, every)) return g->num[0] = static_cast<double>(clears ? is & ~wanted : is), c.give(Value::of(is));
        if (patience(c, 4) <= 0.0) return c.give(Value::of(is));
        all.push_back(c.m.list({Value::of(c.f.number), Value::of(wanted), Value::of(every ? 1 : 0), Value::of(clears ? 1 : 0), Value::of(-1)}));
        return parks(c.f, patience(c, 4)), Did::Again;
    }
    const long long had = mine != all.end() ? static_cast<List*>(mine->o)->v[4].i : is;
    if (had < 0 && !parks(c.f, patience(c, 4))) return Did::Again;
    if (mine != all.end()) all.erase(mine);
    return c.f.stage = 0, c.give(Value::of(had < 0 ? is : had));
}
// ---- The note that a task is sent. num[0]: its value; flag[0]: it is new
Did fNote(Call& c) { return c.give(Value::of(static_cast<Object*>(c.m.make<Gadget>(Thing::Post, "Notification")))); }
Did fTell(Call& c) {  // note, value, 0: nothing changes, 1: these bits are set, 2: one more, 3: this is its value, 4: unless one has not been read
    Gadget* const g = postOf(c);
    if (!g) return Did::Raise;
    const long long was = static_cast<long long>(g->num[0]), v = c.whole(1, nullptr, 0) & 0xffffffff, how = c.whole(2, nullptr, 2);
    if (how == 4 && g->flag[0]) return c.give(Value::of(false));
    g->num[0]  = static_cast<double>((how == 1 ? was | v : how == 2 ? was + 1 : how > 2 ? v : was) & 0xffffffff);
    g->flag[0] = true;
    return c.m.stir(c.f.clock), c.give(Value::of(true));
}
Did fTold(Call& c) {  // note, bits to clear before and after, s that it may take: was there one?, its value
    Gadget* const g = postOf(c);
    if (!g) return Did::Raise;
    const auto less = [&](int i) { g->num[0] = static_cast<double>(static_cast<long long>(g->num[0]) & ~c.whole(i, nullptr, 0) & 0xffffffff); };
    if (c.f.stage == 0 && !g->flag[0]) less(1);
    if (!g->flag[0] && !parks(c.f, patience(c, 3))) return Did::Again;
    c.f.stage     = 0;
    const bool is = g->flag[0];
    c.out         = c.m.list({Value::of(is), Value::of(static_cast<long long>(g->num[0]))}, Sort::Tuple);
    if (is) less(2);
    return g->flag[0] = false, Did::Done;
}
Did fHeard(Call& c) {  // note, is it to be 0 then, or one less?, s that it may take: the value that it had
    Gadget* const g = postOf(c);
    if (!g) return Did::Raise;
    if (g->num[0] <= 0.0 && !parks(c.f, patience(c, 2))) return Did::Again;
    c.f.stage          = 0;
    const long long is = static_cast<long long>(g->num[0]);
    if (is > 0) g->num[0] = c.yes(1, nullptr, true) ? 0.0 : static_cast<double>(is - 1);
    return g->flag[0] = false, c.give(Value::of(is));
}

const std::vector<Entry> kTasks = {
    {"start", fStart, 0, 0}, {"task", fTask, 0, 0}, {"nap", fNap, 0, 0}, {"give_way", fYield, 0, 0}, {"enter", fEnter, 0, 0}, {"leave", fLeave, 0, 0},
    {"queue", fQueue, 0, 0}, {"put", fPut, 0, 0}, {"take", fTake, 0, 0}, {"count", fCount, 0, 0}, {"empty", fEmpty, 0, 0},
    {"group", fGroup, 0, 0}, {"bits", fBits, 0, 0}, {"wait", fAwait, 0, 0}, {"note", fNote, 0, 0}, {"tell", fTell, 0, 0}, {"told", fTold, 0, 0}, {"heard", fHeard, 0, 0},
    {"STATE", nullptr, kState, 'i'}, {"END", nullptr, kEnds, 'i'}, {"STOP", nullptr, kStops, 'i'}, {"GO", nullptr, kGoes, 'i'}, {"PRIORITY", nullptr, kUrgency, 'i'},
    {"URGE", nullptr, kUrge, 'i'}, {"CORE", nullptr, kWhere, 'i'}, {"HOW_MANY", nullptr, kHowMany, 'i'}};

}  // namespace

const std::vector<Entry>& taskEntries() { return kTasks; }

}  // namespace ckt
