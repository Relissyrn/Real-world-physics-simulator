// app/bench.cpp - the hardware bench: in and out of it, what is on it, how it drives the pendulum, and its sliders.
#include "app.hpp"

namespace dpapp {

// ---- The two runs ------------------------------------------------------------------------------------------
// The bench has a run of its own, with its pendulum, time, trail, rewind, undo and view, and so has the pendulum
// without hardware. One of them is shown; the other waits here.
struct App::RunKept {
    dp::Simulation     sim;
    dp::Params         params, presetParams;
    dp::State          initial;
    int                preset = -1;
    std::wstring       title, note;
    double             timeScale = 1.0;
    bool               paused    = false;
    Ring<TrailPoint>   trail{kTrailCount};
    Ring<EnergySample> energy{kEnergyCount};
    Ring<PhasePoint>   phase{kPhaseCount};
    Ring<Snapshot>     snaps{kSnapCount};
    double             lastTrailT = 0.0, lastEnergyT = 0.0, lastPhaseT = 0.0, lastSnapT = 0.0, trailFrom = -1.0;
    uint64_t           steps    = 0;
    bool               replay   = false;
    size_t             nextSnap = 0;
    double             chartEnd = 0.0, energyTop = 0.0, energyTarget = 0.0;
    std::vector<LogRow>     log;
    std::vector<UndoRecord> undo, redo;
    // the agent, the copies and the section are the pendulum's only
    bool   agentOn = false, lqrOn = false, chaos = false, poincare = false;
    double action[rl::kMaxAct] = {}, nextControl = 0.0, uprightSince = -1.0, lqrHold = 0.0;
    // the view and the panel
    View   view, viewGoal;
    bool   viewReady = false, ortho = false, autoOrtho = false, autoFrame = true, cameraView = true;
    int    axisView    = 0;
    double frameEnergy = 0.0;
    float  contentH = 900.0f, fullH = 900.0f, scroll = 0.0f;
};

void App::swapRuns(RunKept& r) {
    using std::swap;
    swap(sim_, r.sim);
    swap(params_, r.params);
    swap(presetParams_, r.presetParams);
    swap(initial_, r.initial);
    swap(preset_, r.preset);
    swap(setupTitle_, r.title);
    swap(setupNote_, r.note);
    swap(timeScale_, r.timeScale);
    swap(paused_, r.paused);
    swap(trail_, r.trail);
    swap(energy_, r.energy);
    swap(phase_, r.phase);
    swap(snaps_, r.snaps);
    swap(lastTrailT_, r.lastTrailT);
    swap(lastEnergyT_, r.lastEnergyT);
    swap(lastPhaseT_, r.lastPhaseT);
    swap(lastSnapT_, r.lastSnapT);
    swap(trailFrom_, r.trailFrom);
    swap(steps_, r.steps);
    swap(replay_, r.replay);
    swap(nextSnap_, r.nextSnap);
    swap(chartEnd_, r.chartEnd);
    swap(energyTop_, r.energyTop);
    swap(energyTarget_, r.energyTarget);
    swap(log_, r.log);
    swap(undo_, r.undo);
    swap(redo_, r.redo);
    swap(agentOn_, r.agentOn);
    swap(lqrOn_, r.lqrOn);
    swap(chaos_, r.chaos);
    swap(poincare_, r.poincare);
    swap(agentAction_, r.action);
    swap(agentNextControl_, r.nextControl);
    swap(agentUprightSince_, r.uprightSince);
    swap(lqrHold_, r.lqrHold);
    swap(view_, r.view);
    swap(viewGoal_, r.viewGoal);
    swap(viewReady_, r.viewReady);
    swap(ortho_, r.ortho);
    swap(autoOrtho_, r.autoOrtho);
    swap(autoFrame_, r.autoFrame);
    swap(cameraView_, r.cameraView);
    swap(axisView_, r.axisView);
    swap(frameEnergy_, r.frameEnergy);
    swap(panelContentH_, r.contentH);
    swap(panelFullH_, r.fullH);
    swap(panelScroll_, r.scroll);
}

void App::openBench(bool on) {
    if (on == benchOpen_ || dragBall_ || scrubbing_ || activeSlider_ >= 0 || nav_ != Nav::None || grab_.spot.what != Spot::kNothing) return;
    if (typing_ >= 0 && !endTyping(true)) endTyping(false);
    if (on && dropOpen_) openDrop(false);
    // What is not shown any more cannot be hit.
    for (int i = 0; i < kParamCount; ++i) sliderRow_[i] = sliderHit_[i] = sliderValue_[i] = D2D1_RECT_F{};
    for (D2D1_RECT_F& r : buttonRect_) r = D2D1_RECT_F{};
    phaseMode_[0] = phaseMode_[1] = D2D1_RECT_F{};
    hoverSlider_ = hoverButton_ = hoverGizmo_ = hoverPhaseMode_ = tipItem_ = noteSlider_ = -1;
    hoverBall_  = 0;
    hoverChart_ = false;
    hoverSpot_  = Spot{};
    // For the settings, which keep both.
    if (on) pendulumSetup_ = pendulumSetupLines();
    else benchSetup_ = setupText(true, setupName(), &initial_);
    const bool first = !otherRun_;
    if (first) otherRun_ = std::make_shared<RunKept>();
    swapRuns(*otherRun_);
    benchOpen_ = on;
    // What goes with neither run starts afresh.
    mapOpen_ = pushIn_ = track_ = closeUp_ = false;
    accumulator_ = 0.0;
    undoGroup_   = -1;
    trackTime_   = -1.0;
    twinsSeeded_ = secSeeded_ = false;
    section_.clear();
    poseHistory_.clear();
    std::fill(std::begin(frameKey_), std::end(frameKey_), 0.0f);
    energyKey_ = phaseKey_ = ChunkKey{};  // (the charts' curves are made for the other run's samples)
    relayout_  = true;
    if (on && first) {
        const bool quiet = undoQuiet_;
        undoQuiet_       = true;
        const std::wstring notice = notice_;
        if (benchSetup_.find(L"part = ") == std::wstring::npos || !loadSetupText(benchSetup_, L"", L"The bench as it was left")) loadStarter(0);
        else notice_ = notice;  // (quietly)
        undoQuiet_ = quiet;
        undo_.clear();
        redo_.clear();
    }
}

// ---- What is on the bench -------------------------------------------------------------------------------------
// Puts a bench and its pendulum there, and starts it.
void App::benchStart(const hw::Bench& b, const dp::Params& p, const dp::State& s, const std::wstring& title, const std::wstring& note) {
    pushUndo(title, true);
    bench_      = b;
    wirePicked_ = false;
    allValues_  = false;
    const hw::Part* motor = bench_.actuator(0) ? bench_.actuator(0) : bench_.actuator(1);
    picked_     = motor ? motor->id : 0;
    preset_     = -1;
    setupTitle_ = title;
    setupNote_  = note;
    params_     = p;
    benchRebuild();
    presetParams_ = params_;
    sim_.setParams(params_);
    sim_.setIntegrator(dp::Integrator::RK4);
    sim_.setTimeStep(hw::kTimeStep);
    timeScale_   = 1.0;
    initial_     = s;
    boardFitted_ = true;
    restart(s);
}

void App::loadStarter(int i) {
    const hw::Starter& s = hw::kStarters[std::clamp(i, 0, hw::kStarterCount - 1)];
    dp::State          at;
    at.th1 = s.th1 * hw::kDeg;
    at.th2 = s.th2 * hw::kDeg;
    benchStart(hw::starterBench(s), hw::starterPendulum(s), at, widen(s.name), widen(s.blurb));
    paused_ = false;
}

// The rig as it is simulated, and what the review has to say, from what is on the bench now.
void App::benchRebuild() {
    benchRig_         = hw::makeRig(bench_, params_);
    params_.elbowMass = benchRig_.elbowMass;
    findings_         = hw::review(bench_, benchRig_);
    benchShared_      = std::make_shared<const hw::Bench>(bench_);
    if (!pickedPart()) pickPart(0);
    if (wirePicked_ && std::find(bench_.wires.begin(), bench_.wires.end(), pickedWire_) == bench_.wires.end()) wirePicked_ = false;
}

void App::benchChanged() {
    const hw::Rig was = benchRig_;
    benchRebuild();
    hw::carryOver(was, benchRig_, hwState_);
    sim_.setParams(params_);
    runChanged();
}

void App::benchPlaced() { benchShared_ = std::make_shared<const hw::Bench>(bench_); }

// The bench as it was at a snapshot. (Its cards stay where they are now.)
void App::benchLoad(const Snapshot& s) {
    hwState_ = *s.hardware;
    pullNext_ = static_cast<size_t>(std::upper_bound(pulls_.begin(), pulls_.end(), s.step,
                                                     [](uint64_t step, const Pull& p) { return step < p.step; }) -
                                    pulls_.begin());
    pull_ = pullNext_ > 0 ? pulls_[pullNext_ - 1] : Pull{0, 0, 0.0f, 0.0f};
    if (s.bench == benchShared_) return;
    const hw::Bench now = bench_;
    bench_              = *s.bench;
    bool moved          = false;
    for (hw::Part& p : bench_.parts)
        if (const hw::Part* q = now.find(p.id); q && (q->x != p.x || q->y != p.y)) {
            p.x   = q->x;
            p.y   = q->y;
            moved = true;
        }
    benchRebuild();
    if (!moved) benchShared_ = s.bench;
}

void App::pickPart(int id) {
    wirePicked_ = false;
    if (id == picked_) return;
    if (typing_ >= kBenchPart0) endTyping(false);
    if (undoGroup_ >= kBenchPart0) undoGroup_ = -1;
    picked_    = id;
    allValues_ = false;
    if (noteSlider_ >= kBenchPart0) noteSlider_ = -1;
    for (int i = 0; i < kParamCount; ++i)
        if (i < kBench0 || i >= kBenchPart0) sliderRow_[i] = sliderHit_[i] = sliderValue_[i] = D2D1_RECT_F{};
}

// Takes the part or the wire that is picked off the bench.
void App::removePicked() {
    if (wirePicked_) {
        pushUndo(L"unplugging a wire", false);
        hw::unplug(bench_, pickedWire_);
        wirePicked_ = false;
    } else if (const hw::Part* p = pickedPart(); p && p->id != 0) {
        pushUndo(L"taking the " + widen(p->info().name) + L" away", false);
        const int id = p->id;
        pickPart(0);
        hw::removePart(bench_, id);
    } else {
        showNotice(L"Click a part or a wire first: Delete takes it off the bench", false);
        return;
    }
    benchChanged();
}

// Motors and servos do the same work: either can take the other's place.
static int family(int kind) { return kind == hw::kServo ? int{hw::kMotor} : kind; }

void App::swapPicked(int step) {
    const hw::Part* p = pickedPart();
    if (!p || p->id == 0) return;
    const int kind = p->info().kind;
    int       item = p->item;
    do {  // the next of its kind, going round
        item = (item + (step < 0 ? hw::kItemCount - 1 : 1)) % hw::kItemCount;
    } while (hw::kCatalogue[item].kind != kind);
    if (item == p->item) return;
    pushUndo(L"swapping the " + widen(p->info().name), false);
    if (typing_ >= kBenchPart0) endTyping(false);
    picked_ = hw::swapPart(bench_, p->id, item);
    benchChanged();
}

// A click on the shelf: the part takes the place of the one picked if that does the same work, else it is added and
// wired up as far as it goes.
void App::addItem(int item) {
    const hw::Item& it   = hw::kCatalogue[item];
    const hw::Part* was  = pickedPart();
    const bool      goes = it.kind == hw::kMotor || it.kind == hw::kServo || it.kind == hw::kSensor;  // on a joint
    if (!was || was->id == 0 || family(was->info().kind) != family(it.kind)) {
        was = nullptr;
        const hw::Part* only = nullptr;  // the only computer or supply there is
        int             n    = 0;
        for (const hw::Part& p : bench_.parts)
            if (p.info().kind == it.kind) only = &p, ++n;
        if (n == 1 && (it.kind == hw::kComputer || it.kind == hw::kPower)) was = only;
        const bool sensor = it.kind == hw::kSensor;
        if (goes && bench_.onJoint(0, sensor) && bench_.onJoint(1, sensor)) {
            showNotice(std::wstring(L"Both joints have a ") + (sensor ? L"sensor" : L"motor") + L": drag this one onto the one it is to replace",
                       false);
            return;
        }
    }
    if (typing_ >= kBenchPart0) endTyping(false);
    if (was) {
        if (was->item == item) return;
        const std::wstring name = widen(was->info().name);
        pushUndo(L"swapping the " + name, false);
        picked_ = hw::swapPart(bench_, was->id, item);
        showNotice(L"The " + widen(it.name) + L" takes the place of the " + name, false);
    } else {
        pushUndo(L"adding the " + widen(it.name), false);
        const int id = hw::addPart(bench_, item);
        hw::wireUp(bench_, id);
        pickPart(id);
    }
    benchChanged();
}

// Puts a part on a joint: one from the shelf (id < 0), or one that is on the bench. What is there gives way.
void App::putOnJoint(int item, int id, int joint) {
    const std::wstring name = widen(hw::kCatalogue[item].name), where = joint ? L" on the elbow" : L" on the shoulder";
    pushUndo(L"mounting the " + name + where, false);
    if (id < 0) {
        const bool sensor = hw::kCatalogue[item].kind == hw::kSensor;
        if (const hw::Part* there = bench_.onJoint(joint, sensor)) {
            id = hw::swapPart(bench_, there->id, item);
        } else {
            id = hw::addPart(bench_, item);
            hw::mount(bench_, id, joint);
            hw::wireUp(bench_, id, joint);
        }
    } else {  // from the other joint: what is there takes its place
        const hw::Part* there = bench_.onJoint(joint, hw::kCatalogue[item].kind == hw::kSensor);
        const int       other = there && there->id != id ? there->id : -1, from = bench_.jointOf(id);
        hw::mount(bench_, id, joint);
        if (other >= 0 && from >= 0) hw::mount(bench_, other, from);
    }
    pickPart(id);
    showNotice(L"The " + name + L" is" + where + L" now", false);
    benchChanged();
}

// ---- Driving the pendulum ---------------------------------------------------------------------------------------
void App::driveBench() {
    while (pullNext_ < pulls_.size() && pulls_[pullNext_].step <= steps_) pull_ = pulls_[pullNext_++];
    dp::Drive u = hw::step(benchRig_, hwState_, sim_.state(), sim_.time());
    if (pull_.ball) {
        const dp::Drive hand = pullDrive();
        u.shoulder += hand.shoulder;
        u.elbow += hand.elbow;
    }
    sim_.setDrive(u);
}

// The mouse holds the ball by a damped spring, stiff enough to move the pendulum about 2 swings a second, and pulls with
// at most four times its weight. (As torques: what a force at the ball does to each arm.)
dp::Drive App::pullDrive() const {
    const dp::Params& p  = sim_.params();
    const dp::State&  s  = sim_.state();
    const double      c1 = p.arm[0].length * std::cos(s.th1), s1 = p.arm[0].length * std::sin(s.th1);
    const double      c2 = p.arm[1].length * std::cos(s.th2), s2 = p.arm[1].length * std::sin(s.th2);
    const double      on = pull_.ball == 2 ? 1.0 : 0.0;
    const double      x = s1 + on * s2, y = -c1 - on * c2, vx = c1 * s.w1 + on * c2 * s.w2, vy = s1 * s.w1 + on * s2 * s.w2;
    const double      mass = p.arm[0].bobMass + p.arm[0].rodMass + p.arm[1].bobMass + p.arm[1].rodMass + p.elbowMass, omega = 12.0;
    double            fx = mass * omega * (omega * (pull_.x - x) - 1.2 * vx), fy = mass * omega * (omega * (pull_.y - y) - 1.2 * vy);
    const double      force = std::hypot(fx, fy), most = 4.0 * mass * std::max(p.gravity, 3.0);
    if (force > most) {
        fx *= most / force;
        fy *= most / force;
    }
    const double q1 = fx * c1 + fy * s1, q2 = on * (fx * c2 + fy * s2);
    return {q1 + q2, q2};
}

// From the next step on the mouse pulls there (ball 0: it lets go). Kept, so that a replay pulls the same way.
void App::pullTo(int ball, float x, float y) {
    if (replay_) runChanged();
    const Pull p{steps_, ball, x, y};
    if (!pulls_.empty() && pulls_.back().step >= steps_) pulls_.back() = p;
    else pulls_.push_back(p);
    pullNext_ = pulls_.size() - 1;
}

void App::benchWithin(dp::State& s) const {
    auto kept = [](const hw::Axis& a, double q) {
        if (!a.mounted || !a.limited()) return q;
        const double off = std::remainder(q - 0.5 * (a.low + a.high), dp::kTwoPi), half = 0.5 * (a.high - a.low);
        return q - off + std::clamp(off, -half, half);
    };
    const double elbow = kept(benchRig_.axis[1], s.th2 - s.th1);
    s.th1              = kept(benchRig_.axis[0], s.th1);
    if (benchRig_.axis[1].mounted && benchRig_.axis[1].limited()) s.th2 = s.th1 + elbow;
}

// ---- The sliders ---------------------------------------------------------------------------------------------------
const hw::Field* App::benchField(int id) const {
    if (id < kBench0 || id >= kParamCount) return nullptr;
    if (id < kBenchPart0) return &hw::kProgramFields[id - kBench0];
    const hw::Part* p = pickedPart();
    if (!p) return nullptr;
    int              n = 0;
    const hw::Field* f = hw::fieldsOf(p->info().kind, n);
    const int        i = id - kBenchPart0;
    return f && i < n && hw::fieldApplies(p->info(), i) ? f + i : nullptr;
}

double App::benchValue(int id) const {
    if (!benchField(id)) return 0.0;
    return id < kBenchPart0 ? bench_.program.g[id - kBench0] : pickedPart()->v[id - kBenchPart0];
}

double App::benchUsual(int id) const {
    static const hw::Program kUsual;
    if (!benchField(id)) return 0.0;
    return id < kBenchPart0 ? kUsual.g[id - kBench0] : pickedPart()->info().v[id - kBenchPart0];
}

void App::setBenchValue(int id, double v) {
    const hw::Field* f = benchField(id);
    if (!f) return;
    v = std::clamp(v, f->lo, f->hi);
    if (v == benchValue(id)) return;
    const double now = nowSeconds();
    if (!(undoGroup_ == id && (activeSlider_ == id || now - undoGroupT_ < 1.5))) {
        pushUndo(widen(f->label), false);
        undoGroup_ = id;
    }
    undoGroupT_ = now;
    if (id < kBenchPart0) {
        bench_.program.g[id - kBench0] = v;
    } else {
        hw::setPartValue(*pickedPart(), id - kBenchPart0, v);
        hw::dropLooseWires(bench_);  // (a driver may have lost a channel)
    }
    benchChanged();
}

SliderSpec App::specOf(int id) const {
    if (id < kBench0) return kSliders[id];
    const hw::Field* f = benchField(id);
    if (!f) return {L"", 0.0, 1.0, Mapping::Linear, 1.0, 0.0, -1.0};
    std::wstring& label = benchLabel_[id - kBench0];
    label               = widen(f->label);
    return {label.c_str(), f->lo, f->hi, f->log && f->lo > 0.0 ? Mapping::Log : Mapping::Linear, 1.0, 0.0,
            id >= kBenchPart0 ? benchUsual(id) : f->lo - 1.0};
}

std::wstring App::textOf(int id, double v) const {
    if (id < kBench0) return valueText(id, v);
    const hw::Field* f = benchField(id);
    return f ? fieldText(*f, v) : std::wstring();
}

// ---- A field's values as text -------------------------------------------------------------------------------------
namespace {
// The unit a value is written in, and how many of the field's own units that is.
struct Written {
    const wchar_t* unit;
    double         scale = 1.0;
    bool           whole = false;  // without decimals
};

Written writtenIn(const hw::Field& f, double v) {
    const double a = std::fabs(v);
    switch (f.unit) {
    case hw::uVolt:           return {L"V"};
    case hw::uAmp:            return a > 0.0 && a < 0.9995 ? Written{L"mA", 0.001} : Written{L"A"};
    case hw::uOhm:            return {U_OHM};
    case hw::uMilliohm:       return {L"m" U_OHM};
    case hw::uMillihenry:     return {L"mH"};
    case hw::uNewtonMetre:    return a > 0.0 && a < 0.09995 ? Written{L"mN" U_DOT L"m", 0.001} : Written{L"N" U_DOT L"m"};
    case hw::uRpm:            return {L"rpm"};
    case hw::uRatio:          return {L": 1"};
    case hw::uDegree:         return {U_DEG};
    case hw::uGram:           return a >= 999.5 ? Written{L"kg", 1000.0} : Written{L"g"};
    case hw::uGramCm2:        return {L"g" U_DOT L"cm" U_SQ};
    case hw::uCounts:         return {L"", 1.0, true};
    case hw::uKelvinPerWatt:  return {L"K/W"};
    case hw::uCelsius:        return {U_DEG L"C"};
    case hw::uHertz:          return a >= 9999.5 ? Written{L"kHz", 1000.0} : Written{L"Hz"};
    case hw::uKilohertz:      return {L"kHz"};
    case hw::uMegahertz:      return a >= 999.5 ? Written{L"GHz", 1000.0} : Written{L"MHz"};
    case hw::uMicrosecond:    return a >= 999.5 ? Written{L"ms", 1000.0} : Written{U_MICRO L"s"};
    case hw::uMillisecond:    return {L"ms"};
    case hw::uBits:           return {L"bit", 1.0, true};
    case hw::uCycles:         return {std::round(v) == 1.0 ? L"cycle" : L"cycles", 1.0, true};
    case hw::uWatt:           return {L"W"};
    case hw::uMilliampHour:   return a >= 9999.5 ? Written{L"Ah", 1000.0} : Written{L"mAh", 1.0, true};
    case hw::uPercent:        return {L"%"};
    case hw::uDegreePerSecond: return {U_DEG L"/s"};
    case hw::uInteger:        return {L"", 1.0, true};
    default:                  return {L""};  // (the gains: their units are in the tooltip)
    }
}

// Three figures, and never a power of ten.
std::wstring number(double v, bool whole) {
    const double a = std::fabs(v);
    if (a < 1e-9) return L"0";
    return whole || a >= 999.5 ? wfmt(L"%.0f", v) : a < 0.001 ? wfmt(L"%.5f", v) : wfmt(L"%.3g", v);
}
}  // namespace

std::wstring fieldText(const hw::Field& f, double v) {
    if (f.unit == hw::uMilliampHour && v <= 0.0) return L"no end";  // (a mains supply)
    const Written      w = writtenIn(f, v);
    const std::wstring n = number(v / w.scale, w.whole);
    return *w.unit ? n + (w.unit[0] == 0x00B0 && w.unit[1] == 0 ? L"" : L" ") + w.unit : n;
}

std::wstring fieldTyped(const hw::Field& f, double v, double& unit, std::wstring& unitText) {
    const Written w = writtenIn(f, v);
    unit            = w.scale;
    unitText        = w.unit;
    return number(v / w.scale, w.whole);
}

// A value a slider gives, rounded: whole numbers where only they make sense, else three figures (angles that go far:
// half a degree).
double fieldRound(const hw::Field& f, double v) {
    const double a = std::fabs(v);
    if (f.unit == hw::uInteger || f.unit == hw::uCounts || f.unit == hw::uBits || f.unit == hw::uCycles) return std::round(v);
    if ((f.unit == hw::uDegree || f.unit == hw::uPercent) && f.hi - f.lo >= 60.0) return 0.5 * std::round(2.0 * v);
    if (a < 1e-9) return 0.0;
    return a >= 999.5 ? std::round(v) : std::wcstod(wfmt(L"%.3g", v).c_str(), nullptr);
}

namespace {
struct TypedUnit {
    hw::Unit       kind;
    const wchar_t* name;   // in lower case, without dots and spaces
    double         scale;  // to the field's own unit
};
const TypedUnit kTypedUnits[] = {
    {hw::uVolt, L"v", 1.0}, {hw::uVolt, L"mv", 0.001}, {hw::uAmp, L"a", 1.0}, {hw::uAmp, L"ma", 0.001},
    {hw::uOhm, L"ohm", 1.0}, {hw::uOhm, L"\u03A9", 1.0}, {hw::uOhm, L"mohm", 0.001}, {hw::uOhm, L"m\u03A9", 0.001},
    {hw::uMilliohm, L"mohm", 1.0}, {hw::uMilliohm, L"m\u03A9", 1.0}, {hw::uMilliohm, L"ohm", 1000.0}, {hw::uMilliohm, L"\u03A9", 1000.0},
    {hw::uMillihenry, L"mh", 1.0}, {hw::uMillihenry, L"uh", 0.001}, {hw::uMillihenry, L"h", 1000.0},
    {hw::uNewtonMetre, L"nm", 1.0}, {hw::uNewtonMetre, L"mnm", 0.001}, {hw::uNewtonMetre, L"kgcm", hw::kKgCm}, {hw::uNewtonMetre, L"ncm", 0.01},
    {hw::uNewtonMetre, L"ozin", 0.00706155}, {hw::uNewtonMetre, L"lbin", 0.112985}, {hw::uNewtonMetre, L"lbft", 1.35582},
    {hw::uRpm, L"rpm", 1.0}, {hw::uRpm, L"deg/s", 1.0 / 6.0}, {hw::uRpm, L"rad/s", 1.0 / hw::kRpm}, {hw::uRpm, L"hz", 60.0},
    {hw::uRatio, L":1", 1.0}, {hw::uDegree, L"deg", 1.0}, {hw::uDegree, L"rad", 1.0 / hw::kDeg},
    {hw::uGram, L"g", 1.0}, {hw::uGram, L"kg", 1000.0}, {hw::uGram, L"oz", 28.3495}, {hw::uGram, L"lb", 453.592},
    {hw::uGramCm2, L"gcm2", 1.0}, {hw::uGramCm2, L"kgm2", 1e7}, {hw::uGramCm2, L"kgcm2", 1000.0},
    {hw::uCounts, L"counts", 1.0}, {hw::uCounts, L"cpr", 1.0}, {hw::uCounts, L"ppr", 4.0}, {hw::uCounts, L"bit", 0.0},
    {hw::uKelvinPerWatt, L"k/w", 1.0}, {hw::uKelvinPerWatt, L"degc/w", 1.0}, {hw::uCelsius, L"degc", 1.0}, {hw::uCelsius, L"c", 1.0},
    {hw::uCelsius, L"deg", 1.0},
    {hw::uHertz, L"hz", 1.0}, {hw::uHertz, L"khz", 1000.0}, {hw::uKilohertz, L"khz", 1.0}, {hw::uKilohertz, L"hz", 0.001},
    {hw::uKilohertz, L"mhz", 1000.0},
    {hw::uMegahertz, L"mhz", 1.0}, {hw::uMegahertz, L"ghz", 1000.0}, {hw::uMegahertz, L"khz", 0.001},
    {hw::uMicrosecond, L"us", 1.0}, {hw::uMicrosecond, L"ms", 1000.0}, {hw::uMicrosecond, L"ns", 0.001}, {hw::uMicrosecond, L"s", 1e6},
    {hw::uMillisecond, L"ms", 1.0}, {hw::uMillisecond, L"us", 0.001}, {hw::uMillisecond, L"s", 1000.0},
    {hw::uBits, L"bit", 1.0}, {hw::uBits, L"bits", 1.0}, {hw::uCycles, L"cycles", 1.0}, {hw::uCycles, L"cycle", 1.0},
    {hw::uWatt, L"w", 1.0}, {hw::uWatt, L"mw", 0.001}, {hw::uMilliampHour, L"mah", 1.0}, {hw::uMilliampHour, L"ah", 1000.0},
    {hw::uPercent, L"%", 1.0}, {hw::uDegreePerSecond, L"deg/s", 1.0}, {hw::uDegreePerSecond, L"rpm", 6.0},
    {hw::uDegreePerSecond, L"rad/s", 1.0 / hw::kDeg},
    {hw::uKp, L"nm/rad", 1.0}, {hw::uKp, L"nm/deg", 1.0 / hw::kDeg}, {hw::uKi, L"nm/rads", 1.0}, {hw::uKd, L"nms/rad", 1.0},
};
}  // namespace

// Reads a typed value: a number with or without one of the units above.
bool parseField(const hw::Field& f, const std::wstring& typed, double unit, double& v) {
    std::wstring t;
    for (wchar_t c : typed) {
        if (c == L',') c = L'.';  // a decimal comma
        else if (c == 0x2212) c = L'-';
        else if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
        t += c;
    }
    const size_t from = t.find_first_not_of(L' ');
    if (from == std::wstring::npos) return false;
    wchar_t*     end = nullptr;
    const double x   = std::wcstod(t.c_str() + from, &end);
    if (end == t.c_str() + from || !std::isfinite(x)) return false;
    std::wstring u;  // the unit, without spaces, dots, brackets and powers' marks
    for (const wchar_t* c = end; *c; ++c) {
        if (*c == L' ' || *c == L'.' || *c == L'*' || *c == L'^' || *c == L'-' || *c == L'(' || *c == L')' || *c == 0x00B7) continue;
        if (*c == 0x00B0) u += L"deg";
        else u += *c == 0x00B2 ? L'2' : (*c == 0x00B5 || *c == 0x03BC) ? L'u' : (*c == 0x2126 || *c == 0x03C9) ? static_cast<wchar_t>(0x03A9) : *c;
    }
    if (u.empty()) {
        v = x * unit;
        return true;
    }
    for (const TypedUnit& k : kTypedUnits)
        if (k.kind == f.unit && u == k.name) {
            v = k.scale > 0.0 ? x * k.scale : std::pow(2.0, x);  // ("12 bit" of counts a turn)
            return true;
        }
    return false;
}

// What it can be typed in, for the tooltip.
const wchar_t* fieldUnits(const hw::Field& f) {
    switch (f.unit) {
    case hw::uVolt:            return L"V";
    case hw::uAmp:             return L"A or mA";
    case hw::uOhm:
    case hw::uMilliohm:        return L"ohm or mohm";
    case hw::uMillihenry:      return L"mH or uH";
    case hw::uNewtonMetre:     return L"N" U_DOT L"m, mN" U_DOT L"m, kg" U_DOT L"cm or oz" U_DOT L"in";
    case hw::uRpm:             return L"rpm, deg/s or rad/s";
    case hw::uRatio:           return L"a ratio, as 30 for 30:1";
    case hw::uDegree:          return L"degrees or rad";
    case hw::uGram:            return L"g or kg";
    case hw::uGramCm2:         return L"g" U_DOT L"cm" U_SQ L" or kg" U_DOT L"m" U_SQ;
    case hw::uCounts:          return L"counts a turn, or 12 bit";
    case hw::uKelvinPerWatt:   return L"K/W";
    case hw::uCelsius:         return U_DEG L"C";
    case hw::uHertz:
    case hw::uKilohertz:       return L"Hz or kHz";
    case hw::uMegahertz:       return L"MHz or GHz";
    case hw::uMicrosecond:
    case hw::uMillisecond:     return U_MICRO L"s, ms or s";
    case hw::uBits:            return L"bits";
    case hw::uCycles:          return L"cycles";
    case hw::uWatt:            return L"W";
    case hw::uMilliampHour:    return L"mAh or Ah";
    case hw::uPercent:         return L"%";
    case hw::uDegreePerSecond: return L"deg/s, rpm or rad/s";
    case hw::uKp:              return L"N" U_DOT L"m/rad";
    case hw::uKi:              return L"N" U_DOT L"m/(rad" U_DOT L"s)";
    case hw::uKd:              return L"N" U_DOT L"m" U_DOT L"s/rad";
    default:                   return L"a number";
    }
}

// ---- Keys and buttons ------------------------------------------------------------------------------------------------
// The keys that work otherwise on the bench than for the pendulum; true: that was one.
bool App::benchKey(WPARAM key, bool repeats, bool ctrl) {
    if (ctrl) {
        if (key != 'D' || repeats) return false;
        if (const hw::Part* p = pickedPart(); p && p->id != 0) {
            const int item = p->item;
            if (hw::kCatalogue[item].kind == hw::kComputer) {
                showNotice(L"One computer runs the program: a click on the shelf swaps it", false);
                return true;
            }
            pushUndo(L"another " + widen(p->info().name), false);
            const int id = hw::addPart(bench_, item);
            std::copy(std::begin(p->v), std::end(p->v), bench_.find(id)->v);  // (with its values)
            hw::wireUp(bench_, id);
            pickPart(id);
            benchChanged();
        }
        return true;
    }
    if (key >= '1' && key < static_cast<WPARAM>('1' + hw::kStarterCount)) {
        if (!repeats) loadStarter(static_cast<int>(key - '1'));
        return true;
    }
    switch (key) {
    case VK_ESCAPE:  // the help first, then what the mouse holds, then what is picked; then the bench itself
        if (showHelp_) {
            showHelp_ = false;
        } else if (grab_.spot.what != Spot::kNothing) {
            benchCancel();
            if (hwnd_ && GetCapture() == hwnd_) ReleaseCapture();
        } else if (wirePicked_ || picked_ > 0) {
            pickPart(0);
        } else if (fullscreen_) {
            setFullscreen(false);
        } else {
            openBench(false);
        }
        return true;
    case VK_DELETE:
    case VK_BACK:
        if (!repeats && grab_.spot.what == Spot::kNothing) removePicked();
        return true;
    case VK_OEM_4: swapPicked(-1); return true;  // [ and ]
    case VK_OEM_6: swapPicked(1); return true;
    case 'A':
    case 'I':
    case 'K':
    case 'M':
    case 'P':
        showNotice(std::wstring(key == 'A'   ? L"The PPO agent is"
                                : key == 'I' ? L"The integrator's choice is"
                                : key == 'K' ? L"The eight copies are"
                                : key == 'M' ? L"The map of chaos is"
                                             : L"The Poincar\u00E9 section is") +
                       L" for the pendulum alone: W goes back to it",
                   false);
        return true;
    default: return false;
    }
}

bool App::benchActivate(int button) {
    if (button >= kBtnBenchMode0 && button < kBtnBenchMode0 + hw::kModeCount) {
        const int mode = button - kBtnBenchMode0;
        if (mode == bench_.program.mode) return true;
        if (typing_ >= kBench0) endTyping(false);
        pushUndo(L"the program", false);
        bench_.program.mode = mode;
        benchChanged();
        return true;
    }
    if (button >= kBtnBenchFix0 && button < kBtnBenchFix0 + kBenchFindings) {
        const size_t i = static_cast<size_t>(button - kBtnBenchFix0);
        if (i >= findings_.size()) return true;
        const hw::Fix fix = findings_[i].fix;
        pushUndo(widen(fix.label), false);
        if (typing_ >= kBench0) endTyping(false);
        if (hw::applyFix(bench_, fix)) benchChanged();
        else if (!undo_.empty()) undo_.pop_back();
        return true;
    }
    if (button >= kBtnBenchFinding0 && button < kBtnBenchFinding0 + kBenchFindings) {  // shows the part it is about
        const size_t i = static_cast<size_t>(button - kBtnBenchFinding0);
        if (i < findings_.size() && bench_.find(findings_[i].part)) pickPart(findings_[i].part);
        return true;
    }
    hw::Program& program = bench_.program;
    auto         toggle  = [&](bool& on, const wchar_t* what) {
        pushUndo(what, false);
        on = !on;
        benchChanged();
    };
    switch (button) {
    case kBtnBenchTune:
        if (program.autoTune)  // from here on by hand: starting from what it has worked out
            for (int j = 0; j < 2; ++j) {
                const hw::Gains& k = benchRig_.gain[j];
                const int        g = j ? hw::gKp2 : hw::gKp1;
                if (!(k.kp > 0.0)) continue;
                for (int i = 0; i < 3; ++i) {
                    const hw::Field& f = hw::kProgramFields[g + i];
                    program.g[g + i]   = std::clamp(fieldRound(f, i == 0 ? k.kp : i == 1 ? k.ki : k.kd), f.lo, f.hi);
                }
            }
        toggle(program.autoTune, L"the tuning");
        return true;
    case kBtnBenchModel:  toggle(program.model, L"the model"); return true;
    case kBtnBenchSpare:  toggle(program.protect, L"the protection"); return true;
    case kBtnBenchPrev:   swapPicked(-1); return true;
    case kBtnBenchNext:   swapPicked(1); return true;
    case kBtnBenchCopy:   return benchKey('D', false, true);
    case kBtnBenchRemove: removePicked(); return true;
    case kBtnBenchAll:    allValues_ = !allValues_; return true;
    case kBtnBenchJoint0:
    case kBtnBenchJoint1:
        if (const hw::Part* p = pickedPart(); p && bench_.jointOf(p->id) != button - kBtnBenchJoint0)
            putOnJoint(p->item, p->id, button - kBtnBenchJoint0);
        return true;
    default: return false;
    }
}

}  // namespace dpapp
