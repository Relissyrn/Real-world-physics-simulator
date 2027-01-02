// =============================================================================
//  circuit/files.hpp  -  the files that lie on a computer
// =============================================================================
#pragma once

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>

namespace ckt {

// What lies on a computer besides its program: the machine code that a compiler has made of it, data, a neural network.
class Files {
public:
    using Bytes = std::shared_ptr<const std::string>;  // (copies of a sheet share them)
    const std::map<std::string, Bytes>& all() const { return all_; }
    const std::string* find(const std::string& name) const {
        const auto k = all_.find(name);
        return k == all_.end() ? nullptr : k->second.get();
    }
    void put(const std::string& name, std::string bytes) { all_[name] = std::make_shared<const std::string>(std::move(bytes)); }
    void erase(const std::string& name) { all_.erase(name); }
    size_t bytes() const {
        size_t n = 0;
        for (const auto& f : all_) n += f.first.size() + f.second->size();
        return n;
    }
    bool operator==(const Files& o) const {
        return all_.size() == o.all_.size() && std::equal(all_.begin(), all_.end(), o.all_.begin(), [](const auto& a, const auto& b) { return a.first == b.first && (a.second == b.second || *a.second == *b.second); });
    }
    bool operator!=(const Files& o) const { return !(*this == o); }

private:
    std::map<std::string, Bytes> all_;
};

// What programs have written on it, over what was put there. It stays when they are started again.
struct Disk {
    std::map<std::string, std::shared_ptr<std::string>> written;
    std::set<std::string> gone;     // of those that were put there: a program has removed them
    std::set<std::string> folders;  // that programs have made
    size_t                room    = 1400000;  // bytes for all of it
    unsigned              changes = 0;
    std::map<std::string, int>    modes;  // the rights of those that were given some (chmod), as Linux counts them: 0644
    std::map<std::string, double> times;  // when each was last written: s of the circuit's time
    size_t bytes() const {
        size_t n = 0;
        for (const auto& f : written) n += f.first.size() + f.second->size();
        return n;
    }
};

}  // namespace ckt
