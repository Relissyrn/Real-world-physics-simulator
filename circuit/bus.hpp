// =============================================================================
//  circuit/bus.hpp  -  how computers and the parts around them talk
// =============================================================================
//  A sensor on a bus sees nothing but the voltages at its pins. TwoWire and
//  FourWire turn them into bits and bytes, as the logic in such a chip does, and
//  say when it pulls a wire down to answer. What the bytes mean is the matter of
//  each chip: it is a Listener.
//
//  Every bit is a dozen steps of the engine, and one picture for a small display is
//  9000 bits. So there is a short cut, which only opens behind the real thing: once
//  a conversation has gone over the wires edge by edge, and each side has received
//  what the other one sent, the bytes that follow are handed over in one go. That
//  takes exactly as long as it does over the wires. The Hub is where the two learn
//  of each other: who has just acknowledged, and what it has understood. After a
//  second at most, after every change of the circuit, and as long as a probe looks
//  closely at the bus, it is edge by edge again.
// =============================================================================
#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace ckt {

class Device;  // device.hpp

// What a chip on an SPI bus puts out with the next bytes, as far as that is certain. Then whoever reads from it need not ask after
// each of them. The first one is certain in any case.
struct Offer {
    std::string bytes;
    double      until = 1e300;  // s: for a byte after that the one before it has to be over by then
    bool        blind = true;   // whatever goes in meanwhile; false: as long as nothing but 0xff does
};

// A chip that something can be sent to. Times are seconds of the circuit's time.
class Listener {
public:
    virtual ~Listener() = default;
    virtual bool ready() const = 0;                         // it has power
    virtual bool talks() const { return true; }             // false: it only has pins that are high or low
    virtual char speaks() const { return 0; }               // 'I' I²C, 'S' SPI, 'L' the pulses of a string of lights, 'T' it only looks when one wire goes down; else it needs to see every edge
    virtual bool atOnce(size_t bytes) const { return (void)bytes, true; }  // nobody outside would see it if so many bytes came in one go
    // ---- I²C
    virtual bool answers(int address, bool reads) const { return (void)address, (void)reads, false; }              // it has this address
    virtual bool called(int address, bool reads, double t) { return (void)address, (void)reads, (void)t, false; }  // is it meant? Then it acknowledges
    virtual bool takes(int byte, double t) { return (void)byte, (void)t, true; }  // false: it does not acknowledge
    virtual int  gives(double t) { return (void)t, 0xff; }   // the next byte of what is read from it
    virtual void ends(double t) { (void)t; }                 // STOP, or its chip select goes up
    virtual void over() {}                                   // the short cut is through: the logic at its wires waits for the next START
    // ---- SPI: a byte goes in while another one comes out
    virtual bool chosen() const { return false; }            // its chip select is down
    virtual bool shifts() const { return false; }            // it takes in what others are told, too, and does nothing with it yet
    virtual bool numb() const { return false; }              // whatever it is told is lost, and it says nothing but ones, until its chip select has gone up
    virtual int  swaps(int byte, double t) { return (void)byte, (void)t, 0xff; }
    virtual bool replies() const { return false; }           // a computer wants to know what comes out,
    virtual bool answersAt(int pin) const { return (void)pin, false; }  // at this pin of it
    virtual int  atInput() const { return -1; }              // what stands just now where its orders come in: 1 or 0; -1: it does not say
    virtual Offer offers() const { return {}; }
    // ---- A wire that only goes there: a serial port's bytes, the colours of a string of LEDs
    virtual void hears(int byte, double t) { (void)byte, (void)t; }
    // ---- Many wires side by side (a text display): 0 to 7 carry data, 8 says what they mean, 9 goes down when they are to be
    // read, and as long as 10 is high nothing goes in. It hears the levels of the first nine, and notes them in the hub.
    virtual int  lead(int pin) const { return (void)pin, -1; }  // which of them a pin is
    virtual std::string puzzled() const { return {}; }       // why nothing comes of what a computer sends

    double told  = -1.0;  // s: when a computer last sent it something that it understood, or had something from it
    int    drops = 0;     // how often its supply has broken down
};

// Where computers and listeners of one circuit learn of each other.
class Hub {
public:
    Hub() { renew(); }
    void renew() {
        static std::atomic<int> made{0};
        id = ++made;
    }
    int id = 0;                      // another one after every change of the circuit: whatever was proven has to be proven anew
    std::vector<Listener*> all;
    std::vector<const Device*> lamps, remotes;  // whose light the infrared receivers see: LEDs and remote controls (remotes.cpp)
    struct Note {
        Listener* who;
        double    at;
        int       byte;              // what it has understood, or, with 0x100, what it has sent; with 0x200: it was called
        const void* line;            // which of its wires: for those that have several
        int         back, driven;    // of SPI: what it has put out meanwhile, and which bits of that it really had on the wire
    };
    std::deque<Note> notes;
    void note(Listener* who, double at, int byte, const void* line = nullptr, int back = 0, int driven = 0) {
        who->told = at;
        notes.push_back({who, at, byte, line, back, driven});
        if (notes.size() > 4096) notes.pop_front();
    }
    bool here(const Listener* who) const {
        for (const Listener* l : all)
            if (l == who) return true;
        return false;
    }
};

// ---- The logic behind a chip's SDA and SCL ------------------------------------------------------------------------------
class TwoWire {
public:
    // The levels at its pins now; true: it changes what it does with SDA.
    bool sees(bool clock, bool data, double t, Listener& chip, Hub* hub) {
        const bool wasClock = clock_, wasData = data_, held = pulls_;
        clock_ = clock, data_ = data;
        if (clock && wasClock) {
            if (data == wasData) return false;
            if (state_ == Takes || state_ == Gives) chip.ends(t);
            state_ = data ? Idle : Address, count_ = byte_ = 0, pulls_ = false;  // STOP, or START
        } else if (clock) {                                   // the clock rises: a bit counts
            if (state_ == Address || state_ == Takes) byte_ = count_ < 8 ? byte_ << 1 | (data ? 1 : 0) : byte_;
            else if (count_ == 8) more_ = !data;             // the computer acknowledges what it has read
            ++count_;
        } else if (wasClock) {                                // it falls: the next one may be put out
            if (state_ == Address && count_ == 8) {
                reads_ = (byte_ & 1) != 0;
                if (chip.ready() && chip.called(byte_ >> 1, reads_, t)) {
                    pulls_ = true;
                    if (hub) hub->note(&chip, t, 0x200 | byte_);
                } else {
                    state_ = Idle;
                }
            } else if (state_ == Takes && count_ == 8) {
                pulls_ = chip.takes(byte_, t);
                if (hub) hub->note(&chip, t, byte_);
            } else if (count_ == 9) {
                if (state_ == Address) state_ = reads_ ? Gives : Takes, more_ = true;
                if (state_ == Gives && !more_) state_ = Idle;
                pulls_ = false, count_ = byte_ = 0;
                if (state_ == Gives) {
                    byte_ = chip.gives(t);
                    if (hub) hub->note(&chip, t, 0x100 | byte_);
                    pulls_ = (byte_ & 0x80) == 0;
                }
            } else if (state_ == Gives) {
                pulls_ = count_ < 8 && ((byte_ >> (7 - count_)) & 1) == 0;
            }
        }
        return pulls_ != held;
    }
    bool pulls() const { return pulls_; }  // SDA down
    bool read() const { return state_ == Gives || (state_ == Address && reads_ && count_ > 7 && pulls_); }  // its bytes are being fetched
    bool clock() const { return clock_; }
    bool data() const { return data_; }
    void reset() { state_ = Idle, pulls_ = false, count_ = byte_ = 0; }

private:
    enum { Idle, Address, Takes, Gives } state_ = Idle;
    bool clock_ = true, data_ = true, pulls_ = false, reads_ = false, more_ = false;
    int  count_ = 0, byte_ = 0;
};

// ---- The logic behind clock, data in, data out and chip select ---------------------------------------------------------------
// Takes a bit in when the clock rises and puts the next one out when it falls (SPI's modes 0 and 3, which nearly all chips use).
class FourWire {
public:
    // true: it changes what it does with its output.
    bool sees(bool clock, bool data, bool chosen, double t, Listener& chip, Hub* hub) {
        const bool wasClock = clock_, was = chosen_, had = high_;
        clock_ = clock, chosen_ = chosen;
        if (chosen && !was) count_ = in_ = 0;
        if (!chosen) {
            if (was) chip.ends(t);
            high_ = true;
            return was;
        }
        if (chosen && !was) high_ = (out_ & 0x80) != 0;
        if (clock && !wasClock) {
            in_ = (in_ << 1 | (data ? 1 : 0)) & 0xff;
            if (++count_ == 8) {
                out_ = chip.swaps(in_, t);
                if (hub) hub->note(&chip, t, in_);
                count_ = 0;
            }
        } else if (!clock && wasClock) {
            high_ = ((out_ >> (7 - count_)) & 1) != 0;
        }
        return high_ != had;
    }
    bool chosen() const { return chosen_; }
    bool high() const { return high_; }
    void reset() { chosen_ = false, high_ = true, count_ = in_ = 0; }

private:
    bool clock_ = false, chosen_ = false, high_ = true;
    int  count_ = 0, in_ = 0, out_ = 0xff;
};

// ---- A serial port ------------------------------------------------------------------------------------------------------------
// When its wire changes, from high at rest, as these bytes go out from a moment on (serial.cpp). A frame: how many bits of
// data, + 16 with odd parity, 32 with even, + 256 for each stop bit. Gives when all are out.
double serialEdges(const std::string& bytes, double baud, int frame, double from, std::vector<double>& edges);

// ---- What a part shows ---------------------------------------------------------------------------------------------------------
// The picture on a display: one number for each dot, 0xRRGGBB, or how bright it is.
struct Screen {
    int                        w = 0, h = 0;
    bool                       colour = false;     // else: 0 to 255
    std::vector<std::uint32_t> dots;
    int                        changed = 0;        // which picture it is: every one has a number of its own
    double                     back = 0.0;         // of an LCD's light behind it: 0 to 1
    std::string                words;              // what is written on it, where it knows letters: line by line
    void                       renew() {
        static int made = 0;
        changed = ++made;
    }
};

}  // namespace ckt
