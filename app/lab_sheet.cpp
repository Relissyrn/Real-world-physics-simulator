// app/lab_sheet.cpp - the circuit lab's sheet: what is under the mouse, moving and wiring parts, and the live picture of
// the wires: their voltages as colours, their currents as dots, and the magnetic field around them.
#include "lab.hpp"

#include "../circuit/field.hpp"
#include "../circuit/modules.hpp"

namespace dpapp {

namespace {

constexpr float  kSmallest = 0.2f, kLargest = 4.0f;  // of the zoom
constexpr double kPitch    = 2.54e-3;                // m: a step of the grid
constexpr float  kDotEvery = 20.0f;                  // DIPs between two dots of a current

uint32_t kPaper() { return theme::light ? 0xFBFCFD : 0x0B0F14; }  // the sheet's colour

bool twoPins(const ckt::Part& p) { return p.kind().pins.size() == 2; }

ckt::Spot nearestOn(const ckt::Wire& w, double x, double y, int& stretch, double& distance) {
    ckt::Spot best;
    distance = 1e9;
    for (size_t i = 0; i + 1 < w.pts.size(); ++i) {
        const ckt::Spot a = w.pts[i], b = w.pts[i + 1];
        const double    px = std::clamp(x, static_cast<double>(std::min(a.x, b.x)), static_cast<double>(std::max(a.x, b.x)));
        const double    py = std::clamp(y, static_cast<double>(std::min(a.y, b.y)), static_cast<double>(std::max(a.y, b.y)));
        const double    d  = std::hypot(x - px, y - py);
        if (d < distance) distance = d, stretch = static_cast<int>(i), best = {static_cast<int>(std::lround(px)), static_cast<int>(std::lround(py))};
    }
    return best;
}

}  // namespace

// ---- Where things are ------------------------------------------------------------------------------------------------------
Lab::Point Lab::toSheet(float x, float y) const { return {(x - area_.left - panX_) / (kStep * zoom_), (y - area_.top - panY_) / (kStep * zoom_)}; }
Lab::Point Lab::toWindow(float x, float y) const { return {area_.left + panX_ + x * kStep * zoom_, area_.top + panY_ + y * kStep * zoom_}; }
ckt::Spot  Lab::spotAt(float x, float y) const {
    const Point q = toSheet(x, y);
    return {static_cast<int>(std::lround(q.x)), static_cast<int>(std::lround(q.y))};
}

// What is taken up on the sheet, in steps: by the parts and the wires, and by what is written beside them.
ckt::Rect Lab::drawn(bool all) {
    ckt::Rect r = all || picked_.empty() ? sheet_.bounds() : sheet_.bounds(picked_);
    if (tagsFor_ != tagsKey() || tags_.size() != sheet_.parts.size()) placeTags();
    for (size_t i = 0; i < sheet_.parts.size(); ++i) {
        const ckt::Part& p = sheet_.parts[i];
        if (!all && !picked_.empty() && !picked_.count(p.id)) continue;
        if (ckt::isBoard(p.is)) {  // its name, and the cable that feeds it
            const ckt::Rect b = sheet_.box(p);
            r.take(b.x0, b.y0 - 1.7), r.take(b.x1, b.y1);
        }
        for (const ckt::Rect& q : tagsAt_[i]) r.take(q.x0, q.y0), r.take(q.x1, q.y1);
    }
    return r;
}

void Lab::fit(bool all, bool now) {
    const float w = area_.right - area_.left, h = area_.bottom - area_.top;
    if (w <= 0.0f || h <= 0.0f) return;
    View v{1.0f, 0.5f * w, 0.5f * h};
    if (!sheet_.parts.empty() || !sheet_.wires.empty()) {
        ckt::Rect b = drawn(all);
        b.x0 -= 1.2, b.x1 += 1.2, b.y0 -= 1.0, b.y1 += 1.0;
        const float foot = 38.0f;  // the row of tools
        v.zoom = std::clamp(std::min(w / static_cast<float>((b.x1 - b.x0) * kStep), (h - foot) / static_cast<float>((b.y1 - b.y0) * kStep)), kSmallest, 1.7f);
        v.panX = 0.5f * w - static_cast<float>(0.5 * (b.x0 + b.x1)) * kStep * v.zoom;
        v.panY = 0.5f * (h - foot) - static_cast<float>(0.5 * (b.y0 + b.y1)) * kStep * v.zoom;
    }
    fitted_ = all;
    goal_   = v;
    glides_ = !now;
    if (now) zoom_ = v.zoom, panX_ = v.panX, panY_ = v.panY;
}

// The way to the view that fit() asked for.
void Lab::glide(double dt) {
    if (!glides_) return;
    if (hold_ != Hold::None && hold_ != Hold::Widget) return void(glides_ = false);
    const float k = static_cast<float>(1.0 - std::exp(-std::max(dt, 0.004) / 0.07));
    zoom_ *= std::pow(goal_.zoom / zoom_, k), panX_ += (goal_.panX - panX_) * k, panY_ += (goal_.panY - panY_) * k;
    if (std::fabs(goal_.zoom / zoom_ - 1.0f) < 0.001f && std::hypot(goal_.panX - panX_, goal_.panY - panY_) < 0.4f)
        zoom_ = goal_.zoom, panX_ = goal_.panX, panY_ = goal_.panY, glides_ = false;
}

void Lab::zoom(float x, float y, float factor) {
    const float z = std::clamp(zoom_ * factor, kSmallest, kLargest), k = z / zoom_;
    panX_ = (x - area_.left) - (x - area_.left - panX_) * k;
    panY_ = (y - area_.top) - (y - area_.top - panY_) * k;
    zoom_ = z;
    fitted_ = glides_ = false;
}

void Lab::show(int part) {
    if (part < 0) return;
    const ckt::Rect b = sheet_.box(sheet_.parts[static_cast<size_t>(part)]);
    const Point     p = toWindow(static_cast<float>(0.5 * (b.x0 + b.x1)), static_cast<float>(0.5 * (b.y0 + b.y1)));
    const float     m = 40.0f;
    if (inside({area_.left + m, area_.top + m, area_.right - m, area_.bottom - m}, p.x, p.y)) return;
    goal_   = {zoom_, panX_ + 0.5f * (area_.left + area_.right) - p.x, panY_ + 0.5f * (area_.top + area_.bottom) - p.y};
    glides_ = true;
    fitted_ = false;
}

void Lab::reveal() {
    const ckt::Rect b = sheet_.bounds(picked_);
    const Point     p = toWindow(static_cast<float>(b.x0), static_cast<float>(b.y0)), q = toWindow(static_cast<float>(b.x1), static_cast<float>(b.y1));
    const float     m = 30.0f, foot = 38.0f;  // the row of tools
    auto            by = [m](float from, float to, float lo, float hi) { return from < lo + m ? lo + m - from : to > hi - m ? hi - m - to : 0.0f; };
    const float     dx = by(p.x, q.x, area_.left, area_.right), dy = by(p.y, q.y, area_.top, area_.bottom - foot);
    if (dx == 0.0f && dy == 0.0f) return;
    const bool fits = q.x - p.x < area_.right - area_.left - 2.0f * m && q.y - p.y < area_.bottom - foot - area_.top - 2.0f * m;
    if (fitted_ || !fits || std::hypot(dx, dy) > 300.0f) return fit();
    goal_   = {zoom_, panX_ + dx, panY_ + dy};
    glides_ = true;
    fitted_ = false;
}

bool Lab::roomForOne() {
    if (sheet_.full()) a_.showNotice(wfmt(L"A sheet takes %d parts: there is no room for another one", static_cast<int>(ckt::Sheet::kMostParts)), true);
    return !sheet_.full();
}

void Lab::look() { nets_ = sheet_.nets(); }

Lab::Under Lab::under(float x, float y) const {
    Under       u;
    const Point q    = toSheet(x, y);
    const double s   = static_cast<double>(kStep * zoom_), px = static_cast<double>(q.x), py = static_cast<double>(q.y);
    double      reach = std::clamp(7.0 / s, 0.42, 0.75);
    for (size_t i = 0; i < sheet_.parts.size(); ++i) {
        const ckt::Part& p = sheet_.parts[i];
        for (int k = 0; k < static_cast<int>(p.kind().pins.size()); ++k) {
            const ckt::Spot a = p.pin(k);
            const double    d = std::hypot(px - a.x, py - a.y);
            if (d < reach) reach = d, u = {Under::Pin, p.id, k, 0, a};
        }
    }
    if (u.what != Under::Nothing) return u;
    for (const ckt::Wire& w : sheet_.wires)
        for (const ckt::Spot& a : {w.pts.front(), w.pts.back()}) {
            const double d = std::hypot(px - a.x, py - a.y);
            if (d < reach) reach = d, u = {Under::Joint, w.id, -1, 0, a};
        }
    if (u.what != Under::Nothing) return u;
    double least = 1e9;
    for (const ckt::Part& p : sheet_.parts) {
        const ckt::Rect b    = sheet_.box(p);
        const double    size = (b.x1 - b.x0) * (b.y1 - b.y0);
        if (size < least && b.holds(px, py, 0.15)) least = size, u = {Under::Part, p.id, -1, 0, p.at};
    }
    if (u.what != Under::Nothing) return u;
    reach = std::clamp(5.0 / s, 0.3, 0.7);
    for (const ckt::Wire& w : sheet_.wires) {
        int             stretch = 0;
        double          d       = 0.0;
        const ckt::Spot a       = nearestOn(w, px, py, stretch, d);
        if (d < reach) reach = d, u = {Under::Wire, w.id, -1, stretch, a};
    }
    return u;
}

const ckt::Part* Lab::onlyPart() const {
    if (picked_.size() != 1) return nullptr;
    const int i = sheet_.part(*picked_.begin());
    return i < 0 ? nullptr : &sheet_.parts[static_cast<size_t>(i)];
}

// ---- Changing it -------------------------------------------------------------------------------------------------------------
void Lab::pick(int id, bool more) {
    if (more && picked_.count(id)) {
        picked_.erase(id);
        return;
    }
    if (!more) picked_.clear();
    picked_.insert(id);
}

void Lab::erasePicked() {
    if (picked_.empty()) return;
    before(picked_.size() == 1 ? L"taking a part away" : L"taking parts away");
    sheet_.erase(picked_);
    picked_.clear();
    changed();
}

// It may not have been meant: a pin that came onto a wire, or parts put so close together that no wire finds its way out.
void Lab::tellJoined(const ckt::Sheet& was) {
    const ckt::Nets n = was.nets();
    if (n.pins.size() != nets_.pins.size()) return;
    std::vector<int>         pins(static_cast<size_t>(n.count) + 1, 0);
    std::vector<std::string> names(pins.size());
    for (size_t i = 0; i < n.pins.size(); ++i)
        for (size_t k = 0; k < n.pins[i].size(); ++k) {
            const size_t net = static_cast<size_t>(n.pins[i][k]);
            pins[net] += was.parts[i].kind().pins.size() > 3 ? 2 : 1;
            if (n.names[net] != "N" + std::to_string(net)) names[net] = n.names[net];
            else if (names[net].empty() && was.parts[i].kind().pins.size() > 1) names[net] = was.parts[i].name + "." + was.parts[i].kind().pins[k].name;
        }
    std::map<int, size_t> before;  // which net it was
    for (size_t i = 0; i < n.pins.size(); ++i)
        for (size_t k = 0; k < n.pins[i].size(); ++k) {
            const size_t a = static_cast<size_t>(n.pins[i][k]);
            if (pins[a] < 2) continue;  // (what hung loose was put there to be connected; but one of a chip's many pins may go unnoticed)
            const size_t b = before.insert({nets_.pins[i][k], a}).first->second;
            if (a != b && !names[a].empty() && !names[b].empty()) return a_.showNotice(fromUtf8(names[b] + " and " + names[a]) + L" are connected now. Ctrl+Z takes it back");
        }
}

void Lab::turnPicked(int quarters) {
    if (carried_.on) {
        carried_.part.turn = (carried_.part.turn + quarters) & 3;
        return;
    }
    if (picked_.empty()) return;
    before(L"turning", "turn");
    const ckt::Sheet was = sheet_;
    sheet_.turn(picked_, quarters);
    changed();
    tellJoined(was);
}

void Lab::mirrorPicked() {
    if (carried_.on) {
        carried_.part.flip = !carried_.part.flip;
        return;
    }
    if (picked_.empty()) return;
    before(L"mirroring", "mirror");
    const ckt::Sheet was = sheet_;
    sheet_.mirror(picked_);
    changed();
    tellJoined(was);
}

void Lab::nudge(int dx, int dy) {
    before(L"moving", "nudge");
    const ckt::Sheet was = sheet_;
    sheet_.move(picked_, dx, dy);
    changed();
    tellJoined(was);
}

void Lab::twin() {
    if (picked_.empty()) return;
    const std::string text = sheet_.save(picked_);
    std::string       error;
    std::set<int>     ids;
    ckt::Sheet        piece;
    if (!piece.load(text, error)) return;
    const ckt::Spot to = sheet_.room(piece, {3, 3});
    before(L"doubling");
    if (!sheet_.paste(text, to.x, to.y, ids, error)) {
        undo_.pop_back();
        return a_.showNotice(fromUtf8(error), true);
    }
    picked_ = ids;
    changed();
    reveal();
}

void Lab::carry(ckt::Is is, bool dragged) {
    drop();
    carried_.on      = true;
    carried_.dragged = dragged;
    carried_.placed  = false;
    carried_.part    = ckt::makePart(is, spotAt(a_.mouseX_, a_.mouseY_));
    picked_.clear();
}

void Lab::moveCarried(float x, float y) { carried_.part.at = spotAt(x, y); }

void Lab::place(float x, float y) {
    moveCarried(x, y);
    const bool more = GetKeyState(VK_SHIFT) < 0 && !carried_.dragged;
    if (!roomForOne()) return void(carried_.on = false);
    before(L"a new part");
    ckt::Part p = carried_.part;
    p.id        = 0;
    p.name.clear();
    sheet_.ownNetwork(p);
    const int id = sheet_.parts[static_cast<size_t>(sheet_.add(p))].id;
    sheet_.tidy();
    sheet_.insert(id);
    picked_ = {id};
    changed();
    if (p.is == ckt::Is::Note || p.is == ckt::Is::Label) {  // its words come first
        carried_.on = false;
        beginEdit({wWords, id, 0}, fromUtf8(p.text), [this, id](const std::wstring& t) {
            const int i = sheet_.part(id);
            if (i < 0) return true;
            before(L"its words", "text" + std::to_string(id));
            sheet_.parts[static_cast<size_t>(i)].text = toUtf8(t);
            changed();
            return true;
        });
        edit_->text.all();
        return;
    }
    carried_.on = more;
}

void Lab::beginWire(ckt::Spot at) {
    pulled_.on       = true;
    pulled_.clicking = false;
    pulled_.set      = {at};
    pulled_.way.clear();
    pulled_.router = std::make_unique<ckt::Router>(sheet_);
}

void Lab::leadWire(float x, float y) {
    const Under     u    = under(x, y);
    const ckt::Spot to   = u.what == Under::Nothing || u.what == Under::Part ? spotAt(x, y) : u.at, from = pulled_.set.back();
    const ckt::Spot last = pulled_.way.empty() ? from : pulled_.way.back();
    if (to == last) return;
    pulled_.way = to == from ? std::vector<ckt::Spot>() : pulled_.router->path(from, to);
}

void Lab::cornerWire() {
    const Under u = under(a_.mouseX_, a_.mouseY_);
    leadWire(a_.mouseX_, a_.mouseY_);
    const bool there = pulled_.way.empty() || (u.what != Under::Nothing && u.what != Under::Part);
    for (size_t i = 1; i < pulled_.way.size(); ++i) pulled_.set.push_back(pulled_.way[i]);
    pulled_.way.clear();
    if (there) endWire();
}

void Lab::endWire() {
    std::vector<ckt::Spot> pts = pulled_.set;
    for (size_t i = 1; i < pulled_.way.size(); ++i) pts.push_back(pulled_.way[i]);
    pulled_ = Pulled{};
    if (pts.size() < 2) return;
    before(L"a wire");
    sheet_.join(pts);
    changed();
}

bool Lab::drop() {
    if (carried_.on) {
        carried_.on = false;
        if (hold_ == Hold::Widget) hold_ = Hold::None, grip_ = Id{};
        return true;
    }
    if (pulled_.on) {
        pulled_ = Pulled{};
        if (hold_ == Hold::Wire) hold_ = Hold::None;
        return true;
    }
    if (hold_ == Hold::Draw) return hold_ = Hold::None, drawn_ = Drawn{}, true;
    if (hold_ == Hold::Move || hold_ == Hold::Stretch) {
        sheet_ = was_;
        look();
        ++version_;
        hold_ = Hold::None;
        return true;
    }
    if (hold_ == Hold::Choose) {
        picked_ = pickedWas_;
        hold_   = Hold::None;
        return true;
    }
    return false;
}

void Lab::flick(int part) {
    ckt::Part& p = sheet_.parts[static_cast<size_t>(part)];
    p.put("on", p.get("on") > 0.5 ? 0.0 : 1.0);
    values();
}

void Lab::turnValue(int part, double notches, bool fine) {
    ckt::Part& p = sheet_.parts[static_cast<size_t>(part)];
    if (p.is == ckt::Is::Switch || p.is == ckt::Is::Changeover) return flick(part);
    const int f = mainField(p);
    if (f >= 0) setField(p.id, f, turned(p.kind().fields[static_cast<size_t>(f)], p.v[static_cast<size_t>(f)], notches, fine, soldInSteps(p, f)));
}

int Lab::mainField(const ckt::Part& p) {
    const ckt::Kind& k = p.kind();
    for (size_t i = 0; i < k.fields.size() && p.is != ckt::Is::Button; ++i)
        if (k.fields[i].main && k.fields[i].scale != ckt::sChoice) return static_cast<int>(i);
    return -1;
}

// ---- The mouse on it -----------------------------------------------------------------------------------------------------------
void Lab::sheetDown(float x, float y, bool twice) {
    pressX_ = x, pressY_ = y, moved_ = false;
    if (carried_.on) return place(x, y);
    if (pulled_.on) return cornerWire();
    const Under u    = under(x, y);
    const bool  more = GetKeyState(VK_SHIFT) < 0 || GetKeyState(VK_CONTROL) < 0;
    pressed_         = u;
    switch (u.what) {
        case Under::Pin:
        case Under::Joint:
            beginWire(u.at);
            hold_ = Hold::Wire;
            break;
        case Under::Part: {
            const int  i = sheet_.part(u.id);
            ckt::Part& p = sheet_.parts[static_cast<size_t>(i)];
            if (twice && (p.is == ckt::Is::Label || p.is == ckt::Is::Note)) {
                const int id = p.id;
                beginEdit({wWords, id, 0}, fromUtf8(p.text), [this, id](const std::wstring& t) {
                    const int at = sheet_.part(id);
                    if (at < 0) return true;
                    before(L"its words", "text" + std::to_string(id));
                    sheet_.parts[static_cast<size_t>(at)].text = toUtf8(t);
                    changed();
                    return true;
                });
                edit_->text.all();
                return;
            }
            // Who writes on a camera's sheet, or pulls at a pendulum, wants to see what the computer makes of it whose panel is open.
            const int              ball = p.is == ckt::Is::Pendulum && !more && !paused_ && !twice ? ballAt(x, y, p) : 0;
            const ckt::Part* const open = onlyPart();
            const int              grip = more ? 0 : gripAt(x, y, p);
            const bool             uses = open && ckt::isBoard(open->is) && !more && (ball || grip || paperUnder(x, y));
            known_ = picked_ == std::set<int>{u.id} && (!twice || known_);  // (a double click on something new is no wish to take it apart)
            if (more || (!uses && !picked_.count(u.id))) pick(u.id, more);
            if ((p.is == ckt::Is::Button && !more) || grip == kPushes) {
                p.pressed = true;
                values();
                hold_ = Hold::Press;
            } else if (p.is == ckt::Is::Camera && !more && beginStroke(x, y, p)) {
                break;
            } else if (ball) {
                hold_ = Hold::Grab, held_.part = u.id, held_.ball = ball;
                pullBall(x, y);
            } else if (grip) {
                takeGrip(x, y, p, grip);
            } else {
                hold_ = Hold::Move;
            }
            was_ = sheet_, movedX_ = movedY_ = 0;
            break;
        }
        case Under::Wire:
            if (more || !picked_.count(u.id)) pick(u.id, more);
            hold_ = picked_.size() > 1 ? Hold::Move : Hold::Stretch;
            was_ = sheet_, movedX_ = movedY_ = 0;
            break;
        case Under::Nothing:
            pickedWas_ = more ? picked_ : std::set<int>();
            picked_    = pickedWas_;
            hold_      = Hold::Choose;
            break;
    }
}

// A pendulum's ball that is near the mouse; one that swings quickly need not be hit exactly.
int Lab::ballAt(float x, float y, const ckt::Part& p) const {
    const int live = livePart(p.id);
    if (live < 0) return 0;
    Point ball[2];
    ballsOf(p, live_.device(live), ball);
    const Point q   = toSheet(x, y);
    int         hit = 0;
    float       near2 = 1.7f;
    for (int k = 0; k < 2; ++k)
        if (const float far2 = std::hypot(q.x - static_cast<float>(p.at.x) - ball[k].x, q.y - static_cast<float>(p.at.y) - ball[k].y); far2 < near2) near2 = far2, hit = k + 1;
    return hit;
}
void Lab::pullBall(float x, float y) {
    const int i = sheet_.part(held_.part);
    if (i < 0) return;
    const ckt::Part& p = sheet_.parts[static_cast<size_t>(i)];
    const Point      q = toSheet(x, y);
    held_.to           = {q.x - static_cast<float>(p.at.x), q.y - static_cast<float>(p.at.y)};
    live_.hold(p.id, held_.ball, held_.to.x, held_.to.y);
}

void Lab::sheetMove(float x, float y) {
    if (hold_ == Hold::Grab) return pullGrip(x, y);
    if (hold_ == Hold::Draw) return goOnStroke(x, y);
    const float s = kStep * zoom_;
    if (!moved_ && std::hypot(x - pressX_, y - pressY_) < 4.0f) return;
    if (!moved_ && hold_ == Hold::Press) {  // a push button that is dragged: let go of, and moved
        const int i = sheet_.part(pressed_.id);
        if (i >= 0 && sheet_.parts[static_cast<size_t>(i)].is != ckt::Is::Button) return;  // (a knob or a stick stays where it is, and pressed)
        if (i >= 0) sheet_.parts[static_cast<size_t>(i)].pressed = false;
        values();
        was_  = sheet_;
        hold_ = Hold::Move;
    }
    moved_ = true;
    const int dx = static_cast<int>(std::lround((x - pressX_) / s)), dy = static_cast<int>(std::lround((y - pressY_) / s));
    switch (hold_) {
        case Hold::Move:
            if (dx == movedX_ && dy == movedY_) return;
            movedX_ = dx, movedY_ = dy;
            sheet_  = was_;
            if (dx || dy) sheet_.move(picked_, dx, dy);
            look();
            ++version_;
            break;
        case Hold::Stretch: {
            const int i = was_.wire(pressed_.id);
            if (i < 0) return;
            const std::vector<ckt::Spot>& pts  = was_.wires[static_cast<size_t>(i)].pts;
            const size_t                  k    = static_cast<size_t>(pressed_.stretch);
            const bool                    flat = pts[k].y == pts[k + 1].y;
            const int                     by   = flat ? dy : dx;
            if (by == movedX_) return;
            movedX_ = by;
            sheet_  = was_;
            if (by) sheet_.shift(pressed_.id, pressed_.stretch, by);
            look();
            ++version_;
            break;
        }
        case Hold::Choose: {
            const Point     a = toSheet(pressX_, pressY_), b = toSheet(x, y);
            const ckt::Rect r{static_cast<double>(std::min(a.x, b.x)), static_cast<double>(std::min(a.y, b.y)), static_cast<double>(std::max(a.x, b.x)),
                              static_cast<double>(std::max(a.y, b.y))};
            picked_ = pickedWas_;
            for (const ckt::Part& p : sheet_.parts) {
                const ckt::Rect q = sheet_.box(p);
                if (r.meets(q) && r.holds(0.5 * (q.x0 + q.x1), 0.5 * (q.y0 + q.y1))) picked_.insert(p.id);
            }
            for (const ckt::Wire& w : sheet_.wires)
                if (std::all_of(w.pts.begin(), w.pts.end(), [&](const ckt::Spot& q) { return r.holds(q.x, q.y); })) picked_.insert(w.id);
            break;
        }
        default: break;
    }
}

void Lab::sheetUp(float x, float y) {
    const Hold hold = hold_;
    hold_           = Hold::None;
    switch (hold) {
        case Hold::Grab: live_.hold(held_.part, 0, 0.0, 0.0), held_ = Held{}; break;
        case Hold::Draw: drawn_ = Drawn{}; break;
        case Hold::Wire:
            leadWire(x, y);
            if (pulled_.way.empty()) pulled_.clicking = true;  // a click: the wire follows the mouse from now on
            else endWire();
            break;
        case Hold::Press: {
            const int i = sheet_.part(pressed_.id);
            if (i >= 0) sheet_.parts[static_cast<size_t>(i)].pressed = false;
            values();
            break;
        }
        case Hold::Move:
        case Hold::Stretch:
            if (moved_ && (movedX_ || movedY_)) {
                std::swap(sheet_, was_);
                group_.clear();
                before(L"moving");
                std::swap(sheet_, was_);
                if (picked_.size() == 1 && hold == Hold::Move) {  // onto a wire: into it
                    sheet_.tidy();
                    sheet_.insert(*picked_.begin());
                }
                changed();
                tellJoined(was_);
            } else if (hold == Hold::Move && !moved_ && pressed_.what == Under::Part) {
                const int i = sheet_.part(pressed_.id);
                if (GetKeyState(VK_SHIFT) >= 0 && GetKeyState(VK_CONTROL) >= 0) {
                    picked_ = {pressed_.id};
                    if (i >= 0 && (sheet_.parts[static_cast<size_t>(i)].is == ckt::Is::Switch || sheet_.parts[static_cast<size_t>(i)].is == ckt::Is::Changeover)) flick(i);
                    else if (i >= 0 && cardAt(x, y, sheet_.parts[static_cast<size_t>(i)], known_)) swapCard(i);
                }
            }
            break;
        default: break;
    }
}

void Lab::partMenu(float x, float y) {
    const Under       u = under(x, y);
    std::vector<Item> m;
    if (u.what == Under::Part || u.what == Under::Pin) {
        if (!picked_.count(u.id)) picked_ = {u.id};
        const int        i = sheet_.part(u.id), live = livePart(u.id);
        const ckt::Part& p = sheet_.parts[static_cast<size_t>(i)];
        m.push_back({fromUtf8(p.name.empty() ? p.kind().name : p.name + "  " + p.kind().name), L"", nullptr, false, true});
        if (live_.deviceOf(live) >= 0 || p.is == ckt::Is::Probe) {
            const int id = p.id;
            if (p.is == ckt::Is::Camera) {
                m.push_back({L"Load a picture \u2026", L"", [this, id] { loadPicture(id); }});
                m.push_back({L"Clear the sheet", L"", [this, id] { clearPaper(id); }});
            } else if (p.is == ckt::Is::SdCard) {
                m.push_back({p.get("card") > 0.5 ? L"Take the card out" : L"Put the card in", L"", [this, id] { swapCard(sheet_.part(id)); }});
            }
            const bool pins = !p.kind().pins.empty() && p.is != ckt::Is::Camera;  // (a remote control has none)
            if (pins) m.push_back({L"Voltage on the scope", L"", [this, id] { setTrace(id, ckt::kTraceVolts); }, (p.trace & ckt::kTraceVolts) != 0});
            if (pins && p.is != ckt::Is::Probe) {
                m.push_back({L"Current on the scope", L"", [this, id] { setTrace(id, ckt::kTraceAmps); }, (p.trace & ckt::kTraceAmps) != 0});
                m.push_back({L"Power on the scope", L"", [this, id] { setTrace(id, ckt::kTraceWatts); }, (p.trace & ckt::kTraceWatts) != 0});
            }
        }
        m.push_back({L"Turn", L"R", [this] { turnPicked(1); }});
        m.push_back({L"Mirror", L"X", [this] { mirrorPicked(); }});
        m.push_back({L"Duplicate", L"Ctrl+D", [this] { twin(); }});
        m.push_back({L"Copy", L"Ctrl+C", [this] { copyPicked(false); }});
        m.push_back({L"Delete", L"Del", [this] { erasePicked(); }});
    } else if (u.what == Under::Wire || u.what == Under::Joint) {
        picked_ = {u.id};
        m.push_back({L"Wire", L"", nullptr, false, true});
        m.push_back({L"Voltage here on the scope", L"", [this, at = u.at] {
                         if (!roomForOne()) return;
                         before(L"a probe");
                         ckt::Part p = ckt::makePart(ckt::Is::Probe, at);
                         p.trace     = ckt::kTraceVolts;
                         picked_     = {sheet_.parts[static_cast<size_t>(sheet_.add(p))].id};
                         changed();
                     }});
        m.push_back({L"A wire from here", L"W", [this, at = u.at] { beginWire(at), pulled_.clicking = true; }});
        m.push_back({L"Delete", L"Del", [this] { erasePicked(); }});
    } else {
        m.push_back({L"Show the whole circuit", L"F", [this] { fit(); }});
        m.push_back({L"Paste", L"Ctrl+V", [this] { paste(); }});
        m.push_back({L"Pick everything", L"Ctrl+A", [this] {
                         for (const ckt::Part& p : sheet_.parts) picked_.insert(p.id);
                         for (const ckt::Wire& w : sheet_.wires) picked_.insert(w.id);
                     }});
        for (ckt::Is is : {ckt::Is::Ground, ckt::Is::Probe, ckt::Is::Label, ckt::Is::Note})
            m.push_back({L"Add: " + fromUtf8(ckt::kindOf(is).name), L"", [this, is] { carry(is, false); }});
    }
    openMenu(boxOf(x, y, 1.0f, 1.0f), 230.0f, std::move(m));
}

// ---- Colours --------------------------------------------------------------------------------------------------------------------
// Red above ground, blue below it, the stronger the more volts; grey at ground. A voltage that changes its sign quicker than
// the eye can follow is both, and looks violet.
Lab::Colour Lab::voltColour(const Level& v, float strength) const {
    const uint32_t calm = theme::light ? 0x7A828C : 0x8B949E, plus = theme::light ? 0xD6302F : 0xF2605F, minus = theme::light ? 0x1F6FD0 : 0x3F97F6;
    auto           share = [&](double volts) { return volts < 1e-4 * top_ ? 0.0 : std::pow(std::min(1.0, volts / top_), 0.6); };
    const double   p = share(v.above), m = share(v.below), all = p + m;
    if (all <= 0.0) return hex(calm, strength);
    return mix(hex(calm, strength), mix(hex(minus, strength), hex(plus, strength), static_cast<float>(p / all)), static_cast<float>(std::min(1.0, all)));
}

double Lab::seenVolts(int net) const {
    if (net < 0 || net >= static_cast<int>(netShown_.size())) return live_.net(net);
    return netShown_[static_cast<size_t>(net)].above - netShown_[static_cast<size_t>(net)].below;
}

Lab::Colour Lab::netColour(int net) const { return voltColour(net >= 0 && net < static_cast<int>(netShown_.size()) ? netShown_[static_cast<size_t>(net)] : Level{}); }

Lab::Colour Lab::pinColour(const ckt::Part& p, int pin) const {
    const int live = livePart(p.id);
    if (!showVolts_ || live < 0) return hex(theme::kText, 0.75f);
    return netColour(live_.nets().pins[static_cast<size_t>(live)][static_cast<size_t>(pin)]);
}

// ---- Drawing it ------------------------------------------------------------------------------------------------------------------
void Lab::drawGrid() {
    fill(area_, hex(kPaper()));
    const float s = kStep * zoom_;
    auto        lines = [&](int every, float strength) {
        const float  gap = s * static_cast<float>(every), x0 = std::fmod(panX_, gap), y0 = std::fmod(panY_, gap);
        const Colour c   = hex(theme::kInk, strength);
        for (float x = area_.left + (x0 < 0.0f ? x0 + gap : x0); x < area_.right; x += gap) fill({x, area_.top, x + 1.0f, area_.bottom}, c);
        for (float y = area_.top + (y0 < 0.0f ? y0 + gap : y0); y < area_.bottom; y += gap) fill({area_.left, y, area_.right, y + 1.0f}, c);
    };
    if (s > 8.0f) lines(1, 0.03f);
    lines(s > 3.2f ? 5 : 20, 0.045f);
}

void Lab::drawWires() {
    std::vector<Point> pts;
    const float        thin = std::max(1.0f, 0.55f / zoom_);
    std::set<int>      ribbons;  // the nets that are a camera's cable
    for (size_t i = 0; i < sheet_.parts.size() && i < nets_.pins.size(); ++i)
        if (sheet_.parts[i].is == ckt::Is::Camera) ribbons.insert(nets_.pins[i][0]);
    for (const ckt::Wire& w : sheet_.wires) {
        pts.clear();
        for (const ckt::Spot& s : w.pts) pts.push_back({static_cast<float>(s.x) * kStep, static_cast<float>(s.y) * kStep});
        const bool picked = picked_.count(w.id) != 0, hot = !held() && under_.what == Under::Wire && under_.id == w.id;
        const auto at     = static_cast<size_t>(&w - sheet_.wires.data());
        if (at < nets_.wires.size() && ribbons.count(nets_.wires[at])) {
            if (picked || hot) a_.polyline(pts, hex(theme::kAccent, picked ? 0.6f : 0.3f), 14.0f, a_.roundStroke_);
            ribbon(pts, 1.0f);
            continue;
        }
        if (picked || hot) a_.polyline(pts, hex(theme::kAccent, picked ? 0.45f : 0.22f), 8.0f, a_.roundStroke_);
        const int live = liveWire(w.id);
        a_.polyline(pts, !showVolts_ || live < 0 ? hex(theme::kText, 0.75f) : netColour(live_.nets().wires[static_cast<size_t>(live)]), 2.0f * thin, a_.roundStroke_);
    }
    // Where wires meet, and ends that lead nowhere.
    for (const ckt::Spot& k : nets_.knots) {
        const Point p{static_cast<float>(k.x) * kStep, static_cast<float>(k.y) * kStep};
        a_.disc(p, 3.4f * thin, hex(theme::kText, 0.9f));
    }
}

// Dots that run with the current: the more of it, the quicker. (Quicker by equal steps for each tenfold: from microamperes
// to amperes all can be seen.) What is little beside the strongest current of the circuit has smaller and paler ones, and
// the last trickle through the insulation none at all.
void Lab::drawDots(double dt) {
    const Colour ink = hex(theme::light ? 0x111417 : 0xFFFFFF);
    const float  wide = std::max(1.0f, 0.6f / zoom_), k = static_cast<float>(1.0 - std::exp(-dt / 0.12));
    float        most = 0.0f;
    for (const ckt::Wire& w : sheet_.wires) {
        const int live = liveWire(w.id);
        if (live < 0) continue;
        Flow& f = flows_[w.id];
        f.amps += (static_cast<float>(live_.wireAmps(live)) - f.amps) * k;
        if (!std::isfinite(f.amps)) f.amps = 0.0f;
        const float size = std::fabs(f.amps);
        most = std::max(most, size);
        const float strongest = static_cast<float>(strongest_);
        if (size < std::max(2e-7f, 1e-5f * strongest)) continue;
        const float strong = std::clamp(1.0f + std::log10(size / std::max(size, strongest)) / 4.0f, 0.0f, 1.0f), r = (1.15f + 0.8f * strong) * wide;
        const Colour c{ink.r, ink.g, ink.b, 0.42f + 0.52f * strong};
        f.at = std::fmod(f.at + (f.amps > 0.0f ? 1.0f : -1.0f) * 15.0f * std::log10(1.0f + size / 1e-5f) * static_cast<float>(dt) + 4.0f * kDotEvery, kDotEvery);
        float next = f.at;
        for (size_t i = 0; i + 1 < w.pts.size(); ++i) {
            const float x0 = static_cast<float>(w.pts[i].x) * kStep, y0 = static_cast<float>(w.pts[i].y) * kStep;
            const float x1 = static_cast<float>(w.pts[i + 1].x) * kStep, y1 = static_cast<float>(w.pts[i + 1].y) * kStep;
            const float l = std::hypot(x1 - x0, y1 - y0);
            for (; next < l; next += kDotEvery) dot({x0 + (x1 - x0) * next / l, y0 + (y1 - y0) * next / l}, r, c);
            next -= l;
        }
    }
    follow(strongest_, strongestAge_, most, dt);
}

void Lab::dot(const Point& p, float r, const Colour& c) {
    const float x = area_.left + panX_ + p.x * zoom_, y = area_.top + panY_ + p.y * zoom_;
    if (!inside(area_, x, y)) return;
    for (const Box& b : covers_)
        if (inside(b, x, y)) return;
    a_.disc(p, r, c);
}

void Lab::drawParts() {
    ++screenFrame_;
    for (const ckt::Part& p : sheet_.parts) {
        const int live = livePart(p.id);
        drawSymbol(p, live, 1.0f);
        // Pins that nothing is connected to, and that need something.
        const int here = static_cast<int>(&p - sheet_.parts.data());
        if (ckt::isBoard(p.is) || static_cast<size_t>(here) >= nets_.loose.size()) continue;
        for (size_t k = 0; k < nets_.loose[static_cast<size_t>(here)].size(); ++k) {
            if (!nets_.loose[static_cast<size_t>(here)][k] || ckt::spare(p, static_cast<int>(k))) continue;
            const ckt::Spot s = p.pin(static_cast<int>(k));
            a_.circle({static_cast<float>(s.x) * kStep, static_cast<float>(s.y) * kStep}, 2.6f, hex(theme::kWarn, 0.95f), 1.2f);
        }
    }
    for (auto it = screens_.begin(); it != screens_.end();) {  // (displays that are no longer there)
        if (it->second.frame == screenFrame_) ++it;
        else safeRelease(it->second.bitmap), it = screens_.erase(it);
    }
    // Marks at the parts that the review has something to say about.
    std::set<int> told;
    for (const ckt::Finding& f : findings_) {
        const int i = sheet_.part(f.part);
        if (i < 0 || f.level == ckt::Finding::Note || !told.insert(f.part).second) continue;
        const ckt::Rect b = sheet_.box(sheet_.parts[static_cast<size_t>(i)]);
        const Point     p{static_cast<float>(b.x1) * kStep + 4.0f, static_cast<float>(b.y0) * kStep - 4.0f};
        a_.disc(p, 6.5f, hex(f.level == ckt::Finding::Problem ? theme::kBad : theme::kWarn));
        words(L"!", p.x, p.y, kFontBadge, hex(0xFFFFFF), 0);
    }
}

// What stands beside a part besides its name.
std::wstring Lab::tagText(const ckt::Part& p, int live) {
    std::wstring t = fromUtf8(ckt::valueOf(p));
    if (live_.deviceOf(live) < 0) return t;
    if (p.is == ckt::Is::Voltmeter || p.is == ckt::Is::Ammeter) {
        return steady({wTag, p.id, 0}, [&] {
            const ckt::Live::Means m    = live_.meter(live);
            const bool             volt = p.is == ckt::Is::Voltmeter;
            const double           mean = volt ? m.volts : m.amps, rms = volt ? m.rmsVolts : m.rmsAmps;
            const char*            unit = volt ? "V" : "A";
            // A voltage that keeps changing its sign has no mean worth showing: then its RMS, as a meter for alternating current does.
            return (volt ? m.acVolts : m.acAmps) && rms > 1e-9 ? labValue(rms, unit, 4) + L" AC" : labValue(mean, unit, 4);
        });
    }
    if (showNumbers_ && (twoPins(p) || p.kind().group == ckt::gTransistor))
        t += (t.empty() ? L"" : L"  ") + steady({wTag, p.id, 1}, [&] { return labValue(live_.through(live), "A"); });
    return t;
}

namespace {
// What stands where on the sheet, by squares of it: words are only compared with their neighbours, however large the circuit is.
class Crowd {
public:
    explicit Crowd(const ckt::Sheet& s) {
        auto thin = [this](double x0, double y0, double x1, double y1, double half, double bad) {  // a line
            add({{std::min(x0, x1) - half, std::min(y0, y1) - half, std::max(x0, x1) + half, std::max(y0, y1) + half}, bad, -1, true, false, 0});
        };
        for (const ckt::Wire& w : s.wires)
            for (size_t i = 0; i + 1 < w.pts.size(); ++i) thin(w.pts[i].x, w.pts[i].y, w.pts[i + 1].x, w.pts[i + 1].y, 0.08, 10.0);
        for (size_t i = 0; i < s.parts.size(); ++i) {
            const ckt::Part& p = s.parts[i];
            const ckt::Rect  b = s.box(p);
            add({b, 25.0, static_cast<int>(i), false, false, 0});
            for (size_t k = 0; k < p.kind().pins.size(); ++k) {  // the leads from the body to the pins
                const ckt::Spot q = p.pin(static_cast<int>(k));
                thin(std::clamp(static_cast<double>(q.x), b.x0, b.x1), std::clamp(static_cast<double>(q.y), b.y0, b.y1), q.x, q.y, 0.1, 9.0);
            }
        }
    }
    size_t words(const ckt::Rect& r) { return add({r, 30.0, -1, false, true, 0}); }
    void   forget(size_t n) { all_[n].bad = 0.0; }

    // How badly words at r are in the way of something else. part: whose words they are; over: a line runs behind them.
    double clash(const ckt::Rect& r, int part, bool& over) {
        const ckt::Rect wide{r.x0 - 0.4, r.y0, r.x1 + 0.4, r.y1};  // (words side by side would be read as one)
        double          bad = 0.0;
        ++question_;
        squares(wide, [&](std::vector<size_t>& here) {
            for (size_t n : here) {
                Thing& t = all_[n];
                if (t.asked == question_ || !t.at.meets(t.words ? wide : r) || (t.part >= 0 && t.part == part)) continue;
                t.asked = question_;  // (it may be in several squares)
                bad += t.bad;
                over = over || t.line;
            }
        });
        return bad;
    }

private:
    struct Thing {
        ckt::Rect at;
        double    bad;   // how much it minds; 0: it is gone
        int       part;  // whose body it is, or -1
        bool      line, words;
        unsigned  asked;
    };
    size_t add(const Thing& t) {
        all_.push_back(t);
        squares(t.at, [&](std::vector<size_t>& here) { here.push_back(all_.size() - 1); });
        return all_.size() - 1;
    }
    template <class F>
    void squares(const ckt::Rect& r, F f) {  // eight steps wide; what lies outside of them all belongs to the outermost
        auto      of = [](double x) { return static_cast<int>(std::floor(std::clamp(x, -2400.0, 2400.0) / 8.0)) + 300; };
        const int x0 = of(r.x0), x1 = of(r.x1), y1 = of(r.y1);
        for (int y = of(r.y0); y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) f(squares_[y * 1000 + x]);
    }
    std::vector<Thing>                           all_;
    std::unordered_map<int, std::vector<size_t>> squares_;
    unsigned                                     question_ = 0;
};
}  // namespace

// "50 mV, 1 kHz" as two lines, if there is no room for one.
static bool halves(const std::wstring& s, std::wstring& first, std::wstring& second) {
    size_t at = s.find(L", "), skip = 1;
    if (at == std::wstring::npos) at = s.find(L"  "), skip = 2;
    if (at == std::wstring::npos) return false;
    first = s.substr(0, at), second = s.substr(at + skip + (skip == 1 ? 1 : 0));
    return true;
}

// Finds a place for the name and the value of each part: above and below, or beside it, where the least is in the way.
void Lab::placeTags() {
    tagsFor_ = tagsKey();
    tags_.assign(sheet_.parts.size(), Tag{});
    tagsAt_.assign(sheet_.parts.size(), {});
    netTags_.clear(), netTagsAt_.clear();
    const double line = 0.95;  // steps
    struct Words {
        bool   on = false;
        double name = 0.0, whole = 0.0, half[2] = {0.0, 0.0};  // how wide: the name, the value in one line, the value in two
    };
    std::vector<Words>               all(sheet_.parts.size());
    std::vector<std::vector<size_t>> there(all.size());  // the places in the crowd that a part's words take
    Crowd                            crowd(sheet_);
    for (size_t i = 0; i < all.size(); ++i) {
        const ckt::Part& p = sheet_.parts[i];
        const ckt::Rect  b = sheet_.box(p);
        if (ckt::isBoard(p.is)) {
            tagsAt_[i].push_back({b.x0, b.y0 - 1.3, b.x0 + 0.2 + static_cast<double>(widthOf(fromUtf8(p.name), kFontKey) / kStep), b.y0 - 0.3});
            crowd.words(tagsAt_[i][0]);
        }
        if (p.name.empty() || ckt::isBoard(p.is) || p.is == ckt::Is::Ground || p.is == ckt::Is::Label || p.is == ckt::Is::Note) continue;
        std::wstring value = fromUtf8(ckt::valueOf(p)), first, second;
        if (p.is == ckt::Is::Voltmeter || p.is == ckt::Is::Ammeter) value = L"\u221200.00 mV";
        else if (showNumbers_ && (twoPins(p) || p.kind().group == ckt::gTransistor)) value += L"  \u22120.00 mA";
        const FontId font = p.is == ckt::Is::Voltmeter || p.is == ckt::Is::Ammeter ? kFontKey : kFontSmall;
        auto         wide = [&](const std::wstring& s, FontId f) { return s.empty() ? 0.0 : static_cast<double>(widthOf(s, f) / kStep); };
        all[i].on   = true;
        all[i].name = wide(fromUtf8(p.name), kFontSmall);
        for (int t : {ckt::kTraceVolts, ckt::kTraceAmps, ckt::kTraceWatts}) all[i].name += p.is != ckt::Is::Probe && (p.trace & t) ? 0.62 : 0.0;  // (the scope's colours)
        all[i].whole = wide(value, font);
        if (halves(value, first, second)) all[i].half[0] = wide(first, font), all[i].half[1] = wide(second, font);
    }
    auto place = [&](size_t i) {
        const ckt::Part& p = sheet_.parts[i];
        const ckt::Rect  b = sheet_.box(p);
        const Words&     w = all[i];
        const double     cx = 0.5 * (b.x0 + b.x1), cy = 0.5 * (b.y0 + b.y1), gap = 0.26;
        bool             upright = false;  // its pins are above and below: there is room beside it
        for (size_t k = 0; k < p.kind().pins.size(); ++k) {
            const ckt::Spot s = p.pin(static_cast<int>(k));
            upright = upright || s.y < b.y0 - 0.2 || s.y > b.y1 + 0.2;
        }
        const double up = upright ? 4.0 : 0.0, by = upright ? 0.0 : 4.0;
        for (size_t n : there[i]) crowd.forget(n);
        there[i].clear();
        std::vector<ckt::Rect> best;
        double                 least = 1e9;
        for (int two = 0; two < (w.half[0] > 0.0 ? 2 : 1); ++two) {
            const int    values = w.whole <= 0.0 ? 0 : two ? 2 : 1;
            const double h = (1.0 + values) * line;
            struct Try {
                double x, y;  // of the first line's middle
                int    side;
                double like;
                bool   around, corner;  // the value on the other side of the part; in an empty corner of its box
            };
            std::vector<Try> tries = {
                {cx, b.y0 - gap - 0.5 * line, 0, up, true, false},
                {b.x1 + gap, cy - 0.5 * h + 0.5 * line, 1, by, false, false},
                {b.x0 - gap, cy - 0.5 * h + 0.5 * line, -1, by + 1.0, false, false},
                {cx, b.y0 - gap - h + 0.5 * line, 0, up + 1.5, false, false},
                {cx, b.y1 + gap + 0.5 * line, 0, up + 2.0, false, false},
                {b.x1 + gap, b.y0 - 0.5 * line, 1, 5.0, false, false},
                {b.x1 + gap, b.y1 - 0.5 * line, 1, 5.5, false, false},
                {b.x0 - gap, b.y0 - 0.5 * line, -1, 6.0, false, false},
                {b.x0 - gap, b.y1 - 0.5 * line, -1, 6.5, false, false},
                {cx + 0.35, b.y0 - gap - h + 0.5 * line, 1, 4.5, false, false},
                {cx - 0.35, b.y0 - gap - h + 0.5 * line, -1, 5.0, false, false},
                {cx + 0.35, b.y1 + gap + 0.5 * line, 1, 5.0, false, false},
                {cx - 0.35, b.y1 + gap + 0.5 * line, -1, 5.5, false, false},
            };
            if ((p.is == ckt::Is::OpAmp || p.is == ckt::Is::Comparator) && (p.turn & 3) == 0) {  // beside its slanting edges
                const double x = p.flip ? cx - 0.7 : cx + 0.7;
                tries.push_back({x, b.y0 - 0.9 + 0.5 * line, p.flip ? -1 : 1, -1.0, false, true});
                tries.push_back({x, b.y1 + 0.9 - h + 0.5 * line, p.flip ? -1 : 1, 0.0, false, true});
            }
            for (const Try& t : tries) {
                std::vector<ckt::Rect> r;
                auto                   at = [&](double y, double width) {
                    const double x0 = t.side < 0 ? t.x - width : t.side > 0 ? t.x : t.x - 0.5 * width;
                    r.push_back({x0, y - 0.45 * line, x0 + width, y + 0.45 * line});
                };
                at(t.y, w.name);
                const double y1 = t.around ? b.y1 + gap + 0.5 * line : t.y + line;
                if (values == 1) at(y1, w.whole);
                if (values == 2) at(y1, w.half[0]), at(y1 + line, w.half[1]);
                bool   over = false;
                double bad  = t.like + (two ? 1.5 : 0.0);
                for (const ckt::Rect& q : r) bad += crowd.clash(q, static_cast<int>(i), over) + (!t.corner && b.meets(q) ? 6.0 : 0.0);
                if (bad >= least - 1e-9) continue;
                least = bad, best = r;
                Tag& tag  = tags_[i];
                tag.on    = true, tag.two = two == 1, tag.over = over, tag.side = t.side;
                tag.name  = {static_cast<float>(t.x) * kStep, static_cast<float>(t.y) * kStep};
                tag.value = {static_cast<float>(t.x) * kStep, static_cast<float>(y1) * kStep};
            }
        }
        tagsAt_[i] = best;
        for (const ckt::Rect& q : best) there[i].push_back(crowd.words(q));
    };
    // Each in turn takes the best place that the others leave; when all stand somewhere, each may think again.
    for (int round = 0; round < 3; ++round)
        for (size_t i = 0; i < all.size(); ++i)
            if (all[i].on) place(i);
    if (!showNumbers_) return;
    // The voltage of each net, over the longest level stretch of its wires.
    std::vector<std::vector<size_t>> wiresOf(static_cast<size_t>(nets_.count) + 1);
    for (size_t i = 0; i < sheet_.wires.size() && i < nets_.wires.size(); ++i) wiresOf[static_cast<size_t>(std::clamp(nets_.wires[i], 0, nets_.count))].push_back(i);
    for (int n = 1; n <= nets_.count; ++n) {
        double    best = 4.0;
        Tag       tag;
        ckt::Rect where;
        for (size_t i : wiresOf[static_cast<size_t>(n)]) {
            const std::vector<ckt::Spot>& q = sheet_.wires[i].pts;
            for (size_t k = 0; k + 1 < q.size(); ++k) {
                if (q[k].y != q[k + 1].y) continue;
                const double    l = std::abs(q[k].x - q[k + 1].x), x = 0.5 * (q[k].x + q[k + 1].x), y = q[k].y - 0.62;
                const ckt::Rect r{x - 1.7, y - 0.42, x + 1.7, y + 0.42};
                bool            over = false;
                const double    good = std::min(l, 9.0) - 0.5 * crowd.clash(r, -1, over);
                if (l < 2.0 || good <= best - 3.0 || (tag.on && good <= best)) continue;
                best      = good;
                tag.on    = true;
                tag.net   = n;
                tag.value = {static_cast<float>(x) * kStep, static_cast<float>(y) * kStep};
                where     = r;
            }
        }
        if (tag.on) netTags_.push_back(tag), netTagsAt_.push_back(where), crowd.words(where);
    }
}

void Lab::drawTags() {
    if (tagsFor_ != tagsKey() || tags_.size() != sheet_.parts.size()) placeTags();
    if (zoom_ < 0.42f) return;  // (too small to read)
    auto covering = [&](const Box& r) { covers_.push_back({area_.left + panX_ + r.left * zoom_, area_.top + panY_ + r.top * zoom_, area_.left + panX_ + r.right * zoom_, area_.top + panY_ + r.bottom * zoom_}); };
    std::map<int, std::vector<int>> shown;  // the scope's places by part
    for (int k = 0; k < ckt::Record::kMost; ++k)
        if (live_.channels()[static_cast<size_t>(k)].part) shown[live_.channels()[static_cast<size_t>(k)].part].push_back(k);
    for (size_t i = 0; i < sheet_.parts.size(); ++i) {
        const ckt::Part& p = sheet_.parts[i];
        if (ckt::isBoard(p.is)) {
            const ckt::Rect b = sheet_.box(p);
            words(fromUtf8(p.name), static_cast<float>(b.x0) * kStep + 2.0f, static_cast<float>(b.y0) * kStep - 11.0f, kFontKey, hex(theme::kMuted), 1);
        }
        if (!tags_[i].on) continue;
        const Tag&         t = tags_[i];
        const bool         meter = p.is == ckt::Is::Voltmeter || p.is == ckt::Is::Ammeter;
        const std::wstring name = fromUtf8(p.name);
        if (t.over)  // (the wire behind them is hidden a little)
            for (const ckt::Rect& q : tagsAt_[i]) {
                const Box r{static_cast<float>(q.x0) * kStep - 2.0f, static_cast<float>(q.y0) * kStep, static_cast<float>(q.x1) * kStep + 2.0f, static_cast<float>(q.y1) * kStep};
                round(r, 3.0f, hex(kPaper(), 0.85f)), covering(r);
            }
        words(name, t.name.x, t.name.y, kFontSmall, hex(theme::kMuted), t.side);
        if (const auto it = shown.find(p.id); it != shown.end()) {  // in which colours the scope draws it
            const float w  = widthOf(name, kFontSmall);
            float       x  = t.side < 0 ? t.name.x - w - 6.5f : t.name.x + (t.side > 0 ? w : 0.5f * w) + 6.5f;
            for (int k : it->second) a_.disc({x, t.name.y + 0.5f}, 3.2f, traceColour(k)), x += t.side < 0 ? -8.5f : 8.5f;
        }
        const std::wstring v = tagText(p, livePart(p.id));
        const Colour       c = hex(theme::kText, meter ? 1.0f : 0.9f);
        std::wstring       first, second;
        if (t.two && halves(v, first, second)) words(first, t.value.x, t.value.y, kFontSmall, c, t.side), words(second, t.value.x, t.value.y + 0.95f * kStep, kFontSmall, c, t.side);
        else if (!v.empty()) words(v, t.value.x, t.value.y, meter ? kFontKey : kFontSmall, c, t.side);
    }
    for (const Tag& t : netTags_) {
        const std::wstring& v = steady({wNetTag, t.net, 0}, [&] { return labValue(seenVolts(t.net), "V"); });
        const float         w = 0.5f * widthOf(v, kFontSmall) + 4.0f;
        const Box           r{t.value.x - w, t.value.y - 6.5f, t.value.x + w, t.value.y + 6.5f};
        round(r, 4.0f, hex(theme::kSurface, 0.92f)), covering(r);
        words(v, t.value.x, t.value.y, kFontSmall, hex(theme::kText), 0);
    }
}

void Lab::drawPicked() {
    for (const ckt::Part& p : sheet_.parts) {
        const bool picked = picked_.count(p.id) != 0, hot = !held() && under_.what == Under::Part && under_.id == p.id && !carried_.on && !pulled_.on;
        if (!picked && !hot) continue;
        const ckt::Rect b = sheet_.box(p);
        const Box       r{static_cast<float>(b.x0) * kStep - 3.0f, static_cast<float>(b.y0) * kStep - 3.0f, static_cast<float>(b.x1) * kStep + 3.0f, static_cast<float>(b.y1) * kStep + 3.0f};
        if (p.is != ckt::Is::Camera) round(r, 5.0f, hex(theme::kAccent, picked ? 0.10f : 0.05f));  // (its picture keeps its colours)
        else if (!picked) edge(r, 5.0f, hex(theme::kAccent, 0.45f), 1.0f / std::min(1.0f, zoom_));
        if (picked) edge(r, 5.0f, hex(theme::kAccent, 0.85f), 1.2f / std::min(1.0f, zoom_));
    }
    // The pin where a wire would begin or end.
    if ((under_.what == Under::Pin || under_.what == Under::Joint) && !carried_.on && (!held() || hold_ == Hold::Wire))
        a_.circle({static_cast<float>(under_.at.x) * kStep, static_cast<float>(under_.at.y) * kStep}, 5.0f, hex(theme::kAccent), 1.6f);
    if (hold_ == Hold::Choose && moved_) {
        const Point a = toSheet(pressX_, pressY_), b = toSheet(a_.mouseX_, a_.mouseY_);
        const Box   r{std::min(a.x, b.x) * kStep, std::min(a.y, b.y) * kStep, std::max(a.x, b.x) * kStep, std::max(a.y, b.y) * kStep};
        fill(r, hex(theme::kAccent, 0.10f));
        edge(r, 0.0f, hex(theme::kAccent, 0.8f), 1.0f / zoom_);
    }
}

void Lab::drawPulled() {
    if (pulled_.on) {
        std::vector<Point> pts;
        for (const ckt::Spot& s : pulled_.set) pts.push_back({static_cast<float>(s.x) * kStep, static_cast<float>(s.y) * kStep});
        for (size_t i = 1; i < pulled_.way.size(); ++i) pts.push_back({static_cast<float>(pulled_.way[i].x) * kStep, static_cast<float>(pulled_.way[i].y) * kStep});
        a_.polyline(pts, hex(theme::kAccent), 2.4f, a_.roundStroke_);
        a_.disc(pts.front(), 3.2f, hex(theme::kAccent));
        a_.disc(pts.back(), 3.2f, hex(theme::kAccent));
    }
    if (carried_.on && inside(area_, a_.mouseX_, a_.mouseY_)) {
        const Colour c = hex(theme::kAccent);
        drawSymbol(carried_.part, -1, 0.85f, &c);
        // Where it will be connected.
        for (size_t k = 0; k < carried_.part.kind().pins.size(); ++k) {
            const ckt::Spot s = carried_.part.pin(static_cast<int>(k));
            bool            touches = false;
            for (const ckt::Wire& w : sheet_.wires) {
                int    stretch = 0;
                double d       = 1.0;
                nearestOn(w, s.x, s.y, stretch, d);
                touches = touches || d < 0.01;
            }
            for (const ckt::Part& p : sheet_.parts)
                for (size_t j = 0; j < p.kind().pins.size() && !touches; ++j) touches = p.pin(static_cast<int>(j)) == s;
            if (touches) a_.disc({static_cast<float>(s.x) * kStep, static_cast<float>(s.y) * kStep}, 4.5f, hex(theme::kGood));
        }
    }
}

// ---- The magnetic field --------------------------------------------------------------------------------------------------------------
// As if the circuit lay on a table as it is drawn, one step of the grid 2.54 mm wide: by Biot and Savart's law each straight
// piece of a current adds its share at every place, upright on the sheet. The shares for one ampere are worked out once for a
// drawing, a few of them each frame; after that the field follows the currents at once.
void Lab::readField() {
    FieldMap& f = field_;
    if (f.version != version_) {
        if (held()) return;
        f.version = version_;
        f.stretches.clear();
        for (const ckt::Wire& w : live_.sheet().wires) {
            const int i = static_cast<int>(&w - live_.sheet().wires.data());
            for (size_t k = 0; k + 1 < w.pts.size(); ++k)
                f.stretches.push_back({i, -1, 0, static_cast<float>(w.pts[k].x), static_cast<float>(w.pts[k].y), static_cast<float>(w.pts[k + 1].x), static_cast<float>(w.pts[k + 1].y)});
        }
        // Through a part the current runs from its pins to its middle.
        for (const ckt::Part& p : live_.sheet().parts) {
            const int i = static_cast<int>(&p - live_.sheet().parts.data());
            if (live_.deviceOf(i) < 0) continue;
            const ckt::Rect b = live_.sheet().box(p);
            for (size_t k = 0; k < p.kind().pins.size(); ++k) {
                if (live_.nets().loose[static_cast<size_t>(i)][k]) continue;
                const ckt::Spot s = p.pin(static_cast<int>(k));
                f.stretches.push_back({-1, i, static_cast<int>(k), static_cast<float>(s.x), static_cast<float>(s.y), static_cast<float>(0.5 * (b.x0 + b.x1)), static_cast<float>(0.5 * (b.y0 + b.y1))});
            }
        }
        ckt::Rect b = live_.sheet().bounds();
        if (b.x1 < b.x0) b = {0.0, 0.0, 1.0, 1.0};
        f.edge = std::max(8.0, 0.35 * std::max(b.x1 - b.x0, b.y1 - b.y0));
        b.x0 -= f.edge, b.y0 -= f.edge, b.x1 += f.edge, b.y1 += f.edge;
        // At most 5,000 places, and few enough for the shares to take no more than some megabytes.
        const double most = std::min(5000.0, 2.4e6 / std::max<double>(1.0, static_cast<double>(f.stretches.size())));
        f.cell            = std::max(0.5, std::sqrt((b.x1 - b.x0) * (b.y1 - b.y0) / most));
        f.x0 = b.x0, f.y0 = b.y0;
        f.w = static_cast<int>((b.x1 - b.x0) / f.cell) + 1, f.h = static_cast<int>((b.y1 - b.y0) / f.cell) + 1;
        f.share.assign(f.stretches.size() * static_cast<size_t>(f.w * f.h), 0.0f);
        f.next = 0;
        safeRelease(f.bitmap);
    }
    const size_t places = static_cast<size_t>(f.w * f.h);
    for (const double until = nowSeconds() + 0.004; f.next < static_cast<int>(f.stretches.size()) && nowSeconds() < until; ++f.next) {
        const FieldMap::Stretch& s   = f.stretches[static_cast<size_t>(f.next)];
        float*                   out = f.share.data() + static_cast<size_t>(f.next) * places;
        // (y points down on the sheet; the field counts as positive when it comes towards whoever looks at it)
        for (int j = 0; j < f.h; ++j)
            for (int i = 0; i < f.w; ++i)
                *out++ = static_cast<float>(ckt::segmentField(static_cast<double>(s.x0) * kPitch, -static_cast<double>(s.y0) * kPitch, static_cast<double>(s.x1) * kPitch, -static_cast<double>(s.y1) * kPitch,
                                                              (f.x0 + (i + 0.5) * f.cell) * kPitch, -(f.y0 + (j + 0.5) * f.cell) * kPitch, 0.4e-3));
    }
    std::vector<float> now(places, 0.0f);
    for (int k = 0; k < f.next; ++k) {
        const FieldMap::Stretch& s = f.stretches[static_cast<size_t>(k)];
        const float              a = static_cast<float>(s.wire >= 0 ? live_.wireAmps(s.wire) : paused_ ? live_.amps(s.part, s.pin) : live_.seenAmps(s.part, s.pin));
        if (a == 0.0f || !std::isfinite(a)) continue;
        const float* share = f.share.data() + static_cast<size_t>(k) * places;
        for (size_t i = 0; i < places; ++i) now[i] += a * share[i];
    }
    if (f.sum.size() != places) f.sum = now;
    double most = 1e-12;
    for (size_t i = 0; i < places; ++i) {
        f.sum[i] += (now[i] - f.sum[i]) * 0.35f;  // (what changes quicker than the screen shows its mean)
        most = std::max(most, static_cast<double>(std::fabs(f.sum[i])));
    }
    f.top = most > f.top ? most : f.top + (most - f.top) * 0.02;
}

void Lab::drawField() {
    FieldMap& f = field_;
    if (f.w <= 0 || f.sum.size() != static_cast<size_t>(f.w * f.h) || held()) return;
    f.pixels.resize(f.sum.size());
    const uint32_t out = theme::light ? 0xD6302F : 0xF2605F, in = theme::light ? 0x1F6FD0 : 0x3F97F6;  // towards us, away
    for (size_t i = 0; i < f.sum.size(); ++i) {
        // Over three tenfolds: close to a wire the field is a hundred times what it is a hand's breadth away. The map fades
        // out towards its rim: the field does not end there, only the drawing of it.
        const int      col = static_cast<int>(i) % f.w, row = static_cast<int>(i) / f.w, rim = std::min({col, row, f.w - 1 - col, f.h - 1 - row});
        const double   soft = std::clamp(rim * f.cell / (0.7 * f.edge), 0.0, 1.0);
        const double   t = std::clamp(1.0 + std::log10(std::max(1e-9, std::fabs(static_cast<double>(f.sum[i])) / f.top)) / 3.0, 0.0, 1.0) * soft * (2.0 - soft);
        const uint32_t a = static_cast<uint32_t>(std::lround(150.0 * t)), c = f.sum[i] > 0.0f ? out : in;
        f.pixels[i]      = a << 24 | ((c >> 16 & 255) * a / 255) << 16 | ((c >> 8 & 255) * a / 255) << 8 | (c & 255) * a / 255;
    }
    const D2D1_SIZE_U size = D2D1::SizeU(static_cast<UINT32>(f.w), static_cast<UINT32>(f.h));
    if (!f.bitmap) {
        const D2D1_BITMAP_PROPERTIES bp = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        if (FAILED(static_cast<ID2D1RenderTarget*>(a_.dc_)->CreateBitmap(size, f.pixels.data(), static_cast<UINT32>(f.w) * 4, bp, &f.bitmap))) return;
    } else {
        f.bitmap->CopyFromMemory(nullptr, f.pixels.data(), static_cast<UINT32>(f.w) * 4);
    }
    const float x = static_cast<float>(f.x0) * kStep, y = static_cast<float>(f.y0) * kStep, c = static_cast<float>(f.cell) * kStep;
    const Box   r{x, y, x + c * static_cast<float>(f.w), y + c * static_cast<float>(f.h)};
    static_cast<ID2D1RenderTarget*>(a_.dc_)->DrawBitmap(f.bitmap, r, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
}

// ---- Over the sheet --------------------------------------------------------------------------------------------------------------------
std::wstring Lab::underText(const Under& u) {
    if (u.what == Under::Wire || u.what == Under::Joint) {
        const int i = liveWire(u.id);
        if (i < 0) return L"";
        const int          net  = live_.nets().wires[static_cast<size_t>(i)];
        const std::wstring name = fromUtf8(live_.nets().names[static_cast<size_t>(net)]) + L"\n";
        for (size_t k = 0; k < live_.sheet().parts.size(); ++k)
            if (live_.sheet().parts[k].is == ckt::Is::Camera && live_.nets().pins[k][0] == net) return name + L"The ribbon of a camera";
        return name + labValue(paused_ ? live_.net(net) : seenVolts(net), "V") + L"   " + labValue(std::fabs(live_.wireAmps(i)), "A");
    }
    const int i = livePart(u.id);
    if (i < 0) return L"";
    const ckt::Part& p = live_.sheet().parts[static_cast<size_t>(i)];
    if (u.what == Under::Pin) {
        std::wstring t = fromUtf8(p.name + (p.name.empty() ? "" : "  ") + p.kind().pins[static_cast<size_t>(u.pin)].name) + L"\n";
        if (p.is == ckt::Is::Camera) return t + L"Its ribbon";
        if (ckt::isBoard(p.is) && ckt::boardOf(p.is).pins[static_cast<size_t>(u.pin)].foot == ckt::Foot::Camera) return t + L"For the ribbon of a camera";
        t += labValue(live_.volts(i, u.pin), "V");
        const double a = live_.amps(i, u.pin);
        if (live_.deviceOf(i) >= 0) t += L"   " + labValue(std::fabs(a), "A") + (std::fabs(a) < 1e-12 ? L"" : a > 0.0 ? L" in" : L" out");
        return t;
    }
    std::wstring t = fromUtf8(p.name + (p.name.empty() ? "" : "  ") + p.kind().name);
    const std::wstring v = fromUtf8(ckt::valueOf(p));
    if (!v.empty()) t += L"  " + v;
    if (const std::wstring air = airText(p); !air.empty()) t += L"\n" + air;
    if (live_.deviceOf(i) < 0 || ckt::isBoard(p.is) || p.is == ckt::Is::Pendulum || p.is == ckt::Is::Camera) return t;
    if (p.kind().pins.empty()) return t + L"\n" + seenText(p, i);
    const ckt::Live::Means m = live_.meter(i);
    const bool             ac = m.rmsVolts > 1.02 * std::fabs(m.volts) + 1e-9 || m.rmsAmps > 1.02 * std::fabs(m.amps) + 1e-12;
    t += L"\n" + labValue(live_.across(i), "V") + L"   " + labValue(live_.through(i), "A") + L"   " + labValue(live_.watts(i), "W");
    if (ac) t += L"\nRMS " + labValue(m.rmsVolts, "V") + L"   " + labValue(m.rmsAmps, "A") + L"   mean " + labValue(m.watts, "W");
    const std::wstring more = seenText(p, i);
    if (!more.empty()) t += L"\n" + more;
    return t;
}

// What the mouse can do there besides picking and moving it: with the parts that one turns or presses to see what happens.
std::wstring Lab::hintText(const Under& u) const {
    const int i = u.what == Under::Part ? sheet_.part(u.id) : -1;
    if (i < 0) return L"";
    const ckt::Part& p = sheet_.parts[static_cast<size_t>(i)];
    if (p.is == ckt::Is::Switch || p.is == ckt::Is::Changeover) return L"Click to switch it";
    if (p.is == ckt::Is::Button) return L"Hold it down with the mouse";
    if (p.is == ckt::Is::SdCard) return !cardAt(a_.mouseX_, a_.mouseY_, p, picked_ == std::set<int>{p.id}) ? L"" : p.get("card") > 0.5 ? L"Click the card: it comes out" : L"Click the card: it goes in again";
    if (p.is == ckt::Is::Pendulum) return L"Take a ball with the mouse and pull";
    if (p.is == ckt::Is::Keypad) return L"Hold a key down with the mouse";
    if (p.is == ckt::Is::Encoder) return L"Drag the knob round, or Shift + wheel; press its middle";
    if (p.is == ckt::Is::Joystick) return L"Drag the stick; the small button presses it";
    if (p.is == ckt::Is::Pir) return L"Hold the mouse on its dome: somebody moves there";
    if (p.is == ckt::Is::Remote) return L"Hold one of its keys down with the mouse";
    if (p.is == ckt::Is::Infrared) return L"Hold the mouse on its lens: a hand covers it";
    if (p.is == ckt::Is::Camera) return std::lround(p.get("scene")) == 0 ? L"Draw on the sheet; the frame moves the camera" : std::lround(p.get("scene")) == 1 ? L"Drop a picture on it" : L"";
    const ckt::Group g = p.kind().group;
    const int        f = g == ckt::gBasic || g == ckt::gSource || g == ckt::gLoad || g == ckt::gField || g == ckt::gModule || g == ckt::gDisplay ? mainField(p) : -1;
    return f < 0 ? L"" : L"Shift + wheel: " + fromUtf8(p.kind().fields[static_cast<size_t>(f)].label);
}

// What the mouse is over, in numbers that are renewed a few times a second.
void Lab::drawSheetTip() {
    if (under_.what == Under::Nothing || held() || carried_.on || menu_.open || gallery_ || now_ - hoverT_ < 0.35 || !a_.mouseInside_ || a_.pictureWanted_) return;
    const int part = under_.what == Under::Part ? sheet_.part(under_.id) : -1;
    const ckt::Is kind = part < 0 ? ckt::Is::Ground : sheet_.parts[static_cast<size_t>(part)].is;
    if (kind == ckt::Is::Camera && !sheet_.parts[static_cast<size_t>(part)].text.empty() && paperUnder(a_.mouseX_, a_.mouseY_)) return;  // (whoever has begun to draw knows)
    const std::wstring& all = steady({wUnder, under_.id * 100 + under_.pin + 1, static_cast<int>(under_.what)}, [&] { return underText(under_); });
    if (all.empty()) return;
    std::vector<std::wstring> lines;
    for (size_t at = 0; at <= all.size();) {
        const size_t end = std::min(all.find(L'\n', at), all.size());
        lines.push_back(all.substr(at, end - at));
        at = end + 1;
    }
    const std::wstring hint = hintText(under_);
    float              w    = std::max(60.0f, widthOf(hint, kFontSmall));
    for (size_t i = 0; i < lines.size(); ++i) w = std::max(w, widthOf(lines[i], i ? kFontKey : kFontSmall));
    w += 20.0f;
    const float h = 12.0f + 18.0f * static_cast<float>(lines.size() + !hint.empty());
    float       x = std::min(a_.mouseX_ + 16.0f, area_.right - w - 6.0f), y = a_.mouseY_ + 22.0f + h > area_.bottom ? a_.mouseY_ - 14.0f - h : a_.mouseY_ + 20.0f;
    if (kind == ckt::Is::Pendulum || kind == ckt::Is::Camera || (ckt::isControl(kind) && kind <= ckt::Is::Infrared)) {
        // (Not over the arms, nor over the picture: one wants to see them.)
        const ckt::Rect b  = sheet_.box(sheet_.parts[static_cast<size_t>(part)]);
        const float     k  = kStep * zoom_, top = area_.top + panY_;
        x = std::clamp(area_.left + panX_ + static_cast<float>(b.x0) * k, area_.left + 6.0f, std::max(area_.left + 6.0f, area_.right - w - 6.0f));
        y = top + static_cast<float>(b.y1) * k + 8.0f;
        if (y + h > area_.bottom - 6.0f) y = std::max(area_.top + 6.0f, top + static_cast<float>(b.y0) * k - 8.0f - h);
    }
    round({x + 1.0f, y + 3.0f, x + w + 1.0f, y + h + 3.0f}, 7.0f, hex(0x000000, theme::kShadowAlpha));
    round(boxOf(x, y, w, h), 7.0f, hex(theme::kSurface, 0.97f));
    edge(boxOf(x, y, w, h), 7.0f, hex(theme::kLine));
    for (size_t i = 0; i < lines.size(); ++i)
        write(lines[i], boxOf(x + 10.0f, y + 6.0f + 18.0f * static_cast<float>(i), w - 20.0f, 18.0f), i ? kFontKey : kFontSmall, hex(i ? theme::kText : theme::kMuted));
    if (!hint.empty()) write(hint, boxOf(x + 10.0f, y + 6.0f + 18.0f * static_cast<float>(lines.size()), w - 20.0f, 18.0f), kFontSmall, hex(theme::kFaint));
}

// What the colours mean.
void Lab::drawLegend() {
    float y = area_.bottom - 26.0f;
    auto  scale = [&](const std::wstring& what, double top, const char* unit, bool field) {
        const std::wstring lo = labValue(-top, unit, 2, true), hi = L"+" + labValue(top, unit, 2, true);
        const float        w = 90.0f, x1 = area_.right - 14.0f - widthOf(hi, kFontSmall), x0 = x1 - 6.0f - w, xl = x0 - 6.0f - widthOf(lo, kFontSmall);
        const int          n = 24;
        if (y > area_.bottom - 30.0f && xl - 14.0f - widthOf(what, kFontSmall) < toolsEnd_) y -= 28.0f;  // (no room beside the tools: above them)
        for (int i = 0; i < n; ++i) {
            const double v = -1.0 + 2.0 * (i + 0.5) / n;
            const Colour c = field ? hex(v > 0.0 ? (theme::light ? 0xD6302F : 0xF2605F) : theme::light ? 0x1F6FD0 : 0x3F97F6, static_cast<float>(0.6 * std::fabs(v))) : voltColour({std::max(0.0, v * top_), std::max(0.0, -v * top_)});
            fill({x0 + w * static_cast<float>(i) / n, y + 7.0f, x0 + w * static_cast<float>(i + 1) / n + 0.5f, y + 11.0f}, c);
        }
        write(hi, {x1, y, x1 + 80.0f, y + 18.0f}, kFontSmall, hex(theme::kMuted));
        write(lo, {xl, y, x0, y + 18.0f}, kFontSmall, hex(theme::kMuted));
        write(what, {xl - 8.0f - widthOf(what, kFontSmall), y, xl, y + 18.0f}, kFontSmall, hex(theme::kFaint));
        covers_.push_back({xl - 12.0f - widthOf(what, kFontSmall), y, area_.right, y + 18.0f});
        y -= 18.0f;
    };
    if (tick_) legendVolts_ = top_, legendField_ = field_.top;  // (numbers that change all the time cannot be read)
    if (showVolts_ && !sheet_.wires.empty()) scale(L"Voltage", legendVolts_, "V", false);
    if (showField_) scale(field_.next < static_cast<int>(field_.stretches.size()) ? L"Magnetic field (being worked out)" : L"Magnetic field, + towards you", legendField_, "T", true);
}

void Lab::drawTools() {
    const float y = area_.bottom - 30.0f;
    float       x = area_.left + 10.0f;
    auto        put = [&](int id, const std::wstring& label, bool on, std::function<void()> act, const wchar_t* tip, const wchar_t* keys) {
        x += chip(x, y, {wTool, id, 0}, label, on, std::move(act), tip, keys) + 4.0f;
    };
    put(0, L"Fit", false, [this] { fit(); }, L"Shows the whole circuit.", L"F  \u00B7  Shift+F with parts picked: the whole circuit");
    put(1, L"\u2212", false, [this] { zoom(0.5f * (area_.left + area_.right), 0.5f * (area_.top + area_.bottom), 1.0f / 1.25f); }, L"Smaller.", L"The wheel zooms too, at the mouse");
    put(2, L"+", false, [this] { zoom(0.5f * (area_.left + area_.right), 0.5f * (area_.top + area_.bottom), 1.25f); }, L"Larger.", L"The wheel zooms too, at the mouse");
    x += 8.0f;
    put(3, L"Voltage", showVolts_, [this] { showVolts_ = !showVolts_; }, L"Colours the wires by their voltage against ground: red above it, blue below, grey at 0 V. One that changes its sign too quickly to be seen is violet.", L"C");
    put(4, L"Current", showDots_, [this] { showDots_ = !showDots_; }, L"Dots run along the wires with the current, from plus to minus: the more current, the quicker.", L"D");
    put(5, L"Numbers", showNumbers_, [this] { showNumbers_ = !showNumbers_; }, L"Writes the voltage at the wires and the current at the parts.", L"V");
    put(6, L"Magnetic field", showField_, [this] { showField_ = !showField_; }, L"The field of the currents, by Biot and Savart's law, as if the circuit lay on the table as it is drawn, 2.54 mm from one place of the grid to the next.", L"M");
    if (area_.right - x > 360.0f)
        put(7, american_ ? L"Symbols: US" : L"Symbols: Europe", false, [this] { american_ = !american_; }, L"The symbols of resistors and logic gates: as in Europe (IEC) or as in the USA (ANSI).", L"U");
    toolsEnd_ = x;
}

void Lab::drawMistake() {
    const std::string& e = live_.error();
    if (e.empty()) return;
    const std::wstring t = fromUtf8(e);
    const float        w = std::min(560.0f, area_.right - area_.left - 40.0f), x = 0.5f * (area_.left + area_.right - w), y = area_.top + 14.0f;
    const std::vector<std::wstring> lines = a_.wrapText(t, w - 130.0f, kFontBody);
    const float        h = 34.0f + 18.0f * static_cast<float>(lines.size());
    round(boxOf(x, y, w, h), 8.0f, hex(theme::kSurface, 0.97f)), covers_.push_back(boxOf(x, y, w, h));
    edge(boxOf(x, y, w, h), 8.0f, hex(theme::kBad), 1.5f);
    write(L"The simulation cannot go on", boxOf(x + 14.0f, y + 6.0f, w - 28.0f, 20.0f), kFontKey, hex(theme::kBad));
    for (size_t i = 0; i < lines.size(); ++i) write(lines[i], boxOf(x + 14.0f, y + 26.0f + 18.0f * static_cast<float>(i), w - 28.0f, 18.0f), kFontBody, hex(theme::kText));
    if (!live_.engine() || !live_.engine()->tooLarge()) button(boxOf(x + w - 104.0f, y + 0.5f * h - 14.0f, 92.0f, 28.0f), {wMistake, 0, 0}, L"Start again", false, [this] { restart(); });
}

void Lab::drawSheet() {
    const double dt = lastDots_ > 0.0 ? std::min(now_ - lastDots_, 0.1) : 0.0;
    lastDots_       = now_;
    covers_.clear(), marks_.clear();
    clip(area_);
    drawGrid();
    const D2D1::Matrix3x2F view = D2D1::Matrix3x2F::Scale(zoom_, zoom_) * D2D1::Matrix3x2F::Translation(area_.left + panX_, area_.top + panY_);
    a_.dc_->SetTransform(view);
    if (showField_) drawField();
    drawWires();
    drawParts();
    drawTags();
    drawPicked();
    drawPulled();
    a_.dc_->SetTransform(D2D1::Matrix3x2F::Identity());
    if (edit_ && edit_->id.what == wWords) {  // the words of a label or a note are written where they stand
        const int i = sheet_.part(edit_->id.a);
        if (i < 0) edit_.reset();
        else {
            const ckt::Rect b = sheet_.box(sheet_.parts[static_cast<size_t>(i)]);
            const Point     p = toWindow(static_cast<float>(b.x0), static_cast<float>(0.5 * (b.y0 + b.y1)));
            drawEdit(boxOf(p.x, p.y - 13.0f, 240.0f, 26.0f), kFontBody);
        }
    }
    if (sheet_.parts.empty() && !carried_.on) {
        const float cx = 0.5f * (area_.left + area_.right), cy = 0.5f * (area_.top + area_.bottom);
        write(L"An empty sheet", {area_.left, cy - 40.0f, area_.right, cy - 14.0f}, kFontButton, hex(theme::kMuted));
        write(L"Drag a part onto it from the left, or press A and type its name. From a pin, drag a wire.", {area_.left, cy - 14.0f, area_.right, cy + 6.0f}, kFontSmallCenter, hex(theme::kFaint));
        button(boxOf(cx - 84.0f, cy + 18.0f, 168.0f, 30.0f), {wGallery, 30, 0}, L"Ready circuits", false, [this] { gallery_ = true; });
    }
    drawCameraTools();
    drawLegend();
    drawTools();
    drawMistake();
    for (const Hot& h : made_) covers_.push_back(h.at);  // (so far they are the sheet's own)
    a_.dc_->SetTransform(view);
    a_.live_ = true;
    if (showDots_) drawDots(paused_ || !live_.error().empty() ? 0.0 : dt), drawFlights();
    for (const Mark& m : marks_) {
        if (m.width > 0.0f) a_.line(m.from, m.at, m.c, m.width, a_.roundStroke_);
        if (m.r > 0.0f) dot(m.at, m.r, m.c);
    }
    a_.dc_->SetTransform(D2D1::Matrix3x2F::Identity());
    drawOpened();
    a_.live_ = false;
    unclip();
}

}  // namespace dpapp
