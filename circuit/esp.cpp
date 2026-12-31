// =============================================================================
//  circuit/esp.cpp  -  sleep, restarts and other things that a small board can do
// =============================================================================
//  The module _esp, which the libraries for sketches and MicroPython use. In a deep sleep
//  only a clock and a few pins of an ESP32 are awake, and it needs hardly any current; when
//  the time is over or a pin changes it starts anew, and finds out why it did, and what it
//  has put aside. What stays through a restart lies in PinHost::Origin.
// =============================================================================
#include "buses.hpp"
#include "machine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ckt {

namespace {

Did wOrigin(Call& c) {  // why the program runs: (cause, what has ended the sleep, which pins), see PinHost::Origin
    const PinHost::Origin& o = c.m.pins.origin();
    return c.give(c.m.list({Value::of(o.cause), Value::of(o.woke), Value::of(static_cast<long long>(o.pins))}, Sort::Tuple));
}
Did wKept(Call& c) {  // kept(name): these bytes, or None; kept(name, bytes)
    std::map<std::string, std::string>& all  = c.m.pins.origin().kept;
    const std::string                   name = c.n > 0 && c.pos[0].is(Sort::Str) ? static_cast<Str*>(c.pos[0].o)->s : "";
    if (c.n > 1) {
        if (!c.pos[1].is(Sort::Bytes)) return c.raise("TypeError", "bytes are needed");
        const Bytes& b = *static_cast<Bytes*>(c.pos[1].o);
        return all[name] = std::string(b.data(), b.size()), c.nothing();
    }
    const auto it = all.find(name);
    return it == all.end() ? c.nothing() : c.give(c.m.data(it->second, Bytes::Fixed));
}
// s (below 0: no time), a pin (-1: none), its level, several pins, 1: one of them high (0: all of them low), those pulled up, those pulled down
PinHost::Slumber slumberOf(const Call& c) {
    PinHost::Slumber s;
    const double     most = c.num(0, nullptr, -1.0);
    if (most >= 0.0) s.until = c.f.clock + most;
    s.pin = static_cast<int>(c.whole(1, nullptr, -1)), s.high = c.whole(2, nullptr, 1) != 0;
    s.several = static_cast<std::uint64_t>(c.whole(3, nullptr, 0)), s.any = c.whole(4, nullptr, 0) != 0;
    s.up = static_cast<std::uint64_t>(c.whole(5, nullptr, 0)), s.down = static_cast<std::uint64_t>(c.whole(6, nullptr, 0));
    return s;
}
Did wSleep(Call& c) { return c.m.slumber(c.f.clock, slumberOf(c)), c.nothing(); }  // deeply: the program is over, and begins anew afterwards
Did wRest(Call& c) {  // lightly: everything stands still, and goes on afterwards. What has ended it: 2 a pin, 3 one of several, 4 the time
    Machine&               m    = c.m;
    Fiber&                 f    = c.f;
    const double           most = c.num(0, nullptr, -1.0);
    const PinHost::Slumber s    = slumberOf(c);
    if (f.stage == 0) {
        f.stage = 1, f.since = f.clock, f.bits.clear();
        for (const auto& g : m.fibers)
            if (g.get() != &f && !g->done && !g->idle) f.bits.push_back(g->number), g->idle = true;
        m.pins.needs(0.0, f.clock), m.acted(f.clock);
        return Did::Again;
    }
    const double ends = most < 0.0 ? kForever : f.since + most;
    int          woke = 0;
    if (s.pin >= 0 || s.several) {
        if (m.pins.seen() < f.clock) return Did::Again;
        if (s.pin >= 0 && m.pins.exists(s.pin) && m.pins.level(s.pin, f.clock) == s.high) woke = 2;
        bool one = false, all = s.several != 0;
        for (int g = 0; g < 64; ++g) {
            if (!(s.several >> g & 1) || !m.pins.exists(g)) continue;
            const bool high = m.pins.level(g, f.clock);
            one = one || high, all = all && !high;
        }
        if (s.any ? one : all) woke = 3;
        if (!woke && f.clock < ends) return naps(f, std::min(ends, f.clock + 2e-4)), Did::Again;
    } else if (!waits(m, f, ends)) return Did::Again;
    f.stage = 0;
    for (const auto& g : m.fibers)
        if (std::find(f.bits.begin(), f.bits.end(), g->number) != f.bits.end()) g->idle = false, g->clock = std::max(g->clock, f.clock);
    f.bits.clear();
    m.pins.needs(1.0, f.clock), m.acted(f.clock);
    m.pins.origin().woke = woke ? woke : 4;
    return c.give(Value::of(woke ? woke : 4));
}
Did wSpeed(Call& c) {  // MHz of the processor; speed(MHz): slower, it needs less current
    Machine& m = c.m;
    if (c.n > 0) {
        const double to = std::clamp(c.num(0, nullptr, m.usual), 1.0, 400.0);
        m.pace.instruction *= m.megahertz / to, m.megahertz = to;
        m.pins.needs(std::min(1.3, 0.3 + 0.7 * std::pow(to / m.usual, 1.5)), c.f.clock), m.acted(c.f.clock);
    }
    return c.give(Value::of(static_cast<long long>(m.megahertz + 0.5)));
}
Did wHold(Call& c) {  // a pin stays as it is now (1), or follows the program again (0)
    int g;
    if (!pinAt(c, g)) return Did::Raise;
    c.m.pins.freeze(g, c.whole(1, nullptr, 1) != 0, c.f.clock);
    return c.m.acted(c.f.clock), c.nothing();
}
Did wDrives(Call& c) {  // is this pin an output, whoever has made it one?
    int g;
    if (!pinAt(c, g)) return Did::Raise;
    return c.give(Value::of(std::find(c.m.outs.begin(), c.m.outs.end(), g) != c.m.outs.end()));
}
Did wAnew(Call& c) { return c.m.reboot(c.f.clock, "(the board starts again)\n", static_cast<int>(c.whole(0, nullptr, 3))), c.nothing(); }  // why, see PinHost::Origin

const std::vector<Entry> kEsp = {{"origin", wOrigin, 0, 0}, {"kept", wKept, 0, 0}, {"sleep", wSleep, 0, 0}, {"rest", wRest, 0, 0}, {"speed", wSpeed, 0, 0}, {"hold", wHold, 0, 0}, {"anew", wAnew, 0, 0}, {"drives", wDrives, 0, 0},
                                 {"watch", espWatch, 0, 0}, {"fade", espFade, 0, 0}, {"guard", espGuard, 0, 0}};

}  // namespace

const std::vector<Entry>& espEntries() { return kEsp; }

}  // namespace ckt
