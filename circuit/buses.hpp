// =============================================================================
//  circuit/buses.hpp  -  how a program talks to chips
// =============================================================================
//  The computer's side of the wires: it moves SDA and SCL, or the clock and the data
//  of SPI, edge by edge, waits for a chip that holds the clock down, reads each
//  answer from the voltage at the pin, and notices when nobody answers. If all that
//  has worked and both sides have understood the same, the bytes that follow may take
//  the short cut that bus.hpp describes.
//
//  A library's function often needs several conversations: ask for this, wait, then
//  for that. It is written as if they took no time, one line after the other. Where
//  one of them has not taken place yet the function is left (Wait), and when it is
//  over the function runs again from its beginning: now the answer is there.
// =============================================================================
#pragma once

#include "bus.hpp"
#include "machine.hpp"

namespace ckt {

struct Wires {                               // of an I²C bus
    int           sda = -1, scl = -1;
    double        hertz    = 100e3;
    PinHost::Pull pull     = PinHost::Up;    // the computer's own weak pull-ups
    double        patience = 0.025;          // s: so long a chip may hold SCL down
    bool          polite   = false;          // it waits until both wires are up before it begins, however long that takes
    bool          minds    = true;           // it notices when SDA stays down although it has let go of it, and gives up
};
struct Talk {                                // one conversation, from START to STOP
    enum End { Fine, Nobody, Refused, Stuck, Lost };
    int         address = 0;
    std::string out;                         // what is written
    int         in   = 0;                    // or how many bytes are read
    bool        read = false;
    bool        stop = true;                 // false: the next one begins with a repeated START
    double      rest = 0.0;                  // s until the next one
    // ---- What comes of it
    End         end  = Fine;                 // Nobody: no chip has this address; Refused: a byte was not acknowledged; Stuck: SCL stays down; Lost: SDA does
    std::string got;
    int         taken = 0;                   // so many bytes were acknowledged
};
struct Four {                                // SPI
    int    clock = -1, out = -1, in = -1, chip = -1;  // chip select: -1 if the program sees to it itself
    double hertz  = 1e6;
    int    mode   = 0;                       // 0 to 3
    bool   lowest = false;                   // the lowest bit of a byte comes first
    double gap    = 0.0;                     // s between two bytes
};
struct Stretch {                             // a part of a longer exchange over SPI
    std::string out;                         // these bytes go out ...
    int         waits = -1;                  // ... or one of 0xff after the other, until something else than this comes back (-1: no)
    size_t      most  = 1;                   // for so many of them at most
    int         wants = -1;                  // and this is what has to have come then, or everything ends here (-1: anything)
    double      rest  = 0.0;                 // s before it begins
    // ---- What comes of it
    std::string got;                         // of one that waits only the last byte
    bool        over = false;                // it has come to its end, and in the right way
};
struct Pulses {                              // one wire on which how long a pulse is says what the bit is: a string of lights
    int    gpio = -1;
    double high[2] = {4e-7, 8e-7}, low[2] = {8.5e-7, 4.5e-7};  // s, of a 0 and of a 1
};
struct Dip {                                 // one wire that is pulled down for a while: s
    double low  = 0.0;
    double look = -1.0;                      // so long afterwards the computer looks at it (below 0: it does not)
    double rest = 0.0;                       // and then waits
};

// Something that takes its time.
class Deed {
public:
    virtual ~Deed() = default;
    virtual bool go(Machine& m, Fiber& f) = 0;  // goes on; false: it has to be called once more later
};

class Chat {
public:
    struct Wait {};
    // ---- For the functions of libraries
    const std::vector<Talk>& talks(const Wires& w, std::vector<Talk> all);
    const Talk&              talk(const Wires& w, Talk one) { return talks(w, {std::move(one)}).front(); }
    const Talk&              write(const Wires& w, int address, std::string out, double rest = 0.0);
    const Talk&              ask(const Wires& w, int address, std::string out, int in);  // writes (a register's number), then reads
    const std::string&       swap(const Four& w, std::string out);
    const std::vector<Stretch>& row(const Four& w, std::vector<Stretch> all);  // with its chip select down from the first to the last
    void                     shine(const Pulses& w, std::string out);
    const std::string&       slots(int gpio, PinHost::Pull pull, std::vector<Dip> all);  // for each one that is looked at: 1 or 0
    // Pulls a wire down for so long, lets go of it, and measures how long it then stays high, low, high ... (s): 'count' times
    // at most, and as long as it changes within 'patience'.
    const std::vector<double>& dips(int gpio, PinHost::Pull pull, double low, size_t count, double patience);
    void                     rest(double seconds);
    // ---- For whoever runs them
    bool go(Machine& m, Fiber& f);
    void rewind() { at_ = 0; }
    explicit Chat(Machine& m) : m_(m) {}

private:
    template <class T, class... A>
    T& deed(A&&... a);
    Machine&                           m_;
    std::vector<std::shared_ptr<Deed>> deeds_;
    size_t                             at_ = 0, over_ = 0;
    double                             now_ = -1.0;  // how far they have got
};

// Runs such a function: body(chat) gives what the function gives.
template <class Body>
Did driven(Call& c, Body body) {
    if (!c.f.chat) c.f.chat = std::make_shared<Chat>(c.m);
    const std::shared_ptr<Chat> chat = c.f.chat;
    for (;;) {
        if (!chat->go(c.m, c.f)) return Did::Again;
        chat->rewind();
        try {
            const Did d = body(*chat);
            c.f.chat.reset();
            return d;
        } catch (const Chat::Wait&) {
        } catch (...) {
            c.f.chat.reset();
            throw;
        }
    }
}

// One of the program's threads is in the middle of a conversation over a bus.
bool onBus(const Machine& m);
// The program has ended: if that was in the middle of a conversation, the wires are let go (at this time, s).
void offBus(Machine& m, double at);
// Waits until a pin has a level: 1 it has it (at f.clock), 0 not yet: once more, -1 it has not got it by 'end'.
int comes(Machine& m, Fiber& f, int gpio, bool high, double end);
// The pin that a function is given first, as a number or as an object
bool pinAt(Call& c, int& gpio);

}  // namespace ckt
