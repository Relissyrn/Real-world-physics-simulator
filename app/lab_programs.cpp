// app/lab_programs.cpp - the circuit lab: how the programs of its computers come into being. From files, and by the Arduino IDE's compiler.
#include "lab.hpp"

#include "../circuit/runner.hpp"

namespace dpapp {

namespace {

// Without a mark of its order of bytes, and with lines that end as they do here.
std::string plain(const std::string& bytes) {
    std::string t;
    t.reserve(bytes.size());
    for (size_t i = bytes.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0; i < bytes.size(); ++i)
        if (bytes[i] != '\r' && bytes[i] != '\0') t += bytes[i];
    return t;
}

constexpr float  kLineH     = 17.0f;
constexpr size_t kMostFiles = 300;  // of a folder

// What is in a folder: nothing that is hidden, and nothing that Python has written for itself.
struct Entry {
    std::wstring name;
    bool         folder = false;
    size_t       size   = 0;
};
std::vector<Entry> entriesIn(const std::wstring& folder) {
    std::vector<Entry> all;
    WIN32_FIND_DATAW   f{};
    const HANDLE       h = FindFirstFileW((folder + L"\\*").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return all;
    do {
        if (f.cFileName[0] == L'.' || (f.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) || std::wcscmp(f.cFileName, L"__pycache__") == 0) continue;
        all.push_back({f.cFileName, (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, f.nFileSizeHigh ? SIZE_MAX / 4 : static_cast<size_t>(f.nFileSizeLow)});
    } while (FindNextFileW(h, &f));
    FindClose(h);
    return all;
}
bool isPython(const std::string& name) { return name.size() > 3 && name.compare(name.size() - 3, 3, ".py") == 0; }
// The modules that a program in Python imports, if they lie beside it: helper.py, or a folder of that name.
void modules(const std::wstring& folder, const std::string& itself, ckt::Part& q, size_t most) {
    std::vector<std::string> texts = {q.text};
    std::set<std::string>    seen  = {itself.substr(0, itself.rfind('.'))};
    for (size_t k = 0; k < texts.size(); ++k)
        for (const std::string& m : ckt::importsOf(texts[k])) {
            const std::string  top = m.substr(0, m.find('.'));
            const std::wstring at  = folder + L"\\" + fromUtf8(top);
            std::string        bytes;
            ckt::Files         more;
            if (top.empty() || !seen.insert(top).second) continue;
            if (isFile(at + L".py") && !isFile(at + L"\\__init__.py")) {
                if (readFile(at + L".py", bytes)) more.put(top + ".py", plain(bytes));
            } else if (!isFolder(at) || !gather(at, top + "/", more, most) || std::none_of(more.all().begin(), more.all().end(), [](const auto& f) { return isPython(f.first); })) {
                continue;
            }
            if (q.files.bytes() + more.bytes() > most) continue;
            for (const auto& [name, text] : more.all()) {
                q.files.put(name, *text);
                if (isPython(name)) texts.push_back(*text);
            }
        }
}

}  // namespace

// All that is in a folder, and in the folders in it: "folder/name".
bool gather(const std::wstring& folder, const std::string& front, ckt::Files& to, size_t most, bool raw, int deep) {
    for (const Entry& e : entriesIn(folder)) {
        const std::wstring at = folder + L"\\" + e.name;
        if (e.folder) {
            if (deep < 6 && !gather(at, front + toUtf8(e.name) + "/", to, most, raw, deep + 1)) return false;
            continue;
        }
        std::string bytes;
        if (to.all().size() >= kMostFiles || to.bytes() + e.size > most) return false;
        if (readFile(at, bytes)) to.put(front + toUtf8(e.name), !raw && Lab::isText(bytes) ? plain(bytes) : std::move(bytes));
    }
    return true;
}

// ---- Running one -----------------------------------------------------------------------------------------------------------------
void Lab::runProgram(int id, bool agreed) {
    const int i = sheet_.part(id);
    if (i < 0) return;
    refused_.erase(id);
    builder_.forget(id);
    bringCode();
    live_.update(sheet_);
    consoleScroll_ = 0.0f;
    paused_        = false;
    reviewAt_      = 0.0;
    const ckt::Part& p = sheet_.parts[static_cast<size_t>(i)];
    if (ckt::lacksCode(p)) return build(p, false);  // (what it has goes on until then)
    if (agreed && ckt::runsOutside(p)) door_.allow(p.text, p.files);
    live_.program(id);
}

// ---- This computer's own Python ------------------------------------------------------------------------------------------------------
void Lab::realPython(int id, bool on) {
    const int i = sheet_.part(id);
    if (i < 0 || ckt::runsOutside(sheet_.parts[static_cast<size_t>(i)]) == on) return;
    if (on && PythonDoor::python().empty()) return a_.showNotice(L"There is no Python on this computer. It is free, from python.org", true);
    before(on ? L"your computer\u2019s Python" : L"the lab\u2019s Python");
    sheet_.parts[static_cast<size_t>(i)].put("chip", on ? 1.0 : 0.0);
    values();
    runProgram(id, false);
}
// What runs there has the rights of whoever sits here. A circuit that came from somebody else must not start anything by itself.
bool Lab::asks(const ckt::Part& p) const {
    const ckt::Computer* c = live_.computer(live_.sheet().part(p.id));
    return ckt::runsOutside(p) && c && c->asks();
}

// ---- Machine code ----------------------------------------------------------------------------------------------------------------
void Lab::machineCode(int id, bool on) {
    const int i = sheet_.part(id);
    if (i < 0) return;
    ckt::Part& p = sheet_.parts[static_cast<size_t>(i)];
    refused_.erase(id);
    builder_.forget(id);
    if (ckt::runsCode(p) == on) return;
    if (on && !ckt::looksLikeHex(p.text) && !codes_.count(ckt::codeHead(p.is, p.text, p.files)) && !ckt::codeOf(p.is, p.text, p.files)) return build(p, true);
    before(on ? L"machine code" : L"the sketch itself");
    p.put("chip", on ? 1.0 : 0.0);
    bringCode();
    values();
    runProgram(id);
}

void Lab::build(const ckt::Part& p, bool turnsOn) {
    SketchBuilder::Job job;
    job.part = p.id, job.run = run_, job.turnsOn = turnsOn, job.board = p.is, job.text = p.text, job.files = p.files;
    builder_.start(std::move(job));
}

// What the compiler has got ready.
void Lab::built() {
    for (SketchBuilder::Result r; builder_.take(r); r = {}) {
        const int i = r.job.run == run_ ? sheet_.part(r.job.part) : -1;
        if (i < 0) continue;
        ckt::Part& p = sheet_.parts[static_cast<size_t>(i)];
        if (r.code.empty()) {
            refused_[p.id] = {r.job.text, fromUtf8(r.wrong), r.line};
            continue;
        }
        if (codes_.size() > 60) codes_.clear();
        codes_[r.code.substr(0, r.code.find('\n') + 1)] = r.code;
        if (r.job.turnsOn && !ckt::runsCode(p)) before(L"machine code"), p.put("chip", 1.0);
        r.job.files.put(ckt::kCodeFile, r.code);
        bringCode();
        values();
        live_.program(r.job.part, r.job.text, r.job.files);  // (the sketch may have been changed since)
        reviewAt_ = 0.0;
    }
}

// Machine code belongs to the circuit's file. Going back to an earlier state of the sheet may have taken it away.
void Lab::bringCode() {
    for (ckt::Part& p : sheet_.parts) {
        if (!ckt::isBoard(p.is) || !ckt::lacksCode(p)) continue;
        const auto it = codes_.find(ckt::codeHead(p.is, p.text, p.files));
        if (it != codes_.end()) p.files.put(ckt::kCodeFile, it->second);
    }
}

// ---- From files --------------------------------------------------------------------------------------------------------------------
bool Lab::isProgram(const std::wstring& path) { return endsWith(path, L".ino") || endsWith(path, L".py") || endsWith(path, L".hex"); }

bool Lab::takes(const std::wstring& path) const {
    const ckt::Part* p = onlyPart();
    return isProgram(path) || isFolder(path) || (p && (ckt::isBoard(p->is) || p->is == ckt::Is::SdCard) && !path.empty()) || (isPicture(path) && cameraFor());
}
void Lab::dropAt(float x, float y) {
    if (gallery_ || !inside(area_, x, y)) return;
    const Under u = under(x, y);
    const int   i = u.what == Under::Part || u.what == Under::Pin ? sheet_.part(u.id) : -1;
    if (i < 0) return;
    const ckt::Is is = sheet_.parts[static_cast<size_t>(i)].is;
    if (ckt::isBoard(is) || is == ckt::Is::SdCard || is == ckt::Is::Camera) picked_ = {u.id};
}

// For the computer that is picked, or for the only one there is.
bool Lab::openProgram(const std::wstring& path, bool whole) {
    const std::wstring name = fileNameOf(path);
    const auto         no   = [&](const std::wstring& why) { return a_.showNotice(name + L": " + why, true), false; };
    int                id = 0, count = 0;
    for (const ckt::Part& p : sheet_.parts)
        if (ckt::isBoard(p.is)) id = p.id, ++count;
    if (const ckt::Part* p = onlyPart(); p && ckt::isBoard(p->is)) id = p->id;
    else if (count != 1) return no(count ? L"pick the computer first that is to get this program" : L"there is no computer on the sheet that could run it");
    std::string bytes;
    if (!readFile(path, bytes)) return no(L"it could not be opened");
    if (bytes.size() > (2u << 20)) return no(L"it is too long for a program");
    ckt::Part         q = sheet_.parts[static_cast<size_t>(sheet_.part(id))];
    const ckt::Board& b = ckt::boardOf(q.is);
    const bool        chip = q.is == ckt::Is::Uno || q.is == ckt::Is::Nano;
    const std::wstring folder = path.size() > name.size() ? path.substr(0, path.size() - name.size() - 1) : L".";
    q.text = plain(bytes);
    if (!endsWith(path, L".py")) {  // (what belonged to the sketch before would be compiled along with this one)
        std::vector<std::string> old = {ckt::kCodeFile};
        for (const auto& [n, text] : q.files.all())
            if (ckt::isSource(n)) old.push_back(n);
        for (const std::string& n : old) q.files.erase(n);
    }
    if (endsWith(path, L".hex")) {
        if (!chip) return no(L"machine code runs only on the Uno and the Nano here");
        if (!ckt::looksLikeHex(q.text)) return no(L"this is not an Intel HEX file");
    } else if (endsWith(path, L".ino")) {
        if (!b.both && !chip) return no(L"a sketch is for an Arduino, a Pico or an ESP32");
        if (b.both) q.put("language", 1.0);
        // A sketch may consist of several files. They lie in a folder that is called as it is.
        if (whole || _wcsicmp(fileNameOf(folder).c_str(), name.substr(0, name.size() - 4).c_str()) == 0)
            for (const Entry& e : entriesIn(folder)) {
                const std::string other = toUtf8(e.name);
                std::string       more;
                if (!e.folder && ckt::isSource(other) && _wcsicmp(e.name.c_str(), name.c_str()) != 0 && q.files.bytes() + e.size < (4u << 20) && readFile(folder + L"\\" + e.name, more)) q.files.put(other, plain(more));
            }
    } else {
        if (chip) return no(L"there is no Python on an Uno or a Nano");
        if (b.both) q.put("language", 0.0);
        if (!whole) {
            modules(folder, toUtf8(name), q, b.room);
        } else {
            ckt::Files all;
            if (!gather(folder, "", all, b.room)) return no(L"there is more in this folder than has room on the computer");
            for (const auto& [n, text] : all.all())
                if (_wcsicmp(fromUtf8(n).c_str(), name.c_str()) != 0) q.files.put(n, *text);
        }
    }
    before(L"opening " + name);
    sheet_.parts[static_cast<size_t>(sheet_.part(id))] = std::move(q);
    picked_   = {id};
    boardTab_ = 0;
    showFile("");
    values();
    a_.showNotice(L"Opened " + name);
    runProgram(id, false);
    return true;
}

// A folder is a sketch, or a program and all that belongs to it. Else what is in it is for the computer that is picked.
bool Lab::openFolder(const std::wstring& path) {
    const std::wstring name = fileNameOf(path);
    std::wstring       program;
    for (const std::wstring& n : {name + L".ino", std::wstring(L"main.py")})
        if (program.empty() && isFile(path + L"\\" + n)) program = n;
    for (const wchar_t* end : {L".ino", L".py"}) {
        if (!program.empty()) break;
        int count = 0;
        for (const Entry& e : entriesIn(path))
            if (!e.folder && endsWith(e.name, end)) program = e.name, ++count;
        if (count != 1) program.clear();
    }
    if (!program.empty()) return openProgram(path + L"\\" + program, true);
    if (const ckt::Part* p = onlyPart(); p && ckt::isBoard(p->is)) return addFile(p->id, path);
    a_.showNotice(name + L": there is no program in this folder (a sketch, or main.py)", true);
    return false;
}
void Lab::openFiles(std::vector<std::wstring> paths) {
    if (const ckt::Part* p = onlyPart(); p && p->is == ckt::Is::SdCard && std::none_of(paths.begin(), paths.end(), [](const std::wstring& f) { return App::isCircuit(f); })) return void(putOnCard(p->id, paths));
    // Which one is the program? main.py, a sketch, or the only .py there is; several of them are modules for the computer that is picked.
    const bool one  = std::count_if(paths.begin(), paths.end(), [](const std::wstring& p) { return endsWith(p, L".py"); }) == 1;
    const auto rank = [one](const std::wstring& p) { return App::isCircuit(p) ? 0 : _wcsicmp(fileNameOf(p).c_str(), L"main.py") == 0 ? 1 : isProgram(p) && (one || !endsWith(p, L".py")) ? 2 : isProgram(p) ? 3 : 4; };
    std::stable_sort(paths.begin(), paths.end(), [&](const std::wstring& a, const std::wstring& b) { return rank(a) < rank(b); });
    for (size_t k = 0; k < paths.size(); ++k) {
        const ckt::Part* p = onlyPart();
        const bool       beside = p && ckt::isBoard(p->is) && paths.size() > 1 && (k > 0 || rank(paths[k]) > 2);
        if (!(beside ? addFile(p->id, paths[k]) : openFile(paths[k]))) return;
    }
}

// ---- The files beside it -------------------------------------------------------------------------------------------------------------
bool Lab::isText(const std::string& bytes) {
    return bytes.size() <= 300000 && bytes.find('\0') == std::string::npos && std::all_of(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(std::min<size_t>(bytes.size(), 4000)), [](char c) {
               const unsigned char u = static_cast<unsigned char>(c);
               return u >= 32 || u == '\n' || u == '\t' || u == '\r' || u == 27;
           });
}

std::wstring sizeText(size_t n) { return n < 1000 ? wfmt(L"%u B", static_cast<unsigned>(n)) : n < 1000000 ? wfmt(L"%.3g KB", static_cast<double>(n) / 1e3) : wfmt(L"%.3g MB", static_cast<double>(n) / 1e6); }

void Lab::showFile(const std::string& name, int row) {
    codeFile_    = name;
    if (const size_t in = name.find('/'); in != std::string::npos) openTabs_ = name.substr(0, in);
    writtenFile_.clear();
    codeVersion_ = 0;
    codeScroll_ = codeSide_ = 0.0f;
    watchCode();
    if (row < 0) return;
    codeFocus_ = true;
    code_.row(std::min(row, static_cast<int>(code_.lines().size()) - 1));
    showCaret();
}

// A tab for each. They are only shown when there are any, or when the computer could use some.
float Lab::drawFiles(const ckt::Part& p, float& y) {
    const int  id   = p.id;
    float      x    = sideX_;
    const auto next = [&](float w) {  // a new row, if it does not fit into this one
        if (x > sideX_ && x + w > sideX_ + sideW_) x = sideX_, y += 25.0f;
    };
    const auto        closes = [&](int what, int k, const std::string& name, const wchar_t* tip) {  // name: or all that is in "folder/"
        const Id me{wCode, what, k};
        hot(boxOf(x, y + 1.0f, 18.0f, 20.0f), me, [this, id, name] {
            const int i = sheet_.part(id);
            if (i < 0) return;
            before(L"removing " + fromUtf8(name));
            ckt::Files&              files = sheet_.parts[static_cast<size_t>(i)].files;
            std::vector<std::string> all;
            for (const auto& f : files.all())
                if (f.first == name || (name.back() == '/' && f.first.compare(0, name.size(), name) == 0)) all.push_back(f.first);
            for (const std::string& f : all) files.erase(f);
            showFile("");
            values();
        }).tip = tip;
        drawIcon(Icon::Close, x + 9.0f, y + 11.0f, hex(over(me) ? theme::kText : theme::kFaint));
        x += 18.0f;
    };
    const auto        tab  = [&](const std::string& name, const std::wstring& label, int k, const std::wstring& tip) {
        const std::wstring shown = cut(label, 0.6f * sideW_, kFontSmall);
        const bool         on    = codeFile_ == name && writtenFile_.empty();
        next(widthOf(shown, kFontSmall) + 40.0f);
        x += chip(x, y, {wCode, 10, k}, shown, on, [this, name] { showFile(name); }, tip.c_str()) + 2.0f;
        if (on && !name.empty()) closes(11, k, name, L"Takes this file off the computer.");
        x += 2.0f;
    };
    const bool sketch = ckt::languageOf(p) == ckt::Language::Arduino;
    tab("", sketch ? L"sketch.ino" : L"main.py", 0, L"The program itself.");
    int         k = 0, folders = 0;
    std::string in;  // the folder that is just listed: its files have tabs when it is open
    for (const auto& [name, bytes] : p.files.all()) {
        if (name == ckt::kCodeFile) continue;
        const size_t      slash  = name.find('/');
        const std::string folder = slash == std::string::npos ? "" : name.substr(0, slash);
        ++k;
        if (!folder.empty() && folder != in) {
            const int          count = static_cast<int>(std::count_if(p.files.all().begin(), p.files.all().end(), [&](const auto& f) { return f.first.compare(0, slash + 1, name, 0, slash + 1) == 0; }));
            const bool         open  = openTabs_ == folder;
            const std::wstring shown = cut(fromUtf8(folder), 0.6f * sideW_, kFontSmall) + (open ? L" \u25BE" : L" \u25B8");
            next(widthOf(shown, kFontSmall) + 40.0f);
            x += chip(x, y, {wCode, 16, ++folders}, shown, false, [this, folder, open] { openTabs_ = open ? "" : folder; }, wfmt(L"A folder on the computer, with %d file%ls.", count, count == 1 ? L"" : L"s").c_str()) + 2.0f;
            if (open) closes(17, folders, folder + "/", L"Takes this folder off the computer, with all that is in it.");
            x += 2.0f;
        }
        in = folder;
        if (folder.empty() || openTabs_ == folder) tab(name, fromUtf8(folder.empty() ? name : name.substr(slash + 1)), k, sizeText(bytes->size()) + L" on the computer" + (folder.empty() ? L", beside the program." : L": " + fromUtf8(name)));
    }
    // And what the program has written there itself.
    const int live = livePart(id);
    if (const ckt::Computer* c = live >= 0 ? static_cast<const ckt::Live&>(live_).computer(live) : nullptr) {
        int n = 0;
        for (const auto& [name, bytes] : c->disk().written) {
            if (++n > 12) break;
            const std::wstring shown = cut(L"\u270E " + fromUtf8(name), 0.6f * sideW_, kFontSmall);
            next(widthOf(shown, kFontSmall) + 22.0f);
            x += chip(x, y, {wCode, 14, n}, shown, writtenFile_ == name, [this, name] { writtenFile_ = name, writtenScroll_ = writtenSide_ = 0.0f, codeFocus_ = false; },
                      (sizeText(bytes->size()) + L", written by the program. It stays on the computer when the program is started again.").c_str()) + 4.0f;
        }
        if (const size_t all = c->disk().written.size(); all > 12) {
            const std::wstring more = wfmt(L"and %u more", static_cast<unsigned>(all - 12));
            next(widthOf(more, kFontSmall) + 8.0f);
            write(more, boxOf(x, y, sideW_, 22.0f), kFontSmall, hex(theme::kFaint));
            x += widthOf(more, kFontSmall) + 8.0f;
        }
    }
    next(60.0f);
    x += chip(x, y, {wCode, 12, 0}, L"+ File", false, [this, id] { addFile(id); }, sketch ? L"Puts files beside the sketch: parts of it (.h, .cpp), or data. You can also drop them on the window, or the whole folder of a sketch."
                                                                                                     : L"Puts files beside the program: modules (.py), data, a neural network. You can also drop them on the window, or a whole folder.") + 4.0f;
    if (ckt::runsOutside(p))
        if (const std::wstring folder = door_.folderOf(id); !folder.empty()) {
            next(60.0f);
            x += chip(x, y, {wCode, 13, 0}, L"Folder", false, [this, folder] { ShellExecuteW(a_.hwnd_, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL); },
                      L"Opens the folder in which the program runs. What it writes is there.") + 4.0f;
        }
    y += 29.0f;
    return x;
}

void Lab::drawData(const Box& r, const std::string& name, const std::string& bytes) {
    round(r, 5.0f, hex(theme::kField));
    edge(r, 5.0f, hex(theme::kLine));
    const float x = r.left + 14.0f, room = r.right - r.left - 28.0f;
    float       y = r.top + 12.0f;
    write(cut(fromUtf8(name), room, kFontKey), boxOf(x, y, sideW_, 20.0f), kFontKey, hex(theme::kText));
    y += 22.0f;
    write(sizeText(bytes.size()), boxOf(x, y, sideW_, 18.0f), kFontSmall, hex(theme::kMuted));
    y += 26.0f;
    if (isNetwork(name))
        for (const auto& [file, known] : networks_)
            if (file.get() == &bytes && !known.second.empty()) y = paragraph(L"The lab cannot read this network: " + known.second, x, y, room, kFontSmall, hex(theme::kBad)) + 8.0f;
    // Its beginning, byte by byte: its place, the numbers, and as letters.
    const float  cw   = widthOf(L"0000000000", kFontCode) / 10.0f;
    const size_t each = room > 73.0f * cw ? 16 : room > 41.0f * cw ? 8 : 4;
    clip(r);
    for (size_t at = 0; at < bytes.size() && y + kLineH < r.bottom; at += each, y += kLineH) {
        std::wstring numbers, letters;
        for (size_t i = at; i < std::min(at + each, bytes.size()); ++i) {
            const unsigned char c = static_cast<unsigned char>(bytes[i]);
            numbers += wfmt(L"%02X ", c), letters += c >= 32 && c < 127 ? static_cast<wchar_t>(c) : L'\u00B7';
        }
        write(wfmt(L"%06X", static_cast<unsigned>(at)), boxOf(x, y, sideW_, kLineH), kFontCode, hex(theme::kFaint));
        write(numbers, boxOf(x + 8.0f * cw, y, sideW_, kLineH), kFontCode, hex(theme::kMuted));
        write(letters, boxOf(x + static_cast<float>(9 + 3 * each) * cw, y, sideW_, kLineH), kFontCode, hex(theme::kText));
    }
    unclip();
}

void Lab::drawWritten(const Box& r, const ckt::Part& p, const std::string& name, const std::string& bytes, unsigned changes) {
    const int   id = p.id;
    const float head = 32.0f;
    float       x = r.right;
    const auto  act = [&](int k, const wchar_t* label, std::function<void()> does, const wchar_t* tip) {
        const float w = widthOf(label, kFontSmall) + 22.0f;
        x -= w;
        button(boxOf(x, r.top, w, 25.0f), {wCode, 15, k}, label, false, std::move(does), tip);
        x -= 6.0f;
    };
    act(0, L"Save as\u2026", [this, name, bytes] { saveWritten(name, bytes); }, L"Copies it to your computer.");
    act(1, L"Keep", [this, id, name, bytes] {
        const int i = sheet_.part(id);
        if (i < 0) return;
        before(L"keeping " + fromUtf8(name));
        sheet_.parts[static_cast<size_t>(i)].files.put(name, bytes);
        values();
        showFile(name);
    }, L"Puts it beside the program as it is now, so that it is saved with the circuit.");
    write(cut(fromUtf8(name), std::max(20.0f, x - r.left - 80.0f), kFontKey), {r.left + 2.0f, r.top, x, r.top + 25.0f}, kFontKey, hex(theme::kText));
    write(sizeText(bytes.size()), {r.left + 14.0f + widthOf(cut(fromUtf8(name), std::max(20.0f, x - r.left - 80.0f), kFontKey), kFontKey), r.top, x, r.top + 25.0f}, kFontSmall, hex(theme::kMuted));
    const Box in = {r.left, r.top + head, r.right, r.bottom};
    if (!isText(bytes)) return drawData(in, name, bytes);
    drawLines(in, name, bytes, changes);
}
void Lab::drawLines(const Box& in, const std::string& name, const std::string& bytes, unsigned changes) {
    if (writtenSeen_ != std::make_pair(name, changes)) {
        writtenSeen_ = {name, changes};
        writtenLines_.assign(1, 0);
        for (size_t k = bytes.find('\n'); k != std::string::npos && k + 1 < bytes.size(); k = bytes.find('\n', k + 1)) writtenLines_.push_back(k + 1);
    }
    round(in, 5.0f, hex(theme::kField));
    edge(in, 5.0f, hex(theme::kLine));
    const float room = in.bottom - in.top - 10.0f, full = kLineH * static_cast<float>(writtenLines_.size()), most = std::max(0.0f, full - room);
    writtenScroll_   = std::clamp(writtenScroll_, 0.0f, most);
    Hot& h   = hot(in, {wCode, 15, 2}, nullptr);
    h.cursor = IDC_ARROW;
    h.wheel  = [this](double notches, bool side) {
        if (side) writtenSide_ = std::max(0.0f, writtenSide_ - static_cast<float>(notches) * 3.0f * kLineH);
        else writtenScroll_ += static_cast<float>(notches) * 3.0f * kLineH;
    };
    clip({in.left + 1.0f, in.top + 2.0f, in.right - 1.0f, in.bottom - 2.0f});
    const float y0 = in.top + 5.0f - (most - writtenScroll_), left = in.left + 46.0f;
    for (size_t i = static_cast<size_t>(std::max(0.0f, (in.top - y0) / kLineH)); i < writtenLines_.size(); ++i) {
        const float y = y0 + kLineH * static_cast<float>(i);
        if (y > in.bottom) break;
        const size_t from = writtenLines_[i], to = i + 1 < writtenLines_.size() ? writtenLines_[i + 1] : bytes.size();
        std::string  line = bytes.substr(from, std::min<size_t>(to - from, 400));
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
        write(std::to_wstring(i + 1), {in.left, y, left - 9.0f, y + kLineH}, kFontSmallRight, hex(theme::kFaint, 0.75f));
        clip({left, in.top + 2.0f, in.right - 1.0f, in.bottom - 2.0f});
        write(fromUtf8(line), {left - writtenSide_, y, in.right + 4000.0f, y + kLineH}, kFontCode, hex(theme::kText));
        unclip();
    }
    unclip();
    if (most > 0.0f) round(boxOf(in.right - 5.0f, in.top + 3.0f + (room - room * room / full) * (1.0f - writtenScroll_ / most), 3.0f, room * room / full), 1.5f, hex(theme::kInk, 0.18f));
}

void Lab::saveWritten(const std::string& name, const std::string& bytes) {
    endEdit(true);
    wchar_t file[MAX_PATH] = {};
    wcsncpy_s(file, fileNameOf(fromUtf8(name)).c_str(), _TRUNCATE);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = a_.hwnd_;
    ofn.lpstrFilter = L"All files\0*.*\0";
    ofn.lpstrFile   = file;
    ofn.nMaxFile    = MAX_PATH;
    ofn.lpstrTitle  = L"Where to save this file";
    ofn.Flags       = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    const bool ok   = GetSaveFileNameW(&ofn) != FALSE;
    a_.lastFrame_   = 0.0;
    if (!ok) return;
    const bool done = writeFile(file, bytes);
    a_.showNotice(done ? L"Saved " + fileNameOf(file) : fileNameOf(file) + L" could not be written", !done);
}

std::vector<std::wstring> Lab::askFiles(const wchar_t* title) {
    endEdit(true);
    std::vector<wchar_t> file(1 << 15);  // (several can be chosen)
    OPENFILENAMEW        ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = a_.hwnd_;
    ofn.lpstrFilter = L"All files\0*.*\0";
    ofn.lpstrFile   = file.data();
    ofn.nMaxFile    = static_cast<DWORD>(file.size());
    ofn.lpstrTitle  = title;
    ofn.Flags       = OFN_EXPLORER | OFN_ALLOWMULTISELECT | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    const bool ok   = GetOpenFileNameW(&ofn) != FALSE;
    a_.lastFrame_   = 0.0;  // (the dialog held the program)
    if (!ok) return {};
    // One path, or their folder and then their names, each with a zero behind it.
    const std::wstring        first = file.data();
    std::vector<std::wstring> all;
    for (const wchar_t* more = file.data() + first.size() + 1; *more; more += std::wcslen(more) + 1) all.push_back(first + L"\\" + more);
    if (all.empty()) all.push_back(first);
    return all;
}
void Lab::addFile(int id) {
    for (const std::wstring& path : askFiles(L"Files for this computer"))
        if (!addFile(id, path)) return;
}
bool Lab::addFile(int id, const std::wstring& path) {
    const std::wstring name = fileNameOf(path);
    const auto         no   = [&](const std::wstring& why) { return a_.showNotice(name + L": " + why, true), false; };
    const int          i    = sheet_.part(id);
    if (i < 0) return false;
    ckt::Part&   p    = sheet_.parts[static_cast<size_t>(i)];
    const size_t most = ckt::boardOf(p.is).room;
    std::string  bytes;
    const bool   folder = isFolder(path);
    ckt::Files   all;
    if (most == 0 && (folder || !ckt::isSource(toUtf8(name)))) return no(L"there is no place for files on an Uno or a Nano. Parts of the sketch (.h, .cpp) can lie beside it");
    if (folder ? !gather(path, toUtf8(name) + "/", all, most) : !readFile(path, bytes)) return no(folder ? L"there is more in this folder than has room on the computer" : L"it could not be opened");
    if (folder && all.all().empty()) return no(L"there is nothing in this folder");
    if (!folder) all.put(toUtf8(name), isText(bytes) ? plain(bytes) : std::move(bytes));
    if (p.files.bytes() + all.bytes() > std::max<size_t>(most, 1u << 20)) return no(L"there is not that much room on this computer: files may take " + sizeText(most));
    before(name);
    for (const auto& [n, b] : all.all()) p.files.put(n, *b);
    picked_   = {id};
    boardTab_ = 0;
    values();
    showFile(all.all().begin()->first);
    a_.showNotice(name + L" lies on " + fromUtf8(p.name) + L" now");
    return true;
}

}  // namespace dpapp
