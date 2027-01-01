// app/window.cpp - window messages.
#include "lab.hpp"

namespace dpapp {

// ---- Window messages ---------------------------------------------------------------------------
LRESULT CALLBACK App::wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    App* app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
        app->hwnd_ = hwnd;
        app->winDpi_ = app->dpi_ = dpiForWindow(hwnd);
    }
    return app ? app->handleMessage(hwnd, msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT App::handleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    const float toDip = 96.0f / dpi_;
    switch (msg) {
    case WM_SIZE:
        minimized_ = (wp == SIZE_MINIMIZED);
        onResize();
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO* mmi        = reinterpret_cast<MINMAXINFO*>(lp);
        mmi->ptMinTrackSize.x = static_cast<LONG>(960.0f * winDpi_ / 96.0f);
        mmi->ptMinTrackSize.y = static_cast<LONG>(620.0f * winDpi_ / 96.0f);
        return 0;
    }
    case WM_DPICHANGED: {  // the new size comes with WM_SIZE, which also gives Direct2D the new DPI
        winDpi_ = dpi_ = static_cast<float>(HIWORD(wp));  // (onResize applies the text size)
        const RECT* r = reinterpret_cast<const RECT*>(lp);
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        onResize();
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        render(0.0);
        return 0;
    }
    case WM_ENTERSIZEMOVE:  // keep animating inside the modal move/resize loop
        SetTimer(hwnd, 1, 10, nullptr);
        return 0;
    case WM_EXITSIZEMOVE:
        KillTimer(hwnd, 1);
        return 0;
    case WM_TIMER:  // 1: the modal move/resize loop; 2: a tooltip or a note is due; 3: the caret blinks; 4: a notice ends
        if (wp == 1) frame();
        else if (wp == 2 || wp == 4) KillTimer(hwnd, wp);  // (the message itself wakes the main loop, which draws a frame)
        return 0;
    case WM_CHAR:
        if (labOpen_) {
            if (!showHelp_) lab_->typed(static_cast<wchar_t>(wp));
            return 0;
        }
        typingChar(static_cast<wchar_t>(wp));
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        onMouseDown(static_cast<float>(GET_X_LPARAM(lp)) * toDip, static_cast<float>(GET_Y_LPARAM(lp)) * toDip,
                    msg == WM_LBUTTONDBLCLK);
        return 0;
    case WM_MOUSEMOVE:
        onMouseMove(static_cast<float>(GET_X_LPARAM(lp)) * toDip, static_cast<float>(GET_Y_LPARAM(lp)) * toDip);
        return 0;
    case WM_LBUTTONUP:
        onMouseUp(static_cast<float>(GET_X_LPARAM(lp)) * toDip, static_cast<float>(GET_Y_LPARAM(lp)) * toDip);
        return 0;
    case WM_MBUTTONDOWN:
    case WM_MBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONDBLCLK:
    case WM_MBUTTONUP:
    case WM_RBUTTONUP: {
        const bool down = msg != WM_MBUTTONUP && msg != WM_RBUTTONUP;
        const bool middle = msg == WM_MBUTTONDOWN || msg == WM_MBUTTONDBLCLK || msg == WM_MBUTTONUP;
        onNavButton(middle ? 2 : 3, down, static_cast<float>(GET_X_LPARAM(lp)) * toDip,
                    static_cast<float>(GET_Y_LPARAM(lp)) * toDip);
        return 0;
    }
    case WM_MOUSEWHEEL: {
        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd, &pt);
        onWheel(static_cast<float>(pt.x) * toDip, static_cast<float>(pt.y) * toDip,
                static_cast<double>(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA, GET_KEYSTATE_WPARAM(wp));
        return 0;
    }
    case WM_MOUSELEAVE:
        tipItem_       = -1;
        trackingMouse_ = false;
        mouseInside_   = false;
        hoverBall_     = 0;
        hoverSlider_   = -1;
        hoverButton_   = -1;
        hoverGizmo_    = -1;
        hoverDrop_     = -1;
        hoverSpot_     = Spot{};
        return 0;
    case WM_CAPTURECHANGED:
        onCaptureLost();
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            SetCursor(LoadCursorW(nullptr, cursorShape()));
            return TRUE;
        }
        break;
    case WM_KEYDOWN:
        onKey(wp, lp);
        return 0;
    case WM_SYSCOMMAND:  // Alt pressed and released alone (Alt+drag orbits): don't enter the window menu
        if ((wp & 0xFFF0) == SC_KEYMENU && lp == 0) return 0;
        break;
    case WM_DROPFILES: {
        HDROP        drop = reinterpret_cast<HDROP>(wp);
        std::vector<std::wstring> all;
        POINT        where{};
        if (DragQueryPoint(drop, &where) && labOpen_) lab_->dropAt(static_cast<float>(where.x) * 96.0f / dpi_, static_cast<float>(where.y) * 96.0f / dpi_);
        for (UINT k = 0, count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0); k < std::max(count, 1u); ++k) {
            const UINT n = DragQueryFileW(drop, k, nullptr, 0);
            all.emplace_back(n, L'\0');
            if (n > 0) DragQueryFileW(drop, k, &all.back()[0], n + 1);
        }
        DragFinish(drop);
        const std::wstring file = all.front();
        if (all.size() > 1 && labOpen_ && std::all_of(all.begin(), all.end(), [this](const std::wstring& f) { return isCircuit(f) || lab_->takes(f); })) {
            lab_->openFiles(std::move(all));
            return 0;
        }
        if (isCircuit(file) || (labOpen_ && lab_->takes(file))) {
            openCircuit(file);
            return 0;
        }
        openLab(false);
        openDrop(false);  // (a set-up or a policy is for the pendulum, or for the bench)
        if (file.size() > 8 && _wcsicmp(file.c_str() + file.size() - 8, L".dpsetup") == 0) {
            openSetupFile(file);
        } else if (!file.empty()) {
            openBench(false);
            openPolicy(file);
            setAgent(true);
        }
        return 0;
    }
    case kMsgGifSaved:
        gifSaved(wp != 0, reinterpret_cast<std::wstring*>(lp));
        return 0;
    case WM_ENDSESSION:  // Windows is shutting down or signing out: the window may get no WM_DESTROY
        if (wp) saveSettings();
        return 0;
    case WM_DESTROY:
        saveSettings();
        if (gifThread_.joinable()) gifThread_.join();  // a GIF being written is finished first
        KillTimer(hwnd, 1);
        discardDeviceResources();
        PostQuitMessage(0);
        return 0;
    case WM_NCDESTROY:
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        hwnd_ = nullptr;
        break;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void App::onResize() {
    if (!hwnd_) return;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    const LONG w = rc.right - rc.left, h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;
    // Larger text, as far as the window keeps the layout's least room (960 x 620 DIPs).
    const float room = std::max(1.0f, std::min(static_cast<float>(w) * 96.0f / winDpi_ / 960.0f, static_cast<float>(h) * 96.0f / winDpi_ / 620.0f));
    const float dpi  = winDpi_ * std::min(textSize_, room);
    if (dpi != dpi_) {
        dpi_      = dpi;
        relayout_ = true;
        if (dc_) dc_->SetDpi(dpi_, dpi_);
    }
    clientW_ = static_cast<float>(w) * 96.0f / dpi_;
    clientH_ = static_cast<float>(h) * 96.0f / dpi_;
    if (swapChain_) {  // the buffers can only be resized once nothing refers to them
        dc_->SetTarget(nullptr);
        safeRelease(target_);
        safeRelease(backBuffer_);
        d3dContext_->ClearState();
        d3dContext_->Flush();
        HRESULT hr = swapChain_->ResizeBuffers(0, static_cast<UINT>(w), static_cast<UINT>(h), DXGI_FORMAT_UNKNOWN, 0);
        if (SUCCEEDED(hr)) hr = createTarget();
        if (FAILED(hr)) discardDeviceResources();
    }
}

void App::computeLayout() {
    if (labOpen_) {
        lab_->layout();
        canvas_   = lab_->sheetRect();  // (where notices stand, and what a GIF shows)
        relayout_ = false;
        return;
    }
    // Edges on whole pixels: the 3D view fills the canvas exactly, and Direct2D draws the rest around it.
    const float s    = dpi_ / 96.0f;
    auto        snap = [s](float v) { return std::round(v * s) / s; };
    // Folded sections leave room for larger text, but the panel grows at most a tenth wider, so as not
    // to take much from the 3D view.
    // (Larger text: the panel as at 100%, scaled up with the rest, and scrolling if it no longer fits.)
    const float fitH = clientH_ * dpi_ / winDpi_;
    panelScale_ = benchOpen_ ? std::clamp(fitH / 940.0f, 0.8f, 1.0f)  // (it changes with the part picked: it keeps its scale and scrolls)
                             : std::clamp(std::min(fitH / panelContentH_, 1.1f * fitH / panelFullH_), 0.55f, 1.0f);
    panelScroll_ = std::clamp(panelScroll_, 0.0f, panelMaxScroll());
    relayout_   = false;
    if (focus_) {  // the 3D view alone, across the whole window
        canvas_     = D2D1::RectF(0.0f, 0.0f, clientW_, clientH_);
        panel_      = D2D1::RectF(clientW_, 0.0f, clientW_, clientH_);
        energyRect_ = phaseRect_ = shelf_ = board_ = D2D1::RectF(0.0f, clientH_, 0.0f, clientH_);
        return;
    }
    const float panelW = kPanelWidth * panelScale_;
    panel_  = D2D1::RectF(snap(clientW_ - panelW), 0.0f, clientW_, clientH_);
    if (benchOpen_) {  // the shelf of parts at the left, the board under the view
        const float shelfW = snap(std::clamp(0.2f * panel_.left, 170.0f, 224.0f));
        const float boardH = std::clamp(clientH_ * boardShare_, 150.0f, std::max(150.0f, clientH_ - 200.0f));
        canvas_     = D2D1::RectF(shelfW, 0.0f, panel_.left, snap(clientH_ - boardH));
        shelf_      = D2D1::RectF(0.0f, 0.0f, shelfW, clientH_);
        board_      = D2D1::RectF(shelfW, canvas_.bottom, panel_.left, clientH_);
        energyRect_ = phaseRect_ = D2D1::RectF(0.0f, clientH_, 0.0f, clientH_);
        if (boardFitted_) fitBoard();
        return;
    }
    const float stripH = dropOpen_ ? std::clamp(clientH_ * 0.27f, 178.0f, 270.0f)  // (it has eight lanes, each with a name)
                                   : std::clamp(clientH_ * 0.25f, 150.0f, 250.0f);
    canvas_ = D2D1::RectF(0.0f, 0.0f, panel_.left, snap(clientH_ - stripH));
    // The chart at the right is square. The ball drop's gets more room, for the names at its eight curves.
    const float pad = 12.0f, top = canvas_.bottom, bottom = clientH_ - pad;
    const float side = dropOpen_ ? std::max(std::min(300.0f, 0.46f * canvas_.right), 0.34f * canvas_.right) : bottom - top;
    phaseRect_  = D2D1::RectF(panel_.left - pad - side, top, panel_.left - pad, bottom);
    energyRect_ = D2D1::RectF(pad, top, phaseRect_.left - pad, bottom);
}


}  // namespace dpapp
