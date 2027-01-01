// =============================================================================
//  circuit/volume.cpp  -  files on a memory card: FAT16 and FAT32 (see volume.hpp)
// =============================================================================
#include "volume.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ckt {

namespace {

using Byte = unsigned char;

Byte          low(std::uint32_t v) { return static_cast<Byte>(v & 255); }
std::uint32_t get16(const Byte* p) { return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8; }
std::uint32_t get32(const Byte* p) { return get16(p) | get16(p + 2) << 16; }
void          put16(Byte* p, std::uint32_t v) { p[0] = low(v), p[1] = low(v >> 8); }
void          put32(Byte* p, std::uint32_t v) { put16(p, v), put16(p + 2, v >> 16); }

// ---- The 32 bytes of an entry: the short name, what it is, when it was made and changed, the first cluster, the size
constexpr int           kLocked = 0x01, kHidden = 0x02, kLabel = 0x08, kFolder = 0x10, kArchive = 0x20, kPiece = 0x0f;
constexpr int           kLetterAt[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};  // where a piece of a long name has its letters
constexpr int           kSmallBody = 0x08, kSmallEnd = 0x10;  // the short name is meant in small letters
constexpr std::uint32_t kMostEntries = 65536;                // of a folder
constexpr Byte          kGone = 0xe5;

std::uint32_t clusterIn(const Byte* p) { return get16(p + 26) | get16(p + 20) << 16; }
void          clusterTo(Byte* p, std::uint32_t c) { put16(p + 26, c), put16(p + 20, c >> 16); }
int           sumOf(const Byte* eleven) {  // by which the pieces of a long name know whose they are
    int s = 0;
    for (int k = 0; k < 11; ++k) s = ((s & 1) << 7) + (s >> 1) + eleven[k], s &= 255;
    return s;
}

std::u16string wide(const std::string& s) {
    std::u16string w;
    for (size_t i = 0; i < s.size();) {
        const unsigned c    = static_cast<Byte>(s[i++]);
        int            more = c < 0xc0 ? 0 : c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
        unsigned       u    = more == 0 ? c : c & (0x3fu >> more);
        for (; more > 0 && i < s.size() && (static_cast<Byte>(s[i]) & 0xc0) == 0x80; --more, ++i) u = u << 6 | (static_cast<Byte>(s[i]) & 0x3fu);
        if (u > 0xffff) w += static_cast<char16_t>(0xd7c0 + (u >> 10)), w += static_cast<char16_t>(0xdc00 + (u & 0x3ff));
        else w += static_cast<char16_t>(u);
    }
    return w;
}
std::string narrow(const std::u16string& w) {
    std::string s;
    const auto  put = [&s](unsigned u) { s += static_cast<char>(u); };
    for (size_t i = 0; i < w.size(); ++i) {
        unsigned u = w[i];
        if (u >= 0xd800 && u < 0xdc00 && i + 1 < w.size() && w[i + 1] >= 0xdc00 && w[i + 1] < 0xe000) u = (u - 0xd7c0) << 10 | (w[++i] & 0x3ffu);
        if (u < 0x80) put(u);
        else if (u < 0x800) put(0xc0 | u >> 6), put(0x80 | (u & 63));
        else if (u < 0x10000) put(0xe0 | u >> 12), put(0x80 | (u >> 6 & 63)), put(0x80 | (u & 63));
        else put(0xf0 | u >> 18), put(0x80 | (u >> 12 & 63)), put(0x80 | (u >> 6 & 63)), put(0x80 | (u & 63));
    }
    return s;
}

char upper(char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c; }
char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }
bool same(const std::string& a, const std::string& b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return upper(x) == upper(y); });
}
bool isShort(char c, Volume::Manner m) {  // may it stand in a name of eight and three?
    const char* const never = m == Volume::Manner::Simple ? "|<>^+=?/[];,*\"\\:." : "|<>+=?/[];,*\"\\:.";
    return c > 32 && c < 127 && !std::strchr(never, c);
}
// The eleven bytes of such a name in capitals, or nothing: it is none.
std::string eleven(const std::string& name, Volume::Manner m) {
    const size_t dot = name.rfind('.'), body = std::min(dot, name.size()), from = dot == std::string::npos ? name.size() : dot + 1;
    if (body == 0 || body > 8 || name.size() - from > 3 || (from == name.size() && dot != std::string::npos && m == Volume::Manner::Full)) return {};
    std::string r(11, ' ');
    for (size_t k = 0; k < name.size(); ++k) {
        if (k == dot) continue;
        if (!isShort(name[k], m)) return {};
        r[k < body ? k : 8 + k - from] = upper(name[k]);
    }
    return r;
}
// One for a name that is longer: "LONGNA~1.TXT"
std::string aliasFor(const std::string& name, int number) {
    std::string body, end, clean;
    for (char c : name) {
        if ((static_cast<Byte>(c) & 0xc0) == 0x80 || c == ' ' || (c == '.' && clean.find_first_not_of('.') == std::string::npos)) continue;
        clean += c == '.' || isShort(c, Volume::Manner::Full) ? upper(c) : '_';
    }
    const size_t dot = clean.rfind('.');
    for (size_t k = 0; k < clean.size(); ++k)
        if (clean[k] != '.') (dot != std::string::npos && k > dot ? end : body) += clean[k];
    const std::string tail = "~" + std::to_string(number);
    body = body.substr(0, 8 - std::min<size_t>(8, tail.size())) + tail;
    body.resize(8, ' '), end.resize(3, ' ');
    return body + end;
}
std::string shown(const Byte* p, int small) {
    std::string s;
    for (int k = 0; k < 11; ++k) {
        if (p[k] == ' ') continue;
        if (k >= 8 && s.find('.') == std::string::npos) s += '.';
        const char c = k == 0 && p[k] == 0x05 ? static_cast<char>(kGone) : static_cast<char>(p[k]);
        s += small & (k < 8 ? kSmallBody : kSmallEnd) ? lower(c) : c;
    }
    return s;
}

std::vector<std::string> namesIn(const std::string& path) {
    std::vector<std::string> all;
    for (size_t i = 0, end; i < path.size(); i = end + 1)
        if (end = std::min(path.find('/', i), path.size()); end > i) all.push_back(path.substr(i, end - i));
    return all;
}

}  // namespace

// ---- Time ------------------------------------------------------------------------------------------------------------------------------
Stamp Stamp::of(int year, int month, int day, int hour, int minute, int second) {
    Stamp s;
    s.date = static_cast<std::uint16_t>(std::clamp(year - 1980, 0, 127) << 9 | std::clamp(month, 1, 12) << 5 | std::clamp(day, 1, 31));
    s.time = static_cast<std::uint16_t>(std::clamp(hour, 0, 23) << 11 | std::clamp(minute, 0, 59) << 5 | std::clamp(second, 0, 59) / 2);
    return s;
}
Stamp Stamp::since1970(double seconds) {
    const long long all = static_cast<long long>(std::floor(std::clamp(seconds, 315532800.0, 4354819198.0))), rest = all % 86400;  // 1980 to 2107
    // Counted from the first of March of the year 0, a leap day comes at the very end of a year.
    const long long day = all / 86400 + 719468, era = day / 146097, in = day % 146097, year = (in - in / 1460 + in / 36524 - in / 146096) / 365, of = in - (365 * year + year / 4 - year / 100), m = (5 * of + 2) / 153;
    const int       month = static_cast<int>(m < 10 ? m + 3 : m - 9);
    return Stamp::of(static_cast<int>(year + era * 400 + (month <= 2 ? 1 : 0)), month, static_cast<int>(of - (153 * m + 2) / 5 + 1), static_cast<int>(rest / 3600), static_cast<int>(rest / 60 % 60), static_cast<int>(rest % 60));
}
double Stamp::seconds() const {
    const int       month = std::max(1, date >> 5 & 15), m = month > 2 ? month - 3 : month + 9;
    const long long year = 1980 + (date >> 9) - (month <= 2 ? 1 : 0), days = year * 365 + year / 4 - year / 100 + year / 400 + (153 * m + 2) / 5 + std::max(1, date & 31) - 1 - 719468;
    return static_cast<double>(days * 86400 + (time >> 11) * 3600 + (time >> 5 & 63) * 60 + 2 * (time & 31));
}

// ---- The memory --------------------------------------------------------------------------------------------------------------------------
bool Medium::zero(std::uint32_t from, std::uint32_t n) {
    const std::array<Byte, kBlockBytes> nothing{};
    for (std::uint32_t k = 0; k < n; ++k)
        if (!write(from + k, 1, nothing.data())) return false;
    return true;
}
bool Store::read(std::uint32_t from, std::uint32_t n, unsigned char* to) {
    if (from > count_ || n > count_ - from) return false;
    for (std::uint32_t k = 0; k < n; ++k, to += kBlockBytes) {
        const auto p = pages_.find((from + k) / kPage);
        if (p == pages_.end()) std::fill_n(to, kBlockBytes, Byte{0});
        else std::copy_n(p->second->data() + static_cast<size_t>((from + k) % kPage) * kBlockBytes, kBlockBytes, to);
    }
    return true;
}
bool Store::write(std::uint32_t from, std::uint32_t n, const unsigned char* bytes) {
    if (from > count_ || n > count_ - from) return false;
    for (std::uint32_t k = 0; k < n; ++k, bytes += kBlockBytes) {
        std::unique_ptr<Page>& p = pages_[(from + k) / kPage];
        if (!p) p = std::make_unique<Page>(), p->fill(0);
        std::copy_n(bytes, kBlockBytes, p->data() + static_cast<size_t>((from + k) % kPage) * kBlockBytes);
    }
    ++changes;
    return true;
}
bool Store::zero(std::uint32_t from, std::uint32_t n) {
    if (from > count_ || n > count_ - from) return false;
    for (auto p = pages_.begin(); p != pages_.end();) {
        const std::uint32_t at = p->first * kPage, a = std::max(at, from), b = std::min(at + kPage, from + n);
        if (a < b && b - a < kPage) std::fill_n(p->second->data() + static_cast<size_t>(a - at) * kBlockBytes, static_cast<size_t>(b - a) * kBlockBytes, Byte{0});
        p = a < b && b - a == kPage ? pages_.erase(p) : std::next(p);
    }
    ++changes;
    return true;
}

// ---- Blocks and clusters -----------------------------------------------------------------------------------------------------------------
// A block in a place where it can be worked with. writes: it will be changed. fresh: nobody needs to know what it was before (what
// the last one has left there comes along behind the end of a file, as on a real card).
unsigned char* Volume::hold(Medium& b, Cache& c, std::uint32_t block, bool writes, bool fresh) {
    if (c.block != block) {
        if (!flush(b, c)) return nullptr;
        c.block = Cache::kNone;
        if (!fresh && !b.read(block, 1, c.bytes.data())) return nullptr;
        c.block = block;
    }
    c.changed = c.changed || writes;
    return c.bytes.data();
}
bool Volume::flush(Medium& b, Cache& c) {
    if (!c.changed) return true;
    if (!b.write(c.block, 1, c.bytes.data())) return false;
    // (There is a second table in case that the first one gets lost.)
    if (c.block >= table_ && c.block - table_ < tableBlocks_ && tables_ > 1 && !b.write(c.block + tableBlocks_, 1, c.bytes.data())) return false;
    c.changed = false;
    return true;
}
Outcome Volume::flush(Medium& b) {
    if (std::exchange(counted_, false) && info_ && manner_ == Manner::Full && free_ != Cache::kNone) {
        if (Byte* const p = hold(b, window_, info_, true)) put32(p + 488, free_), put32(p + 492, search_);
        else return Outcome::Card;
    }
    return flush(b, window_) ? Outcome::Fine : Outcome::Card;
}

// What the table says: 0 it is free, kEnd it is the last one of its file, else the one that goes on.
Outcome Volume::follows(Medium& b, std::uint32_t cluster, std::uint32_t& next) {
    const bool  large = type_ == Type::Fat32;
    const Byte* p     = good(cluster) ? hold(b, window_, table_ + cluster / (large ? 128 : 256), false) : nullptr;
    if (!p) return good(cluster) ? Outcome::Card : Outcome::Broken;
    next = large ? get32(p + cluster % 128 * 4) & 0x0fffffff : get16(p + cluster % 256 * 2);
    if (next >= (large ? 0x0ffffff8u : 0xfff8u)) next = kEnd;
    return Outcome::Fine;
}
Outcome Volume::link(Medium& b, std::uint32_t cluster, std::uint32_t next) {
    const bool large = type_ == Type::Fat32;
    Byte*      p     = good(cluster) ? hold(b, window_, table_ + cluster / (large ? 128 : 256), true) : nullptr;
    if (!p) return good(cluster) ? Outcome::Card : Outcome::Broken;
    if (large) p += cluster % 128 * 4, put32(p, (get32(p) & 0xf0000000) | (next & 0x0fffffff));
    else put16(p + cluster % 256 * 2, next);
    return Outcome::Fine;
}
// Hangs a free cluster on this one, the next one on the card if it can be. 0: it is the first one of a file.
Outcome Volume::grow(Medium& b, std::uint32_t& cluster) {
    std::uint32_t c = cluster ? cluster + 1 : search_;
    for (std::uint32_t n = 0; n < clusters_; ++n, ++c) {
        if (!good(c)) c = 2;
        std::uint32_t is = 0;
        if (const Outcome o = follows(b, c, is); o != Outcome::Fine) return o;
        if (is != 0) continue;
        if (const Outcome o = link(b, c, kEnd); o != Outcome::Fine) return o;
        if (cluster)
            if (const Outcome o = link(b, cluster, c); o != Outcome::Fine) return o;
        if (!cluster || manner_ == Manner::Full) search_ = c + 1;
        if (free_ != Cache::kNone && free_ > 0) --free_;
        counted_ = true, cluster = c;
        return Outcome::Fine;
    }
    return Outcome::Full;
}
// How long is this folder? Only the library of the Uno wants to know that.
Outcome Volume::measure(Medium& b, std::uint32_t folder) {
    if (clusters_ == 0) return Outcome::Card;
    if (manner_ == Manner::Full || (folder == 0 && type_ == Type::Fat16)) return Outcome::Fine;
    std::uint32_t c = folder ? folder : rootCluster_;
    for (std::uint32_t n = 0; c != kEnd; ++n)
        if (const Outcome o = n < clusters_ ? follows(b, c, c) : Outcome::Broken; o != Outcome::Fine) return o;
    return Outcome::Fine;
}
// This cluster and all that go on from it are free again.
Outcome Volume::release(Medium& b, std::uint32_t cluster) {
    for (std::uint32_t next = 0; good(cluster); cluster = next) {
        if (const Outcome o = follows(b, cluster, next); o != Outcome::Fine) return o;
        if (next == 0) break;
        if (const Outcome o = link(b, cluster, 0); o != Outcome::Fine) return o;
        if (free_ != Cache::kNone) ++free_;
        if (manner_ == Manner::Simple) search_ = 2;
        counted_ = true;
    }
    return Outcome::Fine;
}
Outcome Volume::clear(Medium& b, std::uint32_t cluster) {
    if (!flush(b, window_)) return Outcome::Card;
    if (manner_ == Manner::Simple) {  // (from the last one to the first, which is the one that it will need next)
        for (std::uint32_t k = perCluster_ - 1; k > 0; --k)
            if (!b.zero(blockOf(cluster) + k, 1)) return Outcome::Card;
        window_.block = blockOf(cluster), window_.changed = true, window_.bytes.fill(0);
        return Outcome::Fine;
    }
    if (window_.block >= blockOf(cluster) && window_.block - blockOf(cluster) < perCluster_) window_.block = Cache::kNone;
    return b.zero(blockOf(cluster), perCluster_) ? Outcome::Fine : Outcome::Card;
}
Outcome Volume::unused(Medium& b, std::uint32_t& clusters) {
    if (clusters_ == 0) return Outcome::Card;
    if (free_ == Cache::kNone) {
        std::uint32_t n = 0;
        for (std::uint32_t c = 2; good(c); ++c) {
            std::uint32_t is = 0;
            if (const Outcome o = follows(b, c, is); o != Outcome::Fine) return o;
            n += is == 0 ? 1 : 0;
        }
        free_ = n, counted_ = true;
    }
    clusters = free_;
    return Outcome::Fine;
}

// ---- The card as a whole --------------------------------------------------------------------------------------------------------------------
bool Volume::recognises(const unsigned char* p, std::uint32_t at, std::uint32_t blocks) {
    if (std::memcmp(p + 3, "EXFAT   ", 8) == 0) return type_ = Type::ExFat, false;
    const std::uint32_t each = p[13], kept = get16(p + 14), tables = p[16], entries = get16(p + 17);
    std::uint32_t       all = get16(p + 19), table = get16(p + 22);
    if (all == 0) all = get32(p + 32);
    if (table == 0) table = get32(p + 36);
    if (get16(p + 11) != kBlockBytes || each == 0 || (each & (each - 1)) != 0 || kept == 0 || tables == 0 || tables > 2 || table == 0 || table > 0x1000000 || entries % 16 != 0) return false;
    const std::uint32_t before = kept + tables * table + entries / 16;
    if (all <= before || all > blocks || at > blocks - all) return false;
    const std::uint32_t n = (all - before) / each;
    if (n < 4085) return false;  // (FAT12: for cards of less than 16 MB)
    type_ = n < 65525 ? Type::Fat16 : Type::Fat32;
    if (table < (n + 2 + (type_ == Type::Fat16 ? 255 : 127)) / (type_ == Type::Fat16 ? 256 : 128) || (entries == 0) != (type_ == Type::Fat32)) return type_ = Type::None, false;
    start_ = at, perCluster_ = each, table_ = at + kept, tableBlocks_ = table, tables_ = tables, root_ = table_ + tables * table, rootEntries_ = entries, data_ = at + before, clusters_ = n;
    rootCluster_ = type_ == Type::Fat32 ? get32(p + 44) : 0, info_ = type_ == Type::Fat32 && get16(p + 48) > 0 && get16(p + 48) < kept ? at + get16(p + 48) : 0;
    return type_ == Type::Fat16 || good(rootCluster_);
}
Outcome Volume::mount(Medium& b) {
    *this = Volume(manner_);
    const std::uint32_t blocks = b.count();
    const Byte*         p      = hold(b, window_, 0, false);
    if (!p) return Outcome::Card;
    const bool signs = p[510] == 0x55 && p[511] == 0xaa;
    bool       is    = signs && recognises(p, 0, blocks);
    if (signs && !is) {  // then there is a table of up to four parts of it
        std::uint32_t at[4] = {};
        for (int k = 0; k < (manner_ == Manner::Simple ? 1 : 4); ++k)
            if ((p[446 + 16 * k] & 0x7f) == 0 && p[450 + 16 * k] != 0) at[k] = get32(p + 454 + 16 * k);
        for (int k = 0; k < 4 && !is; ++k) {
            if (at[k] == 0 || at[k] >= blocks) continue;
            const Byte* const boot = hold(b, window_, at[k], false);
            if (!boot) return Outcome::Card;
            is = boot[510] == 0x55 && boot[511] == 0xaa && recognises(boot, at[k], blocks);
        }
    }
    if (!is) return Outcome::NoVolume;
    if (info_ && manner_ == Manner::Full) {
        const Byte* const i = hold(b, window_, info_, false);
        if (!i) return Outcome::Card;
        if (get32(i) == 0x41615252 && get32(i + 484) == 0x61417272) {
            if (get32(i + 488) <= clusters_) free_ = get32(i + 488);
            if (good(get32(i + 492))) search_ = get32(i + 492);
        } else {
            info_ = 0;
        }
    }
    return Outcome::Fine;
}

Volume::Type Volume::usual(std::uint32_t blocks) { return blocks <= 4u << 20 ? Type::Fat16 : blocks <= 64u << 20 ? Type::Fat32 : Type::ExFat; }

// As the SD Association wants it: the files begin where the card's own large pieces do.
bool Volume::format(Medium& b, Type type, bool table, std::uint32_t serial) {
    const std::uint32_t blocks = b.count(), edge = type == Type::Fat16 ? 128 : 8192, each = type == Type::Fat16 && blocks <= 2u << 20 ? 32 : 64;
    std::array<Byte, kBlockBytes> p{};
    std::uint32_t at = 0, kept = 1, size = 0;
    if (blocks < 65536) return false;
    if (type == Type::ExFat) {
        at = table ? 32768 : 0;
    } else {
        const std::uint32_t per = type == Type::Fat16 ? 256 : 128, root = type == Type::Fat16 ? 32 : 0;
        size = (blocks / each + 2 + per - 1) / per;
        const std::uint32_t rest = (type == Type::Fat16 ? 1 : 32) + 2 * size + root, whole = (rest + edge - 1) / edge * edge;
        if (type == Type::Fat16) at = table ? whole - rest + (whole - rest < 63 ? edge : 0) : 0;  // what is left over stands before it,
        else at = table ? edge : 0, kept = 32 + whole - rest;                                     // or between its beginning and the table
        const std::uint32_t n = (blocks - at - kept - 2 * size - root) / each;
        if (type == Type::Fat16 ? n < 4085 || n >= 65525 : n < 65525) return false;
    }
    if (table) {
        const int kind = type == Type::ExFat ? 7 : type == Type::Fat16 ? 6 : blocks < 16450560 ? 0x0b : 0x0c;
        const auto place = [&](int k, std::uint32_t block) {  // as cylinder, head and sector, which nobody looks at any more
            const std::uint32_t c = std::min(block / (255 * 63), 1023u);
            p[static_cast<size_t>(k)] = low(block / 63 % 255), p[static_cast<size_t>(k + 1)] = low(block % 63 + 1) | static_cast<Byte>(c >> 8 << 6), p[static_cast<size_t>(k + 2)] = low(c);
        };
        place(447, at), place(451, blocks - 1);
        p[450] = static_cast<Byte>(kind), put32(p.data() + 454, at), put32(p.data() + 458, blocks - at), p[510] = 0x55, p[511] = 0xaa;
        if (!b.write(0, 1, p.data())) return false;
        p.fill(0);
    }
    p[0] = 0xeb, p[1] = type == Type::Fat16 ? 0x3c : type == Type::Fat32 ? 0x58 : 0x76, p[2] = 0x90, p[510] = 0x55, p[511] = 0xaa;
    if (type == Type::ExFat) {  // (only so much of it that everybody sees what it is)
        std::memcpy(p.data() + 3, "EXFAT   ", 8);
        put32(p.data() + 64, at), put32(p.data() + 72, blocks - at), p[108] = 9, p[109] = 8, p[110] = 1, p[111] = 0x80, put32(p.data() + 100, serial);
        return b.write(at, 1, p.data());
    }
    Byte* const ends = p.data() + (type == Type::Fat16 ? 36 : 64);
    std::memcpy(p.data() + 3, "MSDOS5.0", 8);
    put16(p.data() + 11, kBlockBytes), p[13] = low(each), put16(p.data() + 14, kept), p[16] = 2, p[21] = 0xf8, put16(p.data() + 24, 63), put16(p.data() + 26, 255), put32(p.data() + 28, at), put32(p.data() + 32, blocks - at);
    ends[0] = 0x80, ends[2] = 0x29, put32(ends + 3, serial), std::memcpy(ends + 7, type == Type::Fat16 ? "NO NAME    FAT16   " : "NO NAME    FAT32   ", 19);
    if (type == Type::Fat16) put16(p.data() + 17, 512), put16(p.data() + 22, size);
    else put32(p.data() + 36, size), put32(p.data() + 44, 2), put16(p.data() + 48, 1), put16(p.data() + 50, 6);
    if (!b.zero(at + 1, kept - 1 + 2 * size + (type == Type::Fat16 ? 32 : each)) || !b.write(at, 1, p.data())) return false;
    if (type == Type::Fat32) {
        if (!b.write(at + 6, 1, p.data())) return false;  // (a copy, should the first one get lost)
        p.fill(0);
        put32(p.data(), 0x41615252), put32(p.data() + 484, 0x61417272), put32(p.data() + 488, (blocks - at - kept - 2 * size) / each - 1), put32(p.data() + 492, 3), p[510] = 0x55, p[511] = 0xaa;
        if (!b.write(at + 1, 1, p.data()) || !b.write(at + 7, 1, p.data())) return false;
    }
    p.fill(0);
    if (type == Type::Fat16) put32(p.data(), 0xfffffff8);
    else put32(p.data(), 0x0ffffff8), put32(p.data() + 4, 0x0fffffff), put32(p.data() + 8, 0x0fffffff);
    return b.write(at + kept, 1, p.data()) && b.write(at + kept + size, 1, p.data());
}

// ---- Folders ---------------------------------------------------------------------------------------------------------------------------------
// The block in which an entry is. Missing: the folder is not that long.
Outcome Volume::locate(Medium& b, Cursor& c, std::uint32_t& block) {
    const std::uint32_t in = c.index / 16;
    if (c.first == 0 && type_ == Type::Fat16) return block = root_ + in, c.index < rootEntries_ ? Outcome::Fine : Outcome::Missing;
    if (c.index >= kMostEntries) return Outcome::Missing;
    if (c.cluster == 0) c.cluster = c.first ? c.first : rootCluster_, c.passed = 0;
    while (in / perCluster_ > c.passed) {
        std::uint32_t next = 0;
        if (const Outcome o = follows(b, c.cluster, next); o != Outcome::Fine) return o;
        if (next == kEnd) return Outcome::Missing;
        if (!good(next)) return Outcome::Broken;
        c.cluster = next, ++c.passed;
    }
    if (!good(c.cluster)) return Outcome::Broken;
    return block = blockOf(c.cluster) + in % perCluster_, Outcome::Fine;
}
Outcome Volume::next(Medium& b, Cursor& c, Entry& e, Spare* spare) {
    std::u16string letters;
    Cursor         from;
    int            due = 0, sum = 0, pieces = 0;  // the long name whose pieces have just come by, the last one first
    for (;; ++c.index) {
        std::uint32_t block = 0;
        if (const Outcome o = locate(b, c, block); o != Outcome::Fine) return o;
        const Byte* p = hold(b, window_, block, false);
        if (!p) return Outcome::Card;
        p += c.index % 16 * 32;
        if (spare && !spare->found && (p[0] == 0 || p[0] == kGone)) *spare = {true, c};
        if (p[0] == 0) return Outcome::Missing;
        const int kind = p[11] & 0x3f, n = p[0] & 0x1f;
        if (p[0] != kGone && kind == kPiece) {
            if (p[0] & 0x40 && n > 0 && n <= 20) from = c, pieces = due = n + 1, sum = p[13], letters.assign(static_cast<size_t>(13 * n), u'\0');
            if (due == 0 || n != due - 1 || n == 0 || p[13] != sum) {
                due = 0;
                continue;
            }
            due = n;
            for (size_t k = 0; k < 13; ++k) letters[static_cast<size_t>(13 * (n - 1)) + k] = static_cast<char16_t>(get16(p + kLetterAt[k]));
            continue;
        }
        if (p[0] == kGone || kind & kLabel) {
            due = 0;
            continue;
        }
        e       = Entry{};
        e.alias = shown(p, 0);
        e.name  = manner_ == Manner::Simple ? e.alias : shown(p, p[12]);
        e.from  = c;
        if (manner_ == Manner::Full && due == 1 && sumOf(p) == sum) {
            letters.resize(std::min(letters.find(u'\0'), letters.size()));
            e.name = narrow(letters), e.from = from, e.pieces = pieces;
        }
        e.folder = (kind & kFolder) != 0, e.locked = (kind & kLocked) != 0, e.hidden = (kind & kHidden) != 0;
        e.size = e.folder ? 0 : get32(p + 28), e.first = clusterIn(p), e.block = block, e.place = static_cast<int>(c.index % 16);
        if (type_ == Type::Fat16) e.first &= 0xffff;
        e.made.time = static_cast<std::uint16_t>(get16(p + 14)), e.made.date = static_cast<std::uint16_t>(get16(p + 16));
        e.changed.time = static_cast<std::uint16_t>(get16(p + 22)), e.changed.date = static_cast<std::uint16_t>(get16(p + 24));
        ++c.index;
        return Outcome::Fine;
    }
}
Outcome Volume::search(Medium& b, std::uint32_t folder, const std::string& name, Entry& e, Spare* spare) {
    Cursor c;
    c.first = folder;
    for (;;) {
        const Outcome o = next(b, c, e, spare);
        if (o == Outcome::Missing && spare && !spare->found) spare->at = c;
        if (o != Outcome::Fine || same(e.name, name) || same(e.alias, name)) return o;
    }
}
Outcome Volume::opens(Medium& b, std::uint32_t folder, const std::string& name, Entry& e) {
    const Outcome o = search(b, folder, name, e);
    return o == Outcome::Fine && e.folder ? measure(b, e.first) : o;
}
// The folder in which the last name of a path stands, and that name; nothing: it is the folder itself with which the path begins.
Outcome Volume::walk(Medium& b, const std::string& path, std::uint32_t& folder, std::string& last, int times) {
    last.clear();
    if (clusters_ == 0) return Outcome::Card;  // (it has not been mounted)
    for (const std::string& name : namesIn(path)) {
        Entry e;
        for (int k = 0; k < times && !last.empty(); ++k)
            if (const Outcome o = opens(b, folder, last, e); o != Outcome::Fine) return o;
        if (!last.empty() && !e.folder) return Outcome::NotFolder;
        if (!last.empty()) folder = e.first;
        last = name;
    }
    return Outcome::Fine;
}
Outcome Volume::find(Medium& b, const std::string& path, Entry& e, std::uint32_t from, int times) {
    std::string last;
    if (const Outcome o = walk(b, path, from, last, times); o != Outcome::Fine) return o;
    if (!last.empty()) return opens(b, from, last, e);
    e = Entry{}, e.name = e.alias = "/", e.folder = true, e.first = from;
    return Outcome::Fine;
}

bool Volume::legal(const std::string& name, Manner m) {
    if (m == Manner::Simple) return !eleven(name, m).empty();
    return !name.empty() && name != "." && name != ".." && wide(name).size() <= 255 && name.back() != '.' && name.back() != ' ' &&
           std::none_of(name.begin(), name.end(), [](char c) { return (c >= 0 && c < 32) || c == 127 || std::strchr("\"*/:<>?\\|", c); });
}
// n entries in a row that nobody uses. The folder becomes longer if it must.
Outcome Volume::space(Medium& b, std::uint32_t folder, int n, Cursor& from) {
    Cursor c;
    c.first = folder;
    for (int row = 0;; ++c.index) {
        std::uint32_t block = 0;
        Outcome       o     = locate(b, c, block);
        if (o == Outcome::Missing) {
            if ((folder == 0 && type_ == Type::Fat16) || c.index >= kMostEntries) return Outcome::Full;
            std::uint32_t more = c.cluster;
            if ((o = grow(b, more)) != Outcome::Fine || (o = clear(b, more)) != Outcome::Fine) return o;
            o = locate(b, c, block);
        }
        if (o != Outcome::Fine) return o;
        const Byte* const p = hold(b, window_, block, false);
        if (!p) return Outcome::Card;
        if (const Byte is = p[c.index % 16 * 32]; is != 0 && is != kGone) {
            row = 0;
            continue;
        }
        if (row++ == 0) from = c;
        if (row == n) return Outcome::Fine;
    }
}
// As the library of the Uno makes something new: it is an empty file at first, in the first place of the folder that is free.
Outcome Volume::creates(Medium& b, std::uint32_t folder, const std::string& name, bool isFolder, Stamp now, Entry& e) {
    Spare         spare;
    std::uint32_t block = 0;
    if (const Outcome o = search(b, folder, name, e, &spare); o != Outcome::Missing) return o == Outcome::Fine ? Outcome::Exists : o;
    if (!spare.found) {  // the folder becomes longer
        if ((folder == 0 && type_ == Type::Fat16) || spare.at.index >= kMostEntries) return Outcome::Full;
        if (const Outcome o = grow(b, spare.at.cluster); o != Outcome::Fine) return o;
        if (const Outcome o = clear(b, spare.at.cluster); o != Outcome::Fine) return o;
        ++spare.at.passed;
    }
    if (const Outcome o = locate(b, spare.at, block); o != Outcome::Fine) return o;
    const size_t      at  = static_cast<size_t>(spare.at.index % 16) * 32;
    const std::string raw = eleven(name, manner_);
    Byte              bytes[32] = {};
    std::copy_n(raw.begin(), 11, bytes);
    put16(bytes + 14, now.time), put16(bytes + 16, now.date), put16(bytes + 18, now.date), put16(bytes + 22, now.time), put16(bytes + 24, now.date);
    const auto writes = [&] {
        Byte* const p = hold(b, window_, block, true);
        return p && (std::copy_n(bytes, 32, p + at), true);
    };
    if (!writes() || !flush(b, window_)) return Outcome::Card;
    e = Entry{}, e.name = e.alias = shown(bytes, 0), e.from = spare.at, e.block = block, e.place = static_cast<int>(spare.at.index % 16), e.made = e.changed = now;
    if (!isFolder) return Outcome::Fine;
    // Then it gets a cluster, and becomes a folder. It has two entries from the beginning: itself, and the one that it is in.
    if (const Outcome o = grow(b, e.first); o != Outcome::Fine) return o;
    if (const Outcome o = clear(b, e.first); o != Outcome::Fine) return o;
    clusterTo(bytes, e.first);
    if (!writes() || !flush(b, window_)) return Outcome::Card;
    e.folder = true, bytes[11] = kFolder;
    Byte* const first = writes() ? hold(b, window_, blockOf(e.first), true) : nullptr;
    if (!first) return Outcome::Card;
    for (int k = 0; k < 2; ++k) {
        std::fill_n(bytes, 11, static_cast<Byte>(' ')), bytes[0] = '.', bytes[1] = k ? '.' : ' ';
        clusterTo(bytes, k ? folder : e.first), std::copy_n(bytes, 32, first + 32 * k);
    }
    return flush(b);
}
// And so it takes something away: what has any length is an empty file first, and then there is none.
Outcome Volume::erases(Medium& b, const Entry& e) {
    for (const bool gone : {false, true}) {
        if (!gone && !e.folder && e.size == 0) continue;
        if (const Outcome o = gone ? Outcome::Fine : release(b, e.first); o != Outcome::Fine) return o;
        Byte* const p = hold(b, window_, e.block, true);
        if (!p) return Outcome::Card;
        if (gone) p[32 * e.place] = kGone;
        else clusterTo(p + 32 * e.place, 0);
        if (!gone && !e.folder) put32(p + 32 * e.place + 28, 0);
        if (!flush(b, window_)) return Outcome::Card;
    }
    return Outcome::Fine;
}
// Writes a name into a folder, with these 32 bytes behind it.
Outcome Volume::enter(Medium& b, std::uint32_t folder, const std::string& name, const unsigned char* kept, Entry& e) {
    std::string raw = eleven(name, manner_);
    int         small = 0;
    if (!legal(name, manner_)) return Outcome::BadName;
    bool pieces = false;
    if (manner_ == Manner::Full) {
        // Small letters are two marks, one for what stands before the dot and one for the rest, as long as no capitals are among them.
        const size_t dot = std::min(name.rfind('.'), name.size());
        const auto   has = [&](size_t a, size_t z, char from, char to) { return std::any_of(name.begin() + static_cast<std::ptrdiff_t>(a), name.begin() + static_cast<std::ptrdiff_t>(z), [&](char c) { return c >= from && c <= to; }); };
        const bool   a = has(0, dot, 'a', 'z'), z = has(dot, name.size(), 'a', 'z');
        small  = (a ? kSmallBody : 0) | (z ? kSmallEnd : 0);
        pieces = raw.empty() || (a && has(0, dot, 'A', 'Z')) || (z && has(dot, name.size(), 'A', 'Z'));
        for (int k = 1; pieces; ++k) {
            Entry other;
            raw = aliasFor(name, k);
            const Outcome o = k > 99999 ? Outcome::Full : search(b, folder, shown(reinterpret_cast<const Byte*>(raw.data()), 0), other);
            if (o == Outcome::Missing) break;
            if (o != Outcome::Fine) return o;
        }
    }
    const std::u16string letters = pieces ? wide(name) : std::u16string();
    const int            n       = static_cast<int>((letters.size() + 12) / 13);
    Cursor               from;
    if (const Outcome o = space(b, folder, n + 1, from); o != Outcome::Fine) return o;
    Byte bytes[32];
    std::copy_n(kept, 32, bytes), std::copy_n(raw.begin(), 11, bytes);
    bytes[12] = static_cast<Byte>(pieces ? 0 : small);
    Cursor c = from;
    for (int k = n; k >= 0; --k, ++c.index) {
        std::uint32_t block = 0;
        if (const Outcome o = locate(b, c, block); o != Outcome::Fine) return o;
        Byte* p = hold(b, window_, block, true);
        if (!p) return Outcome::Card;
        p += c.index % 16 * 32;
        if (k == 0) {
            std::copy_n(bytes, 32, p);
            e.block = block, e.place = static_cast<int>(c.index % 16);
            continue;
        }
        std::fill_n(p, 32, Byte{0});
        p[0] = static_cast<Byte>(k | (k == n ? 0x40 : 0)), p[11] = kPiece, p[13] = static_cast<Byte>(sumOf(bytes));
        for (size_t i = 0; i < 13; ++i) {
            const size_t at = static_cast<size_t>(13 * (k - 1)) + i;
            put16(p + kLetterAt[i], at < letters.size() ? letters[at] : at == letters.size() ? 0 : 0xffff);
        }
    }
    e.alias = shown(bytes, 0), e.name = manner_ == Manner::Simple ? e.alias : name, e.from = from, e.pieces = n + 1;
    return Outcome::Fine;
}
Outcome Volume::make(Medium& b, const std::string& path, bool folder, Stamp now, Entry& e, std::uint32_t in) {
    std::uint32_t cluster = 0;
    std::string   last;
    if (manner_ == Manner::Simple && folder) {  // is the first one there? If not it is made. Then it is opened once more for the next one
        Outcome o = clusters_ ? Outcome::Exists : Outcome::Card;
        for (const std::string& name : namesIn(path)) {
            if (o == Outcome::Card) return o;
            if (!last.empty()) {
                if (o = opens(b, in, last, e); o != Outcome::Fine) return o;
                if (!e.folder) return Outcome::NotFolder;
                in = e.first;
            }
            if (!legal(last = name, manner_)) return Outcome::BadName;
            if (o = opens(b, in, name, e); o == Outcome::Fine) o = Outcome::Exists;
            else if (o != Outcome::Missing) return o;
            else if (o = creates(b, in, name, true, now, e); o != Outcome::Fine) return o;
        }
        return o;
    }
    if (const Outcome o = walk(b, path, in, last); o != Outcome::Fine) return o;
    if (last.empty()) return e = Entry{}, e.name = e.alias = "/", e.folder = true, e.first = in, Outcome::Exists;
    if (!legal(last, manner_)) return Outcome::BadName;
    if (manner_ == Manner::Simple) return creates(b, in, last, false, now, e);
    if (const Outcome o = search(b, in, last, e); o != Outcome::Missing) return o == Outcome::Fine ? Outcome::Exists : o;
    Byte p[32] = {};
    p[11]      = static_cast<Byte>(folder ? kFolder : manner_ == Manner::Full ? kArchive : 0);
    put16(p + 14, now.time), put16(p + 16, now.date), put16(p + 18, now.date), put16(p + 22, now.time), put16(p + 24, now.date);
    if (folder) {  // it has two entries from the beginning: itself, and the one that it is in
        if (const Outcome o = grow(b, cluster); o != Outcome::Fine) return o;
        if (const Outcome o = clear(b, cluster); o != Outcome::Fine) return o;
        Byte* const first = hold(b, window_, blockOf(cluster), true, true);
        if (!first) return Outcome::Card;
        std::fill_n(first, kBlockBytes, Byte{0});
        for (int k = 0; k < 2; ++k) {
            std::fill_n(p, 11, static_cast<Byte>(' ')), p[0] = '.', p[1] = k ? '.' : ' ';
            clusterTo(p, k ? in : cluster), std::copy_n(p, 32, first + 32 * k);
        }
        clusterTo(p, cluster);
    }
    e = Entry{};
    if (const Outcome o = enter(b, in, last, p, e); o != Outcome::Fine) {
        if (o == Outcome::Full && good(cluster) && release(b, cluster) == Outcome::Fine) flush(b);  // (nobody needs it now)
        return o;
    }
    e.folder = folder, e.first = cluster, e.made = e.changed = now;
    return flush(b);
}
Outcome Volume::strike(Medium& b, const Entry& e) {
    Cursor c = e.from;
    for (int k = 0; k < e.pieces; ++k, ++c.index) {
        std::uint32_t block = 0;
        if (const Outcome o = locate(b, c, block); o != Outcome::Fine) return o;
        Byte* p = hold(b, window_, block, true);
        if (!p) return Outcome::Card;
        p[c.index % 16 * 32] = kGone;
    }
    return Outcome::Fine;
}
Outcome Volume::remove(Medium& b, const std::string& path, bool folder, std::uint32_t from) {
    Entry       e;
    std::string last;
    if (const Outcome o = walk(b, path, from, last); o != Outcome::Fine) return o;
    if (last.empty()) return folder ? Outcome::Locked : Outcome::IsFolder;
    if (const Outcome o = search(b, from, last, e); o != Outcome::Fine) return o;
    if (e.folder != folder) return folder ? Outcome::NotFolder : Outcome::IsFolder;
    if (e.locked || e.block == 0) return Outcome::Locked;
    if (folder) {
        Cursor c;
        Entry  in;
        if (const Outcome o = measure(b, e.first); o != Outcome::Fine) return o;
        c.first = e.first;
        for (;;) {
            const Outcome o = next(b, c, in);
            if (o == Outcome::Missing) break;
            if (o != Outcome::Fine) return o;
            if (in.alias != "." && in.alias != "..") return Outcome::NotEmpty;
        }
    }
    if (manner_ == Manner::Simple) return erases(b, e);
    if (const Outcome o = strike(b, e); o != Outcome::Fine) return o;
    if (const Outcome o = release(b, e.first); o != Outcome::Fine) return o;
    return flush(b);
}
Outcome Volume::rename(Medium& b, const std::string& from, const std::string& to) {
    Entry         e, other;
    std::uint32_t in = 0;
    std::string   last;
    if (const Outcome o = find(b, from, e); o != Outcome::Fine) return o;
    if (const Outcome o = walk(b, to, in, last); o != Outcome::Fine) return o;
    if (e.block == 0 || last.empty()) return Outcome::Locked;
    if (!legal(last, manner_)) return Outcome::BadName;
    if (const Outcome o = search(b, in, last, other); o != Outcome::Missing && (o != Outcome::Fine || other.block != e.block || other.place != e.place)) return o == Outcome::Fine ? Outcome::Exists : o;
    if (e.folder) {  // (it cannot be put into itself)
        std::uint32_t up = in;
        for (int k = 0; up != 0 && k < 1000; ++k) {
            if (up == e.first) return Outcome::BadName;
            Cursor c;
            c.first = up, c.index = 1;
            if (const Outcome o = next(b, c, other); o != Outcome::Fine) return o;
            up = other.first;
        }
    }
    const Byte* const p = hold(b, window_, e.block, false);
    if (!p) return Outcome::Card;
    Byte kept[32];
    std::copy_n(p + 32 * e.place, 32, kept);
    if (const Outcome o = enter(b, in, last, kept, other); o != Outcome::Fine) return o;
    if (e.folder) {
        Byte* const first = good(e.first) ? hold(b, window_, blockOf(e.first), true) : nullptr;
        if (!first) return Outcome::Card;
        clusterTo(first + 32, in);
    }
    if (const Outcome o = strike(b, e); o != Outcome::Fine) return o;
    return flush(b);
}

// ---- Files ---------------------------------------------------------------------------------------------------------------------------------------
// At the end of a cluster: the next one, if the file goes on.
Outcome Volume::moves(Medium& b, Opened& f) {
    std::uint32_t next = f.entry.first;
    if (f.at > 0)
        if (const Outcome o = follows(b, f.cluster, next); o != Outcome::Fine) return o;
    if (!good(next)) return next == kEnd || (next == 0 && f.at == 0) ? Outcome::Missing : Outcome::Broken;
    return f.cluster = next, Outcome::Fine;
}
Outcome Volume::read(Medium& b, Opened& f, size_t n, std::string& to) {
    Cache& c = cacheOf(f);
    n = f.at < f.entry.size ? std::min<size_t>(n, f.entry.size - f.at) : 0;
    while (n > 0) {
        const std::uint32_t in = f.at % kBlockBytes, nth = f.at / kBlockBytes % perCluster_;
        if (in == 0 && nth == 0)
            if (const Outcome o = moves(b, f); o != Outcome::Fine) return o == Outcome::Missing ? Outcome::Broken : o;
        const std::uint32_t block = blockOf(f.cluster) + nth;
        size_t              some  = std::min<size_t>(n, kBlockBytes - in);
        if (some == kBlockBytes && c.block != block) {  // whole blocks go straight to where they are wanted
            const std::uint32_t whole = manner_ == Manner::Simple ? 1 : std::min(static_cast<std::uint32_t>(n / kBlockBytes), perCluster_ - nth);
            if (c.changed && c.block - block < whole && !flush(b, c)) return Outcome::Card;
            some = static_cast<size_t>(whole) * kBlockBytes;
            to.resize(to.size() + some);
            if (!b.read(block, whole, reinterpret_cast<Byte*>(&to[to.size() - some]))) return to.resize(to.size() - some), Outcome::Card;
        } else {
            const Byte* const p = hold(b, c, block, false);
            if (!p) return Outcome::Card;
            to.append(reinterpret_cast<const char*>(p + in), some);
        }
        f.at += static_cast<std::uint32_t>(some), n -= some;
    }
    return Outcome::Fine;
}
Outcome Volume::write(Medium& b, Opened& f, const std::string& bytes, size_t& done) {
    Cache& c = cacheOf(f);
    for (done = 0; done < bytes.size();) {
        const std::uint32_t in = f.at % kBlockBytes, nth = f.at / kBlockBytes % perCluster_;
        const size_t        n = std::min<size_t>(bytes.size() - done, 0xffffffffu - f.at);
        if (n == 0) return Outcome::Full;  // (4 GB: no file can be longer)
        if (in == 0 && nth == 0) {
            Outcome o = moves(b, f);
            if (o == Outcome::Missing) {
                std::uint32_t more = f.at > 0 ? f.cluster : 0;
                if ((o = grow(b, more)) != Outcome::Fine) return o;
                if (f.at == 0) f.entry.first = more, f.changed = true;
                f.cluster = more;
            } else if (o != Outcome::Fine) {
                return o;
            }
        }
        const std::uint32_t block = blockOf(f.cluster) + nth;
        size_t              some  = std::min<size_t>(n, kBlockBytes - in);
        const Byte* const   from  = reinterpret_cast<const Byte*>(bytes.data()) + done;
        if (some == kBlockBytes) {
            const std::uint32_t whole = manner_ == Manner::Simple ? 1 : std::min(static_cast<std::uint32_t>(n / kBlockBytes), perCluster_ - nth);
            if (c.block != Cache::kNone && c.block - block < whole) c.block = Cache::kNone, c.changed = false;
            if (!b.write(block, whole, from)) return Outcome::Card;
            some = static_cast<size_t>(whole) * kBlockBytes;
        } else {
            Byte* const p = hold(b, c, block, true, in == 0 && f.at >= f.entry.size);
            if (!p) return Outcome::Card;
            std::copy_n(from, some, p + in);
        }
        f.at += static_cast<std::uint32_t>(some), done += some;
        f.changed    = f.changed || f.at > f.entry.size || manner_ == Manner::Full;  // (what is written over the old bytes is no news for the folder)
        f.entry.size = std::max(f.entry.size, f.at);
    }
    return Outcome::Fine;
}
Outcome Volume::seek(Medium& b, Opened& f, std::uint32_t to) {
    to = std::min(to, f.entry.size);
    if (to == 0) return f.at = f.cluster = 0, Outcome::Fine;
    const std::uint32_t each = perCluster_ * kBlockBytes, want = (to - 1) / each;
    std::uint32_t       have = f.at ? (f.at - 1) / each : 0, c = f.cluster;
    if (f.at == 0 || want < have) have = 0, c = f.entry.first;
    for (; have < want; ++have) {
        std::uint32_t next = 0;
        if (const Outcome o = follows(b, c, next); o != Outcome::Fine) return o;
        c = next;
    }
    if (!good(c)) return Outcome::Broken;
    return f.at = to, f.cluster = c, Outcome::Fine;
}
bool Volume::handy(const Opened& f, size_t n) const {
    const std::uint32_t in = f.at % kBlockBytes, nth = f.at / kBlockBytes % perCluster_;
    if (n == 0) return true;
    return n < kBlockBytes && in + n <= kBlockBytes && in + nth > 0 && (manner_ == Manner::Simple ? window_ : f.own).block == blockOf(f.cluster) + nth;
}
Outcome Volume::cut(Medium& b, Opened& f) {
    if (f.at >= f.entry.size) return Outcome::Fine;
    if (!flush(b, f.own)) return Outcome::Card;
    f.own.block = Cache::kNone;
    std::uint32_t rest = f.entry.first;
    if (f.at == 0) {
        f.entry.first = 0;
    } else {
        if (const Outcome o = follows(b, f.cluster, rest); o != Outcome::Fine) return o;
        if (manner_ == Manner::Simple)  // (this library frees what comes behind it first)
            if (const Outcome o = release(b, rest); o != Outcome::Fine) return o;
        if (good(rest))
            if (const Outcome o = link(b, f.cluster, kEnd); o != Outcome::Fine) return o;
        if (manner_ == Manner::Simple) rest = 0;
    }
    f.entry.size = f.at, f.changed = true;
    return release(b, rest);
}
Outcome Volume::sync(Medium& b, Opened& f, Stamp now) {
    if (!flush(b, f.own)) return Outcome::Card;
    if (f.changed) {
        Byte* p = hold(b, window_, f.entry.block, true);
        if (!p) return Outcome::Card;
        p += 32 * f.entry.place;
        if (manner_ == Manner::Full) p[11] |= kArchive;
        clusterTo(p, f.entry.first), put32(p + 28, f.entry.size), put16(p + 22, now.time), put16(p + 24, now.date), put16(p + 18, now.date);
        f.entry.changed = now, f.changed = false;
    }
    return flush(b);
}

// ---- What the lab itself does with a card ------------------------------------------------------------------------------------------------------
namespace {

void listFolder(Medium& b, Volume& v, std::uint32_t first, const std::string& front, std::vector<CardFile>& all, size_t most, int deep) {
    Volume::Cursor c;
    Volume::Entry  e;
    c.first = first;
    while (all.size() < most && v.next(b, c, e) == Outcome::Fine) {
        if (e.alias == "." || e.alias == "..") continue;
        all.push_back({front + e.name, e.alias, e.folder, e.size, e.changed});
        if (e.folder && deep < 16 && e.first != first) listFolder(b, v, e.first, front + e.name + "/", all, most, deep + 1);
    }
}

}  // namespace

bool listCard(Medium& b, std::vector<CardFile>& all, size_t most) {
    Volume v;
    all.clear();
    if (v.mount(b) != Outcome::Fine) return false;
    listFolder(b, v, 0, "", all, most, 0);
    return true;
}
bool readCard(Medium& b, const std::string& path, std::string& bytes, size_t most) {
    Volume         v;
    Volume::Opened f;
    bytes.clear();
    return v.mount(b) == Outcome::Fine && v.find(b, path, f.entry) == Outcome::Fine && !f.entry.folder && v.read(b, f, most, bytes) == Outcome::Fine;
}
Outcome writeCard(Medium& b, const std::string& path, const std::string& bytes, Stamp now) {
    Volume         v;
    Volume::Opened f;
    size_t         done = 0;
    Outcome        o    = v.mount(b);
    for (size_t k = path.find('/', 1); o == Outcome::Fine && k != std::string::npos; k = path.find('/', k + 1)) {
        o = v.make(b, path.substr(0, k), true, now, f.entry);
        if (o == Outcome::Exists) o = Outcome::Fine;
    }
    if (o != Outcome::Fine) return o;
    o = v.find(b, path, f.entry);
    if (o == Outcome::Missing) o = v.make(b, path, false, now, f.entry);
    if (o == Outcome::Fine && f.entry.folder) o = Outcome::IsFolder;
    if (o == Outcome::Fine) o = v.cut(b, f);
    if (o == Outcome::Fine) o = v.write(b, f, bytes, done);
    const Outcome last = v.sync(b, f, now);
    return o == Outcome::Fine ? last : o;
}
Outcome eraseCard(Medium& b, const std::string& path) {
    Volume  v;
    Outcome o = v.mount(b);
    if (o == Outcome::Fine) o = v.remove(b, path, false);
    if (o != Outcome::IsFolder) return o;
    std::vector<CardFile> all;
    listCard(b, all, 100000);
    for (size_t k = all.size(); k-- > 0;)  // (what is in a folder is listed after it)
        if (all[k].path.compare(0, path.size() + 1, path + "/") == 0) v.remove(b, all[k].path, all[k].folder);
    return v.remove(b, path, true);
}

}  // namespace ckt
