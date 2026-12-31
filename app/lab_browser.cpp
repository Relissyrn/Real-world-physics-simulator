// app/lab_browser.cpp - this computer's browser in the network of the circuit lab: real sockets at one end, the lab's at the other.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <windows.h>

#include "lab_browser.hpp"

#include <algorithm>
#ifdef _MSC_VER
#pragma comment(lib, "ws2_32.lib")
#endif

namespace dpapp {

namespace {

constexpr std::uintptr_t kNone = static_cast<std::uintptr_t>(INVALID_SOCKET);
constexpr size_t         kMost = 1 << 20;  // bytes that wait on their way, each way

double clockNow() { return static_cast<double>(GetTickCount64()) * 1e-3; }

// Winsock, once for as long as the program runs.
bool ready() {
    static const bool fine = [] {
        WSADATA about;
        return WSAStartup(MAKEWORD(2, 2), &about) == 0;
    }();
    return fine;
}

// The address of this computer that stands for one of the lab: 127.168.1.141 for 192.168.1.141. (10.0.0.1 would be 127.0.0.1, where this
// computer's own programs live: that becomes 127.10.0.1.)
ckt::Address standsFor(ckt::Address a) {
    const ckt::Address last = a & 0xFFFFFFu;
    return 127u << 24 | (last >> 16 ? last : (a >> 24) << 16 | last);
}

void hang(std::uintptr_t s, bool rude) {
    if (s == kNone) return;
    if (rude) {
        const linger now{1, 0};
        ::setsockopt(static_cast<SOCKET>(s), SOL_SOCKET, SO_LINGER, reinterpret_cast<const char*>(&now), sizeof now);
    }
    ::closesocket(static_cast<SOCKET>(s));
}

void neverWait(SOCKET s) {
    u_long yes = 1;
    ::ioctlsocket(s, static_cast<long>(FIONBIO), &yes);
}

// A socket that listens there, and at which port it does.
std::uintptr_t listenAt(ckt::Address at, int wanted, int& port) {
    port = 0;
    if (!ready()) return kNone;
    for (const int p : {wanted, 0}) {  // (a port that somebody else has here: any other one)
        const SOCKET s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s == INVALID_SOCKET) return kNone;
        const BOOL alone = TRUE;
        ::setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&alone), sizeof alone);
        sockaddr_in a{};
        a.sin_family      = AF_INET;
        a.sin_port        = ::htons(static_cast<u_short>(p));
        a.sin_addr.s_addr = ::htonl(at);
        int size          = sizeof a;
        if (::bind(s, reinterpret_cast<const sockaddr*>(&a), sizeof a) == 0 && ::listen(s, 64) == 0 && ::getsockname(s, reinterpret_cast<sockaddr*>(&a), &size) == 0) {
            neverWait(s);
            port = ::ntohs(a.sin_port);
            return static_cast<std::uintptr_t>(s);
        }
        ::closesocket(s);
    }
    return kNone;
}

ckt::Address addressOf(const ckt::Air& air, int cell, int id) { return id == cell ? air.ownAddress(id) : air.addressIn(id); }

std::string webAddress(ckt::Address at, int port) { return "http://" + ckt::addressText(standsFor(at)) + (port == 80 ? "" : ":" + std::to_string(port)) + "/"; }

}  // namespace

int Browser::portOf(const ckt::Air& air, int board) {
    const std::vector<int> all = air.listening(board);
    for (const int p : {80, 5000, 8080, 8000, 8888, 3000, 81, 443})  // (where pages usually are; a camera's stream is at 81, beside its page at 80)
        if (std::find(all.begin(), all.end(), p) != all.end()) return p;
    for (const int p : all)
        if (p != 1883 && p != 21 && p != 22 && p != 23) return p;
    return 0;
}

std::string Browser::page(ckt::Live& live, int board, std::string& error) {
    const ckt::Air&                air = live.air();
    const ckt::Air::Station* const s   = air.find(board);
    if (!s || !s->on || !portOf(air, board)) return error = "There is no page: the board does not answer at any port", "";
    if (!ready()) return error = "Windows does not let the lab use its network", "";
    const bool in = s->is.link == ckt::Air::Link::On;
    if (!(on() && ((in && s->is.cell == cell_) || board == cell_))) {
        const int cell = in ? s->is.cell : board;
        if (on()) leave(&live);
        cell_ = cell, until_ = seen_ = live.time();
    }
    before(live, 0.0);
    const std::string where = address(air, board);
    if (where.empty()) error = "Another program of this computer is at that address";
    return where;
}

std::string Browser::address(const ckt::Air& air, int board) const {
    const int          port = portOf(air, board);
    const ckt::Address at   = on() && port ? addressOf(air, cell_, board) : 0;
    const auto         d    = doors_.find({at, port});
    return !at || d == doors_.end() || !d->second.port ? "" : webAddress(at, d->second.port);
}

bool Browser::asked() const {
    fd_set who;
    FD_ZERO(&who);
    for (const auto& [at, d] : doors_)
        if (d.s != kNone && who.fd_count < FD_SETSIZE) who.fd_array[who.fd_count++] = static_cast<SOCKET>(d.s);
    timeval no{0, 0};
    return who.fd_count > 0 && ::select(0, &who, nullptr, nullptr, &no) > 0;
}

// It listens for all that can be called in this network, at the ports at which they answer now.
void Browser::doors(const ckt::Air& air) {
    std::map<std::pair<ckt::Address, int>, bool> wanted;
    std::vector<int>                             all = air.guests(cell_);
    all.push_back(cell_);
    for (const int id : all) {
        if (id == kId) continue;
        const ckt::Address at = addressOf(air, cell_, id);
        for (const int port : air.listening(id)) wanted[{at, port}] = true;
        if (const ckt::Air::Station* const s = air.find(id); id == cell_ && s && s->broker) wanted[{at, 1883}] = true;
    }
    for (auto d = doors_.begin(); d != doors_.end();) {
        if (wanted.count(d->first)) ++d;
        else hang(d->second.s, false), d = doors_.erase(d);
    }
    for (const auto& [door, yes] : wanted) {
        if (doors_.count(door)) continue;
        Door d;
        d.s          = listenAt(standsFor(door.first), door.second, d.port);
        doors_[door] = d;
    }
}

void Browser::before(ckt::Live& live, double seconds) {
    if (!on()) return;
    ckt::Air& air = live.air();
    if (live.time() < seen_) hangUp(), until_ = 0.0;  // (it has begun again at 0)
    seen_          = live.time();
    const double t = std::max(until_, live.time());
    if (const ckt::Air::Station* const net = air.find(cell_); net && net->on && !net->cell.empty()) {
        ckt::Air::Station& me = air.station(kId);
        if (!me.on) {
            me.part = "Browser", me.name = me.given = "this-computer", me.mac = 0x021A4C000002ull, me.number = 2, me.metres = 1.0;
            me.voice = {40e6, 3e-4, kMost, 0.0, 20.0, false, 64, 1000};
            me.clock = [this] { return until_; };
            me.wakes = [this, &air](double at) { pumpAll(air, at); };
            air.power(kId, t);
        }
        if (!me.wish.on || me.wish.name != net->cell || me.wish.word != net->word) air.join(kId, net->cell, net->word, t, 0.0);
    }
    air.reach(kId, t);
    doors(air);
    for (const auto& [at, d] : doors_) {
        for (SOCKET s; d.s != kNone && (s = ::accept(static_cast<SOCKET>(d.s), nullptr, nullptr)) != INVALID_SOCKET;) {
            neverWait(s);
            const BOOL atOnce = TRUE;
            ::setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&atOnce), sizeof atOnce);
            Line l;
            l.s = static_cast<std::uintptr_t>(s), l.to = {at.first, at.second}, l.since = clockNow();
            lines_.push_back(std::move(l));
        }
    }
    pumpAll(air, t);
    until_ = std::max(t, live.time() + seconds);
}

void Browser::pumpAll(ckt::Air& air, double t) {
    if (busy_) return;
    busy_ = true;
    for (size_t i = 0; i < lines_.size();) {
        if (pump(lines_[i], air, t)) ++i;
        else lines_.erase(lines_.begin() + static_cast<std::ptrdiff_t>(i));
    }
    busy_ = false;
}

bool Browser::pump(Line& l, ckt::Air& air, double t) {
    char         bytes[16384];
    const SOCKET s      = static_cast<SOCKET>(l.s);
    const auto   ending = [&](bool rude) {
        if (l.end >= 0) air.close(l.end, t);
        hang(l.s, rude);
        return false;
    };
    while (!l.half && l.in.size() < kMost) {
        const int n = ::recv(s, bytes, sizeof bytes, 0);
        if (n > 0) l.in.append(bytes, static_cast<size_t>(n));
        else if (n == 0) l.half = true;
        else if (::WSAGetLastError() == WSAEWOULDBLOCK) break;
        else return ending(true);
    }
    if (l.told) return l.half || clockNow() - l.since > 2.0 ? ending(false) : true;
    if (l.end < 0) {
        // (Browsers call a few times ahead, in case they need it. Such calls would keep a small board busy: it gets one when there is something to say.)
        if (l.in.empty() && l.half) return ending(false);
        if ((l.in.empty() && l.to.port != 23) || air.addressIn(kId) == 0) return true;
        l.end = air.open(kId, true);
        if (l.end < 0) return ending(true);
        air.call(l.end, l.to, t);
    }
    switch (air.way(l.end)) {
        case ckt::Air::Way::Waits: return true;
        case ckt::Air::Way::On: break;
        default: return ending(true);
    }
    if (!l.in.empty()) l.in.erase(0, air.put(l.end, l.in.data(), l.in.size(), t));
    if (l.half && l.in.empty() && air.speaks(l.end)) air.shut(l.end, t);
    for (size_t n; l.out.size() < kMost && (n = air.get(l.end, bytes, sizeof bytes, t)) > 0;) l.out.append(bytes, n);
    size_t gone = 0;
    while (gone < l.out.size()) {
        const int n = ::send(s, l.out.data() + gone, static_cast<int>(std::min<size_t>(l.out.size() - gone, 1 << 16)), 0);
        if (n > 0) gone += static_cast<size_t>(n);
        else if (n < 0 && ::WSAGetLastError() == WSAEWOULDBLOCK) break;
        else return ending(true);
    }
    l.out.erase(0, gone);
    if (air.over(l.end) && l.out.empty()) {  // the board has said all: the browser is told so, and the board that it has got it
        ::shutdown(s, SD_SEND);
        air.close(l.end, t);
        l.end = -1, l.told = true, l.since = clockNow();
    }
    return true;
}

void Browser::hangUp() {
    for (const Line& l : lines_) hang(l.s, true);
    lines_.clear();
}

void Browser::leave(ckt::Live* live) {
    if (!on()) return;
    if (live && live->air().find(kId)) {
        ckt::Air&    air = live->air();
        const double t   = std::max(until_, live->time());
        for (const Line& l : lines_)
            if (l.end >= 0) air.close(l.end, t);
        air.remove(kId, t);
    }
    hangUp();
    for (const auto& [at, d] : doors_) hang(d.s, false);
    doors_.clear();
    cell_ = 0, until_ = seen_ = 0.0;
}

}  // namespace dpapp
