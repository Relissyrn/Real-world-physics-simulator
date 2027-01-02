// =============================================================================
//  circuit/ports.cpp  -  I²C, SPI and serial ports, as the programs see them
// =============================================================================
//  MicroPython's machine.I2C and the like, and beneath the libraries of all the
//  computers (books.cpp) the module _wires: the same buses without any manners. What
//  a bus does on its wires is in buses.cpp.
// =============================================================================
#include "buses.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>

namespace ckt {

// ---- Errors of the system ------------------------------------------------------------------------------------------------------------------
namespace {
struct SystemError {
    const char *name;
    int         number, esp;    // on Linux and a Pico; on an ESP32
    const char *cls, *text;     // what they are in Python
};
const SystemError kSystem[] = {
    {"EPERM", 1, 1, "PermissionError", "Operation not permitted"}, {"ENOENT", 2, 2, "FileNotFoundError", "No such file or directory"}, {"EIO", 5, 5, "OSError", "Input/output error"},
    {"EBADF", 9, 9, "OSError", "Bad file descriptor"}, {"EAGAIN", 11, 11, "BlockingIOError", "Resource temporarily unavailable"}, {"ENOMEM", 12, 12, "OSError", "Cannot allocate memory"},
    {"EACCES", 13, 13, "PermissionError", "Permission denied"}, {"EBUSY", 16, 16, "OSError", "Device or resource busy"}, {"EEXIST", 17, 17, "FileExistsError", "File exists"},
    {"ENODEV", 19, 19, "OSError", "No such device"}, {"EISDIR", 21, 21, "IsADirectoryError", "Is a directory"}, {"EINVAL", 22, 22, "OSError", "Invalid argument"},
    {"ENFILE", 23, 23, "OSError", "Too many open files in system"}, {"EMFILE", 24, 24, "OSError", "Too many open files"}, {"ENOSPC", 28, 28, "OSError", "No space left on device"},
    {"EPIPE", 32, 32, "BrokenPipeError", "Broken pipe"}, {"EDESTADDRREQ", 89, 121, "OSError", "Destination address required"}, {"EMSGSIZE", 90, 122, "OSError", "Message too long"},
    {"EADDRINUSE", 98, 112, "OSError", "Address already in use"}, {"EADDRNOTAVAIL", 99, 125, "OSError", "Cannot assign requested address"}, {"ENETUNREACH", 101, 114, "OSError", "Network is unreachable"},
    {"ECONNABORTED", 103, 113, "ConnectionAbortedError", "Software caused connection abort"}, {"ECONNRESET", 104, 104, "ConnectionResetError", "Connection reset by peer"},
    {"EISCONN", 106, 127, "OSError", "Transport endpoint is already connected"}, {"ENOTCONN", 107, 128, "OSError", "Transport endpoint is not connected"},
    {"ETIMEDOUT", 110, 116, "TimeoutError", "Connection timed out"}, {"ECONNREFUSED", 111, 111, "ConnectionRefusedError", "Connection refused"}, {"EHOSTUNREACH", 113, 118, "OSError", "No route to host"},
    {"EALREADY", 114, 120, "BlockingIOError", "Operation already in progress"}, {"EINPROGRESS", 115, 119, "BlockingIOError", "Operation now in progress"},
    {"ESTALE", 116, 0, "OSError", "Stale file handle"}, {"EREMOTEIO", 121, 0, "OSError", "Remote I/O error"}};
bool ofEsp(const Machine& m) { return m.language != Language::Python && std::strcmp(m.pace.board, "ESP32") == 0; }
}  // namespace

int errorNumber(const Machine& m, const std::string& name) {
    for (const SystemError& k : kSystem)
        if (name == k.name) return ofEsp(m) ? k.esp : k.number;
    return 0;
}
const char* errorName(const Machine& m, int number) {
    for (const SystemError& k : kSystem)
        if (number == (ofEsp(m) ? k.esp : k.number)) return k.name;
    return nullptr;
}
void errorCodes(Machine& m, Dict& all) {
    for (const SystemError& k : kSystem)
        if (const int n = ofEsp(m) ? k.esp : k.number) m.store(all, Value::of(n), m.str(k.name));
}
Did osError(Call& c, int number) {
    c.m.thrown_ = c.m.exception("OSError", "");
    std::vector<Value> args{Value::of(number)};
    for (const SystemError& k : kSystem) {
        if (k.number != number || c.m.language != Language::Python) continue;
        c.m.thrown_ = c.m.exception(k.cls, "");
        args.push_back(c.m.str(k.text));
    }
    static_cast<Instance*>(c.m.thrown_.o)->attrs.back().second = c.m.list(std::move(args), Sort::Tuple);
    return Did::Raise;
}
Did systemError(Call& c, const char* name) { return osError(c, errorNumber(c.m, name)); }

namespace {

Gadget& mine(const Call& c) { return *static_cast<Gadget*>(c.self.o); }
bool    given(const Value* v) { return v && !v->isNone() && !v->nothing(); }
Gadget* fresh(Call& c, Thing t, const char* name) {
    Gadget* g = c.m.make<Gadget>(t, name);
    c.out     = Value::of(static_cast<Object*>(g));
    return g;
}
Did    needs(Call& c, const std::string& text) { return c.raise("TypeError", text); }
double fuss(const Machine& m) { return m.language == Language::Python ? 6e-5 : m.language == Language::MicroPython ? 2.5e-5 : 3e-6; }  // s: until a bus has been told what to do

// 5, "GP5", Pin(5). If there is no such pin, 'gpio' stays as it was: the bus goes on with the pins that it has.
bool pinOf(Call& c, const Value* v, int& gpio, const char* wrong) {
    int g = -1;
    if (v && v->is(Sort::Gadget) && static_cast<Gadget*>(v->o)->thing == Thing::Pin) g = static_cast<Gadget*>(v->o)->pins[0];
    else if (v && v->whole()) g = v->i >= 0 && v->i < 64 ? static_cast<int>(v->i) : -1;
    else if (v && v->is(Sort::Str)) {
        const std::string& s = static_cast<Str*>(v->o)->s;
        g = s.compare(0, 2, "GP") == 0 ? std::atoi(s.c_str() + (s.compare(0, 4, "GPIO") == 0 ? 4 : 2)) : c.m.pins.named(s);
    }
    if (g >= 0 && c.m.pins.exists(g)) return gpio = g, true;
    return c.raise("ValueError", wrong), false;
}

// ---- I²C --------------------------------------------------------------------------------------------------------------------------------------
// pins: SDA, SCL; num[0]: Hz, num[1]: how long a chip may hold SCL down (s), num[2]: its number, num[3]: whose manners it has;
// flag[0]: it waits until the bus is free, however long that takes, flag[1]: with the computer's own pull-ups
enum Manners { OfPi, OfPico, OfEsp, OfSoft, OfSketch };
Wires wiresOf(const Gadget& g) {
    Wires w;
    w.sda = g.pins[0], w.scl = g.pins[1], w.hertz = g.num[0], w.patience = g.num[1], w.pull = g.flag[1] ? PinHost::Up : PinHost::None, w.polite = g.flag[0];
    const int of = static_cast<int>(g.num[3]);
    w.minds = of != OfPi && of != OfSoft;
    return w;
}
Manners manners(const Call& c) { return static_cast<Manners>(static_cast<int>(mine(c).num[3])); }
// What a conversation has come to: the value if all is well, else an error, or for a sketch its number.
Did told(Call& c, const Talk& t, const Value& fine) {
    if (t.end == Talk::Fine) return c.give(fine);
    const Manners of = manners(c);
    if (of == OfSketch) return c.give(Value::of(t.end == Talk::Nobody ? 2 : t.end == Talk::Refused ? 3 : t.end == Talk::Lost ? 4 : 5));
    if (of == OfSoft && t.end == Talk::Refused) return c.give(Value::of(t.taken));
    const int late = errorNumber(c.m, "ETIMEDOUT");  // (110; an ESP32 counts its errors differently, there it is 116)
    if (t.end == Talk::Lost) return osError(c, of == OfPico ? 5 : late);
    return osError(c, t.end == Talk::Stuck ? late : of == OfPi ? 121 : of == OfPico ? 5 : 19);
}
bool addressIn(Call& c, const Value* v, int& a) {
    if (!v || !v->whole()) return needs(c, "an address is a whole number, such as 0x3C"), false;
    a = static_cast<int>(v->i);
    if (a >= 0 && a <= 127) return true;
    return c.raise(manners(c) == OfPi ? "OverflowError" : "ValueError", "an I2C address has 7 bits: from 0 to 127 (0x7F), and this is " + std::to_string(v->i)), false;
}
bool countIn(Call& c, const Value* v, int& n) {
    if (!v || !v->whole()) return needs(c, "how many bytes: a whole number is needed"), false;
    if (v->i < 0 || v->i > 65535) return c.raise("ValueError", "so many bytes cannot be read at once: " + std::to_string(v->i)), false;
    return n = static_cast<int>(v->i), true;
}
Did iPut(Call& c) {  // address, bytes, with a STOP?
    int         a;
    std::string s;
    if (!addressIn(c, c.get(0, "addr"), a)) return Did::Raise;
    if (c.n < 2 || !bytesIn(c, c.pos[1], s, "buf")) return c.n < 2 ? needs(c, "the bytes are missing") : Did::Raise;
    Talk t;
    t.address = a, t.out = std::move(s), t.stop = c.yes(2, "stop", true);
    return driven(c, [&](Chat& chat) {
        chat.rest(fuss(c.m));
        const Talk& r = chat.talk(wiresOf(mine(c)), t);
        return told(c, r, Value::of(manners(c) == OfSketch ? 0 : r.taken));
    });
}
Did iGet(Call& c) {  // address, how many bytes, with a STOP?
    int a, n;
    if (!addressIn(c, c.get(0, "addr"), a) || !countIn(c, c.get(1, "nbytes"), n)) return Did::Raise;
    Talk t;
    t.address = a, t.in = n, t.read = true, t.stop = c.yes(2, "stop", true);
    return driven(c, [&](Chat& chat) {
        chat.rest(fuss(c.m));
        const Talk& r = chat.talk(wiresOf(mine(c)), t);
        return r.end != Talk::Fine && manners(c) == OfSketch ? c.give(c.m.data("")) : told(c, r, r.end == Talk::Fine ? c.m.data(r.got) : Value());
    });
}
Did iAsk(Call& c) {  // address, bytes, how many bytes: all in one conversation
    int         a, n;
    std::string s;
    if (!addressIn(c, c.get(0, nullptr), a) || c.n < 3 || !bytesIn(c, c.pos[1], s, "buf") || !countIn(c, c.get(2, nullptr), n)) return c.n < 3 ? needs(c, "an address, bytes and a number are needed") : Did::Raise;
    return driven(c, [&](Chat& chat) {
        chat.rest(fuss(c.m));
        const Talk& r = chat.ask(wiresOf(mine(c)), a, s, n);
        // (An Arduino that hears nothing reads 255s.)
        return r.end != Talk::Fine && manners(c) == OfSketch ? c.give(c.m.data(std::string(static_cast<size_t>(n), '\xff'))) : told(c, r, r.end == Talk::Fine ? c.m.data(r.got) : Value());
    });
}
Did iMany(Call& c) {  // address, [bytes, bytes ...], s between them
    int                a;
    std::vector<Value> all;
    if (!addressIn(c, c.get(0, nullptr), a) || c.n < 2 || !c.m.iterate(c.pos[1], all)) return c.n < 2 ? needs(c, "a list of bytes is needed") : Did::Raise;
    if (all.empty()) return c.give(Value::of(0));
    std::vector<Talk> talks(all.size());
    for (size_t i = 0; i < all.size(); ++i) {
        talks[i].address = a, talks[i].rest = i + 1 < all.size() ? c.num(2, nullptr, 0.0) : 0.0;
        if (!bytesIn(c, all[i], talks[i].out, "buf")) return Did::Raise;
    }
    return driven(c, [&](Chat& chat) {
        chat.rest(fuss(c.m));
        const std::vector<Talk>& r = chat.talks(wiresOf(mine(c)), talks);
        for (const Talk& t : r)
            if (t.end != Talk::Fine) return told(c, t, Value());
        return c.give(Value::of(0));
    });
}
template <int First, int Last>
Did iScan(Call& c) {
    std::vector<Talk> talks;
    for (int a = First; a <= Last; ++a) {
        talks.emplace_back();
        talks.back().address = a, talks.back().rest = fuss(c.m);
    }
    return driven(c, [&](Chat& chat) {
        chat.rest(fuss(c.m));
        const std::vector<Talk>& r = chat.talks(wiresOf(mine(c)), talks);
        std::vector<Value>       found;
        for (const Talk& t : r) {
            if (t.end == Talk::Stuck && manners(c) != OfPi) return told(c, t, Value());
            if (t.end == Talk::Fine) found.push_back(Value::of(t.address));
        }
        return c.give(c.m.list(std::move(found)));
    });
}
Did iHertz(Call& c) { return mine(c).num[0] = std::clamp(c.num(0, nullptr, 1e5), 1e3, 5e6), c.nothing(); }
Did iPatience(Call& c) { return mine(c).num[1] = c.num(0, nullptr, 0.0) > 0.0 ? c.num(0, nullptr, 0.0) : kForever, c.nothing(); }

// machine.I2C
std::string registerIn(Call& c, bool& fine) {
    const Value*    v    = c.get(1, "memaddr");
    const long long bits = c.whole(3, "addrsize", 8);
    fine = v && v->whole();
    if (!fine) needs(c, "memaddr: the number of a register is needed");
    else if (bits < 0 || bits > 32 || bits % 8 != 0) fine = false, c.raise("ValueError", "invalid addrsize");
    std::string s;
    for (long long k = bits - 8; fine && k >= 0; k -= 8) s += static_cast<char>(v->i >> k & 255);
    return s;
}
bool roomIn(Call& c, const Value* v, Bytes*& b) {
    b = v && v->is(Sort::Bytes) ? static_cast<Bytes*>(v->o) : nullptr;
    return b && b->open ? true : (needs(c, "a bytearray is needed, into which the bytes are written"), false);
}
Did mReadMem(Call& c) {
    int         a, n;
    bool        fine;
    std::string s = registerIn(c, fine);
    if (!fine || !addressIn(c, c.get(0, "addr"), a) || !countIn(c, c.get(2, "nbytes"), n)) return Did::Raise;
    return driven(c, [&](Chat& chat) {
        chat.rest(fuss(c.m));
        const Talk& r = chat.ask(wiresOf(mine(c)), a, s, n);
        return told(c, r, r.end == Talk::Fine ? c.m.data(r.got) : Value());
    });
}
Did into(Call& c, const Talk& r, Bytes& b) {
    if (r.end == Talk::Fine) std::copy_n(r.got.begin(), std::min(r.got.size(), b.size()), b.data());
    return told(c, r, Value::none());
}
Did mReadMemInto(Call& c) {
    int         a;
    bool        fine;
    Bytes*      b;
    std::string s = registerIn(c, fine);
    if (!fine || !addressIn(c, c.get(0, "addr"), a) || !roomIn(c, c.get(2, "buf"), b)) return Did::Raise;
    return driven(c, [&](Chat& chat) {
        chat.rest(fuss(c.m));
        return into(c, chat.ask(wiresOf(mine(c)), a, s, static_cast<int>(b->size())), *b);
    });
}
Did mReadInto(Call& c) {
    int    a;
    Bytes* b;
    if (!addressIn(c, c.get(0, "addr"), a) || !roomIn(c, c.get(1, "buf"), b)) return Did::Raise;
    Talk t;
    t.address = a, t.in = static_cast<int>(b->size()), t.read = true, t.stop = c.yes(2, "stop", true);
    return driven(c, [&](Chat& chat) {
        chat.rest(fuss(c.m));
        return into(c, chat.talk(wiresOf(mine(c)), t), *b);
    });
}
Did mWriteMem(Call& c) {
    int          a;
    bool         fine;
    std::string  s = registerIn(c, fine), x;
    const Value* v = c.get(2, "buf");
    if (!fine || !addressIn(c, c.get(0, "addr"), a)) return Did::Raise;
    if (!v || !bytesIn(c, *v, x, "buf")) return v ? Did::Raise : needs(c, "the bytes are missing");
    return driven(c, [&](Chat& chat) {
        chat.rest(fuss(c.m));
        const Talk& r = chat.write(wiresOf(mine(c)), a, s + x);
        return told(c, r, Value::none());
    });
}
Did mWriteMany(Call& c) {  // writevto(addr, [buf, buf ...], stop): one conversation
    int                a;
    std::vector<Value> all;
    std::string        s, x;
    if (!addressIn(c, c.get(0, "addr"), a) || c.n < 2 || !c.m.iterate(c.pos[1], all)) return c.n < 2 ? needs(c, "a list of bytes is needed") : Did::Raise;
    for (const Value& v : all) {
        if (!bytesIn(c, v, x, "vector")) return Did::Raise;
        s += x;
    }
    return driven(c, [&](Chat& chat) {
        chat.rest(fuss(c.m));
        const Talk& r = chat.write(wiresOf(mine(c)), a, s);
        return told(c, r, Value::of(r.taken));
    });
}
Did mLow(Call& c) { return c.raise("OSError", "I2C operation not supported"); }  // start(), stop() ... one by one
bool setI2c(Call& c, Gadget& g) {
    const bool   esp = c.m.pins.canDac(25), soft = g.num[3] == OfSoft;
    const Value *scl = c.get(g.num[3] == OfSoft ? 0 : 1, "scl"), *sda = c.get(g.num[3] == OfSoft ? 1 : 2, "sda");
    int          data = g.pins[0], clock = g.pins[1];
    if (given(scl) && !pinOf(c, scl, clock, "bad SCL pin")) return false;
    if (given(sda) && !pinOf(c, sda, data, "bad SDA pin")) return false;
    if (data < 0 || clock < 0) return needs(c, "SoftI2C needs its pins: scl=Pin(5), sda=Pin(4)"), false;
    if (!esp && !soft) {  // (each pin of an RP2040 belongs to one of the two)
        const int id = static_cast<int>(g.num[2]);
        if (clock % 2 != 1 || (clock >> 1 & 1) != id) return c.raise("ValueError", "bad SCL pin"), false;
        if (data % 2 != 0 || (data >> 1 & 1) != id) return c.raise("ValueError", "bad SDA pin"), false;
    }
    g.pins[0] = data, g.pins[1] = clock;
    g.num[0] = std::clamp(c.num(-1, "freq", g.num[0]), 1e3, 1e6);
    if (!esp && !soft) g.num[0] = 125e6 / std::floor(125e6 / g.num[0] + 0.5);
    const double wait = c.num(-1, "timeout", g.num[1] * 1e6) * 1e-6;
    g.num[1] = wait > 0.0 ? wait : 0.0;
    c.f.clock += c.m.pace.pin;
    for (int k = 0; k < 2; ++k)
        if (c.m.pins.drain(g.pins[k], false, PinHost::Up, c.f.clock)) c.m.acted(c.f.clock);
    return true;
}
template <bool Soft>
Did mI2c(Call& c) {
    const bool esp = c.m.pins.canDac(25);
    long long  id  = 0;
    if constexpr (!Soft) {
        id = c.whole(0, "id", 0);
        if (id < 0 || id > 1) return c.raise("ValueError", "I2C(" + std::to_string(id) + ") doesn't exist");
    }
    Gadget* g  = fresh(c, Thing::I2c, Soft ? "SoftI2C" : "I2C");
    g->num[0]  = 4e5, g->num[1] = 0.05, g->num[2] = static_cast<double>(id), g->num[3] = Soft ? OfSoft : esp ? OfEsp : OfPico;
    g->flag[1] = true;
    if (!Soft) g->pins[0] = esp ? (id ? 26 : 19) : (id ? 6 : 4), g->pins[1] = esp ? (id ? 25 : 18) : (id ? 7 : 5);
    const Value held = c.out;
    return setI2c(c, *g) ? c.give(held) : Did::Raise;
}
Did mI2cInit(Call& c) { return setI2c(c, mine(c)) ? c.nothing() : Did::Raise; }

// _wires.i2c(manners, SDA, SCL, Hz, seconds that it waits, with pull-ups)
Did wI2c(Call& c) {
    Gadget* g  = fresh(c, Thing::I2c, "I2C");
    g->pins[0] = static_cast<int>(c.whole(1, nullptr, 0)), g->pins[1] = static_cast<int>(c.whole(2, nullptr, 0));
    g->num[0]  = c.num(3, nullptr, 1e5), g->num[1] = c.num(4, nullptr, 0.0) > 0.0 ? c.num(4, nullptr, 0.0) : kForever;
    g->num[3]  = static_cast<double>(c.whole(0, nullptr, 0));
    g->flag[0] = g->num[3] == OfSketch, g->flag[1] = c.yes(5, nullptr, true);
    for (int k = 0; k < 2; ++k)
        if (!c.m.pins.exists(g->pins[k])) return c.raise("ValueError", "there is no pin " + std::to_string(g->pins[k]));
    for (int k = 0; k < 2; ++k)
        if (c.m.pins.drain(g->pins[k], false, g->flag[1] ? PinHost::Up : PinHost::None, c.f.clock)) c.m.acted(c.f.clock);
    return Did::Done;
}
// ---- Single pins
// digitalWrite() has to know what a library has made of a pin.
void nowIs(Machine& m, int gpio, bool out, bool high) {
    if (m.language != Language::Arduino) return;
    const auto note = [gpio](std::vector<int>& all, bool in) {
        all.erase(std::remove(all.begin(), all.end(), gpio), all.end());
        if (in) all.push_back(gpio);
    };
    note(m.outs, out), note(m.ins, high);
}
Did wOutput(Call& c) {  // pin, level
    int g;
    if (!pinAt(c, g)) return Did::Raise;
    c.f.clock += c.m.pace.pin;
    const bool high = c.yes(1, nullptr, false);
    nowIs(c.m, g, true, high);
    if (c.m.pins.output(g, high, c.f.clock)) c.m.acted(c.f.clock);
    return c.nothing();
}
Did wInput(Call& c) {  // pin, pull: 0 none, 1 up, 2 down
    int g;
    if (!pinAt(c, g)) return Did::Raise;
    const long long pull = c.whole(1, nullptr, 0);
    nowIs(c.m, g, false, pull == 1 && c.m.pace.intBits == 16);
    c.f.clock += c.m.pace.pin;
    if (c.m.pins.input(g, pull == 1 ? PinHost::Up : pull == 2 ? PinHost::Down : PinHost::None, c.f.clock)) c.m.acted(c.f.clock);
    return c.nothing();
}
Did wLevel(Call& c) {
    int g;
    if (!pinAt(c, g)) return Did::Raise;
    if (c.m.pins.seen() < c.f.clock) return Did::Again;
    const bool high = c.m.pins.level(g, c.f.clock);
    c.f.clock += c.m.pace.pin;
    return c.give(Value::of(high ? 1 : 0));
}
Did wNobody(Call& c) {  // pin: for the list of what was said: nobody is there
    int g;
    if (!pinAt(c, g)) return Did::Raise;
    c.m.pins.spoke({c.f.clock, 'O', g, 0, true, 1, {}});
    return c.nothing();
}
Did wPwm(Call& c) {  // pin, Hz, share
    int g;
    if (!pinAt(c, g)) return Did::Raise;
    if (!c.m.pins.canPwm(g)) return c.raise("ValueError", "this pin has no PWM");
    c.f.clock += c.m.pace.pin;
    if (c.m.pins.pwm(g, c.num(1, nullptr, 500.0), std::clamp(c.num(2, nullptr, 0.0), 0.0, 1.0), c.f.clock)) c.m.acted(c.f.clock);
    return c.nothing();
}
Did wError(Call& c) { return osError(c, static_cast<int>(c.whole(0, nullptr, 5))); }
Did wBoard(Call& c) { return c.give(c.m.str(c.m.pace.board)); }
Did wText(Call& c) {  // a text of these bytes, whatever they mean
    return c.pos[0].is(Sort::Bytes) ? c.give(c.m.str(std::string(static_cast<Bytes*>(c.pos[0].o)->data(), static_cast<Bytes*>(c.pos[0].o)->size()))) : c.raise("TypeError", "bytes are needed");
}
Did wStore(Call& c) {  // what stays without electricity: from where, and how many bytes, or those that are to be kept there
    std::string&    s = c.m.pins.stored();
    const long long a = c.whole(0, nullptr, 0), most = 65536;
    if (a < 0 || a > most) return c.raise("ValueError", "there is no such place");
    if (c.n > 1 && c.pos[1].is(Sort::Bytes)) {
        const Bytes& b = *static_cast<Bytes*>(c.pos[1].o);
        if (a + static_cast<long long>(b.size()) > most) return c.raise("ValueError", "so much cannot be kept");
        if (s.size() < static_cast<size_t>(a) + b.size()) s.resize(static_cast<size_t>(a) + b.size(), '\xff');
        std::copy(b.data(), b.data() + b.size(), s.begin() + static_cast<std::ptrdiff_t>(a));
        return c.nothing();
    }
    const long long n = std::clamp(c.whole(1, nullptr, 1), 0ll, most - a);
    std::string     r(static_cast<size_t>(n), '\xff');  // (as it comes from the factory)
    for (size_t k = 0; k < r.size() && static_cast<size_t>(a) + k < s.size(); ++k) r[k] = s[static_cast<size_t>(a) + k];
    return c.give(c.m.data(r));
}

// Which of the two cores this part of the program runs on; its end; the end of all of it, after which the board starts anew
Did wCore(Call& c) { return c.f.core = static_cast<int>(c.whole(0, nullptr, c.f.core)), c.give(Value::of(c.f.core)); }
Did wEnds(Call& c) { return c.f.done = true, c.f.stage = 0, Did::Again; }
Did wAnew(Call& c) { return c.m.reboot(c.f.clock, "(the board starts again)\n"), c.nothing(); }
Did wNumber(Call& c) {  // of a pin, which may be a machine.Pin; True after it: it is a place on the header
    int g;
    if (c.yes(1, nullptr, false)) return c.give(Value::of(c.pos[0].whole() ? c.m.pins.physical(static_cast<int>(c.pos[0].i)) : -1));
    return pinAt(c, g) ? c.give(Value::of(g)) : Did::Raise;
}
Did wPanel(Call& c) {  // ((RS, RW, E, the four or eight data lines)): a program takes these pins for the wires of a text display; 255: none
    std::vector<Value>  all;
    std::array<int, 11> wires;
    wires.fill(-1);
    if (c.n < 1 || !c.m.iterate(c.pos[0], all)) return Did::Raise;
    for (size_t k = 0; k < all.size() && k < 11; ++k)
        if (all[k].whole() && all[k].i >= 0 && all[k].i < 64) wires[k == 0 ? 8 : k == 1 ? 10 : k == 2 ? 9 : k - 3 + (all.size() < 11 ? 4 : 0)] = static_cast<int>(all[k].i);
    return c.m.pins.displays(wires), c.nothing();
}
Did wExtra(Call& c) { return c.give(Value::of(static_cast<long long>(c.m.pace.extra))); }  // bytes of the memory that an ESP32-CAM has besides its own

const std::vector<Entry> kWires = {{"i2c", wI2c, 0, 0}, {"target", wTarget, 0, 0}, {"uart", wUart, 0, 0}, {"spi", wSpi, 0, 0}, {"lights", wLights, 0, 0}, {"dips", wDips, 0, 0}, {"reset", wReset, 0, 0}, {"tell", wTell, 0, 0}, {"hear", wHear, 0, 0}, {"drain", wDrain, 0, 0}, {"error", wError, 0, 0},
                                    {"output", wOutput, 0, 0}, {"input", wInput, 0, 0}, {"level", wLevel, 0, 0}, {"nobody", wNobody, 0, 0}, {"pwm", wPwm, 0, 0}, {"board", wBoard, 0, 0}, {"text", wText, 0, 0}, {"store", wStore, 0, 0},
                                   {"core", wCore, 0, 0}, {"ends", wEnds, 0, 0}, {"anew", wAnew, 0, 0}, {"extra", wExtra, 0, 0}, {"number", wNumber, 0, 0}, {"panel", wPanel, 0, 0},
                                   {"PI", nullptr, OfPi, 'i'}, {"PICO", nullptr, OfPico, 'i'}, {"ESP", nullptr, OfEsp, 'i'}, {"SOFT", nullptr, OfSoft, 'i'}, {"SKETCH", nullptr, OfSketch, 'i'}};
const std::vector<Entry> kMachinePorts = {{"I2C", mI2c<false>, 0, 0}, {"SoftI2C", mI2c<true>, 0, 0}, {"I2CTarget", mTarget, 0, 0}, {"UART", mUart, 0, 0}, {"SPI", mSpi, 0, 0}, {"SoftSPI", mSoftSpi, 0, 0}, {"bitstream", mBitstream, 0, 0}};

const struct {
    Thing       thing;
    const char* name;
    NativeFn    fn;
} kMethods[] = {
    {Thing::I2c, "_put", iPut}, {Thing::I2c, "_get", iGet}, {Thing::I2c, "_ask", iAsk}, {Thing::I2c, "_many", iMany}, {Thing::I2c, "_hertz", iHertz}, {Thing::I2c, "_patience", iPatience},
    {Thing::I2c, "_scan", iScan<0x03, 0x77>}, {Thing::I2c, "scan", iScan<0x08, 0x77>}, {Thing::I2c, "readfrom", iGet}, {Thing::I2c, "readfrom_into", mReadInto}, {Thing::I2c, "writeto", iPut}, {Thing::I2c, "writevto", mWriteMany},
    {Thing::I2c, "readfrom_mem", mReadMem}, {Thing::I2c, "readfrom_mem_into", mReadMemInto}, {Thing::I2c, "writeto_mem", mWriteMem}, {Thing::I2c, "init", mI2cInit},
    {Thing::I2c, "deinit", [](Call& c) { return c.nothing(); }}, {Thing::I2c, "start", mLow}, {Thing::I2c, "stop", mLow}, {Thing::I2c, "readinto", mLow}, {Thing::I2c, "write", mLow}};

}  // namespace

// A pin, by its number or as what machine.Pin gives
bool pinAt(Call& c, int& gpio) {
    const Value* v = c.get(0, "pin");
    gpio = v && v->is(Sort::Gadget) && static_cast<Gadget*>(v->o)->thing == Thing::Pin ? static_cast<Gadget*>(v->o)->pins[0] : v && v->whole() ? static_cast<int>(v->i) : -1;
    return c.m.pins.exists(gpio) ? true : (c.raise("ValueError", v && v->whole() ? "there is no pin " + std::to_string(v->i) : "a pin is needed"), false);
}
bool pinNamed(Call& c, const Value* v, int& gpio, const char* wrong) { return pinOf(c, v, gpio, wrong); }
const std::vector<Entry>& wiresEntries() { return kWires; }
const std::vector<Entry>& machinePorts() { return kMachinePorts; }
NativeFn                  portMethod(const Gadget& g, const std::string& name) {
    if (g.thing == Thing::Uart) return uartMethod(name);
    if (g.thing == Thing::Spi) return spiMethod(name);
    for (const auto& k : kMethods)
        if (k.thing == g.thing && name == k.name) return k.fn;
    return nullptr;
}
std::string portText(const Machine& m, const Gadget& g) {
    auto n = [&g](int k) { return std::to_string(static_cast<long long>(g.num[k])); };
    if (g.thing == Thing::Uart && m.language == Language::MicroPython) return uartText(m, g);
    if (g.thing == Thing::Spi && m.language == Language::MicroPython) return spiText(m, g);
    if (g.thing == Thing::Target) return targetText(g);
    if (g.thing != Thing::I2c || m.language != Language::MicroPython) return "";
    const std::string scl = "scl=" + std::to_string(g.pins[1]) + ", sda=" + std::to_string(g.pins[0]), freq = "freq=" + n(0), wait = "timeout=" + std::to_string(static_cast<long long>(g.num[1] * 1e6 + 0.5));
    if (g.num[3] == OfSoft) return "SoftI2C(" + scl + ", " + freq + ")";
    return "I2C(" + n(2) + ", " + (g.num[3] == OfPico ? freq + ", " + scl : scl + ", " + freq) + ", " + wait + ")";
}

}  // namespace ckt
