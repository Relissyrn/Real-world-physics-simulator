// app/charts.cpp - the energy chart and the configuration chart.
#include "app.hpp"

namespace dpapp {

// ---- Charts --------------------------------------------------------------------------------------------
constexpr float    kEnergyWidths[4] = {1.5f, 1.5f, 1.6f, 2.0f};  // kinetic, potential, mechanical, balance (dashed)
constexpr float    kDashes[2]       = {4.0f, 3.0f};              // the balance curve's dash and gap, in its widths
inline uint32_t energyColor(int k) { return (k == 0 ? theme::kKinetic : k == 1 ? theme::kPotential : k == 2 ? theme::kMechanical : theme::kBalance); }
constexpr float    kEnergyAlphas[4] = {0.9f, 0.9f, 0.95f, 1.0f};

float energyValue(const EnergySample& s, int curve) {
    return curve == 0 ? s.kinetic : curve == 1 ? s.potential : curve == 2 ? s.mechanical : s.balance;
}

// Where a configuration (the arms' angles) is on the configuration plot, a square.
D2D1_POINT_2F phasePlotPoint(const D2D1_RECT_F& plot, double a1, double a2) {
    const float size = plot.right - plot.left;
    return D2D1::Point2F(plot.left + static_cast<float>((a1 + kPi) / dp::kTwoPi) * size,
                         plot.bottom - static_cast<float>((a2 + kPi) / dp::kTwoPi) * size);
}

bool phaseWraps(const PhasePoint& a, const PhasePoint& b) {  // an angle went round from -180 to 180 degrees, or back
    return std::fabs(b.a1 - a.a1) > kPi || std::fabs(b.a2 - a.a2) > kPi;
}

// A stroke to keep tessellated (Direct2D 1.2): the figures are pts[figures[i]] .. pts[figures[i + 1] - 1],
// the last one to the end.
ID2D1GeometryRealization* App::realize(const std::vector<D2D1_POINT_2F>& pts, const std::vector<size_t>& figures, float width,
                                       ID2D1StrokeStyle* style) {
    PROFILE(++gProfile.geometries; gProfile.points += static_cast<unsigned>(pts.size()));
    ID2D1PathGeometry* geometry = nullptr;
    if (FAILED(d2d_->CreatePathGeometry(&geometry))) return nullptr;
    ID2D1GeometryRealization* kept = nullptr;
    ID2D1GeometrySink*        sink = nullptr;
    if (SUCCEEDED(geometry->Open(&sink))) {
        for (size_t f = 0; f < figures.size(); ++f) {
            const size_t a = figures[f], b = f + 1 < figures.size() ? figures[f + 1] : pts.size();
            if (b < a + 2) continue;
            sink->BeginFigure(pts[a], D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddLines(pts.data() + a + 1, static_cast<UINT32>(b - a - 1));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
        }
        const HRESULT hr = sink->Close();
        safeRelease(sink);
        const float tolerance = D2D1::ComputeFlatteningTolerance(D2D1::Matrix3x2F::Identity(), dpi_, dpi_);
        if (SUCCEEDED(hr) && FAILED(dc1_->CreateStrokedGeometryRealization(geometry, tolerance, width, style, &kept)))
            kept = nullptr;
    }
    safeRelease(geometry);
    return kept;
}

// The balance curve's dashes, starting phase stroke widths into their pattern.
ID2D1StrokeStyle* App::dashAt(float phase) {
    if (!dash_ || phase != dashPhase_) {
        safeRelease(dash_);
        const D2D1_STROKE_STYLE_PROPERTIES p = D2D1::StrokeStyleProperties(
            D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_ROUND, 10.0f, D2D1_DASH_STYLE_CUSTOM, phase);
        if (FAILED(d2d_->CreateStrokeStyle(&p, kDashes, 2, &dash_))) dash_ = nullptr;
        dashPhase_ = phase;
    }
    return dash_ ? dash_ : dashStroke_;
}

void App::releaseChunk(CurveChunk& c) {
    for (ID2D1GeometryRealization*& r : c.curve) safeRelease(r);
}

void App::releaseChunks(std::vector<CurveChunk>& chunks) {
    for (CurveChunk& c : chunks) releaseChunk(c);
    chunks.clear();
}

// The balance curve's dash phase at time t, in its widths: the dashes keep their places along the time
// axis, so they go on unbroken from the kept curve to the newest samples, and move with the chart as
// it scrolls (the curve is level, but for numerical error).
float App::energyDashPhase(double t, float pw) const {
    const double period = kDashes[0] + kDashes[1], u = t / kEnergyWindow * pw / kEnergyWidths[3];
    return static_cast<float>(u - period * std::floor(u / period));
}

// The energy chart's curves through the stretches of kEnergyChunk samples numbered from .. to, at the
// plot's size and scale: from the first sample's time across, and from the zero line up.
void App::makeEnergyCurves(uint64_t from, uint64_t to, float pw, float ph) {
    CurveChunk& c = energyCurves_;
    releaseChunk(c);
    c.number        = from;
    c.last          = to;
    c.top           = energyTop_;
    const size_t i0 = static_cast<size_t>(from * kEnergyChunk - energy_.serial(0));
    const size_t i1 = static_cast<size_t>(to * kEnergyChunk + kEnergyChunk - energy_.serial(0));
    c.t0            = energy_[i0].t;
    c.t1            = energy_[i1].t;
    chunkFigures_.assign(1, 0);
    for (int k = 0; k < 4; ++k) {
        chunkPoints_.clear();
        for (size_t i = i0; i <= i1; ++i)
            chunkPoints_.push_back(D2D1::Point2F(static_cast<float>((energy_[i].t - c.t0) / kEnergyWindow) * pw,
                                                 -static_cast<float>(energyValue(energy_[i], k) / c.top) * ph));
        c.curve[k] = realize(chunkPoints_, chunkFigures_, kEnergyWidths[k], k == 3 ? dashAt(energyDashPhase(c.t0, pw)) : plotStroke_);
    }
}

// The energy chart's curves change only at their newest end as it scrolls, so they are kept
// tessellated as far as the last whole stretch of kEnergyChunk samples in sight, and moved along.
// They are made again when another stretch is complete (about once a second), the plot's size or
// scale changes, or their samples are dropped. Sets the serials of the samples they cover, from ..
// to (sharing the ends with what is drawn afresh); false when there are none.
bool App::keepEnergyCurves(const D2D1_RECT_F& plot, size_t first, size_t last, uint64_t& from, uint64_t& to) {
    const float    pw = plot.right - plot.left, ph = plot.bottom - plot.top;
    const ChunkKey key{energy_.generation(), pw, ph, 0.0f, dpi_};
    CurveChunk&    c = energyCurves_;
    // Up to 3% taller or shorter, the curves are only stretched to the scale: no one sees them thicken.
    if (!(key == energyKey_) || (c.curve[0] && std::fabs(c.top / energyTop_ - 1.0) > 0.03)) {
        releaseChunk(c);
        energyKey_ = key;
    }
    if (!dc1_ || last < first + 2) return false;
    const uint64_t N = kEnergyChunk, oldest = energy_.serial(0), newest = energy_.serial(energy_.size() - 1);
    const uint64_t a = energy_.serial(first), b = energy_.serial(last - 1);
    if (newest < N) return false;
    const uint64_t n0 = std::max(a / N, (oldest + N - 1) / N);  // the stretches in sight whose first sample is kept,
    const uint64_t n1 = std::min(b / N, newest / N - 1);        // and whose last one has been taken
    if (n0 > n1) return false;
    // Kept further back than in sight is fine (it is clipped); not as far as needed, made again.
    if (!c.curve[0] || c.number > n0 || c.last < n1) makeEnergyCurves(n0, n1, pw, ph);
    if (!c.curve[0]) return false;
    from = c.number * N;
    to   = c.last * N + N;
    return true;
}

// A stretch of the configuration plot's path: points number*kPhaseChunk .. +kPhaseChunk, broken where
// an angle wraps around.
CurveChunk App::makePhaseChunk(uint64_t number, const D2D1_RECT_F& plot) {
    CurveChunk c;
    c.number        = number;
    const size_t i0 = static_cast<size_t>(number * kPhaseChunk - phase_.serial(0)), i1 = i0 + kPhaseChunk;
    c.t0            = phase_[i0].t;
    c.t1            = phase_[i1].t;
    chunkPoints_.clear();
    chunkFigures_.assign(1, 0);
    for (size_t i = i0; i <= i1; ++i) {
        if (i > i0 && phaseWraps(phase_[i - 1], phase_[i])) chunkFigures_.push_back(chunkPoints_.size());
        chunkPoints_.push_back(phasePlotPoint(plot, phase_[i].a1, phase_[i].a2));
    }
    c.curve[0] = realize(chunkPoints_, chunkFigures_, 1.2f, plotStroke_);
    return c;
}

// The configuration plot's path, points first .. last - 1, kept tessellated in stretches of
// kPhaseChunk points (it does not move). Sets the points they cover, from .. to; false: none.
bool App::keepPhaseChunks(const D2D1_RECT_F& plot, size_t first, size_t last, size_t& from, size_t& to) {
    const ChunkKey key{phase_.generation(), plot.left, plot.top, plot.right - plot.left, dpi_};
    if (!(key == phaseKey_)) {
        releaseChunks(phaseChunks_);
        phaseKey_ = key;
    }
    if (!dc1_ || last < first + 2) return false;
    const uint64_t N = kPhaseChunk, oldest = phase_.serial(0);
    const uint64_t a = phase_.serial(first), b = phase_.serial(last - 1);
    if (b < N) return false;
    const uint64_t n0 = (a + N - 1) / N, n1 = b / N - 1;  // the stretches within the path shown
    if (n0 > n1) {
        releaseChunks(phaseChunks_);
        return false;
    }
    std::vector<CurveChunk>& c = phaseChunks_;
    while (!c.empty() && (c.front().number < n0 || c.front().number > n1)) {
        safeRelease(c.front().curve[0]);
        c.erase(c.begin());
    }
    while (!c.empty() && c.back().number > n1) {
        safeRelease(c.back().curve[0]);
        c.pop_back();
    }
    if (c.empty()) c.push_back(makePhaseChunk(n0, plot));
    while (c.front().number > n0) {
        CurveChunk k = makePhaseChunk(c.front().number - 1, plot);
        c.insert(c.begin(), k);
    }
    while (c.back().number < n1) {
        CurveChunk k = makePhaseChunk(c.back().number + 1, plot);
        c.push_back(k);
    }
    from = static_cast<size_t>(n0 * N - oldest);
    to   = static_cast<size_t>(n1 * N + N - oldest);
    return true;
}

void App::drawEnergyChart(const D2D1_RECT_F& r) {
    if (r.right - r.left < 160.0f) return;
    // The card, its legend and its grid are kept (see RetainedLayer), with the legend's readouts and the
    // time axis, which moves along, live; the curves are drawn over them. The card's edge is drawn after
    // the layer, which nothing in the card touches: it reaches over the 3D view, where a layer may not.
    beginLayer(energyLayer_, D2D1::RectF(r.left - 2.0f, r.top, r.right + 2.0f, r.bottom + 2.0f));
    fillRound(r, 10.0f, hex(theme::kCard, 0.92f));
    clip(r);

    // Header with a legend that doubles as a live readout.
    const dp::Energy e    = sim_.energy();
    const double     diss = sim_.state().dissipated;
    text(L"ENERGY", D2D1::RectF(r.left + 14.0f, r.top + 8.0f, r.left + 80.0f, r.top + 26.0f), kFontSection, hex(theme::kCaption));
    struct Item {
        const wchar_t* name;
        uint32_t       color;
        double         value;
        bool           dashed;
    };
    const bool motors   = agentOn_ || sim_.motorWork() != 0.0;  // the balance then counts the motors' work
    const Item items[4] = {
        {L"Kinetic", theme::kKinetic, e.kinetic, false},
        {L"Potential", theme::kPotential, e.potential, false},
        {L"Mechanical", theme::kMechanical, e.total(), false},
        {motors ? L"Mechanical + dissipated " U_MINUS L" motor work" : L"Mechanical + dissipated", theme::kBalance,
         e.total() + diss - sim_.motorWork(), true},
    };
    float lx = r.left + 78.0f;
    for (const Item& it : items) {
        const std::wstring s = std::wstring(it.name) + L"  " + energyText(it.value);
        const float        y = r.top + 17.0f;
        line(D2D1::Point2F(lx, y), D2D1::Point2F(lx + 14.0f, y), hex(it.color), 2.0f, it.dashed ? dashStroke_ : nullptr);
        const float w = textWidth(s, kFontSmall);
        liveText(s, D2D1::RectF(lx + 19.0f, r.top + 8.0f, lx + 19.0f + w + 4.0f, r.top + 26.0f), kFontSmall, hex(theme::kText, 0.85f));
        lx += 19.0f + w + 18.0f;
    }

    const D2D1_RECT_F plot = energyPlot(r);
    const float pw = plot.right - plot.left, ph = plot.bottom - plot.top;
    if (pw < 20.0f || ph < 20.0f) {
        unclip();
        endLayer(energyLayer_);
        strokeRound(r, 10.0f, hex(theme::kLine));
        return;
    }
    const double now  = sim_.time();
    const double tEnd = chartEnd(), tStart = tEnd - kEnergyWindow;
    // The samples in the window, and one either side of it.
    const size_t first = std::max<size_t>(countUpTo(energy_, tStart - kEnergyDt), 1) - 1;
    const size_t last  = std::min(countUpTo(energy_, tEnd + kEnergyDt) + 1, energy_.size());

    // Y axis: 0 .. a round number above the largest visible value (eases when it changes).
    double ymax = 0.0;
    for (size_t i = first; i < last; ++i) {
        const EnergySample& s = energy_[i];
        if (s.t < tStart || s.t > tEnd) continue;
        ymax = std::max({ymax, static_cast<double>(s.kinetic), static_cast<double>(s.potential),
                         static_cast<double>(s.mechanical), static_cast<double>(s.balance)});
    }
    if (ymax <= 1e-9) ymax = 1e-3;
    const double topStep = niceStep(ymax / 6.0);
    const double target  = std::ceil(ymax * 1.04 / topStep) * topStep;
    energyTarget_ = target;
    if (energyTop_ <= 0.0 || target > energyTop_ || target < 0.5 * energyTop_) energyTop_ = target;  // jump: never clip a curve
    else if (energyTop_ - target < 1e-3 * target) energyTop_ = target;                                 // settled
    else energyTop_ += (target - energyTop_) * 0.08;                                                 // ease down slowly

    auto xmap = [&](double t) { return plot.left + static_cast<float>((t - tStart) / kEnergyWindow) * pw; };
    auto ymap = [&](double v) { return plot.bottom - static_cast<float>(v / energyTop_) * ph; };

    const double gstep    = niceStep(energyTop_ / 4.0);
    const int    decimals = decimalsFor(gstep);
    for (int i = 0;; ++i) {
        const double v = gstep * i;
        if (v > energyTop_ * 1.0001) break;
        const float y = ymap(v);
        line(D2D1::Point2F(plot.left, y), D2D1::Point2F(plot.right, y), hex(theme::kInk, i == 0 ? 0.14f : 0.05f));
        text(wfmt(L"%.*f", decimals, v), D2D1::RectF(r.left + 4.0f, y - 9.0f, plot.left - 8.0f, y + 9.0f), kFontSmallRight,
             hex(theme::kFaint));
    }
    live_ = true;  // the time axis moves along with the run
    for (double t = std::ceil(tStart / 5.0) * 5.0; t <= tEnd + 1e-9; t += 5.0) {
        const float x = xmap(t);
        line(D2D1::Point2F(x, plot.bottom), D2D1::Point2F(x, plot.bottom + 4.0f), hex(theme::kFaint));
        text(wfmt(L"%.0f s", t), D2D1::RectF(x - 30.0f, plot.bottom + 4.0f, x + 30.0f, plot.bottom + 20.0f), kFontSmallCenter,
             hex(theme::kFaint));
    }
    live_ = false;
    text(L"J", D2D1::RectF(r.left + 4.0f, plot.top - 26.0f, plot.left - 8.0f, plot.top - 10.0f), kFontSmallRight, hex(theme::kFaint));
    unclip();
    endLayer(energyLayer_);
    strokeRound(r, 10.0f, hex(theme::kLine));
    dc_->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED);

    // The curves, up to the moment shown; in a replay, faintly on from there. They are kept tessellated
    // (see keepEnergyCurves), with only the newest samples, not yet a whole stretch, drawn afresh. Each is
    // opaque, in its colour mixed with the card's, so that the pieces meet without a bead where their
    // round ends overlap (the card hardly changes from top to bottom, with only 8% of the window's
    // gradient showing through it).
    const bool         past = replay_ || scrubbing_;
    const float        xNow = past ? std::clamp(xmap(now), plot.left, plot.right) : plot.right;
    const D2D1_COLOR_F card = mix(mix(hex(theme::kBgTop), hex(theme::kBgBottom), 0.5f * (plot.top + plot.bottom) / clientH_),
                                  hex(theme::kCard), 0.92f);
    uint64_t   keptFrom = 0, keptTo = 0;  // serials
    const bool kept = keepEnergyCurves(plot, first, last, keptFrom, keptTo);
    const uint64_t oldest = energy_.serial(0), sFirst = energy_.serial(first), sLast = energy_.serial(last - 1);
    std::vector<D2D1_POINT_2F> pts;
    auto points = [&](int k, size_t from, size_t to) {  // curve k's samples from .. to - 1
        pts.clear();
        for (size_t i = from; i < to; ++i) pts.push_back(D2D1::Point2F(xmap(energy_[i].t), ymap(energyValue(energy_[i], k))));
    };
    auto curves = [&](float left, float right, float alpha) {
        if (right <= left) return;
        dc_->PushAxisAlignedClip(D2D1::RectF(left, plot.top - 3.0f, right, plot.bottom + 1.0f), D2D1_ANTIALIAS_MODE_ALIASED);
        for (int k = 0; k < 4; ++k) {
            const D2D1_COLOR_F c = mix(card, hex(energyColor(k)), kEnergyAlphas[k] * alpha);
            const float        w = kEnergyWidths[k];
            auto fresh = [&](size_t from, size_t to) {  // samples from .. to - 1, drawn afresh
                if (to < from + 2) return;
                points(k, from, to);
                polyline(pts, c, w, k == 3 ? dashAt(energyDashPhase(energy_[from].t, pw)) : plotStroke_);
            };
            if (alpha < 1.0f) {  // faint: translucent, in one piece (no joins to show), from just before left
                const size_t shown = countUpTo(energy_, now), from = std::max(first, shown > 3 ? shown - 3 : 0);
                if (last < from + 2) continue;
                points(k, from, last);
                polyline(pts, hex(energyColor(k), kEnergyAlphas[k] * alpha), w,
                         k == 3 ? dashAt(energyDashPhase(energy_[from].t, pw)) : plotStroke_);
                continue;
            }
            if (!kept) {
                fresh(first, last);
                continue;
            }
            if (sFirst < keptFrom) fresh(first, static_cast<size_t>(keptFrom - oldest) + 1);  // older (the oldest kept)
            const CurveChunk& kc = energyCurves_;
            if (kc.curve[k]) {
                brush_->SetColor(c);
                dc_->SetTransform(D2D1::Matrix3x2F::Scale(1.0f, static_cast<float>(kc.top / energyTop_)) *
                                  D2D1::Matrix3x2F::Translation(xmap(kc.t0), plot.bottom));
                dc1_->DrawGeometryRealization(kc.curve[k], brush_);
                dc_->SetTransform(D2D1::Matrix3x2F::Identity());
            }
            if (keptTo < sLast) fresh(static_cast<size_t>(keptTo - oldest), last);  // the newest
        }
        dc_->PopAxisAlignedClip();
    };
    curves(plot.left, xNow, 1.0f);
    curves(xNow, plot.right, 0.3f);

    // Dragging along the chart rewinds: a faint line follows the mouse over the stretch recorded, and a
    // bright one marks the moment shown.
    if (hoverChart_ && !snaps_.empty()) {
        const double hi = replay_ ? snaps_.back().t : now;
        const float  x  = xmap(std::clamp(chartTimeAt(mouseX_), snaps_[0].t, hi));
        line(D2D1::Point2F(x, plot.top), D2D1::Point2F(x, plot.bottom), hex(theme::kInk, 0.25f));
    }
    if (past) {
        line(D2D1::Point2F(xNow, plot.top - 5.0f), D2D1::Point2F(xNow, plot.bottom), hex(theme::kText, 0.9f), 1.5f);
        disc(D2D1::Point2F(xNow, plot.top - 5.0f), 3.5f, hex(theme::kText));
    }
    dc_->PopAxisAlignedClip();
}

void App::drawPhasePlot(const D2D1_RECT_F& r) {
    if (r.right - r.left < 120.0f) return;
    beginLayer(phaseLayer_, D2D1::RectF(r.left - 2.0f, r.top, r.right + 2.0f, r.bottom + 2.0f));  // all but the path
    fillRound(r, 10.0f, hex(theme::kCard, 0.92f));  // (its edge after the layer, as in drawEnergyChart)
    {  // the switch: the path, or the Poincare section
        static const wchar_t* const kModes[2] = {L"Path", L"Poincar\u00E9"};
        float right = r.right - 10.0f;
        for (int i = 1; i >= 0; --i) {
            const float tw = textWidth(kModes[i], kFontSmall);
            phaseMode_[i]  = D2D1::RectF(right - tw - 12.0f, r.top + 6.0f, right, r.top + 26.0f);
            const bool on = (i == 1) == poincare_, hot = hoverPhaseMode_ == i;
            if (on) fillRound(phaseMode_[i], 4.0f, hex(theme::kPhase, 0.22f));
            else if (hot) fillRound(phaseMode_[i], 4.0f, hex(theme::kInk, 0.07f));
            text(kModes[i], D2D1::RectF(phaseMode_[i].left + 6.0f, r.top + 7.0f, phaseMode_[i].right - 6.0f, r.top + 25.0f), kFontSmall,
                 hex(on ? theme::kText : hot ? theme::kText : theme::kMuted));
            right = phaseMode_[i].left - 2.0f;
        }
        // The title, in what room the switch leaves: shorter if need be, or none.
        const wchar_t* const titles[2] = {poincare_ ? L"POINCAR\u00C9" : L"CONFIGURATION", poincare_ ? L"SECTION" : L"ANGLES"};
        for (const wchar_t* t : titles)
            if (r.left + 14.0f + textWidth(t, kFontSection) + 8.0f <= right) {
                text(t, D2D1::RectF(r.left + 14.0f, r.top + 8.0f, right, r.top + 26.0f), kFontSection, hex(theme::kCaption));
                break;
            }
    }

    const float size = std::min(r.right - r.left - 50.0f, r.bottom - r.top - 58.0f);
    if (size < 40.0f) {
        endLayer(phaseLayer_);
        return strokeRound(r, 10.0f, hex(theme::kLine));
    }
    const float left = r.left + 34.0f + (r.right - r.left - 46.0f - size) * 0.5f, top = r.top + 34.0f;
    const D2D1_RECT_F plot = D2D1::RectF(left, top, left + size, top + size);
    fillRect(plot, hex(theme::kPlotBg, theme::kPlotBgAlpha));
    for (int k = 1; k < 4; ++k) {
        const float f = plot.left + size * 0.25f * static_cast<float>(k), g = plot.top + size * 0.25f * static_cast<float>(k);
        const D2D1_COLOR_F c = hex(theme::kInk, k == 2 ? 0.09f : 0.04f);
        line(D2D1::Point2F(f, plot.top), D2D1::Point2F(f, plot.bottom), c);
        line(D2D1::Point2F(plot.left, g), D2D1::Point2F(plot.right, g), c);
    }
    strokeRect(plot, hex(theme::kLine));
    const D2D1_COLOR_F lc = hex(theme::kFaint);
    text(U_MINUS L"180" U_DEG, D2D1::RectF(plot.left - 30.0f, plot.bottom + 2.0f, plot.left + 30.0f, plot.bottom + 18.0f), kFontSmallCenter, lc);
    text(L"180" U_DEG, D2D1::RectF(plot.right - 30.0f, plot.bottom + 2.0f, plot.right + 30.0f, plot.bottom + 18.0f), kFontSmallCenter, lc);
    if (poincare_) {  // arm 2's angle across, its angular velocity up, each time arm 1 swings forward through 0
        text(U_THETA U_SUB2, D2D1::RectF(plot.left, plot.bottom + 2.0f, plot.right, plot.bottom + 18.0f), kFontSmallCenter, hex(theme::kArm2));
        text(wfmt(L"%g", secRange_ > 0.0f ? secRange_ : 1.0f), D2D1::RectF(r.left + 2.0f, plot.top - 8.0f, plot.left - 4.0f, plot.top + 8.0f),
             kFontSmallRight, lc);
        text(U_OMEGA U_SUB2, D2D1::RectF(r.left + 2.0f, plot.top + size * 0.5f - 8.0f, plot.left - 4.0f, plot.top + size * 0.5f + 8.0f),
             kFontSmallRight, hex(theme::kArm2));
        text(wfmt(U_MINUS L"%g", secRange_ > 0.0f ? secRange_ : 1.0f),
             D2D1::RectF(r.left + 2.0f, plot.bottom - 8.0f, plot.left - 4.0f, plot.bottom + 8.0f), kFontSmallRight, lc);
    } else {
    text(U_THETA U_SUB1, D2D1::RectF(plot.left, plot.bottom + 2.0f, plot.right, plot.bottom + 18.0f), kFontSmallCenter, hex(theme::kArm1));
    text(L"180" U_DEG, D2D1::RectF(r.left + 2.0f, plot.top - 8.0f, plot.left - 4.0f, plot.top + 8.0f), kFontSmallRight, lc);
    text(U_THETA U_SUB2, D2D1::RectF(r.left + 2.0f, plot.top + size * 0.5f - 8.0f, plot.left - 4.0f, plot.top + size * 0.5f + 8.0f),
         kFontSmallRight, hex(theme::kArm2));
    }

    // Path through configuration space, fading with age; broken where an angle wraps around. It ends at
    // the moment shown (a replay has more). It is kept tessellated in stretches (see keepPhaseChunks),
    // with only the oldest and newest points, not a whole stretch, drawn afresh.
    endLayer(phaseLayer_);
    strokeRound(r, 10.0f, hex(theme::kLine));
    if (poincare_) {
        drawSectionPlot(plot);
        const size_t n = section_.size();
        std::wstring note;
        if (agentOn_) note = L"not in agent mode";
        else if (n == 0) note = secDone_ ? L"arm 1 never swings through 0" U_DEG : L"computing" U_ELLIPSIS;
        else note = wfmt(L"%zu  " U_DOT L"  %.0f s", n, secSim_.time());
        text(note, D2D1::RectF(plot.left + 4.0f, plot.top + 2.0f, plot.right - 4.0f, plot.top + 18.0f), kFontSmall, hex(theme::kMuted));
        return;
    }
    const double now   = sim_.time();
    const size_t first = countUpTo(phase_, now - kPhaseWindow), n = countUpTo(phase_, now);
    if (n == 0) return;
    dc_->PushAxisAlignedClip(plot, D2D1_ANTIALIAS_MODE_ALIASED);
    auto fade = [&](double t) {  // the colour of the path drawn at time t (alpha 0: faded away)
        const float fresh = static_cast<float>(std::clamp(1.0 - (now - t) / kPhaseWindow, 0.0, 1.0));
        return hex(theme::kPhase, fresh > 0.0f ? 0.15f + 0.75f * fresh * fresh : 0.0f);
    };
    std::vector<D2D1_POINT_2F> pts;
    auto flush = [&](size_t lastIndex) {
        const D2D1_COLOR_F c = fade(phase_[lastIndex].t);
        if (pts.size() >= 2 && c.a > 0.0f) polyline(pts, c, 1.2f, plotStroke_);
        pts.clear();
    };
    auto direct = [&](size_t from, size_t to) {  // points from .. to - 1, in polylines of up to 64
        for (size_t i = from; i < to; ++i) {
            if (i > from && phaseWraps(phase_[i - 1], phase_[i])) flush(i - 1);
            pts.push_back(phasePlotPoint(plot, phase_[i].a1, phase_[i].a2));
            if (pts.size() >= 64) {
                const D2D1_POINT_2F last = pts.back();
                flush(i);
                pts.push_back(last);
            }
        }
        if (to > from) flush(to - 1);
    };
    size_t keptFrom = 0, keptTo = 0;
    if (keepPhaseChunks(plot, first, n, keptFrom, keptTo)) {
        direct(first, keptFrom + 1);
        for (const CurveChunk& c : phaseChunks_) {
            const D2D1_COLOR_F color = fade(c.t1);
            if (!c.curve[0] || color.a <= 0.0f) continue;
            brush_->SetColor(color);
            dc1_->DrawGeometryRealization(c.curve[0], brush_);
        }
        direct(keptTo, n);
    } else {
        direct(first, n);
    }
    const dp::State& s   = sim_.state();
    const D2D1_POINT_2F cur = phasePlotPoint(plot, wrapAngle(s.th1), wrapAngle(s.th2));
    disc(cur, 6.0f, hex(theme::kPhase, 0.25f));
    disc(cur, 3.0f, hex(theme::kInk));
    dc_->PopAxisAlignedClip();
}


}  // namespace dpapp
