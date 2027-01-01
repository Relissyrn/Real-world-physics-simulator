// =============================================================================
//  circuit/volume.hpp  -  files on a memory card: FAT16 and FAT32
// =============================================================================
//  A card knows nothing of files. It has blocks of 512 bytes, and what is in them is
//  the matter of whoever writes them. This is the usual way: a table says for each
//  piece of the card, a cluster, which one goes on with the same file, and a folder
//  is a file with 32 bytes for each name.
//
//  Whoever can read and write blocks can work with it: a simulated computer over its
//  SPI, somebody's own driver, and the lab itself, which shows what is on the card.
//  A Volume only remembers where things are, and the block that it had last. So it
//  can be copied: a function that has to wait for the card in between begins again
//  with the copy that it had at first.
// =============================================================================
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ckt {

constexpr std::uint32_t kBlockBytes = 512;

// Something that has such blocks. false: it did not work.
class Medium {
public:
    virtual ~Medium() = default;
    virtual std::uint32_t count() = 0;
    virtual bool read(std::uint32_t from, std::uint32_t n, unsigned char* to) = 0;
    virtual bool write(std::uint32_t from, std::uint32_t n, const unsigned char* bytes) = 0;
    virtual bool zero(std::uint32_t from, std::uint32_t n);
};

// The memory of a card. Blocks that nobody has written to are zeros and take no room.
class Store : public Medium {
public:
    explicit Store(std::uint32_t blocks = 0) : count_(blocks) {}
    std::uint32_t count() override { return count_; }
    bool     read(std::uint32_t from, std::uint32_t n, unsigned char* to) override;
    bool     write(std::uint32_t from, std::uint32_t n, const unsigned char* bytes) override;
    bool     zero(std::uint32_t from, std::uint32_t n) override;
    size_t   bytes() const { return pages_.size() * sizeof(Page); }  // so much room it takes here
    unsigned changes = 0;

private:
    static constexpr std::uint32_t kPage = 16;  // blocks
    using Page = std::array<unsigned char, static_cast<size_t>(kPage) * kBlockBytes>;
    std::uint32_t                                            count_;
    std::unordered_map<std::uint32_t, std::unique_ptr<Page>> pages_;
};

enum class Outcome { Fine, Card, NoVolume, Missing, Exists, NotFolder, IsFolder, NotEmpty, Full, BadName, Locked, Broken };

// Date and time as a folder keeps them: since 1980, every two seconds.
struct Stamp {
    std::uint16_t date = 0x0021, time = 0;
    static Stamp  of(int year, int month, int day, int hour = 0, int minute = 0, int second = 0);
    static Stamp  since1970(double seconds);
    double        seconds() const;  // since 1970
};

class Volume {
public:
    enum class Type { None, Fat16, Fat32, ExFat };
    // Simple: as the SD library of an Arduino Uno does it. It knows names of eight letters and three, has one block in its memory for
    // everything, and reads and writes one after the other. Full: as FatFs does it on larger boards, with long names.
    enum class Manner { Simple, Full };
    explicit Volume(Manner m = Manner::Full) : manner_(m) {}

    struct Cursor {                      // a place in a folder
        std::uint32_t first = 0;         // the cluster that the folder begins with; 0: it is the topmost one
        std::uint32_t cluster = 0, passed = 0;
        std::uint32_t index = 0;         // which entry
    };
    struct Entry {
        std::string   name, alias;       // the alias has eight letters and three
        bool          folder = false, locked = false, hidden = false;
        std::uint32_t size = 0, first = 0;
        Stamp         made, changed;
        Cursor        from;              // where it stands in its folder, with the pieces of a long name before it
        int           pieces = 1;
        std::uint32_t block = 0;         // and where its 32 bytes are
        int           place = 0;
    };
    struct Cache {
        static constexpr std::uint32_t          kNone = 0xffffffffu;
        std::uint32_t                           block = kNone;
        bool                                    changed = false;
        std::array<unsigned char, kBlockBytes> bytes{};
    };
    struct Opened {
        Entry         entry;             // with its size so far
        std::uint32_t at = 0;            // the next byte
        std::uint32_t cluster = 0;       // the one that it is in, or that ends there
        bool          changed = false;   // its entry does not say so yet
        Cache         own;
    };

    // ---- The card as a whole
    Outcome       mount(Medium& b);
    // table: behind a table of partitions, as cards come from the shop.
    static bool   format(Medium& b, Type type, bool table = true, std::uint32_t serial = 0x5d1c2027);
    static Type   usual(std::uint32_t blocks);                  // how a card of this size is formatted
    Type          type() const { return type_; }
    bool          simple() const { return manner_ == Manner::Simple; }
    std::uint32_t start() const { return start_; }              // the block that it begins with
    std::uint32_t clusters() const { return clusters_; }
    std::uint32_t perCluster() const { return perCluster_; }    // blocks
    Outcome       unused(Medium& b, std::uint32_t& clusters);
    Outcome       flush(Medium& b);                             // everything that is still on its way to the card

    // ---- Names. A path begins in the folder 'from'; 0: the topmost one.
    // The library of the Uno opens one folder after the other on its way, some of its functions each of them twice. And each time that it
    // opens one it follows its chain to the end, to know how long it is. Each of its blocks is asked for here, too, and in the same order.
    Outcome find(Medium& b, const std::string& path, Entry& e, std::uint32_t from = 0, int times = 1);
    Outcome measure(Medium& b, std::uint32_t folder = 0);
    Outcome next(Medium& b, Cursor& c, Entry& e) { return next(b, c, e, nullptr); }  // Missing: that was the last one
    // Exists: e says what it is. Simple: with all folders on the way, if it is one itself.
    Outcome make(Medium& b, const std::string& path, bool folder, Stamp now, Entry& e, std::uint32_t from = 0);
    Outcome remove(Medium& b, const std::string& path, bool folder, std::uint32_t from = 0);
    Outcome rename(Medium& b, const std::string& from, const std::string& to);
    static bool legal(const std::string& name, Manner m);       // a name by itself

    // ---- Files, and a folder that is open
    Outcome read(Medium& b, Opened& f, size_t n, std::string& to);
    Outcome write(Medium& b, Opened& f, const std::string& bytes, size_t& done);
    Outcome seek(Medium& b, Opened& f, std::uint32_t to);       // within the file
    bool    handy(const Opened& f, size_t n) const;             // the next n bytes come and go without a word with the card
    Outcome cut(Medium& b, Opened& f);                          // it ends where it is now
    Outcome sync(Medium& b, Opened& f, Stamp now);

private:
    static constexpr std::uint32_t kEnd = 0xffffffffu;          // of a chain
    bool           good(std::uint32_t cluster) const { return cluster >= 2 && cluster - 2 < clusters_; }
    std::uint32_t  blockOf(std::uint32_t cluster) const { return data_ + (cluster - 2) * perCluster_; }
    bool           recognises(const unsigned char* boot, std::uint32_t at, std::uint32_t blocks);
    unsigned char* hold(Medium& b, Cache& c, std::uint32_t block, bool writes, bool fresh = false);
    bool           flush(Medium& b, Cache& c);
    Outcome        follows(Medium& b, std::uint32_t cluster, std::uint32_t& next);
    Outcome        link(Medium& b, std::uint32_t cluster, std::uint32_t next);
    Outcome        grow(Medium& b, std::uint32_t& cluster);
    Outcome        release(Medium& b, std::uint32_t cluster);
    Outcome        clear(Medium& b, std::uint32_t cluster);
    Outcome        locate(Medium& b, Cursor& c, std::uint32_t& block);
    Outcome        space(Medium& b, std::uint32_t folder, int n, Cursor& from);
    struct Spare {                       // the first place in a folder that nobody uses; not found: where the folder ends
        bool   found = false;
        Cursor at;
    };
    Outcome        walk(Medium& b, const std::string& path, std::uint32_t& folder, std::string& last, int times = 1);
    Outcome        next(Medium& b, Cursor& c, Entry& e, Spare* spare);
    Outcome        search(Medium& b, std::uint32_t folder, const std::string& name, Entry& e, Spare* spare = nullptr);
    Outcome        opens(Medium& b, std::uint32_t folder, const std::string& name, Entry& e);
    Outcome        creates(Medium& b, std::uint32_t folder, const std::string& name, bool isFolder, Stamp now, Entry& e);
    Outcome        erases(Medium& b, const Entry& e);
    Outcome        enter(Medium& b, std::uint32_t folder, const std::string& name, const unsigned char* kept, Entry& e);
    Outcome        strike(Medium& b, const Entry& e);
    Outcome        moves(Medium& b, Opened& f);
    Cache&         cacheOf(Opened& f) { return manner_ == Manner::Simple ? window_ : f.own; }

    Manner        manner_;
    Type          type_ = Type::None;
    std::uint32_t start_ = 0, perCluster_ = 1, table_ = 0, tableBlocks_ = 0, root_ = 0, rootEntries_ = 0, rootCluster_ = 0, data_ = 0, clusters_ = 0, info_ = 0;
    std::uint32_t tables_ = 2, search_ = 2, free_ = Cache::kNone;
    bool          counted_ = false;      // the number of free clusters is another one
    Cache         window_;
};

// ---- What the lab itself does with a card ------------------------------------------------------------------------------------------
struct CardFile {
    std::string   path;                  // "folder/name"
    std::string   alias;                 // its name of eight letters and three, which is the one that an Arduino's SD library finds
    bool          folder = false;
    std::uint32_t size = 0;
    Stamp         changed;
};
// All that is on it, folder by folder; false: there is nothing that it could read.
bool    listCard(Medium& b, std::vector<CardFile>& all, size_t most = 2000);
bool    readCard(Medium& b, const std::string& path, std::string& bytes, size_t most = 64u << 20);
Outcome writeCard(Medium& b, const std::string& path, const std::string& bytes, Stamp now);  // with the folders that it needs
Outcome eraseCard(Medium& b, const std::string& path);      // a folder with all that is in it

}  // namespace ckt
