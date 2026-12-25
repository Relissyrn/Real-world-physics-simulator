// app/child.hpp - another program that works for this one, unseen: a compiler, Python.
#pragma once
#include "common.hpp"

#include <mutex>
#include <utility>

namespace dpapp {

class Child {
public:
    struct Order {
        std::wstring              program;  // its whole path
        std::vector<std::wstring> arguments;
        std::wstring              folder;   // where it works
        std::vector<std::pair<std::wstring, std::wstring>> environment;  // besides what this program has itself
        double                    memory = 0.0;    // bytes that it may take; 0: as many as there are
        bool                      linked = false;  // it gets a second pair of pipes; its environment tells it the handles: DP_LINK=in,out
    };
    Child() = default;
    ~Child();
    Child(const Child&)            = delete;
    Child& operator=(const Child&) = delete;

    bool   start(const Order& o);
    // What it prints, and what it says over the second pair. Both wait for it; 0: there will be nothing more.
    size_t read(char* to, size_t most) { return take(out_, to, most); }
    size_t hear(char* to, size_t most) { return take(linkOut_, to, most); }
    // How much of that has come already; -1: there will be nothing more.
    long long ready() const;
    bool   write(const char* bytes, size_t n) { return give(in_, bytes, n); }
    bool   tell(const char* bytes, size_t n) { return give(linkIn_, bytes, n); }
    int    wait();        // until it is over: its exit code
    void   stop();        // at once, with all that it has started. Any thread may do this.
    void   slow(bool on); // it gets next to no time to compute, or as much as it likes again
    HANDLE process() const { return process_; }

private:
    static size_t take(HANDLE from, char* to, size_t most);
    static bool   give(HANDLE to, const char* bytes, size_t n);
    std::mutex door_;     // of the job
    HANDLE     process_ = nullptr, job_ = nullptr, in_ = nullptr, out_ = nullptr, linkIn_ = nullptr, linkOut_ = nullptr;
    bool       stopped_ = false;
};

std::wstring environmentOf(const wchar_t* name);  // empty: there is no such variable
bool         isFile(const std::wstring& path);
bool         isFolder(const std::wstring& path);
bool         writeAll(const std::wstring& path, const std::string& bytes);
std::string  readAll(const std::wstring& path);       // (64 MB at most)

// A folder among the temporary files, one for each copy of this program that is open: "name 1", "name 2" ...
class Workshop {
public:
    explicit Workshop(const std::wstring& name);
    ~Workshop();
    Workshop(const Workshop&)            = delete;
    Workshop& operator=(const Workshop&) = delete;
    const std::wstring& path() const { return path_; }  // empty: there is none

private:
    HANDLE       lock_ = INVALID_HANDLE_VALUE;
    std::wstring path_;
};

}  // namespace dpapp
