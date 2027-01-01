// =============================================================================
//  circuit/card_python.cpp  -  memory cards, as the programs see them: _card
// =============================================================================
//  Three things, one on the other. A Card is one at the pins of a computer, with the
//  manners of the library that talks to it: how it is woken, and how a block is asked
//  for. A Drive has the files on it, or on anything else that has blocks: a driver
//  that is part of the program will do. And a Far is an open file there.
//
//  All of it takes its time: the blocks really go over the wires, and a function that
//  has to wait for one of them begins again with what it knew at first (buses.hpp).
// =============================================================================
#include "buses.hpp"
#include "card.hpp"

#include <algorithm>

namespace ckt {

namespace {

// ---- The other side of a CardChip ------------------------------------------------------------------------------------------------------
enum Way { kUno, kEsp, kPico };      // whose library it is
struct Reader {                      // what it knows of a card
    Four          four;              // with the speed that it has once it is awake
    int           way  = kUno;
    int           kind = 0;          // 1: of version 1, 2: of version 2, 3: one that counts in blocks; 0: there is none
    std::uint32_t blocks = 0;        // 0: nobody has asked it yet
    int           error = 0, said = 0;  // what has gone wrong, by the numbers of Arduino's library, and what it has answered
};
constexpr int kNoAnswer = 0xff;

class CardReader : public Medium {
public:
    CardReader(Chat& chat, Reader& r) : chat_(chat), r_(r) { speed(r.four.hertz); }
    bool start();
    bool well() { return asks(13, 0, 1) == 0; }                  // it is there, and knows that somebody has started it
    bool tells(int command, std::string& bytes, size_t n = 16);  // one of its registers
    bool erase(std::uint32_t first, std::uint32_t last);
    std::uint32_t count() override {
        std::string b;
        if (r_.blocks == 0 && tells(9, b)) {
            const auto at = [&b](size_t k) { return static_cast<std::uint32_t>(static_cast<unsigned char>(b[k])); };
            if (at(0) >> 6) r_.blocks = (((at(7) & 63) << 16 | at(8) << 8 | at(9)) + 1) * 1024;
            else r_.blocks = ((at(6) & 3) << 10 | at(7) << 2 | at(8) >> 6) + 1, r_.blocks <<= ((at(9) & 3) << 1 | at(10) >> 7) + 2 + (at(5) & 15) - 9;
        }
        return r_.blocks;
    }
    bool read(std::uint32_t from, std::uint32_t n, unsigned char* to) override;
    bool write(std::uint32_t from, std::uint32_t n, const unsigned char* bytes) override;
    bool zero(std::uint32_t from, std::uint32_t n) override {
        const std::vector<unsigned char> none(static_cast<size_t>(std::min(n, 16u)) * kBlockBytes, 0);
        for (std::uint32_t some = 0; n > 0; from += some, n -= some)
            if (some = std::min(n, 16u); !write(from, some, none.data())) return false;
        return true;
    }

private:
    void speed(double hertz) { w_ = r_.four, w_.hertz = hertz, each_ = 8.0 / std::clamp(hertz, 100.0, 1e8) + w_.gap; }
    // ---- The parts of an exchange
    static Stretch sends(std::string bytes) { return {std::move(bytes), -1, 1, -1, 0.0, {}, false}; }
    Stretch        waits(int nothing, double seconds, int wants = -1) const { return {{}, nothing, std::max<size_t>(1, static_cast<size_t>(seconds / each_)), wants, 0.0, {}, false}; }
    Stretch        free() const { return waits(0x00, r_.way == kUno ? 0.6 : 0.5); }
    static Stretch answer(int wants = -1) { return {{}, 0xff, 10, wants, 0.0, {}, false}; }
    static Stretch order(int command, std::uint32_t argument) {
        std::string b{static_cast<char>(0x40 | command)};
        for (int k = 24; k >= 0; k -= 8) b += static_cast<char>(argument >> k & 255);
        return sends(b + static_cast<char>(cardSum7(b)));
    }
    static int first(const Stretch& s) { return s.got.empty() ? kNoAnswer : static_cast<unsigned char>(s.got[0]); }
    // A command, and the first byte of its answer. The library of the ESP32 says it three times if none comes.
    int  asks(int command, std::uint32_t argument, size_t more = 0, std::string* rest = nullptr) {
        for (int k = 1;; ++k) {
            const std::vector<Stretch>& r    = chat_.row(w_, {free(), order(command, argument), answer(), sends(std::string(more, '\xff'))});
            const int                   said = first(r[2]);
            const bool                  over = r_.way != kEsp || said != kNoAnswer || !r[0].over;
            if (rest) *rest = r[3].got;
            if (!over) chat_.rest(0.1);
            if (over || k == 3) return said;
        }
    }
    bool fails(int error, int said) { return r_.error = error, r_.said = said, false; }

    Chat&   chat_;
    Reader& r_;
    Four    w_;
    double  each_ = 1e-5;  // s for a byte
};

// It may have been switched on only now, it may not be there at all, and there are three generations of them.
bool CardReader::start() {
    const bool esp = r_.way == kEsp;
    r_.kind = r_.error = r_.said = 0, r_.blocks = 0;
    speed(esp ? 4e5 : 2.5e5);
    Four nobody = w_;
    nobody.chip = -1;
    chat_.swap(nobody, std::string(esp ? 20 : 10, '\xff'));
    int said = kNoAnswer;
    if (esp) {  // it says it twice, and only wants to know the second time whether somebody has understood
        for (int k = 0; k < 2; ++k) said = asks(0, 0), chat_.rest(0.02);
        if (said != 1) return fails(0x01, said);
        asks(59, 1);
    }
    // The others try for two seconds. Where nothing has come twice nobody will know the difference if it asks less often.
    double left = 2.0;
    for (int k = 1; said != 1; ++k) {
        const std::vector<Stretch>& r = chat_.row(w_, {waits(0x00, 0.3), order(0, 0), answer()});
        if (said = first(r[2]); said == 1) break;
        const double took = !r[0].over ? 0.3 : k > 2 ? 0.1 : 0.0;
        if (r[0].over && took > 0.0) chat_.rest(took);
        if ((left -= took) < 1e-9) return fails(0x01, said);
    }
    std::string four;
    said            = asks(8, 0x1aa, 4, &four);
    const bool old  = (said & 4) != 0;
    if (!old && (said != 1 || four.size() < 4 || four[3] != '\xaa')) return fails(0x02, four.size() < 4 ? said : static_cast<unsigned char>(four[3]));
    if (esp && (said = asks(58, 0, 4)) != 1) return fails(0x06, said);  // (with which voltages it works)
    // So that it gets ready, and knows that it may count in blocks
    for (int k = 0; (said = kNoAnswer) != 0; ++k) {
        const std::vector<Stretch>& r = chat_.row(w_, {free(), order(55, 0), answer(), order(41, old ? 0 : 0x40000000), answer()});
        said = first(r[4]);
        if (said == 0) break;
        if (said != 1 || k > 4000) return fails(0x08, said);
    }
    r_.kind = old ? 1 : 2;
    if (!old) {
        if (said = asks(58, 0, 4, &four); said != 0) return r_.kind = 0, fails(0x06, said);
        if (!four.empty() && (four[0] & 0x40)) r_.kind = 3;
    }
    if (esp) asks(55, 0), asks(42, 0);  // (it no longer needs the resistor at its chip select)
    if (r_.way != kUno && r_.kind != 3) asks(16, kBlockBytes);
    speed(r_.four.hertz);
    if (r_.way != kUno) count();
    return true;
}
bool CardReader::tells(int command, std::string& bytes, size_t n) {
    if (r_.kind == 0) return false;
    const std::vector<Stretch>& r = chat_.row(w_, {free(), order(command, 0), answer(0), waits(0xff, 0.3, 0xfe), sends(std::string(n + 2, '\xff'))});
    if (!r[4].over) return fails(0x0e, first(r[2]));
    bytes = r[4].got.substr(0, n);
    return true;
}
bool CardReader::read(std::uint32_t from, std::uint32_t n, unsigned char* to) {
    if (r_.kind == 0) return false;
    for (std::uint32_t some = 0; n > 0; from += some, n -= some) {
        some = r_.way == kUno ? 1 : std::min(n, 64u);
        std::vector<Stretch> v{free(), order(some > 1 ? 18 : 17, r_.kind == 3 ? from : from * kBlockBytes), answer(0)};
        for (std::uint32_t k = 0; k < some; ++k) v.push_back(waits(0xff, r_.way == kUno ? 0.3 : 0.5, 0xfe)), v.push_back(sends(std::string(kBlockBytes + 2, '\xff')));
        if (some > 1) v.push_back(order(12, 0)), v.back().out += '\xff', v.push_back(answer()), v.push_back(free());  // (the byte after this command means nothing)
        const std::vector<Stretch>& r = chat_.row(w_, std::move(v));
        if (!r[2].over) return fails(0x03, first(r[2]));
        for (std::uint32_t k = 0; k < some; ++k) {
            const Stretch &token = r[3 + 2 * static_cast<size_t>(k)], &block = r[4 + 2 * static_cast<size_t>(k)];
            if (!token.over || !block.over) return fails(token.got.empty() ? 0x0f : 0x0d, first(token));
            if (r_.way == kEsp && cardSum16(block.got) != 0) return fails(0x0d, 0xfe);  // (the sum of a block with its sum behind it is nothing)
            std::copy_n(block.got.begin(), kBlockBytes, reinterpret_cast<char*>(to) + static_cast<size_t>(k) * kBlockBytes);
        }
        to += static_cast<size_t>(some) * kBlockBytes;
    }
    return true;
}
bool CardReader::write(std::uint32_t from, std::uint32_t n, const unsigned char* bytes) {
    if (r_.kind == 0) return false;
    for (std::uint32_t some = 0; n > 0; from += some, n -= some) {
        some = r_.way == kUno ? 1 : std::min(n, 64u);
        const std::uint32_t at = r_.kind == 3 ? from : from * kBlockBytes;
        std::vector<Stretch> v{free()};
        if (some > 1) v.push_back(order(55, 0)), v.push_back(answer(0)), v.push_back(order(23, some)), v.push_back(answer());
        v.push_back(order(some > 1 ? 25 : 24, at)), v.push_back(answer(0));
        const size_t head = v.size();
        for (std::uint32_t k = 0; k < some; ++k) {
            const std::string b(reinterpret_cast<const char*>(bytes) + static_cast<size_t>(k) * kBlockBytes, kBlockBytes);
            const int         sum = r_.way == kUno ? 0xffff : cardSum16(b);
            v.push_back(sends((some > 1 ? '\xfc' : '\xfe') + b + static_cast<char>(sum >> 8) + static_cast<char>(sum & 255)));
            v.push_back(waits(0xff, 0.0, 0xe5)), v.push_back(waits(0x00, 0.6));
        }
        if (some > 1) v.push_back(sends("\xfd\xff")), v.push_back(waits(0x00, 0.6));
        v.push_back(order(13, 0)), v.push_back(answer(0)), v.push_back(sends("\xff"));
        const std::vector<Stretch>& r = chat_.row(w_, std::move(v));
        if (!r[head - 1].over) return fails(some > 1 ? 0x05 : 0x04, first(r[head - 1]));
        for (size_t k = head; k < r.size(); ++k)
            if (!r[k].over) return fails(k + 3 < r.size() ? (r[k].waits == 0 ? 0x15 : 0x11) : 0x14, first(r[k]));
        if (first(r.back()) != 0) return fails(0x14, first(r.back()));
        bytes += static_cast<size_t>(some) * kBlockBytes;
    }
    return true;
}
bool CardReader::erase(std::uint32_t begin, std::uint32_t last) {
    if (r_.kind == 0) return false;
    const std::uint32_t each = r_.kind == 3 ? 1 : kBlockBytes;
    const std::vector<Stretch>& r = chat_.row(w_, {free(), order(32, begin * each), answer(0), order(33, last * each), answer(0), order(38, 0), answer(0), waits(0x00, 10.0)});
    return r.back().over || fails(r[6].over ? 0x0c : 0x0a, first(r[2]));
}

// ---- A driver that is part of the program: an object with readblocks(), writeblocks() and ioctl() ---------------------------------------
class Lent : public Medium {
public:
    Lent(Call& c, const Value& of) : c_(c), of_(of) {}
    std::uint32_t count() override {
        Value n;
        return says("ioctl", {Value::of(4), Value::of(0)}, n) && n.whole() ? static_cast<std::uint32_t>(std::clamp(n.i, 0ll, 0xffffffffll)) : 0;
    }
    bool read(std::uint32_t from, std::uint32_t n, unsigned char* to) override {
        Value       none;
        const Value b = buffer(std::string(static_cast<size_t>(n) * kBlockBytes, '\0'));
        if (!says("readblocks", {Value::of(static_cast<long long>(from)), b}, none)) return false;
        const Bytes& got = *static_cast<Bytes*>(b.o);
        std::copy_n(got.data(), std::min(got.size(), static_cast<size_t>(n) * kBlockBytes), reinterpret_cast<char*>(to));
        return true;
    }
    bool zero(std::uint32_t from, std::uint32_t n) override {
        const std::vector<unsigned char> nothing(static_cast<size_t>(std::min(n, 16u)) * kBlockBytes, 0);
        for (std::uint32_t some = 0; n > 0; from += some, n -= some)
            if (some = std::min(n, 16u); !write(from, some, nothing.data())) return false;
        return true;
    }
    bool write(std::uint32_t from, std::uint32_t n, const unsigned char* bytes) override {
        Value none;
        return says("writeblocks", {Value::of(static_cast<long long>(from)), buffer(std::string(reinterpret_cast<const char*>(bytes), static_cast<size_t>(n) * kBlockBytes))}, none);
    }
    bool says(const char* name, std::vector<Value> with, Value& result) {
        const Value* const fn = c_.m.own(of_, name);
        if (!fn) return c_.m.blame("OSError", "19"), raised = true, false;
        with.insert(with.begin(), of_);
        if (!c_.m.callNow(c_.f, Value(*fn), std::move(with), result)) return raised = true, false;
        return true;
    }
    bool raised = false;  // it has thrown an exception, which goes on to whoever has asked

private:
    // What it has filled once is there when this instruction begins again.
    Value buffer(std::string b) {
        std::vector<Value>& all = c_.m.lends(c_.f);
        if (next_ == all.size()) all.push_back(c_.m.data(std::move(b), Bytes::Array));
        return all[next_++];
    }
    Call&  c_;
    Value  of_;
    size_t next_ = 0;
};

// ---- What the programs have in their hands ----------------------------------------------------------------------------------------------
struct Card : Gadget {
    Reader is;
    Card() : Gadget(Thing::Card, "Card") {}
};
struct Drive : Gadget {               // call[0]: the Card or the driver beneath it
    Volume              volume;
    bool                asks = false;            // its library asks the card before each deed whether it is well
    int                 mounts = 0, now = 0;     // how often it has been started once more, and now
    double              each = 0.0, byte = 0.0;  // s that a call of its library takes, and more for each byte
    std::weak_ptr<Chat> busy;         // somebody is at work with it: the others wait
    explicit Drive(Volume::Manner m) : Gadget(Thing::Drive, "Drive"), volume(m) {}
};
struct Far : Gadget {                 // call[0]: its Drive
    Volume::Opened is;
    Volume::Cursor at;                // of a folder: which one is next
    bool           reads = false, writes = false, adds = false, syncs = false;
    int            error = 0, mount = 0;
    Far() : Gadget(Thing::Far, "File") {}
};
Card&  cardOf(const Value& v) { return *static_cast<Card*>(static_cast<Gadget*>(v.o)); }
Drive& driveOf(const Value& v) { return *static_cast<Drive*>(static_cast<Gadget*>(v.o)); }
bool   isThing(const Value* v, Thing t) { return v && v->is(Sort::Gadget) && static_cast<Gadget*>(v->o)->thing == t; }
Value  numberOf(Outcome o) { return Value::of(static_cast<int>(o)); }
// The lab looks whether the wires lead there, and what else may be wrong (review.cpp).
void tells(const Call& c, const Value& card, CardUse::State s, const std::string& name = {}) {
    if (!isThing(&card, Thing::Card)) return;
    const Four& w = cardOf(card).is.four;
    c.m.pins.cards({w.clock, w.out, w.in, w.chip, s, name, c.f.clock});
}
std::string nameIn(const Call& c, int k) { return c.n > k && c.pos[k].is(Sort::Str) ? static_cast<Str*>(c.pos[k].o)->s : std::string(); }
// The library of the Uno only knows what time it is if somebody tells it, with dateTimeCallback(). If not (0) a new file is from the
// first hour of the year 2000, and an old one keeps its date.
Stamp  stampIn(const Call& c, int k, Stamp otherwise = Stamp::of(2000, 1, 1, 1)) { return c.num(k, nullptr, 0.0) > 0.0 ? Stamp::since1970(c.num(k, nullptr, 0.0)) : otherwise; }

// Somebody else may be in the middle of something with this drive. True: it is our turn.
bool turn(Call& c, Drive& d) {
    const std::shared_ptr<Chat> by = d.busy.lock();
    if (!by || by == c.f.chat) return true;
    for (const auto& g : c.m.fibers)
        if (g->chat == by) c.f.clock = std::max(c.f.clock, std::min(c.m.limit, g->clock + std::max(1e-6, 2.0 * c.m.pace.instruction)));
    return false;
}
// Nothing has to come from the card for it, or nothing can.
struct Nobody : Medium {
    std::uint32_t count() override { return 0; }
    bool          read(std::uint32_t, std::uint32_t, unsigned char*) override { return false; }
    bool          write(std::uint32_t, std::uint32_t, const unsigned char*) override { return false; }
};
// How somebody comes to a file: by its path, or because it is open. The library of the ESP32 notices when the card has been out or
// without its supply. It starts it once more by itself as soon as somebody gives a path; but what was open until then is lost.
enum class By { Path, Open, Neither };
// body(medium, volume) works with a copy of what is known of the drive. Only when it is through that counts.
template <class Body>
Did works(Call& c, Drive& d, Body body, By by = By::Path, int mount = 0) {
    if (!isThing(&d.call[0], Thing::Card)) {
        Volume v = d.volume;
        Lent   b(c, d.call[0]);
        const Did did = body(b, v);
        if (b.raised) return Did::Raise;
        return d.volume = v, did;
    }
    if (!turn(c, d)) return Did::Again;
    if (!c.f.chat) c.f.chat = std::make_shared<Chat>(c.m), c.f.clock += d.each;
    d.busy = c.f.chat;
    return driven(c, [&](Chat& chat) {
        Card&      card = cardOf(d.call[0]);
        Reader     r    = card.is;
        Volume     v    = d.volume;
        CardReader b(chat, r);
        Nobody     none;
        const int  was  = std::exchange(r.error, 0);
        bool       anew = false, lost = by == By::Open && mount != d.mounts;
        d.now = d.mounts;
        if (!lost && d.asks && by != By::Neither && !b.well()) {
            if (by == By::Open) lost = true;
            else anew = true, ++d.now, v = Volume(), lost = !b.start() || v.mount(b) != Outcome::Fine;
        }
        if (lost) v = Volume();
        const Did did = lost ? body(none, v) : body(b, v);
        if (anew) tells(c, d.call[0], r.kind > 0 ? CardUse::Runs : CardUse::Silent);
        else if (lost) tells(c, d.call[0], CardUse::Lost);
        else if (r.error != 0) tells(c, d.call[0], CardUse::Failed);
        if (r.error == 0) r.error = was;
        card.is = r, d.mounts = d.now;
        if (!lost || anew) d.volume = v;
        return did;
    });
}
// The same for a card alone
template <class Body>
Did talks(Call& c, Body body) {
    Card& card = cardOf(c.self);
    return driven(c, [&](Chat& chat) {
        Reader     r = card.is;
        CardReader b(chat, r);
        const Did  did = body(b);
        card.is = r;
        return did;
    });
}
Value told(Machine& m, const Volume::Entry& e) {  // name, is it a folder, its size, when it was changed (s since 1970), may one only read it, its short name
    return m.list({m.str(e.name), Value::of(e.folder), Value::of(static_cast<long long>(e.size)), Value::of(e.changed.seconds()), Value::of(e.locked), m.str(e.alias)}, Sort::Tuple);
}

Outcome follows(Medium& b, Volume& v, Volume::Cursor& at, Volume::Entry& e) {  // the next one in a folder, but not the folder itself and the one around it
    Outcome o = v.next(b, at, e);
    while (o == Outcome::Fine && e.folder && (e.name == "." || e.name == "..")) o = v.next(b, at, e);
    return o;
}

Far& farOf(const Value& v) { return *static_cast<Far*>(static_cast<Gadget*>(v.o)); }
// Where a path begins: at the top of a drive, or in a folder that is open.
struct Base {
    Value         drive;
    std::uint32_t from   = 0;
    bool          folder = true;
};
Base baseOf(const Value& self) {
    if (isThing(&self, Thing::Drive)) return {self, 0, true};
    return {farOf(self).call[0], farOf(self).is.entry.first, farOf(self).is.entry.folder};
}

// ---- A card ------------------------------------------------------------------------------------------------------------------------------
Did cStart(Call& c) {
    if (cardOf(c.self).is.kind == 0) tells(c, c.self, CardUse::Begins);
    const Did d = talks(c, [&](CardReader& b) { return b.start(), c.nothing(); });
    if (d == Did::Done) tells(c, c.self, cardOf(c.self).is.kind > 0 ? CardUse::Runs : CardUse::Silent);
    return d;
}
Did cKind(Call& c) { return c.give(Value::of(cardOf(c.self).is.kind)); }
Did cError(Call& c) { return c.give(c.m.list({Value::of(cardOf(c.self).is.error), Value::of(cardOf(c.self).is.said)}, Sort::Tuple)); }
Did cBlocks(Call& c) { return talks(c, [&](CardReader& b) { return c.give(Value::of(static_cast<long long>(b.count()))); }); }
Did cTells(Call& c) {
    return talks(c, [&](CardReader& b) {
        std::string s;
        return b.tells(static_cast<int>(c.whole(0, nullptr, 9)) & 63, s) ? c.give(c.m.data(s)) : c.nothing();
    });
}
Did cRead(Call& c) {
    return talks(c, [&](CardReader& b) {
        std::string s(static_cast<size_t>(std::clamp(c.whole(1, nullptr, 1), 1ll, 64ll)) * kBlockBytes, '\0');
        return b.read(static_cast<std::uint32_t>(c.whole(0, nullptr, 0)), static_cast<std::uint32_t>(s.size() / kBlockBytes), reinterpret_cast<unsigned char*>(&s[0])) ? c.give(c.m.data(s)) : c.nothing();
    });
}
Did cWrite(Call& c) {
    std::string s;
    if (c.n < 2 || !bytesIn(c, c.pos[1], s, "buf")) return c.n < 2 ? c.raise("TypeError", "the bytes are missing") : Did::Raise;
    s.resize((s.size() + kBlockBytes - 1) / kBlockBytes * kBlockBytes);
    return talks(c, [&](CardReader& b) { return c.give(Value::of(b.write(static_cast<std::uint32_t>(c.whole(0, nullptr, 0)), static_cast<std::uint32_t>(s.size() / kBlockBytes), reinterpret_cast<const unsigned char*>(s.data())))); });
}
Did cErase(Call& c) { return talks(c, [&](CardReader& b) { return c.give(Value::of(b.erase(static_cast<std::uint32_t>(c.whole(0, nullptr, 0)), static_cast<std::uint32_t>(c.whole(1, nullptr, 0))))); }); }
Did cHertz(Call& c) { return cardOf(c.self).is.four.hertz = std::clamp(c.num(0, nullptr, 4e6), 1e4, 5e7), c.nothing(); }

// ---- A drive -----------------------------------------------------------------------------------------------------------------------------
Did dMount(Call& c) {
    return works(c, driveOf(c.self), [&](Medium& b, Volume& v) {
        const Outcome o = v.mount(b);
        if (o == Outcome::NoVolume) tells(c, driveOf(c.self).call[0], CardUse::Unreadable);
        return c.give(numberOf(o == Outcome::Fine && c.yes(0, nullptr, false) ? v.measure(b) : o));  // (and the topmost folder is opened)
    }, By::Neither);
}
Did dAbout(Call& c) {  // FAT16 or FAT32, its clusters, how many blocks each of them has, the block that it begins with
    const Volume& v = driveOf(c.self).volume;
    return c.give(c.m.list({Value::of(v.type() == Volume::Type::Fat32 ? 32 : v.type() == Volume::Type::Fat16 ? 16 : 0), Value::of(static_cast<long long>(v.clusters())), Value::of(static_cast<long long>(v.perCluster())), Value::of(static_cast<long long>(v.start()))}, Sort::Tuple));
}
Did dUnused(Call& c) {
    return works(c, driveOf(c.self), [&](Medium& b, Volume& v) {
        std::uint32_t n = 0;
        const Outcome o = v.unused(b, n);
        return c.give(Value::of(o == Outcome::Fine ? static_cast<long long>(n) : -static_cast<long long>(o)));
    });
}
Did dFind(Call& c) {
    return works(c, driveOf(c.self), [&](Medium& b, Volume& v) {
        Volume::Entry e;
        const Outcome o = v.find(b, nameIn(c, 0), e, 0, v.simple() ? 2 : 1);  // (that is how exists() of the Uno's library goes)
        return c.give(o == Outcome::Fine ? told(c.m, e) : numberOf(o));
    });
}
// What is in a folder: all of it, or from a place in it on so many (that place, which is written into the list, is given last)
Did dList(Call& c) {
    return works(c, driveOf(c.self), [&](Medium& b, Volume& v) {
        Volume::Entry e;
        Outcome       o = v.find(b, nameIn(c, 0), e);
        if (o == Outcome::Fine && !e.folder) o = Outcome::NotFolder;
        if (o != Outcome::Fine) return c.give(numberOf(o));
        Volume::Cursor     at;
        std::vector<Value> all;
        at.first = e.first;
        while ((o = follows(b, v, at, e)) == Outcome::Fine) all.push_back(told(c.m, e));
        return c.give(o == Outcome::Missing ? c.m.list(std::move(all)) : numberOf(o));
    });
}
Did dMake(Call& c) {
    const Base at = baseOf(c.self);
    if (!at.folder) return c.give(numberOf(Outcome::NotFolder));
    return works(c, driveOf(at.drive), [&](Medium& b, Volume& v) {
        Volume::Entry e;
        const Outcome o = v.make(b, nameIn(c, 0), true, stampIn(c, 1), e, at.from);
        if (o == Outcome::BadName) tells(c, driveOf(at.drive).call[0], CardUse::Runs, nameIn(c, 2) + "/");
        return c.give(numberOf(o == Outcome::Fine ? v.flush(b) : o));
    });
}
Did dRemove(Call& c) {
    const Base at = baseOf(c.self);
    if (!at.folder) return c.give(numberOf(Outcome::NotFolder));
    return works(c, driveOf(at.drive), [&](Medium& b, Volume& v) {
        const Outcome o = v.remove(b, nameIn(c, 0), c.yes(1, nullptr, false), at.from);
        return c.give(numberOf(o == Outcome::Fine ? v.flush(b) : o));
    });
}
Did dRename(Call& c) {
    return works(c, driveOf(c.self), [&](Medium& b, Volume& v) {
        const Outcome o = v.rename(b, nameIn(c, 0), nameIn(c, 1));
        return c.give(numberOf(o == Outcome::Fine ? v.flush(b) : o));
    });
}
// The first ones are those of Arduino's library (O_READ ...). kAdds: always at its end; kEnd: it begins there; kFolders: that may be one,
// to read what is in it; kTop: SD.open() of the Uno opens the topmost folder first, each time.
enum How { kReads = 1, kWrites = 2, kAdds = 4, kSyncs = 8, kMakes = 16, kNew = 32, kEmpties = 64, kEnd = 128, kFolders = 256, kTop = 512 };
Did dOpen(Call& c) {  // path, a sum of these, the time, how the program calls it: an open file, or what has gone wrong
    const Base at = baseOf(c.self);
    if (!at.folder) return c.give(numberOf(Outcome::NotFolder));
    return works(c, driveOf(at.drive), [&](Medium& b, Volume& v) {
        const int         how  = static_cast<int>(c.whole(1, nullptr, kReads));
        const std::string path = nameIn(c, 0);
        Volume::Opened    f;
        Outcome           o = how & kTop ? v.measure(b) : Outcome::Fine;
        if (o == Outcome::Fine) o = how & kMakes ? v.make(b, path, false, stampIn(c, 2), f.entry, at.from) : v.find(b, path, f.entry, at.from);
        if (o == Outcome::Exists && !(how & kNew)) o = Outcome::Fine;
        if (o == Outcome::Fine && f.entry.folder && (!(how & kFolders) || (how & kWrites))) o = Outcome::IsFolder;
        if (o == Outcome::Fine && f.entry.locked && (how & kWrites)) o = Outcome::Locked;
        if (o == Outcome::Fine && !f.entry.folder && (how & kEmpties) && f.entry.size > 0)
            if (o = v.cut(b, f); o == Outcome::Fine && v.simple()) o = v.sync(b, f, stampIn(c, 2, f.entry.changed));
        if (o == Outcome::Fine && !f.entry.folder && (how & (kAdds | kEnd))) o = v.seek(b, f, f.entry.size);
        if (o == Outcome::BadName) tells(c, driveOf(at.drive).call[0], CardUse::Runs, nameIn(c, 3));
        if (o != Outcome::Fine) return c.give(numberOf(o));
        Far* const  g    = c.m.make<Far>();
        const Value held = Value::of(static_cast<Object*>(g));
        const bool  file = !f.entry.folder;
        g->is = f, g->reads = file && (how & kReads) != 0, g->writes = file && (how & kWrites) != 0, g->adds = (how & kAdds) != 0, g->syncs = (how & kSyncs) != 0, g->call[0] = at.drive, g->at.first = f.entry.first, g->mount = driveOf(at.drive).now;
        return c.give(held);
    });
}
Did dFlush(Call& c) {
    return works(c, driveOf(c.self), [&](Medium& b, Volume& v) { return c.give(numberOf(v.flush(b))); }, By::Neither);
}
Did dFormat(Call& c) {  // as a card of its size comes from the shop
    return works(c, driveOf(c.self), [&](Medium& b, Volume& v) {
        const std::uint32_t n = b.count();
        const auto          t = Volume::usual(n);
        if (n == 0 || t == Volume::Type::None || !Volume::format(b, t == Volume::Type::ExFat ? Volume::Type::Fat32 : t, c.yes(0, nullptr, true))) return c.give(numberOf(Outcome::Card));
        return c.give(numberOf(v.mount(b)));
    }, By::Neither);
}

// ---- An open file ------------------------------------------------------------------------------------------------------------------------
template <class Body>
Did onFile(Call& c, size_t bytes, bool far, Body body) {
    Far&   f = farOf(c.self);
    Drive& d = driveOf(f.call[0]);
    if (!far && !c.f.chat && turn(c, d) && d.volume.handy(f.is, bytes)) {  // (it is all in the computer's memory)
        Nobody none;
        c.f.clock += d.each + d.byte * static_cast<double>(bytes);
        return body(none, d.volume, f.is);
    }
    if (!c.f.chat) c.f.clock += d.byte * static_cast<double>(bytes);
    return works(c, d, [&](Medium& b, Volume& v) {
        Volume::Opened is  = f.is;
        const Did      did = body(b, v, is);
        return f.is = is, did;
    }, By::Open, f.mount);
}
// A text has characters, some of which take several bytes: so many more are needed until there are n of them.
size_t lacks(const std::string& s, size_t n) {
    size_t has = 0;
    for (size_t i = 0; i < s.size(); ++has) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        const size_t        k = c < 0xc0 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
        if (i + k > s.size()) return i + k - s.size() + (n > has + 1 ? n - has - 1 : 0);
        i += k;
    }
    return n > has ? n - has : 0;
}
Value given(Call& c, std::string s) { return c.yes(1, nullptr, false) ? c.m.str(std::move(s)) : c.m.data(std::move(s)); }
Did fRead(Call& c) {  // so many bytes (or characters, if it is to be a text) at most, or all that are left; None: that has gone wrong
    Far&            f    = farOf(c.self);
    const size_t    left = f.is.entry.size - std::min(f.is.at, f.is.entry.size);
    const long long n    = c.whole(0, nullptr, -1);
    const size_t    want = n < 0 ? left : std::min(left, static_cast<size_t>(n));
    if (!f.reads) return f.error = static_cast<int>(Outcome::Locked), c.nothing();
    return onFile(c, want, n > 0 && c.yes(1, nullptr, false), [&](Medium& b, Volume& v, Volume::Opened& is) {
        std::string s;
        Outcome     o = v.read(b, is, want, s);
        while (o == Outcome::Fine && n > 0 && c.yes(1, nullptr, false) && is.at < is.entry.size) {
            const size_t more = lacks(s, static_cast<size_t>(n));
            if (more == 0) break;
            o = v.read(b, is, more, s);
        }
        if (o != Outcome::Fine) f.error = static_cast<int>(o);
        return o == Outcome::Fine ? c.give(given(c, std::move(s))) : c.nothing();
    });
}
Did fLine(Call& c) {  // up to the end of a line, and so many at most
    Far&            f    = farOf(c.self);
    const size_t    left = f.is.entry.size - std::min(f.is.at, f.is.entry.size);
    const long long n    = c.whole(0, nullptr, -1);
    const size_t    want = n < 0 ? left : std::min(left, static_cast<size_t>(n));
    if (!f.reads) return f.error = static_cast<int>(Outcome::Locked), c.nothing();
    return onFile(c, 0, true, [&](Medium& b, Volume& v, Volume::Opened& is) {
        std::string s;
        while (s.size() < want) {
            const size_t had = s.size(), some = std::min<size_t>(want - had, kBlockBytes - is.at % kBlockBytes);
            const auto   at  = is;
            if (some == kBlockBytes) {  // (so that it comes into the memory of the file)
                if (const Outcome o = v.read(b, is, 1, s); o != Outcome::Fine) return f.error = static_cast<int>(o), c.nothing();
                if (s.back() == '\n') break;
                continue;
            }
            if (const Outcome o = v.read(b, is, some, s); o != Outcome::Fine) return f.error = static_cast<int>(o), c.nothing();
            if (const size_t end = s.find('\n', had); end != std::string::npos) {
                const auto own = is.own;
                is = at, is.own = own, s.resize(had);
                v.read(b, is, end + 1 - had, s);
                break;
            }
        }
        return c.give(given(c, std::move(s)));
    });
}
Did fWrite(Call& c) {  // how many bytes have found room
    Far&        f = farOf(c.self);
    std::string s;
    if (c.n < 1 || !bytesIn(c, c.pos[0], s, "buf")) return c.n < 1 ? c.raise("TypeError", "the bytes are missing") : Did::Raise;
    if (!f.writes) return f.error = static_cast<int>(Outcome::Locked), c.give(Value::of(0));
    return onFile(c, s.size(), f.syncs || (f.adds && f.is.at != f.is.entry.size), [&](Medium& b, Volume& v, Volume::Opened& is) {
        size_t  done = 0;
        Outcome o    = f.adds && is.at != is.entry.size ? v.seek(b, is, is.entry.size) : Outcome::Fine;
        if (o == Outcome::Fine) o = v.write(b, is, s, done);
        if (c.num(1, nullptr, 0.0) > 0.0 && done > 0) is.changed = true;  // (its date is another one now)
        if (o == Outcome::Fine && f.syncs) o = v.sync(b, is, stampIn(c, 1, is.entry.changed));
        if (o != Outcome::Fine) f.error = static_cast<int>(o);
        if (done > 0 && !f.syncs) {
            std::vector<Unsaved>& all = c.m.unsaved;
            const auto            k   = std::find_if(all.begin(), all.end(), [&](const Unsaved& u) { return u.name == is.entry.name; });
            if (k != all.end()) k->bytes += done;
            else if (all.size() < 50) all.push_back({is.entry.name, done, c.f.clock});
        }
        return c.give(Value::of(static_cast<long long>(done)));
    });
}
Did fInto(Call& c) {  // fills a bytearray, or so many bytes of it, and says how many have come
    Far& f = farOf(c.self);
    if (c.n < 1 || !c.pos[0].is(Sort::Bytes) || !static_cast<Bytes*>(c.pos[0].o)->open) return c.raise("TypeError", "readinto() needs a bytearray");
    const Value     held = c.pos[0];
    Bytes&          to   = *static_cast<Bytes*>(held.o);
    const long long n    = c.whole(1, nullptr, -1);
    const size_t    want = std::min({to.size(), n < 0 ? to.size() : static_cast<size_t>(n), static_cast<size_t>(f.is.entry.size - std::min(f.is.at, f.is.entry.size))});
    if (!f.reads) return f.error = static_cast<int>(Outcome::Locked), c.nothing();
    return onFile(c, want, false, [&](Medium& b, Volume& v, Volume::Opened& is) {
        std::string s;
        if (const Outcome o = v.read(b, is, want, s); o != Outcome::Fine) return f.error = static_cast<int>(o), c.nothing();
        std::copy_n(s.begin(), std::min(s.size(), to.size()), to.data());
        return c.give(Value::of(static_cast<long long>(s.size())));
    });
}
Did fSeek(Call& c) {
    Far&                f  = farOf(c.self);
    const std::uint32_t to = static_cast<std::uint32_t>(std::clamp(c.whole(0, nullptr, 0), 0ll, 0xffffffffll));
    if (to > f.is.entry.size) return c.give(Value::of(false));
    return onFile(c, 0, true, [&](Medium& b, Volume& v, Volume::Opened& is) { return c.give(Value::of(v.seek(b, is, to) == Outcome::Fine)); });
}
Did fCut(Call& c) {
    return onFile(c, 0, true, [&](Medium& b, Volume& v, Volume::Opened& is) { return c.give(numberOf(v.cut(b, is))); });
}
Did fSync(Call& c) {
    return onFile(c, 0, true, [&](Medium& b, Volume& v, Volume::Opened& is) {
        const Outcome o = v.sync(b, is, stampIn(c, 0, is.entry.changed));
        if (o == Outcome::Fine) c.m.unsaved.erase(std::remove_if(c.m.unsaved.begin(), c.m.unsaved.end(), [&](const Unsaved& u) { return u.name == is.entry.name; }), c.m.unsaved.end());
        return c.give(numberOf(o));
    });
}
Did fNext(Call& c) {  // of a folder: what stands there next; None: that was all
    Far& f = farOf(c.self);
    if (!f.is.entry.folder) return c.nothing();
    return works(c, driveOf(f.call[0]), [&](Medium& b, Volume& v) {
        Volume::Cursor at = f.at;
        Volume::Entry  e;
        const Outcome  o = follows(b, v, at, e);
        f.at = at;
        return o == Outcome::Missing ? c.nothing() : c.give(o == Outcome::Fine ? told(c.m, e) : numberOf(o));
    }, By::Open, f.mount);
}
Did fAgain(Call& c) {
    Far& f = farOf(c.self);
    return f.at = Volume::Cursor(), f.at.first = f.is.entry.first, c.nothing();
}
Did fAt(Call& c) { return c.give(Value::of(static_cast<long long>(farOf(c.self).is.at))); }
Did fSize(Call& c) { return c.give(Value::of(static_cast<long long>(farOf(c.self).is.entry.size))); }
Did fTold(Call& c) { return c.give(told(c.m, farOf(c.self).is.entry)); }
Did fWrites(Call& c) { return c.give(Value::of(farOf(c.self).writes)); }
Did fError(Call& c) { return c.give(Value::of(farOf(c.self).error)); }
Did fForget(Call& c) { return farOf(c.self).error = 0, c.nothing(); }

// ---- _card -------------------------------------------------------------------------------------------------------------------------------
Did mCard(Call& c) {  // clock, out, in, chip select, Hz, whose library, s between two bytes
    Card* const g    = c.m.make<Card>();
    const Value held = Value::of(static_cast<Object*>(g));
    Four&       w    = g->is.four;
    w.clock = static_cast<int>(c.whole(0, nullptr, -1)), w.out = static_cast<int>(c.whole(1, nullptr, -1)), w.in = static_cast<int>(c.whole(2, nullptr, -1)), w.chip = static_cast<int>(c.whole(3, nullptr, -1));
    for (const int p : {w.clock, w.out, w.in, w.chip})
        if (!c.m.pins.exists(p)) return c.raise("ValueError", "there is no pin " + std::to_string(p));
    w.hertz = std::clamp(c.num(4, nullptr, 4e6), 1e4, 5e7), g->is.way = static_cast<int>(std::clamp(c.whole(5, nullptr, 0), 0ll, 2ll)), w.gap = std::max(0.0, c.num(6, nullptr, 0.0));
    bool acts = c.m.pins.output(w.chip, true, c.f.clock);
    acts      = c.m.pins.output(w.clock, false, c.f.clock) || acts;
    acts      = c.m.pins.output(w.out, true, c.f.clock) || acts;
    acts      = c.m.pins.input(w.in, g->is.way == kUno ? PinHost::None : PinHost::Up, c.f.clock) || acts;
    if (acts) c.m.acted(c.f.clock);
    return c.give(held);
}
Did mDrive(Call& c) {  // a Card or an object that has blocks, as a simple library does it?, s for a call, s for a byte, does it ask the card how it is?
    if (c.n < 1 || !(isThing(&c.pos[0], Thing::Card) || c.pos[0].is(Sort::Instance))) return c.raise("TypeError", "a card is needed");
    Drive* const d = c.m.make<Drive>(c.yes(1, nullptr, false) ? Volume::Manner::Simple : Volume::Manner::Full);
    d->call[0]     = c.pos[0];
    d->each = std::max(0.0, c.num(2, nullptr, 0.0)), d->byte = std::max(0.0, c.num(3, nullptr, 0.0)), d->asks = c.yes(4, nullptr, false);
    return c.give(Value::of(static_cast<Object*>(d)));
}
Did mLegal(Call& c) { return c.give(Value::of(Volume::legal(nameIn(c, 0), c.yes(1, nullptr, false) ? Volume::Manner::Simple : Volume::Manner::Full))); }
Did mMounts(Call& c) {  // the folders under which others are mounted: open() and its like ask _cards about them
    std::vector<Value> all;
    if (c.n > 0 && !c.m.iterate(c.pos[0], all)) return Did::Raise;
    c.m.mounts.clear();
    for (const Value& v : all)
        if (v.is(Sort::Str)) c.m.mounts.push_back(static_cast<Str*>(v.o)->s);
    return c.nothing();
}
Did mUses(Call& c) {  // a driver in Python: its SPI bus, its chip select, what has come of it (CardUse::State)
    const auto pin = [&c](int k) { return c.n > k && c.pos[k].is(Sort::Gadget) ? static_cast<Gadget*>(c.pos[k].o) : nullptr; };
    if (const Gadget *bus = pin(0), *cs = pin(1); bus && cs && bus->thing == Thing::Spi) c.m.pins.cards({bus->pins[0], bus->pins[1], bus->pins[2], cs->pins[0], static_cast<CardUse::State>(std::clamp(c.whole(2, nullptr, 0), 0ll, 4ll)), {}});
    return c.nothing();
}
Did mPlain(Call& c) { return c.give(c.m.str(plainPath(c.m, nameIn(c, 0)))); }
Did mWhere(Call& c) { return c.m.where = nameIn(c, 0), c.nothing(); }
Did mSeconds(Call& c) {  // of the date and the time that stand beside a file: since 1970
    Stamp s;
    s.date = static_cast<std::uint16_t>(c.whole(0, nullptr, 0x21) & 0xffff), s.time = static_cast<std::uint16_t>(c.whole(1, nullptr, 0) & 0xffff);
    return c.give(Value::of(s.seconds()));
}
Did mDate(Call& c) {  // year, month, day, hour, minute, second
    const Stamp s = stampIn(c, 0);
    return c.give(c.m.list({Value::of((s.date >> 9) + 1980), Value::of(s.date >> 5 & 15), Value::of(s.date & 31), Value::of(s.time >> 11), Value::of(s.time >> 5 & 63), Value::of((s.time & 31) * 2)}, Sort::Tuple));
}
Did mSerial(Call& c) {  // where a sketch prints
    const Value v = c.m.globals[static_cast<size_t>(c.m.name("Serial"))];
    return v.nothing() ? c.nothing() : c.give(v);
}
const std::vector<Entry> kCard = {{"card", mCard, 0, 0}, {"drive", mDrive, 0, 0}, {"legal", mLegal, 0, 0}, {"mounts", mMounts, 0, 0}, {"uses", mUses, 0, 0}, {"plain", mPlain, 0, 0}, {"where", mWhere, 0, 0},
                                  {"seconds", mSeconds, 0, 0}, {"date", mDate, 0, 0}, {"serial", mSerial, 0, 0}};

const struct {
    Thing       thing;
    const char* name;
    NativeFn    fn;
} kMethods[] = {
    {Thing::Card, "start", cStart}, {Thing::Card, "kind", cKind}, {Thing::Card, "error", cError}, {Thing::Card, "blocks", cBlocks}, {Thing::Card, "tells", cTells}, {Thing::Card, "read", cRead}, {Thing::Card, "write", cWrite},
    {Thing::Card, "erase", cErase}, {Thing::Card, "hertz", cHertz},
    {Thing::Drive, "mount", dMount}, {Thing::Drive, "about", dAbout}, {Thing::Drive, "unused", dUnused}, {Thing::Drive, "find", dFind}, {Thing::Drive, "list", dList}, {Thing::Drive, "make", dMake}, {Thing::Drive, "remove", dRemove},
    {Thing::Drive, "rename", dRename}, {Thing::Drive, "open", dOpen}, {Thing::Drive, "flush", dFlush}, {Thing::Drive, "format", dFormat},
    {Thing::Far, "read", fRead}, {Thing::Far, "line", fLine}, {Thing::Far, "into", fInto}, {Thing::Far, "writes", fWrites}, {Thing::Far, "write", fWrite}, {Thing::Far, "seek", fSeek}, {Thing::Far, "cut", fCut}, {Thing::Far, "sync", fSync}, {Thing::Far, "next", fNext}, {Thing::Far, "again", fAgain}, {Thing::Far, "at", fAt}, {Thing::Far, "size", fSize},
    {Thing::Far, "told", fTold}, {Thing::Far, "error", fError}, {Thing::Far, "forget", fForget}, {Thing::Far, "open", dOpen}, {Thing::Far, "make", dMake}, {Thing::Far, "remove", dRemove}};

}  // namespace

const std::vector<Entry>& cardEntries() { return kCard; }
NativeFn                  cardMethod(const Gadget& g, const std::string& name) {
    for (const auto& k : kMethods)
        if (k.thing == g.thing && name == k.name) return k.fn;
    return nullptr;
}

}  // namespace ckt
