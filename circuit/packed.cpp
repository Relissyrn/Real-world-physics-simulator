// =============================================================================
//  circuit/packed.cpp  -  data that have been packed to be smaller
// =============================================================================
//  'deflate' as RFC 1951 describes it. Files come from anywhere: nothing in them is
//  taken for granted, neither how long they are nor that their codes make sense.
// =============================================================================
#include "packed.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace ckt {
namespace {

struct Reader {
    const std::string& in;
    size_t             at;
    unsigned           held = 0;
    int                have = 0;
    bool               over = false;  // more was wanted than there is

    unsigned bits(int n) {
        while (have < n) {
            if (at >= in.size()) over = true;
            else held |= static_cast<unsigned>(static_cast<unsigned char>(in[at])) << have;
            ++at, have += 8;
        }
        const unsigned r = held & ((1u << n) - 1u);
        return held >>= n, have -= n, r;
    }
};
// Codes of up to 15 bits, the frequent ones short: given by how long each of them is.
struct Codes {
    std::array<unsigned short, 16> many{};
    std::vector<unsigned short>    signs;
    bool make(const unsigned char* length, size_t n) {
        many.fill(0), signs.assign(n, 0);
        for (size_t i = 0; i < n; ++i) ++many[length[i]];
        many[0]   = 0;
        int spare = 1;
        for (size_t k = 1; k < 16; ++k)
            if ((spare = spare * 2 - many[k]) < 0) return false;
        std::array<unsigned short, 16> first{};
        for (size_t k = 1; k < 15; ++k) first[k + 1] = static_cast<unsigned short>(first[k] + many[k]);
        for (size_t i = 0; i < n; ++i)
            if (length[i]) signs[first[length[i]]++] = static_cast<unsigned short>(i);
        return true;
    }
    int next(Reader& r) const {
        int code = 0, first = 0, index = 0;
        for (size_t k = 1; k < 16; ++k) {
            code |= static_cast<int>(r.bits(1));
            if (code - many[k] < first) return signs[static_cast<size_t>(index + code - first)];
            index += many[k], first = (first + many[k]) * 2, code *= 2;
        }
        return -1;
    }
};

bool unpack(Reader& r, std::string& out, size_t most) {
    static const unsigned short kLong[]  = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const unsigned char  kLong2[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const unsigned short kFar[]   = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const unsigned char  kFar2[]  = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    static const unsigned char  kOrder[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    const std::string& in = r.in;
    for (bool last = false; !last;) {
        last = r.bits(1) != 0;
        const unsigned how = r.bits(2);
        if (r.over || how == 3) return false;
        if (how == 0) {  // as it is
            r.at -= static_cast<size_t>(r.have / 8), r.held = 0, r.have = 0;
            if (r.at + 4 > in.size()) return r.over = true, false;
            const auto     byte = [&](size_t i) { return static_cast<unsigned>(static_cast<unsigned char>(in[r.at + i])); };
            const unsigned n    = byte(0) | byte(1) << 8;
            if ((n ^ 0xFFFFu) != (byte(2) | byte(3) << 8)) return false;
            r.at += 4;
            if (n > in.size() - r.at) return r.over = true, false;
            if (n > most - out.size()) return false;
            out.append(in, r.at, n), r.at += n;
            continue;
        }
        std::array<unsigned char, 320> length{};
        size_t                         signs = 288, fars = 30;
        if (how == 1) {  // with the usual codes
            for (size_t i = 0; i < 288; ++i) length[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            for (size_t i = 0; i < 30; ++i) length[288 + i] = 5;
        } else {
            signs = r.bits(5) + 257, fars = r.bits(5) + 1;
            const size_t n = r.bits(4) + 4;
            if (signs > 286 || fars > 30) return false;
            std::array<unsigned char, 19> first{};
            for (size_t i = 0; i < n; ++i) first[kOrder[i]] = static_cast<unsigned char>(r.bits(3));
            Codes c;
            if (!c.make(first.data(), first.size())) return false;
            for (size_t i = 0; i < signs + fars;) {
                const int s = c.next(r);
                if (s < 0 || r.over) return false;
                if (s < 16) {
                    length[i++] = static_cast<unsigned char>(s);
                    continue;
                }
                if (s == 16 && i == 0) return false;
                const unsigned char same = s == 16 ? length[i - 1] : static_cast<unsigned char>(0);
                const size_t        many = s == 16 ? 3 + r.bits(2) : s == 17 ? 3 + r.bits(3) : 11 + r.bits(7);
                if (i + many > signs + fars) return false;
                for (size_t k = 0; k < many; ++k) length[i++] = same;
            }
            if (length[256] == 0) return false;
        }
        Codes text, back;
        if (!text.make(length.data(), signs) || !back.make(length.data() + signs, fars)) return false;
        for (;;) {
            const int s = text.next(r);
            if (s < 0 || r.over || out.size() > most) return false;
            if (s < 256) {
                out += static_cast<char>(s);
                continue;
            }
            if (s == 256) break;
            const size_t k = static_cast<size_t>(s - 257);
            if (k >= 29) return false;
            const size_t n = kLong[k] + r.bits(kLong2[k]);
            const int    f = back.next(r);
            if (f < 0 || f >= 30) return false;
            const size_t far2 = kFar[f] + r.bits(kFar2[f]);
            if (r.over || far2 > out.size() || n > most - out.size()) return false;
            for (size_t i = 0; i < n; ++i) out += out[out.size() - far2];
        }
    }
    return !r.over && out.size() <= most;
}

}  // namespace

bool inflate(const std::string& in, size_t from, std::string& out, size_t most, size_t* end) {
    Reader r{in, from};
    out.clear();
    const bool fine = unpack(r, out, most);
    if (end) *end = fine ? r.at - static_cast<size_t>(r.have / 8) : r.over ? in.size() : 0;
    return fine;
}

// With the words that everybody knows: what has just been there, up to 258 bytes of it, is only named.
std::string deflated(const std::string& in) {
    using U8  = unsigned char;
    using U32 = std::uint32_t;
    std::string   out;
    std::uint64_t bits = 0;
    int           have = 0;
    const auto    put  = [&](U32 v, int n) {
        bits |= static_cast<std::uint64_t>(v) << have, have += n;
        for (; have >= 8; have -= 8, bits >>= 8) out += static_cast<char>(bits & 255);
    };
    const auto word = [&](U32 v, int n) {  // Huffman's words come with their highest bit first
        U32 r = 0;
        for (int k = 0; k < n; ++k) r |= (v >> k & 1) << (n - 1 - k);
        put(r, n);
    };
    const auto letter = [&](int v) {
        if (v < 144) word(static_cast<U32>(0x30 + v), 8);
        else if (v < 256) word(static_cast<U32>(0x190 + v - 144), 9);
        else if (v < 280) word(static_cast<U32>(v - 256), 7);
        else word(static_cast<U32>(0xc0 + v - 280), 8);
    };
    static const int kLong[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const int kFar[30]  = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    put(3, 3);  // the last block, and it has the known words
    std::vector<int> heads(32768, -1);
    const auto       at = [&](size_t k) { return static_cast<U8>(in[k]); };
    for (size_t k = 0; k < in.size();) {
        size_t n = 0, back = 0;
        if (k + 3 < in.size()) {
            const size_t h   = (static_cast<size_t>(at(k)) * 2654435761u ^ static_cast<size_t>(at(k + 1)) * 40503u ^ static_cast<size_t>(at(k + 2)) * 977u ^ static_cast<size_t>(at(k + 3)) * 31u) & 32767;
            const int    was = heads[h];
            heads[h]         = static_cast<int>(k);
            if (was >= 0 && k - static_cast<size_t>(was) <= 32768) {
                back = k - static_cast<size_t>(was);
                while (n < 258 && k + n < in.size() && in[k + n] == in[static_cast<size_t>(was) + n]) ++n;
            }
        }
        if (n < 4) {
            letter(at(k)), ++k;
            continue;
        }
        int l = 28, d = 29;
        while (kLong[l] > static_cast<int>(n)) --l;
        while (kFar[d] > static_cast<int>(back)) --d;
        letter(257 + l), put(static_cast<U32>(static_cast<int>(n) - kLong[l]), l < 8 || l == 28 ? 0 : l / 4 - 1);
        word(static_cast<U32>(d), 5), put(static_cast<U32>(static_cast<int>(back) - kFar[d]), d < 4 ? 0 : d / 2 - 1);
        k += n;
    }
    letter(256);
    if (have) put(0, 8 - have);
    return out;
}
std::uint32_t adler(const std::string& in, std::uint32_t before) {
    std::uint32_t a = before & 0xffff, b = before >> 16;
    for (const char c : in) a = (a + static_cast<unsigned char>(c)) % 65521, b = (b + a) % 65521;
    return b << 16 | a;
}

}  // namespace ckt
