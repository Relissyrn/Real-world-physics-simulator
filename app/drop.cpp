// app/drop.cpp - the ball drop: eight balls of different elastic force fall on perfectly smooth asphalt.
#include "app.hpp"

namespace dpapp {

// ---- The balls ---------------------------------------------------------------------------------------------
// In the order of bounce::eightBalls, the softest first. The camera looks along +Y: caps face it, towards -Y.
const BallLook kBallLooks[kDropBalls] = {
    {L"Squash", L"Squash ball, cold",
     L"Its stiffness and its bounce are what the rules of squash ask of a cold ball. Before play warms it up, it hardly bounces.",
     0x2B2D31, 0.55f, 0xFFD23C, 0.965f, 1.01f, {0.35f, -0.88f, 0.34f}},
    {L"Tennis", L"Tennis ball, new",
     L"Its stiffness comes from how long it touches a hard plate at 7 m/s, its bounce from return speeds measured at 5 to "
     L"14 m/s.",
     0xC6DC3A, 0.85f, 0xF2F2EC, 0.30f, 0.40f, {0.62f, -0.42f, 0.66f}},
    {L"Superball", L"Superball, worn",
     L"Solid rubber. Its stiffness and its bounce were measured on a brass rod. A new one bounces higher.",
     0xA8327E, 0.35f, 0x000000, 0.0f, 0.0f, {0.0f, 0.0f, 1.0f}},
    {L"Basketball", L"Basketball",
     L"Air in a thin wall: it pushes back with its pressure times the patch it stands on. What the wall adds is fitted to "
     L"bounces measured at 15 pressures.",
     0xC8622A, 0.7f, 0x1C1512, -0.022f, 0.022f, {0.38f, -0.30f, 0.87f}},
    {L"Football", L"Football at 0.80 bar",
     L"Air in a thin wall, worked out as for the basketball. Nothing is fitted to it.",
     0xECEEF0, 0.4f, 0x22252A, 0.90f, 1.01f, {0.22f, -0.92f, 0.32f}},
    {L"Baseball", L"Baseball",
     L"Its stiffness and its bounce were measured on a brass rod. It loses most of its energy inside, so it comes back only a "
     L"little way.",
     0xEDE7DA, 0.6f, 0xB4232C, 0.36f, 0.44f, {0.74f, -0.52f, 0.42f}},
    {L"Golf", L"Golf ball",
     L"Its stiffness was measured on a brass rod, its bounce on polished granite.",
     0xF3F3F1, 0.3f, 0x000000, 0.0f, 0.0f, {0.0f, 0.0f, 1.0f}},
    {L"Steel", L"Steel ball, one inch",
     L"By far the stiffest ball here. It loses next to nothing itself: the asphalt gives way under it, keeps a dent and takes "
     L"most of the energy.",
     0xC8C8CA, 0.08f, 0x000000, 0.0f, 0.0f, {0.0f, 0.0f, 1.0f}},
};

constexpr double kSlowFor  = 2.5;   // s of the screen's time that the first touch takes in slow motion
constexpr double kSlowEase = 0.15;  // s: how gently the time slows down before it, and speeds up after it

static v3d::Material ballMaterial(int i) {
    const BallLook& look = kBallLooks[i];
    v3d::Material   m;
    m.color          = v3d::linear(look.color);
    m.roughness      = look.roughness;
    m.paintAxis      = v3d::normalize(look.markAxis);
    m.paintFrom      = look.markFrom;
    m.paintTo        = look.markTo;
    m.paintColor     = v3d::linear(look.mark);
    m.paintRoughness = look.roughness;
    if (i == kDropSteel) {  // polished, as the pendulum's balls are
        m.color    = {0.60f, 0.60f, 0.61f};
        m.metallic = 1.0f;
    }
    return m;
}

// ---- Working out the drops -----------------------------------------------------------------------------------
void App::dropCompute() {
    dropFresh_ = false;
    const double height = paramValue(kDropHeight), gravity = paramValue(kDropGravity), air = paramValue(kDropAir);
    std::vector<bounce::Ball> balls = bounce::eightBalls();
    balls[kDropBasketball]          = bounce::basketball(paramValue(kDropPressure) * bounce::kPsi);
    drops_.resize(kDropBalls);
    dropEnd_          = 0.0;
    const float pitch = 0.2f * std::max(1.0f, static_cast<float>(height));  // from ball to ball
    for (size_t i = 0; i < drops_.size(); ++i) {
        DropRun&     d       = drops_[i];
        const double made[4] = {height, gravity, air, balls[i].stiffness};
        if (!std::equal(made, made + 4, d.made)) {
            std::copy(made, made + 4, d.made);
            d.ball = balls[i];
            const bounce::Faller faller(d.ball, bounce::kAsphalt, air, gravity);
            d.flight = faller.flight(height);
            d.perMm  = bounce::Contact(d.ball, bounce::kAsphalt).pressing(0.001);
            d.in.clear();
            d.out.clear();
            int  steps = 0;
            bool back  = false;  // past the deepest point
            const double speed = d.flight.bounces.front().touch.speed;
            faller.touch(bounce::Motion{0.0, -speed, 0.0}, [&](double, const bounce::Motion& m, double force, bool end) {
                if (!end && ++steps % 4 != 0) return;
                const D2D1_POINT_2F p = D2D1::Point2F(static_cast<float>(-1000.0 * m.z), static_cast<float>(force));
                (back ? d.out : d.in).push_back(p);
                if (!back && m.v >= 0.0) {
                    back = true;
                    d.out.push_back(p);
                }
            });
        }
        d.r      = static_cast<float>(d.ball.radius());
        d.x      = i == 0 ? 0.0f : drops_[i - 1].x + std::max(pitch, drops_[i - 1].r + d.r + 0.09f);
        dropEnd_ = std::max(dropEnd_, d.flight.end());
    }
    const float middle = 0.5f * (drops_.front().x - drops_.front().r + drops_.back().x + drops_.back().r);
    for (DropRun& d : drops_) d.x -= middle;
    ++dropRuns_;
}

void App::setDropParam(int id, double v) {
    double& value = dropParam_[id - kRunParams];
    if (v == value) return;
    value = v;
    if (id == kDropSpeed) return;
    dropFresh_ = true;  // worked out again in the next frame
    dropT_     = 0.0;   // and let go again
}

std::wstring App::dropTitle(int ball) const {
    return ball == kDropBasketball ? wfmt(L"Basketball at %.1f psi", paramValue(kDropPressure)) : std::wstring(kBallLooks[ball].title);
}

// ---- In and out --------------------------------------------------------------------------------------------
// The pendulum waits as it is, and its view too, to go on from there.
void App::openDrop(bool on) {
    if (on == dropOpen_ || dragBall_ || scrubbing_ || activeSlider_ >= 0 || nav_ != Nav::None) return;
    if (typing_ >= 0 && !endTyping(true)) endTyping(false);
    if (on && benchOpen_) openBench(false);
    // What is not shown any more cannot be hit.
    for (int i = 0; i < kParamCount; ++i) sliderRow_[i] = sliderHit_[i] = sliderValue_[i] = D2D1_RECT_F{};
    for (D2D1_RECT_F& r : buttonRect_) r = D2D1_RECT_F{};
    for (D2D1_RECT_F& r : dropName_) r = D2D1_RECT_F{};
    phaseMode_[0] = phaseMode_[1] = D2D1_RECT_F{};
    hoverSlider_ = hoverButton_ = hoverGizmo_ = hoverDrop_ = hoverPhaseMode_ = tipItem_ = noteSlider_ = -1;
    hoverBall_  = 0;
    hoverChart_ = false;
    if (on) {
        pendulumView_ = {view_,       viewGoal_, ortho_,    autoOrtho_,     autoFrame_,   cameraView_,
                         pushIn_,     axisView_, panelContentH_, panelFullH_, panelScroll_};
        mapOpen_ = pushIn_ = track_ = false;
        if (dropFresh_ || drops_.empty()) dropCompute();
        dropT_           = 0.0;
        dropPaused_      = false;
        dropBall_        = -1;
        dropFrameKey_[0] = 0.0f;  // framed afresh (dropCamera)
        panelContentH_ = panelFullH_ = dropPanelH_;
        panelScroll_                 = 0.0f;
    } else {
        const PendulumView& p = pendulumView_;
        view_          = p.view;
        viewGoal_      = p.goal;
        ortho_         = p.ortho;
        autoOrtho_     = p.autoOrtho;
        autoFrame_     = p.autoFrame;
        cameraView_    = p.cameraView;
        pushIn_        = p.pushIn;
        axisView_      = p.axisView;
        panelContentH_ = p.contentH;
        panelFullH_    = p.fullH;
        panelScroll_   = p.scroll;
    }
    dropOpen_ = on;
    relayout_ = true;
}

void App::dropPick(int ball) {
    dropBall_  = ball == dropBall_ ? -1 : ball;
    hoverDrop_ = -1;
    autoFrame_ = true;  // (dropCamera frames it)
    // Up close, the first touch is what there is to see.
    if (dropBall_ >= 0 && !dropPaused_ && dropT_ > drops_[static_cast<size_t>(dropBall_)].flight.bounces.front().lands) dropT_ = 0.0;
}

// ---- Playing ------------------------------------------------------------------------------------------------
double App::dropStop() const {
    return dropBall_ >= 0 ? drops_[static_cast<size_t>(dropBall_)].flight.end() : dropEnd_;
}

bool App::dropPlaying() const {
    const bool held = activeSlider_ >= kRunParams && activeSlider_ != kDropSpeed;  // the balls wait until the slider is let go
    return !dropPaused_ && !held && dropT_ < dropStop();
}

// In slow motion the time from the first landing to the last ball leaving (up close, the ball's own first touch)
// takes kSlowFor on the screen. The time slows down towards it and picks up again after it.
double App::dropRate(double t) const {
    const double scale = paramValue(kDropSpeed);
    if (!dropSlow_ || drops_.empty()) return scale;
    double from = 1e9, to = 0.0;
    for (int i = 0; i < kDropBalls; ++i) {
        if (dropBall_ >= 0 && i != dropBall_) continue;
        const bounce::Bounce& b = drops_[static_cast<size_t>(i)].flight.bounces.front();
        from = std::min(from, b.lands);
        to   = std::max(to, b.leaves);
    }
    const double away = t < from ? from - t : t > to ? t - to : 0.0;
    return scale * std::min(1.0, (to - from) / kSlowFor + away / kSlowEase);
}

bool App::dropSlowed() const { return dropRate(dropT_) < 0.5 * paramValue(kDropSpeed); }

void App::dropStep(double dt) {
    const int    parts = 1 + static_cast<int>(std::fabs(dt) / 0.002);  // (the rate changes on the way)
    const double h     = dt / parts, stop = dropStop();
    for (int i = 0; i < parts; ++i) {
        const double half = dropT_ + 0.5 * h * dropRate(dropT_);
        dropT_            = std::clamp(dropT_ + h * dropRate(half), 0.0, stop);
    }
}

void App::dropFrame(double dt) {
    if (dropFresh_) dropCompute();
    if (dropPlaying()) dropStep(std::min(dt, 0.1));
}

std::wstring App::dropClock() const {
    const double rate = dropRate(dropT_);
    return wfmt(L"t = %.*f s", rate < 0.001 ? 6 : dropPaused_ || dropSlowed() ? 4 : 2, dropT_);
}

std::wstring App::dropRateText() const {
    const double rate = dropRate(dropT_);
    if (rate >= 0.095) return wfmt(U_TIMES L"%.2f", rate);
    const double times = 1.0 / rate, unit = std::pow(10.0, std::floor(std::log10(times)) - 1.0);  // two figures
    return wfmt(U_TIMES L"1/%.0f", std::round(times / unit) * unit);
}

// ---- Keys and buttons -----------------------------------------------------------------------------------------
// Returns false for the keys that do the same as for the pendulum: the view, the window, the text, pictures.
bool App::dropKey(WPARAM key, bool repeats) {
    const bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
    if (ctrl && (key == 'O' || key == 'V')) {  // a set-up to open is the pendulum's
        openDrop(false);
        return false;
    }
    const bool shares = ctrl && (key == 'S' || key == 'E' || key == 'Z' || key == 'Y');
    if (shares || key == 'A' || key == 'C' || key == 'G' || key == 'I' || key == 'K' || key == 'P' || key == 'T') {
        if (!repeats) showNotice(L"That key is for the pendulum  " U_DOT L"  D goes back to it");
        return true;
    }
    if (key >= '1' && key <= '9') {
        if (!repeats && key < static_cast<WPARAM>('1' + kDropBalls)) dropPick(static_cast<int>(key - '1'));
        return true;
    }
    switch (key) {
    case VK_SPACE:
        if (!repeats) dropActivate(kBtnPause);
        return true;
    case 'R': dropActivate(kBtnReset); return true;
    case 'S':
    case VK_RIGHT:
    case VK_LEFT:  // a frame of the film on or back (Shift: a second of it)
        dropPaused_ = true;
        dropStep((key == VK_LEFT ? -1.0 : 1.0) * (shift ? 1.0 : 1.0 / 60.0));
        return true;
    case VK_END: dropT_ = dropStop(); return true;
    case 'F':    dropForces_ = !dropForces_; return true;
    case 'M':
        if (!repeats) dropActivate(kBtnDropSlow);
        return true;
    case VK_OEM_PLUS:
    case VK_OEM_MINUS:
        if (ctrl) return false;
        setParamValue(kDropSpeed, paramValue(kDropSpeed) * (key == VK_OEM_PLUS ? 1.25 : 0.8));
        return true;
    case VK_ESCAPE:  // the help first, then the ball up close, then the ball drop
        if (showHelp_) return false;
        if (dropBall_ >= 0) dropPick(-1);
        else openDrop(false);
        return true;
    default: return false;
    }
}

bool App::dropActivate(int button) {
    if (button >= kBtnDropBall0 && button < kBtnDropBall0 + kDropBalls) {
        dropPick(button - kBtnDropBall0);
        return true;
    }
    switch (button) {
    case kBtnPause:
        if (dropT_ >= dropStop()) {  // all still: drop them again
            dropT_      = 0.0;
            dropPaused_ = false;
        } else {
            dropPaused_ = !dropPaused_;
        }
        return true;
    case kBtnReset:
        dropT_      = 0.0;
        dropPaused_ = false;
        return true;
    case kBtnStep:
        dropPaused_ = true;
        dropStep(1.0 / 60.0);
        return true;
    case kBtnDropSlow: dropSlow_ = !dropSlow_; return true;
    case kBtnDropAll:  dropPick(-1); return true;
    default: return false;
    }
}

// ---- The scene ------------------------------------------------------------------------------------------------
v3d::V3 App::dropSlab() const {
    const float room = std::max(1.0f, static_cast<float>(paramValue(kDropHeight)));
    const float half = drops_.empty() ? 0.8f : drops_.back().x + drops_.back().r;
    return {half + 0.2f * room, 0.26f * room, 0.025f * room};
}

float App::dropRadius(int i) const {  // true to size, but never less than a few DIPs
    const DropRun& d  = drops_[static_cast<size_t>(i)];
    const float    px = camera_.pixelSize(std::max(camera_.depthOf({d.x, 0.0f, 2.0f * dropSlab().z}), 1e-3f)) * dpi_ / 96.0f;
    return std::max(d.r, 4.0f * px);
}

// The ball stays round in the picture and sinks into the asphalt as deep as it is squashed: the slab hides that cap.
v3d::V3 App::dropCentre(int i, double t) const {
    const DropRun& d = drops_[static_cast<size_t>(i)];
    return {d.x, 0.0f, 2.0f * dropSlab().z + static_cast<float>(d.flight.at(std::max(t, 0.0)).z) + dropRadius(i)};
}

App::Ruler App::dropRuler() const {
    if (dropBall_ >= 0) {
        const DropRun& d = drops_[static_cast<size_t>(dropBall_)];
        return {niceStep(0.7 * d.r), 4.2 * d.r, d.x - 1.5f * d.r, d.x + 1.5f * d.r};
    }
    const double height = paramValue(kDropHeight);
    const float  half   = dropSlab().x;
    return {niceStep(height / 4.0), height, -half, half};
}

// Whether the ruler's lines are far enough apart in the view to be read: not from above.
bool App::dropRuled() const {
    const Ruler   rule = dropRuler();
    const float   top  = 2.0f * dropSlab().z, step = static_cast<float>(rule.step);
    D2D1_POINT_2F a{}, b{};
    return onCanvas({rule.x0, 0.0f, top}, a) && onCanvas({rule.x0, 0.0f, top + step}, b) && std::hypot(b.x - a.x, b.y - a.y) > 14.0f;
}

// Points around what the view has to show: the slab and the balls where they are let go; up close, where the ball
// touches the asphalt and as much room above it.
int App::dropFramePoints(v3d::V3* out) const {
    const v3d::V3 slab = dropSlab();
    const float   top  = 2.0f * slab.z;
    int           n    = 0;
    if (dropBall_ >= 0) {
        const DropRun& d = drops_[static_cast<size_t>(dropBall_)];
        for (int i = 0; i < 8; ++i)
            out[n++] = {d.x + ((i & 1) ? 1.5f : -1.5f) * d.r, (i & 2) ? d.r : -d.r, top + ((i & 4) ? 4.2f : -0.35f) * d.r};
        return n;
    }
    for (int i = 0; i < 8; ++i)
        out[n++] = {(i & 1) ? slab.x : -slab.x, (i & 2) ? slab.y : -slab.y, (i & 4) ? top : 0.0f};
    for (const DropRun& d : drops_) out[n++] = {d.x, 0.0f, top + static_cast<float>(paramValue(kDropHeight)) + 2.0f * d.r};
    return n;
}

// The view of the ball drop: framed anew when the height, the ball picked or the canvas changes, and as it turns, for
// the row of balls is long.
void App::dropCamera(double dt) {
    const float key[6]  = {static_cast<float>(paramValue(kDropHeight)), static_cast<float>(dropBall_), canvas_.right - canvas_.left,
                           canvas_.bottom - canvas_.top, viewGoal_.yaw, viewGoal_.pitch};
    const bool  first   = dropFrameKey_[0] <= 0.0f;  // (just opened)
    const bool  changed = !std::equal(key, key + 6, dropFrameKey_);
    std::copy(key, key + 6, dropFrameKey_);
    if (first) {
        cameraView();
        view_ = viewGoal_;
    } else if (changed && autoFrame_) {
        frameGoal();
    }
    easeView(dt);
}

bool App::drawDropWorld() {
    camera_ = cameraFor(view_);
    if (!renderer_.ready() || drops_.empty()) return false;
    using v3d::V3;
    static_assert(kDropBalls <= v3d::kMaxCasters, "every ball casts a shadow");
    const v3d::Camera& cam   = camera_;
    const float        s     = dpi_ / 96.0f;  // pixels per DIP
    const V3           slab  = dropSlab();
    const float        top   = 2.0f * slab.z;
    const bool         close = dropBall_ >= 0;

    v3d::FrameInputs in = worldLight();
    in.keyDir           = v3d::normalize({-0.14f, -0.18f, 1.0f});  // steep: a ball's shadow is close to where it will land
    bounce::Moment now[kDropBalls];
    V3             at[kDropBalls];
    float          r[kDropBalls];
    for (int i = 0; i < kDropBalls; ++i) {
        now[i]        = drops_[static_cast<size_t>(i)].flight.at(dropT_);
        r[i]          = dropRadius(i);
        at[i]         = dropCentre(i, dropT_);
        in.casters[i] = {at[i], at[i], r[i]};
    }
    in.casterCount  = kDropBalls;
    in.aoRect[0]    = -slab.x;  // the slab darkens the floor around it
    in.aoRect[1]    = -slab.y;
    in.aoRect[2]    = slab.x;
    in.aoRect[3]    = slab.y;
    in.aoReach      = 3.0f * top;
    in.aoStrength   = 0.35f;
    in.edgeReach    = top;
    in.edgeStrength = 0.6f;
    worldGrid(in);
    if (!renderer_.begin(cam, in)) return false;

    const v3d::Rgba dark{0.06f, 0.06f, 0.06f, 1.0f};
    v3d::Material   asphalt;
    asphalt.color     = v3d::linear(theme::light ? 0x82868C : 0x4A4D51);  // (so that the labels stand out on it)
    asphalt.roughness = 0.9f;
    const v3d::Placement ground = v3d::boxAt({0.0f, 0.0f, slab.z}, slab);
    renderer_.mesh(v3d::kBox, ground, asphalt);
    renderer_.outline(v3d::kBox, ground, dark, s);
    for (int i = 0; i < kDropBalls; ++i) {
        const DropRun&        d     = drops_[static_cast<size_t>(i)];
        const bounce::Bounce& first = d.flight.bounces.front();
        if (first.touch.dent > 0.0 && dropT_ >= first.lands) {  // the dent the ball leaves: a dark disc on the slab
            v3d::Material dent;
            dent.color     = v3d::linear(theme::light ? 0x3A3D41 : 0x202225);
            dent.roughness = 0.9f;
            renderer_.mesh(v3d::kCylinder,
                           v3d::between({d.x, 0.0f, top - 1e-3f}, {d.x, 0.0f, top + 4e-5f}, 0.5f * static_cast<float>(first.touch.patch)), dent);
        }
        v3d::Material m = ballMaterial(i);
        m.selfMask      = 1u << i;
        renderer_.mesh(v3d::kSphere, v3d::sphereAt(at[i], r[i]), m);
        if (i == hoverDrop_) renderer_.outline(v3d::kSphere, v3d::sphereAt(at[i], r[i]), v3d::rgba(0xDDDDDD, 1.0f), 2.0f * s);
        else renderer_.outline(v3d::kSphere, v3d::sphereAt(at[i], r[i]), dark, s);
    }

    // The ruler, in the plane the balls fall in: a line every step, and the height they are let go from.
    const Ruler rule = dropRuler();
    auto        mark = [&](float x0, float x1, double z, const v3d::Rgba& color, float width) {
        const V3 ends[2] = {{x0, 0.0f, top + static_cast<float>(z)}, {x1, 0.0f, top + static_cast<float>(z)}};
        renderer_.polyline(ends, 2, color, width * s, false);
    };
    const bool ruled = dropRuled();
    for (int k = 1; ruled && k * rule.step < rule.most - (close ? 0.0 : 0.35 * rule.step); ++k)
        mark(rule.x0, rule.x1, k * rule.step, v3d::rgba(theme::kInk, 0.16f), 1.0f);
    if (!close) {
        if (ruled) mark(rule.x0, rule.x1, rule.most, v3d::rgba(theme::kInk, 0.45f), 1.0f);
        for (const DropRun& d : drops_) {  // how high each came back the first time, once it has
            const bounce::Bounce& first = d.flight.bounces.front();
            const float           half  = d.r + 0.02f * std::max(1.0f, static_cast<float>(rule.most));
            if (dropT_ >= first.tops && first.rebound > 0.0) mark(d.x - half, d.x + half, first.rebound, v3d::rgba(theme::kAccent, 0.95f), 2.0f);
        }
    }

    // The elastic forces, from the top of each ball upwards. All to one scale; up close, to the ball's own.
    if (dropForces_) {
        double most = 0.0;
        for (int i = 0; i < kDropBalls; ++i)
            if (!close || i == dropBall_) most = std::max(most, drops_[static_cast<size_t>(i)].flight.bounces.front().touch.force);
        const double length = close ? 1.7 * r[dropBall_] : 0.6 * paramValue(kDropHeight);
        for (int i = 0; i < kDropBalls; ++i)
            if (now[i].force > 0.0)
                queueArrow(at[i] + V3{0.0f, 0.0f, r[i]}, {0.0f, 0.0f, static_cast<float>(std::min(now[i].force / most, 1.05) * length)}, theme::kPull);
    }
    renderer_.grid();
    renderer_.flushLines(true);

    // Motion blur, as the pendulum's: see-through copies, 1.5 pixels apart, over the last frame's exposure. It is
    // shorter here, or the balls would look stretched, and how they are squashed is what this is about.
    if (motionBlur_ && dropPlaying()) {
        const double exposure = 0.4 * dropRate(dropT_) / 60.0;
        for (int i = 0; i < kDropBalls; ++i) {
            float px, py, qx, qy;
            if (!cam.project(at[i], px, py) || !cam.project(dropCentre(i, dropT_ - exposure), qx, qy)) continue;
            const float moved = std::hypot(px - qx, py - qy);
            const int   n     = moved < 2.0f * s ? 0 : std::min(24, static_cast<int>(std::ceil(moved / (1.5f * s))));
            v3d::Material m   = ballMaterial(i);
            m.selfMask        = (1u << kDropBalls) - 1u;  // lit evenly
            for (int j = 1; j <= n; ++j)
                renderer_.ghost(v3d::kSphere, v3d::sphereAt(dropCentre(i, dropT_ - exposure * j / n), r[i]), m,
                                0.6f * (1.0f - (static_cast<float>(j) - 0.5f) / static_cast<float>(n)));
        }
    }
    renderer_.flushGhosts();
    renderer_.finish(backBuffer_, static_cast<int>(std::lround(canvas_.left * s)), static_cast<int>(std::lround(canvas_.top * s)));
    return true;
}

// The size of a ball in the window: its radius in DIPs, when its centre is there.
float App::dropDips(int i, v3d::V3 centre) const {
    return dropRadius(i) / camera_.pixelSize(std::max(camera_.depthOf(centre), 1e-3f)) * 96.0f / dpi_;
}

// Where a point of the world shows in the window (DIPs); false behind the eye.
bool App::onCanvas(v3d::V3 p, D2D1_POINT_2F& at) const {
    float sx, sy;
    if (!camera_.project(p, sx, sy)) return false;
    at = D2D1::Point2F(canvas_.left + sx * 96.0f / dpi_, canvas_.top + sy * 96.0f / dpi_);
    return true;
}

// The ball at (x, y) in the view, or its name there; not the one that is up close already.
int App::hitDrop(float x, float y) const {
    int   best    = -1;
    float nearest = 1e9f;
    for (int i = 0; i < static_cast<int>(drops_.size()); ++i) {
        if (i == dropBall_) continue;
        const D2D1_RECT_F& name = dropName_[i];
        if (x >= name.left && x <= name.right && y >= name.top && y <= name.bottom) return i;
        const v3d::V3 c = dropCentre(i, dropT_);
        D2D1_POINT_2F p;
        if (!onCanvas(c, p)) continue;
        const float dips = dropDips(i, c);
        const float away = std::hypot(x - p.x, y - p.y) - dips;
        if (away <= std::max(4.0f, 14.0f - dips) && away < nearest) {  // with a margin round small balls
            nearest = away;
            best    = i;
        }
    }
    return best;
}

// ---- The labels over the scene ----------------------------------------------------------------------------------
void App::drawDropInfo() {
    const float x = canvas_.left + 16.0f, right = canvas_.right - 140.0f, column = 0.5f * (canvas_.left + canvas_.right) - 44.0f;
    const bool  close = dropBall_ >= 0;
    const DropRun* one = close && !drops_.empty() ? &drops_[static_cast<size_t>(dropBall_)] : nullptr;
    float y = canvas_.top + 10.0f;
    drawViewName(x, y, right);
    y += infoText(close ? dropTitle(dropBall_) : std::wstring(L"Eight balls on perfectly smooth asphalt"), x, y, column, 22.0f, kFontHeading,
                  hex(theme::kText));
    const double air = paramValue(kDropAir);
    y += infoText(wfmt(L"let go from %.2f m  " U_DOT L"  g = %.2f m/s" U_SQ L"  " U_DOT L"  ", paramValue(kDropHeight), paramValue(kDropGravity)) +
                      (air > 0.0 ? wfmt(L"air %.3f kg/m" U_CUBE, air) : std::wstring(L"no air")),
                  x, y, column, 18.0f, kFontSmall, hex(theme::kViewText));
    if (dropForces_) {  // what the arrows are
        y += 2.0f;
        line(D2D1::Point2F(x, y + 9.0f), D2D1::Point2F(x + 14.0f, y + 9.0f), hex(theme::kPull), 2.5f);
        shadowText(close ? L"elastic force" : L"elastic force, all to one scale", D2D1::RectF(x + 20.0f, y, right, y + 18.0f), kFontSmall,
                   hex(theme::kViewText));
        y += 18.0f;
    }
    if (focus_) {  // the panel's clock is hidden
        liveText(dropClock() + L"  " U_DOT L"  " + dropRateText(), D2D1::RectF(x, y + 2.0f, right, y + 20.0f), kFontBody, hex(theme::kViewText));
        y += 22.0f;
    }

    // What is where in the scene.
    const bool  shown = !drops_.empty() && renderError_.empty();
    const float top   = 2.0f * dropSlab().z;
    D2D1_POINT_2F at;
    if (shown && dropRuled()) {
        const Ruler rule  = dropRuler();
        auto        label = [&](double z, double step, float alpha) {  // at the ruler's left end
            if (!onCanvas({rule.x0, 0.0f, top + static_cast<float>(z)}, at)) return;
            const double unit = step >= 0.2 ? 1.0 : step >= 0.0199 ? 0.01 : 0.001;  // m, cm or mm
            const std::wstring t = wfmt(L"%.*f %ls", unit == 1.0 ? 2 : 0, z / unit, unit == 1.0 ? L"m" : unit == 0.01 ? L"cm" : L"mm");
            shadowText(t, D2D1::RectF(at.x - 70.0f, at.y - 9.0f, at.x - 7.0f, at.y + 9.0f), kFontSmallRight, hex(theme::kViewText, alpha));
        };
        for (int k = 1; k * rule.step < rule.most - (close ? 0.0 : 0.35 * rule.step); ++k) label(k * rule.step, rule.step, 0.8f);
        if (!close) label(rule.most, rule.step, 1.0f);
    }
    for (int i = 0; i < kDropBalls; ++i) {
        dropName_[i] = D2D1_RECT_F{};
        if (!shown || close) continue;
        const DropRun&        d     = drops_[static_cast<size_t>(i)];
        const bounce::Bounce& first = d.flight.bounces.front();
        if (onCanvas({d.x, -dropSlab().y, 0.0f}, at)) {  // its name, under the slab's front edge
            const float half = 0.5f * textWidth(kBallLooks[i].name, kFontSmall) + 6.0f;
            dropName_[i]     = D2D1::RectF(at.x - half, at.y + 5.0f, at.x + half, at.y + 23.0f);
            if (i == hoverDrop_) fillRound(dropName_[i], 4.0f, hex(theme::kInk, 0.12f));
            shadowText(kBallLooks[i].name, dropName_[i], kFontSmallCenter, hex(i == hoverDrop_ ? theme::kText : theme::kViewText));
        }
        if (dropT_ >= first.tops && onCanvas({d.x, 0.0f, top + static_cast<float>(first.rebound)}, at)) {  // how high it came back
            D2D1_POINT_2F edge{};  // under the mark, or over it where that would be on the slab
            const float   ty = onCanvas({d.x, dropSlab().y, top}, edge) && at.y + 18.0f > edge.y ? at.y - 18.0f : at.y + 2.0f;
            const v3d::V3 c  = dropCentre(i, dropT_);
            if (onCanvas(c, edge) && std::hypot(edge.x - at.x, edge.y - ty - 8.0f) < 14.0f + dropDips(i, c))  // the ball is behind it
                fillRound(D2D1::RectF(at.x - 20.0f, ty, at.x + 20.0f, ty + 16.0f), 5.0f, hex(theme::kViewShadow, 0.5f));
            shadowText(wfmt(L"%.0f cm", 100.0 * first.rebound), D2D1::RectF(at.x - 30.0f, ty, at.x + 30.0f, ty + 16.0f), kFontSmallCenter,
                       hex(theme::kViewText));
        }
    }
    if (shown && one) {  // up close: the force and the squash as they are, or where the ball is when it is out of sight
        const bounce::Moment now    = one->flight.at(dropT_);
        const v3d::V3        centre = dropCentre(dropBall_, dropT_);
        const float          r      = dropRadius(dropBall_);
        if (now.force > 0.0) {
            if (dropForces_ && onCanvas(centre + v3d::V3{0.0f, 0.0f, r}, at))
                liveText(wfmt(L"%.0f N", now.force), D2D1::RectF(at.x + 14.0f, at.y - 30.0f, at.x + 120.0f, at.y - 10.0f), kFontKey, hex(theme::kViewText));
            if (onCanvas({centre.x, 0.0f, top}, at))
                liveText(wfmt(L"squashed %.2f mm", std::max(0.0, -1000.0 * now.z)), D2D1::RectF(at.x - 90.0f, at.y + 14.0f, at.x + 90.0f, at.y + 34.0f),
                         kFontButton, hex(theme::kViewText));
        } else {
            const bounce::Bounce& first = one->flight.bounces.front();
            if (first.touch.dent > 0.0 && dropT_ >= first.leaves && onCanvas({centre.x, 0.0f, top}, at))
                shadowText(wfmt(L"a dent %.1f mm wide, %.2f mm deep", 1000.0 * first.touch.patch, 1000.0 * first.touch.dent),
                           D2D1::RectF(at.x - 140.0f, at.y + 14.0f, at.x + 140.0f, at.y + 34.0f), kFontButton, hex(theme::kViewText));
            if (onCanvas(centre - v3d::V3{0.0f, 0.0f, r}, at) && at.y < canvas_.top + 4.0f) {
                const float cx = 0.5f * (canvas_.left + canvas_.right);
                liveText(L"\u2191  " + (now.z < 0.1 ? wfmt(L"%.0f mm up", 1000.0 * now.z) : wfmt(L"%.2f m up", now.z)),
                         D2D1::RectF(cx - 80.0f, canvas_.top + 76.0f, cx + 80.0f, canvas_.top + 96.0f), kFontButton, hex(theme::kViewText));
            }
        }
    }

    if (!renderError_.empty()) drawRenderError(y);
    if (dropT_ >= dropStop()) {  // (paused or not, Space drops them again)
        const std::wstring brief = close ? L"IT LIES STILL" : L"ALL LIE STILL";
        drawBadge(brief + L"  " U_DOT L"  Space: again", brief, theme::kGood);
    } else if (dropPaused_) {
        drawBadge(L"PAUSED  " U_DOT L"  Space to resume", L"PAUSED", theme::kWarn);
    } else if (dropSlowed()) {
        const std::wstring label = L"SLOW MOTION  " + dropRateText();
        drawBadge(label, label, theme::kAccent);
    }
    const std::wstring hint = std::wstring(close ? L"Esc shows all the balls" : L"Click a ball to see its bounce up close") + L"  " U_DOT
                              L"  drag to orbit, Shift+drag to pan, wheel to zoom" + (focus_ ? L"  " U_DOT L"  Tab shows the panel" : L"") +
                              L"  " U_DOT L"  D back to the pendulum  " U_DOT L"  H help";
    shadowText(hint, D2D1::RectF(canvas_.left, canvas_.bottom - 28.0f, canvas_.right - 16.0f, canvas_.bottom - 8.0f), kFontSmallRight, hex(theme::kViewText1));
}

// ---- The side panel ------------------------------------------------------------------------------------------------
void App::drawDropPanel(float& y) {
    if (drops_.empty()) return;
    const float L = kPad, R = kPanelWidth - kPad;
    const bool  close = dropBall_ >= 0, still = dropT_ >= dropStop();
    {  // status
        const wchar_t* label = still ? (close ? L"LIES STILL" : L"ALL STILL") : dropPaused_ ? L"PAUSED" : dropSlowed() ? L"SLOW MOTION" : L"DROPPING";
        const uint32_t color = still ? theme::kGood : dropPaused_ ? theme::kWarn : dropSlowed() ? theme::kAccent : theme::kGood;
        const D2D1_RECT_F pill = D2D1::RectF(L, y, L + 122.0f, y + 24.0f);
        fillRound(pill, 12.0f, hex(color, 0.13f));
        strokeRound(pill, 12.0f, hex(color, 0.45f));
        disc(D2D1::Point2F(L + 14.0f, y + 12.0f), 3.5f, hex(color));
        text(label, D2D1::RectF(L + 20.0f, y, pill.right - 4.0f, y + 24.0f), kFontBadge, hex(color));
        liveText(dropClock(), D2D1::RectF(pill.right + 14.0f, y, R, y + 24.0f), kFontBody, hex(theme::kText));
        liveText(dropRateText(), D2D1::RectF(L, y, R, y + 24.0f), kFontBodyRight, hex(theme::kMuted));
        y += 34.0f;
    }

    // The balls: how hard each pushes back, and what comes of its first touch.
    drawSection(L"THE FIRST TOUCH", y);
    buttonRect_[kBtnDropAll] = D2D1_RECT_F{};
    if (close) {
        float right = R + 4.0f;
        drawLink(kBtnDropAll, right, y - 27.0f, L"Show all the balls");
    }
    const float edge[5] = {R - 190.0f, R - 138.0f, R - 90.0f, R - 46.0f, R};  // the columns' right edges
    {
        const wchar_t* const heads[5][2] = {{L"", L"at 1 mm"}, {L"elastic force, N", L"peak"}, {L"squash", L"mm"}, {L"touch", L"ms"}, {L"back up", L"cm"}};
        for (int c = 0; c < 5; ++c)
            for (int k = 0; k < 2; ++k)
                text(heads[c][k], D2D1::RectF(edge[c] - 100.0f, y - 2.0f + 14.0f * static_cast<float>(k), edge[c], y + 13.0f + 14.0f * static_cast<float>(k)),
                     kFontSmallRight, hex(theme::kFaint));
        y += 30.0f;
    }
    for (int i = 0; i < kDropBalls; ++i) {
        const DropRun&       d   = drops_[static_cast<size_t>(i)];
        const bounce::Touch& t   = d.flight.bounces.front().touch;
        const bool           hot = i == hoverDrop_, picked = i == dropBall_;
        buttonRect_[kBtnDropBall0 + i] = D2D1::RectF(L - 6.0f, y, R + 6.0f, y + 21.0f);
        if (picked) fillRound(buttonRect_[kBtnDropBall0 + i], 5.0f, hex(theme::kAccent, 0.16f));
        else if (hot) fillRound(buttonRect_[kBtnDropBall0 + i], 5.0f, hex(theme::kInk, 0.06f));
        text(wfmt(L"%d", i + 1), D2D1::RectF(L, y, L + 12.0f, y + 21.0f), kFontSmall, hex(theme::kFaint));
        disc(D2D1::Point2F(L + 20.0f, y + 10.5f), 5.0f, hex(kBallLooks[i].color));
        circle(D2D1::Point2F(L + 20.0f, y + 10.5f), 5.0f, hex(theme::kMuted, 0.8f));
        text(kBallLooks[i].name, D2D1::RectF(L + 32.0f, y, edge[0] - 44.0f, y + 21.0f), kFontBody, hex(hot || picked ? theme::kText : theme::kMuted));
        const std::wstring values[5] = {wfmt(L"%.0f", d.perMm), wfmt(L"%.0f", t.force), wfmt(L"%.2f", 1000.0 * t.squash), wfmt(L"%.2f", 1000.0 * t.contact),
                                        wfmt(L"%.1f", 100.0 * d.flight.bounces.front().rebound)};
        for (int c = 0; c < 5; ++c) {
            const bool much = c == 2 && t.squash > 0.4 * d.ball.diameter;  // (see dropTip)
            text(values[c], D2D1::RectF(edge[c] - 60.0f, y, edge[c], y + 21.0f), kFontValue, hex(much ? theme::kWarn : theme::kText));
        }
        y += 21.0f;
    }
    y += 10.0f;

    // The ball up close, or what there is to see; as much room for either.
    const float below = y + 26.0f + 142.0f;
    if (close) {
        drawDropClose(y);
    } else {
        drawSection(L"WHAT TO LOOK FOR", y);
        static const wchar_t* const kSays[4] = {
            L"At the same weight, a stiffer ball stops in less room and time, so it pushes back harder. A heavier one goes deeper.",
            L"How high a ball comes back is another matter. It depends on how much energy it loses while it is squashed, not on "
            L"how stiff it is.",
            L"The steel ball is so hard that the asphalt gives way instead. It keeps a dent, and most of the energy.",
            L"Click a ball or press 1 " U_ENDASH L" 8 to see its bounce up close.",
        };
        for (int k = 0; k < 4; ++k) {
            for (const std::wstring& l : wrapText(kSays[k], R - L, kFontSmall)) {
                text(l, D2D1::RectF(L, y, R, y + 16.0f), kFontSmall, hex(k == 3 ? theme::kText : theme::kMuted));
                y += 16.0f;
            }
            y += 5.0f;
        }
    }
    y = below;

    drawSection(L"THE DROP", y);
    for (int i = kRunParams; i < kFixedParams; ++i) {
        drawSlider(i, y);
        y += 26.0f;
    }
    y += 8.0f;

    drawSection(L"CONTROLS", y);
    {
        float right = R + 4.0f;
        drawGifLink(right, y - 27.0f);
        drawLink(kBtnPicture, right, y - 27.0f, L"Picture");
        const float gap = 7.0f, bw = 74.0f;
        const wchar_t* const labels[3] = {still ? L"Drop" : dropPaused_ ? L"Resume" : L"Pause", L"Again", L"Step"};
        for (int i = 0; i < 3; ++i) {
            const float bx = L + static_cast<float>(i) * (bw + gap);
            drawButton(kBtnPause + i, D2D1::RectF(bx, y, bx + bw, y + 30.0f), labels[i], false);
        }
        drawButton(kBtnDropSlow, D2D1::RectF(L + 3.0f * (bw + gap), y, R, y + 30.0f), L"Slow motion", dropSlow_);
        y += 37.0f;
        drawButton(kBtnDrop, D2D1::RectF(L, y, R, y + 30.0f), L"Back to the pendulum", false);
        y += 40.0f;
    }
    text(L"Space pause  " U_DOT L"  R again  " U_DOT L"  " U_LEFT L" " U_RIGHT L" step  " U_DOT L"  F forces  " U_DOT L"  Tab panel  " U_DOT
         L"  H help",
         D2D1::RectF(L, y, R, y + 16.0f), kFontSmall, hex(theme::kMuted));
    y += 26.0f;
    dropPanelH_ = y;
}

// The ball up close: how it moves now, and where its energy is after the first bounce.
void App::drawDropClose(float& y) {
    const float           L = kPad, R = kPanelWidth - kPad, middle = L + 0.5f * (R - L);
    const DropRun&        d = drops_[static_cast<size_t>(dropBall_)];
    const bounce::Bounce& first = d.flight.bounces.front();
    const bounce::Moment  now   = d.flight.at(dropT_);
    std::wstring          title = dropTitle(dropBall_);
    for (wchar_t& c : title) c = static_cast<wchar_t>(towupper(c));
    drawSection(title.c_str(), y);
    const bool fine = dropPaused_ || dropSlowed();
    auto value = [&](float left, float right, float row, const wchar_t* label, const std::wstring& v) {
        text(label, D2D1::RectF(left, y + row, right, y + row + 18.0f), kFontBody, hex(theme::kMuted));
        liveText(v, D2D1::RectF(left, y + row, right, y + row + 18.0f), kFontValue, hex(theme::kText));
    };
    value(L, middle - 12.0f, 0.0f, L"Height", now.z < 0.0 ? std::wstring(L"0") : now.z < 0.1 && fine ? wfmt(L"%.1f mm", 1000.0 * now.z) : wfmt(L"%.2f m", now.z));
    value(middle + 12.0f, R, 0.0f, L"Speed", wfmt(fine ? L"%.2f m/s" : L"%.1f m/s", std::fabs(now.v)) + (now.v > 0.0 ? L" up" : now.v < 0.0 ? L" down" : L""));
    value(L, middle - 12.0f, 18.0f, L"Elastic force", wfmt(L"%.0f N", now.force));
    value(middle + 12.0f, R, 18.0f, L"Squashed", wfmt(L"%.2f mm", std::max(0.0, -1000.0 * now.z)));
    y += 42.0f;

    const double start = d.ball.mass * paramValue(kDropGravity) * paramValue(kDropHeight);  // J
    text(L"Of its " + energyShort(start) + L" at the start, by the top of the first bounce", D2D1::RectF(L, y, R, y + 16.0f), kFontSmall, hex(theme::kMuted));
    y += 19.0f;
    const struct {
        const wchar_t* label;
        double         share;
    } parts[4] = {{L"back up with the ball", first.rebound / paramValue(kDropHeight)}, {L"heat in the ball", first.touch.inBall / start},
                  {L"left in the asphalt", first.touch.inGround / start}, {L"given to the air", d.ball.mass * first.air / start}};
    for (int k = 0; k < 4; ++k) {
        const float x0 = L + 126.0f, x1 = R - 54.0f, share = static_cast<float>(std::clamp(parts[k].share, 0.0, 1.0));
        text(parts[k].label, D2D1::RectF(L, y, x0 - 6.0f, y + 18.0f), kFontSmall, hex(theme::kMuted));
        fillRound(D2D1::RectF(x0, y + 5.0f, x1, y + 13.0f), 3.0f, hex(theme::kInk, 0.05f));
        if (share > 0.002f)
            fillRound(D2D1::RectF(x0, y + 5.0f, x0 + std::max(3.0f, (x1 - x0) * share), y + 13.0f), std::min(3.0f, 0.5f * (x1 - x0) * share),
                      hex(k == 0 ? theme::kAccent : theme::kCaption));
        text(wfmt(L"%.1f%%", 100.0 * parts[k].share), D2D1::RectF(x1, y, R, y + 18.0f), kFontValue, hex(theme::kText));
        y += 18.0f;
    }
}

// What the tooltips say about the ball drop's buttons. False: it is not one of them.
bool App::dropTip(int b, std::wstring& title, std::wstring& about, std::wstring& more, std::wstring& hint) const {
    if (b == kBtnDrop) {
        title = dropOpen_ ? L"Back to the pendulum" : L"Ball drop";
        about = dropOpen_ ? L"It waits just as it was left."
                          : L"Eight balls, from a soft squash ball to solid steel, fall on perfectly smooth asphalt: how hard each "
                            L"pushes back, how deep it is squashed, and how high it bounces. The pendulum waits meanwhile.";
        hint  = L"D";
        return true;
    }
    if (!dropOpen_ || drops_.empty()) return false;
    if (b >= kBtnDropBall0 && b < kBtnDropBall0 + kDropBalls) {
        const int      i = b - kBtnDropBall0;
        const DropRun& d = drops_[static_cast<size_t>(i)];
        title = dropTitle(i);
        about = kBallLooks[i].about;
        more  = wfmt(L"%.3g g  " U_DOT L"  %.3g mm across  " U_DOT L"  ", 1000.0 * d.ball.mass, 1000.0 * d.ball.diameter) +
               (d.ball.linear ? L"the force grows in step with the squash" : L"the force grows as the squash to the power of 1.5");
        if (d.flight.bounces.front().touch.squash > 0.4 * d.ball.diameter)
            more += L"  " U_DOT L"  it is squashed by more than 40% of its size here, deeper than the model is made for";
        hint = wfmt(i == dropBall_ ? L"Click, or key %d: all the balls again" : L"Click, or key %d: its bounce up close", i + 1);
        return true;
    }
    switch (b) {
    case kBtnPause:
        title = dropT_ >= dropStop() ? L"Drop" : dropPaused_ ? L"Resume" : L"Pause";
        about = L"Stops the balls where they are and lets them go on. Once they lie still, it drops them again.";
        hint  = L"Space";
        return true;
    case kBtnReset:
        title = L"Again";
        about = L"Drops the balls again.";
        hint  = L"R";
        return true;
    case kBtnStep:
        title = L"Step";
        about = L"Pauses, then moves on by one frame of the film: 1/60 s, or much less in slow motion.";
        hint  = L"S or " U_RIGHT L"  " U_DOT L"  " U_LEFT L" steps back  " U_DOT L"  Shift: 60 frames";
        return true;
    case kBtnDropSlow:
        title = L"Slow motion";
        about = wfmt(L"Slows the time down while the balls touch the asphalt for the first time, so that it takes %.1f s to watch. "
                     L"It is over in milliseconds.", kSlowFor);
        hint  = L"M";
        return true;
    case kBtnDropAll:
        title = L"Show all the balls";
        about = L"Goes back from the ball up close to all eight.";
        hint  = L"Esc";
        return true;
    default: return false;
    }
}


}  // namespace dpapp
