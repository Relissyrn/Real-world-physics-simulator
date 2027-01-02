// =============================================================================
//  circuit/targets.cpp  -  a computer that others call over I²C: what its program does about it
// =============================================================================
//  The board's own hardware (PinHost::attends, boards.cpp) watches the two wires: it
//  acknowledges, puts the bytes out, and holds the clock down whenever it has something to
//  report. Here is the other half, what the makers of a chip and of its libraries have put
//  between that hardware and a program. They differ in what is kept, and in when the
//  program is asked:
//
//    Wire on an Uno or a Nano   Every report is an interrupt. A message that has come is
//        handed to onReceive() at its end, 32 bytes of it at most; who wants to read makes
//        onRequest() run first, while the clock is held down, and gets what that writes.
//    Wire on a Pico             The chip keeps what comes, and acknowledges it by itself.
//        Wire.write() fills a queue of 16 bytes, from which the chip sends; onRequest()
//        runs when that is empty and a byte is wanted, and until one is there the clock is
//        held down. What does not fit waits in write() until the other side has read some.
//    Wire on an ESP32           Its chip never holds the clock down. What is read from it
//        has to lie ready (slaveWrite()); onRequest() only runs when somebody has read, for
//        the next time. Its functions are called by a task, not by an interrupt.
//    machine.I2CTarget on a Pico  With a memory that the program lends it, it is read and
//        written without the program. Else, or besides, the program's function is told of
//        every step: this is MicroPython's own routine for the RP2040, step for step.
//
//  Machine::goOn asks attend() for what the hardware reports. What a chip does by itself
//  happens at once; what its interrupt routine does takes a Fiber, as every interrupt: it
//  waits while interrupts are off, and it takes the program's time. One report is dealt
//  with at a time: while a function of the program runs for one, the next waits on the
//  wire, where a real chip would have kept a few bytes meanwhile.
// =============================================================================
#include "machine.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace ckt {

namespace {

constexpr double kPrompt  = 1e-7;    // s: what a chip does by itself follows the wire so soon
constexpr double kRoutine = 2.5e-6;  // s that an Uno's interrupt routine needs from its first instruction until it answers
constexpr double kQuick   = 1e-6;    // the same for a Pico's
constexpr double kHard    = 8e-6;    // s until MicroPython has got from an interrupt into a function of the program
constexpr size_t kFifo    = 16;      // bytes that an RP2040 keeps, each way
constexpr size_t kAhead   = 32;      // bytes that an ESP32 keeps ready besides the library's own

// Why an RP2040 interrupts (DW_apb_i2c: START_DET, RX_FULL, RD_REQ, RX_DONE, STOP_DET), and what MicroPython tells a program.
enum { cStart = 1, cRx = 2, cRd = 4, cDone = 8, cStop = 16 };
enum { eMatchRead = 1, eMatchWrite = 2, eReadReq = 4, eWriteReq = 8, eEndRead = 16, eEndWrite = 32, eMemMatch = 64 };

// call[0]: what a message is handed to, or MicroPython's handler; call[1]: what is asked for an answer, or MicroPython's memory;
// call[2]: turn(), as something that a Fiber can call. pins: SDA, SCL.
struct Callee : Gadget {
    enum Way { Uno, Pico, Esp, Micro };
    enum { Inactive, Idle, MatchRead, MatchWrite, Selects, Reading, Writing };  // as extmod/machine_i2c_target.c has them
    Way         way  = Uno;
    int         port = 0, address = 0;
    size_t      room = 32;              // bytes of a message that are kept
    std::string rx, tx;                 // what has come, and what is to go out
    size_t      sent  = 0;              // of tx, where that stays as it is
    int         seen  = 0;              // the number of the hardware's last report that is known here
    int         stage = 0;              // where its interrupt routine is; 0: it does not run
    int         status = 0, byte = 0;   // the report that it deals with
    bool        gives  = false;         // it is being read from
    bool        hungry = false;         // the wire waits for a byte to go out, and there is none
    bool        full   = false;         // the wire waits until there is room for more
    bool        again  = false;         // a byte was wanted while the program's function was still at work
    // MicroPython
    int         chip = Idle, data = Idle;  // what its two halves think is going on (self->state, data->state)
    int         pending = 0, masked = 0, causes = 0;
    bool        stops = false;          // a STOP has come before all was fetched
    bool        hard = false, handled = false;
    int         trigger = eEndRead | eEndWrite, flags = 0;
    std::uint32_t memAt = 0, memLast = 0;
    int         memBytes = 1, memLeft = 0;  // of an address within the memory: how many there are, and how many are still to come
    Callee() : Gadget(Thing::Target, "I2CTarget") {}
};

Callee& mine(const Call& c) { return *static_cast<Callee*>(c.self.o); }
bool    given(const Value& v) { return !v.isNone() && !v.nothing(); }
bool    isCall(const Value& v) { return v.is(Sort::Func) || v.is(Sort::Native) || v.is(Sort::Bound); }
bool    live(const Machine& m, const Callee& p) {
    return std::any_of(m.ports.begin(), m.ports.end(), [&p](const Value& v) { return v.o == &p; });
}
void answer(Machine& m, const Callee& p, bool acks, int byte, double at) {
    if (m.pins.answers(p.port, acks, byte, at)) m.acted(at);
}
int front(std::string& s) {
    const int b = static_cast<unsigned char>(s[0]);
    return s.erase(0, 1), b;
}

// ---- An Uno: utility/twi.c of its Wire library ---------------------------------------------------------------------------------------------
Did turnUno(Call& c, const Value& self, Callee& p) {
    Machine& m = c.m;
    if (p.stage == 1) {
        // (Where it calls a function of the program, the call costs more here than on the chip: as much as the routine's own work.)
        if (p.status != 0xa0 && p.status != 0xa8 && p.status != 0xb0) c.f.clock += kRoutine;
        p.stage = 0;
        switch (p.status) {
            case 0x60: case 0x70:  // it is called, and will be written to
                p.rx.clear(), p.gives = false;
                answer(m, p, true, 0, c.f.clock);
                break;
            case 0x80: case 0x90: {  // a byte has come: the next one is only acknowledged while there is room
                const bool fits = p.rx.size() < p.room;
                if (fits) p.rx += static_cast<char>(p.byte);
                answer(m, p, fits, 0, c.f.clock);
                break;
            }
            case 0x88: case 0x98:  // one that it has not acknowledged: from now on it is deaf (as the real library)
                answer(m, p, false, 0, c.f.clock);
                break;
            case 0xa0: {  // the message is over: the bus is let go first, then the program hears of it
                answer(m, p, true, 0, c.f.clock);
                const Value all = m.data(std::move(p.rx));
                p.rx.clear();
                if (m.urgent(p.call[0], {all}, c.f.clock, &p.call[2], &self, true)) p.stage = 2;
                break;
            }
            case 0xa8: case 0xb0:  // somebody wants to read: the program is asked, and the clock stays down meanwhile
                p.gives = true, p.sent = 0;
                p.tx.clear();
                p.stage = 2;
                if (!isCall(p.call[1])) m.pins.remarks(p.port, PinHost::Unasked);
                if (isCall(p.call[1]) && m.urgent(p.call[1], {}, c.f.clock, &p.call[2], &self, true)) break;
                return turnUno(c, self, p);
            case 0xb8: {  // the next byte; the last one is marked as that
                const int b = p.sent < p.tx.size() ? static_cast<unsigned char>(p.tx[p.sent]) : 0xff;
                ++p.sent;
                answer(m, p, p.sent < p.tx.size(), b, c.f.clock);
                break;
            }
            default:  // 0xC0, 0xC8: no more is wanted, or there is no more
                p.gives = false;
                answer(m, p, true, 0, c.f.clock);
        }
    } else if (p.stage == 2) {  // the program's function has come to its end
        p.stage = 0;
        if (p.status != 0xa8 && p.status != 0xb0) return c.nothing();
        if (p.tx.empty()) p.tx.assign(1, '\0');  // (nothing was written: one byte goes out all the same)
        p.sent = 1;
        answer(m, p, p.tx.size() > 1, static_cast<unsigned char>(p.tx[0]), c.f.clock);
    }
    return c.nothing();
}

// ---- A Pico: libraries/Wire/src/Wire.cpp of arduino-pico -------------------------------------------------------------------------------------
// Its interrupt: a byte is wanted, and the queue is empty.
void asks(Machine& m, const Value& self, Callee& p, double at) {
    p.hungry = true;
    if (p.stage != 0) {
        p.again = true;
        return;
    }
    p.stage = 1;
    if (!m.urgent(p.call[2], {self}, at)) p.stage = 0;
}
// The chip itself.
void pico(Machine& m, const Value& self, Callee& p, double at) {
    switch (p.status) {
        case 0x80: case 0x90:
            if (p.rx.size() < p.room) p.rx += static_cast<char>(p.byte);
            answer(m, p, true, 0, at);
            break;
        case 0xa0:
            answer(m, p, true, 0, at);
            if (!p.rx.empty()) m.urgent(p.call[0], {m.data(std::move(p.rx))}, at);  // (onReceive() hears of nothing that is empty)
            p.rx.clear();
            break;
        case 0xa8: case 0xb0:
            p.gives = true;
            p.tx.clear();  // (what was left over, or written too early, is thrown away)
            if (!isCall(p.call[1])) m.pins.remarks(p.port, PinHost::Unasked);
            asks(m, self, p, at);
            break;
        case 0xb8:
            if (p.tx.empty()) asks(m, self, p, at);
            else answer(m, p, true, front(p.tx), at);
            break;
        case 0xc0: case 0xc8: p.gives = p.hungry = false; [[fallthrough]];
        default: answer(m, p, true, 0, at);
    }
}
Did turnPico(Call& c, const Value& self, Callee& p) {
    if (p.stage == 1) {
        c.f.clock += kQuick;
        p.again = false, p.stage = 2;
        if (isCall(p.call[1]) && c.m.urgent(p.call[1], {}, c.f.clock, &p.call[2], &self, true)) return c.nothing();
    }
    if (p.stage != 2) return c.nothing();
    p.stage = 0;  // (if nothing was written the clock stays down, until something is)
    if (p.again && p.hungry) asks(c.m, self, p, c.f.clock);
    return c.nothing();
}

// ---- An ESP32: cores/esp32/esp32-hal-i2c-slave.c, for the chip that cannot hold the clock ------------------------------------------------------
void esp(Machine& m, Callee& p, double at) {
    const auto task = [&](const Value& fn, std::vector<Value> args) {  // (i2c_slave_task)
        if (Fiber* const f = m.spawn(fn, std::move(args), at)) f->priority = f->own = 19;
    };
    const auto next = [&p] { return p.sent < p.tx.size() ? static_cast<unsigned char>(p.tx[p.sent++]) : 0xff; };  // (nothing ready: the line is left alone)
    const auto came = [&] {
        if (!p.rx.empty()) task(p.call[0], {m.data(std::move(p.rx))});
        p.rx.clear();
    };
    switch (p.status) {
        case 0x80: case 0x90:
            if (p.rx.size() < p.room) p.rx += static_cast<char>(p.byte);
            answer(m, p, true, 0, at);
            break;
        case 0xa0:
            answer(m, p, true, 0, at);
            if (p.byte) came();  // (at the STOP; with a new START it has to wait for the end of what follows)
            break;
        case 0xa8: case 0xb0:
            p.gives = true;
            if (p.sent >= p.tx.size()) m.pins.remarks(p.port, PinHost::Unready);
            [[fallthrough]];
        case 0xb8: answer(m, p, true, next(), at); break;
        case 0xc0: case 0xc8:
            p.gives = false;
            answer(m, p, true, 0, at);
            came();
            if (isCall(p.call[1])) task(p.call[1], {});  // (and now the program is asked, for the next time)
            break;
        default: answer(m, p, true, 0, at);
    }
}

// ---- MicroPython on a Pico: ports/rp2/machine_i2c_target.c and extmod/machine_i2c_target.c ------------------------------------------------------
int causesOf(const Callee& p) { return (p.pending | (p.rx.empty() ? 0 : cRx)) & ~p.masked; }
void wake(Machine& m, const Value& self, Callee& p, double at) {
    if (p.stage != 0 || !causesOf(p)) return;
    p.stage = 1;
    if (!m.urgent(p.call[2], {self}, at)) p.stage = 0;
}
// handle_event. 0: nobody wants to know; 1: the program's function will hear of it; 2: it runs now, and the routine goes on after it.
int tells(Machine& m, double& clock, const Value& self, Callee& p, int what, bool waits) {
    if (what & eMemMatch) p.memLast = p.memAt;
    if (!given(p.call[0]) || !(what & p.trigger)) return 0;
    p.flags = what & p.trigger;
    if (!p.hard) return m.serve(p.call[0], {self}, clock + 4.0 * m.pace.pin), 1;
    clock += kHard;
    return m.urgent(p.call[0], {self}, clock, waits ? &p.call[2] : nullptr, waits ? &self : nullptr, waits) && waits ? 2 : 1;
}
// machine_i2c_target_data_reset_helper: what was going on is over. True: the routine has to wait for the program's function.
bool ends(Machine& m, double& clock, const Value& self, Callee& p, bool waits) {
    const int was = p.data;
    p.data = Callee::Idle;
    if (was == Callee::Reading) return tells(m, clock, self, p, eEndRead, waits) == 2;
    return (was == Callee::MatchWrite || was == Callee::Writing) && tells(m, clock, self, p, eEndWrite, waits) == 2;
}
// mp_machine_i2c_target_read_bytes
size_t takes(Machine& m, double& clock, const Value& self, Callee& p, char* to, size_t most) {
    const size_t n = std::min(most, p.rx.size());
    std::copy_n(p.rx.begin(), n, to);
    p.rx.erase(0, n);
    p.masked &= ~cRx;
    if (p.full && p.rx.size() < kFifo) p.full = false, answer(m, p, true, 0, clock);
    if (p.stage == 0 && p.stops && p.rx.empty()) {  // (check_stop_pending, outside the routine)
        p.stops = false, p.chip = Callee::Idle;
        ends(m, clock, self, p, false);
    }
    wake(m, self, p, clock);  // (more may lie there)
    return n;
}
// mp_machine_i2c_target_write_bytes
size_t offers(Machine& m, double clock, Callee& p, const char* from, size_t n) {
    const size_t k = std::min(n, kFifo - std::min(kFifo, p.tx.size()));
    p.tx.append(from, k);
    p.masked &= ~cRd;
    if (p.hungry && !p.tx.empty()) p.hungry = false, answer(m, p, true, front(p.tx), clock);
    return k;
}
Bytes* memory(const Callee& p) {
    Bytes* const b = p.call[1].is(Sort::Bytes) ? static_cast<Bytes*>(p.call[1].o) : nullptr;
    return b && b->size() > 0 ? b : nullptr;
}
// The chip itself.
void micro(Machine& m, const Value& self, Callee& p, double at) {
    switch (p.status) {
        case 0x60: case 0x70:
            if (p.chip != Callee::Idle) p.pending |= cStart;
            answer(m, p, true, 0, at);
            break;
        case 0x80: case 0x90:
            p.rx += static_cast<char>(p.byte);
            if (p.rx.size() < kFifo) answer(m, p, true, 0, at);
            else p.full = true;  // (the clock stays down until the program has fetched some)
            break;
        case 0xa0:
            p.pending |= p.byte ? cStop : cStart;
            answer(m, p, true, 0, at);
            break;
        case 0xa8: case 0xb0:
            p.tx.clear();  // (what was left over is thrown away)
            p.pending |= cRd, p.hungry = true;
            break;
        case 0xb8:
            if (p.tx.empty()) p.pending |= cRd, p.hungry = true;
            else answer(m, p, true, front(p.tx), at);
            break;
        case 0xc0: case 0xc8:
            // "No more": MicroPython takes that for one more request, and the STOP follows at once.
            p.pending |= cDone | cStop;
            answer(m, p, true, 0, at);
            break;
        default: answer(m, p, true, 0, at);
    }
    wake(m, self, p, at);
}
// i2c_target_handler, which the chip's interrupt calls. Wherever it tells the program something it may have to wait for the program's
// function, and goes on here afterwards: p.stage says where.
Did turnMicro(Call& c, const Value& self, Callee& p) {
    Machine& m     = c.m;
    double&  clock = c.f.clock;
    const auto tell = [&](int what) {
        const int how = tells(m, clock, self, p, what, true);
        return p.handled = how != 0, how == 2;
    };
    for (;;) {
        switch (p.stage) {
            case 0: return c.nothing();
            case 1:  // why has it come?
                p.causes = causesOf(p);
                if (!p.causes) return p.stage = 0, c.nothing();
                p.pending &= ~p.causes, p.stage = 2;
                clock += kQuick;
                if ((p.causes & cStart) && p.chip != Callee::Idle) {  // a new START: whatever was going on is over
                    p.chip = Callee::Idle;
                    if (ends(m, clock, self, p, true)) return c.nothing();
                }
                break;
            case 2:  // something has come
                if (!(p.causes & cRx)) {
                    p.stage = 6;
                    break;
                }
                p.masked |= cRx, p.stage = p.chip == Callee::Writing ? 4 : 3;
                if (p.chip != Callee::Writing && ends(m, clock, self, p, true)) return c.nothing();
                break;
            case 3: case 11: {  // it was called, to be written to
                p.stage = p.stage == 3 ? 4 : 12;
                const bool waits = tell(eMatchWrite);
                p.data = Callee::MatchWrite;
                if (waits) return c.nothing();
                break;
            }
            case 4:
                p.stage = 5;
                if (tell(eWriteReq)) return c.nothing();
                break;
            case 5: {  // what the program's function has left goes into the memory, or one byte of it is thrown away
                Bytes* const mem = memory(p);
                char         b[4];
                if (!mem) p.data = Callee::Writing;
                // (A function of the program that has been told fetches it itself, now or later: until then no more is reported.)
                const size_t n = mem || !p.handled ? takes(m, clock, self, p, b, mem ? 4 : 1) : 0;
                for (size_t i = 0; mem && i < n; ++i) {
                    if (p.data == Callee::MatchWrite) p.data = Callee::Selects, p.memAt = 0, p.memLeft = p.memBytes;
                    if (p.data == Callee::Selects && p.memLeft > 0) {
                        p.memAt = p.memAt << 8 | static_cast<unsigned char>(b[i]);
                        if (--p.memLeft == 0) p.memAt %= static_cast<std::uint32_t>(mem->size()), tells(m, clock, self, p, eMemMatch, false);
                        continue;
                    }
                    p.data = Callee::Writing;
                    mem->data()[p.memAt % mem->size()] = b[i];
                    p.memAt = (p.memAt + 1) % static_cast<std::uint32_t>(mem->size());
                }
                p.chip = Callee::Writing, p.stage = 6;
                break;
            }
            case 6:  // somebody wants a byte, or has had enough
                if (!(p.causes & (cRd | cDone))) {
                    p.stage = 10;
                    break;
                }
                p.masked |= cRd, p.stage = p.chip == Callee::Reading ? 8 : 7;
                if (p.chip != Callee::Reading && ends(m, clock, self, p, true)) return c.nothing();
                break;
            case 7: {  // it was called, to be read from
                p.stage = 8;
                const bool waits = tell(eMatchRead);
                p.data = Callee::MatchRead;
                if (waits) return c.nothing();
                break;
            }
            case 8:
                p.stage = 9;
                if (tell(eReadReq)) return c.nothing();
                break;
            case 9: {  // the next byte of the memory; without one, and if the program has not been asked: a zero
                Bytes* const mem = memory(p);
                char         b   = 0;
                if (mem) {
                    if (p.data == Callee::Selects) p.memAt %= static_cast<std::uint32_t>(mem->size()), tells(m, clock, self, p, eMemMatch, false);
                    b       = mem->data()[p.memAt % mem->size()];
                    p.memAt = (p.memAt + 1) % static_cast<std::uint32_t>(mem->size());
                }
                p.data = Callee::Reading;
                if (mem || !p.handled) offers(m, clock, p, &b, 1);
                p.chip = Callee::Reading, p.stage = 10;
                break;
            }
            case 10:  // a STOP
                if (!(p.causes & cStop)) {
                    p.stage = 13;
                    break;
                }
                p.stage = p.chip == Callee::Idle ? 11 : 12;  // (nothing has come since it was called: only now it says that it was)
                if (p.chip == Callee::Idle && ends(m, clock, self, p, true)) return c.nothing();
                break;
            case 12:
                p.stage = 13;
                if (!p.rx.empty()) {  // (the end is told when all has been fetched)
                    p.stops = true;
                    break;
                }
                p.chip = Callee::Idle;
                if (ends(m, clock, self, p, true)) return c.nothing();
                break;
            case 13:
                p.stage = 14;
                if (p.stops && p.rx.empty()) {
                    p.stops = false, p.chip = Callee::Idle;
                    if (ends(m, clock, self, p, true)) return c.nothing();
                }
                break;
            default: p.stage = 1;  // (and once more, for what has come meanwhile)
        }
    }
}

// What a Fiber calls for an interrupt of this hardware, and again when a function of the program that it has called is over.
Did turn(Call& c) {
    if (c.n < 1 || !c.pos[0].is(Sort::Gadget) || static_cast<Gadget*>(c.pos[0].o)->thing != Thing::Target) return c.nothing();
    const Value self = c.pos[0];
    Callee&     p    = *static_cast<Callee*>(self.o);
    if (!live(c.m, p)) return p.stage = 0, c.nothing();
    return p.way == Callee::Uno ? turnUno(c, self, p) : p.way == Callee::Pico ? turnPico(c, self, p) : p.way == Callee::Micro ? turnMicro(c, self, p) : c.nothing();
}

// ---- Beginning and ending ---------------------------------------------------------------------------------------------------------------------
void retire(Machine& m, Callee& p, double at) {
    const auto it = std::find_if(m.ports.begin(), m.ports.end(), [&p](const Value& v) { return v.o == &p; });
    if (it == m.ports.end()) return;
    const Value held = *it;  // (the list may be all that holds it)
    m.ports.erase(it);
    p.stage = 0, p.chip = Callee::Inactive;
    if (m.pins.attends(p.port, -1, -1, -1, 0, false, PinHost::None, at)) m.acted(at);
}
bool begin(Call& c, const Value& self, Callee& p) {
    Machine& m = c.m;
    for (size_t i = m.ports.size(); i-- > 0;)  // (one piece of hardware answers to one of them)
        if (Callee& old = *static_cast<Callee*>(m.ports[i].o); old.port == p.port) retire(m, old, c.f.clock);
    p.call[2] = Value::of(static_cast<Object*>(m.make<Native>(turn, "turn")));
    c.f.clock += m.pace.pin;
    if (!m.pins.attends(p.port, p.pins[0], p.pins[1], p.address, 0, false, PinHost::Up, c.f.clock)) return false;
    m.ports.push_back(self);
    m.acted(c.f.clock);
    m.asksAnew();
    return true;
}

// ---- For the libraries of sketches -----------------------------------------------------------------------------------------------------------------
// What Print::write() takes: a number is one byte, a text its characters, anything else a row of bytes; then so many of them at most.
bool octets(Call& c, std::string& s) {
    if (c.n < 1) return c.raise("TypeError", "the bytes are missing"), false;
    const Value& x = c.pos[0];
    if (x.whole()) s.assign(1, static_cast<char>(x.i & 255));
    else if (x.is(Sort::Str)) s = static_cast<Str*>(x.o)->s;
    else if (x.is(Sort::Bytes) || x.is(Sort::Array)) {
        if (!bytesIn(c, x, s, "data")) return false;
    } else {  // (numbers: a char can be below 0)
        std::vector<Value> all;
        if (!c.m.iterate(x, all)) return false;
        s.clear();
        for (const Value& v : all) s += static_cast<char>(v.whole() ? v.i & 255 : 0);
    }
    if (const long long n = c.whole(1, nullptr, -1); n >= 0 && s.size() > static_cast<size_t>(n)) s.resize(static_cast<size_t>(n));
    return true;
}
Did tSend(Call& c) {  // Wire.write(what, how much of it, s that it may wait) where nobody has begun a transmission: an answer to whoever reads
    Callee&     p = mine(c);
    std::string s;
    if (!octets(c, s)) return Did::Raise;
    if (!live(c.m, p)) return c.f.stage = 0, c.give(Value::of(0));
    if (p.way == Callee::Uno) {  // (all of it or nothing, and only while somebody reads; the library says that it took it whatever comes of it)
        if (p.gives && p.tx.size() + s.size() <= p.room) p.tx += s;
        else if (!p.gives) c.m.pins.remarks(p.port, PinHost::Untimely);
        return c.give(Value::of(static_cast<long long>(s.size())));
    }
    // A Pico: straight into the chip's queue. What does not fit waits here until the other side has read some, as long as Wire waits for anything.
    if (c.f.stage == 0) c.f.stage = 1, c.f.since = c.f.clock, p.sent = 0;
    while (p.sent < s.size() && p.tx.size() < kFifo) p.tx += s[p.sent++];
    if (p.hungry && !p.tx.empty()) p.hungry = false, answer(c.m, p, true, front(p.tx), c.f.clock);
    if (p.sent < s.size() && c.f.clock < c.f.since + c.num(2, nullptr, 0.0)) return c.f.clock += 2e-5, Did::Again;  // (it looks again and again)
    c.f.stage = 0;
    return c.give(Value::of(static_cast<long long>(p.sent)));
}
Did tAsks(Call& c) {  // onRequest(): this function of the program is asked from now on
    mine(c).call[1] = c.n > 0 && isCall(c.pos[0]) ? c.pos[0] : Value::none();
    return c.nothing();
}
Did tNote(Call& c) {  // the library has noticed something about the program (PinHost::Remark)
    if (live(c.m, mine(c))) c.m.pins.remarks(mine(c).port, static_cast<int>(c.whole(0, nullptr, 0)));
    return c.nothing();
}
Did tLoad(Call& c) {  // slaveWrite(): this lies ready from now on, in place of what did before
    Callee&     p = mine(c);
    std::string s;
    if (c.n < 1 || !bytesIn(c, c.pos[0], s, "data")) return c.n < 1 ? c.raise("TypeError", "the bytes are missing") : Did::Raise;
    if (!live(c.m, p)) return c.give(Value::of(0));
    p.tx.assign(s, 0, std::min(s.size(), kAhead + p.room));
    p.sent = 0;
    return c.give(Value::of(static_cast<long long>(p.tx.size())));
}
Did tClose(Call& c) { return retire(c.m, mine(c), c.f.clock), c.nothing(); }

// ---- machine.I2CTarget ---------------------------------------------------------------------------------------------------------------------------
Did tReadInto(Call& c) {
    Callee&      p = mine(c);
    const Value* v = c.get(0, "buf");
    Bytes* const b = v && v->is(Sort::Bytes) ? static_cast<Bytes*>(v->o) : nullptr;
    if (!b || !b->open) return c.raise("TypeError", "a bytearray is needed, into which the bytes are written");
    if (!live(c.m, p)) return c.give(Value::of(0));
    return c.give(Value::of(static_cast<long long>(takes(c.m, c.f.clock, c.self, p, b->data(), b->size()))));
}
Did tWrite(Call& c) {
    Callee&     p = mine(c);
    std::string s;
    if (c.n < 1 || !bytesIn(c, c.pos[0], s, "buf")) return c.n < 1 ? c.raise("TypeError", "the bytes are missing") : Did::Raise;
    if (!live(c.m, p)) return c.give(Value::of(0));
    return c.give(Value::of(static_cast<long long>(offers(c.m, c.f.clock, p, s.data(), s.size()))));
}
Did tIrq(Call& c) {
    Callee& p = mine(c);
    if (c.n == 0 && !(c.names && !c.names->empty())) return c.give(c.self);  // (only asked for: nothing changes)
    const Value*    fn   = c.get(0, "handler");
    const long long what = c.whole(1, "trigger", eEndRead | eEndWrite);
    const bool      hard = c.yes(2, "hard", false);
    if (fn && given(*fn) && !isCall(*fn)) return c.raise("TypeError", "handler must be a function, without brackets after its name");
    if ((what & (eMatchRead | eMatchWrite | eReadReq | eWriteReq)) && !hard) return c.raise("ValueError", "hard IRQ required");
    p.call[0] = fn && given(*fn) ? *fn : Value::none();
    p.hard = hard, p.flags = 0, p.trigger = static_cast<int>(what & 63);
    return c.give(c.self);
}
Did tFlags(Call& c) { return c.give(Value::of(mine(c).flags)); }
Did tTrigger(Call& c) { return c.give(Value::of(mine(c).trigger)); }

const struct {
    const char* name;
    NativeFn    fn;
    bool        ofMicro;
} kMethods[] = {{"_send", tSend, false}, {"_load", tLoad, false},   {"_close", tClose, false}, {"_asks", tAsks, false}, {"_note", tNote, false}, {"deinit", tClose, true},
                {"readinto", tReadInto, true}, {"write", tWrite, true}, {"irq", tIrq, true},       {"flags", tFlags, true}, {"trigger", tTrigger, true}};

}  // namespace

// _wires.target(which of the two, SDA, SCL, address, bytes of a message that are kept, what a message is handed to, what is asked for an answer
// or None)
Did wTarget(Call& c) {
    Machine&  m   = c.m;
    const int sda = static_cast<int>(c.whole(1, nullptr, -1)), scl = static_cast<int>(c.whole(2, nullptr, -1));
    if (c.n < 7 || !isCall(c.pos[5]) || !(isCall(c.pos[6]) || c.pos[6].isNone())) return c.raise("TypeError", "target(bus, SDA, SCL, address, room, came, wanted)");
    for (int g : {sda, scl})
        if (!m.pins.exists(g)) return c.raise("ValueError", "there is no pin " + std::to_string(g));
    Callee* const p    = m.make<Callee>();
    const Value   self = Value::of(static_cast<Object*>(p));
    p->way     = m.pace.intBits == 16 ? Callee::Uno : std::strcmp(m.pace.board, "ESP32") == 0 ? Callee::Esp : Callee::Pico;
    p->port    = static_cast<int>(c.whole(0, nullptr, 0)) & 1, p->address = static_cast<int>(c.whole(3, nullptr, 0)) & 0x7f;
    p->pins[0] = sda, p->pins[1] = scl;
    p->room    = static_cast<size_t>(std::clamp<long long>(c.whole(4, nullptr, 32), 1, 4096));
    p->call[0] = c.pos[5], p->call[1] = c.pos[6];
    if (!begin(c, self, *p)) return c.raise("ValueError", "these two pins cannot be called over I2C");
    return c.give(self);
}

// machine.I2CTarget(id, addr, *, addrsize=7, mem=None, mem_addrsize=8, scl=None, sda=None)
Did mTarget(Call& c) {
    Machine& m = c.m;
    if (m.pins.canDac(25)) return c.raise("RuntimeError", "machine.I2CTarget is simulated on a Pico only: an ESP32 answers in a way of its own, which is not");
    const long long id = c.whole(0, "id", 0);
    if (id < 0 || id > 1) return c.raise("ValueError", "I2CTarget(" + std::to_string(id) + ") doesn't exist");
    const Value* const addr = c.get(1, "addr");
    if (!addr || !addr->whole()) return c.raise("TypeError", "'addr' argument required");
    if (c.whole(-1, "addrsize", 7) != 7) return c.raise("ValueError", "addresses of 10 bits are not simulated: addrsize=7");
    const Value* const mem  = c.get(-1, "mem");
    const long long    bits = c.whole(-1, "mem_addrsize", 8);
    int                sda = id ? 6 : 4, scl = id ? 7 : 5;
    if (const Value* v = c.get(-1, "scl"); v && given(*v)) {  // (each pin of an RP2040 belongs to one of the two)
        if (!pinNamed(c, v, scl, "bad SCL pin")) return Did::Raise;
        if (scl % 2 != 1 || (scl >> 1 & 1) != id) return c.raise("ValueError", "bad SCL pin");
    }
    if (const Value* v = c.get(-1, "sda"); v && given(*v)) {
        if (!pinNamed(c, v, sda, "bad SDA pin")) return Did::Raise;
        if (sda % 2 != 0 || (sda >> 1 & 1) != id) return c.raise("ValueError", "bad SDA pin");
    }
    if (mem && given(*mem)) {
        if (!mem->is(Sort::Bytes) || !static_cast<Bytes*>(mem->o)->open) return c.raise("TypeError", "object with buffer protocol required");
        if (bits < 0 || bits > 32 || bits % 8 != 0) return c.raise("ValueError", "mem_addrsize must be 0, 8, 16, 24 or 32");
        if (static_cast<Bytes*>(mem->o)->size() == 0) return c.raise("ValueError", "mem must have a byte at least");
    }
    Callee* const p    = m.make<Callee>();
    const Value   self = Value::of(static_cast<Object*>(p));
    p->way     = Callee::Micro;
    p->port    = static_cast<int>(id), p->address = static_cast<int>(addr->i) & 0x7f;
    p->pins[0] = sda, p->pins[1] = scl;
    p->call[0] = Value::none(), p->call[1] = mem && given(*mem) ? *mem : Value::none();
    p->memBytes = static_cast<int>(bits / 8);
    if (!begin(c, self, *p)) return c.raise("ValueError", "these two pins cannot be called over I2C");
    return c.give(self);
}

NativeFn targetMethod(const Gadget& g, const std::string& name) {
    const bool micro = static_cast<const Callee&>(g).way == Callee::Micro;
    for (const auto& k : kMethods)
        if (k.ofMicro == micro && name == k.name) return k.fn;
    return nullptr;
}
bool targetAttribute(Machine& m, Gadget& g, const std::string& name, Value& out) {
    (void)m;
    const Callee& p = static_cast<const Callee&>(g);
    if (p.way != Callee::Micro || name != "memaddr") return false;
    return out = Value::of(static_cast<long long>(p.memLast)), true;
}
std::string targetText(const Gadget& g) {
    const Callee& p = static_cast<const Callee&>(g);
    if (p.way != Callee::Micro) return "";
    return "I2CTarget(" + std::to_string(p.port) + ", addr=" + std::to_string(p.address) + ", scl=" + std::to_string(p.pins[1]) + ", sda=" + std::to_string(p.pins[0]) + ")";
}

// The hardware has something to report that is not known here yet.
bool attend(Machine& m) {
    bool did = false;
    for (size_t i = 0; i < m.ports.size(); ++i) {
        const Value self = m.ports[i];  // (the list may change below)
        Callee&     p    = *static_cast<Callee*>(self.o);
        const PinHost::Called* const e = m.pins.called(p.port);
        if (!e || e->number == p.seen) continue;
        if (p.way == Callee::Uno && p.stage != 0) continue;  // (one after the other)
        p.seen = e->number, p.status = e->status, p.byte = e->byte;
        const double at = e->at;
        did = true;
        if (p.way == Callee::Uno) {  // (its hardware does nothing by itself: every step is its interrupt routine's)
            p.stage = 1;
            if (!m.urgent(p.call[2], {self}, at)) p.stage = 0, --p.seen;
        } else if (p.way == Callee::Pico) {
            pico(m, self, p, at + kPrompt);
        } else if (p.way == Callee::Esp) {
            esp(m, p, at + kPrompt);
        } else {
            micro(m, self, p, at + kPrompt);
        }
    }
    return did;
}

}  // namespace ckt
