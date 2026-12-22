// app/agent.cpp - agent mode.
#include "app.hpp"

namespace dpapp {

// ---- Agent mode ------------------------------------------------------------------------------------
// A policy trained by ppo_train.exe (see rl/) drives motors in the pivot and in the joint. It
// runs on the pendulum it was trained on, deciding 50 times a second as in training.
void App::setAgent(bool on) {
    agentOn_           = false;
    frameEnergyNew_    = true;  // the view no longer has to allow for the motors
    agentAction_[0]    = agentAction_[1] = 0.0;
    agentUprightSince_ = -1.0;
    lqrOn_             = false;
    lqrHold_           = 0.0;
    sim_.setDrive(dp::Drive{});
    if (on) {
        chaos_ = false;  // the copies would have no motors
        pollPolicy(true);  // (re)load the file first
        agentOn_ = true;
        if (policyLoaded_) {
            takeOver();
            return;
        }
    }
    runChanged();  // the pendulum swings on, free
}

// Uses another policy file from now on (it is read by the next pollPolicy).
void App::openPolicy(const std::wstring& path) {
    wchar_t     full[MAX_PATH];
    const DWORD n = GetFullPathNameW(path.c_str(), MAX_PATH, full, nullptr);
    policyPath_   = (n > 0 && n < MAX_PATH) ? std::wstring(full, n) : path;
    policyLoaded_ = false;
    policyError_.clear();
    policySeen_ = FILETIME{};
    sim_.setDrive(dp::Drive{});
}

// Reads the policy file when it is new or has changed. Training replaces the file each time it
// finds a better policy, so the agent improves live while ppo_train runs. Looks once a second.
void App::pollPolicy(bool now) {
    const double t = nowSeconds();
    if (!now && t < policyNextCheck_) return;
    policyNextCheck_ = t + 1.0;

    HANDLE f = CreateFileW(policyPath_.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {  // not there (yet), or being replaced: a loaded policy stays in use
        const DWORD err = GetLastError();
        if (!policyLoaded_ && err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND && err != ERROR_SHARING_VIOLATION)
            policyError_ = L"the file cannot be opened";
        return;
    }
    FILETIME      stamp{};
    LARGE_INTEGER size{};
    std::string   bytes;
    bool ok = GetFileTime(f, nullptr, nullptr, &stamp) && GetFileSizeEx(f, &size) && size.QuadPart > 0 &&
              size.QuadPart < (64LL << 20);
    const bool fresh = CompareFileTime(&stamp, &policySeen_) != 0;
    if (ok && fresh) {
        bytes.resize(static_cast<size_t>(size.QuadPart));
        DWORD got = 0;
        ok = ReadFile(f, &bytes[0], static_cast<DWORD>(bytes.size()), &got, nullptr) && got == bytes.size();
    }
    CloseHandle(f);
    if (!fresh) return;
    if (!ok) {
        if (!policyLoaded_) policyError_ = L"the file cannot be read";
        return;
    }
    policySeen_ = stamp;

    rl::Checkpoint ck;
    std::string    error;
    if (!rl::checkpoint_from_bytes(bytes.data(), bytes.size(), ck, error)) {
        if (!policyLoaded_) policyError_ = widen(error);
        return;
    }
    const bool samePend = policyLoaded_ && samePendulum(policy_.cfg.env, ck.cfg.env);
    policy_       = std::move(ck);
    policyLoaded_ = true;
    policyError_.clear();
    balancer_ = policy_.cfg.env.lqr_handover ? rl::Balancer::for_task(policy_.cfg.env) : nullptr;  // designed once
    lqrOn_    = false;
    lqrHold_  = 0.0;
    agentNextControl_ = sim_.time();  // the new policy decides at the next step
    if (agentOn_ && !samePend) takeOver();
    else if (agentOn_) runChanged();
}

// Puts the trained policy's pendulum in place and lets the agent take over the motion as it is
// (or from hanging at rest after a blow-up). R then starts a swing-up from hanging at rest.
void App::takeOver() {
    const dp::Params p = policy_.cfg.env.params();
    params_ = presetParams_ = p;
    sim_.setParams(p);
    preset_ = -1;
    setupTitle_.clear();
    for (int i = 0; i < kPresetCount && preset_ < 0; ++i) {
        const Preset& pr = kPresets[i];
        if (pr.L1 == p.arm[0].length && pr.L2 == p.arm[1].length && pr.ball1 == p.arm[0].bobMass &&
            pr.ball2 == p.arm[1].bobMass && pr.rod1 == p.arm[0].rodMass && pr.rod2 == p.arm[1].rodMass &&
            pr.gravity == p.gravity && pr.friction == p.jointFriction && pr.air == p.airDensity)
            preset_ = i;
    }
    const dp::State s = sim_.diverged() ? dp::State{} : sim_.state();
    initial_ = dp::State{};
    paused_  = false;
    restart(s);
}

// Every control_dt of simulated time the policy reads the angles and angular velocities and
// picks the motor torques, which are then held until its next decision, exactly as in training.
void App::controlMotors() {
    if (!agentActive()) return;
    const double t = sim_.time();
    if (!decisionDue(t, sim_.timeStep(), agentNextControl_)) return;
    lqrOn_ = decide(sim_.state(), lqrHold_, agentAction_);
    sim_.setDrive(rl::drive_for(policy_.cfg.env, agentAction_));

    if (!rl::is_upright(policy_.cfg.env, sim_.state())) agentUprightSince_ = -1.0;
    else if (agentUprightSince_ < 0.0) agentUprightSince_ = t;
}

// Whether the agent decides at time t, for a simulation with time step h; next is when it decides
// next, and moves on when it does.
bool App::decisionDue(double t, double h, double& next) const {
    if (t + 0.5 * h < next) return false;
    const double dt = policy_.cfg.env.control_dt;
    next += dt;
    if (next <= t) next = t + dt;
    return true;
}

// The agent's clipped action for state s: near the top the LQR's, as in training (hold is its
// hysteresis), else the policy's mean action, with no exploration noise. Returns whether the LQR decided.
bool App::decide(const dp::State& s, double& hold, double* action) {
    if (balancer_ && balancer_->in_control(s, hold)) {
        balancer_->act(s, action);
        return true;
    }
    double obs[rl::kObsDim];
    rl::observe(s, obs);
    policy_.obs_norm.normalize(obs, policyObs_.row(0));
    policy_.agent.act(policyObs_, policyAct_, policyWs_);
    rl::clip_action(policy_.cfg.env, policyAct_.row(0), action);
    return false;
}

// Where the agent will take the pendulum over the next `ahead` of simulated time: its poses every
// `every`, appended to out. A copy of the simulation is driven as controlMotors drives the real one,
// with a time step of at least 2 ms, which is plenty for the view.
void App::predictPoses(double ahead, double every, std::vector<PoseSample>& out) {
    dp::Simulation sim = sim_;
    const double   h   = std::max(sim.timeStep(), 0.002);
    sim.setTimeStep(h);
    double next = agentNextControl_, hold = lqrHold_, action[rl::kMaxAct];
    std::copy(agentAction_, agentAction_ + rl::kMaxAct, action);
    const double end = sim.time() + ahead;
    for (double sample = sim.time() + every; sim.time() < end;) {
        if (decisionDue(sim.time(), h, next)) {
            decide(sim.state(), hold, action);
            sim.setDrive(rl::drive_for(policy_.cfg.env, action));
        }
        if (!sim.step()) break;
        if (sim.time() >= sample - 0.5 * h) {
            out.push_back(poseOf(sim));
            sample += every;
        }
    }
}

// Agent mode: the view follows the pendulum. It frames where the pendulum has been over the last
// kTrackBack and where the agent will take it over the next kTrackAhead (both of real time, so they
// stretch with the time scale).
void App::trackPoses() {
    const double t = sim_.time(), back = kTrackBack * timeScale_, ahead = kTrackAhead * timeScale_;
    if (!poseHistory_.empty() && t < poseHistory_.back().t) poseHistory_.clear();
    if (poseHistory_.empty() || t > poseHistory_.back().t) poseHistory_.push_back(poseOf(sim_));
    size_t old = 0;
    while (old < poseHistory_.size() && poseHistory_[old].t < t - back) ++old;
    poseHistory_.erase(poseHistory_.begin(), poseHistory_.begin() + static_cast<std::ptrdiff_t>(old));
    poses_ = poseHistory_;
    predictPoses(ahead, ahead / 30.0, poses_);
    reach_ = posesOutline(rig_, poses_);
}


}  // namespace dpapp
