// =============================================================================
//  circuit/infrared_python.cpp  -  remote controls, as the programs see them: _ir
// =============================================================================
//  A Hearing belongs to the pin that a receiver's OUT leads to. It does what the
//  libraries for Arduinos do fifty microseconds after fifty microseconds: it counts
//  how long the pin is low and high, and when nothing has come for 8 ms what it has is
//  a message. Until the program has fetched that and says "resume", it is deaf.
//
//  The other way round a pin flickers: as the real libraries do it with a timer or
//  with waiting, each period of the carrier is two edges at the pin.
// =============================================================================
#include "infrared.hpp"
#include "machine.hpp"

#include <algorithm>
#include <cmath>

namespace ckt {

namespace {

struct Hearing : Gadget {
    enum State { Idle, Light, Dark, Whole };
    State            state = Idle;
    std::vector<int> ticks;             // the pause before it, light, darkness, light ...
    double           since = -1e3;      // s: when the light came or went last; before a message: when it went
    double           begun = 0.0;       // from there its ticks are counted
    double           tick  = 5e-5;      // s; 0: nobody counts any more
    double           usual = 5e-5;
    int              led   = -1;        // a light that shows what comes
    size_t           room  = 200;
    bool             runs = false, full = false;
    bool             waits  = true;     // it begins only after such a pause
    bool             counts = false;    // a timer counts for it that others need, too
    int              taken  = 0;        // and now they have it: see RayUse
    int              lost   = 0;        // flashes that came while a message was waiting
    double           wholeAt = -1.0;    // s: since then it waits
    bool             read   = false;
    Tongue           refused = Tongue::Unknown;
    std::string      nameless;          // see RayUse
    Hearing() : Gadget(Thing::Hearing, "Hearing") {}

    int              pause = 160;       // ticks: so long a darkness ends a message
    int  between(double a, double b) const { return static_cast<int>(std::min(65535.0, std::floor((b - begun) / tick) - std::floor((a - begun) / tick))); }
    void upTo(double t) {
        if (state == Dark && tick > 0.0 && between(since, t) > pause) state = Whole, lost = 0, read = false, wholeAt = since + pause * tick;
    }
    void sees(bool light, double t) {
        if (tick <= 0.0) return;
        upTo(t);
        if (state == Light || state == Dark) {
            if (ticks.size() < room) ticks.push_back(std::max(1, between(since, t)));
            else full = true;
            if (full) lost = 0, read = false, wholeAt = t;
            state = full ? Whole : light ? Light : Dark;
        } else if (state == Idle && light && (!waits || between(since, t) > pause)) {
            ticks.assign(1, between(since, t)), full = false, state = Light;
        } else if (light) {
            return void(++lost);  // (the middle of something: it waits until that is over)
        }
        since = t;
    }
};

Hearing& mine(Call& c) { return *static_cast<Hearing*>(c.self.o); }
// Everyone who listens for this program
template <class Fn> void listeners(const Machine& m, const Fn& fn) {
    for (const Watch& w : m.watches)
        if (w.owner.is(Sort::Gadget) && static_cast<Gadget*>(w.owner.o)->thing == Thing::Hearing) fn(*static_cast<Hearing*>(w.owner.o));
}
int      pinOf(Call& c, int k) {  // its number, or MicroPython's Pin
    const Value* v = c.get(k, nullptr);
    return v && v->is(Sort::Gadget) && static_cast<Gadget*>(v->o)->thing == Thing::Pin ? static_cast<Gadget*>(v->o)->pins[0] : static_cast<int>(c.whole(k, nullptr, -1));
}
void     leaves(Machine& m, Hearing& h) {
    m.watches.erase(std::remove_if(m.watches.begin(), m.watches.end(), [&h](const Watch& w) { return w.owner.o == &h; }), m.watches.end());
    h.runs = false;
}
Did hBegin(Call& c) {  // begin(as if nothing had been before)
    Hearing& h = mine(c);
    if (!c.m.pins.exists(h.pins[0])) return c.raise("ValueError", "this board has no pin " + std::to_string(h.pins[0]));
    leaves(c.m, h);
    c.f.clock += 2.0 * c.m.pace.pin;
    if (c.m.pins.input(h.pins[0], PinHost::None, c.f.clock)) c.m.acted(c.f.clock);
    Watch w;
    w.gpio = h.pins[0], w.rising = w.falling = true, w.owner = c.self;
    c.m.addWatch(w);
    for (int p : {3, 11})  // (it sets the timer up anew)
        if (h.counts && std::find(c.m.timed.begin(), c.m.timed.end(), p) != c.m.timed.end() && c.m.pins.output(p, false, c.f.clock)) c.m.acted(c.f.clock);
    h.runs = true, h.begun = c.f.clock, h.tick = h.usual, h.taken = 0, h.since = c.yes(0, nullptr, true) ? c.f.clock : std::max(h.since, c.f.clock - 3.0);
    if (h.state != Hearing::Whole) h.state = Hearing::Idle;
    return c.nothing();
}
Did hStop(Call& c) { return leaves(c.m, mine(c)), c.nothing(); }
Did hRuns(Call& c) { return c.give(Value::of(mine(c).runs)); }
Did hRead(Call& c) {  // (ticks, was there no room for all of it?), or None
    Hearing& h = mine(c);
    if (h.runs) h.upTo(c.f.clock);
    if (h.state != Hearing::Whole) return c.nothing();
    h.read = true;
    std::vector<Value> all;
    for (int t : h.ticks) all.push_back(Value::of(t));
    return c.give(c.m.list({c.m.list(std::move(all)), Value::of(h.full)}, Sort::Tuple));
}
Did hResume(Call& c) {
    Hearing& h = mine(c);
    if (h.runs) h.upTo(c.f.clock);
    if (h.state == Hearing::Whole) h.state = Hearing::Idle, h.ticks.clear();
    return c.nothing();
}
Did hIdle(Call& c) {
    Hearing& h = mine(c);
    if (h.runs) h.upTo(c.f.clock);
    return c.give(Value::of(h.state == Hearing::Idle || h.state == Hearing::Whole));
}
Did hLed(Call& c) { return mine(c).led = static_cast<int>(c.whole(0, nullptr, -1)), c.nothing(); }
Did hTell(Call& c) {  // tell(the function that is called when a message is there)
    c.m.stopJobs(&mine(c));
    return mine(c).call[0] = c.n > 0 ? c.pos[0] : Value::none(), c.nothing();
}
Did hNameless(Call& c) { return mine(c).nameless = c.n > 0 && c.pos[0].is(Sort::Str) ? static_cast<Str*>(c.pos[0].o)->s : std::string(), c.nothing(); }

// hearing(pin, a light that follows it or -1, for so many lengths it has room, ticks of darkness that end a message, µs of a tick, how):
// how is 0: every change interrupts the program, 1: a timer looks at it, and waits for a pause first, 2: and that is an Uno's timer 2
Did iHearing(Call& c) {
    Hearing* const h = c.m.make<Hearing>();
    h->pins[0] = pinOf(c, 0), h->led = static_cast<int>(c.whole(1, nullptr, -1)), h->room = static_cast<size_t>(std::clamp(c.whole(2, nullptr, 200), 4ll, 5000ll));
    h->pause = static_cast<int>(std::clamp(c.whole(3, nullptr, 160), 4ll, 60000ll));
    h->usual = h->tick = 1e-6 * std::clamp(c.num(4, nullptr, 50.0), 1.0, 1000.0), h->waits = c.whole(5, nullptr, 1) > 0, h->counts = c.whole(5, nullptr, 1) > 1;
    return c.give(Value::of(static_cast<Object*>(h)));
}
Flash flashIn(Call& c, int k) {  // language, address, command, extra, bits, flags
    Flash f;
    f.tongue  = static_cast<Tongue>(std::clamp(c.whole(k, nullptr, 0), 0ll, static_cast<long long>(Tongue::kCount) - 1));
    f.address = static_cast<int>(c.whole(k + 1, nullptr, 0) & 0xffff), f.command = c.whole(k + 2, nullptr, 0), f.extra = static_cast<int>(c.whole(k + 3, nullptr, 0) & 0xffff);
    f.bits    = static_cast<int>(c.whole(k + 4, nullptr, 0) & 0xff), f.flags = static_cast<int>(c.whole(k + 5, nullptr, 0) & 0xff);
    return f;
}
Did iUnderstand(Call& c) {  // understand(ticks, what came before it, the languages that count): (understood?, language, address, command, extra, bits, flags, raw)
    std::vector<Value> all;
    std::vector<int>   ticks;
    if (!c.m.iterate(c.pos[0], all)) return Did::Raise;
    for (const Value& v : all) ticks.push_back(static_cast<int>(v.real()));
    if (ticks.size() < 2) ticks.resize(2, 0);
    const Flash last = flashIn(c, 1);
    Flash       f;
    const auto  only  = static_cast<unsigned>(c.whole(7, nullptr, -1) & 0xffffffffll);
    const bool  clear = understood(ticks, last, f, only);
    Flash       other;  // (is it a language that the program does not want?)
    const bool  odd = !clear && ticks.size() > 9 && understood(ticks, Flash(), other) && other.tongue > Tongue::Distance;
    listeners(c.m, [&](Hearing& h) { h.refused = odd ? other.tongue : Tongue::Unknown; });
    return c.give(c.m.list({Value::of(clear), Value::of(static_cast<int>(f.tongue)), Value::of(f.address), Value::of(f.command), Value::of(f.extra), Value::of(f.bits), Value::of(f.flags), Value::of(static_cast<long long>(f.raw))}, Sort::Tuple));
}
Did lengths(Call& c, const std::vector<double>& us) {
    std::vector<Value> all;
    for (double x : us) all.push_back(Value::of(static_cast<int>(std::lround(x))));
    return c.give(c.m.list(std::move(all)));
}
Did iFlashes(Call& c) { return lengths(c, flashesOf(flashIn(c, 0), c.yes(6, nullptr, false))); }  // flashes(language, address, command, extra, bits, flags, the key stays down)
Did iBits(Call& c) {  // bits(language, raw, how many, the highest comes first, with its beginning)
    return lengths(c, flashesOfBits(flashIn(c, 0).tongue, static_cast<std::uint64_t>(c.whole(1, nullptr, 0)), static_cast<int>(std::clamp(c.whole(2, nullptr, 32), 0ll, 64ll)), c.yes(3, nullptr, true), c.yes(4, nullptr, true)));
}
Did iTurned(Call& c) {  // turned(raw, bits): the first bit the last one
    Flash f;
    f.raw = static_cast<std::uint64_t>(c.whole(0, nullptr, 0)), f.bits = static_cast<int>(std::clamp(c.whole(1, nullptr, 32), 0ll, 64ll));
    return c.give(Value::of(static_cast<long long>(f.asBefore())));
}
// send(pin, kHz (0: no flickering), % of each period, µs of light, darkness, light ..., a light that follows or -1, wait for it?): gives how long that takes, in s
Did iSend(Call& c) {
    const int          p = pinOf(c, 0), led = static_cast<int>(c.whole(4, nullptr, -1));
    const double       khz = std::clamp(c.num(1, nullptr, 38.0), 0.0, 500.0), share = std::clamp(0.01 * c.num(2, nullptr, 33.0), 0.01, 1.0);
    const double       period = khz > 0.0 && share < 1.0 ? 1e-3 / khz : 0.0;
    std::vector<Value> all;
    if (!c.m.pins.exists(p)) return c.raise("ValueError", "this board has no pin " + std::to_string(p));
    if (!c.m.iterate(c.pos[3], all)) return Did::Raise;
    std::vector<double> edges, shown;
    double              at = c.f.clock += c.m.pace.pin;
    for (size_t k = 0; k < all.size() && k < 5000; ++k) {
        const double s = 1e-6 * std::clamp(all[k].real(), 0.0, 1e6);
        if (k % 2 == 0 && s > 0.0) {
            const long n = period > 0.0 ? std::max(1l, std::lround(s / period)) : 1;
            for (long i = 0; i < n; ++i) {
                const double from = at + static_cast<double>(i) * period;
                edges.push_back(from), edges.push_back(from + (period > 0.0 ? share * period : s));
            }
            if (led >= 0) shown.push_back(at), shown.push_back(at + s);
        }
        at += s;
    }
    if (c.m.pins.wave(p, false, edges, c.f.clock)) c.m.acted(c.f.clock);
    if (led >= 0 && c.m.pins.wave(led, false, shown, c.f.clock)) c.m.acted(c.f.clock);
    const double lasts = at - c.f.clock;
    if (c.yes(5, nullptr, true)) naps(c.f, at);
    return c.give(Value::of(lasts));
}
template <int What>
Did iOf(Call& c) {
    const Tongue t = flashIn(c, 0).tongue;
    if constexpr (What == 0) return c.give(c.m.str(tongueName(t)));
    else if constexpr (What == 1) return c.give(Value::of(static_cast<int>(tongueKilohertz(t))));
    else return c.give(Value::of(tonguePeriod(t)));
}
const std::vector<Entry> kInfrared = {{"hearing", iHearing, 0, 0}, {"understand", iUnderstand, 0, 0}, {"flashes", iFlashes, 0, 0}, {"bits", iBits, 0, 0}, {"turned", iTurned, 0, 0}, {"send", iSend, 0, 0},
                                      {"name", iOf<0>, 0, 0}, {"khz", iOf<1>, 0, 0}, {"period", iOf<2>, 0, 0}};

}  // namespace

const std::vector<Entry>& infraredEntries() { return kInfrared; }
NativeFn                  infraredMethod(const std::string& name) {
    static const struct {
        const char* name;
        NativeFn    fn;
    } kMethods[] = {{"begin", hBegin}, {"stop", hStop}, {"runs", hRuns}, {"read", hRead}, {"resume", hResume}, {"idle", hIdle}, {"led", hLed}, {"tell", hTell}, {"nameless", hNameless}};
    for (const auto& k : kMethods)
        if (name == k.name) return k.fn;
    return nullptr;
}
// Its message is over when nothing has come for a while: when will that be?
void infraredEnd(Machine& m, Gadget& g) {
    const Hearing& h = static_cast<Hearing&>(g);
    Job            j;
    j.kind = Job::Over, j.gadget = Value::of(static_cast<Object*>(&g)), j.when = h.since + (h.pause + 2) * h.tick;
    m.addJob(j);
}
double infraredOver(Machine& m, Gadget& g, double now) {  // gives when to look again
    Hearing& h = static_cast<Hearing&>(g);
    if (h.state == Hearing::Light) return now + h.pause * h.tick;
    if (h.state != Hearing::Dark) return kForever;
    if (const double end = h.since + (h.pause + 2) * h.tick; end > now + 1e-9) return end;
    h.upTo(now);
    m.serve(h.call[0], {}, now);
    return kForever;
}
// The light at its receiver has come or gone.
void infraredEdge(Machine& m, Gadget& g, bool high, double at) {
    Hearing& h = static_cast<Hearing&>(g);
    const bool was = h.state == Hearing::Whole;
    h.sees(!high, at);
    if (const Value& fn = h.call[0]; !fn.isNone() && !fn.nothing()) {
        if (!was && h.state == Hearing::Whole) m.serve(fn, {}, at);  // (there is no room for more)
        else if (h.state == Hearing::Dark && !m.hasJob(&h)) infraredEnd(m, h);
    }
    if (h.led >= 0 && m.pins.output(h.led, !high, at + 2.5e-5)) m.acted(at + 2.5e-5);  // (it looks every 50 µs)
}
// An Uno counts the ticks with the timer that tone() needs, and that makes the PWM of its pins 3 and 11. Whoever takes it makes them longer,
// or there are none any more (0 s), until the library sets it up anew.
void infraredTimer(Machine& m, int by, double tick) {
    listeners(m, [&](Hearing& h) {
        if (h.counts && h.runs) h.tick = tick < 0.0 ? h.tick : tick, h.taken = by;
    });
}
bool infraredCounts(const Machine& m) {
    bool any = false;
    return listeners(m, [&](const Hearing& h) { any = any || (h.counts && h.runs); }), any;
}
std::vector<RayUse> infraredUses(const Machine& m) {
    std::vector<RayUse> all;
    listeners(m, [&](const Hearing& h) {
        const bool waits = h.state == Hearing::Whole;
        if (h.runs) all.push_back({h.pins[0], h.taken, waits ? h.lost : 0, waits && h.read, waits ? h.wholeAt : -1.0, h.refused == Tongue::Unknown ? "" : tongueName(h.refused), h.nameless});
    });
    return all;
}

}  // namespace ckt
