// =============================================================================
//  circuit/avr.hpp  -  the chip of an Uno, which carries out real machine code
// =============================================================================
//  An ATmega328P as its data sheet describes it: the instructions with the cycles
//  that each of them takes (avr.cpp), and what works on its own beside the
//  processor (avr_ports.cpp): three timers, the serial port, I²C, SPI, the
//  converter, the EEPROM, the watchdog, interrupts and sleep.
//
//  What the Arduino IDE makes of a sketch runs here as it does on the board. The
//  pins are moved at the cycle at which the processor moves them, and an input is
//  read as the circuit is at that cycle. Where the processor would have to look at
//  the circuit and that is not calculated so far, it stops and goes on from there.
//
//  Its parts do not count every cycle. Each says when something will next happen by
//  itself (due_), and is brought up to date when somebody looks at it.
// =============================================================================
#pragma once

#include "bus.hpp"
#include "runner.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace ckt {

class Avr : public Runner {
public:
    static constexpr int kFlash = 16384;  // words
    static constexpr int kRam   = 0x900;  // the registers, those of the ports, then 2048 bytes

    explicit Avr(PinHost& host);
    bool load(const std::string& hex, ScriptError& error);

    void   start(double t) override;
    double run(double until) override;
    // (When it has to look at the circuit it wants to be shown every piece of it, however short, even if it is a little ahead.)
    double clock() const override { return over_ ? 1e300 : wait_ || eyes_ || twiEars_ ? std::min(when(now_), known_) : when(now_); }
    bool   ahead() const override { return true; }
    void   interrupt() override {}
    void   type(const std::string& text) override;
    bool   ended() const override { return over_; }
    int    at() const override;
    const ScriptError& wrong() const override { return bad_; }
    const std::string& said() const override { return out_; }
    long long          saidInAll() const override { return outAll_; }
    void               goesOn(const std::string& was, long long inAll) override { out_ = was, outAll_ = inAll; }
    std::vector<std::pair<std::string, std::string>> knows() const override;

    // For the checks
    std::uint64_t cycles() const { return now_; }
    int           memory(int address) const { return ram_[static_cast<size_t>(address)]; }
    int           status() const { return sreg_; }

private:
    using Cycle = std::uint64_t;
    static constexpr Cycle kIdle = ~static_cast<Cycle>(0) >> 2;

    // ---- The processor (avr.cpp)
    struct Op {
        std::uint8_t  what = 0, d = 0;
        std::uint16_t k = 0;
    };
    void decode(int word);
    void work(Cycle until);              // instructions up to there, or until something is up (stop_)
    void enter(int vector);              // an interrupt
    int  in(int address);                // a port's register, as the processor reads it; may set wait_
    void out(int address, int value);
    void bitOut(int address, int bit, bool on);  // SBI and CBI
    void kick() { stop_ = now_; }        // the processor is to look around before its next instruction
    void die(const std::string& what);

    double when(Cycle c) const { return t0_ + static_cast<double>(static_cast<std::int64_t>(c - c0_)) * tick_; }
    Cycle  after(double t) const;        // the first cycle that does not lie before t
    Cycle  cycles(double seconds) const { return static_cast<Cycle>(seconds / tick_ + 0.5); }

    PinHost&                   pins;
    std::vector<std::uint16_t> flash_;
    std::vector<Op>            code_;
    std::array<std::uint8_t, kRam> ram_{};
    int                        pc_ = 0, sp_ = kRam - 1, sreg_ = 0, lowest_ = kRam - 1;
    Cycle                      now_ = 0, stop_ = 0, c0_ = 0;
    double                     t0_ = 0.0, tick_ = 1.0 / 16e6;
    double                     seen_ = -1e300, known_ = 0.0;  // so far the circuit is known now; and so far has it been shown
    bool                       wait_ = false;     // it has to look at the circuit first
    bool                       over_ = false, begun_ = false;
    bool                       asked_ = false;    // something wants to interrupt, whether that is allowed or not
    bool                       calm_ = false;     // but one more instruction comes first
    int                        blank_ = 0, looked_ = 0xff, halt_ = 0;
    ScriptError                bad_;
    std::string                out_;
    long long                  outAll_ = 0;
    std::pair<int, int>        takes_{};           // bytes: the program, its variables
    int                        lineAt(int word) const;
    std::vector<std::pair<int, int>> lines_;      // of the source, by the word at which they begin
    struct Symbol {
        std::string name;
        int         address;
        char        sort;                // see elf.cpp
        int         size, count;
    };
    std::vector<Symbol>        symbols_;

    // ---- What works beside it (avr_ports.cpp)
    enum Due { dTimer0, dTimer1, dTimer2, dSend, dHear, dSpi, dFlush, dShine, dAdc, dTwi, dEeprom, dDog, dCall, dPins, kDues };
    std::array<Cycle, kDues> due_{};
    Cycle next() const;
    bool  happens();                     // what is due now; false: it has to look at the circuit first
    int   asks() const;                  // the first interrupt that wants the processor, or -1
    void  taken(int vector);             // it has been given it
    bool  waits() { return wait_ = true, false; }
    bool  looks(double t) { return t <= seen_ || waits(); }
    void  acted(double t);               // the circuit has to know what has just been done, and nobody looks beyond that before
    bool  sleeps_ = false, deep_ = false;
    Cycle slept_ = 0;
    void  dozes();
    void  wakes();
    void  clocks(int shift);             // the processor's clock is divided by 2^shift
    Cycle clockOpen_ = 0;

    // Pins: which part of the chip moves one, and what the circuit was told last.
    struct Foot {
        int    how  = 0;                 // 0 as after a reset, 1 input, 2 output, 3 open drain, 4 pulses, 5 a signal that a port takes care of
        bool   high = false, pull = false;
        double hertz = 0.0, share = 0.0, rises = 0.0;
    };
    std::array<Foot, 20> feet_;
    std::array<int, 3>   wired_{};       // bits of the ports B, C, D that something is connected to
    int                  hub_ = -1;
    static int gpio(int port, int bit) { return port == 0 ? 8 + bit : port == 1 ? 14 + bit : bit; }
    bool isWired(int g) const { return (g < 8 ? wired_[2] >> g & 1 : g < 14 ? wired_[0] >> (g - 8) & 1 : wired_[1] >> (g - 14) & 1) != 0; }
    void foot(int g, Cycle at);          // what it does is worked out anew
    void portOut(int address, int value);
    int  portIn(int port, int mask);

    // Timers
    enum class Way { Count, Fast, Phase, Exact };
    struct Timer {
        int      number = 0;
        unsigned most   = 0xff;          // so far can it count
        int      shift  = -1;            // a tick is 2^shift cycles; -1: it stands
        int      outside = 0;            // it counts the rising (1) or falling (-1) edges at a pin
        Way      way    = Way::Count;
        int      topIs  = 0;             // 0 fixed, 1 the number OCRA, 2 ICR1
        unsigned fixed  = 0xff, capture = 0;
        unsigned at     = 0;
        bool     down   = false;
        Cycle    upTo   = 0;
        std::array<unsigned, 2> use{}, later{};  // the numbers that it compares with, and those that come next
        bool     newer  = false;
        bool     blocks = false;         // it has just been set: no match at its next tick
        int      com[2] = {0, 0};
        bool     level[2] = {false, false};
        int      flags  = 0;             // TOV 1, OCFA 2, OCFB 4, ICF 32
        unsigned top() const { return topIs == 0 ? fixed : topIs == 1 ? use[0] : capture; }
        bool     one() const { return way == Way::Count || way == Way::Fast; }
    };
    std::array<Timer, 3> timers_;
    Cycle                reset_[2] = {0, 0};  // when the dividers of timers 0 and 1, and of 2, began at 0
    int                  half_ = 0;           // of a 16-bit register: the byte that waits
    bool                 asked1_ = false;     // the program looks at timer 1's flags
    bool     stands(const Timer& t) const;
    void     modes(Timer& t);                 // what its control registers say
    void     go(Timer& t, Cycle to);
    void     ticks(Timer& t, Cycle n);
    Cycle    leaves(const Timer& t, unsigned v) const;     // ticks until it goes on from this number
    Cycle    tickAfter(const Timer& t, Cycle n) const;     // the cycle of the n-th tick from now
    void     plan(Timer& t);
    void     again(Timer& t, Cycle at) { plan(t), foot(kOut[t.number][0], at), foot(kOut[t.number][1], at); }
    void     timerOut(int address, int value);
    int      timerIn(int address);
    static bool joined(const Timer& t, int c);
    void     shape(const Timer& t, int c, Foot& f) const;  // what it does with its pin
    static constexpr int kOut[3][2] = {{6, 5}, {9, 10}, {11, 3}};

    // The serial port
    Cycle       sendEnds_ = 0, typedNext_ = 0;
    int         sending_ = -1, held_ = -1, heardLast_ = 0;
    std::string typed_, spoken_;
    double      spokenAt_ = 0.0;
    struct Got {
        int byte, status;
    };
    std::deque<Got> got_;
    double bitTime() const;
    int    frame() const;                // as serialEdges() wants it
    Cycle  frameCycles() const;
    void   serialOut(int address, int value);
    void   sends(int byte, Cycle from);
    bool   hears(Cycle at);
    void   receives(int byte, bool broken);
    void   hearken(Cycle at);
    void   hearsNext(Cycle at);
    void   tells();

    // Bytes that are handed over without their edges, once the way over the wires has been proven (bus.hpp)
    struct Trust {
        int                    address = 0, hub = 0;
        std::vector<Listener*> who;
        double                 until = 0.0, each = 0.0, rise = 0.0;  // s for a bit
        int                    shown    = 0;    // of SPI, what has been seen to get through: 1 a 0 that a chip has sent back, 2 a 1, 4 a 0 to the chip, 8 a 1,
        double                 quickest = 0.0;  // at this speed (s for a bit)
    };
    struct Block {
        bool                   done = false, failed = false, any = false;
        int                    hub = 0, byte = 0xff;
        std::vector<Listener*> who, besides;
        std::vector<char>      deaf, reaches;  // by who: nothing of it gets to this one (2: and that does not matter now); its answers come
        std::string            bytes;
        Offer                  offer;
        std::vector<double>    times;
    };

    // I²C
    enum class Phase { Rest, Free, Begin, First, Data, Let, Rise, Look, Fall, Last, Handed };
    enum class Job { None, Start, Stop, Sends, Gets };
    Phase                  twi_ = Phase::Rest;
    Job                    twiJob_ = Job::None;
    bool                   twiHeld_ = false;     // SCL is down: the bus is ours
    bool                   twiHidden_ = false;   // the wires have seen nothing of this conversation
    bool                   twiOwes_ = false;     // but now they have to: a START comes before this byte
    int                    twiMode_ = 0;         // 0: an address comes next, 1: it writes, 2: it reads
    int                    twiByte_ = 0, twiBit_ = 0;
    bool                   sda_ = true, scl_ = true;
    double                 twiAt_ = 0.0, twiLow_ = 0.0, twiLet_ = 0.0, twiFree_ = 0.0, twiBegun_ = 0.0, twiWaited_ = 0.0;
    int                    twiBits_ = 0, twiProven_ = 0, twiEnd_ = 0, twiAddress_ = 0;
    std::string            twiSaid_;
    std::vector<int>       twiNotes_;
    std::vector<Listener*> twiWho_;
    std::vector<Trust>     twiTrusts_;           // (address -1: the wires as such: whoever is called answers)
    std::shared_ptr<Block> twiBlock_;
    double twiBit() const;                       // s
    bool   twiWanted(int address, bool reads) const;  // somebody on both wires has it
    void   twiPlan(Phase p, double at) { twi_ = p, twiAt_ = at, due_[dTwi] = after(at); }
    void   twiOut(int value);
    void   twiJob(double t);
    bool   twiGoes();
    void   twiDone(int status);
    void   twiByte(double t);
    void   twiNext(double t);
    void   twiLines(bool sda, bool scl, double t);
    bool   twiQuick() const;
    void   twiAgree(int note);
    void   twiTrust(int address, double now);
    Trust* twiWay(int address, bool reads, double now);
    void   twiHand(double from, double to);
    void   twiCloses(double t);
    bool   rises(int g, double from, double& t);
    // The chip as one that others call. The board has the hardware for it (PinHost::attends): that watches the wires, acknowledges and
    // holds SCL down; what it reports gets into TWSR and sets TWINT, and the program's answer is that it clears TWINT.
    int    twiAs_ = -1;          // whom that hardware listens for: address | mask << 8 | general calls << 16; -1: nobody
    int    twiCalls_ = 0;        // the number of its last report that has got here
    bool   twiCalled_ = false;   // one stands in TWSR and waits for the program
    bool   twiAcks_ = true;      // TWEA, as that hardware knows it
    bool   twiEars_ = false;     // somebody could call: the chip must not get ahead of the circuit
    double twiSince_ = -1e300;   // when that hardware was last told whom to listen for
    void   twiAttend(double t);  // TWCR, TWAR or TWAMR has been written
    void   twiAnswer(int v, double t);
    void   twiListens();
    bool   twiCame(Cycle at);

    // SPI
    enum class Shift { Rest, Asks, Knows, Hears, Bits };
    Shift                  spi_ = Shift::Rest;
    int                    spiByte_ = 0, spiIn_ = 0, spiBit_ = 0;
    Cycle                  spiFrom_ = 0;
    bool                   spiRead_ = false, mosi_ = true, spiProven_ = false, spiUnsure_ = false;  // (not every level of its answers has been seen to come)
    double                 acted_ = -1.0, spiKnown_ = -2.0;  // when a pin was last moved; when it was last asked who is meant
    std::vector<Listener*> spiWho_, spiBesides_;
    std::vector<char>      spiDeaf_, spiReaches_;
    std::vector<Trust>     spiTrusts_;
    std::shared_ptr<Block> spiAsk_, spiBlock_, spiReply_;
    std::string            spiSaid_, spiGot_;
    Offer                  spiOffer_;                        // what the chip that is meant puts out next
    size_t                 spiTaken_ = 0;                    // so much of that has been fetched
    double                 spiOver_  = -1.0;                 // and when the last byte was over
    bool                   spiIdle_ = true;                  // MISO, when nobody does anything with it
    double                 spiSaidAt_ = 0.0;
    int    spiBitCycles() const;
    bool   spiQuick() const;
    int    spiHeard(int byte) const;
    void   spiOut(int byte);
    bool   spiGoes(Cycle at);
    void   spiEnds();
    void   spiFlush(double t);
    static void spiMeant(const PinHost& host, Block& b);
    static int  spiOwn(const Listener& l) { return l.atInput() > 0 ? 0xff : 0; }  // nothing gets to it: what it hears is what stands at its input
    static int  spiLevels(int byte, int of = 0xff) { return ((~byte & of) != 0 ? 1 : 0) | ((byte & of) != 0 ? 2 : 0); }  // a 0 is among these bits, and a 1
    void   spiTells();

    // A string of lights at a pin: programs make its pulses by counting the processor's cycles.
    struct Shine {
        int                    gpio = -1, hub = 0;
        std::vector<Listener*> who;
        bool                   high = false, hidden = false;    // nobody was told that it is up
        double                 rose = 0.0, fell = -1.0, until = -1.0, since = 0.0, began = 0.0;
        int                    bits = 0, byte = 0;
        std::string            sent, bytes, said;               // over the wire since then; not handed over yet; in this picture
    };
    std::vector<Shine> shines_;
    Shine* shine(int g);
    bool   shines(int g, bool high, Cycle at);                  // true: the circuit need not know of it
    bool   proves(int g, double t);
    void   handsOver(Shine& s, double t);
    void   shineEnds(Cycle at);

    // The converter, the EEPROM, the watchdog
    Cycle adcBase_ = 0, adcEnds_ = 0;
    int   adcStage_ = 0, adcValue_ = 0, adcMux_ = 0, adcResult_ = 0;
    bool  adcFirst_ = true, adcLocked_ = false;
    void  adcOut(int address, int value);
    void  adcStarts(Cycle from);
    bool  adcGoes(Cycle at);
    int   adcWants(const Timer& t) const;  // the flags of a timer that start a measurement
    int   comparator();
    std::string& eeprom();
    void  eepromOut(int value);
    Cycle eepromOpen_ = 0, dogFrom_ = 0, dogOpen_ = 0;
    int   eepromTo_ = 0, eepromByte_ = 0;
    void  dogOut(int value);
    void  dogSet();
    void  dogBites(Cycle at);

    // What needs every edge at a pin: interrupts, and timers that count them
    struct Eye {
        int    gpio;
        double upTo;                     // it has looked so far
        bool   wired, known, up;         // and saw it like this
    };
    struct Turn {
        int    gpio;
        double t;
    };
    std::vector<Eye>     watch_;
    std::deque<Turn>     turns_;         // edges that it has seen and that have not got through yet
    bool                 eyes_ = false;  // it needs all of the circuit
    std::array<bool, 20> level_{};       // of the pins, as the rest of the chip knows them
    void watches(Cycle at);
    void look();
    void turnsDue();
    bool turned(Cycle at);
    void edges(int g, bool up, Cycle at);
};

}  // namespace ckt
