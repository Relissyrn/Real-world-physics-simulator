// =============================================================================
//  circuit/infrared.hpp  -  the languages of remote controls
// =============================================================================
//  A remote control sends flashes: for some hundred microseconds its LED flickers,
//  some 38,000 times a second, then it is dark. How long the flashes and the pauses
//  last is what it says, and there are many ways to say it. Here they are turned into
//  a device's address and a key's number, and back.
//
//  The numbers are those that Arduino's library IRremote documents for each of them.
// =============================================================================
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ckt {

// With the numbers that IRremote gives them (version 4).
enum class Tongue {
    Unknown, Width, Distance, Apple, Denon, Jvc, Lg, Lg2, Nec, Nec2, Onkyo, Panasonic, Kaseikyo, KaseikyoDenon, KaseikyoSharp, KaseikyoJvc, KaseikyoMitsubishi,
    Rc5, Rc6, Rc6a, Samsung, SamsungLg, Samsung48, Sharp, Sony, kCount
};
const char* tongueName(Tongue t);                 // as IRremote prints it
double      tongueKilohertz(Tongue t);            // how quickly its flashes flicker
int         tonguePeriod(Tongue t);               // ms from one message to the next while a key stays down

struct Flash {                                    // what is said with one press of a key
    // (as in IRremote's IRData::flags)
    enum { Again = 1, AgainBySelf = 2, Wrong = 4, Toggle = 8, Extra = 16, OtherAgain = 32, Overflow = 64, HighFirst = 128 };
    Tongue        tongue  = Tongue::Unknown;
    int           address = 0;
    long long     command = 0;
    int           extra   = 0;                    // who made it (Kaseikyo), or for whom (RC6A)
    int           bits    = 0;
    int           flags   = 0;
    std::uint64_t raw     = 0;                    // all its bits: the first one that came is the lowest, or with HighFirst the highest
    std::uint64_t asBefore() const;               // the first one the highest in any case, as in IRremote before version 3
};

// µs of light, darkness, light ... It begins and ends with light. 'again': what follows while the key stays down, if that is
// something else than the whole message; 'toggle': the bit that tells a second press from a key that stays down.
std::vector<double> flashesOf(const Flash& f, bool again = false);
// The same for bits that are given as they are, in the manner of one of the languages.
std::vector<double> flashesOfBits(Tongue t, std::uint64_t raw, int bits, bool highFirst, bool head = true);

// A message as a receiver has measured it: in steps of 50 µs the pause before it, then light, darkness, light ...
// 'last': what came before, which a repetition leaves out. 'only': the languages that count, a bit for each. False: it is in none of
// these, and f.raw is a number made of its lengths, which is at least the same each time.
bool understood(const std::vector<int>& ticks, const Flash& last, Flash& f, unsigned only = ~0u);

// ---- What is written on a remote control ----------------------------------------------------------------------------------
struct RemoteKey {
    const char* label;
    int         command;
    int         x, y;       // its place: column and row
};
struct RemoteKind {
    const char*            name;
    Tongue                 tongue;
    int                    address;  // the usual one
    int                    columns, rows;
    std::vector<RemoteKey> keys;
};
const RemoteKind& remoteKind(int which);
constexpr int     kRemoteKinds = 6;

}  // namespace ckt
