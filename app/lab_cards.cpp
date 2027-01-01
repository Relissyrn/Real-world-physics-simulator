// app/lab_cards.cpp - memory cards: what one looks like in its slot, a click that takes it out, and the files on it. What somebody puts
// there in the panel beside the sheet belongs to the circuit, and is saved with it. What programs write is on the card alone.
#include "lab_pen.hpp"

#include "../circuit/cards.hpp"

namespace dpapp {

namespace {

// Where the slot and the card are, in steps from the middle of the board; how far the card comes out.
constexpr float  kSlotX0 = -1.4f, kSlotX1 = 4.2f, kSlotH = 2.95f, kCardX0 = -0.5f, kCardX1 = 6.0f, kCardH = 2.4f, kOut = 2.8f;
constexpr size_t kCardMost = 64000000;  // bytes that somebody may put on it
constexpr float  kRowH = 22.0f;

std::string lower(std::string s) {
    for (char& c : s) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
    return s;
}
std::wstring nameIn(const std::string& path) { return fromUtf8(path.substr(path.rfind('/') + 1)); }

bool isLetters(const std::string& bytes) { return bytes.size() <= 300000 ? Lab::isText(bytes) : Lab::isText(bytes.substr(0, 300000)) && bytes.find('\0') == std::string::npos; }
// The editor gives it back just as it was, apart from what somebody has changed: no tabs, no letters that it does not know, and lines that all end alike.
bool isWritable(const std::string& bytes) {
    if (bytes.size() > 190000 || bytes.find('\t') != std::string::npos || toUtf8(fromUtf8(bytes)) != bytes) return false;
    size_t all = 0, both = 0, long_ = 0;
    for (size_t at = 0, end; (end = bytes.find('\n', at)) != std::string::npos; at = end + 1) ++all, both += end > 0 && bytes[end - 1] == '\r', long_ = std::max(long_, end - at);
    return long_ < 3900 && (both == 0 ? bytes.find('\r') == std::string::npos : both == all);
}

}  // namespace

// ---- On the sheet --------------------------------------------------------------------------------------------------------------------
// A click in the middle of a module that nobody has picked yet is there to pick it: then only the edge that sticks out counts.
bool Lab::cardAt(float x, float y, const ckt::Part& p, bool known) const {
    if (p.is != ckt::Is::SdCard) return false;
    const Point q = seenFrom(p, toSheet(x, y));
    return q.x >= (known ? kCardX0 : kSlotX1) && q.x <= kCardX1 + 0.3f + (p.get("card") > 0.5 ? 0.0f : kOut) && std::fabs(q.y) <= kCardH + 0.2f;
}
void Lab::swapCard(int part) {
    if (part < 0) return;
    ckt::Part& p = sheet_.parts[static_cast<size_t>(part)];
    p.put("card", p.get("card") > 0.5 ? 0.0 : 1.0);
    values();
}

void Lab::drawMemoryCard(const Pen& pen, const ckt::Part& p, const ckt::Device* d, bool on, float alpha) {
    auto         paint = [&](uint32_t rgb, float strength = 1.0f) { return hex(rgb, strength * alpha); };
    const bool   in = p.get("card") > 0.5, touched = d && !pen.tiny && !pen.ghost && !held() && under_.what == Under::Part && under_.id == p.id && cardAt(a_.mouseX_, a_.mouseY_, p, picked_ == std::set<int>{p.id});
    const int    board = static_cast<int>(p.get("board"));
    const float  x0 = kCardX0 + (in ? 0.0f : kOut), x1 = kCardX1 + (in ? 0.0f : kOut), h = kCardH;
    const Colour soft = paint(0xFFFFFF, 0.62f), amber = paint(0xFFC14D, 0.95f), dark = paint(0x14171B), metal = paint(0xC3CAD1), rim = paint(0x7B8590), gold = paint(0xD0A85C);
    if (!pen.tiny && board < 2) {  // a regulator, and the chip that makes 3.3 V of 5 V
        for (float x : {-1.0f, -0.4f, 0.2f}) pen.line(x, -3.9f, x, -3.45f, metal, 1.6f);
        pen.box(-1.35f, -5.3f, 0.55f, -3.85f, 1.0f, dark, paint(0x000000, 0.5f), 1.0f);
        for (int i = 0; i < 5; ++i) pen.line(1.95f + 0.52f * static_cast<float>(i), -5.45f, 1.95f + 0.52f * static_cast<float>(i), -3.55f, metal, 1.2f);
        pen.box(1.6f, -5.15f, 4.4f, -3.85f, 1.0f, dark, paint(0x000000, 0.5f), 1.0f);
        pen.label(board == 0 ? L"125A" : L"4050", 3.0f, -4.5f, 0, kFontPin, paint(0xC4CBD3, 0.85f));
    }
    // The slot with its contacts, the card in it, and the metal that holds it.
    pen.box(kSlotX0, -kSlotH, kSlotX1, kSlotH, 1.5f, dark, rim, 1.0f);
    for (int i = 0; i < 8; ++i) pen.line(kSlotX0 + 0.45f, -1.9f + 0.54f * static_cast<float>(i), kSlotX0 + 1.6f, -1.9f + 0.54f * static_cast<float>(i), gold, 1.5f);
    pen.shape({{x0, -h + 0.95f}, {x0 + 0.55f, -h + 0.4f}, {x0 + 2.9f, -h + 0.4f}, {x0 + 3.3f, -h}, {x1, -h}, {x1, h}, {x0, h}}, paint(0x1A1D22), touched ? paint(theme::kAccent) : paint(0x59636E), touched ? 1.8f : 1.0f);
    pen.line(x1 - 0.45f, -h + 0.5f, x1 - 0.45f, h - 0.5f, paint(touched ? 0xC9D1D9 : 0x6B747F), 1.5f);
    if (!pen.tiny) {
        const ckt::Field&  f = p.kind().fields[static_cast<size_t>(p.kind().field("size"))];
        const std::wstring sizes = fromUtf8(f.choices);
        size_t             from = 0;
        for (int i = 0; i < static_cast<int>(p.get("size")); ++i) from = sizes.find(L'|', from) + 1;
        pen.label(sizes.substr(from, std::min(sizes.find(L'|', from), sizes.size()) - from), x0 + 3.1f, -0.45f, 0, kFontKey, paint(0xFFFFFF, 0.95f));
        pen.label(L"microSD", x0 + 3.1f, 0.95f, 0, kFontPin, soft);
    }
    for (float side : {-1.0f, 1.0f}) pen.box(kSlotX0, side * kSlotH - 0.3f, kSlotX1, side * kSlotH + 0.3f, 1.0f, metal, rim, 0.8f);
    pen.box(kSlotX0 - 0.3f, -kSlotH - 0.3f, kSlotX0 + 0.25f, kSlotH + 0.3f, 1.0f, metal, rim, 0.8f);
    if (pen.tiny) return;
    pen.label(board == 0 ? L"for 5 V" : board == 1 ? L"3.3 and 5 V" : L"3.3 V only", -1.6f, 4.6f, 1, kFontPin, soft);
    if (!d) return;
    if (!on) pen.label(L"no power", 7.6f, 4.6f, -1, kFontPin, amber);
    else if (!in) pen.label(L"no card", 7.6f, 4.6f, -1, kFontPin, amber);
}

// ---- What is on it ---------------------------------------------------------------------------------------------------------------------
// It is looked at again when something has been written there, but so seldom that it takes no more than a twentieth of the time.
const Lab::CardSeen& Lab::onCard(const ckt::Part& p, int live) {
    CardSeen&      c = cardSeen_;
    ckt::CardLook  seen;
    const bool     there   = live >= 0 && ckt::lookAtCard(live_.device(live), seen);
    const void*    store   = there ? seen.store.get() : nullptr;
    const unsigned changes = there ? seen.store->changes : 0;
    const bool     other   = c.part != p.id || c.store != store || c.files != p.files, again = other || (c.changes != changes && now_ >= c.at + c.rest);
    if (again) {
        const double since = nowSeconds();
        c.part = p.id, c.store = store, c.changes = changes, c.files = p.files, c.at = now_, c.count = 0, c.bytes = 0.0, c.legible = true, ++c.version;
        std::vector<ckt::CardFile> all;
        if (there) {
            c.legible = ckt::listCard(*seen.store, all);
        } else {  // (it does not work yet: what will be on it)
            std::set<std::string> folders;
            for (const auto& [path, bytes] : p.files.all()) {
                for (size_t k = path.find('/'); k != std::string::npos; k = path.find('/', k + 1))
                    if (folders.insert(path.substr(0, k)).second) all.push_back({path.substr(0, k), path.substr(0, k), true, 0, {}});
                all.push_back({path, path, false, static_cast<std::uint32_t>(bytes->size()), {}});
            }
        }
        // By folders: first those that are in it, then its files, by their names.
        std::map<std::string, std::vector<const ckt::CardFile*>> in;
        for (const ckt::CardFile& f : all) in[f.path.find('/') == std::string::npos ? "" : f.path.substr(0, f.path.rfind('/'))].push_back(&f);
        for (auto& [folder, files] : in)
            std::sort(files.begin(), files.end(), [](const ckt::CardFile* a, const ckt::CardFile* b) { return a->folder != b->folder ? a->folder : lower(a->path) < lower(b->path); });
        c.all.clear();
        const std::function<int(const std::string&, int)> list = [&](const std::string& folder, int deep) {
            int        count = 0;
            const auto files = in.find(folder);
            if (files == in.end() || deep > 20) return count;
            for (const ckt::CardFile* f : files->second) {
                const std::string* const mine = f->folder ? nullptr : p.files.find(f->path);
                std::string              is;
                const bool               own = mine && mine->size() == f->size && (!there || (ckt::readCard(*seen.store, f->path, is) && is == *mine));
                const size_t             at  = c.all.size();
                c.all.push_back({f->path, f->alias, f->folder, own, deep, 0, f->size});
                if (f->folder) c.all[at].many = list(f->path, deep + 1), count += c.all[at].many;
                else ++count, ++c.count, c.bytes += f->size;
            }
            return count;
        };
        list("", 0);
        c.rest = std::clamp(20.0 * (nowSeconds() - since), 0.2, 4.0);
    }
    // The file that is open, if a program has written it. One of the circuit's own that a program has changed becomes one.
    if (again && codeFor_ == p.id && !codeFile_.empty() && cardLands_ == 0.0 && !codeFocus_)
        for (const OnCard& f : c.all)
            if (f.path == codeFile_ && !f.own) writtenFile_ = codeFile_, codeFile_.clear();
    if (!writtenFile_.empty() && codeFor_ == p.id && (again || c.open != writtenFile_)) {
        c.open = writtenFile_, ++c.version;
        if (!there || !ckt::readCard(*seen.store, c.open, c.text)) writtenFile_.clear(), c.open.clear(), c.text.clear();
    }
    return c;
}

// ---- The list ------------------------------------------------------------------------------------------------------------------------------
void Lab::drawCardFiles(const ckt::Part& p, int live, float& y) {
    const int       id = p.id;
    const CardSeen& c  = onCard(p, live);
    const bool      in = p.get("card") > 0.5;
    ckt::CardLook   seen;
    button(boxOf(sideX_, y, 96.0f, 27.0f), {wCard, -1, 3}, in ? L"Take it out" : L"Put it in", !in, [this, id] { swapCard(sheet_.part(id)); },
           in ? L"Out of its slot, whatever a program is doing with it. A click on the card itself does that too." : L"Into its slot. A click on the card itself does that too.");
    if (const ckt::Device* const d = live >= 0 ? live_.device(live) : nullptr; d && ckt::lookAtCard(d, seen) && !d->burnt) {
        const ckt::Listener* const chip = dynamic_cast<const ckt::Listener*>(d);
        const wchar_t* const       says = !in ? L"lies beside its slot" : chip && !chip->ready() ? L"no power" : seen.ready ? L"awake" : seen.awake ? L"is waking up" : L"nobody has called it yet";
        write(steady({wCard, id, 5}, [&] { return std::wstring(says); }), boxOf(sideX_ + 108.0f, y, sideW_, 27.0f), kFontSmall, hex(in && chip && !chip->ready() ? theme::kWarn : theme::kMuted));
    }
    y += 38.0f;

    section(L"ON THE CARD", y);
    if (c.legible && c.count) write(wfmt(L"%u file%ls, ", static_cast<unsigned>(c.count), c.count == 1 ? L"" : L"s") + sizeText(static_cast<size_t>(c.bytes)), {sideX_, y - 26.0f, sideX_ + sideW_, y - 8.0f}, kFontSmallRight, hex(theme::kFaint));
    if (!c.legible) {
        const bool bare = p.get("format") > 1.5;
        y = paragraph(bare ? L"It is not formatted: there is no file system that a program could find a file in." : L"It has exFAT, as cards of this size are sold. The libraries of these boards cannot read that.", sideX_, y, sideW_, kFontSmall, hex(theme::kMuted)) + 6.0f;
        button(boxOf(sideX_, y, 160.0f, 27.0f), {wCard, -1, 4}, L"Format it with FAT32", false, [this, id] {
            const int i = sheet_.part(id);
            if (i < 0) return;
            before(L"formatting the card");
            sheet_.parts[static_cast<size_t>(i)].put("format", 1.0);
            values();
        }, L"As you would do it on your computer, before you put it into the slot.");
        y += 40.0f;
        return;
    }
    // A row for each file, and for each folder; what is in a folder comes when it is open.
    const float right = sideX_ + sideW_ + 4.0f;
    std::string shut;
    bool        others = false;
    for (size_t k = 0; k < c.all.size(); ++k) {
        const OnCard& f = c.all[k];
        others = others || (!f.folder && !f.own);
        if (!shut.empty() && f.path.compare(0, shut.size(), shut) == 0) continue;
        shut.clear();
        const bool open = f.folder && cardOpen_.count(f.path);
        if (f.folder && !open) shut = f.path + "/";
        if (y > side_.bottom + 40.0f) {  // (nobody sees it)
            y += kRowH;
            continue;
        }
        const Id  me{wCard, static_cast<int>(k), 0}, off{wCard, static_cast<int>(k), 1};
        const Box r = boxOf(sideX_ - 6.0f, y, sideW_ + 12.0f, kRowH);
        Hot&      h = hot(r, me, [this, f] { openOnCard(f); });
        if (f.folder) {
            h.tip = wfmt(L"A folder with %d file%ls.", f.many, f.many == 1 ? L"" : L"s");
        } else {
            h.tip = f.own ? L"It belongs to the circuit, and is saved with it. Click to look at it or to change it." : L"A program has written it. It is on this card alone until you keep it or save it. Click to look at it.";
            if (lower(f.alias) != lower(f.path.substr(f.path.rfind('/') + 1))) h.tip += L"\nThe SD library of an Arduino Uno or Nano finds it as " + fromUtf8(f.alias) + L".";
        }
        const bool here = over(me) || over(off);
        if (here) round(r, 5.0f, hex(theme::kInk, 0.05f));
        const float x = sideX_ + 14.0f * static_cast<float>(f.deep);
        if (f.folder) {
            drawIcon(open ? Icon::Down : Icon::Right, x + 4.0f, y + 11.0f, hex(theme::kMuted));
        } else if (f.own) {  // a sheet of paper
            scratch_ = {{x + 0.5f, y + 5.0f}, {x + 5.5f, y + 5.0f}, {x + 8.5f, y + 8.0f}, {x + 8.5f, y + 17.0f}, {x + 0.5f, y + 17.0f}, {x + 0.5f, y + 5.0f}};
            a_.polyline(scratch_, hex(theme::kMuted), 1.1f, a_.roundStroke_);
        } else {
            write(L"\u270E", boxOf(x - 1.0f, y, 16.0f, kRowH), kFontSmall, hex(theme::kAccent));
        }
        const std::wstring much = f.folder ? wfmt(L"%d file%ls", f.many, f.many == 1 ? L"" : L"s") : sizeText(f.size);
        const float        end  = right - 22.0f - widthOf(much, kFontSmall);
        write(much, {end - 20.0f, y, right - 22.0f, y + kRowH}, kFontSmallRight, hex(theme::kFaint));
        write(cut(nameIn(f.path), end - x - 24.0f, kFontBody), {x + 15.0f, y, end, y + kRowH}, kFontBody, hex(theme::kText));
        Hot& gone = hot(boxOf(right - 18.0f, y + 1.0f, 18.0f, 20.0f), off, [this, id, path = f.path] { removeFromCard(id, path); });
        gone.tip  = f.folder ? L"Erases the folder, with all that is in it." : f.own ? L"Erases it. Ctrl+Z brings it back." : L"Erases it. A program has written it, so nothing brings it back.";
        if (here) drawIcon(Icon::Close, right - 9.0f, y + 11.0f, hex(over(off) ? theme::kText : theme::kFaint));
        y += kRowH;
    }
    if (c.all.empty()) y = paragraph(L"Nothing is on it. Drop files or whole folders on it, or write a file here.", sideX_, y, sideW_, kFontSmall, hex(theme::kFaint)) + 4.0f;
    y += 4.0f;
    if (const Id line_{wCard, id, 6}; edit_ && edit_->id == line_) {
        drawEdit(boxOf(sideX_, y, sideW_, 25.0f), kFontBody);
        y += 31.0f;
    }
    float x = sideX_;
    x += chip(x, y, {wCard, -1, 0}, L"+ File", false, [this, id] { putOnCard(id, askFiles(L"Files for the memory card")); }, L"Copies files from your computer. You can also drop them on the card, or whole folders.") + 4.0f;
    x += chip(x, y, {wCard, -1, 1}, L"+ New", false, [this, id] { newOnCard(id); }, L"A new file: type its name, then write it here. \"folder/name\" puts it into a folder.") + 4.0f;
    if (others) chip(x, y, {wCard, -1, 2}, L"Keep all", false, [this, id] { keepFromCard(id); }, L"What programs have written becomes part of the circuit as it is now, and is saved with it.");
    y += 36.0f;
}

void Lab::openOnCard(const OnCard& f) {
    if (f.folder) {
        if (!cardOpen_.erase(f.path)) cardOpen_.insert(f.path);
        return;
    }
    showFile(f.own ? f.path : "");
    if (!f.own) writtenFile_ = f.path, writtenScroll_ = writtenSide_ = 0.0f, codeFocus_ = false;
}

// A name that somebody has typed: may there be such a file?
static bool nameOnCard(const std::wstring& typed, const std::vector<std::string>& taken, std::string& path, std::wstring& why) {
    path = toUtf8(typed);
    std::replace(path.begin(), path.end(), '\\', '/');
    while (!path.empty() && (path.front() == '/' || path.front() == ' ')) path.erase(0, 1);
    while (!path.empty() && path.back() == ' ') path.pop_back();
    for (size_t at = 0, end; at <= path.size(); at = end + 1) {
        end = std::min(path.find('/', at), path.size());
        if (!ckt::Volume::legal(path.substr(at, end - at), ckt::Volume::Manner::Full)) return why = L"A file cannot have this name", false;
    }
    for (const std::string& t : taken)
        if (lower(t) == lower(path) || lower(path).compare(0, t.size() + 1, lower(t) + "/") == 0) return why = fromUtf8(t) + L" is there already", false;
    return true;
}

void Lab::newOnCard(int id) {
    beginEdit({wCard, id, 6}, L"", [this, id](const std::wstring& t) {
        const int i = sheet_.part(id);
        if (i < 0 || t.find_first_not_of(L' ') == std::wstring::npos) return true;
        std::vector<std::string> taken;
        for (const OnCard& f : cardSeen_.all)
            if (!f.folder) taken.push_back(f.path);
        std::string  path;
        std::wstring why;
        if (!nameOnCard(t, taken, path, why)) return a_.showNotice(why, true), false;
        before(L"a new file");
        sheet_.parts[static_cast<size_t>(i)].files.put(path, "");
        values();
        showFile(path, 0);
        return true;
    });
}

bool Lab::putOnCard(int id, const std::vector<std::wstring>& paths) {
    const int i = sheet_.part(id);
    if (i < 0 || paths.empty()) return false;
    ckt::Files   all;
    const size_t has = sheet_.parts[static_cast<size_t>(i)].files.bytes();
    for (const std::wstring& path : paths) {
        const std::wstring name = fileNameOf(path);
        const auto         no   = [&](const wchar_t* why) { return a_.showNotice(name + L": " + why, true), false; };
        std::string        bytes;
        if (isFolder(path)) {
            if (!gather(path, toUtf8(name) + "/", all, kCardMost, true)) return no(L"there is too much in this folder: 300 files and 64 MB can be put on a card here");
        } else {
            if (!readFile(path, bytes)) return no(L"it could not be opened");
            all.put(toUtf8(name), std::move(bytes));
        }
        if (has + all.bytes() > kCardMost) return no(L"that is too much: 64 MB can be put on a card here");
    }
    const std::wstring name = fileNameOf(paths.front());
    if (all.all().empty()) return a_.showNotice(name + L": there is nothing in this folder", true), false;
    before(paths.size() == 1 ? name : wfmt(L"%u files", static_cast<unsigned>(paths.size())));
    ckt::Part& p = sheet_.parts[static_cast<size_t>(i)];
    for (const auto& [path, bytes] : all.all()) p.files.put(path, *bytes);
    picked_ = {id};
    showFile("");
    values();
    a_.showNotice((paths.size() == 1 ? name + L" is" : wfmt(L"%u files are", static_cast<unsigned>(all.all().size()))) + L" on the card in " + fromUtf8(p.name) + L" now");
    return true;
}

void Lab::removeFromCard(int id, const std::string& path) {
    const int i = sheet_.part(id);
    if (i < 0) return;
    const std::string        gone = path;  // (the list that it came from is made anew)
    std::vector<std::string> mine;
    for (const auto& f : sheet_.parts[static_cast<size_t>(i)].files.all())
        if (f.first == gone || f.first.compare(0, gone.size() + 1, gone + "/") == 0) mine.push_back(f.first);
    if (!mine.empty()) before(L"erasing " + nameIn(gone));
    for (const std::string& f : mine) sheet_.parts[static_cast<size_t>(i)].files.erase(f);
    showFile("");
    values();
    live_.eraseOnCard(livePart(id), gone);  // (what a program has written there; a folder that is empty now)
}

void Lab::keepFromCard(int id) {
    const int     i = sheet_.part(id);
    ckt::CardLook seen;
    if (i < 0 || !ckt::lookAtCard(live_.device(livePart(id)), seen)) return;
    ckt::Part& p = sheet_.parts[static_cast<size_t>(i)];
    ckt::Files all = p.files;
    for (const OnCard& f : cardSeen_.all) {
        std::string bytes;
        if (f.folder || f.own || !ckt::readCard(*seen.store, f.path, bytes)) continue;
        if (all.bytes() + bytes.size() > kCardMost) return a_.showNotice(L"That is too much: 64 MB can be kept with a circuit", true);
        all.put(f.path, std::move(bytes));
    }
    before(L"keeping what is on the card");
    p.files = std::move(all);
    values();
}

// ---- One file ------------------------------------------------------------------------------------------------------------------------------
void Lab::drawCardFile(const ckt::Part& p, int live, float& y) {
    const int                id      = p.id;
    const bool               written = !writtenFile_.empty();
    const std::string        path    = written ? writtenFile_ : codeFile_;
    const std::string* const mine    = written ? nullptr : p.files.find(path);
    const std::string&       bytes   = mine ? *mine : cardSeen_.text;
    const float              bottom  = side_.bottom - 12.0f;
    // Back to the list, and what can be done with the file.
    const Id           back{wCard, -2, 0};
    const std::wstring all = L"All files of " + fromUtf8(p.name);
    const Box          b   = boxOf(sideX_ - 6.0f, y, widthOf(all, kFontBody) + 30.0f, 26.0f);
    hot(b, back, [this] { showFile(""); }).tip = L"Back to what is on the card.";
    if (over(back)) round(b, 5.0f, hex(theme::kInk, down(back) ? 0.12f : 0.07f));
    drawIcon(Icon::Left, sideX_ + 2.0f, y + 13.0f, hex(theme::kMuted));
    write(all, {sideX_ + 13.0f, y, b.right, y + 26.0f}, kFontBody, hex(over(back) ? theme::kText : theme::kMuted));
    y += 32.0f;
    float      x   = sideX_ + sideW_;
    const auto act = [&](int k, const wchar_t* label, std::function<void()> does, const wchar_t* tip) {
        const float w = widthOf(label, kFontSmall) + 22.0f;
        x -= w;
        button(boxOf(x, y, w, 25.0f), {wCard, -2, k}, label, false, std::move(does), tip);
        x -= 6.0f;
    };
    act(1, L"Save as\u2026", [this, path, text = bytes] { saveWritten(path, text); }, L"Copies it to your computer.");
    if (written)
        act(2, L"Keep", [this, id, path, text = bytes] {
            const int i = sheet_.part(id);
            if (i < 0) return;
            before(L"keeping " + nameIn(path));
            sheet_.parts[static_cast<size_t>(i)].files.put(path, text);
            values();
            showFile(path);
        }, L"Makes it part of the circuit as it is now, so that it is saved with it and can be changed here.");
    act(3, L"Erase", [this, id, path] { removeFromCard(id, path); }, written ? L"Erases it from the card. A program has written it, so nothing brings it back." : L"Erases it from the card. Ctrl+Z brings it back.");
    const Box name = {sideX_ - 6.0f, y, x, y + 25.0f};
    if (mine) {
        line(name, {wCard, id, 7}, fromUtf8(path), kFontKey, hex(theme::kText), [this, id, path](const std::wstring& t) {
            const int                i = sheet_.part(id);
            std::vector<std::string> taken;
            std::string              to;
            std::wstring             why;
            if (i < 0 || toUtf8(t) == path) return true;
            for (const OnCard& f : cardSeen_.all)
                if (!f.folder && f.path != path) taken.push_back(f.path);
            if (!nameOnCard(t, taken, to, why)) return a_.showNotice(why, true), false;
            ckt::Files&       files = sheet_.parts[static_cast<size_t>(i)].files;
            const std::string was   = files.find(path) ? *files.find(path) : "";
            before(L"the name");
            files.erase(path), files.put(to, was);
            values();
            showFile(to);
            return true;
        }, L"Its name: click to write another.");
    } else {
        write(cut(fromUtf8(path), std::max(20.0f, x - sideX_ - 6.0f), kFontKey), {sideX_, y, x, y + 25.0f}, kFontKey, hex(theme::kText));
    }
    y += 29.0f;
    write(sizeText(bytes.size()) + (written ? L", written by a program" : L""), boxOf(sideX_, y, sideW_, 17.0f), kFontSmall, hex(theme::kMuted));
    y += 22.0f;
    const Box r = {sideX_, y, sideX_ + sideW_, bottom};
    if (written && bytes.empty()) paragraph(L"Nothing is in it yet. What a program writes is on the card for certain when it has called flush() or close().", sideX_, y + 4.0f, sideW_, kFontSmall, hex(theme::kMuted));
    else if (drawCardPicture(r, path, bytes, written ? cardSeen_.version : 0)) {}
    else if (!isLetters(bytes)) drawData(r, path, bytes);
    else if (mine && isWritable(bytes)) drawCode(r, p, live);
    else drawLines(r, path, bytes, written ? cardSeen_.version : 0);
    y = bottom;
}

// As large as it fits, and each dot of a small one as a square of the screen's dots.
bool Lab::drawCardPicture(const Box& r, const std::string& name, const std::string& bytes, unsigned changes) {
    const std::string kind = ckt::pictureKind(bytes);
    if (kind.empty()) return false;
    const std::string of = name + "|" + std::to_string(changes) + "|" + std::to_string(bytes.size()) + "|" + std::to_string(reinterpret_cast<size_t>(bytes.data()));
    if (cardPictureOf_ != of) {
        std::string why;
        cardPictureOf_ = of, cardImage_ = ckt::Picture(), cardPicture_.cell = 0;
        if (!ckt::readPicture(bytes, cardImage_, why)) cardImage_ = ckt::Picture();
        cardSize_ = {cardImage_.w, cardImage_.h};
        if (const int by = (std::max(cardImage_.w, cardImage_.h) + 2047) / 2048; by > 1) cardImage_ = ckt::reduced(cardImage_, by);
    }
    const int w = cardImage_.w, h = cardImage_.h;
    if (w <= 0 || h <= 0) return false;
    const float dots = a_.dpi_ / 96.0f, room = r.right - r.left - 2.0f, high = r.bottom - r.top - 26.0f, by = std::min(room / static_cast<float>(w), high / static_cast<float>(h));
    if (by <= 0.0f) return true;
    const int cell = std::clamp(static_cast<int>(by * dots), 1, std::max(1, 2400 / std::max(w, h)));
    if (!cardPicture_.bitmap || cardPicture_.cell != cell) {
        ckt::Picture large(w * cell, h * cell, 3);
        const ckt::Picture from = ckt::withEach(cardImage_, 3);
        for (int v = 0; v < h * cell; ++v) {
            const unsigned char* in = from.row(v / cell);
            unsigned char*       to = large.row(v);
            for (int u = 0; u < w; ++u, in += 3)
                for (int k = 0; k < cell; ++k, to += 3) to[0] = in[0], to[1] = in[1], to[2] = in[2];
        }
        if (!keepPicture(cardPicture_, large)) return false;
        cardPicture_.cell = cell;
    }
    const float scale = std::min(static_cast<float>(cell) / dots, by), wide = static_cast<float>(w) * scale, tall = static_cast<float>(h) * scale;
    const float x = std::round((r.left + 0.5f * (r.right - r.left - wide)) * dots) / dots, y = std::round((r.top + 1.0f) * dots) / dots;
    a_.image(cardPicture_.bitmap, {x, y, x + wide, y + tall}, cardPicture_.version, 1.0f);
    edge({x - 0.5f, y - 0.5f, x + wide + 0.5f, y + tall + 0.5f}, 0.0f, hex(theme::kLine));
    write(wfmt(L"%d \u00D7 %d dots, ", cardSize_.first, cardSize_.second) + fromUtf8(kind), {r.left, y + tall + 5.0f, r.right, y + tall + 23.0f}, kFontSmall, hex(theme::kMuted));
    return true;
}

}  // namespace dpapp
