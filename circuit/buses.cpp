// =============================================================================
//  circuit/buses.cpp  -  how a program talks to chips (see buses.hpp)
// =============================================================================
#include "buses.hpp"

#include "linux.hpp"

#include <algorithm>

namespace ckt {

namespace {

constexpr double kTrust = 1.0;    // s: so long the short cut stays open after a conversation over the wires
constexpr double kBlock = 0.02;   // s: so much of it at once, so that the rest of the circuit does not notice

}  // namespace

// Two or three wires, and who has been understood over them.
struct Bus {
    int          first = -1, second = -1;  // SDA and SCL, or the clock and the data
    bool         held  = false;            // there was no STOP yet: SCL is down, since 'low'
    double       low   = 0.0;
    std::weak_ptr<const Deed> by;          // who talks just now
    const Fiber*   whose = nullptr;
    const Machine* of    = nullptr;        // the program that has talked last (it may be gone: only to compare with)
    bool           mid   = false;          // a conversation has begun and has not come to its end
    int            pull  = -1;             // of I²C: the pull-ups that the computer has switched on for it (PinHost::Pull); -1: it is another kind of bus
    double         till  = 0.0;            // so far something is under way on it that nobody can take back (the short cut)
    struct Link {
        int                    address = 0, hub = 0;
        std::vector<Listener*> who;
        double                 hertz = 0.0, rise = 0.0, until = 0.0;  // rise: s that SCL needs to go up
        int                    shown = 0;        // what has been seen to get through: 1 a 0 that a chip has sent back, 2 a 1, 4 a 0 to the chip, 8 a 1 (16: somebody has looked)
        double                 quickest = 0.0;   // Hz: at this speed
    };
    std::vector<Link> links;
    Link              sound;                 // the wires as such: both go up and down as they should, and whoever is called answers
};
class Buses {
public:
    static Bus& of(Machine& m, int first, int second) {
        // A Raspberry Pi's programs share its buses, as they share the kernel's drivers: what one has learnt of the wires the
        // others know, and a conversation is over before another program's begins.
        if (!m.buses && m.system) {
            if (!m.system->boardBuses) m.system->boardBuses = std::make_shared<Buses>();
            m.buses = m.system->boardBuses;
        }
        if (!m.buses) m.buses = std::make_shared<Buses>();
        for (const auto& b : m.buses->all_)
            if (b->first == first && b->second == second) return *b;
        m.buses->all_.push_back(std::make_unique<Bus>());
        m.buses->all_.back()->first = first, m.buses->all_.back()->second = second;
        return *m.buses->all_.back();
    }
    static bool talks(const Machine& m) {
        if (!m.buses) return false;
        return std::any_of(m.buses->all_.begin(), m.buses->all_.end(), [&m](const std::unique_ptr<Bus>& b) { return b->of == &m && b->by.lock() && b->whose && !b->whose->done; });
    }
    // The program has ended, perhaps in the middle of a conversation: the computer's controller lets go of the wires then.
    static void quit(Machine& m, double at) {
        if (!m.buses) return;
        for (const auto& b : m.buses->all_) {
            if (b->of != &m || !b->mid) continue;
            const double when = std::max(at, b->till);
            if (b->pull >= 0)
                for (const int g : {b->first, b->second}) m.pins.drain(g, false, static_cast<PinHost::Pull>(b->pull), when);
            b->mid = b->held = false;
            b->by.reset();
        }
    }

private:
    std::vector<std::unique_ptr<Bus>> all_;
};

namespace {

// Nobody else may use the bus now: the others wait. False: it is not our turn yet.
bool take(Machine& m, Fiber& f, Bus& bus, const std::shared_ptr<const Deed>& us) {
    const std::shared_ptr<const Deed> by = bus.by.lock();
    if (by && by == us) return true;
    if (by && bus.of == &m) {  // another thread of this program has it
        for (const auto& g : m.fibers)
            if (g.get() == bus.whose) f.clock = std::max(f.clock, std::min(m.limit, g->clock + std::max(1e-6, 2.0 * m.pace.instruction)));
        return false;
    }
    // Another program of the same computer has it. They share the system's driver, which lets one conversation end before the
    // next one begins: this program steps aside until that one has gone on. (The system gives every program its turn, and a
    // conversation takes far longer than a turn: so a program that talks without a pause cannot keep the bus to itself. One that
    // was ended in the middle of a conversation has the bus no longer.)
    if (by && bus.of && !bus.of->over && bus.whose && !bus.whose->done) {
        f.clock = std::max(f.clock, m.limit);
        return false;
    }
    bus.by = us, bus.whose = &f, bus.of = &m, bus.mid = true;
    return true;
}

// ---- I²C ----------------------------------------------------------------------------------------------------------------------------
// The edges of one bit, P long: SDA changes an eighth after SCL has gone down, SCL is let go after a half, and when it has got up
// it stays there for another half. In the middle of that the computer looks at SDA. Above 100 kHz the lower part is the longer one,
// 3 to 2, as the specification wants it.
class Talking : public Deed, public std::enable_shared_from_this<Talking> {
public:
    Talking(Machine& m, const Wires& w, std::vector<Talk> t) : all(std::move(t)), bus_(Buses::of(m, w.sda, w.scl)), w_(w), P(1.0 / std::clamp(w.hertz, 1e3, 5e6)), low_(w.hertz > 1.5e5 ? 0.6 * P : 0.5 * P), high_(P - low_) {}
    std::vector<Talk> all;

    bool go(Machine& m, Fiber& f) override {
        for (;;) {
            Talk* t = at_ < all.size() ? &all[at_] : nullptr;
            switch (next_) {
                case Begin:
                    if (!t) return bus_.by.reset(), bus_.mid = false, true;
                    if (!take(m, f, bus_, shared_from_this())) return false;
                    bus_.pull = static_cast<int>(w_.pull);
                    if (!slow_) {
                        const int how = hand(m, f);
                        if (how < 0) return false;
                        if (how > 0) break;
                    }
                    f.clock = std::max(f.clock, bus_.low);
                    if (bus_.held) {
                        bit(m, f, true, Start);
                    } else {
                        sda(m, true, f.clock), scl(m, true, f.clock);
                        let_ = f.clock, next_ = Rises, then_ = w_.polite ? Free : Start;
                    }
                    break;
                case Rises: {  // SCL has been let go: when is it up?
                    const int is = comes(m, f, w_.scl, true, let_ + w_.patience);
                    if (is == 0) return false;
                    if (is < 0) {
                        t->end = Talk::Stuck, sda(m, true, f.clock), bus_.held = false;
                        finish(m, f, *t);
                        break;
                    }
                    if (bus_.held) waited_ += f.clock - let_, ++bits_;
                    rose_ = f.clock, next_ = then_;
                    break;
                }
                case Free: {
                    const int is = comes(m, f, w_.sda, true, kForever);
                    if (is == 0) return false;
                    rose_ = f.clock, next_ = Start;
                    break;
                }
                case Start:
                    // (A chip only takes it for a START if the wires have been up for a while: half a bit, also where they have only just got there.)
                    begun_ = bus_.held || rose_ > let_ ? rose_ + 0.5 * P : f.clock;
                    sda(m, false, begun_);
                    fall(m, begun_ + 0.5 * P);
                    bus_.held = true;
                    expected_.clear(), who_.clear(), proven_ = 0, waited_ = 0.0, bits_ = 0;
                    byte_ = t->address << 1 | (t->read ? 1 : 0), count_ = 7, place_ = -1;
                    bit(m, f, (byte_ >> 7 & 1) != 0, Out);
                    break;
                case Out:  // SCL is up with one of our bits
                    if (w_.minds && (byte_ >> count_ & 1)) {  // is SDA up too, or does somebody else hold it down?
                        f.clock = std::max(f.clock, rose_ + 0.5 * high_);
                        if (m.pins.seen() < f.clock) return false;
                        if (!m.pins.level(w_.sda, f.clock)) {
                            t->end = Talk::Lost, bus_.held = false;
                            scl(m, true, f.clock), sda(m, true, f.clock);
                            finish(m, f, *t);
                            break;
                        }
                    }
                    fall(m, rose_ + high_);
                    if (--count_ >= 0) bit(m, f, (byte_ >> count_ & 1) != 0, Out);
                    else bit(m, f, true, Look);
                    break;
                case Look: case InLook:
                    f.clock = std::max(f.clock, rose_ + 0.5 * high_);
                    next_   = next_ == Look ? Answer : In;
                    break;
                case Answer: {  // is it acknowledged?
                    if (m.pins.seen() < f.clock) return false;
                    const bool yes = !m.pins.level(w_.sda, f.clock);
                    fall(m, rose_ + high_);
                    agree(m, place_ < 0 ? 0x200 | byte_ : byte_);
                    if (!yes) {
                        t->end = place_ < 0 ? Talk::Nobody : Talk::Refused;
                        close(m, f, *t);
                        break;
                    }
                    if (place_ >= 0) ++t->taken;
                    ++place_;
                    if (t->read) {
                        if (t->in > 0) count_ = 7, byte_ = 0, bit(m, f, true, InLook);
                        else close(m, f, *t);
                        break;
                    }
                    if (place_ >= static_cast<int>(t->out.size())) {
                        close(m, f, *t);
                    } else if (static_cast<int>(t->out.size()) - place_ > 3 && proven_ > 1 && rest(m, f, *t)) {
                        break;  // (the remaining bytes of a long one)
                    } else {
                        byte_ = static_cast<unsigned char>(t->out[static_cast<size_t>(place_)]), count_ = 7;
                        bit(m, f, (byte_ >> 7 & 1) != 0, Out);
                    }
                    break;
                }
                case In: {
                    if (m.pins.seen() < f.clock) return false;
                    byte_ = byte_ << 1 | (m.pins.level(w_.sda, f.clock) ? 1 : 0);
                    fall(m, rose_ + high_);
                    if (--count_ >= 0) {
                        bit(m, f, true, InLook);
                        break;
                    }
                    agree(m, 0x100 | byte_);
                    t->got += static_cast<char>(byte_);
                    bit(m, f, static_cast<int>(t->got.size()) >= t->in, Said);  // (the last one is not acknowledged: the chip shall stop)
                    break;
                }
                case Said:
                    fall(m, rose_ + high_);
                    if (static_cast<int>(t->got.size()) < t->in) count_ = 7, byte_ = 0, bit(m, f, true, InLook);
                    else close(m, f, *t);
                    break;
                case Stop:
                    sda(m, true, rose_ + 0.5 * P);
                    f.clock = std::max(f.clock, rose_ + 0.5 * P + low_), bus_.held = false;
                    finish(m, f, *t);
                    break;
                case Handed:
                    if (m.pins.seen() < block_->ends) return false;
                    f.clock = std::max(f.clock, block_->ends);
                    received(m, f);
                    break;
            }
        }
    }

private:
    enum Phase { Begin, Rises, Free, Start, Out, Look, Answer, InLook, In, Said, Stop, Handed };

    void sda(Machine& m, bool up, double at) { if (m.pins.drain(w_.sda, !up, w_.pull, at)) m.acted(at); }
    void scl(Machine& m, bool up, double at) { if (m.pins.drain(w_.scl, !up, w_.pull, at)) m.acted(at); }
    void fall(Machine& m, double at) { scl(m, false, at), bus_.low = at; }
    // The next bit: 'next' follows when SCL is up.
    void bit(Machine& m, Fiber& f, bool up, Phase next) {
        sda(m, up, bus_.low + 0.125 * P);
        let_ = bus_.low + low_;
        scl(m, true, let_);
        f.clock = std::max(f.clock, let_), next_ = Rises, then_ = next;
    }
    // After the last byte: a STOP, or SCL stays down for a repeated START.
    void close(Machine& m, Fiber& f, const Talk& t) {
        if (t.stop || t.end != Talk::Fine) return bit(m, f, false, Stop);
        sda(m, true, bus_.low + 0.125 * P);
        f.clock = std::max(f.clock, bus_.low + 0.125 * P);
        finish(m, f, t);
    }
    void finish(Machine& m, Fiber& f, const Talk& t) {
        if (proven_ > 0 && t.end != Talk::Stuck && t.end != Talk::Lost) trust(m, f.clock);
        else if (t.end == Talk::Nobody && m.pins.hub() && !wanted(m, t)) good(m, bus_.sound, f.clock);  // (just as it should be)
        m.pins.spoke({begun_, 'I', w_.sda, t.address, t.read, std::min(3, static_cast<int>(t.end)), t.read ? t.got : t.out});
        f.clock += t.rest;
        next_ = Begin, slow_ = false, ++at_;
    }

    // ---- Has the other side understood the same?
    void agree(Machine& m, int note) {
        const Hub* h = m.pins.hub();
        if (!h) return;
        expected_.push_back(note);
        if (note & 0x200) {
            for (auto n = h->notes.rbegin(); n != h->notes.rend() && n->at >= begun_; ++n)
                if (n->byte == note && hangs(m, n->who) && std::find(who_.begin(), who_.end(), n->who) == who_.end()) who_.push_back(n->who);
        }
        const auto differs = [&](const Listener* l) {
            size_t k = expected_.size();
            for (auto n = h->notes.rbegin(); n != h->notes.rend() && n->at >= begun_; ++n)
                if (n->who == l && (k == 0 || expected_[--k] != n->byte)) return true;
            return k != 0;
        };
        who_.erase(std::remove_if(who_.begin(), who_.end(), differs), who_.end());
        proven_ = who_.empty() ? 0 : proven_ + 1;
    }
    bool hangs(Machine& m, Listener* who) const {  // on both wires
        for (int g : {w_.sda, w_.scl})
            if (const auto& there = m.pins.at(g); std::find(there.begin(), there.end(), who) == there.end()) return false;
        return true;
    }
    bool wanted(Machine& m, const Talk& t) const {
        for (Listener* l : m.pins.at(w_.sda))
            if (l->answers(t.address, t.read) && hangs(m, l)) return true;
        return false;
    }
    void trust(Machine& m, double now) {
        Bus::Link* l = known(all[at_].address);
        if (!l) bus_.links.emplace_back(), l = &bus_.links.back();
        l->address = all[at_].address;
        good(m, *l, now), l->who = who_;
        good(m, bus_.sound, now);
    }
    void good(Machine& m, Bus::Link& l, double now) const {
        l.hub = m.pins.hub()->id, l.hertz = w_.hertz, l.until = now + kTrust;
        l.rise = bits_ > 0 ? std::clamp(waited_ / bits_, 0.0, 3.0 * P) : 0.0;
    }
    Bus::Link* known(int address) {
        for (Bus::Link& l : bus_.links)
            if (l.address == address) return &l;
        return nullptr;
    }

    // ---- The short cut
    struct Block {
        double            ends = 0.0;
        bool              failed = false, done = false;
        size_t            first = 0, count = 0;  // which conversations
        int               from  = -1;            // or the bytes of the present one from here on
        int               hub   = 0;
        std::vector<Talk> talks;
        std::vector<std::vector<Listener*>> who;
        std::vector<double> times;               // when each of them begins
        double            each = 0.0;            // s for a byte
    };
    const Bus::Link* way(Machine& m, const Talk& t) {
        const Bus::Link* l = known(t.address);
        return !l && !wanted(m, t) ? &bus_.sound : l;  // (that nobody answers is known then)
    }
    bool open(Machine& m, const Bus::Link* l, const Talk& t, double now, size_t before = 0) const {
        const Hub* h = m.pins.hub();
        // (To read much edge by edge again takes long: then it may be older.)
        if (!l || !h || l->hub != h->id || l->hertz < 0.99 * w_.hertz || now > l->until + (t.in > 32 ? 9.0 * kTrust : 0.0)) return false;
        return std::all_of(l->who.begin(), l->who.end(), [&](const Listener* x) { return h->here(x) && x->ready() && x->atOnce(before + t.out.size()); });
    }
    // The next conversations in one go: 1 they are under way, 0 they cannot be, -1 look at the wires first.
    int hand(Machine& m, Fiber& f) {
        if (!m.pins.quick(w_.sda, P) || !m.pins.quick(w_.scl, P)) return 0;
        const double begins = std::max(f.clock, bus_.low);
        if (!open(m, way(m, all[at_]), all[at_], begins)) return 0;
        if (!bus_.held) {
            if (m.pins.seen() < f.clock) return -1;
            if (!m.pins.level(w_.sda, f.clock) || !m.pins.level(w_.scl, f.clock)) return 0;
        }
        auto   b   = std::make_shared<Block>();
        double end = begins;
        size_t sent = 0;
        b->first = at_, b->hub = m.pins.hub()->id;
        for (size_t k = at_; k < all.size(); ++k) {
            const Talk&      t = all[k];
            const Bus::Link* l = way(m, t);
            if (!open(m, l, t, end, sent)) break;
            sent += t.out.size();
            // (Before a repeated START the two wires have to get up again.)
            const double bit = P + l->rise, bytes = l->who.empty() ? 1.0 : 1.0 + (t.read ? t.in : static_cast<double>(t.out.size()));
            const double up = (k > at_ ? !all[k - 1].stop : bus_.held) ? low_ + l->rise + 0.5 * P : 0.0;
            const double takes = up + 0.5 * P + 9.0 * bytes * bit + (t.stop ? 2.0 * low_ + 0.5 * P + l->rise : 0.0);
            if (k > at_ && end + takes - begins > kBlock && all[k - 1].stop) break;
            b->talks.push_back(t), b->who.push_back(l->who), b->times.push_back(end + up);
            b->each = 9.0 * bit;
            end += takes + t.rest;
        }
        // (A rest at its end is no part of it.)
        b->count = b->talks.size();
        b->ends  = end - b->talks.back().rest;
        if (!bus_.held) fall(m, begins);
        send(m, f, b);
        return 1;
    }
    // The bytes that remain of the present one, while SCL is down.
    bool rest(Machine& m, Fiber& f, const Talk& t) {
        if (!m.pins.quick(w_.sda, P) || !m.pins.quick(w_.scl, P)) return false;
        trust(m, f.clock);
        const Bus::Link* l = known(t.address);
        if (!open(m, l, t, f.clock)) return false;
        auto b   = std::make_shared<Block>();
        b->first = at_, b->count = 0, b->from = place_, b->hub = m.pins.hub()->id;
        b->talks = {t}, b->who = {l->who}, b->times = {bus_.low}, b->each = 9.0 * (P + l->rise);
        b->ends  = bus_.low + b->each * static_cast<double>(static_cast<int>(t.out.size()) - place_);
        sda(m, true, bus_.low + 0.125 * P);
        send(m, f, b);
        return true;
    }
    void send(Machine& m, Fiber& f, const std::shared_ptr<Block>& b) {
        block_        = b;
        bus_.till     = b->ends;
        PinHost& pins = m.pins;
        const double now = std::max(f.clock, bus_.low);
        pins.hurries(w_.sda, 9.0 * P, P, now, b->ends), pins.hurries(w_.scl, 9.0 * P, P, now, b->ends);
        pins.later(b->ends, now, [b, &pins] {
            Hub* h    = pins.hub();
            b->done   = true;
            b->failed = !h || h->id != b->hub;
            if (b->failed) return;
            for (size_t k = 0; k < b->talks.size(); ++k) {
                Talk&       t  = b->talks[k];
                const auto& us = b->who[k];
                double      at = b->times[k];
                if (b->from < 0) {
                    at += b->each;
                    bool any = false;
                    for (Listener* l : us) any = l->called(t.address, t.read, at) || any;
                    if (!any) {
                        t.end = Talk::Nobody;
                        continue;
                    }
                }
                for (size_t i = b->from < 0 ? 0 : static_cast<size_t>(b->from); !t.read && i < t.out.size() && t.end == Talk::Fine; ++i) {
                    at += b->each;
                    bool any = false;
                    for (Listener* l : us) any = l->takes(static_cast<unsigned char>(t.out[i]), at) || any;
                    if (any) ++t.taken;
                    else t.end = Talk::Refused;
                }
                for (int i = 0; t.read && i < t.in; ++i) {
                    int x = 0xff;
                    for (Listener* l : us) x &= l->gives(at);
                    at += b->each, t.got += static_cast<char>(x);
                }
                if (b->from >= 0) continue;
                for (Listener* l : us) {
                    if (t.stop || t.end != Talk::Fine) l->ends(at);
                    l->over();
                }
            }
        });
        m.acted(now);
        f.clock = std::max(f.clock, b->ends), next_ = Handed;
    }
    void received(Machine& m, Fiber& f) {
        const std::shared_ptr<Block> b = std::move(block_);
        block_.reset();
        bus_.low = b->ends;
        if (b->from >= 0) {
            Talk& t = all[at_];
            if (b->failed || !b->done) {  // the circuit has become another one meanwhile: go on over the wires
                byte_ = static_cast<unsigned char>(t.out[static_cast<size_t>(place_)]), count_ = 7;
                fall(m, f.clock);
                return bit(m, f, (byte_ >> 7 & 1) != 0, Out);
            }
            t = b->talks.front();
            fall(m, f.clock);
            return close(m, f, t);
        }
        if (b->failed || !b->done) {
            slow_ = true, next_ = Begin, bus_.held = false;
            sda(m, true, f.clock), scl(m, true, f.clock);
            f.clock += P;  // (a chip only takes it for a START if both have been up for a while)
            return;
        }
        for (size_t k = 0; k < b->count; ++k) {
            all[b->first + k] = b->talks[k];
            const Talk& t     = b->talks[k];
            m.pins.spoke({b->times[k], 'I', w_.sda, t.address, t.read, static_cast<int>(t.end), t.read ? t.got : t.out});
        }
        const Talk& last = b->talks.back();
        bus_.held = !last.stop && last.end == Talk::Fine;
        if (!bus_.held) scl(m, true, f.clock);
        f.clock += last.rest;
        at_ += b->count, next_ = Begin;
    }

    Bus&                   bus_;
    Wires                  w_;
    double                 P, low_, high_;
    Phase                  next_ = Begin, then_ = Begin;
    size_t                 at_   = 0;                 // which conversation
    int                    place_ = -1, count_ = 0, byte_ = 0;  // which byte (-1: the address), which bit of it
    double                 let_ = 0.0, rose_ = 0.0, begun_ = 0.0, waited_ = 0.0;
    int                    bits_ = 0, proven_ = 0;
    bool                   slow_ = false;
    std::vector<int>       expected_;
    std::vector<Listener*> who_;
    std::shared_ptr<Block> block_;
};

// ---- What goes out byte by byte to whoever listens ---------------------------------------------------------------------------------------
// SPI, and the pulses for a string of lights. The first byte goes over the wires edge by edge. If everybody who is meant has
// understood it, the others are handed over in one go, as with I²C.
class Sending : public Deed, public std::enable_shared_from_this<Sending> {
public:
    Sending(Machine& m, std::string bytes, int first, int second, double each, double most) : out(std::move(bytes)), bus_(Buses::of(m, first, second)), each_(each), most_(most), full_(most) {}
    std::string out;

    bool go(Machine& m, Fiber& f) override {
        for (;;) {
            if (!began_) {
                if (!take(m, f, bus_, shared_from_this())) return false;
                began_ = true, begins(m, f), since_ = begun_ = f.clock;
            }
            if (block_) {
                if (m.pins.seen() < block_->ends) return false;
                f.clock = std::max(f.clock, block_->ends);
                if (block_->done && !block_->failed) at_ += block_->bytes.size(), comes(block_->back), most_ = std::min(full_, 2.0 * most_);
                else returns(block_->bytes.size()), most_ *= 0.25;  // (the circuit has become another one meanwhile: once more, and at first over the wires)
                block_.reset(), mark_ = at_, since_ = f.clock;
            }
            bool over = at_ >= out.size();
            if (over) {
                const int what = more(m, f);
                if (what < 0) return false;
                over = what == 0;
            }
            if (part_ == 0 && (at_ > mark_ || !over) && quick(m)) {
                if (m.pins.seen() < f.clock) return false;
                std::vector<Listener*> who;
                const int              shown = meant(m, who) ? proven(m, who, f.clock) : -1;
                if (shown < 0 && at_ >= mark_ + 3) slow_ = true;
                if (shown > 0 && !over && std::all_of(who.begin(), who.end(), [&](const Listener* l) { return l->ready() && l->atOnce(out.size() - at_); }))
                    if (const size_t n = safe(m, f, who, shown)) {
                        hand(m, f, who, n);
                        continue;
                    }
            }
            if (over) {
                if (!ends(m, f)) return false;
                bus_.by.reset(), bus_.mid = false;
                return true;
            }
            if (!byte(m, f)) return false;
        }
    }

protected:
    using Give = int (*)(Listener& l, int byte, double t);
    virtual void begins(Machine& m, Fiber& f) = 0;
    virtual bool byte(Machine& m, Fiber& f) = 0;     // the next one over the wires: ++at_ when it is through; false: once more later
    virtual bool ends(Machine& m, Fiber& f) = 0;
    virtual int  more(Machine& m, Fiber& f) { return (void)m, (void)f, 0; }  // adds what else is to go out: 1 it has, 0 that was all, -1 that cannot be said yet
    virtual bool meant(Machine& m, std::vector<Listener*>& who) const = 0;  // who has to understand it; false: that is not clear
    virtual bool deaf(const Machine& m, const Listener* l) const { return (void)m, (void)l, false; }  // nothing of it gets to this one: it hears what stands at its input
    virtual bool reaches(const Machine& m, const Listener* l) const { return (void)m, l->replies(); }  // the computer has its answers
    static int   own(const Listener& l) { return l.atInput() > 0 ? 0xff : 0; }
    static int   levels(int byte, int of = 0xff) { return ((~byte & of) != 0 ? 1 : 0) | ((byte & of) != 0 ? 2 : 0); }  // a 0 is among these bits, and a 1
    // So many of the next bytes that 'one' puts out are known beforehand, and consist of these levels. What goes in meanwhile may matter.
    static size_t certain(const Listener& one, int among, double from, double each, size_t most, const std::function<int(size_t)>& in) {
        const Offer o = one.offers();
        size_t      n = 0;
        while (n < std::min(most, o.bytes.size()) && (levels(static_cast<unsigned char>(o.bytes[n])) & ~among) == 0) {
            if (n > 0 && (from + each * static_cast<double>(n) >= o.until || (!o.blind && in(n - 1) != 0xff))) break;
            ++n;
        }
        return n;
    }
    virtual Give gives() const = 0;
    virtual bool known(const Machine& m) const { return (void)m, true; }    // what comes back meanwhile is known, too
    virtual int  third() const { return -1; }        // the pin where it comes back
    virtual double lead() const { return 0.0; }      // s before the first of them begins
    virtual void besides(Machine& m, std::vector<Listener*>& who) const { (void)m, (void)who; }  // who takes it in without being meant
    virtual int  heard(size_t k) const { return static_cast<unsigned char>(out[k]); }  // what they should take byte k for
    virtual int  way() const { return 0; }           // another way to send: what has been proven does not hold for it
    virtual void skips(Machine& m, Fiber& f, size_t bytes) { (void)m, (void)f, (void)bytes; }  // so many are handed over
    virtual void returns(size_t bytes) { (void)bytes; }                    // nobody has taken them
    virtual void comes(const std::string& back) { (void)back; }             // what a chip that replies has said to them
    virtual bool same(size_t k, int back, int driven) const { return (void)k, (void)back, (void)driven, true; }  // for byte k this has come over the wires
    static void put(Machine& m, int gpio, bool high, double at) {
        if (gpio >= 0 && m.pins.output(gpio, high, at)) m.acted(at);
    }
    bool quick(const Machine& m) const { return !slow_ && m.pins.quick(bus_.first, each_) && m.pins.quick(bus_.second, each_) && known(m); }

    size_t at_ = 0;                // the next byte
    int    part_ = 0;              // how far that one has got
    bool   slow_ = false;
    double begun_ = 0.0;
    Bus&   bus_;
    double each_;                  // s for a byte

private:
    struct Block {
        double                 begins = 0.0, ends = 0.0, each = 0.0;
        bool                   failed = false, done = false;
        int                    hub = 0;
        std::string            bytes;  // (as the others take them)
        std::string            back;
        std::vector<Listener*> who, besides;
        std::vector<char>      deaf, reaches;  // by who
    };
    // What has been seen to get through to everybody who is meant and back again (Bus::Link::shown); 0: nothing lately. What has
    // gone over the wires since the last block is looked at first: -1 if anybody has understood anything else.
    int proven(Machine& m, const std::vector<Listener*>& who, double now) {
        const Hub* h = m.pins.hub();
        if (!h) return -1;
        if (who.empty()) return mark_ = at_, since_ = now, 31;
        Bus::Link* l = nullptr;
        for (Bus::Link& x : bus_.links)
            if (x.who == who && x.address == way()) l = &x;
        if (at_ <= mark_) return l && l->hub == h->id && l->hertz > 0.99 / each_ && now <= l->until ? l->shown : 0;
        const bool goesOn = l && l->hub == h->id && l->quickest > 0.99 / each_;
        int        shown  = goesOn ? l->shown : 16;
        for (const Listener* one : who) {
            const bool still = deaf(m, one), back = reaches(m, one);
            size_t     k     = at_;
            if (one->numb()) {  // (its own count of the clocks may have begun in the middle of a byte)
                for (; back && k > mark_; --k)
                    if (!same(k - 1, 0xff, 0xff)) return -1;
                shown |= back ? 2 : 0;
                continue;
            }
            for (auto n = h->notes.rbegin(); n != h->notes.rend() && n->at >= since_; ++n) {
                if (n->who != one) continue;
                if (k == mark_) return -1;
                --k;
                if ((still ? own(*one) : heard(k)) != n->byte || (back && !same(k, n->back, n->driven))) return -1;
                shown |= (still ? 0 : levels(n->byte) << 2) | (back ? levels(n->back, n->driven) : 0);
            }
            if (k != mark_) return -1;
        }
        if (!l) {
            if (bus_.links.size() > 15) bus_.links.erase(bus_.links.begin());
            bus_.links.emplace_back(), l = &bus_.links.back(), l->who = who, l->address = way();
        }
        if (!goesOn) l->quickest = 1.0 / each_;
        l->hub = h->id, l->shown = shown, l->hertz = 1.0 / each_, l->until = now + kTrust;
        mark_ = at_, since_ = now;
        return shown;
    }
    // So many of the next bytes can be handed over in one go. Only levels that have been seen to get through: a wire that leads nowhere
    // looks like one over which only ones come.
    size_t safe(Machine& m, const Fiber& f, const std::vector<Listener*>& who, int shown) const {
        const size_t    most  = std::min(out.size() - at_, std::max<size_t>(1, static_cast<size_t>(most_ / each_)));
        size_t          n     = who.empty() ? most : 0;
        const Listener* one   = nullptr;  // who answers
        bool            hears = false;
        for (const Listener* l : who) {
            hears = hears || !(deaf(m, l) || l->numb());
            if (reaches(m, l) && std::exchange(one, l)) return 0;  // (two at once)
        }
        if (!who.empty())
            while (n < most && (!hears || (levels(heard(at_ + n)) & ~(shown >> 2)) == 0)) ++n;
        if (!one || (shown & 3) == 3) return n;
        const bool still = deaf(m, one);
        return certain(*one, shown & 3, f.clock + lead(), each_, n, [&](size_t k) { return still ? own(*one) : heard(at_ + k); });
    }
    void hand(Machine& m, Fiber& f, const std::vector<Listener*>& who, size_t n) {
        const auto b = std::make_shared<Block>();
        for (size_t k = at_; k < at_ + n; ++k) b->bytes += static_cast<char>(heard(k));
        for (const Listener* l : who) b->deaf.push_back(deaf(m, l)), b->reaches.push_back(reaches(m, l));
        b->who = who, besides(m, b->besides), b->begins = f.clock + lead(), b->each = each_, b->ends = b->begins + each_ * static_cast<double>(n), b->hub = m.pins.hub()->id;
        skips(m, f, n);
        const Give give = gives();
        PinHost&   pins = m.pins;
        for (int gpio : {bus_.first, bus_.second, third()}) pins.hurries(gpio, each_, each_, f.clock, b->ends);
        pins.later(b->ends, f.clock, [b, give, &pins] {
            const Hub* h = pins.hub();
            b->done      = true;
            b->failed    = !h || h->id != b->hub;
            for (const auto* all : {&b->who, &b->besides})
                for (Listener* l : *all) b->failed = b->failed || !h->here(l);
            for (Listener* l : b->who)
                if (!b->failed) l->told = b->ends;
            for (size_t k = 0; k < b->bytes.size() && !b->failed; ++k) {
                const int    byte = static_cast<unsigned char>(b->bytes[k]);
                const double at   = b->begins + b->each * static_cast<double>(k + 1);
                for (size_t q = 0; q < b->who.size(); ++q) {
                    const int back = give(*b->who[q], b->deaf[q] ? own(*b->who[q]) : byte, at);
                    if (b->reaches[q]) b->back += static_cast<char>(back);
                }
                for (Listener* l : b->besides) give(*l, byte, at);
            }
        });
        m.acted(f.clock);
        f.clock = b->ends, block_ = b;
    }

    double                 most_;                 // s for a block,
    const double           full_;                 // as long as nobody changes the circuit
    size_t                 mark_ = 0;             // from here on it has gone over the wires, since
    double                 since_ = 0.0;
    bool                   began_ = false;
    std::shared_ptr<Block> block_;
};

// ---- SPI ------------------------------------------------------------------------------------------------------------------------------
class Swapping : public Sending {
public:
    Swapping(Machine& m, const Four& w, std::string o) : Sending(m, std::move(o), w.clock, w.out, 8.0 / std::clamp(w.hertz, 100.0, 1e8) + w.gap, kBlock), w_(w), h_(0.5 / std::clamp(w.hertz, 100.0, 1e8)) {}
    std::string got;

protected:
    virtual void tells(Machine& m) const { spoken(m, out, got); }
    void         spoken(Machine& m, const std::string& there, const std::string& back) const {
        m.pins.spoke({begun_, 'S', w_.clock, w_.chip, false, 0, there});
        if (w_.in >= 0 && m.pins.wired(w_.in)) m.pins.spoke({begun_, 'S', w_.clock, w_.chip, true, 0, back});
    }
    bool meant(Machine& m, std::vector<Listener*>& who) const override {
        const auto& there = m.pins.at(w_.out);
        for (Listener* l : m.pins.at(w_.clock)) {
            if (!l->chosen()) continue;
            if (l->atInput() < 0 && std::find(there.begin(), there.end(), l) == there.end()) return false;
            who.push_back(l);
        }
        return true;
    }
    bool stands(const Machine& m, double t) const { return w_.in >= 0 && m.pins.level(w_.in, t); }  // what the computer reads while nobody puts anything out
    bool deaf(const Machine& m, const Listener* l) const override {
        const auto& there = m.pins.at(w_.out);
        return std::find(there.begin(), there.end(), l) == there.end();
    }
    bool reaches(const Machine& m, const Listener* l) const override {
        if (w_.in < 0 || !l->replies()) return false;
        const auto& from = m.pins.from(w_.in);
        return std::find(from.begin(), from.end(), l) != from.end();
    }
    double lead() const override { return (w_.mode & 1) == 0 && !shown_ ? h_ : 0.0; }  // (its first bit stands before the clock moves)
    void   returns(size_t bytes) override { got.resize(got.size() - std::min(bytes, got.size())); }

private:
    void begins(Machine& m, Fiber& f) override {
        put(m, w_.clock, w_.mode >= 2, f.clock), put(m, w_.chip, false, f.clock);
        f.clock += h_;
    }
    bool byte(Machine& m, Fiber& f) override {
        const bool idle = w_.mode >= 2, late = (w_.mode & 1) != 0, first = part_ % 2 == 0;
        const int  n = part_ / 2;
        if (part_ == 0 && !late && !shown_) {  // the first bit stands before the clock moves
            put(m, w_.out, of(at_, 0), f.clock);
            f.clock += h_, shown_ = true;
            return false;
        }
        if (first != late) {  // both sides read
            if (w_.in >= 0 && m.pins.seen() < f.clock) return false;
            const int b = w_.in >= 0 && m.pins.level(w_.in, f.clock) ? 1 : 0;
            if (n == 0) byte_ = 0;
            byte_ |= b << (w_.lowest ? n : 7 - n);
            if (n == 7) got += static_cast<char>(byte_);
        }
        put(m, w_.clock, first != idle, f.clock);
        if (late && first) put(m, w_.out, of(at_, n), f.clock);
        if (!late && !first && n < 7) put(m, w_.out, of(at_, n + 1), f.clock);
        if (!late && !first && n == 7) {
            shown_ = at_ + 1 < out.size();
            if (shown_) put(m, w_.out, of(at_ + 1, 0), f.clock);
        }
        f.clock += h_;
        if (++part_ == 16) part_ = 0, ++at_, f.clock += w_.gap;
        return false;
    }
    bool ends(Machine& m, Fiber& f) override {
        if (w_.chip >= 0) f.clock += h_, put(m, w_.chip, true, f.clock), f.clock += h_;
        return tells(m), true;
    }
    void besides(Machine& m, std::vector<Listener*>& who) const override {
        const auto& there = m.pins.at(w_.out);
        for (Listener* l : m.pins.at(w_.clock))
            if (l->shifts() && !l->chosen() && std::find(there.begin(), there.end(), l) != there.end()) who.push_back(l);
    }
    Give gives() const override { return [](Listener& l, int byte, double t) { return l.swaps(byte, t); }; }
    bool known(const Machine& m) const override { return w_.in < 0 || m.pins.quick(w_.in, each_); }
    int  third() const override { return w_.in; }
    int turned(char c) const {  // the first bit is the highest one for a chip
        const int b = static_cast<unsigned char>(c);
        int       r = 0;
        for (int i = 0; i < 8; ++i) r |= (b >> i & 1) << (7 - i);
        return w_.lowest ? r : b;
    }
    int  heard(size_t k) const override { return turned(out[k]); }
    bool same(size_t k, int back, int driven) const override { return w_.in < 0 || (k < got.size() && ((turned(got[k]) ^ back) & driven) == 0); }
    void comes(const std::string& back) override {
        if (w_.in < 0 || back.size() > got.size()) return;
        for (size_t k = 0; k < back.size(); ++k) got[got.size() - back.size() + k] = static_cast<char>(turned(back[k]));
    }
    int  way() const override { return w_.mode + (w_.lowest ? 4 : 0); }
    void skips(Machine& m, Fiber& f, size_t bytes) override {
        const bool high = stands(m, f.clock);  // (if nobody answers)
        got.append(bytes, high ? '\xff' : '\0'), shown_ = false;
    }
    bool of(size_t k, int bit) const { return ((static_cast<unsigned char>(out[k]) >> (w_.lowest ? bit : 7 - bit)) & 1) != 0; }

    Four   w_;
    double h_;
    int    byte_ = 0;
    bool   shown_ = false;
};

// ---- SPI with questions to which the answer takes a while: it asks until it comes --------------------------------------------------
class Rowing : public Swapping {
public:
    Rowing(Machine& m, const Four& w, std::vector<Stretch> s) : Swapping(m, w, {}), all(std::move(s)) {}
    std::vector<Stretch> all;

private:
    int more(Machine& m, Fiber& f) override {
        while (which_ < all.size()) {
            Stretch& s = all[which_];
            if (given_ == 0) f.clock += std::exchange(s.rest, 0.0);
            size_t n = s.out.size();
            if (s.waits >= 0) {
                if (given_ > 0) {
                    const int last = static_cast<unsigned char>(got.back());
                    if (last != s.waits) s.got = got.back(), s.over = s.wants < 0 || s.wants == last;
                    if (last != s.waits ? !s.over : given_ >= s.most) return 0;
                }
                if (s.over) {
                    ++which_, given_ = 0;
                    continue;
                }
                // Edge by edge that could take for ever. After 5 ms it asks less and less often: each time a fiftieth of the time so far
                // goes by without a question.
                if (const size_t idle = quick(m) || each_ * static_cast<double>(given_) < 5e-3 ? 0 : std::min(given_ / 50, s.most - given_ - 1)) f.clock += each_ * static_cast<double>(idle), given_ += idle;
                n = sure(m, f, s.waits);
                if (n == 0) return -1;
                n = std::min({n, s.most - given_, static_cast<size_t>(1.0 + kBlock / each_)});  // (somebody may get his supply, or lose it)
                out.append(n, '\xff');
            } else {
                if (given_ > 0 || n == 0) {
                    s.got = got.substr(got.size() - n), s.over = true, ++which_, given_ = 0;
                    continue;
                }
                out += s.out;
            }
            return given_ += n, 1;
        }
        return 0;
    }
    // So many bytes can be asked for in one go without asking for too many: one more than those of which the chip knows that they
    // will say nothing new. 0: that cannot be told yet.
    size_t sure(Machine& m, const Fiber& f, int nothing) const {
        if (!quick(m)) return 1;
        if (m.pins.seen() < f.clock) return 0;
        std::vector<Listener*> who;
        if (!meant(m, who)) return 1;
        const Listener* one = nullptr;
        for (const Listener* l : who)
            if (reaches(m, l) && std::exchange(one, l)) return 1;
        if (!one) return (stands(m, f.clock) ? 0xff : 0) == nothing ? static_cast<size_t>(1e9) : 1;  // (nobody is there, and nobody will say anything)
        if (!one->ready()) return 1;
        const int goesIn = deaf(m, one) ? own(*one) : 0xff;
        return certain(*one, nothing ? 2 : 1, f.clock + lead(), each_, static_cast<size_t>(1e9), [&](size_t) { return goesIn; }) + 1;
    }
    void returns(size_t bytes) override {  // (whoever was asked has gone: that counts as nothing)
        Swapping::returns(bytes);
        if (which_ >= all.size() || all[which_].waits < 0) return;
        given_ -= out.size() - at_ - bytes;
        out.resize(at_), out += '\xff', got += static_cast<char>(all[which_].waits), ++at_;
    }
    void tells(Machine& m) const override {  // (without all the times that nothing came)
        std::string there, back;
        for (size_t k = 0; k < all.size() && k <= which_; ++k) there += all[k].out, back += all[k].got;
        spoken(m, there, back);
    }
    size_t which_ = 0, given_ = 0;  // which of them, and how many bytes it has had
};

// ---- A string of lights ---------------------------------------------------------------------------------------------------------------------
class Shining : public Sending {
public:
    Shining(Machine& m, const Pulses& w, std::string o) : Sending(m, std::move(o), w.gpio, w.gpio, 4.0 * (w.high[0] + w.low[0] + w.high[1] + w.low[1]), 1e-4), w_(w) {}  // (a pause of 0.3 ms would end the picture)

private:
    void begins(Machine& m, Fiber& f) override { put(m, w_.gpio, false, f.clock); }
    bool byte(Machine& m, Fiber& f) override {
        // The pulses are known beforehand. If nothing can be handed over: all of them.
        std::vector<double> edges;
        double              at = f.clock;
        const size_t        to = slow_ || !m.pins.quick(w_.gpio, each_) ? out.size() : at_ + 1;
        for (; at_ < to; ++at_)
            for (int i = 7; i >= 0; --i) {
                const int b = static_cast<unsigned char>(out[at_]) >> i & 1;
                edges.push_back(at), at += w_.high[b], edges.push_back(at), at += w_.low[b];
            }
        if (m.pins.wave(w_.gpio, false, edges, f.clock)) m.acted(f.clock);
        f.clock = at;
        return true;
    }
    bool ends(Machine& m, Fiber& f) override {
        if (until_ < 0.0) until_ = f.clock, f.clock = std::min(f.clock, std::max(m.limit, begun_)), m.pins.spoke({begun_, 'L', w_.gpio, 0, false, 0, out});
        return waits(m, f, until_);
    }
    bool meant(Machine& m, std::vector<Listener*>& who) const override { return who = m.pins.at(w_.gpio), true; }
    Give gives() const override { return [](Listener& l, int byte, double t) { return l.hears(byte, t), 0; }; }
    int  way() const override { return static_cast<int>(w_.high[1] * 1e9); }

    Pulses w_;
    double until_ = -1.0;
};

// ---- One wire that everybody pulls down ----------------------------------------------------------------------------------------------------
class Slotting : public Deed {
public:
    Slotting(int gpio, PinHost::Pull pull, std::vector<Dip> all) : gpio_(gpio), pull_(pull), all_(std::move(all)) {}
    std::string got;
    bool go(Machine& m, Fiber& f) override {
        for (; at_ < all_.size(); part_ = 0, ++at_) {
            const Dip&  s = all_[at_];
            if (part_ == 0) begun_ = f.clock, down(m, true, f.clock), part_ = 1;
            if (part_ == 1) {
                if (!waits(m, f, begun_ + s.low)) return false;
                down(m, false, f.clock), part_ = 2;
            }
            if (part_ == 2 && s.look >= 0.0) {
                if (!waits(m, f, begun_ + s.low + s.look) || m.pins.seen() < f.clock) return false;
                got += m.pins.level(gpio_, f.clock) ? '\1' : '\0';
            }
            part_ = 3;
            if (!waits(m, f, begun_ + s.low + std::max(0.0, s.look) + s.rest)) return false;
        }
        return true;
    }

private:
    void down(Machine& m, bool low, double at) { if (m.pins.drain(gpio_, low, pull_, at)) m.acted(at); }
    int               gpio_;
    PinHost::Pull     pull_;
    std::vector<Dip> all_;
    size_t            at_ = 0;
    int               part_ = 0;
    double            begun_ = 0.0;
};
class Dipping : public Deed {
public:
    Dipping(int gpio, PinHost::Pull pull, double low, size_t count, double patience) : gpio_(gpio), pull_(pull), low_(low), patience_(patience), count_(count) {}
    std::vector<double> times;
    bool go(Machine& m, Fiber& f) override {
        if (part_ == 0) since_ = f.clock, down(m, true, f.clock), part_ = 1;
        if (part_ == 1) {
            if (!waits(m, f, since_ + low_)) return false;
            since_ = f.clock, down(m, false, f.clock), part_ = 2;
        }
        while (part_ < 4 && times.size() < count_) {  // 2: it has to get up first
            const int is = comes(m, f, gpio_, part_ == 2 || times.size() % 2 != 0, since_ + patience_);
            if (is == 0) return false;
            if (is < 0) part_ = 4;
            else if (part_ == 2) part_ = 3;
            else times.push_back(f.clock - since_), since_ = f.clock;
        }
        return true;
    }

private:
    void down(Machine& m, bool low, double at) { if (m.pins.drain(gpio_, low, pull_, at)) m.acted(at); }
    int           gpio_;
    PinHost::Pull pull_;
    double        low_, patience_, since_ = 0.0;
    size_t        count_;
    int           part_ = 0;
};

class Resting : public Deed {
public:
    explicit Resting(double s) : seconds_(s) {}
    bool go(Machine& m, Fiber& f) override {
        if (until_ < 0.0) until_ = f.clock + seconds_;
        return waits(m, f, until_);
    }

private:
    double seconds_, until_ = -1.0;
};

}  // namespace

// Waits until a pin has a level: 1 it has it (at f.clock), 0 not yet: once more, -1 it has not got it by 'end'.
int comes(Machine& m, Fiber& f, int gpio, bool high, double end) {
    if (m.pins.seen() < f.clock) return 0;
    const double to   = std::max(f.clock, std::min({m.pins.seen(), m.limit, end}));
    const auto   used = [&](double t) { return f.sure = f.clock = t, f.sureGpio = gpio, f.sureHigh = high, 1; };
    if (gpio == f.sureGpio && high != f.sureHigh && f.clock - f.sure < 1e-7 && m.pins.level(gpio, f.clock) == high) {
        // It has just seen the opposite come. But when somebody else acts within a step, that step is calculated anew, and may have the
        // change a little later: the pin has not gone back then, it is not there yet.
        const double t = m.pins.edge(gpio, !high, f.clock, to);
        if (t <= to) f.sure = f.clock = std::max(f.clock, t);
        else if (to - f.sure < 1e-7) return 0;
    }
    if (m.pins.level(gpio, f.clock) == high) return used(f.clock);
    const double t = m.pins.edge(gpio, high, f.clock, to);
    if (t <= to) return used(std::max(f.clock, t));
    f.clock = to;
    return to >= end ? -1 : 0;
}

bool onBus(const Machine& m) { return Buses::talks(m); }
void offBus(Machine& m, double at) { Buses::quit(m, at); }

// ---- One after the other ------------------------------------------------------------------------------------------------------------
template <class T, class... A>
T& Chat::deed(A&&... a) {
    if (at_ < over_) return dynamic_cast<T&>(*deeds_[at_++]);
    deeds_.push_back(std::make_shared<T>(std::forward<A>(a)...));
    throw Wait{};
}
bool Chat::go(Machine& m, Fiber& f) {
    if (now_ >= 0.0) f.clock = now_;  // (that it is called once more takes no time)
    for (; over_ < deeds_.size(); ++over_) {
        const std::shared_ptr<Deed> d    = deeds_[over_];
        const bool                  over = d->go(m, f);
        now_ = f.clock;
        if (!over) return false;
    }
    return true;
}
const std::vector<Talk>& Chat::talks(const Wires& w, std::vector<Talk> all) { return deed<Talking>(m_, w, std::move(all)).all; }
const Talk&              Chat::write(const Wires& w, int address, std::string out, double rest) {
    Talk t;
    t.address = address, t.out = std::move(out), t.rest = rest;
    return talks(w, {std::move(t)}).front();
}
const Talk& Chat::ask(const Wires& w, int address, std::string out, int in) {
    Talk a, b;
    a.address = b.address = address, a.out = std::move(out), a.stop = false, b.in = in, b.read = true;
    const std::vector<Talk>& all = talks(w, {a, b});
    return all[0].end != Talk::Fine ? all[0] : all[1];
}
const std::string&         Chat::swap(const Four& w, std::string out) { return deed<Swapping>(m_, w, std::move(out)).got; }
const std::vector<Stretch>& Chat::row(const Four& w, std::vector<Stretch> all) { return deed<Rowing>(m_, w, std::move(all)).all; }
void                       Chat::shine(const Pulses& w, std::string out) { deed<Shining>(m_, w, std::move(out)); }
const std::string&         Chat::slots(int gpio, PinHost::Pull pull, std::vector<Dip> all) { return deed<Slotting>(gpio, pull, std::move(all)).got; }
const std::vector<double>& Chat::dips(int gpio, PinHost::Pull pull, double low, size_t count, double patience) { return deed<Dipping>(gpio, pull, low, count, patience).times; }
void                       Chat::rest(double seconds) { deed<Resting>(seconds); }

}  // namespace ckt
