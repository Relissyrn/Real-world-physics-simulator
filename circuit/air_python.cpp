// =============================================================================
//  circuit/air_python.cpp  -  the wireless network for the programs: the module _net
// =============================================================================
//  It is plain: numbers, texts and bytes, and no manners. socket, network, WiFi.h and all
//  the others stand on it (books_net.cpp and those after it). Whoever waits says for how
//  long: None is for ever, 0 not at all. An end of a conversation is a number.
// =============================================================================
#include "air.hpp"
#include "machine.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ckt {
namespace {

// s that a call of the system takes besides what the network needs
double fuss(const Machine& m) { return m.language == Language::Python ? 2.5e-5 : m.language == Language::MicroPython ? 1.5e-4 : 8e-5; }
Value  tupleOf(Machine& m, std::vector<Value> v) { return m.list(std::move(v), Sort::Tuple); }
int    whole(const Call& c, int i, int otherwise = 0) { return static_cast<int>(std::clamp(c.whole(i, nullptr, otherwise), -2000000000ll, 2000000000ll)); }
double patience(const Call& c, int i) {
    const Value* const v = c.get(i, nullptr);
    return !v || !v->number() ? kForever : std::max(0.0, v->real());
}
std::string textAt(const Call& c, int i) {
    const Value* const v = c.get(i, nullptr);
    return !v ? "" : v->is(Sort::Str) ? static_cast<Str*>(v->o)->s : v->is(Sort::Bytes) ? static_cast<Bytes*>(v->o)->text() : "";
}
Address addressAt(const Call& c, int i) {
    Address a = 0;
    return addressOf(textAt(c, i), a) ? a : 0;
}

// Looks at the network, or changes it. What the others do can be known only once they have got here: then this is called again.
template <class Fn>
Did with(Call& c, Fn fn) {
    Air* const air = c.m.pins.air();
    if (!air) return c.f.chore.reset(), c.f.bits.clear(), c.raise("OSError", "this board has no radio");
    const int me = c.m.pins.station();
    air->station(me).talks = true;
    if (!air->reach(me, c.f.clock)) return Did::Again;
    return fn(*air, me);
}
// Waits until fn() has something (it says true then, and c.out is what it gives) for so many seconds at most; then it gives None.
template <class Fn>
Did until(Call& c, double seconds, Fn fn) {
    return with(c, [&](Air& air, int me) {
        const bool found = fn(air, me);
        if (!found && seconds > 0.0 && !parks(c.f, seconds)) return Did::Again;
        c.f.stage = 0, c.f.bits.clear(), c.f.chore.reset();
        c.f.clock += fuss(c.m);
        return found ? Did::Done : c.nothing();
    });
}
template <class Fn>
Did at(Call& c, Fn fn) {
    return with(c, [&](Air& air, int me) {
        c.f.clock += fuss(c.m);
        return fn(air, me);
    });
}

// A program knows the ends that it has made: one of several programs of a computer ends, and they are closed (linux.cpp), while those of the others stay.
int joined(Machine& m, int k) {
    if (k >= 0) m.sockets.push_back(k);
    return k;
}
void parted(Machine& m, int k) { m.sockets.erase(std::remove(m.sockets.begin(), m.sockets.end(), k), m.sockets.end()); }
// Who holds an end holds one of these. When the last one lets go of it the end is closed: a WiFiClient of a sketch hangs up when nobody knows it any more.
struct Line : Gadget {
    int k;
    explicit Line(int n) : Gadget(Thing::Line, "Line"), k(n) {}
    ~Line() override {
        Air* const air = home && !home->ending ? home->pins.air() : nullptr;
        if (air) air->close(k, home->present());
        if (home && !home->ending) parted(*home, k);
    }
};
Did nHolds(Call& c) { return c.give(Value::of(static_cast<Object*>(c.m.make<Line>(whole(c, 0))))); }

// ---- The radio ------------------------------------------------------------------------------------------------------------------------------
Did nThere(Call& c) { return c.give(Value::of(c.m.pins.air() != nullptr)); }
Did nRadio(Call& c) {  // on or off, or nothing: is it?
    return at(c, [&](Air& air, int me) {
        Air::Station& s = air.station(me);
        if (c.n < 1) return c.give(Value::of(s.tunes));
        const bool on = c.m.truth(c.pos[0]);
        if (s.tunes && !on) air.leave(me, c.f.clock), air.opens(me, "", "", s.base, c.f.clock), air.hearkens(me, false);
        if (!s.tunes && on) c.f.clock += c.m.language == Language::Python ? 0.0 : 0.08;  // (it has to be set up first)
        s.tunes = on;
        if (on) s.apart = false, air.check(c.f.clock);  // (a computer that knows its network joins it again by itself)
        return c.nothing();
    });
}
Did nDozes(Call& c) {  // whether it saves power; nothing: does it?
    return at(c, [&](Air& air, int me) {
        Voice& v = air.station(me).voice;
        if (c.n > 0) v.dozes = c.m.truth(c.pos[0]);
        return c.give(Value::of(v.dozes));
    });
}
std::string bytesOf(std::uint64_t mac) {
    std::string s;
    for (int k = 40; k >= 0; k -= 8) s += static_cast<char>(mac >> k & 255);
    return s;
}
Did nMac(Call& c) {  // of its own network? Another one that it is to have from now on
    std::string other;
    if (c.n > 1 && !bytesIn(c, c.pos[1], other, "MAC")) return Did::Raise;
    return at(c, [&](Air& air, int me) {
        if (other.size() == 6) {
            std::uint64_t mac = 0;
            for (char x : other) mac = mac << 8 | static_cast<unsigned char>(x);
            air.station(me).alias = mac;
        }
        return c.give(c.m.data(bytesOf(air.macOf(me) + (c.yes(0, nullptr, false) ? 1 : 0))));
    });
}
Did nTune(Call& c) {  // the channel on which it listens in no network, and with a number: from now on
    return at(c, [&](Air& air, int me) {
        if (c.n > 0) air.station(me).channel = std::clamp(whole(c, 0, 1), 1, 14);
        return c.give(Value::of(air.channelOf(me)));
    });
}
Did nLeads(Call& c) {  // a name ("*": all) and the address that the guests of its own network are told; no name: none any more
    return at(c, [&](Air& air, int me) {
        const std::string name = textAt(c, 0);
        if (name.empty()) air.station(me).leads.clear();
        else air.station(me).leads[name] = addressAt(c, 1);
        return c.nothing();
    });
}
Did nJoin(Call& c) {  // name, password, does it try again and again?
    return at(c, [&](Air& air, int me) {
        air.station(me).wish.again = c.yes(2, nullptr, true);
        return air.join(me, textAt(c, 0), textAt(c, 1), c.f.clock), c.nothing();
    });
}
Did nLeave(Call& c) {
    return at(c, [&](Air& air, int me) { return air.leave(me, c.f.clock), c.nothing(); });
}
// 0 it does not try, 1 it tries, 2 there is no such network, 3 the password is wrong, 4 it is in, 5 it has lost it. With seconds: waits until it is no longer 1.
Did nLink(Call& c) {
    const double most = c.n > 0 ? patience(c, 0) : 0.0;
    const Did    did  = until(c, most, [&](Air& air, int me) {
        const Air::Link k = air.station(me).is.link;
        c.out = Value::of(static_cast<int>(k));
        return most <= 0.0 || k != Air::Link::Seeks;
    });
    if (did == Did::Done && c.out.isNone()) c.out = Value::of(1);
    return did;
}
Did nFixed(Call& c) {  // the address that it wants to have; "": the router may choose one
    return at(c, [&](Air& air, int me) { return air.fix(me, addressAt(c, 0)), c.nothing(); });
}
Did nAbout(Call& c) {  // (address, mask, gateway, DNS); True: in the network that it makes itself
    return at(c, [&](Air& air, int me) {
        const bool          own = c.yes(0, nullptr, false);
        const Address       ip  = own ? air.ownAddress(me) : air.addressIn(me);
        const Air::Station* net = own ? air.find(me) : air.find(air.station(me).is.cell);
        const Address       way = ip && net ? net->base + static_cast<Address>(net->mine) : 0;
        return c.give(tupleOf(c.m, {c.m.str(addressText(ip)), c.m.str(addressText(ip ? 0xFFFFFF00u : 0)), c.m.str(addressText(way)), c.m.str(addressText(way))}));
    });
}
Did nNet(Call& c) {  // the network that it is in: (name, its MAC, channel), or None
    return at(c, [&](Air& air, int me) {
        const Air::Station& s = air.station(me);
        const Air::Station* const net = s.is.link == Air::Link::On ? air.find(s.is.cell) : nullptr;
        if (!net) return c.nothing();
        return c.give(tupleOf(c.m, {c.m.str(net->cell), c.m.data(bytesOf(air.macOf(net->id))), Value::of(air.channelOf(net->id))}));
    });
}
Did nStrength(Call& c) {  // dBm at which it hears its network; None: it is in none
    return at(c, [&](Air& air, int me) {
        const Air::Station& s = air.station(me);
        if (s.is.link != Air::Link::On) return c.nothing();
        return c.give(Value::of(static_cast<int>(std::lround(air.dbm(me, s.is.cell) + 2.0 * c.m.random() - 1.0))));
    });
}
Did nScan(Call& c) {  // takes about two seconds: (name, MAC, channel, dBm, no password?)
    if (c.f.stage == 0) c.f.stage = 1, c.f.since = c.f.clock;
    if (!waits(c.m, c.f, c.f.since + 2.2)) return Did::Again;
    return with(c, [&](Air& air, int me) {
        std::vector<Value> all;
        c.f.stage = 0, air.station(me).tunes = true;
        for (const Air::Found& f : air.around(me))
            all.push_back(tupleOf(c.m, {c.m.str(f.name), c.m.data(bytesOf(air.macOf(f.cell))), Value::of(air.channelOf(f.cell)), Value::of(static_cast<int>(std::lround(f.dbm))), Value::of(f.open)}));
        return c.give(c.m.list(std::move(all)));
    });
}
Did nOpens(Call& c) {  // name, password, address of its network, how many guests, is it hidden: a network of its own. No name: it closes
    return at(c, [&](Air& air, int me) {
        const Address a = addressAt(c, 2);
        Air::Station& s = air.station(me);
        s.most = std::clamp(whole(c, 3, 4), 1, 32), s.hidden = c.yes(4, nullptr, false);
        air.opens(me, textAt(c, 0), textAt(c, 1), a ? a : 0xC0A80401u, c.f.clock);
        return c.nothing();
    });
}
Did nGuests(Call& c) {  // of its own network: (MAC, address, dBm)
    return at(c, [&](Air& air, int me) {
        std::vector<Value> all;
        for (int g : air.guests(me)) {
            all.push_back(tupleOf(c.m, {c.m.data(bytesOf(air.macOf(g))), c.m.str(addressText(air.find(g)->is.ip)), Value::of(static_cast<int>(std::lround(air.dbm(me, g))))}));
        }
        return c.give(c.m.list(std::move(all)));
    });
}
Did nName(Call& c) {  // its name in the network; with another one: from now on
    return at(c, [&](Air& air, int me) {
        Air::Station& s = air.station(me);
        if (c.n > 0) s.name = textAt(c, 0);
        return c.give(c.m.str(s.name));
    });
}
Did nLocal(Call& c) {  // the name under which it answers to whoever asks for name.local; "": it does not
    return at(c, [&](Air& air, int me) { return air.station(me).local = textAt(c, 0), c.nothing(); });
}

// ---- Names, and is somebody there? ----------------------------------------------------------------------------------------------------------
Did nFind(Call& c) {  // name, seconds: the address; "": there is none; None: no answer
    return until(c, patience(c, 1), [&](Air& air, int me) {
        if (c.f.bits.empty()) c.f.bits = {air.ask(me, textAt(c, 0), c.f.clock)};
        Address a = 0;
        if (!air.told(c.f.bits[0], a)) return false;
        return c.out = c.m.str(a ? addressText(a) : ""), true;
    });
}
Did nPing(Call& c) {  // address, seconds: s there and back, or None
    return until(c, patience(c, 1), [&](Air& air, int me) {
        if (c.f.bits.empty()) c.f.bits = {air.ping(me, addressAt(c, 0), c.f.clock)};
        double took = 0.0;
        if (!air.pinged(c.f.bits[0], took)) return false;
        return c.out = took < 0.0 ? Value::none() : Value::of(took), true;
    });
}

// ---- Conversations -------------------------------------------------------------------------------------------------------------------------------
Did nOpen(Call& c) {  // a stream? Its number, or -1: there are too many
    return at(c, [&](Air& air, int me) { return c.give(Value::of(joined(c.m, air.open(me, c.yes(0, nullptr, true))))); });
}
Did nBind(Call& c) {  // end, address, port; false: somebody has it already
    return at(c, [&](Air& air, int) { return c.give(Value::of(air.bind(whole(c, 0), {addressAt(c, 1), whole(c, 2)}))); });
}
Did nListen(Call& c) {  // end, how many callers may wait
    return at(c, [&](Air& air, int) { return c.give(Value::of(air.listen(whole(c, 0), static_cast<size_t>(std::clamp(whole(c, 1, 1), 1, 1000)), c.f.clock))); });
}
// Is there a network that leads to this address?
bool leads(Air& air, int me, Address a) { return a >> 24 == 127 || air.station(me).is.link == Air::Link::On || !air.station(me).cell.empty(); }
Did nCall(Call& c) {  // end, address, port; false: it is in no network
    return at(c, [&](Air& air, int me) {
        if (!leads(air, me, addressAt(c, 1))) return c.give(Value::of(false));
        return air.call(whole(c, 0), {addressAt(c, 1), whole(c, 2)}, c.f.clock), c.give(Value::of(true));
    });
}
Did nWay(Call& c) {  // end, seconds: 0 it still waits, 1 it is on, 2 refused, 3 nobody answers, 4 it is broken
    const Did did = until(c, c.n > 1 ? patience(c, 1) : 0.0, [&](Air& air, int) {
        const Air::Way w = air.way(whole(c, 0));
        return c.out = Value::of(static_cast<int>(w)), w != Air::Way::Waits;
    });
    if (did == Did::Done && c.out.isNone()) c.out = Value::of(0);
    return did;
}
Did nAccept(Call& c) {  // end, seconds: the end of the next one that has called, or None
    return until(c, patience(c, 1), [&](Air& air, int) {
        const int k = joined(c.m, air.accept(whole(c, 0)));
        return k >= 0 && (c.out = Value::of(k), true);
    });
}
// end, bytes, seconds, all of them (or as many as there is room for)?: how many it has taken; None: not all of them in this time; -1: it is broken; -2: it has never been on
Did nPut(Call& c) {
    if (c.n < 2) return c.raise("TypeError", "the bytes are missing");
    std::string s;
    if (!bytesIn(c, c.pos[1], s, "data")) return Did::Raise;
    const int  k   = whole(c, 0);
    const bool all = c.yes(3, nullptr, true);
    if (c.f.bits.empty()) c.f.bits = {0};
    int       done = c.f.bits[0];
    const Did did  = until(c, patience(c, 2), [&](Air& air, int) {
        const Air::Way w = air.way(k);
        if (w == Air::Way::Waits || w == Air::Way::Refused || w == Air::Way::Nobody) return c.out = Value::of(-2), true;
        if (w == Air::Way::Broken || !air.speaks(k)) return c.out = Value::of(done ? done : -1), true;
        done += static_cast<int>(air.put(k, s.data() + done, s.size() - static_cast<size_t>(done), c.f.clock));
        c.f.bits[0] = done;
        return c.out = Value::of(done), done == static_cast<int>(s.size()) || (!all && done > 0);
    });
    if (did == Did::Done && c.out.isNone() && !all) c.out = Value::of(done);
    return did;
}
// end, how many bytes (-1: all that come), seconds, how: 0 as soon as there are some, 1 just so many, 2 a line; 3: like 0, and they stay there.
// Gives what it has got till then; b"": it is over; None: nothing has come; -1: it is broken; -2: it has never been on
Did nGet(Call& c) {
    const int       k = whole(c, 0), how = whole(c, 3);
    const long long n = c.whole(1, nullptr, -1);
    const size_t    most = n < 0 ? kLongestData : static_cast<size_t>(std::min(n, static_cast<long long>(kLongestData)));
    if (!c.f.chore) c.f.chore = std::make_shared<std::string>();
    const std::shared_ptr<std::string> got = std::static_pointer_cast<std::string>(c.f.chore);
    const Did did = until(c, patience(c, 2), [&](Air& air, int) {
        const Air::Way w = air.way(k);
        if (w == Air::Way::Waits || w == Air::Way::Refused || w == Air::Way::Nobody) return c.out = Value::of(-2), true;
        bool full = false;
        while (!full && air.waits(k) > 0) {
            const size_t was = got->size();
            got->resize(was + std::min(air.waits(k), most - was));
            size_t some = air.get(k, got->data() + was, got->size() - was, c.f.clock, how >= 2);
            if (how == 2) {  // (up to the end of the line; what comes after it stays there)
                const size_t end = got->find('\n', was);
                if (end != std::string::npos) some = end + 1 - was, full = true;
                some = air.get(k, got->data() + was, some, c.f.clock);
            }
            got->resize(was + some);
            full = full || got->size() >= most || how == 0 || how == 3;
        }
        if (most == 0 || full || (!got->empty() && (air.over(k) || w == Air::Way::Broken))) return c.out = c.m.data(*got), true;
        if (w == Air::Way::Broken) return c.out = Value::of(-1), true;
        return air.over(k) && (c.out = c.m.data(""), true);
    });
    if (did == Did::Done && c.out.isNone() && !got->empty()) c.out = c.m.data(*got);
    if (did == Did::Done) c.m.toil(got->size());
    return did;
}
Did nWaits(Call& c) {  // so many bytes can be fetched, or callers, or datagrams
    return at(c, [&](Air& air, int) { return c.give(Value::of(static_cast<long long>(air.waits(whole(c, 0))))); });
}
Did nRoom(Call& c) {
    return at(c, [&](Air& air, int) { return c.give(Value::of(static_cast<long long>(air.room(whole(c, 0))))); });
}
Did nOver(Call& c) {  // does the other side say no more?
    return at(c, [&](Air& air, int) { return c.give(Value::of(air.over(whole(c, 0)) || air.way(whole(c, 0)) == Air::Way::Broken)); });
}
Did nShut(Call& c) {
    return at(c, [&](Air& air, int) { return air.shut(whole(c, 0), c.f.clock), c.nothing(); });
}
Did nClose(Call& c) {
    return at(c, [&](Air& air, int) { return air.close(whole(c, 0), c.f.clock), parted(c.m, whole(c, 0)), c.nothing(); });
}
Did nSend(Call& c) {  // end, bytes, address, port: a datagram; -1: it is in no network
    std::string s;
    if (c.n < 2 || !bytesIn(c, c.pos[1], s, "data")) return c.n < 2 ? c.raise("TypeError", "the bytes are missing") : Did::Raise;
    return at(c, [&](Air& air, int me) {
        const Address to = addressAt(c, 2);
        if (!leads(air, me, to)) return c.give(Value::of(-1));
        return air.send(whole(c, 0), {to, whole(c, 3)}, s, c.f.clock), c.give(Value::of(static_cast<long long>(s.size())));
    });
}
Did nMasked(Call& c) {  // bytes, four others: each byte changed by one of the four, as a WebSocket sends them
    std::string s, w;
    if (c.n < 2) return c.raise("TypeError", "the mask is missing");
    if (!bytesIn(c, c.pos[0], s, "data") || !bytesIn(c, c.pos[1], w, "data")) return Did::Raise;
    if (w.empty()) return c.raise("ValueError", "the mask is empty");
    for (size_t i = 0; i < s.size(); ++i) s[i] = static_cast<char>(s[i] ^ w[i % w.size()]);
    return c.m.toil(s.size()), c.give(c.m.data(s, Bytes::Fixed));
}
Did nHears(Call& c) {  // end, address, port: it wants the datagrams of this one only
    return at(c, [&](Air& air, int) { return air.hears(whole(c, 0), {addressAt(c, 1), whole(c, 2)}), c.nothing(); });
}
Did nTake(Call& c) {  // end, seconds, look: (bytes, address, port), or None
    return until(c, patience(c, 1), [&](Air& air, int) {
        Parcel p;
        if (!air.take(whole(c, 0), p, c.yes(2, nullptr, false))) return false;
        return c.out = tupleOf(c.m, {c.m.data(p.bytes), c.m.str(addressText(p.from.at)), Value::of(p.from.port)}), true;
    });
}
template <bool There>
Did nDoor(Call& c) {  // (address, port): its own, or the other side's
    return at(c, [&](Air& air, int) {
        const Door d = There ? air.there(whole(c, 0)) : air.here(whole(c, 0));
        return c.give(tupleOf(c.m, {c.m.str(addressText(d.at)), Value::of(d.port)}));
    });
}
int readyFor(const Air& air, int k) {  // 1 something can be read, 2 written, 4 it is broken
    if (!air.isOpen(k)) return 7;
    if (air.listens(k)) return air.waits(k) > 0 ? 1 : 0;
    if (!air.streams(k)) return (air.waits(k) > 0 ? 1 : 0) | 2;
    const Air::Way w = air.way(k);
    if (w == Air::Way::Waits) return 0;
    if (w != Air::Way::On) return 7;
    return (air.waits(k) > 0 || air.over(k) ? 1 : 0) | (air.room(k) > 0 ? 2 : 0);
}
Did nWait(Call& c) {  // [(end, for what), ...], seconds, an Event that ends it, too: a list with what each of them is ready for
    std::vector<Value> asked;
    if (c.n < 1 || !c.m.iterate(c.pos[0], asked)) return c.n < 1 ? c.raise("TypeError", "a list is needed") : Did::Raise;
    const Value* const bell = c.get(2, nullptr);
    std::vector<Value> found;
    const auto         look = [&](Air& air, int) {
        bool some = bell && bell->is(Sort::Gadget) && static_cast<Gadget*>(bell->o)->thing == Thing::Event && static_cast<Gadget*>(bell->o)->flag[0];
        found.clear();
        for (const Value& v : asked) {
            const List* const p = v.is(Sort::Tuple) ? static_cast<List*>(v.o) : nullptr;
            const int         is = p && p->v.size() == 2 && p->v[0].whole() && p->v[1].whole() ? readyFor(air, static_cast<int>(p->v[0].i)) & (static_cast<int>(p->v[1].i) | 4) : 0;
            found.push_back(Value::of(is)), some = some || is;
        }
        return some;
    };
    const Did did = until(c, patience(c, 1), look);
    return did == Did::Done ? c.give(c.m.list(std::move(found))) : did;
}

// ---- From radio to radio -------------------------------------------------------------------------------------------------------------------------
Did nHearken(Call& c) {
    return at(c, [&](Air& air, int me) { return air.hearkens(me, c.yes(0, nullptr, true)), c.nothing(); });
}
Did nShout(Call& c) {  // the MAC of somebody (or six times 255), bytes
    std::string to, s;
    if (c.n < 2 || !bytesIn(c, c.pos[0], to, "peer") || !bytesIn(c, c.pos[1], s, "msg")) return c.n < 2 ? c.raise("TypeError", "a MAC address and bytes are needed") : Did::Raise;
    std::uint64_t mac = 0;
    for (char x : to) mac = (mac << 8 | static_cast<unsigned char>(x)) & kAllMacs;
    return at(c, [&](Air& air, int me) { return air.shout(me, mac, s, c.f.clock), c.nothing(); });
}
Did nHeard(Call& c) {  // seconds, look: (MAC, bytes, dBm, when, to everybody?), or None
    return until(c, patience(c, 0), [&](Air& air, int me) {
        Air::Now n;
        if (!air.heard(me, n, c.yes(1, nullptr, false))) return false;
        return c.out = tupleOf(c.m, {c.m.data(bytesOf(n.from)), c.m.data(n.bytes), Value::of(static_cast<int>(std::lround(n.dbm))), Value::of(n.at), Value::of(n.to == kAllMacs)}), true;
    });
}
Did nWent(Call& c) {  // seconds: what has become of the next one that it has sent: (MAC, did it arrive?), or None
    return until(c, patience(c, 0), [&](Air& air, int me) {
        Air::Sent s;
        if (!air.sent(me, s)) return false;
        return c.out = tupleOf(c.m, {c.m.data(bytesOf(s.to)), Value::of(s.well)}), true;
    });
}
Did nFails(Call& c) { return systemError(c, textAt(c, 0).c_str()); }  // "ECONNRESET": raises that error, as it is on this board

const std::vector<Entry> kEntries = {
    {"there", nThere, 0, 0}, {"radio", nRadio, 0, 0}, {"dozes", nDozes, 0, 0}, {"mac", nMac, 0, 0}, {"tune", nTune, 0, 0}, {"leads", nLeads, 0, 0}, {"join", nJoin, 0, 0}, {"leave", nLeave, 0, 0}, {"link", nLink, 0, 0}, {"fixed", nFixed, 0, 0},
    {"about", nAbout, 0, 0}, {"net", nNet, 0, 0}, {"strength", nStrength, 0, 0}, {"scan", nScan, 0, 0}, {"opens", nOpens, 0, 0}, {"guests", nGuests, 0, 0}, {"name", nName, 0, 0}, {"local", nLocal, 0, 0},
    {"find", nFind, 0, 0}, {"ping", nPing, 0, 0}, {"open", nOpen, 0, 0}, {"bind", nBind, 0, 0}, {"listen", nListen, 0, 0}, {"call", nCall, 0, 0}, {"way", nWay, 0, 0}, {"accept", nAccept, 0, 0},
    {"put", nPut, 0, 0}, {"get", nGet, 0, 0}, {"waits", nWaits, 0, 0}, {"room", nRoom, 0, 0}, {"over", nOver, 0, 0}, {"shut", nShut, 0, 0}, {"close", nClose, 0, 0}, {"holds", nHolds, 0, 0}, {"send", nSend, 0, 0},
    {"hears", nHears, 0, 0}, {"masked", nMasked, 0, 0}, {"take", nTake, 0, 0}, {"here", nDoor<false>, 0, 0}, {"far", nDoor<true>, 0, 0}, {"wait", nWait, 0, 0}, {"hearken", nHearken, 0, 0}, {"shout", nShout, 0, 0},
    {"heard", nHeard, 0, 0}, {"went", nWent, 0, 0}, {"fails", nFails, 0, 0}};

}  // namespace

const std::vector<Entry>& netEntries() { return kEntries; }

}  // namespace ckt
