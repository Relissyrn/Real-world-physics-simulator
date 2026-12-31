// =============================================================================
//  circuit/bytes.cpp  -  bytes, bytearray, memoryview, struct and binascii
// =============================================================================
//  What goes over a bus is a row of bytes. Here are the ways in which Python makes
//  them of numbers and texts, and numbers and texts of them.
// =============================================================================
#include "machine.hpp"

#include <algorithm>
#include <climits>

namespace ckt {
namespace {

const std::string& text(const Value& v) { return static_cast<Str*>(v.o)->s; }
Bytes&             raw(const Value& v) { return *static_cast<Bytes*>(v.o); }
Bytes&             mine(const Call& c) { return raw(c.self); }
bool               isText(const Value* v) { return v && v->is(Sort::Str); }

Did needs(Call& c, const std::string& what) { return c.raise("TypeError", what); }

// ---- Methods -------------------------------------------------------------------------------------------------------------------
Bytes::Kind like(const Bytes& b) { return b.kind == Bytes::Array ? Bytes::Array : Bytes::Fixed; }

// An argument that is a row of bytes, or one number for a single byte.
bool part(Call& c, int i, std::string& s, bool number = false) {
    const Value* v = c.get(i, nullptr);
    if (v && v->is(Sort::Bytes)) return s = raw(*v).text(), true;
    if (v && number && v->whole() && v->i >= 0 && v->i < 256) return s = std::string(1, static_cast<char>(v->i)), true;
    return needs(c, std::string("a bytes-like object is required, not '") + (v ? c.m.typeName(*v) : "NoneType") + "'"), false;
}
Did bDecode(Call& c) {
    const Value *     how = c.get(0, "encoding"), *errors = c.get(1, "errors");
    std::string       wrong;
    const std::string s = decoded(mine(c).text(), isText(how) ? text(*how) : "utf-8", !isText(errors) || text(*errors) == "strict", wrong);
    c.m.toil(s.size());
    if (!wrong.empty()) return c.raise(wrong.compare(0, 7, "unknown") == 0 ? "LookupError" : c.m.language == Language::Python ? "UnicodeDecodeError" : "UnicodeError", wrong);
    return c.give(c.m.str(s));
}
Did bHex(Call& c) {
    static const char* const kHex = "0123456789abcdef";
    const std::string        s    = mine(c).text();
    const Value*             sep  = c.get(0, "sep");
    std::string              r;
    for (size_t i = 0; i < s.size(); ++i) {
        if (i && isText(sep)) r += text(*sep);
        r += kHex[static_cast<unsigned char>(s[i]) >> 4], r += kHex[s[i] & 15];
    }
    c.m.toil(r.size());
    return c.give(c.m.str(std::move(r)));
}
// The part from 'start' to 'end', the second and third argument.
bool between(Call& c, size_t& from, size_t& to) {
    const long long n = static_cast<long long>(mine(c).size());
    long long       a = c.whole(1, nullptr, 0), b = c.whole(2, nullptr, n);
    a = a < 0 ? std::max(0ll, a + n) : a, b = std::min(n, b < 0 ? std::max(0ll, b + n) : b);
    from = static_cast<size_t>(a), to = static_cast<size_t>(std::max(a, b));
    return a <= b;
}
template <bool Must, bool Last>
Did bFind(Call& c) {
    std::string what;
    size_t      from, to, at = std::string::npos;
    if (!part(c, 0, what, true)) return Did::Raise;
    const std::string s = mine(c).text();
    if (between(c, from, to))
        for (size_t k = c.m.search(s, what, from); k != std::string::npos && k + what.size() <= to; k = c.m.search(s, what, k + 1)) {
            at = k;
            if constexpr (!Last) break;
        }
    if (at == std::string::npos) return Must ? c.raise("ValueError", "subsection not found") : c.give(Value::of(-1));
    return c.give(Value::of(static_cast<long long>(at)));
}
Did bCount(Call& c) {
    std::string what;
    if (!part(c, 0, what, true)) return Did::Raise;
    if (what.empty()) return needs(c, "count() needs at least one byte");
    const std::string s = mine(c).text();
    long long         n = 0;
    for (size_t at = c.m.search(s, what); at != std::string::npos; at = c.m.search(s, what, at + what.size())) ++n;
    return c.give(Value::of(n));
}
template <bool End>
Did bStarts(Call& c) {
    std::string what;
    if (!part(c, 0, what)) return Did::Raise;
    const Bytes& b = mine(c);
    return c.give(Value::of(what.size() <= b.size() && std::memcmp(b.data() + (End ? b.size() - what.size() : 0), what.data(), what.size()) == 0));
}
template <int Side>
Did bStrip(Call& c) {
    std::string which = std::string(" \t\r\n\f\v");
    if (c.n > 0 && !c.pos[0].isNone() && !part(c, 0, which)) return Did::Raise;
    const std::string s = mine(c).text();
    size_t            a = 0, b = s.size();
    if constexpr (Side <= 0)
        while (a < b && which.find(s[a]) != std::string::npos) ++a;
    if constexpr (Side >= 0)
        while (b > a && which.find(s[b - 1]) != std::string::npos) --b;
    return c.give(c.m.data(s.substr(a, b - a), like(mine(c))));
}
Did bSplit(Call& c) {
    const std::string  s    = mine(c).text();
    const Value*       by   = c.get(0, "sep");
    long long          most = c.whole(1, "maxsplit", -1);
    std::vector<Value> v;
    const auto         give = [&](size_t a, size_t n) { v.push_back(c.m.data(s.substr(a, n), like(mine(c)))); };
    if (by && !by->isNone()) {
        std::string sep;
        if (!part(c, 0, sep)) return Did::Raise;
        if (sep.empty()) return c.raise("ValueError", "empty separator");
        size_t from = 0;
        for (size_t at; most-- != 0 && (at = c.m.search(s, sep, from)) != std::string::npos; from = at + sep.size()) give(from, at - from);
        give(from, std::string::npos);
    } else {
        for (size_t i = 0;;) {
            while (i < s.size() && std::strchr(" \t\r\n", s[i]) && s[i]) ++i;
            if (i >= s.size()) break;
            size_t j = most-- == 0 ? s.size() : i;
            while (j < s.size() && !(std::strchr(" \t\r\n", s[j]) && s[j])) ++j;
            give(i, j - i), i = j;
        }
    }
    return c.give(c.m.list(std::move(v)));
}
Did bSplitRight(Call& c) {
    std::string sep;
    if (c.n < 1 || c.pos[0].isNone()) return bSplit(c);
    if (!part(c, 0, sep)) return Did::Raise;
    if (sep.empty()) return c.raise("ValueError", "empty separator");
    const std::string  s    = mine(c).text();
    long long          most = c.whole(1, "maxsplit", -1);
    std::vector<Value> v;
    size_t             end = s.size();
    for (size_t at; most-- != 0 && end >= sep.size() && (at = s.rfind(sep, end - sep.size())) != std::string::npos; end = at) v.push_back(c.m.data(s.substr(at + sep.size(), end - at - sep.size()), like(mine(c))));
    v.push_back(c.m.data(s.substr(0, end), like(mine(c))));
    std::reverse(v.begin(), v.end());
    return c.m.toil(s.size()), c.give(c.m.list(std::move(v)));
}
Did bLines(Call& c) {
    const std::string  s    = mine(c).text();
    const bool         keep = c.yes(0, "keepends", false);
    std::vector<Value> v;
    for (size_t from = 0; from < s.size();) {
        size_t       end  = std::min(s.find_first_of("\r\n", from), s.size());
        const size_t next = end < s.size() ? end + (s[end] == '\r' && end + 1 < s.size() && s[end + 1] == '\n' ? 2 : 1) : end;
        v.push_back(c.m.data(s.substr(from, (keep ? next : end) - from), like(mine(c)))), from = next;
    }
    return c.m.toil(s.size()), c.give(c.m.list(std::move(v)));
}
template <bool Last>
Did bPartition(Call& c) {
    std::string by;
    if (!part(c, 0, by)) return Did::Raise;
    if (by.empty()) return c.raise("ValueError", "empty separator");
    const std::string s    = mine(c).text();
    const size_t      at   = Last ? s.rfind(by) : c.m.search(s, by, 0);
    const auto        some = [&c](const std::string& x) { return c.m.data(x, like(mine(c))); };
    if (at == std::string::npos) return c.give(c.m.list({some(Last ? "" : s), some(""), some(Last ? s : "")}, Sort::Tuple));
    return c.give(c.m.list({some(s.substr(0, at)), some(by), some(s.substr(at + by.size()))}, Sort::Tuple));
}
template <bool End>
Did bRemove(Call& c) {
    std::string t;
    if (!part(c, 0, t)) return Did::Raise;
    const std::string s  = mine(c).text();
    const bool        is = t.size() <= s.size() && s.compare(End ? s.size() - t.size() : 0, t.size(), t) == 0;
    return c.give(c.m.data(!is ? s : End ? s.substr(0, s.size() - t.size()) : s.substr(t.size()), like(mine(c))));
}
Did bJoin(Call& c) {
    std::vector<Value> v;
    if (c.n != 1) return needs(c, "join() needs a list of bytes");
    if (!c.m.iterate(c.pos[0], v)) return Did::Raise;
    std::string s;
    for (size_t i = 0; i < v.size(); ++i) {
        if (!v[i].is(Sort::Bytes)) return needs(c, "sequence item " + std::to_string(i) + ": expected a bytes-like object, " + c.m.typeName(v[i]) + " found");
        if (i) s += mine(c).text();
        s += raw(v[i]).text();
        if (s.size() > kLongestData) return c.raise("MemoryError", "these are too many bytes");
    }
    return c.give(c.m.data(std::move(s), like(mine(c))));
}
Did bReplace(Call& c) {
    std::string a, b;
    if (!part(c, 0, a) || !part(c, 1, b)) return Did::Raise;
    if (a.empty()) return needs(c, "replace() needs at least one byte to look for");
    const std::string s    = mine(c).text();
    long long         most = c.whole(2, "count", -1);
    std::string       r;
    size_t            from = 0;
    for (size_t at; most-- != 0 && (at = c.m.search(s, a, from)) != std::string::npos; from = at + a.size()) {
        r.append(s, from, at - from).append(b);
        if (r.size() > kLongestData) return c.raise("MemoryError", "these are too many bytes");
    }
    return c.give(c.m.data(r.append(s, from, std::string::npos), like(mine(c))));
}
template <bool Up>
Did bCase(Call& c) {
    std::string s = mine(c).text();
    for (char& k : s)
        if (Up ? k >= 'a' && k <= 'z' : k >= 'A' && k <= 'Z') k = static_cast<char>(k ^ 32);
    return c.give(c.m.data(std::move(s), like(mine(c))));
}
template <bool Digits>
Did bIs(Call& c) {
    const std::string s = mine(c).text();
    return c.give(Value::of(!s.empty() && std::all_of(s.begin(), s.end(), [](char k) { return Digits ? k >= '0' && k <= '9' : (k | 32) >= 'a' && (k | 32) <= 'z'; })));
}
// The rest of what a text can do: of a row of bytes only the letters of ASCII are letters.
bool isUp(char k) { return k >= 'A' && k <= 'Z'; }
bool isLow(char k) { return k >= 'a' && k <= 'z'; }
template <int What>  // 0: isalnum, 1: isascii, 2: islower, 3: isupper, 4: isspace, 5: istitle
Did bIsMore(Call& c) {
    const std::string s  = mine(c).text();
    bool              ok = What == 1 || !s.empty(), word = false, any = What == 0 || What == 1 || What == 4;
    for (const char k : s) {
        const bool up = isUp(k), low = isLow(k);
        switch (What) {
            case 0: ok = ok && (up || low || (k >= '0' && k <= '9')); break;
            case 1: ok = ok && static_cast<unsigned char>(k) < 128; break;
            case 2: ok = ok && !up, any = any || low; break;
            case 3: ok = ok && !low, any = any || up; break;
            case 4: ok = ok && ((k >= '\t' && k <= '\r') || k == ' '); break;
            default: ok = ok && (!up || !word) && (!low || word), word = up || low, any = any || word;
        }
    }
    return c.give(Value::of(ok && any));
}
template <int What>  // 0: capitalize, 1: title, 2: swapcase
Did bCaseMore(Call& c) {
    std::string s    = mine(c).text();
    bool        word = false;
    for (char& k : s) {
        const bool up = isUp(k), low = isLow(k);
        if (What == 2 ? up || low : word ? up : low) k = static_cast<char>(k ^ 32);
        word = What == 0 || up || low;
    }
    return c.give(c.m.data(std::move(s), like(mine(c))));
}
template <int Side>  // -1: ljust, 0: center, 1: rjust, 2: zfill
Did bJust(Call& c) {
    std::string     s = mine(c).text(), with(1, Side == 2 ? '0' : ' ');
    const long long wide = c.whole(0, nullptr, 0), lacks = wide - static_cast<long long>(s.size());
    if (c.n > 1 && Side != 2 && !part(c, 1, with)) return Did::Raise;
    if (with.size() != 1) return needs(c, "the filling must be a single byte");
    if (lacks <= 0) return c.give(c.m.data(std::move(s), like(mine(c))));
    if (lacks > static_cast<long long>(kLongestData)) return c.raise("MemoryError", "these are too many bytes");
    const auto   all  = static_cast<size_t>(lacks);
    const size_t left = Side == -1 ? 0 : Side == 0 ? all / 2 + (all & static_cast<size_t>(wide) & 1) : all;
    const size_t at   = Side == 2 && !s.empty() && (s[0] == '-' || s[0] == '+') ? 1 : 0;  // (behind the sign)
    s.insert(at, left, with[0]), s.append(all - left, with[0]);
    c.m.toil(s.size());
    return c.give(c.m.data(std::move(s), like(mine(c))));
}
Did bExpandTabs(Call& c) {
    const long long by = c.whole(0, "tabsize", 8);
    std::string     r;
    long long       at = 0;
    for (const char k : mine(c).text()) {
        for (long long n = k == '\t' && by > 0 ? by - at % by : 0; n > 0; --n) r += ' ', ++at;
        if (k != '\t') r += k, at = k == '\n' || k == '\r' ? 0 : at + 1;
        if (r.size() > kLongestData) return c.raise("MemoryError", "these are too many bytes");
    }
    return c.give(c.m.data(std::move(r), like(mine(c))));
}
Did bTranslate(Call& c) {  // by what bytes.maketrans() gives; what 'delete' names goes
    std::string  by, without, r;
    const Value* gone = c.get(1, "delete");
    if (c.n < 1 || (!c.pos[0].isNone() && !part(c, 0, by)) || (gone && !bytesIn(c, *gone, without, "delete"))) return c.n < 1 ? needs(c, "translate() needs a table of 256 bytes") : Did::Raise;
    if (!c.pos[0].isNone() && by.size() != 256) return c.raise("ValueError", "translation table must be 256 characters long");
    for (const char k : mine(c).text())
        if (without.find(k) == std::string::npos) r += by.empty() ? k : by[static_cast<unsigned char>(k)];
    c.m.toil(r.size());
    return c.give(c.m.data(std::move(r), like(mine(c))));
}
Did bToList(Call& c) {
    std::vector<Value> v;
    return c.m.iterate(c.self, v) ? c.give(c.m.list(std::move(v))) : Did::Raise;
}
Did bToBytes(Call& c) { return c.give(c.m.data(mine(c).text())); }
Did bCopy(Call& c) { return c.give(c.m.data(mine(c).text(), like(mine(c)))); }

// Of a bytearray only.
bool byteIn(Call& c, const Value* v, char& b) {
    if (!v || !v->whole()) return needs(c, v ? std::string("'") + c.m.typeName(*v) + "' object cannot be interpreted as an integer" : "a number is missing"), false;
    if (v->i < 0 || v->i > 255) return c.raise("ValueError", "byte must be in range(0, 256)"), false;
    return b = static_cast<char>(v->i), true;
}
bool room(Call& c, size_t more) {
    if (mine(c).size() + more > kLongestData) return c.raise("MemoryError", "these are too many bytes"), false;
    return c.m.hold(more), true;
}
Did aAppend(Call& c) {
    char b;
    if (!byteIn(c, c.get(0, nullptr), b) || !room(c, 1)) return Did::Raise;
    return mine(c).all->push_back(b), c.nothing();
}
Did aExtend(Call& c) {
    std::string s;
    if (c.n != 1) return needs(c, "extend() needs bytes, or a list of numbers");
    if (!bytesIn(c, c.pos[0], s, "extend()") || !room(c, s.size())) return Did::Raise;
    return mine(c).all->append(s), c.nothing();
}
Did aInsert(Call& c) {
    char            b;
    const long long n = static_cast<long long>(mine(c).size()), i = c.whole(0, nullptr, 0);
    if (!byteIn(c, c.get(1, nullptr), b) || !room(c, 1)) return Did::Raise;
    mine(c).all->insert(static_cast<size_t>(std::clamp(i < 0 ? i + n : i, 0ll, n)), 1, b);
    return c.nothing();
}
Did aPop(Call& c) {
    const long long n = static_cast<long long>(mine(c).size()), k = c.whole(0, nullptr, -1), i = k < 0 ? k + n : k;
    if (i < 0 || i >= n) return c.raise("IndexError", n ? "pop index out of range" : "pop from empty bytearray");
    const int b = static_cast<unsigned char>(mine(c).data()[i]);
    mine(c).all->erase(static_cast<size_t>(i), 1);
    return c.give(Value::of(b));
}
Did aRemove(Call& c) {
    char b;
    if (!byteIn(c, c.get(0, nullptr), b)) return Did::Raise;
    const size_t at = mine(c).all->find(b);
    if (at == std::string::npos) return c.raise("ValueError", "value not found in bytearray");
    return mine(c).all->erase(at, 1), c.nothing();
}
Did aClear(Call& c) { return mine(c).all->clear(), c.nothing(); }
Did aReverse(Call& c) { return std::reverse(mine(c).all->begin(), mine(c).all->end()), c.nothing(); }

struct Named {
    const char* name;
    NativeFn    fn;
    int         of;  // 0: all, 1: a bytearray, 2: a memoryview, 3: not a memoryview
};
const Named kMethods[] = {
    {"decode", bDecode, 3}, {"hex", bHex, 0}, {"find", bFind<false, false>, 3}, {"index", bFind<true, false>, 3}, {"rfind", bFind<false, true>, 3}, {"rindex", bFind<true, true>, 3}, {"count", bCount, 3},
    {"startswith", bStarts<false>, 3}, {"endswith", bStarts<true>, 3}, {"strip", bStrip<0>, 3}, {"lstrip", bStrip<-1>, 3}, {"rstrip", bStrip<1>, 3}, {"split", bSplit, 3}, {"join", bJoin, 3},
    {"rsplit", bSplitRight, 3}, {"splitlines", bLines, 3}, {"partition", bPartition<false>, 3}, {"rpartition", bPartition<true>, 3}, {"removeprefix", bRemove<false>, 3}, {"removesuffix", bRemove<true>, 3},
    {"replace", bReplace, 3}, {"upper", bCase<true>, 3}, {"lower", bCase<false>, 3}, {"isdigit", bIs<true>, 3}, {"isalpha", bIs<false>, 3}, {"append", aAppend, 1}, {"extend", aExtend, 1},
    {"insert", aInsert, 1}, {"pop", aPop, 1}, {"remove", aRemove, 1}, {"clear", aClear, 1}, {"reverse", aReverse, 1}, {"copy", bCopy, 1}, {"tolist", bToList, 2}, {"tobytes", bToBytes, 2},
    {"isalnum", bIsMore<0>, 3}, {"isascii", bIsMore<1>, 3}, {"islower", bIsMore<2>, 3}, {"isupper", bIsMore<3>, 3}, {"isspace", bIsMore<4>, 3}, {"istitle", bIsMore<5>, 3},
    {"capitalize", bCaseMore<0>, 3}, {"title", bCaseMore<1>, 3}, {"swapcase", bCaseMore<2>, 3}, {"ljust", bJust<-1>, 3}, {"center", bJust<0>, 3}, {"rjust", bJust<1>, 3},
    {"zfill", bJust<2>, 3}, {"expandtabs", bExpandTabs, 3}, {"translate", bTranslate, 3}};

// ---- Numbers --------------------------------------------------------------------------------------------------------------------
// b"big" or "little"; false: neither, and the exception is on its way.
bool isBig(Call& c, int i, bool& big) {
    const Value* v = c.get(i, "byteorder");
    if (!v) return big = true, true;  // (since Python 3.11 it need not be said)
    if (isText(v) && (text(*v) == "big" || text(*v) == "little")) return big = text(*v) == "big", true;
    return c.raise("ValueError", "byteorder must be either 'little' or 'big'"), false;
}
Did nToBytes(Call& c) {
    const long long n = c.whole(0, "length", 1), v = c.self.i;
    const bool      minus = c.yes(2, "signed", false);
    bool            big;
    if (!isBig(c, 1, big)) return Did::Raise;
    if (n < 0) return c.raise("ValueError", "length argument must be non-negative");
    if (n > 100000) return c.raise("MemoryError", "these are too many bytes");
    if (v < 0 && !minus && c.m.language == Language::Python) return c.raise("OverflowError", "can't convert negative int to unsigned");
    const bool fits = n >= 8 || (minus || v < 0 ? v >= -(1ll << (8 * n - (n ? 1 : 0))) && v < 1ll << (8 * n - (n ? 1 : 0)) : v < 1ll << (8 * n));
    if (!fits && c.m.language == Language::Python) return c.raise("OverflowError", "int too big to convert");
    std::string s;
    for (long long k = 0; k < n; ++k) s += static_cast<char>(k < 8 ? v >> (8 * k) & 255 : v < 0 ? 255 : 0);
    if (big) std::reverse(s.begin(), s.end());
    return c.give(c.m.data(std::move(s)));
}
Did nFromBytes(Call& c) {
    std::string s;
    bool        big;
    const auto* v = c.get(0, "bytes");
    if (!v) return needs(c, "from_bytes() needs bytes");
    if (!bytesIn(c, *v, s, "from_bytes()") || !isBig(c, 1, big)) return Did::Raise;
    const bool minus = c.yes(2, "signed", false);
    if (!big) std::reverse(s.begin(), s.end());
    unsigned long long x = minus && !s.empty() && (s[0] & 0x80) ? ~0ull : 0;
    const char         empty = x ? '\xff' : '\0';
    while (s.size() > 8 && s[0] == empty) s.erase(0, 1);
    if (s.size() > 8 || (s.size() == 8 && !minus && (s[0] & 0x80))) return c.raise("OverflowError", "whole numbers end at 9.2e18 here");
    for (char k : s) x = x << 8 | static_cast<unsigned char>(k);
    return c.give(Value::of(static_cast<long long>(x)));
}
Did nBitLength(Call& c) {
    unsigned long long x = c.self.i < 0 ? 0ull - static_cast<unsigned long long>(c.self.i) : static_cast<unsigned long long>(c.self.i);
    int                n = 0;
    for (; x; x >>= 1) ++n;
    return c.give(Value::of(n));
}
Did nBitCount(Call& c) {
    unsigned long long x = c.self.i < 0 ? 0ull - static_cast<unsigned long long>(c.self.i) : static_cast<unsigned long long>(c.self.i);
    int                n = 0;
    for (; x; x &= x - 1) ++n;
    return c.give(Value::of(n));
}
Did nItself(Call& c) { return c.give(c.self.whole() ? Value::of(c.self.i) : c.self); }
Did nRatio(Call& c) {  // as_integer_ratio(): 0.75 is 3 / 4
    if (c.self.whole()) return c.give(c.m.list({Value::of(c.self.i), Value::of(1)}, Sort::Tuple));
    const double x = c.self.real();
    if (!std::isfinite(x)) return c.raise(std::isnan(x) ? "ValueError" : "OverflowError", std::isnan(x) ? "cannot convert NaN to integer ratio" : "cannot convert Infinity to integer ratio");
    int    power = 0;
    double part  = std::frexp(x, &power);
    while (part != std::floor(part)) part *= 2.0, --power;
    if (power < -62 || std::fabs(std::ldexp(part, std::max(power, 0))) > 9.2e18) return c.raise("OverflowError", "whole numbers end at 9.2e18 here");
    return c.give(c.m.list({Value::of(static_cast<long long>(std::ldexp(part, std::max(power, 0)))), Value::of(1ll << std::max(-power, 0))}, Sort::Tuple));
}
Did nHex(Call& c) {  // (0.1).hex() is '0x1.999999999999ap-4'
    const double x = std::fabs(c.self.real());
    std::string  s = std::signbit(c.self.real()) ? "-" : "";
    if (!std::isfinite(x)) return c.give(c.m.str(std::isnan(x) ? "nan" : s + "inf"));
    int           power = 0;
    double        part  = x == 0.0 ? 0.0 : std::frexp(x, &power) * 2.0;
    if (x != 0.0 && --power < -1022) part = std::ldexp(part, power + 1022), power = -1022;
    char b[48];
    std::snprintf(b, sizeof b, "0x%d.", static_cast<int>(part)), s += b, part -= std::floor(part);
    for (int k = 0; k < (x == 0.0 ? 1 : 13); ++k) part *= 16.0, s += "0123456789abcdef"[static_cast<int>(part)], part -= std::floor(part);
    std::snprintf(b, sizeof b, "p%+d", power);
    return c.give(c.m.str(s + b));
}
Did nFromHex(Call& c) {
    if (c.n != 1 || !isText(&c.pos[0])) return needs(c, "fromhex() needs a text");
    std::string s = text(c.pos[0]);
    while (!s.empty() && std::strchr(" \t\r\n", s.back())) s.pop_back();
    const size_t from = std::min(s.size(), s.find_first_not_of(" \t\r\n")), sign = from < s.size() && (s[from] == '-' || s[from] == '+') ? from + 1 : from;
    if (s.compare(sign, 2, "0x") != 0 && s.compare(sign, 2, "0X") != 0 && sign < s.size() && std::isxdigit(static_cast<unsigned char>(s[sign]))) s.insert(sign, "0x");
    char*        end = nullptr;
    const double x   = std::strtod(s.c_str() + from, &end);
    if (from >= s.size() || end != s.c_str() + s.size()) return c.raise("ValueError", "invalid hexadecimal floating-point string");
    return c.give(Value::of(x));
}
Did nIsInteger(Call& c) { return c.give(Value::of(std::isfinite(c.self.real()) && c.self.real() == std::floor(c.self.real()))); }

template <Bytes::Kind K>
Did bFromHex(Call& c) {
    if (c.n != 1 || !isText(&c.pos[0])) return needs(c, "fromhex() needs a text");
    std::string s, one;
    for (char k : text(c.pos[0])) {
        if (std::strchr(" \t\r\n", k) && one.empty()) continue;
        if (!std::isxdigit(static_cast<unsigned char>(k))) return c.raise("ValueError", "non-hexadecimal number found in fromhex() arg");
        one += k;
        if (one.size() == 2) s += static_cast<char>(std::strtol(one.c_str(), nullptr, 16)), one.clear();
    }
    if (!one.empty()) return c.raise("ValueError", "non-hexadecimal number found in fromhex() arg");
    return c.give(c.m.data(std::move(s), K));
}

// ---- struct ------------------------------------------------------------------------------------------------------------------------
struct Slot {
    char   code;
    size_t count, at, size;  // where its first value begins, and how large each one is
};
struct Shape {
    std::vector<Slot> slots;
    size_t            size = 0;
    bool              big  = false;
    long long         values() const {
        long long n = 0;
        for (const Slot& k : slots) n += k.code == 'x' ? 0 : k.code == 's' || k.code == 'p' ? 1 : static_cast<long long>(k.count);
        return n;
    }
};
const char* errorOf(const Call& c) { return c.m.language == Language::Python ? "struct.error" : "ValueError"; }
// What a text such as "<hBB4s" says about the bytes; false: it cannot be read.
bool shapeOf(Call& c, const Value* v, Shape& shape) {
    if (!v || !(v->is(Sort::Str) || v->is(Sort::Bytes))) return needs(c, "the format must be a text such as \"<hB\""), false;
    const std::string s     = v->is(Sort::Str) ? text(*v) : raw(*v).text();
    size_t            i     = 0;
    bool              inPlace = true;  // each value stands at a multiple of its size, as it does in the memory of C
    if (!s.empty() && std::strchr("@=<>!", s[0]) && s[0]) inPlace = s[0] == '@', shape.big = s[0] == '>' || s[0] == '!', ++i;
    while (i < s.size()) {
        if (std::strchr(" \t\n", s[i]) && s[i]) {
            ++i;
            continue;
        }
        size_t count = 0;
        bool   said  = false;
        for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i) {
            count = count * 10 + static_cast<size_t>(s[i] - '0'), said = true;
            if (count > kLongestData) return c.raise("MemoryError", "these are too many bytes"), false;
        }
        if (i >= s.size()) return c.raise(errorOf(c), "repeat count given without format specifier"), false;
        const char   code = s[i++];
        const bool   wide = inPlace && c.m.language == Language::Python;  // (a long has 64 bits on a Raspberry Pi)
        const size_t size = std::strchr("xcbB?sp", code) ? 1 : std::strchr("hHe", code) ? 2 : std::strchr("iIf", code) ? 4 : std::strchr("lL", code) ? (wide ? 8 : 4) : std::strchr("qQd", code) ? 8 : std::strchr("nNP", code) && inPlace ? (wide ? 8 : 4) : 0;
        if (size == 0 || !code) return c.raise(errorOf(c), "bad char in struct format"), false;
        if (inPlace) shape.size = (shape.size + size - 1) / size * size;
        if (!said) count = 1;
        shape.slots.push_back({code, count, shape.size, size});
        shape.size += count * size;
        if (shape.size > kLongestData) return c.raise("MemoryError", "these are too many bytes"), false;
    }
    return true;
}
void putBits(std::string& s, size_t at, size_t size, unsigned long long x, bool big) {
    for (size_t k = 0; k < size; ++k) s[at + (big ? size - 1 - k : k)] = static_cast<char>(x >> (8 * k) & 255);
}
unsigned long long bitsAt(const char* p, size_t size, bool big) {
    unsigned long long x = 0;
    for (size_t k = 0; k < size; ++k) x = x << 8 | static_cast<unsigned char>(p[big ? k : size - 1 - k]);
    return x;
}
unsigned halfOf(double x) {  // a number with 16 bits
    const float   f = static_cast<float>(x);
    std::uint32_t b;
    std::memcpy(&b, &f, 4);
    const unsigned sign = b >> 16 & 0x8000;
    const int      power = static_cast<int>(b >> 23 & 255) - 112;
    if (power >= 31) return sign | 0x7c00 | ((b & 0x7f800000) == 0x7f800000 && (b & 0x7fffff) ? 0x200 : 0);
    if (power <= 0) return power < -10 ? sign : sign | static_cast<unsigned>(std::lround(std::ldexp(std::fabs(static_cast<double>(f)), 24)));
    return (sign | static_cast<unsigned>(power) << 10 | (b >> 13 & 0x3ff)) + ((b & 0x1fff) > 0x1000 || (b & 0x3fff) == 0x3000 ? 1 : 0);
}
double fromHalf(unsigned h) {
    const int    power = static_cast<int>(h >> 10 & 31);
    const double x     = power == 0 ? std::ldexp(h & 0x3ff, -24) : power == 31 ? (h & 0x3ff ? std::nan("") : HUGE_VAL) : std::ldexp((h & 0x3ff) | 0x400, power - 25);
    return h & 0x8000 ? -x : x;
}
bool packed(Call& c, const Shape& shape, int from, std::string& out) {
    if (shape.values() != c.n - from)
        return c.raise(errorOf(c), "pack expected " + std::to_string(shape.values()) + " items for packing (got " + std::to_string(c.n - from) + ")"), false;
    out.assign(shape.size, '\0');
    int k = from;
    for (const Slot& t : shape.slots) {
        if (t.code == 'x') continue;
        if (t.code == 's' || t.code == 'p') {
            std::string s;
            const Value& v = c.pos[k++];
            if (v.is(Sort::Str) && c.m.language == Language::MicroPython) s = text(v);
            else if (v.is(Sort::Bytes)) s = raw(v).text();
            else return c.raise(errorOf(c), "argument for 's' must be a bytes object"), false;
            s.resize(std::min(s.size(), t.count));
            out.replace(t.at, s.size(), s);
            continue;
        }
        for (size_t i = 0; i < t.count; ++i) {
            const Value& v  = c.pos[k++];
            const size_t at = t.at + i * t.size;
            c.m.toil(8);
            if (t.code == 'c') {
                if (!v.is(Sort::Bytes) || raw(v).size() != 1) return c.raise(errorOf(c), "char format requires a bytes object of length 1"), false;
                out[at] = raw(v).data()[0];
            } else if (t.code == '?') {
                out[at] = c.m.truth(v) ? '\1' : '\0';
            } else if (std::strchr("efd", t.code)) {
                if (!v.number()) return c.raise(errorOf(c), "required argument is not a float"), false;
                const double  x = v.real();
                const float   f = static_cast<float>(x);
                std::uint64_t b = 0;
                std::uint32_t w = 0;
                std::memcpy(&b, &x, 8), std::memcpy(&w, &f, 4);
                if (t.code == 'f' && std::isinf(f) && !std::isinf(x)) return c.raise("OverflowError", "float too large to pack with f format"), false;
                putBits(out, at, t.size, t.code == 'd' ? b : t.code == 'f' ? w : halfOf(x), shape.big);
            } else {
                if (!v.whole()) return c.raise(errorOf(c), "required argument is not an integer"), false;
                const bool      minus = t.code >= 'a';
                const int       bits  = static_cast<int>(8 * t.size);
                const long long top   = bits >= 64 ? LLONG_MAX : (1ll << (minus ? bits - 1 : bits)) - 1, low = !minus ? 0 : bits >= 64 ? LLONG_MIN : -(1ll << (bits - 1));
                if ((v.i < low || v.i > top) && c.m.language == Language::Python)
                    return c.raise(errorOf(c), (t.code == 'b' ? "byte" : t.code == 'B' ? "ubyte" : t.code == 'h' ? "short" : t.code == 'H' ? "ushort" : std::string("'") + t.code + "'") + " format requires " + std::to_string(low) + " <= number <= " + std::to_string(top)), false;
                putBits(out, at, t.size, static_cast<unsigned long long>(v.i), shape.big);
            }
        }
    }
    return true;
}
bool unpacked(Call& c, const Shape& shape, const char* p, std::vector<Value>& v) {
    for (const Slot& t : shape.slots) {
        if (t.code == 'x') continue;
        if (t.code == 's' || t.code == 'p') {
            v.push_back(c.m.data(std::string(p + t.at, t.count)));
            continue;
        }
        for (size_t i = 0; i < t.count; ++i) {
            const char*              at = p + t.at + i * t.size;
            const unsigned long long x  = bitsAt(at, t.size, shape.big);
            c.m.toil(sizeof(Value));
            if (t.code == 'c') v.push_back(c.m.data(std::string(1, *at)));
            else if (t.code == '?') v.push_back(Value::of(*at != 0));
            else if (t.code == 'e') v.push_back(Value::of(fromHalf(static_cast<unsigned>(x))));
            else if (t.code == 'f') {
                float               f;
                const std::uint32_t w = static_cast<std::uint32_t>(x);
                std::memcpy(&f, &w, 4), v.push_back(Value::of(static_cast<double>(f)));
            } else if (t.code == 'd') {
                double d;
                std::memcpy(&d, &x, 8), v.push_back(Value::of(c.m.kept(d)));
            } else {
                const int  bits  = static_cast<int>(8 * t.size);
                const bool minus = t.code >= 'a';
                if (!minus && bits == 64 && x > static_cast<unsigned long long>(LLONG_MAX)) return c.raise("OverflowError", "whole numbers end at 9.2e18 here"), false;
                v.push_back(Value::of(static_cast<long long>(minus && bits < 64 && (x >> (bits - 1) & 1) ? x | ~0ull << bits : x)));
            }
        }
    }
    return true;
}
Did tCalcsize(Call& c) {
    Shape s;
    return shapeOf(c, c.get(0, "format"), s) ? c.give(Value::of(static_cast<long long>(s.size))) : Did::Raise;
}
Did tPack(Call& c) {
    Shape       s;
    std::string out;
    if (!shapeOf(c, c.get(0, "format"), s) || !packed(c, s, 1, out)) return Did::Raise;
    return c.give(c.m.data(std::move(out)));
}
// The place in a row of bytes that 'offset' says.
bool placeIn(Call& c, const Bytes& b, int i, size_t size, size_t& at) {
    long long k = c.whole(i, "offset", 0);
    if (k < 0) k += static_cast<long long>(b.size());
    if (k < 0 || static_cast<size_t>(k) + size > b.size())
        return c.raise(errorOf(c), "unpack_from requires a buffer of at least " + std::to_string(size) + " bytes for unpacking " + std::to_string(size) + " bytes at offset " + std::to_string(k) + " (actual buffer size is " + std::to_string(b.size()) + ")"), false;
    return at = static_cast<size_t>(k), true;
}
Did tPackInto(Call& c) {
    Shape       s;
    std::string out;
    size_t      at;
    if (!shapeOf(c, c.get(0, "format"), s)) return Did::Raise;
    if (c.n < 3 || !c.pos[1].is(Sort::Bytes) || !raw(c.pos[1]).open) return needs(c, "pack_into() needs a format, a bytearray, a place in it, and the values");
    if (!packed(c, s, 3, out) || !placeIn(c, raw(c.pos[1]), 2, s.size, at)) return Did::Raise;
    std::copy(out.begin(), out.end(), raw(c.pos[1]).data() + at);
    return c.nothing();
}
template <int How>  // 0: all of it, 1: from a place on, 2: again and again
Did tUnpack(Call& c) {
    Shape        s;
    const Value* v = c.get(1, "buffer");
    if (!shapeOf(c, c.get(0, "format"), s)) return Did::Raise;
    if (!v || !v->is(Sort::Bytes)) return needs(c, std::string("a bytes-like object is required, not '") + (v ? c.m.typeName(*v) : "NoneType") + "'");
    const Bytes&       b = raw(*v);
    std::vector<Value> all;
    size_t             at = 0;
    if constexpr (How == 2) {
        if (s.size == 0 || b.size() % s.size) return c.raise(errorOf(c), "iterative unpacking requires a buffer of a multiple of " + std::to_string(s.size) + " bytes");
        for (; at < b.size(); at += s.size) {
            std::vector<Value> one;
            if (!unpacked(c, s, b.data() + at, one)) return Did::Raise;
            all.push_back(c.m.list(std::move(one), Sort::Tuple));
        }
        return c.give(c.m.list(std::move(all)));
    } else {
        if constexpr (How == 1) {
            if (!placeIn(c, b, 2, s.size, at)) return Did::Raise;
        } else if (c.m.language == Language::Python ? b.size() != s.size : b.size() < s.size) {
            return c.raise(errorOf(c), c.m.language == Language::Python ? "unpack requires a buffer of " + std::to_string(s.size) + " bytes" : "buffer too small");
        }
        return unpacked(c, s, b.data() + at, all) ? c.give(c.m.list(std::move(all), Sort::Tuple)) : Did::Raise;
    }
}
const std::vector<Entry> kStruct = {{"pack", tPack, 0, 0}, {"unpack", tUnpack<0>, 0, 0}, {"unpack_from", tUnpack<1>, 0, 0}, {"iter_unpack", tUnpack<2>, 0, 0}, {"pack_into", tPackInto, 0, 0}, {"calcsize", tCalcsize, 0, 0}};

// ---- binascii ------------------------------------------------------------------------------------------------------------------------
Did xHexlify(Call& c) {
    static const char* const kHex = "0123456789abcdef";
    std::string              s, sep, r;
    if (c.n < 1) return needs(c, "hexlify() needs bytes");
    if (!bytesIn(c, c.pos[0], s, "hexlify()") || (c.n > 1 && !bytesIn(c, c.pos[1], sep, "hexlify()"))) return Did::Raise;
    for (size_t i = 0; i < s.size(); ++i) r += i ? sep : "", r += kHex[static_cast<unsigned char>(s[i]) >> 4], r += kHex[s[i] & 15];
    return c.give(c.m.data(std::move(r)));
}
Did xUnhexlify(Call& c) {
    std::string s, r;
    if (c.n < 1 || !(c.pos[0].is(Sort::Bytes) || isText(&c.pos[0]))) return needs(c, "unhexlify() needs figures");
    s = isText(&c.pos[0]) ? text(c.pos[0]) : raw(c.pos[0]).text();
    if (s.size() % 2) return c.raise("ValueError", "Odd-length string");
    for (size_t i = 0; i < s.size(); i += 2) {
        if (!std::isxdigit(static_cast<unsigned char>(s[i])) || !std::isxdigit(static_cast<unsigned char>(s[i + 1]))) return c.raise("ValueError", "Non-hexadecimal digit found");
        r += static_cast<char>(std::strtol(s.substr(i, 2).c_str(), nullptr, 16));
    }
    return c.give(c.m.data(std::move(r)));
}
Did xCrc32(Call& c) {
    std::string s;
    if (c.n < 1) return needs(c, "crc32() needs bytes");
    if (!bytesIn(c, c.pos[0], s, "crc32()")) return Did::Raise;
    std::uint32_t x = ~static_cast<std::uint32_t>(c.whole(1, nullptr, 0));
    c.m.toil(8 * s.size());
    for (char k : s) {
        x ^= static_cast<unsigned char>(k);
        for (int i = 0; i < 8; ++i) x = x >> 1 ^ (x & 1 ? 0xEDB88320u : 0u);
    }
    return c.give(Value::of(static_cast<long long>(~x & 0xffffffffu)));
}
const char k64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
Did xTo64(Call& c) {
    std::string s, r;
    if (c.n < 1 || !bytesIn(c, c.pos[0], s, "b2a_base64()")) return c.n < 1 ? needs(c, "b2a_base64() needs bytes") : Did::Raise;
    c.m.toil(4 * s.size());
    for (size_t i = 0; i < s.size(); i += 3) {
        const size_t  n = std::min<size_t>(3, s.size() - i);
        std::uint32_t x = 0;
        for (size_t k = 0; k < 3; ++k) x = x << 8 | (k < n ? static_cast<unsigned char>(s[i + k]) : 0u);
        for (size_t k = 0; k < 4; ++k) r += k <= n ? k64[x >> (18 - 6 * k) & 63] : '=';
    }
    if (c.yes(-1, "newline", true)) r += '\n';
    return c.give(c.m.data(r));
}
Did xFrom64(Call& c) {
    std::string s, r;
    if (c.n > 0 && c.pos[0].is(Sort::Str)) s = static_cast<Str*>(c.pos[0].o)->s;
    else if (c.n < 1 || !bytesIn(c, c.pos[0], s, "a2b_base64()")) return c.n < 1 ? needs(c, "a2b_base64() needs bytes") : Did::Raise;
    c.m.toil(4 * s.size());
    std::uint32_t x = 0;
    int           bits = 0, letters = 0, ends = 0;
    for (const char k : s) {
        const char* const at = k ? std::strchr(k64, k) : nullptr;
        if (k == '=' && letters % 4 >= 2) ++ends;
        if (!at || (k == '=' && !at)) continue;  // (what is none of the 64 does not count)
        x = x << 6 | static_cast<std::uint32_t>(at - k64), bits += 6, ++letters;
        if (bits >= 8) bits -= 8, r += static_cast<char>(x >> bits & 255);
    }
    if (letters % 4 == 1) return c.raise("ValueError", "Invalid base64-encoded string: number of data characters (" + std::to_string(letters) + ") cannot be 1 more than a multiple of 4");
    if (letters % 4 != 0 && letters % 4 + ends < 4) return c.raise("ValueError", "Incorrect padding");
    return c.give(c.m.data(r));
}
const std::vector<Entry> kHexes = {{"hexlify", xHexlify, 0, 0}, {"unhexlify", xUnhexlify, 0, 0}, {"b2a_hex", xHexlify, 0, 0}, {"a2b_hex", xUnhexlify, 0, 0}, {"crc32", xCrc32, 0, 0},
                                   {"b2a_base64", xTo64, 0, 0}, {"a2b_base64", xFrom64, 0, 0}};

}  // namespace

const std::vector<Entry>& structEntries() { return kStruct; }
const std::vector<Entry>& hexEntries() { return kHexes; }

NativeFn bytesMethod(const Value& v, const std::string& name) {
    if (v.is(Sort::Bytes)) {
        const Bytes::Kind kind = raw(v).kind;
        for (const Named& k : kMethods)
            if (name == k.name && (k.of == 0 || (k.of == 1 && kind == Bytes::Array) || (k.of == 2 && kind == Bytes::View) || (k.of == 3 && kind != Bytes::View))) return k.fn;
    }
    if (v.number() && (name == "conjugate" || name == "as_integer_ratio" || name == "is_integer")) return name == "conjugate" ? nItself : name == "is_integer" ? nIsInteger : nRatio;
    if (v.whole()) return name == "to_bytes" ? nToBytes : name == "bit_length" ? nBitLength : name == "bit_count" ? nBitCount : nullptr;
    return v.t == Value::tFloat && name == "hex" ? nHex : nullptr;
}
bool numberPart(const Value& v, const std::string& name, Value& out) {
    const bool whole = v.whole();
    if (name == "real" || (whole && name == "numerator")) return out = whole ? Value::of(v.i) : v, true;
    if (name == "imag") return out = whole ? Value::of(0) : Value::of(0.0), true;
    return whole && name == "denominator" ? out = Value::of(1), true : false;
}
NativeFn bytesFunction(const Native& of, const std::string& name) {
    if (std::strcmp(of.name, "int") == 0 && name == "from_bytes") return nFromBytes;
    if (std::strcmp(of.name, "float") == 0 && name == "fromhex") return nFromHex;
    if (std::strncmp(of.name, "byte", 4) == 0 && name == "fromhex") return std::strcmp(of.name, "bytes") == 0 ? bFromHex<Bytes::Fixed> : bFromHex<Bytes::Array>;
    return nullptr;
}

// Text from bytes: the letters are UTF-8 in here.
std::string decoded(const std::string& s, const std::string& how, bool strict, std::string& wrong) {
    std::string code;
    for (char k : how)
        if (k != '-' && k != '_' && k != ' ') code += static_cast<char>(k >= 'A' && k <= 'Z' ? k + 32 : k);
    const bool ascii = code == "ascii" || code == "usascii", latin = code == "latin1" || code == "iso88591" || code == "cp1252";
    if (!ascii && !latin && code != "utf8") return wrong = "unknown encoding: " + how, "";
    std::string r;
    for (size_t i = 0; i < s.size(); ++i) {
        const auto b = static_cast<unsigned char>(s[i]);
        if (b < 0x80) {
            r += s[i];
        } else if (latin) {
            r += utf8(b);
        } else {
            const size_t more = ascii ? 0 : b >= 0xC2 && b < 0xE0 ? 1 : b >= 0xE0 && b < 0xF0 ? 2 : b >= 0xF0 && b < 0xF5 ? 3 : 0;
            size_t       n    = 0;
            while (n < more && i + n + 1 < s.size() && (s[i + n + 1] & 0xC0) == 0x80) ++n;
            if (more > 0 && n == more) {
                r.append(s, i, more + 1), i += more;
                continue;
            }
            if (strict && wrong.empty()) {
                char where[32];
                std::snprintf(where, sizeof where, "0x%02x in position ", b);
                wrong = std::string("'") + (ascii ? "ascii" : "utf-8") + "' codec can't decode byte " + where + std::to_string(i) + ": " +
                        (ascii ? "ordinal not in range(128)" : more == 0 ? "invalid start byte" : i + n + 1 >= s.size() ? "unexpected end of data" : "invalid continuation byte");
            }
        }
    }
    return r;
}
bool bytesIn(Call& c, const Value& v, std::string& s, const char* what) {
    if (v.is(Sort::Bytes)) return s = raw(v).text(), true;
    if (v.is(Sort::Str)) {
        if (c.m.language == Language::MicroPython) return s = text(v), true;  // (it takes both)
        return needs(c, std::string(what) + ": a bytes-like object is required, not 'str' (\"...\".encode() makes one)"), false;
    }
    if (Value said; v.is(Sort::Instance) && c.m.asks(v, "__bytes__", {}, said) && said.is(Sort::Bytes)) return s = raw(said).text(), true;
    if (v.is(Sort::Array)) return s = c.m.rawOfArray(v), true;
    std::vector<Value> all;
    if (v.whole() || !c.m.iterate(v, all)) return v.whole() ? needs(c, std::string(what) + ": a bytes-like object is required, not 'int' (bytes([number]) makes one)"), false : false;
    s.clear();
    for (const Value& x : all) {
        char b;
        if (!byteIn(c, &x, b)) return false;
        s += b;
    }
    return true;
}
template <int Kind>
Did toBytes(Call& c) {
    constexpr auto kind = static_cast<Bytes::Kind>(Kind);
    const Value*   v    = c.get(0, "source");
    if constexpr (kind == Bytes::View) {
        if (!v || !v->is(Sort::Bytes)) return needs(c, "memoryview: a bytes-like object is required");
        return c.give(Value::of(static_cast<Object*>(c.m.make<Bytes>(raw(*v), size_t{0}, raw(*v).size()))));
    }
    if (!v) return c.give(c.m.data("", kind));
    if constexpr (kind == Bytes::Fixed)
        if (Value said; v->is(Sort::Instance) && c.m.asks(*v, "__bytes__", {}, said)) return said.is(Sort::Bytes) ? c.give(c.m.data(raw(said).text(), kind)) : needs(c, "__bytes__ returned non-bytes");
    if (v->whole()) {
        if (v->i < 0) return c.raise("ValueError", "negative count");
        if (v->i > static_cast<long long>(kLongestData)) return c.raise("MemoryError", "these are too many bytes");
        c.m.toil(static_cast<size_t>(v->i));
        return c.give(c.m.data(std::string(static_cast<size_t>(v->i), '\0'), kind));
    }
    if (v->is(Sort::Str)) {
        if (!isText(c.get(1, "encoding"))) return needs(c, "string argument without an encoding");
        return c.give(c.m.data(text(*v), kind));
    }
    std::string s;
    if (!bytesIn(c, *v, s, kind == Bytes::Array ? "bytearray()" : "bytes()")) return Did::Raise;
    return c.give(c.m.data(std::move(s), kind));
}
template Did toBytes<Bytes::Fixed>(Call& c);
template Did toBytes<Bytes::Array>(Call& c);
template Did toBytes<Bytes::View>(Call& c);

}  // namespace ckt
