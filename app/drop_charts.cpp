// app/drop_charts.cpp - the ball drop's charts: the balls' heights over time, and their elastic force against the squash.
#include "app.hpp"

namespace dpapp {

// ---- Where things are ----------------------------------------------------------------------------------------
// The heights' plot, inside the energy chart's card: a lane for each ball, with its name at the left. One ball up
// close has the plot to itself, with an axis there.
D2D1_RECT_F App::dropHeightPlot() const {
    const D2D1_RECT_F& r = energyRect_;
    return D2D1::RectF(r.left + (dropBall_ >= 0 ? 52.0f : 82.0f), r.top + 34.0f, r.right - 16.0f, r.bottom - 24.0f);
}

// The forces' plot, inside the configuration chart's card.
D2D1_RECT_F App::dropForcePlot() const {
    const D2D1_RECT_F& r = phaseRect_;
    return D2D1::RectF(r.left + 54.0f, r.top + 40.0f, r.right - 16.0f, r.bottom - 24.0f);
}

double App::dropTimeAt(float x) const {
    const D2D1_RECT_F p = dropHeightPlot();
    return dropStop() * std::clamp(static_cast<double>(x - p.left) / (p.right - p.left), 0.0, 1.0);
}

int App::dropLaneAt(float y) const {
    if (dropBall_ >= 0) return -1;
    const D2D1_RECT_F p = dropHeightPlot();
    return std::clamp(static_cast<int>((y - p.top) / (p.bottom - p.top) * kDropBalls), 0, kDropBalls - 1);
}

static bool within(const D2D1_RECT_F& r, float x, float y) { return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom; }

static float distanceTo(const std::vector<D2D1_POINT_2F>& line, float x, float y) {
    float best = 1e9f;
    for (size_t i = 1; i < line.size(); ++i) {
        const D2D1_POINT_2F a = line[i - 1], b = line[i];
        const float dx = b.x - a.x, dy = b.y - a.y, l2 = dx * dx + dy * dy;
        const float u = l2 > 0.0f ? std::clamp(((x - a.x) * dx + (y - a.y) * dy) / l2, 0.0f, 1.0f) : 0.0f;
        best = std::min(best, std::hypot(x - a.x - u * dx, y - a.y - u * dy));
    }
    return best;
}

// The ball whose curve of force, or its label, is at (x, y); or -1.
int App::hitDropCurve(float x, float y) const {
    if (focus_ || dropBall_ >= 0 || phaseRect_.right - phaseRect_.left < 120.0f) return -1;
    for (const ForceLabel& l : dropLabels_)
        if (within(l.at, x, y)) return l.ball;
    if (!within(dropForcePlot(), x, y)) return -1;
    int   best    = -1;
    float nearest = 7.0f;
    for (int i = 0; i < kDropBalls; ++i)
        if (const float d = distanceTo(dropForceIn_[i], x, y); d < nearest) {
            nearest = d;
            best    = i;
        }
    return best;
}

// ---- The curves -----------------------------------------------------------------------------------------------
void App::makeDropCurves() {
    const D2D1_RECT_F h = dropHeightPlot(), f = dropForcePlot();
    const float key[10] = {static_cast<float>(dropRuns_), static_cast<float>(dropBall_), h.left, h.top, h.right, h.bottom, f.left, f.top, f.right, f.bottom};
    if (std::equal(key, key + 10, dropCurveKey_)) return;
    std::copy(key, key + 10, dropCurveKey_);
    const bool   close = dropBall_ >= 0;
    const double stop = dropStop(), height = paramValue(kDropHeight);
    const float  w = h.right - h.left, lane = (h.bottom - h.top) / kDropBalls;

    double deepest = 0.0, greatest = 0.0, second = 0.0;
    for (int i = 0; i < kDropBalls; ++i) {
        std::vector<D2D1_POINT_2F>& pts = dropHeights_[i];
        pts.clear();
        dropForceIn_[i].clear();
        dropForceOut_[i].clear();
        if (close && i != dropBall_) continue;
        const DropRun&       d      = drops_[static_cast<size_t>(i)];
        const float          bottom = close ? h.bottom : h.top + lane * static_cast<float>(i + 1) - 2.0f;
        const float          tall   = close ? (h.bottom - h.top) / 1.04f : lane - 4.0f;
        auto add = [&](double t, double z) {
            pts.push_back(D2D1::Point2F(h.left + static_cast<float>(t / stop) * w, bottom - static_cast<float>(std::max(z, 0.0) / height) * tall));
        };
        double from = 0.0;
        for (const bounce::Bounce& b : d.flight.bounces) {  // an arc: from the release or the asphalt to the asphalt
            const int n = std::clamp(static_cast<int>((b.lands - from) / stop * w / 1.5), 6, 96);
            for (int k = 0; k < n; ++k) {
                const double t = from + (b.lands - from) * k / n;
                add(t, d.flight.at(t).z);
            }
            add(b.lands, 0.0);
            from = b.leaves;
        }
        add(d.flight.end(), 0.0);
        const double peak = d.flight.bounces.front().touch.force;
        deepest           = std::max(deepest, 1000.0 * d.flight.bounces.front().touch.squash);
        second            = std::max(std::min(peak, greatest), second);
        greatest          = std::max(greatest, peak);
    }

    // The force's axis ends a little above the greatest force. When that is more than twice any other (the steel
    // ball's), it ends above the second greatest instead: the curve then leaves the plot at its top.
    dropSquashTop_ = 1.08 * deepest;
    dropForceTop_  = 1.15 * (second > 0.0 && greatest > 2.0 * second ? second : greatest);
    auto place = [&](const D2D1_POINT_2F& p) {
        return D2D1::Point2F(f.left + static_cast<float>(p.x / dropSquashTop_) * (f.right - f.left),
                             f.bottom - static_cast<float>(p.y / dropForceTop_) * (f.bottom - f.top));
    };
    std::vector<int> order;
    for (int i = 0; i < kDropBalls; ++i) {
        if (close && i != dropBall_) continue;
        const DropRun& d = drops_[static_cast<size_t>(i)];
        for (const D2D1_POINT_2F& p : d.in) dropForceIn_[i].push_back(place(p));
        for (const D2D1_POINT_2F& p : d.out) dropForceOut_[i].push_back(place(p));
        order.push_back(i);
    }

    // The names at the ends of the curves, from the lowest up: there is less room near the axis. Where a name would
    // hide a curve, the ball's number stands instead, as in the panel's table.
    dropLabels_.clear();
    if (close) return;
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        return drops_[static_cast<size_t>(a)].flight.bounces.front().touch.force < drops_[static_cast<size_t>(b)].flight.bounces.front().touch.force;
    });
    for (int i : order) {
        const std::vector<D2D1_POINT_2F>& curve = dropForceIn_[i];
        size_t end = 0;  // the last point in the plot
        while (end + 1 < curve.size() && curve[end + 1].y >= f.top) ++end;
        const bool         cut   = end + 1 < curve.size();  // it goes on over the top: its label is there, with the force
        const D2D1_RECT_F  room  = D2D1::RectF(f.left + 2.0f, f.top - (cut ? 18.0f : 2.0f), phaseRect_.right - 4.0f, f.bottom + 1.0f);
        const std::wstring force = cut ? wfmt(L" %.0f N", drops_[static_cast<size_t>(i)].flight.bounces.front().touch.force) : std::wstring();
        ForceLabel         label = dropLabel(i, kBallLooks[i].name + force, curve[end], room);
        if (label.ball < 0 || label.hides > 2) {
            const ForceLabel number = dropLabel(i, wfmt(L"%d", i + 1) + (cut ? L":" + force : force), curve[end], room);
            if (number.ball >= 0 && (label.ball < 0 || number.hides < label.hides)) label = number;
        }
        if (label.ball >= 0) dropLabels_.push_back(label);  // (no room at all: the mouse still tells which it is)
    }
}

// The best place for a name at the end of a ball's curve: not over another name, over as little as possible of the
// curves, and not next to another ball's. Its ball is -1 when there is none in the room given.
App::ForceLabel App::dropLabel(int ball, const std::wstring& name, D2D1_POINT_2F end, const D2D1_RECT_F& room) {
    const float tw = textWidth(name, kFontSmall), th = 13.0f;
    int         least = 1000000;
    ForceLabel  best{-1, {}, name, 0};
    for (int side = 0; side < 3; ++side)
        for (int k = -8; k <= 6; ++k) {  // right of the end, left of it or over it, and up and down from there
            const float       x   = side == 0 ? end.x + 6.0f : side == 1 ? end.x - tw - 6.0f : end.x - 0.5f * tw;
            const float       y   = end.y - 0.5f * th + 2.5f * static_cast<float>(k);
            const D2D1_RECT_F box = D2D1::RectF(x, y, x + tw, y + th);
            if (box.left < room.left || box.right > room.right || box.top < room.top || box.bottom > room.bottom) continue;
            bool taken = false;
            for (const ForceLabel& l : dropLabels_)
                taken = taken || (box.left < l.at.right + 3.0f && l.at.left < box.right + 3.0f && box.top < l.at.bottom && l.at.top < box.bottom);
            if (taken) continue;
            const D2D1_RECT_F wide  = D2D1::RectF(box.left - 6.0f, box.top - 6.0f, box.right + 6.0f, box.bottom + 6.0f);
            const int         hides = dropCurvesIn(box, -1), cost = 6 * hides + dropCurvesIn(wide, ball) + std::abs(k) + side;
            if (cost < least) {
                least      = cost;
                best.ball  = ball;
                best.at    = box;
                best.hides = hides;
            }
        }
    return best;
}

// How much of the curves of force a box would cover, in steps of 2 DIPs; without one ball's, or all (-1).
int App::dropCurvesIn(const D2D1_RECT_F& box, int without) const {
    int covered = 0;
    for (int i = 0; i < kDropBalls; ++i) {
        const std::vector<D2D1_POINT_2F>& curve = dropForceIn_[i];
        for (size_t k = 1; k < curve.size() && i != without; ++k) {
            const D2D1_POINT_2F a = curve[k - 1], b = curve[k];
            const int           n = 1 + static_cast<int>(std::hypot(b.x - a.x, b.y - a.y) / 2.0f);
            for (int j = 0; j < n; ++j) {
                const float u = static_cast<float>(j) / static_cast<float>(n);
                covered += within(box, a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u) ? 1 : 0;
            }
        }
    }
    return covered;
}

// ---- The heights ----------------------------------------------------------------------------------------------
void App::drawDropHeights(const D2D1_RECT_F& r) {
    if (r.right - r.left < 160.0f || drops_.empty()) return;
    const D2D1_RECT_F plot = dropHeightPlot();
    const float       w = plot.right - plot.left, h = plot.bottom - plot.top;
    makeDropCurves();
    // The card, the axes, the names and the curves are kept (see RetainedLayer); what moves is live.
    beginLayer(energyLayer_, D2D1::RectF(r.left - 2.0f, r.top, r.right + 2.0f, r.bottom + 2.0f));
    fillRound(r, 10.0f, hex(theme::kCard, 0.92f));
    clip(r);
    const bool   close  = dropBall_ >= 0;
    const double stop   = dropStop(), height = paramValue(kDropHeight);
    const float  lane   = h / kDropBalls;
    auto         xmap   = [&](double t) { return plot.left + static_cast<float>(std::min(t / stop, 1.0)) * w; };
    auto         ymap   = [&](int i, double z) {
        const float bottom = close ? plot.bottom : plot.top + lane * static_cast<float>(i + 1) - 2.0f;
        return bottom - static_cast<float>(std::max(z, 0.0) / height) * (close ? h / 1.04f : lane - 4.0f);
    };
    text(L"HEIGHT", D2D1::RectF(r.left + 14.0f, r.top + 8.0f, r.left + 80.0f, r.top + 26.0f), kFontSection, hex(theme::kCaption));
    {
        const std::wstring what = close ? L"of its lowest point: drag to go to any moment"
                                        : wfmt(L"of the balls' lowest points, each lane %.2f m high: drag to go to any moment", height);
        const float        left = r.left + 26.0f + textWidth(L"HEIGHT", kFontSection);
        if (left + textWidth(what, kFontSmall) < r.right - 190.0f)
            text(what, D2D1::RectF(left, r.top + 8.0f, r.right, r.top + 26.0f), kFontSmall, hex(theme::kFaint));
    }

    const double tStep = niceStep(stop / 8.0);
    for (int k = 0; k * tStep <= stop * 1.0001; ++k) {
        const float x = xmap(k * tStep);
        line(D2D1::Point2F(x, plot.top), D2D1::Point2F(x, plot.bottom), hex(theme::kInk, k == 0 ? 0.10f : 0.05f));
        text(wfmt(L"%.*f s", decimalsFor(tStep), k * tStep), D2D1::RectF(x - 30.0f, plot.bottom + 4.0f, x + 30.0f, plot.bottom + 20.0f),
             kFontSmallCenter, hex(theme::kFaint));
    }
    if (close) {
        const double step = niceStep(height / 4.0);
        for (int k = 0; k * step <= height * 1.0001; ++k) {
            const float y = ymap(0, k * step);
            line(D2D1::Point2F(plot.left, y), D2D1::Point2F(plot.right, y), hex(theme::kInk, k == 0 ? 0.14f : 0.05f));
            text(wfmt((k + 1) * step > height * 1.0001 ? L"%.*f m" : L"%.*f", decimalsFor(step), k * step),
                 D2D1::RectF(r.left + 4.0f, y - 9.0f, plot.left - 8.0f, y + 9.0f), kFontSmallRight, hex(theme::kFaint));
        }
    }
    for (int i = 0; i < kDropBalls; ++i) {
        if (close && i != dropBall_) continue;
        const bool hot = i == hoverDrop_;
        if (!close) {
            const float y = ymap(i, 0.0);
            line(D2D1::Point2F(plot.left, y), D2D1::Point2F(plot.right, y), hex(theme::kInk, 0.10f));
            text(kBallLooks[i].name, D2D1::RectF(r.left + 14.0f, y - lane + 2.0f, plot.left - 6.0f, y + 2.0f), kFontSmall,
                 hex(hot ? theme::kText : theme::kMuted));
        }
        polyline(dropHeights_[i], hex(theme::kAccent, hoverDrop_ < 0 || hot ? 1.0f : 0.55f), hot || close ? 2.0f : 1.5f, plotStroke_);
    }

    // What is still to come is faint; the moment shown is a line with every ball's place on it.
    live_ = true;
    const D2D1_COLOR_F card = mix(mix(hex(theme::kBgTop), hex(theme::kBgBottom), 0.5f * (plot.top + plot.bottom) / clientH_), hex(theme::kCard), 0.92f);
    const float        x    = xmap(dropT_);
    if (x < plot.right) fillRect(D2D1::RectF(x, plot.top - 3.0f, plot.right + 3.0f, plot.bottom), D2D1::ColorF(card.r, card.g, card.b, 0.62f));
    line(D2D1::Point2F(x, plot.top - 5.0f), D2D1::Point2F(x, plot.bottom), hex(theme::kText, 0.7f), 1.5f);
    disc(D2D1::Point2F(x, plot.top - 5.0f), 3.5f, hex(theme::kText));
    for (int i = 0; i < kDropBalls; ++i) {
        if (close && i != dropBall_) continue;
        const D2D1_POINT_2F p = D2D1::Point2F(x, ymap(i, drops_[static_cast<size_t>(i)].flight.at(dropT_).z));
        disc(p, 5.0f, card);
        disc(p, 3.5f, hex(theme::kAccent));
    }
    if (hoverChart_ && !scrubbing_) {  // the moment under the mouse, and how high the ball is then
        const int    ball = close ? dropBall_ : dropLaneAt(mouseY_);
        const double t    = dropTimeAt(mouseX_), z = std::max(drops_[static_cast<size_t>(ball)].flight.at(t).z, 0.0);
        const float  mx   = xmap(t);
        line(D2D1::Point2F(mx, plot.top), D2D1::Point2F(mx, plot.bottom), hex(theme::kInk, 0.25f));
        circle(D2D1::Point2F(mx, ymap(ball, z)), 4.0f, hex(theme::kText), 1.5f);
        text(wfmt(L"%.2f s  " U_DOT L"  %ls %.2f m up", t, kBallLooks[ball].name, z), D2D1::RectF(r.left, r.top + 8.0f, r.right - 14.0f, r.top + 26.0f),
             kFontSmallRight, hex(theme::kText));
    }
    live_ = false;
    unclip();
    endLayer(energyLayer_);
    strokeRound(r, 10.0f, hex(theme::kLine));
}

// ---- The elastic forces ------------------------------------------------------------------------------------------
void App::drawDropForces(const D2D1_RECT_F& r) {
    if (r.right - r.left < 120.0f || drops_.empty()) return;
    const D2D1_RECT_F plot = dropForcePlot();
    makeDropCurves();
    beginLayer(phaseLayer_, D2D1::RectF(r.left - 2.0f, r.top, r.right + 2.0f, r.bottom + 2.0f));
    fillRound(r, 10.0f, hex(theme::kCard, 0.92f));
    clip(r);
    const bool close = dropBall_ >= 0;
    text(L"ELASTIC FORCE", D2D1::RectF(r.left + 14.0f, r.top + 8.0f, r.right, r.top + 26.0f), kFontSection, hex(theme::kCaption));
    {
        std::wstring what = L"against squash";
        if (close) {
            const bounce::Touch& t = drops_[static_cast<size_t>(dropBall_)].flight.bounces.front().touch;
            what                   = L"loop: " + energyShort(t.inBall + t.inGround) + L" lost";
        }
        if (r.left + 24.0f + textWidth(L"ELASTIC FORCE", kFontSection) + textWidth(what, kFontSmall) < r.right - 12.0f)
            text(what, D2D1::RectF(r.left, r.top + 8.0f, r.right - 12.0f, r.top + 26.0f), kFontSmallRight, hex(theme::kFaint));
    }

    auto xmap = [&](double mm) { return plot.left + static_cast<float>(mm / dropSquashTop_) * (plot.right - plot.left); };
    auto ymap = [&](double n) { return plot.bottom - static_cast<float>(n / dropForceTop_) * (plot.bottom - plot.top); };
    const double fStep = niceStep(dropForceTop_ / 4.0), xStep = niceStep(dropSquashTop_ / 4.0);
    for (int k = 0; k * fStep <= dropForceTop_; ++k) {
        const float y = ymap(k * fStep);
        line(D2D1::Point2F(plot.left, y), D2D1::Point2F(plot.right, y), hex(theme::kInk, k == 0 ? 0.14f : 0.05f));
        text(wfmt((k + 1) * fStep > dropForceTop_ ? L"%.*f N" : L"%.*f", decimalsFor(fStep), k * fStep),
             D2D1::RectF(r.left + 4.0f, y - 9.0f, plot.left - 7.0f, y + 9.0f), kFontSmallRight, hex(theme::kFaint));
    }
    for (int k = 0; k * xStep <= dropSquashTop_; ++k) {
        const float x = xmap(k * xStep);
        if (k == 0) line(D2D1::Point2F(x, plot.top), D2D1::Point2F(x, plot.bottom), hex(theme::kInk, 0.14f));
        text(wfmt((k + 1) * xStep > dropSquashTop_ ? L"%.*f mm" : L"%.*f", decimalsFor(xStep), k * xStep),
             D2D1::RectF(x - 30.0f, plot.bottom + 4.0f, x + 30.0f, plot.bottom + 20.0f), kFontSmallCenter, hex(theme::kFaint));
    }

    clip(D2D1::RectF(plot.left - 1.0f, plot.top, r.right, plot.bottom + 1.0f));
    for (int i = 0; i < kDropBalls; ++i) {
        const std::vector<D2D1_POINT_2F>&in = dropForceIn_[i], &out = dropForceOut_[i];
        if (in.size() < 2 || (close && i != dropBall_)) continue;
        const bool hot = close || i == hoverDrop_;
        if (hot && out.size() >= 2) {  // springing back, the force is lower: the area between is the energy lost
            std::vector<D2D1_POINT_2F> loop = in;
            loop.insert(loop.end(), out.begin(), out.end());
            polygon(loop.data(), static_cast<UINT32>(loop.size()), hex(theme::kPull, 0.12f), hex(theme::kPull, 0.0f));
        }
        polyline(out, hex(theme::kPull, hot ? 0.6f : 0.25f), hot ? 1.5f : 1.0f, plotStroke_);
        polyline(in, hex(theme::kPull, hot || hoverDrop_ < 0 ? 0.95f : 0.4f), hot ? 2.5f : 1.8f, plotStroke_);
    }
    unclip();
    for (const ForceLabel& l : dropLabels_)
        text(l.name, l.at, kFontSmall, hex(l.ball == hoverDrop_ ? theme::kText : theme::kMuted));
    if (close) {  // which way is which
        const std::vector<D2D1_POINT_2F>&in = dropForceIn_[dropBall_], &out = dropForceOut_[dropBall_];
        auto at = [&](const std::vector<D2D1_POINT_2F>& line, float share) {  // where it has that share of the peak
            const float y = plot.bottom - share * (plot.bottom - in.back().y);
            size_t      k = 0;
            while (k + 1 < line.size() && (line[k].y - y) * (line[k + 1].y - y) > 0.0f) ++k;
            return line[k];
        };
        const D2D1_POINT_2F a = at(in, 0.6f), b = at(out, 0.32f);
        const float         wa = textWidth(L"pressed in", kFontSmall), wb = textWidth(L"springs back", kFontSmall);
        const D2D1_RECT_F   above = D2D1::RectF(a.x - wa - 4.0f, a.y - 17.0f, a.x - 4.0f, a.y - 2.0f);  // its corner at the curve
        const D2D1_RECT_F   below = D2D1::RectF(b.x + 5.0f, b.y + 1.0f, b.x + 5.0f + wb, b.y + 16.0f);
        const D2D1_RECT_F   inner = D2D1::RectF(b.x - 6.0f - wb, below.top, b.x - 6.0f, below.bottom);
        if (above.left >= plot.left + 3.0f) text(L"pressed in", above, kFontSmall, hex(theme::kMuted));
        if (below.right <= r.right - 4.0f) text(L"springs back", below, kFontSmall, hex(theme::kMuted));
        else if (inner.left >= plot.left + 3.0f && dropCurvesIn(inner, -1) == 0) text(L"springs back", inner, kFontSmall, hex(theme::kMuted));
    }

    live_ = true;  // where the balls that touch the asphalt are on their curves
    for (int i = 0; i < kDropBalls; ++i) {
        if (close && i != dropBall_) continue;
        const bounce::Moment now = drops_[static_cast<size_t>(i)].flight.at(dropT_);
        if (now.force <= 0.0 || now.force > dropForceTop_) continue;
        const D2D1_POINT_2F p = D2D1::Point2F(xmap(-1000.0 * now.z), ymap(now.force));
        disc(p, 6.0f, hex(theme::kCard));
        disc(p, 4.5f, hex(theme::kPull));
    }
    live_ = false;
    unclip();
    endLayer(phaseLayer_);
    strokeRound(r, 10.0f, hex(theme::kLine));
}


}  // namespace dpapp
