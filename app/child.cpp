// app/child.cpp - another program that works for this one, unseen (see child.hpp)
#include "child.hpp"

#include <map>

namespace dpapp {

namespace {

// As Windows takes a command line apart again: quotation marks around it, and before those within it a backslash.
std::wstring quoted(const std::wstring& s) {
    if (!s.empty() && s.find_first_of(L" \t\"") == std::wstring::npos) return s;
    std::wstring r = L"\"";
    size_t       slashes = 0;
    for (wchar_t c : s) {
        if (c == L'"') r.append(slashes + 1, L'\\');
        slashes = c == L'\\' ? slashes + 1 : 0;
        r += c;
    }
    r.append(slashes, L'\\');
    return r + L"\"";
}

struct NoCase {
    bool operator()(const std::wstring& a, const std::wstring& b) const { return _wcsicmp(a.c_str(), b.c_str()) < 0; }
};
std::wstring environmentWith(const std::vector<std::pair<std::wstring, std::wstring>>& more) {
    std::map<std::wstring, std::wstring, NoCase> all;
    if (wchar_t* const own = GetEnvironmentStringsW()) {
        for (const wchar_t* p = own; *p; p += std::wcslen(p) + 1) {
            const std::wstring s  = p;
            const size_t       eq = s.find(L'=', 1);  // (the names of some begin with one)
            if (eq != std::wstring::npos) all[s.substr(0, eq)] = s.substr(eq + 1);
        }
        FreeEnvironmentStringsW(own);
    }
    for (const auto& [name, value] : more) all[name] = value;
    std::wstring block;
    for (const auto& [name, value] : all) block += name + L"=" + value + L'\0';
    return block + L'\0';
}

void shut(HANDLE& h) {
    if (h) CloseHandle(h);
    h = nullptr;
}

}  // namespace

std::wstring environmentOf(const wchar_t* name) {
    const DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
    if (n == 0) return L"";
    std::wstring s(n, L'\0');
    s.resize(GetEnvironmentVariableW(name, &s[0], n));
    return s;
}
bool isFile(const std::wstring& path) {
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
bool isFolder(const std::wstring& path) {
    const DWORD a = path.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool writeAll(const std::wstring& path, const std::string& bytes) {
    // It may be there already; and while a virus scanner still looks at the one before, it cannot be written.
    FILE* f = nullptr;
    for (int k = 0; !f; ++k) {
        if (isFile(path) && readAll(path) == bytes) return true;
        if (f = openFile(path, L"wb"); f) break;
        if (k == 60) return false;
        Sleep(k < 10 ? 5 : 20);
    }
    const bool ok = fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    return fclose(f) == 0 && ok;
}
std::string readAll(const std::wstring& path) {
    std::string s;
    FILE*       f = openFile(path, L"rb");
    if (!f) return s;
    std::vector<char> some(1u << 16);
    size_t            n;
    while ((n = fread(some.data(), 1, some.size(), f)) > 0 && s.size() < (64u << 20)) s.append(some.data(), n);
    fclose(f);
    return s;
}

Workshop::Workshop(const std::wstring& name) {
    wchar_t temp[MAX_PATH + 1] = {};
    if (GetTempPathW(MAX_PATH, temp) == 0) return;
    for (int k = 1; k <= 20 && path_.empty(); ++k) {
        const std::wstring at = std::wstring(temp) + name + L" " + std::to_wstring(k);
        CreateDirectoryW(at.c_str(), nullptr);
        lock_ = CreateFileW((at + L"\\in use").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        if (lock_ != INVALID_HANDLE_VALUE) path_ = at;
    }
}
Workshop::~Workshop() {
    if (lock_ != INVALID_HANDLE_VALUE) CloseHandle(lock_);
}

long long Child::ready() const {
    DWORD n = 0;
    return PeekNamedPipe(linkOut_, nullptr, 0, nullptr, &n, nullptr) ? static_cast<long long>(n) : -1;
}

bool Child::start(const Order& o) {
    const std::lock_guard<std::mutex> lock(door_);
    if (process_ || stopped_) return false;
    // Its ends of the pipes are the only things of this program that it gets hold of.
    HANDLE theirs[4]  = {};
    bool   ok         = true;
    const auto pipe   = [&](HANDLE& ours, int k, bool toIt) {
        HANDLE r = nullptr, w = nullptr;
        if (!CreatePipe(&r, &w, nullptr, 1 << 16)) return void(ok = false);
        ours = toIt ? w : r, theirs[k] = toIt ? r : w;
        ok = SetHandleInformation(theirs[k], HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT) && ok;
    };
    pipe(in_, 0, true), pipe(out_, 1, false);
    if (o.linked) pipe(linkIn_, 2, true), pipe(linkOut_, 3, false);
    auto environment = o.environment;
    if (o.linked) environment.emplace_back(L"DP_LINK", std::to_wstring(reinterpret_cast<std::uintptr_t>(theirs[2])) + L"," + std::to_wstring(reinterpret_cast<std::uintptr_t>(theirs[3])));
    std::wstring block = environmentWith(environment), line = quoted(o.program);
    for (const std::wstring& a : o.arguments) line += L" " + quoted(a);

    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<char> room(size);
    auto* const       list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(room.data());
    ok = ok && InitializeProcThreadAttributeList(list, 1, 0, &size);
    const bool listed = ok;
    ok = ok && UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, theirs, (o.linked ? 4 : 2) * sizeof(HANDLE), nullptr, nullptr);
    job_ = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;  // (nothing goes on when this program is gone)
    if (o.memory > 0.0) limits.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_JOB_MEMORY, limits.JobMemoryLimit = static_cast<SIZE_T>(std::min(o.memory, 0.99 * static_cast<double>(~SIZE_T{0})));
    ok = ok && job_ && SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limits, sizeof limits);
    PROCESS_INFORMATION p{};
    if (ok) {
        STARTUPINFOEXW s{};
        s.StartupInfo.cb         = sizeof s;
        s.StartupInfo.dwFlags    = STARTF_USESTDHANDLES;
        s.StartupInfo.hStdInput  = theirs[0];
        s.StartupInfo.hStdOutput = s.StartupInfo.hStdError = theirs[1];
        s.lpAttributeList        = list;
        ok = CreateProcessW(o.program.c_str(), &line[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT, &block[0],
                            o.folder.empty() ? nullptr : o.folder.c_str(), &s.StartupInfo, &p) != FALSE;
    }
    if (listed) DeleteProcThreadAttributeList(list);
    for (HANDLE& h : theirs) shut(h);
    if (!ok) return false;
    process_ = p.hProcess;
    // A program without a window: else Windows gives it after a while less speed, and wakes its threads up to 16 ms late.
    PROCESS_POWER_THROTTLING_STATE full{};
    full.Version     = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    full.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED | 4;  // (4: ..._IGNORE_TIMER_RESOLUTION, which not every header has)
    if (o.linked) SetProcessInformation(process_, ProcessPowerThrottling, &full, sizeof full);
    if (AssignProcessToJobObject(job_, process_)) ResumeThread(p.hThread);
    else TerminateProcess(process_, 1), ok = false;
    CloseHandle(p.hThread);
    return ok;
}

size_t Child::take(HANDLE from, char* to, size_t most) {
    DWORD n = 0;
    return from && ReadFile(from, to, static_cast<DWORD>(std::min<size_t>(most, 1u << 20)), &n, nullptr) ? n : 0;
}
bool Child::give(HANDLE to, const char* bytes, size_t n) {
    while (n > 0) {
        DWORD k = 0;
        if (!to || !WriteFile(to, bytes, static_cast<DWORD>(std::min<size_t>(n, 1u << 16)), &k, nullptr) || k == 0) return false;
        bytes += k, n -= k;
    }
    return true;
}

int Child::wait() {
    if (!process_) return -1;
    WaitForSingleObject(process_, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process_, &code);
    return static_cast<int>(code);
}

void Child::stop() {
    const std::lock_guard<std::mutex> lock(door_);
    stopped_ = true;
    if (job_) TerminateJobObject(job_, 1);
}

void Child::slow(bool on) {
    JOBOBJECT_CPU_RATE_CONTROL_INFORMATION r{};
    r.ControlFlags = on ? JOB_OBJECT_CPU_RATE_CONTROL_ENABLE | JOB_OBJECT_CPU_RATE_CONTROL_HARD_CAP : 0;
    r.CpuRate      = on ? 100 : 0;  // (hundredths of a percent, of all the processors)
    const std::lock_guard<std::mutex> lock(door_);
    if (job_) SetInformationJobObject(job_, JobObjectCpuRateControlInformation, &r, sizeof r);
}

Child::~Child() {
    stop();
    for (HANDLE* h : {&in_, &out_, &linkIn_, &linkOut_, &process_, &job_}) shut(*h);
}

}  // namespace dpapp
