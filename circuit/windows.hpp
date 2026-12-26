// =============================================================================
//  circuit/windows.hpp  -  the windows of a program: pictures, sliders, and what somebody does there
// =============================================================================
#pragma once

#include "pictures.hpp"

#include <algorithm>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace ckt {

struct Slider {
    std::string name;
    int         least = 0, most = 1, at = 0;
    bool        tells = false;  // the program wants to hear of it when somebody moves it
};
struct Shown {
    std::string                    title, says;   // what the program calls it; what stands above it, if that is something else
    std::shared_ptr<const Picture> is;            // grey, or red, green, blue; a large one is kept smaller than it is. Nothing: none was shown yet
    int                            w = 0, h = 0;  // what it is
    unsigned                       changes = 0;   // another number: another picture
    std::vector<Slider>            sliders;
    bool                           listens = false;  // the program wants to know what the mouse does there
};
// What somebody has done in one of them: a slider was moved to x; or, without its name, the mouse (with OpenCV's numbers).
struct Touch {
    std::string title, slider;
    int         what = 0, x = 0, y = 0, flags = 0;
};
class Windows {
public:
    static constexpr int kMost = 1280;  // so many dots across are kept, or down
    void show(const std::string& title, Picture p) {
        const int  w  = p.w, h = p.h, by = (std::max(w, h) + kMost - 1) / kMost;
        const auto is = std::make_shared<const Picture>(by > 1 ? reduced(p, by) : std::move(p));
        if (Shown* const s = open(title)) s->is = is, s->w = w, s->h = h, s->changes = ++count_;
    }
    Shown* open(const std::string& title) {  // also one without a picture. Null: there are too many
        if (Shown* const s = find(title)) return s;
        if (all_.size() >= 12) return nullptr;
        all_.emplace_back(), all_.back().title = title;
        return &all_.back();
    }
    Shown* find(const std::string& title) {
        const auto k = std::find_if(all_.begin(), all_.end(), [&](const Shown& w) { return w.title == title; });
        return k == all_.end() ? nullptr : &*k;
    }
    bool hide(const std::string& title) {
        const auto k = std::find_if(all_.begin(), all_.end(), [&](const Shown& w) { return w.title == title; });
        return k != all_.end() && (all_.erase(k), true);
    }
    bool hide() { return all_.clear(), told_.clear(), keys_.clear(), true; }
    bool shows(const std::string& title) const {
        return std::any_of(all_.begin(), all_.end(), [&](const Shown& w) { return w.title == title; });
    }
    const std::vector<Shown>& all() const { return all_; }
    // Somebody moves a slider, or the mouse. (The program hears of it when it waits for a key, as from OpenCV.)
    void slides(const std::string& title, const std::string& name, int to) {
        Shown* const w = find(title);
        if (!w) return;
        for (Slider& s : w->sliders) {
            const int at = std::clamp(to, s.least, std::max(s.least, s.most));
            if (s.name != name || s.at == at) continue;
            s.at = at;
            if (s.tells) tell({title, name, 0, at, 0, 0});
        }
    }
    void touches(const Touch& t) {
        if (const Shown* const w = find(t.title); w && w->listens) tell(t);
    }
    bool touched(Touch& t) {
        if (told_.empty()) return false;
        return t = std::move(told_.front()), told_.pop_front(), true;
    }
    // Keys that somebody pressed while one of them was in front.
    void press(int key) {
        if (keys_.size() < 32) keys_.push_back(key);
    }
    int key() {
        if (keys_.empty()) return -1;
        const int k = keys_.front();
        return keys_.pop_front(), k;
    }

private:
    void tell(const Touch& t) {
        // (Of a movement only the last place counts, if the program has not got to the one before.)
        if (!told_.empty() && told_.back().title == t.title && told_.back().slider == t.slider && told_.back().what == 0 && t.what == 0) told_.back() = t;
        else if (told_.size() < 64) told_.push_back(t);
    }
    std::vector<Shown> all_;
    std::deque<Touch>  told_;
    std::deque<int>    keys_;
    unsigned           count_ = 0;
};

}  // namespace ckt
