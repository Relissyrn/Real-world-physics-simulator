// =============================================================================
//  circuit_tests_cards.hpp  -  checks of memory cards: the controller in them, the
//                              files, the libraries, and what people do wrong
// =============================================================================
//  A part of circuit_tests.cpp, whose helpers it uses. What is on a card is read by
//  Survey, which knows nothing of the lab's own file system (circuit/volume.hpp), only
//  Microsoft's "FAT: General Overview of On-Disk Format". The controller is asked by a
//  host after the specification of the SD Association. What the sketch for an Uno has
//  to print was printed by the real library of the Arduino IDE (SD 1.3.0), translated
//  by its compiler and carried out as machine code.
// =============================================================================
#pragma once

#include "circuit/card.hpp"
#include "circuit/cards.hpp"

#include <random>

namespace {

// ---- A card, read by somebody else ------------------------------------------------------------------------------------------------------
struct Survey {
    std::map<std::string, std::string> files;  // by their paths; that of a folder ends with a /
    std::string                        bad;
    std::string                        undone;    // what somebody has not brought to its end: so it is if the supply fails in the middle
    int                                bits = 0;  // of an entry of its table

    explicit Survey(ckt::Medium& b) : b_(b) {
        std::string boot = block(0);
        if (two(boot, 510) != 0xaa55) { bad = " no mark at its very beginning;"; return; }
        if ((one(boot, 0) != 0xeb && one(boot, 0) != 0xe9) || two(boot, 11) != 512) {  // a table of partitions
            start_ = four(boot, 454);
            if (start_ + four(boot, 458) != b.count()) wrong("its partition does not end with the card");
            boot = block(start_);
        }
        if (two(boot, 510) != 0xaa55 || two(boot, 11) != 512) { bad += " no boot block;"; return; }
        const std::uint32_t kept = two(boot, 14), tables = one(boot, 16), entries = two(boot, 17), total = two(boot, 19) ? two(boot, 19) : four(boot, 32);
        per_ = one(boot, 13), table_ = start_ + kept, length_ = two(boot, 22) ? two(boot, 22) : four(boot, 36);
        data_ = table_ + tables * length_ + (entries * 32 + 511) / 512, clusters_ = (start_ + total - data_) / per_, bits = clusters_ < 65525 ? 16 : 32;
        if (four(boot, 28) != start_) wrong("its boot block does not know where it stands");
        if (start_ + total > b.count()) wrong("it is longer than the card");
        if (clusters_ < 4085 || (bits == 16) != (two(boot, 22) != 0)) wrong("its kind does not fit its size");
        if (length_ * (bits == 16 ? 256 : 128) < clusters_ + 2) wrong("its table is too short");
        // The table, and its copy
        next_.resize(static_cast<size_t>(clusters_) + 2);
        for (std::uint32_t k = 0; k < length_; ++k) {
            const std::string a = block(table_ + k);
            if (tables != 2) wrong("not two tables");
            if (a != block(table_ + length_ + k)) left("its two tables differ");
            if (a.find_first_not_of('\0') == std::string::npos) continue;
            for (std::uint32_t q = 0; q < 512u * 8 / static_cast<unsigned>(bits); ++q) {
                const size_t        c = static_cast<size_t>(k) * (512 * 8 / static_cast<unsigned>(bits)) + q;
                const std::uint32_t n = bits == 16 ? two(a, 2 * q) : four(a, 4 * q) & 0xfffffff;
                if (c < next_.size()) next_[c] = bits == 16 && n >= 0xfff8 ? 0xfffffff : n;
                else if (n) wrong("a cluster behind the last one");
            }
        }
        if ((next_[0] & 0xff) != one(boot, 21) && next_[0] < 0xffffff8) wrong("the first entry of its table");
        next_[0] = next_[1] = 0;
        // All folders
        if (bits == 32) folder(chain(four(boot, 44), "the topmost folder"), "", 0, 0);
        else {
            std::string all;
            for (std::uint32_t k = 0; k < entries / 16; ++k) all += block(table_ + tables * length_ + k);
            folder(all, "", 0, 0);
        }
        for (size_t c = 2; c < next_.size(); ++c)
            if (next_[c] != 0 && !owner_.count(static_cast<std::uint32_t>(c))) left("clusters that belong to nothing");
        if (bits == 32) {
            const std::string info = block(start_ + two(boot, 48));
            if (four(info, 0) != 0x41615252 || four(info, 484) != 0x61417272) wrong("no marks where it notes what is free");
            const std::uint32_t says = four(info, 488), is = static_cast<std::uint32_t>(std::count(next_.begin() + 2, next_.end(), 0u));
            if (says != 0xffffffff && says != is) left(kCount);
            if (block(start_ + two(boot, 50)).substr(0, 90) != boot.substr(0, 90)) wrong("the copy of its boot block differs");
        }
    }
    static constexpr const char* kCount = "another number of free clusters is noted than there are";

private:
    void        wrong(const std::string& what) { if (bad.size() < 400) bad += " " + what + ";"; }
    void        left(const std::string& what) { if (undone.find(what) == std::string::npos) undone += " " + what + ";"; }
    std::string block(std::uint32_t n) {
        std::string s(512, '\0');
        if (!b_.read(n, 1, reinterpret_cast<unsigned char*>(&s[0]))) wrong("a block cannot be read");
        return s;
    }
    static std::uint32_t one(const std::string& s, size_t k) { return static_cast<unsigned char>(s[k]); }
    static std::uint32_t two(const std::string& s, size_t k) { return one(s, k) | one(s, k + 1) << 8; }
    static std::uint32_t four(const std::string& s, size_t k) { return two(s, k) | two(s, k + 2) << 16; }
    std::string chain(std::uint32_t c, const std::string& who) {
        std::string all;
        for (;; c = next_[c]) {
            if (c < 2 || c >= next_.size()) return wrong("a wrong cluster in " + who), all;
            if (!owner_.insert({c, who}).second) return wrong("a cluster belongs to " + who + " and to " + owner_[c]), all;
            for (std::uint32_t k = 0; k < per_; ++k) all += block(data_ + (c - 2) * per_ + k);
            if (next_[c] == 0) return wrong("a free cluster in " + who), all;
            if (next_[c] >= 0xffffff8) return all;
        }
    }
    static std::string letters(const std::string& utf16) {  // as UTF-8; whole letters only
        std::string s;
        for (size_t k = 0; k + 1 < utf16.size(); k += 2) {
            std::uint32_t u = two(utf16, k);
            if (u >= 0xd800 && u < 0xdc00 && k + 3 < utf16.size()) u = 0x10000 + ((u & 0x3ff) << 10) + (two(utf16, k + 2) & 0x3ff), k += 2;
            if (u < 0x80) s += static_cast<char>(u);
            else if (u < 0x800) s += static_cast<char>(0xc0 | u >> 6), s += static_cast<char>(0x80 | (u & 63));
            else if (u < 0x10000) s += static_cast<char>(0xe0 | u >> 12), s += static_cast<char>(0x80 | (u >> 6 & 63)), s += static_cast<char>(0x80 | (u & 63));
            else s += static_cast<char>(0xf0 | u >> 18), s += static_cast<char>(0x80 | (u >> 12 & 63)), s += static_cast<char>(0x80 | (u >> 6 & 63)), s += static_cast<char>(0x80 | (u & 63));
        }
        return s;
    }
    void folder(const std::string& all, const std::string& path, std::uint32_t own, std::uint32_t above) {
        std::vector<std::string> pieces;  // of a long name
        std::set<std::string>    names;
        for (size_t k = 0; k + 32 <= all.size(); k += 32) {
            const std::string e = all.substr(k, 32);
            if (e[0] == '\0') {
                if (all.find_first_not_of('\0', k) != std::string::npos) wrong("something behind the end of " + path);
                break;
            }
            if (one(e, 0) == 0xe5) { pieces.clear(); continue; }
            if ((one(e, 11) & 0x3f) == 0x0f) {
                if (one(e, 0) & 0x40) pieces.clear();
                else if (pieces.empty() || (one(pieces.back(), 0) & 0x1f) != one(e, 0) + 1) wrong("a long name in the wrong order in " + path);
                pieces.push_back(e);
                continue;
            }
            const std::uint32_t at = two(e, 20) << 16 | two(e, 26), size = four(e, 28);
            const std::string   eight = e.substr(0, 11);
            const bool          inside = (one(e, 11) & 0x10) != 0;
            if (own && k < 64) {
                if (eight != (k ? "..         " : ".          ") || !inside || at != (k ? above : own)) wrong(path + " does not know itself");
                continue;
            }
            if (one(e, 11) & 8) continue;  // (the name of the card)
            std::string name = eight.substr(0, 8), ends = eight.substr(8);
            while (!name.empty() && name.back() == ' ') name.pop_back();
            while (!ends.empty() && ends.back() == ' ') ends.pop_back();
            if (name.empty() || (name + ends).find_first_of(" .\"*+,/:;<=>?[\\]|abcdefghijklmnopqrstuvwxyz") != std::string::npos) wrong("a wrong short name in " + path);
            if (one(e, 12) & 8) std::transform(name.begin(), name.end(), name.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
            if (one(e, 12) & 16) std::transform(ends.begin(), ends.end(), ends.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
            name += ends.empty() ? "" : "." + ends;
            if (!pieces.empty()) {
                std::uint32_t sum = 0;
                for (char c : eight) sum = ((sum & 1) << 7) + (sum >> 1) + static_cast<unsigned char>(c), sum &= 255;
                std::string units;
                for (auto p = pieces.rbegin(); p != pieces.rend(); ++p) units += p->substr(1, 10) + p->substr(14, 12) + p->substr(28, 4), sum = one(*p, 13) == sum ? sum : 999;
                if (sum == 999 || (one(pieces.back(), 0) & 0x1f) != 1) wrong("a long name that does not belong to " + path + name);
                for (size_t q = 0; q < units.size(); q += 2)
                    if (two(units, q) == 0) { units.resize(q); break; }
                name = letters(units);
            }
            pieces.clear();
            const std::uint32_t date = two(e, 24);
            if ((date & 31) < 1 || (date >> 5 & 15) < 1 || (date >> 5 & 15) > 12) wrong("no date of " + path + name);
            std::string low = name;
            for (char& c : low) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
            if (!names.insert(low).second) wrong(path + name + " is there twice");
            if (inside) {
                if (size) wrong("a folder with a size: " + path + name);
                files[path + name + "/"] = "";
                folder(chain(at, path + name), path + name + "/", at, own);
                continue;
            }
            std::string bytes = at ? chain(at, path + name) : std::string();
            const size_t room = (static_cast<size_t>(size) + per_ * 512 - 1) / (per_ * 512) * (per_ * 512);
            if (bytes.size() < room) wrong(path + name + say(" has %zu bytes of room for %u", bytes.size(), static_cast<unsigned>(size)));
            if (bytes.size() > room) left("a file with more room than its size needs");
            bytes.resize(std::min<size_t>(bytes.size(), size)), files[path + name] = bytes;
        }
        if (!pieces.empty()) wrong("a long name without a file in " + path);
    }

    ckt::Medium&                         b_;
    std::uint32_t                        start_ = 0, per_ = 1, table_ = 0, length_ = 0, data_ = 0, clusters_ = 0;
    std::vector<std::uint32_t>           next_;
    std::map<std::uint32_t, std::string> owner_;
};

// ---- The controller -----------------------------------------------------------------------------------------------------------------------
// A computer that talks to it byte by byte. It always asks first what comes next, and looks whether that comes.
struct CardHost {
    ckt::CardChip& c;
    double         t = 0.0, each = 2e-6;
    std::mt19937   dice{1};
    std::string    bad;
    long long      compared = 0;
    ckt::Offer     offer;
    size_t         used = 0;
    double         over = 0.0;
    bool           fresh = false;
    explicit CardHost(ckt::CardChip& chip) : c(chip) {}
    void wants(bool good, const char* what) { if (!good && bad.size() < 300) bad += std::string(" ") + what + ";"; }
    int  swap(int b) {
        if (!c.selected()) return c.clocks(8), t += each, 0xff;
        if (!fresh || used >= offer.bytes.size() || (used > 0 && over >= offer.until) || dice() % 5 == 0) offer = c.offers(), used = 0, fresh = true;
        const int want = static_cast<unsigned char>(offer.bytes[used++]), got = c.next();
        ++compared, wants(want == got, "something else came than was announced");
        t += each, c.takes(b, t), over = t;
        if (!offer.blind && b != 0xff) fresh = false;
        return got;
    }
    void select(bool down) { c.select(down, t), fresh = false; }
    void anew() { select(false), swap(0xff), select(true); }
    int  asks(int command, std::uint32_t argument, bool sum = true) {
        std::string s{static_cast<char>(0x40 | command)};
        for (int k = 24; k >= 0; k -= 8) s += static_cast<char>(argument >> k & 255);
        s += static_cast<char>(sum ? ckt::cardSum7(s) : 0xff);
        for (char x : s) swap(static_cast<unsigned char>(x));
        int r = 0xff;
        for (int k = 0; k < 9 && r == 0xff; ++k) r = swap(0xff);
        return r;
    }
    int         app(int command, std::uint32_t argument) { return asks(55, 0), asks(command, argument); }
    std::string rest(int n) {
        std::string s;
        for (; n > 0; --n) s += static_cast<char>(swap(0xff));
        return s;
    }
    bool ready() {
        const double end = t + 0.5;
        while (swap(0xff) != 0xff)
            if (t > end) return false;
        return true;
    }
    std::string block(int n) {  // empty: it did not come, or its sum is wrong
        const double end = t + 0.3;
        int          b = 0xff;
        while ((b = swap(0xff)) == 0xff)
            if (t > end) return {};
        if (b != 0xfe) return {};
        const std::string s = rest(n), sum = rest(2);
        return (static_cast<unsigned char>(sum[0]) << 8 | static_cast<unsigned char>(sum[1])) == ckt::cardSum16(s) ? s : std::string();
    }
    int gives(const std::string& s, int token = 0xfe, int spoilt = 0) {
        swap(token);
        for (char x : s) swap(static_cast<unsigned char>(x));
        const int sum = ckt::cardSum16(s) ^ spoilt;
        swap(sum >> 8), swap(sum & 255);
        return swap(0xff) & 0x1f;
    }
    std::string some() {
        std::string s(512, '\0');
        for (char& x : s) x = static_cast<char>(dice());
        return s;
    }
    void wakes(ckt::CardChip::Make make) {
        using Make = ckt::CardChip::Make;
        select(false), t += 2e-3, each = 2e-5;
        for (int k = 0; k < 10; ++k) swap(0xff);
        select(true), wants(asks(0, 0) == 1, "CMD0");
        const int r = asks(8, 0x1aa);
        if (make == Make::Old) wants(r == 5, "CMD8 of an old one");
        else wants(r == 1 && rest(4) == std::string("\0\0\1\xaa", 4), "CMD8");
        int k = 0;
        for (; app(41, make == Make::Old ? 0 : 0x40000000) != 0 && k < 500; ++k) t += 1e-3;
        wants(k < 500, "ACMD41"), wants(asks(58, 0) == 0, "CMD58");
        wants(static_cast<unsigned char>(rest(4)[0]) == (make == Make::High ? 0xc0 : 0x80), "its OCR"), each = 2e-6;
    }
};

void testCardController() {
    using Make = ckt::CardChip::Make;
    static const std::uint32_t kSizes[3] = {1984000, 3862528, 15523840};
    std::string bad;
    long long   compared = 0, blocks = 0;
    for (int m = 0; m < 3; ++m) {
        const Make          make  = static_cast<Make>(m);
        const std::uint32_t unit = make == Make::High ? 1 : 512, size = kSizes[m];
        ckt::CardChip       c;
        c.insert(std::make_shared<ckt::Store>(size), make, 77);
        CardHost h(c);
        // It sleeps without a supply, before a millisecond is over, and without 74 clocks.
        h.select(true), h.wants(h.asks(0, 0) == 0xff, "an answer without a supply");
        c.power(true, h.t), h.select(true), h.wants(h.asks(0, 0) == 0xff && c.early(), "an answer without its clocks");
        c.power(false, h.t), c.power(true, h.t), h.select(false), h.rest(10), h.select(true), h.each = 1e-6, h.wants(h.asks(0, 0) == 0xff, "an answer too early");
        c.power(false, h.t), c.power(true, h.t), h.wakes(make);
        // What it says of itself
        h.wants(h.asks(9, 0) == 0, "CMD9");
        const std::string csd = h.block(16);
        const auto        of  = [&](int high, int low) {
            std::uint32_t v = 0;
            for (int k = high; k >= low; --k) v = v << 1 | (static_cast<unsigned char>(csd[static_cast<size_t>(15 - k / 8)]) >> (k % 8) & 1);
            return v;
        };
        h.wants(csd.size() == 16 && static_cast<unsigned char>(csd[15]) == ckt::cardSum7(csd.substr(0, 15)), "the sum of its CSD");
        h.wants((make == Make::High ? (of(69, 48) + 1) * 1024 : (of(73, 62) + 1) << (of(49, 47) + 2) << (of(83, 80) - 9)) == size, "its size");
        // Blocks, and what should be in them
        std::map<std::uint32_t, std::string> should;
        const auto at = [&](std::uint32_t k) { return should.count(k) ? should[k] : std::string(512, '\0'); };
        for (int round = 0; round < 150; ++round) {
            const std::uint32_t k = h.dice() % 40 + (h.dice() % 2 ? size - 60 : 100);
            const int           what = static_cast<int>(h.dice() % 8), n = 1 + static_cast<int>(h.dice() % 9);
            if (h.dice() % 10 == 0) h.select(false), h.swap(0xff), h.t += 1e-3 * (h.dice() % 30), h.select(true);
            h.wants(h.ready(), "it stays busy");
            if (what < 2) {
                h.wants(h.asks(17, k * unit) == 0 && h.block(512) == at(k), "a block that is read");
            } else if (what < 4) {
                should[k] = h.some();
                h.wants(h.asks(24, k * unit) == 0 && (h.rest(static_cast<int>(h.dice() % 9)), h.gives(should[k]) == 5), "a block that is written");
                if (h.dice() % 2) h.anew();  // (it goes on writing)
            } else if (what == 4) {
                h.wants(h.asks(18, k * unit) == 0, "CMD18");
                for (int q = 0; q < n; ++q) {
                    h.wants(h.block(512) == at(k + static_cast<unsigned>(q)), "one of several blocks");
                    if (h.dice() % 4 == 0) h.anew();
                }
                h.rest(static_cast<int>(h.dice() % 600)), h.asks(12, 0), h.rest(20);
            } else if (what == 5) {
                h.wants(h.asks(25, k * unit) == 0, "CMD25");
                for (int q = 0; q < n; ++q) {
                    const std::string s = should[k + static_cast<unsigned>(q)] = h.some();
                    h.wants(h.gives(s, 0xfc) == 5 && h.ready(), "one of several blocks that are written");
                }
                h.swap(0xfd), h.swap(0xff), h.ready(), h.app(22, 0);
                const std::string well = h.block(4);
                h.wants(well.size() == 4 && well[3] == n, "how many it has written");
            } else if (what == 6) {
                h.wants(h.asks(32, k * unit) == 0 && h.asks(33, (k + 3) * unit) == 0 && h.asks(38, 0) == 0 && h.ready(), "erasing");
                for (std::uint32_t q = 0; q < 4; ++q) should.erase(k + q);
            } else {
                h.wants(h.asks(17, (size + 5) * unit) == 0x40, "a block behind its end"), h.wants(h.asks(33, 0) == 0x10, "erasing from the end"), h.wants(h.asks(20, 0) == 4, "a command that there is not"), h.wants(h.asks(13, 0) == 0 && h.rest(1)[0] == 0, "CMD13");
            }
        }
        h.wants(h.ready() && h.asks(59, 1) == 0 && h.asks(13, 0, false) == 8, "a wrong sum behind a command");
        h.wants(h.asks(24, 200 * unit) == 0 && h.gives(h.some(), 0xfe, 1) == 0xb && h.ready() && h.asks(17, 200 * unit) == 0 && h.block(512) == at(200), "a wrong sum behind a block"), h.asks(59, 0);
        // The supply fails while it writes, and when it is through with that
        for (bool late : {false, true}) {
            const std::string was = at(301), s = h.some();
            h.wants(h.asks(24, 301 * unit) == 0 && h.gives(s) == 5, "a block before the supply fails"), h.t += late ? 0.2 : 0.0;
            c.power(false, h.t), c.power(true, h.t), h.wakes(make);
            h.wants(h.asks(17, 301 * unit) == 0 && h.block(512) == (late ? s : was), "what is left after the supply has failed"), should[301] = late ? s : was;
        }
        // Whatever it hears, it does what it has announced, and can be woken again.
        for (int round = 0; round < 100; ++round) {
            const bool mild = h.dice() % 2 != 0;
            for (unsigned q = h.dice() % 700; q > 0; --q) h.swap(!mild || h.dice() % 12 == 0 ? static_cast<int>(h.dice() & 255) : 0xff);
            if (h.dice() % 3 == 0) h.select(h.dice() % 3 != 0);
            if (h.dice() % 7 == 0) h.asks(static_cast<int>(h.dice() % 64), h.dice() % 3 ? h.dice() % 1000 : h.dice());
            h.t += h.dice() % 2 ? 1e-3 : 0.0;
        }
        c.power(false, h.t), c.power(true, h.t), h.wakes(make);
        if (!h.bad.empty()) bad += say(" card %d:", m) + h.bad;
        compared += h.compared, blocks += c.blocksRead + c.blocksWritten;
    }
    result(bad.empty(), "The controller of a memory card", bad.empty() ? say("three generations of them, %lld blocks; %lld bytes came as it had announced them", blocks, compared) : bad);
}

// ---- Files ----------------------------------------------------------------------------------------------------------------------------------
// Everything that one can do with files, at random, and a list of what has to be on the card then.
void testCardFiles() {
    using ckt::Outcome;
    using ckt::Stamp;
    using ckt::Volume;
    struct Node { std::string shown, bytes; bool folder = false; };
    static const char* const kNames[2][12] = {{"A.TXT", "LOG.CSV", "B2", "DATA", "X.Y", "PHOTO1.JPG", "UPPER.TXT", "N0", "N1.BIN", "FOLDER", "C", "LAST.DAT"},
                                              {"a.txt", "LOG.CSV", "a file with a long name.txt", "A File With A Long Name too.txt", "x.y.z", ".hidden", "photo0001.jpeg", "MiXed.TxT", "\xd0\x9f\xd1\x80\xd0\xb8\xd0\xb2\xd0\xb5\xd1\x82.txt", "sub", "exactly13char", "M\xc3\xbcll \xf0\x9f\x98\x80.dat"}};
    static const std::uint32_t kSizes[] = {1984000, 3862528, 245760, 15523840, 124735488};
    const auto  low   = [](std::string s) { for (char& c : s) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; return s; };
    std::string bad;
    int         done = 0, cards = 0, things = 0;
    for (int seed = 0; seed < 40; ++seed) {
        std::mt19937 dice(static_cast<unsigned>(seed));
        const auto   pick = [&](size_t n) { return static_cast<size_t>(dice() % n); };
        const bool   full = seed % 2 != 0;
        const std::uint32_t size = kSizes[pick(5)];
        ckt::Store   b(size);
        Volume       v(full ? Volume::Manner::Full : Volume::Manner::Simple);
        std::string  why;
        if (!Volume::format(b, size > 4000000 ? Volume::Type::Fat32 : Volume::Type::Fat16, pick(4) != 0) || v.mount(b) != Outcome::Fine) why = " it cannot be formatted;";
        std::map<std::string, Node> model;
        struct Open { std::string key; Volume::Opened o; size_t at = 0; };
        std::vector<Open> open;
        int        second = 0;
        const auto now    = [&] { return ++second, Stamp::of(2027, 1, 1 + second / 3600, second / 60 % 24, second % 60, 30); };
        const auto under  = [](const std::string& k, const std::string& of) { return k == of || k.compare(0, of.size() + 1, of + "/") == 0; };
        const auto inUse  = [&](const std::string& k) { return std::any_of(open.begin(), open.end(), [&](const Open& p) { return under(p.key, k); }); };
        const auto place  = [&] {  // a name in some folder that there is
            std::vector<std::string> in{""};
            for (const auto& m : model)
                if (m.second.folder && std::count(m.first.begin(), m.first.end(), '/') < 3) in.push_back(m.second.shown + "/");
            return in[pick(in.size())] + kNames[full][pick(12)];
        };
        const auto expect = [&](const char* what, const std::string& path, Outcome is, Outcome should) {
            if (is != should && why.empty()) why = say(" %s %s: %d instead of %d;", what, path.c_str(), static_cast<int>(is), static_cast<int>(should));
            return is == Outcome::Fine && should == Outcome::Fine;
        };
        for (int k = 0; k < 250 && why.empty(); ++k, ++done) {
            const std::string path = place(), key = low(path);
            const auto        is = model.find(key);
            const size_t      what = pick(22);
            Volume::Entry     e;
            if (what < 2) {
                if (expect("a folder", path, v.make(b, path, true, now(), e), is != model.end() ? Outcome::Exists : Outcome::Fine)) model[key] = {path, "", true};
            } else if (what < 4) {
                if (expect("looking for", path, v.find(b, low(path), e), is == model.end() ? Outcome::Missing : Outcome::Fine) && (e.folder != is->second.folder || (!e.folder && !inUse(key) && e.size != is->second.bytes.size()))) why = " found something else: " + path + ";";
            } else if (what < 5) {
                if (is != model.end() && inUse(key)) continue;
                const bool folder = pick(3) == 0, kids = std::any_of(model.begin(), model.end(), [&](const auto& m) { return m.first != key && under(m.first, key); });
                if (expect("removing", path, v.remove(b, path, folder), is == model.end() ? Outcome::Missing : is->second.folder != folder ? (folder ? Outcome::NotFolder : Outcome::IsFolder) : kids ? Outcome::NotEmpty : Outcome::Fine)) model.erase(key);
            } else if (what < 6) {
                const std::string to = place(), there = low(to);
                if (inUse(key) || (model.count(there) && inUse(there))) continue;
                const bool into = there != key && under(there, key);
                if (!expect("renaming", path + " to " + to, v.rename(b, path, to), is == model.end() ? Outcome::Missing : there != key && model.count(there) ? Outcome::Exists : into ? (is->second.folder ? Outcome::BadName : Outcome::NotFolder) : Outcome::Fine)) continue;
                std::map<std::string, Node> moved;
                for (auto m = model.begin(); m != model.end();) {
                    if (!under(m->first, key)) { ++m; continue; }
                    Node n  = m->second;
                    n.shown = to + n.shown.substr(key.size()), moved[there + m->first.substr(key.size())] = n, m = model.erase(m);
                }
                model.insert(moved.begin(), moved.end());
            } else if (what < 9 && open.size() < 4) {
                if (inUse(key) || (is != model.end() && is->second.folder)) continue;
                Open p;
                p.key = key;
                if (is != model.end()) expect("opening", path, v.find(b, path, p.o.entry), Outcome::Fine);
                else if (expect("a new file", path, v.make(b, path, false, now(), p.o.entry), Outcome::Fine)) model[key] = {path, "", false};
                open.push_back(p);
            } else if (what < 10 && open.empty()) {
                v.flush(b), v = Volume(full ? Volume::Manner::Full : Volume::Manner::Simple), expect("putting it in once more", "", v.mount(b), Outcome::Fine);
            } else if (!open.empty()) {
                const size_t n = pick(open.size());
                Open&        p = open[n];
                std::string& m = model[p.key].bytes;
                if (what < 14) {
                    std::string bytes(pick(8) == 0 ? pick(90000) : pick(4) == 0 ? 512 * pick(5) : pick(300), '\0');
                    for (char& c : bytes) c = static_cast<char>(dice());
                    size_t got = 0;
                    expect("writing", p.key, v.write(b, p.o, bytes, got), Outcome::Fine);
                    m.resize(std::max(m.size(), p.at + got)), std::copy_n(bytes.begin(), got, m.begin() + static_cast<std::ptrdiff_t>(p.at)), p.at += got;
                } else if (what < 16) {
                    std::string  r;
                    const size_t many = pick(6) == 0 ? pick(70000) : pick(1500);
                    expect("reading", p.key, v.read(b, p.o, many, r), Outcome::Fine);
                    if (r != m.substr(p.at, many)) why = " other bytes in " + p.key + ";";
                    p.at += r.size();
                } else if (what < 18) {
                    p.at = pick(m.size() + 1), expect("going to a place in", p.key, v.seek(b, p.o, static_cast<std::uint32_t>(p.at)), Outcome::Fine);
                } else if (what < 19) {
                    expect("shortening", p.key, v.cut(b, p.o), Outcome::Fine), m.resize(std::min(m.size(), p.at));
                } else {
                    expect("closing", p.key, v.sync(b, p.o, now()), Outcome::Fine);
                    if (what > 19) open.erase(open.begin() + static_cast<std::ptrdiff_t>(n));
                }
            }
        }
        for (Open& p : open) v.sync(b, p.o, now());
        v.flush(b);
        const Survey s(b);
        why += s.bad;
        if (!s.undone.empty() && (full || s.undone != std::string(" ") + Survey::kCount + ";")) why += s.undone;  // (SD.h does not count what is free)
        for (const auto& m : model) {
            const auto f = s.files.find(m.second.shown + (m.second.folder ? "/" : ""));
            if (f == s.files.end() || f->second != m.second.bytes) why += " " + m.second.shown + (f == s.files.end() ? " is missing;" : " has other bytes;");
        }
        if (s.files.size() != model.size()) why += say(" %zu things instead of %zu;", s.files.size(), model.size());
        if (!why.empty()) bad += say(" card %d:", seed) + why.substr(0, 300);
        ++cards, things += static_cast<int>(model.size());
    }
    result(bad.empty(), "Files on a memory card", bad.empty() ? say("%d cards, %d things done with them at random: somebody else finds all %d files and folders there, and nothing else", cards, done, things) : bad);
}

// The supply fails, or somebody pulls the card out, after any block that is written. Whatever was closed before stays as it was, and
// everything can be read. Lost clusters, and a file with more room than it needs, are left behind: so it is with a real one.
void testCardCut() {
    using ckt::Outcome;
    using ckt::Volume;
    struct Cut : ckt::Medium {  // it takes so many blocks yet
        ckt::Store& s;
        long long   left;
        Cut(ckt::Store& store, long long n) : s(store), left(n) {}
        std::uint32_t count() override { return s.count(); }
        bool          read(std::uint32_t k, std::uint32_t n, unsigned char* to) override { return left > 0 && s.read(k, n, to); }
        bool          write(std::uint32_t k, std::uint32_t n, const unsigned char* from) override {
            for (std::uint32_t q = 0; q < n; ++q)
                if (--left < 0 || !s.write(k + q, 1, from + 512 * static_cast<size_t>(q))) return false;
            return true;
        }
        bool zero(std::uint32_t k, std::uint32_t n) override { return --left >= 0 && s.zero(k, n); }
    };
    const auto  stamp = ckt::Stamp::of(2027, 1, 1);
    std::string bad;
    int         cuts = 0, unfinished = 0;
    for (int seed = 0; seed < 300 && bad.size() < 600; ++seed) {
        std::mt19937 dice(static_cast<unsigned>(seed));
        const auto   pick = [&](size_t n) { return static_cast<size_t>(dice() % n); };
        const bool   full = seed % 2 != 0;
        ckt::Store   store(seed % 3 ? 15523840 : 1984000);
        Volume::format(store, seed % 3 ? Volume::Type::Fat32 : Volume::Type::Fat16, true);
        Cut    b(store, 1 + static_cast<long long>(pick(400)));
        Volume v(full ? Volume::Manner::Full : Volume::Manner::Simple);
        if (v.mount(b) != Outcome::Fine) continue;
        std::map<std::string, std::string> closed;  // and nobody has touched them since
        for (int k = 0; k < 400 && b.left > 0; ++k) {
            const std::string folder = pick(3) ? "" : say("D%zu", pick(3)), path = (folder.empty() ? "" : folder + "/") + say("F%zu.TXT", pick(30));
            Volume::Opened    o;
            if (!folder.empty() && v.find(b, folder, o.entry) == Outcome::Missing) v.make(b, folder, true, stamp, o.entry);
            if (pick(5) == 0 && closed.count(path)) { closed.erase(path), v.remove(b, path, false); continue; }
            std::string       now = closed.count(path) ? closed[path] : std::string();
            const std::string more(1 + pick(pick(4) ? 200 : 40000), static_cast<char>('a' + pick(26)));
            const bool        there = closed.erase(path) > 0;
            if ((there ? v.find(b, path, o.entry) : v.make(b, path, false, stamp, o.entry)) != Outcome::Fine) continue;
            size_t got = 0;
            if (v.seek(b, o, static_cast<std::uint32_t>(now.size())) == Outcome::Fine && v.write(b, o, more, got) == Outcome::Fine && v.sync(b, o, stamp) == Outcome::Fine && b.left >= 0) closed[path] = now + more;
        }
        if (b.left > 0) continue;
        ++cuts;
        const Survey s(store);
        unfinished += s.undone.empty() ? 0 : 1;
        std::string why = s.bad;
        for (const auto& c : closed) {
            const auto f = s.files.find(c.first);
            if (f == s.files.end() || f->second != c.second) why += " " + c.first + (f == s.files.end() ? " is missing;" : say(" has other bytes: %zu instead of %zu;", f->second.size(), c.second.size()));
        }
        if (!why.empty()) bad += say(" cut %d:", seed) + why.substr(0, 200);
    }
    result(bad.empty(), "A card that is pulled out while it is written", bad.empty() ? say("%d times after some block: all files that were closed are complete; %d times something is left behind that belongs to nothing", cuts, unfinished) : bad);
}

// ---- Programs -------------------------------------------------------------------------------------------------------------------------------
// A board with a module for a card, where the tutorials have it.
std::string cardPins(Is board, const std::string& other = "") {  // other: what is not as they have it, "MISO=" for a wire that is missing
    const std::string usual = board == Is::Esp32 ? "GND=GND VCC=V5 MISO=D19 MOSI=D23 SCK=D18 CS=D5" : board == Is::Pico ? "GND=GND VCC=V5 MISO=GP16 MOSI=GP19 SCK=GP18 CS=GP17" : board == Is::Nano ? "GND=GND VCC=V5 MISO=D12 MOSI=D11~ SCK=D13 CS=D10~" : "GND=GND VCC=V5 MISO=12 MOSI=~11 SCK=13 CS=~10";
    std::string       all;
    for (const std::string& from : {other, usual}) {
        std::istringstream in(from);
        for (std::string one; in >> one;) {
            const std::string pin = one.substr(0, one.find('=') + 1);
            if (&from == &usual || one.back() != '=') all += (" " + other).find(" " + pin) != std::string::npos && from != other ? "" : one + " ";
        }
    }
    return all;
}
ckt::CardLook cardOf(const Live& l) {
    ckt::CardLook look;
    ckt::lookAtCard(l.device(placeOf(l.sheet(), "U1")), look);
    return look;
}
struct Carded : Handled {
    Carded(Is is, const std::string& program, Draft::Values values = {}, const std::string& other = "", bool edges = false) : Handled(is, program) {
        partOf(r.d.sheet, "PC1").put("buses", edges ? 1.0 : 0.0);
        with(Is::SdCard, "U1", cardPins(is, other), values);
        ckt::Files& f = partOf(r.d.sheet, "U1").files;
        f.put("data/long name of a file.csv", "1,2,3\n4,5,6\n"), f.put("datalog.txt", "10,20,30\n11,21,31\n"), f.put("hello.txt", "Hello from the card\nsecond line\n");
    }
    // Is that on the card, besides what was there from the beginning? Somebody else reads it.
    void holds(const char* what, std::map<std::string, std::string> files, bool counts = true) {
        files.insert({{"data/", ""}, {"data/long name of a file.csv", "1,2,3\n4,5,6\n"}, {"datalog.txt", "10,20,30\n11,21,31\n"}, {"hello.txt", "Hello from the card\nsecond line\n"}});
        const Survey card(*cardOf(l).store);
        std::string  why = card.bad;
        if (!card.undone.empty() && (counts || card.undone != std::string(" ") + Survey::kCount + ";")) why += card.undone;
        for (const auto& f : files) {
            const auto is = card.files.find(f.first);
            if (is == card.files.end() || is->second != f.second) why += " " + f.first + (is == card.files.end() ? " is missing;" : " has other bytes: " + is->second.substr(0, 60) + ";");
        }
        for (const auto& f : card.files)
            if (!files.count(f.first)) why += " " + f.first + " should not be there;";
        if (!why.empty()) bad += std::string(" ") + what + ", its card:" + why;
    }
};

// What the sketch for the Uno prints was printed by the real library SD.h 1.3.0, as the Arduino IDE translates it.
const char* const kCardUno = R"cpp(#include <SPI.h>
#include <SD.h>
void show(long v) { Serial.print(v); Serial.print(' '); }
void list(File dir, int depth) {
  while (true) {
    File entry = dir.openNextFile();
    if (!entry) break;
    for (int i = 0; i < depth; i++) Serial.print("  ");
    Serial.print(entry.name());
    if (entry.isDirectory()) { Serial.println("/"); list(entry, depth + 1); }
    else { Serial.print(" "); Serial.println(entry.size(), DEC); }
    entry.close();
  }
}
void work();
void tree();
void setup() {
  Serial.begin(115200);
  work();
  tree();
}
void work() {
  Serial.println(SD.begin(10) ? "card" : "no card");
  show(SD.mkdir("data/2027/jan")), show(SD.exists("DATA/2027")), show(SD.exists("data/2028")), show(SD.mkdir("/data"));
  Serial.println();
  const char* path = "data/2027/jan/first.txt";
  File f = SD.open(path, FILE_WRITE);
  show((bool)f), show(f.isDirectory()), show(f.size()), show(f.position()), show(f.available());
  Serial.println(f.name());
  show(f.print("Hello ")), show(f.println(42)), show(f.print(3.14159, 3)), show(f.write('!')), show(f.write("\nabc\n", 5)), show(f.print(F("flash"))), show(f.size());
  f.flush();
  f.close();
  Serial.println((bool)f);
  f = SD.open(path, FILE_WRITE);
  show(f.position()), show(f.println("more")), show(f.seek(2)), show(f.write('L')), show(f.position()), show(f.size()), show(f.read());
  f.close();
  Serial.println();
  f = SD.open(path);
  show(f.available()), show(f.peek()), show(f.read()), show(f.read()), show(f.position()), show(f.seek(6)), show(f.parseInt()), show(f.parseFloat() * 1000), show(f.seek(1000)), show(f.position());
  String s = f.readStringUntil('\n');
  Serial.print("[" + s + "] ");
  char b[24];
  int n = f.read(b, 3);
  show(n), Serial.write(b, n), show(f.readBytesUntil('m', b, 20)), show(f.read((uint8_t*)b, 20)), show(f.read((uint8_t*)b, 20)), show(f.read()), show(f.available()), show(f.write('x'));
  f.close();
  Serial.println();
  f = SD.open("test.bin", O_RDWR | O_CREAT | O_TRUNC);
  byte all[60];
  for (int i = 0; i < 60; i++) all[i] = i * 7;
  for (int i = 0; i < 20; i++) f.write(all, 60);
  show(f.seek(1023)), show(f.read()), show(f.read()), show(f.read()), show(f.seek(0)), show(f.read());
  f.close();
  Serial.println();
  f = SD.open("test.bin", O_RDWR | O_TRUNC);
  show(f.size()), show(f.write(all, 30));
  f.close();
  f = SD.open("test.bin", O_READ);
  show(f.size());
  f.close();
  show((bool)SD.open("temperature.txt", FILE_WRITE)), show((bool)SD.open("none.txt")), show((bool)SD.open("none/a.txt", FILE_WRITE)), show((bool)SD.open("test.bin", O_RDWR | O_CREAT | O_EXCL));
  Serial.println();
}
void tree() {
  File root = SD.open("/");
  show((bool)root), show(root.isDirectory());
  Serial.println(root.name());
  list(root, 1);
  root.rewindDirectory();
  File one = root.openNextFile();
  Serial.println(one.name());
  one.close(), root.close();
  const char* path = "data/2027/jan/first.txt";
  show(SD.remove(path)), show(SD.remove("nothing.txt")), show(SD.rmdir("data/2027")), show(SD.rmdir("data/2027/jan")), show(SD.exists(path)), show(SD.exists("data/2027/jan")), show(SD.remove("test.bin")), show(SD.exists("test.bin"));
  Serial.println("done");
}
void loop() {}
)cpp";
const char* const kCardUnoSays = R"(card
1 1 0 1 
1 0 0 0 0 first.txt
6 4 5 1 5 5 26 0
26 6 1 1 33 33 -1 
33 72 72 101 2 1 42 3142 0 15 [!] 3 abc6 6 0 -1 0 0 
1 21 28 35 1 0 
0 30 30 0 0 0 0 
1 1 /
  DATA/
    LONGNA~1.CSV 12
    2027/
      JAN/
        FIRST.TXT 33
  DATALOG.TXT 18
  HELLO.TXT 32
  TEST.BIN 30
DATA
1 0 0 1 0 0 1 0 done
)";
// What lies under that library: the card, its file system, its files. (What it prints is what the real library prints on an ATmega328P.)
const char* const kCardUnder = R"cpp(#include <SD.h>
Sd2Card card;
SdVolume volume;
SdFile root, folder, f, g;
void say(const char* what, long n) { Serial.print(what); Serial.print(' '); Serial.println(n); }
void setup() {
  Serial.begin(115200);
  say("init", card.init(SPI_HALF_SPEED, 10)), say("volume", volume.init(card)), say("root", root.openRoot(volume)), say("again", root.openRoot(volume));
  say("make", folder.makeDir(root, "BOX")), say("open", f.open(folder, "A.TXT", O_CREAT | O_WRITE));
  f.print("twelve bytes"), say("size", f.fileSize()), say("close", f.close());
  say("open", f.open(folder, "B.TXT", O_CREAT | O_RDWR));
  f.print("to be cut short"), say("cut", f.truncate(5)), say("size", f.fileSize()), say("at", f.curPosition());
  say("seek", f.seekSet(1)), say("read", f.read()), say("too far", f.seekSet(6)), say("close", f.close());
  say("no file", g.open(folder, "C.TXT", O_READ)), say("open", g.open(folder, "A.TXT", O_READ));
  char b[20];
  int n = g.read(b, 19);
  b[n] = 0;
  Serial.println(b);
  say("is dir", g.isDir()), say("is file", g.isFile()), say("root?", root.isRoot()), g.close();
  root.ls(LS_R | LS_SIZE);
  say("remove", SdFile::remove(folder, "A.TXT")), say("remove none", SdFile::remove(folder, "A.TXT")), say("not empty", folder.rmDir());
  say("open", f.open(folder, "B.TXT", O_WRITE)), say("remove", f.remove()), say("is open", f.isOpen()), say("empty", folder.rmDir());
  root.rewind();
  root.ls(LS_R | LS_SIZE);
  Serial.println("ready");
}
void loop() {}
)cpp";
const char* const kCardUnderSays = R"(init 1
volume 1
root 1
again 0
make 1
open 1
size 12
close 1
open 1
cut 1
size 5
at 5
seek 1
read 111
too far 0
close 1
no file 0
open 1
twelve bytes
is dir 0
is file 1
root? 1
DATA/)" "         " R"(
  LONGNA~1.CSV   12
DATALOG.TXT    18
HELLO.TXT      32
BOX/)" "          " R"(
  A.TXT          12
  B.TXT          5
remove 1
remove none 0
not empty 0
open 1
remove 1
is open 0
empty 1
DATA/)" "         " R"(
  LONGNA~1.CSV   12
DATALOG.TXT    18
HELLO.TXT      32
ready
)";
const char* const kCardEsp = R"cpp(#include <SD.h>
#include <SPI.h>
void show(long v) { Serial.print(v); Serial.print(' '); }
void tree(File folder, int depth) {
  for (File f = folder.openNextFile(); f; f = folder.openNextFile()) {
    for (int k = 0; k < depth; k++) Serial.print("  ");
    Serial.printf("%s %s", f.name(), f.path());
    if (!f.isDirectory()) Serial.printf(" %u", (unsigned)f.size());
    Serial.println();
    if (f.isDirectory()) tree(f, depth + 1);
  }
}
void setup() {
  Serial.begin(115200);
  SPI.begin(18, 19, 23, 5);
  Serial.println(SD.begin(5, SPI, 20000000) ? "card" : "no card");
  show(SD.cardType() == CARD_SDHC), show(SD.cardSize() >> 20), show(SD.totalBytes() >> 20), show(SD.numSectors()), show(SD.sectorSize());
  Serial.println();
  show(SD.mkdir("/a/b")), show(SD.mkdir("/a")), show(SD.mkdir("/a/b")), show(SD.exists("/a/b")), show(SD.exists("/A/c")), show(SD.rmdir("/a")), show((bool)SD.open("/none.txt")), show((bool)SD.open("/no/where.txt", FILE_WRITE));
  Serial.println();
  const char* path = "/a/b/A file with a long name.txt";
  File f = SD.open(path, FILE_WRITE);
  show((bool)f), show(f.printf("%d,%.2f\n", 12, 3.14159)), show(f.println("second")), show(f.print(2.5)), show(f.position()), show(f.write((const uint8_t*)"xyz", 3));
  f.close();
  f = SD.open(path, FILE_APPEND);
  show(f.print("!")), f.close();
  Serial.println();
  f = SD.open(path);
  show(f.available()), show(f.size()), show(f.peek()), show(f.read()), show(f.position());
  Serial.print("[" + f.readStringUntil('\n') + "][" + f.readStringUntil('\n') + "][" + f.readString() + "] ");
  show(f.available()), show(f.read()), show(f.seek(3)), show(f.parseInt()), show(f.seek(-4, SeekEnd)), show(f.read()), show(f.seek(1, SeekCur)), show(f.read()), show(f.write('x'));
  f.close();
  Serial.println();
  f = SD.open(path, "r+");
  show(f.seek(3)), show(f.print("##")), show(f.size());
  f.close();
  show(SD.rename(path, "/a/new.txt")), show(SD.exists(path)), show(SD.rename("/a/none", "/a/x")), show(SD.rename("/a/new.txt", "/hello.txt")), show(SD.remove("/a")), show(SD.remove("/a/none"));
  Serial.println();
  File root = SD.open("/");
  show(root.isDirectory()), show(root.size());
  Serial.printf("%s %s\n", root.name(), root.path());
  tree(root, 1);
  f = SD.open("/a/new.txt");
  while (f.available()) Serial.write(f.read());
  f.close();
  Serial.println();
  uint8_t block[512];
  show(SD.readRAW(block, 0)), show(block[510]), show(block[511]), show(SD.rmdir("/a/b")), show(SD.remove("/a/new.txt")), show(SD.rmdir("/a")), show(SD.exists("/a"));
  SD.end();
  show(SD.cardType()), show((bool)SD.open("/hello.txt")), show(SD.begin(5)), show(SD.open("/hello.txt").size());
  f = SD.open("/last.txt", FILE_WRITE);
  show(f.print("here")), f.close();
}
void loop() {}
)cpp";
const char* const kCardEspSays = R"(card
1 7580 7572 15523840 512 
0 1 1 1 0 0 0 0 
1 8 8 4 20 3 1 
24 24 49 49 1 [2,3.14][second][2.50xyz!] 0 -1 1 3 1 120 1 122 0 
1 2 24 1 0 0 0 0 0 
1 0 / /
  data /data
    long name of a file.csv /data/long name of a file.csv 12
  datalog.txt /datalog.txt 18
  hello.txt /hello.txt 32
  a /a
    b /a/b
    new.txt /a/new.txt 24
12,##14
second
2.50xyz!
1 85 170 1 1 1 0 0 0 1 32 4)";
const char* const kCardPico = R"cpp(#include <SPI.h>
#include <SD.h>
File f;
void setup() {
  Serial.begin(115200);
  SPI.setRX(16), SPI.setTX(19), SPI.setSCK(18);
  Serial.println(SD.begin(17) ? "card" : "no card");
  f = SD.open("one.txt", FILE_WRITE);
  f.println("testing 1, 2, 3."), f.close();
  f = SD.open("one.txt", FILE_WRITE);
  f.printf("more: %d\n", 42), f.close();
  f = SD.open("one.txt");
  while (f.available()) Serial.write(f.read());
  f.close();
  Serial.print(SD.exists("one.txt")), Serial.print(SD.mkdir("one/two/three")), Serial.println(SD.exists("one/two"));
  File root = SD.open("/");
  while (File e = root.openNextFile()) {
    Serial.print(e.name());
    if (e.isDirectory()) Serial.println("/");
    else Serial.print("  "), Serial.println(e.size());
    e.close();
  }
  Serial.print(SD.remove("one.txt")), Serial.print(' '), Serial.print(SD.fatType()), Serial.print(' '), Serial.println((double)SD.size64() / 1e9);
}
void loop() {}
)cpp";
const char* const kCardPicoSays = R"(card
testing 1, 2, 3.
more: 42
111
data/
datalog.txt  18
hello.txt  32
one.txt  27
one/
1 32 7.94)";
const char* const kCardMicro = R"py(import machine, sdcard, os, json, time
spi = machine.SPI(0, sck=machine.Pin(18), mosi=machine.Pin(19), miso=machine.Pin(16))
sd = sdcard.SDCard(spi, machine.Pin(17))
os.mount(os.VfsFat(sd), "/sd")
print(sd.sectors, sorted(os.listdir("/sd")), os.listdir("/sd/data"), os.statvfs("/sd")[:5])
with open("/sd/hello.txt") as f:
    print(f.readline(), f.read(6), f.readlines())
with open("/sd/log.txt", "w") as f:
    for k in range(3): f.write("line %d\n" % k)
with open("/sd/log.txt", "a") as f:
    print("more", 2.5, file=f)
with open("/sd/log.txt", "r+b") as f:
    f.seek(-4, 2)
    print(f.read(), f.tell(), f.seek(5), f.write(b"#"), f.tell())
    b = bytearray(6)
    print(f.seek(0), f.readinto(b), b, f.read(3))
print([line.strip() for line in open("/sd/log.txt")], os.stat("/sd/log.txt")[6])
os.mkdir("/sd/My Folder")
os.rename("/sd/log.txt", "/sd/My Folder/a longer name.json")
os.chdir("/sd/My Folder")
print(os.getcwd(), os.listdir(), [e[:2] for e in os.ilistdir("/sd")])
with open("set.json", "w") as f: json.dump({"list": [1, 2.5, None]}, f)
with open("/sd/My Folder/set.json") as f: print(json.load(f)["list"])
for what in (lambda: open("/sd/nothing.txt"), lambda: open("/sd/no/where.txt", "w"), lambda: open("/sd/data", "w"), lambda: os.mkdir("/sd/data"), lambda: os.rmdir("/sd/My Folder"),
             lambda: os.remove("/sd/none"), lambda: os.mount(sd, "/sd"), lambda: os.chdir("/sd/none"), lambda: open("/sd/hello.txt").write("x")):
    try: print("no mistake", what())
    except OSError as e: print(e.args[0], end=" ")
print()
os.chdir("/")
os.remove("/sd/My Folder/set.json")
os.umount("/sd")
print(os.listdir("/"))
os.mount(sd, "/other")
print(open("/other/My Folder/a longer name.json").read(6), os.listdir("/"))
)py";
const char* const kCardMicroSays = R"(15523840 ['data', 'datalog.txt', 'hello.txt'] ['long name of a file.csv'] (32768, 32768, 242304, 242299, 242299)
Hello from the card
 second [' line\n']
b'2.5\n' 30 5 1 6
0 6 bytearray(b'line #') b'\nli'
['line #', 'line 1', 'line 2', 'more 2.5'] 30
/sd/My Folder ['a longer name.json'] [('data', 16384), ('datalog.txt', 32768), ('hello.txt', 32768), ('My Folder', 16384)]
[1, 2.5, None]
2 2 13 17 13 2 1 2 13 
['main.py']
line # ['main.py', 'other'])";
const char* const kCardSlot = R"py(import machine, os
sd = machine.SDCard(slot=2, freq=20000000)
print(sd.info(), sd.ioctl(4, 0), sd.ioctl(5, 0))
b = bytearray(1024)
sd.readblocks(0, b)
print(bytes(b[510:512]), b[450], int.from_bytes(b[454:458], "little"))
os.mount(sd, "/sd")
with open("/sd/big.bin", "wb") as f:
    for k in range(20): f.write(bytes([k]) * 1000)
n = 0
with open("/sd/big.bin", "rb") as f:
    while True:
        part = f.read(4096)
        if not part: break
        n += sum(part)
print(n, os.stat("/sd/big.bin")[6])
with open("/sd/words.txt", "w") as f: print(f.write("\u00e4\u00f6\u00fc\u20ac and more\n"))
with open("/sd/words.txt") as f: print(f.read(3) == "\u00e4\u00f6\u00fc", f.read(2) == "\u20ac ", f.read(), end="")
os.umount("/sd")
sd.deinit()
)py";
const char* const kCardSlotSays = R"((7948206080, 512) 15523840 512
b'U\xaa' 11 8192
190000 20000
19
True True and more)";
void testCardPrograms() {
    std::string bad, big;
    for (int k = 0; k < 20; ++k) big += std::string(1000, static_cast<char>(k));
    struct Try { const char* name; Is board; const char* text; const char* says; std::vector<double> boards; std::map<std::string, std::string> files; };
    const Try kAll[] = {
        {"SD.h on an Uno", Is::Uno, kCardUno, kCardUnoSays, {0, 1}, {{"DATA/2027/", ""}}},  // (see below)
        {"Sd2Card, SdVolume and SdFile on an Uno", Is::Uno, kCardUnder, kCardUnderSays, {0}, {}},
        {"SD.h on an ESP32", Is::Esp32, kCardEsp, kCardEspSays, {0, 1}, {{"last.txt", "here"}}},
        {"SD.h on a Pico", Is::Pico, kCardPico, kCardPicoSays, {1, 0}, {{"one/", ""}, {"one/two/", ""}, {"one/two/three/", ""}}},
        {"sdcard.py", Is::Pico, kCardMicro, kCardMicroSays, {1, 0}, {{"My Folder/", ""}, {"My Folder/a longer name.json", "line #\nline 1\nline 2\nmore 2.5\n"}}},
        {"machine.SDCard", Is::Esp32, kCardSlot, kCardSlotSays, {1, 0}, {{"big.bin", big}, {"words.txt", "\xc3\xa4\xc3\xb6\xc3\xbc\xe2\x82\xac and more\n"}}},
    };
    int runs = 0;
    for (const Try& t : kAll)
        for (double board : t.boards) {
            Carded h(t.board, t.text, {{"board", board}});
            h.begin();
            for (int k = 0; k < 25 && !differs(h.said(), t.says).empty(); ++k) h.go(0.1);
            h.go(0.02), h.says(t.name, t.says);
            auto files = t.files;
            if (t.text == kCardUno) files = {{"data/2027/", ""}};
            h.holds(t.name, files, t.board != Is::Uno);
            bad += h.bad, ++runs;
        }
    result(bad.empty(), "Programs with files on a card", bad.empty() ? say("%d programs, in C++ and in MicroPython, print what they should, and somebody else finds their files on the card", runs) : bad);
}

// The short way over the bus against every edge of its clock: the same is printed at the same times, and the same is on the card.
void testCardEdges(int which) {
    static const struct { const char* name; Is board; double module; const char* text; } kAll[3] = {{"Uno", Is::Uno, 0.0, R"cpp(#include <SD.h>
void setup() {
  Serial.begin(115200);
  Serial.println(SD.begin(10));
  File f = SD.open("log.txt", FILE_WRITE);
  f.println(millis()), f.close();
  f = SD.open("log.txt");
  while (f.available()) Serial.write(f.read());
  Serial.println(micros() / 100);
}
void loop() {}
)cpp"}, {"ESP32", Is::Esp32, 1.0, R"cpp(#include <SD.h>
void setup() {
  Serial.begin(115200);
  Serial.println(SD.begin(5));
  File f = SD.open("/log.txt", FILE_WRITE);
  f.println(millis()), f.close();
  f = SD.open("/log.txt");
  while (f.available()) Serial.write(f.read());
  Serial.println(micros() / 100);
}
void loop() {}
)cpp"}, {"Pico", Is::Pico, 2.0, R"py(from machine import Pin, SPI
import sdcard, os, time
sd = sdcard.SDCard(SPI(0, sck=Pin(18), mosi=Pin(19), miso=Pin(16)), Pin(17))
os.mount(sd, "/sd")
with open("/sd/log.txt", "w") as f: print(time.ticks_ms(), file=f)
print(1)
print(open("/sd/log.txt").read(), end="")
print(time.ticks_us() // 100)
)py"}};
    const auto&         t = kAll[which];
    std::string         bad;
    std::vector<double> said[2];
    long long           blocks[2] = {}, steps[2] = {};
    for (int edges = 0; edges < 2; ++edges) {
        Carded h(t.board, t.text, {{"board", t.module}}, t.module == 2.0 ? "VCC=3V3" : "", edges != 0);
        h.begin();
        for (int k = 0; k < 40 && said[edges].size() < 3; ++k) h.go(0.01), said[edges] = numbersIn(h.said());
        h.go(0.005);
        if (said[edges].size() == 3) h.holds(t.name, {{which ? "log.txt" : "LOG.TXT", say("%.0f", said[edges][1]) + (which == 2 ? "\n" : "\r\n")}}, which != 0);
        bad += h.bad, blocks[edges] = cardOf(h.l).blocksRead * 1000 + cardOf(h.l).blocksWritten, steps[edges] = static_cast<long long>(h.l.engine()->steps());
    }
    if (said[0].size() != 3 || said[1].size() != 3 || said[0][0] != 1.0) bad += " it does not print three numbers;";
    else if (std::fabs(said[0][1] - said[1][1]) > 1.0 || std::fabs(said[0][2] - said[1][2]) > 3.0 + 0.002 * said[1][2]) bad += say(" it prints %.0f %.0f instead of %.0f %.0f;", said[0][1], said[0][2], said[1][1], said[1][2]);
    if (blocks[0] != blocks[1] || blocks[0] < 1000) bad += say(" %lld blocks instead of %lld;", blocks[0], blocks[1]);
    if (steps[1] < 20 * steps[0]) bad += say(" %lld steps, and %lld edge by edge;", steps[0], steps[1]);
    result(bad.empty(), say("A card with the %s: the short way and every edge", t.name).c_str(), bad.empty() ? say("the same after %.1f ms; %lld steps instead of %lld", said[1][2] / 10.0, steps[0], steps[1]) : bad);
}

// The SPI of an Uno in machine code, with somebody who answers: reference/chip/answers.cpp, translated by the Arduino IDE's compiler.
const char* const kAnswersCode = R"_(:100000000C9434000C9434000C9434000C943400A0
:100010000C9434000C9434000C9434000C94340090
:100020000C9434000C9434000C9434000C94340080
:100030000C9434000C9434000C9434000C94340070
:100040000C9434000C9434000C9434000C94340060
:100050000C9434000C9434000C9434000C94340050
:100060000C9434000C94340011241FBECFEFD8E060
:10007000DEBFCDBF23E0A0E0B1E001C01D92A03003
:10008000B207E1F70E942701FFCF9091C00095FFD2
:10009000FCCF8093C6000895CF92DF92EF92FF923B
:1000A0000F931F93CF93DF936C0105E010E0C0E145
:1000B000D7E28AE0E82EF12CCC16DD0618F4C13028
:1000C000D10559F4C601BE010E942602CB01B70139
:1000D0000E942602805D0E944500CE01B7010E9469
:1000E0002602EB010150110939F780E2DF91CF912F
:1000F0001F910F91FF90EF90DF90CF900C944500EF
:100100008EBD0DB407FEFDCF8EB50895CF92DF9260
:10011000EF92FF921F93CF93DF93C82F6A017B0169
:10012000122F8FEF0E9480008F3FD9F78C2F8064B1
:100130000E948000C8E1D0E0D701C6010C2E04C0A7
:10014000B695A795979587950A94D2F70E94800057
:100150002897C83F8FEFD80779F7812F0E9480003A
:10016000CAE08FEF0E948000C15011F08F3FC9F3A9
:10017000DF91CF911F91FF90EF90DF90CF90089586
:100180001F93CF93DF93182F90E080E0115050F031
:10019000EC01CC0FDD1F8FEF0E9480008C0F9D2F94
:1001A000911DF4CFDF91CF911F910895E0E0F1E030
:1001B00090E080E09C01220F331F820F931F21915A
:1001C000820F911D23E0E030F207A1F70895CF934D
:1001D000DF93AB01BC012FEF81E10E94860081110A
:1001E00016C08FEF0E9480008E3FD9F7C0E0D1E0AB
:1001F0008FEF0E948000899383E0C030D807C1F759
:1002000082E00E94C00081E0DF91CF91089580E0FC
:10021000FBCFCF93DF93C82F2A9881E00E94800004
:1002200020E1C29FC001112480680E948000C82F75
:10023000D0E0DC2FCC27CC27D37080E00E94800058
:100240002A9A9E01282BC901DF91CF91089580E160
:1002500090E09093C5008093C40082E08093C0003A
:1002600086E08093C20098E09093C10085B98EE249
:1002700084B983E58CBD84E620EA3FE0F90131973B
:10028000F1F78150D9F7CAE08FEF0E948000C1508A
:10029000D9F7299825E940E050E0BA0180E00E94B2
:1002A000860090E00E944C0027E84AEA51E060E0B6
:1002B00070E088E00E94860090E00E944C0084E09C
:1002C0000E94C0000E944C00D0E0C0E02FEF40E050
:1002D00050E0BA0187E30E9486008E010F5F1F4F36
:1002E0002FEF40E050E060E070E489E20E94860079
:1002F000882331F0E8010031174241F7CFE0D7E21F
:10030000219781E090E0CE30D74210F090E080E07D
:100310000E944C002FEF40E050E0BA018AE30E94B7
:10032000860090E00E944C0084E00E94C0000E9481
:100330004C0080E58CBD81E08DBD60E070E0CB01BC
:100340000E94E70090E00E944C008091FE0290E045
:100350000E944C008091FF0290E00E944C000E949D
:10036000D6000E944C00C0E0D1E0FE0190E080E0A9
:100370009C013695279536952795219307968115EB
:100380002EE09207A9F72FEF45E050E060E070E023
:1003900088E10E948600811118C08EEF0E948000C3
:1003A00000E011E0F80181918F010E948000F3E0EC
:1003B00000301F07B9F782E00E94C0008FEF0E9453
:1003C00080008F7191E0853009F090E0892F90E0F6
:1003D0000E944C000E94D6000E944C0080E093E0F6
:1003E00019928C179D07E1F765E070E080E090E0DE
:1003F0000E94E70090E00E944C000E94D6000E94FC
:100400004C0080912C0290E00E944C00299A8FEFC2
:100410000E9480008AE00E94450081E58CBD1DBCE1
:10042000CCE000E710E380E00E9409010E944C004C
:1004300085E00E9409010E944C00C8010197F1F774
:10044000C15089F78AE00E944500FFCFAA1BBB1B61
:1004500051E107C0AA1FBB1FA617B70710F0A61BC4
:10046000B70B881F991F5A95A9F780959095BC01E5
:04047000CD0108951D
:00000001FF
)_";
void testCardMachineCode() {
    std::string         bad;
    std::vector<double> said[2];
    for (int edges = 0; edges < 2; ++edges) {
        Carded h(Is::Uno, kAnswersCode, {{"board", 1.0}}, "CS=~9", edges != 0);
        partOf(h.r.d.sheet, "PC1").put("chip", 1.0);
        h.with(Is::Adc, "U2", "VDD=V5 VREF=V5 AGND=GND DGND=GND CLK=13 DOUT=12 DIN=~11 CS=~10 CH0=WAVE CH5=HALF");
        h.with(Is::Sine, "V1", "+=WAVE -=GND", {{"volts", 2.0}, {"offset", 2.5}, {"hertz", 40.0}}).with(Is::Resistor, "R1", "1=V5 2=HALF", {{"ohms", 1000.0}}).with(Is::Resistor, "R2", "1=HALF 2=GND", {{"ohms", 3000.0}});
        h.begin(), h.go(0.25), said[edges] = numbersIn(h.said());
        const std::shared_ptr<ckt::Store> store = cardOf(h.l).store;
        unsigned char                     first[512], fifth[512];
        store->read(0, 1, first), store->read(5, 1, fifth);
        unsigned sum[2] = {};
        for (unsigned k = 0; k < 512; ++k) sum[0] = (sum[0] * 3 + first[k]) & 0xffff, sum[1] = (sum[1] * 3 + (k * 7 >> 2 & 255)) & 0xffff;
        for (unsigned k = 0; k < 512; ++k)
            if (fifth[k] != (k * 7 >> 2 & 255)) { bad += " block 5 is not what it has written;"; break; }
        const std::vector<double> want = {1, 1, 172, 1, 0, 2812, 1, 85, 170, static_cast<double>(sum[0]), 1, static_cast<double>(sum[1]), 1, static_cast<double>(sum[1]), 13};  // (the card's answers, block 0, what it writes and reads back)
        if (said[edges].size() != want.size() + 24 || !std::equal(want.begin(), want.end(), said[edges].begin())) { bad += " it prints " + h.said() + ";"; continue; }
        double low = 1023.0, high = 0.0;
        for (size_t k = want.size(); k < said[edges].size(); k += 2) {
            low = std::min(low, said[edges][k]), high = std::max(high, said[edges][k]);
            if (std::fabs(said[edges][k + 1] - 767.25) > 1.0) bad += say(" three quarters of its supply are %.0f;", said[edges][k + 1]);
        }
        if (!(low < 150.0 && low >= 102.0 && high > 870.0 && high <= 922.0)) bad += say(" the wave goes from %.0f to %.0f;", low, high);
        bad += h.bad;
    }
    for (size_t k = 0; bad.empty() && k < said[0].size(); ++k)
        if (std::fabs(said[0][k] - said[1][k]) > (k < 15 ? 0.0 : 1.0)) bad += say(" number %zu is %.0f, and %.0f edge by edge;", k, said[0][k], said[1][k]);
    result(bad.empty(), "Machine code that gets answers over SPI", bad.empty() ? "a card's blocks and an A/D converter's readings, the same as edge by edge" : bad);
}

// Wires that are missing or swapped, and chips that disturb each other: what a program reads then is no more than what its wires bring. The short
// way has to see that by itself, and prints the same as edge by edge.
const char* const kRawSketch = R"cpp(#include <SPI.h>
void show(int v) { Serial.print(v); Serial.print(' '); }
void ask(byte command, unsigned long argument, byte sum, int more) {
  SPI.transfer(0x40 | command);
  for (int k = 24; k >= 0; k -= 8) SPI.transfer((byte)(argument >> k));
  SPI.transfer(sum);
  for (int k = 0; k < 4 + more; k++) show(SPI.transfer(0xff));
}
void measure() {
  for (int c = 0; c < 3; c++) {
    digitalWrite(ADC, LOW);
    SPI.transfer(1);
    int v = SPI.transfer(0x80 | c << 4) & 3;
    show(v << 8 | SPI.transfer(0));
    digitalWrite(ADC, HIGH);
  }
}
void setup() {
  Serial.begin(115200);
  pinMode(CARD, OUTPUT), pinMode(ADC, OUTPUT);
  digitalWrite(CARD, HIGH), digitalWrite(ADC, HIGH);
  SPI.begin();
  delay(3);
  SPI.beginTransaction(SPISettings(400000, MSBFIRST, SPI_MODE0));
  measure();
  for (int k = 0; k < 10; k++) SPI.transfer(0xff);
  for (int k = 0; k < 2; k++) {
    digitalWrite(CARD, LOW);
    ask(0, 0, 0x95, 0), ask(8, 0x1aa, 0x87, 4), ask(58, 0, 0xff, 4);
    digitalWrite(CARD, HIGH);
    show(SPI.transfer(0xff));
    measure();
  }
  Serial.println("end");
}
void loop() {}
)cpp";
const char* const kRawMicro = R"py(from machine import Pin, SPI
import time
card, adc = Pin(17, Pin.OUT, value=1), Pin(20, Pin.OUT, value=1)
spi = SPI(0, 400000, sck=Pin(18), mosi=Pin(19), miso=Pin(16))
def ask(command, more):
    spi.write(bytes(command))
    print(*spi.read(4 + more, 0xff), end=" ")
def measure():
    for c in range(3):
        b = bytearray((1, 0x80 | c << 4, 0))
        adc(0)
        spi.write_readinto(b, b)
        adc(1)
        print((b[1] & 3) << 8 | b[2], end=" ")
time.sleep_ms(3)
measure()
spi.write(b"\xff" * 10)
for k in range(2):
    card(0)
    ask((0x40, 0, 0, 0, 0, 0x95), 0)
    ask((0x48, 0, 0, 1, 0xaa, 0x87), 4)
    ask((0x7a, 0, 0, 0, 0, 0xff), 4)
    card(1)
    print(*spi.read(1, 0xff), end=" ")
    measure()
print("end")
)py";
void testCardWires(int which) {
    const Is board = which == 0 ? Is::Uno : which == 1 ? Is::Esp32 : Is::Pico;
    const std::string back = which == 0 ? "12" : which == 1 ? "D19" : "GP16", out = which == 0 ? "~11" : which == 1 ? "D23" : "GP19", clock = which == 0 ? "13" : which == 1 ? "D18" : "GP18";
    const std::string adc  = which == 0 ? "~9" : which == 1 ? "D4" : "GP20";
    std::string       text = which == 2 ? kRawMicro : kRawSketch;
    for (const auto& p : {std::pair<const char*, const char*>{"CARD", which ? "5" : "10"}, {"ADC", which ? "4" : "9"}})
        for (size_t at; which != 2 && (at = text.find(p.first)) != std::string::npos;) text.replace(at, std::strlen(p.first), p.second);
    // What is not as it should be at the card, at the converter, and the values of the card's part; the numbers of the converter at a wire that is right.
    struct Case { const char* name; std::string card, adc; Draft::Values values; bool card1, adc1; const char* more; };
    const Case kCases[] = {
        {"all is right", "", "", {{"board", 1.0}}, true, true, ""},
        {"MISO of both is open", "MISO=", "DOUT=", {{"board", 1.0}}, false, false, ""},
        {"MISO of the card is open", "MISO=", "", {{"board", 1.0}}, false, true, ""},
        {"DOUT is open", "", "DOUT=", {{"board", 1.0}}, true, false, ""},
        {"MISO and MOSI are swapped", "MISO=" + out + " MOSI=" + back, "", {{"board", 1.0}}, false, true, ""},
        {"DIN and DOUT are swapped", "", "DIN=" + back + " DOUT=" + out, {{"board", 1.0}}, true, false, ""},
        {"MOSI is open", "MOSI=", "DIN=", {{"board", 1.0}}, false, false, ""},
        {"SCK is open", "SCK=", "", {{"board", 1.0}}, false, true, ""},
        {"CS is open", "CS=", "", {{"board", 1.0}}, false, true, ""},
        {"CS is at ground", "CS=GND", "", {{"board", 1.0}}, false, false, ""},
        {"no supply", "VCC=", "", {{"board", 1.0}}, false, true, ""},
        {"no card in its slot", "", "", {{"board", 1.0}, {"card", 0.0}}, false, true, ""},
        {"a board that never lets go", "", "", {{"board", 0.0}}, true, false, ""},
        {"MISO open with a resistor to the supply", "MISO=", "DOUT=", {{"board", 1.0}}, false, false, "up"},
        {"MISO open with a resistor to ground", "MISO=", "DOUT=", {{"board", 1.0}}, false, false, "down"},
    };
    std::string bad;
    long long   steps[2] = {};
    int         n        = 0;
    for (const Case& c : kCases) {
        std::string said[2];
        for (int edges = 0; edges < 2; ++edges) {
            Carded h(board, text, c.values, c.card, edges != 0);
            std::string pins;
            pins = "VDD=VDD VREF=VDD AGND=GND DGND=GND CH0=VDD CH1=HALF CH2=GND ";
            for (const auto& p : {std::pair<std::string, std::string>{"CLK=", clock}, {"DOUT=", back}, {"DIN=", out}, {"CS=", adc}})
                if ((" " + c.adc).find(" " + p.first) == std::string::npos) pins += p.first + p.second + " ";
            std::istringstream others(c.adc);
            for (std::string one; others >> one;)
                if (one.back() != '=') pins += one + " ";
            h.with(Is::Adc, "U2", pins).with(Is::Resistor, "R1", "1=VDD 2=HALF", {{"ohms", 2000.0}}).with(Is::Resistor, "R2", "1=HALF 2=GND", {{"ohms", 1000.0}});
            if (*c.more) h.with(Is::Resistor, "R3", "1=" + back + (c.more[0] == 'u' ? " 2=VDD" : " 2=GND"), {{"ohms", 1e4}});
            h.begin();
            for (int k = 0; k < 20 && h.said().find("end") == std::string::npos; ++k) h.go(0.005);
            said[edges] = h.said(), steps[edges] += static_cast<long long>(h.l.engine()->steps()), bad += h.bad;
        }
        const std::vector<double> is = numbersIn(said[0]);
        ++n;
        if (said[0] != said[1] || is.size() != 3 + 2 * 24) { bad += std::string(" ") + c.name + ": " + said[0] + " instead of " + said[1] + ";"; continue; }
        const bool one = std::fabs(is[0] - 1023.0) < 1.5 && std::fabs(is[1] - 341.0) < 2.5 && is[2] < 1.5, two = std::fabs(is[24] - 1023.0) < 1.5 && std::fabs(is[25] - 341.0) < 2.5;
        const bool card = std::find(is.begin() + 3, is.begin() + 7, 1.0) != is.begin() + 7 && std::find(is.begin() + 7, is.begin() + 15, 170.0) != is.begin() + 15;
        if (card != c.card1 || one != c.adc1 || (two != c.adc1 && c.card1 == c.adc1)) bad += std::string(" ") + c.name + (card != c.card1 ? ": the card;" : ": the converter;") + " " + said[0] + ";";
    }
    const char* const kNames[] = {"Uno", "ESP32", "Pico"};
    result(bad.empty(), say("A card and a converter at the %s, wired wrongly", kNames[which]).c_str(), bad.empty() ? say("%d ways; the program reads the same as edge by edge, in %lld steps instead of %lld", n, steps[0], steps[1]) : bad.substr(0, 3000));
}

// A program adds lines to a file, and again and again the card is pulled out or its supply fails. No line is torn, none comes twice but the one
// that was just being written, and everything stays legible.
void testCardPulled(int which) {
    static const char* const kPrograms[3] = {R"cpp(#include <SD.h>
long n = 1;
void setup() { Serial.begin(115200); while (!SD.begin(10)) delay(5); }
void loop() {
  File f = SD.open("log.txt", FILE_WRITE);
  if (f && f.println(n)) f.close(), Serial.println(n++);
  else do delay(50); while (!SD.begin(10));
}
)cpp", R"cpp(#include <SD.h>
long n = 1;
void setup() { Serial.begin(115200); while (!SD.begin(5)) delay(5); }
void loop() {
  File f = SD.open("/log.txt", FILE_APPEND);
  if (f && f.println(n)) f.close(), Serial.println(n++);
  else SD.end(), delay(5), SD.begin(5);
}
)cpp", R"py(from machine import Pin, SPI
import sdcard, os, time
n = 1
spi = SPI(0, sck=Pin(18), mosi=Pin(19), miso=Pin(16))
while True:
    try:
        os.mount(sdcard.SDCard(spi, Pin(17)), "/sd")
        while True:
            with open("/sd/log.txt", "a") as f: f.write("%d\r\n" % n)
            print(n)
            n += 1
    except OSError:
        time.sleep_ms(5)
        try: os.umount("/sd")
        except OSError: pass
)py"};
    const Is     board = which == 0 ? Is::Uno : which == 1 ? Is::Esp32 : Is::Pico;
    std::mt19937 dice(7);
    Carded       h(board, kPrograms[which], {{"board", which == 1 ? 1.0 : 0.0}, {"pause", 0.03}}, "VCC=VC");
    h.with(Is::Supply, "V1", "+=VC -=GND", {{"volts", 5.0}, {"amps", 1.0}}).begin(0.2);
    h.go(0.3);
    std::string log;
    int         lines = 0, pulls = 0, jumps = 0, twice = 0, before = 0;
    for (; pulls < 14 && h.bad.empty(); ++pulls) {
        h.go(0.001 * (dice() % 60));
        const char* const what = pulls % 2 ? "volts" : "card";
        h.put(pulls % 2 ? "V1" : "U1", what, 0.0), h.go(0.02);
        const Survey torn(*cardOf(h.l).store);  // as it lies on the table
        if (!torn.bad.empty()) h.bad += say(" after %d times:", pulls) + torn.bad;
        h.put(pulls % 2 ? "V1" : "U1", what, pulls % 2 ? 5.0 : 1.0), h.go(which == 2 ? 0.35 : 0.2);
    }
    const Survey card(*cardOf(h.l).store);
    h.bad += card.bad;
    const auto file = card.files.find(which ? "log.txt" : "LOG.TXT");
    if (file == card.files.end()) h.bad += " there is no file;";
    else log = file->second;
    std::istringstream all(log);
    for (std::string line; std::getline(all, line); ++lines) {
        const int n = std::atoi(line.c_str());
        if (line != std::to_string(n) + "\r" || n < before || n > before + 2) { h.bad += say(" line %d: %s, after %d;", lines + 1, line.c_str(), before); break; }
        jumps += n == before + 2, twice += n == before, before = n;
    }
    const std::vector<double> said = numbersIn(h.said());
    if (said.empty() || std::fabs(said.back() - before) > 1.0) h.bad += say(" the last line is %d, and %s has been said;", before, said.empty() ? "nothing" : std::to_string(static_cast<int>(said.back())).c_str());
    if (jumps + twice > pulls || lines < pulls) h.bad += say(" %d lines are missing, %d are there twice, of %d;", jumps, twice, lines);
    const char* const kNames[] = {"Uno", "ESP32", "Pico"};
    result(h.bad.empty(), say("A card at the %s is pulled out again and again", kNames[which]).c_str(), h.bad.empty() ? say("%d times, or its supply fails; %d whole lines, %d are missing and %d are there twice, and everything can be read", pulls, lines, jumps, twice) : h.bad);
}

// ---- Files that the lab itself puts there while a program is at work ---------------------------------------------------------------------
// The program writes into one file and reads another, so that the block that the card had last is now one of these and now one of those.
void testCardLab(bool esp) {
    Carded h(esp ? Is::Esp32 : Is::Uno, esp ? R"cpp(#include <SD.h>
long n = 1;
void setup() { Serial.begin(115200); while (!SD.begin(5)) delay(5); }
void loop() {
  File f = SD.open("/log.txt", FILE_APPEND);
  if (f && f.println(n)) f.close(), Serial.println(n++);
  else delay(5);                                    // (this library starts the card again by itself)
  f = SD.open("/site/style.css");
  for (int i = 0; f && i < 20; i++) f.read();
}
)cpp" : R"cpp(#include <SD.h>
long n = 1;
void setup() { Serial.begin(115200); while (!SD.begin(10)) delay(5); }
void loop() {
  File f = SD.open("log.txt", FILE_WRITE);
  if (f && f.println(n)) f.close(), Serial.println(n++);
  else do delay(50); while (!SD.begin(10));
  f = SD.open("site/style.css");
  for (int i = 0; f && i < 20; i++) f.read();
  f.close();
}
)cpp", {{"board", esp ? 1.0 : 0.0}, {"pause", 0.03}});
    static const char* const kPaths[] = {"site/style.css", "site/index.html", "site/pictures/a long name of one.png", "notes.txt", "data/more.csv", "datalog.txt", "Gr\xc3\xb6\xc3\x9f" "e.txt"};
    std::mt19937             dice(11);
    const auto               files = [&h]() -> ckt::Files& { return partOf(h.s, "U1").files; };
    const auto               under = [](const std::string& path, const std::string& folder) { return path == folder || path.compare(0, folder.size() + 1, folder + "/") == 0; };
    h.begin(0.2), h.go(0.3);
    int changes = 0, lines = 0, jumps = 0;
    for (; changes < (esp ? 20 : 40) && h.bad.empty(); ++changes) {
        h.go(0.001 * (dice() % 60));
        const std::string one = kPaths[dice() % 7];
        std::string       did, gone;
        switch (dice() % 6) {
            case 0: {  // somewhere else on the sheet: everything is made anew, but the card goes on
                const size_t a = numbersIn(h.said()).size();
                if (h.s.parts.back().is == Is::Lamp) h.s.erase({h.s.parts.back().id});
                else h.s.add(makePart(Is::Lamp, {80, 80}));
                h.l.update(h.s), h.go(0.1), did = "another part comes or goes";
                if (numbersIn(h.said()).size() < a + 2) h.bad += say(" change %d, %s, and the card begins anew;", changes + 1, did.c_str());
                break;
            }
            case 1: case 2: {
                std::string b(dice() % 3 ? dice() % 900 : dice() % 40000, '\0');
                for (char& c : b) c = static_cast<char>(dice());
                files().put(one, b), did = one + say(" is put there with %d bytes", static_cast<int>(b.size()));
                break;
            }
            case 3: files().erase(one), did = one + " is erased"; break;
            case 4: {  // a folder, as the panel does it
                gone = dice() % 2 ? "site" : "site/pictures", did = "the folder " + gone + " is erased";
                std::vector<std::string> mine;
                for (const auto& f : files().all())
                    if (under(f.first, gone)) mine.push_back(f.first);
                for (const std::string& f : mine) files().erase(f);
                break;
            }
            default: gone = esp ? "log.txt" : "LOG.TXT", did = "the log is erased"; break;
        }
        h.l.update(h.s);
        if (!gone.empty()) h.l.eraseOnCard(placeOf(h.s, "U1"), gone);
        // All of it has to be there, and nothing else but what the program writes. What it was just writing may be undone.
        const Survey card(*cardOf(h.l).store);
        std::string  why = card.bad, log;
        for (const auto& f : files().all()) {
            const auto is = card.files.find(f.first);
            if (is == card.files.end() || is->second != *f.second) why += " " + f.first + (is == card.files.end() ? " is missing;" : " has other bytes;");
        }
        for (const auto& f : card.files) {
            if (f.first.back() == '/') {
                if (!gone.empty() && under(f.first, gone)) why += " " + f.first + " is still there;";
            } else if (f.first == "log.txt" || f.first == "LOG.TXT") {
                log = f.second;
                if (f.first == gone) why += " the log is still there;";
            } else if (!files().find(f.first)) {
                why += " " + f.first + " should not be there;";
            }
        }
        std::istringstream all(log);
        int                before = 0;
        for (std::string line; std::getline(all, line); ++lines) {
            const int n = std::atoi(line.c_str());
            if (line != std::to_string(n) + "\r" || (before && (n < before || n > before + 2))) { why += say(" the line %s stands after %d;", line.c_str(), before); break; }
            jumps += before && n != before + 1, before = n;
        }
        if (!why.empty()) h.bad += say(" change %d, %s:", changes + 1, did.c_str()) + why;
        const size_t had = numbersIn(h.said()).size();
        for (int k = 0; k < 20 && numbersIn(h.said()).size() < had + 2; ++k) h.go(0.1);  // (the card is started once more)
        if (numbersIn(h.said()).size() < had + 2) h.bad += say(" after change %d, %s, the program writes nothing more;", changes + 1, did.c_str());
    }
    result(h.bad.empty(), say("The lab changes a card with which the %s works", esp ? "ESP32" : "Uno").c_str(),
           h.bad.empty() ? say("%d times, a file, a folder or the log: everything else stays as it is, in %d lines %d are not the next number", changes, lines, jumps) : h.bad);
}

// ---- The ready circuits ------------------------------------------------------------------------------------------------------------------
struct BmpFile {  // with 24 bits for a dot
    int                        w = 0, h = 0;
    std::vector<std::uint32_t> dots;  // 0xRRGGBB, the topmost row first
    explicit BmpFile(const std::string& b) {
        const auto one  = [&b](size_t k) { return static_cast<std::uint32_t>(static_cast<unsigned char>(b.at(k))); };
        const auto four = [&one](size_t k) { return one(k) | one(k + 1) << 8 | one(k + 2) << 16 | one(k + 3) << 24; };
        w = static_cast<int>(four(18)), h = static_cast<int>(four(22));
        for (int y = h - 1; y >= 0; --y)
            for (int x = 0; x < w; ++x) {
                const size_t k = four(10) + static_cast<size_t>(y) * ((static_cast<size_t>(w) * 3 + 3) / 4 * 4) + static_cast<size_t>(x) * 3;
                dots.push_back(one(k + 2) << 16 | one(k + 1) << 8 | one(k));
            }
    }
    std::uint32_t at(int x, int y) const { return dots[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)]; }
    static std::string made(int w, int h) {  // one in which no two dots near each other are alike
        const auto   four = [](size_t n) { return std::string{static_cast<char>(n & 255), static_cast<char>(n >> 8 & 255), static_cast<char>(n >> 16 & 255), static_cast<char>(n >> 24 & 255)}; };
        const size_t row  = (static_cast<size_t>(w) * 3 + 3) / 4 * 4, all = row * static_cast<size_t>(h);
        std::string  b    = "BM" + four(54 + all) + four(0) + four(54) + four(40) + four(static_cast<size_t>(w)) + four(static_cast<size_t>(h)) + four(1 | 24 << 16) + four(0) + four(all) + four(2835) + four(2835) + four(0) + four(0);
        for (int y = h - 1; y >= 0; --y) {
            for (int x = 0; x < w; ++x) b += {static_cast<char>(40 + 8 * (x % 26)), static_cast<char>(20 + 4 * (y % 58)), static_cast<char>(8 * ((x + 3 * y) % 31) + 7)};
            b.append(row - static_cast<size_t>(w) * 3, '\0');
        }
        return b;
    }
};
bool differ565(std::uint32_t a, std::uint32_t b) { return ((a ^ b) & 0xf8fcf8) != 0; }

void testCardExamples() {
    std::string bad, told;
    const char* key   = "";
    const auto  until = [&](Runner& r, const char* who, const std::string& text, double most, int times = 1) {  // until it has printed that so often
        const double begin = r.l.time();
        for (;; r.go(0.1)) {
            const std::string all = r.printed(who);
            int               n   = 0;
            for (size_t at = all.find(text); at != std::string::npos; at = all.find(text, at + 1)) ++n;
            if (n >= times) return true;
            if (r.l.time() < begin + most && r.l.error().empty()) continue;
            bad += std::string(" '") + key + "': " + who + " does not say '" + text + "' but '" + linesOf(all).substr(0, 500) + "' " + r.l.error() + ";";
            return false;
        }
    };
    const auto is   = [&](bool fine, const std::string& what) {
        if (!fine) bad += std::string(" '") + key + "': " + what + ";";
    };
    const auto card = [](const Runner& r, const char* name) {
        ckt::CardLook look;
        ckt::lookAtCard(r.l.device(placeOf(r.s, name)), look);
        return Survey(*look.store);
    };
    const auto finds = [](const Runner& r, const std::string& text) {
        const std::vector<Finding> all = review(r.l);
        return std::any_of(all.begin(), all.end(), [&](const Finding& f) { return f.text == text; });
    };
    {   // A line a second, also after somebody has looked at the card on his PC.
        Runner r(key = "logbook");
        r.go(5.5);
        const Survey before = card(r, "U1");
        r.put("U1", "card", 0.0), r.go(2.2);
        is(finds(r, "No card is in the slot of U1."), "nobody says that the card is missing");
        is(r.printed("UNO1").find("No card!") != std::string::npos, "it does not say that there is no card");
        r.put("U1", "card", 1.0), r.put("U3", "celsius", 30.0), r.go(6.0);
        const Survey after = card(r, "U1");
        is(before.bad.empty() && after.bad.empty(), "its card:" + before.bad + after.bad);
        const auto        first = before.files.find("LOG.CSV"), last = after.files.find("LOG.CSV");
        const std::string a = first == before.files.end() ? "" : first->second, b = last == after.files.end() ? "" : last->second;
        is(a.size() > 23 + 4 * 31 && b.compare(0, a.size(), a) == 0 && b.size() >= a.size() + 4 * 31 && (b.size() - 23) % 31 == 0, "there is '" + a + "' and then '" + b + "'");
        std::istringstream all(b);
        std::string        line;
        int                lines = 0, time = -1, gaps = 0;
        std::getline(all, line), is(line == "time,celsius,humidity\r", "its first line is " + line);
        for (; std::getline(all, line); ++lines) {
            const std::vector<double> n = numbersIn(line.substr(11));
            const int                 t = std::atoi(line.substr(11, 2).c_str()) * 3600 + std::atoi(line.substr(14, 2).c_str()) * 60 + std::atoi(line.substr(17, 2).c_str());
            is(line.compare(0, 11, "2026-01-01 ") == 0 && line.size() == 30 && !n.empty(), "a line is " + line);
            gaps += time >= 0 && t != time + 1, is(time < 0 || (t > time && t < time + 6), "after another time: " + line), time = t;
        }
        is(gaps == 1, say("%d gaps", gaps)), is(b.size() > 20 && b.compare(b.size() - 11, 5, "30.0,") == 0, "it does not notice that it has become warmer: " + b.substr(b.size() - std::min<size_t>(b.size(), 62)));
        told += say("%d lines in a logbook; ", lines);
    }
    {   // The display shows each picture as it is on the card, and a larger one as large as it fits.
        Runner     r(key = "slides");
        const auto shows = [&](const std::string& file, const std::string& name) {
            const BmpFile b(file);
            const double  step = std::max(b.w / 160.0, b.h / 128.0), begin = r.l.time();
            const int     w = static_cast<int>(b.w / step), h = static_cast<int>(b.h / step), left = (160 - w) / 2, low = (128 + h) / 2 - 1;
            for (;; r.go(0.1)) {
                const auto* const s = r.l.device(r.at("U1"))->screen();
                int               wrong = 0;
                for (int y = 0; y < 128; ++y)
                    for (int x = 0; x < 160; ++x) {  // (it lies on its side)
                        const bool in = x >= left && x < left + w && y <= low && y > low - h;
                        wrong += differ565(s->dots[static_cast<size_t>(x) * 128 + static_cast<size_t>(127 - y)], in ? b.at(static_cast<int>((x - left) * step), b.h - 1 - static_cast<int>((low - y) * step)) : 0u);
                    }
                if (wrong == 0) return told += say("%s in %.1f s, ", name.c_str(), r.l.time() - begin), true;
                if (r.l.time() > begin + 3.0) return is(false, say("%d dots of %s are wrong", wrong, name.c_str())), false;
            }
        };
        const ckt::Files files = partOf(r.s, "U2").files;  // (a copy)
        const auto       next  = [&] { r.press("S1", true), r.go(0.3), r.press("S1", false); };
        if (until(r, "PICO1", "balls.bmp", 3.0) && shows(*files.find("balls.bmp"), "balls.bmp")) {
            r.go(1.0), next();
            if (until(r, "PICO1", "evening.bmp", 0.5)) shows(*files.find("evening.bmp"), "evening.bmp");
            ckt::Files& now = partOf(r.s, "U2").files;
            for (const char* gone : {"balls.bmp", "evening.bmp", "julia.bmp"}) now.erase(gone);
            now.put("My own picture.BMP", BmpFile::made(201, 300)), r.l.update(r.s);
            if (until(r, "PICO1", "My own picture.BMP", 8.0)) shows(*now.find("My own picture.BMP"), "a larger one of 201 x 300");
        }
        told.replace(told.size() - std::min<size_t>(told.size(), 2), 2, "; ");
    }
    {   // A Raspberry Pi in the place of a browser. Then somebody changes the page in the panel, and takes the card out.
        Runner r(key = "site");
        Part   p = makePart(Is::Pi5, {0, 90});
        p.name = "PI7", p.text = R"py(import requests, time
b = "http://192.168.1.141"
while True:
    try: page = requests.get(b + "/", timeout=2); break
    except requests.RequestException: time.sleep(0.3)
print(page.status_code, page.headers["Content-Type"], len(page.content))
print(requests.get(b + "/style.css").headers["Content-Type"], requests.get(b + "/card/nothing.txt").status_code)
p = requests.get(b + "/card/evening.png")
print(p.headers["Content-Type"], len(p.content), sum(p.content))
print(sorted((f["path"], f["size"]) for f in requests.get(b + "/files").json()))
r = requests.post(b + "/files", files={"file": ("new text.txt", "written far away\n" * 100)})
print(r.status_code, r.text, requests.get(b + "/card/new%20text.txt").text == "written far away\n" * 100)
last = page.text
while True:
    time.sleep(0.2)
    r = requests.get(b + "/", timeout=5)
    now = r.text if r.status_code == 200 else str(r.status_code)
    if now != last: print("now", now)
    last = now
)py";
        r.s.add(p), r.l.update(r.s);
        ckt::Files&        own = partOf(r.s, "U1").files;
        const std::string& png = *own.find("evening.png");
        long long          sum = 0;
        for (const char c : png) sum += static_cast<unsigned char>(c);
        const auto size = [&own](const char* name) { return static_cast<int>(own.find(name)->size()); };
        const std::string want = say("200 text/html %d\ntext/css 404\nimage/png %d %lld\n[('/evening.png', %d), ('/notes/hello.txt', %d), ('/site/index.html', %d), ('/site/style.css', %d)]\n200 It is on the card True\n",
                                     size("site/index.html"), size("evening.png"), sum, size("evening.png"), size("notes/hello.txt"), size("site/index.html"), size("site/style.css"));
        if (until(r, "PI7", "It is on the card True", 12.0)) {
            is(r.printed("PI7") == want, "it says " + r.printed("PI7"));
            r.go(0.3), own.put("site/index.html", "changed by hand"), r.l.update(r.s);
            if (until(r, "PI7", "now changed by hand", 5.0)) {
                const Survey s = card(r, "U1");
                is(s.bad.empty(), "its card:" + s.bad);
                for (const auto& f : own.all()) is(s.files.count(f.first) && s.files.at(f.first) == *f.second, f.first + " is not on the card");
                is(s.files.count("new text.txt") && s.files.at("new text.txt").size() == 1700, "the file that was sent is not on the card");
                r.put("U1", "card", 0.0);
                if (until(r, "PI7", "now 404", 5.0)) is(finds(r, "No card is in the slot of U1."), "nobody says that the card is missing");
                r.put("U1", "card", 1.0);
                if (until(r, "PI7", "now changed by hand", 5.0, 2)) told += "a web site, changed by hand and without its card for a while";
                r.go(0.5);
                for (const Finding& f : review(r.l)) is(f.level == Finding::Note, f.text);
            }
        }
    }
    result(bad.empty(), "The ready circuits with memory cards", bad.empty() ? told : bad);
}

// Pictures from a card on a display with Adafruit's library, in the ways that its examples have. Both hang on the same wires.
void testCardPictures() {
    std::string       bad, told;
    const std::string file = BmpFile::made(41, 30);
    const BmpFile     b(file);
    for (const bool esp : {false, true}) {
        Carded h(esp ? Is::Esp32 : Is::Uno, std::string(R"cpp(#include <SPI.h>
#include <SD.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
)cpp") + (esp ? "#define CARD 5\nAdafruit_ST7735 tft(22, 21, 4);\nuint16_t whole[41 * 30];\n" : "#define CARD 10\nAdafruit_ST7735 tft(7, 8, 9);\n") + R"cpp(
uint8_t  raw[124];
uint16_t line[41];
void row(File& f, int y) {                          // the lowest one comes first in the file
  f.seek(54 + (29 - y) * 124UL);
  f.read(raw, 124);
  for (int x = 0; x < 41; x++) line[x] = tft.color565(raw[3 * x + 2], raw[3 * x + 1], raw[3 * x]);
}
void setup() {
  Serial.begin(115200);
  tft.initR(INITR_BLACKTAB);
  tft.fillScreen(ST77XX_BLACK);
  if (!SD.begin(CARD)) Serial.println("no card");
  File f = SD.open("/small.bmp");
  tft.startWrite(), tft.setAddrWindow(2, 3, 41, 30), tft.endWrite();
  for (int y = 0; y < 30; y++) row(f, y), tft.startWrite(), tft.writePixels(line, 41), tft.endWrite();
  tft.startWrite(), tft.setAddrWindow(50, 3, 41, 30), tft.endWrite();
  for (int y = 0; y < 30; y++) {
    row(f, y);
    for (int x = 0; x < 41; x++) tft.pushColor(line[x]);
  }
  for (int y = 0; y < 30; y++) {
    row(f, y);
#ifdef ESP32
    memcpy(whole + 41 * y, line, 82);
  }
  tft.drawRGBBitmap(2, 40, whole, 41, 30);
#else
    tft.drawRGBBitmap(2, 40 + y, line, 41, 1);
  }
#endif
  f.close();
  tft.startWrite();
  tft.writeFillRect(50, 40, 20, 10, 0xf800), tft.writeFastHLine(50, 52, 30, 0x07e0), tft.writeFastVLine(85, 40, 25, 0x001f);
  tft.setAddrWindow(50, 55, 10, 2), tft.writeColor(0xffe0, 15), tft.writeColor(0xffff, 5);
  tft.endWrite();
  Serial.println("done");
}
void loop() {}
)cpp", {{"board", esp ? 1.0 : 0.0}});
        h.with(Is::Tft, "U2", esp ? "VCC=VDD GND=GND SCK=D18 MOSI=D23 RES=D4 DC=D21 CS=D22 BL=VDD" : "VCC=VDD GND=GND SCK=13 MOSI=~11 RES=~9 DC=8 CS=7 BL=VDD");
        partOf(h.r.d.sheet, "U1").files.put("small.bmp", file);
        h.begin(0.2), h.go(1.2);
        h.says(esp ? "ESP32" : "Uno", "done\n");
        const auto* const s = h.l.device(placeOf(h.s, "U2"))->screen();
        const auto        want = [&b](int x, int y) -> std::uint32_t {
            for (const auto& at : {std::pair<int, int>{2, 3}, {50, 3}, {2, 40}})
                if (x >= at.first && x < at.first + 41 && y >= at.second && y < at.second + 30) return b.at(x - at.first, y - at.second);
            if (x == 85 && y >= 40 && y < 65) return 0x0000ff;
            if (x >= 50 && x < 70 && y >= 40 && y < 50) return 0xff0000;
            if (x >= 50 && x < 80 && y == 52) return 0x00ff00;
            return x >= 50 && x < 60 && (y == 55 || y == 56) ? (y == 56 && x >= 55 ? 0xffffff : 0xffff00) : 0u;
        };
        int wrong = 0, first = -1;
        for (int k = 0; s && k < s->w * s->h; ++k)
            if (differ565(s->dots[static_cast<size_t>(k)], want(k % s->w, k / s->w)) && ++wrong == 1) first = k;
        if (!s || wrong) h.bad += say(" %d dots are wrong, the first one at %d, %d: %06x instead of %06x;", wrong, first % 128, first / 128, s ? static_cast<unsigned>(s->dots[static_cast<size_t>(std::max(first, 0))]) : 0u, static_cast<unsigned>(want(first % 128, first / 128)));
        if (!h.bad.empty()) bad += esp ? " ESP32:" + h.bad : " Uno:" + h.bad;
    }
    result(bad.empty(), "Pictures from a card on a display", bad.empty() ? "writePixels(), pushColor(), drawRGBBitmap() and the lines between startWrite() and endWrite(), on an Uno and an ESP32" : bad);
}

void testCardMistakes() {
    Mistakes                 m;
    static const char* const kStore = R"cpp(#include <SPI.h>
#include <SD.h>
void setup() {
  Serial.begin(115200);
  pinMode(9, OUTPUT), digitalWrite(9, HIGH);
  if (!SD.begin(10)) { Serial.println("no card"); return; }
  File f = SD.open("log.txt", FILE_WRITE);
  f.println("one line"), f.close();
  SPI.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
  digitalWrite(9, LOW);
  SPI.transfer(1);
  int v = (SPI.transfer(0x80) & 3) << 8;
  v |= SPI.transfer(0);
  digitalWrite(9, HIGH);
  Serial.print("stored, "), Serial.println(v);
}
void loop() {}
)cpp";
    static const char* const kStoreMicro = R"py(from machine import Pin, SPI
import sdcard, os
sd = sdcard.SDCard(SPI(0, sck=Pin(18), mosi=Pin(19), miso=Pin(16)), Pin(17))
os.mount(sd, "/sd")
with open("/sd/log.txt", "w") as f: f.write("one line\n")
print("stored")
)py";
    const auto says  = [](const char* words) { return [words](const Live& l) { return linesOf(printedBy(l)).find(words) != std::string::npos; }; };
    const auto sheet = [](const char* text, Draft::Values values, const std::string& other = "", Is board = Is::Uno) { return Carded(board, text, values, other).r.done(); };
    // Its board, and the chip beside it
    m.look("3.3 V for a board with a regulator", sheet(kStore, {}, "VCC=3V3"), "U1 does not run: it has 3.30 V between VCC and GND", 0.4, true, says("stored"));
    m.look("the same at a Pico", sheet(kStoreMicro, {}, "VCC=3V3", Is::Pico), "U1 does not run: it has 3.30 V between VCC and GND", 0.4, true, says("stored"));
    {
        Carded h(Is::Uno, kStore);
        h.with(Is::Adc, "U2", "VDD=V5 VREF=V5 AGND=GND DGND=GND CLK=13 DOUT=12 DIN=~11 CS=~9 CH0=V5");
        m.look("MISO is never let go", h.r.done(), "U1 never lets go of MISO, so U2 cannot answer there", 0.4, true, says("stored, 1023"));
    }
    // Wires and programs that do not fit
    m.look("CS at another pin", sheet(kStore, {}, "CS=8"), "The program takes other pins for U1 than its wires do", 0.5, false);
    m.look("CS at another pin of a Pico", sheet(kStoreMicro, {}, "CS=GP21", Is::Pico), "The program takes other pins for U1 than its wires do", 0.5, false);
    m.look("MISO and MOSI swapped", sheet(kStore, {}, "MISO=~11 MOSI=12"), "The program takes other pins for U1 than its wires do", 0.5, false);
    for (const char* pin : {"MISO", "MOSI", "SCK", "CS"}) m.look((std::string(pin) + " open").c_str(), sheet(kStore, {}, std::string(pin) + "="), (std::string(pin) + " of U1").c_str(), 0.5, false);
    m.look("no supply", sheet(kStore, {}, "VCC="), "U1", 0.5, false);
    // The card
    m.look("no card", sheet(kStore, {{"card", 0.0}}), "No card is in the slot of U1", 0.5, true, says("stored"));
    m.look("no card at a Pico", sheet(kStoreMicro, {{"card", 0.0}}, "", Is::Pico), "No card is in the slot of U1", 0.5, true, says("stored"));
    m.look("exFAT", sheet(kStore, {{"size", 5.0}}), "The card in U1 has no file system that the program could read", 0.5, true, says("stored"));
    m.look("not formatted", sheet(kStoreMicro, {{"format", 2.0}}, "", Is::Pico), "The card in U1 has no file system that the program could read", 0.5, true, says("stored"));
    m.look("5 V at a mere adapter", sheet(kStore, {{"board", 2.0}}), "U1 has burnt out. The card is destroyed: 5.0 V on its supply", 0.6, true, says("stored"));
    m.look("signals with 5 V at a mere adapter", sheet(kStore, {{"board", 2.0}}, "VCC=3V3"), "U1 has burnt out. The card is destroyed: the signals have", 0.6, true, says("stored"));
    m.look("the 3.3 V of a Nano", sheet(kStore, {{"board", 1.0}}, "VCC=3V3", Is::Nano), "The supply of U1 breaks down as soon as the card has something to do", 0.3, false);
    static const char* const kLoop = R"cpp(#include <SD.h>
void setup() { Serial.begin(115200), SD.begin(10); }
void loop() {
  File f = SD.open("log.txt", FILE_WRITE);
  if (f) f.println(millis()), f.close();
  delay(50);
}
)cpp";
    m.look("taken out and put in again", sheet(kLoop, {}), "U1 has forgotten that the program had started it", 0.3, false, nullptr, [](Sheet& s, Live& l) {
        for (double in : {0.0, 1.0}) partOf(s, "U1").put("card", in), l.update(s), l.run(0.3 + 2.5 * in, kPatience);
    });
    // (The library of the ESP32 starts it once more by itself. But whoever keeps a file open all the time has none from then on.)
    m.look("a file that was open when the card came out", sheet(R"cpp(#include <SD.h>
File f;
long n = 1;
void setup() { Serial.begin(115200), SD.begin(5), f = SD.open("/log.txt", FILE_APPEND); }
void loop() { f.println(n++), f.flush(), delay(50); }
)cpp", {{"board", 1.0}}, "", Is::Esp32), "A file that the program had open on U1 is lost", 0.3, false, nullptr, [](Sheet& s, Live& l) {
        for (double in : {0.0, 1.0}) partOf(s, "U1").put("card", in), l.update(s), l.run(0.3 + 3.5 * in, kPatience);
    });
    // Files
    m.look("a name that is too long", sheet("#include <SD.h>\nvoid setup() { SD.begin(10); File f = SD.open(\"temperature.csv\", FILE_WRITE); f.println(1); f.close(); }\nvoid loop() {}\n", {}), "SD.h cannot make a file called \"temperature.csv\" on this board", 0.4, false);
    m.look("a folder's name that is too long", sheet("#include <SD.h>\nvoid setup() { SD.begin(10); SD.mkdir(\"/measurements\"); }\nvoid loop() {}\n", {}), "SD.h cannot make a folder called \"/measurements\" on this board", 0.4, false);
    m.look("a file that stays open", sheet("#include <SD.h>\nFile f;\nvoid setup() { SD.begin(10); f = SD.open(\"log.txt\", FILE_WRITE); f.print(\"twelve bytes\"); }\nvoid loop() {}\n", {}), "The card does not know of 12 bytes that the program has written into ", 2.9, false);
    m.look("a file that stays open at the end", sheet("import machine, sdcard, os\nsd = sdcard.SDCard(machine.SPI(0, sck=machine.Pin(18), mosi=machine.Pin(19), miso=machine.Pin(16)), machine.Pin(17))\nos.mount(sd, \"/sd\")\nf = open(\"/sd/log.txt\", \"w\")\nf.write(\"twelve bytes\")\n", {}, "", Is::Pico),
           "The card does not know of 12 bytes that the program has written into ", 0.4, false);
    // Machine code says nothing of what it wants, but there are only these pins.
    const auto code = [](Draft::Values values, const std::string& other) {
        Carded h(Is::Uno, kAnswersCode, values, other);
        return partOf(h.r.d.sheet, "PC1").put("chip", 1.0), h.r.done();
    };
    m.look("machine code without a card", code({{"card", 0.0}}, "CS=~9"), "No card is in the slot of U1", 0.3, true);
    m.look("machine code with swapped wires", code({}, "CS=~9 MISO=~11 MOSI=12"), "The program takes other pins for U1 than its wires do", 0.3, false);
    // And nothing is said where all is well.
    const auto quiet = [&](const char* name, const Sheet& s, const char* words) {
        Live l;
        l.window(0.4), l.update(s), l.run(0.8, kPatience);
        if (!says(words)(l)) m.bad += std::string(" ") + name + ": " + printedBy(l) + ";";
        for (const Finding& f : review(l))
            if (f.level != Finding::Note) m.bad += std::string(" ") + name + ": " + f.text + ";";
    };
    quiet("an Uno", sheet(kStore, {}), "stored"), quiet("an Uno with a careful board", sheet(kStore, {{"board", 1.0}}), "stored"), quiet("a Pico", sheet(kStoreMicro, {}, "", Is::Pico), "stored");
    quiet("an adapter at a Pico", sheet(kStoreMicro, {{"board", 2.0}}, "VCC=3V3", Is::Pico), "stored");
    result(m.bad.empty(), "Mistakes with memory cards", say("%d found, %d mended by a click", m.found, m.mended) + m.bad);
}
}  // namespace
