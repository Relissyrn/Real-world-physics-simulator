// app/loop.cpp - the main loop and simulation control.
#include "lab.hpp"

namespace dpapp {

// ---- Main loop -----------------------------------------------------------------------------------
void App::frame() {
    PROFILE(gProfile.mark(Profile::kWait));
    const double now = nowSeconds();
    double       dt  = lastFrame_ > 0.0 ? std::min(now - lastFrame_, 0.25) : 0.0;
    lastFrame_ = now;
    if (hwnd_ && minimized_ && labOpen_ && lab_->awaited()) lab_->frame(dt);  // (its boards serve pages to a browser)
    if (!hwnd_ || minimized_) return;  // nothing to show: the simulation waits
    if (waited_) {  // woken by input after idling: step one normal frame, not the whole wait
        waited_ = false;
        dt      = std::min(dt, 1.0 / 60.0);
    } else if (dt > 0.0) {
        fps_ = fps_ > 0.0 ? fps_ + (1.0 / dt - fps_) * 0.05 : 1.0 / dt;
    }
    if (labOpen_) {  // everything else waits
        lab_->frame(dt);
    } else if (dropOpen_) {  // the pendulum waits
        dropFrame(dt);
    } else {
        if (agentOn_) pollPolicy(false);
        scrollScrub(dt);
        advance(dt);
        sectionTrack();
        if (poincare_ && !focus_) sectionCompute();
        if (replay_)  // the energy chart keeps the moment shown in sight
            chartEnd_ = std::clamp(chartEnd_, std::max(sim_.time(), chartWindow()), sim_.time() + chartWindow());
    }
    if (!labOpen_) updateHover();
    PROFILE(gProfile.mark(Profile::kSim));
    render(dt);
}

// Between frames: give the CPU back when there is nothing new to show.
void App::idle() {
    if ((minimized_ || occluded_) && labOpen_ && lab_->awaited()) {  // nobody sees it, but somebody waits for what it does
        Sleep(8);
    } else if (minimized_ || (!occluded_ && !animating())) {  // nothing will change until there is input
        waited_ = true;
        WaitMessage();
    } else if (occluded_) {  // hidden: Present does not wait for the display, so don't spin
        Sleep(30);
    } else if (nowSeconds() - lastFrame_ < 0.002) {  // Present did not wait for v-sync (remote desktop, ...)
        Sleep(1);
    }
}

// True while the picture changes without input: the simulation is running or a view is easing.
bool App::animating() const {
    if (!dc_) return true;  // device resources are being recreated
    if (labOpen_) return lab_->animating() || gifRecording_;
    if (dropOpen_) return dropPlaying() || viewMoving() || gifRecording_ || relayout_;
    if (!paused_ && dragBall_ == 0 && !sim_.diverged()) return true;
    return scrubbing_ || viewMoving() || energyTop_ != energyTarget_ || gifRecording_ || relayout_ ||
           (mapOpen_ && !mapDone_ && !mapFailed_) || (poincare_ && !focus_ && !agentOn_ && !secDone_);  // (scrubbing: the chart may scroll)
}

void App::render(double dt) {
    if (!hwnd_ || minimized_) return;
    if (FAILED(createDeviceResources())) return;
    if (occluded_) {  // hidden (the screen is locked, ...): only check whether it shows again
        if (swapChain_->Present(0, DXGI_PRESENT_TEST) == DXGI_STATUS_OCCLUDED) return;
        occluded_ = false;
    }
    computeLayout();
    if (labOpen_) {
        prepareRetained();
        return present([this] { lab_->draw(); });
    }
    updateCamera(dt);
    if (pictureWanted_) {  // a picture shows the window without what the mouse is over
        hoverSlider_ = hoverButton_ = hoverGizmo_ = hoverDrop_ = -1;
        hoverBall_                              = 0;
        hoverChart_                             = false;
        hoverSpot_                              = Spot{};
        tipItem_                                = -1;
    }
    const bool world = dropOpen_ ? drawDropWorld() : drawWorld();  // the 3D view, straight into the back buffer
    PROFILE(gProfile.mark(Profile::kWorld));

    prepareRetained();
    present([&] {
        background_->SetStartPoint(D2D1::Point2F(0.0f, 0.0f));
        background_->SetEndPoint(D2D1::Point2F(0.0f, clientH_));
        if (!world) fillRect(canvas_, hex(theme::kViewBottom));
        drawCanvas();
        PROFILE(dc_->Flush(); gProfile.mark(Profile::kOverlay));
        if (!focus_) {
            dc_->FillRectangle(D2D1::RectF(0.0f, canvas_.bottom, panel_.left, clientH_), background_);
            if (canvas_.left > 0.0f) dc_->FillRectangle(D2D1::RectF(0.0f, 0.0f, canvas_.left, canvas_.bottom), background_);
            if (benchOpen_) drawBoard();
            else if (dropOpen_) drawDropHeights(energyRect_);
            else drawEnergyChart(energyRect_);
            PROFILE(dc_->Flush(); gProfile.mark(Profile::kEnergy));
            if (benchOpen_) drawShelf();
            else if (dropOpen_) drawDropForces(phaseRect_);
            else drawPhasePlot(phaseRect_);
            PROFILE(dc_->Flush(); gProfile.mark(Profile::kPhase));
            drawPanel();
            if (benchOpen_) drawCarried();
            if (!pictureWanted_ && !gifRecording_) drawTooltip();  // (a tooltip's card is over the 3D view)
            PROFILE(dc_->Flush(); gProfile.mark(Profile::kPanel));
        }
        if (mapOpen_) {
            mapUpdate(dt);
            drawMap();
        }
    });
}

// One picture of the window: what 'content' draws, with the help and a notice over it. It is saved if that was asked for.
void App::present(const std::function<void()>& content) {
    dc_->BeginDraw();
    dc_->SetTransform(D2D1::Matrix3x2F::Identity());
    content();
    if (showHelp_) drawHelp();
    if (!pictureWanted_ && !gifRecording_) drawNotice();

    HRESULT hr = dc_->EndDraw();
    PROFILE(gProfile.mark(Profile::kEndDraw));
    if (SUCCEEDED(hr) && pictureWanted_) {
        pictureWanted_ = false;
        savePicture();
    }
    if (SUCCEEDED(hr) && gifRecording_) captureGifFrame();
    if (SUCCEEDED(hr)) {
        hr = swapChain_->Present(1, 0);  // waits for the display's next refresh
        if (hr == DXGI_STATUS_OCCLUDED) occluded_ = true;
    }
    PROFILE(gProfile.mark(Profile::kPresent); gProfile.endFrame(nowSeconds()));
    if (FAILED(hr)) discardDeviceResources();  // the device was lost (driver update, ...): made again next frame
    if (++frameCounter_ % 16 == 0) trimTextCache(false);
}

// ---- Simulation control --------------------------------------------------------------------------
void App::loadPreset(int index) {
    if (benchOpen_) openBench(false);
    pushUndo(std::wstring(kPresets[index].name) + L" preset", true);
    if (agentOn_) setAgent(false);  // presets show the free pendulum
    preset_ = index;
    setupTitle_.clear();
    const Preset& pr = kPresets[index];
    dp::Params p;
    p.arm[0].length  = pr.L1;
    p.arm[1].length  = pr.L2;
    p.arm[0].bobMass = pr.ball1;
    p.arm[1].bobMass = pr.ball2;
    p.arm[0].rodMass = pr.rod1;
    p.arm[1].rodMass = pr.rod2;
    p.gravity        = pr.gravity;
    p.jointFriction  = pr.friction;
    p.airDensity     = pr.air;
    dp::applyRealMaterials(p);
    params_ = presetParams_ = p;
    sim_.setParams(p);

    dp::State s;
    s.th1 = pr.th1 * kPi / 180.0;
    s.th2 = pr.normalMode ? s.th1 * dp::normalModes(sim_.model()).shape[0] : pr.th2 * kPi / 180.0;
    initial_ = s;
    restart(s);
}

void App::restart(const dp::State& s) {
    sim_.reset(s);
    log_.clear();
    steps_ = 0;
    poseHistory_.clear();
    trackTime_         = -1.0;  // follow it from where it starts, also while paused
    frameEnergyNew_    = true;
    accumulator_       = 0.0;
    agentNextControl_  = 0.0;  // the agent decides afresh at once
    agentUprightSince_ = -1.0;
    lqrOn_             = false;
    lqrHold_           = 0.0;
    if (benchOpen_) {  // switched on afresh, everything cold
        hwState_ = hw::State{};
        pulls_.clear();
        pullNext_ = 0;
        pull_     = Pull{0, 0, 0.0f, 0.0f};
    }
    clearHistory();
    record(true);
}

void App::advance(double realDt) {
    if (paused_ || dragBall_ != 0 || sim_.diverged() || realDt <= 0.0) {
        accumulator_ = 0.0;
        return;
    }
    accumulator_ += std::min(realDt, 0.1) * timeScale_;
    const double start = nowSeconds();
    int steps = 0;
    while (accumulator_ >= sim_.timeStep()) {  // (a replay may change the time step as it was changed)
        const double h = sim_.timeStep();
        if (!stepOnce()) {  // numerical blow-up: the panel and canvas report it
            accumulator_ = 0.0;
            break;
        }
        accumulator_ -= h;
        // Never spend more than ~25 ms per frame on physics; drop the backlog instead.
        if ((++steps & 255) == 0 && nowSeconds() - start > 0.025) {
            accumulator_ = 0.0;
            break;
        }
    }
}

// Steps on by about `seconds` of simulated time (at least one step), and pauses.
void App::singleStep(double seconds) {
    paused_      = true;
    accumulator_ = 0.0;
    const double end = sim_.time() + seconds;
    do {
        if (!stepOnce()) break;
    } while (sim_.time() + 0.5 * sim_.timeStep() <= end);
}

// Whether the bench's motors, electronics and program are in the very same state.
static bool sameHardware(const hw::State& a, const hw::State& b) {
    for (int j = 0; j < 2; ++j) {
        const hw::AxisState &p = a.a[j], &q = b.a[j];
        if (p.i != q.i || p.phi != q.phi || p.v != q.v || p.turn != q.turn || p.winding != q.winding || p.ref != q.ref || p.torque != q.torque)
            return false;
    }
    return a.noise == b.noise && a.next == b.next && a.used[0] == b.used[0] && a.volts[0] == b.volts[0];
}

// One time step: the agent decides if it is due (or the bench's hardware does its part), then the
// physics moves on. A live run is recorded.
// A replay goes on as the run went before: at each snapshot ahead it takes that over, so that what
// was changed there (a parameter, the integrator, the motors) is changed again, and after the last one
// it is live.
bool App::stepOnce() {
    if (chaos_) syncTwins();
    const double h = sim_.timeStep();
    if (benchOpen_) driveBench();
    else controlMotors();
    if (!sim_.step()) return false;
    if (chaos_) stepTwins(h);
    ++steps_;
    if (!replay_) {
        record(false);
    } else if (nextSnap_ < snaps_.size() && snaps_[nextSnap_].step <= steps_) {
        // The replay must arrive at each snapshot exactly (app_tests checks the count; a build with
        // DP_REPLAY_CHECK shows it in the panel).
        const Snapshot&  ahead = snaps_[nextSnap_];
        const dp::State &a = sim_.state(), &b = ahead.sim.state();
        ++gReplayChecks;
        if (ahead.step != steps_ || sim_.time() != ahead.t || a.th1 != b.th1 || a.th2 != b.th2 || a.w1 != b.w1 ||
            a.w2 != b.w2 || a.dissipated != b.dissipated || sim_.flips(0) != ahead.sim.flips(0) ||
            sim_.flips(1) != ahead.sim.flips(1) || sim_.motorWork() != ahead.sim.motorWork() ||
            (ahead.hardware && ahead.bench == benchShared_ && !sameHardware(hwState_, *ahead.hardware)))  // (a part changed at that very step is new)
            ++gReplayMisses;
        load(snaps_[nextSnap_]);
        if (++nextSnap_ == snaps_.size()) replay_ = false;
    }
    if (chaos_) twinMain_ = sim_.state();  // (a replay's snapshot is the very state it stepped to)
    return true;
}


}  // namespace dpapp
