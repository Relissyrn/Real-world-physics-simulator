// app/startup.cpp - start-up: the window, Direct2D, Direct3D and the fonts.
#include "lab.hpp"

namespace dpapp {

App::App() = default;

App::~App() {
    discardDeviceResources();
    trimTextCache(true);
    for (IDWriteTextFormat*& f : font_) safeRelease(f);
    safeRelease(roundStroke_);
    safeRelease(plotStroke_);
    safeRelease(dashStroke_);
    safeRelease(cursorStroke_);
    safeRelease(dash_);
    safeRelease(dwrite_);
    safeRelease(d2d_);
}

// ---- Start-up ------------------------------------------------------------------------------
bool App::init(HINSTANCE instance, int showCmd, const std::wstring& policyFile) {
    enableDpiAwareness();
    if (!createDeviceIndependentResources()) {
        MessageBoxW(nullptr, L"Direct2D / DirectWrite could not be initialised.", L"Double Pendulum", MB_ICONERROR);
        return false;
    }

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc   = &App::wndProc;
    wc.hInstance     = instance;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon         = LoadIconW(nullptr, IDI_APPLICATION);
    wc.lpszClassName = L"DoublePendulumSimulator";
    if (!RegisterClassExW(&wc)) return false;

    // 1440 x 900 DIPs of client area, limited to the work area of the screen.
    const float sysDpi = dpiForWindow(nullptr);
    RECT work{0, 0, 1600, 1000};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int workW = work.right - work.left, workH = work.bottom - work.top;
    RECT wr{0, 0, static_cast<LONG>(1440.0f * sysDpi / 96.0f), static_cast<LONG>(900.0f * sysDpi / 96.0f)};
    AdjustWindowRectEx(&wr, WS_OVERLAPPEDWINDOW, FALSE, 0);
    const int ww = std::min<int>(wr.right - wr.left, workW * 96 / 100);
    const int wh = std::min<int>(wr.bottom - wr.top, workH * 96 / 100);

    hwnd_ = CreateWindowExW(0, wc.lpszClassName, L"Double Pendulum " U_EMDASH L" real-world physics simulator",
                            WS_OVERLAPPEDWINDOW, work.left + (workW - ww) / 2, work.top + (workH - wh) / 2, ww, wh,
                            nullptr, nullptr, instance, this);
    if (!hwnd_) return false;
    useDarkTitleBar(hwnd_);
    DragAcceptFiles(hwnd_, TRUE);  // a policy file dropped on the window runs in agent mode
    loadPreset(0);
    policyPath_ = exeDirectory() + L"policy.ckpt";
    const bool setupFile = policyFile.size() > 8 && _wcsicmp(policyFile.c_str() + policyFile.size() - 8, L".dpsetup") == 0;
    const bool circuit   = isCircuit(policyFile);
    if (setupFile) {  // a set-up named on the command line (or opened from Explorer): start from it
        openSetupFile(policyFile);
    } else if (!policyFile.empty() && !circuit) {  // a policy named on the command line: start in agent mode, hanging at rest
        openPolicy(policyFile);
        restart(dp::State{});
        setAgent(true);
    }
    loadSettings(showCmd, !policyFile.empty() && !circuit);  // (shows the window, where it was)
    if (circuit) openCircuit(policyFile);                    // in front of the pendulum, which is as it was last
    undoQuiet_ = false;  // (what it started with is not to be undone)
    UpdateWindow(hwnd_);
    return true;
}

bool App::createDeviceIndependentResources() {
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), nullptr,
                                 reinterpret_cast<void**>(&d2d_))))
        return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(&dwrite_))))
        return false;

    const D2D1_STROKE_STYLE_PROPERTIES round = D2D1::StrokeStyleProperties(
        D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND);
    if (FAILED(d2d_->CreateStrokeStyle(&round, nullptr, 0, &roundStroke_))) return false;
    const D2D1_STROKE_STYLE_PROPERTIES plot = D2D1::StrokeStyleProperties(
        D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_BEVEL);
    if (FAILED(d2d_->CreateStrokeStyle(&plot, nullptr, 0, &plotStroke_))) return false;
    const D2D1_STROKE_STYLE_PROPERTIES dash = D2D1::StrokeStyleProperties(
        D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_ROUND, 10.0f, D2D1_DASH_STYLE_CUSTOM);
    const float dashes[2] = {4.0f, 3.0f};
    if (FAILED(d2d_->CreateStrokeStyle(&dash, dashes, 2, &dashStroke_))) return false;
    const float eighth = 0.25f * v3d::kPiF * 10.0f / 1.5f;  // an eighth of the ring, in stroke widths
    const float ring[2] = {eighth, eighth};
    if (FAILED(d2d_->CreateStrokeStyle(&dash, ring, 2, &cursorStroke_))) return false;

    struct FontSpec {
        FontId                id;
        float                 size;
        DWRITE_FONT_WEIGHT    weight;
        DWRITE_TEXT_ALIGNMENT align;
    };
    const FontSpec specs[] = {
        {kFontTitle,       20.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING},
        {kFontHeading,     15.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING},
        {kFontSection,     11.0f, DWRITE_FONT_WEIGHT_BOLD,      DWRITE_TEXT_ALIGNMENT_LEADING},
        {kFontBody,        13.0f, DWRITE_FONT_WEIGHT_NORMAL,    DWRITE_TEXT_ALIGNMENT_LEADING},
        {kFontBodyRight,   13.0f, DWRITE_FONT_WEIGHT_NORMAL,    DWRITE_TEXT_ALIGNMENT_TRAILING},
        {kFontKey,         13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING},
        {kFontValue,       13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING},
        {kFontButton,      13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER},
        {kFontSmall,       11.5f, DWRITE_FONT_WEIGHT_NORMAL,    DWRITE_TEXT_ALIGNMENT_LEADING},
        {kFontSmallRight,  11.5f, DWRITE_FONT_WEIGHT_NORMAL,    DWRITE_TEXT_ALIGNMENT_TRAILING},
        {kFontSmallCenter, 11.5f, DWRITE_FONT_WEIGHT_NORMAL,    DWRITE_TEXT_ALIGNMENT_CENTER},
        {kFontBadge,       11.0f, DWRITE_FONT_WEIGHT_BOLD,      DWRITE_TEXT_ALIGNMENT_CENTER},
        {kFontHelp,        13.5f, DWRITE_FONT_WEIGHT_NORMAL,    DWRITE_TEXT_ALIGNMENT_LEADING},
        {kFontCode,        13.0f, DWRITE_FONT_WEIGHT_NORMAL,    DWRITE_TEXT_ALIGNMENT_LEADING},
        {kFontPin,         9.5f,  DWRITE_FONT_WEIGHT_NORMAL,    DWRITE_TEXT_ALIGNMENT_LEADING},
    };
    for (const FontSpec& s : specs) {
        IDWriteTextFormat*& f = font_[s.id];
        if (FAILED(dwrite_->CreateTextFormat(s.id == kFontCode ? L"Consolas" : L"Segoe UI", nullptr, s.weight, DWRITE_FONT_STYLE_NORMAL,
                                             DWRITE_FONT_STRETCH_NORMAL, s.size, L"en-us", &f)))
            return false;
        f->SetTextAlignment(s.align);
        f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        fontAlign_[s.id] = s.align;
    }
    font_[kFontHelp]->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    font_[kFontHelp]->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    return true;
}

HRESULT App::createDeviceResources() {
    if (dc_) return S_OK;
    RECT rc;
    GetClientRect(hwnd_, &rc);

    // Direct3D 11 on the graphics card, or on the processor (WARP) if the card has no driver for it.
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
                                        D3D_FEATURE_LEVEL_10_0};
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;  // Direct2D draws with the same device
    HRESULT    hr    = E_FAIL;
    for (const D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
        hr = D3D11CreateDevice(nullptr, type, nullptr, flags, levels, 4, D3D11_SDK_VERSION, &d3d_, nullptr, &d3dContext_);
        if (hr == E_INVALIDARG)  // a Direct3D runtime that does not know feature level 11.1
            hr = D3D11CreateDevice(nullptr, type, nullptr, flags, levels + 1, 3, D3D11_SDK_VERSION, &d3d_, nullptr,
                                   &d3dContext_);
        if (SUCCEEDED(hr)) break;
    }
    if (FAILED(hr)) return hr;

    IDXGIDevice1*  dxgiDevice = nullptr;
    IDXGIAdapter*  adapter    = nullptr;
    IDXGIFactory2* factory    = nullptr;
    hr = d3d_->QueryInterface(__uuidof(IDXGIDevice1), reinterpret_cast<void**>(&dxgiDevice));
    if (SUCCEEDED(hr)) {
        dxgiDevice->SetMaximumFrameLatency(1);  // never queue frames ahead: the least lag behind the mouse
        hr = dxgiDevice->GetAdapter(&adapter);
    }
    if (SUCCEEDED(hr)) hr = adapter->GetParent(__uuidof(IDXGIFactory2), reinterpret_cast<void**>(&factory));
    if (SUCCEEDED(hr)) {
        DXGI_SWAP_CHAIN_DESC1 sd{};
        sd.Width            = static_cast<UINT>(std::max<LONG>(1, rc.right - rc.left));
        sd.Height           = static_cast<UINT>(std::max<LONG>(1, rc.bottom - rc.top));
        sd.Format           = DXGI_FORMAT_B8G8R8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.BufferUsage      = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.Scaling          = DXGI_SCALING_STRETCH;
        sd.AlphaMode        = DXGI_ALPHA_MODE_IGNORE;
        // The flip model where Windows has it (10 and later), else the older blit model.
        for (const DXGI_SWAP_EFFECT effect :
             {DXGI_SWAP_EFFECT_FLIP_DISCARD, DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, DXGI_SWAP_EFFECT_DISCARD}) {
            sd.SwapEffect  = effect;
            sd.BufferCount = effect == DXGI_SWAP_EFFECT_DISCARD ? 1 : 2;
            hr = factory->CreateSwapChainForHwnd(d3d_, hwnd_, &sd, nullptr, nullptr, &swapChain_);
            if (SUCCEEDED(hr)) break;
        }
    }
    if (SUCCEEDED(hr)) factory->MakeWindowAssociation(hwnd_, DXGI_MWA_NO_ALT_ENTER);  // no full screen on Alt+Enter
    if (SUCCEEDED(hr)) hr = d2d_->CreateDevice(dxgiDevice, &d2dDevice_);
    if (SUCCEEDED(hr)) hr = d2dDevice_->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc_);
    if (SUCCEEDED(hr) && FAILED(dc_->QueryInterface(__uuidof(ID2D1DeviceContext1), reinterpret_cast<void**>(&dc1_))))
        dc1_ = nullptr;  // before Windows 8.1: the charts' curves are tessellated every frame
    safeRelease(factory);
    safeRelease(adapter);
    safeRelease(dxgiDevice);
    if (SUCCEEDED(hr)) hr = createTarget();
    if (SUCCEEDED(hr)) {
        dc_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        hr = dc_->CreateSolidColorBrush(hex(0xFFFFFF), &brush_);
    }
    if (SUCCEEDED(hr)) {
        ID2D1GradientStopCollection* stops = nullptr;
        const D2D1_GRADIENT_STOP bg[2] = {{0.0f, hex(theme::kBgTop)}, {1.0f, hex(theme::kBgBottom)}};
        hr = dc_->CreateGradientStopCollection(bg, 2, &stops);
        if (SUCCEEDED(hr))
            hr = dc_->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, 1)), stops, &background_);
        safeRelease(stops);
    }
    if (FAILED(hr)) {
        discardDeviceResources();
        return hr;
    }

    // The 3D view: its shaders, meshes and states. Without it, the rest of the window still works.
    std::string error;
    renderError_.clear();
    if (!renderer_.init(d3d_, d3dContext_, error)) renderError_ = widen(error);
    return S_OK;
}

// Direct2D draws into the swap chain's back buffer through a bitmap that shares its memory.
HRESULT App::createTarget() {
    HRESULT       hr      = swapChain_->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&backBuffer_));
    IDXGISurface* surface = nullptr;
    if (SUCCEEDED(hr)) hr = backBuffer_->QueryInterface(__uuidof(IDXGISurface), reinterpret_cast<void**>(&surface));
    if (SUCCEEDED(hr)) {
        D2D1_BITMAP_PROPERTIES1 bp{};
        bp.pixelFormat   = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE);
        bp.dpiX          = dpi_;
        bp.dpiY          = dpi_;
        bp.bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
        hr = dc_->CreateBitmapFromDxgiSurface(surface, &bp, &target_);
    }
    safeRelease(surface);
    if (SUCCEEDED(hr)) {
        dc_->SetTarget(target_);
        dc_->SetDpi(dpi_, dpi_);
    }
    return hr;
}

void App::discardDeviceResources() {
    if (lab_) lab_->discard();
    renderer_.release();
    safeRelease(staging_);
    safeRelease(gifStaging_);
    mapRelease();
    safeRelease(secBitmap_);
    secRangeDrawn_ = -1.0f;
    safeRelease(retained_);  // (the layers' areas of it: prepareRetained)
    releaseChunk(energyCurves_);
    releaseChunks(phaseChunks_);
    safeRelease(dc1_);
    safeRelease(background_);
    safeRelease(brush_);
    if (dc_) dc_->SetTarget(nullptr);
    safeRelease(target_);
    safeRelease(dc_);
    safeRelease(d2dDevice_);
    safeRelease(backBuffer_);
    safeRelease(swapChain_);
    if (d3dContext_) {
        d3dContext_->ClearState();
        d3dContext_->Flush();
    }
    safeRelease(d3dContext_);
    safeRelease(d3d_);
}


}  // namespace dpapp
