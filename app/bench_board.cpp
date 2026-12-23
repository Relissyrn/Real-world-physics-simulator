// app/bench_board.cpp - the hardware bench's shelf of parts and its board: cards and wires, dragged with the mouse.
#include "app.hpp"

namespace dpapp {

namespace {
// The shelf's tabs: what they are called, the kind of part each shows (0: the rigs to start with), its share of the
// shelf's width.
struct ShelfTab {
    const wchar_t* name;
    int            kind;
    float          width;
};
const ShelfTab kShelfTabs[] = {{L"Rigs", 0, 0.185f},         {L"Motors", hw::kMotor, 0.255f},       {L"Servos", hw::kServo, 0.245f},
                               {L"Drivers", hw::kDriver, 0.265f}, {L"Computers", hw::kComputer, 0.37f}, {L"Sensors", hw::kSensor, 0.3f},
                               {L"Power", hw::kPower, 0.25f}};
constexpr int   kShelfTabCount = static_cast<int>(sizeof(kShelfTabs) / sizeof(kShelfTabs[0]));
constexpr float kTileH = 46.0f, kRigTileH = 82.0f;
constexpr float kBoardHead = 27.0f;  // DIPs: the board's heading
constexpr float kPortR     = 5.5f;   // board units

const wchar_t* const kTools[] = {L"Tidy up", L"Show all", U_MINUS, L"+"};
constexpr int        kToolCount = 4;

bool inside(const D2D1_RECT_F& r, float x, float y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }

int family(int kind) { return kind == hw::kServo ? int{hw::kMotor} : kind; }  // motors and servos do the same work

D2D1_COLOR_F faded(uint32_t rgb, float alpha) { return hex(rgb, alpha); }

// A colour lighter (or darker) by a share, for the parts' pictures.
D2D1_COLOR_F shade(uint32_t rgb, float by, float alpha) {
    const D2D1_COLOR_F c = mix(hex(rgb), hex(by > 0.0f ? 0xFFFFFF : 0x000000), std::fabs(by));
    return D2D1::ColorF(c.r, c.g, c.b, alpha);
}
}  // namespace

// ---- Places ------------------------------------------------------------------------------------------------
D2D1_RECT_F App::shelfTabRect(int i) const {
    const float L = shelf_.left + 8.0f, W = shelf_.right - shelf_.left - 16.0f;
    float       x = L, y = shelf_.top + 34.0f;
    for (int k = 0;; ++k) {
        const float w = kShelfTabs[k].width * W;
        if (k == 4) {
            x = L;
            y += 26.0f;
        }
        if (k == i) return D2D1::RectF(x, y, x + w, y + 23.0f);
        x += w + 0.0167f * W;
    }
}

D2D1_RECT_F App::shelfRoom() const {
    const float top = shelf_.top + 92.0f;
    return D2D1::RectF(shelf_.left, top, shelf_.right - 1.0f, std::max(top, shelf_.bottom - 46.0f));
}

std::vector<int> App::shelfItems() const {
    std::vector<int> out;
    const int        kind = kShelfTabs[shelfTab_].kind;
    if (kind == 0) {
        for (int i = 0; i < hw::kStarterCount; ++i) out.push_back(i);
    } else {
        for (int i = 0; i < hw::kItemCount; ++i)
            if (hw::kCatalogue[i].kind == kind) out.push_back(i);
    }
    return out;
}

// The tile of the shelf's i-th thing (it may be scrolled out of sight).
D2D1_RECT_F App::shelfTile(int i) const {
    const D2D1_RECT_F r = shelfRoom();
    const float       h = kShelfTabs[shelfTab_].kind == 0 ? kRigTileH : kTileH;
    const float       y = r.top + static_cast<float>(i) * (h + 5.0f) - shelfScroll_;
    return D2D1::RectF(r.left + 8.0f, y, r.right - 8.0f, y + h);
}

D2D1_RECT_F App::boardRoom() const {
    const float top = board_.top + kBoardHead;
    return D2D1::RectF(board_.left, top, board_.right, std::max(board_.bottom, top));
}

D2D1_RECT_F App::toolRect(int i) const {
    static const float kWidth[kToolCount] = {54.0f, 58.0f, 24.0f, 24.0f};
    float              right = board_.right - 8.0f;
    for (int k = kToolCount - 1; k > i; --k) right -= kWidth[k] + 4.0f;
    return D2D1::RectF(right - kWidth[i], board_.top + 4.0f, right, board_.top + 24.0f);
}

D2D1_POINT_2F App::toBoard(float x, float y) const {
    const D2D1_RECT_F r = boardRoom();
    return D2D1::Point2F((x - r.left - boardX_) / boardZoom_, (y - r.top - boardY_) / boardZoom_);
}

D2D1_POINT_2F App::fromBoard(D2D1_POINT_2F q) const {
    const D2D1_RECT_F r = boardRoom();
    return D2D1::Point2F(r.left + boardX_ + q.x * boardZoom_, r.top + boardY_ + q.y * boardZoom_);
}

// Shows all the cards, no larger than life.
void App::fitBoard() {
    const D2D1_RECT_F r = boardRoom();
    const float       W = r.right - r.left, H = r.bottom - r.top;
    if (W < 40.0f || H < 40.0f) return;
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (const hw::Part& p : bench_.parts) {
        x0 = std::min(x0, p.x);
        y0 = std::min(y0, p.y);
        x1 = std::max(x1, p.x + hw::kCardW);
        y1 = std::max(y1, p.y + hw::kCardH);
    }
    boardZoom_ = std::clamp(std::min((W - 44.0f) / (x1 - x0), (H - 28.0f) / (y1 - y0)), 0.35f, 1.0f);
    boardX_    = 0.5f * (W - (x0 + x1) * boardZoom_);
    boardY_    = 0.5f * (H - (y0 + y1) * boardZoom_);
}

void App::zoomBoard(float x, float y, float factor) {
    const D2D1_POINT_2F q = toBoard(x, y);
    boardZoom_            = std::clamp(boardZoom_ * factor, 0.35f, 2.0f);
    const D2D1_POINT_2F at = fromBoard(q);  // (what is under the mouse stays there)
    boardX_ += x - at.x;
    boardY_ += y - at.y;
    boardFitted_ = false;
}

void App::boardTool(int tool) {
    const D2D1_RECT_F r = boardRoom();
    const float       x = 0.5f * (r.left + r.right), y = 0.5f * (r.top + r.bottom);
    if (tool == 0) {
        pushUndo(L"tidying the board up", false);
        hw::tidy(bench_);
        benchPlaced();
        boardFitted_ = true;
    } else if (tool == 1) {
        boardFitted_ = true;
    } else {
        zoomBoard(x, y, tool == 2 ? 1.0f / 1.2f : 1.2f);
    }
}

// Power comes in and goes out along the row; a sensor's signal goes back to the computer, whose ports are all at its right.
bool App::onRight(int port) {
    switch (port) {
    case hw::oPower:
    case hw::oControl:
    case hw::oPhaseA:
    case hw::oPhaseB:
    case hw::oShaft:
    case hw::iSignal: return true;
    default:          return false;
    }
}

static bool atRight(const hw::Part& p, bool right) { return right || p.info().kind == hw::kComputer; }

D2D1_POINT_2F App::portPlace(const hw::Part& p, int port) {
    int       ports[6];
    const int n = hw::portsOf(p, ports);
    const bool right = atRight(p, onRight(port));
    int        count = 0, at = 0;
    for (int i = 0; i < n; ++i) {
        if (atRight(p, onRight(ports[i])) != right) continue;
        if (ports[i] == port) at = count;
        ++count;
    }
    return D2D1::Point2F(right ? p.x + hw::kCardW : p.x, p.y + hw::kCardH * static_cast<float>(at + 1) / static_cast<float>(count + 1));
}

// A wire from a to b: a curve that leaves each card at a right angle.
void App::wirePath(D2D1_POINT_2F a, bool aRight, D2D1_POINT_2F b, bool bRight, std::vector<D2D1_POINT_2F>& out) {
    const float dx = b.x - a.x, dy = b.y - a.y;
    const bool  facing = aRight != bRight && (aRight ? dx : -dx) > 0.0f;
    const float reach  = facing ? std::clamp(0.5f * std::fabs(dx), 18.0f, 90.0f) : 30.0f + std::min(40.0f, 0.12f * std::hypot(dx, dy));
    const float ax = a.x + (aRight ? reach : -reach), bx = b.x + (bRight ? reach : -reach);
    constexpr int kSteps = 24;
    for (int i = 0; i <= kSteps; ++i) {
        const float t = static_cast<float>(i) / kSteps, u = 1.0f - t;
        const float p0 = u * u * u, p1 = 3.0f * u * u * t, p2 = 3.0f * u * t * t, p3 = t * t * t;
        out.push_back(D2D1::Point2F(p0 * a.x + p1 * ax + p2 * bx + p3 * b.x, p0 * a.y + p1 * a.y + p2 * b.y + p3 * b.y));
    }
}

// The way a wire of the bench takes: as it comes, or where cards would hide it through the gap between them that is
// the least way round.
void App::wireRoute(size_t wire, std::vector<D2D1_POINT_2F>& out) const {
    out.clear();
    const hw::Wire& w    = bench_.wires[wire];
    const hw::Part *from = bench_.find(w.from), *to = bench_.find(w.to);
    if (!from || !to) return;
    const D2D1_POINT_2F a = portPlace(*from, w.out), b = portPlace(*to, w.in);
    const bool          aRight = atRight(*from, onRight(w.out)), bRight = atRight(*to, onRight(w.in));
    wirePath(a, aRight, b, bRight, out);
    float x0 = 1e9f, x1 = -1e9f;  // from the first card in the way to the last
    auto  hits = [&](const std::vector<D2D1_POINT_2F>& path, bool note) {
        int n = 0;
        for (const hw::Part& p : bench_.parts) {
            if (&p == from || &p == to) continue;
            const bool in = std::any_of(path.begin(), path.end(), [&](D2D1_POINT_2F q) {
                return q.x > p.x - 3.0f && q.x < p.x + hw::kCardW + 3.0f && q.y > p.y - 2.0f && q.y < p.y + hw::kCardH + 2.0f;
            });
            if (!in) continue;
            ++n;
            if (note) {
                x0 = std::min(x0, p.x);
                x1 = std::max(x1, p.x + hw::kCardW);
            }
        }
        return n;
    };
    if (aRight == bRight || (aRight ? b.x < a.x : b.x > a.x) || hits(out, true) == 0) return;
    std::vector<D2D1_POINT_2F> path, best;
    float                      least = 1e9f;
    for (const hw::Part& p : bench_.parts) {
        if (p.x > x1 || p.x + hw::kCardW < x0) continue;
        for (int side = 0; side < 2; ++side) {  // above it, or below; side by side with the other wires there
            const float y = (side ? p.y + hw::kCardH + 7.0f : p.y - 7.0f) + 3.0f * static_cast<float>(static_cast<int>(wire % 3) - 1);
            const D2D1_POINT_2F in{aRight ? x0 - 6.0f : x1 + 6.0f, y}, away{aRight ? x1 + 6.0f : x0 - 6.0f, y};
            path.clear();
            wirePath(a, aRight, in, !aRight, path);
            for (int i = 1; i < 12; ++i) path.push_back(D2D1::Point2F(in.x + (away.x - in.x) * static_cast<float>(i) / 12.0f, y));
            wirePath(away, aRight, b, bRight, path);
            const float cost = std::fabs(y - a.y) + std::fabs(y - b.y) + 1000.0f * static_cast<float>(hits(path, false));
            if (cost < least) {
                least = cost;
                best  = path;
            }
        }
    }
    if (least < 1000.0f) out = best;
}

bool App::portAt(D2D1_POINT_2F q, float reach, int& part, int& port) const {
    float best = reach;
    bool  any  = false;
    for (const hw::Part& p : bench_.parts) {
        int       ports[6];
        const int n = hw::portsOf(p, ports);
        for (int i = 0; i < n; ++i) {
            const D2D1_POINT_2F at = portPlace(p, ports[i]);
            const float         d  = std::hypot(q.x - at.x, q.y - at.y);
            if (d >= best) continue;
            best = d;
            part = p.id;
            port = ports[i];
            any  = true;
        }
    }
    return any;
}

int App::cardAt(D2D1_POINT_2F q) const {
    for (auto p = bench_.parts.rbegin(); p != bench_.parts.rend(); ++p)  // the last is on top
        if (q.x >= p->x && q.x < p->x + hw::kCardW && q.y >= p->y && q.y < p->y + hw::kCardH) return p->id;
    return -1;
}

int App::wireAt(D2D1_POINT_2F q, float reach) const {
    std::vector<D2D1_POINT_2F> path;
    int                        best = -1;
    float                      near2 = reach * reach;
    for (size_t i = 0; i < bench_.wires.size(); ++i) {
        wireRoute(i, path);
        for (size_t k = 1; k < path.size(); ++k) {
            const D2D1_POINT_2F a = path[k - 1], b = path[k];
            const float ux = b.x - a.x, uy = b.y - a.y, len2 = std::max(ux * ux + uy * uy, 1e-6f);
            const float t  = std::clamp(((q.x - a.x) * ux + (q.y - a.y) * uy) / len2, 0.0f, 1.0f);
            const float ox = q.x - a.x - t * ux, oy = q.y - a.y - t * uy, d2 = ox * ox + oy * oy;
            if (d2 < near2) {
                near2 = d2;
                best  = static_cast<int>(i);
            }
        }
    }
    return best;
}

void App::freePlace(float& x, float& y, int except) const {
    x = hw::snapped(x);
    y = hw::snapped(y);
    if (!hw::overlaps(bench_, x, y, except)) return;
    float bx = x, by = y, best = 1e9f;
    for (int i = -40; i <= 40; ++i)
        for (int j = -40; j <= 40; ++j) {
            const float cx = x + hw::kGrid * static_cast<float>(i), cy = y + hw::kGrid * static_cast<float>(j);
            const float d  = std::hypot(cx - x, cy - y);
            if (d < best && !hw::overlaps(bench_, cx, cy, except)) {
                best = d;
                bx   = cx;
                by   = cy;
            }
        }
    x = bx;
    y = by;
}

// ---- The mouse ------------------------------------------------------------------------------------------------------
App::Spot App::benchSpot(float x, float y) const {
    if (!focus_) {
        if (x < shelf_.right) {
            for (int i = 0; i < kShelfTabCount; ++i)
                if (inside(shelfTabRect(i), x, y)) return {Spot::kTab, i, -1};
            if (inside(shelfRoom(), x, y)) {
                const std::vector<int> items = shelfItems();
                for (size_t i = 0; i < items.size(); ++i)
                    if (inside(shelfTile(static_cast<int>(i)), x, y)) return {Spot::kTile, items[i], -1};
            }
            return {Spot::kShelf, -1, -1};
        }
        if (x < board_.right && std::fabs(y - board_.top) <= 3.5f) return {Spot::kSplit, -1, -1};
        if (inside(board_, x, y)) {
            for (int i = 0; i < kToolCount; ++i)
                if (inside(toolRect(i), x, y)) return {Spot::kTool, i, -1};
            if (y < board_.top + kBoardHead) return {Spot::kBoard, -1, -1};
            const D2D1_POINT_2F q = toBoard(x, y);
            int                 part = -1, port = -1;
            if (portAt(q, std::max(kPortR + 3.0f, 8.0f / boardZoom_), part, port)) return {Spot::kPort, part, port};
            if (const int card = cardAt(q); card >= 0) return {Spot::kCard, card, -1};
            if (const int wire = wireAt(q, 6.0f / boardZoom_); wire >= 0) return {Spot::kWire, wire, -1};
            return {Spot::kBoard, -1, -1};
        }
    }
    if (!inCanvas(x, y) || hitGizmo(x, y) >= 0) return {};
    if (inside(scopeRect(), x, y)) {
        for (int i = 0; i < 4; ++i)
            if (inside(scopeTabRect(i), x, y)) return {Spot::kScopeTab, i, -1};
        return {Spot::kScope, -1, -1};
    }
    if (GetKeyState(VK_MENU) < 0) return {};  // (with Alt the view moves, whatever is there)
    D2D1_POINT_2F target[3];
    float         ring = 0.0f;
    // The ring, also where the ball is in it: the arm is there to be moved. (With Ctrl it is the ball, to pull at.)
    if (GetKeyState(VK_CONTROL) >= 0 && targetPlace(target, ring) && std::hypot(x - target[2].x, y - target[2].y) <= ring + 7.0f)
        return {Spot::kTarget, 0, -1};
    if (const int ball = hitBall(x, y)) return {Spot::kBall, ball, -1};
    if (const int part = hitBody(x, y); part >= 0) return {Spot::kBody, part, -1};
    return {};
}

int App::carriedItem() const {
    if (grab_.spot.what == Spot::kTile) return kShelfTabs[shelfTab_].kind ? grab_.spot.id : -1;
    if (grab_.spot.what == Spot::kBody) {
        const hw::Part* p = bench_.find(grab_.spot.id);
        return p ? p->item : -1;
    }
    return -1;
}

// A press on the bench. False: it is the view's (orbiting), the gizmo's, or the scope's (rewinding), as for the pendulum.
bool App::benchDown(float x, float y, bool doubleClick) {
    const Spot spot = benchSpot(x, y);
    Grab       g;
    g.spot = spot;
    g.x    = x;
    g.y    = y;
    switch (spot.what) {
    case Spot::kNothing: return false;
    case Spot::kScope:   return !overChart(x, y);
    case Spot::kScopeTab: scopeShows_ = spot.id; return true;
    case Spot::kTab:
        shelfTab_    = spot.id;
        shelfScroll_ = 0.0f;
        return true;
    case Spot::kTool:  boardTool(spot.id); return true;
    case Spot::kShelf: return true;
    case Spot::kSplit:
        if (doubleClick) {
            boardShare_ = 0.42f;
            return true;
        }
        break;
    case Spot::kBoard:
        if (doubleClick) {
            boardFitted_ = true;
            return true;
        }
        g.dx = boardX_;
        g.dy = boardY_;
        break;
    case Spot::kCard: {
        const D2D1_POINT_2F q = toBoard(x, y);
        const hw::Part*     p = bench_.find(spot.id);
        pickPart(spot.id);
        g.dx = q.x - p->x;
        g.dy = q.y - p->y;
        break;
    }
    case Spot::kPort: {  // a wire out of it; an input that has one gives its end away
        pickPart(spot.id);
        if (hw::isOutput(spot.port)) break;
        for (const hw::Wire& w : bench_.wires)
            if (w.to == spot.id && w.in == spot.port) {
                g.wire    = w;  // (the last one plugged in)
                g.hasWire = true;
            }
        break;
    }
    case Spot::kWire:
        pickPart(0);
        pickedWire_ = bench_.wires[static_cast<size_t>(spot.id)];
        wirePicked_ = true;
        return true;
    case Spot::kBall: {
        if (paused_ || sim_.diverged()) return false;  // it is put somewhere, or thrown, as the pendulum is
        double wx = 0.0, wy = 0.0;
        if (!planePoint(x, y, spot.id == 1 ? rig_.y1 : rig_.y2, wx, wy)) return false;
        pullTo(spot.id, static_cast<float>(wx), static_cast<float>(wy));
        break;
    }
    case Spot::kTarget:
    case Spot::kTile:
    case Spot::kBody: break;
    }
    grab_ = g;
    SetCapture(hwnd_);
    return true;
}

void App::benchMove(float x, float y) {
    if (!grab_.moved && std::hypot(x - grab_.x, y - grab_.y) > 4.0f) grab_.moved = true;
    if (!grab_.moved) return;
    switch (grab_.spot.what) {
    case Spot::kSplit: boardShare_ = std::clamp((clientH_ - y) / std::max(clientH_, 1.0f), 0.15f, 0.8f); break;
    case Spot::kBoard:
        boardX_      = grab_.dx + x - grab_.x;
        boardY_      = grab_.dy + y - grab_.y;
        boardFitted_ = false;
        break;
    case Spot::kCard:
        if (hw::Part* p = bench_.find(grab_.spot.id)) {
            if (!grab_.pushed) {
                pushUndo(L"moving a card", false);
                boardFitted_ = false;  // (the board keeps still under it)
            }
            grab_.pushed          = true;
            const D2D1_POINT_2F q = toBoard(x, y);
            p->x                  = hw::snapped(q.x - grab_.dx);
            p->y                  = hw::snapped(q.y - grab_.dy);
        }
        break;
    case Spot::kBall: {
        double wx = 0.0, wy = 0.0;
        if (planePoint(x, y, grab_.spot.id == 1 ? rig_.y1 : rig_.y2, wx, wy)) pullTo(grab_.spot.id, static_cast<float>(wx), static_cast<float>(wy));
        break;
    }
    case Spot::kTarget:
        if (!grab_.pushed) pushUndo(L"moving the target", false);
        grab_.pushed = true;
        targetTo(x, y);
        break;
    default: break;  // a part or a wire carried: it is drawn at the mouse (drawCarried, drawBoard)
    }
}

void App::benchUp(float x, float y) {
    const Grab g = grab_;
    const int  item = carriedItem();
    grab_ = Grab{};
    switch (g.spot.what) {
    case Spot::kTile:
        if (item < 0) {  // a rig: a click, or let go anywhere but on the shelf
            if (!g.moved || x >= shelf_.right) loadStarter(g.spot.id);
        } else if (!g.moved) {
            addItem(item);
        } else {
            dropItem(item, x, y);
        }
        break;
    case Spot::kBody:
        if (!g.moved) {
            pickPart(g.spot.id);
        } else if (overShelf(x)) {  // back on the shelf
            pickPart(g.spot.id);
            removePicked();
        } else if (const int joint = jointAt(x, y); inCanvas(x, y) && bench_.jointOf(g.spot.id) >= 0 && bench_.jointOf(g.spot.id) != joint) {
            putOnJoint(item, g.spot.id, joint);
        }
        break;
    case Spot::kCard:
        if (hw::Part* p = bench_.find(g.spot.id); p && g.pushed && p->id != 0 && overShelf(x)) {
            bench_ = *undo_.back().bench;  // (one step back brings it to where it was)
            undo_.pop_back();
            removePicked();
        } else if (p && g.pushed) {
            freePlace(p->x, p->y, p->id);
            benchPlaced();
        }
        break;
    case Spot::kPort:
        if (g.moved) dropWire(g, x, y);
        break;
    case Spot::kBoard:
        if (!g.moved && g.spot.id < 0) pickPart(0);
        break;
    case Spot::kBall: pullTo(0, 0.0f, 0.0f); break;
    default: break;
    }
}

// Lets go of what the mouse holds as if it had never been picked up.
void App::benchCancel() {
    const Grab g = grab_;
    grab_        = Grab{};
    if (g.spot.what == Spot::kBall) pullTo(0, 0.0f, 0.0f);
    if (g.pushed && !undo_.empty() && undo_.back().bench) {
        bench_ = *undo_.back().bench;
        undo_.pop_back();
        if (g.spot.what == Spot::kCard) benchPlaced();
        else benchChanged();
    }
}

// A part from the shelf let go at (x, y).
void App::dropItem(int item, float x, float y) {
    const hw::Item& it    = hw::kCatalogue[item];
    const bool      goes  = it.kind == hw::kMotor || it.kind == hw::kServo || it.kind == hw::kSensor;
    if (inCanvas(x, y)) {
        if (goes) putOnJoint(item, -1, jointAt(x, y));
        else addItem(item);
        return;
    }
    if (focus_ || !inside(boardRoom(), x, y)) return;  // (back on the shelf, or beside it all)
    const D2D1_POINT_2F q    = toBoard(x, y);
    const int           card = cardAt(q);
    const hw::Part*     onto = card >= 0 ? bench_.find(card) : nullptr;
    if (onto && onto->id != 0 && family(onto->info().kind) == family(it.kind)) {
        pickPart(card);
        addItem(item);  // it takes its place
        return;
    }
    if (onto && onto->id == 0 && goes) {  // onto the pendulum's card: its upper half is the shoulder
        putOnJoint(item, -1, q.y < onto->y + 0.5f * hw::kCardH ? 0 : 1);
        return;
    }
    if (it.kind == hw::kComputer && bench_.computer()) {
        pickPart(bench_.computer()->id);
        addItem(item);
        return;
    }
    pushUndo(L"adding the " + widen(it.name), false);
    float px = q.x - 0.5f * hw::kCardW, py = q.y - 0.5f * hw::kCardH;
    freePlace(px, py, -1);
    const int id = hw::addPart(bench_, item, true, px, py);
    hw::wireUp(bench_, id);
    boardFitted_ = false;
    pickPart(id);
    benchChanged();
}

// Where the wire held would be plugged in at board point q: the port there, or the one of the card there that fits.
int App::matingPort(const Grab& g, D2D1_POINT_2F q, int& part) const {
    const int from = g.hasWire ? g.wire.from : g.spot.id, out = g.hasWire ? g.wire.out : g.spot.port;
    int       port = -1;
    if (portAt(q, 16.0f / boardZoom_, part, port) && !(part == from && port == out)) return port;
    part = cardAt(q);
    const hw::Part* p = part >= 0 ? bench_.find(part) : nullptr;
    if (!p || part == from) return -1;
    int       ports[6], fits = -1;
    const int n = hw::portsOf(*p, ports);
    for (int i = 0; i < n; ++i) {
        if (hw::isOutput(ports[i]) == hw::isOutput(out) || hw::refuses(bench_, from, out, part, ports[i])) continue;
        if (fits < 0 || (ports[i] == hw::iElbow && q.y > p->y + 0.5f * hw::kCardH)) fits = ports[i];
        else if (bench_.into(part, fits) && !bench_.into(part, ports[i])) fits = ports[i];  // (rather one that is free)
        else if (hw::isOutput(fits) && bench_.outOf(part, fits) && !bench_.outOf(part, ports[i])) fits = ports[i];
    }
    if (fits >= 0) return fits;
    for (int i = 0; i < n; ++i)  // none fits: one to say why not
        if (hw::isOutput(ports[i]) != hw::isOutput(out)) return ports[i];
    return -1;
}

void App::dropWire(const Grab& g, float x, float y) {
    const int from = g.hasWire ? g.wire.from : g.spot.id, out = g.hasWire ? g.wire.out : g.spot.port;
    int       part = -1, port = -1;
    if (inCanvas(x, y) && out == hw::oShaft) {  // a shaft, put on a joint in the view
        part = 0;
        port = jointAt(x, y) ? hw::iElbow : hw::iShoulder;
    } else if (!focus_ && inside(boardRoom(), x, y)) {
        port = matingPort(g, toBoard(x, y), part);
    }
    if (port < 0) {
        if (g.hasWire) {  // let go beside everything: unplugged
            pushUndo(L"unplugging a wire", false);
            hw::unplug(bench_, g.wire);
            benchChanged();
        }
        return;
    }
    if (g.hasWire && part == g.wire.to && port == g.wire.in) return;  // back where it was
    if (const char* why = hw::refuses(bench_, from, out, part, port)) {
        showNotice(widen(why), true);
        return;
    }
    pushUndo(g.hasWire ? L"moving a wire" : L"plugging a wire in", false);
    if (g.hasWire) hw::unplug(bench_, g.wire);
    const hw::Part* p = bench_.find(from);
    if (part == 0 && out == hw::oShaft && p) hw::mount(bench_, from, port == hw::iElbow ? 1 : 0);
    else hw::connect(bench_, from, out, part, port);
    benchChanged();
}

void App::benchWheel(float x, float y, double notches) {
    if (grab_.spot.what != Spot::kNothing && grab_.spot.what != Spot::kTile) return;
    if (inside(shelf_, x, y)) {
        const int   n    = static_cast<int>(shelfItems().size());
        const float most = std::max(0.0f, shelfTile(n - 1).bottom + shelfScroll_ - shelfRoom().bottom);
        shelfScroll_     = std::clamp(shelfScroll_ - static_cast<float>(notches) * 72.0f, 0.0f, most);
    } else if (inside(boardRoom(), x, y)) {
        zoomBoard(x, y, std::pow(1.15f, static_cast<float>(notches)));
    }
    updateHover();
}

// ---- Drawing --------------------------------------------------------------------------------------------------------------
std::wstring App::fitted(const std::wstring& s, float width, FontId f) {
    if (textWidth(s, f) <= width) return s;
    size_t lo = 0, hi = s.size();  // the most characters that fit with an ellipsis
    while (lo < hi) {
        const size_t mid = (lo + hi + 1) / 2;
        if (textWidth(s.substr(0, mid) + U_ELLIPSIS, f) <= width) lo = mid;
        else hi = mid - 1;
    }
    while (lo > 0 && s[lo - 1] == L' ') --lo;
    return s.substr(0, lo) + U_ELLIPSIS;
}

uint32_t App::portColor(int port) {
    switch (port) {
    case hw::oPower:
    case hw::iPower:   return theme::light ? 0xCF222E : 0xF47067;  // red
    case hw::oControl:
    case hw::iControl: return theme::light ? 0x0969DA : 0x58A6FF;  // blue
    case hw::oPhaseA:
    case hw::oPhaseB:
    case hw::iPhase:   return theme::light ? 0xBC6C00 : 0xE3A03B;  // amber
    case hw::oSignal:
    case hw::iSignal:  return theme::light ? 0x1A7F37 : 0x56D364;  // green
    default:           return theme::light ? 0x57606A : 0xADB6C0;  // a shaft: steel
    }
}

// How bad the review finds a part: the worst of what it says about it, and which that is.
int App::partLevel(int id, int& finding) const {
    int worst = hw::kFine;
    finding   = -1;
    for (size_t i = 0; i < findings_.size(); ++i)
        if (findings_[i].part == id && findings_[i].level > worst) {
            worst   = findings_[i].level;
            finding = static_cast<int>(i);
        }
    return worst;
}

// A small picture of a part in r (square).
void App::drawPartIcon(int item, const D2D1_RECT_F& r, float alpha) {
    const hw::Item& it = hw::kCatalogue[item];
    const float     s = (r.right - r.left) / 32.0f, x = r.left, y = r.top;  // drawn on 32 by 32
    auto            box = [&](float x0, float y0, float x1, float y1) { return D2D1::RectF(x + x0 * s, y + y0 * s, x + x1 * s, y + y1 * s); };
    auto            at  = [&](float px, float py) { return D2D1::Point2F(x + px * s, y + py * s); };
    const D2D1_COLOR_F body = shade(it.color, theme::light ? -0.08f : 0.12f, alpha), light = shade(it.color, 0.45f, alpha),
                       dark = shade(it.color, -0.45f, alpha);
    const D2D1_COLOR_F metal = faded(0xB8C0C8, alpha), black = faded(0x20252B, alpha), white = faded(0xF0F3F6, alpha), gold = faded(0xD9B44A, alpha);
    const D2D1_COLOR_F edge = faded(theme::kInk, 0.28f * alpha);
    switch (it.kind) {
    case hw::kPendulum:
        line(at(6, 5), at(26, 5), metal, 2.5f * s);
        line(at(16, 5), at(9, 16), faded(theme::kArm1, alpha), 2.5f * s, roundStroke_);
        line(at(9, 16), at(20, 26), faded(theme::kArm2, alpha), 2.5f * s, roundStroke_);
        disc(at(9, 16), 3.2f * s, faded(theme::kArm1, alpha));
        disc(at(20, 26), 3.6f * s, faded(theme::kArm2, alpha));
        break;
    case hw::kMotor:
        if (it.type == hw::tStepper) {  // from the front: a square plate, a round boss, the shaft
            fillRound(box(4, 4, 28, 28), 3.0f * s, body);
            strokeRound(box(4, 4, 28, 28), 3.0f * s, edge, 1.0f);
            for (int k = 0; k < 4; ++k) disc(at(k & 1 ? 24.5f : 7.5f, k & 2 ? 24.5f : 7.5f), 1.4f * s, metal);
            disc(at(16, 16), 7.5f * s, light);
            disc(at(16, 16), 2.8f * s, metal);
        } else if (it.type == hw::tBrushless) {  // flat, seen half from the side
            fillRound(box(9, 4, 23, 28), 4.0f * s, body);
            fillRect(box(12, 4, 14, 28), dark);
            fillRect(box(18, 4, 20, 28), dark);
            fillRound(box(23, 13.5f, 30, 18.5f), 1.0f * s, metal);
            strokeRound(box(9, 4, 23, 28), 4.0f * s, edge, 1.0f);
        } else {  // from the side: the can, the gearbox, the shaft
            fillRound(box(2, 8, 16, 24), 2.5f * s, body);
            fillRect(box(15, 7, 24, 25), metal);
            line(at(18, 7), at(18, 25), faded(0x6C757E, alpha), 1.0f * s);
            line(at(21, 7), at(21, 25), faded(0x6C757E, alpha), 1.0f * s);
            fillRound(box(24, 14, 30.5f, 18), 1.0f * s, faded(0xD8DEE4, alpha));
            strokeRound(box(2, 8, 16, 24), 2.5f * s, edge, 1.0f);
        }
        break;
    case hw::kServo:
        if (it.type == hw::tActuator) {  // a flat robot joint from the front
            disc(at(16, 16), 13.0f * s, body);
            circle(at(16, 16), 13.0f * s, edge, 1.0f);
            disc(at(16, 16), 7.5f * s, metal);
            for (float a = 0.0f; a < 6.0f; a += 1.0472f) disc(at(16.0f + 5.2f * std::cos(a), 16.0f + 5.2f * std::sin(a)), 1.1f * s, black);
            disc(at(16, 16), 2.0f * s, black);
        } else {  // its box with the flanges, and the horn on top
            fillRect(box(2, 13, 30, 16.5f), dark);
            fillRound(box(5.5f, 9, 26.5f, 29), 2.0f * s, body);
            strokeRound(box(5.5f, 9, 26.5f, 29), 2.0f * s, edge, 1.0f);
            fillRound(box(6, 3, 22, 6.5f), 1.7f * s, white);
            disc(at(11, 4.7f), 2.6f * s, metal);
            fillRect(box(9.5f, 6, 12.5f, 9), metal);
            if (it.type == hw::tBus) fillRect(box(9, 20, 23, 22), light);
        }
        break;
    case hw::kDriver:
        fillRound(box(3, 5, 29, 27), 2.0f * s, body);
        strokeRound(box(3, 5, 29, 27), 2.0f * s, edge, 1.0f);
        fillRect(box(10, 10, 22, 20), black);
        for (int k = 0; k < 5; ++k) {
            fillRect(box(5.5f + 4.6f * static_cast<float>(k), 22.5f, 8.0f + 4.6f * static_cast<float>(k), 25), gold);
            line(at(11.5f + 2.25f * static_cast<float>(k), 11), at(11.5f + 2.25f * static_cast<float>(k), 19), faded(0x7D8790, alpha), 1.0f * s);
        }
        break;
    case hw::kComputer:
        fillRound(box(2, 6, 30, 26), 2.0f * s, body);
        strokeRound(box(2, 6, 30, 26), 2.0f * s, edge, 1.0f);
        fillRect(box(0.5f, 9, 7, 14.5f), metal);  // the USB socket
        fillRect(box(12, 11, 21, 20), black);
        if (it.type == hw::tLinux) {
            fillRect(box(22.5f, 9, 31, 13.5f), metal);
            fillRect(box(22.5f, 15, 31, 19.5f), metal);
        }
        for (int k = 0; k < 8; ++k) {
            disc(at(9.0f + 2.5f * static_cast<float>(k), 8.2f), 0.75f * s, gold);
            disc(at(9.0f + 2.5f * static_cast<float>(k), 23.8f), 0.75f * s, gold);
        }
        break;
    case hw::kSensor:
        if (it.type == hw::tImu || it.type == hw::tMagnetic) {
            fillRound(box(5, 5, 27, 27), 2.0f * s, body);
            strokeRound(box(5, 5, 27, 27), 2.0f * s, edge, 1.0f);
            fillRect(box(11, 11, 21, 21), black);
            disc(at(13, 13), 1.0f * s, white);
            for (int k = 0; k < 4; ++k) disc(at(8.5f + 5.0f * static_cast<float>(k), 24.5f), 0.9f * s, gold);
        } else {  // a round housing with a scale
            disc(at(16, 16), 12.5f * s, body);
            circle(at(16, 16), 12.5f * s, edge, 1.0f);
            for (int k = 0; k < 12; ++k) {
                const float a = 0.5236f * static_cast<float>(k), c = std::cos(a), d = std::sin(a);
                line(at(16.0f + 8.5f * c, 16.0f + 8.5f * d), at(16.0f + 11.0f * c, 16.0f + 11.0f * d), light, 1.0f * s);
            }
            disc(at(16, 16), 5.0f * s, metal);
            line(at(16, 16), at(20, 12), black, 1.4f * s, roundStroke_);
        }
        break;
    case hw::kPower:
        if (it.type == hw::tLipo || it.type == hw::tNimh) {
            fillRound(box(4, 9, 28, 25), 3.0f * s, body);
            strokeRound(box(4, 9, 28, 25), 3.0f * s, edge, 1.0f);
            fillRect(box(8, 9, 12, 25), light);
            line(at(24, 9), at(26, 3.5f), faded(0xE5534B, alpha), 1.8f * s, roundStroke_);
            line(at(21, 9), at(21, 3.5f), black, 1.8f * s, roundStroke_);
        } else {  // a supply in its box, with a bolt of lightning
            fillRound(box(3, 6, 29, 26), 2.5f * s, body);
            strokeRound(box(3, 6, 29, 26), 2.5f * s, edge, 1.0f);
            const D2D1_POINT_2F bolt[6] = {at(17.5f, 8), at(11, 17.2f), at(15.4f, 17.2f), at(14.2f, 24), at(21, 14.4f), at(16.4f, 14.4f)};
            polygon(bolt, 6, gold, faded(0xD9B44A, 0.0f));
        }
        break;
    default: break;
    }
}

void App::drawShelf() {
    beginLayer(phaseLayer_, shelf_);
    fillRect(shelf_, hex(theme::kPanel));
    line(D2D1::Point2F(shelf_.right - 0.5f, 0.0f), D2D1::Point2F(shelf_.right - 0.5f, shelf_.bottom), hex(theme::kLine));
    const float L = shelf_.left + 10.0f, R = shelf_.right - 10.0f;
    text(L"PARTS", D2D1::RectF(L, 11.0f, R, 29.0f), kFontSection, hex(theme::kCaption));
    for (int i = 0; i < kShelfTabCount; ++i) {
        const D2D1_RECT_F r  = shelfTabRect(i);
        const bool        on = i == shelfTab_, hot = hoverSpot_ == Spot{Spot::kTab, i, -1};
        if (on) fillRound(r, 6.0f, hex(theme::kAccent, theme::light ? 0.16f : 0.22f));
        else if (hot) fillRound(r, 6.0f, hex(theme::kInk, 0.07f));
        text(kShelfTabs[i].name, r, kFontSmallCenter, hex(on ? theme::kText : hot ? theme::kText : theme::kMuted));
    }
    const D2D1_RECT_F      room  = shelfRoom();
    const std::vector<int> items = shelfItems();
    const bool             rigs  = kShelfTabs[shelfTab_].kind == 0;
    line(D2D1::Point2F(shelf_.left, room.top - 3.5f), D2D1::Point2F(shelf_.right, room.top - 3.5f), hex(theme::kLine));
    const float most = std::max(0.0f, shelfTile(static_cast<int>(items.size()) - 1).bottom + shelfScroll_ - room.bottom);
    shelfScroll_     = std::min(shelfScroll_, most);
    clip(room);
    for (size_t i = 0; i < items.size(); ++i) {
        const D2D1_RECT_F r = shelfTile(static_cast<int>(i));
        if (r.bottom < room.top || r.top > room.bottom) continue;
        const bool hot  = hoverSpot_ == Spot{Spot::kTile, items[i], -1};
        const bool held = grab_.spot.what == Spot::kTile && grab_.spot.id == items[i];
        fillRound(r, 7.0f, hex(held ? theme::kBtnDown : hot ? theme::kBtnHot : theme::kCard));
        strokeRound(r, 7.0f, hex(hot || held ? theme::kBtnEdgeHot : theme::kLine));
        if (rigs) {
            const hw::Starter& s = hw::kStarters[items[i]];
            text(wfmt(L"%d", items[i] + 1), D2D1::RectF(r.left, r.top + 6.0f, r.right - 9.0f, r.top + 22.0f), kFontSmallRight, hex(theme::kFaint));
            text(widen(s.name), D2D1::RectF(r.left + 10.0f, r.top + 5.0f, r.right - 20.0f, r.top + 23.0f), kFontKey, hex(theme::kText));
            float y = r.top + 24.0f;
            for (const std::wstring& l : wrapText(widen(s.blurb), r.right - r.left - 18.0f, kFontSmall)) {
                if (y + 14.0f > r.bottom - 2.0f) break;
                text(l, D2D1::RectF(r.left + 10.0f, y, r.right - 6.0f, y + 15.0f), kFontSmall, hex(theme::kMuted));
                y += 14.5f;
            }
            continue;
        }
        const hw::Item& it   = hw::kCatalogue[items[i]];
        const bool      used = std::any_of(bench_.parts.begin(), bench_.parts.end(), [&](const hw::Part& p) { return p.item == items[i]; });
        drawPartIcon(items[i], D2D1::RectF(r.left + 7.0f, r.top + 8.0f, r.left + 37.0f, r.top + 38.0f), 1.0f);
        const float tx = r.left + 45.0f, tw = r.right - 7.0f - tx - (used ? 10.0f : 0.0f);
        text(fitted(widen(it.name), tw, kFontKey), D2D1::RectF(tx, r.top + 5.0f, r.right, r.top + 23.0f), kFontKey, hex(theme::kText));
        text(fitted(widen(it.brief), r.right - 7.0f - tx, kFontSmall), D2D1::RectF(tx, r.top + 23.0f, r.right, r.top + 39.0f), kFontSmall,
             hex(theme::kMuted));
        if (used) disc(D2D1::Point2F(r.right - 11.0f, r.top + 14.0f), 3.0f, hex(theme::kAccent));  // it is on the bench
    }
    unclip();
    if (most > 0.0f) {
        const float H = room.bottom - room.top, h = std::max(24.0f, H * H / (H + most)), top = room.top + (H - h) * shelfScroll_ / most;
        fillRound(D2D1::RectF(shelf_.right - 6.0f, top, shelf_.right - 3.0f, top + h), 1.5f, hex(theme::kInk, 0.22f));
    }
    const float hy = shelf_.bottom - 42.0f;
    line(D2D1::Point2F(shelf_.left, hy - 3.5f), D2D1::Point2F(shelf_.right, hy - 3.5f), hex(theme::kLine));
    text(rigs ? L"Click one, or press 1 " U_ENDASH L" 6." : L"Drag one onto a joint", D2D1::RectF(L, hy + 3.0f, R, hy + 18.0f), kFontSmall,
         hex(theme::kMuted));
    text(rigs ? L"Ctrl+Z brings yours back." : L"or the bench; or click it.", D2D1::RectF(L, hy + 18.0f, R, hy + 33.0f), kFontSmall,
         hex(theme::kMuted));
    endLayer(phaseLayer_);
}

// Reads all the parts afresh, eight times a second: quicker and it could not be read. (Paused, every time: a step or a
// rewind shows at once.)
void App::readBench() {
    const double wall = nowSeconds();
    if (cardText_.size() == bench_.parts.size() && readingsOf_ == picked_ && !paused_ && wall >= readAt_ && wall - readAt_ < 0.125) return;
    readAt_ = wall;
    recent_ = benchMeans(0.25);
    cardText_.clear();
    for (const hw::Part& p : bench_.parts) cardText_.emplace_back(p.id, cardLine(p));
    readingsOf_ = picked_;
    readings_.clear();
    if (const hw::Part* p = pickedPart()) readings_ = partReadings(*p);
}

// What a card says about its part at the moment.
std::wstring App::cardLine(const hw::Part& p) const {
    const hw::Item& it = p.info();
    auto            amps = [](double a) { return wfmt(std::fabs(a) < 9.95 ? L"%.2f A" : L"%.1f A", a); };
    switch (it.kind) {
    case hw::kPendulum:
        return wfmt(L"%.0f" U_DEG L"  and  %.0f" U_DEG, writtenAngle(sim_.state().th1), writtenAngle(sim_.state().th2));
    case hw::kMotor:
    case hw::kServo:
        for (int j = 0; j < 2; ++j) {
            if (benchRig_.axis[j].part != p.id) continue;
            if (hwState_.a[j].burnt) return L"burnt out";
            if (hwState_.a[j].winding > benchRig_.axis[j].hottest) return wfmt(L"too hot: %.0f" U_DEG L"C", hwState_.a[j].winding);
            const double torque = std::fabs(j ? recent_.u2 : recent_.u1);
            return wfmt(torque < 0.995 ? L"%.2f N" U_DOT L"m" : L"%.1f N" U_DOT L"m", torque) + L"   " +
                   amps(std::fabs(j ? recent_.amps2 : recent_.amps1)) + wfmt(L"   %.0f" U_DEG L"C", hwState_.a[j].winding);
        }
        return L"on no joint";
    case hw::kDriver: {
        std::wstring out;
        for (int j = 0; j < 2; ++j) {
            if (benchRig_.axis[j].driver != p.id) continue;
            if (hwState_.a[j].tripped) return L"too hot: switched off";
            if (!out.empty()) out += L"   ";
            out += amps(std::fabs(j ? recent_.amps2 : recent_.amps1));
        }
        return out.empty() ? std::wstring(L"drives no motor") : out + wfmt(L"  of  %.3g A", p.v[hw::dAmps]);
    }
    case hw::kComputer:
        if (sim_.time() < hwState_.bootUntil) return L"starting up" U_ELLIPSIS;
        return wfmt(L"%.0f rounds a second", 1.0 / std::max(benchRig_.loop, 1e-6)) + (benchRig_.computerSupply < 0 ? L", on USB" : L"");
    case hw::kSensor:
        for (int j = 0; j < 2; ++j)
            if (bench_.jointOf(p.id) == j)
                return benchRig_.axis[j].sensorPart == p.id ? wfmt(L"reads %.1f" U_DEG, writtenAngle(sensorReads(j))) : std::wstring(L"not read");
        return L"on no joint";
    case hw::kPower:
        for (int i = 0; i < benchRig_.supplies; ++i)
            if (benchRig_.supply[i].part == p.id) {
                std::wstring t = wfmt(L"%.1f V   ", hwState_.on || hwState_.volts[i] > 0.0 ? hwState_.volts[i] : benchRig_.supply[i].volts) +
                                 amps(hwState_.amps[i]);
                if (benchRig_.supply[i].charge > 0.0) t += wfmt(L"   %.0f%%", 100.0 * (1.0 - hwState_.used[i] / benchRig_.supply[i].charge));
                return t;
            }
        return L"powers nothing";
    default: return L"";
    }
}

// A part's card, in board units.
void App::drawCard(const hw::Part& p) {
    const hw::Item&   it = p.info();
    const D2D1_RECT_F r  = D2D1::RectF(p.x, p.y, p.x + hw::kCardW, p.y + hw::kCardH);
    const bool on   = p.id == picked_ && !wirePicked_ && (p.id != 0 || grab_.spot.what == Spot::kNothing);
    const bool hot  = hoverSpot_.what == Spot::kCard && hoverSpot_.id == p.id;
    const bool held = grab_.spot.what == Spot::kCard && grab_.spot.id == p.id && grab_.moved;
    // A part of the same sort is being carried: this one can give its place.
    const int  item  = grab_.moved && grab_.spot.what == Spot::kTile && p.id != 0 ? carriedItem() : -1;
    const bool gives = item >= 0 && family(hw::kCatalogue[item].kind) == family(it.kind);
    const bool under = gives && cardAt(toBoard(mouseX_, mouseY_)) == p.id;
    fillRound(D2D1::RectF(r.left + 1.5f, r.top + 3.0f, r.right + 1.5f, r.bottom + 3.0f), 9.0f,
              hex(0x000000, held ? 0.4f : 0.6f * theme::kShadowAlpha));
    fillRound(r, 9.0f, hex(hot || held ? theme::kBtnHot : theme::kCard));
    const uint32_t edge = under ? theme::kGood : on ? theme::kAccent : hot || gives ? theme::kBtnEdgeHot : theme::kLine;
    strokeRound(r, 9.0f, hex(edge), under || on ? 2.0f : 1.0f);
    const int      joint   = bench_.jointOf(p.id);
    int            finding = -1;
    const int      level   = partLevel(p.id, finding);
    const uint32_t dot     = level >= hw::kProblem ? theme::kBad : level == hw::kWarning ? theme::kWarn : theme::kGood;  // how it is
    std::wstring   name    = p.id == 0 ? setupName() : widen(it.name);
    if (boardZoom_ < 0.62f) {  // too small to read it all: its name, larger
        const float by = 0.8f / boardZoom_, w = (hw::kCardW - 26.0f) / by;
        D2D1_MATRIX_3X2_F board;
        dc_->GetTransform(&board);
        const D2D1::Matrix3x2F larger = D2D1::Matrix3x2F::Scale(by, by) * D2D1::Matrix3x2F::Translation(r.left + 15.0f, r.top);
        dc_->SetTransform(larger * *D2D1::Matrix3x2F::ReinterpretBaseType(&board));
        std::vector<std::wstring> lines = wrapText(name, w, kFontKey);
        const size_t              n     = std::min(lines.size(), static_cast<size_t>(std::max(1.0f, hw::kCardH / by / 16.0f)));
        float                     y     = 0.5f * (hw::kCardH / by - 16.0f * static_cast<float>(n));
        for (size_t i = 0; i < n; ++i, y += 16.0f)
            text(fitted(lines[i], w, kFontKey), D2D1::RectF(0.0f, y, w + 20.0f, y + 16.0f), kFontKey, hex(theme::kText));
        dc_->SetTransform(board);
        if (joint >= 0)
            fillRound(D2D1::RectF(r.left + 4.0f, r.top + 10.0f, r.left + 9.0f, r.bottom - 10.0f), 2.5f, hex(joint ? theme::kArm2 : theme::kArm1));
        if (p.id != 0 || level >= hw::kWarning) disc(D2D1::Point2F(r.right - 13.0f, r.bottom - 13.0f), 5.0f, hex(dot));
        drawPorts(p);
        return;
    }
    drawPartIcon(p.item, D2D1::RectF(r.left + 11.0f, r.top + 10.0f, r.left + 41.0f, r.top + 40.0f), 1.0f);
    const float tx = r.left + 48.0f, tw = r.right - 6.0f - tx;
    if (p.id != 0 && textWidth(name, kFontKey) > tw) {  // the model says enough without its maker
        const size_t space = name.find(L' '), digit = name.find_first_of(L"0123456789", space);
        if (space != std::wstring::npos && digit != std::wstring::npos && digit > space + 1) name.erase(0, space + 1);
    }
    text(fitted(name, tw, kFontKey), D2D1::RectF(tx, r.top + 8.0f, r.right, r.top + 26.0f), kFontKey, hex(theme::kText));
    const std::wstring role = p.id == 0 ? wfmt(L"%.3g + %.3g m", params_.arm[0].length, params_.arm[1].length)
                              : joint >= 0 ? std::wstring(joint ? L"on the elbow" : L"on the shoulder") : widen(it.brief);
    text(fitted(role, r.right - 12.0f - tx, kFontSmall), D2D1::RectF(tx, r.top + 25.0f, r.right, r.top + 41.0f), kFontSmall,
         hex(joint == 0 ? theme::kArm1 : joint == 1 ? theme::kArm2 : theme::kMuted));
    // How it is: a dot, green while it does its work, or as bad as the review finds it.
    disc(D2D1::Point2F(r.right - 14.0f, r.bottom - 13.0f), 3.6f, hex(dot, p.id == 0 && level < hw::kWarning ? 0.0f : 1.0f));
    for (const std::pair<int, std::wstring>& t : cardText_)
        if (t.first == p.id) {
            const bool bad = t.second.find(L"burnt") == 0 || t.second.find(L"too hot") == 0 || t.second.find(L"without") == 0;
            liveText(t.second, D2D1::RectF(r.left + 13.0f, r.top + 44.0f, r.right - 20.0f, r.top + 61.0f), kFontSmall,
                     hex(bad ? theme::kBad : theme::kText, 0.9f));
        }
    drawPorts(p);
}

// A card's ports. While a wire is held, those it fits light up.
void App::drawPorts(const hw::Part& p) {
    const bool wiring = grab_.spot.what == Spot::kPort && grab_.moved;
    const int  from = grab_.hasWire ? grab_.wire.from : grab_.spot.id, out = grab_.hasWire ? grab_.wire.out : grab_.spot.port;
    int        ports[6];
    const int  n = hw::portsOf(p, ports);
    for (int i = 0; i < n; ++i) {
        const int           port  = ports[i];
        const D2D1_POINT_2F at    = portPlace(p, port);
        const uint32_t      color = portColor(port);
        const bool over  = hoverSpot_ == Spot{Spot::kPort, p.id, port};
        const bool wired = std::any_of(bench_.wires.begin(), bench_.wires.end(), [&](const hw::Wire& w) {
            return (w.from == p.id && w.out == port) || (w.to == p.id && w.in == port);
        });
        const bool fits  = wiring && hw::isOutput(port) != hw::isOutput(out) && p.id != from && !hw::refuses(bench_, from, out, p.id, port);
        if (fits) disc(at, kPortR + 5.0f, hex(color, 0.28f));
        disc(at, over || fits ? kPortR + 1.0f : kPortR, hex(theme::kCard));
        if (wired) disc(at, over || fits ? kPortR : kPortR - 1.5f, hex(color, wiring && !fits ? 0.35f : 1.0f));
        circle(at, over || fits ? kPortR + 1.0f : kPortR, hex(color, wiring && !fits ? 0.35f : 1.0f), over ? 2.2f : 1.6f);
    }
}

void App::drawBoard() {
    beginLayer(energyLayer_, board_);
    const D2D1_RECT_F room = boardRoom();
    fillRect(board_, hex(theme::light ? 0xE9EDF1 : 0x0A0E13));
    // The cards and the wires, on a grid of dots.
    clip(room);
    const float grid = hw::kGrid * 4.0f * boardZoom_;
    for (float x = room.left + std::fmod(boardX_, grid) - (boardX_ < 0.0f ? 0.0f : grid); x < room.right; x += grid)
        for (float y = room.top + std::fmod(boardY_, grid) - (boardY_ < 0.0f ? 0.0f : grid); y < room.bottom; y += grid)
            if (x > room.left && y > room.top) fillRect(D2D1::RectF(x - 0.8f, y - 0.8f, x + 0.8f, y + 0.8f), hex(theme::kInk, 0.13f));
    dc_->SetTransform(D2D1::Matrix3x2F::Scale(boardZoom_, boardZoom_) * D2D1::Matrix3x2F::Translation(room.left + boardX_, room.top + boardY_));
    std::vector<D2D1_POINT_2F> path;
    for (int pass = 0; pass < 2; ++pass)  // those of the part picked over the others
        for (size_t i = 0; i < bench_.wires.size(); ++i) {
            const hw::Wire& w = bench_.wires[i];
            if (grab_.hasWire && grab_.moved && w == grab_.wire) continue;
            const bool chosen = wirePicked_ && w == pickedWire_, hot = hoverSpot_ == Spot{Spot::kWire, static_cast<int>(i), -1};
            const bool mine   = chosen || hot || (picked_ > 0 && !wirePicked_ && (w.from == picked_ || w.to == picked_));
            if (mine != (pass == 1)) continue;
            wireRoute(i, path);
            if (path.empty()) continue;
            const uint32_t color = portColor(w.out);
            if (chosen) polyline(path, hex(theme::kAccent, 0.45f), 8.0f, plotStroke_);
            polyline(path, hex(color, mine || picked_ <= 0 || wirePicked_ ? 1.0f : 0.5f), w.out == hw::oShaft ? 4.0f : hot || chosen ? 3.2f : 2.2f,
                     plotStroke_);
        }
    for (const hw::Part& p : bench_.parts)
        if (!(grab_.spot.what == Spot::kCard && grab_.spot.id == p.id)) drawCard(p);
    if (grab_.spot.what == Spot::kCard)  // the one held on top
        if (const hw::Part* p = bench_.find(grab_.spot.id)) drawCard(*p);
    if (grab_.spot.what == Spot::kPort && grab_.moved) {  // the wire held
        const int       fromId = grab_.hasWire ? grab_.wire.from : grab_.spot.id, out = grab_.hasWire ? grab_.wire.out : grab_.spot.port;
        const hw::Part* from   = bench_.find(fromId);
        D2D1_POINT_2F   to     = toBoard(mouseX_, mouseY_);
        if (from) {
            int             part = -1;
            const int       port = matingPort(grab_, to, part);
            const hw::Part* p    = part >= 0 ? bench_.find(part) : nullptr;
            const bool      fits = p && port >= 0 && !hw::refuses(bench_, fromId, out, part, port);
            const bool      side = atRight(*from, onRight(out));
            if (fits) to = portPlace(*p, port);
            path.clear();
            wirePath(portPlace(*from, out), side, to, fits ? atRight(*p, onRight(port)) : !side, path);
            live_ = true;
            polyline(path, hex(portColor(out), fits ? 1.0f : 0.75f), 3.0f, plotStroke_);
            disc(to, fits ? 6.5f : 5.0f, hex(portColor(out)));
            live_ = false;
        }
    }
    dc_->SetTransform(D2D1::Matrix3x2F::Identity());
    unclip();
    // The heading: what the wires' colours mean, and the tools.
    const D2D1_RECT_F head = D2D1::RectF(board_.left, board_.top, board_.right, room.top);
    fillRect(head, hex(theme::kPanel));
    const bool split = hoverSpot_.what == Spot::kSplit || grab_.spot.what == Spot::kSplit;
    line(D2D1::Point2F(board_.left, board_.top + 0.5f), D2D1::Point2F(board_.right, board_.top + 0.5f), hex(split ? theme::kAccent : theme::kLine),
         split ? 3.0f : 1.0f);
    line(D2D1::Point2F(board_.left, room.top - 0.5f), D2D1::Point2F(board_.right, room.top - 0.5f), hex(theme::kLine));
    for (int k = -1; k <= 1; ++k)
        disc(D2D1::Point2F(0.5f * (board_.left + board_.right) + 6.0f * static_cast<float>(k), board_.top + 4.0f), 1.2f, hex(theme::kFaint));
    text(L"BENCH", D2D1::RectF(board_.left + 12.0f, board_.top + 5.0f, board_.right, board_.top + 23.0f), kFontSection, hex(theme::kCaption));
    static const struct { int port; const wchar_t* name; } kKeys[5] = {
        {hw::oPower, L"power"}, {hw::oControl, L"control"}, {hw::oPhaseA, L"motor leads"}, {hw::oSignal, L"sensor"}, {hw::oShaft, L"shaft"}};
    float x = board_.left + 66.0f;
    for (const auto& k : kKeys) {
        const float w = textWidth(k.name, kFontSmall);
        if (x + w + 20.0f > toolRect(0).left - 12.0f) break;
        line(D2D1::Point2F(x, board_.top + 14.0f), D2D1::Point2F(x + 12.0f, board_.top + 14.0f), hex(portColor(k.port)), 3.0f);
        text(k.name, D2D1::RectF(x + 17.0f, board_.top + 5.0f, x + 22.0f + w, board_.top + 23.0f), kFontSmall, hex(theme::kMuted));
        x += w + 34.0f;
    }
    for (int i = 0; i < kToolCount; ++i) {
        const D2D1_RECT_F r   = toolRect(i);
        const bool        hot = hoverSpot_ == Spot{Spot::kTool, i, -1};
        if (hot) fillRound(r, 4.0f, hex(theme::kInk, 0.07f));
        text(kTools[i], r, kFontSmallCenter, hex(hot ? theme::kText : theme::kMuted));
    }
    endLayer(energyLayer_);
}

// The part the mouse carries, and what happens if it is let go here. Over everything else.
void App::drawCarried() {
    const bool      away = grab_.spot.what == Spot::kCard && grab_.pushed && grab_.spot.id != 0 && overShelf(mouseX_);
    const hw::Part* back = away ? bench_.find(grab_.spot.id) : nullptr;
    if (!carrying() && !back) return;
    const int item = back ? back->item : carriedItem();
    const float x = mouseX_, y = mouseY_;
    std::wstring what, say;
    bool         good = true;
    if (back || (grab_.spot.what == Spot::kBody && overShelf(x))) {
        what = widen(hw::kCatalogue[item].name);
        say  = L"Let go: take it off the bench";
    } else if (item < 0) {
        what = widen(hw::kStarters[grab_.spot.id].name);
        say  = x >= shelf_.right ? L"Let go: put this rig on the bench" : L"Drag it onto the bench";
    } else {
        const hw::Item& it    = hw::kCatalogue[item];
        const bool      goes  = it.kind == hw::kMotor || it.kind == hw::kServo || it.kind == hw::kSensor, own = grab_.spot.what == Spot::kBody;
        what = widen(it.name);
        if (inCanvas(x, y)) {
            if (goes) {
                const int       joint = jointAt(x, y);
                const hw::Part* there = bench_.onJoint(joint, it.kind == hw::kSensor);
                const wchar_t*  where = joint ? L"the elbow" : L"the shoulder";
                if (there && there->id == (own ? grab_.spot.id : -1)) say = std::wstring(L"It is on ") + where + L" now";
                else if (there && own) say = std::wstring(L"Let go: change places with the ") + widen(there->info().name);
                else say = std::wstring(L"Let go: onto ") + where + (there ? L", instead of the " + widen(there->info().name) : L"");
            } else {
                say = L"Let go: add it to the bench";
            }
        } else if (own) {
            say  = L"Drag it onto the other joint";
            good = false;
        } else if (!focus_ && inside(boardRoom(), x, y)) {
            const D2D1_POINT_2F q    = toBoard(x, y);
            const int           card = cardAt(q);
            const hw::Part*     onto = card >= 0 ? bench_.find(card) : nullptr;
            if (onto && onto->id != 0 && family(onto->info().kind) == family(it.kind)) say = L"Let go: in place of the " + widen(onto->info().name);
            else if (onto && onto->id == 0 && goes)
                say = q.y < onto->y + 0.5f * hw::kCardH ? L"Let go: onto the shoulder" : L"Let go: onto the elbow";
            else if (it.kind == hw::kComputer && bench_.computer()) say = L"Let go: in place of the " + widen(bench_.computer()->info().name);
            else say = L"Let go: add it here";
        } else {
            say  = L"Drag it onto a joint or the bench";
            good = false;
        }
    }
    const float w = std::max(textWidth(what, kFontKey) + 56.0f, textWidth(say, kFontSmall) + (item >= 0 ? 56.0f : 24.0f));
    const float left = std::clamp(x + 12.0f, 4.0f, std::max(4.0f, clientW_ - w - 4.0f)),
                top = std::clamp(y + 10.0f, 4.0f, std::max(4.0f, clientH_ - 50.0f));
    const D2D1_RECT_F r = D2D1::RectF(left, top, left + w, top + 46.0f);
    fillRound(D2D1::RectF(r.left + 2.0f, r.top + 4.0f, r.right + 2.0f, r.bottom + 4.0f), 8.0f, hex(0x000000, theme::kShadowAlpha));
    fillRound(r, 8.0f, hex(theme::kSurface, 0.97f));
    strokeRound(r, 8.0f, hex(good ? theme::kAccent : theme::kLine), 1.5f);
    if (item >= 0) drawPartIcon(item, D2D1::RectF(r.left + 9.0f, r.top + 8.0f, r.left + 39.0f, r.top + 38.0f), 1.0f);
    const float tx = r.left + (item >= 0 ? 47.0f : 12.0f);
    text(what, D2D1::RectF(tx, r.top + 5.0f, r.right, r.top + 23.0f), kFontKey, hex(theme::kText));
    text(say, D2D1::RectF(tx, r.top + 23.0f, r.right, r.top + 39.0f), kFontSmall, hex(good ? theme::kAccent : theme::kMuted));
}

}  // namespace dpapp
