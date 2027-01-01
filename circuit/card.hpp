// =============================================================================
//  circuit/card.hpp  -  a memory card: what its controller does, and how one talks to it
// =============================================================================
//  In a microSD card is a small computer that guards the flash memory. Over SPI it
//  gets commands of six bytes, answers with one byte or a few, and hands over or
//  takes in blocks of 512 bytes with a sum behind them. Before that it has to be
//  woken up in the right way: a millisecond of supply, 74 clocks while nobody
//  selects it, then CMD0, and from there step by step until it says that it is
//  ready. Whoever leaves something out gets no answer, as on a table.
//
//  CardChip is that controller: bytes in, bytes out, and the time. It knows nothing
//  of wires (cards.cpp) nor of files (volume.hpp). The other side, how a library of
//  an Arduino or an ESP32 works with a card, is in card_python.cpp.
//
//  After the "Physical Layer Simplified Specification" of the SD Association.
// =============================================================================
#pragma once

#include "bus.hpp"
#include "volume.hpp"

#include <cstdint>
#include <memory>
#include <string>

namespace ckt {

class CardChip {
public:
    // Old: of version 1. Plain: of version 2, up to 2 GB. Both count in bytes. High: SDHC and SDXC, which count in blocks.
    enum class Make { Old, Plain, High };
    struct Pace {
        double reads  = 3e-4;            // s until a block comes that lies somewhere else
        double writes = 3e-3;            // s that it takes to write one
        double pause  = 0.12;            // s, now and then: it clears up in its memory
    };
    Pace pace;

    void  insert(std::shared_ptr<Store> s, Make make, std::uint32_t serial) { store_ = std::move(s), make_ = make, serial_ = serial, safe_ = -1.0, power(false, 0.0); }
    void  power(bool on, double t);      // its supply has come or gone: then it has forgotten everything but its blocks
    void  select(bool down, double t);   // its chip select
    bool  selected() const { return down_; }
    void  clocks(int n) { early_ += early_ < 74 ? n : 0; }  // while it is not selected
    bool  wantsClocks() const { return on_ && early_ < 74; }
    int   next() const { return out_; }  // what it puts out during the next byte
    void  takes(int byte, double t);     // a byte has gone in, and that one has come out
    Offer offers() const;

    bool   awake() const { return spi_; }                        // it has had its CMD0
    bool   ready() const { return spi_ && !idle_; }              // and is through with the rest
    bool   writes(double t) const { return t < busy_; }
    bool   reads(double t) const { return t < moves_; }
    double until() const { return busy_ > moves_ ? busy_ : moves_; }  // s: then the last of it is over
    double since() const { return begun_; }                      // s: when its supply came
    int    asked() const { return asked_; }                      // how many commands it has had since then
    int    last() const { return last_; }                        // the last of them
    bool   early() const { return refused_; }                    // somebody has called it before it had its clocks
    long long blocksRead = 0, blocksWritten = 0;

private:
    enum class Gets { Commands, Token, Data };                   // what it waits for
    enum class Sends { Nothing, One, Many };
    int         decide(double t);
    void        obey(double t);
    void        answer(int r1, const std::string& more = {});
    void        hands(std::string bytes, double at);              // a block of its own registers
    bool        place(std::uint32_t argument, std::uint32_t& block);  // false: there is no such block, and it has said so
    void        stored(double t);
    std::string registerOf(int command) const;                   // CSD and CID

    std::shared_ptr<Store> store_;
    Make          make_   = Make::High;
    std::uint32_t serial_ = 1;
    bool   on_ = false, down_ = false, spi_ = false, idle_ = true, app_ = false, sums_ = false, knows_ = false, refused_ = false;
    int    early_ = 0, out_ = 0xff, asked_ = 0, last_ = -1;
    double begun_ = 0.0, busy_ = -1.0, ready_ = -1.0, moves_ = -1.0, started_ = -1.0;  // started_: since when it gets ready
    double heard_ = 0.0;                                         // when the last byte was over
    Gets          gets_  = Gets::Commands;
    Sends         sends_ = Sends::Nothing;
    bool          many_  = false;                                // it writes one block after the other
    std::string   came_, goes_, own_;                            // of a command or a block; what it puts out; a register that is to come
    size_t        gone_  = 0;
    std::uint32_t block_ = 0, length_ = kBlockBytes, offset_ = 0, first_ = 0, end_ = 0, worn_ = 0, good_ = 0;
    int           erases_ = 0;
    std::uint32_t lately_ = 0xffffffffu;                         // the block that it has read or written last
    double        shown_  = -1.0, safe_ = -1.0;                  // since when a block goes out; when the one that came last is in its memory
    std::uint32_t stored_ = 0;                                   // where that one belongs,
    std::string   before_;                                       // and what was there until then
};

// The sums behind a command and behind a block
int cardSum7(const std::string& bytes);
int cardSum16(const std::string& bytes);

}  // namespace ckt
