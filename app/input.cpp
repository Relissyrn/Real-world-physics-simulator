// app/input.cpp - mouse and keyboard input, typing values.
#include "lab.hpp"

namespace dpapp {

// ---- Input -------------------------------------------------------------------------------------------------
// The ball under the mouse (1 or 2; 0: none), with a generous margin around small balls.
int App::hitBall(float x, float y) const {
    if (!viewReady_) return 0;
    const float          s = dpi_ / 96.0f;
    const Rig&           g = rig_;
    const dp::Kinematics k = dp::kinematics(sim_.model(), sim_.state());
    const v3d::V3 centre[2] = {{static_cast<float>(k.joint.x), g.y1, g.H + static_cast<float>(k.joint.y)},
                               {static_cast<float>(k.tip.x), g.y2, g.H + static_cast<float>(k.tip.y)}};
    const float   radius[2] = {g.r1, g.r2};
    float         d[2] = {1e9f, 1e9f}, r[2] = {0.0f, 0.0f};
    for (int i = 0; i < 2; ++i) {
        float sx, sy;
        if (!camera_.project(centre[i], sx, sy)) continue;
        d[i] = std::hypot(x - (canvas_.left + sx / s), y - (canvas_.top + sy / s));
        const float dips = radius[i] / (s * camera_.pixelSize(std::max(camera_.depthOf(centre[i]), 1e-3f)));
        r[i] = std::max(std::max(dips, 7.0f) + 8.0f, 18.0f);
    }
    if (d[1] <= r[1] && (d[1] <= d[0] || d[0] > r[0])) return 2;
    if (d[0] <= r[0]) return 1;
    return 0;
}

int App::hitSlider(D2D1_POINT_2F q, bool trackOnly) const {
    for (int i = 0; i < kParamCount; ++i) {
        const D2D1_RECT_F& r = trackOnly ? sliderHit_[i] : sliderRow_[i];
        if (q.x >= r.left && q.x <= r.right && q.y >= r.top && q.y < r.bottom) return i;
    }
    return -1;
}

int App::hitValue(D2D1_POINT_2F q) const {
    for (int i = 0; i < kParamCount; ++i) {
        const D2D1_RECT_F& r = sliderValue_[i];
        if (q.x >= r.left && q.x <= r.right && q.y >= r.top - 2.0f && q.y < r.bottom + 2.0f) return i;  // the whole row's height
    }
    return -1;
}

int App::hitButton(D2D1_POINT_2F q) const {
    for (int i = 0; i < kButtonCount; ++i) {
        const D2D1_RECT_F& r = buttonRect_[i];
        if (q.x >= r.left && q.x <= r.right && q.y >= r.top && q.y <= r.bottom) return i;
    }
    return -1;
}

void App::updateHover() {
    hoverBall_   = 0;
    hoverSlider_ = -1;
    hoverButton_ = -1;
    hoverGizmo_  = -1;
    hoverDrop_   = -1;
    hoverChart_  = false;
    hoverPhaseMode_ = -1;
    hoverSpot_      = Spot{};
    if (!mouseInside_ || showHelp_ || activeSlider_ >= 0 || dragBall_ || scrubbing_ || nav_ != Nav::None || grab_.spot.what != Spot::kNothing) return;
    if (overPanel(mouseX_)) {
        const D2D1_POINT_2F q = toPanel(mouseX_, mouseY_);
        hoverSlider_ = hitSlider(q, false);
        hoverButton_ = hitButton(q);
        if (hoverButton_ >= kBtnDropBall0 && hoverButton_ < kBtnDropBall0 + kDropBalls) hoverDrop_ = hoverButton_ - kBtnDropBall0;
    } else if (inCanvas(mouseX_, mouseY_)) {
        if (mapOpen_) return;
        hoverGizmo_ = hitGizmo(mouseX_, mouseY_);
        if (benchOpen_) {
            if (hoverGizmo_ < 0) hoverSpot_ = benchSpot(mouseX_, mouseY_);
            if (hoverSpot_.what == Spot::kBall) hoverBall_ = hoverSpot_.id;
            hoverChart_ = hoverSpot_.what == Spot::kScope && overChart(mouseX_, mouseY_);
        } else if (hoverGizmo_ < 0 && GetKeyState(VK_MENU) >= 0) {
            if (dropOpen_) hoverDrop_ = hitDrop(mouseX_, mouseY_);
            else hoverBall_ = hitBall(mouseX_, mouseY_);
        }
    } else if (benchOpen_) {
        hoverSpot_ = benchSpot(mouseX_, mouseY_);
    } else if (dropOpen_) {
        hoverChart_ = overChart(mouseX_, mouseY_);
        hoverDrop_  = hoverChart_ ? dropLaneAt(mouseY_) : hitDropCurve(mouseX_, mouseY_);
    } else {
        hoverChart_     = overChart(mouseX_, mouseY_);
        hoverPhaseMode_ = -1;
        for (int i = 0; i < 2; ++i) {
            const D2D1_RECT_F& m = phaseMode_[i];
            if (!focus_ && mouseX_ >= m.left && mouseX_ <= m.right && mouseY_ >= m.top && mouseY_ <= m.bottom) hoverPhaseMode_ = i;
        }
    }
    // A tooltip shows when the mouse rests on a slider or a button (drawTooltip); a timer wakes the
    // program to show it when nothing else is moving.
    const int  spot  = static_cast<int>(hoverSpot_.what);
    const bool tells = spot != Spot::kNothing && spot != Spot::kBoard && spot != Spot::kShelf;
    const int  item  = hoverSlider_ >= 0   ? hoverSlider_
                       : hoverButton_ >= 0 ? kTipButton + hoverButton_
                       : tells             ? kTipSpot + spot * 1000000 + hoverSpot_.id * 10 + hoverSpot_.port + 1
                                           : -1;
    if (item != tipItem_) {
        tipItem_  = item;
        tipSince_ = nowSeconds();
        if (item >= 0 && hwnd_) SetTimer(hwnd_, 2, 650, nullptr);
    }
}

void App::onMouseDown(float x, float y, bool doubleClick) {
    mouseX_ = x;
    mouseY_ = y;
    if (showHelp_) {
        showHelp_ = false;
        return;
    }
    if (labOpen_) return lab_->mouseDown(x, y, 1, doubleClick);
    if (mapOpen_ && inCanvas(x, y)) {  // a point of the map starts the pendulum there; elsewhere, the map closes
        double th1, th2;
        if (mapAngles(x, y, th1, th2)) mapStart(th1, th2);
        else mapOpen_ = false;
        return;
    }
    if (nav_ != Nav::None) return;  // already navigating with another button
    tipItem_ = -1;
    if (typing_ >= 0) {  // a click in the box keeps typing; anywhere else sets what was typed (if it is a value)
        if (overPanel(x) && hitValue(toPanel(x, y)) == typing_) {
            typedAll_   = false;
            caret_      = typed_.size();
            caretSince_ = nowSeconds();
            return;
        }
        if (!endTyping(true)) endTyping(false);
    }
    if (overPanel(x)) {
        const D2D1_POINT_2F q = toPanel(x, y);
        const int value = hitValue(q);
        if (value >= 0) {  // type a value
            beginTyping(value);
            return;
        }
        const int row = hitSlider(q, false);
        if (row >= 0 && doubleClick) {  // double-click: back to the preset's value
            undoGroup_ = -1;
            setParamValue(row, presetValue(row));
            return;
        }
        const int slider = hitSlider(q, true);
        if (slider >= 0) {
            undoGroup_    = -1;  // (a new drag: a step of its own)
            activeSlider_ = slider;
            SetCapture(hwnd_);
            setSliderFromX(slider, q.x);
            return;
        }
        const int button = hitButton(q);
        if (button >= 0) {
            pressedButton_ = button;
            SetCapture(hwnd_);
        }
        return;
    }
    if (benchOpen_ && benchDown(x, y, doubleClick)) return;
    if (hoverPhaseMode_ >= 0) {  // the configuration chart: the path, or the Poincare section
        poincare_ = hoverPhaseMode_ == 1;
        return;
    }
    if (overChart(x, y)) {  // rewind along the energy chart
        beginScrub(x);
        SetCursor(LoadCursorW(nullptr, cursorShape()));
        return;
    }
    if (dropOpen_ && !inCanvas(x, y)) {
        if (const int curve = hitDropCurve(x, y); curve >= 0) dropPick(curve);
        return;
    }
    if (!inCanvas(x, y)) return;
    const int item = hitGizmo(x, y);
    if (item >= 0) {  // the gizmo: a click acts on release, a drag orbits (or zooms, or pans)
        gizmoPress_ = item;
        gizmoMoved_ = false;
        pressX_     = x;
        pressY_     = y;
        beginNav(item == 7 ? Nav::Zoom : item == 8 ? Nav::Pan : Nav::Orbit, 1, x, y);
        return;
    }
    if (dropOpen_ && GetKeyState(VK_MENU) >= 0) {  // a ball: up close
        if (const int ball = hitDrop(x, y); ball >= 0) {
            dropPick(ball);
            return;
        }
    }
    const int ball = dropOpen_ || GetKeyState(VK_MENU) < 0 ? 0 : hitBall(x, y);  // with Alt the view moves, even over a ball
    if (ball) {
        beginDrag(ball);
        SetCapture(hwnd_);
        dragTo(x, y);
        return;
    }
    const bool shift = GetKeyState(VK_SHIFT) < 0, ctrl = GetKeyState(VK_CONTROL) < 0;
    beginNav(shift ? Nav::Pan : ctrl ? Nav::Zoom : Nav::Orbit, 1, x, y);
}

void App::onMouseMove(float x, float y) {
    mouseX_      = x;
    mouseY_      = y;
    mouseInside_ = true;
    if (!trackingMouse_) {
        TRACKMOUSEEVENT tme{};
        tme.cbSize     = sizeof(tme);
        tme.dwFlags    = TME_LEAVE;
        tme.hwndTrack  = hwnd_;
        trackingMouse_ = TrackMouseEvent(&tme) != FALSE;
    }
    if (labOpen_) {
        if (!showHelp_) lab_->mouseMove(x, y);
        return;
    }
    if (grab_.spot.what != Spot::kNothing) {  // something of the hardware bench's
        benchMove(x, y);
        SetCursor(LoadCursorW(nullptr, cursorShape()));  // the window has the capture: no WM_SETCURSOR
    } else if (activeSlider_ >= 0) {
        setSliderFromX(activeSlider_, toPanel(x, y).x);
    } else if (dragBall_) {
        dragTo(x, y);
    } else if (scrubbing_) {
        scrubTo(x);
        SetCursor(LoadCursorW(nullptr, cursorShape()));  // the window has the capture: no WM_SETCURSOR
    } else if (nav_ != Nav::None) {
        const bool click = gizmoPress_ >= 0 && gizmoPress_ != 7 && gizmoPress_ != 8;  // a press that may be a click
        if (click && !gizmoMoved_) {
            if (std::hypot(x - pressX_, y - pressY_) < 3.0f) return;
            gizmoMoved_ = true;
        }
        const float dx = x - navX_, dy = y - navY_;
        navX_ = x;
        navY_ = y;
        if (nav_ == Nav::Orbit) orbit(dx, dy);
        else if (nav_ == Nav::Pan) pan(dx, dy);
        else zoomBy(std::exp(0.006f * dy), false);  // up zooms in, down zooms out
        SetCursor(LoadCursorW(nullptr, cursorShape()));  // the window has the capture: no WM_SETCURSOR
    }
    updateHover();
}

void App::onMouseUp(float x, float y) {
    mouseX_ = x;
    mouseY_ = y;
    if (labOpen_) return lab_->mouseUp(x, y, 1);
    activeSlider_ = -1;
    if (pressedButton_ >= 0) {
        const int button = pressedButton_;
        pressedButton_ = -1;
        if (hitButton(toPanel(x, y)) == button) activate(button);
    }
    if (grab_.spot.what != Spot::kNothing) benchUp(x, y);
    if (dragBall_) endDrag();
    endScrub();
    if (nav_ != Nav::None && navButton_ == 1) endNav(true);
    if (GetCapture() == hwnd_ && nav_ == Nav::None) ReleaseCapture();
}

// The middle button orbits (Shift: pans, Ctrl: zooms) and the right button pans, as in Blender.
void App::onNavButton(int button, bool down, float x, float y) {
    mouseX_ = x;
    mouseY_ = y;
    if (labOpen_) {
        if (!down) lab_->mouseUp(x, y, button);
        else if (!showHelp_) lab_->mouseDown(x, y, button, false);
        return;
    }
    if (benchOpen_ && !showHelp_) {  // over the bench's board either button moves the board
        if (!down && grab_.spot.what == Spot::kBoard && grab_.spot.id == button) {
            benchUp(x, y);
            if (GetCapture() == hwnd_) ReleaseCapture();
            return;
        }
        if (down && !focus_ && grab_.spot.what == Spot::kNothing && nav_ == Nav::None && x >= board_.left && x < board_.right && y >= board_.top &&
            y < board_.bottom) {
            grab_      = Grab{};
            grab_.spot = {Spot::kBoard, button, -1};
            grab_.x    = x;
            grab_.y    = y;
            grab_.dx   = boardX_;
            grab_.dy   = boardY_;
            SetCapture(hwnd_);
            return;
        }
        if (grab_.spot.what != Spot::kNothing) return;
    }
    if (!down) {
        if (nav_ != Nav::None && navButton_ == button) {
            endNav(false);
            if (GetCapture() == hwnd_ && !dragBall_ && !scrubbing_ && activeSlider_ < 0 && pressedButton_ < 0) ReleaseCapture();
        }
        return;
    }
    if (showHelp_ || nav_ != Nav::None || dragBall_ || scrubbing_ || activeSlider_ >= 0 || pressedButton_ >= 0 ||
        !inCanvas(x, y))
        return;
    const bool shift = GetKeyState(VK_SHIFT) < 0, ctrl = GetKeyState(VK_CONTROL) < 0;
    beginNav(button == 3 || shift ? Nav::Pan : ctrl ? Nav::Zoom : Nav::Orbit, button, x, y);
}

void App::beginNav(Nav mode, int button, float x, float y) {
    nav_       = mode;
    navButton_ = button;
    navX_      = x;
    navY_      = y;
    hoverBall_ = 0;
    SetCapture(hwnd_);
    SetCursor(LoadCursorW(nullptr, cursorShape()));
}

// Ends a mouse navigation. A press on the gizmo that did not move is a click, which acts now:
// a ball looks along its axis (along the opposite one if that is the view already).
void App::endNav(bool apply) {
    const int  item  = gizmoPress_;
    const bool click = apply && item >= 0 && !gizmoMoved_;
    nav_        = Nav::None;
    navButton_  = 0;
    gizmoPress_ = -1;
    gizmoMoved_ = false;
    if (!click) return;
    if (item <= 5) snapView(axisView_ == item + 1 ? (item ^ 1) + 1 : item + 1);
    else if (item == 9) cameraView();
    else if (item == 10) setOrtho(!ortho_);
    else if (item == 11) setFocus(!focus_);
}

void App::onCaptureLost() {
    if (labOpen_) lab_->mouseLost();
    activeSlider_  = -1;
    pressedButton_ = -1;
    if (grab_.spot.what != Spot::kNothing) benchCancel();
    if (dragBall_) endDrag();
    endScrub();
    if (nav_ != Nav::None) endNav(false);
}

void App::onWheel(float x, float y, double notches, WPARAM keys) {
    if (labOpen_) {
        if (!showHelp_) lab_->mouseWheel(x, y, notches, keys);
        return;
    }
    if (showHelp_ || (mapOpen_ && inCanvas(x, y))) return;
    if (inCanvas(x, y)) {  // zoom, as in Blender (Ctrl: pan sideways, Shift: pan up and down)
        const float step = static_cast<float>(notches) * 40.0f;
        if (keys & MK_CONTROL) pan(step, 0.0f);
        else if (keys & MK_SHIFT) pan(0.0f, step);
        else zoomBy(std::pow(1.2f, static_cast<float>(-notches)), true);
        return;
    }
    if (!overPanel(x)) {
        if (benchOpen_) benchWheel(x, y, notches);
        return;
    }
    if (panelMaxScroll() > 0.0f && hitSlider(toPanel(x, y), true) < 0) {  // the panel is taller than the window: scroll it
        panelScroll_ = std::clamp(panelScroll_ - static_cast<float>(notches) * 60.0f, 0.0f, panelMaxScroll());
        updateHover();
        return;
    }
    const int id = hitSlider(toPanel(x, y), false);
    if (id < 0) return;
    if (typing_ >= 0 && !endTyping(true)) endTyping(false);
    const bool   fine = (keys & (MK_SHIFT | MK_CONTROL)) != 0;
    const double was  = paramValue(id), u = valueToSlider(specOf(id), was) + notches * (fine ? 0.002 : 0.01);
    double       v    = sliderToValue(specOf(id), u);
    if (id >= kBench0 && benchField(id)) {  // (rounded, and at least one step of what it is rounded to)
        const hw::Field& f = *benchField(id);
        v                  = fieldRound(f, v);
        if (v == was)
            for (double by = 0.5; v == was && by < 1e4; by *= 2.0)
                v = fieldRound(f, was + std::copysign(by * std::max(1e-3 * std::fabs(was), 1e-6), notches));
    }
    setParamValue(id, v);
}

void App::setSliderFromX(int id, float panelX) {
    const double u = (panelX - sliderX0_[id]) / (sliderX1_[id] - sliderX0_[id]), v = sliderToValue(specOf(id), u);
    setParamValue(id, id >= kBench0 && benchField(id) ? fieldRound(*benchField(id), v) : v);
}

// The slider `step` after slider id (before it, if negative) among those the panel shows, going round.
int App::nextSlider(int id, int step) const {
    if (benchOpen_) {  // (as they stand on the panel, from top to bottom)
        std::vector<int> shown;
        for (int i = 0; i < kParamCount; ++i)
            if (sliderRow_[i].bottom > sliderRow_[i].top) shown.push_back(i);
        std::sort(shown.begin(), shown.end(), [this](int a, int b) { return sliderRow_[a].top < sliderRow_[b].top; });
        const int count = static_cast<int>(shown.size());
        for (int i = 0; i < count; ++i)
            if (shown[i] == id) return shown[(i + step + count) % count];
        return id;
    }
    const int first = dropOpen_ ? kRunParams : 0, n = (dropOpen_ ? kFixedParams : kRunParams) - first;
    return first + (id - first + step + n) % n;
}

// ---- Typing a value ----------------------------------------------------------------------------------
// A click on a slider's value turns it into a box with the value selected. Enter sets what was typed,
// Esc leaves it as it was, Tab and the up and down keys go on to the next or the previous slider. A value
// beyond the slider's range is kept within it, with a note saying so.
void App::beginTyping(int id) {
    if (id < kRunParams) folded_[2] = false;
    if (id >= kBench0 && !benchField(id)) return;
    typing_     = id;
    typed_      = id >= kBench0 ? fieldTyped(*benchField(id), paramValue(id), typedUnit_, typedUnitText_)
                                : typedStart(id, paramValue(id), typedUnit_, typedUnitText_);
    caret_      = typed_.size();
    typedAll_   = true;
    typedBad_   = false;
    caretSince_ = nowSeconds();
    if (hwnd_) SetTimer(hwnd_, 3, 530, nullptr);  // the caret blinks while nothing else moves
}

bool App::endTyping(bool apply) {
    if (typing_ < 0) return true;
    const int id = typing_;
    if (apply && (id < kBench0 || benchField(id))) {
        double v = 0.0;
        if (!(id >= kBench0 ? parseField(*benchField(id), typed_, typedUnit_, v) : parseTyped(id, typed_, typedUnit_, v))) {
            typedBad_   = true;
            caretSince_ = nowSeconds();
            return false;
        }
        const SliderSpec spec = specOf(id);
        if (v < spec.lo - 1e-9 * std::fabs(spec.hi) || v > spec.hi + 1e-9 * std::fabs(spec.hi)) {
            note_       = std::wstring(spec.label) + L" was kept within its range: " + textOf(id, spec.lo) + L" to " + textOf(id, spec.hi);
            noteSlider_ = id;
            noteUntil_  = nowSeconds() + 4.0;
            if (hwnd_) SetTimer(hwnd_, 2, 4100, nullptr);  // to take the note away
        }
        undoGroup_ = -1;
        setParamValue(id, v);
    }
    typing_   = -1;
    typedBad_ = false;
    if (hwnd_) KillTimer(hwnd_, 3);
    return true;
}

// Enter, Esc, Tab and Backspace act as characters, so they keep their place among the characters
// typed before them (a key's character comes after the key, behind keys pressed meanwhile).
void App::typingChar(wchar_t c) {
    if (typing_ < 0) return;
    caretSince_ = nowSeconds();
    if (c == L'\r' || c == 27) {
        endTyping(c == L'\r');
        return;
    }
    if (c == L'\t') {  // set it, and type the next (or with Shift the previous) slider's value
        const int next = nextSlider(typing_, GetKeyState(VK_SHIFT) < 0 ? -1 : 1);
        if (endTyping(true)) beginTyping(next);
        return;
    }
    if (c == L'\b') {
        if (typedAll_) {
            typed_.clear();
            caret_ = 0;
        } else if (caret_ > 0) {
            typed_.erase(--caret_, 1);
        }
        typedAll_ = false;
        typedBad_ = false;
        return;
    }
    if (c < 32 || c == 127) return;
    std::wstring t = typedAll_ ? std::wstring() : typed_;
    size_t       at = typedAll_ ? 0 : caret_;
    t.insert(at, 1, c);
    const D2D1_RECT_F& b    = sliderValue_[typing_];
    const float        room = b.right - b.left - 14.0f - textWidth(typedUnitText_, kFontSmall);
    if (t.size() > 24 || textWidth(t, kFontKey) > room) return;  // it would not fit in the box
    typed_      = t;
    caret_      = at + 1;
    typedAll_   = false;
    typedBad_   = false;
    caretSince_ = nowSeconds();
}

void App::typingKey(WPARAM key) {
    const bool ctrl = GetKeyState(VK_CONTROL) < 0;
    caretSince_ = nowSeconds();
    auto clearAll = [&] {
        if (!typedAll_) return false;
        typed_.clear();
        caret_    = 0;
        typedAll_ = false;
        return true;
    };
    switch (key) {
    case VK_UP:
    case VK_DOWN: {  // set it, and type the previous (or the next) slider's value
        const int next = nextSlider(typing_, key == VK_UP ? -1 : 1);
        if (endTyping(true)) beginTyping(next);
        break;
    }
    case VK_DELETE:
        if (!clearAll() && caret_ < typed_.size()) typed_.erase(caret_, 1);
        typedBad_ = false;
        break;
    case VK_LEFT:
        if (typedAll_) caret_ = 0;
        else if (caret_ > 0) --caret_;
        typedAll_ = false;
        break;
    case VK_RIGHT:
        if (typedAll_) caret_ = typed_.size();
        else if (caret_ < typed_.size()) ++caret_;
        typedAll_ = false;
        break;
    case VK_HOME: caret_ = 0; typedAll_ = false; break;
    case VK_END:  caret_ = typed_.size(); typedAll_ = false; break;
    case 'A':
        if (ctrl) typedAll_ = true;
        break;
    case 'V':  // paste: the first line of the clipboard's text
        if (ctrl && OpenClipboard(hwnd_)) {
            if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
                if (const wchar_t* p = static_cast<const wchar_t*>(GlobalLock(h))) {
                    for (; *p && *p != L'\r' && *p != L'\n'; ++p) typingChar(*p);
                    GlobalUnlock(h);
                }
            }
            CloseClipboard();
        }
        break;
    default: break;  // other keys (Enter, Esc, Tab too) type through WM_CHAR, and work no shortcuts meanwhile
    }
}

// The keys that do the same wherever one is: help, theme, text size, full screen, pictures.
bool App::windowKey(WPARAM key, LPARAM lp) {
    const bool again = (lp & (1 << 30)) != 0;
    if (GetKeyState(VK_CONTROL) < 0) {
        if (again) return false;
        switch (key) {
        case VK_OEM_PLUS:
        case VK_ADD: setTextSize(textSize_ + 0.1f); return true;
        case VK_OEM_MINUS:
        case VK_SUBTRACT: setTextSize(textSize_ - 0.1f); return true;
        case '0':
        case VK_NUMPAD0: setTextSize(1.0f); return true;
        default: return false;
        }
    }
    switch (key) {
    case 'L': activate(kBtnTheme); return true;
    case 'H':
    case VK_F1: showHelp_ = !showHelp_; return true;
    case VK_TAB:  // not while a key repeats, nor while the mouse holds something the layout would move
    case VK_F11:
        if (again || GetCapture() == hwnd_ || activeSlider_ >= 0 || pressedButton_ >= 0 || dragBall_ || nav_ != Nav::None || grab_.spot.what != Spot::kNothing)
            return true;
        if (key == VK_TAB) setFocus(!focus_);
        else setFullscreen(!fullscreen_);
        return true;
    case VK_F12:
        if (again) return true;
        if (GetKeyState(VK_SHIFT) < 0) activate(kBtnGif);
        else pictureWanted_ = true;
        return true;
    default: return false;
    }
}

void App::onKey(WPARAM key, LPARAM lp) {
    if (labOpen_) {
        if (showHelp_ && key == VK_ESCAPE) showHelp_ = false;
        else if (showHelp_ || !lab_->key(key, lp)) windowKey(key, lp);
        return;
    }
    if (typing_ >= 0) return typingKey(key);
    if (scrubbing_) return;  // the mouse holds the run in the past
    const int pad = numpadKey(key, lp);
    if (pad >= 0) {
        onNumpad(pad);
        return;
    }
    if (dropOpen_ && dropKey(key, (lp & (1 << 30)) != 0)) return;
    if (benchOpen_ && benchKey(key, (lp & (1 << 30)) != 0, GetKeyState(VK_CONTROL) < 0)) return;
    if (GetKeyState(VK_CONTROL) < 0 && !(lp & (1 << 30))) {  // saving and sharing (not while a key repeats)
        switch (key) {
        case 'S': saveSetupDialog(); return;
        case 'E': exportCsvDialog(); return;
        case 'Z': undoRedo(GetKeyState(VK_SHIFT) < 0); return;
        case 'Y': undoRedo(true); return;
        case 'O': openSetupDialog(); return;
        case 'C': copySetup(); return;
        case 'V': pasteSetup(); return;
        default: break;
        }
    }
    if (windowKey(key, lp)) return;
    if (key >= '1' && key < static_cast<WPARAM>('1' + kPresetCount)) {
        loadPreset(static_cast<int>(key - '1'));
        return;
    }
    switch (key) {
    case VK_SPACE: activate(kBtnPause); break;
    case 'R':      activate(kBtnReset); break;
    case 'S':
    case VK_RIGHT:  // a frame on (Shift: a second)
        if (GetKeyState(VK_SHIFT) < 0) singleStep(1.0);
        else activate(kBtnStep);
        break;
    case VK_LEFT:   stepBack(GetKeyState(VK_SHIFT) < 0 ? 1.0 : 1.0 / 60.0); break;  // a frame back (Shift: a second)
    case VK_END:    goLive(); break;  // the End key (the numpad's 1 is the front view)
    case 'T':      activate(kBtnTrail); break;
    case 'G':      showGhosts_ = !showGhosts_; break;
    case 'B':      motionBlur_ = !motionBlur_; break;
    case 'F':      showForces_ = !showForces_; break;
    case 'M':
        mapOpen_ = !mapOpen_;
        break;
    case 'P':
        poincare_ = !poincare_;
        break;
    case 'K':
        if (agentOn_) {
            showNotice(L"The copies are for the free pendulum: press A to stop the agent first", true);
        } else {
            chaos_ = !chaos_;
            if (chaos_) seedTwins();
        }
        break;
    case 'D':
        if (!(lp & (1 << 30))) activate(kBtnDrop);  // (not while it repeats)
        break;
    case 'W':
        if (!(lp & (1 << 30))) activate(kBtnBench);
        break;
    case 'E':
        if (!(lp & (1 << 30))) activate(kBtnLab);
        break;
    case 'A':      activate(kBtnAgent); break;
    case 'I':      activate(kBtnIntegrator); break;
    case 'C':
        clearHistory();
        record(true);
        break;
    case VK_ESCAPE:  // the help first, then the map, then full screen
        if (showHelp_) showHelp_ = false;
        else if (mapOpen_) mapOpen_ = false;
        else setFullscreen(false);
        break;
    case VK_HOME:      frameAll(); break;  // the Home key itself (the numpad's 7 is the top view)
    case VK_OEM_PLUS:  setParamValue(kTimeScale, timeScale_ * 1.25); break;
    case VK_OEM_MINUS: setParamValue(kTimeScale, timeScale_ / 1.25); break;
    default: break;
    }
}

// Focus mode: the side panel and the plots step aside, and the 3D view takes the whole window
// (computeLayout); the view frames the pendulum again for its new size (updateCamera).
void App::setFocus(bool on) {
    if (on && typing_ >= 0 && !endTyping(true)) endTyping(false);  // the panel goes
    focus_ = on;
}

// Full screen: the window loses its frame and covers the monitor it is on; back in a window, it
// returns to where it was, maximized or not.
void App::setFullscreen(bool on) {
    if (on == fullscreen_ || !hwnd_) return;
    const LONG_PTR style = GetWindowLongPtrW(hwnd_, GWL_STYLE);
    if (on) {
        MONITORINFO mi{};
        mi.cbSize         = sizeof(mi);
        windowed_.length = sizeof(windowed_);
        if (!GetWindowPlacement(hwnd_, &windowed_) ||
            !GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &mi))
            return;
        fullscreen_ = true;
        SetWindowLongPtrW(hwnd_, GWL_STYLE, style & ~static_cast<LONG_PTR>(WS_OVERLAPPEDWINDOW));
        SetWindowPos(hwnd_, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        fullscreen_ = false;
        SetWindowLongPtrW(hwnd_, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(hwnd_, &windowed_);
        SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
}

// The numpad works the view, as in Blender. Steps orbit the way a mouse drag would.
void App::onNumpad(int key) {
    const bool  ctrl    = GetKeyState(VK_CONTROL) < 0;
    const float step    = 15.0f * v3d::kPiF / 180.0f;
    const float panStep = 0.1f * (canvas_.bottom - canvas_.top);  // DIPs
    switch (key) {
    case 0: cameraView(); break;
    case 1: snapView(ctrl ? 3 : 4); break;  // front (Ctrl: back)
    case 3: snapView(ctrl ? 2 : 1); break;  // right (Ctrl: left)
    case 7: snapView(ctrl ? 6 : 5); break;  // top (Ctrl: bottom)
    case 9:                                 // the opposite view
        if (axisView_ > 0) snapView(((axisView_ - 1) ^ 1) + 1);
        else orbitStep(v3d::kPiF, -2.0f * viewGoal_.pitch);
        break;
    case 5: setOrtho(!ortho_); break;
    case 2:
        if (ctrl) pan(0.0f, -panStep);
        else orbitStep(0.0f, step);
        break;
    case 8:
        if (ctrl) pan(0.0f, panStep);
        else orbitStep(0.0f, -step);
        break;
    case 4:
        if (ctrl) pan(panStep, 0.0f);
        else orbitStep(step, 0.0f);
        break;
    case 6:
        if (ctrl) pan(-panStep, 0.0f);
        else orbitStep(-step, 0.0f);
        break;
    case 10: frameAll(); break;  // "view selected": the pendulum is all there is
    case 11: zoomBy(1.0f / 1.2f, true); break;
    case 12: zoomBy(1.2f, true); break;
    default: break;
    }
}

void App::activate(int button) {
    if (dropOpen_ && dropActivate(button)) return;
    if (benchOpen_ && benchActivate(button)) return;
    switch (button) {
    case kBtnPause:
        if (sim_.diverged()) {  // after a blow-up, Space restarts the run
            restart(initial_);
            paused_ = false;
        } else {
            paused_ = !paused_;
        }
        accumulator_ = 0.0;
        break;
    case kBtnReset:
        pushUndo(L"restart", true);
        restart(initial_);
        break;
    case kBtnStep:  singleStep(1.0 / 60.0); break;
    case kBtnTrail: showTrail_ = !showTrail_; break;
    case kBtnAgent: setAgent(!agentOn_); break;
    case kBtnDrop:  openDrop(!dropOpen_); break;
    case kBtnBench: openBench(!benchOpen_); break;
    case kBtnLab:   openLab(true); break;
    case kBtnSaveSetup: saveSetupDialog(); break;
    case kBtnExportCsv: exportCsvDialog(); break;
    case kBtnOpenSetup: openSetupDialog(); break;
    case kBtnPicture:   pictureWanted_ = true; break;
    case kBtnGif:       gifRecording_ ? stopGif() : startGif(); break;
    case kBtnTheme:       setTheme(!theme::light); break;
    case kBtnTextSmaller: setTextSize(textSize_ - 0.1f); break;
    case kBtnTextBigger:  setTextSize(textSize_ + 0.1f); break;
    case kBtnFoldMotion:
    case kBtnFoldEnergy:
    case kBtnFoldParams:
        folded_[button - kBtnFoldMotion] = !folded_[button - kBtnFoldMotion];
        if (button == kBtnFoldParams && typing_ >= 0) endTyping(false);
        break;
    case kBtnIntegrator:
        pushUndo(L"integrator", false);
        sim_.setIntegrator(static_cast<dp::Integrator>((static_cast<int>(sim_.integrator()) + 1) % 3));
        runChanged();
        break;
    default:
        if (button >= kBtnPreset0 && button < kBtnPreset0 + kPresetCount) loadPreset(button - kBtnPreset0);
        break;
    }
}

void App::beginDrag(int ball) {
    pushUndo(L"moving the pendulum", true);
    dragBall_    = ball;
    accumulator_ = 0.0;
    dragSamples_.clear();
    clearHistory();
}

// Moves the dragged arm to where the mouse ray meets the plane it swings in. (Seen edge on, the
// plane is met at the point of the ray nearest the arm's bearing instead.)
void App::dragTo(float x, float y) {
    const float s = dpi_ / 96.0f;
    v3d::V3     o, d;
    camera_.ray((x - canvas_.left) * s, (y - canvas_.top) * s, o, d);
    dp::State            st    = sim_.state();
    const dp::Kinematics km    = dp::kinematics(sim_.model(), st);
    const float          plane = dragBall_ == 1 ? rig_.y1 : rig_.y2;
    const v3d::V3        c     = dragBall_ == 1 ? v3d::V3{0.0f, plane, rig_.H}
                                                : v3d::V3{static_cast<float>(km.joint.x), plane,
                                                          rig_.H + static_cast<float>(km.joint.y)};
    const float   t   = std::fabs(d.y) > 0.08f ? (plane - o.y) / d.y : -1.0f;
    const v3d::V3 hit = t > 0.0f ? o + d * t : o + d * v3d::dot(c - o, d);
    const double  wx = hit.x, wy = hit.z - rig_.H;  // physics coordinates: the pivot at the origin, y up
    double angle;
    if (dragBall_ == 1) {  // rotate arm 1 about the pivot; arm 2 keeps its direction
        angle  = std::atan2(wx, -wy);
        angle  = st.th1 + std::remainder(angle - st.th1, dp::kTwoPi);  // continuous with the old angle
        st.th1 = angle;
    } else {               // rotate arm 2 about the joint
        angle  = std::atan2(wx - km.joint.x, -(wy - km.joint.y));
        angle  = st.th2 + std::remainder(angle - st.th2, dp::kTwoPi);
        st.th2 = angle;
    }
    st.w1 = st.w2 = 0.0;
    if (benchOpen_) {  // a servo turns no further than its stops
        angle -= dragBall_ == 1 ? st.th1 : st.th2;
        benchWithin(st);
        angle += dragBall_ == 1 ? st.th1 : st.th2;
    }
    sim_.setState(st);
    const double now = nowSeconds();
    dragSamples_.push_back({now, angle});
    while (dragSamples_.size() > 2 && now - dragSamples_.front().t > 0.25) dragSamples_.erase(dragSamples_.begin());
}

void App::endDrag() {
    dp::State s = sim_.state();
    const double now = nowSeconds();
    dragSamples_.push_back({now, dragBall_ == 1 ? s.th1 : s.th2});
    // Throw: least-squares angular velocity over the last 80 ms of mouse motion.
    double st = 0.0, sa = 0.0;
    int    n  = 0;
    for (const DragSample& d : dragSamples_) {
        if (now - d.t > 0.08) continue;
        st += d.t;
        sa += d.angle;
        ++n;
    }
    double omega = 0.0;
    if (n >= 2) {
        const double mt = st / n, ma = sa / n;
        double num = 0.0, den = 0.0;
        for (const DragSample& d : dragSamples_) {
            if (now - d.t > 0.08) continue;
            num += (d.t - mt) * (d.angle - ma);
            den += (d.t - mt) * (d.t - mt);
        }
        if (den > 1e-9) omega = std::clamp(num / den, -40.0, 40.0);
    }
    if (dragBall_ == 1) s.w1 = omega;
    else s.w2 = omega;
    dragBall_ = 0;
    dragSamples_.clear();
    initial_ = s;  // R now replays this throw
    restart(s);
}

LPCWSTR App::cursorShape() const {
    if (labOpen_) return showHelp_ ? IDC_ARROW : lab_->cursor();
    if (benchOpen_) {
        const Spot::What what = grab_.spot.what != Spot::kNothing ? grab_.spot.what : hoverSpot_.what;
        if (what == Spot::kSplit) return IDC_SIZENS;
        if (what == Spot::kBoard && grab_.spot.what == Spot::kBoard && grab_.moved) return IDC_SIZEALL;
        if (what != Spot::kNothing && what != Spot::kBoard && what != Spot::kShelf && what != Spot::kScope) return IDC_HAND;
    }
    if (nav_ != Nav::None && (gizmoPress_ < 0 || gizmoMoved_ || gizmoPress_ == 7 || gizmoPress_ == 8)) return IDC_SIZEALL;
    if (scrubbing_ || hoverChart_) return IDC_SIZEWE;
    if (dragBall_ || hoverBall_ || hoverDrop_ >= 0 || activeSlider_ >= 0 || hoverButton_ >= 0 || hoverGizmo_ >= 0 ||
        gizmoPress_ >= 0)
        return IDC_HAND;
    if (mouseInside_ && overPanel(mouseX_) && !focus_) {
        const D2D1_POINT_2F q = toPanel(mouseX_, mouseY_);
        if (hitValue(q) >= 0) return IDC_IBEAM;
        if (hitSlider(q, true) >= 0) return IDC_HAND;
    }
    return IDC_ARROW;
}

}  // namespace dpapp
