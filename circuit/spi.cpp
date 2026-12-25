// =============================================================================
//  circuit/spi.cpp  -  SPI, and what goes over a single wire, as the programs see it
// =============================================================================
//  machine.SPI of MicroPython, shiftOut() of Arduino, and beneath the libraries of
//  all computers a bus without any manners (_wires.spi). Then the protocols that
//  need just one wire: the pulses for a string of lights, the question to a
//  humidity sensor, and Dallas' 1-Wire. What happens on the wires is in buses.cpp.
// =============================================================================
#include "buses.hpp"

#include <algorithm>
#include <cmath>

namespace ckt {

namespace {

Gadget& mine(const Call& c) { return *static_cast<Gadget*>(c.self.o); }
bool    given(const Value* v) { return v && !v->isNone() && !v->nothing(); }
void    put(Machine& m, int gpio, bool high, double at) {
    if (gpio >= 0 && m.pins.output(gpio, high, at)) m.acted(at);
}

// ---- SPI ---------------------------------------------------------------------------------------------------------------------------------------
// pins: clock, data out, data in, chip select, its number; num[0]: Hz, num[1]: mode, num[2]: s between two bytes, num[3]: s that a
// call takes; flag[0]: the lowest bit comes first, flag[1]: it is a SoftSPI, flag[2]: closed
Four fourOf(const Gadget& g) {
    Four w;
    w.clock = g.pins[0], w.out = g.pins[1], w.in = g.pins[2], w.chip = g.pins[3];
    w.hertz = g.num[0], w.mode = static_cast<int>(g.num[1]) & 3, w.gap = g.num[2], w.lowest = g.flag[0];
    return w;
}
// Sends bytes; 'back' makes of those that came in what the call gives.
template <class Back>
Did swaps(Call& c, std::string&& s, Back back) {
    if (!c.f.chat) c.f.clock += mine(c).num[3];
    return driven(c, [&](Chat& chat) { return back(chat.swap(fourOf(mine(c)), std::move(s))); });
}
Did sSwap(Call& c) {
    std::string s;
    if (!c.f.chat && (c.n < 1 || !bytesIn(c, c.pos[0], s, "buf"))) return c.n < 1 ? c.raise("TypeError", "the bytes are missing") : Did::Raise;
    return swaps(c, std::move(s), [&c](const std::string& r) { return c.give(c.m.data(r)); });
}
Did sSend(Call& c) {
    std::string s;
    if (!c.f.chat && (c.n < 1 || !bytesIn(c, c.pos[0], s, "buf"))) return c.n < 1 ? c.raise("TypeError", "the bytes are missing") : Did::Raise;
    return swaps(c, std::move(s), [&c](const std::string&) { return c.nothing(); });
}
Did sSet(Call& c) {  // Hz, mode, the lowest bit first, chip select, s between two bytes
    Gadget& g = mine(c);
    if (given(c.get(0, nullptr))) g.num[0] = std::clamp(c.num(0, nullptr, 1e6), 100.0, 1.25e8);
    if (given(c.get(1, nullptr))) g.num[1] = static_cast<double>(c.whole(1, nullptr, 0) & 3);
    if (given(c.get(2, nullptr))) g.flag[0] = c.yes(2, nullptr, false);
    if (given(c.get(3, nullptr))) g.pins[3] = static_cast<int>(c.whole(3, nullptr, -1));
    if (given(c.get(4, nullptr))) g.num[2] = std::max(0.0, c.num(4, nullptr, 0.0));
    put(c.m, g.pins[0], g.num[1] >= 2.0, c.f.clock), put(c.m, g.pins[3], true, c.f.clock);
    return c.nothing();
}
// _wires.spi(clock, out, in, chip select, Hz, mode, s that a call takes, s between two bytes)
Did startUp(Call& c, Gadget& g) {
    put(c.m, g.pins[0], g.num[1] >= 2.0, c.f.clock), put(c.m, g.pins[1], false, c.f.clock), put(c.m, g.pins[3], true, c.f.clock);
    if (g.pins[2] >= 0 && c.m.pins.input(g.pins[2], PinHost::None, c.f.clock)) c.m.acted(c.f.clock);
    return Did::Done;
}

// machine.SPI, machine.SoftSPI
bool pinOf(Call& c, const char* name, int& gpio, const char* wrong) {
    const Value* v = c.get(-1, name);
    if (!given(v)) return true;
    const int p = v->is(Sort::Gadget) && static_cast<Gadget*>(v->o)->thing == Thing::Pin ? static_cast<Gadget*>(v->o)->pins[0] : v->whole() && v->i >= 0 && v->i < 64 ? static_cast<int>(v->i) : -1;
    if (!c.m.pins.exists(p)) return c.raise("ValueError", wrong), false;
    return gpio = p, true;
}
bool setSpi(Call& c, Gadget& g, int first) {
    const bool esp = c.m.pins.canDac(25), soft = g.flag[1];
    const int  id  = g.pins[4];
    if (!pinOf(c, "sck", g.pins[0], "bad SCK pin") || !pinOf(c, "mosi", g.pins[1], "bad MOSI pin") || !pinOf(c, "miso", g.pins[2], "bad MISO pin")) return false;
    if (soft && (g.pins[0] < 0 || g.pins[1] < 0 || g.pins[2] < 0)) return c.raise("ValueError", "must specify all of sck/mosi/miso"), false;
    if (!esp && !soft) {  // (each pin of an RP2040 belongs to one of the two, and has its task there)
        const auto fits = [id](int gpio, int task) { return gpio < 0 || ((gpio & 3) == task && (gpio >> 3 & 1) == id); };
        if (!fits(g.pins[0], 2)) return c.raise("ValueError", "bad SCK pin"), false;
        if (!fits(g.pins[1], 3)) return c.raise("ValueError", "bad MOSI pin"), false;
        if (!fits(g.pins[2], 0)) return c.raise("ValueError", "bad MISO pin"), false;
    }
    const double hertz = c.num(first, "baudrate", g.num[0]);
    if (!(hertz >= 1.0)) return c.raise("ValueError", "baudrate: so many bits a second, such as 1000000"), false;
    if (c.whole(-1, "bits", 8) != 8) return c.raise(soft ? "ValueError" : "NotImplementedError", "bits must be 8"), false;
    g.flag[0] = c.whole(-1, "firstbit", g.flag[0] ? 1 : 0) != 0;
    if (g.flag[0] && !esp && !soft) return c.raise("NotImplementedError", "LSB"), false;
    const int mode = static_cast<int>(g.num[1]);
    g.num[1] = static_cast<double>((c.whole(-1, "polarity", mode >> 1) != 0 ? 2 : 0) + (c.whole(-1, "phase", mode & 1) != 0 ? 1 : 0));
    if (soft) {
        g.num[0] = std::clamp(hertz, 100.0, 5e5);
    } else if (esp) {
        g.num[0] = 8e7 / std::ceil(8e7 / std::min(hertz, 8e7) - 1e-9);
    } else if (given(c.get(first, "baudrate")) || g.num[5] <= 0.0) {
        // 125 MHz are divided by an even number up to 254, and then by one up to 256.
        double before = 2.0, after = 256.0;
        while (before < 254.0 && 125e6 >= (before + 2.0) * 256.0 * hertz) before += 2.0;
        while (after > 1.0 && 125e6 / (before * (after - 1.0)) <= hertz) after -= 1.0;
        g.num[0] = 125e6 / (before * after);
    }
    g.num[5] = 1.0;
    c.f.clock += c.m.pace.pin;
    return startUp(c, g) == Did::Done;
}
Did mSpiInit(Call& c) { return setSpi(c, mine(c), 0) ? c.nothing() : Did::Raise; }
Did mSpiWrite(Call& c) {
    if (mine(c).flag[2]) return osError(c, 5);
    return sSend(c);
}
Did mSpiRead(Call& c) {
    const long long n = c.whole(0, "nbytes", -1);
    if (n < 0 || n > 65535) return c.raise("ValueError", "how many bytes: a whole number is needed");
    return swaps(c, std::string(static_cast<size_t>(n), static_cast<char>(c.whole(1, "write", 0))), [&c](const std::string& r) { return c.give(c.m.data(r)); });
}
bool roomIn(Call& c, const Value* v, Bytes*& b) {
    b = v && v->is(Sort::Bytes) ? static_cast<Bytes*>(v->o) : nullptr;
    return b && b->open ? true : (c.raise("TypeError", "a bytearray is needed, into which the bytes are written"), false);
}
Did mSpiInto(Call& c) {
    Bytes* b;
    if (!roomIn(c, c.get(0, "buf"), b)) return Did::Raise;
    return swaps(c, std::string(b->size(), static_cast<char>(c.whole(1, "write", 0))), [&c, b](const std::string& r) { return std::copy_n(r.begin(), std::min(r.size(), b->size()), b->data()), c.nothing(); });
}
Did mSpiBoth(Call& c) {
    std::string s;
    Bytes*      b;
    if (c.n < 2) return c.raise("TypeError", "write_readinto(what goes out, a bytearray for what comes in)");
    if (!bytesIn(c, c.pos[0], s, "write_buf") || !roomIn(c, c.get(1, "read_buf"), b)) return Did::Raise;
    if (s.size() != b->size()) return c.raise("ValueError", "buffers must be the same length");
    return swaps(c, std::move(s), [&c, b](const std::string& r) { return std::copy_n(r.begin(), std::min(r.size(), b->size()), b->data()), c.nothing(); });
}

// ---- One wire --------------------------------------------------------------------------------------------------------------------------------------
PinHost::Pull pullOf(const Call& c, int i) { return c.whole(i, nullptr, 1) == 1 ? PinHost::Up : PinHost::None; }
Did           shines(Call& c, int gpio, const double (&ns)[4], std::string&& s) {
    Pulses w;
    w.gpio = gpio, w.high[0] = ns[0] * 1e-9, w.low[0] = ns[1] * 1e-9, w.high[1] = ns[2] * 1e-9, w.low[1] = ns[3] * 1e-9;
    for (double t : ns)
        if (!(t >= 10.0 && t <= 1e6)) return c.raise("ValueError", "the times of a pulse are nanoseconds");
    return driven(c, [&](Chat& chat) { return chat.shine(w, std::move(s)), c.nothing(); });
}
// 1-Wire: slots of some 70 us. A 1 is a short dip, a 0 a long one; when it listens, a chip makes a short one longer.
constexpr Dip kReset{4.8e-4, 7e-5, 4.1e-4}, kOne{6e-6, -1.0, 6.4e-5}, kZero{6e-5, -1.0, 1e-5}, kAsk{6e-6, 9e-6, 5.5e-5};

}  // namespace

Did wSpi(Call& c) {
    Gadget* g = c.m.make<Gadget>(Thing::Spi, "SPI");
    c.out     = Value::of(static_cast<Object*>(g));
    for (int k = 0; k < 4; ++k) g->pins[k] = static_cast<int>(c.whole(k, nullptr, -1));
    g->num[0] = std::clamp(c.num(4, nullptr, 1e6), 100.0, 1.25e8), g->num[1] = static_cast<double>(c.whole(5, nullptr, 0) & 3), g->num[3] = c.num(6, nullptr, 0.0), g->num[2] = c.num(7, nullptr, 0.0);
    for (int k = 0; k < 4; ++k)
        if (g->pins[k] >= 0 && !c.m.pins.exists(g->pins[k])) return c.raise("ValueError", "there is no pin " + std::to_string(g->pins[k]));
    if (g->pins[0] < 0) return c.raise("ValueError", "SPI needs a clock");
    return startUp(c, *g);
}
Did mSpi(Call& c) {
    const long long id = c.whole(0, "id", 0);
    const bool      esp = c.m.pins.canDac(25);
    if (id < (esp ? 1 : 0) || id > (esp ? 2 : 1)) return c.raise("ValueError", "SPI(" + std::to_string(id) + ") doesn't exist");
    Gadget*   g      = c.m.make<Gadget>(Thing::Spi, "SPI");
    const int own[3] = {esp ? (id == 1 ? 14 : 18) : (id ? 10 : 18), esp ? (id == 1 ? 13 : 23) : (id ? 11 : 19), esp ? (id == 1 ? 12 : 19) : (id ? 8 : 16)};
    const Value held = Value::of(static_cast<Object*>(g));
    std::copy(own, own + 3, g->pins);
    g->pins[3] = -1, g->pins[4] = static_cast<int>(id), g->num[0] = esp ? 5e5 : 1e6, g->num[3] = esp ? 3e-5 : 1.2e-5;
    return setSpi(c, *g, 1) ? c.give(held) : Did::Raise;
}
Did mSoftSpi(Call& c) {
    Gadget*     g    = c.m.make<Gadget>(Thing::Spi, "SoftSPI");
    const Value held = Value::of(static_cast<Object*>(g));
    std::fill(g->pins, g->pins + 5, -1);
    g->num[0] = 5e5, g->num[3] = 1.2e-5, g->flag[1] = true;
    return setSpi(c, *g, 0) ? c.give(held) : Did::Raise;
}
NativeFn spiMethod(const std::string& name) {
    static const struct {
        const char* name;
        NativeFn    fn;
    } kAll[] = {{"_swap", sSwap}, {"_send", sSend}, {"_set", sSet}, {"_hertz", [](Call& c) { return c.give(Value::of(mine(c).num[0])); }},
                {"write", mSpiWrite}, {"read", mSpiRead}, {"readinto", mSpiInto}, {"write_readinto", mSpiBoth}, {"init", mSpiInit}, {"deinit", [](Call& c) { return c.nothing(); }}};
    for (const auto& k : kAll)
        if (name == k.name) return k.fn;
    return nullptr;
}
std::string spiText(const Machine& m, const Gadget& g) {
    const auto        n = [](double x) { return std::to_string(static_cast<long long>(x + 0.5)); };
    const int         mode = static_cast<int>(g.num[1]);
    const std::string pins = "sck=" + std::to_string(g.pins[0]) + ", mosi=" + std::to_string(g.pins[1]) + ", miso=" + std::to_string(g.pins[2]), how = "baudrate=" + n(g.num[0]) + ", polarity=" + std::to_string(mode >> 1) + ", phase=" + std::to_string(mode & 1);
    if (g.flag[1]) return "SoftSPI(" + how + ", " + pins + ")";
    return m.pins.canDac(25) ? "SPI(id=" + std::to_string(g.pins[4]) + ", " + how + ", bits=8, firstbit=" + (g.flag[0] ? "1" : "0") + ", " + pins + ")" : "SPI(" + std::to_string(g.pins[4]) + ", " + how + ", bits=8, " + pins + ")";
}

// _wires.lights(pin, bytes, ns high and low of a 0, ns high and low of a 1)
Did wLights(Call& c) {
    int         g;
    std::string s;
    if (!pinAt(c, g) || c.n < 6 || (!c.f.chat && !bytesIn(c, c.pos[1], s, "buf"))) return c.n < 6 ? c.raise("TypeError", "a pin, bytes and four times are needed") : Did::Raise;
    const double ns[4] = {c.num(2, nullptr, 0.0), c.num(3, nullptr, 0.0), c.num(4, nullptr, 0.0), c.num(5, nullptr, 0.0)};
    return shines(c, g, ns, std::move(s));
}
Did mBitstream(Call& c) {  // machine.bitstream(pin, 0, (ns, ns, ns, ns), bytes)
    int                g;
    std::string        s;
    std::vector<Value> t;
    if (c.n < 4) return c.raise("TypeError", "bitstream(pin, 0, (high_0, low_0, high_1, low_1), bytes)");
    if (!pinAt(c, g) || !c.m.iterate(c.pos[2], t) || (!c.f.chat && !bytesIn(c, c.pos[3], s, "buf"))) return Did::Raise;
    if (t.size() != 4 || !std::all_of(t.begin(), t.end(), [](const Value& v) { return v.number(); })) return c.raise("ValueError", "the times are four numbers: (high_0, low_0, high_1, low_1) in ns");
    const double ns[4] = {t[0].real(), t[1].real(), t[2].real(), t[3].real()};
    return shines(c, g, ns, std::move(s));
}
// _wires.dips(pin, s that it is pulled down, how many at most, s without a change that end it, pull): how long the wire then is
// high, low, high ...: in microseconds
Did wDips(Call& c) {
    int g;
    if (!pinAt(c, g)) return Did::Raise;
    return driven(c, [&](Chat& chat) {
        std::vector<Value>         v;
        const std::vector<double>& all  = chat.dips(g, pullOf(c, 4), c.num(1, nullptr, 1e-3), static_cast<size_t>(std::clamp(c.whole(2, nullptr, 83), 0ll, 4000ll)), c.num(3, nullptr, 1e-3));
        double                     took = 0.0;
        for (double t : all) v.push_back(Value::of(t * 1e6)), took += t;
        // For the list of what was said: a DHT sensor's bytes. After its greeting a pause that is longer than the dip before it is a one.
        std::string s;
        int         byte = 0, bits = 0;
        for (size_t k = 4; k < all.size(); k += 2) {
            byte = byte << 1 | (all[k] > all[k - 1] ? 1 : 0);
            if (++bits % 8 == 0) s += static_cast<char>(byte & 255);
        }
        c.m.pins.spoke({c.f.clock - took, 'O', g, 0, true, all.size() < 4 ? 1 : 0, s});
        return c.give(c.m.list(std::move(v)));
    });
}
Did wReset(Call& c) {  // _wires.reset(pin, pull): 1-Wire: is anybody there?
    int g;
    if (!pinAt(c, g)) return Did::Raise;
    return driven(c, [&](Chat& chat) {
        const bool there = chat.slots(g, pullOf(c, 1), {kReset})[0] == 0;
        if (!there) c.m.pins.spoke({c.f.clock, 'O', g, 0, true, 1, {}});
        return c.give(Value::of(there));
    });
}
Did wTell(Call& c) {  // _wires.tell(pin, bytes, pull, how many bits of the last one)
    int         g;
    std::string s;
    if (!pinAt(c, g) || c.n < 2 || !bytesIn(c, c.pos[1], s, "buf")) return c.n < 2 ? c.raise("TypeError", "the bytes are missing") : Did::Raise;
    if (!c.f.chat && s.size() > 1000) return c.raise("ValueError", "so many bytes at once are not sent");
    const double at = c.f.clock;
    if (!c.f.chat && c.whole(3, nullptr, 8) == 8) c.m.pins.spoke({at, 'O', g, 0, false, 0, s});
    return driven(c, [&](Chat& chat) {
        std::vector<Dip> v;
        for (size_t k = 0; k < s.size(); ++k)
            for (int i = 0; i < (k + 1 < s.size() ? 8 : std::clamp(static_cast<int>(c.whole(3, nullptr, 8)), 1, 8)); ++i) v.push_back(static_cast<unsigned char>(s[k]) >> i & 1 ? kOne : kZero);
        return chat.slots(g, pullOf(c, 2), std::move(v)), c.nothing();
    });
}
Did wHear(Call& c) {  // _wires.hear(pin, how many bits, pull): as bytes, or if they are fewer than eight a number
    int g;
    if (!pinAt(c, g)) return Did::Raise;
    const int    n  = static_cast<int>(std::clamp(c.whole(1, nullptr, 8), 1ll, 8000ll));
    const double at = c.f.clock;
    const Did    d  = driven(c, [&](Chat& chat) {
        const std::string& r = chat.slots(g, pullOf(c, 2), std::vector<Dip>(static_cast<size_t>(n), kAsk));
        std::string        s(static_cast<size_t>((n + 7) / 8), '\0');
        for (int k = 0; k < n; ++k) s[static_cast<size_t>(k / 8)] = static_cast<char>(s[static_cast<size_t>(k / 8)] | (r[static_cast<size_t>(k)] ? 1 << (k % 8) : 0));
        if (n >= 8) c.m.pins.spoke({at - 7e-5 * n, 'O', g, 0, true, 0, s});
        return c.give(n < 8 ? Value::of(static_cast<int>(static_cast<unsigned char>(s[0]))) : c.m.data(s));
    });
    return d;
}
Did wDrain(Call& c) {  // _wires.drain(pin, high, pull): pulls it down, or lets go of it
    int g;
    if (!pinAt(c, g)) return Did::Raise;
    c.f.clock += c.m.pace.pin;
    if (c.m.pins.drain(g, !c.yes(1, nullptr, true), pullOf(c, 2), c.f.clock)) c.m.acted(c.f.clock);
    return c.nothing();
}

// shiftOut(data, clock, order, value): three digitalWrite() for each bit
Did aShiftOut(Call& c) {
    Four w;
    w.out = static_cast<int>(c.whole(0, nullptr, -1)), w.clock = static_cast<int>(c.whole(1, nullptr, -1)), w.lowest = c.whole(2, nullptr, 1) == 0, w.hertz = 1.0 / (3.0 * c.m.pace.pin);
    if (!c.m.pins.exists(w.out) || !c.m.pins.exists(w.clock)) return c.raise("ValueError", "this board has no such pin");
    const auto& outs = c.m.outs;
    for (int g : {w.out, w.clock})
        if (std::find(outs.begin(), outs.end(), g) == outs.end()) return c.f.clock += 24.0 * c.m.pace.pin, c.nothing();  // (without pinMode(..., OUTPUT) nothing happens)
    return driven(c, [&](Chat& chat) { return chat.swap(w, std::string(1, static_cast<char>(c.whole(3, nullptr, 0)))), c.nothing(); });
}
Did aShiftIn(Call& c) {
    Four w;
    w.in = static_cast<int>(c.whole(0, nullptr, -1)), w.clock = static_cast<int>(c.whole(1, nullptr, -1)), w.lowest = c.whole(2, nullptr, 1) == 0, w.hertz = 1.0 / (3.0 * c.m.pace.pin);
    if (!c.m.pins.exists(w.in) || !c.m.pins.exists(w.clock)) return c.raise("ValueError", "this board has no such pin");
    return driven(c, [&](Chat& chat) { return c.give(Value::of(static_cast<int>(static_cast<unsigned char>(chat.swap(w, std::string(1, '\0'))[0])))); });
}

}  // namespace ckt
