// app/panel.cpp - the side panel and tooltips.
#include "app.hpp"

namespace dpapp {

// ---- Side panel ------------------------------------------------------------------------------------------
void App::drawSection(const wchar_t* title, float& y) {
    const float L = kPad, R = kPanelWidth - kPad;
    text(title, D2D1::RectF(L, y, R, y + 18.0f), kFontSection, hex(theme::kCaption));
    line(D2D1::Point2F(L, y + 20.5f), D2D1::Point2F(R, y + 20.5f), hex(theme::kLine));
    y += 26.0f;
}

bool App::drawFoldable(int which, const wchar_t* title, float& y) {
    const float L = kPad, R = kPanelWidth - kPad;
    const int   id = kBtnFoldMotion + which;
    buttonRect_[id] = D2D1::RectF(L - 6.0f, y - 3.0f, R + 6.0f, y + 21.0f);
    const bool hot  = hoverButton_ == id;
    if (hot) fillRound(buttonRect_[id], 5.0f, hex(theme::kInk, 0.035f));
    const D2D1_COLOR_F c = hex(hot ? theme::kMuted : theme::kCaption);
    text(title, D2D1::RectF(L, y, R, y + 18.0f), kFontSection, c);
    // A chevron after the title: down when open, right when folded.
    const float cx = L + textWidth(title, kFontSection) + 10.0f, cy = y + 9.5f;
    if (folded_[which]) {
        line(D2D1::Point2F(cx - 1.5f, cy - 3.5f), D2D1::Point2F(cx + 2.0f, cy), c, 1.4f);
        line(D2D1::Point2F(cx + 2.0f, cy), D2D1::Point2F(cx - 1.5f, cy + 3.5f), c, 1.4f);
    } else {
        line(D2D1::Point2F(cx - 3.5f, cy - 1.5f), D2D1::Point2F(cx, cy + 2.0f), c, 1.4f);
        line(D2D1::Point2F(cx, cy + 2.0f), D2D1::Point2F(cx + 3.5f, cy - 1.5f), c, 1.4f);
    }
    line(D2D1::Point2F(L, y + 20.5f), D2D1::Point2F(R, y + 20.5f), hex(theme::kLine));
    y += 26.0f;
    return !folded_[which];
}

void App::drawSlider(int id, float y) {
    const SliderSpec spec = specOf(id);
    const float L = kPad, R = kPanelWidth - kPad;
    const float x0 = L + 122.0f, x1 = R - 96.0f, cy = y + 13.0f;
    sliderRow_[id] = D2D1::RectF(L - 6.0f, y, R + 6.0f, y + 26.0f);
    sliderHit_[id] = D2D1::RectF(x0 - 10.0f, y, x1 + 10.0f, y + 26.0f);
    sliderX0_[id]  = x0;
    sliderX1_[id]  = x1;

    const bool active = activeSlider_ == id, hot = active || hoverSlider_ == id;
    if (hot) fillRound(sliderRow_[id], 6.0f, hex(theme::kInk, 0.035f));
    text(id < kBench0 ? std::wstring(spec.label) : fitted(spec.label, x0 - 14.0f - L, kFontBody), D2D1::RectF(L, y, x0 - 8.0f, y + 26.0f), kFontBody,
         hex(hot ? theme::kText : theme::kMuted));

    const float u  = static_cast<float>(valueToSlider(spec, paramValue(id)));
    const float kx = x0 + (x1 - x0) * u;
    fillRound(D2D1::RectF(x0, cy - 2.0f, x1, cy + 2.0f), 2.0f, hex(theme::kTrack));
    if (kx > x0 + 0.5f) fillRound(D2D1::RectF(x0, cy - 2.0f, kx, cy + 2.0f), 2.0f, hex(theme::kAccent, hot ? 1.0f : 0.8f));
    if (spec.reference >= spec.lo) {  // tick at the real-world reference value
        const float rx = x0 + (x1 - x0) * static_cast<float>(valueToSlider(spec, spec.reference));
        line(D2D1::Point2F(rx, cy + 5.0f), D2D1::Point2F(rx, cy + 10.0f), hex(theme::kMuted), 1.0f);
    }
    const float kr = active ? 8.0f : (hot ? 7.5f : 6.5f);
    disc(D2D1::Point2F(kx, cy), kr, hex(theme::kKnob));
    circle(D2D1::Point2F(kx, cy), kr, hex(theme::kAccent), 2.0f);
    sliderValue_[id] = D2D1::RectF(x1 + 12.0f, y + 2.0f, R + 4.0f, y + 24.0f);
    if (typing_ == id) drawTyping(id);
    else text(paramText(id), D2D1::RectF(x1 + 8.0f, y, R, y + 26.0f), kFontValue, hex(theme::kText));
}

// The box a value is typed in, over the slider's value (live: the caret blinks).
void App::drawTyping(int id) {
    const D2D1_RECT_F b = sliderValue_[id];
    live_ = true;
    fillRound(b, 4.0f, hex(theme::kField));
    strokeRound(b, 4.0f, hex(typedBad_ ? theme::kBad : theme::kAccent), 1.5f);
    const float ux = b.right - 6.0f - textWidth(typedUnitText_, kFontSmall), tx = b.left + 6.0f;
    text(typedUnitText_, D2D1::RectF(ux, b.top, b.right - 6.0f, b.bottom), kFontSmall, hex(theme::kMuted));
    const float tw = typed_.empty() ? 0.0f : textWidth(typed_, kFontKey);
    if (typedAll_ && !typed_.empty()) fillRect(D2D1::RectF(tx - 1.0f, b.top + 4.0f, tx + tw + 1.0f, b.bottom - 4.0f), hex(theme::kAccent, 0.35f));
    if (!typed_.empty()) text(typed_, D2D1::RectF(tx, b.top, ux, b.bottom), kFontKey, hex(theme::kText));
    if (!typedAll_ && std::fmod(nowSeconds() - caretSince_, 1.06) < 0.53) {
        const float cx = tx + (caret_ == 0 ? 0.0f : textWidth(typed_.substr(0, caret_), kFontKey));
        line(D2D1::Point2F(cx + 0.5f, b.top + 5.0f), D2D1::Point2F(cx + 0.5f, b.bottom - 5.0f), hex(theme::kText), 1.2f);
    }
    live_ = false;
}

// A small text button, placed left of `right` (which moves left past it).
void App::drawLink(int id, float& right, float y, const std::wstring& label, bool accent) {
    const float       w = textWidth(label, kFontSmall);
    const D2D1_RECT_F r = D2D1::RectF(right - w - 10.0f, y, right, y + 20.0f);
    buttonRect_[id]     = r;
    const bool hot = hoverButton_ == id, down = pressedButton_ == id && hot;
    if (hot) fillRound(r, 4.0f, hex(theme::kInk, down ? 0.12f : 0.07f));
    text(label, D2D1::RectF(r.left + 5.0f, y + 1.0f, r.right - 5.0f, y + 19.0f), kFontSmall,
         hex(accent ? theme::kAccent : hot ? theme::kText : theme::kMuted));
    right = r.left - 2.0f;
}

void App::drawButton(int id, const D2D1_RECT_F& r, const std::wstring& label, bool active) {
    buttonRect_[id] = r;
    const bool hot = hoverButton_ == id, down = pressedButton_ == id && hot;
    D2D1_COLOR_F fill = hex(down ? theme::kBtnDown : hot ? theme::kBtnHot : theme::kBtnFill);
    D2D1_COLOR_F edge = hex(hot ? theme::kBtnEdgeHot : theme::kBtnEdge);
    if (active) {
        fill = hex(0x1F6FEB, down ? 0.6f : hot ? 1.0f : 0.82f);
        edge = hex(0x388BFD);
    }
    fillRound(r, 6.0f, fill);
    strokeRound(r, 6.0f, edge);
    text(label, r, kFontButton, hex(active ? 0xFFFFFF : hot ? theme::kText : theme::kBtnText));
}

void App::drawPanel() {
    beginLayer(panelLayer_, D2D1::RectF(panel_.left, 0.0f, clientW_, clientH_));  // kept but for its readouts
    fillRect(panel_, hex(theme::kPanel));
    line(D2D1::Point2F(panel_.left + 0.5f, 0.0f), D2D1::Point2F(panel_.left + 0.5f, clientH_), hex(theme::kLine));
    panelScroll_ = std::clamp(panelScroll_, 0.0f, panelMaxScroll());
    dc_->SetTransform(D2D1::Matrix3x2F::Scale(panelScale_, panelScale_) * D2D1::Matrix3x2F::Translation(panel_.left, -panelScroll_));

    const float L = kPad, R = kPanelWidth - kPad;
    float y = 14.0f;

    // Title
    text(dropOpen_ ? L"Ball Drop" : benchOpen_ ? L"Hardware Bench" : L"Double Pendulum", D2D1::RectF(L, y, R, y + 28.0f), kFontTitle,
         hex(theme::kText));
#ifdef DP_REPLAY_CHECK
    liveText(wfmt(L"replay %u / %u missed", static_cast<unsigned>(gReplayChecks), static_cast<unsigned>(gReplayMisses)),
             D2D1::RectF(L, y, R, y + 28.0f), kFontSmallRight, hex(gReplayMisses ? theme::kBad : theme::kGood));
#else
    liveText(animating() ? wfmt(L"%.0f fps", fps_) : std::wstring(L"idle"), D2D1::RectF(L, y, R, y + 28.0f), kFontSmallRight,
             hex(theme::kFaint));
#endif
    y += 27.0f;
    text(L"Real-world physics simulator", D2D1::RectF(L, y, R, y + 16.0f), kFontSmall, hex(theme::kMuted));
    {
        float right = R + 5.0f;
        drawLink(kBtnTextBigger, right, y - 2.0f, L"A+");
        drawLink(kBtnTextSmaller, right, y - 2.0f, L"A" U_MINUS);
        drawLink(kBtnTheme, right, y - 2.0f, theme::light ? L"Dark" : L"Light");
    }
    y += 25.0f;

    if (dropOpen_) drawDropPanel(y);
    else if (benchOpen_) drawBenchPanel(y);
    else drawRunPanel(y);
    float full = y;
    for (int i = 0; i < 3; ++i)
        if (folded_[i] && !dropOpen_ && !benchOpen_) full += foldedH_[i];
    if (std::fabs(y - panelContentH_) > 0.5f || std::fabs(full - panelFullH_) > 0.5f) relayout_ = true;  // (a section folded or opened)
    panelContentH_ = y;
    panelFullH_    = full;

    dc_->SetTransform(D2D1::Matrix3x2F::Identity());
    if (const float most = panelMaxScroll(); most > 0.0f) {  // where the panel is scrolled to
        const float h = std::max(30.0f, clientH_ * clientH_ / (clientH_ + most)), top = (clientH_ - h) * panelScroll_ / most;
        fillRound(D2D1::RectF(clientW_ - 6.0f, top + 2.0f, clientW_ - 2.0f, top + h - 2.0f), 2.0f, hex(theme::kInk, 0.25f));
    }
    endLayer(panelLayer_);
}

// The panel's sections for the pendulum, from y down.
void App::drawRunPanel(float& y) {
    const float L = kPad, R = kPanelWidth - kPad;
    // Status
    {
        const wchar_t* label = L"RUNNING";
        uint32_t       color = theme::kGood;
        if (sim_.diverged()) {
            label = L"UNSTABLE";
            color = theme::kBad;
        } else if (dragBall_) {
            label = L"DRAGGING";
            color = theme::kAccent;
        } else if (paused_) {
            label = L"PAUSED";
            color = theme::kWarn;
        } else if (replay_) {
            label = L"REPLAY";
            color = theme::kAccent;
        } else if (agentOn_) {
            label = policyLoaded_ ? L"AGENT" : L"NO POLICY";
            color = policyLoaded_ ? theme::kPhase : theme::kWarn;
        }
        const D2D1_RECT_F pill = D2D1::RectF(L, y, L + 104.0f, y + 24.0f);
        fillRound(pill, 12.0f, hex(color, 0.13f));
        strokeRound(pill, 12.0f, hex(color, 0.45f));
        disc(D2D1::Point2F(L + 14.0f, y + 12.0f), 3.5f, hex(color));
        text(label, D2D1::RectF(L + 20.0f, y, pill.right - 4.0f, y + 24.0f), kFontBadge, hex(color));
        liveText(wfmt(paused_ ? L"t = %.2f s" : L"t = %.1f s", sim_.time()), D2D1::RectF(pill.right + 14.0f, y, R, y + 24.0f), kFontBody,
                 hex(theme::kText));
        text(wfmt(U_TIMES L"%.2f", timeScale_), D2D1::RectF(L, y, R, y + 24.0f), kFontBodyRight, hex(theme::kMuted));
        y += 34.0f;
    }

    // Motion. While the run plays, values have fewer decimals, so they do not flicker; paused, all of them.
    const dp::State&     s    = sim_.state();
    const dp::Kinematics km   = dp::kinematics(sim_.model(), s);
    const bool           fine = paused_ || dragBall_ != 0 || sim_.diverged();
    auto angle  = [fine](double a) { return fine ? angleText(a) : wfmt(L"%+.0f" U_DEG, wrapAngle(a) * 180.0 / kPi); };
    auto energy = [fine](double j) { return fine ? energyText(j) : energyShort(j); };
    const float c1 = L + 252.0f, c2 = R;  // right edges of the two value columns
    float sectionTop = y + 26.0f;  // where a section's content starts, to measure it
    if (!drawFoldable(0, L"MOTION", y)) {  // folded: the angles, in the arms' colours
        liveText(angle(s.th1), D2D1::RectF(c1 - 92.0f, y - 26.0f, c1, y - 8.0f), kFontValue, hex(theme::kArm1));
        liveText(angle(s.th2), D2D1::RectF(c2 - 92.0f, y - 26.0f, c2, y - 8.0f), kFontValue, hex(theme::kArm2));
    } else {
    text(L"ARM 1", D2D1::RectF(c1 - 92.0f, y - 26.0f, c1, y - 8.0f), kFontSmallRight, hex(theme::kArm1));
    text(L"ARM 2", D2D1::RectF(c2 - 92.0f, y - 26.0f, c2, y - 8.0f), kFontSmallRight, hex(theme::kArm2));
    auto row2 = [&](const std::wstring& label, const std::wstring& a, const std::wstring& b) {
        text(label, D2D1::RectF(L, y, c1 - 92.0f, y + 18.0f), kFontBody, hex(theme::kMuted));
        liveText(a, D2D1::RectF(c1 - 92.0f, y, c1, y + 18.0f), kFontValue, hex(theme::kText));
        liveText(b, D2D1::RectF(c2 - 92.0f, y, c2, y + 18.0f), kFontValue, hex(theme::kText));
        y += 18.0f;
    };
    const wchar_t* const omega = fine ? L"%+.2f rad/s" : L"%+.1f rad/s";
    const wchar_t* const speed = fine ? L"%.2f m/s" : L"%.1f m/s";
    row2(L"Angle " U_THETA, angle(s.th1), angle(s.th2));
    row2(L"Angular velocity " U_OMEGA, wfmt(omega, s.w1), wfmt(omega, s.w2));
    row2(L"Ball speed", wfmt(speed, std::hypot(km.jointVel.x, km.jointVel.y)), wfmt(speed, std::hypot(km.tipVel.x, km.tipVel.y)));
    row2(L"Flips over the top", wfmt(L"%d", sim_.flips(0)), wfmt(L"%d", sim_.flips(1)));
    if (agentActive()) {  // shoulder motor turns arm 1, elbow motor turns arm 2 against arm 1
        const dp::Drive& d = sim_.drive();
        const wchar_t* const torque = fine ? L"%+.2f N" U_DOT L"m" : L"%+.1f N" U_DOT L"m";
        row2(L"Motor torque " U_TAU, wfmt(torque, d.shoulder), wfmt(torque, d.elbow));
    } else {
        row2(L"Motor torque " U_TAU, L"off", L"off");
    }
    y += 8.0f;
    foldedH_[0] = y - sectionTop;
    }

    // Energy
    const dp::Energy e        = sim_.energy();
    const double     err      = std::fabs(sim_.energyBalanceError());
    const uint32_t   errColor = err < 1e-6 ? theme::kGood : err < 1e-3 ? theme::kWarn : theme::kBad;
    sectionTop = y + 26.0f;
    if (!drawFoldable(1, L"ENERGY", y)) {  // folded: the mechanical energy, and the balance's error if it shows
        const bool   off = err >= 1e-6;
        std::wstring sum = L"mechanical " + energy(e.total()) + (off ? wfmt(L"  " U_DOT L"  error %.1e", err) : L"");
        liveText(sum, D2D1::RectF(L + 120.0f, y - 26.0f, R, y - 8.0f), kFontSmallRight, hex(off ? errColor : theme::kMuted));
    } else {
    auto row1 = [&](const std::wstring& label, const std::wstring& value, uint32_t dot, uint32_t valueColor) {
        if (dot) disc(D2D1::Point2F(L + 4.0f, y + 9.0f), 3.0f, hex(dot));
        text(label, D2D1::RectF(L + 14.0f, y, R - 100.0f, y + 18.0f), kFontBody, hex(theme::kMuted));
        liveText(value, D2D1::RectF(R - 130.0f, y, R, y + 18.0f), kFontValue, hex(valueColor));
        y += 18.0f;
    };
    row1(L"Kinetic", energy(e.kinetic), theme::kKinetic, theme::kText);
    row1(L"Potential", energy(e.potential), theme::kPotential, theme::kText);
    row1(L"Mechanical (kinetic + potential)", energy(e.total()), theme::kMechanical, theme::kText);
    row1(L"Lost to friction and air drag", energy(s.dissipated), 0, theme::kText);
    row1(L"Put in by the motors", energy(sim_.motorWork()), 0, theme::kText);
    row1(L"Energy-balance error (numerical)", wfmt(L"%.1e", err), 0, errColor);
    y += 8.0f;
    foldedH_[1] = y - sectionTop;
    }

    // Parameters
    sectionTop = y + 26.0f;
    if (!drawFoldable(2, L"PARAMETERS", y)) {  // folded: the arms and the balls; the sliders cannot be hit
        text(wfmt(L"arms %.3g + %.3g m  " U_DOT L"  balls %.3g + %.3g kg", paramValue(1), paramValue(2), paramValue(3), paramValue(4)),
             D2D1::RectF(L + 120.0f, y - 26.0f, R, y - 8.0f), kFontSmallRight, hex(theme::kMuted));
        for (int i = 0; i < kParamCount; ++i) sliderRow_[i] = sliderHit_[i] = sliderValue_[i] = D2D1::RectF(0.0f, 0.0f, 0.0f, 0.0f);
    } else {
    for (int i = 0; i < kRunParams; ++i) {
        drawSlider(i, y);
        y += 26.0f;
    }
    const dp::NormalModes nm = dp::normalModes(sim_.model());
    text(L"Small-swing periods (normal modes)", D2D1::RectF(L, y + 2.0f, R, y + 20.0f), kFontSmall, hex(theme::kMuted));
    text(nm.omega[0] > 0.0 ? wfmt(L"%.2f s  " U_DOT L"  %.2f s", nm.period(0), nm.period(1)) : std::wstring(L"n/a"),
         D2D1::RectF(L, y + 2.0f, R, y + 20.0f), kFontSmallRight, hex(theme::kText));
    y += 30.0f;
    foldedH_[2] = y - sectionTop;
    }

    // Controls
    drawSection(L"CONTROLS", y);
    {
        float right = R + 4.0f;
        drawLink(kBtnDrop, right, y - 27.0f, L"Ball drop", true);  // (the other three worlds)
        drawLink(kBtnLab, right, y - 27.0f, L"Circuit lab", true);
        drawLink(kBtnBench, right, y - 27.0f, L"Hardware bench", true);
    }
    {
        const float gap = 7.0f, bw = (R - L - 4.0f * gap) / 5.0f;
        const std::wstring labels[5] = {paused_ ? (replay_ ? L"Replay" : L"Resume") : L"Pause", L"Reset", L"Step", L"Trail",
                                        L"Agent"};
        const bool         active[5] = {false, false, false, showTrail_, agentOn_};
        for (int i = 0; i < 5; ++i) {
            const float bx = L + static_cast<float>(i) * (bw + gap);
            drawButton(kBtnPause + i, D2D1::RectF(bx, y, bx + bw, y + 30.0f), labels[i], active[i]);
        }
        y += 40.0f;
    }
    drawSection(L"PRESETS", y);
    {  // on the heading, right to left: a picture, and saving and opening set-ups
        float right = R + 4.0f;
        drawGifLink(right, y - 27.0f);
        drawLink(kBtnPicture, right, y - 27.0f, L"Picture");
        drawLink(kBtnOpenSetup, right, y - 27.0f, L"Open" U_ELLIPSIS);
        drawLink(kBtnSaveSetup, right, y - 27.0f, L"Save" U_ELLIPSIS);
        drawLink(kBtnExportCsv, right, y - 27.0f, L"CSV" U_ELLIPSIS);
    }
    {
        const float gap = 8.0f, bw = (R - L - 2.0f * gap) / 3.0f;
        for (int i = 0; i < kPresetCount; ++i) {
            const float bx = L + static_cast<float>(i % 3) * (bw + gap), by = y + static_cast<float>(i / 3) * 36.0f;
            drawButton(kBtnPreset0 + i, D2D1::RectF(bx, by, bx + bw, by + 30.0f), kPresets[i].name, i == preset_);
        }
        y += 2.0f * 36.0f + 6.0f;
    }
    {
        static const wchar_t* const kMethods[3] = {L"RK4  (4th order, accurate)", L"Euler-Cromer  (the prototype's)",
                                                   L"Euler  (1st order, unstable)"};
        text(L"Integrator", D2D1::RectF(L, y, L + 100.0f, y + 30.0f), kFontBody, hex(theme::kMuted));
        drawButton(kBtnIntegrator, D2D1::RectF(L + 96.0f, y, R, y + 30.0f), kMethods[static_cast<int>(sim_.integrator())],
                   sim_.integrator() != dp::Integrator::RK4);
        y += 40.0f;
    }
    text(L"Space pause  " U_DOT L"  R reset  " U_DOT L"  " U_LEFT L" " U_RIGHT L" step  " U_DOT L"  A agent  " U_DOT L"  Tab panel  " U_DOT
         L"  H help",
         D2D1::RectF(L, y, R, y + 16.0f), kFontSmall, hex(theme::kMuted));
    y += 26.0f;
}

// The link that records a GIF; while one is recorded, the time so far, in red, as the window's title shows it.
void App::drawGifLink(float& right, float y) {
    if (!gifRecording_) return drawLink(kBtnGif, right, y, gifSaving_ ? L"Saving GIF" U_ELLIPSIS : L"GIF");
    const std::wstring label = wfmt(L"\u25CF %.1f s", std::min(nowSeconds() - gifStart_, kGifSeconds));
    const float        w     = textWidth(label, kFontSmall);
    buttonRect_[kBtnGif]     = D2D1::RectF(right - w - 10.0f, y, right, y + 20.0f);
    if (hoverButton_ == kBtnGif) fillRound(buttonRect_[kBtnGif], 4.0f, hex(theme::kInk, 0.07f));
    text(label, D2D1::RectF(right - w - 5.0f, y + 1.0f, right - 5.0f, y + 19.0f), kFontSmall, hex(theme::kBad));
    right -= w + 12.0f;
}

// A card left of the panel, beside what it is about: a slider or a button the mouse rests on, the slider
// whose value is being typed (with how to type it), or a note about a value just typed. For something on
// the hardware bench it is beside the mouse.
void App::drawTooltip() {
    if (showHelp_) return;
    const double now = nowSeconds();
    // what is typed first, then a note about a value just typed, then what the mouse rests on
    const bool note = typing_ < 0 && noteSlider_ >= 0 && now < noteUntil_;
    const int  item = typing_ >= 0 ? typing_ : note ? noteSlider_ : tipItem_ >= 0 && now - tipSince_ >= 0.6 ? tipItem_ : -1;
    if (item < 0) return;
    std::wstring       title, about, more, hint;
    D2D1_RECT_F        at{};  // panel coordinates
    D2D1_COLOR_F       hintColor = hex(theme::kFaint);
    if (item >= kTipSpot) {
        if (!benchTip(item, title, about, more, hint)) return;
    } else if (item < kTipButton) {
        if (item >= kBench0 && !benchField(item)) return;
        const bool         bench = item >= kBench0;
        const SliderSpec   spec  = specOf(item);
        const std::wstring field = bench ? widen(benchField(item)->about) : std::wstring();
        const SliderInfo   info  = bench ? SliderInfo{field.c_str(), item >= kBenchPart0 ? L"the catalogue's" : nullptr, fieldUnits(*benchField(item))}
                                         : kSliderInfo[item];
        at                       = sliderRow_[item];
        title                    = spec.label;
        if (note) {
            about     = note_;
            hintColor = hex(theme::kWarn);
        } else {
            about = info.about;
            more  = L"From " + textOf(item, spec.lo) + L" to " + textOf(item, spec.hi);
            if (info.mark && spec.reference >= spec.lo)
                more += L"  " U_DOT L"  the tick: " + std::wstring(info.mark) + L", " + textOf(item, spec.reference);
            if (typing_ == item && noteSlider_ != item && now < noteUntil_) {  // about the slider typed before
                hint      = note_;
                hintColor = hex(theme::kWarn);
            } else if (typing_ == item) {
                hint      = typedBad_ ? L"That is not a value: type a number, in " + std::wstring(info.units)
                                      : L"Enter: set it  " U_DOT L"  Esc: leave it  " U_DOT L"  Tab: the next one  " U_DOT
                                        L"  units: " + std::wstring(info.units);
                hintColor = hex(typedBad_ ? theme::kBad : theme::kMuted);
            } else {
                hint = std::wstring(L"Click the value to type one  " U_DOT L"  double-click: ") +
                       (dropOpen_ || bench ? L"back to " + textOf(item, presetValue(item))
                                           : std::wstring(benchOpen_ ? L"the value it started with" : L"the preset's value")) +
                       L"  " U_DOT L"  wheel: nudge it (Shift: finer)";
            }
        }
    } else {
        const int b = item - kTipButton;
        at          = buttonRect_[b];
        if (dropTip(b, title, about, more, hint)) {
            // (the ball drop's own)
        } else if (benchTip(item, title, about, more, hint)) {
            // (the hardware bench's)
        } else if (b >= kBtnPreset0 && b < kBtnPreset0 + kPresetCount) {
            title = std::wstring(L"Preset: ") + kPresets[b - kBtnPreset0].name;
            about = kPresets[b - kBtnPreset0].blurb;
            hint  = wfmt(L"Key %d  " U_DOT L"  sets every slider and the starting angles", b - kBtnPreset0 + 1);
        } else {
            switch (b) {
            case kBtnPause:
                title = paused_ ? (replay_ ? L"Replay" : L"Resume") : L"Pause";
                about = paused_ && replay_ ? L"Plays on from the moment shown: what follows is worked out again, the same as before."
                                           : L"Stops and starts the simulation. While it is stopped, the program uses no power.";
                hint  = L"Space";
                break;
            case kBtnReset:
                title = L"Reset";
                about = L"Starts the run again from its starting angles, with the sliders as they are.";
                hint  = L"R";
                break;
            case kBtnStep:
                title = L"Step";
                about = L"Pauses, then moves the run on by 1/60 s; Shift + " U_RIGHT L" moves it a whole second.";
                hint  = L"S or " U_RIGHT L"  " U_DOT L"  " U_LEFT L" steps back";
                break;
            case kBtnTrail:
                title = L"Trail";
                about = wfmt(L"Shows the path of the lower ball over the last %.1f s.", kTrailSeconds);
                hint  = L"T  " U_DOT L"  C clears it and the plots";
                break;
            case kBtnAgent:
                title = L"Agent";
                about = L"A neural network trained with PPO swings the pendulum up from hanging and balances it upright, "
                        L"with motors in both bearings.";
                hint  = L"A  " U_DOT L"  drop a .ckpt file on the window to run another policy";
                break;
            case kBtnSaveSetup:
                title = L"Save the set-up";
                about = L"Saves the sliders and the moment shown (the angles and how fast the arms turn) as a small "
                        L".dpsetup text file. Whoever opens it sees the same run from there: the simulation is exact.";
                hint  = L"Ctrl+S  " U_DOT L"  Ctrl+C copies it as a line of text, to paste in a message";
                break;
            case kBtnExportCsv:
                title = L"Export the run's data";
                about = L"Saves the run as a CSV file, for a spreadsheet or Python: a row every 10 ms of simulated time "
                        L"(up to the last 10 minutes, to the moment shown), with the angles, angular velocities, the balls' "
                        L"positions and speeds, the energies and the motors' torques, in SI units.";
                hint  = L"Ctrl+E";
                break;
            case kBtnOpenSetup:
                title = L"Open a set-up";
                about = L"Opens a .dpsetup file and starts its run from the moment it was saved.";
                hint  = L"Ctrl+O  " U_DOT L"  or drop the file on the window  " U_DOT L"  Ctrl+V pastes a set-up copied as text";
                break;
            case kBtnFoldMotion:
            case kBtnFoldEnergy:
            case kBtnFoldParams:
                title = folded_[b - kBtnFoldMotion] ? L"Show this section" : L"Fold this section away";
                about = folded_[b - kBtnFoldMotion] ? L"It shows a summary on its heading while folded."
                                                    : L"Its heading then shows a summary, and the panel's text grows to "
                                                      L"use the room.";
                break;
            case kBtnTheme:
                title = theme::light ? L"Dark theme" : L"Light theme";
                about = theme::light ? L"Dark colours, as in Blender: easy on the eyes in a dim room."
                                     : L"Light colours: easier to read in daylight, and for printing a picture.";
                hint  = L"L";
                break;
            case kBtnTextSmaller:
            case kBtnTextBigger:
                title = wfmt(L"Text size: %.0f%%", textSize_ * 100.0f);
                about = L"Makes the text, the panel, the charts and the labels over the 3D view smaller or larger. "
                        L"When the panel no longer fits, the wheel scrolls it (over a slider's track it still nudges the value).";
                hint  = L"Ctrl+=  /  Ctrl+-  " U_DOT L"  Ctrl+0: 100%";
                break;
            case kBtnGif:
                title = L"Animated GIF";
                about = wfmt(L"Records the next %.0f seconds of the 3D view as a looping GIF, saves it in Pictures\\Double "
                             L"Pendulum and copies the file, to paste in a message. Click again to stop sooner.",
                             kGifSeconds);
                hint  = L"Shift+F12";
                break;
            case kBtnPicture:
                title = L"Picture";
                about = L"Saves a PNG picture of the window in Pictures\\Double Pendulum, and copies it to the "
                        L"clipboard, to paste in a message or a document.";
                hint  = L"F12";
                break;
            case kBtnIntegrator:
                title = L"Integrator";
                about = L"How the motion is worked out step by step. RK4 is accurate; Euler-Cromer is what the "
                        L"prototype used; plain Euler gains energy until it blows up. Click to go round them.";
                hint  = L"I";
                break;
            default: return;
            }
        }
    }
    // Lay it out: wrapped lines in a card 320 DIPs wide, its top level with the item, kept in the window.
    const float w = 320.0f, pad = 12.0f, inner = w - 2.0f * pad;
    const std::vector<std::wstring> aboutLines = about.empty() ? std::vector<std::wstring>() : wrapText(about, inner, kFontSmall);
    const std::vector<std::wstring> moreLines  = more.empty() ? std::vector<std::wstring>() : wrapText(more, inner, kFontSmall);
    const std::vector<std::wstring> hintLines  = hint.empty() ? std::vector<std::wstring>() : wrapText(hint, inner, kFontSmall);
    const float lh = 16.5f;
    const float h  = pad + 20.0f + lh * static_cast<float>(aboutLines.size() + moreLines.size()) +
                    (hintLines.empty() ? 0.0f : 6.0f + lh * static_cast<float>(hintLines.size())) + pad - 2.0f;
    float left = std::max(8.0f, panel_.left - 10.0f - w), top = at.top * panelScale_ - panelScroll_ - 4.0f;
    if (item >= kTipSpot) {  // beside the shelf, or under the mouse (over it where there is no room)
        const bool shelf = mouseX_ < shelf_.right;
        left = shelf ? shelf_.right + 8.0f : std::clamp(mouseX_ + 14.0f, 8.0f, std::max(8.0f, clientW_ - 8.0f - w));
        top  = shelf ? mouseY_ - 24.0f : mouseY_ + 24.0f + h > clientH_ - 8.0f ? mouseY_ - 18.0f - h : mouseY_ + 24.0f;
    }
    top = std::clamp(top, 8.0f, std::max(8.0f, clientH_ - 8.0f - h));
    const D2D1_RECT_F card = D2D1::RectF(left, top, left + w, top + h);
    fillRound(D2D1::RectF(card.left + 2.0f, card.top + 4.0f, card.right + 2.0f, card.bottom + 4.0f), 8.0f, hex(0x000000, theme::kShadowAlpha));
    fillRound(card, 8.0f, hex(theme::kSurface, 0.98f));
    strokeRound(card, 8.0f, hex(note ? theme::kWarn : theme::kLine));
    float y = top + pad - 2.0f;
    text(title, D2D1::RectF(left + pad, y, card.right - pad, y + 20.0f), kFontKey, hex(theme::kText));
    y += 20.0f;
    for (const std::wstring& l : aboutLines) {
        text(l, D2D1::RectF(left + pad, y, card.right - pad, y + lh), kFontSmall, hex(note ? theme::kWarn : theme::kText, note ? 1.0f : 0.9f));
        y += lh;
    }
    for (const std::wstring& l : moreLines) {
        text(l, D2D1::RectF(left + pad, y, card.right - pad, y + lh), kFontSmall, hex(theme::kMuted));
        y += lh;
    }
    if (!hintLines.empty()) y += 6.0f;
    for (const std::wstring& l : hintLines) {
        text(l, D2D1::RectF(left + pad, y, card.right - pad, y + lh), kFontSmall, hintColor);
        y += lh;
    }
}

void App::drawHelp() {
    struct Row {
        const wchar_t* key;
        const wchar_t* what;
    };
    static const Row kPendulumRows[] = {
        {L"Drag a ball", L"Move it; release while moving to throw it"},
        {L"Drag the view", L"Orbit  (Shift: pan, Ctrl: zoom; the middle button too; Alt over a ball)"},
        {L"Right drag  /  wheel", L"Pan  /  zoom the view  (Ctrl / Shift + wheel: pan sideways / up and down)"},
        {L"Numpad 1, 3, 7", L"Front, right, top view  (Ctrl: back, left, bottom)  " U_DOT L"  9: the opposite view"},
        {L"Numpad 2 4 6 8", L"Orbit in 15" U_DEG L" steps  " U_DOT L"  5: perspective / orthographic  " U_DOT L"  + " U_MINUS L": zoom"},
        {L"Numpad 0  /  Home", L"Back to the camera view  /  frame the whole pendulum"},
        {L"Gizmo (top right)", L"Click an axis to look along it, drag it to orbit; buttons: zoom, pan, camera, ortho"},
        {L"Tab  /  F11", L"Hide / show the panel and the plots (the last gizmo button too)  /  full screen"},
        {L"Drag a slider", L"Change a parameter  (wheel: fine steps, double-click: preset value, click the value: type it)"},
        {L"Space", L"Pause / resume"},
        {L"R", L"Restart from the initial position"},
        {U_LEFT L"  " U_RIGHT L"  or  S", L"Step 1/60 s back or forward  (pauses; Shift: a whole second)"},
        {L"Drag the energy chart", L"Rewind: the last minute is kept, and replays exactly from any moment"},
        {L"End", L"Back to now, after rewinding"},
        {L"1 " U_ENDASH L" 6", L"Load a preset"},
        {L"A", L"Agent mode: a policy trained with PPO drives motors in both bearings"},
        {L"Drop a file", L"Drop a policy (.ckpt) on the window to run it in agent mode"},
        {L"I", L"Switch integrator: RK4 / Euler-Cromer / Euler"},
        {L"T  /  C", L"Toggle the trails (both balls, coloured by speed)  /  clear the trails and the plots"},
        {L"F", L"Arrows on the balls: velocity, weight and the arms' pull"},
        {L"K", L"Chaos: 8 copies started 0.001" U_ENDASH L"0.008" U_DEG L" apart, to watch them split"},
        {L"P", L"Poincar\u00E9 section instead of the path: arm 2 each time arm 1 passes 0" U_DEG},
        {L"M", L"Map of chaos: how soon an arm flips, from any start; click it to start there"},
        {L"D", L"Ball drop: eight balls of different elastic force fall on perfectly smooth asphalt"},
        {L"W", L"Hardware bench: drive the pendulum with motors, servos, computers and batteries"},
        {L"E", L"Circuit lab: draw circuits that work while you draw them, with a Raspberry Pi in them"},
        {L"Ctrl+S  /  Ctrl+O", L"Save the set-up and the moment shown  /  open one (or drop a .dpsetup file)"},
        {L"Ctrl+E", L"Export the run's data as CSV: a row every 10 ms, up to the last 10 minutes"},
        {L"L", L"Light or dark theme"},
        {L"Ctrl+=  /  -  /  0", L"Larger  /  smaller text  /  back to 100%"},
        {L"Ctrl+Z  /  Ctrl+Y", L"Undo  /  redo a change of a slider, preset, set-up, throw or restart"},
        {L"Ctrl+C  /  Ctrl+V", L"Copy the set-up as a line of text, to paste in a message  /  open one pasted"},
        {L"F12", L"Save a picture of the window (Pictures\\Double Pendulum), and copy it"},
        {L"Shift+F12", L"Record a 4 s GIF of the 3D view (again: stop); saved there and copied as a file"},
        {L"G  /  B", L"Ghosts: the arms 0.05" U_ENDASH L"0.3 s ago  /  motion blur on or off"},
        {L"+  /  " U_MINUS, L"Faster / slower time  (the keys next to 0, not the numpad's)"},
        {L"H,  F1,  Esc", L"Show / hide this help  (Esc also leaves full screen)"},
    };
    static const Row kDropRows[] = {
        {L"Click a ball  /  1 " U_ENDASH L" 8", L"Its bounce up close: the force, the squash, where the energy goes  (again: all balls)"},
        {L"Space", L"Pause / resume; once the balls lie still, drop them again"},
        {L"R", L"Drop them again"},
        {L"M", L"Slow motion on or off: the first touch then takes 2.5 s to watch, however short it is"},
        {U_LEFT L"  " U_RIGHT L"  or  S", L"One frame back or on: 1/60 s, or less in slow motion  (pauses; Shift: 60 frames)"},
        {L"Drag the height chart", L"Go to any moment"},
        {L"End", L"Go to where they lie still"},
        {L"+  /  " U_MINUS, L"Faster / slower time  (the keys next to 0, not the numpad's)"},
        {L"F", L"Arrows on the balls: their elastic force"},
        {L"Drag a slider", L"Change the drop  (wheel: fine steps, double-click: usual value, click the value: type it)"},
        {L"Drag the view", L"Orbit  (Shift: pan, Ctrl: zoom; the middle button too; Alt over a ball)"},
        {L"Right drag  /  wheel", L"Pan  /  zoom the view  (Ctrl / Shift + wheel: pan sideways / up and down)"},
        {L"Numpad", L"Views: 1 front, 3 right, 7 top, 0 camera, and so on  " U_DOT L"  5: perspective / orthographic"},
        {L"Home", L"Frame the balls"},
        {L"Tab  /  F11", L"Hide / show the panel and the plots (the last gizmo button too)  /  full screen"},
        {L"B  /  L", L"Motion blur on or off  /  light or dark theme"},
        {L"Ctrl+=  /  -  /  0", L"Larger  /  smaller text  /  back to 100%"},
        {L"F12  /  Shift+F12", L"Save a picture of the window  /  record a 4 s GIF of the 3D view; both are copied too"},
        {L"D", L"Back to the pendulum, which waits as it was left"},
        {L"Esc", L"One step back: this help, the ball up close, the ball drop"},
        {L"H,  F1", L"Show / hide this help"},
    };
    static const Row kBenchRows[] = {
        {L"Drag a part", L"From the shelf onto a joint or the board; onto a part of its kind: in its place"},
        {L"Click a part", L"On the shelf: add it, wired up as far as it goes  " U_DOT L"  on the board or in the view: its values"},
        {L"Drag a card", L"Move it  " U_DOT L"  onto the shelf: take it away  (wheel: zoom, double-click the board: show all)"},
        {L"Drag from a dot", L"Wire two parts up; drag a wire's end away to unplug it, click a wire to pick it"},
        {L"[  ]", L"The model before or after it in the catalogue; its wires stay where they fit"},
        {L"Delete  /  Ctrl+D", L"Take the part or the wire picked away  /  another one like it"},
        {L"1 " U_ENDASH L" 6", L"A rig to start with"},
        {L"Drag a ball", L"While it runs: pull at it, against the motors  " U_DOT L"  paused: put it somewhere, or throw it"},
        {L"Drag the ring", L"Where the end of the arms is to go  (Ctrl+drag: pull at the ball in it)"},
        {L"Drag a slider", L"Change a value  (wheel: fine steps, double-click: the catalogue's, click the value: type it)"},
        {L"Drag along the scope", L"Rewind: the last minute is kept, and replays exactly from any moment  " U_DOT L"  End: back to now"},
        {L"Space  /  R", L"Pause and resume  /  start again, everything cold"},
        {U_LEFT L"  " U_RIGHT L"  or  S", L"Step 1/60 s back or forward  (pauses; Shift: a whole second)"},
        {L"+  /  " U_MINUS, L"Faster / slower time  (the keys next to 0, not the numpad's)"},
        {L"Ctrl+Z  /  Ctrl+Y", L"Undo  /  redo"},
        {L"Ctrl+S  /  Ctrl+O", L"Save the bench, the pendulum and the moment  /  open one  (Ctrl+C, Ctrl+V: as text)"},
        {L"Ctrl+E", L"Export the run's data as CSV, with the motors' currents, temperatures and targets"},
        {L"F  /  T  /  G", L"Arrows for velocity, weight and pull  /  the balls' trails  /  ghosts of the arms"},
        {L"Tab  /  F11", L"The view alone, or everything  /  full screen"},
        {L"F12  /  Shift+F12", L"Save a picture of the window  /  record a 4 s GIF of the 3D view; both are copied too"},
        {L"W", L"Back to the pendulum, which waits as it was left; the bench stays as it is too"},
        {L"H,  F1,  Esc", L"Show / hide this help  (Esc also lets go of what is picked, then closes the bench)"},
    };
    static const Row kLabRows[] = {
        {L"Drag a part", L"From the shelf onto the sheet, or click it and then the sheet  " U_DOT L"  A or / looks for one by name"},
        {L"Drag from a pin", L"Draws a wire; let go in the open to go on from click to click  " U_DOT L"  W begins one at the mouse"},
        {L"Drag a part or a wire", L"Moves it, and the wires follow  " U_DOT L"  Shift: pick several, or draw a frame around them"},
        {L"R  /  X", L"Turn  /  mirror what is picked or carried  " U_DOT L"  arrows: nudge it"},
        {L"Click a value", L"Type another: 4.7k, 100n, 2M2  " U_DOT L"  wheel over a part: its main value  (Shift: finer)"},
        {L"Click a switch", L"Turns it over  " U_DOT L"  hold a button or a key, drag a knob or a stick  " U_DOT L"  click a memory card: out, in"},
        {L"Wheel  /  right drag", L"Zoom  /  move the sheet  " U_DOT L"  F: show all of it"},
        {L"Right click", L"What can be done with the part: scope, turn, copy, take away"},
        {L"Delete  /  Ctrl+D", L"Take what is picked away  /  the same once more"},
        {L"G", L"Ready circuits, from an LED to a wave in a cable, and programs for mini-computers"},
        {L"Space  /  S", L"Pause and resume  /  a small step"},
        {L"R, nothing picked", L"Switches on afresh: everything uncharged and cold, broken parts whole"},
        {L"+  " U_MINUS L"  /  [  ]", L"Faster, slower  /  a shorter, a longer time on the scope"},
        {L"1 " U_ENDASH L" 5", L"Scope, spectrum, frequency response, sweep of a value, noise"},
        {L"Drag in the scope", L"Measures a time and its frequency  " U_DOT L"  right drag: looks back  " U_DOT L"  wheel: another window"},
        {L"C  D  V  M", L"Colours for the volts, dots for the current, volts in numbers, the magnetic field"},
        {L"U", L"Symbols as in Europe (IEC) or as in America"},
        {L"F5  /  Ctrl+Enter", L"Runs the program of the mini-computer that is picked"},
        {L"Ctrl+Z  /  Ctrl+Y", L"Undo  /  redo"},
        {L"Ctrl+S  O  N  E", L"Save, open a circuit or a program (or drop it here), a new sheet, the scope's data as CSV"},
        {L"Ctrl+C  X  V", L"Copy, cut, paste  (as text, so a circuit fits in a message)"},
        {L"Tab  /  F11  /  L", L"The sheet alone, or everything  /  full screen  /  light or dark theme"},
        {L"Ctrl+=  /  -  /  0", L"Larger  /  smaller text  /  back to 100%"},
        {L"F12  /  Shift+F12", L"Save a picture of the window  /  record a 4 s GIF of the sheet; both are copied too"},
        {L"E", L"Back to the pendulum, which waits as it was left; the circuit is kept"},
        {L"H,  F1,  Esc", L"Show / hide this help  (Esc also lets go of what is picked, then closes the lab)"},
    };
    static const wchar_t kPhysics[] =
        L"Each arm is a solid aluminium rod with a solid steel ball at its end, so its mass, centre of mass and "
        L"moment of inertia follow from real dimensions (a 1 kg steel ball is 62 mm across). The bearings have "
        L"viscous friction, and the air pushes back on the balls and along the rods with quadratic drag, "
        L"F = " U_HALF U_RHO L" Cd A |v| v. Lagrange's equations of motion are integrated with a fixed-step "
        L"4th-order Runge" U_ENDASH L"Kutta method at true real-time speed.\n\n"
        L"Friction and drag can only remove energy, so kinetic + potential + dissipated energy must stay constant "
        L"(minus the work of the motors in agent mode). The dashed green line and the energy-balance error show how "
        L"accurate the integration is: switch to the Euler integrators to see why the method matters.";
    static const wchar_t kAgent[] =
        L"Press A and a neural network trained by reinforcement learning (PPO, written from scratch in rl/) drives a "
        L"motor in the pivot and one in the joint. Fifty times a second it reads the angles and angular velocities "
        L"and picks the two torques, drawn as arcs around the bearings. It swings the pendulum up from hanging and "
        L"balances it upside down: throw it off balance and it catches it again. Train your own policy with "
        L"ppo_train.exe; this window picks up every better policy as soon as training saves it. A policy can also "
        L"be trained for the elbow motor alone (the acrobot), and to hand the pendulum over to an LQR controller "
        L"near the top: the badge shows when the LQR is in control.";

    static const wchar_t kBounce[] =
        L"A squashed ball pushes back with an elastic force that grows with the squash: in step with it for a ball full of air, "
        L"to the power of 1.5 for a solid one (Hertz's law). Of two balls of the same weight, the stiffer one touches the asphalt "
        L"for a shorter time and pushes back harder. On the way out the force is lower than on the way in: the difference stays in "
        L"the ball as heat, and that decides how high it comes back, not its stiffness. The asphalt is perfectly smooth and level. "
        L"It is squeezed too, by its own stiffness, and dents where the pressure is too high for it. Every bounce meets fresh "
        L"asphalt. In the picture a ball stays round, and the part that is squashed sinks into the asphalt.";
    static const wchar_t kNumbers[] =
        L"The stiffness and the bounce of a ball come from published measurements on hard plates or from the rules of its sport; "
        L"point at a ball in the panel to see which. Three constants are fitted: two for the wall of a ball full of air, and "
        L"the pressure at which asphalt dents. Of five balls on a brass rod, the peak forces are typically 13% off the measured "
        L"ones, 20% at worst. Real asphalt is rough: it sends a golf ball back to 61 to 65 cm from 1 m, not 75. drop_test.exe "
        L"makes these comparisons, and the README names the sources.";

    static const wchar_t kHardware[] =
        L"Every part is simulated as it is. A motor's winding has resistance and inductance and heats up; its torque follows the "
        L"current, and its back-EMF grows with its speed. Gears have friction and play, and their teeth give. A stepper loses steps "
        L"when it is overloaded. Drivers drop some volts, limit the current and trip when they get too hot; batteries sag and run "
        L"down. The program runs on the computer you chose, as often as that manages, and knows the joints only by its sensors, "
        L"with their steps, noise and lag.";
    static const wchar_t kProgram[] =
        L"Off lets go. Hold and Follow move the joints with a position loop; its gains are tuned for the motors and the pendulum, or set "
        L"them yourself. Balance pushes the arms the way they swing until they have the energy to stand, and catches them with an "
        L"optimal controller (LQR); a motor on the shoulder is enough for that. Manual gives each motor the share of its torque you "
        L"choose. The catalogue's numbers come from the makers' data sheets where they give them, else they are estimates from "
        L"similar parts; every one can be changed.";

    static const wchar_t kCircuits[] =
        L"Kirchhoff's laws hold at every junction and around every loop, at every moment: charge is conserved to the last digit, and what the "
        L"sources give is what the parts take. Every part follows its own law, with what real ones add to it: Shockley's equation and the "
        L"charge in a junction for diodes and transistors, a capacitor's series resistance, a coil's saturation, a lamp's cold filament, "
        L"a motor's back-EMF, a line's delay. Parts get hot, and what is asked too much of burns out. The step in time follows the circuit, down to "
        L"picoseconds, so slow and fast ones are equally exact.";
    static const wchar_t kComputers[] =
        L"A Raspberry Pi 5, 4 or Zero 2 W, a Pico or Pico W, an Arduino Uno or Nano, an ESP32 and an ESP32-CAM have their real pins, with the voltages they "
        L"bear and the currents they can give. Pick one to write its program: Python with gpiozero or RPi.GPIO on a Raspberry Pi, MicroPython or "
        L"Arduino C++ on the others. It runs in step with the circuit, as fast as the real one would, and prints to the console under it. "
        L"An Uno and a Nano can also run real machine code, and a Raspberry Pi the Python on this computer with all its packages. "
        L"A Raspberry Pi has its Linux as well: a line typed into the console that no program is waiting for is a command for its shell, such as "
        L"ls, python3 blink.py &, pinctrl or top. Programs run side by side there, and services start with the board; set to start with the "
        L"prompt, it comes up as a real one does. "
        L"Cameras look at a sheet that you draw on, at a picture or at the pendulum, and neural networks (.onnx, .tflite) run on every one that "
        L"has the memory for them: its tab Network shows what each layer makes of its numbers. "
        L"A memory card takes the files that you drop on it, and shows those that a program writes. "
        L"A remote control sends the key that the mouse holds, as flashes of light for every infrared receiver. "
        L"On the two wires of I\u00b2C a board can also be the one that others call: its tab Buses lists what came and what went. "
        L"Beside a Wi-Fi router the boards with a radio get into its network: they serve web pages, which open in this computer's browser, "
        L"call each other and pass messages on over MQTT; ESP32s also talk to each other without a router. Nothing of it leaves this computer.";

    // Wrapped paragraphs, measured first so the box fits its contents.
    struct Page {
        const Row*     rows;
        size_t         count;
        const wchar_t* text[2];
        const wchar_t* heading[2];
    };
    const Page page = labOpen_ ? Page{kLabRows, sizeof(kLabRows) / sizeof(Row), {kCircuits, kComputers}, {L"The circuit", L"The mini-computers"}}
                      : dropOpen_ ? Page{kDropRows, sizeof(kDropRows) / sizeof(Row), {kBounce, kNumbers}, {L"The bounce", L"Where the numbers come from"}}
                      : benchOpen_ ? Page{kBenchRows, sizeof(kBenchRows) / sizeof(Row), {kHardware, kProgram}, {L"The hardware", L"The program"}}
                                   : Page{kPendulumRows, sizeof(kPendulumRows) / sizeof(Row), {kPhysics, kAgent}, {L"The physics", L"Agent mode"}};
    const Row* const rows  = page.rows;
    const size_t     count = page.count;
    const float  W = 720.0f, L = 30.0f, R = W - 30.0f;
    IDWriteTextLayout* para[2] = {};
    float              paraH[2] = {};
    for (int i = 0; i < 2; ++i) {
        const UINT32 n = static_cast<UINT32>(std::wcslen(page.text[i]));
        if (SUCCEEDED(dwrite_->CreateTextLayout(page.text[i], n, font_[kFontHelp], R - L, 2000.0f, &para[i]))) {
            DWRITE_TEXT_METRICS m{};
            para[i]->GetMetrics(&m);
            paraH[i] = m.height;
        }
    }
    const float rowsH = 25.0f * static_cast<float>(count);
    const float H     = 64.0f + rowsH + 2.0f * (14.0f + 30.0f) + paraH[0] + paraH[1] + 48.0f;

    fillRect(D2D1::RectF(0.0f, 0.0f, clientW_, clientH_), hex(0x000000, 0.62f));
    const float sc = std::min(1.0f, std::min((clientW_ - 40.0f) / W, (clientH_ - 40.0f) / H));
    dc_->SetTransform(D2D1::Matrix3x2F::Scale(sc, sc) *
                      D2D1::Matrix3x2F::Translation((clientW_ - W * sc) * 0.5f, (clientH_ - H * sc) * 0.5f));
    const D2D1_RECT_F box = D2D1::RectF(0.0f, 0.0f, W, H);
    fillRound(box, 14.0f, hex(theme::kCard));
    strokeRound(box, 14.0f, hex(theme::kLine));

    float y = 22.0f;
    text(L"How to use", D2D1::RectF(L, y, R, y + 30.0f), kFontTitle, hex(theme::kText));
    y += 42.0f;
    for (size_t i = 0; i < count; ++i) {
        text(rows[i].key, D2D1::RectF(L, y, L + 160.0f, y + 22.0f), kFontKey, hex(theme::kAccent));
        text(rows[i].what, D2D1::RectF(L + 160.0f, y, R, y + 22.0f), kFontBody, hex(theme::kText));
        y += 25.0f;
    }
    for (int i = 0; i < 2; ++i) {
        y += 14.0f;
        text(page.heading[i], D2D1::RectF(L, y, R, y + 24.0f), kFontHeading, hex(theme::kText));
        y += 30.0f;
        if (para[i]) {
            brush_->SetColor(hex(theme::kMuted));
            dc_->DrawTextLayout(D2D1::Point2F(L, y), para[i], brush_);
            safeRelease(para[i]);
        }
        y += paraH[i];
    }
    text(L"Click anywhere or press H to close", D2D1::RectF(L, H - 36.0f, R, H - 14.0f), kFontSmallCenter, hex(theme::kFaint));
    dc_->SetTransform(D2D1::Matrix3x2F::Identity());
}


}  // namespace dpapp
