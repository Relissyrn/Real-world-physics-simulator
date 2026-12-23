// app/params.cpp - parameters, typed values, undo, theme and text size.
#include "app.hpp"

namespace dpapp {

double App::paramValue(int id) const {
    if (id >= kBench0) return benchValue(id);
    if (id >= kRunParams) return dropParam_[id - kRunParams];
    if (id == kTimeScale) return timeScale_;
    if (id == kTimeStep) return sim_.timeStep() * 1000.0;
    return readParam(params_, id);
}

double App::presetValue(int id) const {
    if (id >= kBench0) return benchUsual(id);
    if (id >= kRunParams) return kSliders[id].reference;
    if (id == kTimeScale) return 1.0;
    if (id == kTimeStep) return 0.5;
    return readParam(presetParams_, id);
}

App::UndoRecord App::undoRecord(const std::wstring& what, bool moved) const {
    UndoRecord r{what,    moved,       params_,    presetParams_, sim_.integrator(), sim_.timeStep(), timeScale_,
                 preset_, setupTitle_, setupNote_, initial_,      sim_.state(),      nullptr, benchOpen_ ? benchShared_ : nullptr};
    if (moved && !replay_ && !sim_.diverged())
        r.run = std::make_shared<const UndoRecord::Run>(UndoRecord::Run{sim_, steps_, trail_, energy_, phase_, snaps_, log_, pulls_, hwState_,
                                                                        lastTrailT_, lastEnergyT_, lastPhaseT_, lastSnapT_, trailFrom_});
    return r;
}

// Only the latest few records keep their run, of the undo and the redo list together.
void App::trimUndoRuns() {
    int kept = 0;
    for (std::vector<UndoRecord>* list : {&redo_, &undo_})
        for (auto it = list->rbegin(); it != list->rend(); ++it)
            if (it->run && ++kept > kUndoRuns) it->run.reset();
}

// Before a change: keeps how things were. A new change ends what could be redone.
void App::pushUndo(const std::wstring& what, bool moved) {
    if (undoQuiet_) return;
    if (moved && replay_) runChanged();  // (shown in the past: the run goes on from there, as after any change)
    undo_.push_back(undoRecord(what, moved));
    if (undo_.size() > 200) undo_.erase(undo_.begin());
    redo_.clear();
    trimUndoRuns();
    undoGroup_ = -1;
}

// Goes back (or forward again) one change; the way things are goes on the other list.
void App::undoRedo(bool redo) {
    std::vector<UndoRecord>& from = redo ? redo_ : undo_;
    std::vector<UndoRecord>& to   = redo ? undo_ : redo_;
    if (dragBall_ || activeSlider_ >= 0 || scrubbing_ || grab_.spot.what != Spot::kNothing) return;  // (not while the mouse holds something)
    if (typing_ >= 0) endTyping(false);
    if (from.empty()) {
        showNotice(redo ? L"Nothing to redo" : L"Nothing to undo", false);
        return;
    }
    const UndoRecord r = from.back();
    from.pop_back();
    if (r.moved && replay_) runChanged();
    to.push_back(undoRecord(r.what, r.moved));
    trimUndoRuns();
    undoGroup_ = -1;
    if (r.moved && agentOn_) setAgent(false);
    params_       = r.params;
    presetParams_ = r.presetParams;
    sim_.setParams(params_);
    sim_.setIntegrator(r.method);
    sim_.setTimeStep(r.step);
    timeScale_   = r.timeScale;
    preset_      = r.preset;
    setupTitle_  = r.title;
    setupNote_   = r.note;
    accumulator_ = 0.0;
    if (benchOpen_ && r.bench) {
        bench_ = *r.bench;
        if (r.moved) benchRebuild();  // (else benchChanged, below: the run goes on)
    }
    if (r.moved) {
        initial_ = r.initial;  // (R starts that set-up again from its start)
        restart(r.state);
        if (r.run) {  // the run as it was: its time, trail, charts and rewind
            const UndoRecord::Run& h = *r.run;
            sim_         = h.sim;
            steps_       = h.steps;
            trail_       = h.trail;
            energy_      = h.energy;
            phase_       = h.phase;
            snaps_       = h.snaps;
            log_         = h.log;
            pulls_       = h.pulls;
            hwState_     = h.hardware;
            pullNext_    = pulls_.size();
            pull_        = Pull{steps_, 0, 0.0f, 0.0f};
            lastTrailT_  = h.lastTrailT;
            lastEnergyT_ = h.lastEnergyT;
            lastPhaseT_  = h.lastPhaseT;
            lastSnapT_   = h.lastSnapT;
            trailFrom_   = h.trailFrom;
            agentNextControl_ = sim_.time();
            secSeeded_ = false;  // (the Poincare section of that run is computed again)
            section_.clear();
        }
    } else {
        trailFrom_      = sim_.time();
        frameEnergyNew_ = true;
        if (benchOpen_) benchChanged();
        else runChanged();
    }
    showNotice((redo ? L"Redone: " : L"Undone: ") + r.what, false);
}

// Light or dark: the colours change at once (the retained layers see their calls change); what
// Direct2D or Direct3D keeps of them is made again.
void App::setTheme(bool light) {
    if (light == theme::light) return;
    theme::apply(light);
    if (hwnd_) useDarkTitleBar(hwnd_, !light);
    if (dc_) {  // the background's gradient, and the Poincare section's dots
        safeRelease(background_);
        ID2D1GradientStopCollection* stops = nullptr;
        const D2D1_GRADIENT_STOP bg[2] = {{0.0f, hex(theme::kBgTop)}, {1.0f, hex(theme::kBgBottom)}};
        if (SUCCEEDED(dc_->CreateGradientStopCollection(bg, 2, &stops)))
            dc_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, 1)), stops,
                                           &background_);
        safeRelease(stops);
        if (!background_) discardDeviceResources();
    }
    secRangeDrawn_ = -1.0f;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

// 80% to 150% in tenths; the window may allow less (onResize), which the notice says.
void App::setTextSize(float size) {
    textSize_ = std::clamp(std::round(size * 10.0f) / 10.0f, 0.8f, 1.5f);
    onResize();
    computeLayout();
    const float shown = dpi_ / winDpi_;
    showNotice(std::fabs(shown - textSize_) < 0.005f ? wfmt(L"Text size %.0f%%", textSize_ * 100.0f)
                                                     : wfmt(L"Text size %.0f%%: the most this window has room for (%.0f%% chosen)",
                                                            shown * 100.0f, textSize_ * 100.0f),
               false);
}

void App::setParamValue(int id, double v) {
    if (id >= kBench0) return setBenchValue(id, v);
    const SliderSpec& spec = kSliders[id];
    v = std::clamp(v, spec.lo, spec.hi);
    if (spec.lo == 0.0 && v < spec.snapZero) v = 0.0;
    if (id >= kRunParams) return setDropParam(id, v);
    if (v != paramValue(id)) {  // one step for a drag, or for changes of one slider less than 1.5 s apart
        const double now = nowSeconds();
        if (!(undoGroup_ == id && (activeSlider_ == id || now - undoGroupT_ < 1.5))) {
            pushUndo(spec.label, false);
            undoGroup_ = id;
        }
        undoGroupT_ = now;
    }
    switch (id) {
    case kTimeScale: timeScale_ = v; return;
    case kTimeStep:
        sim_.setTimeStep(v / 1000.0);
        accumulator_ = 0.0;
        runChanged();
        return;
    case kGravity:  params_.gravity        = v; break;
    case kLength1:  params_.arm[0].length  = v; break;
    case kLength2:  params_.arm[1].length  = v; break;
    case kBall1:    params_.arm[0].bobMass = v; break;
    case kBall2:    params_.arm[1].bobMass = v; break;
    case kRod1:     params_.arm[0].rodMass = v; break;
    case kRod2:     params_.arm[1].rodMass = v; break;
    case kFriction: params_.jointFriction  = v / 1000.0; break;
    case kAir:      params_.airDensity     = v; break;
    default:        return;
    }
    dp::applyRealMaterials(params_);  // balls are steel, rods aluminium: sizes follow the masses
    sim_.setParams(params_);
    if (id == kLength1 || id == kLength2) trailFrom_ = sim_.time();  // the path so far no longer fits it
    if (id != kFriction && id != kAir) frameEnergyNew_ = true;  // its energy has changed
    if (benchOpen_) benchChanged();
    else runChanged();
}

std::wstring App::paramText(int id) const { return textOf(id, paramValue(id)); }

// The pendulum's slider whose values are written and typed as a slider of the ball drop's are.
static int sameKind(int id) {
    switch (id) {
    case kDropHeight:  return kLength1;
    case kDropGravity: return kGravity;
    case kDropAir:     return kAir;
    case kDropSpeed:   return kTimeScale;
    default:           return id;
    }
}

// A slider's value as the panel shows it.
std::wstring valueText(int id, double v) {
    switch (sameKind(id)) {
    case kGravity: return wfmt(L"%.2f m/s" U_SQ, v);
    case kLength1:
    case kLength2: return wfmt(L"%.2f m", v);
    case kBall1:
    case kBall2:   return v < 1.0 ? wfmt(L"%.0f g", v * 1000.0) : wfmt(L"%.2f kg", v);
    case kRod1:
    case kRod2:
        if (v <= 0.0) return L"weightless";
        return v < 1.0 ? wfmt(L"%.0f g", v * 1000.0) : wfmt(L"%.2f kg", v);
    case kFriction:
        if (v <= 0.0) return L"none";
        return wfmt(v < 10.0 ? L"%.2f mN" U_DOT L"m" U_DOT L"s" : L"%.0f mN" U_DOT L"m" U_DOT L"s", v);
    case kAir:       return v <= 0.0 ? std::wstring(L"vacuum") : wfmt(L"%.3f kg/m" U_CUBE, v);
    case kTimeScale: return wfmt(U_TIMES L"%.2f", v);
    case kTimeStep:  return wfmt(L"%.2f ms", v);
    case kDropPressure: return wfmt(L"%.1f psi", v);
    default:         return L"";
    }
}

// Typing a value: the number the box starts with, in the unit the value is shown in, and that unit
// (what a number typed without a unit is multiplied by).
std::wstring typedStart(int id, double v, double& unit, std::wstring& unitText) {
    unit = 1.0;
    switch (sameKind(id)) {
    case kGravity: unitText = L"m/s" U_SQ; return wfmt(L"%.2f", v);
    case kLength1:
    case kLength2: unitText = L"m"; return wfmt(L"%.2f", v);
    case kBall1:
    case kBall2:
    case kRod1:
    case kRod2:
        if (v < 1.0) {
            unit     = 0.001;
            unitText = L"g";
            return wfmt(L"%.0f", v * 1000.0);
        }
        unitText = L"kg";
        return wfmt(L"%.2f", v);
    case kFriction:  unitText = L"mN" U_DOT L"m" U_DOT L"s"; return wfmt(v < 10.0 ? L"%.2f" : L"%.0f", v);
    case kAir:       unitText = L"kg/m" U_CUBE; return wfmt(L"%.3f", v);
    case kTimeScale: unitText = U_TIMES; return wfmt(L"%.2f", v);
    case kTimeStep:  unitText = L"ms"; return wfmt(L"%.2f", v);
    case kDropPressure: unitText = L"psi"; return wfmt(L"%.1f", v);
    default:         unitText.clear(); return L"";
    }
}

// Reads a typed value for slider id: a number with or without a unit (see kSliderInfo), or a name for
// one (Moon, vacuum, ...). False when it is neither.
bool parseTyped(int id, const std::wstring& typed, double unit, double& v) {
    id = sameKind(id);
    std::wstring t;
    for (wchar_t c : typed) {
        if (c == L',') c = L'.';  // a decimal comma
        else if (c == 0x2212) c = L'-';
        else if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
        t += c;
    }
    const size_t a = t.find_first_not_of(L' '), b = t.find_last_not_of(L' ');
    if (a == std::wstring::npos) return false;
    t = t.substr(a, b - a + 1);
    struct Name {
        int            id;
        const wchar_t* name;
        double         value;
    };
    static const Name kNames[] = {
        {kGravity, L"earth", 9.81},     {kGravity, L"moon", 1.62},   {kGravity, L"mars", 3.71},
        {kGravity, L"venus", 8.87},     {kGravity, L"jupiter", 24.79}, {kAir, L"vacuum", 0.0},
        {kAir, L"sea level", 1.225},    {kFriction, L"none", 0.0},   {kRod1, L"weightless", 0.0},
        {kRod2, L"weightless", 0.0},
    };
    for (const Name& n : kNames)
        if (n.id == id && t == n.name) {
            v = n.value;
            return true;
        }
    wchar_t*     end = nullptr;
    const double x   = std::wcstod(t.c_str(), &end);
    if (end == t.c_str() || !std::isfinite(x)) return false;
    std::wstring u;  // the unit, without spaces, dots and powers' marks
    for (const wchar_t* c = end; *c; ++c) {
        if (*c == L' ' || *c == L'.' || *c == L'*' || *c == L'^' || *c == 0x00B7) continue;
        u += *c == 0x00B2 ? L'2' : *c == 0x00B3 ? L'3' : *c == 0x00D7 ? L'x' : (*c == 0x00B5 || *c == 0x03BC) ? L'u' : *c;
    }
    if (u.empty()) {
        v = x * unit;
        return true;
    }
    struct Unit {
        int            id;
        const wchar_t* unit;
        double         scale;
    };
    static const Unit kUnits[] = {
        {kGravity, L"m/s2", 1.0}, {kGravity, L"ms-2", 1.0},   {kLength1, L"m", 1.0},     {kLength1, L"cm", 0.01},
        {kLength1, L"mm", 0.001}, {kBall1, L"kg", 1.0},       {kBall1, L"g", 0.001},     {kFriction, L"mnms", 1.0},
        {kFriction, L"nms", 1000.0}, {kAir, L"kg/m3", 1.0},   {kAir, L"g/l", 1.0},       {kTimeScale, L"x", 1.0},
        {kTimeScale, L"%", 0.01}, {kTimeStep, L"ms", 1.0},     {kTimeStep, L"s", 1000.0}, {kTimeStep, L"us", 0.001},
        {kDropPressure, L"psi", 1.0}, {kDropPressure, L"bar", bounce::kBar / bounce::kPsi}, {kDropPressure, L"kpa", 1000.0 / bounce::kPsi},
    };
    const int kind = id == kLength2 ? kLength1 : (id == kBall2 || id == kRod1 || id == kRod2) ? kBall1 : id;  // same units
    for (const Unit& n : kUnits)
        if (n.id == kind && u == n.unit) {
            v = x * n.scale;
            return true;
        }
    return false;
}

bool App::isModified() const {
    for (int id = kGravity; id <= kAir; ++id)
        if (std::fabs(readParam(params_, id) - readParam(presetParams_, id)) > 1e-12) return true;
    return false;
}

std::wstring App::setupName() const {
    if (agentOn_) return L"PPO agent  " U_DOT L"  swing up and balance";
    if (preset_ >= 0) return kPresets[preset_].name;
    return setupTitle_.empty() ? L"The trained policy's pendulum" : setupTitle_;
}


}  // namespace dpapp
