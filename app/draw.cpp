// app/draw.cpp - drawing primitives, retained drawing and coordinates.
#include "app.hpp"

namespace dpapp {

// ---- Drawing primitives -----------------------------------------------------------------------------
D2D1_RECT_F intersection(const D2D1_RECT_F& a, const D2D1_RECT_F& b) {
    return D2D1::RectF(std::max(a.left, b.left), std::max(a.top, b.top), std::min(a.right, b.right), std::min(a.bottom, b.bottom));
}

// While a layer is recorded (rec_), each primitive is kept as a DrawCall instead of being drawn.
void setFloats(DrawCall& d, float a, float b, float c, float e, float r = 0.0f, float w = 0.0f) {
    d.v[0] = a;
    d.v[1] = b;
    d.v[2] = c;
    d.v[3] = e;
    d.v[4] = r;
    d.v[5] = w;
}

void App::fillRect(const D2D1_RECT_F& r, const D2D1_COLOR_F& c) {
    if (DrawCall* d = recordCall(DrawCall::kRect)) {
        setFloats(*d, r.left, r.top, r.right, r.bottom);
        d->color = c;
        return commitCall();
    }
    PROFILE(++gProfile.shapes);
    brush_->SetColor(c);
    dc_->FillRectangle(r, brush_);
}

void App::strokeRect(const D2D1_RECT_F& r, const D2D1_COLOR_F& c) {
    if (DrawCall* d = recordCall(DrawCall::kRectEdge)) {
        setFloats(*d, r.left, r.top, r.right, r.bottom);
        d->color = c;
        return commitCall();
    }
    PROFILE(++gProfile.shapes);
    brush_->SetColor(c);
    dc_->DrawRectangle(r, brush_);
}

void App::clip(const D2D1_RECT_F& r) {
    if (DrawCall* d = recordCall(DrawCall::kClip)) {
        setFloats(*d, r.left, r.top, r.right, r.bottom);
        // Where it clips (as Direct2D has it: the bounds of r transformed), for live calls within it.
        const D2D1::Matrix3x2F& m = *D2D1::Matrix3x2F::ReinterpretBaseType(&d->transform);
        const D2D1_POINT_2F     a = m.TransformPoint(D2D1::Point2F(r.left, r.top)), b = m.TransformPoint(D2D1::Point2F(r.right, r.bottom));
        D2D1_RECT_F c = D2D1::RectF(std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y));
        if (!recClips_.empty()) c = intersection(c, recClips_.back());
        recClips_.push_back(c);
        return commitCall();
    }
    dc_->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED);
}

void App::unclip() {
    if (recordCall(DrawCall::kUnclip)) {
        if (!recClips_.empty()) recClips_.pop_back();
        return commitCall();
    }
    dc_->PopAxisAlignedClip();
}

void App::fillRound(const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& c) {
    if (DrawCall* d = recordCall(DrawCall::kRound)) {
        setFloats(*d, r.left, r.top, r.right, r.bottom, radius);
        d->color = c;
        return commitCall();
    }
    PROFILE(++gProfile.shapes);
    brush_->SetColor(c);
    dc_->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), brush_);
}

void App::strokeRound(const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& c, float width) {
    if (DrawCall* d = recordCall(DrawCall::kRoundEdge)) {
        setFloats(*d, r.left, r.top, r.right, r.bottom, radius, width);
        d->color = c;
        return commitCall();
    }
    PROFILE(++gProfile.shapes);
    brush_->SetColor(c);
    dc_->DrawRoundedRectangle(D2D1::RoundedRect(r, radius, radius), brush_, width);
}

void App::line(D2D1_POINT_2F a, D2D1_POINT_2F b, const D2D1_COLOR_F& c, float width, ID2D1StrokeStyle* style) {
    if (DrawCall* d = recordCall(DrawCall::kLine)) {
        setFloats(*d, a.x, a.y, b.x, b.y, 0.0f, width);
        d->color = c;
        d->style = style;
        return commitCall();
    }
    PROFILE(++gProfile.shapes);
    brush_->SetColor(c);
    dc_->DrawLine(a, b, brush_, width, style);
}

void App::disc(D2D1_POINT_2F p, float r, const D2D1_COLOR_F& c) {
    if (DrawCall* d = recordCall(DrawCall::kDisc)) {
        setFloats(*d, p.x, p.y, 0.0f, 0.0f, r);
        d->color = c;
        return commitCall();
    }
    PROFILE(++gProfile.shapes);
    brush_->SetColor(c);
    dc_->FillEllipse(D2D1::Ellipse(p, r, r), brush_);
}

void App::circle(D2D1_POINT_2F p, float r, const D2D1_COLOR_F& c, float width, ID2D1StrokeStyle* style) {
    if (DrawCall* d = recordCall(DrawCall::kCircle)) {
        setFloats(*d, p.x, p.y, 0.0f, 0.0f, r, width);
        d->color = c;
        d->style = style;
        return commitCall();
    }
    PROFILE(++gProfile.shapes);
    brush_->SetColor(c);
    dc_->DrawEllipse(D2D1::Ellipse(p, r, r), brush_, width, style);
}

void App::polyline(const std::vector<D2D1_POINT_2F>& pts, const D2D1_COLOR_F& c, float width, ID2D1StrokeStyle* style) {
    if (pts.size() < 2) return;
    if (DrawCall* d = recordCall(DrawCall::kPolyline)) {
        setFloats(*d, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, width);
        d->points = pts;
        d->color  = c;
        d->style  = style;
        return commitCall();
    }
    PROFILE(++gProfile.geometries; gProfile.points += static_cast<unsigned>(pts.size()));
    ID2D1PathGeometry* geometry = nullptr;
    if (FAILED(d2d_->CreatePathGeometry(&geometry))) return;
    ID2D1GeometrySink* sink = nullptr;
    if (SUCCEEDED(geometry->Open(&sink))) {
        sink->BeginFigure(pts[0], D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddLines(pts.data() + 1, static_cast<UINT32>(pts.size() - 1));
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        const HRESULT hr = sink->Close();
        safeRelease(sink);
        if (SUCCEEDED(hr)) {
            brush_->SetColor(c);
            dc_->DrawGeometry(geometry, brush_, width, style);
        }
    }
    safeRelease(geometry);
}

void App::polygon(const D2D1_POINT_2F* pts, UINT32 n, const D2D1_COLOR_F& fill, const D2D1_COLOR_F& edge, float width) {
    if (DrawCall* d = recordCall(DrawCall::kPolygon)) {
        setFloats(*d, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, width);
        d->points.assign(pts, pts + n);
        d->color = fill;
        d->edge  = edge;
        return commitCall();
    }
    PROFILE(++gProfile.geometries; gProfile.points += n);
    ID2D1PathGeometry* geometry = nullptr;
    if (FAILED(d2d_->CreatePathGeometry(&geometry))) return;
    ID2D1GeometrySink* sink = nullptr;
    if (SUCCEEDED(geometry->Open(&sink))) {
        sink->BeginFigure(pts[0], D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLines(pts + 1, n - 1);
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        const HRESULT hr = sink->Close();
        safeRelease(sink);
        if (SUCCEEDED(hr)) {
            brush_->SetColor(fill);
            dc_->FillGeometry(geometry, brush_);
            brush_->SetColor(edge);
            dc_->DrawGeometry(geometry, brush_, width);
        }
    }
    safeRelease(geometry);
}

void App::image(ID2D1Bitmap* b, const D2D1_RECT_F& r, int version, float alpha) {
    if (!b) return;
    if (DrawCall* d = recordCall(DrawCall::kImage)) {
        setFloats(*d, r.left, r.top, r.right, r.bottom, alpha, static_cast<float>(version & 0xffffff));
        d->image = b;
        return commitCall();
    }
    PROFILE(++gProfile.shapes);
    dc_->DrawBitmap(b, &r, alpha, D2D1_INTERPOLATION_MODE_MULTI_SAMPLE_LINEAR, nullptr, nullptr);
}

const TextEntry* App::shapedText(const std::wstring& s, FontId f) {
    std::unordered_map<std::wstring, TextEntry>& cache = textCache_[f];
    auto it = cache.find(s);
    if (it == cache.end()) {
        TextEntry e;
        // A zero-size layout box: the text is positioned by hand in text() using its metrics.
        PROFILE(++gProfile.layouts; ULONG64 c0 = 0; QueryThreadCycleTime(GetCurrentThread(), &c0);
                gProfile.newLayouts += L"[" + s + L"] ");
        if (FAILED(dwrite_->CreateTextLayout(s.c_str(), static_cast<UINT32>(s.size()), font_[f], 0.0f, 0.0f, &e.layout)))
            return nullptr;
        e.layout->GetMetrics(&e.metrics);
        PROFILE(ULONG64 c1 = 0; QueryThreadCycleTime(GetCurrentThread(), &c1); gProfile.layoutCycles += c1 - c0);
        it = cache.emplace(s, e).first;
    }
    it->second.lastUsed = frameCounter_;
    return &it->second;
}

void App::trimTextCache(bool all) {
    for (std::unordered_map<std::wstring, TextEntry>& cache : textCache_) {
        for (auto it = cache.begin(); it != cache.end();) {
            if (all || frameCounter_ - it->second.lastUsed > 3) {
                it->second.layout->Release();
                it = cache.erase(it);
            } else {
                ++it;
            }
        }
    }
}

// Draws a single line of text aligned inside r (horizontally as the font specifies, vertically centred).
void App::text(const std::wstring& s, const D2D1_RECT_F& r, FontId f, const D2D1_COLOR_F& c) {
    if (DrawCall* d = recordCall(DrawCall::kText)) {
        setFloats(*d, r.left, r.top, r.right, r.bottom);
        d->font  = static_cast<uint8_t>(f);
        d->color = c;
        d->text  = s;
        if (f != kFontHelp) shapedText(s, f);  // keeps its layout in the cache, for when the layer is drawn again
        return commitCall();
    }
    brush_->SetColor(c);
    if (f == kFontHelp) {  // wrapped paragraph: drawn rarely, no caching needed
        dc_->DrawText(s.c_str(), static_cast<UINT32>(s.size()), font_[f], &r, brush_);
        return;
    }
    PROFILE(++gProfile.texts);
    const TextEntry* e = shapedText(s, f);
    if (!e) return;
    const DWRITE_TEXT_METRICS& m = e->metrics;
    float x = r.left;
    if (fontAlign_[f] == DWRITE_TEXT_ALIGNMENT_TRAILING) x = r.right - m.width;
    else if (fontAlign_[f] == DWRITE_TEXT_ALIGNMENT_CENTER) x = (r.left + r.right - m.width) * 0.5f;
    const float y = (r.top + r.bottom - m.height) * 0.5f;
    dc_->DrawTextLayout(D2D1::Point2F(x - m.left, y - m.top), e->layout, brush_);
}

float App::textWidth(const std::wstring& s, FontId f) {
    const TextEntry* e = shapedText(s, f);
    return e ? e->metrics.widthIncludingTrailingWhitespace : 0.0f;
}

// ---- Retained drawing (see RetainedLayer) ----------------------------------------------------------------
// The calls between beginLayer and endLayer are recorded; endLayer draws them.
void App::beginLayer(RetainedLayer& l, const D2D1_RECT_F& area, float slack, double hold) {
    const float       s = dpi_ / 96.0f, e = 1e-3f;  // (an edge on a whole pixel stays there, whatever the rounding)
    const D2D1_RECT_F a = D2D1::RectF(std::floor(area.left * s + e) / s, std::floor(area.top * s + e) / s,
                                      std::ceil(area.right * s - e) / s, std::ceil(area.bottom * s - e) / s);
    if (std::memcmp(&a, &l.area, sizeof(a)) != 0) l.valid = false;  // what the bitmap has is elsewhere
    l.area    = a;
    l.slack   = slack;
    l.hold    = hold;
    l.count   = 0;
    l.changed = false;
    l.liveCount = 0;
    rec_      = &l;
    recClips_.clear();
}

// The call to fill in while a layer is recorded (then commitCall), with the transform in force; else null.
DrawCall* App::recordCall(DrawCall::Kind kind) {
    if (!rec_) return nullptr;
    DrawCall& d = call_;
    d.kind      = kind;
    d.font      = 0;
    dc_->GetTransform(&d.transform);
    std::fill(std::begin(d.v), std::end(d.v), 0.0f);
    d.color = d.edge = D2D1_COLOR_F{};
    d.style          = nullptr;
    d.image          = nullptr;
    d.text.clear();
    d.points.clear();
    d.clip = live_ ? (recClips_.empty() ? rec_->area : intersection(rec_->area, recClips_.back())) : D2D1_RECT_F{};
    return &d;
}

// Keeps the call recorded: a live one to draw this frame; a still one in its place in the list,
// noting whether it differs from the one there last frame. (Assigning reuses the strings' memory.)
void App::commitCall() {
    RetainedLayer& l = *rec_;
    if (live_) {
        if (l.liveCount == l.live.size()) l.live.push_back(call_);
        else l.live[l.liveCount] = call_;
        ++l.liveCount;
        return;
    }
    if (l.count == l.calls.size()) {
        l.calls.push_back(call_);
        l.changed = true;
    } else if (!sameCall(l.calls[l.count], call_, l.slack)) {
        l.calls[l.count] = call_;
        l.changed        = true;
    }
    ++l.count;
}

void App::play(const DrawCall& d) {
    const D2D1_RECT_F r = D2D1::RectF(d.v[0], d.v[1], d.v[2], d.v[3]);
    switch (d.kind) {
    case DrawCall::kRect: fillRect(r, d.color); break;
    case DrawCall::kRectEdge: strokeRect(r, d.color); break;
    case DrawCall::kClip: clip(r); break;
    case DrawCall::kUnclip: unclip(); break;
    case DrawCall::kRound: fillRound(r, d.v[4], d.color); break;
    case DrawCall::kRoundEdge: strokeRound(r, d.v[4], d.color, d.v[5]); break;
    case DrawCall::kLine: line(D2D1::Point2F(d.v[0], d.v[1]), D2D1::Point2F(d.v[2], d.v[3]), d.color, d.v[5], d.style); break;
    case DrawCall::kDisc: disc(D2D1::Point2F(d.v[0], d.v[1]), d.v[4], d.color); break;
    case DrawCall::kCircle: circle(D2D1::Point2F(d.v[0], d.v[1]), d.v[4], d.color, d.v[5], d.style); break;
    case DrawCall::kPolyline: polyline(d.points, d.color, d.v[5], d.style); break;
    case DrawCall::kPolygon: polygon(d.points.data(), static_cast<UINT32>(d.points.size()), d.color, d.edge, d.v[5]); break;
    case DrawCall::kText: text(d.text, r, static_cast<FontId>(d.font), d.color); break;
    case DrawCall::kImage: image(d.image, r, static_cast<int>(d.v[5]), d.v[4]); break;
    }
}

// Text that changes from frame to frame: drawn over the layer's bitmap.
void App::liveText(const std::wstring& s, const D2D1_RECT_F& r, FontId f, const D2D1_COLOR_F& c) {
    live_ = true;
    text(s, r, f, c);
    live_ = false;
}

// The bitmap the layers keep their still parts in (see RetainedLayer), each in its own area. It is as
// big as the window, so that they are drawn into it at the same places and with the same transforms
// as into the window: text snaps to the same pixels. Called before a frame is drawn: when it is made
// again (the window's size changed), the layers draw theirs again.
bool App::prepareRetained() {
    if (!target_) return false;
    const D2D1_SIZE_U size = target_->GetPixelSize();
    if (retained_) {
        const D2D1_SIZE_U have = retained_->GetPixelSize();
        float             dx = 0.0f, dy = 0.0f;
        retained_->GetDpi(&dx, &dy);
        if (have.width == size.width && have.height == size.height && dx == dpi_) return true;
        safeRelease(retained_);
    }
    for (RetainedLayer* l : {&panelLayer_, &overlayLayer_, &energyLayer_, &phaseLayer_, &scopeLayer_}) l->valid = false;
    D2D1_BITMAP_PROPERTIES1 bp{};
    bp.pixelFormat   = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
    bp.dpiX          = dpi_;
    bp.dpiY          = dpi_;
    bp.bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET;
    if (FAILED(dc_->CreateBitmap(size, nullptr, 0, &bp, &retained_))) retained_ = nullptr;
    return retained_ != nullptr;
}

// Draws the layer recorded: its still part from the bitmap while it is the same as last frame (drawn
// into the bitmap first when it changed), clipped to its area; then its live part, each call clipped
// as it was when recorded.
void App::endLayer(RetainedLayer& l) {
    rec_ = nullptr;
    if (l.count != l.calls.size()) {  // fewer calls than last frame
        l.calls.resize(l.count);
        l.changed = true;
    }
    l.changes = l.changed ? l.changes + 1 : 0;
    if (l.changed) l.stale = true;
    if (l.stale && (l.hold <= 0.0 || nowSeconds() >= l.drawnAt + l.hold)) l.valid = false;
    const D2D1::Matrix3x2F identity = D2D1::Matrix3x2F::Identity();
    // A change now and then is drawn into the bitmap; one every frame (a slider being dragged, the
    // view turning) is drawn straight into the window instead, which saves drawing it twice.
    if (!l.valid && (l.changes < 2 || l.hold > 0.0) && retained_ && l.area.right > l.area.left && l.area.bottom > l.area.top) {
        PROFILE(++gProfile.layerBitmaps);
        dc_->SetTarget(retained_);
        dc_->SetTransform(identity);
        dc_->PushAxisAlignedClip(l.area, D2D1_ANTIALIAS_MODE_ALIASED);
        const D2D1_COLOR_F clear{0.0f, 0.0f, 0.0f, 0.0f};
        dc_->Clear(&clear);  // (within the clip)
        for (const DrawCall& d : l.calls) {
            dc_->SetTransform(d.transform);
            play(d);
        }
        dc_->SetTransform(identity);
        dc_->PopAxisAlignedClip();
        dc_->SetTarget(target_);
        l.valid = true, l.stale = false;
        l.drawnAt = l.hold > 0.0 ? nowSeconds() : 0.0;
        for (RetainedLayer* o : {&panelLayer_, &overlayLayer_, &energyLayer_, &phaseLayer_, &scopeLayer_})
            if (o != &l && o->area.left < l.area.right && l.area.left < o->area.right &&  // (focus mode: the view has
                o->area.top < l.area.bottom && l.area.top < o->area.bottom)               //  the window)
                o->valid = false;
    }
    dc_->SetTransform(identity);
    dc_->PushAxisAlignedClip(l.area, D2D1_ANTIALIAS_MODE_ALIASED);
    if (l.valid) {
        dc_->DrawBitmap(retained_, &l.area, 1.0f, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, &l.area, nullptr);
    } else {
        PROFILE(++gProfile.layerDirect);
        for (const DrawCall& d : l.calls) {
            dc_->SetTransform(d.transform);
            play(d);
        }
    }
    dc_->SetTransform(identity);
    dc_->PopAxisAlignedClip();
    for (size_t i = 0; i < l.liveCount;) {
        const D2D1_RECT_F c = l.live[i].clip;
        dc_->PushAxisAlignedClip(c, D2D1_ANTIALIAS_MODE_ALIASED);
        for (; i < l.liveCount && std::memcmp(&l.live[i].clip, &c, sizeof(c)) == 0; ++i) {
            dc_->SetTransform(l.live[i].transform);
            play(l.live[i]);
        }
        dc_->SetTransform(identity);
        dc_->PopAxisAlignedClip();
    }
}

// ---- Coordinates -------------------------------------------------------------------------------------
D2D1_POINT_2F App::toPanel(float x, float y) const {
    return D2D1::Point2F((x - panel_.left) / panelScale_, (y + panelScroll_) / panelScale_);
}

bool App::inCanvas(float x, float y) const {
    return x >= canvas_.left && x < canvas_.right && y >= canvas_.top && y < canvas_.bottom;
}


}  // namespace dpapp
