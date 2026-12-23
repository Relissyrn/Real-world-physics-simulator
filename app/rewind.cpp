// app/rewind.cpp - rewind and scrubbing along the chart.
#include "app.hpp"

namespace dpapp {

// ---- Rewind ----------------------------------------------------------------------------------------
// Snapshots of the last minute of the run let it be shown as it was at any moment since, and go on
// from there exactly as it went before: the simulation is deterministic.

// Keeps the run as it is now, to rewind to (in place of a snapshot of the same step: what was
// changed since).
void App::snapshot() {
    Snapshot s;
    s.t    = sim_.time();
    s.step = steps_;
    s.sim  = sim_;
    std::copy(agentAction_, agentAction_ + rl::kMaxAct, s.action);
    s.nextControl  = agentNextControl_;
    s.uprightSince = agentUprightSince_;
    s.lqrHold      = lqrHold_;
    s.agentOn      = agentOn_;
    s.lqrOn        = lqrOn_;
    s.trailFrom    = trailFrom_;
    if (benchOpen_) {
        s.bench    = benchShared_;
        s.hardware = std::make_shared<const hw::State>(hwState_);
    }
    if (!snaps_.empty() && snaps_.back().step == steps_) snaps_.back() = s;
    else snaps_.push(s);
    lastSnapT_ = s.t;
}

// Puts the run back as it was at snapshot s: the sliders show its parameters.
void App::load(const Snapshot& s) {
    bool same = agentOn_ == s.agentOn;
    for (int id = kGravity; id <= kAir && same; ++id) same = readParam(params_, id) == readParam(s.sim.params(), id);
    if (!same) frameEnergyNew_ = true;  // frame the view for it, as when it was changed
    sim_    = s.sim;
    steps_  = s.step;
    params_ = sim_.params();
    std::copy(s.action, s.action + rl::kMaxAct, agentAction_);
    agentNextControl_  = s.nextControl;
    agentUprightSince_ = s.uprightSince;
    lqrHold_           = s.lqrHold;
    agentOn_           = s.agentOn;
    lqrOn_             = s.lqrOn;
    trailFrom_         = s.trailFrom;
    if (benchOpen_ && s.bench && s.hardware) benchLoad(s);
}

// Shows the run at simulated time t, or as near as the recording goes: the snapshot before t, run on
// to it. Everything after it stays recorded, to replay or to go back to.
void App::seek(double t) {
    if (snaps_.empty() || dragBall_) return;
    if (!replay_) {  // where the run has got to: the end of the recording
        snapshot();
        chartEnd_ = std::max(sim_.time(), chartWindow());
    }
    t = std::clamp(t, snaps_[0].t, snaps_.back().t);
    const size_t i = std::max<size_t>(countUpTo(snaps_, t), 1) - 1;
    load(snaps_[i]);
    nextSnap_    = i + 1;
    replay_      = nextSnap_ < snaps_.size();
    accumulator_ = 0.0;
    while (replay_ && sim_.time() + 0.5 * sim_.timeStep() <= t)
        if (!stepOnce()) break;
}

void App::stepBack(double seconds) {
    if (snaps_.empty() || dragBall_) return;
    paused_ = true;
    seek(sim_.time() - seconds);
}

// Back to where the run had got to.
void App::goLive() {
    if (replay_) seek(snaps_.back().t);
}

// The run has just been changed (a parameter, the integrator, the motors): the change is kept, to
// rewind through. Changed in the past, the run drops the future it had and goes on live from there.
void App::runChanged() {
    if (replay_) {
        replay_ = false;
        const double t    = sim_.time();
        const double none = -std::numeric_limits<double>::infinity();
        snaps_.keep(nextSnap_);
        trail_.keep(countUpTo(trail_, t));
        energy_.keep(countUpTo(energy_, t));
        phase_.keep(countUpTo(phase_, t));
        lastTrailT_  = trail_.empty() ? none : trail_.back().t;
        lastEnergyT_ = energy_.empty() ? none : energy_.back().t;
        lastPhaseT_  = phase_.empty() ? none : phase_.back().t;
        if (benchOpen_) {  // the pulls to come were in that future; one going on ends here
            while (!pulls_.empty() && pulls_.back().step >= steps_) pulls_.pop_back();
            if (!pulls_.empty() && pulls_.back().ball) pulls_.push_back({steps_, 0, 0.0f, 0.0f});
            pullNext_ = pulls_.size();
            pull_     = Pull{steps_, 0, 0.0f, 0.0f};
        }
    }
    snapshot();
}

// The time at the energy chart's right edge: it moves on with the run, and keeps still while the past
// is shown (frame() keeps the moment shown in sight).
double App::chartEnd() const { return replay_ ? chartEnd_ : std::max(sim_.time(), chartWindow()); }

double App::chartTimeAt(float x) const {
    const D2D1_RECT_F p = chartPlot();
    return chartEnd() + (static_cast<double>(x - p.left) / (p.right - p.left) - 1.0) * chartWindow();
}

// Whether the mouse at (x, y) is over the energy chart's plot, where dragging rewinds.
bool App::overChart(float x, float y) const {
    if (benchOpen_) {
        const D2D1_RECT_F p = scopePlot();
        return p.right - p.left > 20.0f && x >= p.left - 4.0f && x <= p.right + 4.0f && y >= p.top - 4.0f && y <= scopeRect().bottom;
    }
    if (focus_ || energyRect_.right - energyRect_.left < 160.0f) return false;  // (not drawn)
    const D2D1_RECT_F p = dropOpen_ ? dropHeightPlot() : energyPlot(energyRect_);
    if (p.right - p.left < 20.0f || p.bottom - p.top < 20.0f) return false;
    return x >= p.left - 4.0f && x <= p.right + 4.0f && y >= p.top - 8.0f && y <= energyRect_.bottom;
}

// Dragging along the energy chart shows the run at the time under the mouse, paused; let go, it goes
// on from there (if it was running), replaying what it did.
void App::beginScrub(float x) {
    scrubbing_   = true;
    bool& paused = dropOpen_ ? dropPaused_ : paused_;
    scrubPaused_ = paused;
    paused       = true;
    SetCapture(hwnd_);
    scrubTo(x);
}

void App::scrubTo(float x) {
    if (dropOpen_) {
        dropT_ = dropTimeAt(x);
        return;
    }
    const D2D1_RECT_F p = chartPlot();
    seek(chartTimeAt(std::clamp(x, p.left, p.right)));
}

void App::endScrub() {
    if (!scrubbing_) return;
    scrubbing_ = false;
    if (dropOpen_) {
        dropPaused_ = scrubPaused_;
        return;
    }
    paused_      = scrubPaused_;
    accumulator_ = 0.0;
}

// Held beyond either end of the chart, the mouse scrolls it through the recording: faster further out.
void App::scrollScrub(double dt) {
    if (!scrubbing_ || !replay_ || dt <= 0.0) return;
    const D2D1_RECT_F p    = chartPlot();
    const float       over = mouseX_ < p.left ? mouseX_ - p.left : mouseX_ > p.right ? mouseX_ - p.right : 0.0f;
    if (over == 0.0f) return;
    const double wide  = chartWindow();
    const double hi    = std::max(snaps_.back().t, wide);  // the chart as the run had got to
    const double lo    = std::min(hi, std::max(wide, snaps_[0].t + wide));  // the oldest snapshot
    const double speed = wide * std::clamp(std::fabs(over) / 100.0, 0.1, 1.5);  // s per s
    chartEnd_ = std::clamp(chartEnd_ + (over < 0.0f ? -speed : speed) * dt, lo, hi);
    scrubTo(mouseX_);
}


}  // namespace dpapp
