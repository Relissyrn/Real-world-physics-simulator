// app/gif.cpp - animated GIF recording.
#include "app.hpp"

namespace dpapp {

// ---- GIF -------------------------------------------------------------------------------------------
namespace {
// Codes packed into bytes, least significant bit first, in sub-blocks of up to 255 bytes.
struct GifBits {
    std::vector<uint8_t>& out;
    uint32_t              acc = 0;
    int                   n   = 0;
    uint8_t               block[255] = {};
    int                   used = 0;
    void code(uint32_t c, int size) {
        acc |= c << n;
        n += size;
        while (n >= 8) {
            byte(static_cast<uint8_t>(acc & 0xFF));
            acc >>= 8;
            n -= 8;
        }
    }
    void byte(uint8_t b) {
        block[used++] = b;
        if (used == 255) flush();
    }
    void flush() {
        if (!used) return;
        out.push_back(static_cast<uint8_t>(used));
        out.insert(out.end(), block, block + used);
        used = 0;
    }
    void finish() {
        if (n > 0) byte(static_cast<uint8_t>(acc & 0xFF));
        acc = 0;
        n   = 0;
        flush();
        out.push_back(0);  // the block terminator
    }
};

// GIF's LZW compression of 8-bit colour indices (as in Charlie Tangora's public-domain gif.h).
void gifLzw(const uint8_t* idx, size_t count, std::vector<uint8_t>& out, std::vector<uint16_t>& tree,
            std::vector<uint32_t>& used) {
    constexpr int      kMin   = 8;
    constexpr uint32_t kClear = 1u << kMin;
    out.push_back(kMin);
    GifBits bits{out};
    if (tree.size() != 4096 * 256) tree.assign(4096 * 256, 0);
    auto clearTree = [&] {  // (only the entries set: clearing all 2 MB each time would be slow)
        for (const uint32_t u : used) tree[u] = 0;
        used.clear();
    };
    clearTree();
    int      size = kMin + 1;
    uint32_t top  = kClear + 1;  // the last code given out
    int      cur  = -1;
    bits.code(kClear, size);
    for (size_t i = 0; i < count; ++i) {
        const uint8_t v = idx[i];
        if (cur < 0) {
            cur = v;
        } else if (tree[static_cast<size_t>(cur) * 256 + v]) {
            cur = tree[static_cast<size_t>(cur) * 256 + v];
        } else {
            bits.code(static_cast<uint32_t>(cur), size);
            tree[static_cast<size_t>(cur) * 256 + v] = static_cast<uint16_t>(++top);
            used.push_back(static_cast<uint32_t>(cur) * 256 + v);
            if (top >= (1u << size)) ++size;
            if (top == 4095) {  // the table is full: start it again
                bits.code(kClear, size);
                clearTree();
                size = kMin + 1;
                top  = kClear + 1;
            }
            cur = v;
        }
    }
    if (cur >= 0) bits.code(static_cast<uint32_t>(cur), size);
    bits.code(kClear, size);
    bits.code(kClear + 1, kMin + 1);  // the end
    bits.finish();
}

void put16(std::vector<uint8_t>& o, int v) {
    o.push_back(static_cast<uint8_t>(v & 0xFF));
    o.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

// Writes the frames (24-bit BGR, w x h, shown at `times`) as a looping GIF. One palette serves every
// frame (255 colours, chosen by Windows from a few of the frames; index 255 is transparent), so a frame
// need only hold the rectangle that changed, with what stayed the same transparent.
bool writeGif(const std::wstring& path, int w, int h, const std::vector<std::vector<uint8_t>>& frames,
              const std::vector<double>& times, std::wstring& error) {
    const size_t px = static_cast<size_t>(w) * h;
    // The palette, from up to 6 frames stacked.
    const int            samples = static_cast<int>(std::min<size_t>(6, frames.size()));
    std::vector<uint8_t> stack;
    for (int k = 0; k < samples; ++k) {
        const std::vector<uint8_t>& f = frames[frames.size() * static_cast<size_t>(k) / static_cast<size_t>(samples)];
        stack.insert(stack.end(), f.begin(), f.end());
    }
    IWICImagingFactory* wic = nullptr;
    IWICBitmap*         bmp = nullptr;
    IWICPalette*        pal = nullptr;
    WICColor            cols[256] = {};
    UINT                ncols     = 0;
    const bool ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) &&
                    SUCCEEDED(wic->CreateBitmapFromMemory(static_cast<UINT>(w), static_cast<UINT>(h * samples),
                                                          GUID_WICPixelFormat24bppBGR, static_cast<UINT>(w * 3),
                                                          static_cast<UINT>(stack.size()), stack.data(), &bmp)) &&
                    SUCCEEDED(wic->CreatePalette(&pal)) && SUCCEEDED(pal->InitializeFromBitmap(bmp, 255, FALSE)) &&
                    SUCCEEDED(pal->GetColors(256, cols, &ncols)) && ncols > 0;
    safeRelease(pal);
    safeRelease(bmp);
    safeRelease(wic);
    if (!ok) {
        error = L"no palette could be made";
        return false;
    }
    ncols = std::min(ncols, 255u);
    uint8_t rgb[256][3] = {};
    for (UINT i = 0; i < ncols; ++i) {
        rgb[i][0] = static_cast<uint8_t>((cols[i] >> 16) & 0xFF);
        rgb[i][1] = static_cast<uint8_t>((cols[i] >> 8) & 0xFF);
        rgb[i][2] = static_cast<uint8_t>(cols[i] & 0xFF);
    }
    // Each colour's nearest palette entry, found once for each of 64 x 64 x 64 boxes of colours.
    std::vector<uint8_t> nearest(64 * 64 * 64, 255);
    auto indexOf = [&](const uint8_t* bgr) {
        const size_t key = (static_cast<size_t>(bgr[2] >> 2) << 12) | (static_cast<size_t>(bgr[1] >> 2) << 6) | (bgr[0] >> 2);
        uint8_t&     n   = nearest[key];
        if (n == 255) {
            const int r = (bgr[2] & 0xFC) | 2, g = (bgr[1] & 0xFC) | 2, b = (bgr[0] & 0xFC) | 2;
            int       best = 1 << 30;
            for (UINT i = 0; i < ncols; ++i) {
                const int dr = r - rgb[i][0], dg = g - rgb[i][1], db = b - rgb[i][2];
                const int d  = 2 * dr * dr + 4 * dg * dg + 3 * db * db;
                if (d < best) {
                    best = d;
                    n    = static_cast<uint8_t>(i);
                }
            }
        }
        return n;
    };

    std::vector<uint8_t> out;
    out.reserve(4u << 20);
    const char head[] = "GIF89a";
    out.insert(out.end(), head, head + 6);
    put16(out, w);
    put16(out, h);
    out.push_back(0xF7);  // a global colour table of 256 entries
    out.push_back(0);
    out.push_back(0);
    for (int i = 0; i < 256; ++i) out.insert(out.end(), rgb[i], rgb[i] + 3);
    const uint8_t loop[] = {0x21, 0xFF, 0x0B, 'N', 'E', 'T', 'S', 'C', 'A', 'P', 'E', '2', '.', '0', 0x03, 0x01, 0x00, 0x00, 0x00};
    out.insert(out.end(), loop, loop + sizeof(loop));  // loop for ever

    std::vector<uint8_t>  shown(px, 255), idx(px), sub;
    std::vector<uint16_t> tree;
    std::vector<uint32_t> used;
    size_t                delayAt = 0;  // where the last frame's delay is written, to lengthen it
    int                   shownCs = 0;  // centiseconds of the GIF so far
    for (size_t f = 0; f < frames.size(); ++f) {
        const uint8_t* src = frames[f].data();
        for (size_t i = 0; i < px; ++i) idx[i] = indexOf(src + 3 * i);
        // How long it shows: until the next frame was shown (the last as long as one frame lasts).
        const double next  = f + 1 < frames.size() ? times[f + 1] - times[0] : times[f] - times[0] + 1.0 / kGifFps;
        const int    until = static_cast<int>(std::lround(next * 100.0));
        int          delay = std::max(until - shownCs, 2);  // (viewers show shorter delays as 0.1 s)
        // The rectangle that changed.
        int x0 = w, y0 = h, x1 = -1, y1 = -1;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (idx[static_cast<size_t>(y) * w + x] != shown[static_cast<size_t>(y) * w + x]) {
                    x0 = std::min(x0, x);
                    x1 = std::max(x1, x);
                    y0 = std::min(y0, y);
                    y1 = std::max(y1, y);
                }
        if (x1 < 0 && f > 0) {  // nothing changed: the last frame shows longer
            const int d = (out[delayAt] | (out[delayAt + 1] << 8)) + delay;
            out[delayAt]     = static_cast<uint8_t>(d & 0xFF);
            out[delayAt + 1] = static_cast<uint8_t>(d >> 8);
            shownCs += delay;
            continue;
        }
        const int sw = x1 - x0 + 1, sh = y1 - y0 + 1;
        sub.resize(static_cast<size_t>(sw) * sh);
        for (int y = 0; y < sh; ++y)
            for (int x = 0; x < sw; ++x) {
                const size_t i = static_cast<size_t>(y + y0) * w + (x + x0);
                sub[static_cast<size_t>(y) * sw + x] = f > 0 && idx[i] == shown[i] ? 255 : idx[i];
                shown[i]                             = idx[i];
            }
        const uint8_t gce[] = {0x21, 0xF9, 0x04, static_cast<uint8_t>((1 << 2) | 1)};  // keep the last frame; 255 is transparent
        out.insert(out.end(), gce, gce + 4);
        delayAt = out.size();
        put16(out, delay);
        out.push_back(255);
        out.push_back(0);
        out.push_back(0x2C);
        put16(out, x0);
        put16(out, y0);
        put16(out, sw);
        put16(out, sh);
        out.push_back(0);
        gifLzw(sub.data(), sub.size(), out, tree, used);
        shownCs += delay;
    }
    out.push_back(0x3B);
    FILE*      file    = openFile(path, L"wb");
    const bool written = file && fwrite(out.data(), 1, out.size(), file) == out.size();
    if (file) fclose(file);
    if (!written) error = L"the file could not be written";
    return written;
}

// Puts a file on the clipboard, as Explorer's Copy does: it pastes as the file itself.
bool copyFileToClipboard(HWND hwnd, const std::wstring& path) {
    const size_t bytes = sizeof(DROPFILES) + (path.size() + 2) * sizeof(wchar_t);
    HGLOBAL      g     = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes);
    if (!g) return false;
    auto* df   = static_cast<DROPFILES*>(GlobalLock(g));
    df->pFiles = sizeof(DROPFILES);
    df->fWide  = TRUE;
    std::memcpy(reinterpret_cast<uint8_t*>(df) + sizeof(DROPFILES), path.c_str(), path.size() * sizeof(wchar_t));
    GlobalUnlock(g);
    if (!OpenClipboard(hwnd)) {
        GlobalFree(g);
        return false;
    }
    EmptyClipboard();
    const bool ok = SetClipboardData(CF_HDROP, g) != nullptr;
    if (!ok) GlobalFree(g);
    if (HGLOBAL e = GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD))) {  // a copy, not a move
        *static_cast<DWORD*>(GlobalLock(e)) = DROPEFFECT_COPY;
        GlobalUnlock(e);
        if (!SetClipboardData(RegisterClipboardFormatW(L"Preferred DropEffect"), e)) GlobalFree(e);
    }
    CloseClipboard();
    return ok;
}
}  // namespace

void App::startGif() {
    if (gifSaving_) {
        showNotice(L"Still saving the last GIF", true);
        return;
    }
    gifRecording_ = true;
    gifStart_ = gifNext_ = nowSeconds();
    gifSrcW_ = gifSrcH_ = gifW_ = gifH_ = 0;
    gifTenths_                          = -1;
    gifPending_                         = false;
    gifFrames_.clear();
    gifTimes_.clear();
    notice_.clear();
    tipItem_ = -1;
    wchar_t title[256] = {};
    GetWindowTextW(hwnd_, title, 256);
    windowTitle_ = title;
}

// Called as each frame is drawn: keeps the 3D view's pixels (scaled down to at most kGifMaxWidth)
// 30 times a second, until the GIF's length is reached or the view changes size.
void App::captureGifFrame() {
    const double now = nowSeconds();
    if (now - gifStart_ >= kGifSeconds) {
        stopGif();
        return;
    }
    const int tenths = static_cast<int>((now - gifStart_) * 10.0);
    if (tenths != gifTenths_) {  // the time so far in the title, outside what is recorded
        gifTenths_ = tenths;
        SetWindowTextW(hwnd_, (wfmt(L"\u25CF Recording a GIF  %.1f s  " U_DOT L"  ", tenths / 10.0) + windowTitle_).c_str());
    }
    if (now < gifNext_ - 0.25 / kGifFps) return;  // (a little early is close enough: frames come at the display's rate)
    gifNext_ = std::max(gifNext_ + 1.0 / kGifFps, now - 0.5 / kGifFps);
    const float s  = dpi_ / 96.0f;
    const int   x0 = static_cast<int>(std::lround(canvas_.left * s)), y0 = static_cast<int>(std::lround(canvas_.top * s));
    const int   w = camera_.width, h = camera_.height;
    D3D11_TEXTURE2D_DESC d{};
    backBuffer_->GetDesc(&d);
    if (w < 16 || h < 16 || x0 < 0 || y0 < 0 || x0 + w > static_cast<int>(d.Width) || y0 + h > static_cast<int>(d.Height) ||
        (gifSrcW_ && (w != gifSrcW_ || h != gifSrcH_))) {  // the view changed size: the GIF ends here (stopGif reads the last)
        stopGif();
        return;
    }
    if (!gifSrcW_) {
        gifSrcW_ = w;
        gifSrcH_ = h;
        gifW_    = std::min(w, kGifMaxWidth);
        gifH_    = std::max(1, static_cast<int>(std::lround(static_cast<double>(h) * gifW_ / w)));
        gifFrames_.reserve(static_cast<size_t>(kGifSeconds * kGifFps) + 8);
    }
    if (gifStaging_) {
        D3D11_TEXTURE2D_DESC sd{};
        gifStaging_->GetDesc(&sd);
        if (static_cast<int>(sd.Width) != w || static_cast<int>(sd.Height) != h) safeRelease(gifStaging_);
    }
    if (!gifStaging_) {
        D3D11_TEXTURE2D_DESC sd = d;
        sd.Width                = static_cast<UINT>(w);
        sd.Height               = static_cast<UINT>(h);
        sd.Usage                = D3D11_USAGE_STAGING;
        sd.BindFlags            = 0;
        sd.CPUAccessFlags       = D3D11_CPU_ACCESS_READ;
        sd.MiscFlags            = 0;
        sd.SampleDesc           = {1, 0};
        if (FAILED(d3d_->CreateTexture2D(&sd, nullptr, &gifStaging_))) {
            stopGif();
            return;
        }
    }
    readGifFrame();
    const D3D11_BOX box{static_cast<UINT>(x0), static_cast<UINT>(y0), 0, static_cast<UINT>(x0 + w), static_cast<UINT>(y0 + h), 1};
    d3dContext_->CopySubresourceRegion(gifStaging_, 0, 0, 0, 0, backBuffer_, 0, &box);
    gifPending_   = true;
    gifPendingAt_ = now - gifStart_;
}

void App::readGifFrame() {
    if (!gifPending_ || !gifStaging_) return;
    gifPending_ = false;
    const int w = gifSrcW_, h = gifSrcH_;
    D3D11_MAPPED_SUBRESOURCE m{};
    if (FAILED(d3dContext_->Map(gifStaging_, 0, D3D11_MAP_READ, 0, &m))) return;
    // Each pixel of the GIF is the average of the box of the view's pixels it covers.
    std::vector<uint8_t> f(static_cast<size_t>(gifW_) * gifH_ * 3);
    for (int y = 0; y < gifH_; ++y) {
        const int sy0 = y * h / gifH_, sy1 = std::max(sy0 + 1, (y + 1) * h / gifH_);
        for (int x = 0; x < gifW_; ++x) {
            const int sx0 = x * w / gifW_, sx1 = std::max(sx0 + 1, (x + 1) * w / gifW_);
            unsigned  sum[3] = {0, 0, 0};
            for (int yy = sy0; yy < sy1; ++yy) {
                const uint8_t* row = static_cast<const uint8_t*>(m.pData) + static_cast<size_t>(yy) * m.RowPitch;
                for (int xx = sx0; xx < sx1; ++xx)
                    for (int c = 0; c < 3; ++c) sum[c] += row[4 * xx + c];
            }
            const unsigned n = static_cast<unsigned>((sy1 - sy0) * (sx1 - sx0));
            for (int c = 0; c < 3; ++c) f[(static_cast<size_t>(y) * gifW_ + x) * 3 + c] = static_cast<uint8_t>((sum[c] + n / 2) / n);
        }
    }
    d3dContext_->Unmap(gifStaging_, 0);
    gifFrames_.push_back(std::move(f));
    gifTimes_.push_back(gifPendingAt_);
}

// Ends the recording, and writes the GIF on another thread (it takes a second or two).
void App::stopGif() {
    if (!gifRecording_) return;
    gifRecording_ = false;
    readGifFrame();
    SetWindowTextW(hwnd_, windowTitle_.c_str());
    if (gifFrames_.size() < 2) {
        gifFrames_.clear();
        showNotice(L"The GIF was too short to keep", true);
        return;
    }
    wchar_t dir[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_MYPICTURES, nullptr, SHGFP_TYPE_CURRENT, dir))) {
        gifFrames_.clear();
        showNotice(L"The GIF could not be saved: no Pictures folder", true);
        return;
    }
    const std::wstring folder = std::wstring(dir) + L"\\Double Pendulum";
    CreateDirectoryW(folder.c_str(), nullptr);
    SYSTEMTIME t;
    GetLocalTime(&t);
    std::wstring path = folder + wfmt(L"\\Double Pendulum %04d-%02d-%02d %02d.%02d.%02d.gif", t.wYear, t.wMonth, t.wDay,
                                      t.wHour, t.wMinute, t.wSecond);
    for (int n = 2; GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES && n < 100; ++n)
        path = path.substr(0, path.size() - (n == 2 ? 4 : 8)) + wfmt(L" (%d).gif", n);
    gifSaving_ = true;
    if (gifThread_.joinable()) gifThread_.join();
    gifThread_ = std::thread([hwnd = hwnd_, path, w = gifW_, h = gifH_, frames = std::move(gifFrames_),
                              times = std::move(gifTimes_)]() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        std::wstring error;
        const bool   ok  = writeGif(path, w, h, frames, times, error);
        auto*        msg = new std::wstring(ok ? path : error);
        CoUninitialize();
        if (!PostMessageW(hwnd, kMsgGifSaved, ok ? 1 : 0, reinterpret_cast<LPARAM>(msg))) delete msg;  // (the window is gone)
    });
    gifFrames_.clear();
    gifTimes_.clear();
}

void App::gifSaved(bool ok, std::wstring* message) {
    std::unique_ptr<std::wstring> text(message);
    if (gifThread_.joinable()) gifThread_.join();
    gifSaving_ = false;
    if (!ok) {
        showNotice(L"The GIF could not be saved: " + *text, true);
        return;
    }
    WIN32_FILE_ATTRIBUTE_DATA a{};
    const double mb = GetFileAttributesExW(text->c_str(), GetFileExInfoStandard, &a) ? a.nFileSizeLow / 1048576.0 : 0.0;
    const bool copied = copyFileToClipboard(hwnd_, *text);
    showNotice(wfmt(L"GIF saved in Pictures\\Double Pendulum (%.1f MB)", mb) +
               (copied ? L", and copied as a file to paste: " : L": ") + fileNameOf(*text));
}


}  // namespace dpapp
