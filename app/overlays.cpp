// app/overlays.cpp - 2D overlays on the 3D view.
#include "app.hpp"

namespace dpapp {

// ---- 2D overlays on the 3D view -------------------------------------------------------------------------
void App::drawCanvas() {
    beginLayer(overlayLayer_, canvas_);  // kept while the view and the labels stay as they are
    if (dropOpen_) {
        drawDropInfo();
    } else if (benchOpen_) {
        drawBenchInfo();
    } else {
        drawCursor3D();
        drawCanvasInfo();
    }
    drawGizmo();
    endLayer(overlayLayer_);
}

// Text with a soft shadow, so it reads over the 3D view.
void App::shadowText(const std::wstring& s, const D2D1_RECT_F& r, FontId f, const D2D1_COLOR_F& c) {
    text(s, D2D1::RectF(r.left + 1.0f, r.top + 1.0f, r.right + 1.0f, r.bottom + 1.0f), f, hex(theme::kViewShadow, 0.8f * c.a));
    text(s, r, f, c);
}

// A line of text drawn over the 3D view, kept left of `right` (see wrapText). Returns the height it takes.
float App::infoText(const std::wstring& s, float x, float y, float right, float lineHeight, FontId f,
                    const D2D1_COLOR_F& c) {
    const std::vector<std::wstring> lines = wrapText(s, right - x, f);
    for (const std::wstring& l : lines) {
        shadowText(l, D2D1::RectF(x, y, right, y + lineHeight), f, c);
        y += lineHeight;
    }
    return lineHeight * static_cast<float>(lines.size());
}

// The lines s takes in the given width: it breaks at its "  ·  " separators, or at spaces where one
// part is too long on its own.
std::vector<std::wstring> App::wrapText(const std::wstring& s, float width, FontId f) {
    static const std::wstring kSep = L"  " U_DOT L"  ";
    const float maxWidth = std::max(width, 80.0f);
    auto        fits     = [&](const std::wstring& t) { return textWidth(t, f) <= maxWidth; };
    std::vector<std::wstring> lines;
    std::wstring              line;
    for (size_t start = 0; start <= s.size();) {
        const size_t       at   = s.find(kSep, start);
        const std::wstring part = s.substr(start, at == std::wstring::npos ? std::wstring::npos : at - start);
        start = at == std::wstring::npos ? s.size() + 1 : at + kSep.size();
        if (!line.empty() && fits(line + kSep + part)) {
            line += kSep + part;
            continue;
        }
        if (!line.empty()) lines.push_back(line);
        line = part;
        while (!fits(line)) {  // too long by itself: break it after the last word that fits
            size_t cut = std::wstring::npos;
            for (size_t sp = line.find(L' ', 1); sp != std::wstring::npos && fits(line.substr(0, sp)); sp = line.find(L' ', sp + 1))
                cut = sp;
            size_t next = cut == std::wstring::npos ? cut : line.find_first_not_of(L' ', cut);
            if (cut != std::wstring::npos && next == std::wstring::npos) break;
            if (cut == std::wstring::npos) {  // one word wider than the room: it goes on in the next line, if it can behind a mark within it
                size_t most = 1;
                while (most < line.size() && fits(line.substr(0, most + 1))) ++most;
                const size_t mark = line.find_last_of(L"._/\\:,;-)=", most - 1);
                cut = next = mark != std::wstring::npos && 3 * mark > most ? mark + 1 : most;
            }
            lines.push_back(line.substr(0, cut));
            line.erase(0, next);
        }
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}

// Blender's 3D cursor, at the world origin: a red and white ring with a cross hair.
void App::drawCursor3D() {
    float sx, sy;
    if (!camera_.project({0.0f, 0.0f, 0.0f}, sx, sy)) return;
    const float k = 96.0f / dpi_;
    const float x = canvas_.left + sx * k, y = canvas_.top + sy * k;
    for (int i = 0; i < 4; ++i) {
        const float dx = i == 0 ? 1.0f : i == 1 ? -1.0f : 0.0f, dy = i == 2 ? 1.0f : i == 3 ? -1.0f : 0.0f;
        line(D2D1::Point2F(x + dx * 5.0f, y + dy * 5.0f), D2D1::Point2F(x + dx * 16.0f, y + dy * 16.0f),
             hex(0x000000, 0.75f), 1.0f);
    }
    circle(D2D1::Point2F(x, y), 10.0f, hex(0xFFFFFF), 1.5f);
    circle(D2D1::Point2F(x, y), 10.0f, hex(0xFF2A2A), 1.5f, cursorStroke_);  // red dashes over the white ring
}

D2D1_POINT_2F App::gizmoCentre() const { return D2D1::Point2F(canvas_.right - 64.0f, canvas_.top + 64.0f); }

D2D1_POINT_2F App::gizmoButton(int i) const {
    const D2D1_POINT_2F c = gizmoCentre();
    return D2D1::Point2F(c.x, c.y + kGizmoArea + 24.0f + 34.0f * static_cast<float>(i));
}

void App::gizmoBalls(GizmoBall out[6]) const {
    const D2D1_POINT_2F c = gizmoCentre();
    for (int a = 0; a < 3; ++a) {
        const v3d::V3 e{a == 0 ? 1.0f : 0.0f, a == 1 ? 1.0f : 0.0f, a == 2 ? 1.0f : 0.0f};
        const float   x = v3d::dot(e, camera_.right) * kGizmoR, y = v3d::dot(e, camera_.up) * kGizmoR;
        const float   z = v3d::dot(e, camera_.back);
        out[2 * a]     = {2 * a, c.x + x, c.y - y, z};
        out[2 * a + 1] = {2 * a + 1, c.x - x, c.y + y, -z};
    }
}

int App::hitGizmo(float x, float y) const {
    for (int i = 0; i < kGizmoButtons; ++i) {
        const D2D1_POINT_2F b = gizmoButton(i);
        if (std::hypot(x - b.x, y - b.y) <= kGizmoButton + 1.0f) return 7 + i;
    }
    GizmoBall balls[6];
    gizmoBalls(balls);
    int   best  = -1;
    float bestZ = -2.0f;
    for (const GizmoBall& b : balls) {
        if (std::hypot(x - b.x, y - b.y) <= kGizmoBall + 1.5f && b.z > bestZ) {  // the one in front
            best  = b.item;
            bestZ = b.z;
        }
    }
    if (best >= 0) return best;
    const D2D1_POINT_2F c = gizmoCentre();
    return std::hypot(x - c.x, y - c.y) <= kGizmoArea ? 6 : -1;
}

// The navigation gizmo: the world axes as the view shows them. The positive axes have lettered
// balls; click a ball to look along its axis, drag anywhere on the gizmo to orbit.
void App::drawGizmo() {
    const D2D1_POINT_2F c   = gizmoCentre();
    const int           hot = gizmoPress_ >= 0 ? gizmoPress_ : hoverGizmo_;
    if (hot >= 0 && hot <= 6) disc(c, kGizmoArea, hex(theme::kInk, 0.1f));
    GizmoBall balls[6];
    gizmoBalls(balls);
    std::sort(balls, balls + 6, [](const GizmoBall& a, const GizmoBall& b) { return a.z < b.z; });  // back to front
    static const uint32_t       kColors[3]  = {theme::kAxisX, theme::kAxisY, theme::kAxisZ};
    static const wchar_t* const kLetters[3] = {L"X", L"Y", L"Z"};
    for (const GizmoBall& b : balls) {
        const int           axis = b.item / 2;
        const bool          neg = (b.item & 1) != 0, lit = hot == b.item;
        const D2D1_POINT_2F p   = D2D1::Point2F(b.x, b.y);
        const D2D1_RECT_F   box = D2D1::RectF(p.x - 12.0f, p.y - 10.0f, p.x + 12.0f, p.y + 10.0f);
        const D2D1_COLOR_F  col = hex(kColors[axis]);
        if (!neg) {
            line(c, p, col, 2.0f);
            disc(p, kGizmoBall, lit ? mix(col, hex(0xFFFFFF), 0.4f) : col);
            text(kLetters[axis], box, kFontBadge, hex(0x000000, 0.85f));
        } else {
            disc(p, kGizmoBall - 1.0f, lit ? mix(col, hex(0xFFFFFF), 0.25f) : mix(col, hex(0x303030), 0.6f));
            circle(p, kGizmoBall - 1.0f, col, 1.2f);
            if (lit) text(std::wstring(U_MINUS) + kLetters[axis], box, kFontBadge, hex(0x000000, 0.85f));
        }
    }

    // Below it: zoom (drag), pan (drag), the camera view, perspective / orthographic, focus mode.
    const D2D1_COLOR_F ic = hex(0xE6E6E6);
    for (int i = 0; i < kGizmoButtons; ++i) {
        const D2D1_POINT_2F b   = gizmoButton(i);
        const bool          lit = hot == 7 + i, on = (i == 2 && cameraView_) || (i == 4 && focus_);
        disc(b, kGizmoButton, on ? hex(0x4772B3, lit ? 1.0f : 0.85f) : hex(lit ? 0x6A6A6A : 0x1E1E1E, lit ? 0.85f : 0.55f));
        switch (i) {
        case 0:  // a magnifying glass
            circle(D2D1::Point2F(b.x - 1.5f, b.y - 1.5f), 4.5f, ic, 1.5f);
            line(D2D1::Point2F(b.x + 1.8f, b.y + 1.8f), D2D1::Point2F(b.x + 5.5f, b.y + 5.5f), ic, 2.0f, roundStroke_);
            break;
        case 1:  // arrows in four directions
            line(D2D1::Point2F(b.x - 7.5f, b.y), D2D1::Point2F(b.x + 7.5f, b.y), ic, 1.3f, roundStroke_);
            line(D2D1::Point2F(b.x, b.y - 7.5f), D2D1::Point2F(b.x, b.y + 7.5f), ic, 1.3f, roundStroke_);
            for (int d = 0; d < 4; ++d) {
                const float ux = d == 0 ? 1.0f : d == 1 ? -1.0f : 0.0f, uy = d == 2 ? 1.0f : d == 3 ? -1.0f : 0.0f;
                const D2D1_POINT_2F tip = D2D1::Point2F(b.x + 7.5f * ux, b.y + 7.5f * uy);
                line(tip, D2D1::Point2F(b.x + 4.6f * ux - 2.7f * uy, b.y + 4.6f * uy + 2.7f * ux), ic, 1.3f, roundStroke_);
                line(tip, D2D1::Point2F(b.x + 4.6f * ux + 2.7f * uy, b.y + 4.6f * uy - 2.7f * ux), ic, 1.3f, roundStroke_);
            }
            break;
        case 2: {  // a camera
            fillRound(D2D1::RectF(b.x - 6.5f, b.y - 4.0f, b.x + 2.0f, b.y + 4.0f), 1.5f, ic);
            const D2D1_POINT_2F lens[3] = {D2D1::Point2F(b.x + 1.5f, b.y), D2D1::Point2F(b.x + 6.5f, b.y - 3.5f),
                                           D2D1::Point2F(b.x + 6.5f, b.y + 3.5f)};
            polygon(lens, 3, ic, ic);
            break;
        }
        case 3: {  // a grid: square when orthographic, in perspective otherwise
            const float back = ortho_ ? 5.5f : 3.2f, front = 5.5f;  // half widths of the far and near edges
            for (int j = 0; j < 3; ++j) {
                const float f = 0.5f * static_cast<float>(j);
                const float yy = b.y - 5.5f + 11.0f * f, half = back + (front - back) * f;
                line(D2D1::Point2F(b.x - half, yy), D2D1::Point2F(b.x + half, yy), ic, 1.2f);
                line(D2D1::Point2F(b.x - back + 2.0f * back * f, b.y - 5.5f),
                     D2D1::Point2F(b.x - front + 2.0f * front * f, b.y + 5.5f), ic, 1.2f);
            }
            break;
        }
        default:  // four corners: pointing out to fill the window, in to bring the panel back
            for (int q = 0; q < 4; ++q) {
                const float sx = (q & 1) ? 1.0f : -1.0f, sy = (q & 2) ? 1.0f : -1.0f;
                const float corner = focus_ ? 2.5f : 6.0f;  // how far out the arms meet
                const D2D1_POINT_2F m = D2D1::Point2F(b.x + sx * corner, b.y + sy * corner);
                line(D2D1::Point2F(b.x + sx * 6.0f, b.y + sy * 2.5f), m, ic, 1.4f, roundStroke_);
                line(m, D2D1::Point2F(b.x + sx * 2.5f, b.y + sy * 6.0f), ic, 1.4f, roundStroke_);
            }
            break;
        }
    }
}

// As in Blender's viewport: the view's name, and in an orthographic view the grid's scale (the
// finest grid lines drawn clearly: the grid fades a level in from 6 to 24 pixels per cell).
void App::drawViewName(float x, float& y, float right) {
    std::wstring view = viewName();
    if (ortho_) {
        const float    px   = camera_.pixelSize(view_.dist);  // metres per pixel
        const wchar_t* unit = L"10 Meters";
        if (0.01f / px >= 18.0f) unit = L"Centimeters";
        else if (0.1f / px >= 18.0f) unit = L"10 Centimeters";
        else if (1.0f / px >= 18.0f) unit = L"Meters";
        view += L"   ";
        view += unit;
    }
    shadowText(view, D2D1::RectF(x, y, right, y + 18.0f), kFontBody, hex(theme::kViewText));
    y += 20.0f;
}

// What the trails' colours and the arrows on the balls are, if they are shown.
void App::drawKeys(float x, float& y, float right) {
    if (showTrail_) {  // the trails' speed scale
        y += 4.0f;
        const std::wstring label = L"Trail speed";
        const float        w     = textWidth(label, kFontSmall);
        shadowText(label, D2D1::RectF(x, y, x + w + 4.0f, y + 18.0f), kFontSmall, hex(theme::kViewText));
        const float bx = x + w + 10.0f, bw = 120.0f;
        constexpr int kSteps = 24;
        for (int i = 0; i < kSteps; ++i) {
            float rgb[3];
            speedColor((static_cast<float>(i) + 0.5f) / kSteps, rgb);
            fillRect(D2D1::RectF(bx + bw * i / kSteps, y + 6.0f, bx + bw * (i + 1) / kSteps + 0.5f, y + 12.0f),
                     D2D1::ColorF(rgb[0], rgb[1], rgb[2], 1.0f));
        }
        const std::wstring top = wfmt(L"0 " U_ENDASH L" %g m/s", speedScale(sim_.params().gravity, rig_.S));
        shadowText(top, D2D1::RectF(bx + bw + 8.0f, y, bx + bw + 160.0f, y + 18.0f), kFontSmall, hex(theme::kViewText));
        y += 18.0f;
    }
    if (showForces_) {  // what the arrows are
        y += 4.0f;
        float lx = x;
        struct Key {
            uint32_t       color;
            const wchar_t* label;
        };
        const Key keys[3] = {{theme::kVelocity, L"velocity: where the ball is in 0.1 s"}, {theme::kWeight, L"weight"},
                                    {theme::kPull, L"the arms' pull"}};
        for (const Key& kk : keys) {
            line(D2D1::Point2F(lx, y + 9.0f), D2D1::Point2F(lx + 14.0f, y + 9.0f), hex(kk.color), 2.5f);
            const float w = textWidth(kk.label, kFontSmall);
            shadowText(kk.label, D2D1::RectF(lx + 20.0f, y, lx + 24.0f + w, y + 18.0f), kFontSmall, hex(theme::kViewText));
            lx += 36.0f + w;
        }
        y += 18.0f;
        y += infoText(L"Forces per kilogram of ball, to one scale: the weight is g, and weight and pull add up to the "
                      L"ball's acceleration (but for the air's drag)",
                      x, y, right, 17.0f, kFontSmall,
                      hex(theme::kViewText, 0.85f));
    }
}

void App::drawCanvasInfo() {
    const dp::Params& p = sim_.params();
    const float x = canvas_.left + 16.0f, r = canvas_.right - 140.0f;
    // A long heading ends left of the middle, where the framed pendulum stands upright (in the
    // camera view a little left of it).
    const float column = 0.5f * (canvas_.left + canvas_.right) - 44.0f;
    float y = canvas_.top + 10.0f;
    drawViewName(x, y, r);

    y += infoText(setupName() + (isModified() ? L"  (modified)" : L""), x, y, column, 22.0f, kFontHeading, hex(theme::kText));
    drawKeys(x, y, column);
    if (chaos_ && twinsSeeded_) {
        y += 8.0f;
        drawChaosCard(x + 8.0f, y);
    }
    if (focus_) {  // the panel's clock is hidden: the time here, and how fast it runs when not in real time
        std::wstring clock = wfmt(L"t = %.2f s", sim_.time());
        if (std::fabs(timeScale_ - 1.0) > 1e-6) clock += wfmt(L"  " U_DOT L"  " U_TIMES L"%.2f", timeScale_);
        live_ = true;
        shadowText(clock, D2D1::RectF(x, y + 2.0f, r, y + 20.0f), kFontBody, hex(theme::kViewText));
        live_ = false;
        y += 22.0f;
    }

    // What is simulated, at the bottom left: the pendulum swings up across the top of the view, but
    // never below its lowest point, and its base stands in the middle, left of the line of hints.
    std::wstring blurb;
    if (agentOn_) {  // which policy, and how well it did in training
        blurb = fileNameOf(policyPath_);
        if (!policyLoaded_) {
            blurb += L": no policy loaded";
        } else {
            const rl::TrainingInfo& ti = policy_.info;
            blurb += wfmt(L"  " U_DOT L"  %.2f M steps of PPO training", static_cast<double>(ti.global_step) / 1e6);
            if (ti.eval_success_rate >= 0.0) {
                blurb += wfmt(L"  " U_DOT L"  swung up and balanced in %.0f%% of its tests", 100.0 * ti.eval_success_rate);
                if (ti.eval_time_to_success >= 0.0) blurb += wfmt(L", upright after %.1f s", ti.eval_time_to_success);
            }
            if (policy_.cfg.env.lqr_handover)
                blurb += balancer_ && balancer_->ok() ? L"  " U_DOT L"  an LQR controller balances it near the top"
                                                      : L"  " U_DOT L"  no LQR controller fits this pendulum";
        }
    } else {
        blurb = preset_ >= 0            ? std::wstring(kPresets[preset_].blurb)
                : !setupTitle_.empty() ? setupNote_
                                       : std::wstring(L"The pendulum the PPO policy was trained on: press A to run the policy");
    }

    // The real objects being simulated.
    std::wstring bodies = wfmt(L"Steel balls %.0f mm and %.0f mm across", 2000.0 * p.arm[0].bobRadius, 2000.0 * p.arm[1].bobRadius);
    if (p.arm[0].rodMass <= 0.0 && p.arm[1].rodMass <= 0.0) {
        bodies += L"  " U_DOT L"  weightless rods";
    } else {
        auto rodText = [](const dp::Arm& a) {
            return a.rodMass > 0.0 ? wfmt(L"%.1f mm", a.rodDiameter * 1000.0) : std::wstring(L"weightless");
        };
        bodies += L"  " U_DOT L"  aluminium rods " + rodText(p.arm[0]) + L" and " + rodText(p.arm[1]) + L" thick";
    }
    std::wstring env = wfmt(L"g = %.2f m/s" U_SQ, p.gravity);
    env += p.airDensity > 0.0 ? wfmt(L"  " U_DOT L"  air " U_RHO L" = %.3f kg/m" U_CUBE, p.airDensity)
                              : std::wstring(L"  " U_DOT L"  vacuum");
    env += p.jointFriction > 0.0 ? wfmt(L"  " U_DOT L"  bearing friction %.2f mN" U_DOT L"m" U_DOT L"s", p.jointFriction * 1000.0)
                                 : std::wstring(L"  " U_DOT L"  frictionless bearings");
    if (agentActive()) {
        const rl::EnvConfig& ec = policy_.cfg.env;
        const double         hz = 1.0 / ec.control_dt;
        switch (ec.actuation) {
        case rl::Actuation::Both:
            env += wfmt(L"  " U_DOT L"  motors %.3g / %.3g N" U_DOT L"m at %.0f Hz", ec.torque1, ec.torque2, hz);
            break;
        case rl::Actuation::Shoulder: env += wfmt(L"  " U_DOT L"  shoulder motor %.3g N" U_DOT L"m at %.0f Hz", ec.torque1, hz); break;
        case rl::Actuation::Elbow:    env += wfmt(L"  " U_DOT L"  elbow motor %.3g N" U_DOT L"m at %.0f Hz", ec.torque2, hz); break;
        }
    }
    const std::wstring hint =
        std::wstring(agentOn_ ? L"Drag a ball to throw it off balance" : L"Drag a ball to move it, let go while moving to throw it") +
        L"  " U_DOT L"  drag elsewhere to orbit, Shift+drag to pan, wheel to zoom" + (focus_ ? L"  " U_DOT L"  Tab shows the panel" : L"") +
        L"  " U_DOT L"  H help";
    {
        const float right = canvas_.left + 0.34f * (canvas_.right - canvas_.left);  // left of the base
        const float hints = canvas_.right - 16.0f - textWidth(hint, kFontSmallRight);
        const std::vector<std::wstring> lines[3] = {wrapText(blurb, right - x, kFontSmall), wrapText(bodies, right - x, kFontSmall),
                                                    wrapText(env, right - x, kFontSmall)};
        const uint32_t colors[3] = {theme::kViewText1, theme::kViewText2, theme::kViewText2};
        // On the row of hints if they leave room, else above them; a little space after the blurb.
        float yb = canvas_.bottom - (right + 24.0f <= hints ? 9.0f : 31.0f) - 2.0f;
        for (const std::vector<std::wstring>& l : lines) yb -= 18.0f * static_cast<float>(l.size());
        for (int i = 0; i < 3; ++i) {
            for (const std::wstring& l : lines[i]) {
                shadowText(l, D2D1::RectF(x, yb, right, yb + 18.0f), kFontSmall, hex(colors[i]));
                yb += 18.0f;
            }
            if (i == 0) yb += 2.0f;
        }
    }

    // Status banners.
    if (!renderError_.empty()) {
        drawRenderError(y);
    } else if (sim_.diverged()) {
        drawBanner(L"The numerical integration blew up", L"Use a smaller time step or the RK4 integrator, then press R", theme::kBad, y);
    } else if (agentOn_ && !policyLoaded_) {
        if (policyError_.empty())
            drawBanner(L"No trained policy yet", L"Train one with ppo_train.exe (a few minutes): " + fileNameOf(policyPath_) +
                       L" is picked up here as soon as training saves it", theme::kWarn, y);
        else
            drawBanner(fileNameOf(policyPath_) + L" cannot be used", policyError_, theme::kWarn, y);
    }
    if (!sim_.diverged() && (paused_ || agentActive() || replay_)) {  // a badge left of the gizmo
        uint32_t     color = theme::kWarn;
        std::wstring label = L"PAUSED  " U_DOT L"  Space to resume", brief = L"PAUSED";
        if (replay_) {  // the past: how far back
            const double back = snaps_.back().t - sim_.time();
            if (paused_) {
                brief = wfmt(L"REWOUND %.2f s", back);
                label = brief + L"  " U_DOT L"  Space to replay";
            } else {
                color = theme::kAccent;
                brief = label = wfmt(L"REPLAY  " U_DOT L"  LIVE IN %.1f s", back);
            }
        } else if (!paused_) {
            const bool up = agentUprightSince_ >= 0.0;
            color = up ? theme::kGood : theme::kAccent;
            brief = up ? wfmt(L"UPRIGHT FOR %.1f s", sim_.time() - agentUprightSince_) : lqrOn_ ? L"LQR CATCHING" : L"SWINGING UP";
            label = lqrOn_ && up ? L"LQR  " U_DOT L"  " + brief : brief;
        }
        drawBadge(label, brief, color);
    }

    shadowText(hint, D2D1::RectF(canvas_.left, canvas_.bottom - 28.0f, canvas_.right - 16.0f, canvas_.bottom - 8.0f), kFontSmallRight,
               hex(theme::kViewText2));
}

// The badge left of the gizmo; `brief` when the label would reach the middle, where the pendulum stands upright.
void App::drawBadge(std::wstring label, const std::wstring& brief, uint32_t color) {
    auto width = [&](const std::wstring& s) {
        return std::max(s.size() > 20 ? 236.0f : 176.0f, textWidth(s, kFontBadge) + 36.0f);
    };
    const float right = canvas_.right - 134.0f;
    float       w     = width(label);
    if (right - w < 0.5f * (canvas_.left + canvas_.right) + 24.0f) {
        label = brief;
        w     = width(brief);
    }
    drawPill(D2D1::RectF(right - w, canvas_.top + 14.0f, right, canvas_.top + 40.0f), label, color);
}

void App::drawPill(const D2D1_RECT_F& b, const std::wstring& label, uint32_t color) {
    fillRound(b, 13.0f, hex(theme::kChip, 0.8f));
    fillRound(b, 13.0f, hex(color, 0.16f));
    strokeRound(b, 13.0f, hex(color, 0.6f));
    liveText(label, b, kFontBadge, hex(color));  // counts in tenths of a second in a replay or upright
}

void App::drawRenderError(float below) {
    std::wstring why = renderError_.substr(0, renderError_.find_first_of(L"\r\n"));
    if (why.size() > 110) why = why.substr(0, 107) + L"...";
    drawBanner(L"The 3D view could not be started", why, theme::kBad, below);
}

// A message across the top of the canvas.
void App::drawBanner(const std::wstring& title, const std::wstring& detail, uint32_t color, float below) {
    const float w  = std::min(620.0f, canvas_.right - canvas_.left - 40.0f);
    const float cx = (canvas_.left + canvas_.right) * 0.5f, top = std::max(canvas_.top + 124.0f, below + 14.0f);
    const D2D1_RECT_F b = D2D1::RectF(cx - w * 0.5f, top, cx + w * 0.5f, top + 50.0f);
    fillRound(b, 8.0f, hex(theme::kChip, 0.88f));
    fillRound(b, 8.0f, hex(color, 0.16f));
    strokeRound(b, 8.0f, hex(color, 0.6f));
    text(title, D2D1::RectF(b.left, b.top + 5.0f, b.right, b.top + 25.0f), kFontButton, hex(color));
    text(detail, D2D1::RectF(b.left, b.top + 25.0f, b.right, b.bottom - 5.0f), kFontSmallCenter, hex(theme::kText));
}


}  // namespace dpapp
