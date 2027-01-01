// =============================================================================
//  circuit/filing.cpp  -  files, as programs see them: open(), os, io and json
// =============================================================================
//  What was put beside a program lies on its computer, and so does what the program
//  itself writes: on the card of a Raspberry Pi, in the flash of a Pico. That stays
//  there when the program is started again, until the circuit begins anew.
// =============================================================================
#include "air.hpp"
#include "machine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <set>

namespace ckt {

bool isFile(const Value* v) { return v && v->is(Sort::Gadget) && static_cast<Gadget*>(v->o)->thing == Thing::File; }

namespace {

Did needs(Call& c, const std::string& what) { return c.raise("TypeError", what); }
// The other half of a built-in function is in a library: a function there answers.
Did asks(Call& c, const std::string& module, const char* function, std::vector<Value> with) {
    const std::pair<bool, std::string> key{false, "\1" + module + "." + function};
    auto known = c.m.texts.find(key);
    if (known == c.m.texts.end()) {
        ScriptError error;
        const int   code = compileAsk(module, function, static_cast<int>(with.size()), c.m, error);
        if (code < 0) return c.raise("RuntimeError", error.text);
        known = c.m.texts.emplace(key, code).first;
    }
    c.m.wanted.gen  = Value::of(static_cast<Object*>(c.m.make<Func>(known->second)));
    c.m.wanted.sent = c.m.list(std::move(with), Sort::Tuple);
    return Did::Run;
}

// ---- What lies on the computer ----------------------------------------------------------------------------------------------
// "./log.txt", "/home/pi/log.txt" and, on a small board, "/log.txt" are all the same. So are a Raspberry Pi's config.txt and the one of its system.
std::string plainName(const Machine& m, std::string s) {
    const bool inside = s.empty() || s[0] != '/';
    for (const char* const front : {"./", "/home/pi/", "/flash/"})
        if (s.compare(0, std::strlen(front), front) == 0) s.erase(0, std::strlen(front));
    if (inside && !m.where.empty()) s = s.empty() || s == "." ? m.where : m.where + "/" + s;  // (os.chdir)
    if (m.language != Language::Python && s.size() > 1 && s[0] == '/') s.erase(0, 1);
    if (m.language == Language::Python && (s == "/boot/firmware/config.txt" || s == "/boot/config.txt") && m.disk && m.files.find("config.txt")) return "config.txt";
    while (s.size() > 1 && s.back() == '/') s.pop_back();
    if (const size_t up = s.find(".."); up == std::string::npos || (up > 0 && s[up - 1] != '/')) return s;
    std::vector<std::string> parts;
    for (size_t at = 0; at <= s.size();) {
        const size_t      end = std::min(s.find('/', at), s.size());
        const std::string one = s.substr(at, end - at);
        if (one == ".." && !parts.empty()) parts.pop_back();
        else if (one != ".." && one != "." && !one.empty()) parts.push_back(one);
        at = end + 1;
    }
    std::string all = s[0] == '/' ? "/" : "";
    for (size_t k = 0; k < parts.size(); ++k) all += (k > 0 ? "/" : "") + parts[k];
    return all;
}
// A folder that is another card, or something in it: _cards knows what is there.
bool mounted(const Machine& m, const std::string& name) {
    return std::any_of(m.mounts.begin(), m.mounts.end(), [&](const std::string& at) { return name.compare(0, at.size(), at) == 0 && (name.size() == at.size() || name[at.size()] == '/'); });
}
// What Linux tells of a Raspberry Pi in files that are none.
bool special(const Machine& m, const std::string& path, std::string& text) {
    if (m.language != Language::Python) return false;
    const std::string board = m.pace.board;
    if (path == "/sys/class/thermal/thermal_zone0/temp") {
        const double t = m.fibers.empty() ? 0.0 : m.fibers.front()->clock;
        return text = std::to_string(static_cast<int>(48200.0 + 1500.0 * std::sin(0.21 * t) + 400.0 * std::sin(1.7 * t))) + "\n", true;
    }
    const std::string model = board == "PI5" ? "Raspberry Pi 5 Model B Rev 1.0" : board == "PIZERO" ? "Raspberry Pi Zero 2 W Rev 1.0" : "Raspberry Pi 4 Model B Rev 1.4";
    if (path == "/proc/device-tree/model" || path == "/sys/firmware/devicetree/base/model") return text = model + '\0', true;
    if (path == "/proc/cpuinfo") {
        for (int k = 0; k < 4; ++k) text += "processor\t: " + std::to_string(k) + "\nBogoMIPS\t: 108.00\nCPU architecture: 8\n\n";
        return text += "Serial\t\t: 10000000c1c0a5ed\nModel\t\t: " + model + "\n", true;
    }
    if (path == "/etc/hostname") return text = "raspberrypi\n", true;
    if (path == "/proc/loadavg") return text = "0.12 0.08 0.05 1/214 1289\n", true;
    if (path == "/proc/uptime") {
        const long long t = 6100 + std::llround(100.0 * (m.fibers.empty() ? 0.0 : m.fibers.front()->clock));  // (it had been on for a minute)
        const auto two = [](long long k) { return std::to_string(k / 100) + (k % 100 < 10 ? ".0" : ".") + std::to_string(k % 100); };
        return text = two(t) + " " + two(4 * t - t / 3) + "\n", true;
    }
    if (path == "/proc/meminfo") {
        const long long all = board == "PI5" ? 4137984 : board == "PIZERO" ? 425984 : 3885056;
        return text = "MemTotal:       " + std::to_string(all) + " kB\nMemFree:        " + std::to_string(all / 9 * 7) + " kB\nMemAvailable:   " + std::to_string(all / 9 * 8) + " kB\n", true;
    }
    if (path == "/etc/os-release") return text = "PRETTY_NAME=\"Debian GNU/Linux 12 (bookworm)\"\nNAME=\"Debian GNU/Linux\"\nVERSION_ID=\"12\"\nID=debian\n", true;
    if (path == "/sys/class/net/eth0/address") return text = "d8:3a:dd:c1:c0:a5\n", true;
    Air* const air = m.pins.air();
    if (path == "/sys/class/net/wlan0/address") return text = (air ? macText(air->macOf(m.pins.station())) : "d8:3a:dd:c1:c0:a6") + "\n", true;
    if (path == "/sys/class/net/wlan0/operstate") return text = air && air->station(m.pins.station()).is.link == Air::Link::On ? "up\n" : "down\n", true;
    return false;
}
const char* const kPlaces[] = {"/sys/class/thermal/thermal_zone0/", "/sys/firmware/devicetree/base/", "/proc/device-tree/", "/etc/", "/sys/class/net/eth0/", "/sys/class/net/wlan0/", "/sys/bus/w1/devices/"};
const char* const kWire     = "/sys/bus/w1/devices";
bool onWire(const Machine& m, const std::string& path) { return m.language == Language::Python && path.compare(0, std::strlen(kWire), kWire) == 0; }  // (that needs a talk with who hangs there)
const std::string* lies(const Machine& m, const std::string& name) {
    if (const auto k = m.disk->written.find(name); k != m.disk->written.end()) return k->second.get();
    if (m.disk->gone.count(name)) return nullptr;
    return m.files.find(name);
}
std::vector<std::string> names(const Machine& m) {
    std::set<std::string> all;
    for (const auto& f : m.files.all())
        if (!m.disk->gone.count(f.first)) all.insert(f.first);
    for (const auto& f : m.disk->written) all.insert(f.first);
    return {all.begin(), all.end()};
}
// An OSError with its number: as a small board it has only that.
Did fails(Call& c, const char* cls, int number, const std::string& text) {
    const bool little = c.m.language == Language::MicroPython;
    c.m.blame(little ? "OSError" : cls, "");
    static_cast<Instance*>(c.m.thrown_.o)->attrs.back().second = c.m.list(little ? std::vector<Value>{Value::of(number)} : std::vector<Value>{Value::of(number), c.m.str(text)}, Sort::Tuple);
    return Did::Raise;
}
Did missing(Call& c, const std::string& name) { return fails(c, "FileNotFoundError", 2, "No such file or directory: " + c.m.repr(c.m.str(name))); }
Did full(Call& c) { return fails(c, "OSError", 28, "No space left on device"); }

// What it costs: a card in a Raspberry Pi; flash memory that is written block by block.
struct Speed {
    double open, read, write;  // s; s for a byte
};
Speed speedOf(const Machine& m) { return m.language == Language::MicroPython ? Speed{1.5e-3, 3e-7, 8e-6} : Speed{1.5e-4, 2e-8, 3e-8}; }

// ---- An open file --------------------------------------------------------------------------------------------------------------
OpenFile* fileOf(Call& c) {
    OpenFile& f = *static_cast<OpenFile*>(c.self.o);
    return f.open ? &f : (c.raise("ValueError", c.m.language == Language::MicroPython ? "" : "I/O operation on closed file."), nullptr);
}
Did cannot(Call& c, const char* what) { return c.m.language == Language::MicroPython ? fails(c, "OSError", 9, "") : c.raise("UnsupportedOperation", what); }
// The end of so many characters from there on.
size_t after(const std::string& s, size_t at, long long n, bool binary) {
    if (n < 0 || (binary && static_cast<size_t>(n) >= s.size() - std::min(at, s.size()))) return s.size();
    if (binary) return at + static_cast<size_t>(n);
    for (; n > 0 && at < s.size(); --n)
        do ++at;
        while (at < s.size() && (static_cast<unsigned char>(s[at]) & 0xC0) == 0x80);
    return std::min(at, s.size());
}
bool readable(const std::string& s, size_t& wrong) {  // is it UTF-8?
    for (size_t i = 0; i < s.size();) {
        const unsigned char b = static_cast<unsigned char>(s[i]);
        const size_t        n = b < 0x80 ? 1 : b >= 0xC2 && b < 0xE0 ? 2 : b >= 0xE0 && b < 0xF0 ? 3 : b >= 0xF0 && b < 0xF5 ? 4 : 0;
        bool                good = n > 0 && i + n <= s.size();
        for (size_t k = 1; good && k < n; ++k) good = (static_cast<unsigned char>(s[i + k]) & 0xC0) == 0x80;
        if (!good) return wrong = i, false;
        i += n;
    }
    return true;
}
Did give(Call& c, OpenFile& f, size_t to) {
    const std::string part = f.text().substr(std::min(f.at, f.text().size()), to - std::min(f.at, to));
    size_t            wrong = 0;
    if (!f.binary && !readable(part, wrong))
        return c.raise("UnicodeDecodeError", c.m.language == Language::MicroPython ? "" : "'utf-8' codec can't decode byte 0x" + std::string(1, "0123456789abcdef"[static_cast<unsigned char>(part[wrong]) >> 4]) + "0123456789abcdef"[part[wrong] & 15] + " in position " + std::to_string(wrong) + ": invalid start byte");
    f.at = to;
    c.f.clock += speedOf(c.m).read * static_cast<double>(part.size());
    c.m.toil(part.size());
    return c.give(f.binary ? c.m.data(part) : c.m.str(part));
}
size_t lineEnd(const OpenFile& f) {
    const size_t k = f.text().find('\n', std::min(f.at, f.text().size()));
    return k == std::string::npos ? f.text().size() : k + 1;
}
bool canRead(Call& c, const OpenFile& f) { return f.reads || (cannot(c, f.binary ? "read" : "not readable"), false); }

Did fRead(Call& c) {
    OpenFile* const f = fileOf(c);
    if (!f || !canRead(c, *f)) return Did::Raise;
    const Value* const n = c.get(0, "size");
    return give(c, *f, after(f->text(), f->at, n && n->whole() ? n->i : -1, f->binary));
}
Did fReadLine(Call& c) {
    OpenFile* const f = fileOf(c);
    return f && canRead(c, *f) ? give(c, *f, lineEnd(*f)) : Did::Raise;
}
Did fReadLines(Call& c) {
    std::vector<Value> all;
    OpenFile* const    f = fileOf(c);
    if (!f || !canRead(c, *f)) return Did::Raise;
    while (f->at < f->text().size()) {
        if (give(c, *f, lineEnd(*f)) == Did::Raise) return Did::Raise;
        all.push_back(c.out);
    }
    return c.give(c.m.list(std::move(all)));
}
Did fReadInto(Call& c) {
    OpenFile* const f = fileOf(c);
    if (!f || !canRead(c, *f)) return Did::Raise;
    if (c.n < 1 || !c.pos[0].is(Sort::Bytes) || !static_cast<Bytes*>(c.pos[0].o)->open) return needs(c, "readinto() needs a bytearray");
    Bytes&       b = *static_cast<Bytes*>(c.pos[0].o);
    const size_t n = std::min(b.size(), f->text().size() - std::min(f->at, f->text().size()));
    std::copy_n(f->text().begin() + static_cast<std::ptrdiff_t>(std::min(f->at, f->text().size())), n, b.data());
    f->at += n;
    c.f.clock += speedOf(c.m).read * static_cast<double>(n);
    return c.give(Value::of(static_cast<long long>(n)));
}
Did put(Call& c, OpenFile& f, const Value& v) {
    if (!f.writes) return cannot(c, f.binary ? "write" : "not writable");
    if (f.binary ? !v.is(Sort::Bytes) : !v.is(Sort::Str))
        return needs(c, f.binary ? std::string("a bytes-like object is required, not '") + c.m.typeName(v) + "'" : std::string("write() argument must be str, not ") + c.m.typeName(v));
    const std::string s = f.binary ? static_cast<Bytes*>(v.o)->text() : static_cast<Str*>(v.o)->s;
    std::string&      t = *f.own;
    if (f.adds) f.at = t.size();
    const size_t end = f.at + s.size(), more = end > t.size() ? end - t.size() : 0;
    if (more > 0) c.m.hold(more);
    if (f.named && c.m.disk->bytes() + c.m.files.bytes() + more > c.m.disk->room) return full(c);
    if (f.at > t.size()) t.resize(f.at, '\0');
    t.replace(f.at, std::min(s.size(), t.size() - f.at), s);
    f.at = end;
    if (f.named) c.f.clock += speedOf(c.m).write * static_cast<double>(s.size()), ++c.m.disk->changes;
    long long n = static_cast<long long>(s.size());
    if (!f.binary) c.m.length(v, n);
    return c.give(Value::of(n));
}
Did fWrite(Call& c) {
    OpenFile* const f = fileOf(c);
    return !f ? Did::Raise : c.n < 1 ? needs(c, "write() needs something to write") : put(c, *f, c.pos[0]);
}
Did fWriteLines(Call& c) {
    OpenFile* const    f = fileOf(c);
    std::vector<Value> all;
    if (!f || (c.n > 0 && !c.m.iterate(c.pos[0], all))) return Did::Raise;
    for (const Value& v : all)
        if (put(c, *f, v) == Did::Raise) return Did::Raise;
    return c.nothing();
}
Did fSeek(Call& c) {
    OpenFile* const f = fileOf(c);
    if (!f) return Did::Raise;
    const long long to = c.whole(0, "offset", 0), from = c.whole(1, "whence", 0), at = to + (from == 1 ? static_cast<long long>(f->at) : from == 2 ? static_cast<long long>(f->text().size()) : 0);
    if (at < 0) return c.raise("ValueError", "negative seek position " + std::to_string(at));
    f->at = static_cast<size_t>(at);
    return c.give(Value::of(at));
}
Did fTell(Call& c) {
    OpenFile* const f = fileOf(c);
    return f ? c.give(Value::of(static_cast<long long>(f->at))) : Did::Raise;
}
Did fTruncate(Call& c) {
    OpenFile* const f = fileOf(c);
    if (!f) return Did::Raise;
    if (!f->writes) return cannot(c, "truncate");
    f->own->resize(std::min(f->own->size(), static_cast<size_t>(std::max(0ll, c.whole(0, "size", static_cast<long long>(f->at))))));
    return c.give(Value::of(static_cast<long long>(f->own->size())));
}
Did fValue(Call& c) {  // of a StringIO or a BytesIO
    OpenFile* const f = fileOf(c);
    if (!f) return Did::Raise;
    return c.give(f->binary ? c.m.data(f->text()) : c.m.str(f->text()));
}
Did fFlush(Call& c) { return fileOf(c) ? c.nothing() : Did::Raise; }
Did fClose(Call& c) {
    OpenFile& f = *static_cast<OpenFile*>(c.self.o);
    if (f.open && f.named && f.writes) c.f.clock += speedOf(c.m).open;
    f.open = false, f.own.reset(), f.put.reset();
    return c.nothing();
}
Did fEnter(Call& c) { return fileOf(c) ? c.give(c.self) : Did::Raise; }
Did fLeave(Call& c) { return fClose(c) == Did::Raise ? Did::Raise : c.give(Value::of(false)); }

const struct {
    const char* name;
    NativeFn    fn;
} kFile[] = {{"read", fRead}, {"readline", fReadLine}, {"readlines", fReadLines}, {"readinto", fReadInto}, {"write", fWrite}, {"writelines", fWriteLines}, {"seek", fSeek}, {"tell", fTell},
             {"truncate", fTruncate}, {"getvalue", fValue}, {"flush", fFlush}, {"close", fClose}, {"__enter__", fEnter}, {"__exit__", fLeave}};

template <bool binary>
Did inMemory(Call& c) {  // io.StringIO, io.BytesIO
    OpenFile& f = *c.m.make<OpenFile>(binary ? "_io.BytesIO" : "_io.StringIO");
    c.out       = Value::of(static_cast<Object*>(&f));
    f.binary = binary, f.reads = f.writes = true;
    f.own    = std::make_shared<std::string>();
    if (const Value* v = c.get(0, "initial_value"); v && !v->isNone()) {
        if (binary ? !v->is(Sort::Bytes) : !v->is(Sort::Str)) return needs(c, binary ? "BytesIO() needs bytes" : "StringIO() needs a text");
        *f.own = binary ? static_cast<Bytes*>(v->o)->text() : static_cast<Str*>(v->o)->s;
        c.m.hold(f.own->size());
    }
    return Did::Done;
}

// ---- os ---------------------------------------------------------------------------------------------------------------------------
bool nameIn(Call& c, int k, std::string& name) {
    if (c.n <= k || !c.pos[k].is(Sort::Str)) return needs(c, "the name of a file is needed"), false;
    return name = plainName(c.m, static_cast<Str*>(c.pos[k].o)->s), true;
}
bool isFolder(const Machine& m, const std::string& name) {
    if (name.empty() || name == "." || name == "/" || name == "/home/pi" || m.disk->folders.count(name)) return true;
    if (name[0] == '/' && m.language == Language::Python)
        for (const char* const p : kPlaces)
            if (std::strncmp(p, name.c_str(), name.size()) == 0 && p[name.size()] == '/') return true;
    for (const std::string& n : names(m))
        if (n.size() > name.size() && n[name.size()] == '/' && n.compare(0, name.size(), name) == 0) return true;
    return false;
}
Did oList(Call& c) {
    std::string of = c.m.where;
    if (c.n > 0 && !nameIn(c, 0, of)) return Did::Raise;
    if (mounted(c.m, of)) return asks(c, "_cards", "listdir", {c.m.str(of)});
    if (onWire(c.m, of)) return asks(c, "_sysfs", "listed", {c.m.str(of)});
    if (!isFolder(c.m, of)) return missing(c, of);
    std::set<std::string> found;
    const std::string     front = of.empty() || of == "." || of == "/" || of == "/home/pi" ? "" : of + "/";
    for (const std::string& n : names(c.m))
        if (n.compare(0, front.size(), front) == 0 && n[0] != '/') found.insert(n.substr(front.size(), n.find('/', front.size()) - front.size()));
    for (const std::string& n : c.m.disk->folders)
        if (n.compare(0, front.size(), front) == 0 && n.find('/', front.size()) == std::string::npos) found.insert(n.substr(front.size()));
    if (front.empty())
        for (const std::string& n : c.m.mounts) found.insert(n.substr(0, n.find('/')));
    std::vector<Value> v;
    for (const std::string& n : found) v.push_back(c.m.str(n));
    return c.give(c.m.list(std::move(v)));
}
Did oRemove(Call& c) {
    std::string name;
    if (!nameIn(c, 0, name)) return Did::Raise;
    if (mounted(c.m, name)) return asks(c, "_cards", "remove", {c.m.str(name)});
    if (!lies(c.m, name)) return missing(c, name);
    c.m.disk->written.erase(name), ++c.m.disk->changes;
    if (c.m.files.find(name)) c.m.disk->gone.insert(name);
    return c.nothing();
}
Did oRename(Call& c) {
    std::string from, to;
    if (!nameIn(c, 0, from) || !nameIn(c, 1, to)) return Did::Raise;
    if (mounted(c.m, from) || mounted(c.m, to)) return asks(c, "_cards", "rename", {c.m.str(from), c.m.str(to)});
    const std::string* const was = lies(c.m, from);
    if (!was) return missing(c, from);
    auto       copy  = std::make_shared<std::string>(*was);
    c.m.disk->written.erase(from), ++c.m.disk->changes;
    if (c.m.files.find(from)) c.m.disk->gone.insert(from);
    c.m.disk->written[to] = std::move(copy);
    return c.nothing();
}
Did oRemoveFolder(Call& c) {
    std::string name;
    if (!nameIn(c, 0, name)) return Did::Raise;
    if (mounted(c.m, name)) return asks(c, "_cards", "rmdir", {c.m.str(name)});
    if (!isFolder(c.m, name)) return missing(c, name);
    const auto inside = [&](const std::string& n) { return n.size() > name.size() && n[name.size()] == '/' && n.compare(0, name.size(), name) == 0; };
    const auto all    = names(c.m);
    if (std::any_of(all.begin(), all.end(), inside) || std::any_of(c.m.disk->folders.begin(), c.m.disk->folders.end(), inside)) return fails(c, "OSError", 39, "Directory not empty: " + c.m.repr(c.m.str(name)));
    return c.m.disk->folders.erase(name), c.nothing();
}
Did oMake(Call& c) {
    std::string name;
    if (!nameIn(c, 0, name)) return Did::Raise;
    if (mounted(c.m, name)) return asks(c, "_cards", "mkdir", {c.m.str(name)});
    if (isFolder(c.m, name) && !c.yes(-1, "exist_ok", false)) return fails(c, "FileExistsError", 17, "File exists: " + c.m.repr(c.m.str(name)));
    for (size_t at = name.find('/', 1); at != std::string::npos; at = name.find('/', at + 1)) c.m.disk->folders.insert(name.substr(0, at));  // (those around it)
    return c.m.disk->folders.insert(name), c.nothing();
}
Did oStat(Call& c) {
    std::string name;
    if (!nameIn(c, 0, name)) return Did::Raise;
    if (mounted(c.m, name)) return asks(c, "_cards", "stat", {c.m.str(name)});
    const std::string* const s = lies(c.m, name);
    if (!s && !isFolder(c.m, name)) return missing(c, name);
    std::vector<Value> v(10, Value::of(0));
    v[0] = Value::of(s ? 0x8000 : 0x4000), v[6] = Value::of(s ? static_cast<long long>(s->size()) : 0ll);
    return c.give(c.m.list(std::move(v), Sort::Tuple));
}
Did oWhere(Call& c) {
    const std::string& s = c.m.where;
    if (c.m.language == Language::MicroPython) return c.give(c.m.str("/" + s));
    return c.give(c.m.str(s.empty() ? "/home/pi" : s[0] == '/' ? s : "/home/pi/" + s));
}
Did oChange(Call& c) {  // os.chdir()
    std::string name;
    if (!nameIn(c, 0, name)) return Did::Raise;
    if (mounted(c.m, name)) return asks(c, "_cards", "chdir", {c.m.str(name)});
    if (!isFolder(c.m, name)) return missing(c, name);
    const bool home = name.empty() || name == "." || name == "/home/pi" || (name == "/" && c.m.language == Language::MicroPython);
    return c.m.where = home ? "" : name, c.nothing();
}
Did oGetEnv(Call& c) {
    const std::string name = c.n > 0 && c.pos[0].is(Sort::Str) ? static_cast<Str*>(c.pos[0].o)->s : "";
    return name == "HOME" ? c.give(c.m.str("/home/pi")) : name == "USER" ? c.give(c.m.str("pi")) : c.n > 1 ? c.give(c.pos[1]) : c.nothing();
}
Did oSystem(Call& c) { return c.n < 1 ? needs(c, "system() needs a command") : asks(c, "_shell", "system", {c.pos[0]}); }
Did pSize(Call& c) {
    std::string name;
    if (!nameIn(c, 0, name)) return Did::Raise;
    const std::string* const s = lies(c.m, name);
    return s ? c.give(Value::of(static_cast<long long>(s->size()))) : missing(c, name);
}
template <int what>
Did pIs(Call& c) {  // 0: anything, 1: a file, 2: a folder
    std::string name, text;
    if (!nameIn(c, 0, name)) return Did::Raise;
    if (onWire(c.m, name)) return asks(c, "_sysfs", "there", {c.m.str(name), Value::of(what)});
    return c.give(Value::of((what != 2 && (lies(c.m, name) || special(c.m, name, text))) || (what != 1 && isFolder(c.m, name))));
}
Did pJoin(Call& c) {
    std::string all;
    for (int k = 0; k < c.n; ++k) {
        if (!c.pos[k].is(Sort::Str)) return needs(c, "join() needs names");
        const std::string& s = static_cast<Str*>(c.pos[k].o)->s;
        if (!s.empty() && s[0] == '/') all.clear();
        if (!all.empty() && all.back() != '/') all += '/';
        all += s;
    }
    return c.give(c.m.str(all));
}
template <int what>
Did pPart(Call& c) {  // 0: basename, 1: dirname, 2: splitext, 3: abspath
    if (c.n < 1 || !c.pos[0].is(Sort::Str)) return needs(c, "the name of a file is needed");
    const std::string s    = static_cast<Str*>(c.pos[0].o)->s;
    const size_t      last = s.rfind('/'), dot = s.rfind('.');
    const bool        has  = dot != std::string::npos && dot > (last == std::string::npos ? 0 : last + 1);
    switch (what) {
        case 0: return c.give(c.m.str(last == std::string::npos ? s : s.substr(last + 1)));
        case 1: return c.give(c.m.str(last == std::string::npos ? "" : last == 0 ? "/" : s.substr(0, last)));
        case 2: return c.give(c.m.list({c.m.str(has ? s.substr(0, dot) : s), c.m.str(has ? s.substr(dot) : "")}, Sort::Tuple));
        default: {
            const std::string all = plainName(c.m, s);
            return c.give(c.m.str(!s.empty() && s[0] == '/' ? s : !all.empty() && all[0] == '/' ? all : "/home/pi/" + all));
        }
    }
}

// ---- json -----------------------------------------------------------------------------------------------------------------------------
struct Parser {
    Machine&           m;
    const std::string& s;
    size_t             at = 0;
    struct Wrong {
        std::string what;
        size_t      at;
    };
    void blanks() {
        while (at < s.size() && (s[at] == ' ' || s[at] == '\n' || s[at] == '\r' || s[at] == '\t')) ++at;
    }
    void letter(std::string& to, unsigned n) {
        if (n < 0x80) to += static_cast<char>(n);
        else if (n < 0x800) to += static_cast<char>(0xC0 | n >> 6), to += static_cast<char>(0x80 | (n & 63));
        else if (n < 0x10000) to += static_cast<char>(0xE0 | n >> 12), to += static_cast<char>(0x80 | (n >> 6 & 63)), to += static_cast<char>(0x80 | (n & 63));
        else to += static_cast<char>(0xF0 | n >> 18), to += static_cast<char>(0x80 | (n >> 12 & 63)), to += static_cast<char>(0x80 | (n >> 6 & 63)), to += static_cast<char>(0x80 | (n & 63));
    }
    unsigned four(size_t from) {
        unsigned n = 0;
        for (size_t k = from; k < from + 4; ++k) {
            const char c = k < s.size() ? s[k] : ' ';
            const int  d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) throw Wrong{"Invalid \\uXXXX escape", from};
            n = n * 16 + static_cast<unsigned>(d);
        }
        return n;
    }
    std::string text() {
        const size_t begin = at++;
        std::string  r;
        for (;; ++at) {
            if (at >= s.size()) throw Wrong{"Unterminated string starting at", begin};
            const char c = s[at];
            if (c == '"') return ++at, r;
            if (static_cast<unsigned char>(c) < 32) throw Wrong{"Invalid control character at", at};
            if (c != '\\') {
                r += c;
                continue;
            }
            const char e = ++at < s.size() ? s[at] : ' ';
            const char* const known = "\"\\/bfnrt";
            const char* const k     = std::strchr(known, e);
            if (e == 'u') {
                unsigned n = four(at + 1);
                at += 4;
                if (n >= 0xD800 && n < 0xDC00 && at + 2 < s.size() && s[at + 1] == '\\' && s[at + 2] == 'u') {
                    const unsigned low = four(at + 3);
                    if (low >= 0xDC00 && low < 0xE000) n = 0x10000 + ((n - 0xD800) << 10) + (low - 0xDC00), at += 6;
                }
                letter(r, n >= 0xD800 && n < 0xE000 ? '?' : n);
            } else if (e != '\0' && k) r += "\"\\/\b\f\n\r\t"[k - known];
            else throw Wrong{"Invalid \\escape", at - 1};
        }
    }
    Value value(int deep) {
        if (deep > 100) throw Trouble{"RecursionError", "maximum recursion depth exceeded"};
        blanks();
        const size_t from = at;
        const char   c    = at < s.size() ? s[at] : '\0';
        if (c == '"') return m.str(text());
        if (c == '[') {
            const Value held = m.list({});
            List&       l    = *static_cast<List*>(held.o);
            ++at, blanks();
            if (at < s.size() && s[at] == ']') return ++at, held;
            for (;;) {
                m.grow(l, 1);
                l.v.push_back(value(deep + 1));
                blanks();
                if (at < s.size() && s[at] == ']') return ++at, held;
                if (at >= s.size() || s[at] != ',') throw Wrong{"Expecting ',' delimiter", at};
                ++at;
            }
        }
        if (c == '{') {
            Dict* const d    = m.make<Dict>();
            const Value held = Value::of(static_cast<Object*>(d));
            ++at, blanks();
            if (at < s.size() && s[at] == '}') return ++at, held;
            for (;;) {
                blanks();
                if (at >= s.size() || s[at] != '"') throw Wrong{"Expecting property name enclosed in double quotes", at};
                const Value key = m.str(text());
                blanks();
                if (at >= s.size() || s[at] != ':') throw Wrong{"Expecting ':' delimiter", at};
                ++at;
                m.store(*d, key, value(deep + 1));
                blanks();
                if (at < s.size() && s[at] == '}') return ++at, held;
                if (at >= s.size() || s[at] != ',') throw Wrong{"Expecting ',' delimiter", at};
                ++at;
            }
        }
        const struct {
            const char* word;
            Value       v;
        } kWords[] = {{"null", Value::none()}, {"true", Value::of(true)}, {"false", Value::of(false)}, {"NaN", Value::of(std::nan(""))}, {"Infinity", Value::of(HUGE_VAL)}, {"-Infinity", Value::of(-HUGE_VAL)}};
        for (const auto& w : kWords)
            if (s.compare(at, std::strlen(w.word), w.word) == 0) return at += std::strlen(w.word), w.v;
        if (c == '-') ++at;
        const size_t digits = at;
        while (at < s.size() && s[at] >= '0' && s[at] <= '9' && !(at == digits + 1 && s[digits] == '0')) ++at;
        if (at == digits) throw Wrong{"Expecting value", from};
        bool whole = true;
        if (at + 1 < s.size() && s[at] == '.' && s[at + 1] >= '0' && s[at + 1] <= '9')
            for (whole = false, ++at; at < s.size() && s[at] >= '0' && s[at] <= '9';) ++at;
        if (at < s.size() && (s[at] == 'e' || s[at] == 'E')) {
            size_t k = at + 1;
            if (k < s.size() && (s[k] == '+' || s[k] == '-')) ++k;
            if (k < s.size() && s[k] >= '0' && s[k] <= '9')
                for (whole = false, at = k; at < s.size() && s[at] >= '0' && s[at] <= '9';) ++at;
        }
        const std::string number = s.substr(from, at - from);
        if (whole && number.size() < 19) return Value::of(static_cast<long long>(std::strtoll(number.c_str(), nullptr, 10)));
        return Value::of(m.kept(std::strtod(number.c_str(), nullptr)));
    }
};
Did parse(Call& c, const std::string& s) {
    Parser p{c.m, s};
    c.m.toil(s.size());
    c.f.clock += 40.0 * c.m.pace.instruction * static_cast<double>(s.size()) / 8.0;
    try {
        const Value v = p.value(0);
        p.blanks();
        if (p.at < s.size()) throw Parser::Wrong{"Extra data", p.at};
        return c.give(v);
    } catch (const Parser::Wrong& w) {
        if (c.m.language == Language::MicroPython) return c.raise("ValueError", "syntax error in JSON");
        const std::string before = s.substr(0, std::min(w.at, s.size()));
        const size_t      line   = before.rfind('\n');
        return c.raise("JSONDecodeError", w.what + ": line " + std::to_string(1 + std::count(before.begin(), before.end(), '\n')) + " column " + std::to_string(before.size() - (line == std::string::npos ? 0 : line + 1) + 1) + " (char " + std::to_string(w.at) + ")");
    }
}
Did jLoads(Call& c) {
    const Value* const v = c.get(0, "s");
    if (v && v->is(Sort::Str)) return parse(c, static_cast<Str*>(v->o)->s);
    if (v && v->is(Sort::Bytes)) return parse(c, static_cast<Bytes*>(v->o)->text());
    return needs(c, std::string("the JSON object must be str, bytes or bytearray, not ") + (v ? c.m.typeName(*v) : "nothing"));
}
Did jLoad(Call& c) {
    if (const Value* const fp = c.get(0, "fp"); fp && fp->is(Sort::Instance)) return asks(c, "_os", "_load", {*fp});
    if (!isFile(c.get(0, "fp"))) return needs(c, "load() needs an open file");
    c.self = *c.get(0, "fp");
    OpenFile* const f = fileOf(c);
    if (!f || !canRead(c, *f)) return Did::Raise;
    const std::string s = f->text().substr(std::min(f->at, f->text().size()));
    f->at = f->text().size();
    c.f.clock += speedOf(c.m).read * static_cast<double>(s.size());
    return parse(c, s);
}

bool isFloat(const Value& v) { return v.t == Value::tFloat || (v.t == Value::tReal && v.kind == Number::F64); }  // (np.float64 is one of Python's too, np.float32 is not)
struct Writer {
    explicit Writer(Machine& on) : m(on) {}
    Machine&    m;
    int         indent = -1;
    bool        sorted = false, ascii = true;
    std::string comma = ", ", colon = ": ", r;
    void text(const std::string& s) {
        r += '"';
        for (size_t i = 0; i < s.size(); ++i) {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            if (c == '"' || c == '\\') r += '\\', r += s[i];
            else if (c == '\n') r += "\\n";
            else if (c == '\r') r += "\\r";
            else if (c == '\t') r += "\\t";
            else if (c < 32 || (c == 127 && ascii)) code(c);
            else if (c < 0x80 || !ascii) r += s[i];
            else {
                const int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
                unsigned  u = c & (0x3Fu >> n);
                for (int k = 0; k < n && i + 1 < s.size(); ++k) u = u << 6 | (static_cast<unsigned char>(s[++i]) & 63u);
                if (u >= 0x10000) code(0xD800 + ((u - 0x10000) >> 10)), code(0xDC00 + ((u - 0x10000) & 0x3FF));
                else code(u);
            }
        }
        r += '"';
    }
    void code(unsigned u) {
        r += "\\u";
        for (int k = 12; k >= 0; k -= 4) r += "0123456789abcdef"[u >> k & 15];
    }
    void row(int deep) {
        if (indent >= 0) r += '\n', r.append(static_cast<size_t>(indent * deep), ' ');
    }
    void value(const Value& v, int deep) {
        if (deep > 100) throw Trouble{"ValueError", "Circular reference detected"};
        m.toil(16);
        if (v.isNone()) r += "null";
        else if (v.t == Value::tBool) r += v.i ? "true" : "false";
        else if (isFloat(v) && !std::isfinite(v.f)) r += std::isnan(v.f) ? "NaN" : v.f > 0.0 ? "Infinity" : "-Infinity";
        else if (v.t == Value::tInt || isFloat(v)) r += m.show(v);
        else if (v.is(Sort::Str)) text(static_cast<Str*>(v.o)->s);
        else if (v.is(Sort::List) || v.is(Sort::Tuple)) {
            const std::vector<Value>& all = static_cast<List*>(v.o)->v;
            r += '[';
            for (size_t k = 0; k < all.size(); ++k) {
                if (k) r += comma;
                row(deep + 1), value(all[k], deep + 1);
            }
            if (!all.empty()) row(deep);
            r += ']';
        } else if (v.is(Sort::Dict)) {
            std::vector<std::pair<std::string, Value>> all;
            for (const auto& [k, x] : static_cast<Dict*>(v.o)->v) {
                if (!k.is(Sort::Str) && !k.isNone() && !isFloat(k) && k.t != Value::tInt && k.t != Value::tBool) throw Trouble{"TypeError", std::string("keys must be str, int, float, bool or None, not ") + m.typeName(k)};
                all.emplace_back(k.is(Sort::Str) ? static_cast<Str*>(k.o)->s : k.isNone() ? "null" : k.t == Value::tBool ? (k.i ? "true" : "false") : m.show(k), x);
            }
            if (sorted) std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            r += '{';
            for (size_t k = 0; k < all.size(); ++k) {
                if (k) r += comma;
                row(deep + 1), text(all[k].first), r += colon, value(all[k].second, deep + 1);
            }
            if (!all.empty()) row(deep);
            r += '}';
        } else {
            const std::string is = m.typeName(v);
            throw Trouble{"TypeError", "Object of type " + (is.compare(0, 6, "numpy.") == 0 ? is.substr(6) : is) + " is not JSON serializable"};
        }
    }
};
bool written(Call& c, std::string& s) {
    const Value* const v = c.get(0, "obj");
    if (!v) return needs(c, "dumps() needs a value"), false;
    Writer w(c.m);
    if (const Value* i = c.get(-1, "indent"); i && i->whole()) w.indent = static_cast<int>(std::clamp(i->i, 0ll, 40ll)), w.comma = ",";
    w.sorted = c.yes(-1, "sort_keys", false), w.ascii = c.yes(-1, "ensure_ascii", c.m.language == Language::Python);
    if (const Value* p = c.get(-1, "separators"); p && (p->is(Sort::Tuple) || p->is(Sort::List)) && static_cast<List*>(p->o)->v.size() == 2) {
        const std::vector<Value>& two = static_cast<List*>(p->o)->v;
        if (two[0].is(Sort::Str) && two[1].is(Sort::Str)) w.comma = static_cast<Str*>(two[0].o)->s, w.colon = static_cast<Str*>(two[1].o)->s;
    }
    w.value(*v, 0);
    c.f.clock += 5.0 * c.m.pace.instruction * static_cast<double>(w.r.size());
    s = std::move(w.r);
    return true;
}
Did jDumps(Call& c) {
    std::string s;
    return written(c, s) ? c.give(c.m.str(s)) : Did::Raise;
}
Did jDump(Call& c) {
    std::string        s;
    const Value* const to = c.get(1, "fp");
    if (!isFile(to) && !(to && to->is(Sort::Instance))) return needs(c, "dump() needs an open file");
    const Value fp = *to;
    if (!written(c, s)) return Did::Raise;
    if (!isFile(&fp)) return asks(c, "_os", "_dump", {fp, c.m.str(s)});
    c.self = fp;
    OpenFile* const f = fileOf(c);
    if (!f || put(c, *f, c.m.str(s)) == Did::Raise) return Did::Raise;
    return c.nothing();
}

const std::vector<Entry> kOs     = {{"listdir", oList, 0, 0}, {"remove", oRemove, 0, 0}, {"unlink", oRemove, 0, 0}, {"rename", oRename, 0, 0}, {"replace", oRename, 0, 0}, {"mkdir", oMake, 0, 0}, {"makedirs", oMake, 0, 0},
                                    {"rmdir", oRemoveFolder, 0, 0},
                                    {"stat", oStat, 0, 0}, {"getcwd", oWhere, 0, 0}, {"chdir", oChange, 0, 0}, {"getenv", oGetEnv, 0, 0}, {"system", oSystem, 0, 0}};
const std::vector<Entry> kOsPath = {{"exists", pIs<0>, 0, 0}, {"isfile", pIs<1>, 0, 0}, {"isdir", pIs<2>, 0, 0}, {"getsize", pSize, 0, 0}, {"join", pJoin, 0, 0}, {"basename", pPart<0>, 0, 0}, {"dirname", pPart<1>, 0, 0},
                                    {"splitext", pPart<2>, 0, 0}, {"abspath", pPart<3>, 0, 0}};
const std::vector<Entry> kIo     = {{"open", fileOpen, 0, 0}, {"StringIO", inMemory<false>, 0, 0}, {"BytesIO", inMemory<true>, 0, 0}};
const std::vector<Entry> kJson   = {{"loads", jLoads, 0, 0}, {"load", jLoad, 0, 0}, {"dumps", jDumps, 0, 0}, {"dump", jDump, 0, 0}};

}  // namespace

const std::string* fileNamed(const Machine& m, const std::string& path) { return lies(m, plainName(m, path)); }
std::string plainPath(const Machine& m, const std::string& path) { return plainName(m, path); }
const std::vector<Entry>& osEntries() { return kOs; }
const std::vector<Entry>& osPathEntries() { return kOsPath; }
const std::vector<Entry>& ioEntries() { return kIo; }
const std::vector<Entry>& jsonEntries() { return kJson; }

NativeFn fileMethod(const std::string& name) {
    for (const auto& k : kFile)
        if (name == k.name) return k.fn;
    return nullptr;
}
bool fileAttribute(Machine& m, const Gadget& g, const std::string& name, Value& out) {
    const OpenFile& f = static_cast<const OpenFile&>(g);
    if (name == "closed") return out = Value::of(!f.open), true;
    if (name == "name" && f.named) return out = m.str(f.path), true;
    if (name == "mode" && f.named) return out = m.str(f.mode), true;
    return false;
}
// The next line of a file that a loop goes over; false: there is none.
bool fileLine(Machine& m, Gadget& g, Value& out) {
    OpenFile& f = static_cast<OpenFile&>(g);
    if (!f.open) throw Trouble{"ValueError", "I/O operation on closed file."};
    if (!f.reads) throw Trouble{"UnsupportedOperation", "not readable"};
    if (f.at >= f.text().size()) return false;
    const size_t      end  = lineEnd(f);
    const std::string line = f.text().substr(f.at, end - f.at);
    f.at = end;
    return out = f.binary ? m.data(line) : m.str(line), true;
}
bool filePrint(Call& c, const Value& to, const std::string& s) {  // print(..., file=f); false: an exception
    if (!isFile(&to)) return true;
    c.self = to;
    OpenFile* const f = fileOf(c);
    return f && put(c, *f, c.m.str(s)) != Did::Raise;
}
bool specialFile(const Machine& m, const std::string& path, std::string& text) { return special(m, path, text); }

Did fileOpen(Call& c) {
    std::string        name;
    const Value* const given = c.get(0, "file");
    if (!given || !given->is(Sort::Str)) return needs(c, "open() needs the name of a file");
    name = plainName(c.m, static_cast<Str*>(given->o)->s);
    const Value* const how = c.get(1, "mode");
    OpenFile&          f   = *c.m.make<OpenFile>("_io.TextIOWrapper");
    const Value        held = Value::of(static_cast<Object*>(&f));
    f.mode = how && how->is(Sort::Str) ? static_cast<Str*>(how->o)->s : "r";
    f.path = static_cast<Str*>(given->o)->s, f.named = true;
    char way = 0;
    for (char k : f.mode) {
        if (k == 'b') f.binary = true;
        else if (k == '+') f.reads = f.writes = true;
        else if (k == 'r' || k == 'w' || k == 'a' || k == 'x') way = way ? '?' : k;
        else if (k != 't') way = '?';
    }
    if (way == 0 || way == '?') return c.raise("ValueError", "invalid mode: '" + f.mode + "'");
    if (mounted(c.m, name)) return asks(c, "_cards", "open_", {c.m.str(name), c.m.str(f.mode)});
    (way == 'r' ? f.reads : f.writes) = true;
    f.adds = way == 'a';
    c.f.clock += speedOf(c.m).open;
    if (way == 'r' && onWire(c.m, name)) return asks(c, "_sysfs", "opened", {c.m.str(name), c.m.str(f.mode)});
    if (isFolder(c.m, name)) return fails(c, "IsADirectoryError", 21, "Is a directory: " + c.m.repr(*given));
    std::string told;
    const std::string* there = lies(c.m, name);
    if (!there && special(c.m, name, told)) there = &told;
    if (way == 'r' && !there) return missing(c, f.path);
    if (way == 'x' && there) return fails(c, "FileExistsError", 17, "File exists: " + c.m.repr(*given));
    if (const size_t up = name.rfind('/'); f.writes && !there && up != std::string::npos && up > 0 && !isFolder(c.m, name.substr(0, up))) return missing(c, f.path);
    if (f.writes) {
        std::shared_ptr<std::string>& own = c.m.disk->written[name];
        if (!own) own = std::make_shared<std::string>(way == 'r' || way == 'a' ? (there ? *there : std::string()) : std::string());
        else if (way == 'w') own->clear();
        c.m.disk->gone.erase(name), ++c.m.disk->changes;
        f.own = own;
        if (f.adds) f.at = own->size();
    } else if (const auto k = c.m.disk->written.find(name); k != c.m.disk->written.end()) f.own = k->second;
    else if (there == &told) f.own = std::make_shared<std::string>(told);
    else f.put = c.m.files.all().at(name);
    if (f.binary) f.name = "_io.BufferedReader";
    return c.give(held);
}

}  // namespace ckt
