// app/map.cpp - the map of chaos.
#include "app.hpp"
#include "map_shader.hpp"

namespace dpapp {

// ---- Map of chaos ----------------------------------------------------------------------------------------
void App::mapRelease() {
    safeRelease(mapCS_);
    safeRelease(mapStateUAV_);
    safeRelease(mapFlipUAV_);
    safeRelease(mapState_);
    safeRelease(mapFlipBuf_);
    safeRelease(mapStaging_);
    safeRelease(mapCB_);
    safeRelease(mapBitmap_);
    mapFresh_   = true;  // what the buffers held is gone: start again
    mapPending_ = false;
}

bool App::mapInit() {
    if (mapCS_) return true;
    if (mapFailed_ || !d3d_) return false;
    mapFailed_ = true;  // until it works
    if (d3d_->GetFeatureLevel() < D3D_FEATURE_LEVEL_11_0) return false;
    const auto compile = v3d::detail::shaderCompiler();
    if (!compile) return false;
    ID3DBlob *code = nullptr, *messages = nullptr;
    const HRESULT hr = compile(kMapShader, sizeof(kMapShader) - 1, "map", nullptr, nullptr, "csMap", "cs_5_0",
                               D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &messages);
    safeRelease(messages);
    if (FAILED(hr)) return false;
    const bool shader = SUCCEEDED(d3d_->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &mapCS_));
    safeRelease(code);
    if (!shader) return false;
    const UINT n = kMapSize * kMapSize;
    auto structured = [&](UINT stride, ID3D11Buffer** buf, ID3D11UnorderedAccessView** uav) {
        D3D11_BUFFER_DESC d{};
        d.ByteWidth           = stride * n;
        d.Usage               = D3D11_USAGE_DEFAULT;
        d.BindFlags           = D3D11_BIND_UNORDERED_ACCESS;
        d.MiscFlags           = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        d.StructureByteStride = stride;
        if (FAILED(d3d_->CreateBuffer(&d, nullptr, buf))) return false;
        D3D11_UNORDERED_ACCESS_VIEW_DESC v{};
        v.Format             = DXGI_FORMAT_UNKNOWN;
        v.ViewDimension      = D3D11_UAV_DIMENSION_BUFFER;
        v.Buffer.NumElements = n;
        return SUCCEEDED(d3d_->CreateUnorderedAccessView(*buf, &v, uav));
    };
    D3D11_BUFFER_DESC st{};
    st.ByteWidth      = 4 * n;
    st.Usage          = D3D11_USAGE_STAGING;
    st.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    D3D11_BUFFER_DESC cb{};
    cb.ByteWidth      = 80;
    cb.Usage          = D3D11_USAGE_DYNAMIC;
    cb.BindFlags      = D3D11_BIND_CONSTANT_BUFFER;
    cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (!structured(16, &mapState_, &mapStateUAV_) || !structured(4, &mapFlipBuf_, &mapFlipUAV_) ||
        FAILED(d3d_->CreateBuffer(&st, nullptr, &mapStaging_)) || FAILED(d3d_->CreateBuffer(&cb, nullptr, &mapCB_))) {
        mapRelease();
        return false;
    }
    mapFailed_ = false;
    mapFresh_  = true;
    return true;
}

// The flip value the map has for these angles (radians, wrapped), and whether there is too little energy.
float App::mapValueAt(double th1, double th2, bool& cant) const {
    const int n = kMapSize;
    const int px = std::clamp(static_cast<int>((wrapAngle(th1) / kPi + 1.0) * 0.5 * n), 0, n - 1);
    const int py = std::clamp(static_cast<int>((1.0 - wrapAngle(th2) / kPi) * 0.5 * n), 0, n - 1);
    const size_t i = static_cast<size_t>(py) * n + px;
    cant = i < mapCant_.size() && mapCant_[i];
    return i < mapFlip_.size() ? mapFlip_[i] : 0.0f;
}

std::wstring App::mapSays(float f, bool cant) const {
    if (cant) return L"never: too little energy for either arm to go over the top";
    if (f >= 1e8f) return L"the single-precision integration blew up here";
    if (f > 0.0f) return wfmt(L"arm 1 goes over the top after %.1f s", f);
    if (f < 0.0f) return wfmt(L"arm 2 goes over the top after %.1f s", -f);
    return mapDone_ ? wfmt(L"neither arm goes over within %.0f s", kMapSeconds) : wfmt(L"not within the %.0f s computed yet", mapShownT_);
}

bool App::mapAngles(float x, float y, double& th1, double& th2) const {
    const D2D1_RECT_F& r = mapRect_;
    if (x < r.left || x >= r.right || y < r.top || y >= r.bottom) return false;
    // The centre of the map's pixel there: the very angles it was computed from.
    const int px = std::clamp(static_cast<int>((x - r.left) / (r.right - r.left) * kMapSize), 0, kMapSize - 1);
    const int py = std::clamp(static_cast<int>((y - r.top) / (r.bottom - r.top) * kMapSize), 0, kMapSize - 1);
    th1 = ((px + 0.5) / kMapSize * 2.0 - 1.0) * kPi;
    th2 = (1.0 - (py + 0.5) / kMapSize * 2.0) * kPi;
    return true;
}

void App::mapUpdate(double dt) {
    if (!mapInit()) return;
    const dp::Params& p = sim_.params();
    if (std::memcmp(&p, &mapParams_, sizeof(p)) != 0) mapFresh_ = true;  // the sliders moved: compute it again
    // The last pass's results, copied a frame ago: the GPU has them by now.
    if (mapPending_) {
        D3D11_MAPPED_SUBRESOURCE m{};
        if (SUCCEEDED(d3dContext_->Map(mapStaging_, 0, D3D11_MAP_READ, 0, &m))) {
            const size_t n = static_cast<size_t>(kMapSize) * kMapSize;
            mapFlip_.assign(static_cast<const float*>(m.pData), static_cast<const float*>(m.pData) + n);
            d3dContext_->Unmap(mapStaging_, 0);
            mapShownT_ = mapPendingT_;
            if (mapShownT_ >= kMapSeconds - 1e-9) mapDone_ = true;
            // The colours: log of the time to the first flip, on the trails' plasma scale, from yellow
            // (at once) to purple (late); dark where it did not happen.
            mapPixels_.resize(n);
            const double span = std::log(kMapSeconds / kMapFastest);
            for (size_t i = 0; i < n; ++i) {
                const float f = mapFlip_[i];
                uint32_t    c;
                if (mapCant_[i]) {
                    c = 0x262C38;
                } else if (f == 0.0f || f >= 1e8f) {
                    c = mapDone_ ? 0x05060A : 0x12151B;
                } else {
                    const double u = std::clamp(std::log(std::fabs(f) / kMapFastest) / span, 0.0, 1.0);
                    float rgb[3];
                    speedColor(static_cast<float>(1.0 - u), rgb);
                    c = (static_cast<uint32_t>(rgb[0] * 255.0f + 0.5f) << 16) | (static_cast<uint32_t>(rgb[1] * 255.0f + 0.5f) << 8) |
                        static_cast<uint32_t>(rgb[2] * 255.0f + 0.5f);
                }
                mapPixels_[i] = 0xFF000000u | c;
            }
            if (!mapBitmap_ && dc_)
                dc_->CreateBitmap(D2D1::SizeU(kMapSize, kMapSize), nullptr, 0,
                                  D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
                                  &mapBitmap_);
            if (mapBitmap_) mapBitmap_->CopyFromMemory(nullptr, mapPixels_.data(), kMapSize * 4);
        }
        mapPending_ = false;
    }
    if (mapFresh_) {
        mapFresh_  = false;
        mapDone_   = false;
        mapParams_ = p;
        mapT_      = 0.0;
        mapShownT_ = 0.0;
        mapFlip_.assign(static_cast<size_t>(kMapSize) * kMapSize, 0.0f);
        // Too little energy: released at rest with potential energy V, an arm can only go over if V is
        // at least the lowest potential energy with that arm straight up.
        const dp::ArmInertia& A = sim_.model().inertia(0);
        const dp::ArmInertia& B = sim_.model().inertia(1);
        const double k1 = (A.S + B.m * A.L) * p.gravity, k2 = B.S * p.gravity, least = -std::fabs(k1 - k2);
        mapCant_.resize(static_cast<size_t>(kMapSize) * kMapSize);
        for (int py = 0; py < kMapSize; ++py)
            for (int px = 0; px < kMapSize; ++px) {
                const double th1 = ((px + 0.5) / kMapSize * 2.0 - 1.0) * kPi, th2 = (1.0 - (py + 0.5) / kMapSize * 2.0) * kPi;
                mapCant_[static_cast<size_t>(py) * kMapSize + px] = -k1 * std::cos(th1) - k2 * std::cos(th2) < least ? 1 : 0;
            }
        // A step small enough for the shorter arm's swing; more steps a pass while frames stay quick.
        const double shorter = std::min(p.arm[0].length, p.arm[1].length);
        mapH_ = std::clamp(0.015 * std::sqrt(shorter / std::max(p.gravity, 0.01)), 0.0005, 0.005);
    } else if (mapDone_) {
        return;
    } else if (dt > 0.0) {
        mapSteps_ = std::clamp(dt < 0.022 ? mapSteps_ * 1.2 : dt > 0.03 ? mapSteps_ * 0.7 : mapSteps_, 10.0, 2000.0);
    }
    if (mapT_ >= kMapSeconds - 1e-9) return;
    const int steps = static_cast<int>(std::max(1.0, std::min(mapSteps_, std::ceil((kMapSeconds - mapT_) / mapH_))));
    // The constants, as the shader's cbuffer lays them out.
    const dp::ArmInertia& A = sim_.model().inertia(0);
    const dp::ArmInertia& B = sim_.model().inertia(1);
    const double rho = p.airDensity;
    struct {
        float    mass[4], grav[4], drag[4], arms[4];
        uint32_t grid[4];
    } c{};
    c.mass[0] = static_cast<float>(A.J + B.m * A.L * A.L);
    c.mass[1] = static_cast<float>(A.L * B.S);
    c.mass[2] = static_cast<float>(B.J);
    c.mass[3] = static_cast<float>(mapH_);
    c.grav[0] = static_cast<float>((A.S + B.m * A.L) * p.gravity);
    c.grav[1] = static_cast<float>(B.S * p.gravity);
    c.grav[2] = static_cast<float>(p.jointFriction);
    c.grav[3] = static_cast<float>(mapT_);
    if (rho > 0.0) {
        for (int a = 0; a < 2; ++a) {
            const double r = p.arm[a].bobRadius;
            c.drag[a]      = static_cast<float>(r > 0.0 ? 0.5 * rho * p.sphereDragCoef * kPi * r * r : 0.0);
            c.drag[2 + a]  = static_cast<float>(0.5 * rho * p.rodDragCoef * p.arm[a].rodDiameter);
        }
    }
    c.arms[0] = static_cast<float>(p.arm[0].length);
    c.arms[1] = static_cast<float>(p.arm[1].length);
    c.grid[0] = kMapSize;
    c.grid[1] = static_cast<uint32_t>(steps);
    c.grid[2] = mapT_ == 0.0 ? 1u : 0u;
    D3D11_MAPPED_SUBRESOURCE m{};
    if (FAILED(d3dContext_->Map(mapCB_, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return;
    std::memcpy(m.pData, &c, sizeof(c));
    d3dContext_->Unmap(mapCB_, 0);
    ID3D11UnorderedAccessView* uavs[2] = {mapStateUAV_, mapFlipUAV_};
    d3dContext_->CSSetShader(mapCS_, nullptr, 0);
    d3dContext_->CSSetConstantBuffers(0, 1, &mapCB_);
    d3dContext_->CSSetUnorderedAccessViews(0, 2, uavs, nullptr);
    d3dContext_->Dispatch((kMapSize * kMapSize + 63) / 64, 1, 1);
    ID3D11UnorderedAccessView* none[2] = {nullptr, nullptr};
    d3dContext_->CSSetUnorderedAccessViews(0, 2, none, nullptr);
    d3dContext_->CSSetShader(nullptr, nullptr, 0);
    d3dContext_->CopyResource(mapStaging_, mapFlipBuf_);
    mapT_ = std::min(kMapSeconds, mapT_ + steps * mapH_);
    mapPending_  = true;
    mapPendingT_ = mapT_;
}

// Starts the pendulum at rest from these angles, as a set-up of its own, and closes the map.
void App::mapStart(double th1, double th2) {
    bool        cant = false;
    const float f    = mapValueAt(th1, th2, cant);
    pushUndo(L"starting from the map", true);
    if (agentOn_) setAgent(false);
    dp::State st;
    st.th1      = th1;
    st.th2      = th2;
    preset_     = -1;
    presetParams_ = params_;
    setupTitle_ = wfmt(L"From the map: %.0f" U_DEG L" / %.0f" U_DEG, th1 * 180.0 / kPi, th2 * 180.0 / kPi);
    setupNote_  = L"Released at rest from a point of the map of chaos (M): " + mapSays(f, cant) +
                  L", by the map's own single-precision run";
    initial_    = st;
    restart(st);
    paused_  = false;
    mapOpen_ = false;
    showNotice(L"Started from " + wfmt(L"%.0f" U_DEG L" / %.0f" U_DEG, th1 * 180.0 / kPi, th2 * 180.0 / kPi) + L": the map says " +
               mapSays(f, cant));
}

// The map, over the 3D view: the image with its axes, a readout of the point under the mouse, the
// colour scale, and how far the computation has got.
void App::drawMap() {
    fillRect(canvas_, hex(0x000000, 0.6f));
    const float cw = canvas_.right - canvas_.left, ch = canvas_.bottom - canvas_.top;
    const float side = std::floor(std::max(120.0f, std::min(ch - 208.0f, cw - 240.0f)));
    const float W = std::max(side + 120.0f, 700.0f), H = side + 214.0f;
    const float bx = canvas_.left + std::floor(0.5f * (cw - W)), by = canvas_.top + std::floor(0.5f * (ch - H));
    const D2D1_RECT_F box = D2D1::RectF(bx, by, bx + W, by + H);
    fillRound(box, 12.0f, hex(theme::kCard));
    strokeRound(box, 12.0f, hex(theme::kLine));
    const float L = bx + std::floor(0.5f * (W - side)) + 10.0f;  // (room on the left for the angles)
    text(L"Map of chaos", D2D1::RectF(bx + 24.0f, by + 14.0f, box.right - 24.0f, by + 42.0f), kFontTitle, hex(theme::kText));
    text(mapDone_ ? std::wstring(L"done") : wfmt(L"computing: %.0f of %.0f s", mapShownT_, kMapSeconds),
         D2D1::RectF(bx + 24.0f, by + 18.0f, box.right - 24.0f, by + 40.0f), kFontSmallRight, hex(mapDone_ ? theme::kGood : theme::kMuted));
    text(L"Released at rest from every pair of angles: how soon an arm first goes over the top",
         D2D1::RectF(bx + 24.0f, by + 44.0f, box.right - 24.0f, by + 62.0f), kFontSmall, hex(theme::kMuted));
    mapRect_ = D2D1::RectF(L, by + 90.0f, L + side, by + 90.0f + side);
    if (mapFailed_) {
        text(L"The map needs a Direct3D 11 graphics card (compute shaders)", mapRect_, kFontBody, hex(theme::kWarn));
    } else if (mapBitmap_) {
        dc_->DrawBitmap(mapBitmap_, mapRect_, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    } else {
        fillRect(mapRect_, hex(0x12151B));
    }
    strokeRound(mapRect_, 1.0f, hex(theme::kLine));
    // Axes: theta 1 across, theta 2 up.
    for (int k = -2; k <= 2; ++k) {
        const float fx = mapRect_.left + (k + 2) * 0.25f * side, fy = mapRect_.top + (2 - k) * 0.25f * side;
        const std::wstring v = k == 0 ? L"0" U_DEG : wfmt(L"%ls%d" U_DEG, k < 0 ? U_MINUS : L"", std::abs(k) * 90);
        line(D2D1::Point2F(fx, mapRect_.bottom), D2D1::Point2F(fx, mapRect_.bottom + 5.0f), hex(theme::kMuted));
        text(v, D2D1::RectF(fx - 30.0f, mapRect_.bottom + 6.0f, fx + 30.0f, mapRect_.bottom + 22.0f), kFontSmallCenter, hex(theme::kMuted));
        line(D2D1::Point2F(mapRect_.left - 5.0f, fy), D2D1::Point2F(mapRect_.left, fy), hex(theme::kMuted));
        text(v, D2D1::RectF(mapRect_.left - 70.0f, fy - 8.0f, mapRect_.left - 8.0f, fy + 8.0f), kFontSmallRight, hex(theme::kMuted));
    }
    text(U_THETA U_SUB1 L"  (arm 1)", D2D1::RectF(mapRect_.right - 120.0f, mapRect_.bottom + 22.0f, mapRect_.right, mapRect_.bottom + 40.0f),
         kFontSmallRight, hex(theme::kArm1));
    text(U_THETA U_SUB2 L"  (arm 2)", D2D1::RectF(mapRect_.left - 70.0f, mapRect_.top - 22.0f, mapRect_.left + 80.0f, mapRect_.top - 4.0f), kFontSmall,
         hex(theme::kArm2));
    // Where the current set-up starts: a ring.
    {
        const double i1 = wrapAngle(initial_.th1), i2 = wrapAngle(initial_.th2);
        const D2D1_POINT_2F c = D2D1::Point2F(mapRect_.left + static_cast<float>((i1 / kPi + 1.0) * 0.5) * side,
                                              mapRect_.top + static_cast<float>((1.0 - i2 / kPi) * 0.5) * side);
        circle(c, 6.0f, hex(0x000000, 0.6f), 3.0f);
        circle(c, 6.0f, hex(0xFFFFFF), 1.5f);
    }
    // The point under the mouse.
    float ty = mapRect_.bottom + 44.0f;
    double th1, th2;
    std::wstring say = L"Point at the map to read it; click to start the pendulum there";
    if (mapAngles(mouseX_, mouseY_, th1, th2)) {
        bool        cant = false;
        const float f    = mapValueAt(th1, th2, cant);
        say = wfmt(U_THETA U_SUB1 L" %.0f" U_DEG L",  " U_THETA U_SUB2 L" %.0f" U_DEG L":  ", th1 * 180.0 / kPi, th2 * 180.0 / kPi) +
              mapSays(f, cant) + L"  " U_DOT L"  click to start it";
        line(D2D1::Point2F(mouseX_, mapRect_.top), D2D1::Point2F(mouseX_, mapRect_.bottom), hex(0xFFFFFF, 0.35f));
        line(D2D1::Point2F(mapRect_.left, mouseY_), D2D1::Point2F(mapRect_.right, mouseY_), hex(0xFFFFFF, 0.35f));
    }
    text(say, D2D1::RectF(bx + 24.0f, ty, box.right - 24.0f, ty + 18.0f), kFontSmall, hex(theme::kText));
    ty += 26.0f;
    // The colour scale.
    float lx = bx + 24.0f;
    const std::wstring first = L"Goes over after";
    text(first, D2D1::RectF(lx, ty, lx + 120.0f, ty + 18.0f), kFontSmall, hex(theme::kMuted));
    lx += textWidth(first, kFontSmall) + 8.0f;
    constexpr int kSteps = 32;
    const float   gw     = 150.0f;
    for (int i = 0; i < kSteps; ++i) {
        float rgb[3];
        speedColor(1.0f - (static_cast<float>(i) + 0.5f) / kSteps, rgb);
        fillRect(D2D1::RectF(lx + gw * i / kSteps, ty + 5.0f, lx + gw * (i + 1) / kSteps + 0.5f, ty + 13.0f), D2D1::ColorF(rgb[0], rgb[1], rgb[2], 1.0f));
    }
    text(wfmt(L"%.1f s", kMapFastest), D2D1::RectF(lx - 40.0f, ty + 14.0f, lx + 40.0f, ty + 30.0f), kFontSmallCenter, hex(theme::kMuted));
    text(L"5 s", D2D1::RectF(lx + gw * 0.5f - 40.0f, ty + 14.0f, lx + gw * 0.5f + 40.0f, ty + 30.0f), kFontSmallCenter, hex(theme::kMuted));
    text(wfmt(L"%.0f s", kMapSeconds), D2D1::RectF(lx + gw - 40.0f, ty + 14.0f, lx + gw + 40.0f, ty + 30.0f), kFontSmallCenter, hex(theme::kMuted));
    lx += gw + 24.0f;
    auto swatch = [&](uint32_t c, const std::wstring& label) {
        fillRect(D2D1::RectF(lx, ty + 3.0f, lx + 12.0f, ty + 15.0f), hex(c));
        strokeRound(D2D1::RectF(lx, ty + 3.0f, lx + 12.0f, ty + 15.0f), 1.0f, hex(theme::kLine));
        text(label, D2D1::RectF(lx + 18.0f, ty, lx + 400.0f, ty + 18.0f), kFontSmall, hex(theme::kMuted));
        lx += 30.0f + textWidth(label, kFontSmall);
    };
    swatch(0x05060A, wfmt(L"not within %.0f s", kMapSeconds));
    swatch(0x262C38, L"never: too little energy");
    ty += 34.0f;
    text(L"The sliders change the map  " U_DOT L"  the ring is where the pendulum started  " U_DOT L"  M or Esc closes",
         D2D1::RectF(bx + 24.0f, ty, box.right - 24.0f, ty + 18.0f), kFontSmall, hex(theme::kFaint));
}

void App::showNotice(const std::wstring& text, bool bad) {
    const double lasts = 4.0 + 0.05 * std::max(0.0, static_cast<double>(text.size()) - 60.0);  // as long as reading it takes
    notice_      = text;
    noticeBad_   = bad;
    noticeUntil_ = nowSeconds() + lasts;
    if (hwnd_) SetTimer(hwnd_, 4, static_cast<UINT>(1000.0 * lasts) + 100, nullptr);  // to take it away while nothing else moves
}

// The notice: a small card at the top of the 3D view, under where the paused badge shows.
void App::drawNotice() {
    if (notice_.empty() || nowSeconds() >= noticeUntil_) return;
    const float room = canvas_.right - canvas_.left - 72.0f;
    std::vector<std::wstring> lines{notice_};
    float wide = textWidth(notice_, kFontSmall), least = wide;
    if (wide > room)  // in two lines, best with a sentence in each
        for (size_t k = notice_.find(L' ', 1); k != std::wstring::npos; k = notice_.find(L' ', k + 1)) {
            const std::wstring a = notice_.substr(0, k), b = notice_.substr(k + 1);
            const float        l = std::max(textWidth(a, kFontSmall), textWidth(b, kFontSmall)), bad = l < room && a.back() == L'.' ? l - 150.0f : l;
            if (bad < least) least = bad, wide = l, lines = {a, b};
        }
    const float w = std::min(wide, room) + 32.0f, h = 14.0f + 18.0f * static_cast<float>(lines.size());
    float       cx = 0.5f * (canvas_.left + canvas_.right);
    if (const float beside = scopeRect().right; benchOpen_ && beside > 0.0f && w < canvas_.right - 134.0f - beside)
        cx = 0.5f * (beside + canvas_.right - 134.0f);  // on the hardware bench, clear of the texts at the left
    const float       top = canvas_.top + 56.0f;
    const D2D1_RECT_F b = D2D1::RectF(cx - 0.5f * w, top, cx + 0.5f * w, top + h);
    const uint32_t    c = noticeBad_ ? theme::kWarn : theme::kGood;
    fillRound(b, 8.0f, hex(theme::kSurface, 0.96f));
    strokeRound(b, 8.0f, hex(c, 0.7f));
    for (size_t i = 0; i < lines.size(); ++i) {
        const float y = b.top + 7.0f + 18.0f * static_cast<float>(i);
        text(lines[i], D2D1::RectF(b.left + 12.0f, y, b.right - 12.0f, y + 18.0f), kFontSmallCenter, hex(theme::kText));
    }
}


}  // namespace dpapp
