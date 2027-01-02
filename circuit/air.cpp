// =============================================================================
//  circuit/air.cpp  -  the wireless network of a circuit: stations, networks and conversations
// =============================================================================
//  What the router answers by itself is in air_router.cpp.
// =============================================================================
#include "air.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>

namespace ckt {
namespace {

constexpr double kBeacon = 0.1024;  // s between a router's beacons
constexpr double kAgain  = 2.5;     // s until one that has not found its network looks for it again
constexpr size_t kFrame  = 1460;    // bytes of a stream in one frame
constexpr size_t kPiece  = 4 * kFrame;  // so many travel together
constexpr size_t kKept   = 600;     // bytes of what was said that are kept to be shown

// 0 to 1: always the same for the same numbers, on every computer.
double chance(long long a, long long b) {
    std::uint64_t x = static_cast<std::uint64_t>(a) * 0x9E3779B97F4A7C15ull ^ (static_cast<std::uint64_t>(b) + 0x632BE59BD9B4E019ull) * 0xC2B2AE3D27D4EB4Full;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull, x = (x ^ (x >> 27)) * 0x94D049BB133111EBull, x ^= x >> 31;
    return static_cast<double>(x >> 11) / 9007199254740992.0;
}
// Bytes a second at such a signal: 802.11n in one channel of 20 MHz, of which about half is left for what is to be said.
double speedAt(double dbm) {
    static constexpr std::pair<double, double> kSpeeds[] = {{-64.0, 65e6}, {-66.0, 52e6}, {-70.0, 39e6}, {-74.0, 26e6}, {-77.0, 19.5e6}, {-79.0, 13e6}, {-82.0, 6.5e6}, {-88.0, 2e6}};
    for (const auto& [from, bits] : kSpeeds)
        if (dbm >= from) return bits * 0.55 / 8.0;
    return 1e6 * 0.55 / 8.0;
}
// The share of the frames that do not arrive: one in ten at -83.5 dBm, half of them at -87.
double lostAt(double dbm) { return 1.0 / (1.0 + std::exp((dbm + 87.0) / 1.6)); }

}  // namespace

std::string addressText(Address a) {
    return std::to_string(a >> 24) + "." + std::to_string(a >> 16 & 255) + "." + std::to_string(a >> 8 & 255) + "." + std::to_string(a & 255);
}
bool addressOf(const std::string& s, Address& a) {
    Address r = 0;
    size_t  i = 0;
    for (int k = 0; k < 4; ++k) {
        size_t   n = 0;
        unsigned v = 0;
        for (; i < s.size() && s[i] >= '0' && s[i] <= '9' && n < 4; ++i, ++n) v = v * 10 + static_cast<unsigned>(s[i] - '0');
        if (n == 0 || n > 3 || v > 255) return false;
        if (k < 3 && (i >= s.size() || s[i++] != '.')) return false;
        r = r << 8 | v;
    }
    if (i != s.size()) return false;
    return a = r, true;
}
std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    return s;
}
std::string macText(std::uint64_t mac) {
    std::string s;
    for (int k = 40; k >= 0; k -= 8) {
        char b[8];
        std::snprintf(b, sizeof b, "%02x", static_cast<unsigned>(mac >> k & 255));
        s += (s.empty() ? "" : ":") + std::string(b);
    }
    return s;
}

// ---- Who there is ------------------------------------------------------------------------------------------------------------------------
Air::Station& Air::station(int id) {
    std::unique_ptr<Station>& s = stations_[id];
    if (!s) s = std::make_unique<Station>(), s->id = id;
    return *s;
}
const Air::Station* Air::find(int id) const {
    const auto s = stations_.find(id);
    return s == stations_.end() ? nullptr : s->second.get();
}
void Air::remove(int id, double t) {
    if (!find(id)) return;
    quiet(id, t, true);
    stations_.erase(id);
    check(t);
}
void Air::power(int id, double t) {
    Station& s = station(id);
    s.on = true, s.open = t;
    if (s.homely) s.tunes = true, s.local = s.name;
    check(t);
}
void Air::clear() {
    for (const auto& [id, s] : stations_) {
        s->wish = Wish(), s->is = Member(), s->busy = 0.0, s->spoke = -kEver, s->comes = kEver, s->local.clear(), s->in.clear();
        s->tunes = s->talks = s->apart = false, s->vain = Link::Off;
        if (s->router) s->open = 0.0;
        else s->on = false, s->name = s->given, s->cell.clear(), s->word.clear(), s->leases.clear(), s->leads.clear(), s->fixed = 0, s->alias = 0, s->channel = 1;
    }
    ends_.clear(), questions_.clear(), now_.clear(), sent_.clear(), hearkens_.clear(), kept_.clear(), said_.clear();
    count_ = saidInAll_ = 0, newest_ = ports_ = packets_ = 0;
}
void Air::quiet(int id, double t, bool power) {
    std::vector<int> mine;
    for (const auto& [k, e] : ends_)
        if (e.id == id && (power || !e.served)) mine.push_back(k);
    for (int k : mine) {
        if (power) drop(k);  // (nobody is told)
        else close(k, t);
    }
    now_.erase(id), sent_.erase(id), hearkens_.erase(id);
    if (!find(id)) return;
    Station& s = station(id);
    s.talks = false;
    if (!power) return;
    s.wish.on = false, ++s.wish.round, s.is = Member(), s.vain = Link::Off, s.on = s.tunes = s.apart = false, s.local.clear(), s.in.clear(), s.comes = kEver, s.busy = 0.0;
    if (!s.router) s.name = s.given, s.cell.clear(), s.leases.clear(), s.leads.clear(), s.fixed = 0, s.alias = 0, s.channel = 1;
    check(t);
}

// ---- Networks ----------------------------------------------------------------------------------------------------------------------------------
double Air::dbm(int a, int b) const {
    const Station *const x = find(a), *const y = find(b);
    if (!x || !y) return -200.0;
    // (Free space up to a metre, then walls and furniture. The distances are those to the router: two boards are as far from each other as the farther one is from it.)
    const double d = std::max({x->router ? 0.0 : x->metres, y->router ? 0.0 : y->metres, 0.1});
    return -20.0 - (d > 1.0 ? 30.0 : 20.0) * std::log10(d);
}
// Is there a way from one to the other: in one network, or one in the other's?
bool Air::reaches(const Station& a, const Station& b) const {
    const auto in = [](const Station& m, int cell) { return m.is.link == Link::On && m.is.cell == cell; };
    return a.id == b.id || (a.on && b.on && (in(a, b.id) || in(b, a.id) || (a.is.link == Link::On && in(b, a.is.cell))));
}
void Air::seek(Station& s, double at) {
    Event e;
    e.what = Event::Joined, e.at = at, e.to = e.from = s.id, e.n = ++s.wish.round;
    post(std::move(e));
}
void Air::join(int id, const std::string& name, const std::string& word, double t, double takes) {
    Station& s = station(id);
    s.tunes = true, s.apart = false;
    s.is = Member(), s.is.link = Link::Seeks, s.is.since = t;
    if (s.wish.name != name || s.wish.word != word) s.vain = Link::Off;
    s.wish.name = name, s.wish.word = word, s.wish.on = true;
    seek(s, t + (takes >= 0.0 ? takes : s.voice.joins));
}
void Air::leave(int id, double t) {
    Station& s = station(id);
    if (s.is.link == Link::On) say({t, id, s.is.cell, 'L', 0, 0, {}, 0});
    s.wish.on = false, ++s.wish.round, s.is = Member(), s.is.since = t, s.apart = true;
}
void Air::joined(Station& s, double t) {
    Station* best = nullptr;
    for (const auto& [id, c] : stations_)
        if (id != s.id && c->on && !c->cell.empty() && c->cell == s.wish.name && c->open <= t && dbm(s.id, id) >= kHearing && (!best || dbm(s.id, id) > dbm(s.id, best->id))) best = c.get();
    s.is.since = t;
    if (!best || (!best->word.empty() && best->word != s.wish.word) || static_cast<int>(guests(best->id).size()) >= best->most) {
        s.is.link = s.vain = best && !best->word.empty() && best->word != s.wish.word ? Link::WrongWord : Link::NoSuchName;
        return s.wish.again ? seek(s, t + kAgain) : void();
    }
    s.is.cell = best->id, s.is.link = Link::On, s.vain = Link::Off;
    if (s.fixed) {
        s.is.ip = s.fixed;
        return say({t, s.id, best->id, 'J', 0, 0, addressText(s.is.ip), 0});
    }
    Address& a = best->leases[s.id];
    if (!a) {
        const auto taken = [&](Address x) { return std::any_of(best->leases.begin(), best->leases.end(), [x](const auto& l) { return l.second == x; }); };
        Address    x     = best->base + (best->router ? static_cast<Address>(s.number > 0 ? s.number : 200) : 2u);
        while (taken(x) || x == best->base + static_cast<Address>(best->mine)) ++x;
        a = x;
    }
    s.is.ip = a;
    say({t, s.id, best->id, 'J', 0, 0, addressText(a), 0});
}
void Air::lose(Station& s, double t) {
    say({t, s.id, s.is.cell, 'L', 0, 0, {}, 0});
    s.is.link = Link::Lost, s.is.since = t;
    if (s.wish.again) seek(s, t + kAgain);
}
void Air::check(double t) {
    for (const auto& [id, s] : stations_) {
        const Station* const c = s->is.link == Link::On ? find(s->is.cell) : nullptr;
        if (s->is.link == Link::On && (!c || !c->on || c->cell != s->wish.name || (!c->word.empty() && c->word != s->wish.word) || dbm(id, c->id) < kHearing)) lose(*s, t);
        if (!s->homely || !s->on || !s->tunes || s->apart) continue;
        const Station* best = nullptr;  // (its system knows every router's password)
        for (const auto& [k, r] : stations_)
            if (r->router && r->on && !r->cell.empty() && (!best || dbm(id, k) > dbm(id, best->id))) best = r.get();
        if (best && (!s->wish.on || s->wish.name != best->cell || s->wish.word != best->word)) join(id, best->cell, best->word, t, 0.0);
    }
}
void Air::opens(int id, const std::string& name, const std::string& word, Address own, double t) {
    Station&      s    = station(id);
    const Address base = own & 0xFFFFFF00u;
    if (s.base != base) s.leases.clear();
    s.cell = name, s.word = word, s.base = base, s.mine = own & 255 ? static_cast<int>(own & 255) : 1, s.open = t;
    s.tunes = s.tunes || !name.empty();
    check(t);
}
void Air::fix(int id, Address a) {
    Station& s = station(id);
    s.fixed    = a;
    if (a && s.is.link == Link::On) s.is.ip = a;
}
void Air::serves(int id, bool on, double t) {
    Station& s = station(id);
    if (s.broker == on) return;
    s.broker = on;
    std::vector<int> all;
    for (const auto& [k, e] : ends_)
        if (e.id == id && e.served) all.push_back(k);
    for (int k : all) {
        const End& e = ends_[k];
        Event      x;
        x.what = Event::Reset, x.at = t + kLag, x.to = e.station, x.from = id, x.end = e.other;
        post(std::move(x)), drop(k);
    }
    for (auto k = kept_.begin(); k != kept_.end();) k = k->first.first == id ? kept_.erase(k) : std::next(k);
}
std::vector<Air::Found> Air::around(int id) const {
    std::vector<Found> r;
    for (const auto& [k, s] : stations_)
        if (k != id && s->on && !s->cell.empty() && !s->hidden && dbm(id, k) >= kHearing) r.push_back({s->cell, k, dbm(id, k), s->word.empty()});
    std::stable_sort(r.begin(), r.end(), [](const Found& a, const Found& b) { return a.dbm > b.dbm; });
    return r;
}
std::vector<int> Air::guests(int id) const {
    std::vector<int> r;
    for (const auto& [k, s] : stations_)
        if (s->is.cell == id && s->is.link == Link::On) r.push_back(k);
    return r;
}
Address Air::addressIn(int id) const {
    const Station* const s = find(id);
    return s && s->is.link == Link::On ? s->is.ip : 0;
}
Address Air::ownAddress(int id) const {
    const Station* const s = find(id);
    return s && !s->cell.empty() ? s->base + static_cast<Address>(s->mine) : 0;
}
int Air::channelOf(int id) const {
    const Station* const s = find(id);
    if (!s) return 1;
    if (s->is.link == Link::On && s->is.cell != id) return channelOf(s->is.cell);
    return s->router ? 1 + 5 * (id % 3) : s->channel;  // (1, 6 or 11: they do not disturb each other)
}
std::uint64_t Air::macOf(int id) const {
    const Station* const s = find(id);
    return !s ? 0 : s->alias ? s->alias : s->mac;
}
Air::Station* Air::at(const Station& from, Address a) {
    if (a >> 24 == 127 || (from.is.link == Link::On && a == from.is.ip) || (!from.cell.empty() && a == ownAddress(from.id))) return stations_[from.id].get();
    for (const int c : {from.is.link == Link::On ? from.is.cell : 0, from.cell.empty() ? 0 : from.id}) {
        const Station* const net = c ? find(c) : nullptr;
        if (!net || (c != from.id && (from.is.ip & 0xFFFFFF00u) != net->base)) continue;  // (one with an address of another network talks to nobody)
        if (a == net->base + static_cast<Address>(net->mine) || (a == kOutside && net->router)) return stations_[c].get();
        for (int g : guests(c))
            if (find(g)->is.ip == a) return stations_[g].get();
    }
    return nullptr;
}
Address Air::addressFor(const Station& s, const Station& b) const {
    if (s.id == b.id) return kSelf;
    const Address own = s.base + static_cast<Address>(s.mine);
    if (b.is.link == Link::On && b.is.cell == s.id) return own;  // (b is a guest of s)
    return s.is.link == Link::On ? s.is.ip : own;
}

// ---- Time ------------------------------------------------------------------------------------------------------------------------------------------
double Air::horizon(int id) const {
    double t = kEver;
    for (const auto& [k, s] : stations_) {
        if (k == id) continue;
        t = std::min(t, s->comes);
        if (s->on && s->clock) t = std::min(t, s->clock());
    }
    return t < kEver ? t + kLag : kEver;
}
bool Air::reach(int id, double t) {
    for (double was = -1.0;;) {
        const double h = horizon(id);
        settle(id, std::min(t, h));
        if (h >= t) return true;
        if (h <= was) return false;
        was = h;
    }
}
void Air::post(Event e) {
    const auto there = stations_.find(e.to);
    if (there == stations_.end()) return;
    Station& s = *there->second;
    e.count    = ++count_;
    auto i     = s.in.end();
    while (i != s.in.begin() && std::prev(i)->at > e.at) --i;
    s.in.insert(i, std::move(e));
    s.comes = s.in.front().at;
}
bool Air::next(int id, double t) {
    for (double was = -1.0;;) {
        const double h = horizon(id);
        if (settle(id, std::min(t, h), true)) return true;
        if (h >= t || h <= was) return false;
        was = h;
    }
}
double Air::soonest() const {
    double t = kEver;
    for (const auto& [id, s] : stations_) t = std::min(t, s->comes);
    return t;
}
double Air::longest() const {
    int many = 0;
    for (const auto& [id, s] : stations_) many += s->on && s->talks;
    return many > 1 ? kLag : kEver;
}
bool Air::settle(int me, double t, bool one) {
    for (;;) {
        Station* first = nullptr;
        for (const auto& [id, s] : stations_) {
            if (s->comes >= kEver || (first && (first->comes < s->comes || (first->comes == s->comes && first->in.front().count < s->in.front().count)))) continue;
            // (Another one's: up to where its program is, if it is certain by then that nothing earlier comes, but not far into the future.)
            if (s->comes <= (id == me ? t : std::min({s->on && s->clock ? s->clock() : kEver, horizon(id), t + kLag}))) first = s.get();
        }
        if (!first) return false;
        const int   who = first->id;
        const Event e   = std::move(first->in.front());
        first->in.pop_front(), first->comes = first->in.empty() ? kEver : first->in.front().at;
        carry(e);
        if (one && who == me) return true;
    }
}

// ---- The way through the air ---------------------------------------------------------------------------------------------------------------------
double Air::nod(const Station& a, const Station& b) const { return a.id == b.id ? 3e-5 : std::max(1.01 * kLag, 0.5 * (a.voice.delay + b.voice.delay)); }
double Air::wayTo(Station& a, const Station& b, size_t bytes, double t, bool stream) {
    if (a.id == b.id) return t + 5e-5 + static_cast<double>(bytes) / 4e8;  // (it does not leave the computer)
    if (!reaches(a, b)) return kEver;
    double rate = std::min(a.voice.rate, b.voice.rate), lost = 0.0;
    for (const Station* m : {static_cast<const Station*>(&a), &b}) {  // each one's way to the router, or to the one whose network it is
        if (m->is.link != Link::On || (m->is.cell != a.id && m->is.cell != b.id && a.is.cell != b.is.cell)) continue;
        const double s = dbm(m->id, m->is.cell);
        rate = std::min(rate, speedAt(s)), lost = std::max(lost, lostAt(s));
    }
    const double frames = std::ceil(static_cast<double>(std::max<size_t>(1, bytes)) / static_cast<double>(kFrame)), begins = std::max(t, a.busy);
    a.busy = begins + 6e-5 * frames + static_cast<double>(bytes) / rate, a.spoke = a.busy;
    if (a.sends) a.sends(begins, a.busy);
    // A frame that is lost is sent again, up to seven times. After that a stream takes it up once more after a while; a datagram is gone.
    double          late  = 0.0;
    const long long which = count_ + 1;
    for (int again = 0, k = 1; chance(which, k) < lost; ++k) {
        late += 1.5e-3 * (1.0 + again);
        if (++again < 8) continue;
        if (!stream || late > 20.0) return kEver;
        late += 0.2, again = 0;
    }
    return a.busy + std::max(1.01 * kLag, a.voice.delay + b.voice.delay + 4e-4 * chance(which, 0) - 3e-4 * std::log(1.0 - 0.99 * chance(which, -1))) + late;
}

// ---- What has come ---------------------------------------------------------------------------------------------------------------------------
void Air::carry(const Event& e) {
    const auto there = stations_.find(e.to);
    if (there == stations_.end()) return;
    Station&   s   = *there->second;
    const bool own = e.from == e.to;
    Event      back;
    back.to = e.from, back.from = e.to, back.end = e.other, back.other = e.end;
    if (!own && !s.on) {  // nobody is there: whoever waits for an answer gives up some time
        if (e.what == Event::Bytes || e.what == Event::End) back.what = Event::Reset, back.at = e.at + 20.0, post(std::move(back));
        return;
    }
    if (!own && s.voice.dozes && !e.woken && s.is.link == Link::On && e.what != Event::Radio && e.at - s.spoke > s.voice.awake) {
        Event late = e;
        late.at = (std::floor(e.at / kBeacon) + 1.0) * kBeacon + 1e-6 * (s.id % 100), late.woken = true;
        return post(std::move(late));
    }
    if (!own) s.spoke = std::max(s.spoke, e.at);
    const Station* const f    = find(e.from);
    const double         ack  = f ? nod(s, *f) : 1e-3;
    End* const           m    = end(e.end);
    const auto           wake = [&s, &e] { if (s.wakes) s.wakes(e.at); };
    switch (e.what) {
        case Event::Joined:
            if (s.on && s.wish.on && s.wish.round == e.n && s.is.link != Link::On) joined(s, e.at), wake();
            return;
        case Event::Call: {
            End* const caller = end(e.other);
            if (!caller || caller->way != Way::Waits || !f) return;
            End*   door = nullptr;
            size_t many = 0;
            bool   shy  = false;  // somebody listens there, but only to the computer itself
            for (auto& [k, q] : ends_) {
                if (q.id != s.id) continue;
                many += !q.closed && !q.served;
                if (!q.listens || q.here.port != e.here.port || q.since > e.at) continue;
                if (q.here.at == kEverywhere || q.here.at == e.here.at) door = &q;
                else shy = shy || q.here.at == kSelf;
            }
            if (door && (door->callers.size() >= door->most || many >= s.voice.ends)) {  // it is too busy: the caller asks again after a while
                Event again = e;
                again.at += 1.0;
                return post(std::move(again));
            }
            const bool serves = !door && s.broker && e.here.port == 1883;
            back.what = Event::Answer, back.at = e.at + ack, back.other = -1;
            if (door || serves) {
                const int k = ++newest_;
                End&      n = ends_[k];
                n.id = s.id, n.way = Way::On, n.here = e.here, n.there = e.there, n.other = e.other, n.station = e.from, n.since = n.heard = e.at, n.served = serves;
                n.talk = caller->talk, n.port = e.here.port, n.room = serves ? 262144 : s.voice.room, n.window = f->voice.room;
                back.other = k, back.n = 1;
                if (door) door->callers.push_back(k);
            }
            say({e.at, e.from, e.to, back.n ? 'C' : 'R', e.here.port, caller->talk, back.n || !shy ? "" : addressText(kSelf), 0});
            post(std::move(back));
            if (door) wake();
            return;
        }
        case Event::Answer:
            if (!m || m->way != Way::Waits) {
                if (e.n == 1) back.what = Event::Reset, back.at = e.at + ack, post(std::move(back));
                return;
            }
            m->way = e.n == 1 ? Way::On : e.n == 0 ? Way::Refused : Way::Nobody, m->since = e.at;
            if (e.n < 0) say({e.at, m->id, 0, 'R', m->there.port, m->talk, addressText(m->there.at), 0});
            if (e.n == 1) m->other = e.other, m->station = e.from, m->window = f ? f->voice.room : kFrame, push(e.end, e.at);
            return wake();
        case Event::Bytes:
            if (!m || m->closed || m->way != Way::On) {
                back.what = Event::Reset, back.at = e.at + ack;
                return post(std::move(back));
            }
            m->held += e.bytes.size(), m->in.push_back(e.bytes);
            back.what = Event::Got, back.at = e.at + ack, back.n = static_cast<long long>(e.bytes.size()), post(std::move(back));
            if (m->served) return serve(e.end, e.at);
            return wake();
        case Event::Got:
            if (m) m->room += static_cast<size_t>(e.n), wake();
            return;
        case Event::Room:
            if (m) m->window += static_cast<size_t>(e.n), push(e.end, e.at);
            return;
        case Event::End:
            if (!m) return;
            m->ended = true;
            if (m->served) return gone(e.end, e.at), close(e.end, e.at);
            return wake();
        case Event::Reset:
            if (!m) return;
            if (m->served) return gone(e.end, e.at), drop(e.end);
            if (m->closed) return drop(e.end);
            m->way = Way::Broken, m->out.clear(), m->since = e.at;
            return wake();
        case Event::Datagram:
            if (s.router && e.here.port == 123) return tellTime(e);
            for (auto& [k, q] : ends_) {
                if (q.stream || q.id != s.id || q.here.port != e.here.port || q.parcels.size() >= s.voice.parcels) continue;
                if (q.there.port && (q.there.port != e.there.port || q.there.at != e.there.at)) continue;  // (it wants to hear one only)
                q.parcels.push_back({e.at, e.there, e.bytes});
                return wake();
            }
            return;
        case Event::Name:
            back.what = Event::Named, back.n = e.n, back.bytes = e.bytes, back.here.at = named(s, e.bytes);
            back.at = e.at + ack + (back.here.at == kOutside ? 0.024 : back.here.at || e.bytes.size() < 6 || e.bytes.compare(e.bytes.size() - 6, 6, ".local") != 0 ? 0.002 : 4.5);
            return post(std::move(back));
        case Event::Named: {
            const auto q = questions_.find(static_cast<int>(e.n));
            if (!e.here.at && !own) say({e.at, e.from, s.id, 'X', 53, 0, e.bytes, e.bytes.size()});
            if (q != questions_.end() && !q->second.done) q->second.done = true, q->second.a = e.here.at, wake();
            return;
        }
        case Event::Ping: back.what = Event::Pong, back.n = e.n, back.at = e.at + ack; return post(std::move(back));
        case Event::Pong: {
            const auto q = questions_.find(static_cast<int>(e.n));
            if (q != questions_.end() && !q->second.done) q->second.done = true, q->second.took = own ? -1.0 : e.at - q->second.at, wake();
            return;
        }
        case Event::Radio:
            if (const auto h = hearkens_.find(s.id); h == hearkens_.end() || !h->second) return;
            now_[s.id].push_back({e.at, dbm(e.from, s.id), e.mac, static_cast<std::uint64_t>(e.n), e.bytes});
            if (now_[s.id].size() > 40) now_[s.id].pop_front();
            return wake();
        case Event::Radioed:
            sent_[s.id].push_back({e.mac, e.n != 0});
            if (sent_[s.id].size() > 100) sent_[s.id].pop_front();
            return wake();
        case Event::Again:
            if (m && e.n == 1) {  // has this guest of the broker been silent for too long?
                if (m->alive <= 0.0) return;
                if (e.at - m->heard >= m->alive - 1e-6) return gone(e.end, e.at), close(e.end, e.at);
                Event later = e;
                later.at = m->heard + m->alive;
                return post(std::move(later));
            }
            if (m) m->later = false, push(e.end, e.at);
            return;
    }
}

// ---- Conversations ---------------------------------------------------------------------------------------------------------------------------
Air::End* Air::end(int k) {
    const auto e = ends_.find(k);
    return e == ends_.end() ? nullptr : &e->second;
}
const Air::End* Air::end(int k) const {
    const auto e = ends_.find(k);
    return e == ends_.end() ? nullptr : &e->second;
}
int Air::open(int id, bool stream) {
    const Station& s    = station(id);
    size_t         many = 0;
    for (const auto& [k, e] : ends_) many += e.id == id && !e.closed && !e.served;
    if (many >= s.voice.ends) return -1;
    End& e = ends_[++newest_];
    e.id = id, e.stream = stream, e.room = s.voice.room, e.talk = newest_;
    return newest_;
}
int Air::freePort(int id) {
    for (;;) {
        const int p     = 49152 + ports_++ % 16000;
        bool      taken = false;
        for (const auto& [k, e] : ends_) taken = taken || (e.id == id && e.here.port == p);
        if (!taken) return p;
    }
}
bool Air::bind(int k, Door here) {
    End* const m = end(k);
    if (!m) return false;
    for (const auto& [j, e] : ends_)
        if (j != k && e.id == m->id && e.stream == m->stream && here.port && e.here.port == here.port && (!e.stream || e.listens) && (e.here.at == here.at || !e.here.at || !here.at)) return false;
    m->here = here;
    if (!here.port) m->here.port = freePort(m->id);
    return true;
}
bool Air::listen(int k, size_t callers, double t) {
    End* const m = end(k);
    if (!m || !m->stream || m->way != Way::Waits) return false;
    if (!m->here.port) m->here.port = freePort(m->id);
    if (!m->listens) m->since = t;
    m->listens = true, m->most = std::max<size_t>(1, callers);
    return true;
}
bool Air::listens(int k) const { return end(k) && end(k)->listens; }
bool Air::streams(int k) const { return end(k) && end(k)->stream; }
bool Air::speaks(int k) const { return end(k) && !end(k)->shut; }
void Air::call(int k, Door there, double t) {
    End* const m = end(k);
    if (!m) return;
    Station& s = station(m->id);
    if (!m->here.port) m->here.port = freePort(m->id);
    m->there = there, m->port = there.port, m->way = Way::Waits;
    Station* const to = at(s, there.at);
    if (to) m->station = to->id, m->here.at = m->here.at ? m->here.at : to->id == s.id ? there.at : addressFor(s, *to);
    Event e;
    e.what = Event::Answer, e.at = t + s.voice.gives, e.to = e.from = s.id, e.end = k, e.n = -1;
    post(e);  // (if nobody answers)
    const double arrives = to ? wayTo(s, *to, 60, t, true) : kEver;
    if (arrives >= kEver) return;
    Event c;
    c.what = Event::Call, c.at = arrives, c.to = to->id, c.from = s.id, c.other = k, c.here = there, c.there = m->here;
    post(std::move(c));
}
Air::Way Air::way(int k) const { return end(k) ? end(k)->way : Way::Broken; }
int      Air::accept(int k) {
    End* const m = end(k);
    while (m && !m->callers.empty()) {
        const int c = m->callers.front();
        m->callers.pop_front();
        if (end(c)) return c;
    }
    return -1;
}
size_t Air::put(int k, const char* p, size_t n, double t) {
    End* const m = end(k);
    if (!m || m->way != Way::On || m->shut) return 0;
    n = std::min(n, m->room);
    if (!n) return 0;
    m->room -= n, m->out.append(p, n);
    say({t, m->id, m->station, 'T', m->port, m->talk, std::string(p, std::min(n, kKept)), n}, true);
    push(k, t);
    return n;
}
// Sends what the other side has room for.
void Air::push(int k, double t) {
    End* const m = end(k);
    if (!m || m->way != Way::On || m->fin || m->later) return;
    const auto a = stations_.find(m->id), b = stations_.find(m->station);
    if (a == stations_.end()) return;
    size_t done = 0;
    while (done < m->out.size()) {
        const size_t n = std::min({m->out.size() - done, m->window, kPiece});
        if (!n) break;
        const double arrives = b == stations_.end() ? kEver : wayTo(*a->second, *b->second, n, t, true);
        Event        e;
        e.from = m->id;
        if (arrives >= kEver) {  // out of reach: it is tried again, for half a minute
            e.what = ++m->tries > 60 ? Event::Reset : Event::Again, e.at = t + 0.5, e.to = m->id, e.end = k, m->later = true;
            post(std::move(e));
            break;
        }
        m->tries = 0, m->last = std::max(arrives, m->last), m->window -= n;
        e.what = Event::Bytes, e.at = m->last, e.to = m->station, e.end = m->other, e.other = k, e.bytes = m->out.substr(done, n);
        post(std::move(e));
        done += n;
    }
    m->out.erase(0, done);
    if (m->out.empty() && m->shut) finish(k, t);
}
void Air::finish(int k, double t) {  // the last word
    End&       m = *end(k);
    const auto a = stations_.find(m.id), b = stations_.find(m.station);
    if (a != stations_.end() && b != stations_.end()) {
        const double arrives = wayTo(*a->second, *b->second, 0, t, true);
        Event        e;
        e.what = Event::End, e.at = std::max(arrives < kEver ? arrives : t + 1.0, m.last), e.to = m.station, e.from = m.id, e.end = m.other, e.other = k;
        post(std::move(e));
    }
    m.fin = true;
    if (m.closed) drop(k);
}
size_t Air::get(int k, char* p, size_t most, double t, bool look) {
    End* const m = end(k);
    if (!m || !m->stream) return 0;
    size_t n = 0, used = m->used;
    for (size_t i = 0; i < m->in.size() && n < most; ++i) {
        const size_t some = std::min(most - n, m->in[i].size() - used);
        std::memcpy(p + n, m->in[i].data() + used, some);
        n += some, used = 0;
    }
    if (look || !n) return n;
    for (size_t left = n; left > 0;) {
        const size_t some = std::min(left, m->in.front().size() - m->used);
        left -= some, m->used += some;
        if (m->used == m->in.front().size()) m->in.pop_front(), m->used = 0;
    }
    m->held -= n, m->fetched += n;
    const Station *const a = find(m->id), *const b = find(m->station);
    if (a && b && (m->held == 0 || m->fetched >= a->voice.room / 2)) {
        Event e;
        e.what = Event::Room, e.at = t + nod(*a, *b), e.to = m->station, e.from = m->id, e.end = m->other, e.other = k, e.n = static_cast<long long>(m->fetched);
        m->fetched = 0;
        post(std::move(e));
    }
    return n;
}
size_t Air::waits(int k) const {
    const End* const m = end(k);
    return !m ? 0 : m->listens ? m->callers.size() : m->stream ? m->held : m->parcels.size();
}
size_t Air::room(int k) const { return end(k) && end(k)->way == Way::On && !end(k)->shut ? end(k)->room : 0; }
bool   Air::over(int k) const { return end(k) && end(k)->ended && end(k)->held == 0; }
void   Air::shut(int k, double t) {
    End* const m = end(k);
    if (!m || m->way != Way::On || m->shut) return;
    m->shut = true;
    if (m->out.empty()) finish(k, t);
}
void Air::close(int k, double t) {
    End* const m = end(k);
    if (!m || m->closed) return;
    if (m->listens) {
        const std::deque<int> callers = m->callers;
        for (int c : callers) close(c, t);
        return drop(k);
    }
    if (!m->stream || m->way != Way::On) return drop(k);
    if (m->held > 0) {  // something is left that nobody will fetch: the other side is told so
        const Station *const a = find(m->id), *const b = find(m->station);
        if (a && b) {
            Event e;
            e.what = Event::Reset, e.at = std::max(t + nod(*a, *b), m->last), e.to = m->station, e.from = m->id, e.end = m->other;
            post(std::move(e));
        }
        return drop(k);
    }
    if (m->fin) return drop(k);
    m->closed = m->shut = true;
    if (m->out.empty()) finish(k, t);
}
void Air::hears(int k, Door from) {
    if (End* const m = end(k)) m->there = from;
}
void Air::send(int k, Door to, const std::string& bytes, double t) {
    End* const m = end(k);
    if (!m || m->stream) return;
    Station& s = station(m->id);
    if (!m->here.port) m->here.port = freePort(m->id);
    const bool       all = to.at == kEveryone || (to.at & 255) == 255 || to.at >> 28 == 14;  // (a group is everybody in the network, too)
    std::vector<int> who;
    if (all) {
        for (const int c : {s.is.link == Link::On ? s.is.cell : 0, s.cell.empty() ? 0 : s.id}) {
            if (!c) continue;
            if (c != s.id) who.push_back(c);
            for (int g : guests(c))
                if (g != s.id) who.push_back(g);
        }
    } else if (const Station* const b = at(s, to.at)) {
        who.push_back(b->id);
    }
    say({t, s.id, all || who.empty() ? 0 : who[0], 'U', to.port, m->talk, bytes.substr(0, kKept), bytes.size()});
    const double before = s.busy;
    for (int w : who) {
        s.busy = before;  // (it is sent once, for all of them)
        const double arrives = wayTo(s, *stations_[w], bytes.size(), t, false);
        if (arrives >= kEver) continue;
        Event e;
        e.what = Event::Datagram, e.at = arrives, e.to = w, e.from = s.id, e.other = k, e.here = to, e.there = {addressFor(s, *stations_[w]), m->here.port}, e.bytes = bytes;
        post(std::move(e));
    }
}
bool Air::take(int k, Parcel& p, bool look) {
    End* const m = end(k);
    if (!m || m->parcels.empty()) return false;
    p = m->parcels.front();
    if (!look) m->parcels.pop_front();
    return true;
}
Door             Air::here(int k) const { return end(k) ? end(k)->here : Door(); }
Door             Air::there(int k) const { return end(k) ? end(k)->there : Door(); }
std::vector<int> Air::listening(int id) const {
    std::vector<int> r;
    for (const auto& [k, e] : ends_)
        if (e.id == id && e.listens) r.push_back(e.here.port);
    if (const Station* const s = find(id); s && s->broker && s->on) r.push_back(1883);
    std::sort(r.begin(), r.end());
    r.erase(std::unique(r.begin(), r.end()), r.end());
    return r;
}

// ---- Questions -------------------------------------------------------------------------------------------------------------------------------
int Air::ask(int id, const std::string& name, double t) {
    Station&  s = station(id);
    const int k = ++newest_;
    Question& q = questions_[k];
    q.at        = t;
    std::string low = lower(name);
    if (!low.empty() && low.back() == '.') low.pop_back();
    if (addressOf(low, q.a)) return q.done = true, k;
    if (low == "localhost") return q.a = kSelf, q.done = true, k;
    if (low == lower(s.name)) return q.a = kSelf + 0x100, q.done = true, k;  // (127.0.1.1, as a Raspberry Pi's list of names says)
    const Station* const c = s.is.link == Link::On ? find(s.is.cell) : nullptr;
    if (!c) return q.done = true, k;
    say({t, id, c->id, 'N', 53, 0, low, low.size()});
    const double arrives = wayTo(s, *c, 60, t, true);
    Event        e;
    if (arrives >= kEver) e.what = Event::Named, e.at = t + 5.0, e.to = e.from = id, e.n = k;
    else e.what = Event::Name, e.at = arrives, e.to = c->id, e.from = id, e.n = k, e.bytes = low;
    post(std::move(e));
    return k;
}
bool Air::told(int question, Address& a) {
    const auto q = questions_.find(question);
    if (q == questions_.end()) return a = 0, true;
    if (!q->second.done) return false;
    return a = q->second.a, questions_.erase(q), true;
}
int Air::ping(int id, Address to, double t) {
    Station&  s = station(id);
    const int k = ++newest_;
    Question& q = questions_[k];
    q.at        = t;
    Station* const b = at(s, to);
    if (b && b->id == id) return q.done = true, q.took = 5e-5, k;
    Event e;
    e.what = Event::Pong, e.at = t + 1.0, e.to = e.from = id, e.n = k;
    post(e);  // (if nobody answers)
    const double arrives = b ? wayTo(s, *b, 64, t, false) : kEver;
    if (arrives >= kEver) return k;
    e.what = Event::Ping, e.at = arrives, e.to = b->id;
    post(std::move(e));
    return k;
}
bool Air::pinged(int question, double& took) {
    const auto q = questions_.find(question);
    if (q == questions_.end()) return took = -1.0, true;
    if (!q->second.done) return false;
    return took = q->second.took, questions_.erase(q), true;
}

// ---- ESP-NOW ------------------------------------------------------------------------------------------------------------------------------------
void Air::hearkens(int id, bool on) { hearkens_[id] = on, station(id).tunes = station(id).tunes || on; }
void Air::shout(int id, std::uint64_t to, const std::string& bytes, double t) {
    Station&     s      = station(id);
    const bool   all    = to == kAllMacs;
    const double begins = std::max(t, s.busy), over = begins + 3e-4 + static_cast<double>(bytes.size() + 60) * 8e-6;  // (at 1 Mbit/s)
    bool         well   = all;
    int          one    = 0;
    s.busy = s.spoke = over, s.tunes = true;
    if (s.sends) s.sends(begins, over);
    for (const auto& [k, b] : stations_) {
        if (k == id || !b->on || b->router || (!all && macOf(k) != to) || dbm(id, k) < kHearing || channelOf(id) != channelOf(k)) continue;
        const double    lost  = lostAt(dbm(id, k));
        const long long which = count_ + 1;
        int             tries = 0;
        while (tries < (all ? 1 : 8) && chance(which, 100 + tries) < lost) ++tries;
        const auto h = hearkens_.find(k);
        if (tries == (all ? 1 : 8) || h == hearkens_.end() || !h->second) continue;
        one = k, well = true;
        Event e;
        e.what = Event::Radio, e.at = over + 1.2 * kLag + 2e-3 * tries, e.to = k, e.from = id, e.mac = macOf(id), e.n = static_cast<long long>(to), e.bytes = bytes;
        post(std::move(e));
    }
    say({t, id, all ? 0 : one, 'E', 0, 0, bytes.substr(0, kKept), bytes.size()});
    Event e;
    e.what = Event::Radioed, e.at = over + (well ? 1.5e-3 : 2e-2), e.to = e.from = id, e.mac = to, e.n = well;
    post(std::move(e));
}
bool Air::heard(int id, Now& n, bool look) {
    std::deque<Now>& q = now_[id];
    if (q.empty()) return false;
    n = q.front();
    if (!look) q.pop_front();
    return true;
}
bool Air::sent(int id, Sent& s) {
    std::deque<Sent>& q = sent_[id];
    if (q.empty()) return false;
    return s = q.front(), q.pop_front(), true;
}

// ---- What was said -----------------------------------------------------------------------------------------------------------------------------
void Air::say(Saying s, bool goesOn) {
    ++saidInAll_;
    if (s.kind != 'E') {  // in the network that both are in
        const Station *const a = find(s.from), *const b = find(s.to);
        const auto           in = [](const Station* q, int cell) { return !q || q->is.cell == cell || (q->id == cell && !q->cell.empty()); };
        for (int cell : {a ? a->is.cell : 0, b ? b->is.cell : 0, s.from, s.to})
            if (cell && !s.cell && in(a, cell) && in(b, cell)) s.cell = cell;
    }
    // What one side says at a stretch is one saying; an MQTT message is one for itself.
    for (size_t k = said_.size(); goesOn && k-- > 0 && k + 12 > said_.size();) {
        Saying& w = said_[k];
        if (w.talk != s.talk || w.kind == 'C') continue;
        if (w.from != s.from || s.at - w.at > 0.5) break;
        if (w.port == 1883) {
            size_t n = 0;
            for (size_t one = 1; one > 0 && n < w.bytes.size(); n += one) one = mqttLength(w.bytes, n);
            if (n == w.size) break;
        }
        if (w.bytes.size() < kKept) w.bytes.append(s.bytes, 0, kKept - w.bytes.size());
        w.size += s.size, w.last = s.at;
        return;
    }
    s.last = s.at;
    said_.push_back(std::move(s));
    if (said_.size() > 400) said_.pop_front();
}

}  // namespace ckt
