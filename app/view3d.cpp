// app/view3d.cpp - the 3D view: navigation and drawing.
#include "app.hpp"

namespace dpapp {

// ---- 3D view: navigation -------------------------------------------------------------------------------
// Blender's turntable navigation: the view orbits a target point and keeps the world's Z axis up.
// The axis views (numpad 1, 3, 7 or the gizmo) switch to an orthographic projection, and orbiting
// away from one switches back (auto perspective). Views change smoothly (smooth view).
v3d::Camera App::cameraFor(const View& v) const {
    const float s = dpi_ / 96.0f;
    const int   w = std::max(1, static_cast<int>(std::lround((canvas_.right - canvas_.left) * s)));
    const int   h = std::max(1, static_cast<int>(std::lround((canvas_.bottom - canvas_.top) * s)));
    v3d::Camera c;
    c.yaw    = v.yaw;
    c.pitch  = v.pitch;
    c.dist   = v.dist;
    c.target = v.target;
    c.ortho  = ortho_;
    // A 50 mm lens on a 36 mm sensor across the wider side, as in Blender's viewport.
    const float aspect = static_cast<float>(w) / static_cast<float>(h), t = 18.0f / 50.0f;
    c.fovY = 2.0f * std::atan(aspect >= 1.0f ? t / aspect : t);
    c.update(w, h);
    return c;
}

bool App::sameView(const View& a, const View& b) {
    return a.yaw == b.yaw && a.pitch == b.pitch && a.dist == b.dist && a.target.x == b.target.x &&
           a.target.y == b.target.y && a.target.z == b.target.z;
}

bool App::viewMoving() const { return !sameView(view_, viewGoal_); }

// Sets the goal view's distance and target so that the rig, and everywhere the arms can get with the
// energy the view is framed for, are as large as they fit in the canvas, in its middle. In a close-up
// of the pendulum balancing, and while the view follows it in agent mode, the top of the post stands
// in for the rest of the rig.
void App::frameGoal() {
    const float W = canvas_.right - canvas_.left, Hc = canvas_.bottom - canvas_.top;
    if (W < 40.0f || Hc < 40.0f) return;
    View probe   = viewGoal_;
    probe.dist   = 1.0f;
    probe.target = {};
    const v3d::Camera c = cameraFor(probe);

    v3d::V3 pts[2 * kRigFramePoints];
    int     n = dropOpen_ ? dropFramePoints(pts) : rigFramePoints(rig_, reach_, closeUp_ || track_, pts);
    if (track_ && !dropOpen_) {
        // Following the pendulum, the view is no closer than the close-up: the close-up's room, moved
        // to the middle of the pendulum's, has to fit as well.
        const int m = rigFramePoints(rig_, upright_, true, pts + n);
        auto centre = [](const v3d::V3* q, int count) {
            v3d::V3 lo = q[0], hi = q[0];
            for (int i = 1; i < count; ++i) {
                lo = {std::min(lo.x, q[i].x), std::min(lo.y, q[i].y), std::min(lo.z, q[i].z)};
                hi = {std::max(hi.x, q[i].x), std::max(hi.y, q[i].y), std::max(hi.z, q[i].z)};
            }
            return (lo + hi) * 0.5f;
        };
        const v3d::V3 shift = centre(pts, n) - centre(pts + n, m);
        for (int i = n; i < n + m; ++i) pts[i] = pts[i] + shift;
        n += m;
    }
    v3d::V3 mid;
    for (int i = 0; i < n; ++i) mid = mid + pts[i];
    mid = mid * (1.0f / static_cast<float>(n));
    float px[2 * kRigFramePoints], py[2 * kRigFramePoints], pz[2 * kRigFramePoints];
    for (int i = 0; i < n; ++i) {
        const v3d::V3 d = pts[i] - mid;
        px[i] = v3d::dot(d, c.right);
        py[i] = v3d::dot(d, c.up);
        pz[i] = v3d::dot(d, c.back);
    }
    // The part of the canvas to fill, in normalised device coordinates (-1 .. 1, y up). The top of
    // the reach comes up beside the view's name and the set-up's, at the top left (drawCanvasInfo).
    // At the bottom is the line of hints. At the sides, room for the gizmo's column at the right and a
    // little on the left, shared out evenly so that the rig stands in the middle (the gizmo is at the
    // top, and where the room at the sides limits the size, as in the top view, the rig's ends are
    // half way down).
    float left = std::min(74.0f, 0.125f * W), right = left;
    float top = std::min(16.0f, 0.04f * Hc), bottom = std::min(30.0f, 0.06f * Hc);
    if (const D2D1_RECT_F scope = scopeRect(); benchOpen_ && scope.right > scope.left)
        left = scope.right - canvas_.left + 10.0f;  // beside the scope
    if (benchOpen_) bottom = std::min(46.0f, 0.11f * Hc);  // the electronics are in front of the stand
    if (dropOpen_) {  // the ruler's figures at the left, the gizmo at the right, the balls' names at the bottom
        left   = std::min(76.0f, 0.12f * W);
        right  = std::min(104.0f, 0.12f * W);
        top    = std::min(80.0f, 0.14f * Hc);
        bottom = std::min(72.0f, 0.14f * Hc);
    }
    const float x0 = -1.0f + 2.0f * left / W, x1 = 1.0f - 2.0f * right / W;
    const float y0 = -1.0f + 2.0f * bottom / Hc, y1 = 1.0f - 2.0f * top / Hc;

    // From distance d, with the target moved by (sx, sy) across the view, point i shows at
    //   ((px - sx) / (k tanX), (py - sy) / (k tanY)),  k = d - pz  (orthographic: k = d).
    float sx = 0.0f, sy = 0.0f;
    auto  fits = [&](float d) {
        sx = sy = 0.0f;
        for (int pass = 0;; ++pass) {
            float lx = 1e30f, hx = -1e30f, ly = 1e30f, hy = -1e30f;
            for (int i = 0; i < n; ++i) {
                const float k = ortho_ ? d : d - pz[i];
                if (k < 0.05f * d) return false;  // the point would be beside or behind the eye
                const float x = (px[i] - sx) / (k * c.tanX), y = (py[i] - sy) / (k * c.tanY);
                lx = std::min(lx, x);
                hx = std::max(hx, x);
                ly = std::min(ly, y);
                hy = std::max(hy, y);
            }
            if (pass == 3) return hx - lx <= x1 - x0 && hy - ly <= y1 - y0;
            sx += 0.5f * ((lx + hx) - (x0 + x1)) * d * c.tanX;  // centre the picture in the free part
            sy += 0.5f * ((ly + hy) - (y0 + y1)) * d * c.tanY;
        }
    };
    float lo = 0.0f, hi = 1.0f;
    for (int i = 0; i < 40 && !fits(hi); ++i) hi *= 2.0f;
    for (int i = 0; i < 32; ++i) {
        const float m = 0.5f * (lo + hi);
        if (fits(m)) hi = m;
        else lo = m;
    }
    fits(hi);
    viewGoal_.dist   = hi;
    viewGoal_.target = mid + c.right * sx + c.up * sy;
}

// Home: shows the whole rig again, and keeps it in view as it changes size.
void App::frameAll() {
    autoFrame_ = true;
    pushIn_    = false;
    frameGoal();
}

// The view the program starts with (numpad 0): the rig from the front, a little to the right and above.
// The balls of the ball drop fall side by side, so they are seen straight from the front.
void App::cameraView() {
    const float yaw = dropOpen_ ? 0.0f : benchOpen_ ? kBenchYaw : kCameraYaw;
    viewGoal_.yaw   = view_.yaw + static_cast<float>(std::remainder(yaw - view_.yaw, dp::kTwoPi));
    viewGoal_.pitch = dropOpen_ ? kDropPitch : kCameraPitch;
    cameraView_ = true;
    axisView_   = 0;
    ortho_      = false;
    autoOrtho_  = false;
    frameAll();
}

// Looks along an axis: 1 right, 2 left, 3 back, 4 front, 5 top, 6 bottom (the gizmo's items + 1).
void App::snapView(int v) {
    static const float kYaw[6]   = {0.5f * v3d::kPiF, -0.5f * v3d::kPiF, v3d::kPiF, 0.0f, 0.0f, 0.0f};
    static const float kPitch[6] = {0.0f, 0.0f, 0.0f, 0.0f, 0.5f * v3d::kPiF, -0.5f * v3d::kPiF};
    viewGoal_.yaw   = view_.yaw + static_cast<float>(std::remainder(kYaw[v - 1] - view_.yaw, dp::kTwoPi));
    viewGoal_.pitch = kPitch[v - 1];
    axisView_   = v;
    cameraView_ = false;
    if (!ortho_) {
        ortho_     = true;
        autoOrtho_ = true;
    }
    if (autoFrame_) frameGoal();
}

// How far down the view can turn. Under the asphalt of the ball drop there would be nothing to see (from the bottom
// view, it turns back up).
float App::lowestPitch() const { return dropOpen_ ? std::min(viewGoal_.pitch, 0.0f) : -0.5f * v3d::kPiF; }

// Orbits with the mouse: the world turns with it, 0.4 degrees per DIP, like Blender's turntable.
void App::orbit(float dx, float dy) {
    const float k = 0.4f * v3d::kPiF / 180.0f;
    view_.yaw  -= dx * k;
    view_.pitch = std::clamp(view_.pitch + dy * k, lowestPitch(), 0.5f * v3d::kPiF);
    viewGoal_.yaw   = view_.yaw;
    viewGoal_.pitch = view_.pitch;
    axisView_   = 0;
    cameraView_ = false;
    if (autoOrtho_) {
        ortho_     = false;
        autoOrtho_ = false;
    }
}

// Orbits by a step (numpad 2, 4, 6, 8), smoothly.
void App::orbitStep(float yaw, float pitch) {
    viewGoal_.yaw  += yaw;
    viewGoal_.pitch = std::clamp(viewGoal_.pitch + pitch, lowestPitch(), 0.5f * v3d::kPiF);
    axisView_   = 0;
    cameraView_ = false;
    if (autoOrtho_) {
        ortho_     = false;
        autoOrtho_ = false;
    }
}

// Pans with the mouse: the world moves with it.
void App::pan(float dx, float dy) {
    const v3d::Camera c = cameraFor(view_);
    const float       w = c.pixelSize(view_.dist) * dpi_ / 96.0f;  // metres per DIP at the target
    view_.target     = view_.target - c.right * (dx * w) + c.up * (dy * w);
    viewGoal_.target = view_.target;
    autoFrame_  = false;
    cameraView_ = false;
}

// Zooms towards the target: smoothly for the wheel and the keys, at once when dragging.
void App::zoomBy(float factor, bool smooth) {
    if (smooth) {
        viewGoal_.dist = std::clamp(viewGoal_.dist * factor, 0.02f, 500.0f);
    } else {
        view_.dist     = std::clamp(view_.dist * factor, 0.02f, 500.0f);
        viewGoal_.dist = view_.dist;
    }
    autoFrame_  = false;
    cameraView_ = false;
}

void App::setOrtho(bool on) {
    ortho_      = on;
    autoOrtho_  = false;
    cameraView_ = cameraView_ && !on;
    if (autoFrame_) frameGoal();
}

std::wstring App::viewName() const {
    static const wchar_t* const kNames[7] = {L"User", L"Right", L"Left", L"Back", L"Front", L"Top", L"Bottom"};
    return std::wstring(cameraView_ ? L"Camera" : kNames[axisView_]) + (ortho_ ? L" Orthographic" : L" Perspective");
}

// Eases the view towards its goal, and frames the rig again when it changes size or energy.
void App::updateCamera(double dt) {
    if (dropOpen_) return dropCamera(dt);
    const dp::Params& p = sim_.params();
    rig_ = rigFor(p, benchOpen_ ? benchRoom() : 0.0f);
    // The energy the view is framed for. Without motors the pendulum can only lose energy, so the view
    // is framed for what it has when it is started, thrown or changed, and stays put as it slows down
    // (it widens if the integrator's error adds energy). It stays as it is while a ball is held. The
    // agent's motors can take the pendulum anywhere.
    const double e = sim_.energy().total();
    if (agentOn_ || benchOpen_ || !std::isfinite(e)) {
        frameEnergy_ = std::numeric_limits<double>::infinity();
    } else if (dragBall_ == 0 && (frameEnergyNew_ || e > frameEnergy_ * 1.002 + 1e-6)) {
        frameEnergy_    = e;
        frameEnergyNew_ = false;
    }
    // Balanced upright, the pendulum needs only the top of that room: once the agent has held it there
    // for kCloseUpAfter, the view closes in on it (slowly, below). It pulls back as soon as the
    // pendulum leaves upright or moves fast, as when it is thrown or reset, but not for a nudge the
    // agent takes in its stride. While a ball is held, the view stays as it is.
    const bool wasCloseUp = closeUp_;
    if (dragBall_ == 0) {
        const dp::State& st     = sim_.state();
        const bool       steady = agentActive() && rl::is_upright(policy_.cfg.env, st) &&
                                  std::fabs(st.w1) <= kCloseUpSpin && std::fabs(st.w2) <= kCloseUpSpin;
        closeUp_ = steady && (closeUp_ || (agentUprightSince_ >= 0.0 && sim_.time() - agentUprightSince_ >= kCloseUpAfter));
        // Until then (swinging up, or thrown off balance), the view follows the pendulum (trackPoses).
        track_ = agentActive() && autoFrame_ && !closeUp_;
    }
    const float key[18] = {rig_.S, rig_.H, rig_.y2, rig_.r1, rig_.r2, rig_.baseHalf.x, rig_.baseHalf.y,
                           canvas_.right - canvas_.left, canvas_.bottom - canvas_.top,
                           static_cast<float>(p.arm[0].length), static_cast<float>(p.arm[0].bobMass),
                           static_cast<float>(p.arm[1].bobMass), static_cast<float>(p.arm[0].rodMass),
                           static_cast<float>(p.arm[1].rodMass), static_cast<float>(p.gravity),
                           static_cast<float>(frameEnergy_), closeUp_ ? 1.0f : 0.0f, track_ ? 1.0f : 0.0f};
    const bool changed = !std::equal(key, key + 18, frameKey_);
    std::copy(key, key + 18, frameKey_);
    if (changed) {
        upright_ = uprightOutline(p, rig_, kCloseUpTilt);
        reach_   = closeUp_ ? upright_ : reachOutline(p, rig_, frameEnergy_);
    }
    bool refit = changed;
    if (track_ && dragBall_ == 0 && (changed || sim_.time() != trackTime_)) {  // it has moved on
        trackTime_ = sim_.time();
        trackPoses();
        refit = true;
    }
    if (!viewReady_) {  // the first frame: the camera view
        cameraView();
        view_      = viewGoal_;
        viewReady_ = true;
    } else if (refit && autoFrame_) {
        frameGoal();
        if (closeUp_ && !wasCloseUp) {
            pushIn_   = true;
            pushGoal_ = viewGoal_;
        }
    }
    easeView(dt);
}

void App::easeView(double dt) {
    if (dt <= 0.0) return;
    // The view eases towards its goal as Blender's smooth view does, in about a quarter of a second;
    // closing in on the balancing pendulum takes it a little over a second. Following the pendulum, it
    // widens as fast but closes in as slowly, so that it does not pump in and out.
    if (pushIn_ && (!sameView(viewGoal_, pushGoal_) || !viewMoving())) pushIn_ = false;
    const float fast = static_cast<float>(1.0 - std::exp(-dt * 12.0)), slow = static_cast<float>(1.0 - std::exp(-dt * 3.0));
    const float k    = pushIn_ ? slow : fast;
    auto        ease = [k](float& a, float b, float eps) { a = std::fabs(b - a) <= eps ? b : a + (b - a) * k; };
    ease(view_.yaw, viewGoal_.yaw, 1e-4f);
    ease(view_.pitch, viewGoal_.pitch, 1e-4f);
    const float ld = std::log(view_.dist), lg = std::log(viewGoal_.dist);  // zoom at an even pace
    const float kd = pushIn_ || (track_ && lg < ld) ? slow : fast;
    view_.dist = std::fabs(lg - ld) <= 1e-4f ? viewGoal_.dist : std::exp(ld + (lg - ld) * kd);
    const float eps = 1e-4f * view_.dist;
    ease(view_.target.x, viewGoal_.target.x, eps);
    ease(view_.target.y, viewGoal_.target.y, eps);
    ease(view_.target.z, viewGoal_.target.z, eps);
}

// ---- 3D view: drawing ------------------------------------------------------------------------------------
// The background, and a light above to the front left.
v3d::FrameInputs App::worldLight() const {
    v3d::FrameInputs in;
    in.bgTop          = v3d::srgb(theme::kViewTop);
    in.bgBottom       = v3d::srgb(theme::kViewBottom);
    in.keyDir         = v3d::normalize({-0.45f, -0.55f, 1.0f});
    in.keyIntensity   = 0.85f;
    in.shadowStrength = 0.45f;
    return in;
}

// The floor grid, with Blender's red X and green Y axis lines. In an axis view the grid lies in
// the view's plane instead, behind everything.
void App::worldGrid(v3d::FrameInputs& in) const {
    const v3d::V3 X{1.0f, 0.0f, 0.0f}, Y{0.0f, 1.0f, 0.0f}, Z{0.0f, 0.0f, 1.0f};
    in.grid.u      = X;
    in.grid.v      = Y;
    in.grid.uColor = v3d::rgba(theme::kAxisX, 0.85f);
    in.grid.vColor = v3d::rgba(theme::kAxisY, 0.85f);
    if (ortho_ && axisView_ > 0 && !viewMoving()) {
        in.grid.background = true;
        const int axis = (axisView_ - 1) / 2;  // the axis looked along
        if (axis == 0) {
            in.grid.u      = Y;
            in.grid.uColor = v3d::rgba(theme::kAxisY, 0.85f);
        }
        if (axis != 2) {
            in.grid.v         = Z;
            in.grid.vColor    = v3d::rgba(theme::kAxisZ, 0.85f);
            in.shadowStrength = 0.0f;  // the floor is seen edge on
            in.aoStrength     = 0.0f;
        }
    }
}

// Draws the world straight into the back buffer: the stand, the arms and balls with their outlines,
// the soft shadows of a light above to the front left, the floor grid, the trail and the motors'
// torques.
bool App::drawWorld() {
    camera_ = cameraFor(view_);
    if (!renderer_.ready()) return false;
    using v3d::V3;
    const v3d::Camera&   cam = camera_;
    const float          s   = dpi_ / 96.0f;  // pixels per DIP
    const Rig&           g   = rig_;
    const dp::Kinematics k   = dp::kinematics(sim_.model(), sim_.state());
    const V3 pivot{0.0f, g.y1, g.H};
    const V3 ball1{static_cast<float>(k.joint.x), g.y1, g.H + static_cast<float>(k.joint.y)};
    const V3 hub2{ball1.x, g.y2, ball1.z};  // arm 2 turns here, on the axle out of ball 1
    const V3 ball2{static_cast<float>(k.tip.x), g.y2, g.H + static_cast<float>(k.tip.y)};
    // True sizes, but never thinner on screen than a few DIPs (radius: balls 7, rods 1.5, wires 1).
    auto atLeast = [&](float r, V3 at, float dips) {
        return std::max(r, dips * s * cam.pixelSize(std::max(cam.depthOf(at), 1e-3f)));
    };
    const float rb1 = atLeast(g.r1, ball1, 7.0f), rb2 = atLeast(g.r2, ball2, 7.0f);
    const float rr1 = atLeast(g.rod1, (pivot + ball1) * 0.5f, g.wire1 ? 1.0f : 1.5f);
    const float rr2 = atLeast(g.rod2, (hub2 + ball2) * 0.5f, g.wire2 ? 1.0f : 1.5f);

    // Agent mode: a motor behind the bearing block turns arm 1, one on the elbow axle turns arm 2.
    const rl::EnvConfig* env      = agentActive() ? &policy_.cfg.env : nullptr;
    const bool           shoulder = env && env->torque1 > 0.0, elbow = env && env->torque2 > 0.0;
    const V3 dy1{0.0f, 0.5f * g.hubT, 0.0f}, dy2{0.0f, 0.5f * g.hub2T, 0.0f};
    const V3 bearing{0.0f, g.block.y - g.blockHalf.y, g.H};  // where the shoulder axle leaves the block
    const V3 motor1a{0.0f, g.block.y + g.blockHalf.y, g.H}, motor1b = motor1a + V3{0.0f, 1.6f * g.u, 0.0f};
    const V3 motor2a{ball1.x, g.y1 - 0.8f * g.r1, ball1.z}, motor2b{ball1.x, g.y2 + 0.5f * g.hub2T + 0.08f * g.u, ball1.z};
    const float motor2R = std::min(std::max(1.8f * g.axle2R, 0.32f * g.u), std::max(0.9f * g.r1, 1.5f * g.axle2R));

    v3d::FrameInputs in = worldLight();
    auto caster = [&in](V3 a, V3 b, float r) -> uint32_t {  // a shadow caster, and its bit for the self mask
        if (in.casterCount >= v3d::kMaxCasters) return 0u;
        in.casters[in.casterCount] = {a, b, r};
        return 1u << in.casterCount++;
    };
    const uint32_t cBall1  = caster(ball1, ball1, rb1), cBall2 = caster(ball2, ball2, rb2);
    const uint32_t cRod1   = caster(pivot, ball1, rr1), cRod2 = caster(hub2, ball2, rr2);
    // On the hardware bench its parts cast shadows, and the hubs and axles, which hardly show any, do not.
    const bool     bench  = benchOpen_;
    const uint32_t cHub1  = bench ? 0u : caster(pivot, pivot, 0.85f * g.hubR), cHub2 = bench ? 0u : caster(hub2, hub2, 0.85f * g.hub2R);
    const uint32_t cAxle1 = bench ? 0u : caster(bearing, pivot, g.axleR), cAxle2 = bench ? 0u : caster(ball1, hub2, g.axle2R);
    const uint32_t cPost   = caster({0.0f, g.post.y, g.baseT}, {0.0f, g.post.y, g.H}, 1.1f * g.postHalf.x);
    const uint32_t cBlock  = caster(g.block, g.block, 1.2f * g.blockHalf.x);
    auto cBody = [&](const Body& b) {  // as a capsule along its longest side
        V3    a = b.ax, p = b.ay, q = b.az;
        if (v3d::length(p) > v3d::length(a)) std::swap(a, p);
        if (v3d::length(q) > v3d::length(a)) std::swap(a, q);
        const float r = 0.45f * (v3d::length(p) + v3d::length(q)), len = v3d::length(a);
        const V3    half = a * (std::max(0.0f, len - r) / std::max(len, 1e-6f));
        return caster(b.c - half, b.c + half, r);
    };
    Body           body;
    const uint32_t cMotor1 = shoulder ? caster(motor1a, motor1b, 0.75f * g.u) : bench && motorBody(0, body) ? cBody(body) : 0u;
    const uint32_t cMotor2 = elbow ? caster(motor2a, motor2b, motor2R) : bench && motorBody(1, body) ? cBody(body) : 0u;
    if (bench)
        for (const Body& f : floorBodies()) cBody(f);  // (as many as there is room for)
    in.aoRect[0]  = g.base.x - g.baseHalf.x;  // the base plate darkens the floor around it
    in.aoRect[1]  = g.base.y - g.baseHalf.y;
    in.aoRect[2]  = g.base.x + g.baseHalf.x;
    in.aoRect[3]  = g.base.y + g.baseHalf.y;
    in.aoReach    = 0.05f * g.S + 4.0f * g.u;
    in.aoStrength = 0.35f;
    in.edgeReach    = g.baseT;  // the plate's edge on the floor, and its sides, darken where they meet
    in.edgeStrength = 0.6f;
    in.footRect[0]  = g.post.x - g.postHalf.x;  // and the plate and the post where the post stands
    in.footRect[1]  = g.post.y - g.postHalf.y;
    in.footRect[2]  = g.post.x + g.postHalf.x;
    in.footRect[3]  = g.post.y + g.postHalf.y;
    in.footZ        = g.baseT;
    in.footReach    = 4.0f * g.postHalf.x;
    in.footStrength = 0.6f;
    worldGrid(in);
    if (!renderer_.begin(cam, in)) return false;

    // The materials: polished steel balls, each with a band of its arm's colour painted round it
    // across the rod (the arms swing in the plane the camera faces, so the band shows in every pose,
    // on ball 1 either side of the hub of arm 2; a cap on the free end would turn away with the
    // arm); brushed aluminium rods and hubs; ground steel axles and wires; a stand painted light
    // grey, so the pendulum's shadow shows on it.
    const V3      steel{0.60f, 0.60f, 0.61f}, aluminium{0.91f, 0.92f, 0.92f};  // what the metals reflect
    v3d::Material base, stand, axle, alu, wire, motor, balls[2];
    base.color      = v3d::linear(0x8A8A8A);
    base.roughness  = 0.6f;
    stand.color     = v3d::linear(0xB4B4B4);
    stand.roughness = 0.55f;
    axle.color      = steel;
    axle.metallic   = 1.0f;
    axle.roughness  = 0.15f;
    alu.color       = aluminium;
    alu.metallic    = 1.0f;
    alu.roughness   = 0.4f;
    wire.color      = steel;
    wire.metallic   = 1.0f;
    wire.roughness  = 0.3f;
    motor.color     = v3d::linear(0x30343A);
    motor.metallic  = 0.3f;
    motor.roughness = 0.55f;
    for (int b = 0; b < 2; ++b) {
        balls[b].color          = steel;
        balls[b].metallic       = 1.0f;
        balls[b].roughness      = 0.08f;
        balls[b].paintFrom      = -0.32f;  // the band: 19 degrees either side of the ball's equator
        balls[b].paintTo        = 0.32f;
        balls[b].paintColor     = v3d::linear(b == 0 ? theme::kArm1 : theme::kArm2);
        balls[b].paintRoughness = 0.3f;
    }
    balls[0].paintAxis = v3d::normalize(pivot - ball1);
    balls[1].paintAxis = v3d::normalize(hub2 - ball2);

    // Every object has a thin dark outline. The arm being dragged has an orange one, like Blender's
    // active object, and the arm under the mouse a light one.
    const int pulled = grab_.spot.what == Spot::kBall ? grab_.spot.id : 0;  // on the hardware bench
    const int marked = dragBall_ ? dragBall_ : pulled ? pulled : (nav_ == Nav::None ? hoverBall_ : 0);
    auto object = [&](v3d::Mesh m, const v3d::Placement& at, v3d::Material mat, uint32_t self, int arm) {
        mat.selfMask = self;
        renderer_.mesh(m, at, mat);
        if (arm != 0 && arm == marked)
            renderer_.outline(m, at, v3d::rgba(dragBall_ || pulled ? theme::kSelect : 0xDDDDDD, 1.0f), (dragBall_ || pulled ? 2.0f : 1.5f) * s);
        else
            renderer_.outline(m, at, v3d::Rgba{0.06f, 0.06f, 0.06f, 1.0f}, s);
    };
    // the stand
    object(v3d::kBox, v3d::boxAt(g.base, g.baseHalf), base, 0u, 0);
    object(v3d::kBox, v3d::boxAt(g.post, g.postHalf), stand, cPost, 0);
    object(v3d::kBox, v3d::boxAt(g.block, g.blockHalf), stand, cBlock, 0);
    object(v3d::kCylinder, v3d::between(bearing, pivot, g.axleR), axle, cAxle1, 0);
    if (shoulder) object(v3d::kCylinder, v3d::between(motor1a, motor1b, 0.75f * g.u), motor, cMotor1, 0);
    // arm 1, with the axle arm 2 turns on
    object(v3d::kCylinder, v3d::between(pivot - dy1, pivot + dy1, g.hubR), alu, cHub1, 1);
    object(v3d::kCylinder, v3d::between(pivot, ball1, rr1), g.wire1 ? wire : alu, cRod1, 1);
    object(v3d::kSphere, v3d::sphereAt(ball1, rr1), g.wire1 ? wire : alu, cRod1, 1);  // rounded end of a thick bar
    object(v3d::kSphere, v3d::sphereAt(ball1, rb1), balls[0], cBall1, 1);
    object(v3d::kCylinder, v3d::between(ball1, hub2, g.axle2R), axle, cAxle2, 1);
    if (elbow) object(v3d::kCylinder, v3d::between(motor2a, motor2b, motor2R), motor, cMotor2, 1);
    // arm 2
    object(v3d::kCylinder, v3d::between(hub2 - dy2, hub2 + dy2, g.hub2R), alu, cHub2, 2);
    object(v3d::kCylinder, v3d::between(hub2, ball2, rr2), g.wire2 ? wire : alu, cRod2, 2);
    object(v3d::kSphere, v3d::sphereAt(ball2, rr2), g.wire2 ? wire : alu, cRod2, 2);
    object(v3d::kSphere, v3d::sphereAt(ball2, rb2), balls[1], cBall2, 2);

    if (bench) {
        drawBenchBodies(cMotor1, cMotor2);
        drawCables(cPost | cBlock | cRod1 | cMotor1 | cMotor2);
    }

    // The motors' torques, as arcs around the bearings, in front of the arms they turn.
    if (bench) {
        const dp::State& st = sim_.state();
        for (int j = 0; j < 2; ++j) {
            const hw::Axis& a = benchRig_.axis[j];
            if (!a.mounted) continue;
            const double most     = std::max(a.type == hw::tStepper ? a.Kt * std::sqrt(2.0) * a.own : a.Kt * std::min(a.peak, a.own), 1e-6);
            const float  ballDips = rb1 / (s * cam.pixelSize(std::max(cam.depthOf(ball1), 1e-3f)));
            if (j == 0) queueTorque(pivot - V3{0.0f, g.e1 + 0.15f * g.u, 0.0f}, 26.0f, st.th1 + kPi, hwState_.a[0].torque / most, theme::kArm1);
            else queueTorque(hub2 - V3{0.0f, g.e2 + 0.15f * g.u, 0.0f}, ballDips + 14.0f, st.th2 + kPi, hwState_.a[1].torque / most, theme::kArm2);
        }
    }
    if (env) {
        const dp::Drive& d  = sim_.drive();
        const dp::State& st = sim_.state();
        if (shoulder)
            queueTorque(pivot - V3{0.0f, g.e1 + 0.15f * g.u, 0.0f}, 26.0f, st.th1 + kPi, d.shoulder / env->torque1,
                        theme::kArm1);
        if (elbow) {
            const float ballDips = rb1 / (s * cam.pixelSize(std::max(cam.depthOf(ball1), 1e-3f)));
            queueTorque(hub2 - V3{0.0f, g.e2 + 0.15f * g.u, 0.0f}, ballDips + 14.0f, st.th2 + kPi, d.elbow / env->torque2,
                        theme::kArm2);
        }
    }

    // Arrows on the balls: velocity, weight and the pull of the arms. Not while a ball is dragged:
    // the mouse moves it then, not the forces.
    if (showForces_ && dragBall_ == 0 && !sim_.diverged()) {
        const dp::State&  st  = sim_.state();
        const dp::State   dot = dp::rates(sim_.model(), st);  // with the motors' torques, friction and drag
        const dp::Params& pp  = sim_.params();
        const double L1 = pp.arm[0].length, L2 = pp.arm[1].length;
        const double s1 = std::sin(st.th1), c1 = std::cos(st.th1), s2 = std::sin(st.th2), c2 = std::cos(st.th2);
        // Each ball's acceleration (it is at its arm's end), and its velocity.
        const double ax1 = L1 * (dot.w1 * c1 - st.w1 * st.w1 * s1), az1 = L1 * (dot.w1 * s1 + st.w1 * st.w1 * c1);
        const double ax2 = ax1 + L2 * (dot.w2 * c2 - st.w2 * st.w2 * s2);
        const double az2 = az1 + L2 * (dot.w2 * s2 + st.w2 * st.w2 * c2);
        const double vx[2] = {k.jointVel.x, k.tipVel.x}, vz[2] = {k.jointVel.y, k.tipVel.y};
        const double ax[2] = {ax1, ax2}, az[2] = {az1, az2};
        // The forces per kilogram of ball, to one scale: the weight is 0.18 of the pendulum's reach
        // long. Velocity: how far the ball goes in 0.1 s. The arms' pull is what is left of m a
        // after the weight and the air's drag: along the rod it is the rod's tension; it pushes
        // sideways too when the rods have mass, the bearings have friction or the motors drive.
        const double grav  = pp.gravity;
        const float  perMs = static_cast<float>(0.18 * g.S / std::max(grav, 1e-6));  // metres of arrow per m/s^2
        const float  cap   = 1.2f * g.S;
        const V3     from[2] = {ball1, ball2};
        auto vec = [cap](double x, double z, float scale) {
            const V3    v{static_cast<float>(x) * scale, 0.0f, static_cast<float>(z) * scale};
            const float len = v3d::length(v);
            return len > cap ? v * (cap / len) : v;
        };
        for (int b = 0; b < 2; ++b) {
            const double mass = pp.arm[b].bobMass, rad = pp.arm[b].bobRadius;
            const double kd   = pp.airDensity > 0.0 && rad > 0.0 ? 0.5 * pp.airDensity * pp.sphereDragCoef * kPi * rad * rad : 0.0;
            const double sp   = std::hypot(vx[b], vz[b]);
            const double px   = ax[b] + kd * sp * vx[b] / mass, pz = az[b] + kd * sp * vz[b] / mass + grav;  // pull / m
            queueArrow(from[b], vec(px, pz, perMs), theme::kPull);
            queueArrow(from[b], vec(0.0, -grav, perMs), theme::kWeight);
            queueArrow(from[b], vec(vx[b], vz[b], 0.1f), theme::kVelocity);
        }
    }

    // The paths of both balls, coloured by speed (one scale for both, see speedScale) and fading
    // and thinning with age (up to the moment shown: a replay has more).
    if (showTrail_ && trail_.size() >= 2) {
        const double now   = sim_.time();
        const float  L1    = static_cast<float>(sim_.params().arm[0].length);  // the trail starts again when it changes
        const float  vTop  = static_cast<float>(speedScale(sim_.params().gravity, g.S));
        const size_t first = countUpTo(trail_, std::max(now - kTrailSeconds, trailFrom_)), end = countUpTo(trail_, now);
        for (int b = 0; b < 2; ++b) {
            trailPoints_.clear();
            for (size_t i = first; i < end; ++i) {
                const TrailPoint& q     = trail_[i];
                const float       fresh = static_cast<float>(std::clamp(1.0 - (now - q.t) / kTrailSeconds, 0.0, 1.0));
                if (fresh <= 0.0f) continue;
                float rgb[3];
                speedColor((b == 0 ? q.v1 : q.v2) / vTop, rgb);
                const V3 at = b == 0 ? V3{L1 * std::sin(q.th1), g.y1, g.H - L1 * std::cos(q.th1)} : V3{q.x, g.y2, g.H + q.y};
                trailPoints_.push_back({at, {rgb[0], rgb[1], rgb[2], 0.95f * fresh * fresh}, (0.75f + 2.25f * fresh) * s});
            }
            renderer_.polyline(trailPoints_.data(), trailPoints_.size(), false);
        }
    }

    // Faintly, how far the balls can reach: the circle ball 1 moves on, and the one ball 2 reaches with
    // the arms in line, each as far round as the pendulum's energy takes it. They go all the way round
    // when it can go over the top, and in agent mode and on the hardware bench, where the motors can take it anywhere.
    const dp::Params& p        = sim_.params();
    const EnergyShape es       = energyShape(p);
    const double      energy   = agentOn_ || benchOpen_ ? std::numeric_limits<double>::infinity() : sim_.energy().total();
    const double      limit[2] = {swingLimit(energy, es.a1), swingLimit(energy, es.a1 + es.a2)};
    const float       reach[2] = {static_cast<float>(p.arm[0].length), g.S}, plane[2] = {g.y1, g.y2};
    for (int r = 0; r < 2; ++r) {
        const bool  whole = limit[r] >= kPi;
        const float span  = whole ? 2.0f * v3d::kPiF : 2.0f * static_cast<float>(limit[r]);
        if (span < 0.02f) continue;  // hanging still
        const int n = whole ? 96 : 1 + static_cast<int>(std::ceil(span * 96.0f / (2.0f * v3d::kPiF)));
        arcPoints_.resize(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) {
            const float a = whole ? span * static_cast<float>(i) / static_cast<float>(n)
                                  : span * (static_cast<float>(i) / static_cast<float>(n - 1) - 0.5f);
            arcPoints_[static_cast<size_t>(i)] = {reach[r] * std::sin(a), plane[r], g.H - reach[r] * std::cos(a)};
        }
        renderer_.polyline(arcPoints_.data(), static_cast<size_t>(n), v3d::Rgba{1.0f, 1.0f, 1.0f, r == 0 ? 0.10f : 0.14f}, s,
                           whole);
    }

    // Chaos: each copy's colour, and how much of it shows: none while it is within 1.5 pixels of the
    // pendulum, all of it from 8 pixels apart, so the copies peel away from it as they part.
    static const uint32_t kTwinColors[kTwins] = {0xFF6B6B, 0xFFA94D, 0xFFD43B, 0x69DB7C, 0x38D9A9, 0x4DABF7, 0x9775FA, 0xF783AC};
    auto apart = [&](V3 from, V3 to) {
        float px, py, qx, qy;
        if (!cam.project(from, px, py) || !cam.project(to, qx, qy)) return 0.0f;
        const float d = std::hypot(px - qx, py - qy) / s;  // DIPs
        const float u = std::clamp((d - 1.5f) / 6.5f, 0.0f, 1.0f);
        return u * u * (3.0f - 2.0f * u);
    };
    if (chaos_) {
        syncTwins();
        for (int tw = 0; tw < kTwins; ++tw) {  // ball 2's last 1.5 s, fading with age
            const std::vector<TwinPoint>& tr = twinTrail_[tw];
            if (!twinOk_[tw] || tr.size() < 2) continue;
            const dp::Kinematics q  = dp::kinematics(sim_.model(), twins_[tw]);
            const float          on = apart(ball2, {static_cast<float>(q.tip.x), g.y2, g.H + static_cast<float>(q.tip.y)});
            if (on <= 0.0f) continue;
            twinLine_.clear();
            const double now = sim_.time();
            for (const TwinPoint& tp : tr) {
                if (tp.t < now - 1.5 || tp.t > now) continue;
                const float age = static_cast<float>((now - tp.t) / 1.5);
                twinLine_.push_back({{tp.x, g.y2, g.H + tp.y}, v3d::rgba(kTwinColors[tw], on * 0.85f * (1.0f - age)), 2.0f * s});
            }
            if (twinLine_.size() >= 2) renderer_.polyline(twinLine_.data(), twinLine_.size(), false);
        }
    }
    renderer_.grid();  // after the solid objects, which hide it
    renderer_.flushLines(true);

    // See-through copies of the arms at earlier moments, last: the scene shows through them. They
    // are lit evenly (the arms' shadows do not fall on them) and cast no shadows themselves.
    const uint32_t armCasters = cBall1 | cBall2 | cRod1 | cRod2 | cHub2 | cAxle2 | cMotor2;
    auto armsAt = [&](double th1, double th2, V3& b1, V3& h2, V3& b2) {
        dp::State st;
        st.th1                 = th1;
        st.th2                 = th2;
        const dp::Kinematics q = dp::kinematics(sim_.model(), st);
        b1 = {static_cast<float>(q.joint.x), g.y1, g.H + static_cast<float>(q.joint.y)};
        h2 = {b1.x, g.y2, b1.z};
        b2 = {static_cast<float>(q.tip.x), g.y2, g.H + static_cast<float>(q.tip.y)};
    };
    auto copyAt = [&](double th1, double th2, float opacity, bool arm1, bool arm2) {
        V3 b1, h2, b2;
        armsAt(th1, th2, b1, h2, b2);
        auto part = [&](v3d::Mesh m, const v3d::Placement& at, v3d::Material mat) {
            mat.selfMask = armCasters;
            renderer_.ghost(m, at, mat, opacity);
        };
        if (arm1) {
            v3d::Material b = balls[0];
            b.paintAxis     = v3d::normalize(pivot - b1);
            part(v3d::kSphere, v3d::sphereAt(b1, rb1), b);
            if (rr1 > 0.6f * rb1) part(v3d::kSphere, v3d::sphereAt(b1, rr1), g.wire1 ? wire : alu);
            part(v3d::kCylinder, v3d::between(pivot, b1, rr1), g.wire1 ? wire : alu);
            part(v3d::kCylinder, v3d::between(b1, h2, g.axle2R), axle);
        }
        if (arm2) {
            v3d::Material b = balls[1];
            b.paintAxis     = v3d::normalize(h2 - b2);
            part(v3d::kSphere, v3d::sphereAt(b2, rb2), b);
            if (rr2 > 0.6f * rb2) part(v3d::kSphere, v3d::sphereAt(b2, rr2), g.wire2 ? wire : alu);
            part(v3d::kCylinder, v3d::between(h2 - dy2, h2 + dy2, g.hub2R), alu);
            part(v3d::kCylinder, v3d::between(h2, b2, rr2), g.wire2 ? wire : alu);
        }
    };
    const double now = sim_.time();
    // Motion blur: while the run plays, copies spread over the last frame's exposure (a 60th of a
    // second, in the simulation's time), fading with age, so a fast ball smears like a photo of it.
    // As many as keep them 1.5 pixels apart (up to 48); none for an arm that moves less than 2 pixels.
    if (motionBlur_ && !paused_ && dragBall_ == 0 && !scrubbing_ && !sim_.diverged()) {
        const double exposure = timeScale_ / 60.0;
        double       a1 = 0.0, a2 = 0.0;
        if (poseAt(now - exposure, a1, a2)) {
            V3 b1, h2, b2;
            armsAt(a1, a2, b1, h2, b2);
            auto pixels = [&](V3 from, V3 to) {
                float px, py, qx, qy;
                if (!cam.project(from, px, py) || !cam.project(to, qx, qy)) return 0.0f;
                return std::hypot(px - qx, py - qy);
            };
            const float d1 = pixels(ball1, b1), d2 = std::max(d1, pixels(ball2, b2));
            const float gap = 1.5f * s;
            const int   n   = d2 < 2.0f * s ? 0 : std::min(48, static_cast<int>(std::ceil(d2 / gap)));
            for (int j = 1; j <= n; ++j) {
                const double t = now - exposure * j / n;
                double       c1, c2;
                if (!poseAt(t, c1, c2)) break;
                copyAt(c1, c2, 0.6f * (1.0f - (static_cast<float>(j) - 0.5f) / static_cast<float>(n)), d1 >= 2.0f * s, true);
            }
        }
    }
    // Ghosts: the arms as they were 0.05, 0.1 ... 0.3 s ago (simulated time), like a stroboscope photo.
    if (showGhosts_) {
        constexpr int    kGhosts  = 6;
        constexpr double kGhostDt = 0.05;
        for (int i = 1; i <= kGhosts; ++i) {
            double c1, c2;
            if (!poseAt(now - kGhostDt * i, c1, c2)) break;
            copyAt(c1, c2, 0.42f * (1.0f - static_cast<float>(i - 1) / kGhosts), true, true);
        }
    }
    if (chaos_) {  // the copies, in their colours, where they are apart from the pendulum
        for (int tw = 0; tw < kTwins; ++tw) {
            if (!twinOk_[tw]) continue;
            V3 b1, h2, b2;
            armsAt(twins_[tw].th1, twins_[tw].th2, b1, h2, b2);
            const float on1 = apart(ball1, b1), on2 = std::max(on1, apart(ball2, b2));
            if (on2 <= 0.0f) continue;
            v3d::Material tint[2] = {balls[0], balls[1]};
            for (v3d::Material& m : tint) {
                m.paintFrom      = -1.01f;  // all over
                m.paintTo        = 1.01f;
                m.paintColor     = v3d::linear(kTwinColors[tw]);
                m.paintRoughness = 0.35f;
                m.selfMask       = armCasters;
            }
            v3d::Material rod = g.wire2 ? wire : alu;
            rod.selfMask      = armCasters;
            if (on1 > 0.0f) {
                renderer_.ghost(v3d::kSphere, v3d::sphereAt(b1, rb1), tint[0], 0.6f * on1);
                v3d::Material rod1 = g.wire1 ? wire : alu;
                rod1.selfMask      = armCasters;
                renderer_.ghost(v3d::kCylinder, v3d::between(pivot, b1, rr1), rod1, 0.45f * on1);
            }
            renderer_.ghost(v3d::kSphere, v3d::sphereAt(b2, rb2), tint[1], 0.6f * on2);
            renderer_.ghost(v3d::kCylinder, v3d::between(h2, b2, rr2), rod, 0.45f * on2);
        }
    }
    renderer_.flushGhosts();
    renderer_.finish(backBuffer_, static_cast<int>(std::lround(canvas_.left * s)), static_cast<int>(std::lround(canvas_.top * s)));
    return true;
}

// A motor's torque: an arc around its bearing that sweeps up to 270 degrees at the motor's limit,
// with an arrowhead the way the torque turns (counter-clockwise seen from the front when positive,
// as angles count). The radius is in DIPs, so it reads the same at any zoom.
void App::queueTorque(v3d::V3 c, float radiusDips, double toward, double u, uint32_t color) {
    u = std::clamp(u, -1.0, 1.0);
    if (std::fabs(u) < 0.02) return;
    const float px = camera_.pixelSize(std::max(camera_.depthOf(c), 1e-3f)) * dpi_ / 96.0f;  // metres per DIP
    const float R  = radiusDips * px;
    auto at = [&](double a) {  // a: angle from straight down, as for the arms
        return c + v3d::V3{R * static_cast<float>(std::sin(a)), 0.0f, -R * static_cast<float>(std::cos(a))};
    };
    const double sweep = 1.5 * kPi * u, a0 = toward - 0.5 * sweep, a1 = toward + 0.5 * sweep;
    const int    n     = 2 + static_cast<int>(std::fabs(sweep) * 12.0);
    arcPoints_.resize(static_cast<size_t>(n) + 1);
    for (int i = 0; i <= n; ++i) arcPoints_[static_cast<size_t>(i)] = at(a0 + (a1 - a0) * i / n);
    const float s = dpi_ / 96.0f;
    renderer_.polyline(arcPoints_.data(), arcPoints_.size(), v3d::Rgba{0.02f, 0.03f, 0.04f, 0.55f}, 5.5f * s, false);
    renderer_.polyline(arcPoints_.data(), arcPoints_.size(), v3d::rgba(color, 0.95f), 2.5f * s, false);
    // The arrowhead: a cone along the arc, pointing the way the motor turns its arm.
    const float   dir = u > 0.0 ? 1.0f : -1.0f;
    const v3d::V3 tangent{dir * static_cast<float>(std::cos(a1)), 0.0f, dir * static_cast<float>(std::sin(a1))};
    const v3d::V3 tail = at(a1);
    v3d::Material m;
    m.color = v3d::linear(color);
    m.unlit = 1.0f;
    renderer_.mesh(v3d::kCone, v3d::between(tail, tail + tangent * (11.0f * px), 6.0f * px), m);
}

// An arrow in the 3D view from `from` along `vec` (world metres), drawn as the torques are: a line
// on a dark backing, and a cone for its head, sized in DIPs. Too short to show: none.
void App::queueArrow(v3d::V3 from, v3d::V3 vec, uint32_t color) {
    const float   len = v3d::length(vec);
    const v3d::V3 tip = from + vec;
    const float   px  = camera_.pixelSize(std::max(camera_.depthOf(tip), 1e-3f)) * dpi_ / 96.0f;  // metres per DIP
    if (len < 4.0f * px) return;
    const v3d::V3 dir      = vec * (1.0f / len);
    const float   head     = std::min(11.0f * px, 0.6f * len);
    const v3d::V3 base     = tip - dir * head;
    const float   s        = dpi_ / 96.0f;
    const v3d::V3 shaft[2] = {from, base};
    renderer_.polyline(shaft, 2, v3d::Rgba{0.02f, 0.03f, 0.04f, 0.55f}, 5.5f * s, false);
    renderer_.polyline(shaft, 2, v3d::rgba(color, 0.95f), 2.5f * s, false);
    v3d::Material m;
    m.color = v3d::linear(color);
    m.unlit = 1.0f;
    renderer_.mesh(v3d::kCone, v3d::between(base, tip, head * 6.0f / 11.0f), m);
}


}  // namespace dpapp
