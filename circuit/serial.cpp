// =============================================================================
//  circuit/serial.cpp  -  serial ports, as the programs see them
// =============================================================================
//  There is no clock: a byte is a start bit (low), the data, the lowest bit first,
//  perhaps a parity bit, and a stop bit (high), and both sides have to know how long
//  a bit is. What is sent goes over the wire as a signal that is known beforehand
//  (PinHost::wave); what comes in is read bit by bit from the voltage at the pin
//  (Ear in boards.cpp), so that a wrong speed gives the wrong letters that it gives on
//  a table.
//
//  MicroPython's machine.UART, and beneath the libraries of all the computers the same
//  port without any manners: _wires.uart().
// =============================================================================
#include "buses.hpp"

#include <algorithm>
#include <cmath>

namespace ckt {

namespace {

// A gadget's pins: TX, RX, which of the ports, how many bytes wait there until they are fetched, its number in the program.
// num[0]: bits per second, [1]: how a byte is framed, [2]: when the wire is free again, [3]: s that a read waits for the first
// byte, [4]: and for each further one, [5]: how many bytes wait in it to be sent.
// flag[0]: the processor makes each bit itself and hears nothing meanwhile, [1]: it is open, [2]: it listens.
Gadget& mine(const Call& c) { return *static_cast<Gadget*>(c.self.o); }

struct Framing {
    int    bits, parity, stop;  // parity: 0 none, 1 odd, 2 even
    double length() const { return 1.0 + bits + (parity ? 1 : 0) + stop; }
};
Framing frameOf(double code) {
    const int n = static_cast<int>(code);
    return {std::clamp(n & 15, 5, 9), std::min(2, n >> 4 & 3), std::clamp(n >> 8 & 3, 1, 2)};
}
int codeOf(const Framing& w) { return w.bits | w.parity << 4 | w.stop << 8; }

void listens(Machine& m, Gadget& g, bool yes, double at) {
    const Framing w = frameOf(g.num[1]);
    Listening   l;
    l.gpio = yes ? g.pins[1] : -1, l.baud = g.num[0], l.bits = w.bits, l.parity = w.parity, l.room = static_cast<size_t>(std::max(1, g.pins[3]));
    if (g.pins[1] >= 0) m.pins.hearken(g.pins[2], l, at);
    g.flag[2] = yes;
}
// Is it known what has come in by now? If not, the function has to be called once more.
bool known(const Call& c, const Gadget& g) { return !g.flag[1] || !g.flag[2] || c.m.pins.listen(g.pins[2], c.f.clock, false) >= c.f.clock; }
void opens(Call& c, Gadget& g) {
    if (g.pins[0] >= 0 && c.m.pins.output(g.pins[0], true, c.f.clock)) c.m.acted(c.f.clock);  // (at rest the wire is high)
    if (g.pins[1] >= 0 && c.m.pins.input(g.pins[1], PinHost::Up, c.f.clock)) c.m.acted(c.f.clock);
    listens(c.m, g, true, c.f.clock);
    g.flag[1] = true, g.num[2] = c.f.clock;
}

// Sends these bytes; those that do not fit into its memory have to wait. True: all of them are on their way.
bool sends(Call& c, Gadget& g, const std::string& s) {
    Machine&     m   = c.m;
    Fiber&       f   = c.f;
    const double per = frameOf(g.num[1]).length() / g.num[0], room = std::max(1.0, g.num[5]);
    if (f.stage <= 1) {
        if (g.flag[0] && g.flag[2] && !s.empty()) {
            if (!known(c, g)) return f.stage = 1, false;
            m.pins.hearken(g.pins[2], Listening{}, f.clock);
        }
        f.stage = 1;
    }
    for (size_t done = static_cast<size_t>(f.stage - 1); done < s.size(); f.stage = static_cast<int>(done) + 1) {
        const double free = std::max(g.num[2], f.clock), fit = room - std::ceil((free - f.clock) / per - 1e-6);
        if (fit < 1.0) {
            if (!waits(m, f, free - (room - 1.0) * per)) return false;
            continue;
        }
        const size_t n = std::min(s.size() - done, static_cast<size_t>(fit));
        g.num[2]       = sendsBytes(m, g.pins[0], g.num[0], static_cast<int>(g.num[1]), s.substr(done, n), free, f.clock);
        done += n;
    }
    if (g.flag[0]) {
        if (!waits(m, f, g.num[2])) return false;
        if (g.flag[2]) listens(m, g, true, f.clock);
    }
    f.stage = 0;
    return true;
}

// Fetches up to n bytes, or up to the byte 'stop'. It waits so many seconds for the first one, and so many for each one after
// it (below 0: all of them have to come within the first time). looks: they stay where they are.
Did gets(Call& c, const Gadget& g, size_t n, double wait, double between, int stop, std::string& s, bool looks = false) {
    Machine& m  = c.m;
    Fiber&   f  = c.f;
    Inbox*   in = m.pins.heard(g.pins[2]);
    if (f.stage <= 1) f.stage = 2, f.since = f.clock;
    size_t there = 0;
    while (in && g.flag[1]) {
        if (!known(c, g)) return Did::Again;
        const std::deque<Heard>& all = in->got;
        while (there < all.size() && there < n && all[there].at <= f.clock && (there == 0 || all[there - 1].byte != stop)) ++there;
        if (there >= n || (there > 0 && all[there - 1].byte == stop)) break;
        const double end = there == 0 || between < 0.0 ? f.since + wait : std::max(f.since, all[there - 1].at) + between;
        if (f.clock >= end) break;
        const double to = std::min(m.limit, end), got = g.flag[2] ? m.pins.listen(g.pins[2], to, true) : to;
        if (got <= f.clock) return Did::Again;
        f.clock = got;
    }
    f.stage = 0;
    for (size_t k = 0; k < there; ++k) s += static_cast<char>(in->got[k].byte);
    if (in && !looks) in->got.erase(in->got.begin(), in->got.begin() + static_cast<std::ptrdiff_t>(there));
    return Did::Done;
}
double fuss(const Machine& m) { return m.language == Language::Python ? 2e-5 : m.language == Language::MicroPython ? 8e-6 : 1e-6; }  // s for a call
void   takes(Call& c) {
    if (c.f.stage == 0) c.f.clock += fuss(c.m), c.f.stage = 1;
}

// ---- What the libraries use
Did uSend(Call& c) {
    std::string s;
    if (c.n < 1 || !bytesIn(c, c.pos[0], s, "buf")) return c.n < 1 ? c.raise("TypeError", "the bytes are missing") : Did::Raise;
    takes(c);
    if (!mine(c).flag[1]) return c.f.stage = 0, c.give(Value::of(0));
    return sends(c, mine(c), s) ? c.give(Value::of(static_cast<long long>(s.size()))) : Did::Again;
}
Did uThere(Call& c) {
    takes(c);
    if (!known(c, mine(c))) return Did::Again;
    c.f.stage = 0;
    return c.give(Value::of(static_cast<long long>(mine(c).flag[1] ? cameIn(c.m, mine(c).pins[2], c.f.clock) : 0)));
}
Did uTake(Call& c) {  // how many, s for the first, s for each further one, up to which byte
    takes(c);
    std::string s;
    const Did   d = gets(c, mine(c), static_cast<size_t>(std::max(0ll, c.whole(0, nullptr, 1))), c.num(1, nullptr, 0.0), c.num(2, nullptr, -1.0), static_cast<int>(c.whole(3, nullptr, -1)), s);
    return d == Did::Done ? c.give(c.m.data(std::move(s))) : d;
}
Did uPeek(Call& c) {  // s that it waits for one
    std::string s;
    const Did   d = gets(c, mine(c), 1, c.num(0, nullptr, 0.0), -1.0, -1, s, true);
    return d == Did::Done ? c.give(Value::of(s.empty() ? -1 : static_cast<int>(static_cast<unsigned char>(s[0])))) : d;
}
Did uDone(Call& c) { return waits(c.m, c.f, mine(c).num[2]) ? c.nothing() : Did::Again; }
Did uDrop(Call& c) {
    if (!known(c, mine(c))) return Did::Again;
    if (Inbox* in = c.m.pins.heard(mine(c).pins[2])) in->got.erase(in->got.begin(), in->got.begin() + static_cast<std::ptrdiff_t>(cameIn(c.m, mine(c).pins[2], c.f.clock)));
    return c.nothing();
}
Did uShut(Call& c) {
    Gadget& g = mine(c);
    if (!g.flag[1]) return c.nothing();
    listens(c.m, g, false, c.f.clock), g.flag[1] = false;
    for (int k = 0; k < 2; ++k)
        if (g.pins[k] >= 0 && c.m.pins.input(g.pins[k], PinHost::None, c.f.clock)) c.m.acted(c.f.clock);
    return c.nothing();
}
Did uSpeed(Call& c) {
    Gadget& g = mine(c);
    if (!waits(c.m, c.f, g.num[2])) return Did::Again;
    g.num[0] = std::clamp(c.num(0, nullptr, 9600.0), 50.0, 5e6);
    if (c.n > 1) g.num[1] = static_cast<double>(c.whole(1, nullptr, 0x108));
    if (g.flag[1]) listens(c.m, g, true, c.f.clock);
    return c.nothing();
}
Did uListen(Call& c) {
    if (!known(c, mine(c))) return Did::Again;
    return listens(c.m, mine(c), c.yes(0, nullptr, true), c.f.clock), c.nothing();
}
Did uLost(Call& c) {
    if (!known(c, mine(c))) return Did::Again;
    Inbox* in = c.m.pins.heard(mine(c).pins[2]);
    return c.give(Value::of(in && std::exchange(in->lost, false)));
}
Did uBreak(Call& c) {  // the wire is low for longer than a byte can be
    Gadget&      g    = mine(c);
    const double from = std::max(g.num[2], c.f.clock);
    g.num[2]          = from + std::max(1e-6, c.num(0, nullptr, 13.0 / g.num[0]));
    if (g.pins[0] >= 0 && c.m.pins.wave(g.pins[0], true, {from, g.num[2]}, c.f.clock)) c.m.acted(c.f.clock);
    return c.nothing();
}

// How many bytes still wait to be sent, and how many more would fit.
template <bool Room>
Did uWaits(Call& c) {
    const Gadget&   g = mine(c);
    const long long n = static_cast<long long>(std::ceil(std::max(0.0, g.num[2] - c.f.clock) * g.num[0] / frameOf(g.num[1]).length() - 1e-6));
    return c.give(Value::of(Room ? std::max(0ll, static_cast<long long>(g.num[5]) - n) : n));
}

// ---- machine.UART
bool given(const Value* v) { return v && !v->isNone(); }
bool pinOf(Call& c, const char* name, int& gpio, const char* wrong) {
    const Value* v = c.get(-1, name);
    if (!given(v)) return true;
    const int p = v->is(Sort::Gadget) && static_cast<Gadget*>(v->o)->thing == Thing::Pin ? static_cast<Gadget*>(v->o)->pins[0] : v->whole() && v->i >= 0 && v->i < 64 ? static_cast<int>(v->i) : -1;
    if (!c.m.pins.exists(p)) return c.raise("ValueError", wrong), false;
    return gpio = p, true;
}
bool setUart(Call& c, Gadget& g, int first) {
    const bool esp = c.m.pins.canDac(25);
    Framing    w   = frameOf(g.num[1]);
    if (given(c.get(first, "baudrate"))) g.num[0] = std::clamp(c.num(first, "baudrate", 115200.0), 50.0, 5e6);
    if (given(c.get(first + 1, "bits"))) w.bits = static_cast<int>(c.whole(first + 1, "bits", 8));
    if (const Value* v = c.get(first + 2, "parity")) w.parity = v->isNone() ? 0 : v->whole() && v->i % 2 ? 1 : 2;
    if (given(c.get(first + 3, "stop"))) w.stop = static_cast<int>(c.whole(first + 3, "stop", 1));
    if (w.bits < 5 || w.bits > (esp ? 9 : 8)) return c.raise("ValueError", "invalid data bits"), false;
    if (w.stop < 1 || w.stop > 2) return c.raise("ValueError", "invalid stop bits"), false;
    if (!pinOf(c, "tx", g.pins[0], "bad TX pin") || !pinOf(c, "rx", g.pins[1], "bad RX pin")) return false;
    if (!esp) {  // (each pin of an RP2040 belongs to one of the two)
        if ((g.pins[0] & 3) != 0 || ((g.pins[0] + 4) >> 3 & 1) != g.pins[4]) return c.raise("ValueError", "bad TX pin"), false;
        if ((g.pins[1] & 3) != 1 || ((g.pins[1] + 4) >> 3 & 1) != g.pins[4]) return c.raise("ValueError", "bad RX pin"), false;
    } else if (!c.m.pins.canOutput(g.pins[0])) {
        return c.raise("ValueError", "bad TX pin"), false;
    }
    g.num[1] = codeOf(w), g.num[3] = 1e-3 * std::fmax(0.0, c.num(-1, "timeout", 1e3 * g.num[3])), g.num[5] = std::clamp(c.num(-1, "txbuf", g.num[5]), 32.0, 32766.0);
    // (At least as long as a byte takes, and a little more.)
    g.num[4] = std::fmax(1e-3 * c.num(-1, "timeout_char", 1e3 * g.num[4]), 13.0 / g.num[0] + 1e-3);
    const long long room = c.whole(-1, "rxbuf", g.pins[3]);
    if (room > 32766) return c.raise("ValueError", "rxbuf too large"), false;
    g.pins[3] = static_cast<int>(std::max(32ll, room));
    c.f.clock += c.m.pace.pin;
    opens(c, g);
    return true;
}
Did mURead(Call& c) {
    takes(c);
    const Gadget& g = mine(c);
    const Value*  v = c.get(0, "nbytes");
    std::string   s;
    const Did     d = gets(c, g, given(v) && v->whole() && v->i >= 0 ? static_cast<size_t>(v->i) : size_t{1} << 30, g.num[3], g.num[4], -1, s);
    return d != Did::Done ? d : c.give(s.empty() ? Value::none() : c.m.data(std::move(s)));
}
Did mULine(Call& c) {
    takes(c);
    const Gadget& g = mine(c);
    const Value*  v = c.get(0, nullptr);
    std::string   s;
    const Did     d = gets(c, g, given(v) && v->whole() && v->i >= 0 ? static_cast<size_t>(v->i) : size_t{1} << 30, g.num[3], g.num[3], '\n', s);
    return d != Did::Done ? d : c.give(s.empty() ? Value::none() : c.m.data(std::move(s)));
}
Did mUInto(Call& c) {
    takes(c);
    const Gadget& g = mine(c);
    const Value*  v = c.get(0, "buf");
    Bytes*        b = v && v->is(Sort::Bytes) ? static_cast<Bytes*>(v->o) : nullptr;
    if (!b || !b->open) return c.raise("TypeError", "a bytearray is needed, into which the bytes are written");
    std::string s;
    const Did   d = gets(c, g, std::min(b->size(), static_cast<size_t>(std::max(0ll, c.whole(1, "nbytes", static_cast<long long>(b->size()))))), g.num[3], g.num[4], -1, s);
    if (d != Did::Done) return d;
    std::copy(s.begin(), s.end(), b->data());
    return c.give(s.empty() ? Value::none() : Value::of(static_cast<long long>(s.size())));
}
Did mUTxDone(Call& c) { return c.give(Value::of(c.f.clock >= mine(c).num[2])); }
Did mUInit(Call& c) { return setUart(c, mine(c), 0) ? c.nothing() : Did::Raise; }
Did mUIrq(Call& c) { return c.raise("NotImplementedError", "UART.irq() is not simulated: ask any() again and again instead"); }

const struct {
    const char* name;
    NativeFn    fn;
} kMethods[] = {{"_send", uSend}, {"_there", uThere}, {"_take", uTake}, {"_peek", uPeek}, {"_done", uDone}, {"_drop", uDrop}, {"_shut", uShut}, {"_speed", uSpeed}, {"_listen", uListen}, {"_lost", uLost}, {"_break", uBreak},
                {"_waits", uWaits<false>}, {"_fits", uWaits<true>},
                {"read", mURead}, {"readline", mULine}, {"readinto", mUInto}, {"write", uSend}, {"any", uThere}, {"flush", uDone}, {"txdone", mUTxDone}, {"sendbreak", uBreak}, {"init", mUInit}, {"deinit", uShut}, {"irq", mUIrq}};

}  // namespace

double serialEdges(const std::string& s, double baud, int frame, double from, std::vector<double>& edges) {
    const Framing w    = frameOf(frame);
    const double  each = 1.0 / baud, whole = w.length() * each;
    double        at   = from;
    bool          high = true;
    auto          put  = [&](bool level, int bits) {
        if (level != high) edges.push_back(at), high = level;
        at += bits * each;
    };
    edges.reserve(edges.size() + 6 * s.size());
    for (size_t k = 0; k < s.size(); ++k) {
        const int b    = static_cast<unsigned char>(s[k]);
        int       ones = 0;
        at = from + whole * static_cast<double>(k);
        put(false, 1);
        for (int i = 0; i < w.bits; ++i) ones += b >> i & 1, put((b >> i & 1) != 0, 1);
        if (w.parity) put(ones % 2 != w.parity % 2, 1);
        put(true, w.stop);
    }
    return from + whole * static_cast<double>(s.size());
}
double sendsBytes(Machine& m, int gpio, double baud, int frame, const std::string& s, double from, double now) {
    if (gpio < 0 || s.empty()) return from + frameOf(frame).length() / baud * static_cast<double>(s.size());
    std::vector<double> edges;
    const double        out = serialEdges(s, baud, frame, from, edges);
    if (m.pins.wave(gpio, true, edges, now)) m.acted(now);
    m.pins.spoke({from, 'U', gpio, static_cast<int>(baud + 0.5), false, 0, s});
    return out;
}
size_t cameIn(Machine& m, int port, double now) {
    const Inbox* in = m.pins.heard(port);
    size_t       n  = 0;
    while (in && n < in->got.size() && in->got[n].at <= now) ++n;
    return n;
}

// _wires.uart(port, TX, RX, bits per second, frame, bytes that wait to be sent, bytes that wait to be fetched, is it deaf while it sends?)
Did wUart(Call& c) {
    Gadget* g  = c.m.make<Gadget>(Thing::Uart, "UART");
    c.out      = Value::of(static_cast<Object*>(g));
    g->pins[2] = static_cast<int>(c.whole(0, nullptr, 0)) & 3, g->pins[4] = g->pins[2];
    g->pins[0] = static_cast<int>(c.whole(1, nullptr, -1)), g->pins[1] = static_cast<int>(c.whole(2, nullptr, -1));
    for (int k = 0; k < 2; ++k)
        if (g->pins[k] >= 0 && !c.m.pins.exists(g->pins[k])) return c.raise("ValueError", "there is no pin " + std::to_string(g->pins[k]));
    g->num[0] = std::clamp(c.num(3, nullptr, 9600.0), 50.0, 5e6), g->num[1] = static_cast<double>(c.whole(4, nullptr, 0x108));
    g->num[5] = c.num(5, nullptr, 64.0), g->pins[3] = static_cast<int>(c.whole(6, nullptr, 64)), g->flag[0] = c.yes(7, nullptr, false);
    opens(c, *g);
    return Did::Done;
}
Did mUart(Call& c) {
    const bool      esp = c.m.pins.canDac(25);
    const long long id  = c.whole(0, "id", 0);
    if (id < 0 || id > (esp ? 2 : 1)) return c.raise("ValueError", "UART(" + std::to_string(id) + ") doesn't exist");
    Gadget* g = c.m.make<Gadget>(Thing::Uart, "UART");
    c.out     = Value::of(static_cast<Object*>(g));
    g->pins[0] = esp ? (id == 0 ? 1 : id == 1 ? 10 : 17) : (id ? 4 : 0), g->pins[1] = esp ? (id == 0 ? 3 : id == 1 ? 9 : 16) : (id ? 5 : 1);
    g->pins[2] = g->pins[4] = static_cast<int>(id), g->pins[3] = 256;
    g->num[0] = 115200.0, g->num[1] = 0x108, g->num[5] = 256.0;
    if (esp && id == 1 && !(given(c.get(-1, "tx")) && given(c.get(-1, "rx")))) return c.raise("ValueError", "UART(1) needs its pins here: tx=17, rx=16 (its own, 10 and 9, belong to the memory of the ESP32)");
    const Value held = c.out;
    return setUart(c, *g, 1) ? c.give(held) : Did::Raise;
}
NativeFn uartMethod(const std::string& name) {
    for (const auto& k : kMethods)
        if (name == k.name) return k.fn;
    return nullptr;
}
std::string uartText(const Machine& m, const Gadget& g) {
    const Framing w = frameOf(g.num[1]);
    auto        n = [](double x) { return std::to_string(static_cast<long long>(x + 0.5)); };
    const bool  esp = m.pins.canDac(25);
    return "UART(" + std::to_string(g.pins[4]) + ", baudrate=" + n(g.num[0]) + ", bits=" + std::to_string(w.bits) + ", parity=" + (w.parity ? w.parity == 1 ? "1" : "0" : "None") + ", stop=" + std::to_string(w.stop) +
           ", tx=" + std::to_string(g.pins[0]) + ", rx=" + std::to_string(g.pins[1]) + (esp ? ", rts=-1, cts=-1" : "") + ", txbuf=" + n(g.num[5]) + ", rxbuf=" + std::to_string(g.pins[3]) + ", timeout=" + n(1e3 * g.num[3]) +
           ", timeout_char=" + n(1e3 * g.num[4]) + (esp ? ")" : ", invert=None)");
}

}  // namespace ckt
