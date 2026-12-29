// app/lab_python.cpp - this computer's own Python runs the program of a Raspberry Pi (see lab_python.hpp)
//
// The program becomes a file in a folder of its own, and python.exe a process that ends with this one. Two pairs of pipes
// lead to it. Over one go the messages of circuit/outside.cpp: each question of a thread there has its answer. The other
// one is its standard input and output: in go the events that it did not ask for, out comes whatever its packages print
// past Python.
#include "lab_python.hpp"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>

namespace dpapp {

namespace {

constexpr size_t kLongest = 256u << 20;  // bytes of a message

constexpr double kUnseen  = 0.5;         // s that nobody looks after it: then it may rest

const std::wstring& workshop() {
    static const Workshop w(L"Double Pendulum programs");
    return w.path();
}
// The folders in there are called "circuit-part". What programs have written there earlier stays: somebody may want it.
int before() {
    static const int most = [] {
        int              n = 0;
        WIN32_FIND_DATAW f{};
        const HANDLE     h = FindFirstFileW((workshop() + L"\\*-*").c_str(), &f);
        if (h == INVALID_HANDLE_VALUE) return n;
        do n = std::max(n, _wtoi(f.cFileName));
        while (FindNextFileW(h, &f));
        FindClose(h);
        return n;
    }();
    return most;
}

double seconds() {
    static const double each = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return 1.0 / static_cast<double>(f.QuadPart);
    }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return static_cast<double>(t.QuadPart) * each;
}

// Does this thread of another process want to go on, and only waits until this computer has time for it? Windows says it
// of all threads at once: one entry for each process, and one for each of its threads behind it.
struct ProcessEntry {
    ULONG         next, threads;
    LARGE_INTEGER times[6];
    USHORT        nameLength, nameRoom;
    void*         name;
    LONG          priority;
    void *        id, *parent;
    ULONG         handles, session;
    void*         key;
    SIZE_T        sizes[2];
    ULONG         faults;
    SIZE_T        more[9];
    LARGE_INTEGER work[6];
};
struct ThreadEntry {
    LARGE_INTEGER times[3];
    ULONG         waited;
    void *        start, *process, *id;
    LONG          priority, base;
    ULONG         switches, state, why;
};
static_assert(sizeof(ProcessEntry) == (sizeof(void*) == 8 ? 256 : 184) && sizeof(ThreadEntry) == (sizeof(void*) == 8 ? 80 : 64));
bool wantsToRun(DWORD process, DWORD thread) {
    using Query              = LONG(WINAPI*)(int, void*, ULONG, ULONG*);
    static const Query query = [] {
        const HMODULE nt = GetModuleHandleW(L"ntdll.dll");
        return nt ? reinterpret_cast<Query>(reinterpret_cast<void*>(GetProcAddress(nt, "NtQuerySystemInformation"))) : nullptr;
    }();
    static std::vector<LARGE_INTEGER> room(1 << 16);  // (aligned as Windows wants it)
    if (!query) return false;
    ULONG size = 0;
    for (int k = 0;; ++k) {
        const LONG r = query(5, room.data(), static_cast<ULONG>(room.size() * sizeof room[0]), &size);
        if (r >= 0) break;
        if (r != static_cast<LONG>(0xC0000004) || k > 5) return false;  // (it was too small)
        room.resize(size / sizeof room[0] + 8192);
    }
    const auto* const all = reinterpret_cast<const unsigned char*>(room.data());
    for (size_t at = 0; at + sizeof(ProcessEntry) <= size;) {
        const auto& p = *reinterpret_cast<const ProcessEntry*>(all + at);
        if (static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(p.id)) == process) {
            for (size_t k = 0; k < p.threads && at + sizeof(ProcessEntry) + (k + 1) * sizeof(ThreadEntry) <= size; ++k) {
                const auto& t = *reinterpret_cast<const ThreadEntry*>(all + at + sizeof(ProcessEntry) + k * sizeof(ThreadEntry));
                if (static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(t.id)) == thread) return t.state >= 1 && t.state <= 7 && t.state != 4 && t.state != 5 && t.state != 6;  // ready, running, next
            }
            return false;
        }
        if (p.next == 0) break;
        at += p.next;
    }
    return false;
}

std::string framed(const std::string& message) {
    std::string s;
    for (int k = 0; k < 4; ++k) s += static_cast<char>((message.size() >> (8 * k)) & 255);
    return s + message;
}

class Process : public ckt::Link {
public:
    explicit Process(const Child::Order& o) {
        if (!child_.start(o)) return;
        started_  = true;
        listener_ = std::thread([this] {
            char buf[4096];
            while (const size_t n = child_.read(buf, sizeof buf)) {
                const std::lock_guard<std::mutex> lock(door_);
                if (said_.size() < (1u << 20)) said_.append(buf, n);
            }
        });
        writer_ = std::thread([this] { write(); });
    }
    ~Process() override {
        {
            const std::lock_guard<std::mutex> lock(door_);
            over_ = true;
        }
        more_.notify_all();
        child_.stop();
        if (listener_.joinable()) listener_.join();
        if (writer_.joinable()) writer_.join();
        for (const auto& t : threads_) CloseHandle(t.second);
    }
    Process(const Process&)            = delete;
    Process& operator=(const Process&) = delete;
    bool started() const { return started_; }

    void send(const std::string& message, bool event) override {
        const std::string s = framed(message);
        // A short answer goes at once: somebody waits for it there, and the pipe has room. This program must never wait for that one.
        if (!event && s.size() < 32768 && large_ == 0) return void(child_.tell(s.data(), s.size()));
        {
            const std::lock_guard<std::mutex> lock(door_);
            if (!event) ++large_;
            out_.push_back({s, event});
        }
        more_.notify_all();
    }
    bool next(std::string& message) override {
        seen_ = seconds();
        if (slow_.exchange(false)) child_.slow(false);
        for (;;) {
            if (in_.size() - at_ >= 4) {
                size_t n = 0;
                for (int k = 3; k >= 0; --k) n = n << 8 | static_cast<unsigned char>(in_[at_ + static_cast<size_t>(k)]);
                if (n > kLongest) return dead_ = true, false;
                if (in_.size() - at_ >= 4 + n) {
                    message.assign(in_, at_ + 4, n);
                    at_ += 4 + n;
                    if (at_ == in_.size()) in_.clear(), at_ = 0;
                    return true;
                }
            }
            if (dead_) return false;
            const long long n = child_.ready();
            if (n < 0) dead_ = true;
            if (n <= 0) return false;
            if (at_ > 0) in_.erase(0, at_), at_ = 0;
            const size_t had = in_.size();
            in_.resize(had + static_cast<size_t>(n));
            in_.resize(had + child_.hear(&in_[had], static_cast<size_t>(n)));
        }
    }
    void wait(double s) override {
        const double until = seconds() + s;
        while (!dead_ && child_.ready() == 0 && seconds() < until)
            for (int k = 0; k < 20; ++k) _mm_pause();
    }
    bool        gone() override { return dead_; }
    std::string loose() override {
        std::string s;
        const std::lock_guard<std::mutex> lock(door_);
        s.swap(said_);
        return s;
    }
    std::uint64_t spent(long long thread) override {
        ULONG64 n = 0;
        if (thread == 0) return QueryProcessCycleTime(child_.process(), &n) ? n : 0;
        auto it = threads_.find(thread);
        if (it == threads_.end()) {
            HANDLE h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(thread));
            if (h && GetProcessIdOfThread(h) != GetProcessId(child_.process())) CloseHandle(h), h = nullptr;  // (it is none of its own)
            if (!h) return 0;
            it = threads_.emplace(thread, h).first;
        }
        return QueryThreadCycleTime(it->second, &n) ? n : 0;
    }
    bool rests(long long thread) override { return !wantsToRun(GetProcessId(child_.process()), static_cast<DWORD>(thread)); }
    double now() override { return seconds(); }

private:
    void write() {
        std::unique_lock<std::mutex> lock(door_);
        for (;;) {
            const bool some = more_.wait_for(lock, std::chrono::milliseconds(250), [this] { return over_ || !out_.empty(); });
            if (over_) return;
            // While the circuit stands still, or is out of sight, an endless loop there would heat this computer for nothing.
            if (!slow_ && seconds() - seen_ > kUnseen) child_.slow(true), slow_ = true;
            if (!some) continue;
            const auto [s, event] = std::move(out_.front());
            out_.pop_front();
            lock.unlock();
            const bool ok = event ? child_.write(s.data(), s.size()) : child_.tell(s.data(), s.size());
            lock.lock();
            if (!event) --large_;
            if (!ok) return;
        }
    }
    Child             child_;
    bool              started_ = false, dead_ = false;
    std::string       in_;              // what has come and is not read yet: from at_ on
    size_t            at_ = 0;
    std::map<long long, HANDLE> threads_;
    std::thread       listener_, writer_;
    std::mutex        door_;            // of what follows
    std::condition_variable more_;
    std::string       said_;
    std::deque<std::pair<std::string, bool>> out_;  // events, and long answers
    std::atomic<int>  large_{0};        // answers among them: later ones must not overtake them
    bool              over_ = false;
    std::atomic<double> seen_{seconds()};  // when the circuit looked for messages last
    std::atomic<bool> slow_{false};
};

// "3.11" of a key like "3.11-32"
int versionOf(const wchar_t* name) {
    int a = 0, b = 0;
    const wchar_t* p = name;
    while (*p >= L'0' && *p <= L'9') a = a * 10 + (*p++ - L'0');
    if (*p == L'.') ++p;
    while (*p >= L'0' && *p <= L'9') b = b * 10 + (*p++ - L'0');
    return a * 100 + b;
}
std::wstring installed(HKEY root) {  // the newest one that has told Windows where it is (PEP 514)
    HKEY         all = nullptr;
    std::wstring best;
    int          newest = 307;
    if (RegOpenKeyExW(root, L"Software\\Python\\PythonCore", 0, KEY_READ | KEY_WOW64_64KEY, &all) != ERROR_SUCCESS) return best;
    for (DWORD k = 0;; ++k) {
        wchar_t name[100];
        DWORD   n = 100;
        if (RegEnumKeyExW(all, k, name, &n, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        wchar_t path[MAX_PATH + 1] = {};
        DWORD   size = sizeof path - sizeof(wchar_t);
        const std::wstring key = std::wstring(name) + L"\\InstallPath";
        if (versionOf(name) <= newest || RegGetValueW(all, key.c_str(), L"ExecutablePath", RRF_RT_REG_SZ, nullptr, path, &size) != ERROR_SUCCESS || !isFile(path)) continue;
        best = path, newest = versionOf(name);
    }
    RegCloseKey(all);
    return best;
}

}  // namespace

const std::wstring& PythonDoor::python() {
    static const std::wstring found = [] {
        // The one that a command line would find; but not Windows' own stand-in for it, an empty file that opens the Store.
        const std::wstring path = environmentOf(L"PATH");
        for (size_t at = 0; at < path.size();) {
            const size_t       end    = std::min(path.find(L';', at), path.size());
            const std::wstring folder = path.substr(at, end - at), file = folder + (folder.empty() || folder.back() == L'\\' ? L"" : L"\\") + L"python.exe";
            at = end + 1;
            WIN32_FILE_ATTRIBUTE_DATA a{};
            if (folder.size() > 2 && folder[1] == L':' && GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &a) && !(a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && a.nFileSizeLow > 0) return file;
        }
        const std::wstring own = installed(HKEY_CURRENT_USER);
        return own.empty() ? installed(HKEY_LOCAL_MACHINE) : own;
    }();
    return found;
}

bool PythonDoor::allowed(const std::string& text, const ckt::Files& files) const {
    return std::any_of(allowed_.begin(), allowed_.end(), [&](const auto& p) { return p.first == text && p.second == files; });
}
void PythonDoor::allow(const std::string& text, const ckt::Files& files) {
    if (allowed(text, files)) return;
    allowed_.emplace_back(text, files);
    if (allowed_.size() > 200) allowed_.erase(allowed_.begin());
}
bool PythonDoor::may(const std::string& text, const ckt::Files& files, std::string& why) {
    if (python().empty()) return why = "there is no Python on this computer (it is free, from python.org), so this program can only run in the lab's own", false;
    return why.clear(), allowed(text, files);
}
std::wstring PythonDoor::place(int part) const { return workshop() + L"\\" + std::to_wstring(before() + circuit_) + L"-" + std::to_wstring(part); }
std::wstring PythonDoor::folderOf(int part) const {
    const std::wstring at = workshop().empty() ? L"" : place(part);
    return GetFileAttributesW(at.c_str()) == INVALID_FILE_ATTRIBUTES ? L"" : at;
}

// The names in a circuit's file are only names: none of them leads out of its folder, or takes the place of the program that
// is to be seen (to Windows, MAIN.PY is the same file).
static bool harmless(const std::string& name) {
    if (_stricmp(name.c_str(), "main.py") == 0 || name.size() > 200 || name.find_first_of("\\:*?\"<>|") != std::string::npos) return false;
    for (size_t at = 0; at <= name.size();) {
        const size_t end = std::min(name.find('/', at), name.size());
        if (end == at || name[at] == '.' || name[end - 1] == ' ' || name[end - 1] == '.') return false;
        at = end + 1;
    }
    return std::none_of(name.begin(), name.end(), [](char c) { return static_cast<unsigned char>(c) < 32; });
}
static std::wstring pathIn(const std::wstring& at, const std::string& name) {
    std::wstring s = at + L"\\" + fromUtf8(name);
    std::replace(s.begin() + static_cast<std::ptrdiff_t>(at.size()), s.end(), L'/', L'\\');
    return s;
}
// When it was written and how long it is, in one number: two changes within some ms can have the same time. 0: there is no such file.
static std::uint64_t writtenAt(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) return 0;
    const std::uint64_t when = static_cast<std::uint64_t>(a.ftLastWriteTime.dwHighDateTime) << 32 | a.ftLastWriteTime.dwLowDateTime, size = static_cast<std::uint64_t>(a.nFileSizeHigh) << 32 | a.nFileSizeLow;
    return std::max<std::uint64_t>(1, when * 1099511628211ull ^ size);
}
PythonDoor::~PythonDoor() {
    for (const auto& [at, copies] : put_) {
        for (const auto& [name, since] : copies) {
            const std::wstring path = pathIn(at, name);
            if (since != 0 && writtenAt(path) == since) DeleteFileW(path.c_str());
            for (size_t k = name.rfind('/'); k != std::string::npos && k > 0; k = name.rfind('/', k - 1)) RemoveDirectoryW(pathIn(at, name.substr(0, k)).c_str());  // (if nothing is left in it)
        }
        // (A program that was stopped just now has its folder open for some moments yet.)
        for (int k = 0; k < 20 && !RemoveDirectoryW(at.c_str()) && GetLastError() == ERROR_SHARING_VIOLATION; ++k) Sleep(5);
    }
}
std::unique_ptr<ckt::Link> PythonDoor::open(int part, const std::string& text, const ckt::Files& files, const ckt::Abode& like) {
    if (python().empty() || workshop().empty() || !allowed(text, files)) return nullptr;
    const std::wstring at = place(part), side = workshop() + L"\\the lab.py";
    CreateDirectoryW(at.c_str(), nullptr);
    bool  ok  = writeAll(side, pythonSide()) && writeAll(at + L"\\main.py", text);
    auto& put = put_[at];
    for (const auto& p : put)
        if (p.first != "main.py" && !files.find(p.first)) DeleteFileW(pathIn(at, p.first).c_str());  // (somebody has taken it off the computer)
    put.clear(), put["main.py"] = writtenAt(at + L"\\main.py");
    for (const auto& [name, bytes] : files.all()) {
        if (!harmless(name)) continue;
        for (size_t k = name.find('/'); k != std::string::npos; k = name.find('/', k + 1)) CreateDirectoryW(pathIn(at, name.substr(0, k)).c_str(), nullptr);
        ok = writeAll(pathIn(at, name), *bytes) && ok;
        put[name] = writtenAt(pathIn(at, name));
    }
    if (!ok) return nullptr;
    Child::Order o;
    o.program = python(), o.arguments = {L"-X", L"utf8", L"-B", L"-u", side, L"main.py"}, o.folder = at, o.linked = true, o.memory = like.memory;
    // As many threads as this Raspberry Pi has cores, for the packages that would take all there are here.
    for (const wchar_t* n : {L"OMP_NUM_THREADS", L"OPENBLAS_NUM_THREADS", L"MKL_NUM_THREADS", L"NUMEXPR_NUM_THREADS", L"OPENCV_FOR_THREADS_NUM"}) o.environment.emplace_back(n, std::to_wstring(like.cores));
    // And vectors of 128 bits, which is what its processor computes with: else a product of matrices would seem to take it no time.
    for (const auto& [name, to] : {std::pair{L"OPENBLAS_CORETYPE", L"Nehalem"}, {L"MKL_ENABLE_INSTRUCTIONS", L"SSE4_2"}, {L"ONEDNN_MAX_CPU_ISA", L"SSE41"}, {L"ATEN_CPU_CAPABILITY", L"default"},
                                {L"NPY_DISABLE_CPU_FEATURES", L"X86_V3 X86_V4 AVX2 FMA3 AVX512F AVX512CD AVX512_SKX AVX512_CLX AVX512_CNL AVX512_ICL AVX512_SPR"}})
        o.environment.emplace_back(name, to);
    auto p = std::make_unique<Process>(o);
    if (!p->started()) return nullptr;
    return p;
}

}  // namespace dpapp
