// =============================================================================
//  circuit/infrared.cpp  -  the languages of remote controls
// =============================================================================
//  Most of them say each bit with a flash and the pause after it: a long pause is a
//  one, a short one a zero (Sony has it the other way round: there the flash is long
//  or short). Philips' RC5 and RC6 change between light and darkness in the middle of
//  each bit, and which way is what it says.
//
//  Flashes are only known to a step of 50 µs, and a receiver makes them a little
//  longer than they were. So everything is compared with a quarter of play.
// =============================================================================
#include "infrared.hpp"

#include <algorithm>
#include <cmath>

namespace ckt {

namespace {

constexpr int kStep = 50, kLonger = 20;  // µs: between two looks at the receiver, and so much longer its flashes are

// One that says its bits with the length of flashes or pauses. µs.
struct Manner {
    Tongue tongue;
    double headLight, headDark, light0, dark0, light1, dark1;
    int    bits;
    bool   highFirst, last;  // the highest bit comes first; a flash behind the last bit ends it
};
const Manner kManners[] = {
    {Tongue::Nec, 8960, 4480, 560, 560, 560, 1680, 32, false, true},
    {Tongue::Samsung, 4480, 4480, 560, 560, 560, 1680, 32, false, true},
    {Tongue::Samsung48, 4480, 4480, 560, 560, 560, 1680, 48, false, true},
    {Tongue::Panasonic, 3456, 1728, 432, 432, 432, 1296, 48, false, true},
    {Tongue::Jvc, 8416, 4208, 526, 526, 526, 1578, 16, false, true},
    {Tongue::Lg, 9000, 4200, 500, 550, 500, 1580, 28, true, true},
    {Tongue::Lg2, 9500, 3000, 500, 550, 500, 1580, 28, true, true},
    {Tongue::Sony, 2400, 600, 600, 600, 1200, 600, 12, false, false},
    {Tongue::Denon, 0, 0, 260, 780, 260, 1820, 15, false, true},
};
constexpr double kHalf5 = 889, kHalf6 = 444, kHead6 = 2666;  // RC5 and RC6: half a bit, and the flash at the beginning

Tongue familyOf(Tongue t) {
    switch (t) {
        case Tongue::Nec2: case Tongue::Onkyo: case Tongue::Apple: return Tongue::Nec;
        case Tongue::SamsungLg: return Tongue::Samsung;
        case Tongue::Sharp: return Tongue::Denon;
        case Tongue::Kaseikyo: case Tongue::KaseikyoDenon: case Tongue::KaseikyoSharp: case Tongue::KaseikyoJvc: case Tongue::KaseikyoMitsubishi: return Tongue::Panasonic;
        default: return t;
    }
}
const Manner* mannerOf(Tongue t) {
    t = familyOf(t);
    for (const Manner& m : kManners)
        if (m.tongue == t) return &m;
    return nullptr;
}
struct Maker {
    Tongue tongue;
    int    number;
};
const Maker kMakers[] = {{Tongue::Panasonic, 0x2002}, {Tongue::KaseikyoDenon, 0x3254}, {Tongue::KaseikyoMitsubishi, 0xcb23}, {Tongue::KaseikyoSharp, 0x5aaa}, {Tongue::KaseikyoJvc, 0x0103}};
constexpr int kAppleAddress = 0x87ee;

std::uint64_t turned(std::uint64_t x, int bits) {  // the first bit becomes the last one
    std::uint64_t r = 0;
    for (int k = 0; k < bits; ++k) r = r << 1 | (x >> k & 1);
    return r;
}
int lowSum(long long command) {  // LG: the sum of its four digits
    int s = 0;
    for (int k = 0; k < 16; k += 4) s += static_cast<int>(command >> k & 15);
    return s & 15;
}
int makerSum(int maker) {
    const int p = (maker ^ maker >> 8) & 255;
    return (p ^ p >> 4) & 15;
}

// Light and darkness one after the other: what is the same as before makes it longer.
struct Strip {
    std::vector<double> all;
    void light(double us) { add(us, true); }
    void dark(double us) { add(us, false); }
    void add(double us, bool on) {
        if (us <= 0.0 || (all.empty() && !on)) return;  // (it begins with light)
        if ((all.size() % 2 == 1) == on) all.back() += us;
        else all.push_back(us);
    }
    std::vector<double> done() {
        if (all.size() % 2 == 0 && !all.empty()) all.pop_back();  // (darkness at its end is a pause)
        return std::move(all);
    }
};
void row(Strip& s, const Manner& m, std::uint64_t raw, int bits, bool highFirst) {
    for (int k = 0; k < bits; ++k) {
        const bool one = (raw >> (highFirst ? bits - 1 - k : k) & 1) != 0;
        s.light(one ? m.light1 : m.light0), s.dark(one ? m.dark1 : m.dark0);
    }
    if (m.last) s.light(m.light0);
}
// A one is darkness, then light (RC5), or light, then darkness (RC6).
void changes(Strip& s, std::uint64_t raw, int bits, double half, bool lightFirst, int wide = -1) {
    for (int k = bits - 1; k >= 0; --k) {
        const bool   one = (raw >> k & 1) != 0;
        const double us  = k == wide ? 2.0 * half : half;
        s.add(us, one == lightFirst), s.add(us, one != lightFirst);
    }
}

// ---- Listening ----------------------------------------------------------------------------------------------------------------
bool alike(int ticks, double us) { return ticks >= static_cast<int>(us * 0.75 / kStep) && ticks <= static_cast<int>(us * 1.25 / kStep + 1.0); }
bool isLight(int ticks, double us) { return alike(ticks, us + kLonger); }
bool isDark(int ticks, double us) { return alike(ticks, us - kLonger); }

// The bits from this place on; false: something else is in between.
bool readRow(const std::vector<int>& t, size_t at, const Manner& m, int bits, std::uint64_t& raw) {
    raw = 0;
    for (int k = 0; k < bits; ++k, at += 2) {
        if (at >= t.size()) return false;
        bool one = false;
        if (m.light0 == m.light1) {
            if (at + 1 >= t.size() || !isLight(t[at], m.light0)) return false;
            one = isDark(t[at + 1], m.dark1);
            if (!one && !isDark(t[at + 1], m.dark0)) return false;
        } else {
            one = isLight(t[at], m.light1);
            if (!one && !isLight(t[at], m.light0)) return false;
            if (at + 1 < t.size() && !isDark(t[at + 1], m.dark0)) return false;
        }
        if (one) raw |= 1ull << (m.highFirst ? bits - 1 - k : k);
    }
    return !m.last || (at < t.size() && isLight(t[at], m.light0));
}
// Halves of bits from this place on: 1 light, 0 darkness. False: something does not fit.
bool halves(const std::vector<int>& t, size_t at, double half, std::vector<int>& all) {
    for (; at < t.size(); ++at) {
        const bool   on = at % 2 == 1;
        const double us = static_cast<double>(t[at]) * kStep + (on ? -kLonger : kLonger);
        const int    n  = static_cast<int>(std::lround(us / half));
        if (n < 1 || n > 4 || !alike(t[at], n * half + (on ? kLonger : -kLonger))) return false;
        all.insert(all.end(), static_cast<size_t>(n), on ? 1 : 0);
    }
    return true;
}
bool readChanges(std::vector<int>& all, size_t at, int bits, bool lightFirst, int wide, std::uint64_t& raw) {
    raw = 0;
    size_t need = at;
    for (int k = 0; k < bits; ++k) need += k == wide ? 4 : 2;
    while (all.size() < need && need - all.size() <= (wide == bits - 1 ? 2u : 1u)) all.push_back(0);  // (nobody sees darkness at the end)
    if (all.size() != need) return false;
    for (int k = 0; k < bits; ++k) {
        const size_t n = k == wide ? 2 : 1;
        for (size_t i = 1; i < 2 * n; ++i)
            if ((all[at + i] == all[at]) != (i < n)) return false;
        raw = raw << 1 | (((all[at] == 1) == lightFirst) ? 1u : 0u);
        at += 2 * n;
    }
    return true;
}

bool asNec(const std::vector<int>& t, const Flash& last, Flash& f) {
    const Manner& m = *mannerOf(Tongue::Nec);
    if ((t.size() != 68 && t.size() != 4) || !isLight(t[1], m.headLight)) return false;
    if (t.size() == 4) {  // the key stays down
        if (!isDark(t[2], m.headDark / 2) || !isLight(t[3], m.light0)) return false;
        f.tongue = last.tongue == Tongue::Unknown ? Tongue::Nec : last.tongue, f.address = last.address, f.command = last.command, f.extra = last.extra;
        f.flags  = Flash::Again | (last.flags & Flash::HighFirst);
        return true;
    }
    if (!isDark(t[2], m.headDark) || !readRow(t, 3, m, 32, f.raw)) return false;
    const int a0 = static_cast<int>(f.raw & 255), a1 = static_cast<int>(f.raw >> 8 & 255), c0 = static_cast<int>(f.raw >> 16 & 255), c1 = static_cast<int>(f.raw >> 24 & 255);
    f.bits = 32, f.tongue = Tongue::Nec, f.address = (a0 ^ a1) == 255 ? a0 : a0 | a1 << 8, f.command = c0;
    if (f.address == kAppleAddress) f.tongue = Tongue::Apple, f.extra = c1, f.flags |= Flash::Extra;
    else if ((c0 ^ c1) != 255) f.tongue = Tongue::Onkyo, f.address = a0 | a1 << 8, f.command = c0 | c1 << 8;
    return true;
}
bool asSamsung(const std::vector<int>& t, const Flash& last, Flash& f) {
    const Manner& m = *mannerOf(Tongue::Samsung);
    if (t.size() < 6 || !isLight(t[1], m.headLight) || !isDark(t[2], m.headDark)) return false;
    if (t.size() == 6) {  // LG's way to say that the key stays down
        if (!isLight(t[3], m.light0) || !isDark(t[4], m.dark0) || !isLight(t[5], m.light0)) return false;
        f.tongue = Tongue::SamsungLg, f.address = last.address, f.command = last.command, f.flags = Flash::Again | Flash::OtherAgain;
        return true;
    }
    if (t.size() != 68 && t.size() != 100) return false;
    f.bits = t.size() == 68 ? 32 : 48;
    if (!readRow(t, 3, m, f.bits, f.raw)) return false;
    const auto at = [&f](int k) { return static_cast<int>(f.raw >> 8 * k & 255); };
    f.address = at(0) | at(1) << 8;
    if (f.bits == 48) {
        f.tongue = Tongue::Samsung48, f.command = static_cast<long long>(f.raw >> 16);
        if ((at(2) ^ at(3)) != 255 || (at(4) ^ at(5)) != 255) f.flags |= Flash::Wrong;
        else f.command = at(2) | at(4) << 8;
        return true;
    }
    f.tongue = Tongue::Samsung, f.command = at(2) | at(3) << 8;
    if ((at(2) ^ at(3)) == 255) f.command = at(2), f.address = at(0) == at(1) ? at(0) : f.address;
    return true;
}
bool asPanasonic(const std::vector<int>& t, const Flash&, Flash& f) {
    const Manner& m = *mannerOf(Tongue::Panasonic);
    if (t.size() != 100 || !isLight(t[1], m.headLight) || !isDark(t[2], m.headDark) || !readRow(t, 3, m, 48, f.raw)) return false;
    const int maker = static_cast<int>(f.raw & 0xffff), word = static_cast<int>(f.raw >> 16 & 0xffff);
    f.bits = 48, f.tongue = Tongue::Kaseikyo, f.address = word >> 4, f.command = static_cast<long long>(f.raw >> 32 & 255);
    for (const Maker& k : kMakers)
        if (k.number == maker) f.tongue = k.tongue;
    if (f.tongue == Tongue::Kaseikyo) f.extra = maker, f.flags |= Flash::Extra;
    if (makerSum(maker) != (word & 15) || static_cast<int>(f.raw >> 40 & 255) != ((static_cast<int>(f.command) ^ word ^ word >> 8) & 255)) f.flags |= Flash::Wrong;
    return true;
}
bool asDenon(const std::vector<int>& t, const Flash& last, Flash& f) {
    const Manner& m = *mannerOf(Tongue::Denon);
    if (t.size() != 32 || !readRow(t, 1, m, 15, f.raw)) return false;
    const int  frame = static_cast<int>(f.raw >> 13 & 3);
    const bool turnedOver = (frame & 1) && t[0] < 56250 / kStep;  // everything but the address once more, the other way round
    f.bits = 15, f.address = static_cast<int>(f.raw & 31), f.command = static_cast<long long>(f.raw >> 5 & 255);
    f.tongue = frame == 2 || (turnedOver && frame == 1) ? Tongue::Sharp : Tongue::Denon;
    if (turnedOver) {
        f.flags |= Flash::AgainBySelf;
        if ((f.command ^ 255) != last.command) f.flags |= Flash::Wrong;
        f.command = last.command;
    }
    return true;
}
bool asSony(const std::vector<int>& t, const Flash&, Flash& f) {
    const Manner& m = *mannerOf(Tongue::Sony);
    if ((t.size() != 26 && t.size() != 32 && t.size() != 42) || !isLight(t[1], m.headLight) || !isDark(t[2], m.headDark)) return false;
    f.bits = static_cast<int>(t.size() - 2) / 2;
    if (!readRow(t, 3, m, f.bits, f.raw)) return false;
    f.tongue = Tongue::Sony, f.command = static_cast<long long>(f.raw & 127), f.address = static_cast<int>(f.raw >> 7);
    return true;
}
bool asRc5(const std::vector<int>& t, const Flash&, Flash& f) {
    std::vector<int> all{0};  // (its first bit begins with darkness)
    if (t.size() < 9 || t.size() > 30 || !halves(t, 1, kHalf5, all) || !readChanges(all, 0, 14, false, -1, f.raw) || !(f.raw >> 13 & 1)) return false;
    f.raw &= 0x1fff;
    f.bits = 13, f.tongue = Tongue::Rc5, f.address = static_cast<int>(f.raw >> 6 & 31), f.command = static_cast<long long>((f.raw & 63) | (f.raw >> 12 & 1 ? 0 : 64));
    f.flags = Flash::HighFirst | (f.raw >> 11 & 1 ? Flash::Toggle : 0);
    return true;
}
bool asRc6(const std::vector<int>& t, const Flash&, Flash& f) {
    if (t.size() < 12 || !isLight(t[1], kHead6) || !isDark(t[2], 2.0 * kHalf6)) return false;
    std::vector<int> all;
    if (!halves(t, 3, kHalf6, all)) return false;
    std::vector<int> more = all;
    std::uint64_t    raw  = 0;
    if (readChanges(all, 0, 21, true, 4, raw) && raw >> 20 & 1) {
        f.raw = raw & 0xfffff, f.bits = 20, f.tongue = Tongue::Rc6;
        f.flags = Flash::HighFirst | (raw >> 16 & 1 ? Flash::Toggle : 0);
    } else if (readChanges(more, 0, 36, true, 4, raw) && raw >> 35 & 1) {
        f.raw = raw & 0x7ffffffffull, f.bits = 35, f.tongue = Tongue::Rc6a, f.extra = static_cast<int>(raw >> 16 & 0x3fff);
        f.flags = Flash::HighFirst | Flash::Extra | (raw >> 31 & 1 ? Flash::Toggle : 0);
    } else {
        return false;
    }
    f.address = static_cast<int>(f.raw >> 8 & 255), f.command = static_cast<long long>(f.raw & 255);
    return true;
}
bool asLg(const std::vector<int>& t, const Flash&, Flash& f) {
    if (t.size() != 60) return false;
    const Tongue  which = isLight(t[1], 9000) && isDark(t[2], 4200) ? Tongue::Lg : Tongue::Lg2;
    const Manner& m     = *mannerOf(which);
    if (!isLight(t[1], m.headLight) || !isDark(t[2], m.headDark) || !readRow(t, 3, m, 28, f.raw)) return false;
    f.tongue = which, f.bits = 28, f.address = static_cast<int>(f.raw >> 20), f.command = static_cast<long long>(f.raw >> 4 & 0xffff);
    f.flags = Flash::HighFirst | (lowSum(f.command) != static_cast<int>(f.raw & 15) ? Flash::Wrong : 0);
    return true;
}
bool asJvc(const std::vector<int>& t, const Flash& last, Flash& f) {
    const Manner& m = *mannerOf(Tongue::Jvc);
    if (t.size() == 34 && last.tongue == Tongue::Jvc && t[0] * kStep < 65000 && readRow(t, 1, m, 16, f.raw)) f.flags = Flash::Again;  // (without its beginning)
    else if (t.size() != 36 || !isLight(t[1], m.headLight) || !isDark(t[2], m.headDark) || !readRow(t, 3, m, 16, f.raw)) return false;
    f.tongue = Tongue::Jvc, f.bits = 16, f.address = static_cast<int>(f.raw & 255), f.command = static_cast<long long>(f.raw >> 8);
    return true;
}
// Any other one that has two lengths of light or of darkness.
bool asAny(const std::vector<int>& t, const Flash&, Flash& f) {
    if (t.size() < 18) return false;
    int  lows[2] = {1 << 20, 1 << 20}, highs[2] = {0, 0};
    for (size_t k = 3; k < t.size(); ++k) lows[k % 2] = std::min(lows[k % 2], t[k]), highs[k % 2] = std::max(highs[k % 2], t[k]);
    const auto two = [&](int k) { return highs[k] > lows[k] + lows[k] / 2 + 1; };
    const auto fits = [&](size_t k) {  // it is one of the two lengths
        const int i = static_cast<int>(k % 2), x = t[k];
        return !two(i) || std::abs(4 * (x - lows[i])) <= lows[i] + 8 || std::abs(4 * (x - highs[i])) <= highs[i] + 8;
    };
    for (size_t k = 3; k < t.size(); ++k)
        if (!fits(k)) return false;
    if (!two(0) && !two(1)) return false;
    const int  by = two(0) ? 0 : 1, middle = (lows[by] + highs[by]) / 2;  // 0: the pauses say it
    f.bits = static_cast<int>(t.size() / 2) - 1 - (by == 0 ? 1 : 0), f.tongue = by == 0 ? Tongue::Distance : Tongue::Width;
    for (int k = 0; k < f.bits && k < 64; ++k)
        if (t[static_cast<size_t>(3 + 2 * k + (by == 0 ? 1 : 0))] > middle) f.raw |= 1ull << k;
    return true;
}
std::uint32_t numberOf(const std::vector<int>& t) {  // is each length longer, shorter or about the same as the one before the last?
    std::uint32_t h = 2166136261u;
    for (size_t k = 1; k + 2 < t.size(); ++k) h = h * 16777619u ^ (t[k + 2] * 10 < t[k] * 8 ? 0u : t[k] * 10 < t[k + 2] * 8 ? 2u : 1u);
    return h;
}

}  // namespace

const char* tongueName(Tongue t) {
    static const char* const kNames[] = {"UNKNOWN", "PulseWidth", "PulseDistance", "Apple", "Denon", "JVC", "LG", "LG2", "NEC", "NEC2", "Onkyo", "Panasonic", "Kaseikyo", "Kaseikyo_Denon", "Kaseikyo_Sharp", "Kaseikyo_JVC", "Kaseikyo_Mitsubishi",
                                         "RC5", "RC6", "RC6A", "Samsung", "SamsungLG", "Samsung48", "Sharp", "Sony"};
    return t < Tongue::kCount ? kNames[static_cast<size_t>(t)] : "UNKNOWN";
}
double tongueKilohertz(Tongue t) {
    switch (familyOf(t)) {
        case Tongue::Sony: return 40.0;
        case Tongue::Rc5: case Tongue::Rc6: case Tongue::Rc6a: return 36.0;
        case Tongue::Panasonic: return 37.0;
        default: return 38.0;
    }
}
int tonguePeriod(Tongue t) {
    switch (familyOf(t)) {
        case Tongue::Sony: return 45;
        case Tongue::Rc5: return 114;
        case Tongue::Rc6: case Tongue::Rc6a: return 107;
        case Tongue::Panasonic: return 130;
        case Tongue::Jvc: return 65;
        default: return 110;
    }
}

std::uint64_t Flash::asBefore() const { return flags & HighFirst ? raw : turned(raw, std::min(bits, 64)); }

std::vector<double> flashesOfBits(Tongue t, std::uint64_t raw, int bits, bool highFirst, bool head) {
    Strip s;
    bits = std::clamp(bits, 0, 64);
    if (t == Tongue::Rc5) {
        if (head) s.light(kHalf5);
        changes(s, raw, bits, kHalf5, false);
    } else if (t == Tongue::Rc6 || t == Tongue::Rc6a) {
        s.light(kHead6), s.dark(2.0 * kHalf6), s.light(kHalf6), s.dark(kHalf6);
        changes(s, raw, bits, kHalf6, true, bits - 4);
    } else if (const Manner* m = mannerOf(t)) {
        if (head) s.light(m->headLight), s.dark(m->headDark);
        row(s, *m, raw, bits, highFirst);
    }
    return s.done();
}

std::vector<double> flashesOf(const Flash& f, bool again) {
    const auto          a = static_cast<std::uint64_t>(f.address), c = static_cast<std::uint64_t>(f.command);
    const std::uint64_t toggle = f.flags & Flash::Toggle ? 1 : 0;
    const auto          both   = [](std::uint64_t x) { return (x & 255) | ((x & 255) ^ 255) << 8; };  // a byte, and the same the other way round
    switch (f.tongue) {
        case Tongue::Nec: case Tongue::Nec2: case Tongue::Onkyo: case Tongue::Apple: {
            if (again && f.tongue != Tongue::Nec2) return {8960, 2240, 560};
            std::uint64_t to = f.address < 256 && f.tongue != Tongue::Onkyo ? both(a) : a & 0xffff, key = f.command < 256 && f.tongue != Tongue::Onkyo ? both(c) : c & 0xffff;
            if (f.tongue == Tongue::Apple) to = kAppleAddress, key = (c & 255) | static_cast<std::uint64_t>(f.extra & 255) << 8;
            return flashesOfBits(f.tongue, to | key << 16, 32, false);
        }
        case Tongue::Samsung: case Tongue::SamsungLg:
            if (again && f.tongue == Tongue::SamsungLg) return {4480, 4480, 560, 560, 560};
            return flashesOfBits(f.tongue, (f.address < 256 && f.tongue == Tongue::Samsung ? a | a << 8 : a & 0xffff) | (f.command < 256 ? both(c) : c & 0xffff) << 16, 32, false);
        case Tongue::Samsung48: return flashesOfBits(f.tongue, (a & 0xffff) | both(c) << 16 | both(c >> 8) << 32, 48, false);
        case Tongue::Panasonic: case Tongue::Kaseikyo: case Tongue::KaseikyoDenon: case Tongue::KaseikyoSharp: case Tongue::KaseikyoJvc: case Tongue::KaseikyoMitsubishi: {
            int maker = f.extra;
            for (const Maker& k : kMakers)
                if (k.tongue == f.tongue) maker = k.number;
            const std::uint64_t word = (a & 0xfff) << 4 | static_cast<std::uint64_t>(makerSum(maker));
            return flashesOfBits(f.tongue, static_cast<std::uint64_t>(maker & 0xffff) | word << 16 | (c & 255) << 32 | ((c ^ word ^ word >> 8) & 255) << 40, 48, false);
        }
        case Tongue::Denon: case Tongue::Sharp: {
            const std::uint64_t raw = (a & 31) | (c & 255) << 5 | (f.tongue == Tongue::Sharp ? 0x4000u : 0u);
            return flashesOfBits(f.tongue, again ? raw ^ 0x7fe0 : raw, 15, false, false);
        }
        case Tongue::Jvc: return flashesOfBits(f.tongue, (a & 255) | (c & 255) << 8, 16, false, !again);
        case Tongue::Lg: case Tongue::Lg2:
            if (again) return {f.tongue == Tongue::Lg ? 9000.0 : 9500.0, 2250, 500};
            return flashesOfBits(f.tongue, (a & 255) << 20 | (c & 0xffff) << 4 | static_cast<std::uint64_t>(lowSum(f.command)), 28, true);
        case Tongue::Sony: return flashesOfBits(f.tongue, (c & 127) | (a & 0x1fff) << 7, f.bits > 0 ? f.bits : 12, false);
        case Tongue::Rc5: return flashesOfBits(f.tongue, (f.command < 64 ? 0x1000u : 0u) | toggle << 11 | (a & 31) << 6 | (c & 63), 13, true);
        case Tongue::Rc6: return flashesOfBits(f.tongue, toggle << 16 | (a & 255) << 8 | (c & 255), 20, true);
        case Tongue::Rc6a: return flashesOfBits(f.tongue, 6ull << 32 | toggle << 31 | 1ull << 30 | static_cast<std::uint64_t>(f.extra & 0x3fff) << 16 | (a & 255) << 8 | (c & 255), 35, true);
        default: return {};
    }
}

template <class... T>
constexpr unsigned bitsOf(T... t) {
    return (0u | ... | (1u << static_cast<int>(t)));
}
bool understood(const std::vector<int>& ticks, const Flash& last, Flash& f, unsigned only) {
    static constexpr struct {
        bool (*reads)(const std::vector<int>&, const Flash&, Flash&);
        int      again;  // µs: a pause no longer than this, and the same once more, mean that the key stays down; 0: that is said in another way
        unsigned gives;  // what it may find
    } kAll[] = {{asNec, 70100, bitsOf(Tongue::Nec, Tongue::Nec2, Tongue::Onkyo, Tongue::Apple)},
                {asPanasonic, 92500, bitsOf(Tongue::Panasonic, Tongue::Kaseikyo, Tongue::KaseikyoDenon, Tongue::KaseikyoSharp, Tongue::KaseikyoJvc, Tongue::KaseikyoMitsubishi)},
                {asDenon, 56250, bitsOf(Tongue::Denon, Tongue::Sharp)}, {asSony, 24000, bitsOf(Tongue::Sony)}, {asRc5, 125571, bitsOf(Tongue::Rc5)}, {asRc6, 133750, bitsOf(Tongue::Rc6, Tongue::Rc6a)},
                {asLg, 0, bitsOf(Tongue::Lg, Tongue::Lg2)}, {asJvc, 0, bitsOf(Tongue::Jvc)}, {asSamsung, 137500, bitsOf(Tongue::Samsung, Tongue::SamsungLg, Tongue::Samsung48)}, {asAny, 100000, bitsOf(Tongue::Width, Tongue::Distance)}};
    for (const auto& k : kAll) {
        f = Flash();
        if (!(only & k.gives) || !k.reads(ticks, last, f)) continue;
        const bool same = k.again > 0 && ticks[0] < k.again / kStep && familyOf(f.tongue) == familyOf(last.tongue) && f.address == last.address && f.command == last.command && !(f.flags & (Flash::Again | Flash::AgainBySelf));
        if (same && (f.tongue != Tongue::Denon && f.tongue != Tongue::Sharp) && (f.raw != 0 || f.bits > 0)) {
            f.flags |= Flash::Again;
            if (f.tongue == Tongue::Nec) f.tongue = Tongue::Nec2, f.flags |= Flash::OtherAgain;
        }
        return true;
    }
    f     = Flash();
    f.raw = numberOf(ticks);
    return false;
}

// ---- What is written on a remote control ----------------------------------------------------------------------------------
const RemoteKind& remoteKind(int which) {
    const auto set = [](const char* name, Tongue t, int address, std::initializer_list<int> c) {  // digits 0 to 9, on and off, mute, louder, softer, channel up, channel down
        const int*        n = c.begin();
        const RemoteKind k{name, t, address, 3, 6,
                           {{"ON", n[10], 0, 0}, {"MUTE", n[11], 2, 0}, {"1", n[1], 0, 1}, {"2", n[2], 1, 1}, {"3", n[3], 2, 1}, {"4", n[4], 0, 2}, {"5", n[5], 1, 2}, {"6", n[6], 2, 2}, {"7", n[7], 0, 3}, {"8", n[8], 1, 3}, {"9", n[9], 2, 3},
                            {"VOL+", n[12], 0, 4}, {"0", n[0], 1, 4}, {"CH+", n[14], 2, 4}, {"VOL-", n[13], 0, 5}, {"CH-", n[15], 2, 5}}};
        return k;
    };
    static const RemoteKind kKinds[kRemoteKinds] = {
        {"21 keys", Tongue::Nec, 0, 3, 7,
         {{"CH-", 0x45, 0, 0}, {"CH", 0x46, 1, 0}, {"CH+", 0x47, 2, 0}, {"|<<", 0x44, 0, 1}, {">>|", 0x40, 1, 1}, {">||", 0x43, 2, 1}, {"-", 0x07, 0, 2}, {"+", 0x15, 1, 2}, {"EQ", 0x09, 2, 2}, {"0", 0x16, 0, 3}, {"100+", 0x19, 1, 3}, {"200+", 0x0d, 2, 3},
          {"1", 0x0c, 0, 4}, {"2", 0x18, 1, 4}, {"3", 0x5e, 2, 4}, {"4", 0x08, 0, 5}, {"5", 0x1c, 1, 5}, {"6", 0x5a, 2, 5}, {"7", 0x42, 0, 6}, {"8", 0x52, 1, 6}, {"9", 0x4a, 2, 6}}},
        {"17 keys", Tongue::Nec, 0, 3, 7,
         {{"up", 0x18, 1, 0}, {"left", 0x08, 0, 1}, {"OK", 0x1c, 1, 1}, {"right", 0x5a, 2, 1}, {"down", 0x52, 1, 2}, {"1", 0x45, 0, 3}, {"2", 0x46, 1, 3}, {"3", 0x47, 2, 3}, {"4", 0x44, 0, 4}, {"5", 0x40, 1, 4}, {"6", 0x43, 2, 4},
          {"7", 0x07, 0, 5}, {"8", 0x15, 1, 5}, {"9", 0x09, 2, 5}, {"*", 0x16, 0, 6}, {"0", 0x19, 1, 6}, {"#", 0x0d, 2, 6}}},
        set("Samsung", Tongue::Samsung, 7, {17, 4, 5, 6, 8, 9, 10, 12, 13, 14, 2, 15, 7, 11, 18, 16}),
        set("Sony", Tongue::Sony, 1, {9, 0, 1, 2, 3, 4, 5, 6, 7, 8, 21, 20, 18, 19, 16, 17}),
        set("RC5", Tongue::Rc5, 0, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 13, 16, 17, 32, 33}),
        set("RC6", Tongue::Rc6, 0, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 13, 16, 17, 32, 33})};
    return kKinds[std::clamp(which, 0, kRemoteKinds - 1)];
}

}  // namespace ckt
