// app/chaos.cpp - the Poincare section and the chaos copies.
#include "app.hpp"

namespace dpapp {

// ---- Poincare section -----------------------------------------------------------------------------------
// Each frame: the section is of the motion from where the pendulum was last put: it starts afresh
// after a restart, a drag or an opened set-up (the pendulum moved without time going on), or with other
// parameters, integrator or step (other motion). A rewind keeps it: the run replays exactly.
void App::sectionTrack() {
    const dp::State& s = sim_.state();
    const double     t = sim_.time();
    const bool moved = s.th1 != secLast_.th1 || s.th2 != secLast_.th2 || s.w1 != secLast_.w1 || s.w2 != secLast_.w2;
    if (!secSeeded_ || std::memcmp(&sim_.params(), &secParams_, sizeof(dp::Params)) != 0 || sim_.integrator() != secMethod_ ||
        sim_.timeStep() != secStep_ || (moved && (t == secLastT_ || (t == 0.0 && secLastT_ > 0.0)))) {
        secSeeded_ = false;  // (sectionCompute seeds the copy when it is wanted)
        secParams_ = sim_.params();
        secMethod_ = sim_.integrator();
        secStep_   = sim_.timeStep();
        section_.clear();
    }
    secLast_  = s;
    secLastT_ = t;
}

// Steps the copy on for about 2.5 ms, noting where arm 1 swings forward through straight down:
// a dot at arm 2's angle and angular velocity then, found between the two states (linearly).
void App::sectionCompute() {
    if (agentOn_) return;  // (the motors respond to the moment: no copy can run ahead)
    if (!secSeeded_) {
        secSim_    = sim_;
        secSim_.setDrive(dp::Drive{});
        secSeeded_ = true;
        secDone_   = false;
    }
    if (secDone_) return;
    const double start = nowSeconds();
    for (int k = 1;; ++k) {
        const dp::State before = secSim_.state();
        const double    t0     = secSim_.time();
        if (!secSim_.step() || secSim_.time() >= kSectionLength || section_.size() >= kSectionMost) {
            secDone_ = true;
            return;
        }
        const dp::State& st = secSim_.state();
        const double     a = wrapAngle(before.th1), b = a + (st.th1 - before.th1);
        if (a < 0.0 && b >= 0.0 && st.w1 > 0.0) {
            const double f = -a / (b - a);
            section_.push_back({t0 + f * (secSim_.time() - t0), static_cast<float>(wrapAngle(before.th2 + f * (st.th2 - before.th2))),
                                static_cast<float>(before.w2 + f * (st.w2 - before.w2))});
        }
        if ((k & 255) == 0 && nowSeconds() - start > 0.0025) return;
    }
}

// The dots, kept in a bitmap of the plot's pixels: those of new crossings are added as they come;
// it is drawn again when the plot's size or scale changes, or after a rewind.
void App::drawSectionPlot(const D2D1_RECT_F& plot) {
    const float s = dpi_ / 96.0f;
    const int   w = std::max(8, static_cast<int>(std::lround((plot.right - plot.left) * s)));
    const int   h = std::max(8, static_cast<int>(std::lround((plot.bottom - plot.top) * s)));
    const size_t n = section_.size();
    // The scale: the largest angular velocity, rounded up to a nice number.
    float most = 1.0f;
    for (size_t i = 0; i < n; ++i) most = std::max(most, std::fabs(section_[i].w2));
    secRange_ = static_cast<float>(niceStep(most * 1.05));
    if (!secBitmap_ || w != secW_ || h != secH_) {
        safeRelease(secBitmap_);
        secW_ = w;
        secH_ = h;
        dc_->CreateBitmap(D2D1::SizeU(static_cast<UINT32>(w), static_cast<UINT32>(h)), nullptr, 0,
                          D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dpi_, dpi_),
                          &secBitmap_);
        secRangeDrawn_ = -1.0f;
    }
    if (!secBitmap_) return;
    const size_t px = static_cast<size_t>(w) * h;
    bool         changed = false;
    if (secRangeDrawn_ != secRange_ || n < secDrawn_ || secHits_.size() != px) {  // from the start
        secHits_.assign(px, 0);
        secPixels_.assign(px, 0);
        secDrawn_      = 0;
        secRangeDrawn_ = secRange_;
        changed        = true;
    }
    const float  r = static_cast<float>(theme::kPhase >> 16 & 0xFF) / 255.0f, g = static_cast<float>(theme::kPhase >> 8 & 0xFF) / 255.0f,
                 b = static_cast<float>(theme::kPhase & 0xFF) / 255.0f;
    for (size_t i = secDrawn_; i < n; ++i) {
        const SectionPoint& q = section_[i];
        const int x = static_cast<int>((q.a2 / kPi + 1.0) * 0.5 * w);
        const int y = static_cast<int>((1.0f - q.w2 / secRange_) * 0.5f * static_cast<float>(h));
        if (x < 0 || x >= w || y < 0 || y >= h) continue;
        const size_t k = static_cast<size_t>(y) * w + x;
        if (secHits_[k] < 1000) ++secHits_[k];
        // More dots in a pixel, brighter: from faint to white.
        const float a = std::min(1.0f, 0.55f + 0.15f * static_cast<float>(secHits_[k] - 1));
        const float l = std::min(1.0f, 0.1f * static_cast<float>(secHits_[k] - 1));
        const auto  ch = [&](float c) { return static_cast<uint32_t>((c + (1.0f - c) * l) * a * 255.0f + 0.5f); };
        secPixels_[k] = (static_cast<uint32_t>(a * 255.0f + 0.5f) << 24) | (ch(r) << 16) | (ch(g) << 8) | ch(b);
        changed       = true;
    }
    secDrawn_ = n;
    if (changed) secBitmap_->CopyFromMemory(nullptr, secPixels_.data(), static_cast<UINT32>(w) * 4);
    dc_->DrawBitmap(secBitmap_, plot, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
}

// ---- Chaos: copies started a hair apart -----------------------------------------------------------------
void App::seedTwins() {
    const dp::State& s = sim_.state();
    for (int k = 0; k < kTwins; ++k) {
        twins_[k] = s;
        twins_[k].th2 += (k + 1) * kTwinNudge;
        twinOk_[k] = true;
        twinTrail_[k].clear();
    }
    twinMain_    = s;
    twinStart_   = sim_.time();
    twinApart_   = -1.0;
    lastSpreadT_ = lastTwinTrailT_ = -1.0;
    spread_.clear();
    twinsSeeded_ = true;
    sampleTwins();
}

void App::syncTwins() {
    const dp::State& s = sim_.state();
    if (!twinsSeeded_ || s.th1 != twinMain_.th1 || s.th2 != twinMain_.th2 || s.w1 != twinMain_.w1 || s.w2 != twinMain_.w2)
        seedTwins();
}

// One step of the copies, with the pendulum's own parameters, integrator and step.
void App::stepTwins(double h) {
    for (int k = 0; k < kTwins; ++k) {
        if (!twinOk_[k]) continue;
        dp::step(sim_.model(), twins_[k], h, sim_.integrator());
        if (!dp::isFinite(twins_[k]) || std::fabs(twins_[k].w1) > 1e4 || std::fabs(twins_[k].w2) > 1e4) twinOk_[k] = false;
    }
    sampleTwins();
}

double App::twinSpread() const {
    const dp::State& s   = sim_.state();
    double           most = 0.0;
    for (int k = 0; k < kTwins; ++k)
        if (twinOk_[k])
            most = std::max({most, std::fabs(wrapAngle(twins_[k].th1 - s.th1)), std::fabs(wrapAngle(twins_[k].th2 - s.th2))});
    return most * 180.0 / kPi;
}

// The spread every 20 ms of simulated time (the last 60 s), and ball 2 of each copy for its trail.
void App::sampleTwins() {
    const double t = sim_.time();
    if (lastSpreadT_ < 0.0 || t - lastSpreadT_ >= 0.02 - 1e-9) {
        const double d = twinSpread();
        spread_.push_back({static_cast<float>(t - twinStart_), static_cast<float>(d)});
        if (spread_.size() > 3000) spread_.erase(spread_.begin(), spread_.begin() + 500);
        if (twinApart_ < 0.0 && d >= 1.0) twinApart_ = t - twinStart_;
        lastSpreadT_ = t;
    }
    if (lastTwinTrailT_ < 0.0 || t - lastTwinTrailT_ >= kTrailDt - 1e-9) {
        for (int k = 0; k < kTwins; ++k) {
            if (!twinOk_[k]) continue;
            const dp::Kinematics q = dp::kinematics(sim_.model(), twins_[k]);
            std::vector<TwinPoint>& tr = twinTrail_[k];
            tr.push_back({t, static_cast<float>(q.tip.x), static_cast<float>(q.tip.y)});
            size_t old = 0;
            while (old < tr.size() && tr[old].t < t - 1.5) ++old;
            if (old > 64) tr.erase(tr.begin(), tr.begin() + static_cast<std::ptrdiff_t>(old));
        }
        lastTwinTrailT_ = t;
    }
}

// How fast the copies part: a straight line fitted to log10 of the spread against time, over its
// last climb from below 0.01 degree to 1 degree (before that, the gap only wobbles about as the arms
// swing; after it, the copies are simply elsewhere). Its slope gives the time for a tenfold growth: ln 10 over the pendulum's
// largest Lyapunov exponent.
double App::twinTenfold() const {
    if (twinApart_ < 0.0) return 0.0;
    float from = -1.0f;  // the last moment below 0.01 degree
    for (const SpreadPoint& q : spread_) {
        if (q.t > twinApart_) break;
        if (q.degrees < 0.01f) from = q.t;
    }
    if (from < 0.0f) return 0.0;  // (it started wider, or the start has scrolled away)
    double n = 0.0, st = 0.0, sy = 0.0, stt = 0.0, sty = 0.0;
    for (const SpreadPoint& q : spread_) {
        if (q.t > twinApart_) break;
        if (q.t < from) continue;
        const double y = std::log10(static_cast<double>(q.degrees));
        n += 1.0;
        st += q.t;
        sy += y;
        stt += static_cast<double>(q.t) * q.t;
        sty += q.t * y;
    }
    const double den = n * stt - st * st;
    if (n < 5.0 || den <= 0.0) return 0.0;
    const double slope = (n * sty - st * sy) / den;  // decades per second
    return slope > 1e-3 ? 1.0 / slope : 0.0;
}

// The card at the top left: how far apart the copies are, on a log scale, over time.
void App::drawChaosCard(float x, float& y) {
    const float w = 340.0f, plotH = 64.0f;
    const D2D1_RECT_F card = D2D1::RectF(x - 8.0f, y, x - 8.0f + w, y + 46.0f + plotH + 22.0f);
    fillRound(card, 8.0f, hex(theme::kSurface, 0.72f));
    strokeRound(card, 8.0f, hex(theme::kInk, 0.08f));
    float ty = y + 6.0f;
    text(wfmt(L"Chaos: %d copies, ball 2 started 0.001" U_DEG U_ENDASH L"0.008" U_DEG L" off", kTwins),
         D2D1::RectF(x, ty, card.right - 8.0f, ty + 18.0f), kFontSmall, hex(theme::kViewText));
    ty += 18.0f;
    const double d = twinSpread(), t = sim_.time() - twinStart_;
    auto deg = [](double v) {
        return v < 0.01 ? wfmt(L"%.4f" U_DEG, v) : v < 1.0 ? wfmt(L"%.3f" U_DEG, v) : v < 10.0 ? wfmt(L"%.1f" U_DEG, v) : wfmt(L"%.0f" U_DEG, v);
    };
    std::wstring now = L"Up to " + deg(d) + L" apart";
    if (twinApart_ >= 0.0) {
        now += wfmt(L"  " U_DOT L"  within 1" U_DEG L" for %.1f s", twinApart_);
        if (const double ten = twinTenfold(); ten > 0.0) now += wfmt(L"  " U_DOT L"  " U_TIMES L"10 every %.2f s", ten);
    } else if (t > 0.0) {
        now += wfmt(L" after %.1f s", t);
    }
    liveText(now, D2D1::RectF(x, ty, card.right - 8.0f, ty + 18.0f), kFontSmall, hex(twinApart_ >= 0.0 ? theme::kWarn : theme::kGood));
    ty += 22.0f;
    // The plot: 0.001 to 180 degrees, log scale; time from the start, at least 10 s across (then all of it).
    const D2D1_RECT_F plot = D2D1::RectF(x + 34.0f, ty, card.right - 10.0f, ty + plotH);
    const float lo = -3.0f, hi = std::log10(180.0f);
    auto py = [&](float degrees) {
        const float v = std::clamp(std::log10(std::max(degrees, 1e-4f)), lo, hi);
        return plot.bottom - (v - lo) / (hi - lo) * (plot.bottom - plot.top);
    };
    static const struct { float v; const wchar_t* label; } kTicks[4] = {{0.001f, L"0.001" U_DEG}, {0.1f, L"0.1" U_DEG}, {1.0f, L"1" U_DEG}, {180.0f, L"180" U_DEG}};
    for (const auto& tk : kTicks) {
        const float yy = py(tk.v);
        line(D2D1::Point2F(plot.left, yy), D2D1::Point2F(plot.right, yy), hex(theme::kInk, tk.v == 1.0f ? 0.22f : 0.08f), 1.0f);
        text(tk.label, D2D1::RectF(x - 6.0f, yy - 8.0f, plot.left - 4.0f, yy + 8.0f), kFontSmallRight, hex(theme::kViewText, 0.7f));
    }
    const float span = static_cast<float>(std::max(10.0, t));
    text(wfmt(L"%.0f s", span), D2D1::RectF(plot.right - 60.0f, plot.bottom + 2.0f, plot.right, plot.bottom + 18.0f), kFontSmallRight,
         hex(theme::kViewText, 0.7f));
    text(L"0", D2D1::RectF(plot.left, plot.bottom + 2.0f, plot.left + 30.0f, plot.bottom + 18.0f), kFontSmall, hex(theme::kViewText, 0.7f));
    live_ = true;
    const float  t0   = spread_.empty() ? 0.0f : spread_.front().t;
    const float  from = std::max(0.0f, span - (span > 60.0f ? 60.0f : span));
    const size_t n    = spread_.size(), every = std::max<size_t>(1, n / 300);
    D2D1_POINT_2F prev{};
    bool          have = false;
    for (size_t i = 0; i < n; i += every) {
        const SpreadPoint& q = spread_[i];
        if (q.t < from || q.t < t0) continue;
        const D2D1_POINT_2F pt = D2D1::Point2F(plot.left + (q.t - from) / (span - from) * (plot.right - plot.left), py(q.degrees));
        if (have) line(prev, pt, hex(q.degrees >= 1.0f ? theme::kWarn : theme::kGood), 1.6f);
        prev = pt;
        have = true;
    }
    live_ = false;
    y = card.bottom + 6.0f;
}

void App::record(bool force) {
    const double     t = sim_.time();
    const dp::State& s = sim_.state();
    if (force || t - lastSnapT_ >= kSnapDt - 1e-9) snapshot();
    if (force || t - lastTrailT_ >= kTrailDt) {
        const dp::Kinematics k = dp::kinematics(sim_.model(), s);
        trail_.push({t, static_cast<float>(k.tip.x), static_cast<float>(k.tip.y), static_cast<float>(wrapAngle(s.th1)),
                     static_cast<float>(wrapAngle(s.th2)), static_cast<float>(std::hypot(k.jointVel.x, k.jointVel.y)),
                     static_cast<float>(std::hypot(k.tipVel.x, k.tipVel.y))});
        lastTrailT_ = t;
    }
    if (force || t - lastEnergyT_ >= kEnergyDt) {
        const dp::Energy e = sim_.energy();
        energy_.push({t, static_cast<float>(e.kinetic), static_cast<float>(e.potential), static_cast<float>(e.total()),
                      static_cast<float>(e.total() + s.dissipated - sim_.motorWork())});
        lastEnergyT_ = t;
    }
    if (force || log_.empty() || t - log_.back().t >= kLogDt - 1e-9) {
        while (!log_.empty() && log_.back().t >= t - 1e-9) log_.pop_back();  // (after a rewind, the run went otherwise)
        const dp::Kinematics k = dp::kinematics(sim_.model(), s);
        const dp::Energy     e = sim_.energy();
        const dp::Drive&     d = sim_.drive();
        log_.push_back({t, s.th1, s.th2, s.w1, s.w2, static_cast<float>(k.joint.x), static_cast<float>(k.joint.y),
                        static_cast<float>(k.tip.x), static_cast<float>(k.tip.y), static_cast<float>(std::hypot(k.jointVel.x, k.jointVel.y)),
                        static_cast<float>(std::hypot(k.tipVel.x, k.tipVel.y)), static_cast<float>(e.kinetic),
                        static_cast<float>(e.potential), static_cast<float>(s.dissipated), static_cast<float>(sim_.motorWork()),
                        static_cast<float>(d.shoulder), static_cast<float>(d.elbow), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f});
        if (benchOpen_) {  // the motors by themselves (the mouse may pull too), and how the parts are
            LogRow&               r = log_.back();
            const hw::AxisState & a = hwState_.a[0], &b = hwState_.a[1];
            r.u1 = static_cast<float>(a.torque);
            r.u2 = static_cast<float>(b.torque);
            r.ref1 = static_cast<float>(a.ref);
            r.ref2 = static_cast<float>(b.ref);
            r.amps1 = static_cast<float>(a.amps);
            r.amps2 = static_cast<float>(b.amps);
            r.heat1 = static_cast<float>(a.winding);
            r.heat2 = static_cast<float>(b.winding);
            r.volts = static_cast<float>(benchRig_.supplies ? hwState_.volts[0] : 0.0);
            r.amps  = static_cast<float>(benchRig_.supplies ? hwState_.amps[0] : 0.0);
            r.load  = static_cast<float>(benchRig_.loop > 0.0 ? benchRig_.busy / benchRig_.loop : 0.0);
        }
        if (log_.size() > kLogMostRows + 6000) log_.erase(log_.begin(), log_.begin() + 6000);
    }
    if (force || t - lastPhaseT_ >= kPhaseDt) {
        phase_.push({t, static_cast<float>(wrapAngle(s.th1)), static_cast<float>(wrapAngle(s.th2))});
        lastPhaseT_ = t;
    }
}

// The arms' angles at time t (up to the moment shown), from the trail's samples; false before them.
bool App::poseAt(double t, double& th1, double& th2) const {
    const double now = sim_.time();
    if (t > now || trail_.empty() || t < std::max(trail_[0].t, trailFrom_)) return false;
    const size_t end = countUpTo(trail_, now), i = countUpTo(trail_, t);
    if (i == 0) return false;
    const TrailPoint& a = trail_[i - 1];
    double tb, b1, b2;  // the next sample, or the state shown
    if (i < end) {
        tb = trail_[i].t;
        b1 = trail_[i].th1;
        b2 = trail_[i].th2;
    } else {
        tb = now;
        b1 = sim_.state().th1;
        b2 = sim_.state().th2;
    }
    const double f = tb > a.t ? std::clamp((t - a.t) / (tb - a.t), 0.0, 1.0) : 1.0;
    th1 = a.th1 + f * std::remainder(b1 - a.th1, 2.0 * kPi);  // the short way round
    th2 = a.th2 + f * std::remainder(b2 - a.th2, 2.0 * kPi);
    return true;
}

void App::clearHistory() {
    trail_.clear();
    energy_.clear();
    phase_.clear();
    snaps_.clear();
    replay_    = false;  // the run goes on live from where it is shown
    trailFrom_ = -1.0;
    energyTop_ = 0.0;
}


}  // namespace dpapp
