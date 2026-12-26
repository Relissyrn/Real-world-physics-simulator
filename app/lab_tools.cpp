// app/lab_tools.cpp - the Arduino IDE's compiler makes machine code of a sketch (see lab_tools.hpp)
//
// The IDE brings a program for command lines along, arduino-cli, that does what its "Verify" button does: the sketch
// becomes C++, the libraries that it names are found, and avr-gcc translates all of it. What comes out is read by
// circuit/elf.cpp. A sketch is only translated here, never carried out by this computer.
#include "lab_tools.hpp"

#include "../circuit/runner.hpp"

namespace dpapp {

namespace {

const std::wstring& workshop() {
    static const Workshop w(L"Double Pendulum sketches");
    return w.path();
}

}  // namespace

std::wstring SketchBuilder::compiler() {
    static const wchar_t kWithin[] = L"\\resources\\app\\lib\\backend\\resources\\arduino-cli.exe";
    const std::wstring   own = environmentOf(L"LOCALAPPDATA"), all = environmentOf(L"ProgramFiles");
    for (const std::wstring& at : {own + L"\\Programs\\arduino-ide", own + L"\\Programs\\Arduino IDE", all + L"\\Arduino IDE", all + L"\\arduino-ide"})
        if (at.size() > 24 && isFile(at + kWithin)) return at + kWithin;
    // Without the IDE it may be there alone, where commands are looked for. (Not in the current folder: a circuit may have come with one.)
    const std::wstring path = environmentOf(L"PATH");
    wchar_t            found[MAX_PATH + 1] = {};
    const DWORD        n = path.empty() ? 0 : SearchPathW(path.c_str(), L"arduino-cli.exe", nullptr, MAX_PATH, found, nullptr);
    return n > 0 && n <= MAX_PATH ? std::wstring(found) : std::wstring();
}

SketchBuilder::~SketchBuilder() {
    if (!now_) return;
    now_->dropped = true;
    now_->child.stop();
    if (now_->thread.joinable()) now_->thread.join();
}

void SketchBuilder::start(Job job) {
    forget(job.part);
    waiting_.push_back(std::move(job));
}
void SketchBuilder::forget(int part) {
    for (auto it = waiting_.begin(); it != waiting_.end();) it = it->part == part ? waiting_.erase(it) : std::next(it);
    if (now_ && now_->result.job.part == part) now_->dropped = true, now_->child.stop();
}
bool SketchBuilder::works(int part) const {
    if (now_ && !now_->dropped && now_->result.job.part == part) return true;
    return std::any_of(waiting_.begin(), waiting_.end(), [part](const Job& j) { return j.part == part; });
}

bool SketchBuilder::take(Result& r) {
    bool got = false;
    if (now_ && now_->done) {
        now_->thread.join();
        got = !now_->dropped;
        if (got) r = std::move(now_->result);
        now_.reset();
    }
    if (!now_ && !waiting_.empty()) {
        now_             = std::make_unique<Task>();
        now_->result.job = std::move(waiting_.front());
        waiting_.pop_front();
        now_->thread = std::thread([t = now_.get()] { work(*t), t->done = true; });
    }
    return got;
}

void SketchBuilder::work(Task& t) {
    Result&            r    = t.result;
    const std::wstring tool = compiler(), at = workshop(), folder = at + L"\\sketch";
    if (tool.empty())
        return void(r.wrong = "The Arduino IDE is not on this computer: its compiler would make the machine code. (It is free, from arduino.cc.) A .hex file that was made elsewhere runs too: open it with Ctrl+O.");
    if (at.empty()) return void(r.wrong = "There is no folder for temporary files that could be written to.");
    CreateDirectoryW(folder.c_str(), nullptr);
    // What an earlier sketch has left there must not be translated along with this one.
    WIN32_FIND_DATAW f{};
    if (const HANDLE h = FindFirstFileW((folder + L"\\*").c_str(), &f); h != INVALID_HANDLE_VALUE) {
        do
            if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) DeleteFileW((folder + L"\\" + f.cFileName).c_str());
        while (FindNextFileW(h, &f));
        FindClose(h);
    }
    bool ok = writeAll(folder + L"\\sketch.ino", r.job.text);
    for (const auto& [name, bytes] : r.job.files.all())
        if (ckt::isSource(name) && name != "sketch.ino") ok = writeAll(folder + L"\\" + widen(name), *bytes) && ok;
    if (!ok) return void(r.wrong = "The sketch could not be written to the folder for temporary files.");

    const bool   nano = r.job.board == ckt::Is::Nano;
    Child::Order o;
    const std::wstring build = at + (nano ? L"\\nano" : L"\\uno"), elf = build + L"\\sketch.ino.elf";
    DeleteFileW(elf.c_str());
    o.program   = tool;
    o.arguments = {L"compile", L"--fqbn", nano ? L"arduino:avr:nano" : L"arduino:avr:uno", L"--no-color", L"--warnings", L"none", L"--build-path", build};
    // The IDE's settings say where the user's own libraries are; those that it brings along are beside its boards.
    if (const std::wstring s = environmentOf(L"USERPROFILE") + L"\\.arduinoIDE\\arduino-cli.yaml"; isFile(s)) o.arguments.insert(o.arguments.end(), {L"--config-file", s});
    if (const std::wstring s = environmentOf(L"LOCALAPPDATA") + L"\\Arduino15\\libraries"; GetFileAttributesW(s.c_str()) != INVALID_FILE_ATTRIBUTES) o.arguments.insert(o.arguments.end(), {L"--libraries", s});
    o.arguments.push_back(folder);
    o.folder      = at;
    o.environment = {{L"ARDUINO_UPDATER_ENABLE_NOTIFICATION", L"false"}};  // (it need not ask the internet for a newer version of itself)
    if (t.dropped) return;
    if (!t.child.start(o)) return void(r.wrong = "The Arduino IDE's compiler could not be started.");
    std::string said;
    char        buf[4096];
    while (const size_t n = t.child.read(buf, sizeof buf))
        if (said.size() < (1u << 20)) said.append(buf, n);
    const int code = t.child.wait();
    if (t.dropped) return;
    std::string made, wrong;
    if (code != 0) return understand(said, r);
    if (!ckt::codeOfElf(readAll(elf), "sketch.ino", made, wrong)) return void(r.wrong = "What the compiler has made cannot be read: " + wrong);
    r.code = ckt::codeHead(r.job.board, r.job.text, r.job.files) + made;
}

// "...\sketch.ino:7:48: error: 'x' was not declared in this scope"; or in a library, or from the linker, or from arduino-cli itself.
void SketchBuilder::understand(const std::string& said, Result& r) {
    std::string elsewhere, last;
    for (size_t at = 0; at < said.size();) {
        size_t end = said.find('\n', at);
        if (end == std::string::npos) end = said.size();
        std::string s = said.substr(at, end - at);
        at            = end + 1;
        while (!s.empty() && (s.back() == '\r' || s.back() == ' ')) s.pop_back();
        size_t e = s.find("error: ");
        if (e == std::string::npos) {
            if (s.find("Error") != std::string::npos || s.find("error") != std::string::npos || s.compare(0, 14, "Sketch too big") == 0) last = last.empty() ? s : last;
            if (const size_t u = s.find("undefined reference to "); u != std::string::npos && elsewhere.empty()) elsewhere = "nothing defines " + s.substr(u + 23);
            continue;
        }
        const std::string what = s.substr(e + 7);
        const size_t      in   = s.find("sketch.ino:");
        if (in != std::string::npos && in < e) {
            r.line = std::atoi(s.c_str() + in + 11), r.wrong = what;
            return;
        }
        if (elsewhere.empty()) {
            std::string  place = s.substr(0, e);
            const size_t slash = place.find_last_of("/\\");
            if (slash != std::string::npos) place.erase(0, slash + 1);
            const size_t colon = place.find(':');  // "table.h:2:22: "
            elsewhere = colon != std::string::npos && r.job.files.find(place.substr(0, colon)) ? place.substr(0, colon) + ", line " + std::to_string(std::atoi(place.c_str() + colon + 1)) + ": " + what : place + what;
        }
    }
    r.line  = 0;
    r.wrong = !elsewhere.empty() ? elsewhere : !last.empty() ? last : "The compiler made nothing of this sketch, and does not say why.";
    if (said.find("latform not installed") != std::string::npos || said.find("Platform 'arduino:avr' not found") != std::string::npos)
        r.wrong = "The Arduino IDE has no compiler for this board yet: install \"Arduino AVR Boards\" in its Boards Manager.";
}

}  // namespace dpapp
