// =============================================================================
//  circuit/avr.cpp  -  the processor of an Uno: machine code, one instruction after the other (see avr.hpp)
// =============================================================================
#include "avr.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace ckt {

namespace {

// In the order of the instruction set manual, more or less. Those that take a second word come last.
enum : std::uint8_t {
    oNop, oMovw, oMuls, oMulsu, oFmul, oFmuls, oFmulsu, oCpc, oSbc, oAdd, oCpse, oCp, oSub, oAdc, oAnd, oEor, oOr, oMov, oCpi, oSbci, oSubi, oOri, oAndi,
    oLddY, oLddZ, oStdY, oStdZ, oLdZp, oLdmZ, oLpm0, oLpm, oLpmp, oLdYp, oLdmY, oLdX, oLdXp, oLdmX, oPop, oStZp, oStmZ, oStYp, oStmY, oStX, oStXp, oStmX, oPush,
    oCom, oNeg, oSwap, oInc, oAsr, oLsr, oRor, oDec, oBset, oBclr, oRet, oReti, oSleep, oBreak, oWdr, oSpm, oIjmp, oIcall, oAdiw, oSbiw, oCbi, oSbic, oSbi, oSbis,
    oMul, oIn, oOut, oRjmp, oRcall, oLdi, oBrbs, oBrbc, oBld, oBst, oSbrc, oSbrs, oNone, oLds, oSts, oJmp, oCall
};
constexpr int kC = 1, kZ = 2, kN = 4, kV = 8, kS = 16, kH = 32, kT = 64, kI = 128;  // the bits of SREG
constexpr size_t kMostSaid = 200000;

int hexAt(const std::string& s, size_t i) {
    if (i + 1 >= s.size() || !std::isxdigit(static_cast<unsigned char>(s[i])) || !std::isxdigit(static_cast<unsigned char>(s[i + 1]))) return -1;
    const auto one = [](char c) { return c <= '9' ? c - '0' : (c | 32) - 'a' + 10; };
    return one(s[i]) * 16 + one(s[i + 1]);
}

}  // namespace

bool looksLikeHex(const std::string& text) {
    size_t at = text.find_first_not_of(" \t\r\n\xef\xbb\xbf");
    while (at != std::string::npos && text[at] == ';') at = text.find('\n', at), at = text.find_first_not_of(" \t\r\n", at);  // (notes)
    return at != std::string::npos && text[at] == ':' && hexAt(text, at + 1) >= 0 && hexAt(text, at + 3) >= 0 && hexAt(text, at + 5) >= 0;
}

std::unique_ptr<Runner> makeAvr(const std::string& hex, PinHost& pins, ScriptError& error) {
    auto chip = std::make_unique<Avr>(pins);
    if (!chip->load(hex, error)) return nullptr;
    return chip;
}

Avr::Avr(PinHost& host) : pins(host), flash_(kFlash, 0xffff), code_(kFlash) {}

// Besides the machine code there may be lines that begin with a semicolon, which other readers of such files pass over: what the
// compiler knows of the sketch (see elf.cpp).
bool Avr::load(const std::string& hex, ScriptError& error) {
    long base = 0;
    int  line = 0, bytes = 0;
    bool ended = false;
    for (size_t at = 0; at < hex.size();) {
        size_t end = hex.find('\n', at);
        if (end == std::string::npos) end = hex.size();
        std::string s = hex.substr(at, end - at);
        at            = end + 1, ++line;
        while (!s.empty() && (s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
        const size_t first = s.find_first_not_of(" \t\xef\xbb\xbf");
        if (first == std::string::npos) continue;
        s.erase(0, first);
        if (s[0] == ';') {
            const size_t a = s.find(' ', 3), b = a == std::string::npos ? a : s.find(' ', a + 1), c = b == std::string::npos ? b : s.find(' ', b + 1);
            if (s.compare(0, 3, ";v ") == 0 && c != std::string::npos && symbols_.size() < 1000)
                symbols_.push_back({s.substr(3, a - 3), static_cast<int>(std::strtol(s.c_str() + a, nullptr, 0)), s[b + 1], std::clamp(std::atoi(s.c_str() + b + 2), 1, kRam),
                                    std::clamp(std::atoi(s.c_str() + c), 1, kRam)});
            if (s.compare(0, 3, ";m ") == 0 && a != std::string::npos) takes_ = {std::atoi(s.c_str() + 3), std::atoi(s.c_str() + a)};
            if (s.compare(0, 3, ";l ") == 0 && a != std::string::npos) lines_.emplace_back(static_cast<int>(std::strtol(s.c_str() + 3, nullptr, 0)) / 2, std::max(0, std::atoi(s.c_str() + a)));
            continue;
        }
        if (ended) continue;
        if (s[0] != ':') return error = {line, "machine code: every line of a .hex file begins with a colon"}, false;
        const int n = hexAt(s, 1);
        if (n < 0 || s.size() < 11 + static_cast<size_t>(n) * 2) return error = {line, "machine code: this line is cut off"}, false;
        int sum = 0;
        for (int k = 0; k < n + 5; ++k) {
            const int b = hexAt(s, 1 + static_cast<size_t>(k) * 2);
            if (b < 0) return error = {line, "machine code: something in this line is not a hexadecimal number"}, false;
            sum += b;
        }
        if ((sum & 255) != 0) return error = {line, "machine code: the check sum of this line is wrong, so the file is damaged"}, false;
        const int  address = hexAt(s, 3) * 256 + hexAt(s, 5), kind = hexAt(s, 7);
        const auto word    = [&](size_t k) { return static_cast<long>(hexAt(s, 9 + 2 * k)) * 256 + hexAt(s, 11 + 2 * k); };
        if (kind == 1) ended = true;
        else if (kind == 2 && n == 2) base = word(0) * 16;
        else if (kind == 4 && n == 2) base = word(0) * 65536;
        else if (kind == 0) {
            for (int k = 0; k < n; ++k) {
                const long a = base + address + k;
                if (a >= 2 * kFlash) return error = {line, "this machine code is made for another chip: it does not fit into the 32 KB of an ATmega328P"}, false;
                std::uint16_t& w = flash_[static_cast<size_t>(a / 2)];
                const int      b = hexAt(s, 9 + static_cast<size_t>(k) * 2);
                w                = static_cast<std::uint16_t>(a % 2 ? (w & 0x00ff) | b << 8 : (w & 0xff00) | b);
                ++bytes;
            }
        }
    }
    if (bytes == 0) return error = {1, "there is no machine code in this file"}, false;
    if (takes_.first <= 0) takes_.first = bytes;
    std::stable_sort(lines_.begin(), lines_.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (int k = 0; k < kFlash; ++k) decode(k);
    return true;
}

void Avr::decode(int word) {
    Op&       o = code_[static_cast<size_t>(word)];
    const int w = flash_[static_cast<size_t>(word)], d = w >> 4 & 31, r = (w & 15) | (w >> 5 & 16), big = (w & 15) | (w >> 4 & 0xf0);
    const auto is = [&o](int what, int a, int k) { o.what = static_cast<std::uint8_t>(what), o.d = static_cast<std::uint8_t>(a), o.k = static_cast<std::uint16_t>(k); };
    const int  second = flash_[static_cast<size_t>((word + 1) & (kFlash - 1))];
    is(oNone, 0, 0);
    switch (w >> 12) {
        case 0:
            if (w == 0) return is(oNop, 0, 0);
            if (w >> 8 == 1) return is(oMovw, (w >> 4 & 15) * 2, (w & 15) * 2);
            if (w >> 8 == 2) return is(oMuls, 16 + (w >> 4 & 15), 16 + (w & 15));
            if (w >> 8 == 3) return is(w & 0x80 ? (w & 8 ? oFmulsu : oFmuls) : (w & 8 ? oFmul : oMulsu), 16 + (w >> 4 & 7), 16 + (w & 7));
            if (w >> 10 == 1) return is(oCpc, d, r);
            if (w >> 10 == 2) return is(oSbc, d, r);
            return w >> 10 == 3 ? is(oAdd, d, r) : void();
        case 1: { static const int k[] = {oCpse, oCp, oSub, oAdc}; return is(k[w >> 10 & 3], d, r); }
        case 2: { static const int k[] = {oAnd, oEor, oOr, oMov}; return is(k[w >> 10 & 3], d, r); }
        case 3: return is(oCpi, 16 + (w >> 4 & 15), big);
        case 4: return is(oSbci, 16 + (w >> 4 & 15), big);
        case 5: return is(oSubi, 16 + (w >> 4 & 15), big);
        case 6: return is(oOri, 16 + (w >> 4 & 15), big);
        case 7: return is(oAndi, 16 + (w >> 4 & 15), big);
        case 8: case 10: {
            const int q = (w & 7) | (w >> 7 & 24) | (w >> 8 & 32);
            return is(w & 0x200 ? (w & 8 ? oStdY : oStdZ) : (w & 8 ? oLddY : oLddZ), d, q);
        }
        case 9:
            switch (w >> 9 & 7) {
                case 0: {
                    static const int k[] = {oLds, oLdZp, oLdmZ, oNone, oLpm, oLpmp, oNone, oNone, oNone, oLdYp, oLdmY, oNone, oLdX, oLdXp, oLdmX, oPop};
                    return is(k[w & 15], d, (w & 15) == 0 ? second : 0);
                }
                case 1: {
                    static const int k[] = {oSts, oStZp, oStmZ, oNone, oNone, oNone, oNone, oNone, oNone, oStYp, oStmY, oNone, oStX, oStXp, oStmX, oPush};
                    return is(k[w & 15], d, (w & 15) == 0 ? second : 0);
                }
                case 2: {
                    const int low = w & 15;
                    if (low >= 12) return is(low >= 14 ? oCall : oJmp, 0, second & (kFlash - 1));  // (a larger chip has more bits of it here)
                    static const int k[] = {oCom, oNeg, oSwap, oInc, oNone, oAsr, oLsr, oRor, oNone, oNone, oDec, oNone};
                    if (low == 8) {
                        if (!(w & 0x100)) return is(w & 0x80 ? oBclr : oBset, w >> 4 & 7, 0);
                        static const int m[] = {oRet, oReti, oNone, oNone, oNone, oNone, oNone, oNone, oSleep, oBreak, oWdr, oNone, oLpm0, oNone, oSpm, oNone};
                        return is(m[w >> 4 & 15], 0, 0);
                    }
                    if (low == 9) return (w & 0x1ff) == 0x009 ? is(oIjmp, 0, 0) : (w & 0x1ff) == 0x109 ? is(oIcall, 0, 0) : void();
                    return is(k[low], d, 0);
                }
                case 3: return is(w & 0x100 ? oSbiw : oAdiw, 24 + (w >> 4 & 3) * 2, (w & 15) | (w >> 2 & 48));
                case 4: return is(w & 0x100 ? oSbic : oCbi, w >> 3 & 31, w & 7);
                case 5: return is(w & 0x100 ? oSbis : oSbi, w >> 3 & 31, w & 7);
                default: return is(oMul, d, r);
            }
        case 11: return is(w & 0x800 ? oOut : oIn, d, 0x20 + ((w & 15) | (w >> 5 & 48)));
        case 12: case 13: {
            const int k = (w & 0xfff) - (w & 0x800 ? 0x1000 : 0);
            return is(w >> 12 == 12 ? oRjmp : oRcall, 0, (word + 1 + k) & (kFlash - 1));
        }
        case 14: return is(oLdi, 16 + (w >> 4 & 15), big);
        default: {
            const int k = (w >> 3 & 127) - (w & 0x200 ? 128 : 0);
            if (!(w & 0x800)) return is(w & 0x400 ? oBrbc : oBrbs, 1 << (w & 7), (word + 1 + k) & (kFlash - 1));
            if (w & 8) return;
            static const int what[] = {oBld, oBst, oSbrc, oSbrs};
            return is(what[w >> 9 & 3], d, 1 << (w & 7));
        }
    }
}

// ---- Its life --------------------------------------------------------------------------------------------------------------------
Avr::Cycle Avr::after(double t) const {
    if (t > 1e9) return kIdle;
    const double n = std::ceil((t - t0_) / tick_ - 1e-6);
    return n <= 0.0 ? c0_ : c0_ + static_cast<Cycle>(n);
}

double Avr::run(double until) {
    if (over_ || !begun_) return 1e300;
    seen_ = std::min(pins.seen(), until);
    if (const Hub* h = pins.hub(); (h ? h->id : 0) != hub_) {  // the circuit is another one: what is connected now?
        hub_ = h ? h->id : 0, wired_ = {}, spiKnown_ = -2.0;
        for (int port = 0; port < 3; ++port)
            for (int bit = 0; bit < (port == 2 ? 8 : 6); ++bit) wired_[static_cast<size_t>(port)] |= pins.wired(gpio(port, bit)) ? 1 << bit : 0;
        if (!watch_.empty()) watches(now_);
        if (ram_[0xc1] & 0x10) hearsNext(now_);
    }
    if (seen_ > known_) known_ = seen_, look();
    if (twiAs_ >= 0) twiListens();
    const Cycle end = after(until);
    while (!over_) {
        wait_           = false;
        const Cycle due = next();
        if (due <= now_) {
            if (!happens()) break;
            continue;
        }
        if (now_ >= end) break;
        const int vector = asks();
        asked_           = vector >= 0;
        if (calm_) {  // (after an interrupt, and after they have been allowed, one more instruction comes first)
            calm_ = false;
            work(now_ + 1);
        } else if (asked_ && (sreg_ & kI)) {
            if (sleeps_) wakes();
            enter(vector);
        } else if (sleeps_) {
            now_ = std::min(end, due);
        } else {
            work(std::min(end, due));
        }
        if (wait_) break;
    }
    return 1e300;
}

void Avr::enter(int vector) {
    for (int part : {pc_ & 255, pc_ >> 8}) {
        if (sp_ < kRam) ram_[static_cast<size_t>(sp_)] = static_cast<std::uint8_t>(part);
        sp_ = (sp_ - 1) & 0xffff;
    }
    lowest_ = std::min(lowest_, sp_);
    sreg_ &= ~kI;
    pc_ = vector * 2;
    taken(vector);
    now_ += 4;
}

void Avr::die(const std::string& what) {
    bad_  = {at(), what};
    over_ = true;
    kick();
}

// Where it is in the sketch. Most of the time a program is somewhere in a library: then it is the line that has called it, or that has
// called what has called it: the stack still holds the ways back, and behind each of them there is a call.
int Avr::lineAt(int word) const {
    const auto l = std::upper_bound(lines_.begin(), lines_.end(), word, [](int p, const std::pair<int, int>& x) { return p < x.first; });
    return l == lines_.begin() ? 0 : std::prev(l)->second;
}
int Avr::at() const {
    if (lines_.empty()) return 0;
    if (const int l = lineAt(pc_)) return l;
    for (int a = sp_ + 1; a >= 0x100 && a + 1 < kRam && a < sp_ + 400; ++a) {
        const int back = ram_[static_cast<size_t>(a)] << 8 | ram_[static_cast<size_t>(a + 1)];
        if (back < 2 || back >= kFlash) continue;
        const int one = code_[static_cast<size_t>(back - 1)].what, two = code_[static_cast<size_t>(back - 2)].what;
        if (one != oRcall && one != oIcall && two != oCall) continue;
        if (const int l = lineAt(back - 1)) return l;
    }
    return 0;
}

std::vector<std::pair<std::string, std::string>> Avr::knows() const {
    std::vector<std::pair<std::string, std::string>> all;
    char                                             b[96];
    const auto byte = [&](int a) { return a >= 0 && a < kRam ? static_cast<unsigned>(ram_[static_cast<size_t>(a)]) : 0u; };
    const auto text = [&](int a, int most) {  // up to its 0
        std::string t = "\"";
        for (int k = 0; k < most; ++k) {
            const unsigned c = byte(a + k);
            if (c == 0) return t + "\"";
            if (k == 60) break;
            if (c == '\n') t += "\\n";
            else if (c < 32 || c > 126) std::snprintf(b, sizeof b, "\\x%02X", c), t += b;
            else t += static_cast<char>(c);
        }
        return t + "\"" + (most > 60 ? "..." : "");
    };
    const auto value = [&](const Symbol& s, int a) -> std::string {
        std::uint64_t v = 0;
        for (int k = std::min(s.size, 8); k-- > 0;) v = v << 8 | byte(a + k);
        switch (s.sort) {
            case 'b': return v ? "true" : "false";
            case 'c': std::snprintf(b, sizeof b, v >= 32 && v < 127 ? "'%c'" : "'\\x%02X'", static_cast<int>(v & 255)); return b;
            case 's': {
                const int shift = 64 - 8 * std::min(s.size, 8);
                std::snprintf(b, sizeof b, "%lld", static_cast<long long>(static_cast<std::int64_t>(v << shift) >> shift));
                return b;
            }
            case 'u': std::snprintf(b, sizeof b, "%llu", static_cast<unsigned long long>(v)); return b;
            case 'f': {
                float               f    = 0.0f;
                const std::uint32_t bits = static_cast<std::uint32_t>(v);
                static_assert(sizeof f == sizeof bits, "a float has four bytes");
                std::memcpy(&f, &bits, sizeof f);
                std::snprintf(b, sizeof b, "%.6g", static_cast<double>(f));
                return b;
            }
            case 'p': std::snprintf(b, sizeof b, "0x%04X", static_cast<unsigned>(v & 0xffff)); return b;
            case 'S': return v & 0xffff ? text(static_cast<int>(v & 0xffff), static_cast<int>(std::min(byte(a + 4) | byte(a + 5) << 8, 2048u)) + 1) : "\"\"";
            default: {
                std::string t;
                for (int k = 0; k < std::min(s.size, 8); ++k) std::snprintf(b, sizeof b, "%s%02X", k ? " " : "", byte(a + k)), t += b;
                std::snprintf(b, sizeof b, "%s (%d bytes)", s.size > 8 ? " ..." : "", s.size);
                return t + b;
            }
        }
    };
    for (const Symbol& s : symbols_) {
        const int a = s.address & 0xffff;
        if (a < 0x100 || a + s.size * s.count > kRam) continue;
        std::string t;
        if (s.count == 1) t = value(s, a);
        else if (s.sort == 'c') t = text(a, s.count);
        else {
            t = "[";
            for (int k = 0; k < std::min(s.count, 12); ++k) t += (k ? ", " : "") + value(s, a + k * s.size);
            t += s.count > 12 ? ", ...]" : "]";
        }
        const size_t in = s.name.find('@');
        all.emplace_back(in == std::string::npos ? s.name : s.name.substr(0, in) + " (in " + s.name.substr(in + 1) + ")", t);
    }
    std::snprintf(b, sizeof b, "0x%04X", static_cast<unsigned>(pc_ * 2));
    all.emplace_back("program counter", b);
    std::snprintf(b, sizeof b, "%d bytes, at most %d", std::max(0, kRam - 1 - sp_), std::max(0, kRam - 1 - lowest_));
    all.emplace_back("stack", b);
    std::snprintf(b, sizeof b, "%d of 32768 bytes", takes_.first);
    all.emplace_back("program", b);
    if (takes_.second > 0) std::snprintf(b, sizeof b, "%d of 2048 bytes", takes_.second), all.emplace_back("variables", b);
    return all;
}

// ---- The instructions ------------------------------------------------------------------------------------------------------------
void Avr::work(Cycle until) {
    stop_ = until;
    if (now_ >= stop_) return;
    std::uint8_t* const r    = ram_.data();
    const Op* const     code = code_.data();
    int                 pc = pc_, s = sreg_, sp = sp_, low = lowest_;
    int                 left = static_cast<int>(std::min<Cycle>(stop_ - now_, 1 << 30));  // cycles; stop_ - left is what time it is
    stop_ = now_ + static_cast<Cycle>(left);

    // The memory. What lies below 0x100 is registers: of the processor, then of the ports.
    const auto load = [&](int a, int n) -> int {
        if (a >= 0x100) return a < kRam ? r[a] : 0;
        if (a < 0x20) return r[a];
        if (a == 0x5f) return s;
        if (a == 0x5d) return sp & 255;
        if (a == 0x5e) return sp >> 8;
        const Cycle began = stop_ - static_cast<Cycle>(left);
        now_              = began + static_cast<Cycle>(n - 1);
        const int v       = in(a);
        left              = static_cast<int>(stop_ - began);
        return v;
    };
    const auto status = [&](int v) {
        if ((v & kI) && !(s & kI) && asked_) calm_ = true, stop_ -= static_cast<Cycle>(left), left = 0;
        s = v;
    };
    const auto store = [&](int a, int v, int n) {
        if (a >= 0x100) {
            if (a < kRam) r[a] = static_cast<std::uint8_t>(v);
            return;
        }
        if (a < 0x20) return void(r[a] = static_cast<std::uint8_t>(v));
        if (a == 0x5f) return status(v);
        if (a == 0x5d) return void((sp = (sp & 0xff00) | v, low = std::min(low, sp)));
        if (a == 0x5e) return void(sp = (sp & 0xff) | v << 8);
        const Cycle began = stop_ - static_cast<Cycle>(left);
        now_ = began + static_cast<Cycle>(n - 1), pc_ = pc;
        out(a, v);
        left = static_cast<int>(static_cast<std::int64_t>(stop_ - began)) - halt_, halt_ = 0;
    };
    const auto push = [&](int v) {
        if (sp < kRam) r[sp] = static_cast<std::uint8_t>(v);
        sp = (sp - 1) & 0xffff;
        if (sp < low) low = sp;
    };
    const auto pop = [&]() -> int {
        sp = (sp + 1) & 0xffff;
        return sp < kRam ? r[sp] : 0;
    };
    const auto pair = [&](int k) { return r[k] | r[k + 1] << 8; };
    const auto setPair = [&](int k, int v) { r[k] = static_cast<std::uint8_t>(v), r[k + 1] = static_cast<std::uint8_t>(v >> 8); };
    // Flags after a sum, a difference, and what is neither.
    const auto added = [&](int d, int q, int x) {
        const int c = (d & q) | ((d | q) & ~x), v = (d ^ x) & (q ^ x), n = x >> 7 & 1, o = v >> 7 & 1;
        s = (s & (kT | kI)) | (c >> 7 & 1) | ((x & 255) == 0 ? kZ : 0) | n << 2 | o << 3 | (n ^ o) << 4 | (c >> 3 & 1) << 5;
    };
    const auto taken = [&](int d, int q, int x, bool more) {  // more: the lower bytes count for Z, too
        const int b = (~d & q) | ((~d | q) & x), v = (d ^ q) & (d ^ x), n = x >> 7 & 1, o = v >> 7 & 1;
        s = (s & (more ? kT | kI | kZ : kT | kI)) | (b >> 7 & 1) | ((x & 255) == 0 && !more ? kZ : 0) | n << 2 | o << 3 | (n ^ o) << 4 | (b >> 3 & 1) << 5;
        if (more && (x & 255) != 0) s &= ~kZ;
    };
    const auto plain = [&](int x) { s = (s & (kT | kI | kH | kC)) | ((x & 255) == 0 ? kZ : 0) | (x & 0x80 ? kN | kS : 0); };  // V = 0
    const auto shifted = [&](int x, int c) {
        const int n = x >> 7 & 1, o = n ^ c;
        s = (s & (kT | kI | kH)) | c | ((x & 255) == 0 ? kZ : 0) | n << 2 | o << 3 | (n ^ o) << 4;
    };
    const auto product = [&](int x, bool twice) {
        const int c = x >> 15 & 1;
        if (twice) x *= 2;
        setPair(0, x);
        s = (s & ~(kC | kZ)) | c | ((x & 0xffff) == 0 ? kZ : 0);
    };
    const auto skip = [&]() -> int {  // over the next instruction: cycles
        const int n = code[pc & (kFlash - 1)].what > oNone ? 2 : 1;
        pc += n;
        return n;
    };

    while (left > 0) {
        const Op  o = code[pc & (kFlash - 1)];
        const int d = o.d, k = o.k;
        int       n = 1;
        ++pc;
        switch (o.what) {
            case oNop: break;
            case oMovw: r[d] = r[k], r[d + 1] = r[k + 1]; break;
            case oMul: product(r[d] * r[k], false), n = 2; break;
            case oMuls: product(static_cast<std::int8_t>(r[d]) * static_cast<std::int8_t>(r[k]), false), n = 2; break;
            case oMulsu: product(static_cast<std::int8_t>(r[d]) * r[k], false), n = 2; break;
            case oFmul: product(r[d] * r[k], true), n = 2; break;
            case oFmuls: product(static_cast<std::int8_t>(r[d]) * static_cast<std::int8_t>(r[k]), true), n = 2; break;
            case oFmulsu: product(static_cast<std::int8_t>(r[d]) * r[k], true), n = 2; break;

            case oAdd: { const int a = r[d], b = r[k], x = a + b; added(a, b, x), r[d] = static_cast<std::uint8_t>(x); break; }
            case oAdc: { const int a = r[d], b = r[k], x = a + b + (s & kC); added(a, b, x), r[d] = static_cast<std::uint8_t>(x); break; }
            case oSub: { const int a = r[d], b = r[k], x = a - b; taken(a, b, x, false), r[d] = static_cast<std::uint8_t>(x); break; }
            case oSbc: { const int a = r[d], b = r[k], x = a - b - (s & kC); taken(a, b, x, true), r[d] = static_cast<std::uint8_t>(x); break; }
            case oSubi: { const int a = r[d], x = a - k; taken(a, k, x, false), r[d] = static_cast<std::uint8_t>(x); break; }
            case oSbci: { const int a = r[d], x = a - k - (s & kC); taken(a, k, x, true), r[d] = static_cast<std::uint8_t>(x); break; }
            case oCp: taken(r[d], r[k], r[d] - r[k], false); break;
            case oCpc: taken(r[d], r[k], r[d] - r[k] - (s & kC), true); break;
            case oCpi: taken(r[d], k, r[d] - k, false); break;
            case oAnd: r[d] &= r[k], plain(r[d]); break;
            case oOr: r[d] |= r[k], plain(r[d]); break;
            case oEor: r[d] ^= r[k], plain(r[d]); break;
            case oAndi: r[d] = static_cast<std::uint8_t>(r[d] & k), plain(r[d]); break;
            case oOri: r[d] = static_cast<std::uint8_t>(r[d] | k), plain(r[d]); break;
            case oMov: r[d] = r[k]; break;
            case oLdi: r[d] = static_cast<std::uint8_t>(k); break;
            case oCom: r[d] = static_cast<std::uint8_t>(~r[d]), plain(r[d]), s |= kC; break;
            case oNeg: { const int a = r[d], x = -a; taken(0, a, x, false), r[d] = static_cast<std::uint8_t>(x); break; }
            case oSwap: r[d] = static_cast<std::uint8_t>(r[d] << 4 | r[d] >> 4); break;
            case oInc: { const int x = ++r[d]; s = (s & ~(kZ | kN | kV | kS)) | (x == 0 ? kZ : 0) | (x & 0x80 ? kN : 0) | (x == 0x80 ? kV : 0) | ((x & 0x80) && x != 0x80 ? kS : 0); break; }
            case oDec: { const int x = --r[d]; s = (s & ~(kZ | kN | kV | kS)) | (x == 0 ? kZ : 0) | (x & 0x80 ? kN | kS : 0) | (x == 0x7f ? kV | kS : 0); break; }
            case oAsr: { const int a = r[d], x = a >> 1 | (a & 0x80); r[d] = static_cast<std::uint8_t>(x), shifted(x, a & 1); break; }
            case oLsr: { const int a = r[d], x = a >> 1; r[d] = static_cast<std::uint8_t>(x), shifted(x, a & 1); break; }
            case oRor: { const int a = r[d], x = a >> 1 | (s & kC) << 7; r[d] = static_cast<std::uint8_t>(x), shifted(x, a & 1); break; }
            case oAdiw: {
                const int a = pair(d), x = (a + k) & 0xffff, neg = x >> 15, v = (~a & x) >> 15 & 1;
                setPair(d, x), n = 2;
                s = (s & (kT | kI | kH)) | (a > x ? kC : 0) | (x == 0 ? kZ : 0) | neg << 2 | v << 3 | (neg ^ v) << 4;
                break;
            }
            case oSbiw: {
                const int a = pair(d), x = (a - k) & 0xffff, neg = x >> 15, v = (a & ~x) >> 15 & 1;
                setPair(d, x), n = 2;
                s = (s & (kT | kI | kH)) | (a < k ? kC : 0) | (x == 0 ? kZ : 0) | neg << 2 | v << 3 | (neg ^ v) << 4;
                break;
            }
            case oBset: d == 7 ? status(s | kI) : void(s |= 1 << d); break;
            case oBclr: s &= ~(1 << d); break;
            case oBst: s = r[d] & k ? s | kT : s & ~kT; break;
            case oBld: r[d] = static_cast<std::uint8_t>(s & kT ? r[d] | k : r[d] & ~k); break;

            case oLddY: { const int v = load((pair(28) + k) & 0xffff, 2); if (wait_) goto halt; r[d] = static_cast<std::uint8_t>(v), n = 2; break; }
            case oLddZ: { const int v = load((pair(30) + k) & 0xffff, 2); if (wait_) goto halt; r[d] = static_cast<std::uint8_t>(v), n = 2; break; }
            case oLdX: { const int v = load(pair(26), 2); if (wait_) goto halt; r[d] = static_cast<std::uint8_t>(v), n = 2; break; }
            case oLdXp: { const int a = pair(26), v = load(a, 2); if (wait_) goto halt; setPair(26, a + 1), r[d] = static_cast<std::uint8_t>(v), n = 2; break; }
            case oLdYp: { const int a = pair(28), v = load(a, 2); if (wait_) goto halt; setPair(28, a + 1), r[d] = static_cast<std::uint8_t>(v), n = 2; break; }
            case oLdZp: { const int a = pair(30), v = load(a, 2); if (wait_) goto halt; setPair(30, a + 1), r[d] = static_cast<std::uint8_t>(v), n = 2; break; }
            case oLdmX: { const int a = (pair(26) - 1) & 0xffff, v = load(a, 2); if (wait_) goto halt; setPair(26, a), r[d] = static_cast<std::uint8_t>(v), n = 2; break; }
            case oLdmY: { const int a = (pair(28) - 1) & 0xffff, v = load(a, 2); if (wait_) goto halt; setPair(28, a), r[d] = static_cast<std::uint8_t>(v), n = 2; break; }
            case oLdmZ: { const int a = (pair(30) - 1) & 0xffff, v = load(a, 2); if (wait_) goto halt; setPair(30, a), r[d] = static_cast<std::uint8_t>(v), n = 2; break; }
            case oLds: { const int v = load(k, 2); if (wait_) goto halt; r[d] = static_cast<std::uint8_t>(v), n = 2, ++pc; break; }
            case oIn: { const int v = load(k, 1); if (wait_) goto halt; r[d] = static_cast<std::uint8_t>(v); break; }

            case oStdY: store((pair(28) + k) & 0xffff, r[d], 2); if (wait_) goto halt; n = 2; break;
            case oStdZ: store((pair(30) + k) & 0xffff, r[d], 2); if (wait_) goto halt; n = 2; break;
            case oStX: store(pair(26), r[d], 2); if (wait_) goto halt; n = 2; break;
            case oStXp: { const int a = pair(26); store(a, r[d], 2); if (wait_) goto halt; setPair(26, a + 1), n = 2; break; }
            case oStYp: { const int a = pair(28); store(a, r[d], 2); if (wait_) goto halt; setPair(28, a + 1), n = 2; break; }
            case oStZp: { const int a = pair(30); store(a, r[d], 2); if (wait_) goto halt; setPair(30, a + 1), n = 2; break; }
            case oStmX: { const int a = (pair(26) - 1) & 0xffff; store(a, r[d], 2); if (wait_) goto halt; setPair(26, a), n = 2; break; }
            case oStmY: { const int a = (pair(28) - 1) & 0xffff; store(a, r[d], 2); if (wait_) goto halt; setPair(28, a), n = 2; break; }
            case oStmZ: { const int a = (pair(30) - 1) & 0xffff; store(a, r[d], 2); if (wait_) goto halt; setPair(30, a), n = 2; break; }
            case oSts: store(k, r[d], 2); if (wait_) goto halt; n = 2, ++pc; break;
            case oOut: store(k, r[d], 1); if (wait_) goto halt; break;
            case oPush: push(r[d]), n = 2; break;
            case oPop: r[d] = static_cast<std::uint8_t>(pop()), n = 2; break;

            case oLpm0: { const int z = pair(30); r[0] = static_cast<std::uint8_t>(flash_[static_cast<size_t>(z >> 1 & (kFlash - 1))] >> (z & 1 ? 8 : 0)), n = 3; break; }
            case oLpm: { const int z = pair(30); r[d] = static_cast<std::uint8_t>(flash_[static_cast<size_t>(z >> 1 & (kFlash - 1))] >> (z & 1 ? 8 : 0)), n = 3; break; }
            case oLpmp: { const int z = pair(30); setPair(30, z + 1), r[d] = static_cast<std::uint8_t>(flash_[static_cast<size_t>(z >> 1 & (kFlash - 1))] >> (z & 1 ? 8 : 0)), n = 3; break; }

            case oRjmp:
                n = 2;
                if (k == pc - 1) {  // an endless loop: nothing but an interrupt gets it out of there
                    n  = (left + 1) & ~1;
                    n  = std::max(n, 2);
                }
                pc = k;
                break;
            case oJmp: pc = k, n = 3; break;
            case oIjmp: pc = pair(30), n = 2; break;
            case oRcall: push(pc), push(pc >> 8), pc = k, n = 3; break;
            case oIcall: push(pc), push(pc >> 8), pc = pair(30), n = 3; break;
            case oCall: ++pc, push(pc), push(pc >> 8), pc = k, n = 4; break;
            case oRet: { const int h = pop(); pc = h << 8 | pop(), n = 4; break; }
            case oReti: {
                const int h = pop();
                pc = h << 8 | pop(), n = 4;
                s |= kI;
                calm_ = true, stop_ = stop_ - static_cast<Cycle>(left) + 4, left = 4;
                break;
            }
            case oBrbs: if (s & d) pc = k, n = 2; break;
            case oBrbc: if (!(s & d)) pc = k, n = 2; break;
            case oCpse: if (r[d] == r[k]) n += skip(); break;
            case oSbrc: if (!(r[d] & k)) n += skip(); break;
            case oSbrs: if (r[d] & k) n += skip(); break;
            case oSbic: case oSbis: {
                looked_     = 1 << k;  // (only this bit of a port counts)
                const int v = load(0x20 + d, 1);
                looked_     = 0xff;
                if (wait_) goto halt;
                if (((v >> k & 1) != 0) == (o.what == oSbis)) n += skip();
                break;
            }
            case oSbi: case oCbi: {
                const Cycle began = stop_ - static_cast<Cycle>(left);
                now_ = began + 1, pc_ = pc;
                bitOut(0x20 + d, k, o.what == oSbi);
                if (wait_) {
                    stop_ = began, left = 0;
                    goto halt;
                }
                left = static_cast<int>(static_cast<std::int64_t>(stop_ - began)) - halt_, halt_ = 0;
                n    = 2;
                break;
            }
            case oSleep:
                if (r[0x53] & 1) {
                    now_ = stop_ - static_cast<Cycle>(left) + 1;
                    dozes();
                    stop_ = now_, left = 1;
                }
                break;
            case oWdr: dogFrom_ = stop_ - static_cast<Cycle>(left), dogSet(); break;  // (that it is due later now does no harm)
            case oBreak: case oSpm: break;
            default:
                if (flash_[static_cast<size_t>((pc - 1) & (kFlash - 1))] != 0xffff || ++blank_ > 8) {
                    const int w = flash_[static_cast<size_t>((pc - 1) & (kFlash - 1))];
                    now_ = stop_ - static_cast<Cycle>(left), pc_ = pc - 1;
                    char b[200];
                    if (w == 0xffff) std::snprintf(b, sizeof b, "the processor has run into memory that holds no program, at 0x%04X", (pc - 1) * 2);
                    else std::snprintf(b, sizeof b, "an ATmega328P has no instruction 0x%04X (at 0x%04X): this machine code is made for another chip, or the processor has gone astray", w, (pc - 1) * 2);
                    die(b);
                    stop_ = now_, left = 0;
                    n     = 1;
                }
        }
        left -= n;
        continue;
    halt:  // it has to look at the circuit first, and does this instruction once more then
        --pc;
        break;
    }
    now_ = static_cast<Cycle>(static_cast<std::int64_t>(stop_) - left);
    pc_ = pc & (kFlash - 1), sreg_ = s, sp_ = sp, lowest_ = low;
}

}  // namespace ckt
