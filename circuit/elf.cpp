// =============================================================================
//  circuit/elf.cpp  -  reads what a compiler has made of a sketch
// =============================================================================
//  The compiler writes an ELF file: the machine code, and notes on it for debuggers
//  (DWARF). From these comes the text that avr.cpp runs: an Intel HEX file with some
//  more lines, that say where in the sketch each piece of the code belongs and what
//  variables there are:
//    ;l address line                      from here on it is this line (0: none of the sketch)
//    ;m flash ram                         so many bytes the program takes, and its variables
//    ;v name address type count           a variable. Its type: b a truth value, c a character, s and u whole numbers with and without
//                                         a sign, f with a point, p an address, each with its bytes; S a String; o an object of so many bytes
//  The file may be damaged or no such file at all: nothing is read beyond its end.
// =============================================================================
#include "runner.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace ckt {

namespace {

// Bytes that are read one after the other. What would lie beyond the end is 0.
struct Tape {
    const std::string* s;
    size_t             at, end;
    Tape(const std::string& file, size_t from, size_t size) : s(&file), at(std::min(from, file.size())), end(at + std::min(size, file.size() - at)) {}
    bool          more() const { return at < end; }
    std::uint32_t byte() { return at < end ? static_cast<unsigned char>((*s)[at++]) : 0u; }
    std::uint32_t two() { const std::uint32_t a = byte(); return a | byte() << 8; }
    std::uint32_t four() { const std::uint32_t a = two(); return a | two() << 16; }
    std::uint32_t whole() {  // of any length: seven bits in a byte
        std::uint32_t v = 0;
        for (int shift = 0; more(); shift += 7) {
            const std::uint32_t b = byte();
            if (shift < 32) v |= (b & 127) << shift;
            if (!(b & 128)) break;
        }
        return v;
    }
    std::int32_t signedWhole() {
        std::uint32_t v = 0, b = 0;
        int           shift = 0;
        while (more()) {
            b = byte();
            if (shift < 32) v |= (b & 127) << shift;
            shift += 7;
            if (!(b & 128)) break;
        }
        if (shift < 32 && (b & 64)) v |= ~0u << shift;
        return static_cast<std::int32_t>(v);
    }
    std::string text() {
        std::string t;
        while (more()) {
            const char c = static_cast<char>(byte());
            if (!c) break;
            t += c;
        }
        return t;
    }
    void skip(size_t n) { at += std::min(n, end - at); }
    Tape part(size_t n) const { return Tape(*s, at, std::min(n, end - at)); }
};

struct Section {
    size_t offset = 0, size = 0;
};

std::string lastName(const std::string& path) {
    const size_t k = path.find_last_of("/\\");
    std::string  n = k == std::string::npos ? path : path.substr(k + 1);
    for (char& c : n) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
    return n;
}

// ---- Which line each piece of the code comes from -----------------------------------------------------------------------------------------
struct LineTable {
    Tape                     code;
    std::vector<std::string> files;  // counted from 1
    std::uint32_t            shortest = 1, range = 1, first = 1;
    std::int32_t             base = 0;
    std::vector<int>         args;
};
// The head of a table, at 't'; gives where the next one begins.
LineTable tableAt(Tape& t) {
    const std::uint32_t size = t.four();
    Tape                all  = t.part(size);
    t.skip(size);
    const std::uint32_t version = all.two();
    const std::uint32_t head    = all.four();
    LineTable           r{all.part(all.end), {}, 1, 1, 1, 0, {}};
    r.code.skip(head);
    if (version < 2 || version > 4) return r.code.at = r.code.end, r;  // (later ones are built in another way)
    r.shortest = all.byte();
    if (version > 3) all.byte();
    all.byte();
    r.base  = static_cast<std::int8_t>(all.byte());
    r.range = std::max(1u, all.byte());
    r.first = std::max(1u, all.byte());
    for (std::uint32_t k = 1; k < r.first; ++k) r.args.push_back(static_cast<int>(all.byte()));
    while (all.more() && !all.text().empty()) {}
    while (all.more()) {
        const std::string name = all.text();
        if (name.empty()) break;
        for (int k = 0; k < 3; ++k) all.whole();
        r.files.push_back(lastName(name));
    }
    return r;
}
void readLines(LineTable t, const std::string& source, std::vector<std::pair<std::uint32_t, int>>& rows) {
    std::uint32_t at = 0, file = 1;
    std::int32_t  line = 1;
    const auto    row  = [&] { rows.emplace_back(at, file >= 1 && file <= t.files.size() && t.files[file - 1] == source ? std::max(line, 0) : 0); };
    while (t.code.more()) {
        const std::uint32_t what = t.code.byte();
        if (what >= t.first) {
            const std::uint32_t k = what - t.first;
            at += k / t.range * t.shortest, line += t.base + static_cast<std::int32_t>(k % t.range);
            row();
            continue;
        }
        switch (what) {
            case 0: {
                const std::uint32_t n = t.code.whole();
                Tape                x = t.code.part(n);
                t.code.skip(n);
                const std::uint32_t kind = x.byte();
                if (kind == 1) rows.emplace_back(at, 0), at = 0, file = 1, line = 1;
                else if (kind == 2) at = x.four();
                break;
            }
            case 1: row(); break;
            case 2: at += t.code.whole() * t.shortest; break;
            case 3: line = static_cast<std::int32_t>(static_cast<std::uint32_t>(line) + static_cast<std::uint32_t>(t.code.signedWhole())); break;
            case 4: file = t.code.whole(); break;
            case 8: at += (255 - t.first) / t.range * t.shortest; break;
            case 9: at += t.code.two(); break;
            default:
                for (int k = 0; k < t.args[what - 1]; ++k) t.code.whole();
        }
    }
}

// ---- What variables there are ----------------------------------------------------------------------------------------------------------------
struct Entry {  // of the debugger's notes: a variable, a type, a function
    std::uint32_t at = 0, tag = 0, type = 0, origin = 0, address = 0, size = 0, encoding = 0, count = 0, file = 0, up = 0;
    bool          placed = false;
    std::string   name;
    const std::vector<std::string>* files = nullptr;
};
struct Folded {  // a function whose code stands where it was called
    std::uint32_t from, to;
    int           line;  // of the call
};
class Notes {
public:
    Notes(const std::string& elf, const std::map<std::string, Section>& parts, const std::string& source)
        : elf_(elf), source_(source), info_(of(parts, ".debug_info")), kinds_(of(parts, ".debug_abbrev")), lines_(of(parts, ".debug_line")), texts_(of(parts, ".debug_str")), ranges_(of(parts, ".debug_ranges")) {
        for (Tape t(elf_, info_.offset, info_.size); t.more();) {
            const size_t        begins = t.at;
            const std::uint32_t size   = t.four();
            if (size == 0) continue;
            unit(t.part(size), static_cast<std::uint32_t>(begins - info_.offset));
            t.skip(size);
            if (all_.size() > 400000) break;
        }
        std::sort(all_.begin(), all_.end(), [](const Entry& a, const Entry& b) { return a.at < b.at; });
    }
    const std::vector<Folded>& folded() const { return folded_; }  // those that the source file calls, the outer ones first
    std::string                variables() const {
        std::string           out;
        std::vector<std::uint32_t> had;
        for (const Entry& e : all_) {
            if (e.tag != 0x34 || !e.placed || e.address < 0x800100 || e.address >= 0x800900) continue;
            const Entry* named = &e;  // (its name and its type may be noted elsewhere)
            for (int k = 0; k < 4 && named && named->name.empty(); ++k) named = find(named->origin);
            if (!named || named->name.empty()) continue;
            const std::uint32_t type = e.type ? e.type : named->type, file = e.file ? e.file : named->file;
            const auto*         files = e.file ? e.files : named->files;
            if (!files || file < 1 || file > files->size() || (*files)[file - 1] != source_) continue;
            if (std::find(had.begin(), had.end(), e.address) != had.end()) continue;
            had.push_back(e.address);
            std::string   code;
            std::uint32_t count = 1;
            if (!describe(type, code, count, 0)) continue;
            std::string name = named->name;
            for (const Entry* f = find(named->up); f; f = find(f->up))
                if (f->tag == 0x2e) {  // it is a static one of a function
                    const Entry* g = f;
                    for (int k = 0; k < 4 && g && g->name.empty(); ++k) g = find(g->origin);
                    if (g && !g->name.empty()) name += "@" + g->name;
                    break;
                }
            if (name.find_first_of(" \r\n") != std::string::npos) continue;
            char b[64];
            std::snprintf(b, sizeof b, " 0x%x ", static_cast<unsigned>(e.address & 0xffff));
            out += ";v " + name + b + code + " " + std::to_string(count) + "\n";
        }
        return out;
    }

private:
    struct Kind {
        std::uint32_t                                        tag = 0;
        bool                                                 children = false;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> fields;
    };
    static Section of(const std::map<std::string, Section>& parts, const char* name) {
        const auto k = parts.find(name);
        return k == parts.end() ? Section() : k->second;
    }
    const std::map<std::uint32_t, Kind>& kindsAt(std::uint32_t offset) {
        const auto [k, fresh] = kindsBy_.try_emplace(offset);
        if (fresh)
            for (Tape t(elf_, kinds_.offset + std::min<size_t>(offset, kinds_.size), kinds_.size - std::min<size_t>(offset, kinds_.size)); t.more();) {
                const std::uint32_t n = t.whole();
                if (n == 0) break;
                Kind& a    = k->second[n];
                a.tag      = t.whole();
                a.children = t.byte() != 0;
                a.fields.clear();
                while (t.more()) {
                    const std::uint32_t what = t.whole(), form = t.whole();
                    if (what == 0 && form == 0) break;
                    a.fields.emplace_back(what, form);
                }
            }
        return k->second;
    }
    const std::vector<std::string>* filesAt(std::uint32_t offset) {
        const auto [k, fresh] = filesBy_.try_emplace(offset);
        if (fresh) {
            Tape t(elf_, lines_.offset + std::min<size_t>(offset, lines_.size), lines_.size - std::min<size_t>(offset, lines_.size));
            k->second = tableAt(t).files;
        }
        return &k->second;
    }
    // One unit: what became of one source file.
    void unit(Tape t, std::uint32_t begins) {
        const std::uint32_t version = t.two();
        if (version < 2 || version > 4) return;
        const auto&         kinds = kindsAt(t.four());
        const std::uint32_t wide  = t.byte();
        const std::vector<std::string>* files = nullptr;
        std::vector<std::uint32_t>      above;
        std::uint32_t                   base = 0;
        while (t.more() && above.size() < 200) {
            Entry               e;
            std::uint32_t       low = 0, high = 0, pieces = 0, callFile = 0, callLine = 0;
            bool                hasPieces = false, length = false;
            const std::uint32_t n = (e.at = static_cast<std::uint32_t>(t.at - info_.offset), t.whole());
            if (n == 0) {
                if (above.empty()) break;
                above.pop_back();
                continue;
            }
            const auto k = kinds.find(n);
            if (k == kinds.end()) return;
            e.tag = k->second.tag, e.up = above.empty() ? 0 : above.back();
            for (auto [what, form] : k->second.fields) {
                if (form == 0x16) form = t.whole();
                std::uint32_t v = 0;
                std::string   s;
                size_t        block = 0;
                bool          within = false;  // it counts from the beginning of this unit
                switch (form) {
                    case 0x01: v = wide == 4 ? t.four() : wide == 2 ? t.two() : 0; if (wide != 4 && wide != 2) return; break;
                    case 0x0b: case 0x0c: v = t.byte(); break;
                    case 0x05: v = t.two(); break;
                    case 0x06: case 0x17: v = t.four(); break;
                    case 0x07: case 0x20: v = t.four(), t.four(); break;
                    case 0x08: s = t.text(); break;
                    case 0x0a: block = t.byte(); break;
                    case 0x03: block = t.two(); break;
                    case 0x04: block = t.four(); break;
                    case 0x09: case 0x18: block = t.whole(); break;
                    case 0x0d: v = static_cast<std::uint32_t>(t.signedWhole()); break;
                    case 0x0f: v = t.whole(); break;
                    case 0x0e: {
                        const std::uint32_t at = t.four();
                        if (what == 0x03 && at < texts_.size) s = Tape(elf_, texts_.offset + at, texts_.size - at).text();
                        break;
                    }
                    case 0x10: v = t.four(); break;
                    case 0x11: v = t.byte(), within = true; break;
                    case 0x12: v = t.two(), within = true; break;
                    case 0x13: v = t.four(), within = true; break;
                    case 0x15: v = t.whole(), within = true; break;
                    case 0x19: v = 1; break;
                    default: return;  // (nobody knows how long it is)
                }
                if (block) {
                    Tape x = t.part(block);
                    t.skip(block);
                    if (what == 0x02 && block == 5 && x.byte() == 3) e.address = x.four(), e.placed = true;
                    continue;
                }
                if (within) v += begins;
                switch (what) {
                    case 0x03: e.name = std::move(s); break;
                    case 0x0b: e.size = v; break;
                    case 0x10: files = filesAt(v); break;
                    case 0x11: low = v; break;
                    case 0x12: high = v, length = form != 0x01; break;
                    case 0x55: pieces = v, hasPieces = true; break;
                    case 0x58: callFile = v; break;
                    case 0x59: callLine = v; break;
                    case 0x2f: e.count = v + 1; break;
                    case 0x37: e.count = v; break;
                    case 0x31: case 0x47: e.origin = v; break;
                    case 0x3a: e.file = v; break;
                    case 0x3e: e.encoding = v; break;
                    case 0x49: e.type = v; break;
                    default: break;
                }
            }
            e.files = files;
            if (e.tag == 0x11) base = low;
            if (e.tag == 0x1d && files && callFile >= 1 && callFile <= files->size() && (*files)[callFile - 1] == source_ && folded_.size() < 100000) {
                if (!hasPieces) folded_.push_back({low, length ? low + high : high, static_cast<int>(callLine)});
                else
                    for (Tape p(elf_, ranges_.offset + std::min<size_t>(pieces, ranges_.size), ranges_.size - std::min<size_t>(pieces, ranges_.size)); p.more();) {
                        const std::uint32_t a = p.four(), b = p.four();
                        if (a == 0 && b == 0) break;
                        folded_.push_back({base + a, base + b, static_cast<int>(callLine)});
                    }
            }
            if (k->second.children) above.push_back(e.at);
            all_.push_back(std::move(e));
        }
    }
    const Entry* find(std::uint32_t at) const {
        if (!at) return nullptr;
        const auto k = std::lower_bound(all_.begin(), all_.end(), at, [](const Entry& e, std::uint32_t x) { return e.at < x; });
        return k != all_.end() && k->at == at ? &*k : nullptr;
    }
    bool describe(std::uint32_t type, std::string& code, std::uint32_t& count, int depth) const {
        const Entry* e = find(type);
        if (!e || depth > 12) return false;
        switch (e->tag) {
            case 0x16: case 0x26: case 0x35: return describe(e->type, code, count, depth + 1);  // typedef, const, volatile
            case 0x24: {
                const char* const letter = e->encoding == 2 ? "b" : e->encoding == 4 ? "f" : e->encoding == 5 ? "s" : e->encoding == 6 ? (e->name == "char" ? "c" : "s") : e->encoding == 8 && e->name == "char" ? "c" : "u";
                return code = letter + std::to_string(e->size), e->size == 1 || e->size == 2 || e->size == 4 || e->size == 8;
            }
            case 0x04: return code = "s" + std::to_string(e->size), e->size == 1 || e->size == 2 || e->size == 4;
            case 0x0f: case 0x10: return code = "p2", true;
            case 0x01: {
                for (auto k = std::upper_bound(all_.begin(), all_.end(), type, [](std::uint32_t x, const Entry& y) { return x < y.at; }); k != all_.end() && k->up == type; ++k)
                    if (k->tag == 0x21) count = static_cast<std::uint32_t>(std::min<std::uint64_t>(static_cast<std::uint64_t>(count) * std::max(1u, k->count), 4096));
                return describe(e->type, code, count, depth + 1);
            }
            case 0x02: case 0x13: case 0x17: return code = e->name == "String" && e->size == 6 ? "S6" : "o" + std::to_string(std::min(e->size, 4096u)), e->size > 0;
            default: return false;
        }
    }

    const std::string&                                    elf_;
    const std::string                                     source_;
    Section                                               info_, kinds_, lines_, texts_, ranges_;
    std::vector<Entry>                                    all_;
    std::vector<Folded>                                   folded_;
    std::map<std::uint32_t, std::map<std::uint32_t, Kind>> kindsBy_;
    std::map<std::uint32_t, std::vector<std::string>>     filesBy_;
};

}  // namespace

bool looksLikeElf(const std::string& file) { return file.compare(0, 4, "\x7f" "ELF") == 0; }

bool codeOfElf(const std::string& file, const std::string& sourceName, std::string& code, std::string& wrong) {
    const std::string source = lastName(sourceName);
    if (!looksLikeElf(file) || file.size() < 52) return wrong = "this is no program that a compiler has written (an ELF file)", false;
    Tape head(file, 4, 48);
    const std::uint32_t bits = head.byte(), order = head.byte();
    head.skip(10);
    head.two();
    if (const std::uint32_t machine = head.two(); bits != 1 || order != 1 || machine != 83) return wrong = "this program is made for another kind of chip, not for the ATmega328P of an Uno or a Nano", false;
    head.skip(8);
    const std::uint32_t segments = head.four(), sections = head.four();
    head.skip(6);
    const std::uint32_t segmentSize = head.two(), segmentCount = head.two(), sectionSize = head.two(), sectionCount = head.two(), names = head.two();
    // The machine code, and what the variables hold in the beginning: it lies behind the code.
    std::vector<int> flash;
    for (std::uint32_t k = 0; k < segmentCount; ++k) {
        Tape t(file, segments + static_cast<size_t>(k) * segmentSize, segmentSize);
        const std::uint32_t kind = t.four(), offset = t.four();
        t.four();
        const std::uint32_t at = t.four(), size = t.four();
        if (kind != 1 || size == 0 || at >= 0x810000) continue;  // (0x810000: what belongs into the EEPROM)
        if (static_cast<std::uint64_t>(at) + size > 32768 || static_cast<std::uint64_t>(offset) + size > file.size())
            return wrong = "this machine code is made for another chip: it does not fit into the 32 KB of an ATmega328P", false;
        if (flash.size() < at + size) flash.resize(at + size, -1);
        for (std::uint32_t i = 0; i < size; ++i) flash[at + i] = static_cast<unsigned char>(file[offset + i]);
    }
    if (flash.empty()) return wrong = "there is no machine code in this file", false;
    std::map<std::string, Section> parts;
    std::vector<std::pair<std::uint32_t, Section>> found;
    for (std::uint32_t k = 0; k < sectionCount; ++k) {
        Tape t(file, sections + static_cast<size_t>(k) * sectionSize, sectionSize);
        const std::uint32_t name = t.four(), type = t.four();
        t.skip(8);
        const std::uint32_t offset = t.four(), size = t.four();
        found.push_back({name, {std::min<size_t>(offset, file.size()), size}});
        if (type != 8) found.back().second.size = std::min<size_t>(size, file.size() - found.back().second.offset);  // (8: it has a size, but no bytes in the file)
    }
    if (names < found.size())
        for (const auto& [name, s] : found)
            if (name < found[names].second.size) parts[Tape(file, found[names].second.offset + name, found[names].second.size - name).text()] = s;

    std::vector<std::pair<std::uint32_t, int>> rows;
    const Section table = parts[".debug_line"];
    for (Tape t(file, table.offset, table.size); t.more();) readLines(tableAt(t), source, rows);
    std::stable_sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    // For each word of the code its line. Where it is a library's, but stands within the sketch: the line that calls it.
    const Notes      notes(file, parts, source);
    std::vector<int> line(flash.size() / 2 + 1, 0), called(line.size(), 0);
    size_t           done = 0;
    int              now  = 0;
    for (size_t k = 0; k < rows.size(); ++k) {
        const size_t at = std::min<size_t>(rows[k].first / 2, line.size());
        while (done < at) line[done++] = now;
        const bool again = k > 0 && rows[k - 1].first == rows[k].first;  // (of several for one place the last one counts, if it is not the end of another piece)
        if (!again || rows[k].second) now = rows[k].second;
    }
    for (const Folded& f : notes.folded())
        for (size_t at = f.from / 2; at < std::min<size_t>(f.to / 2, called.size()); ++at) called[at] = f.line;
    char b[80];
    std::snprintf(b, sizeof b, ";m %u %u\n", static_cast<unsigned>(flash.size()), static_cast<unsigned>(std::min<size_t>(parts[".data"].size + parts[".bss"].size + parts[".noinit"].size, 65535)));
    code = b + notes.variables();
    now  = 0;
    for (size_t at = 0; at < line.size(); ++at) {
        const int l = line[at] ? line[at] : called[at];
        if (l == now) continue;
        now = l;
        std::snprintf(b, sizeof b, ";l 0x%x %d\n", static_cast<unsigned>(at * 2), l);
        code += b;
    }
    for (size_t at = 0; at < flash.size(); at += 16) {
        const size_t n = std::min<size_t>(16, flash.size() - at);
        std::string  s;
        unsigned     sum = 0;
        const auto   put = [&](int v) { std::snprintf(b, sizeof b, "%02X", v & 255), s += b, sum += static_cast<unsigned>(v & 255); };
        put(static_cast<int>(n)), put(static_cast<int>(at >> 8)), put(static_cast<int>(at & 255)), put(0);
        for (size_t k = 0; k < n; ++k) put(flash[at + k]);
        put(static_cast<int>(256 - (sum & 255)));
        code += ":" + s + "\n";
    }
    code += ":00000001FF\n";
    return true;
}

}  // namespace ckt
