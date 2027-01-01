// =============================================================================
//  circuit/cards.cpp  -  a memory card in its slot, on a small board
// =============================================================================
//  The card itself works with 3.3 V and nothing else. Three kinds of boards are sold
//  for it. One has a regulator, and a chip of four buffers that makes 3.3 V of 5 V:
//  it is cheap, needs 5 V, and as its makers have tied the fourth buffer on it keeps
//  driving MISO even if somebody else is meant. One is built with more care. And one
//  is nothing but contacts.
//
//  Where the numbers come from: the SD Association's specification and the data
//  sheets of SanDisk (2.7 to 3.6 V, up to 100 mA), Advanced Monolithic Systems
//  (AMS1117), NXP (74LVC125A) and Texas Instruments (CD74HC4050).
// =============================================================================
#include "cards.hpp"
#include "kit.hpp"
#include "parts.hpp"

#include <array>

namespace ckt {

namespace {

enum Board { kRegulated, kCareful, kBare };
int boardOf(const Part& p) { return std::clamp(static_cast<int>(p.get("board")), 0, 2); }

class MemoryCard : public Kit {
public:
    explicit MemoryCard(const Part& p) : Kit(p, std::array<double, 3>{3.8, 2.85, 2.7}[static_cast<size_t>(boardOf(p))], std::array<double, 3>{12.0, 6.0, 1e3}[static_cast<size_t>(boardOf(p))], boardOf(p) == kBare ? 1e3 : 3.3), board_(boardOf(p)) {
        const double up = board_ == kCareful ? 0.52 : board_ == kBare ? 0.6 : 0.48, down = board_ == kCareful ? 0.46 : board_ == kBare ? 0.3 : 0.43;
        cs_ = in(p, "CS", up, down), data_ = in(p, "MOSI", up, down), clock_ = in(p, "SCK", up, down);
        back_ = out(p, "MISO", board_ == kRegulated ? 20.0 : 50.0);
        // What holds the lines up while nobody does: resistors to the card's own supply.
        for (const char* const name : board_ == kRegulated ? std::vector<const char*>{"CS", "MOSI", "SCK"} : std::vector<const char*>{"CS", "MISO"}) holds_.push_back(out(p, name, board_ == kRegulated ? 1e4 : 4.7e4));
        drop_ = board_ == kRegulated ? 1.1 : board_ == kCareful ? 0.12 : 0.0;
    }
    bool fits(const Part& p) const override { return boardOf(p) == board_; }
    void set(const Part& p) override {
        chip_.pace = {p.get("reads"), p.get("writes"), p.get("pause")};
        size_ = static_cast<int>(p.get("size")), shape_ = static_cast<int>(p.get("format")), files_ = p.files, serial_ = static_cast<std::uint32_t>(p.id) * 2654435761u | 1u;
        const bool was = std::exchange(in_, p.get("card") > 0.5);
        if (store_) fill();
        if (was != in_ && awake_) chip_.power(in_, now_), show();
    }
    void inherit(const Device& d) override {
        Kit::inherit(d);
        const MemoryCard& o = static_cast<const MemoryCard&>(d);
        const bool was = in_;
        store_ = o.store_, had_ = o.had_, madeSize_ = o.madeSize_, madeShape_ = o.madeShape_, good_ = o.good_;
        const CardChip::Pace pace = chip_.pace;
        chip_ = o.chip_, chip_.pace = pace, in_ = o.in_, count_ = o.count_, word_ = o.word_, now_ = o.now_, loose_ = o.loose_, heard_ = o.heard_, hurt_ = o.hurt_;
        if (store_) fill();
        if (std::exchange(in_, was) != was && awake_) chip_.power(in_, now_), show();
    }
    bool resumes(const Device& was) const override { return !was.burnt; }

    // ---- What a computer hears from it
    char  speaks() const override { return 'S'; }
    bool  chosen() const override { return awake_ && in_ && !high(cs_); }
    bool  shifts() const override { return in_ && (chip_.wantsClocks() || loose_); }
    bool  numb() const override { return chip_.wantsClocks(); }  // (somebody has put it in, or it has got its supply, in the middle of a conversation)
    bool  replies() const override { return true; }
    bool  answersAt(int pin) const override { return pin == outs_[static_cast<size_t>(back_)].pin; }
    int   atInput() const override { return high(data_); }
    Offer offers() const override { return chip_.offers(); }
    int   swaps(int byte, double t) override {  // eight clocks that end here
        if (high(cs_)) return chip_.clocks(8), loose_ = false, show(), 0xff;
        listens(t);
        const int answer = chip_.next();
        chip_.takes(byte, t), count_ = 0, heard_ = true, show();
        return answer;
    }
    std::string puzzled() const override {
        if (!in_) return "No card is in its slot.";
        if (awake_ && chip_.early()) return "It has to get 74 clocks with CS high before anybody calls it; until then it does not answer.";
        return {};
    }
    double seen(Seen s) const override { return s == kClosed ? (in_ ? 1.0 : 0.0) : Kit::seen(s); }

    void look(CardLook& l) {
        if (!store_) fill();
        l.store = store_, l.in = in_, l.awake = awake_ && in_ && chip_.awake(), l.ready = awake_ && in_ && chip_.ready(), l.writes = awake_ && in_ && chip_.writes(now_), l.legible = good_;
        l.blocksRead = chip_.blocksRead, l.blocksWritten = chip_.blocksWritten, l.weak = weak_;
    }
    bool erase(const std::string& path) {
        if (!store_) fill();
        chip_.power(false, now_);
        const bool gone = good_ && eraseCard(*store_, path) == Outcome::Fine;
        return again(), gone;
    }

private:
    // The card as somebody has prepared it on his PC. What a program has written stays, unless it becomes another card.
    void fill() {
        bool       other = false;
        const auto taken = [&] { if (!std::exchange(other, true)) chip_.power(false, now_); };  // (out of its slot; a block that it was just writing has not got there)
        if (!store_ || madeSize_ != size_ || madeShape_ != shape_) {
            const std::uint32_t blocks = cardBlocks(size_);
            taken(), store_ = std::make_shared<Store>(blocks), madeSize_ = size_, madeShape_ = shape_, had_ = {};
            const Volume::Type type = shape_ == 1 && blocks > 4u << 20 ? Volume::Type::Fat32 : Volume::usual(blocks);
            good_ = shape_ < 2 && Volume::format(*store_, type, true, serial_) && type != Volume::Type::ExFat;
        }
        if (good_) {
            const Stamp when = Stamp::of(2026, 1, 1, 12);
            for (const auto& f : had_.all())
                if (!files_.find(f.first)) taken(), eraseCard(*store_, f.first);
            for (const auto& f : files_.all()) {
                const std::string* const before = had_.find(f.first);
                std::string              there;
                if ((before && *before == *f.second) || (readCard(*store_, f.first, there) && there == *f.second)) continue;  // (or a program has written just that)
                taken(), writeCard(*store_, f.first, *f.second, when);
            }
            had_ = files_;
        }
        if (other) again();
    }
    void again() {  // somebody has had it in his PC, and has put it in again
        chip_.insert(store_, size_ == 0 ? CardChip::Make::Old : size_ == 1 ? CardChip::Make::Plain : CardChip::Make::High, serial_);
        if (awake_ && in_) chip_.power(true, now_), show();
    }
    void wakes(double t, bool on) override {
        if (!store_) fill();
        now_ = t, loose_ = heard_ = false, count_ = 0;
        if (!on && !burnt && in_ && (chip_.writes(t) || chip_.reads(t))) weak_ = std::max(volts_, 1e-3);
        chip_.power(on && in_, t);
        for (const int h : holds_) put(h, on ? High : Open);
        show();
    }
    double draws() const override {
        const double own = board_ == kRegulated ? 5e-3 : board_ == kCareful ? 1.5e-4 : 0.0;  // of its regulator
        return own + (!in_ ? 0.0 : chip_.writes(now_) ? 0.09 : chip_.reads(now_) ? 0.045 : 2.5e-4);
    }
    double due() const override { return chip_.until() > now_ + 1e-9 ? chip_.until() : kNever; }  // (then it needs less again)
    void   lives(const View& v) override {
        now_ = v.t1;
        if (board_ != kBare) return;
        // 5 V at the contacts of a card that nothing stands before: at its supply, or at the others, and then they lift its supply as well.
        const double supply = v.v(Vcc, Gnd);
        double       most   = 0.0;
        for (const In& i : ins_) most = std::max(most, v.v(i.pin, Gnd));
        hurt_ = std::clamp(hurt_ + (v.t1 - v.t0) * (supply > 4.2 ? 20.0 : most > 4.2 ? 3.0 : -0.3), 0.0, 1.0);
        if (hurt_ < 1.0 || burnt) return;
        burn(most > supply + 0.1 ? "The card is destroyed: the signals have " + showValue(most, "V", 2) + ", and there is nothing on this board that makes less of them. The card takes 3.6 V at most, at each of its contacts."
                                 : "The card is destroyed: " + showValue(supply, "V", 2) + " on its supply. It takes 3.6 V at most.");
        awake_ = false, wakes(v.t1, false);
    }
    void more(Load& c) override {  // the diodes from its contacts to its supply
        if (board_ != kBare) return;
        for (const In& i : ins_) {
            double       g;
            const double amps = 0.05 * 0.05 * bend((c.v(i.pin, Vcc) - 0.6) / 0.05, g);
            c.current(i.pin, Vcc, amps), c.slope(i.up, 0.05 * g);
        }
    }

    // ---- Edge by edge
    void listens(double t) {  // its chip select may be down since before it had its supply
        if (chip_.selected() == high(cs_)) chip_.select(!high(cs_), t), count_ = 0;
    }
    void changed(int input, bool up, double t) override {
        if (!in_) return;
        if (input == cs_) {
            chip_.select(!up, t), count_ = 0, loose_ = up && heard_, heard_ = false;  // (it lets go of its output when the next clock comes)
            show();
        } else if (input == clock_ && high(cs_)) {
            if (up) chip_.clocks(1);
            if (std::exchange(loose_, false)) show();
        } else if (input == clock_) {
            listens(t), heard_ = true;
            if (!up) return show();
            word_ = (word_ << 1 | (high(data_) ? 1 : 0)) & 0xff;
            if (++count_ < 8) return;
            const int answer = chip_.next();
            chip_.takes(word_, t), count_ = 0;
            if (hub_) hub_->note(this, t, word_, nullptr, answer, 0xff);
        }
    }
    void show() {
        const bool drives = awake_ && in_ && (!high(cs_) || loose_), one = !drives || loose_ || (chip_.next() >> (7 - count_) & 1) != 0;
        put(back_, !awake_ || (board_ != kRegulated && !drives) ? Open : one ? High : Low);
    }

    const int        board_;
    int              cs_ = 0, data_ = 0, clock_ = 0, back_ = 0, count_ = 0, word_ = 0;
    std::vector<int> holds_;
    bool             in_ = true, good_ = true;
    bool             heard_ = false, loose_ = false;  // it has got a clock since CS went low; CS is high again, and no clock has come since
    double           now_ = 0.0, hurt_ = 0.0, weak_ = 0.0;
    CardChip         chip_;
    std::shared_ptr<Store> store_;
    Files            files_, had_;  // as they should be, and as they have been put on it
    int              size_ = 0, shape_ = 0, madeSize_ = -1, madeShape_ = -1;
    std::uint32_t    serial_ = 1;
};

}  // namespace

std::uint32_t cardBlocks(int size) {
    static const std::uint32_t kBlocks[] = {1984000, 3862528, 15523840, 31116288, 62333952, 124735488};
    return kBlocks[std::clamp(size, 0, 5)];
}
std::unique_ptr<Device> makeCard(const Part& p) { return std::make_unique<MemoryCard>(p); }
bool                    lookAtCard(const Device* d, CardLook& look) {
    const auto* m = dynamic_cast<const MemoryCard*>(d);
    return m && (const_cast<MemoryCard*>(m)->look(look), true);
}
bool eraseOnCard(Device* d, const std::string& path) {
    MemoryCard* const m = dynamic_cast<MemoryCard*>(d);
    return m && m->erase(path);
}

}  // namespace ckt
